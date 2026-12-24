#pragma once

// meshcore-adaptive extras: canned presets, coarse battery telemetry for
// adverts, and the lost-radio SOS beacon schedule. Pure logic only (no
// Arduino, no radio, no storage) so it is unit-testable on native and
// shared by the UI, the companion mesh, and the advert parser.
//
// Safety invariants encoded here:
//  - the urgent preset is last and is never restored as the boot preset;
//  - battery is reported coarse (nearest 10%) or not at all;
//  - a hashtag/public channel is never a valid SOS target;
//  - the SOS beacon is bounded (interval floor + burst cap) and its
//    armed state is volatile: callers must not persist it.

#include <cstdint>
#include <cstring>

namespace adaptive_extras {

// ---- Canned presets -------------------------------------------------------
// Order is one-button cycling order: everyday replies first, urgent last
// so reaching it is always a deliberate walk past the harmless ones.
inline constexpr const char* kQuickPresets[] = {
    "Yes", "No", "On my way", "Where are you?",
    "And then", "Indeed", "Aww yeah", "Need help",
};
inline constexpr int kQuickPresetCount =
    (int)(sizeof(kQuickPresets) / sizeof(kQuickPresets[0]));
inline constexpr int kQuickUrgentPreset = kQuickPresetCount - 1;

inline const char* quickPreset(int i) {
  int idx = ((i % kQuickPresetCount) + kQuickPresetCount) % kQuickPresetCount;
  return kQuickPresets[idx];
}
inline bool quickPresetIsUrgent(int i) { return i == kQuickUrgentPreset; }
inline int quickPresetNext(int i) { return (i + 1) % kQuickPresetCount; }
inline int quickPresetPrev(int i) {
  return (i + kQuickPresetCount - 1) % kQuickPresetCount;
}
// A remembered preset is restored after reboot, except the urgent one:
// a radio that wakes up one hold away from "Need help" is a pocket-send
// waiting to happen. Out-of-range values also fall back to the first.
inline int quickPresetRestored(int saved) {
  if (saved < 0 || saved >= kQuickPresetCount || quickPresetIsUrgent(saved)) {
    return 0;
  }
  return saved;
}

// ---- Battery telemetry in adverts ----------------------------------------
// Adverts are public flood traffic, so this is opt-in (caller-side pref,
// default off) and coarse: nearest 10%, never millivolts. Encoded in the
// advert FEAT1 slot, which stock parsers skip, with a versioned tag so a
// future upstream FEAT1 assignment is recognisable instead of silently
// misread: 0xB1 in the high byte, coarse percent (0..100 step 10) low.
inline constexpr uint16_t kAdvertBatteryTag = 0xB100;

// Percent from millivolts on the same 3000..4200 curve the UI battery
// icon uses. Returns -1 when the reading cannot be a 1S Li-ion pack
// (no battery / USB-only / ADC fault): unknown must encode as absent,
// never as a fabricated 0% or 100%.
inline int batteryPercentFromMilliVolts(uint16_t mv) {
  if (mv < 2500 || mv > 4500) return -1;
  int pct = ((int)mv - 3000) * 100 / 1200;
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  return pct;
}
inline int batteryCoarsePercent(int pct) {
  if (pct < 0) return -1;
  if (pct > 100) pct = 100;
  return ((pct + 5) / 10) * 10;
}
// FEAT1 value to advertise, or 0 (= omit the slot) when unknown.
inline uint16_t encodeAdvertBattery(uint16_t mv) {
  int coarse = batteryCoarsePercent(batteryPercentFromMilliVolts(mv));
  if (coarse < 0) return 0;
  return (uint16_t)(kAdvertBatteryTag | (uint16_t)coarse);
}
// Coarse percent from a FEAT1 value, or -1 when absent/not ours/invalid.
inline int decodeAdvertBattery(uint16_t feat1) {
  if ((feat1 & 0xFF00) != kAdvertBatteryTag) return -1;
  int pct = feat1 & 0x00FF;
  if (pct > 100 || pct % 10 != 0) return -1;
  return pct;
}

// ---- Private-channel guard -------------------------------------------------
// Hashtag channels (#name) derive their key from the name: anyone who
// knows the name can read and post, so they are public by construction,
// as is the well-known "Public" channel. Empty means unconfigured.
// Everything else is a keyed private channel as far as the device can
// tell; the user still confirms the channel name on screen / at arm time.
inline bool isPublicChannelName(const char* name) {
  if (name == nullptr || name[0] == 0) return true;
  if (name[0] == '#') return true;
  const char* pub = "public";
  for (int i = 0; i < 6; i++) {
    char c = name[i];
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (c != pub[i]) return false;
  }
  return name[6] == 0;
}

// ---- Lost-radio SOS beacon --------------------------------------------------
// Manually armed, volatile, bounded. The caller sends each burst as an
// urgent (ceiling-power) message on the remembered private channel only,
// under the configured flood scope; this class only owns the schedule.
class SosBeacon {
public:
  static constexpr uint16_t kMinIntervalMins = 2;   // airtime floor
  static constexpr uint16_t kMaxIntervalMins = 60;
  static constexpr uint16_t kDefaultIntervalMins = 5;
  static constexpr uint16_t kMinBursts = 1;
  static constexpr uint16_t kMaxBursts = 72;
  static constexpr uint16_t kDefaultBursts = 36;    // ~3 h at 5 min

