# One Oasis Shuttle (NOTE4C)

4-colour e-paper departures board for the **One Oasis shuttle services**
(Macau M1/M2, Taipa and Cotai routes), for the ZECTRIX **NOTE4C** devkit
(ESP32-S3 N16R8, 400×300 BWRY e-paper — black/white/yellow/red).

Shows the upcoming departures of **all three routes** — one column per
route — with an **overall next-bus banner** (time + route + countdown +
the service after it), live clock, battery and network status. Repaints
every 10 minutes (configurable 1–120).

## Screenshots

<table>
<tr>
<td><img src="docs/photo-device-note4c.jpg" width="260"></td>
<td><img src="docs/screenshot-note4c.png" width="340"></td>
</tr>
</table>

*Left: the physical NOTE4C unit — white case, 400×300 BWRY e-paper, on
the piano with the city high-rises blurred behind (v1.2.0 era). Right:
pixel-exact `/snapshot` capture, 19 Dec 2026 (v1.2.0): MACAU / TAIPA /
COTAI columns with per-route departures, yellow overall next-bus banner
with route name ("16:30 COTAI — IN 17 MIN — THEN 16:40 COTAI"), specials
footnote, status strip (IP / battery / last update / version).*

## Display layout

- **Yellow banner** — `NEXT FROM ONE OASIS`, the next departure big with
  its **route name**, `IN n MIN` / `BOARDING NOW`, and `THEN hh:mm ROUTE`.
  After the last service: `FIRST hh:mm ROUTE TOMORROW`. One-way specials
  carry a red `*`.
- **Black header** — `ALL ROUTES FROM ONE OASIS` + live clock/date (SNTP,
  UTC+8 default).
- **Three columns** — MACAU / TAIPA / COTAI, each with a yellow route-name
  header and that route's **remaining departures today** (up to 8, with
  service codes MS-x / CS-x); the overall next bus is highlighted yellow.
  A route with nothing left shows `NO MORE TODAY` — after the last evening
  bus all columns switch to the next service day (Night mode below).
- **Red footnote** — Macau one-way specials warning; status strip: IP,
  battery %, last update time, firmware version.

A 4-colour full refresh takes ~15 s and ends in deep sleep (image
retained); the board sleeps between repaints. It boots **straight into
the departures board** — no splash screens, so the panel shows useful
information after a single refresh.

### Night mode (v1.3.0)

After the last evening bus the board paints **the next service day's
schedule** — banner "FIRST 07:15 MACAU TOMORROW", columns switch to that
day's runs (first bus highlighted yellow), header date shows the service
day — then **deep-sleeps until ~20 min before the first bus**. No
overnight refresh cycles; near-zero power draw. The wake margin puts a
live countdown on the board before the first departure. While asleep the
web portal / OTA / `/snapshot` are unavailable (the board wakes in the
morning). Safety: sleep clamped to 30 min–14 h; skipped when the clock
is unsynced or Wi-Fi is down (the normal cycle resumes).

## Timetable data

Built-in schedules (`main/schedule_data.h` — edit by hand when a board
changes):

| Route | Departures | Source |
|-------|-----------|--------|
| MACAU | 27, 07:15–21:30 | clubhouse board, **effective 2026-09-01** |
| TAIPA | 13, 07:45–19:00 (10:00 weekends only) | circular OOBML-N1952/2026 (Mar 2026, stated valid to 2026-12-31) |
| COTAI | 19, 07:30–21:30 (CS-1…CS-5 marked) | same March circular |

Taipa 15:15 / 17:05 / 19:00 are OCR-uncertain — verify at the clubhouse.
Per the circular, **all routes suspend** on: 04-03, 01-05, 19-06, 01-10,
02-10, 02-11, 08-12, 22-12, 24-12, 25-12 (2026) — holidays are not
modelled in firmware.

Optional remote override (Settings → *Schedule JSON URL*), fetched on every
repaint; the built-in tables are kept if the fetch fails:

