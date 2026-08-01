/**
 * @file desktop_theme.c
 */

#include "desktop_theme.h"

#include <stdio.h>

/**
 * 字体按屏幕档位选。这是 `UI_SP()` 覆盖不到的地方 ——
 * LVGL 的字体是预编译位图，没法按比例生成，只能准备几套然后挑一套。
 * 用 `ui_screen_get_class()` 而不是订阅状态，是因为字体在建树时定下即可：
 * 屏幕档位变了整棵视图本来就会被 `UI_MATCH(&ui_screen_class)` 重建。
 */
const lv_font_t * desk_font_sm(void)
{
    switch(ui_screen_get_class()) {
        case UI_SCREEN_LG:
            return &lv_font_montserrat_14;
        case UI_SCREEN_MD:
            return &lv_font_montserrat_12;
        default:
            return &lv_font_montserrat_12;
    }
}

const lv_font_t * desk_font_md(void)
{
    switch(ui_screen_get_class()) {
        case UI_SCREEN_LG:
            return &lv_font_montserrat_16;
        default:
            return &lv_font_montserrat_14;
    }
}

const lv_font_t * desk_font_xl(void)
{
    switch(ui_screen_get_class()) {
        case UI_SCREEN_LG:
            return &lv_font_montserrat_28;
        case UI_SCREEN_MD:
            return &lv_font_montserrat_22;
        default:
            return &lv_font_montserrat_20;
    }
}

const char * desk_fmt_pct(int32_t pct_x100)
{
    static char buf[16];
    int32_t abs_v = pct_x100 < 0 ? -pct_x100 : pct_x100;
    lv_snprintf(buf, sizeof(buf), "%s%d.%02d%%",
                pct_x100 < 0 ? "-" : "+", abs_v / 100, abs_v % 100);
    return buf;
}
