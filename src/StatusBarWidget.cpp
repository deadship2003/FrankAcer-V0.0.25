#include "StatusBarWidget.h"
#include "ThemeManager.h"
#include <QFont>
#include <QHBoxLayout>
#include <QColor>
#include <QPalette>

StatusBarWidget::StatusBarWidget(ThemeManager* themeMgr, QWidget *parent)
    : QWidget(parent), m_themeMgr(themeMgr)
{
    setObjectName("statusBarWidget");
    setFocusPolicy(Qt::NoFocus);
    setFixedHeight(20);

    m_layout = new QHBoxLayout(this);
    m_layout->setContentsMargins(6, 0, 6, 0);
    m_layout->setSpacing(3);

    QFont monoFont("");
    monoFont.setPointSize(8);
    monoFont.setStyleHint(QFont::Monospace, QFont::PreferMatch);

    // HACK mode indicator
    m_lblHack = new QLabel("");
    m_lblHack->setObjectName("hackIndicator");
    QFont hackFont("");
    hackFont.setPointSize(8);
    hackFont.setBold(true);
    hackFont.setStyleHint(QFont::Monospace, QFont::PreferMatch);
    m_lblHack->setFont(hackFont);
    m_lblHack->setVisible(false);
    m_layout->addWidget(m_lblHack);

    m_lblStatus = new QLabel("Ready");
    m_lblStatus->setFont(monoFont);
    m_layout->addWidget(m_lblStatus);

    m_layout->addWidget(createSeparator());

    m_lblQueue = new QLabel("0/0");
    m_lblQueue->setFont(monoFont);
    m_layout->addWidget(m_lblQueue);

    m_layout->addWidget(createSeparator());

    m_lblTest = new QLabel("0/0 0.0us");
    m_lblTest->setFont(monoFont);
    m_layout->addWidget(m_lblTest);

    m_layout->addWidget(createSeparator());

    m_lblSystem = new QLabel("0% 0MB");
    m_lblSystem->setFont(monoFont);
    m_layout->addWidget(m_lblSystem);

    m_layout->addWidget(createSeparator());

    m_lblCountdown = new QLabel("--:--:--");
    m_lblCountdown->setFont(monoFont);
    m_layout->addWidget(m_lblCountdown);

    m_layout->addWidget(createSeparator());

    m_lblLogMode = new QLabel("ASYNC");
    m_lblLogMode->setFont(monoFont);
    m_layout->addWidget(m_lblLogMode);

    m_layout->addStretch();
}

// ============================================================================
// 分隔符 — 使用 QPalette 设置 dimFg 颜色（Qt 哲学优雅方式）
// ============================================================================
QLabel* StatusBarWidget::createSeparator() {
    auto sep = new QLabel("|");
    QFont sepFont("");
    sepFont.setPointSize(8);
    sepFont.setStyleHint(QFont::Monospace, QFont::PreferMatch);
    sep->setFont(sepFont);
    // 使用 QPalette 而非 inline setStyleSheet
    QColor dimColor(m_dimFg.isEmpty() ? "#666666" : m_dimFg);
    QPalette pal = sep->palette();
    pal.setColor(QPalette::WindowText, dimColor);
    pal.setColor(QPalette::Text, dimColor);
    sep->setPalette(pal);
    return sep;
}

// ============================================================================
// Toast 消息 — QPalette-only，零计算
// fg 直接取自主题 successColor/errorColor，无动态修正
// ============================================================================
void StatusBarWidget::setRunStatus(const QString& status, bool ok) {
    m_lblStatus->setText(ok ? status : ("!" + status));

    // QPalette: 直接使用主题语义色，零计算
    QColor color(ok ? QColor(m_toastSuccessColor) : QColor(m_toastErrorColor));
    QPalette pal = m_lblStatus->palette();
    pal.setColor(QPalette::WindowText, color);
    pal.setColor(QPalette::Text, color);
    m_lblStatus->setPalette(pal);

    QFont boldFont = m_lblStatus->font();
    boldFont.setBold(true);
    m_lblStatus->setFont(boldFont);
}

// ============================================================================
// V0.0.5: Toast save/restore getters
// ============================================================================
QString StatusBarWidget::runStatusText() const {
    QString text = m_lblStatus->text();
    return text.startsWith("!") ? text.mid(1) : text;
}

bool StatusBarWidget::runStatusOk() const {
    return !m_lblStatus->text().startsWith("!");
}

void StatusBarWidget::setDailyQueue(int queued, int total) {
    m_lblQueue->setText(QString("%1/%2").arg(queued).arg(total));
}

void StatusBarWidget::setTestStats(int success, int fail, double avgErrorUs) {
    m_lastTestStatsText = QString("%1/%2 %3us")
        .arg(success).arg(fail).arg(avgErrorUs, 0, 'f', 1);
    m_lblTest->setText(m_lastTestStatsText);
}

void StatusBarWidget::setElapsedMs(qint64 ms) {
    if (ms > 0 && !m_lastTestStatsText.isEmpty()) {
        m_lblTest->setText(m_lastTestStatsText + QString(" %1ms").arg(ms));
    }
}

