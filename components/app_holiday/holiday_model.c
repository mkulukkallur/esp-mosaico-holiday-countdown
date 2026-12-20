// SPDX-License-Identifier: Apache-2.0
#include "holiday_model.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"

/* ---------- small helpers ---------- */

/* Case-insensitive match of needle at the start of a word in hay. A needle
 * ending in '$' must also end a word ("holi$" is not "holiday"). */
static bool contains_ci(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    bool whole = n && needle[n - 1] == '$';
    if (whole) {
        n--;
    }
    for (const char *start = hay; *hay; hay++) {
        if (hay > start && isalpha((unsigned char)hay[-1])) {
            continue;
        }
        size_t i = 0;
        while (i < n && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == n && (!whole || !isalpha((unsigned char)hay[n]))) {
            return true;
        }
    }
    return false;
}

static bool contains_any(const char *hay, const char *const *needles)
{
    for (; *needles; needles++) {
        if (contains_ci(hay, *needles)) {
            return true;
        }
    }
    return false;
}

/* Copy src into dst (HC_NAME_MAX), trimmed, without cutting a UTF-8 sequence. */
static void copy_name(char *dst, const char *src, size_t src_len)
{
    while (src_len && isspace((unsigned char)*src)) {
        src++;
        src_len--;
    }
    while (src_len && isspace((unsigned char)src[src_len - 1])) {
        src_len--;
    }
    if (src_len > HC_NAME_MAX - 1) {
        src_len = HC_NAME_MAX - 1;
        while (src_len && ((unsigned char)src[src_len] & 0xC0) == 0x80) {
            src_len--; /* do not end inside a multi-byte character */
        }
    }
    memcpy(dst, src, src_len);
    dst[src_len] = '\0';
}

static bool parse_ymd(const char *s, int *y, int *m, int *d, bool dashes)
{
    int n = dashes ? sscanf(s, "%4d-%2d-%2d", y, m, d) : sscanf(s, "%4d%2d%2d", y, m, d);
    return n == 3 && *y >= 1970 && *y < 2200 && *m >= 1 && *m <= 12 && *d >= 1 && *d <= 31;
}

static bool add(hc_list_t *list, int y, int m, int d, const char *name, size_t name_len)
{
    if (list->count >= HC_MAX_HOLIDAYS || !name_len) {
        return false;
    }
    hc_holiday_t *h = &list->items[list->count];
    h->year = (int16_t)y;
    h->month = (uint8_t)m;
    h->day = (uint8_t)d;
    copy_name(h->name, name, name_len);
    if (!h->name[0]) {
        return false;
    }
    list->count++;
    return true;
}

/* ---------- Nager.Date ---------- */

static bool has_type(const cJSON *item, const char *type)
{
    const cJSON *types = cJSON_GetObjectItemCaseSensitive(item, "types");
    const cJSON *t;
    cJSON_ArrayForEach(t, types) {
        if (cJSON_IsString(t) && strcmp(t->valuestring, type) == 0) {
            return true;
        }
    }
    return false;
}

static bool applies_to_region(const cJSON *item, const char *region)
{
    const cJSON *global = cJSON_GetObjectItemCaseSensitive(item, "global");
    const cJSON *counties = cJSON_GetObjectItemCaseSensitive(item, "counties");
    if (cJSON_IsTrue(global) || !cJSON_IsArray(counties) || cJSON_GetArraySize(counties) == 0) {
        return true;
    }
    if (!region || !region[0]) {
        return false;
    }
    const cJSON *c;
    cJSON_ArrayForEach(c, counties) {
        if (cJSON_IsString(c) && strcasecmp(c->valuestring, region) == 0) {
            return true;
        }
    }
    return false;
}

