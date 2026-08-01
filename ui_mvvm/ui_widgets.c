/**
 * @file ui_widgets.c
 */

/*********************
 *      INCLUDES
 *********************/

#include "ui_widgets.h"

#include <string.h>

/*********************
 *      DEFINES
 *********************/

#define UI_OPA_OF(c)    ((lv_opa_t)((c) >> 24))
#define UI_HEX_OF(c)    ((uint32_t)((c) & 0x00FFFFFFu))
#define UI_IS_SET(c)    (UI_OPA_OF(c) != 0)

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void set_part_color(lv_obj_t * obj, ui_color_t c, lv_part_t part);
static lv_obj_t * plain_container(lv_obj_t * parent);
#if LV_USE_TEXTAREA && LV_USE_OBSERVER
    static void textarea_subject_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
    static void textarea_changed_event_cb(lv_event_t * e);
#endif

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

lv_obj_t * ui_label_create(lv_obj_t * parent, const UI_LabelProps * p)
{
#if LV_USE_LABEL
    lv_obj_t * obj = lv_label_create(parent);
    if(obj == NULL) return NULL;

    if(p->long_mode)  lv_label_set_long_mode(obj, p->long_mode);
    if(p->text_align) lv_obj_set_style_text_align(obj, p->text_align, 0);
    if(UI_IS_SET(p->color)) {
        lv_obj_set_style_text_color(obj, lv_color_hex(UI_HEX_OF(p->color)), 0);
        lv_obj_set_style_text_opa(obj, UI_OPA_OF(p->color), 0);
    }

#if LV_USE_OBSERVER
    /* 数据驱动：文本来自状态，之后由 Observer 自动刷新，无需持有句柄 */
    if(p->bind) lv_label_bind_text(obj, p->bind, p->fmt);
    else if(p->text) lv_label_set_text(obj, p->text);
#else
    if(p->text) lv_label_set_text(obj, p->text);
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
#else
    LV_UNUSED(parent);
    LV_UNUSED(p);
    return NULL;
#endif
}

lv_obj_t * ui_button_create(lv_obj_t * parent, const UI_ButtonProps * p)
{
#if LV_USE_BUTTON
    lv_obj_t * obj = lv_button_create(parent);
    if(obj == NULL) return NULL;

    if(p->checkable) lv_obj_add_flag(obj, LV_OBJ_FLAG_CHECKABLE);

#if LV_USE_LABEL
    if(p->text || p->bind) {
        lv_obj_t * label = lv_label_create(obj);
        lv_obj_center(label);
#if LV_USE_OBSERVER
        if(p->bind) lv_label_bind_text(label, p->bind, p->fmt);
        else lv_label_set_text(label, p->text);
#else
        if(p->text) lv_label_set_text(label, p->text);
#endif
    }
#endif

    if(p->on_click) lv_obj_add_event_cb(obj, p->on_click, LV_EVENT_CLICKED, p->user_data);

#if LV_USE_OBSERVER
    /* 声明式的"点击后改状态"：把控制器里的样板事件回调消灭掉 */
    if(p->checked) {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_CHECKABLE);
        lv_obj_bind_checked(obj, p->checked);
    }
    if(p->click_toggle) lv_obj_add_subject_toggle_event(obj, p->click_toggle, LV_EVENT_CLICKED);
    if(p->click_set)    lv_obj_add_subject_set_int_event(obj, p->click_set, LV_EVENT_CLICKED, p->click_value);
    if(p->click_inc)    lv_obj_add_subject_increment_event(obj, p->click_inc, LV_EVENT_CLICKED, p->click_step);
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
#else
    LV_UNUSED(parent);
    LV_UNUSED(p);
    return NULL;
#endif
}

lv_obj_t * ui_slider_create(lv_obj_t * parent, const UI_SliderProps * p)
{
#if LV_USE_SLIDER
    lv_obj_t * obj = lv_slider_create(parent);
    if(obj == NULL) return NULL;

    if(p->mode) lv_slider_set_mode(obj, p->mode);
    if(p->min || p->max) lv_slider_set_range(obj, p->min, p->max ? p->max : 100);

#if LV_USE_OBSERVER
    if(p->bind) lv_slider_bind_value(obj, p->bind);
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
#else
    LV_UNUSED(parent);
    LV_UNUSED(p);
    return NULL;
#endif
}

lv_obj_t * ui_bar_create(lv_obj_t * parent, const UI_BarProps * p)
{
#if LV_USE_BAR
    lv_obj_t * obj = lv_bar_create(parent);
    if(obj == NULL) return NULL;

    if(p->min || p->max) lv_bar_set_range(obj, p->min, p->max ? p->max : 100);
    set_part_color(obj, p->indicator, LV_PART_INDICATOR);

#if LV_USE_OBSERVER
    if(p->bind) lv_bar_bind_value(obj, p->bind);
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
#else
    LV_UNUSED(parent);
    LV_UNUSED(p);
    return NULL;
#endif
}

