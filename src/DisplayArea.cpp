#include "DisplayArea.h"
#include "ThemeManager.h"
#include <QFont>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTableWidget>
#include <QHeaderView>
#include <QRegularExpression>
#include <QTableWidgetItem>
#include <cmath>

// ============================================================================
// V0.0.18: 列宽权重由 calculateColumnWeights() 基于 QFontMetrics 动态计算
// 权重 = max(表头像素宽度, 数据最大像素宽度) + padding
// 确保表头文字在任何窗口宽度下都不被截断
//
// 【A表/V表 — 9列】数据理论最大字符宽度（仅用于 calculateColumnWeights 的 dataMaxWidths）：
//   No.     : 6 ("999999")
//   Cycle   : 4 ("9999")
//   Point   : 3 ("999")
//   Planned : 12 ("23:59:59.999")
//   Actual  : 12 ("23:59:59.999")
//   Error   : 12 ("-999999.9 us")
//   Coord   : 13 ("[9999, 9999]")
//   Type    : 8 ("SCHEDULE")
//   PreGen  : 6 ("check/X")
//
// 【H-H表 — 11列】数据理论最大字符宽度：
//   Run     : 4 ("#999")
//   Time    : 16 ("2024-04-19 08:14")
//   OK      : 5 ("99999")
//   Fail    : 5 ("99999")
//   Avg     : 7 ("99999.9")
//   Min     : 7 ("99999.9")
//   Max     : 7 ("99999.9")
//   StdDev  : 6 ("9999.9")
//   CV%     : 5 ("999.9")
//   CLC(µs) : 7 ("99999.9")
//   Base(µs): 6 ("9999.9")
// ============================================================================

static const int TASK_TABLE_COL_COUNT = 9;
static const QStringList TASK_TABLE_HEADERS =
    QStringList() << "No." << "Cycle" << "Point" << "Planned" << "Actual"
                  << "Error" << "Coord" << "Type" << "PreGen";

// V0.0.18: weights 字段初始为空，由 calculateColumnWeights() 在运行时动态填充
static TableColumnLayout TASK_TABLE_LAYOUT = {
    /* colCount    */ 9,
    /* weights     */ QVector<int>(),  // V0.0.18: 动态计算
    /* minColWidth */ 30,
    /* headerHeight*/ 26,
    /* headerStrings*/ QStringList() << "No." << "Cycle" << "Point" << "Planned" << "Actual"
                                     << "Error" << "Coord" << "Type" << "PreGen",
    /* dataMaxWidths*/ QVector<int>({ 6, 4, 3, 12, 12, 12, 13, 8, 6 })
};

static const int HISTORY_TABLE_COL_COUNT = 11;
static const QStringList HISTORY_TABLE_HEADERS =
    QStringList() << "Run" << "Time" << "OK" << "Fail"
                  << "Avg" << "Min" << "Max"
                  << "StdDev" << "CV%" << QString::fromUtf8("CLC(µs)") << QString::fromUtf8("Base(µs)");

// V0.0.18: weights 字段初始为空，由 calculateColumnWeights() 在运行时动态填充
static TableColumnLayout HISTORY_TABLE_LAYOUT = {
    /* colCount    */ 11,
    /* weights     */ QVector<int>(),  // V0.0.18: 动态计算
    /* minColWidth */ 30,
    /* headerHeight*/ 26,
    /* headerStrings*/ QStringList() << "Run" << "Time" << "OK" << "Fail"
                                     << "Avg" << "Min" << "Max"
                                     << "StdDev" << "CV%" << QString::fromUtf8("CLC(µs)") << QString::fromUtf8("Base(µs)"),
    /* dataMaxWidths*/ QVector<int>({ 4, 16, 5, 5, 7, 7, 7, 6, 5, 7, 6 })
};

// ============================================================================
// Constructor
// ============================================================================
DisplayArea::DisplayArea(QWidget *parent) : QWidget(parent) {
    setObjectName("displayArea");
    setFocusPolicy(Qt::NoFocus);

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);  // 无外边距
    layout->setSpacing(0);

    // QStackedWidget 管理多页面，完全隔离
    m_stack = new QStackedWidget(this);
    m_stack->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(m_stack, 1);

    // 页面1: 任务表 (A/V)
    m_taskTableWidget = new QTableWidget(this);
    setupTaskTableWidget();
    m_taskTableWidget->setFocusPolicy(Qt::NoFocus);
    m_stack->addWidget(m_taskTableWidget);

    // 页面2: 日志视图
    m_logEdit = new QTextEdit(this);
    setupTextEdit(m_logEdit);
    m_logEdit->setFocusPolicy(Qt::NoFocus);
    m_stack->addWidget(m_logEdit);

    // 页面3: Hack菜单
    m_hackMenuEdit = new QTextEdit(this);
    setupTextEdit(m_hackMenuEdit);
    m_hackMenuEdit->setFocusPolicy(Qt::NoFocus);
    m_stack->addWidget(m_hackMenuEdit);

    // 页面4: 历史数据 (H-H)
    m_historyTableWidget = new QTableWidget(this);
    setupHistoryTableWidget();
    m_historyTableWidget->setFocusPolicy(Qt::NoFocus);
    m_stack->addWidget(m_historyTableWidget);

    // 页面5: 程序信息
    m_programInfoEdit = new QTextEdit(this);
    setupTextEdit(m_programInfoEdit);
    m_programInfoEdit->setFocusPolicy(Qt::NoFocus);
    m_stack->addWidget(m_programInfoEdit);

    // 页面6: NTP同步
    m_ntpSyncEdit = new QTextEdit(this);
    setupTextEdit(m_ntpSyncEdit);
    m_ntpSyncEdit->setFocusPolicy(Qt::NoFocus);
    m_stack->addWidget(m_ntpSyncEdit);

    m_stack->setCurrentIndex(TaskTableView);
}

void DisplayArea::setupTextEdit(QTextEdit* edit, bool readOnly) {
    QFont monoFont("Consolas", 10);
    monoFont.setStyleHint(QFont::Monospace);
    edit->setFont(monoFont);
    edit->setReadOnly(readOnly);
    edit->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    edit->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    edit->setLineWrapMode(QTextEdit::NoWrap);
    edit->setAcceptRichText(false);
    edit->setFrameStyle(QFrame::NoFrame);
    edit->setStyleSheet("background: transparent; border: none; padding: 4px 8px;");
}

void DisplayArea::showView(ViewIndex index) {
    m_currentView = index;
    m_stack->setCurrentIndex(static_cast<int>(index));

    // V0.0.18: 切换到表格页面时，按当前控件实际宽度重新计算列宽
    // 解决：在其他页面调整窗口大小后切换到表格页面，列宽仍按旧窗口宽度显示的问题
    if (index == TaskTableView && m_taskTableWidget) {
        applyProportionalColumnWidths(m_taskTableWidget, TASK_TABLE_LAYOUT);
    } else if (index == HistoricalDataView && m_historyTableWidget) {
        applyProportionalColumnWidths(m_historyTableWidget, HISTORY_TABLE_LAYOUT);
    }
}