int hc_parse_nager(const char *json, const char *region, hc_list_t *list)
{
    cJSON *root = json ? cJSON_Parse(json) : NULL;
    if (!cJSON_IsArray(root)) {
        cJSON_Delete(root);
        return -1;
    }
    bool any_public = false;
    const cJSON *item;
    cJSON_ArrayForEach(item, root) {
        if (has_type(item, "Public")) {
            any_public = true;
            break;
        }
    }
    int added = 0;
    cJSON_ArrayForEach(item, root) {
        const cJSON *date = cJSON_GetObjectItemCaseSensitive(item, "date");
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(item, "name");
        int y, m, d;
        if (!cJSON_IsString(date) || !cJSON_IsString(name) ||
                !parse_ymd(date->valuestring, &y, &m, &d, true)) {
            continue;
        }
        if ((any_public && !has_type(item, "Public")) || !applies_to_region(item, region)) {
            continue;
        }
        if (add(list, y, m, d, name->valuestring, strlen(name->valuestring))) {
            added++;
        }
    }
    cJSON_Delete(root);
    return added;
}

/* ---------- iCalendar (Google holiday calendars) ---------- */

/* Value of property `prop` (e.g. "SUMMARY") inside [ev, end), unfolded into
 * out. Matches "PROP:" and "PROP;params:". Returns false if absent. */
static bool ics_prop(const char *ev, const char *end, const char *prop, char *out, size_t out_len)
{
    size_t plen = strlen(prop);
    for (const char *line = ev; line && line < end;) {
        const char *nl = memchr(line, '\n', (size_t)(end - line));
        const char *line_end = nl ? nl : end;
        if ((size_t)(line_end - line) > plen && strncmp(line, prop, plen) == 0 &&
                (line[plen] == ':' || line[plen] == ';')) {
            const char *v = memchr(line + plen, ':', (size_t)(line_end - line - plen));
            if (!v) {
                return false;
            }
            v++;
            size_t o = 0;
            /* Copy the value and any folded continuation lines (leading space). */
            for (;;) {
                for (const char *p = v; p < line_end && o + 1 < out_len; p++) {
                    if (*p == '\r') {
                        continue;
                    }
                    if (*p == '\\' && p + 1 < line_end) { /* unescape \, \; \\ \n */
                        p++;
                        out[o++] = *p == 'n' || *p == 'N' ? '\n' : *p;
                        continue;
                    }
                    out[o++] = *p;
                }
                if (!nl || nl + 1 >= end || (nl[1] != ' ' && nl[1] != '\t')) {
                    break;
                }
                v = nl + 2;
                nl = memchr(v, '\n', (size_t)(end - v));
                line_end = nl ? nl : end;
            }
            out[o] = '\0';
            return true;
        }
        line = nl ? nl + 1 : NULL;
    }
    return false;
}

/* "Public holiday" applies everywhere; "Public holiday in Sabah, Labuan" only
 * where region (a state or province name) is listed. */
static bool ics_public_here(const char *desc, const char *region)
{
    if (strncmp(desc, "Public holiday", 14) != 0) {
        return false;
    }
    const char *rest = desc + 14;
    if (strncmp(rest, " in ", 4) != 0) {
        return true;
    }
    if (!region || !region[0]) {
        return false;
    }
    char where[160];
    size_t n = strcspn(rest + 4, "\n");
    copy_name(where, rest + 4, n < sizeof(where) ? n : sizeof(where) - 1);
    return contains_ci(where, region);
}

int hc_parse_ics(const char *ics, const char *region, hc_list_t *list)
{
    if (!ics || !strstr(ics, "BEGIN:VCALENDAR")) {
        return -1;
    }
    int added = 0;
    char desc[200], summary[HC_NAME_MAX * 2], start[40];
    for (const char *ev = strstr(ics, "BEGIN:VEVENT"); ev; ev = strstr(ev, "BEGIN:VEVENT")) {
        const char *end = strstr(ev, "END:VEVENT");
        if (!end) {
            break;
        }
        int y, m, d;
        if (ics_prop(ev, end, "DESCRIPTION", desc, sizeof(desc)) &&
                ics_public_here(desc, region) &&
                ics_prop(ev, end, "SUMMARY", summary, sizeof(summary)) &&
                ics_prop(ev, end, "DTSTART", start, sizeof(start)) &&
                parse_ymd(start, &y, &m, &d, false)) {
            /* "Ramzan Id (tentative)": the description already says so. */
            char *tent = strstr(summary, " (tentative)");
            if (tent) {
                *tent = '\0';
            }
            if (add(list, y, m, d, summary, strlen(summary))) {
                added++;
            }
        }
        ev = end;
    }
    return added;
}

/* ---------- list handling ---------- */

