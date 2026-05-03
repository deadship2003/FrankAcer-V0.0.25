#include "HackDialog.h"
#include "ThemeManager.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QFont>
#include <QKeyEvent>
#include <QApplication>
#include <QScreen>

// Helper: darken a hex color by a factor (0.0=black, 1.0=original)
static QString darkenColor(const QString& hex, float factor) {
    bool ok = false;
    int r = hex.mid(1, 2).toInt(&ok, 16);
    int g = hex.mid(3, 2).toInt(&ok, 16);
    int b = hex.mid(5, 2).toInt(&ok, 16);
    if (!ok) return hex;
    r = static_cast<int>(r * factor);
    g = static_cast<int>(g * factor);
    b = static_cast<int>(b * factor);
    return QString("#%1%2%3")
        .arg(r, 2, 16, QChar('0'))
        .arg(g, 2, 16, QChar('0'))
        .arg(b, 2, 16, QChar('0'));
}

// Helper: lighten a hex color by a factor (1.0=original, higher=lighter)
static QString lightenColor(const QString& hex, float factor) {
    bool ok = false;
    int r = hex.mid(1, 2).toInt(&ok, 16);
    int g = hex.mid(3, 2).toInt(&ok, 16);
    int b = hex.mid(5, 2).toInt(&ok, 16);
    if (!ok) return hex;
    r = qMin(255, static_cast<int>(r * factor));
    g = qMin(255, static_cast<int>(g * factor));
    b = qMin(255, static_cast<int>(b * factor));
    return QString("#%1%2%3")
        .arg(r, 2, 16, QChar('0'))
        .arg(g, 2, 16, QChar('0'))
        .arg(b, 2, 16, QChar('0'));
}

// Helper: blend a color toward gray (for dimmed text)
static QString dimColor(const QString& hex, float factor) {
    bool ok = false;
    int r = hex.mid(1, 2).toInt(&ok, 16);
    int g = hex.mid(3, 2).toInt(&ok, 16);
    int b = hex.mid(5, 2).toInt(&ok, 16);
    if (!ok) return hex;
    int gray = 128;  // mid-gray target
    r = static_cast<int>(r * factor + gray * (1.0f - factor));
    g = static_cast<int>(g * factor + gray * (1.0f - factor));
    b = static_cast<int>(b * factor + gray * (1.0f - factor));
    return QString("#%1%2%3")
        .arg(r, 2, 16, QChar('0'))
        .arg(g, 2, 16, QChar('0'))
        .arg(b, 2, 16, QChar('0'));
}

HackDialog::HackDialog(const QString& title,
                       const QStringList& contextLines,
                       const ThemeConfig* theme,
                       QWidget* parent)
    : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
{
    setAttribute(Qt::WA_DeleteOnClose, false); // Managed by caller
    setModal(true);
    setupUI(title, contextLines, theme);
}

