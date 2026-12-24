#if defined(ESP_PLATFORM) && defined(ENABLE_FIRMWARE_UPDATE)
#include "FirmwareUpdater.h"
#include <helpers/FirmwareUpdateLogic.h>
#include <helpers/AdaptiveExtras.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <atomic>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <mbedtls/sha256.h>
#include <mbedtls/platform.h>
#include <esp_heap_caps.h>
#if defined(BLE_PIN_CODE)
#include <BLEDevice.h>
#endif
#include <ed_25519.h>
#include <cstring>
#include <cstdio>

namespace fwupdate_esp32 {

// One update operation at a time (CLI vs docked auto-check task).
static std::atomic<bool> s_busy{false};
struct BusyGuard {
  bool held = false;
  BusyGuard() { bool expected = false; held = s_busy.compare_exchange_strong(expected, true); }
  ~BusyGuard() { if (held) s_busy.store(false); }
};
bool busy() { return s_busy.load(); }

// Last completed check, for  flagging. Volatile by design.
static bool s_last_done = false;
static bool s_last_available = false;
static char s_last_version[32] = {0};
static char s_last_error[64] = {0};
static void recordCheck(bool available, const char* version, const char* error) {
  s_last_done = true;
  s_last_available = available;
  snprintf(s_last_version, sizeof(s_last_version), "%s", version ? version : "");
  snprintf(s_last_error, sizeof(s_last_error), "%s", error ? error : "");
}

// HTTP(S) GET following redirects (GitHub release assets 302 to signed
// storage URLs). For https the TLS layer is encryption only
// (setInsecure): authenticity/integrity come from the Ed25519 manifest
// signature + signed SHA-256, not from the transport or the host, so a
// compromised mirror/CDN still cannot install unsigned firmware.
// BLE+WiFi builds do not have enough contiguous internal heap for
// mbedTLS buffers (SSL alloc fails, http -1). Route mbedTLS
// allocations to PSRAM first, internal heap as fallback.
static void* tlsCalloc(size_t n, size_t size) {
  void* p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = heap_caps_calloc(n, size, MALLOC_CAP_8BIT);
  return p;
}
static void tlsAllocInit() {
  static bool done = false;
  if (!done) {
    mbedtls_platform_set_calloc_free(tlsCalloc, free);
    done = true;
  }
}

struct HttpGet {
  WiFiClientSecure secure;
  HTTPClient http;
  bool begin(const char* url, int timeout_ms) {
    http.setTimeout(timeout_ms);
    http.setConnectTimeout(timeout_ms);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent("meshcore-adaptive-updater");
    if (strncmp(url, "https://", 8) == 0) {
      tlsAllocInit();
      secure.setInsecure();
      secure.setTimeout(timeout_ms / 1000);
      return http.begin(secure, url);
    }
    return http.begin(url);
  }
};

static void scheduleRestart() {
  // Let the CLI reply flush over BLE/USB/TCP before rebooting.
  xTaskCreate([](void*) {
    vTaskDelay(pdMS_TO_TICKS(2500));
    ESP.restart();
  }, "fwupd_restart", 2048, nullptr, 1, nullptr);
}

static bool ensureWifi(const Config& cfg, char* reply, int reply_size) {
  if (WiFi.status() == WL_CONNECTED) return true;
  const char* ssids[4];
  int configured = 0;
  for (int i = 0; i < 4; i++) {
    ssids[i] = cfg.wifi_networks[i].ssid ? cfg.wifi_networks[i].ssid : "";
    if (ssids[i][0]) configured++;
  }
  if (!configured) {
    snprintf(reply, reply_size, "Error: wifi not connected and no ssid configured");
    return false;
  }
  WiFi.mode(WIFI_STA);
  // Scan first (blocking here is fine: update task/CLI context), join
  // the strongest saved network present; scan failure or none seen
  // falls back to slot order. Each join is bounded.
  // Match-only hits pointing at saved SSID strings: no scan-result
  // buffers on the CLI task stack (scan + TLS already strain it).
  adaptive_extras::WifiScanHit hits[8];
  int found = WiFi.scanNetworks();
  int hit_count = 0;
  if (found > 0) {
    for (int i = 0; i < found && hit_count < 8; i++) {
      String ssid = WiFi.SSID(i);
      for (int slot = 0; slot < 4; slot++) {
        if (ssids[slot][0] && ssid == ssids[slot]) {
          hits[hit_count].ssid = ssids[slot];
          hits[hit_count].rssi_dbm = WiFi.RSSI(i);
          hit_count++;
          break;
        }
      }
    }
  }
  WiFi.scanDelete();
  int order[4];
  int n = adaptive_extras::wifiJoinOrder(ssids, 4, hits, hit_count, found >= 0, order);
  for (int k = 0; k < n; k++) {
    int slot = order[k];
    WiFi.begin(ssids[slot], cfg.wifi_networks[slot].pwd ? cfg.wifi_networks[slot].pwd : "");
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) delay(200);
    if (WiFi.status() == WL_CONNECTED) return true;
    WiFi.disconnect();
  }
  snprintf(reply, reply_size, "Error: wifi join failed");
  return false;
}

