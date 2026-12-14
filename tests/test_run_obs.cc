// The run observation (docs/design/run-env.md §4): its layout, each block on a
// state built for it, the two parity rules of v2-spec §5.10, and a fuzz check
// that every observation a played run produces is finite and reproducible.
//
// The block tests construct their states. The fuzz asserts only what holds
// for every draw (CLAUDE.md, rule 3).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

#include "combat_env.h"
#include "run_loop.h"
#include "run_obs.h"
#include "run_state.h"

namespace minispire {
namespace {

using Obs = std::vector<float>;

Obs observe(const RunState& run) {
  Obs o(RunObs::kSize);
  RunObs::write(run, o.data());
  return o;
}

RunState on_the_map(uint64_t seed = 1) {
  RunState run = RunState::start(seed);
  run.neow_blessings.clear();
  run.phase = Phase::Map;
  return run;
}

float run_kind(RunScreenKind k) {
  return static_cast<float>(kNumChoiceKinds + static_cast<int>(k));
}

// ------------------------------------------------------------------ layout

TEST(RunObs, TheLayoutIsTheCombatPrefixThenTheRunBlocks) {
  EXPECT_EQ(RunObs::kPrefixSize, CombatEnv::kObsSize);
  EXPECT_EQ(RunObs::kPhaseIndex, RunObs::kPrefixSize);
  const int run_only = kNumPhases + 3 + 10 + 2 * kNumCardTypes +
                       kMapWidth * kMapHeight * (kNumRoomTypes + 3 + 1) +
                       kMapWidth + kNumEvents + kNumEventOptionIds + 4 * 4 * 4 +
                       kNumCardTypes + kNumRelics + kNumPotions + kNumPotions +
                       kNumNeowBonuses + kNumNeowDrawbacks + 3 + kNumBosses;
  EXPECT_EQ(RunObs::kSize, RunObs::kPrefixSize + run_only);
  EXPECT_EQ(RunObs::kSize, 10878);
}

// ------------------------------------------------------------------ prefix

TEST(RunObs, InAFightThePrefixIsTheCombatObservation) {
  RunState run = on_the_map();
  run.begin_combat(EncounterPool::Weak);
  const Obs o = observe(run);
  Obs combat(CombatEnv::kObsSize);
  CombatEnv::write_obs(run.combat, combat.data());
  EXPECT_TRUE(std::equal(combat.begin(), combat.end(), o.begin()));
}

// Rob O1: the top bar's HP, Max HP and gold, the belt and the relics; the
// fight's blocks are zero.
TEST(RunObs, OutOfAFightThePrefixHoldsWhatTheTopBarShows) {
  RunState run = on_the_map();
  run.hp = 61;
  run.max_hp = 83;
  run.gold = 140;
  run.potions = {PotionId::FirePotion, PotionId::FirePotion};
  run.obtain_relic(RelicId::PenNib);
  run.held_relic(RelicId::PenNib)->counter = 4;
  const Obs o = observe(run);
  EXPECT_EQ(o[0], 61.0f);
  EXPECT_EQ(o[1], 83.0f);
  EXPECT_EQ(o[CombatEnv::kGoldSlot], 140.0f);
  EXPECT_EQ(o[2], 0.0f) << "block is a fight's";
  EXPECT_EQ(o[CombatEnv::kPotionObsIndex + static_cast<int>(PotionId::FirePotion)], 2.0f);
  EXPECT_EQ(o[CombatEnv::kPotionObsIndex + kNumPotions],
            static_cast<float>(run.potion_slots));
  EXPECT_EQ(o[CombatEnv::kRelicObsIndex + static_cast<int>(RelicId::PenNib)], 1.0f);
  EXPECT_EQ(o[CombatEnv::kRelicObsIndex + kNumRelics +
              static_cast<int>(RelicId::PenNib)], 4.0f);
  for (int i = CombatEnv::kPlayerObsSize; i < CombatEnv::kTurnObsIndex + 1; ++i) {
    ASSERT_EQ(o[i], 0.0f) << "enemies, piles and turn are zero out of a fight: " << i;
  }
}

// A fight in this room greys Anchor until the next room is entered.
TEST(RunObs, AnchorStaysGreyAfterItsFightUntilTheNextRoom) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::Anchor);
  const int anchor = CombatEnv::kRelicObsIndex + kNumRelics +
                     static_cast<int>(RelicId::Anchor);
  run.begin_combat(EncounterPool::Weak);
  run.phase = Phase::Reward;  // the fight is over
  EXPECT_EQ(observe(run)[anchor], -1.0f);
  run.phase = Phase::Map;
  EXPECT_EQ(observe(run)[anchor], -1.0f) << "still grey on the map";
  run.enter_room(RoomType::Rest);
  EXPECT_EQ(observe(run)[anchor], 0.0f);
}

