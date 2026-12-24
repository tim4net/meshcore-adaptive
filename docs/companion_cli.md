# Companion CLI

Since version 1.18 meshcore companion radio firmware has a CLI interface, which can be accessed locally (through companion radio protocol) or remotely via the network.

## Navigation
- [Operational](#operational)
- [Configuration](#configuration)
  - [System](#system)
  - [Radio](#radio)
  - [GPS](#gps)
  - [BLE](#ble)
  - [Wifi](#wifi)
  - [UI](#ui)

## Operational

### Reboot the node
**Usage:** 
- `reboot`

**Note:** No reply is sent.

---

### Power-off the node
**Usage:**
- `poweroff`, or
- `shutdown`

**Note:** No reply is sent.

---

## Configuration

### System

#### View or change this node's name
**Usage:**
- `get name`
- `set name <name>`

**Parameters:**
- `name`: Node name

**Set by build flag:** `ADVERT_NAME`

**Default:** Varies by board

**Note:** Advertised names can use up to 23 bytes when location is included and 31 bytes otherwise. Emoji and Unicode characters may take more than one byte. Names that exceed the available advert space are truncated at a valid UTF-8 code point boundary.

---

#### View this node's firmware version
**Usage:** `ver`

---

#### Configure this node's timezone
**Usage:** 
- `set tz.offset <offset>`
- `get tz.offset`

**Parameters:**
- `offset`: float value of the offset in hours

---

#### Fine-tune the battery reading
**Usage:**
- `get adc.multiplier`
- `set adc.multiplier <value>`

**Parameters:**
- `value`: ADC multiplier (0.0-10.0)

**Default:** `0.0` (value defined by board)

**Note:** Returns "Error: unsupported" if the board doesn't support it. Same command as on repeaters, for boards whose battery divider resistors vary (e.g. DIY ProMicro / Faketec).

---

#### View or change the buzzer state
**Usage:**
- `get buzzer`
- `set buzzer <state>`

**Parameters:**
- `state`: `on`|`off`

**Default:** `on`

**Note:** Only available on boards with a buzzer (`PIN_BUZZER`). This is the same setting as the buzzer toggle in the device UI.

---

### Radio

Radio parameters are common to all roles and handled by `CommonRadioPrefs`.

#### View or change this node's radio parameters
**Usage:**
- `get radio`
- `set radio <freq>,<bw>,<sf>,<cr>`

**Parameters:**
- `freq`: Frequency in MHz
- `bw`: Bandwidth in kHz
- `sf`: Spreading factor (5-12)
- `cr`: Coding rate (5-8)

**Set by build flag:** `LORA_FREQ`, `LORA_BW`, `LORA_SF`, `LORA_CR`

**Default:** `869.618,62.5,8,5`

**Note:** Requires reboot to apply

---

#### View or change this node's transmit power
**Usage:**
- `get tx`
- `set tx <dbm>`

**Parameters:**
- `dbm`: Power level in dBm (1-22)

**Set by build flag:** `LORA_TX_POWER`

**Default:** Varies by board

**Notes:** This setting only controls the power level of the LoRa chip. Some nodes have an additional power amplifier stage which increases the total output. Refer to the node's manual for the correct setting to use. **Setting a value too high may violate the laws in your country.**

---

#### View or change this node's frequency
**Usage:**
- `get freq`
- `set freq <frequency>`

**Parameters:**
- `frequency`: Frequency in MHz

**Default:** `869.618`

**Note:** Requires reboot to apply
**Serial Only:** `set freq <frequency>`

---

### GPS

#### View GPS state
**Usage:**
- `gps`

**Note:** Reports the requested state, receiver activity, last-fix status (last fix gives number of sats and how long ago was the fix), and mode. In periodic mode, `waiting` means the receiver is off between acquisitions; the last fix remains available. `off(hw)` means a hardware GPS switch is off.

---

#### Change GPS state
**Usage:**
- `gps <state>`

**Parameters:**
- `state`: `on`|`off`

---

#### View or change the GPS acquisition period
**Usage:**
- `gps period`
- `gps period <value>`

**Parameters:**
- `value`: `0` for continuous tracking, or a period. The value can be postfixed with `s`, `m`, `h` or `d` to specify the unit (seconds by default).

**Note:** A periodic acquisition stops after receiving a valid fix, then resumes after the configured period.

---

#### View the last GPS fix
**Usage:**
- `gps fix`

**Output:**
- `> Fix (n sat): <lat>, <lon>`: the GPS currently has a fix.
- `> Last fix <age> ago (n sat)[, acq <time>]: <lat>, <lon>`: position of the last valid fix; `acq` is shown only while the receiver is running and shows how for how long the gps has been trying to get a fix.
- `> No fix[, acq <time>]`: no valid fix since the node started.

**Note:** Ages and durations are given in `s`, `m` or `h`.

---

#### Sync this node's clock with GPS time
**Usage:**
- `gps sync`

---

#### On demand GPS fix
**Usage:**
- `gps once`
- `gps once -s`

**Parameters:**
- `-s`: also sync this node's clock with GPS time (as `gps sync`)

**Note:** Starts an acquisition now. If the GPS is off, it is switched and kept on until a valid fix and then turned off.

**Reply:** `OK - turning on and acquiring` (GPS was off), `OK - waking gps` (periodic mode, receiver off between acquisitions) or `OK - gps already on`. `Error, gps hw switch off` if a hardware GPS switch is off, `Error, gps once not supported`.

---

#### View GPS time to first fix statistics
**Usage:**
- `gps fix_stats`

**Output:** `> ttf:<last>/<max> ok:<n> miss:<n>`: last and maximum time between a start of the GPS and its first valid fix, then the last count of consecutive starts with a fix (`ok`) or without one (`miss`).

---

#### View GPS diagnostics
**Usage:**
- `gps diag`

---

#### View or change this node's rx boosted gain mode (SX12xx and LR1110)
**Usage:**
- `get radio.rxgain`
- `set radio.rxgain <state>`

**Parameters:**
  - `state`: `on`|`off`

**Default:** `on`

---

#### View or change the LoRa FEM receive-path gain state on supported boards
**Usage:**
- `get radio.fem.rxgain`
- `set radio.fem.rxgain <state>`

**Parameters:**
- `state`: `on`|`off`

**Notes:**
- This controls the external LoRa FEM receive-path LNA where the board supports it.
- This is separate from `radio.rxgain`, which controls the radio chip receive gain mode.

---

#### View or change the LoRa FEM transmit-path gain state on supported boards
**Usage:**
- `get radio.fem.txgain`
- `set radio.fem.txgain <state>`

**Parameters:**
- `state`: `on`|`off`

**Notes:**
- This controls a software-selectable external LoRa FEM transmit gain where the board supports it.
- On Station G3, remove the PA PL1 jumper to allow software control. `on` selects PA PL1 high/short and `off` selects PA PL1 low/open. The PA PL2 hardware jumper determines whether this switches between power levels 1/3 or 2/4.
- Select an operating level and SX1262 transmit power that comply with local RF limits and the Station G3 power-supply requirements.
- The setting is saved immediately, but on Station G3 the level is applied to the hardware at the start of the next transmit, so that the PA supply rail is never re-targeted while the PA is being driven. `get` reports the configured state, which may lead the hardware until the node next transmits.

---

#### View or change the duty cycle limit
**Usage:**
- `get dutycycle`
- `set dutycycle <value>`

**Parameters:**
- `value`: Duty cycle percentage (1-100)

**Default:** `50%` (equivalent to airtime factor 1.0)

**Examples:**
- `set dutycycle 100` — no duty cycle limit
- `set dutycycle 50` — 50% duty cycle (default)
- `set dutycycle 10` — 10% duty cycle
- `set dutycycle 1` — 1% duty cycle (strictest EU requirement)

> **Note:** Added in firmware v1.15.0

---

#### View or change the airtime factor (duty cycle limit)
> **Deprecated** as of firmware v1.15.0. Use [`get/set dutycycle`](#view-or-change-the-duty-cycle-limit) instead.

**Usage:**
- `get af`
- `set af <value>`

**Parameters:**
- `value`: Airtime factor (0-9). After each transmission, the repeater enforces a silent period of approximately the on-air transmission time multiplied by the value. This results in a long-term duty cycle of roughly 1 divided by (1 plus the value). For example:
  - `af = 1` → ~50% duty
  - `af = 2` → ~33% duty
  - `af = 3` → ~25% duty
  - `af = 9` → ~10% duty
  You are responsible for choosing a value that is appropriate for your jurisdiction and channel plan (for example EU 868 Mhz 10% duty cycle regulation).

**Default:** `1.0`

---

#### View or change the local interference threshold
**Usage:**
- `get int.thresh`
- `set int.thresh <value>`

**Parameters:**
- `value`: Interference threshold value

**Default:** `0.0`

---

#### Enable or disable hardware Channel Activity Detection (CAD)
**Usage:**
- `get cad`
- `set cad <on|off>`

**Description:** When enabled, the radio performs a hardware Channel Activity Detection scan before transmitting and defers if the channel is busy. Runs independently of `int.thresh` — either, both, or none may be active.

**Parameters:**
- `on|off`: Enable or disable hardware CAD

**Default:** `off`

---

#### View or change the AGC Reset Interval
**Usage:**
- `get agc.reset.interval`
- `set agc.reset.interval <value>`

**Parameters:**
- `value`: Interval in seconds, 0-1020, rounded down to a multiple of 4 (17 becomes 16). 0 to disable.

**Default:** `0.0`

---

#### Enable or disable Multi-Acks support
**Usage:**
- `get multi.acks`
- `set multi.acks <state>`

**Parameters:**
- `state`: `0` (disable) or `1` (enable)

**Default:** `0`

---

#### View or change this node's advert path hash size
**Usage:**
- `get path.hash.mode`
- `set path.hash.mode <value>`

**Parameters:**
- `value`: Path hash size (0-2)
  - `0`: 1 Byte hash size (256 unique ids)[64 max flood]
  - `1`: 2 Byte hash size (65,536 unique ids)[32 max flood]
  - `2`: 3 Byte hash size (16,777,216 unique ids)[21 max flood]
  - `3`: DO NOT USE (Reserved) 

**Default:** `0`

**Note:** the 'path.hash.mode' sets the low-level ID/hash encoding size used when the repeater adverts. This setting has no impact on what packet ID/hash size this repeater forwards, all sizes should be forwarded on firmware >= 1.14. This feature was added in firmware 1.14
#### View or change the retransmit delay factor for flood traffic
**Usage:**
- `get txdelay`
- `set txdelay <value>`

**Parameters:**
- `value`: Transmit delay factor (0-2)

**Default:** `0.5`

**Note:** When multiple nearby repeaters all hear the same flood packet, each waits a random amount of time before retransmitting to avoid simultaneous collisions. This factor scales the size of that random window. Higher values reduce collision risk at the cost of added latency. `0` disables the window entirely.

---

#### View or change the retransmit delay factor for direct traffic
**Usage:**
- `get direct.txdelay`
- `set direct.txdelay <value>`

**Parameters:**
- `value`: Direct transmit delay factor (0-2)

**Default:** `0.3` (Repeater) - `0.2` (Room Server, Sensor)

**Note:** Same collision-avoidance random window as `txdelay`, but applied to direct (non-flood, routed) traffic. The default is lower because direct packets are addressed to a specific next hop, so far fewer nodes compete to retransmit them.

---

#### [Experimental] View or change the processing delay for received traffic
**Usage:**
- `get rxdelay`
- `set rxdelay <value>`

**Parameters:**
- `value`: Receive delay base (0-20)

**Default:** `0.0`

**Note:** When enabled, repeaters that received a flood packet with a weak signal are held in a delay queue before processing, while those that received it with a strong signal process it immediately. This gives strong-signal paths forwarding priority. By the time weak-signal nodes process their copy, the packet may have already propagated and will be suppressed as a duplicate, reducing redundant retransmissions.

---

### BLE

#### Change BLE PIN
**Usage:**
- `set pin <pin>`

**Parameters:**
- `pin`: New BLE PIN

**Set by build flag:** `BLE_PIN_CODE`

---

#### Change BLE name
**Usage:**
- `get ble.name`
- `set ble.name <name>`

**Parameters:**
- `name`: New BLE name

**Note:** By default the BLE name is `Meshcore-` followed by the node name. If `<name>` is empty the BLE name will be reset to the aforementioned default. These commands require a reboot to take effect.

---

### Wifi

On BLE companion builds (ESP32) WiFi is power-gated at runtime: with
`wifi.enabled 1` and at least one saved network, the TCP companion
interface (port 5000, unauthenticated — trusted LAN only) starts when
external USB-host power is present and battery is above 25%, and stops
when power goes away or battery falls to 20%. Prefs edits apply live,
no reboot. `get wifi.pwd*` never echoes a password, only `(set)` /
`(not set)`.

Up to **4 networks** can be saved (since adaptive.16). Slot 1 is the
original `wifi.ssid`/`wifi.pwd`; slots 2-4 are `wifi.ssid2`..`wifi.ssid4`
and `wifi.pwd2`..`wifi.pwd4`. On WiFi start the node scans and joins the
strongest saved network present; if the scan fails or none is visible
(hidden SSID), slots are tried in order with a bounded 15 s each, then
it backs off 60 s before rescanning. An empty password is an open
network. Prefs from older firmware load as slot 1 unchanged; older
firmware reading newer prefs keeps slot 1 (slots 2-4 are dropped only
if old firmware re-saves prefs).

#### Get status
**Usage:**
- `get wifi.status` — `connected ssid=<ssid> slot=<1-4> rssi=<dBm>` or `disconnected`
- `get wifi.ip`
- `get wifi.networks` — saved slots (SSIDs only, passwords shown as `(set)`/`(open)`)

---

#### Toggle
**Usage:**
- `set wifi.enabled <value>`
- `get wifi.enabled`

**Parameters:**
- `value`: `0` (disable) or `1` (enable)

---

#### Set SSID (slots 1-4)
**Usage:**
- `set wifi.ssid <value>` / `get wifi.ssid` — slot 1
- `set wifi.ssid2 <value>` / `get wifi.ssid2` — slot 2 (likewise `ssid3`, `ssid4`)
- `set wifi.ssid2` with no value, or `set wifi.clear2`, clears slot 2
  (`set wifi.clear` clears slot 1)

**Parameters:**
- `value`: ssid as a string

---

#### Set password (slots 1-4)
**Usage:**
- `set wifi.pwd <value>` / `get wifi.pwd` — slot 1
- `set wifi.pwd2 <value>` / `get wifi.pwd2` — slot 2 (likewise `pwd3`, `pwd4`)
- `set wifi.pwd2` with no value makes slot 2 an open network

**Parameters:**
- `value`: password string (never echoed back)

---

#### Sealed clone provisioning (since adaptive.19, hardened adaptive.20)

Copy saved networks from one device to another without the password ever
appearing in plaintext off-device. The source seals all saved networks
(slots preserved, plus `wifi.enabled`) to the target's MeshCore identity
public key (X25519 ECDH via the existing identity keys, ChaCha20 +
HMAC-SHA-256 encrypt-then-MAC; see `src/helpers/WifiCloneSeal.h`). The
host only relays opaque base64 parts between the two local CLI sessions
(USB, BLE, or the serial rescue console). Import writes the carried
slots and leaves the target's other slots untouched; clearing a slot on
the source does not propagate. Build-time placeholder credentials are
not exported; only saved slots are.

**Flow** (source = device that has the networks, target = new device):

1. Target: `get wifi.clone_pubkey` → `> <64 hex>`
2. Source: `get wifi.export <target hex>` →
   `> wifi.export parts=<n> bytes=<b> networks=<c> enabled=<e>`
3. Source: `get wifi.export.part <i>` for `i` = 1..n → `> <i>/<n> <chunk>`
4. Target: `set wifi.import <i>/<n> <chunk>` for each part, in order →
   `> wifi.import part <i>/<n> ok`, finally
   `> wifi.import ok networks=<c> slots=<list> enabled=<e> src=<8 hex>`
   (`set wifi.import.reset` abandons a partial import; starting again at
   part 1 also restarts. Transfer state expires after 5 minutes.)
5. Verify on target: `get wifi.networks`, then `get wifi.status`. Check
   the import reply's `src=` prefix matches the first 8 hex chars of
   the source device's `get wifi.clone_pubkey`.

A typical single network is 2 parts; the worst case (4 full slots) is 6.
Parts are 120 base64 chars so each line fits the companion frame and the
serial rescue console. The WiFi-only build has no USB/BLE companion
interface, so on that build clone commands work only via the serial
rescue console.

**Security notes:** clone commands are refused on the unauthenticated
TCP/Ethernet companion port and on mesh-remote CLI (since adaptive.20;
adaptive.19 wrongly allowed both, so do not use .19 clone export on an
untrusted LAN). Anyone who can run local CLI on the source can export
to a device they control, and a host that substitutes its own public
key in step 1 receives the passwords — treat physical/USB/BLE access
and the relaying host as provisioning authority, and verify the target
key out of band when the host is not fully trusted. A blob's tag proves
it was sealed by whoever holds the key named in the blob, but anyone
can generate a keypair and seal to a target, so compare the `src=`
fingerprint as above. There is no forward secrecy: later compromise of
either identity private key opens captured blobs, so do not archive
them. Exact replay of any of the last few imported blobs is rejected
(re-export mints a fresh blob); replay protection is lost if prefs are
reset or older firmware re-saves prefs and drops the fingerprint key.
Importing `enabled=1` also enables WiFi on the target (on BLE builds
that means the TCP companion port appears while docked on power).

---

### UI

#### Show clock
**Usage:**
- `set ui.show_clock <state>`
- `get ui.show_clock`

**Parameters:**
- `state`: `0` (disable) or `1` (enable)

**Default:** `0` (or `UI_SHOW_CLOCK` build flag)

---

#### GPS key action
**Usage:**
- `set ui.gps_action <action>`
- `get ui.gps_action`

**Parameters:**
- `action`: `toggle` (or `0`) to switch the GPS on and off, `once` (or `trigger`, `1`) to acquire a fix on demand, as `gps once`

**Default:** `toggle`, or `once` on boards with a GPS switch

**Note:** Only used by the `ui-new` screens for now.

---

#### Node discovery screen shows nodes names
**Usage:**
- `set ui.nd_name <state>`
- `get ui.nd_name`

**Parameters:**
- `state`: `1` (show name) or `0` (show pubkey_prefix)

**Default:** `1`

**Note:** When showing name, there is not always enough space to draw both incoming and outgoing snr values.

---

#### Auto-off screen
**Usage:**
- `set ui.auto_off_delay <delay>`
- `get ui.auto_off_delay`

**Parameters:**
- `delay`: in seconds (`0` means always on)

**Default:** `15` (or set by `AUTO_OFF_MILLIS` build flag (in ms))

**Note:**
On e-ink displays, when turned off, the screen is not necessarily blanked, see `ui.auto_off_blank` and `ui.backlight_delay`.

When screen is not blanked, it is not refreshed any more. To let the user aware of that, a sleep icon is shown.

---

#### Keep screen on while plugged in
**Usage:**
- `set display.plugged_on <state>` (alias `set ui.plugged_on <state>`)
- `get display.plugged_on`

**Parameters:**
- `state`: `1` (keep on) or `0` (normal auto-off even when plugged)

**Default:** `1`

**Note:**
While external power is present, auto-off is suppressed and plugging in wakes a dark screen; the normal `ui.auto_off_delay` timeout counts from unplug. Idle past the timeout while plugged dims the OLED (contrast `0x10` vs `0x7F`) against burn-in; any key press or message restores full brightness. Burn-in is reduced, not eliminated: a screen left plugged and idle for weeks can still age unevenly, so set `0` for permanently docked units.

External power is whatever the board can sense. On Heltec V4 there is no VBUS or charge-current sensing (CN3165 charger, status LED only), so input wattage is not measurable and this triggers only when a USB host (computer/dock) enumerates the device. A dumb wall charger or charge-only cable reads as battery and the screen times out normally.

---

#### Boot splash branding
**Usage:**
- `set boot.name <text>` / `get boot.name`
- `set boot.taglines <line1|line2|...>` / `get boot.taglines`

**Default:** empty (generic stock splash)

**Note:**
Branding is per-unit prefs, not firmware identity: set at provisioning, it survives auto-update while the public firmware stays generic. With `boot.name` set, the splash shows a radio-waves motif, the boot name, the node name, taglines rotating once a second, and the full firmware version. Clear with `set boot.name` (no value) to return to the generic splash.

---

#### Display backlight timeout
**Usage:**
- `set ui.backlight_delay <delay>`
- `get ui.backlight_delay`

**Parameters:**
- `delay`: in seconds 
  - `0` means no timeout
  - `-2` means always off
  - `-1` means always on

**Note:**
When set to `0`, backlight can only be triggered using backlight btn.

---

#### When to turn backlight on
**Usage:**
- `set ui.backlight_on_keys <state>`
- `get ui.backlight_on_keys`
- `set ui.backlight_on_msgs <state>`
- `get ui.backlight_on_msgs`

**Parameters:**
- `state`: `0` (disable) or `1` (enable)

**Default:** 
- `ui.backlight_on_msgs = 0`
- `ui.backlight_on_keys = 0` if there is a backlight button on the board, else `1`

**Note:**
By default backlight is triggered by backlight button if present (as long as the button is pressed backlight is on, and is turned off after a delay).
These toggles permits to toggle backlight when keys are pressed or when a message arrives (it acts as a notification signal).
If `backlight_delay` is set to `0` then this setting has no effect, backlight won't be turned on.

---

#### Control if eink screen should be blanked
**Usage:**
- `set ui.auto_off_blank <state>`
- `get ui.auto_off_blank`

**Parameters:**
- `state`: `0` (disable) or `1` (enable)

**Default:** `0` (or set by `UI_SCREENOFF_BLANK` build flag) 

**Note:**
If disabled, when screen is shut the displays stays on screen and is not updated (an sleep icons covers battery to show the screen is sleeping).

When screen is blanked, the controller is also put into hibernation, which should preserve the screen a little and some battery ...

---

#### Keep message previews when the eink screen turns off
**Usage:**
- `set ui.auto_off_keep_msgs <state>`
- `get ui.auto_off_keep_msgs`

**Parameters:**
- `state`: `0` (disable) or `1` (enable)

**Default:** `1`

**Note:**
Only has an effect when `ui.auto_off_blank` is enabled. If the message preview screen is showing when the screen turns off, it is left on screen instead of being blanked.

---

#### Maximum number of partial refreshes
**Usage:**
- `set ui.max_partial <value>`
- `get ui.max_partial`

**Parmeters:**
- `value`: max partial refreshes before doing a full refresh

**Default:** 0 (no partial refresh or set by `EINK_MAX_PARTIAL_REFRESH` build flag)

**Note:**
Forcing full refresh helps revives the screen when some tearing appears (under certain environmental conditions). If you see some tearing appearing, you can force full refresh on your screen manually by double clicking the backlight button. If tearing reappears often, use this setting to force full refresh every `value` partial refreshes.
---

### Firmware update (ESP32, signed, WiFi)

Default source is the latest GitHub release (per-variant manifest);
docked auto-check flags availability, auto-apply installs when enabled.
Never accepted from a mesh/channel message.
See docs/adaptive/FIRMWARE-UPDATE.md.

- `get update` — version, OTA slots, auto flags, availability
- `get update.url` / `set update.url <manifest-url|default>`
- `set update.auto_check 0|1` / `set update.auto_apply 0|1`
- `set update.pubkey <64-hex Ed25519 public key>`
- `update check` — fetch + verify signed manifest, report availability
- `update apply` / `update apply force` — download, hash-verify, write
  inactive slot, reboot
- `update rollback` — reboot into the previous slot
- `get advert.interval` / `set advert.interval <0|5-240>` — opt-in
  zero-hop advert heartbeat in minutes (0 = off, default)
