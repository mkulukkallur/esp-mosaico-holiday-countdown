// SPDX-License-Identifier: Apache-2.0
#include "holiday_service.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "app_net.h"
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mosaico_shared.h"
#include "tz_table.h"

static const char *TAG = "holiday";

#define SHARED_KEY "holiday_country"
#define GEO_URL_1 "https://ipapi.co/json/"
#define GEO_URL_2 "https://ipinfo.io/json"
#define NAGER_URL "https://date.nager.at/api/v3/PublicHolidays/%d/%s"
#define GCAL_URL "https://calendar.google.com/calendar/ical/%s%%23holiday%%40group.v.calendar.google.com/public/basic.ics"
#define JSON_MAX (64 * 1024)
#define ICS_MAX (768 * 1024) /* the largest calendars are ~520 KB */
#define REFRESH_MS (12 * 60 * 60 * 1000)
#define RETRY_MS (60 * 1000)
#define TASK_STACK 8192

typedef struct {
    hc_service_callbacks_t cb;
    hc_location_t loc;
    bool have_location;
    bool override; /* country from the shared setting */
    hc_list_t *list; /* PSRAM */
    app_net_buffer_t buf;
} service_t;

static void *json_malloc(size_t n)
{
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_malloc(n, MALLOC_CAP_8BIT);
}

static void status(service_t *s, hc_status_t st)
{
    if (s->cb.on_status) {
        s->cb.on_status(st, s->cb.ctx);
    }
}

static const char *lookup_tz(const char *iana)
{
    for (int i = 0; i < tz_table_count; i++) {
        if (strcasecmp(iana, tz_table[i].name) == 0) {
            return tz_table[i].posix;
        }
    }
    return NULL;
}

static const char *json_str(const cJSON *o, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) && v->valuestring[0] ? v->valuestring : NULL;
}

static void read_override(service_t *s)
{
    char v[24] = {0};
    if (mosaico_shared_get(SHARED_KEY, v, sizeof(v)) != ESP_OK || strlen(v) < 2) {
        return;
    }
    char *p = v;
    while (*p == ' ') {
        p++;
    }
    if (!isalpha((unsigned char)p[0]) || !isalpha((unsigned char)p[1]) ||
            (p[2] && p[2] != '-' && p[2] != ' ')) {
        ESP_LOGW(TAG, "%s \"%s\" is not a country code; ignoring it", SHARED_KEY, v);
        return;
    }
    s->loc.country[0] = (char)toupper((unsigned char)p[0]);
    s->loc.country[1] = (char)toupper((unsigned char)p[1]);
    s->loc.country[2] = '\0';
    if (p[2] == '-' && p[3]) {
        char *e = p + strlen(p);
        while (e > p && e[-1] == ' ') {
            *--e = '\0';
        }
        for (char *q = p; *q; q++) {
            *q = (char)toupper((unsigned char)*q);
        }
        strlcpy(s->loc.region_code, p, sizeof(s->loc.region_code));
    }
    s->override = true;
    ESP_LOGI(TAG, "Country from %s: %s %s", SHARED_KEY, s->loc.country, s->loc.region_code);
}

/* One geolocation request. Fills country (unless overridden), region and TZ. */
static bool geolocate(service_t *s, const char *url)
{
    s->buf.max = JSON_MAX;
    int code = app_net_https_get(url, &s->buf);
    cJSON *root = code == 200 ? cJSON_Parse(s->buf.data) : NULL;
    const char *cc = json_str(root, "country_code");
    if (!cc) {
        cc = json_str(root, "country"); /* ipinfo.io */
    }
    bool ok = cc && strlen(cc) == 2;
    if (ok) {
        hc_location_t *l = &s->loc;
        const char *region = json_str(root, "region");
        const char *rcode = json_str(root, "region_code"); /* ipapi.co only */
        const char *tz = json_str(root, "timezone");
        if (!s->override) {
            strlcpy(l->country, cc, sizeof(l->country));
            if (region) {
                strlcpy(l->region_name, region, sizeof(l->region_name));
            }
            if (rcode && strlen(rcode) <= 6) {
                snprintf(l->region_code, sizeof(l->region_code), "%s-%s", cc, rcode);
            }
        }
        const char *rule = tz ? lookup_tz(tz) : NULL;
        if (rule) {
            strlcpy(l->tz_posix, rule, sizeof(l->tz_posix));
        }
        ESP_LOGI(TAG, "Location from %s: %s %s (%s), tz %s", url, l->country, l->region_code,
                 l->region_name, tz ? tz : "?");
    } else {
        ESP_LOGW(TAG, "Location lookup %s failed (HTTP %d)", url, code);
    }
    cJSON_Delete(root);
    return ok;
}

static void make_place(hc_location_t *l)
{
    char place[sizeof(l->place)];
    if (l->region_name[0]) {
        snprintf(place, sizeof(place), "%.48s, %s", l->region_name, l->country);
    } else {
        strlcpy(place, l->region_code[0] ? l->region_code : l->country, sizeof(place));
    }
    strlcpy(l->place, place, sizeof(l->place));
}

