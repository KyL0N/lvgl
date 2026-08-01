/**
 * @file desktop.h
 * @brief 桌面示例的入口。
 */

#ifndef DESKTOP_H
#define DESKTOP_H

#ifdef __cplusplus
extern "C" {
#endif

#include "../ui_mvvm.h"

/**
 * 建出整个桌面外壳。
 * @note 调用前需要 `ui_responsive_init()` 与 `desktop_vm_init()`。
 *       外壳会随屏幕档位自动切换，不需要重复调用。
 */
void desktop_create(lv_obj_t * parent);

/**
 * 启动周期任务：每秒走时钟，按 `desk_autorefresh` 定期拉取数据。
 * @param refresh_period_ms  数据刷新周期，0 表示用默认的 5 分钟
 */
void desktop_start_timers(uint32_t refresh_period_ms);

/** 停掉周期任务 */
void desktop_stop_timers(void);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*DESKTOP_H*/
