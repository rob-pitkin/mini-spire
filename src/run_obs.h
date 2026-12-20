#pragma once

// The run observation (docs/design/run-env.md §4): CombatEnv's observation as
// its prefix, then the blocks only a run has. Raw values, as CombatEnv's are
// (Rob O8); the fixed normalisation constants are published with the Python
// surface (run-env.md step 4).
//
// Every offset is a constant here and is static_asserted against the one
// before it, so a block that changes size cannot leave a stale offset behind
// (v2-spec §5.4). Read these; never re-derive them.

#include <array>
#include <cstdint>

#include "combat_env.h"
#include "event.h"
#include "map.h"
#include "neow.h"
#include "run_state.h"

namespace minispire {

// What the choice block's kind float says out of a fight (Rob O3): the run's
// card screens. Encoded after the combat ChoiceKinds, at kNumChoiceKinds +
// the ordinal, so the two sets never share a value.
enum class RunScreenKind : uint8_t {
  CardReward,
  Bottle,
  Remove,
  Transform,
  TransformAndUpgrade,  // Astrolabe's: the relic's transforms are upgraded
  Upgrade,
  Offer,
  Store,
  Duplicate,
};

struct RunObs {
  // --- the prefix: CombatEnv's whole observation (Rob, 2026-09-14) ---
  static constexpr int kPrefixSize = CombatEnv::kObsSize;
  // The choice block's first float, inside the prefix.
  static constexpr int kChoiceIndex = CombatEnv::kTurnObsIndex + 1;
  // The choice header's source pile for a grid over the master deck. The
  // combat piles are 0 to 4 (hand, draw, discard, exhaust, generated).
  static constexpr float kMasterDeckPile = 5.0f;

  // --- the run-only blocks, in order ---
  static constexpr int kPhaseIndex = kPrefixSize;
  static constexpr int kPhaseSize = kNumPhases;  // one-hot over Phase

  // floor, the shop's removal price, removal used this shop.
  static constexpr int kScalarsIndex = kPhaseIndex + kPhaseSize;
  static constexpr int kScalarsSize = 3;

  // v2-spec §5.2.1 re-sized (events.md §6, E10). Zero outside an event.
  //   0 HP amount     1 second HP amount     2 Dead Adventurer's searches
  //   3 World of Goop's gold at stake        4 We Meet Again's gold
  //   5 Scrap Ooze's damage                  6 Scrap Ooze's chance (percent)
  //   7..9 Dead Adventurer's elite, one-hot (Sentries, Gremlin Nob, Lagavulin)
  static constexpr int kEventParamsIndex = kScalarsIndex + kScalarsSize;
  static constexpr int kEventParamsSize = 10;

  // Count of each card type in the master deck, then of its bottled copies.
  static constexpr int kMasterDeckIndex = kEventParamsIndex + kEventParamsSize;
  static constexpr int kBottledIndex = kMasterDeckIndex + kNumCardTypes;

  // The map (v2-spec §5.3–5.4): position = row * kMapWidth + column, where
  // row r is floor r + 1 (the Map action's numbering). Node types one-hot in
  // RoomType order; out-edges to columns c-1, c, c+1 on the next row; the
  // path walked; the current column.
  static constexpr int kMapTypesIndex = kBottledIndex + kNumCardTypes;
  static constexpr int kMapTypesSize = kMapWidth * kMapHeight * kNumRoomTypes;
  static constexpr int kMapEdgesIndex = kMapTypesIndex + kMapTypesSize;
  static constexpr int kMapEdgesSize = kMapWidth * kMapHeight * 3;
  static constexpr int kMapVisitedIndex = kMapEdgesIndex + kMapEdgesSize;
  static constexpr int kMapVisitedSize = kMapWidth * kMapHeight;
  static constexpr int kMapColumnIndex = kMapVisitedIndex + kMapVisitedSize;
  static constexpr int kMapColumnSize = kMapWidth;

  // The live event, one-hot, and the options its screen shows (Rob O6).
  static constexpr int kEventIndex = kMapColumnIndex + kMapColumnSize;
  static constexpr int kEventOptionsIndex = kEventIndex + kNumEvents;

