# meshcore-adaptive

A direct, minimal fork of [MeshCore](https://github.com/meshcore-dev/MeshCore)
companion firmware for handheld nodes, adding:

1. **Adaptive transmit power** — use only as much RF power as the nearest
   usable path needs, instead of always transmitting at the configured
   ceiling.
2. **Simple on-device canned messages** — send a preset channel message with
   one button, without a phone, keyboard, or full standalone operating
   system.

Status: **implemented and bench-verified** on Heltec V4 (branch
`adaptive-v1.19`, based on upstream `companion-v1.19.0`): adaptive TX
stepped down from the configured ceiling on heard-repeat confirmations
with no losses in bench tests, and the stock UI gained a Quick canned-
message page. Adaptive TX is opt-in (`set adaptive on` via CLI) and
defaults off. No release is published yet.

## Why

Fixed high transmit power makes sense for mains-powered repeaters. It is a
poor default for a battery handheld sitting close to a repeater: it wastes
energy and increases interference/collision footprint.

MeshCore already exposes the pieces needed for a conservative controller:

- configured TX power is a ceiling that can be applied through the radio
  driver;
- direct messages produce ACKs and ACK timeouts;
- flood/channel messages can be recognised when a repeater rebroadcasts them;
- received packets carry SNR, and the radio wrapper exposes last RSSI/SNR;
- the stock companion UI already has one-button pages and channel-send APIs.

This project keeps the wire protocol unchanged. Other nodes see ordinary
MeshCore packets; only the originating handheld chooses a lower initial TX
power and steps up when confirmation is missing.

## Design principles

- Track upstream stable companion releases; start from `companion-v1.19.0`.
- Keep the diff small and upstreamable.
- Adaptive TX is opt-in and default-off until field data proves it.
- Configured TX power remains the ceiling; never exceed user, board, or
  regulatory limits.
- Emergency / help presets, adverts, discovery, and first contact use the
  ceiling.
- No protocol change, no new packet type, no repeater change required.
- No personal data, credentials, private channel material, or location data
  in source, examples, logs, or tests.

## Planned first target

- Heltec WiFi LoRa 32 V4 companion BLE/USB builds
  (`heltec_v4_companion_radio_ble`, `heltec_v4_companion_radio_usb`).
- Other boards only after the controller is proven and board TX limits are
  audited.

## Documents

- [Design](DESIGN.md)
- [Adaptive TX algorithm](ADAPTIVE-TX.md)
- [Battery audit and settings](BATTERY.md)
- [Canned-message UX](CANNED-MESSAGES.md)
- [SOS beacon and advert battery telemetry](SOS-BEACON.md)
- [Upstream tracking and licensing](UPSTREAM.md)
- [Testing plan](TESTING.md)

## License

MIT. MeshCore is MIT licensed; upstream copyright and permission notices must
be retained in every copy or substantial portion. See upstream `license.txt` in the repository root and `NOTICE`.

Upstream tracking is automated: a weekly GitHub Actions check
(`.github/workflows/upstream-sync.yml`) looks for newer upstream
companion tags, attempts the merge on a sync branch, and opens a PR
for human review (or an issue on conflict). It never merges or
force-pushes on its own. See [Upstream tracking](UPSTREAM.md).
