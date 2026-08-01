/**
 * @file ui_modal.c
 */

/*********************
 *      INCLUDES
 *********************/

#include "ui_modal.h"
#include "ui_responsive.h"

#if LV_USE_OBSERVER

/*********************
 *      DEFINES
 *********************/

/** 关闭弹窗时要还原输入组的输入设备上限 */
#ifndef UI_MODAL_MAX_INDEV
#define UI_MODAL_MAX_INDEV 4
#endif

#define UI_MODAL_CLOSED (-1)
#define UI_MODAL_UNKNOWN (-2)

/**********************
 *      TYPEDEFS
 **********************/

typedef struct {
    lv_indev_t * indev;
    lv_group_t * group;
} ui_modal_indev_slot_t;

typedef struct ui_modal_dsc_t {
    lv_subject_t * subject;
    lv_obj_t *     host;        /**< 全屏遮罩，lv_layer_top() 的子节点 */
    lv_obj_t *     content;     /**< 居中的内容容器，分支渲染到这里 */

    uint32_t       count;
    int32_t        values[UI_MATCH_MAX_CASES];
    ui_render_cb_t renders[UI_MATCH_MAX_CASES];
    ui_render_cb_t default_render;
    void *         user_data;

    int32_t        current;     /**< 已渲染的分支：>=0 case 下标 / CLOSED / UNKNOWN */

    uint8_t        dismissible;
    uint8_t        close_on_esc;
    uint8_t        no_focus_trap;

    /* 焦点接管 */
    lv_group_t *   group;
    ui_modal_indev_slot_t saved[UI_MODAL_MAX_INDEV];
    uint32_t       saved_cnt;

    struct ui_modal_dsc_t * next;   /**< 全局注册表，用于按 subject 查找/替换 */
} ui_modal_dsc_t;

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void modal_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void host_delete_cb(lv_event_t * e);
static void host_click_cb(lv_event_t * e);
static void host_key_cb(lv_event_t * e);
static void focus_capture_begin(ui_modal_dsc_t * dsc);
static void focus_capture_end(ui_modal_dsc_t * dsc);
static void focus_release(ui_modal_dsc_t * dsc);
static void enable_bubble_recursive(lv_obj_t * obj);

/**********************
 *  STATIC VARIABLES
 **********************/

static ui_modal_dsc_t * modal_list;

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

