#include "MyMesh.h"

#include <Arduino.h> // needed for PlatformIO
#if defined(ENABLE_WIFI_INTERFACE) || defined(ENABLE_FIRMWARE_UPDATE)
#include <WiFi.h>
#if defined(ESP_PLATFORM)
#include <esp_random.h>  // hardware RNG for wifi clone export salt
#endif
#endif
#if defined(ESP_PLATFORM) && defined(ENABLE_FIRMWARE_UPDATE)
#include <helpers/esp32/FirmwareUpdater.h>
#include <helpers/FirmwareUpdateLogic.h>
#endif
#include <Mesh.h>

#if defined(ESP_PLATFORM) && defined(ENABLE_FIRMWARE_UPDATE)
// Effective update config: explicit update.url override, else the
// per-variant latest-GitHub-release manifest for this build.
static void buildUpdateCfg(NodePrefs& prefs, fwupdate_esp32::Config& cfg,
                           char* url_buf, size_t url_buf_size) {
  cfg.url_is_default = false;
  if (prefs.update_url[0]) {
    cfg.manifest_url = prefs.update_url;
  } else {
#ifdef UPDATE_VARIANT
    if (fwupdate::defaultManifestUrl(UPDATE_VARIANT, url_buf, url_buf_size)) {
      cfg.manifest_url = url_buf;
      cfg.url_is_default = true;
    } else
#endif
    {
      cfg.manifest_url = "";
    }
  }
  cfg.pubkey_hex = prefs.update_pubkey_hex;
#if defined(ENABLE_WIFI_INTERFACE) || defined(ENABLE_FIRMWARE_UPDATE)
  cfg.wifi_ssid = prefs.getWifiSSID();
  cfg.wifi_pwd = prefs.wifi_pwd;
  for (int i = 0; i < 4; i++) {
    cfg.wifi_networks[i].ssid = i == 0 ? prefs.getWifiSSID() : prefs.wifiSlotSsid(i);
    cfg.wifi_networks[i].pwd = prefs.wifiSlotPwd(i);
  }
#else
  cfg.wifi_ssid = "";
  cfg.wifi_pwd = "";
  for (int i = 0; i < 4; i++) { cfg.wifi_networks[i].ssid = ""; cfg.wifi_networks[i].pwd = ""; }
#endif
  cfg.current_version = FIRMWARE_VERSION;
  cfg.auto_check = prefs.update_auto_check != 0;
  cfg.auto_apply = prefs.update_auto_apply != 0;
}
#endif

#define CMD_APP_START                 1
#define CMD_SEND_TXT_MSG              2
#define CMD_SEND_CHANNEL_TXT_MSG      3
#define CMD_GET_CONTACTS              4 // with optional 'since' (for efficient sync)
#define CMD_GET_DEVICE_TIME           5
#define CMD_SET_DEVICE_TIME           6
#define CMD_SEND_SELF_ADVERT          7
#define CMD_SET_ADVERT_NAME           8
#define CMD_ADD_UPDATE_CONTACT        9
#define CMD_SYNC_NEXT_MESSAGE         10
#define CMD_SET_RADIO_PARAMS          11
#define CMD_SET_RADIO_TX_POWER        12
#define CMD_RESET_PATH                13
#define CMD_SET_ADVERT_LATLON         14
#define CMD_REMOVE_CONTACT            15
#define CMD_SHARE_CONTACT             16
#define CMD_EXPORT_CONTACT            17
#define CMD_IMPORT_CONTACT            18
#define CMD_REBOOT                    19
#define CMD_GET_BATT_AND_STORAGE      20   // was CMD_GET_BATTERY_VOLTAGE
#define CMD_SET_TUNING_PARAMS         21
#define CMD_DEVICE_QUERY              22
#define CMD_EXPORT_PRIVATE_KEY        23
#define CMD_IMPORT_PRIVATE_KEY        24
#define CMD_SEND_RAW_DATA             25
#define CMD_SEND_LOGIN                26
#define CMD_SEND_STATUS_REQ           27
#define CMD_HAS_CONNECTION            28
#define CMD_LOGOUT                    29 // 'Disconnect'
#define CMD_GET_CONTACT_BY_KEY        30
#define CMD_GET_CHANNEL               31
#define CMD_SET_CHANNEL               32
#define CMD_SIGN_START                33
#define CMD_SIGN_DATA                 34
#define CMD_SIGN_FINISH               35
#define CMD_SEND_TRACE_PATH           36
#define CMD_SET_DEVICE_PIN            37
#define CMD_SET_OTHER_PARAMS          38
#define CMD_SEND_TELEMETRY_REQ        39  // can deprecate this
#define CMD_GET_CUSTOM_VARS           40
#define CMD_SET_CUSTOM_VAR            41
#define CMD_GET_ADVERT_PATH           42
#define CMD_GET_TUNING_PARAMS         43
// NOTE: CMD range 44..49 parked, potentially for WiFi operations
#define CMD_SEND_BINARY_REQ           50
#define CMD_FACTORY_RESET             51
#define CMD_SEND_PATH_DISCOVERY_REQ   52
#define CMD_SET_FLOOD_SCOPE_KEY       54   // v8+
#define CMD_SEND_CONTROL_DATA         55   // v8+
#define CMD_GET_STATS                 56   // v8+, second byte is stats type
#define CMD_SEND_ANON_REQ             57
#define CMD_SET_AUTOADD_CONFIG        58
#define CMD_GET_AUTOADD_CONFIG        59
#define CMD_GET_ALLOWED_REPEAT_FREQ   60
#define CMD_SET_PATH_HASH_MODE        61
#define CMD_SEND_CHANNEL_DATA         62
#define CMD_SET_DEFAULT_FLOOD_SCOPE   63
#define CMD_GET_DEFAULT_FLOOD_SCOPE   64
#define CMD_SEND_RAW_PACKET           65
#define CMD_RUN_CLI_COMMAND           66  // v14+

// Stats sub-types for CMD_GET_STATS
#define STATS_TYPE_CORE               0
#define STATS_TYPE_RADIO              1
#define STATS_TYPE_PACKETS             2

#define RESP_CODE_OK                  0
#define RESP_CODE_ERR                 1
#define RESP_CODE_CONTACTS_START      2  // first reply to CMD_GET_CONTACTS
#define RESP_CODE_CONTACT             3  // multiple of these (after CMD_GET_CONTACTS)
#define RESP_CODE_END_OF_CONTACTS     4  // last reply to CMD_GET_CONTACTS
#define RESP_CODE_SELF_INFO           5  // reply to CMD_APP_START
#define RESP_CODE_SENT                6  // reply to CMD_SEND_TXT_MSG
#define RESP_CODE_CONTACT_MSG_RECV    7  // a reply to CMD_SYNC_NEXT_MESSAGE (ver < 3)
#define RESP_CODE_CHANNEL_MSG_RECV    8  // a reply to CMD_SYNC_NEXT_MESSAGE (ver < 3)
#define RESP_CODE_CURR_TIME           9  // a reply to CMD_GET_DEVICE_TIME
#define RESP_CODE_NO_MORE_MESSAGES    10 // a reply to CMD_SYNC_NEXT_MESSAGE
#define RESP_CODE_EXPORT_CONTACT      11
#define RESP_CODE_BATT_AND_STORAGE    12 // a reply to a CMD_GET_BATT_AND_STORAGE
#define RESP_CODE_DEVICE_INFO         13 // a reply to CMD_DEVICE_QUERY
#define RESP_CODE_PRIVATE_KEY         14 // a reply to CMD_EXPORT_PRIVATE_KEY
#define RESP_CODE_DISABLED            15
#define RESP_CODE_CONTACT_MSG_RECV_V3 16 // a reply to CMD_SYNC_NEXT_MESSAGE (ver >= 3)
#define RESP_CODE_CHANNEL_MSG_RECV_V3 17 // a reply to CMD_SYNC_NEXT_MESSAGE (ver >= 3)
#define RESP_CODE_CHANNEL_INFO        18 // a reply to CMD_GET_CHANNEL
#define RESP_CODE_SIGN_START          19
#define RESP_CODE_SIGNATURE           20
#define RESP_CODE_CUSTOM_VARS         21
#define RESP_CODE_ADVERT_PATH         22
#define RESP_CODE_TUNING_PARAMS       23
#define RESP_CODE_STATS               24   // v8+, second byte is stats type
#define RESP_CODE_AUTOADD_CONFIG      25
#define RESP_ALLOWED_REPEAT_FREQ      26
#define RESP_CODE_CHANNEL_DATA_RECV   27
#define RESP_CODE_DEFAULT_FLOOD_SCOPE 28
#define RESP_CODE_CLI_REPLY           29  // v14+, a reply to CMD_RUN_CLI_COMMAND

#define MAX_CHANNEL_DATA_LENGTH       (MAX_FRAME_SIZE - 9)

#define SEND_TIMEOUT_BASE_MILLIS        500
#define FLOOD_SEND_TIMEOUT_FACTOR       16.0f
#define DIRECT_SEND_PERHOP_FACTOR       6.0f
#define DIRECT_SEND_PERHOP_EXTRA_MILLIS 250
#define LAZY_CONTACTS_WRITE_DELAY       5000

#define PUBLIC_GROUP_PSK                "izOH6cXN6mrJ5e26oRXNcg=="

// these are _pushed_ to client app at any time
#define PUSH_CODE_ADVERT                0x80
#define PUSH_CODE_PATH_UPDATED          0x81
#define PUSH_CODE_SEND_CONFIRMED        0x82
#define PUSH_CODE_MSG_WAITING           0x83
#define PUSH_CODE_RAW_DATA              0x84
#define PUSH_CODE_LOGIN_SUCCESS         0x85
#define PUSH_CODE_LOGIN_FAIL            0x86
#define PUSH_CODE_STATUS_RESPONSE       0x87
#define PUSH_CODE_LOG_RX_DATA           0x88
#define PUSH_CODE_TRACE_DATA            0x89
#define PUSH_CODE_NEW_ADVERT            0x8A
#define PUSH_CODE_TELEMETRY_RESPONSE    0x8B
#define PUSH_CODE_BINARY_RESPONSE       0x8C
#define PUSH_CODE_PATH_DISCOVERY_RESPONSE 0x8D
#define PUSH_CODE_CONTROL_DATA          0x8E   // v8+
#define PUSH_CODE_CONTACT_DELETED       0x8F // used to notify client app of deleted contact when overwriting oldest
#define PUSH_CODE_CONTACTS_FULL         0x90 // used to notify client app that contacts storage is full

#define ERR_CODE_UNSUPPORTED_CMD        1
#define ERR_CODE_NOT_FOUND              2
#define ERR_CODE_TABLE_FULL             3
#define ERR_CODE_BAD_STATE              4
#define ERR_CODE_FILE_IO_ERROR          5
#define ERR_CODE_ILLEGAL_ARG            6

#define MAX_SIGN_DATA_LEN               (8 * 1024) // 8K

// Auto-add config bitmask
// Bit 0: If set, overwrite oldest non-favourite contact when contacts file is full
// Bits 1-4: these indicate which contact types to auto-add when manual_contact_mode = 0x01
#define AUTO_ADD_OVERWRITE_OLDEST (1 << 0)  // 0x01 - overwrite oldest non-favourite when full
#define AUTO_ADD_CHAT             (1 << 1)  // 0x02 - auto-add Chat (Companion) (ADV_TYPE_CHAT)
#define AUTO_ADD_REPEATER         (1 << 2)  // 0x04 - auto-add Repeater (ADV_TYPE_REPEATER)
#define AUTO_ADD_ROOM_SERVER      (1 << 3)  // 0x08 - auto-add Room Server (ADV_TYPE_ROOM)
#define AUTO_ADD_SENSOR           (1 << 4)  // 0x10 - auto-add Sensor (ADV_TYPE_SENSOR)

void MyMesh::writeOKFrame() {
  uint8_t buf[1];
  buf[0] = RESP_CODE_OK;
  _serial->writeFrame(buf, 1);
}
void MyMesh::writeErrFrame(uint8_t err_code) {
  uint8_t buf[2];
  buf[0] = RESP_CODE_ERR;
  buf[1] = err_code;
  _serial->writeFrame(buf, 2);
}

void MyMesh::writeDisabledFrame() {
  uint8_t buf[1];
  buf[0] = RESP_CODE_DISABLED;
  _serial->writeFrame(buf, 1);
}

void MyMesh::writeContactRespFrame(uint8_t code, const ContactInfo &contact) {
  int i = 0;
  out_frame[i++] = code;
  memcpy(&out_frame[i], contact.id.pub_key, PUB_KEY_SIZE);
  i += PUB_KEY_SIZE;
  out_frame[i++] = contact.type;
  out_frame[i++] = contact.flags;
  out_frame[i++] = contact.out_path_len;
  memcpy(&out_frame[i], contact.out_path, MAX_PATH_SIZE);
  i += MAX_PATH_SIZE;
  StrHelper::strzcpy((char *)&out_frame[i], contact.name, 32);
  i += 32;
  memcpy(&out_frame[i], &contact.last_advert_timestamp, 4);
  i += 4;
  memcpy(&out_frame[i], &contact.gps_lat, 4);
  i += 4;
  memcpy(&out_frame[i], &contact.gps_lon, 4);
  i += 4;
  memcpy(&out_frame[i], &contact.lastmod, 4);
  i += 4;
  _serial->writeFrame(out_frame, i);
}

void MyMesh::updateContactFromFrame(ContactInfo &contact, uint32_t& last_mod, const uint8_t *frame, int len) {
  int i = 0;
  uint8_t code = frame[i++]; // eg. CMD_ADD_UPDATE_CONTACT
  memcpy(contact.id.pub_key, &frame[i], PUB_KEY_SIZE);
  i += PUB_KEY_SIZE;
  contact.type = frame[i++];
  contact.flags = frame[i++];
  contact.out_path_len = frame[i++];
  memcpy(contact.out_path, &frame[i], MAX_PATH_SIZE);
  i += MAX_PATH_SIZE;
  memcpy(contact.name, &frame[i], 32);
  contact.name[sizeof(contact.name) - 1] = 0;   // the app is not trusted to NUL-terminate
  i += 32;
  memcpy(&contact.last_advert_timestamp, &frame[i], 4);
  i += 4;
  if (len >= i + 8) { // optional fields
    memcpy(&contact.gps_lat, &frame[i], 4);
    i += 4;
    memcpy(&contact.gps_lon, &frame[i], 4);
    i += 4;
    if (len >= i + 4) {
      memcpy(&last_mod, &frame[i], 4);
    }
  }
}

bool MyMesh::Frame::isChannelMsg() const {
  return buf[0] == RESP_CODE_CHANNEL_MSG_RECV || buf[0] == RESP_CODE_CHANNEL_MSG_RECV_V3 ||
         buf[0] == RESP_CODE_CHANNEL_DATA_RECV;
}

void MyMesh::addToOfflineQueue(const uint8_t frame[], int len) {
  if (offline_queue_len >= OFFLINE_QUEUE_SIZE) {
    MESH_DEBUG_PRINTLN("WARN: offline_queue is full!");
    int pos = 0;
    while (pos < offline_queue_len) {
      if (offline_queue[pos].isChannelMsg()) {
        for (int i = pos; i < offline_queue_len - 1; i++) { // delete oldest channel msg from queue
          offline_queue[i] = offline_queue[i + 1];
        }
        MESH_DEBUG_PRINTLN("INFO: removed oldest channel message from queue.");
        offline_queue[offline_queue_len - 1].len = len;
        memcpy(offline_queue[offline_queue_len - 1].buf, frame, len);
        return;
      }
      pos++;
    }
    MESH_DEBUG_PRINTLN("INFO: no channel messages to remove from queue.");
  } else {
    offline_queue[offline_queue_len].len = len;
    memcpy(offline_queue[offline_queue_len].buf, frame, len);
    offline_queue_len++;
  }
}

int MyMesh::getFromOfflineQueue(uint8_t frame[]) {
  if (offline_queue_len > 0) {         // check offline queue
    size_t len = offline_queue[0].len; // take from top of queue
    memcpy(frame, offline_queue[0].buf, len);

    offline_queue_len--;
    for (int i = 0; i < offline_queue_len; i++) { // delete top item from queue
      offline_queue[i] = offline_queue[i + 1];
    }
    return len;
  }
  return 0; // queue is empty
}

float MyMesh::getAirtimeBudgetFactor() const {
  return _prefs.airtime_factor;
}

int MyMesh::getInterferenceThreshold() const {
  return _prefs.interference_threshold;
}
bool MyMesh::getCADEnabled() const {
  return _prefs.cad_enabled;
}

int MyMesh::calcRxDelay(float score, uint32_t air_time) const {
  if (_prefs.rx_delay_base <= 0.0f) return 0;
  return (int)((pow(_prefs.rx_delay_base, 0.85f - score) - 1.0) * air_time);
}

uint32_t MyMesh::getRetransmitDelay(const mesh::Packet *packet) {
  uint32_t t = (_radio->getEstAirtimeFor(packet->getPathByteLen() + packet->payload_len + 2) * _prefs.tx_delay_factor);
  return getRNG()->nextInt(0, 5*t + 1);
}
uint32_t MyMesh::getDirectRetransmitDelay(const mesh::Packet *packet) {
  uint32_t t = (_radio->getEstAirtimeFor(packet->getPathByteLen() + packet->payload_len + 2) * _prefs.direct_tx_delay_factor);
  return getRNG()->nextInt(0, 5*t + 1);
}

uint8_t MyMesh::getExtraAckTransmitCount() const {
  return _prefs.multi_acks;
}

void MyMesh::logRxRaw(float snr, float rssi, const uint8_t raw[], int len) {
  if (_serial->isConnected() && len + 3 <= MAX_FRAME_SIZE) {
    int i = 0;
    out_frame[i++] = PUSH_CODE_LOG_RX_DATA;
    out_frame[i++] = (int8_t)(snr * 4);
    out_frame[i++] = (int8_t)(rssi);
    memcpy(&out_frame[i], raw, len);
    i += len;

    _serial->writeFrame(out_frame, i);
  }
}

bool MyMesh::isAutoAddEnabled() const {
  return (_prefs.manual_add_contacts & 1) == 0;
}

bool MyMesh::shouldAutoAddContactType(uint8_t contact_type) const {
  if ((_prefs.manual_add_contacts & 1) == 0) {
    return true;
  }

  uint8_t type_bit = 0;
  switch (contact_type) {
    case ADV_TYPE_CHAT:
      type_bit = AUTO_ADD_CHAT;
      break;
    case ADV_TYPE_REPEATER:
      type_bit = AUTO_ADD_REPEATER;
      break;
    case ADV_TYPE_ROOM:
      type_bit = AUTO_ADD_ROOM_SERVER;
      break;
    case ADV_TYPE_SENSOR:
      type_bit = AUTO_ADD_SENSOR;
      break;
    default:
      return false;  // Unknown type, don't auto-add
  }

  return (_prefs.autoadd_config & type_bit) != 0;
}

bool MyMesh::shouldOverwriteWhenFull() const {
  return (_prefs.autoadd_config & AUTO_ADD_OVERWRITE_OLDEST) != 0;
}

uint8_t MyMesh::getAutoAddMaxHops() const {
  return _prefs.autoadd_max_hops;
}

void MyMesh::onContactOverwrite(const uint8_t* pub_key) {
    _store->deleteBlobByKey(pub_key, PUB_KEY_SIZE); // delete from storage
  if (_serial && _serial->isConnected()) {
    out_frame[0] = PUSH_CODE_CONTACT_DELETED;
    memcpy(&out_frame[1], pub_key, PUB_KEY_SIZE);
    _serial->writeFrame(out_frame, 1 + PUB_KEY_SIZE);
  }
}

void MyMesh::onContactsFull() {
  if (_serial && _serial->isConnected()) {
    out_frame[0] = PUSH_CODE_CONTACTS_FULL;
    _serial->writeFrame(out_frame, 1);
  }
}

