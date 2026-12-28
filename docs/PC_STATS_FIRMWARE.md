# PC Stats display firmware

**Source baseline:** `PC Stats Display v0.6.2` for the Guition **JC4827W543N/R/C** family: 4.3-inch 480×272 ESP32-S3, 4 MB flash, 8 MB PSRAM. This is a dedicated monitor firmware, **not** the full EmojiPad keyboard/macro firmware.

The display renders sensor readings locally. It receives host telemetry from the shared Windows Rust sensor service over USB HID and simultaneously exposes a USB CDC serial port for diagnostics, calibration and CSV export. No separate display application, tray UI or microSD storage is required.

## Supported boards

| Build flag | Board | Touch interaction |
| --- | --- | --- |
| `-Board N` / `pcstats` | JC4827W543N | No touch; six live gauges; `newrun confirm` and CSV retrieval via USB serial |
| `-Board R` / `pcstats_r` | JC4827W543R | XPT2046 resistive touchscreen; history graphs and four-point calibration |
| `-Board C` / `pcstats_c` | JC4827W543C | GT911 capacitive touchscreen; history graphs |

Builds for upside-down mounting add `-Flipped` or use the corresponding `_flipped` PlatformIO environment. Check the exact LCD, controller and PSRAM type before flashing any similar-looking board.

## Six live gauges

- CPU package temperature (if supplied)
- CPU utilisation
- GPU temperature (if supplied)
- GPU utilisation
- System RAM usage
- VRAM usage

Unavailable sensor readings remain unavailable instead of being fabricated. A temporarily disconnected host service may cause a telemetry-loss event and a stale-data indicator; it does not force the PC to reboot.

## Touch history graphs

Tap any gauge on an R/C board to select a live history chart. The viewing ranges are **10 minutes, 30 minutes, 1 hour, 3 hours, 6 hours and 12 hours**, with a ten-minute view by default in v0.6.0. Tapping a graph inspects a retained sample; return with the upper-right X.

The device keeps a **current-boot PSRAM ring** of 43,201 time-stamped samples (about 12 hours at one sample/second). It can continue collecting readings while the graph is open. The long-range graph uses downsampled display points but sample inspection uses the original captured data. A new boot starts a new on-screen history timeline.

## Persistent flight-recorder log

A separate **960 KiB raw flash partition** stores a power-loss-tolerant circular journal. The source describes:

- 20-byte sample records protected by CRC16, and sequence/CRC32-protected 4 KiB sector headers.
- Capacity up to **48,720 records**, roughly **13.5 hours at 1 Hz** (slightly less when event markers take space).
- Boot markers with numeric ESP32 reset reasons; telemetry lost/resumed markers to help distinguish host-service interruptions.
- Recovery that skips an incomplete last record after an interrupted flash write.
- A confirmed **NEW RUN** action that begins a new logical recording. This does not securely wipe the underlying flash and old data may remain until overwritten.

**Important:** these are design/source features, not a guarantee of uninterrupted incident logging. If power fails before the next write, there may be no final crash event. The displayed 12-hour graph is per boot; the persistent CSV can include multiple boots.

## Time and CSV semantics

Data is timestamped using **ESP32 uptime (`uptime_ms`) and a boot sequence number**. The recorder does not know the real date/time or the duration of a power outage between ESP32 boots. With the optional service UTC anchor, CSV records from that boot may include `utc_epoch_ms`; without a valid anchor the UTC field is blank. Do not infer the duration of power-off intervals.

Serial command on the display's **run-mode COM port**, with CR/LF and DTR:

```text
getcsv
```

Example:

```csv
run,boot,event,uptime_ms,reset_reason,cpu_temp_c,cpu_load_pct,gpu_temp_c,gpu_load_pct,ram_pct,vram_pct
1,1,boot,120,1,,,,,,
1,1,sample,1000,,53.4,18.0,42.1,6.3,37.2,20.1
1,2,telemetry_lost,9000,,,,,,
1,2,export_end,,,,,,,,
```

The final `export_end` row allows the downloader to reject an incomplete export. Use the provided Windows script:

