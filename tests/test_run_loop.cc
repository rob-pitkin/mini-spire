// The run's action space (docs/design/run-env.md §2): which actions each
// screen makes legal, what each does, and a fuzz test that plays whole seeded
// runs through it.
//
// The per-screen tests build the state they need. The fuzz test asserts only
// what holds for every draw (CLAUDE.md, rule 3): no seed's run may stall, no
// legal action may be refused, no illegal one accepted, every run ends, and a
// replay reproduces it.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <random>
#include <vector>

#include "enemy.h"
#include "query.h"
#include "run_loop.h"
#include "run_state.h"
#include "turn_loop.h"

namespace minispire {
namespace {

// A run on the map with Neow behind it: a fresh run's state, built rather than
// chosen through, so no blessing's draw is involved.
RunState on_the_map(uint64_t seed = 1) {
  RunState run = RunState::start(seed);
  run.neow_blessings.clear();
  run.phase = Phase::Map;
  return run;
}

bool legal(const RunState& run, int action) {
  const std::vector<int> actions = run_legal_actions(run);
  return std::binary_search(actions.begin(), actions.end(), action);
}

int card_select(CardId id) {
  return encode_action(ActionBlock::CardSelect, static_cast<int>(id), 0,
                       printed_cost_column(id));
}

int potion_select(PotionId id) {
  return encode_action(ActionBlock::PotionSelect, static_cast<int>(id));
}

const int kDecline = encode_action(ActionBlock::Decline);

int count_id(const RunState& run, CardId id) {
  return static_cast<int>(std::count_if(
      run.master_deck.begin(), run.master_deck.end(),
      [id](const Card& c) { return c.card_id == id; }));
}

// ------------------------------------------------------------ the interface

TEST(RunLoop, TheMaskMarksExactlyTheLegalActions) {
  const RunState run = RunState::start(3);
  const std::vector<bool> mask = run_valid_actions(run);
  const std::vector<int> actions = run_legal_actions(run);
  ASSERT_EQ(mask.size(), static_cast<std::size_t>(kTotalActions));
  EXPECT_EQ(static_cast<std::size_t>(std::count(mask.begin(), mask.end(), true)),
            actions.size());
  for (int a : actions) EXPECT_TRUE(mask[a]) << a;
  EXPECT_TRUE(std::is_sorted(actions.begin(), actions.end()));
}

TEST(RunLoop, AnIllegalActionIsRefusedAndChangesNothing) {
  RunState run = RunState::start(3);
  const int a_map_move = encode_action(ActionBlock::Map, 0);
  ASSERT_FALSE(legal(run, a_map_move));
  EXPECT_FALSE(run_apply_action(run, a_map_move));
  EXPECT_FALSE(run_apply_action(run, -1));
  EXPECT_FALSE(run_apply_action(run, kTotalActions));
  EXPECT_EQ(run.phase, Phase::Neow);
  EXPECT_EQ(run.neow_blessings.size(), static_cast<std::size_t>(kNumNeowSlots));
}

// Pinned to the printed costs, because the tests below build their card
// actions with this function too: a fault in it would move both sides.
TEST(RunLoop, PrintedCostColumnIsTheNumberOnTheCard) {
  EXPECT_EQ(printed_cost_column(CardId::Strike), 1);
  EXPECT_EQ(printed_cost_column(CardId::Bash), 2);
  EXPECT_EQ(printed_cost_column(CardId::Bludgeon), 3);
  EXPECT_EQ(printed_cost_column(CardId::Offering), 0);
  EXPECT_EQ(printed_cost_column(CardId::Whirlwind), 0) << "X-cost is column 0";
  EXPECT_EQ(printed_cost_column(CardId::Regret), 0) << "unplayable is column 0";
}

// choose_path reads only the column, so the row is the mask's to check: a move
// naming another floor's row is refused.
TEST(RunLoop, AMapMoveOnAnotherFloorsRowIsRefused) {
  RunState run = on_the_map();
  const int column = run.available_paths().front();
  const int wrong_row = encode_action(ActionBlock::Map, 1 * kMapWidth + column);
  EXPECT_FALSE(run_apply_action(run, wrong_row));
  EXPECT_EQ(run.floor, 0);
}

TEST(RunLoop, NothingIsLegalOnceTheRunIsOver) {
  RunState run = on_the_map();
  run.outcome = Outcome::Lost;
  EXPECT_TRUE(run_legal_actions(run).empty());
}

// ------------------------------------------------------------------- Neow

TEST(RunLoop, NeowOffersItsFourBlessings) {
  RunState run = RunState::start(3);
  std::vector<int> expected;
  for (const NeowBlessing& b : run.neow_blessings) {
    expected.push_back(encode_action(ActionBlock::NeowBlessing,
                                     static_cast<int>(b.bonus)));
  }
  std::sort(expected.begin(), expected.end());
  EXPECT_EQ(run_legal_actions(run), expected);

  const NeowBonus taken = run.neow_blessings[1].bonus;
  ASSERT_TRUE(run_apply_action(
      run, encode_action(ActionBlock::NeowBlessing, static_cast<int>(taken))));
  EXPECT_TRUE(run.neow_blessings.empty());
}

// -------------------------------------------------------------------- map

// A move names the next floor's grid position, row `floor`, and goes to that
// column.
TEST(RunLoop, AMapMoveIsTheNextFloorsGridPosition) {
  RunState run = on_the_map();
  const std::vector<int> columns = run.available_paths();
  ASSERT_FALSE(columns.empty());
  std::vector<int> expected;
  for (int c : columns) {
    expected.push_back(encode_action(ActionBlock::Map, run.floor * kMapWidth + c));
  }
  std::sort(expected.begin(), expected.end());
  EXPECT_EQ(run_legal_actions(run), expected);

  ASSERT_TRUE(run_apply_action(
      run, encode_action(ActionBlock::Map, 0 * kMapWidth + columns.back())));
  EXPECT_EQ(run.floor, 1);
  EXPECT_EQ(run.column, columns.back());
}

// ------------------------------------------------------------------ combat

TEST(RunLoop, AFightUsesTheCombatEnginesMask) {
  RunState run = on_the_map();
  run.begin_combat(EncounterPool::Weak);
  ASSERT_EQ(run.phase, Phase::Combat);
  EXPECT_EQ(run_valid_actions(run), valid_actions(run.combat));
}

// A one-HP Jaw Worm and a Strike in hand, built: the Strike ends the fight,
// and the run then ends it too, which opens the reward screen.
TEST(RunLoop, TheActionThatWinsAFightEndsItForTheRun) {
  RunState run = on_the_map();
  run.begin_combat(EncounterPool::Weak);
  std::mt19937 rng(1);
  run.combat.enemies = {make_jaw_worm(rng)};
  run.combat.enemies[0].hp = 1;
  run.combat.current_hand = {Card{CardId::Strike}};
  run.combat.character.energy = 3;
  const int strike = encode_action(
      ActionBlock::Combat, static_cast<int>(CardId::Strike), 0,
      cost_column(run.combat, run.combat.current_hand[0]));

  ASSERT_TRUE(run_apply_action(run, strike));

  EXPECT_EQ(run.phase, Phase::Reward);
  EXPECT_FALSE(run.card_reward.empty());
}

// ------------------------------------------------------------ reward screen

TEST(RunLoop, ARewardScreenOffersItsCardsAndASkip) {
  RunState run = on_the_map();
  run.phase = Phase::Reward;
  run.card_reward = {Card{CardId::Anger}, Card{CardId::Clash},
                     Card{CardId::Cleave}};
  std::vector<int> expected = {card_select(CardId::Anger),
                               card_select(CardId::Clash),
                               card_select(CardId::Cleave), kDecline};
  std::sort(expected.begin(), expected.end());
  EXPECT_EQ(run_legal_actions(run), expected);

  ASSERT_TRUE(run_apply_action(run, card_select(CardId::Clash)));
  EXPECT_EQ(count_id(run, CardId::Clash), 1);
  EXPECT_EQ(run.phase, Phase::Map);
}

TEST(RunLoop, SingingBowlAddsTakeMaxHpToACardReward) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::SingingBowl);
  run.phase = Phase::Reward;
  run.card_reward = {Card{CardId::Anger}};
  EXPECT_TRUE(legal(run, encode_action(ActionBlock::TakeMaxHp)));
  run.card_reward.clear();
  run.pending_potion_rewards = {PotionId::FirePotion};
  EXPECT_FALSE(legal(run, encode_action(ActionBlock::TakeMaxHp)));
}

