# PC Stats Display 0.6.4-preview.6 — local web dashboard

**Development source only.** Portable C++/mock SD/flash/socket tests pass.
Native Arduino/PlatformIO compilation and physical touch, USB and SD timing
must still be verified on the real board before publishing. No new firmware
partition or storage format; Wi-Fi configuration, touch calibration, stable
PC IDs, flash owner, and existing archives are retained by compatible
application-only updates. Use the corrected no-erase Web Flasher.

## Persistent web password and temperature units (preview 6)

Open **Settings → Web access password** after signing in using the recovery
code. Enter and confirm a unique case-sensitive password (12–64 printable
ASCII characters, no leading or trailing space). The display does not reboot.
Sign in again using the new password. It survives reboots and compatible
application-only firmware updates. Changing or removing the password signs
out existing web sessions. Access via the physical/USB recovery code still
works, including when the password has been forgotten. No password is set
by default. The password is never displayed or returned by the API.

The NVS key `pcstatsweb/auth-v1` stores a 52-byte versioned salted
PBKDF2-HMAC-SHA256 verifier with 20,000 iterations (a modest embedded-device
cost, not a desktop-strength password store). It is separate from logging
and Wi-Fi settings. The web worker performs derivation at password setup
and password login only, leaving the display/recording loop free. Password
guesses are throttled after failed attempts; valid recovery codes and
session tokens are not throttled. A successful login returns a random
128-bit session token in RAM, shared for that device generation. Only this
temporary token is kept in the browser's per-tab session storage; not the
password or recovery code. Lock clears the local browser token; reboot and
password change invalidate the device's token. There is no TLS or protection
against a hostile LAN capturing traffic, and no internet-facing security
claim. Use a strong unique password.

Choose **Temperature units** under web Settings → Display preferences
or toggle Temperature in touch Home → Preferences. The USB serial
`celsius` and `fahrenheit` commands update the same NVS key and `units`
queries it. These are presentation settings only: all raw API data, cable
thresholds, multicast/HID telemetry, persisted SD/flash and downloaded CSV
remain Celsius. Both live and archived web graphs convert during drawing.
Celsius is default when no preference is stored.

## USB firmware update (preview 5)

1. Back up important recordings. Connect the display to the PC with a USB
   data cable. Close USB serial terminals/exports and web CSV downloads.
2. On the authenticated web Settings page click **Enter USB bootloader**
   and confirm. Alternatively, on touch displays use Home → Preferences →
   USB firmware update → Enter bootloader. On all models, send
   `bootloader confirm` via the run-mode CDC serial terminal (115200, newline).
   Close the terminal after acknowledgement.
3. The loop stops adding new recording samples, requests SD/flash flushes,
   and waits for empty queues. If a queue cannot drain within 15 seconds the
   request is cancelled and recording resumes. Status shows the cancellation.
   Otherwise, after at least one second, the device displays a USB update
   message and calls the Arduino TinyUSB ROM bootloader restart API.
4. Open https://eddwatts.github.io/ESP32-Web-Flasher/ (or local test copy).
   Select PC Stats Display, correct touch/rotation variant, and **Update**.
   Select the newly enumerated ROM COM port. The application TinyUSB port
   is not the bootloader port; a USB COM-number change is normal.
5. The accompanying flasher requests a full S3 watchdog reset on the
   native ROM USB connection after all image and protected-region checks.
   The app port should reappear and Wi-Fi reconnect with the saved settings.
   A browser cannot prove the app booted simply by issuing a reset; verify
   the screen, USB telemetry and web dashboard. The access code changes on
   normal reboot.
6. If the display remains in ROM mode, release BOOT and fully power-cycle
   it (unplug/replug if USB-powered). With the installed esptool 5.x, a
   non-writing reset alternative is:
   `py -m esptool --chip esp32s3 --port COM11 --before no-reset --after watchdog-reset flash-id`
   Substitute the actual ROM COM port and close the browser serial session.
   There is no need to erase or flash again merely to request a reset.

The first upgrade from preview 4 still needs the existing manual bootloader
entry procedure. Web USB bootloader entry does not write firmware, modify
network configuration or upload recordings to the internet. The HTTP
endpoint remains protected by the per-boot access code. This intentional
maintenance operation temporarily pauses live telemetry logging.

## Connect

1. Use the existing Wi-Fi setup and connect the display to the same trusted
   network as the PC. Service 0.3.13 recommended; 0.3.12 supplies hybrid ID.
2. On touch models, Home displays the IP address. Tap **Web dashboard / code**
   for the address, unique hostname and the 16-hex-character per-boot code.
   On N/no-touch, the top bar shows the IP. Open the run-mode USB CDC at
   115200 with newline enabled and send `webstatus` for address and code.
