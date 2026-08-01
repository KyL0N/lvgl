/**
 * @file desk_wm.h
 * @brief 虚拟窗口管理器 —— 纯逻辑，不认识任何 LVGL 控件。
 *
 * 设计上只做一件事：维护"有哪些窗口、各自多大、谁压着谁、谁是焦点"。
 * 它不创建控件、不读控件、不碰样式，因此可以脱离界面单独测试。
 * 界面那一侧（desk_wm_view.c）通过下面这组 `lv_subject_t` 观察它。
 *
 * ## 状态分两类，这是整个设计的骨架
 *
 * | | 例子 | 走哪条路 |
 * |---|---|---|
 * | **离散** | 开/关、最小化、最大化、贴边、焦点、层级 | 本文件的 subject → 声明式绑定 |
 * | **连续** | 拖拽/缩放过程中的逐帧坐标 | 由 view 直接改控件，**不经过本文件** |
 *
 * 连续操作只在结束时调一次 `desk_wm_set_frame()` 把结果 commit 回来
 * （见 `desk_wm_geom_rev`）。60fps 地往 subject 里写坐标既浪费又会和布局打架。
 *
 * ## 坐标系
 *
 * 所有矩形都是**屏幕坐标**（左上角 0,0），不是相对工作区的。窗口壳是全屏根节点的
 * 子节点，这样 view 拿到 `frame` 可以直接 `lv_obj_set_pos()`，中间不用换算。
 * 工作区只是屏幕里的一个子矩形，用来做钳制和贴边计算。
 */

#ifndef DESK_WM_H
#define DESK_WM_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/

#include "desktop_vm.h"

/*********************
 *      DEFINES
 *********************/

/** 窗口池大小。壳是预建的，所以这个值直接决定内存占用 */
#ifndef DESK_WIN_MAX
#define DESK_WIN_MAX 8
#endif

/** 窗口最小尺寸（设计稿像素，实际会过 UI_SP 缩放） */
#define DESK_WIN_MIN_W 180
#define DESK_WIN_MIN_H 120

/** 窗口被拖出屏幕时，至少要留这么多像素在工作区内 */
#define DESK_WIN_KEEP_VISIBLE 80

/** 靠近工作区边缘多少像素触发贴边 */
#define DESK_SNAP_MARGIN 12

/**
 * 工作区窄于这个宽度时，新窗口直接最大化（手机上浮动窗口没有意义）。
 * 这里比的是**真实像素**，所以不能过 `UI_SP()` —— 缩放系数本身就是屏幕宽度算出来的，
 * 再缩一次会让阈值跟着屏幕一起变小，判断永远为假。
 */
#define DESK_NARROW_W 600

/**********************
 *      TYPEDEFS
 **********************/

typedef enum {
    DESK_WIN_NORMAL = 0,
    DESK_WIN_MINIMIZED,
    DESK_WIN_MAXIMIZED,
    DESK_WIN_TILED_LEFT,
    DESK_WIN_TILED_RIGHT,
} desk_win_state_t;

/** 拖拽到边缘时的贴合目标。0 表示不贴合 */
typedef enum {
    DESK_SNAP_NONE = 0,
    DESK_SNAP_LEFT,      /**< 左半屏 */
    DESK_SNAP_RIGHT,     /**< 右半屏 */
    DESK_SNAP_TOP,       /**< 最大化 */
} desk_snap_t;

/** 全局排布模式。切换它会把所有窗口重新摆一遍 */
typedef enum {
    DESK_LAYOUT_FLOATING = 0,   /**< 自由浮动，窗口可重叠 */
    DESK_LAYOUT_SPLIT,          /**< 左右分屏 */
    DESK_LAYOUT_GRID,           /**< 四宫格 */
} desk_layout_t;

typedef struct {
    bool             used;
    desk_app_t       app;
    uint32_t         serial;    /**< 同一应用的第几个窗口，用于标题 "Weather 2" */
    lv_area_t        frame;     /**< 当前几何 */
    lv_area_t        restore;   /**< 最大化/贴边前的几何 */
    desk_win_state_t state;
    desk_win_state_t unmin;     /**< 最小化之前是什么状态，还原时回到它 */
} desk_win_t;

/**********************
 * GLOBAL VARIABLES
 **********************/

extern lv_subject_t desk_wm_focused;    /**< int: 焦点窗口 id，-1 = 无 */
extern lv_subject_t desk_wm_count;      /**< int: 打开的窗口数 */
extern lv_subject_t desk_wm_geom_rev;   /**< int: 几何版本号，任何几何/层级变化都会 +1 */
extern lv_subject_t desk_wm_snap_hint;  /**< int: desk_snap_t，拖拽时高亮哪个贴边区 */
extern lv_subject_t desk_wm_layout;     /**< int: desk_layout_t */

