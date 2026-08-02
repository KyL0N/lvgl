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

/** 一个容器查询上下文。挂在对象上，对象销毁时自己摘掉 */
typedef struct ui_cq_t {
    struct ui_cq_t * next;
    lv_obj_t *       obj;
    lv_subject_t     cls;     /**< int: ui_size_class_t */
    lv_subject_t     width;   /**< int: 内容宽度 px */
} ui_cq_t;

typedef struct {
    ui_adapt_cb_t cb;
    void *        user_data;
} ui_adapt_dsc_t;

typedef struct {
    ui_size_class_t breakpoint;
    uint8_t         reverse;
} ui_stack_dsc_t;

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void resolution_changed_cb(lv_event_t * e);
static void refresh_metrics(void);
static void recompute_ui_scale(void);

static ui_cq_t * cq_find(const lv_obj_t * obj);
static ui_cq_t * cq_nearest(const lv_obj_t * obj);
static void      cq_publish(ui_cq_t * cq);
static void      cq_destroy(ui_cq_t * cq);
static void      cq_size_event_cb(lv_event_t * e);
static void      cq_delete_event_cb(lv_event_t * e);

static void adapt_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void stack_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void adapt_dsc_free_event_cb(lv_event_t * e);
static void stack_dsc_free_event_cb(lv_event_t * e);

/**********************
 *  GLOBAL VARIABLES
 **********************/

lv_subject_t ui_viewport_w;
lv_subject_t ui_viewport_h;
lv_subject_t ui_viewport_class;
lv_subject_t ui_viewport_landscape;
lv_subject_t ui_viewport_is_wide;
lv_subject_t ui_viewport_is_narrow;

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

static int32_t design_w;                /**< 0 = 不按设计稿等比缩放 */
static int32_t ui_scale_permille   = 1000;
static int32_t text_scale_permille = 1000;
static bool    ui_scale_manual;         /**< 显式设过就不再跟随设计稿宽度 */

static ui_cq_t * cq_list;               /**< 所有容器查询上下文 */

/**********************
 *      MACROS
 **********************/

/** 千分比缩放，先乘后除保留精度，四舍五入 */
#define SCALE_BY(px, permille) \
    ((int32_t)(((int64_t)(px) * (permille) + ((px) >= 0 ? 500 : -500)) / 1000))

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

    lv_subject_init_int(&ui_viewport_w, 0);
    lv_subject_init_int(&ui_viewport_h, 0);
    lv_subject_init_int(&ui_viewport_class, UI_SIZE_XS);
    lv_subject_init_int(&ui_viewport_landscape, 0);
    lv_subject_init_int(&ui_viewport_is_wide, 0);
    lv_subject_init_int(&ui_viewport_is_narrow, 1);

    initialized = true;
    refresh_metrics();

    /* 旋转和 lv_display_set_resolution() 都会发这个事件 */
    lv_display_add_event_cb(tracked_disp, resolution_changed_cb, LV_EVENT_RESOLUTION_CHANGED, NULL);
}

void ui_responsive_deinit(void)
{
    if(!initialized) return;

    /* 先拆容器查询：它们的 subject 上还挂着别人的观察者 */
    while(cq_list) cq_destroy(cq_list);

    if(tracked_disp) {
        lv_display_remove_event_cb_with_user_data(tracked_disp, resolution_changed_cb, NULL);
    }
    tracked_disp = NULL;

    lv_subject_deinit(&ui_viewport_w);
    lv_subject_deinit(&ui_viewport_h);
    lv_subject_deinit(&ui_viewport_class);
    lv_subject_deinit(&ui_viewport_landscape);
    lv_subject_deinit(&ui_viewport_is_wide);
    lv_subject_deinit(&ui_viewport_is_narrow);

    /* 全部恢复出厂设置：断点也要还原，否则 deinit 之后再 init 会继承上一次的配置 */
    initialized         = false;
    ui_scale_manual     = false;
    design_w            = 0;
    ui_scale_permille   = 1000;
    text_scale_permille = 1000;
    bp_sm = UI_BP_SM_DEFAULT;
    bp_md = UI_BP_MD_DEFAULT;
    bp_lg = UI_BP_LG_DEFAULT;
}

