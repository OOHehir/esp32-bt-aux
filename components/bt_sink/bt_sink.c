#include "bt_sink.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <string.h>
#include "esp_a2dp_api.h"
#include "esp_avrc_api.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_check.h"
#include "esp_gap_bt_api.h"
#include "esp_log.h"
#include "nvs.h"
#include "i2s_out.h"

static const char *TAG = "bt_sink";

#define NVS_NS       "bt_sink"
#define NVS_KEY_PEER "last_peer"

static atomic_bool s_ready;
static atomic_bool s_streaming;
static atomic_uchar s_volume = CONFIG_BT_SINK_INITIAL_VOLUME;

static void save_peer(const esp_bd_addr_t bda)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_blob(h, NVS_KEY_PEER, bda, ESP_BD_ADDR_LEN);
        nvs_commit(h);
        nvs_close(h);
    }
}

static bool load_peer(esp_bd_addr_t bda)
{
    nvs_handle_t h;
    size_t len = ESP_BD_ADDR_LEN;
    bool ok = false;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        ok = nvs_get_blob(h, NVS_KEY_PEER, bda, &len) == ESP_OK && len == ESP_BD_ADDR_LEN;
        nvs_close(h);
    }
    return ok;
}

static void set_discoverable(bool on)
{
    /* stay connectable even while connected, so the bonded phone can come
     * back after a link drop without waiting for a supervision timeout here. */
    esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE,
                             on ? ESP_BT_GENERAL_DISCOVERABLE : ESP_BT_NON_DISCOVERABLE);
}

static void gap_cb(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_BT_GAP_AUTH_CMPL_EVT:
        if (param->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS) {
            ESP_LOGI(TAG, "paired with \"%s\"", param->auth_cmpl.device_name);
        } else {
            ESP_LOGW(TAG, "pairing failed, status %d", param->auth_cmpl.stat);
        }
        break;
    case ESP_BT_GAP_CFM_REQ_EVT:
        /* no display or buttons, so accept: "Just Works" pairing. Anyone in
         * range can pair while the device is discoverable, i.e. while nothing is connected. */
        esp_bt_gap_ssp_confirm_reply(param->cfm_req.bda, true);
        break;
    default:
        break;
    }
}

static void codec_configured(const esp_a2d_mcc_t *mcc)
{
    if (mcc->type != ESP_A2D_MCT_SBC) {
        ESP_LOGW(TAG, "codec %d not supported", mcc->type);
        return;
    }
    uint8_t sf = mcc->cie.sbc_info.samp_freq;
    uint32_t rate = sf & ESP_A2D_SBC_CIE_SF_48K ? 48000
                  : sf & ESP_A2D_SBC_CIE_SF_44K ? 44100
                  : sf & ESP_A2D_SBC_CIE_SF_32K ? 32000 : 16000;
    int ch = mcc->cie.sbc_info.ch_mode & ESP_A2D_SBC_CIE_CH_MODE_MONO ? 1 : 2;
    i2s_out_set_format(rate, ch);
}

static void a2d_cb(esp_a2d_cb_event_t event, esp_a2d_cb_param_t *param)
{
    switch (event) {
    case ESP_A2D_CONNECTION_STATE_EVT: {
        uint8_t *b = param->conn_stat.remote_bda;
        ESP_LOGI(TAG, "a2dp connection %d [%02x:%02x:%02x:%02x:%02x:%02x]",
                 param->conn_stat.state, b[0], b[1], b[2], b[3], b[4], b[5]);
        if (param->conn_stat.state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
            save_peer(param->conn_stat.remote_bda);
            set_discoverable(false);
        } else if (param->conn_stat.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
            atomic_store(&s_streaming, false);
            i2s_out_flush();
            set_discoverable(true);
        }
        break;
    }
    case ESP_A2D_AUDIO_STATE_EVT: {
        bool started = param->audio_stat.state == ESP_A2D_AUDIO_STATE_STARTED;
        ESP_LOGI(TAG, "audio %s", started ? "started" : "suspended");
        atomic_store(&s_streaming, started);
        if (!started) {
            i2s_out_drain();
        }
        break;
    }
    case ESP_A2D_AUDIO_CFG_EVT:
        codec_configured(&param->audio_cfg.mcc);
        break;
    case ESP_A2D_PROF_STATE_EVT: {
        bool up = param->a2d_prof_stat.init_state == ESP_A2D_INIT_SUCCESS;
        atomic_store(&s_ready, up);
        if (up) {
            /* lets a phone delay video to match; the stack refuses < 120 ms. */
            uint16_t delay = i2s_out_latency_tenth_ms();
            esp_a2d_sink_set_delay_value(delay < 1200 ? 1200 : delay);
        }
        esp_bd_addr_t peer;
        /* connect only once the sink profile is up; earlier, the request
         * is refused. Phones usually reconnect on their own too; this covers those that do not. */
        if (up && load_peer(peer)) {
            ESP_LOGI(TAG, "reconnecting to the last phone");
            esp_a2d_sink_connect(peer);
        }
        break;
    }
    default:
        break;
    }
}

