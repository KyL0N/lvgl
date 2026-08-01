/**
 * @file ui_widgets.h
 * @brief 基于 C99 指定初始化器的控件/组件模型。
 *
 * 每个控件都有一个 `UI_XxxProps` 结构体；调用宏用复合字面量把参数打包传入，
 * 效果类似 JSX 的 attribute：
 *
 * @code
 * UI_LABEL(.text = "Hello", .color = UI_RGB(0x8AB4F8), .font = &lv_font_montserrat_14);
 * UI_BUTTON(.text = "开始", .on_click = start_cb, .grow = 1);
 * UI_SLIDER(.bind = &volume, .min = 0, .max = 100, .w = UI_FILL);
 * @endcode
 *
 * 未填写的字段会被自动零初始化，各创建函数按"0 = 使用默认值"来解释，
 * 因此不需要为每个控件维护一份可选参数表。
 *
 * 统一规则：`.bind` 永远表示"这个控件显示的值来自哪个状态"。绑定之后由数据驱动刷新，
 * 业务代码不需要再持有控件句柄、也不需要手动 `lv_label_set_text()`。
 */

#ifndef UI_WIDGETS_H
#define UI_WIDGETS_H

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

/** 文本标签 */
typedef struct {
    UI_COMMON_FIELDS
    const char *      text;        /**< 静态文本 */
    lv_subject_t *    bind;        /**< 绑定的状态；非空时文本由状态驱动，覆盖 .text */
    const char *      fmt;         /**< 配合 .bind 的格式串，NULL 时按类型自动选择 */
    ui_color_t        color;       /**< 文本颜色（等价于 text_color） */
    lv_label_long_mode_t long_mode;
    lv_text_align_t   text_align;
} UI_LabelProps;

/** 按钮。可以直接携带"点击后要做什么"，从而省掉大部分事件回调 */
typedef struct {
    UI_COMMON_FIELDS
    const char *      text;
    lv_subject_t *    bind;          /**< 按钮文字由状态驱动 */
    const char *      fmt;
    lv_event_cb_t     on_click;
    void *            user_data;
    uint8_t           checkable;
    lv_subject_t *    checked;       /**< 双向绑定 checked 状态 */
    lv_subject_t *    click_toggle;  /**< 点击时把该 int 状态在 0/1 之间翻转 */
    lv_subject_t *    click_set;     /**< 点击时把该 int 状态设为 click_value */
    int32_t           click_value;
    lv_subject_t *    click_inc;     /**< 点击时给该 int 状态加上 click_step */
    int32_t           click_step;
} UI_ButtonProps;

/** 滑杆 */
typedef struct {
    UI_COMMON_FIELDS
    lv_subject_t *    bind;      /**< 双向绑定：拖动写状态，状态变化也会回来 */
    int32_t           min;
    int32_t           max;       /**< 0 表示沿用 LVGL 默认的 0..100 */
    lv_slider_mode_t  mode;
} UI_SliderProps;

/** 进度条 */
typedef struct {
    UI_COMMON_FIELDS
    lv_subject_t *    bind;
    int32_t           min;
    int32_t           max;
    uint8_t           animate;
    ui_color_t        indicator; /**< 指示器颜色 */
} UI_BarProps;

/** 开关 */
typedef struct {
    UI_COMMON_FIELDS
    lv_subject_t *    bind;      /**< 双向绑定 checked 状态 */
} UI_SwitchProps;

/** 复选框 */
typedef struct {
    UI_COMMON_FIELDS
    const char *      text;
    lv_subject_t *    bind;
} UI_CheckboxProps;

/** 圆弧 */
typedef struct {
    UI_COMMON_FIELDS
    lv_subject_t *    bind;
    int32_t           min;
    int32_t           max;
    lv_arc_mode_t     mode;
    ui_color_t        indicator;
} UI_ArcProps;

/** 下拉框 / 滚轮 */
typedef struct {
    UI_COMMON_FIELDS
    const char *      options;   /**< "A\nB\nC" */
    lv_subject_t *    bind;      /**< 双向绑定选中项索引 */
} UI_DropdownProps;

typedef UI_DropdownProps UI_RollerProps;

