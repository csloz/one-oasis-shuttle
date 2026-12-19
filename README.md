# One Oasis Shuttle (NOTE4C)

4-colour e-paper departures board for the **One Oasis ↔ Macau shuttle**
(routes M1/M2, clubhouse service), for the ZECTRIX **NOTE4C** devkit
(ESP32-S3 N16R8, 400×300 BWRY e-paper — black/white/yellow/red).

Shows the full departure timetable from One Oasis with a **next-bus
banner** (time + countdown + the service after it), live clock, battery and
network status. Repaints every 10 minutes (configurable 1–120).

## Screenshots

![NOTE4C board at One Oasis — 15:30 next bus, IN 32 MIN](docs/screenshot-note4c.jpg)

*Real device, 19 Dec 2026 (v1.0.0): yellow next-bus banner, highlighted
next departure, specials footnote, status strip (IP / battery / last
update / version). From v1.0.1 the board also serves pixel-exact
captures: `http://<board-ip>/snapshot`.*

## Display layout

- **Yellow banner** — `NEXT FROM ONE OASIS`, the next departure big,
  `IN n MIN` / `BOARDING NOW`, and `THEN hh:mm`. After the last service:
  `FIRST hh:mm TOMORROW`. One-way specials carry a red `*`.
- **Black header** — route label + live clock/date (SNTP, UTC+8 default).
- **Timetable grid** — all daily departures 07:15–21:30 with service codes
  (MS-x / CS-5); the next bus is highlighted yellow.
- **Red footnote** — specials warning; status strip: IP, battery %, last
  update time, firmware version.

A 4-colour full refresh takes ~15 s and ends in deep sleep (image
retained); the board sleeps between repaints. It boots **straight into
the departures board** — no splash screens, so the panel shows useful
information after a single refresh.

## Timetable data

Built-in schedule: clubhouse board **effective 2026-09-01**
(`main/schedule_data.h` — edit by hand when the board changes).

Optional remote override (Settings → *Schedule JSON URL*), fetched on every
repaint; the built-in table is kept if the fetch fails:

```json
{
  "effective": "2026-09-01",
  "departures": [
    {"time": "07:15", "days": "daily",  "code": "MS-1", "special": true},
    {"time": "07:20", "days": "mon-fri", "code": "MS-2", "special": true},
    {"time": "10:15", "days": "daily"}
  ]
}
```

`days`: `daily`/`all` or `mon-fri`/`weekdays`. Macau public holidays are
not modelled (the 07:20 special is weekdays-excluding-holidays on the
board; it may still run on holidays).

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
shuttle-set <key> <value>        keys: ssid pass refresh url tz flip ap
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

- Timetable: One Oasis clubhouse board photo, effective 2026-09-01.
  Clubhouse: (853) 2838 9333 · info@oneoasis.com.mo
- App/OTA pattern: note4-bus (github.com/csloz/macau-bus-note4).