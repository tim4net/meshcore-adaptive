#pragma once

#include <Arduino.h>
#include <Mesh.h>

/*------------ Frame Protocol --------------*/
#define FIRMWARE_VER_CODE 14

#ifndef FIRMWARE_BUILD_DATE
#define FIRMWARE_BUILD_DATE "3 Dec 2026"
#endif

#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "v1.19.0-adaptive.22"
#endif

#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
#include <InternalFileSystem.h>
#elif defined(RP2040_PLATFORM)
#include <LittleFS.h>
#elif defined(ESP32)
#include <SPIFFS.h>
#endif

#include "DataStore.h"
#include <helpers/CompanionNodePrefs.h>
#if defined(ENABLE_WIFI_INTERFACE) || defined(ENABLE_FIRMWARE_UPDATE)
#include <helpers/WifiCloneSeal.h>
#endif

#include <RTClib.h>
#include <helpers/ArduinoHelpers.h>
#include <helpers/BaseSerialInterface.h>
#include <helpers/IdentityStore.h>
#include <helpers/SimpleMeshTables.h>
#include <helpers/StaticPoolPacketManager.h>
#include <target.h>

/* ---------------------------------- CONFIGURATION ------------------------------------- */

#ifndef LORA_FREQ
#define LORA_FREQ 915.0
#endif
#ifndef LORA_BW
#define LORA_BW 250
#endif
#ifndef LORA_SF
#define LORA_SF 10
#endif
#ifndef LORA_CR
#define LORA_CR 5
#endif
#ifndef LORA_TX_POWER
#define LORA_TX_POWER 20
#endif
#ifndef MAX_LORA_TX_POWER
#define MAX_LORA_TX_POWER LORA_TX_POWER
#endif

#ifndef MAX_CONTACTS
#define MAX_CONTACTS 100
#endif

#ifndef OFFLINE_QUEUE_SIZE
#define OFFLINE_QUEUE_SIZE 16
#endif

#ifndef BLE_NAME_PREFIX
#define BLE_NAME_PREFIX "MeshCore-"
#endif

#include <helpers/BaseChatMesh.h>
#include <helpers/AdaptiveTxController.h>
#include <helpers/AdaptiveExtras.h>
#include <helpers/TransportKeyStore.h>
#include <helpers/MeshEventListener.h>

/* -------------------------------------------------------------------------------------- */

#define REQ_TYPE_GET_STATUS             0x01 // same as _GET_STATS
#define REQ_TYPE_KEEP_ALIVE             0x02
#define REQ_TYPE_GET_TELEMETRY_DATA     0x03

struct AdvertPath {
  uint8_t pubkey_prefix[7];
  uint8_t path_len;
  char    name[32];
  uint32_t recv_timestamp;
  uint8_t path[MAX_PATH_SIZE];
};

class MyMesh : public BaseChatMesh, public DataStoreHost {
public:
  MyMesh(mesh::Radio &radio, mesh::RNG &rng, mesh::RTCClock &rtc, SimpleMeshTables &tables, DataStore& store);

  void begin();
  void startInterface(BaseSerialInterface &serial);
  void setListener(MeshEventListener* listener) { _listener = listener; }

  const char *getNodeName();
  NodePrefs *getNodePrefs();
  uint32_t getBLEPin();
  void setBLEPin(uint32_t active_pin);

  void loop();
  void maybeAutoUpdateCheck();  // docked WiFi-up auto-check (opt-in prefs)
  void handleCmdFrame(size_t len);

