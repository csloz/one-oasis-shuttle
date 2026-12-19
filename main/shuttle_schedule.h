// Shuttle timetable model: embedded default + optional remote JSON override
// across THREE routes (Macau / Taipa / Cotai), overall "next bus" computation
// for the banner, and per-route upcoming lists for the board columns.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include "esp_err.h"
#include "schedule_data.h"

// Active-schedule limits (embedded: 3 routes; Macau has 27 departures).
#define SCHED_ROUTES_MAX 4
#define SCHED_DEPS_MAX 32

struct ScheduleNext {
    bool found_today;        // a departure remains later today (any route)
    int route_index;         // route of the next bus (-1 none)
    int index;               // route-local index of the next bus (-1 none)
    int minute;              // its minute-of-day
    int minutes_until;       // from now (0 = it leaves this minute)
    int then_route_index;    // route of the second bus (-1 none)
    int then_minute;         // second departure's minute (-1 none)
    bool found_future;       // nothing today, but a later day has service
    int days_ahead;          // 1..7 when found_future
    int future_minute;       // first departure minute on that day
    int future_route_index;  // route of that departure (-1 none)
};

// (Re)install the built-in timetables from schedule_data.h.
void ScheduleLoadEmbedded();

// Fetch a JSON override from `url` and swap it in on success. On any
// failure the currently active schedules are kept. Multi-route shape:
//   {"effective":"2026-09-01",
//    "routes":[{"name":"MACAU",
//               "departures":[{"time":"07:15","days":"daily","code":"MS-1",
//                              "special":true}, ...]},
//              {"name":"TAIPA","departures":[...]},
//              {"name":"COTAI","departures":[...]}]}
//   days: "daily"/"all" -> every day, "mon-fri"/"weekdays" -> Mon-Fri,
//   "weekends"/"sat-sun" -> Sat+Sun.
// Legacy single-route shape still works and becomes route "MACAU":
//   {"effective":"...","departures":[...]}
esp_err_t ScheduleFetchRemote(const char* url);

// True when a remote override is currently active.
bool ScheduleRemoteActive();

// Label for the status line: effective date (remote) or "embedded".
const char* ScheduleEffective();

// Number of active routes, and a route's display name ("MACAU" etc.).
int ScheduleRouteCount();
const char* ScheduleRouteName(int route_index);

// One route's departures, sorted by minute. *count = number of entries.
const ShuttleDeparture* ScheduleRouteAll(int route_index, int* count);

// Compute the overall next (and then) departures across ALL routes relative
// to `now` (local time).
void ScheduleComputeNext(const struct tm* now, ScheduleNext* out);

// One route's remaining departures today (day-filtered, sorted, capped at
// max). *count = entries written. Feeds the board's per-route columns.
void ScheduleComputeUpcoming(int route_index, const struct tm* now,
                             ShuttleDeparture* out, int max, int* count);

// One route's departures on the day `days_ahead` (1..7) days after `now`'s
// weekday (day-mask filtered, sorted, capped at max; no time filter — the
// whole service day). Feeds the night board's columns. *count = entries.
void ScheduleComputeDayAhead(int route_index, const struct tm* now,
                             int days_ahead, ShuttleDeparture* out, int max,
                             int* count);

// "07:15" style formatting of a minute-of-day value.
void ScheduleMinuteString(int minute, char* out, size_t cap);
