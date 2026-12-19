idf_component_register(
    SRCS "main.c" "app_console.c" "smoke_led.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES console esp_partition app_update esp_app_format nvs_flash leds ble
)
