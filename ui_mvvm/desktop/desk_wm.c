/**
 * @file desk_wm.c
 */

/*********************
 *      INCLUDES
 *********************/

#include "desk_wm.h"

#if LV_USE_OBSERVER

/*********************
 *      DEFINES
 *********************/

#define TITLE_MAX 32

/** 层叠新窗口时每次的偏移，以及最多叠几次就回到原点 */
#define CASCADE_STEP  28
#define CASCADE_WRAP  6

/**********************
 *  STATIC PROTOTYPES
 **********************/

static bool     id_valid(int32_t id);
static void     z_remove(int32_t id);
static void     z_push_top(int32_t id);
static void     clamp_frame_ex(lv_area_t * f, bool fit);
static void     clamp_frame(lv_area_t * f);
static void     apply_workarea_to_all(void);
static void     refocus_top(void);
static void     set_focus_flags(int32_t id);
static void     sync_visible(int32_t id);
static void     unminimize(int32_t id);
static void     make_title(int32_t id);
static int32_t  nth_visible_from_top(uint32_t n);
static uint32_t visible_count(void);
static void     place(int32_t id, const lv_area_t * a, desk_win_state_t state);
static void     arrange_current(void);
static void     refresh_running(void);
static void     bump_geom(void);

/**********************
 *  GLOBAL VARIABLES
 **********************/

lv_subject_t desk_wm_focused;
lv_subject_t desk_wm_count;
lv_subject_t desk_wm_geom_rev;
lv_subject_t desk_wm_snap_hint;
lv_subject_t desk_wm_layout;

/**********************
 *  STATIC VARIABLES
 **********************/

static bool       initialized;
static desk_win_t wins[DESK_WIN_MAX];

/** 层级栈：存窗口 id，下标 0 是最底层。只包含存在的窗口（含最小化的） */
static int32_t  z_stack[DESK_WIN_MAX];
static uint32_t z_n;

static lv_area_t workarea;

/** 每窗口的响应式状态。分开存是为了让 view 能一个一个地绑 */
static lv_subject_t open_subj[DESK_WIN_MAX];
static lv_subject_t visible_subj[DESK_WIN_MAX];
static lv_subject_t focus_subj[DESK_WIN_MAX];
static lv_subject_t app_subj[DESK_WIN_MAX];
static lv_subject_t title_subj[DESK_WIN_MAX];
static char         title_buf[DESK_WIN_MAX][TITLE_MAX];
static char         title_prev[DESK_WIN_MAX][TITLE_MAX];

/** 每个应用"有没有窗口开着"。0 号槽给 DESK_APP_NONE 占位，不会被用到 */
static lv_subject_t running_subj[DESK_APP_MAX + 1];

/** 下一个新窗口叠第几层 */
static uint32_t cascade_n;

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void desk_wm_init(void)
{
    if(initialized) desk_wm_deinit();

    lv_memzero(wins, sizeof(wins));
    z_n       = 0;
    cascade_n = 0;

    lv_subject_init_int(&desk_wm_focused, -1);
    lv_subject_init_int(&desk_wm_count, 0);
    lv_subject_init_int(&desk_wm_geom_rev, 0);
    lv_subject_init_int(&desk_wm_snap_hint, DESK_SNAP_NONE);
    lv_subject_init_int(&desk_wm_layout, DESK_LAYOUT_FLOATING);

    for(int32_t i = 0; i < DESK_WIN_MAX; i++) {
        lv_subject_init_int(&open_subj[i], 0);
        lv_subject_init_int(&visible_subj[i], 0);
        lv_subject_init_int(&focus_subj[i], 0);
        lv_subject_init_int(&app_subj[i], DESK_APP_NONE);
        title_buf[i][0]  = '\0';
        title_prev[i][0] = '\0';
        lv_subject_init_string(&title_subj[i], title_buf[i], title_prev[i], TITLE_MAX, "");
    }
    for(int32_t i = 0; i <= DESK_APP_MAX; i++) lv_subject_init_int(&running_subj[i], 0);

    /* 默认工作区是整个屏幕。真正的工作区（挖掉菜单栏和 Dock）由 view 在建树时给出 */
    lv_display_t * disp = lv_display_get_default();
    if(disp) {
        workarea.x1 = 0;
        workarea.y1 = 0;
        workarea.x2 = lv_display_get_horizontal_resolution(disp) - 1;
        workarea.y2 = lv_display_get_vertical_resolution(disp) - 1;
    }
    else {
        workarea.x1 = 0;
        workarea.y1 = 0;
        workarea.x2 = 1279;
        workarea.y2 = 799;
    }

    initialized = true;
}

