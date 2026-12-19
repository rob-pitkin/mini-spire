// The choice block's queued plane (docs/design/queued-cards.md, #43): a count
// per card type of the cards waiting in the card queue while a choice is open.
//
// Every fight is built: make_minimal_state gives one Jaw Worm, the player at
// 80/80 with 3 energy and empty piles. Each test adds the powers, potions and
// cards it reads. With one living enemy, every rolled target is slot 0.

#include <gtest/gtest.h>

#include <vector>

#include "action.h"
#include "combat_env.h"
#include "query.h"
#include "test_helpers.h"
#include "turn_loop.h"

namespace minispire {
namespace {

using testing::card_action;
using testing::make_minimal_state;

std::vector<Card> cards(std::initializer_list<CardId> ids) {
  std::vector<Card> out;
  for (CardId id : ids) out.push_back(Card{id});
  return out;
}

int drink(PotionId p) {
  return encode_action(ActionBlock::PotionUse, static_cast<int>(p), 0);
}

// Answer the open choice with the option offering `id`, as the agent would.
bool pick(CombatState& s, CardId id) {
  for (int i = 0; i < s.pending_choice.num_options; ++i) {
    const Card& o = s.pending_choice.options[i];
    if (o.card_id != id) continue;
    return apply_action(
        s, encode_action(ActionBlock::CardSelect, static_cast<int>(o.card_id),
                         0, cost_column(s, o)));
  }
  return false;
}

constexpr int kChoiceBase = CombatEnv::kTurnObsIndex + 1;
constexpr int kQueuedBase = kChoiceBase + CombatEnv::kChoiceQueuedOffset;

float queued_obs(const CombatEnv& env, CardId id) {
  return env.obs()[kQueuedBase + static_cast<int>(id)];
}

float queued_total(const CombatEnv& env) {
  float total = 0.0f;
  for (int i = 0; i < CombatEnv::kChoiceQueuedSize; ++i) {
    total += env.obs()[kQueuedBase + i];
  }
  return total;
}

// Duplication's copy of Burning Pact waits while Burning Pact's own choice is
// open (§2, case 1).
CombatState burning_pact_duplicated() {
  CombatState s = make_minimal_state(0);
  s.character.powers[Power::Duplication] = 1;
  s.current_hand = cards({CardId::BurningPact, CardId::Strike, CardId::Defend});
  s.draw_pile.assign(4, Card{CardId::Strike});
  EXPECT_TRUE(apply_action(s, card_action(CardId::BurningPact)));
  EXPECT_TRUE(s.pending_choice.active());
  return s;
}

TEST(QueuedCards, ADoubleTappedHeadbuttsReplayWaitsBehindItsChoice) {
  // The replay is queued before Headbutt's choice opens, in StS and here, so
  // one power and one card are enough.
  CombatState s = make_minimal_state(0);
  s.enemies[0].hp = 100;
  s.character.powers[Power::DoubleTap] = 1;
  s.current_hand = cards({CardId::Headbutt});
  s.discard_pile = cards({CardId::Strike, CardId::Defend});
  ASSERT_TRUE(apply_action(s, card_action(CardId::Headbutt)));
  ASSERT_TRUE(s.pending_choice.active());
  CombatEnv env(s);
  EXPECT_FLOAT_EQ(queued_obs(env, CardId::Headbutt), 1.0f);
  EXPECT_FLOAT_EQ(queued_total(env), 1.0f);

  // The replay then plays and opens its own choice. It was popped to be
  // played, so it is the choice's source and nothing waits.
  ASSERT_TRUE(pick(s, CardId::Strike));
  ASSERT_TRUE(s.pending_choice.active()) << "the replay's own choice";
  ASSERT_EQ(s.pending_choice.source_card, CardId::Headbutt);
  EXPECT_FLOAT_EQ(queued_total(CombatEnv(s)), 0.0f);
}

TEST(QueuedCards, TwoReplaysOfOneCardCountTwo) {
  // Double Tap and Duplication each queue a copy of Headbutt: one type, two
  // waiting cards.
  CombatState s = make_minimal_state(0);
  s.enemies[0].hp = 100;
  s.character.powers[Power::DoubleTap] = 1;
  s.character.powers[Power::Duplication] = 1;
  s.current_hand = cards({CardId::Headbutt});
  s.discard_pile = cards({CardId::Strike, CardId::Defend});
  ASSERT_TRUE(apply_action(s, card_action(CardId::Headbutt)));
  ASSERT_TRUE(s.pending_choice.active());
  const CombatEnv env(s);
  EXPECT_FLOAT_EQ(queued_obs(env, CardId::Headbutt), 2.0f);
  EXPECT_FLOAT_EQ(queued_total(env), 2.0f);
}

TEST(QueuedCards, DuplicationsCopyOfBurningPactIsCounted) {
  // §4's aliasing: without the plane, this state and the same play without
  // Duplication look the same, since the spent charge reads 0 in both.
  const CombatEnv duplicated(burning_pact_duplicated());
  EXPECT_FLOAT_EQ(queued_obs(duplicated, CardId::BurningPact), 1.0f);
  EXPECT_FLOAT_EQ(queued_total(duplicated), 1.0f);

  CombatState plain = make_minimal_state(0);
  plain.current_hand =
      cards({CardId::BurningPact, CardId::Strike, CardId::Defend});
  plain.draw_pile.assign(4, Card{CardId::Strike});
  ASSERT_TRUE(apply_action(plain, card_action(CardId::BurningPact)));
  ASSERT_TRUE(plain.pending_choice.active());
  EXPECT_FLOAT_EQ(queued_total(CombatEnv(plain)), 0.0f);
}

TEST(QueuedCards, DistilledChaossTakenCardsWaitBehindTheFirstOnesChoice) {
  // §2, case 2. Distilled Chaos takes Burning Pact, Bash and Strike (the top
  // is the back of draw_pile). Burning Pact plays first and opens its choice
  // with the other two waiting; it is the choice's source, not in the queue.
  CombatState s = make_minimal_state(0);
  s.enemies[0].hp = 100;
  s.potions = {PotionId::DistilledChaos};
  s.current_hand = cards({CardId::Strike, CardId::Defend});
  s.draw_pile = cards({CardId::Strike, CardId::Bash, CardId::BurningPact});
  ASSERT_TRUE(apply_action(s, drink(PotionId::DistilledChaos)));
  ASSERT_TRUE(s.pending_choice.active());
  ASSERT_EQ(s.pending_choice.source_card, CardId::BurningPact);
  const CombatEnv env(s);
  EXPECT_FLOAT_EQ(queued_obs(env, CardId::Bash), 1.0f);
  EXPECT_FLOAT_EQ(queued_obs(env, CardId::Strike), 1.0f);
  EXPECT_FLOAT_EQ(queued_obs(env, CardId::BurningPact), 0.0f);
  EXPECT_FLOAT_EQ(queued_total(env), 2.0f);
  EXPECT_EQ(env.choice_view().queued,
            (std::vector<CardId>{CardId::Bash, CardId::Strike}))
      << "front first";

  // Answered, the queue plays out and the plane is empty again.
  ASSERT_TRUE(pick(s, CardId::Defend));
  ASSERT_FALSE(s.pending_choice.active());
  ASSERT_TRUE(s.card_queue.empty());
  EXPECT_EQ(s.enemies[0].hp, 100 - 8 - 9) << "Bash, then Strike on Vulnerable";
  const CombatEnv after(s);
  EXPECT_FLOAT_EQ(queued_total(after), 0.0f);
  EXPECT_TRUE(after.choice_view().queued.empty());
}

TEST(QueuedCards, AnEndOfTurnAutoplayIsNotCounted) {
  // Built directly: play never puts an end-of-turn autoplay in the queue while
  // a choice is open (§2). It waits in the hand, where the hand plane counts
  // it, so the queued plane leaves it out.
  CombatState s = burning_pact_duplicated();
  QueuedPlay burn;
  burn.instance = Card{CardId::Burn};
  burn.end_of_turn = true;
  s.card_queue.push_back(burn);
  const CombatEnv env(s);
  EXPECT_FLOAT_EQ(queued_obs(env, CardId::Burn), 0.0f);
  EXPECT_FLOAT_EQ(queued_obs(env, CardId::BurningPact), 1.0f);
  EXPECT_EQ(env.choice_view().queued, std::vector<CardId>{CardId::BurningPact});
}

TEST(QueuedCards, ThePlaneIsScaledBy5) {
  // As the staged plane is: both count cards in a menu's context. Distilled
  // Chaos under Sacred Bark can queue 6 of one type, which reads 1.2.
  const auto scale = CombatEnv::obs_scale();
  for (int i = 0; i < CombatEnv::kChoiceQueuedSize; ++i) {
    ASSERT_EQ(scale[kQueuedBase + i], 5.0f) << i;
  }
}

}  // namespace
}  // namespace minispire
