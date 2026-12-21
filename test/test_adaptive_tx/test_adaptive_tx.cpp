#include <gtest/gtest.h>
#include "helpers/AdaptiveTxController.h"

static AdaptiveTxController makeEnabled(int8_t ceiling = 22) {
  AdaptiveTxController c;
  AdaptiveTxController::Config cfg;
  cfg.enabled = true;
  cfg.floor_dbm = 2;
  cfg.target_margin_db = 12;
  c.setConfig(cfg);
  c.reset(ceiling, 0);
  return c;
}

// SF9 floor is -12.5 dB, so SNR 11.5 => margin 24 dB (strong).
TEST(AdaptiveTx, BootAndDisabledUseCeiling) {
  auto c = makeEnabled();
  EXPECT_EQ(c.selectPower(0), 22);
  AdaptiveTxController off;
  off.reset(22, 0);
  off.onConfirmation(11.5f, 9, 1000);
  EXPECT_EQ(off.selectPower(2000), 22);
}

TEST(AdaptiveTx, StrongConfirmationsStepDownAtMost2Db) {
  auto c = makeEnabled();
  c.onConfirmation(11.5f, 9, 1000);
  EXPECT_EQ(c.selectPower(2000), 20);
  c.onConfirmation(11.5f, 9, 3000);
  EXPECT_EQ(c.selectPower(4000), 18);
}

TEST(AdaptiveTx, FloorClampAndUrgentForwardingCeiling) {
  auto c = makeEnabled(6);
  for (int i = 0; i < 10; i++) c.onConfirmation(11.5f, 9, 1000 + i * 1000);
  EXPECT_EQ(c.selectPower(20000), 2);
  EXPECT_EQ(c.selectPower(20000, true), 6);
  EXPECT_EQ(c.selectPower(20000, false, true), 6);
}

TEST(AdaptiveTx, LossStepsUpThenCeiling) {
  auto c = makeEnabled();
  c.onConfirmation(11.5f, 9, 1000);
  c.onConfirmation(11.5f, 9, 2000);
  EXPECT_EQ(c.current(), 18);
  c.onLoss(3000);
  EXPECT_EQ(c.current(), 22);  // +4 clamped at ceiling
  auto d = makeEnabled();
  for (int i = 0; i < 5; i++) d.onConfirmation(11.5f, 9, 1000 + i * 1000);
  EXPECT_EQ(d.current(), 12);
  d.onLoss(10000);
  EXPECT_EQ(d.current(), 16);
  d.onLoss(11000);
  EXPECT_EQ(d.current(), 22);
  d.onConfirmation(11.5f, 9, 12000);
  EXPECT_EQ(d.consecutiveLosses(), 0);
}

TEST(AdaptiveTx, DeadbandAndWeakMargin) {
  auto c = makeEnabled();
  // SNR -0.5 at SF9 => margin 12 dB = target, inside deadband.
  c.onConfirmation(-0.5f, 9, 1000);
  EXPECT_EQ(c.current(), 22);
  // Weak margin after stepping down steps back up by at most 2.
  auto d = makeEnabled();
  d.onConfirmation(11.5f, 9, 1000);
  d.onConfirmation(11.5f, 9, 2000);
  EXPECT_EQ(d.current(), 18);
  for (int i = 0; i < 8; i++) d.onConfirmation(-12.5f, 9, 3000 + i * 1000);
  EXPECT_GT(d.current(), 18);
  EXPECT_LE(d.current(), 22);
}

TEST(AdaptiveTx, StaleConfidenceReturnsToCeiling) {
  auto c = makeEnabled();
  c.onConfirmation(11.5f, 9, 0);
  c.onConfirmation(11.5f, 9, 1000);
  EXPECT_EQ(c.current(), 18);
  uint32_t stale = 1000 + 16UL * 60UL * 1000UL;
  EXPECT_EQ(c.selectPower(stale), 20);  // halfway back
  uint32_t expired = 1000 + 61UL * 60UL * 1000UL;
  EXPECT_EQ(c.selectPower(expired), 22);
  EXPECT_FALSE(c.hasConfirmation());
}

TEST(AdaptiveTx, CeilingChangeResets) {
  auto c = makeEnabled();
  c.onConfirmation(11.5f, 9, 1000);
  EXPECT_EQ(c.current(), 20);
  c.setCeiling(14, 2000);
  EXPECT_EQ(c.selectPower(3000), 14);
  EXPECT_FALSE(c.hasConfirmation());
}

static AdaptiveTxController makeHybrid(int8_t ceiling = 22, int8_t start = 12) {
  AdaptiveTxController c;
  AdaptiveTxController::Config cfg;
  cfg.enabled = true;
  cfg.floor_dbm = 2;
  cfg.target_margin_db = 12;
  cfg.hybrid_enabled = true;
  cfg.hybrid_start_dbm = start;
  c.setConfig(cfg);
  c.reset(ceiling, 0);
  return c;
}

