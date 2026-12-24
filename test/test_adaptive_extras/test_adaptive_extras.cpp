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

TEST(WifiPowerGate, StartsOnlyOnPowerAbove25AfterDebounce) {
  WifiPowerGate gate;
  using Action = WifiPowerGate::Action;
  // On battery, never starts regardless of charge.
  EXPECT_EQ(Action::None, gate.update(0, true, false, 90));
  EXPECT_EQ(Action::None, gate.update(60000, true, false, 90));
  // Power appears: debounce first.
  EXPECT_EQ(Action::None, gate.update(100000, true, true, 90));
  EXPECT_EQ(Action::None, gate.update(102999, true, true, 90));
  EXPECT_EQ(Action::Start, gate.update(103000, true, true, 90));
  EXPECT_TRUE(gate.active());
  // No repeated Start while active.
  EXPECT_EQ(Action::None, gate.update(104000, true, true, 90));
}

TEST(WifiPowerGate, BatteryThresholdAndUnknown) {
  WifiPowerGate gate;
  using Action = WifiPowerGate::Action;
  // Exactly 25% is not above 25%; unknown battery never starts.
  EXPECT_EQ(Action::None, gate.update(0, true, true, 25));
  EXPECT_EQ(Action::None, gate.update(10000, true, true, 25));
  EXPECT_EQ(Action::None, gate.update(20000, true, true, -1));
  EXPECT_EQ(Action::Start, gate.update(30000, true, true, 26));
}

TEST(WifiPowerGate, UnconfiguredNeverStartsAndStopsImmediately) {
  WifiPowerGate gate;
  using Action = WifiPowerGate::Action;
  EXPECT_EQ(Action::None, gate.update(0, false, true, 90));
  EXPECT_EQ(Action::None, gate.update(10000, false, true, 90));
  // Configuring starts the power debounce from scratch.
  EXPECT_EQ(Action::None, gate.update(20000, true, true, 90));
  EXPECT_EQ(Action::Start, gate.update(23000, true, true, 90));
  EXPECT_EQ(Action::Stop, gate.update(24000, false, true, 90));
  EXPECT_FALSE(gate.active());
}

TEST(WifiPowerGate, PowerLossGraceRidesOutReplug) {
  WifiPowerGate gate;
  using Action = WifiPowerGate::Action;
  EXPECT_EQ(Action::None, gate.update(0, true, true, 90));
  EXPECT_EQ(Action::Start, gate.update(3000, true, true, 90));
  // Unplug, replug inside the grace period: no flap.
  EXPECT_EQ(Action::None, gate.update(10000, true, false, 90));
  EXPECT_EQ(Action::None, gate.update(20000, true, false, 90));
  EXPECT_EQ(Action::None, gate.update(24000, true, true, 90));
  EXPECT_TRUE(gate.active());
  // Unplug for good: stops once grace expires.
  EXPECT_EQ(Action::None, gate.update(30000, true, false, 90));
  EXPECT_EQ(Action::None, gate.update(44999, true, false, 90));
  EXPECT_EQ(Action::Stop, gate.update(45000, true, false, 90));
  // Replug restarts after debounce.
  EXPECT_EQ(Action::None, gate.update(50000, true, true, 90));
  EXPECT_EQ(Action::Start, gate.update(53000, true, true, 90));
}

TEST(WifiPowerGate, LowBatteryHysteresisSustained) {
  WifiPowerGate gate;
  using Action = WifiPowerGate::Action;
  EXPECT_EQ(Action::None, gate.update(0, true, true, 90));
  EXPECT_EQ(Action::Start, gate.update(3000, true, true, 90));
  // Sag into the 21..25 band: hysteresis keeps it running.
  EXPECT_EQ(Action::None, gate.update(10000, true, true, 22));
  EXPECT_EQ(Action::None, gate.update(100000, true, true, 22));
  // Brief dip to 20 (TX sag) then recovery: no stop.
  EXPECT_EQ(Action::None, gate.update(110000, true, true, 20));
  EXPECT_EQ(Action::None, gate.update(120000, true, true, 40));
  EXPECT_EQ(Action::None, gate.update(200000, true, true, 40));
  // Sustained at/below 20 for 30 s: stop even on power.
  EXPECT_EQ(Action::None, gate.update(210000, true, true, 19));
  EXPECT_EQ(Action::None, gate.update(239999, true, true, 19));
  EXPECT_EQ(Action::Stop, gate.update(240000, true, true, 19));
}

