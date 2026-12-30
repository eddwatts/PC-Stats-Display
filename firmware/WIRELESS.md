> Historical preview 1 guide; use [HYBRID.md](HYBRID.md) for preview 2.

# Wireless preview 1 (0.6.4-preview.1)

This is a source-only development preview for N/R/C and flipped variants.
Use PC Stats Sensor Service 0.3.11 with multicast enabled and its default
239.255.77.77:47777. Existing USB HID, USB CSV and partition layout are
unchanged. Choose **Update**, never full erase simply to enable Wi-Fi.
Back up old recordings first. Firmware size and physical display builds
still need verification on the Windows toolchain.

## Setup

- Power via USB (a suitable USB power adapter suffices after configuration).
  ESP32-S3 uses 2.4 GHz Wi-Fi. An Ethernet PC can also send to the display
  if the LAN bridges multicast to the Wi-Fi network.
- C/R: tap Home, then Wi-Fi setup. Scan, choose an SSID, enter a password
  with the keyboard (blank only for an open network), confirm. Manual SSID
  entry supports hidden networks. Wi-Fi credentials and last PC selection
  are stored in NVS; do not share raw flash dumps. The password is masked.
- After flushing queued recordings and rebooting, wait for connection.
  Home > Select computer lists the discovered hosts. Pick one. Its random
  identifier, not hostname or DHCP address, is saved. If it is absent, the
  display waits rather than silently showing another PC.
- N/no-touch: use a USB serial terminal on the run-mode COM port, 115200,
  newline enabled. Disable local echo while entering passwords and do not
  record the terminal session. Send `setup`, then the Wi-Fi number or
  `hidden`, SSID if prompted, then password (or `-` for open). Reopen
  the COM port after reboot, then send `netstatus` and `pcs`. Enter the
  number of the PC or `cancel`. The user must explicitly request the list
  after reconnect to preserve the quiet CDC exporter interface.
- `source usb` returns to ordinary USB display mode; `source wifi`
  restores the saved Wi-Fi profile. C/R have equivalent Home buttons.
  The USB HID device remains enumerated in Wi-Fi mode but the firmware
  consumes only the selected network stream; USB and wireless data
  never mix. USB standby can be woken with touch on C/R.
- `ntp pool.ntp.org` or `ntp <your-local-NTP-host>` enables UTC time
  synchronization across reboot. C/R Home > Enable NTP uses pool.ntp.org.
  `ntp off` disables it. It is off initially. Sender UTC is available
  without NTP; independent local NTP permits safe automatic age pruning.
  NTP needs network reachability and DNS if using a host name.

## Recorder

**With a mounted SD card only**, Wi-Fi recording selections are:

| Command | Meaning |
|---|---|
| record off | Stop new wireless recordings; flush existing queues |
| record displayed | Only the PC displayed (default) |
| record selected | Explicit saved PC set |
| record toggle N | Add/remove host number N from explicit set (max 8) |
| record all | Every discovered host (max 16 per boot) |

The Home recording menu is hidden without SD storage. Network recording
commands reject requests without SD. Each host has its own persistent
directory under `/pcstats-net-v1/<32-character-id>/`, one CSV per UTC day
and a first-observed `machine.json` label. Names can change without losing
the history; duplicate computer names are still separate by ID.
The existing USB archive remains in `/pcstats-display-v2/`. Do not merge
files merely because two machines have the same name.

The displayed live graph uses existing PSRAM storage, up to 12 hours at
nominal one-second intervals from the time that machine was selected.
Switching computers clears the on-screen ring but does not delete SD
history or stop other selected recording queues. Each PC gets a lazy
PSRAM queue; at a 1–3 second source cadence the normal flush is 60 seconds
and the loss/fault, resume and high-water path is immediate.
A powered-off PC no longer transmits; the display remains powered and
records the loss event after six seconds. Sudden loss of display power
can still lose uncommitted data. There is no promise of lossless UDP.

For the first preview, **Wi-Fi without SD is live/graph-only**. The USB
mode still has the original ~12-hour flash fallback and read-only export.
We deliberately do not overwrite or mix the anonymous USB flash history
with a remote machine. Single-PC wireless flash recording with an explicit
owner/migration policy and the embedded web interface are follow-on work.
An SD write failure halts the affected wireless recording queue rather
than corrupting an unlabelled flash archive; inspect netstatus and safely
reboot after correcting the media failure. Hot remount is not supported.

With device NTP synchronized, retention prunes recognized, header-valid
daily recordings of discovered/recorded PCs older than today plus the
previous 29 UTC dates. Without NTP, date-based deletion is disabled.
Unseen PC folders and unsynchronized files are not age-pruned.
Check free space manually in this preview. One day is capped at 16 MiB.
Do not depend on this device as your only backup.

## Export and test

Use the existing PowerShell exporter in USB CDC, even when telemetry is
wireless. It exports the currently selected PC's record directory.
Choose another PC with `pc N` (after discovery) to export that machine.
Close serial terminal first:

```powershell
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -Status
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -ListDays
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -Sd
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -Date 2026-12-29
.\firmware\Export-PCStatsCsv.ps1 -Port COM12 -Flash
```

`-Flash` reads only the prior USB archive, not the network host. The CSV
columns remain compatible with previous exports. Direct SD card access
after safe power-off is another option.

`netstatus` reports network mode, connection, IP, multicast join, packet
rejections, malformed frames, selected ID, SD status, pending/dropped
records, failure counters and NTP. `pcs` prompts for a selection; enter
`cancel` before issuing more serial commands. Because setup prompts accept
case-sensitive secrets, finish or cancel them before CSV export.

### First hardware checks (do not publish yet)

1. Build all existing environments. Check app image fits existing slot.
2. Update one spare/test unit with the matching variant. Check original
   USB mode with 0.3.10 or 0.3.11 service and the export before enabling Wi-Fi.
3. Enable sender on two PCs; check Windows listener first. Join the same
   trusted LAN from the display, select PC A, verify against real readings.
4. Power from a USB charger. Reboot display; verify remembered network and
   PC. Stop A for at least six seconds; verify loss and recovery.
5. Fit SD while powered off, enable record all, observe A and B for at least
   two minutes; switch displayed PC; stop B and export both archives. Check
   IDs, sample values and independent telemetry_lost markers.
6. Reboot without SD; verify recording options are absent/rejected and USB
   journal remains readable. Switch back to USB and check old flash fallback.
7. Test bad credentials/recovery, resistive keyboard calibration, C/R/N,
   sleep and reboot, NTP skew, 30-day pruning and exporter on Windows.

## Scope and security

Multicast is plain UDP, no authentication/encryption. The ID identifies a
machine's archive but is not proof of identity; a host on the same LAN
could spoof telemetry or flood the receiver. Do not expose the stream on
public Wi-Fi, route it to the internet, or connect it to safety controls.
On enterprise networks, use trusted VLAN boundaries and narrowly scoped
firewall rules. Multicast may be blocked by client isolation or router/AP
settings. Discovery is bounded at 16 IDs seen per boot, old slots are not
reassigned; no network commands or PC control are implemented.
No web server, cloud service or remote update endpoint in this preview.
