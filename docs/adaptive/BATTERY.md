# Battery audit and settings

Idle draw is the battery story on a companion handheld, not transmit
power. The radio spends its life listening with BLE up; a one-second
transmit is a rounding error next to an idle hour. Adaptive TX helps
during active back-and-forth, but the wins that matter are BLE
advertising/connection parameters, idle yield, and keeping WiFi/mDNS
from starting accidentally.

Impact figures below are vendor/datasheet class, not measured on a
specific unit. A current-meter bench test (idle, screen off, BLE
connected and disconnected, before/after) should gate any battery-life
claim.

## Implemented

- **BLE advertising interval** (ESP32): 500-1000 x 0.625 ms (about
  312-625 ms) on enable and on disconnect-restart, instead of the fast
  stack default. Discovery still lands in about a second.
- **BLE connection parameters** (ESP32): on connect, request a
  30-60 ms connection interval, slave latency 0, 4 s supervision
  timeout. The phone may counter with its own parameters; harmless.
- **WiFi/mDNS guard**: BLE companion builds default `wifi_enabled` to
  off, and mDNS starts only when WiFi actually started. WiFi-only
  builds keep the enabled default. Note: units provisioned before this
  change may have `wifi_enabled=1` saved in prefs; set
  `wifi.enabled 0` explicitly on those.
- **WiFi power gate** (BLE companion builds, ESP32): with
  `wifi.enabled 1` and an SSID set, the WiFi TCP companion interface
  (port 5000, unauthenticated) plus mDNS start/stop at runtime instead
  of at boot. Start requires external power sustained 3 s and battery
  above 25%; stop on power loss after a 15 s grace, battery at/below
  20% sustained 30 s, or prefs being cleared/disabled (immediate).
  CLI prefs edits apply live, no reboot. BLE runs throughout, and a
  desktop client can hold the TCP interface while a phone holds BLE.
  External-power sense is board-specific: on Heltec V4 there is no
  VBUS/charger GPIO, so it is USB SOF frames from a host enumerating
  the native USB Serial/JTAG (`HWCDC::isPlugged()`, not
  `isConnected()`: the latter needs the host to read/write the CDC
  port, which nobody does after an OTA software reboot, so WiFi
  stayed off until a hardware reset — fixed adaptive.22). A
  computer/dock counts, a dumb wall charger or
  charge-only cable does not and cannot be detected. WiFi-only builds
  are not gated (headless docked nodes keep always-on WiFi). Only run
  the TCP companion on a trusted LAN; never port-forward it.
- **Idle yield** (ESP32): the companion loop delays 1 ms when no
  outbound work is queued, letting FreeRTOS/BLE tasks run instead of
  busy-spinning. This is not light sleep.
- **BLE debug logging** removed from the Heltec V4 BLE companion builds.
- **Adaptive TX**: floor 2 dBm, target margin 12 dB, at most -2 dB per
  confirmation, fast step-up on loss, urgent/advert/forwarding always
  at the configured ceiling. The Heltec FEM power amplifier stays in
  full-PA mode on TX, so chip-power step-downs do not cut TX current
  proportionally to dB.

## Hybrid start-low/escalate (opt-in, default off)

Sparse messaging means adaptive TX mostly lives in cold start: the
first message after silence has no fresh evidence. Hybrid mode
(`set adaptive.hybrid on`, requires `set adaptive on`) changes the
cold start:

- Recent confirmation: start at the remembered learned power.
- No recent confirmation: start at `adaptive.hybrid_start`
  (default 12 dBm, clamped to [floor, ceiling]).
- After three consecutive confirmations with no intervening loss,
  current power probes down 2 dB and the success count restarts.
  A miss at the probed level recovers symmetrically (+2 dB to the
  remembered known-good level); any other miss escalates coarse.
- Channel/flood text with no heard repeat before the echo deadline is
  resent hotter on a coarse-to-fine ladder: +6, +6, +3, +3 dB, then
  the ceiling on the sixth transmission (e.g. 12 -> 18 -> ceiling,
  or remembered 2 -> 8 -> 14 -> 17 -> 20 -> ceiling). The resend is
  the same packet; nodes that already saw it suppress the duplicate.
- Direct messages keep app retry; the retry picks up the escalated
  power after the ACK-timeout loss.
- Urgent presets, adverts, control traffic, and forwarding always use
  the ceiling and never resend.

Trade-off: a fringe message pays for failed attempts first (extra
airtime and latency) in exchange for not spending ceiling power on the
common good-coverage case. Default off until drive-tested.

## Per-unit settings

```text
set adaptive on
set adaptive.floor 2
set adaptive.margin 12
set adaptive.hybrid off        (until drive-tested)
set ui.auto_off_delay 15
set display.plugged_on 1     (default; screen stays on while plugged)
```

Screen-on while plugged (`display.plugged_on`, default on): auto-off
is suppressed while external power is present, plug-in wakes the
screen, and the timeout counts from unplug. Idle past the timeout
while plugged dims the OLED to contrast 0x10 against burn-in (key or
message restores 0x7F); dimming reduces but does not eliminate
burn-in on a permanently docked unit -- set `display.plugged_on 0`
there. On Heltec V4 external power means a USB host enumerating:
there is no VBUS/charge-current sense, input wattage is not
measurable, and a dumb wall charger reads as battery.

Keep RX boosted gain on (about 0.7 mA for about 2 dB sensitivity),
GPS off, WiFi off on BLE units, and client-repeat/repeat off
(forwarding disables adaptive TX and adds TX drain). Keep the TX
ceiling at the configured maximum; adaptive handles step-down, and
urgent/advert/first-contact traffic needs the ceiling.

## Not done, bench-gated

- Automatic light sleep with BLE modem sleep (phase 2, multi-x
  potential; needs power-management/tickless-idle configuration the
  prebuilt Arduino libraries do not enable).
- RX duty cycling (risks weak-signal losses).
- Boosted gain off by default, CPU below 80 MHz, manual light sleep
  on the BLE build, Vext cut on screen-off, PA bypass at low adaptive
  power. All need bench measurement first.

## Risks

- Slower BLE discovery/reconnect, about a second class.
- Phones may reject the requested connection parameters and fall back
  harmlessly.
- The WiFi-default change could surprise anyone who provisioned WiFi
  on a BLE build expecting auto-start; `set wifi.enabled 1` restores it.

## Muted channels (notify off)

Public channels can be busy. Mute a channel slot on the device:

- `set notify.channel <idx> off` — messages still queue for later sync,
  but the device does not wake/preview/buzz and does not send the app
  push tickle, so neither device nor phone notifies.
- `set notify.channel <idx> on` — restore notifications.
- `get notify.channels` — show muted-slot bitmasks (slots 0-31, 32-63).

Phone-app per-channel mute is separate and per-handset; set it in the
app as well if the channel should never alert there.
