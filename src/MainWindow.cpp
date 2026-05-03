#include "MainWindow.h"
#include "HackDialog.h"
#include "ThemeManager.h"
#include "ParamArea.h"
#include "DisplayArea.h"
#include "StatusBarWidget.h"
#include "HotkeyManager.h"
#include "CoreEngine.h"
#include "ConfigManager.h"
#include "EnhancedLogger.h"
#include "CoordinatePicker.h"
#include "NtpPluginInterface.h"
#include "PluginManager.h"
#include "NtpSyncDialog.h"
#include "VersionInfo.h"
#include "AppDefs.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QWheelEvent>
#include <QApplication>
#include <QDateTime>
#include <QThread>
#include <QEventLoop>

#include <QScreen>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QMoveEvent>
#include <QFontMetrics>
#include <QFile>
#include <QTextStream>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <algorithm>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX  // V0.0.16-fix: 防止Windows.h定义min/max宏污染std::min/std::max
#endif
#include <windows.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#endif

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    m_themeManager = new ThemeManager(this);
    m_hotkeyManager = new HotkeyManager(this);
    m_engine = new CoreEngine(this);
    m_logger = new EnhancedLogger(this);

    // Inject logger into engine for detailed event logging
    m_engine->setLogger(m_logger);

    ConfigManager::instance().load();
    int savedTheme = ConfigManager::instance().get("theme", 1).toInt();
    m_themeManager->setTheme(savedTheme);

    m_engine->reload();

    setupUI();
    setupConnections();
    bindHotkeys();
    applyFullTheme(m_themeManager->currentTheme());
    updateWindowTitle();
    updateParamDisplay();

    setWarmupToWindowCenter();

    // Countdown timer (50ms)
    m_countdownTimer = new QTimer(this);
    connect(m_countdownTimer, &QTimer::timeout, this, &MainWindow::updateCountdownTimer);
    m_countdownTimer->start(50);

    // System usage timer (2s)
    m_systemTimer = new QTimer(this);
    connect(m_systemTimer, &QTimer::timeout, this, &MainWindow::updateSystemUsage);
    m_systemTimer->start(2000);

    // Status toast clear timer
    m_statusToastTimer = new QTimer(this);
    m_statusToastTimer->setSingleShot(true);
    // V0.0.5: Toast到期后恢复到Toast前的状态（方案B：不破坏原有状态监控）
    connect(m_statusToastTimer, &QTimer::timeout, this, [this]() {
        // 仅当状态栏仍显示Toast消息时才恢复（若已被其他代码覆盖则不恢复）
        if (m_statusBar->runStatusText() == m_lastStatusToast) {
            m_statusBar->setRunStatus(m_preToastStatusText, m_preToastStatusOk);
        }
    });

    // V10: Plugin system
    m_pluginManager = new PluginManager(this);
    m_pluginManager->loadAllPlugins();
    m_ntpPlugin = m_pluginManager->ntpPlugin();

    m_statusBar->setRunStatus("Ready", true);

    // Start daily monitor
    m_engine->startDailyMonitor();

    // V9: Clock adjustment detection
    connect(m_engine, &CoreEngine::clockAdjustmentDetected, this, [this]() {
        m_statusBar->showNtpStatus("Clock jump detected - schedules regenerated");
        if (m_logger) {
            m_logger->info(QStringLiteral("[V10] Clock adjustment detected, task schedules regenerated"));
        }
    });

    // V10: Competition lock
    connect(m_engine, &CoreEngine::testRejectedByDailyConflict,
            this, &MainWindow::onTestRejectedByDailyConflict);

    m_displayArea->setTaskTable({
        "Ready",
        QString("Keys: G:SCHED. T:Test H:Hack R:Reload N:Info S:Save L:Log U:Theme E:Exit"),
        QString("Press G for task schedule | T for test | H->N: NTP Measure | H->M: Manual"),
        m_pluginManager->hasNtpPlugin()
            ? "NTP Plugin: LOADED (measurement-only mode)"
            : "NTP Plugin: NOT FOUND (H->N unavailable)"
    });

    setFocusPolicy(Qt::StrongFocus);
    setFocus();

    m_logger->info(QString("FrankACER %1 started, daily monitor active | %2")
        .arg(FRANKACER_VERSION).arg(versionBuildInfo()));
}

MainWindow::~MainWindow() {
}

void MainWindow::setupUI() {
    m_centralWidget = new QWidget(this);
    m_centralWidget->setFocusPolicy(Qt::NoFocus);
    setCentralWidget(m_centralWidget);

    auto* mainLayout = new QVBoxLayout(m_centralWidget);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    m_paramArea = new ParamArea(this);
    m_paramArea->setMinimumHeight(84);
    mainLayout->addWidget(m_paramArea);

    auto* paramSep = new QFrame(this);
    paramSep->setObjectName("paramSeparator");
    paramSep->setFixedHeight(1);
    paramSep->setFrameShape(QFrame::Shape::HLine);
    paramSep->setFrameShadow(QFrame::Shadow::Plain);
    mainLayout->addWidget(paramSep);

    m_displayArea = new DisplayArea(this);
    m_displayArea->setMinimumHeight(120);
    mainLayout->addWidget(m_displayArea, 1);

    auto* bottomSep = new QFrame(this);
    bottomSep->setObjectName("bottomSeparator");
    bottomSep->setFixedHeight(1);
    bottomSep->setFrameShape(QFrame::Shape::HLine);
    bottomSep->setFrameShadow(QFrame::Shadow::Plain);
    mainLayout->addWidget(bottomSep);

    m_statusBar = new StatusBarWidget(m_themeManager, this);
    mainLayout->addWidget(m_statusBar);

    resize(800, 500);
    setMinimumSize(640, 400);
}

void MainWindow::setupConnections() {
    connect(m_themeManager, &ThemeManager::themeChanged, this, &MainWindow::onThemeChanged);
    connect(m_engine, &CoreEngine::paramsChanged, this, &MainWindow::onParamsChanged);
    // V10.2.0: taskTableUpdated 保留用于非执行路径的表格更新
    connect(m_engine, &CoreEngine::taskTableUpdated, this, &MainWindow::onTaskTableUpdated);
    connect(m_engine, &CoreEngine::dailyTaskTableUpdated, this, &MainWindow::onDailyTaskTableUpdated);
    // V10.2.1 防假死: Worker线程预格式化显示行 — 主线程零格式化开销
    connect(m_engine, &CoreEngine::testDisplayReady, this, &MainWindow::onTestDisplayReady);
    connect(m_engine, &CoreEngine::dailyDisplayReady, this, &MainWindow::onDailyDisplayReady);
    // V0.0.6: 增量刷新信号 — 轻量行数据，零全量重建
    connect(m_engine, &CoreEngine::testActualDataReady, this, &MainWindow::onTestActualDataReady);
    connect(m_engine, &CoreEngine::dailyActualDataReady, this, &MainWindow::onDailyActualDataReady);
    // V0.0.22 Fix A: 执行后摘要更新 — 仅修改底部汇总行，替代全量重建
    connect(m_engine, &CoreEngine::taskTableSummaryUpdated, this, &MainWindow::onTaskTableSummaryUpdated);
    connect(m_engine, &CoreEngine::dailyTableSummaryUpdated, this, &MainWindow::onDailyTableSummaryUpdated);
    connect(m_engine, &CoreEngine::testExecutionComplete, this, &MainWindow::onTestComplete);
    connect(m_engine, &CoreEngine::statusMessage, this, &MainWindow::onStatusMessage);
    connect(m_engine, &CoreEngine::countdownUpdated, this, &MainWindow::onCountdownUpdated);
    connect(m_engine, &CoreEngine::configSaved, this, &MainWindow::onConfigSaved);
    connect(m_engine, &CoreEngine::reloaded, this, &MainWindow::onReloaded);
    connect(m_engine, &CoreEngine::dailyTriggered, this, &MainWindow::onDailyTriggered);
    connect(m_engine, &CoreEngine::dailyCompleted, this, &MainWindow::onDailyCompleted);
    connect(m_engine, &CoreEngine::executionProgress, this, &MainWindow::onExecutionProgress);
}

