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

/**********************
 *  STATIC VARIABLES
 **********************/

lv_subject_t vm_page;
lv_subject_t vm_cpu;
lv_subject_t vm_mem;
lv_subject_t vm_health;
lv_subject_t vm_probe_state;
lv_subject_t vm_probe_result;
lv_subject_t vm_brightness;
lv_subject_t vm_dark_mode;
lv_subject_t vm_wifi;
lv_subject_t vm_log_count;

/* 字符串型 subject 自带缓冲区，由使用方提供 */
static char health_buf[48];
static char health_prev_buf[48];
static char probe_buf[UI_ASYNC_SHELL_MAX];
static char probe_prev_buf[UI_ASYNC_SHELL_MAX];

/* Model：这里用一个环形数组代替真实数据源 */
static char log_lines[DASHBOARD_LOG_MAX][DASHBOARD_LOG_LEN];
static uint32_t log_count;

/* 计算属性句柄，必须与被观察的状态同生命周期 */
static ui_computed_t health_computed;

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void dashboard_vm_init(void)
{
    lv_subject_init_int(&vm_page, DASHBOARD_PAGE_OVERVIEW);
    lv_subject_init_int(&vm_cpu, 0);
    lv_subject_init_int(&vm_mem, 0);
    lv_subject_init_int(&vm_probe_state, UI_ASYNC_IDLE);
    lv_subject_init_int(&vm_brightness, 60);
    lv_subject_init_int(&vm_dark_mode, 1);
    lv_subject_init_int(&vm_wifi, 1);
    lv_subject_init_int(&vm_log_count, 0);

    lv_subject_init_string(&vm_health, health_buf, health_prev_buf, sizeof(health_buf), "unknown");
    lv_subject_init_string(&vm_probe_result, probe_buf, probe_prev_buf, sizeof(probe_buf), "");

    log_count = 0;

    /* 计算属性：health = f(cpu, mem)，任一源变化都会自动重算 */
    UI_COMPUTED(&health_computed, &vm_health, compute_health, &vm_cpu, &vm_mem);
}

void dashboard_vm_deinit(void)
{
    ui_computed_deinit(&health_computed);

    lv_subject_deinit(&vm_page);
    lv_subject_deinit(&vm_cpu);
    lv_subject_deinit(&vm_mem);
    lv_subject_deinit(&vm_health);
    lv_subject_deinit(&vm_probe_state);
    lv_subject_deinit(&vm_probe_result);
    lv_subject_deinit(&vm_brightness);
    lv_subject_deinit(&vm_dark_mode);
    lv_subject_deinit(&vm_wifi);
    lv_subject_deinit(&vm_log_count);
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
}

void dashboard_vm_probe(void)
{
    /* 状态由 ui_async_run() 置为 LOADING，结果自动写进 vm_probe_result，
     * 界面上不需要任何 set_text —— UI_IF + 绑定标签会自己切换 */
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

static void compute_health(lv_subject_t * out, lv_subject_t ** src, uint32_t src_cnt, void * user_data)
{
    LV_UNUSED(src_cnt);
    LV_UNUSED(user_data);

    int32_t cpu = ui_src_int(src, 0);
    int32_t mem = ui_src_int(src, 1);
    int32_t worst = cpu > mem ? cpu : mem;

    const char * level = worst >= 90 ? "CRITICAL" : (worst >= 70 ? "HIGH" : "OK");
    lv_subject_snprintf(out, "%s (peak %d%%)", level, (int)worst);
}
