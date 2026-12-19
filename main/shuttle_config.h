// NVS-backed configuration + serial console provisioning for the
// One Oasis shuttle display.
#pragma once

#include "esp_err.h"

struct ShuttleConfig {
    char ssid[33] = {};
    char password[65] = {};
    int refresh_min = 10;         // display refresh interval, 1..120 minutes
    char schedule_url[160] = {};  // optional remote JSON timetable override
    int tz_offset_h = 8;          // local UTC offset in hours (Macau = 8)
    int flip = 0;                 // 1 = display rotated 180 degrees
    int ap_force = 0;             // 1 = force setup AP on next boot
    int auto_update = 0;          // 1 = auto-install newer GitHub releases
};

esp_err_t ShuttleConfigLoad(ShuttleConfig* out);
esp_err_t ShuttleConfigSave(const ShuttleConfig& config);
bool ShuttleConfigComplete(const ShuttleConfig& config);

// Starts a console REPL task (non-blocking): shuttle-set / shuttle-save /
// shuttle-show / shuttle-now / shuttle-reboot.
struct ShuttleConsoleHooks {
    void (*refresh_now)();
};

void ShuttleConfigRegisterConsole(ShuttleConfig* config,
                                  ShuttleConsoleHooks hooks);