void desk_wm_deinit(void)
{
    if(!initialized) return;
    initialized = false;

    for(int32_t i = 0; i < DESK_WIN_MAX; i++) {
        lv_subject_deinit(&open_subj[i]);
        lv_subject_deinit(&visible_subj[i]);
        lv_subject_deinit(&focus_subj[i]);
        lv_subject_deinit(&app_subj[i]);
        lv_subject_deinit(&title_subj[i]);
    }
    for(int32_t i = 0; i <= DESK_APP_MAX; i++) lv_subject_deinit(&running_subj[i]);

    lv_subject_deinit(&desk_wm_focused);
    lv_subject_deinit(&desk_wm_count);
    lv_subject_deinit(&desk_wm_geom_rev);
    lv_subject_deinit(&desk_wm_snap_hint);
    lv_subject_deinit(&desk_wm_layout);

    lv_memzero(wins, sizeof(wins));
    z_n = 0;
}

/*--------------------------------
 * 每窗口状态
 *--------------------------------*/

lv_subject_t * desk_wm_open_subject(int32_t id)
{
    return id_valid(id) ? &open_subj[id] : NULL;
}

lv_subject_t * desk_wm_visible_subject(int32_t id)
{
    return id_valid(id) ? &visible_subj[id] : NULL;
}

lv_subject_t * desk_wm_focus_subject(int32_t id)
{
    return id_valid(id) ? &focus_subj[id] : NULL;
}

lv_subject_t * desk_wm_app_subject(int32_t id)
{
    return id_valid(id) ? &app_subj[id] : NULL;
}

lv_subject_t * desk_wm_title_subject(int32_t id)
{
    return id_valid(id) ? &title_subj[id] : NULL;
}

lv_subject_t * desk_wm_app_running_subject(desk_app_t app)
{
    if(!initialized || (int32_t)app < 0 || (int32_t)app > DESK_APP_MAX) return NULL;
    return &running_subj[app];
}

int32_t desk_wm_top_of_app(desk_app_t app)
{
    if(!initialized) return -1;
    for(uint32_t i = z_n; i > 0; i--) {
        int32_t id = z_stack[i - 1];
        if(wins[id].used && wins[id].app == app) return id;
    }
    return -1;
}

/*--------------------------------
 * 工作区
 *--------------------------------*/

void desk_wm_set_workarea(const lv_area_t * area)
{
    if(!initialized || area == NULL) return;
    if(lv_area_get_width(area) <= 0 || lv_area_get_height(area) <= 0) return;

    workarea = *area;
    apply_workarea_to_all();
    arrange_current();   /* 平铺模式下按新工作区重新铺一遍 */
    bump_geom();
}

void desk_wm_get_workarea(lv_area_t * out)
{
    if(out) *out = workarea;
}

/*--------------------------------
 * 窗口命令
 *--------------------------------*/

