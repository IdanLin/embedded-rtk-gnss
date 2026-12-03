#pragma once

#include <cstdint>

// Connects to an NTRIP caster and writes the RTCM stream to the RTCM UART.
// If no mountpoint is set, the station nearest to our position is chosen
// from the caster's sourcetable. Our position is also sent to the caster (GGA).

struct NtripSettings {
    char host[64];
    int port;
    char user[32];
    char pass[32];
    char mount[32];  // empty = nearest station
    double lat;      // our position in degrees (entered by hand for now,
    double lon;      // later from the GNSS receiver)
};

struct NtripStatus {
    const char* state;   // "stopped", "starting", "not_configured", "waiting_wifi", "finding_station",
                         // "connecting", "streaming", "error"
    char mount[32];
    double distance_km;  // to the station, -1 if unknown
    uint32_t bytes;      // RTCM bytes received since boot
    char error[64];
};

void ntrip_start(void);

NtripSettings ntrip_get_settings(void);
bool ntrip_set_settings(const NtripSettings& settings);  // saves to NVS and reconnects
NtripStatus ntrip_status(void);
void ntrip_set_running(bool running);  // Start/Stop streaming (not saved: after reboot it starts)