void MainWindow::bindHotkeys() {
    m_hotkeyManager->bindMainKey(Hotkeys::TEST_EXECUTE, [this]() { slotTestExecute(); });
    m_hotkeyManager->bindMainKey(Hotkeys::HACK_MODE, [this]() { enterHackMode(); });
    m_hotkeyManager->bindMainKey(Hotkeys::RELOAD, [this]() { slotReload(); });
    m_hotkeyManager->bindMainKey(Hotkeys::SHOW_PLAN_TABLE, [this]() { slotShowPlanTable(); });
    // ====================================================================
    // V0.0.3: F键已取消（原LOG_FLUSH），日志已改为异步自动写入
    // ====================================================================

    // ====================================================================
    // V0.0.3: L键直接显示日志（支持滚动 Page Up/Down, 上下箭头）
    // ====================================================================
    m_hotkeyManager->bindMainKey(Hotkeys::LOG_MODE, [this]() { slotShowLog(); });

    m_hotkeyManager->bindMainKey(Hotkeys::THEME_CYCLE, [this]() {
        m_themeManager->cycleTheme();
        ConfigManager::instance().set("theme", m_themeManager->currentIndex());
        showStatusToast(QStringLiteral("主题: ") + m_themeManager->currentThemeName());
        if (m_logger) m_logger->info(QStringLiteral("Theme changed: %1").arg(m_themeManager->currentThemeName()));
    });
    m_hotkeyManager->bindMainKey(Hotkeys::PROGRAM_INFO, [this]() { slotShowProgramInfo(); });
    m_hotkeyManager->bindMainKey(Hotkeys::SAVE_CONFIG, [this]() { slotSaveConfig(); });
    m_hotkeyManager->bindMainKey(Hotkeys::EXIT_APP, [this]() { slotExitApp(); });

    // V0.0.5: J/K VIM-style scrolling
    m_hotkeyManager->bindMainKey(Qt::Key_J, [this]() { slotScrollDown(); });
    m_hotkeyManager->bindMainKey(Qt::Key_K, [this]() { slotScrollUp(); });

    // ====================================================================
    // Hack mode commands
    // ====================================================================
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_B, [this]() { exitHackMode(); });

    // H->L: 在Hack模式中也直接显示日志（与主模式一致）
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_L, [this]() { slotShowLog(); });

    // V0.0.5: J/K VIM-style scrolling (Hack mode)
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_J, [this]() { slotScrollDown(); });
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_K, [this]() { slotScrollUp(); });

    // V10.3: H->V 已取消（用不到，DAILY任务表通过 A 键查看）
    // 原 H->V 功能绑定已移除，V 键现为一键热键（显示TEST任务表）

    // H->H: View compensation/timing history
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_H, [this]() {
        m_displayArea->setHistoricalData(m_engine->getCompensationHistory());
        m_displayArea->showView(DisplayArea::HistoricalDataView);
        showStatusToast(QStringLiteral("补偿历史"));
        if (m_logger) m_logger->info(QStringLiteral("[HACK] Compensation history shown (H)"));
    });

    // H->X: Export compensation history to CSV
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_X, [this]() {
        QString filePath = EnhancedLogger::logDirectory() + "/" +
            QStringLiteral("FrankACER_history_") +
            QDate::currentDate().toString("yyyyMMdd") + ".csv";
        if (m_engine->exportCompensationHistory(filePath)) {
            showStatusToast(QStringLiteral("导出: ") + filePath);
            if (m_logger) m_logger->info(filePath);
        } else {
            showStatusToast(QStringLiteral("导出失败 (无数据)"));
        }
        m_displayArea->showView(DisplayArea::HackMenuView);
        setFocus();
    });

    // H->T: Set trigger time
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_T, [this]() {
        QString input = HackDialog::getInput(
            "Hack->Time",
            {
                QStringLiteral("当前: ") + m_engine->triggerTime(),
                QStringLiteral("格式: HH:MM:SS")
            },
            &m_themeManager->currentTheme(),
            this);
        if (input.isEmpty()) return;
        QTime time = QTime::fromString(input, "HH:mm:ss");
        if (time.isValid()) {
            m_engine->hackSetTime(input);
            showStatusToast(QStringLiteral("触发时间: ") + input);
            if (m_logger) m_logger->info(QStringLiteral("[HACK] Trigger time set: %1").arg(input));
        } else {
            showStatusToast(QStringLiteral("错误: 无效时间 (HH:MM:SS)"));
        }
        m_displayArea->showView(DisplayArea::HackMenuView);
        setFocus();
    });

    // H->D: Set delays (auto-sync with coordinate count)
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_D, [this]() {
        QStringList delays;
        for (int d : m_engine->delays()) delays << QString::number(d);
        QString input = HackDialog::getInput(
            "Hack->Delay (D-table)",
            {
                QStringLiteral("当前: ") + (delays.isEmpty() ? "(empty)" : delays.join(QStringLiteral("→"))),
                QStringLiteral("坐标: ") + QString::number(m_engine->coordinates().size()) + QStringLiteral(" 个"),
                QStringLiteral("格式: 20  |  20,30,20  (自动同步坐标数)")
            },
            &m_themeManager->currentTheme(),
            this);
        if (!input.isEmpty()) {
            m_engine->hackSetDelays(input);
            showStatusToast(QStringLiteral("延迟已设置: ") + input);
            if (m_logger) m_logger->info(QStringLiteral("[HACK] Delays updated (D)"));
        }
        m_displayArea->showView(DisplayArea::HackMenuView);
        setFocus();
    });

    // H->O: Set offset
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_O, [this]() {
        QString input = HackDialog::getInput(
            "Hack->Offset(ms)",
            {
                QStringLiteral("当前: %1ms").arg(m_engine->offset()),
                QStringLiteral("范围: %1 ~ +%2").arg(FRANKACER_OFFSET_MIN).arg(FRANKACER_OFFSET_MAX)
            },
            &m_themeManager->currentTheme(),
            this);
        if (input.isEmpty()) return;
        bool ok = false;
        int val = input.toInt(&ok);
        if (ok && val >= FRANKACER_OFFSET_MIN && val <= FRANKACER_OFFSET_MAX) {
            m_engine->hackSetOffset(val);
            showStatusToast(QStringLiteral("偏移: %1ms").arg(val));
            if (m_logger) m_logger->info(QStringLiteral("[HACK] Offset set: %1ms").arg(val));
        } else {
            showStatusToast(QStringLiteral("错误: 偏移范围 %1~+%2").arg(FRANKACER_OFFSET_MIN).arg(FRANKACER_OFFSET_MAX));
        }
        m_displayArea->showView(DisplayArea::HackMenuView);
        setFocus();
    });

    // H->R: Set repeat count & cycle interval, generate task plan
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_R, [this]() {
        QString input = HackDialog::getInput(
            "Hack->Repeat(N@D)",
            {
                QStringLiteral("当前: R=%1 @%2ms Pts=%3")
                    .arg(m_engine->repeatCount())
                    .arg(m_engine->repeatInterval())
                    .arg(m_engine->coordinates().size()),
                QStringLiteral("格式: N@D  (N=重复次数, D=循环间隔ms)"),
                QStringLiteral("支持: 500@15 | 500@ | 500 (默认D=0)")
            },
            &m_themeManager->currentTheme(),
            this);
        if (input.isEmpty()) { m_displayArea->showView(DisplayArea::HackMenuView); setFocus(); return; }

        // Parse input: support N@D, N@, and pure N formats
        input = input.trimmed();
        QStringList parts = input.split('@');
        bool ok1 = false, ok2 = false;
        int count = 0;
        int intervalMs = 0;

        if (parts.size() == 1) {
            // Pure N mode: "500" → N=500, D=0
            count = parts[0].trimmed().toInt(&ok1);
            intervalMs = 0;
            ok2 = true;
        } else if (parts.size() == 2) {
            count = parts[0].trimmed().toInt(&ok1);
            QString intervalStr = parts[1].trimmed();
            if (intervalStr.isEmpty()) {
                // N@ mode: "500@" → N=500, D=0
                intervalMs = 0;
                ok2 = true;
            } else {
                intervalMs = intervalStr.toInt(&ok2);
            }
        }

        if (ok1 && ok2 && count > 0 && intervalMs >= 0) {
            int coordCount = m_engine->coordinates().size();
            m_engine->hackSetRepeat(count, intervalMs);
            m_engine->generateAllTasks();
            int totalEvents = count * coordCount;
            showStatusToast(QString("Plan: R=%1 @%2ms Pts=%3 Total=%4")
                .arg(count).arg(intervalMs).arg(coordCount).arg(totalEvents));
            if (m_logger) m_logger->info(QStringLiteral("[HACK] Repeat set: R=%1 @%2ms Total=%3")
                .arg(count).arg(intervalMs).arg(totalEvents));
        } else {
            showStatusToast(QStringLiteral("错误: N@D (N>0, D>=0, D可省略默认0)"));
        }
        m_displayArea->showView(DisplayArea::HackMenuView);
        setFocus();
    });

    // H->P: Set compensation (legacy, CLC auto mode is recommended)
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_P, [this]() {
        QString input = HackDialog::getInput(
            "Hack->Compensation(ns)",
            {
                QStringLiteral("当前: %1ns (0=CLC Auto)").arg(m_engine->firstPointCompensation()),
                QStringLiteral("CLC基线: %1").arg(m_engine->clcBaselineUs() > 0
                    ? QString("%1µs (已测量)").arg(m_engine->clcBaselineUs(), 0, 'f', 1)
                    : "Auto (未测量)"),
                QStringLiteral("范围: 0~%1 (0=CLC自动模式)").arg(FRANKACER_COMP_INPUT_MAX)
            },
            &m_themeManager->currentTheme(),
            this);
        if (input.isEmpty()) return;
        bool ok = false;
        int val = input.toInt(&ok);
        if (ok && val >= 0 && val <= FRANKACER_COMP_INPUT_MAX) {
            m_engine->hackSetFirstPointCompensation(val);
            showStatusToast(QStringLiteral("补偿: %1ns").arg(val));
            if (m_logger) m_logger->info(QStringLiteral("[HACK] Compensation set: %1ns").arg(val));
        } else {
            showStatusToast(QStringLiteral("错误: 范围 0~%1").arg(FRANKACER_COMP_INPUT_MAX));
        }
        m_displayArea->showView(DisplayArea::HackMenuView);
        setFocus();
    });

    // ====================================================================
    // H->C: Pick coordinates
    // V10.2.0: 拾取完成后一次性写入坐标+延迟到配置文件
    // ====================================================================
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_C, [this]() {
        auto* picker = new CoordinatePicker(this);
        picker->setAttribute(Qt::WA_DeleteOnClose);

        connect(picker, &CoordinatePicker::pickingStarted, this, [this]() {
            showMinimized();
        });

        connect(picker, &CoordinatePicker::pickingFinished, this, [this](const QVector<QPointF>& coords) {
            showNormal();
            activateWindow();
            raise();
            setFocus();

            if (coords.isEmpty()) {
                m_engine->hackSetCoordinates({});
                showStatusToast(QStringLiteral("坐标拾取已取消"));
            } else {
                // V10.2.0: 拾取返回后一次性写入坐标+延迟到配置文件
                // beginBatch → 设置坐标 → 同步延迟 → endBatch（一次性保存）
                ConfigManager::instance().beginBatch();
                m_engine->hackSetCoordinatesBatch(coords);
                ConfigManager::instance().endBatch();
                updateParamDisplay();

                showStatusToast(QString::fromUtf8("已拾取 %1 个坐标点 (延迟已同步，配置已保存)")
                    .arg(coords.size()));
                if (m_logger) m_logger->info(QStringLiteral("[HACK] %1 coordinates picked").arg(coords.size()));
            }
            m_displayArea->showView(DisplayArea::HackMenuView);
            setFocus();
        });
        picker->startPicking(m_engine->coordinates());
    });

    // H->N: V0.0.3 NTP/HTTP time offset measurement (dialog, measurement-only)
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_N, [this]() {
        showStatusToast(QStringLiteral("NTP 测量"));
        if (m_logger) m_logger->info(QStringLiteral("[HACK] NTP measurement started (N)"));
        openNtpSyncDialog();
    });

    // H->M: V10 Show hack manual page
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_M, [this]() {
        showHackManual();
        if (m_logger) m_logger->info(QStringLiteral("[HACK] Manual shown (M)"));
    });

    // ====================================================================
    // H->I: Input coordinates
    // V10.2.0: 也使用批量保存模式
    // ====================================================================
    m_hotkeyManager->bindHackKey(Hotkeys::HACK_I, [this]() {
        QStringList coordStrs;
        for (const auto& p : m_engine->coordinates()) {
            coordStrs << QString("[%1,%2]").arg(static_cast<int>(p.x())).arg(static_cast<int>(p.y()));
        }
        QString input = HackDialog::getInput(
            "Hack->Coords(x,y)",
            {
                QStringLiteral("当前 (%1): %2")
                    .arg(m_engine->coordinates().size())
                    .arg(coordStrs.isEmpty() ? "(empty)" : coordStrs.join(QStringLiteral("→"))),
                QStringLiteral("格式: x1,y1 x2,y2 x3,y3")
            },
            &m_themeManager->currentTheme(),
            this);
        if (input.isEmpty()) { m_displayArea->showView(DisplayArea::HackMenuView); setFocus(); return; }

        QVector<QPointF> coords;
        QStringList pairs = input.trimmed().split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        for (const auto& pair : pairs) {
            QString clean = pair;
            clean.remove('(').remove(')');
            QStringList xy = clean.split(',');
            if (xy.size() == 2) {
                bool ok1 = false, ok2 = false;
                double x = xy[0].trimmed().toDouble(&ok1);
                double y = xy[1].trimmed().toDouble(&ok2);
                if (ok1 && ok2) coords.append(QPointF(x, y));
            }
        }
        if (!coords.isEmpty()) {
            ConfigManager::instance().beginBatch();
            m_engine->hackSetCoordinatesBatch(coords);
            ConfigManager::instance().endBatch();
            updateParamDisplay();
            showStatusToast(QString::fromUtf8("已设置 %1 个坐标 (延迟已同步，配置已保存)").arg(coords.size()));
            if (m_logger) m_logger->info(QStringLiteral("[HACK] %1 coordinates set").arg(coords.size()));
        } else {
            showStatusToast(QStringLiteral("错误: x1,y1 x2,y2 格式"));
        }
        m_displayArea->showView(DisplayArea::HackMenuView);
        setFocus();
    });
}

