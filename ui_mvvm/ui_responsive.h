/**
 * @file ui_responsive.h
 * @brief 多分辨率适配 —— 把"屏幕有多大"变成一组 lv_subject_t。
 *
 * 核心思路：屏幕尺寸本身就是一种状态。把它做成 subject 之后，
 * 响应式布局不需要任何新机制 —— 已有的 `.show_when` / `UI_MATCH` / `UI_COMPUTED`
 * 直接就能用，而且屏幕旋转、分辨率切换时会自动生效。
 *
 * @code
 * // 窄屏隐藏侧边栏
 * UI_VBOX(.show_when = &ui_screen_is_wide) { ... }
 *
 * // 不同档位用完全不同的布局
 * UI_MATCH(&ui_screen_class) {
 *     UI_CASE(UI_SCREEN_XS, compact_layout)
 *     UI_CASE(UI_SCREEN_SM, compact_layout)
 *     UI_DEFAULT(wide_layout)
 * }
 *
 * // 方向随宽度自动翻转，不用重建
 * UI_STACK(.breakpoint = UI_SCREEN_MD, .gap = UI_SP(12)) { ... }
 * @endcode
 *
 * 尺寸单位怎么选，见下方 "尺寸单位" 一节 —— 尤其要分清
 * **惰性百分比**（`UI_PCT`，父容器变了自动重算）和
 * **建树时求值**（`UI_SP` / `UI_VW` / `UI_RV`，分辨率变了要重建才更新）。
 */

#ifndef UI_RESPONSIVE_H
#define UI_RESPONSIVE_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/

#include "ui_declarative.h"

/**********************
 *      TYPEDEFS
 **********************/

/**
 * 屏幕宽度档位。默认断点（可用 ui_responsive_set_breakpoints() 改）：
 *   XS  < 480    手表 / 小屏仪表
 *   SM  < 768    竖屏手机、小型 HMI
 *   MD  < 1024   平板、横屏车机
 *   LG  >= 1024  桌面 / 大屏
 */
typedef enum {
    UI_SCREEN_XS = 0,
    UI_SCREEN_SM = 1,
    UI_SCREEN_MD = 2,
    UI_SCREEN_LG = 3,
} ui_screen_class_t;

/** UI_STACK 的参数 */
typedef struct {
    UI_COMMON_FIELDS
    ui_screen_class_t breakpoint;   /**< 达到该档位时改为横排，默认 UI_SCREEN_MD */
    lv_flex_align_t   main_align;
    lv_flex_align_t   cross_align;
    uint8_t           wrap;
    uint8_t           reverse;      /**< 窄屏横排、宽屏竖排（反过来） */
} UI_StackProps;

/**********************
 * GLOBAL VARIABLES
 **********************/

/* 以下状态在分辨率或旋转变化时自动更新，可以直接绑定到界面上 */

extern lv_subject_t ui_screen_w;          /**< int: 当前宽度 px */
extern lv_subject_t ui_screen_h;          /**< int: 当前高度 px */
extern lv_subject_t ui_screen_class;      /**< int: ui_screen_class_t */
extern lv_subject_t ui_screen_landscape;  /**< int: 1 = 横屏 */

/* 预派生的布尔状态，配 `.show_when` / `.hide_when` 用最顺手 */
extern lv_subject_t ui_screen_is_wide;    /**< int: 档位 >= MD */
extern lv_subject_t ui_screen_is_narrow;  /**< int: 档位 <= SM */

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/**
 * 初始化并开始跟踪显示器尺寸。必须在建 UI 之前调用。
 * @param disp  要跟踪的显示器，NULL 表示默认显示器
 */
void ui_responsive_init(lv_display_t * disp);

/** 停止跟踪并释放订阅 */
void ui_responsive_deinit(void);

/**
 * 自定义断点（像素宽度）。默认 480 / 768 / 1024。
 * 小于 sm 为 XS，小于 md 为 SM，小于 lg 为 MD，其余为 LG。
 */
void ui_responsive_set_breakpoints(int32_t sm, int32_t md, int32_t lg);

/**
 * 设定设计稿宽度，之后 `UI_SP()` 会按 当前宽度/设计稿宽度 等比缩放。
 * 传 0 关闭缩放（`UI_SP()` 原样返回）。
 */
