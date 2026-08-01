/**
 * @file ui_http.h
 * @brief 后台 HTTP GET —— 建在 ui_linux_async 之上，结果直接落进状态。
 *
 * 用法和别处一样：请求是命令，结果是状态，界面只管绑定。
 *
 * @code
 * UI_SUBJECT_INT(vm_weather_state);          // ui_async_state_t
 * UI_SUBJECT_STRING(vm_weather_raw, 2048);
 *
 * ui_http_get("https://api.open-meteo.com/v1/forecast?...",
 *             &vm_weather_raw, &vm_weather_state);
 * @endcode
 *
 * 实现方式是在后台线程里 `popen("curl ...")`。选 curl 而不是链接 libcurl，
 * 是为了让这一层零依赖 —— 嵌入式工程通常有自己的网络栈，
 * 换成 lwIP / ESP-HTTP-Client 只需要替换 `ui_http_set_backend()` 里那个函数。
 *
 * 离线 / 单元测试：`ui_http_set_fixture_dir()` 之后，所有请求都会改从本地文件读，
 * 文件名是 URL 的哈希，这样没有网络也能跑通整条链路。
 */

#ifndef UI_HTTP_H
#define UI_HTTP_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/

#include "ui_linux_async.h"

/*********************
 *      DEFINES
 *********************/

/** 单次响应的最大字节数 */
#ifndef UI_HTTP_MAX_BODY
#define UI_HTTP_MAX_BODY 8192
#endif

/** 请求超时（秒） */
#ifndef UI_HTTP_TIMEOUT_S
#define UI_HTTP_TIMEOUT_S 10
#endif

/**********************
 *      TYPEDEFS
 **********************/

/**
 * 实际执行请求的后端。运行在**工作线程**里，不能碰任何 lv_* API。
 * @param url    请求地址
 * @param buf    输出缓冲区
 * @param size   缓冲区大小
 * @return       写入的字节数，<0 表示失败
 */
typedef int32_t (*ui_http_backend_t)(const char * url, char * buf, size_t size);

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/**
 * 发起一次后台 GET。立刻返回，结果稍后写进状态。
 * @param url     请求地址（会被复制一份）
 * @param out     可选：接收响应体的字符串状态
 * @param state   可选：ui_async_state_t 状态机，界面用它切换加载/结果/错误
 * @return        任务句柄，可用于 ui_async_cancel()
 */
ui_async_task_t * ui_http_get(const char * url, lv_subject_t * out, lv_subject_t * state);

/** 替换请求后端（移植到 RTOS 网络栈时用） */
void ui_http_set_backend(ui_http_backend_t backend);

/**
 * 启用离线模式：所有请求改为读取 `dir/<url哈希>.txt`。
 * 传 NULL 关闭离线模式。用于单元测试和没有网络的演示。
 */
void ui_http_set_fixture_dir(const char * dir);

/** 计算某个 URL 对应的 fixture 文件名（不含目录），便于准备测试数据 */
void ui_http_fixture_name(const char * url, char * buf, size_t size);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*UI_HTTP_H*/
