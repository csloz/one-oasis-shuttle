// Web settings portal + GitHub-release OTA for the One Oasis shuttle board.
#pragma once

#include <stdbool.h>

#include "shuttle_config.h"

struct ShuttleWebHooks {
    void (*refresh_now)();
};

// Start the HTTP server (port 80, all interfaces — STA IP or the setup AP's
// 192.168.4.1). Saving from the web writes NVS and reboots the device (same
// path as shuttle-save + shuttle-reboot).
void ShuttleWebStart(ShuttleConfig* config, ShuttleWebHooks hooks);

// Auto-update tick for the main loop — call when config.auto_update is set
// and Wi-Fi is up. Checks GitHub at most once per hour; when a release
// newer than the running firmware exists, starts the OTA (the board
// reboots into it on success). Safety rails: skipped when the battery is
// below 20% and not charging; 6-hour backoff after a failed OTA; manual
// updating stays available at all times. Returns true when an update was
// started.
bool ShuttleAutoUpdateTick();
