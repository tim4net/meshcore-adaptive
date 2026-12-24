#include <gtest/gtest.h>

#include <cstring>

#include "../../src/helpers/WifiCloneSeal.h"

using namespace wifi_clone;

namespace {

// Fixed stand-ins for the ECDH shared secret and identity pubkeys; the seal
// layer only needs 32 opaque bytes for each (ECDH itself is the existing
// LocalIdentity::calcSharedSecret, exercised on-device).
struct Fixture {
  uint8_t shared[32];
  uint8_t src[32];
  uint8_t dst[32];
  uint8_t salt[kSaltLen];
  Fixture() {
    for (int i = 0; i < 32; i++) {
      shared[i] = uint8_t(0xA0 + i);
      src[i] = uint8_t(i);
      dst[i] = uint8_t(0x40 + i);
    }
    for (int i = 0; i < kSaltLen; i++) salt[i] = uint8_t(0x70 + i);
  }
  Payload sample() {
    Payload p;
    p.wifi_enabled = 1;
    p.count = 2;
    p.nets[0].slot = 0;
    strcpy(p.nets[0].ssid, "ExampleNet");
    strcpy(p.nets[0].pwd, "correct horse battery staple");
    p.nets[1].slot = 2;
    strcpy(p.nets[1].ssid, "Guest Net");
    p.nets[1].pwd[0] = 0;  // open network
    return p;
  }
};

}  // namespace

TEST(WifiClonePrimitives, Sha256KnownVector) {
  uint8_t h[32];
  detail::sha256(h, reinterpret_cast<const uint8_t*>("abc"), 3);
  const char* expect =
      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
  char hex[65];
  for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", h[i]);
  EXPECT_STREQ(expect, hex);
}

TEST(WifiClonePrimitives, HmacSha256Rfc4231) {
  uint8_t key[20];
  memset(key, 0x0b, sizeof(key));
  uint8_t mac[32];
  detail::hmacSha256(mac, key, sizeof(key),
                     reinterpret_cast<const uint8_t*>("Hi There"), 8);
  char hex[65];
  for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", mac[i]);
  EXPECT_STREQ("b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32"
               "cff7",
               hex);
}

TEST(WifiClonePrimitives, ChaCha20KeystreamMatchesReference) {
  // Cross-checked against OpenSSL chacha20, key 00..1f, zero nonce/counter.
  uint8_t key[32], nonce[12] = {0}, data[64] = {0};
  for (int i = 0; i < 32; i++) key[i] = uint8_t(i);
  detail::chacha20Xor(key, nonce, data, sizeof(data));
  char hex[129];
  for (int i = 0; i < 64; i++) sprintf(hex + i * 2, "%02x", data[i]);
  EXPECT_STREQ("39fd2b7dd9c5196a8dbd0377b8dc4a498a35d86fbcde6accb2cc7d4cd8ea"
               "24922b23cce7a26023ab3f0eef693ac87f64258235eab1f7a32dc22762a048"
               "5b410c",
               hex);
}

TEST(WifiClone, RoundtripPreservesSlotsAndEnabled) {
  Fixture f;
  Payload in = f.sample();
  uint8_t blob[kMaxBlob];
  int n = seal(f.shared, f.src, f.dst, f.salt, in, blob, sizeof(blob));
  ASSERT_GT(n, 0);
  // Password/SSID must not appear anywhere in the blob.
  auto contains = [&](const char* needle) {
    int m = int(strlen(needle));
    for (int i = 0; i + m <= n; i++)
      if (memcmp(blob + i, needle, m) == 0) return true;
    return false;
  };
  EXPECT_FALSE(contains("correct horse"));
  EXPECT_FALSE(contains("ExampleNet"));

  Payload out;
  uint8_t src_out[32];
  ASSERT_TRUE(open(f.shared, f.dst, blob, n, out, src_out));
  EXPECT_EQ(0, memcmp(src_out, f.src, 32));
  EXPECT_EQ(1, out.wifi_enabled);
  ASSERT_EQ(2, out.count);
  EXPECT_EQ(0, out.nets[0].slot);
  EXPECT_STREQ("ExampleNet", out.nets[0].ssid);
  EXPECT_STREQ("correct horse battery staple", out.nets[0].pwd);
  EXPECT_EQ(2, out.nets[1].slot);  // slot 3 preserved, not compacted
  EXPECT_STREQ("Guest Net", out.nets[1].ssid);
  EXPECT_STREQ("", out.nets[1].pwd);
}