void MyMesh::onDiscoveredContact(ContactInfo &contact, bool is_new, uint8_t path_len, const uint8_t* path) {
  if (_serial->isConnected()) {
    if (is_new) {
      writeContactRespFrame(PUSH_CODE_NEW_ADVERT, contact);
    } else {
      out_frame[0] = PUSH_CODE_ADVERT;
      memcpy(&out_frame[1], contact.id.pub_key, PUB_KEY_SIZE);
      _serial->writeFrame(out_frame, 1 + PUB_KEY_SIZE);
    }
  }

  // add inbound-path to mem cache
  if (path && mesh::Packet::isValidPathLen(path_len)) {  // check path is valid
    AdvertPath* p = advert_paths;
    uint32_t oldest = 0xFFFFFFFF;
    for (int i = 0; i < ADVERT_PATH_TABLE_SIZE; i++) {   // check if already in table, otherwise evict oldest
      if (memcmp(advert_paths[i].pubkey_prefix, contact.id.pub_key, sizeof(AdvertPath::pubkey_prefix)) == 0) {
        p = &advert_paths[i];   // found
        break;
      }
      if (advert_paths[i].recv_timestamp < oldest) {
        oldest = advert_paths[i].recv_timestamp;
        p = &advert_paths[i];
      }
    }

    memcpy(p->pubkey_prefix, contact.id.pub_key, sizeof(p->pubkey_prefix));
    strcpy(p->name, contact.name);
    p->recv_timestamp = getRTCClock()->getCurrentTime();
    p->path_len = mesh::Packet::copyPath(p->path, path, path_len);
  }

  if (_listener) _listener->onDiscoveredContact(contact, is_new, path_len, path);

  if (!is_new) dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY); // only schedule lazy write for contacts that are in contacts[]
}

void MyMesh::onContactPathUpdated(const ContactInfo &contact) {
  out_frame[0] = PUSH_CODE_PATH_UPDATED;
  memcpy(&out_frame[1], contact.id.pub_key, PUB_KEY_SIZE);
  _serial->writeFrame(out_frame, 1 + PUB_KEY_SIZE); // NOTE: app may not be connected

  dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
}

ContactInfo*  MyMesh::processAck(const uint8_t *data) {
  if (_listener) {
    uint32_t ack_crc;
    memcpy(&ack_crc, data, 4);
    _listener->onACKRecv(ack_crc);
  }
  // see if matches any in a table
  for (int i = 0; i < EXPECTED_ACK_TABLE_SIZE; i++) {
    if (memcmp(data, &expected_ack_table[i].ack, 4) == 0) { // got an ACK from recipient
      out_frame[0] = PUSH_CODE_SEND_CONFIRMED;
      memcpy(&out_frame[1], data, 4);
      uint32_t trip_time = _ms->getMillis() - expected_ack_table[i].msg_sent;
      memcpy(&out_frame[5], &trip_time, 4);
      _serial->writeFrame(out_frame, 9);

      // NOTE: the same ACK can be received multiple times!
      expected_ack_table[i].ack = 0; // clear expected hash, now that we have received ACK
      return expected_ack_table[i].contact;
    }
  }
  return checkConnectionsAck(data);
}

void MyMesh::queueMessage(const ContactInfo &from, uint8_t txt_type, mesh::Packet *pkt,
                          uint32_t sender_timestamp, const uint8_t *extra, int extra_len, const char *text) {
  int i = 0;
  if (app_target_ver >= 3) {
    out_frame[i++] = RESP_CODE_CONTACT_MSG_RECV_V3;
    out_frame[i++] = (int8_t)(pkt->getSNR() * 4);
    out_frame[i++] = 0; // reserved1
    out_frame[i++] = 0; // reserved2
  } else {
    out_frame[i++] = RESP_CODE_CONTACT_MSG_RECV;
  }
  memcpy(&out_frame[i], from.id.pub_key, 6);
  i += 6; // just 6-byte prefix
  uint8_t path_len = out_frame[i++] = pkt->isRouteFlood() ? pkt->path_len : 0xFF;
  out_frame[i++] = txt_type;
  memcpy(&out_frame[i], &sender_timestamp, 4);
  i += 4;
  if (extra_len > 0) {
    memcpy(&out_frame[i], extra, extra_len);
    i += extra_len;
  }
  int tlen = strlen(text); // TODO: UTF-8 ??
  if (i + tlen > MAX_FRAME_SIZE) {
    tlen = MAX_FRAME_SIZE - i;
  }
  memcpy(&out_frame[i], text, tlen);
  i += tlen;
  addToOfflineQueue(out_frame, i);

  if (_serial->isConnected()) {
    uint8_t frame[1];
    frame[0] = PUSH_CODE_MSG_WAITING; // send push 'tickle'
    _serial->writeFrame(frame, 1);
  }

  if (_listener) {
    _listener->onMessageRecv(pkt, from, txt_type, sender_timestamp, text);
    _listener->onQueueSizeChanged(offline_queue_len);
  }
}

bool MyMesh::filterRecvFloodPacket(mesh::Packet* packet) {
  // meshcore-adaptive: a rebroadcast copy of our own flood packet is a
  // heard-repeat confirmation. Path must be non-empty (a repeater added
  // its hash); the packet hash excludes mutable path bytes.
  if (packet->getPathHashCount() > 0) {
    uint8_t hash[MAX_HASH_SIZE];
    packet->calculatePacketHash(hash);
    for (auto& slot : _pending_echo) {
      if (slot.active && memcmp(slot.hash, hash, sizeof(slot.hash)) == 0) {
        slot.active = false;
        _adaptive.onConfirmation(packet->getSNR(), _prefs.sf, _ms->getMillis());
        _last_adaptive_confirm_ms = _ms->getMillis();
        if (slot.is_quick) {
          _quick_echo_state = 2;
          _quick_echo_expiry_ms = futureMillis(30000);
        }
        return true;  // duplicate of our own packet: do not process
      }
    }
  }
  return false;
}

void MyMesh::syncAdaptivePrefs() {
  AdaptiveTxController::Config cfg;
  cfg.enabled = _prefs.adaptive_tx_enabled != 0;
  cfg.floor_dbm = _prefs.adaptive_tx_floor_dbm;
  cfg.target_margin_db = _prefs.adaptive_tx_target_margin_db;
  cfg.hybrid_enabled = _prefs.adaptive_tx_hybrid_enabled != 0;
  cfg.hybrid_start_dbm = _prefs.adaptive_tx_hybrid_start_dbm;
  _adaptive.setConfig(cfg);
  _adaptive.reset(_prefs.tx_power_dbm, _ms->getMillis());
  setTxPowerCeiling(_prefs.tx_power_dbm);
}

uint16_t MyMesh::getAdvertFeat1() const {
  // Adverts flood publicly: coarse battery % only when the user opted
  // in, and only when the reading is a plausible pack voltage.
  if (!_prefs.advert_batt_enabled) return 0;
  return adaptive_extras::encodeAdvertBattery(board.getBattMilliVolts());
}

bool MyMesh::armSos() {
  // Private scope only: the remembered quick channel must exist and be
  // a keyed channel. Hashtag/Public channels are refused outright --
  // there is no fallback channel and no public SOS spam path.
  ChannelDetails ch;
  if (!getChannel(_prefs.quick_channel_idx, ch) ||
      adaptive_extras::isPublicChannelName(ch.name)) {
    return false;
  }
  _sos.arm(_ms->getMillis(), _prefs.sos_interval_mins, _prefs.sos_max_bursts);
  return true;
}

void MyMesh::sendSosBeacon() {
  ChannelDetails ch;
  if (!getChannel(_prefs.quick_channel_idx, ch) ||
      adaptive_extras::isPublicChannelName(ch.name)) {
    _sos.disarm();  // channel changed under us: stop, never reroute
    return;
  }
  char text[80];
  int batt = adaptive_extras::batteryCoarsePercent(
      adaptive_extras::batteryPercentFromMilliVolts(board.getBattMilliVolts()));
  int n = snprintf(text, sizeof(text), "SOS beacon %d/%d",
                   (int)_sos.sent() + 1, (int)_sos.maxBursts());
  if (batt >= 0 && n > 0 && n < (int)sizeof(text)) {
    n += snprintf(text + n, sizeof(text) - n, " batt ~%d%%", batt);
  }
  // Location only under the existing advert-location policy (the user
  // already shares it in public adverts); the SOS itself stays private.
  if (_prefs.advert_loc_policy != ADVERT_LOC_NONE &&
      (sensors.node_lat != 0 || sensors.node_lon != 0) &&
      n > 0 && n < (int)sizeof(text)) {
    snprintf(text + n, sizeof(text) - n, " %.5f,%.5f",
             sensors.node_lat, sensors.node_lon);
  }
  // Urgent = ceiling power, no hybrid resend. Force the configured
  // flood scope even if the app last asked for unscoped sends.
  bool saved_unscoped = send_unscoped;
  send_unscoped = false;
  bool ok = sendGroupMessage(getRTCClock()->getCurrentTime(), ch.channel,
                             _prefs.node_name, text, strlen(text), true);
  send_unscoped = saved_unscoped;
  if (ok) {
    _sos.markSent(_ms->getMillis());
  } else {
    _sos.markFailed(_ms->getMillis());
  }
}

void MyMesh::trackFloodEcho(mesh::Packet* pkt, bool is_quick, int8_t power_dbm,
                            uint8_t attempt, bool allow_retry) {
  uint8_t hash[MAX_HASH_SIZE];
  pkt->calculatePacketHash(hash);
  auto& slot = _pending_echo[_pending_echo_next];
  _pending_echo_next = (_pending_echo_next + 1) % 4;
  memcpy(slot.hash, hash, sizeof(slot.hash));
  uint32_t airtime = _radio->getEstAirtimeFor(pkt->getRawLength());
  uint32_t window = airtime * 4;
  if (window < 6000) window = 6000;
  if (window > 30000) window = 30000;
  slot.deadline_ms = futureMillis(window);
  slot.active = true;
  slot.is_quick = is_quick;
  slot.retry_len = 0;
  slot.retry_power_dbm = power_dbm;
  slot.retry_attempt = attempt;
  if (allow_retry && _adaptive.hybridEnabled() && !pkt->tx_urgent &&
      !_prefs.isRepeatEn() && power_dbm != mesh::Packet::TX_POWER_UNSET &&
      power_dbm < _prefs.tx_power_dbm) {
    // Keep the exact originated packet for a possible escalated resend.
    // The packet hash excludes mutable path bytes, so the resend is the
    // same message; nodes that already saw it suppress the duplicate.
    slot.retry_len = pkt->writeTo(slot.retry_raw);
  }
  if (is_quick) _quick_echo_state = 1;
}

bool MyMesh::resendHybridEcho(PendingEcho& slot) {
  if (slot.retry_len == 0 || !_adaptive.hybridEnabled() || _prefs.isRepeatEn()) {
    return false;
  }
  int8_t next = _adaptive.escalationPower(slot.retry_power_dbm, slot.retry_attempt);
  if (next <= slot.retry_power_dbm && next < _prefs.tx_power_dbm) return false;
  mesh::Packet* pkt = obtainNewPacket();
  if (pkt == NULL) return false;
  if (!pkt->readFrom(slot.retry_raw, slot.retry_len)) {
    releasePacket(pkt);
    return false;
  }
  bool is_quick = slot.is_quick;
  uint8_t attempt = slot.retry_attempt + 1;
  pkt->tx_power_dbm = next;  // pre-stamped: selectTxPowerForPacket is skipped
  pkt->tx_urgent = false;
  // Track before queueing so the new echo window replaces this slot.
  trackFloodEcho(pkt, is_quick, next, attempt, true);
  _last_adaptive_send_ms = _ms->getMillis();
  if (pkt->hasTransportCodes()) {
    uint16_t codes[2] = {pkt->transport_codes[0], pkt->transport_codes[1]};
    sendFlood(pkt, codes, (uint32_t)0, _prefs.path_hash_mode + 1);
  } else {
    sendFlood(pkt, (uint32_t)0, _prefs.path_hash_mode + 1);
  }
  return true;
}

int8_t MyMesh::selectTxPowerForPacket(mesh::Packet* packet) {
  uint8_t type = packet->getPayloadType();
  bool adaptable = (type == PAYLOAD_TYPE_GRP_TXT || type == PAYLOAD_TYPE_TXT_MSG);
  if (!adaptable) return mesh::Packet::TX_POWER_UNSET;  // advert/ack/control/path: ceiling
  int8_t pwr = _adaptive.selectPower(_ms->getMillis(), packet->tx_urgent, _prefs.isRepeatEn());
  _last_adaptive_send_ms = _ms->getMillis();
  if (packet->isRouteFlood() || type == PAYLOAD_TYPE_GRP_TXT) {
    // GRP_TXT is flood by construction; route is set before stamping.
    // Hybrid automatic resend applies to channel flood text only; direct
    // messages keep app retry, which picks up the escalated power.
    trackFloodEcho(packet, type == PAYLOAD_TYPE_GRP_TXT, pwr, 1,
                   type == PAYLOAD_TYPE_GRP_TXT);
  }
  return pwr;
}

void MyMesh::onAckRecv(mesh::Packet* packet, uint32_t ack_crc) {
  if (ack_crc != 0 && ack_crc != _last_ack_crc_seen) {
    _last_ack_crc_seen = ack_crc;
    _adaptive.onConfirmation(packet->getSNR(), _prefs.sf, _ms->getMillis());
    _last_adaptive_confirm_ms = _ms->getMillis();
  }
  BaseChatMesh::onAckRecv(packet, ack_crc);
}

bool MyMesh::allowPacketForward(const mesh::Packet* packet) {
  return _prefs.isRepeatEn();
}

void MyMesh::sendFloodScoped(const TransportKey& scope, mesh::Packet* pkt, uint32_t delay_millis) {
  if (scope.isNull()) {
    sendFlood(pkt, delay_millis, _prefs.path_hash_mode + 1);
  } else {
    uint16_t codes[2];
    codes[0] = scope.calcTransportCode(pkt);
    codes[1] = 0;  // REVISIT: set to 'home' Region, for sender/return region?
    sendFlood(pkt, codes, delay_millis, _prefs.path_hash_mode + 1);
  }
}

void MyMesh::sendFloodScoped(const ContactInfo& recipient, mesh::Packet* pkt, uint32_t delay_millis) {
  // TODO: dynamic send_scope, depending on recipient and current 'home' Region
  if (send_unscoped) {
    sendFlood(pkt, delay_millis, _prefs.path_hash_mode + 1);  // app has explicitly requested un-scoped
  } else {
    TransportKey default_scope;
    memcpy(&default_scope.key, _prefs.default_scope_key, sizeof(default_scope.key));

    auto scope = send_scope.isNull() ? &default_scope : &send_scope;
    sendFloodScoped(*scope, pkt, delay_millis);
  }
}
void MyMesh::sendFloodScoped(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t delay_millis) {
  // TODO: have per-channel send_scope
  if (send_unscoped) {
    sendFlood(pkt, delay_millis, _prefs.path_hash_mode + 1);  // app has explicitly requested un-scoped
  } else {
    TransportKey default_scope;
    memcpy(&default_scope.key, _prefs.default_scope_key, sizeof(default_scope.key));

    auto scope = send_scope.isNull() ? &default_scope : &send_scope;
    sendFloodScoped(*scope, pkt, delay_millis);
  }
}

void MyMesh::onMessageRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                           const char *text) {
  markConnectionActive(from); // in case this is from a server, and we have a connection
  queueMessage(from, TXT_TYPE_PLAIN, pkt, sender_timestamp, NULL, 0, text);
}

void MyMesh::onCommandDataRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp, const char *text) {
  markConnectionActive(from); // in case this is from a server, and we have a connection
  queueMessage(from, TXT_TYPE_CLI_DATA, pkt, sender_timestamp, NULL, 0, text);
}

void MyMesh::onCLICommandRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                               const char *text, char* reply) {
  markConnectionActive(from); // in case this is from a server, and we have a connection
  if (from.isRemoteCLIAllowed()) {
    // sender_timestamp is chosen by the remote sender; 0 is reserved
    // as the local-CLI marker in older checks, so never let a mesh
    // command present it. Origin gating is the real check.
    if (sender_timestamp == 0) sender_timestamp = 1;
    _cli_origin = CliOrigin::Remote;
    if (!handleCommand(text, sender_timestamp, reply)) {
      strcat(reply, "Unknown command");   // reply may have cmd prefix from 'text'
    }
  } else {
    queueMessage(from, TXT_TYPE_CLI_COMMAND, pkt, sender_timestamp, NULL, 0, text);
  }
}

void MyMesh::onSignedMessageRecv(const ContactInfo &from, mesh::Packet *pkt, uint32_t sender_timestamp,
                                 const uint8_t *sender_prefix, const char *text) {
  markConnectionActive(from);
  // from.sync_since change needs to be persisted
  dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
  queueMessage(from, TXT_TYPE_SIGNED_PLAIN, pkt, sender_timestamp, sender_prefix, 4, text);
}

void MyMesh::onChannelMessageRecv(const mesh::GroupChannel &channel, mesh::Packet *pkt, uint32_t timestamp,
                                  const char *text) {
  int i = 0;
  if (app_target_ver >= 3) {
    out_frame[i++] = RESP_CODE_CHANNEL_MSG_RECV_V3;
    out_frame[i++] = (int8_t)(pkt->getSNR() * 4);
    out_frame[i++] = 0; // reserved1
    out_frame[i++] = 0; // reserved2
  } else {
    out_frame[i++] = RESP_CODE_CHANNEL_MSG_RECV;
  }

  uint8_t channel_idx = findChannelIdx(channel);
  out_frame[i++] = channel_idx;
  uint8_t path_len = out_frame[i++] = pkt->isRouteFlood() ? pkt->path_len : 0xFF;

  out_frame[i++] = TXT_TYPE_PLAIN;
  memcpy(&out_frame[i], &timestamp, 4);
  i += 4;
  int tlen = strlen(text); // TODO: UTF-8 ??
  if (i + tlen > MAX_FRAME_SIZE) {
    tlen = MAX_FRAME_SIZE - i;
  }
  memcpy(&out_frame[i], text, tlen);
  i += tlen;
  addToOfflineQueue(out_frame, i);

  // Muted channels stay queued for later sync, but do not wake/notify
  // the device or tickle the connected app into notifying.
  bool muted = _prefs.isChannelMuted(channel_idx);
  if (!muted && _serial->isConnected()) {
    uint8_t frame[1];
    frame[0] = PUSH_CODE_MSG_WAITING; // send push 'tickle'
    _serial->writeFrame(frame, 1);
  }
  if (!muted && _listener) {
    // Get the channel name from the channel index
    ChannelDetails channel_details;
    if (!getChannel(channel_idx, channel_details)) {
      strcpy(channel_details.name, "Unknown");
    }
    _listener->onChannelMessageRecv(pkt, channel_details, text);
    _listener->onQueueSizeChanged(offline_queue_len);
  }
}

void MyMesh::onChannelDataRecv(const mesh::GroupChannel &channel, mesh::Packet *pkt, uint16_t data_type,
                               const uint8_t *data, size_t data_len) {
  if (data_len > MAX_CHANNEL_DATA_LENGTH) {
    MESH_DEBUG_PRINTLN("onChannelDataRecv: dropping payload_len=%d exceeds frame limit=%d",
                       (uint32_t)data_len, (uint32_t)MAX_CHANNEL_DATA_LENGTH);
    return;
  }

  int i = 0;
  out_frame[i++] = RESP_CODE_CHANNEL_DATA_RECV;
  out_frame[i++] = (int8_t)(pkt->getSNR() * 4);
  out_frame[i++] = 0; // reserved1
  out_frame[i++] = 0; // reserved2

  uint8_t channel_idx = findChannelIdx(channel);
  out_frame[i++] = channel_idx;
  out_frame[i++] = pkt->isRouteFlood() ? pkt->path_len : 0xFF;
  out_frame[i++] = (uint8_t)(data_type & 0xFF);
  out_frame[i++] = (uint8_t)(data_type >> 8);
  out_frame[i++] = (uint8_t)data_len;

  int copy_len = (int)data_len;
  if (copy_len > 0) {
    memcpy(&out_frame[i], data, copy_len);
    i += copy_len;
  }
  addToOfflineQueue(out_frame, i);

  if (_serial->isConnected()) {
    uint8_t frame[1];
    frame[0] = PUSH_CODE_MSG_WAITING; // send push 'tickle'
    _serial->writeFrame(frame, 1);
  }
  if (_listener) {
    _listener->onChannelDataRecv(pkt, channel, data_type, data, data_len);
  }
}

