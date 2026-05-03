#ifndef HACK_DIALOG_H
#define HACK_DIALOG_H

#include <QDialog>
#include <QStringList>

class QVBoxLayout;
class QLabel;
class QLineEdit;
class QHBoxLayout;

// Custom modal dialog for HACK mode parameter input.
// Replaces the inline QTextEdit-based input with a proper QDialog
// that has its own modal event loop — immune to focus-stealing issues.
//
// Usage:
//   HackDialog dlg("Hack->Time:", {"Current: 09:00:00", "Format: HH:MM:SS"}, this);
//   if (dlg.exec() == QDialog::Accepted) {
//       QString input = dlg.inputValue();
//       // process input...
//   }

struct ThemeConfig;

class HackDialog : public QDialog {
    Q_OBJECT
public:
    // title: e.g. "Hack->Delay (D-table)"
    // contextLines: informational lines shown above input (current values, format hints)
    // theme: current ThemeConfig for styling (nullptr = dark fallback)
    // parent: parent widget (for modal centering)
    explicit HackDialog(const QString& title,
                        const QStringList& contextLines,
                        const ThemeConfig* theme = nullptr,
                        QWidget* parent = nullptr);

    // Returns the text entered by the user (empty if cancelled)
    QString inputValue() const { return m_inputValue; }

    // Static convenience: shows dialog and returns input, or empty if cancelled
    static QString getInput(const QString& title,
                            const QStringList& contextLines,
                            const ThemeConfig* theme = nullptr,
                            QWidget* parent = nullptr);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private slots:
    void onConfirmed();

private:
    void setupUI(const QString& title, const QStringList& contextLines, const ThemeConfig* theme);

    QString m_inputValue;
    QLineEdit* m_lineEdit = nullptr;
    QLabel* m_errorLabel = nullptr;
};

#endif // HACK_DIALOG_H
