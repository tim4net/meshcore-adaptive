#pragma once
#include <cstdint> // For uint8_t, uint32_t
#include <helpers/ConfigSerializer.h>
#include <helpers/CommonRadioPrefs.h>
#include <helpers/CommonGpsPrefs.h>
#include <helpers/DynamicConfigSerializer.h>

#define TELEM_MODE_DENY            0
#define TELEM_MODE_ALLOW_FLAGS     1     // use contact.flags
#define TELEM_MODE_ALLOW_ALL       2

#define ADVERT_LOC_NONE       0
#define ADVERT_LOC_SHARE      1

class NodePrefs : public ConfigSerializer {  // persisted to file
public:
  float airtime_factor = 0;
  char node_name[32];
  double node_lat = 0, node_lon = 0;
  float freq = 0;
  uint8_t sf = 0;
  uint8_t cr = 0;
  uint8_t multi_acks = 0;
  uint8_t manual_add_contacts = 0;
  float bw = 0;
  int8_t tx_power_dbm = 0;
  uint8_t telemetry_mode_base = 0;
  uint8_t telemetry_mode_loc = 0;
  uint8_t telemetry_mode_env = 0;
  float rx_delay_base = 0;
  float tx_delay_factor = 0;
  float direct_tx_delay_factor = 0;
  uint32_t ble_pin = 0;
  char ble_name[32] = {0};
  uint8_t  advert_loc_policy = 0;
  uint8_t  buzzer_quiet = 0;
  uint8_t  vibe_quiet = 0;
  uint8_t  gps_enabled = 0;      // GPS enabled flag (0=disabled, 1=enabled)
  uint32_t gps_interval = 0;     // GPS read interval in seconds
  uint32_t gps_period = 0;       // periodic acquisition interval in seconds
  int32_t gps_fence = -1;        // GPS_GUARD fence in metres, 0 = off, -1 = build default
  int32_t gps_first_fix = -1;    // first-fix timeout in seconds, 0 = no limit, -1 = build default
  uint8_t gps_guard = 1;         // GPS_GUARD on/off
  uint8_t autoadd_config = 0;    // bitmask for auto-add contacts config
  uint8_t rx_boosted_gain = 0; // SX126x RX boosted gain mode (0=power saving, 1=boosted)
  uint8_t radio_fem_rxgain = 0; // external LoRa FEM RX gain (LNA)
  uint8_t radio_fem_txgain = 0; // external LoRa FEM TX gain (low by default)
  uint8_t _client_repeat = 0;  // DEPRECATED -> use repeat.disable_fwd
  uint8_t path_hash_mode = 0;    // which path mode to use when sending
  uint8_t autoadd_max_hops = 0;  // 0 = no limit, 1 = direct (0 hops), N = up to N-1 hops (max 64)
  uint8_t cad_enabled = 0;
  uint8_t interference_threshold = 0;
  uint8_t agc_reset_interval = 0;  // secs / 4
  char default_scope_name[31];
  uint8_t default_scope_key[16];
  float tz_offset = 0;
  // meshcore-adaptive (opt-in, default off)
  uint8_t adaptive_tx_enabled = 0;
  int8_t adaptive_tx_floor_dbm = 2;
  int8_t adaptive_tx_target_margin_db = 12;
  uint8_t adaptive_tx_hybrid_enabled = 0;  // start-low/escalate, default off
  int8_t adaptive_tx_hybrid_start_dbm = 12;
  uint8_t quick_channel_idx = 0;  // remembered canned-message channel
  uint8_t quick_preset_idx = 0;   // remembered canned preset (urgent never restored)
  uint8_t advert_batt_enabled = 0;  // coarse battery % in adverts, opt-in (public flood)
  uint8_t sos_interval_mins = 5;  // SOS beacon cadence config; armed state is volatile
  uint8_t sos_max_bursts = 36;    // SOS beacon burst cap, then auto-disarm
  uint32_t muted_channel_mask_lo = 0;  // slots 0-31: no device notify / app push tickle
  uint32_t muted_channel_mask_hi = 0;  // slots 32-63
  uint16_t advert_interval_mins = 0;   // opt-in zero-hop advert heartbeat, 0=off
  char update_url[129] = {0};          // signed manifest URL override; empty = GitHub latest for this variant
  char update_pubkey_hex[65] = {0};    // Ed25519 update signing public key
  uint8_t update_auto_check = 1;       // docked (WiFi up) manifest check, flag availability
  uint8_t update_auto_apply = 1;       // auto-apply a verified newer release when docked
  float adc_multiplier = 0;   // battery ADC multiplier, 0 = board default
#if defined(ENABLE_WIFI_INTERFACE) || defined(ENABLE_FIRMWARE_UPDATE)
  #ifndef WIFI_SSID
    #define WIFI_SSID ""
  #endif
  // Up to 4 saved networks (meshcore-adaptive multi-SSID). Slot 1 keeps
  // the original keys, so prefs written by older firmware load as slot 1
  // unchanged, and older firmware reading newer prefs keeps slot 1
  // (unknown keys are ignored on load; slots 2-4 are only lost if old
  // firmware re-saves prefs). Empty pwd = open network.
  char wifi_ssid[33] = {0};   // slot 1; if empty, compile-time WIFI_SSID is used
  char wifi_pwd[64] = {0};
  char wifi_ssid2[33] = {0};
  char wifi_pwd2[64] = {0};
  char wifi_ssid3[33] = {0};
  char wifi_pwd3[64] = {0};
  char wifi_ssid4[33] = {0};
  char wifi_pwd4[64] = {0};
  // Replay guard for sealed wifi clone import: ring of hex fingerprints
  // of the last few imported blobs, newest first (empty = none).
  // Re-exporting mints a fresh blob, so this only blocks re-applying an
  // exact captured blob. Older firmware stored a single 32-char
  // fingerprint here, which loads as a ring of one.
  char wifi_clone_last[257] = {0};
  // Monotonic wifi clone export counter, mixed into the export salt so
  // salt uniqueness does not rest on RNG quality alone.
  uint32_t wifi_clone_ctr = 0;
#if defined(BLE_PIN_CODE)
  // BLE companion builds default WiFi off for battery: WiFi/mDNS must be
  // explicitly enabled (set wifi.enabled 1) instead of starting by default.
  uint8_t wifi_enabled = 0;
#else
  uint8_t wifi_enabled = 1; // enabled by default to allow wifi only builds to work. wifi won't be started if ssid is empty
#endif
  // use ssid from prefs, or fallback to ssid from build flags
  const char* getWifiSSID() const { return wifi_ssid[0] ? wifi_ssid : WIFI_SSID; }
  static constexpr int kWifiSlots = 4;
  // Slot 0..3 SSID/password as stored (slot 0 has no build-flag fallback
  // here; callers wanting the effective slot-1 SSID use getWifiSSID()).
  const char* wifiSlotSsid(int slot) const {
    switch (slot) {
      case 0: return wifi_ssid;
      case 1: return wifi_ssid2;
      case 2: return wifi_ssid3;
      case 3: return wifi_ssid4;
      default: return "";
    }
  }
  const char* wifiSlotPwd(int slot) const {
    switch (slot) {
      case 0: return wifi_pwd;
      case 1: return wifi_pwd2;
      case 2: return wifi_pwd3;
      case 3: return wifi_pwd4;
      default: return "";
    }
  }
  char* wifiSlotSsidBuf(int slot) {
    switch (slot) {
      case 0: return wifi_ssid;
      case 1: return wifi_ssid2;
      case 2: return wifi_ssid3;
      case 3: return wifi_ssid4;
      default: return nullptr;
    }
  }
  char* wifiSlotPwdBuf(int slot) {
    switch (slot) {
      case 0: return wifi_pwd;
      case 1: return wifi_pwd2;
      case 2: return wifi_pwd3;
      case 3: return wifi_pwd4;
      default: return nullptr;
    }
  }
  // Any saved network (or the compile-time fallback) configured?
  bool hasWifiNetwork() const {
    if (getWifiSSID()[0]) return true;
    return wifi_ssid2[0] || wifi_ssid3[0] || wifi_ssid4[0];
  }
  int wifiNetworkCount() const {
    int n = getWifiSSID()[0] ? 1 : 0;
    if (wifi_ssid2[0]) n++;
    if (wifi_ssid3[0]) n++;
    if (wifi_ssid4[0]) n++;
    return n;
  }
#endif
#ifdef DISPLAY_CLASS
  #ifndef UI_SHOW_CLOCK
    #define UI_SHOW_CLOCK 0
  #endif
  #ifndef AUTO_OFF_MILLIS
    #define AUTO_OFF_MILLIS 15000
  #endif
  #ifndef EINK_MAX_PARTIAL_REFRESH
    #define EINK_MAX_PARTIAL_REFRESH 0
  #endif
  uint8_t ui_show_clock = UI_SHOW_CLOCK;
  uint32_t ui_auto_off_delay = AUTO_OFF_MILLIS / 1000;
  int32_t ui_backlight_delay = 5;
  #if defined(BACKLIGHT_BTN)
  uint8_t ui_backlight_on_keys = 0;
  #else
  uint8_t ui_backlight_on_keys = 1;
  #endif
  uint8_t ui_backlight_on_msgs = 0;
#ifdef UI_SCREENOFF_BLANK
  uint8_t ui_auto_off_blank = 1;
#else
  uint8_t ui_auto_off_blank = 0;
#endif
  uint8_t ui_auto_off_keep_msgs = 1;
  uint8_t ui_plugged_on = 1;  // keep screen on while external power present
  char ui_boot_name[24] = {};       // empty = generic stock splash
  char ui_boot_taglines[128] = {};  // pipe-separated, set at provisioning
  uint8_t ui_max_partial = EINK_MAX_PARTIAL_REFRESH;
  uint8_t ui_nd_name = 1;
#ifdef PIN_GPS_SWITCH
  uint8_t ui_gps_action = 1;
#else
  uint8_t ui_gps_action = 0;
#endif
#endif

private:
  class RadioPrefs : public CommonRadioPrefs {
    NodePrefs* _parent;
  protected:
    void structure() override {
      def("freq", _parent->freq);
      def("bw", _parent->bw);
      def("sf", _parent->sf);
      def("cr", _parent->cr);
      def("cad", _parent->cad_enabled);
      def("int_thr", _parent->interference_threshold);
      def("rxgain", _parent->rx_boosted_gain);
      def("fem_rxgain", _parent->radio_fem_rxgain);   // fem_rxgain WAS mapped to wrong JSON property previously
      def("fem_txgain", _parent->radio_fem_txgain);
      def("tx", _parent->tx_power_dbm);
      def("af", _parent->airtime_factor);
      def("rxdelay", _parent->rx_delay_base);
      def("f_txdelay", _parent->tx_delay_factor);
      def("d_txdelay", _parent->direct_tx_delay_factor);
      def("agc_int", _parent->agc_reset_interval);
      def("hash_mode", _parent->path_hash_mode);
      def("multi_ack", _parent->multi_acks);
    }
  public:
    RadioPrefs(NodePrefs* parent) : _parent(parent) { }