// ============================================================================
// V10.2.0: 键盘事件处理 — 日志视图支持 Page Up/Down, 上下箭头
// ============================================================================
void MainWindow::keyPressEvent(QKeyEvent* event) {
    int key = event->key();

    // V10.2.0: 当日志视图激活时，转发滚动键到日志控件
    if (m_displayArea->currentView() == DisplayArea::LogView) {
        switch (key) {
        case Qt::Key_Up:
            m_displayArea->scrollLogBy(-1);
            return;
        case Qt::Key_Down:
            m_displayArea->scrollLogBy(1);
            return;
        case Qt::Key_PageUp:
            m_displayArea->pageScrollLog(true);
            return;
        case Qt::Key_PageDown:
            m_displayArea->pageScrollLog(false);
            return;
        case Qt::Key_Home:
            m_displayArea->scrollLogBy(-99999);
            return;
        case Qt::Key_End:
            m_displayArea->scrollLogBy(99999);
            return;
        case Qt::Key_Escape:
            // ESC退出日志视图，回到任务表
            m_displayArea->showView(DisplayArea::TaskTableView);
            return;
        default:
            break;
        }
    }

    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        if (m_hotkeyManager->handleKeyPress(key)) {
            return;
        }
    }

    QMainWindow::keyPressEvent(event);
}

// ============================================================================
// V10.2.0: 鼠标滚轮事件 — 转发到当前活跃的视图控件
// ============================================================================
void MainWindow::wheelEvent(QWheelEvent* event) {
    // V10.2.0: Ctrl+Wheel = zoom in/out for all areas (display, params, statusbar)
    if (event->modifiers() & Qt::ControlModifier) {
        int delta = event->angleDelta().y();
        if (delta > 0) {
            // Zoom in
            if (m_fontSize < 20) {
                ++m_fontSize;
                ++m_paramFontSize;
                ++m_statusFontSize;
            }
        } else if (delta < 0) {
            // Zoom out
            if (m_fontSize > 6) {
                --m_fontSize;
                --m_paramFontSize;
                --m_statusFontSize;
            }
        }
        m_displayArea->setFontSize(m_fontSize);
        m_paramArea->setFontSize(m_paramFontSize);
        m_statusBar->setFontSize(m_statusFontSize);
        event->accept();
        return;
    }

    // Normal wheel: forward to the current QTextEdit for scrolling
    QWidget* target = m_displayArea->findChild<QTextEdit*>();
    if (target) {
        QWheelEvent* we = new QWheelEvent(
            event->position(), event->globalPosition(),
            event->pixelDelta(), event->angleDelta(),
            event->buttons(), event->modifiers(),
            event->phase(), event->inverted(), event->source());
        QCoreApplication::postEvent(target, we);
        event->accept();
        return;
    }
    QMainWindow::wheelEvent(event);
}

// V10.3: 首次 show 时 paramArea 才有正确宽度，重新计算缩略
void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    static bool firstShow = true;
    if (firstShow) {
        firstShow = false;
        updateParamDisplay();
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    // V0.0.7.13: 安全关闭序列 — 防止退出时 0xc0000005 (ACCESS_VIOLATION)
    //
    // 崩溃根因:
    //   1. NtpSyncDialog 可能处于打开状态且测量进行中
    //   2. 旧方案仅调用 cancelSync(3000ms)，但 HTTP 模式网络超时最坏 8s
    //   3. cancelSync 超时返回后，Qt 析构 MainWindow → PluginManager::unload() 卸载 DLL
    //   4. 但 sync 线程仍在执行 DLL 中的代码 → DLL 被卸载 → ACCESS_VIOLATION
    //
    // 修复策略: 先关闭对话框(触发 cleanupSync) → 再取消同步 → 再停止引擎

    // Step 1: 关闭所有 NtpSyncDialog (触发其析构 → 断开信号 → cancelSync)
    const auto children = this->findChildren<NtpSyncDialog*>(QString(), Qt::FindDirectChildrenOnly);
    for (auto* dlg : children) {
        if (dlg) {
            dlg->close();
        }
    }
    // 处理待删除事件，确保对话框析构完成
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);

    // Step 2: 确保插件同步线程完全停止
    if (m_ntpPlugin && m_ntpPlugin->isSyncing()) {
        m_ntpPlugin->cancelSync();
    }
    m_ntpPlugin = nullptr;  // 防止后续析构路径中再次访问

    // Step 3: 停止引擎（日监控线程、时钟监控线程等）
    m_engine->stopDailyMonitor();

    // Step 4: 写入退出日志并等待日志线程刷盘
    m_logger->info(QString("FrankACER V" FRANKACER_VERSION " exiting... | %1").arg(versionBuildInfo()));
    m_logger->syncFlush();

    event->accept();
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    setWarmupToWindowCenter();
    updateParamDisplay();  // V10.3: 窗口尺寸变化时重新计算缩略
}

