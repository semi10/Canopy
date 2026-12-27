idf_component_register(
    SRCS "watering.c"
    INCLUDE_DIRS "include"
    REQUIRES settings
    PRIV_REQUIRES moisture
)
