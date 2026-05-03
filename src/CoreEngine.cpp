#include "CoreEngine.h"
#include "SendInputPrecomputer.h"
#include "PrecisionWait.h"
#include "SpinCalibrator.h"
#include "MicrosecondOptimizer.h"
#include "ConfigManager.h"
#include "EnhancedLogger.h"
#include "SystemClockMonitor.h"
#include <QCoreApplication>
#include <QThread>
#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QDebug>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <algorithm>
#include <cmath>
#include <vector>

#ifdef Q_OS_WIN
#pragma comment(lib, "user32.lib")
#include <intrin.h>
#endif

// ============================================================================
// ClickEvent display — matches FrankACER.cpp getDisplayLine()
// Error format: "%10.1fus" (10 chars wide, 1 decimal, microseconds) like FrankACER.cpp
// ============================================================================
QString ClickEvent::displayLine() const {
    // All fields: 12 chars wide, left-aligned
    // Placeholder "------------" (12 dashes) for unexecuted events

    // V0.0.25-fix P2: 字符串 padding 优化 — leftJustified 替代 while 循环
    // ========================================================================
    // 问题: 旧方案使用 while 循环逐字符 append 填充到12字符宽度:
    //   while (errStr.size() < 12) errStr.append(' ');
    //   每次循环: size()检查 + append() → 可能多次 realloc
    //   对于100+行显示: 3字段 × 100行 = 300次循环体执行，每次平均6次迭代
    //   总计 ~1800次 size() + append() 调用
    //
    // 方案: QString::leftJustified(12, ' ') 一次性完成填充
    //   内部实现: 预计算目标长度，单次 realloc + memset → 零循环
    //   性能对比: ~1800次循环调用 → 300次 leftJustified 调用 → 快3-5倍
    // ========================================================================

    // Error: 12 chars
    QString errStr = errorDisplayStr.leftJustified(12, ' ');

    // Planned time: 12 chars
    QString planStr = plannedTimeStr.leftJustified(12, ' ');

    // Actual time: 12 chars — use "------------" placeholder (same width as error)
    QString actStr = actualTimeStr.isEmpty() ? QStringLiteral("------------") : actualTimeStr;
    actStr = actStr.leftJustified(12, ' ');

    return QString::fromUtf8("[%1] 周期%2 点%3 | 计划: %4 | 实际: %5 | 误差: %6 | [%7,%8] | SendInput: %9")
        .arg(index, 2)
        .arg(cycle + 1, 2)
        .arg(point + 1, 2)
        .arg(planStr)
        .arg(actStr)
        .arg(errStr)
        .arg(x, 4)
        .arg(y, 4)
        .arg(sendInputOk ? QStringLiteral("✅") : QStringLiteral("❌"));
}

// ============================================================================
// CoreEngine implementation
// ============================================================================
CoreEngine::CoreEngine(QObject *parent) : QObject(parent) {
    // UI countdown timer (50ms, only for display refresh, NOT for trigger precision)
    m_countdownTimer = new QTimer(this);
    m_countdownTimer->setInterval(50);
    connect(m_countdownTimer, &QTimer::timeout, this, [this]() {
        emit countdownUpdated(countdownString());
    });

    // Smart compensation optimizer for per-point historical learning
    m_optimizer = new SmartCompensationOptimizer();
    m_optimizer->setFirstPointCompensation(m_firstPointCompensation);

    // V10.1: Wire optimizer lazy-sort logging to file logger + status bar (summary only)
    m_optimizer->setLogCallback([this](const QString& msg) {
        if (m_logger) {
            m_logger->info(msg);
        }
        // Only emit to status bar for batch/clear/load summaries (avoid per-point spam)
        if (msg.contains("BatchSort") || msg.contains("cleared") || msg.contains("loaded")) {
            emit statusMessage(msg);
        }
    });

    // V9: System clock monitor for detecting external time changes
    m_clockMonitor = new SystemClockMonitor(this);
    connect(m_clockMonitor, &SystemClockMonitor::clockAdjustmentDetected,
            this, &CoreEngine::onClockAdjustmentDetected);
    m_clockMonitor->start();

    // V0.0.23 Optimization 1: 延迟加载补偿数据 — 首次执行时才初始化SQLite+加载数据
    // 旧方案: 构造时同步调用 loadCompensationData()，阻塞主线程20-200ms
    // 新方案: ensureCompensationDataLoaded() 在首次需要时才调用
}

// V0.0.3B: Destructor — signal stop, stop-wait-destroy threads, null pointers
CoreEngine::~CoreEngine() {
    m_running = false;  // Signal any executing thread to stop
    stopDailyMonitor();
    if (m_clockMonitor) {
        m_clockMonitor->stop();
    }
    delete m_optimizer;
    m_optimizer = nullptr;
}

void CoreEngine::setLogger(EnhancedLogger* logger) {
    m_logger = logger;
}

// V0.0.25-fix6: 同时设置预热位置和CLC基线测量位置
// 确保所有点击操作（预热+基线测量）都落在客户区中心，避免标题栏双击最大化
// 位置由 setWarmupToWindowCenter() 设置为程序窗口客户区中心
void CoreEngine::setWarmupPositions(const QVector<QPoint>& positions) {
    m_warmupPositions = positions;
    m_warmupPositionSet = !positions.isEmpty();
    // 同步到 ClosedLoopController，使其 measureSendInputBaseline() 也使用安全位置
    m_closedLoopController.setBaselinePositions(positions);
}

// ============================================================================
// doWarmup — performs warmup clicks at the configured positions
// Uses client area center to avoid Windows double-click detection
// on title bar (which triggers maximize/restore toggle).
// V0.0.25-fix6: 3次预热点击统一为客户区中心，fallback使用屏幕中心
// ============================================================================
// V0.0.3B: Warmup with lock-protected parameter snapshot (Opt #9)
void CoreEngine::doWarmup() {
#ifdef Q_OS_WIN
    SpinCalibrator::calibrate();

    // V0.0.3B: Snapshot warmup positions under lock — avoid reading stale data
    // while another thread (e.g. resizeEvent) updates positions
    QVector<QPoint> localPositions;
    bool useCustom = false;
    {
        QMutexLocker locker(&m_dataMutex);
        useCustom = m_warmupPositionSet;
        if (useCustom) {
            localPositions = m_warmupPositions;
        }
    }

    SendInputPrecomputer precomputer;
    if (useCustom && !localPositions.isEmpty()) {
        // V0.0.25-fix6: 使用已配置的客户区中心位置（3次均相同）
        for (int i = 0; i < 3; i++) {
            QPoint pos = localPositions[i % localPositions.size()];
            auto inputs = precomputer.precomputeForCoordinate(pos.x(), pos.y());
            if (!inputs.isEmpty()) {
                SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
            }
            Sleep(1);
        }
    } else {
        // V0.0.25-fix6: Fallback — 使用屏幕中心
        // 正常情况下 setWarmupToWindowCenter() 已设置安全位置，此 fallback 仅作保底
        // fallback统一使用屏幕中心，因fallback场景无法确定程序窗口客户区
        int cx = GetSystemMetrics(SM_CXSCREEN) / 2;
        int cy = GetSystemMetrics(SM_CYSCREEN) / 2;
        for (int i = 0; i < 3; i++) {
            auto inputs = precomputer.precomputeForCoordinate(cx, cy);
            if (!inputs.isEmpty()) {
                SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
            }
            Sleep(1);
        }
    }

    auto start = steady_clock::now();
    SpinCalibrator::spinWaitNanoseconds(1000);
    Q_UNUSED(start);
#endif
}

// ============================================================================
// logClickEventDetail — detailed per-event logging (matches FrankACER.cpp logClickEvent)
// Format: ICON TYPE | 序列:N | 周期:N | 点:N | 坐标:(x,y) | 计划:T | 实际:T | 误差:E | 补偿:C | SendInput:✅/❌
// ============================================================================
void CoreEngine::logClickEventDetail(const ClickEvent& evt, const QString& taskType) {
    if (!m_logger) return;

    double errorUs = static_cast<double>(evt.totalError.count()) / 1000.0;
    double compNs = static_cast<double>(evt.compensation.count());

    // Error severity icon — 6 levels
    // 💎 perfect ≤10µs | ⚡ lightning ≤50µs | 🎯 hit ≤100µs
    // 🐢 turtle ≤1000µs | 🐌 snail >1000µs
    QString icon;
    if (qAbs(errorUs) <= 10.0) icon = QStringLiteral("💎");
    else if (qAbs(errorUs) <= 50.0) icon = QStringLiteral("⚡");
    else if (qAbs(errorUs) <= 100.0) icon = QStringLiteral("🎯");
    else if (qAbs(errorUs) <= 1000.0) icon = QStringLiteral("🐢");
    else icon = QStringLiteral("🐌");

    // V10.1.3: Unified 7-digit ns left-aligned compensation format
    QString compStr = evt.compensated
        ? QString("%1ns").arg(static_cast<int64_t>(compNs), -7)
        : QString("%1ns").arg(int64_t(0), -7);

    QString msg = QString("%1 %2 | 序列:%3 | 周期:%4 | 点:%5 | 坐标:(%6,%7) | 计划:%8 | 实际:%9 | 误差:%10 | 补偿:%11 | SendInput:%12")
        .arg(icon)
        .arg(taskType)
        .arg(evt.index, 3)
        .arg(evt.cycle + 1, 2)
        .arg(evt.point + 1, 2)
        .arg(evt.x, 4)
        .arg(evt.y, 4)
        .arg(evt.plannedTimeStr)
        .arg(evt.actualTimeStr)
        .arg(evt.errorDisplayStr)
        .arg(compStr)
        .arg(evt.sendInputOk ? QStringLiteral("✅") : QStringLiteral("❌"));

    m_logger->info(msg);
}

// ============================================================================
// logPerformanceSummary — after execution stats (matches FrankACER.cpp logPerformanceStats)
// Includes: avg/min/max, P95/P99, distribution buckets (6 tiers)
// Format aligned with event log lines: 📊 TYPE | 统计 | ...
// Leading separator = 150 dashes (matches event content column width)
// Trailing separator is logged after "Test done" in MainWindow
// ============================================================================
void CoreEngine::logPerformanceSummary(const QVector<double>& allErrors, const QString& taskType) {
    if (!m_logger || allErrors.isEmpty()) return;

    int n = allErrors.size();
    double sum = 0, minE = allErrors[0], maxE = allErrors[0];
    for (double e : allErrors) {
        sum += e;
        if (e < minE) minE = e;
        if (e > maxE) maxE = e;
    }
    double avgE = sum / n;

    // P95 / P99
    QVector<double> sorted = allErrors;
    std::sort(sorted.begin(), sorted.end());
    double p95 = sorted[static_cast<int>(n * 0.95)];
    double p99 = sorted[static_cast<int>(n * 0.99)];

    // Distribution buckets — 精细分级，带单位
    // 💎<10µs | ⚡<50µs | 🎯<100µs | <500µs | <1ms | <5ms | <10ms | <25ms | <50ms | <100ms | >100ms
    int b10 = 0, b50 = 0, b100 = 0, b500 = 0, b1ms = 0;
    int b5ms = 0, b10ms = 0, b25ms = 0, b50ms = 0, b100ms = 0, bOver = 0;
    for (double e : allErrors) {
        double ae = qAbs(e);
        if (ae <= 10) b10++;
        else if (ae <= 50) b50++;
        else if (ae <= 100) b100++;
        else if (ae <= 500) b500++;
        else if (ae <= 1000) b1ms++;
        else if (ae <= 5000) b5ms++;
        else if (ae <= 10000) b10ms++;
        else if (ae <= 25000) b25ms++;
        else if (ae <= 50000) b50ms++;
        else if (ae <= 100000) b100ms++;
        else bOver++;
    }

    // Leading separator
    m_logger->info(QString(150, '-'));

    // Statistics line — aligned: 📊 TYPE | 统计 | ...
    QString msg = QString("📊 %1 | 统计 | 点击:%2 | 平均:%3µs | 最小:%4µs | 最大:%5µs | P95:%6µs | P99:%7µs")
        .arg(taskType)
        .arg(n)
        .arg(avgE, 0, 'f', 2)
        .arg(minE, 0, 'f', 2)
        .arg(maxE, 0, 'f', 2)
        .arg(p95, 0, 'f', 2)
        .arg(p99, 0, 'f', 2);
    m_logger->info(msg);

    // Distribution — 单行11个桶, 每个时间刻度带EMOJI (动物/自然递进)
    // 💎<10µs  ⚡<50µs  🎯<100µs  🐇<500µs  🐢<1ms
    // 🐌<5ms  🐻<10ms  🐘<25ms  ⛔<50ms  ☠️<100ms  💀>100ms
    QString dist = QString("💎<10µs:%1 ⚡<50µs:%2 🎯<100µs:%3 🐇<500µs:%4 🐢<1ms:%5 🐌<5ms:%6 🐻<10ms:%7 🐘<25ms:%8 ⛔<50ms:%9 ☠️<100ms:%10 💀>100ms:%11")
        .arg(b10).arg(b50).arg(b100).arg(b500).arg(b1ms)
        .arg(b5ms).arg(b10ms).arg(b25ms).arg(b50ms).arg(b100ms).arg(bOver);
    m_logger->info(dist);
}

// ============================================================================
// TimeManager equivalents — matches FrankACER.cpp TimeManager class
// ============================================================================

// V0.0.14: systemToSteady 改用 TimeAnchor (支持G键重置)
// Zai.cpp 参考实现: TimeAnchor::systemToSteady() 替代 static const anchor
// 旧方案: static const anchor (首次调用锁定，之后无法更新)
// 新方案: TimeAnchor 原子存储锚点，支持 G 键重置
steady_clock::time_point CoreEngine::systemToSteady(const system_clock::time_point& systemTp) {
    return TimeAnchor::systemToSteady(systemTp);
}

