/**
 * @file ui_mvvm.h
 * @brief LVGL 响应式 UI / MVVM 层的总入口。
 *
 * 分层关系：
 *
 *   Model      —— 纯数据与业务逻辑，不认识 LVGL
 *      |  （回调 / 轮询 / 后台线程）
 *   ViewModel  —— 一组 lv_subject_t 状态 + 若干 command 函数
 *      |  （lv_observer 绑定，单向数据流；控件事件反向写状态）
 *   View       —— 只有声明式的宏，不保存任何 lv_obj_t*
 *
 * 只需要 `#include "ui_mvvm.h"` 即可使用四个模块的全部能力。
 */

#ifndef UI_MVVM_H
#define UI_MVVM_H

#include "ui_declarative.h"
#include "ui_widgets.h"
#include "ui_reactive.h"
#include "ui_responsive.h"
#include "ui_modal.h"
#include "ui_linux_async.h"
#include "ui_http.h"
#include "ui_json.h"

#endif /*UI_MVVM_H*/