// V0.0.3B: %% 格式化
void StatusBarWidget::setSystemUsage(double cpuPercent, int memMB) {
    m_lblSystem->setText(QString("%1% %2MB")
        .arg(cpuPercent, 0, 'f', 1).arg(memMB));
}

void StatusBarWidget::setCountdown(const QString& countdown) {
    m_lblCountdown->setText(countdown);
}

void StatusBarWidget::setLogMode(int mode) {
    Q_UNUSED(mode);
    m_lblLogMode->setText(QStringLiteral("ASYNC"));
}

void StatusBarWidget::setWindowSize(int w, int h) {
    Q_UNUSED(w); Q_UNUSED(h);
}

// ============================================================================
// Hack 模式 — QPalette 控制颜色
// CSS 仅设置容器背景，不设 QLabel color
// ============================================================================
void StatusBarWidget::setHackMode(bool enabled) {
    m_hackMode = enabled;
    if (enabled) {
        m_lblHack->setText("[H]");
        m_lblHack->setVisible(true);

        // Hack indicator 颜色 — QPalette
        QColor hackFg(m_hackIndicatorColor);
        QPalette hackPal = m_lblHack->palette();
        hackPal.setColor(QPalette::WindowText, hackFg);
        hackPal.setColor(QPalette::Text, hackFg);
        m_lblHack->setPalette(hackPal);

        // 容器 CSS: 只设背景，不设 QLabel color（由 QPalette 继承）
        setStyleSheet(QString(
            "#statusBarWidget { background-color: %1; }"
            "#statusBarWidget QLabel { background: transparent; }"
        ).arg(m_hackBg));

        // Hack 模式下所有 QLabel 用 hack 前景色
        QColor fgColor(m_hackFg);
        for (auto* child : findChildren<QLabel*>()) {
            if (child == m_lblHack) continue;  // 已单独设置
            QPalette pal = child->palette();
            pal.setColor(QPalette::WindowText, fgColor);
            pal.setColor(QPalette::Text, fgColor);
            child->setPalette(pal);
        }
    } else {
        m_lblHack->setText("");
        m_lblHack->setVisible(false);

        // 容器 CSS: 只设背景
        setStyleSheet(QString(
            "#statusBarWidget { background-color: %1; }"
            "#statusBarWidget QLabel { background: transparent; }"
        ).arg(m_statusBarBgNormal));

        // 恢复所有 QLabel 为正常前景色
        QColor fgColor(m_statusBarFgNormal);
        for (auto* child : findChildren<QLabel*>()) {
            QPalette pal = child->palette();
            pal.setColor(QPalette::WindowText, fgColor);
            pal.setColor(QPalette::Text, fgColor);
            child->setPalette(pal);
        }

        // 恢复分隔符 dim 色
        QColor dimColor(m_dimFg);
        for (auto* child : findChildren<QLabel*>()) {
            if (child->text() == "|") {
                QPalette pal = child->palette();
                pal.setColor(QPalette::WindowText, dimColor);
                pal.setColor(QPalette::Text, dimColor);
                child->setPalette(pal);
            }
        }
    }
}

// ============================================================================
// 主题应用 — 缓存语义色
// ============================================================================
void StatusBarWidget::applyTheme(const ThemeConfig& theme) {
    m_statusBarBgNormal = theme.statusBarBg;
    m_statusBarFgNormal = theme.statusBarFg;
    m_hackBg = theme.hackStatusBarBg;
    m_hackFg = theme.hackStatusBarFg;

    // 缓存语义色
    m_toastSuccessColor     = theme.successColor;
    m_toastErrorColor       = theme.errorColor;
    m_countdownWarningColor = theme.warningColor;
    m_countdownDangerColor  = theme.errorColor;
    m_infoColor             = theme.infoColor;
    m_hackIndicatorColor    = theme.hackIndicatorFg;
    m_dimFg                 = theme.dimFg;

    if (!m_hackMode) {
        // 容器 CSS: 只设背景
        setStyleSheet(QString(
            "#statusBarWidget { background-color: %1; }"
            "#statusBarWidget QLabel { background: transparent; }"
        ).arg(theme.statusBarBg));

        // 所有 QLabel 用正常前景色
        QColor fgColor(m_statusBarFgNormal);
        for (auto* child : findChildren<QLabel*>()) {
            QPalette pal = child->palette();
            pal.setColor(QPalette::WindowText, fgColor);
            pal.setColor(QPalette::Text, fgColor);
            child->setPalette(pal);
        }

        // 分隔符用 dim 色
        QColor dimColor(m_dimFg);
        for (auto* child : findChildren<QLabel*>()) {
            if (child->text() == "|") {
                QPalette pal = child->palette();
                pal.setColor(QPalette::WindowText, dimColor);
                pal.setColor(QPalette::Text, dimColor);
                child->setPalette(pal);
            }
        }
    } else {
        // Re-apply hack mode
        setHackMode(true);
    }
}