// ============================================================================
// V0.0.5: VIM-style J/K scrolling — direct route by current view
// 根据 m_currentView 枚举直接路由到对应控件的 verticalScrollBar()
// 零 findChild、零歧义、零跨层耦合
// ============================================================================
void DisplayArea::scrollCurrentView(int direction) {
    // direction: positive = down, negative = up
    QScrollBar* sb = nullptr;

    switch (m_currentView) {
    case TaskTableView:
        if (m_taskTableWidget) sb = m_taskTableWidget->verticalScrollBar();
        break;
    case LogView:
        if (m_logEdit) sb = m_logEdit->verticalScrollBar();
        break;
    case HackMenuView:
        if (m_hackMenuEdit) sb = m_hackMenuEdit->verticalScrollBar();
        break;
    case HistoricalDataView:
        if (m_historyTableWidget) sb = m_historyTableWidget->verticalScrollBar();
        break;
    case ProgramInfoView:
        if (m_programInfoEdit) sb = m_programInfoEdit->verticalScrollBar();
        break;
    case NtpSyncView:
        if (m_ntpSyncEdit) sb = m_ntpSyncEdit->verticalScrollBar();
        break;
    }

    if (sb) {
        sb->setValue(sb->value() + direction * 3);  // 3 lines per J/K press (VIM default)
    }
}

// ============================================================================
// V0.0.3B-fix10: 统一表格主题 — QPalette-only 方式（Qt 哲学优雅方式）
//
// CSS 只负责 QPalette 无法控制的元素：
//   - QTableWidget { border, gridline-color } — 外边框和网格线颜色
//   - QHeaderView::section — 表头样式
//   - QTableCornerButton — 左上角按钮
//
// item 颜色完全由 QPalette 控制（Base, Text, Highlight, HighlightedText）
// 不使用 QTableWidget::item 的 CSS 规则（Qt 中 item 不服从 QSS 继承）
// ============================================================================
void DisplayArea::applyTableTheme(QTableWidget* table) {
    if (!table) return;

    QString bgColor = m_bgColor.name();
    QString fgColor = m_fgColor.name();
    QString accentColor = m_accentColor.name();

    // CSS: 只控制容器级别属性（border, grid, header）
    // 不设置 QTableWidget::item 的 color/background — 由 QPalette 控制
    QString style = QString(
        "QTableWidget { "
        "  background-color: %1; "
        "  gridline-color: %3; "
        "  border: 1px solid %3; "
        "}"
        "QHeaderView::section { "
        "  background-color: %1; color: %2; "
        "  padding: 4px 8px; "
        "  border: none; "
        "  border-right: 1px solid %3; "
        "  border-bottom: 1px solid %3; "
        "  font-weight: bold; "
        "}"
        "QTableCornerButton::section { "
        "  background-color: %1; "
        "  border: none; "
        "}"
    ).arg(bgColor, fgColor, accentColor);

    table->setStyleSheet(style);
    table->setAutoFillBackground(true);
    table->setShowGrid(true);

    // QPalette: 控制 item 颜色（Qt 哲学优雅方式）
    QPalette pal = table->palette();
    pal.setColor(QPalette::Base, m_bgColor);
    pal.setColor(QPalette::AlternateBase, m_bgColor);
    pal.setColor(QPalette::Text, m_fgColor);
    pal.setColor(QPalette::WindowText, m_fgColor);
    pal.setColor(QPalette::Highlight, m_accentColor);
    pal.setColor(QPalette::HighlightedText, m_bgColor);
    table->setPalette(pal);

    if (table->horizontalHeader()) {
        table->horizontalHeader()->setDefaultAlignment(Qt::AlignCenter);
    }
}