TEST(RunObs, DuVuDollCountsTheMasterDecksCursesOutOfAFight) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::DuVuDoll);
  run.add_card(Card{CardId::Regret});
  run.add_card(Card{CardId::Doubt});
  const int curses = static_cast<int>(std::count_if(
      run.master_deck.begin(), run.master_deck.end(), [](const Card& c) {
        return CARD_DATABASE.at(c.card_id).type == CardType::Curse;
      }));
  EXPECT_EQ(observe(run)[CombatEnv::kRelicObsIndex + kNumRelics +
                         static_cast<int>(RelicId::DuVuDoll)],
            static_cast<float>(curses));
}

// ---------------------------------------------------- the run's card screens

TEST(RunObs, ACardRewardIsInTheChoiceBlock) {
  RunState run = on_the_map();
  run.phase = Phase::Reward;
  run.card_reward = {Card{CardId::Anger}, Card{CardId::Bludgeon}};
  const Obs o = observe(run);
  const float* h = o.data() + RunObs::kChoiceIndex;
  EXPECT_EQ(h[0], 1.0f);
  EXPECT_EQ(h[1], run_kind(RunScreenKind::CardReward));
  EXPECT_EQ(h[2], 4.0f);
  EXPECT_EQ(h[3], static_cast<float>(static_cast<int>(CardId::None)));
  EXPECT_EQ(h[4], 1.0f) << "a reward can be skipped";
  EXPECT_EQ(h[7], 1.0f);
  const float* slot = h + CombatEnv::kChoiceHeaderSize + CombatEnv::kChoiceSlotStride;
  EXPECT_EQ(slot[0], 1.0f);
  EXPECT_EQ(slot[1], static_cast<float>(static_cast<int>(CardId::Bludgeon)));
  EXPECT_EQ(slot[2], static_cast<float>(CARD_DATABASE.at(CardId::Bludgeon).damage));
  EXPECT_EQ(slot[3], 3.0f);
}

TEST(RunObs, AForcedGridIsInTheChoiceBlockAndCoversTheReward) {
  RunState run = on_the_map();
  run.phase = Phase::Reward;
  run.card_reward = {Card{CardId::Anger}};
  run.obtain_relic(RelicId::BottledFlame);
  ASSERT_TRUE(run.has_pending_deck_choice());
  const Obs o = observe(run);
  const float* h = o.data() + RunObs::kChoiceIndex;
  EXPECT_EQ(h[1], run_kind(RunScreenKind::Bottle));
  EXPECT_EQ(h[2], RunObs::kMasterDeckPile);
  EXPECT_EQ(h[4], 0.0f) << "a Bottled relic's grid cannot be cancelled";
  const std::vector<CardId> candidates = run.deck_choice_candidates();
  const float* slots = h + CombatEnv::kChoiceHeaderSize;
  for (std::size_t i = 0; i < candidates.size(); ++i) {
    EXPECT_EQ(slots[i * CombatEnv::kChoiceSlotStride + 1],
              static_cast<float>(static_cast<int>(candidates[i])));
  }
  EXPECT_EQ(slots[candidates.size() * CombatEnv::kChoiceSlotStride], 0.0f);
}