  static uint16_t clampIntervalMins(int mins) {
    if (mins < (int)kMinIntervalMins) return kMinIntervalMins;
    if (mins > (int)kMaxIntervalMins) return kMaxIntervalMins;
    return (uint16_t)mins;
  }
  static uint16_t clampBursts(int bursts) {
    if (bursts < (int)kMinBursts) return kMinBursts;
    if (bursts > (int)kMaxBursts) return kMaxBursts;
    return (uint16_t)bursts;
  }

  // First burst is due immediately: arming is the proof-of-life send.
  void arm(uint32_t now_ms, int interval_mins, int max_bursts) {
    _interval_ms = (uint32_t)clampIntervalMins(interval_mins) * 60000u;
    _max_bursts = clampBursts(max_bursts);
    _sent = 0;
    _next_due_ms = now_ms;
    _armed = true;
  }
  void disarm() { _armed = false; }
  bool armed() const { return _armed; }
  uint16_t sent() const { return _sent; }
  uint16_t maxBursts() const { return _max_bursts; }

  bool due(uint32_t now_ms) const {
    return _armed && (int32_t)(now_ms - _next_due_ms) >= 0;
  }
  // Record a transmitted burst; auto-disarms at the cap so a forgotten
  // beacon cannot drain the pack or spam the channel forever. The sent
  // count stays readable after auto-disarm for status display.
  void markSent(uint32_t now_ms) {
    if (!_armed) return;
    _sent++;
    if (_sent >= _max_bursts) {
      _armed = false;
    } else {
      _next_due_ms = now_ms + _interval_ms;
    }
  }
  // A burst that could not even queue retries in a minute and does not
  // consume the burst budget.
  void markFailed(uint32_t now_ms) {
    if (_armed) _next_due_ms = now_ms + 60000u;
  }

private:
  bool _armed = false;
  uint32_t _interval_ms = (uint32_t)kDefaultIntervalMins * 60000u;
  uint32_t _next_due_ms = 0;
  uint16_t _sent = 0;
  uint16_t _max_bursts = kDefaultBursts;
};

// ---- WiFi power gate --------------------------------------------------------
// WiFi companion interface runtime gating: the TCP companion port is
// unauthenticated and WiFi is the hungriest radio on the board, so it
// only runs while the node is on external power with charge to spare.
// Start: configured (pref enabled + SSID set), external power sustained
// past a short debounce, battery strictly above 25%. Stop: unconfigured
// (immediate), external power gone past a grace period (rides out a
// replug / host sleep blip without flapping the interface), or battery
// at/below 20% sustained (hysteresis band + sustain so a TX voltage sag
// cannot bounce it). Unknown battery (-1) never starts WiFi and never
// stops it either; the power gate alone still protects the pack.
// "External power" is whatever the board can actually sense (on Heltec
// V4: a USB host enumerating the native USB Serial/JTAG; a dumb wall
// charger is not detectable and does not count).
class WifiPowerGate {
public:
  enum class Action { None, Start, Stop };

