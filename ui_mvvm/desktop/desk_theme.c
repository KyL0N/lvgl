/**
 * @file desk_theme.c
 */

/*********************
 *      INCLUDES
 *********************/

#include "desk_theme.h"

/*********************
 *      DEFINES
 *********************/

/** 调色板里的一格：明暗两套外观各一个值 */
#define PAIR(light, dark) { (light), (dark) }

/**********************
 *      TYPEDEFS
 **********************/

typedef struct {
    ui_color_t light;
    ui_color_t dark;
} color_pair_t;

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void appearance_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void rebuild_styles(void);
static void refresh_tree(lv_obj_t * obj);
static void style_set_surface(lv_style_t * s, desk_color_role_t bg, int32_t radius);

/**********************
 *  GLOBAL VARIABLES
 **********************/

lv_subject_t desk_appearance;
lv_subject_t desk_accent;

/**********************
 *  STATIC VARIABLES
 **********************/

static bool            initialized;
static lv_style_t      styles[DESK_STYLE_COUNT];
static lv_observer_t * appearance_obs;
static lv_observer_t * accent_obs;

/**
 * 调色板。左列浅色外观，右列深色外观。
 *
 * 数值参考 macOS 的语义色：文字用三级不透明度拉开层次而不是三种不同的灰，
 * 窗口底色浅色下接近纸白、深色下接近 #1E1E1E，表面之间靠 4~8% 的明度差分层。
 * 半透明的几处是在近似 vibrancy —— 软件渲染器没有模糊，只能靠"透一点"
 * 加上有渐变的壁纸来制造"背后有东西"的感觉。
 */
static const color_pair_t palette[DESK_COLOR_COUNT] = {
    /* 文字三级 */
    [DESK_COLOR_LABEL]            = PAIR(UI_RGB(0x1D1D1F), UI_RGB(0xE8EAED)),
    [DESK_COLOR_LABEL_SECONDARY]  = PAIR(UI_RGB(0x6E6E73), UI_RGB(0x98A0AE)),
    [DESK_COLOR_LABEL_TERTIARY]   = PAIR(UI_RGB(0xA1A1A6), UI_RGB(0x6B7280)),

    /* 表面 */
    [DESK_COLOR_WINDOW_BG]        = PAIR(UI_ARGB(0xF2, 0xF6F6F8), UI_ARGB(0xF2, 0x1B1E28)),
    [DESK_COLOR_CONTROL_BG]       = PAIR(UI_RGB(0xE3E3E6),        UI_RGB(0x2E3340)),
    [DESK_COLOR_SEPARATOR]        = PAIR(UI_RGB(0xD2D2D7),        UI_RGB(0x353B4A)),
    [DESK_COLOR_MENUBAR]          = PAIR(UI_ARGB(0xE0, 0xF7F7F9), UI_ARGB(0xE0, 0x0A0C12)),
    [DESK_COLOR_DOCK]             = PAIR(UI_ARGB(0xC8, 0xEDEDF0), UI_ARGB(0xC0, 0x1A1D27)),
    [DESK_COLOR_DOCK_ICON]        = PAIR(UI_RGB(0xFFFFFF),        UI_RGB(0x2A2F3D)),
    [DESK_COLOR_TITLEBAR]         = PAIR(UI_ARGB(0xC0, 0xEAEAEE), UI_ARGB(0xC0, 0x21252F)),
    [DESK_COLOR_TITLEBAR_ACTIVE]  = PAIR(UI_RGB(0xDCDCE1),        UI_RGB(0x32384A)),
    [DESK_COLOR_DESKTOP_TOP]      = PAIR(UI_RGB(0x9FB6D9),        UI_RGB(0x0B1024)),
    [DESK_COLOR_DESKTOP_BOTTOM]   = PAIR(UI_RGB(0xD8C7DE),        UI_RGB(0x2A2350)),

    /* 语义色。深色外观下略微提亮，否则在深底上会发闷 */
    [DESK_COLOR_ON_ACCENT]        = PAIR(UI_RGB(0xFFFFFF),        UI_RGB(0xFFFFFF)),
    [DESK_COLOR_POSITIVE]         = PAIR(UI_RGB(0x1D9A5B),        UI_RGB(0x4ED08A)),
    [DESK_COLOR_NEGATIVE]         = PAIR(UI_RGB(0xD03C3C),        UI_RGB(0xE86A6A)),
    [DESK_COLOR_WARNING]          = PAIR(UI_RGB(0xC2761F),        UI_RGB(0xE0873F)),

    /* 交通灯三色两套外观下一样，这是 macOS 的做法 */
    [DESK_COLOR_LIGHT_CLOSE]      = PAIR(UI_RGB(0xFF5F57),        UI_RGB(0xFF5F57)),
    [DESK_COLOR_LIGHT_MIN]        = PAIR(UI_RGB(0xFEBC2E),        UI_RGB(0xFEBC2E)),
    [DESK_COLOR_LIGHT_ZOOM]       = PAIR(UI_RGB(0x28C840),        UI_RGB(0x28C840)),
    [DESK_COLOR_LIGHT_INACTIVE]   = PAIR(UI_RGB(0xC9C9CE),        UI_RGB(0x4C5162)),

    /* ACCENT 不在这张表里，它由 desk_accent 单独决定，见 accents[] */
    [DESK_COLOR_ACCENT]           = PAIR(0, 0),
};

