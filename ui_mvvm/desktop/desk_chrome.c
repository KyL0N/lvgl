/**
 * @file desk_chrome.c
 * @brief 壁纸 / 菜单栏 / Dock。
 *
 * 这一层几乎全是声明式写法，值得看的只有两处：
 *
 *  - **菜单栏左上角的应用名跟着焦点走**，用的是计算属性：
 *    `desk_wm_focused` -> 一个字符串状态 -> 标签 `.bind`。焦点变了标签自己就变，
 *    中间没有一行"记得更新菜单栏"的代码。
 *  - **Dock 的运行指示点绑的是 WM 的派生状态**，不是 Dock 自己数出来的。
 *
 * 注意：LVGL 内置字体不含中文字形，界面文案用 ASCII，中文只在注释里。
 */

/*********************
 *      INCLUDES
 *********************/

#include "desk_chrome.h"
#include "desk_wm.h"
#include "desk_apps.h"
#include "desk_theme.h"

/*********************
 *      DEFINES
 *********************/

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void compute_focus_title(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud);
static void on_dock_clicked(lv_event_t * e);
static void dock_scale_exec(void * var, int32_t v);
static void dock_hover_cb(lv_event_t * e);
static void dock_deleted_cb(lv_event_t * e);
static void menubar_deleted_cb(lv_event_t * e);

/**********************
 *  STATIC VARIABLES
 **********************/

/** 菜单栏左上角那个"当前应用"名字，由焦点算出来 */
static ui_computed_t focus_title_cmp;
static lv_subject_t  focus_title;
static char          focus_title_buf[32];
static char          focus_title_prev[32];
static bool          focus_title_ready;

/** Dock 上每个应用的图标，最小化动画要拿它们的位置当落点 */
static lv_obj_t * dock_slots[DESK_APP_MAX + 1];

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void desk_chrome_menubar(lv_obj_t * ui_parent)
{
    lv_obj_t * bar = NULL;

    /* 计算属性的生命周期跟着菜单栏走：它订阅的是 desk_wm 的状态，
     * 菜单栏没了就得退订，否则下一次 desk_wm_deinit() 会留下野订阅 */
    if(focus_title_ready) ui_computed_deinit(&focus_title_cmp);
    else lv_subject_init_string(&focus_title, focus_title_buf, focus_title_prev,
                                sizeof(focus_title_buf), "Finder");
    UI_COMPUTED(&focus_title_cmp, &focus_title, compute_focus_title, &desk_wm_focused);
    focus_title_ready = true;

    UI_HBOX(.ref = &bar, .w = UI_FILL, .h = UI_SP(DESK_H_MENUBAR), .pad = UI_SP(DESK_SPACE_MD),
            .gap = UI_SP(DESK_SPACE_LG), .style = desk_style(DESK_STYLE_MENUBAR),
            .align = LV_ALIGN_TOP_MID, .cross_align = LV_FLEX_ALIGN_CENTER) {

        UI_LABEL(.text = LV_SYMBOL_HOME, .style = desk_style(DESK_STYLE_LABEL));
        /* 焦点换个窗口，这里的名字自己就跟着换 */
        UI_LABEL(.bind = &focus_title, .style = desk_style(DESK_STYLE_LABEL),
                 .font = desk_font(DESK_FONT_CALLOUT));
        UI_LABEL(.text = "File", .style = desk_style(DESK_STYLE_LABEL_SECONDARY),
                 .font = desk_font(DESK_FONT_CALLOUT));
        UI_LABEL(.text = "Window", .style = desk_style(DESK_STYLE_LABEL_SECONDARY),
                 .font = desk_font(DESK_FONT_CALLOUT));

        UI_SPACER();

        UI_LABEL(.bind = &desk_weather_summary, .style = desk_style(DESK_STYLE_LABEL_SECONDARY),
                 .font = desk_font(DESK_FONT_CALLOUT));
        UI_LABEL(.bind = &desk_clock, .style = desk_style(DESK_STYLE_LABEL),
                 .font = desk_font(DESK_FONT_CALLOUT));
    }

    if(bar) lv_obj_add_event_cb(bar, menubar_deleted_cb, LV_EVENT_DELETE, NULL);
}