3. Open `http://<display-ip>/` (not HTTPS). The alternative
   `http://pcstats-<unique-mac>.local/` uses mDNS if your LAN supports it.
   The web server starts automatically when an IP is obtained and sufficient
   internal RAM is available. No port forwarding or Internet service needed.
4. Enter the optional persistent password or the recovery code. The browser
   retains only a temporary session token in that tab. After reboot use the
   same password or the new recovery code. Session renewals require sign-in.

All protected API routes require a session token or recovery code in the
custom X-PCStats-Key HTTP header. Password authentication is accepted only
at POST /api/login. No CORS, no remote flash write, no PC power controls,
no shared default password. It is plain HTTP: telemetry, access credentials,
session tokens and any new Wi-Fi password are not encrypted.
Use only a trusted LAN/VLAN; never expose port 80 or multicast to the
Internet. For an untrusted network configure Wi-Fi locally rather than
submitting credentials over HTTP. The service multicast stream itself remains
unauthenticated, as in the previous preview.

## Dashboard and recordings

- Browser PC selection does not change the display or logging selection.
  The explicit **Show on physical display** button changes it after
  confirmation; mode *Displayed PC* follows the physical display as before.
- Live CPU/GPU temperature and load, RAM/VRAM, optional cable probes and
  available multicast link-rate data. Power/wattage is not present in the
  current display telemetry protocol: the web page does not invent it.
- Current-boot, 30-second averaged graphs for identified PCs while Wi-Fi
  is enabled, with 10m/30m/1h/3h/6h/12h windows and line-only rendering.
  Longer windows are averaged into at most 240 visible time buckets.
  Existing on-screen high-resolution graph and its sampling are unchanged.
  Optional per-PC graph allocation failure does not stop logging.
- SD archive browser includes offline PC directories (stable IDs, first
  observed names from machine metadata). Select PC and date, then CSV or
  Graph. Recognised, complete daily files only. Listing is capped at 64
  recognised entries and 128 examined entries; read a large card directly.
  Legacy anonymous SD files outside /pcstats-net-v1 remain accessible via SD
  card, not served as a different PC's history.
- Flash CSV/graph includes existing owner (or explicitly labelled unassigned
  old journal); the browser cannot silently change the flash owner or erase
  a generation. USB remains the explicit assignment path.
- Web CSV downloads capture **committed** rows only, rather than triggering
  a new SD write whenever someone opens a page. The current pending minute
  may not be included; existing USB CSV export can request a flush.
  SD sends the fixed validated prefix length even while the recorder appends.
  Flash snapshot checks sector sequence/generation and sends its existing
  export-end marker. HTTP terminates chunked data only on success; incomplete
  connections are not saved by the provided browser UI.
- Graphing a stored file decodes it in the browser (not on the ESP32).
  UTC day data is binned across the day. Without UTC, graph only the most
  recent boot with a valid chosen metric; never connect separate uptime epochs.
  The raw original CSV remains downloadable.

## Settings

- SD: off / displayed PC / selected PCs / all; selection remains per ID.
  Without SD the only recording choices are off / previously assigned flash
  owner. Existing SD media error policy is unchanged; no mixing PC histories.
- Recording target interval 1, 2, 5, 10, 30 or 60 seconds (100 ms jitter
  tolerance). It does not change service reporting frequency, physical gauge
  updates or the 60-second normal / immediate emergency-flush policy.
  Missing telemetry still expires after six seconds. At longer intervals the
  flash journal holds more elapsed time; it is a fixed-capacity journal,
  not a hard 12-hour time limit.
- SD retention 1–30 calendar days, default 30. Reducing it permits automatic
  permanent deletion of older recognised dated archives once NTP is valid.
  Unsynced files and unknown/undiscovered archives are not pruned automatically.
- Auto-select newly plugged USB PC, prefer USB and remember PC.
- NTP hostname (blank disables), manually enter new Wi-Fi SSID/password or
  disable Wi-Fi. Changes to network/NTP queue a flushed restart; if queues
  fail to flush, restart is cancelled. Reconnect at the displayed IP and
  enter the password or new recovery code. Existing touch and serial Wi-Fi scanning remain.
  Local setup still works when web access is unavailable.
- Link to corrected external USB Web Flasher. The display web server never
  uploads or writes firmware and does not automatically erase. Explicit USB bootloader entry is retained.

## Why browsing should not stall the display

- Same Arduino loop owns LVGL, shared touch+SD SPI, flash, NVS, USB telemetry,
  multicast fusion, and recording. Web socket handling is on its own core-0
  priority-1 FreeRTOS task with an 8 KiB internal stack. No network task touches
  SPI, LVGL, flash recorder or NVS. PBKDF2 runs on the web task at login and password set;
  only the short NVS commit happens on the loop.
- Single-client HTTP server, bounded 2 KiB request and 192-byte body, 3-second
  header/send inactivity limit, no keep-alive, and six-minute CSV transfer cap.
  No unbounded String accumulation, dynamic JSON libraries or external assets.
