# Full EmojiPad backport plan — intentionally not applied yet

This preview changes **PC Stats Display**, the shared Rust Windows service and
PC Mini IPMI only. Do not assume the full EmojiPad firmware understands E5/E6/E7.

After testing the standalone PC Stats build, add the following optional
features to the full EmojiPad firmware:

1. Advertise the optional `X/1` capability in its existing EPTM HID feature
   response, only after its handlers have been implemented and tested.
2. Decode E5 hostname chunks (up to 36 safe ASCII bytes) and E6 UTC Unix
   milliseconds. Never treat arbitrary host input as a trusted filesystem
   path, shell command or GPIO configuration.
3. Decode E7 GPU cable A/B in 0.1 C and expire after six seconds. Missing
   sensors must remain unavailable; they must not appear as 0 C.
4. Display the optional readings on an appropriate system telemetry page.
5. If the full EmojiPad keeps logs, write a versioned optional record or
   preserve its established format without erasing existing data.
6. Retain the unmodified E3 six-reading report and E4 CPU/GPU identity packets.
7. Run the full firmware HID/CDC/Stream Deck regression suite. The new messages
   must not interfere with macro execution or USB reconnect handling.

The shared service can be upgraded independently: it checks `X/1` before
sending optional messages, so existing EmojiPad firmware sees only E3/E4.
See [OPTIONAL_TELEMETRY_PROTOCOL.md](OPTIONAL_TELEMETRY_PROTOCOL.md).
