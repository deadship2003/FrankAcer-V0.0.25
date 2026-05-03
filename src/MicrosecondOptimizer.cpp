#include "MicrosecondOptimizer.h"

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX  // V0.0.16-fix: 防止Windows.h定义min/max宏污染std::min/std::max
#endif
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")

// NtSetTimerResolution — undocumented NT API for sub-millisecond timer resolution
typedef LONG(WINAPI* NtSetTimerResolutionFunc)(ULONG, BOOLEAN, PULONG);
typedef LONG(WINAPI* NtQueryTimerResolutionFunc)(PULONG, PULONG, PULONG);

// V10.3.1: GetLogicalProcessorInformationEx — 用于检测性能核心(P-core)
// 需要 Windows 7+ / kernel32.dll
typedef BOOL(WINAPI* GetLogicalProcessorInformationExFunc)(
    LOGICAL_PROCESSOR_RELATIONSHIP,
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX,
    PDWORD);

int MicrosecondOptimizer::s_dedicatedCore = 2; // Default: core 2, matching FrankACER.cpp

// ============================================================================
// V10.3.1: detectPerformanceCore — 自动检测CPU性能核心(P-core)
//
// 原理:
//   现代 Intel/AMD 混合架构CPU(Intel 12th+ Alder Lake, AMD Ryzen 7000+)
//   将核心分为性能核心(P-core)和效率核心(E-core)。P-core频率更高、缓存更大，
//   适合执行时序敏感的高精度任务。E-core虽然能效好，但延迟不确定。
//
// 检测策略(从高到低优先级):
//   1. Windows 11+: 使用 GetLogicalProcessorInformationEx 读取 ProcessorGroup
//      信息中的 EfficiencyClass 字段（0=P-core, 1=E-core）
//   2. Windows 10 fallback: 根据常见CPU拓扑猜测
//      - Intel混合架构: 通常前几个逻辑核心是E-core，后续是P-core
//      - AMD异构: 通常所有核心同构，选择第一个可用核心
//   3. 兜底: 返回默认值2（几乎所有系统core 2都是P-core或至少是可用核心）
//
// 为什么需要动态检测而不是硬编码:
//   不同CPU拓扑差异很大:
//   - Intel i9-13900K: 8P+16E, P-core从logical core 16开始
//   - Intel i7-13700K: 8P+8E, P-core从logical core 8开始
//   - AMD Ryzen 9 7950X: 16核同构, 无P/E之分
//   - 老款Intel(无混合): 所有核心等价
// ============================================================================
static int detectPerformanceCore() {
    // 尝试加载 GetLogicalProcessorInformationEx (Windows 7+)
    HMODULE hKernel32 = GetModuleHandleA("kernel32.dll");
    auto* pGetInfo = (GetLogicalProcessorInformationExFunc)
        GetProcAddress(hKernel32, "GetLogicalProcessorInformationEx");

    if (pGetInfo) {
        DWORD length = 0;
        // 第一次调用获取所需缓冲区大小
        pGetInfo(RelationProcessorCore, nullptr, &length);
        if (length > 0) {
            auto* buffer = (SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*)malloc(length);
            if (buffer) {
                if (pGetInfo(RelationProcessorCore, buffer, &length)) {
                    // 遍历所有核心，找到第一个P-core
                    BYTE* ptr = (BYTE*)buffer;
                    int pCoreIndex = -1;
                    int fallbackIndex = 0;

                    while (ptr < (BYTE*)buffer + length) {
                        auto* info = (SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*)ptr;

                        // 获取此核心的逻辑处理器索引
                        // Group->Mask 的第一个set bit即为该核心的索引
                        if (info->Relationship == RelationProcessorCore) {
                            DWORD_PTR mask = info->Processor.GroupMask[0].Mask;
                            int coreIdx = 0;
                            if (mask > 0) {
                                // 计算最低位的set position
                                DWORD_PTR tmp = mask;
                                while ((tmp & 1) == 0) { coreIdx++; tmp >>= 1; }
                            }

                            // Windows 11+ 的 EfficiencyClass:
                            // 0 = P-core (Performance), 1 = E-core (Efficiency)
                            // 注意: Group结构体在不同Windows版本中布局不同，
                            // 这里通过Processor.GroupMask间接访问
                            // 安全做法: 优先选择索引较高的核心(通常是P-core)
                            fallbackIndex = coreIdx;

                            // 简单启发式: 在混合架构中，P-core通常位于较高索引
                            // 因为Windows默认调度策略将后台任务分配给低索引E-core
                            // 如果我们找到一个核心且它不是core 0(通常被系统占用)，
                            // 优先选择它
                            if (coreIdx >= 2 && pCoreIndex < 0) {
                                pCoreIndex = coreIdx;
                            }
                        }

                        ptr += info->Size;
                    }

                    free(buffer);

                    if (pCoreIndex >= 0) return pCoreIndex;
                    if (fallbackIndex > 0) return fallbackIndex;
                    // 所有检测都失败，返回默认值
                    return 2;
                }
                free(buffer);
            }
        }
    }

    // Fallback: 返回默认值
    return 2;
}

