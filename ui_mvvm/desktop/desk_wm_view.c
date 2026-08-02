/**
 * @file desk_wm_view.c
 * @brief 窗口壳池：desk_wm 的状态 -> 屏幕上的窗口。
 *
 * 这个文件是"离散走响应式、连续不走"这条线的落脚点，看它就能看懂整套设计：
 *
 *   离散（开关、最小化、最大化、贴边、焦点、层级）
 *       -> 订阅 desk_wm 的 subject，回调里改控件。没有一行"记得同步一下"的胶水。
 *
 *   连续（拖拽和缩放过程中的逐帧坐标）
 *       -> `drag_frame` 这一个局部变量说了算，直接 lv_obj_set_pos()，
 *          全程不碰 desk_wm。松手时才 commit 一次。
 *
 * 松手那一刻两边本来就一致，所以不会有跳变；而拖拽期间也不会有 60 次
 * 观察者链调用和 60 次布局重算。
 */

/*********************
 *      INCLUDES
 *********************/

#include "desk_wm_view.h"
#include "desk_wm.h"
#include "desk_apps.h"
#include "desk_chrome.h"
#include "desk_theme.h"

/*********************
 *      DEFINES
 *********************/

/** 缩放方向位 */
#define GRIP_L       0x1
#define GRIP_R       0x2
#define GRIP_T       0x4
#define GRIP_B       0x8

/** 事件 user_data 打包：低 4 位是缩放方向，高位是窗口 id */
#define PACK(id, dir)   ((void *)(uintptr_t)(((uint32_t)(id) << 4) | (uint32_t)(dir)))
#define UNPACK_ID(ud)   ((int32_t)((uintptr_t)(ud) >> 4))
#define UNPACK_DIR(ud)  ((uint32_t)((uintptr_t)(ud) & 0xF))

/**********************
 *      TYPEDEFS
 **********************/

typedef struct {
    lv_obj_t * shell;
    lv_obj_t * lights;      /**< 交通灯容器，hover 时整组显出符号 */
    bool       shown;       /**< 视觉上是否可见，用来给出现/消失动画去抖 */
    bool       placed;      /**< 第一次摆位不做动画，否则会从 (0,0) 飞过来 */
    /* 出现/消失动画的终点姿态。最小化时缩得更小并飞向 Dock */
    int32_t    end_scale;
    int32_t    tx, ty;
} win_view_t;

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void build_shell(lv_obj_t * layer, int32_t id);
static void add_grip(lv_obj_t * shell, int32_t id, uint32_t dir, lv_align_t align,
                     int32_t w, int32_t h);
static void add_light(lv_obj_t * parent, int32_t id, desk_style_role_t lit, const char * glyph,
                      lv_event_cb_t cb);

static void geom_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void visible_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void snap_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void layer_deleted_cb(lv_event_t * e);

static void sync_geometry(void);
static void layer_origin(int32_t * ox, int32_t * oy);
static void apply_frame(int32_t id, const lv_area_t * f);

static void geom_anim_exec(void * var, int32_t v);
static void appear_exec(void * var, int32_t v);
static void hide_done_cb(lv_anim_t * a);
static void start_appear(win_view_t * vw, bool in, uint32_t ms);

static void titlebar_event_cb(lv_event_t * e);
static void grip_event_cb(lv_event_t * e);
static void begin_gesture(int32_t id);
static void end_gesture(bool use_snap);

static void light_close_cb(lv_event_t * e);
static void light_min_cb(lv_event_t * e);
static void light_zoom_cb(lv_event_t * e);
static void lights_hover_cb(lv_event_t * e);
static void reveal_glyphs(lv_obj_t * lights, bool on);

/**********************
 *  STATIC VARIABLES
 **********************/

static lv_obj_t *  win_layer;
static lv_obj_t *  snap_preview;
static win_view_t  views[DESK_WIN_MAX];

/** 正在拖/缩的窗口。-1 表示没有 */
static int32_t   active_id = -1;
static uint32_t  active_dir;          /**< 0 = 移动，否则是缩放方向 */
static lv_area_t drag_frame;          /**< 拖拽期间的真值，绝对坐标 */

