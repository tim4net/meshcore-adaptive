# Design

## Scope

`meshcore-adaptive` is a direct fork of upstream MeshCore companion firmware.
It is not a new mesh protocol and not a standalone phone replacement.

Initial changes are deliberately narrow:

1. an opt-in adaptive TX controller in the companion layer;
2. one additional stock-UI page for canned channel messages;
3. small persisted preferences for both features;
4. diagnostics that report power decisions without logging message contents,
   identities, channel secrets, or location.

## Upstream baseline inspected

- Upstream: `meshcore-dev/MeshCore`
- Baseline tag: `companion-v1.19.0`
- Inspected commit: `a292187` (`Merge branch 'dev'`)
- License: MIT, copyright Scott Powell / rippleradios.com
- Build system: PlatformIO
- First board family: Heltec WiFi LoRa 32 V4
- Companion environments:
  - `heltec_v4_companion_radio_ble`
  - `heltec_v4_companion_radio_usb`
- Board TX definitions inspected: `LORA_TX_POWER=10`,
  `MAX_LORA_TX_POWER=22`. The board comment notes final output can be 22 dBm;
  actual radiated power must be measured per board/antenna before claiming
  energy savings.

## Relevant upstream architecture

### TX power path

- `NodePrefs.tx_power_dbm` stores configured power.
- Companion startup and `CMD_SET_RADIO_TX_POWER` call
  `radio_driver.setTxPower(...)`.
- `RadioLibWrapper::setTxPower(int8_t)` calls the radio output-power setter.
- Companion validates requested power against `-9..MAX_LORA_TX_POWER`.

Design consequence: treat `tx_power_dbm` as the ceiling. The adaptive
controller owns a separate volatile `current_tx_dbm`; it must not rewrite the
persisted ceiling as it adapts.

### Send paths

- Direct text: `BaseChatMesh::sendMessage(...)`, flood or direct route,
  expected ACK tracked, `txt_send_timeout` armed.
- Channel text: `BaseChatMesh::sendGroupMessage(...)`, flood scoped by the
  companion override `MyMesh::sendFloodScoped(...)`.
- `Mesh::sendFlood`, `sendDirect`, and `sendZeroHop` mark originated packets
  as seen before queueing, so a rebroadcast copy is recognisable as a
  duplicate/heard repeat rather than a new message.
- `Dispatcher::checkSend()` is the final outbound queue/radio start point.
  Per-packet power metadata does not currently exist in `Packet` or the
  outbound queue.

Design consequence: version 1 should set radio power immediately before an
originated send is queued and restore/retain it under controller ownership.
That is simple but has a queue race if unrelated packets are already queued.
The robust version adds an internal, non-wire `tx_power_dbm` field to queued
packets and applies it in `Dispatcher::checkSend()` immediately before
`startSendRaw`. That field must never be serialised.

### Feedback signals

- Direct ACK: `BaseChatMesh::onAckRecv(...)` and companion
  `MyMesh::processAck(...)`.
- ACK timeout: `BaseChatMesh::loop()` calls `onSendTimeout()`; companion
  implementation is currently empty.
- Flood echo: originated packet hash is marked seen; a repeater copy can be
  detected before duplicate suppression. `MyMesh::filterRecvFloodPacket(...)`
  is an existing companion hook, but final implementation must verify it sees
  duplicates early enough on every route/scope.
- Link quality: `Packet::getSNR()` is populated by the dispatcher;
  `Radio::getLastRSSI()` / `getLastSNR()` expose radio measurements.
- Advert/discovery packets can provide recent neighbour/repeater SNR samples,
  but must not be over-trusted as proof of the reverse path.

### Stock UI

- Heltec V4 companion uses `src/helpers/ui/companion-new/UITask.cpp`.
- One-button mapping already distinguishes click, double-click, triple-click,
  and long-press.
- Home screen pages already perform actions such as advert and discovery.
- Channel configuration and `sendGroupMessage(...)` already exist.

Design consequence: add one `Quick` page/screen to the stock UI instead of
replacing the UI. No keyboard, contact browser, settings tree, or message
history is required.

## Prior art and differentiation

A MeshCore-Solo branch already implements adaptive power control using ACK
SNR, flood-echo SNR, EWMA smoothing, deadband, and step-up on lost
confirmation. That proves the feedback approach is feasible without a
protocol change.

This project differs in scope:

- direct upstream companion fork, not a full standalone UI;
- minimal canned-message page only;
- conservative floor and confirmation rules aimed at handheld reliability;
- small, reviewable patches intended to be upstreamable;
- explicit no-personal-data logging and test methodology.

Prior-art code must not be copied without checking its exact license and
attribution requirements. Prefer an independent implementation from the
algorithm specification in this repository.

## Non-goals for version 1

- Repeater adaptive TX.
- RX duty cycling.
- New routing, scopes, packet types, or ACK semantics.
- Automatic retry that duplicates user messages without clear UI/app state.
- Full on-device chat, keyboard, contact management, or settings.
- Claims of battery-life improvement without current measurements.