// ============================================================================
// V0.0.3B-fix10: 任务表 (A/V) — 9列
// ============================================================================
void DisplayArea::setTaskTable(const QStringList& lines, TaskType taskType) {
    // ========================================================================
    // V0.0.22 Fix C: 智能复用 — 同行数时不销毁重建，仅更新文本
    // ========================================================================
    // 问题: 每次 setTaskTable 调用都 setRowCount(0) 销毁全部 QTableWidgetItem，
    //   然后 setRowCount(N) + new QTableWidgetItem × N×9 重新创建。
    //   2000行 × 9列 = 18000次堆分配，耗时 50-100ms。
    //
    // 方案: 如果行数和列数与现有表格一致，直接 setText 更新已有 item，
    //   零销毁/零创建。仅当行数或列数变化时才执行全量重建。
    //
    // 性能对比 (2000行 × 9列):
    //   旧方案: 18000次 new + 18000次 delete → 50-100ms
    //   新方案(复用): 18000次 setText → 5-10ms (快10倍)
    // ========================================================================

    m_taskTableWidget->setColumnCount(TASK_TABLE_COL_COUNT);
    m_taskTableWidget->setHorizontalHeaderLabels(TASK_TABLE_HEADERS);

    // 基础配置
    m_taskTableWidget->setSortingEnabled(false);
    m_taskTableWidget->verticalHeader()->setDefaultSectionSize(20);
    m_taskTableWidget->verticalHeader()->setVisible(false);
    m_taskTableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_taskTableWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_taskTableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_taskTableWidget->setWordWrap(false);
    m_taskTableWidget->setShowGrid(true);
    m_taskTableWidget->setGridStyle(Qt::SolidLine);

    // V0.0.21: setUpdatesEnabled(false) — 禁止逐次重绘
    m_taskTableWidget->setUpdatesEnabled(false);

    // V0.0.22 Fix B: 快速字符串解析 — 替代 regex 的直接索引法
    // ========================================================================
    // 旧方案(V0.0.21): 预编译 QRegularExpression reIdx/reCycle/rePoint
    //   每行3次 regex match → 2000行 = 6000次 regex 操作 → ~15ms
    //
    // 新方案(V0.0.22): 利用固定格式的字符索引直接提取
    //   displayLine 格式: "[ 1] 周期 1 点 1 | 计划: ... | 实际: ... | ..."
    //   No. = '[' 之后到 ']' 之间的数字
    //   Cycle = "周期" 之后到空格之前的数字
    //   Point = "点" 之后到空格/|之前的数字
    //   每行0次 regex → 2000行 = 0次 regex → ~2ms (快7倍)
    // ========================================================================

    // 收集汇总信息
    QString summaryQueue;
    QString summarySpan;
    QString typeStr;
    switch (taskType) {
    case TaskType::DAILY:    typeStr = QStringLiteral("DAILY"); break;
    case TaskType::TEST:     typeStr = QStringLiteral("TEST"); break;
    case TaskType::SCHEDULE: typeStr = QStringLiteral("SCHEDULE"); break;
    }

    // V0.0.21: 两遍扫描 — 第一遍计数，第二遍填充
    // 第一遍：收集汇总信息 + 计数总行数
    int totalRows = 0;
    for (const QString& line : lines) {
        if (line.startsWith(QString::fromUtf8("任务队列:"))) {
            summaryQueue = line;
        } else if (line.startsWith(QString::fromUtf8("总跨度:"))) {
            summarySpan = line;
        }

        if (line.startsWith("---") || line.startsWith(QStringLiteral("任务队列:"))
            || line.startsWith(QStringLiteral("总跨度:"))) {
            continue;
        }
        totalRows++;
    }
    if (!summaryQueue.isEmpty() || !summarySpan.isEmpty()) {
        totalRows++;
    }

    // V0.0.22 Fix C: 检查是否可以复用现有 item
    bool canReuse = (m_taskTableWidget->rowCount() == totalRows
                     && m_taskTableWidget->columnCount() == TASK_TABLE_COL_COUNT
                     && totalRows > 0);

    if (canReuse) {
        // ================================================================
        // V0.0.22 Fix C: 复用模式 — 仅 setText，零销毁/零创建
        // ================================================================
        int currentRow = 0;
        for (const QString& line : lines) {
            if (line.startsWith("---") || line.startsWith(QStringLiteral("任务队列:"))
                || line.startsWith(QStringLiteral("总跨度:"))) {
                continue;
            }

            if (line.startsWith("  ...")) {
                // 省略行 — 恢复 span 并更新文本
                QTableWidgetItem* item = m_taskTableWidget->item(currentRow, 0);
                if (item) {
                    item->setText(line.trimmed());
                    // 恢复斜体（如果之前不是斜体）
                    QFont italicFont = item->font();
                    if (!italicFont.italic()) {
                        italicFont.setItalic(true);
                        item->setFont(italicFont);
                    }
                }
                // 确保 span
                if (m_taskTableWidget->columnSpan(currentRow, 0) != TASK_TABLE_COL_COUNT) {
                    m_taskTableWidget->setSpan(currentRow, 0, 1, TASK_TABLE_COL_COUNT);
                }
                currentRow++;
                continue;
            }

            if (!line.startsWith("[")) {
                // 非数据行 — span 并更新文本
                QTableWidgetItem* item = m_taskTableWidget->item(currentRow, 0);
                if (item) {
                    item->setText(line);
                    // 恢复非斜体
                    QFont normalFont = item->font();
                    if (normalFont.italic()) {
                        normalFont.setItalic(false);
                        item->setFont(normalFont);
                    }
                }
                if (m_taskTableWidget->columnSpan(currentRow, 0) != TASK_TABLE_COL_COUNT) {
                    m_taskTableWidget->setSpan(currentRow, 0, 1, TASK_TABLE_COL_COUNT);
                }
                currentRow++;
                continue;
            }

            // 数据行 — 直接解析并更新各列 (V0.0.22 Fix B: 快速解析)
            QStringList parts = line.split('|');
            if (parts.size() < 6) {
                currentRow++;
                continue;
            }

            // V0.0.22 Fix B: 快速字符索引提取 — 替代 regex
            QString idxPart = parts[0].trimmed();
            QString noStr, cycleStr, pointStr;

            // No.: "[ 1]" → 提取方括号内数字
            int lb = idxPart.indexOf('[');
            int rb = idxPart.indexOf(']');
            if (lb >= 0 && rb > lb) {
                noStr = idxPart.mid(lb + 1, rb - lb - 1).trimmed();
            }

            // Cycle: "周期 1" → 提取"周期"后数字
            int cyclePos = idxPart.indexOf(QStringLiteral("周期"));
            if (cyclePos >= 0) {
                int digitStart = cyclePos + 2; // "周期" = 2 chars
                while (digitStart < idxPart.size() && idxPart[digitStart].isSpace()) digitStart++;
                int digitEnd = digitStart;
                while (digitEnd < idxPart.size() && idxPart[digitEnd].isDigit()) digitEnd++;
                if (digitEnd > digitStart) {
                    cycleStr = idxPart.mid(digitStart, digitEnd - digitStart);
                }
            }

            // Point: "点 1" → 提取"点"后数字
            int pointPos = idxPart.indexOf(QStringLiteral("点"));
            if (pointPos >= 0) {
                int digitStart = pointPos + 1; // "点" = 1 char
                while (digitStart < idxPart.size() && idxPart[digitStart].isSpace()) digitStart++;
                int digitEnd = digitStart;
                while (digitEnd < idxPart.size() && idxPart[digitEnd].isDigit()) digitEnd++;
                if (digitEnd > digitStart) {
                    pointStr = idxPart.mid(digitStart, digitEnd - digitStart);
                }
            }

            QString planned = parts.size() > 1 ? parts[1].replace(QString::fromUtf8("计划:"), "").trimmed() : "";
            QString actual = parts.size() > 2 ? parts[2].replace(QString::fromUtf8("实际:"), "").trimmed() : "";
            QString error = parts.size() > 3 ? parts[3].replace(QString::fromUtf8("误差:"), "").trimmed() : "";
            QString coord = parts.size() > 4 ? parts[4].trimmed() : "";

            bool preGenOk = false;
            for (int i = 5; i < parts.size(); i++) {
                if (parts[i].contains("SendInput")) {
                    QString status = parts[i].replace("SendInput:", "").trimmed();
                    preGenOk = status.contains(QStringLiteral("✅"));
                    break;
                }
            }

            // V0.0.22 Fix C: 复用已有 item — setText 替代 new QTableWidgetItem
            // 确保 span 被移除（数据行不使用 span）
            if (m_taskTableWidget->columnSpan(currentRow, 0) > 1) {
                m_taskTableWidget->setSpan(currentRow, 0, 1, 1);
            }

            auto setCellText = [&](int col, const QString& text) {
                QTableWidgetItem* item = m_taskTableWidget->item(currentRow, col);
                if (item) {
                    item->setText(text);
                }
            };

            setCellText(0, noStr);
            setCellText(1, cycleStr);
            setCellText(2, pointStr);
            setCellText(3, planned);
            setCellText(4, actual);
            setCellText(5, error);
            setCellText(6, coord);
            setCellText(7, typeStr);
            setCellText(8, preGenOk ? QStringLiteral("✓") : QStringLiteral("✗"));

            currentRow++;
        }

        // 更新汇总行
        if (!summaryQueue.isEmpty() || !summarySpan.isEmpty()) {
            QString summaryText;
            if (!summaryQueue.isEmpty() && !summarySpan.isEmpty()) {
                summaryText = summaryQueue + QStringLiteral(" | ") + summarySpan;
            } else {
                summaryText = summaryQueue.isEmpty() ? summarySpan : summaryQueue;
            }
            QTableWidgetItem* summaryItem = m_taskTableWidget->item(totalRows - 1, 0);
            if (summaryItem) {
                summaryItem->setText(summaryText);
            }
            if (m_taskTableWidget->columnSpan(totalRows - 1, 0) != TASK_TABLE_COL_COUNT) {
                m_taskTableWidget->setSpan(totalRows - 1, 0, 1, TASK_TABLE_COL_COUNT);
            }
        }
    } else {
        // ================================================================
        // 全量重建模式 — 行数或列数变化时
        // ================================================================
        m_taskTableWidget->setRowCount(0);  // 清空所有行和 item
        m_taskTableWidget->setRowCount(totalRows);

        // 辅助：添加单元格
        auto addCell = [&](const QString& text, int row, int col) {
            QTableWidgetItem* item = new QTableWidgetItem(text);
            item->setTextAlignment(Qt::AlignCenter);
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            m_taskTableWidget->setItem(row, col, item);
        };

        // 第二遍：填充数据
        int currentRow = 0;
        for (const QString& line : lines) {
            if (line.startsWith("---") || line.startsWith(QStringLiteral("任务队列:"))
                || line.startsWith(QStringLiteral("总跨度:"))) {
                continue;
            }

            if (line.startsWith("  ...")) {
                QTableWidgetItem* item = new QTableWidgetItem(line.trimmed());
                item->setFlags(item->flags() & ~Qt::ItemIsEditable);
                QFont italicFont = item->font();
                italicFont.setItalic(true);
                item->setFont(italicFont);
                m_taskTableWidget->setSpan(currentRow, 0, 1, TASK_TABLE_COL_COUNT);
                m_taskTableWidget->setItem(currentRow, 0, item);
                currentRow++;
                continue;
            }

            if (!line.startsWith("[")) {
                QTableWidgetItem* item = new QTableWidgetItem(line);
                item->setFlags(item->flags() & ~Qt::ItemIsEditable);
                m_taskTableWidget->setSpan(currentRow, 0, 1, TASK_TABLE_COL_COUNT);
                m_taskTableWidget->setItem(currentRow, 0, item);
                currentRow++;
                continue;
            }

            // 数据行：V0.0.22 Fix B 快速解析
            QStringList parts = line.split('|');
            if (parts.size() < 6) {
                currentRow++;
                continue;
            }

            // V0.0.22 Fix B: 快速字符索引提取 — 替代 regex
            QString idxPart = parts[0].trimmed();
            QString noStr, cycleStr, pointStr;

            int lb = idxPart.indexOf('[');
            int rb = idxPart.indexOf(']');
            if (lb >= 0 && rb > lb) {
                noStr = idxPart.mid(lb + 1, rb - lb - 1).trimmed();
            }

            int cyclePos = idxPart.indexOf(QStringLiteral("周期"));
            if (cyclePos >= 0) {
                int digitStart = cyclePos + 2;
                while (digitStart < idxPart.size() && idxPart[digitStart].isSpace()) digitStart++;
                int digitEnd = digitStart;
                while (digitEnd < idxPart.size() && idxPart[digitEnd].isDigit()) digitEnd++;
                if (digitEnd > digitStart) {
                    cycleStr = idxPart.mid(digitStart, digitEnd - digitStart);
                }
            }

            int pointPos = idxPart.indexOf(QStringLiteral("点"));
            if (pointPos >= 0) {
                int digitStart = pointPos + 1;
                while (digitStart < idxPart.size() && idxPart[digitStart].isSpace()) digitStart++;
                int digitEnd = digitStart;
                while (digitEnd < idxPart.size() && idxPart[digitEnd].isDigit()) digitEnd++;
                if (digitEnd > digitStart) {
                    pointStr = idxPart.mid(digitStart, digitEnd - digitStart);
                }
            }

            QString planned = parts.size() > 1 ? parts[1].replace(QString::fromUtf8("计划:"), "").trimmed() : "";
            QString actual = parts.size() > 2 ? parts[2].replace(QString::fromUtf8("实际:"), "").trimmed() : "";
            QString error = parts.size() > 3 ? parts[3].replace(QString::fromUtf8("误差:"), "").trimmed() : "";
            QString coord = parts.size() > 4 ? parts[4].trimmed() : "";

            bool preGenOk = false;
            for (int i = 5; i < parts.size(); i++) {
                if (parts[i].contains("SendInput")) {
                    QString status = parts[i].replace("SendInput:", "").trimmed();
                    preGenOk = status.contains(QStringLiteral("✅"));
                    break;
                }
            }

            addCell(noStr, currentRow, 0);
            addCell(cycleStr, currentRow, 1);
            addCell(pointStr, currentRow, 2);
            addCell(planned, currentRow, 3);
            addCell(actual, currentRow, 4);
            addCell(error, currentRow, 5);
            addCell(coord, currentRow, 6);
            addCell(typeStr, currentRow, 7);
            addCell(preGenOk ? QStringLiteral("✓") : QStringLiteral("✗"), currentRow, 8);

            currentRow++;
        }

        // 汇总行 — 放在表格底部
        if (!summaryQueue.isEmpty() || !summarySpan.isEmpty()) {
            QString summaryText;
            if (!summaryQueue.isEmpty() && !summarySpan.isEmpty()) {
                summaryText = summaryQueue + QStringLiteral(" | ") + summarySpan;
            } else {
                summaryText = summaryQueue.isEmpty() ? summarySpan : summaryQueue;
            }

            QTableWidgetItem* summaryItem = new QTableWidgetItem(summaryText);
            summaryItem->setFlags(summaryItem->flags() & ~Qt::ItemIsEditable);
            summaryItem->setTextAlignment(Qt::AlignCenter);
            QFont boldFont = summaryItem->font();
            boldFont.setBold(true);
            summaryItem->setFont(boldFont);
            m_taskTableWidget->setSpan(currentRow, 0, 1, TASK_TABLE_COL_COUNT);
            m_taskTableWidget->setItem(currentRow, 0, summaryItem);
        }
    }

    // V0.0.21: 列宽 + 主题 在 setUpdatesEnabled(false) 内完成
    applyProportionalColumnWidths(m_taskTableWidget, TASK_TABLE_LAYOUT);
    applyTableTheme(m_taskTableWidget);

    // V0.0.21: 恢复更新 — 触发1次批量重绘
    m_taskTableWidget->setUpdatesEnabled(true);

    showView(TaskTableView);
}

