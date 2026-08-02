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
static void rebuild_widget_styles(void);
static void refresh_tree(lv_obj_t * obj);
static void style_set_surface(lv_style_t * s, desk_color_role_t bg, int32_t radius);
static const lv_font_t * font_of(bool big, desk_font_role_t role);
static bool density_is_regular(ui_size_class_t cls);
static void theme_apply_cb(lv_theme_t * th, lv_obj_t * obj);
static void install_theme(void);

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
static lv_observer_t * screen_obs;

/** 我们自己的子主题。父主题是 LVGL 默认主题，我们只在它之上覆盖 */
static lv_theme_t *    desk_lv_theme;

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
    install_theme();

    /* 外观、强调色、屏幕档位任一变化都重算所有样式。订阅即触发，所以上面那次
     * rebuild 会被立刻再跑一遍，代价可以忽略，换来的是不用区分首次和后续。
     *
     * 屏幕档位也订阅，是因为字号在样式里 —— 换了档位字号得跟着换。 */
    appearance_obs = lv_subject_add_observer(&desk_appearance, appearance_observer_cb, NULL);
    accent_obs     = lv_subject_add_observer(&desk_accent, appearance_observer_cb, NULL);
    screen_obs     = lv_subject_add_observer(&ui_viewport_class, appearance_observer_cb, NULL);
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
    if(screen_obs) {
        lv_observer_remove(screen_obs);
        screen_obs = NULL;
    }

    /* 先把主题摘掉再 reset 样式：主题还挂着的话，退出前新建的任何控件
     * （比如 LVGL 内部重建滚动条）都会去引用已经被释放的样式 */
    if(desk_lv_theme) {
        lv_display_t * disp = lv_display_get_default();
        if(disp) lv_display_set_theme(disp, lv_theme_default_get());
        lv_theme_delete(desk_lv_theme);
        desk_lv_theme = NULL;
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

/**
 * 排版密度只有两档，分界在 SM|MD 之间（默认 768px）。
 * 窗口宽度进不了 LG，用 LG 当分界的话窗口内容永远是紧凑的，
 * 那等于没有容器查询。
 */
static bool density_is_regular(ui_size_class_t cls)
{
    return cls >= UI_SIZE_MD;
}

const lv_font_t * desk_font(desk_font_role_t role)
{
    return font_of(density_is_regular(ui_viewport_get_class()), role);
}

const lv_font_t * desk_font_in(const lv_obj_t * obj, desk_font_role_t role)
{
    return font_of(density_is_regular(ui_size_class_of(obj)), role);
}

const lv_style_t * desk_style_in(const lv_obj_t * obj, desk_style_role_t role)
{
    if(!density_is_regular(ui_size_class_of(obj))) {
        switch(role) {
            case DESK_STYLE_LABEL:
                role = DESK_STYLE_LABEL_COMPACT;
                break;
            case DESK_STYLE_LABEL_SECONDARY:
                role = DESK_STYLE_LABEL_SECONDARY_COMPACT;
                break;
            case DESK_STYLE_LABEL_TERTIARY:
                role = DESK_STYLE_LABEL_TERTIARY_COMPACT;
                break;
            default:
                /* 其余角色只有颜色和形状，没有排版，紧凑与否都一样 */
                break;
        }
    }
    return desk_style(role);
}

static const lv_font_t * font_of(bool big, desk_font_role_t role)
{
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
    lv_style_set_radius(s, ui_dp(radius));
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
        /* 只重算，**不要**在这里 lv_display_set_theme()：
         * 那会把 install_theme() 装上的子主题又换回默认主题，而本函数每次
         * 换外观都会跑 —— 订阅即触发，于是子主题装上的下一刻就被冲掉了。
         * 默认主题是个单例，就地重写即可，子主题的 parent 指的就是它。 */
        lv_theme_default_init(disp0, ui_color(accent),
                              ui_color(desk_color(DESK_COLOR_LABEL_SECONDARY)),
                              dark, LV_FONT_DEFAULT);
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
    lv_style_set_shadow_width(s, ui_dp(10));
    lv_style_set_shadow_offset_y(s, ui_dp(3));
    /* 圆角要裁到子控件，否则标题栏的方角会露在窗口圆角外面 */
    lv_style_set_clip_corner(s, true);

    /* ---- 窗口：聚焦。macOS 里主窗口的阴影明显更重，这是最主要的层级线索 ---- */
    s = &styles[DESK_STYLE_WINDOW_ACTIVE];
    lv_style_set_shadow_opa(s, LV_OPA_70);
    lv_style_set_shadow_width(s, ui_dp(26));
    lv_style_set_shadow_offset_y(s, ui_dp(8));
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
    lv_style_set_shadow_width(s, ui_dp(30));
    /* 文字色是可继承属性，所以弹窗里的标题和正文不用各自设色就会跟着换 */
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL)));

    /* ---- 控件 ---- */
    s = &styles[DESK_STYLE_CONTROL];
    style_set_surface(s, DESK_COLOR_CONTROL_BG, DESK_RADIUS_CONTROL);
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL)));

    s = &styles[DESK_STYLE_CONTROL_ACCENT];
    lv_style_set_bg_color(s, ui_color(accent));
    lv_style_set_bg_opa(s, LV_OPA_COVER);
    lv_style_set_radius(s, ui_dp(DESK_RADIUS_CONTROL));
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_ON_ACCENT)));

    /* ---- 贴边预览：强调色的半透明矩形 ---- */
    s = &styles[DESK_STYLE_SNAP_PREVIEW];
    lv_style_set_bg_color(s, ui_color(accent));
    lv_style_set_bg_opa(s, LV_OPA_20);
    lv_style_set_border_color(s, ui_color(accent));
    lv_style_set_border_width(s, 2);
    lv_style_set_border_opa(s, LV_OPA_COVER);
    lv_style_set_radius(s, ui_dp(DESK_SPACE_SM));

    /* ---- 文字三级。**字号也在这里**，所以调用点写一个 `.style` 就够了 ----
     * 层级本来就是"颜色 + 字号"共同表达的一件事，拆成两个属性去写，
     * 只会让两者迟早对不上：改了颜色忘了字号，或者反过来 */
    s = &styles[DESK_STYLE_LABEL];
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL)));
    lv_style_set_text_font(s, desk_font(DESK_FONT_BODY));

    s = &styles[DESK_STYLE_LABEL_SECONDARY];
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL_SECONDARY)));
    lv_style_set_text_font(s, desk_font(DESK_FONT_CALLOUT));

    s = &styles[DESK_STYLE_LABEL_TERTIARY];
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL_TERTIARY)));
    lv_style_set_text_font(s, desk_font(DESK_FONT_FOOTNOTE));

    /* 同样三级的紧凑版。颜色一字不差，只有字号小一档 —— 窄容器里的内容
     * 走 desk_style_in() 会自动换到这三个。
     * 只给"带排版"的角色做变体：其余角色只有颜色和形状，紧凑与否都一样，
     * 全套复制一份纯属浪费内存 */
    s = &styles[DESK_STYLE_LABEL_COMPACT];
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL)));
    lv_style_set_text_font(s, font_of(false, DESK_FONT_BODY));

    s = &styles[DESK_STYLE_LABEL_SECONDARY_COMPACT];
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL_SECONDARY)));
    lv_style_set_text_font(s, font_of(false, DESK_FONT_CALLOUT));

    s = &styles[DESK_STYLE_LABEL_TERTIARY_COMPACT];
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL_TERTIARY)));
    lv_style_set_text_font(s, font_of(false, DESK_FONT_FOOTNOTE));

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
    lv_style_set_pad_all(s, ui_dp(2));

    rebuild_widget_styles();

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

