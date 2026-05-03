cmake_minimum_required(VERSION 3.16)

# V0.0.5: 从 VersionInfo.h 自动提取版本号（与主工程保持一致）
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/../../src/VersionInfo.h" _VERSION_LINE
     REGEX "^#define FRANKACER_VERSION +\"([0-9.]+)\"")
string(REGEX REPLACE "^#define FRANKACER_VERSION +\"([0-9.]+)\"" "\\1" _EXTRACTED_VERSION "${_VERSION_LINE}")

project(FrankACERNtpSyncerPlugin VERSION ${_EXTRACTED_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

set(CMAKE_PREFIX_PATH "D:/Programs/QT/6.11.0/msvc2022_64" ${CMAKE_PREFIX_PATH})

find_package(Qt6 REQUIRED COMPONENTS Core Network)

# ============================================================================
# Qt 6 原生插件声明: qt_add_plugin()
#
# 替代 add_library(MODULE)，与 Qt 哲学完全对齐:
#   1. Qt 构建系统正确识别此 target 为插件类型（设置 QT_PLUGIN_* 属性）
#   2. CLASS_NAME 声明插件入口类，供 Qt 部署工具链识别
#   3. 与 qt_generate_deploy_app_script() 部署链天然集成
#   4. 符合 Qt 官方示例中插件子目录的标准结构:
#      add_subdirectory(plugins/xxx)  ← 主工程
#      qt_add_plugin(xxx ...)          ← 插件自行声明 + 自行安装
#
# 注: JSON 元数据通过 C++ 的 Q_PLUGIN_METADATA(FILE "...") 在编译时嵌入，
#     无需在此处重复声明。运行时另需 JSON 副本供 availableServers() 读取服务器列表，
#     由下方的 POST_BUILD 和 install(FILES) 负责。
#
# 参考: Qt 6 Documentation > CMake API Reference > qt_add_plugin
# ============================================================================
qt_add_plugin(${PROJECT_NAME}
    CLASS_NAME NtpSyncerPluginImpl
    NtpSyncerPluginImpl.cpp
    NtpSyncerPluginImpl.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../../src/NtpPluginInterface.h
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../src
)

target_link_libraries(${PROJECT_NAME} PRIVATE Qt6::Core Qt6::Network)

if(WIN32)
    # V0.0.16-fix: NOMINMAX 项目级定义，防止Windows min/max宏污染
    target_compile_definitions(${PROJECT_NAME} PRIVATE UNICODE _UNICODE NOMINMAX)
    target_link_libraries(${PROJECT_NAME} PRIVATE ws2_32 winhttp wininet)
    set_target_properties(${PROJECT_NAME} PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/plugins"
        PREFIX ""
    )
endif()

# 开发构建: 将 JSON 元数据复制到输出目录 (运行时读取服务器列表)
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/ntp_syncer_plugin.json"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/ntp_syncer_plugin.json"
)

# ============================================================================
# Qt 哲学: 插件自包含安装规则 (Self-contained install)
#
# 每个插件在自己的 CMakeLists.txt 中声明 install()，而非由主工程统一管理。
# 这是 Qt 官方仓库中所有插件的标准做法:
#   - 插件是独立组件，自行管理构建和安装
#   - 主工程只需 add_subdirectory() 即可自动收集所有 install() 规则
#   - CPack 打包时自动将所有 install() 目标纳入 MSI
#
# DESTINATION bin/plugins: 与 PluginManager 中 applicationDirPath()+"/plugins"
# 的运行时查找路径完全对齐，确保开发构建和安装包的目录结构一致。
# ============================================================================
install(TARGETS ${PROJECT_NAME}
    LIBRARY DESTINATION bin/plugins
    COMPONENT Runtime
)

install(FILES ntp_syncer_plugin.json
    DESTINATION bin/plugins
    COMPONENT Runtime
)
