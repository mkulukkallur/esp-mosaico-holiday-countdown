idf_component_register(SRCS "app_ui.c" "ui_anim.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "."
    REQUIRES esp_common app_holiday
    PRIV_REQUIRES esp-mosaico-bsp lvgl__lvgl esp_timer log
    EMBED_FILES "fonts/DejaVuSans-Bold.ttf" "fonts/DejaVuSans.ttf")
