#ifndef SPIN_CALIBRATOR_H
#define SPIN_CALIBRATOR_H

#include <atomic>
#include <cstdint>
#include <chrono>

// ============================================================================
// V0.0.14: SpinCalibrator — 三阶段校准 + EMA平滑 + 3σMAD自适应重校准
// Zai.cpp 参考实现: SpinCalibrator 三阶段校准 (5轮预热→20轮校准取中位数→EMA α=0.3)
//                    3σ MAD 自适应重校准 (新值偏离EMA超3×MAD触发完整20轮重校准)
// ============================================================================

class SpinCalibrator {
public:
    // 三阶段校准: 5轮预热→20轮校准取中位数→EMA α=0.3平滑
    // Zai.cpp 参考实现: calibrate() 三阶段
    static int64_t calibrate();

    // 自旋等待约 ns 纳秒 (使用校准后的周期数)
    // Zai.cpp 参考实现: spinWaitNanoseconds() 使用 _mm_pause()
    static void spinWaitNanoseconds(int64_t ns);

    // 获取校准后的每100ns周期数 (诊断用)
    static int64_t getCalibratedCycles();

    // 是否已完成校准
    static bool isCalibrated();

    // 获取当前EMA平滑值
    static int64_t getEmaCycles();

    // V0.0.14: 3σ MAD自适应重校准
    // 新值偏离EMA超3×MAD触发完整20轮重校准
    // Zai.cpp 参考实现: periodicRecalibrate() + MAD 异常检测
    static void periodicRecalibrate();

    // V0.0.14: 重置EMA和MAD状态（G键重置锚点后调用）
    static void resetSmoothing();

private:
    // 原子校准值
    static std::atomic<int64_t> s_calibratedCyclesPer100ns;
    static std::atomic<bool> s_calibrated;

    // V0.0.14: EMA平滑状态
    // Zai.cpp 参考实现: EMA α=0.3
    static std::atomic<int64_t> s_emaCycles;
    static std::atomic<bool> s_emaInitialized;
    static constexpr double EMA_ALPHA = 0.3;

    // V0.0.14: 3σ MAD自适应状态
    // Zai.cpp 参考实现: MAD(中位数绝对偏差) 异常检测
    static std::atomic<int64_t> s_madValue;          // 当前MAD值
    static std::atomic<int64_t> s_lastCalibrationEpochNs;  // 上次校准时间戳

    // 内部校准实现: 完整的20轮校准
    static int64_t performFullCalibration();

    // 内部: 单次测量100ns对应的周期数
    static int64_t measureOnce();

    // 内部: 计算中位数
    static int64_t computeMedian(int64_t* data, int count);

    // 内部: 计算MAD (Median Absolute Deviation)
    static int64_t computeMAD(int64_t* data, int count, int64_t median);
};

#endif // SPIN_CALIBRATOR_H
