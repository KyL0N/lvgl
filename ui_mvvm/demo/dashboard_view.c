/**
 * @file dashboard_view.c
 * @brief 示例 View —— 整个文件没有一个 `lv_obj_t *` 变量，也没有一次 `set_text`。
 *
 * 界面上所有会变化的东西都绑定到 ViewModel 的状态上；
 * 所有交互都直接写状态（`click_set` / `click_toggle` / 双向绑定），
 * 因此不需要"控制器"去手动同步控件。
 *
 * 注意：LVGL 内置的 Montserrat 字体不含中文字形，因此界面文案用 ASCII，
 * 中文只出现在注释里。接入中文字库后把字符串换成中文即可。
 */

/*********************
 *      INCLUDES
 *********************/

#include "dashboard.h"
#include "dashboard_vm.h"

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

/*--------------------------------------------------------------------------
 * 可复用组件：一张指标卡
 *
 * 属性用 C99 指定初始化器传入，未填的字段自动为 0/NULL，
 * 调用点写起来接近 JSX 的 attribute。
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
            /* 数值直接绑定状态：状态一变，标签自己刷新 */
            UI_LABEL(.subject = props.value, .fmt = "%d", .color = props.accent);
            UI_LABEL(.text = props.unit, .color = COLOR_MUTED);
        }
        UI_BAR(.subject = props.value, .max = 100, .w = UI_FILL, .h = 6,
               .indicator = props.accent, .bg = UI_RGB(0x2A2A3A));
    }
}

/*--------------------------------------------------------------------------
 * 片段（fragment）：可以被 UI_IF 按需重建的子树
 *--------------------------------------------------------------------------*/

/** 探测中：转圈 + 文案 */
static UI_FRAGMENT(probe_loading_fragment)
{
    UI_HBOX(.gap = 8, .cross_align = LV_FLEX_ALIGN_CENTER) {
        UI_SPINNER(.w = 24, .h = 24);
        UI_LABEL(.text = "Probing...", .color = COLOR_MUTED);
    }
}

/** 探测成功：直接显示结果状态 */
static UI_FRAGMENT(probe_result_fragment)
{
    UI_LABEL(.subject = &vm_probe_result, .w = UI_FILL, .long_mode = LV_LABEL_LONG_MODE_WRAP);
}

/** 探测失败 */
static UI_FRAGMENT(probe_error_fragment)
{
    UI_LABEL(.text = "Probe failed", .color = COLOR_WARN);
}

/** 列表项：日志一行 */
static UI_ITEM(log_item)
{
    UI_ROW(.label = dashboard_vm_log_at(index), .h = 24);
}

/*--------------------------------------------------------------------------
 * 页面
 *--------------------------------------------------------------------------*/

/** 概览页 */
static UI_FRAGMENT(overview_page)
{
    UI_VBOX(.gap = 12, .h = UI_FILL) {

        /* 两张指标卡，组件复用 */
        UI_HBOX(.gap = 12) {
            UI_USE(StatCard, .title = "CPU", .value = &vm_cpu, .unit = "%", .accent = COLOR_ACCENT);
            UI_USE(StatCard, .title = "MEM", .value = &vm_mem, .unit = "%", .accent = COLOR_WARN);
        }

        /* 计算属性：health 由 cpu/mem 自动派生，这里只管显示 */
        UI_ROW(.label = "Health", .value_subject = &vm_health, .value_color = COLOR_MUTED);

        UI_CARD(.title = "System probe", .bg = COLOR_PANEL, .title_color = COLOR_MUTED) {

            /* 需要调用 command 的场景：事件回调只做一件事 —— 转发给 ViewModel */
            UI_WITH(UI_BUTTON(.text = "Probe", .on_click = on_probe_clicked, .w = 110)) {
                UI_DISABLE_IF_EQ(&vm_probe_state, UI_ASYNC_LOADING);   /* 探测中禁用按钮 */
            }

            /* v-show：空闲提示常驻节点，只切换显示 */
            UI_WITH(UI_LABEL(.text = "Press Probe to read system info", .color = COLOR_MUTED)) {
                UI_SHOW_IF_EQ(&vm_probe_state, UI_ASYNC_IDLE);
            }

            /* v-if：三种结果状态各自对应一棵子树，切换时才重建 */
            UI_IF(.when = &vm_probe_state, .value = UI_ASYNC_LOADING, .then_render = probe_loading_fragment);
            UI_IF(.when = &vm_probe_state, .value = UI_ASYNC_OK,      .then_render = probe_result_fragment);
            UI_IF(.when = &vm_probe_state, .value = UI_ASYNC_ERROR,   .then_render = probe_error_fragment);
        }

        /* v-for：监听条数，自动渲染列表 */
        UI_CARD(.title = "Log", .grow = 1, .h = UI_FILL, .bg = COLOR_PANEL, .title_color = COLOR_MUTED) {
            UI_VBOX(.h = UI_FILL, .scrollable = 1) {
                UI_FOR(.count = &vm_log_count, .item_render = log_item, .incremental = 1);
            }
        }
    }
}