// V0.0.14: G键重置TimeAnchor — 重新采样 steady/system 时钟锚点
// Zai.cpp 参考实现: G键触发 TimeAnchor::reset() + SpinCalibrator::resetSmoothing()
void CoreEngine::resetTimeAnchor() {
    TimeAnchor::reset();
    SpinCalibrator::resetSmoothing();
    // 重新校准自旋等待
    SpinCalibrator::calibrate();
    if (m_logger) {
        m_logger->info("[TimeAnchor] G键重置: 锚点重新采样 + SpinCalibrator重校准");
    }
}

#ifdef Q_OS_WIN
// V0.0.14: CPU核心绑定 #2
// Zai.cpp 参考实现: SetThreadAffinityMask(GetCurrentThread(), 1ULL << 2)
// 绑定物理核心 #2，避免核心迁移导致的缓存失效和调度延迟
void CoreEngine::bindWorkerToCore2() {
    SetThreadAffinityMask(GetCurrentThread(), 1ULL << 2);
}

// V0.0.14: 线程优先级 TIME_CRITICAL
// Zai.cpp 参考实现: SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL)
// 在进程级 REALTIME_PRIORITY_CLASS 基础上进一步提升线程优先级
void CoreEngine::setWorkerPriorityTimeCritical() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
}

// V0.0.17 优化C: 混合绑核 — 进程级绑核 (热循环专用)
// Zai.cpp 使用进程级绑核 SetProcessAffinityMask()，比线程级绑核减少5-20µs抖动
// 原理: 进程级绑核锁定整个进程到指定核心，防止OS在热循环中将其他线程
//       调度到同一核心产生干扰；线程级绑核仅约束当前线程，其他线程仍可抢核
// 用法: 热循环前 bindProcessToCore2()，结束后 restoreProcessAffinity()
DWORD_PTR CoreEngine::m_savedProcessAffinity = 0;

void CoreEngine::bindProcessToCore2() {
    // 保存当前进程亲和性掩码以便恢复
    // V0.0.17-fix: GetProcessAffinityMask 仅接受3个参数 (hProcess, lpProcessAffinityMask, lpSystemAffinityMask)
    // 旧代码错误地传入了4个参数 (多传了两个nullptr)，导致MSVC编译错误 C2660
    DWORD_PTR systemAffinityMask = 0;
    GetProcessAffinityMask(GetCurrentProcess(), &m_savedProcessAffinity, &systemAffinityMask);
    // 进程级绑核到物理核心 #2
    SetProcessAffinityMask(GetCurrentProcess(), 1ULL << 2);
}

void CoreEngine::restoreProcessAffinity() {
    // 恢复热循环前的进程亲和性掩码
    SetProcessAffinityMask(GetCurrentProcess(), m_savedProcessAffinity);
}
#endif

// getNextTriggerTime: Get next daily trigger as steady_clock
steady_clock::time_point CoreEngine::getNextTriggerTime(int hour, int minute, int second, int millisecond) const {
    auto nowSystem = system_clock::now();
    auto nowTimeT = system_clock::to_time_t(nowSystem);
    tm localTm{};
#ifdef Q_OS_WIN
    localtime_s(&localTm, &nowTimeT);
#else
    localtime_r(&nowTimeT, &localTm);
#endif

    tm targetTm = localTm;
    targetTm.tm_hour = hour;
    targetTm.tm_min = minute;
    targetTm.tm_sec = second;
    targetTm.tm_isdst = -1;

    auto targetSystem = system_clock::from_time_t(mktime(&targetTm));
    targetSystem += milliseconds(millisecond);

    if (targetSystem <= nowSystem) {
        targetTm.tm_mday += 1;
        auto tomorrowTimeT = mktime(&targetTm);
        targetSystem = system_clock::from_time_t(tomorrowTimeT);
        targetSystem += milliseconds(millisecond);
    }

    return systemToSteady(targetSystem);
}

// ============================================================================
// Setters
// ============================================================================
void CoreEngine::setTriggerTime(const QString& time) {
    m_triggerTime = time;
    ConfigManager::instance().set("triggerTime", time);
    emit paramsChanged();
    if (m_dailyMonitorThread && m_dailyMonitorThread->isRunning()) {
        m_dailyParametersChanged = true;
    }
}

void CoreEngine::setOffset(int offsetMs) {
    m_offset = offsetMs;
    ConfigManager::instance().set("offset", offsetMs);
    emit paramsChanged();
}

void CoreEngine::setCoordinates(const QVector<QPointF>& coords) {
    setCoordinatesInternal(coords);
    emit paramsChanged();
}

void CoreEngine::setDelays(const QVector<int>& delays) {
    setDelaysInternal(delays);
    emit paramsChanged();
}

void CoreEngine::setRepeat(int count, int intervalMs) {
    m_repeatCount = qMax(1, count);
    m_repeatInterval = qMax(0, intervalMs);
    // V0.0.7: 统一写入 "repeat" 键 (格式 "count@interval")，与 ConfigManager::save() 输出一致
    // 旧方案写入 "repeat_count"/"repeat_interval" 两个键，但 save() 只输出 "repeat"，
    // 导致 INI 文件中 repeat 值永远不会被 setRepeat() 更新，重启后参数丢失
    ConfigManager::instance().set("repeat", QString("%1@%2").arg(m_repeatCount).arg(m_repeatInterval));
    emit paramsChanged();
}

void CoreEngine::setFirstPointCompensation(int compensationNs) {
    m_firstPointCompensation = qMax(0, qMin(compensationNs, FRANKACER_MAX_FIRST_POINT_COMP));
    if (m_optimizer) m_optimizer->setFirstPointCompensation(m_firstPointCompensation);
    ConfigManager::instance().set("firstPointCompensation", m_firstPointCompensation);
    emit paramsChanged();
}

// ============================================================================
// Helper: auto-generate test task table when params are complete
// ============================================================================
static bool isParamsComplete(const QVector<QPointF>& coords, const QVector<int>& delays, int repeat) {
    return !coords.isEmpty() && !delays.isEmpty() && repeat > 0;
}

// ============================================================================
// Reload
// ============================================================================
void CoreEngine::reload() {
    // V0.0.3B: Exclusive reload lock — prevent concurrent reads during config reload (Opt #4)
    QMutexLocker reloadLocker(&m_reloadMutex);
    QMutexLocker dataLocker(&m_dataMutex);

    ConfigManager::instance().load();

    m_triggerTime = ConfigManager::instance().get("triggerTime", FRANKACER_DEFAULT_TRIGGER_TIME).toString();
    m_offset = ConfigManager::instance().get("offset", FRANKACER_DEFAULT_OFFSET).toInt();

    // V0.0.7: 统一从 "repeat" 键解析 (格式 "count@interval")
    // 旧方案优先读 "repeat_count"/"repeat_interval"，但 setRepeat() 已统一写入 "repeat"
    // 新方案直接解析单一键，消除 stale data 风险
    {
        QString repeatStr = ConfigManager::instance().get("repeat", FRANKACER_DEFAULT_REPEAT).toString();
        QStringList rp = repeatStr.split('@');
        if (rp.size() == 2) {
            m_repeatCount = qMax(1, rp[0].toInt());
            m_repeatInterval = qMax(0, rp[1].toInt());
        }
    }

    // V0.0.16: 默认值从100改为0 — CLC闭环控制器自动测量SendInput基线延迟
    // V0.0.14及之前: 100ns是Windows system_clock精度值，对实际延迟无补偿效果
    int compNs = ConfigManager::instance().get("firstPointCompensation", FRANKACER_DEFAULT_FIRST_POINT_COMP).toInt();
    m_firstPointCompensation = qMax(0, qMin(compNs, FRANKACER_MAX_FIRST_POINT_COMP));

    // V0.0.7: 同步 firstPointCompensation 到 optimizer
    // 旧方案仅设置 m_firstPointCompensation 成员变量，未通知 optimizer
    if (m_optimizer) {
        m_optimizer->setFirstPointCompensation(m_firstPointCompensation);
    }

    // V0.0.6.1: 从配置文件读取 SQLite 批量写入间隔
    m_flushInterval = qMax(FRANKACER_BATCH_FLUSH_MIN, qMin(ConfigManager::instance().get("batchFlushInterval", FRANKACER_DEFAULT_BATCH_FLUSH).toInt(), FRANKACER_BATCH_FLUSH_MAX));

    QString coordStr = ConfigManager::instance().get("coordinates", "").toString();
    m_coordinates.clear();
    if (!coordStr.isEmpty()) {
        QStringList tokens = coordStr.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        for (const auto& token : tokens) {
            int comma = token.indexOf(',');
            if (comma >= 0) {
                bool ok1 = false, ok2 = false;
                int x = token.left(comma).trimmed().toInt(&ok1);
                int y = token.mid(comma + 1).trimmed().toInt(&ok2);
                if (ok1 && ok2) m_coordinates.append(QPointF(x, y));
            }
        }
    }

    QString delayStr = ConfigManager::instance().get("delays", "").toString();
    m_delays.clear();
    if (!delayStr.isEmpty()) {
        QStringList parts = delayStr.split(",");
        for (const auto& part : parts) {
            bool ok = false;
            int val = part.trimmed().toInt(&ok);
            if (ok) m_delays.append(val);
        }
    }
    // V0.0.7: 默认延迟序列为空(长度=0)，由用户通过H->D或H->I手动设置

    m_tasks.clear();
    m_stats = TaskStats();

    dataLocker.unlock();  // unlock before generateAllTasks which has its own lock
    if (isParamsComplete(m_coordinates, m_delays, m_repeatCount)) {
        generateAllTasks(Silent);
    }

    // V0.0.7: 通知 daily monitor 线程参数已变更
    // 旧方案 reload() 后 m_nextTriggerTime 不更新、m_dailyParametersChanged 不设置，
    // 导致 daily monitor 线程使用旧触发时间和旧任务计划
    markDailyParametersChanged();

    emit reloaded();
    emit paramsChanged();
}

void CoreEngine::saveConfig() {
    ConfigManager::instance().save();
    emit configSaved();
}

// ============================================================================
// Delay adaptation — matches FrankACER.cpp
// ============================================================================
static QVector<int> adaptDelays(const QVector<int>& delays, int pointCount) {
    if (delays.isEmpty() || pointCount <= 0) return {};
    if (delays.size() >= pointCount) return delays.mid(0, pointCount);
    QVector<int> adapted;
    adapted.reserve(pointCount);
    for (int i = 0; i < pointCount; ++i) {
        adapted.append(delays[i % delays.size()]);
    }
    return adapted;
}

// ============================================================================
// Point compensation
// V0.0.15: calculatePointCompensation 仅在任务生成阶段使用
//   实际执行时由 ClosedLoopController 动态计算补偿值
//   此处保留作为静态估算的回退路径
// ============================================================================
nanoseconds CoreEngine::calculatePointCompensation(int pointIndex, int totalPoints) const {
    if (m_optimizer) {
        int64_t compNs = m_optimizer->getOptimizedCompensation(
            static_cast<size_t>(pointIndex), static_cast<size_t>(totalPoints));
        return nanoseconds(compNs);
    }
    // V0.0.15 Fallback: 零补偿基线 (闭环控制器会在执行时动态测量和补偿)
    // V0.0.14 旧方案: m_firstPointCompensation(100ns) + pointIndex*200ns (无效)
    return nanoseconds(0);
}

// ============================================================================
// Trigger time helpers
// ============================================================================
// V0.0.3B: Protect m_nextTriggerTime write (Opt #1)
void CoreEngine::updateNextTriggerTime() {
    QTime trigger = QTime::fromString(m_triggerTime, "HH:mm:ss");
    if (!trigger.isValid()) return;
    auto newTriggerTime = getNextTriggerTime(trigger.hour(), trigger.minute(), trigger.second(), m_offset);
    {
        QMutexLocker locker(&m_dataMutex);
        m_nextTriggerTime = newTriggerTime;
    }
    m_todayTriggered = false;
}

// V0.0.3B: Protect m_nextTriggerTime write (Opt #1)
void CoreEngine::refreshTriggerTime() {
    QTime trigger = QTime::fromString(m_triggerTime, "HH:mm:ss");
    if (!trigger.isValid()) return;
    auto newTriggerTime = getNextTriggerTime(trigger.hour(), trigger.minute(), trigger.second(), m_offset);
    QMutexLocker locker(&m_dataMutex);
    m_nextTriggerTime = newTriggerTime;
}

