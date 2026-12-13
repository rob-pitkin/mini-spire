// What runs after the last enemy dies (#74, docs/design/post-win-queue.md).
//
// StS's clearPostCombatActions keeps heals, block, the played card's pile move
// and DAMAGE-typed actions once every monster is dying, and removes the rest.
// These tests cover the engine's version of that filter (§9.2, R1–R4) and the
// divergences fixed with it (§4, D3, D5, D6). D1 is in test_bosses.cc, D2 in
// test_curse_effects.cc and D4 in test_turn_loop.cc.

#include <gtest/gtest.h>

#include <algorithm>
#include <random>

#include "action.h"
#include "enemy.h"
#include "relic.h"
#include "test_helpers.h"
#include "turn_loop.h"

namespace minispire {
namespace {

using minispire::testing::card_action;
using minispire::testing::make_minimal_state;

int count_in(const std::vector<Card>& pile, CardId id) {
  return static_cast<int>(std::count_if(
      pile.begin(), pile.end(), [id](const Card& c) { return c.card_id == id; }));
}

// One Jaw Worm at `hp` with no block, full energy, empty piles.
CombatState one_enemy_at(int hp) {
  CombatState s = make_minimal_state(0);
  s.enemies[0].hp = hp;
  s.enemies[0].current_block = 0;
  s.character.energy = 3;
  return s;
}

// ------------------------------------------------------------ the table

// The counts post-win-queue.md §9.3 states, so the doc and the code cannot
// drift apart without a test noticing.
TEST(PostWin, TheClassificationMatchesTheDesignTable) {
  int kept = 0, clears = 0, removed = 0, mixed = 0;
  for (int i = 0; i < kNumActionKinds; ++i) {
    switch (post_win_rule(static_cast<ActionKind>(i))) {
      case PostWinRule::Kept: ++kept; break;
      case PostWinRule::KeptAndClears: ++clears; break;
      case PostWinRule::Removed: ++removed; break;
      case PostWinRule::KeptIfUsesCard: ++mixed; break;
      case PostWinRule::Unclassified: ADD_FAILURE() << "kind " << i; break;
    }
  }
  EXPECT_EQ(kept + clears, 18);
  EXPECT_EQ(clears, 7);
  EXPECT_EQ(removed, 32);
  EXPECT_EQ(mixed, 2);
}

// An exhaust or discard survives only as the played card's own pile move.
TEST(PostWin, AnExhaustOrDiscardIsKeptOnlyAsAPileMove) {
  for (ActionKind k : {ActionKind::ExhaustCard, ActionKind::DiscardCard}) {
    Action a{k};
    EXPECT_FALSE(kept_after_win(a));
    a.uses_card = true;
    EXPECT_TRUE(kept_after_win(a));
  }
}

// --------------------------------------------------------- R1, the filter

// D3: Pommel Strike kills the last enemy over an empty draw pile. StS removes
// its DrawCardAction, so there is no reshuffle for Sundial to count, and its
// counter carries into the next fight.
TEST(PostWin, AKillingPommelStrikeDrawsNothingAndLeavesSundialAlone) {
  CombatState s = one_enemy_at(9);
  s.relics.push_back(HeldRelic{RelicId::Sundial, 0});
  s.current_hand.push_back(Card{CardId::PommelStrike});
  s.discard_pile.push_back(Card{CardId::Defend});

  ASSERT_TRUE(apply_action(s, card_action(CardId::PommelStrike, 0)));

  EXPECT_EQ(s.outcome, Outcome::Won);
  EXPECT_EQ(s.relics[0].counter, 0) << "the draw reshuffled";
  EXPECT_TRUE(s.current_hand.empty());
  EXPECT_EQ(count_in(s.discard_pile, CardId::Defend), 1);
}

// The killing card still reaches its pile: its pile move is UseCardAction.
TEST(PostWin, TheKillingCardStillReachesItsPile) {
  CombatState s = one_enemy_at(6);
  s.current_hand.push_back(Card{CardId::Strike});

  ASSERT_TRUE(apply_action(s, card_action(CardId::Strike, 0)));

  EXPECT_EQ(s.outcome, Outcome::Won);
  EXPECT_EQ(count_in(s.discard_pile, CardId::Strike), 1);
}

// A kill at the start of a turn (Mercury Hourglass's 3 to every enemy) leaves
// the turn's draw undone: the hook's DamageAllEnemiesAction filters the
// DrawCardAction queued behind it.
TEST(PostWin, ATurnStartKillLeavesTheDrawUndone) {
  CombatState s = one_enemy_at(3);
  s.enemies[0].last_move = MoveName::Chomp;  // attacks: no block to absorb it
  s.relics.push_back(HeldRelic{RelicId::MercuryHourglass, 0});
  for (int i = 0; i < 5; ++i) s.draw_pile.push_back(Card{CardId::Defend});

  ASSERT_TRUE(apply_action(s, kEndTurnAction));

  EXPECT_EQ(s.outcome, Outcome::Won);
  EXPECT_TRUE(s.current_hand.empty()) << "the turn's draw ran";
  EXPECT_EQ(s.draw_pile.size(), 5u);
}

// The filter runs after every clearing action while every enemy is dead, not
// once (R1). An action queued after the kill's filter, here Dark Embrace's
// draw from the pile move's exhaust, survives when nothing clears after it...
TEST(PostWin, AnActionQueuedAfterTheKillRunsIfNothingClearsAfterIt) {
  CombatState s = one_enemy_at(5);
  s.character.powers[Power::DarkEmbrace] = 1;
  s.draw_pile.push_back(Card{CardId::Defend});
  ActionQueue q;
  ResolutionContext ctx;
  Action hit{ActionKind::DealDamage};
  hit.actor = kPlayerSlot;
  hit.target = 0;
  hit.amount = 6;
  q.push_back(hit);
  Action move{ActionKind::ExhaustCard};
  move.carry(Card{CardId::Strike});
  move.uses_card = true;
  q.push_back(move);

  drain(s, q, ctx);

  EXPECT_EQ(count_in(s.current_hand, CardId::Defend), 1);
}

// ...and is removed when a later damage action finishes first: a
// DamageAction (Sharp Hide's thorns) or a LoseHPAction (Regret, Combust), both
// of which end by calling the filter.
TEST(PostWin, ALaterDamageOrHpLossFiltersAgain) {
  for (ActionKind later : {ActionKind::DealFixedDamage, ActionKind::LoseHp}) {
    SCOPED_TRACE(static_cast<int>(later));
    CombatState s = one_enemy_at(5);
    s.character.powers[Power::DarkEmbrace] = 1;
    s.draw_pile.push_back(Card{CardId::Defend});
    ActionQueue q;
    ResolutionContext ctx;
    Action hit{ActionKind::DealDamage};
    hit.actor = kPlayerSlot;
    hit.target = 0;
    hit.amount = 6;
    q.push_back(hit);
    Action move{ActionKind::ExhaustCard};
    move.carry(Card{CardId::Strike});
    move.uses_card = true;
    q.push_back(move);
    Action loss{later};
    loss.actor = 0;  // as an enemy's thorns; LoseHp ignores it
    loss.target = kPlayerSlot;
    loss.amount = 1;
    q.push_back(loss);

    drain(s, q, ctx);

    EXPECT_TRUE(s.current_hand.empty()) << "the second filter missed the draw";
    EXPECT_EQ(s.draw_pile.size(), 1u);
    EXPECT_EQ(s.character.hp, 79) << "the HP loss itself is kept";
  }
}

// A heal waiting at the kill is kept: Regen's heal comes after Combust's
// damage in the same end-of-turn hook (RegenAction is DAMAGE-typed in StS).
TEST(PostWin, RegenStillHealsAfterACombustKill) {
  CombatState s = one_enemy_at(1);
  s.character.hp = 50;
  s.character.powers[Power::Combust] = 1;
  s.character.combust_casts = 0;
  s.character.powers[Power::Regen] = 4;

  ASSERT_TRUE(apply_action(s, kEndTurnAction));

  EXPECT_EQ(s.outcome, Outcome::Won);
  EXPECT_EQ(s.character.hp, 54);
}

// ------------------------------------------------- R3, card-played hooks

// Ink Bottle's 10th card is a Strike that kills. StS queued the bottle's draw
// when the card was played, so the kill's filter removed it. The counter
// itself is a direct call and still resets.
TEST(PostWin, AKillingTenthCardGetsNoInkBottleDraw) {
  CombatState s = one_enemy_at(6);
  s.relics.push_back(HeldRelic{RelicId::InkBottle, 9});
  s.current_hand.push_back(Card{CardId::Strike});
  s.draw_pile.push_back(Card{CardId::Defend});

  ASSERT_TRUE(apply_action(s, card_action(CardId::Strike, 0)));

  EXPECT_EQ(s.outcome, Outcome::Won);
  EXPECT_EQ(s.relics[0].counter, 0);
  EXPECT_TRUE(s.current_hand.empty()) << "Ink Bottle drew after the kill";
  EXPECT_EQ(s.draw_pile.size(), 1u);
}

// Block from a card-played hook is kept, and absorbs damage after the win:
// Rage's block lands before Sharp Hide's thorns, as both were queued at play
// in StS (player powers before monster powers in UseCardAction).
TEST(PostWin, RagesBlockAfterAKillAbsorbsSharpHide) {
  std::mt19937 rng(75);
  CombatState s = make_minimal_state(0);
  Enemy g = make_the_guardian(rng);
  g.powers.erase(Power::ModeShift);
  g.powers[Power::SharpHide] = 3;
  g.hp = 6;
  s.enemies = {std::move(g)};
  s.is_boss = true;
  s.character.hp = 3;
  s.character.energy = 3;
  s.character.powers[Power::Rage] = 3;
  s.current_hand.push_back(Card{CardId::Strike});

  ASSERT_TRUE(apply_action(s, card_action(CardId::Strike, 0)));

  EXPECT_EQ(s.outcome, Outcome::Won);
  EXPECT_EQ(s.character.hp, 3);
}

// ---------------------------------------------------------- D5, D6

// A killing Headbutt opens no choice: its DiscardPileToTopOfDeckAction is
// removed. Headbutt itself still reaches the discard pile.
TEST(PostWin, AKillingHeadbuttOpensNoChoice) {
  CombatState s = one_enemy_at(9);
  s.current_hand.push_back(Card{CardId::Headbutt});
  s.discard_pile.push_back(Card{CardId::Strike});
  s.discard_pile.push_back(Card{CardId::Defend});

  ASSERT_TRUE(apply_action(s, card_action(CardId::Headbutt, 0)));

  EXPECT_EQ(s.outcome, Outcome::Won);
  EXPECT_FALSE(s.pending_choice.active());
  EXPECT_EQ(count_in(s.discard_pile, CardId::Headbutt), 1);
  EXPECT_EQ(s.discard_pile.size(), 3u);
}

// Feed raises max HP inside the killing action, before Sharp Hide's thorns
// land. At 2 HP: 2 + 3 - 3 = 2, and the fight is won.
TEST(PostWin, AKillingFeedOnASharpHideGuardianHealsBeforeTheThorns) {
  std::mt19937 rng(74);
  CombatState s = make_minimal_state(0);
  Enemy g = make_the_guardian(rng);
  g.powers.erase(Power::ModeShift);
  g.powers[Power::SharpHide] = 3;
  g.hp = 5;
  s.enemies = {std::move(g)};
  s.is_boss = true;
  s.character.hp = 2;
  s.character.energy = 3;
  const int max_hp = s.character.max_hp;
  s.current_hand.push_back(Card{CardId::Feed});

  ASSERT_TRUE(apply_action(s, card_action(CardId::Feed, 0)));

  EXPECT_EQ(s.enemies[0].hp, 0);
  EXPECT_EQ(s.outcome, Outcome::Won);
  EXPECT_EQ(s.character.max_hp, max_hp + 3);
  EXPECT_EQ(s.character.hp, 2);
}

// Hand of Greed's gold comes from the killing hit too, and is kept.
TEST(PostWin, AKillingHandOfGreedStillGainsItsGold) {
  CombatState s = one_enemy_at(20);
  s.current_hand.push_back(Card{CardId::HandOfGreed});
  const int gold = s.gold;

  ASSERT_TRUE(apply_action(s, card_action(CardId::HandOfGreed, 0)));

  EXPECT_EQ(s.outcome, Outcome::Won);
  EXPECT_EQ(s.gold, gold + 20);
}

// Reaper's heal is kept too. StS queues its HealAction with addToBot, after
// the card's other actions, which is where the engine's late drain puts it.
TEST(PostWin, AKillingReaperStillHeals) {
  CombatState s = one_enemy_at(4);
  s.character.hp = 50;
  s.current_hand.push_back(Card{CardId::Reaper});

  ASSERT_TRUE(apply_action(s, card_action(CardId::Reaper, 0)));

  EXPECT_EQ(s.outcome, Outcome::Won);
  EXPECT_EQ(s.character.hp, 54);
}

}  // namespace
}  // namespace minispire
