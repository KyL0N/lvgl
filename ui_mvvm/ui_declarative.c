/**
 * @file ui_declarative.c
 */

/*********************
 *      INCLUDES
 *********************/

#include "ui_declarative.h"
/* `.query` / `.show_from` 要用容器查询。ui_responsive.h 反过来包含本文件的头，
 * 但那是头文件之间的单向依赖，这里在 .c 里引它不构成环 */
#include "ui_responsive.h"

/*********************
 *      DEFINES
 *********************/

#define UI_OPA_OF(c)    ((lv_opa_t)((c) >> 24))
#define UI_HEX_OF(c)    ((uint32_t)((c) & 0x00FFFFFFu))
#define UI_IS_SET(c)    (UI_OPA_OF(c) != 0)

/**********************
 *  STATIC PROTOTYPES
 **********************/

static lv_obj_t * container_create(lv_obj_t * parent, const UI_ContainerProps * p, lv_flex_flow_t flow, bool use_flex);

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void ui_apply_common(lv_obj_t * obj, const UI_Common * c)
{
    if(obj == NULL || c == NULL) return;

    if(c->style) lv_obj_add_style(obj, (lv_style_t *)c->style, 0);

    if(c->w || c->h) {
        int32_t w = (c->w == UI_ZERO) ? 0 : (c->w ? c->w : lv_obj_get_style_width(obj, LV_PART_MAIN));
        int32_t h = (c->h == UI_ZERO) ? 0 : (c->h ? c->h : lv_obj_get_style_height(obj, LV_PART_MAIN));
        lv_obj_set_size(obj, w, h);
    }

    if(c->pad)      lv_obj_set_style_pad_all(obj, c->pad == UI_ZERO ? 0 : c->pad, 0);
    /* 分轴内边距压在 .pad 之后，于是 `.pad = 12, .pad_y = UI_ZERO` 是可写的 */
    if(c->pad_x)    lv_obj_set_style_pad_hor(obj, c->pad_x == UI_ZERO ? 0 : c->pad_x, 0);
    if(c->pad_y)    lv_obj_set_style_pad_ver(obj, c->pad_y == UI_ZERO ? 0 : c->pad_y, 0);
    if(c->gap) {
        int32_t gap = (c->gap == UI_ZERO) ? 0 : c->gap;
        lv_obj_set_style_pad_row(obj, gap, 0);
        lv_obj_set_style_pad_column(obj, gap, 0);
    }
    if(c->radius)   lv_obj_set_style_radius(obj, c->radius == UI_ZERO ? 0 : c->radius, 0);
    if(c->border_w) lv_obj_set_style_border_width(obj, c->border_w == UI_ZERO ? 0 : c->border_w, 0);

    if(UI_IS_SET(c->bg)) {
        lv_obj_set_style_bg_color(obj, lv_color_hex(UI_HEX_OF(c->bg)), 0);
        lv_obj_set_style_bg_opa(obj, UI_OPA_OF(c->bg), 0);
    }
    if(UI_IS_SET(c->border)) {
        lv_obj_set_style_border_color(obj, lv_color_hex(UI_HEX_OF(c->border)), 0);
        lv_obj_set_style_border_opa(obj, UI_OPA_OF(c->border), 0);
    }
    if(UI_IS_SET(c->text_color)) {
        lv_obj_set_style_text_color(obj, lv_color_hex(UI_HEX_OF(c->text_color)), 0);
        lv_obj_set_style_text_opa(obj, UI_OPA_OF(c->text_color), 0);
    }
    if(c->transparent) lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
    if(c->font)        lv_obj_set_style_text_font(obj, c->font, 0);

#if LV_USE_FLEX
    if(c->grow) lv_obj_set_flex_grow(obj, c->grow);
#endif

    /* 先设置对齐再设置偏移：lv_obj_align() 会覆盖 x/y */
    if(c->align) {
#if LV_USE_FLEX
        /* flex 容器会自己摆放子项，对齐设置会被静默忽略 —— 提示一下，
         * 这类"写了没反应"的问题很难自查。容器的排布请用 main_align/cross_align。 */
        lv_obj_t * parent = lv_obj_get_parent(obj);
        if(parent && lv_obj_get_style_layout(parent, LV_PART_MAIN) == LV_LAYOUT_FLEX) {
            LV_LOG_WARN(".align is ignored inside a flex container; "
                        "use the parent's .main_align / .cross_align instead");
        }
#endif
        lv_obj_align(obj, c->align, c->x, c->y);
    }
    else if(c->x || c->y) lv_obj_set_pos(obj, c->x, c->y);

    if(c->hidden)    lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    if(c->clickable) lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    if(c->no_scroll) lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);

