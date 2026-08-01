/**
 * @file desktop_vm.h
 * @brief 桌面示例的 ViewModel。
 *
 * 这个示例的重点：**同一份 ViewModel，三种完全不同的外壳**。
 * 大屏是 macOS 风格（顶栏 + Dock + 浮动窗口），中屏是 Windows 风格
 * （底部任务栏 + 平铺窗口），小屏退化成手机（全屏单应用 + 底部标签栏）。
 * 三者之间靠 `UI_MATCH(&ui_screen_class)` 切换，View 全部重建，
 * 而下面这些状态一个都不用动 —— 这就是句柄解耦和数据驱动的价值。
 */

#ifndef DESKTOP_VM_H
#define DESKTOP_VM_H

#ifdef __cplusplus
extern "C" {
#endif

#include "../ui_mvvm.h"

/*********************
 *      DEFINES
 *********************/

#define DESK_APP_MAX     4
#define DESK_TICKER_MAX  4

/**********************
 *      TYPEDEFS
 **********************/

/** 桌面上的应用。0 留给"没有应用" */
typedef enum {
    DESK_APP_NONE     = 0,
    DESK_APP_WEATHER  = 1,
    DESK_APP_MARKETS  = 2,
    DESK_APP_SYSTEM   = 3,
    DESK_APP_SETTINGS = 4,
} desk_app_t;

/** 弹窗。0 留给"没有弹窗" */
typedef enum {
    DESK_DLG_NONE     = 0,
    DESK_DLG_LAUNCHER = 1,   /**< 开始菜单 / Launchpad */
    DESK_DLG_ABOUT    = 2,
    DESK_DLG_QUIT     = 3,   /**< 关闭全部窗口的确认框 */
} desk_dialog_t;

/**********************
 * GLOBAL VARIABLES
 **********************/

/* ---- 窗口管理 ----
 * 每个应用一个"是否打开"的布尔状态，而不是一个列表。这样窗口用 `.show_when`
 * 显示/隐藏而不是增删节点 —— 关掉再打开时窗口位置、滚动条都还在。 */
extern lv_subject_t desk_focused_app;    /**< int: desk_app_t，当前聚焦的窗口 */
extern lv_subject_t desk_open_count;     /**< int: 计算属性，打开的窗口数 */
extern lv_subject_t desk_dialog;         /**< int: desk_dialog_t */

/** 取某个应用的"是否打开"状态，直接用于 `.show_when` */
lv_subject_t * desktop_vm_open_subject(desk_app_t app);

/** 取"是否是当前聚焦窗口"的状态，用于任务栏高亮 */
lv_subject_t * desktop_vm_focus_subject(desk_app_t app);

/* ---- 天气（Open-Meteo） ---- */
extern lv_subject_t desk_weather_state;  /**< int: ui_async_state_t */
extern lv_subject_t desk_weather_raw;    /**< string: 原始响应，调试用 */
extern lv_subject_t desk_weather_city;   /**< string */
extern lv_subject_t desk_weather_temp;   /**< int: 摄氏度 x10 */
extern lv_subject_t desk_weather_wind;   /**< int: km/h x10 */
extern lv_subject_t desk_weather_desc;   /**< string: 天气码翻译后的描述 */
extern lv_subject_t desk_weather_temp_str;/**< string: 计算属性，"31.4" */
extern lv_subject_t desk_weather_summary;/**< string: 计算属性，"21.5 °C · Cloudy" */

/* ---- 行情（Stooq CSV） ---- */
extern lv_subject_t desk_market_state;   /**< int: ui_async_state_t */
extern lv_subject_t desk_market_count;   /**< int: 已加载的标的数，UI_FOR 监听它 */
extern lv_subject_t desk_market_updated; /**< string: 最后更新时间 */

/* ---- 系统 ---- */
extern lv_subject_t desk_clock;          /**< string: HH:MM:SS */
extern lv_subject_t desk_uptime;         /**< string */
extern lv_subject_t desk_cpu_load;       /**< int: 0..100 */

/* ---- 设置 ---- */
extern lv_subject_t desk_dark_mode;      /**< int: 0/1 */
extern lv_subject_t desk_accent;         /**< int: 0..3 主题色下标 */
extern lv_subject_t desk_autorefresh;    /**< int: 0/1 */

/**********************
 * GLOBAL PROTOTYPES
 **********************/

void desktop_vm_init(void);
void desktop_vm_deinit(void);

/* ---- 窗口命令 ---- */
void desktop_vm_open(desk_app_t app);
void desktop_vm_close(desk_app_t app);
void desktop_vm_toggle(desk_app_t app);
void desktop_vm_close_all(void);
bool desktop_vm_is_open(desk_app_t app);

/** 供 UI_FOR 使用：第 index 个"已打开"的应用是哪个 */
desk_app_t desktop_vm_open_at(uint32_t index);

/** 应用的显示名与图标（LVGL 内置符号） */
const char * desktop_vm_app_name(desk_app_t app);
const char * desktop_vm_app_icon(desk_app_t app);

/* ---- 数据命令 ---- */
void desktop_vm_refresh_weather(void);
void desktop_vm_refresh_markets(void);
void desktop_vm_refresh_all(void);

/** 供 UI_FOR 使用：第 index 个标的 */
const char * desktop_vm_ticker_name(uint32_t index);
const char * desktop_vm_ticker_price(uint32_t index);
int32_t      desktop_vm_ticker_change(uint32_t index);   /**< 涨跌百分比 x100 */

/** 每秒调用一次，刷新时钟等 */
void desktop_vm_tick(void);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*DESKTOP_VM_H*/
