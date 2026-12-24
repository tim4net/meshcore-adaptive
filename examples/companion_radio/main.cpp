#include <Arduino.h>   // needed for PlatformIO
#include <Mesh.h>
#include "MyMesh.h"

#if defined(ENABLE_WIFI_INTERFACE) && defined(ENABLE_ESP_MDNS)
#define HAS_ESP_MDNS
#include <ESPmDNS.h>
#endif

// Believe it or not, this std C function is busted on some platforms!
static uint32_t _atoi(const char* sp) {
  uint32_t n = 0;
  while (*sp && *sp >= '0' && *sp <= '9') {
    n *= 10;
    n += (*sp++ - '0');
  }
  return n;
}

// interface manager
#include <helpers/MultiSerialInterface.h>
MultiSerialInterface interface_manager;

// include bluetooth interface
#if defined(BLE_PIN_CODE)
  #ifdef ESP32
    // include esp32 bluetooth interface
    #include <helpers/esp32/SerialBLEInterface.h>
    SerialBLEInterface bluetooth_interface;
  #elif defined(NRF52_PLATFORM)
    // include nrf52 bluetooth interface
    #include <helpers/nrf52/SerialBLEInterface.h>
    SerialBLEInterface bluetooth_interface;
  #elif defined(RP2040_PLATFORM)
    // include rp2040 (Pico W / CYW43) bluetooth interface
    #include <helpers/rp2040/SerialBLEInterface.h>
    SerialBLEInterface bluetooth_interface;
  #else
    #error "SerialBLEInterface is not defined for this platform"
  #endif
#endif

// include wifi interface
#ifdef ENABLE_WIFI_INTERFACE
  #ifndef WIFI_SSID
    #define WIFI_SSID ""
  #endif
  #ifndef WIFI_PWD
    #define WIFI_PWD ""
  #endif
  #ifndef TCP_PORT
    #define TCP_PORT 5000
  #endif
  #ifndef WIFI_RETRY_INTERVAL
    #if defined(RP2040_PLATFORM)
      #define WIFI_RETRY_INTERVAL 30000   // each attempt blocks loop(), so retry less often
    #else
      #define WIFI_RETRY_INTERVAL 10000   // millis between reconnect attempts
    #endif
  #endif
  #ifndef WIFI_RETRY_TIMEOUT
    #define WIFI_RETRY_TIMEOUT 5000     // RP2040: cap on how long one join may block loop()
  #endif
  #if defined(ESP32) || defined(RP2040_PLATFORM)
    #include <helpers/wifi/SerialWifiInterface.h>
    SerialWifiInterface wifi_interface;
  #else
    #error "SerialWifiInterface is not defined for this platform"
  #endif
#endif

// include usb interface
#if defined(ENABLE_USB_INTERFACE)
  #include <helpers/ArduinoSerialInterface.h>
  ArduinoSerialInterface usb_serial_interface;
#endif

// include ethernet interface
#if defined(ETHERNET_ENABLED)
  #include <helpers/ethernet/EthernetInterface.h>
  ETHERNET_CLASS ethernet_interface;
#endif

// include hardware serial interface
#if defined(SERIAL_RX)
  #include <helpers/ArduinoSerialInterface.h>
  ArduinoSerialInterface hardware_serial_interface;
  HardwareSerial companion_serial(1);
#endif

// platform file system
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  #include <InternalFileSystem.h>
  #if defined(QSPIFLASH)
    #include <CustomLFS_QSPIFlash.h>
    DataStore store(InternalFS, QSPIFlash, rtc_clock);
  #else
    #if defined(EXTRAFS)
      #include <CustomLFS.h>
      CustomLFS ExtraFS(0xD4000, 0x19000, 128);
      DataStore store(InternalFS, ExtraFS, rtc_clock);
    #else
      DataStore store(InternalFS, rtc_clock);
    #endif
  #endif
#elif defined(RP2040_PLATFORM)
  #include <LittleFS.h>
  DataStore store(LittleFS, rtc_clock);
#elif defined(ESP32)
  #include <SPIFFS.h>
  DataStore store(SPIFFS, rtc_clock);
#endif

/* GLOBAL OBJECTS */
StdRNG fast_rng;
SimpleMeshTables tables;
MyMesh the_mesh(radio_driver, fast_rng, rtc_clock, tables, store);

