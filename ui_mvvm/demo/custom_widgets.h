/**
 * @file custom_widgets.h
 * @brief 自定义控件模板的完整示例 —— 把它当作新增控件时的样板文件。
 *
 * 这里演示两类控件：
 *   - Gauge：叶子控件（包一个 LVGL 原生控件）
 *   - Panel：组合控件（自己带标题栏，还能装子节点）
 *
 * 关键点：整个文件不需要修改 ui_mvvm 的任何代码，
 * 新控件用起来和内建的 UI_LABEL / UI_CARD 完全一样。
 */

#ifndef CUSTOM_WIDGETS_H
#define CUSTOM_WIDGETS_H

#ifdef __cplusplus
extern "C" {
#endif

#include "../ui_mvvm.h"

/*--------------------------------------------------------------------------
 * Gauge：绑定状态的圆环仪表，叶子控件
 *--------------------------------------------------------------------------*/

UI_WIDGET_PROPS(Gauge,
                lv_subject_t * subject;    /**< 绑定的整数状态 */
                int32_t        min, max;   /**< 量程，max 为 0 时用 100 */
                ui_color_t     indicator;  /**< 指示弧颜色 */
                uint8_t        knobless;   /**< 隐藏拖动手柄，纯展示 */
               );

/** 创建函数由 UI_WIDGET_CREATE 生成签名，实现在 .c 里 */
UI_WIDGET_CREATE(Gauge);

/** 调用宏：之后 UI_GAUGE(.subject = &x, .max = 8000) 就能用了 */
#define UI_GAUGE(...) UI_WIDGET_CALL(Gauge, __VA_ARGS__)

/*--------------------------------------------------------------------------
 * Panel：带标题条的分组容器，组合控件
 *--------------------------------------------------------------------------*/

UI_WIDGET_PROPS(Panel,
                const char *   title;
                lv_subject_t * title_subject;
                ui_color_t     accent;      /**< 标题左侧色条的颜色 */
                uint8_t        collapsed;   /**< 折叠时只显示标题 */
               );

UI_WIDGET_CREATE(Panel);

/** 容器型调用宏，后面跟 `{ ... }`，块里的节点会挂到内容区 */
#define UI_PANEL(...) UI_WIDGET_BLOCK(Panel, __VA_ARGS__)

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*CUSTOM_WIDGETS_H*/
