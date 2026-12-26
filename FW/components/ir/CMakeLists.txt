idf_component_register(
    SRCS "ir.c" "ir_codec.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_driver_rmt
)
