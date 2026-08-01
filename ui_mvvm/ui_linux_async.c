/**
 * @file ui_linux_async.c
 */

/* popen()/pclose() 在严格 C99 模式下需要显式开启 POSIX 声明 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

/*********************
 *      INCLUDES
 *********************/

#include "ui_linux_async.h"

#if UI_ASYNC_ENABLE

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/**********************
 *      TYPEDEFS
 **********************/

/** UI 线程待执行的一条消息 */
typedef struct ui_async_msg_t {
    ui_async_post_cb_t     cb;
    void (*cleanup)(void * user_data);  /**< 消息被丢弃（deinit）时用来回收 user_data */
    void *                 user_data;
    struct ui_async_msg_t * next;
} ui_async_msg_t;

struct ui_async_task_t {
    ui_async_work_cb_t work;
    ui_async_done_cb_t done;
    void *             user_data;

    lv_subject_t *     state;
    int32_t            v_loading;
    int32_t            v_ok;
    int32_t            v_error;
    lv_subject_t *     result_subject;

    char *             result;                    /**< 由 work 通过 ui_async_set_result() 填充 */
    int32_t            status;
    char               err[UI_ASYNC_ERR_MAX];

    /* 只用 0/1 赋值与读取，配合互斥锁保证可见性 */
    int                cancelled;

    /* 在册任务链表。ui_async_cancel() 靠它判断句柄是否还活着，
     * 否则任务完成后调用 cancel 就是 use-after-free。受 queue_mutex 保护。 */
    struct ui_async_task_t * next_live;
};

/** 传给 pthread 入口的上下文。用具名成员而不是 void*[]：
 *  ISO C 不允许函数指针与对象指针互转 */
typedef struct {
    void (*entry)(void * arg);
    void * arg;
} ui_thread_ctx_t;

/** ui_subject_set_int_async() / ui_subject_copy_string_async() 的载荷 */
typedef struct {
    lv_subject_t * subject;
    int32_t        value;
} ui_subject_int_msg_t;

typedef struct {
    lv_subject_t * subject;
    char *         text;
} ui_subject_str_msg_t;

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void post_full(ui_async_post_cb_t cb, void (*cleanup)(void *), void * user_data);
static void live_register(ui_async_task_t * task);
static bool live_unregister(ui_async_task_t * task);
static void drain_timer_cb(lv_timer_t * timer);
static void worker_entry(void * arg);
static void * pthread_trampoline(void * arg);
static int pthread_spawn(void (*entry)(void * arg), void * arg, size_t stack_size);
static void task_finish_on_ui(void * arg);
static void task_discard(void * arg);
static void task_free(ui_async_task_t * task);
static void set_int_on_ui(void * arg);
static void copy_string_on_ui(void * arg);
static void free_string_msg(void * arg);
static char * dup_string(const char * s);
static void shell_work(ui_async_task_t * task);
static void shell_done(ui_async_task_t * task);

/**********************
 *  STATIC VARIABLES
 **********************/

static pthread_mutex_t queue_mutex = PTHREAD_MUTEX_INITIALIZER;
static ui_async_msg_t * queue_head;
static ui_async_msg_t * queue_tail;
static ui_async_task_t * live_head;      /**< 尚未收尾的任务，受 queue_mutex 保护 */
static lv_timer_t * drain_timer;
static ui_thread_spawn_cb_t thread_spawn_cb = pthread_spawn;

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void ui_async_init(void)
{
    if(drain_timer) return;
    drain_timer = lv_timer_create(drain_timer_cb, UI_ASYNC_POLL_MS, NULL);
}

void ui_async_deinit(void)
{
    if(drain_timer) {
        lv_timer_delete(drain_timer);
        drain_timer = NULL;
    }

    pthread_mutex_lock(&queue_mutex);
    ui_async_msg_t * msg = queue_head;
    queue_head = NULL;
    queue_tail = NULL;
    bool tasks_in_flight = (live_head != NULL);
    pthread_mutex_unlock(&queue_mutex);

    /* 丢弃待处理消息时必须连同它的载荷一起回收，否则任务结构体与结果字符串会泄漏 */
    while(msg) {
        ui_async_msg_t * next = msg->next;
        if(msg->cleanup) msg->cleanup(msg->user_data);
        free(msg);
        msg = next;
    }

    if(tasks_in_flight) {
        /* 仍在运行的工作线程之后还会投递结果，但已经没有定时器去排空了 */
        LV_LOG_WARN("ui_async_deinit() called while tasks are still running");
    }
}

