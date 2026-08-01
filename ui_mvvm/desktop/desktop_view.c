/**
 * @file desktop_view.c
 * @brief 桌面外壳 —— 一份 ViewModel，三种壳。
 *
 * 屏幕档位决定用哪一套外壳，`UI_MATCH(&ui_screen_class)` 负责切换：
 *
 *   LG (>=1024)  macOS 风格：顶部菜单栏 + 底部 Dock + 自由浮动窗口
 *   MD (768..)   Windows 风格：底部任务栏（带文字）+ 平铺窗口
 *   XS/SM (<768) 手机风格：全屏单应用 + 底部标签栏，没有窗口概念
 *
 * 三套壳共用同一批应用内容片段（weather_app / markets_app / ...），
 * 也共用同一批状态。切换分辨率时整棵视图重建，而 ViewModel 一个字节都不动 ——
 * 窗口开着的还开着，天气数据还在，正在跑的 HTTP 请求也不受影响。
 *
 * 注意：LVGL 内置字体不含中文字形，界面文案用 ASCII，中文只在注释里。
 */

/*********************
 *      INCLUDES
 *********************/

#include "desktop.h"
#include "desktop_vm.h"
#include "desktop_theme.h"

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void on_app_clicked(lv_event_t * e);
static void on_close_clicked(lv_event_t * e);
static void on_refresh_clicked(lv_event_t * e);
static void app_content(lv_obj_t * ui_parent, desk_app_t app);

/*--------------------------------------------------------------------------
 * 窗口：自定义容器控件
 *
 * `.app` 决定标题、关闭按钮点谁；`.floating` 决定是自由定位还是参与布局。
 * 显示与否交给 `.show_when`（在调用点传），所以关掉窗口不销毁节点，
 * 再打开时位置和滚动位置都还在。
 *--------------------------------------------------------------------------*/

UI_WIDGET_PROPS(Window,
                desk_app_t app;
                uint8_t    floating;    /**< 1 = 自由定位（macOS 壳） */
                int32_t    win_x, win_y;
               );

static UI_WIDGET_CREATE(Window)
{
    lv_obj_t * root    = NULL;
    lv_obj_t * content = NULL;

    UI_VBOX(.ref = &root, .bg = DESK_C_WINDOW, .radius = UI_SP(10), .border_w = 1,
            .border = DESK_C_BORDER, .pad = UI_ZERO,
            .show_when = desktop_vm_open_subject(props->app)) {

        /* 标题栏 */
        UI_HBOX(.h = UI_SP(30), .pad = UI_SP(8), .gap = UI_SP(8), .bg = DESK_C_TITLEBAR,
                .cross_align = LV_FLEX_ALIGN_CENTER) {
            UI_LABEL(.text = desktop_vm_app_icon(props->app), .color = DESK_C_MUTED);
            UI_LABEL(.text = desktop_vm_app_name(props->app), .grow = 1,
                     .color = DESK_C_TEXT, .font = desk_font_sm());
            UI_BUTTON(.text = LV_SYMBOL_CLOSE, .w = UI_SP(24), .h = UI_SP(20),
                      .bg = DESK_C_CLOSE, .on_click = on_close_clicked,
                      .user_data = (void *)(uintptr_t)props->app);
        }

        UI_VBOX(.ref = &content, .grow = 1, .h = UI_FILL, .pad = UI_SP(12),
                .gap = UI_SP(8), .scrollable = 1, .text_color = DESK_C_TEXT) {
        }
    }

    if(root && props->floating) {
        /* 自由定位：不参与父容器的 flex 布局 */
        lv_obj_add_flag(root, LV_OBJ_FLAG_FLOATING);
        lv_obj_set_pos(root, props->win_x, props->win_y);
    }

    UI_WIDGET_RETURN_AS(root, content);
}

#define UI_WINDOW(...) UI_WIDGET_BLOCK(Window, __VA_ARGS__)

/*--------------------------------------------------------------------------
 * 应用内容：三套外壳共用
 *--------------------------------------------------------------------------*/

/* ---- 天气 ---- */

static UI_FRAGMENT(weather_idle)
{
    UI_LABEL(.text = "Press refresh to load", .color = DESK_C_MUTED);
}