    // CommonRadioPrefs interface
    float getFreq() const override { return _parent->freq; }
    void setFreq(float f) override { _parent->freq = f; markDirty(); }
    float getBandwidth() const override { return _parent->bw; }
    void setBandwidth(float bw) override { _parent->bw = bw; markDirty(); }
    uint8_t getSpreadFactor() const override { return _parent->sf; }
    void setSpreadFactor(uint8_t sf) override { _parent->sf = sf; markDirty(); }
    uint8_t getCodingRate() const override { return _parent->cr; }
    void setCodingRate(uint8_t cr) override { _parent->cr = cr; markDirty(); }
    float getAirtimeFactor() const override { return _parent->airtime_factor; }
    void setAirtimeFactor(float af) override { _parent->airtime_factor = af; markDirty(); }
    bool isCadEnabled() const override { return _parent->cad_enabled; }
    void setCadEnabled(bool en) override { _parent->cad_enabled = en; markDirty(); }
    uint8_t getIntThresh() const override { return _parent->interference_threshold; }
    void setIntThresh(uint8_t t) override { _parent->interference_threshold = t; markDirty(); }
    uint8_t getRxGain() const override { return _parent->rx_boosted_gain; }
    void setRxGain(uint8_t g) override { _parent->rx_boosted_gain = g; markDirty(); }
    int8_t getTxPower() const override { return _parent->tx_power_dbm; }
    void setTxPower(int8_t dbm) override { _parent->tx_power_dbm = dbm; markDirty(); }
    float getRxDelay() const override { return _parent->rx_delay_base; }
    void setRxDelay(float d) override { _parent->rx_delay_base = d; markDirty(); }
    uint16_t getAgcResetInt() const override { return _parent->agc_reset_interval * 4; }
    void setAgcResetInt(uint16_t secs) override { _parent->agc_reset_interval = secs / 4; markDirty(); }
    uint8_t getHashMode() const override { return _parent->path_hash_mode; }
    void setHashMode(uint8_t m) override { _parent->path_hash_mode = m; markDirty(); }
    uint8_t getMultiAcks() const override { return _parent->multi_acks; }
    void setMultiAcks(uint8_t m) override { _parent->multi_acks = m; markDirty(); }
    float getFloodTxDelay() const override { return _parent->tx_delay_factor; }
    void setFloodTxDelay(float d) override { _parent->tx_delay_factor = d; markDirty(); }
    float getDirectTxDelay() const override { return _parent->direct_tx_delay_factor; }
    void setDirectTxDelay(float d) override { _parent->direct_tx_delay_factor = d; markDirty(); }
    uint8_t getFEMRxGain() const override { return _parent->radio_fem_rxgain; }
    void setFEMRxGain(uint8_t g) override { _parent->radio_fem_rxgain = g; markDirty(); }
    uint8_t getFEMTxGain() const override { return _parent->radio_fem_txgain; }
    void setFEMTxGain(uint8_t g) override { _parent->radio_fem_txgain = g; markDirty(); }
  };
  RadioPrefs radio;

