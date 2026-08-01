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
    lv_obj_t * obj = lv_arc_create(parent);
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
    if(props->subject) lv_arc_bind_value(obj, props->subject);

    /* 没给尺寸时给个合理默认值；给了的话 UI_WIDGET_RETURN 会覆盖掉 */
    if(props->w == 0 && props->h == 0) lv_obj_set_size(obj, 100, 100);

    UI_WIDGET_RETURN(obj);
#else
    LV_UNUSED(parent);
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
    lv_obj_t * root = lv_obj_create(parent);
    if(root == NULL) return NULL;

    ui_make_transparent(root);
    lv_obj_set_size(root, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_row(root, 6, 0);
#if LV_USE_FLEX
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
#endif

    /* 标题行：色条 + 标题文字 */
#if LV_USE_LABEL
    if(props->title || props->title_subject) {
        lv_obj_t * header = lv_obj_create(root);
        ui_make_transparent(header);
        lv_obj_set_size(header, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_style_pad_column(header, 6, 0);
#if LV_USE_FLEX
        lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
#endif
        lv_obj_t * bar = lv_obj_create(header);
        ui_make_transparent(bar);
        lv_obj_set_size(bar, 3, 14);
        lv_obj_set_style_radius(bar, 2, 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(props->accent ? (props->accent & 0x00FFFFFF) : 0x8AB4F8), 0);

        lv_obj_t * title = lv_label_create(header);
#if LV_USE_OBSERVER
        if(props->title_subject) lv_label_bind_text(title, props->title_subject, NULL);
        else lv_label_set_text(title, props->title);
#else
        if(props->title) lv_label_set_text(title, props->title);
#endif
    }
#endif

    /* 内容区 */
    lv_obj_t * content = lv_obj_create(root);
    ui_make_transparent(content);
    lv_obj_remove_flag(content, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(content, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_row(content, 6, 0);
    lv_obj_set_style_pad_left(content, 9, 0);
#if LV_USE_FLEX
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
#endif
    if(props->collapsed) lv_obj_add_flag(content, LV_OBJ_FLAG_HIDDEN);

    UI_WIDGET_RETURN_AS(root, content);
}