/** macOS 的"高亮颜色"。深色外观下用更亮的一档，和系统一致 */
static const color_pair_t accents[DESK_ACCENT_COUNT] = {
    [DESK_ACCENT_BLUE]     = PAIR(UI_RGB(0x007AFF), UI_RGB(0x0A84FF)),
    [DESK_ACCENT_PURPLE]   = PAIR(UI_RGB(0xAF52DE), UI_RGB(0xBF5AF2)),
    [DESK_ACCENT_PINK]     = PAIR(UI_RGB(0xFF2D55), UI_RGB(0xFF375F)),
    [DESK_ACCENT_ORANGE]   = PAIR(UI_RGB(0xFF9500), UI_RGB(0xFF9F0A)),
    [DESK_ACCENT_GREEN]    = PAIR(UI_RGB(0x34C759), UI_RGB(0x30D158)),
    [DESK_ACCENT_GRAPHITE] = PAIR(UI_RGB(0x8E8E93), UI_RGB(0x98989D)),
};

static const char * accent_names[DESK_ACCENT_COUNT] = {
    "Blue", "Purple", "Pink", "Orange", "Green", "Graphite",
};

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void desk_theme_init(void)
{
    if(initialized) desk_theme_deinit();

    lv_subject_init_int(&desk_appearance, DESK_APPEARANCE_DARK);
    lv_subject_init_int(&desk_accent, DESK_ACCENT_BLUE);

    for(int32_t i = 0; i < DESK_STYLE_COUNT; i++) lv_style_init(&styles[i]);

    initialized = true;
    rebuild_styles();

    /* 外观和强调色一变就重算所有样式。订阅即触发，所以上面那次 rebuild
     * 其实会被立刻再跑一遍，代价可以忽略，换来的是不用区分首次和后续 */
    appearance_obs = lv_subject_add_observer(&desk_appearance, appearance_observer_cb, NULL);
    accent_obs     = lv_subject_add_observer(&desk_accent, appearance_observer_cb, NULL);
}

void desk_theme_deinit(void)
{
    if(!initialized) return;
    initialized = false;

    if(appearance_obs) {
        lv_observer_remove(appearance_obs);
        appearance_obs = NULL;
    }
    if(accent_obs) {
        lv_observer_remove(accent_obs);
        accent_obs = NULL;
    }

    for(int32_t i = 0; i < DESK_STYLE_COUNT; i++) lv_style_reset(&styles[i]);

    lv_subject_deinit(&desk_appearance);
    lv_subject_deinit(&desk_accent);
}

const char * desk_accent_name(desk_accent_id_t id)
{
    return (id >= 0 && id < DESK_ACCENT_COUNT) ? accent_names[id] : "";
}

ui_color_t desk_color(desk_color_role_t role)
{
    if(role < 0 || role >= DESK_COLOR_COUNT) return UI_RGB(0xFF00FF);

    bool dark = !initialized || lv_subject_get_int(&desk_appearance) == DESK_APPEARANCE_DARK;

    if(role == DESK_COLOR_ACCENT) {
        int32_t id = initialized ? lv_subject_get_int(&desk_accent) : DESK_ACCENT_BLUE;
        if(id < 0 || id >= DESK_ACCENT_COUNT) id = DESK_ACCENT_BLUE;
        return dark ? accents[id].dark : accents[id].light;
    }

    return dark ? palette[role].dark : palette[role].light;
}