#if LV_USE_OBSERVER
    /* v-show 的"真值"写法：非 0 显示 / 非 0 隐藏，没有"默认参考值为 0"的坑 */
    if(c->show_when)    lv_obj_bind_flag_if_eq(obj, c->show_when, LV_OBJ_FLAG_HIDDEN, 0);
    if(c->hide_when)    lv_obj_bind_flag_if_not_eq(obj, c->hide_when, LV_OBJ_FLAG_HIDDEN, 0);
    if(c->disable_when) lv_obj_bind_state_if_not_eq(obj, c->disable_when, LV_STATE_DISABLED, 0);

    /* 与具体值比较的写法 */
    if(c->show_if)   lv_obj_bind_flag_if_not_eq(obj, c->show_if, LV_OBJ_FLAG_HIDDEN, c->show_if_eq);
    if(c->enable_if)  lv_obj_bind_state_if_not_eq(obj, c->enable_if, LV_STATE_DISABLED, c->enable_if_eq);
    if(c->disable_if) lv_obj_bind_state_if_eq(obj, c->disable_if, LV_STATE_DISABLED, c->disable_if_eq);

    /* 条件样式。借 LV_STATE_USER_1 当"这个条件成立"的载体：
     * 状态位由绑定自动维护，外观差异全部落在样式表里，回调里一行 set_style 都没有。
     * 这是"聚焦的窗口更亮""选中的色板带个环"这类需求唯一需要写的东西。 */
    if(c->style_on && (c->style_when || c->style_if)) {
        lv_obj_add_style(obj, (lv_style_t *)c->style_on, LV_STATE_USER_1);
        if(c->style_when) lv_obj_bind_state_if_not_eq(obj, c->style_when, LV_STATE_USER_1, 0);
        else              lv_obj_bind_state_if_eq(obj, c->style_if, LV_STATE_USER_1, c->style_if_eq);
    }
    else if(c->style_on) {
        LV_LOG_WARN("ui: .style_on given without .style_when / .style_if; it will never apply");
    }

    /* 容器查询。`.query` 要在 `.w` 之后办：注册时会量一次内容宽度当初值 */
    if(c->query) ui_container_query_enable(obj);

    /* `.show_from` / `.show_upto` 问的是**父链**上最近的上下文，不含自己 ——
     * 自己也算的话，一个 `.query = 1, .show_upto = ...` 的容器就成了
     * "我显不显示取决于我有多宽"。CSS 的 @container 也是只往祖先找。 */
    if(c->show_from || c->show_upto) {
        lv_subject_t * cls = ui_container_query_class(lv_obj_get_parent(obj));
        if(cls == NULL) {
            LV_LOG_WARN("ui: .show_from/.show_upto used before ui_responsive_init()");
        }
        else {
            if(c->show_from) {
                lv_obj_bind_flag_if_lt(obj, cls, LV_OBJ_FLAG_HIDDEN, (int32_t)c->show_from - 1);
            }
            if(c->show_upto) {
                lv_obj_bind_flag_if_gt(obj, cls, LV_OBJ_FLAG_HIDDEN, (int32_t)c->show_upto - 1);
            }
        }
    }
