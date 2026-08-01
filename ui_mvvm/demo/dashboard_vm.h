/**
 * @file dashboard_vm.h
 * @brief 示例 ViewModel —— 界面能看到的全部信息都在这里，以 lv_subject_t 的形式暴露。
 *
 * View 只依赖这些状态，Model（数据来源）只写这些状态，两边互不认识。
 */

#ifndef DASHBOARD_VM_H
#define DASHBOARD_VM_H

#ifdef __cplusplus
extern "C" {
#endif

#include "../ui_mvvm.h"

/*********************
 *      DEFINES
 *********************/

#define DASHBOARD_LOG_MAX   32
#define DASHBOARD_LOG_LEN   64

/**********************
 *      TYPEDEFS
 **********************/

/** 弹窗 id。0 必须留给"没有弹窗" */
typedef enum {
    DASHBOARD_DLG_NONE = 0,
    DASHBOARD_DLG_CLEAR_LOG = 1,
} dashboard_dialog_t;

/** 页签 */
typedef enum {
    DASHBOARD_PAGE_OVERVIEW = 0,
    DASHBOARD_PAGE_SETTINGS = 1,
} dashboard_page_t;

/**********************
 * GLOBAL VARIABLES
 **********************/

/* ---- 导航 ---- */
extern lv_subject_t vm_page;          /**< int: dashboard_page_t */

/* ---- 指标 ---- */
extern lv_subject_t vm_cpu;           /**< int: 0..100 */
extern lv_subject_t vm_mem;           /**< int: 0..100 */
extern lv_subject_t vm_load;          /**< int: 计算属性，max(cpu, mem) */
extern lv_subject_t vm_health;        /**< string: 计算属性，健康度描述 */

/* ---- 异步任务 ---- */
extern lv_subject_t vm_probe_state;   /**< int: ui_async_state_t */
extern lv_subject_t vm_probe_result;  /**< string: 探测结果 */

/* ---- 设置项 ---- */
extern lv_subject_t vm_brightness;    /**< int: 0..100 */
extern lv_subject_t vm_dark_mode;     /**< int: 0/1 */
extern lv_subject_t vm_wifi;          /**< int: 0/1 */

/* ---- 日志列表 ---- */
extern lv_subject_t vm_log_count;     /**< int: 当前日志条数，UI_FOR 监听它 */

/* ---- 弹窗 ---- */
extern lv_subject_t vm_dialog;        /**< int: dashboard_dialog_t，0 = 无弹窗 */

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/** 初始化所有状态与计算属性。必须在建 UI 之前调用 */
void dashboard_vm_init(void);

/** 释放订阅关系 */
void dashboard_vm_deinit(void);

/** 读取第 index 条日志（供 UI_FOR 的单项渲染使用） */
const char * dashboard_vm_log_at(uint32_t index);

/** 追加一条日志（会自动更新 vm_log_count） */
void dashboard_vm_log_add(const char * text);

/** 清空日志 */
void dashboard_vm_log_clear(void);

/** command：在后台探测系统信息，结果写入 vm_probe_result */
void dashboard_vm_probe(void);

/** command：模拟一次采样，更新 cpu / mem */
void dashboard_vm_sample(int32_t cpu, int32_t mem);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*DASHBOARD_VM_H*/
