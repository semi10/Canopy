idf_component_register(
    SRCS "flashlog.c" "flashlog_ring.c" "flashlog_record.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_partition esp_timer
)