  void enterCLIRescue() override;
  bool savePrefsChecked() {
    _prefs.node_lat = sensors.node_lat;
    _prefs.node_lon = sensors.node_lon;
    bool ok = _store->savePrefs(_prefs);
    if (ok) _prefs.clearDirty();
    return ok;
  }
  void savePrefs() override { savePrefsChecked(); }

protected:
  float getAirtimeBudgetFactor() const override;
  int getInterferenceThreshold() const override;
  bool getCADEnabled() const override;
  int getAGCResetInterval() const override {
    return ((int)_prefs.agc_reset_interval) * 4000;   // milliseconds
  }
  int calcRxDelay(float score, uint32_t air_time) const override;
  uint32_t getRetransmitDelay(const mesh::Packet *packet) override;
  uint32_t getDirectRetransmitDelay(const mesh::Packet *packet) override;
  uint8_t getExtraAckTransmitCount() const override;
  bool filterRecvFloodPacket(mesh::Packet* packet) override;
  int8_t selectTxPowerForPacket(mesh::Packet* packet) override;
  void onAckRecv(mesh::Packet* packet, uint32_t ack_crc) override;
  int getQuickEchoState() const override { return _quick_echo_state; }
  int getSosState() const override { return _sos.armed() ? 1 : 0; }
  int getSosSent() const override { return _sos.sent(); }
  void disarmSos() override { _sos.disarm(); }
  uint16_t getAdvertFeat1() const override;
  int8_t getAdaptiveTxDbm() const override {
    return _prefs.adaptive_tx_enabled ? _adaptive.current() : _prefs.tx_power_dbm;
  }
  bool allowPacketForward(const mesh::Packet* packet) override;

  void sendFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis);
  void sendFloodScoped(const ContactInfo& recipient, mesh::Packet* pkt, uint32_t delay_millis=0) override;
  void sendFloodScoped(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t delay_millis=0) override;

  void logRxRaw(float snr, float rssi, const uint8_t raw[], int len) override;
  bool isAutoAddEnabled() const override;
  bool shouldAutoAddContactType(uint8_t type) const override;
  bool shouldOverwriteWhenFull() const override;
  uint8_t getAutoAddMaxHops() const override;
  void onContactsFull() override;
  void onContactOverwrite(const uint8_t* pub_key) override;
  bool onContactPathRecv(ContactInfo& from, uint8_t* in_path, uint8_t in_path_len, uint8_t* out_path, uint8_t out_path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override;
  void onDiscoveredContact(ContactInfo &contact, bool is_new, uint8_t path_len, const uint8_t* path) override;
  void onContactPathUpdated(const ContactInfo &contact) override;
  ContactInfo* processAck(const uint8_t *data) override;
  void queueMessage(const ContactInfo &from, uint8_t txt_type, mesh::Packet *pkt, uint32_t sender_timestamp,
                    const uint8_t *extra, int extra_len, const char *text);

  void onMessageRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                     const char *text) override;
  void onCommandDataRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                         const char *text) override;
  void onCLICommandRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                         const char *text, char* reply) override;
  void onSignedMessageRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                           const uint8_t *sender_prefix, const char *text) override;
  void onChannelMessageRecv(const mesh::GroupChannel &channel, mesh::Packet *pkt, uint32_t timestamp,
                            const char *text) override;
  void onChannelDataRecv(const mesh::GroupChannel &channel, mesh::Packet *pkt, uint16_t data_type,
                         const uint8_t *data, size_t data_len) override;

  uint8_t onContactRequest(const ContactInfo &contact, uint32_t sender_timestamp, const uint8_t *data,
                           uint8_t len, uint8_t *reply) override;
  void onContactResponse(const ContactInfo &contact, const uint8_t *data, uint8_t len) override;
  void onControlDataRecv(mesh::Packet *packet) override;
  void onRawDataRecv(mesh::Packet *packet) override;
  void onTraceRecv(mesh::Packet *packet, uint32_t tag, uint32_t auth_code, uint8_t flags,
                   const uint8_t *path_snrs, const uint8_t *path_hashes, uint8_t path_len) override;

  uint32_t calcFloodTimeoutMillisFor(uint32_t pkt_airtime_millis) const override;
  uint32_t calcDirectTimeoutMillisFor(uint32_t pkt_airtime_millis, uint8_t path_len) const override;
  void onSendTimeout() override;

  // DataStoreHost methods
  bool onContactLoaded(const ContactInfo& contact) override { return addContact(contact); }
  bool getContactForSave(uint32_t idx, ContactInfo& contact) override { return getContactByIdx(idx, contact); }
  bool onChannelLoaded(uint8_t channel_idx, const ChannelDetails& ch) override { return setChannel(channel_idx, ch); }
  bool getChannelForSave(uint8_t channel_idx, ChannelDetails& ch) override { return getChannel(channel_idx, ch); }

  void clearPendingReqs() {
    pending_login = pending_status = pending_telemetry = pending_discovery = pending_req = 0;
  }

