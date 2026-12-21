#pragma once

#include <cstdint>

// Conservative adaptive TX controller for handheld companion nodes.
//
// The configured TX power is a ceiling. This controller only chooses a
// lower initial power after recent confirmation (direct ACK or heard flood
// echo) and fails upward quickly on loss. It is deliberately independent
// of Arduino/radio types so it can be unit-tested on a host compiler.
class AdaptiveTxController {
public:
  struct Config {
    bool enabled = false;
    int8_t floor_dbm = 2;
    int8_t target_margin_db = 12;
    // Hybrid start-low/escalate mode (opt-in, default off): with no recent
    // confirmation, start at hybrid_start_dbm instead of the ceiling and
    // escalate fast on loss. The caller resends flood packets; see
    // escalationPower(). Urgent/forwarding traffic still uses the ceiling.
    bool hybrid_enabled = false;
    int8_t hybrid_start_dbm = 12;
  };

  AdaptiveTxController() { reset(0, 0); }

  void setConfig(const Config& cfg) {
    _cfg = cfg;
    clampCurrent();
  }
  const Config& config() const { return _cfg; }

  void reset(int8_t ceiling_dbm, uint32_t now_ms) {
    _ceiling_dbm = ceiling_dbm;
    _current_dbm = ceiling_dbm;
    _ewma_margin_db = 0;
    _has_ewma = false;
    _consecutive_losses = 0;
    _consecutive_successes = 0;
    _probe_pending = false;
    _probe_recovery_pending = false;
    _last_confirmation_ms = 0;
    _has_confirmation = false;
    (void)now_ms;
    clampCurrent();
  }

  void setCeiling(int8_t ceiling_dbm, uint32_t now_ms) {
    // A ceiling change is a radio-profile change: forget learned state.
    reset(ceiling_dbm, now_ms);
  }

  int8_t ceiling() const { return _ceiling_dbm; }
  int8_t current() const { return _current_dbm; }
  uint8_t consecutiveLosses() const { return _consecutive_losses; }
  uint8_t consecutiveSuccesses() const { return _consecutive_successes; }
  bool hasConfirmation() const { return _has_confirmation; }
  float ewmaMarginDb() const { return _ewma_margin_db; }

  // Select power for the next originated packet. Urgent traffic and
  // forwarding always use the ceiling.
  int8_t selectPower(uint32_t now_ms, bool urgent = false, bool forwarding = false) {
    if (!_cfg.enabled || urgent || forwarding) {
      return _ceiling_dbm;
    }
    // A newly originated packet supersedes any unconsumed probe-miss
    // resend recovery; current already holds the known-good power.
    _probe_recovery_pending = false;
    if (!_has_confirmation) {
      if (!_cfg.hybrid_enabled) return _ceiling_dbm;
      // Hybrid cold start: remembered power is gone (or never existed),
      // so start mid-range and let loss escalation walk up to ceiling.
      _current_dbm = hybridStart();
      return _current_dbm;
    }
    uint32_t age = now_ms - _last_confirmation_ms;  // unsigned wrap-safe
    if (age > 60UL * 60UL * 1000UL) {
      _has_confirmation = false;
      _has_ewma = false;
      _consecutive_losses = 0;
      _consecutive_successes = 0;
      _probe_pending = false;
      _probe_recovery_pending = false;
      if (_cfg.hybrid_enabled) {
        _current_dbm = hybridStart();
        return _current_dbm;
      }
      _current_dbm = _ceiling_dbm;
      return _ceiling_dbm;
    }
    if (age > 15UL * 60UL * 1000UL) {
      // Move halfway back toward ceiling once confidence is stale.
      int16_t mid = ((int16_t)_current_dbm + (int16_t)_ceiling_dbm) / 2;
      if (mid > _current_dbm) _current_dbm = (int8_t)mid;
      clampCurrent();
    }
    return _current_dbm;
  }

  static float snrFloorDb(uint8_t sf) {
    if (sf < 7) sf = 7;
    if (sf > 12) sf = 12;
    return -7.5f - 2.5f * (float)(sf - 7);
  }