- One PSRAM-backed 12 KiB response buffer, a single atomic mailbox; worker
  waits outside the display loop. The loop services it **after** normal
  recording, display rendering and USB export. One directory entry, one
  4 KiB SD chunk, up to two flash header/sector reads, or at most 40 CSV rows
  per pass. TCP backpressure never holds a storage lock. Flash snapshot header
  scanning is incremental too. The existing shared USB snapshot buffer is
  reused instead of allocating another ~1 MB.
- The web server delays startup/retries if internal heap is below 40 KiB
  or its largest block below 12 KiB. Optional web trends lazily allocate
  about 34 KiB PSRAM per identified host, up to ~540 KiB at 16 slots,
  leaving at least 384 KiB before optional allocation for recording queues.
  If a graph allocation fails, live readings/recording continue.
- Web storage operations stop/are refused if recorder queues are near
  high-water. Never pause logging to wait on a browser. USB CSV and web CSV
  are mutually exclusive because they reuse a snapshot/reader; other USB HID
  telemetry continues. Pruning waits until the web transfer finishes; explicit
  generation changes and restart are blocked while a transfer is active.
- An unusually slow or failing SD card can still delay a shared synchronous
  SPI read; this cannot be proven absent on a real board by host mocks.
  The original telemetry/display/recording loop already uses synchronous SD
  writes; we retain that architecture rather than introducing SPI races.
- No expensive FAT free-space scan on a live request. Diagnostics show card
  capacity, per-day CSV file sizes, queue and error counts, flash capacity,
  app size, internal heap low-water/largest block, PSRAM, request/error count,
  maximum observed loop gap and maximum measured web work duration.
  These peaks include startup-related loop work; reboot for controlled
  before/after runs. No measured hardware latency or RAM figures are implied.

## Tests on the real hardware (before -Publish)

1. Backup recordings. Build all six variants with the existing builder.
   Verify image fits 3 MiB app; use corrected update, not full erase.
2. C/R/N: check old Wi-Fi connection, remembered PC, calibration and flash
   owner survived. Send `webstatus`. Check IP, .local name, code and correct
   code rejection; verify logs and screen tick normally **with no browser**.
   If ready=0 with connected Wi-Fi, collect heap diagnostics and try again
   after 10s; the web server deliberately refuses to endanger LCD/recorder.
3. Use two or three PCs on Wi-Fi/USB. Open dashboard and graph, select another
   PC in browser; physical display stays unchanged. Click explicit Show to
   change it. Unplug USB to Wi-Fi; each stable ID must stay unique.
4. Let the display record for five minutes at its normal service cadence.
   Collect webstatus, logstatus and queue/drop counters before web traffic.
   On R, repeatedly navigate/touch during live refresh and a large SD CSV
   download. Also close/cancel a download midstream. Verify responsive touch,
   no missing/fault events, no increased drops, compare loop peak/heap before
   and after. Check file grows after another 60-second flush; downloaded prefix
   is complete and corresponds to one PC.
5. Stop one PC during a download. Verify telemetry_lost after ~six seconds,
   immediate emergency flush, resume on return. Confirm another PC keeps
   recording. Try USB CSV while web download active (busy), then after finish
   or cancel (works). With no SD, download flash, wait for live samples,
   verify ownership unchanged; record-all must be unavailable.
6. With SD, open old offline PC archive and unsynced CSV, test archive graph.
   Verify 30-day default, test shorter retention **only on expendable old
   recordings**, and restore desired setting. Test NTP and Wi-Fi restart
   including flush and newly generated code. Test non-touch USB recovery.
7. Test Preview 6: set a test password and verify case sensitivity, wrong
   password cooldown, recovery-code fallback, reboot persistence, change and
   remove. Confirm old web sessions stop working and the password is not
   printed by webstatus. Switch °C/°F from both interfaces and USB; compare
   CPU/GPU and cable readings, live and archive plots, percentages and CSV
   (which must remain Celsius). Confirm settings still work after an
   app-only update. Compare loop timing and heap around password derivation.
8. Overnight soak with browser open and occasional downloads; compare sensor
   service telemetry cadence, missed/invalid packets, pending and dropped
   samples, write failures, internal low-water and PSRAM. Do not publish
   incomplete or untested binaries.

The portable suite runs from `firmware/tests/run_tests.sh` on Linux/WSL;
OpenSSL development headers/libcrypto supply the host PBKDF2 test shim.
Node is optional for browser JS syntax and archive-graph tests. The embedded
HTML is `firmware/web/index.html`. After editing it regenerate
`firmware/src/web_page_gzip.h` with `py firmware/web/embed.py` from repo root.
The generated gzip is committed, so building the firmware requires no
additional Python dependency.