static bool locate(service_t *s)
{
    if (geolocate(s, GEO_URL_1) || geolocate(s, GEO_URL_2) || s->override) {
        make_place(&s->loc);
        s->have_location = true;
        return true;
    }
    return false;
}

/* Nager.Date for two years. Returns holidays added, 0 if Nager.Date has no
 * data for the country (HTTP 204/404), or -1 on a network error. */
static int load_nager(service_t *s, int year)
{
    char url[96];
    int added = 0;
    for (int y = year; y <= year + 1; y++) {
        snprintf(url, sizeof(url), NAGER_URL, y, s->loc.country);
        s->buf.max = JSON_MAX;
        int code = app_net_https_get(url, &s->buf);
        if (code == 204 || code == 404) {
            return added;
        }
        if (code != 200) {
            ESP_LOGW(TAG, "Nager.Date %d: HTTP %d", y, code);
            return -1;
        }
        int n = hc_parse_nager(s->buf.data, s->loc.region_code, s->list);
        if (n > 0) {
            added += n;
        }
    }
    return added;
}

static int load_google(service_t *s)
{
    const char *id = hc_google_calendar(s->loc.country);
    if (!id) {
        return 0;
    }
    char url[160];
    snprintf(url, sizeof(url), GCAL_URL, id);
    s->buf.max = ICS_MAX;
    int code = app_net_https_get(url, &s->buf);
    if (code == 404) {
        return 0;
    }
    if (code != 200) {
        ESP_LOGW(TAG, "Google calendar %s: HTTP %d", id, code);
        return -1;
    }
    int n = hc_parse_ics(s->buf.data, s->loc.region_name, s->list);
    return n < 0 ? 0 : n;
}

/* Returns the next status to show. */
static hc_status_t load_holidays(service_t *s)
{
    time_t now = time(NULL) - 24 * 3600; /* local year may lag UTC by a day */
    struct tm t;
    gmtime_r(&now, &t);
    memset(s->list, 0, sizeof(*s->list));
    const char *source = "Nager.Date";
    int n = load_nager(s, t.tm_year + 1900);
    if (n == 0) {
        memset(s->list, 0, sizeof(*s->list));
        source = "Google Calendar";
        n = load_google(s);
    }
    app_net_buffer_free(&s->buf);
    if (n < 0) {
        return HC_STATUS_NET_ERROR;
    }
    if (n == 0) {
        ESP_LOGW(TAG, "No public holidays found for %s", s->loc.country);
        return HC_STATUS_NO_DATA;
    }
    hc_normalize(s->list);
    ESP_LOGI(TAG, "%d holidays for %s from %s", s->list->count, s->loc.place, source);
    if (s->cb.on_holidays) {
        s->cb.on_holidays(s->list, source, s->cb.ctx);
    }
    return HC_STATUS_OK;
}

static void service_task(void *arg)
{
    service_t *s = arg;
    read_override(s);
    for (;;) {
        if (!app_net_is_connected()) {
            status(s, HC_STATUS_WAIT_WIFI);
            if (!app_net_wait_connected(30000)) {
                vTaskDelay(pdMS_TO_TICKS(1000)); /* also when Wi-Fi was never set up */
                continue;
            }
        }
        if (!s->have_location) {
            status(s, HC_STATUS_LOCATING);
            if (!locate(s)) {
                status(s, HC_STATUS_NO_LOCATION);
                vTaskDelay(pdMS_TO_TICKS(RETRY_MS));
                continue;
            }
            if (s->cb.on_location) {
                s->cb.on_location(&s->loc, s->cb.ctx);
            }
        }
        while (!app_net_time_valid()) {
            vTaskDelay(pdMS_TO_TICKS(500));
        }
        status(s, HC_STATUS_LOADING);
        hc_status_t st = load_holidays(s);
        status(s, st);
        vTaskDelay(pdMS_TO_TICKS(st == HC_STATUS_NET_ERROR ? RETRY_MS : REFRESH_MS));
    }
}

esp_err_t hc_service_start(const hc_service_callbacks_t *cb)
{
    static cJSON_Hooks hooks = {.malloc_fn = json_malloc, .free_fn = heap_caps_free};
    cJSON_InitHooks(&hooks);
    service_t *s = heap_caps_calloc(1, sizeof(*s), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    hc_list_t *list = heap_caps_calloc(1, sizeof(*list), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s || !list) {
        heap_caps_free(s);
        heap_caps_free(list);
        return ESP_ERR_NO_MEM;
    }
    s->cb = *cb;
    s->list = list;
    /* The task stack stays internal; everything large lives in PSRAM. */
    if (xTaskCreate(service_task, "holiday", TASK_STACK, s, 4, NULL) != pdPASS) {
        heap_caps_free(list);
        heap_caps_free(s);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
