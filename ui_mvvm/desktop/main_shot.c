/**
 * @file main_shot.c
 * @brief 无显示器地把桌面渲染出来并导出 PNG，用于在没有窗口系统的机器上查看效果。
 *
 * 用法：
 *   ui_desktop_shot <输出目录> [fixture目录]
 *
 * 给了 fixture 目录就走离线模式（从本地文件读 API 响应），
 * 否则真的用 curl 去请求 Open-Meteo / Stooq。
 *
 * 依次摆出窗口管理器的几个场景，各导出一张图：默认桌面 / 拖拽中带贴边预览 /
 * 左右分屏 / 四宫格 / 单窗口最大化 / 启动器弹窗 / 换成 800x480。
 */

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1     /* usleep() */
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "desktop.h"
#include "desktop_vm.h"
#include "desk_wm.h"
#include "desk_wm_view.h"
#include "desk_theme.h"
#include "desk_datetime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/*********************
 *      DEFINES
 *********************/

#define SHOT_MAX_W 1280
#define SHOT_MAX_H 720

/**********************
 *  STATIC VARIABLES
 **********************/

/* LV_COLOR_DEPTH 32 -> 每像素 4 字节 */
static uint8_t canvas[SHOT_MAX_W * SHOT_MAX_H * 4];
static const char * out_dir = ".";

/**********************
 *  STATIC FUNCTIONS
 **********************/

