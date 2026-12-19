// One Oasis shuttle timetable — MACAU ROUTE (M1/M2), departures FROM One
// Oasis. Source: clubhouse schedule board photo, effective 2026-09-01
// (iCloud Drive: "General Info/One Oasis Bus Routes/
// One_Oasis_Shuttle_Bus_Macau_Route_2026-09-01.jpg").
//
// Update by hand when the board changes, or point the board's schedule_url
// at a JSON override (see shuttle_schedule.cc) to patch without reflash.
//
// days bitmask: bit0=Mon, bit1=Tue ... bit6=Sun.
// NOTE: Macau public holidays are not modelled — the 07:20 special is
// "Mon-Fri EXCLUDING holidays" on the board; on holidays it may still run.
//
// code: service id printed on the board ("MS-1" etc.), "" when unmarked.
#pragma once

#include <stdint.h>

#define SCHED_DAYS_ALL 0x7F
#define SCHED_DAYS_WEEKDAYS 0x1F

#define SCHED_FLAG_SPECIAL 0x01  // one-way special: no intermediate pickups
#define SCHED_FLAG_ONEWAY 0x02   // runs One Oasis -> Wynn only, no return

struct ShuttleDeparture {
    int minute;       // minutes from midnight, local time
    uint8_t days;     // day bitmask (bit0=Mon .. bit6=Sun)
    uint8_t flags;    // SCHED_FLAG_*
    char code[8];     // service code ("" = unmarked)
};

static const ShuttleDeparture kShuttleSchedule[] = {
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
