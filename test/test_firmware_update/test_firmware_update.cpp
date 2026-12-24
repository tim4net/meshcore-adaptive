#include <gtest/gtest.h>
#include <cstring>
#include "../../src/helpers/FirmwareUpdateLogic.h"

using namespace fwupdate;

static const char* kManifest =
    "version=v1.19.0-adaptive.3\n"
    "size=1234567\n"
    "sha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n"
    "url=http://192.168.1.10:8000/firmware.bin\n"
    "sig=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n";

TEST(Manifest, ParsesValid) {
  Manifest m;
  EXPECT_TRUE(parseManifest(kManifest, m));
  EXPECT_STREQ("v1.19.0-adaptive.3", m.version);
  EXPECT_EQ(1234567u, m.size);
  EXPECT_STREQ("http://192.168.1.10:8000/firmware.bin", m.url);
}

TEST(Manifest, RejectsMissingOrBadFields) {
  Manifest m;
  EXPECT_FALSE(parseManifest("version=v2\nsize=10\n", m));
  EXPECT_FALSE(parseManifest(
      "version=v2\nsize=0\nsha256=zz\nurl=http://x/y\nsig=zz\n", m));
  // Non-http URL must not be accepted.
  char buf[1024];
  snprintf(buf, sizeof(buf), "%s", kManifest);
  char* u = strstr(buf, "http://");
  memcpy(u, "ftp://x", 7);
  EXPECT_FALSE(parseManifest(buf, m));
}

TEST(Manifest, CanonicalPayloadExact) {
  Manifest m;
  ASSERT_TRUE(parseManifest(kManifest, m));
  char payload[512];
  size_t n = canonicalPayload(m, payload, sizeof(payload));
  const char* expected =
      "meshcore-adaptive-update-v1\n"
      "v1.19.0-adaptive.3\n"
      "1234567\n"
      "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n"
      "http://192.168.1.10:8000/firmware.bin\n";
  EXPECT_EQ(strlen(expected), n);
  EXPECT_STREQ(expected, payload);
}

TEST(Version, Ordering) {
  EXPECT_LT(compareVersions("v1.19.0", "v1.19.0-adaptive.1"), 0);
  EXPECT_LT(compareVersions("v1.19.0-adaptive.1", "v1.19.0-adaptive.2"), 0);
  EXPECT_LT(compareVersions("v1.19.0-adaptive.9", "v1.20.0"), 0);
  EXPECT_EQ(0, compareVersions("v1.19.0-adaptive.2", "v1.19.0-adaptive.2"));
  EXPECT_GT(compareVersions("v2.0.0", "v1.99.99"), 0);
}

TEST(Hex, Decode) {
  uint8_t out[4];
  EXPECT_TRUE(hexDecode("deadBEEF", out, 4));
  EXPECT_EQ(0xde, out[0]);
  EXPECT_EQ(0xef, out[3]);
  EXPECT_FALSE(hexDecode("deadbee", out, 4));
  EXPECT_FALSE(hexDecode("deadbeeg", out, 4));
}

TEST(DefaultUrl, PerVariantGithubLatest) {
  char buf[160];
  ASSERT_TRUE(defaultManifestUrl("heltec_v4_ble", buf, sizeof(buf)));
  EXPECT_STREQ("https://github.com/tim4net/meshcore-adaptive/releases/latest/download/manifest-heltec_v4_ble.txt", buf);
  ASSERT_TRUE(defaultManifestUrl("heltec_v4_wifi", buf, sizeof(buf)));
  EXPECT_TRUE(strstr(buf, "manifest-heltec_v4_wifi.txt") != nullptr);
  EXPECT_FALSE(defaultManifestUrl("", buf, sizeof(buf)));
  EXPECT_FALSE(defaultManifestUrl("bad/variant", buf, sizeof(buf)));
  EXPECT_FALSE(defaultManifestUrl("heltec_v4_ble", buf, 16));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
