#ifndef NTP_SYNC_DIALOG_H
#define NTP_SYNC_DIALOG_H

#include <QDialog>
#include <QPlainTextEdit>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QShowEvent>
#include <QStringList>
#include <QVector>
#include "NtpPluginInterface.h"

class EnhancedLogger;
struct ThemeConfig;

// ============================================================================
// V0.0.14: NtpSyncDialog — H-N 算法套件 (H1-H5) + UI改进
// Zai.cpp 参考实现:
//   H1 Offset: 1/RTT²逆方差加权 + 异常剔除(RTT>2×中位数) + 预热排除(前3样本)
//   H2 Suggested advance: RTT/2 - Offset_w
//   H3 RTT统计: 1/RTT²加权替代中位数, 修正off-by-one
//   H4 Best Offset: 取|offset|最小样本
//   H5 方向标注: server ahead/local ahead
//   UI: 按钮居中 + 新增Quit按钮 + Q快捷键
// ============================================================================

class NtpSyncDialog : public QDialog {
    Q_OBJECT
public:
    explicit NtpSyncDialog(NtpPluginInterface* plugin,
                           EnhancedLogger* logger,
                           const ThemeConfig* theme = nullptr,
                           QWidget* parent = nullptr);
    ~NtpSyncDialog() override;

private slots:
    void onStartSync();
    void onStopSync();
    void onRoundComplete(const NtpRoundResult& result);
    void onSyncFinished(const NtpSyncSummaryData& summary);
    void onCustomUrlEntered();

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void setupUI(const ThemeConfig* theme);
    void appendLog(const QString& text, const QString& color = "");
    void cleanupSync();
    void saveCustomUrl(const QString& url);
    void loadCustomUrls();

    // V0.0.14: H-N 算法套件
    // H1: 1/RTT²逆方差加权 Offset + 异常剔除 + 预热排除
    // H2: Suggested advance = RTT/2 - Offset_w
    // H3: 1/RTT²加权 RTT统计 (替代中位数, 修正off-by-one)
    // H4: Best Offset = 取|offset|最小样本
    // H5: 方向标注 (server ahead / local ahead)
    // Zai.cpp 参考实现: computeSuggestedAdvance() 完整算法套件
    QStringList computeSuggestedAdvance() const;

    NtpPluginInterface* m_plugin;
    EnhancedLogger* m_logger;

    QComboBox* m_serverCombo;
    QPlainTextEdit* m_logArea;
    QPushButton* m_startBtn;
    QPushButton* m_stopBtn;
    QPushButton* m_quitBtn;    // V0.0.14: 新增Quit按钮
    QLabel* m_statusLabel;

    bool m_syncActive = false;
    int m_roundCount = 0;

    // V0.0.5: HTTP vs NTP 模式区分
    bool m_isHttpMode = false;
    // V0.0.5: 累积每轮测量结果用于 Suggested advance 计算
    QVector<NtpRoundResult> m_roundResults;

    // V0.0.7.11: HTTP 模式 EMA 平滑显示（与 NTP 中位数滤波同级别）
    double m_httpEmaOffset = 0.0;
    bool m_httpEmaInitialized = false;
    static constexpr double HTTP_EMA_ALPHA = 0.3;

    // Fix10: 缓存主题语义色
    QString m_successColor;
    QString m_warningColor;
    QString m_errorColor;
    QString m_infoColor;
    QString m_dimColor;
};

#endif