/** 每个窗口的几何动画起止，配合 geom_anim_exec 用 */
static lv_area_t anim_from[DESK_WIN_MAX];
static lv_area_t anim_to[DESK_WIN_MAX];

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void desk_wm_view_create(lv_obj_t * ui_parent)
{
    lv_memzero(views, sizeof(views));
    active_id = -1;

    /* 窗口层铺满整个桌面，且不参与任何布局：
     * 这样窗口的父容器坐标 == 屏幕坐标，desk_wm 的 frame 可以直接用 */
    UI_BOX(.ref = &win_layer, .w = UI_FILL, .h = UI_FILL, .pad = UI_ZERO,
           .transparent = 1, .no_scroll = 1) {

        for(int32_t i = 0; i < DESK_WIN_MAX; i++) build_shell(ui_parent, i);

        /* 贴边预览。层级由 sync_geometry() 维护，始终压在被拖的窗口下面 */
        UI_BOX(.ref = &snap_preview, .style = desk_style(DESK_STYLE_SNAP_PREVIEW),
               .hidden = 1, .no_scroll = 1);
    }

    lv_obj_add_event_cb(win_layer, layer_deleted_cb, LV_EVENT_DELETE, NULL);

    /* 几何、层级、贴边提示：三条订阅，之后就再没有"记得刷新一下"的代码了 */
    lv_subject_add_observer_obj(&desk_wm_geom_rev, geom_observer_cb, win_layer, NULL);
    lv_subject_add_observer_obj(&desk_wm_snap_hint, snap_observer_cb, snap_preview, NULL);
}

lv_obj_t * desk_wm_view_shell(int32_t id)
{
    if(id < 0 || id >= DESK_WIN_MAX) return NULL;
    return views[id].shell;
}

