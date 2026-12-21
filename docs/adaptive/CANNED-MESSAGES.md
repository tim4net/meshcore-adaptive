# Canned messages

## Goal

Send a preset channel message from the handheld without a phone. The UX must
be materially simpler than a full standalone UI: one page, one button, one
remembered channel, explicit confirmation.

## Minimal UX

Add a `Quick` page to the stock companion home-screen page cycle.

```text
Quick
#channel-name
> On my way
  Yes
  No
TX 14 dBm
```

One-button mapping on boards with a single user button:

- **Click**: next preset.
- **Double-click**: previous preset.
- **Long-press**: open confirmation.
- Confirmation screen defaults to `CANCEL`.
- **Click** on confirmation: toggle `CANCEL` / `SEND`.
- **Long-press** on confirmation: execute highlighted choice.
- **Triple-click**: change channel.
- Timeout after 10 seconds: return to home/quick page without sending.

Channel selection:

- Remember the last used channel index in preferences.
- Cycle only configured, non-empty channels.
- Never auto-select a public channel after reboot if a private configured
  channel was remembered; if the remembered slot is now empty, require the
  user to choose before sending.
- Show the channel name on both selection and confirmation screens.

After sending:

- Show `Sent`, then `Heard repeat` if a flood echo is observed, or
  `No repeat heard` after the confirmation window.
- `Sent` means queued/transmitted locally; it must not claim delivery.
- Do not auto-retry silently.

## Presets

Implemented presets (compile-time, generic; `AdaptiveExtras.h`), in
one-button cycling order — everyday replies first, urgent last so
reaching it is a deliberate walk past the harmless ones:

```text
Yes
No
On my way
Where are you?
And then
Indeed
Aww yeah
Need help
```

`Need help` is marked urgent and always transmits at ceiling power.
The Quick page shows the position (`3/8 > On my way`), the confirmation
screen warns `PUBLIC channel` for hashtag/Public audiences and
`ceiling TX` for the urgent preset, and heard/no-repeat feedback clears
after 30 seconds instead of lingering as a permanent status. The last
used preset is remembered across reboot — except the urgent one, which
is never restored: a radio must not wake up one hold away from
`Need help`.

Configuration requirements:

- Maximum 8 presets.
- Maximum 32 bytes each, UTF-8 aware truncation must not split a code point.
- Empty presets are skipped.
- Preset text is user configuration; examples and tests must use generic
  text only.
- A future companion-app/CLI setter is preferable to editing source, but is
  not required for the first bench build.

## Implementation hooks

- UI: add a page/screen in `src/helpers/ui/companion-new/UITask.cpp`.
- Channel list: existing companion channel storage and `getChannel(...)`.
- Send: existing `sendGroupMessage(timestamp, channel, node_name, text, len)`.
- Scope: reuse existing companion `sendFloodScoped(...)` behaviour exactly;
  canned messages must not invent a different scope path from app-sent
  channel messages.
- Time: use the existing RTC/app-synced time source. If time is unsynced,
  show that state; do not fabricate a timestamp silently.
- Feedback: reuse the adaptive-TX flood-echo tracker when enabled; when
  adaptive TX is disabled, a passive echo listener may still report
  `Heard repeat` without changing power.

## Safety

- Confirmation defaults to `CANCEL`.
- Channel and preset are both visible before sending.
- No one-click send from a pocket press.
- Urgent preset still requires confirmation, then uses ceiling power.
- Screen auto-off cancels an unconfirmed send.
