idf_component_register(
    SRCS "main.c" "app_console.c" "cmd_system.c" "cmd_diag.c" "cmd_led.c" "cmd_ir.c" "cmd_moisture.c" "cmd_pump.c" "cmd_settings.c" "cmd_water.c" "cmd_log.c" "cmd_time.c" "cmd_ble.c" "ble_app.c" "log_transfer.c" "app.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES console esp_timer esp_driver_usb_serial_jtag esp_partition app_update esp_app_format espcoredump leds button ir moisture pump settings watering flashlog clock ble
)
