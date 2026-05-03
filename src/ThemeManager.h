#ifndef THEME_MANAGER_H
#define THEME_MANAGER_H

#include <QString>
#include <QColor>
#include <QFont>
#include <QObject>
#include <array>

struct ThemeConfig {
    // === 身份 ===
    QString name;           // Theme display name
    QString nameZh;         // Chinese name

    // === 基础色 ===
    QString bgColor;        // Main background
    QString fgColor;        // Main text/foreground
    QString accentColor;    // Accent color (borders, highlights)

    // === 标题栏 ===
    QString titleBarBg;     // Title bar background
    QString titleBarFg;     // Title bar text
    QString titleBarBorder; // Title bar bottom border

    // === 功能区域 ===
    QString statusBarBg;    // Status bar background
    QString statusBarFg;    // Status bar text
    QString paramAreaBg;    // Parameter area background
    QString paramAreaFg;    // Parameter area text
    QString displayAreaBg;  // Display area background
    QString displayAreaFg;  // Display area text
    QString cmdLineBg;      // Command line background
    QString cmdLineFg;      // Command line text
    QString hackStatusBarBg; // Status bar background in hack mode
    QString hackStatusBarFg; // Status bar foreground in hack mode

    // === 语义状态色 ===
    QString successColor;   // Success indicator
    QString warningColor;   // Warning indicator
    QString errorColor;     // Error indicator
    QString infoColor;      // Informational status

    // === UI 元素色 ===
    QString separatorColor; // Horizontal separator color
    QString inputCursorColor; // Cursor color
    QString dimFg;          // Dimmed foreground (separators, hints)
    QString hackIndicatorFg; // Hack mode [H] indicator color
};

class ThemeManager : public QObject {
    Q_OBJECT
public:
    explicit ThemeManager(QObject *parent = nullptr);

    // V0.0.3B-fix8: 10种流行终端配色主题
    static constexpr int THEME_COUNT = 10;

    const ThemeConfig& currentTheme() const { return m_themes[m_currentIndex]; }
    int currentIndex() const { return m_currentIndex; }
    QString currentThemeName() const { return m_themes[m_currentIndex].nameZh; }

    void cycleTheme();
    void setTheme(int index);
    int themeIndex(const QString& name) const;

    QString generateQSS() const;

signals:
    void themeChanged(const ThemeConfig& theme);

private:
    void initThemes();
    std::array<ThemeConfig, THEME_COUNT> m_themes;
    int m_currentIndex = 0; // V0.0.3B-fix8: Default: Matrix (index 0)
};

#endif // THEME_MANAGER_H
