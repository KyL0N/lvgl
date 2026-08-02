/**
 * @file ui_declarative.h
 * @brief 声明式 UI DSL —— 用层级嵌套的宏描述 LVGL 控件树。
 *
 * 设计要点
 * --------
 * 1. 每个容器宏打开一个 C 语言块作用域，并在其中声明一个新的 `ui_parent` 变量指向
 *    刚创建的容器。内层宏在展开时自然引用到"当前作用域"的 `ui_parent`，从而得到
 *    隐式父指针，缩进即 UI 树。
 * 2. 实现只依赖 C99 的三个特性：for 语句内声明变量、复合字面量、指定初始化器。
 *    并不需要 GCC 的语句块表达式 `({...})`（仅可选的 `UI_NEW()` 需要），
 *    因此 GCC / Clang / ARMCC(AC6) / IAR / MSVC(/Zc:preprocessor) 均可使用。
 * 3. 零运行时开销：宏在编译期展开为普通的 `lv_obj_create()` + `lv_obj_set_*()`
 *    调用，没有解释器、没有额外的动态内存、没有父指针栈。
 *
 * 用法
 * ----
 * @code
 * UI_SCREEN(lv_screen_active()) {
 *     UI_VBOX(.pad = 16, .gap = 8, .w = UI_FILL, .h = UI_FILL) {
 *         UI_LABEL(.text = "标题", .font = &lv_font_montserrat_14);
 *         UI_HBOX(.gap = 8) {
 *             UI_LABEL(.bind = &temp_subject, .fmt = "%d °C");
 *             UI_BUTTON(.text = "刷新", .on_click = on_refresh);
 *         }
 *     }
 * }
 * @endcode
 */

#ifndef UI_DECLARATIVE_H
#define UI_DECLARATIVE_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/

#include "lvgl.h"

#include <stdint.h>
#include <stddef.h>

/*********************
 *      DEFINES
 *********************/

/**
 * 嵌套的容器宏会在内层块作用域重新声明 `ui_parent`，这会触发 `-Wshadow`。
 * 变量遮蔽是本 DSL 的实现基础（正是它带来了隐式父指针），因此默认在包含本头文件
 * 的翻译单元里关闭该告警。若希望保留告警，请在包含前 `#define UI_KEEP_SHADOW_WARNING 1`。
 */
#if !defined(UI_KEEP_SHADOW_WARNING) && (defined(__GNUC__) || defined(__clang__))
#pragma GCC diagnostic ignored "-Wshadow"
#endif

#if defined(__GNUC__) || defined(__clang__)
#define UI_MAYBE_UNUSED __attribute__((unused))
#else
#define UI_MAYBE_UNUSED
#endif

/** 尺寸助记符 */
#define UI_FILL             lv_pct(100)
#define UI_PCT(x)           lv_pct(x)
#define UI_CONTENT          LV_SIZE_CONTENT

/**
 * 数值属性的"显式 0"。
 * 属性结构体由指定初始化器构造，未填写的成员为 0，因此 0 被解释为"不设置，沿用主题
 * 默认值"。当确实需要把某个属性强制设为 0（例如去掉主题自带的内边距）时使用 UI_ZERO。
 */
#define UI_ZERO             INT32_MIN

/**
 * 颜色属性。0 表示"未设置"，高 8 位是不透明度，因此 UI_RGB(0x000000)（纯黑）
 * 也能与"未设置"区分开。
 */
typedef uint32_t ui_color_t;
#define UI_RGB(hex)         ((ui_color_t)(0xFF000000u | (uint32_t)(hex)))
#define UI_ARGB(opa, hex)   ((ui_color_t)(((uint32_t)(opa) << 24) | (uint32_t)(hex)))

#define UI_WHITE            UI_RGB(0xFFFFFF)
#define UI_BLACK            UI_RGB(0x000000)

