idf_component_register(
    SRCS "settings.c" "settings_rules.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES moisture pump nvs_flash flashlog
)
