idf_component_register(SRCS "app_main.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES board_io oc_ctrl ble_nus nvs_flash
                                     esp_app_format esp_system heap freertos log)