/** 拆出 LVGL 要的颜色与不透明度。逃生舱（`.init` 回调、自定义控件）里会用到 */
static inline lv_color_t ui_color(ui_color_t c)
{
    return lv_color_hex((uint32_t)c & 0x00FFFFFFu);
}

static inline lv_opa_t ui_color_opa(ui_color_t c)
{
    return (lv_opa_t)((uint32_t)c >> 24);
}

/** 该颜色属性有没有被显式设置过 */
static inline bool ui_color_is_set(ui_color_t c)
{
    return ui_color_opa(c) != 0;
}

/**********************
 *      TYPEDEFS
 **********************/

/** 控件创建后的回调，用于 DSL 未覆盖的少数属性（逃生舱） */
typedef void (*ui_init_cb_t)(lv_obj_t * obj, void * user_data);

/**
 * 所有控件与容器共有的属性。
 * 通过宏内联进每个 `UI_XxxProps` 结构体，使调用点保持"扁平"的指定初始化器写法。
 */
#define UI_COMMON_FIELDS                                                                   \
    uint8_t             ui_reserved_; /**< 占位成员，见 UI_PROPS_OF()，不要赋值 */            \
    int32_t             w;            /**< 宽；0=默认，可用 UI_FILL / UI_PCT / UI_CONTENT */ \
    int32_t             h;            /**< 高 */                                           \
    int32_t             x;            /**< 相对父容器的 x 偏移 */                            \
    int32_t             y;            /**< 相对父容器的 y 偏移 */                            \
    lv_align_t          align;        /**< 在父容器内的对齐方式 */                           \
    uint8_t             grow;         /**< flex 伸展因子 */                                 \
    int32_t             pad;          /**< 四周内边距；UI_ZERO 表示强制为 0 */                \
    /** 分轴内边距，写在 `.pad` 之后生效，所以可以 `.pad = 12, .pad_y = UI_ZERO`。            \
     *  固定高度的横条（菜单栏、标题栏）尤其需要：四周都留 12 的话，                          \
     *  28px 高的条只剩 4px 放内容，文字会溢出。 */                                          \
    int32_t             pad_x;        /**< 左右内边距 */                                     \
    int32_t             pad_y;        /**< 上下内边距 */                                     \
    int32_t             gap;          /**< flex 子项间距（行+列） */                         \
    int32_t             radius;       /**< 圆角 */                                          \
    int32_t             border_w;     /**< 边框宽度 */                                       \
    ui_color_t          bg;           /**< 背景色，用 UI_RGB()/UI_ARGB() 构造 */             \
    ui_color_t          border;       /**< 边框色 */                                         \
    ui_color_t          text_color;   /**< 文字色 */                                         \
    const lv_font_t *   font;         /**< 字体 */                                           \
    const lv_style_t *  style;        /**< 追加的样式 */                                     \
    uint8_t             hidden;       /**< 初始隐藏 */                                       \
    uint8_t             transparent;  /**< 强制背景全透明（bg_opa = 0） */                    \
    uint8_t             clickable;    /**< 强制可点击 */                                      \
    uint8_t             no_scroll;    /**< 禁止滚动 */                                        \
    /* --- 显示 / 可用性，按需要选一种写法 --- */                                            \
    lv_subject_t *      show_when;    /**< v-show：状态非 0 时显示（最常用） */                \
    lv_subject_t *      hide_when;    /**< v-show：状态非 0 时隐藏 */                         \
    lv_subject_t *      disable_when; /**< 状态非 0 时置 DISABLED */                          \
    /** 需要和具体值比较时用这一对。                                                          \
     *  注意 show_if_eq 不填就是 0，即"状态为 0 时才显示"；                                    \
     *  只是想表达"为真时显示"请用 .show_when。 */                                             \
    lv_subject_t *      show_if;                                                           \
    int32_t             show_if_eq;                                                        \
    lv_subject_t *      enable_if;    /**< 等于 enable_if_eq 时可用，否则 DISABLED */          \
    int32_t             enable_if_eq;                                                      \
    lv_subject_t *      disable_if;   /**< 等于 disable_if_eq 时 DISABLED */                  \
    int32_t             disable_if_eq;                                                     \
    /** 条件样式：状态满足时额外套上 `.style_on`。                                            \
     *  用来表达"聚焦的窗口更亮""选中的色板带个环"这类**由状态决定的外观**。                   \
     *  和 `.show_when` 一样分两种写法：`.style_when` 判非 0，                                 \
     *  `.style_if` + `.style_if_eq` 判具体值。                                              \
     *  @note 实现上占用 `LV_STATE_USER_1`，同一控件别再自己用这个状态位。 */                  \
    const lv_style_t *  style_on;                                                          \
    lv_subject_t *      style_when;                                                        \
    lv_subject_t *      style_if;                                                          \
    int32_t             style_if_eq;                                                       \
    /* --- 容器查询（见 ui_responsive.h） --- */                                            \
    /** 1 = 让这个容器成为**容器查询上下文**：它的子孙用 `UI_RV()` / `UI_CQ_CLASS()` /       \
     *  `.show_from` 时，参照的是这个盒子有多宽，而不是屏幕有多宽。                          \
     *  @note 宽度必须是确定的（不能是 `UI_CONTENT`），否则就是循环依赖。 */                  \
    uint8_t             query;                                                             \
    /** 就近容器达到该档位及以上才显示，写 `UI_XS`/`UI_SM`/`UI_MD`/`UI_LG`。                 \
     *  实时生效，不需要重建。0 = 不限制。 */                                                \
    uint8_t             show_from;                                                         \
    /** 就近容器在该档位及以下才显示。0 = 不限制 */                                          \
    uint8_t             show_upto;                                                         \
    lv_obj_t **         ref;          /**< 逃生舱：把句柄写回给调用方 */                       \
    ui_init_cb_t        init;         /**< 创建后回调 */                                      \
    void *              init_ud;