// ============================================================================
// Task generation
// ============================================================================
// ============================================================================
// V10.2.0: generateAllTasks — TEST 任务表生成（懒生成模式）
// 只生成内部数据结构，不emit taskTableUpdated（避免不必要的字符串格式化）
// 任务表显示仅在用户主动查看时（M键）才调用 getTaskDisplayLines()
//
// ======================== 计划表生成算法 ========================
//
// 输入参数:
//   N          坐标点数 = 延迟序列长度
//   R          循环次数 (m_repeatCount)
//   interval   循环间隔 ms (m_repeatInterval)
//   offset     启动偏移量 ms (m_offset)
//   delays[0..N-1]  各点间延迟 ms
//   triggerTime    触发时间: TEST = steady_clock::now()
//
// 预计算:
//   cumulativeDelays[p] = Σ delays[j], j=0..p
//   totalSeqDelay (TSD) = Σ delays[i], i=0..N-1
//   totalDuration = offset + R × TSD + (R-1) × interval
//
// 计划时间公式:
//   plannedTime[k][p] = triggerTime + offset + k × (TSD + interval) + cumulativeDelays[p]
//   其中 k = 0..R-1 (循环/周期索引), p = 0..N-1 (点索引)
//
// =============================================================================
// V0.0.3B: Protect task generation data consistency (Opt #6)
void CoreEngine::generateAllTasks(LogMode mode) {
    QMutexLocker locker(&m_dataMutex);
    const bool silent = (mode == Silent);
    m_tasks.clear();

    if (m_coordinates.isEmpty() || m_delays.isEmpty()) {
        return;  // V10.2.0: 不再emit taskTableUpdated
    }
    if (m_repeatCount <= 0) {
        return;
    }

    int pointCount = m_coordinates.size();
    QVector<int> adaptedDelays = adaptDelays(m_delays, pointCount);

    QVector<qint64> cumulativeDelays;
    cumulativeDelays.reserve(adaptedDelays.size());
    qint64 runningSum = 0;
    for (int d : adaptedDelays) {
        runningSum += d;
        cumulativeDelays.append(runningSum);
    }
    qint64 totalSeqDelay = cumulativeDelays.isEmpty() ? 0 : cumulativeDelays.last();

    m_totalDurationMs = static_cast<qint64>(m_offset)
        + static_cast<qint64>(m_repeatCount) * totalSeqDelay
        + (static_cast<qint64>(m_repeatCount) - 1) * m_repeatInterval;

    // Pre-sort optimizer data
    if (m_optimizer) {
        m_optimizer->lazySortAllPoints(silent);
    }

    auto start_time = steady_clock::now();

    int sequenceNumber = 1;
    m_tasks.reserve(m_repeatCount * pointCount);

    // ========================================================================
    // V0.0.22 Fix D: formatSteadyTime 批量优化 — 秒级缓存 + 毫秒拼接
    // ========================================================================
    // 旧方案: 每个事件单独调用 formatSteadyTime(evt.plannedTime)
    //   每次: TimeAnchor::steadyToSystem + system_clock::to_time_t + localtime_s
    //   2000次 × ~5µs/次 = 10-20ms (Worker线程额外延迟)
    //
    // 新方案: 同一秒内的事件共享秒级字符串，仅拼接毫秒部分
    //   典型场景: 500pts × 4cycles，点间延迟20ms → 50点/秒
    //   2000事件 → ~40个不同秒 → 仅40次 localtime_s → 节省98%调用
    // ========================================================================
    int64_t lastTimeT = -1;       // 上一次格式化的 time_t 值
    QString lastTimeBase;         // 上一次格式化的 "HH:MM:SS" 部分

    for (int iter = 0; iter < m_repeatCount; ++iter) {
        for (int pt = 0; pt < pointCount; ++pt) {
            ClickEvent evt;
            evt.index = sequenceNumber;
            evt.cycle = iter;
            evt.point = pt;
            evt.x = static_cast<int>(m_coordinates[pt].x());
            evt.y = static_cast<int>(m_coordinates[pt].y());

            evt.plannedTime = start_time
                + milliseconds(m_offset)
                + milliseconds(static_cast<qint64>(iter) * (totalSeqDelay + m_repeatInterval))
                + milliseconds(pt < cumulativeDelays.size() ? cumulativeDelays[pt] : 0);

            evt.compensation = calculatePointCompensation(pt, pointCount);
            if (evt.compensation.count() != 0) {
                evt.waitTime = evt.plannedTime - evt.compensation;
                evt.compensated = true;
            } else {
                evt.waitTime = evt.plannedTime;
            }

            // V0.0.22 Fix D: 秒级缓存 formatSteadyTime — 减少 localtime_s 调用
            {
                auto system_tp = TimeAnchor::steadyToSystem(evt.plannedTime);
                auto time = system_clock::to_time_t(system_tp);
                auto us_since_epoch = duration_cast<microseconds>(system_tp.time_since_epoch());
                auto ms_part = duration_cast<milliseconds>(us_since_epoch) % 1000;

                if (time != lastTimeT) {
                    // 秒级变化 → 重新格式化 "HH:MM:SS" 部分
                    tm localTm{};
#ifdef Q_OS_WIN
                    localtime_s(&localTm, &time);
#else
                    localtime_r(&time, &localTm);
#endif
                    lastTimeBase = QString("%1:%2:%3")
                        .arg(localTm.tm_hour, 2, 10, QChar('0'))
                        .arg(localTm.tm_min, 2, 10, QChar('0'))
                        .arg(localTm.tm_sec, 2, 10, QChar('0'));
                    lastTimeT = time;
                }
                // 毫秒拼接 — 零 localtime_s 调用
                evt.plannedTimeStr = lastTimeBase + QString(".%1")
                    .arg(static_cast<int>(ms_part.count()), 3, 10, QChar('0'));
            }

            evt.actualTimeStr = "";
            evt.errorDisplayStr = "------------";
            evt.executed = false;

#ifdef Q_OS_WIN
            evt.sendInputOk = true;
#endif

            m_tasks.append(evt);
            ++sequenceNumber;
        }
    }

    m_nextExecuteIndex = 0;
    m_stats.totalTasks = m_tasks.size();

    // V10.2.0: 不再emit taskTableUpdated — 任务表在用户查看时按需生成
    // Silent模式: 跳过日志输出和状态消息 (用于reload/参数变更等非执行路径)
    if (!silent) {
        int totalSamples = m_optimizer ? static_cast<int>(m_optimizer->getHistorySize()) : 0;
        emit statusMessage(QString("[TaskGen] %1pts x %2cycles = %3events, samples=%4")
            .arg(pointCount).arg(m_repeatCount).arg(m_tasks.size()).arg(totalSamples));
    }
}

// ============================================================================
// Display lines
// ============================================================================
QStringList CoreEngine::getTaskDisplayLines() const {
    QStringList lines;

    if (m_tasks.isEmpty()) {
        lines << QStringLiteral("任务队列: 空");
        return lines;
    }

    size_t eventCount = static_cast<size_t>(m_tasks.size());
    size_t currentExecuted = static_cast<size_t>(qMin(m_nextExecuteIndex, m_tasks.size()));

    bool allPrecomputed = true;
    for (int i = 0; i < qMin(10, m_tasks.size()); ++i) {
        if (!m_tasks[i].sendInputOk) { allPrecomputed = false; break; }
    }

    lines << QString::fromUtf8("任务队列: %1 事件 | 已执行: %2 | SendInput 预计算: %3")
        .arg(eventCount)
        .arg(currentExecuted)
        .arg(allPrecomputed ? QStringLiteral("✅ 全部") : QStringLiteral("⚠️ 部分"));

    // V0.0.3B-fix2: 不再输出虚线分隔行（表格已内嵌表头）

    // V10.1 FIFO: For large queues (>200 events), show first/last N + summary.
    // Avoids generating thousands of display strings that cause UI lag.
    const int TRUNCATE_THRESHOLD = 200;
    const int TRUNCATE_SHOW = 50;

    if (m_tasks.size() <= TRUNCATE_THRESHOLD) {
        for (const auto& evt : m_tasks) {
            lines << evt.displayLine();
        }
    } else {
        // Show first N events
        for (int i = 0; i < TRUNCATE_SHOW && i < m_tasks.size(); ++i) {
            lines << m_tasks[i].displayLine();
        }
        lines << QString::fromUtf8("  ... 省略 %1 事件 (共%2事件, 仅显示首尾各%3条) ...")
            .arg(m_tasks.size() - TRUNCATE_SHOW * 2)
            .arg(m_tasks.size())
            .arg(TRUNCATE_SHOW);
        // Show last N events
        int startLast = qMax(TRUNCATE_SHOW, m_tasks.size() - TRUNCATE_SHOW);
        for (int i = startLast; i < m_tasks.size(); ++i) {
            lines << m_tasks[i].displayLine();
        }
    }

    // V0.0.3B-fix2: 不再输出虚线分隔行

    if (m_tasks.size() >= 2) {
        lines << QString::fromUtf8("总跨度: %1 | 开始: %2 | 结束: %3")
            .arg(formatDurationMs(m_totalDurationMs))
            .arg(m_tasks.first().plannedTimeStr)
            .arg(m_tasks.last().plannedTimeStr);
    }

    return lines;
}

// ============================================================================
// V0.0.6: 增量刷新 — 轻量行数据提取
// ============================================================================
// 与 getTaskDisplayLines() 全量格式化的区别:
//   - 不调用 displayLine() (每行 ~30 字段拼接 + QString 格式化)
//   - 仅提取执行后变更的 5 个字段: actualTime, error, plannedTime, sendInputOk, row
//   - 内存占用: ~100 bytes/row vs ~300 bytes/row (减少 66%)
//   - 格式化开销: ~0 (直接复制已有字符串) vs ~5µs/row
// ============================================================================
QVector<CoreEngine::TaskActualRow> CoreEngine::getTaskActualRows(const QVector<ClickEvent>& queue) const {
    QVector<TaskActualRow> rows;
    rows.reserve(queue.size());

    for (int i = 0; i < queue.size(); ++i) {
        const auto& evt = queue[i];
        if (!evt.executed) continue;

        TaskActualRow row;
        row.row = i;
        row.actualTimeStr = evt.actualTimeStr;
        row.errorDisplayStr = evt.errorDisplayStr;
        row.plannedTimeStr = evt.plannedTimeStr;
        row.sendInputOk = evt.sendInputOk;
        // V0.0.25-fix P1: 直接传递误差数值，主线程无需从字符串反解析
        row.errorUs = static_cast<double>(evt.totalError.count()) / 1000.0;
        rows.append(row);
    }

    return rows;
}

QStringList CoreEngine::getDailyTaskDisplayLines() const {
    return getTaskDisplayLinesForQueue(m_dailyTasks);
}

QStringList CoreEngine::getTestTaskDisplayLines() const {
    return getTaskDisplayLines();
}

// ============================================================================
// V0.0.10: IO thread — dedicated SQLite batch writer (restored from V0.0.7.17)
// ============================================================================
// Runs on a separate thread with its own QSqlDatabase connection.
// Receives batch packets from the Worker thread via m_ioQueue,
// writes them to SQLite, and updates optimizer flush stats.
//
// V0.0.10 fusion: Restored from V0.0.7.17, combined with V0.0.9's synchronous
// batch precompute (no parallel helper, no precompute gate).
// ============================================================================
void CoreEngine::ioThreadFunc(const QString& dbPath) {
    if (dbPath.isEmpty()) return;

    // Create dedicated DB connection for this thread
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "io_writer_db");
        db.setDatabaseName(dbPath);
        if (!db.open()) {
            qWarning() << "[IO] Failed to open database:" << dbPath;
            QSqlDatabase::removeDatabase("io_writer_db");
            return;
        }

        while (!m_ioStop.load()) {
            IOBatchPacket packet;
            {
                QMutexLocker locker(&m_ioMutex);
                while (m_ioQueue.isEmpty() && !m_ioStop.load()) {
                    m_ioCondition.wait(&m_ioMutex, 100);  // 100ms timeout
                }
                if (!m_ioQueue.isEmpty()) {
                    packet = m_ioQueue.dequeue();
                }
            }

            if (!packet.points.empty()) {
                db.transaction();
                QSqlQuery query(db);
                query.prepare("INSERT INTO point_history (point_index, planned_compensation_ns, "
                              "actual_error_ns, remaining_error_ns, task_type) VALUES (?, ?, ?, ?, ?)");
                for (const auto& pt : packet.points) {
                    query.addBindValue(pt.pointIndex);
                    query.addBindValue(pt.plannedCompensationNs);
                    query.addBindValue(pt.actualErrorNs);
                    query.addBindValue(pt.remainingErrorNs);
                    query.addBindValue(pt.taskType);
                    if (!query.exec()) {
                        qWarning() << "[IO] Batch write failed:" << query.lastError().text();
                    }
                }
                db.commit();

                // Update optimizer flush stats
                if (m_optimizer) {
                    m_optimizer->recordIOFlushStats(static_cast<int>(packet.points.size()));
                }
            }
        }

        // Final drain: process any remaining packets
        for (;;) {
            IOBatchPacket finalPacket;
            {
                QMutexLocker locker(&m_ioMutex);
                if (m_ioQueue.isEmpty()) break;
                finalPacket = m_ioQueue.dequeue();
            }
            if (finalPacket.points.empty()) continue;
            db.transaction();
            QSqlQuery query(db);
            query.prepare("INSERT INTO point_history (point_index, planned_compensation_ns, "
                          "actual_error_ns, remaining_error_ns, task_type) VALUES (?, ?, ?, ?, ?)");
            for (const auto& pt : finalPacket.points) {
                query.addBindValue(pt.pointIndex);
                query.addBindValue(pt.plannedCompensationNs);
                query.addBindValue(pt.actualErrorNs);
                query.addBindValue(pt.remainingErrorNs);
                query.addBindValue(pt.taskType);
                if (!query.exec()) {
                    qWarning() << "[IO] Final drain failed:" << query.lastError().text();
                }
            }
            db.commit();
            if (m_optimizer) {
                m_optimizer->recordIOFlushStats(static_cast<int>(finalPacket.points.size()));
            }
        }

        db.close();
    }
    QSqlDatabase::removeDatabase("io_writer_db");
}

void CoreEngine::startIOThread() {
    m_ioStop.store(false);
    while (!m_ioQueue.isEmpty()) m_ioQueue.dequeue();  // Clear stale data
    QString dbPath = m_optimizer ? m_optimizer->databasePath() : QString();
    if (dbPath.isEmpty()) return;
    m_ioThread = QThread::create([this, dbPath]() {
        ioThreadFunc(dbPath);
    });
    m_ioThread->start();
}

void CoreEngine::stopIOThread() {
    m_ioStop.store(true);
    m_ioCondition.wakeAll();
    if (m_ioThread) {
        if (m_ioThread->isRunning()) {
            m_ioThread->wait(10000);  // Allow time for final drain
            if (m_ioThread->isRunning()) {
                m_ioThread->terminate();
                m_ioThread->wait(1000);
            }
        }
        delete m_ioThread;
        m_ioThread = nullptr;
    }
}



