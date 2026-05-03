#ifndef CONFIG_MANAGER_H
#define CONFIG_MANAGER_H

#include <QString>
#include <QVariant>
#include <QMap>
#include <QMutex>

// ============================================================================
// V10.2.0 ConfigManager — 支持延迟批量保存
// beginBatch() 后的 set() 只更新内存，不写磁盘
// endBatch() 一次性将所有变更写入配置文件
// 非batch模式下 set() 仍然立即保存（保持向后兼容）
// ============================================================================
class ConfigManager {
public:
    static ConfigManager& instance();

    void load();
    void save();

    QVariant get(const QString& key, const QVariant& defaultValue = QVariant()) const;
    void set(const QString& key, const QVariant& value);

    // V10.2.0: 延迟批量保存模式
    void beginBatch();
    void endBatch();
    bool isInBatch() const { return m_batchMode; }

    QString configFilePath() const;

private:
    ConfigManager() = default;
    QMap<QString, QVariant> m_data;
    mutable QString m_filePath;
    mutable QMutex m_mutex;

    // V10.2.0
    bool m_batchMode = false;
};

#endif
