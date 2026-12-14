// What each copy costs, in the hand and in every pile (#29,
// docs/design/pile-costs.md).
//
// CorruptionWrites.*: StS writes Corruption's 0 into a Skill's cost layers at
// six points, rather than answering "every Skill costs 0" as a query (§4.1,
// C1–C6). A test per write.
//
// PileCostPlanes.*: the observation's cost planes for the draw, discard and
// exhaust piles (§6, option A): each copy counted at the cost its pile screen
// shows (§2).

#include <gtest/gtest.h>

#include "action.h"
#include "combat_env.h"
#include "query.h"
#include "test_helpers.h"
#include "turn_loop.h"

namespace minispire {
namespace {

using minispire::testing::card_action;
using minispire::testing::make_minimal_state;

void run(CombatState& s, const Action& a) {
  ActionQueue q;
  ResolutionContext ctx;
  q.push_back(a);
  drain(s, q, ctx);
}

void apply_corruption(CombatState& s) {
  Action a{ActionKind::ApplyPower};
  a.target = kPlayerSlot;
  a.power = Power::Corruption;
  a.amount = 1;
  run(s, a);
}

// A copy whose combat cost is `cost`, as a Snecko roll, Madness, or a card
// made after Corruption was applied would leave it.
Card at_combat_cost(CardId id, int cost) {
  Card c{id};
  set_combat_cost(c, cost);
  return c;
}

CombatState fight() {
  CombatState s = make_minimal_state(0);
  s.enemies[0].hp = 200;
  s.character.energy = 3;
  return s;
}

// --------------------------------------------------------------- C1

// Applied, Corruption zeroes every Skill in the hand and all three piles. An
// Attack keeps its cost, and so does an X-cost Skill: both StS setters leave a
// negative cost alone.
TEST(CorruptionWrites, ApplyingItZeroesEverySkillInEveryPile) {
  CombatState s = fight();
  s.current_hand.push_back(Card{CardId::Shockwave});
  s.draw_pile.push_back(Card{CardId::Shockwave});
  s.discard_pile.push_back(Card{CardId::Shockwave});
  s.exhaust_pile.push_back(Card{CardId::Shockwave});
  s.draw_pile.push_back(Card{CardId::Strike});
  s.draw_pile.push_back(Card{CardId::Transmutation});

  apply_corruption(s);

  for (const std::vector<Card>* pile :
       {&s.current_hand, &s.draw_pile, &s.discard_pile, &s.exhaust_pile}) {
    for (const Card& c : *pile) {
      if (c.card_id != CardId::Shockwave) continue;
      EXPECT_EQ(instance_effective_cost(s, c), 0);
      EXPECT_EQ(combat_layer_cost(c), 0) << "a combat write, not a turn one";
    }
  }
  EXPECT_EQ(instance_effective_cost(s, s.draw_pile[1]), 1) << "the Strike";
  EXPECT_EQ(instance_effective_cost(s, s.draw_pile[2]), kXCost);
  // The X-cost card's layer too: a 0 written there would let Confusion roll it.
  EXPECT_EQ(combat_layer_cost(s.draw_pile[2]), kXCost);
}

// A Skill created in a pile after Corruption was applied shows its printed
// cost there: ShowCardAndAddToDiscardEffect has no Corruption check.
TEST(CorruptionWrites, ASkillMadeInThePilesAfterwardsShowsItsPrintedCost) {
  CombatState s = fight();
  apply_corruption(s);
  Action made{ActionKind::AddCardToPile};
  made.amount = static_cast<int>(GeneratedPile::Discard);
  made.card = CardId::Shockwave;
  run(s, made);

  ASSERT_EQ(s.discard_pile.size(), 1u);
  EXPECT_EQ(instance_effective_cost(s, s.discard_pile[0]), 2);
}

// --------------------------------------------------------------- C2

// Drawn, a Skill costs 0 for the turn. Its combat cost is untouched, so once
// it is back in a pile it shows that cost again, as a Snecko-rolled Skill
// shows its roll in StS.
TEST(CorruptionWrites, ADrawnSkillCostsNothingAndShowsItsCostOnceDiscarded) {
  CombatState s = fight();
  apply_corruption(s);
  s.draw_pile.push_back(at_combat_cost(CardId::Shockwave, 2));
  {
    Action draw{ActionKind::DrawCards};
    draw.amount = 1;
    run(s, draw);
  }
  ASSERT_EQ(s.current_hand.size(), 1u);
  EXPECT_EQ(instance_effective_cost(s, s.current_hand[0]), 0);
  EXPECT_EQ(combat_layer_cost(s.current_hand[0]), 2);

  Action discard{ActionKind::DiscardCard};
  discard.carry(s.current_hand[0]);
  s.current_hand.clear();
  run(s, discard);
  ASSERT_EQ(s.discard_pile.size(), 1u);
  EXPECT_EQ(instance_effective_cost(s, s.discard_pile[0]), 2);
}

// --------------------------------------------------------------- C3, C4

// A Skill generated into the hand costs 0 this turn; one a full hand sends to
// the discard keeps its cost.
TEST(CorruptionWrites, ASkillGeneratedIntoTheHandCostsNothing) {
  CombatState s = fight();
  apply_corruption(s);
  Action made{ActionKind::AddCardToPile};
  made.amount = static_cast<int>(GeneratedPile::Hand);
  made.card = CardId::Shockwave;
  run(s, made);
  ASSERT_EQ(s.current_hand.size(), 1u);
  EXPECT_EQ(instance_effective_cost(s, s.current_hand[0]), 0);

  for (int i = 0; i < 9; ++i) s.current_hand.push_back(Card{CardId::Strike});
  run(s, made);
  ASSERT_EQ(s.discard_pile.size(), 1u) << "the hand was full";
  EXPECT_EQ(instance_effective_cost(s, s.discard_pile[0]), 2);
}

// A card moved into the hand from a pile gets no write (Secret Technique).
TEST(CorruptionWrites, AMoveIntoTheHandWritesNothing) {
  CombatState s = fight();
  apply_corruption(s);
  add_card_to_hand(s, at_combat_cost(CardId::Shockwave, 2));
  EXPECT_EQ(instance_effective_cost(s, s.current_hand[0]), 2);
}

// A copy with no instance state shows its printed cost: Corruption is written
// into copies, not answered for a card type.
TEST(CorruptionWrites, ACopyWithNoStateShowsItsPrintedCost) {
  CombatState s = fight();
  apply_corruption(s);
  EXPECT_EQ(effective_cost(s, CardId::Shockwave), 2);
}

// Exhume's card costs 0 this turn (ExhumeAction's own check). A lone card in
// the exhaust pile is chosen without asking.
TEST(CorruptionWrites, AnExhumedSkillCostsNothing) {
  CombatState s = fight();
  s.current_hand.push_back(Card{CardId::Exhume});  // in hand: C1 zeroes it
  apply_corruption(s);
  s.exhaust_pile.push_back(at_combat_cost(CardId::Shockwave, 2));

  ASSERT_TRUE(apply_action(s, card_action(CardId::Exhume, 0, 0)));

  ASSERT_FALSE(s.pending_choice.active());
  ASSERT_EQ(s.current_hand.size(), 1u);
  EXPECT_EQ(s.current_hand[0].card_id, CardId::Shockwave);
  EXPECT_EQ(instance_effective_cost(s, s.current_hand[0]), 0);
}

// --------------------------------------------------------------- C5

// After a discard, a draw or an exhaust, a Skill in hand with a cost this
// turn gets its combat cost zeroed (onCardDrawOrDiscard).
TEST(CorruptionWrites, ADiscardDrawOrExhaustZeroesASkillInHand) {
  for (int event = 0; event < 3; ++event) {
    SCOPED_TRACE(event);
    CombatState s = fight();
    apply_corruption(s);
    add_card_to_hand(s, at_combat_cost(CardId::Shockwave, 2));
    ASSERT_EQ(instance_effective_cost(s, s.current_hand[0]), 2);
    if (event == 0) {
      Action discard{ActionKind::DiscardCard};
      discard.carry(Card{CardId::Strike});
      run(s, discard);
    } else if (event == 1) {
      s.draw_pile.push_back(Card{CardId::Strike});
      Action draw{ActionKind::DrawCards};
      draw.amount = 1;
      run(s, draw);
    } else {
      Action exhaust{ActionKind::ExhaustCard};
      exhaust.carry(Card{CardId::Strike});
      run(s, exhaust);
    }
    EXPECT_EQ(instance_effective_cost(s, s.current_hand[0]), 0);
    EXPECT_EQ(combat_layer_cost(s.current_hand[0]), 0);
  }
}

// A card created in the discard runs no such pass: it goes through
// discardPile.addToTop, not moveToDiscardPile.
TEST(CorruptionWrites, ACardMadeInTheDiscardZeroesNothing) {
  CombatState s = fight();
  apply_corruption(s);
  add_card_to_hand(s, at_combat_cost(CardId::Shockwave, 2));
  Action made{ActionKind::AddCardToPile};
  made.amount = static_cast<int>(GeneratedPile::Discard);
  made.card = CardId::Slimed;
  run(s, made);
  EXPECT_EQ(instance_effective_cost(s, s.current_hand[0]), 2);
}

// --------------------------------------------------------------- C6

// A Skill that shows 2 in hand under Corruption is playable with 2 energy and
// spends none (useCard); with 1 it is not playable (hasEnoughEnergy reads the
// cost it shows).
TEST(CorruptionWrites, ASkillPlayedUnderItSpendsNoEnergyWhateverItShows) {
  CombatState s = fight();
  apply_corruption(s);
  add_card_to_hand(s, at_combat_cost(CardId::Shockwave, 2));
  s.character.energy = 1;
  EXPECT_FALSE(valid_actions(s)[card_action(CardId::Shockwave, 0, 2)]);

  s.character.energy = 2;
  ASSERT_TRUE(valid_actions(s)[card_action(CardId::Shockwave, 0, 2)]);
  ASSERT_TRUE(apply_action(s, card_action(CardId::Shockwave, 0, 2)));
  EXPECT_EQ(s.character.energy, 2);
  EXPECT_EQ(s.exhaust_pile.size(), 1u) << "Corruption still exhausts it";
}

// An Attack is untouched by all of it, and still pays.
TEST(CorruptionWrites, AnAttackStillPays) {
  CombatState s = fight();
  apply_corruption(s);
  s.current_hand.push_back(Card{CardId::Strike});
  ASSERT_TRUE(apply_action(s, card_action(CardId::Strike, 0)));
  EXPECT_EQ(s.character.energy, 2);
}

// ======================================================= the pile cost planes

constexpr int kHand = 0, kDraw = 1, kDiscard = 2, kExhaust = 3;

// The count of `id` in pile `pile`'s cost plane `cost`, read through the
// published layout, not re-derived.
float plane(const CombatEnv& env, int pile, int cost, CardId id) {
  const int pile_base = CombatEnv::kTurnObsIndex - CombatEnv::kPileObsSize;
  const int first =
      pile_base + CombatEnv::cost_plane(pile, cost) * kNumCardTypes;
  return env.obs()[first + static_cast<int>(id)];
}

// Every cost plane of one pile, summed for one card type.
float in_any_cost_plane(const CombatEnv& env, int pile, CardId id) {
  float total = 0.0f;
  for (int cost = 0; cost < CombatEnv::kNumCostPlanes; ++cost) {
    total += plane(env, pile, cost, id);
  }
  return total;
}

// Blood for Blood in the draw pile drops a point per HP loss, and the draw
// pile's plane shows it: the common case #29 is about.
TEST(PileCostPlanes, BloodForBloodInTheDrawPileShowsItsDrop) {
  CombatState s = fight();
  s.draw_pile.push_back(Card{CardId::BloodForBlood});
  Action loss{ActionKind::LoseHp};
  loss.amount = 1;
  run(s, loss);
  run(s, loss);
  CombatEnv env(s);
  EXPECT_FLOAT_EQ(plane(env, kDraw, 2, CardId::BloodForBlood), 1.0f);
  EXPECT_FLOAT_EQ(in_any_cost_plane(env, kDraw, CardId::BloodForBlood), 1.0f);
}

// Forethought's card at the bottom of the draw pile is free once: 0.
TEST(PileCostPlanes, AForethoughtCardShowsZeroInTheDrawPile) {
  CombatState s = fight();
  Action under{ActionKind::PlaceOnBottomOfDraw};
  under.carry(Card{CardId::Bash});
  run(s, under);
  CombatEnv env(s);
  EXPECT_FLOAT_EQ(plane(env, kDraw, 0, CardId::Bash), 1.0f);
}

// A copy at 0 for the combat (Madness) keeps it in the discard and the
// exhaust pile.
TEST(PileCostPlanes, AMadnessCopyShowsZeroInTheDiscardAndExhaustPiles) {
  CombatState s = fight();
  s.discard_pile.push_back(at_combat_cost(CardId::Bash, 0));
  s.exhaust_pile.push_back(at_combat_cost(CardId::Bash, 0));
  CombatEnv env(s);
  EXPECT_FLOAT_EQ(plane(env, kDiscard, 0, CardId::Bash), 1.0f);
  EXPECT_FLOAT_EQ(plane(env, kExhaust, 0, CardId::Bash), 1.0f);
}

// A discount for this turn only is gone once the card reaches a pile
// (resetAttributes on arrival): the discard shows the printed 2.
TEST(PileCostPlanes, ATurnOnlyDiscountIsGoneInAPile) {
  CombatState s = fight();
  Card free_this_turn{CardId::Bash};
  set_turn_cost(free_this_turn, 0);
  Action discard{ActionKind::DiscardCard};
  discard.carry(free_this_turn);
  run(s, discard);
  CombatEnv env(s);
  EXPECT_FLOAT_EQ(plane(env, kDiscard, 2, CardId::Bash), 1.0f);
  EXPECT_FLOAT_EQ(plane(env, kDiscard, 0, CardId::Bash), 0.0f);
}

// A Snecko roll lives in the combat layer, so a rolled copy back in the
// discard shows its roll (set on the card here, not rolled).
TEST(PileCostPlanes, ARolledCopyShowsItsRollInThePile) {
  CombatState s = fight();
  s.discard_pile.push_back(at_combat_cost(CardId::Strike, 3));
  s.discard_pile.push_back(Card{CardId::Strike});
  CombatEnv env(s);
  EXPECT_FLOAT_EQ(plane(env, kDiscard, 3, CardId::Strike), 1.0f);
  EXPECT_FLOAT_EQ(plane(env, kDiscard, 1, CardId::Strike), 1.0f);
}

// X-cost and unplayable cards are in each pile's count plane and in none of
// its cost planes, as in the hand.
TEST(PileCostPlanes, XCostAndUnplayableCardsHaveNoCostPlane) {
  CombatState s = fight();
  for (std::vector<Card>* pile :
       {&s.draw_pile, &s.discard_pile, &s.exhaust_pile}) {
    pile->push_back(Card{CardId::Whirlwind});
    pile->push_back(Card{CardId::Dazed});
  }
  CombatEnv env(s);
  for (int pile : {kDraw, kDiscard, kExhaust}) {
    EXPECT_FLOAT_EQ(in_any_cost_plane(env, pile, CardId::Whirlwind), 0.0f);
    EXPECT_FLOAT_EQ(in_any_cost_plane(env, pile, CardId::Dazed), 0.0f);
  }
}

// Corruption in a pile: a Skill there when it was applied shows 0; one made
// in the discard afterwards shows its printed 2 (§4.1).
TEST(PileCostPlanes, CorruptionShowsWhereStSWroteIt) {
  CombatState s = fight();
  s.draw_pile.push_back(Card{CardId::Shockwave});
  apply_corruption(s);
  Action made{ActionKind::AddCardToPile};
  made.amount = static_cast<int>(GeneratedPile::Discard);
  made.card = CardId::Shockwave;
  run(s, made);
  CombatEnv env(s);
  EXPECT_FLOAT_EQ(plane(env, kDraw, 0, CardId::Shockwave), 1.0f);
  EXPECT_FLOAT_EQ(plane(env, kDiscard, 2, CardId::Shockwave), 1.0f);
}

// The piles keep apart: a copy is counted in its own pile's planes only, and
// the hand's planes are still where they were (planes 4..8).
TEST(PileCostPlanes, EachPileHasItsOwnPlanes) {
  CombatState s = fight();
  s.current_hand.push_back(Card{CardId::Bash});
  s.draw_pile.push_back(Card{CardId::Strike});
  s.discard_pile.push_back(Card{CardId::Defend});
  s.exhaust_pile.push_back(Card{CardId::Shockwave});
  CombatEnv env(s);
  EXPECT_EQ(CombatEnv::cost_plane(kHand, 0), 4);
  EXPECT_FLOAT_EQ(plane(env, kHand, 2, CardId::Bash), 1.0f);
  EXPECT_FLOAT_EQ(plane(env, kDraw, 1, CardId::Strike), 1.0f);
  EXPECT_FLOAT_EQ(plane(env, kDiscard, 1, CardId::Defend), 1.0f);
  EXPECT_FLOAT_EQ(plane(env, kExhaust, 2, CardId::Shockwave), 1.0f);
  for (int pile : {kHand, kDraw, kDiscard}) {
    EXPECT_FLOAT_EQ(in_any_cost_plane(env, pile, CardId::Shockwave), 0.0f);
  }
  for (int pile : {kHand, kDiscard, kExhaust}) {
    EXPECT_FLOAT_EQ(in_any_cost_plane(env, pile, CardId::Strike), 0.0f);
  }
}

// The new planes take the pile block's scale, 10.
TEST(PileCostPlanes, TheNewPlanesAreScaledLikeThePiles) {
  const auto scale = CombatEnv::obs_scale();
  const int pile_base = CombatEnv::kTurnObsIndex - CombatEnv::kPileObsSize;
  for (int pile : {kDraw, kDiscard, kExhaust}) {
    for (int cost = 0; cost < CombatEnv::kNumCostPlanes; ++cost) {
      const int first =
          pile_base + CombatEnv::cost_plane(pile, cost) * kNumCardTypes;
      EXPECT_FLOAT_EQ(scale[first], 10.0f);
      EXPECT_FLOAT_EQ(scale[first + kNumCardTypes - 1], 10.0f);
    }
  }
}

}  // namespace
}  // namespace minispire
