#include <gtest/gtest.h>

#include <cstring>

#include "../../src/helpers/AdaptiveExtras.h"

using namespace adaptive_extras;

TEST(QuickPresets, EightPresetsUrgentLastAndUnique) {
  EXPECT_EQ(8, kQuickPresetCount);
  EXPECT_TRUE(quickPresetIsUrgent(kQuickPresetCount - 1));
  EXPECT_STREQ("Need help", quickPreset(kQuickUrgentPreset));
  for (int i = 0; i < kQuickPresetCount; i++) {
    EXPECT_LE(strlen(quickPreset(i)), 32u);
    for (int j = i + 1; j < kQuickPresetCount; j++) {
      EXPECT_STRNE(quickPreset(i), quickPreset(j));
    }
  }
}

TEST(QuickPresets, CyclingWrapsBothWays) {
  EXPECT_EQ(1, quickPresetNext(0));
  EXPECT_EQ(0, quickPresetNext(kQuickPresetCount - 1));
  EXPECT_EQ(kQuickPresetCount - 1, quickPresetPrev(0));
  EXPECT_EQ(0, quickPresetPrev(1));
  // Out-of-range indexes never read past the table.
  EXPECT_STREQ(quickPreset(0), quickPreset(kQuickPresetCount));
  EXPECT_STREQ(quickPreset(kQuickPresetCount - 1), quickPreset(-1));
}

TEST(QuickPresets, UrgentIsNeverRestoredAfterReboot) {
  EXPECT_EQ(0, quickPresetRestored(kQuickUrgentPreset));
  EXPECT_EQ(0, quickPresetRestored(-1));
  EXPECT_EQ(0, quickPresetRestored(kQuickPresetCount));
  EXPECT_EQ(2, quickPresetRestored(2));
}

TEST(AdvertBattery, PercentCurveAndClamps) {
  EXPECT_EQ(0, batteryPercentFromMilliVolts(3000));
  EXPECT_EQ(100, batteryPercentFromMilliVolts(4200));
  EXPECT_EQ(50, batteryPercentFromMilliVolts(3600));
  EXPECT_EQ(0, batteryPercentFromMilliVolts(2900));    // sagging pack
  EXPECT_EQ(100, batteryPercentFromMilliVolts(4350));  // on charger
}

TEST(AdvertBattery, ImplausibleReadingsAreUnknownNotFabricated) {
  EXPECT_EQ(-1, batteryPercentFromMilliVolts(0));
  EXPECT_EQ(-1, batteryPercentFromMilliVolts(2499));
  EXPECT_EQ(-1, batteryPercentFromMilliVolts(4501));
  EXPECT_EQ(0, encodeAdvertBattery(0));  // omitted from the advert
}

TEST(AdvertBattery, CoarseRoundTrip) {
  EXPECT_EQ(0, batteryCoarsePercent(4));
  EXPECT_EQ(10, batteryCoarsePercent(5));
  EXPECT_EQ(70, batteryCoarsePercent(74));
  EXPECT_EQ(100, batteryCoarsePercent(100));
  EXPECT_EQ(-1, batteryCoarsePercent(-1));
  // 3840 mV = 70% exactly; neighbours land in the same coarse bucket.
  EXPECT_EQ(70, decodeAdvertBattery(encodeAdvertBattery(3840)));
  EXPECT_EQ(70, decodeAdvertBattery(encodeAdvertBattery(3800)));
  EXPECT_EQ(0, decodeAdvertBattery(encodeAdvertBattery(3000)));
  EXPECT_EQ(100, decodeAdvertBattery(encodeAdvertBattery(4200)));
}

TEST(AdvertBattery, ForeignOrInvalidFeat1IsNotBattery) {
  EXPECT_EQ(-1, decodeAdvertBattery(0));
  EXPECT_EQ(-1, decodeAdvertBattery(0x1234));        // someone else's FEAT1
  EXPECT_EQ(-1, decodeAdvertBattery(0xB100 | 55));   // not a coarse step
  EXPECT_EQ(-1, decodeAdvertBattery(0xB100 | 110));  // out of range
  EXPECT_EQ(-1, decodeAdvertBattery(0xB200 | 50));   // future version tag
}

TEST(PublicChannelGuard, HashtagAndPublicArePublic) {
  EXPECT_TRUE(isPublicChannelName("#test"));
  EXPECT_TRUE(isPublicChannelName("#anything"));
  EXPECT_TRUE(isPublicChannelName("Public"));
  EXPECT_TRUE(isPublicChannelName("public"));
  EXPECT_TRUE(isPublicChannelName("PUBLIC"));
  EXPECT_TRUE(isPublicChannelName(""));
  EXPECT_TRUE(isPublicChannelName(nullptr));
}

TEST(PublicChannelGuard, KeyedNamesArePrivate) {
  EXPECT_FALSE(isPublicChannelName("Crew"));
  EXPECT_FALSE(isPublicChannelName("Public2"));
  EXPECT_FALSE(isPublicChannelName("crew #1"));
}

TEST(SosBeacon, ArmSendsImmediatelyThenOnInterval) {
  SosBeacon sos;
  EXPECT_FALSE(sos.armed());
  EXPECT_FALSE(sos.due(1000));
  sos.arm(1000, 5, 36);
  EXPECT_TRUE(sos.armed());
  EXPECT_TRUE(sos.due(1000));
  sos.markSent(1000);
  EXPECT_EQ(1, sos.sent());
  EXPECT_FALSE(sos.due(1000 + 5 * 60000 - 1));
  EXPECT_TRUE(sos.due(1000 + 5 * 60000));
}

TEST(SosBeacon, IntervalAndBurstCapsAreClamped) {
  EXPECT_EQ(2, SosBeacon::clampIntervalMins(0));
  EXPECT_EQ(2, SosBeacon::clampIntervalMins(1));
  EXPECT_EQ(60, SosBeacon::clampIntervalMins(600));
  EXPECT_EQ(1, SosBeacon::clampBursts(0));
  EXPECT_EQ(72, SosBeacon::clampBursts(10000));
}

TEST(SosBeacon, AutoDisarmsAtBurstCap) {
  SosBeacon sos;
  sos.arm(0, 2, 3);
  for (int i = 0; i < 3; i++) {
    uint32_t now = (uint32_t)i * 2 * 60000;
    ASSERT_TRUE(sos.due(now));
    sos.markSent(now);
  }
  EXPECT_FALSE(sos.armed());
  EXPECT_EQ(3, sos.sent());  // count survives for status display
  EXPECT_FALSE(sos.due(100 * 60000));
}

TEST(SosBeacon, FailedBurstRetriesWithoutConsumingBudget) {
  SosBeacon sos;
  sos.arm(0, 5, 2);
  sos.markFailed(0);
  EXPECT_EQ(0, sos.sent());
  EXPECT_FALSE(sos.due(59999));
  EXPECT_TRUE(sos.due(60000));
  sos.markSent(60000);
  EXPECT_EQ(1, sos.sent());
  EXPECT_TRUE(sos.armed());
}

TEST(SosBeacon, DisarmAndMillisWrap) {
  SosBeacon sos;
  sos.arm(0xFFFFF000u, 2, 5);
  sos.markSent(0xFFFFF000u);
  uint32_t due_at = 0xFFFFF000u + 2 * 60000u;  // wraps past 2^32
  EXPECT_FALSE(sos.due(due_at - 1));
  EXPECT_TRUE(sos.due(due_at));
  sos.disarm();
  EXPECT_FALSE(sos.due(due_at + 60000));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
