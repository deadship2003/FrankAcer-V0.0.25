#include "SmartCompensationOptimizer.h"
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QCoreApplication>
#include <QDir>
#include <QDebug>

SmartCompensationOptimizer::SmartCompensationOptimizer() {
}

SmartCompensationOptimizer::~SmartCompensationOptimizer() {
}

// ============================================================================
// V10.1: Lazy sort + status bar logging
// ============================================================================
void SmartCompensationOptimizer::setLogCallback(std::function<void(const QString&)>&& callback) {
    QMutexLocker locker(&m_mutex);
    m_logCallback = std::move(callback);
}

void SmartCompensationOptimizer::setFirstPointCompensation(int64_t ns) {
    QMutexLocker locker(&m_mutex);
    m_firstPointCompensationNs = ns;
}

// V10.2.1b: Set batch insert threshold
void SmartCompensationOptimizer::setBatchInsertCount(int count) {
    QMutexLocker locker(&m_mutex);
    m_batchInsertCount = qMax(1, count);
}

// V0.0.3B-fix6: 获取当前阈值
int SmartCompensationOptimizer::getBatchInsertCount() const {
    QMutexLocker locker(&m_mutex);
    return m_batchInsertCount;
}

// V0.0.3B-fix6: 获取 pending 计数（线程安全）
int SmartCompensationOptimizer::pendingWriteCount() const {
    QMutexLocker locker(&m_mutex);
    return static_cast<int>(m_pendingDbWrites.size());
}

void SmartCompensationOptimizer::addHistoricalPoint(int pointIndex, int64_t plannedCompensationNs,
    int64_t actualErrorNs, const QString& taskType) {
    QMutexLocker locker(&m_mutex);

    int64_t remainingError = actualErrorNs - plannedCompensationNs;

    HistoricalCompensationPoint pt;
    pt.pointIndex = pointIndex;
    pt.plannedCompensationNs = plannedCompensationNs;
    pt.actualErrorNs = actualErrorNs;
    pt.remainingErrorNs = remainingError;
    pt.taskType = taskType;

    m_history.push_back(pt);
    // V10: Persist to database
    savePointToDatabase(pt);
    if (m_history.size() > MAX_HISTORY_SIZE) {
        m_history.pop_front();
    }

    // Group by point index for per-point learning
    m_errorsByPoint[pointIndex].push_back(remainingError);
    m_sortedByPoint[pointIndex] = false;  // V10.1: mark as unsorted after new sample
    if (static_cast<size_t>(m_errorsByPoint[pointIndex].size()) > HISTORY_LEARNING_SAMPLES) {
        m_errorsByPoint[pointIndex].remove(0,
            m_errorsByPoint[pointIndex].size() - static_cast<int>(HISTORY_LEARNING_SAMPLES));
    }
}

// ============================================================================
// V10.1.1: addHistoricalPointDirect — fast path for batch execution mode
// Only writes to in-memory buffers (no SQLite INSERT). Caller must call
// flushPendingToDatabase() after the execution loop completes.
// This avoids 2000+ individual SQLite INSERTs during the hot execution loop,
// which was the #1 performance bottleneck in V10.1 (2~6 seconds of disk IO).
//
// V0.0.3B-fix6: 修复死锁问题
// 问题: addHistoricalPointDirect() 持有 m_mutex，当 pending >= m_batchInsertCount 时
//       调用 flushPendingToDatabase()，而 flushPendingToDatabase() 又尝试获取 m_mutex
//       QMutex 不是递归锁 → 死锁
// 方案: 不在此函数内自动 flush，由调用方在热循环中显式检查 pendingCount 并调用 flush
// ============================================================================
// V0.0.3B: Added explicit mutex protection (Opt #2)
void SmartCompensationOptimizer::addHistoricalPointDirect(const HistoricalCompensationPoint& pt) {
    QMutexLocker locker(&m_mutex);

    m_history.push_back(pt);
    if (m_history.size() > MAX_HISTORY_SIZE) {
        m_history.pop_front();
    }

    m_errorsByPoint[pt.pointIndex].push_back(pt.remainingErrorNs);
    m_sortedByPoint[pt.pointIndex] = false;
    if (static_cast<size_t>(m_errorsByPoint[pt.pointIndex].size()) > HISTORY_LEARNING_SAMPLES) {
        m_errorsByPoint[pt.pointIndex].remove(0,
            m_errorsByPoint[pt.pointIndex].size() - static_cast<int>(HISTORY_LEARNING_SAMPLES));
    }

    // Buffer for later SQLite batch write
    m_pendingDbWrites.push_back(pt);
    
    // V0.0.3B-fix6: 移除自动 flush，避免死锁
    // 调用方 (CoreEngine) 会在热循环中检查 pendingCount() 并调用 flushPendingToDatabase()
}

