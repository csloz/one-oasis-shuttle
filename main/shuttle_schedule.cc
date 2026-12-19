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

struct ActiveRoute {
    char name[12];
    ShuttleDeparture deps[SCHED_DEPS_MAX];
    int count = 0;
};

ActiveRoute g_routes[SCHED_ROUTES_MAX];
int g_route_count = 0;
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
    if (strcasecmp(s, "weekends") == 0 || strcasecmp(s, "weekend") == 0 ||
        strcasecmp(s, "sat-sun") == 0) {
        return SCHED_DAYS_WEEKENDS;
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

void SortRoute(ActiveRoute* r) {
    std::sort(r->deps, r->deps + r->count,
              [](const ShuttleDeparture& a, const ShuttleDeparture& b) {
                  return a.minute < b.minute;
              });
}

// Parse one "departures" JSON array into out (unsorted), returns the count.
int ParseDepartures(const cJSON* deps, ShuttleDeparture* out, int max) {
    int n = 0;
    const cJSON* item = cJSON_IsArray(deps) ? deps->child : nullptr;
    for (; item != nullptr && n < max; item = item->next) {
        const cJSON* t = cJSON_GetObjectItem(item, "time");
        int minute = 0;
        if (!cJSON_IsString(t) ||
            !ParseTime(cJSON_GetStringValue(t), &minute)) {
            continue;
        }
        const cJSON* d = cJSON_GetObjectItem(item, "days");
        const cJSON* code = cJSON_GetObjectItem(item, "code");
        const cJSON* special = cJSON_GetObjectItem(item, "special");
        ShuttleDeparture& e = out[n];
        e.minute = minute;
        e.days = DaysMask(
            cJSON_IsString(d) ? cJSON_GetStringValue(d) : nullptr);
        e.flags = cJSON_IsTrue(special) ? SCHED_FLAG_SPECIAL : 0;
        snprintf(e.code, sizeof(e.code), "%.7s",
                 cJSON_IsString(code) ? cJSON_GetStringValue(code) : "");
        n++;
    }
    return n;
}

// tm_wday (0=Sun .. 6=Sat) -> day bitmask bit (bit0=Mon .. bit6=Sun).
inline uint8_t DayMaskOfWday(int wday) {
    const int bit = (wday + 6) % 7;
    return static_cast<uint8_t>(1u << bit);
}

}  // namespace