  class GPSPrefs : public CommonGpsPrefs {
    NodePrefs* _parent;
  protected:
    void structure() override {
      def("en", _parent->gps_enabled); // boolean
      def("int", _parent->gps_interval);   // interval in seconds
      def("period", _parent->gps_period);  // periodic acquisition interval in seconds
      def("adv_loc", _parent->advert_loc_policy);
      def("ffix", _parent->gps_first_fix);
#ifdef GPS_GUARD
      def("fence", _parent->gps_fence);
      def("guard", _parent->gps_guard);
#endif
    }
  public:
    GPSPrefs(NodePrefs* parent) : _parent(parent) { }
    bool isGpsEnabled() const override { return _parent->gps_enabled; }
    void setGpsEnabled(bool enabled) override { _parent->gps_enabled = enabled; markDirty(); }
    uint32_t getGpsPeriod() const override { return _parent->gps_period; }
    void setGpsPeriod(uint32_t seconds) override { _parent->gps_period = seconds; markDirty(); }
    bool getFirstFixTimeout(uint32_t& seconds) const override {
      if (_parent->gps_first_fix < 0) return false;
      seconds = (uint32_t)_parent->gps_first_fix;
      return true;
    }
    void setFirstFixTimeout(uint32_t seconds) override { _parent->gps_first_fix = (int32_t)seconds; markDirty(); }
    bool getGuardFence(uint32_t& metres) const override {
      if (_parent->gps_fence < 0) return false;
      metres = (uint32_t)_parent->gps_fence;
      return true;
    }
    void setGuardFence(uint32_t metres) override { _parent->gps_fence = (int32_t)metres; markDirty(); }
    bool getGuardEnabled(bool& enabled) const override {
      enabled = _parent->gps_guard != 0;
      return true;
    }
    void setGuardEnabled(bool enabled) override { _parent->gps_guard = enabled ? 1 : 0; markDirty(); }
  };
  GPSPrefs gps;