void ui_responsive_set_breakpoints(int32_t sm, int32_t md, int32_t lg)
{
    bp_sm = sm;
    bp_md = md;
    bp_lg = lg;
    if(!initialized) return;

    refresh_metrics();
    /* 断点变了，每个容器的档位都要重算 */
    for(ui_cq_t * cq = cq_list; cq; cq = cq->next) cq_publish(cq);
}

void ui_responsive_set_design_width(int32_t w)
{
    design_w        = w;
    ui_scale_manual = false;
    recompute_ui_scale();
}

void ui_responsive_set_ui_scale(int32_t permille)
{
    ui_scale_permille = permille > 0 ? permille : 1000;
    ui_scale_manual   = true;
}

int32_t ui_responsive_get_ui_scale(void)
{
    return ui_scale_permille;
}

void ui_responsive_set_ui_scale_from_dpi(void)
{
    lv_display_t * disp = tracked_disp ? tracked_disp : lv_display_get_default();
    int32_t dpi = disp ? lv_display_get_dpi(disp) : LV_DPI_DEF;
    ui_responsive_set_ui_scale((dpi * 1000) / 160);
}

void ui_responsive_set_text_scale(int32_t permille)
{
    text_scale_permille = permille > 0 ? permille : 1000;
}

int32_t ui_responsive_get_text_scale(void)
{
    return text_scale_permille;
}

int32_t ui_dp(int32_t px)
{
    if(ui_scale_permille == 1000) return px;
    return SCALE_BY(px, ui_scale_permille);
}

int32_t ui_sp(int32_t px)
{
    /* 两条轴串起来。分两步算是故意的：先按 UI 缩放落到实际像素，
     * 再乘用户的字号偏好 —— 反过来先放大再缩会多一次取整误差 */
    int32_t v = ui_dp(px);
    if(text_scale_permille == 1000) return v;
    return SCALE_BY(v, text_scale_permille);
}

int32_t ui_vw(int32_t percent)
{
    if(!initialized) return 0;
    return (lv_subject_get_int(&ui_viewport_w) * percent) / 100;
}

int32_t ui_vh(int32_t percent)
{
    if(!initialized) return 0;
    return (lv_subject_get_int(&ui_viewport_h) * percent) / 100;
}

ui_size_class_t ui_size_class_of_width(int32_t width_px)
{
    if(width_px < bp_sm)      return UI_SIZE_XS;
    else if(width_px < bp_md) return UI_SIZE_SM;
    else if(width_px < bp_lg) return UI_SIZE_MD;
    else                      return UI_SIZE_LG;
}

ui_size_class_t ui_viewport_get_class(void)
{
    if(!initialized) return UI_SIZE_XS;
    return (ui_size_class_t)lv_subject_get_int(&ui_viewport_class);
}

ui_size_class_t ui_size_class_of(const lv_obj_t * obj)
{
    if(!initialized) return UI_SIZE_XS;

    ui_cq_t * cq = cq_nearest(obj);
    if(cq == NULL) return ui_viewport_get_class();
    return (ui_size_class_t)lv_subject_get_int(&cq->cls);
}

int32_t ui_rv_of(const lv_obj_t * obj, int32_t xs, int32_t sm, int32_t md, int32_t lg)
{
    switch(ui_size_class_of(obj)) {
        case UI_SIZE_LG:
            return lg;
        case UI_SIZE_MD:
            return md;
        case UI_SIZE_SM:
            return sm;
        case UI_SIZE_XS:
        default:
            return xs;
    }
}

/*--------------------------------
 * 容器查询
 *--------------------------------*/

