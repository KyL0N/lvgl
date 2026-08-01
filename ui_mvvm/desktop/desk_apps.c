/**
 * @file desk_apps.c
 *
 * 注意：LVGL 内置字体不含中文字形，界面文案用 ASCII，中文只在注释里。
 */

/*********************
 *      INCLUDES
 *********************/

#include "desk_apps.h"
#include "desk_wm.h"
#include "desk_theme.h"

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void on_refresh_clicked(lv_event_t * e);
static void on_close_all_clicked(lv_event_t * e);
static void on_layout_clicked(lv_event_t * e);
static void on_accent_clicked(lv_event_t * e);

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

/*--------------------------------
 * 天气（Open-Meteo）
 *--------------------------------*/

static UI_FRAGMENT(weather_idle)
{
    UI_LABEL(.text = "Press refresh to load", .style = desk_style(DESK_STYLE_LABEL_SECONDARY));
}

static UI_FRAGMENT(weather_loading)
{
    UI_HBOX(.gap = UI_SP(DESK_SPACE_SM), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_SPINNER(.w = UI_SP(20), .h = UI_SP(20));
        UI_LABEL(.text = "Fetching...", .style = desk_style(DESK_STYLE_LABEL_SECONDARY));
    }
}

static UI_FRAGMENT(weather_ready)
{
    UI_VBOX(.gap = UI_SP(DESK_SPACE_XS)) {
        UI_LABEL(.bind = &desk_weather_city, .style = desk_style(DESK_STYLE_LABEL_SECONDARY), .font = desk_font(DESK_FONT_CALLOUT));
        UI_LABEL(.bind = &desk_weather_temp_str, .fmt = "%s C", .font = desk_font(DESK_FONT_LARGE_TITLE),
                 .style = desk_style(DESK_STYLE_LABEL));
        UI_LABEL(.bind = &desk_weather_desc, .style = desk_style(DESK_STYLE_LABEL));
        UI_ROW(.label = "Wind", .bind = &desk_weather_wind, .fmt = "%d",
               .value_style = desk_style(DESK_STYLE_LABEL_SECONDARY));
    }
}

static UI_FRAGMENT(weather_error)
{
    UI_VBOX(.gap = UI_SP(DESK_SPACE_XS + 2)) {
        UI_LABEL(.text = LV_SYMBOL_WARNING "  Request failed", .style = desk_style(DESK_STYLE_LABEL));
        UI_LABEL(.text = "Check network or API host", .style = desk_style(DESK_STYLE_LABEL_SECONDARY),
                 .font = desk_font(DESK_FONT_CALLOUT));
    }
}

