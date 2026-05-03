#include "PrecisionWait.h"
#include "SpinCalibrator.h"

#ifdef _WIN32

#include <intrin.h>

LARGE_INTEGER PrecisionWait::s_frequency = {0};
bool PrecisionWait::s_initialized = false;

bool PrecisionWait::initFrequency() {
    if (!s_initialized) {
        QueryPerformanceFrequency(&s_frequency);
        s_initialized = (s_frequency.QuadPart > 0);
    }
    return s_initialized;
}

steady_clock::time_point PrecisionWait::now() {
    return steady_clock::now();
}

// ============================================================================
// V0.0.14: 两阶段等待架构
// Zai.cpp 参考实现:
//   剩余 > 5ms: Sleep(0) 让出时间片 (避免CPU空转浪费)
//   剩余 ≤ 5ms: 自旋等待 (_mm_pause() + SpinCalibrator) (精确到微秒)
//
// 旧方案 (V0.0.13): 三阶段策略 coarse Sleep(N) → yield Sleep(0) → spin-wait
//   问题: coarse Sleep(N) 精度差 (Windows 默认 15.6ms 定时器分辨率)
//   即使已设 NtSetTimerResolution(0.5ms), Sleep 仍可能多睡 0.5-1ms
//   在进程级 REALTIME_PRIORITY_CLASS + 线程级 TIME_CRITICAL 下,
//   Sleep(0) 足够可靠, 且零精度损失
//
// 新方案 (V0.0.14): 简化为两阶段
//   Phase 1: 剩余 > 5ms → Sleep(0) (让出时间片但立即重新调度)
//   Phase 2: 剩余 ≤ 5ms → 自旋等待 (校准后 _mm_pause() 精确等待)
// ============================================================================
void PrecisionWait::waitUntil(const steady_clock::time_point& target) {
    if (!initFrequency()) return;

    auto now = steady_clock::now();
    auto remaining = target - now;
    if (remaining <= nanoseconds(0)) return;

    // 两阶段等待
    // Zai.cpp 参考实现: 剩余>5ms用Sleep(0), ≤5ms用自旋
    while (true) {
        now = steady_clock::now();
        remaining = target - now;

        if (remaining <= nanoseconds(0)) break;

        int64_t remaining_ns = duration_cast<nanoseconds>(remaining).count();
        double remaining_ms = static_cast<double>(remaining_ns) / 1e6;

        if (remaining_ms > 5.0) {
            // Phase 1: 剩余 > 5ms → Sleep(0) 让出时间片
            // Zai.cpp 参考实现: Sleep(0) 在高优先级线程下足够可靠
            Sleep(0);
        } else {
            // Phase 2: 剩余 ≤ 5ms → 自旋等待
            // Zai.cpp 参考实现: SpinCalibrator 校准后精确自旋
            SpinCalibrator::spinWaitNanoseconds(remaining_ns);
            break;  // 自旋等待完成后退出
        }
    }
}

#endif // _WIN32
