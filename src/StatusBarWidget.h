#ifndef STATUS_BAR_WIDGET_H
#define STATUS_BAR_WIDGET_H

#include <QWidget>
#include <QLabel>
#include <QHBoxLayout>
#include <QTimer>

class ThemeManager;
struct ThemeConfig;

class StatusBarWidget : public QWidget {
    Q_OBJECT
public:
    explicit StatusBarWidget(ThemeManager* themeMgr, QWidget *parent = nullptr);

    void setRunStatus(const QString& status, bool ok = true);

    // V0.0.5: Toast save/restore support
    QString runStatusText() const;
    bool runStatusOk() const;

    void setDailyQueue(int queued, int total);
    void setTestStats(int success, int fail, double avgErrorUs);
    void setSystemUsage(double cpuPercent, int memMB);
    void setCountdown(const QString& countdown);
    void setLogMode(int mode);
    void setHackMode(bool enabled);
    void setWindowSize(int w, int h);
    void applyTheme(const ThemeConfig& theme);
    void updateCountdownDisplay();

    // V10.2.0: Font scaling
    void setFontSize(int pointSize);

    // V10.2.1b: 显示任务执行总耗时
    void setElapsedMs(qint64 ms);

    // V9: NTP temporary status feedback
    void showNtpStatus(const QString& msg);
    void restoreCountdown();

private:
    ThemeManager* m_themeMgr;
    QHBoxLayout* m_layout;
    QLabel* m_lblHack;
    QLabel* m_lblStatus;
    QLabel* m_lblQueue;
    QLabel* m_lblTest;
    QLabel* m_lblSystem;
    QLabel* m_lblCountdown;
    QLabel* m_lblLogMode;

    bool m_hackMode = false;
    QString m_statusBarBgNormal;
    QString m_statusBarFgNormal;
    QString m_hackBg;
    QString m_hackFg;

    // 主题语义色缓存（QPalette-only，零计算）
    QString m_toastSuccessColor;
    QString m_toastErrorColor;
    QString m_countdownWarningColor;
    QString m_countdownDangerColor;
    QString m_infoColor;
    QString m_hackIndicatorColor;
    QString m_dimFg;

    // V10.2.1b: 缓存当前显示的统计数据文本
    QString m_lastTestStatsText;

    // V9: Countdown enhancement state
    QString m_savedCountdown;
    bool m_ntpStatusActive = false;
    QTimer* m_countdownBlinkTimer = nullptr;
    bool m_blinkVisible = true;

    QLabel* createSeparator();
};

#endif