// V0.0.3B-fix: 窗口移动（不改变尺寸）后重新检测预热坐标 (Opt #12 补全)
void MainWindow::moveEvent(QMoveEvent* event) {
    QMainWindow::moveEvent(event);
    setWarmupToWindowCenter();
}

// === Slots ===

void MainWindow::onThemeChanged(const ThemeConfig& theme) {
    applyFullTheme(theme);
}

void MainWindow::applyFullTheme(const ThemeConfig& theme) {
    setStyleSheet(m_themeManager->generateQSS());

    m_paramArea->applyTheme(theme);
    m_displayArea->applyTheme(theme);
    m_statusBar->applyTheme(theme);

    QString sepStyle = QString("QFrame { color: %1; max-height: 1px; }").arg(theme.separatorColor);
    QFrame* bottomSep = findChild<QFrame*>("bottomSeparator");
    if (bottomSep) bottomSep->setStyleSheet(sepStyle);
    QFrame* paramSep = findChild<QFrame*>("paramSeparator");
    if (paramSep) paramSep->setStyleSheet(sepStyle);
}

void MainWindow::updateWindowTitle() {
    setWindowTitle("FrankACER V" FRANKACER_VERSION);
}

// V0.0.3B→V0.0.25-fix6: 3 warmup/baseline positions all at client area center (50%, 50%)
// V0.0.25-fix6: 3次预热点击统一为客户区中心，不再使用45%/50%/55%分散位置
//   客户区中心是安全区域，点击无特殊系统行为，不会触发标题栏双击最大化。
//   Fallback路径统一使用屏幕中心（无法确定程序窗口客户区时的保底策略）。
void MainWindow::setWarmupToWindowCenter() {
#ifdef Q_OS_WIN
    HWND hwnd = reinterpret_cast<HWND>(winId());

    // V0.0.25-fix6: 获取客户区屏幕坐标，3次预热点击全部落在客户区中心
    // 之前使用45%/50%/55%三个水平位置，现统一为客户区中心(50%, 50%)
    // 客户区是安全区域，点击无特殊系统行为，不会触发标题栏双击最大化
    RECT clientRect;
    GetClientRect(hwnd, &clientRect);
    POINT topLeft = { clientRect.left, clientRect.top };
    ClientToScreen(hwnd, &topLeft);
    POINT bottomRight = { clientRect.right, clientRect.bottom };
    ClientToScreen(hwnd, &bottomRight);

    // 客户区中心坐标
    int cx = topLeft.x + (bottomRight.x - topLeft.x) / 2;
    int cy = topLeft.y + (bottomRight.y - topLeft.y) / 2;

    // 3次预热点击全部落在客户区中心（同一位置）
    QVector<QPoint> positions;
    positions.append(QPoint(cx, cy));
    positions.append(QPoint(cx, cy));
    positions.append(QPoint(cx, cy));

    m_engine->setWarmupPositions(positions);
#endif
}

// V0.0.5: 全部任务完成后鼠标回到程序窗口客户区中心
// V0.0.11: 增加 SetForegroundWindow 确保可靠获取焦点
// V0.0.25-fix4: 移除 mouse_event 点击，仅移动鼠标
// V0.0.25-fix5: 目标位置改为客户区中心，远离标题栏
void MainWindow::returnMouseToTitleBar() {
#ifdef Q_OS_WIN
    HWND hwnd = reinterpret_cast<HWND>(winId());

    // 获取客户区中心位置（标题栏下方的安全区域）
    RECT clientRect;
    GetClientRect(hwnd, &clientRect);
    POINT topLeft = { clientRect.left, clientRect.top };
    ClientToScreen(hwnd, &topLeft);
    POINT bottomRight = { clientRect.right, clientRect.bottom };
    ClientToScreen(hwnd, &bottomRight);

    int cx = topLeft.x + (bottomRight.x - topLeft.x) / 2;
    int cy = topLeft.y + (bottomRight.y - topLeft.y) / 2;

    // V0.0.11: SetForegroundWindow 激活窗口，确保可靠获取前台焦点
    SetForegroundWindow(hwnd);
    // 仅移动鼠标到客户区中心，不点击——避免双击检测
    SetCursorPos(cx, cy);

    if (m_logger) {
        m_logger->info(QString("[MainWindow] Mouse returned to client area center (%1,%2), no click").arg(cx).arg(cy));
    }
#endif
}

