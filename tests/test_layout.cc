// The observation and action layouts, pinned (v2-spec §10.4, run-env.md N4),
// and their published scales (N1).
//
// kLayoutVersion is reported with every result. Its value is pinned to a
// digest of every offset and size below, so a layout change cannot ship
// without the version changing with it.

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "combat_env.h"
#include "run_obs.h"
#include "turn_loop.h"

namespace minispire {
namespace {

// FNV-1a over the numbers, written out so the digest is the same on every
// platform (std::hash is not).
uint64_t digest(const std::vector<int>& values) {
  uint64_t h = 1469598103934665603ull;
  for (int v : values) {
    for (int byte = 0; byte < 4; ++byte) {
      h ^= static_cast<uint64_t>((static_cast<uint32_t>(v) >> (8 * byte)) & 0xFF);
      h *= 1099511628211ull;
    }
  }
  return h;
}

std::vector<int> layout() {
  std::vector<int> v = {kTotalActions};
  for (const ActionBlockSpan& b : kActionBlocks) {
    v.insert(v.end(), {b.first, b.size, b.costs, b.targets});
  }
  v.insert(v.end(),
           {CombatEnv::kObsSize, CombatEnv::kPlayerObsSize,
            CombatEnv::kEnemyObsStride, CombatEnv::kPileObsSize,
            CombatEnv::kTurnObsIndex, CombatEnv::kChoiceObsSize,
            CombatEnv::kChoiceHeaderSize, CombatEnv::kChoiceSlotStride,
            CombatEnv::kChoiceStagedOffset, CombatEnv::kChoiceQueuedOffset,
            CombatEnv::kPotionObsIndex, CombatEnv::kPotionObsSize,
            CombatEnv::kRelicObsIndex, CombatEnv::kRelicObsSize});
  // Where each pile's cost planes start inside the pile block (#29): a
  // reordering keeps every size above, so the planes are pinned on their own.
  for (int pile = 0; pile < CombatEnv::kNumPiles; ++pile) {
    v.push_back(CombatEnv::cost_plane(pile, 0));
  }
  v.push_back(CombatEnv::kNumCostPlanes);
  v.insert(v.end(),
           {RunObs::kPrefixSize, RunObs::kPhaseIndex, RunObs::kScalarsIndex,
            RunObs::kEventParamsIndex, RunObs::kMasterDeckIndex,
            RunObs::kBottledIndex, RunObs::kMapTypesIndex,
            RunObs::kMapEdgesIndex, RunObs::kMapVisitedIndex,
            RunObs::kMapColumnIndex, RunObs::kEventIndex,
            RunObs::kEventOptionsIndex, RunObs::kQueuedRewardsIndex,
            RunObs::kShopCardsIndex, RunObs::kShopRelicsIndex,
            RunObs::kShopPotionsIndex, RunObs::kPotionRewardsIndex,
            RunObs::kNeowIndex, RunObs::kChestIndex, RunObs::kBossIndex,
            RunObs::kSize});
  return v;
}

TEST(Layout, TheVersionIsPinnedToTheLayout) {
  // If this fails, the observation or action layout changed. Bump
  // kLayoutVersion (run_obs.h), then re-pin both numbers here, together.
  EXPECT_EQ(kLayoutVersion, 6);
  EXPECT_EQ(digest(layout()), 16125904108324298636ull)
      << "digest " << digest(layout());
}

TEST(Layout, EveryScaleIsAPositiveConstant) {
  const auto run = RunObs::scale();
  for (int i = 0; i < RunObs::kSize; ++i) ASSERT_GT(run[i], 0.0f) << i;
  const auto combat = CombatEnv::obs_scale();
  for (int i = 0; i < CombatEnv::kObsSize; ++i) {
    ASSERT_EQ(run[i], combat[i]) << "the prefix's scale is CombatEnv's: " << i;
  }
}

// Spot checks against N1's table (run-env.md §6.3).
TEST(Layout, TheScalesAreTheRuledConstants) {
  const auto s = RunObs::scale();
  EXPECT_EQ(s[0], 100.0f);                      // HP
  EXPECT_EQ(s[CombatEnv::kGoldSlot], 1000.0f);  // gold
  EXPECT_EQ(s[CombatEnv::kPlayerObsSize + 1], 250.0f);  // enemy 0's HP
  EXPECT_EQ(s[CombatEnv::kTurnObsIndex], 20.0f);
  EXPECT_EQ(s[RunObs::kChoiceIndex + 1], 23.0f);  // kind
  EXPECT_EQ(s[RunObs::kChoiceIndex + CombatEnv::kChoiceHeaderSize + 1],
            static_cast<float>(kNumCardTypes));  // card ids by the vocabulary
  // The intent's hit count (bosses.md §5).
  EXPECT_EQ(s[CombatEnv::kPlayerObsSize + 3 + CombatEnv::kEnemyStatusSize + 7], 10.0f);
  // Mode Shift, the eighth enemy power, counts HP (bosses.md §5).
  EXPECT_EQ(s[CombatEnv::kPlayerObsSize + 3 + kNumDebuffs + 7], 50.0f);
  EXPECT_EQ(s[CombatEnv::kRelicObsIndex], 1.0f);               // held
  EXPECT_EQ(s[CombatEnv::kRelicObsIndex + kNumRelics], 10.0f);  // icon
  EXPECT_EQ(s[RunObs::kPhaseIndex], 1.0f);
  EXPECT_EQ(s[RunObs::kScalarsIndex], 15.0f);
  EXPECT_EQ(s[RunObs::kScalarsIndex + 1], 200.0f);
  EXPECT_EQ(s[RunObs::kEventParamsIndex + 6], 100.0f);  // Scrap Ooze's chance
  EXPECT_EQ(s[RunObs::kMasterDeckIndex], 10.0f);
  EXPECT_EQ(s[RunObs::kBottledIndex], 1.0f);
  EXPECT_EQ(s[RunObs::kMapTypesIndex], 1.0f);
  EXPECT_EQ(s[RunObs::kQueuedRewardsIndex + 2], 50.0f);  // damage
  EXPECT_EQ(s[RunObs::kShopCardsIndex], 300.0f);
  EXPECT_EQ(s[RunObs::kShopPotionsIndex + kNumPotions - 1], 300.0f);
  EXPECT_EQ(s[RunObs::kPotionRewardsIndex], 5.0f);
  EXPECT_EQ(s[RunObs::kChestIndex], 1.0f);
}

}  // namespace
}  // namespace minispire
