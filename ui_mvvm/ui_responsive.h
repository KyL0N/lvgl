/**
 * @file ui_responsive.h
 * @brief 自适应布局 —— 把"这块地方有多大"变成 lv_subject_t。
 *
 * ## 两级参照物
 *
 * 这一层有两个参照物，分清楚它们是用好这套东西的全部：
 *
 * | 参照物 | 是什么 | 怎么取 |
 * |--------|--------|--------|
 * | **视口 viewport** | 整块屏幕 | `ui_viewport_*` 一组 subject |
 * | **容器 container** | 组件实际被分到的那块地方 | `UI_RV()` / `UI_CQ_CLASS()`，就近取 |
 *
 * 组件应该按**容器**排版，而不是按屏幕。一个 190px 宽的窗口开在 4K 屏上，
 * 它里面的东西该是紧凑排版 —— 屏幕多大跟它没关系。这条正是 CSS container
 * queries、SwiftUI 的 `GeometryReader`、Android 的 WindowSizeClass、
 * Flutter 的 `LayoutBuilder` 共同的结论，也是这一层的默认行为：
 * **`UI_RV()` 和 `UI_STACK` 默认就近取容器**，只有显式写 `UI_RV_VP()`
 * 才去问屏幕。
 *
 * 只有"外壳"级别的东西（菜单栏、Dock、状态栏）才该直接看视口，
 * 因为它们的容器就是屏幕本身。
 *
 * ## 怎么把一个容器变成参照物
 *
 * @code
 * // `.query = 1` 就够了。之后它的子孙问"我有多宽"，答案是这个盒子的内容宽度
 * UI_VBOX(.w = UI_PCT(40), .query = 1) {
 *     UI_LABEL(.text = "详情", .show_from = UI_MD);   // 容器够宽才显示
 *     UI_HBOX(.gap = UI_RV(4, 6, 8, 12)) { ... }      // 按容器档位取值
 * }
 * @endcode
 *
 * 参照物必须有**确定的**宽度（不能是 `UI_CONTENT`）—— 否则"容器多宽"取决于
 * "子项多宽"，而子项又要看容器多宽，成了循环。CSS 里这条叫 size containment，
 * 是同一个道理。
 *
 * ## 想要"档位一变就换套排法"
 *
 * @code
 * UI_MATCH(UI_CQ_CLASS()) {           // 容器跨过断点时重建这一块
 *     UI_CASE(UI_SIZE_XS, compact_layout)
 *     UI_CASE(UI_SIZE_SM, compact_layout)
 *     UI_DEFAULT(wide_layout)
 * }
 * @endcode
 *
 * 重建而不是原地改属性，是声明式框架的通行做法（SwiftUI 重算 body、
 * Flutter 重建 subtree）。在 MVVM 下重建的代价很低：视图里没有状态，
 * 数据全在 subject 上，重建完自己就长回来了。
 *
 * 尺寸单位见下方"尺寸单位"一节。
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
 * 尺寸档位。描述的是**一个盒子有多宽**，不特指屏幕 —— 视口和容器共用这套档位。
 * 默认断点（可用 ui_responsive_set_breakpoints() 改）：
 *   XS  < 480    手表 / 小屏仪表 / 窄窗口
 *   SM  < 768    竖屏手机 / 小型 HMI / 半屏窗口
 *   MD  < 1024   平板 / 横屏车机
 *   LG  >= 1024  桌面 / 大屏
 */
typedef enum {
    UI_SIZE_XS = 0,
    UI_SIZE_SM = 1,
    UI_SIZE_MD = 2,
    UI_SIZE_LG = 3,
} ui_size_class_t;

/** ui_adapt() 的回调：容器档位变化时重跑，`cls` 是当前档位 */
typedef void (*ui_adapt_cb_t)(lv_obj_t * obj, ui_size_class_t cls, void * user_data);

/** UI_STACK 的参数 */
typedef struct {
    UI_COMMON_FIELDS
    ui_size_class_t   breakpoint;   /**< 容器达到该档位时改为横排，默认 UI_SIZE_MD */
    lv_flex_align_t   main_align;
    lv_flex_align_t   cross_align;
    uint8_t           wrap;
    uint8_t           reverse;      /**< 窄时横排、宽时竖排（反过来） */
} UI_StackProps;

