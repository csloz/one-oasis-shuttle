idf_component_register(
    SRCS "shuttle_main.cc" "shuttle_config.cc" "shuttle_wifi.cc"
         "shuttle_schedule.cc" "shuttle_display.cc" "shuttle_web.cc"
         "shuttle_power.cc" "snapshot.cc"
    INCLUDE_DIRS "."
    PRIV_REQUIRES zectrix_epd nvs_flash esp_wifi esp_netif esp_http_client
                  esp_http_server console esp_timer mbedtls driver esp_adc
                  esp_https_ota app_update espressif__cjson
)

target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)