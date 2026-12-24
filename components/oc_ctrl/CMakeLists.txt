idf_component_register(SRCS "oc_ctrl_core.c" "oc_ctrl_task.c"
                       INCLUDE_DIRS "include"
                       REQUIRES oc_proto esp_common
                       PRIV_REQUIRES board_io esp_timer freertos log nvs_flash)