int32_t desk_wm_spawn(desk_app_t app)
{
    if(!initialized) return -1;

    int32_t id = -1;
    for(int32_t i = 0; i < DESK_WIN_MAX; i++) {
        if(!wins[i].used) {
            id = i;
            break;
        }
    }
    if(id < 0) {
        LV_LOG_WARN("desk_wm: window pool full (%d), spawn ignored", DESK_WIN_MAX);
        return -1;
    }

    /* 同一应用已经开了几个，决定标题里的序号 */
    uint32_t serial = 1;
    for(int32_t i = 0; i < DESK_WIN_MAX; i++) {
        if(wins[i].used && wins[i].app == app && wins[i].serial >= serial) {
            serial = wins[i].serial + 1;
        }
    }

    desk_win_t * w = &wins[id];
    lv_memzero(w, sizeof(*w));
    w->used   = true;
    w->app    = app;
    w->serial = serial;
    w->state  = DESK_WIN_NORMAL;
    w->unmin  = DESK_WIN_NORMAL;

    /* 默认尺寸：工作区的一半上下，但不超过工作区，也不小于最小尺寸 */
    int32_t wa_w = lv_area_get_width(&workarea);
    int32_t wa_h = lv_area_get_height(&workarea);
    int32_t dw   = LV_MIN(ui_sp(520), (wa_w * 3) / 5);
    int32_t dh   = LV_MIN(ui_sp(360), (wa_h * 3) / 5);

    int32_t step = ui_sp(CASCADE_STEP) * (int32_t)(cascade_n % CASCADE_WRAP);
    cascade_n++;

    w->frame.x1 = workarea.x1 + ui_sp(48) + step;
    w->frame.y1 = workarea.y1 + ui_sp(36) + step;
    w->frame.x2 = w->frame.x1 + dw - 1;
    w->frame.y2 = w->frame.y1 + dh - 1;
    clamp_frame(&w->frame);
    w->restore = w->frame;

    lv_subject_set_int(&app_subj[id], (int32_t)app);
    lv_subject_set_int(&open_subj[id], 1);
    make_title(id);

    z_push_top(id);
    lv_subject_set_int(&desk_wm_count, lv_subject_get_int(&desk_wm_count) + 1);
    refresh_running();

    /* 屏幕太窄就没有"浮动窗口"这回事了，直接铺满 */
    if(wa_w < DESK_NARROW_W) {
        desk_wm_apply_snap(id, DESK_SNAP_TOP);
    }

    sync_visible(id);
    desk_wm_focus(id);
    arrange_current();   /* 平铺模式下新窗口要挤进格子里 */
    bump_geom();
    return id;
}

void desk_wm_close(int32_t id)
{
    if(!id_valid(id) || !wins[id].used) return;

    bool was_focused = (lv_subject_get_int(&desk_wm_focused) == id);

    wins[id].used = false;
    z_remove(id);

    lv_subject_set_int(&open_subj[id], 0);
    lv_subject_set_int(&visible_subj[id], 0);
    lv_subject_set_int(&focus_subj[id], 0);
    lv_subject_set_int(&app_subj[id], DESK_APP_NONE);
    lv_subject_copy_string(&title_subj[id], "");
    lv_subject_set_int(&desk_wm_count, lv_subject_get_int(&desk_wm_count) - 1);
    refresh_running();

    if(was_focused) refocus_top();
    arrange_current();
    bump_geom();
}

void desk_wm_close_all(void)
{
    if(!initialized) return;
    for(int32_t i = 0; i < DESK_WIN_MAX; i++) {
        if(wins[i].used) desk_wm_close(i);
    }
    cascade_n = 0;
}

void desk_wm_focus(int32_t id)
{
    if(!id_valid(id) || !wins[id].used) return;

    if(wins[id].state == DESK_WIN_MINIMIZED) unminimize(id);

    z_remove(id);
    z_push_top(id);
    set_focus_flags(id);
    bump_geom();
}

void desk_wm_minimize(int32_t id)
{
    if(!id_valid(id) || !wins[id].used) return;
    if(wins[id].state == DESK_WIN_MINIMIZED) return;

    wins[id].unmin = wins[id].state;
    wins[id].state = DESK_WIN_MINIMIZED;
    sync_visible(id);

    /* 层级不动 —— macOS 里从 Dock 点回来，窗口还在原来那一层 */
    if(lv_subject_get_int(&desk_wm_focused) == id) refocus_top();
    arrange_current();
    bump_geom();
}

void desk_wm_toggle_zoom(int32_t id)
{
    if(!id_valid(id) || !wins[id].used) return;

    if(wins[id].state == DESK_WIN_MINIMIZED) unminimize(id);

    desk_wm_apply_snap(id, wins[id].state == DESK_WIN_NORMAL ? DESK_SNAP_TOP : DESK_SNAP_NONE);
}

