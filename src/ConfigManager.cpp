#include "ConfigManager.h"
#include "VersionInfo.h"
#include "AppDefs.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QStringConverter>

ConfigManager& ConfigManager::instance() {
    static ConfigManager inst;
    return inst;
}

QString ConfigManager::configFilePath() const {
    if (m_filePath.isEmpty()) {
        QString dir = QCoreApplication::applicationDirPath();
        m_filePath = dir + "/" FRANKACER_APP_NAME "_config.ini";
    }
    return m_filePath;
}

// ============================================================================
// V0.0.25-fix: load() 改用 QFile 读取 INI — 与 save() 对称化
//
// 根因: 旧方案 load() 使用 QSettings(path, IniFormat) 读取，
//       QSettings 析构时自动调用 sync()，可能:
//       1. 剥离所有注释（用户手工编辑的备注丢失）
//       2. "规范化"文件格式（重排、编码变更、BOM 添加）
//       3. 将逗号视为列表分隔符，破坏 coordinates/delays 值
//       4. 在文件不存在时创建空 INI 文件
//       这些副作用导致用户观察到的"每次重启自动重新生成INI"
//
// 修复: load() 与 save() 统一使用 QFile，实现纯读取、零副作用:
//   - 不调用 QSettings，无 sync()、无格式规范化、无 BOM
//   - 直接逐行解析 key=value，保留原始字符串（无逗号分割）
//   - INI 文件不存在时仅使用 AppDefs.h 默认值，不创建文件
//   - V0.0.24 的 QStringList join workaround 不再需要（根因已消除）
// ============================================================================
void ConfigManager::load() {
    QMutexLocker locker(&m_mutex);
    // V0.0.7: 清除残留键，避免 stale data 污染 reload
    m_data.clear();

    // 先填充 AppDefs.h 默认值（INI 文件缺失或键缺失时使用）
    m_data["theme"]                   = FRANKACER_DEFAULT_THEME;
    m_data["triggerTime"]             = FRANKACER_DEFAULT_TRIGGER_TIME;
    m_data["offset"]                  = FRANKACER_DEFAULT_OFFSET;
    m_data["coordinates"]             = QString("");
    m_data["delays"]                  = QString("");
    m_data["repeat"]                  = FRANKACER_DEFAULT_REPEAT;
    m_data["firstPointCompensation"]  = FRANKACER_DEFAULT_FIRST_POINT_COMP;
    m_data["logKeepDays"]             = FRANKACER_DEFAULT_LOG_KEEP_DAYS;
    m_data["ntp_server_order"]        = QString("");
    m_data["ntp_target_accuracy_ms"]  = FRANKACER_DEFAULT_NTP_ACCURACY;
    m_data["ntp_consecutive_pass"]    = FRANKACER_DEFAULT_NTP_CONSECUTIVE;
    m_data["ntp_last_url"]            = QString("");
    m_data["ntp_custom_urls"]         = QString("");
    m_data["batchFlushInterval"]      = FRANKACER_DEFAULT_BATCH_FLUSH;

    QString path = configFilePath();

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        // INI 文件不存在 — 使用全部默认值，不创建文件
        return;
    }

    QTextStream in(&file);
    in.setEncoding(QStringConverter::Utf8);

    // INI 段名 → 键名前缀映射 (QSettings beginGroup 行为模拟)
    // [General] 段的键无前缀，[Performance] 段的键也无前缀（但存储在独立命名空间）
    // 当前 batchFlushInterval 在 [Performance] 段，其余在 [General] 段
    QString currentSection;

    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();

        // 跳过空行和注释
        if (line.isEmpty() || line.startsWith(';') || line.startsWith('#')) {
            continue;
        }

        // 检测段头
        if (line.startsWith('[') && line.endsWith(']')) {
            currentSection = line.mid(1, line.length() - 2).trimmed();
            continue;
        }

        // 解析 key=value
        int eqPos = line.indexOf('=');
        if (eqPos <= 0) continue;  // 无 '=' 或键名为空

        QString key   = line.left(eqPos).trimmed();
        QString value = line.mid(eqPos + 1).trimmed();

        // 跳过 logMode (V10.2.0 已移除，保留读取但不存储)
        if (key == "logMode") continue;

        // 根据 INI 段和键名映射到 m_data
        // [General] 段: 直接按键名存储
        // [Performance] 段: batchFlushInterval
        if (currentSection == "Performance") {
            if (key == "batchFlushInterval") {
                m_data["batchFlushInterval"] = value.toInt();
            }
            // 忽略 [Performance] 段中未知的键
        } else {
            // [General] 段 (或无段头 — 向后兼容旧 INI 格式)
            if (m_data.contains(key)) {
                // 已知键: 按类型转换存储
                if (key == "theme" || key == "offset" || key == "firstPointCompensation" ||
                    key == "logKeepDays" || key == "ntp_target_accuracy_ms" ||
                    key == "ntp_consecutive_pass" || key == "batchFlushInterval") {
                    m_data[key] = value.toInt();
                } else {
                    // 字符串键: 直接存储原始值（不拆分逗号！）
                    m_data[key] = value;
                }
            }
            // 忽略未知键（向前兼容：新版本可能新增键，旧版本 INI 中的新键不应报错）
        }
    }

    file.close();
}