/** 图片 */
typedef struct {
    UI_COMMON_FIELDS
    const void *      src;
    lv_subject_t *    bind;      /**< 指针型状态，值即图片源 */
} UI_ImageProps;

/** 加载动画 */
typedef struct {
    UI_COMMON_FIELDS
    uint32_t          period;    /**< 动画周期 ms，0 = 1000 */
    uint32_t          arc_length;/**< 圆弧角度，0 = 60 */
} UI_SpinnerProps;

/** 文本输入框 */
typedef struct {
    UI_COMMON_FIELDS
    const char *      text;
    const char *      placeholder;
    lv_subject_t *    bind;         /**< 字符串状态，输入时回写、状态变化时刷新 */
    uint8_t           one_line;
    uint8_t           password;
    uint32_t          max_length;
} UI_TextareaProps;

/** 弹性空白，用于把 flex 子项推到两端 */
typedef struct {
    UI_COMMON_FIELDS
    int32_t           size;      /**< 固定尺寸；为 0 且 grow 也为 0 时默认 grow = 1 */
} UI_SpacerProps;

/*--------------------------------
 * 组合型组件（容器）
 *--------------------------------*/

/** 卡片：标题 + 内容区。内容区就是 `UI_CARD(){ ... }` 块里的 `ui_parent` */
typedef struct {
    UI_COMMON_FIELDS
    const char *      title;
    lv_subject_t *    bind;        /**< 标题由状态驱动 */
    const char *      fmt;
    ui_color_t        title_color;
    const lv_font_t * title_font;
} UI_CardProps;

/** 标题栏：左侧返回按钮 + 标题 + 右侧插槽（块内容渲染到右侧） */
typedef struct {
    UI_COMMON_FIELDS
    const char *      title;
    lv_subject_t *    bind;        /**< 标题由状态驱动 */
    const char *      fmt;
    const char *      back_text;   /**< NULL 表示不显示返回按钮 */
    lv_event_cb_t     on_back;
    void *            user_data;
} UI_TitleBarProps;

/**
 * 按钮矩阵。一个控件画一整片按钮，日历、键盘、分段控件都靠它。
 * `.map` 是 LVGL 那套 NULL 结尾的字符串表，`"\n"` 换行。
 */
typedef struct {
    UI_COMMON_FIELDS
    const char * const * map;      /**< NULL 结尾；内容需在控件存续期间有效 */
    lv_event_cb_t     on_click;    /**< 用 lv_buttonmatrix_get_selected_button() 取下标 */
    void *            user_data;
    uint8_t           one_checked; /**< 同时只有一个按钮处于选中态 */
    /** int 状态：哪个下标处于选中态，负数表示都不选。让"选中"成为状态的函数 */
    lv_subject_t *    checked;
} UI_ButtonMatrixProps;

/** 列表行：左侧文字 + 右侧值（值可绑定状态） */
typedef struct {
    UI_COMMON_FIELDS
    const char *      label;
    const char *      value;
    lv_subject_t *    bind;        /**< 右侧的值由状态驱动 */
    const char *      fmt;
    ui_color_t        value_color;
    /** 右侧值的共享样式。要跟着主题换色就用它，`.value_color` 是写死的快照 */
    const lv_style_t * value_style;
    lv_event_cb_t     on_click;
    void *            user_data;
} UI_RowProps;

/**********************
 * GLOBAL PROTOTYPES
 **********************/

lv_obj_t * ui_label_create(lv_obj_t * parent, const UI_LabelProps * p);
lv_obj_t * ui_button_create(lv_obj_t * parent, const UI_ButtonProps * p);
lv_obj_t * ui_slider_create(lv_obj_t * parent, const UI_SliderProps * p);
lv_obj_t * ui_bar_create(lv_obj_t * parent, const UI_BarProps * p);
lv_obj_t * ui_switch_create(lv_obj_t * parent, const UI_SwitchProps * p);
lv_obj_t * ui_checkbox_create(lv_obj_t * parent, const UI_CheckboxProps * p);
lv_obj_t * ui_arc_create(lv_obj_t * parent, const UI_ArcProps * p);
lv_obj_t * ui_dropdown_create(lv_obj_t * parent, const UI_DropdownProps * p);
lv_obj_t * ui_roller_create(lv_obj_t * parent, const UI_RollerProps * p);
lv_obj_t * ui_buttonmatrix_create(lv_obj_t * parent, const UI_ButtonMatrixProps * p);
lv_obj_t * ui_image_create(lv_obj_t * parent, const UI_ImageProps * p);
lv_obj_t * ui_spinner_create(lv_obj_t * parent, const UI_SpinnerProps * p);
lv_obj_t * ui_textarea_create(lv_obj_t * parent, const UI_TextareaProps * p);
lv_obj_t * ui_spacer_create(lv_obj_t * parent, const UI_SpacerProps * p);

