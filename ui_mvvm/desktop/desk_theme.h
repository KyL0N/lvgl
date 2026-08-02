/**
 * @file desk_theme.h
 * @brief 设计系统 —— 颜色、排版、尺寸、动效四类 token 的唯一出处。
 *
 * 命名和分层照着 macOS 的做法来，因为那套做法解决的正是这里的问题：
 *
 * 1. **颜色按角色命名，不按颜色命名。** 不是 `DESK_GRAY_70`，而是
 *    `DESK_COLOR_LABEL_SECONDARY`。角色名说的是"这段文字在信息层级里排第几"，
 *    换外观时它照样成立；而"灰色 70%"在浅色外观下就成了错的。
 *
 * 2. **同一个 token 在明暗两套外观下解析成不同的值。** 这是 macOS 的
 *    dynamic color。调用方永远只说角色，不关心当前是哪套外观。
 *
 * 3. **强调色是用户可选的。** macOS 的"高亮颜色"有 8 种，这里给 6 种。
 *
 * 4. **样式是共享的 `lv_style_t`，不是逐控件设的局部样式。**
 *    这是能不能真正"换肤"的分水岭：局部样式（DSL 里的 `.bg` / `.color`）
 *    在建树时写死，外观一变就得重建整棵树；共享样式只要改一次再
 *    `lv_obj_report_style_change()`，所有挂了它的控件当场更新 ——
 *    窗口不用重建，滚动位置、正在跑的请求、已填好的数据全都留着。
 *
 * 所以本文件的规矩是：
 *
 *   有外观差异的东西  ->  `.style = desk_style(角色)`
 *   没有外观差异的东西 ->  照旧用 DSL 的 `.bg` / `.color`
 *
 * 注意 DSL 里 `.bg` / `.color` 设的是**局部样式，优先级高于共享样式**，
 * 所以同一个属性不要两边都写，否则换肤时那一处不会跟着变。
 */

#ifndef DESK_THEME_H
#define DESK_THEME_H