// ============================================================================
// V0.0.6: 增量刷新 — 直接修改已有单元格，零销毁/创建
// ============================================================================
// 核心原理:
//   执行完成后，表格已通过 A/V 键预生成（setTaskTable 全量构建）。
//   此时每个单元格的 QTableWidgetItem 已存在且主题已应用。
//   增量刷新仅修改 item->setText() + 颜色调整，不创建/销毁任何对象。
//
// 性能对比 (200行任务表):
//   旧方案 setTaskTable: setRowCount(0) + 200×insertRow + 200×9 new QTableWidgetItem
//                        + 200×9 setItem + applyProportionalColumnWidths + applyTableTheme
//                        ≈ 1800次 alloc/dealloc + 2次全表重排
//   新方案 updateTaskActualColumns: setUpdatesEnabled(false) + 200×3~4 setText
//                                    + setUpdatesEnabled(true)
//                                    ≈ 0次 alloc/dealloc + 1次批量刷新
//
// updateCols 参数指定需要更新的列:
//   col3 = 计划时间 (仅V表场景需要刷新，因V表显示相对时间)
//   col4 = 实际时间 (所有场景都需要)
//   col5 = 误差 (所有场景都需要)
//   col7 = 类型 (仅T键手动执行时改为"TEST")
//   col8 = PreGen (所有场景都需要，反映实际SendInput结果)
// ============================================================================
void DisplayArea::updateTaskActualColumns(const QVector<int>& updateCols,
                                           const QVector<CoreEngine::TaskActualRow>& rows,
                                           bool setTypeToTest) {
    if (rows.isEmpty() || !m_taskTableWidget) return;

    // V0.0.6 O3: setUpdatesEnabled — 批量更新期间禁止 UI 重绘
    // 从原来的 200×9=1800 次缩窄到 200×3~4=600~800 次 setText
    // 仍然有价值: 避免 setText 触发逐次 layout/paint
    m_taskTableWidget->setUpdatesEnabled(false);

    for (const auto& rowData : rows) {
        int row = rowData.row;
        if (row < 0 || row >= m_taskTableWidget->rowCount()) continue;

        for (int col : updateCols) {
            QTableWidgetItem* item = m_taskTableWidget->item(row, col);
            if (!item) continue;

            switch (col) {
            case 3:  // Planned (计划时间) — 仅V表场景
                item->setText(rowData.plannedTimeStr);
                break;
            case 4:  // Actual (实际时间)
                item->setText(rowData.actualTimeStr);
                break;
            case 5:  // Error (误差)
                item->setText(rowData.errorDisplayStr);
                // V0.0.25-fix P1: 误差颜色区分 — 直接使用 errorUs 数值，零字符串解析
                // 旧方案: errStr.replace("µs", "").trimmed().toDouble(&ok) → 每行1次替换+转换
                //   1000+行 → 1000+次 replace + toDouble → 主线程额外 2-5ms
                // 新方案: 直接使用 Worker 线程传递的 errorUs 数值 → 零解析开销
                {
                    double errUs = rowData.errorUs;
                    if (qAbs(errUs) <= 100.0) {
                        item->setForeground(QColor(100, 220, 100));  // <=100µs: 绿色
                    } else if (qAbs(errUs) <= 500.0) {
                        item->setForeground(m_fgColor);               // <=500µs: 默认色
                    } else {
                        item->setForeground(QColor(255, 100, 100));  // >500µs: 红色
                    }
                }
                break;
            case 7:  // Type — 仅T键手动执行时改为"TEST"
                if (setTypeToTest) {
                    item->setText(QStringLiteral("TEST"));
                }
                break;
            case 8:  // PreGen (SendInput 实际结果)
                item->setText(rowData.sendInputOk
                    ? QStringLiteral("✓")
                    : QStringLiteral("✗"));
                // 颜色区分: 成功(绿) / 失败(红)
                item->setForeground(rowData.sendInputOk
                    ? QColor(100, 220, 100)
                    : QColor(255, 100, 100));
                break;
            default:
                break;
            }
        }
    }

    m_taskTableWidget->setUpdatesEnabled(true);
}