void MainWindow::updateParamDisplay() {
    // ====================================================================
    // V0.0.3A V10.3.3: Width-aware abbreviation for coordinate/delay lists.
    //
    // 【缩略算法】(坐标序列与延迟序列同步缩略，相同 headCount/tailCount/Y)
    //
    // 输入:
    //   X = 坐标总点数, parts[] = 各点字符串 "[x,y]"
    //   W2 = 窗口可显示字符宽度 (coordBudget 或 delayBudget)
    //
    // Step 1: 构建完整链字符串 fullStr = parts[0]→parts[1]→...→parts[X-1]
    //         若 fullStr.length() <= W2, 不缩略直接返回。
    //
    // Step 2: 超宽时，求最小隐藏点数 Y (使得显示尽可能多的实际数据):
    //   占位符格式: "...+Y..."  (前3点+中间数字+后3点)
    //   digitCount = Y 的十进制位数 (1~4, 10000点上限)
    //   W1 = 3 + 1 + digitCount + 3 + 2(两端→箭头) = 9 + digitCount
    //
    // Step 3: 计算头尾各显示点数 n:
    //   可用宽度 = W2 - W1
    //   每点实际平均宽度 avgLen = (Σ|parts[i]| + (X-1)*|→|) / X
    //   n = floor(可用宽度 / (2 * avgLen))
    //   Y = X - 2n
    //
    // Step 4: 自洽性校验 — digitCount(Y) 必须与 Step 2 假设一致。
    //   若不一致，用新的 digitCount(Y) 重算 W1, 最多迭代4次 (digit 1~4)。
    //
    // Step 5: 输出:
    //   parts[0]→...→parts[n-1]→...+Y...→parts[X-n]→...→parts[X-1]
    //
    // 边界: X<3 不可缩略; n=0 或 n>=X/2 时 fallback "(X items)"
    // ====================================================================

    // Build full coordinate and delay part lists
    QStringList coordParts;
    for (const auto& p : m_engine->coordinates()) {
        coordParts << QString("[%1,%2]").arg(static_cast<int>(p.x())).arg(static_cast<int>(p.y()));
    }

    QStringList delayParts;
    for (int d : m_engine->delays()) delayParts << QString::number(d);

    // Estimate available character width based on widget width and font
    int paramWidth = m_paramArea->width() - 12;
    QFont estimateFont("Consolas", m_paramFontSize);
    QFontMetrics fm(estimateFont);
    int maxChars = paramWidth > 100 ? static_cast<int>(paramWidth / fm.averageCharWidth()) : 60;
    if (maxChars < 30) maxChars = 30;

    QString arrow = QStringLiteral("→");
    int arrowLen = arrow.length();  // "→" UTF-16 length

    // Budget for COORDS line: "COORDS(NNN): " prefix (~13 chars)
    int coordBudget = maxChars - 13;
    if (coordBudget < 10) coordBudget = 10;

    // Budget for DELAYS line: "DELAYS(NNN):  COMP: NNNns" suffix (~22 chars)
    int delayBudget = maxChars - 22;
    if (delayBudget < 10) delayBudget = 10;

    // --- Helper: 计算缩略参数 (headCount, tailCount, hidden) ---
    // 返回 true 表示需要缩略, false 表示不缩略或无法缩略
    auto computeAbbrev = [&](const QStringList& parts, int budget,
                             int& headCount, int& tailCount, int& hidden) -> bool {
        headCount = tailCount = hidden = 0;
        if (parts.size() < 3) return false;

        // Step 1: 精确构建完整链字符串
        QString fullStr = parts.join(arrow);
        if (fullStr.length() <= budget) return false;

        // 计算每点实际平均宽度 (含箭头)
        int totalItemChars = 0;
        for (const auto& p : parts) totalItemChars += p.length();
        // 完整链长度 = Σ|parts[i]| + (X-1)*arrowLen
        // 每点平均 = (Σ|parts[i]| + (X-1)*arrowLen) / X
        int X = parts.size();
        double avgLen = static_cast<double>(totalItemChars + (X - 1) * arrowLen) / X;
        if (avgLen < 1.0) avgLen = 1.0;

        // Step 2~4: 迭代求解最小 Y, 最多4次 (digitCount 1~4)
        for (int assumedDigits = 1; assumedDigits <= 4; ++assumedDigits) {
            // W1 = "...+Y..." 占位 + 两端箭头 = 3 + 1 + assumedDigits + 3 + 2
            int W1 = 9 + assumedDigits;
            if (W1 >= budget) continue;

            int available = budget - W1;
            int n = static_cast<int>(available / (2.0 * avgLen));

            // 边界: n 至少1, 且 2n < X (必须留至少1个隐藏)
            if (n < 1) continue;
            if (2 * n >= X) continue;

            int Y = X - 2 * n;

            // 自洽性校验: Y 的实际位数是否与假设一致
            int actualDigits = QString::number(Y).length();
            if (actualDigits == assumedDigits) {
                // 收敛: 找到最小 Y (因 assumedDigits 从小到大)
                headCount = n;
                tailCount = n;
                hidden = Y;
                return true;
            }
            // 不一致时, actualDigits > assumedDigits (Y 比预期大),
            // 下一次循环 assumedDigits++ 自然修正
        }

        // 无法缩略 (窗口太窄)
        return false;
    };

    // --- 计算坐标序列缩略参数 ---
    int coordHead = 0, coordTail = 0, coordHidden = 0;
    bool coordNeedsAbbrev = computeAbbrev(coordParts, coordBudget,
                                          coordHead, coordTail, coordHidden);

    // --- 计算延迟序列缩略参数 ---
    int delayHead = 0, delayTail = 0, delayHidden = 0;
    bool delayNeedsAbbrev = computeAbbrev(delayParts, delayBudget,
                                          delayHead, delayTail, delayHidden);

    // --- 坐标序列: 同步缩略(使用坐标序列的计算结果驱动延迟序列) ---
    // 延迟序列与坐标序列同步: 相同 headCount, tailCount, hidden
    QString coordsStr, delaysStr;

    if (coordNeedsAbbrev && coordHidden > 0) {
        QString placeholder = QString("..+%1..").arg(coordHidden);

        // 坐标序列缩略
        QStringList headCoords, tailCoords;
        for (int i = 0; i < coordHead; ++i) headCoords << coordParts[i];
        for (int i = coordParts.size() - coordTail; i < coordParts.size(); ++i)
            tailCoords << coordParts[i];
        coordsStr = headCoords.join(arrow) + arrow + placeholder
                  + arrow + tailCoords.join(arrow);

        // 延迟序列同步缩略(相同 headCount / tailCount / hidden)
        if (delayParts.size() == coordParts.size() && coordHead + coordTail < delayParts.size()) {
            QStringList headDelays, tailDelays;
            for (int i = 0; i < coordHead; ++i) headDelays << delayParts[i];
            for (int i = delayParts.size() - coordTail; i < delayParts.size(); ++i)
                tailDelays << delayParts[i];
            delaysStr = headDelays.join(arrow) + arrow + placeholder
                      + arrow + tailDelays.join(arrow);
        } else {
            delaysStr = delayParts.isEmpty()
                ? QStringLiteral("(empty)") : delayParts.join(arrow);
        }
    } else {
        coordsStr = coordParts.isEmpty() ? QStringLiteral("(empty)") : coordParts.join(arrow);
        delaysStr = delayParts.isEmpty() ? QStringLiteral("(empty)") : delayParts.join(arrow);
    }

    QString repeatStr = QString("%1@%2ms").arg(m_engine->repeatCount()).arg(m_engine->repeatInterval());

    // V0.0.16: COMP改为CLC显示
    // V0.0.14及之前: COMP显示m_firstPointCompensation(100ns), 对实际延迟无补偿效果
    // V0.0.16: CLC显示闭环控制器状态:
    //   - 未执行过: "CLC: Auto" (CLC将在执行时自动测量SendInput基线)
    //   - 已执行过: "CLC: NNN.Nµs" (显示上次实测SendInput基线延迟)
    double clcBaseUs = m_engine->clcBaselineUs();
    QString clcStr = (clcBaseUs > 0.0)
        ? QString("CLC: %1µs").arg(clcBaseUs, 0, 'f', 1)
        : QStringLiteral("CLC: Auto");

    QStringList lines;
    lines << QString("TRIGGER: %1  OFFSET: %2%3ms  Pts:%4 Dly:%5 Rpt:%6  %7")
        .arg(m_engine->triggerTime())
        .arg(m_engine->offset() >= 0 ? "+" : "")
        .arg(m_engine->offset())
        .arg(m_engine->coordinates().size())
        .arg(m_engine->delays().size())
        .arg(repeatStr)
        .arg(clcStr);
    lines << QString("COORDS(%1): %2").arg(m_engine->coordinates().size()).arg(coordsStr);
    lines << QString("DELAYS(%1): %2")
        .arg(m_engine->delays().size())
        .arg(delaysStr);

    QString hotkeyLine;
    if (m_hackMode) {
        hotkeyLine = QStringLiteral("HACK: B=Exit L=Log H=History X=Export T=Time D=Delay O=Offset C=Pick I=Coords R=Repeat P=Comp N=NTP M=Manual");
    } else {
        hotkeyLine = QStringLiteral("MAIN: G=SCHED. T=Test H=Hack R=Reload N=Info L=Log U=Theme S=Save E=Exit");
    }

    // V0.0.16-fix: 使用std::max<qsizetype>(initializer_list)
    // NOMINMAX已在CMakeLists.txt项目级定义，std::max不受Windows min/max宏干扰
    // qMax不支持initializer_list语法，必须用std::max
    qsizetype maxLen = std::max<qsizetype>({lines[0].length(), lines[1].length(),
                             lines[2].length(), hotkeyLine.length(), qsizetype(60)});
    QString sepLine = QString(static_cast<int>(maxLen), '-');
    lines << sepLine;
    lines << hotkeyLine;
    lines << sepLine;

    m_paramArea->updateParams(lines);
}

void MainWindow::updateParams(const QStringList& lines) {
    m_paramArea->updateParams(lines);
}

void MainWindow::onParamsChanged() {
    // V10.2.0: 参数变更时只更新参数显示区域，不触发任务表生成
    updateParamDisplay();
}

void MainWindow::onTaskTableUpdated(const QStringList& lines) {
    // V10.2.1: 保留用于非执行路径的表格更新（如进度更新）
    // 不再需要 QTimer::singleShot(0) — 新的防假死方案通过
    // testDisplayReady/dailyDisplayReady 信号在Worker线程预格式化
    if (!m_hackMode && m_displayArea->currentView() == DisplayArea::TaskTableView) {
        // V0.0.3B-fix3: TEST 任务进度更新
        m_displayArea->setTaskTable(lines, DisplayArea::TaskType::TEST);
    }
}

void MainWindow::onDailyTaskTableUpdated(const QStringList& lines) {
    // V0.0.11: 移除视图限制 — DAILY执行完成后需强制刷新总结行（已执行计数）
    // G键预生成时由 ensureDailyScheduleGenerated 触发，也需切换到任务表视图
    if (m_hackMode) return;
    m_displayArea->setTaskTable(lines, DisplayArea::TaskType::DAILY);
    m_displayArea->showView(DisplayArea::TaskTableView);
}

// ========================================================================
// V10.2.1 防假死核心槽: 接收Worker线程预格式化的显示行
// ========================================================================
// 与旧方案 onTaskTableUpdated + QTimer::singleShot(0) 的关键区别:
//   旧: Worker完成 → emit taskTableUpdated → 主线程延迟 → 再次格式化 → 卡
//   新: Worker完成 → emit testDisplayReady → 主线程直接赋值 → 不卡
//
// 这些槽函数仅执行轻量的 setTaskTable(QStringList) 赋值操作，
// 不涉及任何 getTaskDisplayLines() 等重计算，GUI 不会出现"未响应"
// ========================================================================
void MainWindow::onTestDisplayReady(const QStringList& lines) {
    if (!m_hackMode && m_displayArea->currentView() == DisplayArea::TaskTableView) {
        // V0.0.3B-fix3: TEST 任务完成
        m_displayArea->setTaskTable(lines, DisplayArea::TaskType::TEST);
    }
}

void MainWindow::onDailyDisplayReady(const QStringList& lines) {
    // DAILY执行完成后始终更新任务表并切换视图
    // V0.0.3B-fix3: DAILY 任务完成
    m_displayArea->setTaskTable(lines, DisplayArea::TaskType::DAILY);
    if (!m_hackMode) {
        m_displayArea->showView(DisplayArea::TaskTableView);
    }
}

// ========================================================================
// V0.0.6: 增量刷新槽 — 接收轻量行数据，直接修改已有单元格
// ========================================================================
// 与旧方案 onTestDisplayReady/onDailyDisplayReady 的关键区别:
//   旧: Worker完成 → emit testDisplayReady(QStringList 全量格式化行)
//       → 主线程 setTaskTable() 全量重建 200×9 = 1800个 QTableWidgetItem → 卡
//   新: Worker完成 → emit testActualDataReady(QVector<TaskActualRow> 轻量数据)
//       → 主线程 updateTaskActualColumns() 仅 setText → 不卡
//
// 场景路由:
//   onTestActualDataReady(rows, isManualTrigger):
//     isManualTrigger=true  → S1: A表+T键 → {col4,col5,col7,col8}, col7→"TEST"
//     isManualTrigger=false → 保留未来扩展 (当前TEST总是T键触发)
//   onDailyActualDataReady(rows):
//     → S2: A表+自动 → {col4,col5,col8}, TYPE不变
//
// V表场景 (S3): 当用户通过 V 键查看 TEST 表并执行时，isManualTrigger=true
//   → {col3,col4,col5,col8}, TYPE不变 (V表的TYPE已经是TEST)
//   注: V表查看时 generateAllTasks(Silent) 已重建 m_tasks，
//       执行后的 plannedTimeStr 可能因重新生成而与当前表格不同，
//       所以 V表场景也需要刷新 col3(计划时间)
// ========================================================================
void MainWindow::onTestActualDataReady(const QVector<CoreEngine::TaskActualRow>& rows, bool isManualTrigger) {
    Q_UNUSED(isManualTrigger);
    if (m_hackMode) return;
    if (m_displayArea->currentView() != DisplayArea::TaskTableView) return;

    // V0.0.6.1: S1 — T键手动执行 → {col3,col4,col5,col7,col8}
    // col3: 计划时间 (executeTest 内部 generateAllTasks 可能重新生成，计划时间可能变化)
    // col7: TYPE → "TEST"
    // V键已取消，不再需要 S3 场景判断
    QVector<int> updateCols = {3, 4, 5, 7, 8};
    m_displayArea->updateTaskActualColumns(updateCols, rows, true);
}

