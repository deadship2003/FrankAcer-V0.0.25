#ifndef CORE_ENGINE_H
#define CORE_ENGINE_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QPointF>
#include <QDateTime>
#include <QMutex>
#include <QTimer>
#include <QThread>
#include <QWaitCondition>
#include <QQueue>
#include <atomic>
#include <chrono>

#include "SmartCompensationOptimizer.h"
#include "ClosedLoopController.h"
#include "AppDefs.h"
#include "SystemClockMonitor.h"
#include "TimeAnchor.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX  // V0.0.16-fix: 防止Windows.h定义min/max宏污染std::min/std::max
#endif
#include <windows.h>
#endif

using namespace std::chrono;

struct ClickEvent {
    int index;
    int cycle;
    int point;

    steady_clock::time_point plannedTime;
    steady_clock::time_point waitTime;
    steady_clock::time_point actualTime;
    nanoseconds totalError{0};
    nanoseconds compensation{0};

    QString plannedTimeStr;
    QString actualTimeStr;
    QString errorDisplayStr;

    int x = 0, y = 0;
    bool sendInputOk = false;
    bool executed = false;
    bool compensated = false;

#ifdef Q_OS_WIN
    QVector<INPUT> precomputedInputs;
    LONG absoluteX = 0, absoluteY = 0;
#endif

    ClickEvent() = default;
    QString displayLine() const;
};

struct TaskStats {
    int totalTasks = 0;
    int executedTasks = 0;
    int successCount = 0;
    int failCount = 0;
    double avgErrorUs = 0.0;
    double minErrorUs = 0.0;
    double maxErrorUs = 0.0;
    qint64 elapsedMs = 0;  // V10.2.1b: 任务执行总耗时（Worker线程中测量）
};

// Compensation/timing history — one entry per test execution
struct CompensationRecord {
    int runNumber = 0;          // Run index (1-based)
    int totalEvents = 0;        // Total events in this run
    int successCount = 0;       // Successful clicks
    int failCount = 0;          // Failed clicks
    double avgErrorUs = 0.0;    // Average error in microseconds
    double minErrorUs = 0.0;    // Min error
    double maxErrorUs = 0.0;    // Max error
    // V0.0.3B-fix3: 增加离散度统计指标
    double stdDevUs = 0.0;      // Standard deviation (标准差)
    double cvPercent = 0.0;     // Coefficient of Variation (离散系数百分比)
    double dynamicCompNs = 0.0; // Dynamic compensation applied (ns)
    int firstPointCompNs = 0;   // First point compensation (ns)
    // V0.0.15: 闭环控制器状态记录
    double sendInputBaselineUs = 0.0; // SendInput基线延迟 (µs)
    double piIntegralUs = 0.0;        // PI控制器I项终态 (µs)
    double piLastCompUs = 0.0;        // PI控制器末次输出 (µs)
    QString timestamp;          // When this run started
};

class EnhancedLogger;

class CoreEngine : public QObject {
    Q_OBJECT
public:
    explicit CoreEngine(QObject *parent = nullptr);
    ~CoreEngine();

    // Logger injection (must call before executeTest/startDailyMonitor)
    void setLogger(EnhancedLogger* logger);

    // V0.0.25-fix6: Set warmup click positions (client area center to avoid title-bar double-click)
    void setWarmupPositions(const QVector<QPoint>& positions);

    // Configuration setters
    void setTriggerTime(const QString& time);
    void setOffset(int offsetMs);
    void setCoordinates(const QVector<QPointF>& coords);
    void setDelays(const QVector<int>& delays);
    void setRepeat(int count, int intervalMs);
    void setFirstPointCompensation(int compensationNs);
    // Actions
    void reload();
    void saveConfig();
    void executeTest();
    // Task generation (LogMode::Normal = write log, LogMode::Silent = suppress log)
    enum LogMode { Normal, Silent };
    void generateAllTasks(LogMode mode = Normal);
    QStringList getTaskDisplayLines() const;

    // A key: Show DAILY task plan + execution results
    QStringList getDailyTaskDisplayLines() const;

    // M key: Show TEST task plan + execution results
    QStringList getTestTaskDisplayLines() const;

    // V0.0.7.15: G键专用 — 按需生成DAILY计划表（基于TRIGGER TIME，不基于当前时刻）
    // 仅在 m_dailyTasksPreGenerated==false 时生成，重复按G不会刷新计划时间
    void ensureDailyScheduleGenerated();

    // V0.0.14: G键重置TimeAnchor — 重新采样 steady/system 时钟锚点
    // Zai.cpp 参考实现: G键触发 TimeAnchor::reset() + SpinCalibrator::resetSmoothing()
    void resetTimeAnchor();

