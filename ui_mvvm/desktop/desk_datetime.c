/**
 * @file desk_datetime.c
 */

/*********************
 *      INCLUDES
 *********************/

#include "desk_datetime.h"

#include <time.h>

#if LV_USE_OBSERVER

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void compute_text(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud);
static void compute_month_text(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud);
static void compute_cell(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud);

/**********************
 *  GLOBAL VARIABLES
 **********************/

UI_SUBJECT_INT(desk_pick_year);
UI_SUBJECT_INT(desk_pick_month);
UI_SUBJECT_INT(desk_pick_day);
UI_SUBJECT_INT(desk_pick_hour);
UI_SUBJECT_INT(desk_pick_min);
UI_SUBJECT_INT(desk_pick_sec);
UI_SUBJECT_INT(desk_pick_cell);

UI_SUBJECT_STRING(desk_pick_text, 32);
UI_SUBJECT_STRING(desk_pick_month_text, 24);

/**********************
 *  STATIC VARIABLES
 **********************/

static ui_computed_t text_cmp;
static ui_computed_t month_text_cmp;
static ui_computed_t cell_cmp;
static bool          initialized;

static const char * month_names[13] = {
    "", "January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December",
};

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void desk_datetime_init(void)
{
    if(initialized) desk_datetime_deinit();

    UI_SUBJECT_INT_INIT(desk_pick_year, 2026);
    UI_SUBJECT_INT_INIT(desk_pick_month, 1);
    UI_SUBJECT_INT_INIT(desk_pick_day, 1);
    UI_SUBJECT_INT_INIT(desk_pick_hour, 0);
    UI_SUBJECT_INT_INIT(desk_pick_min, 0);
    UI_SUBJECT_INT_INIT(desk_pick_sec, 0);
    UI_SUBJECT_INT_INIT(desk_pick_cell, -1);
    UI_SUBJECT_STRING_INIT(desk_pick_text, "");
    UI_SUBJECT_STRING_INIT(desk_pick_month_text, "");

    initialized = true;

    /* 三个派生状态。界面只读它们，从不自己拼字符串、也不自己算格号 */
    UI_COMPUTED(&text_cmp, &desk_pick_text, compute_text,
                &desk_pick_year, &desk_pick_month, &desk_pick_day,
                &desk_pick_hour, &desk_pick_min, &desk_pick_sec);
    UI_COMPUTED(&month_text_cmp, &desk_pick_month_text, compute_month_text,
                &desk_pick_year, &desk_pick_month);
    UI_COMPUTED(&cell_cmp, &desk_pick_cell, compute_cell,
                &desk_pick_year, &desk_pick_month, &desk_pick_day);

    desk_datetime_set_now();
}

void desk_datetime_deinit(void)
{
    if(!initialized) return;
    initialized = false;

    ui_computed_deinit(&text_cmp);
    ui_computed_deinit(&month_text_cmp);
    ui_computed_deinit(&cell_cmp);

    lv_subject_deinit(&desk_pick_year);
    lv_subject_deinit(&desk_pick_month);
    lv_subject_deinit(&desk_pick_day);
    lv_subject_deinit(&desk_pick_hour);
    lv_subject_deinit(&desk_pick_min);
    lv_subject_deinit(&desk_pick_sec);
    lv_subject_deinit(&desk_pick_cell);
    lv_subject_deinit(&desk_pick_text);
    lv_subject_deinit(&desk_pick_month_text);
}

/*--------------------------------
 * 历法
 *--------------------------------*/

