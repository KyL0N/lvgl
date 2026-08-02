/**
 * @file desk_calendar.c
 *
 * 注意：LVGL 内置字体不含中文字形，界面文案用 ASCII，中文只在注释里。
 */

/*********************
 *      INCLUDES
 *********************/

#include "desk_calendar.h"
#include "desk_datetime.h"
#include "desk_theme.h"

#if LV_USE_BUTTONMATRIX && LV_USE_OBSERVER

/*********************
 *      DEFINES
 *********************/

/** 星期名 + 6 行日期 */
#define CAL_ROWS_TOTAL (1 + DESK_CAL_ROWS)
/** 每格文字 + 行间的 "\n" + 结尾的 "" */
#define CAL_MAP_LEN    (CAL_ROWS_TOTAL * DESK_CAL_COLS + CAL_ROWS_TOTAL)
#define CAL_TEXT_CNT   (DESK_CAL_HEAD + DESK_CAL_CELLS)

/**********************
 *      TYPEDEFS
 **********************/

/**
 * 每个日历一份。**不能用 static**：同一个应用可以开两个窗口，
 * 那就是两个日历，各自的 map 必须互不干扰 —— 这是这个工程一以贯之的要求。
 */
typedef struct {
    char         text[CAL_TEXT_CNT][4];   /**< "Su" / "31" / " " */
    const char * map[CAL_MAP_LEN];
} cal_dsc_t;

/**********************
 *  STATIC PROTOTYPES
 **********************/

static void cal_rebuild(lv_obj_t * mx, cal_dsc_t * d);
static void cal_date_observer_cb(lv_observer_t * observer, lv_subject_t * subject);
static void cal_clicked_cb(lv_event_t * e);
static void cal_delete_cb(lv_event_t * e);

/**********************
 *  STATIC VARIABLES
 **********************/

static const char * weekday_names[DESK_CAL_COLS] = { "Su", "Mo", "Tu", "We", "Th", "Fr", "Sa" };

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

