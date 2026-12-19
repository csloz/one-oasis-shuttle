// One Oasis shuttle display — main application.
//
// NOTE4C 4-color board: paints all three shuttle timetables (Macau /
// Taipa / Cotai) with an overall next-bus banner, repaints every
// refresh_min (default 10) with the current time, SNTP clock, Wi-Fi STA +
// setup AP, web portal, GitHub-release OTA. After the last evening bus it
// paints the next service day and deep-sleeps until its first bus.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "esp_log.h"
#include "esp_sntp.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#include "shuttle_config.h"
#include "shuttle_display.h"
#include "shuttle_power.h"
#include "shuttle_schedule.h"
#include "shuttle_web.h"
#include "shuttle_wifi.h"
#include "version.h"
#include "zectrix_epd.h"

namespace {

constexpr const char* kTag = "shuttle";
constexpr int kRefreshBit = BIT0;

ShuttleConfig g_config;
zectrix_epd_handle_t g_epd = nullptr;
EventGroupHandle_t g_loop_events = nullptr;
char g_updated[8] = "--:--";   // last successful paint time, "HH:MM"
char g_last_status[24] = "";   // repaint only on status transitions

void NotifyRefresh() {
    if (g_loop_events != nullptr) {
        xEventGroupSetBits(g_loop_events, kRefreshBit);
    }
}

void SntpInit() {
    // POSIX TZ: the offset is west-positive, so Macau (UTC+8) is "UTC-8".
    char tz[16];  // room for "UTC" + any int + NUL (format-truncation)
    std::snprintf(tz, sizeof(tz), "UTC%d", -g_config.tz_offset_h);
    setenv("TZ", tz, 1);
    tzset();
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    // pool.ntp.org may never sync on this network; aliyun first.
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "pool.ntp.org");
    esp_sntp_setservername(2, "time.google.com");
    esp_sntp_init();
}

bool TimeValid() {
    const time_t now = time(nullptr);
    return now > 1704067200;  // 2024-01-01: anything earlier = not synced
}

void FillBoard(BoardState* st) {
    std::memset(st, 0, sizeof(*st));
    st->wifi = ShuttleWifiConnected();
    ShuttleWifiGetIp(st->ip, sizeof(st->ip));
    time_t now = time(nullptr);
    struct tm local = {};
    localtime_r(&now, &local);
    st->time_valid = TimeValid();
    if (st->time_valid) {
        std::strftime(st->time_str, sizeof(st->time_str), "%H:%M", &local);
        std::strftime(st->date_str, sizeof(st->date_str), "%a %d %b", &local);
    }
    st->now = local;  // schedule math (banner + per-route columns) uses this
    ScheduleComputeNext(&local, &st->next);
    ShuttlePowerRead(&st->pwr);
    std::snprintf(st->updated_str, sizeof(st->updated_str), "%.7s", g_updated);
}

void UpdateOnce() {
    if (g_config.schedule_url[0] != '\0') {
        const esp_err_t err = ScheduleFetchRemote(g_config.schedule_url);
        if (err != ESP_OK) {
            ESP_LOGW(kTag, "schedule fetch failed (%s); keeping current",
                     esp_err_to_name(err));
        }
    }
    BoardState st;
    FillBoard(&st);
    if (st.time_valid) {
        std::snprintf(g_updated, sizeof(g_updated), "%.7s", st.time_str);
        std::snprintf(st.updated_str, sizeof(st.updated_str), "%.7s",
                      g_updated);
    }
    ShuttleRenderBoard(st);
    ShuttleDisplayPaint();
}

// Paint a status line (e.g. "wifi down, retrying"), but only when the
// status CHANGED — a 4-color refresh costs ~15 s, no repaint spam.
void PaintStatus(const char* status) {
    if (std::strcmp(status, g_last_status) == 0) {
        return;
    }
    std::snprintf(g_last_status, sizeof(g_last_status), "%s", status);
    BoardState st;
    FillBoard(&st);
    ShuttleRenderBoard(st);
    ShuttleDisplayPaint();
}

// Night mode: after the last evening bus the board has painted the next
// service day's schedule; deep-sleep until ~20 min before its first bus
// instead of waking every refresh_min all night. Returns false (keep the
// normal cycle) when it is not night, Wi-Fi or the clock is not ready, or
// no future service is known. esp_deep_sleep does not return.
constexpr int kNightWakeMarginSec = 20 * 60;    // wake before the first bus
constexpr int64_t kNightSleepMinSec = 30 * 60;  // clock-skew safety clamps
constexpr int64_t kNightSleepMaxSec = 14 * 3600;

