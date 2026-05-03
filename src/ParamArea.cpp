#include "ParamArea.h"
#include "ThemeManager.h"
#include <QFont>

ParamArea::ParamArea(QWidget *parent) : QWidget(parent) {
    setObjectName("paramArea");
    setFocusPolicy(Qt::NoFocus);  // Must not steal focus from MainWindow
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(6, 2, 6, 0);  // V10: bottom margin 0 (no blank line)
    m_layout->setSpacing(0);

    QFont monoFont("Consolas", 9);
    monoFont.setStyleHint(QFont::Monospace);

    for (int i = 0; i < MAX_LINES; ++i) {
        auto label = new QLabel("");
        label->setFont(monoFont);
        label->setFixedHeight(14);
        label->setStyleSheet("background: transparent;");
        m_layout->addWidget(label);
        m_labels.append(label);
    }
    // V10: Removed m_layout->addStretch() to eliminate blank line below

    updateParams({
        "Trigger: --:--:--  Offset: +500ms",
        "Coords: (empty)",
        "Delays: (empty)  Repeat: 1 @0ms  CLC: Auto",
        "------------------------------------------------------------------------",
        "MAIN: T=Test H=Hack R=Reload A=Daily M=Test F=Flush L=Log U=Theme N=Info S=Save E=Exit",
        "------------------------------------------------------------------------"
    });
}

void ParamArea::updateParams(const QStringList& lines, int separatorWidth) {
    for (int i = 0; i < MAX_LINES; ++i) {
        if (i < m_labels.size() && i < lines.size()) {
            m_labels[i]->setText(lines[i]);
            m_labels[i]->show();
        } else if (i < m_labels.size()) {
            m_labels[i]->hide();
        }
    }
}

void ParamArea::rebuildLabels(int count) {
    Q_UNUSED(count);
}

void ParamArea::applyTheme(const ThemeConfig& theme) {
    setStyleSheet(QString(
        "#paramArea { background-color: %1; color: %2; border: none; padding: 0; }"
        "#paramArea QLabel { background: transparent; color: %2; }"
    ).arg(theme.paramAreaBg, theme.paramAreaFg));
}

// ============================================================================
// V10.2.0: Font scaling
// ============================================================================
void ParamArea::setFontSize(int pointSize) {
    QFont monoFont("Consolas", pointSize);
    monoFont.setStyleHint(QFont::Monospace);
    for (auto* label : m_labels) {
        label->setFont(monoFont);
        label->setFixedHeight(pointSize + 5);  // dynamic height based on font size
    }
}
