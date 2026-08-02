/**
 * @file ui_reactive.c
 */

/*********************
 *      INCLUDES
 *********************/

#include "ui_reactive.h"

#include <stdarg.h>

#if LV_USE_OBSERVER

/**********************
 *      TYPEDEFS
 **********************/

typedef struct {
    ui_render_cb_t then_render;
    ui_render_cb_t else_render;
    void *         user_data;
    int32_t        value;
    ui_cmp_t       op;
    int8_t         branch;      /**< 当前已渲染的分支：-1 未知 / 0 else / 1 then */
} ui_if_dsc_t;

typedef struct {
    ui_item_render_cb_t item_render;
    void *              user_data;
    uint32_t            max_items;
    uint32_t            rendered;       /**< 已渲染的"项"数（不是子节点数） */
    uint32_t            nodes_per_item; /**< 每项占几个顶层子节点，首次渲染时量出 */
    uint8_t             incremental;
} ui_for_dsc_t;

typedef struct {
    uint32_t       count;
    int32_t        values[UI_MATCH_MAX_CASES];
    ui_render_cb_t renders[UI_MATCH_MAX_CASES];
    ui_render_cb_t default_render;
    void *         user_data;
    lv_subject_t * subject;     /**< 选分支用的那个，重建触发源要回头读它 */
    int32_t        current;     /**< 当前已渲染的分支下标，-1 = 兜底，-2 = 未知 */
} ui_match_dsc_t;

#define UI_MATCH_BRANCH_NONE   (-2)
#define UI_MATCH_BRANCH_DEFAULT (-1)

/**********************
 *  STATIC PROTOTYPES
 **********************/

static bool cmp_int(int32_t a, ui_cmp_t op, int32_t b);
static lv_obj_t * mount_create(lv_obj_t * parent, const UI_Common * common);
static void if_dsc_free_event_cb(lv_event_t * e);
static void for_dsc_free_event_cb(lv_event_t * e);
static void match_dsc_free_event_cb(lv_event_t * e);
static void match_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void match_rebuild_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void * dsc_of(lv_obj_t * mount, lv_event_cb_t marker);
static void if_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void for_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void for_render(lv_obj_t * mount, ui_for_dsc_t * dsc, uint32_t count);
static void computed_observer_cb(lv_observer_t * observer, lv_subject_t * subject);

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

lv_obj_t * ui_if_create(lv_obj_t * parent, const UI_IfProps * p)
{
    if(parent == NULL || p->when == NULL) return NULL;

    UI_Common common = UI_COMMON_OF(p);
    lv_obj_t * mount = mount_create(parent, &common);
    if(mount == NULL) return NULL;

    ui_if_dsc_t * dsc = lv_malloc(sizeof(ui_if_dsc_t));
    LV_ASSERT_MALLOC(dsc);
    if(dsc == NULL) return mount;

    dsc->then_render = p->then_render;
    dsc->else_render = p->else_render;
    dsc->user_data   = p->user_data;
    dsc->value       = p->value;
    dsc->op          = p->op;
    dsc->branch      = -1;

    /* 描述符挂在删除事件的 user_data 上，而不是 lv_obj_set_user_data()：
     * 后者是使用者的地盘，`.init` 里写 user_data 是完全合理的用法 */
    lv_obj_add_event_cb(mount, if_dsc_free_event_cb, LV_EVENT_DELETE, dsc);

    /* 注册即触发一次，因此初始分支在建树时就渲染好了 */
    lv_subject_add_observer_obj(p->when, if_observer_cb, mount, dsc);
    return mount;
}