TEST(RunObs, ACancellableGridSaysSo) {
  RunState run = on_the_map();
  run.phase = Phase::Shop;
  run.gold = 500;
  run.shop_remove_price = 75;
  ASSERT_TRUE(run.open_card_removal());
  const Obs o = observe(run);
  EXPECT_EQ(o[RunObs::kChoiceIndex + 1], run_kind(RunScreenKind::Remove));
  EXPECT_EQ(o[RunObs::kChoiceIndex + 4], 1.0f);
}

// A multi-pick grid shows the picks left and the cards already staged.
TEST(RunObs, AMultiPickGridShowsItsStagedCards) {
  RunState run = on_the_map();
  ASSERT_TRUE(run.queue_neow_deck_choice(DeckChoicePurpose::Transform, 2));
  ASSERT_TRUE(run.resolve_deck_choice(CardId::Strike));
  const Obs o = observe(run);
  const float* h = o.data() + RunObs::kChoiceIndex;
  EXPECT_EQ(h[1], run_kind(RunScreenKind::Transform)) << "Neow's do not upgrade";
  EXPECT_EQ(h[7], 1.0f);
  const float* staged = h + CombatEnv::kChoiceHeaderSize +
                        kNumOptionSlots * CombatEnv::kChoiceSlotStride;
  EXPECT_EQ(staged[static_cast<int>(CardId::Strike)], 1.0f);
}

// Astrolabe's transforms are upgraded; its grid says which kind it is.
TEST(RunObs, AstrolabesGridIsATransformAndUpgrade) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::Astrolabe);
  ASSERT_TRUE(run.has_pending_deck_choice());
  EXPECT_EQ(observe(run)[RunObs::kChoiceIndex + 1],
            run_kind(RunScreenKind::TransformAndUpgrade));
}

// --------------------------------------------------------- run-only blocks

TEST(RunObs, PhaseAndFloorAreObserved) {
  RunState run = on_the_map();
  run.floor = 6;
  const Obs o = observe(run);
  for (int p = 0; p < kNumPhases; ++p) {
    EXPECT_EQ(o[RunObs::kPhaseIndex + p], p == static_cast<int>(Phase::Map) ? 1.0f : 0.0f);
  }
  EXPECT_EQ(o[RunObs::kScalarsIndex], 6.0f);
}

TEST(RunObs, TheShopsRemovalPriceAndWhetherItIsUsed) {
  RunState run = on_the_map();
  run.phase = Phase::Shop;
  run.shop_remove_price = 100;
  Obs o = observe(run);
  EXPECT_EQ(o[RunObs::kScalarsIndex + 1], 100.0f);
  EXPECT_EQ(o[RunObs::kScalarsIndex + 2], 0.0f);
  run.shop_remove_price = -1;
  o = observe(run);
  EXPECT_EQ(o[RunObs::kScalarsIndex + 1], 0.0f);
  EXPECT_EQ(o[RunObs::kScalarsIndex + 2], 1.0f);
}

TEST(RunObs, TheMasterDeckAndItsBottledCards) {
  RunState run = on_the_map();
  const int strikes = static_cast<int>(std::count_if(
      run.master_deck.begin(), run.master_deck.end(),
      [](const Card& c) { return c.card_id == CardId::Strike; }));
  for (Card& c : run.master_deck) {
    if (c.card_id == CardId::Bash) c.bottle = Bottle::Flame;
  }
  const Obs o = observe(run);
  EXPECT_EQ(o[RunObs::kMasterDeckIndex + static_cast<int>(CardId::Strike)],
            static_cast<float>(strikes));
  EXPECT_EQ(o[RunObs::kBottledIndex + static_cast<int>(CardId::Bash)], 1.0f);
  EXPECT_EQ(o[RunObs::kBottledIndex + static_cast<int>(CardId::Strike)], 0.0f);
}

