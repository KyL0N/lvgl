/**
 * @file desktop_timers.c
 * @brief 周期任务：时钟与自动刷新。
 *
 * 这两个定时器只写状态，不碰任何控件 —— 所以外壳怎么切换、
 * 窗口开着还是关着，它们都不需要知道。
 */

#include "desktop.h"
#include "desktop_vm.h"

/**********************
 *  STATIC VARIABLES
 **********************/

static lv_timer_t * clock_timer;
static lv_timer_t * refresh_timer;

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void clock_timer_cb(lv_timer_t * t);
static void refresh_timer_cb(lv_timer_t * t);

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void desktop_start_timers(uint32_t refresh_period_ms)
{
    desktop_stop_timers();

    clock_timer = lv_timer_create(clock_timer_cb, 1000, NULL);
    refresh_timer = lv_timer_create(refresh_timer_cb,
                                    refresh_period_ms ? refresh_period_ms : 5 * 60 * 1000, NULL);

    desktop_vm_tick();          /* 别让界面上先显示一秒的 "--:--:--" */
}

void desktop_stop_timers(void)
{
    if(clock_timer) {
        lv_timer_delete(clock_timer);
        clock_timer = NULL;
    }
    if(refresh_timer) {
        lv_timer_delete(refresh_timer);
        refresh_timer = NULL;
    }
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static void clock_timer_cb(lv_timer_t * t)
{
    LV_UNUSED(t);
    desktop_vm_tick();
}

static void refresh_timer_cb(lv_timer_t * t)
{
    LV_UNUSED(t);
    if(lv_subject_get_int(&desk_autorefresh)) desktop_vm_refresh_all();
}