const lv_style_t * desk_style(desk_style_role_t role)
{
    if(!initialized || role < 0 || role >= DESK_STYLE_COUNT) return NULL;
    return &styles[role];
}

void desk_style_add(lv_obj_t * obj, desk_style_role_t role, lv_style_selector_t selector)
{
    if(obj == NULL || !initialized || role < 0 || role >= DESK_STYLE_COUNT) return;
    lv_obj_add_style(obj, &styles[role], selector);
}

const lv_font_t * desk_font(desk_font_role_t role)
{
    bool big = ui_screen_get_class() >= UI_SCREEN_LG;

    switch(role) {
        case DESK_FONT_LARGE_TITLE:
            return big ? &lv_font_montserrat_28 : &lv_font_montserrat_22;
        case DESK_FONT_TITLE:
            return big ? &lv_font_montserrat_22 : &lv_font_montserrat_20;
        case DESK_FONT_CALLOUT:
            return big ? &lv_font_montserrat_14 : &lv_font_montserrat_12;
        case DESK_FONT_FOOTNOTE:
            return &lv_font_montserrat_12;
        case DESK_FONT_BODY:
        default:
            return big ? &lv_font_montserrat_16 : &lv_font_montserrat_14;
    }
}

const char * desk_fmt_pct(int32_t pct_x100)
{
    static char buf[16];
    int32_t abs_v = pct_x100 < 0 ? -pct_x100 : pct_x100;
    lv_snprintf(buf, sizeof(buf), "%s%d.%02d%%",
                pct_x100 < 0 ? "-" : "+", abs_v / 100, abs_v % 100);
    return buf;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static void appearance_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    LV_UNUSED(observer);
    LV_UNUSED(subject);
    rebuild_styles();
}

/** 表面的通用部分：底色 + 圆角 + 不描边 */
static void style_set_surface(lv_style_t * s, desk_color_role_t bg, int32_t radius)
{
    ui_color_t c = desk_color(bg);
    lv_style_set_bg_color(s, ui_color(c));
    lv_style_set_bg_opa(s, ui_color_opa(c));
    lv_style_set_radius(s, ui_sp(radius));
    lv_style_set_border_width(s, 0);
}

/**
 * 把当前外观和强调色写进所有共享样式，然后让整棵树重新取值。
 *
 * 换肤的全部代价就是这一个函数：控件一个都不用重建，
 * 因此窗口里的滚动位置、正在跑的请求、已经填好的数据全都留着。
 */