void ConfigManager::save() {
    QMutexLocker locker(&m_mutex);
    QString path = configFilePath();

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return;

    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);

    // ================================================================
    // 文件头
    // ================================================================
    out << "; " FRANKACER_APP_NAME " Configuration\n";
    out << "; Version: " FRANKACER_VERSION "\n";
    out << "; Modified values are preserved; comments are regenerated on each save.\n";
    out << ";\n";

    // ================================================================
    // [General] 段
    // ================================================================
    out << "[General]\n";
    out << "; Theme: 1=Dark 2=Blue 3=Green 4=Purple 5=Orange\n";
    out << "theme=" << m_data["theme"].toInt() << "\n\n";

    out << "; Daily trigger time (HH:MM:SS)\n";
    out << "triggerTime=" << m_data["triggerTime"].toString() << "\n\n";

    out << "; Click offset in milliseconds (added to planned time)\n";
    out << "offset=" << m_data["offset"].toInt() << "\n\n";

    out << "; Click coordinates: \"x1,y1 x2,y2 ...\"\n";
    out << "coordinates=" << m_data["coordinates"].toString() << "\n\n";

    out << "; Inter-point delays: \"d1,d2,...\" (auto-synced with coordinate count)\n";
    out << "delays=" << m_data["delays"].toString() << "\n\n";

    out << "; Repeat: \"count@interval_ms\" (e.g. \"500@15\")\n";
    out << "repeat=" << m_data["repeat"].toString() << "\n\n";

    out << "; First-point compensation in nanoseconds (0 = CLC auto, 0 ~ 100000)\n";
    out << "firstPointCompensation=" << m_data["firstPointCompensation"].toInt() << "\n\n";

    out << "; Log retention days\n";
    out << "logKeepDays=" << m_data["logKeepDays"].toInt() << "\n\n";

    out << "; NTP server order (semicolon-separated)\n";
    out << "ntp_server_order=" << m_data["ntp_server_order"].toString() << "\n\n";

    out << "; NTP target accuracy in milliseconds\n";
    out << "ntp_target_accuracy_ms=" << m_data["ntp_target_accuracy_ms"].toInt() << "\n\n";

    out << "; NTP consecutive pass count required\n";
    out << "ntp_consecutive_pass=" << m_data["ntp_consecutive_pass"].toInt() << "\n\n";

    out << "; NTP last used server URL\n";
    out << "ntp_last_url=" << m_data["ntp_last_url"].toString() << "\n\n";

    out << "; NTP custom URLs (semicolon-separated)\n";
    out << "ntp_custom_urls=" << m_data["ntp_custom_urls"].toString() << "\n\n";

    // ================================================================
    // [Performance] 段
    // ================================================================
    out << "[Performance]\n";
    out << "; ============================================================================\n";
    out << "; batchFlushInterval — SQLite 批量写入间隔 (每次事务提交的点击事件数)\n";
    out << "; ============================================================================\n";
    out << ";\n";
    out << "; 推荐默认值: 256\n";
    out << ";\n";
    out << "; 推算过程:\n";
    out << ";   1. 256 = 2^8, 是 2 的幂次\n";
    out << ";      -> 与 CPU 缓存行 (64B) 和内存页 (4KB) 地址对齐友好\n";
    out << ";      -> 减少跨缓存行/跨页访问带来的额外延迟\n";
    out << ";\n";
    out << ";   2. 内存占用估算:\n";
    out << ";      每个 HistoricalCompensationPoint ≈ 48 bytes\n";
    out << ";      256 × 48B = 12,288 bytes ≈ 12KB\n";
    out << ";      远小于 L1 数据缓存 (32~64KB), 批次数据完全命中缓存\n";
    out << ";\n";
    out << ";   3. IO 效率:\n";
    out << ";      SQLite 每次事务有固定开销 (WAL checkpoint, fsync)\n";
    out << ";      256条/批 vs 128条/批 -> 事务次数减少 ~50%\n";
    out << ";      以 5000 次点击为例:\n";
    out << ";        128条/批: 5000/128 ≈ 39 次事务\n";
    out << ";        256条/批: 5000/256 ≈ 20 次事务\n";
    out << ";\n";
    out << ";   4. 响应性:\n";
    out << ";      假设点击间隔 5ms: 256 × 5ms = 1280ms/批\n";
    out << ";      最坏情况下用户等待 ~1.3 秒即可看到一批数据写入完成\n";
    out << ";      若值过大 (如 1024): 1024 × 5ms = 5120ms, 响应延迟增加\n";
    out << ";\n";
    out << "; 调参建议:\n";
    out << ";   - 减小 (如 64/128): 更频繁写入, IO 开销增加, 适合调试\n";
    out << ";   - 增大 (如 512/1024): IO 更高效, 但响应延迟增加, 内存压力增大\n";
    out << ";   - 保持 256: 大多数场景的最佳平衡点\n";
    out << "; ============================================================================\n";
    out << "batchFlushInterval=" << m_data["batchFlushInterval"].toInt() << "\n";

    file.close();
}

QVariant ConfigManager::get(const QString& key, const QVariant& defaultValue) const {
    QMutexLocker locker(&m_mutex);
    return m_data.value(key, defaultValue);
}

void ConfigManager::set(const QString& key, const QVariant& value) {
    QMutexLocker locker(&m_mutex);
    m_data[key] = value;
    // V10.2.0: 批量模式下不写磁盘
    if (!m_batchMode) {
        locker.unlock(); // 先释放锁再保存（save()内部也有锁）
        save();
    }
}

// ============================================================================
// V10.2.0: 延迟批量保存
// ============================================================================
void ConfigManager::beginBatch() {
    QMutexLocker locker(&m_mutex);
    m_batchMode = true;
}

void ConfigManager::endBatch() {
    {
        QMutexLocker locker(&m_mutex);
        m_batchMode = false;
    }
    save();
}