  // The card rewards waiting behind the one on screen, in roll order (Rob
  // O4): at most 4 (Orrery's five), each up to 4 cards, each card the choice
  // block's slot (occupied, card id, damage, cost column).
  static constexpr int kMaxQueuedRewards = 4;
  static constexpr int kMaxRewardCards = 4;
  static constexpr int kQueuedRewardsIndex =
      kEventOptionsIndex + kNumEventOptionIds;
  static constexpr int kQueuedRewardsSize =
      kMaxQueuedRewards * kMaxRewardCards * CombatEnv::kChoiceSlotStride;

  // The shop's shelf at price + 1 (v2-spec §5.9), 0 where not offered: per
  // card type its cheapest unsold copy (Rob R4), per relic, per potion.
  static constexpr int kShopCardsIndex =
      kQueuedRewardsIndex + kQueuedRewardsSize;
  static constexpr int kShopRelicsIndex = kShopCardsIndex + kNumCardTypes;
  static constexpr int kShopPotionsIndex = kShopRelicsIndex + kNumRelics;

  // Potions waiting on a reward screen, a count per potion.
  static constexpr int kPotionRewardsIndex = kShopPotionsIndex + kNumPotions;

  // Neow's blessings on offer (multi-hot over NeowBonus), then slot 2's
  // drawback (one-hot over the four). Zero outside Neow.
  static constexpr int kNeowIndex = kPotionRewardsIndex + kNumPotions;
  static constexpr int kNeowSize = kNumNeowBonuses + kNumNeowDrawbacks;

  // A chest Cursed Key holds closed: its size, one-hot (treasure-room.md).
  static constexpr int kChestIndex = kNeowIndex + kNeowSize;
  static constexpr int kChestSize = 3;

  // The act's boss, one-hot over BossId (v2-spec §5.2 block 16): visible from
  // floor 1, so a human plans the act around it (§5.10 rule 3).
  static constexpr int kBossIndex = kChestIndex + kChestSize;
  static constexpr int kBossSize = kNumBosses;

  static constexpr int kSize = kBossIndex + kBossSize;

  // Writes `run`'s observation into out[0, kSize).
  static void write(const RunState& run, float* out);

  // The fixed scale of each float (run-env.md §6, Rob N1): CombatEnv's for the
  // prefix, then the run-only blocks'.
  static std::array<float, kSize> scale();
};

inline constexpr int kNumRunScreenKinds = 9;

// Which of the kinds above a deck choice is (Astrolabe's transform upgrades;
// Neow's and the events' do not). The observation's choice header and the
// TUI's grid view both read it.
RunScreenKind grid_kind(const PendingDeckChoice& choice);

// What the relic icons show out of a fight (relic_icon's context): Du-Vu
// Doll's curses in the master deck, and whether this room had a fight.
RelicIconContext run_relic_icon_context(const RunState& run);
static_assert(static_cast<int>(RunScreenKind::Duplicate) + 1 == kNumRunScreenKinds,
              "kNumRunScreenKinds is out of step with RunScreenKind");
static_assert(CombatEnv::kChoiceKindScale == kNumChoiceKinds + kNumRunScreenKinds,
              "the choice kind's scale must cover the run's kinds");

// The version of the observation and action layouts together (v2-spec §10.4,
// Rob N4). Reported with every published result. A test pins a digest of every
// offset and size, so the layout cannot change without this changing too.
// 2: the Slime Boss's enemy kind and block 16, the boss (bosses.md step 1).
// 3: Hexaghost's enemy kind, the intent's hit count and Burn+ (step 2).
// 4: the Guardian's enemy kind, and Mode Shift and Sharp Hide (step 3).
// 5: cost planes for the draw, discard and exhaust piles (pile-costs.md, #29).
// 6: the choice block's queued plane (queued-cards.md, #43).
inline constexpr int kLayoutVersion = 6;

static_assert(RunObs::kPrefixSize == 8773, "the prefix is CombatEnv's 8,773");
static_assert(RunObs::kSize == 11149,
              "the run observation is 11,149 floats (queued-cards.md). If this "
              "fires, a block changed size: update the design's table too.");

}  // namespace minispire
