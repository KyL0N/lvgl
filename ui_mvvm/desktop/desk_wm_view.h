/**
 * @file desk_wm_view.h
 * @brief 窗口层 —— 把 `desk_wm` 的状态画成 macOS 风格的窗口。
 */

#ifndef DESK_WM_VIEW_H
#define DESK_WM_VIEW_H

#ifdef __cplusplus
extern "C" {
#endif

#include "../ui_mvvm.h"

/**
 * 在 `ui_parent` 里建一个铺满的窗口层，内含 `DESK_WIN_MAX` 个预建的窗口壳。
 *
 * 壳是预建且常驻的，不随开关窗增删。这样最小化只是把壳藏起来，
 * 窗口里的滚动位置、正在跑的请求、已经填好的数据全都原样留着。
 */
void desk_wm_view_create(lv_obj_t * ui_parent);

/** 窗口层当前的绝对矩形，用来算工作区。层不存在时返回 false */
bool desk_wm_view_get_area(lv_area_t * out);

/**
 * 取某个窗口的壳。给截图工具和测试用 —— 它们需要检查"控件真的到位了没有"。
 * 界面代码不该用它：窗口该长什么样由订阅决定，不该有人拿着句柄去改。
 */
lv_obj_t * desk_wm_view_shell(int32_t id);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*DESK_WM_VIEW_H*/