ui_async_task_t * ui_async_run(const UI_AsyncProps * props)
{
    if(props == NULL || props->work == NULL) {
        LV_LOG_WARN("ui_async_run: `work` is mandatory");
        return NULL;
    }

    ui_async_init();

    /* 跨线程共享的内存一律用 libc 的 malloc：
     * LVGL 的堆只保证在 UI 线程里使用是安全的 */
    ui_async_task_t * task = calloc(1, sizeof(ui_async_task_t));
    if(task == NULL) return NULL;

    task->work           = props->work;
    task->done           = props->done;
    task->user_data      = props->user_data;
    task->state          = props->state;
    task->result_subject = props->result_subject;

    if(props->loading_value == 0 && props->ok_value == 0 && props->error_value == 0) {
        task->v_loading = UI_ASYNC_LOADING;
        task->v_ok      = UI_ASYNC_OK;
        task->v_error   = UI_ASYNC_ERROR;
    }
    else {
        task->v_loading = props->loading_value;
        task->v_ok      = props->ok_value;
        task->v_error   = props->error_value;
    }

    /* 仍在 UI 线程：可以直接改状态，界面立刻进入"加载中" */
    if(task->state) lv_subject_set_int(task->state, task->v_loading);

    /* 必须在起线程之前登记：否则工作线程可能抢先跑完并注销一个还没入册的任务 */
    live_register(task);

    if(thread_spawn_cb == NULL || thread_spawn_cb(worker_entry, task, props->stack_size) != 0) {
        LV_LOG_WARN("ui_async_run: failed to spawn worker thread");
        live_unregister(task);
        if(task->state) lv_subject_set_int(task->state, task->v_error);
        free(task);
        return NULL;
    }

    return task;
}

void ui_async_cancel(ui_async_task_t * task)
{
    if(task == NULL) return;

    /* 任务收尾时会把自己从在册链表里摘掉并释放，所以这里必须先确认句柄还活着。
     * 直接写 task->cancelled 在"任务已完成"的情况下就是 use-after-free。 */
    pthread_mutex_lock(&queue_mutex);
    for(ui_async_task_t * t = live_head; t != NULL; t = t->next_live) {
        if(t == task) {
            t->cancelled = 1;
            break;
        }
    }
    pthread_mutex_unlock(&queue_mutex);
}

void ui_async_post(ui_async_post_cb_t cb, void * user_data)
{
    post_full(cb, NULL, user_data);
}

void ui_subject_set_int_async(lv_subject_t * subject, int32_t value)
{
    if(subject == NULL) return;

    ui_subject_int_msg_t * m = malloc(sizeof(ui_subject_int_msg_t));
    if(m == NULL) return;
    m->subject = subject;
    m->value   = value;
    post_full(set_int_on_ui, free, m);
}

void ui_subject_copy_string_async(lv_subject_t * subject, const char * text)
{
    if(subject == NULL || text == NULL) return;

    ui_subject_str_msg_t * m = malloc(sizeof(ui_subject_str_msg_t));
    if(m == NULL) return;
    m->subject = subject;
    m->text    = dup_string(text);
    if(m->text == NULL) {
        free(m);
        return;
    }
    post_full(copy_string_on_ui, free_string_msg, m);
}

void * ui_async_get_user_data(ui_async_task_t * task)
{
    return task ? task->user_data : NULL;
}

void ui_async_set_result(ui_async_task_t * task, const char * text)
{
    if(task == NULL || text == NULL) return;
    free(task->result);
    task->result = dup_string(text);
}

void ui_async_set_resultf(ui_async_task_t * task, const char * fmt, ...)
{
    if(task == NULL || fmt == NULL) return;

    va_list ap;
    va_start(ap, fmt);
    int len = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if(len < 0) return;

    char * buf = malloc((size_t)len + 1);
    if(buf == NULL) return;

    va_start(ap, fmt);
    vsnprintf(buf, (size_t)len + 1, fmt, ap);
    va_end(ap);

    free(task->result);
    task->result = buf;
}

