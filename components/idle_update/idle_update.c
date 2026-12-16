#include "idle_update.h"

#include <stdbool.h>
#include "app_net.h"
#include "app_ota.h"
#include "bt_sink.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#if !CONFIG_APP_NET_START_OFF || CONFIG_APP_OTA_POLL_ENABLE
#error "idle_update needs CONFIG_APP_NET_START_OFF=y and CONFIG_APP_OTA_POLL_ENABLE=n"
#endif

static const char *TAG = "idle_update";

#define TICK_MS   2000
#define US_PER_S  1000000LL

static void set_wifi(bool on, const char *why)
{
    ESP_LOGI(TAG, "Wi-Fi %s: %s", on ? "on" : "off", why);
    app_net_set_enabled(on);
}

static void task(void *arg)
{
    const int64_t idle_us = (int64_t)CONFIG_IDLE_UPDATE_IDLE_MIN * 60 * US_PER_S;
    const int64_t window_us = (int64_t)CONFIG_IDLE_UPDATE_WINDOW_MAX_S * US_PER_S;
    const int64_t recheck_us = (int64_t)CONFIG_IDLE_UPDATE_RECHECK_H * 3600 * US_PER_S;

    int64_t last_audio = esp_timer_get_time();
    int64_t last_check = 0;
    /* true when audio has played since the last check, and at boot, so
     * the first idle period after power-up gets a check. */
    bool due = true;
    bool open = false;
    int64_t opened_at = 0;
    bool requested = false;
    int64_t baseline = -1;

    for (;;) {
        int64_t now = esp_timer_get_time();
        bool streaming = bt_sink_streaming();
        if (streaming) {
            last_audio = now;
            due = true;
        }
        app_ota_info_t oi;
        app_ota_get_info(&oi);
        bool writing = app_ota_busy() || oi.state == APP_OTA_READY;

        if (!open) {
            bool idle = now - last_audio >= idle_us;
            if (oi.probation) {
                open = true;
                set_wifi(true, "new image on probation, self-test needs the server");
            } else if (idle && (due || now - last_check >= recheck_us)) {
                open = true;
                set_wifi(true, "Bluetooth idle, checking for an update");
            }
            if (open) {
                opened_at = now;
                requested = false;
            }
        } else if (oi.probation || writing) {
            /* never cut the network under a self-test or a download. */
        } else {
            if (!requested && app_net_state() == APP_NET_STATE_CONNECTED) {
                baseline = oi.last_check_s;
                requested = app_ota_check_now(false) == ESP_OK;
            }
            bool checked = requested && oi.last_check_s != baseline &&
                           oi.state != APP_OTA_CHECKING;
            const char *why = streaming          ? "audio started"
                            : checked            ? "check finished"
                            : now - opened_at >= window_us ? "window timed out"
                            : NULL;
            if (why) {
                if (!streaming) {
                    /* a timed-out window counts as a check too, so an
                     * unreachable server is retried after RECHECK_H, not every tick. */
                    last_check = now;
                    due = false;
                }
                open = false;
                set_wifi(false, why);
                if (checked) {
                    ESP_LOGI(TAG, "update check: %s", app_ota_state_name(oi.state));
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
    }
}

esp_err_t idle_update_start(void)
{
    ESP_LOGI(TAG, "Wi-Fi after %d min without audio, checks at most every %d h while idle",
             CONFIG_IDLE_UPDATE_IDLE_MIN, CONFIG_IDLE_UPDATE_RECHECK_H);
    return xTaskCreate(task, "idle_update", 3072, NULL, 3, NULL) == pdPASS
           ? ESP_OK : ESP_ERR_NO_MEM;
}