/* END GLOBAL OBJECTS */

void halt() {
  while (1) ;
}

/* WIFI RECONNECT TRACKERS */
#ifdef ENABLE_WIFI_INTERFACE
  bool wifi_needs_reconnect = false;
  unsigned long last_wifi_reconnect_attempt = 0;
  char wifi_ssid[33] = WIFI_SSID;   // current/last attempted network
  char wifi_pwd[64] = WIFI_PWD;
  // Multi-SSID snapshot of saved networks (slot 1 = wifi.ssid alias,
  // with compile-time fallback). Synced from prefs; edits apply live.
  char wifi_net_ssid[4][33] = {{0}};
  char wifi_net_pwd[4][64] = {{0}};
  bool wifi_was_connected = false;
  bool wifi_enabled = false;   // configured: pref enabled && effective SSID non-blank
#endif


#if defined(ENABLE_WIFI_INTERFACE) && defined(ESP32)
#include <helpers/AdaptiveExtras.h>
// Multi-SSID connection manager (ESP32): scan, join strongest saved
// network present, bounded 15 s per candidate, then back off instead
// of thrashing. The power gate (BLE builds) or wifi.enabled (WiFi
// builds) decides whether WiFi runs at all; this only picks the AP.
enum class WifiConnState { Idle, Scanning, Connecting, Connected, Backoff };
static WifiConnState wifi_conn_state = WifiConnState::Idle;
static int wifi_join_order[4] = {0};
static int wifi_join_count = 0;
static int wifi_join_idx = 0;
static unsigned long wifi_conn_deadline = 0;
static unsigned long wifi_backoff_until = 0;
static int wifi_current_slot = -1;

// Pull saved networks/enabled from prefs. Returns true on any change.
static bool syncWifiPrefs() {
  bool configured = the_mesh.getNodePrefs()->wifi_enabled &&
                    the_mesh.getNodePrefs()->hasWifiNetwork();
  bool changed = configured != wifi_enabled;
  for (int i = 0; i < 4; i++) {
    const char* ssid = i == 0 ? the_mesh.getNodePrefs()->getWifiSSID()
                              : the_mesh.getNodePrefs()->wifiSlotSsid(i);
    const char* pwd = i == 0 && !the_mesh.getNodePrefs()->wifi_ssid[0]
                          ? WIFI_PWD : the_mesh.getNodePrefs()->wifiSlotPwd(i);
    if (strcmp(ssid, wifi_net_ssid[i]) != 0 || strcmp(pwd, wifi_net_pwd[i]) != 0) {
      changed = true;
      strncpy(wifi_net_ssid[i], ssid, sizeof(wifi_net_ssid[i]) - 1);
      wifi_net_ssid[i][sizeof(wifi_net_ssid[i]) - 1] = 0;
      strncpy(wifi_net_pwd[i], pwd, sizeof(wifi_net_pwd[i]) - 1);
      wifi_net_pwd[i][sizeof(wifi_net_pwd[i]) - 1] = 0;
    }
  }
  wifi_enabled = configured;
  return changed;
}

static void wifiTryNextCandidate() {
  if (wifi_join_idx >= wifi_join_count) {
    wifi_conn_state = WifiConnState::Backoff;
    wifi_backoff_until = millis() + 60000UL;  // no thrash: rescan in 60 s
    wifi_current_slot = -1;
    WIFI_DEBUG_PRINTLN("wifi: no saved network joined, backing off 60s");
    return;
  }
  int slot = wifi_join_order[wifi_join_idx++];
  wifi_current_slot = slot;
  strncpy(wifi_ssid, wifi_net_ssid[slot], sizeof(wifi_ssid) - 1);
  wifi_ssid[sizeof(wifi_ssid) - 1] = 0;
  strncpy(wifi_pwd, wifi_net_pwd[slot], sizeof(wifi_pwd) - 1);
  wifi_pwd[sizeof(wifi_pwd) - 1] = 0;
  WIFI_DEBUG_PRINTLN("wifi: joining slot %d ssid %s", slot + 1, wifi_ssid);
  WiFi.begin(wifi_ssid, wifi_pwd);
  wifi_conn_state = WifiConnState::Connecting;
  wifi_conn_deadline = millis() + 15000UL;
  last_wifi_reconnect_attempt = millis();
}

