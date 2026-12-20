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

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
