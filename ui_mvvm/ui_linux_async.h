/**
 * @file ui_linux_async.h
 * @brief 后台线程 + 线程安全回调，把耗时操作挡在 UI 线程之外。
 *
 * 典型流程
 * --------
 * 1. 点击按钮 -> `ui_async_run()` 立刻把状态置为 LOADING，界面自动显示加载动画；
 * 2. 后台线程执行阻塞任务（HTTP 请求、`popen()` 执行 shell、串口读取……）；
 * 3. 任务结束后把结果投递回 UI 线程，写入状态，界面自动切换到结果视图。
 *
 * 线程安全说明
 * ------------
 * LVGL 的 API（含 `lv_async_call()`、`lv_subject_set_*()`）都不是线程安全的。
 * 本模块用一把 pthread 互斥锁保护自己的消息队列，再由一个 LVGL 定时器在 UI 线程里
 * 排空队列，因此**不依赖**应用是否正确地在 `lv_timer_handler()` 外面包
 * `lv_lock()/lv_unlock()`，`LV_USE_OS` 是否为 `LV_OS_NONE` 也无所谓。
 *
 * 如果你的工程已经严格遵守 `lv_lock()/lv_unlock()` 约定，可以
 * `#define UI_ASYNC_USE_LV_ASYNC_CALL 1`，改走 LVGL 自带的 `lv_async_call()`。
 *
 * 工作线程里**只能**调用本文件中标注为"工作线程可用"的函数，
 * 不要直接调用任何 `lv_*` API。
 */

#ifndef UI_LINUX_ASYNC_H
#define UI_LINUX_ASYNC_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/

#include "lvgl.h"

#include <stddef.h>
#include <stdint.h>

/*********************
 *      DEFINES
 *********************/

/** 是否启用本模块。默认在 POSIX 平台（Linux/macOS/带 POSIX 层的 RTOS）上启用 */
#ifndef UI_ASYNC_ENABLE
#if defined(__linux__) || defined(__unix__) || defined(__APPLE__) || defined(_POSIX_VERSION)
#define UI_ASYNC_ENABLE 1
#else
#define UI_ASYNC_ENABLE 0
#endif
#endif

/** UI 线程排空消息队列的定时器周期（ms） */
#ifndef UI_ASYNC_POLL_MS
#define UI_ASYNC_POLL_MS 10
#endif

/**
 * 置 1 时改用 LVGL 自带的 `lv_async_call()` 投递结果。
 * 前提：应用必须自己用 `lv_lock()/lv_unlock()` 保护 `lv_timer_handler()`，
 * 且 `LV_USE_OS != LV_OS_NONE`。
 */
#ifndef UI_ASYNC_USE_LV_ASYNC_CALL
#define UI_ASYNC_USE_LV_ASYNC_CALL 0
#endif

/** 错误描述缓冲区长度 */
#ifndef UI_ASYNC_ERR_MAX
#define UI_ASYNC_ERR_MAX 96
#endif

/** `ui_async_shell()` 能收集的最大输出字节数 */
#ifndef UI_ASYNC_SHELL_MAX
#define UI_ASYNC_SHELL_MAX 4096
#endif

/**********************
 *      TYPEDEFS
 **********************/

/** 任务的默认状态机取值 */
typedef enum {
    UI_ASYNC_IDLE    = 0,
    UI_ASYNC_LOADING = 1,
    UI_ASYNC_OK      = 2,
    UI_ASYNC_ERROR   = 3,
} ui_async_state_t;

typedef struct ui_async_task_t ui_async_task_t;

/** 在后台线程执行的函数 */
typedef void (*ui_async_work_cb_t)(ui_async_task_t * task);

/** 在 UI 线程执行的完成回调 */
typedef void (*ui_async_done_cb_t)(ui_async_task_t * task);

/** 投递到 UI 线程的通用回调 */
typedef void (*ui_async_post_cb_t)(void * user_data);

/** 线程创建钩子，供非 pthread 平台（FreeRTOS / RT-Thread 等）接管 */
typedef int (*ui_thread_spawn_cb_t)(void (*entry)(void * arg), void * arg, size_t stack_size);

