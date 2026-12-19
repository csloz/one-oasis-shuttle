#include "shuttle_schedule.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <string>

#include "cJSON.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"

namespace {

constexpr const char* kTag = "sched";

ShuttleDeparture g_active[SCHEDULE_MAX];
int g_count = 0;
bool g_remote = false;
char g_effective[24] = "embedded";

esp_err_t OnHttpData(esp_http_client_event_t* event) {
    if (event->event_id == HTTP_EVENT_ON_DATA && event->user_data) {
        static_cast<std::string*>(event->user_data)->append(
            static_cast<const char*>(event->data), event->data_len);
    }
    return ESP_OK;
}

uint8_t DaysMask(const char* s) {
    if (s == nullptr) return SCHED_DAYS_ALL;
    if (strcasecmp(s, "daily") == 0 || strcasecmp(s, "all") == 0) {
        return SCHED_DAYS_ALL;
    }
    if (strcasecmp(s, "mon-fri") == 0 || strcasecmp(s, "weekdays") == 0 ||
        strcasecmp(s, "weekday") == 0) {
        return SCHED_DAYS_WEEKDAYS;
    }
    return SCHED_DAYS_ALL;
}

bool ParseTime(const char* s, int* minute) {
    int h = 0, m = 0;
    if (s == nullptr || sscanf(s, "%d:%d", &h, &m) != 2) return false;
    if (h < 0 || h > 23 || m < 0 || m > 59) return false;
    *minute = h * 60 + m;
    return true;
}

}  // namespace

void ScheduleLoadEmbedded() {
    g_count = 0;
    for (const auto& d : kShuttleSchedule) {
        if (g_count >= SCHEDULE_MAX) break;
        g_active[g_count] = d;
        g_count++;
    }
    std::sort(g_active, g_active + g_count,
              [](const ShuttleDeparture& a, const ShuttleDeparture& b) {
                  return a.minute < b.minute;
              });
    g_remote = false;
    snprintf(g_effective, sizeof(g_effective), "embedded");
    ESP_LOGI(kTag, "embedded schedule loaded: %d departures", g_count);
}