bool desk_dt_is_leap(int32_t year)
{
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int32_t desk_dt_days_in_month(int32_t year, int32_t month)
{
    static const int32_t days[13] = { 0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if(month < 1 || month > 12) return 0;
    if(month == 2 && desk_dt_is_leap(year)) return 29;
    return days[month];
}

/**
 * Sakamoto 算法。`t[]` 是每月 1 号相对年初的星期偏移；
 * 1、2 月按"上一年的 13、14 月"处理，闰年的问题就此消失。
 */
int32_t desk_dt_weekday(int32_t year, int32_t month, int32_t day)
{
    static const int32_t t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if(month < 1 || month > 12) return 0;

    int32_t y = year;
    if(month < 3) y -= 1;
    return (int32_t)(((int64_t)y + y / 4 - y / 100 + y / 400 + t[month - 1] + day) % 7);
}

int32_t desk_dt_lead_blanks(int32_t year, int32_t month)
{
    return desk_dt_weekday(year, month, 1);
}

int32_t desk_dt_cell_of_day(int32_t year, int32_t month, int32_t day)
{
    if(day < 1 || day > desk_dt_days_in_month(year, month)) return -1;
    return DESK_CAL_HEAD + desk_dt_lead_blanks(year, month) + day - 1;
}

int32_t desk_dt_day_of_cell(int32_t year, int32_t month, int32_t cell)
{
    int32_t day = cell - DESK_CAL_HEAD - desk_dt_lead_blanks(year, month) + 1;
    if(day < 1 || day > desk_dt_days_in_month(year, month)) return 0;
    return day;
}

const char * desk_dt_month_name(int32_t month)
{
    return (month >= 1 && month <= 12) ? month_names[month] : "";
}

/**
 * roller 的选项串。60 行两位数手写太长，生成一次存着。
 * 静态缓冲是安全的：内容只依赖常量，多个 roller 共用同一份只读文本。
 */
static const char * build_options(char * buf, size_t size, int32_t n)
{
    if(buf[0] != '\0') return buf;

    size_t pos = 0;
    for(int32_t i = 0; i < n && pos + 4 < size; i++) {
        pos += (size_t)lv_snprintf(buf + pos, size - pos, i ? "\n%02d" : "%02d", (int)i);
    }
    return buf;
}

const char * desk_dt_options_24(void)
{
    static char buf[24 * 3 + 1];
    return build_options(buf, sizeof(buf), 24);
}

const char * desk_dt_options_60(void)
{
    static char buf[60 * 3 + 1];
    return build_options(buf, sizeof(buf), 60);
}

/*--------------------------------
 * 命令
 *--------------------------------*/

void desk_datetime_set_now(void)
{
    if(!initialized) return;

    time_t now = time(NULL);
    struct tm tmv;
#if defined(_WIN32)
    localtime_s(&tmv, &now);
#else
    localtime_r(&now, &tmv);
#endif

    /* 先设年月再设日：日号的合法范围取决于前两者 */
    lv_subject_set_int(&desk_pick_year, tmv.tm_year + 1900);
    lv_subject_set_int(&desk_pick_month, tmv.tm_mon + 1);
    lv_subject_set_int(&desk_pick_day, tmv.tm_mday);
    lv_subject_set_int(&desk_pick_hour, tmv.tm_hour);
    lv_subject_set_int(&desk_pick_min, tmv.tm_min);
    lv_subject_set_int(&desk_pick_sec, tmv.tm_sec);
}

void desk_datetime_shift_month(int32_t delta)
{
    if(!initialized) return;

    int32_t y = lv_subject_get_int(&desk_pick_year);
    int32_t m = lv_subject_get_int(&desk_pick_month) + delta;

    /* 用循环而不是取模：delta 可能是任意整数，而取模在负数上的行为容易写错 */
    while(m > 12) {
        m -= 12;
        y++;
    }
    while(m < 1) {
        m += 12;
        y--;
    }

    /* 日号要钳回新月份。1 月 31 日换到 2 月得变成 28 号（闰年 29），
     * 忘了这一步就是这类选择器最常见的 bug —— 会得到"2 月 31 日" */
    int32_t d = lv_subject_get_int(&desk_pick_day);
    int32_t max_d = desk_dt_days_in_month(y, m);
    if(d > max_d) d = max_d;

    lv_subject_set_int(&desk_pick_year, y);
    lv_subject_set_int(&desk_pick_month, m);
    lv_subject_set_int(&desk_pick_day, d);
}

void desk_datetime_pick_day(int32_t day)
{
    if(!initialized) return;

    int32_t max_d = desk_dt_days_in_month(lv_subject_get_int(&desk_pick_year),
                                          lv_subject_get_int(&desk_pick_month));
    if(day < 1 || day > max_d) return;
    lv_subject_set_int(&desk_pick_day, day);
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static void compute_text(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud)
{
    LV_UNUSED(ud);
    if(cnt < 6) return;

    char buf[32];
    lv_snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                (int)ui_src_int(src, 0), (int)ui_src_int(src, 1), (int)ui_src_int(src, 2),
                (int)ui_src_int(src, 3), (int)ui_src_int(src, 4), (int)ui_src_int(src, 5));
    lv_subject_copy_string(out, buf);
}

static void compute_month_text(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud)
{
    LV_UNUSED(ud);
    if(cnt < 2) return;

    char buf[24];
    lv_snprintf(buf, sizeof(buf), "%s %d",
                desk_dt_month_name(ui_src_int(src, 1)), (int)ui_src_int(src, 0));
    lv_subject_copy_string(out, buf);
}

static void compute_cell(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud)
{
    LV_UNUSED(ud);
    if(cnt < 3) return;

    lv_subject_set_int(out, desk_dt_cell_of_day(ui_src_int(src, 0), ui_src_int(src, 1),
                                                ui_src_int(src, 2)));
}

#endif /*LV_USE_OBSERVER*/
