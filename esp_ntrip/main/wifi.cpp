#include "wifi.h"

#include "config.h"

#include <cstdio>
#include <cstring>

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs.h"

static const char* TAG = "wifi";


enum class State { NotConfigured, Searching, Connecting, Connected, Failed };

struct SavedNetwork {
    char ssid[33];  // empty = free slot
    char pass[65];
    uint32_t added; // higher = added later; the oldest is replaced when the list is full
};

static SavedNetwork s_nets[MAX_NETWORKS];  // each slot is NVS key "net<i>"
static int s_candidates[MAX_NETWORKS];     // known networks seen in the last scan, strongest first
static int s_num_candidates = 0;
static int s_pos = 0;                      // candidate being tried
static int s_current = -1;                 // index in s_nets, -1 = none

static State s_state = State::NotConfigured;
static int s_retries = 0;
static bool s_scanning = false;            // our own scan (not one from the web page)
static esp_timer_handle_t s_timer;

// ---------- storage ----------

static void load_networks(void)
{
    nvs_handle_t nvs;
    if (nvs_open("wifi", NVS_READONLY, &nvs) != ESP_OK) {
        return;
    }
    for (int i = 0; i < MAX_NETWORKS; i++) {
        char key[8];
        size_t size = sizeof(SavedNetwork);
        snprintf(key, sizeof(key), "net%d", i);
        nvs_get_blob(nvs, key, &s_nets[i], &size);
    }
    nvs_close(nvs);
}

static bool save_network(int i)
{
    nvs_handle_t nvs;
    if (nvs_open("wifi", NVS_READWRITE, &nvs) != ESP_OK) {
        return false;
    }
    char key[8];
    snprintf(key, sizeof(key), "net%d", i);
    bool ok = nvs_set_blob(nvs, key, &s_nets[i], sizeof(SavedNetwork)) == ESP_OK &&
              nvs_commit(nvs) == ESP_OK;
    nvs_close(nvs);
    return ok;
}

static int find_network(const char* ssid)
{
    for (int i = 0; i < MAX_NETWORKS; i++) {
        if (s_nets[i].ssid[0] && strcmp(s_nets[i].ssid, ssid) == 0) {
            return i;
        }
    }
    return -1;
}

// ---------- connection logic ----------
// scan -> list known networks in range -> try each (with retries) -> connected
// If none works: wait a minute and scan again.

static void try_candidate(void)
{
    s_current = s_candidates[s_pos];
    wifi_config_t cfg = {};
    strlcpy(reinterpret_cast<char*>(cfg.sta.ssid), s_nets[s_current].ssid, sizeof(cfg.sta.ssid));
    strlcpy(reinterpret_cast<char*>(cfg.sta.password), s_nets[s_current].pass, sizeof(cfg.sta.password));
    esp_wifi_set_config(WIFI_IF_STA, &cfg);

    s_retries = 0;
    s_state = State::Connecting;
    ESP_LOGI(TAG, "Connecting to \"%s\"", s_nets[s_current].ssid);
    esp_wifi_connect();
}

static void give_up(void)
{
    // Pause: retrying all the time keeps the radio busy and disturbs the setup network.
    s_num_candidates = 0;
    s_current = -1;
    s_state = State::Failed;
    ESP_LOGW(TAG, "No known network available, scanning again in a minute");
    esp_timer_start_once(s_timer, RETRY_PERIOD_US);
}

// Timer callback: try the pending candidate, or start a new scan.
static void next_step(void*)
{
    if (s_pos < s_num_candidates) {
        try_candidate();
        return;
    }
    bool any_saved = false;
    for (const SavedNetwork& n : s_nets) {
        any_saved |= n.ssid[0] != '\0';
    }
    if (!any_saved) {
        s_state = State::NotConfigured;
        return;
    }
    s_state = State::Searching;
    s_current = -1;
    s_scanning = esp_wifi_scan_start(nullptr, false) == ESP_OK;  // result in on_scan_done
    if (!s_scanning) {
        give_up();
    }
}

static void on_scan_done(void*, esp_event_base_t, int32_t, void*)
{
    if (!s_scanning) {
        return;  // scan started by the web page, it reads the results itself
    }
    s_scanning = false;

    // Records come sorted by signal strength, so candidates are strongest first.
    s_num_candidates = 0;
    s_pos = 0;
    wifi_ap_record_t rec;
    while (esp_wifi_scan_get_ap_record(&rec) == ESP_OK) {
        int i = find_network(reinterpret_cast<const char*>(rec.ssid));
        bool listed = false;  // same network may be seen on several APs/bands
        for (int c = 0; c < s_num_candidates && !listed; c++) {
            listed = s_candidates[c] == i;
        }
        if (i >= 0 && !listed) {
            s_candidates[s_num_candidates++] = i;
        }
    }
    esp_wifi_clear_ap_list();

    if (s_num_candidates > 0) {
        try_candidate();
    } else {
        give_up();
    }
}