lv_obj_t * ui_for_create(lv_obj_t * parent, const UI_ForProps * p)
{
    if(parent == NULL || p->count == NULL || p->item_render == NULL) return NULL;

    UI_Common common = UI_COMMON_OF(p);
    lv_obj_t * mount = mount_create(parent, &common);
    if(mount == NULL) return NULL;

    ui_for_dsc_t * dsc = lv_malloc(sizeof(ui_for_dsc_t));
    LV_ASSERT_MALLOC(dsc);
    if(dsc == NULL) return mount;

    dsc->item_render    = p->item_render;
    dsc->user_data      = p->user_data;
    dsc->max_items      = p->max_items;
    dsc->incremental    = p->incremental;
    dsc->rendered       = 0;
    dsc->nodes_per_item = 0;

    lv_obj_add_event_cb(mount, for_dsc_free_event_cb, LV_EVENT_DELETE, dsc);

    lv_subject_add_observer_obj(p->count, for_observer_cb, mount, dsc);
    return mount;
}

void ui_for_refresh(lv_obj_t * mount)
{
    if(mount == NULL) return;

    ui_for_dsc_t * dsc = dsc_of(mount, for_dsc_free_event_cb);
    if(dsc == NULL) {
        LV_LOG_WARN("ui_for_refresh: not a UI_FOR mount point");
        return;
    }

    uint32_t count = dsc->rendered;
    lv_obj_clean(mount);
    dsc->rendered       = 0;
    dsc->nodes_per_item = 0;
    for_render(mount, dsc, count);
}

ui_match_builder_t ui_match_begin(lv_obj_t * parent, lv_subject_t * subject, const UI_MatchProps * p)
{
    ui_match_builder_t b;
    lv_memzero(&b, sizeof(b));

    b.subject      = subject;
    b.rebuild_when = p ? p->rebuild_when : NULL;
    b.user_data    = p ? p->user_data : NULL;

    if(parent && subject) {
        UI_Common common = UI_COMMON_OF(p);
        b.mount = mount_create(parent, &common);
    }
    return b;
}

void ui_match_case(ui_match_builder_t * b, int32_t value, ui_render_cb_t render)
{
    if(b == NULL || render == NULL) return;
    if(b->count >= UI_MATCH_MAX_CASES) {
        LV_LOG_WARN("UI_MATCH: more than %d cases, extra branches ignored "
                    "(raise UI_MATCH_MAX_CASES)", UI_MATCH_MAX_CASES);
        return;
    }
    b->values[b->count]  = value;
    b->renders[b->count] = render;
    b->count++;
}

void ui_match_default(ui_match_builder_t * b, ui_render_cb_t render)
{
    if(b == NULL) return;
    b->default_render = render;
}

void ui_match_end(ui_match_builder_t * b)
{
    if(b == NULL || b->mount == NULL || b->subject == NULL) return;

    ui_match_dsc_t * dsc = lv_malloc(sizeof(ui_match_dsc_t));
    LV_ASSERT_MALLOC(dsc);
    if(dsc == NULL) return;

    lv_memzero(dsc, sizeof(*dsc));
    dsc->count          = b->count;
    dsc->default_render = b->default_render;
    dsc->user_data      = b->user_data;
    dsc->subject        = b->subject;
    dsc->current        = UI_MATCH_BRANCH_NONE;
    for(uint32_t i = 0; i < b->count; i++) {
        dsc->values[i]  = b->values[i];
        dsc->renders[i] = b->renders[i];
    }

    lv_obj_add_event_cb(b->mount, match_dsc_free_event_cb, LV_EVENT_DELETE, dsc);

    /* 额外的重建源要**先**注册。两个观察者注册时都会立刻触发一次，先跑重建源
     * 那次会把分支建出来，随后主 subject 那次发现分支没变就直接返回 ——
     * 反过来注册的话建树期会白建一遍 */
    if(b->rebuild_when && b->rebuild_when != b->subject) {
        lv_subject_add_observer_obj(b->rebuild_when, match_rebuild_observer_cb, b->mount, dsc);
    }

    /* 注册即触发，命中的分支在建树时就渲染好了 */
    lv_subject_add_observer_obj(b->subject, match_observer_cb, b->mount, dsc);
}

