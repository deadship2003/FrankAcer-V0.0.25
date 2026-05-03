#include "NtpSyncDialog.h"
#include "NtpPluginInterface.h"
#include "EnhancedLogger.h"
#include "ThemeManager.h"
#include "ConfigManager.h"
#include "VersionInfo.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QDateTime>
#include <QFont>
#include <QKeyEvent>
#include <QScrollBar>
#include <QLineEdit>
#include <algorithm>
#include <cmath>

static QString ntpDarken(const QString& hex, float f) {
    bool ok = false;
    int r = hex.mid(1, 2).toInt(&ok, 16);
    int g = hex.mid(3, 2).toInt(&ok, 16);
    int b = hex.mid(5, 2).toInt(&ok, 16);
    if (!ok) return hex;
    return QString("#%1%2%3")
        .arg(static_cast<int>(r * f), 2, 16, QChar('0'))
        .arg(static_cast<int>(g * f), 2, 16, QChar('0'))
        .arg(static_cast<int>(b * f), 2, 16, QChar('0'));
}

// V0.0.13-fix: 格式化 Offset 值，强制显示 +/- 符号，右对齐
static QString fmtOffset(double value, int width = 9, int prec = 3) {
    QString s = (value >= 0)
        ? QString("+%1").arg(value, 0, 'f', prec)
        : QString("%1").arg(value, 0, 'f', prec);
    return s.rightJustified(width);
}

NtpSyncDialog::NtpSyncDialog(NtpPluginInterface* plugin,
                             EnhancedLogger* logger,
                             const ThemeConfig* theme,
                             QWidget* parent)
    : QDialog(parent, Qt::Dialog | Qt::WindowCloseButtonHint)
    , m_plugin(plugin)
    , m_logger(logger)
    , m_quitBtn(nullptr)
{
    setAttribute(Qt::WA_DeleteOnClose, true);
    setModal(false);
    setWindowFlags(windowFlags() | Qt::WindowMinMaxButtonsHint);
    setWindowTitle(QStringLiteral("NTP/HTTP Time Offset Monitor"));
    setupUI(theme);
}

NtpSyncDialog::~NtpSyncDialog() {
    // V0.0.7.13: 先断开所有信号连接，防止析构期间收到延迟到达的 QueuedConnection 信号
    if (m_plugin) {
        disconnect(m_plugin, nullptr, this, nullptr);
    }
    cleanupSync();
}

