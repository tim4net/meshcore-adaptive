# Adaptive TX algorithm

## Goal

Choose the lowest initial TX power likely to reach a repeater or direct peer,
while failing upward quickly. Reliability outranks energy saving.

## Terms

- **Ceiling**: user-configured `tx_power_dbm`, clamped by board maximum.
- **Floor**: lowest adaptive power. Initial proposal: `2 dBm` for handheld
  builds, configurable, never below board/radio minimum.
- **Current**: volatile power selected for the next originated packet.
- **Confirmation**: direct ACK, or a heard repeater rebroadcast of an
  originated flood packet.
- **Margin**: received SNR minus the approximate demodulation floor for the
  configured spreading factor.

Approximate SNR floor used for control only:

```text
floor_snr(sf) = -7.5 - 2.5 * (sf - 7) dB, for sf 7..12
margin = snr - floor_snr(sf)
```

This is a control heuristic, not a receiver specification.

## State

Persist only user preferences:

```text
adaptive_tx_enabled = false
adaptive_tx_floor_dbm = 2
adaptive_tx_target_margin_db = 12
adaptive_tx_hybrid_enabled = false
adaptive_tx_hybrid_start_dbm = 12
```

Keep volatile:

```text
current_tx_dbm = ceiling at boot
ewma_margin_db = unset
consecutive_losses = 0
last_confirmation_ms = 0
pending_confirmation = none | direct_ack | flood_echo
```

Do not persist learned power across reboot in version 1. A moved handheld
must not wake up whispering in a new place.

## Initial power selection

1. If adaptive TX is disabled, use ceiling.
2. At boot, after radio-parameter change, after long idle, or when no recent
   confirmation exists, use ceiling.
3. After a confirmation, update EWMA margin with alpha `0.35`.
4. Adjust current power proportionally, capped to `-2..+2 dB` per confirmed
   send, with a `±2 dB` deadband around target margin.
5. Clamp to `[floor, ceiling]`.
6. Age confidence: if the last confirmation is older than 15 minutes, move
   halfway back toward ceiling; after 60 minutes, use ceiling.

Example: a strong repeater echo with 24 dB margin against a 12 dB target
allows at most a 2 dB reduction for the next send. It does not jump straight
to the floor.

## Confirmation handling

### Direct messages

- On ACK, sample ACK packet SNR and update the controller.
- On ACK timeout, count a loss.
- Existing app retry behaviour remains authoritative. The controller raises
  power for the next attempt; it does not silently create a duplicate message
  on its own in version 1.

### Channel / flood messages

- Hash the originated packet using the existing packet-hash rules, excluding
  mutable path bytes.
- Watch for a rebroadcast copy for a bounded window. Initial proposal:
  `max(6 seconds, 4 * estimated airtime)`, capped for the radio preset.
- On echo, sample echo SNR and update the controller.
- On no echo, count a loss for future sends. Do not automatically resend the
  same channel message in version 1; duplicate group messages are worse than
  a conservative next-send power increase. A later version may offer an
  explicit, UI-visible retry.

### Loss response

```text
first consecutive loss:  current += 4 dB
second consecutive loss: current = ceiling
any confirmation:        consecutive_losses = 0
```

Loss is ambiguous — collision, duty-cycle delay, scope mismatch, repeater
policy, or a peer being offline can look like insufficient power — so the
controller must not oscillate downward immediately after a loss.

## Hybrid start-low/escalate (opt-in, default off)

Sparse messaging means the controller mostly lives in cold start.
Hybrid mode (`set adaptive.hybrid on`, start power
`set adaptive.hybrid_start 12`) trades a possible failed first attempt
for not spending ceiling power on the common good-coverage case:

- Recent confirmation: start at the remembered learned power.
- No recent confirmation (boot, or confirmation older than 60
  minutes): start at the hybrid start power, clamped to
  [floor, ceiling].
- Probe-down is earned, not assumed: after three consecutive
  confirmations with no intervening loss, current power drops 2 dB
  for the next send and the success count restarts. In hybrid mode
  this replaces the per-confirmation margin step-down so the two
  rules do not stack; a weak-margin confirmation still steps power
  back up and restarts the count. A miss at the freshly probed level
  recovers symmetrically: +2 dB back to the remembered known-good
  level. A miss at a level that was working, or a second consecutive
  miss, uses the coarse ladder below.
- Channel/flood text with no heard repeat before the echo deadline is
  resent as the same packet on a coarse-to-fine ladder: +6, +6, +3,
  +3 dB, then the ceiling on the sixth transmission (for example
  2 -> 8 -> 14 -> 17 -> 20 -> ceiling). Nodes that already saw the
  packet suppress the duplicate.
- Direct messages keep app retry; the retry picks up the escalated
  power after the ACK-timeout loss.
- Urgent, advert, control, and forwarding traffic always uses the
  ceiling and never resends.

Default off until drive-tested. See [BATTERY.md](BATTERY.md).

## Always-ceiling traffic

Use ceiling regardless of learned state for:

- adverts;
- discovery/control requests;
- first direct contact / path establishment;
- canned presets marked `urgent`;
- any send after radio preset, antenna, or board-profile change;
- relay/forwarded traffic if client-repeat is enabled. Adaptive TX should
  disable itself while forwarding is enabled, because a relay must be
  predictable.

## Queue safety

Preferred implementation:

1. Add an internal queued-packet TX power field, defaulting to ceiling.
2. Originated companion sends stamp the selected power.
3. Forwarded, ACK, advert, and system packets stamp ceiling unless a later
   design proves otherwise.
4. `Dispatcher::checkSend()` applies the stamped power immediately before
   `startSendRaw`.
5. The field is never written to the wire, packet hash, storage, or logs with
   packet contents.

Fallback for a first bench prototype only: set radio power before queueing an
originated packet when the outbound queue is empty. Do not ship that race.

## Logging

Opt-in debug log fields only:

```text
event, route_class, sf, bw_khz, tx_dbm, ceiling_dbm,
snr_db, rssi_dbm, margin_db, result, loss_count
```

Never log message text, sender/recipient names, public keys, channel names or
secrets, coordinates, IP addresses, hostnames, or credentials.

## Safety limits

- Respect board maximum, user ceiling, regional rules, and duty-cycle limits.
- Lower power does not authorise higher duty cycle.
- A missing or wrong antenna remains a hardware hazard at any power.
- External power amplifiers require a board-specific measured gain table;
  generic dBm requests must not be treated as radiated power.