static int date_key(const hc_holiday_t *h)
{
    return h->year * 10000 + h->month * 100 + h->day;
}

static int cmp_holiday(const void *a, const void *b)
{
    return date_key(a) - date_key(b);
}

void hc_normalize(hc_list_t *list)
{
    /* Stable order within a date is not needed: names are merged. */
    qsort(list->items, (size_t)list->count, sizeof(list->items[0]), cmp_holiday);
    int out = 0;
    for (int i = 0; i < list->count; i++) {
        hc_holiday_t *h = &list->items[i];
        if (out > 0 && date_key(&list->items[out - 1]) == date_key(h)) {
            hc_holiday_t *prev = &list->items[out - 1];
            if (strcasecmp(prev->name, h->name) != 0 && !contains_ci(prev->name, h->name) &&
                    strlen(prev->name) + 3 + strlen(h->name) < HC_NAME_MAX) {
                strcat(prev->name, " & ");
                strcat(prev->name, h->name);
            }
            continue;
        }
        if (out != i) {
            list->items[out] = *h;
        }
        out++;
    }
    list->count = out;
}

int hc_next(const hc_list_t *list, int year, int month, int day)
{
    int key = year * 10000 + month * 100 + day;
    for (int i = 0; i < list->count; i++) {
        if (date_key(&list->items[i]) >= key) {
            return i;
        }
    }
    return -1;
}

const char *hc_google_calendar(const char *country)
{
    /* Older calendars use names instead of the country code. */
    static const struct {
        const char *cc, *id;
    } k_named[] = {
        {"IN", "en.indian"}, {"IL", "en.jewish"}, {"MY", "en.malaysia"}, {"TW", "en.taiwan"},
    };
    static char id[8];
    if (!country || strlen(country) != 2 || !isalpha((unsigned char)country[0]) ||
            !isalpha((unsigned char)country[1])) {
        return NULL;
    }
    for (size_t i = 0; i < sizeof(k_named) / sizeof(k_named[0]); i++) {
        if (strcasecmp(country, k_named[i].cc) == 0) {
            return k_named[i].id;
        }
    }
    snprintf(id, sizeof(id), "en.%c%c", tolower((unsigned char)country[0]),
             tolower((unsigned char)country[1]));
    return id;
}

/* ---------- themes and greetings ---------- */

static const char *const k_lunar[] = {"lunar new year", "chinese new year", "spring festival",
                                      "tet$", "seollal", "mid-autumn", "lantern", "chuseok", NULL
                                     };
static const char *const k_xmas[] = {"christmas", "xmas", "nativity", NULL};
static const char *const k_newyear[] = {"new year", "hogmanay", NULL};
static const char *const k_eid[] = {"eid$", "ramadan", "ramzan", "bakrid", "adha", "fitr",
                                    "islamic", "hijri", "muharram", "mawlid", "milad",
                                    "prophet", "ashura", "miraj", "mi'raj", "id-ul", "id ul", NULL
                                   };
static const char *const k_light[] = {"diwali", "deepavali", "divali", "hanukkah", "chanukah",
                                      "loy krathong", "vesak", "buddha", NULL
                                     };
static const char *const k_holi[] = {"holi$", "songkran", "carnival", "carnaval", NULL};
static const char *const k_harvest[] = {"thanksgiving", "harvest", "pongal", "sukkot",
                                        "onam", "makar", "lohri", "erntedank", NULL
                                       };
static const char *const k_easter[] = {"easter", "whit", "pentecost", "ascension", NULL};
static const char *const k_solemn[] = {"memorial", "remembrance", "veteran", "armistice",
                                       "anzac", "martyr", "good friday", "holy", "maundy",
                                       "all saints", "all souls", "mourning", "yom kippur",
                                       "heroes", "fallen", "qingming", "tomb", NULL
                                      };
static const char *const k_love[] = {"valentine", "mother", "father", "women", "children", NULL};
static const char *const k_national[] = {"independence", "national", "republic", "constitution",
                                         "liberation", "unity", "victory", "revolution",
                                         "flag", "king", "queen", "emperor", "sovereign",
                                         "freedom", "federation", "foundation", "statehood",
                                         "canada day", "australia day", "bastille", NULL
                                        };