void NtpSyncDialog::setupUI(const ThemeConfig* theme) {
    QString bg, panelBg, accent, textFg, logBg;
    if (theme) {
        bg       = theme->bgColor;
        panelBg  = ntpDarken(theme->bgColor, 0.85f);
        accent   = theme->accentColor;
        textFg   = theme->fgColor;
        logBg    = ntpDarken(theme->bgColor, 0.6f);
        m_successColor = theme->successColor;
        m_warningColor = theme->warningColor;
        m_errorColor   = theme->errorColor;
        m_infoColor    = theme->infoColor;
        m_dimColor     = theme->dimFg;
    } else {
        // Fallback: Dracula (默认主题 index=1) 颜色
        bg = "#1e1f28"; panelBg = "#282a36"; accent = "#bd93f9";
        textFg = "#f8f8f2"; logBg = "#1e1f28";
        m_successColor = "#50fa7b"; m_warningColor = "#f1fa8c";
        m_errorColor = "#ff5555"; m_infoColor = "#8be9fd"; m_dimColor = "#6272a4";
    }

    setObjectName("ntpSyncDialog");
    setStyleSheet(QString(
        "#ntpSyncDialog { background-color: %1; border: 1px solid %2; border-radius: 6px; }"
        "QLabel { color: %3; background: transparent; }"
        "QComboBox { color: %3; background: %4; border: 1px solid %2; "
        "  border-radius: 4px; padding: 4px 8px; min-height: 24px; }"
        "QComboBox::drop-down { border: none; width: 0px; }"
        "QComboBox QAbstractItemView { background: %4; color: %3; "
        "  selection-background-color: %2; border: 1px solid %2; }"
        "QComboBox QLineEdit { color: %3; background: %4; border: none; padding: 2px 4px; }"
    ).arg(bg, accent, textFg, panelBg));

    setMinimumSize(600, 480);
    resize(660, 520);

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(14, 12, 14, 12);
    mainLayout->setSpacing(8);

    auto* titleLabel = new QLabel(QStringLiteral("  NTP/HTTP Time Offset Monitor"));
    QFont titleFont("Consolas", 11);
    titleFont.setStyleHint(QFont::Monospace);
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    titleLabel->setStyleSheet(QString("color: %1; padding-bottom: 2px;").arg(accent));
    mainLayout->addWidget(titleLabel);

    auto* sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet(QString("color: %1; max-height: 1px;").arg(accent));
    mainLayout->addWidget(sep);

    auto* serverRow = new QHBoxLayout;
    serverRow->setSpacing(8);

    auto* serverLabel = new QLabel(QStringLiteral("URL:"));
    QFont labelFont("Consolas", 10);
    labelFont.setStyleHint(QFont::Monospace);
    serverLabel->setFont(labelFont);
    serverRow->addWidget(serverLabel);

    m_serverCombo = new QComboBox;
    QFont comboFont("Consolas", 10);
    comboFont.setStyleHint(QFont::Monospace);
    m_serverCombo->setFont(comboFont);
    m_serverCombo->setEditable(true);
    m_serverCombo->setInsertPolicy(QComboBox::InsertAtTop);
    if (m_plugin) {
        m_serverCombo->addItems(m_plugin->availableServers());
    }
    loadCustomUrls();
    serverRow->addWidget(m_serverCombo, 1);

    // V0.0.5-fix: 用独立 QPushButton 绘制下拉箭头，颜色同步主题 accent
    auto* dropBtn = new QPushButton(QStringLiteral("▼"));
    dropBtn->setFixedSize(28, 28);
    dropBtn->setCursor(Qt::PointingHandCursor);
    dropBtn->setStyleSheet(QString(
        "QPushButton { color: %1; background: transparent; border: 1px solid %2; "
        "  border-radius: 3px; font-size: 14px; }"
        "QPushButton:hover { background-color: %3; }"
    ).arg(accent, accent, ntpDarken(accent, 0.3f)));
    QObject::connect(dropBtn, &QPushButton::clicked, this, [this]() {
        m_serverCombo->showPopup();
    });
    serverRow->addWidget(dropBtn);
    mainLayout->addLayout(serverRow);

    auto* hintLabel = new QLabel(
        QStringLiteral("  NTP: hostname (e.g. ntp.example.com)  |  HTTP: URL or bare domain (e.g. example.com)"));
    QFont hintFont("Consolas", 8);
    hintFont.setStyleHint(QFont::Monospace);
    hintLabel->setFont(hintFont);
    hintLabel->setStyleSheet(QString("color: %1;").arg(m_dimColor));
    hintLabel->setWordWrap(true);
    mainLayout->addWidget(hintLabel);

    m_statusLabel = new QLabel(QStringLiteral("Ready | S=Start  X=Stop  Q=Exit"));
    QFont statusFont("Consolas", 9);
    statusFont.setStyleHint(QFont::Monospace);
    m_statusLabel->setFont(statusFont);
    m_statusLabel->setStyleSheet(QString("color: %1;").arg(m_dimColor));
    mainLayout->addWidget(m_statusLabel);

    m_logArea = new QPlainTextEdit;
    m_logArea->setReadOnly(true);
    QFont logFont("Consolas", 9);
    logFont.setStyleHint(QFont::Monospace);
    m_logArea->setFont(logFont);
    m_logArea->setStyleSheet(QString(
        "QPlainTextEdit { background-color: %1; color: %2; "
        "  border: 1px solid %3; border-radius: 4px; padding: 4px; }"
        "QScrollBar:vertical { width: 10px; background: %4; }"
        "QScrollBar::handle:vertical { background: %5; border-radius: 4px; min-height: 30px; }"
    ).arg(logBg, textFg, ntpDarken(accent, 0.3f), panelBg, m_dimColor));
    m_logArea->setMaximumBlockCount(2000);
    mainLayout->addWidget(m_logArea, 1);

    // ========================================================================
    // V0.0.14: 按钮居中布局 + 新增Quit按钮 + Q快捷键
    // Zai.cpp 参考实现: 按钮居中对齐 + Quit按钮 + Q键退出
    // ========================================================================
    auto* btnLayout = new QHBoxLayout;
    btnLayout->setSpacing(10);
    btnLayout->addStretch();  // V0.0.14: 居中对齐 — 左侧伸缩

    m_startBtn = new QPushButton(QStringLiteral("  Start [S]  "));
    QFont btnFont("Consolas", 10);
    btnFont.setStyleHint(QFont::Monospace);
    m_startBtn->setFont(btnFont);
    m_startBtn->setCursor(Qt::PointingHandCursor);
    m_startBtn->setStyleSheet(QString(
        "QPushButton { background-color: %1; color: %2; border: 1px solid %2; "
        "  border-radius: 4px; padding: 6px 20px; }"
        "QPushButton:hover { background-color: %3; }"
        "QPushButton:disabled { color: %4; border-color: %4; }"
    ).arg(ntpDarken(accent, 0.25f), accent, ntpDarken(accent, 0.4f), m_dimColor));
    btnLayout->addWidget(m_startBtn);

    m_stopBtn = new QPushButton(QStringLiteral("  Stop [X]  "));
    m_stopBtn->setFont(btnFont);
    m_stopBtn->setCursor(Qt::PointingHandCursor);
    m_stopBtn->setStyleSheet(QString(
        "QPushButton { background-color: %1; color: %2; border: 1px solid %2; "
        "  border-radius: 4px; padding: 6px 20px; }"
        "QPushButton:hover { background-color: %3; }"
        "QPushButton:disabled { color: %4; border-color: %4; }"
    ).arg(ntpDarken(m_errorColor, 0.25f), m_errorColor,
          ntpDarken(m_errorColor, 0.4f), m_dimColor));
    m_stopBtn->setEnabled(false);
    btnLayout->addWidget(m_stopBtn);

    // V0.0.14: 新增Quit按钮
    // Zai.cpp 参考实现: Quit按钮 + Q快捷键
    m_quitBtn = new QPushButton(QStringLiteral("  Quit [Q]  "));
    m_quitBtn->setFont(btnFont);
    m_quitBtn->setCursor(Qt::PointingHandCursor);
    m_quitBtn->setStyleSheet(QString(
        "QPushButton { background-color: %1; color: %2; border: 1px solid %2; "
        "  border-radius: 4px; padding: 6px 20px; }"
        "QPushButton:hover { background-color: %3; }"
    ).arg(ntpDarken(m_dimColor, 0.25f), m_dimColor, ntpDarken(m_dimColor, 0.4f)));
    btnLayout->addWidget(m_quitBtn);

    btnLayout->addStretch();  // V0.0.14: 居中对齐 — 右侧伸缩
    mainLayout->addLayout(btnLayout);

    connect(m_startBtn, &QPushButton::clicked, this, &NtpSyncDialog::onStartSync);
    connect(m_stopBtn, &QPushButton::clicked, this, &NtpSyncDialog::onStopSync);
    connect(m_quitBtn, &QPushButton::clicked, this, [this]() {
        if (m_syncActive) onStopSync();
        reject();
    });
    connect(m_serverCombo->lineEdit(), &QLineEdit::returnPressed, this, &NtpSyncDialog::onCustomUrlEntered);

    if (m_plugin) {
        connect(m_plugin, &NtpPluginInterface::roundComplete,
                this, &NtpSyncDialog::onRoundComplete, Qt::QueuedConnection);
        connect(m_plugin, &NtpPluginInterface::syncFinished,
                this, &NtpSyncDialog::onSyncFinished, Qt::QueuedConnection);
    }
}

