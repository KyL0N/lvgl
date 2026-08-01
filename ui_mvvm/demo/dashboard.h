/**
 * @file dashboard.h
 * @brief 示例 View 的入口。
 */

#ifndef DASHBOARD_H
#define DASHBOARD_H

#ifdef __cplusplus
extern "C" {
#endif

#include "../ui_mvvm.h"

/**
 * 在 parent 下声明式地建出整个仪表盘界面。
 * 建完就结束 —— 不返回、也不保存任何控件句柄，后续刷新完全由状态驱动。
 *
 * @note 调用前需要先 ui_responsive_init() 与 dashboard_vm_init()。
 */
void dashboard_create(lv_obj_t * parent);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*DASHBOARD_H*/
