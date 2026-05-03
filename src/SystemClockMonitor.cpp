#include "SystemClockMonitor.h"
#include <QThread>
#include <cmath>

SystemClockMonitor::SystemClockMonitor(QObject *parent) : QObject(parent) {
    m_lastSteadyTime = std::chrono::steady_clock::now();
    m_lastSystemTime = std::chrono::system_clock::now();
}

SystemClockMonitor::~SystemClockMonitor() {
    stop();
}

void SystemClockMonitor::start() {
    if (m_running.load()) return;

    // Safety: clean up any previous thread (shouldn't happen, but defensive)
    if (m_thread) {
        m_thread->wait(1000);
        m_thread->deleteLater();
        m_thread = nullptr;
    }

    m_running.store(true);
    m_lastSteadyTime = std::chrono::steady_clock::now();
    m_lastSystemTime = std::chrono::system_clock::now();

    m_thread = QThread::create([this]() {
        monitorLoop();
    });

    if (m_thread) {
        m_thread->start();
    }
}

void SystemClockMonitor::stop() {
    m_running.store(false);
    if (m_thread) {
        if (m_thread->isRunning()) {
            m_thread->wait(3000);
        }
        m_thread->deleteLater();
        m_thread = nullptr;
    }
}

void SystemClockMonitor::monitorLoop() {
    while (m_running.load()) {
        QThread::msleep(CHECK_INTERVAL_MS);

        auto currentSteadyTime = std::chrono::steady_clock::now();
        auto currentSystemTime = std::chrono::system_clock::now();

        // Calculate elapsed time using both clocks
        auto steadyElapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            currentSteadyTime - m_lastSteadyTime);
        auto systemElapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            currentSystemTime - m_lastSystemTime);

        // steady_clock is monotonic and unaffected by system time changes.
        // system_clock reflects wall-clock time and WILL jump if NTP adjusts it.
        // The difference between the two elapsed times reveals clock adjustments:
        //   If |systemElapsed - steadyElapsed| > threshold, the wall clock jumped.
        double diffMs = std::abs(
            static_cast<double>(systemElapsed.count()) -
            static_cast<double>(steadyElapsed.count()));

        if (diffMs > DRIFT_THRESHOLD_SECONDS * 1000.0) {
            m_clockAdjusted.store(true);
            emit clockAdjustmentDetected();
        }

        m_lastSteadyTime = currentSteadyTime;
        m_lastSystemTime = currentSystemTime;
    }
}