UI_WIDGET_CREATE(Calendar)
{
    lv_obj_t * mx = NULL;

    /* 尺寸不写死：`UI_WIDGET_RETURN` 会把调用点的公共属性套上来 */
    UI_BTNMATRIX(.ref = &mx, .pad = UI_ZERO, .on_click = cal_clicked_cb);

    if(mx == NULL) return NULL;

    cal_dsc_t * d = lv_malloc_zeroed(sizeof(cal_dsc_t));
    LV_ASSERT_MALLOC(d);
    if(d == NULL) UI_WIDGET_RETURN(mx);

    /* 描述符挂在删除事件上而不是 user_data：user_data 要留给使用者的 `.init` */
    lv_obj_add_event_cb(mx, cal_delete_cb, LV_EVENT_DELETE, d);

    /* 日历自己是透明的，格子的样子交给主题 */
    lv_obj_set_style_bg_opa(mx, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(mx, 0, 0);
    lv_obj_set_style_pad_all(mx, 0, 0);
    lv_obj_set_style_pad_row(mx, ui_dp(2), 0);
    lv_obj_set_style_pad_column(mx, ui_dp(2), 0);

    /* 格子的样子全部走主题的共享样式。用 desk_color() 设局部样式的话，
     * 那是建树那一刻的快照 —— 换成浅色外观就成了"白底上的浅灰字" */
    desk_style_add(mx, DESK_STYLE_W_CAL_CELL, LV_PART_ITEMS);
    desk_style_add(mx, DESK_STYLE_W_CAL_CELL_SEL, LV_PART_ITEMS | LV_STATE_CHECKED);
    desk_style_add(mx, DESK_STYLE_W_CAL_CELL_PRESSED, LV_PART_ITEMS | LV_STATE_PRESSED);

    cal_rebuild(mx, d);

    /* 年月日任一变化都重画。描述符走观察者的 user_data 传下去，
     * 于是每个日历只认自己那份 map —— 开两个窗口时互不干扰 */
    lv_subject_add_observer_obj(&desk_pick_year, cal_date_observer_cb, mx, d);
    lv_subject_add_observer_obj(&desk_pick_month, cal_date_observer_cb, mx, d);
    lv_subject_add_observer_obj(&desk_pick_day, cal_date_observer_cb, mx, d);

    UI_WIDGET_RETURN(mx);
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

/** 按当前年月把整张表重画一遍，并点亮选中的那天 */
static void cal_rebuild(lv_obj_t * mx, cal_dsc_t * d)
{
    if(mx == NULL || d == NULL) return;

    int32_t year  = lv_subject_get_int(&desk_pick_year);
    int32_t month = lv_subject_get_int(&desk_pick_month);
    int32_t lead  = desk_dt_lead_blanks(year, month);
    int32_t dim   = desk_dt_days_in_month(year, month);

    for(int32_t i = 0; i < DESK_CAL_HEAD; i++) {
        lv_strlcpy(d->text[i], weekday_names[i], sizeof(d->text[i]));
    }
    for(int32_t i = 0; i < DESK_CAL_CELLS; i++) {
        int32_t day = i - lead + 1;
        if(day >= 1 && day <= dim) lv_snprintf(d->text[DESK_CAL_HEAD + i], 4, "%d", (int)day);
        /* 空格而不是空串：LVGL 的 map 用空串当结束符，填 "" 会把表截断 */
        else lv_strlcpy(d->text[DESK_CAL_HEAD + i], " ", 4);
    }

    uint32_t k = 0;
    for(int32_t row = 0; row < CAL_ROWS_TOTAL; row++) {
        for(int32_t col = 0; col < DESK_CAL_COLS; col++) {
            d->map[k++] = d->text[row * DESK_CAL_COLS + col];
        }
        d->map[k++] = (row + 1 < CAL_ROWS_TOTAL) ? "\n" : "";
    }

    lv_buttonmatrix_set_map(mx, d->map);

    /* `set_map` **不会**清掉 ctrl 标志：按钮数没变时它直接返回，ctrl 数组原样留着。
     * 日历永远是 49 格，所以从来不会走到重新分配那条路 —— 上个月的高亮、
     * 上个月的空格隐藏位会全部留下来。必须自己先清一遍。 */
    lv_buttonmatrix_clear_button_ctrl_all(mx, LV_BUTTONMATRIX_CTRL_CHECKED |
                                          LV_BUTTONMATRIX_CTRL_HIDDEN |
                                          LV_BUTTONMATRIX_CTRL_DISABLED);

    for(int32_t i = 0; i < DESK_CAL_HEAD; i++) {
        lv_buttonmatrix_set_button_ctrl(mx, (uint32_t)i, LV_BUTTONMATRIX_CTRL_DISABLED);
    }
    for(int32_t i = 0; i < DESK_CAL_CELLS; i++) {
        int32_t day = i - lead + 1;
        if(day >= 1 && day <= dim) continue;
        lv_buttonmatrix_set_button_ctrl(mx, (uint32_t)(DESK_CAL_HEAD + i),
                                        LV_BUTTONMATRIX_CTRL_HIDDEN | LV_BUTTONMATRIX_CTRL_DISABLED);
    }

    /* 高亮直接由年月日算，不读 desk_pick_cell：那是个计算属性，
     * 此刻它有没有被重算过取决于订阅顺序，不该依赖 */
    int32_t cell = desk_dt_cell_of_day(year, month, lv_subject_get_int(&desk_pick_day));
    if(cell >= 0) lv_buttonmatrix_set_button_ctrl(mx, (uint32_t)cell, LV_BUTTONMATRIX_CTRL_CHECKED);
}

static void cal_date_observer_cb(lv_observer_t * observer, lv_subject_t * subject)
{
    LV_UNUSED(subject);
    cal_rebuild(lv_observer_get_target_obj(observer), lv_observer_get_user_data(observer));
}

static void cal_clicked_cb(lv_event_t * e)
{
    lv_obj_t * mx = lv_event_get_target_obj(e);
    if(mx == NULL) return;

    uint32_t cell = lv_buttonmatrix_get_selected_button(mx);
    if(cell == LV_BUTTONMATRIX_BUTTON_NONE) return;

    int32_t day = desk_dt_day_of_cell(lv_subject_get_int(&desk_pick_year),
                                      lv_subject_get_int(&desk_pick_month), (int32_t)cell);
    /* 点空格或星期名返回 0，命令自己会忽略掉 */
    desk_datetime_pick_day(day);
}

static void cal_delete_cb(lv_event_t * e)
{
    lv_free(lv_event_get_user_data(e));
}

#else /* 没有按钮矩阵或观察者时给个空实现，让上层照样能编译 */

UI_WIDGET_CREATE(Calendar)
{
    LV_UNUSED(ui_parent);
    LV_UNUSED(props);
    return NULL;
}

#endif
