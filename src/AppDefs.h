#ifndef APP_DEFS_H
#define APP_DEFS_H

// ============================================================================
// AppDefs.h — 任务参数默认值 & 配置键名 统一定义 (Single Source of Truth)
// ============================================================================
//
// 设计哲学:
//   所有任务参数的默认值、范围限制统一定义于此，任何消费方只引用不定义。
//   修改默认值时只需改此文件一处，全局自动生效。
//
// 消费方:
//   - ConfigManager::load()  — settings.value() 的第二参数 (INI键缺失时的回退值)
//   - CoreEngine::reload()   — ConfigManager::instance().get() 的第二参数
//   - CoreEngine 成员初始化  — 类内初始值 (对象构造前的默认状态)
//   - MainWindow 热键处理    — 用户输入的范围校验
//
// 原则:
//   1. 每个参数默认值只在此处定义一次，禁止在消费方硬编码
//   2. 宏命名规范: FRANKACER_DEFAULT_<参数名> (默认值), FRANKACER_<参数名>_<MIN/MAX> (范围)
//   3. 零运行时开销 — 纯编译期宏替换
// ============================================================================

// ============================================================================
// 任务参数默认值
// ============================================================================

// 每日触发时间 (HH:MM:SS)
#define FRANKACER_DEFAULT_TRIGGER_TIME     "08:59:59"

// 启动偏移量 (毫秒, 加到计划时间上)
// V0.0.25: 从500调整为485
#define FRANKACER_DEFAULT_OFFSET           485

// 重复配置 (格式: "count@interval_ms")
#define FRANKACER_DEFAULT_REPEAT           "1@0"

// 首点补偿 (纳秒, 0=CLC闭环控制器自动模式)
#define FRANKACER_DEFAULT_FIRST_POINT_COMP 0

// SQLite批量写入间隔 (每次事务提交的点击事件数)
#define FRANKACER_DEFAULT_BATCH_FLUSH      256

// 日志保留天数
#define FRANKACER_DEFAULT_LOG_KEEP_DAYS    30

// 主题默认值 (1=Dark)
#define FRANKACER_DEFAULT_THEME            1

// NTP 目标精度 (毫秒)
#define FRANKACER_DEFAULT_NTP_ACCURACY     10

// NTP 连续通过次数
#define FRANKACER_DEFAULT_NTP_CONSECUTIVE  5

// ============================================================================
// 参数范围限制
// ============================================================================

// 启动偏移量范围 (毫秒)
#define FRANKACER_OFFSET_MIN               -10000
#define FRANKACER_OFFSET_MAX               10000

// 首点补偿上限 (纳秒)
#define FRANKACER_MAX_FIRST_POINT_COMP     100000000

// 首点补偿输入范围 (纳秒, H->P 热键输入校验)
#define FRANKACER_COMP_INPUT_MAX           100000

// SQLite批量写入间隔范围
#define FRANKACER_BATCH_FLUSH_MIN          16
#define FRANKACER_BATCH_FLUSH_MAX          4096

#endif // APP_DEFS_H
