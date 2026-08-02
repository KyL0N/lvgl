/**
 * @file desktop_view.c
 * @brief 桌面外壳的装配层。
 *
 * 这个文件只做一件事：把壁纸、窗口层、菜单栏、Dock、弹窗拼起来，
 * 再把"屏幕尺寸 -> 工作区"这根线接上。真正的内容各自在自己的文件里：
 *
 *   desk_wm.c        窗口管理逻辑（纯逻辑，可单测）
 *   desk_wm_view.c   窗口壳池与拖拽/缩放交互
 *   desk_chrome.c    菜单栏与 Dock
 *   desk_apps.c      窗口里装的应用内容
 *
 * ## 响应式在这里的落点
 *
 * 屏幕尺寸变化 -> 工作区变化 -> 所有窗口重新归位。这是"屏幕尺寸即状态"在窗口管理里
 * 最实在的一处：改分辨率之后没有窗口会跑到屏幕外，而实现它只需要下面
 * `workarea_observer_cb` 这十来行 —— 没有 resize 回调链，也没有手动遍历窗口。
 *
 * 注意：LVGL 内置字体不含中文字形，界面文案用 ASCII，中文只在注释里。
 */

/*********************
 *      INCLUDES
 *********************/

#include "desktop.h"
#include "desktop_vm.h"
#include "desk_theme.h"
#include "desk_wm.h"
#include "desk_wm_view.h"
#include "desk_chrome.h"
#include "desk_apps.h"

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void workarea_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void on_launch_clicked(lv_event_t * e);
static void on_quit_confirmed(lv_event_t * e);

/**********************
 *   STATIC FUNCTIONS
 **********************/

/**
 * 工作区 = 屏幕挖掉菜单栏和 Dock。
 * 挂在 `ui_viewport_h` 上，所以旋转、改分辨率都会自动重算，
 * 剩下的（把窗口钳回可视区、把最大化的窗口重新铺开）由 desk_wm 负责。
 */
static void workarea_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    LV_UNUSED(observer);
    LV_UNUSED(subject);

    lv_area_t layer;
    if(!desk_wm_view_get_area(&layer)) return;

    lv_area_t wa = layer;
    wa.y1 += ui_dp(DESK_H_MENUBAR);
    wa.y2 -= ui_dp(DESK_H_DOCK) + ui_dp(DESK_SPACE_LG);
    if(lv_area_get_height(&wa) < ui_dp(DESK_WIN_MIN_H)) wa.y2 = wa.y1 + ui_dp(DESK_WIN_MIN_H) - 1;

    desk_wm_set_workarea(&wa);
}

/*--------------------------------
 * 弹窗
 *--------------------------------*/

UI_PROPS(LauncherTile) {
    desk_app_t app;
};

static UI_COMPONENT(LauncherTile)
{
    UI_VBOX(.w = UI_DP(88), .gap = UI_DP(DESK_SPACE_XS), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_BUTTON(.text = desk_app_icon(props.app), .w = UI_DP(DESK_D_LAUNCH_ICON),
                  .h = UI_DP(DESK_D_LAUNCH_ICON), .radius = UI_DP(DESK_RADIUS_TILE),
                  .style = desk_style(DESK_STYLE_DOCK_ICON),
                  .on_click = on_launch_clicked, .user_data = (void *)(uintptr_t)props.app);
        UI_LABEL(.text = desk_app_name(props.app), .style = desk_style(DESK_STYLE_LABEL));
    }
}

static UI_FRAGMENT(launcher_dialog)
{
    UI_DIALOG(.title = "All apps", .max_w = UI_DP(420),
              .style = desk_style(DESK_STYLE_POPOVER)) {
        UI_HBOX(.gap = UI_DP(DESK_SPACE_SM), .wrap = 1, .main_align = LV_FLEX_ALIGN_CENTER) {
            UI_USE(LauncherTile, .app = DESK_APP_WEATHER);
            UI_USE(LauncherTile, .app = DESK_APP_MARKETS);
            UI_USE(LauncherTile, .app = DESK_APP_SYSTEM);
            UI_USE(LauncherTile, .app = DESK_APP_SETTINGS);
            UI_USE(LauncherTile, .app = DESK_APP_PICKER);
        }
    }
}

static UI_FRAGMENT(about_dialog)
{
    UI_DIALOG(.title = "About", .style = desk_style(DESK_STYLE_POPOVER),
              .text = "LVGL declarative desktop\nA real window manager on top of subjects.") {
        UI_BUTTON(.text = "OK", UI_CLOSES(&desk_dialog));
    }
}

static UI_FRAGMENT(quit_dialog)
{
    UI_DIALOG(.title = "Close all windows?", .style = desk_style(DESK_STYLE_POPOVER),
              .text = "Open windows will be closed.") {
        UI_BUTTON(.text = "Cancel", UI_CLOSES(&desk_dialog));
        UI_BUTTON(.text = "Close all", .on_click = on_quit_confirmed, .style = desk_style(DESK_STYLE_CONTROL_ACCENT));
    }
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void desktop_create(lv_obj_t * parent)
{
    /* 一套壳一个设计基准。拿 1280 的基准线性缩到 360 会让一切变成 28% 大小，
     * 那不叫响应式 —— 跨档位的差异交给断点，档位内部才用 UI_SP 微调 */
    ui_responsive_set_design_width(1280);

    UI_MOUNT(parent) {
        /* 壁纸的渐变在主题里（DESK_STYLE_DESKTOP）。软件渲染器没有模糊，
         * vibrancy 靠"半透明的窗口 + 有渐变的壁纸"近似 */
        lv_obj_t * root = NULL;
        UI_BOX(.ref = &root, .w = UI_FILL, .h = UI_FILL, .pad = UI_ZERO,
               .style = desk_style(DESK_STYLE_DESKTOP), .no_scroll = 1) {

            /* 顺序即层级：窗口层在最底下，菜单栏和 Dock 压在它上面 */
            desk_wm_view_create(ui_parent);
            desk_chrome_menubar(ui_parent);
            desk_chrome_dock(ui_parent);
        }

        if(root) {
            /* 屏幕尺寸即状态：高度一变，工作区跟着变，窗口自己归位 */
            lv_subject_add_observer_obj(&ui_viewport_h, workarea_observer_cb, root, NULL);
        }
    }

    UI_MODAL(&desk_dialog, .dismissible = 1) {
        UI_CASE(DESK_DLG_LAUNCHER, launcher_dialog)
        UI_CASE(DESK_DLG_ABOUT,    about_dialog)
        UI_CASE(DESK_DLG_QUIT,     quit_dialog)
    }
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static void on_launch_clicked(lv_event_t * e)
{
    desk_chrome_launch((desk_app_t)(uintptr_t)lv_event_get_user_data(e));
    lv_subject_set_int(&desk_dialog, DESK_DLG_NONE);   /* 开完自己关掉启动器 */
}

static void on_quit_confirmed(lv_event_t * e)
{
    LV_UNUSED(e);
    desk_wm_close_all();
}
