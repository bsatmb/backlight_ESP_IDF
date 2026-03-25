idf_component_register(SRCS "led_strip_encoder.c" "main.c"
                    PRIV_REQUIRES esp_wifi nvs_flash app_update esp_http_client esp_driver_gpio esp_netif lwip mqtt dht ld2410c esp_driver_rmt
                    INCLUDE_DIRS "." "C:/Users/bistm/esp/v5.5.1/esp-idf/examples/common_components/protocol_examples_tapif_io/include"
                    )