lv_obj_t * ui_card_create(lv_obj_t * parent, const UI_CardProps * p);
lv_obj_t * ui_titlebar_create(lv_obj_t * parent, const UI_TitleBarProps * p);
lv_obj_t * ui_row_create(lv_obj_t * parent, const UI_RowProps * p);

/**********************
 *      MACROS
 **********************/

/*--------------------------------------------------------------------------
 * 自定义控件模板
 *
 * 把一个 LVGL 控件（或一组控件的组合）接入 DSL 需要三样东西：属性结构体、
 * 创建函数、调用宏。下面四个宏把这三样的样板代码压到最少，
 * 而且完全在使用者自己的文件里完成 —— 不需要改本层的任何代码。
 *
 *   // 1. 属性：公共属性自动带上，额外字段用可变参数写（分号分隔，可以有逗号）
 *   UI_WIDGET_PROPS(Gauge,
 *       lv_subject_t * subject;
 *       int32_t        min, max;
 *       ui_color_t     indicator;
 *   );
 *
 *   // 2. 创建函数：函数体里可用 `ui_parent`（父容器）和 `props`
 *   static UI_WIDGET_CREATE(Gauge)
 *   {
 *       lv_obj_t * obj = lv_arc_create(ui_parent);
 *       lv_arc_set_range(obj, props->min, props->max ? props->max : 100);
 *       if(props->bind) lv_arc_bind_value(obj, props->bind);
 *       UI_WIDGET_RETURN(obj);          // 套用公共属性并返回
 *   }
 *
 * 因为父容器就叫 `ui_parent`，创建函数里可以直接用 DSL 宏搭结构，
 * 不必退回到裸的 lv_obj_create()。
 *
 *   // 3. 调用宏：之后就能像内建控件一样用
 *   #define UI_GAUGE(...) UI_WIDGET_CALL(Gauge, __VA_ARGS__)
 *
 *   UI_GAUGE(.bind = &vm_rpm, .max = 8000, .w = 120, .h = 120);
 *
 * 组合型控件（自身还要装子节点）改用 UI_WIDGET_RETURN_AS() 和 UI_WIDGET_BLOCK()，
 * 参见 demo/ 里的 `Panel` 示例。
 *--------------------------------------------------------------------------*/

/**
 * 声明控件属性结构体 `UI_<NAME>Props`，自动包含全部公共属性。
 * @param NAME  控件名，决定结构体名与创建函数名
 * @param ...   额外字段，按普通结构体成员写即可
 */
#define UI_WIDGET_PROPS(NAME, ...)                                              \
    typedef struct {                                                            \
        UI_COMMON_FIELDS                                                        \
        __VA_ARGS__                                                             \
    } UI_##NAME##Props

/**
 * 定义或声明创建函数。函数体内可直接使用 `ui_parent`（父容器）与 `props`（属性指针）；
 * 父容器变量就叫 `ui_parent`，所以函数体里能直接写 DSL 宏。
 * 文件内私有的控件写成 `static UI_WIDGET_CREATE(Name) { ... }`。
 */
#define UI_WIDGET_CREATE(NAME)                                                  \
    lv_obj_t * ui_##NAME##_create(lv_obj_t * ui_parent, const UI_##NAME##Props * props)

/** 创建函数的收尾：把公共属性套到控件上并返回它 */
#define UI_WIDGET_RETURN(obj) UI_WIDGET_RETURN_AS(obj, ui_widget_root_)

