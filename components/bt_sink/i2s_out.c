#include "i2s_out.h"

#include <stdatomic.h>
#include <stdbool.h>
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "i2s_out";

/* without PSRAM, a large buffer cannot be had from internal RAM once
 * Bluetooth and Wi-Fi are up; this size can. */
#define INTERNAL_RB_BYTES  (32 * 1024)
/* 44.1 kHz, 16-bit stereo. */
#define BYTES_PER_S        (44100 * 4)
/* a multiple of 4 keeps every chunk on a whole stereo frame, because the
 * buffer size and every packet written into it are multiples of 4 as well. */
#define CHUNK_BYTES     1024

static i2s_chan_handle_t s_tx;
static RingbufHandle_t s_rb;
static SemaphoreHandle_t s_lock;          /* serializes I2S reconfig against writes */
static size_t s_rb_bytes;
static atomic_bool s_prefetching = true;
static atomic_bool s_draining;
/* fill level that ends prefetch: half the buffer at stream start, an
 * eighth after an underrun mid-stream, so a gap costs ~90 ms of silence, not ~370 ms. */
static atomic_uint s_target;
static atomic_int s_gain_q15;             /* 32768 = unity */
static atomic_uint s_in_bytes, s_out_bytes, s_dropped, s_underruns;
static atomic_int s_peak;                 /* largest |sample| after gain */

static i2s_std_config_t std_config(uint32_t rate, i2s_slot_mode_t mode)
{
    /* must match the PCM5102A FMT pin: low is Philips I2S, high is
     * left-justified (MSB). A mismatch shifts every sample by one bit. */
    i2s_std_config_t cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate),
#if CONFIG_BT_SINK_I2S_FMT_LEFT_JUSTIFIED
        .slot_cfg = I2S_STD_MSB_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, mode),
#else
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, mode),
#endif
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = CONFIG_BT_SINK_I2S_BCK_GPIO,
            .ws = CONFIG_BT_SINK_I2S_LRCK_GPIO,
            .dout = CONFIG_BT_SINK_I2S_DATA_GPIO,
            .din = I2S_GPIO_UNUSED,
        },
    };
    return cfg;
}

static void drain_locked(void)
{
    size_t n;
    void *item;
    while ((item = xRingbufferReceiveUpTo(s_rb, &n, 0, s_rb_bytes)) != NULL) {
        vRingbufferReturnItem(s_rb, item);
    }
    atomic_store(&s_draining, false);
    atomic_store(&s_target, s_rb_bytes / 2);
    atomic_store(&s_prefetching, true);
}

static void apply_gain(int16_t *s, size_t count)
{
    int32_t g = atomic_load(&s_gain_q15);
    int peak = atomic_load(&s_peak);
    for (size_t i = 0; i < count; i++) {
        s[i] = (int16_t)(((int32_t)s[i] * g) >> 15);
        int a = s[i] < 0 ? -s[i] : s[i];
        if (a > peak) {
            peak = a;
        }
    }
    atomic_store(&s_peak, peak);
}

static void writer_task(void *arg)
{
    for (;;) {
        if (atomic_load(&s_prefetching)) {
            UBaseType_t waiting = 0;
            vRingbufferGetInfo(s_rb, NULL, NULL, NULL, NULL, &waiting);
            if (waiting < atomic_load(&s_target)) {
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }
            atomic_store(&s_prefetching, false);
        }

        xSemaphoreTake(s_lock, portMAX_DELAY);
        size_t n = 0;
        uint8_t *data = xRingbufferReceiveUpTo(s_rb, &n, pdMS_TO_TICKS(20), CHUNK_BYTES);
        if (data == NULL) {
            /* underrun. auto_clear makes the DMA play silence meanwhile. */
            if (atomic_exchange(&s_draining, false)) {
                atomic_store(&s_target, s_rb_bytes / 2);   /* stream ended cleanly */
            } else {
                atomic_store(&s_target, s_rb_bytes / 8);
                atomic_fetch_add(&s_underruns, 1);
            }
            atomic_store(&s_prefetching, true);
            xSemaphoreGive(s_lock);
            continue;
        }
        apply_gain((int16_t *)data, n / sizeof(int16_t));
        size_t written;
        esp_err_t err = i2s_channel_write(s_tx, data, n, &written, portMAX_DELAY);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "i2s write: %s", esp_err_to_name(err));
        }
        atomic_fetch_add(&s_out_bytes, written);
        vRingbufferReturnItem(s_rb, data);
        xSemaphoreGive(s_lock);
    }
}