  class RepeatPrefs : public ConfigSerializer {  // COPIED from CommonCLI (for now)
  public:
    uint8_t disable_fwd = 1;
  protected:
    void structure() override {
      def("disable", disable_fwd);
      //def("f_max", flood_max);
      //def("f_max_uns", flood_max_unscoped);
      //def("f_max_adv", flood_max_advert);
      //def("loop", loop_detect);
    }
  };
  RepeatPrefs repeat;

  class CompanionPrefs : public ConfigSerializer {
    NodePrefs* _parent;
  protected:
    void structure() override {
      def("auto_max", _parent->autoadd_max_hops);  // 0 = no limit, 1 = direct (0 hops), N = up to N-1 hops (max 64)
      def("defs_nm", _parent->default_scope_name, sizeof(_parent->default_scope_name));
      def("defs_key", (void *) _parent->default_scope_key, sizeof(_parent->default_scope_key));
      def("pin", _parent->ble_pin);
      def("ble_name", _parent->ble_name, sizeof(_parent->ble_name));
      def("buzz_q", _parent->buzzer_quiet);
      def("vibe_q", _parent->vibe_quiet);
      def("auto_add", _parent->autoadd_config);    // bitmask for auto-add contacts config
      def("man_add", _parent->manual_add_contacts);
      def("tel_base", _parent->telemetry_mode_base);
      def("tel_loc", _parent->telemetry_mode_loc);
      def("tel_env", _parent->telemetry_mode_env);
      def("tz_offset", _parent->tz_offset);
      def("ad_tx_en", _parent->adaptive_tx_enabled);
      def("ad_tx_floor", _parent->adaptive_tx_floor_dbm);
      def("ad_tx_margin", _parent->adaptive_tx_target_margin_db);
      def("ad_tx_hybrid", _parent->adaptive_tx_hybrid_enabled);
      def("ad_hyb_start", _parent->adaptive_tx_hybrid_start_dbm);
      def("quick_ch", _parent->quick_channel_idx);
      def("quick_preset", _parent->quick_preset_idx);
      def("adv_batt", _parent->advert_batt_enabled);
      def("sos_int", _parent->sos_interval_mins);
      def("sos_max", _parent->sos_max_bursts);
      def("mute_ch_lo", _parent->muted_channel_mask_lo);
      def("mute_ch_hi", _parent->muted_channel_mask_hi);
      def("adv_int_m", _parent->advert_interval_mins);
      def("upd_url", _parent->update_url, sizeof(_parent->update_url));
      def("upd_pk", _parent->update_pubkey_hex, sizeof(_parent->update_pubkey_hex));
      def("upd_ac", _parent->update_auto_check);
      def("upd_aa", _parent->update_auto_apply);
      def("adc_mult", _parent->adc_multiplier);
    }
  public:
    CompanionPrefs(NodePrefs* parent) : _parent(parent) { }
  };
  CompanionPrefs companion;