TEST(WifiClone, WrongSharedSecretFails) {
  Fixture f;
  uint8_t blob[kMaxBlob];
  int n = seal(f.shared, f.src, f.dst, f.salt, f.sample(), blob, sizeof(blob));
  ASSERT_GT(n, 0);
  uint8_t wrong[32];
  memcpy(wrong, f.shared, 32);
  wrong[0] ^= 1;  // a different device pair derives a different secret
  Payload out;
  EXPECT_FALSE(open(wrong, f.dst, blob, n, out, nullptr));
}

TEST(WifiClone, WrongTargetFails) {
  Fixture f;
  uint8_t blob[kMaxBlob];
  int n = seal(f.shared, f.src, f.dst, f.salt, f.sample(), blob, sizeof(blob));
  ASSERT_GT(n, 0);
  uint8_t other_dst[32];
  memcpy(other_dst, f.dst, 32);
  other_dst[0] ^= 1;
  Payload out;
  EXPECT_FALSE(open(f.shared, other_dst, blob, n, out, nullptr));
}

TEST(WifiClone, TamperAnywhereFails) {
  Fixture f;
  uint8_t blob[kMaxBlob];
  int n = seal(f.shared, f.src, f.dst, f.salt, f.sample(), blob, sizeof(blob));
  ASSERT_GT(n, 0);
  // Flip one bit in magic, source pubkey, salt, ciphertext, and tag.
  const int spots[] = {0, 5, 4 + kPubKeyLen + 1, kHeaderLen + 2, n - 1};
  for (int spot : spots) {
    uint8_t bad[kMaxBlob];
    memcpy(bad, blob, n);
    bad[spot] ^= 0x01;
    Payload out;
    EXPECT_FALSE(open(f.shared, f.dst, bad, n, out, nullptr)) << "spot " << spot;
  }
  Payload out;
  EXPECT_FALSE(open(f.shared, f.dst, blob, n - 1, out, nullptr));  // truncated
  EXPECT_FALSE(open(f.shared, f.dst, blob, 10, out, nullptr));
}

TEST(WifiClone, FreshSaltChangesBlob) {
  Fixture f;
  uint8_t a[kMaxBlob], b[kMaxBlob];
  int na = seal(f.shared, f.src, f.dst, f.salt, f.sample(), a, sizeof(a));
  f.salt[0] ^= 1;
  int nb = seal(f.shared, f.src, f.dst, f.salt, f.sample(), b, sizeof(b));
  ASSERT_EQ(na, nb);
  EXPECT_NE(0, memcmp(a, b, na));  // no deterministic-blob equality leak
  char ha[33], hb[33];
  blobHashHex(a, na, ha);
  blobHashHex(b, nb, hb);
  EXPECT_STRNE(ha, hb);  // replay fingerprint differs per export
}

TEST(WifiClone, MaxSizePayloadFitsChunkBudget) {
  Fixture f;
  Payload p;
  p.wifi_enabled = 1;
  p.count = 4;
  for (int i = 0; i < 4; i++) {
    p.nets[i].slot = uint8_t(i);
    memset(p.nets[i].ssid, 's', kMaxSsid);
    p.nets[i].ssid[kMaxSsid] = 0;
    memset(p.nets[i].pwd, 'p', kMaxPwd);
    p.nets[i].pwd[kMaxPwd] = 0;
  }
  uint8_t blob[kMaxBlob];
  int n = seal(f.shared, f.src, f.dst, f.salt, p, blob, sizeof(blob));
  ASSERT_EQ(kMaxBlob, n);
  char b64[kMaxB64 + 1];
  int blen = b64Encode(blob, n, b64, sizeof(b64));
  ASSERT_EQ(kMaxB64, blen);
  int parts = (blen + kChunkB64 - 1) / kChunkB64;
  EXPECT_LE(parts, kMaxParts);
  EXPECT_LE(parts, 6);
  // Chunk command/reply lines stay inside the 166-byte CLI reply buffer
  // and the 176-byte companion frame.
  EXPECT_LE(2 + 4 + kChunkB64, 166);          // "> i/n <chunk>"
  EXPECT_LE(16 + 4 + kChunkB64, 174);         // "set wifi.import i/n <chunk>"
  Payload out;
  ASSERT_TRUE(open(f.shared, f.dst, blob, n, out, nullptr));
  EXPECT_EQ(4, out.count);
  EXPECT_EQ(kMaxPwd, int(strlen(out.nets[3].pwd)));
}

