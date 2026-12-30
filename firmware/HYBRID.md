# 0.6.4-preview.2 — USB and Wi-Fi together

Source-only development build, tested with portable C++ models and mock
storage; build the six physical targets and run the hardware tests before
publishing. Install canonical **PC Stats Sensor Service 0.3.12** first.
0.3.11 can send multicast; 0.3.12 adds the stable machine ID over USB.
The old USB protocol is still supported for live viewing. Without the ID
we deliberately do not append an unlabelled USB stream to an identified
archive, even if its hostname appears to match; this avoids mixing PCs.
Update all participating PCs to 0.3.12.

## Operation

- Full USB + Wi-Fi operation; no transport-selection reboot. Home > Wi-Fi
  setup scans and joins a 2.4 GHz network; the password is masked, profile
  and last host ID stored in NVS. Preview.1 settings migrate to v2 on next
  save. Wi-Fi off keeps USB available. Wi-Fi on uses the stored profile.
- Display selects the newly connected USB host once by default. Manual
  PC selection persists until a new USB connection or another manual
  change. A PC on Wi-Fi uses its stable ID to resume viewing.
- A direct USB PC and its multicast stream are one entry. Default USB
  preference gives the corresponding USB report a 250 ms window; if it
  does not arrive, the newer Wi-Fi reading is accepted. No duplication of
  the same stream. Fallback and return preserve selected graph history.
- Recording is independent of displayed machine. The PC list indicates
  preferred live transport, and dashboard status shows USB/Wi-Fi.
- Home > Preferences: auto-select USB, prefer USB, remember PC. All on
  by default. Turning off prefer USB prioritizes Wi-Fi for the matching
  machine while retaining USB as fallback. Wi-Fi off disables network
  telemetry, not the persistent USB preferences.
- Before first setup, USB works without Wi-Fi. Touch setup is available
  on C/R; N/no-touch uses USB serial setup. Reconnecting from USB data
  cable to wall charger may physically power-cycle the ESP32; selection
  persists but live RAM graph history does not survive power loss.
- The directory is bounded to 16 identified/legacy slots per boot
  (up to 15 newly discovered network identities, leaving one direct-USB
  slot). It lives in PSRAM. No silent slot reuse or merging by name.
- Uptime graph history is for the displayed PC, cleared when selecting a
  different computer. A source change alone does not clear it.

## SD and flash

SD: same per-ID directory as preview.1, `/pcstats-net-v1/<ID>/`, day CSV
plus first-observed name metadata. Record off/displayed/selected/all.
Multiple PCs can be saved only when SD is mounted and healthy. Each
recording uses its preferred source. If a card write fails, the affected
queue stops and reports error; it is never silently poured into flash
under a different owner. Reboot after replacing a card. Older anonymous
SD files at `/pcstats-display-v2/` are untouched and directly readable on
the card. No data migration or partition change.

Without SD: the existing ~12-hour CRC-checked flash journal belongs to
**one** stable PC ID. It records that PC even when you view a different
computer. USB/Wi-Fi source switching continues automatically for that
owner. Blank flash automatically binds the first selected, identified PC.
If earlier firmware left an anonymous journal, it stays readable but
**no new rows are written** until you explicitly bind a new owner. Export
the previous archive first, then Home > Recording > Assign displayed PC
> Confirm new owner (or serial `flash bind confirm`). This opens a new
logical generation; the old one will no longer appear in CSV. No bulk
erase, no automatic ownership changes. A generation mismatch after an NVS
write fault prevents writes rather than guessing ownership.

Choose another owner only deliberately after export. On no SD the
recording page offers on/off and owner assignment, never record all or
multiple-PC options. Flash records are batched after 60 seconds, with
immediate queue flushing on loss/resume, fault/warning, export and
high-water. Loss remains six seconds if neither source supplies data.
Unexpected device power loss can lose uncommitted rows. NTP is optional;
sender UTC timestamps work without it. NTP enables device UTC and
recognized SD-file date pruning, as in preview.1. NTP changes still use
a flushed reboot; connecting and choosing sources do not.
Per-PC cable baseline calibration remains follow-on work; the global
legacy USB baseline is not applied across different machines.

