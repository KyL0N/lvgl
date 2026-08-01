/**
 * @file ui_modal.h
 * @brief 模态弹窗 —— "当前打开哪个弹窗"也是一个状态。
 *
 * 弹窗和普通界面有两点本质不同，本模块就是处理这两点：
 *
 * 1. **它不属于声明它的那个容器。** 弹窗必须盖在所有内容之上，所以挂载点是
 *    `lv_layer_top()`，与 DSL 的隐式父指针无关 —— `UI_MODAL` 会忽略 `ui_parent`，
 *    写在哪里都一样。推荐在应用初始化时声明一次。
 *
 * 2. **"模态"意味着拦截输入。** 全屏遮罩吸收所有点击，键盘/编码器的输入组被临时
 *    接管，只有弹窗里的控件能获得焦点，关闭时自动还原。
 *
 * 用法和 `UI_MATCH` 完全一致，因为它就是"挂在顶层 + 带遮罩"的 UI_MATCH：
 *
 * @code
 * typedef enum { DLG_NONE = 0, DLG_DELETE, DLG_ABOUT } dialog_id_t;
 * UI_SUBJECT_INT(vm_dialog);
 *
 * // 应用启动时声明一次
 * UI_MODAL(&vm_dialog, .dismissible = 1) {
 *     UI_CASE(DLG_DELETE, delete_dialog)
 *     UI_CASE(DLG_ABOUT,  about_dialog)
 * }
 *
 * // 任何地方打开：写状态即可
 * UI_BUTTON(.text = "Delete", .click_set = &vm_dialog, .click_value = DLG_DELETE);
 * @endcode
 *
 * **状态值 0 表示"没有弹窗"**，所以枚举的第一项要留给 NONE。
 *
 * 结果怎么传回来？和别处一样 —— 写状态。弹窗里的"取消"按钮只要
 * `.click_set = &vm_dialog, .click_value = 0`，"确定"按钮调 ViewModel 的命令，
 * 不需要回调函数返回值这种东西。
 */

#ifndef UI_MODAL_H
#define UI_MODAL_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/

#include "ui_reactive.h"
#include "ui_widgets.h"

/**********************
 *      TYPEDEFS
 **********************/

/** UI_MODAL 的参数 */
typedef struct {
    UI_COMMON_FIELDS
    ui_color_t scrim;          /**< 遮罩颜色+不透明度，0 = 默认 70% 黑 */
    uint8_t    dismissible;    /**< 点击遮罩空白处关闭 */
    uint8_t    close_on_esc;   /**< 收到 LV_KEY_ESC 时关闭，默认开启，置 2 表示关闭该行为 */
    uint8_t    no_focus_trap;  /**< 不接管键盘/编码器输入组 */
    void *     user_data;      /**< 透传给各分支片段 */
} UI_ModalProps;

/** 居中对话框（标题 + 正文 + 内容区），配 UI_MODAL 用最顺手 */
UI_WIDGET_PROPS(Dialog,
                const char *   title;
                lv_subject_t * title_bind;
                const char *   text;
                lv_subject_t * text_bind;
                const char *   text_fmt;
                ui_color_t     title_color;
                int32_t        max_w;      /**< 最大宽度，0 = 屏宽的 80% */
               );

UI_WIDGET_CREATE(Dialog);

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/* UI_MODAL 的两个内部函数，由宏调用；分支用 ui_reactive.h 的 UI_CASE / UI_DEFAULT 登记 */
ui_match_builder_t ui_modal_begin(lv_subject_t * subject, const UI_ModalProps * p);
void ui_modal_end(ui_match_builder_t * b);

/** 打开弹窗（= 给状态赋值），供 ViewModel 的命令使用 */
void ui_modal_open(lv_subject_t * subject, int32_t dialog_id);

/** 关闭弹窗（= 把状态置 0） */
void ui_modal_close(lv_subject_t * subject);

/** 当前是否有弹窗打开 */
bool ui_modal_is_open(lv_subject_t * subject);

/** 拆掉某个状态对应的弹窗宿主；传 NULL 拆掉全部 */
void ui_modal_destroy(lv_subject_t * subject);

/**********************
 *      MACROS
 **********************/

/**
 * 声明一个由 `subject` 驱动的模态弹窗。块内用 `UI_CASE` / `UI_DEFAULT` 登记分支。
 * @note 忽略 `ui_parent`，弹窗永远挂在 `lv_layer_top()` 上。
 *       对同一个 subject 重复声明是安全的 —— 旧的宿主会被替换掉。
 */
#define UI_MODAL(subject_ptr, ...)                                                  \
    for(ui_match_builder_t UI__UNIQ(_ui_mo_) =                                      \
            ui_modal_begin((subject_ptr), &UI_PROPS_OF(UI_ModalProps, __VA_ARGS__)),\
        * ui_match_ = &UI__UNIQ(_ui_mo_);                                           \
        ui_match_ != NULL;                                                          \
        ui_modal_end(ui_match_), ui_match_ = NULL)

/** 对话框，后面跟 `{ ... }`，块里的节点落在正文下方的内容区（通常是按钮行） */
#define UI_DIALOG(...)  UI_WIDGET_BLOCK(Dialog, __VA_ARGS__)

/** 便捷：一个只负责关闭弹窗的按钮属性组合 */
#define UI_CLOSES(subject)  .click_set = (subject), .click_value = 0

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*UI_MODAL_H*/