// ============================================================================
// V0.0.10: executeTaskQueue — 三阶段执行架构（融合自V0.0.7.17 + V0.0.9）
// ============================================================================
// Phase 2 (热循环): waitUntil → SendInput → record error → collect → IO queue push
//   No formatSteadyTime, no addHistoricalPointDirect, no log, no flushPendingToDatabase
// Phase 2.5 (格式化): batch fill actualTimeStr/errorDisplayStr
// Phase 3 (后处理): optimizer batch learning + log batch write + performance summary
//
// V0.0.9 保留: 同步分批预计算(无并行helper)、窗口不最小化、增量刷新信号
// V0.0.7.17 恢复: 三阶段架构、独立IO线程、periodicRecalibrate()
// ============================================================================
void CoreEngine::executeTaskQueue(QVector<ClickEvent>& taskQueue, const QString& taskType) {
    int totalTasks = taskQueue.size();
    int executed = 0;
    QVector<double> allErrors;
    allErrors.reserve(totalTasks);

    // ================================================================
    // V0.0.14: CPU核心绑定 + 线程优先级
    // Zai.cpp 参考实现: SetThreadAffinityMask(core#2) + THREAD_PRIORITY_TIME_CRITICAL
    // ================================================================
#ifdef Q_OS_WIN
    bindWorkerToCore2();
    setWorkerPriorityTimeCritical();
    // V0.0.17 优化C: 混合绑核 — 热循环前升级为进程级绑核
    // Zai.cpp 使用进程级绑核，减少5-20µs最坏抖动
    bindProcessToCore2();
#endif

    // ================================================================
    // V0.0.15: PI闭环控制器初始化
    // 替代 V0.0.14 的无效 100ns 固定补偿和 running average 动态补偿
    // ================================================================
    m_closedLoopController.reset();

    // 测量 SendInput 基线延迟 (5次采样取中位数)
    int64_t baselineNs = m_closedLoopController.measureSendInputBaseline();

    // V0.0.17 优化B: CLC参数自调 — 根据基线自动调整KP/KI
    // 低负载(基线<50µs): KP=0.3/KI=0.1 减少首周期过冲
    // 高负载(基线≥50µs): KP=0.7/KI=0.2 加快收敛
    m_closedLoopController.autoTuneFromBaseline();

    // 加载历史优化补偿到控制器
    if (m_optimizer && !taskQueue.isEmpty()) {
        int pointCount = 0;
        for (const auto& evt : taskQueue) {
            if (evt.point + 1 > pointCount) pointCount = evt.point + 1;
        }
        std::vector<int64_t> histComp(pointCount, 0);
        for (int i = 0; i < pointCount; ++i) {
            histComp[i] = m_optimizer->getOptimizedCompensation(
                static_cast<size_t>(i), static_cast<size_t>(pointCount));
        }
        m_closedLoopController.setHistoricalCompensations(histComp.data(), histComp.size());
    }

    if (m_logger) {
        m_logger->info(QString::fromUtf8("🔧 [CLC] PI闭环初始化 | SendInput基线:%1µs | 点数:%2 | KP:%3 KI:%4")
            .arg(static_cast<double>(baselineNs) / 1000.0, 0, 'f', 1)
            .arg(taskQueue.isEmpty() ? 0 : (taskQueue.last().point + 1))
            .arg(m_closedLoopController.currentKP(), 0, 'f', 2)
            .arg(m_closedLoopController.currentKI(), 0, 'f', 2));
    }

    // ================================================================
    // V10.3.1: 多级批处理管线配置
    // ================================================================
    const int SQLITE_FLUSH_INTERVAL = m_flushInterval;  // V0.0.10: IO thread handles async
    static constexpr int YIELD_INTERVAL = 256;           // V0.0.17 优化A: 64→256, 减少让步频率4倍
                                                           // 每256次点击才让步一次，摊销Sleep抖动
    static constexpr int PRECOMPUTE_BATCH_SIZE = 256;    // V10.3.1: 预计算分批大小

    // V0.0.7 O1: 日志格式化辅助函数 (延迟到 Phase 3 使用)
    auto formatLogEntry = [](const ClickEvent& evt, const QString& type) -> QString {
        double eUs = static_cast<double>(evt.totalError.count()) / 1000.0;
        double cNs = static_cast<double>(evt.compensation.count());
        // Error severity icon — 6 levels (same as logClickEventDetail)
        QString icon;
        if (qAbs(eUs) <= 10.0) icon = QStringLiteral("💎");
        else if (qAbs(eUs) <= 50.0) icon = QStringLiteral("⚡");
        else if (qAbs(eUs) <= 100.0) icon = QStringLiteral("🎯");
        else if (qAbs(eUs) <= 1000.0) icon = QStringLiteral("🐢");
        else icon = QStringLiteral("🐌");
        QString compStr = evt.compensated
            ? QString("%1ns").arg(static_cast<int64_t>(cNs), -7)
            : QString("%1ns").arg(int64_t(0), -7);
        return QString("%1 %2 | 序列:%3 | 周期:%4 | 点:%5 | 坐标:(%6,%7) | 计划:%8 | 实际:%9 | 误差:%10 | 补偿:%11 | SendInput:%12")
            .arg(icon).arg(type)
            .arg(evt.index, 3).arg(evt.cycle + 1, 2).arg(evt.point + 1, 2)
            .arg(evt.x, 4).arg(evt.y, 4)
            .arg(evt.plannedTimeStr).arg(evt.actualTimeStr).arg(evt.errorDisplayStr)
            .arg(compStr)
            .arg(evt.sendInputOk ? QStringLiteral("✅") : QStringLiteral("❌"));
    };

    // 临时批量采样缓冲区 (按SQLite提交间隔分配大小)
    QVector<HistoricalCompensationPoint> pendingPoints;
    pendingPoints.reserve(SQLITE_FLUSH_INTERVAL);

    // V0.0.23 Optimization 1: 首次执行时延迟加载补偿数据
    ensureCompensationDataLoaded();

    // ================================================================
    // V0.0.10: Start dedicated IO thread for SQLite batch writes
    // Restored from V0.0.7.17 — async SQLite, hot loop zero blocking
    // ================================================================
    startIOThread();

    // ================================================================
    // V0.0.9: 同步分批预计算（保留，无并行helper，无precomputeProgress门）
    // ================================================================
#ifdef Q_OS_WIN
    SendInputPrecomputer precomputer;
    for (int batch = 0; batch < totalTasks; batch += PRECOMPUTE_BATCH_SIZE) {
        int batchEnd = qMin(batch + PRECOMPUTE_BATCH_SIZE, totalTasks);
        for (int i = batch; i < batchEnd; ++i) {
            ClickEvent& evt = taskQueue[i];
            if (!evt.sendInputOk) continue;
            evt.precomputedInputs = precomputer.precomputeForCoordinate(evt.x, evt.y);
            evt.sendInputOk = !evt.precomputedInputs.isEmpty();
        }
        if (batchEnd < totalTasks) {
            QThread::yieldCurrentThread();
        }
    }
#endif

    // ================================================================
    // V10.3.1: 自旋预热 — 稳定首帧延迟
    // ================================================================
#ifdef Q_OS_WIN
    {
        auto spinStart = steady_clock::now();
        auto spinTarget = spinStart + microseconds(500);
        while (steady_clock::now() < spinTarget) {
            _mm_pause();
        }
    }
#endif

    // ========================================================================
    // V0.0.10: 三阶段执行架构（融合自V0.0.7.17 + V0.0.9）
    // ========================================================================
    // Phase 2 (热循环): 仅做时序关键操作
    //   waitUntil → SendInput → 记录误差 → 收集原始数据 → IO队列推送
    //   跳过: optimizer处理、日志格式化、字符串拼接
    //   保留: 动态补偿running average (自包含, ~5ns/event)
    //
    // Phase 2.5 (格式化, ≤500ms): 批量填充 actualTimeStr/errorDisplayStr
    //   为后续 testActualDataReady 信号提供显示数据
    //
    // Phase 3 (后处理, Worker线程, 不阻塞UI): 重量操作
    //   optimizer批量学习、日志全量写入、性能统计
    //
    // V0.0.9 保留: 同步分批预计算(无并行helper)、窗口不最小化、增量刷新信号
    // V0.0.7.17 恢复: 三阶段架构、独立IO线程、periodicRecalibrate()
    //
    // 性能预估: Phase 2 单次事件 ~400µs (wait+click+record，零字符串零IO)
    // ========================================================================

    // ================================================================
    // Phase 2: Hot Loop — 仅时序关键操作
    // ================================================================
    while (executed < totalTasks && m_running.load()) {
        ClickEvent& evt = taskQueue[executed];

        if (!evt.sendInputOk) {
            executed++;
            continue;
        }

#ifdef Q_OS_WIN
        // V0.0.15: 使用 PI闭环控制器计算动态补偿
        // 替代 V0.0.14 的简化 running average (avgErr * 0.3)
        int64_t closedLoopCompNs = m_closedLoopController.getCompensationNs(
            evt.point, evt.cycle);
        auto adjustedWaitTime = evt.plannedTime - nanoseconds(closedLoopCompNs);

        // 记录实际使用的补偿值 (用于反馈)
        evt.compensation = nanoseconds(closedLoopCompNs);
        evt.compensated = true;

        try {
            PrecisionWait::waitUntil(adjustedWaitTime);
        } catch (...) {}

        auto actual_time = steady_clock::now();

        bool clickResult = false;
        try {
            UINT result = SendInput(
                static_cast<UINT>(evt.precomputedInputs.size()),
                evt.precomputedInputs.data(),
                sizeof(INPUT));
            clickResult = (result == evt.precomputedInputs.size());
        } catch (...) {
            clickResult = false;
        }

        // V0.0.17 优化E: swap替代clear消除拷贝
        // clear() 仅设置size=0不释放内存，但内部buffer仍保留
        // swap与空vector交换，立即释放内存，每事件减少约50ns
        { QVector<INPUT> emptyInputs; evt.precomputedInputs.swap(emptyInputs); }

        evt.actualTime = actual_time;
        evt.executed = true;
        evt.sendInputOk = clickResult;
        evt.totalError = duration_cast<nanoseconds>(actual_time - evt.plannedTime);
#else
        QThread::msleep(5);
        auto actual_time = steady_clock::now();
        evt.actualTime = actual_time;
        evt.executed = true;
        evt.sendInputOk = true;
        evt.totalError = duration_cast<nanoseconds>(actual_time - evt.plannedTime);
#endif

        if (evt.sendInputOk) {
            double errorUs = static_cast<double>(evt.totalError.count()) / 1000.0;
            allErrors.append(errorUs);

            // 收集原始采样数据 (内存 append，~5ns)
            // 不再调用 optimizer->addHistoricalPointDirect()
            // optimizer 学习延迟到 Phase 3 批量处理
            HistoricalCompensationPoint pt;
            pt.pointIndex = evt.point;
            pt.plannedCompensationNs = evt.compensation.count();
            pt.actualErrorNs = evt.totalError.count();
            pt.remainingErrorNs = evt.totalError.count() - evt.compensation.count();
            pt.taskType = taskType;
            pendingPoints.append(pt);

            // V0.0.15: 闭环反馈更新
            // 替代 V0.0.14 的 running average 动态补偿
            // PI控制器 + 逐点EMA 两路反馈，开销 ~10ns/event
            m_closedLoopController.updateFeedback(
                evt.point, evt.totalError.count(), evt.compensation.count());
        }

        executed++;
        m_nextExecuteIndex = executed;

        // 原始数据直接推送IO队列 (跳过 optimizer)
        // 每 SQLITE_FLUSH_INTERVAL 事件推送一次 pendingPoints
        if (executed % SQLITE_FLUSH_INTERVAL == 0 && !pendingPoints.isEmpty()) {
            IOBatchPacket packet;
            packet.points.assign(pendingPoints.begin(), pendingPoints.end());
            {
                QMutexLocker locker(&m_ioMutex);
                m_ioQueue.enqueue(std::move(packet));
            }
            m_ioCondition.wakeOne();
            pendingPoints.clear();
            pendingPoints.reserve(SQLITE_FLUSH_INTERVAL);
        }

        // V0.0.17 优化A: 自适应让步 — Sleep(0) + 升级机制
        // 旧方案: 每64次点击 Sleep(1) → 每次让步引入15.6µs抖动
        // 新方案: 每256次点击 Sleep(0) (仅放弃当前时间片，不强制等待)
        //         每4次让步(1024事件)才升级为 Sleep(1) (防止完全饥饿其他线程)
        //         摊销效果: 15.6µs/64events → 15.6µs/1024events ≈ 0.015µs/event
        // V0.0.10: 恢复 periodicRecalibrate() (抗温漂, ~2ns/事件, 99.99%空操作)
        if (executed % YIELD_INTERVAL == 0) {
#ifdef Q_OS_WIN
            SpinCalibrator::periodicRecalibrate();
            // 自适应升级: 每4次让步才使用Sleep(1)，其余用Sleep(0)
            if ((executed / YIELD_INTERVAL) % 4 == 0) {
                Sleep(1);   // 每1024事件: 完整让步，防止线程饥饿
            } else {
                Sleep(0);   // 每256事件(非4的倍数): 轻量让步，仅放弃当前时间片
            }
#else
            SpinCalibrator::periodicRecalibrate();
            QThread::yieldCurrentThread();
#endif
        }
    }
    // ========================= Phase 2 END =========================

    // V10.2.0: 循环后批量释放预计算内存
    // V0.0.17 优化E: swap替代shrink_to_fit，彻底释放内存
    for (auto& evt : taskQueue) {
        QVector<INPUT> emptyInputs;
        evt.precomputedInputs.swap(emptyInputs);  // 立即释放，无需shrink_to_fit
    }

#ifdef Q_OS_WIN
    // V0.0.17 优化C: 恢复进程亲和性掩码 (热循环结束)
    restoreProcessAffinity();
#endif

    // Push remaining raw data to IO queue
    if (!pendingPoints.isEmpty()) {
        IOBatchPacket packet;
        packet.points.assign(pendingPoints.begin(), pendingPoints.end());
        {
            QMutexLocker locker(&m_ioMutex);
            m_ioQueue.enqueue(std::move(packet));
        }
    }
    pendingPoints.clear();
    pendingPoints.shrink_to_fit();

    // Stop IO thread (drains queue, writes all raw data to SQLite)
    stopIOThread();
    QThread::yieldCurrentThread();

    // ================================================================
    // Phase 2.5: 批量格式化 — 填充 actualTimeStr / errorDisplayStr
    // ================================================================
    // V0.0.25-fix P0: formatSteadyTime 秒级缓存 — 与 generateAllTasks 一致
    // ========================================================================
    // 问题: Phase 2.5 对每个已执行事件单独调用 formatSteadyTime(evt.actualTime)，
    //   每次调用涉及 TimeAnchor::steadyToSystem + system_clock::to_time_t + localtime_s。
    //   对于1000+事件，1000+次 localtime_s 调用耗时 5-15ms (Worker线程额外延迟)。
    //
    // 方案: 与 generateAllTasks() 的 V0.0.22 Fix D 相同 — 同一秒内的事件共享
    //   "HH:MM:SS" 字符串，仅拼接毫秒部分。
    //   典型场景: 500pts×4cycles, 点间延迟20ms → 50点/秒
    //   2000事件 → ~40次 localtime_s → 节省98%调用
    //
    // 性能对比:
    //   旧方案: N次 localtime_s → 1000+次 → 5-15ms
    //   新方案: ~N/50次 localtime_s → ~20-40次 → <1ms
    // ========================================================================
    {
        int64_t lastTimeT = -1;       // 上一次格式化的 time_t 值
        QString lastTimeBase;         // 上一次格式化的 "HH:MM:SS" 部分

        for (auto& evt : taskQueue) {
            if (evt.executed && evt.actualTimeStr.isEmpty()) {
                double errorUs = static_cast<double>(evt.totalError.count()) / 1000.0;
                evt.errorDisplayStr = QString("%1µs").arg(errorUs, 10, 'f', 1);

                // V0.0.25-fix P0: 秒级缓存 formatSteadyTime — 减少 localtime_s 调用
                {
                    auto system_tp = TimeAnchor::steadyToSystem(evt.actualTime);
                    auto time = system_clock::to_time_t(system_tp);
                    auto us_since_epoch = duration_cast<microseconds>(system_tp.time_since_epoch());
                    auto ms_part = duration_cast<milliseconds>(us_since_epoch) % 1000;

                    if (time != lastTimeT) {
                        // 秒级变化 → 重新格式化 "HH:MM:SS" 部分
                        tm localTm{};
#ifdef Q_OS_WIN
                        localtime_s(&localTm, &time);
#else
                        localtime_r(&time, &localTm);
#endif
                        lastTimeBase = QString("%1:%2:%3")
                            .arg(localTm.tm_hour, 2, 10, QChar('0'))
                            .arg(localTm.tm_min, 2, 10, QChar('0'))
                            .arg(localTm.tm_sec, 2, 10, QChar('0'));
                        lastTimeT = time;
                    }
                    // 毫秒拼接 — 零 localtime_s 调用
                    evt.actualTimeStr = lastTimeBase + QString(".%1")
                        .arg(static_cast<int>(ms_part.count()), 3, 10, QChar('0'));
                }
            }
        }
    }

    // ================================================================
    // Phase 3: 后处理 — 重量操作 (Worker线程执行，不阻塞UI)
    // ================================================================

    // 3a) Optimizer 批量学习 (替代热循环中的逐次 addHistoricalPointDirect)
    //     lazySort 仅触发一次（批量排序 vs 散布在热循环中的多次触发）
    if (m_optimizer) {
        m_optimizer->resetFlushStats();
        for (const auto& evt : taskQueue) {
            if (evt.executed && evt.sendInputOk) {
                HistoricalCompensationPoint pt;
                pt.pointIndex = evt.point;
                pt.plannedCompensationNs = evt.compensation.count();
                pt.actualErrorNs = evt.totalError.count();
                pt.remainingErrorNs = evt.totalError.count() - evt.compensation.count();
                pt.taskType = taskType;
                m_optimizer->addHistoricalPointDirect(pt);
            }
        }
        // drainPendingPoints 返回处理后的数据，直接丢弃
        // (原始数据已由 IO 线程在 Phase 2 中写入 SQLite)
        m_optimizer->drainPendingPoints();
        m_optimizer->flushSummary();
    }

    // 3b) 日志全量写入 (异步队列，不阻塞)
    if (m_logger) {
        m_logger->beginBatchMode(taskQueue.size());
        for (const auto& e : taskQueue) {
            if (e.sendInputOk && e.executed) {
                m_logger->batchInfo(formatLogEntry(e, taskType));
            }
        }
        m_logger->endBatchMode();
    }

    // 3c) 性能统计汇总 (需要全量 allErrors)
    logPerformanceSummary(allErrors, taskType);

    // 3d) V0.0.15: 闭环控制器状态日志 (诊断)
    if (m_logger) {
        m_logger->info(QString::fromUtf8("🔧 [CLC] PI闭环终态 | I项:%1µs | 末误差:%2µs | 动态补偿:%3µs | 基线:%4µs")
            .arg(m_closedLoopController.integralTermUs(), 0, 'f', 1)
            .arg(m_closedLoopController.lastErrorUs(), 0, 'f', 1)
            .arg(static_cast<double>(m_closedLoopController.currentDynamicCompensationNs()) / 1000.0, 0, 'f', 1)
            .arg(static_cast<double>(m_closedLoopController.sendInputBaselineNs()) / 1000.0, 0, 'f', 1));
        // 逐点EMA状态 (最多显示8个点)
        int maxPt = 0;
        for (const auto& evt : taskQueue) {
            if (evt.point + 1 > maxPt) maxPt = evt.point + 1;
        }
        int showPts = std::min(maxPt, 8);
        QStringList ptEmaStrs;
        for (int i = 0; i < showPts; ++i) {
            double ema = m_closedLoopController.pointEmaUs(i);
            ptEmaStrs << QString("P%1:%2µs").arg(i).arg(ema, 0, 'f', 1);
        }
        m_logger->info(QString::fromUtf8("🔧 [CLC] 逐点EMA | %1%2")
            .arg(ptEmaStrs.join(" | "))
            .arg(maxPt > 8 ? QString(" | ...共%1点").arg(maxPt) : QString()));
    }
}