// ============================================================================
// V10.1.1: flushPendingToDatabase — batch write all pending points to SQLite
// Uses a single transaction for maximum write performance.
// 2000 individual INSERTs (~2000-6000ms) -> 1 transaction (~10-50ms)
//
// V10.2.1b: 关键 mutex 优化 — COPY-THEN-RELEASE 模式
// 旧方案: 整个 SQLite 事务期间持有 m_mutex，事务耗时 10-50ms
//   如果此时主线程调用 getOptimizedCompensation() -> 被阻塞 10-50ms -> GUI 假死
// 新方案: 在 mutex 下 COPY m_pendingDbWrites 到局部变量，然后 RELEASE mutex
//   SQLite 事务在无锁状态下执行，主线程可以正常访问 optimizer
//   极端情况: flush 期间有新的 addHistoricalPointDirect()，数据会累积到
//   下一次 flush，不会丢失
//
// V10.3.1 补充说明 — 缩小锁粒度:
//   现在配合 SQLITE_FLUSH_INTERVAL=128 (每128次点击提交一次)，每次事务
//   的数据量更小(128条 vs 250条)，SQLite事务时间从~10ms降至~4ms，
//   COPY-THEN-RELEASE的swap操作从~0.5ms降至~0.2ms。
//   这意味着主线程被mutex阻塞的最大时间从~10ms降至~4ms，
//   远低于Windows UI消息处理的15.6ms调度间隔，GUI不会出现可感知的卡顿。
// ============================================================================
void SmartCompensationOptimizer::flushPendingToDatabase() {
    // V0.0.23 Optimization 3: 确保DB已初始化
    ensurePersistenceInitialized();

    // V10.2.1b: Step 1 — 在 mutex 下 COPY pending 数据，然后立即释放锁
    std::vector<HistoricalCompensationPoint> localPending;
    {
        QMutexLocker locker(&m_mutex);
        if (m_pendingDbWrites.empty()) {
            return;
        }
        // Swap 是 O(1)，比 copy 更高效
        localPending.swap(m_pendingDbWrites);
    }
    // 从这里开始，m_mutex 已释放
    // 主线程可以正常调用 getOptimizedCompensation() 等 const 方法

    // Step 2 — 在无锁状态下执行 SQLite 事务
    if (!m_dbInitialized || localPending.empty()) {
        localPending.clear();
        localPending.shrink_to_fit();
        return;
    }

    QSqlDatabase db = QSqlDatabase::database("compensation_db");
    if (!db.isOpen()) {
        localPending.clear();
        localPending.shrink_to_fit();
        return;
    }

    // Begin transaction for batch insert
    db.transaction();

    QSqlQuery query(db);
    query.prepare("INSERT INTO point_history (point_index, planned_compensation_ns, "
                  "actual_error_ns, remaining_error_ns, task_type) VALUES (?, ?, ?, ?, ?)");

    for (const auto& pt : localPending) {
        query.addBindValue(pt.pointIndex);
        query.addBindValue(pt.plannedCompensationNs);
        query.addBindValue(pt.actualErrorNs);
        query.addBindValue(pt.remainingErrorNs);
        query.addBindValue(pt.taskType);
        if (!query.exec()) {
            qWarning() << "[Optimizer] Batch flush failed:" << query.lastError().text();
        }
    }

    db.commit();

    // V0.0.5: 累加统计，不逐次输出日志（由 flushSummary 统一汇总）
    int flushedSize = static_cast<int>(localPending.size());
    m_totalFlushedPoints += flushedSize;
    m_flushCount++;
    if (!m_flushTimerStarted) {
        m_flushElapsed.start();
        m_flushTimerStarted = true;
    }

    localPending.clear();
    localPending.shrink_to_fit();
}