TEST(WifiPowerGate, MillisWrap) {
  WifiPowerGate gate;
  using Action = WifiPowerGate::Action;
  uint32_t t0 = 0xFFFFF000u;
  EXPECT_EQ(Action::None, gate.update(t0, true, true, 90));
  EXPECT_EQ(Action::Start, gate.update(t0 + 3000, true, true, 90));
  EXPECT_EQ(Action::None, gate.update(t0 + 4000, true, false, 90));
  EXPECT_EQ(Action::Stop, gate.update(t0 + 4000 + 15000, true, false, 90));
}

// ---- Multi-SSID selection -------------------------------------------------
TEST(WifiJoinOrder, StrongestKnownFirst) {
  const char* saved[] = {"home", "camp", "office", ""};
  WifiScanHit scan[] = {{"office", -80}, {"home", -70}, {"camp", -45}, {"other", -30}};
  int order[4];
  int n = wifiJoinOrder(saved, 4, scan, 4, true, order);
  ASSERT_EQ(3, n);
  EXPECT_EQ(1, order[0]);  // camp strongest
  EXPECT_EQ(0, order[1]);
  EXPECT_EQ(2, order[2]);
}

TEST(WifiJoinOrder, OnlyPresentNetworksTried) {
  const char* saved[] = {"home", "camp", "", ""};
  WifiScanHit scan[] = {{"camp", -60}};
  int order[4];
  int n = wifiJoinOrder(saved, 4, scan, 1, true, order);
  ASSERT_EQ(1, n);
  EXPECT_EQ(1, order[0]);
}

TEST(WifiJoinOrder, NonePresentFallsBackToSlotOrder) {
  // Hidden SSID case: scan succeeds, nothing saved is visible.
  const char* saved[] = {"", "camp", "home", ""};
  WifiScanHit scan[] = {{"other", -40}};
  int order[4];
  int n = wifiJoinOrder(saved, 4, scan, 1, true, order);
  ASSERT_EQ(2, n);
  EXPECT_EQ(1, order[0]);
  EXPECT_EQ(2, order[1]);
}

TEST(WifiJoinOrder, ScanFailureFallsBackToSlotOrder) {
  const char* saved[] = {"home", "", "camp", "office"};
  int order[4];
  int n = wifiJoinOrder(saved, 4, nullptr, 0, false, order);
  ASSERT_EQ(3, n);
  EXPECT_EQ(0, order[0]);
  EXPECT_EQ(2, order[1]);
  EXPECT_EQ(3, order[2]);
}

TEST(WifiJoinOrder, DuplicatesKeepEarliestSlotOnly) {
  const char* saved[] = {"home", "home", "camp", ""};
  WifiScanHit scan[] = {{"home", -50}, {"camp", -55}};
  int order[4];
  int n = wifiJoinOrder(saved, 4, scan, 2, true, order);
  ASSERT_EQ(2, n);
  EXPECT_EQ(0, order[0]);
  EXPECT_EQ(2, order[1]);
}

TEST(WifiJoinOrder, DuplicateApEntriesUseStrongestRssi) {
  const char* saved[] = {"home", "camp", "", ""};
  WifiScanHit scan[] = {{"home", -85}, {"camp", -60}, {"home", -40}};
  int order[4];
  int n = wifiJoinOrder(saved, 4, scan, 3, true, order);
  ASSERT_EQ(2, n);
  EXPECT_EQ(0, order[0]);
  EXPECT_EQ(1, order[1]);
}

TEST(WifiJoinOrder, EmptyAndNullSlotsSkipped) {
  const char* saved[] = {"", nullptr, "", ""};
  int order[4];
  EXPECT_EQ(0, wifiJoinOrder(saved, 4, nullptr, 0, false, order));
  const char* one[] = {"", "", "", "camp"};
  WifiScanHit scan[] = {{"camp", -70}};
  ASSERT_EQ(1, wifiJoinOrder(one, 4, scan, 1, true, order));
  EXPECT_EQ(3, order[0]);
}

TEST(WifiJoinOrder, RssiTieBreaksBySlotOrder) {
  const char* saved[] = {"home", "camp", "", ""};
  WifiScanHit scan[] = {{"camp", -60}, {"home", -60}};
  int order[4];
  ASSERT_EQ(2, wifiJoinOrder(saved, 4, scan, 2, true, order));
  EXPECT_EQ(0, order[0]);
  EXPECT_EQ(1, order[1]);
}