uint8_t MyMesh::onContactRequest(const ContactInfo &contact, uint32_t sender_timestamp, const uint8_t *data,
                                 uint8_t len, uint8_t *reply) {
  if (data[0] == REQ_TYPE_GET_TELEMETRY_DATA) {
    uint8_t permissions = 0;
    uint8_t cp = contact.flags >> 1; // LSB used as 'favourite' bit (so only use upper bits)

    if (_prefs.telemetry_mode_base == TELEM_MODE_ALLOW_ALL) {
      permissions = TELEM_PERM_BASE;
    } else if (_prefs.telemetry_mode_base == TELEM_MODE_ALLOW_FLAGS) {
      permissions = cp & TELEM_PERM_BASE;
    }

    if (_prefs.telemetry_mode_loc == TELEM_MODE_ALLOW_ALL) {
      permissions |= TELEM_PERM_LOCATION;
    } else if (_prefs.telemetry_mode_loc == TELEM_MODE_ALLOW_FLAGS) {
      permissions |= cp & TELEM_PERM_LOCATION;
    }

    if (_prefs.telemetry_mode_env == TELEM_MODE_ALLOW_ALL) {
      permissions |= TELEM_PERM_ENVIRONMENT;
    } else if (_prefs.telemetry_mode_env == TELEM_MODE_ALLOW_FLAGS) {
      permissions |= cp & TELEM_PERM_ENVIRONMENT;
    }

    uint8_t perm_mask = ~(data[1]);    // NEW: first reserved byte (of 4), is now inverse mask to apply to permissions
    permissions &= perm_mask;

    if (permissions & TELEM_PERM_BASE) { // only respond if base permission bit is set
      telemetry.reset();
      telemetry.addVoltage(TELEM_CHANNEL_SELF, (float)board.getBattMilliVolts() / 1000.0f);
      // query other sensors -- target specific
      sensors.querySensors(permissions, telemetry);

      float temperature = board.getMCUTemperature();
      if(!isnan(temperature)) { // Supported boards with built-in temperature sensor. ESP32-C3 may return NAN
        telemetry.addTemperature(TELEM_CHANNEL_SELF, temperature); // Built-in MCU Temperature
      }

      memcpy(reply, &sender_timestamp,
             4); // reflect sender_timestamp back in response packet (kind of like a 'tag')

      uint8_t tlen = telemetry.getSize();
      memcpy(&reply[4], telemetry.getBuffer(), tlen);
      return 4 + tlen;
    }
  } else if (_listener) {
    return _listener->onUnhandledRequest(contact, sender_timestamp, data, len, reply);
  }
  return 0; // unknown
}

void MyMesh::onContactResponse(const ContactInfo &contact, const uint8_t *data, uint8_t len) {
  uint32_t tag;
  memcpy(&tag, data, 4);

  if (pending_login && memcmp(&pending_login, contact.id.pub_key, 4) == 0) { // check for login response
    // yes, is response to pending sendLogin()
    pending_login = 0;

    int i = 0;
    if (memcmp(&data[4], "OK", 2) == 0) { // legacy Repeater login OK response
      out_frame[i++] = PUSH_CODE_LOGIN_SUCCESS;
      out_frame[i++] = 0; // legacy: is_admin = false
      memcpy(&out_frame[i], contact.id.pub_key, 6);
      i += 6;                                     // pub_key_prefix
    } else if (data[4] == RESP_SERVER_LOGIN_OK) { // new login response
      uint16_t keep_alive_secs = ((uint16_t)data[5]) * 16;
      if (keep_alive_secs > 0) {
        startConnection(contact, keep_alive_secs);
      }
      out_frame[i++] = PUSH_CODE_LOGIN_SUCCESS;
      out_frame[i++] = data[6]; // permissions (eg. is_admin)
      memcpy(&out_frame[i], contact.id.pub_key, 6);
      i += 6; // pub_key_prefix
      memcpy(&out_frame[i], &tag, 4);
      i += 4; // NEW: include server timestamp
      out_frame[i++] = data[7]; // NEW (v7): ACL permissions
      out_frame[i++] = data[12]; // FIRMWARE_VER_LEVEL
    } else {
      out_frame[i++] = PUSH_CODE_LOGIN_FAIL;
      out_frame[i++] = 0; // reserved
      memcpy(&out_frame[i], contact.id.pub_key, 6);
      i += 6; // pub_key_prefix
    }
    _serial->writeFrame(out_frame, i);
  } else if (len > 4 && // check for status response
             pending_status &&
             memcmp(&pending_status, contact.id.pub_key, 4) == 0 // legacy matching scheme
                                                                 // FUTURE: tag == pending_status
  ) {
    pending_status = 0;

    int i = 0;
    out_frame[i++] = PUSH_CODE_STATUS_RESPONSE;
    out_frame[i++] = 0; // reserved
    memcpy(&out_frame[i], contact.id.pub_key, 6);
    i += 6; // pub_key_prefix
    memcpy(&out_frame[i], &data[4], len - 4);
    i += (len - 4);
    _serial->writeFrame(out_frame, i);
  } else if (len > 4 && tag == pending_telemetry) {  // check for matching response tag
    pending_telemetry = 0;

    int i = 0;
    out_frame[i++] = PUSH_CODE_TELEMETRY_RESPONSE;
    out_frame[i++] = 0; // reserved
    memcpy(&out_frame[i], contact.id.pub_key, 6);
    i += 6; // pub_key_prefix
    memcpy(&out_frame[i], &data[4], len - 4);
    i += (len - 4);
    _serial->writeFrame(out_frame, i);
  } else if (len > 4 && tag == pending_req) {  // check for matching response tag
    pending_req = 0;

    int i = 0;
    out_frame[i++] = PUSH_CODE_BINARY_RESPONSE;
    out_frame[i++] = 0; // reserved
    memcpy(&out_frame[i], &tag, 4);   // app needs to match this to RESP_CODE_SENT.tag
    i += 4;
    memcpy(&out_frame[i], &data[4], len - 4);
    i += (len - 4);
    _serial->writeFrame(out_frame, i);
  } else {
    bool handled;
    if (_listener && len > 4) {
      handled = _listener->onUnhandledResponse(contact, tag, &data[4], len - 4);
    } else {
      handled = false;
    }
    if (!handled) {   // let the app know about unknown/unhandled responses (eg. push telemetry packets)
      int i = 0;
      out_frame[i++] = PUSH_CODE_BINARY_RESPONSE;
      out_frame[i++] = 0; // reserved
      memcpy(&out_frame[i], data, len);
      i += len;
      _serial->writeFrame(out_frame, i);
    }
  }
}

bool MyMesh::onContactPathRecv(ContactInfo& contact, uint8_t* in_path, uint8_t in_path_len, uint8_t* out_path, uint8_t out_path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) {
  if (extra_type == PAYLOAD_TYPE_RESPONSE && extra_len > 4) {
    uint32_t tag;
    memcpy(&tag, extra, 4);

    if (tag == pending_discovery) {  // check for matching response tag)
      pending_discovery = 0;

      if (!mesh::Packet::isValidPathLen(in_path_len) || !mesh::Packet::isValidPathLen(out_path_len)) {
        MESH_DEBUG_PRINTLN("onContactPathRecv, invalid path sizes: %d, %d", in_path_len, out_path_len);
      } else {
        int i = 0;
        out_frame[i++] = PUSH_CODE_PATH_DISCOVERY_RESPONSE;
        out_frame[i++] = 0; // reserved
        memcpy(&out_frame[i], contact.id.pub_key, 6);
        i += 6; // pub_key_prefix
        out_frame[i++] = out_path_len;
        i += mesh::Packet::writePath(&out_frame[i], out_path, out_path_len);
        out_frame[i++] = in_path_len;
        i += mesh::Packet::writePath(&out_frame[i], in_path, in_path_len);
        // NOTE: telemetry data in 'extra' is discarded at present

        _serial->writeFrame(out_frame, i);
      }
      return false;  // DON'T send reciprocal path!
    }
  }
  // let base class handle received path and data
  return BaseChatMesh::onContactPathRecv(contact, in_path, in_path_len, out_path, out_path_len, extra_type, extra, extra_len);
}

void MyMesh::onControlDataRecv(mesh::Packet *packet) {
  if (packet->payload_len + 4 > sizeof(out_frame)) {
    MESH_DEBUG_PRINTLN("onControlDataRecv(), payload_len too long: %d", packet->payload_len);
    return;
  }
  int i = 0;
  out_frame[i++] = PUSH_CODE_CONTROL_DATA;
  out_frame[i++] = (int8_t)(_radio->getLastSNR() * 4);
  out_frame[i++] = (int8_t)(_radio->getLastRSSI());
  out_frame[i++] = packet->path_len;
  memcpy(&out_frame[i], packet->payload, packet->payload_len);
  i += packet->payload_len;

  if (_serial->isConnected()) {
    _serial->writeFrame(out_frame, i);
  } else {
    MESH_DEBUG_PRINTLN("onControlDataRecv(), data received while app offline");
  }

  if (_listener) _listener->onControlDataRecv(packet);
}

void MyMesh::onRawDataRecv(mesh::Packet *packet) {
  if (packet->payload_len + 4 > sizeof(out_frame)) {
    MESH_DEBUG_PRINTLN("onRawDataRecv(), payload_len too long: %d", packet->payload_len);
    return;
  }
  int i = 0;
  out_frame[i++] = PUSH_CODE_RAW_DATA;
  out_frame[i++] = (int8_t)(_radio->getLastSNR() * 4);
  out_frame[i++] = (int8_t)(_radio->getLastRSSI());
  out_frame[i++] = 0xFF; // reserved (possibly path_len in future)
  memcpy(&out_frame[i], packet->payload, packet->payload_len);
  i += packet->payload_len;

  if (_serial->isConnected()) {
    _serial->writeFrame(out_frame, i);
  } else {
    MESH_DEBUG_PRINTLN("onRawDataRecv(), data received while app offline");
  }
  if (_listener) {
    _listener->onRawDataRecv(packet);
  }
}

void MyMesh::onTraceRecv(mesh::Packet *packet, uint32_t tag, uint32_t auth_code, uint8_t flags,
                         const uint8_t *path_snrs, const uint8_t *path_hashes, uint8_t path_len) {
  uint8_t path_sz = flags & 0x03;  // NEW v1.11+
  if (12 + path_len + (path_len >> path_sz) + 1 > sizeof(out_frame)) {
    MESH_DEBUG_PRINTLN("onTraceRecv(), path_len is too long: %d", (uint32_t)path_len);
    return;
  }
  int i = 0;
  out_frame[i++] = PUSH_CODE_TRACE_DATA;
  out_frame[i++] = 0; // reserved
  out_frame[i++] = path_len;
  out_frame[i++] = flags;
  memcpy(&out_frame[i], &tag, 4);
  i += 4;
  memcpy(&out_frame[i], &auth_code, 4);
  i += 4;
  memcpy(&out_frame[i], path_hashes, path_len);
  i += path_len;

  memcpy(&out_frame[i], path_snrs, path_len >> path_sz);
  i += path_len >> path_sz;
  out_frame[i++] = (int8_t)(packet->getSNR() * 4); // extra/final SNR (to this node)

  if (_serial->isConnected()) {
    _serial->writeFrame(out_frame, i);
  } else {
    MESH_DEBUG_PRINTLN("onTraceRecv(), data received while app offline");
  }
  if (_listener) {
    _listener->onTraceRecv(packet, tag, auth_code, flags, path_snrs, path_hashes, path_len);
  }
}

uint32_t MyMesh::calcFloodTimeoutMillisFor(uint32_t pkt_airtime_millis) const {
  return SEND_TIMEOUT_BASE_MILLIS + (FLOOD_SEND_TIMEOUT_FACTOR * pkt_airtime_millis);
}
uint32_t MyMesh::calcDirectTimeoutMillisFor(uint32_t pkt_airtime_millis, uint8_t path_len) const {
  uint8_t path_hash_count = path_len & 63;
  return SEND_TIMEOUT_BASE_MILLIS +
         ((pkt_airtime_millis * DIRECT_SEND_PERHOP_FACTOR + DIRECT_SEND_PERHOP_EXTRA_MILLIS) *
          (path_hash_count + 1));
}

void MyMesh::onSendTimeout() {
  // Direct/flood DM timeout with no confirmation since the send = loss.
  if (_last_adaptive_send_ms != 0 &&
      (long)(_last_adaptive_confirm_ms - _last_adaptive_send_ms) < 0) {
    _adaptive.onLoss(_ms->getMillis());
  }
}

MyMesh::MyMesh(mesh::Radio &radio, mesh::RNG &rng, mesh::RTCClock &rtc, SimpleMeshTables &tables, DataStore& store)
    : BaseChatMesh(radio, *new ArduinoMillis(), rng, rtc, *new StaticPoolPacketManager(16), tables),
      _serial(NULL), telemetry(MAX_PACKET_PAYLOAD - 4), _store(&store), _listener(NULL), _iter(0) {
  _iter_started = false;
  _cli_rescue = false;
  cli_command[0] = 0;
  offline_queue_len = 0;
  app_target_ver = 0;
  clearPendingReqs();
  next_ack_idx = 0;
  sign_data = NULL;
  dirty_contacts_expiry = 0;
  memset(advert_paths, 0, sizeof(advert_paths));
  memset(send_scope.key, 0, sizeof(send_scope.key));
  memset(_pending_echo, 0, sizeof(_pending_echo));
  send_unscoped = false;

  // defaults
  _prefs.airtime_factor = 1.0;
  _prefs.tx_delay_factor = 0.5f;
  _prefs.direct_tx_delay_factor = 0.2f;
  strcpy(_prefs.node_name, "NONAME");
  _prefs.freq = LORA_FREQ;
  _prefs.sf = LORA_SF;
  _prefs.bw = LORA_BW;
  _prefs.cr = LORA_CR;
  _prefs.tx_power_dbm = LORA_TX_POWER;
  _prefs.gps_enabled = 0;       // GPS disabled by default
  _prefs.gps_interval = 0;      // No automatic GPS updates by default
  _prefs.radio_fem_rxgain = 1;
#ifdef RADIO_FEM_TXGAIN
  _prefs.radio_fem_txgain = RADIO_FEM_TXGAIN;   // board-specific default for PA
#else
  _prefs.radio_fem_txgain = 0;
#endif
  //_prefs.rx_delay_base = 10.0f;  enable once new algo fixed
  _prefs.setRepeatEn(false);
#if defined(USE_SX1262) || defined(USE_SX1268)
#ifdef SX126X_RX_BOOSTED_GAIN
  _prefs.rx_boosted_gain = SX126X_RX_BOOSTED_GAIN;
#else
  _prefs.rx_boosted_gain = 1; // enabled by default
#endif
#endif
}

void MyMesh::begin() {
  BaseChatMesh::begin();

  if (!_store->loadMainIdentity(self_id)) {
    self_id = radio_new_identity(); // create new random identity
    int count = 0;
    while (count < 10 && (self_id.pub_key[0] == 0x00 || self_id.pub_key[0] == 0xFF)) { // reserved id hashes
      self_id = radio_new_identity();
      count++;
    }
    _store->saveMainIdentity(self_id);
  }

// if name is provided as a build flag, use that as default node name instead
#ifdef ADVERT_NAME
  strcpy(_prefs.node_name, ADVERT_NAME);
#else
  // use hex of first 4 bytes of identity public key as default node name
  char pub_key_hex[10];
  mesh::Utils::toHex(pub_key_hex, self_id.pub_key, 4);
  strcpy(_prefs.node_name, pub_key_hex);
#endif

  // if build provides default-scope, init with that
#ifdef DEFAULT_FLOOD_SCOPE_NAME
  strcpy(_prefs.default_scope_name, DEFAULT_FLOOD_SCOPE_NAME);
  {
    TransportKeyStore temp;
    TransportKey key;
    temp.getAutoKeyFor(0, "#" DEFAULT_FLOOD_SCOPE_NAME, key);
    memcpy(_prefs.default_scope_key, key.key, sizeof(key.key));
  }
#endif

  // load persisted prefs
  _store->loadPrefs(_prefs);
  sensors.node_lat = _prefs.node_lat;
  sensors.node_lon = _prefs.node_lon;

  // sanitise bad pref values
  _prefs.rx_delay_base = constrain(_prefs.rx_delay_base, 0, 20.0f);
  _prefs.tx_delay_factor = constrain(_prefs.tx_delay_factor, 0, 2.0f);
  _prefs.direct_tx_delay_factor = constrain(_prefs.direct_tx_delay_factor, 0, 2.0f);
  _prefs.airtime_factor = constrain(_prefs.airtime_factor, 0, 9.0f);
  _prefs.freq = constrain(_prefs.freq, 150.0f, 2500.0f);
  _prefs.bw = constrain(_prefs.bw, 7.8f, 500.0f);
  _prefs.sf = constrain(_prefs.sf, 5, 12);
  _prefs.cr = constrain(_prefs.cr, 5, 8);
  _prefs.tx_power_dbm = constrain(_prefs.tx_power_dbm, -9, MAX_LORA_TX_POWER);
  _prefs.gps_enabled = constrain(_prefs.gps_enabled, 0, 1);  // Ensure boolean 0 or 1
  _prefs.gps_interval = constrain(_prefs.gps_interval, 0, 86400);  // Max 24 hours
  _prefs.adc_multiplier = constrain(_prefs.adc_multiplier, 0.0f, 10.0f);
  if (!board.setAdcMultiplier(_prefs.adc_multiplier)) _prefs.adc_multiplier = 0.0f;

  _active_ble_pin = _prefs.ble_pin;

  resetContacts();
  _store->loadContacts(this);
  bootstrapRTCfromContacts();
  addChannel("Public", PUBLIC_GROUP_PSK); // pre-configure public channel
  _store->loadChannels(this);

  radio_driver.setParams(_prefs.freq, _prefs.bw, _prefs.sf, _prefs.cr);
  radio_driver.setTxPower(_prefs.tx_power_dbm);
  setTxPowerCeiling(_prefs.tx_power_dbm);
  syncAdaptivePrefs();
  radio_driver.setRxBoostedGainMode(_prefs.rx_boosted_gain);

  board.attachDynamicPrefs(_prefs.getCustom());

  MESH_DEBUG_PRINTLN("RX Boosted Gain Mode: %s",
                     radio_driver.getRxBoostedGainMode() ? "Enabled" : "Disabled");
}

const char *MyMesh::getNodeName() {
  return _prefs.node_name;
}
NodePrefs *MyMesh::getNodePrefs() {
  return &_prefs;
}
uint32_t MyMesh::getBLEPin() {
  return _active_ble_pin;
}
void MyMesh::setBLEPin(uint32_t active_pin) {
  _active_ble_pin = active_pin;
}

struct FreqRange {
  uint32_t lower_freq, upper_freq;
};

static FreqRange repeat_freq_ranges[] = {
  #ifdef ALLOWED_REPEAT_FREQ_RANGE
  ALLOWED_REPEAT_FREQ_RANGE
  #else
  { 433000, 433000 },
  { 869495, 869495 },
  { 918000, 918000 }
  #endif
};

bool MyMesh::isValidClientRepeatFreq(uint32_t f) const {
  for (int i = 0; i < sizeof(repeat_freq_ranges)/sizeof(repeat_freq_ranges[0]); i++) {
    auto r = &repeat_freq_ranges[i];
    if (f >= r->lower_freq && f <= r->upper_freq) return true;
  }
  return false;
}