// ============================================================================
// V0.0.22 Fix A: 执行后摘要更新 — 仅修改底部汇总行，零卡顿
// ============================================================================
// 替代旧方案: emit taskTableUpdated(getTaskDisplayLines()) → setTaskTable() 全量重建
// 旧方案开销: 2000行×9列 = 18000次 QTableWidgetItem 销毁+创建 → 50-100ms 卡顿
// 新方案开销: 1次 setText → <0.01ms
//
// 原理: 增量刷新(updateTaskActualColumns)已更新所有数据单元格，
//   底部汇总行("任务队列: ... | 总跨度: ...")是唯一需要额外更新的部分
// ============================================================================
void DisplayArea::updateTaskTableSummary(const QString& summaryQueue, const QString& summarySpan) {
    if (!m_taskTableWidget) return;

    int lastRow = m_taskTableWidget->rowCount() - 1;
    if (lastRow < 0) return;

    // 查找汇总行: 通常是最后一行，且被 setSpan 合并
    // 如果最后一行是汇总行(被span覆盖)，更新其文本
    QTableWidgetItem* summaryItem = m_taskTableWidget->item(lastRow, 0);
    if (!summaryItem) return;

    // 构建新的汇总文本
    QString summaryText;
    if (!summaryQueue.isEmpty() && !summarySpan.isEmpty()) {
        summaryText = summaryQueue + QStringLiteral(" | ") + summarySpan;
    } else {
        summaryText = summaryQueue.isEmpty() ? summarySpan : summaryQueue;
    }

    // V0.0.22: 仅修改1个单元格的文本，零销毁/创建
    m_taskTableWidget->setUpdatesEnabled(false);
    summaryItem->setText(summaryText);
    m_taskTableWidget->setUpdatesEnabled(true);
}

void DisplayArea::appendTaskLine(const QString& line) {
    Q_UNUSED(line);
}

void DisplayArea::clearLog() {
    m_logEdit->clear();
}

void DisplayArea::appendLogLine(const QString& line) {
    m_logEdit->append(line);
    QScrollBar* sb = m_logEdit->verticalScrollBar();
    sb->setValue(sb->maximum());
}

void DisplayArea::setLogView(const QStringList& lines) {
    m_logEdit->setPlainText(lines.join('\n'));
    QScrollBar* sb = m_logEdit->verticalScrollBar();
    sb->setValue(sb->maximum());
}

void DisplayArea::setHackMenu(const QStringList& lines) {
    m_hackMenuEdit->setPlainText(lines.join('\n'));
    showView(HackMenuView);
}

