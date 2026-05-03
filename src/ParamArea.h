#ifndef PARAM_AREA_H
#define PARAM_AREA_H

#include <QWidget>
#include <QLabel>
#include <QVBoxLayout>

class ThemeManager;
struct ThemeConfig;

class ParamArea : public QWidget {
    Q_OBJECT
public:
    explicit ParamArea(QWidget *parent = nullptr);

    // V10: Overload with dynamic separator width
    void updateParams(const QStringList& lines, int separatorWidth = 0);
    void applyTheme(const ThemeConfig& theme);

    // V10.2.0: Font scaling
    void setFontSize(int pointSize);

private:
    QVBoxLayout* m_layout;
    QList<QLabel*> m_labels;
    static const int MAX_LINES = 6;  // V10.1.3: 6 lines (was 7, removed trailing blank)
    void rebuildLabels(int count);
};

#endif