TEST(RunObs, TheMapsNodesAndEdgesAreTheGeneratedMap) {
  const RunState run = on_the_map();
  const Obs o = observe(run);
  for (int r = 0; r < kMapHeight; ++r) {
    for (int c = 0; c < kMapWidth; ++c) {
      const MapNode& node = run.map[r][c];
      const int p = r * kMapWidth + c;
      EXPECT_EQ(o[RunObs::kMapTypesIndex + p * kNumRoomTypes +
                  static_cast<int>(node.room)], 1.0f);
      for (const MapEdge& e : node.edges) {
        EXPECT_EQ(o[RunObs::kMapEdgesIndex + p * 3 + (e.dst_x - c + 1)], 1.0f);
      }
    }
  }
}

// v2-spec §5.10 rule 1: a `?` is rolled on entry and stays `?` on the map.
// Tiny Chest, one room short, makes this `?` a chest, so what it resolved into
// differs from Unknown (an event is recorded as Unknown, which would not).
TEST(RunObs, AQuestionMarkStaysUnknownAfterItIsEntered) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::TinyChest);
  run.held_relic(RelicId::TinyChest)->counter = kTinyChestRooms - 1;
  const int column = run.available_paths().front();
  run.map[0][column].room = RoomType::Unknown;
  ASSERT_TRUE(run.choose_path(column));
  ASSERT_EQ(run.current_room, RoomType::Treasure);
  const Obs o = observe(run);
  EXPECT_EQ(o[RunObs::kMapTypesIndex + column * kNumRoomTypes +
              static_cast<int>(RoomType::Unknown)], 1.0f);
  EXPECT_EQ(o[RunObs::kMapTypesIndex + column * kNumRoomTypes +
              static_cast<int>(RoomType::Treasure)], 0.0f);
  EXPECT_EQ(o[RunObs::kMapVisitedIndex + column], 1.0f);
  EXPECT_EQ(o[RunObs::kMapColumnIndex + column], 1.0f);
}

TEST(RunObs, ScrapOozesStakesAreObserved) {
  RunState run = on_the_map();
  run.begin_event(EventId::ScrapOoze);
  run.event.attempts = 2;
  const Obs o = observe(run);
  EXPECT_EQ(o[RunObs::kEventIndex + static_cast<int>(EventId::ScrapOoze)], 1.0f);
  EXPECT_EQ(o[RunObs::kEventParamsIndex + 5],
            static_cast<float>(kScrapOozeDamage + 2 * kScrapOozeDamageStep));
  EXPECT_EQ(o[RunObs::kEventParamsIndex + 6],
            static_cast<float>(kScrapOozeChance + 2 * kScrapOozeChanceStep));
  for (EventOption option : run.event_options()) {
    EXPECT_EQ(o[RunObs::kEventOptionsIndex + static_cast<int>(option)], 1.0f);
  }
  EXPECT_EQ(o[RunObs::kEventOptionsIndex +
              static_cast<int>(EventOption::BigFishBanana)], 0.0f);
}

TEST(RunObs, DeadAdventurersElite) {
  RunState run = on_the_map();
  run.begin_event(EventId::DeadAdventurer);
  run.event.elite = DeadAdventurerElite::Lagavulin;
  run.event.attempts = 1;
  const Obs o = observe(run);
  EXPECT_EQ(o[RunObs::kEventParamsIndex + 2], 1.0f);
  EXPECT_EQ(o[RunObs::kEventParamsIndex + 7], 0.0f);
  EXPECT_EQ(o[RunObs::kEventParamsIndex + 9], 1.0f);
}