static UI_FRAGMENT(weather_loading)
{
    UI_HBOX(.gap = UI_SP(8), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_SPINNER(.w = UI_SP(20), .h = UI_SP(20));
        UI_LABEL(.text = "Fetching...", .color = DESK_C_MUTED);
    }
}

static UI_FRAGMENT(weather_ready)
{
    UI_VBOX(.gap = UI_SP(4)) {
        UI_LABEL(.bind = &desk_weather_city, .color = DESK_C_MUTED, .font = desk_font_sm());
        UI_LABEL(.bind = &desk_weather_temp_str, .fmt = "%s C", .font = desk_font_xl(),
                 .color = DESK_C_TEXT);
        UI_LABEL(.bind = &desk_weather_desc, .color = DESK_C_ACCENT);
        UI_ROW(.label = "Wind", .bind = &desk_weather_wind, .fmt = "%d",
               .value_color = DESK_C_MUTED, .text_color = DESK_C_TEXT);
    }
}

static UI_FRAGMENT(weather_error)
{
    UI_VBOX(.gap = UI_SP(6)) {
        UI_LABEL(.text = LV_SYMBOL_WARNING "  Request failed", .color = DESK_C_WARN);
        UI_LABEL(.text = "Check network or API host", .color = DESK_C_MUTED,
                 .font = desk_font_sm());
    }
}

static UI_FRAGMENT(weather_app)
{
    UI_HBOX(.gap = UI_SP(8), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_LABEL(.text = "Open-Meteo", .grow = 1, .color = DESK_C_MUTED, .font = desk_font_sm());
        UI_BUTTON(.text = LV_SYMBOL_REFRESH, .w = UI_SP(36), .h = UI_SP(28),
                  .on_click = on_refresh_clicked, .user_data = (void *)(uintptr_t)DESK_APP_WEATHER,
                  .disable_if = &desk_weather_state, .disable_if_eq = UI_ASYNC_LOADING);
    }

    UI_MATCH(&desk_weather_state) {
        UI_CASE(UI_ASYNC_IDLE,    weather_idle)
        UI_CASE(UI_ASYNC_LOADING, weather_loading)
        UI_CASE(UI_ASYNC_OK,      weather_ready)
        UI_DEFAULT(weather_error)
    }
}

/* ---- 行情 ---- */

static UI_ITEM(ticker_row)
{
    int32_t change = desktop_vm_ticker_change(index);
    ui_color_t color = change >= 0 ? DESK_C_UP : DESK_C_DOWN;

    UI_HBOX(.gap = UI_SP(8), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_LABEL(.text = desktop_vm_ticker_name(index), .w = UI_SP(64), .color = DESK_C_TEXT);
        UI_LABEL(.text = desktop_vm_ticker_price(index), .grow = 1, .color = DESK_C_TEXT);
        UI_LABEL(.text = desk_fmt_pct(change), .color = color, .font = desk_font_sm());
    }
}

static UI_FRAGMENT(markets_app)
{
    UI_HBOX(.gap = UI_SP(8), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_LABEL(.text = "Stooq", .grow = 1, .color = DESK_C_MUTED, .font = desk_font_sm());
        UI_BUTTON(.text = LV_SYMBOL_REFRESH, .w = UI_SP(36), .h = UI_SP(28),
                  .on_click = on_refresh_clicked, .user_data = (void *)(uintptr_t)DESK_APP_MARKETS);
    }

    UI_FOR(.count = &desk_market_count, .item_render = ticker_row, .gap = UI_SP(6));

    UI_LABEL(.bind = &desk_market_updated, .fmt = "updated %s", .color = DESK_C_MUTED,
             .font = desk_font_sm());
}

/* ---- 系统 ---- */

static UI_FRAGMENT(system_app)
{
    UI_LABEL(.bind = &desk_clock, .font = desk_font_xl(), .color = DESK_C_TEXT);
    UI_ROW(.label = "CPU", .bind = &desk_cpu_load, .fmt = "%d%%", .value_color = DESK_C_MUTED,
           .text_color = DESK_C_TEXT);
    UI_BAR(.bind = &desk_cpu_load, .max = 100, .w = UI_FILL, .h = UI_SP(6),
           .indicator = DESK_C_ACCENT, .bg = DESK_C_BORDER);
    UI_ROW(.label = "Windows open", .bind = &desk_open_count, .fmt = "%d",
           .value_color = DESK_C_MUTED, .text_color = DESK_C_TEXT);
    UI_BUTTON(.text = "About", .click_set = &desk_dialog, .click_value = DESK_DLG_ABOUT);
}

