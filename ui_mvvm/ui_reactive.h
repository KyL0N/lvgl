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

/** 单个 `UI_MATCH` 支持的最大分支数 */
#ifndef UI_MATCH_MAX_CASES
#define UI_MATCH_MAX_CASES 8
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

/** UI_MATCH 挂载点的参数 */
typedef struct {
    UI_COMMON_FIELDS
    void * user_data;   /**< 透传给各分支的片段函数 */
    /** 额外的重建触发源：它一变就重跑当前分支，但不参与选分支。
     *
     *  典型用途是容器查询 —— `.rebuild_when = UI_CQ_CLASS()` 让这块 UI 在
     *  **容器跨过断点**时按新档位重新建一遍，分支仍由主 subject 选。
     *  没有它的话，"按什么排"和"排多大"就只能挤进同一个 subject。 */
    lv_subject_t * rebuild_when;
} UI_MatchProps;

/**
 * UI_MATCH 的构建期上下文。由宏在栈上创建，`UI_CASE` 往里登记分支，
 * 块结束时一次性注册 Observer。使用者不需要直接接触它。
 */
typedef struct {
    lv_obj_t *     mount;
    lv_subject_t * subject;
    lv_subject_t * rebuild_when;
    void *         user_data;
    uint32_t       count;
    int32_t        values[UI_MATCH_MAX_CASES];
    ui_render_cb_t renders[UI_MATCH_MAX_CASES];
    ui_render_cb_t default_render;
    void *         impl;   /**< 内部用：给复用本结构的模块（如 UI_MODAL）存私有句柄 */
} ui_match_builder_t;

/** 计算属性的计算函数 */
typedef void (*ui_compute_cb_t)(lv_subject_t * out, lv_subject_t ** src, uint32_t src_cnt, void * user_data);

/** 常见的整数计算属性：直接拿值、直接返回值，不用碰 subject API */
typedef int32_t (*ui_compute2_int_cb_t)(int32_t a, int32_t b);
typedef int32_t (*ui_compute3_int_cb_t)(int32_t a, int32_t b, int32_t c);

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
    /** UI_COMPUTED_INT2/3 用：函数指针不能存进 void*（ISO C 不允许两者互转） */
    union {
        ui_compute2_int_cb_t f2;
        ui_compute3_int_cb_t f3;
    } int_fn;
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

/* UI_MATCH 的三个内部函数，由宏调用 */
ui_match_builder_t ui_match_begin(lv_obj_t * parent, lv_subject_t * subject, const UI_MatchProps * p);
void ui_match_case(ui_match_builder_t * b, int32_t value, ui_render_cb_t render);
void ui_match_default(ui_match_builder_t * b, ui_render_cb_t render);
void ui_match_end(ui_match_builder_t * b);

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

/** `UI_COMPUTED_INT2` / `UI_COMPUTED_INT3` 的实现，一般用宏而不直接调用 */
void ui_computed_init_int2(ui_computed_t * c, lv_subject_t * out, ui_compute2_int_cb_t fn,
                           lv_subject_t * a, lv_subject_t * b);
void ui_computed_init_int3(ui_computed_t * c, lv_subject_t * out, ui_compute3_int_cb_t fn,
                           lv_subject_t * a, lv_subject_t * b, lv_subject_t * c_src);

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
#define UI_SHOW_IF_EQ(subject, ref)  lv_obj_bind_flag_if_not_eq(ui_parent, (subject), LV_OBJ_FLAG_HIDDEN, (ref))
#define UI_SHOW_IF_NE(subject, ref)  lv_obj_bind_flag_if_eq(ui_parent, (subject), LV_OBJ_FLAG_HIDDEN, (ref))
#define UI_SHOW_IF_GT(subject, ref)  lv_obj_bind_flag_if_le(ui_parent, (subject), LV_OBJ_FLAG_HIDDEN, (ref))
#define UI_SHOW_IF_GE(subject, ref)  lv_obj_bind_flag_if_lt(ui_parent, (subject), LV_OBJ_FLAG_HIDDEN, (ref))
#define UI_SHOW_IF_LT(subject, ref)  lv_obj_bind_flag_if_ge(ui_parent, (subject), LV_OBJ_FLAG_HIDDEN, (ref))
#define UI_SHOW_IF_LE(subject, ref)  lv_obj_bind_flag_if_gt(ui_parent, (subject), LV_OBJ_FLAG_HIDDEN, (ref))
#define UI_HIDE_IF_EQ(subject, ref)  lv_obj_bind_flag_if_eq(ui_parent, (subject), LV_OBJ_FLAG_HIDDEN, (ref))

/*--------------------------------
 * 状态（state）绑定
 *--------------------------------*/
