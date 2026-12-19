// Shuttle timetable model: embedded default + optional remote JSON override,
// and "next bus" computation for the banner.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include "esp_err.h"
#include "schedule_data.h"

// Upper bound for the active schedule (embedded is 27; remote may add more).
#define SCHEDULE_MAX 64

struct ScheduleNext {
    bool found_today;     // a departure remains later today
    int index;            // active-schedule index of the next bus (-1 none)
    int minute;           // its minute-of-day
    int minutes_until;    // from now (0 = it leaves this minute)
    int then_minute;      // second departure today (-1 = none)
    bool found_future;    // nothing today, but a later day has service
    int days_ahead;       // 1..7 when found_future
    int future_minute;    // first departure minute on that day
};

// (Re)install the built-in timetable from schedule_data.h.
void ScheduleLoadEmbedded();

// Fetch a JSON override from `url` and swap it in on success. On any
// failure the currently active schedule is kept. JSON shape:
//   {"effective":"2026-09-01",
//    "departures":[{"time":"07:15","days":"daily","code":"MS-1",
//                   "special":true}, ...]}
//   days: "daily"/"all" -> every day, "mon-fri"/"weekdays" -> Mon-Fri.
esp_err_t ScheduleFetchRemote(const char* url);

// True when a remote override is currently active.
bool ScheduleRemoteActive();

// Label for the status line: effective date (remote) or "embedded".
const char* ScheduleEffective();

// The active departures, sorted by minute. *count = number of entries.
const ShuttleDeparture* ScheduleAll(int* count);

// Compute the next (and then) departures relative to `now` (local time).
void ScheduleComputeNext(const struct tm* now, ScheduleNext* out);

// "07:15" style formatting of a minute-of-day value.
void ScheduleMinuteString(int minute, char* out, size_t cap);