idf_component_register(
    SRCS "watering.c" "watering_store.c"
    INCLUDE_DIRS "include"
    REQUIRES settings
    PRIV_REQUIRES moisture nvs_flash
)
