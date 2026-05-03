#include "ThemeManager.h"
#include "VersionInfo.h"

ThemeManager::ThemeManager(QObject *parent) : QObject(parent) {
    initThemes();
}

// ============================================================================
// V0.0.3B-fix8 + fix10-merged: 10 种流行终端配色主题
// 基于 GitHub 流行终端配色方案 (ZSH/KITTY)
// 每个主题新增 infoColor/dimFg/hackIndicatorFg 三个语义字段
// ============================================================================
//
// ThemeConfig struct 初始化顺序（聚合初始化，必须与声明顺序一致）:
//   name, nameZh,
//   bgColor, fgColor, accentColor,
//   titleBarBg, titleBarFg, titleBarBorder,
//   statusBarBg, statusBarFg,
//   paramAreaBg, paramAreaFg,
//   displayAreaBg, displayAreaFg,
//   cmdLineBg, cmdLineFg,
//   hackStatusBarBg, hackStatusBarFg,
//   successColor, warningColor, errorColor, infoColor,
//   separatorColor, inputCursorColor,
//   dimFg, hackIndicatorFg
// ============================================================================
void ThemeManager::initThemes() {
    // 0: Matrix (矩阵绿 - 基准主题)
    m_themes[0] = {
        "Matrix", "矩阵绿",
        "#0a0a0a", "#00ff41", "#00ff41",
        "#0a0a0a", "#00ff41", "#003300",
        "#003300", "#00ff41",
        "#0a0a0a", "#00cc33",
        "#0a0a0a", "#00cc33",
        "#0a0a0a", "#00cc33",
        "#002200", "#00ff41",
        "#00ff41", "#00cc33", "#ff4444", "#4FC3F7",
        "#00ff41", "#00ff41",
        "#336633", "#00ff41"
    };

    // 1: Dracula (吸血鬼之夜 - 经典紫色主题)
    m_themes[1] = {
        "Dracula", "德古拉",
        "#1e1f28", "#f8f8f2", "#bd93f9",
        "#1e1f28", "#f8f8f2", "#bd93f9",
        "#282a36", "#f8f8f2",
        "#1e1f28", "#bd93f9",
        "#1e1f28", "#f8f8f2",
        "#282a36", "#f8f8f2",
        "#44475a", "#f8f8f2",
        "#50fa7b", "#f1fa8c", "#ff5555", "#8be9fd",
        "#bd93f9", "#bd93f9",
        "#6272a4", "#f8f8f2"
    };

    // 2: Nord (北极蓝 - 冷色调专业主题)
    m_themes[2] = {
        "Nord", "北欧蓝",
        "#2e3440", "#d8dee9", "#88c0d0",
        "#2e3440", "#d8dee9", "#88c0d0",
        "#3b4252", "#d8dee9",
        "#2e3440", "#88c0d0",
        "#2e3440", "#d8dee9",
        "#3b4252", "#d8dee9",
        "#4c566a", "#eceff4",
        "#a3be8c", "#ebcb8b", "#bf616a", "#81a1c1",
        "#88c0d0", "#88c0d0",
        "#4c566a", "#eceff4"
    };

    // 3: Gruvbox Dark (复古暖色调 - 流行的暖色主题)
    m_themes[3] = {
        "Gruvbox", "复古暖色",
        "#282828", "#ebdbb2", "#fe8019",
        "#282828", "#ebdbb2", "#fe8019",
        "#3c3836", "#ebdbb2",
        "#282828", "#fe8019",
        "#282828", "#ebdbb2",
        "#3c3836", "#ebdbb2",
        "#504945", "#fbf1c7",
        "#b8bb26", "#fabd2f", "#fb4934", "#83a598",
        "#fe8019", "#fe8019",
        "#665c54", "#fbf1c7"
    };

    // 4: Catppuccin Mocha (柔和拿铁 - 现代柔和主题)
    m_themes[4] = {
        "Catppuccin", "拿铁摩卡",
        "#1e1e2e", "#cdd6f4", "#cba6f7",
        "#1e1e2e", "#cdd6f4", "#cba6f7",
        "#313244", "#cdd6f4",
        "#1e1e2e", "#cba6f7",
        "#1e1e2e", "#cdd6f4",
        "#313244", "#cdd6f4",
        "#45475a", "#f5e0dc",
        "#a6e3a1", "#f9e2af", "#f38ba8", "#89dceb",
        "#cba6f7", "#cba6f7",
        "#585b70", "#f5e0dc"
    };

    // 5: One Dark (Atom One Dark - 现代开发主题)
    m_themes[5] = {
        "OneDark", "暗夜一号",
        "#21252b", "#abb2bf", "#61afef",
        "#21252b", "#abb2bf", "#61afef",
        "#282c34", "#abb2bf",
        "#21252b", "#61afef",
        "#21252b", "#abb2bf",
        "#282c34", "#abb2bf",
        "#3e4451", "#d19a66",
        "#98c379", "#e5c07b", "#e06c75", "#56b6c2",
        "#61afef", "#61afef",
        "#5c6370", "#d19a66"
    };

    // 6: Solarized Dark (经典科学配色 - 经久不衰)
    m_themes[6] = {
        "Solarized", "太阳能暗",
        "#002b36", "#839496", "#2aa198",
        "#002b36", "#839496", "#2aa198",
        "#073642", "#839496",
        "#002b36", "#2aa198",
        "#002b36", "#839496",
        "#073642", "#839496",
        "#073642", "#fdf6e3",
        "#859900", "#b58900", "#dc322f", "#268bd2",
        "#2aa198", "#2aa198",
        "#586e75", "#fdf6e3"
    };

    // 7: Monokai Pro (专业级视觉体验 - 经典编辑器主题)
    m_themes[7] = {
        "Monokai", "摩诺凯",
        "#2d2a2e", "#fcfcfa", "#ffd866",
        "#2d2a2e", "#fcfcfa", "#ffd866",
        "#403e41", "#fcfcfa",
        "#2d2a2e", "#ffd866",
        "#2d2a2e", "#fcfcfa",
        "#403e41", "#fcfcfa",
        "#5b595c", "#fcfcfa",
        "#a9dc76", "#ffd866", "#ff6188", "#78dce8",
        "#ffd866", "#ffd866",
        "#75715e", "#fcfcfa"
    };

    // 8: Tokyo Night (东京夜色 - 深邃都市感)
    m_themes[8] = {
        "TokyoNight", "东京夜",
        "#1a1b26", "#a9b1d6", "#7aa2f7",
        "#1a1b26", "#a9b1d6", "#7aa2f7",
        "#24283b", "#a9b1d6",
        "#1a1b26", "#7aa2f7",
        "#1a1b26", "#a9b1d6",
        "#24283b", "#a9b1d6",
        "#414868", "#c0caf5",
        "#9ece6a", "#e0af68", "#f7768e", "#7dcfff",
        "#7aa2f7", "#7aa2f7",
        "#565f89", "#c0caf5"
    };

    // 9: GitHub Dark (GitHub 暗色主题 - 专业开发风格)
    m_themes[9] = {
        "GitHub", "GitHub暗",
        "#0d1117", "#c9d1d9", "#58a6ff",
        "#0d1117", "#c9d1d9", "#58a6ff",
        "#161b22", "#c9d1d9",
        "#0d1117", "#58a6ff",
        "#0d1117", "#c9d1d9",
        "#161b22", "#c9d1d9",
        "#30363d", "#f0f6fc",
        "#3fb950", "#d29922", "#f85149", "#79c0ff",
        "#58a6ff", "#58a6ff",
        "#484f58", "#f0f6fc"
    };
}