// V0.0.5: 重置 flush 统计计数（每次执行前调用）
void SmartCompensationOptimizer::resetFlushStats() {
    QMutexLocker locker(&m_mutex);
    m_totalFlushedPoints = 0;
    m_flushCount = 0;
    m_flushTimerStarted = false;
}

// ============================================================================
// V10.3.2 P1: drainPendingPoints — lock-and-swap for IO thread
//
// Splits the previous flushPendingToDatabase() into two phases:
//   Phase 1 (this method): Lock → swap m_pendingDbWrites → unlock → return data
//   Phase 2 (IO thread):    Receive data → create own DB connection → SQLite write
//
// This allows the Worker thread to offload SQLite IO to a dedicated IO thread,
// eliminating 2-10ms of blocking time per 128 events from the timing-critical
// hot loop. For 100万 events, this reduces total IO blocking from 8-80s to 0s.
// ============================================================================
std::vector<HistoricalCompensationPoint> SmartCompensationOptimizer::drainPendingPoints() {
    std::vector<HistoricalCompensationPoint> localPending;
    {
        QMutexLocker locker(&m_mutex);
        localPending.swap(m_pendingDbWrites);
    }
    return localPending;
}

// ============================================================================
// V10.3.2 P1: recordIOFlushStats — thread-safe stat tracking for IO thread
//
// Called from the IO thread after each successful SQLite batch write.
// Uses mutex to safely update shared counters (m_totalFlushedPoints, m_flushCount).
// flushSummary() reads these counters on the Worker thread after IO thread drains.
// ============================================================================
void SmartCompensationOptimizer::recordIOFlushStats(int pointCount) {
    QMutexLocker locker(&m_mutex);
    m_totalFlushedPoints += pointCount;
    m_flushCount++;
    if (!m_flushTimerStarted) {
        m_flushElapsed.start();
        m_flushTimerStarted = true;
    }
}

// V0.0.5: 输出 flush 汇总日志（收尾时调用）
void SmartCompensationOptimizer::flushSummary() {
    QMutexLocker locker(&m_mutex);
    if (m_flushCount == 0 || m_totalFlushedPoints == 0) return;
    double elapsedMs = m_flushTimerStarted ? m_flushElapsed.elapsed() : 0.0;
    if (m_logCallback) {
        m_logCallback(QString("[Optimizer] BatchFlush Summary: %1 points in %2 transactions (%3ms, lock-free)")
            .arg(m_totalFlushedPoints)
            .arg(m_flushCount)
            .arg(elapsedMs, 0, 'f', 1));
    }
}

// ============================================================================
// V10.1: getOptimizedCompensation — now with lazy sort (non-const)
// Sorts in-place only once per point when statistics are first needed.
// Eliminates O(N²logN) redundant sorting from repeated calls.
// ============================================================================
int64_t SmartCompensationOptimizer::getOptimizedCompensation(size_t pointIndex, size_t totalPoints) {
    QMutexLocker locker(&m_mutex);

    Q_UNUSED(totalPoints);

    int ptKey = static_cast<int>(pointIndex);

    if (!m_errorsByPoint.contains(ptKey) || m_errorsByPoint[ptKey].isEmpty()) {
        // No history yet — use default algorithm
        return calculateDefaultCompensation(pointIndex);
    }

    // V10.1 Lazy sort: only sort once when statistics are first needed
    if (!m_sortedByPoint.value(ptKey, false)) {
        auto sortStart = std::chrono::high_resolution_clock::now();
        std::sort(m_errorsByPoint[ptKey].begin(), m_errorsByPoint[ptKey].end());
        auto sortEnd = std::chrono::high_resolution_clock::now();
        auto sortCostMs = std::chrono::duration<double, std::milli>(sortEnd - sortStart).count();
        m_sortedByPoint[ptKey] = true;

        // V10.1.3: Per-point sort logging removed — use lazySortAllPoints() for single summary line
        Q_UNUSED(sortCostMs);
    }

    // Use already-sorted data directly — no copy, no re-sort
    const auto& errors = m_errorsByPoint[ptKey];
    int64_t medianError = errors[errors.size() / 2];

    // Blend with default: learning weight ramps from 0 to 1 over HISTORY_LEARNING_SAMPLES
    int64_t defaultComp = calculateDefaultCompensation(pointIndex);
    double learningWeight = std::min(1.0,
        static_cast<double>(errors.size()) / static_cast<double>(HISTORY_LEARNING_SAMPLES));

    // Optimized = default + learned correction
    int64_t optimizedComp = defaultComp +
        static_cast<int64_t>(static_cast<double>(medianError) * learningWeight);

    // Clamp to valid range
    if (optimizedComp < MIN_COMPENSATION_NS) return MIN_COMPENSATION_NS;
    if (optimizedComp > MAX_COMPENSATION_NS) return MAX_COMPENSATION_NS;
    return optimizedComp;
}