void ui_computed_init(ui_computed_t * c, lv_subject_t * out, ui_compute_cb_t cb, void * user_data,
                      uint32_t src_cnt, ...)
{
    if(c == NULL || cb == NULL || src_cnt == 0) return;
    if(src_cnt > UI_COMPUTED_MAX_SRC) {
        LV_LOG_WARN("too many source subjects (%" LV_PRIu32 "), truncated to %d", src_cnt, UI_COMPUTED_MAX_SRC);
        src_cnt = UI_COMPUTED_MAX_SRC;
    }

    lv_memzero(c, sizeof(*c));
    c->out       = out;
    c->cb        = cb;
    c->user_data = user_data;
    c->src_cnt   = src_cnt;

    va_list ap;
    va_start(ap, src_cnt);
    for(uint32_t i = 0; i < src_cnt; i++) {
        c->src[i] = va_arg(ap, lv_subject_t *);
    }
    va_end(ap);

    /* 每次 lv_subject_add_observer() 都会立刻回调一次，N 个源就会算 N 遍。
     * 订阅期间先屏蔽回调，全部挂好之后再统一算一次。 */
    c->initializing = 1;
    for(uint32_t i = 0; i < src_cnt; i++) {
        if(c->src[i] == NULL) continue;
        c->observer[i] = lv_subject_add_observer(c->src[i], computed_observer_cb, c);
    }
    c->initializing = 0;

    cb(out, c->src, src_cnt, user_data);
}

void ui_computed_deinit(ui_computed_t * c)
{
    if(c == NULL) return;
    for(uint32_t i = 0; i < c->src_cnt; i++) {
        if(c->observer[i]) {
            lv_observer_remove(c->observer[i]);
            c->observer[i] = NULL;
        }
    }
    c->src_cnt = 0;
}

/* 桥接函数把 user_data 当作 ui_computed_t*，从里面取出真正的计算函数：
 * 函数指针与对象指针在 ISO C 里不能互转，所以不能直接塞进 user_data */
static void compute_int2_bridge(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * user_data)
{
    LV_UNUSED(cnt);
    ui_computed_t * c = user_data;
    /* ui_computed_init() 内部那次立即求值发生在函数指针写入之前，跳过即可 */
    if(c->int_fn.f2 == NULL) return;
    lv_subject_set_int(out, c->int_fn.f2(ui_src_int(src, 0), ui_src_int(src, 1)));
}

static void compute_int3_bridge(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * user_data)
{
    LV_UNUSED(cnt);
    ui_computed_t * c = user_data;
    if(c->int_fn.f3 == NULL) return;
    lv_subject_set_int(out, c->int_fn.f3(ui_src_int(src, 0), ui_src_int(src, 1), ui_src_int(src, 2)));
}

void ui_computed_init_int2(ui_computed_t * c, lv_subject_t * out, ui_compute2_int_cb_t fn,
                           lv_subject_t * a, lv_subject_t * b)
{
    if(c == NULL || fn == NULL) return;
    ui_computed_init(c, out, compute_int2_bridge, c, 2, a, b);
    /* ui_computed_init() 会先 memzero，所以函数指针必须在它之后写入；
     * 它内部那次立即求值发生在此之前，这里补算一次 */
    c->int_fn.f2 = fn;
    compute_int2_bridge(out, c->src, 2, c);
}

void ui_computed_init_int3(ui_computed_t * c, lv_subject_t * out, ui_compute3_int_cb_t fn,
                           lv_subject_t * a, lv_subject_t * b, lv_subject_t * c_src)
{
    if(c == NULL || fn == NULL) return;
    ui_computed_init(c, out, compute_int3_bridge, c, 3, a, b, c_src);
    c->int_fn.f3 = fn;
    compute_int3_bridge(out, c->src, 3, c);
}

int32_t ui_src_int(lv_subject_t ** src, uint32_t idx)
{
    if(src == NULL || src[idx] == NULL) return 0;
    return lv_subject_get_int(src[idx]);
}

