idf_component_register(
    SRCS "idle_update.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES app_net app_ota bt_sink esp_timer)