static void beginWifiSelection() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);  // manager owns reconnect/selection
  wifi_join_count = 0;
  wifi_join_idx = 0;
  wifi_current_slot = -1;
  wifi_needs_reconnect = false;
  if (WiFi.scanNetworks(true) == WIFI_SCAN_RUNNING) {
    wifi_conn_state = WifiConnState::Scanning;
    wifi_conn_deadline = millis() + 20000UL;
  } else {
    // Scan could not start: fall back to slot order.
    const char* ssids[4] = {wifi_net_ssid[0], wifi_net_ssid[1],
                            wifi_net_ssid[2], wifi_net_ssid[3]};
    wifi_join_count = adaptive_extras::wifiJoinOrder(ssids, 4, nullptr, 0, false, wifi_join_order);
    wifiTryNextCandidate();
  }
}

static void stopWifiConnection() {
  wifi_conn_state = WifiConnState::Idle;
  wifi_current_slot = -1;
  wifi_needs_reconnect = false;
  WiFi.scanDelete();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

// Drive scan/connect/backoff. Call every loop while WiFi should run.
static void wifiConnectionLoop() {
  unsigned long now = millis();
  switch (wifi_conn_state) {
    case WifiConnState::Idle:
      break;
    case WifiConnState::Scanning: {
      int found = WiFi.scanComplete();
      if (found == WIFI_SCAN_RUNNING) {
        if ((long)(now - wifi_conn_deadline) < 0) break;
        found = WIFI_SCAN_FAILED;
      }
      adaptive_extras::WifiScanHit hits[8];
      int hit_count = 0;
      if (found > 0) {
        for (int i = 0; i < found && hit_count < 8; i++) {
          String ssid = WiFi.SSID(i);
          for (int slot = 0; slot < 4; slot++) {
            if (wifi_net_ssid[slot][0] && ssid == wifi_net_ssid[slot]) {
              hits[hit_count].ssid = wifi_net_ssid[slot];
              hits[hit_count].rssi_dbm = WiFi.RSSI(i);
              hit_count++;
              break;
            }
          }
        }
      }
      WiFi.scanDelete();
      const char* ssids[4] = {wifi_net_ssid[0], wifi_net_ssid[1],
                              wifi_net_ssid[2], wifi_net_ssid[3]};
      wifi_join_count = adaptive_extras::wifiJoinOrder(
          ssids, 4, hits, hit_count, found >= 0, wifi_join_order);
      wifi_join_idx = 0;
      wifiTryNextCandidate();
      break;
    }
    case WifiConnState::Connecting:
      if (WiFi.status() == WL_CONNECTED) {
        wifi_conn_state = WifiConnState::Connected;
        wifi_needs_reconnect = false;
        WIFI_DEBUG_PRINTLN("wifi: connected slot %d ssid %s ip %s",
                           wifi_current_slot + 1, wifi_ssid,
                           WiFi.localIP().toString().c_str());
      } else if (WiFi.status() == WL_CONNECT_FAILED ||
                 WiFi.status() == WL_NO_SSID_AVAIL ||
                 (long)(now - wifi_conn_deadline) >= 0) {
        WiFi.disconnect();
        wifiTryNextCandidate();
      }
      break;
    case WifiConnState::Connected:
      if (WiFi.status() != WL_CONNECTED || wifi_needs_reconnect) {
        // AP lost: brief pause, then rescan/reselect (may roam to a
        // stronger saved network). Backoff state prevents thrash if
        // nothing joins.
        wifi_conn_state = WifiConnState::Backoff;
        wifi_backoff_until = now + 5000UL;
        wifi_needs_reconnect = false;
        wifi_current_slot = -1;
      }
      break;
    case WifiConnState::Backoff:
      if ((long)(now - wifi_backoff_until) >= 0) beginWifiSelection();
      break;
  }
}
#endif  // ENABLE_WIFI_INTERFACE && ESP32

// The power gate applies to BLE companion builds only: a WiFi-only
// build is a headless docked node by definition and keeps boot-time
// always-on WiFi (a wall charger cannot be sensed anyway).
#if defined(ENABLE_WIFI_INTERFACE) && defined(ESP32) && defined(BLE_PIN_CODE)
#define WIFI_POWER_GATE 1
#endif

#ifdef WIFI_POWER_GATE
// Runtime WiFi power gate (meshcore-adaptive): on ESP32 the WiFi
// companion interface is not boot-time anymore. It starts/stops at
// runtime while configured, external (USB host) power is present, and
// battery is above 25% — see adaptive_extras::WifiPowerGate. BLE runs
// throughout; the TCP companion port is unauthenticated, so it only
// exists while the node is docked on power.
static adaptive_extras::WifiPowerGate wifi_gate;
static bool wifi_active = false;
static bool wifi_mdns_started = false;
static unsigned long wifi_gate_last_eval = 0;

static void startWifiMdns() {
#ifdef HAS_ESP_MDNS
  if (wifi_mdns_started) return;
  const char* nodeName = the_mesh.getNodeName();
  // "meshcore_" prefix + sanitized node name, capped at 63 chars
  char mdnsName[64];
  const size_t prefixLen = snprintf(mdnsName, sizeof(mdnsName), "meshcore_");
  size_t pos = prefixLen;
  for (size_t i = 0; nodeName[i] != '\0' && pos < sizeof(mdnsName) - 1; ++i) {
    const char c = nodeName[i];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_') {
      mdnsName[pos++] = c;
    }
  }
  mdnsName[pos] = '\0';
  if (!MDNS.begin(mdnsName)) {
    WIFI_DEBUG_PRINTLN("mDNS failed to start!");
    return;
  }
  MDNS.addService("meshcore", "tcp", TCP_PORT);
  MDNS.addServiceTxt("meshcore", "tcp", "node-name", nodeName);
  MDNS.addServiceTxt("meshcore", "tcp", "firmware-version", FIRMWARE_VERSION);
  char protocol[12];
  snprintf(protocol, sizeof(protocol), "%d", (int)FIRMWARE_VER_CODE);
  MDNS.addServiceTxt("meshcore", "tcp", "protocol-version", (const char*)protocol);
  MDNS.addServiceTxt("meshcore", "tcp", "build-date", __DATE__);
  MDNS.addServiceTxt("meshcore", "tcp", "build-time", __TIME__);
  wifi_mdns_started = true;
#endif
}