/* ---- 设置 ---- */

static UI_FRAGMENT(settings_app)
{
    UI_HBOX(.gap = UI_SP(8), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_LABEL(.text = "Dark mode", .grow = 1, .color = DESK_C_TEXT);
        UI_SWITCH(.bind = &desk_dark_mode);
    }
    UI_HBOX(.gap = UI_SP(8), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_LABEL(.text = "Auto refresh", .grow = 1, .color = DESK_C_TEXT);
        UI_SWITCH(.bind = &desk_autorefresh);
    }
    UI_ROW(.label = "Screen", .bind = &ui_screen_w, .fmt = "%d px wide",
           .value_color = DESK_C_MUTED, .text_color = DESK_C_TEXT);
    UI_ROW(.label = "Shell", .bind = &ui_screen_class, .fmt = "class %d",
           .value_color = DESK_C_MUTED, .text_color = DESK_C_TEXT);
    UI_BUTTON(.text = "Close all windows", .click_set = &desk_dialog,
              .click_value = DESK_DLG_QUIT, .disable_if = &desk_open_count, .disable_if_eq = 0);
}

/** 按应用分发到对应的内容片段 */
static void app_content(lv_obj_t * ui_parent, desk_app_t app)
{
    switch(app) {
        case DESK_APP_WEATHER:
            weather_app(ui_parent, NULL);
            break;
        case DESK_APP_MARKETS:
            markets_app(ui_parent, NULL);
            break;
        case DESK_APP_SYSTEM:
            system_app(ui_parent, NULL);
            break;
        case DESK_APP_SETTINGS:
            settings_app(ui_parent, NULL);
            break;
        default:
            break;
    }
}

/*--------------------------------------------------------------------------
 * 外壳 A：macOS 风格（大屏）
 *--------------------------------------------------------------------------*/

/** Dock 上的一个图标。运行中的应用下方有个小圆点 */
UI_PROPS(DockIcon) {
    desk_app_t app;
};

static UI_COMPONENT(DockIcon)
{
    UI_VBOX(.w = UI_SP(52), .gap = UI_SP(2), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_BUTTON(.text = desktop_vm_app_icon(props.app), .w = UI_SP(44), .h = UI_SP(44),
                  .radius = UI_SP(12), .bg = DESK_C_DOCK_ICON,
                  .on_click = on_app_clicked, .user_data = (void *)(uintptr_t)props.app);
        /* 运行指示点：只在应用打开时显示 */
        UI_BOX(.w = UI_SP(4), .h = UI_SP(4), .radius = UI_SP(2), .bg = DESK_C_TEXT,
               .show_when = desktop_vm_open_subject(props.app));
    }
}

