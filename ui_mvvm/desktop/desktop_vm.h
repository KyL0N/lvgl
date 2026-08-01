/**
 * @file desktop_vm.h
 * @brief 桌面示例的数据层。
 *
 * 这里只有**数据**：天气、行情、系统指标、设置开关，以及当前弹窗。
 * 窗口的一切（开了几个、多大、谁在最上面、谁是焦点）属于 `desk_wm.h`。
 *
 * 分开的好处在多实例上最明显：同一个应用可以开两个窗口，两份界面读的是同一份数据，
 * 各自独立滚动、独立刷新，而数据层完全不知道自己被显示了几次。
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

/* 窗口相关的状态不在这里 —— 那是 `desk_wm.h` 的事。
 * 这个文件只管数据：天气、行情、系统、设置，以及弹窗。 */
extern lv_subject_t desk_dialog;         /**< int: desk_dialog_t */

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
