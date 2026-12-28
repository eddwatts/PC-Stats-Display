# PC Stats release notes

## v0.6.2 preview / Rust service 0.3.9

- Fixed 11/14-column CSV export with an offline fixture verification mode.
- Long-range temperature graphs now preserve the highest reading in each time bin.
- History records accept 900 ms jitter while retaining the nominal 1 Hz allocation.
- Flash logging retries failed writes, rotating past torn records.
- Standalone Windows service is now `PCStatsSensorService`, with legacy EmojiPad coexistence protection.
- USB HID sends immediately after new sensor samples rather than using an independent send interval.
- CI builds all three firmware board configurations and tests/builds the Windows Rust service.

# PC Stats source release

- **PC Stats display**: v0.6.1, includes the touch-calibration improvements, historical graph time ranges and persistent USB-exportable log.
- **Windows Rust sensor service**: v0.3.9, shared protocol with Mini IPMI and EmojiPad. No external Rust dependencies declared.
- **Inno Setup**: service-only packaging with a distinct application identity and protected A/B service slot management. Compile on a Windows PC; no compiled Inno Setup `.exe` included in the source ZIP.

Validation: PlatformIO firmware compilation and Windows service installer execution must be confirmed on actual Windows hardware. Host-side C++ firmware tests can run on Linux/macOS with a C++17 compiler. No claim of CPU sensor coverage on every machine.

## v0.6.1 / service v0.3.9 preview changes

- Imported the user's v0.3.7 build fixes: CRLF USB response framing and the
  Windows GetProcessTimes signature correction.
- Both ends now expire optional cable temperatures after five seconds.
- Per-channel GPU cable shortcuts are invisible when invalid or stale; the GPU
  title expands to use the released width.
- Added persistent USB CDC `celsius`, `fahrenheit`, and `units` commands.
  Celsius remains the canonical wire, log, CSV, and Mini IPMI protection unit.
- Added portable tests for conversion and freshness limits. Actual ESP32 and
  Windows USB hardware builds still require validation.
