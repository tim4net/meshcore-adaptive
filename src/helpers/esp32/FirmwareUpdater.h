#pragma once
// Signed firmware update over WiFi for ESP32 companion builds
// (meshcore-adaptive). Explicit trigger only: nothing here runs on a timer
// or from a mesh/channel message. The manifest must carry a valid Ed25519
// signature from the configured update public key, and the downloaded image
// must match the signed size + SHA-256 before it is written to the inactive
// OTA slot. The previous slot is left intact for `update rollback`.
#include <cstdint>

namespace fwupdate_esp32 {

struct Config {
  const char* manifest_url;   // http(s) URL of the manifest text file
  const char* pubkey_hex;     // 64 hex chars, Ed25519 public key
  const char* wifi_ssid;      // may be empty if WiFi is already connected
  const char* wifi_pwd;
  const char* current_version;
};

void status(const Config& cfg, char* reply, int reply_size);
bool check(const Config& cfg, char* reply, int reply_size);
bool apply(const Config& cfg, bool force, char* reply, int reply_size);
bool rollback(char* reply, int reply_size);
// Call once early in setup(): if the running image is pending verification,
// mark it valid so a bootloader with rollback enabled keeps it.
void markRunningImageValid();

} // namespace fwupdate_esp32
