#ifndef ENHANCED_LOGGER_H
#define ENHANCED_LOGGER_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QDir>
#include <QMutex>
#include <QWaitCondition>
#include <QThread>
#include <QTimer>
#include <atomic>

// ============================================================================
// V10.2.0 EnhancedLogger — 全异步写入架构
// 1. 所有 info/warning/error/fatal 调用立即返回，日志推入内存队列
// 2. 后台写线程从队列取出日志，批量写入磁盘
// 3. 取消同步写入模式（setLogMode/flushLog 已移除）
// 4. 批量模式（beginBatchMode/endBatchMode）保留 — 用于高频执行循环，
//    执行期间连队列推送都省去，结束后一次性推入队列
// ============================================================================

class LogWriterThread;  // V10.2.0: 前置声明，用于 friend

class EnhancedLogger : public QObject {
    Q_OBJECT
    friend class LogWriterThread;  // V10.2.0: 允许后台写线程访问 private 成员
public:
    enum class Level { Info, Warning, Error, Fatal };

    explicit EnhancedLogger(QObject *parent = nullptr);
    ~EnhancedLogger();

    void info(const QString& msg);
    void warning(const QString& msg);
    void error(const QString& msg);
    void fatal(const QString& msg);

    // === V10.1.1/V10.2.0 性能优化: 批量日志写入 ===
    // 开始批量模式 — 日志只写入内存缓冲区，不推入队列
    void beginBatchMode(int expectedEntries = 8192);
    // 结束批量模式 — 将缓冲区一次性推入异步队列
    void endBatchMode();
    // 在批量模式下追加一条日志到内存缓冲区
    void batchInfo(const QString& msg);

    // 强制等待后台线程将队列中的日志全部写完
    void syncFlush();

    static QString logDirectory();
    QString currentLogFilePath() const;

signals:
    void logEntryAdded(const QString& formattedLine);

private:
    void writeEntry(Level level, const QString& msg);
    QString levelTag(Level level) const;
    void ensureLogDirectory();
    void openLogFile();
    void enqueueLine(const QString& line);

    QFile m_logFile;
    QTextStream m_logStream;
    QString m_logDir;
    QString m_currentDate;
    bool m_bomWritten = false;

    // === V10.2.0 异步写入队列 ===
    QStringList m_queue;
    QMutex m_queueMutex;
    QWaitCondition m_queueCondition;
    std::atomic<bool> m_stopWriter{false};

    // === V10.2.0 后台写线程 ===
    QThread* m_writerThread = nullptr;

    // === V10.1.1 批量模式 ===
    bool m_batchMode = false;
    QStringList m_batchBuffer;
    QMutex m_batchMutex;

    // V0.0.3: Signal throttle — batch logEntryAdded emissions
    QTimer* m_signalThrottleTimer = nullptr;
    QStringList m_pendingSignalLines;
    void flushPendingSignals();
};

#endif
