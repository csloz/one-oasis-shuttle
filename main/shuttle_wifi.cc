#include "shuttle_wifi.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

namespace {

constexpr const char* kTag = "shuttle.wifi";
constexpr int kConnectedBit = BIT0;
constexpr int kGotIpBit = BIT1;

EventGroupHandle_t g_events = nullptr;
char g_ssid[33] = {};
char g_pass[65] = {};
bool g_wifi_inited = false;
bool g_sta_mode = false;  // false while running as setup AP only
bool g_ap_active = false;

void EventHandler(void* arg, esp_event_base_t base, int32_t id, void* data) {
    if (!g_sta_mode) {
        return;  // setup-AP mode: no STA connect/retry churn
    }
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        // The handler already connects; callers must not connect again.
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(g_events, kConnectedBit | kGotIpBit);
        ESP_LOGW(kTag, "disconnected; will retry on next ShuttleWifiReconnect");
        if (esp_wifi_connect() != ESP_OK) {
            ESP_LOGW(kTag, "reconnect attempt failed");
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        auto* event = static_cast<ip_event_got_ip_t*>(data);
        ESP_LOGI(kTag, "got ip " IPSTR, IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(g_events, kConnectedBit | kGotIpBit);
    }
}

esp_err_t Connect(uint32_t timeout_ms) {
    if (g_ssid[0] == '\0') {
        return ESP_ERR_INVALID_STATE;
    }
    wifi_config_t cfg = {};
    std::strncpy(reinterpret_cast<char*>(cfg.sta.ssid), g_ssid,
                 sizeof(cfg.sta.ssid));
    std::strncpy(reinterpret_cast<char*>(cfg.sta.password), g_pass,
                 sizeof(cfg.sta.password));
    cfg.sta.threshold.authmode = WIFI_AUTH_WPA_PSK;
    const esp_err_t cfg_err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (cfg_err != ESP_OK) {
        // ESP_ERR_WIFI_STATE: a connect is in flight (the DISCONNECTED
        // handler retries on its own). Keep the in-flight credentials and
        // let the caller retry later — never abort here or flaky-AP boards
        // reboot-loop.
        ESP_LOGW(kTag, "set_config deferred (%s); connect already in flight",
                 esp_err_to_name(cfg_err));
        return cfg_err;
    }
    xEventGroupClearBits(g_events, kConnectedBit | kGotIpBit);
    if (esp_wifi_connect() != ESP_OK) {
        ESP_LOGD(kTag, "esp_wifi_connect returned in-flight/error; waiting");
    }
    const EventBits_t bits = xEventGroupWaitBits(
        g_events, kGotIpBit, pdFALSE, pdFALSE, pdMS_TO_TICKS(timeout_ms));
    return (bits & kGotIpBit) ? ESP_OK : ESP_ERR_TIMEOUT;
}

void EnsureWifiInited() {
    if (g_wifi_inited) {
        return;
    }
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    g_events = xEventGroupCreate();
    ESP_ERROR_CHECK(g_events ? ESP_OK : ESP_ERR_NO_MEM);

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                               EventHandler, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                               EventHandler, nullptr));

    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    g_wifi_inited = true;
}

}  // namespace

esp_err_t ShuttleWifiStart(const char* ssid, const char* password,
                           uint32_t timeout_ms) {
    std::snprintf(g_ssid, sizeof(g_ssid), "%s", ssid);
    std::snprintf(g_pass, sizeof(g_pass), "%s", password);

    EnsureWifiInited();
    g_sta_mode = true;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    return Connect(timeout_ms);
}

esp_err_t ShuttleWifiReconnect(uint32_t timeout_ms) {
    if (!g_sta_mode) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!ShuttleWifiConnected()) {
        return Connect(timeout_ms);
    }
    return ESP_OK;
}

bool ShuttleWifiConnected() {
    if (g_events == nullptr || !g_sta_mode) {
        return false;
    }
    return (xEventGroupGetBits(g_events) & kConnectedBit) != 0;
}

esp_err_t ShuttleWifiStartAp(const char* ssid, const char* password) {
    EnsureWifiInited();
    g_sta_mode = false;
    esp_netif_create_default_wifi_ap();

    wifi_config_t ap = {};
    std::strncpy(reinterpret_cast<char*>(ap.ap.ssid), ssid, sizeof(ap.ap.ssid));
    ap.ap.ssid_len = static_cast<uint8_t>(std::strlen(ssid));
    std::strncpy(reinterpret_cast<char*>(ap.ap.password), password,
                 sizeof(ap.ap.password));
    ap.ap.channel = 1;
    ap.ap.max_connection = 4;
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    ESP_ERROR_CHECK(esp_wifi_start());
    g_ap_active = true;
    ESP_LOGI(kTag, "setup AP '%s' up (portal at 192.168.4.1)", ssid);
    return ESP_OK;
}

bool ShuttleWifiApActive() {
    return g_ap_active;
}

void ShuttleWifiGetIp(char* out, size_t cap) {
    out[0] = '\0';
    if (cap == 0) {
        return;
    }
    const char* keys[] = {"WIFI_STA_DEF", "WIFI_AP_DEF"};
    for (const char* key : keys) {
        esp_netif_t* netif = esp_netif_get_handle_from_ifkey(key);
        if (netif == nullptr) {
            continue;
        }
        esp_netif_ip_info_t ip = {};
        if (esp_netif_get_ip_info(netif, &ip) != ESP_OK) {
            continue;
        }
        if (ip.ip.addr == 0) {
            continue;
        }
        std::snprintf(out, cap, IPSTR, IP2STR(&ip.ip));
        return;
    }
}