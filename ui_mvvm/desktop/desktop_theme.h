/**
 * @file desktop_theme.h
 * @brief 设计 token —— 把散落的十六进制颜色和字号收敛到一处。
 *
 * 这正是前几轮 review 里点名"还没做"的那一项：颜色不该以
 * `UI_RGB(0x1C1C28)` 的形式散落在视图里，而应该有语义名字。
 * 字号也一样：按屏幕档位选不同的 `lv_font_t`，弥补 `UI_SP()` 缩放不了字体的短板。
 */

#ifndef DESKTOP_THEME_H
#define DESKTOP_THEME_H

#ifdef __cplusplus
extern "C" {
#endif

#include "../ui_mvvm.h"

/*--------------------------------
 * 颜色 token
 *--------------------------------*/

#define DESK_C_WALLPAPER   UI_RGB(0x11131A)
#define DESK_C_MENUBAR     UI_ARGB(0xE0, 0x0A0C12)
#define DESK_C_DOCK        UI_ARGB(0xC0, 0x1A1D27)
#define DESK_C_DOCK_ICON   UI_RGB(0x2A2F3D)
#define DESK_C_WINDOW      UI_RGB(0x1B1E28)
#define DESK_C_TITLEBAR    UI_RGB(0x252A36)
#define DESK_C_BORDER      UI_RGB(0x333949)
#define DESK_C_TEXT        UI_RGB(0xE6E9F0)
#define DESK_C_MUTED       UI_RGB(0x8B93A7)
#define DESK_C_ACCENT      UI_RGB(0x5B9DF9)
#define DESK_C_WARN        UI_RGB(0xE0873F)
#define DESK_C_UP          UI_RGB(0x4ED08A)
#define DESK_C_DOWN        UI_RGB(0xE86A6A)

/*--------------------------------
 * macOS 窗口 token
 *
 * 真毛玻璃做不到：软件渲染器没有模糊（只有默认关闭的 nanovg 有）。
 * vibrancy 用"半透明的壳 + 有渐变的壁纸"近似 —— 半透明让背后的颜色透上来，
 * 渐变壁纸保证透上来的颜色随位置变化，这两点合起来就是模糊在观感上的主要贡献。
 *--------------------------------*/

/** 壁纸渐变：上深下浅，让窗口的半透明有东西可透 */
#define DESK_C_WALL_TOP    UI_RGB(0x0B1024)
#define DESK_C_WALL_BOT    UI_RGB(0x2A2350)

/** 交通灯。失焦时三个全变灰，这是 macOS 最好认的一个细节 */
#define DESK_C_LIGHT_CLOSE UI_RGB(0xFF5F57)
#define DESK_C_LIGHT_MIN   UI_RGB(0xFEBC2E)
#define DESK_C_LIGHT_ZOOM  UI_RGB(0x28C840)
#define DESK_C_LIGHT_OFF   UI_RGB(0x4C5162)
#define DESK_C_LIGHT_GLYPH UI_ARGB(0xB0, 0x2A1A00)

/** 标题栏：聚焦时不透明、字亮；失焦时半透明、字灰 */
#define DESK_C_TITLEBAR_ON  UI_RGB(0x32384A)
#define DESK_C_TITLEBAR_OFF UI_ARGB(0xC0, 0x21252F)
#define DESK_C_WINDOW_BODY  UI_ARGB(0xF2, 0x1B1E28)

/** 贴边预览的高亮矩形 */
#define DESK_C_SNAP_FILL   UI_ARGB(0x38, 0x5B9DF9)
#define DESK_C_SNAP_EDGE   UI_RGB(0x5B9DF9)

/*--------------------------------
 * 字体 token：按屏幕档位选，UI_SP() 缩放不了字体，只能这样补
 *--------------------------------*/

/** 小号（辅助文字、任务栏） */
const lv_font_t * desk_font_sm(void);

/** 正文 */
const lv_font_t * desk_font_md(void);

/** 大号（温度、时钟） */
const lv_font_t * desk_font_xl(void);

/** 把 x100 的百分比格式化成 "+1.23%"，返回内部静态缓冲 */
const char * desk_fmt_pct(int32_t pct_x100);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*DESKTOP_THEME_H*/
