# GitHub release draft — v0.6.3-preview.1

**PC Stats Display firmware v0.6.3** with **PC Stats Rust Sensor Service v0.3.10**.

This is a pre-release for the JC4827W543N/R/C ESP32-S3 screens. Features: local PC telemetry, optional Mini IPMI GPU cable temperatures, per-boot graphs, 12h flash log and CSV export with optional UTC time anchors.

### Review fixes

- Corrected USB CDC CSV export for both 11 and 14 columns.
- Temperature history graphs preserve peaks, including brief cable-connector temperature excursions.
- Nominal 1 Hz samples use a 900 ms jitter tolerance.
- Flash log attempts recovery after a failed write without requiring a reboot.
- Dedicated `PCStatsSensorService` Windows service name; installer rejects concurrent legacy EmojiPad provider.
- HID telemetry is sent immediately after a new sampled snapshot.
- Expanded CI to validate firmware target builds, Rust build and CSV downloader against actual firmware output.

### Compatibility and safety

Celsius remains the wire/log/CSV unit. Fahrenheit is a display-only option. Older displays without optional metadata support receive their existing six readings. The renamed standalone service is **not** an in-place upgrade of a service installed by EmojiPad: uninstall or migrate intentionally after testing. No Windows binary or ESP32 firmware binary is included in this source package.

**Pre-release:** hardware, installer execution, firmware target builds, and Windows Rust build have not been verified in the local package environment. Check GitHub Actions before distributing binaries.
