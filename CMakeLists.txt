cmake_minimum_required(VERSION 3.16)

# V0.0.13: 确保 __TIME__ 宏使用北京时间 (CST/UTC+8)
set(ENV{TZ} "Asia/Shanghai")

# V0.0.5: 从 VersionInfo.h 自动提取版本号（支持3段或4段版本号）
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/src/VersionInfo.h" _VERSION_LINE
     REGEX "^#define FRANKACER_VERSION")
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+(\\.[0-9]+)?" _EXTRACTED_VERSION "${_VERSION_LINE}")

project(FrankACER VERSION ${_EXTRACTED_VERSION} LANGUAGES CXX)

# V0.0.14: 消除 MSVC /showIncludes 产生的"注意: 包含文件"冗余输出
#
# 根因分析: Ninja + MSVC 组合下，CMake 无条件设置 CMAKE_DEPFILE_FLAGS_CXX="/showIncludes"
# （见 Platform/Windows-MSVC.cmake:504-507），CMAKE_DEPENDS_USE_COMPILER 仅对 Makefile
# 生成器有效，对 Ninja 完全无效。Ninja 正常情况下会捕获 /showIncludes 输出并隐藏，
# 但在中文 locale 下 msvc_deps_prefix 编码不匹配时，Ninja 无法识别这些行，导致泄漏到终端。
#
# 修复: 在 project() 之后清空 CMAKE_DEPFILE_FLAGS_CXX 和 CMAKE_CXX_DEPFILE_FORMAT，
# 使 Ninja 生成器不再注入 /showIncludes 标志。
# 副作用: 头文件依赖追踪降级为 CMake 自身扫描器，增量编译可能在 .h 变更时漏编译。
# 对本项目影响极小: 始终全量构建，且 CMake AUTOMOC/MOC 已独立追踪 Qt 头文件依赖。
set(CMAKE_DEPFILE_FLAGS_CXX "" CACHE INTERNAL "" FORCE)
set(CMAKE_CXX_DEPFILE_FORMAT "" CACHE INTERNAL "" FORCE)

# V0.0.7.14: 从 .in 模板动态生成 LICENSE/LICENSE.rtf（版本号/日期自动替换）
# 删除了冗余的静态 LICENSE/LICENSE.rtf（硬编码 V0.0.5 的历史遗留）
set(FRANKACER_VERSION ${_EXTRACTED_VERSION})
string(TIMESTAMP FRANKACER_BUILD_DATE "%B %d, %Y")
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/LICENSE.in
               ${CMAKE_CURRENT_BINARY_DIR}/LICENSE @ONLY)
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/LICENSE.rtf.in
               ${CMAKE_CURRENT_BINARY_DIR}/LICENSE.rtf @ONLY)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Qt6 installation path
set(CMAKE_PREFIX_PATH "D:/Programs/QT/6.11.0/msvc2022_64" ${CMAKE_PREFIX_PATH})

find_package(Qt6 REQUIRED COMPONENTS Widgets Core Gui Sql)