bool SmartCompensationOptimizer::exportHistoryToFile(const QString& filePath) const {
    QMutexLocker locker(&m_mutex);

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return false;

    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);

    stream << "point_index,planned_compensation_ns,actual_error_ns,remaining_error_ns,task_type\n";

    for (const auto& pt : m_history) {
        stream << pt.pointIndex << ","
               << pt.plannedCompensationNs << ","
               << pt.actualErrorNs << ","
               << pt.remainingErrorNs << ","
               << pt.taskType << "\n";
    }

    return true;
}

size_t SmartCompensationOptimizer::getHistorySize() const {
    QMutexLocker locker(&m_mutex);
    return m_history.size();
}

void SmartCompensationOptimizer::clearHistory() {
    QMutexLocker locker(&m_mutex);
    m_history.clear();
    m_errorsByPoint.clear();
    m_sortedByPoint.clear();  // V10.1: reset all sorted flags

    if (m_logCallback) {
        m_logCallback(QStringLiteral("[Optimizer] History cleared, all sorted flags reset"));
    }
}

// ============================================================================
// V10.1: Explicit lazy sort APIs
// ============================================================================
void SmartCompensationOptimizer::lazySortForPoint(int pointIndex) {
    QMutexLocker locker(&m_mutex);

    if (!m_errorsByPoint.contains(pointIndex) || m_errorsByPoint[pointIndex].isEmpty()) return;
    if (m_sortedByPoint.value(pointIndex, false)) return;  // already sorted

    auto sortStart = std::chrono::high_resolution_clock::now();
    std::sort(m_errorsByPoint[pointIndex].begin(), m_errorsByPoint[pointIndex].end());
    auto sortEnd = std::chrono::high_resolution_clock::now();
    auto sortCostMs = std::chrono::duration<double, std::milli>(sortEnd - sortStart).count();
    m_sortedByPoint[pointIndex] = true;

    if (m_logCallback) {
        m_logCallback(QString("[Optimizer] PreSort point%1: N=%2, %3ms")
            .arg(pointIndex)
            .arg(m_errorsByPoint[pointIndex].size())
            .arg(sortCostMs, 0, 'f', 3));
    }
}

void SmartCompensationOptimizer::lazySortAllPoints(bool silent) {
    QMutexLocker locker(&m_mutex);

    if (m_errorsByPoint.isEmpty()) return;

    auto totalStart = std::chrono::high_resolution_clock::now();
    int sortedCount = 0;
    int totalSamples = 0;

    for (auto it = m_errorsByPoint.begin(); it != m_errorsByPoint.end(); ++it) {
        if (!m_sortedByPoint.value(it.key(), false)) {
            std::sort(it.value().begin(), it.value().end());
            m_sortedByPoint[it.key()] = true;
            sortedCount++;
        }
        totalSamples += it.value().size();
    }

    // V10.2.1 Silent模式: 跳过计时和日志输出（用于reload/参数变更等非执行路径）
    if (silent) return;

    auto totalEnd = std::chrono::high_resolution_clock::now();
    auto totalCostMs = std::chrono::duration<double, std::milli>(totalEnd - totalStart).count();

    if (m_logCallback) {
        m_logCallback(QString("[Optimizer] BatchSort: %1/%2 points, %3 samples, cost=%4ms")
            .arg(sortedCount)
            .arg(m_errorsByPoint.size())
            .arg(totalSamples)
            .arg(totalCostMs, 0, 'f', 3));
    }
}

int64_t SmartCompensationOptimizer::calculateDefaultCompensation(size_t pointIndex) const {
    if (pointIndex == 0) {
        return m_firstPointCompensationNs;
    }
    return m_firstPointCompensationNs + static_cast<int64_t>(pointIndex) * 200;
}

