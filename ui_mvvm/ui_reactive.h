/**
 * @file ui_reactive.h
 * @brief 响应式控制指令集 —— 在 LVGL 9 Observer 之上实现前端常用的模板指令。
 *
 * | 指令              | 对应前端语义 | 行为                                            |
 * |-------------------|--------------|-------------------------------------------------|
 * | UI_SHOW_IF_EQ     | v-show       | 只切换 HIDDEN 标志，节点常驻，代价最小            |
 * | UI_IF             | v-if         | 条件分支变化时清空挂载点并重新渲染子树            |
 * | UI_FOR            | v-for        | 监听数量状态，批量渲染子项                        |
 * | UI_COMPUTED       | computed     | 监听多个源状态，自动计算派生状态                  |
 * | UI_WATCH          | watch        | 状态变化时执行副作用，生命周期跟随所在控件         |
 *
 * 性能提示：`UI_IF` 只在"分支真正切换"时才重建子树，`UI_FOR` 只在数量变化时触发。
 * 对于高频刷新的数据（例如 100 Hz 传感器），请让控件直接绑定状态（数据驱动），
 * 或使用 `UI_SHOW_IF_EQ`，不要用 `UI_IF` / `UI_FOR` 去频繁增删节点。
 */

#ifndef UI_REACTIVE_H
#define UI_REACTIVE_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/

#include "ui_declarative.h"

/*********************
 *      DEFINES
 *********************/

/** `UI_COMPUTED` 支持的最大源状态个数 */
#ifndef UI_COMPUTED_MAX_SRC
#define UI_COMPUTED_MAX_SRC 8
#endif

/**********************
 *      TYPEDEFS
 **********************/

/** 比较运算符 */
typedef enum {
    UI_CMP_EQ = 0,   /**< == （默认） */
    UI_CMP_NE,       /**< != */
    UI_CMP_GT,       /**< >  */
    UI_CMP_GE,       /**< >= */
    UI_CMP_LT,       /**< <  */
    UI_CMP_LE,       /**< <= */
} ui_cmp_t;

/** v-if 的参数 */
typedef struct {
    UI_COMMON_FIELDS
    lv_subject_t *   when;        /**< 被监听的整数状态 */
    int32_t          value;       /**< 参与比较的参考值 */
    ui_cmp_t         op;          /**< 比较方式，默认 UI_CMP_EQ */
    ui_render_cb_t   then_render; /**< 条件成立时渲染的片段 */
    ui_render_cb_t   else_render; /**< 条件不成立时渲染的片段，可为 NULL */
    void *           user_data;   /**< 透传给片段 */
} UI_IfProps;

/** v-for 的参数 */
typedef struct {
    UI_COMMON_FIELDS
    lv_subject_t *      count;       /**< 表示"列表长度"的整数状态 */
    ui_item_render_cb_t item_render; /**< 单项渲染回调 */
    void *              user_data;   /**< 透传给单项渲染回调 */
    uint32_t            max_items;   /**< 渲染上限，0 = 不限制 */
    uint8_t             incremental; /**< 1 = 只增删差量（适用于尾部追加/弹出的列表） */
} UI_ForProps;

/** 计算属性的计算函数 */
typedef void (*ui_compute_cb_t)(lv_subject_t * out, lv_subject_t ** src, uint32_t src_cnt, void * user_data);

/**
 * 计算属性的句柄。由调用方持有（通常是 ViewModel 里的静态变量），
 * 因此不需要任何动态内存。
 *
 * 实现上直接给每个源状态挂一个 Observer，而不是用 `lv_subject_init_group()`：
 * group subject 会在各源状态上注册指向自己的内部 Observer，而这些内部 Observer
 * 无法通过公开 API 摘除，`ui_computed_deinit()` 就没法真正解除订阅。
 */
typedef struct {
    lv_subject_t *   src[UI_COMPUTED_MAX_SRC];       /**< 源状态 */
    lv_observer_t *  observer[UI_COMPUTED_MAX_SRC];  /**< 对应的订阅句柄 */
    uint32_t         src_cnt;
    lv_subject_t *   out;
    ui_compute_cb_t  cb;
    void *           user_data;
    uint8_t          initializing;              /**< 订阅期间屏蔽回调，见 ui_computed_init() */
} ui_computed_t;

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/** 创建 v-if 挂载点，返回挂载点控件 */
lv_obj_t * ui_if_create(lv_obj_t * parent, const UI_IfProps * p);

/** 创建 v-for 挂载点，返回挂载点控件 */
lv_obj_t * ui_for_create(lv_obj_t * parent, const UI_ForProps * p);

/** 强制重建某个 v-for 挂载点的全部子项（数据内容变了但长度没变时使用） */
void ui_for_refresh(lv_obj_t * mount);

/**
 * 初始化一个计算属性。
 * @param c        调用方持有的句柄（静态或全局变量）
 * @param out      派生状态，由 cb 负责写入
 * @param cb       计算函数，在任一源状态变化时被调用（注册时也会立即调用一次）
 * @param user_data 透传给 cb
 * @param src_cnt  源状态个数，最多 UI_COMPUTED_MAX_SRC
 * @param ...      src_cnt 个 `lv_subject_t *`
 */