void MyMesh::startInterface(BaseSerialInterface &serial) {
  _serial = &serial;
  serial.enable();
}

void MyMesh::handleCmdFrame(size_t len) {
  if (cmd_frame[0] == CMD_DEVICE_QUERY && len >= 2) { // sent when app establishes connection
    app_target_ver = cmd_frame[1];                    // which version of protocol does app understand

    int i = 0;
    out_frame[i++] = RESP_CODE_DEVICE_INFO;
    out_frame[i++] = FIRMWARE_VER_CODE;
    out_frame[i++] = MAX_CONTACTS / 2;   // v3+
    out_frame[i++] = MAX_GROUP_CHANNELS; // v3+
    memcpy(&out_frame[i], &_prefs.ble_pin, 4);
    i += 4;
    memset(&out_frame[i], 0, 12);
    strcpy((char *)&out_frame[i], FIRMWARE_BUILD_DATE);
    i += 12;
    StrHelper::strzcpy((char *)&out_frame[i], board.getManufacturerName(), 40);
    i += 40;
    StrHelper::strzcpy((char *)&out_frame[i], FIRMWARE_VERSION, 20);
    i += 20;
    out_frame[i++] = _prefs.isRepeatEn() ? 1 : 0;   // v9+
    out_frame[i++] = _prefs.path_hash_mode;  // v10+
    _serial->writeFrame(out_frame, i);
  } else if (cmd_frame[0] == CMD_APP_START &&
             len >= 8) { // sent when app establishes connection, respond with node ID
    //  cmd_frame[1..7]  reserved future
    char *app_name = (char *)&cmd_frame[8];
    cmd_frame[len] = 0; // make app_name null terminated
    MESH_DEBUG_PRINTLN("App %s connected", app_name);

    _iter_started = false; // stop any left-over ContactsIterator
    int i = 0;
    out_frame[i++] = RESP_CODE_SELF_INFO;
    out_frame[i++] = ADV_TYPE_CHAT; // what this node Advert identifies as (maybe node's pronouns too?? :-)
    out_frame[i++] = _prefs.tx_power_dbm;
    out_frame[i++] = MAX_LORA_TX_POWER;
    memcpy(&out_frame[i], self_id.pub_key, PUB_KEY_SIZE);
    i += PUB_KEY_SIZE;

    int32_t lat, lon;
    lat = (sensors.node_lat * 1000000.0);
    lon = (sensors.node_lon * 1000000.0);
    memcpy(&out_frame[i], &lat, 4);
    i += 4;
    memcpy(&out_frame[i], &lon, 4);
    i += 4;
    out_frame[i++] = _prefs.multi_acks; // new v7+
    out_frame[i++] = _prefs.advert_loc_policy;
    out_frame[i++] = (_prefs.telemetry_mode_env << 4) | (_prefs.telemetry_mode_loc << 2) |
                     (_prefs.telemetry_mode_base); // v5+
    out_frame[i++] = _prefs.manual_add_contacts;

    uint32_t freq = _prefs.freq * 1000;
    memcpy(&out_frame[i], &freq, 4);
    i += 4;
    uint32_t bw = _prefs.bw * 1000;
    memcpy(&out_frame[i], &bw, 4);
    i += 4;
    out_frame[i++] = _prefs.sf;
    out_frame[i++] = _prefs.cr;

    int tlen = strlen(_prefs.node_name); // revisit: UTF_8 ??
    memcpy(&out_frame[i], _prefs.node_name, tlen);
    i += tlen;
    _serial->writeFrame(out_frame, i);
  } else if (cmd_frame[0] == CMD_RUN_CLI_COMMAND && len >= 3) { // V14+
    int i = 1;
    char *text = (char *)&cmd_frame[i];
    int tlen = len - i;
    text[tlen] = 0; // ensure null

    reply_buf[0] = 0;
    _cli_origin = _serial->lastFrameFromLocalInterface()
                      ? CliOrigin::Local
                      : CliOrigin::Network;
    if (!handleCommand(text, 0, reply_buf)) {
      // bounded append: reply may have cmd prefix from 'text'
      int cur = strlen(reply_buf);
      if (cur > (int)sizeof(reply_buf) - 1) cur = sizeof(reply_buf) - 1;
      StrHelper::strncpy(reply_buf + cur, "Unknown command",
                         sizeof(reply_buf) - cur);
    }
    _cli_origin = CliOrigin::Remote;
    out_frame[0] = RESP_CODE_CLI_REPLY;
    int rlen = strlen(reply_buf);
    if (rlen > MAX_FRAME_SIZE - 1) rlen = MAX_FRAME_SIZE - 1;
    memcpy(&out_frame[1], reply_buf, rlen);
    // Reply only to the requesting interface: broadcasting would let a
    // passive TCP client observe a USB/BLE session (e.g. clone parts).
    _serial->writeFrameToLastRecv(out_frame, 1 + rlen);
  } else if (cmd_frame[0] == CMD_SEND_TXT_MSG && len >= 14) {
    int i = 1;
    uint8_t txt_type = cmd_frame[i++];
    uint8_t attempt = cmd_frame[i++];
    uint32_t msg_timestamp;
    memcpy(&msg_timestamp, &cmd_frame[i], 4);
    i += 4;
    uint8_t *pub_key_prefix = &cmd_frame[i];
    i += 6;
    ContactInfo *recipient = lookupContactByPubKey(pub_key_prefix, 6);
    if (recipient && (txt_type == TXT_TYPE_PLAIN || txt_type == TXT_TYPE_CLI_DATA || txt_type == TXT_TYPE_CLI_COMMAND)) {
      char *text = (char *)&cmd_frame[i];
      int tlen = len - i;
      uint32_t est_timeout;
      text[tlen] = 0; // ensure null
      int result;
      uint32_t expected_ack;
      if (txt_type == TXT_TYPE_CLI_DATA || txt_type == TXT_TYPE_CLI_COMMAND) {
        msg_timestamp = getRTCClock()->getCurrentTimeUnique(); // Use node's RTC instead of app timestamp to avoid tripping replay protection
        result = sendCommandData(*recipient, msg_timestamp, attempt, txt_type, text, est_timeout);
        expected_ack = 0; // no Ack expected
      } else {
        result = sendMessage(*recipient, msg_timestamp, attempt, text, expected_ack, est_timeout);
      }
      // TODO: add expected ACK to table
      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        if (expected_ack) {
          expected_ack_table[next_ack_idx].msg_sent = _ms->getMillis(); // add to circular table
          expected_ack_table[next_ack_idx].ack = expected_ack;
          expected_ack_table[next_ack_idx].contact = recipient;
          next_ack_idx = (next_ack_idx + 1) % EXPECTED_ACK_TABLE_SIZE;
        }

        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &expected_ack, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(recipient == NULL
                        ? ERR_CODE_NOT_FOUND
                        : ERR_CODE_UNSUPPORTED_CMD); // unknown recipient, or unsupported TXT_TYPE_*
    }
  } else if (cmd_frame[0] == CMD_SEND_CHANNEL_TXT_MSG && len >= 7) { // send GroupChannel text msg
    // 7 = code, txt_type, channel_idx and the 4 byte timestamp; the text may be empty.
    // Without this the text length below is computed as len - 7 and turns negative.
    int i = 1;
    uint8_t txt_type = cmd_frame[i++]; // should be TXT_TYPE_PLAIN
    uint8_t channel_idx = cmd_frame[i++];
    uint32_t msg_timestamp;
    memcpy(&msg_timestamp, &cmd_frame[i], 4);
    i += 4;
    const char *text = (char *)&cmd_frame[i];

    if (txt_type != TXT_TYPE_PLAIN) {
      writeErrFrame(ERR_CODE_UNSUPPORTED_CMD);
    } else {
      ChannelDetails channel;
      bool success = getChannel(channel_idx, channel);
      if (success && sendGroupMessage(msg_timestamp, channel.channel, _prefs.node_name, text, len - i)) {
        writeOKFrame();
      } else {
        writeErrFrame(ERR_CODE_NOT_FOUND); // bad channel_idx
      }
    }
  } else if (cmd_frame[0] == CMD_SEND_CHANNEL_DATA) { // send GroupChannel datagram
    if (len < 4) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      return;
    }
    int i = 1;
    uint8_t channel_idx = cmd_frame[i++];
    uint8_t path_len = cmd_frame[i++];

    // validate path len, allowing 0xFF for flood
    if (!mesh::Packet::isValidPathLen(path_len) && path_len != OUT_PATH_UNKNOWN) {
      MESH_DEBUG_PRINTLN("CMD_SEND_CHANNEL_DATA invalid path size: %d", path_len);
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      return;
    }

    // parse provided path if not flood
    uint8_t path[MAX_PATH_SIZE];
    if (path_len != OUT_PATH_UNKNOWN) {
      i += mesh::Packet::writePath(path, &cmd_frame[i], path_len);
    }

    uint16_t data_type = ((uint16_t)cmd_frame[i]) | (((uint16_t)cmd_frame[i + 1]) << 8);
    i += 2;
    const uint8_t *payload = &cmd_frame[i];
    int payload_len = (len > (size_t)i) ? (int)(len - i) : 0;

    ChannelDetails channel;
    if (!getChannel(channel_idx, channel)) {
      writeErrFrame(ERR_CODE_NOT_FOUND); // bad channel_idx
    } else if (data_type == DATA_TYPE_RESERVED) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    } else if (payload_len > MAX_GROUP_DATA_LENGTH) {
      MESH_DEBUG_PRINTLN("CMD_SEND_CHANNEL_DATA payload too long: %d > %d", payload_len, MAX_GROUP_DATA_LENGTH);
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    } else if (sendGroupData(channel.channel, path, path_len, data_type, payload, payload_len)) {
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_TABLE_FULL);
    }
  } else if (cmd_frame[0] == CMD_GET_CONTACTS) { // get Contact list
    if (_iter_started) {
      writeErrFrame(ERR_CODE_BAD_STATE); // iterator is currently busy
    } else {
      if (len >= 5) { // has optional 'since' param
        memcpy(&_iter_filter_since, &cmd_frame[1], 4);
      } else {
        _iter_filter_since = 0;
      }

      uint8_t reply[5];
      reply[0] = RESP_CODE_CONTACTS_START;
      uint32_t count = getNumContacts(); // total, NOT filtered count
      memcpy(&reply[1], &count, 4);
      _serial->writeFrame(reply, 5);

      // start iterator
      _iter = startContactsIterator();
      _iter_started = true;
      _most_recent_lastmod = 0;
    }
  } else if (cmd_frame[0] == CMD_SET_ADVERT_NAME && len >= 2) {
    int nlen = len - 1;
    if (nlen > sizeof(_prefs.node_name) - 1) nlen = sizeof(_prefs.node_name) - 1; // max len
    memcpy(_prefs.node_name, &cmd_frame[1], nlen);
    _prefs.node_name[nlen] = 0; // null terminator
    savePrefs();
    writeOKFrame();
  } else if (cmd_frame[0] == CMD_SET_ADVERT_LATLON && len >= 9) {
    int32_t lat, lon, alt = 0;
    memcpy(&lat, &cmd_frame[1], 4);
    memcpy(&lon, &cmd_frame[5], 4);
    if (len >= 13) {
      memcpy(&alt, &cmd_frame[9], 4); // for FUTURE support
    }
    if (lat <= 90 * 1E6 && lat >= -90 * 1E6 && lon <= 180 * 1E6 && lon >= -180 * 1E6) {
      sensors.node_lat = ((double)lat) / 1000000.0;
      sensors.node_lon = ((double)lon) / 1000000.0;
      savePrefs();
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG); // invalid geo coordinate
    }
  } else if (cmd_frame[0] == CMD_GET_DEVICE_TIME) {
    uint8_t reply[5];
    reply[0] = RESP_CODE_CURR_TIME;
    uint32_t now = getRTCClock()->getCurrentTime();
    memcpy(&reply[1], &now, 4);
    _serial->writeFrame(reply, 5);
  } else if (cmd_frame[0] == CMD_SET_DEVICE_TIME && len >= 5) {
    uint32_t secs;
    memcpy(&secs, &cmd_frame[1], 4);
    uint32_t curr = getRTCClock()->getCurrentTime();
    if (secs >= curr) {
      getRTCClock()->setCurrentTime(secs);
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    }
  } else if (cmd_frame[0] == CMD_SEND_SELF_ADVERT) {
    mesh::Packet* pkt;
    if (_prefs.advert_loc_policy == ADVERT_LOC_NONE) {
      pkt = createSelfAdvert(_prefs.node_name);
    } else {
      pkt = createSelfAdvert(_prefs.node_name, sensors.node_lat, sensors.node_lon);
    }
    if (pkt) {
      if (len >= 2 && cmd_frame[1] == 1) { // optional param (1 = flood, 0 = zero hop)
        unsigned long delay_millis = 0;
        TransportKey default_scope;
        memcpy(&default_scope.key, _prefs.default_scope_key, sizeof(default_scope.key));
        sendFloodScoped(default_scope, pkt, delay_millis);
      } else {
        sendZeroHop(pkt);
      }
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_TABLE_FULL);
    }
  } else if (cmd_frame[0] == CMD_RESET_PATH && len >= 1 + 32) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (recipient) {
      recipient->out_path_len = OUT_PATH_UNKNOWN;
      // recipient->lastmod = ??   shouldn't be needed, app already has this version of contact
      dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // unknown contact
    }
  } else if (cmd_frame[0] == CMD_ADD_UPDATE_CONTACT && len >= 1 + 32 + 2 + 1) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    uint32_t last_mod = getRTCClock()->getCurrentTime();  // fallback value if not present in cmd_frame
    if (recipient) {
      updateContactFromFrame(*recipient, last_mod, cmd_frame, len);
      recipient->lastmod = last_mod;
      dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
      writeOKFrame();
    } else {
      ContactInfo contact;
      updateContactFromFrame(contact, last_mod, cmd_frame, len);
      contact.lastmod = last_mod;
      contact.sync_since = 0;
      if (addContact(contact)) {
        dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
        writeOKFrame();
      } else {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      }
    }
  } else if (cmd_frame[0] == CMD_REMOVE_CONTACT) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (recipient && removeContact(*recipient)) {
      _store->deleteBlobByKey(pub_key, PUB_KEY_SIZE);
      dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // not found, or unable to remove
    }
  } else if (cmd_frame[0] == CMD_SHARE_CONTACT) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (recipient) {
      if (shareContactZeroHop(*recipient)) {
        writeOKFrame();
      } else {
        writeErrFrame(ERR_CODE_TABLE_FULL); // unable to send
      }
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND);
    }
  } else if (cmd_frame[0] == CMD_GET_CONTACT_BY_KEY) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *contact = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (contact) {
      writeContactRespFrame(RESP_CODE_CONTACT, *contact);
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // not found
    }
  } else if (cmd_frame[0] == CMD_EXPORT_CONTACT) {
    if (len < 1 + PUB_KEY_SIZE) {
      // export SELF
      mesh::Packet* pkt;
      if (_prefs.advert_loc_policy == ADVERT_LOC_NONE) {
        pkt = createSelfAdvert(_prefs.node_name);
      } else {
        pkt = createSelfAdvert(_prefs.node_name, sensors.node_lat, sensors.node_lon);
      }
      if (pkt) {
        pkt->header |= ROUTE_TYPE_FLOOD; // would normally be sent in this mode

        out_frame[0] = RESP_CODE_EXPORT_CONTACT;
        uint8_t out_len = pkt->writeTo(&out_frame[1]);
        releasePacket(pkt); // undo the obtainNewPacket()
        _serial->writeFrame(out_frame, out_len + 1);
      } else {
        writeErrFrame(ERR_CODE_TABLE_FULL); // Error
      }
    } else {
      uint8_t *pub_key = &cmd_frame[1];
      ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
      uint8_t out_len;
      if (recipient && (out_len = exportContact(*recipient, &out_frame[1])) > 0) {
        out_frame[0] = RESP_CODE_EXPORT_CONTACT;
        _serial->writeFrame(out_frame, out_len + 1);
      } else {
        writeErrFrame(ERR_CODE_NOT_FOUND); // not found
      }
    }
  } else if (cmd_frame[0] == CMD_IMPORT_CONTACT && len > 2 + 32 + 64) {
    if (importContact(&cmd_frame[1], len - 1)) {
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    }
  } else if (cmd_frame[0] == CMD_SYNC_NEXT_MESSAGE) {
    int out_len;
    if ((out_len = getFromOfflineQueue(out_frame)) > 0) {
      _serial->writeFrame(out_frame, out_len);
      if (_listener) _listener->onQueueSizeChanged(offline_queue_len);
    } else {
      out_frame[0] = RESP_CODE_NO_MORE_MESSAGES;
      _serial->writeFrame(out_frame, 1);
    }
  } else if (cmd_frame[0] == CMD_SET_RADIO_PARAMS) {
    int i = 1;
    uint32_t freq;
    memcpy(&freq, &cmd_frame[i], 4);
    i += 4;
    uint32_t bw;
    memcpy(&bw, &cmd_frame[i], 4);
    i += 4;
    uint8_t sf = cmd_frame[i++];
    uint8_t cr = cmd_frame[i++];
    uint8_t repeat = 0;  // default - false
    if (len > i) {
      repeat = cmd_frame[i++];   // FIRMWARE_VER_CODE  9+
    }

    if (repeat && !isValidClientRepeatFreq(freq)) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    } else if (freq >= 150000 && freq <= 2500000 && sf >= 5 && sf <= 12 && cr >= 5 && cr <= 8 && bw >= 7000 &&
        bw <= 500000) {
      _prefs.sf = sf;
      _prefs.cr = cr;
      _prefs.freq = (float)freq / 1000.0;
      _prefs.bw = (float)bw / 1000.0;
      _prefs.setRepeatEn(repeat != 0);
      savePrefs();

      radio_driver.setParams(_prefs.freq, _prefs.bw, _prefs.sf, _prefs.cr);
      syncAdaptivePrefs();  // radio change: forget learned power
      MESH_DEBUG_PRINTLN("OK: CMD_SET_RADIO_PARAMS: f=%d, bw=%d, sf=%d, cr=%d", freq, bw, (uint32_t)sf,
                         (uint32_t)cr);

      writeOKFrame();
    } else {
      MESH_DEBUG_PRINTLN("Error: CMD_SET_RADIO_PARAMS: f=%d, bw=%d, sf=%d, cr=%d", freq, bw, (uint32_t)sf,
                         (uint32_t)cr);
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    }
  } else if (cmd_frame[0] == CMD_SET_RADIO_TX_POWER) {
    int8_t power = (int8_t)cmd_frame[1];
    if (power < -9 || power > MAX_LORA_TX_POWER) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    } else {
      _prefs.tx_power_dbm = power;
      savePrefs();
      radio_driver.setTxPower(_prefs.tx_power_dbm);
      syncAdaptivePrefs();
      writeOKFrame();
    }
  } else if (cmd_frame[0] == CMD_SET_TUNING_PARAMS) {
    int i = 1;
    uint32_t rx, af;
    memcpy(&rx, &cmd_frame[i], 4);
    i += 4;
    memcpy(&af, &cmd_frame[i], 4);
    i += 4;
    _prefs.rx_delay_base = ((float)rx) / 1000.0f;
    _prefs.airtime_factor = ((float)af) / 1000.0f;
    savePrefs();
    writeOKFrame();
  } else if (cmd_frame[0] == CMD_GET_TUNING_PARAMS) {
    uint32_t rx = _prefs.rx_delay_base * 1000, af = _prefs.airtime_factor * 1000;
    int i = 0;
    out_frame[i++] = RESP_CODE_TUNING_PARAMS;
    memcpy(&out_frame[i], &rx, 4); i += 4;
    memcpy(&out_frame[i], &af, 4); i += 4;
    _serial->writeFrame(out_frame, i);
  } else if (cmd_frame[0] == CMD_SET_OTHER_PARAMS) {
    _prefs.manual_add_contacts = cmd_frame[1];
    if (len >= 3) {
      _prefs.telemetry_mode_base = cmd_frame[2] & 0x03; // v5+
      _prefs.telemetry_mode_loc = (cmd_frame[2] >> 2) & 0x03;
      _prefs.telemetry_mode_env = (cmd_frame[2] >> 4) & 0x03;

      if (len >= 4) {
        _prefs.advert_loc_policy = cmd_frame[3];
        if (len >= 5) {
          _prefs.multi_acks = cmd_frame[4];
        }
      }
    }
    savePrefs();
    writeOKFrame();
  } else if (cmd_frame[0] == CMD_SET_PATH_HASH_MODE && cmd_frame[1] == 0 && len >= 3) {
    if (cmd_frame[2] >= 3) {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    } else {
      _prefs.path_hash_mode = cmd_frame[2];
      savePrefs();
      writeOKFrame();
    }
  } else if (cmd_frame[0] == CMD_REBOOT && memcmp(&cmd_frame[1], "reboot", 6) == 0) {
    if (dirty_contacts_expiry) { // is there are pending dirty contacts write needed?
      saveContacts();
    }
    board.reboot();
  } else if (cmd_frame[0] == CMD_GET_BATT_AND_STORAGE) {
    uint8_t reply[11];
    int i = 0;
    reply[i++] = RESP_CODE_BATT_AND_STORAGE;
    uint16_t battery_millivolts = board.getBattMilliVolts();
    uint32_t used = _store->getStorageUsedKb();
    uint32_t total = _store->getStorageTotalKb();
    memcpy(&reply[i], &battery_millivolts, 2); i += 2;
    memcpy(&reply[i], &used, 4); i += 4;
    memcpy(&reply[i], &total, 4); i += 4;
    _serial->writeFrame(reply, i);
  } else if (cmd_frame[0] == CMD_EXPORT_PRIVATE_KEY) {
#if ENABLE_PRIVATE_KEY_EXPORT
    // Never over the unauthenticated network companion port: anyone on
    // the LAN could read the identity private key (and with it open
    // sealed wifi clone blobs or impersonate this node).
    if (!_serial->lastFrameFromLocalInterface()) {
      writeDisabledFrame();
    } else {
      uint8_t reply[65];
      reply[0] = RESP_CODE_PRIVATE_KEY;
      self_id.writeTo(&reply[1], 64);
      _serial->writeFrameToLastRecv(reply, 65);
      memset(reply, 0, sizeof(reply));
    }
#else
    writeDisabledFrame();
#endif
  } else if (cmd_frame[0] == CMD_IMPORT_PRIVATE_KEY && len >= 65) {
#if ENABLE_PRIVATE_KEY_IMPORT
    if (!_serial->lastFrameFromLocalInterface()) {
      writeDisabledFrame();
    } else
    if (!mesh::LocalIdentity::validatePrivateKey(&cmd_frame[1])) {
        writeErrFrame(ERR_CODE_ILLEGAL_ARG); // invalid key
    } else {
        mesh::LocalIdentity identity;
        identity.readFrom(&cmd_frame[1], 64);
        if (_store->saveMainIdentity(identity)) {
          self_id = identity;
          writeOKFrame();
          // re-load contacts, to invalidate ecdh shared_secrets
          resetContacts();
          _store->loadContacts(this);
        } else {
          writeErrFrame(ERR_CODE_FILE_IO_ERROR);
        }
    }
#else
    writeDisabledFrame();
#endif
  } else if (cmd_frame[0] == CMD_SEND_RAW_DATA && len >= 6) {
    int i = 1;
    uint8_t path_len = cmd_frame[i++];
    if (path_len >= 0 && mesh::Packet::isValidPathLen(path_len)) {
      uint8_t path[MAX_PATH_SIZE];
      i += mesh::Packet::writePath(path, &cmd_frame[i], path_len);
      if (i + 4 > len) {  // min payload 4 bytes
        writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      } else {
        auto pkt = createRawData(&cmd_frame[i], len - i);
        if (pkt) {
          sendDirect(pkt, path, path_len);
          writeOKFrame();
        } else {
          writeErrFrame(ERR_CODE_TABLE_FULL);
        }
      }
    } else {
      writeErrFrame(ERR_CODE_UNSUPPORTED_CMD); // flood, not supported (yet)
    }
  } else if (cmd_frame[0] == CMD_SEND_LOGIN && len >= 1 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    char *password = (char *)&cmd_frame[1 + PUB_KEY_SIZE];
    cmd_frame[len] = 0; // ensure null terminator in password
    if (recipient) {
      uint32_t est_timeout;
      int result = sendLogin(*recipient, password, est_timeout);
      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        clearPendingReqs();
        memcpy(&pending_login, recipient->id.pub_key, 4); // match this to onContactResponse()
        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &pending_login, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // contact not found
    }
  } else if (cmd_frame[0] == CMD_SEND_ANON_REQ && len > 1 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    ContactInfo anon;
    if (recipient == NULL) { // FIRMWARE_VER_CODE 13+,  allow non-contact requests
      memset(&anon, 0, sizeof(anon));
      memcpy(anon.id.pub_key, pub_key, PUB_KEY_SIZE);
      anon.out_path_len = 0;   // default to zero-hop direct
      anon.type = ADV_TYPE_NONE;  // unknown
      anon.lastmod = getRTCClock()->getCurrentTime();

      if (addContact(anon)) recipient = &anon;
    }
    uint8_t *data = &cmd_frame[1 + PUB_KEY_SIZE];
    if (recipient) {
      uint32_t tag, est_timeout;
      int result = sendAnonReq(*recipient, data, len - (1 + PUB_KEY_SIZE), tag, est_timeout);
      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        clearPendingReqs();
        pending_req = tag; // match this to onContactResponse()
        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &tag, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(ERR_CODE_TABLE_FULL); // contacts full
    }
  } else if (cmd_frame[0] == CMD_SEND_STATUS_REQ && len >= 1 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (recipient) {
      uint32_t tag, est_timeout;
      int result = sendRequest(*recipient, REQ_TYPE_GET_STATUS, tag, est_timeout);
      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        clearPendingReqs();
        // FUTURE:  pending_status = tag;  // match this in onContactResponse()
        memcpy(&pending_status, recipient->id.pub_key, 4); // legacy matching scheme
        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &tag, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // contact not found
    }
  } else if (cmd_frame[0] == CMD_SEND_PATH_DISCOVERY_REQ && cmd_frame[1] == 0 && len >= 2 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[2];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (recipient) {
      uint32_t tag, est_timeout;
      // 'Path Discovery' is just a special case of flood + Telemetry req
      uint8_t req_data[9];
      req_data[0] = REQ_TYPE_GET_TELEMETRY_DATA;
      req_data[1] = ~(TELEM_PERM_BASE);  // NEW: inverse permissions mask (ie. we only want BASE telemetry)
      memset(&req_data[2], 0, 3);  // reserved
      getRNG()->random(&req_data[5], 4);   // random blob to help make packet-hash unique
      auto save = recipient->out_path_len;    // temporarily force sendRequest() to flood
      recipient->out_path_len = OUT_PATH_UNKNOWN;
      int result = sendRequest(*recipient, req_data, sizeof(req_data), tag, est_timeout);
      recipient->out_path_len = save;
      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        clearPendingReqs();
        pending_discovery = tag; // match this in onContactResponse()
        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &tag, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // contact not found
    }
  } else if (cmd_frame[0] == CMD_SEND_TELEMETRY_REQ && len >= 4 + PUB_KEY_SIZE) {  // can deprecate, in favour of CMD_SEND_BINARY_REQ
    uint8_t *pub_key = &cmd_frame[4];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (recipient) {
      uint32_t tag, est_timeout;
      int result = sendRequest(*recipient, REQ_TYPE_GET_TELEMETRY_DATA, tag, est_timeout);
      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        clearPendingReqs();
        pending_telemetry = tag; // match this in onContactResponse()
        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &tag, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // contact not found
    }
  } else if (cmd_frame[0] == CMD_SEND_TELEMETRY_REQ && len == 4) {  // 'self' telemetry request
    telemetry.reset();
    telemetry.addVoltage(TELEM_CHANNEL_SELF, (float)board.getBattMilliVolts() / 1000.0f);
    float temperature = board.getMCUTemperature();
    if(!isnan(temperature)) { // Supported boards with built-in temperature sensor. ESP32-C3 may return NAN
      telemetry.addTemperature(TELEM_CHANNEL_SELF, temperature); // Built-in MCU Temperature
    }

    // query other sensors -- target specific
    sensors.querySensors(0xFF, telemetry);

    int i = 0;
    out_frame[i++] = PUSH_CODE_TELEMETRY_RESPONSE;
    out_frame[i++] = 0; // reserved
    memcpy(&out_frame[i], self_id.pub_key, 6);
    i += 6; // pub_key_prefix
    uint8_t tlen = telemetry.getSize();
    memcpy(&out_frame[i], telemetry.getBuffer(), tlen);
    i += tlen;
    _serial->writeFrame(out_frame, i);
  } else if (cmd_frame[0] == CMD_SEND_BINARY_REQ && len >= 2 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    ContactInfo *recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
    if (recipient) {
      uint8_t *req_data = &cmd_frame[1 + PUB_KEY_SIZE];
      uint32_t tag, est_timeout;
      int result = sendRequest(*recipient, req_data, len - (1 + PUB_KEY_SIZE), tag, est_timeout);
      if (result == MSG_SEND_FAILED) {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      } else {
        clearPendingReqs();
        pending_req = tag; // match this in onContactResponse()
        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = (result == MSG_SEND_SENT_FLOOD) ? 1 : 0;
        memcpy(&out_frame[2], &tag, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      }
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // contact not found
    }
  } else if (cmd_frame[0] == CMD_HAS_CONNECTION && len >= 1 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    if (hasConnectionTo(pub_key)) {
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND);
    }
  } else if (cmd_frame[0] == CMD_LOGOUT && len >= 1 + PUB_KEY_SIZE) {
    uint8_t *pub_key = &cmd_frame[1];
    stopConnection(pub_key);
    writeOKFrame();
  } else if (cmd_frame[0] == CMD_GET_CHANNEL && len >= 2) {
    uint8_t channel_idx = cmd_frame[1];
    ChannelDetails channel;
    if (getChannel(channel_idx, channel)) {
      int i = 0;
      out_frame[i++] = RESP_CODE_CHANNEL_INFO;
      out_frame[i++] = channel_idx;
      strcpy((char *)&out_frame[i], channel.name);
      i += 32;
      memcpy(&out_frame[i], channel.channel.secret, 16);
      i += 16; // NOTE: only 128-bit supported
      _serial->writeFrame(out_frame, i);
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND);
    }
  } else if (cmd_frame[0] == CMD_SET_CHANNEL && len >= 2 + 32 + 32) {
    writeErrFrame(ERR_CODE_UNSUPPORTED_CMD); // not supported (yet)
  } else if (cmd_frame[0] == CMD_SET_CHANNEL && len >= 2 + 32 + 16) {
    uint8_t channel_idx = cmd_frame[1];
    ChannelDetails channel;
    StrHelper::strncpy(channel.name, (char *)&cmd_frame[2], 32);
    memset(channel.channel.secret, 0, sizeof(channel.channel.secret));
    memcpy(channel.channel.secret, &cmd_frame[2 + 32], 16); // NOTE: only 128-bit supported
    if (setChannel(channel_idx, channel)) {
      saveChannels();
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND); // bad channel_idx
    }
  } else if (cmd_frame[0] == CMD_SIGN_START) {
    out_frame[0] = RESP_CODE_SIGN_START;
    out_frame[1] = 0; // reserved
    uint32_t len = MAX_SIGN_DATA_LEN;
    memcpy(&out_frame[2], &len, 4);
    _serial->writeFrame(out_frame, 6);

    if (sign_data) {
      free(sign_data);
    }
    sign_data = (uint8_t *)malloc(MAX_SIGN_DATA_LEN);
    sign_data_len = 0;
  } else if (cmd_frame[0] == CMD_SIGN_DATA && len > 1) {
    if (sign_data == NULL || sign_data_len + (len - 1) > MAX_SIGN_DATA_LEN) {
      writeErrFrame(sign_data == NULL ? ERR_CODE_BAD_STATE : ERR_CODE_TABLE_FULL); // error: too long
    } else {
      memcpy(&sign_data[sign_data_len], &cmd_frame[1], len - 1);
      sign_data_len += (len - 1);
      writeOKFrame();
    }
  } else if (cmd_frame[0] == CMD_SIGN_FINISH) {
    if (sign_data) {
      self_id.sign(&out_frame[1], sign_data, sign_data_len);

      free(sign_data); // don't need sign_data now
      sign_data = NULL;

      out_frame[0] = RESP_CODE_SIGNATURE;
      _serial->writeFrame(out_frame, 1 + SIGNATURE_SIZE);
    } else {
      writeErrFrame(ERR_CODE_BAD_STATE);
    }
  } else if (cmd_frame[0] == CMD_SEND_TRACE_PATH && len > 10 && len - 10 < MAX_PACKET_PAYLOAD-5) {
    uint8_t path_len = len - 10;
    uint8_t flags = cmd_frame[9];
    uint8_t path_sz = flags & 0x03;  // NEW v1.11+
    if ((path_len >> path_sz) > MAX_PATH_SIZE || (path_len % (1 << path_sz)) != 0) { // make sure is multiple of path_sz
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    } else {
      uint32_t tag, auth;
      memcpy(&tag, &cmd_frame[1], 4);
      memcpy(&auth, &cmd_frame[5], 4);
      auto pkt = createTrace(tag, auth, flags);
      if (pkt) {
        sendDirect(pkt, &cmd_frame[10], path_len);

        uint32_t t = _radio->getEstAirtimeFor(pkt->payload_len + pkt->path_len + 2);
        uint32_t est_timeout = calcDirectTimeoutMillisFor(t, path_len >> path_sz);

        out_frame[0] = RESP_CODE_SENT;
        out_frame[1] = 0;
        memcpy(&out_frame[2], &tag, 4);
        memcpy(&out_frame[6], &est_timeout, 4);
        _serial->writeFrame(out_frame, 10);
      } else {
        writeErrFrame(ERR_CODE_TABLE_FULL);
      }
    }
  } else if (cmd_frame[0] == CMD_SET_DEVICE_PIN && len >= 5) {

    // get pin from command frame
    uint32_t pin;
    memcpy(&pin, &cmd_frame[1], 4);

    // ensure pin is zero, or a valid 6 digit pin
    if (pin == 0 || (pin >= 100000 && pin <= 999999)) {
      _prefs.ble_pin = pin;
      savePrefs();
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    }
  } else if (cmd_frame[0] == CMD_GET_CUSTOM_VARS) {
    out_frame[0] = RESP_CODE_CUSTOM_VARS;
    char *dp = (char *)&out_frame[1];
    for (int i = 0; i < sensors.getNumSettings() && dp - (char *)&out_frame[1] < 140; i++) {
      if (i > 0) {
        *dp++ = ',';
      }
      strcpy(dp, sensors.getSettingName(i));
      dp = strchr(dp, 0);
      *dp++ = ':';
      strcpy(dp, sensors.getSettingValue(i));
      dp = strchr(dp, 0);
    }
    _serial->writeFrame(out_frame, dp - (char *)out_frame);
  } else if (cmd_frame[0] == CMD_SET_CUSTOM_VAR && len >= 4) {
    cmd_frame[len] = 0;
    char *sp = (char *)&cmd_frame[1];
    char *np = strchr(sp, ':'); // look for separator char
    if (np) {
      *np++ = 0; // modify 'cmd_frame', replace ':' with null
      bool success = sensors.setSettingValue(sp, np);
      if (success) {
        #if ENV_INCLUDE_GPS == 1
        // Update node preferences for GPS settings
        if (strcmp(sp, "gps") == 0) {
          _prefs.gps_enabled = (np[0] == '1') ? 1 : 0;
          savePrefs();
        } else if (strcmp(sp, "gps_interval") == 0) {
          uint32_t interval_seconds = atoi(np);
          _prefs.gps_interval = constrain(interval_seconds, 0, 86400);
          savePrefs();
        }
        #endif
        writeOKFrame();
      } else {
        writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      }
    } else {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG);
    }
  } else if (cmd_frame[0] == CMD_GET_ADVERT_PATH && len >= PUB_KEY_SIZE+2) {
    // FUTURE use:  uint8_t reserved = cmd_frame[1];
    uint8_t *pub_key = &cmd_frame[2];
    AdvertPath* found = NULL;
    for (int i = 0; i < ADVERT_PATH_TABLE_SIZE; i++) {
      auto p = &advert_paths[i];
      if (memcmp(p->pubkey_prefix, pub_key, sizeof(p->pubkey_prefix)) == 0) {
        found = p;
        break;
      }
    }
    if (found) {
      int i = 0;
      out_frame[i++] = RESP_CODE_ADVERT_PATH;
      memcpy(&out_frame[i], &found->recv_timestamp, 4); i += 4;
      out_frame[i++] = found->path_len;
      i += mesh::Packet::writePath(&out_frame[i], found->path, found->path_len);
      _serial->writeFrame(out_frame, i);
    } else {
      writeErrFrame(ERR_CODE_NOT_FOUND);
    }
  } else if (cmd_frame[0] == CMD_GET_STATS && len >= 2) {
    uint8_t stats_type = cmd_frame[1];
    if (stats_type == STATS_TYPE_CORE) {
      int i = 0;
      out_frame[i++] = RESP_CODE_STATS;
      out_frame[i++] = STATS_TYPE_CORE;
      uint16_t battery_mv = board.getBattMilliVolts();
      uint32_t uptime_secs = _ms->getMillis() / 1000;
      uint8_t queue_len = (uint8_t)_mgr->getOutboundTotal();
      memcpy(&out_frame[i], &battery_mv, 2); i += 2;
      memcpy(&out_frame[i], &uptime_secs, 4); i += 4;
      memcpy(&out_frame[i], &_err_flags, 2); i += 2;
      out_frame[i++] = queue_len;
      _serial->writeFrame(out_frame, i);
    } else if (stats_type == STATS_TYPE_RADIO) {
      int i = 0;
      out_frame[i++] = RESP_CODE_STATS;
      out_frame[i++] = STATS_TYPE_RADIO;
      int16_t noise_floor = (int16_t)_radio->getNoiseFloor();
      int8_t last_rssi = (int8_t)radio_driver.getLastRSSI();
      int8_t last_snr = (int8_t)(radio_driver.getLastSNR() * 4); // scaled by 4 for 0.25 dB precision
      uint32_t tx_air_secs = getTotalAirTime() / 1000;
      uint32_t rx_air_secs = getReceiveAirTime() / 1000;
      memcpy(&out_frame[i], &noise_floor, 2); i += 2;
      out_frame[i++] = last_rssi;
      out_frame[i++] = last_snr;
      memcpy(&out_frame[i], &tx_air_secs, 4); i += 4;
      memcpy(&out_frame[i], &rx_air_secs, 4); i += 4;
      _serial->writeFrame(out_frame, i);
    } else if (stats_type == STATS_TYPE_PACKETS) {
      int i = 0;
      out_frame[i++] = RESP_CODE_STATS;
      out_frame[i++] = STATS_TYPE_PACKETS;
      uint32_t recv = radio_driver.getPacketsRecv();
      uint32_t sent = radio_driver.getPacketsSent();
      uint32_t n_sent_flood = getNumSentFlood();
      uint32_t n_sent_direct = getNumSentDirect();
      uint32_t n_recv_flood = getNumRecvFlood();
      uint32_t n_recv_direct = getNumRecvDirect();
      uint32_t n_recv_errors = radio_driver.getPacketsRecvErrors();
      memcpy(&out_frame[i], &recv, 4); i += 4;
      memcpy(&out_frame[i], &sent, 4); i += 4;
      memcpy(&out_frame[i], &n_sent_flood, 4); i += 4;
      memcpy(&out_frame[i], &n_sent_direct, 4); i += 4;
      memcpy(&out_frame[i], &n_recv_flood, 4); i += 4;
      memcpy(&out_frame[i], &n_recv_direct, 4); i += 4;
      memcpy(&out_frame[i], &n_recv_errors, 4); i += 4;
      _serial->writeFrame(out_frame, i);
    } else {
      writeErrFrame(ERR_CODE_ILLEGAL_ARG); // invalid stats sub-type
    }
  } else if (cmd_frame[0] == CMD_FACTORY_RESET && memcmp(&cmd_frame[1], "reset", 5) == 0) {
    if (_serial) {
      MESH_DEBUG_PRINTLN("Factory reset: disabling serial interface to prevent reconnects (BLE/WiFi)");
      _serial->disable(); // Phone app disconnects before we can send OK frame so it's safe here
    }
    bool success = _store->formatFileSystem();
    if (success) {
      writeOKFrame();
      delay(1000);
      board.reboot();  // doesn't return
    } else {
      writeErrFrame(ERR_CODE_FILE_IO_ERROR);
    }
  } else if (cmd_frame[0] == CMD_SET_FLOOD_SCOPE_KEY && len >= 2 && cmd_frame[1] == 0) {
    if (len >= 2 + 16) {
      memcpy(send_scope.key, &cmd_frame[2], sizeof(send_scope.key));  // set scope override TransportKey
    } else {
      memset(send_scope.key, 0, sizeof(send_scope.key));  // reset scope override
    }
    send_unscoped = false;
    writeOKFrame();
  } else if (cmd_frame[0] == CMD_SET_FLOOD_SCOPE_KEY && len >= 2 && cmd_frame[1] == 1) {  // ver 12+
    send_unscoped = true;
    writeOKFrame();
  } else if (cmd_frame[0] == CMD_SET_DEFAULT_FLOOD_SCOPE && len >= 1) {
    if (len >= 1+31+16) {
      int n = strlen((char *) &cmd_frame[1]);
      if (n > 0 && n < 31) {
        strcpy(_prefs.default_scope_name, (char *) &cmd_frame[1]);
        memcpy(_prefs.default_scope_key, &cmd_frame[1+31], 16);
        savePrefs();
        writeOKFrame();
      } else {
        writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      }
    } else {
      memset(_prefs.default_scope_name, 0, sizeof(_prefs.default_scope_name));  // set default scope to null
      memset(_prefs.default_scope_key, 0, sizeof(_prefs.default_scope_key));
      savePrefs();
      writeOKFrame();
    }
  } else if (cmd_frame[0] == CMD_GET_DEFAULT_FLOOD_SCOPE) {
    out_frame[0] = RESP_CODE_DEFAULT_FLOOD_SCOPE;
    if (strlen(_prefs.default_scope_name) > 0) {
      memcpy(&out_frame[1], _prefs.default_scope_name, 31);
      memcpy(&out_frame[1+31], _prefs.default_scope_key, 16);
      _serial->writeFrame(out_frame, 1+31+16);
    } else {
      _serial->writeFrame(out_frame, 1);   // no name or key means null
    }
  } else if (cmd_frame[0] == CMD_SEND_CONTROL_DATA && len >= 2 && (cmd_frame[1] & 0x80) != 0) {
    auto resp = createControlData(&cmd_frame[1], len - 1);
    if (resp) {
      sendZeroHop(resp);
      writeOKFrame();
    } else {
      writeErrFrame(ERR_CODE_TABLE_FULL);
    }
  } else if (cmd_frame[0] == CMD_SET_AUTOADD_CONFIG) {
    _prefs.autoadd_config = cmd_frame[1];
    if (len >= 3) {
      _prefs.autoadd_max_hops = min(cmd_frame[2], (uint8_t)64);
    }
    savePrefs();
    writeOKFrame();
  } else if (cmd_frame[0] == CMD_GET_AUTOADD_CONFIG) {
    int i = 0;
    out_frame[i++] = RESP_CODE_AUTOADD_CONFIG;
    out_frame[i++] = _prefs.autoadd_config;
    out_frame[i++] = _prefs.autoadd_max_hops;
    _serial->writeFrame(out_frame, i);
  } else if (cmd_frame[0] == CMD_GET_ALLOWED_REPEAT_FREQ) {
    int i = 0;
    out_frame[i++] = RESP_ALLOWED_REPEAT_FREQ;
    for (int k = 0; k < sizeof(repeat_freq_ranges)/sizeof(repeat_freq_ranges[0]) && i + 8 < sizeof(out_frame); k++) {
      auto r = &repeat_freq_ranges[k];
      memcpy(&out_frame[i], &r->lower_freq, 4); i += 4;
      memcpy(&out_frame[i], &r->upper_freq, 4); i += 4;
    }
    _serial->writeFrame(out_frame, i);
  } else if (cmd_frame[0] == CMD_SEND_RAW_PACKET && len >= 4) {
    auto pkt = obtainNewPacket();
    if (pkt) {
      uint8_t priority = cmd_frame[1];
      if (tryParsePacket(pkt, &cmd_frame[2], len - 2)) {
        sendPacket(pkt, priority, 0);
        writeOKFrame();
      } else {
        releasePacket(pkt);
        writeErrFrame(ERR_CODE_ILLEGAL_ARG);
      }
    } else {
      writeErrFrame(ERR_CODE_TABLE_FULL);
    }
  } else {
    writeErrFrame(ERR_CODE_UNSUPPORTED_CMD);
    MESH_DEBUG_PRINTLN("ERROR: unknown command: %02X", cmd_frame[0]);
  }
}