public:
#if ENV_INCLUDE_GPS == 1
  void applyGpsPrefs() {
    if (_prefs.gps_interval > 0 &&
        sensors.getSettingByKey("gps_interval") != nullptr) {
      char interval[11];
      snprintf(interval, sizeof(interval), "%lu", (unsigned long)_prefs.gps_interval);
      sensors.setSettingValue("gps_interval", interval);
    }
    _prefs.getGpsPrefs()->apply(sensors);
  }
#endif

  // To check if there is pending work
  bool hasPendingWork() const;

private:
  void writeOKFrame();
  void writeErrFrame(uint8_t err_code);
  void writeDisabledFrame();
  void writeContactRespFrame(uint8_t code, const ContactInfo &contact);
  void updateContactFromFrame(ContactInfo &contact, uint32_t& last_mod, const uint8_t *frame, int len);
  void addToOfflineQueue(const uint8_t frame[], int len);
  int getFromOfflineQueue(uint8_t frame[]);
  int getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[]) override { 
    return _store->getBlobByKey(key, key_len, dest_buf);
  }
  bool putBlobByKey(const uint8_t key[], int key_len, const uint8_t src_buf[], int len) override {
    return _store->putBlobByKey(key, key_len, src_buf, len);
  }

  void checkCLIRescueCmd();
  bool handleCommand(const char* text, uint32_t sender_timestamp, char* reply);
  // Origin of the CLI command currently being handled. Sensitive
  // commands (wifi clone, update administration) require Local: USB,
  // BLE, hardware serial, or the serial rescue console. Network is
  // the unauthenticated WiFi/Ethernet companion port; Remote is
  // mesh-remote CLI. Defaults to Remote so any route that forgets to
  // set it fails closed. sender_timestamp is NOT an origin signal:
  // on the mesh route it is chosen by the remote sender.
  enum class CliOrigin : uint8_t { Remote, Network, Local };
  CliOrigin _cli_origin = CliOrigin::Remote;
  bool cliIsLocal() const { return _cli_origin == CliOrigin::Local; }
  void checkSerialInterface();
  bool isValidClientRepeatFreq(uint32_t f) const;

  // helpers, short-cuts
  void saveChannels() { _store->saveChannels(this); }
  void saveContacts();

  DataStore* _store;
  NodePrefs _prefs;
  uint32_t pending_login;
  uint32_t pending_status;
  uint32_t pending_telemetry, pending_discovery;   // pending _TELEMETRY_REQ
  uint32_t pending_req;   // pending _BINARY_REQ
  BaseSerialInterface *_serial;
  MeshEventListener* _listener;

  ContactsIterator _iter;
  uint32_t _iter_filter_since;
  uint32_t _most_recent_lastmod;
  uint32_t _active_ble_pin;
  bool _iter_started;
  bool _cli_rescue;
  bool send_unscoped;   // force un-scoped flood (instead of using send_scope)
  // 200 (was 80) so the serial rescue console can carry wifi clone
  // commands: a 64-hex pubkey export line and 120-char base64 import
  // chunks both overflowed 80.
  char cli_command[200];
  char reply_buf[166];
