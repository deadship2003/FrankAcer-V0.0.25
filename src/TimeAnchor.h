#ifndef TIME_ANCHOR_H
#define TIME_ANCHOR_H

// ============================================================================
// V0.0.14: TimeAnchor — 启动时一次性采样 steady_clock + system_clock 锁定锚点
// Zai.cpp 参考实现: TimeAnchor 类 (启动采样 + G键重置)
//
// 设计理念:
//   steady_clock 是单调递增时钟，不受系统时间调整影响，是精确等待的基础。
//   system_clock 受 NTP/用户手动调整影响，可能跳变。
//   旧方案 (V0.0.13): CoreEngine::systemToSteady() 使用 static const anchor，
//     首次调用时锁定，之后无法更新。
//   新方案 (V0.0.14): TimeAnchor 使用原子存储锚点，支持 G 键重置，
//     所有时间转换统一走 TimeAnchor。
//
// 线程安全:
//   - s_anchorSteady / s_anchorSystem 使用 std::atomic 存储
//   - reset() 和 query*() 可从任意线程调用
//   - reset() 使用 memory_order_release，query*() 使用 memory_order_acquire
// ============================================================================

#include <atomic>
#include <chrono>

using namespace std::chrono;

class TimeAnchor {
public:
    // 初始化锚点：同时采样 steady_clock 和 system_clock
    // Zai.cpp 参考实现: TimeAnchor() 构造函数中一次性采样
    static void init() {
        auto steady = steady_clock::now();
        auto system = system_clock::now();
        s_anchorSteady.store(
            steady.time_since_epoch().count(),
            std::memory_order_release);
        s_anchorSystem.store(
            system.time_since_epoch().count(),
            std::memory_order_release);
        s_initialized.store(true, std::memory_order_release);
    }

    // G键重置锚点：重新采样两个时钟
    // Zai.cpp 参考实现: TimeAnchor::reset() 方法
    static void reset() {
        auto steady = steady_clock::now();
        auto system = system_clock::now();
        s_anchorSteady.store(
            steady.time_since_epoch().count(),
            std::memory_order_release);
        s_anchorSystem.store(
            system.time_since_epoch().count(),
            std::memory_order_release);
    }

    // system_clock → steady_clock 转换
    // Zai.cpp 参考实现: querySteadyToSystem() 逆方向
    static steady_clock::time_point systemToSteady(const system_clock::time_point& systemTp) {
        auto anchorSteady = steady_clock::duration(
            s_anchorSteady.load(std::memory_order_acquire));
        auto anchorSystem = system_clock::duration(
            s_anchorSystem.load(std::memory_order_acquire));

        auto delta = systemTp - system_clock::time_point(anchorSystem);
        return steady_clock::time_point(anchorSteady) +
               duration_cast<steady_clock::duration>(delta);
    }

    // steady_clock → system_clock 转换
    // Zai.cpp 参考实现: querySystemToSteady() 逆方向
    static system_clock::time_point steadyToSystem(const steady_clock::time_point& steadyTp) {
        auto anchorSteady = steady_clock::duration(
            s_anchorSteady.load(std::memory_order_acquire));
        auto anchorSystem = system_clock::duration(
            s_anchorSystem.load(std::memory_order_acquire));

        auto delta = steadyTp - steady_clock::time_point(anchorSteady);
        return system_clock::time_point(anchorSystem) +
               duration_cast<system_clock::duration>(delta);
    }

    static bool isInitialized() {
        return s_initialized.load(std::memory_order_acquire);
    }

private:
    // 原子存储锚点的 epoch 纳秒值
    // Zai.cpp 参考实现: atomic<time_point> 存储
    static std::atomic<int64_t> s_anchorSteady;  // steady_clock epoch nanos
    static std::atomic<int64_t> s_anchorSystem;  // system_clock epoch nanos
    static std::atomic<bool> s_initialized;
};

// 静态成员定义
inline std::atomic<int64_t> TimeAnchor::s_anchorSteady{0};
inline std::atomic<int64_t> TimeAnchor::s_anchorSystem{0};
inline std::atomic<bool> TimeAnchor::s_initialized{false};

#endif // TIME_ANCHOR_H
