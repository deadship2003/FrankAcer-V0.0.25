#ifndef DISPLAY_AREA_H
#define DISPLAY_AREA_H

#include <QWidget>
#include <QStackedWidget>
#include <QTextEdit>
#include <QTableWidget>
#include <QHeaderView>
#include <QPalette>
#include <QStringList>
#include <QResizeEvent>
#include <QVector>
#include <QFontMetrics>

#include "CoreEngine.h"

class ThemeManager;
struct ThemeConfig;

// ============================================================================
// TableColumnLayout — 表格列宽比例配置结构体
// V0.0.18: 权重由 calculateColumnWeights() 基于
//   max(表头像素宽度, 数据最大像素宽度) + padding 动态计算
//   确保表头文字在任何窗口宽度下都不被截断
// ============================================================================
struct TableColumnLayout {
    int colCount = 0;            // 列数
    QVector<int> weights;        // 每列比例权重（V0.0.18: 由 calculateColumnWeights 动态计算）
    int minColWidth = 30;        // 最小列宽（像素），防止极端窗口下列消失
    int headerHeight = 26;       // 表头行高（像素）
    QStringList headerStrings;   // V0.0.18: 表头文字列表（用于测量表头像素宽度）
    QVector<int> dataMaxWidths;  // V0.0.18: 每列数据理论最大字符宽度（用于测量数据像素宽度）
};

// ============================================================================
// V0.0.3B-fix10: 专业 Qt 架构
// - QStackedWidget 完全隔离多页面
// - 表格宽度跟随GUI窗口，显示边框
// - 列宽按比例自动分配，窗口拉伸时自动调整
// - H-H表修复表头重复问题
// - QPalette-only 方式设置 item 颜色（Qt 哲学优雅方式）
// ============================================================================
class DisplayArea : public QWidget {
    Q_OBJECT
public:
    explicit DisplayArea(QWidget *parent = nullptr);

    enum ViewIndex {
        TaskTableView = 0,
        LogView = 1,
        HackMenuView = 2,
        HistoricalDataView = 3,
        ProgramInfoView = 4,
        NtpSyncView = 5
    };

    enum class TaskType {
        DAILY,
        TEST,
        SCHEDULE  // V0.0.6.1: G键预览任务计划表
    };

    void showView(ViewIndex index);

    // V0.0.5: VIM-style J/K scrolling — direct route by current view
    void scrollCurrentView(int direction);

    void setTaskTable(const QStringList& lines, TaskType taskType = TaskType::DAILY);

    // ========================================================================
    // V0.0.6/V0.0.6.1: 增量刷新 — 直接修改已有单元格，零销毁/创建
    // ========================================================================
    // 执行完成后表格已存在（通过 G 键预生成），只需更新实际执行结果列。
    //
    // updateTaskActualColumns 的两种场景:
    //   S1: G表 + T键手动 → updateCols = {col3,col4,col5,col7,col8}, col7→"TEST"
    //   S2: G表 + 自动执行 → updateCols = {col4,col5,col8}
    //
    // 性能对比 (200行任务表):
    //   旧方案 setTaskTable: 销毁+创建 200×9 = 1800 个 QTableWidgetItem
    //   新方案: 仅 setText 200×3~5 = 600~1000 次，零 alloc/dealloc
    // ========================================================================
    void updateTaskActualColumns(const QVector<int>& updateCols,
                                  const QVector<CoreEngine::TaskActualRow>& rows,
                                  bool setTypeToTest = false);

    // ========================================================================
    // V0.0.22 Fix A: 执行后摘要更新 — 仅修改底部汇总行，零卡顿
    // ========================================================================
    // 替代旧方案: emit taskTableUpdated → setTaskTable() 全量重建
    // 新方案仅修改任务表格底部1个汇总单元格的文本，不销毁/创建任何 QTableWidgetItem
    // 性能对比: 18000次堆分配 → 1次 setText
    // ========================================================================
    void updateTaskTableSummary(const QString& summaryQueue, const QString& summarySpan);

    void appendTaskLine(const QString& line);

    void clearLog();
    void appendLogLine(const QString& line);
    void setLogView(const QStringList& lines);

    void scrollLogBy(int lines);
    void pageScrollLog(bool up);

    void setHackMenu(const QStringList& lines);
    void setHistoricalData(const QStringList& lines);
    void setProgramInfo(const QStringList& lines);
    void setNtpSyncView(const QStringList& lines);
    void appendNtpSyncLine(const QString& line);

    void applyTheme(const ThemeConfig& theme);
    ViewIndex currentView() const { return m_currentView; }

    void setFontSize(int pointSize);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    QStackedWidget* m_stack;
    QTableWidget* m_taskTableWidget;
    QTextEdit* m_logEdit;
    QTextEdit* m_hackMenuEdit;
    QTableWidget* m_historyTableWidget;
    QTextEdit* m_programInfoEdit;
    QTextEdit* m_ntpSyncEdit;
    ViewIndex m_currentView = TaskTableView;

    QColor m_bgColor;
    QColor m_fgColor;
    QColor m_accentColor;

    // V0.0.3B-fix10: 表格列宽布局配置
    TableColumnLayout m_taskTableLayout;
    TableColumnLayout m_historyTableLayout;

    void setupTextEdit(QTextEdit* edit, bool readOnly = true);
    void setupTaskTableWidget();
    void setupHistoryTableWidget();
    void applyTableTheme(QTableWidget* table);

    // V0.0.3B-fix10: 统一比例权重列宽设置函数
    void applyProportionalColumnWidths(QTableWidget* table, const TableColumnLayout& layout);

    // V0.0.18: 基于 QFontMetrics 动态计算列宽权重（考虑表头文字宽度）
    // 传入 font 用于像素测量；返回权重数组，每列权重 = max(表头px, 数据px) + padding
    QVector<int> calculateColumnWeights(const QFont& font,
                                        const QStringList& headers,
                                        const QVector<int>& dataMaxWidths) const;

    void scrollTextEdit(QTextEdit* edit, int lines);
    void pageScrollTextEdit(QTextEdit* edit, bool up);
};

#endif
