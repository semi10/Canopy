idf_component_register(
    SRCS "main.c" "app_console.c" "cmd_system.c" "cmd_diag.c" "cmd_led.c" "cmd_ir.c" "cmd_moisture.c" "cmd_pump.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES console esp_driver_usb_serial_jtag esp_partition app_update esp_app_format espcoredump nvs_flash leds button ir moisture pump ble
)
