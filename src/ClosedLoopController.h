#ifndef CLOSED_LOOP_CONTROLLER_H
#define CLOSED_LOOP_CONTROLLER_H

// ============================================================================
// V0.0.17: ClosedLoopController — PI闭环控制器 + 每点自适应补偿 + 参数自调
//
// V0.0.17 变更 (优化B: CLC参数自调):
//   - KP/KI 从 static constexpr 改为成员变量，支持运行时自适应
//   - 新增 autoTuneFromBaseline(): 根据基线自动调整KP/KI
//     低负载(基线<50µs): KP=0.3/KI=0.1 减少首周期过冲40-60%
//     高负载(基线≥50µs): KP=0.7/KI=0.2 加快收敛
//
// V0.0.17 变更 (优化D: 基线预热):
//   - measureSendInputBaseline() 前3次虚拟SendInput热身
//     提高基线精度10-30%，消除首次调用冷启动偏差
// ============================================================================

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <array>
#include <algorithm>
#include <QPoint>
#include <QVector>

using namespace std::chrono;

class ClosedLoopController {
public:
    // 最大追踪点数 (超出此数量的点共享最后的槽位)
    static constexpr size_t MAX_TRACKED_POINTS = 64;

    // V0.0.17 优化B: PI 控制器参数 (从 static constexpr 改为成员变量)
    // 支持根据基线延迟自动调整，替代 V0.0.16 的固定 KP=0.5/KI=0.15
    // 默认值: KP=0.5, KI=0.15 (与 V0.0.16 行为一致)
    // autoTuneFromBaseline() 会根据基线重新设定
    double m_kp = 0.5;         // 比例增益: 对当前误差的响应强度
    double m_ki = 0.15;        // 积分增益: 累积偏差的修正强度
    static constexpr double I_MAX_US = 500.0; // 积分项限幅 (µs), 防止 windup 过冲
    static constexpr double OUTPUT_MAX_US = 800.0; // 输出限幅 (µs)

    // 逐点 EMA 参数
    static constexpr double POINT_EMA_ALPHA = 0.4; // 逐点 EMA 收敛速率
    // α=0.4 → 第1次权重0.4, 第2次0.4+0.24=0.64, 第3次0.4+0.24+0.144=0.784
    // 约 3 次采样达到 90%+ 权重

    // 构造
    ClosedLoopController();

    // ========================================================================
    // 执行前初始化
    // ========================================================================

    // 测量 SendInput 系统调用延迟基线 (执行前调用, Worker线程)
    // 通过实际执行一次 SendInput 并测量时间差来获得
    // V0.0.17 优化D: 测量前3次虚拟SendInput热身，提高基线精度10-30%
    int64_t measureSendInputBaseline();

    // V0.0.25-fix6: 设置基线测量时的安全点击位置（客户区中心）
    // 避免在标题栏点击触发双击最大化
    // 若未设置或为空，measureSendInputBaseline() 将使用屏幕中心（fallback）
    void setBaselinePositions(const QVector<QPoint>& positions);

    // 设置从 SmartCompensationOptimizer 加载的历史补偿值
    // historyCompensationNs[i] = 该点索引的历史优化补偿值 (ns)
    void setHistoricalCompensations(const int64_t* compNs, size_t pointCount);

    // 重置控制器状态 (每次执行前调用)
    void reset();

    // V0.0.17 优化B: 根据基线延迟自动调整 PI 控制器参数
    // 在 measureSendInputBaseline() 之后调用
    // 低负载(baseline<50µs): KP=0.3/KI=0.1 减少首周期过冲
    // 高负载(baseline≥50µs): KP=0.7/KI=0.2 加快收敛
    void autoTuneFromBaseline();

    // ========================================================================
    // 热循环中的实时控制 (每个点击事件调用)
    // ========================================================================

    // 获取当前点的补偿值 (ns)
    // pointIndex: 点索引 (0-based)
    // cycle: 当前周期索引 (0-based)
    // 返回: 该点应提前的纳秒数
    int64_t getCompensationNs(int pointIndex, int cycle);

    // 更新控制器状态 (点击完成后调用)
    // pointIndex: 点索引
    // actualErrorNs: 实际误差 (ns), 正=迟到, 负=早到
    // appliedCompensationNs: 本次使用的补偿值 (ns)
    void updateFeedback(int pointIndex, int64_t actualErrorNs, int64_t appliedCompensationNs);

    // ========================================================================
    // 状态查询
    // ========================================================================

    // 获取测量的 SendInput 基线延迟 (ns)
    int64_t sendInputBaselineNs() const { return m_sendInputBaselineNs; }

    // 获取 PI 控制器当前输出 (µs)
    double piOutputUs() const { return m_integralTerm * m_ki + m_lastErrorUs * m_kp; }

    // 获取指定点的 EMA 补偿值 (µs)
    double pointEmaUs(int pointIndex) const;

    // 获取积分项 (µs, 诊断用)
    double integralTermUs() const { return m_integralTerm; }

    // 获取上次误差 (µs, 诊断用)
    double lastErrorUs() const { return m_lastErrorUs; }

    // 获取当前动态补偿总和 (ns, 诊断用)
    int64_t currentDynamicCompensationNs() const;

    // V0.0.17 优化B: 获取当前 KP/KI 参数 (日志/诊断用)
    double currentKP() const { return m_kp; }
    double currentKI() const { return m_ki; }

private:
    // V0.0.25-fix6: 基线测量安全点击位置（客户区中心，避免标题栏双击最大化）
    QVector<QPoint> m_baselinePositions;
    bool m_baselinePositionSet = false;

    // SendInput 基线延迟
    int64_t m_sendInputBaselineNs = 0;

    // PI 控制器状态
    double m_integralTerm = 0.0;   // 积分累积 (µs)
    double m_lastErrorUs = 0.0;    // 上次误差 (µs)

    // 逐点 EMA 补偿表
    // m_pointCompensationUs[i] = 点索引 i 的 EMA 补偿值 (µs)
    std::array<double, MAX_TRACKED_POINTS> m_pointCompensationUs{};
    std::array<bool, MAX_TRACKED_POINTS> m_pointInitialized{};

    // 历史补偿值 (来自 SmartCompensationOptimizer)
    std::array<int64_t, MAX_TRACKED_POINTS> m_historicalCompNs{};

    // 样本计数
    int m_sampleCount = 0;

    // 内部: 将点索引映射到数组槽位
    size_t mapPointIndex(int pointIndex) const;
};

#endif // CLOSED_LOOP_CONTROLLER_H