static uint32_t tick_cb(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static void flush_cb(lv_display_t * disp, const lv_area_t * area, uint8_t * px_map)
{
    LV_UNUSED(area);
    LV_UNUSED(px_map);
    lv_display_flush_ready(disp);
}

static void pump(uint32_t ms)
{
    uint32_t end = tick_cb() + ms;
    do {
        lv_timer_handler();
        usleep(3000);
    } while(tick_cb() < end);
}

/** 把当前画布导成 24bpp BMP，交给外部脚本转 PNG */
static void save_bmp(const char * path, int32_t w, int32_t h)
{
    FILE * fp = fopen(path, "wb");
    if(fp == NULL) {
        fprintf(stderr, "cannot open %s\n", path);
        return;
    }

    uint32_t row_bytes = ((uint32_t)w * 3 + 3) & ~3u;      /* BMP 每行 4 字节对齐 */
    uint32_t data_size = row_bytes * (uint32_t)h;
    uint32_t file_size = 54 + data_size;

    uint8_t header[54];
    memset(header, 0, sizeof(header));
    header[0] = 'B';
    header[1] = 'M';
    header[2] = (uint8_t)(file_size);
    header[3] = (uint8_t)(file_size >> 8);
    header[4] = (uint8_t)(file_size >> 16);
    header[5] = (uint8_t)(file_size >> 24);
    header[10] = 54;
    header[14] = 40;
    header[18] = (uint8_t)(w);
    header[19] = (uint8_t)(w >> 8);
    header[20] = (uint8_t)(w >> 16);
    header[21] = (uint8_t)(w >> 24);
    header[22] = (uint8_t)(h);
    header[23] = (uint8_t)(h >> 8);
    header[24] = (uint8_t)(h >> 16);
    header[25] = (uint8_t)(h >> 24);
    header[26] = 1;
    header[28] = 24;
    header[34] = (uint8_t)(data_size);
    header[35] = (uint8_t)(data_size >> 8);
    header[36] = (uint8_t)(data_size >> 16);
    header[37] = (uint8_t)(data_size >> 24);
    fwrite(header, 1, sizeof(header), fp);

    uint8_t * row = calloc(1, row_bytes);
    if(row == NULL) {
        fclose(fp);
        return;
    }

    /* BMP 从下往上存；LVGL 的 32 位缓冲是 BGRA */
    for(int32_t y = h - 1; y >= 0; y--) {
        const uint8_t * src = canvas + (size_t)y * (size_t)w * 4;
        for(int32_t x = 0; x < w; x++) {
            row[x * 3 + 0] = src[x * 4 + 0];
            row[x * 3 + 1] = src[x * 4 + 1];
            row[x * 3 + 2] = src[x * 4 + 2];
        }
        fwrite(row, 1, row_bytes, fp);
    }

    free(row);
    fclose(fp);
    printf("  wrote %s (%dx%d)\n", path, (int)w, (int)h);
}

/** 切到某个分辨率，等界面稳定，导一张图 */
static void shoot(lv_display_t * disp, int32_t w, int32_t h, const char * name)
{
    printf("%s: %dx%d\n", name, (int)w, (int)h);

    /* 顺序很关键：先把缓冲区给足，再改分辨率。
     * 反过来的话，改完分辨率到换缓冲区之间的任何一次刷新都会往小缓冲里画大画面。 */
    lv_display_set_buffers(disp, canvas, NULL, sizeof(canvas), LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_resolution(disp, w, h);

    lv_obj_invalidate(lv_screen_active());
    pump(400);                 /* 给异步请求和布局一点时间 */
    lv_refr_now(disp);

    char path[512];
    lv_snprintf(path, sizeof(path), "%s/%s.bmp", out_dir, name);
    save_bmp(path, w, h);
}

/**********************
 *      MAIN
 **********************/

int main(int argc, char ** argv)
{
    if(argc > 1) out_dir = argv[1];
    setvbuf(stdout, NULL, _IONBF, 0);          /* 进度实时可见 */

    lv_init();
    lv_tick_set_cb(tick_cb);

    lv_display_t * disp = lv_display_create(1280, 720);
    lv_display_set_flush_cb(disp, flush_cb);
    lv_display_set_buffers(disp, canvas, NULL, sizeof(canvas), LV_DISPLAY_RENDER_MODE_FULL);

    ui_async_init();
    ui_responsive_init(disp);
    ui_responsive_set_design_width(1280);      /* 设计稿按 1280 画 */

    if(argc > 2) {
        printf("offline mode, fixtures from %s\n", argv[2]);
        ui_http_set_fixture_dir(argv[2]);
    }

    desk_theme_init();
    desktop_vm_init();
    desk_datetime_init();
    desk_wm_init();
    desktop_create(lv_screen_active());
    desktop_start_timers(0);

    /* 开几个窗口。注意第二个 Weather —— 多实例是这套 WM 的重点之一 */
    int32_t weather  = desk_wm_spawn(DESK_APP_WEATHER);
    int32_t markets  = desk_wm_spawn(DESK_APP_MARKETS);
    int32_t system_w = desk_wm_spawn(DESK_APP_SYSTEM);
    desk_wm_spawn(DESK_APP_SETTINGS);
    int32_t weather2 = desk_wm_spawn(DESK_APP_WEATHER);
    desktop_vm_refresh_all();

    pump(1200);                                /* 等数据回来 */
    shoot(disp, 1280, 720, "1-desktop");

    /* 拖拽中：窗口跟着手走，同时左半屏亮出贴边预览。
     * 直接摆出这一刻的状态，不用真去驱动一个指针设备 */
    if(weather2 >= 0) {
        desk_wm_focus(weather2);
        lv_area_t f = desk_wm_get(weather2)->frame;
        int32_t dx = 40 - f.x1, dy = 150 - f.y1;
        f.x1 += dx; f.x2 += dx; f.y1 += dy; f.y2 += dy;
        lv_obj_t * shell = desk_wm_view_shell(weather2);
        if(shell) lv_obj_set_pos(shell, f.x1, f.y1);
        desk_wm_set_snap_hint(DESK_SNAP_LEFT);
        shoot(disp, 1280, 720, "2-dragging-with-snap-preview");
        desk_wm_set_snap_hint(DESK_SNAP_NONE);
        desk_wm_set_frame(weather2, &f);
        pump(300);
    }

    /* 左右分屏 */
    desk_wm_set_layout(DESK_LAYOUT_SPLIT);
    pump(300);
    shoot(disp, 1280, 720, "3-split-layout");

    /* 四宫格 */
    desk_wm_set_layout(DESK_LAYOUT_GRID);
    pump(300);
    shoot(disp, 1280, 720, "4-grid-layout");

    desk_wm_set_layout(DESK_LAYOUT_FLOATING);
    pump(300);

    /* 单窗口最大化 + 另外几个最小化到 Dock */
    if(markets >= 0) desk_wm_minimize(markets);
    if(system_w >= 0) desk_wm_minimize(system_w);
    if(weather >= 0) {
        desk_wm_focus(weather);
        desk_wm_toggle_zoom(weather);
    }
    pump(400);
    shoot(disp, 1280, 720, "5-maximized");

    /* 启动器弹窗 */
    lv_subject_set_int(&desk_dialog, DESK_DLG_LAUNCHER);
    shoot(disp, 1280, 720, "6-launcher-modal");
    lv_subject_set_int(&desk_dialog, DESK_DLG_NONE);

    /* 换个小屏：工作区跟着缩，窗口一个都没跑出去 */
    shoot(disp, 800, 480, "7-resized-800x480");

    /* 浅色外观。注意这里没有重建任何界面 —— 只是把一个状态从 1 改成 0，
     * 主题重写共享样式，所有控件当场换色 */
    lv_subject_set_int(&desk_appearance, DESK_APPEARANCE_LIGHT);
    desk_wm_set_layout(DESK_LAYOUT_GRID);
    pump(300);
    shoot(disp, 1280, 720, "8-light-appearance");

    /* 换个强调色：焦点描边、贴边预览、CPU 进度条、色板全跟着走 */
    lv_subject_set_int(&desk_accent, DESK_ACCENT_PURPLE);
    pump(300);
    shoot(disp, 1280, 720, "9-accent-purple");

    /* 时间选择器：roller 做时分秒，按钮矩阵做日历 */
    lv_subject_set_int(&desk_accent, DESK_ACCENT_BLUE);
    lv_subject_set_int(&desk_appearance, DESK_APPEARANCE_DARK);
    desk_wm_close_all();
    pump(300);
    int32_t picker = desk_wm_spawn(DESK_APP_PICKER);
    if(picker >= 0) {
        lv_area_t f = { 380, 60, 380 + 420 - 1, 60 + 560 - 1 };
        desk_wm_set_frame(picker, &f);
    }
    lv_subject_set_int(&desk_pick_year, 2026);
    lv_subject_set_int(&desk_pick_month, 8);
    lv_subject_set_int(&desk_pick_day, 14);
    lv_subject_set_int(&desk_pick_hour, 9);
    lv_subject_set_int(&desk_pick_min, 30);
    lv_subject_set_int(&desk_pick_sec, 45);
    pump(500);
    shoot(disp, 1280, 720, "10-datetime-picker");

    lv_subject_set_int(&desk_appearance, DESK_APPEARANCE_LIGHT);
    pump(300);
    shoot(disp, 1280, 720, "11-datetime-picker-light");

    /* 容器查询：同一个应用、同一块屏幕，三个宽度不同的窗口。
     * 字号、留白、次要元素显不显示，各自按**自己有多宽**来定 ——
     * 屏幕从头到尾都是 1280（LG 档），一次都没动过 */
    lv_subject_set_int(&desk_appearance, DESK_APPEARANCE_DARK);
    desk_wm_close_all();
    /* 第 8 幕把布局切成了四宫格，那会把下面这几个窗口按格子铺开，
     * 宽度就不是这里设的了 —— 先切回自由浮动 */
    desk_wm_set_layout(DESK_LAYOUT_FLOATING);
    pump(300);
    /* 三个宽度分别落在 MD / SM / XS 三档，字号和留白应当逐档收紧 */
    const lv_area_t cq_frames[] = {
        {  40,  50,  40 + 820 - 1,  50 + 250 - 1 },
        {  40, 320,  40 + 520 - 1, 320 + 250 - 1 },
        { 600, 320, 600 + 260 - 1, 320 + 250 - 1 },
    };
    for(unsigned i = 0; i < sizeof(cq_frames) / sizeof(cq_frames[0]); i++) {
        int32_t id = desk_wm_spawn(DESK_APP_SYSTEM);
        if(id < 0) continue;
        lv_area_t f = cq_frames[i];
        desk_wm_set_frame(id, &f);
    }
    pump(600);
    shoot(disp, 1280, 720, "12-container-queries");

    printf("\nweather state=%d  temp=%d  markets=%d loaded\n",
           (int)lv_subject_get_int(&desk_weather_state),
           (int)lv_subject_get_int(&desk_weather_temp),
           (int)lv_subject_get_int(&desk_market_count));

    desktop_stop_timers();
    ui_modal_destroy(NULL);
    /* 界面先拆干净再退主题：desk_theme_deinit() 会 lv_style_reset()，
     * 还挂着这些样式的控件到那时就成了野引用 */
    lv_obj_clean(lv_screen_active());
    desk_wm_deinit();
    desktop_vm_deinit();
    desk_datetime_deinit();
    desk_theme_deinit();
    ui_responsive_deinit();
    ui_async_deinit();
    return 0;
}