/**********************
 * GLOBAL VARIABLES
 **********************/

/* 视口 = 整块屏幕。分辨率或旋转变化时自动更新，可以直接绑到界面上。
 * 注意：**组件内部排版不要用这些**，用 UI_RV() / UI_CQ_CLASS() 就近取容器。 */

extern lv_subject_t ui_viewport_w;          /**< int: 当前宽度 px */
extern lv_subject_t ui_viewport_h;          /**< int: 当前高度 px */
extern lv_subject_t ui_viewport_class;      /**< int: ui_size_class_t */
extern lv_subject_t ui_viewport_landscape;  /**< int: 1 = 横屏 */

/* 预派生的布尔状态，配 `.show_when` / `.hide_when` 用最顺手 */
extern lv_subject_t ui_viewport_is_wide;    /**< int: 档位 >= MD */
extern lv_subject_t ui_viewport_is_narrow;  /**< int: 档位 <= SM */

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/**
 * 初始化并开始跟踪显示器尺寸。必须在建 UI 之前调用。
 * @param disp  要跟踪的显示器，NULL 表示默认显示器
 */
void ui_responsive_init(lv_display_t * disp);

/** 停止跟踪、注销所有容器查询、释放订阅 */
void ui_responsive_deinit(void);

/**
 * 自定义断点（像素宽度）。默认 480 / 768 / 1024，视口和容器共用。
 * 小于 sm 为 XS，小于 md 为 SM，小于 lg 为 MD，其余为 LG。
 */
void ui_responsive_set_breakpoints(int32_t sm, int32_t md, int32_t lg);

/*--------------------------------------------------------------------------
 * 两条缩放轴
 *
 * 它们互不干扰，混在一起是这类代码最常见的坑：
 *
 *   UI 缩放   —— 整套界面放大缩小。来源二选一：显式设定，或按设计稿宽度等比算。
 *                影响 `UI_DP()`，也就是绝大多数间距、圆角、控件尺寸。
 *   文字缩放  —— 只放大文字。这是**用户的无障碍偏好**，不该带着布局一起变形。
 *                影响 `UI_SP()`。
 *
 * 拆开之后 `UI_SP` 才名副其实：它就是 Android 的 sp（scale-independent pixel），
 * 只随用户的字号偏好变；`UI_DP` 才是 dp。
 *--------------------------------------------------------------------------*/

/**
 * 设定设计稿宽度，之后 UI 缩放 = 视口宽 / 设计稿宽。传 0 关闭（缩放固定 1000）。
 *
 * @note 这是**等比缩放**，不是自适应。跨越一个数量级时（1280 的稿子放到 360）
 *       会把一切缩成 28%，那不叫响应式。跨档位的差异该交给断点和
 *       `UI_RV()`，档位内部才用它微调。
 */
void ui_responsive_set_design_width(int32_t design_w);

/** 显式设定 UI 缩放，单位千分比（1000 = 不缩放）。设了之后不再跟随设计稿宽度 */
void ui_responsive_set_ui_scale(int32_t permille);

/** 当前 UI 缩放（千分比） */
int32_t ui_responsive_get_ui_scale(void);

/** 用显示器 DPI 推 UI 缩放（160 DPI = 1000），等价于 Android 的 density */
void ui_responsive_set_ui_scale_from_dpi(void);

/** 设定文字缩放，单位千分比（1000 = 不缩放）。无障碍偏好放大字号时改这个 */
void ui_responsive_set_text_scale(int32_t permille);

/** 当前文字缩放（千分比） */
int32_t ui_responsive_get_text_scale(void);

/** 密度无关像素：随 UI 缩放，不随文字缩放。间距、圆角、控件尺寸都用它 */
int32_t ui_dp(int32_t px);

/** 文字缩放像素：UI 缩放 × 文字缩放。字号和跟着字号走的行高、图标才用它 */
int32_t ui_sp(int32_t px);

/** 视口宽度的百分比，返回绝对像素（给不支持 lv_pct 的 pad/gap/radius 用） */
int32_t ui_vw(int32_t percent);