void MainWindow::onDailyActualDataReady(const QVector<CoreEngine::TaskActualRow>& rows) {
    if (m_hackMode) return;

    // V0.0.6.1: S2 — 定时自动执行 → {col4,col5,col8}, TYPE 保持 "SCHEDULE" 不变
    QVector<int> updateCols = {4, 5, 8};
    m_displayArea->updateTaskActualColumns(updateCols, rows, false);

    // DAILY执行完成后切换到任务表视图
    m_displayArea->showView(DisplayArea::TaskTableView);
}

// ========================================================================
// V0.0.22 Fix A: 执行后摘要更新槽 — 仅修改底部汇总行，零卡顿
// ========================================================================
void MainWindow::onTaskTableSummaryUpdated(const QString& summaryQueue, const QString& summarySpan) {
    m_displayArea->updateTaskTableSummary(summaryQueue, summarySpan);
}

void MainWindow::onDailyTableSummaryUpdated(const QString& summaryQueue, const QString& summarySpan) {
    m_displayArea->updateTaskTableSummary(summaryQueue, summarySpan);
    if (!m_hackMode) {
        m_displayArea->showView(DisplayArea::TaskTableView);
    }
}

void MainWindow::onTestComplete(const TaskStats& stats) {
    // V10.2.1 防假死: 状态栏+轻量操作同步执行，表格已由 onTestDisplayReady 更新
    m_statusBar->setTestStats(stats.successCount, stats.failCount, stats.avgErrorUs);
    // V10.2.1b: 显示任务执行总耗时
    m_statusBar->setElapsedMs(stats.elapsedMs);
    m_statusBar->setRunStatus("Ready", true);
    m_statusBar->setDailyQueue(stats.successCount, stats.totalTasks);
    showStatusToast(QString("Test: OK=%1 F=%2 avg=%3us %4ms")
        .arg(stats.successCount).arg(stats.failCount)
        .arg(stats.avgErrorUs, 0, 'f', 1).arg(stats.elapsedMs));
    m_logger->info(QString("Test done: OK=%1 F=%2 avg=%3us elapsed=%4ms")
        .arg(stats.successCount).arg(stats.failCount)
        .arg(stats.avgErrorUs, 0, 'f', 1).arg(stats.elapsedMs));
    m_logger->info(QString(150, '-'));  // Trailing separator after stats block
    updateParamDisplay();
    // V10.2.1: 表格已在 onTestDisplayReady 中更新（Worker线程预格式化）
    // 不再需要: QTimer::singleShot(0, { getTestTaskDisplayLines(); }) ← 旧方案，会卡
    // V0.0.5: 全部任务完成后鼠标回归标题栏中心
    returnMouseToTitleBar();
}

// DAILY 触发时显示状态消息
void MainWindow::onDailyTriggered(const QString& msg) {
    showStatusToast(msg);
}

void MainWindow::onDailyCompleted(const TaskStats& stats) {
    m_statusBar->setTestStats(stats.successCount, stats.failCount, stats.avgErrorUs);
    // V10.2.1b: 显示任务执行总耗时
    m_statusBar->setElapsedMs(stats.elapsedMs);
    m_statusBar->setRunStatus("Ready", true);
    m_statusBar->setDailyQueue(stats.successCount, stats.totalTasks);

    QString resultMsg = QString("[OK] DAILY OK=%1 F=%2 avg=%3us %4ms")
        .arg(stats.successCount).arg(stats.failCount)
        .arg(stats.avgErrorUs, 0, 'f', 1).arg(stats.elapsedMs);
    showStatusToast(resultMsg);
    m_logger->info(resultMsg);
    m_logger->info(QString(150, '-'));  // Trailing separator after stats block

    // V10.2.1: 表格已在 onDailyDisplayReady 中更新（Worker线程预格式化）
    // 不再需要: QTimer::singleShot(0, { getDailyTaskDisplayLines(); }) ← 旧方案，会卡
    // V0.0.5: 全部任务完成后鼠标回归标题栏中心
    returnMouseToTitleBar();
}

void MainWindow::onExecutionProgress(int executed, int total, double lastErrorUs) {
    Q_UNUSED(executed);
    Q_UNUSED(total);
    Q_UNUSED(lastErrorUs);
    m_statusBar->setRunStatus(
        QString("执行中 %1/%2 err=%3us").arg(executed).arg(total).arg(lastErrorUs, 0, 'f', 1),
        true);
}

void MainWindow::onStatusMessage(const QString& msg) {
    showStatusToast(msg);
}

void MainWindow::onCountdownUpdated(const QString& countdown) {
    m_statusBar->setCountdown(countdown);
}

void MainWindow::onConfigSaved() {
    showStatusToast(QStringLiteral("配置已保存"));
    updateParamDisplay();
}

void MainWindow::onReloaded() {
    showStatusToast(QStringLiteral("已重载INI配置文件并成功初始化."));
    m_statusBar->setTestStats(0, 0, 0.0);
    updateParamDisplay();
}

// ============================================================================
// V10: Competition lock feedback
// ============================================================================
void MainWindow::onTestRejectedByDailyConflict(qint64 durationMs) {
    QString triggerInfo = m_engine->triggerTime();
    showStatusToast(QString("[拒绝] 测试耗时%1ms > 5s安全阈值，将侵入DAILY窗口(触发:%2)")
        .arg(durationMs)
        .arg(triggerInfo));
    if (m_logger) {
        m_logger->info(QString("[V10] Test rejected: %1ms > 5s safe margin, daily trigger at %2")
            .arg(durationMs).arg(triggerInfo));
    }
}

void MainWindow::showStatusToast(const QString& msg) {
    // V0.0.5: 保存当前状态，供Toast到期后恢复
    m_preToastStatusText = m_statusBar->runStatusText();
    m_preToastStatusOk  = m_statusBar->runStatusOk();
    m_lastStatusToast = msg;
    m_statusBar->setRunStatus(msg, true);
    m_statusToastTimer->start(500);
}

// ============================================================================
// V0.0.5: VIM-style J/K scrolling
// ============================================================================
void MainWindow::slotScrollDown() {
    m_displayArea->scrollCurrentView(3);
}

void MainWindow::slotScrollUp() {
    m_displayArea->scrollCurrentView(-3);
}

void MainWindow::updateCountdownTimer() {
    if (!m_statusToastTimer->isActive()) {
        m_statusBar->setCountdown(m_engine->countdownString());
    }
}

void MainWindow::updateSystemUsage() {
#ifdef Q_OS_WIN
    // === Windows 实时资源监测 ===
    FILETIME ftIdle, ftKernel, ftUser;
    GetSystemTimes(&ftIdle, &ftKernel, &ftUser);

    auto fileTimeToUll = [](const FILETIME& ft) -> ULONGLONG {
        return (static_cast<ULONGLONG>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    };

    ULONGLONG idleNow = fileTimeToUll(ftIdle);
    ULONGLONG kernelNow = fileTimeToUll(ftKernel);
    ULONGLONG userNow = fileTimeToUll(ftUser);

    // 首次调用初始化基准值
    static ULONGLONG idlePrev = idleNow;
    static ULONGLONG kernelPrev = kernelNow;
    static ULONGLONG userPrev = userNow;

    ULONGLONG idleDelta = idleNow - idlePrev;
    ULONGLONG totalDelta = (kernelNow - kernelPrev) + (userNow - userPrev);

    idlePrev = idleNow;
    kernelPrev = kernelNow;
    userPrev = userNow;

    double cpuPercent = 0.0;
    if (totalDelta > 0) {
        cpuPercent = (1.0 - static_cast<double>(idleDelta) / static_cast<double>(totalDelta)) * 100.0;
        if (cpuPercent > 99.9) cpuPercent = 99.9;  // 防止100%误报
    }

    // 进程内存占用 (Working Set)
    PROCESS_MEMORY_COUNTERS pmc;
    pmc.cb = sizeof(pmc);
    int memMB = 0;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        memMB = static_cast<int>(pmc.WorkingSetSize / (1024 * 1024));
    }

    m_statusBar->setSystemUsage(cpuPercent, memMB);
#else
    // 非 Windows 平台：显示占位符
    m_statusBar->setSystemUsage(0.0, 0);
#endif
}

// === Main Hotkey Actions ===

