// SPDX-License-Identifier: Apache-2.0
/* Holiday countdown screen: the next public holiday, the days (or hours, or
 * minutes) until it, and a small animation that matches the holiday. On the
 * day itself it shows a greeting instead.
 * Tap: look at the following holidays (returns after 20 s).
 * Long press: preview the greeting and celebration for 10 s.
 * Every function may be called from any task. */
#pragma once

#include "esp_err.h"
#include "holiday_service.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Start the display and build the screen. Call once from app_main. */
esp_err_t app_ui_start(void);

void app_ui_set_status(hc_status_t status);

/* Where we are; also switches local time to loc->tz_posix when it is set. */
void app_ui_set_location(const hc_location_t *loc);

/* Copy the upcoming holidays out of list. */
void app_ui_set_holidays(const hc_list_t *list);

#ifdef __cplusplus
}
#endif