static void startWifi() {
  board.setInhibitSleep(true);   // prevent sleep while WiFi is active
  WIFI_DEBUG_PRINTLN("power gate: starting WiFi (%d saved network(s))",
                     the_mesh.getNodePrefs()->wifiNetworkCount());
  beginWifiSelection();
  wifi_interface.begin(TCP_PORT);
  wifi_interface.enable();
  wifi_active = true;
  wifi_needs_reconnect = false;
  last_wifi_reconnect_attempt = millis();
}

static void stopWifi() {
  WIFI_DEBUG_PRINTLN("power gate: stopping WiFi");
  wifi_interface.stop();
  wifi_interface.disable();
#ifdef HAS_ESP_MDNS
  if (wifi_mdns_started) {
    MDNS.end();
    wifi_mdns_started = false;
  }
#endif
  stopWifiConnection();
  board.setInhibitSleep(false);
  wifi_active = false;
  wifi_needs_reconnect = false;
}

static void wifiGateLoop() {
  unsigned long now = millis();
  if (now - wifi_gate_last_eval < 2000) return;
  wifi_gate_last_eval = now;

  if (syncWifiPrefs()) {
    // Prefs edited via CLI: apply live. Stop now; the fresh gate
    // restarts after its power debounce if still configured.
    if (wifi_active) stopWifi();
    wifi_gate = adaptive_extras::WifiPowerGate();
    WIFI_DEBUG_PRINTLN("wifi prefs changed, configured=%d", (int)wifi_enabled);
  }

  int batt_pct = adaptive_extras::batteryPercentFromMilliVolts(
      board.getBattMilliVolts());
  auto action = wifi_gate.update(now, wifi_enabled,
                                 board.isExternalPowered(), batt_pct);
  if (action == adaptive_extras::WifiPowerGate::Action::Start) {
    startWifi();
  } else if (action == adaptive_extras::WifiPowerGate::Action::Stop) {
    stopWifi();
  }

  // mDNS once we actually have an IP; stays up across reconnects
  // while the gate holds WiFi active.
  if (wifi_active && WiFi.status() == WL_CONNECTED) {
    startWifiMdns();
  }
  if (!wifi_active) {
    // interface_manager.enable() at startInterface flips every
    // interface on; keep the gated-off WiFi interface out of the
    // broadcast set (its I/O is _started-guarded regardless).
    wifi_interface.disable();
  }
}
#endif  // WIFI_POWER_GATE