void MainWindow::slotTestExecute() {
    if (m_engine->isRunning()) {
        showStatusToast(QStringLiteral("测试中..."));
        return;
    }
    showStatusToast(QStringLiteral("开始测试..."));
    m_statusBar->setRunStatus("TEST", true);
    m_logger->info("Test started");
    m_engine->executeTest();
}

void MainWindow::slotReload() {
    m_engine->reload();
    if (m_logger) m_logger->info(QStringLiteral("Config reloaded"));
}

void MainWindow::slotSaveConfig() {
    m_engine->saveConfig();
    if (m_logger) m_logger->info(QStringLiteral("Config saved (S)"));
}

void MainWindow::slotShowPlanTable() {
    // V0.0.7.15: G键 — 显示DAILY计划表（基于TRIGGER TIME，非当前时刻）
    //
    // 设计原则: G键(SCHEDULE表)的计划时间由 TRIGGER TIME 和任务参数确定，
    // 是确定性时间，与G键的按下时刻无关。重复按G不应刷新计划时间。
    //
    // 旧方案(V0.0.6.1): generateAllTasks(Silent) → steady_clock::now()
    //   → 每次按G重新生成，计划时间随按键时刻漂移 ❌
    //
    // 新方案(V0.0.7.15): ensureDailyScheduleGenerated() → m_nextTriggerTime
    //   → 基于TRIGGER TIME生成，首次生成后不再刷新 ✅

    // V0.0.14: G键重置TimeAnchor + SpinCalibrator重校准
    // Zai.cpp 参考实现: G键触发 TimeAnchor::reset() + SpinCalibrator::resetSmoothing()
    m_engine->resetTimeAnchor();

    m_engine->ensureDailyScheduleGenerated();
    QStringList lines = m_engine->getDailyTaskDisplayLines();
    m_displayArea->setTaskTable(lines, DisplayArea::TaskType::SCHEDULE);
    m_displayArea->showView(DisplayArea::TaskTableView);
    int totalEvents = m_engine->dailyTaskCount();
    m_statusBar->setDailyQueue(totalEvents, 0);
    showStatusToast(QStringLiteral("任务计划表 (G)"));
    if (m_logger) m_logger->info(QStringLiteral("Task schedule shown (G)"));
}

void MainWindow::slotShowProgramInfo() {
    if (m_logger) m_logger->info(QStringLiteral("Program info shown (N)"));
    // ====== MAN-page style layout with centered headers ======
    auto center = [](const QString& s) -> QString {
        int pad = (76 - s.length()) / 2;
        return QString(pad > 0 ? pad : 0, ' ') + s;
    };
    auto pad = [](const QString& s, int len) -> QString {
        if (s.length() >= len) return s.left(len);
        return s + QString(len - s.length(), ' ');
    };

    bool ntpLoaded = m_pluginManager && m_pluginManager->hasNtpPlugin();
    m_displayArea->setProgramInfo({
        QString(76, '='),
        center("FrankACER V" FRANKACER_VERSION " - High Precision Auto Clicker"),
        center("Qt6 GUI Build | Async Logger | Plugin Architecture"),
        center(versionBuildInfo()),
        QString(76, '='),
        "",
        "  PARAMETERS:",
        QString(76, '-'),
        "  Points:       " + QString::number(m_engine->coordinates().size()),
        "  Delays:       " + (m_engine->delays().isEmpty() ? "(empty)" : QString::number(m_engine->delays().size())),
        "  Repeat:       " + QString::number(m_engine->repeatCount()) + " @ " + QString::number(m_engine->repeatInterval()) + " ms",
        "  CLC:          " + (m_engine->clcBaselineUs() > 0
                                ? QString("%1µs (Auto measured)").arg(m_engine->clcBaselineUs(), 0, 'f', 1)
                                : "Auto (pending)"),
        "  Trigger:      " + m_engine->triggerTime(),
        "  Offset:       " + QString::number(m_engine->offset()) + " ms",
        "",
        "  STATUS:",
        QString(76, '-'),
        "  Theme:        " + m_themeManager->currentTheme().name,
        QString("  Monitor:      ") + (m_engine->isDailyMonitoring() ? "ON" : "OFF"),
        QString("  NTP Plugin:   ") + (ntpLoaded ? "LOADED" : "NOT FOUND"),
        "  Logger:       Async",
        "",
        "  ABOUT:",
        QString(76, '-'),
        "  Author:       " + QString(FRANKACER_AUTHOR),
        "  Organization: " + QString(FRANKACER_ORG_NAME),
        "  Contact:      " + QString(FRANKACER_CONTACT),
        "  Copyright:    " + QString(FRANKACER_COPYRIGHT),
        "",
        "  HOTKEYS:",
        QString(76, '-'),
        "  T  Execute test",
        "  H  Enter Hack mode",
        "  R  Reload config",
        "  G  Show task schedule (pre-generate & view plan)",
        "  J  Scroll down  |  K  Scroll up  (VIM-style)",
        "  L  View today's log  (scrollable: Up / Down / PgUp / PgDn)",
        "  U  Cycle theme",
        "  N  Show program info",
        "  S  Save config",
        "  E  Exit application",
        "",
        "  V0.0.5 CHANGES:",
        "  - NTP: HTTP/NTP dual-mode (HTTP no PASS/FAIL, unified info color)",
        "  - NTP: RTT-weighted offset + median RTT advance algorithm",
        "  - NTP: Suggested advance for HTTP targets",
        "  - NTP: field-aligned output (header/data column precision)",
        "  - Mouse: auto-return to title bar after task complete",
        "  - J/K: VIM-style scroll (all 6 pages, direct route)",
        "  - NTP: JSON single source of truth for server addresses",
        "  - NTP: server list optimized (14 servers)",
        "  - Hotkeys: full logger + toast feedback",
        "  - VersionInfo.h: unified metadata center (Single Source of Truth)",
        "",
        "  V0.0.3 CHANGES:",
        "  - NTP: measurement-only mode (no system time adjustment)",
        "  - NTP: custom URL support (editable dropdown)",
        "  - NTP: HTTP Date header measurement for HTTP/HTTPS URLs",
        "  - NTP: continuous measurement until user stops",
        "  - NTP: S/X/Q hotkeys (direct keyboard operation)",
        "  - NTP: URL config persistence (auto-save to ini)",
        "  - Version info: build date/time tracking in logs",
        "  - F hotkey removed (async logger auto-flushes)",
        QString(76, '='),
        center("Press any key to return...")
    });
    m_displayArea->showView(DisplayArea::ProgramInfoView);
}

void MainWindow::slotExitApp() {
    close();
}

// ============================================================================
// V10.2.0: L键显示日志 — 支持上下滚动、Page Up/Down、鼠标滚轮
// ============================================================================
void MainWindow::slotShowLog() {
    QString logPath = m_logger->currentLogFilePath();
    if (logPath.isEmpty() || !QFile::exists(logPath)) {
        showStatusToast(QStringLiteral("未找到日志文件"));
        return;
    }
    QFile logFile(logPath);
    if (!logFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        showStatusToast(QStringLiteral("无法打开日志文件"));
        return;
    }

    // V0.0.3 PERF fix: Only read the last ~64KB instead of entire file.
    // For a 10MB log file, this reduces read from ~50ms to <1ms.
    const qint64 READ_TAIL_BYTES = 64 * 1024;
    qint64 fileSize = logFile.size();
    qint64 readPos = qMax(0LL, fileSize - READ_TAIL_BYTES);
    logFile.seek(readPos);

    QTextStream stream(&logFile);
    stream.setEncoding(QStringConverter::Utf8);
    QVector<QString> allLines;
    while (!stream.atEnd()) allLines.append(stream.readLine());
    logFile.close();

    const int MAX_LINES = 200;
    int totalLines = allLines.size();
    int start = qMax(0, totalLines - MAX_LINES);

    // V0.0.5: 分隔线统一宽度 — 前缀35字符 + 内容列150字符 = 总宽185
    // 前缀宽度与日志行 "[yyyy-MM-dd HH:mm:ss.zzz] [INFO  ] " (35字符) 对齐
    const int logPrefixWidth = 35;
    const int logContentWidth = 150;
    const int logTotalWidth = logPrefixWidth + logContentWidth;

    QStringList logLines;
    // 头部标题行：═ 填充居中嵌入文字，总宽185
    if (readPos > 0) {
        QString headerText = QString(" Log (size:%1KB, showing last %2/%3 lines) ")
            .arg(fileSize / 1024)
            .arg(totalLines - start)
            .arg(totalLines);
        int leftPad = (logTotalWidth - headerText.length()) / 2;
        int rightPad = logTotalWidth - leftPad - headerText.length();
        logLines << QString(leftPad, QChar(0x2550)) + headerText + QString(rightPad, QChar(0x2550));
    } else {
        QString headerText = QString(" Log (%1 lines, showing all) ").arg(totalLines);
        int leftPad = (logTotalWidth - headerText.length()) / 2;
        int rightPad = logTotalWidth - leftPad - headerText.length();
        logLines << QString(leftPad, QChar(0x2550)) + headerText + QString(rightPad, QChar(0x2550));
    }
    // 顶部分隔线：全---填充
    logLines << QString(logTotalWidth, '-');
    for (int i = start; i < totalLines; ++i) logLines << allLines[i];
    // 底部：═分隔 + 居中嵌入导航提示
    QString hint = QString::fromUtf8(" Up/Down/PageUp/PageDown/Home/End | Esc ");
    int contentHintWidth = hint.length();
    int leftDouble = (logContentWidth - contentHintWidth) / 2;
    int rightDouble = logContentWidth - leftDouble - contentHintWidth;
    logLines << QString(logPrefixWidth, QChar(0x2550)) + QString(leftDouble, QChar(0x2550)) + hint + QString(rightDouble, QChar(0x2550));
    m_displayArea->setLogView(logLines);
    m_displayArea->showView(DisplayArea::LogView);
    showStatusToast(QStringLiteral("日志: ") + logPath);
    if (m_logger) m_logger->info(QStringLiteral("Log shown (L)"));
}

