#include "PluginManager.h"
#include <QPluginLoader>
#include <QDir>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDebug>

PluginManager::PluginManager(QObject *parent) : QObject(parent) {
    // Determine plugins directory: <app_dir>/plugins
    m_pluginsDir = QCoreApplication::applicationDirPath() + "/plugins";
}

PluginManager::~PluginManager() {
    // V0.0.7.13: 卸载 DLL 前确保插件的同步线程已完全停止
    // 旧方案: 直接 loader->unload()，若插件内部线程仍在执行 DLL 代码 → ACCESS_VIOLATION
    if (m_ntpPlugin) {
        if (m_ntpPlugin->isSyncing()) {
            m_ntpPlugin->cancelSync();
        }
        m_ntpPlugin = nullptr;
    }
    if (m_ntpPluginLoader) {
        QPluginLoader* loader = qobject_cast<QPluginLoader*>(m_ntpPluginLoader);
        if (loader) {
            loader->unload();
            delete loader;
        }
    }
}

void PluginManager::loadAllPlugins() {
    // Ensure plugins directory exists
    QDir dir(m_pluginsDir);
    if (!dir.exists()) {
        dir.mkpath(".");
    }

    // Try to load NTP plugin
    QStringList patterns;
#ifdef Q_OS_WIN
    patterns << "*ntp*.dll";
#elif defined(Q_OS_MAC)
    patterns << "*ntp*.dylib";
#else
    patterns << "*ntp*.so";
#endif

    QStringList pluginFiles = dir.entryList(patterns, QDir::Files);
    for (const auto& file : pluginFiles) {
        QString fullPath = dir.absoluteFilePath(file);
        if (loadNtpPlugin(fullPath)) {
            break;  // Only need one NTP plugin
        }
    }

    if (m_ntpPlugin) {
        qDebug() << "NTP plugin loaded:" << m_ntpPlugin->pluginName()
                 << "v" << m_ntpPlugin->pluginVersion();
    }
}

bool PluginManager::loadNtpPlugin(const QString& path) {
    QPluginLoader* loader = new QPluginLoader(path, this);
    if (!loader->load()) {
        qDebug() << "Failed to load plugin:" << path
                 << "Error:" << loader->errorString();
        delete loader;
        return false;
    }

    QObject* instance = loader->instance();
    if (!instance) {
        qDebug() << "Plugin instance is null:" << path;
        loader->unload();
        delete loader;
        return false;
    }

    NtpPluginInterface* plugin = qobject_cast<NtpPluginInterface*>(instance);
    if (!plugin) {
        qDebug() << "Plugin does not implement NtpPluginInterface:" << path;
        loader->unload();
        delete loader;
        return false;
    }

    m_ntpPlugin = plugin;
    m_ntpPluginLoader = loader;
    return true;
}

QJsonObject PluginManager::ntpPluginInfo() const {
    QJsonObject info;
    if (m_ntpPlugin) {
        info["name"] = m_ntpPlugin->pluginName();
        info["version"] = m_ntpPlugin->pluginVersion();
        info["description"] = m_ntpPlugin->description();
        info["servers"] = QJsonArray::fromStringList(m_ntpPlugin->availableServers());
        info["loaded"] = true;
    } else {
        info["loaded"] = false;
    }
    return info;
}

QStringList PluginManager::pluginDirs() const {
    return QStringList() << m_pluginsDir;
}
