#include "EnhancedLogger.h"
#include "VersionInfo.h"
#include <QCoreApplication>
#include <QDir>
#include <QDate>

// ============================================================================
// V10.2.0 异步写线程 — 从队列中取日志并批量写入磁盘
// ============================================================================
class LogWriterThread : public QThread {
public:
    explicit LogWriterThread(EnhancedLogger* logger) : m_logger(logger) {}

    void run() override {
        while (true) {
            QStringList batch;
            {
                QMutexLocker locker(&m_logger->m_queueMutex);
                while (m_logger->m_queue.isEmpty() && !m_logger->m_stopWriter.load()) {
                    m_logger->m_queueCondition.wait(&m_logger->m_queueMutex, 100);
                }
                if (m_logger->m_stopWriter.load() && m_logger->m_queue.isEmpty()) {
                    break;
                }
                // 取出全部待写入日志（批量写入减少IO次数）
                batch = m_logger->m_queue;
                m_logger->m_queue.clear();
            }

            if (!batch.isEmpty() && m_logger->m_logFile.isOpen()) {
                for (const QString& line : batch) {
                    m_logger->m_logStream << line << "\n";
                }
                m_logger->m_logStream.flush();
            }
        }
    }

private:
    EnhancedLogger* m_logger;
};

// ============================================================================
// EnhancedLogger implementation
// ============================================================================
EnhancedLogger::EnhancedLogger(QObject *parent) : QObject(parent) {
    ensureLogDirectory();
    openLogFile();

    // V10.2.0: 启动后台写线程
    // V10.3.1 说明: 后台写线程从队列批量取日志写入磁盘，主线程(调用方)零等待。
    // 写线程内部使用 wait(mutex, 100ms) 轮询，无日志时自动休眠，不消耗CPU。
    // 队列使用 QStringList 存储格式化后的日志行，避免主线程做任何磁盘IO。
    m_writerThread = new LogWriterThread(this);
    m_writerThread->start();

    // V10.3.1: UI日志定时批量刷新 — 50ms节流信号发射
    // 原理: 每次调用 info()/batchInfo() 都会发射 logEntryAdded 信号通知UI更新，
    // 但如果高频执行期间每秒几千条日志，每条都触发UI更新会导致:
    //   1. QTextEdit::append() 大量调用 → 文本重排 → CPU飙升
    //   2. 信号槽跨线程 marshalling 开销
    // 解决: 50ms节流定时器，将多条日志合并为一次信号发射。
    //   效果: 最多20次/秒的UI更新，肉眼完全流畅(人眼感知阈值~15Hz)
    //   同时大幅降低QTextEdit的重排频率。
    m_signalThrottleTimer = new QTimer(this);
    m_signalThrottleTimer->setSingleShot(true);
    m_signalThrottleTimer->setInterval(50);
    connect(m_signalThrottleTimer, &QTimer::timeout, this, &EnhancedLogger::flushPendingSignals);
}

EnhancedLogger::~EnhancedLogger() {
    // 1. 先结束批量模式（如果有）
    endBatchMode();

    // 2. 停止写线程
    m_stopWriter.store(true);
    m_queueCondition.wakeAll();

    if (m_writerThread) {
        m_writerThread->wait(3000);
        delete m_writerThread;
        m_writerThread = nullptr;
    }

    // 3. 最终flush确保所有日志写完
    if (m_logFile.isOpen()) {
        m_logStream.flush();
        m_logFile.close();
    }
}

void EnhancedLogger::ensureLogDirectory() {
    QString exeDir = QCoreApplication::applicationDirPath();
    m_logDir = exeDir + "/logs";
    QDir dir(m_logDir);
    if (!dir.exists()) {
        dir.mkpath(".");
    }
}

void EnhancedLogger::openLogFile() {
    QString today = QDate::currentDate().toString("yyyyMMdd");
    if (today != m_currentDate || !m_logFile.isOpen()) {
        if (m_logFile.isOpen()) {
            m_logStream.flush();
            m_logFile.close();
        }
        m_currentDate = today;
        QString exeName = QCoreApplication::applicationName();
        if (exeName.isEmpty()) exeName = FRANKACER_APP_NAME;
        QString filePath = m_logDir + "/" + exeName + "_" + today + ".log";
        m_logFile.setFileName(filePath);

        bool isNew = !QFile::exists(filePath);
        if (m_logFile.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            m_logStream.setDevice(&m_logFile);
            m_logStream.setEncoding(QStringConverter::Utf8);
            if (isNew) {
                // Write UTF-8 BOM for new files
                m_logFile.write("\xEF\xBB\xBF");
                m_bomWritten = true;
            }
        }
    }
}

QString EnhancedLogger::levelTag(Level level) const {
    switch (level) {
    case Level::Info:    return QString("[INFO  ] ");
    case Level::Warning: return QString("[WARN  ] ");
    case Level::Error:   return QString("[ERROR ] ");
    case Level::Fatal:   return QString("[FATAL ] ");
    }
    return "[????  ] ";
}