// ============================================================================
// performWarmup — kept for backward compat, delegates to doWarmup
// ============================================================================
void CoreEngine::performWarmup() {
    doWarmup();
}

// ============================================================================
// Execute test — refactored to use executeTaskQueue()
// Runs on dedicated worker thread.
// ============================================================================
void CoreEngine::executeTest() {
    if (m_running.load()) return;
    if (m_coordinates.isEmpty()) {
        emit statusMessage(QStringLiteral("错误: 未设置坐标序列"));
        return;
    }
    if (m_delays.isEmpty()) {
        emit statusMessage(QStringLiteral("错误: 未设置延迟序列"));
        return;
    }

    // V10: Competition lock — reject if test would overlap daily task window
    {
        qint64 testDuration = 0;
        if (checkTestDailyConflict(testDuration)) {
            emit testRejectedByDailyConflict(testDuration);
            return;
        }
    }

    m_running = true;
    m_stats = TaskStats();
    // V10.2.1b: generateAllTasks() 不再在主线程调用
    m_stats.elapsedMs = 0;  // V10.2.1b: elapsed time, will be set by worker thread
    // 已移到 Worker 线程中执行，避免 500+ 点 × 4 循环 = 2000 次
    // formatSteadyTime() + calculatePointCompensation() 阻塞 GUI

    // V0.0.16: 日志优化 — TEST开始时记录全部任务参数
    // 采纳主UI ParamArea的参数格式，日志中完整输出坐标和延迟序列(不缩略)
    if (m_logger) {
        m_logger->info(QString("🧪 TEST开始"));
        m_logger->info(QString("  TRIGGER: %1  OFFSET: %2%3ms  Pts:%4 Dly:%5 Rpt:%6@%7ms")
            .arg(m_triggerTime)
            .arg(m_offset >= 0 ? "+" : "")
            .arg(m_offset)
            .arg(m_coordinates.size())
            .arg(m_delays.size())
            .arg(m_repeatCount)
            .arg(m_repeatInterval));
        // 完整坐标序列(不缩略)
        QStringList coordStrs;
        for (const auto& p : m_coordinates) {
            coordStrs << QString("[%1,%2]").arg(static_cast<int>(p.x())).arg(static_cast<int>(p.y()));
        }
        m_logger->info(QString("  COORDS(%1): %2")
            .arg(m_coordinates.size())
            .arg(coordStrs.isEmpty() ? QStringLiteral("(empty)") : coordStrs.join("→")));
        // 完整延迟序列(不缩略)
        QStringList delayStrs;
        for (int d : m_delays) delayStrs << QString::number(d);
        m_logger->info(QString("  DELAYS(%1): %2")
            .arg(m_delays.size())
            .arg(delayStrs.isEmpty() ? QStringLiteral("(empty)") : delayStrs.join("→")));
    }

    auto* worker = new QThread;

    connect(worker, &QThread::started, this, [this, worker]() {
        // V10.2.1b: 在 Worker 线程中生成任务表（消除主线程阻塞）
        // generateAllTasks / formatSteadyTime / calculatePointCompensation
        // 对于 500pts×4cycles=2000 events, 主线程执行需 100-300ms
        generateAllTasks();

        // V10.2.1b: 记录任务执行总耗时（包含任务生成+执行+后处理）
        QElapsedTimer totalTimer;
        totalTimer.start();

        // Setup: optimizer → thread priority → calibrate → warmup
        MicrosecondOptimizer optimizer;
        optimizer.optimizeForExecution();

#ifdef Q_OS_WIN
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
#endif

        SpinCalibrator::calibrate();
        doWarmup();

        // Execute using unified engine
        executeTaskQueue(m_tasks, "TEST");

        // Compute final stats from executed events
        m_stats.totalTasks = m_tasks.size();
        // V0.0.3B-fix3: 收集误差用于计算标准差
        QVector<double> allErrorsForStats;
        for (const auto& evt : m_tasks) {
            if (evt.executed && evt.sendInputOk) {
                m_stats.successCount++;
                double err = static_cast<double>(evt.totalError.count()) / 1000.0;
                allErrorsForStats.append(err);
                m_stats.avgErrorUs += err;
                if (m_stats.minErrorUs == 0 || qAbs(err) < qAbs(m_stats.minErrorUs))
                    m_stats.minErrorUs = err;
                if (qAbs(err) > qAbs(m_stats.maxErrorUs))
                    m_stats.maxErrorUs = err;
            } else if (evt.executed) {
                m_stats.failCount++;
            }
        }
        m_stats.executedTasks = m_tasks.size();
        if (m_stats.successCount > 0) {
            m_stats.avgErrorUs /= m_stats.successCount;
        }

        // Record compensation history
        {
            m_totalRunCount++;
            CompensationRecord rec;
            rec.runNumber = m_totalRunCount;
            rec.totalEvents = m_stats.totalTasks;
            rec.successCount = m_stats.successCount;
            rec.failCount = m_stats.failCount;
            rec.avgErrorUs = m_stats.avgErrorUs;
            rec.minErrorUs = m_stats.minErrorUs;
            rec.maxErrorUs = m_stats.maxErrorUs;
            
            // V0.0.3B-fix3: 计算标准差和离散系数
            if (allErrorsForStats.size() > 1) {
                double variance = 0.0;
                for (double err : allErrorsForStats) {
                    double diff = err - m_stats.avgErrorUs;
                    variance += diff * diff;
                }
                variance /= allErrorsForStats.size();
                rec.stdDevUs = std::sqrt(variance);
                rec.cvPercent = (m_stats.avgErrorUs != 0) 
                    ? (rec.stdDevUs / std::abs(m_stats.avgErrorUs) * 100.0) 
                    : 0.0;
            }
            
            rec.firstPointCompNs = m_firstPointCompensation;
            // V0.0.15: 记录闭环控制器状态
            rec.sendInputBaselineUs = static_cast<double>(m_closedLoopController.sendInputBaselineNs()) / 1000.0;
            rec.piIntegralUs = m_closedLoopController.integralTermUs();
            rec.piLastCompUs = static_cast<double>(m_closedLoopController.currentDynamicCompensationNs()) / 1000.0;
            rec.timestamp = m_tasks.isEmpty() ? "" : m_tasks.first().actualTimeStr;
            m_compensationHistory.append(rec);
            if (m_compensationHistory.size() > 50) {
                m_compensationHistory.remove(0, m_compensationHistory.size() - 50);
            }
            // V10: Persist to database
            saveCompensationRun(rec);
        }

        // V10.2.1b: 记录执行总耗时（从 generateAllTasks 到 restoreSettings）
        m_stats.elapsedMs = totalTimer.elapsed();

        optimizer.restoreSettings();

        m_running = false;

        // ====================================================================
        // ====================================================================
        // V0.0.6: 增量刷新 — 替代全量 testDisplayReady
        // ====================================================================
        // 旧方案(V10.2.1): Worker线程调用 getTaskDisplayLines() 全量格式化
        //   → emit testDisplayReady(QStringList) → 主线程 setTaskTable() 全量重建
        //   → 200行 × 9列 = 1800个 QTableWidgetItem 销毁+创建 → UI卡顿
        //
        // 新方案(V0.0.6): Worker线程调用 getTaskActualRows() 提取轻量行数据
        //   → emit testActualDataReady(QVector<TaskActualRow>)
        //   → 主线程 updateTaskActualColumns() 仅 setText 修改已有单元格
        //   → 200行 × 3~4列 = 600~800次 setText → 零 alloc/dealloc → 不卡
        //
        // isManualTrigger = true: T键手动执行 → S1场景 → TYPE列改为"TEST"
        // ====================================================================
        QVector<TaskActualRow> actualRows = getTaskActualRows(m_tasks);
        emit testActualDataReady(actualRows, true);  // TEST执行总是T键触发，isManualTrigger=true

        // ====================================================================
        // V0.0.22 Fix A: 执行后摘要更新 — 替代全量 taskTableUpdated 重建
        // ====================================================================
        // 旧方案: emit taskTableUpdated(getTaskDisplayLines())
        //   → 主线程 setTaskTable() 全量重建 → 2000行×9列=18000次堆分配 → 卡顿50-100ms
        //
        // 新方案: emit taskTableSummaryUpdated(summaryQueue, summarySpan)
        //   → 主线程 updateTaskTableSummary() 仅修改1-2个汇总单元格 → <1ms
        //
        // 原理: 增量刷新(testActualDataReady)已更新所有数据单元格(实际时间/误差/PreGen)
        //   底部汇总行("任务队列: ... | 总跨度: ...")是唯一需要额外更新的部分
        // ====================================================================
        {
            QString summaryQueue = QString::fromUtf8("任务队列: %1 事件 | 已执行: %2 | SendInput 预计算: ✅ 全部")
                .arg(m_tasks.size())
                .arg(m_tasks.size());
            QString summarySpan;
            if (m_tasks.size() >= 2) {
                summarySpan = QString::fromUtf8("总跨度: %1 | 开始: %2 | 结束: %3")
                    .arg(formatDurationMs(m_totalDurationMs))
                    .arg(m_tasks.first().plannedTimeStr)
                    .arg(m_tasks.last().plannedTimeStr);
            }
            emit taskTableSummaryUpdated(summaryQueue, summarySpan);
        }

        emit testExecutionComplete(m_stats);
        emit statusMessage(QString::fromUtf8("[OK] Test done: OK=%1 F=%2 avg=%3us %4ms")
            .arg(m_stats.successCount)
            .arg(m_stats.failCount)
            .arg(m_stats.avgErrorUs, 0, 'f', 1)
            .arg(m_stats.elapsedMs));

        worker->quit();
    });

    connect(worker, &QThread::finished, worker, &QThread::deleteLater);
    worker->start();
}