/*--------------------------------
 * 控件级样式：把 macOS 的形状语言压到 LVGL 每一类控件上
 *--------------------------------*/

/**
 * 只改 `lv_theme_default_init()` 的主色是不够的：那只换了颜色，
 * 形状语言还是 LVGL 的 —— 圆角、内边距、按钮高度、开关比例、
 * 尤其是那条又粗又实的滚动条，都不是 macOS 的样子。
 *
 * 这里做的是一个**子主题**：父主题仍是 LVGL 默认主题（所以没被照顾到的控件
 * 依然有合理外观，不会变成裸对象），我们的回调在它之后跑，因此优先级更高。
 * 好处是这套外观对**任何人新建的控件**都成立，不只是本工程显式挂过样式的那些。
 */
static void rebuild_widget_styles(void)
{
    ui_color_t accent = desk_color(DESK_COLOR_ACCENT);
    lv_style_t * s;

    /* ---- 按钮：macOS 的按钮是圆角小、无边框、不带阴影的 ----
     *
     * 这里**只管外观，不管几何**：不设 min_height，也不设内边距。
     * 主题一旦规定尺寸，所有非常规用法就全被撑坏 —— 交通灯是 12x12 的圆点，
     * 色板是 20x20 的方块，它们也都是 lv_button。之前设了 min_height 28，
     * 交通灯当场变成 12x28 的椭圆并把标题栏顶穿。
     * 尺寸留给调用点，父主题的内边距照旧生效。 */
    s = &styles[DESK_STYLE_W_BUTTON];
    style_set_surface(s, DESK_COLOR_CONTROL_BG, DESK_RADIUS_CONTROL);
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL)));
    lv_style_set_text_font(s, desk_font(DESK_FONT_CALLOUT));
    lv_style_set_shadow_width(s, 0);
    /* 内边距要设，且要小：28px 高的按钮上下各留 3 才装得下 14 号字的行高。
     * 内边距和 min_height 的区别在于它只往里缩，不强迫控件长大，
     * 所以 12x12 的交通灯配 `.pad = UI_ZERO` 依然是 12x12 */
    lv_style_set_pad_hor(s, ui_dp(DESK_SPACE_MD));
    lv_style_set_pad_ver(s, ui_dp(3));

    /* 按下去是压暗一点，不是换个颜色 */
    s = &styles[DESK_STYLE_W_BUTTON_PRESSED];
    lv_style_set_bg_opa(s, LV_OPA_COVER);
    lv_style_set_bg_color(s, lv_color_darken(ui_color(desk_color(DESK_COLOR_CONTROL_BG)), 40));

    /* macOS 的禁用态就是整体变淡，不是变灰 —— 用 opa 而不是换色 */
    s = &styles[DESK_STYLE_W_BUTTON_DISABLED];
    lv_style_set_opa(s, LV_OPA_40);

    /* ---- 滑杆/开关的圆钮：白色 + 一点阴影，这是 macOS 最好认的一处 ---- */
    s = &styles[DESK_STYLE_W_KNOB];
    lv_style_set_bg_color(s, lv_color_white());
    lv_style_set_bg_opa(s, LV_OPA_COVER);
    lv_style_set_radius(s, LV_RADIUS_CIRCLE);
    lv_style_set_border_width(s, 0);
    lv_style_set_shadow_color(s, lv_color_black());
    lv_style_set_shadow_opa(s, LV_OPA_30);
    lv_style_set_shadow_width(s, ui_dp(4));
    lv_style_set_shadow_offset_y(s, ui_dp(1));
    lv_style_set_pad_all(s, ui_dp(2));

    /* ---- 槽与填充 ---- */
    s = &styles[DESK_STYLE_W_TRACK];
    lv_style_set_bg_color(s, ui_color(desk_color(DESK_COLOR_SEPARATOR)));
    lv_style_set_bg_opa(s, LV_OPA_COVER);
    lv_style_set_radius(s, LV_RADIUS_CIRCLE);
    lv_style_set_border_width(s, 0);

    s = &styles[DESK_STYLE_W_INDICATOR];
    lv_style_set_bg_color(s, ui_color(accent));
    lv_style_set_bg_opa(s, LV_OPA_COVER);
    lv_style_set_radius(s, LV_RADIUS_CIRCLE);

    /* ---- 输入类：底色是"凹进去"的，聚焦时描一圈强调色 ---- */
    s = &styles[DESK_STYLE_W_FIELD];
    style_set_surface(s, DESK_COLOR_WINDOW_BG, DESK_RADIUS_CONTROL);
    lv_style_set_bg_opa(s, LV_OPA_COVER);
    lv_style_set_border_width(s, 1);
    lv_style_set_border_color(s, ui_color(desk_color(DESK_COLOR_SEPARATOR)));
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL)));
    lv_style_set_pad_all(s, ui_dp(DESK_SPACE_SM));

    s = &styles[DESK_STYLE_W_FIELD_FOCUSED];
    lv_style_set_border_color(s, ui_color(accent));
    lv_style_set_border_width(s, 2);
    lv_style_set_outline_color(s, ui_color(accent));
    lv_style_set_outline_opa(s, LV_OPA_30);
    lv_style_set_outline_width(s, ui_dp(3));

    /* ---- 滚轮选中行 ----
     * LVGL 默认拿主色把那一行整条填满。macOS 的日期滚轮不是这样：
     * 它是一条很淡的灰带，文字保持正常颜色 —— 饱和的强调色在这里会喧宾夺主，
     * 而且三个滚轮并排时会变成三条刺眼的色块 */
    s = &styles[DESK_STYLE_W_ROLLER_SEL];
    lv_style_set_bg_color(s, ui_color(desk_color(DESK_COLOR_CONTROL_BG)));
    lv_style_set_bg_opa(s, LV_OPA_COVER);
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL)));
    lv_style_set_radius(s, ui_dp(DESK_RADIUS_CONTROL));
    lv_style_set_border_width(s, 0);

    /* ---- 日历格子 ----
     * 放在主题里而不是日历自己设局部样式：局部样式是建树那一刻的快照，
     * 换外观时不会动，浅色外观下就会变成"白底上的浅灰字" */
    s = &styles[DESK_STYLE_W_CAL_CELL];
    lv_style_set_bg_opa(s, LV_OPA_TRANSP);
    lv_style_set_border_width(s, 0);
    lv_style_set_shadow_width(s, 0);
    lv_style_set_radius(s, LV_RADIUS_CIRCLE);
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_LABEL)));
    lv_style_set_text_font(s, desk_font(DESK_FONT_CALLOUT));

    s = &styles[DESK_STYLE_W_CAL_CELL_SEL];
    lv_style_set_bg_opa(s, LV_OPA_COVER);
    lv_style_set_bg_color(s, ui_color(accent));
    lv_style_set_text_color(s, ui_color(desk_color(DESK_COLOR_ON_ACCENT)));

    s = &styles[DESK_STYLE_W_CAL_CELL_PRESSED];
    lv_style_set_bg_opa(s, LV_OPA_20);
    lv_style_set_bg_color(s, ui_color(accent));

    /* ---- 滚动条：macOS 是细的、圆的、悬浮的，且没有槽 ----
     * 默认主题那条又粗又实的竖条是整套界面里最不像 macOS 的一处 */
    s = &styles[DESK_STYLE_W_SCROLLBAR];
    lv_style_set_bg_color(s, ui_color(desk_color(DESK_COLOR_LABEL_TERTIARY)));
    lv_style_set_bg_opa(s, LV_OPA_60);
    lv_style_set_radius(s, LV_RADIUS_CIRCLE);
    lv_style_set_width(s, ui_dp(5));
    lv_style_set_pad_right(s, ui_dp(2));
    lv_style_set_pad_top(s, ui_dp(2));
    lv_style_set_pad_bottom(s, ui_dp(2));
    lv_style_set_border_width(s, 0);
    lv_style_set_shadow_width(s, 0);
}

