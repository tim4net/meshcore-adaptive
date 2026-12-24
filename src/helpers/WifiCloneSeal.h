#pragma once

// Sealed WiFi provisioning ("wifi clone"): one companion device exports its
// saved WiFi networks in a blob sealed to another device's MeshCore identity
// public key; only that device can open it (with its identity private key,
// on-device). The host relaying the blob over the CLI only ever sees opaque
// base64 -- passwords are never plaintext off-device.
//
// Crypto, all from primitives already trusted in this tree or standard
// public-domain constructions implemented here so native tests exercise the
// exact device code (the native test mocks for the Crypto library are fake):
//   * Key agreement: existing LocalIdentity::calcSharedSecret() -- Ed25519
//     identity keys transposed to X25519 ECDH (lib/ed25519 key_exchange).
//     Static-static: the blob is implicitly authenticated as coming from the
//     holder of the source identity (only source or target can produce a
//     valid tag), and only the target (or source) can open it. There is no
//     forward secrecy: later compromise of either identity private key opens
//     previously captured blobs. Treat blobs as sensitive in transit/storage.
//   * KDF: SHA-256 with domain separation over (shared secret, random salt,
//     source pubkey, target pubkey), separate keys for encryption and MAC.
//   * Cipher: ChaCha20 (RFC 8439), key from KDF, nonce = first 12 salt
//     bytes (the KDF key is already unique per salt).
//   * Authentication: encrypt-then-MAC, HMAC-SHA-256 truncated to 16 bytes
//     over header + ciphertext, constant-time compare. (MeshCore packet
//     crypto truncates its MAC to CIPHER_MAC_SIZE=2 bytes, far too weak
//     here, so this does not reuse Utils::encryptThenMAC.)
//
// Blob layout (binary, base64 on the CLI):
//   magic "WCL1" | source pubkey (32) | salt (16) | ciphertext | tag (16)
// Plaintext layout:
//   version (1) | wifi_enabled (1) | count (1) |
//   per network: slot (1) | ssid_len (1) | pwd_len (1) | ssid | pwd
// Only non-empty slots are carried; import writes those slots and leaves
// the target's other slots untouched (clearing a slot does not propagate).
//
// Replay: a captured blob re-imported to the same target would re-apply the
// same credentials (possibly reverting a later change). The CLI layer
// records the fingerprints of the last few imported blobs in prefs and
// rejects an exact replay; re-exporting produces a fresh salt and a new
// blob, so legitimate re-provisioning still works. A prefs reset or a
// downgrade to firmware that drops the fingerprint key on save loses
// this guard (documented residual).
//
// Source authentication is weak by construction: the tag proves the blob
// was sealed by whoever holds the private key matching the source pubkey
// in the header, but that pubkey is chosen by the sealer and anyone can
// generate a keypair and seal to a target (its pubkey is public). Import
// therefore reports the source fingerprint for the operator to compare
// against the intended source device; it does not by itself prove the
// blob came from that device. The CLI layer additionally restricts
// export/import to local interfaces (USB/BLE/serial), never the
// unauthenticated TCP/Ethernet companion port or mesh-remote CLI.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace wifi_clone {

constexpr int kMaxSlots = 4;
constexpr int kMaxSsid = 32;
constexpr int kMaxPwd = 63;
constexpr int kPubKeyLen = 32;
constexpr int kSaltLen = 16;
constexpr int kTagLen = 16;
constexpr int kHeaderLen = 4 + kPubKeyLen + kSaltLen;  // magic|src|salt
constexpr int kMaxPlain = 3 + kMaxSlots * (3 + kMaxSsid + kMaxPwd);
constexpr int kMaxBlob = kHeaderLen + kMaxPlain + kTagLen;
constexpr int kMaxB64 = ((kMaxBlob + 2) / 3) * 4;
// Base64 chars per CLI chunk: fits the 166-byte CLI reply buffer and the
// 176-byte companion frame with the command prefix, with room to spare.
constexpr int kChunkB64 = 120;
constexpr int kMaxParts = (kMaxB64 + kChunkB64 - 1) / kChunkB64;