static UI_FRAGMENT(macos_shell)
{
    /* 每档用各自的设计基准，而不是拿一个 1280 去线性缩到 360。
     * 跨档位的尺寸差异交给断点（这里的 UI_MATCH），档位内部才用 UI_SP 微调。 */
    ui_responsive_set_design_width(1280);

    UI_VBOX(.w = UI_FILL, .h = UI_FILL, .pad = UI_ZERO, .gap = UI_ZERO, .bg = DESK_C_WALLPAPER) {

        /* 顶部菜单栏 */
        UI_HBOX(.h = UI_SP(28), .pad = UI_SP(10), .gap = UI_SP(14), .bg = DESK_C_MENUBAR,
                .cross_align = LV_FLEX_ALIGN_CENTER) {
            UI_LABEL(.text = LV_SYMBOL_HOME, .color = DESK_C_TEXT);
            UI_LABEL(.text = "Desktop", .color = DESK_C_TEXT, .font = desk_font_sm());
            UI_LABEL(.text = "View", .color = DESK_C_MUTED, .font = desk_font_sm());
            UI_SPACER();
            UI_LABEL(.bind = &desk_weather_summary, .color = DESK_C_MUTED, .font = desk_font_sm());
            UI_LABEL(.bind = &desk_clock, .color = DESK_C_TEXT, .font = desk_font_sm());
        }

        /* 桌面区：窗口自由浮动、可重叠 */
        UI_BOX(.grow = 1, .h = UI_FILL, .pad = UI_ZERO) {
            UI_WINDOW(.app = DESK_APP_WEATHER, .floating = 1, .win_x = UI_SP(48),
                      .win_y = UI_SP(40), .w = UI_SP(250), .h = UI_SP(300)) {
                app_content(ui_parent, DESK_APP_WEATHER);
            }
            UI_WINDOW(.app = DESK_APP_MARKETS, .floating = 1, .win_x = UI_SP(330),
                      .win_y = UI_SP(96), .w = UI_SP(300), .h = UI_SP(260)) {
                app_content(ui_parent, DESK_APP_MARKETS);
            }
            UI_WINDOW(.app = DESK_APP_SYSTEM, .floating = 1, .win_x = UI_SP(700),
                      .win_y = UI_SP(60), .w = UI_SP(260), .h = UI_SP(250)) {
                app_content(ui_parent, DESK_APP_SYSTEM);
            }
            UI_WINDOW(.app = DESK_APP_SETTINGS, .floating = 1, .win_x = UI_SP(430),
                      .win_y = UI_SP(400), .w = UI_SP(320), .h = UI_SP(230)) {
                app_content(ui_parent, DESK_APP_SETTINGS);
            }
        }

        /* 底部 Dock */
        UI_HBOX(.h = UI_SP(66), .pad = UI_SP(6), .gap = UI_SP(6), .bg = DESK_C_DOCK,
                .main_align = LV_FLEX_ALIGN_CENTER, .cross_align = LV_FLEX_ALIGN_CENTER) {
            UI_USE(DockIcon, .app = DESK_APP_WEATHER);
            UI_USE(DockIcon, .app = DESK_APP_MARKETS);
            UI_USE(DockIcon, .app = DESK_APP_SYSTEM);
            UI_USE(DockIcon, .app = DESK_APP_SETTINGS);
        }
    }
}

/*--------------------------------------------------------------------------
 * 外壳 B：Windows 风格（中屏）
 *--------------------------------------------------------------------------*/

/** 任务栏按钮：有文字，聚焦时高亮 */
UI_PROPS(TaskButton) {
    desk_app_t app;
};

static UI_COMPONENT(TaskButton)
{
    UI_BUTTON(.text = desktop_vm_app_name(props.app), .h = UI_SP(30), .w = UI_SP(96),
              .radius = UI_SP(4), .bg = DESK_C_TASKBTN, .font = desk_font_sm(),
              .on_click = on_app_clicked, .user_data = (void *)(uintptr_t)props.app,
              .checked = desktop_vm_focus_subject(props.app));
}

static UI_FRAGMENT(windows_shell)
{
    /* 每档用各自的设计基准，而不是拿一个 1280 去线性缩到 360。
     * 跨档位的尺寸差异交给断点（这里的 UI_MATCH），档位内部才用 UI_SP 微调。 */
    ui_responsive_set_design_width(900);

    UI_VBOX(.w = UI_FILL, .h = UI_FILL, .pad = UI_ZERO, .gap = UI_ZERO, .bg = DESK_C_WALLPAPER) {

        /* 桌面区：窗口平铺（参与 flex 布局，不重叠） */
        UI_HBOX(.grow = 1, .h = UI_FILL, .pad = UI_SP(10), .gap = UI_SP(10), .wrap = 1) {
            UI_WINDOW(.app = DESK_APP_WEATHER, .w = UI_SP(220), .h = UI_FILL) {
                app_content(ui_parent, DESK_APP_WEATHER);
            }
            UI_WINDOW(.app = DESK_APP_MARKETS, .grow = 1, .h = UI_FILL) {
                app_content(ui_parent, DESK_APP_MARKETS);
            }
            UI_WINDOW(.app = DESK_APP_SYSTEM, .w = UI_SP(220), .h = UI_FILL) {
                app_content(ui_parent, DESK_APP_SYSTEM);
            }
            UI_WINDOW(.app = DESK_APP_SETTINGS, .grow = 1, .h = UI_FILL) {
                app_content(ui_parent, DESK_APP_SETTINGS);
            }
        }

        /* 底部任务栏 */
        UI_HBOX(.h = UI_SP(40), .pad = UI_SP(5), .gap = UI_SP(6), .bg = DESK_C_TASKBAR,
                .cross_align = LV_FLEX_ALIGN_CENTER) {
            UI_BUTTON(.text = LV_SYMBOL_HOME, .w = UI_SP(44), .h = UI_SP(30),
                      .radius = UI_SP(4), .bg = DESK_C_ACCENT,
                      .click_set = &desk_dialog, .click_value = DESK_DLG_LAUNCHER);
            UI_USE(TaskButton, .app = DESK_APP_WEATHER);
            UI_USE(TaskButton, .app = DESK_APP_MARKETS);
            UI_USE(TaskButton, .app = DESK_APP_SYSTEM);
            UI_USE(TaskButton, .app = DESK_APP_SETTINGS);
            UI_SPACER();
            UI_LABEL(.bind = &desk_weather_summary, .color = DESK_C_MUTED, .font = desk_font_sm());
            UI_LABEL(.bind = &desk_clock, .color = DESK_C_TEXT, .font = desk_font_sm());
        }
    }
}

