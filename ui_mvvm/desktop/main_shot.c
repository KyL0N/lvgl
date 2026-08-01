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
 * 会在同一份 ViewModel 上依次切换三种分辨率，各导出一张图：
 *   1280x720  -> macOS 风格外壳
 *    900x600  -> Windows 风格外壳
 *    360x640  -> 手机风格外壳
 */

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1     /* usleep() */
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "desktop.h"
#include "desktop_vm.h"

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

    desktop_vm_init();
    desktop_create(lv_screen_active());
    desktop_start_timers(0);

    /* 打开几个窗口，让截图上有东西看 */
    desktop_vm_open(DESK_APP_WEATHER);
    desktop_vm_open(DESK_APP_MARKETS);
    desktop_vm_open(DESK_APP_SYSTEM);
    desktop_vm_open(DESK_APP_SETTINGS);
    desktop_vm_refresh_all();

    pump(1200);                                /* 等数据回来 */

    shoot(disp, 1280, 720, "1-macos-shell");
    shoot(disp,  900, 600, "2-windows-shell");
    shoot(disp,  360, 640, "3-phone-shell");

    /* 弹窗也来一张：证明它在三种壳下是同一套代码 */
    lv_subject_set_int(&desk_dialog, DESK_DLG_LAUNCHER);
    shoot(disp, 1280, 720, "4-launcher-modal");

    printf("\nweather state=%d  temp=%d  markets=%d loaded\n",
           (int)lv_subject_get_int(&desk_weather_state),
           (int)lv_subject_get_int(&desk_weather_temp),
           (int)lv_subject_get_int(&desk_market_count));

    desktop_stop_timers();
    ui_modal_destroy(NULL);
    desktop_vm_deinit();
    ui_responsive_deinit();
    ui_async_deinit();
    return 0;
}