static bool save_filter(const ContactInfo& c) {
  return c.type != ADV_TYPE_NONE;   // don't save the transient/anon entries
}

void MyMesh::saveContacts() {
  _store->saveContacts(this, save_filter);
}

void MyMesh::enterCLIRescue() {
  _cli_rescue = true;
  cli_command[0] = 0;
  Serial.println("========= CLI Rescue =========");
}

bool MyMesh::handleCommand(const char* command, uint32_t sender_timestamp, char* reply) {
  while (*command == ' ') command++; // skip leading spaces

  if (strlen(command) > 4 && command[2] == '|') { // optional prefix (for companion radio CLI)
    memcpy(reply, command, 3);                    // reflect the prefix back
    reply += 3;
    *reply = 0;
    command += 3;
  }

  if (_prefs.getRadioPrefs()->handleCommand(command, sender_timestamp, reply)) {  // is radio CLI command?
    if (_prefs.getRadioPrefs()->isDirty()) { savePrefs(); syncAdaptivePrefs(); }
    return true;
  }

  // meshcore-adaptive CLI (no message/identity data in replies)
  if (strcmp(command, "get adaptive") == 0) {
    sprintf(reply, "> %s floor=%d margin=%d current=%d ceiling=%d losses=%d hybrid=%s hybrid_start=%d",
            _prefs.adaptive_tx_enabled ? "on" : "off",
            (int)_prefs.adaptive_tx_floor_dbm, (int)_prefs.adaptive_tx_target_margin_db,
            (int)_adaptive.current(), (int)_prefs.tx_power_dbm,
            (int)_adaptive.consecutiveLosses(),
            _prefs.adaptive_tx_hybrid_enabled ? "on" : "off",
            (int)_prefs.adaptive_tx_hybrid_start_dbm);
    return true;
  }
  if (memcmp(command, "set adaptive ", 13) == 0) {
    const char* v = &command[13];
    if (strcmp(v, "on") == 0 || strcmp(v, "off") == 0) {
      _prefs.adaptive_tx_enabled = (strcmp(v, "on") == 0) ? 1 : 0;
      savePrefs(); syncAdaptivePrefs();
      sprintf(reply, "> adaptive %s", v);
    } else {
      strcpy(reply, "Error: adaptive must be on or off");
    }
    return true;
  }
  if (memcmp(command, "set adaptive.floor ", 19) == 0) {
    int v = atoi(&command[19]);
    if (v < -9 || v > MAX_LORA_TX_POWER) { strcpy(reply, "Error: floor out of range"); return true; }
    _prefs.adaptive_tx_floor_dbm = (int8_t)v;
    savePrefs(); syncAdaptivePrefs();
    sprintf(reply, "> adaptive.floor %d", v);
    return true;
  }
  if (memcmp(command, "set adaptive.margin ", 20) == 0) {
    int v = atoi(&command[20]);
    if (v < 0 || v > 30) { strcpy(reply, "Error: margin out of range"); return true; }
    _prefs.adaptive_tx_target_margin_db = (int8_t)v;
    savePrefs(); syncAdaptivePrefs();
    sprintf(reply, "> adaptive.margin %d", v);
    return true;
  }
  if (memcmp(command, "set adaptive.hybrid ", 20) == 0) {
    const char* v = &command[20];
    if (strcmp(v, "on") == 0 || strcmp(v, "off") == 0) {
      _prefs.adaptive_tx_hybrid_enabled = (strcmp(v, "on") == 0) ? 1 : 0;
      savePrefs(); syncAdaptivePrefs();
      sprintf(reply, "> adaptive.hybrid %s", v);
    } else {
      strcpy(reply, "Error: adaptive.hybrid must be on or off");
    }
    return true;
  }
  if (memcmp(command, "set adaptive.hybrid_start ", 26) == 0) {
    int v = atoi(&command[26]);
    if (v < -9 || v > MAX_LORA_TX_POWER) { strcpy(reply, "Error: hybrid_start out of range"); return true; }
    _prefs.adaptive_tx_hybrid_start_dbm = (int8_t)v;
    savePrefs(); syncAdaptivePrefs();
    sprintf(reply, "> adaptive.hybrid_start %d", v);
    return true;
  }

  if (strcmp(command, "get notify.channels") == 0) {
    sprintf(reply, "> muted_mask_lo=%lu muted_mask_hi=%lu",
            (unsigned long)_prefs.muted_channel_mask_lo,
            (unsigned long)_prefs.muted_channel_mask_hi);
    return true;
  }
  if (memcmp(command, "set notify.channel ", 19) == 0) {
    int idx = atoi(&command[19]);
    const char* sp = strchr(&command[19], ' ');
    const char* v = sp ? sp + 1 : "";
    if (idx < 0 || idx >= 64 || (strcmp(v, "on") != 0 && strcmp(v, "off") != 0)) {
      strcpy(reply, "Error: usage set notify.channel <0-63> on|off");
    } else {
      _prefs.setChannelMuted(idx, strcmp(v, "off") == 0);
      savePrefs();
      sprintf(reply, "> notify.channel %d %s", idx, v);
    }
    return true;
  }

  if (strcmp(command, "get advert.batt") == 0) {
    sprintf(reply, "> advert.batt %s", _prefs.advert_batt_enabled ? "on" : "off");
    return true;
  }
  if (memcmp(command, "set advert.batt ", 16) == 0) {
    const char* v = &command[16];
    if (strcmp(v, "on") == 0 || strcmp(v, "off") == 0) {
      _prefs.advert_batt_enabled = (strcmp(v, "on") == 0) ? 1 : 0;
      savePrefs();
      sprintf(reply, "> advert.batt %s", v);
    } else {
      strcpy(reply, "Error: advert.batt must be on or off");
    }
    return true;
  }

  if (strcmp(command, "get advert.interval") == 0) {
    sprintf(reply, "> advert.interval %d mins (0=off, zero-hop)",
            (int)_prefs.advert_interval_mins);
    return true;
  }
  if (memcmp(command, "set advert.interval ", 20) == 0) {
    int v = atoi(&command[20]);
    if (v != 0 && (v < 5 || v > 240)) {
      strcpy(reply, "Error: advert.interval must be 0 or 5-240");
    } else {
      _prefs.advert_interval_mins = (uint16_t)v;
      _next_advert_ms = 0;
      savePrefs();
      sprintf(reply, "> advert.interval %d mins", v);
    }
    return true;
  }

#if defined(ESP_PLATFORM) && defined(ENABLE_FIRMWARE_UPDATE)
  // Signed firmware update over WiFi. CLI trigger plus opt-in docked
  // auto-check/auto-apply; never accepted from a mesh/channel message
  // (any channel key holder must not push firmware to crew nodes) and
  // never from the unauthenticated network companion port (a LAN peer
  // must not replace the update trust root or trigger an install).
  // "get update" stays readable from any route.
  if (!cliIsLocal() &&
      (memcmp(command, "set update.", 11) == 0 ||
       strcmp(command, "update check") == 0 ||
       strcmp(command, "update apply") == 0 ||
       strcmp(command, "update apply force") == 0 ||
       strcmp(command, "update rollback") == 0)) {
    strcpy(reply, "Error: update administration is local CLI only");
    return true;
  }
  if (memcmp(command, "set update.url ", 15) == 0) {
    const char* v = &command[15];
    if (strcmp(v, "default") == 0 || strcmp(v, "-") == 0) {
      _prefs.update_url[0] = 0;
      savePrefs();
      strcpy(reply, "> update.url default (github latest)");
    } else {
      StrHelper::strncpy(_prefs.update_url, v, sizeof(_prefs.update_url));
      savePrefs();
      sprintf(reply, "> update.url is now %s", _prefs.update_url);
    }
    return true;
  }
  if (strcmp(command, "get update.url") == 0) {
    char url_buf[160];
    fwupdate_esp32::Config cfg;
    buildUpdateCfg(_prefs, cfg, url_buf, sizeof(url_buf));
    sprintf(reply, "> update.url %s", cfg.manifest_url[0] ? cfg.manifest_url : "(unset)");
    return true;
  }
  if (memcmp(command, "set update.pubkey ", 18) == 0) {
    const char* v = &command[18];
    if (!fwupdate::isHexStr(v, 64)) {
      strcpy(reply, "Error: update.pubkey must be 64 hex chars");
    } else {
      StrHelper::strncpy(_prefs.update_pubkey_hex, v, sizeof(_prefs.update_pubkey_hex));
      savePrefs();
      strcpy(reply, "> update.pubkey updated");
    }
    return true;
  }
  if (memcmp(command, "set update.auto_check ", 22) == 0 ||
      memcmp(command, "set update.auto_apply ", 22) == 0) {
    bool is_check = memcmp(command, "set update.auto_check ", 22) == 0;
    int v = atoi(&command[22]);
    if (v != 0 && v != 1) {
      strcpy(reply, "Error: value must be 0 or 1");
    } else if (is_check) {
      _prefs.update_auto_check = (uint8_t)v;
      savePrefs();
      sprintf(reply, "> update.auto_check %d", v);
    } else {
      _prefs.update_auto_apply = (uint8_t)v;
      savePrefs();
      sprintf(reply, "> update.auto_apply %d", v);
    }
    return true;
  }
  if (strcmp(command, "get update") == 0 || strcmp(command, "update check") == 0 ||
      strcmp(command, "update apply") == 0 || strcmp(command, "update apply force") == 0 ||
      strcmp(command, "update rollback") == 0) {
    char url_buf[160];
    fwupdate_esp32::Config cfg;
    buildUpdateCfg(_prefs, cfg, url_buf, sizeof(url_buf));
    // reply buffer is 160 bytes in the CLI path; updater writes bounded.
    if (strcmp(command, "get update") == 0) {
      fwupdate_esp32::status(cfg, reply, 160);
    } else if (strcmp(command, "update check") == 0) {
      fwupdate_esp32::check(cfg, reply, 160);
    } else if (strcmp(command, "update rollback") == 0) {
      fwupdate_esp32::rollback(reply, 160);
    } else {
      fwupdate_esp32::apply(cfg, strcmp(command, "update apply force") == 0, reply, 160);
    }
    return true;
  }
#endif

  // SOS beacon: config persists, armed state never does. Replies carry
  // channel index only, never the channel name.
  if (strcmp(command, "get sos") == 0) {
    sprintf(reply, "> sos %s sent=%d/%d interval=%dm ch=%d ceiling",
            _sos.armed() ? "armed" : "off", (int)_sos.sent(),
            (int)adaptive_extras::SosBeacon::clampBursts(_prefs.sos_max_bursts),
            (int)adaptive_extras::SosBeacon::clampIntervalMins(_prefs.sos_interval_mins),
            (int)_prefs.quick_channel_idx);
    return true;
  }
  if (memcmp(command, "set sos.interval ", 17) == 0) {
    int v = atoi(&command[17]);
    if (v < adaptive_extras::SosBeacon::kMinIntervalMins ||
        v > adaptive_extras::SosBeacon::kMaxIntervalMins) {
      strcpy(reply, "Error: sos.interval out of range (2-60)");
    } else {
      _prefs.sos_interval_mins = (uint8_t)v;
      savePrefs();
      sprintf(reply, "> sos.interval %d", v);
    }
    return true;
  }
  if (memcmp(command, "set sos.max ", 12) == 0) {
    int v = atoi(&command[12]);
    if (v < adaptive_extras::SosBeacon::kMinBursts ||
        v > adaptive_extras::SosBeacon::kMaxBursts) {
      strcpy(reply, "Error: sos.max out of range (1-72)");
    } else {
      _prefs.sos_max_bursts = (uint8_t)v;
      savePrefs();
      sprintf(reply, "> sos.max %d", v);
    }
    return true;
  }
  if (strcmp(command, "sos arm") == 0) {
    if (armSos()) {
      sprintf(reply, "> sos armed ch=%d interval=%dm max=%d ceiling",
              (int)_prefs.quick_channel_idx,
              (int)adaptive_extras::SosBeacon::clampIntervalMins(_prefs.sos_interval_mins),
              (int)adaptive_extras::SosBeacon::clampBursts(_prefs.sos_max_bursts));
    } else {
      strcpy(reply, "Error: sos needs a private quick channel");
    }
    return true;
  }
  if (strcmp(command, "sos disarm") == 0) {
    _sos.disarm();
    sprintf(reply, "> sos off sent=%d", (int)_sos.sent());
    return true;
  }

  if (_prefs.getGpsPrefs()->handleCommand(command, sensors, reply)) {
    if (_prefs.getGpsPrefs()->isDirty()) { savePrefs(); }
    return true;
  }

  // hook for variant-specific CLI processing
  if (board.handleCommand(command, sender_timestamp, reply)) {
    if (_prefs.isDirty()) { savePrefs(); }
    return true;
  }

  if (strcmp(command, "reboot") == 0) {
    board.reboot(); // doesn't return
    return true;
  }

  if (strcmp(command, "poweroff") == 0 || strcmp(command, "shutdown") == 0) {
    board.powerOff(); // doesn't return
    return true;
  }

  if (memcmp(command, "set name ", 9) == 0) {
    if (AdvertDataParser::isValidName(&command[9])) {
      StrHelper::strncpy(_prefs.node_name, &command[9], sizeof(_prefs.node_name));
      savePrefs();
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error, bad chars");
    }
    return true;
  }
  if (strcmp(command, "get name") == 0) {
    sprintf(reply, "> %s", _prefs.node_name);
    return true;
  }

#ifdef PIN_BUZZER
  if (strcmp(command, "get buzzer") == 0) {
    sprintf(reply, "> %s", _prefs.buzzer_quiet ? "off" : "on");
    return true;
  }
  if (memcmp(command, "set buzzer ", 11) == 0) {
    if (strcmp(&command[11], "on") == 0 || strcmp(&command[11], "off") == 0) {
      _prefs.buzzer_quiet = strcmp(&command[11], "off") == 0;
      savePrefs();
      strcpy(reply, "OK");
    } else {
      strcpy(reply, "Error: state must be on or off");
    }
    return true;
  }
#endif

  if (memcmp(command, "set pin ", 8) == 0) {
    _prefs.ble_pin = atoi(&command[8]);
    savePrefs();
    sprintf(reply, "> pin is now %06d", _prefs.ble_pin);
    return true;
  }
  if (strcmp(command, "set ble.name") == 0) {
    _prefs.ble_name[0] = 0;
    savePrefs();
    sprintf(reply, "> BLE name reset to %s%s (reboot to apply)", BLE_NAME_PREFIX, _prefs.node_name);
    return true;
  }
  if (memcmp(command, "set ble.name ", 13) == 0) {
    if (AdvertDataParser::isValidName(&command[13])) {
      StrHelper::strncpy(_prefs.ble_name, &command[13], sizeof(_prefs.ble_name));
      savePrefs();
      sprintf(reply, "> BLE name is now %s (reboot to apply)", _prefs.ble_name);
    } else {
      strcpy(reply, "Error, bad chars");
    }
    return true;
  }
  if (strcmp(command, "get ble.name") == 0) {
    if (_prefs.ble_name[0]) {
      sprintf(reply, "> %s", _prefs.ble_name);
    } else {
      sprintf(reply, "> %s%s", BLE_NAME_PREFIX, _prefs.node_name);
    }
    return true;
  }

#if defined(ENABLE_WIFI_INTERFACE) || defined(ENABLE_FIRMWARE_UPDATE)
  // Multi-SSID: wifi.ssid/wifi.pwd are slot 1 (unchanged aliases);
  // wifi.ssid2..4 / wifi.pwd2..4 are slots 2-4. Setting an SSID with no
  // value clears that slot; setting a pwd with no value makes it an
  // open network. Passwords are never echoed.
  {
    // Parse "set|get wifi.(ssid|pwd)[2-4][ value]" / "set wifi.clear[2-4]"
    int wifi_slot = -1;
    const char* wifi_value = nullptr;
    bool wifi_is_set = memcmp(command, "set wifi.", 9) == 0;
    bool wifi_is_get = memcmp(command, "get wifi.", 9) == 0;
    const char* wifi_field = nullptr;
    if (wifi_is_set || wifi_is_get) {
      const char* rest = command + 9;
      if (memcmp(rest, "ssid", 4) == 0) { wifi_field = "ssid"; rest += 4; }
      else if (memcmp(rest, "pwd", 3) == 0) { wifi_field = "pwd"; rest += 3; }
      else if (wifi_is_set && memcmp(rest, "clear", 5) == 0) { wifi_field = "clear"; rest += 5; }
      if (wifi_field) {
        if (*rest >= 50 && *rest <= 52) { wifi_slot = *rest - 49; rest++; }  // 2..4 -> slot 1..3
        else wifi_slot = 0;
        if (*rest == 0) wifi_value = "";
        else if (*rest == 32) wifi_value = rest + 1;
        else wifi_field = nullptr;
        if (wifi_is_get && wifi_value && wifi_value[0]) wifi_field = nullptr;
      }
    }
    if (wifi_field && wifi_slot >= 0) {
      char* ssid_buf = _prefs.wifiSlotSsidBuf(wifi_slot);
      char* pwd_buf = _prefs.wifiSlotPwdBuf(wifi_slot);
      const char* suffix = wifi_slot == 0 ? "" : (wifi_slot == 1 ? "2" : (wifi_slot == 2 ? "3" : "4"));
      if (strcmp(wifi_field, "clear") == 0) {
        ssid_buf[0] = 0;
        pwd_buf[0] = 0;
        savePrefs();
        sprintf(reply, "> wifi slot %d cleared", wifi_slot + 1);
      } else if (wifi_is_set && strcmp(wifi_field, "ssid") == 0) {
        StrHelper::strncpy(ssid_buf, wifi_value, 33);
        if (!ssid_buf[0]) pwd_buf[0] = 0;
        savePrefs();
        if (ssid_buf[0]) {
          sprintf(reply, "> wifi.ssid%s is now %s (set wifi.pwd%s too, then set wifi.enabled 1)",
                  suffix, ssid_buf, suffix);
        } else {
          sprintf(reply, "> wifi slot %d cleared", wifi_slot + 1);
        }
      } else if (wifi_is_set && strcmp(wifi_field, "pwd") == 0) {
        StrHelper::strncpy(pwd_buf, wifi_value, 64);
        savePrefs();
        sprintf(reply, "> wifi.pwd%s updated%s", suffix, pwd_buf[0] ? "" : " (open network)");
      } else if (wifi_is_get && strcmp(wifi_field, "ssid") == 0) {
        const char* eff = wifi_slot == 0 ? _prefs.getWifiSSID() : ssid_buf;
        sprintf(reply, "> %s", eff[0] ? eff : "(not set)");
      } else {  // get pwd: never echo, CLI is reachable over unauthenticated TCP
        strcpy(reply, pwd_buf[0] ? "> (set)" : "> (not set)");
      }
      return true;
    }
  }
  if (strcmp(command, "get wifi.networks") == 0) {
    int pos = sprintf(reply, "> %d network(s):", _prefs.wifiNetworkCount());
    for (int i = 0; i < NodePrefs::kWifiSlots; i++) {
      const char* ssid = i == 0 ? _prefs.getWifiSSID() : _prefs.wifiSlotSsid(i);
      if (!ssid[0]) continue;
      // SSID display truncated to 16 chars: four 32-char SSIDs would
      // overflow reply_buf[166] (and the smaller mesh CLI reply).
      // Worst case here is ~136 chars plus the optional CLI prefix.
      pos += sprintf(reply + pos, " [%d] %.16s pwd=%s", i + 1, ssid,
                     _prefs.wifiSlotPwd(i)[0] ? "(set)" : "(open)");
    }
    return true;
  }
  if (memcmp(command, "set wifi.enabled ", 17) == 0) {
    _prefs.wifi_enabled = atoi(&command[17]) ? 1 : 0;
    savePrefs();
    sprintf(reply, "> wifi.enabled is now %d (power-gated: USB host + batt>25%%)", _prefs.wifi_enabled);
    return true;
  }
  if (strcmp(command, "get wifi.enabled") == 0) {
    sprintf(reply, "> %d", _prefs.wifi_enabled);
    return true;
  }
  if (strcmp(command, "get wifi.status") == 0) {
    if (WiFi.status() == WL_CONNECTED) {
      String cur = WiFi.SSID();
      int slot = 0;
      for (int i = 0; i < NodePrefs::kWifiSlots; i++) {
        const char* ssid = i == 0 ? _prefs.getWifiSSID() : _prefs.wifiSlotSsid(i);
        if (ssid[0] && cur == ssid) { slot = i + 1; break; }
      }
      if (slot) sprintf(reply, "> connected ssid=%s slot=%d rssi=%d", cur.c_str(), slot, (int)WiFi.RSSI());
      else sprintf(reply, "> connected ssid=%s rssi=%d", cur.c_str(), (int)WiFi.RSSI());
    } else {
      strcpy(reply, "> disconnected");
    }
    return true;
  }
  if (strcmp(command, "get wifi.ip") == 0) {
    if (WiFi.status() == WL_CONNECTED) {
      sprintf(reply, "> %s", WiFi.localIP().toString().c_str());
    } else {
      strcpy(reply, "> (not connected)");
    }
    return true;
  }
  // Sealed wifi clone provisioning (see helpers/WifiCloneSeal.h). Export
  // seals all saved networks to the target identity pubkey; the host only
  // relays opaque base64 parts. Import opens on-device and applies slots
  // as-is, leaving unlisted target slots untouched.
  // Local interfaces only (USB/BLE/hardware serial/serial rescue):
  // export is a password-read primitive for whoever chooses the target
  // key, so the unauthenticated TCP/Ethernet companion port and
  // mesh-remote CLI are refused by origin, not by sender_timestamp
  // (which a mesh sender controls). Transfer state expires after
  // 5 minutes so a stale export cache or partial import cannot be
  // picked up by a later session.
  auto wifi_clone_local = [this, reply]() -> bool {
    if (cliIsLocal()) return true;
    strcpy(reply, "Error: wifi clone is USB/BLE/serial only");
    return false;
  };
  auto wifi_clone_expired = [this]() -> bool {
    return (long)(millis() - _wifi_clone_deadline_ms) > 0;
  };
  auto parse_part_num = [](const char* s, const char** end) -> int {
    if (*s < '0' || *s > '9') return -1;
    int v = 0, n = 0;
    while (*s >= '0' && *s <= '9' && n < 3) { v = v * 10 + (*s - '0'); s++; n++; }
    if (*s >= '0' && *s <= '9') return -1;  // too many digits
    *end = s;
    return v;
  };
  if (strcmp(command, "get wifi.clone_pubkey") == 0) {
    if (!wifi_clone_local()) return true;
    strcpy(reply, "> ");
    mesh::Utils::toHex(reply + 2, self_id.pub_key, PUB_KEY_SIZE);
    return true;
  }
  if (memcmp(command, "get wifi.export ", 16) == 0) {
    if (!wifi_clone_local()) return true;
    const char* hex = command + 16;
    uint8_t target_pub[PUB_KEY_SIZE];
    bool hex_ok = strlen(hex) == PUB_KEY_SIZE * 2;
    if (hex_ok) {
      // fromHex maps non-hex chars to 0, so validate explicitly: a
      // typo must not silently seal to a different (possibly
      // small-order, anyone-can-open) key.
      for (int i = 0; i < PUB_KEY_SIZE * 2; i++)
        if (!mesh::Utils::isHexChar(hex[i])) hex_ok = false;
    }
    if (!hex_ok ||
        !mesh::Utils::fromHex(target_pub, PUB_KEY_SIZE, hex) ||
        memcmp(target_pub, self_id.pub_key, PUB_KEY_SIZE) == 0) {
      strcpy(reply, "Error: expected target clone_pubkey (64 hex, not own)");
      return true;
    }
    // Static, not stack: payload+blob are ~900 bytes together and the CLI
    // runs on a bounded task stack. Wiped after use (holds passwords).
    static wifi_clone::Payload payload;
    static uint8_t blob[wifi_clone::kMaxBlob];
    payload = wifi_clone::Payload();
    payload.wifi_enabled = _prefs.wifi_enabled;
    for (int i = 0; i < NodePrefs::kWifiSlots; i++) {
      // Saved slots only: getWifiSSID() falls back to the build-time
      // WIFI_SSID placeholder, which paired with the saved slot-1
      // password would export a bogus open network over the target.
      const char* ssid = _prefs.wifiSlotSsid(i);
      if (!ssid[0]) continue;
      wifi_clone::Network& net = payload.nets[payload.count++];
      net.slot = i;
      StrHelper::strncpy(net.ssid, ssid, sizeof(net.ssid));
      StrHelper::strncpy(net.pwd, _prefs.wifiSlotPwd(i), sizeof(net.pwd));
    }
    if (payload.count == 0) {
      wifi_clone::wipe(&payload, sizeof(payload));
      strcpy(reply, "Error: no saved wifi networks to export");
      return true;
    }
    uint8_t shared[PUB_KEY_SIZE];
    self_id.calcSharedSecret(shared, target_pub);
    if (wifi_clone::isZeroSecret(shared)) {
      // Small-order target key: shared secret is known to everyone.
      wifi_clone::wipe(shared, sizeof(shared));
      wifi_clone::wipe(&payload, sizeof(payload));
      strcpy(reply, "Error: invalid target clone_pubkey");
      return true;
    }
    uint8_t salt[wifi_clone::kSaltLen];
#if defined(ESP_PLATFORM)
    esp_fill_random(salt, sizeof(salt));
#else
    getRNG()->random(salt, sizeof(salt));
#endif
    // Salt uniqueness must not rest on RNG quality alone (ESP32 RNG is
    // pseudo-random with RF off): mix in a persistent export counter.
    _prefs.wifi_clone_ctr++;
    wifi_clone::mixCounterIntoSalt(salt, _prefs.wifi_clone_ctr);
    savePrefs();  // persist counter; RNG remains the primary source
    int networks = payload.count;
    int blob_len = wifi_clone::seal(shared, self_id.pub_key, target_pub, salt,
                                    payload, blob, sizeof(blob));
    wifi_clone::wipe(shared, sizeof(shared));
    wifi_clone::wipe(&payload, sizeof(payload));
    if (blob_len <= 0) {
      wifi_clone::wipe(blob, sizeof(blob));
      strcpy(reply, "Error: wifi export seal failed");
      return true;
    }
    _wifi_clone_b64_len = wifi_clone::b64Encode(
        blob, blob_len, _wifi_clone_b64, sizeof(_wifi_clone_b64));
    wifi_clone::wipe(blob, sizeof(blob));
    _wifi_clone_import_parts = 0;  // export supersedes any partial import
    _wifi_clone_import_len = 0;
    _wifi_clone_deadline_ms = millis() + 5UL * 60UL * 1000UL;
    int parts = (_wifi_clone_b64_len + wifi_clone::kChunkB64 - 1) /
                wifi_clone::kChunkB64;
    sprintf(reply, "> wifi.export parts=%d bytes=%d networks=%d enabled=%d",
            parts, blob_len, networks, _prefs.wifi_enabled);
    return true;
  }
  if (memcmp(command, "get wifi.export.part ", 21) == 0) {
    if (!wifi_clone_local()) return true;
    const char* num_end = nullptr;
    int part = parse_part_num(command + 21, &num_end);
    if (part < 0 || *num_end != 0) part = 0;
    int parts = (_wifi_clone_b64_len + wifi_clone::kChunkB64 - 1) /
                wifi_clone::kChunkB64;
    if (_wifi_clone_b64_len == 0 || wifi_clone_expired() ||
        part < 1 || part > parts) {
      if (wifi_clone_expired()) {
        _wifi_clone_b64_len = 0;
        wifi_clone::wipe(_wifi_clone_b64, sizeof(_wifi_clone_b64));
      }
      strcpy(reply, "Error: no wifi export cached (run get wifi.export first)");
      return true;
    }
    int off = (part - 1) * wifi_clone::kChunkB64;
    int chunk = _wifi_clone_b64_len - off;
    if (chunk > wifi_clone::kChunkB64) chunk = wifi_clone::kChunkB64;
    int pos = sprintf(reply, "> %d/%d ", part, parts);
    memcpy(reply + pos, _wifi_clone_b64 + off, chunk);
    reply[pos + chunk] = 0;
    return true;
  }
  if (strcmp(command, "set wifi.import.reset") == 0) {
    if (!wifi_clone_local()) return true;
    _wifi_clone_import_parts = 0;
    _wifi_clone_import_len = 0;
    _wifi_clone_import_next = 0;
    wifi_clone::wipe(_wifi_clone_b64, sizeof(_wifi_clone_b64));
    _wifi_clone_b64_len = 0;
    strcpy(reply, "> wifi.import reset");
    return true;
  }
  if (memcmp(command, "set wifi.import ", 16) == 0) {
    if (!wifi_clone_local()) return true;
    // "set wifi.import <part>/<parts> <base64 chunk>", parts in order.
    const char* arg = command + 16;
    const char* slash = nullptr;
    int part = parse_part_num(arg, &slash);
    const char* space = nullptr;
    int parts = (part >= 0 && slash && *slash == '/')
                    ? parse_part_num(slash + 1, &space)
                    : -1;
    if (!space || *space != ' ' || part < 1 || parts < 1 ||
        parts > wifi_clone::kMaxParts || part > parts) {
      strcpy(reply, "Error: expected set wifi.import <part>/<parts> <chunk>");
      return true;
    }
    const char* chunk = space + 1;
    int chunk_len = strlen(chunk);
    if (part == 1) {  // (re)start accumulation
      _wifi_clone_import_parts = parts;
      _wifi_clone_import_len = 0;
      _wifi_clone_import_next = 1;
    }
    if (parts != _wifi_clone_import_parts || part != _wifi_clone_import_next ||
        (part > 1 && wifi_clone_expired()) ||
        chunk_len < 1 || chunk_len > wifi_clone::kChunkB64 ||
        _wifi_clone_import_len + chunk_len > wifi_clone::kMaxB64) {
      _wifi_clone_import_parts = 0;
      _wifi_clone_import_len = 0;
      wifi_clone::wipe(_wifi_clone_b64, sizeof(_wifi_clone_b64));
      strcpy(reply, "Error: wifi.import part out of order (restart at 1)");
      return true;
    }
    memcpy(_wifi_clone_b64 + _wifi_clone_import_len, chunk, chunk_len);
    _wifi_clone_import_len += chunk_len;
    _wifi_clone_b64[_wifi_clone_import_len] = 0;
    _wifi_clone_b64_len = 0;  // import buffer reuse kills export cache
    _wifi_clone_import_next++;
    _wifi_clone_deadline_ms = millis() + 5UL * 60UL * 1000UL;
    if (part < parts) {
      sprintf(reply, "> wifi.import part %d/%d ok", part, parts);
      return true;
    }
    _wifi_clone_import_parts = 0;
    static uint8_t blob[wifi_clone::kMaxBlob];
    static wifi_clone::Payload payload;
    int blob_len = wifi_clone::b64Decode(_wifi_clone_b64, _wifi_clone_import_len,
                                         blob, sizeof(blob));
    _wifi_clone_import_len = 0;
    wifi_clone::wipe(_wifi_clone_b64, sizeof(_wifi_clone_b64));
    if (blob_len < wifi_clone::kHeaderLen + wifi_clone::kTagLen + 3) {
      wifi_clone::wipe(blob, sizeof(blob));
      strcpy(reply, "Error: wifi.import bad base64");
      return true;
    }
    char hash_hex[33];
    wifi_clone::blobHashHex(blob, blob_len, hash_hex);
    if (wifi_clone::fingerprintSeen(_prefs.wifi_clone_last, hash_hex)) {
      wifi_clone::wipe(blob, sizeof(blob));
      strcpy(reply, "Error: wifi.import replay of a recent blob (re-export for a fresh one)");
      return true;
    }
    // Source pubkey rides in the blob header (bytes 4..35). ECDH against
    // it derives the key; it does not prove the blob came from the
    // intended source (anyone can seal to this device), so the reply
    // carries the source fingerprint for the operator to compare.
    uint8_t shared[PUB_KEY_SIZE];
    uint8_t src_pub[PUB_KEY_SIZE];
    self_id.calcSharedSecret(shared, blob + 4);
    bool ok = wifi_clone::open(shared, self_id.pub_key, blob, blob_len,
                               payload, src_pub);
    wifi_clone::wipe(shared, sizeof(shared));
    wifi_clone::wipe(blob, sizeof(blob));
    if (!ok) {
      wifi_clone::wipe(&payload, sizeof(payload));
      strcpy(reply, "Error: wifi.import open failed (wrong target or tampered)");
      return true;
    }
    char slots[16] = {0};
    int spos = 0;
    for (int i = 0; i < payload.count; i++) {
      const wifi_clone::Network& net = payload.nets[i];
      StrHelper::strncpy(_prefs.wifiSlotSsidBuf(net.slot), net.ssid, 33);
      StrHelper::strncpy(_prefs.wifiSlotPwdBuf(net.slot), net.pwd, 64);
      spos += sprintf(slots + spos, "%s%d", i ? "," : "", net.slot + 1);
    }
    _prefs.wifi_enabled = payload.wifi_enabled;
    wifi_clone::fingerprintRemember(_prefs.wifi_clone_last,
                                    sizeof(_prefs.wifi_clone_last), hash_hex);
    bool saved = savePrefsChecked();
    char src_hex[9];
    mesh::Utils::toHex(src_hex, src_pub, 4);
    src_hex[8] = 0;
    if (saved) {
      sprintf(reply, "> wifi.import ok networks=%d slots=%s enabled=%d src=%s",
              payload.count, slots, _prefs.wifi_enabled, src_hex);
    } else {
      // Applied in RAM but not persisted: say so instead of ok, or the
      // networks (and replay fingerprint) silently vanish on reboot.
      sprintf(reply,
              "Error: wifi.import applied but prefs save failed slots=%s src=%s",
              slots, src_hex);
    }
    wifi_clone::wipe(&payload, sizeof(payload));
    return true;
  }
#endif

  if (strcmp(command, "board") == 0) {
    strcpy(reply, board.getManufacturerName());
    return true;
  }

  if (strcmp(command, "ver") == 0) {
    sprintf(reply, "%s (Build: %s)", FIRMWARE_VERSION, FIRMWARE_BUILD_DATE);
    return true;
  }

  if (memcmp(command, "set adc.multiplier ", 19) == 0) {   // same as CommonCLI
    float mult = atof(&command[19]);
    if (mult < 0.0f || mult > 10.0f) {
      strcpy(reply, "Error, must be from 0 to 10");
    } else if (board.setAdcMultiplier(mult)) {
      _prefs.adc_multiplier = mult;
      savePrefs();
      if (mult == 0.0f) {
        strcpy(reply, "OK - using default board multiplier");
      } else {
        sprintf(reply, "OK - multiplier set to %.3f", mult);
      }
    } else {
      strcpy(reply, "Error: unsupported");
    }
    return true;
  }
  if (strcmp(command, "get adc.multiplier") == 0) {
    float mult = board.getAdcMultiplier();
    if (mult == 0.0f) {
      strcpy(reply, "Error: unsupported");
    } else {
      sprintf(reply, "> %.3f", mult);
    }
    return true;
  }

  if (strcmp(command, "get tz.offset") == 0) {
    float q = _prefs.tz_offset * 4;
    sprintf(reply, (q == (int)q && ((int)q & 1)) ? "> %.2f" : "> %.1f", _prefs.tz_offset);
    return true;
  }
  if (memcmp(command, "set tz.offset ", 14) == 0) {
    float tz = atof(&command[14]);
    if (tz < -12 || tz > 14) {
      strcpy(reply, "Error, must be from -12 to +14");
    } else {
      _prefs.tz_offset = tz;
      savePrefs();
      strcpy(reply, "OK");
    }
    return true;
  }
#ifdef DISPLAY_CLASS
  if (memcmp(command, "set ui.show_clock", 17) == 0) {
    _prefs.ui_show_clock = atoi(&command[17]) ? 1 : 0;
    savePrefs();
    sprintf(reply, "> now %d", _prefs.ui_show_clock);
    return true;
  }
  if (memcmp(command, "set ui.auto_off_delay", 21) == 0) {
    _prefs.ui_auto_off_delay = atoi(&command[21]);
    savePrefs();
    sprintf(reply, "> now %d seconds", _prefs.ui_auto_off_delay);
    return true;
  }
  if (memcmp(command, "set display.plugged_on", 22) == 0 ||
      memcmp(command, "set ui.plugged_on", 17) == 0) {
    const char* v = strrchr(command, ' ');
    _prefs.ui_plugged_on = (v && atoi(v + 1)) ? 1 : 0;
    savePrefs();
    sprintf(reply, "> now %d", _prefs.ui_plugged_on);
    return true;
  }
  if (memcmp(command, "set boot.name", 13) == 0) {
    const char* v = command[13] == ' ' ? command + 14 : "";
    StrHelper::strzcpy(_prefs.ui_boot_name, v, sizeof(_prefs.ui_boot_name));
    savePrefs();
    sprintf(reply, "> boot.name %s", _prefs.ui_boot_name[0] ? _prefs.ui_boot_name : "(generic)");
    return true;
  }
  if (memcmp(command, "set boot.taglines", 17) == 0) {
    const char* v = command[17] == ' ' ? command + 18 : "";
    StrHelper::strzcpy(_prefs.ui_boot_taglines, v, sizeof(_prefs.ui_boot_taglines));
    savePrefs();
    strcpy(reply, "OK");
    return true;
  }
  if (memcmp(command, "set ui.backlight_delay", 22) == 0) {
    _prefs.ui_backlight_delay = atoi(&command[22]);
    savePrefs();
    if (_prefs.ui_backlight_delay >= 0)    
      sprintf(reply, "> now %d seconds", _prefs.ui_backlight_delay);
    else if (_prefs.ui_backlight_delay == -1)
      sprintf(reply, "> now always on (-1)");
    else
      sprintf(reply, "> now disabled (<-1)");
    return true;
  }
  if (memcmp(command, "set ui.backlight_on_keys", 24) == 0) {
    _prefs.ui_backlight_on_keys = atoi(&command[24]);
    savePrefs();
    sprintf(reply, "> now %d", _prefs.ui_backlight_on_keys);
    return true;
  }
  if (memcmp(command, "set ui.backlight_on_msgs", 24) == 0) {
    _prefs.ui_backlight_on_msgs = atoi(&command[24]);
    savePrefs();
    sprintf(reply, "> now %d", _prefs.ui_backlight_on_msgs);
    return true;
  }
  if (memcmp(command, "set ui.auto_off_blank", 21) == 0) {
    _prefs.ui_auto_off_blank = atoi(&command[21]);
    savePrefs();
    sprintf(reply, "> now %d", _prefs.ui_auto_off_blank);
    return true;
  }
  if (memcmp(command, "set ui.auto_off_keep_msgs", 25) == 0) {
    _prefs.ui_auto_off_keep_msgs = atoi(&command[25]);
    savePrefs();
    sprintf(reply, "> now %d", _prefs.ui_auto_off_keep_msgs);
    return true;
  }
  if (memcmp(command, "set ui.max_partial", 18) == 0) {
    _prefs.ui_max_partial = atoi(&command[18]);
    savePrefs();
    sprintf(reply, "> now %d (applied at next screen wakeup)", _prefs.ui_max_partial);
    return true;
  }
  if (memcmp(command, "set ui.nd_name", 14) == 0) {
    _prefs.ui_nd_name = atoi(&command[14]);
    savePrefs();
    sprintf(reply, "> ui.nd_name is now %d", _prefs.ui_nd_name);
    return true;
  }
  if (memcmp(command, "set ui.gps_action", 17) == 0) {
    const char* v = &command[17];
    while (*v == ' ') v++;
    _prefs.ui_gps_action = (memcmp(v, "once", 4) == 0 || memcmp(v, "trigger", 7) == 0 || *v == '1') ? 1 : 0;   // anything else: toggle
    savePrefs();
    sprintf(reply, "> now %s", _prefs.ui_gps_action ? "once" : "toggle");
    return true;
  }
  if (memcmp(command, "get ui.gps_action", 17) == 0) {
    sprintf(reply, "> %s", _prefs.ui_gps_action ? "once" : "toggle");
    return true;
  }
  if (memcmp(command, "get ui.show_clock", 17) == 0) {
    sprintf(reply, "> %d", _prefs.ui_show_clock);
    return true;
  }
  if (memcmp(command, "get ui.auto_off_delay", 21) == 0) {
    sprintf(reply, "> %d seconds", _prefs.ui_auto_off_delay);
    return true;
  }
  if (strcmp(command, "get display.plugged_on") == 0 ||
      strcmp(command, "get ui.plugged_on") == 0) {
    sprintf(reply, "> %d", _prefs.ui_plugged_on);
    return true;
  }
  if (strcmp(command, "get boot.name") == 0) {
    sprintf(reply, "> %s", _prefs.ui_boot_name[0] ? _prefs.ui_boot_name : "(generic)");
    return true;
  }
  if (strcmp(command, "get boot.taglines") == 0) {
    sprintf(reply, "> %s", _prefs.ui_boot_taglines);
    return true;
  }
  if (memcmp(command, "get ui.backlight_delay", 22) == 0) {
    if (_prefs.ui_backlight_delay >= 0)    
      sprintf(reply, "> %d seconds", _prefs.ui_backlight_delay);
    else if (_prefs.ui_backlight_delay == -1)
      sprintf(reply, "> always on (-1)");
    else
      sprintf(reply, "> disabled (<-1)");
    return true;
  }
  if (memcmp(command, "get ui.backlight_on_keys", 24) == 0) {
    sprintf(reply, "> %d", _prefs.ui_backlight_on_keys);
    return true;
  }
  if (memcmp(command, "get ui.backlight_on_msgs", 24) == 0) {
    sprintf(reply, "> %d", _prefs.ui_backlight_on_msgs);
    return true;
  }
  if (memcmp(command, "get ui.auto_off_blank", 21) == 0) {
    sprintf(reply, "> %d", _prefs.ui_auto_off_blank);
    return true;
  }
  if (memcmp(command, "get ui.auto_off_keep_msgs", 25) == 0) {
    sprintf(reply, "> %d", _prefs.ui_auto_off_keep_msgs);
    return true;
  }
  if (memcmp(command, "get ui.max_partial", 18) == 0) {
    sprintf(reply, "> %d", _prefs.ui_max_partial);
    return true;
  }
  if (memcmp(command, "get ui.nd_name", 14) == 0) {
    sprintf(reply, "> %d", _prefs.ui_nd_name);
    return true;
  }
#endif

  return false;  // not handled
}