lv_obj_t * ui_switch_create(lv_obj_t * parent, const UI_SwitchProps * p)
{
#if LV_USE_SWITCH
    lv_obj_t * obj = lv_switch_create(parent);
    if(obj == NULL) return NULL;

#if LV_USE_OBSERVER
    if(p->bind) lv_obj_bind_checked(obj, p->bind);
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
#else
    LV_UNUSED(parent);
    LV_UNUSED(p);
    return NULL;
#endif
}

lv_obj_t * ui_checkbox_create(lv_obj_t * parent, const UI_CheckboxProps * p)
{
#if LV_USE_CHECKBOX
    lv_obj_t * obj = lv_checkbox_create(parent);
    if(obj == NULL) return NULL;

    if(p->text) lv_checkbox_set_text(obj, p->text);

#if LV_USE_OBSERVER
    if(p->bind) lv_obj_bind_checked(obj, p->bind);
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
#else
    LV_UNUSED(parent);
    LV_UNUSED(p);
    return NULL;
#endif
}

lv_obj_t * ui_arc_create(lv_obj_t * parent, const UI_ArcProps * p)
{
#if LV_USE_ARC
    lv_obj_t * obj = lv_arc_create(parent);
    if(obj == NULL) return NULL;

    if(p->mode) lv_arc_set_mode(obj, p->mode);
    if(p->min || p->max) lv_arc_set_range(obj, p->min, p->max ? p->max : 100);
    set_part_color(obj, p->indicator, LV_PART_INDICATOR);

#if LV_USE_OBSERVER
    if(p->bind) lv_arc_bind_value(obj, p->bind);
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
#else
    LV_UNUSED(parent);
    LV_UNUSED(p);
    return NULL;
#endif
}

lv_obj_t * ui_dropdown_create(lv_obj_t * parent, const UI_DropdownProps * p)
{
#if LV_USE_DROPDOWN
    lv_obj_t * obj = lv_dropdown_create(parent);
    if(obj == NULL) return NULL;

    if(p->options) lv_dropdown_set_options(obj, p->options);

#if LV_USE_OBSERVER
    if(p->bind) lv_dropdown_bind_value(obj, p->bind);
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
#else
    LV_UNUSED(parent);
    LV_UNUSED(p);
    return NULL;
#endif
}

lv_obj_t * ui_roller_create(lv_obj_t * parent, const UI_RollerProps * p)
{
#if LV_USE_ROLLER
    lv_obj_t * obj = lv_roller_create(parent);
    if(obj == NULL) return NULL;

    if(p->options) lv_roller_set_options(obj, p->options, LV_ROLLER_MODE_NORMAL);

#if LV_USE_OBSERVER
    if(p->bind) lv_roller_bind_value(obj, p->bind);
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
#else
    LV_UNUSED(parent);
    LV_UNUSED(p);
    return NULL;
#endif
}

#if LV_USE_BUTTONMATRIX && LV_USE_OBSERVER
/** 选中态是状态的函数：状态一变就先清空再点亮那一个 */
static void btnmatrix_checked_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    lv_obj_t * obj = lv_observer_get_target_obj(observer);
    if(obj == NULL) return;

    lv_buttonmatrix_clear_button_ctrl_all(obj, LV_BUTTONMATRIX_CTRL_CHECKED);

    int32_t sel = lv_subject_get_int(subject);
    if(sel >= 0) lv_buttonmatrix_set_button_ctrl(obj, (uint32_t)sel, LV_BUTTONMATRIX_CTRL_CHECKED);
}
#endif

lv_obj_t * ui_buttonmatrix_create(lv_obj_t * parent, const UI_ButtonMatrixProps * p)
{
#if LV_USE_BUTTONMATRIX
    lv_obj_t * obj = lv_buttonmatrix_create(parent);
    if(obj == NULL) return NULL;

    if(p->map) lv_buttonmatrix_set_map(obj, p->map);
    if(p->one_checked) lv_buttonmatrix_set_one_checked(obj, true);
    if(p->on_click) lv_obj_add_event_cb(obj, p->on_click, LV_EVENT_VALUE_CHANGED, p->user_data);

#if LV_USE_OBSERVER
    /* 订阅要在设完 map 之后：清/设 ctrl 是按下标来的，得先有按钮 */
    if(p->checked) {
        lv_subject_add_observer_obj(p->checked, btnmatrix_checked_observer_cb, obj, NULL);
    }
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
#else
    LV_UNUSED(parent);
    LV_UNUSED(p);
    return NULL;
#endif
}