/** 公共属性的独立结构体，供 ui_apply_common() 使用 */
typedef struct {
    UI_COMMON_FIELDS
} UI_Common;

/** 从任意 `UI_XxxProps *` 中提取公共属性 */
#define UI_COMMON_OF(p) ((UI_Common) {                          \
        .w = (p)->w, .h = (p)->h, .x = (p)->x, .y = (p)->y,     \
        .align = (p)->align, .grow = (p)->grow,                 \
        .pad = (p)->pad, .gap = (p)->gap,                       \
        .radius = (p)->radius, .border_w = (p)->border_w,       \
        .bg = (p)->bg, .border = (p)->border,                   \
        .text_color = (p)->text_color, .font = (p)->font,       \
        .style = (p)->style, .hidden = (p)->hidden,             \
        .pad_x = (p)->pad_x, .pad_y = (p)->pad_y,               \
        .transparent = (p)->transparent,                        \
        .clickable = (p)->clickable, .no_scroll = (p)->no_scroll, \
        .show_when = (p)->show_when, .hide_when = (p)->hide_when,   \
        .disable_when = (p)->disable_when,                      \
        .show_if = (p)->show_if, .show_if_eq = (p)->show_if_eq, \
        .enable_if = (p)->enable_if, .enable_if_eq = (p)->enable_if_eq, \
        .disable_if = (p)->disable_if, .disable_if_eq = (p)->disable_if_eq, \
        .style_on = (p)->style_on, .style_when = (p)->style_when,   \
        .style_if = (p)->style_if, .style_if_eq = (p)->style_if_eq, \
        .query = (p)->query,                                    \
        .show_from = (p)->show_from, .show_upto = (p)->show_upto, \
        .ref = (p)->ref, .init = (p)->init, .init_ud = (p)->init_ud })