#if defined(DISPLAY_CLASS) && defined(EINK_REFRESH_LOOP)
static void loopDuringDisplayRefresh();
#endif

void setup() {
  Serial.begin(115200);
  board.begin();

#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.begin();
#endif

#ifdef DISPLAY_CLASS
  DisplayDriver* disp = NULL;
  if (display.begin()) {
    disp = &display;
    disp->startFrame();
  #ifdef ST7789
    disp->setTextSize(2);
  #endif
    disp->drawTextCentered(disp->width() / 2, 28, "Loading...");
    disp->endFrame();
  }
#endif

  if (!radio_init()) { halt(); }

  fast_rng.begin(radio_driver.getRngSeed());

#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  InternalFS.begin();
  #if defined(QSPIFLASH)
    if (!QSPIFlash.begin()) {
      // debug output might not be available at this point, might be too early. maybe should fall back to InternalFS here?
      MESH_DEBUG_PRINTLN("CustomLFS_QSPIFlash: failed to initialize");
    } else {
      MESH_DEBUG_PRINTLN("CustomLFS_QSPIFlash: initialized successfully");
    }
  #else
  #if defined(EXTRAFS)
      ExtraFS.begin();
  #endif
  #endif
  store.begin();
  the_mesh.begin();
#elif defined(RP2040_PLATFORM)
  LittleFS.begin();
  store.begin();
  the_mesh.begin();
#elif defined(ESP32)
  SPIFFS.begin(true);
  store.begin();
  the_mesh.begin();
#else
  #error "need to define filesystem"
#endif

#ifdef BLE_PIN_CODE // 123456 by default
  if (the_mesh.getNodePrefs()->ble_pin == 0) {
#ifdef DISPLAY_CLASS
    if (disp != NULL && BLE_PIN_CODE == 123456) {
      StdRNG rng;
      the_mesh.setBLEPin(rng.nextInt(100000, 999999)); // random pin each session
    } else {
      the_mesh.setBLEPin(BLE_PIN_CODE); // otherwise static pin
    }
#else
    the_mesh.setBLEPin(BLE_PIN_CODE); // otherwise static pin
#endif
  } else {
    the_mesh.setBLEPin(the_mesh.getNodePrefs()->ble_pin);
  }
#else
  the_mesh.setBLEPin(0);
#endif

// add bluetooth interface
#if defined(BLE_PIN_CODE)
  char *prefix = BLE_NAME_PREFIX;
  char *ble_name = the_mesh.getNodePrefs()->node_name;
  if (the_mesh.getNodePrefs()->ble_name[0]) {
    prefix = "";
    ble_name = the_mesh.getNodePrefs()->ble_name;
  }
  bluetooth_interface.begin((const char *) prefix, ble_name, the_mesh.getBLEPin());
  interface_manager.addInterface(InterfaceType::Bluetooth, &bluetooth_interface);
#endif

// add wifi interface
#ifdef ENABLE_WIFI_INTERFACE
#ifdef WIFI_POWER_GATE
  // Runtime power gate owns start/stop (see wifiGateLoop); setup only
  // registers the interface and the reconnect event handler. WiFi does
  // not start at boot unless the gate sees external power + battery.
  syncWifiPrefs();
  WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info){
      if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
          WIFI_DEBUG_PRINTLN("WiFi disconnected (reason=%s). Flagging for reconnect...",
            WiFi.disconnectReasonName((wifi_err_reason_t)info.wifi_sta_disconnected.reason));
          if (wifi_active) wifi_needs_reconnect = true;
      } else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
          WIFI_DEBUG_PRINTLN("WiFi connected successfully!");
          wifi_needs_reconnect = false;
      }
  });
  interface_manager.addInterface(InterfaceType::WiFi, &wifi_interface);
  wifi_interface.disable();
  WIFI_DEBUG_PRINTLN("wifi configured=%d, power gate armed", (int)wifi_enabled);
#else
#if defined(ESP32)
  syncWifiPrefs();  // all saved networks; manager picks strongest present