/**
 * 建控件时按类别挂样式。父主题（LVGL 默认）已经跑过了，这里是在它之上覆盖。
 *
 * 注意不要在这里碰 `lv_obj_class` 本身：容器的外观由 DSL 和各处的 `.style` 决定，
 * 在这里给所有对象统一加底色会把窗口、壁纸、透明布局容器全部染上颜色。
 */
static void theme_apply_cb(lv_theme_t * th, lv_obj_t * obj)
{
    LV_UNUSED(th);

    /* 滚动条是每个可滚动对象都有的一个 part，所以对所有对象都挂 */
    lv_obj_add_style(obj, &styles[DESK_STYLE_W_SCROLLBAR], LV_PART_SCROLLBAR);

#if LV_USE_BUTTON
    if(lv_obj_check_type(obj, &lv_button_class)) {
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_BUTTON], 0);
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_BUTTON_PRESSED], LV_STATE_PRESSED);
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_BUTTON_DISABLED], LV_STATE_DISABLED);
        return;
    }
#endif
#if LV_USE_SWITCH
    if(lv_obj_check_type(obj, &lv_switch_class)) {
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_TRACK], 0);
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_INDICATOR], LV_PART_INDICATOR | LV_STATE_CHECKED);
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_KNOB], LV_PART_KNOB);
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_BUTTON_DISABLED], LV_STATE_DISABLED);
        return;
    }