bool ui_container_query_enable(lv_obj_t * obj)
{
    if(obj == NULL || !initialized) return false;
    if(cq_find(obj) != NULL) return true;

    ui_cq_t * cq = lv_malloc_zeroed(sizeof(ui_cq_t));
    LV_ASSERT_MALLOC(cq);
    if(cq == NULL) return false;

    cq->obj = obj;

    /* 建树时布局多半还没跑，这里拿到的宽度可能是临时值。不要紧：
     * 布局一跑尺寸就变，SIZE_CHANGED 会把正确的值推上来 */
    int32_t w = lv_obj_get_content_width(obj);
    lv_subject_init_int(&cq->width, w);
    lv_subject_init_int(&cq->cls, (int32_t)ui_size_class_of_width(w));

    cq->next = cq_list;
    cq_list  = cq;

    lv_obj_add_event_cb(obj, cq_size_event_cb, LV_EVENT_SIZE_CHANGED, cq);
    lv_obj_add_event_cb(obj, cq_delete_event_cb, LV_EVENT_DELETE, cq);
    return true;
}

void ui_container_query_disable(lv_obj_t * obj)
{
    ui_cq_t * cq = cq_find(obj);
    if(cq) cq_destroy(cq);
}

bool ui_container_query_is_context(const lv_obj_t * obj)
{
    return cq_find(obj) != NULL;
}

lv_obj_t * ui_container_query_context(const lv_obj_t * obj)
{
    ui_cq_t * cq = cq_nearest(obj);
    return cq ? cq->obj : NULL;
}

lv_subject_t * ui_container_query_class(const lv_obj_t * obj)
{
    if(!initialized) return NULL;
    ui_cq_t * cq = cq_nearest(obj);
    return cq ? &cq->cls : &ui_viewport_class;
}

lv_subject_t * ui_container_query_width(const lv_obj_t * obj)
{
    if(!initialized) return NULL;
    ui_cq_t * cq = cq_nearest(obj);
    return cq ? &cq->width : &ui_viewport_w;
}

lv_observer_t * ui_adapt(lv_obj_t * obj, ui_adapt_cb_t cb, void * user_data)
{
    if(obj == NULL || cb == NULL) return NULL;

    lv_subject_t * cls = ui_container_query_class(obj);
    if(cls == NULL) {
        LV_LOG_WARN("ui_adapt() used before ui_responsive_init()");
        return NULL;
    }

    /* 回调本体放 user_data 里传不下（还要带调用方的 user_data），
     * 所以借观察者的 user_data 挂一个小描述符，随对象销毁 */
    ui_adapt_dsc_t * dsc = lv_malloc(sizeof(ui_adapt_dsc_t));
    LV_ASSERT_MALLOC(dsc);
    if(dsc == NULL) return NULL;

    dsc->cb        = cb;
    dsc->user_data = user_data;
    lv_obj_add_event_cb(obj, adapt_dsc_free_event_cb, LV_EVENT_DELETE, dsc);

    /* 订阅即触发：注册时就按当前档位跑一遍 */
    return lv_subject_add_observer_obj(cls, adapt_observer_cb, obj, dsc);
}

