# Lost-radio SOS beacon and advert battery telemetry

## SOS beacon

A manually armed, bounded beacon for a lost radio or a lost owner: the
handheld periodically sends a short SOS on its remembered Quick channel
so the crew can hear it, direction-find it, and watch its battery fall.

```text
SOS beacon 3/36 batt ~70%
```

Design constraints, all enforced in code (`AdaptiveExtras.h`,
`MyMesh::armSos/sendSosBeacon`), not just documented:

- **Private scope only.** The target is the remembered Quick channel,
  and it must be a keyed private channel. Hashtag channels (`#name`,
  whose key derives from the name) and the `Public` channel are refused
  at arm time. If the channel is changed or emptied while armed, the
  beacon disarms — it never reroutes to another channel, and there is
  no public-channel SOS path.
- **Configured flood scope.** Bursts go through the normal
  `sendFloodScoped` channel path with the configured default scope
  forced on, even if the app last requested unscoped sends.
- **Ceiling power.** Every burst is urgent: adaptive TX never steps it
  down and hybrid resend never duplicates it.
- **Bounded.** Interval 2–60 minutes (default 5), burst cap 1–72
  (default 36, about 3 hours at the default cadence), then automatic
  disarm. A burst that cannot queue retries after a minute without
  consuming the budget.
- **Volatile.** Armed state is never persisted. A reboot, battery swap,
  or reflash cannot restart a beacon nobody asked for; config
  (interval/cap) persists, arming does not.
- **Easy to stop.** Triple-click on the Quick page disarms (it takes
  precedence over channel cycling), as does `sos disarm`. The Quick
  page shows `SOS armed xN` while armed.
- **Location only if already shared.** Coordinates are appended only
  when the existing advert-location policy already shares location in
  public adverts; the SOS itself stays on the private channel either
  way.

CLI:

```text
get sos                 state, sent/cap, interval, channel index
set sos.interval <2-60> minutes between bursts
set sos.max <1-72>      burst cap
sos arm                 first burst sends immediately
sos disarm
```

Arming is the proof-of-life send: the first burst is due at once, so
arm it where the crew can confirm receipt before relying on it. Replies
carry the channel index only, never the channel name.

## Battery telemetry in adverts

Adverts are public flood traffic, so this is **opt-in and default off**:

```text
set advert.batt on
get advert.batt
```

When enabled, self adverts carry a coarse battery percent (nearest
10%, never millivolts) in the advert FEAT1 slot, tagged `0xB1` in the
high byte so a future upstream FEAT1 assignment is recognisable instead
of silently misread. Stock parsers skip FEAT1, so name/location parsing
is unchanged on unmodified nodes. Implausible readings (no pack,
USB-only, ADC fault) omit the slot rather than fabricating 0% or 100%.
Receivers on this fork read it via
`AdvertDataParser::getBatteryPercent()` (`-1` when absent).
