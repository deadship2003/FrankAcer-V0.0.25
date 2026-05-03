#ifndef NTP_SYNCER_H
#define NTP_SYNCER_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <functional>

// Single NTP sync result
struct NtpSyncResult {
    int roundNumber = 0;
    double offsetMs = 0.0;       // Local clock error (positive = local is ahead)
    double roundTripMs = 0.0;    // Round-trip delay
    bool passed = false;          // offset < target accuracy
    QString errorString;          // Empty on success
};

// Final sync summary
struct NtpSyncSummary {
    QString server;
    int totalRounds = 0;
    int consecutivePass = 0;
    double finalOffsetMs = 0.0;
    double bestOffsetMs = 0.0;
    bool success = false;
    QString errorString;
};

class NtpSyncer : public QObject {
    Q_OBJECT
public:
    explicit NtpSyncer(QObject *parent = nullptr);

    // Built-in NTP servers
    static QStringList defaultServers();
    QStringList currentServers() const;
    void setServers(const QStringList& servers);

    // Sync parameters
    double targetAccuracyMs() const { return m_targetAccuracyMs; }
    void setTargetAccuracyMs(double ms) { m_targetAccuracyMs = ms; }

    int consecutivePassRequired() const { return m_consecutivePassRequired; }
    void setConsecutivePassRequired(int n) { m_consecutivePassRequired = n; }

    // Single NTP query — blocking, returns result
    NtpSyncResult syncOnce(const QString& server);

    // Full sync loop — blocking, emits signals for each round
    // Returns when: consecutivePassRequired rounds all < targetAccuracyMs
    // or cancelled via cancel()
    NtpSyncSummary syncLoop(const QString& server);

    // Cancel ongoing sync
    void cancel();

    bool isSyncing() const { return m_syncing.load(); }

signals:
    // Emitted after each round during syncLoop
    void roundComplete(const NtpSyncResult& result);

    // Emitted when syncLoop finishes
    void syncFinished(const NtpSyncSummary& summary);

private:
    QStringList m_servers;
    double m_targetAccuracyMs = 10.0;
    int m_consecutivePassRequired = 5;
    std::atomic<bool> m_syncing{false};
    std::atomic<bool> m_cancelled{false};

#ifdef Q_OS_WIN
    // NTP packet structure (48 bytes)
    struct NtpPacket {
        uint8_t li_vn_mode;     // Leap indicator, version, mode
        uint8_t stratum;
        int8_t poll;
        int8_t precision;
        int32_t rootDelay;
        int32_t rootDispersion;
        int32_t refId;
        uint32_t refTimestampSec;
        uint32_t refTimestampFrac;
        uint32_t originateTimestampSec;   // T1
        uint32_t originateTimestampFrac;
        uint32_t receiveTimestampSec;     // T2
        uint32_t receiveTimestampFrac;
        uint32_t transmitTimestampSec;    // T3
        uint32_t transmitTimestampFrac;

        void initClientRequest();
    };

    // Convert NTP timestamp (seconds + fraction) to double milliseconds since 1900-01-01
    static double ntpToMs(uint32_t sec, uint32_t frac);
    // Convert system time to NTP timestamp
    static void systemToNtp(uint32_t& sec, uint32_t& frac);
#endif
};

#endif // NTP_SYNCER_H