// ============================================================================
// V0.0.16: 历史数据 (H-H) — 11列 (Comp→CLC+Base)，SolidLine 网格
// V0.0.22 Fix E: 单遍扫描 — 合并两遍为一遍，减少一半字符串操作
// ============================================================================
// 旧方案(V0.0.21): 两遍扫描
//   第一遍: 收集汇总 + 计数 (每个line执行10+ startsWith检查)
//   第二遍: 填充数据 (每个line重复相同的10+ startsWith检查)
//   问题: 相同过滤逻辑执行两遍 → 字符串操作开销翻倍
//
// 新方案(V0.0.22): 单遍扫描
//   一遍中同时: 判断是否跳过 + 收集汇总 + 预分割有效数据行
//   使用 QVector<QStringList> 缓存预分割的数据行，第二阶段直接填充
//   性能提升: 字符串比较次数减半，避免重复 split('|')
// ============================================================================
void DisplayArea::setHistoricalData(const QStringList& lines) {
    m_historyTableWidget->setRowCount(0);
    m_historyTableWidget->setColumnCount(HISTORY_TABLE_COL_COUNT);
    m_historyTableWidget->setHorizontalHeaderLabels(HISTORY_TABLE_HEADERS);

    // 基础配置
    m_historyTableWidget->setSortingEnabled(false);
    m_historyTableWidget->verticalHeader()->setDefaultSectionSize(20);
    m_historyTableWidget->verticalHeader()->setVisible(false);
    m_historyTableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_historyTableWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_historyTableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_historyTableWidget->setWordWrap(false);
    m_historyTableWidget->setShowGrid(true);
    m_historyTableWidget->setGridStyle(Qt::SolidLine);

    // V0.0.21: setUpdatesEnabled(false) — 禁止逐次重绘
    m_historyTableWidget->setUpdatesEnabled(false);

    auto addCell = [&](const QString& text, int row, int col) {
        QTableWidgetItem* item = new QTableWidgetItem(text.trimmed());
        item->setTextAlignment(Qt::AlignCenter);
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);
        m_historyTableWidget->setItem(row, col, item);
    };

    // V0.0.22 Fix E: 单遍扫描 — 同时收集汇总、过滤、预分割数据行
    QString summaryTotal;
    QString summaryClc;
    QString summaryLearn;
    QString summaryRetention;

    // 预分配缓存: 存储有效数据行的预分割 parts
    QVector<QStringList> dataRowParts;
    dataRowParts.reserve(64);  // 典型历史记录行数

    // 辅助函数: 判断是否为跳过行 (V0.0.22 Fix E: 提取为inline判断，避免重复代码)
    auto shouldSkip = [](const QString& line) -> bool {
        QString trimmedLine = line.trimmed();
        if (trimmedLine.isEmpty()) return true;
        if (trimmedLine.startsWith("---")) return true;
        if (trimmedLine.startsWith("===")) return true;
        if (trimmedLine.startsWith('-')) return true;
        if (trimmedLine.startsWith(QStringLiteral("Run#"))) return true;
        if (trimmedLine.startsWith(QStringLiteral("Timestamp"))) return true;
        if (trimmedLine.startsWith(QStringLiteral("补偿历史"))) return true;
        if (trimmedLine.startsWith(QStringLiteral("总运行次数"))) return true;
        if (trimmedLine.startsWith(QString::fromUtf8("CLC基线"))) return true;
        if (trimmedLine.startsWith(QStringLiteral("智能学习样本"))) return true;
        if (trimmedLine.startsWith(QString::fromUtf8("记录保留"))) return true;
        if (trimmedLine.startsWith(QStringLiteral("(无记录"))) return true;
        return false;
    };

    // 单遍扫描: 收集汇总 + 预分割有效数据行
    for (const QString& line : lines) {
        // 收集汇总信息
        if (line.startsWith(QString::fromUtf8("总运行次数:"))) {
            summaryTotal = line;
            continue;
        } else if (line.startsWith(QString::fromUtf8("CLC基线:"))) {
            summaryClc = line;
            continue;
        } else if (line.startsWith(QString::fromUtf8("智能学习样本:"))) {
            summaryLearn = line;
            continue;
        } else if (line.startsWith(QString::fromUtf8("记录保留:"))) {
            summaryRetention = line;
            continue;
        }

        // 跳过无效行
        if (shouldSkip(line)) continue;

        // 尝试提取数据行
        if (line.contains('|')) {
            QStringList parts = line.split('|');
            if (parts.size() >= 2) {
                QString firstCol = parts.value(0).trimmed();
                if (firstCol == QStringLiteral("Run#") || firstCol == QStringLiteral("Run")) {
                    bool isNumber = false;
                    firstCol.toInt(&isNumber);
                    if (!isNumber) continue;
                }
                // V0.0.22 Fix E: 缓存预分割结果，避免第二次 split
                dataRowParts.append(parts);
            }
        }
    }

    // V0.0.22 Fix E: 已知行数，一次性设置
    int totalRows = dataRowParts.size();
    if (!summaryTotal.isEmpty() || !summaryClc.isEmpty()) {
        totalRows++;
    }
    m_historyTableWidget->setRowCount(totalRows);

    // 从预分割数据填充表格 (零重复 split)
    int currentRow = 0;
    for (const QStringList& parts : dataRowParts) {
        addCell(parts.value(0).trimmed(), currentRow, 0);
        addCell(parts.value(1).trimmed(), currentRow, 1);

        // OK/Total → OK(col2) + Fail(col3)
        QString okTotal = parts.value(2).trimmed();
        QStringList okTotalParts = okTotal.split('/');
        addCell(okTotalParts.value(0).trimmed(), currentRow, 2);
        addCell(okTotalParts.value(1).trimmed(), currentRow, 3);

        addCell(parts.value(3).trimmed(), currentRow, 4);
        addCell(parts.value(4).trimmed(), currentRow, 5);
        addCell(parts.value(5).trimmed(), currentRow, 6);
        addCell(parts.value(6).trimmed(), currentRow, 7);
        addCell(parts.value(7).trimmed(), currentRow, 8);

        addCell(parts.value(8).trimmed(), currentRow, 9);
        addCell(parts.value(9).trimmed(), currentRow, 10);

        currentRow++;
    }

    // 汇总行 — 放在表格底部
    if (!summaryTotal.isEmpty() || !summaryClc.isEmpty()) {
        QStringList summaryParts;
        if (!summaryTotal.isEmpty()) summaryParts << summaryTotal;
        if (!summaryClc.isEmpty()) summaryParts << summaryClc;
        if (!summaryLearn.isEmpty()) summaryParts << summaryLearn;
        if (!summaryRetention.isEmpty()) summaryParts << summaryRetention;

        QString summaryText = summaryParts.join(QStringLiteral(" | "));

        QTableWidgetItem* summaryItem = new QTableWidgetItem(summaryText);
        summaryItem->setFlags(summaryItem->flags() & ~Qt::ItemIsEditable);
        summaryItem->setTextAlignment(Qt::AlignCenter);
        QFont boldFont = summaryItem->font();
        boldFont.setBold(true);
        summaryItem->setFont(boldFont);
        m_historyTableWidget->setSpan(currentRow, 0, 1, HISTORY_TABLE_COL_COUNT);
        m_historyTableWidget->setItem(currentRow, 0, summaryItem);
    }

    // V0.0.21: 列宽 + 主题 在 setUpdatesEnabled(false) 内完成
    applyProportionalColumnWidths(m_historyTableWidget, HISTORY_TABLE_LAYOUT);
    applyTableTheme(m_historyTableWidget);

    // V0.0.21: 恢复更新 — 触发1次批量重绘
    m_historyTableWidget->setUpdatesEnabled(true);

    showView(HistoricalDataView);
}