ui_match_builder_t ui_modal_begin(lv_subject_t * subject, const UI_ModalProps * p)
{
    ui_match_builder_t b;
    lv_memzero(&b, sizeof(b));
    b.subject   = subject;
    b.user_data = p ? p->user_data : NULL;

    if(subject == NULL) {
        LV_LOG_WARN("UI_MODAL: subject is NULL");
        return b;
    }

    /* 同一个 subject 重复声明是安全的：先把旧宿主拆掉 */
    ui_modal_destroy(subject);

    lv_obj_t * layer = lv_layer_top();
    if(layer == NULL) return b;

    ui_modal_dsc_t * dsc = lv_malloc(sizeof(ui_modal_dsc_t));
    LV_ASSERT_MALLOC(dsc);
    if(dsc == NULL) return b;
    lv_memzero(dsc, sizeof(*dsc));

    dsc->subject       = subject;
    dsc->user_data     = b.user_data;
    dsc->current       = UI_MODAL_UNKNOWN;
    dsc->dismissible   = p->dismissible;
    dsc->no_focus_trap = p->no_focus_trap;
    /* 0 = 默认开启；2 = 显式关闭 */
    dsc->close_on_esc  = (p->close_on_esc == 2) ? 0 : 1;

    /* 遮罩：铺满整屏并吸收所有点击，这就是"模态"的含义 */
    lv_obj_t * host = lv_obj_create(layer);
    if(host == NULL) {
        lv_free(dsc);
        return b;
    }
    dsc->host = host;

    ui_make_transparent(host);
    lv_obj_set_size(host, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(host, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(host, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_color(host, lv_color_hex(p->scrim ? (p->scrim & 0x00FFFFFF) : 0x000000), 0);
    lv_obj_set_style_bg_opa(host, p->scrim ? (lv_opa_t)(p->scrim >> 24) : (lv_opa_t)(LV_OPA_70), 0);
#if LV_USE_FLEX
    lv_obj_set_flex_flow(host, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(host, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
#endif

    /* 内容容器也要可点击，否则点在弹窗本体上会被当成点遮罩 */
    lv_obj_t * content = lv_obj_create(host);
    dsc->content = content;
    ui_make_transparent(content);
    lv_obj_add_flag(content, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(content, LV_SIZE_CONTENT, LV_SIZE_CONTENT);

    lv_obj_add_event_cb(host, host_delete_cb, LV_EVENT_DELETE, dsc);
    lv_obj_add_event_cb(host, host_click_cb, LV_EVENT_CLICKED, dsc);
    lv_obj_add_event_cb(host, host_key_cb, LV_EVENT_KEY, dsc);

    UI_Common common = UI_COMMON_OF(p);
    common.w = 0;   /* 宿主必须铺满，不允许被公共属性改尺寸 */
    common.h = 0;
    ui_apply_common(content, &common);

    dsc->next  = modal_list;
    modal_list = dsc;

    b.mount = content;
    b.impl  = dsc;
    return b;
}

void ui_modal_end(ui_match_builder_t * b)
{
    if(b == NULL || b->impl == NULL || b->subject == NULL) return;

    ui_modal_dsc_t * dsc = b->impl;
    dsc->count          = b->count;
    dsc->default_render = b->default_render;
    for(uint32_t i = 0; i < b->count; i++) {
        dsc->values[i]  = b->values[i];
        dsc->renders[i] = b->renders[i];
    }

    /* 注册即触发：如果状态本来就是打开的，这里会立刻把弹窗渲染出来 */
    lv_subject_add_observer_obj(b->subject, modal_observer_cb, dsc->host, dsc);
}

void ui_modal_open(lv_subject_t * subject, int32_t dialog_id)
{
    if(subject) lv_subject_set_int(subject, dialog_id);
}

void ui_modal_close(lv_subject_t * subject)
{
    if(subject) lv_subject_set_int(subject, 0);
}

bool ui_modal_is_open(lv_subject_t * subject)
{
    if(subject == NULL) return false;
    return lv_subject_get_int(subject) != 0;
}

void ui_modal_destroy(lv_subject_t * subject)
{
    ui_modal_dsc_t * dsc = modal_list;
    while(dsc) {
        ui_modal_dsc_t * next = dsc->next;
        if(subject == NULL || dsc->subject == subject) {
            /* host_delete_cb 会把它从链表摘掉并释放 */
            lv_obj_delete(dsc->host);
        }
        dsc = next;
    }
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static void modal_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    ui_modal_dsc_t * dsc = lv_observer_get_user_data(observer);
    if(dsc == NULL || dsc->host == NULL) return;

    int32_t value = lv_subject_get_int(subject);

    int32_t branch = UI_MODAL_CLOSED;
    if(value != 0) {                       /* 0 恒定表示"没有弹窗" */
        branch = UI_MATCH_MAX_CASES;       /* 先当作 default */
        for(uint32_t i = 0; i < dsc->count; i++) {
            if(dsc->values[i] == value) {
                branch = (int32_t)i;
                break;
            }
        }
        if(branch == UI_MATCH_MAX_CASES && dsc->default_render == NULL) {
            LV_LOG_WARN("UI_MODAL: no case for value %" LV_PRId32 ", staying closed", value);
            branch = UI_MODAL_CLOSED;
        }
    }

    if(branch == dsc->current) return;
    dsc->current = branch;

    /* 先还原输入组再销毁控件，避免组里留下悬空对象 */
    focus_release(dsc);
    lv_obj_clean(dsc->content);

    if(branch == UI_MODAL_CLOSED) {
        /* 隐藏的对象不参与命中测试，触摸会重新落到下面的界面上 */
        lv_obj_add_flag(dsc->host, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    lv_obj_remove_flag(dsc->host, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(dsc->host);     /* 多个弹窗叠加时，后开的在上面 */

    ui_render_cb_t render = (branch == UI_MATCH_MAX_CASES)
                            ? dsc->default_render : dsc->renders[branch];

    /* 渲染期间把默认输入组指向弹窗自己的组，
     * 于是新建的控件会自动进组 —— 这正是 LVGL 设计 lv_group_set_default() 的用途 */
    focus_capture_begin(dsc);
    if(render) render(dsc->content, dsc->user_data);
    focus_capture_end(dsc);

    /* 让子控件的按键事件冒泡到 host，ESC 才能被接住 */
    enable_bubble_recursive(dsc->content);
}

static void host_delete_cb(lv_event_t * e)
{
    ui_modal_dsc_t * dsc = lv_event_get_user_data(e);
    if(dsc == NULL) return;

    focus_release(dsc);

    /* 从注册表摘除 */
    ui_modal_dsc_t ** link = &modal_list;
    while(*link) {
        if(*link == dsc) {
            *link = dsc->next;
            break;
        }
        link = &(*link)->next;
    }

    lv_free(dsc);
}

static void host_click_cb(lv_event_t * e)
{
    ui_modal_dsc_t * dsc = lv_event_get_user_data(e);
    if(dsc == NULL || !dsc->dismissible) return;

    /* 子控件的点击会冒泡上来，只有点在遮罩本身时才算"点空白处" */
    if(lv_event_get_target_obj(e) != lv_event_get_current_target_obj(e)) return;

    lv_subject_set_int(dsc->subject, 0);
}

static void host_key_cb(lv_event_t * e)
{
    ui_modal_dsc_t * dsc = lv_event_get_user_data(e);
    if(dsc == NULL || !dsc->close_on_esc) return;

    if(lv_event_get_key(e) == LV_KEY_ESC) lv_subject_set_int(dsc->subject, 0);
}

static void focus_capture_begin(ui_modal_dsc_t * dsc)
{
    if(dsc->no_focus_trap) return;

    dsc->group = lv_group_create();
    if(dsc->group == NULL) return;

    /* 记下当前默认组，渲染期间换成弹窗的组 */
    dsc->saved_cnt = 0;
    lv_group_t * prev_default = lv_group_get_default();
    dsc->saved[dsc->saved_cnt].indev = NULL;          /* 用 indev==NULL 这一格保存默认组 */
    dsc->saved[dsc->saved_cnt].group = prev_default;
    dsc->saved_cnt++;

    lv_group_set_default(dsc->group);
}

static void focus_capture_end(ui_modal_dsc_t * dsc)
{
    if(dsc->no_focus_trap || dsc->group == NULL) return;

    /* 还原默认组（第 0 格） */
    lv_group_set_default(dsc->saved[0].group);

    /* 把键盘/编码器切到弹窗的组，原来的组记下来待还原 */
    lv_indev_t * indev = lv_indev_get_next(NULL);
    while(indev) {
        lv_indev_type_t type = lv_indev_get_type(indev);
        if((type == LV_INDEV_TYPE_KEYPAD || type == LV_INDEV_TYPE_ENCODER) &&
           dsc->saved_cnt < UI_MODAL_MAX_INDEV) {
            dsc->saved[dsc->saved_cnt].indev = indev;
            dsc->saved[dsc->saved_cnt].group = lv_indev_get_group(indev);
            dsc->saved_cnt++;
            lv_indev_set_group(indev, dsc->group);
        }
        indev = lv_indev_get_next(indev);
    }
}

static void focus_release(ui_modal_dsc_t * dsc)
{
    if(dsc->group == NULL) {
        dsc->saved_cnt = 0;
        return;
    }

    /* 第 0 格是默认组，从第 1 格起才是 indev */
    for(uint32_t i = 1; i < dsc->saved_cnt; i++) {
        if(dsc->saved[i].indev) lv_indev_set_group(dsc->saved[i].indev, dsc->saved[i].group);
    }
    dsc->saved_cnt = 0;

    /* 组里的对象随 lv_obj_clean() 一起消失，这里只需要销毁组本身。
     * 注意顺序：必须先把 indev 切走，否则会短暂指向已删除的组 */
    lv_group_delete(dsc->group);
    dsc->group = NULL;
}

/** 递归打开事件冒泡，让弹窗内部的按键能传到 host */
static void enable_bubble_recursive(lv_obj_t * obj)
{
    uint32_t cnt = lv_obj_get_child_count(obj);
    for(uint32_t i = 0; i < cnt; i++) {
        lv_obj_t * child = lv_obj_get_child(obj, (int32_t)i);
        lv_obj_add_flag(child, LV_OBJ_FLAG_EVENT_BUBBLE);
        enable_bubble_recursive(child);
    }
}

/*--------------------------------------------------------------------------
 * Dialog 控件
 *--------------------------------------------------------------------------*/

UI_WIDGET_CREATE(Dialog)
{
    lv_obj_t * root    = NULL;
    lv_obj_t * content = NULL;

    int32_t max_w = props->max_w;
    if(max_w == 0) {
        int32_t vw80 = ui_vw(80);
        max_w = vw80 > 0 ? vw80 : 260;      /* 没启用 ui_responsive 时给个合理默认值 */
    }

    /* 给了 `.style` 就把外观整个交给它，底色和圆角都不再本地设 ——
     * 局部样式优先级更高，这里要是硬写一个底色，共享样式就换不动了，
     * 弹窗会成为唯一一处换肤换不到的地方 */
    ui_color_t panel_bg = props->bg;
    if(!ui_color_is_set(panel_bg) && props->style == NULL) panel_bg = UI_RGB(0x22222E);

    UI_VBOX(.w = max_w, .pad = 16, .gap = 12, .radius = props->style ? 0 : 12,
            .bg = panel_bg, .style = props->style, .ref = &root) {

        /* `.title_color` 不填就不设局部色，标题于是继承面板的文字色 ——
         * 这样共享样式换了文字色，标题会跟着变 */
        if(props->title || props->title_bind) {
            UI_LABEL(.text = props->title, .bind = props->title_bind,
                     .color = props->title_color, .w = UI_FILL,
                     .long_mode = LV_LABEL_LONG_MODE_WRAP);
        }
        if(props->text || props->text_bind) {
            UI_LABEL(.text = props->text, .bind = props->text_bind, .fmt = props->text_fmt,
                     .w = UI_FILL, .long_mode = LV_LABEL_LONG_MODE_WRAP);
        }

        /* 内容区：UI_DIALOG(){ ... } 里的节点落在这里，通常是按钮行 */
        UI_HBOX(.gap = 8, .main_align = LV_FLEX_ALIGN_END, .ref = &content) {
        }
    }

    UI_WIDGET_RETURN_AS(root, content);
}

#endif /*LV_USE_OBSERVER*/