/** 视口高度的百分比，返回绝对像素 */
int32_t ui_vh(int32_t percent);

/** 一个宽度落在哪个档位 */
ui_size_class_t ui_size_class_of_width(int32_t width_px);

/** 视口当前档位 */
ui_size_class_t ui_viewport_get_class(void);

/**
 * `obj` **就近**所处的容器档位：沿父链找最近的容器查询上下文，
 * 一个都没有就退回视口档位。obj 为 NULL 时同样是视口档位。
 */
ui_size_class_t ui_size_class_of(const lv_obj_t * obj);

/** 按 `obj` 就近的容器档位取值；obj 为 NULL 则按视口 */
int32_t ui_rv_of(const lv_obj_t * obj, int32_t xs, int32_t sm, int32_t md, int32_t lg);

/*--------------------------------------------------------------------------
 * 容器查询
 *--------------------------------------------------------------------------*/

/**
 * 把 `obj` 变成容器查询上下文：它的内容宽度会被跟踪，子孙可以据此排版。
 * DSL 里直接写 `.query = 1` 更顺手，这个函数是给非 DSL 代码用的。
 *
 * @return 成功（或已经是上下文）返回 true
 * @note   `obj` 的宽度必须是确定的 —— `UI_CONTENT` 会导致"容器宽度取决于子项、
 *         子项又取决于容器宽度"的循环。
 */
bool ui_container_query_enable(lv_obj_t * obj);

/** 取消 `obj` 的容器查询上下文身份。对象销毁时会自动做，一般不需要手动调 */
void ui_container_query_disable(lv_obj_t * obj);

/** `obj` 自己是不是上下文 */
bool ui_container_query_is_context(const lv_obj_t * obj);

/** 沿父链找最近的上下文对象；没有则返回 NULL（表示"参照物是视口"） */
lv_obj_t * ui_container_query_context(const lv_obj_t * obj);

/**
 * 就近容器的**档位** subject，可以直接喂给 `UI_MATCH` / `.show_when` /
 * `lv_obj_bind_*`。没有上下文时返回 `&ui_viewport_class`，所以调用方
 * 永远不用判空。未初始化时返回 NULL。
 */
lv_subject_t * ui_container_query_class(const lv_obj_t * obj);

/** 就近容器的**内容宽度** subject（px）。没有上下文时返回 `&ui_viewport_w` */
lv_subject_t * ui_container_query_width(const lv_obj_t * obj);

/**
 * 容器档位变化时重跑一段设置（**包括注册时立刻跑一次**）。
 *
 * 有些属性没法靠重建子树来更新 —— 最典型的是**容器自己的内边距**：
 * 重建的是它的孩子，它自己还在。这时候用这个：
 *
 * @code
 * static void pad_cb(lv_obj_t * obj, ui_size_class_t cls, void * ud) {
 *     LV_UNUSED(cls); LV_UNUSED(ud);
 *     lv_obj_set_style_pad_all(obj, ui_rv_of(obj, 6, 8, 12, 12), 0);
 * }
 * ui_adapt(content, pad_cb, NULL);
 * @endcode
 *
 * 参照物是 `obj` **就近**的上下文，`obj` 自己是上下文时就是它自己 ——
 * 这正是 SwiftUI `GeometryReader` / Flutter `LayoutBuilder` 的语义。
 *
 * @return 注册好的观察者，随 `obj` 一起销毁；失败返回 NULL
 */
lv_observer_t * ui_adapt(lv_obj_t * obj, ui_adapt_cb_t cb, void * user_data);

/** 创建方向随**容器**宽度自动翻转的 Flex 容器 */
lv_obj_t * ui_stack_create(lv_obj_t * parent, const UI_StackProps * p);

/**********************
 *      MACROS
 **********************/

