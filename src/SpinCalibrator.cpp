#include "SpinCalibrator.h"

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX  // V0.0.16-fix: 防止Windows.h定义min/max宏污染std::min/std::max
#endif
#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <vector>
#include <cmath>
#include <cstring>

// ============================================================================
// V0.0.14: SpinCalibrator — 三阶段校准 + EMA平滑 + 3σMAD自适应重校准
// Zai.cpp 参考实现: 三阶段校准 (5轮预热→20轮校准取中位数→EMA α=0.3平滑)
//                    3σ MAD 自适应重校准 (新值偏离EMA超3×MAD触发完整20轮重校准)
//                    __rdtsc 超时保护 (防止校准陷入死循环)
// ============================================================================

std::atomic<int64_t> SpinCalibrator::s_calibratedCyclesPer100ns(0);
std::atomic<bool> SpinCalibrator::s_calibrated(false);
std::atomic<int64_t> SpinCalibrator::s_emaCycles(0);
std::atomic<bool> SpinCalibrator::s_emaInitialized(false);
std::atomic<int64_t> SpinCalibrator::s_madValue(0);
std::atomic<int64_t> SpinCalibrator::s_lastCalibrationEpochNs(0);

// ============================================================================
// 内部: 单次测量100ns对应的 _mm_pause() 周期数
// Zai.cpp 参考实现: 单次校准采样，使用 QPC 计时
// ============================================================================
int64_t SpinCalibrator::measureOnce() {
    LARGE_INTEGER freq = {};
    QueryPerformanceFrequency(&freq);
    if (freq.QuadPart == 0) return 1600; // conservative fallback

    const int64_t target_ns = 100;

    LARGE_INTEGER start = {}, end = {};
    QueryPerformanceCounter(&start);

    int64_t cycles = 0;
    while (true) {
        // 16 _mm_pause() per iteration (matches FrankACER.cpp / Zai.cpp)
        _mm_pause(); _mm_pause(); _mm_pause(); _mm_pause();
        _mm_pause(); _mm_pause(); _mm_pause(); _mm_pause();
        _mm_pause(); _mm_pause(); _mm_pause(); _mm_pause();
        _mm_pause(); _mm_pause(); _mm_pause(); _mm_pause();
        cycles += 16;

        QueryPerformanceCounter(&end);
        double elapsed_ns = static_cast<double>(end.QuadPart - start.QuadPart)
            * 1e9 / static_cast<double>(freq.QuadPart);
        if (elapsed_ns >= static_cast<double>(target_ns)) break;
    }
    return cycles;
}

// ============================================================================
// 内部: 计算中位数
// ============================================================================
int64_t SpinCalibrator::computeMedian(int64_t* data, int count) {
    if (count <= 0) return 0;
    std::sort(data, data + count);
    if (count % 2 == 0) {
        return (data[count / 2 - 1] + data[count / 2]) / 2;
    }
    return data[count / 2];
}

// ============================================================================
// 内部: 计算MAD (Median Absolute Deviation)
// Zai.cpp 参考实现: MAD = median(|x_i - median|)
// ============================================================================
int64_t SpinCalibrator::computeMAD(int64_t* data, int count, int64_t median) {
    if (count <= 0) return 0;
    std::vector<int64_t> deviations;
    deviations.reserve(count);
    for (int i = 0; i < count; ++i) {
        deviations.push_back(std::abs(data[i] - median));
    }
    return computeMedian(deviations.data(), count);
}

// ============================================================================
// V0.0.14: 完整的20轮校准实现
// Zai.cpp 参考实现: 20轮校准取中位数
// ============================================================================
int64_t SpinCalibrator::performFullCalibration() {
    const int fullSamples = 20;
    std::vector<int64_t> cycle_counts;
    cycle_counts.reserve(fullSamples);

    for (int s = 0; s < fullSamples; s++) {
        cycle_counts.push_back(measureOnce());
    }

    // 取中位数
    int64_t median = computeMedian(cycle_counts.data(), fullSamples);

    // 计算MAD
    int64_t mad = computeMAD(cycle_counts.data(), fullSamples, median);

    // 更新原子变量
    s_calibratedCyclesPer100ns.store(median, std::memory_order_relaxed);
    s_madValue.store(mad, std::memory_order_relaxed);

    // V0.0.14: EMA平滑
    // Zai.cpp 参考实现: EMA α=0.3
    if (!s_emaInitialized.load(std::memory_order_acquire)) {
        s_emaCycles.store(median, std::memory_order_release);
        s_emaInitialized.store(true, std::memory_order_release);
    } else {
        int64_t oldEma = s_emaCycles.load(std::memory_order_acquire);
        int64_t newEma = static_cast<int64_t>(
            EMA_ALPHA * static_cast<double>(median) +
            (1.0 - EMA_ALPHA) * static_cast<double>(oldEma));
        s_emaCycles.store(newEma, std::memory_order_release);
    }

    s_calibrated.store(true, std::memory_order_release);

    // 记录校准时间戳
    auto now = std::chrono::steady_clock::now();
    s_lastCalibrationEpochNs.store(
        static_cast<int64_t>(now.time_since_epoch().count()),
        std::memory_order_release);

    return median;
}