/** 一次异步任务的描述 */
typedef struct {
    uint8_t            ui_reserved_;   /**< 占位成员，见 UI_ASYNC()，不要赋值 */
    ui_async_work_cb_t work;           /**< 必填：后台线程里执行的函数 */
    ui_async_done_cb_t done;           /**< 可选：UI 线程里执行的完成回调 */
    void *             user_data;      /**< 透传给 work/done */

    lv_subject_t *     state;          /**< 可选：任务状态机，界面据此显示加载/结果/错误 */
    int32_t            loading_value;  /**< 三个值全为 0 时使用 ui_async_state_t 默认值 */
    int32_t            ok_value;
    int32_t            error_value;

    lv_subject_t *     result_subject; /**< 可选：字符串状态，成功后自动填入 work 产生的结果 */
    size_t             stack_size;     /**< 可选：线程栈大小，0 = 系统默认 */
} UI_AsyncProps;

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/**
 * 初始化投递机制（创建排空队列的 LVGL 定时器）。必须在 UI 线程调用。
 * `ui_async_run()` 会自动调用它，只有在直接使用 `ui_async_post()` 时才需要手动调用。
 */
void ui_async_init(void);

/**
 * 释放投递机制。应在确认所有任务都已结束后调用；
 * 队列里未处理的消息会被丢弃（不会执行其回调）。
 */
void ui_async_deinit(void);

/**
 * 启动一次异步任务。必须在 UI 线程调用。
 * @return 任务句柄；仅用于 `ui_async_cancel()`，任务结束后句柄自动失效
 */
ui_async_task_t * ui_async_run(const UI_AsyncProps * props);

/**
 * 请求取消任务。只是置一个标志：`work` 需要自己轮询 `ui_async_is_cancelled()`。
 * 被取消的任务不会再更新 `state` / `result_subject`，但 `done` 仍会执行，
 * 以便它释放自己申请的资源（可在 `done` 里用 `ui_async_is_cancelled()` 区分）。
 *
 * @note 对一个已经结束的任务句柄调用本函数是安全的（内部会先确认句柄仍在册），
 *       调用方不需要跟踪任务是否还活着。
 */
void ui_async_cancel(ui_async_task_t * task);

/** 把回调投递到 UI 线程执行。**工作线程可用** */
void ui_async_post(ui_async_post_cb_t cb, void * user_data);

/** 从任意线程安全地更新整数状态。**工作线程可用** */
void ui_subject_set_int_async(lv_subject_t * subject, int32_t value);

/** 从任意线程安全地更新字符串状态。**工作线程可用**（内部会复制字符串） */
void ui_subject_copy_string_async(lv_subject_t * subject, const char * text);

/*--------------------------------
 * 以下函数供 `work` 回调在工作线程中使用
 *--------------------------------*/

/** 取出 `UI_AsyncProps.user_data` */
void * ui_async_get_user_data(ui_async_task_t * task);

/** 设置任务结果字符串（内部复制一份，由框架释放） */
void ui_async_set_result(ui_async_task_t * task, const char * text);

/** 设置任务结果字符串（printf 风格） */
void ui_async_set_resultf(ui_async_task_t * task, const char * fmt, ...) LV_FORMAT_ATTRIBUTE(2, 3);

/** 标记任务失败 */
void ui_async_fail(ui_async_task_t * task, int32_t code, const char * message);

/** 是否已被请求取消 */
bool ui_async_is_cancelled(ui_async_task_t * task);

/** 读取结果字符串（`done` 回调中使用） */
const char * ui_async_get_result(ui_async_task_t * task);

/** 读取状态码，0 表示成功 */
int32_t ui_async_get_status(ui_async_task_t * task);

/** 读取错误描述 */
const char * ui_async_get_error(ui_async_task_t * task);

/*--------------------------------
 * 便捷封装
 *--------------------------------*/

/**
 * 在后台执行一条 shell 命令，把标准输出写入字符串状态。
 * @param cmd    交给 `popen()` 的命令行。注意它会经过 shell 解释，
 *               不要把未经校验的外部输入直接拼进来。
 * @param out    可选：接收标准输出的字符串状态
 * @param state  可选：任务状态机
 */
ui_async_task_t * ui_async_shell(const char * cmd, lv_subject_t * out, lv_subject_t * state);

/** 替换线程创建方式（默认使用 pthread） */
void ui_async_set_thread_spawn(ui_thread_spawn_cb_t cb);

/**********************
 *      MACROS
 **********************/

/** 指定初始化器写法：`UI_ASYNC(.work = fetch, .state = &net_state);` */
#define UI_ASYNC(...) ui_async_run(&(const UI_AsyncProps) {                     \
        .ui_reserved_ = 0, __VA_ARGS__ })

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*UI_LINUX_ASYNC_H*/
