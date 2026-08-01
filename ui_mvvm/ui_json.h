/**
 * @file ui_json.h
 * @brief 够用就好的 JSON / CSV 取值器。
 *
 * 不是通用解析器：不建语法树、不分配内存、不校验整份文档，
 * 只做一件事 —— 在一段文本里按路径找到某个键的值。
 * 这正是嵌入式设备消费 REST API 时的典型需求（响应格式已知且固定）。
 *
 * @code
 * // {"current":{"temperature_2m":21.5,"weather_code":3}}
 * float t;
 * ui_json_get_float(body, "current.temperature_2m", &t);   // 21.5
 *
 * int32_t code;
 * ui_json_get_int(body, "current.weather_code", &code);    // 3
 *
 * char city[32];
 * ui_json_get_string(body, "timezone", city, sizeof(city));
 * @endcode
 *
 * 路径只支持 `a.b.c` 形式的对象嵌套，以及 `a[2].b` 形式的数组下标。
 * 遇到解析不了的输入一律返回 false，不会崩。
 */

#ifndef UI_JSON_H
#define UI_JSON_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/

#include "lvgl.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/**
 * 按路径取出原始值（不含引号）。
 * @param json  JSON 文本
 * @param path  例如 "current.temperature_2m" 或 "rates[0].close"
 * @param buf   输出缓冲
 * @param size  缓冲大小
 * @return      找到并写入返回 true
 */
bool ui_json_get_string(const char * json, const char * path, char * buf, size_t size);

/** 按路径取整数（会截断小数） */
bool ui_json_get_int(const char * json, const char * path, int32_t * out);

/** 按路径取定点数：返回值 = 实际值 * scale，避免依赖浮点 */
bool ui_json_get_fixed(const char * json, const char * path, int32_t scale, int32_t * out);

#if LV_USE_FLOAT
/** 按路径取浮点数 */
bool ui_json_get_float(const char * json, const char * path, float * out);
#endif

/**
 * 取 CSV 里某一行某一列（0 起算）。用于 Stooq 之类返回 CSV 的接口。
 * @param csv   CSV 文本
 * @param row   行号，0 通常是表头
 * @param col   列号
 */
bool ui_csv_get(const char * csv, uint32_t row, uint32_t col, char * buf, size_t size);

/** 取 CSV 单元格并转成定点数 */
bool ui_csv_get_fixed(const char * csv, uint32_t row, uint32_t col, int32_t scale, int32_t * out);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*UI_JSON_H*/