// Fetch + parse + signature-verify the manifest. No image is downloaded.
static bool fetchManifest(const Config& cfg, fwupdate::Manifest& m,
                          char* reply, int reply_size) {
  if (!cfg.manifest_url || !cfg.manifest_url[0]) {
    snprintf(reply, reply_size, "Error: set update.url first");
    return false;
  }
  uint8_t pubkey[32];
  if (!cfg.pubkey_hex || !fwupdate::hexDecode(cfg.pubkey_hex, pubkey, 32)) {
    snprintf(reply, reply_size, "Error: set update.pubkey (64 hex) first");
    return false;
  }
  if (!ensureWifi(cfg, reply, reply_size)) return false;

  HttpGet hg;
  HTTPClient& http = hg.http;
  if (!hg.begin(cfg.manifest_url, 15000)) {
    snprintf(reply, reply_size, "Error: bad manifest url");
    return false;
  }
  int code = http.GET();
  if (code != 200) {
    snprintf(reply, reply_size, "Error: manifest http %d", code);
    http.end();
    return false;
  }
  String body = http.getString();
  http.end();
  if (body.length() > 2048 || !fwupdate::parseManifest(body.c_str(), m)) {
    snprintf(reply, reply_size, "Error: manifest parse failed");
    return false;
  }
  uint8_t sig[64];
  fwupdate::hexDecode(m.sig_hex, sig, 64);
  char payload[512];
  size_t payload_len = fwupdate::canonicalPayload(m, payload, sizeof(payload));
  if (!ed25519_verify(sig, (const unsigned char*)payload, payload_len, pubkey)) {
    snprintf(reply, reply_size, "Error: manifest signature invalid");
    return false;
  }
  return true;
}