/**
 * 组合控件的收尾：公共属性套在 `root` 上，但返回 `content`
 * （`UI_WIDGET_BLOCK` 的 `{ }` 里的子节点会挂到 `content` 下）。
 */
#define UI_WIDGET_RETURN_AS(root, content)                                      \
    do {                                                                        \
        lv_obj_t * ui_widget_root_ = (root);                                    \
        if(ui_widget_root_ == NULL) return NULL;                                \
        UI_Common ui_widget_common_ = UI_COMMON_OF(props);                      \
        ui_apply_common(ui_widget_root_, &ui_widget_common_);                   \
        return (content);                                                       \
    } while(0)

/** 叶子控件的调用宏（表达式） */
#define UI_WIDGET_CALL(NAME, ...)                                               \
    ui_##NAME##_create(ui_parent, &UI_PROPS_OF(UI_##NAME##Props, __VA_ARGS__))

/** 容器控件的调用宏，后面跟 `{ ... }` */
#define UI_WIDGET_BLOCK(NAME, ...)                                              \
    UI_WITH(ui_##NAME##_create(ui_parent, &UI_PROPS_OF(UI_##NAME##Props, __VA_ARGS__)))

/* 叶子控件：表达式宏，返回控件句柄（通常直接当语句用，忽略返回值） */
#define UI_LABEL(...)     ui_label_create(ui_parent,    &UI_PROPS_OF(UI_LabelProps, __VA_ARGS__))
#define UI_BUTTON(...)    ui_button_create(ui_parent,   &UI_PROPS_OF(UI_ButtonProps, __VA_ARGS__))
#define UI_SLIDER(...)    ui_slider_create(ui_parent,   &UI_PROPS_OF(UI_SliderProps, __VA_ARGS__))
#define UI_BAR(...)       ui_bar_create(ui_parent,      &UI_PROPS_OF(UI_BarProps, __VA_ARGS__))
#define UI_SWITCH(...)    ui_switch_create(ui_parent,   &UI_PROPS_OF(UI_SwitchProps, __VA_ARGS__))
#define UI_CHECKBOX(...)  ui_checkbox_create(ui_parent, &UI_PROPS_OF(UI_CheckboxProps, __VA_ARGS__))
#define UI_ARC(...)       ui_arc_create(ui_parent,      &UI_PROPS_OF(UI_ArcProps, __VA_ARGS__))
#define UI_DROPDOWN(...)  ui_dropdown_create(ui_parent, &UI_PROPS_OF(UI_DropdownProps, __VA_ARGS__))
#define UI_ROLLER(...)    ui_roller_create(ui_parent,   &UI_PROPS_OF(UI_RollerProps, __VA_ARGS__))
#define UI_BTNMATRIX(...) ui_buttonmatrix_create(ui_parent, &UI_PROPS_OF(UI_ButtonMatrixProps, __VA_ARGS__))
#define UI_IMAGE(...)     ui_image_create(ui_parent,    &UI_PROPS_OF(UI_ImageProps, __VA_ARGS__))
#define UI_SPINNER(...)   ui_spinner_create(ui_parent,  &UI_PROPS_OF(UI_SpinnerProps, __VA_ARGS__))
#define UI_TEXTAREA(...)  ui_textarea_create(ui_parent, &UI_PROPS_OF(UI_TextareaProps, __VA_ARGS__))
#define UI_SPACER(...)    ui_spacer_create(ui_parent,   &UI_PROPS_OF(UI_SpacerProps, __VA_ARGS__))
#define UI_ROW(...)       ui_row_create(ui_parent,      &UI_PROPS_OF(UI_RowProps, __VA_ARGS__))

/* 容器型组件：后面跟 `{ ... }`，块内的 `ui_parent` 是它们的内容区 */
#define UI_CARD(...)      UI_WITH(ui_card_create(ui_parent,     &UI_PROPS_OF(UI_CardProps, __VA_ARGS__)))
#define UI_TITLEBAR(...)  UI_WITH(ui_titlebar_create(ui_parent, &UI_PROPS_OF(UI_TitleBarProps, __VA_ARGS__)))

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*UI_WIDGETS_H*/
