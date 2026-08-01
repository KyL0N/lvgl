/**
 * @file dashboard_vm.c
 */

/*********************
 *      INCLUDES
 *********************/

#include "dashboard_vm.h"

#include <stdio.h>
#include <string.h>

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void compute_health(lv_subject_t * out, lv_subject_t ** src, uint32_t src_cnt, void * user_data);
static int32_t compute_load(int32_t cpu, int32_t mem);

/**********************
 *  GLOBAL VARIABLES
 **********************/

/* 状态声明。字符串状态的两个缓冲区由 UI_SUBJECT_STRING 一并定义，
 * 不用再手写 char buf[N] / char prev[N] / sizeof 这三件套 */
UI_SUBJECT_INT(vm_page);
UI_SUBJECT_INT(vm_cpu);
UI_SUBJECT_INT(vm_mem);
UI_SUBJECT_INT(vm_load);
UI_SUBJECT_INT(vm_probe_state);
UI_SUBJECT_INT(vm_brightness);
UI_SUBJECT_INT(vm_dark_mode);
UI_SUBJECT_INT(vm_wifi);
UI_SUBJECT_INT(vm_log_count);
UI_SUBJECT_INT(vm_dialog);
UI_SUBJECT_STRING(vm_health, 48);
UI_SUBJECT_STRING(vm_probe_result, UI_ASYNC_SHELL_MAX);

/**********************
 *  STATIC VARIABLES
 **********************/

/* Model：这里用一个数组代替真实数据源 */
static char log_lines[DASHBOARD_LOG_MAX][DASHBOARD_LOG_LEN];
static uint32_t log_count;

/* 计算属性句柄，必须与被观察的状态同生命周期 */
static ui_computed_t health_computed;
static ui_computed_t load_computed;

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void dashboard_vm_init(void)
{
    UI_SUBJECT_INT_INIT(vm_page, DASHBOARD_PAGE_OVERVIEW);
    UI_SUBJECT_INT_INIT(vm_cpu, 0);
    UI_SUBJECT_INT_INIT(vm_mem, 0);
    UI_SUBJECT_INT_INIT(vm_load, 0);
    UI_SUBJECT_INT_INIT(vm_probe_state, UI_ASYNC_IDLE);
    UI_SUBJECT_INT_INIT(vm_brightness, 60);
    UI_SUBJECT_INT_INIT(vm_dark_mode, 1);
    UI_SUBJECT_INT_INIT(vm_wifi, 1);
    UI_SUBJECT_INT_INIT(vm_log_count, 0);
    UI_SUBJECT_INT_INIT(vm_dialog, DASHBOARD_DLG_NONE);
    UI_SUBJECT_STRING_INIT(vm_health, "unknown");
    UI_SUBJECT_STRING_INIT(vm_probe_result, "");

    log_count = 0;

    /* 计算属性：任一源变化都会自动重算。
     * 纯整数运算用 INT2 简写，计算函数直接收值返回值 */
    UI_COMPUTED_INT2(&load_computed, &vm_load, compute_load, &vm_cpu, &vm_mem);
    /* 需要写字符串就用通用形式 */
    UI_COMPUTED(&health_computed, &vm_health, compute_health, &vm_cpu, &vm_mem);
}

void dashboard_vm_deinit(void)
{
    ui_computed_deinit(&health_computed);
    ui_computed_deinit(&load_computed);

    lv_subject_deinit(&vm_page);
    lv_subject_deinit(&vm_cpu);
    lv_subject_deinit(&vm_mem);
    lv_subject_deinit(&vm_load);
    lv_subject_deinit(&vm_health);
    lv_subject_deinit(&vm_probe_state);
    lv_subject_deinit(&vm_probe_result);
    lv_subject_deinit(&vm_brightness);
    lv_subject_deinit(&vm_dark_mode);
    lv_subject_deinit(&vm_wifi);
    lv_subject_deinit(&vm_log_count);
    lv_subject_deinit(&vm_dialog);
}

const char * dashboard_vm_log_at(uint32_t index)
{
    if(index >= log_count) return "";
    return log_lines[index];
}

void dashboard_vm_log_add(const char * text)
{
    if(text == NULL) return;

    if(log_count >= DASHBOARD_LOG_MAX) {
        /* 满了就丢掉最旧的一条 */
        memmove(log_lines[0], log_lines[1], sizeof(log_lines[0]) * (DASHBOARD_LOG_MAX - 1));
        log_count = DASHBOARD_LOG_MAX - 1;
    }

    lv_strlcpy(log_lines[log_count], text, DASHBOARD_LOG_LEN);
    log_count++;

    /* 只需要更新"条数"，列表 UI 会自己重建 */
    lv_subject_set_int(&vm_log_count, (int32_t)log_count);
}

void dashboard_vm_log_clear(void)
{
    log_count = 0;
    lv_subject_set_int(&vm_log_count, 0);
    ui_modal_close(&vm_dialog);      /* 命令做完顺手关掉确认框 */
}

void dashboard_vm_probe(void)
{
    /* 状态由 ui_async_shell() 置为 LOADING，结果自动写进 vm_probe_result，
     * 界面上不需要任何 set_text —— UI_MATCH + 绑定标签会自己切换 */
    ui_async_shell("uname -sr", &vm_probe_result, &vm_probe_state);
}

void dashboard_vm_sample(int32_t cpu, int32_t mem)
{
    lv_subject_set_int(&vm_cpu, cpu);
    lv_subject_set_int(&vm_mem, mem);
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

/** 整数计算属性：直接收值、直接返回值 */
static int32_t compute_load(int32_t cpu, int32_t mem)
{
    return cpu > mem ? cpu : mem;
}

/** 通用计算属性：需要写字符串时用这一种 */
static void compute_health(lv_subject_t * out, lv_subject_t ** src, uint32_t src_cnt, void * user_data)
{
    LV_UNUSED(src_cnt);
    LV_UNUSED(user_data);

    int32_t worst = compute_load(ui_src_int(src, 0), ui_src_int(src, 1));
    const char * level = worst >= 90 ? "CRITICAL" : (worst >= 70 ? "HIGH" : "OK");
    lv_subject_snprintf(out, "%s (peak %d%%)", level, (int)worst);
}