TEST(RunObs, GoldenIdolsTwoHpAmounts) {
  RunState run = on_the_map();
  run.begin_event(EventId::GoldenIdol);
  const Obs o = observe(run);
  EXPECT_EQ(o[RunObs::kEventParamsIndex + 0], static_cast<float>(run.event.hp_amount));
  EXPECT_EQ(o[RunObs::kEventParamsIndex + 1], static_cast<float>(run.event.hp_amount2));
  EXPECT_GT(run.event.hp_amount, 0);
}

// The options are the event screen's; a grid over it hides them.
TEST(RunObs, AGridOverAnEventHidesItsOptions) {
  RunState run = on_the_map();
  run.begin_event(EventId::ScrapOoze);
  run.obtain_relic(RelicId::BottledFlame);
  ASSERT_TRUE(run.has_pending_deck_choice());
  const Obs o = observe(run);
  for (int i = 0; i < kNumEventOptionIds; ++i) {
    EXPECT_EQ(o[RunObs::kEventOptionsIndex + i], 0.0f);
  }
}

TEST(RunObs, QueuedRewardsAreObservedInRollOrder) {
  RunState run = on_the_map();
  run.phase = Phase::Reward;
  run.card_reward = {Card{CardId::Anger}};
  run.queued_card_rewards = {{Card{CardId::Clash}, Card{CardId::Cleave}},
                             {Card{CardId::Bludgeon}}};
  const Obs o = observe(run);
  auto slot = [&o](int reward, int card) {
    return o.data() + RunObs::kQueuedRewardsIndex +
           (reward * RunObs::kMaxRewardCards + card) * CombatEnv::kChoiceSlotStride;
  };
  EXPECT_EQ(slot(0, 0)[1], static_cast<float>(static_cast<int>(CardId::Clash)));
  EXPECT_EQ(slot(0, 1)[1], static_cast<float>(static_cast<int>(CardId::Cleave)));
  EXPECT_EQ(slot(0, 2)[0], 0.0f);
  EXPECT_EQ(slot(1, 0)[1], static_cast<float>(static_cast<int>(CardId::Bludgeon)));
  EXPECT_EQ(slot(1, 0)[3], 3.0f);
  EXPECT_EQ(slot(2, 0)[0], 0.0f);
}

// The cheapest unsold copy, at price + 1 (Rob R4, v2-spec §5.9).
TEST(RunObs, TheShelfShowsEachItemsPricePlusOne) {
  RunState run = on_the_map();
  run.phase = Phase::Shop;
  // Cheapest, first and last copy all differ.
  run.shop_cards = {ShopItem{Card{CardId::Anger}, CardRarity::Common, 45},
                    ShopItem{Card{CardId::Anger}, CardRarity::Common, 30},
                    ShopItem{Card{CardId::Anger}, CardRarity::Common, 60},
                    ShopItem{Card{CardId::Clash}, CardRarity::Common, 50, true}};
  run.shop_relics = {ShopRelic{RelicId::Anchor, 150}};
  run.shop_potions = {ShopPotion{PotionId::FirePotion, 50}};
  const Obs o = observe(run);
  EXPECT_EQ(o[RunObs::kShopCardsIndex + static_cast<int>(CardId::Anger)], 31.0f);
  EXPECT_EQ(o[RunObs::kShopCardsIndex + static_cast<int>(CardId::Clash)], 0.0f)
      << "a sold card is not offered";
  EXPECT_EQ(o[RunObs::kShopRelicsIndex + static_cast<int>(RelicId::Anchor)], 151.0f);
  EXPECT_EQ(o[RunObs::kShopPotionsIndex + static_cast<int>(PotionId::FirePotion)], 51.0f);
}

TEST(RunObs, PotionRewardsWaitingAreCounted) {
  RunState run = on_the_map();
  run.phase = Phase::Reward;
  run.pending_potion_rewards = {PotionId::FirePotion, PotionId::FirePotion,
                                PotionId::BlockPotion};
  const Obs o = observe(run);
  EXPECT_EQ(o[RunObs::kPotionRewardsIndex + static_cast<int>(PotionId::FirePotion)], 2.0f);
  EXPECT_EQ(o[RunObs::kPotionRewardsIndex + static_cast<int>(PotionId::BlockPotion)], 1.0f);
}