  DynamicConfigSerializer custom;

#if defined(ENABLE_WIFI_INTERFACE) || defined(ENABLE_FIRMWARE_UPDATE)
  class WiFiPrefs : public ConfigSerializer {
    NodePrefs* _parent;
  protected:
    void structure() override {
      def("ssid", _parent->wifi_ssid, sizeof(_parent->wifi_ssid));
      def("pwd", _parent->wifi_pwd, sizeof(_parent->wifi_pwd));
      def("ssid2", _parent->wifi_ssid2, sizeof(_parent->wifi_ssid2));
      def("pwd2", _parent->wifi_pwd2, sizeof(_parent->wifi_pwd2));
      def("ssid3", _parent->wifi_ssid3, sizeof(_parent->wifi_ssid3));
      def("pwd3", _parent->wifi_pwd3, sizeof(_parent->wifi_pwd3));
      def("ssid4", _parent->wifi_ssid4, sizeof(_parent->wifi_ssid4));
      def("pwd4", _parent->wifi_pwd4, sizeof(_parent->wifi_pwd4));
      def("enabled", _parent->wifi_enabled);
      def("clone_last", _parent->wifi_clone_last, sizeof(_parent->wifi_clone_last));
      def("clone_ctr", _parent->wifi_clone_ctr);
    }
  public:
    WiFiPrefs(NodePrefs* parent) : _parent(parent) { }
  };
  WiFiPrefs wifi;
#endif

#ifdef DISPLAY_CLASS
  class UI_Prefs : public ConfigSerializer {
    NodePrefs* _parent;
  protected:
    void structure() override {
  	def("show_clock", _parent->ui_show_clock);
  	def("auto_off", _parent->ui_auto_off_delay);
  	def("bl_dly", _parent->ui_backlight_delay);
  	def("bl_keys", _parent->ui_backlight_on_keys);
  	def("bl_msgs", _parent->ui_backlight_on_msgs);
    def("max_partial", _parent->ui_max_partial);
  	def("off_blank", _parent->ui_auto_off_blank);
  	def("off_keep_msgs", _parent->ui_auto_off_keep_msgs);
  	def("plug_on", _parent->ui_plugged_on);
  	def("boot_nm", _parent->ui_boot_name, sizeof(_parent->ui_boot_name));
  	def("boot_tl", _parent->ui_boot_taglines, sizeof(_parent->ui_boot_taglines));
    def("nd_name", _parent->ui_nd_name);
    def("gps_act", _parent->ui_gps_action);
    }
  public:
    UI_Prefs(NodePrefs* parent) : _parent(parent) {}
  };
  UI_Prefs ui;
#endif

protected:
  void structure() override {
    def("name", node_name, sizeof(node_name));
    //def("adv_int", advert_interval);
    //def("f_adv_int", flood_advert_interval);
    def("lat", node_lat);
    def("lon", node_lon);
    def("radio", radio);
    def("gps", gps);
    def("repeat", repeat);
    def("comp", companion);
    def("custom", custom);
#if defined(ENABLE_WIFI_INTERFACE) || defined(ENABLE_FIRMWARE_UPDATE)
    def("wifi", wifi);
#endif
#ifdef DISPLAY_CLASS
    def("ui", ui);
#endif
  }
public:
  NodePrefs() : radio(this), gps(this), companion(this), custom(&radio)
#if defined(ENABLE_WIFI_INTERFACE) || defined(ENABLE_FIRMWARE_UPDATE)
    , wifi(this)
#endif
#ifdef DISPLAY_CLASS
    , ui(this)
#endif
  {
    node_name[0] = 0;
    default_scope_name[0] = 0;
    memset(default_scope_key, 0, sizeof(default_scope_key));
  }
  // new accessor methods
  bool isChannelMuted(int idx) const {
    if (idx < 0 || idx >= 64) return false;
    return idx < 32 ? (muted_channel_mask_lo & (1u << idx)) != 0
                    : (muted_channel_mask_hi & (1u << (idx - 32))) != 0;
  }
  void setChannelMuted(int idx, bool muted) {
    if (idx < 0 || idx >= 64) return;
    uint32_t& mask = idx < 32 ? muted_channel_mask_lo : muted_channel_mask_hi;
    uint32_t bit = 1u << (idx & 31);
    if (muted) mask |= bit; else mask &= ~bit;
  }
  bool isRepeatEn() const { return repeat.disable_fwd == 0; }
  void setRepeatEn(bool en) { repeat.disable_fwd = en ? 0 : 1; }

  CommonRadioPrefs* getRadioPrefs() { return &radio; }
  CommonGpsPrefs* getGpsPrefs() { return &gps; }
  KeyValueStore* getCustom() { return &custom; }

  bool isDirty() const override { return ConfigSerializer::isDirty() || radio.isDirty() || gps.isDirty() || custom.isDirty(); }
  void clearDirty() override { ConfigSerializer::clearDirty(); radio.clearDirty(); gps.clearDirty(); custom.clearDirty(); }
};