/*--------------------------------------------------------------------------
 * 尺寸单位
 *
 * | 写法          | 相对于        | 变化时                | 适用             |
 * |---------------|---------------|-----------------------|------------------|
 * | UI_PCT(n)     | 父容器        | LVGL 自动重算         | 只能用于 .w/.h   |
 * | UI_FILL       | 父容器 100%   | LVGL 自动重算         | 只能用于 .w/.h   |
 * | UI_CONTENT    | 子内容        | LVGL 自动重算         | 只能用于 .w/.h   |
 * | UI_PX(n)      | 什么都不跟    | 不变                  | 1px 分隔线       |
 * | UI_DP(n)      | UI 缩放       | 需重建                | 间距、圆角、尺寸 |
 * | UI_SP(n)      | UI×文字缩放   | 需重建                | 字号相关         |
 * | UI_VW/UI_VH(n)| 视口宽/高     | 需重建                | 外壳级别的间距   |
 * | UI_RV(...)    | **容器**档位  | 需重建                | 任意             |
 * | UI_RV_VP(...) | 视口档位      | 需重建                | 外壳级别         |
 *
 * "需重建"指这些宏在**建树时**求值成绝对像素。想让它们跟着变，把那段 UI 放进
 * `UI_MATCH(UI_CQ_CLASS())`，容器跨断点时会重建。
 * 只是想显示/隐藏则用 `.show_from` / `.show_when`，那是实时的，不用重建。
 *--------------------------------------------------------------------------*/

/** 原样像素：不跟任何缩放。分隔线、1px 描边这类"就该是 1px"的东西用它 */
#define UI_PX(px)       (px)

/** 密度无关像素 */
#define UI_DP(px)       ui_dp(px)

/** 文字缩放像素 */
#define UI_SP(px)       ui_sp(px)

/** 视口宽度/高度百分比 -> 绝对像素 */
#define UI_VW(percent)  ui_vw(percent)
#define UI_VH(percent)  ui_vh(percent)

/**
 * 按**就近容器**档位取值：`UI_RV(8, 12, 16, 24)`，少写几个用最后一个补齐。
 * @note 只能写在 DSL 块里（要用到 `ui_parent`）。块外请用 `UI_RV_IN` / `UI_RV_VP`。
 */
#define UI_RV(...)             UI__RV_DISPATCH(ui_parent, __VA_ARGS__)

/** 指定参照容器 */
#define UI_RV_IN(obj, ...)     UI__RV_DISPATCH((obj), __VA_ARGS__)

/** 按视口档位取值。只有菜单栏、Dock 这类"容器就是屏幕"的外壳才该用 */
#define UI_RV_VP(...)          UI__RV_DISPATCH(NULL, __VA_ARGS__)

#define UI__RV_DISPATCH(obj, ...) \
    UI__RV_PICK(__VA_ARGS__, UI__RV4, UI__RV3, UI__RV2)(obj, __VA_ARGS__)
#define UI__RV_PICK(_1, _2, _3, _4, NAME, ...) NAME
#define UI__RV2(obj, a, b)          ui_rv_of((obj), (a), (b), (b), (b))
#define UI__RV3(obj, a, b, c)       ui_rv_of((obj), (a), (b), (c), (c))
#define UI__RV4(obj, a, b, c, d)    ui_rv_of((obj), (a), (b), (c), (d))

/** 就近容器的档位 / 宽度 subject，写在 DSL 块里 */
#define UI_CQ_CLASS()   ui_container_query_class(ui_parent)
#define UI_CQ_WIDTH()   ui_container_query_width(ui_parent)

/** 方向随容器宽度自动翻转的容器，后面跟 `{ ... }` */
#define UI_STACK(...)   UI_WITH(ui_stack_create(ui_parent, &UI_PROPS_OF(UI_StackProps, __VA_ARGS__)))

/*--------------------------------------------------------------------------
 * `.show_from` / `.show_upto` 用的档位记号
 *
 * 公共属性里 0 表示"没填"，而 UI_SIZE_XS 恰好是 0，所以这里整体 +1。
 * 写的时候不用管这件事：`.show_from = UI_MD` 就是"容器到 MD 及以上才显示"。
 *--------------------------------------------------------------------------*/
#define UI_XS   ((uint8_t)(UI_SIZE_XS + 1))
#define UI_SM   ((uint8_t)(UI_SIZE_SM + 1))
#define UI_MD   ((uint8_t)(UI_SIZE_MD + 1))
#define UI_LG   ((uint8_t)(UI_SIZE_LG + 1))

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*UI_RESPONSIVE_H*/
