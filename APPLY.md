# PC Stats Display 0.6.4-preview.2

Cumulative source overlay for the existing preview.3 (v0.6.3) or preview.1
(v0.6.4) PC-Stats-Display repository. Copy these files over the existing
checkout, not a new empty directory. Preserve local PlatformIO configuration,
partition table, -WebFlash wrapper, Git metadata and shared installer pin.
Sensor Service 0.3.12 must be installed for shared USB and multicast identity.

```powershell
cd C:\pc-mini-ipmi\github\rel\PC-Stats-Display
git status --short
.\firmware\Build-PCStats.ps1 -WebFlash
```

No -Publish until the target builds succeed and physical tests pass.
Use the matching N/R/C/orientation application-only update; no partition
change and no erase needed. Existing anonymous flash archives stay readable.
Export with -Flash before explicitly assigning a PC to an existing archive
(flash bind confirm or Home > Recording > Assign displayed PC). Existing SD
archives remain on the card; the prior identified Wi-Fi folders are reused.

Firmware tests: sh firmware/tests/run_tests.sh on Linux/WSL. Prior and new
portable tests passed, including three-PC hybrid recording and mocked flash
ownership. Target compilation and physical USB/Wi-Fi/SD/flash tests pending.
Read firmware/HYBRID.md for the morning test checklist and serial commands.