  static constexpr int kBattOnPct = 25;    // start when strictly above
  static constexpr int kBattOffPct = 20;   // stop at or below, sustained
  static constexpr uint32_t kPowerDebounceMs = 3000;
  static constexpr uint32_t kPowerLossGraceMs = 15000;
  static constexpr uint32_t kLowBattSustainMs = 30000;

  bool active() const { return _active; }

  Action update(uint32_t now_ms, bool configured, bool external_power,
                int batt_pct) {
    if (!configured) {
      _power_since_valid = false;
      _power_lost_since_valid = false;
      _low_batt_since_valid = false;
      if (_active) {
        _active = false;
        return Action::Stop;
      }
      return Action::None;
    }

    if (external_power) {
      if (!_power_since_valid) {
        _power_since = now_ms;
        _power_since_valid = true;
      }
      _power_lost_since_valid = false;
    } else {
      if (!_power_lost_since_valid) {
        _power_lost_since = now_ms;
        _power_lost_since_valid = true;
      }
      _power_since_valid = false;
    }

    if (batt_pct >= 0 && batt_pct <= kBattOffPct) {
      if (!_low_batt_since_valid) {
        _low_batt_since = now_ms;
        _low_batt_since_valid = true;
      }
    } else {
      _low_batt_since_valid = false;
    }

    if (!_active) {
      if (external_power && _power_since_valid &&
          elapsed(now_ms, _power_since) >= kPowerDebounceMs &&
          batt_pct > kBattOnPct) {
        _active = true;
        return Action::Start;
      }
      return Action::None;
    }

    if (!external_power && _power_lost_since_valid &&
        elapsed(now_ms, _power_lost_since) >= kPowerLossGraceMs) {
      _active = false;
      return Action::Stop;
    }
    if (_low_batt_since_valid &&
        elapsed(now_ms, _low_batt_since) >= kLowBattSustainMs) {
      _active = false;
      return Action::Stop;
    }
    return Action::None;
  }

private:
  static uint32_t elapsed(uint32_t now_ms, uint32_t since_ms) {
    return (uint32_t)(now_ms - since_ms);  // wrap-safe for < 49 days
  }

  bool _active = false;
  bool _power_since_valid = false;
  bool _power_lost_since_valid = false;
  bool _low_batt_since_valid = false;
  uint32_t _power_since = 0;
  uint32_t _power_lost_since = 0;
  uint32_t _low_batt_since = 0;
};


// ---- Multi-SSID WiFi selection --------------------------------------------
// Up to four saved networks. On WiFi start the caller scans and joins the
// strongest known SSID present; if the scan fails or finds none of the
// saved networks, slots are tried in saved order with bounded timeouts
// (caller-side). Pure logic: caller supplies saved SSIDs and scan results.
inline constexpr int kWifiMaxNetworks = 4;

struct WifiScanHit {
  const char* ssid;
  int rssi_dbm;
};

// Fill order_out with slot indices in join-attempt order, return count.
// scan_ok=false (scan failed/unavailable): configured slots in saved
// order. scan_ok=true: slots whose SSID was seen, strongest RSSI first
// (ties: earlier slot first); if none seen, fall back to saved order so
// a hidden-SSID network still gets its bounded attempt. Empty slots are
// skipped; duplicate SSIDs keep only the earliest slot (one attempt per
// SSID per cycle, so a stale duplicate password cannot thrash the join).
inline int wifiJoinOrder(const char* const saved_ssids[], int saved_count,
                         const WifiScanHit scan[], int scan_count,
                         bool scan_ok, int order_out[]) {
  int slots[kWifiMaxNetworks];
  int n = 0;
  for (int i = 0; i < saved_count && i < kWifiMaxNetworks; i++) {
    if (!saved_ssids[i] || !saved_ssids[i][0]) continue;
    bool dup = false;
    for (int j = 0; j < n; j++) {
      if (strcmp(saved_ssids[slots[j]], saved_ssids[i]) == 0) dup = true;
    }
    if (!dup) slots[n++] = i;
  }
  if (n == 0) return 0;
  if (!scan_ok || scan_count <= 0) {
    for (int i = 0; i < n; i++) order_out[i] = slots[i];
    return n;
  }
  int rssi[kWifiMaxNetworks];
  bool seen[kWifiMaxNetworks] = {false, false, false, false};
  for (int i = 0; i < n; i++) {
    rssi[i] = -127;
    for (int k = 0; k < scan_count; k++) {
      if (scan[k].ssid && strcmp(scan[k].ssid, saved_ssids[slots[i]]) == 0) {
        seen[i] = true;
        if (scan[k].rssi_dbm > rssi[i]) rssi[i] = scan[k].rssi_dbm;
      }
    }
  }
  int m = 0;
  for (int i = 0; i < n; i++) if (seen[i]) order_out[m++] = i;
  if (m == 0) {
    for (int i = 0; i < n; i++) order_out[i] = slots[i];
    return n;
  }
  // insertion sort by RSSI desc, slot order asc on ties (n <= 4)
  for (int i = 1; i < m; i++) {
    int cur = order_out[i];
    int j = i - 1;
    while (j >= 0 && (rssi[order_out[j]] < rssi[cur] ||
           (rssi[order_out[j]] == rssi[cur] && slots[order_out[j]] > slots[cur]))) {
      order_out[j + 1] = order_out[j];
      j--;
    }
    order_out[j + 1] = cur;
  }
  for (int i = 0; i < m; i++) order_out[i] = slots[order_out[i]];
  return m;
}

// ---- Display keep-on while plugged in --------------------------------------
// While external power is present (board sense: on Heltec V4 a USB host
// enumerating, NOT a dumb wall charger -- no VBUS/charge-current sense
// exists on that board, so input wattage is not measurable) and the
// keep-on pref is set, auto-off is suppressed, so the screen stays on
// and the normal timeout counts from unplug. Plugging
// in wakes a dark screen once (transition only, so a later manual off
// is not fought). On battery, or with the pref off, the existing
// timeout applies unchanged. Idle-while-plugged is reported so the
// caller can dim the OLED against burn-in instead of turning it off.
class DisplayKeepOnPlugged {
public:
  struct Result {
    bool wake = false;      // turn display on (plug-in transition)
    bool turn_off = false;  // auto-off deadline reached
    bool dim = false;       // plugged, kept on, idle past the timeout
    uint32_t deadline = 0;  // new auto-off deadline (ms)
  };

