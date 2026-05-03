#ifndef SENDINPUT_PRECOMPUTER_H
#define SENDINPUT_PRECOMPUTER_H

#include <QVector>
#include <QPair>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX  // V0.0.16-fix: 防止Windows.h定义min/max宏污染std::min/std::max
#endif
#include <windows.h>
#endif

// SendInput parameter pre-computer — matches FrankACER.cpp SendInputPrecomputer
class SendInputPrecomputer {
public:
    SendInputPrecomputer();

    void updateScreenInfo();

#ifdef Q_OS_WIN
    QVector<INPUT> precomputeForCoordinate(int x, int y);
    QPair<LONG, LONG> computeAbsoluteCoordinates(int x, int y);
#endif

    int screenWidth() const { return m_screenWidth; }
    int screenHeight() const { return m_screenHeight; }
    bool isScreenInfoValid() const { return m_screenWidth > 1 && m_screenHeight > 1; }

private:
    int m_screenWidth = 0;
    int m_screenHeight = 0;

#ifdef Q_OS_WIN
    static inline LONG clamp(LONG val, LONG lo, LONG hi) {
        return (val < lo) ? lo : (val > hi) ? hi : val;
    }
#endif
};

#endif