esp_err_t ScheduleFetchRemote(const char* url) {
    if (url == nullptr || url[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    std::string body;
    esp_http_client_config_t config = {};
    config.url = url;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.timeout_ms = 10000;
    config.buffer_size = 4096;
    config.event_handler = OnHttpData;
    config.user_data = &body;
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == nullptr) {
        return ESP_FAIL;
    }
    esp_http_client_set_header(client, "User-Agent", "one-oasis-shuttle");
    const esp_err_t perform = esp_http_client_perform(client);
    esp_err_t result = ESP_FAIL;
    if (perform == ESP_OK) {
        const int status = esp_http_client_get_status_code(client);
        if (status != 200 || body.empty()) {
            ESP_LOGW(kTag, "schedule fetch http %d (%zu bytes)", status,
                     body.size());
        } else {
            cJSON* root = cJSON_Parse(body.c_str());
            if (root == nullptr) {
                ESP_LOGW(kTag, "schedule JSON parse failed");
            } else {
                ShuttleDeparture parsed[SCHEDULE_MAX];
                int n = 0;
                const cJSON* deps = cJSON_GetObjectItem(root, "departures");
                const cJSON* item = cJSON_IsArray(deps) ? deps->child : nullptr;
                for (; item != nullptr && n < SCHEDULE_MAX;
                     item = item->next) {
                    const cJSON* t = cJSON_GetObjectItem(item, "time");
                    int minute = 0;
                    if (!cJSON_IsString(t) || !ParseTime(cJSON_GetStringValue(t), &minute)) {
                        continue;
                    }
                    const cJSON* d = cJSON_GetObjectItem(item, "days");
                    const cJSON* code = cJSON_GetObjectItem(item, "code");
                    const cJSON* special = cJSON_GetObjectItem(item, "special");
                    ShuttleDeparture& e = parsed[n];
                    e.minute = minute;
                    e.days = DaysMask(cJSON_IsString(d) ? cJSON_GetStringValue(d) : nullptr);
                    e.flags = (cJSON_IsTrue(special)) ? SCHED_FLAG_SPECIAL : 0;
                    snprintf(e.code, sizeof(e.code), "%.7s",
                             cJSON_IsString(code) ? cJSON_GetStringValue(code) : "");
                    n++;
                }
                cJSON_Delete(root);
                if (n > 0) {
                    std::sort(parsed, parsed + n,
                              [](const ShuttleDeparture& a,
                                 const ShuttleDeparture& b) {
                                  return a.minute < b.minute;
                              });
                    memcpy(g_active, parsed, sizeof(ShuttleDeparture) * n);
                    g_count = n;
                    g_remote = true;
                    const cJSON* eff = nullptr;  // re-parse for the label only
                    cJSON* root2 = cJSON_Parse(body.c_str());
                    if (root2 != nullptr) {
                        eff = cJSON_GetObjectItem(root2, "effective");
                        if (cJSON_IsString(eff)) {
                            snprintf(g_effective, sizeof(g_effective), "%.23s",
                                     cJSON_GetStringValue(eff));
                        }
                        cJSON_Delete(root2);
                    }
                    if (eff == nullptr) {
                        snprintf(g_effective, sizeof(g_effective), "remote");
                    }
                    ESP_LOGI(kTag, "remote schedule applied: %d departures (%s)",
                             n, g_effective);
                    result = ESP_OK;
                }
            }
        }
    } else {
        ESP_LOGW(kTag, "schedule fetch failed: %s", esp_err_to_name(perform));
    }
    esp_http_client_cleanup(client);
    return result;
}

bool ScheduleRemoteActive() {
    return g_remote;
}

const char* ScheduleEffective() {
    return g_effective;
}

const ShuttleDeparture* ScheduleAll(int* count) {
    if (count != nullptr) *count = g_count;
    return g_active;
}

void ScheduleComputeNext(const struct tm* now, ScheduleNext* out) {
    if (now == nullptr || out == nullptr) return;
    std::memset(out, 0, sizeof(*out));
    out->index = -1;
    out->then_minute = -1;
    if (g_count == 0) return;

    const int now_min = now->tm_hour * 60 + now->tm_min;
    // tm_wday: 0=Sun .. 6=Sat -> bit0=Mon .. bit6=Sun
    const int today_bit = (now->tm_wday + 6) % 7;
    const uint8_t today_mask = static_cast<uint8_t>(1u << today_bit);

    for (int i = 0; i < g_count; i++) {
        const ShuttleDeparture& d = g_active[i];
        if (!(d.days & today_mask)) continue;
        if (d.minute < now_min) continue;  // already gone (equality = leaving now)
        if (!out->found_today) {
            out->found_today = true;
            out->index = i;
            out->minute = d.minute;
            out->minutes_until = d.minute - now_min;
        } else if (out->then_minute < 0) {
            out->then_minute = d.minute;
            break;
        }
    }
    if (out->found_today) return;

    // Nothing left today: first service on a future day (scan up to 7 days).
    for (int ahead = 1; ahead <= 7; ahead++) {
        const int bit = (today_bit + ahead) % 7;
        const uint8_t mask = static_cast<uint8_t>(1u << bit);
        for (int i = 0; i < g_count; i++) {
            if (g_active[i].days & mask) {
                out->found_future = true;
                out->days_ahead = ahead;
                out->future_minute = g_active[i].minute;
                return;
            }
        }
    }
}

void ScheduleMinuteString(int minute, char* out, size_t cap) {
    if (out == nullptr || cap == 0) return;
    if (minute < 0) {
        snprintf(out, cap, "--:--");
        return;
    }
    snprintf(out, cap, "%02d:%02d", (minute / 60) % 24, minute % 60);
}