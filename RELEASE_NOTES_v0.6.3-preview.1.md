# PC Stats Display v0.6.3-preview.1 / sensor service v0.3.10

- Fault status from Mini IPMI now passes through the Windows Rust service into the optional E7 HID fault mask; display shows red A/B FAULT badges.
- Advisory, sustained A/B cable gap warning, with optional per-card NVS baseline set by `cablebaseline`, check via `cablestatus`, reset via `cablebaseline clear`.
- Persistent journal gains `cable_fault` and `cable_gap_warning` event types without changing the 20-byte record or 14-column export.
- Graph line thickness improved by removing per-sample dot symbols while keeping tap-to-inspect.
- Service retains optional below-normal priority and Windows EcoQoS configuration, default 1-second sample period.
- C++ portable tests pass. Full ESP32 build, Windows Rust build, actual USB device integration, installer and hardware safety behaviour are **unverified** in this preview.
- For on-disk log compatibility, export records before downgrading firmware; older builds may not understand new event kinds.
