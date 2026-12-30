# PC Stats Display

**A standalone ESP32-S3 PC hardware monitor with live gauges, touchscreen history graphs and local incident recording.** It connects over USB or optionally Wi-Fi and needs only the lightweight shared Windows telemetry service — no EmojiPad Studio, tray application, cloud account or Mini IPMI board.

[USB Web Flasher](https://eddwatts.github.io/ESP32-Web-Flasher/) · [Sensor Service releases](https://github.com/eddwatts/PC-Stats-SensorService/releases) · [Firmware documentation](firmware/README.md)

 > **Current development source: v0.6.4-preview.6**. Hybrid USB identity requires PC Stats Sensor Service **0.3.12 or newer**. Native builds and physical tests remain pending. The Web Flasher catalog is the source of truth for published binaries.

## Hybrid preview 6 — temperature units and persistent web access

- Home → Preferences and web Settings → Display preferences select Celsius or Fahrenheit using the existing persistent display preference. Dashboard values, live and archived graphs and cable temperatures follow it. USB/Wi-Fi telemetry, thermal thresholds, flash/SD history and CSV remain Celsius.
- Sign in once using the per-boot recovery code, then set a unique optional 12–64-character password in web Settings → Web access password. It survives reboots and compatible application-only updates. Remove or replace it without rebooting. The current physical/USB recovery code remains valid if the password is forgotten.
- NVS stores a salted password verifier rather than plaintext; the web worker performs PBKDF2-HMAC-SHA256 at sign-in or password change, not each telemetry poll. Browser session tokens expire on reboot or password change. HTTP is still unencrypted; use only a trusted LAN.

## Hybrid preview 5 — USB bootloader from settings

- Enter USB bootloader from the authenticated web Settings page or touch Home → Preferences → USB firmware update, with confirmation. Non-touch models also accept `bootloader confirm` in the run-mode USB serial terminal.
- Pending recordings flush first; a backlog that cannot be written cancels the restart after 15 seconds. Settings and flash partitions are unchanged.
- The TinyUSB HID/CDC port disappears and the ESP32-S3 ROM bootloader may receive a new COM number. Select that port in the corrected Web Flasher, then Update (not Full flash).
- The accompanying Web Flasher change requests a full watchdog reset on the native S3 ROM USB port after verifying the application and protected regions.

## Hybrid preview 4 — local web dashboard

- Optional local browser dashboard, independent per-PC live plots, committed SD/flash CSV downloads, settings and memory/loop diagnostics.
- Home → Web dashboard / code (or USB `webstatus`) shows the address and per-boot access code. A unique mDNS hostname is advertised.
- HTTP uses a separate low-priority task; display, USB/multicast ingestion, and shared SPI recording remain on the Arduino loop.
- Configurable 1/2/5/10/30/60-second target recording interval and 1–30-day SD retention. Existing 60-second batch and six-second loss flush unchanged.
- Preview 3 fixes the clipped Wi-Fi password and manual SSID keyboards on both touch models.
- USB and optional Wi-Fi operate simultaneously, with persistent machine IDs, USB-first source arbitration and fallback.
- Automatic one-time USB-host selection, manual PC switching and remembered last PC.
- Concurrent per-PC SD recording independent of the displayed PC.
- One persistent flash owner without SD; old anonymous flash archive remains readable until explicit binding/new generation.
- Existing partitions, CDC export and on-screen graph functions kept; earlier services still support untagged USB live viewing.

See [preview 4 web interface, performance safeguards and test plan](firmware/WEB.md) and [hybrid setup and flash ownership](firmware/HYBRID.md). Earlier storage documentation below describes the original pre-hybrid implementation; current ownership and backend selection follow the hybrid guide.

## Features

- Six gauges: CPU temperature/load, GPU temperature/load, RAM usage and VRAM usage.
- PC hostname, CPU/GPU model information and vendor-coloured gauges when available.
- C/R touchscreen graphs with 10m, 30m, 1h, 3h, 6h and 12h current-boot windows, tap-to-inspect, thin line-only plots and peak-preserving temperature bins.
- Four-point resistive-touch calibration, stored in nonvolatile settings; verify calibration on the actual hardware.
- Persistent Celsius/Fahrenheit display selection; the telemetry protocol and CSV temperature fields always remain Celsius.
- Optional GPU connector A/B readings and warning events from PC Mini IPMI. Disabled, stale or absent channels are hidden; configured faulty probes are flagged red.
- After six seconds without telemetry, core readings become unavailable. The display enters standby after about 15 seconds and wakes when fresh data returns.
- Independent local recordings, with boot, telemetry loss/resume and cable fault/warning events; USB CSV export does not require the host to have been recording the data itself.

## Earlier recording implementation (historical)

| Feature | Behaviour |
| --- | --- |
| Recording backend | Automatic SD detection at boot |
| SD retention | Today plus the previous 29 UTC calendar dates |
| No SD / SD failure | Existing CRC-protected ~12-hour internal flash journal |
| Normal buffer flush | 60 seconds from the oldest pending sample |
| Emergency flush | Telemetry lost/resumed, cable faults/warnings, queue high-water mark |
| On-screen graphs | Up to 12 hours in PSRAM |
| Storage status | SD LIVE / FL LIVE; USB `logstatus` |
| CSV | Backend status, date listing, individual days, flash history |
| Partition table | Unchanged from preview.2 |

The recorded sample cadence is not reduced to one minute. For example, at a two-second telemetry interval about 30 readings are combined into each normal 60-second flush. The goal is fewer storage transactions, not fewer data points. Flash erase frequency still depends on data volume and ring capacity.

With a compatible FAT32 microSD card fitted, recordings are written to `/pcstats-display-v2` (one CSV per UTC day). The separate unsynchronised file has no invented UTC timestamps; it is not automatically age-pruned. Automatic deletion is limited to recognised old daily files with valid headers and fresh clock information. Each file is limited to 16 MiB. Media failure or reaching that limit switches to flash fallback, carrying pending rows forward where possible. Reboot after fitting/replacing a card; hot insertion/remount is not supported.

If SD is unavailable, the original 960 KiB flash journal retains up to 48,720 base records (about 13.5 hours at 1 Hz before optional records, roughly 12 hours including extras; longer at two-second sampling). New writes are grouped and CRC checked. Previously recorded flash history is still accessible when logging to SD.

**New Run:** touch versions ask for confirmation; N uses `newrun confirm` over USB. In SD mode, this clears live graphs and marks a new run without deleting archived days. In flash mode, it starts a new logical generation and old records are hidden; export first.

Emergency flushing protects the recent buffer when host telemetry stops while the display remains powered. A sudden loss of display power can lose the last uncommitted minute (or more during media faults). A partial SD append can leave an incomplete file and a duplicate prefix across SD and fallback exports; retain the card for recovery, and do not treat a damaged file as complete.

## Supported display boards

Guition JC4827W543 N4R8, ESP32-S3, 4 MiB flash, 8 MiB octal PSRAM, 4.3-inch 480 × 272 NV3041A LCD:

| Board | Touch | PlatformIO environment |
| --- | --- | --- |
| JC4827W543N | None | `pcstats` |
| JC4827W543R | XPT2046 resistive | `pcstats_r` |
| JC4827W543C | GT911 capacitive | `pcstats_c` |

Each has a corresponding `_flipped` environment for a 180° mount. N displays gauges but cannot select graphs via touch. Verify the actual board marking, module and pinout; physical validation varies by model and revision.

## Getting started

1. Install [PC Stats Sensor Service](https://github.com/eddwatts/PC-Stats-SensorService/releases), or use the current EmojiPad setup. Both use the same independent Windows service, `PCStatsSensorService`; no second service is required.
2. Use the [USB Web Flasher](https://eddwatts.github.io/ESP32-Web-Flasher/) in a compatible desktop Chromium browser. Select **PC Stats Display** and the exact N/R/C board and orientation.
3. On an already compatible display running the current layout, select **Update** to retain flash history and settings. For a first installation or conversion, back up all data and use the matching **Full flash** image. This firmware intentionally repurposes the former SPIFFS region; conversion can destroy data.
4. Connect using a USB data cable. HID carries live telemetry; USB CDC exposes diagnostics and CSV export. For R boards, use **CAL** or the `calibrate` serial command and test each gauge.
5. If fitting an SD card, turn the display off, fit the card and restart. Check the recording backend.

## CSV export and diagnostics (Windows)

Close other serial monitors and select the display's actual **run-mode** COM port rather than its ROM bootloader port. Replace COM12 below:

```powershell
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -Status
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -ListDays
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -Date 2026-12-29
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -Date unsynced
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -Sd
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -Flash
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -OutputPath .\PCStats_Incident.csv
```

Default export selects the active backend: the latest SD day or the current flash history. `-Sd` requests the latest SD day; `-Date` selects a UTC day or the unsynchronised file; `-Flash` reads the retained internal journal. The exporter checks completion markers, CSV structure and SD byte counts before saving. It accepts earlier 11- and 14-column flash exports. The daily CSV uses a separate 14-column format. The SD card can also be read directly when safely removed.

Other CDC commands: `getcsv`, `listdays`, `logstatus`, `units`, `celsius`, `fahrenheit`, `calibrate` (R), `newrun confirm`, `cablestatus`, `cablebaseline`, `cablebaseline clear`. See [detailed firmware and storage notes](firmware/README.md#preview-3-storage).

The service provides optional UTC clock anchors. Uptime and boot identifiers still distinguish recording sessions without UTC; unknown absolute times remain blank. The live PSRAM graph is current-boot history and does not join older recordings across resets.

## Optional GPU connector monitoring

[PC Mini IPMI](https://github.com/eddwatts/PC-Mini-IPMI) can provide two optional NTC cable temperatures over the shared service. These are independent of the GPU's internal chip temperature.

- A valid pair is compared for sustained imbalance. Without calibration the difference threshold is 15 °C; with calibration it is max(15 °C, baseline + 8 °C), with ten-second persistence.
- Calibrate only with healthy, stable probes during known-normal conditions. Missing/disabled channels are not treated as zero. Stale cable data expires after about five seconds.
- The display warning is **advisory only**. It does not trigger a motherboard reset, forced shutdown or PSU trip. Mini IPMI's independent protection requires its own hardware validation and settings.

## Build from source

Install PlatformIO for the pinned ESP32-S3 Arduino toolchain and libraries in [platformio.ini](firmware/platformio.ini). The PowerShell helper builds without flashing unless you explicitly select an upload port:

```powershell
.\firmware\Build-PCStats.ps1 -Board R
# Other variants: -Board N / -Board C; add -Flipped for 180 degrees.
# To stage all six Web Flasher variants:
.\firmware\Build-PCStats.ps1 -WebFlash
```

The default sibling flasher checkout is `ESP32-Web-Flasher-Live`. Override with `-WebRepo` if needed. Stage and test before publishing. From the Web Flasher repo, `.\Build-All-WebFirmware.ps1 -Publish` publishes complete validated pending releases without rebuilding; it does not push this project source.

See the [Web Flasher workflow](https://github.com/eddwatts/ESP32-Web-Flasher/blob/main/WEB-FIRMWARE-BUILD.md) for toolchain and release checks. Do not commit temporary build directories or untested binaries.

## Shared Sensor Service

The Windows 10/11 x64 service is maintained at [PC Stats Sensor Service](https://github.com/eddwatts/PC-Stats-SensorService). Its canonical name is `PCStatsSensorService`. The installer can migrate recognised legacy `EmojiPadSensorService` installations with explicit approval, preserving configuration and Mini IPMI registration. Do not run both.

Use the current shared Sensor Service (0.3.12 or newer; 0.3.13 recommended for friendly names). The compatibility installer wrapper builds the pinned canonical installer; ensure that its version pin is current before use:

```powershell
.\installer\Build-Installer.ps1
```

See [shared-service instructions](SHARED-SENSOR-SERVICE.md) or use the standalone release. Optional official signed PawnIO supports CPU temperature where compatible; driver-free monitoring is available.

## Test status and repository

- Earlier preview: live display, resistive touch and approximately five hours of stored data exercised. Serial-port reopening required a reboot in one developer test; plug/unplug and export ownership remain worth testing.
- Preview.3 portable tests: batched flash writes, torn-write recovery, dates, retention and SD-failure fallback passed.
- Still required: N/R/C physical testing, shared SPI/touch during SD writes, timeout/flush on host loss, real SD rollover, Windows exporter, multi-device and longer soak tests.

`firmware/` contains the source, partition table, test suite and CSV exporter. `installer/` is the canonical service build wrapper, `sensor-service.version` pins the service, and `docs/` contains supplementary instructions.

Run `sh firmware/tests/run_tests.sh` from a compatible shell for portable tests. These do not replace real flash/power/SD/USB tests.

## Related projects

- [EmojiPad](https://github.com/eddwatts/emoji-pad) — full touchscreen emoji keyboard, macro controller, OBS and monitoring.
- [PC Mini IPMI](https://github.com/eddwatts/PC-Mini-IPMI) — independent Wi-Fi/Matter PC controller and optional cable sensing.
- [PC Stats Sensor Service](https://github.com/eddwatts/PC-Stats-SensorService) — shared telemetry provider.
- [ESP32 Web Flasher](https://github.com/eddwatts/ESP32-Web-Flasher) — [browser installer](https://eddwatts.github.io/ESP32-Web-Flasher/).

Original project software: [MIT](LICENSE). Dependencies and optional drivers retain their own licences; see the [shared service third-party notices](https://github.com/eddwatts/PC-Stats-SensorService/blob/main/installer/THIRD_PARTY.md).