void desk_wm_apply_snap(int32_t id, desk_snap_t snap)
{
    if(!id_valid(id) || !wins[id].used) return;

    desk_win_t * w = &wins[id];
    if(w->state == DESK_WIN_MINIMIZED) unminimize(id);

    if(snap == DESK_SNAP_NONE) {
        if(w->state == DESK_WIN_NORMAL) return;
        w->frame = w->restore;
        clamp_frame(&w->frame);
        w->state = DESK_WIN_NORMAL;
    }
    else {
        /* 只在"从普通状态出发"时记还原点，否则贴左再贴右会把还原点冲掉 */
        if(w->state == DESK_WIN_NORMAL) w->restore = w->frame;

        desk_wm_snap_target(snap, &w->frame);
        switch(snap) {
            case DESK_SNAP_LEFT:
                w->state = DESK_WIN_TILED_LEFT;
                break;
            case DESK_SNAP_RIGHT:
                w->state = DESK_WIN_TILED_RIGHT;
                break;
            default:
                w->state = DESK_WIN_MAXIMIZED;
                break;
        }
    }

    w->unmin = w->state;
    bump_geom();
}

void desk_wm_set_frame(int32_t id, const lv_area_t * frame)
{
    if(!id_valid(id) || !wins[id].used || frame == NULL) return;

    desk_win_t * w = &wins[id];
    w->frame = *frame;
    clamp_frame(&w->frame);

    /* 手动挪过或改过大小，就不再算"最大化/贴边"了；此刻的几何就是新的还原点 */
    if(w->state != DESK_WIN_MINIMIZED) {
        w->state = DESK_WIN_NORMAL;
        w->unmin = DESK_WIN_NORMAL;
    }
    w->restore = w->frame;

    bump_geom();
}

void desk_wm_set_layout(desk_layout_t layout)
{
    if(!initialized) return;

    desk_layout_t prev = (desk_layout_t)lv_subject_get_int(&desk_wm_layout);

    /* 离开自由浮动之前，把手摆的位置存起来，切回来时好还原 */
    if(prev == DESK_LAYOUT_FLOATING && layout != DESK_LAYOUT_FLOATING) {
        for(int32_t i = 0; i < DESK_WIN_MAX; i++) {
            if(wins[i].used && wins[i].state == DESK_WIN_NORMAL) wins[i].restore = wins[i].frame;
        }
    }

    lv_subject_set_int(&desk_wm_layout, (int32_t)layout);

    if(layout == DESK_LAYOUT_FLOATING) {
        /* 回到自由浮动：把离开时存的位置一一还回去 */
        if(prev != DESK_LAYOUT_FLOATING) {
            for(int32_t i = 0; i < DESK_WIN_MAX; i++) {
                if(!wins[i].used) continue;
                lv_area_t f = wins[i].restore;
                clamp_frame(&f);
                place(i, &f, DESK_WIN_NORMAL);
            }
        }
    }
    else {
        arrange_current();
    }

    bump_geom();
}

/*--------------------------------
 * 查询
 *--------------------------------*/

bool desk_wm_is_open(int32_t id)
{
    return id_valid(id) && wins[id].used;
}

const desk_win_t * desk_wm_get(int32_t id)
{
    return (id_valid(id) && wins[id].used) ? &wins[id] : NULL;
}

const char * desk_wm_title(int32_t id)
{
    return id_valid(id) ? title_buf[id] : "";
}

uint32_t desk_wm_z_count(void)
{
    return z_n;
}

int32_t desk_wm_at_z(uint32_t depth)
{
    return depth < z_n ? z_stack[depth] : -1;
}

int32_t desk_wm_z_of(int32_t id)
{
    for(uint32_t i = 0; i < z_n; i++) {
        if(z_stack[i] == id) return (int32_t)i;
    }
    return -1;
}