TEST(AdaptiveTx, HybridColdStartMidAndEscalates) {
  auto c = makeHybrid();
  EXPECT_EQ(c.selectPower(0), 12);          // no confirmation: mid start
  EXPECT_EQ(c.escalationPower(12, 1), 18);  // first miss: +6
  EXPECT_EQ(c.escalationPower(18, 2), 22);  // second miss: +6, capped
  c.onLoss(1000);
  EXPECT_EQ(c.current(), 18);
  c.onLoss(2000);
  EXPECT_EQ(c.current(), 22);
}

TEST(AdaptiveTx, HybridCoarseToFineLadder) {
  auto c = makeHybrid();
  EXPECT_EQ(c.escalationPower(2, 1), 8);    // +6
  EXPECT_EQ(c.escalationPower(8, 2), 14);   // +6
  EXPECT_EQ(c.escalationPower(14, 3), 17);  // +3
  EXPECT_EQ(c.escalationPower(17, 4), 20);  // +3
  EXPECT_EQ(c.escalationPower(20, 5), 22);  // sixth transmission: ceiling
  EXPECT_EQ(c.escalationPower(20, 6), 22);
}

TEST(AdaptiveTx, HybridProbeDownAfterThreeSuccesses) {
  auto c = makeHybrid();
  c.onConfirmation(11.5f, 9, 1000);
  EXPECT_EQ(c.current(), 22);
  EXPECT_EQ(c.consecutiveSuccesses(), 1);
  c.onConfirmation(11.5f, 9, 2000);
  EXPECT_EQ(c.current(), 22);
  EXPECT_EQ(c.consecutiveSuccesses(), 2);
  c.onConfirmation(11.5f, 9, 3000);
  EXPECT_EQ(c.current(), 20);  // third success probes down 2 dB
  EXPECT_EQ(c.consecutiveSuccesses(), 0);
  // A loss restarts the success count.
  c.onConfirmation(11.5f, 9, 4000);
  c.onConfirmation(11.5f, 9, 5000);
  c.onLoss(6000);
  EXPECT_EQ(c.consecutiveSuccesses(), 0);
  c.onConfirmation(11.5f, 9, 7000);
  c.onConfirmation(11.5f, 9, 8000);
  EXPECT_EQ(c.consecutiveSuccesses(), 2);
}

TEST(AdaptiveTx, HybridProbeMissRecoversSymmetricThenCoarse) {
  auto c = makeHybrid();
  // Three successes probe 22 -> 20; three more probe 20 -> 18.
  for (int i = 0; i < 6; i++) c.onConfirmation(11.5f, 9, 1000 + i * 1000);
  EXPECT_EQ(c.current(), 18);
  // Miss at the probed level: symmetric +2 back to known-good 20,
  // and the flood resend power is that same known-good level.
  c.onLoss(10000);
  EXPECT_EQ(c.current(), 20);
  EXPECT_EQ(c.escalationPower(18, 1), 20);
  // Second consecutive miss: coarse ladder from known-good.
  c.onLoss(11000);
  EXPECT_EQ(c.current(), 22);  // +6 clamped at ceiling
  EXPECT_EQ(c.escalationPower(20, 2), 22);
  // A miss at a level that was working (no fresh probe) is coarse.
  auto d = makeHybrid();
  d.onConfirmation(11.5f, 9, 1000);
  EXPECT_EQ(d.current(), 22);
  d.onLoss(2000);
  EXPECT_EQ(d.current(), 22);
  auto e = makeHybrid(22, 12);
  EXPECT_EQ(e.selectPower(0), 12);
  e.onLoss(1000);
  EXPECT_EQ(e.current(), 18);  // cold-start miss: +6 coarse
}

TEST(AdaptiveTx, HybridRememberedPowerThenStaleMid) {
  auto c = makeHybrid();
  c.onConfirmation(11.5f, 9, 1000);
  c.onConfirmation(11.5f, 9, 2000);
  c.onConfirmation(11.5f, 9, 3000);
  EXPECT_EQ(c.selectPower(4000), 20);  // remembered probed-down power
  uint32_t expired = 3000 + 61UL * 60UL * 1000UL;
  EXPECT_EQ(c.selectPower(expired), 12);  // stale: back to mid start
  EXPECT_FALSE(c.hasConfirmation());
}

TEST(AdaptiveTx, HybridUrgentForwardingAndDisabledCeiling) {
  auto c = makeHybrid();
  EXPECT_EQ(c.selectPower(0, true), 22);
  EXPECT_EQ(c.selectPower(0, false, true), 22);
  AdaptiveTxController off;
  AdaptiveTxController::Config cfg;
  cfg.enabled = false;
  cfg.hybrid_enabled = true;
  off.setConfig(cfg);
  off.reset(22, 0);
  EXPECT_EQ(off.selectPower(0), 22);
  EXPECT_FALSE(off.hybridEnabled());
}

TEST(AdaptiveTx, HybridStartClampedToFloorAndCeiling) {
  auto low = makeHybrid(22, -9);
  EXPECT_EQ(low.selectPower(0), 2);
  auto high = makeHybrid(14, 20);
  EXPECT_EQ(high.selectPower(0), 14);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