#endif

    if(c->ref)  *c->ref = obj;
    if(c->init) c->init(obj, c->init_ud);
}

lv_obj_t * ui_box_create(lv_obj_t * parent, const UI_ContainerProps * p)
{
    return container_create(parent, p, LV_FLEX_FLOW_ROW, false);
}

lv_obj_t * ui_vbox_create(lv_obj_t * parent, const UI_ContainerProps * p)
{
    return container_create(parent, p, LV_FLEX_FLOW_COLUMN, true);
}

lv_obj_t * ui_hbox_create(lv_obj_t * parent, const UI_ContainerProps * p)
{
    return container_create(parent, p, LV_FLEX_FLOW_ROW, true);
}

void ui_make_transparent(lv_obj_t * obj)
{
    if(obj == NULL) return;
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_outline_width(obj, 0, 0);
    lv_obj_set_style_shadow_width(obj, 0, 0);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_pad_row(obj, 0, 0);
    lv_obj_set_style_pad_column(obj, 0, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

void ui_inherit_layout(lv_obj_t * obj, lv_obj_t * parent)
{
    if(obj == NULL || parent == NULL) return;

#if LV_USE_FLEX
    if(lv_obj_get_style_layout(parent, LV_PART_MAIN) == LV_LAYOUT_FLEX) {
        lv_obj_set_flex_flow(obj, lv_obj_get_style_flex_flow(parent, LV_PART_MAIN));
        lv_obj_set_style_pad_row(obj, lv_obj_get_style_pad_row(parent, LV_PART_MAIN), 0);
        lv_obj_set_style_pad_column(obj, lv_obj_get_style_pad_column(parent, LV_PART_MAIN), 0);
    }
#endif
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static lv_obj_t * container_create(lv_obj_t * parent, const UI_ContainerProps * p, lv_flex_flow_t flow, bool use_flex)
{
    if(parent == NULL) return NULL;

    lv_obj_t * obj = lv_obj_create(parent);
    if(obj == NULL) return NULL;

    /* 布局容器不该自带外观。
     *
     * LVGL 的默认主题会给每个 lv_obj 一套"卡片"样子：圆角、边框、底色、内边距，
     * 还有默认打开的 SCROLLABLE。纯排布用的容器一个都不需要，
     * 给了 `.style` 的容器更不需要 —— 它长什么样由那个共享样式说了算。
     *
     * 关键是**删样式**而不是设局部样式去盖：局部样式优先级高于 `.style` 挂上的
     * 共享样式，一盖就把主题整个架空了。之前用 ui_make_transparent() 走的就是
     * 设局部样式那条路，于是只能对没有 `.style` 的容器用；而跳过它的那些容器
     * 就把默认主题的圆角、边框和可滚动一起继承了下来 ——
     * 窗口里那圈多出来的圆角描边和右边那条滚动条，都是这么来的。
     *
     * 只删 MAIN，滚动条那一 part 的主题样式要留着。 */
    lv_obj_remove_style(obj, NULL, LV_PART_MAIN | LV_STATE_ANY);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(obj, p->w ? p->w : LV_PCT(100), p->h ? p->h : LV_SIZE_CONTENT);

#if LV_USE_FLEX
    if(use_flex) {
        lv_obj_set_flex_flow(obj, p->wrap ? (lv_flex_flow_t)(flow | LV_FLEX_WRAP) : flow);
        if(p->main_align || p->cross_align || p->track_align) {
            lv_obj_set_flex_align(obj, p->main_align, p->cross_align, p->track_align);
        }
    }
#else
    LV_UNUSED(flow);
    LV_UNUSED(use_flex);
#endif

    if(p->scrollable) {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(obj, p->scroll_dir ? p->scroll_dir : (use_flex && flow == LV_FLEX_FLOW_COLUMN ?
                                                                   LV_DIR_VER : LV_DIR_ALL));
        lv_obj_set_scrollbar_mode(obj, LV_SCROLLBAR_MODE_AUTO);
    }

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);
    return obj;
}