TEST(DisplayKeepOnPlugged, PluggedStaysOnPastTimeoutAndDims) {
  DisplayKeepOnPlugged d;
  // deadline 15000 (15s delay), plugged, pref on, display on
  auto r = d.update(10000, 15000, 15, true, true, true);
  EXPECT_FALSE(r.turn_off);
  EXPECT_FALSE(r.dim);
  r = d.update(60000, 15000, 15, true, true, true);  // way past timeout
  EXPECT_FALSE(r.turn_off);  // stays on while plugged
  EXPECT_TRUE(r.dim);        // idle: dim against burn-in
  EXPECT_EQ(15000u, r.deadline);
}

TEST(DisplayKeepOnPlugged, BatteryTimeoutUnchanged) {
  DisplayKeepOnPlugged d;
  auto r = d.update(10000, 15000, 15, false, true, true);
  EXPECT_FALSE(r.turn_off);
  r = d.update(15001, 15000, 15, false, true, true);
  EXPECT_TRUE(r.turn_off);
  EXPECT_FALSE(r.dim);
}

TEST(DisplayKeepOnPlugged, PrefOffWhilePluggedTimesOut) {
  DisplayKeepOnPlugged d;
  auto r = d.update(60000, 15000, 15, true, false, true);
  EXPECT_TRUE(r.turn_off);
}

TEST(DisplayKeepOnPlugged, PlugInWakesOnceUnplugGetsFullTimeout) {
  DisplayKeepOnPlugged d;
  auto r = d.update(20000, 15000, 15, false, true, false);  // dark on battery
  EXPECT_FALSE(r.wake);
  r = d.update(21000, 15000, 15, true, true, false);  // plug in: wake
  EXPECT_TRUE(r.wake);
  r = d.update(22000, 36000, 15, true, true, false);  // still plugged, off again
  EXPECT_FALSE(r.wake);  // transition only, do not fight manual off
  r = d.update(30000, 36000, 15, true, true, true);
  EXPECT_FALSE(r.turn_off);
  r = d.update(31000, 36000, 15, false, true, true);  // unplug
  EXPECT_FALSE(r.turn_off);
  EXPECT_EQ(46000u, r.deadline);  // full 15s from unplug
  r = d.update(46001, r.deadline, 15, false, true, true);
  EXPECT_TRUE(r.turn_off);
}

TEST(DisplayKeepOnPlugged, PrefTurnedOffWhilePluggedGetsFullTimeout) {
  DisplayKeepOnPlugged d;
  d.update(60000, 15000, 15, true, true, true);
  auto r = d.update(61000, 15000, 15, true, false, true);
  EXPECT_FALSE(r.turn_off);  // no instant off from stale deadline
  EXPECT_EQ(76000u, r.deadline);
}

TEST(DisplayKeepOnPlugged, ZeroDelayAlwaysOnUntouched) {
  DisplayKeepOnPlugged d;
  auto r = d.update(999999, 0, 0, false, true, true);
  EXPECT_FALSE(r.turn_off);
  EXPECT_FALSE(r.dim);
  EXPECT_FALSE(r.wake);
}

TEST(BootTaglines, PipeSeparatedRotation) {
  const char* lines = "One.|Two here.|Three!";
  char out[28];
  EXPECT_EQ(3, bootTaglineCount(lines));
  ASSERT_TRUE(bootTaglineAt(lines, 0, out, sizeof(out)));
  EXPECT_STREQ("One.", out);
  ASSERT_TRUE(bootTaglineAt(lines, 1, out, sizeof(out)));
  EXPECT_STREQ("Two here.", out);
  ASSERT_TRUE(bootTaglineAt(lines, 4, out, sizeof(out)));  // wraps
  EXPECT_STREQ("Two here.", out);
  ASSERT_TRUE(bootTaglineAt(lines, -1, out, sizeof(out)));
  EXPECT_STREQ("Three!", out);
}

TEST(BootTaglines, EmptyMeansNone) {
  char out[28];
  EXPECT_EQ(0, bootTaglineCount(""));
  EXPECT_EQ(0, bootTaglineCount(nullptr));
  EXPECT_FALSE(bootTaglineAt("", 0, out, sizeof(out)));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