/** 容器（Flex / 自由定位）属性 */
typedef struct {
    UI_COMMON_FIELDS
    lv_flex_align_t main_align;   /**< 主轴对齐 */
    lv_flex_align_t cross_align;  /**< 交叉轴对齐 */
    lv_flex_align_t track_align;  /**< 多行/多列时的整体对齐 */
    uint8_t         wrap;         /**< flex 换行 */
    uint8_t         scrollable;   /**< 允许滚动（默认容器不滚动） */
    lv_dir_t        scroll_dir;   /**< 滚动方向，0 表示按布局自动选择 */
} UI_ContainerProps;

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/** 把公共属性应用到已创建的控件上 */
void ui_apply_common(lv_obj_t * obj, const UI_Common * c);

/** 创建一个"裸"容器（无布局，自由定位） */
lv_obj_t * ui_box_create(lv_obj_t * parent, const UI_ContainerProps * p);

/** 创建垂直 Flex 容器 */
lv_obj_t * ui_vbox_create(lv_obj_t * parent, const UI_ContainerProps * p);

/** 创建水平 Flex 容器 */
lv_obj_t * ui_hbox_create(lv_obj_t * parent, const UI_ContainerProps * p);

/**
 * 让 obj 复用 parent 的布局设置（flex flow / 间距）。
 * `UI_IF` / `UI_FOR` 的挂载点用它来做到"视觉上透明"。
 */
void ui_inherit_layout(lv_obj_t * obj, lv_obj_t * parent);

/** 去掉容器默认的背景、边框与内边距，使其在视觉上不可见 */
void ui_make_transparent(lv_obj_t * obj);

/**********************
 *      MACROS
 **********************/

#define UI__CAT2(a, b)      a##b
#define UI__CAT(a, b)       UI__CAT2(a, b)
/** 生成一个按行号唯一的局部变量名，避免除 `ui_parent` 之外的变量遮蔽 */
#define UI__UNIQ(name)      UI__CAT(name, __LINE__)

/**
 * 构造属性复合字面量。
 *
 * 初始化列表里先给占位成员 `ui_reserved_` 赋值，是为了让 `UI_VBOX()`
 * 这种一个属性都不传的写法也合法 —— ISO C 不允许空的 `{}` 初始化列表。
 * 用占位成员（而不是位置初始化 `{0, ...}`）可以避免与用户的第一个属性撞车，
 * 也就不会触发 `-Woverride-init` 告警。
 */
#define UI_PROPS_OF(T, ...) (T) {                                                   \
        .ui_reserved_ = 0, __VA_ARGS__ }

/**
 * DSL 的核心原语：进入一个块作用域，把 `ui_parent` 绑定到 `create_expr` 的结果。
 *
 * `create_expr` 在 `UI__UNIQ(_ui_self_)` 的初始化式中求值，此时新的 `ui_parent`
 * 尚未声明（C99 6.2.1p7：标识符的作用域始于其声明符结束之后），因此其中的
 * `ui_parent` 仍然指向外层容器 —— 这正是隐式父指针的来源。
 *
 * @warning 容器宏底层是一个 `for`，所以在 DSL 块里写 `break` / `continue`
 *          只会跳出这个块，**不会**作用到外层的真实循环上：
 *
 *              for(int i = 0; i < n; i++) {
 *                  UI_VBOX() {
 *                      if(done) break;      // 只结束了 UI_VBOX 块，外层 for 继续
 *                  }
 *              }
 *
 *          需要跳出外层循环时，把条件提到 DSL 块外面，或者用 `goto`。
 *          `return` 不受影响，可以正常从函数返回。
 */
#define UI_WITH(create_expr)                                                        \
    for(lv_obj_t * UI__UNIQ(_ui_self_) = (create_expr),                             \
        * ui_parent = UI__UNIQ(_ui_self_);                                              \
        ui_parent != NULL;                                                              \
        ui_parent = NULL)

/** 以某个已存在的控件作为根，开始一棵声明式 UI 树 */
#define UI_SCREEN(scr)      UI_WITH((lv_obj_t *)(scr))
#define UI_MOUNT(parent)    UI_WITH((lv_obj_t *)(parent))

