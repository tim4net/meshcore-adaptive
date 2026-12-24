#pragma once
// Signed firmware update over WiFi for ESP32 companion builds
// (meshcore-adaptive). Default source is the latest GitHub release of
// tim4net/meshcore-adaptive (per-variant manifest asset), so a node on
// its owner home WiFi can update; update.url overrides it (LAN/bench).
// Triggers: companion CLI, plus an opt-in docked auto-check when WiFi
// comes up (flag availability; auto-apply only if enabled). Never from
// a mesh/channel message: a channel-key holder must not push firmware.
// The manifest must carry a valid Ed25519 signature from the configured
// update public key, and the downloaded image must match the signed
// size + SHA-256 before it is written to the inactive OTA slot. The
// previous slot is left intact for `update rollback`.
#include <cstdint>

namespace fwupdate_esp32 {

struct WifiNetwork {
  const char* ssid = "";
  const char* pwd = "";
};

struct Config {
  const char* manifest_url;   // http(s) URL of the manifest text file
  const char* pubkey_hex;     // 64 hex chars, Ed25519 public key
  const char* wifi_ssid;      // slot 1; may be empty if WiFi is already connected
  const char* wifi_pwd;
  WifiNetwork wifi_networks[4];  // all saved networks, slot order
  const char* current_version;
  bool auto_check = true;
  bool auto_apply = false;
  bool url_is_default = false;
};

void status(const Config& cfg, char* reply, int reply_size);
bool check(const Config& cfg, char* reply, int reply_size);
bool apply(const Config& cfg, bool force, char* reply, int reply_size);
bool rollback(char* reply, int reply_size);
// Spawn a background docked check (copies cfg strings). No-op if an
// update operation is already running. Applies only when cfg.auto_apply.
void spawnAutoCheck(const Config& cfg);
bool busy();
// Call once early in setup(): if the running image is pending verification,
// mark it valid so a bootloader with rollback enabled keeps it.
void markRunningImageValid();

} // namespace fwupdate_esp32