UI_FRAGMENT(desk_app_weather)
{
    UI_HBOX(.gap = UI_SP(DESK_SPACE_SM), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_LABEL(.text = "Open-Meteo", .grow = 1, .style = desk_style(DESK_STYLE_LABEL_SECONDARY), .font = desk_font(DESK_FONT_CALLOUT));
        UI_BUTTON(.text = LV_SYMBOL_REFRESH, .w = UI_SP(36), .h = UI_SP(DESK_H_CONTROL),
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

/*--------------------------------
 * 行情（Stooq CSV）
 *--------------------------------*/

static UI_ITEM(ticker_row)
{
    int32_t change = desktop_vm_ticker_change(index);
    /* 涨跌色是数据的函数，行情一变这一行就重建，所以直接取当前值即可 */
    ui_color_t color = desk_color(change >= 0 ? DESK_COLOR_POSITIVE : DESK_COLOR_NEGATIVE);

    UI_HBOX(.gap = UI_SP(DESK_SPACE_SM), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_LABEL(.text = desktop_vm_ticker_name(index), .w = UI_SP(64), .style = desk_style(DESK_STYLE_LABEL));
        UI_LABEL(.text = desktop_vm_ticker_price(index), .grow = 1, .style = desk_style(DESK_STYLE_LABEL));
        UI_LABEL(.text = desk_fmt_pct(change), .color = color, .font = desk_font(DESK_FONT_CALLOUT));
    }
}

UI_FRAGMENT(desk_app_markets)
{
    UI_HBOX(.gap = UI_SP(DESK_SPACE_SM), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_LABEL(.text = "Stooq", .grow = 1, .style = desk_style(DESK_STYLE_LABEL_SECONDARY), .font = desk_font(DESK_FONT_CALLOUT));
        UI_BUTTON(.text = LV_SYMBOL_REFRESH, .w = UI_SP(36), .h = UI_SP(DESK_H_CONTROL),
                  .on_click = on_refresh_clicked, .user_data = (void *)(uintptr_t)DESK_APP_MARKETS);
    }

    UI_FOR(.count = &desk_market_count, .item_render = ticker_row, .gap = UI_SP(DESK_SPACE_XS + 2));

    UI_LABEL(.bind = &desk_market_updated, .fmt = "updated %s", .style = desk_style(DESK_STYLE_LABEL_SECONDARY),
             .font = desk_font(DESK_FONT_CALLOUT));
}

/*--------------------------------
 * 系统
 *--------------------------------*/

UI_FRAGMENT(desk_app_system)
{
    UI_LABEL(.bind = &desk_clock, .font = desk_font(DESK_FONT_LARGE_TITLE), .style = desk_style(DESK_STYLE_LABEL));
    UI_ROW(.label = "CPU", .bind = &desk_cpu_load, .fmt = "%d%%",
           .value_style = desk_style(DESK_STYLE_LABEL_SECONDARY));
    UI_BAR(.bind = &desk_cpu_load, .max = 100, .w = UI_FILL, .h = UI_SP(DESK_SPACE_XS + 2),
           .indicator = desk_color(DESK_COLOR_ACCENT), .bg = desk_color(DESK_COLOR_SEPARATOR));
    UI_ROW(.label = "Windows", .bind = &desk_wm_count, .fmt = "%d open",
           .value_style = desk_style(DESK_STYLE_LABEL_SECONDARY));
    UI_ROW(.label = "Focused", .bind = &desk_wm_focused, .fmt = "id %d",
           .value_style = desk_style(DESK_STYLE_LABEL_SECONDARY));
    UI_BUTTON(.text = "About", .click_set = &desk_dialog, .click_value = DESK_DLG_ABOUT);
}

/*--------------------------------
 * 设置
 *--------------------------------*/

UI_FRAGMENT(desk_app_settings)
{
    /* 外观开关直接绑主题的状态。DESK_APPEARANCE_DARK == 1，所以开关不用任何转换。
     * 打开它，整套界面当场换色而不重建 —— 窗口位置、滚动位置、正在跑的请求全都还在 */
    UI_HBOX(.gap = UI_SP(DESK_SPACE_SM), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_LABEL(.text = "Dark appearance", .grow = 1, .style = desk_style(DESK_STYLE_LABEL));
        UI_SWITCH(.bind = &desk_appearance);
    }
    UI_HBOX(.gap = UI_SP(DESK_SPACE_SM), .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_LABEL(.text = "Auto refresh", .grow = 1, .style = desk_style(DESK_STYLE_LABEL));
        UI_SWITCH(.bind = &desk_autorefresh);
    }

    /* 布局模式：三个按钮各自把全局状态设成一个值。当前生效的那个按 `.disable_if`
     * 自己灰掉 —— "选中态"不需要额外的状态，它本来就是 layout 的一个函数 */
    UI_LABEL(.text = "Window layout", .style = desk_style(DESK_STYLE_LABEL_SECONDARY), .font = desk_font(DESK_FONT_CALLOUT));
    UI_HBOX(.gap = UI_SP(DESK_SPACE_XS + 2)) {
        UI_BUTTON(.text = "Float", .grow = 1, .h = UI_SP(DESK_H_CONTROL), .font = desk_font(DESK_FONT_CALLOUT),
                  .on_click = on_layout_clicked,
                  .user_data = (void *)(uintptr_t)DESK_LAYOUT_FLOATING,
                  .disable_if = &desk_wm_layout, .disable_if_eq = DESK_LAYOUT_FLOATING);
        UI_BUTTON(.text = "Split", .grow = 1, .h = UI_SP(DESK_H_CONTROL), .font = desk_font(DESK_FONT_CALLOUT),
                  .on_click = on_layout_clicked,
                  .user_data = (void *)(uintptr_t)DESK_LAYOUT_SPLIT,
                  .disable_if = &desk_wm_layout, .disable_if_eq = DESK_LAYOUT_SPLIT);
        UI_BUTTON(.text = "Grid", .grow = 1, .h = UI_SP(DESK_H_CONTROL), .font = desk_font(DESK_FONT_CALLOUT),
                  .on_click = on_layout_clicked,
                  .user_data = (void *)(uintptr_t)DESK_LAYOUT_GRID,
                  .disable_if = &desk_wm_layout, .disable_if_eq = DESK_LAYOUT_GRID);
    }

    /* 强调色色板。选中的那一格自己会套上环：状态位绑在 desk_accent 上，
     * "谁被选中"是 desk_accent 的函数，不需要额外状态，也不需要一行同步代码 */
    UI_LABEL(.text = "Accent colour", .style = desk_style(DESK_STYLE_LABEL_SECONDARY),
             .font = desk_font(DESK_FONT_CALLOUT));
    UI_HBOX(.gap = UI_SP(DESK_SPACE_SM), .cross_align = LV_FLEX_ALIGN_CENTER) {
        for(int32_t i = 0; i < DESK_ACCENT_COUNT; i++) {
            lv_obj_t * swatch = NULL;
            UI_BUTTON(.ref = &swatch, .w = UI_SP(DESK_H_CONTROL_SM),
                      .h = UI_SP(DESK_H_CONTROL_SM), .pad = UI_ZERO,
                      .style = desk_style((desk_style_role_t)(DESK_STYLE_SWATCH + i)),
                      .on_click = on_accent_clicked, .user_data = (void *)(uintptr_t)i);
            if(swatch) {
                lv_obj_bind_state_if_eq(swatch, &desk_accent, LV_STATE_USER_1, i);
                desk_style_add(swatch, DESK_STYLE_SWATCH_SELECTED, LV_STATE_USER_1);
            }
        }
    }

    UI_ROW(.label = "Screen", .bind = &ui_screen_w, .fmt = "%d px wide",
           .value_style = desk_style(DESK_STYLE_LABEL_SECONDARY));
    UI_BUTTON(.text = "Close all windows", .on_click = on_close_all_clicked,
              .style = desk_style(DESK_STYLE_CONTROL_ACCENT), .disable_if = &desk_wm_count, .disable_if_eq = 0);
}

/*--------------------------------
 * 名字与图标
 *--------------------------------*/

const char * desk_app_name(desk_app_t app)
{
    return desktop_vm_app_name(app);
}

const char * desk_app_icon(desk_app_t app)
{
    return desktop_vm_app_icon(app);
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static void on_refresh_clicked(lv_event_t * e)
{
    desk_app_t app = (desk_app_t)(uintptr_t)lv_event_get_user_data(e);
    if(app == DESK_APP_WEATHER) desktop_vm_refresh_weather();
    else desktop_vm_refresh_markets();
}

static void on_close_all_clicked(lv_event_t * e)
{
    LV_UNUSED(e);
    lv_subject_set_int(&desk_dialog, DESK_DLG_QUIT);
}

static void on_layout_clicked(lv_event_t * e)
{
    desk_wm_set_layout((desk_layout_t)(uintptr_t)lv_event_get_user_data(e));
}

static void on_accent_clicked(lv_event_t * e)
{
    lv_subject_set_int(&desk_accent, (int32_t)(uintptr_t)lv_event_get_user_data(e));
}
