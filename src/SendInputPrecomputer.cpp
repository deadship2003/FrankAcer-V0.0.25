#include "SendInputPrecomputer.h"

#ifdef Q_OS_WIN

SendInputPrecomputer::SendInputPrecomputer() {
    updateScreenInfo();
}

void SendInputPrecomputer::updateScreenInfo() {
    m_screenWidth = GetSystemMetrics(SM_CXSCREEN);
    m_screenHeight = GetSystemMetrics(SM_CYSCREEN);

    if (m_screenWidth <= 0) m_screenWidth = 1;
    if (m_screenHeight <= 0) m_screenHeight = 1;
}

// Matches FrankACER.cpp SendInputPrecomputer::precomputeForCoordinate (lines 1573-1613)
// Returns 3 INPUT structs: move → left down → left up
QVector<INPUT> SendInputPrecomputer::precomputeForCoordinate(int x, int y) {
    if (m_screenWidth <= 1 || m_screenHeight <= 1) {
        return {};
    }

    QVector<INPUT> inputs(3);
    ZeroMemory(inputs.data(), 3 * sizeof(INPUT));

    LONG absX = (x * 65535) / qMax(1, (m_screenWidth - 1));
    LONG absY = (y * 65535) / qMax(1, (m_screenHeight - 1));
    absX = clamp(absX, 0L, 65535L);
    absY = clamp(absY, 0L, 65535L);

    // Input 0: Mouse move to absolute position
    inputs[0].type = INPUT_MOUSE;
    inputs[0].mi.dx = absX;
    inputs[0].mi.dy = absY;
    inputs[0].mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    inputs[0].mi.time = 0;
    inputs[0].mi.dwExtraInfo = 0;
    inputs[0].mi.mouseData = 0;

    // Input 1: Left mouse button down
    inputs[1].type = INPUT_MOUSE;
    inputs[1].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    inputs[1].mi.time = 0;
    inputs[1].mi.dwExtraInfo = 0;
    inputs[1].mi.mouseData = 0;
    inputs[1].mi.dx = 0;
    inputs[1].mi.dy = 0;

    // Input 2: Left mouse button up
    inputs[2].type = INPUT_MOUSE;
    inputs[2].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    inputs[2].mi.time = 0;
    inputs[2].mi.dwExtraInfo = 0;
    inputs[2].mi.mouseData = 0;
    inputs[2].mi.dx = 0;
    inputs[2].mi.dy = 0;

    return inputs;
}

QPair<LONG, LONG> SendInputPrecomputer::computeAbsoluteCoordinates(int x, int y) {
    if (m_screenWidth <= 1 || m_screenHeight <= 1) {
        return {0, 0};
    }

    LONG absX = (x * 65535) / qMax(1, (m_screenWidth - 1));
    LONG absY = (y * 65535) / qMax(1, (m_screenHeight - 1));
    absX = clamp(absX, 0L, 65535L);
    absY = clamp(absY, 0L, 65535L);

    return {absX, absY};
}

#endif // Q_OS_WIN