/** 容器 */
#define UI_BOX(...)         UI_WITH(ui_box_create(ui_parent, &UI_PROPS_OF(UI_ContainerProps, __VA_ARGS__)))
#define UI_VBOX(...)        UI_WITH(ui_vbox_create(ui_parent, &UI_PROPS_OF(UI_ContainerProps, __VA_ARGS__)))
#define UI_HBOX(...)        UI_WITH(ui_hbox_create(ui_parent, &UI_PROPS_OF(UI_ContainerProps, __VA_ARGS__)))

/** 当前作用域内的控件句柄（逃生舱，尽量少用） */
#define UI_SELF             ui_parent

/** 把当前控件句柄保存到变量（逃生舱） */
#define UI_KEEP(var)        do { (var) = ui_parent; } while(0)

#if defined(__GNUC__) || defined(__clang__)
/**
 * 可选：语句块表达式形式，直接返回控件句柄。
 * 依赖 GCC/Clang 扩展 `({ ... })`，仅在需要"表达式值"时使用。
 */
#define UI_NEW(create_expr, body) ({                                                \
        lv_obj_t * UI__UNIQ(_ui_new_) = (create_expr);                              \
        UI_MOUNT(UI__UNIQ(_ui_new_)) body;                                          \
        UI__UNIQ(_ui_new_);                                                         \
    })
#endif

/*--------------------------------------------------------------------------
 * 组件模型：像 JSX 一样声明与调用可复用组件
 *
 *   UI_PROPS(StatCard) {
 *       const char * title;
 *       lv_subject_t * value;
 *   };
 *   UI_COMPONENT(StatCard) {
 *       UI_VBOX(.pad = 8) {
 *           UI_LABEL(.text = props.title);
 *           UI_LABEL(.subject = props.value, .fmt = "%d");
 *       }
 *   }
 *
 *   // 调用点（父容器由 ui_parent 隐式传入）
 *   UI_USE(StatCard, .title = "CPU", .value = &cpu_subject);
 *--------------------------------------------------------------------------*/

/** 声明组件的属性结构体：`UI_PROPS(Name) { ... };` */
#define UI_PROPS(NAME)                                                              \
    typedef struct NAME##_props NAME##_props_t;                                     \
    struct NAME##_props

/**
 * 定义/声明组件函数。函数内可直接使用 `ui_parent` 与 `props`。
 * 文件内私有的组件写成 `static UI_COMPONENT(Name) { ... }`。
 */
#define UI_COMPONENT(NAME)                                                          \
    void NAME(lv_obj_t * ui_parent, NAME##_props_t props)

/**
 * 在 DSL 中调用组件。
 * @note 属性结构体由使用者自己定义，没有 `ui_reserved_` 占位成员，
 *       因此至少要传一个属性；不需要任何属性的子树请用 `UI_FRAGMENT`。
 */
#define UI_USE(NAME, ...)                                                           \
    NAME(ui_parent, (NAME##_props_t) {                                                  \
        __VA_ARGS__ })

/**
 * 片段（fragment）：一段可以被 `UI_IF` / 路由等按需重建的子树。
 * 函数内可直接使用 `ui_parent`，并通过 `ui_ctx` 拿到用户上下文。
 * 文件内私有的片段写成 `static UI_FRAGMENT(name) { ... }`。
 */
typedef void (*ui_render_cb_t)(lv_obj_t * parent, void * user_data);

#define UI_FRAGMENT(NAME)                                                           \
    void NAME(lv_obj_t * ui_parent, void * ui_ctx UI_MAYBE_UNUSED)

/** 列表项渲染函数，配合 `UI_FOR` 使用。可用 `index` 取当前下标 */
typedef void (*ui_item_render_cb_t)(lv_obj_t * parent, uint32_t index, void * user_data);

#define UI_ITEM(NAME)                                                               \
    void NAME(lv_obj_t * ui_parent, uint32_t index UI_MAYBE_UNUSED, void * ui_ctx UI_MAYBE_UNUSED)

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*UI_DECLARATIVE_H*/