TEST(RunObs, NeowsBlessingsAndSlotTwosDrawback) {
  const RunState run = RunState::start(3);
  const Obs o = observe(run);
  for (const NeowBlessing& b : run.neow_blessings) {
    EXPECT_EQ(o[RunObs::kNeowIndex + static_cast<int>(b.bonus)], 1.0f);
  }
  const NeowDrawback drawback = run.neow_blessings[2].drawback;
  ASSERT_NE(drawback, NeowDrawback::None);
  EXPECT_EQ(o[RunObs::kNeowIndex + kNumNeowBonuses + static_cast<int>(drawback) - 1], 1.0f);
}

TEST(RunObs, AClosedChestShowsItsSize) {
  RunState run = on_the_map();
  run.phase = Phase::Treasure;
  run.closed_chest = ChestSize::Large;
  const Obs o = observe(run);
  EXPECT_EQ(o[RunObs::kChestIndex + 2], 1.0f);
  EXPECT_EQ(o[RunObs::kChestIndex + 0], 0.0f);
}

// v2-spec §5.10 rule 2: the draw pile is counted, so its order cannot show.
TEST(RunObs, TheDrawPilesOrderIsNotObserved) {
  RunState run = on_the_map();
  run.begin_combat(EncounterPool::Weak);
  RunState reordered = run;
  std::reverse(reordered.combat.draw_pile.begin(), reordered.combat.draw_pile.end());
  ASSERT_GT(run.combat.draw_pile.size(), 1u);
  EXPECT_EQ(observe(run), observe(reordered));
}

// ------------------------------------------------------------------- fuzz

int pick(const RunState& run, const std::vector<int>& actions, std::mt19937& rng) {
  if (run.phase == Phase::Combat && std::uniform_int_distribution<int>(0, 9)(rng) > 0) {
    std::vector<int> plays;
    for (int a : actions) if (a != kEndTurnAction) plays.push_back(a);
    if (!plays.empty()) {
      return plays[std::uniform_int_distribution<std::size_t>(0, plays.size() - 1)(rng)];
    }
  }
  return actions[std::uniform_int_distribution<std::size_t>(0, actions.size() - 1)(rng)];
}

// Every observation of a played run is finite, a fight's prefix is the combat
// observation, and the same seed and actions give the same observations.
TEST(RunObsFuzz, EveryObservationOfAPlayedRunIsFiniteAndReproducible) {
  for (uint64_t seed = 1; seed <= 40; ++seed) {
    RunState run = RunState::start(seed);
    std::mt19937 rng(static_cast<uint32_t>(seed) * 2246822519u);
    std::vector<int> actions_taken;
    Obs combat(CombatEnv::kObsSize);
    for (int step = 0; step < 10000 && !run.is_terminal(); ++step) {
      const Obs o = observe(run);
      for (int i = 0; i < RunObs::kSize; ++i) {
        ASSERT_TRUE(std::isfinite(o[i])) << "seed " << seed << " float " << i;
      }
      if (run.phase == Phase::Combat) {
        CombatEnv::write_obs(run.combat, combat.data());
        ASSERT_TRUE(std::equal(combat.begin(), combat.end(), o.begin()))
            << "seed " << seed;
      }
      const std::vector<int> legal = run_legal_actions(run);
      ASSERT_FALSE(legal.empty()) << "seed " << seed;
      const int a = pick(run, legal, rng);
      ASSERT_TRUE(run_apply_action(run, a)) << "seed " << seed;
      actions_taken.push_back(a);
    }
    RunState replay = RunState::start(seed);
    for (int a : actions_taken) ASSERT_TRUE(run_apply_action(replay, a));
    EXPECT_EQ(observe(replay), observe(run)) << "seed " << seed;
  }
}

}  // namespace
}  // namespace minispire