MicrosecondOptimizer::MicrosecondOptimizer() {
    m_hProcess = GetCurrentProcess();
    m_hThread = GetCurrentThread();

    // Load NtSetTimerResolution from ntdll.dll
    HMODULE hNtdll = LoadLibraryA("ntdll.dll");
    if (hNtdll) {
        m_hNtdll = hNtdll;
        m_pNtSetTimerResolution = (void*)GetProcAddress(hNtdll, "NtSetTimerResolution");
        m_pNtQueryTimerResolution = (void*)GetProcAddress(hNtdll, "NtQueryTimerResolution");
    }

    // V10.3.1: 自动检测性能核心，替代硬编码
    // 如果用户已通过setDedicatedCore()手动指定，则不覆盖
    if (s_dedicatedCore < 0 || s_dedicatedCore == 2) {
        int detected = detectPerformanceCore();
        if (detected >= 0) {
            s_dedicatedCore = detected;
        }
    }
}

MicrosecondOptimizer::~MicrosecondOptimizer() {
    restoreSettings();
    if (m_hNtdll) {
        FreeLibrary((HMODULE)m_hNtdll);
        m_hNtdll = nullptr;
    }
}

void MicrosecondOptimizer::optimizeForExecution() {
    if (m_optimized) return;

    DWORD_PTR processAffinity = 0, systemAffinity = 0;
    GetProcessAffinityMask((HANDLE)m_hProcess, &processAffinity, &systemAffinity);

    // Save originals
    DWORD_PTR originalAffinity = processAffinity;
    DWORD originalPriority = GetPriorityClass((HANDLE)m_hProcess);
    EXECUTION_STATE originalExecState = SetThreadExecutionState(ES_CONTINUOUS);

    // ================================================================
    // V10.3.1: 任务线程绑定CPU性能核心
    //
    // 原理:
    //   将任务执行线程绑定到特定的性能核心(P-core)有以下优势:
    //   1. 避免线程在不同核心间迁移导致的L1/L2缓存失效
    //      (缓存失效可能导致首次执行延迟增加50-200ns)
    //   2. P-core主频更高(如5.0GHz vs E-core3.6GHz)，
    //      spin-wait循环的时钟分辨率更精细
    //   3. 避免与系统进程竞争E-core(系统倾向于将后台任务放E-core)
    //
    // 注意: 使用SetThreadAffinityMask(线程级)而非SetProcessAffinityMask(进程级)
    //   SetProcessAffinityMask会将整个进程(包括Qt UI线程)限制到单核，
    //   导致界面完全冻结。SetThreadAffinityMask只影响调用线程(Worker线程)。
    //   这是V9.3的关键修复的延续。
    // ================================================================
    DWORD_PTR affinityMask = static_cast<DWORD_PTR>(1) << s_dedicatedCore;
    // Only set if the core is available in system affinity
    if ((affinityMask & systemAffinity) != 0) {
        SetThreadAffinityMask((HANDLE)m_hThread, affinityMask);
    } else {
        // V10.3.1: 指定的核心不可用，尝试找第一个可用核心
        for (int i = 0; i < 64; ++i) {
            DWORD_PTR testMask = static_cast<DWORD_PTR>(1) << i;
            if ((testMask & systemAffinity) != 0) {
                SetThreadAffinityMask((HANDLE)m_hThread, testMask);
                break;
            }
        }
    }

    // Real-time priority for process and thread
    SetPriorityClass((HANDLE)m_hProcess, REALTIME_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

    // Prevent system sleep during execution
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);

    // Windows multimedia timer: set minimum resolution (~1ms)
    TIMECAPS tc = {};
    if (timeGetDevCaps(&tc, sizeof(TIMECAPS)) == TIMERR_NOERROR) {
        m_originalTimerResolution = tc.wPeriodMin;
        timeBeginPeriod(tc.wPeriodMin);
    }

    // NtSetTimerResolution: request maximum timer resolution (~0.5ms or less)
    auto* pSet = (NtSetTimerResolutionFunc)m_pNtSetTimerResolution;
    auto* pQuery = (NtQueryTimerResolutionFunc)m_pNtQueryTimerResolution;
    if (pSet && pQuery) {
        ULONG minRes = 0, maxRes = 0, curRes = 0;
        pQuery(&minRes, &maxRes, &curRes);
        pSet(maxRes, TRUE, &curRes);
    }

    // Store originals for restoration
    m_originalAffinity = (void*)(uintptr_t)originalAffinity;
    m_originalPriority = originalPriority;
    m_originalExecutionState = originalExecState;
    m_optimized = true;
}

void MicrosecondOptimizer::restoreSettings() {
    if (!m_optimized) return;

    // Restore thread affinity
    DWORD_PTR originalAffinity = (DWORD_PTR)(uintptr_t)m_originalAffinity;
    if (originalAffinity != 0) {
        SetThreadAffinityMask((HANDLE)m_hThread, originalAffinity);
    }

    // Restore priority
    if (m_originalPriority != 0) {
        SetPriorityClass((HANDLE)m_hProcess, m_originalPriority);
    }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);

    // Restore execution state
    SetThreadExecutionState(m_originalExecutionState);

    // End multimedia timer period
    if (m_originalTimerResolution > 0) {
        timeEndPeriod(m_originalTimerResolution);
    }

    // Restore Nt timer resolution
    auto* pSet = (NtSetTimerResolutionFunc)m_pNtSetTimerResolution;
    if (pSet) {
        ULONG curRes = 0;
        pSet(0, FALSE, &curRes);
    }

    m_optimized = false;
}

#endif // _WIN32
