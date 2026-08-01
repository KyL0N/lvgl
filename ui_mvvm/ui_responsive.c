/**
 * @file ui_responsive.c
 */

/*********************
 *      INCLUDES
 *********************/

#include "ui_responsive.h"

#if LV_USE_OBSERVER

/**********************
 *      TYPEDEFS
 **********************/

typedef struct {
    ui_screen_class_t breakpoint;
    uint8_t           reverse;
} ui_stack_dsc_t;

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void resolution_changed_cb(lv_event_t * e);
static void refresh_metrics(void);
static void stack_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void stack_dsc_free_event_cb(lv_event_t * e);

/**********************
 *  GLOBAL VARIABLES
 **********************/

lv_subject_t ui_screen_w;
lv_subject_t ui_screen_h;
lv_subject_t ui_screen_class;
lv_subject_t ui_screen_landscape;
lv_subject_t ui_screen_is_wide;
lv_subject_t ui_screen_is_narrow;

/**********************
 *  STATIC VARIABLES
 **********************/

static lv_display_t * tracked_disp;
static bool initialized;

#define UI_BP_SM_DEFAULT 480
#define UI_BP_MD_DEFAULT 768
#define UI_BP_LG_DEFAULT 1024

static int32_t bp_sm = UI_BP_SM_DEFAULT;
static int32_t bp_md = UI_BP_MD_DEFAULT;
static int32_t bp_lg = UI_BP_LG_DEFAULT;

static int32_t design_w;             /**< 0 = 不做等比缩放 */
static int32_t scale_permille = 1000;
static bool    scale_manual;         /**< 用户手动设过就不再自动算 */

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void ui_responsive_init(lv_display_t * disp)
{
    if(initialized) ui_responsive_deinit();

    tracked_disp = disp ? disp : lv_display_get_default();
    if(tracked_disp == NULL) {
        LV_LOG_WARN("ui_responsive_init: no display available");
        return;
    }

    lv_subject_init_int(&ui_screen_w, 0);
    lv_subject_init_int(&ui_screen_h, 0);
    lv_subject_init_int(&ui_screen_class, UI_SCREEN_XS);
    lv_subject_init_int(&ui_screen_landscape, 0);
    lv_subject_init_int(&ui_screen_is_wide, 0);
    lv_subject_init_int(&ui_screen_is_narrow, 1);

    initialized = true;
    refresh_metrics();

    /* 旋转和 lv_display_set_resolution() 都会发这个事件 */
    lv_display_add_event_cb(tracked_disp, resolution_changed_cb, LV_EVENT_RESOLUTION_CHANGED, NULL);
}

void ui_responsive_deinit(void)
{
    if(!initialized) return;

    if(tracked_disp) {
        lv_display_remove_event_cb_with_user_data(tracked_disp, resolution_changed_cb, NULL);
    }
    tracked_disp = NULL;

    lv_subject_deinit(&ui_screen_w);
    lv_subject_deinit(&ui_screen_h);
    lv_subject_deinit(&ui_screen_class);
    lv_subject_deinit(&ui_screen_landscape);
    lv_subject_deinit(&ui_screen_is_wide);
    lv_subject_deinit(&ui_screen_is_narrow);

    /* 全部恢复出厂设置：断点也要还原，否则 deinit 之后再 init 会继承上一次的配置 */
    initialized    = false;
    scale_manual   = false;
    design_w       = 0;
    scale_permille = 1000;
    bp_sm = UI_BP_SM_DEFAULT;
    bp_md = UI_BP_MD_DEFAULT;
    bp_lg = UI_BP_LG_DEFAULT;
}

void ui_responsive_set_breakpoints(int32_t sm, int32_t md, int32_t lg)
{
    bp_sm = sm;
    bp_md = md;
    bp_lg = lg;
    if(initialized) refresh_metrics();
}

void ui_responsive_set_design_width(int32_t w)
{
    design_w     = w;
    scale_manual = false;
    if(initialized) refresh_metrics();
    else if(w == 0) scale_permille = 1000;
}

void ui_responsive_set_scale(int32_t permille)
{
    scale_permille = permille > 0 ? permille : 1000;
    scale_manual   = true;
}

int32_t ui_responsive_get_scale(void)
{
    return scale_permille;
}

int32_t ui_sp(int32_t design_px)
{
    if(scale_permille == 1000) return design_px;
    /* 先乘后除，保留精度；四舍五入 */
    int64_t v = (int64_t)design_px * scale_permille;
    return (int32_t)((v + (v >= 0 ? 500 : -500)) / 1000);
}

int32_t ui_vw(int32_t percent)
{
    if(!initialized) return 0;
    return (lv_subject_get_int(&ui_screen_w) * percent) / 100;
}

