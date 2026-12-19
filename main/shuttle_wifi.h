// Wi-Fi STA bring-up + setup-AP provisioning for the One Oasis shuttle
// display. Ported from note4-bus (bus_wifi) with an added softAP mode.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

// Initializes NVS-free netif+wifi and connects as STA. Blocks up to
// timeout_ms waiting for an IP. Returns ESP_OK on connect, ESP_ERR_TIMEOUT
// otherwise (retry with ShuttleWifiReconnect).
esp_err_t ShuttleWifiStart(const char* ssid, const char* password,
                           uint32_t timeout_ms);

// Blocking reconnect attempt (uses the credentials given to Start).
esp_err_t ShuttleWifiReconnect(uint32_t timeout_ms);

bool ShuttleWifiConnected();

// Setup mode: softAP for the web portal (used when no credentials are
// stored or ap_force is set). Does not connect anywhere.
esp_err_t ShuttleWifiStartAp(const char* ssid, const char* password);

bool ShuttleWifiApActive();

// Current address as a string: STA IP when connected, else the AP address
// (192.168.4.1). Empty string when neither is up.
void ShuttleWifiGetIp(char* out, size_t cap);