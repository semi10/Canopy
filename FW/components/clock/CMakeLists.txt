idf_component_register(
    SRCS "clock.c" "clock_rule.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_timer esp_hw_support
)