```powershell
.\Export-PCStatsCsv.ps1 -Port COM12 -OutputPath .\PCStats_Incident.csv
```

The CSV export is a snapshot of the persistent flash log, not just the on-screen graph. It can include earlier boots even if the currently selected graph range is only ten minutes.

## Touch calibration (R models)

Touch calibration is **required when raw XPT2046 coordinates don't match the physical gauge locations**:

1. Tap **CAL** in the top bar, or send `calibrate` over the run-mode COM port if the CAL button is unreachable.
2. Touch the yellow markers in the order shown: upper-left, upper-right, lower-right, lower-left. Lift between taps. A stylus is recommended.
3. The display stores a validated affine transform in NVS. If the fit fails, it retains the previous calibration.
4. Verify each gauge opens the correct graph. Use `touchinfo` for raw/mapped coordinates, `cancelcal` to cancel, or `touchreset confirm` to discard the calibration.

The v0.6.0 calibration implementation passed host-side maths tests but **has not yet been independently confirmed on a real R panel in this source review**.

## Build and flash

The provided project uses PlatformIO with a pinned pioarduino platform (Arduino core 3.3.12), Arduino_GFX 1.6.9 and LVGL 9.6.0.

```powershell
# Example for an R (resistive) board
.\Build-PCStats.ps1 -Board R

# Flash the specific board deliberately
.\Build-PCStats.ps1 -Board R -UploadPort COM12
```

Alternative:

```bash
pio run -e pcstats_r
```

**Critical partition warning:** `partitions.csv` assigns `0x310000–0x3FFFFF` to the PC Stats raw flash journal. That region was previously used for SPIFFS in some builds. Upload the partition table as supplied; an application-only update leaving an old table can show **`FLASH LOG ERROR`**. Flashing the new layout **overwrites any data or filesystem in that region**. Back up useful content first. Switching back to full EmojiPad firmware may require restoring its partition table/filesystem.

## Tests and open validation

Run `sh tests/run_tests.sh` in the source tree for host-side tests of identity, packet decoding, history, flash journal rollover/torn writes, CSV export and touch calibration maths. Real-device validation remains important: power-loss recovery, R/C touch accuracy, USB serial export from Windows, and the actual build for each board configuration.

## v0.6.0 optional metadata and log format

The header shows the Windows machine hostname (or `PC STATUS` without service
metadata), with `LIVE`, `NEW RUN` and resistive-touch `CAL` at the right.
The two new cable indicators appear in the GPU-row heading; each opens a graph.
They remain unavailable without a compatible Mini IPMI and its configured NTCs.

A read-only E5 hostname message, E6 UTC epoch-millisecond clock anchor and E7
cable A/B message share the original 16-byte HID feature report. These do not
change the original six-number E3 telemetry packet. CPU/GPU E4 naming remains.

`getcsv` adds `gpu_cable_a_c`, `gpu_cable_b_c`, `utc_epoch_ms` columns. Date/time
is UTC epoch milliseconds, not local civil time, to avoid DST ambiguity.
Unsynchronised records have empty time cells. CSV has a normal sample row for
all six original readings, with cable values filled every ~15 seconds when
available, plus explicit `cable_sample` and `time_sync` event records. Existing
20-byte version-one flash journal entries are still readable; no format erase
or migration occurs. The extra records modestly reduce retention at very high
sample rates, but the telemetry service normally sends every two seconds.

## v0.6.2 display unit and optional cable behaviour

- `fahrenheit` and `celsius` over the PC Stats USB CDC serial port select a
  persistent display-only temperature unit. `units` reports the current setting.
- Optional GPU cable A/B shortcuts appear only when that individual sensor is
  reporting a valid reading. They disappear after five seconds without a fresh
  Mini IPMI serial measurement, or when that sensor reports unavailable.
- The GPU title expands to use the space when the cable shortcuts are absent.
- CPU/GPU temperatures and available cable temperatures, including history
  charts and graph inspection labels, use the selected display unit.
- The telemetry wire format, CSV data, flash history and thermal thresholds
  remain Celsius for unambiguous exports and backward compatibility.
- A missing Mini IPMI does not prevent the six regular PC readings from working.
