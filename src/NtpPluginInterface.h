#ifndef NTP_PLUGIN_INTERFACE_H
#define NTP_PLUGIN_INTERFACE_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// NTP plugin interface identifier
#include "VersionInfo.h"
#define NTP_PLUGIN_IID FRANKACER_NTP_PLUGIN_IID

// Single NTP sync round result
struct NtpRoundResult {
    int roundNumber = 0;
    double offsetMs = 0.0;
    double roundTripMs = 0.0;
    bool passed = false;
    QString errorString;
};

// Final sync summary
struct NtpSyncSummaryData {
    QString server;
    int totalRounds = 0;
    int consecutivePass = 0;
    double finalOffsetMs = 0.0;
    double bestOffsetMs = 0.0;
    bool success = false;
    QString errorString;
};

class NtpPluginInterface : public QObject {
    Q_OBJECT
public:
    explicit NtpPluginInterface(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~NtpPluginInterface() = default;

    // Plugin metadata
    virtual QString pluginName() const = 0;
    virtual QString pluginVersion() const = 0;
    virtual QString description() const = 0;

    // Server management
    virtual QStringList availableServers() const = 0;
    virtual QStringList currentServers() const = 0;
    virtual void setServers(const QStringList& servers) = 0;

    // Sync control
    virtual void startSync(int serverIndex) = 0;
    virtual void startSyncWithUrl(const QString& url) = 0;
    virtual void cancelSync() = 0;
    virtual bool isSyncing() const = 0;

    // Configuration
    virtual double targetAccuracyMs() const = 0;
    virtual void setTargetAccuracyMs(double ms) = 0;
    virtual int consecutivePassRequired() const = 0;
    virtual void setConsecutivePassRequired(int n) = 0;

    // V10: Median filtering
    virtual int medianSampleCount() const = 0;
    virtual void setMedianSampleCount(int count) = 0;

    // V10: Smooth time adjustment
    virtual bool smoothAdjustEnabled() const = 0;
    virtual void enableSmoothAdjust(bool enable) = 0;
    virtual int smoothSteps() const = 0;
    virtual void setSmoothSteps(int steps) = 0;
    virtual int smoothIntervalMs() const = 0;
    virtual void setSmoothIntervalMs(int ms) = 0;

    // Status
    virtual double getLastOffsetMs() const = 0;
    virtual double getLastRttMs() const = 0;

signals:
    void roundComplete(const NtpRoundResult& result);
    void syncFinished(const NtpSyncSummaryData& summary);
};

Q_DECLARE_INTERFACE(NtpPluginInterface, NTP_PLUGIN_IID)

#endif // NTP_PLUGIN_INTERFACE_H
