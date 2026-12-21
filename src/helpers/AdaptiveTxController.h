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
  bool hasConfirmation() const { return _has_confirmation; }
  float ewmaMarginDb() const { return _ewma_margin_db; }

  // Select power for the next originated packet. Urgent traffic and
  // forwarding always use the ceiling.
  int8_t selectPower(uint32_t now_ms, bool urgent = false, bool forwarding = false) {
    if (!_cfg.enabled || urgent || forwarding) {
      return _ceiling_dbm;
    }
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

    if (!_cfg.enabled) return;
    float excess = _ewma_margin_db - (float)_cfg.target_margin_db;
    int16_t adjust = 0;
    if (excess > 2.0f) {
      adjust = -2;  // strong margin: step down at most 2 dB per confirmation
    } else if (excess < -2.0f) {
      adjust = 2;   // weak margin: step up, capped
    }
    _current_dbm = (int8_t)((int16_t)_current_dbm + adjust);
    clampCurrent();
  }

  // Power for a hybrid resend after a loss at power_dbm. attempt is the
  // 1-based index of the transmission that just failed; the fourth
  // transmission always uses the ceiling, so a remembered floor start
  // walks e.g. 2 -> 8 -> 14 -> ceiling and a mid start 12 -> 18 -> ceiling.
  int8_t escalationPower(int8_t power_dbm, uint8_t attempt) const {
    if (!_cfg.enabled || !_cfg.hybrid_enabled) return _ceiling_dbm;
    if (attempt >= 3) return _ceiling_dbm;
    int16_t next = (int16_t)power_dbm + 6;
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
    if (!_cfg.enabled) return;
    if (_cfg.hybrid_enabled) {
      // Fast escalation: the resend (flood) or the app retry (direct)
      // goes out 6 dB hotter, capped at the ceiling.
      _current_dbm = escalationPower(_current_dbm, _consecutive_losses);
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
  uint32_t _last_confirmation_ms = 0;
};