void MyMesh::checkCLIRescueCmd() {
  int len = strlen(cli_command);
  // `cli_command` must stay NUL-terminated within its bounds. If it ever isn't,
  // strlen() above can return >= sizeof(cli_command) and the loop below would
  // then index past the buffer, so clamp defensively.
  if (len >= (int)sizeof(cli_command)) {
    cli_command[0] = 0;
    len = 0;
  }
  while (Serial.available() && len < sizeof(cli_command)-1) {
    char c = Serial.read();
    if (c != '\n') {
      cli_command[len++] = c;
      cli_command[len] = 0;
    }
    Serial.print(c);  // echo
  }
  if (len == sizeof(cli_command)-1) {  // buffer full: treat as a completed line
    cli_command[sizeof(cli_command)-2] = '\r';  // place end-of-line marker inside the buffer
    cli_command[sizeof(cli_command)-1] = 0;     // keep the buffer NUL-terminated
  }

  if (len > 0 && cli_command[len - 1] == '\r') {  // received complete line
    cli_command[len - 1] = 0;  // replace newline with C string null terminator

    reply_buf[0] = 0;
    _cli_origin = CliOrigin::Local;  // serial rescue console is physical access
    bool cli_handled = handleCommand(cli_command, 0, reply_buf);
    _cli_origin = CliOrigin::Remote;
    if (cli_handled) {
      // command was handled, print reply output
      Serial.print("  "); Serial.print(reply_buf); Serial.println();
    } else if (strcmp(cli_command, "rebuild") == 0) {
      bool success = _store->formatFileSystem();
      if (success) {
        _store->saveMainIdentity(self_id);
        savePrefs();
        saveContacts();
        saveChannels();
        Serial.println("  > erase and rebuild done");
      } else {
        Serial.println("  Error: erase failed");
      }
    } else if (strcmp(cli_command, "erase") == 0) {
      bool success = _store->formatFileSystem();
      if (success) {
        Serial.println("  > erase done");
      } else {
        Serial.println("  Error: erase failed");
      }
    } else if (memcmp(cli_command, "ls", 2) == 0) {

      // get path from command e.g: "ls /adafruit"
      const char *path = &cli_command[3];

      bool is_fs2 = false;
      if (memcmp(path, "UserData/", 9) == 0) {
        path += 8; // skip "UserData"
      } else if (memcmp(path, "ExtraFS/", 8) == 0) {
        path += 7; // skip "ExtraFS"
        is_fs2 = true;
      }
      Serial.printf("Listing files in %s\n", path);

      // log each file and directory
      File root = _store->openRead(path);
      if (is_fs2 == false) {
        if (root) {
          File file = root.openNextFile();
          while (file) {
            if (file.isDirectory()) {
              Serial.printf("[dir]  UserData%s/%s\n", path, file.name());
            } else {
              Serial.printf("[file] UserData%s/%s (%d bytes)\n", path, file.name(), file.size());
            }
            // move to next file
            file = root.openNextFile();
          }
          root.close();
        }
      }

      if (is_fs2 == true || strlen(path) == 0 || strcmp(path, "/") == 0) {
        if (_store->getSecondaryFS() != nullptr) {
          File root2 = _store->openRead(_store->getSecondaryFS(), path);
          File file = root2.openNextFile();
          while (file) {
            if (file.isDirectory()) {
              Serial.printf("[dir]  ExtraFS%s/%s\n", path, file.name());
            } else {
              Serial.printf("[file] ExtraFS%s/%s (%d bytes)\n", path, file.name(), file.size());
            }
            // move to next file
            file = root2.openNextFile();
          }
          root2.close();
        }
      }
    } else if (memcmp(cli_command, "cat", 3) == 0) {

      // get path from command e.g: "cat /contacts3"
      const char *path = &cli_command[4];

      bool is_fs2 = false;
      if (memcmp(path, "UserData/", 9) == 0) {
        path += 8; // skip "UserData"
      } else if (memcmp(path, "ExtraFS/", 8) == 0) {
        path += 7; // skip "ExtraFS"
        is_fs2 = true;
      } else {
        Serial.println("Invalid path provided, must start with UserData/ or ExtraFS/");
        cli_command[0] = 0;
        return;
      }

      // log file content as hex
      File file = _store->openRead(path);
      if (is_fs2 == true) {
        file = _store->openRead(_store->getSecondaryFS(), path);
      }
      if(file){

        // get file content
        int file_size = file.available();
        uint8_t buffer[file_size];
        file.read(buffer, file_size);

        // print hex
        mesh::Utils::printHex(Serial, buffer, file_size);
        Serial.print("\n");

        file.close();

      }

    } else if (memcmp(cli_command, "rm ", 3) == 0) {
      // get path from command e.g: "rm /adv_blobs"
      const char *path = &cli_command[3];
      MESH_DEBUG_PRINTLN("Removing file: %s", path);
      // ensure path is not empty, or root dir
      if(!path || strlen(path) == 0 || strcmp(path, "/") == 0){
        Serial.println("Invalid path provided");
      } else {
      bool is_fs2 = false;
      if (memcmp(path, "UserData/", 9) == 0) {
        path += 8; // skip "UserData"
      } else if (memcmp(path, "ExtraFS/", 8) == 0) {
        path += 7; // skip "ExtraFS"
        is_fs2 = true;
      }

        // remove file
        bool removed;
        if (is_fs2) {
          MESH_DEBUG_PRINTLN("Removing file from ExtraFS: %s", path);
          removed = _store->removeFile(_store->getSecondaryFS(), path);
        } else {
          MESH_DEBUG_PRINTLN("Removing file from UserData: %s", path);
          removed = _store->removeFile(path);
        }
        if(removed){
          Serial.println("File removed");
        } else {
          Serial.println("Failed to remove file");
        }

      }

    } else if (strcmp(cli_command, "reboot") == 0) {
      board.reboot();  // doesn't return
    } else {
      Serial.println("  Error: unknown command");
    }

    cli_command[0] = 0;  // reset command buffer
  }
}

