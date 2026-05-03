#ifndef SMART_COMPENSATION_OPTIMIZER_H
#define SMART_COMPENSATION_OPTIMIZER_H

#include <QObject>
#include <QVector>
#include <QMap>
#include <QMutex>
#include <QString>
#include <QVariantMap>
#include <QElapsedTimer>
#include <cstdint>
#include <deque>
#include <vector>
#include <algorithm>
#include <cmath>
#include <functional>

// Per-point historical data for smart compensation learning
struct HistoricalCompensationPoint {
    int pointIndex = 0;
    int64_t plannedCompensationNs = 0;
    int64_t actualErrorNs = 0;
    int64_t remainingErrorNs = 0;
    QString taskType;
};

// Ported from FrankACER.cpp SmartCompensationOptimizer (lines 391-557)
// Per-point historical median-based learning compensation
class SmartCompensationOptimizer {
public:
    // V0.0.16: 默认值从100改为0 — CLC闭环控制器自动测量SendInput基线延迟
    // V0.0.14及之前: 100ns仅是Windows system_clock的刻度精度，对实际延迟无补偿效果
    // V0.0.15已引入ClosedLoopController，首次执行时实测SendInput延迟(典型5-200µs)
    // 作为PI控制器基线，远比100ns(0.1µs)有效
    static constexpr int64_t DEFAULT_FIRST_POINT_COMPENSATION_NS = 0;
    static constexpr int64_t MIN_COMPENSATION_NS = 0;
    static constexpr int64_t MAX_COMPENSATION_NS = 100000000; // 100ms
    static constexpr size_t HISTORY_LEARNING_SAMPLES = 50;
    static constexpr size_t MAX_HISTORY_SIZE = 1000;

    SmartCompensationOptimizer();
    ~SmartCompensationOptimizer();

    // Disable copy
    SmartCompensationOptimizer(const SmartCompensationOptimizer&) = delete;
    SmartCompensationOptimizer& operator=(const SmartCompensationOptimizer&) = delete;

    // Configure the base first-point compensation (synced with CoreEngine)
    void setFirstPointCompensation(int64_t ns);

    // Add historical data point for learning (with SQLite write — slow path)
    void addHistoricalPoint(int pointIndex, int64_t plannedCompensationNs,
        int64_t actualErrorNs, const QString& taskType);

    // V10.1.1: Add historical data point WITHOUT SQLite write (fast path for batch mode)
    // Only writes to in-memory buffers; caller must call flushPendingToDatabase() after batch
    void addHistoricalPointDirect(const HistoricalCompensationPoint& pt);

    // V10.1.1: Flush all pending in-memory points to SQLite (call after batch execution)
    // V0.0.5: 累加统计，不逐次输出日志，由 flushSummary() 统一汇总
    void flushPendingToDatabase();

    // V0.0.5: 重置 flush 统计计数（每次执行前调用）
    void resetFlushStats();

    // V0.0.5: 输出 flush 汇总日志（收尾时调用）
    void flushSummary();

    // V10.2.1b: Set batch insert threshold — auto-flush when pending count >= threshold
    // 减少单次事务的 mutex 持有时间，避免主线程被阻塞
    void setBatchInsertCount(int count);
    int getBatchInsertCount() const;  // V0.0.3B-fix6: 获取当前阈值
    
    // V0.0.3B-fix6: 获取当前 pending 写入计数（用于调用方判断是否需要 flush）
    int pendingWriteCount() const;

    // V10.3.2 P1: Drain pending points for IO thread (lock-and-swap, NO SQLite)
    // Returns the pending points vector and clears the internal buffer.
    // Caller (IO thread) is responsible for writing to SQLite.
    std::vector<HistoricalCompensationPoint> drainPendingPoints();

    // V10.3.2 P1: Get database file path (for IO thread to create its own connection)
    QString databasePath() const { return m_dbPath; }

    // V10.3.2 P1: Record IO thread flush statistics (thread-safe)
    void recordIOFlushStats(int pointCount);

    // Get optimized compensation for a point (uses history if available, else default)
    int64_t getOptimizedCompensation(size_t pointIndex, size_t totalPoints);

    // Export history to CSV file
    bool exportHistoryToFile(const QString& filePath) const;

    // Get history size
    size_t getHistorySize() const;

    // Clear all learning history
    void clearHistory();

    // V10.1: Lazy sort + status bar logging
    void setLogCallback(std::function<void(const QString&)>&& callback);
    void lazySortForPoint(int pointIndex);
    void lazySortAllPoints(bool silent = false);  // V10.2.1: silent跳过计时和日志输出

    // V10: SQLite persistence
    void initPersistence(const QString& dbPath);
    void ensurePersistenceInitialized();  // V0.0.23: lazy init DB on first use
    void loadFromDatabase();
    void savePointToDatabase(const HistoricalCompensationPoint& pt);
    void saveRunRecord(int runNumber, int totalEvents, int successCount, int failCount,
                       double avgErrorUs, double minErrorUs, double maxErrorUs,
                       int firstPointCompNs, const QString& timestamp);
    QList<QVariantMap> loadRunRecords() const;
    void cleanupOldData();

private:
    int64_t calculateDefaultCompensation(size_t pointIndex) const;

    std::deque<HistoricalCompensationPoint> m_history;
    mutable QMutex m_mutex;
    QMap<int, QVector<int64_t>> m_errorsByPoint;
    int64_t m_firstPointCompensationNs = DEFAULT_FIRST_POINT_COMPENSATION_NS;
    QString m_dbPath;
    bool m_dbInitialized = false;
    bool m_persistenceInitialized = false;  // V0.0.23: lazy init flag (distinct from m_dbInitialized)

    // V10.1: Per-point lazy sort tracking
    QMap<int, bool> m_sortedByPoint;
    std::function<void(const QString&)> m_logCallback;

    // V10.1.1: Pending database write buffer for batch mode
    std::vector<HistoricalCompensationPoint> m_pendingDbWrites;

    // V10.2.1b: Batch insert threshold — auto-flush when pending count >= this
    // 默认 100，可通过 config.ini database/batchInsertCount 配置
    int m_batchInsertCount = 100;

    // V0.0.5: BatchFlush 汇总统计
    int m_totalFlushedPoints = 0;     // 累计写入 SQLite 的总点数
    int m_flushCount = 0;             // flush 事务次数
    QElapsedTimer m_flushElapsed;     // 首次 flush 的时间起点
    bool m_flushTimerStarted = false; // 是否已启动计时
};

#endif // SMART_COMPENSATION_OPTIMIZER_H