// ============================================================================
// DAILY MONITOR
// ============================================================================
void CoreEngine::startDailyMonitor() {
    if (m_dailyMonitorThread && m_dailyMonitorThread->isRunning()) return;

    updateNextTriggerTime();
    generateDailyTasksForTrigger();
    m_dailyMonitorStop = false;
    m_currentDate = QDate::currentDate();

    m_dailyMonitorThread = QThread::create([this]() {
        dailyMonitorThreadFunc();
    });
    m_dailyMonitorThread->setObjectName("DailyMonitor");

    m_countdownTimer->start();
    m_dailyMonitorThread->start();

    emit statusMessage(QStringLiteral("DAILY监控已启动"));
}

// V0.0.3B: Robust stop-wait-destroy pattern (Opt #5)
void CoreEngine::stopDailyMonitor() {
    m_dailyMonitorStop = true;
    if (m_countdownTimer) m_countdownTimer->stop();
    if (m_dailyMonitorThread) {
        if (m_dailyMonitorThread->isRunning()) {
            m_dailyMonitorThread->wait(5000);  // V0.0.3B: increased from 3000 to 5000
            if (m_dailyMonitorThread->isRunning()) {
                // Last resort: force terminate if still running
                m_dailyMonitorThread->terminate();
                m_dailyMonitorThread->wait(1000);
            }
        }
        delete m_dailyMonitorThread;
        m_dailyMonitorThread = nullptr;
    }
    m_dailyRunning = false;
}

bool CoreEngine::isDailyMonitoring() const {
    return m_dailyMonitorThread && m_dailyMonitorThread->isRunning();
}

void CoreEngine::dailyMonitorThreadFunc() {
#ifdef Q_OS_WIN
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
#endif

    while (!m_dailyMonitorStop.load()) {
        if (m_dailyRunning.load() || m_running.load()) {
            QThread::msleep(10);
            continue;
        }

        QDate today = QDate::currentDate();
        if (today != m_currentDate) {
            m_currentDate = today;
            emit statusMessage(QStringLiteral("[Daily] 新的一天，重置触发标志"));
            updateNextTriggerTime();
            generateDailyTasksForTrigger();
        }

        if (m_dailyParametersChanged.load()) {
            m_dailyParametersChanged = false;
            refreshTriggerTime();
            generateDailyTasksForTrigger();
            // V0.0.7.16: 参数变更=新任务部署，重置当天已执行标志
            // H→T修改触发时间后，当天应按新时间重新触发
            m_todayTriggered = false;
        }

        if (!m_dailyTasksPreGenerated) {
            QThread::msleep(100);
            continue;
        }

        if (m_todayTriggered.load()) {
            QThread::msleep(1000);
            continue;
        }

        steady_clock::time_point nextTrigger;
        {
            QMutexLocker locker(&m_dataMutex);
            nextTrigger = m_nextTriggerTime;
        }
        auto now = steady_clock::now();
        auto remaining = nextTrigger - now;
        auto remainingMs = duration_cast<milliseconds>(remaining).count();

        if (remainingMs > 1000) {
            QThread::msleep(1000);
        } else if (remainingMs > 100) {
            QThread::msleep(10);
        } else if (remainingMs > 10) {
            QThread::msleep(1);
        } else {
#ifdef Q_OS_WIN
            LARGE_INTEGER freq = {};
            QueryPerformanceFrequency(&freq);
            LARGE_INTEGER start = {};
            QueryPerformanceCounter(&start);

            int64_t target_ns = static_cast<int64_t>(
                duration_cast<nanoseconds>(nextTrigger.time_since_epoch()).count());
            int64_t start_ns = static_cast<int64_t>(
                duration_cast<nanoseconds>(now.time_since_epoch()).count());
            int64_t delta_ns = target_ns - start_ns;

            double target_ticks = static_cast<double>(start.QuadPart)
                + (static_cast<double>(delta_ns) * static_cast<double>(freq.QuadPart)) / 1e9;

            while (!m_dailyMonitorStop.load()) {
                LARGE_INTEGER current = {};
                QueryPerformanceCounter(&current);
                if (static_cast<double>(current.QuadPart) >= target_ticks) break;
                _mm_pause();
            }
#else
            while (!m_dailyMonitorStop.load() && steady_clock::now() < nextTrigger) {
                QThread::usleep(10);
            }
#endif
        }

        if (m_dailyMonitorStop.load()) break;
        if (m_todayTriggered.load()) continue;
        if (!m_dailyTasksPreGenerated) continue;

        now = steady_clock::now();
        if (now >= nextTrigger) {
            m_todayTriggered = true;
            m_dailyRunning = true;

            emit dailyTriggered(QStringLiteral("[Alarm] 触发时间到达，开始今天的任务"));
            emit statusMessage(QStringLiteral("[Run] 执行DAILY队列任务中..."));

            // V0.0.16: 日志优化 — DAILY触发时记录全部任务参数
            // 采纳主UI ParamArea的参数格式，日志中完整输出坐标和延迟序列(不缩略)
            if (m_logger) {
                m_logger->info(QString("📅 DAILY触发"));
                m_logger->info(QString("  TRIGGER: %1  OFFSET: %2%3ms  Pts:%4 Dly:%5 Tasks:%6")
                    .arg(m_triggerTime)
                    .arg(m_offset >= 0 ? "+" : "")
                    .arg(m_offset)
                    .arg(m_coordinates.size())
                    .arg(m_delays.size())
                    .arg(m_dailyTasks.size()));
                // 完整坐标序列(不缩略)
                QStringList coordStrs;
                for (const auto& p : m_coordinates) {
                    coordStrs << QString("[%1,%2]").arg(static_cast<int>(p.x())).arg(static_cast<int>(p.y()));
                }
                m_logger->info(QString("  COORDS(%1): %2")
                    .arg(m_coordinates.size())
                    .arg(coordStrs.isEmpty() ? QStringLiteral("(empty)") : coordStrs.join("→")));
                // 完整延迟序列(不缩略)
                QStringList delayStrs;
                for (int d : m_delays) delayStrs << QString::number(d);
                m_logger->info(QString("  DELAYS(%1): %2")
                    .arg(m_delays.size())
                    .arg(delayStrs.isEmpty() ? QStringLiteral("(empty)") : delayStrs.join("→")));
            }

            // V0.0.3 fix: Create worker QThread on main thread (not from daily monitor thread)
            // QMetaObject::invokeMethod with Qt::QueuedConnection ensures this runs on main thread
            QMetaObject::invokeMethod(this, [this]() {
                auto* worker = new QThread;

                connect(worker, &QThread::started, this, [this, worker]() {
                    MicrosecondOptimizer optimizer;
                    optimizer.optimizeForExecution();

#ifdef Q_OS_WIN
                    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
#endif

                    SpinCalibrator::calibrate();
                    doWarmup();

                    // V10.2.1b: 记录 DAILY 执行总耗时
                    QElapsedTimer dailyTimer;
                    dailyTimer.start();

                    m_running = true;
                    executeTaskQueue(m_dailyTasks, "DAILY");
                    m_running = false;

                    optimizer.restoreSettings();

                    TaskStats dailyStats;
                    dailyStats.elapsedMs = dailyTimer.elapsed();
                    // V0.0.3B-fix3: 收集误差用于计算标准差
                    QVector<double> dailyErrorsForStats;
                    for (const auto& evt : m_dailyTasks) {
                        if (evt.executed && evt.sendInputOk) {
                            dailyStats.successCount++;
                            double err = static_cast<double>(evt.totalError.count()) / 1000.0;
                            dailyErrorsForStats.append(err);
                            dailyStats.avgErrorUs += err;
                        } else if (evt.executed) {
                            dailyStats.failCount++;
                        }
                    }
                    dailyStats.executedTasks = m_dailyTasks.size();
                    dailyStats.totalTasks = m_dailyTasks.size();
                    if (dailyStats.successCount > 0) {
                        dailyStats.avgErrorUs /= dailyStats.successCount;
                    }

                    // V10: Record and persist daily compensation history
                    for (double err : dailyErrorsForStats) {
                        if (dailyStats.minErrorUs == 0 || qAbs(err) < qAbs(dailyStats.minErrorUs))
                            dailyStats.minErrorUs = err;
                        if (qAbs(err) > qAbs(dailyStats.maxErrorUs))
                            dailyStats.maxErrorUs = err;
                    }
                    {
                        m_totalRunCount++;
                        CompensationRecord dRec;
                        dRec.runNumber = m_totalRunCount;
                        dRec.totalEvents = dailyStats.totalTasks;
                        dRec.successCount = dailyStats.successCount;
                        dRec.failCount = dailyStats.failCount;
                        dRec.avgErrorUs = dailyStats.avgErrorUs;
                        dRec.minErrorUs = dailyStats.minErrorUs;
                        dRec.maxErrorUs = dailyStats.maxErrorUs;
                        
                        // V0.0.3B-fix3: 计算标准差和离散系数
                        if (dailyErrorsForStats.size() > 1) {
                            double variance = 0.0;
                            for (double err : dailyErrorsForStats) {
                                double diff = err - dailyStats.avgErrorUs;
                                variance += diff * diff;
                            }
                            variance /= dailyErrorsForStats.size();
                            dRec.stdDevUs = std::sqrt(variance);
                            dRec.cvPercent = (dailyStats.avgErrorUs != 0) 
                                ? (dRec.stdDevUs / std::abs(dailyStats.avgErrorUs) * 100.0) 
                                : 0.0;
                        }
                        
                        dRec.firstPointCompNs = m_firstPointCompensation;
                        // V0.0.15: 记录闭环控制器状态
                        dRec.sendInputBaselineUs = static_cast<double>(m_closedLoopController.sendInputBaselineNs()) / 1000.0;
                        dRec.piIntegralUs = m_closedLoopController.integralTermUs();
                        dRec.piLastCompUs = static_cast<double>(m_closedLoopController.currentDynamicCompensationNs()) / 1000.0;
                        dRec.timestamp = m_dailyTasks.isEmpty() ? "" : m_dailyTasks.first().actualTimeStr;
                        m_compensationHistory.append(dRec);
                        if (m_compensationHistory.size() > 50) {
                            m_compensationHistory.remove(0, m_compensationHistory.size() - 50);
                        }
                        saveCompensationRun(dRec);
                    }

                    m_dailyRunning = false;
                    refreshTriggerTime();

                    // ====================================================================
                    // V0.0.6: 增量刷新 — DAILY (S2场景)
                    // ====================================================================
                    // DAILY执行是定时自动触发 → S2场景
                    // 刷新: col4(实际时间) + col5(误差) + col8(PreGen)
                    // 不刷新 TYPE 列 (保持原有 DAILY 标识)
                    // ====================================================================
                    QVector<TaskActualRow> dailyActualRows = getTaskActualRows(m_dailyTasks);
                    emit dailyActualDataReady(dailyActualRows);

                    // ====================================================================
                    // V0.0.22 Fix A: DAILY执行后摘要更新 — 替代全量 dailyTaskTableUpdated 重建
                    // ====================================================================
                    // 同 TEST 路径：增量刷新已更新所有数据单元格，
                    // 只需更新底部汇总行
                    // ====================================================================
                    {
                        QString summaryQueue = QString::fromUtf8("任务队列: %1 事件 | 已执行: %2 | SendInput 预计算: ✅ 全部")
                            .arg(m_dailyTasks.size())
                            .arg(m_dailyTasks.size());
                        QString summarySpan;
                        if (m_dailyTasks.size() >= 2) {
                            summarySpan = QString::fromUtf8("总跨度: %1 | 开始: %2 | 结束: %3")
                                .arg(formatDurationMs(m_totalDurationMs))
                                .arg(m_dailyTasks.first().plannedTimeStr)
                                .arg(m_dailyTasks.last().plannedTimeStr);
                        }
                        emit dailyTableSummaryUpdated(summaryQueue, summarySpan);
                    }

                    emit dailyCompleted(dailyStats);
                    emit statusMessage(QString::fromUtf8("[OK] DAILY done! OK=%1 FAIL=%2 avg=%3us %4ms")
                        .arg(dailyStats.successCount)
                        .arg(dailyStats.failCount)
                        .arg(dailyStats.avgErrorUs, 0, 'f', 1)
                        .arg(dailyStats.elapsedMs));

                    worker->quit();
                });

                connect(worker, &QThread::finished, worker, &QThread::deleteLater);
                worker->start();
            });
        }
    }
}