#ifdef __cplusplus
extern "C" {
#endif

#include "../ui_mvvm.h"

/*--------------------------------------------------------------------------
 * 外观与强调色 —— 都是状态，改了界面自己会跟上
 *--------------------------------------------------------------------------*/

/** 0/1 是为了能直接绑到一个开关上，不需要任何转换代码 */
typedef enum {
    DESK_APPEARANCE_LIGHT = 0,
    DESK_APPEARANCE_DARK  = 1,
} desk_appearance_t;

/** macOS"高亮颜色"的一个子集 */
typedef enum {
    DESK_ACCENT_BLUE = 0,
    DESK_ACCENT_PURPLE,
    DESK_ACCENT_PINK,
    DESK_ACCENT_ORANGE,
    DESK_ACCENT_GREEN,
    DESK_ACCENT_GRAPHITE,
    DESK_ACCENT_COUNT,
} desk_accent_id_t;

extern lv_subject_t desk_appearance;   /**< int: desk_appearance_t */
extern lv_subject_t desk_accent;       /**< int: desk_accent_id_t */

/**
 * 建任何界面之前调用。会订阅上面两个状态，之后外观和强调色的变化
 * 由主题自己处理，调用方不需要做任何事。
 */
void desk_theme_init(void);

/**
 * @note 必须在界面销毁之后调用：`lv_style_reset()` 之后，
 *       还挂着这些样式的控件就成了野引用。
 */
void desk_theme_deinit(void);

const char * desk_accent_name(desk_accent_id_t id);

/*--------------------------------------------------------------------------
 * 颜色角色
 *--------------------------------------------------------------------------*/

typedef enum {
    /* 文字。三级层次，对应 macOS 的 label / secondaryLabel / tertiaryLabel */
    DESK_COLOR_LABEL = 0,
    DESK_COLOR_LABEL_SECONDARY,
    DESK_COLOR_LABEL_TERTIARY,

    /* 表面 */
    DESK_COLOR_WINDOW_BG,
    DESK_COLOR_CONTROL_BG,
    DESK_COLOR_SEPARATOR,
    DESK_COLOR_MENUBAR,
    DESK_COLOR_DOCK,
    DESK_COLOR_DOCK_ICON,
    DESK_COLOR_TITLEBAR,
    DESK_COLOR_TITLEBAR_ACTIVE,
    DESK_COLOR_DESKTOP_TOP,        /**< 壁纸渐变上端 */
    DESK_COLOR_DESKTOP_BOTTOM,

    /* 强调与语义色 */
    DESK_COLOR_ACCENT,
    DESK_COLOR_ON_ACCENT,          /**< 压在强调色上的文字 */
    DESK_COLOR_POSITIVE,
    DESK_COLOR_NEGATIVE,
    DESK_COLOR_WARNING,

    /* 交通灯。三个亮色两套外观下是一样的（macOS 就是如此），失焦灰不是 */
    DESK_COLOR_LIGHT_CLOSE,
    DESK_COLOR_LIGHT_MIN,
    DESK_COLOR_LIGHT_ZOOM,
    DESK_COLOR_LIGHT_INACTIVE,

    DESK_COLOR_COUNT,
} desk_color_role_t;

/**
 * 解析一个颜色角色。**这是逃生舱**：它返回的是"此刻"的值，
 * 拿它设局部样式的话，换外观时不会自己更新。
 * 只在那些本来就会随数据重建的地方用（比如行情涨跌色）。
 * 长期存在的表面请一律走 `desk_style()`。
 */
ui_color_t desk_color(desk_color_role_t role);

/*--------------------------------------------------------------------------
 * 样式角色 —— 共享 `lv_style_t`，换肤时就地更新
 *--------------------------------------------------------------------------*/

typedef enum {
    DESK_STYLE_DESKTOP = 0,        /**< 壁纸，带垂直渐变 */
    DESK_STYLE_WINDOW,             /**< 窗口本体（失焦） */
    DESK_STYLE_WINDOW_ACTIVE,      /**< 聚焦：阴影更重、描边用强调色 */
    DESK_STYLE_TITLEBAR,
    DESK_STYLE_TITLEBAR_ACTIVE,
    DESK_STYLE_MENUBAR,
    DESK_STYLE_DOCK,
    DESK_STYLE_DOCK_ICON,
    DESK_STYLE_POPOVER,            /**< 弹窗 */
    DESK_STYLE_CONTROL,            /**< 普通按钮 */
    DESK_STYLE_CONTROL_ACCENT,     /**< 强调按钮 */
    DESK_STYLE_SNAP_PREVIEW,

    DESK_STYLE_LABEL,
    DESK_STYLE_LABEL_SECONDARY,
    DESK_STYLE_LABEL_TERTIARY,

    /** 上面三个的紧凑版：颜色一样，字号小一档。由 desk_style_in() 自动选，
     *  调用点正常写 `DESK_STYLE_LABEL` 就行 */
    DESK_STYLE_LABEL_COMPACT,
    DESK_STYLE_LABEL_SECONDARY_COMPACT,
    DESK_STYLE_LABEL_TERTIARY_COMPACT,

    DESK_STYLE_LIGHT_INACTIVE,     /**< 交通灯默认（失焦）态 */
    DESK_STYLE_LIGHT_CLOSE,        /**< 三个亮色，挂在 LV_STATE_USER_1 上 */
    DESK_STYLE_LIGHT_MIN,
    DESK_STYLE_LIGHT_ZOOM,

    DESK_STYLE_SWATCH_SELECTED,    /**< 色板选中环，挂在 LV_STATE_USER_1 上 */

    /*--------------------------------
     * 下面这些由 LVGL 主题回调自动挂到对应控件上，界面代码不用碰。
     * 列在这里是为了让"这套外观一共由哪些样式构成"能一眼看全。
     *--------------------------------*/
    DESK_STYLE_W_BUTTON,           /**< 所有 lv_button */
    DESK_STYLE_W_BUTTON_PRESSED,
    DESK_STYLE_W_BUTTON_DISABLED,
    DESK_STYLE_W_KNOB,             /**< 滑杆/开关的圆钮 */
    DESK_STYLE_W_TRACK,            /**< 滑杆/进度条的槽 */
    DESK_STYLE_W_INDICATOR,        /**< 已填充的部分 */
    DESK_STYLE_W_FIELD,            /**< 输入框、下拉框 */
    DESK_STYLE_W_FIELD_FOCUSED,
    DESK_STYLE_W_SCROLLBAR,        /**< macOS 那种细的、悬浮的滚动条 */
    DESK_STYLE_W_ROLLER_SEL,       /**< 滚轮选中的那一行 */
    DESK_STYLE_W_CAL_CELL,         /**< 日历格子（按钮矩阵的 ITEMS） */
    DESK_STYLE_W_CAL_CELL_SEL,     /**< 选中那天，实心强调色 */
    DESK_STYLE_W_CAL_CELL_PRESSED,

    /** 强调色色板。第 i 格是 `DESK_STYLE_SWATCH + i`，必须放在最后 */
    DESK_STYLE_SWATCH,
    DESK_STYLE_COUNT = DESK_STYLE_SWATCH + DESK_ACCENT_COUNT,
} desk_style_role_t;

/**
 * 直接喂给 DSL 的 `.style`。文字角色的样式里已经带了字号，
 * 所以 `.style = desk_style(DESK_STYLE_LABEL_SECONDARY)` 一句就把颜色和字号都定了。
 *
 * 参照的是**视口**档位。菜单栏、Dock 这类"容器就是屏幕"的外壳用它；
 * 窗口里的内容请用 `desk_style_in()`。
 */
const lv_style_t * desk_style(desk_style_role_t role);

/**
 * 同上，但按 `obj` **就近容器**的档位挑排版密度。窗口内容一律用这个：
 * 一个 190px 宽的窗口该是紧凑排版，跟屏幕多大没关系。
 *
 * @code
 * UI_LABEL(.text = "...", .style = desk_style_in(ui_parent, DESK_STYLE_LABEL));
 * @endcode
 *
 * 密度是在**建树那一刻**定的。想让它跟着窗口缩放走，把这段 UI 放进
 * `UI_MATCH(..., .rebuild_when = UI_CQ_CLASS())`，跨断点时会重建。
 */
const lv_style_t * desk_style_in(const lv_obj_t * obj, desk_style_role_t role);

/** 需要挂在某个状态上时用（DSL 的 `.style` 只能挂默认态） */
void desk_style_add(lv_obj_t * obj, desk_style_role_t role, lv_style_selector_t selector);

/*--------------------------------------------------------------------------
 * 排版 —— 角色名照搬 macOS 的语义字体样式
 *
 * LVGL 的字体是预编译位图，`UI_DP()` 缩放不了，所以按档位挑一套现成的。
 * 密度只有两档（紧凑 / 常规），分界在 SM|MD 之间 —— 再细分没有意义，
 * 手头也只有那么几个预编译字号。macOS 的 controlSize、iOS 的 size class
 * 同样是这个量级的粒度。
 *
 * **字号已经包含在上面那些文字样式里**（`DESK_STYLE_LABEL` 系列、
 * `DESK_STYLE_LABEL_SECONDARY` 等），所以正常情况下写一个 `.style` 就够了，
 * 不用再单独传 `.font`。下面这个函数是给"字号和角色不一致"的少数地方用的，
 * 比如温度那种要特别大的数字。
 *--------------------------------------------------------------------------*/

typedef enum {
    DESK_FONT_LARGE_TITLE = 0,     /**< 温度、时钟这种主角数字 */
    DESK_FONT_TITLE,
    DESK_FONT_BODY,                /**< 正文，默认 */
    DESK_FONT_CALLOUT,             /**< 比正文小一点 */
    DESK_FONT_FOOTNOTE,            /**< 辅助说明、菜单栏 */
} desk_font_role_t;

/** 按视口档位挑字体。外壳用 */
const lv_font_t * desk_font(desk_font_role_t role);

/** 按 `obj` 就近容器的档位挑字体。窗口内容用 */
const lv_font_t * desk_font_in(const lv_obj_t * obj, desk_font_role_t role);

/*--------------------------------------------------------------------------
 * 尺寸 —— 8pt 网格
 *
 * 这些是**设计稿像素**，用的时候套 `UI_DP()`。
 *--------------------------------------------------------------------------*/

#define DESK_SPACE_XS        4
#define DESK_SPACE_SM        8
#define DESK_SPACE_MD        12
#define DESK_SPACE_LG        16
#define DESK_SPACE_XL        24

/** 圆角分层级，macOS 里窗口、面板、控件各不相同 */
#define DESK_RADIUS_WINDOW   10
#define DESK_RADIUS_POPOVER  10
#define DESK_RADIUS_DOCK     18
#define DESK_RADIUS_TILE     14
#define DESK_RADIUS_CONTROL  6

#define DESK_H_MENUBAR       28
#define DESK_H_TITLEBAR      28
#define DESK_H_DOCK          68
#define DESK_H_CONTROL       28
#define DESK_H_CONTROL_SM    20

#define DESK_D_LIGHT         12    /**< 交通灯直径 */
#define DESK_GAP_LIGHT       8
#define DESK_D_DOCK_ICON     46
#define DESK_W_DOCK_SLOT     58
#define DESK_D_LAUNCH_ICON   56

#define DESK_GRIP            6     /**< 缩放热区厚度 */

/*--------------------------------------------------------------------------
 * 动效 —— 时长按"这个动作有多重"分级，不是随手写数字
 *--------------------------------------------------------------------------*/

#define DESK_MOTION_FAST     140   /**< hover、关窗这类轻反馈 */
#define DESK_MOTION_NORMAL   190   /**< 几何变化：贴边、最大化、还原 */
#define DESK_MOTION_WINDOW   180   /**< 开窗 */
#define DESK_MOTION_GENIE    220   /**< 最小化飞向 Dock，要看得清轨迹 */

/** Dock 图标 hover 放大到 1.15 倍（`LV_SCALE_NONE` = 256 是 1 倍） */
#define DESK_ZOOM_DOCK       294
/** 开窗/关窗时的起止缩放 */
#define DESK_ZOOM_WINDOW_IN  236
/** 最小化收进 Dock 时缩到多小 */
#define DESK_ZOOM_GENIE      40

/*--------------------------------------------------------------------------
 * 格式化小工具
 *--------------------------------------------------------------------------*/

/** 把 x100 的百分比格式化成 "+1.23%"，返回内部静态缓冲 */
const char * desk_fmt_pct(int32_t pct_x100);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*DESK_THEME_H*/