#endif
#if LV_USE_SLIDER
    if(lv_obj_check_type(obj, &lv_slider_class)) {
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_TRACK], 0);
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_INDICATOR], LV_PART_INDICATOR);
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_KNOB], LV_PART_KNOB);
        return;
    }
#endif
#if LV_USE_BAR
    if(lv_obj_check_type(obj, &lv_bar_class)) {
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_TRACK], 0);
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_INDICATOR], LV_PART_INDICATOR);
        return;
    }
#endif
#if LV_USE_ROLLER
    if(lv_obj_check_type(obj, &lv_roller_class)) {
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_FIELD], 0);
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_ROLLER_SEL], LV_PART_SELECTED);
        return;
    }
#endif
#if LV_USE_TEXTAREA
    if(lv_obj_check_type(obj, &lv_textarea_class)) {
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_FIELD], 0);
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_FIELD_FOCUSED], LV_STATE_FOCUSED);
        return;
    }
#endif
#if LV_USE_DROPDOWN
    if(lv_obj_check_type(obj, &lv_dropdown_class)) {
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_FIELD], 0);
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_FIELD_FOCUSED], LV_STATE_FOCUSED);
        return;
    }
#endif
#if LV_USE_CHECKBOX
    if(lv_obj_check_type(obj, &lv_checkbox_class)) {
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_FIELD], LV_PART_INDICATOR);
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_INDICATOR], LV_PART_INDICATOR | LV_STATE_CHECKED);
        return;
    }
#endif
#if LV_USE_SPINNER
    if(lv_obj_check_type(obj, &lv_spinner_class)) {
        lv_obj_add_style(obj, &styles[DESK_STYLE_W_INDICATOR], LV_PART_INDICATOR);
        return;
    }
#endif
}

static void install_theme(void)
{
    lv_display_t * disp = lv_display_get_default();
    if(disp == NULL || desk_lv_theme) return;

    lv_theme_t * base = lv_display_get_theme(disp);
    if(base == NULL) return;

    desk_lv_theme = lv_theme_create();
    if(desk_lv_theme == NULL) return;

    /* 父主题保留 LVGL 默认主题：没被上面照顾到的控件仍有合理外观，
     * 不会因为漏了一类就变成没有任何样式的裸对象 */
    lv_theme_copy(desk_lv_theme, base);
    lv_theme_set_parent(desk_lv_theme, base);
    lv_theme_set_apply_cb(desk_lv_theme, theme_apply_cb);
    lv_display_set_theme(disp, desk_lv_theme);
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