// A potion is claimed only into a free slot (Rob, R1): discarding makes one.
TEST(RunLoop, APotionRewardIsClaimedOnlyIntoAFreeSlot) {
  RunState run = on_the_map();
  run.phase = Phase::Reward;
  run.potions.assign(run.potion_slots, PotionId::BlockPotion);
  run.pending_potion_rewards = {PotionId::FirePotion};
  EXPECT_FALSE(legal(run, potion_select(PotionId::FirePotion)));
  const int discard = encode_action(ActionBlock::PotionDiscard,
                                    static_cast<int>(PotionId::BlockPotion));
  ASSERT_TRUE(run_apply_action(run, discard));
  ASSERT_TRUE(run_apply_action(run, potion_select(PotionId::FirePotion)));
  EXPECT_EQ(std::count(run.potions.begin(), run.potions.end(),
                       PotionId::FirePotion), 1);
  EXPECT_TRUE(run.pending_potion_rewards.empty());
}

// With only potions waiting, Decline is Proceed: the room is left, unclaimed
// potions with it.
TEST(RunLoop, DeclineOnAPotionOnlyScreenLeavesTheRoom) {
  RunState run = on_the_map();
  run.phase = Phase::Reward;
  run.pending_potion_rewards = {PotionId::FirePotion};
  ASSERT_TRUE(run_apply_action(run, kDecline));
  EXPECT_EQ(run.phase, Phase::Map);
  EXPECT_TRUE(run.pending_potion_rewards.empty());
}

