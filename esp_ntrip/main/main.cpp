#include "config.h"
#include "esp_log.h"
#include "ntrip_client.h"
#include "nvs_flash.h"
#include "web_server.h"
#include "wifi.h"

extern "C" void app_main(void)
{
    if (!LOGS_ENABLED) {
        esp_log_level_set("*", ESP_LOG_NONE);  // keep UART0 clean for the RTCM stream
    }

    // NVS stores the WiFi networks and NTRIP settings entered on the web page.
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    wifi_start();
    web_server_start();
    ntrip_start();  // caster -> RTCM UART
}