#define UI_ENABLE_IF_EQ(subject, ref) lv_obj_bind_state_if_not_eq(ui_parent, (subject), LV_STATE_DISABLED, (ref))
#define UI_DISABLE_IF_EQ(subject, ref) lv_obj_bind_state_if_eq(ui_parent, (subject), LV_STATE_DISABLED, (ref))
#define UI_STATE_IF_EQ(state, subject, ref) lv_obj_bind_state_if_eq(ui_parent, (subject), (state), (ref))
#define UI_FLAG_IF_EQ(flag, subject, ref) lv_obj_bind_flag_if_eq(ui_parent, (subject), (flag), (ref))

/*--------------------------------
 * 文本 / 样式绑定
 *--------------------------------*/
#define UI_BIND_TEXT(subject, fmt)   lv_label_bind_text(ui_parent, (subject), (fmt))
#define UI_BIND_CHECKED(subject)     lv_obj_bind_checked(ui_parent, (subject))
#define UI_BIND_STYLE(style, sel, subject, ref) lv_obj_bind_style(ui_parent, (style), (sel), (subject), (ref))

/*--------------------------------
 * v-if / v-for
 *--------------------------------*/
#define UI_IF(...)   ui_if_create(ui_parent,  &UI_PROPS_OF(UI_IfProps, __VA_ARGS__))
#define UI_FOR(...)  ui_for_create(ui_parent, &UI_PROPS_OF(UI_ForProps, __VA_ARGS__))

/*--------------------------------
 * UI_MATCH：一个状态 -> 多个分支，像 switch 一样写
 *
 *   UI_MATCH(&vm_probe_state, .grow = 1) {
 *       UI_CASE(UI_ASYNC_IDLE,    probe_idle_view)
 *       UI_CASE(UI_ASYNC_LOADING, probe_loading_view)
 *       UI_CASE(UI_ASYNC_OK,      probe_result_view)
 *       UI_DEFAULT(probe_error_view)
 *   }
 *
 * 相比写 N 个 UI_IF：只占一个挂载点、分支互斥一目了然、
 * 而且同样只在"命中的分支变了"时才重建子树。
 *--------------------------------*/
#define UI_MATCH(subject_ptr, ...)                                                  \
    for(ui_match_builder_t UI__UNIQ(_ui_mb_) =                                      \
            ui_match_begin(ui_parent, (subject_ptr),                                \
                           &UI_PROPS_OF(UI_MatchProps, __VA_ARGS__)),               \
        * ui_match_ = &UI__UNIQ(_ui_mb_);                                           \
        ui_match_ != NULL;                                                          \
        ui_match_end(ui_match_), ui_match_ = NULL)

/** 一个分支：状态等于 value 时渲染 render 片段 */
#define UI_CASE(value, render)   ui_match_case(ui_match_, (value), (render));

/** 兜底分支：所有 UI_CASE 都没命中时渲染 */
#define UI_DEFAULT(render)       ui_match_default(ui_match_, (render));

/*--------------------------------
 * watch：状态变化时执行副作用；观察者的生命周期跟随当前控件
 *--------------------------------*/
#define UI_WATCH(subject, cb, ud)    lv_subject_add_observer_obj((subject), (cb), ui_parent, (ud))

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

/**
 * 整数计算属性的简写：计算函数直接收值、直接返回值。
 *
 *   static int32_t total(int32_t qty, int32_t price) { return qty * price; }
 *   UI_COMPUTED_INT2(&h, &vm_total, total, &vm_qty, &vm_price);
 */
#define UI_COMPUTED_INT2(handle, out, fn, a, b)                                     \
    ui_computed_init_int2((handle), (out), (fn), (a), (b))
#define UI_COMPUTED_INT3(handle, out, fn, a, b, c)                                  \
    ui_computed_init_int3((handle), (out), (fn), (a), (b), (c))

/*--------------------------------
 * ViewModel 状态声明：省掉字符串 subject 的缓冲区样板
 *
 *   UI_SUBJECT_INT(vm_cpu);                    // 定义
 *   UI_SUBJECT_STRING(vm_health, 48);
 *   ...
 *   UI_SUBJECT_INT_INIT(vm_cpu, 0);            // 在 vm_init() 里初始化
 *   UI_SUBJECT_STRING_INIT(vm_health, "unknown");
 *
 * 需要在别的文件里访问时用 UI_SUBJECT_EXTERN(vm_cpu)。
 *--------------------------------*/
#define UI_SUBJECT_INT(name)            lv_subject_t name
#define UI_SUBJECT_INT_INIT(name, v)    lv_subject_init_int(&(name), (v))

#define UI_SUBJECT_STRING(name, size)                                               \
    lv_subject_t name;                                                              \
    static char name##_buf_[size];                                                  \
    static char name##_prev_buf_[size]

#define UI_SUBJECT_STRING_INIT(name, initial)                                       \
    lv_subject_init_string(&(name), name##_buf_, name##_prev_buf_,                  \
                           sizeof(name##_buf_), (initial))

#define UI_SUBJECT_EXTERN(name)         extern lv_subject_t name

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*UI_REACTIVE_H*/
