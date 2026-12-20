// SPDX-License-Identifier: Apache-2.0
/* Countdown screen. Layout (480 x 480, round corners):
 *   place                      "New Jersey, US"
 *   holiday name               "Christmas Day"
 *   date                       "Friday, December 25"
 *   big number + unit          "6"  DAYS
 *   remainder                  "14 h 32 m"
 *   footer                     hints / next holiday on the day itself
 * A 1 s timer recomputes the countdown; labels change only when their text
 * does. Animations live in ui_anim.c. */
#include "app_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bsp/esp_mosaico.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "ui_priv.h"

static const char *TAG = "app_ui";

#define UPCOMING_MAX 24
#define BROWSE_MAX 6
#define BROWSE_MS (20 * 1000)
#define PREVIEW_MS (10 * 1000)
#define TEXT_W 400
#define DISPLAY_TASK_STACK (16 * 1024)
#define VALID_EPOCH 1700000000
#define COLOR_TEXT 0xf8fafc
#define COLOR_MUTED 0x94a3b8

extern const uint8_t k_ttf_bold_start[] asm("_binary_DejaVuSans_Bold_ttf_start");
extern const uint8_t k_ttf_bold_end[] asm("_binary_DejaVuSans_Bold_ttf_end");
extern const uint8_t k_ttf_reg_start[] asm("_binary_DejaVuSans_ttf_start");
extern const uint8_t k_ttf_reg_end[] asm("_binary_DejaVuSans_ttf_end");

static const char *const k_wday[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char *const k_month[] = {"January", "February", "March", "April", "May", "June", "July",
                                      "August", "September", "October", "November", "December"
                                     };

/* Single owner: everything below is only touched with the display lock held. */
static struct {
    struct {
        lv_font_t *huge, *greet, *name, *unit, *small, *sym, *sym_small;
    } f;
    lv_obj_t *scr, *place, *col, *top, *name, *date, *number, *unit, *rest, *footer, *message;
    hc_holiday_t up[UPCOMING_MAX];
    int up_count;
    hc_status_t status;
    char place_text[64];
    char country[3];
    int browse;            /* 0 = next holiday; tap shows the following ones */
    int64_t browse_until;  /* ms */
    int64_t preview_until; /* ms: long-press greeting preview */
    hc_theme_t theme;
    bool themed;
} s_ui;

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static lv_font_t *mk_font(bool bold, int size, size_t cache)
{
    const uint8_t *start = bold ? k_ttf_bold_start : k_ttf_reg_start;
    const uint8_t *end = bold ? k_ttf_bold_end : k_ttf_reg_end;
    lv_font_t *f = lv_tiny_ttf_create_data_ex(start, (size_t)(end - start), size,
                                              LV_FONT_KERNING_NORMAL, cache);
    if (!f) {
        ESP_LOGE(TAG, "Font creation failed (%d px)", size);
    }
    return f;
}

static lv_obj_t *mk_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, "");
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    return l;
}

