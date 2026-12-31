# Power and thermal experiments

The ESP32 is a DNS server, not a battery-powered sensor. Keep the release
configuration unchanged until hardware measurements show an improvement without
DNS regressions. Do not enable deep sleep or automatic light sleep, automatically
throttle based on temperature, or switch the clock on the DNS query path.

## Change CPU speed from the dashboard

In Settings → Power saving, select 240 MHz (performance) or 160 MHz (power
saving), then save. The board restarts to apply the new clock before starting
Wi-Fi or DNS. The choice persists across restarts and firmware updates and is
kept out of portable configuration backups. Fresh standard builds default to
240 MHz. Device → Health and Settings → Power saving show the measured clock,
actual Wi-Fi modem sleep mode and active power profile. If the measured clock
differs from the saved choice, the dashboard shows both. Do not combine CPU and
Wi-Fi experiments when comparing against baseline.

## Initial hardware observations

The selectable 160 MHz setting was tested for over 30 minutes on each of two
physical boards with Wi-Fi modem sleep off. No noticeable performance loss
was reported during normal DNS use.

| Board | Reported temperature | Peak reported temperature |
| --- | --- | --- |
| ESP32-S3 N16R8 development board | 34.9°C | Not recorded |
| USB-A Pocket Dongle S3 (integration build, without LCD support) | 52.2°C | 54.1°C |

These are initial on-chip temperature observations, not controlled power or
latency benchmarks. Ambient temperature, USB wattage, and comparative latency
percentiles were not measured. The standard default remains 240 MHz.

## Build one variable at a time

| Build | CPU | Wi-Fi station modem sleep |
| --- | --- | --- |
| `esp32s3` | Existing Arduino default | Off |
| `esp32s3_power_cpu` | Defaults to 160 MHz on unconfigured devices | Off |
| `esp32s3_power_wifi` | Existing Arduino default | Minimum (AP DTIM interval) |

Use `pio run -e <environment>` and the corresponding firmware. The two
experimental targets are local measurement builds, not release or automatic OTA
targets. A saved CPU setting overrides their default. Do not flash a DevKit
image onto a USB-A dongle. Once the USB-A target has been merged, copy the two
experiment environments with unique names, extending `env:esp32s3_usb_a` and
inheriting its `build_flags` instead (one experiment flag per build). Keep its
USB, partition, update and display flags intact.

`ADBLOCK_POWER_DFS=1` is an additional SDK-dependent experiment (do not combine
with `ADBLOCK_POWER_CPU_MHZ`). It requests ESP-IDF dynamic frequency scaling
between 80 and 240 MHz without light sleep, using the SDK's own driver locks. It
requires the **precompiled SDK** to have `CONFIG_PM_ENABLE` enabled. Merely adding
a compiler define cannot enable that SDK feature. Unsupported builds or rejected
requests retain the boot configuration and log the reason. Check the boot log
before measuring; do not treat an unsupported configuration as a DFS result.

The fixed-clock experiment runs before application Wi-Fi, DNS, TLS and LCD
initialisation. The modem-sleep experiment uses Arduino's station policy so
reconnects can retain it; the actual driver mode is checked after the initial
join. Minimum modem sleep may delay incoming unicast traffic until the access
point's beacon/DTIM interval. We deliberately exclude maximum modem sleep.

References: [ESP-IDF power management](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32s3/api-reference/system/power_management.html),
[Wi-Fi power saving](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32s3/api-guides/wifi.html).

## LCD integration

The pending Pocket Dongle display work already defaults to screen off, supports
brightness and timeout, sleeps the ST7735 controller when dark, and avoids
unnecessary SPI updates and snapshots. Test that implementation as-is before
considering any additional LCD changes. Compare screen disabled, 30% brightness
with a 60-second timeout, and continuously lit at the same brightness. Disable
fault wake for controlled tests. Confirm the panel wakes after a settings save,
returns to sleep, and still shows faults if fault wake is enabled separately.

## Repeatable measurements

Use the same physical board, enclosure, PSU, USB power meter if available, AP,
RSSI, firmware settings and blocklist for all runs. Record ambient temperature,
module temperature (on-chip sensor, not ambient), measured USB watts, serial
power mode, and uptime. Allow at least 20 minutes to reach a stable temperature
for each run, and alternate baseline and experimental builds to minimise drift.
Use a wired LAN test client where possible. Take three or more independent runs.

Run local, known blocked, and warm allowed/cacheable queries separately. Verify
that the names have the expected behaviour on the board first. For example:

```sh
python3 tools/dns_latency.py 192.168.1.50 localhost --samples 300 --interval 1
python3 tools/dns_latency.py 192.168.1.50 localhost --samples 1000 --interval 0.02
python3 tools/dns_latency.py 192.168.1.50 doubleclick.net --samples 300 --interval 1
python3 tools/dns_latency.py 192.168.1.50 example.com --samples 300 --interval 0.1
python3 tools/dns_load.py 192.168.1.50 10000 70
```

The new probe reports p50/p95/p99/max successful UDP latency and separate failure
counts (timeouts, unexpected response codes, invalid replies and socket errors).
It checks the response header and echoed question, not every answer record. A
non-zero exit indicates at least one failed sample. Do not compare successful
latencies without checking failures. The existing mixed-load tool exercises
forwarded queries, TCP, bursts, cache hits and blocked queries. Also test router
restart, DHCP renewal, blocklist update, TLS reconnect and dashboard use during
load; verify the normal resolver recovery and watchdog behaviour.

Suggested acceptance gate before changing defaults: no new resets, drops,
timeouts or response errors compared with the baseline; no reproducible
regression in p95/p99 local or cached latency (investigate changes exceeding 1 ms
or 10%, whichever is larger), no sustained throughput regression, and a
repeatable reduction in measured power or steady-state temperature.
Reject a mode that adds a DTIM-shaped delay, even if its power saving is large.
These are proposed engineering thresholds, not hardware results.
