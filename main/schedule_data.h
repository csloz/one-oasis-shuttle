// One Oasis shuttle timetables — departures FROM One Oasis, three routes:
// MACAU (M1/M2), TAIPA and COTAI.
//
// Sources:
//  - MACAU: clubhouse schedule board photo, effective 2026-09-01 (iCloud
//    Drive: "General Info/One Oasis Bus Routes/
//    One_Oasis_Shuttle_Bus_Macau_Route_2026-09-01.jpg").
//  - TAIPA + COTAI: building-management circular OOBML-N1952/2026
//    (2026-03-23, stated valid until 2026-12-31), transcribed into
//    ~/macau-bus/data/one_oasis_shuttles.json. Taipa 15:15 / 17:05 / 19:00
//    are OCR-uncertain — verify against the clubhouse board.
//
// Update by hand when a board changes, or point the board's schedule_url
// at a JSON override (see shuttle_schedule.cc) to patch without reflash.
//
// days bitmask: bit0=Mon, bit1=Tue ... bit6=Sun.
// NOTE: Macau public holidays are not modelled — the 07:20 special is
// "Mon-Fri EXCLUDING holidays" on the board; on holidays it may still run.
// Per the March circular ALL routes suspend on: 04-03, 01-05, 19-06,
// 01-10, 02-10, 02-11, 08-12, 22-12, 24-12, 25-12 (2026).
//
// code: service id printed on the board ("MS-1", "CS-5" etc.), "" when
// unmarked.
#pragma once

#include <stdint.h>

#define SCHED_DAYS_ALL 0x7F
#define SCHED_DAYS_WEEKDAYS 0x1F
#define SCHED_DAYS_WEEKENDS 0x60  // Sat + Sun

#define SCHED_FLAG_SPECIAL 0x01  // one-way special: no intermediate pickups
#define SCHED_FLAG_ONEWAY 0x02   // runs One Oasis -> Wynn only, no return

struct ShuttleDeparture {
    int minute;       // minutes from midnight, local time
    uint8_t days;     // day bitmask (bit0=Mon .. bit6=Sun)
    uint8_t flags;    // SCHED_FLAG_*
    char code[8];     // service code ("" = unmarked)
};

// --- MACAU route (M1/M2): 27 departures, 07:15-21:30 ----------------------
static const ShuttleDeparture kMacauRoute[] = {
    {435, SCHED_DAYS_ALL, SCHED_FLAG_SPECIAL, "MS-1"},  // 07:15 special via Broadway
    {440, SCHED_DAYS_WEEKDAYS, SCHED_FLAG_SPECIAL, "MS-2"},  // 07:20 wkdays excl hol.
    {465, SCHED_DAYS_ALL, 0, "MS-3"},                   // 07:45
    {480, SCHED_DAYS_ALL, 0, ""},                       // 08:00
    {495, SCHED_DAYS_ALL, 0, "MS-4"},                   // 08:15
    {505, SCHED_DAYS_ALL, 0, "MS-5"},                   // 08:25
    {510, SCHED_DAYS_ALL, 0, ""},                       // 08:30
    {515, SCHED_DAYS_ALL, 0, "MS-7"},                   // 08:35
    {540, SCHED_DAYS_ALL, 0, ""},                       // 09:00
    {570, SCHED_DAYS_ALL, 0, ""},                       // 09:30
    {615, SCHED_DAYS_ALL, 0, ""},                       // 10:15 (Veranda stop from here)
    {660, SCHED_DAYS_ALL, 0, ""},                       // 11:00
    {720, SCHED_DAYS_ALL, 0, ""},                       // 12:00
    {750, SCHED_DAYS_ALL, 0, ""},                       // 12:30
    {810, SCHED_DAYS_ALL, 0, ""},                       // 13:30
    {855, SCHED_DAYS_ALL, 0, ""},                       // 14:15
    {885, SCHED_DAYS_ALL, 0, ""},                       // 14:45
    {930, SCHED_DAYS_ALL, 0, ""},                       // 15:30
    {960, SCHED_DAYS_ALL, 0, ""},                       // 16:00
    {1005, SCHED_DAYS_ALL, 0, ""},                      // 16:45
    {1060, SCHED_DAYS_ALL, 0, ""},                      // 17:40
    {1080, SCHED_DAYS_ALL, 0, ""},                      // 18:00
    {1090, SCHED_DAYS_ALL, 0, "MS-8"},                  // 18:10
    {1125, SCHED_DAYS_ALL, 0, ""},                      // 18:45
    {1170, SCHED_DAYS_ALL, 0, ""},                      // 19:30
    {1230, SCHED_DAYS_ALL, 0, ""},                      // 20:30
    {1290, SCHED_DAYS_ALL, SCHED_FLAG_ONEWAY, "CS-5"},  // 21:30 one-way to Wynn
};

