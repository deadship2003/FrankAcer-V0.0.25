#ifndef NTP_SYNCER_PLUGIN_IMPL_H
#define NTP_SYNCER_PLUGIN_IMPL_H

#include "NtpPluginInterface.h"
#include "VersionInfo.h"
#include <QThread>
#include <QMutex>
#include <QUrl>
#include <atomic>

#ifdef Q_OS_WIN
#define _WIN32_IE 0x0600
#include <winsock2.h>
#include <windows.h>
#include <winhttp.h>
#include <wininet.h>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "wininet.lib")
#endif

class NtpSyncerPluginImpl : public NtpPluginInterface {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID NTP_PLUGIN_IID FILE "ntp_syncer_plugin.json")
    Q_INTERFACES(NtpPluginInterface)

public:
    explicit NtpSyncerPluginImpl(QObject *parent = nullptr);
    ~NtpSyncerPluginImpl() override;

    // Plugin metadata
    QString pluginName() const override { return QStringLiteral(FRANKACER_NTP_PLUGIN_NAME); }
    QString pluginVersion() const override { return QStringLiteral(FRANKACER_NTP_PLUGIN_VERSION); }
    QString description() const override { return QStringLiteral("NTP/HTTP时间偏差测量插件 - 仅测量不调整系统时间"); }

    // Server management
    QStringList availableServers() const override;
    QStringList currentServers() const override;
    void setServers(const QStringList& servers) override;

    // Sync control
    void startSync(int serverIndex) override;
    void startSyncWithUrl(const QString& url) override;
    void cancelSync() override;
    bool isSyncing() const override;

    // Configuration
    double targetAccuracyMs() const override { return m_targetAccuracyMs; }
    void setTargetAccuracyMs(double ms) override { m_targetAccuracyMs = ms; }
    int consecutivePassRequired() const override { return m_consecutivePassRequired; }
    void setConsecutivePassRequired(int n) override { m_consecutivePassRequired = n; }

    // Median filtering
    int medianSampleCount() const override { return m_medianSampleCount; }
    void setMedianSampleCount(int count) override { m_medianSampleCount = qMax(1, count); }

    // Smooth time adjustment — V0.0.3: disabled, measurement-only
    bool smoothAdjustEnabled() const override { return false; }
    void enableSmoothAdjust(bool enable) override { Q_UNUSED(enable); }
    int smoothSteps() const override { return m_smoothSteps; }
    void setSmoothSteps(int steps) override { m_smoothSteps = qMax(1, steps); }
    int smoothIntervalMs() const override { return m_smoothIntervalMs; }
    void setSmoothIntervalMs(int ms) override { m_smoothIntervalMs = qMax(100, ms); }

    // Status
    double getLastOffsetMs() const override { return m_lastOffsetMs; }
    double getLastRttMs() const override { return m_lastRttMs; }

    // V0.0.3: Protocol detection
    static bool isHttpUrl(const QString& url);
    static bool isNtpUrl(const QString& url);

private:
    QStringList m_servers;
    double m_targetAccuracyMs = 10.0;
    int m_consecutivePassRequired = 5;
    int m_medianSampleCount = 5;
    bool m_smoothAdjustEnabled = false;  // V0.0.3: disabled
    int m_smoothSteps = 10;
    int m_smoothIntervalMs = 1000;
    std::atomic<double> m_lastOffsetMs{0.0};
    std::atomic<double> m_lastRttMs{0.0};
    std::atomic<bool> m_syncing{false};
    std::atomic<bool> m_cancelled{false};
    QThread* m_syncThread = nullptr;

    // NTP protocol — must be exactly 48 bytes, no padding
    // V10.1: #pragma pack ensures correct binary layout across all MSVC alignment settings
#pragma pack(push, 1)
    struct NtpPacket {
        uint8_t li_vn_mode;
        uint8_t stratum;
        int8_t poll;
        int8_t precision;
        int32_t rootDelay;
        int32_t rootDispersion;
        int32_t refId;
        uint32_t refTimestampSec;
        uint32_t refTimestampFrac;
        uint32_t originateTimestampSec;
        uint32_t originateTimestampFrac;
        uint32_t receiveTimestampSec;
        uint32_t receiveTimestampFrac;
        uint32_t transmitTimestampSec;
        uint32_t transmitTimestampFrac;
        void initClientRequest();
    };
#pragma pack(pop)

    // NTP measurement
    NtpRoundResult ntpMeasureOnce(const QString& server);
    double applyMedianFilter(const QVector<double>& offsets);
    static double ntpToMs(uint32_t sec, uint32_t frac);
    static void systemToNtp(uint32_t& sec, uint32_t& frac);
    static void systemTimePreciseToNtp(uint32_t& sec, uint32_t& frac);

    // V0.0.3: HTTP Date header measurement
    NtpRoundResult httpMeasureOnce(const QString& url);

    // Sync loop
    void syncLoopInternal(const QString& server, bool useHttp);
};

#endif