void NtpSyncDialog::loadCustomUrls() {
    QString lastUrl = ConfigManager::instance().get("ntp_last_url", "").toString();
    QString customUrlsStr = ConfigManager::instance().get("ntp_custom_urls", "").toString();
    if (!customUrlsStr.isEmpty()) {
        QStringList customUrls = customUrlsStr.split(',', Qt::SkipEmptyParts);
        for (const auto& url : customUrls) {
            QString trimmed = url.trimmed();
            if (!trimmed.isEmpty() && m_serverCombo->findText(trimmed) < 0) {
                m_serverCombo->addItem(trimmed);
            }
        }
    }
    if (!lastUrl.isEmpty()) {
        int idx = m_serverCombo->findText(lastUrl);
        if (idx >= 0) m_serverCombo->setCurrentIndex(idx);
        else m_serverCombo->setCurrentText(lastUrl);
    }
}

void NtpSyncDialog::saveCustomUrl(const QString& url) {
    if (url.trimmed().isEmpty()) return;
    QString trimmed = url.trimmed();
    ConfigManager::instance().set("ntp_last_url", trimmed);
    QStringList customUrls = ConfigManager::instance().get("ntp_custom_urls", "").toString()
        .split(',', Qt::SkipEmptyParts);
    bool found = false;
    for (auto& u : customUrls) {
        if (u.trimmed() == trimmed) { found = true; break; }
    }
    if (!found) {
        customUrls.prepend(trimmed);
        while (customUrls.size() > 10) customUrls.removeLast();
        ConfigManager::instance().set("ntp_custom_urls", customUrls.join(','));
    }
    if (m_logger) m_logger->info(QString("[NTP] URL saved: %1").arg(trimmed));
}

