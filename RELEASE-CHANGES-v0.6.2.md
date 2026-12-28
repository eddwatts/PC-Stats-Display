# PC Stats Display v0.6.2 preview + Rust sensor service v0.3.9

## Fixes after source review

- PowerShell USB CSV export recognises 11-column legacy and 14-column current format, validates every row and requires `export_end`. An offline `-InputPath` mode and firmware-generated CSV fixture prevent recurrence.
- History temperatures (CPU, GPU, cable A/B) retain maximum value per chart bin over long time ranges; other charts keep their latest values.
- Jitter-tolerant 900 ms minimum history interval for nominal 1 Hz hosts. Ring capacity remains 43,201 records for 12h at 1Hz.
- Flash journal can recover from a torn write by rotating sectors; main loop attempts recovery at 5-second intervals rather than staying in `LOG ERR` forever. Test simulates no-reboot recovery.
- Service executable, Windows service registration and version metadata now say `PCStatsSensorService`; the USB HID and EmojiPad named-pipe protocols remain wire-compatible. A standalone install refuses to coexist with legacy `EmojiPadSensorService`.
- HID sends on a fresh completed sensor sample, eliminating independent send timer; device detection/scan timer stays separate.
- CI tests C++ logic, generates a firmware CSV fixture, runs the PowerShell CSV exporter against it, compiles all N/R/C PlatformIO board targets, and builds/tests Windows Rust.
- Removed obsolete exploratory upstream/probe notes.

## Before publishing stable

The full ESP32 and Windows Rust builds require GitHub Actions or a developer machine. The standalone Inno Setup executable, the Windows service installation/migration checks, complete PC Mini IPMI integration and physical screen behaviours require hands-on validation. Rust code formatting (`cargo fmt --all`) requires the Windows/Rust toolchain and is not verified in the source package environment.
