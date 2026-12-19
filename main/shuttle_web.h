// Web settings portal + GitHub-release OTA for the One Oasis shuttle board.
#pragma once

#include "shuttle_config.h"

struct ShuttleWebHooks {
    void (*refresh_now)();
};

// Start the HTTP server (port 80, all interfaces — STA IP or the setup AP's
// 192.168.4.1). Saving from the web writes NVS and reboots the device (same
// path as shuttle-save + shuttle-reboot).
void ShuttleWebStart(ShuttleConfig* config, ShuttleWebHooks hooks);