// ============================================================================
// V10.2.0: Font scaling
// ============================================================================
void StatusBarWidget::setFontSize(int pointSize) {
    QFont monoFont("");
    monoFont.setPointSize(pointSize);
    monoFont.setStyleHint(QFont::Monospace, QFont::PreferMatch);

    for (auto* child : findChildren<QLabel*>()) {
        if (child == m_lblHack) {
            QFont hackFont = monoFont;
            hackFont.setBold(true);
            child->setFont(hackFont);
        } else {
            child->setFont(monoFont);
        }
    }
}

// ============================================================================
// 倒计时显示 — QPalette-only，零计算
// ============================================================================
void StatusBarWidget::updateCountdownDisplay() {
    QString text = m_lblCountdown->text();
    if (text == "--:--:--" || m_ntpStatusActive) return;

    QStringList parts = text.split(':');
    if (parts.size() != 3) return;

    int totalSeconds = parts[0].toInt() * 3600 + parts[1].toInt() * 60 + parts[2].toInt();

    QPalette pal = m_lblCountdown->palette();

    if (totalSeconds > 300) {
        // > 5 min: 正常色
        QFont normalFont("");
        normalFont.setPointSize(8);
        normalFont.setStyleHint(QFont::Monospace, QFont::PreferMatch);
        m_lblCountdown->setFont(normalFont);
        QColor normalFg(m_hackMode ? m_hackFg : m_statusBarFgNormal);
        pal.setColor(QPalette::WindowText, normalFg);
        pal.setColor(QPalette::Text, normalFg);
    } else if (totalSeconds > 60) {
        // 1-5 min: 警告色
        QFont boldFont("");
        boldFont.setPointSize(9);
        boldFont.setBold(true);
        boldFont.setStyleHint(QFont::Monospace, QFont::PreferMatch);
        m_lblCountdown->setFont(boldFont);
        QColor warnColor(m_countdownWarningColor);
        pal.setColor(QPalette::WindowText, warnColor);
        pal.setColor(QPalette::Text, warnColor);
    } else {
        // < 1 min: 危险色 + 闪烁
        QFont boldFont("");
        boldFont.setPointSize(9);
        boldFont.setBold(true);
        boldFont.setStyleHint(QFont::Monospace, QFont::PreferMatch);
        m_lblCountdown->setFont(boldFont);
        QColor errColor(m_countdownDangerColor);
        pal.setColor(QPalette::WindowText, errColor);
        pal.setColor(QPalette::Text, errColor);
        m_lblCountdown->setPalette(pal);

        // 启动闪烁定时器
        if (!m_countdownBlinkTimer) {
            m_countdownBlinkTimer = new QTimer(this);
            m_countdownBlinkTimer->setInterval(500);
            connect(m_countdownBlinkTimer, &QTimer::timeout, this, [this]() {
                m_blinkVisible = !m_blinkVisible;
                m_lblCountdown->setVisible(m_blinkVisible);
            });
        }
        if (!m_countdownBlinkTimer->isActive()) {
            m_countdownBlinkTimer->start();
        }
        return;
    }

    m_lblCountdown->setPalette(pal);

    // 停止闪烁
    if (m_countdownBlinkTimer && m_countdownBlinkTimer->isActive()) {
        m_countdownBlinkTimer->stop();
        m_blinkVisible = true;
        m_lblCountdown->setVisible(true);
    }
}

// ============================================================================
// NTP 状态 — QPalette-only
// ============================================================================
void StatusBarWidget::showNtpStatus(const QString& msg) {
    m_savedCountdown = m_lblCountdown->text();

    if (m_countdownBlinkTimer && m_countdownBlinkTimer->isActive()) {
        m_countdownBlinkTimer->stop();
        m_lblCountdown->setVisible(true);
    }

    m_ntpStatusActive = true;

    QFont ntpFont("");
    ntpFont.setPointSize(8);
    ntpFont.setBold(true);
    ntpFont.setStyleHint(QFont::Monospace, QFont::PreferMatch);
    m_lblCountdown->setFont(ntpFont);

    // QPalette: 使用 infoColor
    QColor infoColor(m_infoColor);
    QPalette pal = m_lblCountdown->palette();
    pal.setColor(QPalette::WindowText, infoColor);
    pal.setColor(QPalette::Text, infoColor);
    m_lblCountdown->setPalette(pal);
    m_lblCountdown->setText(msg);
}

void StatusBarWidget::restoreCountdown() {
    m_ntpStatusActive = false;
    m_lblCountdown->setText(m_savedCountdown);

    // QPalette: 恢复正常色
    QColor normalFg(m_hackMode ? m_hackFg : m_statusBarFgNormal);
    QPalette pal = m_lblCountdown->palette();
    pal.setColor(QPalette::WindowText, normalFg);
    pal.setColor(QPalette::Text, normalFg);
    m_lblCountdown->setPalette(pal);

    QFont normalFont("");
    normalFont.setPointSize(8);
    normalFont.setStyleHint(QFont::Monospace, QFont::PreferMatch);
    m_lblCountdown->setFont(normalFont);

    updateCountdownDisplay();
}