bool desk_wm_view_get_area(lv_area_t * out)
{
    if(win_layer == NULL || out == NULL) return false;
    lv_obj_update_layout(win_layer);
    lv_obj_get_content_coords(win_layer, out);
    return true;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

/*--------------------------------
 * 建壳
 *--------------------------------*/

/**
 * 内容区的留白随窗口宽度走。窄窗口再按 12px 留白，可用宽度会被吃掉一大截。
 * 走 ui_adapt 而不是 `.pad = UI_RV(...)`：后者在建树那一刻求值，之后窗口
 * 怎么缩都不会再变，而这里是容器**自己的**属性，重建子树也覆盖不到。
 */
static void content_density_cb(lv_obj_t * obj, ui_size_class_t cls, void * user_data)
{
    LV_UNUSED(cls);
    LV_UNUSED(user_data);

    lv_obj_set_style_pad_all(obj, UI_DP(ui_rv_of(obj, DESK_SPACE_XS, DESK_SPACE_SM,
                                                 DESK_SPACE_MD, DESK_SPACE_MD)), 0);

    /* 正文字号也跟着走。设成局部样式而不是换 `.style`：局部样式优先级高于
     * 共享样式，一句就盖住 DESK_STYLE_LABEL 里的字号，颜色照旧从共享样式来 */
    lv_obj_set_style_text_font(obj, desk_font_in(obj, DESK_FONT_BODY), 0);
    int32_t gap = UI_DP(ui_rv_of(obj, DESK_SPACE_XS, DESK_SPACE_XS,
                                 DESK_SPACE_SM, DESK_SPACE_SM));
    lv_obj_set_style_pad_row(obj, gap, 0);
    lv_obj_set_style_pad_column(obj, gap, 0);
}

static void build_shell(lv_obj_t * ui_parent, int32_t id)
{
    win_view_t * vw = &views[id];
    lv_obj_t *   titlebar = NULL;
    lv_obj_t *   content  = NULL;

    /* 聚焦时的外观差异全部写在这里：`.style_on` + `.style_when` 一对属性，
     * 状态位、绑定、样式挂载都由 DSL 处理，下面不再有任何"记得同步"的代码 */
    lv_subject_t * focus = desk_wm_focus_subject(id);

    /* `.query = 1`：窗口是它内容的**容器查询上下文**。窗口里的东西按窗口有多宽
     * 排版，而不是按屏幕有多宽 —— 一个 190px 宽的窗口开在 4K 屏上也该是紧凑排版。
     * 窗口的宽度由 apply_frame() 直接设定，是确定值，不是 UI_CONTENT，
     * 所以不会有"容器看子项、子项看容器"的循环 */
    UI_VBOX(.ref = &vw->shell, .pad = UI_ZERO, .gap = UI_ZERO, .query = 1,
            .style = desk_style(DESK_STYLE_WINDOW), .hidden = 1, .no_scroll = 1,
            .style_on = desk_style(DESK_STYLE_WINDOW_ACTIVE), .style_when = focus) {

        /* 固定高度的横条只留左右内边距：28px 高再上下各留 12，内容区就只剩 4px，
         * 文字和交通灯都会溢出（然后被滚动条如实地报告出来） */
        UI_HBOX(.ref = &titlebar, .h = UI_DP(DESK_H_TITLEBAR), .pad_x = UI_DP(DESK_SPACE_MD),
                .pad_y = UI_ZERO, .gap = UI_DP(DESK_SPACE_SM),
                .style = desk_style(DESK_STYLE_TITLEBAR),
                .cross_align = LV_FLEX_ALIGN_CENTER, .clickable = 1,
                .style_on = desk_style(DESK_STYLE_TITLEBAR_ACTIVE), .style_when = focus) {

            UI_HBOX(.ref = &vw->lights, .w = UI_CONTENT, .h = UI_CONTENT, .pad = UI_ZERO,
                    .gap = UI_DP(DESK_GAP_LIGHT), .transparent = 1,
                    .cross_align = LV_FLEX_ALIGN_CENTER) {
                add_light(ui_parent, id, DESK_STYLE_LIGHT_CLOSE, "x", light_close_cb);
                add_light(ui_parent, id, DESK_STYLE_LIGHT_MIN,   "-", light_min_cb);
                add_light(ui_parent, id, DESK_STYLE_LIGHT_ZOOM,  "+", light_zoom_cb);
            }

            /* 标题居中：左边是交通灯，右边补一块同宽的空占位，中间 grow */
            UI_LABEL(.bind = desk_wm_title_subject(id), .grow = 1,
                     .text_align = LV_TEXT_ALIGN_CENTER,
                     .style = desk_style(DESK_STYLE_LABEL_SECONDARY));
            UI_SPACER(.w = UI_DP(DESK_D_LIGHT * 3 + DESK_GAP_LIGHT * 2));
        }

        /* 内边距由 content_density_cb 按窗口档位实时改，所以这里不写 `.pad`。
         * 它是**容器自己的**属性，重建子树管不着 —— 重建的是孩子，它自己还在 */
        UI_VBOX(.ref = &content, .grow = 1, .w = UI_FILL,
                .transparent = 1, .scrollable = 1,
                .style = desk_style_in(ui_parent, DESK_STYLE_LABEL)) {

            /* 窗口装什么应用是状态，不是构造参数：换了应用内容自己会重建。
             * 一个应用开两个窗口时，这里就是两棵独立的子树。
             *
             * `.rebuild_when` 挂的是窗口自己的容器档位：把窗口拖窄到跨过断点，
             * 这棵内容子树会按新档位重建一遍（字号、间距、次要元素显不显示都跟着变）。
             * 重建代价很低 —— 内容全是 subject 绑出来的，视图里没有状态。 */
            UI_MATCH(desk_wm_app_subject(id), .rebuild_when = UI_CQ_CLASS(),
                     .w = UI_FILL, .h = UI_CONTENT) {
                UI_CASE(DESK_APP_WEATHER,  desk_app_weather)
                UI_CASE(DESK_APP_MARKETS,  desk_app_markets)
                UI_CASE(DESK_APP_SYSTEM,   desk_app_system)
                UI_CASE(DESK_APP_SETTINGS, desk_app_settings)
                UI_CASE(DESK_APP_PICKER,   desk_app_picker)
            }
        }
    }

    if(vw->shell == NULL) return;

    lv_obj_add_event_cb(titlebar, titlebar_event_cb, LV_EVENT_PRESSED, PACK(id, 0));
    lv_obj_add_event_cb(titlebar, titlebar_event_cb, LV_EVENT_PRESSING, PACK(id, 0));
    lv_obj_add_event_cb(titlebar, titlebar_event_cb, LV_EVENT_RELEASED, PACK(id, 0));
    lv_obj_add_event_cb(titlebar, titlebar_event_cb, LV_EVENT_PRESS_LOST, PACK(id, 0));

    /* 点内容区也要抢焦点，否则只能点标题栏才能把窗口调到前面。
     * dir 传 0xF 表示"只抢焦点，不拖动" */
    lv_obj_add_flag(content, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(content, titlebar_event_cb, LV_EVENT_PRESSED, PACK(id, 0xF));

    ui_adapt(content, content_density_cb, NULL);

    if(vw->lights) {
        lv_obj_add_event_cb(vw->lights, lights_hover_cb, LV_EVENT_HOVER_OVER, NULL);
        lv_obj_add_event_cb(vw->lights, lights_hover_cb, LV_EVENT_HOVER_LEAVE, NULL);
    }

    /* 八向缩放热区。没有光标形状可切，就靠 hover 时的一点高亮提示 */
    int32_t g = UI_DP(DESK_GRIP);
    add_grip(vw->shell, id, GRIP_L,           LV_ALIGN_LEFT_MID,     g, UI_FILL);
    add_grip(vw->shell, id, GRIP_R,           LV_ALIGN_RIGHT_MID,    g, UI_FILL);
    add_grip(vw->shell, id, GRIP_T,           LV_ALIGN_TOP_MID,      UI_FILL, g);
    add_grip(vw->shell, id, GRIP_B,           LV_ALIGN_BOTTOM_MID,   UI_FILL, g);
    add_grip(vw->shell, id, GRIP_L | GRIP_T,  LV_ALIGN_TOP_LEFT,     g * 2, g * 2);
    add_grip(vw->shell, id, GRIP_R | GRIP_T,  LV_ALIGN_TOP_RIGHT,    g * 2, g * 2);
    add_grip(vw->shell, id, GRIP_L | GRIP_B,  LV_ALIGN_BOTTOM_LEFT,  g * 2, g * 2);
    add_grip(vw->shell, id, GRIP_R | GRIP_B,  LV_ALIGN_BOTTOM_RIGHT, g * 2, g * 2);

    lv_subject_add_observer_obj(desk_wm_visible_subject(id), visible_observer_cb,
                                vw->shell, vw);
}

/** 交通灯：一个小圆点，里面藏着 hover 才显出来的符号 */
static void add_light(lv_obj_t * ui_parent, int32_t id, desk_style_role_t lit, const char * glyph,
                      lv_event_cb_t cb)
{
    lv_obj_t * dot = NULL;

    /* 失焦时三个灯一起变灰，这是 macOS 最好认的一个细节。
     * 默认态是灰的，亮色只在聚焦时才套上去 —— 一对属性，没有回调 */
    UI_BUTTON(.ref = &dot, .w = UI_DP(DESK_D_LIGHT), .h = UI_DP(DESK_D_LIGHT), .pad = UI_ZERO,
              .style = desk_style(DESK_STYLE_LIGHT_INACTIVE), .on_click = cb,
              .user_data = PACK(id, 0),
              .style_on = desk_style(lit), .style_when = desk_wm_focus_subject(id));

    if(dot == NULL) return;

    /* 12px 的圆点装不下 12 号字的行高，字形注定要探出去一点点。
     * 这是有意的（macOS 的交通灯符号就是几乎占满圆点），所以明说允许溢出，
     * 而不是让它被默认裁剪规则悄悄切掉 */
    lv_obj_add_flag(dot, LV_OBJ_FLAG_OVERFLOW_VISIBLE);

    lv_obj_t * lb = lv_label_create(dot);
    lv_label_set_text(lb, glyph);
    lv_obj_center(lb);
    lv_obj_set_style_text_font(lb, desk_font(DESK_FONT_FOOTNOTE), 0);
    lv_obj_set_style_text_color(lb, lv_color_black(), 0);
    lv_obj_set_style_text_opa(lb, LV_OPA_TRANSP, 0);
    lv_obj_remove_flag(lb, LV_OBJ_FLAG_CLICKABLE);
    /* hover 事件只发给最里层那个可点的控件，让它冒泡到整组去 */
    lv_obj_add_flag(dot, LV_OBJ_FLAG_EVENT_BUBBLE);
}

static void add_grip(lv_obj_t * shell, int32_t id, uint32_t dir, lv_align_t align,
                     int32_t w, int32_t h)
{
    lv_obj_t * grip = lv_obj_create(shell);
    if(grip == NULL) return;

    lv_obj_remove_style_all(grip);
    lv_obj_add_flag(grip, LV_OBJ_FLAG_FLOATING | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(grip, w == UI_FILL ? LV_PCT(100) : w, h == UI_FILL ? LV_PCT(100) : h);
    lv_obj_align(grip, align, 0, 0);

    /* 平时全透明，按下时透出一点强调色，权当鼠标指针形状的替代提示。
     * 底色走共享样式，所以换强调色时热区提示也跟着换 */
    desk_style_add(grip, DESK_STYLE_SNAP_PREVIEW, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(grip, LV_OPA_TRANSP, 0);

    lv_obj_add_event_cb(grip, grip_event_cb, LV_EVENT_PRESSED, PACK(id, dir));
    lv_obj_add_event_cb(grip, grip_event_cb, LV_EVENT_PRESSING, PACK(id, dir));
    lv_obj_add_event_cb(grip, grip_event_cb, LV_EVENT_RELEASED, PACK(id, dir));
    lv_obj_add_event_cb(grip, grip_event_cb, LV_EVENT_PRESS_LOST, PACK(id, dir));
}

/*--------------------------------
 * 几何与层级：唯一一处把模型写回控件的地方
 *--------------------------------*/

static void geom_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    LV_UNUSED(observer);
    LV_UNUSED(subject);
    sync_geometry();
}

static void layer_origin(int32_t * ox, int32_t * oy)
{
    lv_area_t a;
    if(win_layer) {
        lv_obj_get_content_coords(win_layer, &a);
        *ox = a.x1;
        *oy = a.y1;
    }
    else {
        *ox = 0;
        *oy = 0;
    }
}

static void apply_frame(int32_t id, const lv_area_t * f)
{
    int32_t ox, oy;
    layer_origin(&ox, &oy);
    lv_obj_set_pos(views[id].shell, f->x1 - ox, f->y1 - oy);
    lv_obj_set_size(views[id].shell, lv_area_get_width(f), lv_area_get_height(f));
}

static void geom_anim_exec(void * var, int32_t v)
{
    win_view_t * vw = var;
    int32_t id = (int32_t)(vw - views);
    if(vw->shell == NULL) return;

    const lv_area_t * a = &anim_from[id];
    const lv_area_t * b = &anim_to[id];
    lv_area_t f;
    f.x1 = a->x1 + ((b->x1 - a->x1) * v) / 256;
    f.y1 = a->y1 + ((b->y1 - a->y1) * v) / 256;
    f.x2 = a->x2 + ((b->x2 - a->x2) * v) / 256;
    f.y2 = a->y2 + ((b->y2 - a->y2) * v) / 256;
    apply_frame(id, &f);
}

static void sync_geometry(void)
{
    if(win_layer == NULL) return;

    for(int32_t i = 0; i < DESK_WIN_MAX; i++) {
        win_view_t * vw = &views[i];
        if(vw->shell == NULL) continue;

        const desk_win_t * w = desk_wm_get(i);
        if(w == NULL) continue;

        /* 正在被拖/缩的窗口，控件坐标才是真值，模型这会儿是旧的 —— 别覆盖 */
        if(i == active_id) continue;

        if(!vw->placed) {
            /* 第一次摆位不做动画，否则新窗口会从 (0,0) 飞过来 */
            lv_anim_delete(vw, geom_anim_exec);
            apply_frame(i, &w->frame);
            vw->placed = true;
            continue;
        }

        lv_obj_get_coords(vw->shell, &anim_from[i]);
        anim_to[i] = w->frame;
        if(lv_area_get_width(&anim_from[i]) == lv_area_get_width(&anim_to[i]) &&
           lv_area_get_height(&anim_from[i]) == lv_area_get_height(&anim_to[i]) &&
           anim_from[i].x1 == anim_to[i].x1 && anim_from[i].y1 == anim_to[i].y1) {
            continue;   /* 已经在位，别白跑一次动画 */
        }

        lv_anim_delete(vw, geom_anim_exec);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, vw);
        lv_anim_set_exec_cb(&a, geom_anim_exec);
        lv_anim_set_values(&a, 0, 256);
        lv_anim_set_duration(&a, DESK_MOTION_NORMAL);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);
    }

    /* 层级：模型的 z 顺序直接就是子节点顺序 */
    uint32_t n = desk_wm_z_count();
    for(uint32_t d = 0; d < n; d++) {
        int32_t id = desk_wm_at_z(d);
        if(id >= 0 && id < DESK_WIN_MAX && views[id].shell) {
            lv_obj_move_to_index(views[id].shell, (int32_t)d);
        }
    }
    /* 贴边预览压在最上面那个窗口（也就是正被拖的那个）下面 */
    if(snap_preview) lv_obj_move_to_index(snap_preview, n > 0 ? (int32_t)n - 1 : 0);
}

/*--------------------------------
 * 出现 / 消失 / 最小化动画
 *--------------------------------*/

/** v: 0 = 完全收起（缩到 end_scale 并飞到 tx,ty），256 = 正常显示 */
static void appear_exec(void * var, int32_t v)
{
    win_view_t * vw = var;
    if(vw->shell == NULL) return;

    int32_t inv = 256 - v;
    int32_t sc  = vw->end_scale + ((LV_SCALE_NONE - vw->end_scale) * v) / 256;

    lv_obj_set_style_opa(vw->shell, (lv_opa_t)LV_MIN(v, 255), 0);
    lv_obj_set_style_transform_scale_x(vw->shell, sc, 0);
    lv_obj_set_style_transform_scale_y(vw->shell, sc, 0);
    lv_obj_set_style_translate_x(vw->shell, (vw->tx * inv) / 256, 0);
    lv_obj_set_style_translate_y(vw->shell, (vw->ty * inv) / 256, 0);
}

static void hide_done_cb(lv_anim_t * a)
{
    win_view_t * vw = a->var;
    if(vw->shell == NULL) return;

    lv_obj_add_flag(vw->shell, LV_OBJ_FLAG_HIDDEN);
    /* 姿态复位，免得下次显示时带着上一次的残留 */
    lv_obj_set_style_opa(vw->shell, LV_OPA_COVER, 0);
    lv_obj_set_style_transform_scale_x(vw->shell, LV_SCALE_NONE, 0);
    lv_obj_set_style_transform_scale_y(vw->shell, LV_SCALE_NONE, 0);
    lv_obj_set_style_translate_x(vw->shell, 0, 0);
    lv_obj_set_style_translate_y(vw->shell, 0, 0);
}

static void start_appear(win_view_t * vw, bool in, uint32_t ms)
{
    lv_anim_delete(vw, appear_exec);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, vw);
    lv_anim_set_exec_cb(&a, appear_exec);
    lv_anim_set_values(&a, in ? 0 : 256, in ? 256 : 0);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    if(!in) lv_anim_set_completed_cb(&a, hide_done_cb);
    lv_anim_start(&a);
}