/* one line per 5 s while audio flows, to tell a silent DAC from a silent stream. */
static void stats_task(void *arg)
{
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        unsigned in = atomic_exchange(&s_in_bytes, 0);
        unsigned out = atomic_exchange(&s_out_bytes, 0);
        unsigned drop = atomic_exchange(&s_dropped, 0);
        unsigned under = atomic_exchange(&s_underruns, 0);
        int peak = atomic_exchange(&s_peak, 0);
        if (in || out) {
            ESP_LOGI(TAG, "5 s: in %u B, out %u B, dropped %u B, underruns %u, peak %d, gain %d/32768",
                     in, out, drop, under, peak, atomic_load(&s_gain_q15));
        }
    }
}

esp_err_t i2s_out_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_lock, ESP_ERR_NO_MEM, TAG, "mutex");

    s_rb_bytes = CONFIG_BT_SINK_RINGBUF_BYTES;
    s_rb = xRingbufferCreateWithCaps(s_rb_bytes, RINGBUF_TYPE_BYTEBUF, MALLOC_CAP_SPIRAM);
    if (s_rb == NULL) {
        s_rb_bytes = s_rb_bytes < INTERNAL_RB_BYTES ? s_rb_bytes : INTERNAL_RB_BYTES;
        ESP_LOGW(TAG, "no PSRAM for the audio buffer; %u bytes of internal RAM",
                 (unsigned)s_rb_bytes);
        s_rb = xRingbufferCreate(s_rb_bytes, RINGBUF_TYPE_BYTEBUF);
    }
    ESP_RETURN_ON_FALSE(s_rb, ESP_ERR_NO_MEM, TAG, "ring buffer");
    atomic_store(&s_target, s_rb_bytes / 2);

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.auto_clear = true;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan_cfg, &s_tx, NULL), TAG, "new channel");
    i2s_std_config_t cfg = std_config(44100, I2S_SLOT_MODE_STEREO);
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_tx, &cfg), TAG, "std mode");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(s_tx), TAG, "enable");

    i2s_out_set_volume(CONFIG_BT_SINK_INITIAL_VOLUME);

    BaseType_t ok = xTaskCreate(writer_task, "i2s_out", 3072, NULL,
                                configMAX_PRIORITIES - 3, NULL);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    ok = xTaskCreate(stats_task, "i2s_stats", 2560, NULL, 1, NULL);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "stats task");
    return ESP_OK;
}

esp_err_t i2s_out_set_format(uint32_t sample_rate, int channels)
{
    i2s_std_config_t cfg = std_config(sample_rate,
                                      channels == 1 ? I2S_SLOT_MODE_MONO : I2S_SLOT_MODE_STEREO);
    esp_err_t err;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    drain_locked();
    i2s_channel_disable(s_tx);
    err = i2s_channel_reconfig_std_clock(s_tx, &cfg.clk_cfg);
    if (err == ESP_OK) {
        err = i2s_channel_reconfig_std_slot(s_tx, &cfg.slot_cfg);
    }
    esp_err_t en = i2s_channel_enable(s_tx);
    xSemaphoreGive(s_lock);

    ESP_LOGI(TAG, "%" PRIu32 " Hz, %d ch: %s", sample_rate, channels, esp_err_to_name(err));
    return err != ESP_OK ? err : en;
}

void i2s_out_write(const uint8_t *data, size_t len)
{
    atomic_fetch_add(&s_in_bytes, len);
    if (xRingbufferSend(s_rb, data, len, 0) != pdTRUE) {
        atomic_fetch_add(&s_dropped, len);
    }
}

void i2s_out_set_volume(uint8_t avrc_volume)
{
    if (avrc_volume > 127) {
        avrc_volume = 127;
    }
    /* square law approximates a perceptual taper: half the slider is about
     * -12 dB. The ceiling caps the full-scale 2.1 Vrms DAC output for the aux input. */
    int64_t g = (int64_t)32768 * CONFIG_BT_SINK_MAX_VOLUME_PCT / 100;
    g = g * avrc_volume * avrc_volume / (127 * 127);
    atomic_store(&s_gain_q15, (int)g);
}

void i2s_out_drain(void)
{
    atomic_store(&s_draining, true);
    atomic_store(&s_prefetching, false);
}

uint16_t i2s_out_latency_tenth_ms(void)
{
    uint32_t v = (uint32_t)(s_rb_bytes / 2) * 10000u / BYTES_PER_S;
    return v > UINT16_MAX ? UINT16_MAX : (uint16_t)v;
}

void i2s_out_flush(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    drain_locked();
    xSemaphoreGive(s_lock);
}
