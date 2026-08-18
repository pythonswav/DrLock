idf_component_register(
    SRCS "bluetooth.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES bt nvs_flash esp_common log
)
