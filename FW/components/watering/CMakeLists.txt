idf_component_register(
    SRCS "watering.c" "watering_store.c" "watering_record.c"
    INCLUDE_DIRS "include"
    REQUIRES settings flashlog
    PRIV_REQUIRES moisture nvs_flash
)
