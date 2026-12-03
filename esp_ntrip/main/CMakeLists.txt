idf_component_register(
    SRCS "main.cpp" "wifi.cpp" "web_server.cpp" "ntrip_client.cpp"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "../web/index.html" "../web/settings.html" "../web/style.css"
                   "../web/status.js" "../web/settings.js"
    PRIV_REQUIRES esp_wifi esp_netif esp_event nvs_flash esp_http_server esp_timer lwip
                  esp_driver_uart mbedtls
)