lv_obj_t * ui_image_create(lv_obj_t * parent, const UI_ImageProps * p)
{
#if LV_USE_IMAGE
    lv_obj_t * obj = lv_image_create(parent);
    if(obj == NULL) return NULL;

#if LV_USE_OBSERVER
    if(p->bind) lv_image_bind_src(obj, p->bind);
    else if(p->src) lv_image_set_src(obj, p->src);
#else
    if(p->src) lv_image_set_src(obj, p->src);
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
#else
    LV_UNUSED(parent);
    LV_UNUSED(p);
    return NULL;
#endif
}

lv_obj_t * ui_spinner_create(lv_obj_t * parent, const UI_SpinnerProps * p)
{
#if LV_USE_SPINNER
    lv_obj_t * obj = lv_spinner_create(parent);
    if(obj == NULL) return NULL;

    lv_spinner_set_anim_params(obj, p->period ? p->period : 1000, p->arc_length ? p->arc_length : 60);
    if(p->w == 0 && p->h == 0) lv_obj_set_size(obj, 40, 40);

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
#else
    LV_UNUSED(parent);
    LV_UNUSED(p);
    return NULL;
#endif
}

lv_obj_t * ui_textarea_create(lv_obj_t * parent, const UI_TextareaProps * p)
{
#if LV_USE_TEXTAREA
    lv_obj_t * obj = lv_textarea_create(parent);
    if(obj == NULL) return NULL;

    if(p->one_line)    lv_textarea_set_one_line(obj, true);
    if(p->password)    lv_textarea_set_password_mode(obj, true);
    if(p->max_length)  lv_textarea_set_max_length(obj, p->max_length);
    if(p->placeholder) lv_textarea_set_placeholder_text(obj, p->placeholder);
    if(p->text)        lv_textarea_set_text(obj, p->text);

#if LV_USE_OBSERVER
    /* LVGL 没有内建的 textarea 绑定，这里做一个双向绑定：
     * 状态变化 -> 刷新文本；用户输入 -> 回写状态。两侧都先比较再赋值，避免回环。 */
    if(p->bind) {
        lv_subject_add_observer_obj(p->bind, textarea_subject_observer_cb, obj, NULL);
        lv_obj_add_event_cb(obj, textarea_changed_event_cb, LV_EVENT_VALUE_CHANGED, p->bind);
    }
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
#else
    LV_UNUSED(parent);
    LV_UNUSED(p);
    return NULL;
#endif
}

lv_obj_t * ui_spacer_create(lv_obj_t * parent, const UI_SpacerProps * p)
{
    lv_obj_t * obj = plain_container(parent);
    if(obj == NULL) return NULL;

    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(obj, p->size ? p->size : 1, p->size ? p->size : 1);

    UI_Common common = UI_COMMON_OF(p);
    /* 既没有固定尺寸也没有指定 grow 时，默认吃掉全部剩余空间 */
    if(p->size == 0 && p->grow == 0) common.grow = 1;
    ui_apply_common(obj, &common);
    return obj;
}