void NtpSyncDialog::onCustomUrlEntered() {
    QString url = m_serverCombo->currentText().trimmed();
    if (!url.isEmpty()) {
        saveCustomUrl(url);
        m_statusLabel->setText(QStringLiteral("URL saved: %1 | S=Start").arg(url));
        m_statusLabel->setStyleSheet(QString("color: %1;").arg(m_successColor));
    }
}

void NtpSyncDialog::onStartSync() {
    if (!m_plugin) {
        appendLog("[ERROR] NTP plugin not loaded", m_errorColor);
        return;
    }
    if (m_plugin->isSyncing()) {
        appendLog("[WARN] Measurement already in progress", m_warningColor);
        return;
    }
    QString server = m_serverCombo->currentText().trimmed();
    if (server.isEmpty()) {
        appendLog("[ERROR] Please enter a server address or URL", m_errorColor);
        return;
    }
    saveCustomUrl(server);
    QString lower = server.toLower();
    bool useHttp = lower.startsWith("http://") || lower.startsWith("https://");
    if (!useHttp && lower.contains('.') && !lower.contains("ntp")) {
        useHttp = true;
        server = "https://" + server;
    }
    m_logArea->clear();
    m_roundCount = 0;
    m_roundResults.clear();
    m_isHttpMode = useHttp;
    // V0.0.7.11: 重置 HTTP EMA 状态
    m_httpEmaOffset = 0.0;
    m_httpEmaInitialized = false;
    appendLog(versionBuildInfo(), m_infoColor);
    appendLog(QString("=== Time Offset Measurement Started ==="));
    appendLog(QString("Target: %1").arg(server));
    appendLog(QString("Protocol: %1").arg(useHttp ? "HTTP (Date header)" : "NTP (UDP)"));
    appendLog(QString("Median samples: %1 | Mode: continuous")
        .arg(useHttp ? 1 : m_plugin->medianSampleCount()));
    // V0.0.14: H-N 算法说明
    // Zai.cpp 参考实现: H1-H5算法公式和符号语义
    if (useHttp) {
        appendLog(QString("Algorithm: H1 theta=(T1+T4)/2-T3 | H2 advance=RTT/2-Offset_w | H3 RTT_w=1/RTT^2 weighted | H4 Best=|offset|_min | H5 direction"));
    } else {
        appendLog(QString("Algorithm: H1 theta=[(T1-T2)+(T4-T3)]/2 (RFC 5905) | H2 advance=RTT/2-Offset_w | H3 RTT_w=1/RTT^2 weighted | H4 Best=|offset|_min | H5 direction"));
    }
    if (useHttp) {
        appendLog(QString("Note: Offset/RTT measurement only (no PASS/FAIL threshold)"));
    } else {
        appendLog(QString("Target accuracy: %1ms").arg(m_plugin->targetAccuracyMs(), 0, 'f', 1));
    }
    appendLog(QString(70, '-'));
    // V0.0.3B-fix11: 表头与数据列精确对齐
    if (useHttp) {
        appendLog(QStringLiteral("                     Offset(ms)          RTT(ms)"));
    } else {
        appendLog(QStringLiteral("                     Offset(ms)          RTT(ms)       Status"));
    }
    appendLog(QString(70, '-'));
    m_startBtn->setEnabled(false);
    m_serverCombo->setEnabled(false);
    m_stopBtn->setEnabled(true);
    m_syncActive = true;
    m_statusLabel->setText(QStringLiteral("Measuring... X=Stop  Q=Stop&Exit"));
    m_statusLabel->setStyleSheet(QString("color: %1;").arg(m_infoColor));
    m_plugin->startSyncWithUrl(server);
    if (m_logger) {
        m_logger->info(QString("[NTP] Measurement started: url=%1 protocol=%2 %3")
            .arg(server).arg(useHttp ? "HTTP" : "NTP").arg(versionBuildInfo()));
    }
}