/*--------------------------------------------------------------------------
 * 外壳 C：手机风格（小屏）—— 没有窗口，只有当前应用
 *--------------------------------------------------------------------------*/

UI_PROPS(TabButton) {
    desk_app_t app;
};

static UI_COMPONENT(TabButton)
{
    UI_VBOX(.grow = 1, .gap = UI_SP(2), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_BUTTON(.text = desktop_vm_app_icon(props.app), .w = UI_FILL, .h = UI_SP(30),
                  .bg = DESK_C_TASKBTN, .radius = UI_SP(6),
                  .on_click = on_app_clicked, .user_data = (void *)(uintptr_t)props.app,
                  .checked = desktop_vm_focus_subject(props.app));
    }
}

static UI_FRAGMENT(phone_weather)  { app_content(ui_parent, DESK_APP_WEATHER); }
static UI_FRAGMENT(phone_markets)  { app_content(ui_parent, DESK_APP_MARKETS); }
static UI_FRAGMENT(phone_system)   { app_content(ui_parent, DESK_APP_SYSTEM); }
static UI_FRAGMENT(phone_settings) { app_content(ui_parent, DESK_APP_SETTINGS); }

static UI_FRAGMENT(phone_home)
{
    UI_VBOX(.gap = UI_SP(10), .pad = UI_SP(4)) {
        UI_LABEL(.text = "Tap an app below", .color = DESK_C_MUTED);
        UI_LABEL(.bind = &desk_weather_summary, .color = DESK_C_TEXT);
    }
}

static UI_FRAGMENT(phone_shell)
{
    /* 每档用各自的设计基准，而不是拿一个 1280 去线性缩到 360。
     * 跨档位的尺寸差异交给断点（这里的 UI_MATCH），档位内部才用 UI_SP 微调。 */
    ui_responsive_set_design_width(390);

    UI_VBOX(.w = UI_FILL, .h = UI_FILL, .pad = UI_ZERO, .gap = UI_ZERO, .bg = DESK_C_WINDOW) {

        /* 状态栏 */
        UI_HBOX(.h = UI_SP(24), .pad = UI_SP(8), .bg = DESK_C_MENUBAR,
                .cross_align = LV_FLEX_ALIGN_CENTER) {
            UI_LABEL(.bind = &desk_clock, .color = DESK_C_TEXT, .font = desk_font_sm());
            UI_SPACER();
            UI_LABEL(.text = LV_SYMBOL_WIFI " " LV_SYMBOL_BATTERY_2, .color = DESK_C_MUTED);
        }

        /* 内容区：整屏只放当前聚焦的那个应用 */
        UI_VBOX(.grow = 1, .h = UI_FILL, .pad = UI_SP(10), .gap = UI_SP(8),
                .scrollable = 1, .text_color = DESK_C_TEXT) {
            UI_MATCH(&desk_focused_app, .grow = 1, .h = UI_FILL) {
                UI_CASE(DESK_APP_WEATHER,  phone_weather)
                UI_CASE(DESK_APP_MARKETS,  phone_markets)
                UI_CASE(DESK_APP_SYSTEM,   phone_system)
                UI_CASE(DESK_APP_SETTINGS, phone_settings)
                UI_DEFAULT(phone_home)
            }
        }

        /* 底部标签栏：只有图标，没有文字 */
        UI_HBOX(.h = UI_SP(46), .pad = UI_SP(6), .gap = UI_SP(6), .bg = DESK_C_TASKBAR,
                .cross_align = LV_FLEX_ALIGN_CENTER) {
            UI_USE(TabButton, .app = DESK_APP_WEATHER);
            UI_USE(TabButton, .app = DESK_APP_MARKETS);
            UI_USE(TabButton, .app = DESK_APP_SYSTEM);
            UI_USE(TabButton, .app = DESK_APP_SETTINGS);
        }
    }
}

