#include <QApplication>
#include <QIcon>
#include "MainWindow.h"
#include "ConfigManager.h"
#include "EnhancedLogger.h"
#include "VersionInfo.h"
#include "TimeAnchor.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX  // V0.0.16-fix: 防止Windows.h定义min/max宏污染std::min/std::max
#endif
#include <windows.h>
#include <QDir>
#include <QDateTime>
#include <QFile>

// ============================================================================
// V0.0.14: NtSetTimerResolution — 设置系统定时器精度为硬件最小值
// Zai.cpp 参考实现: NtSetTimerResolution(硬件最小值, TRUE, &current)
// 将定时器精度从默认 15.6ms 降至 0.5ms 或 0.156ms (取决于硬件)
// 显著提高 Sleep() 精度, 减少等待超时误差
// ============================================================================
typedef NTSTATUS(NTAPI* NtSetTimerResolution_t)(
    ULONG DesiredResolution,
    BOOLEAN SetResolution,
    PULONG CurrentResolution
);

static void setTimerResolutionToMinimum() {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) ntdll = LoadLibraryW(L"ntdll.dll");
    if (!ntdll) return;

    auto NtSetTimerResolution = reinterpret_cast<NtSetTimerResolution_t>(
        GetProcAddress(ntdll, "NtSetTimerResolution"));
    if (!NtSetTimerResolution) return;

    // Zai.cpp 参考实现: 先查询最小分辨率，然后设置
    ULONG minRes = 0, maxRes = 0, curRes = 0;
    // NtSetTimerResolution 的分辨率单位是 100ns
    // 尝试设置 0.5ms = 5000 (100ns单位)
    ULONG desiredRes = 5000;  // 0.5ms in 100ns units
    NTSTATUS status = NtSetTimerResolution(desiredRes, TRUE, &curRes);
    if (status >= 0) {
        // 成功设置定时器精度
        double actualMs = static_cast<double>(curRes) / 10000.0;
        if (qApp) {
            qInfo() << "[TimerRes] NtSetTimerResolution set to" << actualMs << "ms";
        }
    }
}

// V0.0.3: SEH crash handler — catches access violations, stack overflows, etc.
// that C++ try/catch cannot handle. Writes crash info to crash.log.
LONG WINAPI FrankACERCrashHandler(EXCEPTION_POINTERS* excInfo) {
    DWORD code = excInfo->ExceptionRecord->ExceptionCode;
    void* addr = excInfo->ExceptionRecord->ExceptionAddress;

    QString crashMsg = QString("CRASH 0x%1 at %2")
        .arg(code, 0, 16)
        .arg(reinterpret_cast<quintptr>(addr), 0, 16);

    // Write to crash.log in application directory
    QString crashPath = QCoreApplication::applicationDirPath() + "/crash.log";
    QFile crashFile(crashPath);
    if (crashFile.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        QByteArray line = ("[" + QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz").toUtf8()
            + "] " + crashMsg.toUtf8() + "\n");
        crashFile.write(line);
        crashFile.close();
    }

    // Show a simple message box before termination
    QString title = QStringLiteral(FRANKACER_APP_NAME " Crash");
    QString detail = QStringLiteral("Exception: 0x%1\nAddress: %2\n\nCrash info saved to: %3")
        .arg(code, 0, 16)
        .arg(reinterpret_cast<quintptr>(addr), 0, 16)
        .arg(crashPath);
    MessageBoxW(nullptr, reinterpret_cast<LPCWSTR>(detail.utf16()),
                reinterpret_cast<LPCWSTR>(title.utf16()),
                MB_OK | MB_ICONERROR);

    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

int main(int argc, char *argv[]) {
#ifdef Q_OS_WIN
    // ========================================================================
    // V0.0.14: 进程级性能优化 (在 QApplication 创建之前执行)
    // Zai.cpp 参考实现:
    //   1. REALTIME_PRIORITY_CLASS — 进程级实时优先级
    //   2. NtSetTimerResolution(0.5ms) — 系统定时器精度
    //   3. SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED) — 防休眠
    //   4. TimeAnchor::init() — 一次性采样时钟锚点
    // ========================================================================

    // V0.0.14: 进程级实时优先级
    // Zai.cpp 参考实现: SetPriorityClass(GetCurrentProcess(), REALTIME_PRIORITY_CLASS)
    // 使进程内所有线程获得最高调度优先级
    SetPriorityClass(GetCurrentProcess(), REALTIME_PRIORITY_CLASS);

    // V0.0.14: 系统定时器精度
    // Zai.cpp 参考实现: NtSetTimerResolution(0.5ms, TRUE, &current)
    // 将 Windows 默认 15.6ms 定时器精度降至 0.5ms
    setTimerResolutionToMinimum();

    // V0.0.14: 防止系统休眠
    // Zai.cpp 参考实现: SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED)
    // 防止执行长时间等待时系统进入休眠/睡眠状态
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);

    // V0.0.14: TimeAnchor 初始化
    // Zai.cpp 参考实现: 启动时一次性采样 steady_clock + system_clock 锁定锚点
    TimeAnchor::init();

    // V0.0.3: Install SEH crash handler at process level
    SetUnhandledExceptionFilter(FrankACERCrashHandler);
#endif

    QApplication app(argc, argv);
    app.setApplicationName(FRANKACER_APP_NAME);
    app.setApplicationVersion(FRANKACER_VERSION);
    app.setOrganizationName(FRANKACER_ORG_NAME);

    // Set application font
    QFont appFont("Consolas", 10);
    appFont.setStyleHint(QFont::Monospace);
    app.setFont(appFont);

    // V0.0.5: Set application window icon (taskbar + title bar)
    app.setWindowIcon(QIcon(":/app_icon.png"));

    // Load config
    ConfigManager::instance().load();

    // Create and show main window
    MainWindow mainWindow;
    mainWindow.show();

    return app.exec();
}