struct Network {
  uint8_t slot = 0;  // 0..3
  char ssid[kMaxSsid + 1] = {0};
  char pwd[kMaxPwd + 1] = {0};  // empty = open network
};

struct Payload {
  uint8_t wifi_enabled = 0;
  uint8_t count = 0;  // 1..kMaxSlots
  Network nets[kMaxSlots];
};

inline void wipe(void* p, size_t n) {
  volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
  while (n--) *v++ = 0;
}

namespace detail {

// --- SHA-256 (FIPS 180-4) ---
struct Sha256 {
  uint32_t h[8];
  uint64_t len = 0;
  uint8_t buf[64];
  size_t buflen = 0;

  Sha256() { reset(); }
  void reset() {
    h[0] = 0x6a09e667; h[1] = 0xbb67ae85; h[2] = 0x3c6ef372; h[3] = 0xa54ff53a;
    h[4] = 0x510e527f; h[5] = 0x9b05688c; h[6] = 0x1f83d9ab; h[7] = 0x5be0cd19;
    len = 0; buflen = 0;
  }
  static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
  void block(const uint8_t* p) {
    static const uint32_t K[64] = {
      0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
      0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
      0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
      0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
      0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
      0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
      0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
      0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
      w[i] = (uint32_t(p[i*4]) << 24) | (uint32_t(p[i*4+1]) << 16) |
             (uint32_t(p[i*4+2]) << 8) | uint32_t(p[i*4+3]);
    for (int i = 16; i < 64; i++) {
      uint32_t s0 = rotr(w[i-15], 7) ^ rotr(w[i-15], 18) ^ (w[i-15] >> 3);
      uint32_t s1 = rotr(w[i-2], 17) ^ rotr(w[i-2], 19) ^ (w[i-2] >> 10);
      w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
    for (int i = 0; i < 64; i++) {
      uint32_t S1 = rotr(e,6) ^ rotr(e,11) ^ rotr(e,25);
      uint32_t ch = (e & f) ^ (~e & g);
      uint32_t t1 = hh + S1 + ch + K[i] + w[i];
      uint32_t S0 = rotr(a,2) ^ rotr(a,13) ^ rotr(a,22);
      uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      uint32_t t2 = S0 + maj;
      hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    wipe(w, sizeof(w));
  }
  void update(const uint8_t* p, size_t n) {
    len += n;
    while (n) {
      size_t take = 64 - buflen;
      if (take > n) take = n;
      memcpy(buf + buflen, p, take);
      buflen += take; p += take; n -= take;
      if (buflen == 64) { block(buf); buflen = 0; }
    }
  }
  void finish(uint8_t out[32]) {
    uint64_t bits = len * 8;
    uint8_t pad = 0x80;
    update(&pad, 1);
    pad = 0;
    while (buflen != 56) update(&pad, 1);
    uint8_t lb[8];
    for (int i = 0; i < 8; i++) lb[i] = uint8_t(bits >> (56 - 8 * i));
    // feed length without counting it: buflen is 56, block completes at 64
    memcpy(buf + 56, lb, 8);
    block(buf);
    for (int i = 0; i < 8; i++) {
      out[i*4] = uint8_t(h[i] >> 24); out[i*4+1] = uint8_t(h[i] >> 16);
      out[i*4+2] = uint8_t(h[i] >> 8); out[i*4+3] = uint8_t(h[i]);
    }
    wipe(this, sizeof(*this));
  }
};

inline void sha256(uint8_t out[32], const uint8_t* p, size_t n) {
  Sha256 s; s.update(p, n); s.finish(out);
}

inline void hmacSha256(uint8_t out[32], const uint8_t* key, size_t key_len,
                       const uint8_t* p, size_t n) {
  uint8_t k[64] = {0};
  if (key_len > 64) sha256(k, key, key_len);
  else memcpy(k, key, key_len);
  uint8_t pad[64];
  Sha256 s;
  for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36;
  s.update(pad, 64); s.update(p, n);
  uint8_t inner[32]; s.finish(inner);
  s.reset();
  for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c;
  s.update(pad, 64); s.update(inner, 32);
  s.finish(out);
  wipe(k, sizeof(k)); wipe(pad, sizeof(pad)); wipe(inner, sizeof(inner));
}

// --- ChaCha20 (RFC 8439), 32-byte key, 12-byte nonce, counter from 0 ---
inline void chacha20Xor(const uint8_t key[32], const uint8_t nonce[12],
                        uint8_t* data, size_t n) {
  auto load32 = [](const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
           (uint32_t(p[3]) << 24);
  };
  uint32_t st[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574};
  for (int i = 0; i < 8; i++) st[4 + i] = load32(key + 4 * i);
  st[12] = 0;
  for (int i = 0; i < 3; i++) st[13 + i] = load32(nonce + 4 * i);
  auto qr = [](uint32_t& a, uint32_t& b, uint32_t& c, uint32_t& d) {
    a += b; d ^= a; d = (d << 16) | (d >> 16);
    c += d; b ^= c; b = (b << 12) | (b >> 20);
    a += b; d ^= a; d = (d << 8) | (d >> 24);
    c += d; b ^= c; b = (b << 7) | (b >> 25);
  };
  size_t off = 0;
  while (off < n) {
    uint32_t w[16];
    memcpy(w, st, sizeof(w));
    for (int r = 0; r < 10; r++) {
      qr(w[0], w[4], w[8], w[12]);  qr(w[1], w[5], w[9], w[13]);
      qr(w[2], w[6], w[10], w[14]); qr(w[3], w[7], w[11], w[15]);
      qr(w[0], w[5], w[10], w[15]); qr(w[1], w[6], w[11], w[12]);
      qr(w[2], w[7], w[8], w[13]);  qr(w[3], w[4], w[9], w[14]);
    }
    uint8_t ks[64];
    for (int i = 0; i < 16; i++) {
      uint32_t v = w[i] + st[i];
      ks[i*4] = uint8_t(v); ks[i*4+1] = uint8_t(v >> 8);
      ks[i*4+2] = uint8_t(v >> 16); ks[i*4+3] = uint8_t(v >> 24);
    }
    size_t take = n - off;
    if (take > 64) take = 64;
    for (size_t i = 0; i < take; i++) data[off + i] ^= ks[i];
    wipe(ks, sizeof(ks));
    wipe(w, sizeof(w));
    off += take;
    st[12]++;
  }
  wipe(st, sizeof(st));  // st holds the raw encryption key
}

inline void deriveKey(uint8_t out[32], const char* domain,
                      const uint8_t shared[32], const uint8_t salt[kSaltLen],
                      const uint8_t src[kPubKeyLen], const uint8_t dst[kPubKeyLen]) {
  Sha256 s;
  s.update(reinterpret_cast<const uint8_t*>(domain), strlen(domain));
  s.update(shared, 32);
  s.update(salt, kSaltLen);
  s.update(src, kPubKeyLen);
  s.update(dst, kPubKeyLen);
  s.finish(out);
}

inline bool ctEqual(const uint8_t* a, const uint8_t* b, size_t n) {
  uint8_t diff = 0;
  for (size_t i = 0; i < n; i++) diff |= a[i] ^ b[i];
  return diff == 0;
}

}  // namespace detail

// An all-zero shared secret means the peer public key was a small-order
// point (e.g. all-zero or identity encoding): the ECDH result is then
// known to everyone and the blob would be decryptable by any captor.
// Reject it in both directions (RFC 7748 contributory-behaviour check).
inline bool isZeroSecret(const uint8_t shared[32]) {
  uint8_t acc = 0;
  for (int i = 0; i < 32; i++) acc |= shared[i];
  return acc == 0;
}

// Mix a persistent, monotonically increasing export counter into a
// random salt. Salt uniqueness is load-bearing (static-static ECDH: a
// repeated salt reuses the ChaCha20 key+nonce), and the ESP32 hardware
// RNG is only pseudo-random when the RF subsystem is off, so uniqueness
// must not rest on the RNG alone.
inline void mixCounterIntoSalt(uint8_t salt[kSaltLen], uint32_t counter) {
  for (int i = 0; i < 4; i++) salt[i] ^= uint8_t(counter >> (8 * i));
  salt[4] ^= uint8_t(counter >> 24) ^ 0xA5;  // spread high byte further
}

// Seal `payload` to the target. `shared` is the ECDH shared secret between
// source and target identities; `salt` must be fresh random per export
// (uniqueness, not secrecy). Returns blob length, or 0 on bad input.
inline int seal(const uint8_t shared[32], const uint8_t src_pub[kPubKeyLen],
                const uint8_t dst_pub[kPubKeyLen], const uint8_t salt[kSaltLen],
                const Payload& payload, uint8_t* out, int out_cap) {
  if (isZeroSecret(shared)) return 0;
  if (payload.count < 1 || payload.count > kMaxSlots) return 0;
  uint8_t plain[kMaxPlain];
  int plen = 0;
  plain[plen++] = 1;  // format version
  plain[plen++] = payload.wifi_enabled ? 1 : 0;
  plain[plen++] = payload.count;
  uint8_t seen_slots = 0;
  for (int i = 0; i < payload.count; i++) {
    const Network& net = payload.nets[i];
    size_t slen = strlen(net.ssid);
    size_t pwlen = strlen(net.pwd);
    if (net.slot >= kMaxSlots || slen < 1 || slen > kMaxSsid ||
        pwlen > kMaxPwd || (seen_slots & (1 << net.slot))) {
      wipe(plain, sizeof(plain));
      return 0;
    }
    // Same control-char rule open() enforces, checked here so export
    // fails clearly instead of minting a blob import always rejects.
    for (size_t j = 0; j < slen; j++)
      if (uint8_t(net.ssid[j]) < 0x20) { wipe(plain, sizeof(plain)); return 0; }
    for (size_t j = 0; j < pwlen; j++)
      if (uint8_t(net.pwd[j]) < 0x20) { wipe(plain, sizeof(plain)); return 0; }
    seen_slots |= 1 << net.slot;
    plain[plen++] = net.slot;
    plain[plen++] = uint8_t(slen);
    plain[plen++] = uint8_t(pwlen);
    memcpy(plain + plen, net.ssid, slen); plen += int(slen);
    memcpy(plain + plen, net.pwd, pwlen); plen += int(pwlen);
  }
  int blob_len = kHeaderLen + plen + kTagLen;
  if (out_cap < blob_len) { wipe(plain, sizeof(plain)); return 0; }
  memcpy(out, "WCL1", 4);
  memcpy(out + 4, src_pub, kPubKeyLen);
  memcpy(out + 4 + kPubKeyLen, salt, kSaltLen);
  uint8_t enc_key[32], mac_key[32];
  detail::deriveKey(enc_key, "wifi-clone-v1 enc", shared, salt, src_pub, dst_pub);
  detail::deriveKey(mac_key, "wifi-clone-v1 mac", shared, salt, src_pub, dst_pub);
  memcpy(out + kHeaderLen, plain, plen);
  detail::chacha20Xor(enc_key, salt, out + kHeaderLen, plen);
  uint8_t tag[32];
  detail::hmacSha256(tag, mac_key, 32, out, kHeaderLen + plen);
  memcpy(out + kHeaderLen + plen, tag, kTagLen);
  wipe(plain, sizeof(plain));
  wipe(enc_key, sizeof(enc_key)); wipe(mac_key, sizeof(mac_key));
  wipe(tag, sizeof(tag));
  return blob_len;
}

// Open a blob sealed to this device. `shared` is the ECDH shared secret
// between this device and the source named in the blob header; `dst_pub` is
// this device's own identity pubkey. On success fills `payload` and (if
// non-null) `src_pub_out`. Any tamper / wrong key / malformed input fails.
inline bool open(const uint8_t shared[32], const uint8_t dst_pub[kPubKeyLen],
                 const uint8_t* blob, int blob_len, Payload& payload,
                 uint8_t src_pub_out[kPubKeyLen]) {
  if (isZeroSecret(shared)) return false;
  if (blob_len < kHeaderLen + 3 + kTagLen || blob_len > kMaxBlob) return false;
  if (memcmp(blob, "WCL1", 4) != 0) return false;
  const uint8_t* src_pub = blob + 4;
  const uint8_t* salt = blob + 4 + kPubKeyLen;
  int plen = blob_len - kHeaderLen - kTagLen;
  uint8_t enc_key[32], mac_key[32];
  detail::deriveKey(enc_key, "wifi-clone-v1 enc", shared, salt, src_pub, dst_pub);
  detail::deriveKey(mac_key, "wifi-clone-v1 mac", shared, salt, src_pub, dst_pub);
  uint8_t tag[32];
  detail::hmacSha256(tag, mac_key, 32, blob, kHeaderLen + plen);
  bool tag_ok = detail::ctEqual(tag, blob + kHeaderLen + plen, kTagLen);
  wipe(mac_key, sizeof(mac_key)); wipe(tag, sizeof(tag));
  if (!tag_ok) { wipe(enc_key, sizeof(enc_key)); return false; }
  uint8_t plain[kMaxPlain];
  memcpy(plain, blob + kHeaderLen, plen);
  detail::chacha20Xor(enc_key, salt, plain, plen);
  wipe(enc_key, sizeof(enc_key));
  bool ok = false;
  Payload tmp;
  if (plen >= 3 && plain[0] == 1 && plain[2] >= 1 && plain[2] <= kMaxSlots) {
    tmp.wifi_enabled = plain[1] ? 1 : 0;
    tmp.count = plain[2];
    int pos = 3;
    uint8_t seen_slots = 0;
    ok = true;
    for (int i = 0; i < tmp.count && ok; i++) {
      if (pos + 3 > plen) { ok = false; break; }
      uint8_t slot = plain[pos], slen = plain[pos + 1], pwlen = plain[pos + 2];
      pos += 3;
      if (slot >= kMaxSlots || slen < 1 || slen > kMaxSsid || pwlen > kMaxPwd ||
          (seen_slots & (1 << slot)) || pos + slen + pwlen > plen) {
        ok = false; break;
      }
      seen_slots |= 1 << slot;
      Network& net = tmp.nets[i];
      net.slot = slot;
      memcpy(net.ssid, plain + pos, slen); net.ssid[slen] = 0;
      memcpy(net.pwd, plain + pos + slen, pwlen); net.pwd[pwlen] = 0;
      // SSID/password are C strings in prefs; embedded NUL/control chars
      // would silently truncate, so reject instead of importing a prefix.
      for (int j = 0; j < slen; j++)
        if (uint8_t(net.ssid[j]) < 0x20) ok = false;
      for (int j = 0; j < pwlen; j++)
        if (uint8_t(net.pwd[j]) < 0x20) ok = false;
      pos += slen + pwlen;
    }
    if (pos != plen) ok = false;
  }
  wipe(plain, sizeof(plain));
  if (!ok) { wipe(&tmp, sizeof(tmp)); return false; }
  payload = tmp;
  wipe(&tmp, sizeof(tmp));
  if (src_pub_out) memcpy(src_pub_out, src_pub, kPubKeyLen);
  return true;
}

// Short replay fingerprint of a blob: hex of first 16 bytes of SHA-256.
inline void blobHashHex(const uint8_t* blob, int blob_len, char out[33]) {
  uint8_t h[32];
  detail::sha256(h, blob, size_t(blob_len));
  static const char* hex = "0123456789abcdef";
  for (int i = 0; i < 16; i++) {
    out[i * 2] = hex[h[i] >> 4];
    out[i * 2 + 1] = hex[h[i] & 0x0F];
  }
  out[32] = 0;
}

// Replay fingerprint ring: the prefs value is up to kFingerprintRing
// concatenated 32-char hex fingerprints, newest first. A single stored
// fingerprint (the original format) is a valid ring of one, so prefs
// written by older firmware migrate without conversion.
constexpr int kFingerprintRing = 8;
constexpr int kFingerprintRingChars = kFingerprintRing * 32;

inline bool fingerprintSeen(const char* ring, const char hash_hex[33]) {
  if (!ring) return false;
  size_t len = strlen(ring);
  for (size_t off = 0; off + 32 <= len; off += 32)
    if (memcmp(ring + off, hash_hex, 32) == 0) return true;
  return false;
}

// Prepend hash_hex to the ring in `ring` (capacity ring_cap incl. NUL),
// dropping the oldest entries past kFingerprintRing.
inline void fingerprintRemember(char* ring, int ring_cap,
                                const char hash_hex[33]) {
  char next[kFingerprintRingChars + 1];
  memcpy(next, hash_hex, 32);
  int keep = 0;
  if (ring) {
    size_t len = strlen(ring);
    keep = int(len / 32) * 32;  // whole fingerprints only
    if (keep > (kFingerprintRing - 1) * 32) keep = (kFingerprintRing - 1) * 32;
    memcpy(next + 32, ring, keep);
  }
  int total = 32 + keep;
  if (total > ring_cap - 1) total = (ring_cap - 1) / 32 * 32;
  memcpy(ring, next, total);
  ring[total] = 0;
  wipe(next, sizeof(next));
}

// --- base64 (standard alphabet, padded, strict decode) ---
inline int b64Encode(const uint8_t* in, int in_len, char* out, int out_cap) {
  static const char* alpha =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int out_len = ((in_len + 2) / 3) * 4;
  if (out_cap < out_len + 1) return 0;
  int i = 0, o = 0;
  while (i + 3 <= in_len) {
    uint32_t v = (uint32_t(in[i]) << 16) | (uint32_t(in[i+1]) << 8) | in[i+2];
    out[o++] = alpha[(v >> 18) & 63]; out[o++] = alpha[(v >> 12) & 63];
    out[o++] = alpha[(v >> 6) & 63];  out[o++] = alpha[v & 63];
    i += 3;
  }
  int rem = in_len - i;
  if (rem == 1) {
    uint32_t v = uint32_t(in[i]) << 16;
    out[o++] = alpha[(v >> 18) & 63]; out[o++] = alpha[(v >> 12) & 63];
    out[o++] = '='; out[o++] = '=';
  } else if (rem == 2) {
    uint32_t v = (uint32_t(in[i]) << 16) | (uint32_t(in[i+1]) << 8);
    out[o++] = alpha[(v >> 18) & 63]; out[o++] = alpha[(v >> 12) & 63];
    out[o++] = alpha[(v >> 6) & 63];  out[o++] = '=';
  }
  out[o] = 0;
  return o;
}

inline int b64Decode(const char* in, int in_len, uint8_t* out, int out_cap) {
  if (in_len <= 0 || in_len % 4 != 0) return 0;
  auto val = [](char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
  };
  int pad = 0;
  if (in[in_len - 1] == '=') pad++;
  if (in_len > 1 && in[in_len - 2] == '=') pad++;
  int out_len = (in_len / 4) * 3 - pad;
  if (out_len <= 0 || out_len > out_cap) return 0;
  int o = 0;
  for (int i = 0; i < in_len; i += 4) {
    int v[4];
    for (int j = 0; j < 4; j++) {
      char c = in[i + j];
      if (c == '=') {
        if (i + 4 != in_len || j < 4 - pad) return 0;
        v[j] = 0;
      } else {
        v[j] = val(c);
        if (v[j] < 0) return 0;
      }
    }
    // Canonical encoding only: unused trailing bits must be zero, so a
    // blob has exactly one base64 spelling.
    if (i + 4 == in_len && pad == 1 && (v[2] & 0x03)) return 0;
    if (i + 4 == in_len && pad == 2 && (v[1] & 0x0F)) return 0;
    uint32_t t = (uint32_t(v[0]) << 18) | (uint32_t(v[1]) << 12) |
                 (uint32_t(v[2]) << 6) | uint32_t(v[3]);
    if (o < out_len) out[o++] = uint8_t(t >> 16);
    if (o < out_len) out[o++] = uint8_t(t >> 8);
    if (o < out_len) out[o++] = uint8_t(t);
  }
  return o == out_len ? out_len : 0;
}

}  // namespace wifi_clone
