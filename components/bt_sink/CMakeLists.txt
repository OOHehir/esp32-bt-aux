idf_component_register(
    SRCS "bt_sink.c" "i2s_out.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "priv_include"
    PRIV_REQUIRES bt esp_driver_i2s esp_ringbuf nvs_flash)
