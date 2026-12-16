/* i2s_out -- buffered PCM output to the I2S DAC, with software volume. */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/**
 *
 * @brief Create the I2S channel, ring buffer and writer task. Call once.
 */
esp_err_t i2s_out_init(void);

/**
 *
 * @brief Reclock for a new stream format. Discards buffered audio.
 *
 * @param sample_rate  Hz, from the negotiated SBC configuration.
 * @param channels     1 or 2.
 */
esp_err_t i2s_out_set_format(uint32_t sample_rate, int channels);

/**
 *
 * @brief Queue decoded 16-bit PCM. Never blocks: runs on the Bluetooth task.
 *
 * Drops the packet when the buffer is full.
 */
void i2s_out_write(const uint8_t *data, size_t len);

/**
 *
 * @brief Set volume from an AVRCP absolute volume, 0..127.
 */
void i2s_out_set_volume(uint8_t avrc_volume);

/**
 *
 * @brief Discard buffered audio and go back to prefetching. Call when a stream stops.
 */
void i2s_out_flush(void);

/**
 *
 * @brief Play out what is buffered, then wait for a fresh prefetch. Call when a stream
 * pauses, so its last half second is heard rather than discarded.
 */
void i2s_out_drain(void);

/**
 *
 * @brief Start-of-stream buffering delay at 44.1 kHz stereo, in 1/10 ms, for A2DP delay
 * reporting. Valid after i2s_out_init().
 */
uint16_t i2s_out_latency_tenth_ms(void);
