#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <string>

#define ENABLE_WIFI_INTERFACE 1
#include "../../src/helpers/CompanionNodePrefs.h"

// Link stubs: CommonRadioPrefs.cpp needs target.h (device-only); the
// prefs serialization under test never calls these.
bool CommonRadioPrefs::setByKey(const char*, const char*) { return false; }
bool CommonRadioPrefs::getByKey(const char*, char*, size_t) { return false; }
bool CommonRadioPrefs::handleCommand(const char*, uint32_t, char*) { return false; }

class ReplayStream : public Stream {
  const char* _text;
  int _pos = 0;
  int _len;

public:
  explicit ReplayStream(const char* text) : _text(text), _len(strlen(text)) { }

  int available() override { return _len - _pos; }
  int read() override { return _pos < _len ? _text[_pos++] : -1; }
  int peek() override { return _pos < _len ? _text[_pos] : -1; }
};

class CaptureStream : public Stream {
  std::string _text;

  size_t emit(long long value) {
    char text[24];
    int length = snprintf(text, sizeof(text), "%lld", value);
    return write(reinterpret_cast<const uint8_t*>(text), length);
  }

public:
  size_t write(uint8_t value) override {
    _text.push_back(static_cast<char>(value));
    return 1;
  }

  size_t write(const uint8_t* buffer, size_t size) override {
    _text.append(reinterpret_cast<const char*>(buffer), size);
    return size;
  }

  size_t print(unsigned char value, int = DEC) override { return emit(value); }
  size_t print(int value, int = DEC) override { return emit(value); }
  size_t print(unsigned int value, int = DEC) override { return emit(value); }
  size_t print(long value, int = DEC) override { return emit(value); }
  size_t print(unsigned long value, int = DEC) override { return emit(value); }
  size_t print(long long value, int = DEC) override { return emit(value); }
  size_t print(unsigned long long value, int = DEC) override { return emit(value); }

  const std::string& text() const { return _text; }
};

#if 0
// Re-enable test once we can SET fem_ values in companion
TEST(CompanionNodePrefs, RxGainSettingsRoundTripIndependently) {
  NodePrefs saved;
  saved.rx_boosted_gain = 0;
  saved.radio_fem_rxgain = 1;
  saved.radio_fem_txgain = 0;

  CaptureStream output;
  ASSERT_TRUE(saved.saveSerial(output));
  EXPECT_NE(std::string::npos, output.text().find("rxgain:0"));
  EXPECT_NE(std::string::npos, output.text().find("fem_rxgain:1"));
  EXPECT_NE(std::string::npos, output.text().find("fem_txgain:0"));

  ReplayStream input("{radio:{rxgain:1,fem_rxgain:0,fem_txgain:1}}");
  NodePrefs loaded;
  loaded.rx_boosted_gain = 0;
  loaded.radio_fem_rxgain = 1;
  loaded.radio_fem_txgain = 0;

  ASSERT_TRUE(loaded.loadSerial(input));
  EXPECT_EQ(1, loaded.rx_boosted_gain);
  EXPECT_EQ(0, loaded.radio_fem_rxgain);
  EXPECT_EQ(1, loaded.radio_fem_txgain);
}
#endif

// Multi-SSID prefs migration: old firmware wrote wifi:{ssid,pwd,enabled};
// that must load as slot 1 with slots 2-4 empty, identity/other prefs
// untouched. New firmware adds ssid2..4/pwd2..4 keys; old firmware
// ignores unknown keys on load (slot 1 preserved on rollback).
TEST(CompanionNodePrefs, OldSingleSsidPrefsLoadAsSlot1) {
  ReplayStream input(
      "{name:\"Justin\",wifi:{ssid:\"HomeNet\",pwd:\"secret1\",enabled:1},"
      "comp:{upd_aa:1}}");
  NodePrefs loaded;
  ASSERT_TRUE(loaded.loadSerial(input));
  EXPECT_STREQ("Justin", loaded.node_name);
  EXPECT_STREQ("HomeNet", loaded.wifiSlotSsid(0));
  EXPECT_STREQ("secret1", loaded.wifiSlotPwd(0));
  EXPECT_STREQ("", loaded.wifiSlotSsid(1));
  EXPECT_STREQ("", loaded.wifiSlotSsid(3));
  EXPECT_EQ(1, loaded.wifi_enabled);
  EXPECT_EQ(1, loaded.wifiNetworkCount());
  EXPECT_TRUE(loaded.hasWifiNetwork());
}

TEST(CompanionNodePrefs, MultiSsidRoundTrip) {
  NodePrefs saved;
  strcpy(saved.wifi_ssid, "HomeNet");
  strcpy(saved.wifi_pwd, "secret1");
  strcpy(saved.wifi_ssid2, "CampNet");
  strcpy(saved.wifi_pwd2, "");  // open network
  strcpy(saved.wifi_ssid4, "OfficeNet");
  strcpy(saved.wifi_pwd4, "secret4");
  saved.wifi_enabled = 1;
  CaptureStream output;
  ASSERT_TRUE(saved.saveSerial(output));
  EXPECT_NE(std::string::npos, output.text().find("ssid2:\"CampNet\""));
  EXPECT_NE(std::string::npos, output.text().find("ssid4:\"OfficeNet\""));

  ReplayStream input(output.text().c_str());
  NodePrefs loaded;
  ASSERT_TRUE(loaded.loadSerial(input));
  EXPECT_STREQ("HomeNet", loaded.wifiSlotSsid(0));
  EXPECT_STREQ("CampNet", loaded.wifiSlotSsid(1));
  EXPECT_STREQ("", loaded.wifiSlotPwd(1));
  EXPECT_STREQ("", loaded.wifiSlotSsid(2));
  EXPECT_STREQ("OfficeNet", loaded.wifiSlotSsid(3));
  EXPECT_STREQ("secret4", loaded.wifiSlotPwd(3));
  EXPECT_EQ(3, loaded.wifiNetworkCount());
}

TEST(CompanionNodePrefs, UnknownWifiKeysIgnoredSlot1Preserved) {
  // Simulates old firmware loading new prefs: unknown keys must not
  // fail the parse or clobber known fields around them.
  ReplayStream input(
      "{wifi:{ssid:\"HomeNet\",pwd:\"secret1\",ssid2:\"CampNet\","
      "pwd2:\"secret2\",enabled:1},name:\"Tim\"}");
  NodePrefs loaded;
  ASSERT_TRUE(loaded.loadSerial(input));
  EXPECT_STREQ("HomeNet", loaded.wifiSlotSsid(0));
  EXPECT_STREQ("Tim", loaded.node_name);
  EXPECT_EQ(1, loaded.wifi_enabled);
}


int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
