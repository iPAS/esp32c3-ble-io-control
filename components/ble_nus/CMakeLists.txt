idf_component_register(SRCS "ble_nus.c"
                       INCLUDE_DIRS "include"
                       REQUIRES oc_proto esp_common
                       PRIV_REQUIRES bt board_io oc_ctrl freertos log)