void MyMesh::checkSerialInterface() {
  size_t len = _serial->checkRecvFrame(cmd_frame);
  if (len > 0) {
    handleCmdFrame(len);
  } else if (_iter_started              // check if our ContactsIterator is 'running'
             && !_serial->isWriteBusy() // don't spam the Serial Interface too quickly!
  ) {
    ContactInfo contact;
    if (_iter.hasNext(this, contact)) {
      if (contact.lastmod > _iter_filter_since) { // apply the 'since' filter
        writeContactRespFrame(RESP_CODE_CONTACT, contact);
        if (contact.lastmod > _most_recent_lastmod) {
          _most_recent_lastmod = contact.lastmod; // save for the RESP_CODE_END_OF_CONTACTS frame
        }
      }
    } else { // EOF
      out_frame[0] = RESP_CODE_END_OF_CONTACTS;
      memcpy(&out_frame[1], &_most_recent_lastmod,
             4); // include the most recent lastmod, so app can update their 'since'
      _serial->writeFrame(out_frame, 5);
      _iter_started = false;
    }
  //} else if (!_serial->isWriteBusy()) {
  //  checkConnections();    // TODO - deprecate the 'Connections' stuff
  }
}


void MyMesh::maybeAutoUpdateCheck() {
#if defined(ESP_PLATFORM) && defined(ENABLE_FIRMWARE_UPDATE) && defined(ENABLE_WIFI_INTERFACE)
  // Docked auto-check: fires on WiFi-connect transition (power gate up
  // on BLE builds, boot WiFi on WiFi builds) and every 6 h while WiFi
  // stays up. Background task; flags availability in get update, and
  // applies only when update.auto_apply is enabled.
  bool connected = WiFi.status() == WL_CONNECTED;
  unsigned long now = millis();
  bool due = connected && (!_update_wifi_was_connected ||
             _update_last_check_ms == 0 ||
             now - _update_last_check_ms > 6UL * 60UL * 60UL * 1000UL);
  _update_wifi_was_connected = connected;
  if (!due || !_prefs.update_auto_check || !_prefs.update_pubkey_hex[0]) return;
  if (fwupdate_esp32::busy()) return;
  _update_last_check_ms = now;
  char url_buf[160];
  fwupdate_esp32::Config cfg;
  buildUpdateCfg(_prefs, cfg, url_buf, sizeof(url_buf));
  fwupdate_esp32::spawnAutoCheck(cfg);
#endif
}