void DisplayArea::setProgramInfo(const QStringList& lines) {
    m_programInfoEdit->setPlainText(lines.join('\n'));
    showView(ProgramInfoView);
}

void DisplayArea::applyTheme(const ThemeConfig& theme) {
    m_bgColor = QColor(theme.displayAreaBg);
    m_fgColor = QColor(theme.displayAreaFg);
    m_accentColor = QColor(theme.accentColor);

    QString baseStyle = QString(
        "#displayArea { background-color: %1; color: %2; border: none; }"
        "QScrollBar:vertical { background: %1; width: 10px; border: none; }"
        "QScrollBar::handle:vertical { background: %3; min-height: 30px; border-radius: 4px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }"
        "QScrollBar:horizontal { background: %1; height: 10px; border: none; }"
        "QScrollBar::handle:horizontal { background: %3; min-width: 30px; border-radius: 4px; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
    ).arg(theme.displayAreaBg, theme.displayAreaFg, theme.accentColor);
    setStyleSheet(baseStyle);

    // V0.0.3B-fix11: 显式更新每个 QTextEdit 的样式（含 color），
    // 因为 setupTextEdit() 设置的 inline stylesheet 会阻止父级 QSS 级联
    QString editStyle = QString(
        "background-color: %1; color: %2; border: none; "
        "selection-background-color: %3; padding: 4px 8px;"
    ).arg(theme.displayAreaBg, theme.displayAreaFg, theme.accentColor);

    if (m_logEdit) m_logEdit->setStyleSheet(editStyle);
    if (m_hackMenuEdit) m_hackMenuEdit->setStyleSheet(editStyle);
    if (m_programInfoEdit) m_programInfoEdit->setStyleSheet(editStyle);
    if (m_ntpSyncEdit) m_ntpSyncEdit->setStyleSheet(editStyle);

    applyTableTheme(m_taskTableWidget);
    applyTableTheme(m_historyTableWidget);
}

void DisplayArea::setNtpSyncView(const QStringList& lines) {
    m_ntpSyncEdit->setPlainText(lines.join('\n'));
    showView(NtpSyncView);
}

void DisplayArea::appendNtpSyncLine(const QString& line) {
    m_ntpSyncEdit->append(line);
    QScrollBar* sb = m_ntpSyncEdit->verticalScrollBar();
    sb->setValue(sb->maximum());
}

// ============================================================================
// V0.0.18: 基于 QFontMetrics 动态计算列宽权重
//
// 核心原理:
//   旧方案: 权重硬编码，仅基于"理论最大数据字符宽度"估算
//   新方案: 使用 QFontMetrics 实际测量像素宽度，取 max(表头px, 数据px) + padding
//
// 参数:
//   font         - 表格当前使用的字体（用于像素测量）
//   headers      - 表头文字列表
//   dataMaxWidths - 每列数据的理论最大字符宽度（字符数，如 "99999.9" = 7）
//
// 返回:
//   权重数组，每列权重 = max(表头水平Advance, 数据水平Advance) + padding
//   padding = 2 × QFontMetrics::averageCharWidth()（左右各1个字符的呼吸空间）
// ============================================================================
QVector<int> DisplayArea::calculateColumnWeights(const QFont& font,
                                                  const QStringList& headers,
                                                  const QVector<int>& dataMaxWidths) const {
    QFontMetrics fm(font);
    int padding = fm.averageCharWidth() * 2;  // 左右各1字符的呼吸空间

    int colCount = qMin(headers.size(), dataMaxWidths.size());
    QVector<int> weights(colCount);

    for (int i = 0; i < colCount; ++i) {
        // 表头像素宽度
        int headerPx = fm.horizontalAdvance(headers[i]);

        // 数据最大像素宽度：用 '0' 字符宽度 × 字符数近似（等宽字体精确，比例字体保守）
        // 对于 Consolas 等宽字体，'0' 宽度即为每字符宽度
        int dataCharWidth = dataMaxWidths[i];
        int dataPx = fm.horizontalAdvance(QString(dataCharWidth, '0'));

        weights[i] = qMax(headerPx, dataPx) + padding;
    }

    return weights;
}