    // ========================================================================
    // V0.0.6/V0.0.6.1: 增量刷新数据结构 — 替代全量 setTaskTable 重建
    // ========================================================================
    // 执行完成后，表格已经通过 G 键预生成。只需更新实际执行结果列。
    // 每行仅需传递变更字段的值，主线程直接 setText 刷新，零销毁/创建。
    //
    // 两种场景的刷新范围:
    //   S1: G表 + T键手动 → col3(计划时间) + col4(实际时间) + col5(误差) + col7(TYPE→TEST) + col8(PreGen)
    //   S2: G表 + 定时自动 → col4(实际时间) + col5(误差) + col8(PreGen)
    // ========================================================================
    struct TaskActualRow {
        int row;                        // 行号 (0-based)
        QString actualTimeStr;          // col4: 实际时间
        QString errorDisplayStr;        // col5: 误差
        QString plannedTimeStr;         // col3: 计划时间 (S1场景需要刷新，T键执行后可能重新生成)
        bool sendInputOk;               // col8: PreGen 实际结果
        // V0.0.25-fix P1: 新增 errorUs 数值字段，消除主线程字符串反解析
        // 问题: updateTaskActualColumns() 中误差颜色检测需将 errorDisplayStr 反解析为 double:
        //   errStr.replace("µs", "").trimmed().toDouble(&ok) → 每行1次字符串替换+转换
        //   1000+行 → 1000+次 replace + toDouble → 主线程额外开销 2-5ms
        // 方案: 在 Worker 线程中直接传递数值，主线程零解析开销
        double errorUs = 0.0;           // col5: 误差数值(µs)，用于颜色判断
    };

    // 生成增量刷新数据 (轻量, 仅提取执行后变更的字段)
    QVector<TaskActualRow> getTaskActualRows(const QVector<ClickEvent>& queue) const;

    // Daily trigger
    void startDailyMonitor();
    void stopDailyMonitor();
    bool isDailyMonitoring() const;

    // V9: Clock adjustment handling
    void onClockAdjustmentDetected();

    // V9: Task schedule regeneration (called after NTP sync or clock jump)
    void regenerateTaskSchedules();

    // State queries
    QString triggerTime() const;
    int offset() const;
    QVector<QPointF> coordinates() const;
    QVector<int> delays() const;
    int repeatCount() const;
    int repeatInterval() const;
    TaskStats taskStats() const;
    bool isRunning() const;
    QString countdownString() const;
    int firstPointCompensation() const;
    // V0.0.16: 获取CLC闭环控制器的SendInput基线延迟(µs)
    // 用于UI ParamArea显示"CLC: Auto(200.0µs)"替代无效的"COMP: 100ns"
    double clcBaselineUs() const;
    // V10.3: 任务队列计数查询（用于状态栏同步）
    int dailyTaskCount() const;
    int testTaskCount() const;

    // Hack mode setters
    void hackSetTime(const QString& time);
    void hackSetDelays(const QString& delayStr);
    void hackSetOffset(int offsetMs);
    void hackSetCoordinates(const QVector<QPointF>& coords);
    // V10.2.0: 批量设置坐标+同步延迟（不触发单次config save，由调用方beginBatch/endBatch）
    void hackSetCoordinatesBatch(const QVector<QPointF>& coords);
    void hackSetRepeat(int count, int intervalMs);
    void hackSetFirstPointCompensation(int ns);

    // V10: Unified delay-coordinate sync
    void syncDelaysToCoords();

    // V10: Test-Daily competition lock check
    bool checkTestDailyConflict(qint64& durationMs) const;

