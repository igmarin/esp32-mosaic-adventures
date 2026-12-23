idf_component_register(SRCS "app_presence.c" "presence_model.c" "presence_sensor.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES mosaico_module_interact mosaico_module_mgr esp_timer log)
