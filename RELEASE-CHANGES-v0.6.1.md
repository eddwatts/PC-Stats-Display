# PC Stats Display 0.6.1 / Windows service 0.3.8

## New
- Optional GPU cable temperatures vanish from the display (no placeholder)
  when missing, invalid or stale for 5 seconds. Each channel is independent.
- The GPU heading expands when buttons are not displayed.
- PC Stats USB CDC accepts `fahrenheit`, `celsius` and `units`. Display and
  history graph use the persisted unit. Defaults to Celsius.
- Raw Mini IPMI telemetry, limits, flash history, CSV exports and full EmojiPad
  compatibility remain Celsius. Cable readings require Mini IPMI firmware
  v0.4.6 or later; no additional unit-conversion changes are needed on Mini IPMI.
- Rust service based on the newer supplied BuildFix source for v0.3.7,
  including GetProcessTimes ABI cleanup and strict CRLF serial framing.
- Service bumped to 0.3.8 because freshness behaviour changed to 5 seconds.

## Verification
- All PC Stats portable C++ tests pass.
- Standalone installer source verification passes.
- Windows Rust/MSVC, Inno Setup and complete ESP32/PlatformIO builds could
  not be run in this environment. Device/USB testing is still required.