/*--------------------------------------------------------------------------
 * 弹窗
 *--------------------------------------------------------------------------*/

UI_PROPS(LauncherTile) {
    desk_app_t app;
};

static UI_COMPONENT(LauncherTile)
{
    UI_VBOX(.w = UI_SP(88), .gap = UI_SP(4), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_BUTTON(.text = desktop_vm_app_icon(props.app), .w = UI_SP(56), .h = UI_SP(56),
                  .radius = UI_SP(14), .bg = DESK_C_DOCK_ICON,
                  .on_click = on_app_clicked, .user_data = (void *)(uintptr_t)props.app);
        UI_LABEL(.text = desktop_vm_app_name(props.app), .color = DESK_C_TEXT,
                 .font = desk_font_sm());
    }
}

static UI_FRAGMENT(launcher_dialog)
{
    UI_DIALOG(.title = "All apps", .max_w = UI_SP(420), .bg = DESK_C_WINDOW,
              .title_color = DESK_C_TEXT) {
        UI_HBOX(.gap = UI_SP(8), .wrap = 1, .main_align = LV_FLEX_ALIGN_CENTER) {
            UI_USE(LauncherTile, .app = DESK_APP_WEATHER);
            UI_USE(LauncherTile, .app = DESK_APP_MARKETS);
            UI_USE(LauncherTile, .app = DESK_APP_SYSTEM);
            UI_USE(LauncherTile, .app = DESK_APP_SETTINGS);
        }
    }
}

static UI_FRAGMENT(about_dialog)
{
    UI_DIALOG(.title = "About", .bg = DESK_C_WINDOW, .title_color = DESK_C_TEXT,
              .text = "LVGL declarative desktop\nOne ViewModel, three shells.") {
        UI_BUTTON(.text = "OK", UI_CLOSES(&desk_dialog));
    }
}

static void on_quit_confirmed(lv_event_t * e)
{
    LV_UNUSED(e);
    desktop_vm_close_all();
}

static UI_FRAGMENT(quit_dialog)
{
    UI_DIALOG(.title = "Close all windows?", .bg = DESK_C_WINDOW, .title_color = DESK_C_TEXT,
              .text = "Open windows will be closed.") {
        UI_BUTTON(.text = "Cancel", UI_CLOSES(&desk_dialog));
        UI_BUTTON(.text = "Close all", .on_click = on_quit_confirmed, .bg = DESK_C_WARN);
    }
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void desktop_create(lv_obj_t * parent)
{
    UI_MOUNT(parent) {
        /* 整个外壳按屏幕档位切换。加一种壳只要加一行 UI_CASE */
        UI_MATCH(&ui_screen_class, .w = UI_FILL, .h = UI_FILL) {
            UI_CASE(UI_SCREEN_XS, phone_shell)
            UI_CASE(UI_SCREEN_SM, phone_shell)
            UI_CASE(UI_SCREEN_MD, windows_shell)
            UI_DEFAULT(macos_shell)
        }
    }

    /* 弹窗挂在顶层，三种壳共用 */
    UI_MODAL(&desk_dialog, .dismissible = 1) {
        UI_CASE(DESK_DLG_LAUNCHER, launcher_dialog)
        UI_CASE(DESK_DLG_ABOUT,    about_dialog)
        UI_CASE(DESK_DLG_QUIT,     quit_dialog)
    }
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static void on_app_clicked(lv_event_t * e)
{
    desk_app_t app = (desk_app_t)(uintptr_t)lv_event_get_user_data(e);
    desktop_vm_toggle(app);
}

static void on_close_clicked(lv_event_t * e)
{
    desk_app_t app = (desk_app_t)(uintptr_t)lv_event_get_user_data(e);
    desktop_vm_close(app);
}

static void on_refresh_clicked(lv_event_t * e)
{
    desk_app_t app = (desk_app_t)(uintptr_t)lv_event_get_user_data(e);
    if(app == DESK_APP_WEATHER) desktop_vm_refresh_weather();
    else desktop_vm_refresh_markets();
}