void NtpSyncDialog::onStopSync() {
    if (m_plugin && m_plugin->isSyncing()) m_plugin->cancelSync();
    appendLog("");
    appendLog(QString("=== Measurement STOPPED at %1 ===")
        .arg(QDateTime::currentDateTime().toString("HH:mm:ss.zzz")), m_warningColor);
    if (m_logger) m_logger->info("[NTP] Measurement stopped by user");
    cleanupSync();
    m_stopBtn->setEnabled(false);
    m_statusLabel->setText(QStringLiteral("Stopped | S=Restart  Q=Exit"));
    m_statusLabel->setStyleSheet(QString("color: %1;").arg(m_warningColor));
}

void NtpSyncDialog::onRoundComplete(const NtpRoundResult& result) {
    m_roundCount++;
    QString timestamp = QDateTime::currentDateTime().toString("HH:mm:ss.zzz");

    // V0.0.5: 累积有效样本（errorString 为空）用于 Suggested advance 计算
    if (result.errorString.isEmpty()) {
        m_roundResults.append(result);
    }

    if (!result.errorString.isEmpty()) {
        appendLog(QString("[%1] #%2 ERROR: %3").arg(timestamp)
            .arg(result.roundNumber, 4).arg(result.errorString), m_errorColor);
    } else if (m_isHttpMode) {
        // V0.0.7.11: EMA 平滑后显示
        double displayOffset = result.offsetMs;
        if (!m_httpEmaInitialized) {
            m_httpEmaOffset = result.offsetMs;
            m_httpEmaInitialized = true;
        } else {
            m_httpEmaOffset = HTTP_EMA_ALPHA * result.offsetMs + (1.0 - HTTP_EMA_ALPHA) * m_httpEmaOffset;
        }
        displayOffset = m_httpEmaOffset;
        // V0.0.14: H5 方向标注
        // Zai.cpp 参考实现: 每轮数据显示方向标注
        QString dirLabel = displayOffset > 0 ? "local ahead" : (displayOffset < 0 ? "server ahead" : "synced");
        appendLog(QString("[%1] #%2 Offset=%3ms RTT=%4ms [%5]")
            .arg(timestamp).arg(result.roundNumber, 4)
            .arg(fmtOffset(displayOffset))
            .arg(result.roundTripMs, 7, 'f', 1)
            .arg(dirLabel));
        if (m_logger && (m_roundCount % 10 == 1)) {
            m_logger->info(QString("[NTP] #%1 Offset=%2ms RTT=%3ms [%4]")
                .arg(result.roundNumber, 4).arg(fmtOffset(displayOffset))
                .arg(result.roundTripMs, 7, 'f', 1).arg(dirLabel));
        }
    } else {
        // NTP 模式 — 保留 PASS/FAIL 判断
        QString passColor = result.passed ? m_successColor : m_errorColor;
        QString passText = result.passed ? "PASS" : "FAIL";
        // V0.0.14: H5 方向标注
        QString dirLabel = result.offsetMs > 0 ? "local ahead" : (result.offsetMs < 0 ? "server ahead" : "synced");
        appendLog(QString("[%1] #%2 Offset=%3ms RTT=%4ms %5 [%6]")
            .arg(timestamp).arg(result.roundNumber, 4)
            .arg(fmtOffset(result.offsetMs))
            .arg(result.roundTripMs, 7, 'f', 1).arg(passText).arg(dirLabel), passColor);
        if (m_logger && (m_roundCount % 10 == 1 || result.passed)) {
            m_logger->info(QString("[NTP] #%1 Offset=%2ms RTT=%3ms %4 [%5]")
                .arg(result.roundNumber, 4).arg(fmtOffset(result.offsetMs))
                .arg(result.roundTripMs, 7, 'f', 1).arg(passText).arg(dirLabel));
        }
    }
    QScrollBar* sb = m_logArea->verticalScrollBar();
    sb->setValue(sb->maximum());
}