void ThemeManager::cycleTheme() {
    m_currentIndex = (m_currentIndex + 1) % THEME_COUNT;
    emit themeChanged(m_themes[m_currentIndex]);
}

void ThemeManager::setTheme(int index) {
    if (index >= 0 && index < THEME_COUNT) {
        m_currentIndex = index;
        emit themeChanged(m_themes[m_currentIndex]);
    }
}

int ThemeManager::themeIndex(const QString& name) const {
    for (int i = 0; i < THEME_COUNT; ++i) {
        if (m_themes[i].name == name || m_themes[i].nameZh == name) return i;
    }
    return 0; // V0.0.3B-fix8: Default to Matrix
}

QString ThemeManager::generateQSS() const {
    const auto& t = currentTheme();
    return QString(
        "/* " FRANKACER_APP_NAME " Theme: %1 */\n"
        "QWidget { background-color: %2; color: %3; font-family: 'Consolas', 'Courier New', monospace; }\n"
        "QMainWindow { background-color: %2; }\n"
        /* Title Bar */
        "#titleBar { background-color: %4; color: %5; padding: 2px 8px; }\n"
        "#titleBar QLabel { background: transparent; color: %5; }\n"
        /* Param Area */
        "#paramArea { background-color: %7; color: %8; border: none; padding: 4px 8px; }\n"
        "#paramArea QLabel { background: transparent; color: %8; }\n"
        /* Display Area */
        "#displayArea { background-color: %9; color: %10; border: none; padding: 4px 8px; }\n"
        "#displayArea QTextEdit { background-color: %9; color: %10; border: none; }\n"
        "#displayArea QScrollBar:vertical { background: %2; width: 10px; }\n"
        "#displayArea QScrollBar::handle:vertical { background: %11; min-height: 30px; }\n"
        "#displayArea QScrollBar::add-line:vertical, #displayArea QScrollBar::sub-line:vertical { height: 0; }\n"
        /* Separator */
        "#topSeparator, #bottomSeparator { color: %11; border: none; max-height: 1px; }\n"
        /* Hack Input Bar */
        "#hackInputBar { background-color: %14; color: %15; border-top: 1px solid %11; }\n"
        "#hackInputBar QLabel { background: transparent; color: %15; }\n"
        "#hackInputBar QLineEdit { background: rgba(255,255,255,0.06); color: %15; border: 1px solid %11; border-radius: 3px; padding: 2px 6px; }\n"
        "#hackInputBar QLineEdit:focus { border: 1px solid %3; }\n"
        /* Status Bar — 只设容器背景，QLabel color 由 QPalette 控制（Qt 哲学优雅方式） */
        "#statusBarWidget { background-color: %14; border: none; padding: 0 8px; }\n"
        "#statusBarWidget QLabel { background: transparent; }\n"
        /* Scrollbar global */
        "QScrollBar:vertical { background: %2; width: 10px; border: none; }\n"
        "QScrollBar::handle:vertical { background: %11; min-height: 30px; border-radius: 4px; }\n"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }\n"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }\n"
    ).arg(t.nameZh, t.bgColor, t.fgColor,
          t.titleBarBg, t.titleBarFg, t.titleBarBorder,
          t.paramAreaBg, t.paramAreaFg,
          t.displayAreaBg, t.displayAreaFg,
          t.separatorColor,
          t.cmdLineBg, t.cmdLineFg,
          t.statusBarBg, t.statusBarFg);
}