bool NightSleepIfDue() {
    if (!ShuttleWifiConnected() || !TimeValid()) {
        return false;
    }
    BoardState st;
    FillBoard(&st);
    if (st.next.found_today || !st.next.found_future) {
        return false;  // still service today — or nothing known at all
    }
    // First bus of the next service day, minus the wake margin.
    struct tm target = st.now;
    target.tm_mday += st.next.days_ahead;
    target.tm_hour = st.next.future_minute / 60;
    target.tm_min = st.next.future_minute % 60;
    target.tm_sec = 0;
    const time_t wake = mktime(&target) - kNightWakeMarginSec;
    int64_t sleep_s = static_cast<int64_t>(wake) -
                      static_cast<int64_t>(time(nullptr));
    if (sleep_s < kNightSleepMinSec) sleep_s = kNightSleepMinSec;
    if (sleep_s > kNightSleepMaxSec) sleep_s = kNightSleepMaxSec;
    char first_str[8];
    ScheduleMinuteString(st.next.future_minute, first_str, sizeof(first_str));
    ESP_LOGI(kTag, "night mode: %.1f h sleep, first bus %s %s",
             sleep_s / 3600.0, first_str,
             ScheduleRouteName(st.next.future_route_index));
    esp_deep_sleep(sleep_s * 1000000LL);  // does not return
    return true;                          // unreachable; quiets compilers
}

}  // namespace

extern "C" void app_main() {
    ESP_LOGI(kTag, "one-oasis-shuttle %s (NOTE4C 4-color)", SHUTTLE_VERSION);
    ShuttlePowerLatchOn();  // battery rail first; everything else follows

    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(ShuttleConfigLoad(&g_config));

    ShuttleConsoleHooks hooks = {};
    hooks.refresh_now = NotifyRefresh;
    ShuttleConfigRegisterConsole(&g_config, hooks);

    zectrix_epd_config_t epd_cfg = {};
    zectrix_epd_get_default_config(&epd_cfg);
    epd_cfg.panel_4color = true;
    epd_cfg.busy_timeout_ms = 60000;  // 4-color BUSY windows run long
    ESP_ERROR_CHECK(zectrix_epd_new(&epd_cfg, &g_epd));
    ShuttleDisplayInit(g_epd);
    ShuttleDisplaySetFlip(g_config.flip != 0);

    g_loop_events = xEventGroupCreate();
    ShuttlePowerInit();
    ScheduleLoadEmbedded();

    // No boot splash: every 4-colour paint costs ~15 s, so the board goes
    // straight from power-on to the departures board (one refresh instead
    // of two). SETUP MODE below is the only splash left — it is the only
    // way to learn the provisioning AP credentials.

    ShuttleWebHooks web_hooks = {};
    web_hooks.refresh_now = NotifyRefresh;

    if (!ShuttleConfigComplete(g_config) || g_config.ap_force != 0) {
        // Provisioning: setup AP + web portal, no STA.
        ShuttleRenderSplash("SETUP MODE", "AP: OneOasis-Shuttle",
                            "pw: oasis1234  http://192.168.4.1");
        ShuttleDisplayPaint();
        ESP_ERROR_CHECK(ShuttleWifiStartAp("OneOasis-Shuttle", "oasis1234"));
        ShuttleWebStart(&g_config, web_hooks);
        ESP_LOGW(kTag, "provisioning: join 'OneOasis-Shuttle', open "
                       "http://192.168.4.1");
        // The portal saves + reboots by itself; poll NVS so a console
        // shuttle-save also transitions without a manual reboot command.
        for (;;) {
            vTaskDelay(pdMS_TO_TICKS(5000));
            ShuttleConfig reloaded;
            ShuttleConfigLoad(&reloaded);
            if (ShuttleConfigComplete(reloaded)) {
                ESP_LOGI(kTag, "credentials appeared; rebooting into STA");
                esp_restart();
            }
        }
    }

    const esp_err_t wifi =
        ShuttleWifiStart(g_config.ssid, g_config.password, 30000);
    ShuttleWebStart(&g_config, web_hooks);
    if (wifi != ESP_OK) {
        // No splash here either: the board's status strip shows the
        // offline state on the first paint, and the loop keeps retrying.
        ESP_LOGW(kTag, "wifi connect failed (%s); retrying in background",
                 esp_err_to_name(wifi));
    } else {
        SntpInit();
        // Sync often completes AFTER this window; the first paint may show
        // NO TIME SYNC and corrects itself on the next cycle.
        for (int i = 0; i < 50; i++) {
            if (esp_sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(200));
        }
        ESP_LOGI(kTag, "sntp wait done (status %d)",
                 esp_sntp_get_sync_status());
    }

    UpdateOnce();
    for (;;) {
        if (NightSleepIfDue()) {
            continue;  // deep sleep was rejected; re-evaluate next cycle
        }
        const TickType_t wait = ShuttleWifiConnected()
            ? pdMS_TO_TICKS(g_config.refresh_min * 60 * 1000)
            : pdMS_TO_TICKS(30000);  // retry cadence while offline
        xEventGroupWaitBits(g_loop_events, kRefreshBit, pdTRUE, pdFALSE,
                            wait);
        if (!ShuttleWifiConnected()) {
            PaintStatus("wifi down, retrying");
            (void)ShuttleWifiReconnect(15000);
            continue;
        }
        if (g_last_status[0] != '\0') {
            g_last_status[0] = '\0';  // wifi is back; next outage repaints
        }
        if (g_config.auto_update && ShuttleAutoUpdateTick()) {
            continue;  // OTA started; the board reboots into the new firmware
        }
        UpdateOnce();
    }
}