// ============================================================================
// generateDailyTasksForTrigger — DAILY 任务表生成
//
// 与 generateAllTasks(TEST) 共享相同算法，区别在于 triggerTime 的取值:
//   triggerTime = m_nextTriggerTime = NextOccurrence(H, M, S) + offset
//
// 因此 DAILY 的 plannedTime 展开为:
//   plannedTime[k][p] = NextOccurrence(H,M,S) + offset
//                       + k × (TSD + interval) + cumulativeDelays[p]
//
// 其中 offset 已烘焙进 m_nextTriggerTime（通过 setTriggerTime 调用
// getNextTriggerTime(H, M, S, offset) 实现）。
// =============================================================================
// V0.0.3B: Protect DAILY task generation data consistency (Opt #6)
void CoreEngine::generateDailyTasksForTrigger() {
    QMutexLocker locker(&m_dataMutex);
    m_dailyTasks.clear();

    if (m_coordinates.isEmpty() || m_delays.isEmpty()) {
        m_dailyTasksPreGenerated = false;
        return;
    }

    int pointCount = m_coordinates.size();
    QVector<int> adaptedDelays = adaptDelays(m_delays, pointCount);

    QVector<qint64> cumulativeDelays;
    qint64 runningSum = 0;
    for (int d : adaptedDelays) {
        runningSum += d;
        cumulativeDelays.append(runningSum);
    }
    qint64 totalSeqDelay = cumulativeDelays.isEmpty() ? 0 : cumulativeDelays.last();

    auto start_time = m_nextTriggerTime;

    int sequenceNumber = 1;
    m_dailyTasks.reserve(m_repeatCount * pointCount);

    // V0.0.22 Fix D: 秒级缓存 formatSteadyTime (同 generateAllTasks)
    int64_t lastTimeT = -1;
    QString lastTimeBase;

    for (int iter = 0; iter < m_repeatCount; ++iter) {
        for (int pt = 0; pt < pointCount; ++pt) {
            ClickEvent evt;
            evt.index = sequenceNumber;
            evt.cycle = iter;
            evt.point = pt;
            evt.x = static_cast<int>(m_coordinates[pt].x());
            evt.y = static_cast<int>(m_coordinates[pt].y());

            evt.plannedTime = start_time
                + milliseconds(static_cast<qint64>(iter) * (totalSeqDelay + m_repeatInterval))
                + milliseconds(pt < cumulativeDelays.size() ? cumulativeDelays[pt] : 0);

            evt.compensation = calculatePointCompensation(pt, pointCount);
            if (evt.compensation.count() != 0) {
                evt.waitTime = evt.plannedTime - evt.compensation;
                evt.compensated = true;
            } else {
                evt.waitTime = evt.plannedTime;
            }

            // V0.0.22 Fix D: 秒级缓存 formatSteadyTime
            {
                auto system_tp = TimeAnchor::steadyToSystem(evt.plannedTime);
                auto time = system_clock::to_time_t(system_tp);
                auto us_since_epoch = duration_cast<microseconds>(system_tp.time_since_epoch());
                auto ms_part = duration_cast<milliseconds>(us_since_epoch) % 1000;

                if (time != lastTimeT) {
                    tm localTm{};
#ifdef Q_OS_WIN
                    localtime_s(&localTm, &time);
#else
                    localtime_r(&time, &localTm);
#endif
                    lastTimeBase = QString("%1:%2:%3")
                        .arg(localTm.tm_hour, 2, 10, QChar('0'))
                        .arg(localTm.tm_min, 2, 10, QChar('0'))
                        .arg(localTm.tm_sec, 2, 10, QChar('0'));
                    lastTimeT = time;
                }
                evt.plannedTimeStr = lastTimeBase + QString(".%1")
                    .arg(static_cast<int>(ms_part.count()), 3, 10, QChar('0'));
            }

            evt.actualTimeStr = "";
            evt.errorDisplayStr = "------------";
            evt.executed = false;

#ifdef Q_OS_WIN
            evt.sendInputOk = true;  // Mark as valid — will precompute during execution
#endif

            m_dailyTasks.append(evt);
            ++sequenceNumber;
        }
    }

    m_dailyTasksPreGenerated = true;
    emit dailyTaskTableUpdated(getTaskDisplayLinesForQueue(m_dailyTasks));
}

// ============================================================================
// V0.0.7.15: ensureDailyScheduleGenerated — G键按需生成DAILY计划表
//
// 设计原则:
//   G键(SCHEDULE表)的计划时间应基于 TRIGGER TIME（确定性时间），
//   而非 steady_clock::now()（每次按键时刻不同）。
//
//   因此 G键不应调用 generateAllTasks()（TEST用，基于 now），
//   而应使用 generateDailyTasksForTrigger()（DAILY用，基于 TRIGGER TIME）。
//
// 行为:
//   - m_dailyTasksPreGenerated == false → 生成DAILY计划（首次或参数变更后）
//   - m_dailyTasksPreGenerated == true  → 直接返回，不刷新（避免重复按G漂移时间）
//
// 使用 refreshTriggerTime() 而非 updateNextTriggerTime():
//   refreshTriggerTime() 仅重新计算 m_nextTriggerTime，不重置 m_todayTriggered
//   避免G键误触发DAILY二次执行
// ============================================================================
void CoreEngine::ensureDailyScheduleGenerated() {
    if (m_dailyTasksPreGenerated.load()) return;
    refreshTriggerTime();
    generateDailyTasksForTrigger();
}

// ============================================================================
// getTaskDisplayLinesForQueue
// V0.0.3B-fix3: 增加"总跨度"汇总行
// ============================================================================
QStringList CoreEngine::getTaskDisplayLinesForQueue(const QVector<ClickEvent>& queue) const {
    QStringList lines;
    if (queue.isEmpty()) {
        lines << QStringLiteral("任务队列: 空");
        return lines;
    }

    size_t eventCount = static_cast<size_t>(queue.size());
    size_t executedCount = 0;
    bool allPrecomputed = true;
    for (const auto& evt : queue) {
        if (evt.executed) executedCount++;
        if (!evt.sendInputOk) { allPrecomputed = false; break; }
    }

    lines << QString::fromUtf8("任务队列: %1 事件 | 已执行: %2 | SendInput 预计算: %3")
        .arg(eventCount)
        .arg(executedCount)
        .arg(allPrecomputed ? QStringLiteral("✅ 全部") : QStringLiteral("⚠️ 部分"));

    // V10.1 FIFO: Truncate display for large queues
    const int TRUNCATE_THRESHOLD = 200;
    const int TRUNCATE_SHOW = 50;

    if (queue.size() <= TRUNCATE_THRESHOLD) {
        for (const auto& evt : queue) {
            lines << evt.displayLine();
        }
    } else {
        for (int i = 0; i < TRUNCATE_SHOW && i < queue.size(); ++i) {
            lines << queue[i].displayLine();
        }
        lines << QString::fromUtf8("  ... 省略 %1 事件 (共%2事件, 仅显示首尾各%3条) ...")
            .arg(queue.size() - TRUNCATE_SHOW * 2)
            .arg(queue.size())
            .arg(TRUNCATE_SHOW);
        int startLast = qMax(TRUNCATE_SHOW, queue.size() - TRUNCATE_SHOW);
        for (int i = startLast; i < queue.size(); ++i) {
            lines << queue[i].displayLine();
        }
    }
    
    // V0.0.3B-fix3: 增加"总跨度"汇总行
    if (queue.size() >= 2) {
        // 计算时间跨度
        auto firstTime = queue.first().plannedTime;
        auto lastTime = queue.last().plannedTime;
        auto durationNs = duration_cast<nanoseconds>(lastTime - firstTime);
        qint64 durationMs = duration_cast<milliseconds>(durationNs).count();
        
        lines << QString::fromUtf8("总跨度: %1 | 开始: %2 | 结束: %3")
            .arg(formatDurationMs(durationMs))
            .arg(queue.first().plannedTimeStr)
            .arg(queue.last().plannedTimeStr);
    }
    
    return lines;
}

// ============================================================================
// formatSteadyTime
// ============================================================================
QString CoreEngine::formatSteadyTime(const steady_clock::time_point& tp) {
    // V0.0.14: 使用 TimeAnchor 转换，避免每次重新采样 now_steady/now_system 引入的抖动
    // 旧方案: 每次调用读取 steady_clock::now() + system_clock::now()，两次读取间有时间差，
    //         且 time_point_cast<milliseconds> 截断纳秒精度，导致最多 ±1ms 的显示误差。
    // 新方案: 使用 TimeAnchor::steadyToSystem() 原子锚点转换，零抖动 + 微秒级精度。
    auto system_tp = TimeAnchor::steadyToSystem(tp);
    auto time = system_clock::to_time_t(system_tp);
    // 使用微秒级精度取毫秒部分，避免 time_point_cast<milliseconds> 的截断误差
    auto us_since_epoch = duration_cast<microseconds>(system_tp.time_since_epoch());
    auto ms_part = duration_cast<milliseconds>(us_since_epoch) % 1000;

    tm localTm{};
#ifdef Q_OS_WIN
    localtime_s(&localTm, &time);
#else
    localtime_r(&time, &localTm);
#endif

    return QString("%1:%2:%3.%4")
        .arg(localTm.tm_hour, 2, 10, QChar('0'))
        .arg(localTm.tm_min, 2, 10, QChar('0'))
        .arg(localTm.tm_sec, 2, 10, QChar('0'))
        .arg(static_cast<int>(ms_part.count()), 3, 10, QChar('0'));
}

// ============================================================================
// Hack mode setters
// ============================================================================
void CoreEngine::markDailyParametersChanged() {
    m_dailyParametersChanged = true;
}

void CoreEngine::hackSetTime(const QString& time) {
    setTriggerTime(time);
    markDailyParametersChanged();
    emit statusMessage(QStringLiteral("触发时间已设置: ") + time);
}

void CoreEngine::hackSetDelays(const QString& delayStr) {
    QVector<int> newDelays;
    QStringList parts = delayStr.split(",");
    for (const auto& part : parts) {
        bool ok = false;
        int val = part.trimmed().toInt(&ok);
        if (ok) newDelays.append(val);
    }
    if (!newDelays.isEmpty()) {
        m_delays = newDelays;
        syncDelaysToCoords();
        emit statusMessage(QString::fromUtf8("延迟序列已设置: %1个值 (自动同步坐标数)")
            .arg(m_delays.size()));
    } else {
        emit statusMessage(QStringLiteral("错误: 无效的延迟格式"));
    }
}

void CoreEngine::hackSetOffset(int offsetMs) {
    if (offsetMs < -10000 || offsetMs > 10000) {
        emit statusMessage(QStringLiteral("错误: 偏移范围 -10000~+10000"));
        return;
    }
    setOffset(offsetMs);
    markDailyParametersChanged();
    emit statusMessage(QStringLiteral("偏移已设置: ") + QString::number(offsetMs) + "ms");
}

void CoreEngine::hackSetCoordinates(const QVector<QPointF>& coords) {
    setCoordinates(coords);
    syncDelaysToCoords();
    markDailyParametersChanged();
    if (isParamsComplete(m_coordinates, m_delays, m_repeatCount)) {
        generateAllTasks(Silent);  // Hack模式参数设置不触发日志
    }
}

// ============================================================================
// V10.2.0: hackSetCoordinatesBatch — 批量模式设置坐标
// 不触发单次config save，由调用方beginBatch/endBatch统一保存
// ============================================================================
void CoreEngine::hackSetCoordinatesBatch(const QVector<QPointF>& coords) {
    setCoordinatesInternal(coords);
    syncDelaysToCoords();
    markDailyParametersChanged();
    if (isParamsComplete(m_coordinates, m_delays, m_repeatCount)) {
        generateAllTasks(Silent);  // 批量坐标设置不触发日志
    }
}

// ============================================================================
// V10.2.0: 内部坐标设置 — 更新内存+config数据，不触发单独的config save
// ============================================================================
void CoreEngine::setCoordinatesInternal(const QVector<QPointF>& coords) {
    m_coordinates = coords;
    QStringList coordStrs;
    for (const auto& p : coords) {
        coordStrs << QString("%1,%2").arg(static_cast<int>(p.x())).arg(static_cast<int>(p.y()));
    }
    ConfigManager::instance().set("coordinates", coordStrs.join(" "));
    // set() 在batch模式下不save，由endBatch()统一保存
}

void CoreEngine::setDelaysInternal(const QVector<int>& delays) {
    m_delays = delays;
    QStringList delayStrs;
    for (int d : delays) delayStrs << QString::number(d);
    ConfigManager::instance().set("delays", delayStrs.join(","));
    // set() 在batch模式下不save，由endBatch()统一保存
}