/**********************
 * GLOBAL PROTOTYPES
 **********************/

void desk_wm_init(void);
void desk_wm_deinit(void);

/*--------------------------------
 * 每窗口的响应式状态
 *
 * 用"每窗口一个布尔"而不是"一个列表 + UI_FOR"，原因有两个：
 *   1. UI_FOR 只监听数量，关一个开一个时数量不变，列表不会重建；
 *   2. 重建会丢掉窗口内容的状态（滚动位置、正在跑的请求）。
 * 固定壳池 + `.show_when` 两个问题都没有：最小化只是把壳藏起来，里面的滚动位置、
 * 正在跑的请求、已经填好的数据全部原样保留。
 *--------------------------------*/

/** 窗口是否存在（含最小化）。用于 Dock 的运行指示点 */
lv_subject_t * desk_wm_open_subject(int32_t id);

/** 窗口是否应当显示（存在且未最小化）。用于 `.show_when` */
lv_subject_t * desk_wm_visible_subject(int32_t id);

/** 窗口是否为焦点。用于标题栏高亮 */
lv_subject_t * desk_wm_focus_subject(int32_t id);

/** 窗口当前装的是哪个应用（int: desk_app_t）。用于 `UI_MATCH` 分发内容 */
lv_subject_t * desk_wm_app_subject(int32_t id);

/** 窗口标题（string），如 "Weather" / "Weather 2"。用于标题栏 `.bind` */
lv_subject_t * desk_wm_title_subject(int32_t id);

/**
 * 某个应用是否还有窗口开着（含最小化的）。用于 Dock 的运行指示点。
 * 这是"哪个窗口装哪个应用"的派生状态，放在这里而不是 Dock 里，
 * 是因为它属于窗口管理的事实，Dock 只是恰好第一个用到它的人。
 */
lv_subject_t * desk_wm_app_running_subject(desk_app_t app);

/** 该应用最前面的那个窗口；没有则返回 -1 */
int32_t desk_wm_top_of_app(desk_app_t app);

/*--------------------------------
 * 工作区：菜单栏与 Dock 之外的可用矩形
 *--------------------------------*/

/**
 * 设置工作区。屏幕尺寸变化时由 view 调用，所有窗口会被重新钳制回可视区 ——
 * 这是"屏幕尺寸即状态"在窗口管理里最实在的一处体现。
 */
void desk_wm_set_workarea(const lv_area_t * area);
void desk_wm_get_workarea(lv_area_t * out);

/*--------------------------------
 * 窗口命令
 *--------------------------------*/

/** @return 新窗口 id；池满返回 -1 */
int32_t desk_wm_spawn(desk_app_t app);

void desk_wm_close(int32_t id);
void desk_wm_close_all(void);

/** 置顶并设为焦点。已最小化的窗口会先恢复 */
void desk_wm_focus(int32_t id);

void desk_wm_minimize(int32_t id);

/** 最大化 <-> 还原。贴边状态下也是还原 */
void desk_wm_toggle_zoom(int32_t id);

/** 贴合到指定区域（左半/右半/最大化）。DESK_SNAP_NONE 表示还原 */
void desk_wm_apply_snap(int32_t id, desk_snap_t snap);

/** 提交几何。会做最小尺寸和可视区钳制，然后 bump geom_rev */
void desk_wm_set_frame(int32_t id, const lv_area_t * frame);

/**
 * 切换全局排布模式，并立即重排所有窗口。
 *
 * 离开 FLOATING 时会把每个"普通"窗口的几何存进 `restore`，回到 FLOATING 时再取出来，
 * 所以分屏/四宫格看一眼再切回来不会丢掉手摆的位置。
 * SPLIT 只安排最上面两个窗口，GRID 只安排最上面四个，其余保持原样。
 */
void desk_wm_set_layout(desk_layout_t layout);

/*--------------------------------
 * 查询
 *--------------------------------*/

bool               desk_wm_is_open(int32_t id);
const desk_win_t * desk_wm_get(int32_t id);
const char *       desk_wm_title(int32_t id);

/** 层级：depth 0 是最底层 */
uint32_t desk_wm_z_count(void);
int32_t  desk_wm_at_z(uint32_t depth);      /**< @return 窗口 id，越界返回 -1 */
int32_t  desk_wm_z_of(int32_t id);          /**< @return 深度，不存在返回 -1 */

/** 拖拽中的指针位置落在哪个贴边区 */
desk_snap_t desk_wm_snap_at(int32_t px, int32_t py);

/** 某个贴边区对应的目标矩形 */
void desk_wm_snap_target(desk_snap_t snap, lv_area_t * out);

/** 供 view 在拖拽过程中更新提示（不改几何，只改高亮） */
void desk_wm_set_snap_hint(desk_snap_t snap);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*DESK_WM_H*/