int32_t ui_vh(int32_t percent)
{
    if(!initialized) return 0;
    return (lv_subject_get_int(&ui_screen_h) * percent) / 100;
}

int32_t ui_rv(int32_t xs, int32_t sm, int32_t md, int32_t lg)
{
    switch(ui_screen_get_class()) {
        case UI_SCREEN_LG:
            return lg;
        case UI_SCREEN_MD:
            return md;
        case UI_SCREEN_SM:
            return sm;
        case UI_SCREEN_XS:
        default:
            return xs;
    }
}

ui_screen_class_t ui_screen_get_class(void)
{
    if(!initialized) return UI_SCREEN_XS;
    return (ui_screen_class_t)lv_subject_get_int(&ui_screen_class);
}

lv_obj_t * ui_stack_create(lv_obj_t * parent, const UI_StackProps * p)
{
    if(parent == NULL) return NULL;

    lv_obj_t * obj = lv_obj_create(parent);
    if(obj == NULL) return NULL;

    ui_make_transparent(obj);
    lv_obj_set_size(obj, p->w ? p->w : LV_PCT(100), p->h ? p->h : LV_SIZE_CONTENT);

#if LV_USE_FLEX
    if(p->main_align || p->cross_align) {
        lv_obj_set_flex_align(obj, p->main_align, p->cross_align, LV_FLEX_ALIGN_START);
    }
#endif

    UI_Common common = UI_COMMON_OF(p);
    ui_apply_common(obj, &common);

    if(!initialized) {
        /* 没初始化就退化成竖排，不至于什么都不显示 */
#if LV_USE_FLEX
        lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
#endif
        LV_LOG_WARN("UI_STACK used before ui_responsive_init(); falling back to a column");
        return obj;
    }

    ui_stack_dsc_t * dsc = lv_malloc(sizeof(ui_stack_dsc_t));
    LV_ASSERT_MALLOC(dsc);
    if(dsc == NULL) return obj;

    dsc->breakpoint = p->breakpoint ? p->breakpoint : UI_SCREEN_MD;
    dsc->reverse    = p->reverse;

    lv_obj_add_event_cb(obj, stack_dsc_free_event_cb, LV_EVENT_DELETE, dsc);

    /* 订阅即触发：建树时就按当前屏幕定好方向，之后旋转会实时翻转 */
    lv_subject_add_observer_obj(&ui_screen_class, stack_observer_cb, obj, dsc);
    return obj;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static void resolution_changed_cb(lv_event_t * e)
{
    LV_UNUSED(e);
    refresh_metrics();
}

/** 把显示器的当前尺寸同步到各个 subject */
static void refresh_metrics(void)
{
    if(!initialized || tracked_disp == NULL) return;

    int32_t w = lv_display_get_horizontal_resolution(tracked_disp);
    int32_t h = lv_display_get_vertical_resolution(tracked_disp);

    ui_screen_class_t cls;
    if(w < bp_sm)      cls = UI_SCREEN_XS;
    else if(w < bp_md) cls = UI_SCREEN_SM;
    else if(w < bp_lg) cls = UI_SCREEN_MD;
    else               cls = UI_SCREEN_LG;

    if(!scale_manual) {
        scale_permille = (design_w > 0) ? (w * 1000) / design_w : 1000;
    }

    /* 先更新尺寸，再更新档位：观察档位的代码读到的宽高一定是新的 */
    lv_subject_set_int(&ui_screen_w, w);
    lv_subject_set_int(&ui_screen_h, h);
    lv_subject_set_int(&ui_screen_landscape, w >= h ? 1 : 0);
    lv_subject_set_int(&ui_screen_is_wide, cls >= UI_SCREEN_MD ? 1 : 0);
    lv_subject_set_int(&ui_screen_is_narrow, cls <= UI_SCREEN_SM ? 1 : 0);
    lv_subject_set_int(&ui_screen_class, cls);
}

static void stack_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    lv_obj_t * obj = lv_observer_get_target_obj(observer);
    ui_stack_dsc_t * dsc = lv_observer_get_user_data(observer);
    if(obj == NULL || dsc == NULL) return;

#if LV_USE_FLEX
    bool wide = lv_subject_get_int(subject) >= (int32_t)dsc->breakpoint;
    if(dsc->reverse) wide = !wide;
    lv_obj_set_flex_flow(obj, wide ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
#else
    LV_UNUSED(subject);
#endif
}

static void stack_dsc_free_event_cb(lv_event_t * e)
{
    lv_free(lv_event_get_user_data(e));
}

#endif /*LV_USE_OBSERVER*/