// In a shop the same screen (Cauldron's) closes over the shelves.
TEST(RunLoop, DeclineOnAShopsPotionScreenStaysInTheShop) {
  RunState run = on_the_map();
  run.phase = Phase::Shop;
  run.pending_potion_rewards = {PotionId::FirePotion};
  ASSERT_TRUE(run_apply_action(run, kDecline));
  EXPECT_EQ(run.phase, Phase::Shop);
  EXPECT_TRUE(run.pending_potion_rewards.empty());
}

// ------------------------------------------------------------------- shop

RunState in_a_shop(int gold = 500) {
  RunState run = on_the_map();
  run.phase = Phase::Shop;
  run.gold = gold;
  run.shop_cards.clear();
  run.shop_relics.clear();
  run.shop_potions.clear();
  run.shop_remove_price = 75;
  return run;
}

// The Courier can put one card on the shelf twice (Rob, R4): the action buys
// the cheaper.
TEST(RunLoop, AShopCardOnTheShelfTwiceIsBoughtAtTheCheaperPrice) {
  RunState run = in_a_shop();
  run.shop_cards = {ShopItem{Card{CardId::Anger}, CardRarity::Common, 60},
                    ShopItem{Card{CardId::Anger}, CardRarity::Common, 30}};
  ASSERT_TRUE(run_apply_action(run, card_select(CardId::Anger)));
  EXPECT_EQ(run.gold, 470);
  EXPECT_FALSE(run.shop_cards[0].sold);
  EXPECT_TRUE(run.shop_cards[1].sold);
}

TEST(RunLoop, AShopPotionOnTheShelfTwiceIsBoughtAtTheCheaperPrice) {
  RunState run = in_a_shop();
  run.shop_potions = {ShopPotion{PotionId::FirePotion, 55},
                      ShopPotion{PotionId::FirePotion, 48}};
  ASSERT_TRUE(run_apply_action(run, potion_select(PotionId::FirePotion)));
  EXPECT_EQ(run.gold, 452);
  EXPECT_TRUE(run.shop_potions[1].sold);
}

TEST(RunLoop, OnlyWhatCanBePaidForIsOnOffer) {
  RunState run = in_a_shop(/*gold=*/50);
  run.shop_cards = {ShopItem{Card{CardId::Anger}, CardRarity::Common, 60}};
  run.shop_relics = {ShopRelic{RelicId::Anchor, 40}};
  run.shop_potions = {ShopPotion{PotionId::FirePotion, 55}};
  run.shop_remove_price = 75;
  EXPECT_FALSE(legal(run, card_select(CardId::Anger)));
  EXPECT_TRUE(legal(run, encode_action(ActionBlock::RelicSelect,
                                       static_cast<int>(RelicId::Anchor))));
  EXPECT_FALSE(legal(run, potion_select(PotionId::FirePotion)));
  EXPECT_FALSE(legal(run, encode_action(ActionBlock::Purpose, 0)));
  EXPECT_TRUE(legal(run, kDecline));
}

TEST(RunLoop, AShopPotionNeedsAFreeSlot) {
  RunState run = in_a_shop();
  run.shop_potions = {ShopPotion{PotionId::FirePotion, 55}};
  run.potions.assign(run.potion_slots, PotionId::BlockPotion);
  EXPECT_FALSE(legal(run, potion_select(PotionId::FirePotion)));
}

