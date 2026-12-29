# Windows sensor service (Rust)

**Shared source:** [PC Stats Sensor Service v0.3.10](https://github.com/eddwatts/PC-Stats-SensorService), with an EmojiPad-compatible telemetry protocol. It is a standalone Windows service and does **not** require Studio or the tray application to stay open.

## Why a native service?

The ESP32-based boards render their own UI and manage their own control logic. Windows only needs to provide a small stream of host statistics. The Rust service runs without a graphical interface, samples sensor data once for connected consumers, and distributes it to verified USB devices. The service uses no .NET runtime and declares **no external Rust crate dependencies** in the reviewed `Cargo.toml`.

Its practical advantages include low idle overhead, no permanently open on-screen monitoring window, and one telemetry producer for the PC Stats display, full EmojiPad and Mini IPMI. Actual resource use depends on the system and optional sensor backends; don't promise a fixed RAM/CPU figure for every machine.

## Sensor inputs

| Reading | Host mechanism / notes |
| --- | --- |
| CPU utilisation, RAM | Windows counters |
| CPU package temperature | Optional official PawnIO module on supported hardware; may be unavailable without driver access |
| GPU readings, dedicated VRAM | Windows WDDM/D3DKMT, counters and optional NVIDIA NVML fallback |
| GPU temperature | Depends on supported GPU/driver backend |
| Network statistics | Windows interface counters; available to compatible consumers |

Driver-limited or unsupported readings are marked unavailable rather than guessed. Running the sampler in Windows **Session 0** can differ from running it interactively, especially for GPU counters; test the installed service.

## USB routing

- **PC Stats / EmojiPad:** verified HID telemetry interface; an ESP32 renders the received values on its own LCD. The service sends sensor data, not a video feed or streamed screen image.
- **PC Mini IPMI:** serial identity/registration and Scarab-compatible telemetry. The service is designed to transmit readings only, **not** power/reset/configuration commands.
- **Multiple consumers:** the shared service can broadcast to multiple verified displays while operating a registered Mini IPMI. USB device identity checks reduce accidental writes to unrelated devices, but are not cryptographic authentication.

Other applications must not simultaneously own the Mini IPMI's serial port. Avoid opening a Serial Monitor while testing the Windows service's Mini IPMI connection.

## Installation options

### Recommended: packaged installer

The standalone PC Stats Windows installer installs `PCStatsSensorService` without Studio or the tray UI. It can safely migrate recognised Rust installations of the legacy `EmojiPadSensorService` with explicit approval, preserving configuration and existing Mini IPMI registration. Current EmojiPad Setup delegates to the same installer. Unknown registrations and two registered services require manual review; do not run competing providers. Administrator rights are needed to install a Windows service and optional driver modules; ordinary data collection runs without an interactive dashboard.

### Developer source build

Use the `sensor-service/` subdirectory in the canonical [PC-Stats-SensorService](https://github.com/eddwatts/PC-Stats-SensorService) checkout at tag `sensor-v0.3.10`, not the historical bundled source. On Windows 10/11 x64 with Rust MSVC tooling and supported Windows SDK:

```powershell
.\Build.ps1
.\PCStatsSensorService.exe --list-devices
```

The repository source contains scripts for an isolated console test and Windows service installation:

```powershell
# With a registered service already installed, follow the script's stop/restart safeguards
.\Test-Service.ps1

# On a fresh standalone test installation, review first
.\Install-Service.ps1 -WhatIf
```

**Do not run two telemetry services on the same machine** or let two instances contend for the same serial/HID device. For an upgrade, prefer the full installer; the standalone installation script is intended for a fresh test registration.

## Optional CPU temperature backend

PawnIO support is optional and intended to use the official signed driver and checksum-verified modules. If a compatible driver is missing or blocked, CPU package temperature may be unavailable while the rest of the service continues. Do not disable Windows security features or load untrusted drivers to force a temperature reading.

The `service.conf` file allows sensor/driver configuration and sampling settings. Changes normally require administrator access and a service restart. Service logging is bounded/rotating rather than growing without limit.

## What this service does *not* do

- It does not implement a replacement for the Mini IPMI's ESP32 hardware power logic.
- It does not issue force-off or reset commands through the Mini IPMI telemetry path.
- It does not guarantee all temperature readings on every CPU/GPU model.
- The optional E6 UTC sync is now supplied to PC Stats v0.6.2. Both device uptime and, when synchronised, UTC epoch milliseconds appear in the exported CSV.
- It is not a network-accessible cloud monitoring agent and does not require an account.

## Acceptance tests

Verify on the actual PC: service auto-start, device identity detection, both devices connected simultaneously, independent unplug/replug, Windows reboot, sleep/resume, GPU data availability in Session 0, normal service stop, and a real PC Stats USB CSV export. Keep a rollback path for any previous service version.

## Other platforms

Linux sensor-service previews have been explored in related development work, but they are not the same as the tested Windows service release. Describe Linux/Steam Deck support as **experimental/in development** until device detection, hardware sensors, service packaging and all USB transports are validated.

## Optional Mini IPMI GPU cable telemetry (v0.3.9)

After verifying the exact Mini IPMI USB serial identity, the service sends only
`THERMAL_DATA?` approximately every two seconds. The firmware responds with
`MINI_IPMI_CABLES|V:1|A:<tenths>|B:<tenths>` where `-1` indicates an
unavailable probe. The service validates this one response grammar and expires
its cache after six seconds. This is read-only and does not alter autonomous
thermal protection or PC power controls.

A display must advertise `X/1` in its HID capability response before the
service sends E5 hostname, E6 UTC or E7 cable data. Older EmojiPads and PC
Stats displays receive the unchanged E3 base telemetry and optional E4 CPU/GPU
identity packets only. No full EmojiPad firmware has been modified in this build.

## Standalone service migration

The standalone provider changed its Windows SCM name and binary to `PCStatsSensorService` in 0.3.9. The earlier `EmojiPadSensorService` must not run concurrently. The installer refuses a machine that already has the legacy registration; it does not silently take over or delete another product's service.

The registry paths `SOFTWARE\EmojiPadSensorService\MiniIPMI` and `SOFTWARE\EmojiPadSensorService\Runtime`, the `EmojiPad.Sensors.v1` named pipe, and the process singleton mutex are retained for compatibility with existing device registration and the EmojiPad consumer. This is intentional even though the Windows service name is now different. Test a controlled migration before changing any existing deployment.