const char * ui_src_string(lv_subject_t ** src, uint32_t idx)
{
    if(src == NULL || src[idx] == NULL) return NULL;
    return lv_subject_get_string(src[idx]);
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static bool cmp_int(int32_t a, ui_cmp_t op, int32_t b)
{
    switch(op) {
        case UI_CMP_NE:
            return a != b;
        case UI_CMP_GT:
            return a > b;
        case UI_CMP_GE:
            return a >= b;
        case UI_CMP_LT:
            return a < b;
        case UI_CMP_LE:
            return a <= b;
        case UI_CMP_EQ:
        default:
            return a == b;
    }
}

/**
 * 挂载点：视觉上完全透明，并继承父容器的布局，
 * 这样 UI_IF / UI_FOR 生成的子节点看起来就像直接写在父容器里一样。
 */
static lv_obj_t * mount_create(lv_obj_t * parent, const UI_Common * common)
{
    lv_obj_t * mount = lv_obj_create(parent);
    if(mount == NULL) return NULL;

    ui_make_transparent(mount);
    lv_obj_remove_flag(mount, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(mount, common->w ? common->w : LV_PCT(100), common->h ? common->h : LV_SIZE_CONTENT);
    ui_inherit_layout(mount, parent);
    ui_apply_common(mount, common);
    return mount;
}

static void if_dsc_free_event_cb(lv_event_t * e)
{
    lv_free(lv_event_get_user_data(e));
}

static void for_dsc_free_event_cb(lv_event_t * e)
{
    lv_free(lv_event_get_user_data(e));
}

/**
 * 从挂载点上取回描述符：扫一遍事件表，找那个以特定回调注册的删除事件。
 * 用不同的 marker 区分 UI_IF 与 UI_FOR，避免类型混淆。
 */
static void * dsc_of(lv_obj_t * mount, lv_event_cb_t marker)
{
    uint32_t cnt = lv_obj_get_event_count(mount);
    for(uint32_t i = 0; i < cnt; i++) {
        lv_event_dsc_t * e = lv_obj_get_event_dsc(mount, i);
        if(e && lv_event_dsc_get_cb(e) == marker) return lv_event_dsc_get_user_data(e);
    }
    return NULL;
}

static void if_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    lv_obj_t * mount = lv_observer_get_target_obj(observer);
    ui_if_dsc_t * dsc = lv_observer_get_user_data(observer);
    if(mount == NULL || dsc == NULL) return;

    bool cond = cmp_int(lv_subject_get_int(subject), dsc->op, dsc->value);
    int8_t branch = cond ? 1 : 0;

    /* v-if 的关键优化：只有分支真正切换时才重建子树 */
    if(branch == dsc->branch) return;
    dsc->branch = branch;

    lv_obj_clean(mount);

    ui_render_cb_t render = cond ? dsc->then_render : dsc->else_render;
    if(render) render(mount, dsc->user_data);
}

static void for_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    lv_obj_t * mount = lv_observer_get_target_obj(observer);
    ui_for_dsc_t * dsc = lv_observer_get_user_data(observer);
    if(mount == NULL || dsc == NULL) return;

    int32_t count = lv_subject_get_int(subject);
    if(count < 0) count = 0;
    for_render(mount, dsc, (uint32_t)count);
}

/**
 * 渲染一项，并核对它产生的顶层节点数是否与首项一致。
 * 不一致说明"每项节点数固定"的前提被打破，增量模式无法保证正确，就地降级为全量。
 */
static void for_render_one(lv_obj_t * mount, ui_for_dsc_t * dsc, uint32_t index, bool measure)
{
    uint32_t before = lv_obj_get_child_count(mount);
    dsc->item_render(mount, index, dsc->user_data);
    uint32_t added = lv_obj_get_child_count(mount) - before;

    if(!dsc->incremental) return;

    if(measure && dsc->nodes_per_item == 0) {
        dsc->nodes_per_item = added;
    }
    else if(added != dsc->nodes_per_item) {
        LV_LOG_WARN("UI_FOR: item %" LV_PRIu32 " created %" LV_PRIu32 " top-level node(s), "
                    "expected %" LV_PRIu32 "; falling back to full rebuild",
                    index, added, dsc->nodes_per_item);
        dsc->incremental = 0;
    }
}

