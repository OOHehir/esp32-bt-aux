/* bt_sink -- Bluetooth Classic A2DP sink feeding an I2S DAC.
 *
 * A phone pairs with the device as a speaker; decoded SBC audio is buffered and
 * written to a PCM5102A over I2S. The phone's volume slider is honored through AVRCP
 * absolute volume, scaled under a build-time ceiling so the line output cannot
 * overdrive the radio's aux input.
 *
 * Original ESP32 only: no other Espressif chip has a Bluetooth Classic controller.
 */
#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 *
 * @brief Bring up the I2S output and the Bluetooth stack, and become discoverable.
 *
 * Call after app_core_start(): NVS must already be initialized. Tries to reconnect to
 * the last phone that streamed; stays discoverable while nothing is connected.
 *
 * @return ESP_OK, or the first error from the I2S or Bluetooth bring-up.
 */
esp_err_t bt_sink_start(void);

/**
 *
 * @brief Whether the Bluetooth stack and the A2DP sink profile came up.
 *
 * Cheap and non-blocking; meant for app_ota_set_project_selftest(), so an image whose
 * Bluetooth bring-up fails is rolled back.
 */
bool bt_sink_ready(void);

/**
 *
 * @brief Whether audio is streaming now.
 */
bool bt_sink_streaming(void);

#ifdef __cplusplus
}
#endif
