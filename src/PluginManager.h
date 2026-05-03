#ifndef PLUGIN_MANAGER_H
#define PLUGIN_MANAGER_H

#include <QObject>
#include <QJsonObject>
#include <QMap>
#include "NtpPluginInterface.h"

class PluginManager : public QObject {
    Q_OBJECT
public:
    explicit PluginManager(QObject *parent = nullptr);
    ~PluginManager();

    // Load all plugins from the plugins directory
    void loadAllPlugins();

    // Get NTP plugin (may return nullptr if not loaded)
    NtpPluginInterface* ntpPlugin() const { return m_ntpPlugin; }

    // Check if NTP plugin is available
    bool hasNtpPlugin() const { return m_ntpPlugin != nullptr; }

    // Get plugin info
    QJsonObject ntpPluginInfo() const;

    QStringList pluginDirs() const;

private:
    NtpPluginInterface* m_ntpPlugin = nullptr;
    QObject* m_ntpPluginLoader = nullptr;
    QString m_pluginsDir;
    bool loadNtpPlugin(const QString& path);
};

#endif // PLUGIN_MANAGER_H