TEST(WifiClone, Base64RoundtripAndStrictDecode) {
  uint8_t in[100];
  for (int i = 0; i < 100; i++) in[i] = uint8_t(i * 37 + 5);
  char enc[200];
  int elen = b64Encode(in, 100, enc, sizeof(enc));
  ASSERT_GT(elen, 0);
  uint8_t dec[100];
  ASSERT_EQ(100, b64Decode(enc, elen, dec, sizeof(dec)));
  EXPECT_EQ(0, memcmp(in, dec, 100));
  EXPECT_EQ(0, b64Decode("abc", 3, dec, sizeof(dec)));       // not multiple of 4
  EXPECT_EQ(0, b64Decode("ab$=", 4, dec, sizeof(dec)));      // bad alphabet
  EXPECT_EQ(0, b64Decode("a===", 4, dec, sizeof(dec)));      // bad padding
  EXPECT_EQ(0, b64Decode(enc, elen, dec, 10));               // output too small
}

TEST(WifiClone, RejectsBadPayloads) {
  Fixture f;
  uint8_t blob[kMaxBlob];
  Payload p = f.sample();
  p.count = 0;
  EXPECT_EQ(0, seal(f.shared, f.src, f.dst, f.salt, p, blob, sizeof(blob)));
  p = f.sample();
  p.nets[1].slot = 0;  // duplicate slot
  EXPECT_EQ(0, seal(f.shared, f.src, f.dst, f.salt, p, blob, sizeof(blob)));
  p = f.sample();
  p.nets[0].ssid[0] = 0;  // empty SSID
  EXPECT_EQ(0, seal(f.shared, f.src, f.dst, f.salt, p, blob, sizeof(blob)));
}

