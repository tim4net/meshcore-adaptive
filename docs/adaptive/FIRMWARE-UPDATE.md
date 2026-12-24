# Signed firmware update over WiFi (companion builds)

ESP32 companion builds (`ENABLE_FIRMWARE_UPDATE`, on for heltec_v4
ble/wifi/usb) can pull a signed firmware image over WiFi when docked and
write it to the inactive OTA slot. There is **no update over the LoRa
mesh**: at SF9/BW62.5 a ~1.5 MB image is hours of airtime (see below), and
MeshCore has no such feature. There is also **no automatic update** and
**no channel/DM trigger** — any channel-key holder must not be able to push
firmware to crew nodes. The only trigger is the companion CLI (app command
line over BLE, USB serial, or the WiFi TCP port), i.e. someone already
paired to that node.

## Partition layout

heltec_v4 uses `default_16MB.csv`: `app0` at 0x10000 and `app1` at
0x650000, 0x640000 (6.25 MB) each, plus `otadata`. Dual-slot OTA already
exists on every unit flashed with the standard layout — no migration flash
is needed. The previous slot is left intact until the next update, so
`update rollback` can return to it.

Note the upstream repeater/room-server OTA (`startOTAUpdate`) is a
different thing: an open `MeshCore-OTA` SoftAP with an unsigned web
upload. Companion builds do not enable it.

## Trust model

- The manifest is a small text file (`version`, `size`, `sha256`, `url`,
  `sig`). `sig` is an Ed25519 signature over a canonical payload binding
  version + size + SHA-256 + URL, verified against the public key
  provisioned on the node (`set update.pubkey <64 hex>`).
- The downloaded image must match the signed size and SHA-256 before
  `Update.end()` commits it. A tampered manifest, image, or server cannot
  install unsigned firmware.
- Version must be newer than the running firmware unless
  `update apply force` is used (reinstall/bench testing).
- The manifest/image may be served over plain HTTP on a LAN: integrity and
  authenticity come from the signature, not the transport. Confidentiality
  is not provided; firmware is not secret.
- Residual risk: the WiFi TCP companion port (5000) is unauthenticated, so
  anyone who can reach it can already use the node identity and could also
  trigger `update apply`/`update rollback`. They still cannot install
  unsigned firmware; worst case is a signed upgrade or a rollback to the
  previous signed slot. Keep TCP on a trusted LAN / IoT VLAN, never
  port-forward it.
- The signing private key must never be committed. Generate it once with
  `tools/firmware_update_sign.py genkey`, keep it chmod 600 / offline, and
  provision only the public key to nodes. Losing it means nodes need a USB
  flash (or a pubkey change over paired CLI) before they accept updates
  again. Anyone holding it can sign firmware every provisioned node will
  accept — treat it like a release key.

## Use

```sh
# once, on the release machine
tools/firmware_update_sign.py genkey --key ~/.meshcore-update-key.pem
# per release
tools/firmware_update_sign.py sign --key ~/.meshcore-update-key.pem \
  --bin firmware.bin --version v1.19.0-adaptive.3 \
  --url http://192.168.1.10:8000/firmware.bin --out manifest.txt
# serve manifest.txt + firmware.bin on the LAN, then per docked node:
#   set update.pubkey <hex from genkey>     (once)
#   set update.url http://192.168.1.10:8000/manifest.txt
#   update check
#   update apply        (reboots into the new slot)
#   update rollback     (reboots back to the previous slot)
#   get update          (version, slots, config state)
```

WiFi must be configured (`set wifi.ssid`, `set wifi.pwd`,
`set wifi.enabled 1`); on BLE builds the power gate starts WiFi when the
node is USB-host powered with battery >25%. If WiFi is down when
`update check/apply` runs, the updater joins the configured network
itself.

## Why not over the mesh?

Acadiana settings are SF9, BW 62.5 kHz, CR 5. A 200-byte LoRa packet at
those settings is roughly 2.0 s of airtime. A 1.5 MB image is ~7,500 such
packets before overhead, retries, and duty-cycle politeness: ~4.2 hours of
continuous transmit airtime for one hop, multiplied by every repeater that
forwards it, on a shared community mesh. That is not an updater, it is a
denial of service. Docked WiFi does the same job in seconds.

## Advert heartbeat

Companion nodes do not advert periodically on their own (repeaters do:
2 min local / 47 h flood by default). `set advert.interval <0|5-240>`
enables an opt-in zero-hop advert every N minutes (0 = off, default).
Zero-hop only — it never floods repeaters. Combine with
`set advert.batt on` for coarse battery in adverts.