```json
{
  "effective": "2026-09-01",
  "routes": [
    {"name": "MACAU",
     "departures": [
       {"time": "07:15", "days": "daily",   "code": "MS-1", "special": true},
       {"time": "07:20", "days": "mon-fri", "code": "MS-2", "special": true}
     ]},
    {"name": "TAIPA", "departures": [{"time": "07:45", "days": "weekends"}]}
  ]
}
```

`days`: `daily`/`all`, `mon-fri`/`weekdays`, or `weekends`/`sat-sun`.
The legacy single-route shape (`{"effective":…,"departures":[…]}`) still
works and becomes route "MACAU". Macau public holidays are not modelled
(the 07:20 special is weekdays-excluding-holidays on the board; it may
still run on holidays).

## First flash (manual)

1. `usbipd attach --wsl --busid <BUSID>` (Windows admin shell; device
   VID:PID `303a:1001`).
2. `env -u PYTHONPATH -u PYTHONHOME bash -c 'source idf-env.sh && idf.py -p /dev/ttyACM0 flash'`
   — or use the ready-made **flashkit zip** from a GitHub release
   (bootloader + partition table + ota_data + app + FLASH.txt with the
   exact `esptool write_flash` command).

## Provisioning

First boot (no Wi-Fi stored, or *force setup AP* enabled) shows SETUP MODE
and raises AP **OneOasis-Shuttle** / password **oasis1234** → open
**http://192.168.4.1** → set SSID/password → *Save & reboot*.

Serial console over USB (`/dev/ttyACM0`):

```
shuttle-show                     print config
shuttle-set <key> <value>        keys: ssid pass refresh url tz flip ap autoup
shuttle-save                     write NVS
shuttle-now                      repaint immediately
shuttle-reboot
```

## Web portal & OTA

- `http://<board-ip>/` — status (IP, time, next bus, battery) + settings
  (Wi-Fi, refresh interval, schedule URL, UTC offset, 180° flip, force AP)
  + *Refresh display now*.
- `http://<board-ip>/firmware` — lists GitHub releases; pick one →
  `esp_https_ota` → reboot. `GET /status` returns JSON.
- **Auto-update (optional, v1.2.0+)** — Settings → *Auto-update* checkbox
  (or console `shuttle-set autoup on` + `shuttle-save`). When enabled the
  board checks GitHub **hourly** and installs any newer release by itself
  (flashes, then reboots into it). Safety rails: skipped when the battery
  is **below 20% and not charging**; **6-hour backoff** after a failed
  OTA; manual updating always stays available. Off by default.
- `http://<board-ip>/snapshot` — the current display as a PNG (400×300,
  2-bit palette; stored-deflate IDAT, no zlib dependency).
- CI (`.github/workflows/build.yml`, espressif/idf:release-v6.1) builds on
  push to `main` and auto-publishes a release containing
  `one_oasis_shuttle.bin` on `v*` tags. Keep `main/version.h` equal to the
  release tag.

## Build (dev)

ESP-IDF 6.1, target esp32s3:

```
env -u PYTHONPATH -u PYTHONHOME bash -c 'source idf-env.sh && idf.py build'
```

## Hardware notes

- Panel: SSD2683, 400×300, 2 bpp BWRY (00=black 01=white 10=yellow
  11=red), OTP waveform, full-refresh only. Driver: `components/zectrix_epd`
  (MIT, from itopinion/zectrix-note4-epd-demo; 4-colour sequence verified
  against the youn-ink-fourcolor-firmware references).
- Battery: ADC1_CH3 (GPIO4, /2 divider), charge detect GPIO2 (active low),
  charge-full GPIO1.
- Buttons OK/UP/DOWN (GPIO0/39/18) are not used by this firmware yet.
- NOTE4C firmware is NOT interchangeable with NOTE4 (B&W) firmware.

## Credits

- Timetables: One Oasis clubhouse board photo (Macau route, effective
  2026-09-01) + building-management circular OOBML-N1952/2026 (Taipa &
  Cotai routes). Clubhouse: (853) 2838 9333 · info@oneoasis.com.mo
- App/OTA pattern: note4-bus (github.com/csloz/macau-bus-note4).
