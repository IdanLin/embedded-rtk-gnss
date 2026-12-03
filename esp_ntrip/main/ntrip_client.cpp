#include "ntrip_client.h"

#include <cerrno>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "config.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include "mbedtls/base64.h"
#include "nvs.h"
#include "wifi.h"

static const char* TAG = "ntrip";
static constexpr uart_port_t RTCM_UART = static_cast<uart_port_t>(RTCM_UART_NUM);

static NtripSettings s_settings;
static NtripStatus s_status = {"not_configured", "", -1, 0, ""};
static volatile bool s_restart = false;  // settings changed or stopped: drop the connection
static volatile bool s_running = true;   // Start/Stop buttons; streaming starts by default
static bool s_station_found = false;     // nearest station chosen; search again only when needed

// ---------- settings ----------

static void load_settings(void)
{
    // Defaults from config.h, replaced by the saved settings if there are any.
    strlcpy(s_settings.host, NTRIP_DEFAULT_HOST, sizeof(s_settings.host));
    strlcpy(s_settings.user, NTRIP_DEFAULT_USER, sizeof(s_settings.user));
    strlcpy(s_settings.pass, NTRIP_DEFAULT_PASS, sizeof(s_settings.pass));
    strlcpy(s_settings.mount, NTRIP_DEFAULT_MOUNT, sizeof(s_settings.mount));
    s_settings.port = NTRIP_DEFAULT_PORT;

    nvs_handle_t nvs;
    size_t size = sizeof(s_settings);
    if (nvs_open("ntrip", NVS_READONLY, &nvs) == ESP_OK) {
        nvs_get_blob(nvs, "settings", &s_settings, &size);
        nvs_close(nvs);
    }
}

bool ntrip_set_settings(const NtripSettings& settings)
{
    nvs_handle_t nvs;
    if (nvs_open("ntrip", NVS_READWRITE, &nvs) != ESP_OK) {
        return false;
    }
    bool ok = nvs_set_blob(nvs, "settings", &settings, sizeof(settings)) == ESP_OK &&
              nvs_commit(nvs) == ESP_OK;
    nvs_close(nvs);
    if (ok) {
        s_settings = settings;
        s_station_found = false;  // position or caster may have changed
        s_restart = true;
    }
    return ok;
}

NtripSettings ntrip_get_settings(void) { return s_settings; }
NtripStatus ntrip_status(void) { return s_status; }

void ntrip_set_running(bool running)
{
    s_running = running;
    s_restart = true;
    s_status.state = running ? "starting" : "stopped";  // visible right away; the task takes over from here
}

static void set_state(const char* state, const char* error = "")
{
    if (s_status.state != state || strcmp(s_status.error, error) != 0) {
        ESP_LOGI(TAG, "%s %s", state, error);
    }
    s_status.state = state;
    strlcpy(s_status.error, error, sizeof(s_status.error));
}

// Sleep up to `seconds`, waking early if the settings change.
static void sleep_s(int seconds)
{
    for (int i = 0; i < seconds && !s_restart; i++) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

// ---------- socket reading ----------

struct Reader {
    explicit Reader(int s) : sock(s) {}
    int sock;
    char buf[512];
    int pos = 0;
    int len = 0;
};

// Make sure there is unread data. False if the connection closed,
// stayed silent for NTRIP_TIMEOUT_S, or the settings changed.
static bool fill(Reader& r)
{
    for (int idle = 0; r.pos == r.len;) {
        if (s_restart) {
            return false;
        }
        int n = recv(r.sock, r.buf, sizeof(r.buf), 0);  // returns after at most 1s (SO_RCVTIMEO)
        if (n > 0) {
            r.pos = 0;
            r.len = n;
        } else if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK) || ++idle >= NTRIP_TIMEOUT_S) {
            return false;
        }
    }
    return true;
}

// Read one text line without "\r\n" (cut to fit). False if no complete line came.
static bool read_line(Reader& r, char* line, size_t size)
{
    size_t n = 0;
    while (fill(r)) {
        char c = r.buf[r.pos++];
        if (c == '\n') {
            line[n] = '\0';
            return true;
        }
        if (c != '\r' && n + 1 < size) {
            line[n++] = c;
        }
    }
    line[n] = '\0';
    return false;
}

// ---------- NTRIP protocol ----------