void desk_chrome_dock(lv_obj_t * ui_parent)
{
    lv_obj_t * dock = NULL;

    lv_memzero(dock_slots, sizeof(dock_slots));

    UI_HBOX(.ref = &dock, .w = UI_CONTENT, .h = UI_SP(DESK_H_DOCK), .pad = UI_SP(DESK_SPACE_SM),
            .gap = UI_SP(DESK_SPACE_XS + 2), .style = desk_style(DESK_STYLE_DOCK),
            .align = LV_ALIGN_BOTTOM_MID, .y = -UI_SP(DESK_SPACE_SM),
            .cross_align = LV_FLEX_ALIGN_CENTER) {

        for(int32_t app = 1; app <= DESK_APP_MAX; app++) {
            lv_obj_t * icon = NULL;

            UI_VBOX(.w = UI_SP(DESK_W_DOCK_SLOT), .h = UI_CONTENT, .pad = UI_ZERO,
                    .gap = UI_SP(DESK_SPACE_XS - 1), .transparent = 1,
                    .cross_align = LV_FLEX_ALIGN_CENTER) {

                UI_BUTTON(.ref = &icon, .text = desk_app_icon((desk_app_t)app),
                          .w = UI_SP(DESK_D_DOCK_ICON), .h = UI_SP(DESK_D_DOCK_ICON),
                          .style = desk_style(DESK_STYLE_DOCK_ICON),
                          .on_click = on_dock_clicked, .user_data = (void *)(uintptr_t)app);

                /* 运行指示点绑的是 WM 的派生状态，Dock 自己不数窗口 */
                UI_BOX(.w = UI_SP(DESK_SPACE_XS), .h = UI_SP(DESK_SPACE_XS),
                       .radius = UI_SP(DESK_SPACE_XS / 2), .bg = desk_color(DESK_COLOR_LABEL),
                       .show_when = desk_wm_app_running_subject((desk_app_t)app));
            }

            if(icon == NULL) continue;
            dock_slots[app] = icon;

            /* hover 放大。没有 LV_STATE_HOVERED 这种状态位，只能自己收 hover 事件 */
            lv_obj_add_event_cb(icon, dock_hover_cb, LV_EVENT_HOVER_OVER, NULL);
            lv_obj_add_event_cb(icon, dock_hover_cb, LV_EVENT_HOVER_LEAVE, NULL);
            lv_obj_set_style_transform_pivot_x(icon, UI_SP(DESK_D_DOCK_ICON) / 2, 0);
            lv_obj_set_style_transform_pivot_y(icon, UI_SP(DESK_D_DOCK_ICON), 0);
        }
    }

    if(dock) lv_obj_add_event_cb(dock, dock_deleted_cb, LV_EVENT_DELETE, NULL);
}

bool desk_chrome_dock_slot(desk_app_t app, int32_t * x, int32_t * y)
{
    if((int32_t)app < 1 || (int32_t)app > DESK_APP_MAX) return false;
    lv_obj_t * icon = dock_slots[app];
    if(icon == NULL) return false;

    lv_area_t a;
    lv_obj_get_coords(icon, &a);
    if(x) *x = (a.x1 + a.x2) / 2;
    if(y) *y = (a.y1 + a.y2) / 2;
    return true;
}

void desk_chrome_launch(desk_app_t app)
{
    int32_t id = desk_wm_top_of_app(app);
    if(id >= 0) desk_wm_focus(id);      /* 已经开着：调到前台（最小化的会被还原） */
    else desk_wm_spawn(app);            /* 没开：开一个新的 */
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static void compute_focus_title(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud)
{
    LV_UNUSED(ud);
    if(cnt < 1) return;

    int32_t id = lv_subject_get_int(src[0]);
    const desk_win_t * w = desk_wm_get(id);
    lv_subject_copy_string(out, w ? desk_app_name(w->app) : "Finder");
}

static void on_dock_clicked(lv_event_t * e)
{
    desk_chrome_launch((desk_app_t)(uintptr_t)lv_event_get_user_data(e));
}

/** 一个动画同时驱动 x/y 两个缩放，省得两条动画各跑各的、中途不同步 */
static void dock_scale_exec(void * var, int32_t v)
{
    lv_obj_set_style_transform_scale_x((lv_obj_t *)var, v, 0);
    lv_obj_set_style_transform_scale_y((lv_obj_t *)var, v, 0);
}

static void dock_hover_cb(lv_event_t * e)
{
    lv_obj_t * icon = lv_event_get_target_obj(e);
    if(icon == NULL) return;

    bool on = lv_event_get_code(e) == LV_EVENT_HOVER_OVER;

    lv_anim_delete(icon, dock_scale_exec);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, icon);
    lv_anim_set_exec_cb(&a, dock_scale_exec);
    lv_anim_set_values(&a, lv_obj_get_style_transform_scale_x(icon, 0),
                       on ? DESK_ZOOM_DOCK : LV_SCALE_NONE);
    lv_anim_set_duration(&a, DESK_MOTION_FAST);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

static void dock_deleted_cb(lv_event_t * e)
{
    LV_UNUSED(e);
    lv_memzero(dock_slots, sizeof(dock_slots));
}

static void menubar_deleted_cb(lv_event_t * e)
{
    LV_UNUSED(e);
    if(focus_title_ready) ui_computed_deinit(&focus_title_cmp);
}