static void rebuild_styles(void)
{
    if(!initialized) return;

    ui_color_t accent = desk_color(DESK_COLOR_ACCENT);
    bool dark = lv_subject_get_int(&desk_appearance) == DESK_APPEARANCE_DARK;

#if LV_USE_THEME_DEFAULT
    /* 先把 LVGL 自带主题的主色也换掉。
     *
     * 不做这一步的话，强调色只能改到本文件管的那些控件，而开关、滑杆、普通按钮
     * 仍然是 LVGL 默认的蓝 —— 一个只改一半的强调色比不改更难看。macOS 的高亮颜色
     * 是全系统的，这里也应该是。
     *
     * `lv_theme_default_init()` 复用同一份主题单例，参数变了就地重写它那批样式，
     * 所以下面那次 report_style_change 会把两边的改动一起带出去。 */
    lv_display_t * disp0 = lv_display_get_default();
    if(disp0) {
        lv_theme_t * th = lv_theme_default_init(disp0, ui_color(accent),
                                                ui_color(desk_color(DESK_COLOR_LABEL_SECONDARY)),
                                                dark, LV_FONT_DEFAULT);
        lv_display_set_theme(disp0, th);
    }
#endif

    /* ---- 壁纸：垂直渐变。渐变是 vibrancy 的一半功劳，
     *      半透明的窗口透上来的颜色因此会随位置变化 ---- */
    lv_style_t * s = &styles[DESK_STYLE_DESKTOP];
    lv_style_set_bg_color(s, ui_color(desk_color(DESK_COLOR_DESKTOP_TOP)));
    lv_style_set_bg_grad_color(s, ui_color(desk_color(DESK_COLOR_DESKTOP_BOTTOM)));
    lv_style_set_bg_grad_dir(s, LV_GRAD_DIR_VER);
    lv_style_set_bg_opa(s, LV_OPA_COVER);
    /* 挂了共享样式的容器不再被 DSL 强制透明（否则样式会被局部样式盖掉），
     * 所以 LVGL 默认主题的边框和内边距还在 —— 壁纸要铺满就得自己清掉，
     * 不然工作区会平白缩进几个像素 */
    lv_style_set_border_width(s, 0);
    lv_style_set_pad_all(s, 0);
    lv_style_set_radius(s, 0);

    /* ---- 窗口：失焦 ---- */
    s = &styles[DESK_STYLE_WINDOW];
    style_set_surface(s, DESK_COLOR_WINDOW_BG, DESK_RADIUS_WINDOW);
    lv_style_set_border_width(s, 1);
    lv_style_set_border_color(s, ui_color(desk_color(DESK_COLOR_SEPARATOR)));
    lv_style_set_shadow_color(s, lv_color_black());
    lv_style_set_shadow_opa(s, LV_OPA_40);
    lv_style_set_shadow_width(s, ui_sp(10));
    lv_style_set_shadow_offset_y(s, ui_sp(3));
    /* 圆角要裁到子控件，否则标题栏的方角会露在窗口圆角外面 */
    lv_style_set_clip_corner(s, true);

    /* ---- 窗口：聚焦。macOS 里主窗口的阴影明显更重，这是最主要的层级线索 ---- */
    s = &styles[DESK_STYLE_WINDOW_ACTIVE];
    lv_style_set_shadow_opa(s, LV_OPA_70);
    lv_style_set_shadow_width(s, ui_sp(26));
    lv_style_set_shadow_offset_y(s, ui_sp(8));
    lv_style_set_border_color(s, ui_color(accent));

    /* ---- 标题栏 ---- */
    s = &styles[DESK_STYLE_TITLEBAR];
    style_set_surface(s, DESK_COLOR_TITLEBAR, 0);

    s = &styles[DESK_STYLE_TITLEBAR_ACTIVE];
    lv_style_set_bg_color(s, ui_color(desk_color(DESK_COLOR_TITLEBAR_ACTIVE)));
    lv_style_set_bg_opa(s, LV_OPA_COVER);

    /* ---- 菜单栏 / Dock ---- */
    s = &styles[DESK_STYLE_MENUBAR];
    style_set_surface(s, DESK_COLOR_MENUBAR, 0);

    s = &styles[DESK_STYLE_DOCK];
    style_set_surface(s, DESK_COLOR_DOCK, DESK_RADIUS_DOCK);
    lv_style_set_border_width(s, 1);
    lv_style_set_border_color(s, ui_color(desk_color(DESK_COLOR_SEPARATOR)));
    lv_style_set_border_opa(s, LV_OPA_30);

    s = &styles[DESK_STYLE_DOCK_ICON];
    style_set_surface(s, DESK_COLOR_DOCK_ICON, DESK_RADIUS_CONTROL * 2);
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL)));

    /* ---- 弹窗 ---- */
    s = &styles[DESK_STYLE_POPOVER];
    style_set_surface(s, DESK_COLOR_WINDOW_BG, DESK_RADIUS_POPOVER);
    lv_style_set_bg_opa(s, LV_OPA_COVER);        /* 弹窗要挡住底下的东西 */
    lv_style_set_border_width(s, 1);
    lv_style_set_border_color(s, ui_color(desk_color(DESK_COLOR_SEPARATOR)));
    lv_style_set_shadow_color(s, lv_color_black());
    lv_style_set_shadow_opa(s, LV_OPA_60);
    lv_style_set_shadow_width(s, ui_sp(30));
    /* 文字色是可继承属性，所以弹窗里的标题和正文不用各自设色就会跟着换 */
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL)));

    /* ---- 控件 ---- */
    s = &styles[DESK_STYLE_CONTROL];
    style_set_surface(s, DESK_COLOR_CONTROL_BG, DESK_RADIUS_CONTROL);
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL)));

    s = &styles[DESK_STYLE_CONTROL_ACCENT];
    lv_style_set_bg_color(s, ui_color(accent));
    lv_style_set_bg_opa(s, LV_OPA_COVER);
    lv_style_set_radius(s, ui_sp(DESK_RADIUS_CONTROL));
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_ON_ACCENT)));

    /* ---- 贴边预览：强调色的半透明矩形 ---- */
    s = &styles[DESK_STYLE_SNAP_PREVIEW];
    lv_style_set_bg_color(s, ui_color(accent));
    lv_style_set_bg_opa(s, LV_OPA_20);
    lv_style_set_border_color(s, ui_color(accent));
    lv_style_set_border_width(s, 2);
    lv_style_set_border_opa(s, LV_OPA_COVER);
    lv_style_set_radius(s, ui_sp(DESK_SPACE_SM));

    /* ---- 文字三级 ---- */
    lv_style_set_text_color(&styles[DESK_STYLE_LABEL],
                            ui_color(desk_color(DESK_COLOR_LABEL)));
    lv_style_set_text_color(&styles[DESK_STYLE_LABEL_SECONDARY],
                            ui_color(desk_color(DESK_COLOR_LABEL_SECONDARY)));
    lv_style_set_text_color(&styles[DESK_STYLE_LABEL_TERTIARY],
                            ui_color(desk_color(DESK_COLOR_LABEL_TERTIARY)));

    /* ---- 交通灯。默认态全灰，聚焦时（LV_STATE_USER_1）才亮出三色 ---- */
    s = &styles[DESK_STYLE_LIGHT_INACTIVE];
    lv_style_set_bg_color(s, ui_color(desk_color(DESK_COLOR_LIGHT_INACTIVE)));
    lv_style_set_bg_opa(s, LV_OPA_COVER);
    lv_style_set_radius(s, LV_RADIUS_CIRCLE);
    lv_style_set_border_width(s, 0);
    lv_style_set_shadow_width(s, 0);

    static const desk_color_role_t light_roles[3] = {
        DESK_COLOR_LIGHT_CLOSE, DESK_COLOR_LIGHT_MIN, DESK_COLOR_LIGHT_ZOOM,
    };
    for(int32_t i = 0; i < 3; i++) {
        s = &styles[DESK_STYLE_LIGHT_CLOSE + i];
        lv_style_set_bg_color(s, ui_color(desk_color(light_roles[i])));
        lv_style_set_bg_opa(s, LV_OPA_COVER);
    }

    /* ---- 强调色色板。每格一个样式，所以换外观时 6 个色块也会一起跟着调 ---- */
    for(int32_t i = 0; i < DESK_ACCENT_COUNT; i++) {
        s = &styles[DESK_STYLE_SWATCH + i];
        lv_style_set_bg_color(s, ui_color(dark ? accents[i].dark : accents[i].light));
        lv_style_set_bg_opa(s, LV_OPA_COVER);
        lv_style_set_radius(s, LV_RADIUS_CIRCLE);
        lv_style_set_border_width(s, 0);
        lv_style_set_shadow_width(s, 0);
    }

    /* 选中的那一格套一圈环。哪一格选中由 `desk_accent` 绑状态位决定，不需要代码去改 */
    s = &styles[DESK_STYLE_SWATCH_SELECTED];
    lv_style_set_border_color(s, ui_color(desk_color(DESK_COLOR_LABEL)));
    lv_style_set_border_width(s, 2);
    lv_style_set_border_opa(s, LV_OPA_COVER);
    lv_style_set_pad_all(s, ui_sp(2));

    /* 让所有挂了这些样式的控件重新取值。传 NULL = 全部样式 */
    lv_obj_report_style_change(NULL);

    /* report_style_change 只遍历 display 的 screens[]，而 top/sys layer
     * 是 display 上另外两个成员，不在那个数组里 —— 挂在顶层的弹窗刷不到，
     * 得自己补一遍，否则换外观时弹窗会保持旧配色 */
    lv_display_t * d = lv_display_get_next(NULL);
    while(d) {
        refresh_tree(lv_display_get_layer_top(d));
        refresh_tree(lv_display_get_layer_sys(d));
        d = lv_display_get_next(d);
    }
}

static void refresh_tree(lv_obj_t * obj)
{
    if(obj == NULL) return;

    lv_obj_refresh_style(obj, LV_PART_ANY, LV_STYLE_PROP_ANY);

    uint32_t cnt = lv_obj_get_child_count(obj);
    for(uint32_t i = 0; i < cnt; i++) {
        refresh_tree(lv_obj_get_child(obj, (int32_t)i));
    }
}