// ============================================================================
// V10: SQLite Persistence
// ============================================================================
void SmartCompensationOptimizer::initPersistence(const QString& dbPath) {
    // V0.0.23 Optimization 3: 幂等保护 — 若已初始化则直接返回
    if (m_persistenceInitialized) return;
    m_persistenceInitialized = true;  // V0.0.23: 在实际工作前设置，防止重入

    m_dbPath = dbPath;
    m_dbInitialized = false;

    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "compensation_db");
    db.setDatabaseName(dbPath);
    if (!db.open()) {
        m_persistenceInitialized = false;  // V0.0.23: 初始化失败时重置标志，允许重试
        return;
    }

    QSqlQuery query(db);

    // Create point_history table
    static const char* sql1 =
        "CREATE TABLE IF NOT EXISTS point_history ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "point_index INTEGER NOT NULL, "
        "planned_compensation_ns INTEGER NOT NULL, "
        "actual_error_ns INTEGER NOT NULL, "
        "remaining_error_ns INTEGER NOT NULL, "
        "task_type TEXT NOT NULL, "
        "created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')))";
    query.exec(sql1);
    query.exec("CREATE INDEX IF NOT EXISTS idx_ph_point ON point_history(point_index)");

    // Create run_history table
    static const char* sql2 =
        "CREATE TABLE IF NOT EXISTS run_history ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "run_number INTEGER NOT NULL, "
        "total_events INTEGER, "
        "success_count INTEGER, "
        "fail_count INTEGER, "
        "avg_error_us REAL, "
        "min_error_us REAL, "
        "max_error_us REAL, "
        "first_point_comp_ns INTEGER, "
        "timestamp TEXT, "
        "created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')))";
    query.exec(sql2);

    m_dbInitialized = true;
}

// V0.0.23 Optimization 3: 延迟初始化DB持久层
// 所有需要DB的方法在开始时调用此函数，确保DB已初始化
void SmartCompensationOptimizer::ensurePersistenceInitialized() {
    if (m_persistenceInitialized) return;
    if (m_dbPath.isEmpty()) return;  // No path set yet, can't init
    initPersistence(m_dbPath);
}

void SmartCompensationOptimizer::loadFromDatabase() {
    // V0.0.23 Optimization 3: 确保DB已初始化
    ensurePersistenceInitialized();

    if (!m_dbInitialized) return;
    QSqlDatabase db = QSqlDatabase::database("compensation_db");
    if (!db.isOpen()) return;

    QSqlQuery query(db);
    query.exec("SELECT point_index, planned_compensation_ns, actual_error_ns, "
               "remaining_error_ns, task_type FROM point_history "
               "ORDER BY id DESC LIMIT 1000");

    // Clear existing memory data
    m_history.clear();
    m_errorsByPoint.clear();

    QVector<QPair<int, HistoricalCompensationPoint>> allPoints;
    while (query.next()) {
        HistoricalCompensationPoint pt;
        pt.pointIndex = query.value(0).toInt();
        pt.plannedCompensationNs = query.value(1).toLongLong();
        pt.actualErrorNs = query.value(2).toLongLong();
        pt.remainingErrorNs = query.value(3).toLongLong();
        pt.taskType = query.value(4).toString();
        allPoints.append({pt.pointIndex, pt});
    }

    // Reverse to get chronological order
    std::reverse(allPoints.begin(), allPoints.end());
    for (const auto& pair : allPoints) {
        m_history.push_back(pair.second);
        m_errorsByPoint[pair.first].push_back(pair.second.remainingErrorNs);
    }

    // Trim per-point to HISTORY_LEARNING_SAMPLES
    for (auto it = m_errorsByPoint.begin(); it != m_errorsByPoint.end(); ++it) {
        if (it.value().size() > static_cast<int>(HISTORY_LEARNING_SAMPLES)) {
            it.value().remove(0, it.value().size() - static_cast<int>(HISTORY_LEARNING_SAMPLES));
        }
    }

    // Trim total history to MAX_HISTORY_SIZE
    while (m_history.size() > MAX_HISTORY_SIZE) {
        m_history.pop_front();
    }

    // V10.1: Mark all loaded points as unsorted (lazy sort on first access)
    for (auto it = m_errorsByPoint.begin(); it != m_errorsByPoint.end(); ++it) {
        m_sortedByPoint[it.key()] = false;
    }

    // Cleanup old data (older than 30 days)
    cleanupOldData();
}

