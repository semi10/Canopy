idf_component_register(
    SRCS "leds.c" "led_color.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_driver_gpio esp_timer
)
