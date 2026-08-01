/**
 * @file desktop_vm.c
 */

/*********************
 *      INCLUDES
 *********************/

#include "desktop_vm.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

/*********************
 *      DEFINES
 *********************/

/* Open-Meteo：免费、无需 API key。current 里直接给当前温度/风速/天气码 */
#define WEATHER_URL \
    "https://api.open-meteo.com/v1/forecast" \
    "?latitude=31.2304&longitude=121.4737" \
    "&current=temperature_2m,wind_speed_10m,weather_code&timezone=Asia%2FShanghai"

/* Stooq：免费、无需 key，直接返回 CSV，比 JSON 更省解析 */
#define MARKET_URL_FMT "https://stooq.com/q/l/?s=%s&f=sd2t2ohlcv&h&e=csv"

/**********************
 *      TYPEDEFS
 **********************/

typedef struct {
    const char * symbol;      /**< 请求用的代码 */
    const char * label;       /**< 界面显示名 */
    char         price[16];
    int32_t      change;      /**< 涨跌百分比 x100 */
    bool         loaded;
} ticker_t;

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void weather_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void market_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void compute_open_count(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud);
static void compute_weather_summary(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud);
static void compute_temp_str(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud);
static const char * weather_code_text(int32_t code);

/**********************
 *  GLOBAL VARIABLES
 **********************/

UI_SUBJECT_INT(desk_focused_app);
UI_SUBJECT_INT(desk_open_count);
UI_SUBJECT_INT(desk_dialog);

UI_SUBJECT_INT(desk_weather_state);
UI_SUBJECT_INT(desk_weather_temp);
UI_SUBJECT_INT(desk_weather_wind);
UI_SUBJECT_STRING(desk_weather_raw, UI_HTTP_MAX_BODY);
UI_SUBJECT_STRING(desk_weather_city, 40);
UI_SUBJECT_STRING(desk_weather_desc, 40);
UI_SUBJECT_STRING(desk_weather_temp_str, 16);
UI_SUBJECT_STRING(desk_weather_summary, 64);

UI_SUBJECT_INT(desk_market_state);
UI_SUBJECT_INT(desk_market_count);
UI_SUBJECT_STRING(desk_market_updated, 32);

UI_SUBJECT_STRING(desk_clock, 16);
UI_SUBJECT_STRING(desk_uptime, 40);
UI_SUBJECT_INT(desk_cpu_load);

UI_SUBJECT_INT(desk_dark_mode);
UI_SUBJECT_INT(desk_accent);
UI_SUBJECT_INT(desk_autorefresh);

/**********************
 *  STATIC VARIABLES
 **********************/

static ticker_t tickers[DESK_TICKER_MAX] = {
    { "aapl.us", "AAPL", "--", 0, false },
    { "msft.us", "MSFT", "--", 0, false },
    { "nvda.us", "NVDA", "--", 0, false },
    { "^spx",    "S&P",  "--", 0, false },
};

/* 每个标的一份独立的响应缓冲与状态 —— 它们是并发请求 */
static lv_subject_t ticker_raw[DESK_TICKER_MAX];
static char         ticker_buf[DESK_TICKER_MAX][512];
static char         ticker_prev[DESK_TICKER_MAX][512];

static lv_subject_t app_open[DESK_APP_MAX + 1];
static lv_subject_t app_focused[DESK_APP_MAX + 1];

static ui_computed_t open_count_computed;
static ui_computed_t weather_summary_computed;
static ui_computed_t weather_temp_computed;