void status(const Config& cfg, char* reply, int reply_size) {
  const esp_partition_t* running = esp_ota_get_running_partition();
  char avail[48];
  if (!s_last_done) snprintf(avail, sizeof(avail), "unknown");
  else if (s_last_error[0]) snprintf(avail, sizeof(avail), "error:%s", s_last_error);
  else snprintf(avail, sizeof(avail), "%s:%s", s_last_available ? "yes" : "no",
                s_last_version);
  snprintf(reply, reply_size,
           "> update version=%s slot=%s pubkey=%s wifi=%s "
           "auto_check=%d auto_apply=%d available=%s src=%s heap=%lu psram=%lu",
           cfg.current_version,
           running ? running->label : "?",
           (cfg.pubkey_hex && cfg.pubkey_hex[0]) ? "(set)" : "(unset)",
           WiFi.status() == WL_CONNECTED ? "connected" : "down",
           cfg.auto_check ? 1 : 0, cfg.auto_apply ? 1 : 0, avail,
           cfg.url_is_default ? "github" : "custom",
           (unsigned long)heap_caps_get_free_size(MALLOC_CAP_8BIT),
           (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

static bool checkLocked(const Config& cfg, char* reply, int reply_size,
                        bool* available_out) {
  fwupdate::Manifest m;
  if (!fetchManifest(cfg, m, reply, reply_size)) {
    recordCheck(false, "", reply);
    if (available_out) *available_out = false;
    return false;
  }
  int cmp = fwupdate::compareVersions(m.version, cfg.current_version);
  recordCheck(cmp > 0, m.version, "");
  if (available_out) *available_out = cmp > 0;
  snprintf(reply, reply_size, "> update available=%s version=%s size=%lu current=%s",
           cmp > 0 ? "yes" : "no", m.version, (unsigned long)m.size,
           cfg.current_version);
  return true;
}

bool check(const Config& cfg, char* reply, int reply_size) {
  BusyGuard guard;
  if (!guard.held) {
    snprintf(reply, reply_size, "Error: update operation already running");
    return false;
  }
  return checkLocked(cfg, reply, reply_size, nullptr);
}

static bool applyLocked(const Config& cfg, bool force, char* reply, int reply_size) {
  fwupdate::Manifest m;
  if (!fetchManifest(cfg, m, reply, reply_size)) return false;
  int cmp = fwupdate::compareVersions(m.version, cfg.current_version);
  if (cmp <= 0 && !force) {
    snprintf(reply, reply_size,
             "Error: %s is not newer than %s (use update apply force to reinstall)",
             m.version, cfg.current_version);
    return false;
  }
  const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
  if (!next || m.size > next->size) {
    snprintf(reply, reply_size, "Error: image does not fit update slot");
    return false;
  }

#if defined(BLE_PIN_CODE)
  // BLE+WiFi+TLS exhausts internal heap mid-download (esp-aes alloc
  // failure). Applying reboots anyway; drop BLE to free its heap.
  // On failure BLE stays down until next reboot; mesh/WiFi continue.
  BLEDevice::deinit(false);  // true crashes: mem already released
#endif
  HttpGet hg;
  HTTPClient& http = hg.http;
  if (!hg.begin(m.url, 20000)) {
    snprintf(reply, reply_size, "Error: bad firmware url");
    return false;
  }
  int code = http.GET();
  if (code != 200) {
    snprintf(reply, reply_size, "Error: firmware http %d", code);
    http.end();
    return false;
  }
  if (!Update.begin(m.size)) {
    snprintf(reply, reply_size, "Error: update begin failed (%s)", Update.errorString());
    http.end();
    return false;
  }

  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  WiFiClient* stream = http.getStreamPtr();
  uint8_t buf[1024];
  uint32_t written = 0;
  unsigned long last_progress = millis();
  while (written < m.size) {
    int avail = stream->available();
    if (avail <= 0) {
      if (!stream->connected() || millis() - last_progress > 20000) break;
      delay(10);
      continue;
    }
    int want = (int)sizeof(buf);
    if (want > avail) want = avail;
    if (want > (int)(m.size - written)) want = (int)(m.size - written);
    int got = stream->readBytes(buf, want);
    if (got <= 0) continue;
    mbedtls_sha256_update(&sha, buf, got);
    if (Update.write(buf, got) != (size_t)got) break;
    written += got;
    last_progress = millis();
  }
  http.end();

  uint8_t digest[32], expected[32];
  mbedtls_sha256_finish(&sha, digest);
  mbedtls_sha256_free(&sha);
  fwupdate::hexDecode(m.sha256_hex, expected, 32);

  if (written != m.size || memcmp(digest, expected, 32) != 0) {
    Update.abort();
    snprintf(reply, reply_size,
             "Error: download/hash mismatch (got %lu of %lu), slot unchanged",
             (unsigned long)written, (unsigned long)m.size);
    return false;
  }
  if (!Update.end(true)) {
    snprintf(reply, reply_size, "Error: update end failed (%s)", Update.errorString());
    return false;
  }
  snprintf(reply, reply_size, "> update applied version=%s slot=%s rebooting",
           m.version, next->label);
  scheduleRestart();
  return true;
}

bool apply(const Config& cfg, bool force, char* reply, int reply_size) {
  BusyGuard guard;
  if (!guard.held) {
    snprintf(reply, reply_size, "Error: update operation already running");
    return false;
  }
  return applyLocked(cfg, force, reply, reply_size);
}

struct AutoCheckArgs {
  char manifest_url[160];
  char pubkey_hex[65];
  char wifi_ssid[33];
  char wifi_pwd[64];
  char net_ssid[4][33];
  char net_pwd[4][64];
  char current_version[32];
  bool auto_apply;
};

void spawnAutoCheck(const Config& cfg) {
  static unsigned long s_last_spawn = 0;
  if (busy()) return;
  if (s_last_spawn && millis() - s_last_spawn < 600000UL) return;
  s_last_spawn = millis();
  AutoCheckArgs* args = new AutoCheckArgs();
  snprintf(args->manifest_url, sizeof(args->manifest_url), "%s",
           cfg.manifest_url ? cfg.manifest_url : "");
  snprintf(args->pubkey_hex, sizeof(args->pubkey_hex), "%s",
           cfg.pubkey_hex ? cfg.pubkey_hex : "");
  snprintf(args->wifi_ssid, sizeof(args->wifi_ssid), "%s",
           cfg.wifi_ssid ? cfg.wifi_ssid : "");
  snprintf(args->wifi_pwd, sizeof(args->wifi_pwd), "%s",
           cfg.wifi_pwd ? cfg.wifi_pwd : "");
  for (int i = 0; i < 4; i++) {
    snprintf(args->net_ssid[i], sizeof(args->net_ssid[i]), "%s",
             cfg.wifi_networks[i].ssid ? cfg.wifi_networks[i].ssid : "");
    snprintf(args->net_pwd[i], sizeof(args->net_pwd[i]), "%s",
             cfg.wifi_networks[i].pwd ? cfg.wifi_networks[i].pwd : "");
  }
  snprintf(args->current_version, sizeof(args->current_version), "%s",
           cfg.current_version ? cfg.current_version : "");
  args->auto_apply = cfg.auto_apply;
  BaseType_t ok = xTaskCreate([](void* p) {
    AutoCheckArgs* a = (AutoCheckArgs*)p;
    Config c;
    c.manifest_url = a->manifest_url;
    c.pubkey_hex = a->pubkey_hex;
    c.wifi_ssid = a->wifi_ssid;
    c.wifi_pwd = a->wifi_pwd;
    for (int i = 0; i < 4; i++) {
      c.wifi_networks[i].ssid = a->net_ssid[i];
      c.wifi_networks[i].pwd = a->net_pwd[i];
    }
    c.current_version = a->current_version;
    c.auto_check = true;
    c.auto_apply = a->auto_apply;
    char reply[192];
    {
    BusyGuard guard;
    if (guard.held) {
      bool available = false;
      if (checkLocked(c, reply, sizeof(reply), &available)) {
        Serial.printf("update auto-check: %s\n", reply);
        if (available && a->auto_apply) {
          if (applyLocked(c, false, reply, sizeof(reply))) {
            Serial.printf("update auto-apply: %s\n", reply);
          } else {
            Serial.printf("update auto-apply failed: %s\n", reply);
            recordCheck(true, "", reply);
          }
        }
      } else {
        Serial.printf("update auto-check failed: %s\n", reply);
      }
    }
    }  // guard released before vTaskDelete (destructors do not run)
    delete a;
    vTaskDelete(nullptr);
  }, "fwupd_auto", 16384, args, 1, nullptr);
  if (ok != pdPASS) delete args;
}

bool rollback(char* reply, int reply_size) {
  if (busy()) {
    snprintf(reply, reply_size, "Error: update operation already running");
    return false;
  }
  const esp_partition_t* running = esp_ota_get_running_partition();
  const esp_partition_t* other = esp_ota_get_next_update_partition(nullptr);
  if (!running || !other || other == running) {
    snprintf(reply, reply_size, "Error: no alternate slot");
    return false;
  }
  // Refuse to boot a slot with no valid app image header.
  esp_app_desc_t desc;
  if (esp_ota_get_partition_description(other, &desc) != ESP_OK) {
    snprintf(reply, reply_size, "Error: alternate slot %s has no valid image", other->label);
    return false;
  }
  if (esp_ota_set_boot_partition(other) != ESP_OK) {
    snprintf(reply, reply_size, "Error: set boot partition failed");
    return false;
  }
  snprintf(reply, reply_size, "> update rollback to slot=%s version=%s rebooting",
           other->label, desc.version);
  scheduleRestart();
  return true;
}

void markRunningImageValid() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  esp_ota_img_states_t state;
  if (running && esp_ota_get_state_partition(running, &state) == ESP_OK &&
      state == ESP_OTA_IMG_PENDING_VERIFY) {
    esp_ota_mark_app_valid_cancel_rollback();
  }
}

} // namespace fwupdate_esp32
#endif