// The removal service opens a grid (R3); cancelling it spends nothing and
// keeps the service (R2); choosing a card pays and removes it.
TEST(RunLoop, CardRemovalOpensAGridThatCanBeCancelled) {
  RunState run = in_a_shop();
  const int open = encode_action(ActionBlock::Purpose, 0);
  ASSERT_TRUE(run_apply_action(run, open));
  ASSERT_TRUE(run.has_pending_deck_choice());
  EXPECT_TRUE(legal(run, kDecline));
  EXPECT_TRUE(legal(run, card_select(CardId::Strike)));
  EXPECT_FALSE(legal(run, open)) << "a second grid over the first";

  ASSERT_TRUE(run_apply_action(run, kDecline));
  EXPECT_FALSE(run.has_pending_deck_choice());
  EXPECT_EQ(run.gold, 500);
  EXPECT_EQ(run.phase, Phase::Shop);

  const int strikes = count_id(run, CardId::Strike);
  ASSERT_TRUE(run_apply_action(run, open));
  ASSERT_TRUE(run_apply_action(run, card_select(CardId::Strike)));
  EXPECT_EQ(count_id(run, CardId::Strike), strikes - 1);
  EXPECT_EQ(run.gold, 425);
  EXPECT_FALSE(legal(run, open)) << "one removal per shop";
}

// getGroupWithoutBottledCards: the shop's grid never lists a bottled card.
TEST(RunLoop, TheRemovalGridLeavesBottledCardsOut) {
  RunState run = in_a_shop();
  run.master_deck.clear();
  run.add_card(Card{CardId::Bash});
  run.master_deck[0].bottle = Bottle::Flame;
  EXPECT_FALSE(legal(run, encode_action(ActionBlock::Purpose, 0)))
      << "nothing the grid could take";
  run.add_card(Card{CardId::Strike});
  ASSERT_TRUE(run_apply_action(run, encode_action(ActionBlock::Purpose, 0)));
  EXPECT_FALSE(legal(run, card_select(CardId::Bash)));
  EXPECT_TRUE(legal(run, card_select(CardId::Strike)));
}

// --------------------------------------------------------------- campfire

RunState at_a_campfire() {
  RunState run = on_the_map();
  run.phase = Phase::Rest;
  return run;
}

int rest_option(RestOption option) {
  return encode_action(ActionBlock::RestOption, static_cast<int>(option));
}

TEST(RunLoop, SmithOpensAGridThatCanBeCancelled) {
  RunState run = at_a_campfire();
  ASSERT_TRUE(run_apply_action(run, rest_option(RestOption::Smith)));
  ASSERT_TRUE(run.has_pending_deck_choice());
  ASSERT_TRUE(run_apply_action(run, kDecline));
  EXPECT_EQ(run.phase, Phase::Rest) << "the campfire was used by a cancel";
  EXPECT_TRUE(legal(run, rest_option(RestOption::Rest)));

  ASSERT_TRUE(run_apply_action(run, rest_option(RestOption::Smith)));
  ASSERT_TRUE(run_apply_action(run, card_select(CardId::Bash)));
  EXPECT_EQ(count_id(run, CardId::Bash), 0);
  EXPECT_EQ(count_id(run, upgraded_card(CardId::Bash)), 1);
  EXPECT_EQ(run.phase, Phase::Map);
}

TEST(RunLoop, TokeOpensAGridThatCanBeCancelled) {
  RunState run = at_a_campfire();
  run.obtain_relic(RelicId::PeacePipe);
  const std::size_t deck = run.master_deck.size();
  ASSERT_TRUE(run_apply_action(run, rest_option(RestOption::Toke)));
  ASSERT_TRUE(run_apply_action(run, kDecline));
  EXPECT_EQ(run.master_deck.size(), deck);
  ASSERT_TRUE(run_apply_action(run, rest_option(RestOption::Toke)));
  ASSERT_TRUE(run_apply_action(run, card_select(CardId::Strike)));
  EXPECT_EQ(run.master_deck.size(), deck - 1);
  EXPECT_EQ(run.phase, Phase::Map);
}

// PeacePipe.addCampfireOption: Toke is usable only while some unbottled card
// can be removed.
TEST(RunLoop, TokeIsNotOfferedWithNothingItCouldTake) {
  RunState run = at_a_campfire();
  run.obtain_relic(RelicId::PeacePipe);
  run.master_deck.clear();
  run.add_card(Card{CardId::CurseOfTheBell});
  run.add_card(Card{CardId::Bash});
  run.master_deck[1].bottle = Bottle::Flame;
  const std::vector<RestOption> options = run.rest_options();
  EXPECT_EQ(std::count(options.begin(), options.end(), RestOption::Toke), 0);
}