static lv_observer_t * weather_obs;
static lv_observer_t * ticker_obs[DESK_TICKER_MAX];

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void desktop_vm_init(void)
{
    UI_SUBJECT_INT_INIT(desk_focused_app, DESK_APP_NONE);
    for(int32_t a = 0; a <= DESK_APP_MAX; a++) {
        lv_subject_init_int(&app_open[a], 0);
        lv_subject_init_int(&app_focused[a], 0);
    }
    UI_SUBJECT_INT_INIT(desk_open_count, 0);
    UI_SUBJECT_INT_INIT(desk_dialog, DESK_DLG_NONE);

    UI_SUBJECT_INT_INIT(desk_weather_state, UI_ASYNC_IDLE);
    UI_SUBJECT_INT_INIT(desk_weather_temp, 0);
    UI_SUBJECT_INT_INIT(desk_weather_wind, 0);
    UI_SUBJECT_STRING_INIT(desk_weather_raw, "");
    UI_SUBJECT_STRING_INIT(desk_weather_city, "Shanghai");
    UI_SUBJECT_STRING_INIT(desk_weather_desc, "--");
    UI_SUBJECT_STRING_INIT(desk_weather_temp_str, "--");
    UI_SUBJECT_STRING_INIT(desk_weather_summary, "--");

    UI_SUBJECT_INT_INIT(desk_market_state, UI_ASYNC_IDLE);
    UI_SUBJECT_INT_INIT(desk_market_count, 0);
    UI_SUBJECT_STRING_INIT(desk_market_updated, "never");

    UI_SUBJECT_STRING_INIT(desk_clock, "--:--:--");
    UI_SUBJECT_STRING_INIT(desk_uptime, "--");
    UI_SUBJECT_INT_INIT(desk_cpu_load, 0);

    UI_SUBJECT_INT_INIT(desk_dark_mode, 1);
    UI_SUBJECT_INT_INIT(desk_accent, 0);
    UI_SUBJECT_INT_INIT(desk_autorefresh, 1);

    for(uint32_t i = 0; i < DESK_TICKER_MAX; i++) {
        lv_subject_init_string(&ticker_raw[i], ticker_buf[i], ticker_prev[i], sizeof(ticker_buf[i]), "");
        tickers[i].loaded = false;
        lv_strlcpy(tickers[i].price, "--", sizeof(tickers[i].price));
        tickers[i].change = 0;
    }

    /* 计算属性：窗口数由四个布尔状态派生，界面不用自己数 */
    UI_COMPUTED(&open_count_computed, &desk_open_count, compute_open_count,
                &app_open[1], &app_open[2], &app_open[3], &app_open[4]);
    /* 温度是 x10 的定点数，LVGL 的 fmt 插不进小数点，所以派生一个字符串出来 */
    UI_COMPUTED(&weather_temp_computed, &desk_weather_temp_str, compute_temp_str, &desk_weather_temp);
    /* 天气摘要由温度和描述派生 */
    UI_COMPUTED(&weather_summary_computed, &desk_weather_summary, compute_weather_summary,
                &desk_weather_temp, &desk_weather_desc);

    /* 原始响应一到就地解析成结构化状态 —— 解析属于 ViewModel，不属于 View */
    weather_obs = lv_subject_add_observer(&desk_weather_raw, weather_observer_cb, NULL);
    for(uint32_t i = 0; i < DESK_TICKER_MAX; i++) {
        ticker_obs[i] = lv_subject_add_observer_with_target(&ticker_raw[i], market_observer_cb,
                                                            (void *)(uintptr_t)i, NULL);
    }
}

void desktop_vm_deinit(void)
{
    ui_computed_deinit(&open_count_computed);
    ui_computed_deinit(&weather_summary_computed);
    ui_computed_deinit(&weather_temp_computed);

    if(weather_obs) {
        lv_observer_remove(weather_obs);
        weather_obs = NULL;
    }
    for(uint32_t i = 0; i < DESK_TICKER_MAX; i++) {
        if(ticker_obs[i]) {
            lv_observer_remove(ticker_obs[i]);
            ticker_obs[i] = NULL;
        }
        lv_subject_deinit(&ticker_raw[i]);
    }

    lv_subject_deinit(&desk_focused_app);
    for(int32_t a = 0; a <= DESK_APP_MAX; a++) {
        lv_subject_deinit(&app_open[a]);
        lv_subject_deinit(&app_focused[a]);
    }
    lv_subject_deinit(&desk_open_count);
    lv_subject_deinit(&desk_dialog);
    lv_subject_deinit(&desk_weather_state);
    lv_subject_deinit(&desk_weather_temp);
    lv_subject_deinit(&desk_weather_wind);
    lv_subject_deinit(&desk_weather_raw);
    lv_subject_deinit(&desk_weather_city);
    lv_subject_deinit(&desk_weather_desc);
    lv_subject_deinit(&desk_weather_temp_str);
    lv_subject_deinit(&desk_weather_summary);
    lv_subject_deinit(&desk_market_state);
    lv_subject_deinit(&desk_market_count);
    lv_subject_deinit(&desk_market_updated);
    lv_subject_deinit(&desk_clock);
    lv_subject_deinit(&desk_uptime);
    lv_subject_deinit(&desk_cpu_load);
    lv_subject_deinit(&desk_dark_mode);
    lv_subject_deinit(&desk_accent);
    lv_subject_deinit(&desk_autorefresh);
}

/*--------------------------------
 * 窗口管理：整个窗口系统的状态就是一个位掩码
 *--------------------------------*/

lv_subject_t * desktop_vm_open_subject(desk_app_t app)
{
    return (app >= 1 && app <= DESK_APP_MAX) ? &app_open[app] : NULL;
}

lv_subject_t * desktop_vm_focus_subject(desk_app_t app)
{
    return (app >= 1 && app <= DESK_APP_MAX) ? &app_focused[app] : NULL;
}

bool desktop_vm_is_open(desk_app_t app)
{
    if(app < 1 || app > DESK_APP_MAX) return false;
    return lv_subject_get_int(&app_open[app]) != 0;
}

