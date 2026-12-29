idf_component_register(
    SRCS "canopy_ble.c" "ble_status.c" "ble_command.c" "ble_log.c" "bond_list.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES bt nvs_flash esp_timer
)