#if defined(ENABLE_WIFI_INTERFACE) || defined(ENABLE_FIRMWARE_UPDATE)
  // Sealed wifi clone transfer state (volatile; see WifiCloneSeal.h).
  // Export caches the sealed blob (base64) for part-wise readout; import
  // accumulates base64 parts until complete, then opens and applies.
  char _wifi_clone_b64[wifi_clone::kMaxB64 + 1];
  int _wifi_clone_b64_len = 0;   // export cache length, 0 = none
  int _wifi_clone_import_len = 0;  // accumulated import chars
  int _wifi_clone_import_parts = 0;  // expected part count, 0 = idle
  int _wifi_clone_import_next = 0;   // next expected part index (1-based)
  unsigned long _wifi_clone_deadline_ms = 0;  // transfer state expiry
#endif
  uint8_t app_target_ver;
  uint8_t *sign_data;
  uint32_t sign_data_len;
  unsigned long dirty_contacts_expiry;

  TransportKey send_scope;

  // meshcore-adaptive state (volatile; learned power never persisted)
  AdaptiveTxController _adaptive;
  struct PendingEcho {
    uint8_t hash[8];
    unsigned long deadline_ms;
    bool active;
    bool is_quick;
    // Hybrid resend state: raw originated flood packet, re-sent at an
    // escalated power if no heard repeat arrives before the deadline.
    // retry_len is 0 when hybrid resend does not apply to this packet.
    uint8_t retry_raw[MAX_TRANS_UNIT];
    uint8_t retry_len;
    int8_t retry_power_dbm;
    uint8_t retry_attempt;  // 1-based index of the last transmission
  };
  PendingEcho _pending_echo[4];
  int _pending_echo_next = 0;
  int _quick_echo_state = 0;  // 0 none 1 waiting 2 heard 3 no repeat
  unsigned long _quick_echo_expiry_ms = 0;  // heard/no-repeat display expiry
  // Lost-radio SOS beacon: armed state is volatile by design (never
  // persisted, so a reboot or battery swap cannot restart a beacon).
  adaptive_extras::SosBeacon _sos;
  unsigned long _next_advert_ms = 0;  // opt-in advert heartbeat schedule
  bool _update_wifi_was_connected = false;
  unsigned long _update_last_check_ms = 0;
  unsigned long _loop_start_ms = 0;
  bool _image_marked_valid = false;
  bool armSos();        // validates private quick channel; false = refused
  void sendSosBeacon();
  unsigned long _last_adaptive_send_ms = 0;
  unsigned long _last_adaptive_confirm_ms = 0;
  uint32_t _last_ack_crc_seen = 0;
  void syncAdaptivePrefs();
  void trackFloodEcho(mesh::Packet* pkt, bool is_quick, int8_t power_dbm = mesh::Packet::TX_POWER_UNSET,
                      uint8_t attempt = 1, bool allow_retry = false);
  bool resendHybridEcho(PendingEcho& slot);

  uint8_t cmd_frame[MAX_FRAME_SIZE + 1];
  uint8_t out_frame[MAX_FRAME_SIZE + 1];
  CayenneLPP telemetry;

  struct Frame {
    uint8_t len;
    uint8_t buf[MAX_FRAME_SIZE];

    bool isChannelMsg() const;
  };
  int offline_queue_len;
  Frame offline_queue[OFFLINE_QUEUE_SIZE];

  struct AckTableEntry {
    unsigned long msg_sent;
    uint32_t ack;
    ContactInfo* contact;
  };
  #define EXPECTED_ACK_TABLE_SIZE 8
  AckTableEntry expected_ack_table[EXPECTED_ACK_TABLE_SIZE]; // circular table
  int next_ack_idx;

  #define ADVERT_PATH_TABLE_SIZE   16
  AdvertPath advert_paths[ADVERT_PATH_TABLE_SIZE]; // circular table
};

extern MyMesh the_mesh;