TEST(WifiClonePrimitives, Sha256PaddingBoundaries) {
  // Lengths around the 55/56/64-byte padding edge; data[i] = i*7+3.
  const struct { int n; const char* hex; } cases[] = {
      {0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      {55, "e7313d333c272e639f790978283f9eb392e843d0f29b7016828bb1daa4aac70b"},
      {56, "4324d65f3c103567f5589c710bc08f8523f929a9272e3af36fc968e52abc6c27"},
      {63, "81c80242132f230c3bd41b3e63bbcff16107339549214a99614ff26664625055"},
      {64, "39e3d7b6b5d075d37d053ad89b24b41bef4f3c29760c84447cab3f3be1882241"},
      {65, "aacca6ff74fdbb296d165a45cecfa04e5127bc008770fbbdd48006f2d2fae95e"},
      {119, "9ce7368e4daf32341631b492e80359dc9f594b48453cd0dd5bf0b19279cc177e"},
  };
  for (const auto& c : cases) {
    uint8_t data[119];
    for (int i = 0; i < c.n; i++) data[i] = uint8_t(i * 7 + 3);
    uint8_t h[32];
    detail::sha256(h, data, c.n);
    char hex[65];
    for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", h[i]);
    EXPECT_STREQ(c.hex, hex) << "len " << c.n;
  }
}

TEST(WifiClonePrimitives, ChaCha20MultiBlockNonzeroNonce) {
  // Cross-checked against OpenSSL chacha20, key 00..1f, nonce 00..0b,
  // counter 0, 200 zero bytes (spans 4 blocks; catches counter errors
  // a single-block vector cannot).
  uint8_t key[32], nonce[12], data[200] = {0};
  for (int i = 0; i < 32; i++) key[i] = uint8_t(i);
  for (int i = 0; i < 12; i++) nonce[i] = uint8_t(i);
  detail::chacha20Xor(key, nonce, data, sizeof(data));
  char hex[401];
  for (int i = 0; i < 200; i++) sprintf(hex + i * 2, "%02x", data[i]);
  EXPECT_STREQ(
      "103af111c18b549d39248fb07d60c29a95d1db88d892f7b4af709a5fd47a9e4bd"
      "5ff9a658dd52c708bef1f0f622b3747040fa3551300b1f293150a88620d5fed89"
      "fb08002917a540b7833ff3981d0e63c970b2e75174adb9e6972fc575c0a63cec8"
      "02cf3e61eb198373276d865948f237e84a974fd28b89b12b8d907904f9ed67978"
      "bccde5142ce9c4164dbc187cdcf1dade47326f6af03e0e57f00ed87d02bf4dde6"
      "cf3f7d927f4b15bf3b7a291b780e96f5638895d40f84f6d34df793fbf46a166c"
      "3bda933df6c",
      hex);
}

TEST(WifiClone, ZeroSharedSecretRejectedBothDirections) {
  // Small-order peer pubkey => all-zero ECDH secret, known to everyone.
  Fixture f;
  uint8_t zero[32] = {0};
  uint8_t blob[kMaxBlob];
  EXPECT_EQ(0, seal(zero, f.src, f.dst, f.salt, f.sample(), blob, sizeof(blob)));
  int n = seal(f.shared, f.src, f.dst, f.salt, f.sample(), blob, sizeof(blob));
  ASSERT_GT(n, 0);
  Payload out;
  EXPECT_FALSE(open(zero, f.dst, blob, n, out, nullptr));
  EXPECT_TRUE(isZeroSecret(zero));
  EXPECT_FALSE(isZeroSecret(f.shared));
}

TEST(WifiClone, SealRejectsControlCharsLikeOpen) {
  Fixture f;
  uint8_t blob[kMaxBlob];
  Payload p = f.sample();
  p.nets[0].ssid[3] = 0x01;
  EXPECT_EQ(0, seal(f.shared, f.src, f.dst, f.salt, p, blob, sizeof(blob)));
  p = f.sample();
  p.nets[0].pwd[2] = 0x1f;
  EXPECT_EQ(0, seal(f.shared, f.src, f.dst, f.salt, p, blob, sizeof(blob)));
}

TEST(WifiClone, TamperEveryByteFails) {
  Fixture f;
  uint8_t blob[kMaxBlob];
  int n = seal(f.shared, f.src, f.dst, f.salt, f.sample(), blob, sizeof(blob));
  ASSERT_GT(n, 0);
  for (int spot = 0; spot < n; spot++) {
    uint8_t bad[kMaxBlob];
    memcpy(bad, blob, n);
    bad[spot] ^= 0x40;
    Payload out;
    EXPECT_FALSE(open(f.shared, f.dst, bad, n, out, nullptr)) << "spot " << spot;
  }
}

TEST(WifiClone, FingerprintRingRemembersRecentBlobs) {
  char ring[kFingerprintRingChars + 1] = {0};
  char hashes[10][33];
  for (int i = 0; i < 10; i++) {
    memset(hashes[i], 'a' + i, 32);
    hashes[i][32] = 0;
  }
  // Legacy single-fingerprint prefs value loads as a ring of one.
  strcpy(ring, hashes[0]);
  EXPECT_TRUE(fingerprintSeen(ring, hashes[0]));
  EXPECT_FALSE(fingerprintSeen(ring, hashes[1]));
  for (int i = 1; i < 10; i++)
    fingerprintRemember(ring, sizeof(ring), hashes[i]);
  EXPECT_EQ(kFingerprintRing * 32, int(strlen(ring)));
  for (int i = 2; i < 10; i++) EXPECT_TRUE(fingerprintSeen(ring, hashes[i]));
  EXPECT_FALSE(fingerprintSeen(ring, hashes[0]));  // aged out
  EXPECT_FALSE(fingerprintSeen(ring, hashes[1]));
  // A, B, A replay is caught while both are in the ring.
  char ring2[kFingerprintRingChars + 1] = {0};
  fingerprintRemember(ring2, sizeof(ring2), hashes[0]);
  fingerprintRemember(ring2, sizeof(ring2), hashes[1]);
  EXPECT_TRUE(fingerprintSeen(ring2, hashes[0]));
}

TEST(WifiClone, SaltCounterMixGuaranteesUniqueness) {
  // Even if the RNG repeats exactly, consecutive counters give
  // different salts (and therefore different keys/nonces).
  uint8_t a[kSaltLen], b[kSaltLen];
  memset(a, 0x5a, sizeof(a));
  memcpy(b, a, sizeof(b));
  mixCounterIntoSalt(a, 41);
  mixCounterIntoSalt(b, 42);
  EXPECT_NE(0, memcmp(a, b, kSaltLen));
  uint8_t c[kSaltLen];
  memset(c, 0x5a, sizeof(c));
  mixCounterIntoSalt(c, 41 + 256);  // differs in byte 1, not just byte 0
  EXPECT_NE(0, memcmp(a, c, kSaltLen));
}

TEST(WifiClone, Base64RejectsNonCanonicalTrailingBits) {
  uint8_t dec[8];
  // "AB==" has nonzero unused bits in B; canonical form is "AA==".
  EXPECT_EQ(0, b64Decode("AB==", 4, dec, sizeof(dec)));
  EXPECT_EQ(1, b64Decode("AA==", 4, dec, sizeof(dec)));
  // "AAB=" nonzero unused bits in B; canonical is "AAA=".
  EXPECT_EQ(0, b64Decode("AAB=", 4, dec, sizeof(dec)));
  EXPECT_EQ(2, b64Decode("AAA=", 4, dec, sizeof(dec)));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
