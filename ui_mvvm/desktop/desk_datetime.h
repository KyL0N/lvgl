/**
 * @file desk_datetime.h
 * @brief 日期时间选择器的状态与历法计算。
 *
 * 和 `desk_wm.h` 一样的分法：**这里没有一个 LVGL 控件**。
 * 闰年、每月天数、某天是星期几、换月时把日号钳回合法范围 —— 全是纯函数，
 * 可以脱离界面单测。界面那一侧只负责把这些状态画出来。
 *
 * 选择器精确到秒，所以时、分、秒各是一个独立状态，各自绑一个 roller。
 */

#ifndef DESK_DATETIME_H
#define DESK_DATETIME_H

#ifdef __cplusplus
extern "C" {
#endif

#include "../ui_mvvm.h"

/*********************
 *      DEFINES
 *********************/

/** 日历按钮矩阵的格数：一行星期名 + 6 行日期，每行 7 格 */
#define DESK_CAL_COLS  7
#define DESK_CAL_ROWS  6
#define DESK_CAL_CELLS (DESK_CAL_COLS * DESK_CAL_ROWS)

/** 星期名占掉的按钮数，日期格的下标要跳过它们 */
#define DESK_CAL_HEAD  DESK_CAL_COLS

/**********************
 * GLOBAL VARIABLES
 **********************/

extern lv_subject_t desk_pick_year;    /**< int: 1970..2100 */
extern lv_subject_t desk_pick_month;   /**< int: 1..12 */
extern lv_subject_t desk_pick_day;     /**< int: 1..31 */
extern lv_subject_t desk_pick_hour;    /**< int: 0..23 */
extern lv_subject_t desk_pick_min;     /**< int: 0..59 */
extern lv_subject_t desk_pick_sec;     /**< int: 0..59 */

/** string: "2026-08-01 14:03:20"，由上面六个派生 */
extern lv_subject_t desk_pick_text;
/** string: "August 2026"，日历标题用 */
extern lv_subject_t desk_pick_month_text;
/** int: 选中的日号对应按钮矩阵里的第几格，供 `UI_BTNMATRIX` 的 `.checked` 用 */
extern lv_subject_t desk_pick_cell;

/**********************
 * GLOBAL PROTOTYPES
 **********************/

void desk_datetime_init(void);
void desk_datetime_deinit(void);

/*--------------------------------
 * 历法：纯函数，不碰任何状态
 *--------------------------------*/

bool    desk_dt_is_leap(int32_t year);
int32_t desk_dt_days_in_month(int32_t year, int32_t month);

/** @return 0 = 周日 .. 6 = 周六。用 Sakamoto 算法，对 1752 年之后的公历有效 */
int32_t desk_dt_weekday(int32_t year, int32_t month, int32_t day);

/** 该月 1 号在日历第一行的第几列，也就是日期格前面要空几格 */
int32_t desk_dt_lead_blanks(int32_t year, int32_t month);

/** 日号 -> 按钮矩阵格号（已跳过星期名那一行）。日号非法返回 -1 */
int32_t desk_dt_cell_of_day(int32_t year, int32_t month, int32_t day);

/** 按钮矩阵格号 -> 日号。该格不是有效日期返回 0 */
int32_t desk_dt_day_of_cell(int32_t year, int32_t month, int32_t cell);

const char * desk_dt_month_name(int32_t month);

/** roller 用的选项串 "00\n01\n..."，内部静态缓冲，首次调用时生成 */
const char * desk_dt_options_24(void);   /**< 00..23 */
const char * desk_dt_options_60(void);   /**< 00..59 */

/*--------------------------------
 * 命令
 *--------------------------------*/

/** 把选择器设成系统当前时间 */
void desk_datetime_set_now(void);

/**
 * 换月。`delta` 为 ±1 等。
 * 会把日号钳回新月份的合法范围 —— 1 月 31 日换到 2 月得是 28/29 号，
 * 这是这类选择器最常见的一个 bug。
 */
void desk_datetime_shift_month(int32_t delta);

/** 直接选某一天，非法日号会被忽略 */
void desk_datetime_pick_day(int32_t day);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*DESK_DATETIME_H*/
