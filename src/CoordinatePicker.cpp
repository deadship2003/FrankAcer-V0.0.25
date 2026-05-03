#include "CoordinatePicker.h"
#include <QGuiApplication>
#include <QPainter>
#include <QScreen>
#include <QCursor>
#include <QFontMetrics>
#include <QFont>
#include <QMouseEvent>
#include <QKeyEvent>

CoordinatePicker::CoordinatePicker(QWidget* parent)
    : QWidget(parent, Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool)
{
    // Truly transparent overlay — no screenshot needed
    setAttribute(Qt::WA_TranslucentBackground, true);
    setMouseTracking(true);
    setCursor(Qt::CrossCursor);
    setFocusPolicy(Qt::StrongFocus);
}

void CoordinatePicker::startPicking(const QVector<QPointF>& existingCoords) {
    m_pickedCoords = existingCoords;

    // Cover entire virtual desktop (all monitors)
    QRect virtualGeo = QGuiApplication::primaryScreen()->virtualGeometry();
    m_virtualTopLeft = virtualGeo.topLeft();
    setGeometry(virtualGeo);

    // Initialize mouse position to current cursor position
    // so all visual elements (red circle, crosshair, coordinate text) appear
    // at the mouse location immediately, instead of (0,0) top-left corner.
    QPoint globalCursor = QCursor::pos();
    m_globalMousePos = globalCursor;
    m_currentMousePos = globalCursor - m_virtualTopLeft;

    // Signal caller to minimize main window BEFORE we show
    emit pickingStarted();

    // Show immediately — no screenshot delay needed
    show();
    setFocus();
    activateWindow();
}