// --- TAIPA route: 13 departures, 07:45-19:00 (10:00 weekends only) --------
static const ShuttleDeparture kTaipaRoute[] = {
    {465, SCHED_DAYS_ALL, 0, ""},        // 07:45
    {505, SCHED_DAYS_ALL, 0, ""},        // 08:25
    {545, SCHED_DAYS_ALL, 0, ""},        // 09:05
    {600, SCHED_DAYS_WEEKENDS, 0, ""},   // 10:00 weekends only
    {650, SCHED_DAYS_ALL, 0, ""},        // 10:50
    {690, SCHED_DAYS_ALL, 0, ""},        // 11:30
    {810, SCHED_DAYS_ALL, 0, ""},        // 13:30
    {865, SCHED_DAYS_ALL, 0, ""},        // 14:25
    {915, SCHED_DAYS_ALL, 0, ""},        // 15:15 (OCR uncertain)
    {970, SCHED_DAYS_ALL, 0, ""},        // 16:10
    {1025, SCHED_DAYS_ALL, 0, ""},       // 17:05 (OCR uncertain)
    {1080, SCHED_DAYS_ALL, 0, ""},       // 18:00
    {1140, SCHED_DAYS_ALL, 0, ""},       // 19:00 (OCR uncertain)
};

// --- COTAI route: 19 departures, 07:30-21:30 (CS-x marked services) -------
static const ShuttleDeparture kCotaiRoute[] = {
    {450, SCHED_DAYS_ALL, 0, ""},        // 07:30
    {480, SCHED_DAYS_ALL, 0, "CS-1"},    // 08:00 special
    {490, SCHED_DAYS_ALL, 0, "CS-2"},    // 08:10 special
    {500, SCHED_DAYS_ALL, 0, ""},        // 08:20
    {525, SCHED_DAYS_ALL, 0, "CS-3"},    // 08:45 special
    {550, SCHED_DAYS_ALL, 0, ""},        // 09:10
    {620, SCHED_DAYS_ALL, 0, ""},        // 10:20
    {740, SCHED_DAYS_ALL, 0, ""},        // 12:20
    {795, SCHED_DAYS_ALL, 0, ""},        // 13:15
    {850, SCHED_DAYS_ALL, 0, ""},        // 14:10
    {900, SCHED_DAYS_ALL, 0, ""},        // 15:00
    {950, SCHED_DAYS_ALL, 0, ""},        // 15:50
    {990, SCHED_DAYS_ALL, 0, "CS-4"},    // 16:30 special
    {1000, SCHED_DAYS_ALL, 0, ""},       // 16:40
    {1055, SCHED_DAYS_ALL, 0, ""},       // 17:35
    {1110, SCHED_DAYS_ALL, 0, ""},       // 18:30
    {1170, SCHED_DAYS_ALL, 0, ""},       // 19:30
    {1230, SCHED_DAYS_ALL, 0, ""},       // 20:30
    {1290, SCHED_DAYS_ALL, 0, "CS-5"},   // 21:30 special, daily; also Wynn
};

// Route table — the board renders one column per route, in this order
// (the panel shows at most the first kGridCols routes).
struct ShuttleRoute {
    const char* name;
    const ShuttleDeparture* deps;
    uint16_t count;
};

static const ShuttleRoute kShuttleRoutes[] = {
    {"MACAU", kMacauRoute,
     static_cast<uint16_t>(sizeof(kMacauRoute) / sizeof(kMacauRoute[0]))},
    {"TAIPA", kTaipaRoute,
     static_cast<uint16_t>(sizeof(kTaipaRoute) / sizeof(kTaipaRoute[0]))},
    {"COTAI", kCotaiRoute,
     static_cast<uint16_t>(sizeof(kCotaiRoute) / sizeof(kCotaiRoute[0]))},
};
static const int kShuttleRouteCount =
    static_cast<int>(sizeof(kShuttleRoutes) / sizeof(kShuttleRoutes[0]));
