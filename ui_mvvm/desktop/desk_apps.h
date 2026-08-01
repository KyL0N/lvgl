/**
 * @file desk_apps.h
 * @brief 应用内容片段 —— 窗口里装的东西。
 *
 * 和窗口本身彻底分开：片段只认识 ViewModel 的状态，不知道自己被装在哪个窗口里、
 * 那个窗口多大、是不是焦点。所以同一个应用开两个窗口时，两份内容各自独立工作，
 * 谁也不用配合谁 —— 这正是"句柄解耦"在多实例场景下的兑现。
 */

#ifndef DESK_APPS_H
#define DESK_APPS_H

#ifdef __cplusplus
extern "C" {
#endif

#include "desktop_vm.h"

/* 直接喂给窗口壳里的 `UI_MATCH(desk_wm_app_subject(id))` */
UI_FRAGMENT(desk_app_weather);
UI_FRAGMENT(desk_app_markets);
UI_FRAGMENT(desk_app_system);
UI_FRAGMENT(desk_app_settings);
UI_FRAGMENT(desk_app_picker);

/** 应用的显示名与图标（LVGL 内置符号） */
const char * desk_app_name(desk_app_t app);
const char * desk_app_icon(desk_app_t app);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*DESK_APPS_H*/