void ui_responsive_set_design_width(int32_t design_w);

/** 手动覆盖缩放系数，单位千分比（1000 = 不缩放） */
void ui_responsive_set_scale(int32_t permille);

/** 当前缩放系数（千分比） */
int32_t ui_responsive_get_scale(void);

/** 按设计稿等比缩放一个像素值 */
int32_t ui_sp(int32_t design_px);

/** 屏幕宽度的百分比，返回绝对像素（给不支持 lv_pct 的 pad/gap/radius 用） */
int32_t ui_vw(int32_t percent);

/** 屏幕高度的百分比，返回绝对像素 */
int32_t ui_vh(int32_t percent);

/** 按当前档位取值。少于 4 个档位时用最后一个补齐 */
int32_t ui_rv(int32_t xs, int32_t sm, int32_t md, int32_t lg);

/** 当前档位 */
ui_screen_class_t ui_screen_get_class(void);

/** 创建方向随屏幕宽度自动翻转的 Flex 容器 */
lv_obj_t * ui_stack_create(lv_obj_t * parent, const UI_StackProps * p);

/**********************
 *      MACROS
 **********************/

/*--------------------------------------------------------------------------
 * 尺寸单位
 *
 * | 写法          | 相对于        | 分辨率变化时          | 适用            |
 * |---------------|---------------|-----------------------|-----------------|
 * | UI_PCT(n)     | 父容器        | LVGL 自动重算         | 只能用于 .w/.h  |
 * | UI_FILL       | 父容器 100%   | LVGL 自动重算         | 只能用于 .w/.h  |
 * | UI_CONTENT    | 子内容        | LVGL 自动重算         | 只能用于 .w/.h  |
 * | UI_DP(n)      | 屏幕 DPI      | 需重建                | 触控热区、边框  |
 * | UI_SP(n)      | 设计稿宽度    | 需重建                | 间距、圆角、字号 |
 * | UI_VW/UI_VH(n)| 屏幕宽/高     | 需重建                | 间距            |
 * | UI_RV(...)    | 断点档位      | 需重建                | 任意            |
 *
 * "需重建" 指这些宏在**建树时**求值成绝对像素。想让它们随旋转/分辨率变化，
 * 把那段 UI 放进 `UI_MATCH(&ui_screen_class)`，档位一变就会重建。
 * 只是想显示/隐藏则用 `.show_when = &ui_screen_is_wide` 之类，那是实时的。
 *--------------------------------------------------------------------------*/

/** DPI 无关像素：物理尺寸恒定（以 160 DPI 为基准），适合触控热区 */
#define UI_DP(px)       lv_dpx(px)

/** 按设计稿等比缩放 */
#define UI_SP(px)       ui_sp(px)

/** 视口宽度/高度百分比 -> 绝对像素 */
#define UI_VW(percent)  ui_vw(percent)
#define UI_VH(percent)  ui_vh(percent)

/** 按档位取值：UI_RV(8, 12, 16, 24) 或少写几个（用最后一个补齐） */
#define UI_RV(...)      UI__RV_PICK(__VA_ARGS__, UI__RV4, UI__RV3, UI__RV2)(__VA_ARGS__)
#define UI__RV_PICK(_1, _2, _3, _4, NAME, ...) NAME
#define UI__RV2(a, b)          ui_rv((a), (b), (b), (b))
#define UI__RV3(a, b, c)       ui_rv((a), (b), (c), (c))
#define UI__RV4(a, b, c, d)    ui_rv((a), (b), (c), (d))

/** 方向随屏幕宽度自动翻转的容器，后面跟 `{ ... }` */
#define UI_STACK(...)   UI_WITH(ui_stack_create(ui_parent, &UI_PROPS_OF(UI_StackProps, __VA_ARGS__)))

/** 指令写法：达到某档位及以上才显示 / 才隐藏（实时生效） */
#define UI_SHOW_FROM(cls)   lv_obj_bind_flag_if_lt(ui_parent, &ui_screen_class, LV_OBJ_FLAG_HIDDEN, (cls))
#define UI_SHOW_UPTO(cls)   lv_obj_bind_flag_if_gt(ui_parent, &ui_screen_class, LV_OBJ_FLAG_HIDDEN, (cls))

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*UI_RESPONSIVE_H*/
