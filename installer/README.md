# Windows sensor service installer

The installer source lives in [PC Stats Sensor Service](https://github.com/eddwatts/PC-Stats-SensorService).
This directory contains only a compatibility build wrapper. See [shared
integration notes](../SHARED-SENSOR-SERVICE.md). Do not compile the obsolete
local Inno Setup script or run an older service-only installer.

Build `Build-Installer.ps1` from this directory or invoke it from the
repository root. It pins and builds the shared standalone setup and copies the
installer and verified checksum into `output/`.
