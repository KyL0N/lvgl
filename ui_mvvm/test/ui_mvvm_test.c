/**
 * @file ui_mvvm_test.c
 * @brief 无显示器的自检程序：在 dummy display 上建树、驱动状态、断言 UI 结果。
 *
 * 覆盖：
 *  - 声明式建树与隐式父指针
 *  - 数据驱动的文本/进度绑定
 *  - v-show / v-if / v-for / computed
 *  - pthread 后台任务 -> 线程安全回调 -> 状态 -> UI
 */

#include "../ui_mvvm.h"
#include "../demo/dashboard.h"
#include "../demo/dashboard_vm.h"
#include "../demo/custom_widgets.h"
#include "../desktop/desktop.h"
#include "../desktop/desktop_vm.h"
#include "../desktop/desk_wm.h"
#include "../desktop/desk_wm_view.h"
#include "../desktop/desk_chrome.h"
#include "../desktop/desk_apps.h"
#include "../desktop/desk_theme.h"
#include "../desktop/desk_datetime.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/**********************
 *   TEST FRAMEWORK
 **********************/

static int checks_run;
static int checks_failed;

#define CHECK(cond, ...)                                                        \
    do {                                                                        \
        checks_run++;                                                           \
        if(!(cond)) {                                                           \
            checks_failed++;                                                    \
            printf("  [FAIL] %s:%d: ", __func__, __LINE__);                     \
            printf(__VA_ARGS__);                                                \
            printf("\n");                                                       \
        }                                                                       \
    } while(0)

#define CHECK_STR(actual, expected)                                             \
    do {                                                                        \
        const char * a_ = (actual);                                             \
        const char * e_ = (expected);                                           \
        CHECK(a_ && strcmp(a_, e_) == 0, "expected \"%s\", got \"%s\"", e_, a_ ? a_ : "(null)"); \
    } while(0)

#define CHECK_INT(actual, expected)                                             \
    do {                                                                        \
        long a_ = (long)(actual);                                               \
        long e_ = (long)(expected);                                             \
        CHECK(a_ == e_, "expected %ld, got %ld", e_, a_);                       \
    } while(0)

/**********************
 *   LVGL BOOTSTRAP
 **********************/

static uint8_t draw_buf[240 * 40 * 4];

