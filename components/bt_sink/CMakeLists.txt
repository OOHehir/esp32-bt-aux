idf_component_register(
    SRCS "bt_sink.c" "i2s_out.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "priv_include"
    PRIV_REQUIRES bt esp_driver_i2s esp_ringbuf nvs_flash)

# Bluedroid scans every 1.28 s (0x0800 slots) by default and has no public
# API to change it; these override its bt_target.h defaults. Units are 0.625 ms slots.
# Inquiry scan (found in a phone's search) runs only while nothing is connected: 160 ms.
# Page scan (name lookup, connect, reconnect) also runs while streaming, so it stays
# gentler at 320 ms to leave airtime for A2DP. Both use 11.25 ms windows, interlaced.
idf_component_get_property(bt_lib bt COMPONENT_LIB)
target_compile_definitions(${bt_lib} PRIVATE
    BTM_DEFAULT_DISC_WINDOW=0x0012
    BTM_DEFAULT_DISC_INTERVAL=0x0100
    BTM_DEFAULT_CONN_WINDOW=0x0012
    BTM_DEFAULT_CONN_INTERVAL=0x0200)