void ScheduleLoadEmbedded() {
    g_route_count = 0;
    for (int r = 0; r < kShuttleRouteCount && r < SCHED_ROUTES_MAX; r++) {
        ActiveRoute& dst = g_routes[g_route_count];
        snprintf(dst.name, sizeof(dst.name), "%.11s", kShuttleRoutes[r].name);
        const int n =
            std::min<int>(kShuttleRoutes[r].count, SCHED_DEPS_MAX);
        memcpy(dst.deps, kShuttleRoutes[r].deps, sizeof(ShuttleDeparture) * n);
        dst.count = n;
        SortRoute(&dst);
        ESP_LOGI(kTag, "route %s: %d departures", dst.name, dst.count);
        g_route_count++;
    }
    g_remote = false;
    snprintf(g_effective, sizeof(g_effective), "embedded");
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
                // Parse into a staging area; swap in only on success.
                ActiveRoute staged[SCHED_ROUTES_MAX];
                int staged_count = 0;
                const cJSON* routes = cJSON_GetObjectItem(root, "routes");
                if (cJSON_IsArray(routes)) {
                    const cJSON* item = routes->child;
                    for (; item != nullptr && staged_count < SCHED_ROUTES_MAX;
                         item = item->next) {
                        ActiveRoute& dst = staged[staged_count];
                        const cJSON* name =
                            cJSON_GetObjectItem(item, "name");
                        snprintf(dst.name, sizeof(dst.name), "%.11s",
                                 cJSON_IsString(name)
                                     ? cJSON_GetStringValue(name)
                                     : "ROUTE");
                        dst.count = ParseDepartures(
                            cJSON_GetObjectItem(item, "departures"), dst.deps,
                            SCHED_DEPS_MAX);
                        if (dst.count > 0) {
                            SortRoute(&dst);
                            staged_count++;
                        }
                    }
                } else {
                    // Legacy single-route shape -> route "MACAU".
                    ActiveRoute& dst = staged[0];
                    snprintf(dst.name, sizeof(dst.name), "MACAU");
                    dst.count = ParseDepartures(
                        cJSON_GetObjectItem(root, "departures"), dst.deps,
                        SCHED_DEPS_MAX);
                    if (dst.count > 0) {
                        SortRoute(&dst);
                        staged_count = 1;
                    }
                }
                if (staged_count > 0) {
                    memcpy(g_routes, staged,
                           sizeof(ActiveRoute) * staged_count);
                    g_route_count = staged_count;
                    g_remote = true;
                    const cJSON* eff =
                        cJSON_GetObjectItem(root, "effective");
                    if (cJSON_IsString(eff)) {
                        snprintf(g_effective, sizeof(g_effective), "%.23s",
                                 cJSON_GetStringValue(eff));
                    } else {
                        snprintf(g_effective, sizeof(g_effective), "remote");
                    }
                    ESP_LOGI(kTag,
                             "remote schedule applied: %d route(s), latest "
                             "effective %s",
                             staged_count, g_effective);
                    result = ESP_OK;
                } else {
                    ESP_LOGW(kTag, "schedule JSON had no usable routes");
                }
                cJSON_Delete(root);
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

int ScheduleRouteCount() {
    return g_route_count;
}

const char* ScheduleRouteName(int route_index) {
    if (route_index < 0 || route_index >= g_route_count) return "";
    return g_routes[route_index].name;
}

const ShuttleDeparture* ScheduleRouteAll(int route_index, int* count) {
    if (route_index < 0 || route_index >= g_route_count) {
        if (count != nullptr) *count = 0;
        return nullptr;
    }
    if (count != nullptr) *count = g_routes[route_index].count;
    return g_routes[route_index].deps;
}

void ScheduleComputeNext(const struct tm* now, ScheduleNext* out) {
    if (now == nullptr || out == nullptr) return;
    std::memset(out, 0, sizeof(*out));
    out->route_index = -1;
    out->index = -1;
    out->then_route_index = -1;
    out->then_minute = -1;
    out->future_route_index = -1;
    if (g_route_count == 0) return;

    const int now_min = now->tm_hour * 60 + now->tm_min;
    const uint8_t today_mask = DayMaskOfWday(now->tm_wday);

    // Overall next + second across ALL routes (earliest minute wins).
    for (int r = 0; r < g_route_count; r++) {
        for (int i = 0; i < g_routes[r].count; i++) {
            const ShuttleDeparture& d = g_routes[r].deps[i];
            if (!(d.days & today_mask)) continue;
            if (d.minute < now_min) continue;  // already gone (equality = leaving now)
            if (!out->found_today || d.minute < out->minute) {
                // Demote the previous best to "then".
                if (out->found_today) {
                    out->then_minute = out->minute;
                    out->then_route_index = out->route_index;
                }
                out->found_today = true;
                out->route_index = r;
                out->index = i;
                out->minute = d.minute;
                out->minutes_until = d.minute - now_min;
            } else if (out->then_minute < 0 || d.minute <= out->then_minute) {
                out->then_minute = d.minute;
                out->then_route_index = r;
            }
        }
    }
    if (out->found_today) return;

    // Nothing left today: earliest first-service across all routes on a
    // future day (scan up to 7 days ahead; earliest day wins).
    const int today_bit = (now->tm_wday + 6) % 7;
    for (int ahead = 1; ahead <= 7; ahead++) {
        const uint8_t mask =
            static_cast<uint8_t>(1u << ((today_bit + ahead) % 7));
        for (int r = 0; r < g_route_count; r++) {
            for (int i = 0; i < g_routes[r].count; i++) {
                const ShuttleDeparture& d = g_routes[r].deps[i];
                if (!(d.days & mask)) continue;
                if (!out->found_future || d.minute < out->future_minute) {
                    out->found_future = true;
                    out->days_ahead = ahead;
                    out->future_minute = d.minute;
                    out->future_route_index = r;
                }
                break;  // deps are sorted: first match is the route's earliest
            }
        }
        if (out->found_future) break;
    }
}

void ScheduleComputeUpcoming(int route_index, const struct tm* now,
                             ShuttleDeparture* out, int max, int* count) {
    if (count != nullptr) *count = 0;
    if (now == nullptr || out == nullptr || max <= 0) return;
    if (route_index < 0 || route_index >= g_route_count) return;
    const ActiveRoute& r = g_routes[route_index];
    const int now_min = now->tm_hour * 60 + now->tm_min;
    const uint8_t today_mask = DayMaskOfWday(now->tm_wday);
    int n = 0;
    for (int i = 0; i < r.count && n < max; i++) {
        const ShuttleDeparture& d = r.deps[i];
        if (!(d.days & today_mask)) continue;
        if (d.minute < now_min) continue;
        out[n++] = d;
    }
    if (count != nullptr) *count = n;
}

void ScheduleComputeDayAhead(int route_index, const struct tm* now,
                             int days_ahead, ShuttleDeparture* out, int max,
                             int* count) {
    if (count != nullptr) *count = 0;
    if (now == nullptr || out == nullptr || max <= 0) return;
    if (route_index < 0 || route_index >= g_route_count) return;
    if (days_ahead < 1 || days_ahead > 7) return;
    const ActiveRoute& r = g_routes[route_index];
    const int today_bit = (now->tm_wday + 6) % 7;
    const uint8_t mask =
        static_cast<uint8_t>(1u << ((today_bit + days_ahead) % 7));
    int n = 0;
    for (int i = 0; i < r.count && n < max; i++) {
        const ShuttleDeparture& d = r.deps[i];
        if (!(d.days & mask)) continue;
        out[n++] = d;  // deps are sorted: output stays chronological
    }
    if (count != nullptr) *count = n;
}

void ScheduleMinuteString(int minute, char* out, size_t cap) {
    if (out == nullptr || cap == 0) return;
    if (minute < 0) {
        snprintf(out, cap, "--:--");
        return;
    }
    snprintf(out, cap, "%02d:%02d", (minute / 60) % 24, minute % 60);
}