  void onConfirmation(float snr_db, uint8_t sf, uint32_t now_ms) {
    float margin = snr_db - snrFloorDb(sf);
    if (!_has_ewma) {
      _ewma_margin_db = margin;
      _has_ewma = true;
    } else {
      _ewma_margin_db += 0.35f * (margin - _ewma_margin_db);
    }
    _has_confirmation = true;
    _last_confirmation_ms = now_ms;
    _consecutive_losses = 0;
    if (_consecutive_successes < 255) _consecutive_successes++;

    if (!_cfg.enabled) return;
    float excess = _ewma_margin_db - (float)_cfg.target_margin_db;
    int16_t adjust = 0;
    if (_cfg.hybrid_enabled) {
      // A confirmation after a probe-down means the probed level works.
      _probe_pending = false;
      _probe_recovery_pending = false;
      // Hybrid probe-down: earn each 2 dB reduction with three consecutive
      // confirmations. This replaces the per-confirmation margin step-down
      // in hybrid mode so the two rules do not stack. A weak-margin success
      // still steps back up and restarts the count.
      if (excess < -2.0f) {
        adjust = 2;
        _consecutive_successes = 0;
      } else if (_consecutive_successes >= 3) {
        adjust = -2;
        _consecutive_successes = 0;
        // Remember the last known-good level so a miss at the probed
        // level recovers symmetrically (+2) instead of coarse-escalating.
        int8_t lo = _cfg.floor_dbm;
        if (lo > _ceiling_dbm) lo = _ceiling_dbm;
        if (_current_dbm > lo) {
          _probe_known_good_dbm = _current_dbm;
          _probe_pending = true;
        }
      }
    } else if (excess > 2.0f) {
      adjust = -2;  // strong margin: step down at most 2 dB per confirmation
    } else if (excess < -2.0f) {
      adjust = 2;   // weak margin: step up, capped
    }
    _current_dbm = (int8_t)((int16_t)_current_dbm + adjust);
    clampCurrent();
  }

  // Power for a hybrid resend after a loss at power_dbm. attempt is the
  // 1-based index of the transmission that just failed. The ladder is
  // coarse-to-fine: +6, +6, +3, +3 dB, then the ceiling on the sixth
  // transmission. A remembered floor start therefore walks
  // 2 -> 8 -> 14 -> 17 -> 20 -> ceiling, while a mid start reaches the
  // ceiling sooner (12 -> 18 -> ceiling at a 22 dBm ceiling).
  // Exception: a miss at a freshly probed-down level recovers
  // symmetrically to the remembered known-good level (+2 dB); the
  // coarse ladder applies to every other miss.
  int8_t escalationPower(int8_t power_dbm, uint8_t attempt) {
    if (!_cfg.enabled || !_cfg.hybrid_enabled) return _ceiling_dbm;
    if (_probe_recovery_pending && attempt == 1 &&
        (int16_t)power_dbm + 2 == (int16_t)_probe_recovery_dbm) {
      _probe_recovery_pending = false;
      return _probe_recovery_dbm;
    }
    if (attempt >= 5) return _ceiling_dbm;
    int16_t step = (attempt <= 2) ? 6 : 3;
    int16_t next = (int16_t)power_dbm + step;
    if (next > _ceiling_dbm) next = _ceiling_dbm;
    int8_t lo = _cfg.floor_dbm;
    if (lo > _ceiling_dbm) lo = _ceiling_dbm;
    if (next < lo) next = lo;
    return (int8_t)next;
  }

  bool hybridEnabled() const { return _cfg.enabled && _cfg.hybrid_enabled; }

  void onLoss(uint32_t now_ms) {
    (void)now_ms;
    if (_consecutive_losses < 255) _consecutive_losses++;
    _consecutive_successes = 0;
    if (!_cfg.enabled) return;
    if (_cfg.hybrid_enabled) {
      if (_probe_pending && _consecutive_losses == 1) {
        // Miss at the probed level: symmetric +2 back to known-good.
        // A second consecutive miss falls through to coarse escalation.
        _probe_pending = false;
        _probe_recovery_dbm = _probe_known_good_dbm;
        _probe_recovery_pending = true;
        _current_dbm = _probe_known_good_dbm;
      } else {
        // Coarse-to-fine escalation: the resend (flood) or the app retry
        // (direct) follows the +6/+6/+3/+3/ceiling ladder.
        _probe_pending = false;
        _current_dbm = escalationPower(_current_dbm, _consecutive_losses);
      }
    } else if (_consecutive_losses >= 2) {
      _current_dbm = _ceiling_dbm;
    } else {
      _current_dbm = (int8_t)((int16_t)_current_dbm + 4);
    }
    clampCurrent();
  }

private:
  int8_t hybridStart() const {
    int16_t start = _cfg.hybrid_start_dbm;
    int8_t lo = _cfg.floor_dbm;
    if (lo > _ceiling_dbm) lo = _ceiling_dbm;
    if (start < lo) start = lo;
    if (start > _ceiling_dbm) start = _ceiling_dbm;
    return (int8_t)start;
  }

  void clampCurrent() {
    int8_t lo = _cfg.floor_dbm;
    if (lo > _ceiling_dbm) lo = _ceiling_dbm;
    if (_current_dbm < lo) _current_dbm = lo;
    if (_current_dbm > _ceiling_dbm) _current_dbm = _ceiling_dbm;
  }

  Config _cfg;
  int8_t _ceiling_dbm = 0;
  int8_t _current_dbm = 0;
  float _ewma_margin_db = 0;
  bool _has_ewma = false;
  bool _has_confirmation = false;
  uint8_t _consecutive_losses = 0;
  uint8_t _consecutive_successes = 0;
  bool _probe_pending = false;
  int8_t _probe_known_good_dbm = 0;
  bool _probe_recovery_pending = false;
  int8_t _probe_recovery_dbm = 0;
  uint32_t _last_confirmation_ms = 0;
};