#else
  // RP2040: slot 1 only (no scan-based selection on this platform)
  if (the_mesh.getNodePrefs()->wifi_ssid[0]) {
    strcpy(wifi_ssid, the_mesh.getNodePrefs()->wifi_ssid);
    strcpy(wifi_pwd, the_mesh.getNodePrefs()->wifi_pwd);
  }
  wifi_enabled = the_mesh.getNodePrefs()->wifi_enabled && wifi_ssid[0];
#endif
  if (wifi_enabled) {
#if defined(ESP32)
    board.setInhibitSleep(true);   // prevent sleep when WiFi is active
    WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info){
        if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            WIFI_DEBUG_PRINTLN("WiFi disconnected (reason=%s). Flagging for reconnect...",
              WiFi.disconnectReasonName((wifi_err_reason_t)info.wifi_sta_disconnected.reason));
            wifi_needs_reconnect = true;
        } else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
            WIFI_DEBUG_PRINTLN("WiFi connected successfully!");
            wifi_needs_reconnect = false;
        }
    });
#endif
#if defined(ESP32)
    WIFI_DEBUG_PRINTLN("wifi: %d saved network(s), selecting strongest present",
                       the_mesh.getNodePrefs()->wifiNetworkCount());
    beginWifiSelection();
#elif defined(RP2040_PLATFORM)
    // the join itself blocks inside the core (CYW43::begin busy-waits for the
    // association), so every attempt stalls the mesh loop. beginNoBlock() only skips the
    // extra DHCP wait. Give the first connect a full window, then bound the retries below.
    WiFi.beginNoBlock(wifi_ssid, wifi_pwd);
    last_wifi_reconnect_attempt = millis();   // let DHCP finish before the poll can retry
#endif
    wifi_interface.begin(TCP_PORT);
    interface_manager.addInterface(InterfaceType::WiFi, &wifi_interface);
  } else {
    WIFI_DEBUG_PRINTLN("wifi disabled");
  }
#endif  // WIFI_POWER_GATE vs legacy boot-time wifi
#endif  // ENABLE_WIFI_INTERFACE

// add usb interface
#if defined(ENABLE_USB_INTERFACE)
  usb_serial_interface.begin(Serial);
  interface_manager.addInterface(InterfaceType::USB, &usb_serial_interface);
#endif

// add ethernet interface
#if defined(ETHERNET_ENABLED)
  ethernet_interface.begin();
  interface_manager.addInterface(InterfaceType::Ethernet, &ethernet_interface);
#endif

#if defined(HAS_ESP_MDNS) && !defined(WIFI_POWER_GATE)
  // ESP32 mDNS is started by the WiFi power gate once an IP lands.
  // Battery (meshcore-adaptive): mDNS only when WiFi actually started.
  if (wifi_enabled) {
  const char* nodeName = the_mesh.getNodeName();

  // "meshcore_" prefix + sanitized node name, capped at 63 chars (max DNS label length)
  char mdnsName[64];
  const size_t prefixLen = snprintf(mdnsName, sizeof(mdnsName), "meshcore_");
  size_t pos = prefixLen;
  for (size_t i = 0; nodeName[i] != '\0' && pos < sizeof(mdnsName) - 1; ++i) {
    const char c = nodeName[i];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_') {
      mdnsName[pos++] = c;
    }
  }
  mdnsName[pos] = '\0';

  if (!MDNS.begin(mdnsName)) {
    WIFI_DEBUG_PRINTLN("mDNS failed to start!");
  } else {
    MDNS.addService("meshcore", "tcp", TCP_PORT);
    MDNS.addServiceTxt("meshcore", "tcp", "node-name", nodeName);
    MDNS.addServiceTxt("meshcore", "tcp", "firmware-version", FIRMWARE_VERSION);
    char protocol[12];
    snprintf(protocol, sizeof(protocol), "%d", (int)FIRMWARE_VER_CODE);
    MDNS.addServiceTxt("meshcore", "tcp", "protocol-version", (const char*)protocol);
    MDNS.addServiceTxt("meshcore", "tcp", "build-date", __DATE__);
    MDNS.addServiceTxt("meshcore", "tcp", "build-time", __TIME__);
  }
  }
#endif

// add hardware serial interface
#if defined(SERIAL_RX)
  companion_serial.setPins(SERIAL_RX, SERIAL_TX);
  companion_serial.begin(115200);
  hardware_serial_interface.begin(companion_serial);
  interface_manager.addInterface(InterfaceType::HardwareSerial, &hardware_serial_interface);