# V0.0.5: Windows EXE 内嵌图标资源（资源管理器/快捷方式显示）
if(WIN32)
    set(APP_ICON_RC "${CMAKE_CURRENT_SOURCE_DIR}/res/app_icon.rc")
    # V0.0.7.6: .rc 文件引用 VersionInfo.h，需添加 include 路径
    set_source_files_properties(res/app_icon.rc PROPERTIES
        INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    # V0.0.14: 新版 VS RC 编译器对 UTF-8 编码更严格，含中文的 VersionInfo.h
    # 通过 .rc 文件内 #pragma code_page(65001) + VersionInfo.h UTF-8 BOM 双重保障
    # 注意: RC 编译器 /c 参数是语言标志(code page 用 #pragma)，不可用 CMAKE_RC_FLAGS
endif()

set(SOURCES
    src/main.cpp
    src/MainWindow.cpp
    src/HackDialog.cpp
    src/ThemeManager.cpp
    src/ConfigManager.cpp
    src/EnhancedLogger.cpp
    src/ParamArea.cpp
    src/DisplayArea.cpp
    src/StatusBarWidget.cpp
    src/HotkeyManager.cpp
    src/CoreEngine.cpp
    src/CoordinatePicker.cpp
    src/SendInputPrecomputer.cpp
    src/PrecisionWait.cpp
    src/SpinCalibrator.cpp
    src/MicrosecondOptimizer.cpp
    src/SmartCompensationOptimizer.cpp
    src/ClosedLoopController.cpp
    src/SystemClockMonitor.cpp
    src/PluginManager.cpp
    # FrankACER: NtpPluginInterface.h contains Q_OBJECT + signals, AUTOMOC needs it in SOURCES
    src/NtpPluginInterface.h
    # FrankACER: NTP sync dialog
    src/NtpSyncDialog.cpp
    src/VersionInfo.h
    res/icons.qrc
    ${APP_ICON_RC}
)

set(HEADERS
    src/MainWindow.h
    src/HackDialog.h
    src/ThemeManager.h
    src/ConfigManager.h
    src/EnhancedLogger.h
    src/ParamArea.h
    src/DisplayArea.h
    src/StatusBarWidget.h
    src/HotkeyManager.h
    src/CoreEngine.h
    src/CoordinatePicker.h
    src/SendInputPrecomputer.h
    src/PrecisionWait.h
    src/SpinCalibrator.h
    src/MicrosecondOptimizer.h
    src/SmartCompensationOptimizer.h
    src/ClosedLoopController.h
    src/SystemClockMonitor.h
    src/NtpPluginInterface.h
    src/PluginManager.h
    src/NtpSyncDialog.h
    src/TimeAnchor.h
    src/AppDefs.h
    src/VersionInfo.h
)

add_executable(${PROJECT_NAME} ${SOURCES})

# V0.0.14: src/ include path for TimeAnchor.h and other headers
target_include_directories(${PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_link_libraries(${PROJECT_NAME} PRIVATE Qt6::Widgets Qt6::Core Qt6::Gui Qt6::Sql winmm)

# Windows-specific: hide console window + link Windows libs for SendInput
if(WIN32)
    set_target_properties(${PROJECT_NAME} PROPERTIES WIN32_EXECUTABLE TRUE)
    # V0.0.16-fix: NOMINMAX 必须在项目级定义，而非仅在源文件中 #define
    # 根因: Qt Windows平台头文件(<QWidget>等)内部包含<windows.h>，
    # 在源文件的 #define NOMINMAX 生效之前<windows.h>已被包含，
    # min/max宏已经定义，后续 #include <windows.h> 因头文件保护被跳过。
    # 项目级 -DNOMINMAX 在编译器处理源文件第一行之前就生效，彻底杜绝宏污染。
    target_compile_definitions(${PROJECT_NAME} PRIVATE UNICODE _UNICODE NOMINMAX)
    # V0.0.16: 强制MSVC使用UTF-8源码字符集和执行字符集
    # 确保所有中文字符、Emoji、Unicode符号在编译时正确解析
    # 没有此标志，MSVC默认使用系统代码页(GBK/Windows-1252)，可能误解析UTF-8源码
    target_compile_options(${PROJECT_NAME} PRIVATE /utf-8)
    target_link_libraries(${PROJECT_NAME} PRIVATE user32 ws2_32 ntdll)
endif()

# Output to build directory
set_target_properties(${PROJECT_NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# FrankACER: Add NTP plugin subdirectory
add_subdirectory(plugins/ntp_syncer_plugin)

# FrankACER: Copy NtpPluginInterface.h to plugin directory for shared compilation
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/src/NtpPluginInterface.h"
        "${CMAKE_CURRENT_BINARY_DIR}/plugins/ntp_syncer_plugin/NtpPluginInterface.h"
)

# V0.0.5: 图标已通过 app_icon.rc 内嵌进 exe，不再需要外置拷贝

# ==============================================
# V0.0.5 iter5: Qt 官方部署 + WiX v7 MSI 打包
# ==============================================
qt_generate_deploy_app_script(
    TARGET FrankACER
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})

install(TARGETS FrankACER
    RUNTIME DESTINATION bin
)

# CPack MSI 配置 — WiX v7 (通过 CPACK_WIX_USE_V4 调用 wix.exe)
# 要求: CMake 3.30+, WiX v4+ CLI (wix build)
set(CPACK_PACKAGE_NAME "FrankACER")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_VENDOR "Frank")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "HIGH-PRECISION AUTO CLICKER")
set(CPACK_PACKAGE_DESCRIPTION "FrankACER is a high-precision, low-latency auto clicker for automated mouse input. Licensed under FrankACER Limited License.")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "FrankACER")

# 核心：指定打包生成器为 WiX，兼容 WiX v7
set(CPACK_GENERATOR "WIX")
set(CPACK_WIX_USE_V4 ON)          # 启用 WiX v4+ 模式（兼容 v7）
set(CPACK_WIX_VERSION 4)          # 强制 CPack 识别 WiX v4+
set(CPACK_WIX_EXTENSIONS "WixToolset.Util.wixext;WixToolset.UI.wixext")  # 加载 WiX 必需扩展（快捷方式、安装界面依赖）

# 忽略冗余/临时文件，避免打包失败
set(CPACK_SOURCE_IGNORE_FILES "/.vs/;/build/;/.git/;CMakeLists.txt.user;\\.db$;\\.log$")

# 强制生成程序安装包（不打包源码），指定规范文件名
set(CPACK_PACKAGE_FILE_NAME "${PROJECT_NAME}-${PROJECT_VERSION}-win64")  # 文件名格式：项目名-版本-win64
set(CPACK_MONOLITHIC_INSTALL ON)  # 关键：锁定二进制程序打包模式，杜绝源码包

# MSI 安装包基础配置（升级、许可、产品标识）
set(CPACK_WIX_UPGRADE_GUID "F8F13D12-3972-4F69-BEFC-123456789ABC")  # 升级 GUID（固定，迭代无需修改）
set(CPACK_WIX_PRODUCT_GUID "*")  # 产品 GUID 自动生成
set(CPACK_WIX_LICENSE_RTF "${CMAKE_CURRENT_BINARY_DIR}/LICENSE.rtf")  # 构建目录动态生成（含正确版本号）

# 将动态生成的 LICENSE 安装到 bin 目录
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/LICENSE DESTINATION bin)

# 启用自定义快捷方式（桌面+开始菜单）、自动卸载、安装界面优化（依赖 shortcuts.wxs 和 WiX 扩展）
set(CPACK_CREATE_DESKTOP_LINKS OFF)
set(CPACK_WIX_EXTRA_SOURCES "${CMAKE_SOURCE_DIR}/wix/shortcuts.wxs")

# 加载 CPack 配置（必须放在所有 CPACK_* 配置之后）
include(CPack)
