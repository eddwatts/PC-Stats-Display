# GitHub release draft — v0.6.1-preview.1

**PC Stats Display v0.6.1** with **Rust Windows sensor service v0.3.8**.

## Features

- Standalone ESP32-S3 480 × 272 monitor for compatible Guition N/R/C boards.
- Six standard system readings and touchscreen historical graphs on touch models.
- Persistent flash log with `getcsv` USB export; UTC time anchors supplied
  by the service for optional absolute timestamps.
- Automatically discovered GPU cable A/B temperatures from a compatible
  PC Mini IPMI v0.4.6+; each disappears after five seconds without a reading.
- `fahrenheit`, `celsius` and `units` USB commands. Display/graphs convert;
  telemetry, persistent records and CSV temperatures stay in Celsius.
- Sensor-service-only Windows Inno Setup project and a GitHub Actions workflow
  to build its installer without installing EmojiPad tray/Studio.

## Validation status

**Source preview, not a binary hardware-validated release.** Portable C++
firmware tests and source consistency checks pass. Full PlatformIO/ESP32 builds,
Windows Rust/MSVC build, Inno Setup install/upgrade/uninstall and physical
USB/display tests must still be completed before marking a release stable.

## Installation note

The standalone service uses the same **`EmojiPadSensorService` Windows service
identity** as EmojiPad. Do not install it over an existing EmojiPad-managed
service. The included installer preflight is designed to refuse this case.

Display firmware uses a new flash partition layout for its logging journal.
Back up existing display data before changing partition tables.

**Optional companion:** https://github.com/eddwatts/PC-Mini-IPMI
