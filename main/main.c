// SPDX-License-Identifier: Apache-2.0
/*
 * ESP-Mosaico Holiday Countdown
 * Finds the region from the internet address and counts down to its next
 * public holiday, with a small animation for the holiday and a greeting on
 * the day itself.
 *
 * Composition root: starts Recovery support first so the board can always
 * return to Vibe Mode, then wires the holiday service to the UI.
 */
#include "app_config.h"
#include "app_net.h"
#include "app_ui.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "holiday_service.h"
#include "iris_ota_support.h"
#include "mbedtls/platform_util.h"
#include "nvs_flash.h"

static const char *TAG = "holiday_countdown";

static void on_status(hc_status_t status, void *ctx)
{
    (void)ctx;
    app_ui_set_status(status);
}

static void on_location(const hc_location_t *loc, void *ctx)
{
    (void)ctx;
    ESP_LOGI(TAG, "Region: %s", loc->place);
    app_ui_set_location(loc);
}

static void on_holidays(const hc_list_t *list, const char *source, void *ctx)
{
    (void)ctx;
    ESP_LOGI(TAG, "%d holidays from %s", list->count, source);
    app_ui_set_holidays(list);
}

void app_main(void)
{
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_boot_probe());
    ESP_ERROR_CHECK(nvs_flash_init());
    /* Recovery must remain reachable even when the UI cannot start. */
    iris_ota_support_start();

    esp_err_t err = app_ui_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "UI unavailable (%s); Recovery RPC remains active", esp_err_to_name(err));
        return;
    }

    app_config_wifi_t wifi;
    err = app_config_load_wifi(&wifi);
    if (err == ESP_OK) {
        err = app_net_start(wifi.ssid, wifi.password);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Wi-Fi start failed (%s)", esp_err_to_name(err));
        }
    } else {
        ESP_LOGW(TAG, "Wi-Fi unconfigured (%s); set it up in Vibe Mode", esp_err_to_name(err));
    }
    mbedtls_platform_zeroize(&wifi, sizeof(wifi));

    const hc_service_callbacks_t cb = {
        .on_status = on_status,
        .on_location = on_location,
        .on_holidays = on_holidays,
    };
    ESP_ERROR_CHECK(hc_service_start(&cb));
}
