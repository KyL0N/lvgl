/**
 * @file desk_calendar.h
 * @brief 用按钮矩阵画的月历。
 *
 * 它自己不持有任何日期：年月日全在 `desk_datetime.h` 的状态里。
 * 换月、选日、高亮，都是订阅那些状态之后自动发生的。
 */

#ifndef DESK_CALENDAR_H
#define DESK_CALENDAR_H

#ifdef __cplusplus
extern "C" {
#endif

#include "../ui_mvvm.h"

UI_WIDGET_PROPS(Calendar,
                /* 目前没有额外属性：日期完全由状态决定，不从构造参数来 */
               );

UI_WIDGET_CREATE(Calendar);

#define UI_CALENDAR(...) UI_WIDGET_CALL(Calendar, __VA_ARGS__)

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*DESK_CALENDAR_H*/
