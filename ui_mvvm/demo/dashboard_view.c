/**
 * @file dashboard_view.c
 * @brief 示例 View —— 整个文件没有一个 `lv_obj_t *` 变量，也没有一次 `set_text`。
 *
 * 三条规则就能读懂全文：
 *   1. 缩进就是控件树，容器宏后面跟 `{ }`。
 *   2. `.bind = &某状态` 表示"这里显示的值来自这个状态"，之后自动刷新。
 *   3. `.show_when` / `UI_MATCH` 决定什么时候显示什么，不需要手动增删控件。
 *
 * 尺寸全部相对化：`UI_DP()` 按设计稿等比缩放，`UI_RV()` 按容器档位取值，
 * `.hide_when = &ui_viewport_is_narrow` 让小屏自动省掉次要元素。
 *
 * 注意：LVGL 内置的 Montserrat 字体不含中文字形，因此界面文案用 ASCII，
 * 中文只出现在注释里。接入中文字库后把字符串换成中文即可。
 */

/*********************
 *      INCLUDES
 *********************/

#include "dashboard.h"
#include "dashboard_vm.h"
#include "custom_widgets.h"

/*********************
 *      DEFINES
 *********************/

#define COLOR_BG        UI_RGB(0x101018)
#define COLOR_PANEL     UI_RGB(0x1C1C28)
#define COLOR_ACCENT    UI_RGB(0x8AB4F8)
#define COLOR_WARN      UI_RGB(0xF9AB6B)
#define COLOR_MUTED     UI_RGB(0x9AA0AE)

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void on_probe_clicked(lv_event_t * e);
static void on_clear_confirmed(lv_event_t * e);

/*--------------------------------------------------------------------------
 * 可复用组件：一张指标卡
 *--------------------------------------------------------------------------*/

UI_PROPS(StatCard) {
    const char *   title;
    lv_subject_t * value;   /**< 0..100 的整数状态 */
    const char *   unit;
    ui_color_t     accent;
};

static UI_COMPONENT(StatCard)
{
    UI_CARD(.title = props.title, .grow = 1, .bg = COLOR_PANEL, .title_color = COLOR_MUTED) {
        UI_HBOX(.gap = 4, .cross_align = LV_FLEX_ALIGN_END) {
            UI_LABEL(.bind = props.value, .fmt = "%d", .color = props.accent);
            UI_LABEL(.text = props.unit, .color = COLOR_MUTED);
        }
        UI_BAR(.bind = props.value, .max = 100, .w = UI_FILL, .h = 6,
               .indicator = props.accent, .bg = UI_RGB(0x2A2A3A));
    }
}

/*--------------------------------------------------------------------------
 * 片段：UI_MATCH / UI_IF 按需重建的子树
 *--------------------------------------------------------------------------*/

static UI_FRAGMENT(probe_idle_view)
{
    UI_LABEL(.text = "Press Probe to read system info", .color = COLOR_MUTED);
}

static UI_FRAGMENT(probe_loading_view)
{
    UI_HBOX(.gap = 8, .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_SPINNER(.w = 24, .h = 24);
        UI_LABEL(.text = "Probing...", .color = COLOR_MUTED);
    }
}

static UI_FRAGMENT(probe_result_view)
{
    UI_LABEL(.bind = &vm_probe_result, .w = UI_FILL, .long_mode = LV_LABEL_LONG_MODE_WRAP);
}

static UI_FRAGMENT(probe_error_view)
{
    UI_LABEL(.text = "Probe failed", .color = COLOR_WARN);
}

/** 确认弹窗：整个流程没有回调返回值，全靠状态 */
static UI_FRAGMENT(clear_log_dialog)
{
    UI_DIALOG(.title = "Clear log?", .text = "All entries will be removed.",
              .title_color = COLOR_WARN) {
        /* 取消：纯属性，一行回调都不用写 */
        UI_BUTTON(.text = "Cancel", UI_CLOSES(&vm_dialog));
        /* 确定：调 ViewModel 的命令，命令内部会自己关掉弹窗 */
        UI_BUTTON(.text = "Clear", .on_click = on_clear_confirmed, .bg = COLOR_WARN);
    }
}

/** 列表项：日志一行 */
static UI_ITEM(log_item)
{
    UI_ROW(.label = dashboard_vm_log_at(index), .h = 24);
}

/*--------------------------------------------------------------------------
 * 页面
 *--------------------------------------------------------------------------*/