static void a2d_data_cb(const uint8_t *data, uint32_t len)
{
    i2s_out_write(data, len);
}

static void avrc_ct_cb(esp_avrc_ct_cb_event_t event, esp_avrc_ct_cb_param_t *param)
{
    /* the controller role is registered only because a target needs it
     * for the AVRCP link to come up; this device sends no commands. */
}

static void avrc_tg_cb(esp_avrc_tg_cb_event_t event, esp_avrc_tg_cb_param_t *param)
{
    switch (event) {
    case ESP_AVRC_TG_SET_ABSOLUTE_VOLUME_CMD_EVT:
        atomic_store(&s_volume, param->set_abs_vol.volume);
        i2s_out_set_volume(param->set_abs_vol.volume);
        ESP_LOGI(TAG, "volume %d/127", param->set_abs_vol.volume);
        break;
    case ESP_AVRC_TG_REGISTER_NOTIFICATION_EVT:
        if (param->reg_ntf.event_id == ESP_AVRC_RN_VOLUME_CHANGE) {
            esp_avrc_rn_param_t rn = { .volume = atomic_load(&s_volume) };
            esp_avrc_tg_send_rn_rsp(ESP_AVRC_RN_VOLUME_CHANGE, ESP_AVRC_RN_RSP_INTERIM, &rn);
        }
        break;
    default:
        break;
    }
}

static esp_err_t stack_up(void)
{
    ESP_RETURN_ON_ERROR(esp_bt_controller_mem_release(ESP_BT_MODE_BLE), TAG, "release BLE");
    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_bt_controller_init(&bt_cfg), TAG, "controller init");
    ESP_RETURN_ON_ERROR(esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT), TAG, "controller enable");
    /* +9 dBm, the maximum, at all times; the default range is 0..+3 dBm.
     * Mains powered, so range matters more than current. Must precede any RF activity. */
    ESP_RETURN_ON_ERROR(esp_bredr_tx_power_set(ESP_PWR_LVL_P9, ESP_PWR_LVL_P9), TAG, "tx power");
    esp_bluedroid_config_t bd_cfg = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_bluedroid_init_with_cfg(&bd_cfg), TAG, "bluedroid init");
    ESP_RETURN_ON_ERROR(esp_bluedroid_enable(), TAG, "bluedroid enable");

    esp_bt_io_cap_t iocap = ESP_BT_IO_CAP_NONE;
    esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &iocap, sizeof(iocap));
    ESP_RETURN_ON_ERROR(esp_bt_gap_register_callback(gap_cb), TAG, "gap cb");
    ESP_RETURN_ON_ERROR(esp_bt_gap_set_device_name(CONFIG_BT_SINK_DEVICE_NAME), TAG, "name");

    /* Audio/Video, minor 0x0A "HiFi Audio Device", as sound bars advertise.
     * Left unclassified, some hosts hide the device or show no audio icon. */
    esp_bt_cod_t cod = {
        .major = ESP_BT_COD_MAJOR_DEV_AV,
        .minor = 0x0A,
        .service = ESP_BT_COD_SRVC_RENDERING | ESP_BT_COD_SRVC_AUDIO,
    };
    ESP_RETURN_ON_ERROR(esp_bt_gap_set_cod(cod, ESP_BT_SET_COD_ALL), TAG, "class of device");

    ESP_RETURN_ON_ERROR(esp_avrc_ct_register_callback(avrc_ct_cb), TAG, "avrc ct cb");
    ESP_RETURN_ON_ERROR(esp_avrc_ct_init(), TAG, "avrc ct");
    ESP_RETURN_ON_ERROR(esp_avrc_tg_register_callback(avrc_tg_cb), TAG, "avrc tg cb");
    ESP_RETURN_ON_ERROR(esp_avrc_tg_init(), TAG, "avrc tg");
    esp_avrc_rn_evt_cap_mask_t caps = {0};
    esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &caps, ESP_AVRC_RN_VOLUME_CHANGE);
    ESP_RETURN_ON_ERROR(esp_avrc_tg_set_rn_evt_cap(&caps), TAG, "avrc caps");

    ESP_RETURN_ON_ERROR(esp_a2d_register_callback(a2d_cb), TAG, "a2dp cb");
    ESP_RETURN_ON_ERROR(esp_a2d_sink_register_data_callback(a2d_data_cb), TAG, "a2dp data cb");
    ESP_RETURN_ON_ERROR(esp_a2d_sink_init(), TAG, "a2dp sink");
    return ESP_OK;
}

esp_err_t bt_sink_start(void)
{
    ESP_RETURN_ON_ERROR(i2s_out_init(), TAG, "i2s");
    ESP_RETURN_ON_ERROR(stack_up(), TAG, "bluetooth");
    set_discoverable(true);
    ESP_LOGI(TAG, "\"%s\" up", CONFIG_BT_SINK_DEVICE_NAME);
    return ESP_OK;
}

bool bt_sink_ready(void)
{
    return atomic_load(&s_ready);
}

bool bt_sink_streaming(void)
{
    return atomic_load(&s_streaming);
}