// CampfireUI: with no option usable the room is complete, and the player walks
// on. Coffee Dripper takes Rest, and a fully upgraded deck takes Smith.
TEST(RunLoop, ACampfireWithNothingUsableCanBeLeft) {
  RunState run = at_a_campfire();
  run.obtain_relic(RelicId::CoffeeDripper);
  run.master_deck.clear();
  run.add_card(Card{upgraded_card(CardId::Bash)});
  ASSERT_TRUE(run.rest_options().empty());
  EXPECT_EQ(run_legal_actions(run), std::vector<int>{kDecline});
  ASSERT_TRUE(run_apply_action(run, kDecline));
  EXPECT_EQ(run.phase, Phase::Map);
}

TEST(RunLoop, ACampfireWithAnOptionCannotBeLeftWithoutOne) {
  const RunState run = at_a_campfire();
  EXPECT_FALSE(legal(run, kDecline));
}

// An elite that drops a Bottled relic opens its grid while the card reward
// waits: end_combat rolls the reward, then obtains the relics. The grid covers
// the reward screen, as StS's grid select does, so only the grid's cards are
// live until it is answered.
TEST(RunLoop, AGridCoversARewardScreen) {
  RunState run = on_the_map();
  run.phase = Phase::Reward;
  run.card_reward = {Card{CardId::Anger}};
  run.obtain_relic(RelicId::BottledFlame);
  ASSERT_TRUE(run.has_pending_deck_choice());
  EXPECT_FALSE(legal(run, card_select(CardId::Anger)));
  EXPECT_FALSE(legal(run, kDecline));
  EXPECT_TRUE(legal(run, card_select(CardId::Bash)));
}

// A forced grid (a Bottled relic's) has no cancel.
TEST(RunLoop, AForcedGridCannotBeCancelled) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::BottledFlame);
  ASSERT_TRUE(run.has_pending_deck_choice());
  EXPECT_FALSE(legal(run, kDecline));
  EXPECT_FALSE(run.cancel_deck_choice());
}

// ------------------------------------------------------------ the other rooms

TEST(RunLoop, AnEventOffersItsOptions) {
  for (int e = 0; e < kNumEvents; ++e) {
    RunState run = on_the_map();
    run.begin_event(static_cast<EventId>(e));
    if (run.phase != Phase::Event || run.has_pending_deck_choice()) continue;
    std::vector<int> expected;
    for (EventOption option : run.event_options()) {
      expected.push_back(encode_action(ActionBlock::EventOption,
                                       static_cast<int>(option)));
    }
    std::sort(expected.begin(), expected.end());
    EXPECT_EQ(run_legal_actions(run), expected) << "event " << e;
  }
}

TEST(RunLoop, AClosedChestOffersOpenAndLeave) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::CursedKey);
  run.floor = 9;
  run.enter_room(RoomType::Treasure);
  std::vector<int> expected = {encode_action(ActionBlock::OpenChest), kDecline};
  std::sort(expected.begin(), expected.end());
  EXPECT_EQ(run_legal_actions(run), expected);
  ASSERT_TRUE(run_apply_action(run, kDecline));
  EXPECT_EQ(run.phase, Phase::Map);
}

// Out of combat only Blood Potion, Fruit Juice and Entropic Brew can be drunk;
// every potion can be discarded.
TEST(RunLoop, TheBeltOffersDiscardsAndTheThreeDrinkablePotions) {
  RunState run = on_the_map();
  run.potions = {PotionId::FruitJuice, PotionId::FirePotion};
  auto use = [](PotionId id) {
    return encode_action(ActionBlock::PotionUse, static_cast<int>(id), 0);
  };
  auto discard = [](PotionId id) {
    return encode_action(ActionBlock::PotionDiscard, static_cast<int>(id));
  };
  EXPECT_TRUE(legal(run, use(PotionId::FruitJuice)));
  EXPECT_FALSE(legal(run, use(PotionId::FirePotion)));
  EXPECT_TRUE(legal(run, discard(PotionId::FruitJuice)));
  EXPECT_TRUE(legal(run, discard(PotionId::FirePotion)));

  const int max_hp = run.max_hp;
  ASSERT_TRUE(run_apply_action(run, use(PotionId::FruitJuice)));
  EXPECT_GT(run.max_hp, max_hp);
}