hc_theme_t hc_theme_for(const char *name)
{
    if (!name) {
        return HC_THEME_CONFETTI;
    }
    /* Order matters: "Chinese New Year" before "New Year". */
    if (contains_any(name, k_lunar)) {
        return HC_THEME_LANTERNS;
    }
    if (contains_any(name, k_xmas)) {
        return HC_THEME_SNOW;
    }
    if (contains_any(name, k_eid)) {
        return HC_THEME_CRESCENT;
    }
    if (contains_any(name, k_newyear)) {
        return HC_THEME_FIREWORKS;
    }
    if (contains_any(name, k_light)) {
        return HC_THEME_LAMPS;
    }
    if (contains_any(name, k_holi)) {
        return HC_THEME_COLORS;
    }
    if (contains_any(name, k_harvest)) {
        return HC_THEME_LEAVES;
    }
    if (contains_any(name, k_solemn)) {
        return HC_THEME_STARS;
    }
    if (contains_any(name, k_easter)) {
        return HC_THEME_EGGS;
    }
    if (contains_any(name, k_love)) {
        return HC_THEME_HEARTS;
    }
    if (contains_any(name, k_national)) {
        return HC_THEME_FIREWORKS;
    }
    return HC_THEME_CONFETTI;
}

void hc_greeting(const char *name, char *out, size_t out_len)
{
    if (!out_len) {
        return;
    }
    if (!name || !name[0]) {
        snprintf(out, out_len, "Happy holiday!");
        return;
    }
    /* Only the first of merged names ("A & B"). */
    char first[HC_NAME_MAX];
    const char *amp = strstr(name, " & ");
    copy_name(first, name, amp ? (size_t)(amp - name) : strlen(name));
    /* Alternative names ("Diwali/Deepavali"): greet with the first. */
    char *slash = strchr(first, '/');
    if (slash && slash > first) {
        *slash = '\0';
    }

    if (contains_any(first, k_lunar) && contains_ci(first, "new year")) {
        snprintf(out, out_len, "Happy Lunar New Year!");
    } else if (contains_ci(first, "spring festival") || contains_ci(first, "chinese new year")) {
        snprintf(out, out_len, "Happy Lunar New Year!");
    } else if (contains_any(first, k_xmas)) {
        snprintf(out, out_len, "Merry Christmas!");
    } else if (contains_any(first, k_eid) &&
               (contains_ci(first, "eid$") || contains_ci(first, "fitr") || contains_ci(first, "adha") ||
                contains_ci(first, "bakrid") || contains_ci(first, "ramzan"))) {
        snprintf(out, out_len, "Eid Mubarak!");
    } else if (contains_ci(first, "new year")) {
        snprintf(out, out_len, "Happy New Year!");
    } else if (contains_any(first, k_solemn)) {
        /* Days of remembrance are not "happy". */
        snprintf(out, out_len, "%s", first);
    } else if (contains_ci(first, "day") || contains_any(first, k_light) ||
               contains_any(first, k_holi) || contains_any(first, k_easter) ||
               contains_any(first, k_harvest)) {
        /* "Happy Diwali!", "Happy Independence Day!", "Happy Easter!" */
        const char *n = first;
        if (strncasecmp(n, "the ", 4) == 0) {
            n += 4;
        }
        snprintf(out, out_len, "Happy %s!", n);
    } else {
        snprintf(out, out_len, "Happy %s!", first);
    }
}

hc_countdown_t hc_countdown(int64_t seconds_left)
{
    hc_countdown_t c = {0};
    if (seconds_left <= 0) {
        c.show = HC_SHOW_TODAY;
        return c;
    }
    int64_t minutes = (seconds_left + 59) / 60;
    if (minutes < 60) {
        c.show = HC_SHOW_MINUTES;
        c.value = (int)minutes;
    } else if (minutes < 24 * 60) {
        c.show = HC_SHOW_HOURS;
        c.value = (int)((minutes + 59) / 60);
        c.sub_m = (int)(minutes % 60);
    } else {
        c.show = HC_SHOW_DAYS;
        c.value = (int)(minutes / (24 * 60));
        c.sub_h = (int)(minutes % (24 * 60) / 60);
        c.sub_m = (int)(minutes % 60);
    }
    return c;
}
