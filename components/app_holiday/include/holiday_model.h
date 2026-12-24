// SPDX-License-Identifier: Apache-2.0
/* Pure holiday logic (no ESP-IDF calls; host-tested in test/).
 *
 * Holidays come from one of two sources:
 *   - Nager.Date JSON (date.nager.at), with per-state/province entries;
 *   - a Google public-holiday calendar (iCalendar), for countries and regions Nager.Date
 *     does not cover. Only events marked "Public holiday" are kept.
 * Weekends are never holidays here; a holiday that falls on a weekend is
 * still counted down to. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HC_NAME_MAX 64
#define HC_MAX_HOLIDAYS 512 /* Google calendars span about three years */

typedef struct {
    int16_t year;
    uint8_t month; /* 1..12 */
    uint8_t day;   /* 1..31 */
    char name[HC_NAME_MAX];
} hc_holiday_t;

typedef struct {
    hc_holiday_t items[HC_MAX_HOLIDAYS];
    int count;
} hc_list_t;

typedef enum {
    HC_THEME_CONFETTI, /* default: colourful confetti */
    HC_THEME_SNOW,     /* Christmas */
    HC_THEME_FIREWORKS,/* New Year, national days */
    HC_THEME_LANTERNS, /* Lunar New Year, Mid-Autumn */
    HC_THEME_LEAVES,   /* Thanksgiving, harvest */
    HC_THEME_EGGS,     /* Easter */
    HC_THEME_LAMPS,    /* Diwali and other festivals of light */
    HC_THEME_COLORS,   /* Holi */
    HC_THEME_CRESCENT, /* Eid, Islamic New Year */
    HC_THEME_STARS,    /* days of remembrance */
    HC_THEME_HEARTS,   /* Valentine's, Mother's/Father's Day */
    HC_THEME_COUNT
} hc_theme_t;

/* Append the Nager.Date PublicHolidays JSON in json to list. region is an
 * ISO 3166-2 code ("US-NJ") or "" for national holidays only: entries limited
 * to other regions are skipped. Only "Public" holidays are kept unless the
 * response has none. Returns the number added, or -1 if json is not an array. */
int hc_parse_nager(const char *json, const char *region, hc_list_t *list);

/* Append the "Public holiday" events of a Google holiday calendar (.ics text)
 * to list. Events limited to some states are kept only if region (a state or
 * province name, "Sabah") is one of them. Returns the number added, or -1 if
 * text is not a calendar. */
int hc_parse_ics(const char *ics, const char *region, hc_list_t *list);

/* Sort by date and merge entries that share a date ("A & B" when it fits). */
void hc_normalize(hc_list_t *list);

/* Index of the first holiday on or after the date, or -1. */
int hc_next(const hc_list_t *list, int year, int month, int day);

/* Google holiday-calendar id for a country or region code ("en.indian"), or NULL. */
const char *hc_google_calendar(const char *country);

hc_theme_t hc_theme_for(const char *name);

/* Greeting for the day itself, e.g. "Merry Christmas!". Writes to out. */
void hc_greeting(const char *name, char *out, size_t out_len);

typedef enum {
    HC_SHOW_DAYS,    /* value = days, sub_h/sub_m = hours, minutes */
    HC_SHOW_HOURS,   /* under 24 hours: value = hours */
    HC_SHOW_MINUTES, /* under 1 hour: value = minutes */
    HC_SHOW_TODAY,   /* the holiday is today */
} hc_show_t;

typedef struct {
    hc_show_t show;
    int value;
    int sub_h;
    int sub_m;
} hc_countdown_t;

/* Countdown for seconds_left until the holiday starts (local midnight).
 * seconds_left <= 0 means the day has arrived. Minutes round up, so the
 * display never shows 0 before the day starts. */
hc_countdown_t hc_countdown(int64_t seconds_left);

#ifdef __cplusplus
}
#endif