// ============================================================================
// V10: syncDelaysToCoords — unified delay-coordinate sync
// Fills/truncates delays to match coordinate count. Default 20ms if empty.
// ============================================================================
void CoreEngine::syncDelaysToCoords() {
    if (m_coordinates.isEmpty()) return;

    if (m_delays.isEmpty()) {
        m_delays.fill(20, m_coordinates.size());
    } else if (m_delays.size() < m_coordinates.size()) {
        int lastDelay = m_delays.last();
        while (m_delays.size() < m_coordinates.size()) {
            m_delays.append(lastDelay);
        }
    } else if (m_delays.size() > m_coordinates.size()) {
        m_delays.resize(m_coordinates.size());
    }

    setDelays(m_delays);
    markDailyParametersChanged();
    if (isParamsComplete(m_coordinates, m_delays, m_repeatCount)) {
        generateAllTasks(Silent);  // 延迟同步不触发日志
    }
}

// ============================================================================
// V10: checkTestDailyConflict — check if test execution would conflict with daily
// Returns true if conflict detected, sets durationMs to estimated test duration
// ============================================================================
bool CoreEngine::checkTestDailyConflict(qint64& durationMs) const {
    durationMs = m_totalDurationMs;
    if (!m_dailyTasksPreGenerated || m_todayTriggered.load()) return false;
    if (!isDailyMonitoring()) return false;
    if (m_coordinates.isEmpty() || m_delays.isEmpty() || m_repeatCount <= 0) return false;

    auto now = steady_clock::now();
    auto testEndTime = now + milliseconds(m_totalDurationMs + 5000);
    auto safeMargin = m_nextTriggerTime - milliseconds(5000);
    return testEndTime > safeMargin;
}

void CoreEngine::hackSetRepeat(int count, int intervalMs) {
    setRepeat(count, intervalMs);
    markDailyParametersChanged();
}

void CoreEngine::hackSetFirstPointCompensation(int ns) {
    setFirstPointCompensation(ns);
    markDailyParametersChanged();
    emit statusMessage(QStringLiteral("首点补偿已设置: ") + QString::number(ns) + "ns");
}

// ============================================================================
// State queries
// ============================================================================
QString CoreEngine::triggerTime() const { return m_triggerTime; }
int CoreEngine::offset() const { return m_offset; }
QVector<QPointF> CoreEngine::coordinates() const { return m_coordinates; }
QVector<int> CoreEngine::delays() const { return m_delays; }
int CoreEngine::repeatCount() const { return m_repeatCount; }
int CoreEngine::repeatInterval() const { return m_repeatInterval; }
TaskStats CoreEngine::taskStats() const { return m_stats; }

int CoreEngine::dailyTaskCount() const { return m_dailyTasks.size(); }
int CoreEngine::testTaskCount() const { return m_tasks.size(); }
bool CoreEngine::isRunning() const { return m_running.load(); }
int CoreEngine::firstPointCompensation() const { return m_firstPointCompensation; }

// V0.0.16: 获取CLC闭环控制器的SendInput基线延迟(µs)
// 若CLC尚未执行(基线=0)，返回0表示"Auto(未测量)"
// 若已执行过，返回实测基线值(典型5-200µs)
// UI ParamArea使用此值显示"CLC: Auto"或"CLC: 200.0µs"
double CoreEngine::clcBaselineUs() const {
    return static_cast<double>(m_closedLoopController.sendInputBaselineNs()) / 1000.0;
}

QString CoreEngine::countdownString() const {
    if (!isDailyMonitoring() || m_todayTriggered.load()) {
        return QStringLiteral("--:--:--");
    }
    steady_clock::time_point triggerTime;
    {
        QMutexLocker locker(&m_dataMutex);
        triggerTime = m_nextTriggerTime;
    }
    auto now = steady_clock::now();
    auto remaining = triggerTime - now;
    auto remainingMs = duration_cast<milliseconds>(remaining).count();
    if (remainingMs <= 0) {
        return QStringLiteral("00:00:00");
    }
    int hours = static_cast<int>(remainingMs / 3600000);
    int mins = static_cast<int>((remainingMs % 3600000) / 60000);
    int secs = static_cast<int>((remainingMs % 60000) / 1000);
    return QString("%1:%2:%3")
        .arg(hours, 2, 10, QChar('0'))
        .arg(mins, 2, 10, QChar('0'))
        .arg(secs, 2, 10, QChar('0'));
}

// ============================================================================
// Compensation history
// V0.0.3B-fix3: 增加标准差、离散系数统计
// ============================================================================
QStringList CoreEngine::getCompensationHistory() const {
    // V0.0.23 Optimization 1: 确保补偿数据已加载（H-H键查看历史时触发）
    const_cast<CoreEngine*>(this)->ensureCompensationDataLoaded();

    QStringList lines;
    lines << QStringLiteral("补偿历史 / Timing History");
    // V0.0.16-fix: 每个信息项独立输出，不再寄生拼接，避免DisplayArea汇总行重复
    lines << QString::fromUtf8("总运行次数: %1").arg(m_totalRunCount);
    // V0.0.16: CLC列替代Comp列
    // V0.0.15及之前: Comp列显示firstPointCompensation(固定100ns), 无实际意义
    // V0.0.16: CLC列显示PI闭环终态动态补偿(µs), 反映实际闭环控制效果
    // CLC动态补偿 = KP*lastError + KI*integralTerm, 即PI控制器输出
    // 典型值: 100-400µs (远大于旧的100ns=0.1µs)
    lines << QString::fromUtf8("CLC基线: %1")
        .arg(m_firstPointCompensation == 0
            ? QStringLiteral("Auto (闭环自动测量)")
            : QStringLiteral("%1ns (手动)").arg(m_firstPointCompensation));
    lines << QString::fromUtf8("智能学习样本: %1条").arg(optimizerHistorySize());
    lines << QString::fromUtf8("记录保留: 最近50次");

    if (m_compensationHistory.isEmpty()) {
        lines << "";
        lines << QStringLiteral("  (无记录 — 运行测试后自动记录)");
        lines << "";
    } else {
        // V0.0.16: Comp(ns)列 → CLC(µs)列 + 基线(µs)列
        // 列宽: Run#=6, Time=13, OK=5, Total=5, Avg=10, Min=10, Max=10, StdDev=8, CV%=6, CLC=8, Baseline=8
        constexpr int W_OK = 5;
        constexpr int W_TOT = 5;

        QString header = QString("  %1 | %2 | %3/%4 | %5 | %6 | %7 | %8 | %9 | %10 | %11 | %12")
            .arg("Run#", -6)
            .arg("Timestamp", -13)
            .arg("OK", W_OK)
            .arg("Total", W_TOT)
            .arg("Avg(us)", -10)
            .arg("Min(us)", -10)
            .arg("Max(us)", -10)
            .arg("StdDev", -8)
            .arg("CV%", -6)
            .arg("CLC(us)", -8)
            .arg("Base(us)", -8);

        // V0.0.16: 数据行 — CLC列显示PI闭环终态动态补偿(µs), Base列显示SendInput基线(µs)
        // CLC = PI控制器输出 = KP*lastError + KI*integralTerm
        // Base = 首次执行前实测的SendInput系统调用延迟
        auto fmtRow = [&](const auto& r) -> QString {
            return QString("  %1 | %2 | %3/%4 | %5 | %6 | %7 | %8 | %9 | %10 | %11 | %12")
                .arg(r.runNumber, 6)
                .arg(r.timestamp, -13)
                .arg(r.successCount, W_OK)
                .arg(r.totalEvents, W_TOT)
                .arg(r.avgErrorUs, 10, 'f', 1)
                .arg(r.minErrorUs, 10, 'f', 1)
                .arg(r.maxErrorUs, 10, 'f', 1)
                .arg(r.stdDevUs, 8, 'f', 1)
                .arg(r.cvPercent, 6, 'f', 1)
                .arg(r.piLastCompUs, 8, 'f', 1)
                .arg(r.sendInputBaselineUs, 8, 'f', 1);
        };

        // Compute separator from actual max row width
        qsizetype maxRowLen = header.length();
        for (const auto& rec : m_compensationHistory) {
            QString row = fmtRow(rec);
            if (row.length() > maxRowLen) maxRowLen = row.length();
        }

        QString sepLine = QString(static_cast<int>(maxRowLen), '-');

        lines << header;
        lines << sepLine;

        for (const auto& rec : m_compensationHistory) {
            lines << fmtRow(rec);
        }
        lines << sepLine;
    }

    return lines;
}

// ============================================================================
// Export / optimizer history queries
// ============================================================================
bool CoreEngine::exportCompensationHistory(const QString& filePath) const {
    // V0.0.23 Optimization 1: 确保补偿数据已加载（导出历史时触发）
    const_cast<CoreEngine*>(this)->ensureCompensationDataLoaded();

    if (m_optimizer && m_optimizer->getHistorySize() > 0) {
        return m_optimizer->exportHistoryToFile(filePath);
    }
    return false;
}

size_t CoreEngine::optimizerHistorySize() const {
    return m_optimizer ? m_optimizer->getHistorySize() : 0;
}

// ============================================================================
// Format helpers
// ============================================================================
QString CoreEngine::formatDurationMs(qint64 ms) const {
    if (ms < 1000) return QString("%1ms").arg(ms);
    else if (ms < 60000) return QString("%1s").arg(ms / 1000.0, 0, 'f', 1);
    else return QString("%1m%2s").arg(ms / 60000).arg((ms % 60000) / 1000);
}

QString CoreEngine::formatPlannedTimeMs(qint64 msOffset) const {
    QTime trigger = QTime::fromString(m_triggerTime, "HH:mm:ss");
    if (!trigger.isValid()) return "--:--:--.---";
    QDateTime base(QDate::currentDate(), trigger);
    if (base <= QDateTime::currentDateTime()) base = base.addDays(1);
    return base.addMSecs(msOffset).toString("HH:mm:ss.zzz");
}

// ============================================================================
// V9: Clock adjustment detected — regenerate task schedules
// ============================================================================
void CoreEngine::onClockAdjustmentDetected() {
    if (m_logger) {
        m_logger->info(QStringLiteral("[ClockMonitor] System clock jump detected, regenerating task schedules"));
    }
    regenerateTaskSchedules();
}

// ============================================================================
// V9: Regenerate task schedules based on current system time
// Called after NTP sync or clock jump detection
// V0.0.7.15: 仅刷新 DAILY 计划，不再调用 generateAllTasks(Silent)
//   TEST 计划应在 T 键执行时由 executeTest() 内部重新生成，
//   NTP/时钟跳变不应提前刷新 TEST 计划时间（TEST 基于 steady_clock::now()，与系统时钟无关）
// ============================================================================
void CoreEngine::regenerateTaskSchedules() {
    // V0.0.3: Guard against concurrent access — skip if any execution is running
    // (m_tasks/m_dailyTasks are being read by worker thread)
    if (m_running.load() || m_dailyRunning.load()) {
        if (m_logger) {
            m_logger->warning(QStringLiteral("[Regen] Skipped: execution in progress (running=%1 daily=%2)")
                .arg(m_running.load()).arg(m_dailyRunning.load()));
        }
        return;
    }

    // Recalculate trigger time with current system clock
    refreshTriggerTime();
    generateDailyTasksForTrigger();
    // V0.0.7.15: 移除 generateAllTasks(Silent)
    // TEST计划仅在T键(executeTest)执行时生成，不受NTP/时钟跳变影响
}

// ============================================================================
// V10: Persistence helpers — delegate to SmartCompensationOptimizer
// ============================================================================
// V0.0.23 Optimization 1: 延迟加载补偿数据
// 首次调用时才初始化SQLite并加载历史数据，避免启动时阻塞主线程
void CoreEngine::ensureCompensationDataLoaded() {
    if (m_compensationDataLoaded) return;
    m_compensationDataLoaded = true;
    loadCompensationData();
}

void CoreEngine::loadCompensationData() {
    if (m_optimizer) {
        // V0.0.3B-fix6: 数据库名称与程序名一致
        QString dbName = QString("/%1_compensation.db").arg(QCoreApplication::applicationName());
        m_optimizer->initPersistence(QCoreApplication::applicationDirPath() + dbName);
        
        // V0.0.3B-fix6: 从 config.ini 读取批处理刷新间隔
        // 默认 250 条，可手动修改 INI 文件调整
        int batchInterval = ConfigManager::instance().get("batchFlushInterval", 250).toInt();
        batchInterval = qMax(50, qMin(batchInterval, 5000));  // 安全范围: 50~5000
        m_optimizer->setBatchInsertCount(batchInterval);
        
        m_optimizer->loadFromDatabase();
        auto records = m_optimizer->loadRunRecords();
        m_compensationHistory.clear();
        for (const auto& r : records) {
            CompensationRecord rec;
            rec.runNumber = r["run_number"].toInt();
            rec.totalEvents = r["total_events"].toInt();
            rec.successCount = r["success_count"].toInt();
            rec.failCount = r["fail_count"].toInt();
            rec.avgErrorUs = r["avg_error_us"].toDouble();
            rec.minErrorUs = r["min_error_us"].toDouble();
            rec.maxErrorUs = r["max_error_us"].toDouble();
            rec.firstPointCompNs = r["first_point_comp_ns"].toInt();
            rec.timestamp = r["timestamp"].toString();
            m_compensationHistory.append(rec);
        }
        m_totalRunCount = m_compensationHistory.isEmpty() ? 0 : m_compensationHistory.last().runNumber;
    }
}

void CoreEngine::saveCompensationRun(const CompensationRecord& rec) {
    if (m_optimizer) {
        m_optimizer->saveRunRecord(rec.runNumber, rec.totalEvents, rec.successCount, rec.failCount,
            rec.avgErrorUs, rec.minErrorUs, rec.maxErrorUs,
            rec.firstPointCompNs, rec.timestamp);
    }
}

