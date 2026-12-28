# Optional telemetry v1 (PC Stats display + Mini IPMI)

The original HID feature report ID **0x21** and **16-byte feature payload**
remain unchanged. All optional payloads are prefixed by a type and version.
The Windows `HidD_SetFeature` buffer includes the report ID as byte 0; the
ESP32 USB callback sees only the 16-byte payload.

`E3/1`: original six readings unchanged. `E4/1`: CPU/GPU names unchanged.

The PC Stats `HidD_GetFeature` capability response advertises `E P T M`,
`N/1` and, newly, `X/1` (payload positions 8 and 9). The Windows service
sends the following messages **only to displays advertising X/1**:

| Payload | Bytes (zero-based within payload) | Meaning |
|---|---|---|
| `E5/1` | 2=offset, 3=total, 4..15=12 printable ASCII bytes | Windows hostname, max 36 bytes; chunks in order |
| `E6/1` | 2..9 little-endian u64 | UTC Unix epoch **milliseconds** |
| `E7/1` | 2=valid bitmask, 3=sequence, 4..5=u16 A, 6..7=u16 B, **8=fault bitmask** | GPU cable A/B in 0.1 °C; a fault bit shows a red `FAULT` badge instead of an ordinary missing value |

`E7` is refreshed with the normal telemetry cadence (default two seconds);
extra sensor readings expire after five seconds. Hostname/UTC are refreshed every
60 seconds, and after device reconnect. Old displays ignore this extension.

Mini IPMI's separate, verified USB CDC interface accepts a new read-only
request `THERMAL_DATA?` and responds, for example:

```
MINI_IPMI_CABLES|V:1|A:375|B:412
```

An unavailable or disabled probe returns `-1`; a configured faulty probe returns **`-2`**. This is backward-compatible with the existing line prefix and E7 report: old displays simply ignore byte 8 and do not show the new fault flag. Upgrade Mini IPMI, service and display for fault visibility. The serial service
accepts this exact bounded line only after passive Mini IPMI identity
verification. All thermal shutdown and GPIO control decisions remain on Mini
IPMI; the host service never issues power/reset commands.

PC Stats retains its 20-byte flash log format. Optional `cable_sample` records
hold the two values and are rate-limited to ~15 seconds to preserve logging
capacity. A `time_sync` record anchors monotonic ESP32 uptime to UTC. USB CSV
adds `gpu_cable_a_c`, `gpu_cable_b_c`, and `utc_epoch_ms`. No absolute time is
invented when not synchronised. Existing data still exports.

This is **development source**. The C++ portable tests pass. The Windows Rust
service and both ESP32 sketches must be compiled and tested on their target
hardware before release. The full EmojiPad firmware is not part of this change.

### Cable freshness and display preferences (v0.6.2)

An observed Mini IPMI cable reading is valid for **less than five seconds**
(5000 ms). The Rust service expires samples based on time since the *actual Mini
IPMI serial reply*, not time since the most recent outgoing HID report. The
ESP32 independently expires the most recent E7 report after 5000 ms. The E7
validity mask of zero hides the corresponding cable shortcuts, and the absence
of packets also expires them. Missing and faulty sensors are never sent as 0 C.

An optional per-display USB CDC command `fahrenheit` or `celsius` is persisted in
NVS, with `units` for status. These commands only change LVGL formatting.
The E3/E7 HID values, flash journal, exported CSV, Mini IPMI thermal trip
thresholds, and sensors remain Celsius. The Mini IPMI firmware now distinguishes `-1` (unavailable) and `-2` (fault) while retaining Celsius and its independent thermal-protection state.

### Cable imbalance warnings and trends (v0.6.3 / Mini IPMI v0.4.7)

Mini IPMI has its own independent temperature limits and monitors a configured probe's last valid value. An open/short fault after a reading at or above the warning threshold is elevated to *critical* after three invalid samples, and enters the existing emergency latch when **auto-shutdown has been explicitly enabled**. Missing/failed sensors from cold startup do not trigger an unverified emergency. A rise warning uses five-second and 30-second sampling windows; newly initialised defaults are 0.3 °C/s rather than 2 °C/s. **Saved legacy NVS thresholds are not silently changed**; update `rise_tenths` to `3` if the older setting of `20` is still configured.

The display independently compares *both valid* cable temperatures. Once the difference has been at or above the selected threshold for ten seconds it shows `GAP WARN` and highlights the cable badges. With no baseline this threshold is 15 °C. `cablebaseline` saves the current, known-normal gap into display NVS, yielding a threshold of max(15 °C, baseline + 8 °C). `cablestatus` displays the threshold, and `cablebaseline clear` clears calibration. The display never performs remote shutdown as a result of the gap warning.

`cable_fault` and `cable_gap_warning` flash events use record kinds 7 and 8; the original record size, checksum and 14-column CSV are unchanged. Earlier firmware versions will not recognise these new log event kinds; do not downgrade without exporting/resetting existing logs as appropriate. Events record the type and time, not a reconstructed missing temperature.

The LVGL graph retains line segments and an independent touch cursor but omits per-sample dot symbols (`LV_PART_ITEMS` size 0). No changes to the underlying sample history or temperature-peak aggregation are required.
