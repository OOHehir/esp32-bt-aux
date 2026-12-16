/* idle_update -- Wi-Fi only while Bluetooth audio is idle, for update checks.
 *
 * Wi-Fi and Bluetooth Classic share one radio on the ESP32; keeping Wi-Fi off while
 * streaming avoids coexistence dropouts. After CONFIG_IDLE_UPDATE_IDLE_MIN minutes
 * without audio, Wi-Fi comes on, one update check runs, and Wi-Fi goes off again.
 * Audio starting closes the window at once unless an image is being written.
 *
 * An image on probation keeps Wi-Fi on until its self-test settles, because the
 * self-test needs the update server; otherwise the new image would be rolled back.
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 *
 * @brief Start the idle-window task. Call after app_core_start() and bt_sink_start().
 *
 * Needs CONFIG_APP_NET_START_OFF=y and CONFIG_APP_OTA_POLL_ENABLE=n, so that this task
 * alone decides when the radio is on and when a check runs.
 */
esp_err_t idle_update_start(void);

#ifdef __cplusplus
}
#endif
