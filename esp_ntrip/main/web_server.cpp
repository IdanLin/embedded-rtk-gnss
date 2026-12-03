#include "web_server.h"

#include <cstring>
#include <iterator>

#include "cJSON.h"
#include "config.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "ntrip_client.h"
#include "wifi.h"

static const char* TAG = "web";

// ---------- static files ----------

// Files from web/, embedded into the firmware by main/CMakeLists.txt (EMBED_TXTFILES).
extern const char index_html[] asm("_binary_index_html_start");
extern const char settings_html[] asm("_binary_settings_html_start");
extern const char style_css[] asm("_binary_style_css_start");
extern const char status_js[] asm("_binary_status_js_start");
extern const char settings_js[] asm("_binary_settings_js_start");

struct WebFile {
    const char* uri;
    const char* type;
    const char* data;
};

static const WebFile FILES[] = {
    {"/", "text/html", index_html},
    {"/settings", "text/html", settings_html},
    {"/style.css", "text/css", style_css},
    {"/status.js", "text/javascript", status_js},
    {"/settings.js", "text/javascript", settings_js},
};

static esp_err_t file_get(httpd_req_t* req)
{
    auto* file = static_cast<const WebFile*>(req->user_ctx);
    httpd_resp_set_type(req, file->type);
    return httpd_resp_sendstr(req, file->data);
}

// ---------- JSON helpers ----------

// Read the whole request body and parse it as JSON. nullptr if missing, too big or invalid.
static cJSON* read_json(httpd_req_t* req)
{
    char body[512];
    if (req->content_len == 0 || req->content_len >= sizeof(body)) {
        return nullptr;
    }
    size_t got = 0;
    while (got < req->content_len) {
        int r = httpd_req_recv(req, body + got, req->content_len - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            return nullptr;
        }
        got += r;
    }
    return cJSON_ParseWithLength(body, got);
}

// Send `json` as the reply and free it.
static esp_err_t send_json(httpd_req_t* req, cJSON* json)
{
    char* text = cJSON_PrintUnformatted(json);
    cJSON_Delete(json);
    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_sendstr(req, text);
    cJSON_free(text);
    return err;
    
}

// Read a field of `obj` into `out`. Returns false (and leaves `out` unchanged)
// if the field is missing or has the wrong type.
template <size_t N>
static bool read_string(const cJSON* obj, const char* key, char (&out)[N])
{
    const char* value = cJSON_GetStringValue(cJSON_GetObjectItem(obj, key));
    if (value) strlcpy(out, value, N);
    return value != nullptr;
}

template <typename T>
static bool read_number(const cJSON* obj, const char* key, T& out)
{
    const cJSON* item = cJSON_GetObjectItem(obj, key);
    if (cJSON_IsNumber(item)) out = static_cast<T>(item->valuedouble);
    return cJSON_IsNumber(item);
}

static bool read_bool(const cJSON* obj, const char* key, bool& out)
{
    const cJSON* item = cJSON_GetObjectItem(obj, key);
    if (cJSON_IsBool(item)) out = cJSON_IsTrue(item);
    return cJSON_IsBool(item);
}

// ---------- API ----------

// GET /api/status -> {"wifi":{"state","ssid"},"ntrip":{"state","mount","distance_km","bytes","error"}}
static esp_err_t status_get(httpd_req_t* req)
{
    NtripStatus n = ntrip_status();
    cJSON* root = cJSON_CreateObject();

    cJSON* wifi = cJSON_AddObjectToObject(root, "wifi");
    cJSON_AddStringToObject(wifi, "state", wifi_state());
    cJSON_AddStringToObject(wifi, "ssid", wifi_ssid());

    cJSON* ntrip = cJSON_AddObjectToObject(root, "ntrip");
    cJSON_AddStringToObject(ntrip, "state", n.state);
    cJSON_AddStringToObject(ntrip, "mount", n.mount);
    cJSON_AddNumberToObject(ntrip, "distance_km", n.distance_km);
    cJSON_AddNumberToObject(ntrip, "bytes", n.bytes);
    cJSON_AddStringToObject(ntrip, "error", n.error);

    return send_json(req, root);
}