/** 设置页 */
static UI_FRAGMENT(settings_page)
{
    UI_VBOX(.gap = 12) {
        UI_CARD(.title = "Display", .bg = COLOR_PANEL, .title_color = COLOR_MUTED) {
            UI_HBOX(.gap = 8, .cross_align = LV_FLEX_ALIGN_CENTER) {
                UI_LABEL(.text = "Brightness", .w = 110);
                /* 双向绑定：拖动滑杆直接写状态 */
                UI_SLIDER(.subject = &vm_brightness, .min = 0, .max = 100, .grow = 1);
                UI_LABEL(.subject = &vm_brightness, .fmt = "%d%%", .w = 48, .color = COLOR_MUTED);
            }
            UI_HBOX(.gap = 8, .cross_align = LV_FLEX_ALIGN_CENTER) {
                UI_LABEL(.text = "Dark mode", .grow = 1);
                UI_SWITCH(.subject = &vm_dark_mode);
            }
        }

        UI_CARD(.title = "Network", .bg = COLOR_PANEL, .title_color = COLOR_MUTED) {
            UI_HBOX(.gap = 8, .cross_align = LV_FLEX_ALIGN_CENTER) {
                UI_LABEL(.text = "Wi-Fi", .grow = 1);
                UI_SWITCH(.subject = &vm_wifi);
            }
            /* Wi-Fi 关掉时这一行整体隐藏（v-show，节点不销毁） */
            UI_WITH(UI_ROW(.label = "SSID", .value = "lab-2.4G", .value_color = COLOR_MUTED)) {
                UI_SHOW_IF_EQ(&vm_wifi, 1);
            }
        }
    }
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void dashboard_create(lv_obj_t * parent)
{
    UI_MOUNT(parent) {
        UI_VBOX(.w = UI_FILL, .h = UI_FILL, .pad = 12, .gap = 12, .bg = COLOR_BG) {

            UI_TITLEBAR(.title = "Device Dashboard") {
                /* 点击即写状态，没有事件回调也没有句柄 */
                UI_BUTTON(.text = "Overview", .click_set = &vm_page, .click_value = DASHBOARD_PAGE_OVERVIEW,
                          .enable_if = &vm_page, .enable_if_eq = DASHBOARD_PAGE_SETTINGS);
                UI_BUTTON(.text = "Settings", .click_set = &vm_page, .click_value = DASHBOARD_PAGE_SETTINGS,
                          .enable_if = &vm_page, .enable_if_eq = DASHBOARD_PAGE_OVERVIEW);
            }

            /* 路由：页签切换时才重建对应页面 */
            UI_IF(.when = &vm_page, .value = DASHBOARD_PAGE_OVERVIEW, .grow = 1, .h = UI_FILL,
                  .then_render = overview_page, .else_render = settings_page);
        }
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
