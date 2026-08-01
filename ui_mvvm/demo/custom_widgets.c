/**
 * @file custom_widgets.c
 */

#include "custom_widgets.h"

/*--------------------------------------------------------------------------
 * Gauge —— 叶子控件的标准写法
 *
 * 只有三步：建原生控件、套自己的属性、UI_WIDGET_RETURN()。
 * 公共属性（w/h/grow/bg/show_if/ref/init...）由 UI_WIDGET_RETURN 统一处理，
 * 不需要在这里重复实现。
 *--------------------------------------------------------------------------*/

UI_WIDGET_CREATE(Gauge)
{
#if LV_USE_ARC
    lv_obj_t * obj = lv_arc_create(ui_parent);
    if(obj == NULL) return NULL;

    lv_arc_set_range(obj, props->min, props->max ? props->max : 100);
    lv_arc_set_bg_angles(obj, 135, 45);
    lv_arc_set_rotation(obj, 90);

    if(props->knobless) {
        lv_obj_remove_style(obj, NULL, LV_PART_KNOB);
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    }
    if(props->indicator) {
        lv_obj_set_style_arc_color(obj, lv_color_hex(props->indicator & 0x00FFFFFF), LV_PART_INDICATOR);
    }

    /* 数据驱动：值来自状态，之后自己刷新 */
    if(props->bind) lv_arc_bind_value(obj, props->bind);

    /* 没给尺寸时给个合理默认值；给了的话 UI_WIDGET_RETURN 会覆盖掉 */
    if(props->w == 0 && props->h == 0) lv_obj_set_size(obj, 100, 100);

    UI_WIDGET_RETURN(obj);
#else
    LV_UNUSED(ui_parent);
    LV_UNUSED(props);
    return NULL;
#endif
}

/*--------------------------------------------------------------------------
 * Panel —— 组合控件的标准写法
 *
 * 自己搭一棵小树，最后用 UI_WIDGET_RETURN_AS(root, content)：
 * 公共属性套在 root 上，但返回 content，于是 UI_PANEL(){ ... } 里的节点
 * 会挂到内容区而不是根节点。
 *--------------------------------------------------------------------------*/

UI_WIDGET_CREATE(Panel)
{
    lv_obj_t * root    = NULL;
    lv_obj_t * content = NULL;

    /* 创建函数的父容器变量就叫 ui_parent，所以这里可以直接用 DSL 搭结构，
     * 不必退回裸的 lv_obj_create() —— 自定义控件和普通界面是同一套写法 */
    UI_VBOX(.gap = 6, .ref = &root) {
        UI_HBOX(.gap = 6, .cross_align = LV_FLEX_ALIGN_CENTER) {
            /* 标题左侧的色条 */
            UI_BOX(.w = 3, .h = 14, .radius = 2,
                   .bg = props->accent ? props->accent : UI_RGB(0x8AB4F8));
            UI_LABEL(.text = props->title, .bind = props->title_bind);
        }
        UI_VBOX(.gap = 6, .ref = &content, .hidden = props->collapsed) {
            /* 内容区，UI_PANEL(){ ... } 里的节点会落到这里 */
        }
    }

    if(content) lv_obj_set_style_pad_left(content, 9, 0);

    UI_WIDGET_RETURN_AS(root, content);
}