static uint32_t tick_get_cb(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static void flush_cb(lv_display_t * disp, const lv_area_t * area, uint8_t * px_map)
{
    LV_UNUSED(area);
    LV_UNUSED(px_map);
    lv_display_flush_ready(disp);
}

/** 跑几轮 LVGL 主循环 */
static void pump(uint32_t ms)
{
    uint32_t end = tick_get_cb() + ms;
    do {
        lv_timer_handler();
        usleep(2000);
    } while(tick_get_cb() < end);

    /* 收尾一次：循环里最后一次 handler 是在截止时刻**之前**跑的，
     * 机器一忙就可能早出来一大截，那时候动画还没被判定结束。
     * 补这一下，"泵够时间 = 动画一定跑完"才真的成立 */
    lv_timer_handler();
}

/**********************
 *   HELPERS
 **********************/

static lv_obj_t * fresh_screen(void)
{
    lv_obj_t * scr = lv_obj_create(NULL);
    lv_screen_load(scr);
    lv_obj_set_style_pad_all(scr, 0, 0);
    return scr;
}

/** 递归查找第 n 个 label，用来在"没有句柄"的前提下检查渲染结果 */
static lv_obj_t * find_label(lv_obj_t * parent, uint32_t * skip)
{
    uint32_t cnt = lv_obj_get_child_count(parent);
    for(uint32_t i = 0; i < cnt; i++) {
        lv_obj_t * child = lv_obj_get_child(parent, (int32_t)i);
        if(lv_obj_check_type(child, &lv_label_class)) {
            if(*skip == 0) return child;
            (*skip)--;
        }
        lv_obj_t * found = find_label(child, skip);
        if(found) return found;
    }
    return NULL;
}

static const char * nth_label_text(lv_obj_t * root, uint32_t n)
{
    uint32_t skip = n;
    lv_obj_t * label = find_label(root, &skip);
    return label ? lv_label_get_text(label) : NULL;
}

/** 递归找第一个指定类型的控件 */
static lv_obj_t * find_class(lv_obj_t * parent, const lv_obj_class_t * cls)
{
    if(parent == NULL) return NULL;
    uint32_t cnt = lv_obj_get_child_count(parent);
    for(uint32_t i = 0; i < cnt; i++) {
        lv_obj_t * child = lv_obj_get_child(parent, (int32_t)i);
        if(lv_obj_check_type(child, cls)) return child;
        lv_obj_t * found = find_class(child, cls);
        if(found) return found;
    }
    return NULL;
}

static uint32_t count_class(lv_obj_t * parent, const lv_obj_class_t * cls)
{
    if(parent == NULL) return 0;
    uint32_t n = 0, cnt = lv_obj_get_child_count(parent);
    for(uint32_t i = 0; i < cnt; i++) {
        lv_obj_t * child = lv_obj_get_child(parent, (int32_t)i);
        if(lv_obj_check_type(child, cls)) n++;
        n += count_class(child, cls);
    }
    return n;
}

/** 递归找一个文本完全匹配的 label */
static lv_obj_t * find_label_with_text(lv_obj_t * parent, const char * text)
{
    if(parent == NULL) return NULL;

    uint32_t cnt = lv_obj_get_child_count(parent);
    for(uint32_t i = 0; i < cnt; i++) {
        lv_obj_t * child = lv_obj_get_child(parent, (int32_t)i);
        if(lv_obj_check_type(child, &lv_label_class) &&
           strcmp(lv_label_get_text(child), text) == 0) {
            return child;
        }
        lv_obj_t * found = find_label_with_text(child, text);
        if(found) return found;
    }
    return NULL;
}

/** 感知亮度，用来断言"深色外观下文字比底色亮"这类关系 */
static int32_t ui_color_luma(ui_color_t c)
{
    int32_t r = (int32_t)((c >> 16) & 0xFF);
    int32_t g = (int32_t)((c >> 8) & 0xFF);
    int32_t b = (int32_t)(c & 0xFF);
    return (r * 299 + g * 587 + b * 114) / 1000;
}

/**
 * 数一数树里有多少个**可见**容器装不下自己的内容。
 *
 * 量的是溢出本身，不是"有没有画出滚动条"。多出来的滚动条只是溢出的一种表现，
 * 而且是**可以被掩盖的**那种：把容器改成不可滚动，条没了，内容照样被裁掉。
 * 所以指标必须盯着根因。允许溢出的只有一种容器 —— 明确要了滚动的那种，
 * 因为那正是滚动的意义。
 */
static uint32_t count_overflow(lv_obj_t * obj)
{
    if(obj == NULL || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return 0;

    uint32_t n = 0;
    /* 明说了"允许溢出"的不算 —— 那是设计意图，不是意外 */
    if(!lv_obj_has_flag(obj, LV_OBJ_FLAG_SCROLLABLE) &&
       !lv_obj_has_flag(obj, LV_OBJ_FLAG_OVERFLOW_VISIBLE)) {
        int32_t over = lv_obj_get_scroll_top(obj) + lv_obj_get_scroll_bottom(obj) +
                       lv_obj_get_scroll_left(obj) + lv_obj_get_scroll_right(obj);
        if(over > 0) n++;
    }

    uint32_t cnt = lv_obj_get_child_count(obj);
    for(uint32_t i = 0; i < cnt; i++) n += count_overflow(lv_obj_get_child(obj, (int32_t)i));
    return n;
}

/*--------------------------------
 * 模拟鼠标
 *
 * 拖拽这条路必须走真的 indev：`lv_indev_get_vect()` 拿的是 LVGL 自己算出来的位移，
 * 直接发事件是绕不过去的。所以这里挂一个由全局变量驱动的指针设备，
 * 让按下/移动/抬起完整走一遍 LVGL 的输入流程。
 *--------------------------------*/

static int32_t   sim_x, sim_y;
static bool      sim_pressed;
static lv_indev_t * sim_indev;

static void sim_read_cb(lv_indev_t * indev, lv_indev_data_t * data)
{
    LV_UNUSED(indev);
    data->point.x = sim_x;
    data->point.y = sim_y;
    data->state = sim_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/**
 * 直接驱动一次读取，而不是"泵够久，等 indev 定时器自己转"。
 *
 * 后者看着能用，其实是个和机器负载赌运气的测试：`pump()` 靠墙上时钟退出，
 * 机器一忙，整个窗口期里 `lv_timer_handler()` 可能只跑到一次，而那一次
 * indev 定时器恰好还没到期 —— 于是这一步鼠标事件根本没发出去，
 * 后面的断言全线崩。实测在并行构建的负载下复现过一次。
 *
 * `lv_indev_read()` 是公开 API，就是那个定时器回调里调的东西。直接调它，
 * 一次输入就是一次读取，和时间彻底无关。
 */
static void sim_settle(void)
{
    lv_indev_read(sim_indev);
    lv_timer_handler();
}

static void mouse_move(int32_t x, int32_t y)
{
    sim_x = x;
    sim_y = y;
    sim_settle();
}

static void mouse_down(void)
{
    sim_pressed = true;
    sim_settle();
}

static void mouse_up(void)
{
    sim_pressed = false;
    sim_settle();
}

/*--------------------------------
 * 窗口壳查找
 *--------------------------------*/

static lv_obj_t * shell_of(int32_t id)
{
    return desk_wm_view_shell(id);
}

/** 控件几何必须和模型逐字段相等 —— "不跳变"这条性质就是这么定义的 */
static void check_shell_matches_model(int32_t id, const char * what)
{
    const desk_win_t * w = desk_wm_get(id);
    lv_obj_t * shell = shell_of(id);
    if(w == NULL || shell == NULL) {
        CHECK(false, "%s: window or shell missing", what);
        return;
    }

    lv_obj_update_layout(shell);
    lv_area_t a;
    lv_obj_get_coords(shell, &a);
    CHECK(a.x1 == w->frame.x1 && a.y1 == w->frame.y1 &&
          a.x2 == w->frame.x2 && a.y2 == w->frame.y2,
          "%s: widget (%d,%d..%d,%d) != model (%d,%d..%d,%d)", what,
          (int)a.x1, (int)a.y1, (int)a.x2, (int)a.y2,
          (int)w->frame.x1, (int)w->frame.y1, (int)w->frame.x2, (int)w->frame.y2);
}

/** 点第 n 个交通灯：0 关闭、1 最小化、2 最大化 */
static void click_light(int32_t id, uint32_t n)
{
    lv_obj_t * shell = shell_of(id);
    if(shell == NULL) {
        CHECK(false, "no shell for window %d", (int)id);
        return;
    }
    /* 壳 -> 标题栏 -> 交通灯组 -> 第 n 个灯 */
    lv_obj_t * titlebar = lv_obj_get_child(shell, 0);
    lv_obj_t * lights   = titlebar ? lv_obj_get_child(titlebar, 0) : NULL;
    lv_obj_t * dot      = lights ? lv_obj_get_child(lights, (int32_t)n) : NULL;
    if(dot == NULL) {
        CHECK(false, "traffic light %u not found", n);
        return;
    }
    lv_obj_send_event(dot, LV_EVENT_CLICKED, NULL);
}

/** 按标题找按钮，用来在没有句柄的前提下模拟点击 */
static lv_obj_t * find_button(lv_obj_t * parent, const char * text)
{
    uint32_t cnt = lv_obj_get_child_count(parent);
    for(uint32_t i = 0; i < cnt; i++) {
        lv_obj_t * child = lv_obj_get_child(parent, (int32_t)i);
        if(lv_obj_check_type(child, &lv_button_class)) {
            uint32_t skip = 0;
            lv_obj_t * label = find_label(child, &skip);
            if(label && strcmp(lv_label_get_text(label), text) == 0) return child;
        }
        lv_obj_t * found = find_button(child, text);
        if(found) return found;
    }
    return NULL;
}

/**********************
 *   TEST CASES
 **********************/

/* ---- 1. 声明式建树 + 隐式父指针 ---- */
static void test_declarative_tree(void)
{
    printf("test_declarative_tree\n");
    lv_obj_t * scr = fresh_screen();

    UI_MOUNT(scr) {
        UI_VBOX(.w = UI_FILL, .h = UI_FILL, .pad = 8, .gap = 4) {
            UI_LABEL(.text = "a");
            UI_HBOX(.gap = 4) {
                UI_LABEL(.text = "b");
                UI_LABEL(.text = "c");
            }
        }
    }

    lv_obj_t * vbox = lv_obj_get_child(scr, 0);
    CHECK_INT(lv_obj_get_child_count(scr), 1);
    CHECK_INT(lv_obj_get_child_count(vbox), 2);          /* label + hbox */

    lv_obj_t * hbox = lv_obj_get_child(vbox, 1);
    CHECK_INT(lv_obj_get_child_count(hbox), 2);          /* 嵌套层级正确 */

    CHECK_STR(nth_label_text(scr, 0), "a");
    CHECK_STR(nth_label_text(scr, 1), "b");
    CHECK_STR(nth_label_text(scr, 2), "c");
}

/* ---- 2. 数据驱动：状态变化自动刷新 UI，不调用任何 set_text ---- */
static void test_data_binding(void)
{
    printf("test_data_binding\n");
    lv_obj_t * scr = fresh_screen();

    lv_subject_t temp;
    lv_subject_init_int(&temp, 21);

    UI_MOUNT(scr) {
        UI_VBOX() {
            UI_LABEL(.bind = &temp, .fmt = "%d C");
            UI_BAR(.bind = &temp, .max = 100, .w = 100, .h = 8);
        }
    }

    CHECK_STR(nth_label_text(scr, 0), "21 C");

    lv_subject_set_int(&temp, 35);
    CHECK_STR(nth_label_text(scr, 0), "35 C");           /* 无需 lv_timer_handler */

    lv_obj_t * bar = lv_obj_get_child(lv_obj_get_child(scr, 0), 1);
    CHECK_INT(lv_bar_get_value(bar), 35);

    lv_subject_deinit(&temp);
}

/* ---- 3. v-show：只切 HIDDEN 标志，节点不销毁 ---- */
static void test_v_show(void)
{
    printf("test_v_show\n");
    lv_obj_t * scr = fresh_screen();

    lv_subject_t mode;
    lv_subject_init_int(&mode, 0);

    UI_MOUNT(scr) {
        UI_VBOX() {
            UI_WITH(UI_LABEL(.text = "only in mode 1")) {
                UI_SHOW_IF_EQ(&mode, 1);
            }
        }
    }

    lv_obj_t * vbox = lv_obj_get_child(scr, 0);
    lv_obj_t * label = lv_obj_get_child(vbox, 0);

    CHECK(lv_obj_has_flag(label, LV_OBJ_FLAG_HIDDEN), "should start hidden");

    lv_subject_set_int(&mode, 1);
    CHECK(!lv_obj_has_flag(label, LV_OBJ_FLAG_HIDDEN), "should be visible in mode 1");
    CHECK_INT(lv_obj_get_child_count(vbox), 1);          /* 节点始终存在 */

    lv_subject_set_int(&mode, 2);
    CHECK(lv_obj_has_flag(label, LV_OBJ_FLAG_HIDDEN), "should hide again");

    lv_subject_deinit(&mode);
}

/* ---- 4. v-if：分支切换才重建 ---- */
static int then_renders;
static int else_renders;

static UI_FRAGMENT(then_fragment)
{
    then_renders++;
    UI_LABEL(.text = "THEN");
}

static UI_FRAGMENT(else_fragment)
{
    else_renders++;
    UI_LABEL(.text = "ELSE");
}

static void test_v_if(void)
{
    printf("test_v_if\n");
    lv_obj_t * scr = fresh_screen();

    lv_subject_t page;
    lv_subject_init_int(&page, 0);
    then_renders = 0;
    else_renders = 0;

    UI_MOUNT(scr) {
        UI_VBOX() {
            UI_IF(.when = &page, .value = 1, .then_render = then_fragment, .else_render = else_fragment);
        }
    }

    /* 注册 Observer 时立即回调一次 -> 初始分支已经渲染好 */
    CHECK_INT(else_renders, 1);
    CHECK_INT(then_renders, 0);
    CHECK_STR(nth_label_text(scr, 0), "ELSE");

    lv_subject_set_int(&page, 1);
    CHECK_INT(then_renders, 1);
    CHECK_STR(nth_label_text(scr, 0), "THEN");

    /* 值变了但分支没变 -> 不应该重建 */
    lv_subject_set_int(&page, 5);
    lv_subject_set_int(&page, 7);
    CHECK_INT(else_renders, 2);
    CHECK_INT(then_renders, 1);
    CHECK_STR(nth_label_text(scr, 0), "ELSE");

    lv_subject_deinit(&page);
}

/* ---- 5. v-for ---- */
static const char * const fruit[] = {"apple", "banana", "cherry", "date", "elderberry"};
static int item_renders;

static UI_ITEM(fruit_item)
{
    item_renders++;
    UI_LABEL(.text = fruit[index]);
}

static void test_v_for(void)
{
    printf("test_v_for\n");
    lv_obj_t * scr = fresh_screen();

    lv_subject_t count;
    lv_subject_t inc_count;
    lv_subject_init_int(&count, 2);
    lv_subject_init_int(&inc_count, 2);

    UI_MOUNT(scr) {
        UI_VBOX() {
            UI_FOR(.count = &count, .item_render = fruit_item);
            UI_FOR(.count = &inc_count, .item_render = fruit_item, .incremental = 1);
        }
    }

    lv_obj_t * vbox = lv_obj_get_child(scr, 0);
    lv_obj_t * full_mount = lv_obj_get_child(vbox, 0);
    lv_obj_t * inc_mount  = lv_obj_get_child(vbox, 1);

    CHECK_INT(lv_obj_get_child_count(full_mount), 2);
    CHECK_INT(lv_obj_get_child_count(inc_mount), 2);
    CHECK_STR(lv_label_get_text(lv_obj_get_child(full_mount, 0)), "apple");
    CHECK_STR(lv_label_get_text(lv_obj_get_child(full_mount, 1)), "banana");

    /* 扩容 */
    item_renders = 0;
    lv_subject_set_int(&count, 4);
    CHECK_INT(lv_obj_get_child_count(full_mount), 4);
    CHECK_INT(item_renders, 4);                          /* 全量重建：4 次 */
    CHECK_STR(lv_label_get_text(lv_obj_get_child(full_mount, 3)), "date");

    item_renders = 0;
    lv_subject_set_int(&inc_count, 4);
    CHECK_INT(lv_obj_get_child_count(inc_mount), 4);
    CHECK_INT(item_renders, 2);                          /* 增量：只渲染新增的 2 项 */

    /* 缩容 */
    lv_subject_set_int(&count, 1);
    lv_subject_set_int(&inc_count, 1);
    CHECK_INT(lv_obj_get_child_count(full_mount), 1);
    CHECK_INT(lv_obj_get_child_count(inc_mount), 1);
    CHECK_STR(lv_label_get_text(lv_obj_get_child(inc_mount, 0)), "apple");

    lv_subject_deinit(&count);
    lv_subject_deinit(&inc_count);
}

/* ---- 6. computed ---- */
static void compute_sum(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud)
{
    LV_UNUSED(cnt);
    LV_UNUSED(ud);
    lv_subject_set_int(out, ui_src_int(src, 0) + ui_src_int(src, 1));
}

static void test_computed(void)
{
    printf("test_computed\n");
    lv_obj_t * scr = fresh_screen();

    lv_subject_t a, b, sum;
    lv_subject_init_int(&a, 2);
    lv_subject_init_int(&b, 3);
    lv_subject_init_int(&sum, 0);

    static ui_computed_t computed;
    UI_COMPUTED(&computed, &sum, compute_sum, &a, &b);

    UI_MOUNT(scr) {
        UI_LABEL(.bind = &sum, .fmt = "sum=%d");
    }

    CHECK_INT(lv_subject_get_int(&sum), 5);
    CHECK_STR(nth_label_text(scr, 0), "sum=5");

    lv_subject_set_int(&a, 10);
    CHECK_INT(lv_subject_get_int(&sum), 13);
    CHECK_STR(nth_label_text(scr, 0), "sum=13");         /* 派生状态也能直接绑定 UI */

    lv_subject_set_int(&b, 7);
    CHECK_INT(lv_subject_get_int(&sum), 17);

    /* 解除订阅后不再重算 */
    ui_computed_deinit(&computed);
    lv_subject_set_int(&a, 0);
    CHECK_INT(lv_subject_get_int(&sum), 17);

    lv_subject_deinit(&a);
    lv_subject_deinit(&b);
    lv_subject_deinit(&sum);
}

/* ---- 7. 异步任务：后台线程 -> 线程安全回调 -> 状态 -> UI ---- */
static void slow_work(ui_async_task_t * task)
{
    /* 这里是工作线程，绝不能碰任何 lv_* API */
    usleep(60 * 1000);
    ui_async_set_resultf(task, "hello from worker (%d)", *(int *)ui_async_get_user_data(task));
}

static void failing_work(ui_async_task_t * task)
{
    usleep(20 * 1000);
    ui_async_fail(task, 42, "boom");
}

static void test_async(void)
{
    printf("test_async\n");
    lv_obj_t * scr = fresh_screen();

    lv_subject_t state, result;
    static char buf[128];
    static char prev_buf[128];
    lv_subject_init_int(&state, UI_ASYNC_IDLE);
    lv_subject_init_string(&result, buf, prev_buf, sizeof(buf), "");

    UI_MOUNT(scr) {
        UI_VBOX() {
            UI_LABEL(.bind = &result);
        }
    }

    static int payload = 7;
    UI_ASYNC(.work = slow_work, .user_data = &payload, .state = &state, .result_subject = &result);

    /* 启动瞬间就进入 LOADING，界面可以立刻显示加载动画 */
    CHECK_INT(lv_subject_get_int(&state), UI_ASYNC_LOADING);

    pump(400);

    CHECK_INT(lv_subject_get_int(&state), UI_ASYNC_OK);
    CHECK_STR(lv_subject_get_string(&result), "hello from worker (7)");
    CHECK_STR(nth_label_text(scr, 0), "hello from worker (7)");   /* UI 自动同步 */

    /* 失败路径 */
    UI_ASYNC(.work = failing_work, .state = &state);
    pump(300);
    CHECK_INT(lv_subject_get_int(&state), UI_ASYNC_ERROR);

    /* 工作线程直接改状态也要安全 */
    ui_subject_set_int_async(&state, 99);
    pump(100);
    CHECK_INT(lv_subject_get_int(&state), 99);

    lv_subject_deinit(&state);
    lv_subject_deinit(&result);
}

/* ---- 8. 并发压力：多个后台线程同时往 UI 线程投递 ---- */
#define STRESS_THREADS  8
#define STRESS_POSTS    50

static lv_subject_t stress_counter;
static int stress_expected;

static void stress_work(ui_async_task_t * task)
{
    LV_UNUSED(task);
    for(int i = 0; i < STRESS_POSTS; i++) {
        /* 工作线程唯一合法的状态更新方式 */
        ui_subject_set_int_async(&stress_counter, i);
        if((i % 7) == 0) usleep(200);
    }
}

static void stress_bump(void * user_data)
{
    LV_UNUSED(user_data);
    stress_expected++;
}

static void test_async_stress(void)
{
    printf("test_async_stress\n");
    lv_obj_t * scr = fresh_screen();

    lv_subject_init_int(&stress_counter, -1);
    stress_expected = 0;

    UI_MOUNT(scr) {
        UI_LABEL(.bind = &stress_counter, .fmt = "%d");
    }

    for(int t = 0; t < STRESS_THREADS; t++) {
        UI_ASYNC(.work = stress_work);
    }

    /* 同时让主线程也投递，覆盖"同线程 post"的路径 */
    for(int i = 0; i < 10; i++) ui_async_post(stress_bump, NULL);

    pump(1500);

    CHECK_INT(stress_expected, 10);
    CHECK_INT(lv_subject_get_int(&stress_counter), STRESS_POSTS - 1);
    CHECK_STR(nth_label_text(scr, 0), "49");

    lv_subject_deinit(&stress_counter);
}

/* ---- 9. popen() 真实外部命令 ---- */
static void test_async_shell(void)
{
    printf("test_async_shell\n");

    lv_subject_t state, out;
    static char buf[256];
    static char prev[256];
    lv_subject_init_int(&state, UI_ASYNC_IDLE);
    lv_subject_init_string(&out, buf, prev, sizeof(buf), "");

    ui_async_shell("echo declarative-lvgl", &out, &state);
    CHECK_INT(lv_subject_get_int(&state), UI_ASYNC_LOADING);

    pump(1500);

    CHECK_INT(lv_subject_get_int(&state), UI_ASYNC_OK);
    CHECK_STR(lv_subject_get_string(&out), "declarative-lvgl");

    /* 失败命令：退出码非 0 -> ERROR 分支 */
    ui_async_shell("exit 3", NULL, &state);
    pump(1500);
    CHECK_INT(lv_subject_get_int(&state), UI_ASYNC_ERROR);

    lv_subject_deinit(&state);
    lv_subject_deinit(&out);
}

/* ---- 10. 回归：ui_async_cancel 用在已结束的任务上（曾是 use-after-free） ---- */
static void trivial_work(ui_async_task_t * task)
{
    ui_async_set_result(task, "ok");
}

static int cancelled_done_calls;
static void cancel_done_cb(ui_async_task_t * task)
{
    cancelled_done_calls++;
    /* 被取消的任务也会走到 done，用来释放自己的资源 */
    free(ui_async_get_user_data(task));
}

static void slow_cancellable(ui_async_task_t * task)
{
    for(int i = 0; i < 100 && !ui_async_is_cancelled(task); i++) usleep(2000);
    ui_async_set_result(task, "finished anyway");
}

static void test_async_cancel_safety(void)
{
    printf("test_async_cancel_safety\n");

    lv_subject_t state;
    lv_subject_init_int(&state, UI_ASYNC_IDLE);

    /* (a) 任务结束后再取消：必须是安全的空操作 */
    ui_async_task_t * done_task = UI_ASYNC(.work = trivial_work, .state = &state);
    pump(300);
    CHECK_INT(lv_subject_get_int(&state), UI_ASYNC_OK);
    ui_async_cancel(done_task);              /* 曾经在这里 heap-use-after-free */
    ui_async_cancel(done_task);              /* 重复调用同样安全 */
    CHECK_INT(lv_subject_get_int(&state), UI_ASYNC_OK);

    /* (b) 运行中取消：状态不再变化，但 done 仍会执行以便回收资源 */
    cancelled_done_calls = 0;
    lv_subject_set_int(&state, UI_ASYNC_IDLE);
    char * payload = malloc(16);
    ui_async_task_t * running = UI_ASYNC(.work = slow_cancellable, .done = cancel_done_cb,
                                         .user_data = payload, .state = &state);
    CHECK_INT(lv_subject_get_int(&state), UI_ASYNC_LOADING);
    ui_async_cancel(running);
    pump(600);
    CHECK_INT(cancelled_done_calls, 1);                          /* done 被调用了 */
    CHECK_INT(lv_subject_get_int(&state), UI_ASYNC_LOADING);     /* 状态没有被改写 */

    lv_subject_deinit(&state);
}

/* ---- 11. 回归：UI_FOR 增量模式下每项多个顶层节点 ---- */
static UI_ITEM(two_node_item)
{
    UI_LABEL(.text = "a");
    UI_LABEL(.text = "b");
}

static void test_v_for_multi_node(void)
{
    printf("test_v_for_multi_node\n");
    lv_obj_t * scr = fresh_screen();

    lv_subject_t count;
    lv_subject_init_int(&count, 2);
    lv_obj_t * mount = NULL;

    UI_MOUNT(scr) {
        UI_VBOX() {
            UI_FOR(.count = &count, .item_render = two_node_item, .incremental = 1, .ref = &mount);
        }
    }

    CHECK_INT(lv_obj_get_child_count(mount), 4);      /* 2 项 x 2 节点 */

    lv_subject_set_int(&count, 3);
    CHECK_INT(lv_obj_get_child_count(mount), 6);      /* 曾经错误地删成 3 个 */

    lv_subject_set_int(&count, 1);
    CHECK_INT(lv_obj_get_child_count(mount), 2);      /* 按整项收缩 */

    lv_subject_deinit(&count);
}

/* ---- 12. 回归：UI_FOR / UI_IF 不再占用 user_data ---- */
static UI_ITEM(plain_item)
{
    UI_LABEL(.text = "x");
}

static void mark_user_data(lv_obj_t * obj, void * ud)
{
    LV_UNUSED(ud);
    lv_obj_set_user_data(obj, (void *)(uintptr_t)0xBEEF);
}

static void test_mount_user_data_is_free(void)
{
    printf("test_mount_user_data_is_free\n");
    lv_obj_t * scr = fresh_screen();

    lv_subject_t count;
    lv_subject_init_int(&count, 2);
    lv_obj_t * mount = NULL;

    UI_MOUNT(scr) {
        UI_VBOX() {
            UI_FOR(.count = &count, .item_render = plain_item, .init = mark_user_data, .ref = &mount);
        }
    }

    /* 使用者放在 user_data 里的东西必须原封不动 */
    CHECK((uintptr_t)lv_obj_get_user_data(mount) == 0xBEEF, "framework overwrote user_data");

    /* 而 ui_for_refresh 依然能找到自己的描述符 */
    CHECK_INT(lv_obj_get_child_count(mount), 2);
    ui_for_refresh(mount);
    CHECK_INT(lv_obj_get_child_count(mount), 2);
    CHECK((uintptr_t)lv_obj_get_user_data(mount) == 0xBEEF, "user_data lost after refresh");

    lv_subject_deinit(&count);
}

/* ---- 13. 回归：computed 初始化只算一次 ---- */
static int compute_call_count;
static void counting_compute(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud)
{
    LV_UNUSED(cnt);
    LV_UNUSED(ud);
    compute_call_count++;
    lv_subject_set_int(out, ui_src_int(src, 0) + ui_src_int(src, 1) + ui_src_int(src, 2));
}

static void test_computed_init_once(void)
{
    printf("test_computed_init_once\n");

    lv_subject_t a, b, c, out;
    lv_subject_init_int(&a, 1);
    lv_subject_init_int(&b, 2);
    lv_subject_init_int(&c, 3);
    lv_subject_init_int(&out, 0);

    static ui_computed_t handle;
    compute_call_count = 0;
    UI_COMPUTED(&handle, &out, counting_compute, &a, &b, &c);

    CHECK_INT(compute_call_count, 1);        /* 曾经是 3（每个源各触发一次） */
    CHECK_INT(lv_subject_get_int(&out), 6);

    compute_call_count = 0;
    lv_subject_set_int(&b, 20);
    CHECK_INT(compute_call_count, 1);
    CHECK_INT(lv_subject_get_int(&out), 24);

    ui_computed_deinit(&handle);
    lv_subject_deinit(&a);
    lv_subject_deinit(&b);
    lv_subject_deinit(&c);
    lv_subject_deinit(&out);
}

/* ---- 14. 自定义控件模板 ---- */
static void test_custom_widget_template(void)
{
    printf("test_custom_widget_template\n");
    lv_obj_t * scr = fresh_screen();

    lv_subject_t rpm;
    lv_subject_init_int(&rpm, 1200);
    lv_obj_t * gauge = NULL;
    lv_obj_t * panel_content = NULL;

    UI_MOUNT(scr) {
        UI_VBOX() {
            /* 叶子型自定义控件，公共属性同样生效 */
            UI_GAUGE(.bind = &rpm, .max = 8000, .knobless = 1, .w = 90, .h = 90, .ref = &gauge);

            /* 组合型自定义控件，块里的节点进内容区 */
            UI_PANEL(.title = "Diagnostics", .accent = UI_RGB(0xF9AB6B)) {
                UI_LABEL(.text = "line 1");
                UI_LABEL(.text = "line 2");
                panel_content = UI_SELF;
            }
        }
    }

    CHECK(gauge != NULL, "gauge not created");
    CHECK_INT(lv_arc_get_value(gauge), 1200);

    lv_obj_update_layout(scr);                       /* 读实际几何前先跑一次布局 */
    CHECK_INT(lv_obj_get_width(gauge), 90);          /* 公共属性 .w 被应用 */

    lv_subject_set_int(&rpm, 5000);
    CHECK_INT(lv_arc_get_value(gauge), 5000);        /* 数据驱动同样生效 */

    CHECK(panel_content != NULL, "panel content missing");
    CHECK_INT(lv_obj_get_child_count(panel_content), 2);   /* 子节点落在内容区而非根节点 */

    lv_subject_deinit(&rpm);
}

/* ---- 15. UI_MATCH：一个状态多个分支 ---- */
static int match_renders[4];

static UI_FRAGMENT(case_a) { match_renders[0]++; UI_LABEL(.text = "A"); }
static UI_FRAGMENT(case_b) { match_renders[1]++; UI_LABEL(.text = "B"); }
static UI_FRAGMENT(case_c) { match_renders[2]++; UI_LABEL(.text = "C"); }
static UI_FRAGMENT(case_default) { match_renders[3]++; UI_LABEL(.text = "OTHER"); }

static void test_match(void)
{
    printf("test_match\n");
    lv_obj_t * scr = fresh_screen();

    lv_subject_t state;
    lv_subject_init_int(&state, 1);
    lv_memzero(match_renders, sizeof(match_renders));

    lv_obj_t * vbox = NULL;
    UI_MOUNT(scr) {
        UI_VBOX(.ref = &vbox) {
            UI_MATCH(&state) {
                UI_CASE(1, case_a)
                UI_CASE(2, case_b)
                UI_CASE(3, case_c)
                UI_DEFAULT(case_default)
            }
        }
    }

    /* N 个分支只占一个挂载点（写 N 个 UI_IF 会占 N 个） */
    CHECK_INT(lv_obj_get_child_count(vbox), 1);

    /* 注册即触发：命中的分支建树时就渲染好了 */
    CHECK_INT(match_renders[0], 1);
    CHECK_STR(nth_label_text(scr, 0), "A");

    lv_subject_set_int(&state, 3);
    CHECK_INT(match_renders[2], 1);
    CHECK_STR(nth_label_text(scr, 0), "C");
    CHECK_INT(match_renders[1], 0);                  /* 没命中的分支从未被渲染 */

    lv_subject_set_int(&state, 99);
    CHECK_INT(match_renders[3], 1);                  /* 落到兜底分支 */
    CHECK_STR(nth_label_text(scr, 0), "OTHER");

    /* 值变了但仍落在同一分支 -> 不重建 */
    lv_subject_set_int(&state, 100);
    CHECK_INT(match_renders[3], 1);
    CHECK_STR(nth_label_text(scr, 0), "OTHER");

    lv_subject_set_int(&state, 1);
    CHECK_INT(match_renders[0], 2);
    CHECK_STR(nth_label_text(scr, 0), "A");

    lv_subject_deinit(&state);
}

/* ---- 16. .show_when / .hide_when / .disable_when：真值语义，无参考值陷阱 ---- */
static void test_when_props(void)
{
    printf("test_when_props\n");
    lv_obj_t * scr = fresh_screen();

    lv_subject_t on, busy;
    lv_subject_init_int(&on, 1);
    lv_subject_init_int(&busy, 0);

    lv_obj_t * shown = NULL, * hidden = NULL, * btn = NULL;
    UI_MOUNT(scr) {
        UI_VBOX() {
            UI_LABEL(.text = "visible when on", .show_when = &on, .ref = &shown);
            UI_LABEL(.text = "hidden when on", .hide_when = &on, .ref = &hidden);
            UI_BUTTON(.text = "act", .disable_when = &busy, .ref = &btn);
        }
    }

    /* on = 1（真）-> show_when 显示，hide_when 隐藏。不需要写参考值 */
    CHECK(!lv_obj_has_flag(shown, LV_OBJ_FLAG_HIDDEN), "show_when should show on truthy");
    CHECK(lv_obj_has_flag(hidden, LV_OBJ_FLAG_HIDDEN), "hide_when should hide on truthy");
    CHECK(!lv_obj_has_state(btn, LV_STATE_DISABLED), "should be enabled while not busy");

    lv_subject_set_int(&on, 0);
    CHECK(lv_obj_has_flag(shown, LV_OBJ_FLAG_HIDDEN), "show_when should hide on 0");
    CHECK(!lv_obj_has_flag(hidden, LV_OBJ_FLAG_HIDDEN), "hide_when should show on 0");

    lv_subject_set_int(&busy, 1);
    CHECK(lv_obj_has_state(btn, LV_STATE_DISABLED), "disable_when should disable on truthy");

    lv_subject_deinit(&on);
    lv_subject_deinit(&busy);
}

/* ---- 17. UI_COMPUTED_INT2：计算函数直接收值返回值 ---- */
static int32_t times(int32_t a, int32_t b)
{
    return a * b;
}

static void test_computed_int2(void)
{
    printf("test_computed_int2\n");

    lv_subject_t qty, price, total;
    lv_subject_init_int(&qty, 3);
    lv_subject_init_int(&price, 7);
    lv_subject_init_int(&total, 0);

    static ui_computed_t handle;
    UI_COMPUTED_INT2(&handle, &total, times, &qty, &price);

    CHECK_INT(lv_subject_get_int(&total), 21);
    lv_subject_set_int(&qty, 5);
    CHECK_INT(lv_subject_get_int(&total), 35);

    ui_computed_deinit(&handle);
    lv_subject_deinit(&qty);
    lv_subject_deinit(&price);
    lv_subject_deinit(&total);
}

/* ---- 18. 多分辨率：屏幕尺寸即状态 ---- */
static int compact_renders;
static int wide_renders;

static UI_FRAGMENT(compact_layout) { compact_renders++; UI_LABEL(.text = "COMPACT"); }
static UI_FRAGMENT(wide_layout)    { wide_renders++;    UI_LABEL(.text = "WIDE"); }

static void test_responsive(void)
{
    printf("test_responsive\n");
    lv_obj_t * scr = fresh_screen();

    lv_display_t * disp = lv_display_get_default();
    lv_display_set_resolution(disp, 320, 480);          /* 先切到小屏 */
    ui_responsive_init(disp);
    ui_responsive_set_design_width(320);                /* 设计稿按 320 画的 */

    CHECK_INT(lv_subject_get_int(&ui_viewport_w), 320);
    CHECK_INT(lv_subject_get_int(&ui_viewport_class), UI_SIZE_XS);
    CHECK_INT(lv_subject_get_int(&ui_viewport_is_narrow), 1);
    CHECK_INT(lv_subject_get_int(&ui_viewport_is_wide), 0);
    CHECK_INT(lv_subject_get_int(&ui_viewport_landscape), 0);

    /* 设计稿 = 实际宽度 -> 1:1 */
    CHECK_INT(UI_DP(16), 16);
    CHECK_INT(UI_VW(50), 160);
    CHECK_INT(UI_VH(25), 120);
    CHECK_INT(UI_RV_VP(4, 8, 12, 16), 4);                  /* XS 档 */

    compact_renders = 0;
    wide_renders = 0;

    lv_obj_t * sidebar = NULL;
    lv_obj_t * stack = NULL;
    UI_MOUNT(scr) {
        UI_VBOX() {
            /* 实时：窄屏隐藏侧栏，不需要重建 */
            UI_LABEL(.text = "sidebar", .show_when = &ui_viewport_is_wide, .ref = &sidebar);

            /* 实时：方向随屏幕宽度翻转 */
            UI_STACK(.breakpoint = UI_SIZE_MD, .ref = &stack) {
                UI_LABEL(.text = "a");
                UI_LABEL(.text = "b");
            }

            /* 重建：整块布局按档位切换 */
            UI_MATCH(&ui_viewport_class) {
                UI_CASE(UI_SIZE_XS, compact_layout)
                UI_CASE(UI_SIZE_SM, compact_layout)
                UI_DEFAULT(wide_layout)
            }
        }
    }

    CHECK(lv_obj_has_flag(sidebar, LV_OBJ_FLAG_HIDDEN), "sidebar should hide on a narrow screen");
    CHECK_INT(lv_obj_get_style_flex_flow(stack, LV_PART_MAIN), LV_FLEX_FLOW_COLUMN);
    CHECK_INT(compact_renders, 1);
    CHECK_INT(wide_renders, 0);

    /* ---- 换成大屏：所有东西都应当自己跟上 ---- */
    lv_display_set_resolution(disp, 1280, 720);

    CHECK_INT(lv_subject_get_int(&ui_viewport_w), 1280);
    CHECK_INT(lv_subject_get_int(&ui_viewport_class), UI_SIZE_LG);
    CHECK_INT(lv_subject_get_int(&ui_viewport_is_wide), 1);
    CHECK_INT(lv_subject_get_int(&ui_viewport_landscape), 1);

    CHECK(!lv_obj_has_flag(sidebar, LV_OBJ_FLAG_HIDDEN), "sidebar should appear on a wide screen");
    CHECK_INT(lv_obj_get_style_flex_flow(stack, LV_PART_MAIN), LV_FLEX_FLOW_ROW);
    CHECK_INT(wide_renders, 1);                         /* 布局块被重建了 */

    /* 等比缩放跟着走：1280/320 = 4 倍 */
    CHECK_INT(ui_responsive_get_ui_scale(), 4000);
    CHECK_INT(UI_DP(16), 64);
    CHECK_INT(UI_VW(50), 640);
    CHECK_INT(UI_RV_VP(4, 8, 12, 16), 16);                 /* 现在是 LG 档 */

    /* ---- 中间档 + 自定义断点 ---- */
    lv_display_set_resolution(disp, 800, 600);
    CHECK_INT(lv_subject_get_int(&ui_viewport_class), UI_SIZE_MD);
    CHECK_INT(UI_RV_VP(4, 8, 12, 16), 12);

    ui_responsive_set_breakpoints(400, 600, 900);       /* 改断点后 800 落在 MD */
    CHECK_INT(lv_subject_get_int(&ui_viewport_class), UI_SIZE_MD);
    ui_responsive_set_breakpoints(400, 600, 700);       /* 现在 800 >= 700 -> LG */
    CHECK_INT(lv_subject_get_int(&ui_viewport_class), UI_SIZE_LG);

    /* 竖屏（旋转）也走同一条路径 */
    lv_display_set_resolution(disp, 480, 800);
    CHECK_INT(lv_subject_get_int(&ui_viewport_landscape), 0);

    ui_responsive_deinit();
    lv_display_set_resolution(disp, 240, 320);          /* 恢复，免得影响后续用例 */
}

/* ---- 18b. 容器查询：组件按"给了我多少地方"排版，而不是按屏幕多大 ---- */

static int cq_compact_renders, cq_wide_renders, cq_pinned_renders, cq_adapt_calls;

static UI_FRAGMENT(cq_compact) { cq_compact_renders++; UI_LABEL(.text = "C"); }
static UI_FRAGMENT(cq_wide)    { cq_wide_renders++;    UI_LABEL(.text = "W"); }
static UI_FRAGMENT(cq_pinned)  { cq_pinned_renders++;  UI_LABEL(.text = "P"); }

static lv_subject_t cq_pin;   /**< 永远不变，用来验证 `.rebuild_when` 确实是另一条触发路径 */

static void cq_adapt_cb(lv_obj_t * obj, ui_size_class_t cls, void * user_data)
{
    LV_UNUSED(cls);
    LV_UNUSED(user_data);
    cq_adapt_calls++;
    lv_obj_set_style_pad_all(obj, ui_rv_of(obj, 2, 4, 8, 16), 0);
}

static void test_container_query(void)
{
    printf("test_container_query\n");
    lv_obj_t * scr = fresh_screen();

    lv_display_t * disp = lv_display_get_default();
    lv_display_set_resolution(disp, 1280, 720);         /* 屏幕是 LG */
    ui_responsive_init(disp);
    lv_subject_init_int(&cq_pin, 7);

    cq_compact_renders = cq_wide_renders = cq_pinned_renders = cq_adapt_calls = 0;

    lv_obj_t * panel = NULL, * inner = NULL, * outside = NULL;
    lv_obj_t * detail = NULL, * mini = NULL, * adapted = NULL, * stack = NULL, * nested = NULL;

    UI_MOUNT(scr) {
        UI_HBOX(.w = UI_FILL, .h = UI_FILL, .pad = UI_ZERO, .gap = UI_ZERO) {
            /* 屏幕 1280（LG），面板只有 300（XS）。里面的一切都该按 XS 排 */
            UI_VBOX(.ref = &panel, .w = 300, .h = UI_FILL, .pad = UI_ZERO, .query = 1) {
                UI_LABEL(.text = "detail", .ref = &detail, .show_from = UI_MD);
                UI_LABEL(.text = "mini",   .ref = &mini,   .show_upto = UI_SM);

                UI_VBOX(.ref = &inner, .w = UI_FILL, .pad = UI_ZERO) {
                    UI_LABEL(.text = "deep");
                }

                /* 自己也是上下文，而且比外面那层宽。用来把两条查找规则区分开：
                 * `.show_from` 只往祖先找（否则"我显不显示"就取决于"我多宽"，
                 * 成了自我指涉），`UI_RV()` / ui_adapt() 则从自己算起 */
                UI_VBOX(.ref = &nested, .w = 900, .query = 1, .show_from = UI_MD);

                UI_STACK(.breakpoint = UI_SIZE_MD, .ref = &stack) {
                    UI_LABEL(.text = "a");
                    UI_LABEL(.text = "b");
                }

                UI_VBOX(.ref = &adapted, .w = UI_FILL);

                UI_MATCH(UI_CQ_CLASS(), .w = UI_FILL, .h = UI_CONTENT) {
                    UI_CASE(UI_SIZE_XS, cq_compact)
                    UI_CASE(UI_SIZE_SM, cq_compact)
                    UI_DEFAULT(cq_wide)
                }

                /* 分支由 cq_pin 选（它从不变），重建由容器档位触发 */
                UI_MATCH(&cq_pin, .rebuild_when = UI_CQ_CLASS(), .w = UI_FILL, .h = UI_CONTENT) {
                    UI_DEFAULT(cq_pinned)
                }
            }

            UI_LABEL(.text = "outside", .ref = &outside);
        }
    }

    ui_adapt(adapted, cq_adapt_cb, NULL);
    lv_obj_update_layout(scr);

    /* ---- 1. 核心命题：同一棵树里，参照物取决于你在哪 ---- */
    CHECK_INT(ui_viewport_get_class(), UI_SIZE_LG);
    CHECK_INT(ui_size_class_of(panel), UI_SIZE_XS);
    CHECK_INT(ui_size_class_of(inner), UI_SIZE_XS);      /* 隔了一层也认得 */
    CHECK_INT(ui_size_class_of(outside), UI_SIZE_LG);    /* 面板外面 -> 视口 */
    CHECK_INT(ui_size_class_of(NULL), UI_SIZE_LG);

    CHECK(ui_container_query_is_context(panel), "the panel should be a query context");
    CHECK(!ui_container_query_is_context(inner), "a plain child is not a context");
    CHECK(ui_container_query_context(inner) == panel, "nearest context should be the panel");
    CHECK(ui_container_query_context(outside) == NULL, "outside the panel there is no context");
    CHECK(ui_container_query_class(outside) == &ui_viewport_class, "fallback must be the viewport");
    CHECK_INT(lv_subject_get_int(ui_container_query_width(inner)), lv_obj_get_content_width(panel));

    /* ---- 2. `.show_from` / `.show_upto` 看的是容器，且实时生效 ---- */
    CHECK(lv_obj_has_flag(detail, LV_OBJ_FLAG_HIDDEN), "detail must hide in a 300px container");
    CHECK(!lv_obj_has_flag(mini, LV_OBJ_FLAG_HIDDEN), "mini must show in a 300px container");

    /* 两条查找规则的分界线：nested 自己 900px（MD），但它装在 300px（XS）里。
     * `.show_from` 问的是祖先 -> 藏起来；`ui_size_class_of` 从自己算起 -> MD */
    CHECK(lv_obj_has_flag(nested, LV_OBJ_FLAG_HIDDEN),
          ".show_from must ask the ancestors, not the object's own width");
    CHECK_INT(ui_size_class_of(nested), UI_SIZE_MD);

    /* ---- 3. UI_STACK 也按容器翻转，不是按屏幕 ---- */
    CHECK_INT(lv_obj_get_style_flex_flow(stack, LV_PART_MAIN), LV_FLEX_FLOW_COLUMN);

    /* ---- 4. UI_MATCH 按容器档位选分支，且建树时只建一次 ---- */
    CHECK_INT(cq_compact_renders, 1);
    CHECK_INT(cq_wide_renders, 0);
    CHECK_INT(cq_pinned_renders, 1);
    CHECK_INT(cq_adapt_calls, 1);
    CHECK_INT(lv_obj_get_style_pad_left(adapted, LV_PART_MAIN), 2);

    /* ---- 5. 容器变宽：屏幕一动没动，里面的一切都跟着换档 ---- */
    lv_obj_set_width(panel, 900);
    lv_obj_update_layout(scr);

    CHECK_INT(ui_viewport_get_class(), UI_SIZE_LG);      /* 屏幕没变 */
    CHECK_INT(ui_size_class_of(inner), UI_SIZE_MD);
    CHECK(!lv_obj_has_flag(detail, LV_OBJ_FLAG_HIDDEN), "detail must appear in a 900px container");
    CHECK(!lv_obj_has_flag(nested, LV_OBJ_FLAG_HIDDEN), "nested must appear once its ancestor is MD");
    CHECK(lv_obj_has_flag(mini, LV_OBJ_FLAG_HIDDEN), "mini must hide in a 900px container");
    CHECK_INT(lv_obj_get_style_flex_flow(stack, LV_PART_MAIN), LV_FLEX_FLOW_ROW);
    CHECK_INT(cq_wide_renders, 1);
    CHECK_INT(cq_compact_renders, 1);                    /* 没有多余重建 */
    CHECK_INT(cq_pinned_renders, 2);                     /* 分支没变，但 rebuild_when 触发了 */
    CHECK_INT(cq_adapt_calls, 2);
    CHECK_INT(lv_obj_get_style_pad_left(adapted, LV_PART_MAIN), 8);

    /* ---- 6. 档位内部改宽度不该惊动任何人 ---- */
    lv_obj_set_width(panel, 950);                        /* 900 和 950 同属 MD */
    lv_obj_update_layout(scr);
    CHECK_INT(cq_wide_renders, 1);
    CHECK_INT(cq_pinned_renders, 2);
    CHECK_INT(cq_adapt_calls, 2);

    /* ---- 7. 上下文销毁：子孙还挂在它的 subject 上，不能崩也不能泄漏 ---- */
    lv_obj_delete(panel);
    lv_obj_update_layout(scr);
    CHECK(!ui_container_query_is_context(panel), "the context must unregister itself on delete");
    CHECK_INT(ui_size_class_of(outside), UI_SIZE_LG);

    lv_subject_deinit(&cq_pin);
    ui_responsive_deinit();
    lv_display_set_resolution(disp, 240, 320);
}

/* ---- 18c. 两条缩放轴互不干扰 ---- */
static void test_scale_axes(void)
{
    printf("test_scale_axes\n");
    fresh_screen();

    lv_display_t * disp = lv_display_get_default();
    lv_display_set_resolution(disp, 1280, 720);
    ui_responsive_init(disp);

    /* 默认两条轴都是 1:1 */
    CHECK_INT(ui_responsive_get_ui_scale(), 1000);
    CHECK_INT(ui_responsive_get_text_scale(), 1000);
    CHECK_INT(UI_DP(10), 10);
    CHECK_INT(UI_SP(10), 10);

    ui_responsive_set_design_width(640);                 /* 1280/640 = 2 倍 */
    CHECK_INT(ui_responsive_get_ui_scale(), 2000);
    CHECK_INT(UI_DP(10), 20);
    CHECK_INT(UI_SP(10), 20);

    /* 用户把字号调大 1.5 倍：只有文字变，间距一动不动 —— 这正是拆开的意义 */
    ui_responsive_set_text_scale(1500);
    CHECK_INT(UI_DP(10), 20);
    CHECK_INT(UI_SP(10), 30);
    CHECK_INT(UI_PX(10), 10);                            /* 原样像素谁都不跟 */

    /* 显式设 UI 缩放之后不再跟随设计稿宽度 */
    ui_responsive_set_ui_scale(1500);
    lv_display_set_resolution(disp, 640, 480);
    CHECK_INT(ui_responsive_get_ui_scale(), 1500);
    CHECK_INT(UI_DP(10), 15);

    /* deinit 要把两条轴都恢复出厂 */
    ui_responsive_deinit();
    CHECK_INT(ui_responsive_get_ui_scale(), 1000);
    CHECK_INT(ui_responsive_get_text_scale(), 1000);
    lv_display_set_resolution(disp, 240, 320);
}

/* ---- 19. 模态弹窗 ---- */
typedef enum { DLG_NONE = 0, DLG_DELETE = 1, DLG_ABOUT = 2 } test_dialog_t;

static lv_subject_t t_dialog;
static lv_subject_t t_deleted;
static int delete_dlg_renders;
static int about_dlg_renders;

static UI_FRAGMENT(delete_dialog)
{
    delete_dlg_renders++;
    UI_DIALOG(.title = "Delete?", .text = "This cannot be undone.") {
        UI_BUTTON(.text = "Cancel", UI_CLOSES(&t_dialog));
        UI_BUTTON(.text = "Delete", .click_set = &t_deleted, .click_value = 1);
    }
}

static UI_FRAGMENT(about_dialog)
{
    about_dlg_renders++;
    UI_DIALOG(.title = "About") {
        UI_BUTTON(.text = "OK", UI_CLOSES(&t_dialog));
    }
}

/** 找到弹窗宿主：它是 lv_layer_top() 的子节点 */
static lv_obj_t * modal_host(void)
{
    lv_obj_t * layer = lv_layer_top();
    return lv_obj_get_child_count(layer) > 0 ? lv_obj_get_child(layer, 0) : NULL;
}

static void test_modal(void)
{
    printf("test_modal\n");
    lv_obj_t * scr = fresh_screen();

    lv_subject_init_int(&t_dialog, DLG_NONE);
    lv_subject_init_int(&t_deleted, 0);
    delete_dlg_renders = 0;
    about_dlg_renders = 0;

    /* 弹窗声明在普通界面里，但它不该变成这里的子节点 */
    lv_obj_t * page = NULL;
    UI_MOUNT(scr) {
        UI_VBOX(.ref = &page) {
            UI_BUTTON(.text = "Delete...", .click_set = &t_dialog, .click_value = DLG_DELETE);

            UI_MODAL(&t_dialog, .dismissible = 1) {
                UI_CASE(DLG_DELETE, delete_dialog)
                UI_CASE(DLG_ABOUT,  about_dialog)
            }
        }
    }

    /* 挂在 layer_top 上，而不是声明处的容器里 */
    CHECK_INT(lv_obj_get_child_count(page), 1);          /* 只有那个按钮 */
    lv_obj_t * host = modal_host();
    CHECK(host != NULL, "modal host should live on lv_layer_top()");

    /* 初始关闭：宿主隐藏 -> 不参与命中测试，触摸落到下面的界面 */
    CHECK(lv_obj_has_flag(host, LV_OBJ_FLAG_HIDDEN), "should start closed");
    CHECK_INT(delete_dlg_renders, 0);

    /* 打开 */
    lv_subject_set_int(&t_dialog, DLG_DELETE);
    CHECK(!lv_obj_has_flag(host, LV_OBJ_FLAG_HIDDEN), "should be visible when opened");
    CHECK(lv_obj_has_flag(host, LV_OBJ_FLAG_CLICKABLE), "scrim must absorb input");
    CHECK_INT(delete_dlg_renders, 1);
    CHECK_INT(about_dlg_renders, 0);                     /* 未命中的分支不渲染 */
    CHECK_STR(nth_label_text(host, 0), "Delete?");

    /* 换一个弹窗：旧的销毁、新的渲染 */
    lv_subject_set_int(&t_dialog, DLG_ABOUT);
    CHECK_INT(about_dlg_renders, 1);
    CHECK_STR(nth_label_text(host, 0), "About");

    /* 关闭：内容销毁、宿主隐藏 */
    lv_subject_set_int(&t_dialog, DLG_NONE);
    CHECK(lv_obj_has_flag(host, LV_OBJ_FLAG_HIDDEN), "should hide when closed");

    /* 弹窗里的按钮把结果写回状态 —— 这就是 MVVM 里的"返回值" */
    lv_subject_set_int(&t_dialog, DLG_DELETE);
    CHECK_INT(lv_subject_get_int(&t_deleted), 0);

    lv_obj_t * confirm = find_button(host, "Delete");
    CHECK(confirm != NULL, "Delete button not found in the dialog");
    if(confirm) lv_obj_send_event(confirm, LV_EVENT_CLICKED, NULL);
    CHECK_INT(lv_subject_get_int(&t_deleted), 1);       /* 结果写进了状态 */

    /* "Cancel" 只靠属性就能关闭弹窗，不需要任何回调 */
    lv_obj_t * cancel = find_button(host, "Cancel");
    CHECK(cancel != NULL, "Cancel button not found");
    if(cancel) lv_obj_send_event(cancel, LV_EVENT_CLICKED, NULL);
    CHECK_INT(lv_subject_get_int(&t_dialog), DLG_NONE);
    CHECK(lv_obj_has_flag(host, LV_OBJ_FLAG_HIDDEN), "cancel should close the modal");

    /* 点遮罩空白处关闭 */
    lv_subject_set_int(&t_dialog, DLG_ABOUT);
    CHECK(!lv_obj_has_flag(host, LV_OBJ_FLAG_HIDDEN), "should be open");
    lv_obj_send_event(host, LV_EVENT_CLICKED, NULL);     /* target == host = 点在遮罩上 */
    CHECK_INT(lv_subject_get_int(&t_dialog), DLG_NONE);

    /* 对同一个 subject 重复声明是安全的：宿主被替换而不是叠加 */
    lv_subject_set_int(&t_dialog, DLG_NONE);
    UI_MOUNT(scr) {
        UI_MODAL(&t_dialog) {
            UI_CASE(DLG_ABOUT, about_dialog)
        }
    }
    CHECK_INT(lv_obj_get_child_count(lv_layer_top()), 1);

    ui_modal_destroy(&t_dialog);
    CHECK_INT(lv_obj_get_child_count(lv_layer_top()), 0);

    lv_subject_deinit(&t_dialog);
    lv_subject_deinit(&t_deleted);
}

/* ---- 20. 模态的焦点接管（键盘/编码器） ---- */
static lv_subject_t t_focus_dialog;

static UI_FRAGMENT(two_button_dialog)
{
    UI_DIALOG(.title = "Pick") {
        UI_BUTTON(.text = "A");
        UI_BUTTON(.text = "B");
    }
}

static void dummy_read_cb(lv_indev_t * indev, lv_indev_data_t * data)
{
    LV_UNUSED(indev);
    data->state = LV_INDEV_STATE_RELEASED;
}

static void test_modal_focus_trap(void)
{
    printf("test_modal_focus_trap\n");
    lv_obj_t * scr = fresh_screen();

    /* 造一个键盘输入设备和一个"页面组" */
    lv_indev_t * kb = lv_indev_create();
    lv_indev_set_type(kb, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(kb, dummy_read_cb);

    lv_group_t * page_group = lv_group_create();
    lv_indev_set_group(kb, page_group);

    lv_subject_init_int(&t_focus_dialog, 0);

    UI_MOUNT(scr) {
        UI_VBOX() {
            UI_BUTTON(.text = "open");
            UI_MODAL(&t_focus_dialog) {
                UI_CASE(1, two_button_dialog)
            }
        }
    }

    CHECK(lv_indev_get_group(kb) == page_group, "should start on the page group");

    /* 打开弹窗：输入组被接管，页面上的控件拿不到焦点了 */
    lv_subject_set_int(&t_focus_dialog, 1);
    lv_group_t * modal_group = lv_indev_get_group(kb);
    CHECK(modal_group != page_group, "modal should take over the input group");
    CHECK(modal_group != NULL, "modal group must exist");
    CHECK_INT(lv_group_get_obj_count(modal_group), 2);   /* 只有弹窗里那两个按钮 */

    /* 关闭：原来的组原样还回去 */
    lv_subject_set_int(&t_focus_dialog, 0);
    CHECK(lv_indev_get_group(kb) == page_group, "input group must be restored on close");

    ui_modal_destroy(&t_focus_dialog);
    lv_subject_deinit(&t_focus_dialog);
    lv_group_delete(page_group);
    lv_indev_delete(kb);
}

/* ---- 21. JSON / CSV 取值器 ---- */
static void test_json_csv(void)
{
    printf("test_json_csv\n");

    static const char * weather =
        "{\"latitude\":31.25,\"timezone\":\"Asia/Shanghai\","
        "\"current_units\":{\"temperature_2m\":\"C\"},"
        "\"current\":{\"time\":\"2026-08-01T14:00\",\"temperature_2m\":31.4,"
        "\"wind_speed_10m\":12.6,\"weather_code\":3}}";

    int32_t v;
    CHECK(ui_json_get_fixed(weather, "current.temperature_2m", 10, &v), "temp path");
    CHECK_INT(v, 314);
    CHECK(ui_json_get_fixed(weather, "current.wind_speed_10m", 10, &v), "wind path");
    CHECK_INT(v, 126);
    CHECK(ui_json_get_int(weather, "current.weather_code", &v), "code path");
    CHECK_INT(v, 3);

    char s[40];
    CHECK(ui_json_get_string(weather, "timezone", s, sizeof(s)), "timezone path");
    CHECK_STR(s, "Asia/Shanghai");

    /* 同名键在不同层级下不能串味：current_units 里也有 temperature_2m */
    CHECK(ui_json_get_string(weather, "current_units.temperature_2m", s, sizeof(s)), "nested key");
    CHECK_STR(s, "C");

    /* 不存在的路径要老实返回 false，不能崩 */
    CHECK(!ui_json_get_int(weather, "current.nope", &v), "missing key must fail");
    CHECK(!ui_json_get_int(weather, "nope.nope", &v), "missing object must fail");
    CHECK(!ui_json_get_int("", "a.b", &v), "empty input must fail");
    CHECK(!ui_json_get_int("{\"a\":", "a", &v), "truncated input must fail");

    /* 数组下标 */
    static const char * arr = "{\"rows\":[{\"c\":1},{\"c\":22},{\"c\":333}]}";
    CHECK(ui_json_get_int(arr, "rows[1].c", &v), "array index");
    CHECK_INT(v, 22);
    CHECK(ui_json_get_int(arr, "rows[2].c", &v), "array index 2");
    CHECK_INT(v, 333);
    CHECK(!ui_json_get_int(arr, "rows[9].c", &v), "out of range must fail");

    /* 负数与定点 */
    static const char * neg = "{\"v\":-0.57}";
    CHECK(ui_json_get_fixed(neg, "v", 100, &v), "negative fixed");
    CHECK_INT(v, -57);

    /* CSV：Stooq 的格式 */
    static const char * csv =
        "Symbol,Date,Time,Open,High,Low,Close,Volume\n"
        "AAPL.US,2026-07-31,22:00:04,229.35,232.10,228.90,231.87,41203100\n";

    CHECK(ui_csv_get(csv, 1, 0, s, sizeof(s)), "csv cell");
    CHECK_STR(s, "AAPL.US");
    CHECK(ui_csv_get_fixed(csv, 1, 6, 100, &v), "csv close");
    CHECK_INT(v, 23187);
    CHECK(ui_csv_get_fixed(csv, 1, 3, 100, &v), "csv open");
    CHECK_INT(v, 22935);
    CHECK(!ui_csv_get(csv, 9, 0, s, sizeof(s)), "csv row out of range");
    CHECK(!ui_csv_get(csv, 1, 20, s, sizeof(s)), "csv col out of range");
}

/* ---- 22. 桌面：窗口管理器的界面层 ---- */
/* ---- 22b. 窗口管理器核心逻辑（纯逻辑，不建任何界面） ---- */
static void test_wm_core(void)
{
    printf("test_wm_core\n");

    desk_wm_init();

    /* 工作区 = 屏幕挖掉顶部菜单栏和底部 Dock */
    lv_area_t area = {0, 28, 1279, 739};
    desk_wm_set_workarea(&area);

    /* ---- 1. spawn：同一应用可以开多个实例 ---- */
    int32_t w1 = desk_wm_spawn(DESK_APP_WEATHER);
    int32_t w2 = desk_wm_spawn(DESK_APP_WEATHER);
    int32_t w3 = desk_wm_spawn(DESK_APP_MARKETS);
    CHECK(w1 >= 0 && w2 >= 0 && w3 >= 0, "spawn should succeed");
    CHECK(w1 != w2 && w2 != w3 && w1 != w3, "each window gets its own slot");
    CHECK_INT(lv_subject_get_int(&desk_wm_count), 3);
    CHECK_STR(desk_wm_title(w1), "Weather");
    CHECK_STR(desk_wm_title(w2), "Weather 2");        /* 同应用第二个实例带序号 */
    CHECK_STR(desk_wm_title(w3), "Markets");
    CHECK_STR(lv_subject_get_string(desk_wm_title_subject(w2)), "Weather 2");
    CHECK_INT(lv_subject_get_int(desk_wm_app_subject(w2)), DESK_APP_WEATHER);
    CHECK_INT(lv_subject_get_int(desk_wm_open_subject(w2)), 1);
    CHECK_INT(lv_subject_get_int(desk_wm_visible_subject(w2)), 1);
    CHECK(desk_wm_get(w1)->frame.x1 != desk_wm_get(w2)->frame.x1, "new windows should cascade");

    /* 多实例真正的意义：改一个的几何，另一个纹丝不动 */
    lv_area_t f1 = desk_wm_get(w1)->frame;
    lv_area_t moved = {300, 200, 300 + 400 - 1, 200 + 300 - 1};
    desk_wm_set_frame(w2, &moved);
    CHECK_INT(desk_wm_get(w2)->frame.x1, 300);
    CHECK_INT(desk_wm_get(w1)->frame.x1, f1.x1);
    CHECK_INT(desk_wm_get(w1)->frame.y1, f1.y1);

    /* ---- 2. 焦点与层级 ---- */
    CHECK_INT(lv_subject_get_int(&desk_wm_focused), w3);           /* 最后开的拿焦点 */
    CHECK_INT(lv_subject_get_int(desk_wm_focus_subject(w3)), 1);
    CHECK_INT(lv_subject_get_int(desk_wm_focus_subject(w1)), 0);
    CHECK_INT(desk_wm_z_of(w3), 2);

    desk_wm_focus(w1);
    CHECK_INT(lv_subject_get_int(&desk_wm_focused), w1);
    CHECK_INT(lv_subject_get_int(desk_wm_focus_subject(w3)), 0);   /* 旧焦点被清掉 */
    CHECK_INT(desk_wm_z_of(w1), 2);                                /* 焦点窗置顶 */
    CHECK_INT(desk_wm_z_count(), 3);

    /* z-order 必须是个排列：无重复、无空洞、正反查一致 */
    int  seen[DESK_WIN_MAX] = {0};
    bool z_ok = true;
    for(uint32_t i = 0; i < desk_wm_z_count(); i++) {
        int32_t id = desk_wm_at_z(i);
        if(id < 0 || id >= DESK_WIN_MAX || seen[id]) z_ok = false;
        else seen[id] = 1;
        if(desk_wm_z_of(id) != (int32_t)i) z_ok = false;
    }
    CHECK(z_ok, "z-order must be a permutation with no duplicates");
    CHECK_INT(desk_wm_at_z(desk_wm_z_count()), -1);

    /* 关掉焦点窗，焦点自动落到剩下最上面那个 */
    desk_wm_close(w1);
    CHECK_INT(lv_subject_get_int(&desk_wm_count), 2);
    CHECK_INT(lv_subject_get_int(&desk_wm_focused), w3);
    CHECK_INT(lv_subject_get_int(desk_wm_open_subject(w1)), 0);
    CHECK(desk_wm_get(w1) == NULL, "closed window has no record");
    CHECK_INT(desk_wm_z_count(), 2);

    /* ---- 3. 最小化：藏起来但还活着 ---- */
    desk_wm_minimize(w3);
    CHECK_INT(lv_subject_get_int(desk_wm_open_subject(w3)), 1);      /* Dock 上还有指示点 */
    CHECK_INT(lv_subject_get_int(desk_wm_visible_subject(w3)), 0);   /* 但壳被藏起来 */
    CHECK_INT(lv_subject_get_int(&desk_wm_count), 2);
    CHECK_INT(lv_subject_get_int(&desk_wm_focused), w2);             /* 焦点让出去 */
    desk_wm_focus(w3);
    CHECK_INT(lv_subject_get_int(desk_wm_visible_subject(w3)), 1);
    CHECK_INT(lv_subject_get_int(&desk_wm_focused), w3);

    /* ---- 4. 最大化 -> 还原，几何逐字段回到原样 ---- */
    lv_area_t before = desk_wm_get(w2)->frame;
    desk_wm_toggle_zoom(w2);
    CHECK_INT(desk_wm_get(w2)->state, DESK_WIN_MAXIMIZED);
    CHECK_INT(desk_wm_get(w2)->frame.x1, area.x1);
    CHECK_INT(desk_wm_get(w2)->frame.y1, area.y1);
    CHECK_INT(desk_wm_get(w2)->frame.x2, area.x2);
    CHECK_INT(desk_wm_get(w2)->frame.y2, area.y2);
    desk_wm_toggle_zoom(w2);
    CHECK_INT(desk_wm_get(w2)->state, DESK_WIN_NORMAL);
    CHECK_INT(desk_wm_get(w2)->frame.x1, before.x1);
    CHECK_INT(desk_wm_get(w2)->frame.y1, before.y1);
    CHECK_INT(desk_wm_get(w2)->frame.x2, before.x2);
    CHECK_INT(desk_wm_get(w2)->frame.y2, before.y2);

    /* ---- 5. 贴边：目标矩形与命中判定 ---- */
    lv_area_t t;
    desk_wm_snap_target(DESK_SNAP_LEFT, &t);
    CHECK_INT(t.x1, 0);
    CHECK_INT(t.x2, 639);
    CHECK_INT(t.y1, 28);
    CHECK_INT(t.y2, 739);
    desk_wm_snap_target(DESK_SNAP_RIGHT, &t);
    CHECK_INT(t.x1, 640);
    CHECK_INT(t.x2, 1279);
    desk_wm_snap_target(DESK_SNAP_TOP, &t);
    CHECK_INT(t.x1, 0);
    CHECK_INT(t.x2, 1279);
    CHECK_INT(t.y1, 28);

    CHECK_INT(desk_wm_snap_at(2, 400), DESK_SNAP_LEFT);
    CHECK_INT(desk_wm_snap_at(1277, 400), DESK_SNAP_RIGHT);
    CHECK_INT(desk_wm_snap_at(640, 30), DESK_SNAP_TOP);
    CHECK_INT(desk_wm_snap_at(2, 30), DESK_SNAP_TOP);        /* 角落上顶边优先 */
    CHECK_INT(desk_wm_snap_at(640, 400), DESK_SNAP_NONE);

    /* 连着贴左再贴右，还原点不能被冲掉 */
    lv_area_t pre_snap = desk_wm_get(w2)->frame;
    desk_wm_apply_snap(w2, DESK_SNAP_LEFT);
    CHECK_INT(desk_wm_get(w2)->state, DESK_WIN_TILED_LEFT);
    CHECK_INT(desk_wm_get(w2)->frame.x2, 639);
    desk_wm_apply_snap(w2, DESK_SNAP_RIGHT);
    CHECK_INT(desk_wm_get(w2)->state, DESK_WIN_TILED_RIGHT);
    CHECK_INT(desk_wm_get(w2)->frame.x1, 640);
    desk_wm_apply_snap(w2, DESK_SNAP_NONE);
    CHECK_INT(desk_wm_get(w2)->state, DESK_WIN_NORMAL);
    CHECK_INT(desk_wm_get(w2)->frame.x1, pre_snap.x1);
    CHECK_INT(desk_wm_get(w2)->frame.y1, pre_snap.y1);

    /* ---- 6. 钳制：最小尺寸、最大尺寸、拖出屏幕 ---- */
    lv_area_t tiny = {500, 300, 509, 309};
    desk_wm_set_frame(w2, &tiny);
    CHECK_INT(lv_area_get_width(&desk_wm_get(w2)->frame), DESK_WIN_MIN_W);
    CHECK_INT(lv_area_get_height(&desk_wm_get(w2)->frame), DESK_WIN_MIN_H);

    lv_area_t huge = {0, 0, 4000, 4000};
    desk_wm_set_frame(w2, &huge);
    CHECK_INT(lv_area_get_width(&desk_wm_get(w2)->frame), lv_area_get_width(&area));
    CHECK_INT(lv_area_get_height(&desk_wm_get(w2)->frame), lv_area_get_height(&area));

    /* 拖到工作区外面：左边至少留 DESK_WIN_KEEP_VISIBLE 像素 */
    lv_area_t off = {-5000, 5000, -5000 + 399, 5000 + 299};
    desk_wm_set_frame(w2, &off);
    CHECK_INT(desk_wm_get(w2)->frame.x2, area.x1 + DESK_WIN_KEEP_VISIBLE - 1);
    CHECK(desk_wm_get(w2)->frame.y1 <= area.y2 - DESK_WIN_KEEP_VISIBLE + 1,
          "title bar must stay reachable");

    /* 标题栏不许钻到菜单栏底下，否则再也拖不出来 */
    lv_area_t above = {200, -300, 200 + 399, -300 + 299};
    desk_wm_set_frame(w2, &above);
    CHECK_INT(desk_wm_get(w2)->frame.y1, area.y1);

    int32_t rev = lv_subject_get_int(&desk_wm_geom_rev);
    desk_wm_set_frame(w2, &above);
    CHECK(lv_subject_get_int(&desk_wm_geom_rev) > rev, "commit must bump the geometry revision");

    desk_wm_set_snap_hint(DESK_SNAP_LEFT);
    CHECK_INT(lv_subject_get_int(&desk_wm_snap_hint), DESK_SNAP_LEFT);
    desk_wm_set_snap_hint(DESK_SNAP_NONE);

    /* ---- 7. 改分辨率后，没有一个窗口会失联 ---- */
    desk_wm_apply_snap(w3, DESK_SNAP_TOP);

    /* 先把窗口拖到大屏幕的右下角 —— 缩屏之后它正好会落在新工作区外面 */
    lv_area_t corner = {1100, 600, 1100 + 399, 600 + 299};
    desk_wm_set_frame(w2, &corner);
    CHECK_INT(desk_wm_get(w2)->frame.x1, 1100);
    CHECK(desk_wm_get(w2)->frame.x2 > area.x2, "a hand-dragged window may hang off the edge");

    lv_area_t small = {0, 24, 639, 343};       /* 比原来窄一半、矮一半还多 */
    desk_wm_set_workarea(&small);

    /* 用户自己拖出屏幕是正常操作，分辨率变小把窗口甩出去则是 bug：
     * 用户什么都没干，窗口自己跑了。所以这里断言的是"完整落在工作区内" */
    bool all_inside = true;
    for(int32_t i = 0; i < DESK_WIN_MAX; i++) {
        const desk_win_t * w = desk_wm_get(i);
        if(w == NULL) continue;
        if(w->frame.x1 < small.x1 || w->frame.y1 < small.y1) all_inside = false;
        if(w->frame.x2 > small.x2 || w->frame.y2 > small.y2) all_inside = false;
    }
    CHECK(all_inside, "every window must sit fully inside the workarea after a resolution change");
    CHECK_INT(desk_wm_get(w3)->frame.x2, small.x2);    /* 最大化的跟着工作区一起长 */
    CHECK_INT(desk_wm_get(w3)->frame.y2, small.y2);

    /* 还原点也得跟着钳：不然从最大化还原回去，会落回那个已经不存在的大屏幕上 */
    desk_wm_toggle_zoom(w3);
    CHECK_INT(desk_wm_get(w3)->state, DESK_WIN_NORMAL);
    CHECK(desk_wm_get(w3)->frame.x1 >= small.x1 && desk_wm_get(w3)->frame.x2 <= small.x2,
          "restored frame must land inside the new workarea");
    CHECK(desk_wm_get(w3)->frame.y1 >= small.y1 && desk_wm_get(w3)->frame.y2 <= small.y2,
          "restored frame must fit the new workarea");
    desk_wm_apply_snap(w3, DESK_SNAP_TOP);             /* 摆回最大化，后面的断言依赖它 */

    /* ---- 8. 布局模式：分屏看一眼再切回来，手摆的位置还在 ---- */
    lv_area_t f_before = desk_wm_get(w2)->frame;
    desk_wm_set_layout(DESK_LAYOUT_SPLIT);
    CHECK_INT(lv_subject_get_int(&desk_wm_layout), DESK_LAYOUT_SPLIT);
    int32_t top = desk_wm_at_z(desk_wm_z_count() - 1);
    CHECK_INT(desk_wm_get(top)->frame.x1, small.x1);
    CHECK_INT(desk_wm_get(top)->frame.x2, small.x1 + lv_area_get_width(&small) / 2 - 1);
    desk_wm_set_layout(DESK_LAYOUT_FLOATING);
    CHECK_INT(desk_wm_get(w2)->frame.x1, f_before.x1);
    CHECK_INT(desk_wm_get(w2)->frame.y1, f_before.y1);
    CHECK_INT(desk_wm_get(w2)->frame.x2, f_before.x2);
    CHECK_INT(desk_wm_get(w2)->frame.y2, f_before.y2);

    /* 平铺模式下窗口数变了要重铺：只剩一个就铺满 */
    desk_wm_set_layout(DESK_LAYOUT_SPLIT);
    desk_wm_minimize(w3);
    CHECK_INT(desk_wm_get(w2)->frame.x2, small.x2);
    CHECK_INT(desk_wm_get(w2)->state, DESK_WIN_MAXIMIZED);

    /* 切回浮动时，最小化的窗口不能被顺手"还原"出来 */
    desk_wm_set_layout(DESK_LAYOUT_FLOATING);
    CHECK_INT(desk_wm_get(w3)->state, DESK_WIN_MINIMIZED);
    CHECK_INT(lv_subject_get_int(desk_wm_visible_subject(w3)), 0);
    desk_wm_focus(w3);                                  /* 从 Dock 点回来 */
    CHECK_INT(desk_wm_get(w3)->state, DESK_WIN_NORMAL);
    CHECK_INT(lv_subject_get_int(desk_wm_visible_subject(w3)), 1);

    /* ---- 9. 窗口池满：拒绝，而不是覆盖 ---- */
    while(desk_wm_spawn(DESK_APP_SYSTEM) >= 0) { }
    CHECK_INT(lv_subject_get_int(&desk_wm_count), DESK_WIN_MAX);
    CHECK_INT(desk_wm_spawn(DESK_APP_SYSTEM), -1);
    CHECK_INT(lv_subject_get_int(&desk_wm_count), DESK_WIN_MAX);
    CHECK_INT(desk_wm_z_count(), DESK_WIN_MAX);

    /* ---- 10. 收尾与非法输入 ---- */
    desk_wm_close_all();
    CHECK_INT(lv_subject_get_int(&desk_wm_count), 0);
    CHECK_INT(lv_subject_get_int(&desk_wm_focused), -1);
    CHECK_INT(desk_wm_z_count(), 0);

    desk_wm_close(-1);
    desk_wm_focus(DESK_WIN_MAX + 3);
    desk_wm_minimize(99);
    desk_wm_set_frame(-2, &f_before);
    desk_wm_toggle_zoom(0);                     /* 空槽位，应该什么也不做 */
    CHECK(desk_wm_open_subject(-1) == NULL, "out-of-range id yields no subject");
    CHECK(!desk_wm_is_open(0), "pool is empty");
    CHECK_STR(desk_wm_title(0), "");

    desk_wm_deinit();

    /* ---- 11. 窄工作区：新窗口直接铺满（顺带验证 deinit 之后还能再 init） ---- */
    desk_wm_init();
    lv_area_t narrow = {0, 24, 359, 639};
    desk_wm_set_workarea(&narrow);
    int32_t p = desk_wm_spawn(DESK_APP_SYSTEM);
    CHECK(p >= 0, "spawn should work after re-init");
    CHECK_INT(desk_wm_get(p)->state, DESK_WIN_MAXIMIZED);
    CHECK_INT(desk_wm_get(p)->frame.x2, narrow.x2);
    CHECK_INT(desk_wm_get(p)->frame.y2, narrow.y2);
    desk_wm_deinit();
}

/* ---- 20b. 日期时间选择器：历法是纯函数，先脱离界面把它钉死 ---- */
static void test_datetime(void)
{
    printf("test_datetime\n");

    /* ---- 闰年与每月天数 ---- */
    CHECK(desk_dt_is_leap(2024), "2024 is a leap year");
    CHECK(!desk_dt_is_leap(2025), "2025 is not");
    CHECK(!desk_dt_is_leap(1900), "1900 is not (century rule)");
    CHECK(desk_dt_is_leap(2000), "2000 is (400 rule)");
    CHECK_INT(desk_dt_days_in_month(2024, 2), 29);
    CHECK_INT(desk_dt_days_in_month(2025, 2), 28);
    CHECK_INT(desk_dt_days_in_month(2025, 1), 31);
    CHECK_INT(desk_dt_days_in_month(2025, 4), 30);
    CHECK_INT(desk_dt_days_in_month(2025, 13), 0);   /* 非法月份 */

    /* ---- 星期几。拿几个已知日期对齐 ---- */
    CHECK_INT(desk_dt_weekday(2000, 1, 1), 6);       /* 2000-01-01 是周六 */
    CHECK_INT(desk_dt_weekday(2024, 2, 29), 4);      /* 闰日是周四 */
    CHECK_INT(desk_dt_weekday(2026, 8, 1), 6);
    CHECK_INT(desk_dt_weekday(1970, 1, 1), 4);       /* 纪元那天是周四 */

    /* ---- 格号换算：日号 <-> 按钮矩阵下标，两个方向必须自洽 ---- */
    bool roundtrip = true;
    for(int32_t m = 1; m <= 12; m++) {
        int32_t dim = desk_dt_days_in_month(2026, m);
        for(int32_t d = 1; d <= dim; d++) {
            int32_t cell = desk_dt_cell_of_day(2026, m, d);
            if(cell < DESK_CAL_HEAD) roundtrip = false;               /* 不能落进星期名那行 */
            if(cell >= DESK_CAL_HEAD + DESK_CAL_CELLS) roundtrip = false;  /* 也不能溢出 6 行 */
            if(desk_dt_day_of_cell(2026, m, cell) != d) roundtrip = false;
        }
    }
    CHECK(roundtrip, "day <-> cell must round-trip and stay inside the grid");
    CHECK_INT(desk_dt_cell_of_day(2026, 8, 32), -1);          /* 非法日号 */
    CHECK_INT(desk_dt_day_of_cell(2026, 8, 0), 0);            /* 星期名那格不是日期 */

    /* 六行 42 格够不够？最坏情况是 31 天的月份从周六开始（前面空 6 格）*/
    bool fits = true;
    for(int32_t lead = 0; lead < 7; lead++) {
        if(lead + 31 > DESK_CAL_CELLS) fits = false;
    }
    CHECK(fits, "6 rows must hold any month, even 31 days starting on Saturday");

    /* ---- 状态与命令 ---- */
    desk_datetime_init();

    lv_subject_set_int(&desk_pick_year, 2025);
    lv_subject_set_int(&desk_pick_month, 1);
    lv_subject_set_int(&desk_pick_day, 31);
    lv_subject_set_int(&desk_pick_hour, 23);
    lv_subject_set_int(&desk_pick_min, 5);
    lv_subject_set_int(&desk_pick_sec, 9);

    /* 预览是六个状态的计算属性，秒也在里面 —— 这就是"精确到秒" */
    CHECK_STR(lv_subject_get_string(&desk_pick_text), "2025-01-31 23:05:09");
    CHECK_STR(lv_subject_get_string(&desk_pick_month_text), "January 2025");
    CHECK_INT(lv_subject_get_int(&desk_pick_cell), desk_dt_cell_of_day(2025, 1, 31));

    /* 1 月 31 日翻到 2 月：日号必须被钳成 28，否则就得到"2 月 31 日" */
    desk_datetime_shift_month(1);
    CHECK_INT(lv_subject_get_int(&desk_pick_month), 2);
    CHECK_INT(lv_subject_get_int(&desk_pick_day), 28);
    CHECK_STR(lv_subject_get_string(&desk_pick_text), "2025-02-28 23:05:09");

    /* 跨年，两个方向都要对 */
    lv_subject_set_int(&desk_pick_month, 12);
    desk_datetime_shift_month(1);
    CHECK_INT(lv_subject_get_int(&desk_pick_year), 2026);
    CHECK_INT(lv_subject_get_int(&desk_pick_month), 1);
    desk_datetime_shift_month(-1);
    CHECK_INT(lv_subject_get_int(&desk_pick_year), 2025);
    CHECK_INT(lv_subject_get_int(&desk_pick_month), 12);
    desk_datetime_shift_month(-14);                  /* 一次跨多年 */
    CHECK_INT(lv_subject_get_int(&desk_pick_year), 2024);
    CHECK_INT(lv_subject_get_int(&desk_pick_month), 10);

    /* 闰年 2 月能选到 29 号 */
    lv_subject_set_int(&desk_pick_year, 2024);
    lv_subject_set_int(&desk_pick_month, 2);
    desk_datetime_pick_day(29);
    CHECK_INT(lv_subject_get_int(&desk_pick_day), 29);
    desk_datetime_pick_day(30);                      /* 越界的忽略掉，不是钳 */
    CHECK_INT(lv_subject_get_int(&desk_pick_day), 29);
    desk_datetime_pick_day(0);
    CHECK_INT(lv_subject_get_int(&desk_pick_day), 29);

    /* roller 选项串 */
    const char * h = desk_dt_options_24();
    const char * m = desk_dt_options_60();
    CHECK(h && lv_strncmp(h, "00\n01\n02", 8) == 0, "hour options start at 00");
    CHECK(m && lv_strlen(m) == 60 * 3 - 1, "minute options hold exactly 60 entries");

    desk_datetime_deinit();
}

/* ---- 21a. 滚动是要明确要求的能力，不是布局容器自带的 ---- */
static void test_scroll_opt_in(void)
{
    printf("test_scroll_opt_in\n");
    lv_obj_t * scr = fresh_screen();

    /* LVGL 给每个对象默认加了 SCROLLABLE，DSL 必须把它拿掉，`.scrollable` 才是唯一的开关。
     *
     * 关键在**带 `.style` 的容器**：为了不让共享样式被局部样式盖掉，这类容器不再走
     * `ui_make_transparent()`，于是也就绕过了那次重置 —— 桌面上多出来的滚动条正是
     * 这么来的，而且清一色出现在主题化的容器上（标题栏、菜单栏、Dock）。
     * 所以这里两种都要测，光测朴素容器会漏掉真正回归的那一类。 */
    lv_obj_t * plain = NULL;
    lv_obj_t * themed = NULL;
    lv_obj_t * scroller = NULL;
    static lv_style_t probe_style;
    lv_style_init(&probe_style);
    lv_style_set_bg_opa(&probe_style, LV_OPA_COVER);

    UI_MOUNT(scr) {
        UI_VBOX(.ref = &plain, .w = UI_DP(100), .h = UI_DP(40)) {
            UI_LABEL(.text = "a");
            UI_LABEL(.text = "b");
            UI_LABEL(.text = "c");        /* 故意装不下 */
        }
        UI_VBOX(.ref = &themed, .w = UI_DP(100), .h = UI_DP(40), .style = &probe_style) {
            UI_LABEL(.text = "a");
            UI_LABEL(.text = "b");
            UI_LABEL(.text = "c");
        }
        UI_VBOX(.ref = &scroller, .w = UI_DP(100), .h = UI_DP(40), .scrollable = 1) {
            UI_LABEL(.text = "a");
            UI_LABEL(.text = "b");
            UI_LABEL(.text = "c");
        }
    }

    CHECK(plain && !lv_obj_has_flag(plain, LV_OBJ_FLAG_SCROLLABLE),
          "a layout container must not scroll unless asked");
    CHECK(themed && !lv_obj_has_flag(themed, LV_OBJ_FLAG_SCROLLABLE),
          "a themed container must not scroll either");
    CHECK(scroller && lv_obj_has_flag(scroller, LV_OBJ_FLAG_SCROLLABLE),
          ".scrollable = 1 must opt in");

    /* LVGL 默认主题给每个 lv_obj 一套"卡片"外观。布局容器不该继承它，
     * 否则窗口里会凭空多出一圈圆角描边 —— 这和上面的滚动条是同一个根因，
     * 所以一起钉住：圆角、边框、底色三样都不许漏进来 */
    CHECK_INT(lv_obj_get_style_radius(plain, LV_PART_MAIN), 0);
    CHECK_INT(lv_obj_get_style_border_width(plain, LV_PART_MAIN), 0);
    CHECK_INT(lv_obj_get_style_radius(themed, LV_PART_MAIN), 0);
    CHECK_INT(lv_obj_get_style_border_width(themed, LV_PART_MAIN), 0);
    /* 但主题化容器自己那份共享样式必须还在 */
    CHECK_INT(lv_obj_get_style_bg_opa(themed, LV_PART_MAIN), LV_OPA_COVER);

    /* ---- 分轴内边距：固定高度的横条只能左右留白 ---- */
    lv_obj_t * bar = NULL;
    UI_MOUNT(scr) {
        UI_HBOX(.ref = &bar, .w = UI_DP(200), .h = UI_DP(28),
                .pad = UI_DP(12), .pad_y = UI_ZERO) {
            UI_LABEL(.text = "menu");
        }
    }
    lv_obj_update_layout(scr);
    CHECK(bar != NULL, "bar missing");
    if(bar) {
        CHECK_INT(lv_obj_get_style_pad_left(bar, LV_PART_MAIN), ui_dp(12));
        CHECK_INT(lv_obj_get_style_pad_top(bar, LV_PART_MAIN), 0);   /* .pad_y 压在 .pad 之后 */
        CHECK_INT(count_overflow(bar), 0);                           /* 文字放得下了 */
    }

    lv_obj_clean(scr);
}

/* ---- 21b. 主题：换外观/换强调色是就地重绘，不重建 ---- */
static void test_theme(void)
{
    printf("test_theme\n");
    lv_obj_t * scr = fresh_screen();

    lv_display_t * disp = lv_display_get_default();
    lv_display_set_resolution(disp, 1280, 720);
    ui_responsive_init(disp);
    desk_theme_init();
    desktop_vm_init();
    desk_wm_init();
    desktop_create(scr);
    pump(60);

    /* ---- 1. 同一个角色在两套外观下解析成不同的值 ---- */
    CHECK_INT(lv_subject_get_int(&desk_appearance), DESK_APPEARANCE_DARK);
    ui_color_t label_dark  = desk_color(DESK_COLOR_LABEL);
    ui_color_t window_dark = desk_color(DESK_COLOR_WINDOW_BG);

    lv_subject_set_int(&desk_appearance, DESK_APPEARANCE_LIGHT);
    CHECK(desk_color(DESK_COLOR_LABEL) != label_dark, "label colour must follow the appearance");
    CHECK(desk_color(DESK_COLOR_WINDOW_BG) != window_dark, "surfaces must follow the appearance");

    /* 浅色外观下正文该是深的，深色外观下该是浅的 —— 不然层次就反了 */
    CHECK(ui_color_luma(desk_color(DESK_COLOR_LABEL)) <
          ui_color_luma(desk_color(DESK_COLOR_WINDOW_BG)),
          "light appearance needs dark text on a light surface");
    lv_subject_set_int(&desk_appearance, DESK_APPEARANCE_DARK);
    CHECK(ui_color_luma(desk_color(DESK_COLOR_LABEL)) >
          ui_color_luma(desk_color(DESK_COLOR_WINDOW_BG)),
          "dark appearance needs light text on a dark surface");

    /* 三级文字必须真的分出层次，否则"角色"就只是三个名字 */
    CHECK(desk_color(DESK_COLOR_LABEL) != desk_color(DESK_COLOR_LABEL_SECONDARY),
          "label and secondary label must differ");
    CHECK(desk_color(DESK_COLOR_LABEL_SECONDARY) != desk_color(DESK_COLOR_LABEL_TERTIARY),
          "secondary and tertiary label must differ");

    /* ---- 2. 强调色是用户可选的，且跟着外观走 ---- */
    ui_color_t blue = desk_color(DESK_COLOR_ACCENT);
    lv_subject_set_int(&desk_accent, DESK_ACCENT_GREEN);
    CHECK(desk_color(DESK_COLOR_ACCENT) != blue, "accent must follow desk_accent");
    CHECK_STR(desk_accent_name(DESK_ACCENT_GREEN), "Green");
    lv_subject_set_int(&desk_accent, DESK_ACCENT_BLUE);
    CHECK_INT(desk_color(DESK_COLOR_ACCENT), blue);

    /* ---- 3. 换肤是就地重绘：控件不重建，窗口状态全留着 ---- */
    int32_t id = desk_wm_spawn(DESK_APP_WEATHER);
    pump(260);
    lv_obj_t * shell = shell_of(id);
    CHECK(shell != NULL, "window shell missing");

    lv_area_t frame_before = desk_wm_get(id)->frame;
    lv_color_t bg_before = lv_obj_get_style_bg_color(shell, LV_PART_MAIN);

    lv_subject_set_int(&desk_appearance, DESK_APPEARANCE_LIGHT);
    pump(60);

    /* ---- 3b. 主题只管外观，不管几何 ----
     * 交通灯是 12x12 的 lv_button，色板是 20x20 的 lv_button。主题里随手加一个
     * min_height 就会把它们撑成椭圆，还会顶穿标题栏 —— 这种回归静默且难查，
     * 所以在这里钉死：控件尺寸由调用点说了算，主题不许插手 */
    lv_obj_t * tb   = lv_obj_get_child(shell, 0);
    lv_obj_t * dots = tb ? lv_obj_get_child(tb, 0) : NULL;
    lv_obj_t * dot  = dots ? lv_obj_get_child(dots, 0) : NULL;
    lv_obj_update_layout(shell);
    CHECK(dot != NULL, "traffic light missing");
    if(dot) {
        CHECK_INT(lv_obj_get_width(dot), ui_dp(DESK_D_LIGHT));
        CHECK_INT(lv_obj_get_height(dot), ui_dp(DESK_D_LIGHT));
    }
    CHECK_INT(lv_obj_get_height(tb), ui_dp(DESK_H_TITLEBAR));

    /* ---- 3c. 子主题对"任何人新建的控件"都生效，不只是本工程挂过样式的那些 ---- */
    lv_obj_t * probe_btn = lv_button_create(shell);
    lv_color_t btn_bg = lv_obj_get_style_bg_color(probe_btn, LV_PART_MAIN);
    CHECK_INT(lv_color_to_u32(btn_bg) & 0xFFFFFF, desk_color(DESK_COLOR_CONTROL_BG) & 0xFFFFFF);
    CHECK_INT(lv_obj_get_style_width(probe_btn, LV_PART_SCROLLBAR), ui_dp(5));
    lv_obj_delete(probe_btn);

    CHECK(shell_of(id) == shell, "re-skinning must not rebuild the window");
    CHECK(lv_obj_get_style_bg_color(shell, LV_PART_MAIN).red != bg_before.red ||
          lv_obj_get_style_bg_color(shell, LV_PART_MAIN).blue != bg_before.blue,
          "the live widget must pick up the new appearance");
    CHECK_INT(desk_wm_get(id)->frame.x1, frame_before.x1);   /* 位置没动 */
    CHECK_INT(lv_subject_get_int(&desk_wm_count), 1);

    /* ---- 3d. `.style_on` / `.style_when`：状态决定外观，全在属性里 ----
     * 交通灯默认灰、聚焦才亮，靠的就是这一对属性。这里验证它真的跟着状态走 */
    desk_wm_focus(id);
    pump(30);
    lv_color_t lit = lv_obj_get_style_bg_color(dot, LV_PART_MAIN);
    int32_t other = desk_wm_spawn(DESK_APP_MARKETS);   /* 抢走焦点 */
    pump(260);
    lv_color_t dim = lv_obj_get_style_bg_color(dot, LV_PART_MAIN);
    CHECK(lv_color_to_u32(lit) != lv_color_to_u32(dim),
          ".style_when must swap the style as the subject changes");
    CHECK_INT(lv_color_to_u32(dim) & 0xFFFFFF, desk_color(DESK_COLOR_LIGHT_INACTIVE) & 0xFFFFFF);
    CHECK_INT(lv_color_to_u32(lit) & 0xFFFFFF, desk_color(DESK_COLOR_LIGHT_CLOSE) & 0xFFFFFF);
    desk_wm_close(other);
    pump(200);

    /* ---- 4. 挂在顶层的弹窗也要跟着换 ----
     * lv_obj_report_style_change() 只遍历 display 的 screens[]，
     * 而 top layer 不在那个数组里，主题必须自己补一遍 */
    lv_subject_set_int(&desk_dialog, DESK_DLG_ABOUT);
    pump(60);
    lv_obj_t * host = lv_obj_get_child(lv_layer_top(), 0);
    CHECK(host != NULL, "dialog host missing");

    lv_obj_t * dlg_label = host ? find_label_with_text(host, "About") : NULL;
    CHECK(dlg_label != NULL, "dialog title missing");
    lv_color_t dlg_light = dlg_label ? lv_obj_get_style_text_color(dlg_label, LV_PART_MAIN)
                           : lv_color_black();

    lv_subject_set_int(&desk_appearance, DESK_APPEARANCE_DARK);
    pump(60);
    if(dlg_label) {
        lv_color_t dlg_dark = lv_obj_get_style_text_color(dlg_label, LV_PART_MAIN);
        CHECK(dlg_dark.red != dlg_light.red || dlg_dark.blue != dlg_light.blue,
              "dialogs on the top layer must re-skin too");
    }

    lv_subject_set_int(&desk_dialog, DESK_DLG_NONE);
    desk_wm_close_all();
    lv_obj_clean(scr);
    ui_modal_destroy(NULL);
    desk_wm_deinit();
    desktop_vm_deinit();
    desk_theme_deinit();
    ui_responsive_deinit();
    lv_display_set_resolution(disp, 240, 320);
}

static void test_desktop_wm_view(void)
{
    printf("test_desktop_wm_view\n");
    lv_obj_t * scr = fresh_screen();

    lv_display_t * disp = lv_display_get_default();
    lv_display_set_resolution(disp, 1280, 720);
    ui_responsive_init(disp);
    ui_http_set_fixture_dir(UI_MVVM_FIXTURE_DIR);

    desk_theme_init();
    desktop_vm_init();
    desk_wm_init();
    desktop_create(scr);
    pump(60);

    /* ---- 1. 工作区是屏幕挖掉菜单栏和 Dock，由观察者自动算出来 ---- */
    lv_area_t wa;
    desk_wm_get_workarea(&wa);
    CHECK_INT(wa.y1, DESK_H_MENUBAR);
    CHECK(wa.y2 < 720 - DESK_H_DOCK, "workarea must clear the dock");
    CHECK_INT(wa.x2, 1279);

    /* 整个桌面建完，可见容器里不许有一条多余的滚动条。
     * 这条同时守着两类错：不该滚的容器在滚，以及内边距把内容区吃没了 */
    lv_obj_update_layout(scr);
    CHECK_INT(count_overflow(scr), 0);

    /* ---- 2. spawn 一个窗口：壳显示出来，标题和内容都对 ---- */
    int32_t w1 = desk_wm_spawn(DESK_APP_WEATHER);
    pump(260);                                   /* 等出现动画跑完 */
    CHECK(w1 >= 0, "spawn should succeed");
    CHECK_INT(lv_subject_get_int(&desk_wm_count), 1);

    lv_obj_t * shell1 = shell_of(w1);
    CHECK(shell1 != NULL, "window shell not found");
    CHECK(shell1 && !lv_obj_has_flag(shell1, LV_OBJ_FLAG_HIDDEN), "shell should be visible");
    CHECK(find_label_with_text(shell1, "Weather") != NULL, "title should read Weather");
    CHECK(find_label_with_text(shell1, "Open-Meteo") != NULL, "weather content should be mounted");
    CHECK(find_label_with_text(shell1, "Stooq") == NULL, "markets content must not be mounted");

    /* 控件几何 == 模型几何 */
    check_shell_matches_model(w1, "after spawn");

    /* ---- 3. 同一应用开第二个窗口：两棵独立子树，几何互不影响 ---- */
    int32_t w2 = desk_wm_spawn(DESK_APP_WEATHER);
    pump(260);
    lv_obj_t * shell2 = shell_of(w2);
    CHECK(shell2 != NULL && shell2 != shell1, "second instance needs its own shell");
    CHECK(find_label_with_text(shell2, "Weather 2") != NULL, "second instance is numbered");
    CHECK(find_label_with_text(shell1, "Weather") != NULL, "first instance keeps its title");
    CHECK(find_label_with_text(shell2, "Open-Meteo") != NULL, "each instance has its own content");
    CHECK(desk_wm_get(w1)->frame.x1 != desk_wm_get(w2)->frame.x1, "instances should not overlap exactly");

    /* ---- 4. 数据是共享的，界面是各自的 ---- */
    desktop_vm_refresh_all();
    pump(900);
    CHECK_INT(lv_subject_get_int(&desk_weather_state), UI_ASYNC_OK);
    CHECK_INT(lv_subject_get_int(&desk_weather_temp), 314);
    CHECK(find_label_with_text(shell1, "31.4 C") != NULL, "instance 1 shows the shared data");
    CHECK(find_label_with_text(shell2, "31.4 C") != NULL, "instance 2 shows the same data");

    /* ---- 5. 拖拽：全程不碰模型，松手 commit 一次，且不许跳 ---- */
    const desk_win_t * m = desk_wm_get(w2);
    int32_t grab_x = (m->frame.x1 + m->frame.x2) / 2;
    int32_t grab_y = m->frame.y1 + 14;              /* 标题栏中段，避开交通灯和热区 */
    lv_area_t before = m->frame;

    mouse_move(grab_x, grab_y);
    mouse_down();
    CHECK_INT(lv_subject_get_int(&desk_wm_focused), w2);   /* 按下即置顶 */

    mouse_move(grab_x + 120, grab_y + 60);
    /* 拖拽期间模型不动 —— 连续状态不走响应式 */
    CHECK_INT(desk_wm_get(w2)->frame.x1, before.x1);
    CHECK_INT(desk_wm_get(w2)->frame.y1, before.y1);
    {
        lv_area_t live;
        lv_obj_get_coords(shell_of(w2), &live);
        CHECK_INT(live.x1, before.x1 + 120);               /* 但控件确实跟着手走了 */
        CHECK_INT(live.y1, before.y1 + 60);
    }

    mouse_up();
    pump(260);
    CHECK_INT(desk_wm_get(w2)->frame.x1, before.x1 + 120); /* 松手才 commit */
    CHECK_INT(desk_wm_get(w2)->frame.y1, before.y1 + 60);
    check_shell_matches_model(w2, "after drag commit");    /* 没有跳变 */

    /* ---- 6. 拖到左边缘释放 = 贴左半屏 ---- */
    m = desk_wm_get(w2);
    grab_x = (m->frame.x1 + m->frame.x2) / 2;
    grab_y = m->frame.y1 + 14;
    mouse_move(grab_x, grab_y);
    mouse_down();
    mouse_move(2, 400);
    CHECK_INT(lv_subject_get_int(&desk_wm_snap_hint), DESK_SNAP_LEFT);   /* 预览亮起来 */
    mouse_up();
    pump(260);
    CHECK_INT(desk_wm_get(w2)->state, DESK_WIN_TILED_LEFT);
    CHECK_INT(lv_subject_get_int(&desk_wm_snap_hint), DESK_SNAP_NONE);   /* 预览收掉 */
    desk_wm_get_workarea(&wa);
    CHECK_INT(desk_wm_get(w2)->frame.x2, wa.x1 + lv_area_get_width(&wa) / 2 - 1);
    check_shell_matches_model(w2, "after snap");

    /* ---- 7. 交通灯改的是模型状态，不是控件 ---- */
    desk_wm_apply_snap(w2, DESK_SNAP_NONE);
    pump(260);
    click_light(w2, 2);                                  /* 绿灯：最大化 */
    pump(260);
    CHECK_INT(desk_wm_get(w2)->state, DESK_WIN_MAXIMIZED);
    check_shell_matches_model(w2, "after zoom");

    click_light(w2, 2);                                  /* 再点一次：还原 */
    pump(260);
    CHECK_INT(desk_wm_get(w2)->state, DESK_WIN_NORMAL);

    click_light(w2, 1);                                  /* 黄灯：最小化 */
    pump(300);
    CHECK_INT(desk_wm_get(w2)->state, DESK_WIN_MINIMIZED);
    CHECK(lv_obj_has_flag(shell_of(w2), LV_OBJ_FLAG_HIDDEN), "minimized shell should be hidden");
    CHECK_INT(lv_subject_get_int(&desk_wm_count), 2);    /* 还开着，只是藏起来了 */
    CHECK_INT(lv_subject_get_int(&desk_wm_focused), w1); /* 焦点让出去 */

    desk_wm_focus(w2);                                   /* 从 Dock 点回来 */
    pump(300);
    CHECK(!lv_obj_has_flag(shell_of(w2), LV_OBJ_FLAG_HIDDEN), "restored shell should be visible");

    click_light(w2, 0);                                  /* 红灯：关闭 */
    pump(220);
    CHECK_INT(lv_subject_get_int(&desk_wm_count), 1);
    CHECK(desk_wm_get(w2) == NULL, "closed window is gone from the model");
    CHECK(lv_obj_has_flag(shell_of(w2), LV_OBJ_FLAG_HIDDEN), "closed shell should be hidden");

    /* ---- 7b. 时间选择器：roller + 按钮矩阵日历 ---- */
    desk_datetime_init();
    int32_t pick = desk_wm_spawn(DESK_APP_PICKER);
    pump(300);
    lv_obj_t * pick_shell = shell_of(pick);
    CHECK(pick_shell != NULL, "picker window missing");

    lv_subject_set_int(&desk_pick_year, 2026);
    lv_subject_set_int(&desk_pick_month, 8);
    lv_subject_set_int(&desk_pick_day, 1);
    lv_subject_set_int(&desk_pick_hour, 9);
    lv_subject_set_int(&desk_pick_min, 30);
    lv_subject_set_int(&desk_pick_sec, 45);
    pump(60);
    CHECK(find_label_with_text(pick_shell, "2026-08-01 09:30:45") != NULL,
          "preview must show the picked instant, seconds included");
    CHECK(find_label_with_text(pick_shell, "August 2026") != NULL, "calendar header");

    /* 日历是一个 lv_buttonmatrix，不是 42 个按钮 */
    lv_obj_t * cal = find_class(pick_shell, &lv_buttonmatrix_class);
    CHECK(cal != NULL, "calendar button matrix missing");
    if(cal) {
        /* 2026-08-01 是周六，所以 1 号前面空 6 格 */
        int32_t cell = desk_dt_cell_of_day(2026, 8, 1);
        CHECK_INT(cell, DESK_CAL_HEAD + 6);
        CHECK_STR(lv_buttonmatrix_get_button_text(cal, (uint32_t)cell), "1");
        CHECK(lv_buttonmatrix_has_button_ctrl(cal, (uint32_t)cell, LV_BUTTONMATRIX_CTRL_CHECKED),
              "the picked day must be the checked cell");

        /* 点另一格 -> 状态变 -> 高亮跟着走，全程没有一行同步代码 */
        int32_t cell20 = desk_dt_cell_of_day(2026, 8, 20);
        lv_buttonmatrix_set_selected_button(cal, (uint32_t)cell20);
        lv_obj_send_event(cal, LV_EVENT_VALUE_CHANGED, NULL);
        pump(60);
        CHECK_INT(lv_subject_get_int(&desk_pick_day), 20);
        CHECK(lv_buttonmatrix_has_button_ctrl(cal, (uint32_t)cell20, LV_BUTTONMATRIX_CTRL_CHECKED),
              "highlight follows the state");
        CHECK(!lv_buttonmatrix_has_button_ctrl(cal, (uint32_t)cell, LV_BUTTONMATRIX_CTRL_CHECKED),
              "the old day must stop being checked");

        /* 星期名那一行点不动 */
        lv_buttonmatrix_set_selected_button(cal, 0);
        lv_obj_send_event(cal, LV_EVENT_VALUE_CHANGED, NULL);
        CHECK_INT(lv_subject_get_int(&desk_pick_day), 20);
    }

    /* 三个 roller：时分秒各一个，双向绑定 */
    CHECK_INT(count_class(pick_shell, &lv_roller_class), 3);

    /* 日历格子也得能换肤。它一度是用 desk_color() 设的局部样式 —— 建树那一刻的快照，
     * 换成浅色外观就成了"白底上的浅灰字"，字几乎看不见 */
    if(cal) {
        lv_color_t dark_txt = lv_obj_get_style_text_color(cal, LV_PART_ITEMS);
        lv_subject_set_int(&desk_appearance, DESK_APPEARANCE_LIGHT);
        pump(60);
        lv_color_t light_txt = lv_obj_get_style_text_color(cal, LV_PART_ITEMS);
        CHECK(lv_color_to_u32(dark_txt) != lv_color_to_u32(light_txt),
              "calendar cells must follow the appearance");
        CHECK(ui_color_luma(lv_color_to_u32(light_txt) & 0xFFFFFF) <
              ui_color_luma(desk_color(DESK_COLOR_WINDOW_BG) & 0xFFFFFF),
              "light appearance needs dark day numbers");
        lv_subject_set_int(&desk_appearance, DESK_APPEARANCE_DARK);
        pump(60);
    }

    /* 换月后日历重画，高亮也跟着换格 —— 9 月 1 日是周二，只空 2 格 */
    desk_datetime_shift_month(1);
    pump(60);
    CHECK(find_label_with_text(pick_shell, "September 2026") != NULL, "header follows the month");
    if(cal) {
        int32_t c = desk_dt_cell_of_day(2026, 9, 20);
        CHECK(lv_buttonmatrix_has_button_ctrl(cal, (uint32_t)c, LV_BUTTONMATRIX_CTRL_CHECKED),
              "highlight must move to the new month's cell");

        /* 8 月空 6 格、9 月只空 2 格。上个月被藏起来的那几格这个月是有日期的，
         * 隐藏位必须一起清干净 —— `set_map` 在按钮数不变时不碰 ctrl 数组 */
        bool stale_hidden = false;
        for(int32_t day = 1; day <= desk_dt_days_in_month(2026, 9); day++) {
            uint32_t cc = (uint32_t)desk_dt_cell_of_day(2026, 9, day);
            if(lv_buttonmatrix_has_button_ctrl(cal, cc, LV_BUTTONMATRIX_CTRL_HIDDEN) ||
               lv_buttonmatrix_has_button_ctrl(cal, cc, LV_BUTTONMATRIX_CTRL_DISABLED)) {
                stale_hidden = true;
            }
        }
        CHECK(!stale_hidden, "no day of the new month may stay hidden from the previous one");
    }

    /* 同一个应用开第二个窗口：两份日历各有各的 map，互不干扰 */
    int32_t pick2 = desk_wm_spawn(DESK_APP_PICKER);
    pump(300);
    lv_obj_t * cal2 = find_class(shell_of(pick2), &lv_buttonmatrix_class);
    CHECK(cal2 != NULL && cal2 != cal, "the second picker needs its own calendar");
    if(cal2) {
        int32_t c = desk_dt_cell_of_day(2026, 9, 20);
        CHECK(lv_buttonmatrix_has_button_ctrl(cal2, (uint32_t)c, LV_BUTTONMATRIX_CTRL_CHECKED),
              "both instances read the same state");
    }
    desk_wm_close(pick2);
    desk_wm_close(pick);
    pump(200);
    desk_datetime_deinit();

    /* ---- 7b. 窗口内容按**窗口自己**的宽度排版，不按屏幕 ----
     * 这条守的是一个真出现过的 bug：内容排版一直读的是屏幕档位，于是一个
     * 190px 宽的窗口开在 1280 屏上，照样用 LG 的字号和 12px 留白，
     * 可用宽度被吃掉一大截。下面每一次测量，屏幕都稳稳是 LG，
     * 变的只有窗口 —— 所以差异只可能来自容器查询 */
    int32_t cw = desk_wm_top_of_app(DESK_APP_WEATHER);
    CHECK(cw >= 0, "the weather window should still be open");
    lv_obj_t * cw_shell = shell_of(cw);
    /* 壳的第 0 个孩子是标题栏，第 1 个是内容区 */
    lv_obj_t * cw_content = cw_shell ? lv_obj_get_child(cw_shell, 1) : NULL;
    CHECK(cw_content != NULL, "window content container missing");

    int32_t pad_wide = 0, pad_narrow = 0, lh_wide = 0, lh_narrow = 0;
    const lv_font_t * app_font_wide = NULL;
    const lv_font_t * app_font_narrow = NULL;

    if(cw_content) {
        CHECK(ui_container_query_context(cw_content) == cw_shell,
              "the window itself must be the content's query context");

        lv_area_t wide_frame = { 60, 80, 60 + 900 - 1, 80 + 420 - 1 };
        desk_wm_set_frame(cw, &wide_frame);
        pump(120);
        lv_obj_update_layout(scr);

        CHECK_INT(ui_viewport_get_class(), UI_SIZE_LG);
        CHECK_INT(ui_size_class_of(cw_content), UI_SIZE_MD);
        pad_wide = lv_obj_get_style_pad_left(cw_content, LV_PART_MAIN);
        lh_wide  = lv_font_get_line_height(lv_obj_get_style_text_font(cw_content, LV_PART_MAIN));
        lv_obj_t * src_lb = find_label_with_text(cw_shell, "Open-Meteo");
        if(src_lb) app_font_wide = lv_obj_get_style_text_font(src_lb, LV_PART_MAIN);

        lv_area_t narrow_frame = { 60, 80, 60 + 300 - 1, 80 + 420 - 1 };
        desk_wm_set_frame(cw, &narrow_frame);
        pump(120);
        lv_obj_update_layout(scr);

        CHECK_INT(ui_viewport_get_class(), UI_SIZE_LG);      /* 屏幕一动没动 */
        CHECK_INT(ui_size_class_of(cw_content), UI_SIZE_XS);
        pad_narrow = lv_obj_get_style_pad_left(cw_content, LV_PART_MAIN);
        lh_narrow  = lv_font_get_line_height(lv_obj_get_style_text_font(cw_content, LV_PART_MAIN));
        /* 内容被重建过，标签是新的对象，得重新找 */
        src_lb = find_label_with_text(cw_shell, "Open-Meteo");
        if(src_lb) app_font_narrow = lv_obj_get_style_text_font(src_lb, LV_PART_MAIN);

        CHECK(pad_narrow < pad_wide, "a narrow window must spend less on padding");
        CHECK(lh_narrow < lh_wide, "a narrow window must use the compact type scale");
        CHECK(app_font_wide != NULL && app_font_narrow != NULL && app_font_wide != app_font_narrow,
              "app content must re-render with its container's type scale");

        /* 排版换档了，内容依然装得下 —— 换小字号却撑破容器就白换了 */
        CHECK_INT(count_overflow(cw_shell), 0);
    }

    /* ---- 8. Dock 的运行指示点是 WM 的派生状态 ---- */
    CHECK_INT(lv_subject_get_int(desk_wm_app_running_subject(DESK_APP_WEATHER)), 1);
    CHECK_INT(lv_subject_get_int(desk_wm_app_running_subject(DESK_APP_MARKETS)), 0);
    desk_chrome_launch(DESK_APP_MARKETS);                /* 没开就开一个 */
    pump(260);
    CHECK_INT(lv_subject_get_int(desk_wm_app_running_subject(DESK_APP_MARKETS)), 1);
    int32_t markets_id = desk_wm_top_of_app(DESK_APP_MARKETS);
    CHECK(markets_id >= 0, "markets window should exist");
    CHECK(find_label_with_text(shell_of(markets_id), "Stooq") != NULL, "markets content mounted");

    desk_chrome_launch(DESK_APP_MARKETS);                /* 再点就是调到前台，不是再开一个 */
    CHECK_INT(lv_subject_get_int(&desk_wm_count), 2);
    CHECK_INT(lv_subject_get_int(&desk_wm_focused), markets_id);

    lv_obj_update_layout(scr);
    CHECK_INT(count_overflow(scr), 0);   /* 开了几个窗口之后依然干净 */

    /* ---- 9. 改分辨率：工作区跟着变，窗口全部还在里面 ---- */
    lv_display_set_resolution(disp, 900, 600);
    pump(120);
    desk_wm_get_workarea(&wa);
    CHECK_INT(wa.x2, 899);
    CHECK(wa.y2 < 600, "workarea follows the new height");

    bool all_inside = true;
    for(int32_t i = 0; i < DESK_WIN_MAX; i++) {
        const desk_win_t * w = desk_wm_get(i);
        if(w == NULL) continue;
        if(w->frame.x1 < wa.x1 || w->frame.x2 > wa.x2) all_inside = false;
        if(w->frame.y1 < wa.y1 || w->frame.y2 > wa.y2) all_inside = false;
    }
    CHECK(all_inside, "no window may be stranded by a resolution change");
    CHECK_INT(lv_subject_get_int(&desk_weather_temp), 314);   /* 数据一个字节没动 */

    lv_display_set_resolution(disp, 1280, 720);
    pump(120);

    /* ---- 10. 启动器弹窗现在开的是真窗口 ---- */
    lv_subject_set_int(&desk_dialog, DESK_DLG_LAUNCHER);
    lv_obj_t * host = lv_obj_get_child(lv_layer_top(), 0);
    CHECK(host && !lv_obj_has_flag(host, LV_OBJ_FLAG_HIDDEN), "launcher should open");

    int32_t before_count = lv_subject_get_int(&desk_wm_count);
    lv_obj_t * tile = find_button(host, desk_app_icon(DESK_APP_SETTINGS));
    CHECK(tile != NULL, "launcher tile not found");
    if(tile) lv_obj_send_event(tile, LV_EVENT_CLICKED, NULL);
    pump(260);
    CHECK_INT(lv_subject_get_int(&desk_wm_count), before_count + 1);
    CHECK_INT(lv_subject_get_int(&desk_dialog), DESK_DLG_NONE);   /* 启动器自动关掉 */

    /* ---- 11. 整屏销毁：静态句柄要一起作废，再建一次不能崩 ---- */
    lv_obj_clean(scr);
    ui_modal_destroy(NULL);
    desk_wm_spawn(DESK_APP_SYSTEM);      /* 视图没了，模型照常工作 */
    desk_wm_close_all();
    CHECK_INT(lv_subject_get_int(&desk_wm_count), 0);

    desktop_create(scr);                 /* 再建一次 */
    pump(60);
    int32_t again = desk_wm_spawn(DESK_APP_SYSTEM);
    pump(260);
    CHECK(again >= 0 && shell_of(again) != NULL, "the view must rebuild cleanly");
    CHECK(find_label_with_text(shell_of(again), "CPU") != NULL, "content mounts after rebuild");

    desk_wm_close_all();
    lv_obj_clean(scr);
    ui_modal_destroy(NULL);
    desk_wm_deinit();
    desktop_vm_deinit();
    desk_theme_deinit();
    ui_responsive_deinit();
    ui_http_set_fixture_dir(NULL);
    lv_display_set_resolution(disp, 240, 320);
}


/* ---- 23. 完整示例页面 ---- */
static void test_dashboard_demo(void)
{
    printf("test_dashboard_demo\n");
    lv_obj_t * scr = fresh_screen();

    ui_responsive_init(NULL);
    ui_responsive_set_design_width(320);
    dashboard_vm_init();
    dashboard_create(scr);

    /* 计算属性在建 UI 前就有值 */
    CHECK_STR(lv_subject_get_string(&vm_health), "OK (peak 0%)");

    dashboard_vm_sample(35, 91);
    CHECK_STR(lv_subject_get_string(&vm_health), "CRITICAL (peak 91%)");

    dashboard_vm_log_add("boot");
    dashboard_vm_log_add("network up");
    CHECK_INT(lv_subject_get_int(&vm_log_count), 2);

    /* 切页：v-if 重建整棵子树，旧页面的控件与 Observer 一起消失 */
    lv_subject_set_int(&vm_page, DASHBOARD_PAGE_SETTINGS);
    pump(50);
    lv_subject_set_int(&vm_page, DASHBOARD_PAGE_OVERVIEW);
    pump(50);

    /* 页面重建后，日志列表按当前条数重新渲染 */
    dashboard_vm_log_add("reconnected");
    CHECK_INT(lv_subject_get_int(&vm_log_count), 3);

    /* 确认弹窗：打开 -> 命令执行 -> 弹窗自己关掉，全程只有状态在动 */
    CHECK_INT(lv_subject_get_int(&vm_log_count), 3);
    lv_subject_set_int(&vm_dialog, DASHBOARD_DLG_CLEAR_LOG);
    lv_obj_t * dlg_host = lv_obj_get_child(lv_layer_top(), 0);
    CHECK(dlg_host && !lv_obj_has_flag(dlg_host, LV_OBJ_FLAG_HIDDEN), "confirm dialog should open");

    lv_obj_t * clear_btn = find_button(dlg_host, "Clear");
    CHECK(clear_btn != NULL, "Clear button missing");
    if(clear_btn) lv_obj_send_event(clear_btn, LV_EVENT_CLICKED, NULL);

    CHECK_INT(lv_subject_get_int(&vm_log_count), 0);             /* 命令执行了 */
    CHECK_INT(lv_subject_get_int(&vm_dialog), DASHBOARD_DLG_NONE);
    CHECK(lv_obj_has_flag(dlg_host, LV_OBJ_FLAG_HIDDEN), "dialog should close itself");

    /* 状态在视图之外独立存在：整屏销毁后依然可用（句柄解耦的直接体现） */
    lv_obj_clean(scr);
    ui_modal_destroy(NULL);
    dashboard_vm_sample(10, 10);
    CHECK_STR(lv_subject_get_string(&vm_health), "OK (peak 10%)");

    dashboard_vm_deinit();
    ui_responsive_deinit();
}

/**********************
 *      MAIN
 **********************/

int main(void)
{
    lv_init();
    lv_tick_set_cb(tick_get_cb);

    lv_display_t * disp = lv_display_create(240, 320);
    lv_display_set_flush_cb(disp, flush_cb);
    lv_display_set_buffers(disp, draw_buf, NULL, sizeof(draw_buf), LV_DISPLAY_RENDER_MODE_PARTIAL);

    /* 拖拽测试要走真的输入流程，所以挂一个由全局变量驱动的指针设备 */
    sim_indev = lv_indev_create();
    lv_indev_set_type(sim_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(sim_indev, sim_read_cb);
    lv_indev_set_display(sim_indev, disp);

    ui_async_init();

    test_declarative_tree();
    test_data_binding();
    test_v_show();
    test_v_if();
    test_v_for();
    test_computed();
    test_async();
    test_async_stress();
    test_async_shell();
    test_async_cancel_safety();
    test_v_for_multi_node();
    test_mount_user_data_is_free();
    test_computed_init_once();
    test_custom_widget_template();
    test_match();
    test_when_props();
    test_computed_int2();
    test_responsive();
    test_container_query();
    test_scale_axes();
    test_json_csv();
    test_wm_core();
    test_datetime();
    test_scroll_opt_in();
    test_theme();
    test_desktop_wm_view();
    test_modal();
    test_modal_focus_trap();
    test_dashboard_demo();

    ui_async_deinit();

    printf("\n%d checks, %d failed\n", checks_run, checks_failed);
    printf(checks_failed == 0 ? "ALL TESTS PASSED\n" : "TESTS FAILED\n");
    return checks_failed == 0 ? 0 : 1;
}
