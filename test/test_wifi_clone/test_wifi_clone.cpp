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

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