void NtpSyncDialog::onSyncFinished(const NtpSyncSummaryData& summary) {
    QString timestamp = QDateTime::currentDateTime().toString("HH:mm:ss.zzz");
    appendLog("");
    appendLog(QString(70, '-'));
    appendLog(QString("[%1] Measurement Summary").arg(timestamp), m_infoColor);
    appendLog(QString("  Target: %1").arg(summary.server));
    appendLog(QString("  Total rounds: %1").arg(summary.totalRounds));

    // ========================================================================
    // V0.0.14: H4 Best Offset — 取|offset|最小样本
    // Zai.cpp 参考实现: Best Offset = min(|offset_i|) 对应的样本
    // ========================================================================
    double bestOffsetMs = summary.bestOffsetMs;
    if (!m_roundResults.isEmpty()) {
        double minAbsOffset = std::abs(m_roundResults[0].offsetMs);
        bestOffsetMs = m_roundResults[0].offsetMs;
        for (const auto& r : m_roundResults) {
            if (std::abs(r.offsetMs) < minAbsOffset) {
                minAbsOffset = std::abs(r.offsetMs);
                bestOffsetMs = r.offsetMs;
            }
        }
    }

    // V0.0.14: H5 方向标注
    // Zai.cpp 参考实现: server ahead / local ahead
    {
        QString bestLabel = bestOffsetMs > 0 ? "local ahead" : (bestOffsetMs < 0 ? "server ahead" : "synced");
        appendLog(QString("  Best  Offset: %1ms [%2]").arg(fmtOffset(bestOffsetMs)).arg(bestLabel));
    }

    // V0.0.7.16: HTTP模式 Final offset 显示EMA平滑值
    if (m_isHttpMode && m_httpEmaInitialized) {
        QString emaLabel = m_httpEmaOffset > 0 ? "local ahead" : (m_httpEmaOffset < 0 ? "server ahead" : "synced");
        appendLog(QString("  Final Offset: %1ms [%2]").arg(fmtOffset(m_httpEmaOffset)).arg(emaLabel));
    } else {
        QString finalLabel = summary.finalOffsetMs > 0 ? "local ahead" : (summary.finalOffsetMs < 0 ? "server ahead" : "synced");
        appendLog(QString("  Final Offset: %1ms [%2]").arg(fmtOffset(summary.finalOffsetMs)).arg(finalLabel));
    }

    if (!summary.errorString.isEmpty()) {
        appendLog(QString("  Stopped: %1").arg(summary.errorString), m_warningColor);
    }

    // V0.0.14: H-N 算法套件输出
    // V0.0.20: Offset_w/RTT_w/2 两种模式均输出；Suggested advance 仅HTTP模式输出
    // Zai.cpp 参考实现: H1-H5算法结果统一输出
    QStringList advanceLines = computeSuggestedAdvance();
    for (const QString& line : advanceLines) {
        appendLog(line, m_warningColor);
    }

    // 清空本轮累积的样本
    m_roundResults.clear();
    appendLog(QString(""));
    appendLog(QString("=== Measurement complete. No system time adjustments were made. ==="), m_infoColor);
    appendLog(versionBuildInfo(), m_dimColor);

    // V0.0.5-fix: 状态栏数值右对齐
    QString statusText = QString("Rounds: %1 | Best: %2ms | S=Restart  Q=Exit")
        .arg(summary.totalRounds).arg(fmtOffset(bestOffsetMs));
    m_statusLabel->setText(statusText);
    m_statusLabel->setStyleSheet(QString("color: %1;").arg(m_successColor));
    if (m_logger) {
        m_logger->info(QString("[NTP] Summary: target=%1 rounds=%2 best=%3ms %4")
            .arg(summary.server).arg(summary.totalRounds)
            .arg(bestOffsetMs, 0, 'f', 3).arg(versionBuildInfo()));
    }
    cleanupSync();
    m_stopBtn->setEnabled(false);
    m_startBtn->setEnabled(true);
    m_serverCombo->setEnabled(true);
}