void CoordinatePicker::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    // Semi-transparent dark overlay (user sees real desktop through it)
    p.fillRect(rect(), QColor(0, 0, 0, 140));

    // Draw already-picked coordinate markers (stored in global coords)
    QFont markerFont("Consolas", 10);
    markerFont.setStyleHint(QFont::Monospace);
    p.setFont(markerFont);
    QFontMetrics fm(markerFont);

    for (int i = 0; i < m_pickedCoords.size(); ++i) {
        // Convert global coords to widget-local for drawing
        int cx = static_cast<int>(m_pickedCoords[i].x()) - m_virtualTopLeft.x();
        int cy = static_cast<int>(m_pickedCoords[i].y()) - m_virtualTopLeft.y();

        // Circle marker
        p.setPen(QPen(QColor(0, 255, 100), 2));
        p.setBrush(QColor(0, 255, 100, 60));
        p.drawEllipse(cx - 12, cy - 12, 24, 24);

        // Number label
        QString numText = QString::number(i + 1);
        p.setPen(QColor(255, 255, 255));
        p.drawText(cx - fm.horizontalAdvance(numText) / 2, cy + 4, numText);
    }

    // Draw crosshair at current mouse position (widget-local)
    int mx = m_currentMousePos.x();
    int my = m_currentMousePos.y();

    p.setPen(QPen(QColor(255, 60, 60, 180), 1, Qt::DashLine));
    p.drawLine(0, my, width(), my);
    p.drawLine(mx, 0, mx, height());

    // Crosshair center circle
    p.setPen(QPen(QColor(255, 60, 60), 2));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(mx - 8, my - 8, 16, 16);

    // Coordinate tooltip near cursor — display GLOBAL coordinates in [x, y] format
    QFont infoFont("Consolas", 11);
    infoFont.setStyleHint(QFont::Monospace);
    p.setFont(infoFont);
    QFontMetrics ifm(infoFont);

    int gx = m_globalMousePos.x();
    int gy = m_globalMousePos.y();
    QString coordText = QString("[%1, %2]").arg(gx).arg(gy);
    int textW = ifm.horizontalAdvance(coordText) + 16;
    int textH = ifm.height() + 8;

    // Position tooltip: offset from cursor, stay within screen
    int tipX = mx + 20;
    int tipY = my + 20;
    if (tipX + textW > width()) tipX = mx - textW - 10;
    if (tipY + textH > height()) tipY = my - textH - 10;

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 200));
    p.drawRoundedRect(tipX, tipY, textW, textH, 4, 4);

    p.setPen(QColor(0, 255, 100));
    p.drawText(tipX + 8, tipY + ifm.ascent() + 4, coordText);

    // ========================================================================
    // Top-center hint bar: operation instructions
    // ========================================================================
    QFont hintFont("Microsoft YaHei", 12);
    hintFont.setStyleHint(QFont::SansSerif);
    hintFont.setBold(true);
    p.setFont(hintFont);
    QFontMetrics hfm(hintFont);

    // Line 1: Title + count
    QString titleLine = QString::fromUtf8("[HACK] 坐标拾取    已选 %1 点").arg(m_pickedCoords.size());
    int titleW = hfm.horizontalAdvance(titleLine) + 60;
    int titleX = (width() - titleW) / 2;

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 210));
    p.drawRoundedRect(titleX, 8, titleW, 36, 8, 8);

    p.setPen(QColor(255, 255, 255));
    p.drawText(titleX + 30, 8 + hfm.ascent() + 4, titleLine);

    // Line 2: Operation hints (below title bar)
    QFont instrFont("Microsoft YaHei", 11);
    instrFont.setStyleHint(QFont::SansSerif);
    instrFont.setBold(false);
    p.setFont(instrFont);
    QFontMetrics infm(instrFont);

    QString instrText = QString::fromUtf8("左键:拾取  右键:撤销  Enter:完成并返回  Esc:取消");
    int instrW = infm.horizontalAdvance(instrText) + 60;
    int instrX = (width() - instrW) / 2;

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 190));
    p.drawRoundedRect(instrX, 50, instrW, 32, 6, 6);

    p.setPen(QColor(180, 220, 255));
    p.drawText(instrX + 30, 50 + infm.ascent() + 4, instrText);

    // ========================================================================
    // Bottom-center: coordinate sequence display
    // Uses [x,y] format with global coordinates
    // Dynamic threshold + head-tail preservation
    // ========================================================================
    if (!m_pickedCoords.isEmpty()) {
        QFont seqFont("Consolas", 10);
        seqFont.setStyleHint(QFont::Monospace);
        p.setFont(seqFont);
        QFontMetrics sfm(seqFont);

        // Build coordinate parts (global coords, [x,y] format)
        QStringList coordParts;
        for (int i = 0; i < m_pickedCoords.size(); ++i) {
            int cx = static_cast<int>(m_pickedCoords[i].x());
            int cy = static_cast<int>(m_pickedCoords[i].y());
            coordParts << QString("[%1,%2]").arg(cx).arg(cy);
        }

        // Available width (screen minus padding)
        int availW = width() - 80;
        QString prefix = QString::fromUtf8("坐标序列: ");
        int prefixW = sfm.horizontalAdvance(prefix) + 20;

        QString seqText;

        if (m_pickedCoords.size() <= 8) {
            // === Few points: show all ===
            seqText = prefix + coordParts.join(QStringLiteral(" → "));
        } else {
            // === Many points: head-tail preservation ===
            // Try: first 2 + "...N points..." + last 2
            QString head = coordParts[0] + QStringLiteral(" → ") + coordParts[1] + QStringLiteral(" → ");
            QString mid = QString::fromUtf8("...共%1点... → ").arg(m_pickedCoords.size());
            QString tail = coordParts[coordParts.size() - 2] + QStringLiteral(" → ") + coordParts.last();
            seqText = prefix + head + mid + tail;

            // If still too wide, try: first 1 + "...N points..." + last 2
            if (sfm.horizontalAdvance(seqText) > availW) {
                head = coordParts[0] + QStringLiteral(" → ");
                tail = coordParts[coordParts.size() - 2] + QStringLiteral(" → ") + coordParts.last();
                seqText = prefix + head + mid + tail;
            }

            // If still too wide, try: first 1 + "...N points..." + last 1
            if (sfm.horizontalAdvance(seqText) > availW) {
                head = coordParts[0] + QStringLiteral(" → ");
                mid = QString::fromUtf8("...共%1点... → ").arg(m_pickedCoords.size());
                tail = coordParts.last();
                seqText = prefix + head + mid + tail;
            }

            // Final safety: truncate from end with "..."
            while (sfm.horizontalAdvance(seqText) > availW && seqText.length() > 20) {
                seqText = seqText.left(seqText.length() - 6) + "...";
            }
        }

        int seqW = sfm.horizontalAdvance(seqText) + 40;
        int seqX = (width() - seqW) / 2;

        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 190));
        p.drawRoundedRect(seqX, height() - 44, seqW, 32, 6, 6);

        p.setPen(QColor(0, 255, 100));
        p.drawText(seqX + 20, height() - 44 + sfm.ascent() + 4, seqText);
    }
}

void CoordinatePicker::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        // Pick coordinate — always use global position
        QPointF pt(event->globalPosition().x(), event->globalPosition().y());
        m_pickedCoords.append(pt);
        update();
    } else if (event->button() == Qt::RightButton) {
        // Undo last pick
        if (!m_pickedCoords.isEmpty()) {
            m_pickedCoords.removeLast();
            update();
        }
    }
}

void CoordinatePicker::mouseMoveEvent(QMouseEvent* event) {
    // Track both widget-local (for drawing) and global (for display) positions
    m_currentMousePos = event->pos();
    m_globalMousePos = event->globalPosition().toPoint();
    update();
}

void CoordinatePicker::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        closePicker();
    } else if (event->key() == Qt::Key_Escape) {
        // Cancel picking: return empty coords to signal cancellation
        m_pickedCoords.clear();
        closePicker();
    }
}

void CoordinatePicker::closePicker() {
    emit pickingFinished(m_pickedCoords);
    close();
}