/** 把"谁是焦点"同步到每个应用的布尔状态，任务栏高亮直接绑它 */
static void set_focus(desk_app_t app)
{
    lv_subject_set_int(&desk_focused_app, app);
    for(int32_t a = 1; a <= DESK_APP_MAX; a++) {
        lv_subject_set_int(&app_focused[a], a == (int32_t)app ? 1 : 0);
    }
}

void desktop_vm_open(desk_app_t app)
{
    if(app < 1 || app > DESK_APP_MAX) return;
    lv_subject_set_int(&app_open[app], 1);
    set_focus(app);
    ui_modal_close(&desk_dialog);              /* 从启动器打开时顺手关掉它 */
}

void desktop_vm_close(desk_app_t app)
{
    if(app < 1 || app > DESK_APP_MAX) return;

    lv_subject_set_int(&app_open[app], 0);

    if(lv_subject_get_int(&desk_focused_app) == (int32_t)app) {
        set_focus(desktop_vm_open_at(0));    /* 焦点让给还开着的第一个窗口 */
    }
}

void desktop_vm_toggle(desk_app_t app)
{
    if(desktop_vm_is_open(app)) {
        /* 已打开但没聚焦 -> 先聚焦；已聚焦 -> 关掉 */
        if(lv_subject_get_int(&desk_focused_app) != (int32_t)app) set_focus(app);
        else desktop_vm_close(app);
    }
    else {
        desktop_vm_open(app);
    }
}

void desktop_vm_close_all(void)
{
    for(int32_t a = 1; a <= DESK_APP_MAX; a++) lv_subject_set_int(&app_open[a], 0);
    set_focus(DESK_APP_NONE);
    ui_modal_close(&desk_dialog);
}

desk_app_t desktop_vm_open_at(uint32_t index)
{
    uint32_t seen = 0;
    for(int32_t app = 1; app <= DESK_APP_MAX; app++) {
        if(lv_subject_get_int(&app_open[app])) {
            if(seen == index) return (desk_app_t)app;
            seen++;
        }
    }
    return DESK_APP_NONE;
}

const char * desktop_vm_app_name(desk_app_t app)
{
    switch(app) {
        case DESK_APP_WEATHER:
            return "Weather";
        case DESK_APP_MARKETS:
            return "Markets";
        case DESK_APP_SYSTEM:
            return "System";
        case DESK_APP_SETTINGS:
            return "Settings";
        default:
            return "";
    }
}

const char * desktop_vm_app_icon(desk_app_t app)
{
    switch(app) {
        case DESK_APP_WEATHER:
            return LV_SYMBOL_DOWNLOAD;
        case DESK_APP_MARKETS:
            return LV_SYMBOL_LIST;
        case DESK_APP_SYSTEM:
            return LV_SYMBOL_SETTINGS;
        case DESK_APP_SETTINGS:
            return LV_SYMBOL_EDIT;
        default:
            return LV_SYMBOL_DUMMY;
    }
}

/*--------------------------------
 * 数据命令
 *--------------------------------*/

void desktop_vm_refresh_weather(void)
{
    ui_http_get(WEATHER_URL, &desk_weather_raw, &desk_weather_state);
}

void desktop_vm_refresh_markets(void)
{
    lv_subject_set_int(&desk_market_state, UI_ASYNC_LOADING);
    for(uint32_t i = 0; i < DESK_TICKER_MAX; i++) {
        char url[192];
        lv_snprintf(url, sizeof(url), MARKET_URL_FMT, tickers[i].symbol);
        /* 四个请求并发跑，各自写各自的状态 */
        ui_http_get(url, &ticker_raw[i], NULL);
    }
}

void desktop_vm_refresh_all(void)
{
    desktop_vm_refresh_weather();
    desktop_vm_refresh_markets();
}

const char * desktop_vm_ticker_name(uint32_t index)
{
    return index < DESK_TICKER_MAX ? tickers[index].label : "";
}

const char * desktop_vm_ticker_price(uint32_t index)
{
    return index < DESK_TICKER_MAX ? tickers[index].price : "";
}

int32_t desktop_vm_ticker_change(uint32_t index)
{
    return index < DESK_TICKER_MAX ? tickers[index].change : 0;
}

