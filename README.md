# PC Stats Display

**A standalone ESP32-S3 PC hardware-monitoring display with touchscreen graphs, persistent logging and USB CSV export.** It does not need a PC Mini IPMI board or the full EmojiPad desktop suite.

**Project:** [PC Stats Display](https://github.com/eddwatts/PC-Stats-Display)  
**Optional companion:** [PC Mini IPMI](https://github.com/eddwatts/PC-Mini-IPMI)

## New in this preview (display v0.6.3-preview.3 / service v0.3.10)

- Preview 3: automatic SD recording with rolling 30 UTC-day retention; no-card fallback to the existing ~12-hour flash journal. Samples are buffered for 60 seconds, with immediate drain on telemetry loss after six seconds, cable faults or warnings, and explicit export. No partition changes from preview 2.
- USB recording diagnostics and daily CSV download are included in the updated [exporter](firmware/Export-PCStatsCsv.ps1). See [preview 3 storage notes](firmware/README.md#preview-3-storage) for commands, limits and testing.
- Host computer name replaces `PC STATUS` when the service is connected.
- `LIVE` and touch controls are grouped at the upper-right.
- Optional GPU cable A/B temperatures from an attached PC Mini IPMI appear only while fresh (under 5 seconds) in the
  display and can be graphed and logged. Both devices still work independently.
- Windows UTC time is sent to the display so USB CSV logs can include absolute
  `utc_epoch_ms` timestamps. No network/NTP dependency on the ESP32 is required.
- The existing HID numeric report, serial enrolment and Mini IPMI safety logic
  are preserved. Both updated firmware builds and Windows service require real
  hardware testing before a public stable release.

### Thermal fault and cable imbalance warning (preview)

- Mini IPMI now exports `-1` for missing/disabled probes and `-2` for a configured **faulty** probe. The service maps `-2` into an E7 fault bit; the display shows `A FAULT` / `B FAULT` in red instead of hiding it. A stale USB source still expires after five seconds.
- With **both** working sensors, the display warns after an A/B temperature difference lasts ten seconds. With no calibration, the threshold is 15 °C. The comparison is advisory and **never commands a shutdown**.
- Calibrate a known-normal card under typical load using `cablebaseline` on the display's USB CDC port. This saves the measured absolute A/B difference in NVS. After calibration, the alert threshold is the larger of 15 °C or baseline + 8 °C. Use `cablestatus` to inspect and `cablebaseline clear` to reset.
- A new `cable_fault` / `cable_gap_warning` event is included in the existing 14-column flash CSV. Temperature measurements are still stored in Celsius.
- Touch graphs explicitly hide the LVGL sample markers using the INDICATOR style; the series is a 2-pixel line. Tap-to-inspect still shows the original reading.
- Mini IPMI's thermal shutdown is a separate, optional controller feature; do not rely on it until the external wiring and emergency actions have been bench-tested.

## Features

- Live CPU and GPU temperatures, CPU/GPU load, RAM and VRAM usage on six on-device gauges.
- Touch graphs with 10 minutes, 30 minutes, 1/3/6 hours and 12 hours of current-boot history on supported touch displays.
- 12-hour PSRAM history and a circular 960 KiB flash journal holding approximately **13.5 hours at 1 Hz**, including boot and telemetry-loss markers.
- Recover persistent readings through USB CDC with `getcsv`, or use the included `Export-PCStatsCsv.ps1` script to save checked CSV files.
- Resistive touchscreen four-point calibration with nonvolatile settings (v0.6.3); source-level tests pass, **physical touch calibration still needs testing**.
- Works with the independent Rust **`PCStatsSensorService` 0.3.10** on Windows 10/11 x64. No tray app or Studio is necessary.

## Supported displays

Firmware targets the **Guition JC4827W543 N4R8 4.3-inch, 480×272** ESP32-S3 series:

| Model | Touch | Display firmware |
| --- | --- | --- |
| `JC4827W543N` | None | `pcstats` |
| `JC4827W543R` | Resistive XPT2046 | `pcstats_r` |
| `JC4827W543C` | Capacitive GT911 | `pcstats_c` |

The R and C versions support touch graphs. The N version displays the gauges, but cannot open graphs by touch. Physical verification varies by board revision; confirm display and pinout before flashing.

## Getting started

1. Install [PC Stats Sensor Service](https://github.com/eddwatts/PC-Stats-SensorService/releases), or use current EmojiPad Setup. Both use the same independent Windows service, `PCStatsSensorService`. The standalone installer can replace recognised legacy `EmojiPadSensorService` installations with explicit approval; do not run two providers.
2. Open the [`firmware/`](firmware/) folder in PlatformIO. Build the appropriate `pcstats`, `pcstats_r` or `pcstats_c` environment. The supplied PowerShell builder is another option.
3. **Back up the display first:** this firmware reuses the previous SPIFFS partition for its persistent log. Flash the matching partition table, not just an application-only image.
4. Plug the display into a USB data port. The service transmits sensor telemetry over HID, with a separate CDC serial connection for logging/export.
5. For the resistive model, use **CAL** or the `calibrate` CDC command and verify each gauge opens the correct graph.

Example log export:

```powershell
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -OutputPath .\PCStats_Incident.csv
```

## Windows sensor service (Rust)

The service source, Windows installer and release workflow are maintained in
[PC Stats Sensor Service](https://github.com/eddwatts/PC-Stats-SensorService).
Only one running provider is needed for EmojiPad, PC Stats Display and Mini IPMI.

For a local developer build, the compatibility wrapper builds the pinned shared
source (see [shared build instructions](SHARED-SENSOR-SERVICE.md)):

```powershell
.\installer\Build-Installer.ps1
```

This resolves the `sensor-v0.3.10` tag, runs the canonical build, then copies
`PC-Stats-SensorService-Setup-0.3.10-win-x64.exe` and its SHA-256 checksum to
`installer/output/`. Rust MSVC, Visual Studio C++ Build Tools and Inno Setup
6.3+/7 are required. For ordinary installation use the shared release's
standalone installer; no Studio or tray is required.

The new installer can migrate known legacy Rust services while preserving
configuration and Mini IPMI registration. Unknown/custom registrations or
two existing service names require manual review.

## Logging limitation

The ESP32 always stores **uptime and boot sequence**. With service v0.3.10 connected, it also receives optional **UTC time anchors**, allowing `getcsv` to include `utc_epoch_ms` for samples with a valid anchor. Without time synchronisation, those CSV timestamps are blank. Time sync does not establish how long power was absent between boots, and the current-boot graph does not join histories across resets. Raw log values and CSV temperature columns remain Celsius regardless of display units.

## Repository contents

- `firmware/` — ESP32 PlatformIO source v0.6.3-preview.3, host-side tests and USB CSV export.
- `sensor-service.version` — pinned shared service version.
- `installer/` — compatibility wrapper for the canonical service-only installer.
- `docs/` — detailed firmware and Windows service notes.

## Safety and status

This is a developer/hobbyist release. The USB telemetry service does not operate motherboard power/reset. Never load unsigned or untrusted kernel drivers to obtain CPU temperatures; the signed PawnIO driver is optional. A new flash partition table can destroy existing data on the display. Windows builds, service lifecycle operations and real hardware behaviour require Windows hardware testing.

Project software is [MIT licensed](LICENSE); third-party modules, driver and dependencies retain their original licences. Read the [shared service third-party notices](https://github.com/eddwatts/PC-Stats-SensorService/blob/main/installer/THIRD_PARTY.md).

### Display temperature units (v0.6.3)

The standalone display defaults to Celsius. Send `fahrenheit` or `celsius` on
its USB CDC serial port to select the display unit, and `units` to check it.
The preference survives reboot. The core sensor protocol, historical records,
CSV and PC Mini IPMI temperature protection **always remain Celsius**.
Optional GPU cable buttons are hidden when their readings are missing or stale
rather than occupying space with dashes.