static void on_disconnected(void*, esp_event_base_t, int32_t, void*)
{
    if (s_state != State::Connecting && s_state != State::Connected) {
        return;  // we disconnected on purpose
    }
    if (++s_retries <= RETRIES_PER_NETWORK) {
        s_state = State::Connecting;
        esp_wifi_connect();
    } else if (++s_pos < s_num_candidates) {
        try_candidate();
    } else {
        give_up();
    }
}

static void on_got_ip(void*, esp_event_base_t, int32_t, void* data)
{
    auto* event = static_cast<ip_event_got_ip_t*>(data);
    s_state = State::Connected;
    s_retries = 0;
    ESP_LOGI(TAG, "Connected to \"%s\", IP " IPSTR, wifi_ssid(), IP2STR(&event->ip_info.ip));
}

// ---------- public API ----------

void wifi_start(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_ap();
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_cfg));
    esp_wifi_set_storage(WIFI_STORAGE_RAM);  // networks are kept in our own NVS namespace

    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_SCAN_DONE, on_scan_done, nullptr);
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_disconnected, nullptr);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_got_ip, nullptr);

    esp_timer_create_args_t timer = {};
    timer.callback = next_step;
    timer.name = "wifi";
    ESP_ERROR_CHECK(esp_timer_create(&timer, &s_timer));

    // Setup network
    wifi_config_t ap = {};
    strlcpy(reinterpret_cast<char*>(ap.ap.ssid), AP_SSID, sizeof(ap.ap.ssid));
    strlcpy(reinterpret_cast<char*>(ap.ap.password), AP_PASSWORD, sizeof(ap.ap.password));
    ap.ap.max_connection = AP_MAX_CLIENTS;
    ap.ap.authmode = AP_PASSWORD[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    ESP_ERROR_CHECK(esp_wifi_start());
    // Default power save makes the setup network respond slowly (seconds) while
    // the ESP is connected to a router/hotspot. Keep the radio always on.
    esp_wifi_set_ps(WIFI_PS_NONE);
    ESP_LOGI(TAG, "Setup network \"%s\" at http://%s", AP_SSID, AP_IP);

    load_networks();
    next_step(nullptr);
}

bool wifi_connect_to(const char* ssid, const char* pass)
{
    // Slot: same network if known, else a free one, else the oldest.
    int slot = find_network(ssid);
    uint32_t newest = 0;
    for (int i = 0; i < MAX_NETWORKS; i++) {
        newest = s_nets[i].added > newest ? s_nets[i].added : newest;
        if (slot < 0 && !s_nets[i].ssid[0]) {
            slot = i;
        }
    }
    if (slot < 0) {
        slot = 0;
        for (int i = 1; i < MAX_NETWORKS; i++) {
            slot = s_nets[i].added < s_nets[slot].added ? i : slot;
        }
    }
    strlcpy(s_nets[slot].ssid, ssid, sizeof(s_nets[slot].ssid));
    strlcpy(s_nets[slot].pass, pass, sizeof(s_nets[slot].pass));
    s_nets[slot].added = newest + 1;
    if (!save_network(slot)) {
        return false;
    }

    // Drop whatever we were doing and try this network first.
    s_state = State::NotConfigured;  // so the disconnect below doesn't trigger retries
    s_scanning = false;
    esp_timer_stop(s_timer);
    esp_wifi_scan_stop();
    esp_wifi_disconnect();
    s_candidates[0] = slot;
    s_num_candidates = 1;
    s_pos = 0;
    esp_timer_start_once(s_timer, CONNECT_DELAY_US);
    return true;
}

int wifi_scan(WifiNetwork* out, int max)
{
    if (esp_wifi_scan_start(nullptr, true) != ESP_OK) {
        return -1;
    }
    int count = 0;
    wifi_ap_record_t rec;
    while (count < max && esp_wifi_scan_get_ap_record(&rec) == ESP_OK) {
        const char* ssid = reinterpret_cast<const char*>(rec.ssid);
        bool seen = !ssid[0];  // skip hidden networks and duplicates (same name, other band/AP)
        for (int i = 0; i < count && !seen; i++) {
            seen = strcmp(out[i].ssid, ssid) == 0;
        }
        if (!seen) {
            strlcpy(out[count++].ssid, ssid, sizeof(out[0].ssid));
        }
    }
    esp_wifi_clear_ap_list();
    return count;
}

const char* wifi_state(void)
{
    switch (s_state) {
        case State::Searching:  return "searching";
        case State::Connecting: return "connecting";
        case State::Connected:  return "connected";
        case State::Failed:     return "failed";
        default:                return "not_configured";
    }
}

const char* wifi_ssid(void)
{
    return s_current >= 0 ? s_nets[s_current].ssid : "";
}

bool wifi_is_connected(void)
{
    return s_state == State::Connected;
}
