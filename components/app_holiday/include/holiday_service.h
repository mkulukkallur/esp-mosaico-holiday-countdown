// SPDX-License-Identifier: Apache-2.0
/* Finds where the device is and loads that place's public holidays.
 *
 * Location, first match wins:
 *   1. "holiday_country" in Vibe Mode > Settings > Shared information:
 *      a country ("IN") or country-state code ("US-CA");
 *   2. the internet address (ipapi.co, then ipinfo.io as a fallback).
 * The timezone always comes from the internet address (it decides when
 * midnight is); without it the clock stays on UTC.
 * Holidays: Nager.Date for this year and next, or the country's Google
 * public-holiday calendar where Nager.Date has no data. Refreshed every
 * 12 hours. Callbacks run in the service task. */
#pragma once

#include "esp_err.h"
#include "holiday_model.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    HC_STATUS_WAIT_WIFI,   /* not connected yet */
    HC_STATUS_LOCATING,    /* asking where we are */
    HC_STATUS_LOADING,     /* fetching holidays */
    HC_STATUS_OK,          /* holidays delivered */
    HC_STATUS_NO_LOCATION, /* could not find the country; retrying */
    HC_STATUS_NO_DATA,     /* no holiday source for this country */
    HC_STATUS_NET_ERROR,   /* fetch failed; retrying (older data kept) */
} hc_status_t;

typedef struct {
    char country[3];      /* "US" */
    char region_code[12]; /* ISO 3166-2, "US-NJ", or "" */
    char region_name[48]; /* "New Jersey", or "" */
    char place[64];       /* for display: "New Jersey, US" */
    char tz_posix[72];    /* POSIX TZ rule, or "" if unknown */
} hc_location_t;

typedef struct {
    void (*on_status)(hc_status_t status, void *ctx);
    void (*on_location)(const hc_location_t *loc, void *ctx);
    /* list is only valid during the call: copy what is needed. */
    void (*on_holidays)(const hc_list_t *list, const char *source, void *ctx);
    void *ctx;
} hc_service_callbacks_t;

/* Start the worker task. Call once, after app_net_start(). */
esp_err_t hc_service_start(const hc_service_callbacks_t *cb);

#ifdef __cplusplus
}
#endif
