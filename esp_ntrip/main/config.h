#pragma once

// All tunable values of the project in one place.

#include <cstdint>

// ===== Setup network (the WiFi the ESP opens for configuration) =====
constexpr const char* AP_SSID = "ESP-NTRIP";
constexpr const char* AP_PASSWORD = "ESP-NTRIP";  // at least 8 characters, or "" for an open network
constexpr const char* AP_IP = "192.168.4.1";     // ESP-IDF default address of the AP
constexpr int AP_MAX_CLIENTS = 4;

// ===== Known networks (phone hotspots etc.) =====
constexpr int MAX_NETWORKS = 64;                     // remembered in NVS
constexpr int RETRIES_PER_NETWORK = 2;               // before moving on to the next network
constexpr uint64_t RETRY_PERIOD_US = 60'000'000;     // nothing worked: scan again after this
constexpr uint64_t CONNECT_DELAY_US = 1'000'000;     // after "Connect" on the page, so the reply goes out first

// ===== Web page =====
constexpr int SCAN_MAX_RESULTS = 15;                 // networks listed after "Scan networks"

// ===== NTRIP client =====
// Defaults until other settings are saved on the web page.
constexpr const char* NTRIP_DEFAULT_HOST = "rtk2go.com";
constexpr int NTRIP_DEFAULT_PORT = 2101;
constexpr const char* NTRIP_DEFAULT_USER = "example@gmail.com";  // RTK2go: must be your real email
constexpr const char* NTRIP_DEFAULT_PASS = "none";
constexpr const char* NTRIP_DEFAULT_MOUNT = "";                  // empty = nearest station

constexpr int NTRIP_TIMEOUT_S = 10;          // no data for this long -> reconnect
constexpr int NTRIP_RECONNECT_DELAY_S = 10;      // wait after a failure; doubles on every further failure
constexpr int NTRIP_MAX_RECONNECT_DELAY_S = 300; // up to this (casters like RTK2go ban clients that reconnect too often)
constexpr int GGA_PERIOD_S = 10;             // how often our position is sent to the caster
constexpr int NTRIP_TASK_STACK = 8192;
constexpr int NTRIP_TASK_PRIORITY = 5;

// ===== RTCM output =====
constexpr int RTCM_UART_NUM = 0;             // 0 = the USB cable (later: the UART to the STM32)
constexpr int RTCM_UART_TX_PIN = -1;         // -1 = default pin of that UART
constexpr int RTCM_UART_BAUD = 115200;

// Logs are printed on UART0 too and would corrupt the RTCM stream there.
// Set to true only for debugging (and then don't expect clean RTCM on UART0).
constexpr bool LOGS_ENABLED = false;