void SmartCompensationOptimizer::savePointToDatabase(const HistoricalCompensationPoint& pt) {
    // V0.0.23 Optimization 3: 确保DB已初始化
    ensurePersistenceInitialized();

    if (!m_dbInitialized) return;
    QSqlDatabase db = QSqlDatabase::database("compensation_db");
    if (!db.isOpen()) return;

    QSqlQuery query(db);
    query.prepare("INSERT INTO point_history (point_index, planned_compensation_ns, "
                  "actual_error_ns, remaining_error_ns, task_type) VALUES (?, ?, ?, ?, ?)");
    query.addBindValue(pt.pointIndex);
    query.addBindValue(pt.plannedCompensationNs);
    query.addBindValue(pt.actualErrorNs);
    query.addBindValue(pt.remainingErrorNs);
    query.addBindValue(pt.taskType);
    query.exec();
}

void SmartCompensationOptimizer::saveRunRecord(int runNumber, int totalEvents, int successCount,
    int failCount, double avgErrorUs, double minErrorUs, double maxErrorUs,
    int firstPointCompNs, const QString& timestamp) {
    // V0.0.23 Optimization 3: 确保DB已初始化
    ensurePersistenceInitialized();

    if (!m_dbInitialized) return;
    QSqlDatabase db = QSqlDatabase::database("compensation_db");
    if (!db.isOpen()) return;

    QSqlQuery query(db);
    query.prepare("INSERT INTO run_history (run_number, total_events, success_count, "
                  "fail_count, avg_error_us, min_error_us, max_error_us, "
                  "first_point_comp_ns, timestamp) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)");
    query.addBindValue(runNumber);
    query.addBindValue(totalEvents);
    query.addBindValue(successCount);
    query.addBindValue(failCount);
    query.addBindValue(avgErrorUs);
    query.addBindValue(minErrorUs);
    query.addBindValue(maxErrorUs);
    query.addBindValue(firstPointCompNs);
    query.addBindValue(timestamp);
    query.exec();
}

QList<QVariantMap> SmartCompensationOptimizer::loadRunRecords() const {
    QList<QVariantMap> records;
    // V0.0.23 Optimization 3: 确保DB已初始化 (const方法用const_cast)
    const_cast<SmartCompensationOptimizer*>(this)->ensurePersistenceInitialized();

    if (!m_dbInitialized) return records;
    QSqlDatabase db = QSqlDatabase::database("compensation_db");
    if (!db.isOpen()) return records;

    QSqlQuery query(db);
    query.exec("SELECT run_number, total_events, success_count, fail_count, "
               "avg_error_us, min_error_us, max_error_us, first_point_comp_ns, timestamp "
               "FROM run_history ORDER BY run_number DESC LIMIT 50");

    while (query.next()) {
        QVariantMap r;
        r["run_number"] = query.value(0).toInt();
        r["total_events"] = query.value(1).toInt();
        r["success_count"] = query.value(2).toInt();
        r["fail_count"] = query.value(3).toInt();
        r["avg_error_us"] = query.value(4).toDouble();
        r["min_error_us"] = query.value(5).toDouble();
        r["max_error_us"] = query.value(6).toDouble();
        r["first_point_comp_ns"] = query.value(7).toInt();
        r["timestamp"] = query.value(8).toString();
        records.append(r);
    }
    std::reverse(records.begin(), records.end());
    return records;
}

void SmartCompensationOptimizer::cleanupOldData() {
    // V0.0.23 Optimization 3: 确保DB已初始化
    ensurePersistenceInitialized();

    if (!m_dbInitialized) return;
    QSqlDatabase db = QSqlDatabase::database("compensation_db");
    if (!db.isOpen()) return;

    QSqlQuery query(db);
    static const char* sqlOld1 =
        "DELETE FROM point_history WHERE created_at < datetime('now', '-30 days', 'localtime')";
    query.exec(sqlOld1);
    // Keep run_history for longer (365 days)
    static const char* sqlOld2 =
        "DELETE FROM run_history WHERE created_at < datetime('now', '-365 days', 'localtime')";
    query.exec(sqlOld2);
}
