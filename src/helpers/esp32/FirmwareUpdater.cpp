#if defined(ESP_PLATFORM) && defined(ENABLE_FIRMWARE_UPDATE)
#include "FirmwareUpdater.h"
#include <helpers/FirmwareUpdateLogic.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <mbedtls/sha256.h>
#include <ed_25519.h>
#include <cstring>
#include <cstdio>

namespace fwupdate_esp32 {

static void scheduleRestart() {
  // Let the CLI reply flush over BLE/USB/TCP before rebooting.
  xTaskCreate([](void*) {
    vTaskDelay(pdMS_TO_TICKS(2500));
    ESP.restart();
  }, "fwupd_restart", 2048, nullptr, 1, nullptr);
}

static bool ensureWifi(const Config& cfg, char* reply, int reply_size) {
  if (WiFi.status() == WL_CONNECTED) return true;
  if (!cfg.wifi_ssid || !cfg.wifi_ssid[0]) {
    snprintf(reply, reply_size, "Error: wifi not connected and no ssid configured");
    return false;
  }
  WiFi.mode(WIFI_STA);
  WiFi.begin(cfg.wifi_ssid, cfg.wifi_pwd ? cfg.wifi_pwd : "");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) delay(200);
  if (WiFi.status() != WL_CONNECTED) {
    snprintf(reply, reply_size, "Error: wifi join failed");
    return false;
  }
  return true;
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

  HTTPClient http;
  http.setTimeout(15000);
  if (!http.begin(cfg.manifest_url)) {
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
  const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
  snprintf(reply, reply_size,
           "> update version=%s slot=%s next=%s url=%s pubkey=%s wifi=%s",
           cfg.current_version,
           running ? running->label : "?",
           next ? next->label : "none",
           (cfg.manifest_url && cfg.manifest_url[0]) ? cfg.manifest_url : "(unset)",
           (cfg.pubkey_hex && cfg.pubkey_hex[0]) ? "(set)" : "(unset)",
           WiFi.status() == WL_CONNECTED ? "connected" : "down");
}

bool check(const Config& cfg, char* reply, int reply_size) {
  fwupdate::Manifest m;
  if (!fetchManifest(cfg, m, reply, reply_size)) return false;
  int cmp = fwupdate::compareVersions(m.version, cfg.current_version);
  snprintf(reply, reply_size, "> update available=%s version=%s size=%lu current=%s",
           cmp > 0 ? "yes" : "no", m.version, (unsigned long)m.size,
           cfg.current_version);
  return true;
}

bool apply(const Config& cfg, bool force, char* reply, int reply_size) {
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

  HTTPClient http;
  http.setTimeout(20000);
  if (!http.begin(m.url)) {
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

bool rollback(char* reply, int reply_size) {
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