void ui_async_fail(ui_async_task_t * task, int32_t code, const char * message)
{
    if(task == NULL) return;
    task->status = (code != 0) ? code : -1;
    if(message) {
        strncpy(task->err, message, UI_ASYNC_ERR_MAX - 1);
        task->err[UI_ASYNC_ERR_MAX - 1] = '\0';
    }
}

bool ui_async_is_cancelled(ui_async_task_t * task)
{
    if(task == NULL) return true;

    pthread_mutex_lock(&queue_mutex);
    bool cancelled = task->cancelled != 0;
    pthread_mutex_unlock(&queue_mutex);
    return cancelled;
}

const char * ui_async_get_result(ui_async_task_t * task)
{
    return (task && task->result) ? task->result : "";
}

int32_t ui_async_get_status(ui_async_task_t * task)
{
    return task ? task->status : -1;
}

const char * ui_async_get_error(ui_async_task_t * task)
{
    return task ? task->err : "";
}

void ui_async_set_thread_spawn(ui_thread_spawn_cb_t cb)
{
    thread_spawn_cb = cb;
}

ui_async_task_t * ui_async_shell(const char * cmd, lv_subject_t * out, lv_subject_t * state)
{
    if(cmd == NULL) return NULL;

    char * cmd_copy = dup_string(cmd);
    if(cmd_copy == NULL) return NULL;

    ui_async_task_t * task = ui_async_run(&(const UI_AsyncProps) {
        .work = shell_work,
        .done = shell_done,
        .user_data = cmd_copy,
        .state = state,
        .result_subject = out,
    });

    if(task == NULL) free(cmd_copy);
    return task;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

/** 投递一条消息，`cleanup` 用于消息被丢弃时回收 user_data */
static void post_full(ui_async_post_cb_t cb, void (*cleanup)(void *), void * user_data)
{
    if(cb == NULL) return;

#if UI_ASYNC_USE_LV_ASYNC_CALL
    /* 需要应用自己保证 lv_timer_handler() 被 lv_lock()/lv_unlock() 包住 */
    LV_UNUSED(cleanup);
    lv_lock();
    lv_async_call((lv_async_cb_t)cb, user_data);
    lv_unlock();
#else
    ui_async_msg_t * msg = malloc(sizeof(ui_async_msg_t));
    if(msg == NULL) {
        if(cleanup) cleanup(user_data);
        return;
    }

    msg->cb        = cb;
    msg->cleanup   = cleanup;
    msg->user_data = user_data;
    msg->next      = NULL;

    pthread_mutex_lock(&queue_mutex);
    if(queue_tail) queue_tail->next = msg;
    else queue_head = msg;
    queue_tail = msg;
    pthread_mutex_unlock(&queue_mutex);
#endif
}

static void live_register(ui_async_task_t * task)
{
    pthread_mutex_lock(&queue_mutex);
    task->next_live = live_head;
    live_head = task;
    pthread_mutex_unlock(&queue_mutex);
}

/** @return true 表示确实在册（说明句柄有效且此前未被注销） */
static bool live_unregister(ui_async_task_t * task)
{
    bool found = false;

    pthread_mutex_lock(&queue_mutex);
    ui_async_task_t ** link = &live_head;
    while(*link) {
        if(*link == task) {
            *link = task->next_live;
            task->next_live = NULL;
            found = true;
            break;
        }
        link = &(*link)->next_live;
    }
    pthread_mutex_unlock(&queue_mutex);

    return found;
}

/** UI 线程：排空消息队列 */
static void drain_timer_cb(lv_timer_t * timer)
{
    LV_UNUSED(timer);

    /* 一次性摘下整条链表，回调执行期间不持锁，
     * 因此回调里再次 post 不会死锁 */
    pthread_mutex_lock(&queue_mutex);
    ui_async_msg_t * msg = queue_head;
    queue_head = NULL;
    queue_tail = NULL;
    pthread_mutex_unlock(&queue_mutex);

    while(msg) {
        ui_async_msg_t * next = msg->next;
        msg->cb(msg->user_data);
        free(msg);
        msg = next;
    }
}

/** 后台线程入口 */
static void worker_entry(void * arg)
{
    ui_async_task_t * task = arg;

    if(!ui_async_is_cancelled(task)) task->work(task);

    post_full(task_finish_on_ui, task_discard, task);
}

static void * pthread_trampoline(void * arg)
{
    ui_thread_ctx_t * ctx = arg;
    ui_thread_ctx_t local = *ctx;
    free(ctx);

    local.entry(local.arg);
    return NULL;
}

static int pthread_spawn(void (*entry)(void * arg), void * arg, size_t stack_size)
{
    ui_thread_ctx_t * ctx = malloc(sizeof(ui_thread_ctx_t));
    if(ctx == NULL) return -1;
    ctx->entry = entry;
    ctx->arg   = arg;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if(stack_size) pthread_attr_setstacksize(&attr, stack_size);

    pthread_t tid;
    int ret = pthread_create(&tid, &attr, pthread_trampoline, ctx);
    pthread_attr_destroy(&attr);

    if(ret != 0) free(ctx);
    return ret;
}

/** UI 线程：任务收尾 */
static void task_finish_on_ui(void * arg)
{
    ui_async_task_t * task = arg;

    /* 先注销：从这一刻起 ui_async_cancel(task) 会安全地变成空操作 */
    bool cancelled = ui_async_is_cancelled(task);
    live_unregister(task);

    if(!cancelled) {
        bool ok = (task->status == 0);

        /* 先写数据、再切状态：界面切到"成功"时结果一定已经就绪 */
        if(ok && task->result_subject && task->result) {
            lv_subject_copy_string(task->result_subject, task->result);
        }
        if(task->state) lv_subject_set_int(task->state, ok ? task->v_ok : task->v_error);
    }

    /* `done` 无论是否被取消都会执行，否则它负责释放的 user_data 就泄漏了。
     * 需要区分时在 `done` 里调用 ui_async_is_cancelled()。 */
    if(task->done) task->done(task);

    task_free(task);
}

/** 消息在 ui_async_deinit() 里被丢弃：不碰任何状态，但要让 done 回收资源 */
static void task_discard(void * arg)
{
    ui_async_task_t * task = arg;

    live_unregister(task);
    if(task->done) task->done(task);
    task_free(task);
}

static void task_free(ui_async_task_t * task)
{
    if(task == NULL) return;
    free(task->result);
    free(task);
}

static void set_int_on_ui(void * arg)
{
    ui_subject_int_msg_t * m = arg;
    lv_subject_set_int(m->subject, m->value);
    free(m);
}

static void free_string_msg(void * arg)
{
    ui_subject_str_msg_t * m = arg;
    free(m->text);
    free(m);
}

static void copy_string_on_ui(void * arg)
{
    ui_subject_str_msg_t * m = arg;
    lv_subject_copy_string(m->subject, m->text);
    free(m->text);
    free(m);
}

static char * dup_string(const char * s)
{
    if(s == NULL) return NULL;
    size_t len = strlen(s) + 1;
    char * copy = malloc(len);
    if(copy) memcpy(copy, s, len);
    return copy;
}

/** 工作线程：执行 shell 命令并收集标准输出 */
static void shell_work(ui_async_task_t * task)
{
    const char * cmd = ui_async_get_user_data(task);

    FILE * fp = popen(cmd, "r");
    if(fp == NULL) {
        ui_async_fail(task, -1, "popen() failed");
        return;
    }

    char * buf = malloc(UI_ASYNC_SHELL_MAX);
    if(buf == NULL) {
        pclose(fp);
        ui_async_fail(task, -1, "out of memory");
        return;
    }

    size_t len = 0;
    while(len + 1 < UI_ASYNC_SHELL_MAX && !ui_async_is_cancelled(task)) {
        size_t n = fread(buf + len, 1, UI_ASYNC_SHELL_MAX - 1 - len, fp);
        if(n == 0) break;
        len += n;
    }
    buf[len] = '\0';

    /* 去掉结尾的换行，方便直接显示 */
    while(len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) buf[--len] = '\0';

    int rc = pclose(fp);
    ui_async_set_result(task, buf);
    free(buf);

    if(rc != 0) ui_async_fail(task, rc, "command exited with non-zero status");
}

/** UI 线程：释放命令字符串 */
static void shell_done(ui_async_task_t * task)
{
    free(ui_async_get_user_data(task));
}

#endif /*UI_ASYNC_ENABLE*/