    // Compensation/timing history
    QStringList getCompensationHistory() const;
    bool exportCompensationHistory(const QString& filePath) const;
    size_t optimizerHistorySize() const;

signals:
    void paramsChanged();
    void taskTableUpdated(const QStringList& lines);
    void dailyTaskTableUpdated(const QStringList& lines);
    // ========================================================================
    // V10.2.1 防假死核心技术: Worker线程预格式化显示行
    // ========================================================================
    // 问题: 执行完大量点击任务(500+点)后，主线程调用 getTaskDisplayLines()
    //       进行大量 QString 格式化拼接，阻塞 GUI 事件循环导致 Windows
    //       "未响应"。
    //
    // 方案: Worker线程完成任务执行后，在同一Worker线程中预格式化显示行，
    //       通过 testDisplayReady / dailyDisplayReady 信号将 QStringList
    //       直接传递给主线程。主线程仅需调用轻量的 setTaskTable(lines)
    //       赋值，完全不涉及重计算。
    //
    // 优势对比(旧方案 QTimer::singleShot(0)):
    //   旧方案: Worker完成 → emit taskTableUpdated → 主线程
    //           QTimer::singleShot(0) → 延迟后主线程再次调用
    //           getTestTaskDisplayLines() 做重复的字符串格式化 → 依然卡
    //   新方案: Worker完成 → Worker线程做格式化 → emit testDisplayReady
    //           → 主线程直接 setTaskTable() → 零重计算，不卡
    //
    // 技术来源: 用户提供的《UI假死修复方案参考.txt》中"Worker线程承担
    //           全部重计算，UI线程只接收信号刷新"的核心思想启发
    // ========================================================================
    void testDisplayReady(const QStringList& lines);      // Worker线程预格式化的TEST结果显示行
    void dailyDisplayReady(const QStringList& lines);     // Worker线程预格式化的DAILY结果显示行
    // ========================================================================
    // V0.0.6: 增量刷新信号 — 替代全量 testDisplayReady/dailyDisplayReady
    // ========================================================================
    // 信号携带轻量的 QVector<TaskActualRow> (每行仅5个字段)，
    // 而非 QStringList 全量显示行 (每行包含完整的 displayLine 格式化文本)。
    // 主线程接收后直接修改已有 QTableWidgetItem 的文本，零销毁/创建。
    //
    // isManualTrigger: 区分 S1 (T键, TYPE→TEST, 刷新col3) 和 S2 (自动执行, TYPE不变)
    // ========================================================================
    void testActualDataReady(const QVector<TaskActualRow>& rows, bool isManualTrigger);
    void dailyActualDataReady(const QVector<TaskActualRow>& rows);
    void testExecutionComplete(const TaskStats& stats);
    // ========================================================================
    // V0.0.22 Fix A: 执行后摘要更新信号 — 替代全量 taskTableUpdated 重建
    // ========================================================================
    // 问题: 执行完成后 emit taskTableUpdated(getTaskDisplayLines()) 触发
    //   setTaskTable() 全量重建表格，销毁+创建 N×9 个 QTableWidgetItem，
    //   2000行 × 9列 = 18000次堆分配，主线程卡顿 50-100ms。
    //
    // 方案: 增量刷新(testActualDataReady)已更新所有数据单元格，
    //   只需更新底部汇总行("任务队列"+"总跨度")即可。
    //   新信号 taskTableSummaryUpdated 只携带汇总信息，
    //   主线程调用 updateTaskTableSummary() 仅修改1-2个单元格，零卡顿。
    // ========================================================================
    void taskTableSummaryUpdated(const QString& summaryQueue, const QString& summarySpan);
    // 同理: DAILY执行后摘要更新
    void dailyTableSummaryUpdated(const QString& summaryQueue, const QString& summarySpan);
    void statusMessage(const QString& msg);
    void countdownUpdated(const QString& countdown);
    void configSaved();
    void reloaded();
    void dailyTriggered(const QString& msg);
    void dailyCompleted(const TaskStats& stats);
    void executionProgress(int executed, int total, double lastErrorUs);
    void clockAdjustmentDetected();  // V9: emitted when SystemClockMonitor detects drift
    void testRejectedByDailyConflict(qint64 durationMs);  // V10: competition lock

private:
    QString m_triggerTime = FRANKACER_DEFAULT_TRIGGER_TIME;
    int m_offset = FRANKACER_DEFAULT_OFFSET;
    QVector<QPointF> m_coordinates;
    QVector<int> m_delays;
    int m_repeatCount = 1;
    int m_repeatInterval = 0;
    int m_firstPointCompensation = FRANKACER_DEFAULT_FIRST_POINT_COMP;  // V0.0.16: default=0, CLC自动测量基线替代无效100ns
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_dailyRunning{false};
    QVector<ClickEvent> m_tasks;
    QVector<ClickEvent> m_dailyTasks;
    TaskStats m_stats;
    qint64 m_totalDurationMs = 0;
    int m_nextExecuteIndex = 0;
    int m_flushInterval = FRANKACER_DEFAULT_BATCH_FLUSH;  // V0.0.10: IO thread handles async, restore 256 (V0.0.6.1)

    QThread* m_dailyMonitorThread = nullptr;
    std::atomic<bool> m_dailyMonitorStop{false};
    steady_clock::time_point m_nextTriggerTime;
    QDate m_currentDate;
    std::atomic<bool> m_todayTriggered{false};
    std::atomic<bool> m_dailyTasksPreGenerated{false};
    std::atomic<bool> m_dailyParametersChanged{true};

