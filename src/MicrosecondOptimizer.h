#ifndef MICROSECOND_OPTIMIZER_H
#define MICROSECOND_OPTIMIZER_H

// MicrosecondOptimizer — matches FrankACER.cpp MicrosecondOptimizer class (lines 1300-1388)
// Optimizes system settings for microsecond-precision timing:
// - Pin WORKER THREAD to dedicated CPU core (thread-level, not process-level)
// - Set REALTIME_PRIORITY_CLASS + THREAD_PRIORITY_TIME_CRITICAL
// - Call timeBeginPeriod for ~1ms timer resolution
// - Call NtSetTimerResolution for ~0.5ms resolution
// - Prevent system sleep (ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED)
//
// Usage:
//   MicrosecondOptimizer opt;
//   opt.optimizeForExecution();
//   // ... do precise timing work ...
//   opt.restoreSettings();
//
// IMPORTANT: Must be created and used on the SAME thread that does the timing work.
// The optimizer affects GetCurrentThread() which is the calling thread.
// Thread-level affinity (SetThreadAffinityMask) is used instead of process-level
// to avoid freezing the UI thread on other cores.
// For GUI apps, create a new instance in the worker thread, not the UI thread.

class MicrosecondOptimizer {
public:
    MicrosecondOptimizer();
    ~MicrosecondOptimizer();

    // Non-copyable
    MicrosecondOptimizer(const MicrosecondOptimizer&) = delete;
    MicrosecondOptimizer& operator=(const MicrosecondOptimizer&) = delete;

    // Apply all optimizations (call on worker thread before execution)
    void optimizeForExecution();

    // Restore original settings (call on same thread after execution)
    void restoreSettings();

    // Check if currently optimized
    bool isOptimized() const { return m_optimized; }

    // Static: set the dedicated CPU core index (default: 2, matching FrankACER.cpp)
    static void setDedicatedCore(int core) { s_dedicatedCore = core; }
    static int dedicatedCore() { return s_dedicatedCore; }

private:
    void* m_originalAffinity = nullptr; // DWORD_PTR stored as void* for portability
    void* m_hProcess = nullptr;
    void* m_hThread = nullptr;    // Worker thread handle for thread-level affinity
    unsigned int m_originalPriority = 0;
    unsigned long m_originalTimerResolution = 0;
    unsigned int m_originalExecutionState = 0;
    bool m_optimized = false;

    // NtSetTimerResolution function pointers (loaded from ntdll.dll)
    void* m_pNtSetTimerResolution = nullptr;
    void* m_pNtQueryTimerResolution = nullptr;
    void* m_hNtdll = nullptr;

    static int s_dedicatedCore;
};

#endif // MICROSECOND_OPTIMIZER_H