// ============================================================================
// V0.0.14: H-N 算法套件
// ============================================================================
//
// 【算法名称】H-N 算法套件 (H1-H5)
//
// Zai.cpp 参考实现:
//   H1 Offset: 1/RTT²逆方差加权 + 异常剔除(RTT>2×中位数) + 预热排除(前3样本)
//   H2 Suggested advance: RTT_w/2 - Offset_w
//   H3 RTT统计: 1/RTT²加权替代中位数, 修正off-by-one
//   H4 Best Offset: 取|offset|最小样本 (在onSyncFinished中实现)
//   H5 方向标注: server ahead / local ahead
//
// 【设计理念】
//   1/RTT² 逆方差加权比 1/RTT 反比加权更激进地抑制高延迟坏样本:
//     1/RTT  权重: RTT=100ms → w=0.01,  RTT=500ms → w=0.002  (5:1)
//     1/RTT² 权重: RTT=100ms → w=0.0001, RTT=500ms → w=0.000004 (25:1)
//   低延迟样本权重更大，高延迟样本权重指数级衰减。
//
//   异常剔除: RTT > 2×中位数 的样本直接排除 (网络突发抖动)
//   预热排除: 前3个样本排除 (TCP连接建立、DNS缓存冷启动)
//
QStringList NtpSyncDialog::computeSuggestedAdvance() const {
    if (m_roundResults.isEmpty()) return QStringList();

    int N = m_roundResults.size();

    // ========================================================================
    // H1: 1/RTT² 逆方差加权 Offset + 异常剔除 + 预热排除
    // Zai.cpp 参考实现: 预热排除(前3样本) + 异常剔除(RTT>2×中位数) + 1/RTT²加权
    // ========================================================================

    // Step 0: 预热排除 — 去掉前3个样本 (TCP连接建立、DNS缓存冷启动)
    // Zai.cpp 参考实现: 前3样本为预热期，数据不稳定
    int warmupExclude = 3;
    QVector<const NtpRoundResult*> validSamples;
    for (int i = warmupExclude; i < N; ++i) {
        validSamples.append(&m_roundResults[i]);
    }
    // 若预热排除后无样本，回退使用全部样本
    if (validSamples.isEmpty()) {
        for (int i = 0; i < N; ++i) {
            validSamples.append(&m_roundResults[i]);
        }
    }

    if (validSamples.isEmpty()) return QStringList();

    // Step 1: 计算RTT中位数用于异常剔除
    QVector<double> rtts;
    rtts.reserve(validSamples.size());
    for (const auto* r : validSamples) {
        rtts.append(r->roundTripMs);
    }
    std::sort(rtts.begin(), rtts.end());
    // V0.0.14: H3 修正off-by-one
    // Zai.cpp 参考实现: 中位数索引 = N/2 (N为奇数时取中间, N为偶数时取上中位)
    double rttMedian = rtts[rtts.size() / 2];

    // Step 2: 异常剔除 — RTT > 2×中位数的样本排除
    // Zai.cpp 参考实现: 网络突发抖动的样本RTT异常偏高
    double rttThreshold = 2.0 * rttMedian;
    QVector<const NtpRoundResult*> filteredSamples;
    for (const auto* r : validSamples) {
        if (r->roundTripMs <= rttThreshold) {
            filteredSamples.append(r);
        }
    }
    if (filteredSamples.isEmpty()) {
        filteredSamples = validSamples;  // 回退
    }

    // Step 3: 1/RTT² 逆方差加权计算 Offset_w
    // Zai.cpp 参考实现: w_i = 1/RTT_i^2, Offset_w = Σ(offset_i × w_i) / Σ(w_i)
    double sumOffsetWeighted = 0.0;   // Σ(offset_i / RTT_i^2)
    double sumWeights = 0.0;          // Σ(1 / RTT_i^2)
    double sumRttWeighted = 0.0;      // H3: Σ(RTT_i / RTT_i^2) = Σ(1/RTT_i)
    double sumRttWeights = 0.0;       // H3: Σ(1/RTT_i^2) (复用sumWeights)

    for (const auto* r : filteredSamples) {
        double w = 1.0 / (r->roundTripMs * r->roundTripMs);  // 1/RTT²
        sumOffsetWeighted += r->offsetMs * w;
        sumWeights += w;
        // H3: RTT 加权 (1/RTT²权重 × RTT值 = 1/RTT)
        sumRttWeighted += r->roundTripMs * w;  // = 1/RTT
        sumRttWeights += w;
    }

    double offsetFinal = (sumWeights > 0.0) ? (sumOffsetWeighted / sumWeights) : 0.0;

    // ========================================================================
    // H3: 1/RTT²加权 RTT统计 (替代中位数)
    // Zai.cpp 参考实现: RTT_w = Σ(RTT_i × w_i) / Σ(w_i) = Σ(1/RTT_i) / Σ(1/RTT_i^2)
    // 修正off-by-one: 使用 1/RTT² 权重计算加权RTT, 替代简单的中位数
    // ========================================================================
    double rttFinal = (sumRttWeights > 0.0) ? (sumRttWeighted / sumRttWeights) : rttMedian;

    // ========================================================================
    // H2: Suggested advance = RTT_w/2 - Offset_w
    // Zai.cpp 参考实现: advance = RTT/2 - Offset_w (修正方向)
    // ========================================================================
    double advance = rttFinal / 2.0 - offsetFinal;

    // ========================================================================
    // H5: 方向标注
    // Zai.cpp 参考实现: server ahead / local ahead
    // ========================================================================
    QString advanceLabel = offsetFinal > 0 ? "local ahead" : (offsetFinal < 0 ? "server ahead" : "synced");

    int filteredN = filteredSamples.size();
    int totalN = N;

    // V0.0.14: 输出 H1-H5 算法结果
    QStringList lines;
    QString emaTag = m_httpEmaInitialized ? " [EMA]" : "";
    QString filterTag = (filteredN < totalN) ?
        QString(" [warmup-%1 + outlier-excluded, final=%2]").arg(warmupExclude).arg(filteredN) :
        QString(" [N=%1]").arg(filteredN, 3);

    // H1: Offset_w
    lines << QString("  Offset_w: %1ms [1/RTT^2 weighted]%2%3 [%4]")
        .arg(fmtOffset(offsetFinal))
        .arg(emaTag)
        .arg(filterTag)
        .arg(advanceLabel);

    // H3: RTT_w
    lines << QString("  RTT_w/2: %1ms [1/RTT^2 weighted]")
        .arg(rttFinal / 2.0, 7, 'f', 1);

    // H2: Suggested advance — 仅HTTP模式输出
    // V0.0.20: NTP模式下 Suggested advance 无实际意义（仅反映NTP测量延迟，
    //          不涉及向目标服务器提前提交请求），隐藏；
    //          HTTP模式下 Suggested advance 计算提前提交请求到目标服务器的提前时间，保留
    if (m_isHttpMode) {
        lines << QString("  Suggested advance: %1ms")
            .arg(fmtOffset(advance, 7, 1));
    }

    return lines;
}

void NtpSyncDialog::cleanupSync() {
    m_syncActive = false;
    if (m_plugin && m_plugin->isSyncing()) m_plugin->cancelSync();
}

void NtpSyncDialog::appendLog(const QString& text, const QString& color) {
    if (color.isEmpty()) {
        m_logArea->appendPlainText(text);
    } else {
        m_logArea->appendHtml(QString("<span style=\"color:%1;\">%2</span>")
            .arg(color).arg(text.toHtmlEscaped()));
    }
}

void NtpSyncDialog::keyPressEvent(QKeyEvent* event) {
    int key = event->key();
    if (key == Qt::Key_S && !m_syncActive && m_startBtn->isEnabled()) { onStartSync(); return; }
    if (key == Qt::Key_X && m_syncActive && m_stopBtn->isEnabled()) { onStopSync(); return; }
    if (key == Qt::Key_Q) {
        if (m_syncActive) onStopSync();
        reject(); return;
    }
    if (key == Qt::Key_Escape) {
        if (m_syncActive) onStopSync();
        reject(); return;
    }
    QDialog::keyPressEvent(event);
}

void NtpSyncDialog::closeEvent(QCloseEvent* event) {
    cleanupSync();
    event->accept();
}

void NtpSyncDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    setFocus();
}