desk_snap_t desk_wm_snap_at(int32_t px, int32_t py)
{
    if(!initialized) return DESK_SNAP_NONE;

    int32_t m = ui_sp(DESK_SNAP_MARGIN);

    /* 离工作区太远就当没在贴边，避免指针跑到 Dock 上还在提示 */
    if(px < workarea.x1 - m || px > workarea.x2 + m) return DESK_SNAP_NONE;
    if(py < workarea.y1 - m || py > workarea.y2 + m) return DESK_SNAP_NONE;

    /* 顶边优先：角落上按 macOS 的习惯是最大化，不是贴半边 */
    if(py <= workarea.y1 + m) return DESK_SNAP_TOP;
    if(px <= workarea.x1 + m) return DESK_SNAP_LEFT;
    if(px >= workarea.x2 - m) return DESK_SNAP_RIGHT;
    return DESK_SNAP_NONE;
}

void desk_wm_snap_target(desk_snap_t snap, lv_area_t * out)
{
    if(out == NULL) return;

    int32_t half = lv_area_get_width(&workarea) / 2;
    *out = workarea;

    if(snap == DESK_SNAP_LEFT) {
        out->x2 = workarea.x1 + half - 1;
    }
    else if(snap == DESK_SNAP_RIGHT) {
        out->x1 = workarea.x1 + half;
    }
    /* TOP 和 NONE 都是整个工作区 */
}

