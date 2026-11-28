// What a relic's icon shows, and the relic blocks of the combat observation
// (run-env.md §4, O2). The icon cases come from the decompiled relic classes:
// StS draws `counter` when it is above -1 and greys the icon through
// `grayscale`, and the engine's counter is not always that number.

#include <gtest/gtest.h>

#include <array>

#include "combat_env.h"
#include "relic.h"
#include "test_helpers.h"

namespace minispire {
namespace {

RelicIconContext in_a_fight(int turn) {
  RelicIconContext c;
  c.in_combat = true;
  c.turn_number = turn;
  c.fought_in_this_room = true;
  return c;
}

const RelicIconContext kOnTheMap{};

int icon(RelicId id, int counter, const RelicIconContext& c) {
  return relic_icon(HeldRelic{id, counter}, c);
}

TEST(RelicIcon, ChargesShowTheirNumberThenGreyOut) {
  EXPECT_EQ(icon(RelicId::Matryoshka, 2, kOnTheMap), 2);
  EXPECT_EQ(icon(RelicId::Matryoshka, -2, kOnTheMap), -1);
  EXPECT_EQ(icon(RelicId::NeowsLament, 3, in_a_fight(1)), 3);
  EXPECT_EQ(icon(RelicId::NeowsLament, -2, kOnTheMap), -1);
  EXPECT_EQ(icon(RelicId::WingBoots, 1, kOnTheMap), 1);
  EXPECT_EQ(icon(RelicId::NlothsHungryFace, -2, kOnTheMap), -1);
  // No number until spent: StS's counter is -1, the engine's 0.
  EXPECT_EQ(icon(RelicId::LizardTail, 0, kOnTheMap), 0);
  EXPECT_EQ(icon(RelicId::LizardTail, -2, kOnTheMap), -1);
  EXPECT_EQ(icon(RelicId::MawBank, 0, kOnTheMap), 0);
  EXPECT_EQ(icon(RelicId::MawBank, -2, kOnTheMap), -1);
}

// Omamori.setCounter(0) is its usedUp(): 0 is grey, not "no number".
TEST(RelicIcon, OmamoriGreysOutAtZero) {
  EXPECT_EQ(icon(RelicId::Omamori, 2, kOnTheMap), 2);
  EXPECT_EQ(icon(RelicId::Omamori, 1, kOnTheMap), 1);
  EXPECT_EQ(icon(RelicId::Omamori, 0, kOnTheMap), -1);
}

TEST(RelicIcon, RunLongCountersShowInAndOutOfFights) {
  for (RelicId id : {RelicId::PenNib, RelicId::Nunchaku, RelicId::InkBottle,
                     RelicId::HappyFlower, RelicId::IncenseBurner,
                     RelicId::Sundial, RelicId::TinyChest, RelicId::Girya}) {
    EXPECT_EQ(icon(id, 2, kOnTheMap), 2) << static_cast<int>(id);
    EXPECT_EQ(icon(id, 2, in_a_fight(3)), 2) << static_cast<int>(id);
  }
}

// onVictory sets -1: the per-fight counters show nothing outside a fight,
// whatever the engine's counter was left at.
TEST(RelicIcon, PerFightCountersShowOnlyInAFight) {
  for (RelicId id : {RelicId::Kunai, RelicId::Shuriken, RelicId::OrnamentalFan,
                     RelicId::LetterOpener, RelicId::Pocketwatch,
                     RelicId::VelvetChoker}) {
    EXPECT_EQ(icon(id, 2, in_a_fight(1)), 2) << static_cast<int>(id);
    EXPECT_EQ(icon(id, 2, kOnTheMap), 0) << static_cast<int>(id);
  }
}

// StS counts the turns up from 1 and greys the icon when it fires. The engine
// keys Horn Cleat and Captain's Wheel on the turn number, so their counters
// (a countdown) are not what is drawn: these pass the engine's value.
TEST(RelicIcon, TurnCountersCountUpThenGreyOut) {
  EXPECT_EQ(icon(RelicId::HornCleat, 2 - 1, in_a_fight(1)), 1);
  EXPECT_EQ(icon(RelicId::HornCleat, 2 - 2, in_a_fight(2)), -1);
  EXPECT_EQ(icon(RelicId::HornCleat, 2 - 5, in_a_fight(5)), -1);
  EXPECT_EQ(icon(RelicId::CaptainsWheel, 3 - 1, in_a_fight(1)), 1);
  EXPECT_EQ(icon(RelicId::CaptainsWheel, 3 - 2, in_a_fight(2)), 2);
  EXPECT_EQ(icon(RelicId::CaptainsWheel, 3 - 3, in_a_fight(3)), -1);
  EXPECT_EQ(icon(RelicId::StoneCalendar, 0, in_a_fight(7)), 7);
  EXPECT_EQ(icon(RelicId::StoneCalendar, 0, in_a_fight(8)), -1);
  for (RelicId id : {RelicId::HornCleat, RelicId::CaptainsWheel,
                     RelicId::StoneCalendar}) {
    EXPECT_EQ(icon(id, -4, kOnTheMap), 0) << static_cast<int>(id);
  }
}

// justEnteredRoom clears grayscale: grey from the fight until the next room.
TEST(RelicIcon, RoomGreysLastUntilTheNextRoom) {
  RelicIconContext after_the_fight;
  after_the_fight.fought_in_this_room = true;
  EXPECT_EQ(icon(RelicId::Anchor, 0, in_a_fight(1)), -1);
  EXPECT_EQ(icon(RelicId::Anchor, 0, after_the_fight), -1);
  EXPECT_EQ(icon(RelicId::Anchor, 0, kOnTheMap), 0);
  EXPECT_EQ(icon(RelicId::FossilizedHelix, 0, after_the_fight), -1);
  // Centennial Puzzle only once it has drawn (the engine's latch is 1).
  EXPECT_EQ(icon(RelicId::CentennialPuzzle, 0, in_a_fight(2)), 0);
  EXPECT_EQ(icon(RelicId::CentennialPuzzle, 1, in_a_fight(2)), -1);
  EXPECT_EQ(icon(RelicId::CentennialPuzzle, 1, after_the_fight), -1);
  EXPECT_EQ(icon(RelicId::CentennialPuzzle, 1, kOnTheMap), 0);
}

TEST(RelicIcon, DuVuDollShowsTheDecksCurses) {
  RelicIconContext c;
  c.curses_in_deck = 3;
  EXPECT_EQ(icon(RelicId::DuVuDoll, 0, c), 3);
}

// No number; armed, the relic glows.
TEST(RelicIcon, AncientTeaSetShowsWhetherItIsArmed) {
  EXPECT_EQ(icon(RelicId::AncientTeaSet, 1, kOnTheMap), 1);
  EXPECT_EQ(icon(RelicId::AncientTeaSet, 0, kOnTheMap), 0);
}

// Only the 30 relics whose classes draw a number or grey out show anything.
// A counter the engine keeps for its own bookkeeping is not drawn.
TEST(RelicIcon, AnyOtherRelicShowsNothing) {
  EXPECT_EQ(icon(RelicId::BurningBlood, 4, in_a_fight(1)), 0);
  EXPECT_EQ(icon(RelicId::CeramicFish, 4, kOnTheMap), 0);
  EXPECT_EQ(icon(RelicId::BagOfPreparation, -2, in_a_fight(1)), 0);
}

// ------------------------------------------------- the combat observation

TEST(RelicObs, HeldRelicsAndTheirIconsAreObserved) {
  CombatState s = minispire::testing::make_minimal_state(0);
  s.relics = {HeldRelic{RelicId::PenNib, 7},
              HeldRelic{RelicId::LizardTail, kLizardTailUsedUp}};
  std::array<float, CombatEnv::kObsSize> o{};
  CombatEnv::write_obs(s, o.data());
  const int held = CombatEnv::kRelicObsIndex;
  const int shown = CombatEnv::kRelicObsIndex + kNumRelics;
  EXPECT_EQ(o[held + static_cast<int>(RelicId::PenNib)], 1.0f);
  EXPECT_EQ(o[held + static_cast<int>(RelicId::LizardTail)], 1.0f);
  EXPECT_EQ(o[held + static_cast<int>(RelicId::Anchor)], 0.0f);
  EXPECT_EQ(o[shown + static_cast<int>(RelicId::PenNib)], 7.0f);
  EXPECT_EQ(o[shown + static_cast<int>(RelicId::LizardTail)], -1.0f);
}

// In a fight the master deck is the piles, so Du-Vu Doll counts their curses.
TEST(RelicObs, DuVuDollCountsTheCursesInEveryPile) {
  CombatState s = minispire::testing::make_minimal_state(0);
  s.relics = {HeldRelic{RelicId::DuVuDoll, 0}};
  s.current_hand.push_back(Card{CardId::Regret});
  s.discard_pile.push_back(Card{CardId::Injury});
  s.exhaust_pile.push_back(Card{CardId::Shame});
  std::array<float, CombatEnv::kObsSize> o{};
  CombatEnv::write_obs(s, o.data());
  EXPECT_EQ(o[CombatEnv::kRelicObsIndex + kNumRelics +
              static_cast<int>(RelicId::DuVuDoll)],
            3.0f);
}

TEST(RelicObs, TheRelicBlocksCloseTheObservation) {
  EXPECT_EQ(CombatEnv::kRelicObsIndex,
            CombatEnv::kPotionObsIndex + CombatEnv::kPotionObsSize);
  EXPECT_EQ(CombatEnv::kRelicObsSize, 2 * kNumRelics);
  EXPECT_EQ(CombatEnv::kObsSize,
            CombatEnv::kRelicObsIndex + CombatEnv::kRelicObsSize);
}

}  // namespace
}  // namespace minispire