void MyMesh::loop() {
  BaseChatMesh::loop();

#if defined(ESP_PLATFORM) && defined(ENABLE_FIRMWARE_UPDATE)
  // Rollback safety: a freshly updated image stays pending-verify
  // until it has run the mesh loop healthily for 60 s. A crash-looping
  // image never reaches this and the bootloader rolls back to the
  // previous slot on reset (CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE).
  if (!_image_marked_valid) {
    unsigned long now_ms = millis();
    if (_loop_start_ms == 0) _loop_start_ms = now_ms;
    if (now_ms - _loop_start_ms > 60000UL) {
      fwupdate_esp32::markRunningImageValid();
      _image_marked_valid = true;
    }
  }
#endif

  for (auto& slot : _pending_echo) {
    if (slot.active && millisHasNowPassed(slot.deadline_ms)) {
      slot.active = false;
      _adaptive.onLoss(_ms->getMillis());
      // Hybrid mode: resend the same flood packet hotter until a repeat
      // is heard or the ceiling attempt also misses. Quick state stays
      // "waiting" across resends; only a final miss reports no repeat.
      if (!resendHybridEcho(slot)) {
        if (slot.is_quick && _quick_echo_state == 1) {
          _quick_echo_state = 3;
          _quick_echo_expiry_ms = futureMillis(30000);
        }
      }
    }
  }

  // Heard/no-repeat is feedback for the last canned send, not a
  // permanent status: clear it so the Quick page stops claiming it.
  if ((_quick_echo_state == 2 || _quick_echo_state == 3) &&
      _quick_echo_expiry_ms && millisHasNowPassed(_quick_echo_expiry_ms)) {
    _quick_echo_state = 0;
    _quick_echo_expiry_ms = 0;
  }

  if (_sos.due(_ms->getMillis())) {
    sendSosBeacon();
  }

  // Opt-in advert heartbeat: zero-hop only (never flood), so a docked or
  // carried node is discoverable nearby without spamming repeaters.
  if (_prefs.advert_interval_mins > 0) {
    unsigned long now = _ms->getMillis();
    if (_next_advert_ms == 0) {
      _next_advert_ms = now + (unsigned long)_prefs.advert_interval_mins * 60000UL;
    } else if (millisHasNowPassed(_next_advert_ms)) {
      _next_advert_ms = now + (unsigned long)_prefs.advert_interval_mins * 60000UL;
      mesh::Packet* pkt = (_prefs.advert_loc_policy == ADVERT_LOC_NONE)
          ? createSelfAdvert(_prefs.node_name)
          : createSelfAdvert(_prefs.node_name, sensors.node_lat, sensors.node_lon);
      if (pkt) sendZeroHop(pkt);
    }
  } else {
    _next_advert_ms = 0;
  }

  if (_cli_rescue) {
    checkCLIRescueCmd();
  } else {
    checkSerialInterface();
#if defined(ENABLE_WIFI_INTERFACE) && defined(RP2040_PLATFORM) && !defined(ENABLE_USB_INTERFACE)
    // RP2040 WiFi builds are headless and have no way into the rescue CLI (that needs a
    // display + long-press), so serve config commands on the otherwise unused USB serial
    checkCLIRescueCmd();
#endif
  }

  // is there are pending dirty contacts write needed?
  if (dirty_contacts_expiry && millisHasNowPassed(dirty_contacts_expiry)) {
    saveContacts();
    dirty_contacts_expiry = 0;
  }
}

// To check if there is pending work
bool MyMesh::hasPendingWork() const {
  return _mgr->getOutboundTotal() > 0 || dirty_contacts_expiry != 0;
}
