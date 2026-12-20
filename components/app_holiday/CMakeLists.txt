idf_component_register(SRCS "holiday_model.c" "holiday_service.c" "tz_table.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "."
    REQUIRES esp_common
    PRIV_REQUIRES app_net espressif__cjson esp_mosaico_app_recovery log)
