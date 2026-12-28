from pathlib import Path
import hashlib, re
root=Path(__file__).resolve().parents[1]
assert 'version = "0.3.10"' in (root/'sensor-service/Cargo.toml').read_text()
installer_build=(root/'installer/Build-Installer.ps1').read_text()
assert "$version='0.3.10'" in installer_build
assert '$manifestVersion.Groups[1].Value -ne $version' in installer_build
assert 'PCStatsSensorService.iss' in installer_build and '[regex]::Escape($version)' in installer_build
assert 'board_build.partitions = partitions.csv' in (root/'firmware/platformio.ini').read_text()
manager=(root/'installer/Manage-Install.ps1').read_text()
script=(root/'installer/PCStatsSensorService.iss').read_text()
assert "PC Stats Sensor Service'" in manager and 'AppName=PC Stats Sensor Service' in script
assert 'Name: "pawnio"' in script and 'Flags: unchecked' in script
assert 'PCStatsSensorService' in manager and 'PCStatsSensorService' in script
assert 'EmojiPadSensorService' in manager # legacy coexistence guard
for name, h in {
    'AMDFamily17.bin':'DAE74615761B78BDF064DFB3E136252DDCC6FC727D88F14738D0E5800D427A91',
    'IntelMSR.bin':'D6ED85D65AB17A22F813EF98207D6D537155EE2DED5976A21CB48413C9B92E5F',
}.items():
    assert hashlib.sha256((root/'sensor-service/modules'/name).read_bytes()).hexdigest().upper()==h
assert 'Duration::from_secs(5)' in (root/'sensor-service/src/runtime.rs').read_text()
assert 'process_creation_ticks' in (root/'sensor-service/src/usb.rs').read_text()
assert 'fahrenheit' in (root/'firmware/src/main.cpp').read_text()
assert 'lv_obj_add_flag(cableButtons_[i],LV_OBJ_FLAG_HIDDEN)' in (root/'firmware/src/status_dashboard.h').read_text()
assert not list(root.rglob('target'))
print('Standalone service release source checks passed')

assert 'PCStatsSensorService' in (root/'sensor-service/src/runtime.rs').read_text()
assert 'OriginalFilename","PCStatsSensorService.exe' in (root/'sensor-service/build.rs').read_text()
assert 'test_csv_export.ps1' in (root/'.github/workflows/portable-tests.yml').read_text()
assert 'pcstats_r' in (root/'.github/workflows/portable-tests.yml').read_text()
assert not (root/'sensor-service/README_UPSTREAM.md').exists()

# Hot-fault and gap metadata remain optional; original six-channel packet stays unchanged.
service=(root/'sensor-service/src/protocol.rs').read_text()
assert 'CableReading::Fault' in service and 'p[9]|=1<<i' in service
assert 'configure_efficiency(config.efficiency_mode)' in (root/'sensor-service/src/runtime.rs').read_text()
assert 'efficiency_mode=true' in (root/'sensor-service/service.conf').read_text()
assert 'faults=p[8]' in (root/'firmware/src/extra_telemetry.h').read_text()
assert 'lv_obj_set_style_size(chart_,0,0,LV_PART_ITEMS)' in (root/'firmware/src/history_graph.h').read_text()
assert (root/'firmware/src/cable_gap.h').exists()