void ui_computed_init(ui_computed_t * c, lv_subject_t * out, ui_compute_cb_t cb, void * user_data,
                      uint32_t src_cnt, ...);

/** 解除计算属性的订阅 */
void ui_computed_deinit(ui_computed_t * c);

/** 从计算函数里读取第 idx 个源状态的整数值 */
int32_t ui_src_int(lv_subject_t ** src, uint32_t idx);

/** 从计算函数里读取第 idx 个源状态的字符串值 */
const char * ui_src_string(lv_subject_t ** src, uint32_t idx);

/**********************
 *      MACROS
 **********************/

/*--------------------------------
 * v-show：只切换显示/隐藏，不销毁节点
 *--------------------------------*/
#define UI_SHOW_IF_EQ(subject, ref)  lv_obj_bind_flag_if_not_eq(_cont, (subject), LV_OBJ_FLAG_HIDDEN, (ref))
#define UI_SHOW_IF_NE(subject, ref)  lv_obj_bind_flag_if_eq(_cont, (subject), LV_OBJ_FLAG_HIDDEN, (ref))
#define UI_SHOW_IF_GT(subject, ref)  lv_obj_bind_flag_if_le(_cont, (subject), LV_OBJ_FLAG_HIDDEN, (ref))
#define UI_SHOW_IF_GE(subject, ref)  lv_obj_bind_flag_if_lt(_cont, (subject), LV_OBJ_FLAG_HIDDEN, (ref))
#define UI_SHOW_IF_LT(subject, ref)  lv_obj_bind_flag_if_ge(_cont, (subject), LV_OBJ_FLAG_HIDDEN, (ref))
#define UI_SHOW_IF_LE(subject, ref)  lv_obj_bind_flag_if_gt(_cont, (subject), LV_OBJ_FLAG_HIDDEN, (ref))
#define UI_HIDE_IF_EQ(subject, ref)  lv_obj_bind_flag_if_eq(_cont, (subject), LV_OBJ_FLAG_HIDDEN, (ref))

/*--------------------------------
 * 状态（state）绑定
 *--------------------------------*/
#define UI_ENABLE_IF_EQ(subject, ref) lv_obj_bind_state_if_not_eq(_cont, (subject), LV_STATE_DISABLED, (ref))
#define UI_DISABLE_IF_EQ(subject, ref) lv_obj_bind_state_if_eq(_cont, (subject), LV_STATE_DISABLED, (ref))
#define UI_STATE_IF_EQ(state, subject, ref) lv_obj_bind_state_if_eq(_cont, (subject), (state), (ref))
#define UI_FLAG_IF_EQ(flag, subject, ref) lv_obj_bind_flag_if_eq(_cont, (subject), (flag), (ref))

/*--------------------------------
 * 文本 / 样式绑定
 *--------------------------------*/
#define UI_BIND_TEXT(subject, fmt)   lv_label_bind_text(_cont, (subject), (fmt))
#define UI_BIND_CHECKED(subject)     lv_obj_bind_checked(_cont, (subject))
#define UI_BIND_STYLE(style, sel, subject, ref) lv_obj_bind_style(_cont, (style), (sel), (subject), (ref))

/*--------------------------------
 * v-if / v-for
 *--------------------------------*/
#define UI_IF(...)   ui_if_create(_cont,  &UI_PROPS_OF(UI_IfProps, __VA_ARGS__))
#define UI_FOR(...)  ui_for_create(_cont, &UI_PROPS_OF(UI_ForProps, __VA_ARGS__))

/*--------------------------------
 * watch：状态变化时执行副作用；观察者的生命周期跟随当前控件
 *--------------------------------*/
#define UI_WATCH(subject, cb, ud)    lv_subject_add_observer_obj((subject), (cb), _cont, (ud))

/*--------------------------------
 * computed：可变参数写法，源状态个数自动推导
 *   UI_COMPUTED(&total_c, &total, calc_total, &qty, &price);
 *--------------------------------*/
/* 计数上限要明显大于 UI_COMPUTED_MAX_SRC：万一传超了，
 * ui_computed_init() 才能拿到真实数量并给出告警，而不是把某个指针值当成个数 */
#define UI__NARG(...) UI__NARG_(__VA_ARGS__, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1)
#define UI__NARG_(_1, _2, _3, _4, _5, _6, _7, _8, _9, _10, _11, _12, _13, _14, _15, _16, N, ...) N

#define UI_COMPUTED(handle, out, cb, ...)                                       \
    ui_computed_init((handle), (out), (cb), NULL, UI__NARG(__VA_ARGS__), __VA_ARGS__)

#define UI_COMPUTED_UD(handle, out, cb, ud, ...)                                \
    ui_computed_init((handle), (out), (cb), (ud), UI__NARG(__VA_ARGS__), __VA_ARGS__)

/** 与规格书中的命名保持一致的别名 */
#define UI_COMPUTED_2(handle, out, cb, a, b)     ui_computed_init((handle), (out), (cb), NULL, 2, (a), (b))
#define UI_COMPUTED_3(handle, out, cb, a, b, c)  ui_computed_init((handle), (out), (cb), NULL, 3, (a), (b), (c))

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*UI_REACTIVE_H*/