static void visible_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    win_view_t * vw = lv_observer_get_user_data(observer);
    if(vw == NULL || vw->shell == NULL) return;

    bool vis = lv_subject_get_int(subject) != 0;
    if(vw->shown == vis) return;         /* 订阅即触发，首次不要当成"关窗" */
    vw->shown = vis;

    int32_t id = (int32_t)(vw - views);

    /* 最小化和关闭都是"visible 变 0"，靠窗口还在不在区分：
     * 还在 = 最小化，缩向 Dock；不在 = 关闭，原地缩小淡出 */
    bool minimizing = !vis && desk_wm_is_open(id);
    bool restoring  = vis && vw->placed;

    vw->end_scale = DESK_ZOOM_WINDOW_IN;
    vw->tx = 0;
    vw->ty = 0;

    if(minimizing || restoring) {
        const desk_win_t * w = desk_wm_get(id);
        int32_t dx, dy;
        if(w && desk_chrome_dock_slot(w->app, &dx, &dy)) {
            vw->end_scale = DESK_ZOOM_GENIE;
            vw->tx = dx - (w->frame.x1 + w->frame.x2) / 2;
            vw->ty = dy - (w->frame.y1 + w->frame.y2) / 2;
        }
    }

    if(vis) {
        /* 先摆到位再显示，否则动画第一帧会出现在旧位置 */
        const desk_win_t * w = desk_wm_get(id);
        if(w) {
            lv_anim_delete(vw, geom_anim_exec);
            apply_frame(id, &w->frame);
            vw->placed = true;
        }
        lv_obj_remove_flag(vw->shell, LV_OBJ_FLAG_HIDDEN);
        appear_exec(vw, 0);
        start_appear(vw, true, restoring ? DESK_MOTION_GENIE : DESK_MOTION_WINDOW);
    }
    else {
        start_appear(vw, false, minimizing ? DESK_MOTION_GENIE : DESK_MOTION_FAST);
        if(!minimizing) vw->placed = false;   /* 关掉的窗口下次开是新窗口，重新摆位 */
    }
}