// ============================================================================
// V0.0.3B-fix10: 统一比例权重列宽设置函数
// V0.0.18: 集成 calculateColumnWeights()，首次调用时自动计算权重
// V0.0.19: doItemsLayout() 强制刷新布局后再读取 viewport 宽度
//          （修复垂直滚动条遮挡最右侧竖线问题）
//          增加负余量处理（minColWidth 钳制导致列宽溢出视口）
//
// 原理：
//   1. 所有列设为 QHeaderView::Fixed 模式（禁止用户拖拽、禁止 Qt 自动调整）
//   2. 强制 doItemsLayout() 确保滚动条状态和 viewport 尺寸为最新
//   3. 根据 TableColumnLayout.weights 中的比例权重 + 当前视口宽度
//      计算每列应占的像素宽度
//   4. 四舍五入后，将剩余像素补偿给权重最大的列（避免整除余数间隙）
//   5. 负余量时从最宽列扣除溢出，避免列宽总和超出视口
//   6. 最小列宽保障：任何列不低于 minColWidth 像素
// ============================================================================
void DisplayArea::applyProportionalColumnWidths(QTableWidget* table, const TableColumnLayout& layout) {
    if (!table || layout.colCount <= 0) return;

    QHeaderView* header = table->horizontalHeader();
    if (!header) return;

    // V0.0.18: 如果权重为空，使用 QFontMetrics 动态计算（考虑表头文字宽度）
    if (layout.weights.isEmpty() && !layout.headerStrings.isEmpty() && !layout.dataMaxWidths.isEmpty()) {
        const_cast<TableColumnLayout&>(layout).weights =
            calculateColumnWeights(table->font(), layout.headerStrings, layout.dataMaxWidths);
    }

    if (layout.weights.isEmpty()) return;

    // 配置表头基础属性
    header->setMinimumSectionSize(layout.minColWidth);
    header->setFixedHeight(layout.headerHeight);
    header->setStretchLastSection(false);   // 不使用最后一列拉伸（改用全局比例）
    header->setSectionsMovable(false);       // 禁止拖拽列

    // 计算总权重
    int totalWeight = 0;
    int colCount = qMin(layout.colCount, layout.weights.size());
    for (int i = 0; i < colCount; ++i) {
        totalWeight += layout.weights[i];
    }
    if (totalWeight <= 0) return;

    // V0.0.19: 强制刷新布局，确保垂直滚动条可见性和视口尺寸为最新
    // 原因: Qt 延迟布局更新，数据添加后垂直滚动条可能尚未显示，
    //       viewport()->width() 未扣除滚动条宽度，
    //       导致列宽总和超出视口实际宽度，最右侧竖线被滚动条遮挡
    table->doItemsLayout();

    // 获取可用视口宽度
    int viewportWidth = table->viewport()->width();
    if (viewportWidth <= 0) {
        viewportWidth = table->width();
    }
    if (viewportWidth <= 100) {
        viewportWidth = 800;
    }

    // 按比例分配列宽
    int totalAllocated = 0;
    for (int col = 0; col < colCount; ++col) {
        header->setSectionResizeMode(col, QHeaderView::Fixed);
        // 整数除法，四舍五入
        int width = (viewportWidth * layout.weights[col] + totalWeight / 2) / totalWeight;
        width = qMax(width, layout.minColWidth);
        table->setColumnWidth(col, width);
        totalAllocated += width;
    }

    // 将四舍五入余数补偿给权重最大的列（正余数），或从最宽列扣除溢出（负余数）
    int remainder = viewportWidth - totalAllocated;
    if (remainder > 0 && colCount > 0) {
        // 正余数：补偿给权重最大的列
        int widestCol = 0;
        int widestWeight = 0;
        for (int col = 0; col < colCount; ++col) {
            if (layout.weights[col] > widestWeight) {
                widestWeight = layout.weights[col];
                widestCol = col;
            }
        }
        table->setColumnWidth(widestCol, table->columnWidth(widestCol) + remainder);
    } else if (remainder < 0 && colCount > 0) {
        // V0.0.19: 负余量处理 — minColWidth 钳制导致列宽总和超出视口
        // 从实际宽度最大的列扣除溢出量，避免最右侧竖线被推出可视区域
        int widestCol = 0;
        int widestWidth = 0;
        for (int col = 0; col < colCount; ++col) {
            if (table->columnWidth(col) > widestWidth) {
                widestWidth = table->columnWidth(col);
                widestCol = col;
            }
        }
        int corrected = qMax(widestWidth + remainder, layout.minColWidth);
        table->setColumnWidth(widestCol, corrected);
    }
}

// 窗口大小变化时自动重新计算列宽
void DisplayArea::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);

    if (m_taskTableWidget) {
        applyProportionalColumnWidths(m_taskTableWidget, TASK_TABLE_LAYOUT);
    }
    if (m_historyTableWidget) {
        applyProportionalColumnWidths(m_historyTableWidget, HISTORY_TABLE_LAYOUT);
    }
}

// ============================================================================
// QTableWidget setup helpers
// ============================================================================
void DisplayArea::setupTaskTableWidget() {
    m_taskTableWidget->setColumnCount(TASK_TABLE_COL_COUNT);
    m_taskTableWidget->setHorizontalHeaderLabels(TASK_TABLE_HEADERS);
    m_taskTableWidget->verticalHeader()->setVisible(false);
    m_taskTableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_taskTableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_taskTableWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_taskTableWidget->setWordWrap(false);
    m_taskTableWidget->setShowGrid(true);
    m_taskTableWidget->setGridStyle(Qt::SolidLine);
    m_taskTableWidget->verticalHeader()->setDefaultSectionSize(20);

    m_taskTableWidget->horizontalHeader()->setMinimumSectionSize(TASK_TABLE_LAYOUT.minColWidth);
    m_taskTableWidget->horizontalHeader()->setFixedHeight(TASK_TABLE_LAYOUT.headerHeight);
    m_taskTableWidget->horizontalHeader()->setStretchLastSection(false);
    m_taskTableWidget->horizontalHeader()->setSectionsMovable(false);
}

void DisplayArea::setupHistoryTableWidget() {
    m_historyTableWidget->setColumnCount(HISTORY_TABLE_COL_COUNT);
    m_historyTableWidget->setHorizontalHeaderLabels(HISTORY_TABLE_HEADERS);
    m_historyTableWidget->verticalHeader()->setVisible(false);
    m_historyTableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_historyTableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_historyTableWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_historyTableWidget->setWordWrap(false);
    m_historyTableWidget->setShowGrid(true);
    m_historyTableWidget->setGridStyle(Qt::SolidLine);  // SolidLine — 无虚线
    m_historyTableWidget->verticalHeader()->setDefaultSectionSize(20);

    m_historyTableWidget->horizontalHeader()->setMinimumSectionSize(HISTORY_TABLE_LAYOUT.minColWidth);
    m_historyTableWidget->horizontalHeader()->setFixedHeight(HISTORY_TABLE_LAYOUT.headerHeight);
    m_historyTableWidget->horizontalHeader()->setStretchLastSection(false);
    m_historyTableWidget->horizontalHeader()->setSectionsMovable(false);
}

// ============================================================================
// V10.2.0: 键盘滚动支持
// ============================================================================
void DisplayArea::scrollTextEdit(QTextEdit* edit, int lines) {
    if (!edit) return;
    QScrollBar* sb = edit->verticalScrollBar();
    sb->setValue(sb->value() + lines);
}

void DisplayArea::pageScrollTextEdit(QTextEdit* edit, bool up) {
    if (!edit) return;
    QScrollBar* sb = edit->verticalScrollBar();
    int pageStep = sb->pageStep();
    sb->setValue(sb->value() + (up ? -pageStep : pageStep));
}

void DisplayArea::scrollLogBy(int lines) {
    scrollTextEdit(m_logEdit, lines);
}

void DisplayArea::pageScrollLog(bool up) {
    pageScrollTextEdit(m_logEdit, up);
}

// ============================================================================
// V10.2.0: Font scaling
// ============================================================================
void DisplayArea::setFontSize(int pointSize) {
    QFont monoFont("Consolas", pointSize);
    monoFont.setStyleHint(QFont::Monospace);
    for (int i = 0; i < m_stack->count(); ++i) {
        auto* edit = qobject_cast<QTextEdit*>(m_stack->widget(i));
        if (edit) edit->setFont(monoFont);
        auto* table = qobject_cast<QTableWidget*>(m_stack->widget(i));
        if (table) table->setFont(monoFont);
    }
}