## Console (115200, newline)

`setup` scans and prompts for SSID/password; `pcs` lists numbered PCs
and asks selection (or `cancel`); `pc N` selects a discovered PC.
`netstatus` shows source, network, queue and preference diagnostics.

| Command | Effect |
| --- | --- |
| wifi on / wifi off | Enable saved Wi-Fi or turn it off; USB remains available |
| source wifi / source usb | Aliases for Wi-Fi on/off (not exclusive source modes) |
| autousb on/off | Automatically select newly connected USB host |
| preferusb on/off | Prefer USB or Wi-Fi for a matching stable ID |
| remember on/off | Persist last viewed identified PC |
| record all | SD only, record all identified PCs |
| record selected / record toggle N | SD only, explicit selection |
| record displayed | SD only, record selected screen PC |
| record off | Flush/disable new recording in current backend |
| record on | Flash only, enable the saved owner recorder |
| flashstatus | Owner ID, generation, bound/blank and pending state |
| flash bind confirm | Assign displayed identified PC to a NEW flash generation (export first) |
| ntp pool.ntp.org / ntp off | Enable NTP or disable, after flush/reboot |

CSV exporter (close serial monitor first):
```powershell
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -Status
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -ListDays
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -Sd
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -Flash
```

`-Flash` explicitly exports the existing flash journal, which may be
older anonymous data or a different owner than the screen selection.
Default export on no SD refuses a mismatched/unbound owner, rather
than exporting another PC as if it were selected. Get flashstatus first
and label the output accordingly. SD exports selected PC, including
offline known IDs. Read legacy SD recordings directly from card.
Existing export formats and completion checks remain unchanged.

## Morning test sequence — source builds and hardware

1. Update two or three PCs to service 0.3.12 (multicast default on;
   a preserved explicit false must be changed manually). Run Windows
   Listen-Multicast.ps1, verify separate persistent IDs and stable packet
   cadence. Test older EmojiPad/IPMI still receive their USB data.
2. Build all C/R/N and orientations, check size/flash layout unchanged;
   stage with -WebFlash but not -Publish. Update the appropriate display.
3. USB direct on PC1 with Wi-Fi on; `pcs` should show one PC1 entry and
   other PCs. Select PC2 and verify repeated PC1 USB packets don't select
   PC1. Reconnect PC1 and verify it auto-selects once; select PC2 again.
4. With SD and record all, check three files (IDs match sender). Keep PC2
   selected, plug into PC1, then move to charger. PC1's data should switch
   USB -> Wi-Fi; PC2/3 remain network. Reconnect to PC3, verify it selects
   PC3 once and other streams keep recording. Full power removal clears
   only RAM graphs; SD archives and selected ID remain.
5. With no SD, export old flash first (`-Flash`), then bind PC1 if the
   old data has no owner. Verify flashstatus shows PC1's ID and generation.
   Display PC2 and confirm the flash remains PC1. Unplug to Wi-Fi and
   verify same generation/owner. Stop PC1; wait six seconds to verify the
   loss event; restart service and check resumed. Reboot to verify owner.
6. Verify switching to a new flash owner requires explicit confirmation.
   Test no SD record all is rejected. Inspect CSV, temperature units,
   calibration and older USB devices. Do not publish incomplete binaries.

Host tests (Linux/WSL): `sh firmware/tests/run_tests.sh`. New suite tests
exact USB byte fixtures, incomplete tags, per-ID arbitration, no automatic
selection on repeated samples, two PCs with identical names, three-PC SD
recording across USB fallback/reconnect (one row per sample), and actual
flash controller against NOR/NVS mocks including generation mismatch and
legacy protection. Windows/ESP32 native compilers and actual hardware
are not available in this authoring environment.

Plain multicast is unauthenticated and unencrypted; use trusted LANs only.
Preview 4 adds a web server and downloads; see [WEB.md](WEB.md). The earlier USB/Wi-Fi ownership and transport policies remain in effect.
