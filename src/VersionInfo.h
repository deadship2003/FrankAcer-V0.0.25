#ifndef VERSION_INFO_H
#define VERSION_INFO_H

// RC_INVOKED 由 Windows 资源编译器 (rc.exe) 自动定义
// .rc 文件 include 本头文件时，跳过 Qt 依赖代码，避免 Qt 头文件触发 #error
#ifndef RC_INVOKED
#include <QString>
#endif

// ============================================================================
// V0.0.5: 版本信息与编译时间 — 集中管理所有全局元信息 (Single Source of Truth)
// ============================================================================

#define FRANKACER_APP_NAME       "FrankACER"
#define FRANKACER_ORG_NAME       "蕉门3.5+"
#define FRANKACER_VERSION        "0.0.25"
#define FRANKACER_AUTHOR         "FrankACER"
#define FRANKACER_CONTACT        "Deadship2003@gmail.com"
#define FRANKACER_COPYRIGHT      "All rights reserved!"

// V0.0.7.6: 数字版本宏（供 Windows RC VERSIONINFO 资源使用，迭代时与字符串版本同步修改）
#define FRANKACER_VERSION_MAJOR  0
#define FRANKACER_VERSION_MINOR  0
#define FRANKACER_VERSION_PATCH  25
#define FRANKACER_VERSION_TWEAK  0

// 派生宏（自动拼接，修改上方即可全局生效）
#define FRANKACER_WINDOW_TITLE   "FrankACER V" FRANKACER_VERSION
#define FRANKACER_USER_AGENT     "FrankACER/" FRANKACER_VERSION

// NTP 插件元信息
#define FRANKACER_NTP_PLUGIN_NAME    "FrankACER NTP Syncer"
#define FRANKACER_NTP_PLUGIN_VERSION "1.1.0"
#define FRANKACER_NTP_PLUGIN_IID     "com.frankacer.ntpplugin/1.0"

#ifndef RC_INVOKED
// 格式化编译日期 (__DATE__ = "Apr 17 2026") 为 "2026-04-17"
inline QString formatBuildDate() {
    static const char* months[] = {
        "Jan","Feb","Mar","Apr","May","Jun",
        "Jul","Aug","Sep","Oct","Nov","Dec"
    };
    QString dateStr(__DATE__);
    QStringList parts = dateStr.split(' ', Qt::SkipEmptyParts);
    if (parts.size() != 3) return QString(__DATE__);
    int month = 1;
    for (int i = 0; i < 12; ++i) {
        if (parts[0] == QLatin1String(months[i])) { month = i + 1; break; }
    }
    int day = parts[1].toInt();
    int year = parts[2].toInt();
    return QString("%1-%2-%3")
        .arg(year)
        .arg(month, 2, 10, QChar('0'))
        .arg(day, 2, 10, QChar('0'));
}

// 格式化编译时间 (__TIME__ = "14:30:00")
inline QString formatBuildTime() {
    return QString(__TIME__);
}

// 完整的版本构建信息
inline QString versionBuildInfo() {
    return QString("Version: %1 | Build: %2 %3")
        .arg(FRANKACER_VERSION)
        .arg(formatBuildDate())
        .arg(formatBuildTime());
}

#endif // RC_INVOKED

#endif // VERSION_INFO_H
