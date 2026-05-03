#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QWidget>
#include <QLabel>
#include <QFrame>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTimer>
#include <QCloseEvent>
#include <QShowEvent>
#include <QString>

#include "CoreEngine.h"

class ThemeManager;
class ParamArea;
class DisplayArea;
class StatusBarWidget;
class HotkeyManager;
class EnhancedLogger;
class PluginManager;

#include "NtpPluginInterface.h"

struct ThemeConfig;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void moveEvent(QMoveEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

    // V10.2.0: 鼠标滚轮事件转发到当前视图
    void wheelEvent(QWheelEvent* event) override;

private slots:
    void onThemeChanged(const ThemeConfig& theme);
    void onParamsChanged();
    void onTaskTableUpdated(const QStringList& lines);
    void onDailyTaskTableUpdated(const QStringList& lines);
    // V10.2.1: Worker线程预格式化显示行的直接接收槽（防假死核心）
    void onTestDisplayReady(const QStringList& lines);
    void onDailyDisplayReady(const QStringList& lines);
    // V0.0.6: 增量刷新槽 — 接收轻量行数据，直接修改已有单元格
    void onTestActualDataReady(const QVector<CoreEngine::TaskActualRow>& rows, bool isManualTrigger);
    void onDailyActualDataReady(const QVector<CoreEngine::TaskActualRow>& rows);
    // V0.0.22 Fix A: 执行后摘要更新槽 — 仅修改底部汇总行，零卡顿
    void onTaskTableSummaryUpdated(const QString& summaryQueue, const QString& summarySpan);
    void onDailyTableSummaryUpdated(const QString& summaryQueue, const QString& summarySpan);
    void onTestComplete(const TaskStats& stats);
    void onStatusMessage(const QString& msg);
    void onCountdownUpdated(const QString& countdown);
    void onConfigSaved();
    void onReloaded();
    void onDailyCompleted(const TaskStats& stats);
    // V0.0.7.17: DAILY 触发时最小化窗口
    void onDailyTriggered(const QString& msg);
    void onExecutionProgress(int executed, int total, double lastErrorUs);
    void updateCountdownTimer();
    void updateSystemUsage();

    // V10: Competition lock feedback
    void onTestRejectedByDailyConflict(qint64 durationMs);

    // Main hotkey slots
    void slotTestExecute();
    void slotReload();
    void slotSaveConfig();
    void slotShowPlanTable();
    void slotShowProgramInfo();
    void slotExitApp();

    // V10.2.0: L键显示日志
    void slotShowLog();

private:
    void setupUI();
    void setWarmupToWindowCenter();
    void updateParamDisplay();
    void setupConnections();
    void bindHotkeys();
    void applyFullTheme(const ThemeConfig& theme);
    void updateWindowTitle();
    void updateParams(const QStringList& lines);
    QString buildProgramInfo() const;

    // Hack mode
    void enterHackMode();
    void exitHackMode();

    // V10: NTP sync dialog
    void openNtpSyncDialog();

    // V10: Hack manual page
    void showHackManual();

    // Show status toast in status bar
    void showStatusToast(const QString& msg);

    // V0.0.5: VIM-style J/K scrolling
    void slotScrollDown();
    void slotScrollUp();

    // V0.0.5: 全部任务完成后鼠标回归标题栏中心点击
    void returnMouseToTitleBar();

    // UI Components
    QWidget* m_centralWidget;
    ParamArea* m_paramArea;
    DisplayArea* m_displayArea;
    StatusBarWidget* m_statusBar;

    // Managers
    ThemeManager* m_themeManager;
    HotkeyManager* m_hotkeyManager;
    CoreEngine* m_engine;
    EnhancedLogger* m_logger;

    // V10: Plugin system
    PluginManager* m_pluginManager;
    NtpPluginInterface* m_ntpPlugin = nullptr;

    // Timers
    QTimer* m_countdownTimer;
    QTimer* m_systemTimer;
    QTimer* m_statusToastTimer;

    // Hack mode state
    bool m_hackMode = false;
    bool m_logDisplayEnabled = false;
    QString m_lastStatusToast;

    // V0.0.5: Toast save/restore (方案B: Toast不破坏原有状态监控)
    QString m_preToastStatusText;
    bool m_preToastStatusOk = true;

    // V10.2.0: Font scaling via Ctrl+Wheel
    int m_fontSize = 10;       // DisplayArea base font size (Consolas)
    int m_paramFontSize = 9;  // ParamArea base font size
    int m_statusFontSize = 8; // StatusBar base font size
};

#endif
