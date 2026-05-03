#ifndef PRECISION_WAIT_H
#define PRECISION_WAIT_H

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX  // V0.0.16-fix: 防止Windows.h定义min/max宏污染std::min/std::max
#endif
#include <windows.h>
#endif

#include <chrono>

using namespace std::chrono;

// High-precision wait utility — matches FrankACER.cpp MicrosecondWait::waitUntil
// Uses QueryPerformanceCounter + spin-wait for sub-millisecond precision
class PrecisionWait {
public:
    // Wait until the specified steady_clock time point
    // Matches FrankACER.cpp MicrosecondWait::waitUntil (lines 1253-1289)
    static void waitUntil(const steady_clock::time_point& target);

    // Get current high-resolution time
    static steady_clock::time_point now();

private:
    static bool initFrequency();
    static LARGE_INTEGER s_frequency;
    static bool s_initialized;
};

#endif
