/**
 * @file desk_chrome.h
 * @brief macOS 外壳：壁纸、顶部菜单栏、底部 Dock。
 */

#ifndef DESK_CHROME_H
#define DESK_CHROME_H

#ifdef __cplusplus
extern "C" {
#endif

#include "desktop_vm.h"

/** 菜单栏与 Dock 的高度（设计稿像素，实际过 UI_SP 缩放） */
#define DESK_MENUBAR_H 28
#define DESK_DOCK_H    68

/** 顶部菜单栏。左边应用名和菜单项，右边天气和时钟 */
void desk_chrome_menubar(lv_obj_t * ui_parent);

/** 底部 Dock。图标带运行指示点，hover 会放大 */
void desk_chrome_dock(lv_obj_t * ui_parent);

/**
 * 某个应用在 Dock 上的图标中心（绝对坐标），最小化动画拿它当落点。
 * Dock 还没建好或该应用没有图标时返回 false。
 */
bool desk_chrome_dock_slot(desk_app_t app, int32_t * x, int32_t * y);

/** 点 Dock 图标 / 启动器图标：没开就开一个新窗口，开着就把最前面那个调到前台 */
void desk_chrome_launch(desk_app_t app);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*DESK_CHROME_H*/