static UI_FRAGMENT(overview_page)
{
    UI_VBOX(.gap = UI_DP(12), .h = UI_FILL) {

        /* 窄屏时两张卡竖着叠，宽屏时并排 —— 旋转屏幕会实时翻转 */
        UI_STACK(.breakpoint = UI_SIZE_SM, .gap = UI_DP(12)) {
            UI_USE(StatCard, .title = "CPU", .value = &vm_cpu, .unit = "%", .accent = COLOR_ACCENT);
            UI_USE(StatCard, .title = "MEM", .value = &vm_mem, .unit = "%", .accent = COLOR_WARN);
        }

        /* 两个计算属性，界面只管显示 */
        UI_ROW(.label = "Health", .bind = &vm_health, .value_color = COLOR_MUTED);
        /* 尺寸按设计稿等比缩放；小屏上仪表盘直接不显示，省空间 */
        UI_GAUGE(.bind = &vm_load, .max = 100, .knobless = 1,
                 .w = UI_DP(88), .h = UI_DP(88), .indicator = COLOR_ACCENT,
                 .hide_when = &ui_viewport_is_narrow);

        UI_CARD(.title = "System probe", .bg = COLOR_PANEL, .title_color = COLOR_MUTED) {

            /* 探测中禁用按钮 —— 直接写成属性，不用再包一层 */
            UI_BUTTON(.text = "Probe", .on_click = on_probe_clicked, .w = UI_DP(110),
                      .disable_if = &vm_probe_state, .disable_if_eq = UI_ASYNC_LOADING);

            /* 一个状态 -> 四种界面，像 switch 一样读，只占一个挂载点 */
            UI_MATCH(&vm_probe_state) {
                UI_CASE(UI_ASYNC_IDLE,    probe_idle_view)
                UI_CASE(UI_ASYNC_LOADING, probe_loading_view)
                UI_CASE(UI_ASYNC_OK,      probe_result_view)
                UI_DEFAULT(probe_error_view)
            }
        }

        /* v-for：只需要维护"条数" */
        UI_CARD(.title = "Log", .grow = 1, .h = UI_FILL, .bg = COLOR_PANEL, .title_color = COLOR_MUTED) {
            UI_VBOX(.h = UI_FILL, .grow = 1, .scrollable = 1) {
                UI_FOR(.count = &vm_log_count, .item_render = log_item, .incremental = 1);
            }
            /* 打开弹窗 = 写状态，和切页签是同一种写法 */
            UI_BUTTON(.text = "Clear...", .click_set = &vm_dialog,
                      .click_value = DASHBOARD_DLG_CLEAR_LOG,
                      .disable_if = &vm_log_count, .disable_if_eq = 0);
        }
    }
}

static UI_FRAGMENT(settings_page)
{
    UI_VBOX(.gap = 12) {
        /* 自定义组合控件，用法和内建容器一样 */
        UI_PANEL(.title = "Display", .accent = COLOR_ACCENT) {
            UI_HBOX(.gap = 8, .cross_align = LV_FLEX_ALIGN_CENTER) {
                UI_LABEL(.text = "Brightness", .w = UI_DP(110));
                UI_SLIDER(.bind = &vm_brightness, .min = 0, .max = 100, .grow = 1);
                UI_LABEL(.bind = &vm_brightness, .fmt = "%d%%", .w = UI_DP(48), .color = COLOR_MUTED);
            }
            UI_HBOX(.gap = 8, .cross_align = LV_FLEX_ALIGN_CENTER) {
                UI_LABEL(.text = "Dark mode", .grow = 1);
                UI_SWITCH(.bind = &vm_dark_mode);
            }
        }

        UI_PANEL(.title = "Network", .accent = COLOR_WARN) {
            UI_HBOX(.gap = 8, .cross_align = LV_FLEX_ALIGN_CENTER) {
                UI_LABEL(.text = "Wi-Fi", .grow = 1);
                UI_SWITCH(.bind = &vm_wifi);
            }
            /* Wi-Fi 关掉时整行隐藏。.show_when = 状态为真时显示，没有参考值要记 */
            UI_ROW(.label = "SSID", .value = "lab-2.4G", .value_color = COLOR_MUTED,
                   .show_when = &vm_wifi);
        }
    }
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void dashboard_create(lv_obj_t * parent)
{
    UI_MOUNT(parent) {
        UI_VBOX(.w = UI_FILL, .h = UI_FILL, .pad = UI_RV(8, 12, 16, 24), .gap = UI_DP(12), .bg = COLOR_BG) {

            UI_TITLEBAR(.title = "Device Dashboard") {
                /* 点击即写状态，没有事件回调也没有句柄 */
                UI_BUTTON(.text = "Overview", .click_set = &vm_page, .click_value = DASHBOARD_PAGE_OVERVIEW);
                UI_BUTTON(.text = "Settings", .click_set = &vm_page, .click_value = DASHBOARD_PAGE_SETTINGS);
            }

            /* 路由也是 UI_MATCH：加一页就加一行 UI_CASE */
            UI_MATCH(&vm_page, .grow = 1, .h = UI_FILL) {
                UI_CASE(DASHBOARD_PAGE_OVERVIEW, overview_page)
                UI_CASE(DASHBOARD_PAGE_SETTINGS, settings_page)
            }
        }
    }

    /* 模态弹窗挂在 lv_layer_top() 上，与上面的树无关，写在哪都一样。
     * 声明一次即可，之后靠 vm_dialog 这个状态开关 */
    UI_MODAL(&vm_dialog, .dismissible = 1) {
        UI_CASE(DASHBOARD_DLG_CLEAR_LOG, clear_log_dialog)
    }
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static void on_probe_clicked(lv_event_t * e)
{
    LV_UNUSED(e);
    dashboard_vm_probe();
}

static void on_clear_confirmed(lv_event_t * e)
{
    LV_UNUSED(e);
    dashboard_vm_log_clear();
}
