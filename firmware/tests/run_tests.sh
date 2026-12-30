#!/bin/sh
set -eu
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
for test in test_telemetry test_display_state test_identity test_history test_history_csv test_persistent_log test_touch_calibration test_extra_telemetry test_temperature_units test_graph_bins test_cable_gap test_net_protocol test_hybrid test_bootloader_restart; do
  c++ -std=c++17 -Wall -Wextra -Werror -I../src "$test.cpp" -o "$out/$test"
  "$out/$test"
done
c++ -std=c++17 -Wall -Wextra -Werror -I../src -Isd_stubs test_recording_buffer.cpp -o "$out/test_recording_buffer"
"$out/test_recording_buffer"
c++ -std=c++17 -Wall -Wextra -Werror -I../src -Isd_stubs test_net_recording.cpp -o "$out/test_net_recording"
"$out/test_net_recording"
c++ -std=c++17 -Wall -Wextra -Werror -I../src -Isd_stubs test_hybrid_recording.cpp -o "$out/test_hybrid_recording"
"$out/test_hybrid_recording"
c++ -std=c++17 -Wall -Wextra -Werror -I../src test_flash_binding.cpp -o "$out/test_flash_binding"
"$out/test_flash_binding"

python3 test_wifi_keyboard_layout.py

c++ -std=c++17 -Wall -Wextra -Werror -I../src test_web_model.cpp -o "$out/test_web_model"
"$out/test_web_model"
c++ -std=c++17 -Wall -Wextra -Werror -pthread -I../src -Iweb_stubs test_web_transport.cpp -o "$out/test_web_transport" -lcrypto
"$out/test_web_transport"
c++ -std=c++17 -Wall -Wextra -Werror -pthread -I../src -Iweb_stubs -Isd_stubs test_web_app.cpp -o "$out/test_web_app" -lcrypto
"$out/test_web_app"
python3 test_web_page.py
if command -v node >/dev/null 2>&1; then node test_web_page.mjs; fi
