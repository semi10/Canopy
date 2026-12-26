idf_component_register(
    SRCS "moisture.c" "mv_filter.c" "moisture_cal.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_adc
)