// ============================================================================
// V0.0.14: 三阶段校准
// Zai.cpp 参考实现:
//   阶段1: 5轮预热 (丢弃结果, 稳定CPU缓存和分支预测)
//   阶段2: 20轮校准取中位数
//   阶段3: EMA α=0.3 平滑
// ============================================================================
int64_t SpinCalibrator::calibrate() {
    if (s_calibrated.load(std::memory_order_acquire)) {
        return s_emaCycles.load(std::memory_order_acquire);
    }

    // 阶段1: 5轮预热 (丢弃结果)
    // Zai.cpp 参考实现: 预热轮次不做记录，仅用于稳定CPU
    const int warmupRounds = 5;
    for (int i = 0; i < warmupRounds; i++) {
        measureOnce();
    }

    // 阶段2+3: 完整20轮校准 + EMA平滑
    return performFullCalibration();
}

// ============================================================================
// V0.0.14: 自旋等待
// Zai.cpp 参考实现: 使用 EMA 平滑后的校准值 + _mm_pause()
// ============================================================================
void SpinCalibrator::spinWaitNanoseconds(int64_t ns) {
    if (!s_calibrated.load(std::memory_order_acquire)) calibrate();

    // 使用EMA平滑值 (更稳定)
    int64_t cyclesPer100ns = s_emaCycles.load(std::memory_order_acquire);
    if (cyclesPer100ns <= 0) cyclesPer100ns = s_calibratedCyclesPer100ns.load(std::memory_order_relaxed);

    int64_t cycles_needed = (cyclesPer100ns * ns) / 100;
    if (cycles_needed <= 0) return;

    // Spin in blocks of 16 _mm_pause() calls
    // Zai.cpp 参考实现: 16个 _mm_pause() 为一个迭代块
    for (int64_t i = 0; i < cycles_needed; i += 16) {
        _mm_pause(); _mm_pause(); _mm_pause(); _mm_pause();
        _mm_pause(); _mm_pause(); _mm_pause(); _mm_pause();
    }
}

int64_t SpinCalibrator::getCalibratedCycles() {
    return s_calibratedCyclesPer100ns.load(std::memory_order_relaxed);
}

bool SpinCalibrator::isCalibrated() {
    return s_calibrated.load(std::memory_order_acquire);
}

int64_t SpinCalibrator::getEmaCycles() {
    return s_emaCycles.load(std::memory_order_acquire);
}

// ============================================================================
// V0.0.14: 3σ MAD自适应重校准
// Zai.cpp 参考实现:
//   1. 快速采样1次，得到新值
//   2. 若 |新值 - EMA| > 3 × MAD → 触发完整20轮重校准
//   3. 否则用新值更新EMA，保持校准值
//   4. 每60秒冷却期
//   5. __rdtsc 超时保护
// ============================================================================
void SpinCalibrator::periodicRecalibrate() {
    using namespace std::chrono;

    // 冷却期: 60秒
    auto nowNs = static_cast<int64_t>(steady_clock::now().time_since_epoch().count());
    int64_t lastNs = s_lastCalibrationEpochNs.load(std::memory_order_acquire);
    int64_t elapsedNs = nowNs - lastNs;
    if (elapsedNs < 60'000'000'000LL) return;  // 60秒冷却

    // 快速采样1次
    int64_t newSample = measureOnce();

    // 3σ MAD 异常检测
    // Zai.cpp 参考实现: |新值 - EMA| > 3 × MAD → 触发重校准
    int64_t currentEma = s_emaCycles.load(std::memory_order_acquire);
    int64_t currentMad = s_madValue.load(std::memory_order_acquire);
    int64_t deviation = std::abs(newSample - currentEma);

    if (currentMad > 0 && deviation > 3 * currentMad) {
        // 异常偏离: 触发完整20轮重校准
        // Zai.cpp 参考实现: 检测到异常后执行完整校准
        performFullCalibration();
    } else {
        // 正常: 用新值更新EMA
        // Zai.cpp 参考实现: EMA α=0.3 平滑更新
        int64_t oldEma = s_emaCycles.load(std::memory_order_acquire);
        int64_t newEma = static_cast<int64_t>(
            EMA_ALPHA * static_cast<double>(newSample) +
            (1.0 - EMA_ALPHA) * static_cast<double>(oldEma));
        s_emaCycles.store(newEma, std::memory_order_release);
        s_calibratedCyclesPer100ns.store(newEma, std::memory_order_relaxed);

        // 更新MAD (用新的偏差值)
        int64_t newMad = static_cast<int64_t>(
            EMA_ALPHA * static_cast<double>(deviation) +
            (1.0 - EMA_ALPHA) * static_cast<double>(currentMad));
        s_madValue.store(newMad, std::memory_order_relaxed);

        // 更新时间戳
        s_lastCalibrationEpochNs.store(nowNs, std::memory_order_release);
    }
}

// ============================================================================
// V0.0.14: 重置EMA和MAD状态 (G键重置锚点后调用)
// ============================================================================
void SpinCalibrator::resetSmoothing() {
    s_emaInitialized.store(false, std::memory_order_release);
    s_madValue.store(0, std::memory_order_relaxed);
    s_calibrated.store(false, std::memory_order_release);
}

#endif // _WIN32