/*--------------------------------
 * UI_STACK
 *--------------------------------*/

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

    /* 参照物是**父容器**就近的那个上下文，不是 stack 自己 —— stack 的宽度
     * 由它决定的排列方向反过来影响，自己看自己会震荡 */
    lv_subject_t * cls = ui_container_query_class(parent);
    if(cls == NULL) {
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

    dsc->breakpoint = p->breakpoint ? p->breakpoint : UI_SIZE_MD;
    dsc->reverse    = p->reverse;

    lv_obj_add_event_cb(obj, stack_dsc_free_event_cb, LV_EVENT_DELETE, dsc);

    /* 订阅即触发：建树时就按当前档位定好方向，之后容器一变会实时翻转 */
    lv_subject_add_observer_obj(cls, stack_observer_cb, obj, dsc);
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

static void recompute_ui_scale(void)
{
    if(ui_scale_manual) return;

    if(design_w > 0 && initialized) {
        ui_scale_permille = (lv_subject_get_int(&ui_viewport_w) * 1000) / design_w;
    }
    else {
        ui_scale_permille = 1000;
    }
}

/** 把显示器的当前尺寸同步到各个 subject */
static void refresh_metrics(void)
{
    if(!initialized || tracked_disp == NULL) return;

    int32_t w = lv_display_get_horizontal_resolution(tracked_disp);
    int32_t h = lv_display_get_vertical_resolution(tracked_disp);

    ui_size_class_t cls = ui_size_class_of_width(w);

    /* 先更新尺寸，再更新档位：观察档位的代码读到的宽高一定是新的 */
    lv_subject_set_int(&ui_viewport_w, w);
    lv_subject_set_int(&ui_viewport_h, h);
    recompute_ui_scale();
    lv_subject_set_int(&ui_viewport_landscape, w >= h ? 1 : 0);
    lv_subject_set_int(&ui_viewport_is_wide, cls >= UI_SIZE_MD ? 1 : 0);
    lv_subject_set_int(&ui_viewport_is_narrow, cls <= UI_SIZE_SM ? 1 : 0);
    lv_subject_set_int(&ui_viewport_class, cls);
}

static ui_cq_t * cq_find(const lv_obj_t * obj)
{
    if(obj == NULL) return NULL;
    for(ui_cq_t * cq = cq_list; cq; cq = cq->next) {
        if(cq->obj == obj) return cq;
    }
    return NULL;
}

/** 沿父链找最近的上下文。找不到返回 NULL，表示"参照物是视口" */
static ui_cq_t * cq_nearest(const lv_obj_t * obj)
{
    if(cq_list == NULL) return NULL;   /* 常见情况：一个上下文都没有，直接走人 */

    for(const lv_obj_t * o = obj; o; o = lv_obj_get_parent(o)) {
        ui_cq_t * cq = cq_find(o);
        if(cq) return cq;
    }
    return NULL;
}

static void cq_publish(ui_cq_t * cq)
{
    int32_t w = lv_obj_get_content_width(cq->obj);

    /* 先宽度后档位，和视口那边一个道理：订阅档位的代码读到的宽度一定是新的。
     * 值没变时 lv_subject_set_int 不会通知，所以拖动缩放窗口那种每帧都在变
     * 尺寸的场景，只有真的跨过断点才会惊动订阅者 */
    lv_subject_set_int(&cq->width, w);
    lv_subject_set_int(&cq->cls, (int32_t)ui_size_class_of_width(w));
}

static void cq_destroy(ui_cq_t * cq)
{
    if(cq == NULL) return;

    if(cq_list == cq) {
        cq_list = cq->next;
    }
    else {
        for(ui_cq_t * p = cq_list; p; p = p->next) {
            if(p->next == cq) {
                p->next = cq->next;
                break;
            }
        }
    }

    if(cq->obj) {
        lv_obj_remove_event_cb_with_user_data(cq->obj, cq_size_event_cb, cq);
        lv_obj_remove_event_cb_with_user_data(cq->obj, cq_delete_event_cb, cq);
    }

    /* 子孙还挂在这两个 subject 上。lv_subject_deinit 会把观察者一个个摘掉，
     * 顺带把它们在对象上的清理回调也撤了，所以这里先于子孙销毁是安全的 */
    lv_subject_deinit(&cq->cls);
    lv_subject_deinit(&cq->width);
    lv_free(cq);
}

static void cq_size_event_cb(lv_event_t * e)
{
    cq_publish(lv_event_get_user_data(e));
}

static void cq_delete_event_cb(lv_event_t * e)
{
    cq_destroy(lv_event_get_user_data(e));
}

static void adapt_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    lv_obj_t * obj = lv_observer_get_target_obj(observer);
    ui_adapt_dsc_t * dsc = lv_observer_get_user_data(observer);
    if(obj == NULL || dsc == NULL) return;

    dsc->cb(obj, (ui_size_class_t)lv_subject_get_int(subject), dsc->user_data);
}

static void adapt_dsc_free_event_cb(lv_event_t * e)
{
    lv_free(lv_event_get_user_data(e));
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