    QTimer* m_countdownTimer = nullptr;

    // Compensation/timing history
    QVector<CompensationRecord> m_compensationHistory;
    int m_totalRunCount = 0;

    // Smart compensation optimizer (per-point historical learning)
    mutable SmartCompensationOptimizer* m_optimizer = nullptr;  // V10.1: mutable for lazy-sort in const methods

    // V0.0.15: PI闭环控制器 (替代无效的100ns固定补偿)
    ClosedLoopController m_closedLoopController;

    EnhancedLogger* m_logger = nullptr;

    // V0.0.3B: Thread safety — shared data mutex
    mutable QMutex m_dataMutex;
    // V0.0.3B: Reload exclusivity mutex
    QMutex m_reloadMutex;

    // V9: System clock monitor for detecting external time changes
    SystemClockMonitor* m_clockMonitor = nullptr;

    // V0.0.25-fix6: Warmup click positions — client area center (avoid title-bar double-click)
    // Fallback uses screen center when positions not set
    QVector<QPoint> m_warmupPositions;
    bool m_warmupPositionSet = false;

    // ====================================================================
    // V0.0.10: Dedicated IO thread for SQLite batch writes (restored from V0.0.7.17)
    // ====================================================================
    // V0.0.10 fusion: IO thread restored, parallel precompute NOT restored (V0.0.9 sync precompute kept)
    struct IOBatchPacket {
        std::vector<HistoricalCompensationPoint> points;
    };
    QQueue<IOBatchPacket> m_ioQueue;
    QMutex m_ioMutex;
    QWaitCondition m_ioCondition;
    std::atomic<bool> m_ioStop{false};
    QThread* m_ioThread = nullptr;
    void ioThreadFunc(const QString& dbPath);
    void startIOThread();
    void stopIOThread();

    void doWarmup();
    void logClickEventDetail(const ClickEvent& evt, const QString& taskType);
    void logPerformanceSummary(const QVector<double>& allErrors, const QString& taskType);

    nanoseconds calculatePointCompensation(int pointIndex, int totalPoints) const;
    // V0.0.14: systemToSteady 改用 TimeAnchor (支持G键重置)
    // Zai.cpp 参考实现: TimeAnchor::systemToSteady()
    static steady_clock::time_point systemToSteady(const system_clock::time_point& systemTp);
    steady_clock::time_point getNextTriggerTime(int hour, int minute, int second, int millisecond = 0) const;
    static QString formatSteadyTime(const steady_clock::time_point& tp);

#ifdef Q_OS_WIN
    // V0.0.14: CPU核心绑定 #2 + 线程优先级 TIME_CRITICAL
    // Zai.cpp 参考实现: SetThreadAffinityMask(core#2) + SetThreadPriority(TIME_CRITICAL)
    static void bindWorkerToCore2();
    static void setWorkerPriorityTimeCritical();
    // V0.0.17 优化C: 混合绑核 — 进程级绑核 (热循环专用)
    // 热循环前 bindProcessToCore2() 升级为进程级绑核，结束后 restoreProcessAffinity() 恢复
    // 比纯线程级绑核减少5-20µs最坏抖动 (参考Zai.cpp进程级绑核方案)
    static DWORD_PTR m_savedProcessAffinity;
    static void bindProcessToCore2();
    static void restoreProcessAffinity();
#endif
    QString formatDurationMs(qint64 ms) const;
    QString formatPlannedTimeMs(qint64 msOffset) const;

    void executeTaskQueue(QVector<ClickEvent>& taskQueue, const QString& taskType);
    void generateDailyTasksForTrigger();
    void updateNextTriggerTime();
    void refreshTriggerTime();
    QStringList getTaskDisplayLinesForQueue(const QVector<ClickEvent>& queue) const;
    void markDailyParametersChanged();

    // V10: Persistence helpers
    void loadCompensationData();
    void saveCompensationRun(const CompensationRecord& rec);

    // V0.0.23 Optimization 1: 延迟加载补偿数据 — 首次执行时才初始化SQLite+加载数据
    // 旧方案: 构造时同步调用 loadCompensationData()，阻塞主线程20-200ms
    // 新方案: ensureCompensationDataLoaded() 在首次需要时才调用
    bool m_compensationDataLoaded = false;
    void ensureCompensationDataLoaded();

    void dailyMonitorThreadFunc();
    void performWarmup();

    // V10.2.0: 内部坐标/延迟设置（不触发config save）
    void setCoordinatesInternal(const QVector<QPointF>& coords);
    void setDelaysInternal(const QVector<int>& delays);
};

#endif // CORE_ENGINE_H