// Connect to the caster and send "GET /<path>" with our login. Returns the socket, or -1.
static int send_request(const char* path)
{
    addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* addr = nullptr;
    char port[8];
    snprintf(port, sizeof(port), "%d", s_settings.port);
    if (getaddrinfo(s_settings.host, port, &hints, &addr) != 0 || !addr) {
        set_state("error", "caster address not found");
        return -1;
    }
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    bool connected = sock >= 0 && connect(sock, addr->ai_addr, addr->ai_addrlen) == 0;
    freeaddrinfo(addr);
    if (!connected) {
        if (sock >= 0) close(sock);
        set_state("error", "cannot connect to caster");
        return -1;
    }
    timeval timeout = {1, 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    char login[sizeof(s_settings.user) + sizeof(s_settings.pass)];
    unsigned char auth[100];
    size_t auth_len = 0;
    snprintf(login, sizeof(login), "%s:%s", s_settings.user, s_settings.pass);
    mbedtls_base64_encode(auth, sizeof(auth), &auth_len,
                          reinterpret_cast<const unsigned char*>(login), strlen(login));

    char request[384];
    int len = snprintf(request, sizeof(request),
                       "GET /%s HTTP/1.0\r\n"
                       "Host: %s:%d\r\n"
                       "User-Agent: NTRIP ESP32Client/1.0\r\n"
                       "Authorization: Basic %s\r\n"
                       "\r\n",
                       path, s_settings.host, s_settings.port, auth);
    send(sock, request, len, 0);
    return sock;
}

// Read the reply's first line into `line`; it must contain "200"
// ("ICY 200 OK", "SOURCETABLE 200 OK", "HTTP/1.x 200 OK"). Skips HTTP headers.
static bool read_reply(Reader& r, char* line, size_t size)
{
    if (!read_line(r, line, size)) {
        set_state("error", "no reply from caster");
        return false;
    }
    if (!strstr(line, " 200")) {
        set_state("error", line);  // e.g. "HTTP/1.1 401 Unauthorized"
        return false;
    }
    if (strncmp(line, "HTTP", 4) == 0) {
        char header[128];
        while (read_line(r, header, sizeof(header)) && header[0]) {
        }
    }
    return true;
}

static double distance_km(double lat1, double lon1, double lat2, double lon2)
{
    constexpr double EARTH_RADIUS_KM = 6371;
    constexpr double RAD = M_PI / 180;
    double x = (lon2 - lon1) * RAD * cos((lat1 + lat2) / 2 * RAD);
    double y = (lat2 - lat1) * RAD;
    return EARTH_RADIUS_KM * sqrt(x * x + y * y);
}

// Split s at `sep` in place. The last field keeps the rest of the line.
static int split(char* s, char sep, char** fields, int max)
{
    int n = 0;
    fields[n++] = s;
    for (; *s && n < max; s++) {
        if (*s == sep) {
            *s = '\0';
            fields[n++] = s + 1;
        }
    }
    return n;
}

// Download the sourcetable and choose the RTCM 3 station closest to our position.
static bool find_nearest_station(void)
{
    if (s_settings.lat == 0 && s_settings.lon == 0) {
        set_state("error", "enter your position or a mountpoint");
        return false;
    }
    set_state("finding_station");
    int sock = send_request("");
    if (sock < 0) {
        return false;
    }
    Reader r(sock);
    char line[512];
    double best = INFINITY;
    if (read_reply(r, line, sizeof(line))) {
        while (read_line(r, line, sizeof(line)) && strncmp(line, "ENDSOURCETABLE", 14) != 0) {
            // STR;mountpoint;identifier;format;format-details;carrier;nav-system;network;country;lat;lon;...
            char* f[11];
            if (strncmp(line, "STR;", 4) != 0 || split(line, ';', f, 11) < 11 ||
                strncasecmp(f[3], "RTCM", 4) != 0 || !strchr(f[3], '3')) {
                continue;
            }
            double d = distance_km(s_settings.lat, s_settings.lon, atof(f[9]), atof(f[10]));
            if (d < best) {
                best = d;
                strlcpy(s_status.mount, f[1], sizeof(s_status.mount));
            }
        }
        if (best == INFINITY) {
            set_state("error", "no RTCM 3 station in sourcetable");
        }
    }
    close(sock);
    s_status.distance_km = best;
    return best != INFINITY;
}

// Send our position as an NMEA GGA sentence (needed by network/VRS mountpoints).
static void send_gga(int sock)
{
    if (s_settings.lat == 0 && s_settings.lon == 0) {
        return;  // no position entered
    }
    double lat = fabs(s_settings.lat);
    double lon = fabs(s_settings.lon);
    char body[100];
    snprintf(body, sizeof(body), "GPGGA,000000.00,%02d%08.5f,%c,%03d%08.5f,%c,1,12,1.0,0.0,M,0.0,M,,",
             (int)lat, (lat - (int)lat) * 60, s_settings.lat >= 0 ? 'N' : 'S',
             (int)lon, (lon - (int)lon) * 60, s_settings.lon >= 0 ? 'E' : 'W');
    uint8_t checksum = 0;
    for (const char* p = body; *p; p++) {
        checksum ^= *p;
    }
    char gga[120];
    int len = snprintf(gga, sizeof(gga), "$%s*%02X\r\n", body, checksum);
    send(sock, gga, len, 0);
}

// One connection: pick a station, connect, forward RTCM until something fails.
// Returns true if RTCM data was received.
static bool run_session(void)
{
    if (s_settings.mount[0]) {
        strlcpy(s_status.mount, s_settings.mount, sizeof(s_status.mount));
        s_status.distance_km = -1;
    } else if (!s_station_found) {
        s_station_found = find_nearest_station();
        if (!s_station_found) {
            return false;
        }
    }

    set_state("connecting");
    int sock = send_request(s_status.mount);
    if (sock < 0) {
        return false;
    }
    uint32_t bytes_before = s_status.bytes;
    Reader r(sock);
    char line[128];
    if (read_reply(r, line, sizeof(line))) {
        if (strncmp(line, "SOURCETABLE", 11) == 0) {
            set_state("error", "mountpoint not found");  // caster answers unknown mountpoints with its table
            s_station_found = false;                      // station gone: choose again next time
        } else {
            send_gga(sock);
            int64_t last_gga = esp_timer_get_time();
            set_state("streaming");
            while (fill(r)) {
                uart_write_bytes(RTCM_UART, r.buf + r.pos, r.len - r.pos);
                s_status.bytes += r.len - r.pos;
                r.pos = r.len;
                if (esp_timer_get_time() - last_gga >= GGA_PERIOD_S * 1'000'000LL) {
                    send_gga(sock);
                    last_gga = esp_timer_get_time();
                }
            }
            if (!s_restart) {
                set_state("error", "connection lost");
            }
        }
    }
    close(sock);
    return s_status.bytes > bytes_before;
}

static void ntrip_task(void*)
{
    int delay_s = NTRIP_RECONNECT_DELAY_S;
    for (;;) {
        s_restart = false;
        if (!s_running) {
            set_state("stopped");
            sleep_s(1);
        } else if (!s_settings.host[0]) {
            set_state("not_configured");
            sleep_s(1);
        } else if (!wifi_is_connected()) {
            set_state("waiting_wifi");
            sleep_s(1);
        } else if (run_session()) {
            delay_s = NTRIP_RECONNECT_DELAY_S;  // it worked: next time reconnect quickly
            sleep_s(delay_s);
        } else {
            sleep_s(delay_s);
            delay_s = std::min(delay_s * 2, NTRIP_MAX_RECONNECT_DELAY_S);
        }
    }
}

void ntrip_start(void)
{
    uart_config_t uart = {};
    uart.baud_rate = RTCM_UART_BAUD;
    uart.data_bits = UART_DATA_8_BITS;
    uart.parity = UART_PARITY_DISABLE;
    uart.stop_bits = UART_STOP_BITS_1;
    uart.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    uart.source_clk = UART_SCLK_DEFAULT;
    ESP_ERROR_CHECK(uart_driver_install(RTCM_UART, 256, 4096, 0, nullptr, 0));
    ESP_ERROR_CHECK(uart_param_config(RTCM_UART, &uart));
    ESP_ERROR_CHECK(uart_set_pin(RTCM_UART, RTCM_UART_TX_PIN, -1, -1, -1));

    load_settings();
    xTaskCreate(ntrip_task, "ntrip", NTRIP_TASK_STACK, nullptr, NTRIP_TASK_PRIORITY, nullptr);
}