  Result update(uint32_t now_ms, uint32_t deadline_ms, uint32_t delay_secs,
                bool external_power, bool keep_on, bool display_on) {
    Result r;
    r.deadline = deadline_ms;
    bool keeping = external_power && keep_on;
    if (delay_secs == 0) {  // always-on already; nothing to do
      _was_keeping = keeping;
      return r;
    }
    uint32_t delay_ms = delay_secs * 1000u;
    if (keeping) {
      if (!_was_keeping && !display_on) r.wake = true;
      // Deadline stays at last-activity + delay (caller extends it on
      // keypress/message); past it, dim instead of turning off.
      r.dim = display_on && (int32_t)(now_ms - deadline_ms) > 0;
    } else {
      if (_was_keeping) {
        // Just unplugged (or pref turned off): full timeout from now,
        // never an instant off from a stale deadline.
        r.deadline = now_ms + delay_ms;
      }
      r.turn_off = display_on && (int32_t)(now_ms - r.deadline) > 0;
    }
    _was_keeping = keeping;
    return r;
  }

private:
  bool _was_keeping = false;
};

// ---- Boot splash branding ---------------------------------------------------
// Branding is per-unit prefs, never hardcoded crew identity in the
// public firmware: boot name empty = stock generic splash. Taglines
// are a pipe-separated pref string set at provisioning; empty = none.
// Returns tagline count; copies the index-th (wrapping) into out.
inline int bootTaglineCount(const char* lines) {
  if (!lines || !lines[0]) return 0;
  int n = 1;
  for (const char* p = lines; *p; p++) if (*p == '|') n++;
  return n;
}
inline bool bootTaglineAt(const char* lines, int index, char* out,
                          int out_size) {
  int n = bootTaglineCount(lines);
  if (n == 0 || !out || out_size < 2) return false;
  int want = ((index % n) + n) % n;
  const char* p = lines;
  for (int i = 0; i < want; i++) {
    while (*p && *p != '|') p++;
    if (*p == '|') p++;
  }
  int len = 0;
  while (p[len] && p[len] != '|') len++;
  if (len >= out_size) len = out_size - 1;
  memcpy(out, p, len);
  out[len] = 0;
  return len > 0;
}

}  // namespace adaptive_extras
