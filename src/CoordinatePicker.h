#ifndef COORDINATE_PICKER_H
#define COORDINATE_PICKER_H

#include <QWidget>
#include <QVector>
#include <QPointF>

class CoordinatePicker : public QWidget {
    Q_OBJECT
public:
    explicit CoordinatePicker(QWidget* parent = nullptr);

    void startPicking(const QVector<QPointF>& existingCoords);

signals:
    // Emitted before picking starts (caller should minimize main window)
    void pickingStarted();
    // Emitted when picking is done and picker is about to close
    void pickingFinished(const QVector<QPointF>& allCoords);

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    QVector<QPointF> m_pickedCoords;
    QPoint m_currentMousePos;      // Widget-local (for drawing)
    QPoint m_globalMousePos;       // Global screen coordinates (for display)
    QPoint m_virtualTopLeft;       // Virtual desktop origin (for local<->global conversion)

    void closePicker();
};

#endif
