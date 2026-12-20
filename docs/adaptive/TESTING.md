# Testing plan

No hardware result is claimed until these tests are run and recorded with
generic node labels only.

## Build tests

- Fresh clone builds:
  - `heltec_v4_companion_radio_ble`
  - `heltec_v4_companion_radio_usb`
- Adaptive TX disabled build behaves like upstream except the quick page.
- No new compiler warnings in touched files.
- Binary size and RAM delta recorded.

## Unit / simulation tests

Controller tests with synthetic samples:

- boot starts at ceiling;
- strong confirmations step down at most 2 dB per send;
- deadband prevents hunting;
- floor and ceiling clamp;
- first loss steps up 4 dB;
- second loss jumps to ceiling;
- stale confidence returns toward ceiling;
- urgent/advert/discovery always use ceiling;
- radio preset change resets learned state;
- forwarding mode disables adaptation.

## Bench RF tests

Use attenuators or a controlled RF path where possible. Record conducted or
radiated power separately from requested dBm.

- Verify requested TX steps change actual output monotonically.
- Verify queue stamping: originated low-power packet followed immediately by
  ceiling packet does not leak power settings between packets.
- Verify ACK SNR and flood-echo SNR are attributed to the correct send.
- Verify duplicate echoes do not step power down repeatedly for one send.
- Verify no-echo window scales with airtime and does not fire early.

## Field tests

Generic labels only: `handheld-a`, `handheld-b`, `repeater-a`.

- Close-range channel send: power steps down gradually, echo heard.
- Walk-away test: loss steps power up before messages strand at floor.
- Direct-message ACK test at several distances.
- Collision test: loss caused by interference must not cause oscillation.
- Scope test: app-sent and canned channel messages use identical scope
  behaviour.
- Canned UX test: a new user can select channel, preset, cancel, and send
  without coaching; pocket presses do not send.
- Battery test: current meter measurement for TX at ceiling vs adapted
  levels, plus idle/RX baseline. Do not claim battery-life gains from TX
  power arithmetic alone.

## Release gate

- Fresh-clone build passes.
- Public hygiene scan passes.
- Source tag matches binary.
- Known limitations list includes unmeasured boards and amplifier boards.