// ============================================================================
// V10.2.0: enqueueLine — 推入异步队列，立即返回（零阻塞）
// V10.3.1 说明: 锁粒度极小 — 仅追加QString到QStringList后释放mutex。
// 实际磁盘IO由后台写线程无锁执行，完全不阻塞调用方(Worker线程)。
// 这确保了任务执行线程的等待精度不受日志系统影响。
// ============================================================================
void EnhancedLogger::enqueueLine(const QString& line) {
    {
        QMutexLocker locker(&m_queueMutex);
        m_queue.append(line);
    }
    m_queueCondition.wakeOne();
}

void EnhancedLogger::writeEntry(Level level, const QString& msg) {
    // V10.2.0: 检查是否在批量模式中
    if (m_batchMode) {
        QMutexLocker locker(&m_batchMutex);
        QString timestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
        QString formatted = "[" + timestamp + "] " + levelTag(level) + msg;
        if (formatted.length() > 2048) {
            formatted = formatted.left(2040) + QStringLiteral("... [log truncated]");
        }
        m_batchBuffer.append(formatted);
        return;
    }

    QString timestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    QString levelStr = levelTag(level);
    QString formatted = "[" + timestamp + "] " + levelStr + msg;

    // Safety truncation
    if (formatted.length() > 2048) {
        formatted = formatted.left(2040) + QStringLiteral("... [log truncated]");
    }

    // V10.2.0: 推入异步队列（不直接写磁盘）
    enqueueLine(formatted);

    // V0.0.3: Throttled signal — accumulate and emit via timer (max once per 50ms)
    m_pendingSignalLines.append(formatted);
    if (!m_signalThrottleTimer->isActive()) {
        m_signalThrottleTimer->start();
    }
}

void EnhancedLogger::info(const QString& msg) { writeEntry(Level::Info, msg); }
void EnhancedLogger::warning(const QString& msg) { writeEntry(Level::Warning, msg); }
void EnhancedLogger::error(const QString& msg) { writeEntry(Level::Error, msg); }
void EnhancedLogger::fatal(const QString& msg) { writeEntry(Level::Fatal, msg); }

// ============================================================================
// V10.2.0: syncFlush — 等待后台线程处理完队列中所有日志
// ============================================================================
void EnhancedLogger::syncFlush() {
    // 唤醒写线程并等待队列清空
    m_queueCondition.wakeAll();
    QThread::msleep(50); // 给写线程足够时间处理
    for (int i = 0; i < 20; ++i) {
        QMutexLocker locker(&m_queueMutex);
        if (m_queue.isEmpty()) break;
        locker.unlock();
        QThread::msleep(10);
    }
}

// ============================================================================
// V10.1.1/V10.2.0: 批量日志模式
// 在高频执行循环中使用，避免逐条推入队列
// ============================================================================
void EnhancedLogger::beginBatchMode(int expectedEntries) {
    QMutexLocker locker(&m_batchMutex);
    m_batchMode = true;
    m_batchBuffer.clear();
    m_batchBuffer.reserve(expectedEntries);
}

void EnhancedLogger::endBatchMode() {
    QStringList bufferToFlush;
    {
        QMutexLocker locker(&m_batchMutex);
        if (!m_batchMode || m_batchBuffer.isEmpty()) {
            m_batchMode = false;
            m_batchBuffer.clear();
            return;
        }
        m_batchMode = false;
        bufferToFlush = std::move(m_batchBuffer);
        // m_batchBuffer is now empty after std::move
    }

    // V10.2.0: 一次性推入异步队列（不直接写磁盘）
    // V0.0.3B: 批量日志消息增加标准时间戳前缀
    // V0.0.5: 批量日志摘要后插入分隔线，与日志内容视觉分隔
    QString ts = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    enqueueLine(QString("[%1] [INFO  ] [%2 条批量日志已写入]").arg(ts).arg(bufferToFlush.size()));
    // 分隔线：150个虚线，与日志内容列宽度一致，用于分隔批量摘要与批量展开内容
    enqueueLine(QString("[%1] [INFO  ] %2").arg(ts).arg(QString(150, '-')));
    {
        QMutexLocker locker(&m_queueMutex);
        m_queue.append(bufferToFlush);
    }
    m_queueCondition.wakeOne();

    // 发射一次合并的信号（含分隔线）
    QString sepLine = QString("[%1] [INFO  ] %2").arg(ts).arg(QString(150, '-'));
    emit logEntryAdded(sepLine);
}

void EnhancedLogger::batchInfo(const QString& msg) {
    if (!m_batchMode) {
        info(msg);
        return;
    }
    QMutexLocker locker(&m_batchMutex);
    QString timestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    QString formatted = "[" + timestamp + "] [INFO  ] " + msg;
    if (formatted.length() > 2048) {
        formatted = formatted.left(2040) + QStringLiteral("... [log truncated]");
    }
    m_batchBuffer.append(formatted);
}

// ============================================================================
// V0.0.3: flushPendingSignals — emit batched logEntryAdded signal
// ============================================================================
void EnhancedLogger::flushPendingSignals() {
    if (!m_pendingSignalLines.isEmpty()) {
        // Emit only the last line for UI display (avoid flooding)
        emit logEntryAdded(m_pendingSignalLines.last());
        m_pendingSignalLines.clear();
    }
}

QString EnhancedLogger::logDirectory() { return QCoreApplication::applicationDirPath() + "/logs"; }
QString EnhancedLogger::currentLogFilePath() const { return m_logFile.fileName(); }