// === Hack Mode ===

void MainWindow::enterHackMode() {
    m_hackMode = true;
    m_hotkeyManager->setHackMode(true);
    m_statusBar->setHackMode(true);
    showStatusToast(QStringLiteral("HACK 模式"));
    if (m_logger) m_logger->info(QStringLiteral("[HACK] Hack mode entered"));

    m_displayArea->setHackMenu({
        QString(76, '='),
        "              HACK MODE  (V" FRANKACER_VERSION ")",
        QString(76, '='),
        "  T  Set trigger time    (HH:MM:SS)",
        "  D  Set delays          (auto-sync with coords)",
        "  O  Set offset          (-10000~10000ms)",
        "  C  Pick coordinates    (auto-sync delays, batch save)",
        "  I  Input coordinates   (auto-sync delays, batch save)",
        "  V  View queue",
        "  R  Set repeat & plan   (N@D: repeat@delay, gen D/T)",
        "  P  Set compensation",
        "  L  View today's log    (scrollable)",
        "  H  View history",
        "  X  Export history CSV",
        "  N  NTP/HTTP Measure (dialog, editable URL, continuous)",
        "  M  Manual page",
        "  B  Exit Hack",
        QString(76, '=')
    });
    m_displayArea->showView(DisplayArea::HackMenuView);

    updateParamDisplay();
    setFocus();
}

void MainWindow::exitHackMode() {
    m_hackMode = false;
    m_hotkeyManager->setHackMode(false);
    m_statusBar->setHackMode(false);
    m_displayArea->showView(DisplayArea::TaskTableView);
    if (m_logger) m_logger->info(QStringLiteral("[HACK] Hack mode exited (B)"));

    updateParamDisplay();
    showStatusToast(QStringLiteral("就绪"));
    setFocus();
}

// ============================================================================
// V10: NTP sync dialog
// ============================================================================
void MainWindow::openNtpSyncDialog() {
    if (!m_ntpPlugin) {
        showStatusToast(QStringLiteral("NTP plugin not loaded"));
        m_displayArea->showView(DisplayArea::HackMenuView);
        setFocus();
        return;
    }

    // V0.0.3: Non-modal dialog — user can interact with main window while measuring
    auto* dlg = new NtpSyncDialog(m_ntpPlugin, m_logger, &m_themeManager->currentTheme(), this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);

    QRect geo = geometry();
    dlg->move(geo.x() + (geo.width() - dlg->width()) / 2,
             geo.y() + (geo.height() - dlg->height()) / 2);

    // Cleanup when dialog closes
    connect(dlg, &QDialog::finished, this, [this]() {
        m_engine->regenerateTaskSchedules();
        m_statusBar->showNtpStatus("NTP: idle");
        m_displayArea->showView(DisplayArea::HackMenuView);
        updateParamDisplay();
        setFocus();
    });

    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

// ============================================================================
// V10: Hack manual page
// ============================================================================
void MainWindow::showHackManual() {
    // ====== Helpers for Linux MAN-page style layout ======
    // Center a string within a 76-char width
    auto center = [](const QString& s) -> QString {
        int pad = (76 - s.length()) / 2;
        return QString(pad > 0 ? pad : 0, ' ') + s;
    };
    // Main mode hotkey: key col 1 char, padded
    auto mkM = [](const QString& k, const QString& d) -> QString {
        return QString("  %1    %2").arg(k, -1).arg(d);
    };
    // Hack mode hotkey row: key(1) desc(note) — note on the right
    auto mkH = [](const QString& k, const QString& d, const QString& n = {}) -> QString {
        if (n.isEmpty()) return QString("  %1    %2").arg(k, -1).arg(d);
        int descW = 48 - d.length();
        QString pad = descW > 0 ? QString(descW, ' ') : "  ";
        return QString("  %1    %2%3%4").arg(k, -1).arg(d).arg(pad).arg(n);
    };
    // Blank sub-item row (indented under parent key)
    auto mkSub = [](const QString& t) -> QString {
        return "        " + t;
    };

    QStringList manual = {
        QString(76, '='),
        center(QString("FrankACER V" FRANKACER_VERSION " - Hack Mode Manual")),
        center(versionBuildInfo()),
        QString(76, '='),
        "",
        "  MAIN MODE HOTKEYS:",
        QString(76, '-'),
        mkM("T", "Execute test"),
        mkM("H", "Enter Hack mode"),
        mkM("R", "Reload config"),
        mkM("G", "Show task schedule (pre-generate & view plan)"),
        mkM("J/K", "Scroll down/up (VIM-style, all pages)"),
        mkM("L", "View today's log (scrollable: Up/Down/PgUp/PgDn)"),
        mkM("U", "Cycle theme"),
        mkM("N", "Show program info"),
        mkM("S", "Save config"),
        mkM("E", "Exit application"),
        QString(76, '-'),
        "",
        "  ABOUT:",
        QString(76, '-'),
        "  Author:       " + QString(FRANKACER_AUTHOR),
        "  Organization: " + QString(FRANKACER_ORG_NAME),
        "  Contact:      " + QString(FRANKACER_CONTACT),
        "  Copyright:    " + QString(FRANKACER_COPYRIGHT),
        "",
        "  HACK MODE HOTKEYS (press H first):",
        QString(76, '-'),
        "",
        mkH("T", "Set trigger time",                          "Format: HH:MM:SS"),
        mkH("D", "Set delays",                                "Format: 20 | 20,30,20"),
        mkH("O", "Set offset",                                "Range: -10000 ~ +10000 ms"),
        "",
        "  C   Pick coordinates",
        "        Mouse overlay, left-click pick",
        "        Auto-syncs delays to match coordinate count",
        "        Batch-saves coordinates + delays to config on finish",
        "",
        "  I   Input coordinates",
        "        Format: x1,y1 x2,y2 x3,y3",
        "        Batch-saves coordinates + delays to config on finish",
        "",
        mkH("R", "Set repeat & plan",                        "N@D / N@ / N (D=0)"),
        mkH("P", "Set first-point compens.",                 "Range: 0 ~ 100000 ns"),
        "",
        "  H   View compensation history",
        "  X   Export history to CSV",
        "  L   View today's log (scrollable)",
        "",
        "  N   NTP / HTTP Time Offset Measurement",
        "        Editable URL  (NTP or HTTP / HTTPS)",
        "        Continuous measurement until stopped",
        "        S / X / Q hotkeys  (direct, no activation needed)",
        "",
        mkH("M", "Show this manual page"),
        mkH("B", "Exit Hack mode"),
        QString(76, '-'),
        "",
        "  V0.0.5 CHANGES:",
        "  - NTP: HTTP/NTP dual-mode (HTTP no PASS/FAIL, unified info color)",
        "  - NTP: RTT-weighted offset + median RTT advance algorithm",
        "  - NTP: Suggested advance for HTTP targets",
        "  - NTP: field-aligned output (header/data column precision)",
        "  - Mouse: auto-return to title bar after task complete",
        "  - J/K: VIM-style scroll (all 6 pages, direct route)",
        "  - NTP: JSON single source of truth for server addresses",
        "  - NTP: server list optimized (14 servers)",
        "  - Hotkeys: full logger + toast feedback",
        "  - VersionInfo.h: unified metadata center (Single Source of Truth)",
        "",
        "  V0.0.3 CHANGES:",
        "  - NTP: measurement-only mode (no system time adjustment)",
        "  - NTP: custom URL support (editable dropdown)",
        "  - NTP: HTTP Date header measurement for HTTP/HTTPS URLs",
        "  - NTP: continuous measurement until user stops",
        "  - NTP: S/X/Q hotkeys (direct keyboard operation)",
        "  - NTP: URL config persistence (auto-save to ini)",
        "  - Version info: build date/time tracking in logs",
        "  - F hotkey removed (async logger auto-flushes)",
        QString(76, '='),
        center("Press any key to return...")
    };
    // V0.0.3B-fix11: 使用 HackMenuView (QTextEdit 纯文本) 而非 TaskTable (QTableWidget)
    // 修复: 消除残留A表表头(No./Cycle/Point等) + TABLE网格线与MAN分隔线重复
    m_displayArea->setHackMenu(manual);
    m_displayArea->showView(DisplayArea::HackMenuView);
    showStatusToast(QStringLiteral("Manual (M)"));
    setFocus();
}
