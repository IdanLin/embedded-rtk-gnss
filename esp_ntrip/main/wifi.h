#pragma once

// The ESP always opens its own setup network (name/password in config.h).
// Anyone who joins it gets a page to add a network for the ESP to use
// (e.g. a phone hotspot). Up to MAX_NETWORKS are remembered in NVS; the ESP
// scans and connects by itself to the strongest known one in range.

struct WifiNetwork {
    char ssid[33];
};

void wifi_start(void);

// Remember the network (as the first one to try) and connect to it now.
bool wifi_connect_to(const char* ssid, const char* pass);

// Nearby networks, strongest first. Returns the count, or -1 if the radio is busy.
int wifi_scan(WifiNetwork* out, int max);

const char* wifi_state(void);  // "not_configured", "searching", "connecting", "connected", "failed"
const char* wifi_ssid(void);   // network we use / try to use
bool wifi_is_connected(void);