void HackDialog::setupUI(const QString& title, const QStringList& contextLines,
                         const ThemeConfig* theme) {
    // Derive HackDialog colors from the current theme
    QString bg, panelBg, accent, textFg, dimFg, errorFg;
    QString inputBg, inputBdr, inputText;
    QString btnBg, btnFg, btnHover, btnBorder;
    QString cancelBg, cancelFg, cancelBorder, cancelHover;

    if (theme) {
        bg        = theme->bgColor;
        accent    = theme->accentColor;
        textFg    = theme->fgColor;
        panelBg   = darkenColor(theme->bgColor, 0.85f);
        dimFg     = dimColor(theme->fgColor, 0.55f);
        errorFg   = theme->errorColor;

        inputBg   = darkenColor(theme->bgColor, 0.7f);
        inputBdr  = theme->accentColor;
        inputText = theme->fgColor;

        btnBg     = darkenColor(theme->accentColor, 0.35f);
        btnFg     = theme->accentColor;
        btnBorder = theme->accentColor;
        btnHover  = darkenColor(theme->accentColor, 0.5f);

        cancelBg     = darkenColor(theme->bgColor, 0.6f);
        cancelFg     = dimColor(theme->fgColor, 0.7f);
        cancelBorder = darkenColor(theme->bgColor, 0.4f);
        cancelHover  = darkenColor(theme->bgColor, 0.75f);
    } else {
        // Fallback: Dracula (默认主题 index=1) 颜色
        bg        = "#1e1f28";
        panelBg   = "#282a36";
        accent    = "#bd93f9";
        textFg    = "#f8f8f2";
        dimFg     = "#6272a4";
        errorFg   = "#ff5555";
        inputBg   = "#282a36";
        inputBdr  = "#bd93f9";
        inputText = "#f8f8f2";
        btnBg     = "#282a36";
        btnFg     = "#bd93f9";
        btnBorder = "#bd93f9";
        btnHover  = "#44475a";
        cancelBg  = "#44475a";
        cancelFg  = "#6272a4";
        cancelBorder = "#282a36";
        cancelHover  = "#1e1f28";
    }

    setObjectName("hackDialog");
    setStyleSheet(QString(
        "#hackDialog { background-color: %1; border: 1px solid %2; border-radius: 6px; }"
        "QLabel { color: %3; background: transparent; }"
    ).arg(bg, accent, textFg));

    setMinimumWidth(420);
    setMaximumWidth(520);

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(16, 14, 16, 14);
    mainLayout->setSpacing(6);

    // --- Title bar ---
    auto* titleLabel = new QLabel(title);
    QFont titleFont("Consolas", 11);
    titleFont.setStyleHint(QFont::Monospace);
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    titleLabel->setStyleSheet(QString("color: %1; padding-bottom: 4px;").arg(accent));
    mainLayout->addWidget(titleLabel);

    // --- Separator ---
    auto* sep1 = new QFrame;
    sep1->setFrameShape(QFrame::HLine);
    sep1->setStyleSheet(QString("color: %1; max-height: 1px;").arg(accent));
    mainLayout->addWidget(sep1);

    // --- Context information lines ---
    QFont contextFont("Consolas", 9);
    contextFont.setStyleHint(QFont::Monospace);
    for (const auto& line : contextLines) {
        auto* lbl = new QLabel(line);
        lbl->setFont(contextFont);
        lbl->setStyleSheet(QString("color: %1; padding: 1px 0;").arg(dimFg));
        mainLayout->addWidget(lbl);
    }

    // --- Spacer ---
    mainLayout->addSpacing(8);

    // --- Input field ---
    m_lineEdit = new QLineEdit;
    QFont inputFont("Consolas", 11);
    inputFont.setStyleHint(QFont::Monospace);
    m_lineEdit->setFont(inputFont);
    m_lineEdit->setPlaceholderText(QStringLiteral("输入值..."));
    m_lineEdit->setMaxLength(256);
    m_lineEdit->setClearButtonEnabled(true);
    m_lineEdit->setStyleSheet(QString(
        "QLineEdit { "
        "  background-color: %1; "
        "  color: %2; "
        "  border: 1px solid %3; "
        "  border-radius: 4px; "
        "  padding: 6px 10px; "
        "  selection-background-color: %4; "
        "} "
        "QLineEdit:focus { border: 2px solid %4; }"
    ).arg(inputBg, inputText, inputBdr, accent));
    mainLayout->addWidget(m_lineEdit);

    // --- Error label (hidden by default) ---
    m_errorLabel = new QLabel;
    QFont errFont("Consolas", 9);
    errFont.setStyleHint(QFont::Monospace);
    m_errorLabel->setFont(errFont);
    m_errorLabel->setStyleSheet(QString("color: %1; padding: 2px 0;").arg(errorFg));
    m_errorLabel->setVisible(false);
    mainLayout->addWidget(m_errorLabel);

    // --- Spacer ---
    mainLayout->addSpacing(4);

    // --- Buttons ---
    auto* btnLayout = new QHBoxLayout;
    btnLayout->setSpacing(10);

    auto* btnOk = new QPushButton(QStringLiteral("  确定 (Enter)  "));
    QFont btnFont("Consolas", 9);
    btnFont.setStyleHint(QFont::Monospace);
    btnOk->setFont(btnFont);
    btnOk->setCursor(Qt::PointingHandCursor);
    btnOk->setStyleSheet(QString(
        "QPushButton { "
        "  background-color: %1; color: %2; border: 1px solid %3; "
        "  border-radius: 4px; padding: 6px 16px; } "
        "QPushButton:hover { background-color: %4; } "
        "QPushButton:pressed { background-color: %2; }"
    ).arg(btnBg, btnFg, btnBorder, btnHover));

    auto* btnCancel = new QPushButton(QStringLiteral("  取消 (Esc)  "));
    btnCancel->setFont(btnFont);
    btnCancel->setCursor(Qt::PointingHandCursor);
    btnCancel->setStyleSheet(QString(
        "QPushButton { "
        "  background-color: %1; color: %2; border: 1px solid %3; "
        "  border-radius: 4px; padding: 6px 16px; } "
        "QPushButton:hover { background-color: %4; color: %5; }"
    ).arg(cancelBg, cancelFg, cancelBorder, cancelHover, lightenColor(cancelFg, 1.4f)));

    btnLayout->addStretch();
    btnLayout->addWidget(btnOk);
    btnLayout->addWidget(btnCancel);
    btnLayout->addStretch();
    mainLayout->addLayout(btnLayout);

    // --- Connections ---
    connect(btnOk, &QPushButton::clicked, this, &HackDialog::onConfirmed);
    connect(btnCancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_lineEdit, &QLineEdit::returnPressed, this, &HackDialog::onConfirmed);

    // --- Focus input field on show ---
    setFocusProxy(m_lineEdit);
}

void HackDialog::onConfirmed() {
    m_inputValue = m_lineEdit->text().trimmed();
    accept();
}

void HackDialog::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        reject();
        return;
    }
    QDialog::keyPressEvent(event);
}

QString HackDialog::getInput(const QString& title,
                             const QStringList& contextLines,
                             const ThemeConfig* theme,
                             QWidget* parent) {
    HackDialog dlg(title, contextLines, theme, parent);

    // Center on parent or screen
    if (parent) {
        QRect parentGeo = parent->geometry();
        int x = parentGeo.x() + (parentGeo.width() - dlg.width()) / 2;
        int y = parentGeo.y() + (parentGeo.height() - dlg.height()) / 2;
        dlg.move(x, y);
    }

    if (dlg.exec() == QDialog::Accepted) {
        return dlg.inputValue();
    }
    return {};
}