void desktop_vm_tick(void)
{
    time_t now = time(NULL);
    struct tm tm_buf;
    struct tm * t = localtime_r(&now, &tm_buf);
    if(t) lv_subject_snprintf(&desk_clock, "%02d:%02d:%02d", t->tm_hour, t->tm_min, t->tm_sec);

    /* 用一个随时间变化的假负载代替真实采样，避免示例依赖 /proc */
    int32_t load = (int32_t)((now * 7) % 60) + 20;
    lv_subject_set_int(&desk_cpu_load, load);
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

/** 原始 JSON 一到就解析：解析是 ViewModel 的职责，View 只看结构化状态 */
static void weather_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    LV_UNUSED(observer);

    const char * body = lv_subject_get_string(subject);
    if(body == NULL || body[0] == '\0') return;

    int32_t temp_x10 = 0;
    int32_t wind_x10 = 0;
    int32_t code = 0;

    if(ui_json_get_fixed(body, "current.temperature_2m", 10, &temp_x10)) {
        lv_subject_set_int(&desk_weather_temp, temp_x10);
    }
    if(ui_json_get_fixed(body, "current.wind_speed_10m", 10, &wind_x10)) {
        lv_subject_set_int(&desk_weather_wind, wind_x10);
    }
    if(ui_json_get_int(body, "current.weather_code", &code)) {
        lv_subject_copy_string(&desk_weather_desc, weather_code_text(code));
    }

    char tz[40];
    if(ui_json_get_string(body, "timezone", tz, sizeof(tz))) {
        /* "Asia/Shanghai" -> "Shanghai" */
        const char * slash = strrchr(tz, '/');
        lv_subject_copy_string(&desk_weather_city, slash ? slash + 1 : tz);
    }
}

/** Stooq CSV: Symbol,Date,Time,Open,High,Low,Close,Volume */
static void market_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    uint32_t index = (uint32_t)(uintptr_t)lv_observer_get_target(observer);
    if(index >= DESK_TICKER_MAX) return;

    const char * csv = lv_subject_get_string(subject);
    if(csv == NULL || csv[0] == '\0') return;

    int32_t open_x100  = 0;
    int32_t close_x100 = 0;
    bool ok = ui_csv_get_fixed(csv, 1, 3, 100, &open_x100) &&
              ui_csv_get_fixed(csv, 1, 6, 100, &close_x100);
    if(!ok) return;

    lv_snprintf(tickers[index].price, sizeof(tickers[index].price), "%d.%02d",
                close_x100 / 100, (close_x100 < 0 ? -close_x100 : close_x100) % 100);

    tickers[index].change = (open_x100 != 0)
                            ? (int32_t)(((int64_t)(close_x100 - open_x100) * 10000) / open_x100)
                            : 0;
    tickers[index].loaded = true;

    char date[16];
    char clock[16];
    if(ui_csv_get(csv, 1, 1, date, sizeof(date)) && ui_csv_get(csv, 1, 2, clock, sizeof(clock))) {
        lv_subject_snprintf(&desk_market_updated, "%s %s", date, clock);
    }

    /* 数量变了列表才重建；这里每到一条就 +1 */
    uint32_t loaded = 0;
    for(uint32_t i = 0; i < DESK_TICKER_MAX; i++) {
        if(tickers[i].loaded) loaded++;
    }
    lv_subject_set_int(&desk_market_count, (int32_t)loaded);
    if(loaded > 0) lv_subject_set_int(&desk_market_state, UI_ASYNC_OK);
}

static void compute_open_count(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud)
{
    LV_UNUSED(ud);

    int32_t n = 0;
    for(uint32_t i = 0; i < cnt; i++) {
        if(ui_src_int(src, i)) n++;
    }
    lv_subject_set_int(out, n);
}

static void compute_temp_str(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud)
{
    LV_UNUSED(cnt);
    LV_UNUSED(ud);

    int32_t t = ui_src_int(src, 0);
    int32_t a = t < 0 ? -t : t;
    lv_subject_snprintf(out, "%s%d.%d", t < 0 ? "-" : "", a / 10, a % 10);
}

static void compute_weather_summary(lv_subject_t * out, lv_subject_t ** src, uint32_t cnt, void * ud)
{
    LV_UNUSED(cnt);
    LV_UNUSED(ud);

    int32_t t = ui_src_int(src, 0);
    const char * desc = ui_src_string(src, 1);

    int32_t a = t < 0 ? -t : t;
    lv_subject_snprintf(out, "%s%d.%d C  %s", t < 0 ? "-" : "", a / 10, a % 10, desc ? desc : "--");
}

/** WMO weather code -> 人话。只列常见的几档 */
static const char * weather_code_text(int32_t code)
{
    switch(code) {
        case 0:
            return "Clear";
        case 1:
        case 2:
            return "Partly cloudy";
        case 3:
            return "Overcast";
        case 45:
        case 48:
            return "Fog";
        case 51:
        case 53:
        case 55:
            return "Drizzle";
        case 61:
        case 63:
        case 65:
            return "Rain";
        case 71:
        case 73:
        case 75:
            return "Snow";
        case 80:
        case 81:
        case 82:
            return "Showers";
        case 95:
        case 96:
        case 99:
            return "Thunderstorm";
        default:
            return "Unknown";
    }
}