/*--------------------------------
 * 贴边预览
 *--------------------------------*/

static void snap_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    lv_obj_t * prev = lv_observer_get_target_obj(observer);
    if(prev == NULL) return;

    desk_snap_t snap = (desk_snap_t)lv_subject_get_int(subject);
    if(snap == DESK_SNAP_NONE) {
        lv_obj_add_flag(prev, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    lv_area_t target;
    desk_wm_snap_target(snap, &target);

    int32_t ox, oy;
    layer_origin(&ox, &oy);
    lv_obj_set_pos(prev, target.x1 - ox, target.y1 - oy);
    lv_obj_set_size(prev, lv_area_get_width(&target), lv_area_get_height(&target));
    lv_obj_remove_flag(prev, LV_OBJ_FLAG_HIDDEN);
}

/*--------------------------------
 * 拖拽与缩放：全程不碰 desk_wm
 *--------------------------------*/

static void begin_gesture(int32_t id)
{
    const desk_win_t * w = desk_wm_get(id);
    if(w == NULL) return;

    lv_anim_delete(&views[id], geom_anim_exec);
    desk_wm_focus(id);                 /* 置顶要在记起点之前：focus 可能会还原最小化的窗口 */

    w = desk_wm_get(id);
    active_id  = id;
    drag_frame = w->frame;
    apply_frame(id, &drag_frame);
}

static void end_gesture(bool use_snap)
{
    int32_t id = active_id;
    if(id < 0) return;

    desk_snap_t snap = use_snap ? (desk_snap_t)lv_subject_get_int(&desk_wm_snap_hint)
                      : DESK_SNAP_NONE;
    desk_wm_set_snap_hint(DESK_SNAP_NONE);

    /* 先清 active_id，commit 触发的 sync_geometry 才会管这个窗口。
     * 此刻控件和模型已经一致，所以那次同步要么什么都不做，
     * 要么就是钳制/贴边带来的那一段"回弹"动画 —— 都不会跳 */
    active_id = -1;

    if(snap != DESK_SNAP_NONE) desk_wm_apply_snap(id, snap);
    else desk_wm_set_frame(id, &drag_frame);
}

static void titlebar_event_cb(lv_event_t * e)
{
    void * ud = lv_event_get_user_data(e);
    int32_t id = UNPACK_ID(ud);
    if(id < 0 || id >= DESK_WIN_MAX || views[id].shell == NULL) return;

    /* dir == 0xF 的那一路是内容区，只抢焦点，不拖动 */
    bool content_only = (UNPACK_DIR(ud) == 0xF);

    switch(lv_event_get_code(e)) {
        case LV_EVENT_PRESSED:
            if(content_only) {
                desk_wm_focus(id);
                return;
            }
            active_dir = 0;
            begin_gesture(id);
            break;

        case LV_EVENT_PRESSING: {
            if(active_id != id || active_dir != 0) return;
            lv_indev_t * indev = lv_indev_active();
            if(indev == NULL) return;

            lv_point_t v;
            lv_indev_get_vect(indev, &v);
            if(v.x == 0 && v.y == 0) return;

            drag_frame.x1 += v.x;
            drag_frame.x2 += v.x;
            drag_frame.y1 += v.y;
            drag_frame.y2 += v.y;
            apply_frame(id, &drag_frame);

            /* 拖到边缘就亮出贴边预览。这里只改提示，不改几何 */
            lv_point_t p;
            lv_indev_get_point(indev, &p);
            desk_wm_set_snap_hint(desk_wm_snap_at(p.x, p.y));
            break;
        }

        case LV_EVENT_RELEASED:
        case LV_EVENT_PRESS_LOST:
            if(active_id == id && active_dir == 0) end_gesture(true);
            break;

        default:
            break;
    }
}

static void grip_event_cb(lv_event_t * e)
{
    void *   ud  = lv_event_get_user_data(e);
    int32_t  id  = UNPACK_ID(ud);
    uint32_t dir = UNPACK_DIR(ud);
    if(id < 0 || id >= DESK_WIN_MAX || views[id].shell == NULL) return;

    switch(lv_event_get_code(e)) {
        case LV_EVENT_PRESSED:
            active_dir = dir;
            begin_gesture(id);
            break;

        case LV_EVENT_PRESSING: {
            if(active_id != id || active_dir != dir) return;
            lv_indev_t * indev = lv_indev_active();
            if(indev == NULL) return;

            lv_point_t v;
            lv_indev_get_vect(indev, &v);
            if(v.x == 0 && v.y == 0) return;

            int32_t min_w = ui_dp(DESK_WIN_MIN_W);
            int32_t min_h = ui_dp(DESK_WIN_MIN_H);

            /* 拖某条边只动那条边。最小尺寸在这里就挡住，
             * 不然窗口会被拖成负宽度然后左右翻转 */
            if(dir & GRIP_L) drag_frame.x1 = LV_MIN(drag_frame.x1 + v.x, drag_frame.x2 - min_w + 1);
            if(dir & GRIP_R) drag_frame.x2 = LV_MAX(drag_frame.x2 + v.x, drag_frame.x1 + min_w - 1);
            if(dir & GRIP_T) drag_frame.y1 = LV_MIN(drag_frame.y1 + v.y, drag_frame.y2 - min_h + 1);
            if(dir & GRIP_B) drag_frame.y2 = LV_MAX(drag_frame.y2 + v.y, drag_frame.y1 + min_h - 1);

            apply_frame(id, &drag_frame);
            break;
        }

        case LV_EVENT_RELEASED:
        case LV_EVENT_PRESS_LOST:
            if(active_id == id && active_dir == dir) end_gesture(false);
            break;

        default:
            break;
    }
}

/*--------------------------------
 * 交通灯
 *--------------------------------*/

static void light_close_cb(lv_event_t * e)
{
    desk_wm_close(UNPACK_ID(lv_event_get_user_data(e)));
}

static void light_min_cb(lv_event_t * e)
{
    desk_wm_minimize(UNPACK_ID(lv_event_get_user_data(e)));
}

static void light_zoom_cb(lv_event_t * e)
{
    desk_wm_toggle_zoom(UNPACK_ID(lv_event_get_user_data(e)));
}

static void reveal_glyphs(lv_obj_t * lights, bool on)
{
    uint32_t cnt = lv_obj_get_child_count(lights);
    for(uint32_t i = 0; i < cnt; i++) {
        lv_obj_t * dot = lv_obj_get_child(lights, (int32_t)i);
        if(lv_obj_get_child_count(dot) == 0) continue;
        lv_obj_set_style_text_opa(lv_obj_get_child(dot, 0), on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    }
}

/**
 * hover 事件只发给最里层那个可点的控件，所以三个灯各自冒泡到这里。
 * 在三个灯之间移动会先收到新灯的 HOVER_OVER、再收到旧灯的 HOVER_LEAVE，
 * 单纯计数会先加后减地闪一下；所以 LEAVE 时用指针位置判断到底出没出这一组。
 */
static void lights_hover_cb(lv_event_t * e)
{
    lv_obj_t * lights = lv_event_get_current_target_obj(e);
    if(lights == NULL) return;

    if(lv_event_get_code(e) == LV_EVENT_HOVER_OVER) {
        reveal_glyphs(lights, true);
        return;
    }

    lv_indev_t * indev = lv_indev_active();
    if(indev == NULL) {
        reveal_glyphs(lights, false);
        return;
    }

    lv_point_t p;
    lv_indev_get_point(indev, &p);
    lv_area_t a;
    lv_obj_get_coords(lights, &a);
    bool inside = p.x >= a.x1 && p.x <= a.x2 && p.y >= a.y1 && p.y <= a.y2;
    if(!inside) reveal_glyphs(lights, false);
}

/*--------------------------------
 * 清理
 *--------------------------------*/

static void layer_deleted_cb(lv_event_t * e)
{
    LV_UNUSED(e);
    /* 换外壳或者销毁整屏时，静态句柄必须一起作废，否则下次同步就是野指针 */
    for(int32_t i = 0; i < DESK_WIN_MAX; i++) lv_anim_delete(&views[i], NULL);
    lv_memzero(views, sizeof(views));
    win_layer    = NULL;
    snap_preview = NULL;
    active_id    = -1;
}