lv_obj_t * ui_card_create(lv_obj_t * parent, const UI_CardProps * p)
{
    if(parent == NULL) return NULL;

    lv_obj_t * root = lv_obj_create(parent);
    if(root == NULL) return NULL;

    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(root, p->w ? p->w : LV_PCT(100), p->h ? p->h : LV_SIZE_CONTENT);
    lv_obj_set_style_radius(root, 10, 0);
    lv_obj_set_style_pad_all(root, 12, 0);
    lv_obj_set_style_pad_row(root, 8, 0);
#if LV_USE_FLEX
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
#endif

#if LV_USE_LABEL
    if(p->title || p->bind) {
        lv_obj_t * title = lv_label_create(root);
        if(p->title_font) lv_obj_set_style_text_font(title, p->title_font, 0);
        if(UI_IS_SET(p->title_color)) lv_obj_set_style_text_color(title, lv_color_hex(UI_HEX_OF(p->title_color)), 0);
#if LV_USE_OBSERVER
        if(p->bind) lv_label_bind_text(title, p->bind, p->fmt);
        else lv_label_set_text(title, p->title);
#else
        if(p->title) lv_label_set_text(title, p->title);
#endif
    }
#endif

    /* 内容区：UI_CARD(){ ... } 块里的 ui_parent 就是它 */
    lv_obj_t * content = plain_container(root);
    lv_obj_remove_flag(content, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(content, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_row(content, 6, 0);
    lv_obj_set_style_pad_column(content, 6, 0);
#if LV_USE_FLEX
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    if(p->h) lv_obj_set_flex_grow(content, 1);
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(root, &common);
    return content;
}

lv_obj_t * ui_titlebar_create(lv_obj_t * parent, const UI_TitleBarProps * p)
{
    if(parent == NULL) return NULL;

    lv_obj_t * root = plain_container(parent);
    if(root == NULL) return NULL;

    lv_obj_set_size(root, p->w ? p->w : LV_PCT(100), p->h ? p->h : 48);
    lv_obj_set_style_pad_column(root, 8, 0);
#if LV_USE_FLEX
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
#endif

#if LV_USE_BUTTON && LV_USE_LABEL
    if(p->back_text) {
        lv_obj_t * back = lv_button_create(root);
        lv_obj_t * back_label = lv_label_create(back);
        lv_label_set_text(back_label, p->back_text);
        lv_obj_center(back_label);
        if(p->on_back) lv_obj_add_event_cb(back, p->on_back, LV_EVENT_CLICKED, p->user_data);
    }
#endif

#if LV_USE_LABEL
    if(p->title || p->bind) {
        lv_obj_t * title = lv_label_create(root);
#if LV_USE_OBSERVER
        if(p->bind) lv_label_bind_text(title, p->bind, p->fmt);
        else lv_label_set_text(title, p->title);
#else
        if(p->title) lv_label_set_text(title, p->title);
#endif
    }
#endif

    /* 右侧插槽：UI_TITLEBAR(){ ... } 的内容渲染到这里，并自动靠右 */
    lv_obj_t * slot = plain_container(root);
    lv_obj_remove_flag(slot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(slot, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_pad_column(slot, 8, 0);
#if LV_USE_FLEX
    lv_obj_set_flex_grow(slot, 1);
    lv_obj_set_flex_flow(slot, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(slot, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(root, &common);
    return slot;
}

lv_obj_t * ui_row_create(lv_obj_t * parent, const UI_RowProps * p)
{
    if(parent == NULL) return NULL;

    lv_obj_t * root = plain_container(parent);
    if(root == NULL) return NULL;

    lv_obj_set_size(root, p->w ? p->w : LV_PCT(100), p->h ? p->h : LV_SIZE_CONTENT);
    lv_obj_set_style_pad_column(root, 8, 0);
#if LV_USE_FLEX
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
#endif

#if LV_USE_LABEL
    if(p->label) {
        lv_obj_t * l = lv_label_create(root);
        lv_label_set_text(l, p->label);
    }

    lv_obj_t * gap = plain_container(root);
    lv_obj_remove_flag(gap, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(gap, 1, 1);
#if LV_USE_FLEX
    lv_obj_set_flex_grow(gap, 1);
#endif

    if(p->value || p->bind) {
        lv_obj_t * v = lv_label_create(root);
        if(p->value_style) lv_obj_add_style(v, (lv_style_t *)p->value_style, 0);
        if(UI_IS_SET(p->value_color)) lv_obj_set_style_text_color(v, lv_color_hex(UI_HEX_OF(p->value_color)), 0);
#if LV_USE_OBSERVER
        if(p->bind) lv_label_bind_text(v, p->bind, p->fmt);
        else lv_label_set_text(v, p->value);
#else
        if(p->value) lv_label_set_text(v, p->value);
#endif
    }
#endif

    if(p->on_click) {
        lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(root, p->on_click, LV_EVENT_CLICKED, p->user_data);
    }

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(root, &common);
    return root;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static lv_obj_t * plain_container(lv_obj_t * parent)
{
    lv_obj_t * obj = lv_obj_create(parent);
    if(obj == NULL) return NULL;
    ui_make_transparent(obj);
    return obj;
}

static void set_part_color(lv_obj_t * obj, ui_color_t c, lv_part_t part)
{
    if(!UI_IS_SET(c)) return;
    lv_obj_set_style_bg_color(obj, lv_color_hex(UI_HEX_OF(c)), part);
    lv_obj_set_style_bg_opa(obj, UI_OPA_OF(c), part);
}

#if LV_USE_TEXTAREA && LV_USE_OBSERVER

static void textarea_subject_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    lv_obj_t * obj = lv_observer_get_target_obj(observer);
    const char * new_text = lv_subject_get_string(subject);
    if(obj == NULL || new_text == NULL) return;

    const char * cur = lv_textarea_get_text(obj);
    if(cur && lv_strcmp(cur, new_text) == 0) return;   /* 已一致，避免回环 */
    lv_textarea_set_text(obj, new_text);
}

static void textarea_changed_event_cb(lv_event_t * e)
{
    lv_obj_t * obj = lv_event_get_target_obj(e);
    lv_subject_t * subject = lv_event_get_user_data(e);
    const char * text = lv_textarea_get_text(obj);
    if(subject == NULL || text == NULL) return;

    const char * cur = lv_subject_get_string(subject);
    if(cur && lv_strcmp(cur, text) == 0) return;
    lv_subject_copy_string(subject, text);
}

#endif /*LV_USE_TEXTAREA && LV_USE_OBSERVER*/