#endif

  the_mesh.startInterface(interface_manager);
  sensors.begin();

#if ENV_INCLUDE_GPS == 1
  the_mesh.applyGpsPrefs();
#endif

#ifdef DISPLAY_CLASS
  ui_task.begin(disp, &sensors, the_mesh.getNodePrefs(), &interface_manager, &the_mesh, the_mesh.getBLEPin(), FIRMWARE_VERSION, FIRMWARE_BUILD_DATE);
  the_mesh.setListener(&ui_task);
#ifdef EINK_REFRESH_LOOP
  if (disp != NULL) disp->setBusyHook(loopDuringDisplayRefresh);
#endif
#endif

  board.onBootComplete();
}

// Work that must keep running even while the UI is blocked (e.g. by an e-ink refresh).
// Called from loop() and from the display busy hook, so both always run the same set.
static void loopCore() {
  the_mesh.loop();
  interface_manager.loop();
  sensors.loop();
}

#if defined(DISPLAY_CLASS) && defined(EINK_REFRESH_LOOP)
// Runs from inside the e-ink busy wait, so radio/BLE/sensors keep going during a panel refresh.
// Must not touch the display: UI listener callbacks only update state and schedule the next frame.
static void loopDuringDisplayRefresh() {
  static bool active = false;
  if (active) return;
  active = true;
  loopCore();
  active = false;
}
#endif

void loop() {
  loopCore();
#ifdef DISPLAY_CLASS
  ui_task.loop();
#endif
  rtc_clock.tick();
  board.loop();
#ifdef HAS_EXTERNAL_WATCHDOG
  external_watchdog.loop();
#endif

  if (!the_mesh.hasPendingWork()) {
#if defined(NRF52_PLATFORM)
    board.sleep(0); // nrf ignores seconds param, sleeps whenever possible
#elif defined(ESP32)
    // Battery (meshcore-adaptive): yield 1 ms when nothing is queued so
    // FreeRTOS/BLE tasks run instead of busy-spinning. This is not light
    // sleep; automatic light sleep with BLE modem sleep is phase 2 and
    // needs bench measurement first.
    delay(1);
#endif
  }

#ifdef ENABLE_WIFI_INTERFACE
  the_mesh.maybeAutoUpdateCheck();
#ifdef WIFI_POWER_GATE
  wifiGateLoop();
  // Reconnect only while the power gate holds WiFi active; a gated-off
  // radio must not chase the AP on battery.
  if (wifi_active) {
#else
  if (wifi_enabled) {
#endif
    // RP2040 has no WiFi event callbacks, so poll the link state instead
  #if defined(RP2040_PLATFORM)
      wifi_needs_reconnect = (WiFi.status() != WL_CONNECTED);
      if (wifi_was_connected == wifi_needs_reconnect) {   // link state changed
        wifi_was_connected = !wifi_needs_reconnect;
        if (wifi_was_connected) {
          WIFI_DEBUG_PRINTLN("connected, listening on %s:%d", WiFi.localIP().toString().c_str(), TCP_PORT);
        } else {
          WIFI_DEBUG_PRINTLN("link lost");
        }
      }
  #endif

#if defined(ESP32) && defined(WIFI_POWER_GATE)
    if (wifi_active) wifiConnectionLoop();
#elif defined(ESP32) && !defined(WIFI_POWER_GATE)
    if (syncWifiPrefs()) {
      if (wifi_enabled) beginWifiSelection();
      else stopWifiConnection();
    } else {
      wifiConnectionLoop();
    }
#elif defined(RP2040_PLATFORM)
    // Each attempt blocks the mesh loop for up to WIFI_RETRY_TIMEOUT,
    // so retry less often and cap how long a join may stall.
    if (wifi_needs_reconnect && (millis() - last_wifi_reconnect_attempt > WIFI_RETRY_INTERVAL)) {
      WIFI_DEBUG_PRINTLN("Attempting manual WiFi reconnect to %s (status %d)...", wifi_ssid, WiFi.status());
      WiFi.setTimeout(WIFI_RETRY_TIMEOUT);
      WiFi.beginNoBlock(wifi_ssid, wifi_pwd);   // no reconnect() on this platform
      last_wifi_reconnect_attempt = millis();
    }
#endif
  }
#endif
}