void desk_wm_set_snap_hint(desk_snap_t snap)
{
    if(!initialized) return;
    lv_subject_set_int(&desk_wm_snap_hint, (int32_t)snap);
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static bool id_valid(int32_t id)
{
    return initialized && id >= 0 && id < DESK_WIN_MAX;
}

static void z_remove(int32_t id)
{
    for(uint32_t i = 0; i < z_n; i++) {
        if(z_stack[i] != id) continue;
        for(uint32_t j = i; j + 1 < z_n; j++) z_stack[j] = z_stack[j + 1];
        z_n--;
        return;
    }
}

static void z_push_top(int32_t id)
{
    if(z_n >= DESK_WIN_MAX) return;   /* 不可能发生：栈和窗口池一样大 */
    z_stack[z_n++] = id;
}

/**
 * 把矩形收拾干净：不小于最小尺寸、不大于工作区，位置按 `fit` 分两档。
 * 这是唯一一处写死"窗口不能跑到哪去"的地方，拖拽、缩放、改分辨率都走它。
 *
 * @param fit false —— 用户自己拖的，允许拖出去一部分，只保证还抓得回来；
 *            true  —— 系统性变化（改分辨率），整个窗口挪回工作区内。
 *
 * 这两档不能合并：拖窗口到屏幕边上是正常操作，而分辨率变小之后把窗口半截留在
 * 屏幕外则纯粹是 bug —— 用户没做任何事，窗口却自己跑掉了。
 */
static void clamp_frame_ex(lv_area_t * f, bool fit)
{
    int32_t wa_w = lv_area_get_width(&workarea);
    int32_t wa_h = lv_area_get_height(&workarea);

    int32_t min_w = LV_MIN(ui_sp(DESK_WIN_MIN_W), wa_w);
    int32_t min_h = LV_MIN(ui_sp(DESK_WIN_MIN_H), wa_h);

    int32_t w = lv_area_get_width(f);
    int32_t h = lv_area_get_height(f);
    w = LV_CLAMP(min_w, w, wa_w);
    h = LV_CLAMP(min_h, h, wa_h);

    int32_t x, y;
    if(fit) {
        /* 尺寸已经收进工作区了，所以这两个区间一定非空 */
        x = LV_CLAMP(workarea.x1, f->x1, workarea.x2 - w + 1);
        y = LV_CLAMP(workarea.y1, f->y1, workarea.y2 - h + 1);
    }
    else {
        /* 至少留这么多像素在工作区内。窗口比这还小的话，就以窗口本身为准 */
        int32_t keep   = ui_sp(DESK_WIN_KEEP_VISIBLE);
        int32_t keep_x = LV_MIN(keep, w);
        int32_t keep_y = LV_MIN(keep, h);

        x = LV_CLAMP(workarea.x1 + keep_x - w, f->x1, workarea.x2 - keep_x + 1);
        /* 纵向不许越过工作区上沿：标题栏钻到菜单栏底下就再也拖不出来了 */
        y = LV_CLAMP(workarea.y1, f->y1, workarea.y2 - keep_y + 1);
    }

    f->x1 = x;
    f->y1 = y;
    f->x2 = x + w - 1;
    f->y2 = y + h - 1;
}

static void clamp_frame(lv_area_t * f)
{
    clamp_frame_ex(f, false);
}

/**
 * 屏幕尺寸变了之后重新安置所有窗口。
 * 最大化/贴边的窗口跟着工作区走，浮动的窗口钳回可视区 —— 这是"屏幕尺寸即状态"
 * 在窗口管理里最实在的一处体现：分辨率一变，没有任何窗口会失联。
 */
static void apply_workarea_to_all(void)
{
    for(int32_t i = 0; i < DESK_WIN_MAX; i++) {
        desk_win_t * w = &wins[i];
        if(!w->used) continue;

        desk_win_state_t eff = (w->state == DESK_WIN_MINIMIZED) ? w->unmin : w->state;
        switch(eff) {
            case DESK_WIN_MAXIMIZED:
                desk_wm_snap_target(DESK_SNAP_TOP, &w->frame);
                break;
            case DESK_WIN_TILED_LEFT:
                desk_wm_snap_target(DESK_SNAP_LEFT, &w->frame);
                break;
            case DESK_WIN_TILED_RIGHT:
                desk_wm_snap_target(DESK_SNAP_RIGHT, &w->frame);
                break;
            default:
                clamp_frame_ex(&w->frame, true);
                break;
        }
        /* 还原点也要跟着钳，否则从最大化还原回去会落在屏幕外 */
        clamp_frame_ex(&w->restore, true);
    }
}

static void refocus_top(void)
{
    for(uint32_t i = z_n; i > 0; i--) {
        int32_t id = z_stack[i - 1];
        if(wins[id].used && wins[id].state != DESK_WIN_MINIMIZED) {
            set_focus_flags(id);
            return;
        }
    }
    set_focus_flags(-1);
}

static void set_focus_flags(int32_t id)
{
    int32_t old = lv_subject_get_int(&desk_wm_focused);
    if(old == id) return;

    if(old >= 0 && old < DESK_WIN_MAX) lv_subject_set_int(&focus_subj[old], 0);
    if(id >= 0) lv_subject_set_int(&focus_subj[id], 1);
    lv_subject_set_int(&desk_wm_focused, id);
}

static void sync_visible(int32_t id)
{
    bool vis = wins[id].used && wins[id].state != DESK_WIN_MINIMIZED;
    lv_subject_set_int(&visible_subj[id], vis ? 1 : 0);
}

static void unminimize(int32_t id)
{
    if(wins[id].state != DESK_WIN_MINIMIZED) return;
    wins[id].state = wins[id].unmin;
    sync_visible(id);
}

static void make_title(int32_t id)
{
    const char * name = desktop_vm_app_name(wins[id].app);
    char buf[TITLE_MAX];

    if(wins[id].serial > 1) lv_snprintf(buf, sizeof(buf), "%s %u", name, (unsigned)wins[id].serial);
    else lv_snprintf(buf, sizeof(buf), "%s", name);

    lv_subject_copy_string(&title_subj[id], buf);
}

/** 从最上层往下数第 n 个"没被最小化"的窗口 */
static int32_t nth_visible_from_top(uint32_t n)
{
    uint32_t seen = 0;
    for(uint32_t i = z_n; i > 0; i--) {
        int32_t id = z_stack[i - 1];
        if(!wins[id].used || wins[id].state == DESK_WIN_MINIMIZED) continue;
        if(seen == n) return id;
        seen++;
    }
    return -1;
}

static uint32_t visible_count(void)
{
    uint32_t n = 0;
    for(int32_t i = 0; i < DESK_WIN_MAX; i++) {
        if(wins[i].used && wins[i].state != DESK_WIN_MINIMIZED) n++;
    }
    return n;
}

/**
 * 摆一个窗口，但**不动 `restore`**。
 * 平铺是"临时安排"，还原点归 `desk_wm_set_layout` / `desk_wm_apply_snap` 管，
 * 否则连切两次布局就把用户手摆的位置冲没了。
 */
static void place(int32_t id, const lv_area_t * a, desk_win_state_t state)
{
    desk_win_t * w = &wins[id];
    w->frame = *a;
    if(w->state == DESK_WIN_MINIMIZED) {
        w->unmin = state;   /* 还藏着的窗口只改"回来时长什么样" */
    }
    else {
        w->state = state;
        w->unmin = state;
    }
}

/**
 * 按当前布局模式把窗口铺一遍。自由浮动时什么都不做。
 * 开窗、关窗、最小化、改分辨率都会调它，所以平铺模式下格子始终是满的。
 */
static void arrange_current(void)
{
    if(!initialized) return;

    desk_layout_t layout = (desk_layout_t)lv_subject_get_int(&desk_wm_layout);
    if(layout == DESK_LAYOUT_FLOATING) return;

    uint32_t n = visible_count();
    if(n == 0) return;

    lv_area_t a;

    if(layout == DESK_LAYOUT_SPLIT) {
        int32_t left = nth_visible_from_top(0);
        if(n == 1) {
            desk_wm_snap_target(DESK_SNAP_TOP, &a);
            place(left, &a, DESK_WIN_MAXIMIZED);
            return;
        }
        desk_wm_snap_target(DESK_SNAP_LEFT, &a);
        place(left, &a, DESK_WIN_TILED_LEFT);
        desk_wm_snap_target(DESK_SNAP_RIGHT, &a);
        place(nth_visible_from_top(1), &a, DESK_WIN_TILED_RIGHT);
        return;
    }

    /* 四宫格，但格子数跟着窗口数走：1 满屏 / 2 左右 / 3 左整+右上下 / 4 真四宫格 */
    uint32_t cells  = n > 4 ? 4 : n;
    int32_t  half_w = lv_area_get_width(&workarea) / 2;
    int32_t  half_h = lv_area_get_height(&workarea) / 2;

    for(uint32_t i = 0; i < cells; i++) {
        int32_t id = nth_visible_from_top(i);
        if(id < 0) break;

        a = workarea;
        desk_win_state_t st = DESK_WIN_NORMAL;

        if(cells == 1) {
            st = DESK_WIN_MAXIMIZED;
        }
        else if(cells == 2) {
            desk_wm_snap_target(i == 0 ? DESK_SNAP_LEFT : DESK_SNAP_RIGHT, &a);
            st = i == 0 ? DESK_WIN_TILED_LEFT : DESK_WIN_TILED_RIGHT;
        }
        else if(cells == 3 && i == 0) {
            desk_wm_snap_target(DESK_SNAP_LEFT, &a);
            st = DESK_WIN_TILED_LEFT;
        }
        else if(cells == 3) {
            a.x1 = workarea.x1 + half_w;
            a.y1 = (i == 1) ? workarea.y1 : workarea.y1 + half_h;
            a.y2 = (i == 1) ? workarea.y1 + half_h - 1 : workarea.y2;
        }
        else {
            int32_t col = (int32_t)(i % 2);
            int32_t row = (int32_t)(i / 2);
            a.x1 = workarea.x1 + col * half_w;
            a.y1 = workarea.y1 + row * half_h;
            /* 右列/下行直接顶到边，宽高是奇数时不至于漏出一条缝 */
            a.x2 = col == 0 ? workarea.x1 + half_w - 1 : workarea.x2;
            a.y2 = row == 0 ? workarea.y1 + half_h - 1 : workarea.y2;
        }

        place(id, &a, st);
    }
}

static void refresh_running(void)
{
    for(int32_t app = 1; app <= DESK_APP_MAX; app++) {
        int32_t any = 0;
        for(int32_t i = 0; i < DESK_WIN_MAX; i++) {
            if(wins[i].used && (int32_t)wins[i].app == app) {
                any = 1;
                break;
            }
        }
        lv_subject_set_int(&running_subj[app], any);
    }
}

static void bump_geom(void)
{
    lv_subject_set_int(&desk_wm_geom_rev, lv_subject_get_int(&desk_wm_geom_rev) + 1);
}

#endif /*LV_USE_OBSERVER*/