// GET /api/scan -> ["MyPhone","HomeWifi",...]
static esp_err_t scan_get(httpd_req_t* req)
{
    static WifiNetwork nets[SCAN_MAX_RESULTS];  // static: keep it off the small HTTP task stack
    int n = wifi_scan(nets, SCAN_MAX_RESULTS);
    if (n < 0) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_sendstr(req, "WiFi busy, try again");
    }
    cJSON* list = cJSON_CreateArray();
    for (int i = 0; i < n; i++) {
        cJSON_AddItemToArray(list, cJSON_CreateString(nets[i].ssid));
    }
    return send_json(req, list);
}

// POST /api/wifi  {"ssid":"...","pass":"..."}
static esp_err_t wifi_post(httpd_req_t* req)
{
    char ssid[64] = "";  // larger than allowed, so too long values are detected
    char pass[100] = "";
    cJSON* body = read_json(req);
    read_string(body, "ssid", ssid);
    read_string(body, "pass", pass);  // empty = open network
    cJSON_Delete(body);

    if (!ssid[0] || strlen(ssid) > 32 || strlen(pass) > 64) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid network name or password");
    }
    if (!wifi_connect_to(ssid, pass)) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "could not save");
    }
    return httpd_resp_sendstr(req, "ok");
}

// GET /api/ntrip -> saved NTRIP settings (without the password)
static esp_err_t ntrip_get(httpd_req_t* req)
{
    NtripSettings s = ntrip_get_settings();
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "host", s.host);
    cJSON_AddNumberToObject(root, "port", s.port);
    cJSON_AddStringToObject(root, "user", s.user);
    cJSON_AddStringToObject(root, "mount", s.mount);
    cJSON_AddNumberToObject(root, "lat", s.lat);
    cJSON_AddNumberToObject(root, "lon", s.lon);
    return send_json(req, root);
}

// POST /api/ntrip  Start/Stop: {"running":bool}
//                  Settings:   {"host","port","user","pass","mount","lat","lon"}
// Fields that are not sent keep their value.
static esp_err_t ntrip_post(httpd_req_t* req)
{
    cJSON* body = read_json(req);
    if (!body) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid JSON");
    }

    bool running;
    if (read_bool(body, "running", running)) {
        ntrip_set_running(running);
    }

    const char* error = nullptr;
    if (cJSON_HasObjectItem(body, "host")) {  // the settings form was sent
        NtripSettings s = ntrip_get_settings();
        char pass[sizeof(s.pass)] = "";
        read_string(body, "host", s.host);
        read_string(body, "user", s.user);
        read_string(body, "mount", s.mount);
        read_string(body, "pass", pass);
        read_number(body, "port", s.port);
        read_number(body, "lat", s.lat);
        read_number(body, "lon", s.lon);
        if (pass[0]) {
            strlcpy(s.pass, pass, sizeof(s.pass));  // empty = keep the saved password
        }

        if (!s.host[0] || s.port < 1 || s.port > 65535) {
            error = "invalid caster or port";
        } else if (!ntrip_set_settings(s)) {
            error = "could not save";
        }
    }
    cJSON_Delete(body);

    if (error) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, error);
    }
    return httpd_resp_sendstr(req, "ok");
}

static const httpd_uri_t ROUTES[] = {
    {.uri = "/api/status", .method = HTTP_GET, .handler = status_get, .user_ctx = nullptr},
    {.uri = "/api/scan", .method = HTTP_GET, .handler = scan_get, .user_ctx = nullptr},
    {.uri = "/api/wifi", .method = HTTP_POST, .handler = wifi_post, .user_ctx = nullptr},
    {.uri = "/api/ntrip", .method = HTTP_GET, .handler = ntrip_get, .user_ctx = nullptr},
    {.uri = "/api/ntrip", .method = HTTP_POST, .handler = ntrip_post, .user_ctx = nullptr},
};

// ---------- server ----------

void web_server_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;  // phones open many connections; reuse the oldest
    config.max_uri_handlers = std::size(FILES) + std::size(ROUTES);
    config.stack_size = 6144;

    httpd_handle_t server = nullptr;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server");
        return;
    }

    for (const WebFile& file : FILES) {
        httpd_uri_t route = {.uri = file.uri, .method = HTTP_GET, .handler = file_get,
                             .user_ctx = const_cast<WebFile*>(&file)};
        httpd_register_uri_handler(server, &route);
    }
    for (const httpd_uri_t& route : ROUTES) {
        httpd_register_uri_handler(server, &route);
    }
}
