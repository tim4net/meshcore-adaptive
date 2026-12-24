# Signed firmware update over WiFi (companion builds)

ESP32 companion builds (`ENABLE_FIRMWARE_UPDATE`, on for heltec_v4
ble/wifi/usb) pull a signed firmware image over WiFi when docked and
write it to the inactive OTA slot. Default source is the latest GitHub
release of this repo, per variant, so a node on its owner's home WiFi
updates without any LAN server:

    https://github.com/tim4net/meshcore-adaptive/releases/latest/download/manifest-heltec_v4_ble.txt

(`heltec_v4_wifi` / `heltec_v4_usb` for the other builds; a BLE node can
never fetch a WiFi/USB image.) `set update.url <url>` overrides the
manifest location for LAN/bench use; `set update.url default` restores
GitHub. There is **no update over the LoRa mesh**: at SF9/BW62.5 a
~1.5 MB image is hours of airtime (see below), and MeshCore has no such
feature. There is **no channel/DM trigger** — any channel-key holder
must not be able to push firmware to crew nodes.

Triggers: the companion CLI, plus docked auto-check. When WiFi comes up
(power gate on BLE builds) and every 6 h while it stays up, a node with
`update.auto_check 1` (default) fetches and verifies the manifest in a
background task and flags availability in `get update`. With
`update.auto_apply 1` (default since adaptive.15, after three proven
docked auto-apply cycles on the canary radio) it also installs a
verified newer release and reboots. Either setting can be turned off
per node. On BLE builds, applying drops BLE before the download
(BLE+WiFi+TLS exhausts internal heap; mbedTLS buffers are routed to
PSRAM) and the reboot restores it; a failed apply leaves BLE down
until the next reboot, mesh/WiFi continue. Auto-check contacts github.com,
which sees the node's public IP; turn it off if that matters.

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
- The manifest/image may be served over plain HTTP on a LAN, and the
  GitHub HTTPS fetch follows redirects to asset storage with TLS as
  encryption only (no CA pinning): integrity and authenticity come from
  the signature, not the transport or the host. A compromised GitHub
  account, mirror, or CDN still cannot install unsigned firmware; the
  worst it can do is withhold updates or replay an older signed release
  (rejected by the version check unless forced). Confidentiality is not
  provided; firmware is not secret.
- Rollback safety: ESP-IDF app rollback is enabled. A freshly updated
  image stays pending-verify until the mesh loop has run healthily for
  60 s, then it is marked valid. A crash-looping image never reaches
  that mark and the bootloader returns to the previous slot on reset.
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
# per node, once (pubkey + home WiFi); URL defaults to GitHub latest
#   set update.pubkey <hex from genkey>
#   set wifi.ssid <home ssid> / set wifi.pwd <pwd> / set wifi.enabled 1
#   optional second network (e.g. another house/camp), up to 4 total:
#   set wifi.ssid2 <ssid> / set wifi.pwd2 <pwd>   (ssid3/ssid4 likewise)
#   get wifi.networks / get wifi.status          (verify slots + join)
#   get update          (version, slots, auto flags, availability)
#   get update.url      (effective manifest URL)
#   update check / update apply / update rollback
#   set update.auto_check 0|1 / set update.auto_apply 0|1
#
# per release (builds all variants, signs manifests, publishes assets):
#   1. bump FIRMWARE_VERSION, commit, push (CI gate runs)
#   2. tools/firmware_release.py --version vX --key <key> --prerelease
#   3. canary: set update.url <prerelease manifest url> on one node,
#      prove check/apply/boot/identity/rollback on hardware
#   4. tools/firmware_release.py --version vX --key <key> \
#        --canary-note "<what the canary proved>"
#      (full release; releases/latest now serves it to every node)
```

WiFi must be configured (`set wifi.ssid`, `set wifi.pwd`,
`set wifi.enabled 1`); on BLE builds the power gate starts WiFi when the
node is USB-host powered with battery >25%. Up to 4 networks can be
saved (`wifi.ssid2`..`wifi.ssid4`); on WiFi start the node scans and
joins the strongest saved network present, falling back to slot order
with bounded attempts and a 60 s backoff. If WiFi is down when
`update check/apply` runs, the updater joins a saved network itself
(same selection).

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

## CI gate and the emulator question

`.github/workflows/adaptive-ci.yml` runs on the adaptive branch: native
unit tests, builds of all three heltec_v4 companion variants, and
`tools/check_firmware_image.py` (ESP image magic, embedded app-desc
version matches `FIRMWARE_VERSION`, size fits the 6.25 MB OTA slot).
That proves the code tests, builds, and packages correctly. It does
**not** prove the image boots.

Neither available emulator boots this firmware to a meaningful
milestone, so there is deliberately no emulator pass in CI:

- Espressif QEMU (`esp32s3`) models CPU/flash/UART/timers/crypto but not
  WiFi, BLE, USB, general-purpose SPI, or I2C. Our setup probes the
  SX1262 over SPI and the OLED over I2C; radio init fails and setup
  halts. A green run would only prove the bootloader starts.
- Wokwi simulates ESP32-S3 with WiFi/SPI/I2C and runs in CI, but has no
  SX1262 part (a custom chip would have to be written and maintained),
  does not simulate BLE, OTA is not meaningfully testable there, and CI
  needs a `WOKWI_CLI_TOKEN` account secret.

Boot proof is therefore: (1) the on-device canary required before a
full release (above), and (2) ESP-IDF rollback with mark-valid after
60 s of healthy loop, so a bad auto-applied image returns to the
previous slot instead of bricking the node.