static void for_render(lv_obj_t * mount, ui_for_dsc_t * dsc, uint32_t count)
{
    if(dsc->max_items && count > dsc->max_items) count = dsc->max_items;

    /* 全量策略：语义最简单，任何数据变化都不会残留旧内容 */
    if(!dsc->incremental) {
        lv_obj_clean(mount);
        dsc->rendered       = 0;
        dsc->nodes_per_item = 0;
        for(uint32_t i = 0; i < count; i++) {
            dsc->item_render(mount, i, dsc->user_data);
        }
        dsc->rendered = count;
        return;
    }

    /* 增量策略：只处理差量。前提是列表只在尾部追加/弹出；
     * 每项可以创建多个顶层节点，但各项必须一致（下面会核对）。 */
    if(dsc->rendered == 0) {
        lv_obj_clean(mount);
        dsc->nodes_per_item = 0;
        for(uint32_t i = 0; i < count; i++) {
            for_render_one(mount, dsc, i, true);
        }
    }
    else if(count < dsc->rendered) {
        uint32_t remove = (dsc->rendered - count) * dsc->nodes_per_item;
        uint32_t child_cnt = lv_obj_get_child_count(mount);
        if(remove > child_cnt) remove = child_cnt;
        for(uint32_t i = 0; i < remove; i++) {
            lv_obj_delete(lv_obj_get_child(mount, -1));   /* -1 = 最后一个子节点 */
        }
    }
    else {
        for(uint32_t i = dsc->rendered; i < count; i++) {
            for_render_one(mount, dsc, i, false);
        }
    }

    dsc->rendered = count;

    /* 上面降级成了全量模式：立刻按全量语义重建一次，保证这一帧就是对的 */
    if(!dsc->incremental) {
        dsc->rendered = 0;
        for_render(mount, dsc, count);
    }
}

static void match_dsc_free_event_cb(lv_event_t * e)
{
    lv_free(lv_event_get_user_data(e));
}

static void match_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    lv_obj_t * mount = lv_observer_get_target_obj(observer);
    ui_match_dsc_t * dsc = lv_observer_get_user_data(observer);
    if(mount == NULL || dsc == NULL) return;

    int32_t value = lv_subject_get_int(subject);

    int32_t branch = UI_MATCH_BRANCH_DEFAULT;
    for(uint32_t i = 0; i < dsc->count; i++) {
        if(dsc->values[i] == value) {
            branch = (int32_t)i;
            break;
        }
    }

    /* 和 UI_IF 一样：只有命中的分支变了才重建 */
    if(branch == dsc->current) return;
    dsc->current = branch;

    lv_obj_clean(mount);

    ui_render_cb_t render = (branch == UI_MATCH_BRANCH_DEFAULT) ? dsc->default_render : dsc->renders[branch];
    if(render) render(mount, dsc->user_data);
}

/**
 * `.rebuild_when` 的触发源变了：分支不变，但要按新条件重新建一遍。
 * 先把 current 置为"未知"再走正常流程，这样重建逻辑只有一份。
 */
static void match_rebuild_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    LV_UNUSED(subject);

    lv_obj_t * mount = lv_observer_get_target_obj(observer);
    ui_match_dsc_t * dsc = lv_observer_get_user_data(observer);
    if(mount == NULL || dsc == NULL || dsc->subject == NULL) return;

    dsc->current = UI_MATCH_BRANCH_NONE;
    match_observer_cb(observer, dsc->subject);
}

static void computed_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    LV_UNUSED(subject);
    ui_computed_t * c = lv_observer_get_user_data(observer);
    if(c == NULL || c->cb == NULL || c->initializing) return;
    c->cb(c->out, c->src, c->src_cnt, c->user_data);
}

#endif /*LV_USE_OBSERVER*/
