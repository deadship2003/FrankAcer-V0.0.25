#ifndef SYSTEM_CLOCK_MONITOR_H
#define SYSTEM_CLOCK_MONITOR_H

#include <QObject>
#include <QThread>
#include <QMutex>
#include <atomic>
#include <chrono>
#include <functional>

// Monitors system clock for sudden jumps (>2 seconds)
// Ported from FrankACER.cpp SystemClockMonitor (Lines 1642-1699)
// Fires callback when clock adjustment detected (NTP sync, manual change, etc.)
//
// Detection method: Compare elapsed wall-clock time (system_clock) vs
// monotonic time (steady_clock) across each check interval.
// If system_clock deviates from steady_clock by > threshold, a clock
// adjustment occurred (e.g., NTP sync jumped the system clock forward/back).
class SystemClockMonitor : public QObject {
    Q_OBJECT
public:
    explicit SystemClockMonitor(QObject *parent = nullptr);
    ~SystemClockMonitor();

    // Non-copyable
    SystemClockMonitor(const SystemClockMonitor&) = delete;
    SystemClockMonitor& operator=(const SystemClockMonitor&) = delete;

    void start();
    void stop();
    bool isRunning() const { return m_running.load(); }

    // Reset the adjustment flag after handling
    void resetAdjustmentFlag() { m_clockAdjusted.store(false); }
    bool isClockAdjusted() const { return m_clockAdjusted.load(); }

signals:
    // Emitted when a clock jump > 2 seconds is detected
    void clockAdjustmentDetected();

private:
    void monitorLoop();

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_clockAdjusted{false};
    QThread* m_thread = nullptr;

    using steady_clock = std::chrono::steady_clock;
    using system_clock = std::chrono::system_clock;
    steady_clock::time_point m_lastSteadyTime;
    system_clock::time_point m_lastSystemTime;

    static constexpr int DRIFT_THRESHOLD_SECONDS = 2;
    static constexpr int CHECK_INTERVAL_MS = 1000;
};

#endif // SYSTEM_CLOCK_MONITOR_H