/* Change text, visibility only when needed (avoids redraws every second). */
static void set_text(lv_obj_t *l, const char *text)
{
    const char *cur = lv_label_get_text(l);
    if (!cur || strcmp(cur, text) != 0) {
        lv_label_set_text(l, text);
    }
    bool hide = !text[0];
    if (lv_obj_has_flag(l, LV_OBJ_FLAG_HIDDEN) != hide) {
        if (hide) {
            lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void set_font(lv_obj_t *l, const lv_font_t *font)
{
    if (lv_obj_get_style_text_font(l, LV_PART_MAIN) != font) {
        lv_obj_set_style_text_font(l, font, 0);
    }
}

static void set_color(lv_obj_t *l, uint32_t color)
{
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
}

static void apply_theme(hc_theme_t theme, bool celebrate)
{
    if (!s_ui.themed || s_ui.theme != theme) {
        s_ui.theme = theme;
        s_ui.themed = true;
        lv_obj_set_style_bg_color(s_ui.scr, lv_color_hex(ui_theme_bg(theme)), 0);
        set_color(s_ui.unit, ui_theme_accent(theme));
        set_color(s_ui.top, ui_theme_accent(theme));
    }
    ui_anim_set(theme, celebrate);
}

static time_t local_midnight(int year, int month, int day)
{
    struct tm t = {.tm_year = year - 1900, .tm_mon = month - 1, .tm_mday = day, .tm_isdst = -1};
    return mktime(&t);
}

static void format_date(const hc_holiday_t *h, char *out, size_t len)
{
    struct tm t = {.tm_year = h->year - 1900, .tm_mon = h->month - 1, .tm_mday = h->day,
                   .tm_hour = 12, .tm_isdst = -1
                  };
    mktime(&t); /* fills tm_wday */
    snprintf(out, len, "%s, %s %d", k_wday[t.tm_wday % 7], k_month[(h->month - 1) % 12], h->day);
}

static void show_message(const char *msg)
{
    lv_obj_add_flag(s_ui.col, LV_OBJ_FLAG_HIDDEN);
    set_text(s_ui.message, msg);
    set_text(s_ui.footer, "");
}

static const char *status_text(void)
{
    static char buf[96];
    switch (s_ui.status) {
    case HC_STATUS_WAIT_WIFI:
        return "Waiting for Wi-Fi\n\nSet it up in Vibe Mode\nif this stays";
    case HC_STATUS_LOCATING:
        return "Finding your region...";
    case HC_STATUS_NO_LOCATION:
        return "Can't find your region\n\nTrying again soon";
    case HC_STATUS_NO_DATA:
        snprintf(buf, sizeof(buf), "No public holiday\ncalendar for %s", s_ui.place_text[0] ? s_ui.place_text : "here");
        return buf;
    case HC_STATUS_NET_ERROR:
        return "Can't reach the\nholiday calendar\n\nTrying again soon";
    default:
        return "Loading holidays...";
    }
}

/* Index of the first upcoming holiday (today included), or -1. */
static int first_upcoming(const struct tm *today)
{
    int key = (today->tm_year + 1900) * 10000 + (today->tm_mon + 1) * 100 + today->tm_mday;
    for (int i = 0; i < s_ui.up_count; i++) {
        const hc_holiday_t *h = &s_ui.up[i];
        if (h->year * 10000 + h->month * 100 + h->day >= key) {
            return i;
        }
    }
    return -1;
}

static void render(void)
{
    time_t now = time(NULL);
    if (s_ui.up_count == 0) {
        apply_theme(HC_THEME_STARS, false);
        show_message(status_text());
        return;
    }
    if (now < VALID_EPOCH) {
        apply_theme(HC_THEME_STARS, false);
        show_message("Setting the clock...");
        return;
    }
    struct tm today;
    localtime_r(&now, &today);
    int first = first_upcoming(&today);
    if (first < 0) {
        apply_theme(HC_THEME_STARS, false);
        show_message("Loading holidays...");
        return;
    }
    int64_t ms = now_ms();
    if (s_ui.browse && ms > s_ui.browse_until) {
        s_ui.browse = 0;
    }
    int avail = s_ui.up_count - first;
    if (s_ui.browse >= avail || s_ui.browse >= BROWSE_MAX) {
        s_ui.browse = 0;
    }
    const hc_holiday_t *h = &s_ui.up[first + s_ui.browse];
    hc_countdown_t cd = hc_countdown((int64_t)(local_midnight(h->year, h->month, h->day) - now));
    bool preview = ms < s_ui.preview_until;
    bool today_mode = cd.show == HC_SHOW_TODAY || preview;

    char date[48], num[16], rest[40], footer[96], top[48];
    format_date(h, date, sizeof(date));
    hc_theme_t theme = hc_theme_for(h->name);
    apply_theme(theme, today_mode);

    lv_obj_remove_flag(s_ui.col, LV_OBJ_FLAG_HIDDEN);
    set_text(s_ui.message, "");
    set_text(s_ui.place, s_ui.place_text);

    if (today_mode) {
        char greet[96];
        hc_greeting(h->name, greet, sizeof(greet));
        set_text(s_ui.top, preview ? "PREVIEW" : "TODAY");
        set_text(s_ui.name, "");
        set_font(s_ui.number, s_ui.f.greet);
        set_text(s_ui.number, greet);
        /* Show the holiday's name too when the greeting does not include it. */
        set_text(s_ui.unit, "");
        set_text(s_ui.rest, strstr(greet, h->name) ? "" : h->name);
        set_text(s_ui.date, date);
        footer[0] = '\0';
        if (first + s_ui.browse + 1 < s_ui.up_count && !preview) {
            const hc_holiday_t *n = &s_ui.up[first + s_ui.browse + 1];
            hc_countdown_t nc = hc_countdown((int64_t)(local_midnight(n->year, n->month, n->day) - now));
            if (nc.show == HC_SHOW_DAYS) {
                snprintf(footer, sizeof(footer), "Next: %.60s in %d day%s", n->name, nc.value,
                         nc.value == 1 ? "" : "s");
            }
        }
        set_text(s_ui.footer, footer);
        return;
    }

    set_font(s_ui.number, s_ui.f.huge);
    snprintf(top, sizeof(top), s_ui.browse ? "LATER" : "NEXT HOLIDAY");
    set_text(s_ui.top, top);
    set_text(s_ui.name, h->name);
    set_text(s_ui.date, date);
    snprintf(num, sizeof(num), "%d", cd.value);
    set_text(s_ui.number, num);
    const char *unit = cd.show == HC_SHOW_DAYS    ? (cd.value == 1 ? "DAY" : "DAYS")
                       : cd.show == HC_SHOW_HOURS ? (cd.value == 1 ? "HOUR" : "HOURS")
                       : (cd.value == 1 ? "MINUTE" : "MINUTES");
    set_text(s_ui.unit, unit);
    if (cd.show == HC_SHOW_DAYS) {
        snprintf(rest, sizeof(rest), "%d h  %02d m", cd.sub_h, cd.sub_m);
    } else {
        rest[0] = '\0';
    }
    set_text(s_ui.rest, rest);
    if (s_ui.browse) {
        snprintf(footer, sizeof(footer), "%d of %d  \xC2\xB7  tap for more", s_ui.browse + 1,
                 avail < BROWSE_MAX ? avail : BROWSE_MAX);
    } else {
        footer[0] = '\0';
    }
    set_text(s_ui.footer, footer);
}

static void on_tick(lv_timer_t *t)
{
    (void)t;
    render();
}

static void on_click(lv_event_t *e)
{
    (void)e;
    s_ui.preview_until = 0;
    s_ui.browse++;
    s_ui.browse_until = now_ms() + BROWSE_MS;
    render();
}

static void on_long_press(lv_event_t *e)
{
    (void)e;
    s_ui.preview_until = now_ms() + PREVIEW_MS;
    render();
}

static bool create_fonts(void)
{
    s_ui.f.huge = mk_font(true, 150, 16);
    s_ui.f.greet = mk_font(true, 46, 64);
    s_ui.f.name = mk_font(true, 34, 64);
    s_ui.f.unit = mk_font(true, 26, 32);
    s_ui.f.small = mk_font(false, 21, 96);
    s_ui.f.sym = mk_font(false, 30, 8);
    s_ui.f.sym_small = mk_font(false, 20, 8);
    return s_ui.f.huge && s_ui.f.greet && s_ui.f.name && s_ui.f.unit && s_ui.f.small && s_ui.f.sym &&
           s_ui.f.sym_small;
}

static void build_ui(void)
{
    lv_obj_t *scr = lv_screen_active();
    s_ui.scr = scr;
    lv_obj_set_style_bg_color(scr, lv_color_hex(ui_theme_bg(HC_THEME_STARS)), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    s_ui.place = mk_label(scr, s_ui.f.small, COLOR_MUTED);
    lv_obj_align(s_ui.place, LV_ALIGN_TOP_MID, 0, 34);

    /* Centred column; hidden children take no space. */
    s_ui.col = lv_obj_create(scr);
    lv_obj_remove_style_all(s_ui.col);
    lv_obj_set_size(s_ui.col, TEXT_W, LV_SIZE_CONTENT);
    lv_obj_align(s_ui.col, LV_ALIGN_CENTER, 0, 6);
    lv_obj_set_flex_flow(s_ui.col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_ui.col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(s_ui.col, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    s_ui.top = mk_label(s_ui.col, s_ui.f.small, COLOR_MUTED);
    lv_obj_set_style_text_letter_space(s_ui.top, 3, 0);
    s_ui.name = mk_label(s_ui.col, s_ui.f.name, COLOR_TEXT);
    s_ui.date = mk_label(s_ui.col, s_ui.f.small, COLOR_MUTED);
    s_ui.number = mk_label(s_ui.col, s_ui.f.huge, COLOR_TEXT);
    s_ui.unit = mk_label(s_ui.col, s_ui.f.unit, COLOR_MUTED);
    lv_obj_set_style_text_letter_space(s_ui.unit, 6, 0);
    s_ui.rest = mk_label(s_ui.col, s_ui.f.unit, COLOR_TEXT);
    lv_obj_t *wrap[] = {s_ui.name, s_ui.number, s_ui.rest};
    for (size_t i = 0; i < sizeof(wrap) / sizeof(wrap[0]); i++) {
        lv_obj_set_width(wrap[i], TEXT_W);
        lv_label_set_long_mode(wrap[i], LV_LABEL_LONG_MODE_WRAP);
    }
    lv_obj_set_style_pad_top(s_ui.date, 4, 0);
    lv_obj_set_style_pad_top(s_ui.number, 2, 0);
    lv_obj_set_style_pad_bottom(s_ui.unit, 8, 0);

    s_ui.footer = mk_label(scr, s_ui.f.small, COLOR_MUTED);
    lv_obj_set_width(s_ui.footer, 360);
    lv_label_set_long_mode(s_ui.footer, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_align(s_ui.footer, LV_ALIGN_BOTTOM_MID, 0, -34);

    s_ui.message = mk_label(scr, s_ui.f.name, COLOR_TEXT);
    lv_obj_set_width(s_ui.message, TEXT_W);
    lv_label_set_long_mode(s_ui.message, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_center(s_ui.message);

    ui_anim_init(scr, s_ui.f.sym, s_ui.f.sym_small);

    lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(scr, on_click, LV_EVENT_SHORT_CLICKED, NULL);
    lv_obj_add_event_cb(scr, on_long_press, LV_EVENT_LONG_PRESSED, NULL);
    lv_timer_create(on_tick, 1000, NULL);
    render();
}

esp_err_t app_ui_start(void)
{
    s_ui.status = HC_STATUS_WAIT_WIFI;
    /* Larger LVGL task stack than the adapter default: Tiny TTF rasterises
     * glyphs inside LVGL timers. */
    bsp_display_config_t disp_cfg = BSP_DISPLAY_DEFAULT_CONFIG();
    disp_cfg.task_stack_size = DISPLAY_TASK_STACK;
    if (!bsp_display_start_with_config(&disp_cfg)) {
        return ESP_FAIL;
    }
    if (!bsp_display_lock(-1)) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = ESP_OK;
    if (create_fonts()) {
        build_ui();
    } else {
        err = ESP_ERR_NO_MEM;
    }
    bsp_display_unlock();
    return err;
}

void app_ui_set_status(hc_status_t status)
{
    if (!bsp_display_lock(-1)) {
        return;
    }
    if (s_ui.status != status) {
        s_ui.status = status;
        if (s_ui.scr) {
            render();
        }
    }
    bsp_display_unlock();
}

void app_ui_set_location(const hc_location_t *loc)
{
    if (!bsp_display_lock(-1)) {
        return;
    }
    strlcpy(s_ui.place_text, loc->place, sizeof(s_ui.place_text));
    strlcpy(s_ui.country, loc->country, sizeof(s_ui.country));
    if (loc->tz_posix[0]) {
        /* Only the LVGL task reads local time, and it runs under this lock. */
        setenv("TZ", loc->tz_posix, 1);
        tzset();
    }
    if (s_ui.scr) {
        render();
    }
    bsp_display_unlock();
}

void app_ui_set_holidays(const hc_list_t *list)
{
    if (!bsp_display_lock(-1)) {
        return;
    }
    /* Keep from yesterday (UTC) on: the local date may lag UTC by a day. */
    time_t t = time(NULL) - 24 * 3600;
    struct tm g;
    gmtime_r(&t, &g);
    int first = hc_next(list, g.tm_year + 1900, g.tm_mon + 1, g.tm_mday);
    int n = 0;
    for (int i = first; i >= 0 && i < list->count && n < UPCOMING_MAX; i++) {
        s_ui.up[n++] = list->items[i];
    }
    s_ui.up_count = n;
    if (s_ui.scr) {
        render();
    }
    bsp_display_unlock();
}