// ------------------------------------------------------------------ fuzz

// Outside a fight, uniformly random. In one, mostly "play something, and end
// the turn only when nothing else is legal", so runs reach the later floors;
// every so often a random end turn. The invariants hold whatever it picks.
int pick_action(const RunState& run, const std::vector<int>& actions,
                std::mt19937& rng) {
  if (run.phase == Phase::Combat) {
    std::vector<int> plays;
    for (int a : actions) {
      if (a != kEndTurnAction) plays.push_back(a);
    }
    const bool end_anyway =
        std::uniform_int_distribution<int>(0, 9)(rng) == 0;
    if (!plays.empty() && !end_anyway) {
      return plays[std::uniform_int_distribution<std::size_t>(
          0, plays.size() - 1)(rng)];
    }
  }
  return actions[std::uniform_int_distribution<std::size_t>(
      0, actions.size() - 1)(rng)];
}

// What a refused action must leave alone. Not the whole state, which has no
// equality, but every field a run's decisions move.
struct Snapshot {
  Phase phase;
  int floor, column, hp, max_hp, gold;
  std::size_t deck, relics, potions, choices, reward;
  bool operator==(const Snapshot& o) const {
    return phase == o.phase && floor == o.floor && column == o.column &&
           hp == o.hp && max_hp == o.max_hp && gold == o.gold &&
           deck == o.deck && relics == o.relics && potions == o.potions &&
           choices == o.choices && reward == o.reward;
  }
};

Snapshot snapshot(const RunState& run) {
  return {run.phase,
          run.floor,
          run.column,
          run.hp,
          run.max_hp,
          run.gold,
          run.master_deck.size(),
          run.relics.size(),
          run.potions.size(),
          run.pending_deck_choices.size(),
          run.card_reward.size()};
}

constexpr int kStepCap = 10000;  // v2-spec §12

struct Played {
  std::vector<int> actions;
  Outcome outcome;
  Snapshot end;
};

Played play_a_run(uint64_t seed) {
  RunState run = RunState::start(seed);
  std::mt19937 rng(static_cast<uint32_t>(seed) * 2654435761u);
  Played played;
  for (int step = 0; step < kStepCap && !run.is_terminal(); ++step) {
    const std::vector<int> actions = run_legal_actions(run);
    if (actions.empty()) {
      ADD_FAILURE() << "seed " << seed << ": no legal action in phase "
                    << static_cast<int>(run.phase) << " on floor " << run.floor;
      break;
    }
    // An illegal action, drawn at random, is refused and changes nothing.
    const int probe = std::uniform_int_distribution<int>(0, kTotalActions - 1)(rng);
    if (!std::binary_search(actions.begin(), actions.end(), probe)) {
      const Snapshot before = snapshot(run);
      EXPECT_FALSE(run_apply_action(run, probe)) << "seed " << seed;
      EXPECT_TRUE(snapshot(run) == before)
          << "seed " << seed << ": refused action " << probe << " changed the run";
    }
    const int action = pick_action(run, actions, rng);
    if (!run_apply_action(run, action)) {
      ADD_FAILURE() << "seed " << seed << ": legal action " << action
                    << " (block " << static_cast<int>(decode_action(action).block)
                    << ") refused in phase " << static_cast<int>(run.phase)
                    << " on floor " << run.floor;
      break;
    }
    played.actions.push_back(action);
  }
  EXPECT_TRUE(run.is_terminal())
      << "seed " << seed << ": the run did not end within " << kStepCap << " steps";
  played.outcome = run.outcome;
  played.end = snapshot(run);
  return played;
}

TEST(RunLoopFuzz, EverySeededRunPlaysThroughTheActionSpaceToAnEnd) {
  for (uint64_t seed = 1; seed <= 150; ++seed) {
    const Played played = play_a_run(seed);
    if (::testing::Test::HasFailure()) {
      ADD_FAILURE() << "stopping at seed " << seed;
      return;
    }

    // The same seed and the same actions give the same run.
    RunState replay = RunState::start(seed);
    for (int a : played.actions) ASSERT_TRUE(run_apply_action(replay, a));
    EXPECT_EQ(replay.outcome, played.outcome) << "seed " << seed;
    EXPECT_TRUE(snapshot(replay) == played.end) << "seed " << seed;
  }
}

}  // namespace
}  // namespace minispire
