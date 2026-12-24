#pragma once
// Pure logic for signed firmware updates (meshcore-adaptive).
// No platform dependencies: manifest parsing, version compare, hex decode,
// and the canonical payload that the Ed25519 signature covers.
// Manifest format (text, one key=value per line):
//   version=v1.19.0-adaptive.2
//   size=1234567
//   sha256=<64 hex chars, of the .bin>
//   url=http://host/path/firmware.bin
//   sig=<128 hex chars, Ed25519 over canonicalPayload()>
#include <cstdint>
#include <cstring>
#include <cstdlib>

namespace fwupdate {

struct Manifest {
  char version[32] = {0};
  uint32_t size = 0;
  char sha256_hex[65] = {0};
  char url[160] = {0};
  char sig_hex[129] = {0};
  bool valid = false;
};

inline bool isHexStr(const char* s, size_t len) {
  if (strlen(s) != len) return false;
  for (size_t i = 0; i < len; i++) {
    char c = s[i];
    bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    if (!ok) return false;
  }
  return true;
}

inline int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

inline bool hexDecode(const char* hex, uint8_t* out, size_t out_len) {
  if (strlen(hex) != out_len * 2) return false;
  for (size_t i = 0; i < out_len; i++) {
    int hi = hexVal(hex[2 * i]), lo = hexVal(hex[2 * i + 1]);
    if (hi < 0 || lo < 0) return false;
    out[i] = (uint8_t)((hi << 4) | lo);
  }
  return true;
}

inline void copyField(char* dst, size_t dst_size, const char* src, size_t len) {
  if (len >= dst_size) len = dst_size - 1;
  memcpy(dst, src, len);
  dst[len] = 0;
}

// Parse manifest text. Returns true only if every required field is present
// and well-formed. Unknown keys are ignored.
inline bool parseManifest(const char* text, Manifest& m) {
  m = Manifest();
  const char* p = text;
  while (*p) {
    const char* eol = strchr(p, '\n');
    size_t line_len = eol ? (size_t)(eol - p) : strlen(p);
    while (line_len > 0 && (p[line_len - 1] == '\r' || p[line_len - 1] == ' ')) line_len--;
    const char* eq = (const char*)memchr(p, '=', line_len);
    if (eq && eq > p) {
      size_t key_len = (size_t)(eq - p);
      const char* val = eq + 1;
      size_t val_len = line_len - key_len - 1;
      if (key_len == 7 && memcmp(p, "version", 7) == 0) copyField(m.version, sizeof(m.version), val, val_len);
      else if (key_len == 4 && memcmp(p, "size", 4) == 0) {
        char buf[16]; copyField(buf, sizeof(buf), val, val_len);
        m.size = (uint32_t)strtoul(buf, nullptr, 10);
      }
      else if (key_len == 6 && memcmp(p, "sha256", 6) == 0) copyField(m.sha256_hex, sizeof(m.sha256_hex), val, val_len);
      else if (key_len == 3 && memcmp(p, "url", 3) == 0) copyField(m.url, sizeof(m.url), val, val_len);
      else if (key_len == 3 && memcmp(p, "sig", 3) == 0) copyField(m.sig_hex, sizeof(m.sig_hex), val, val_len);
    }
    if (!eol) break;
    p = eol + 1;
  }
  m.valid = m.version[0] && m.size > 0 && m.url[0] &&
            isHexStr(m.sha256_hex, 64) && isHexStr(m.sig_hex, 128) &&
            (strncmp(m.url, "http://", 7) == 0 || strncmp(m.url, "https://", 8) == 0);
  return m.valid;
}

// Canonical bytes covered by the signature. Must match tools/firmware_update_sign.py.
inline size_t canonicalPayload(const Manifest& m, char* out, size_t out_size) {
  // meshcore-adaptive-update-v1\n<version>\n<size>\n<sha256 lower>\n<url>\n
  size_t n = 0;
  auto append = [&](const char* s) {
    size_t l = strlen(s);
    if (n + l < out_size) { memcpy(out + n, s, l); n += l; }
  };
  append("meshcore-adaptive-update-v1\n");
  append(m.version); append("\n");
  char num[16];
  // small itoa to avoid printf dependency differences
  uint32_t v = m.size; int i = 0;
  if (v == 0) num[i++] = '0';
  char rev[16]; int r = 0;
  while (v > 0) { rev[r++] = (char)('0' + (v % 10)); v /= 10; }
  while (r > 0) num[i++] = rev[--r];
  num[i] = 0;
  append(num); append("\n");
  char lower[65];
  for (int k = 0; k < 64; k++) {
    char c = m.sha256_hex[k];
    lower[k] = (c >= 'A' && c <= 'F') ? (char)(c - 'A' + 'a') : c;
  }
  lower[64] = 0;
  append(lower); append("\n");
  append(m.url); append("\n");
  if (n < out_size) out[n] = 0;
  return n;
}

// Default manifest location: the latest GitHub release of
// tim4net/meshcore-adaptive, per build variant so a BLE node can never
// fetch a WiFi/USB image. releases/latest/download redirects to the
// newest non-prerelease release asset of that name.
inline bool defaultManifestUrl(const char* variant, char* out, size_t out_size) {
  if (!variant || !variant[0] || !out || out_size == 0) return false;
  for (const char* p = variant; *p; p++) {
    bool ok = (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_';
    if (!ok) return false;
  }
  const char* prefix =
      "https://github.com/tim4net/meshcore-adaptive/releases/latest/download/manifest-";
  const char* suffix = ".txt";
  size_t need = strlen(prefix) + strlen(variant) + strlen(suffix) + 1;
  if (need > out_size) return false;
  strcpy(out, prefix);
  strcat(out, variant);
  strcat(out, suffix);
  return true;
}

// Compare dotted numeric versions, ignoring a leading v and any suffix after
// the last numeric component except a trailing .N / -adaptive.N build number.
// "v1.19.0" < "v1.19.0-adaptive.1" < "v1.19.0-adaptive.2" < "v1.20.0".
// Returns -1, 0, 1.
inline int compareVersions(const char* a, const char* b) {
  auto nextNum = [](const char*& p) -> long {
    while (*p && (*p < '0' || *p > '9')) p++;
    if (!*p) return -1;
    long v = 0;
    while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); p++; }
    return v;
  };
  const char* pa = a; const char* pb = b;
  for (int i = 0; i < 8; i++) {
    long na = nextNum(pa), nb = nextNum(pb);
    if (na < 0 && nb < 0) return 0;
    if (na < 0) na = 0;
    if (nb < 0) nb = 0;
    if (na != nb) return na < nb ? -1 : 1;
  }
  return 0;
}

} // namespace fwupdate
