// The fight board and the potion belt by name (combat_view.h; run-tui.md Q4,
// Q8). The TUI drew the board from the observation with offsets of its own,
// and they had drifted: its player-status slice started 4 floats early, so a
// played card showed as Frail and a run's gold as Entangle.
//
// The parity test plays random fights and asserts what holds for every state:
// the view's numbers are the observation's (CLAUDE.md, rule 3). The rest build
// their states.

#include <gtest/gtest.h>

#include <random>
#include <vector>

#include "combat_env.h"
#include "combat_view.h"
#include "enemy.h"
#include "test_helpers.h"
#include "turn_loop.h"

namespace minispire {
namespace {

using testing::card_action;
using testing::make_minimal_state;

template <typename Stack, typename Effect>
int stacks_in(const std::vector<Stack>& stacks, Effect id) {
  for (const Stack& s : stacks) {
    if (s.id == id) return s.stacks;
  }
  return 0;
}

// Every field of `v` against the observation `o` of the same state.
void expect_view_is_the_obs(const FightView& v, const float* o) {
  ASSERT_EQ(o[0], v.character.hp);
  ASSERT_EQ(o[1], v.character.max_hp);
  ASSERT_EQ(o[2], v.character.block);
  ASSERT_EQ(o[3], v.character.energy);
  ASSERT_EQ(o[4], v.character.energy_per_turn);
  const int status = CombatEnv::kPlayerBaseSize;
  for (int i = 0; i < kNumDebuffs; ++i) {
    ASSERT_EQ(o[status + i], stacks_in(v.character.debuffs, kObsDebuffOrder[i]))
        << "player debuff " << i;
  }
  for (int i = 0; i < kNumPlayerPowers; ++i) {
    ASSERT_EQ(o[status + kNumDebuffs + i],
              stacks_in(v.character.powers, kObsPlayerPowerOrder[i]))
        << "player power " << i;
  }
  for (int slot = 0; slot < kMaxEnemies; ++slot) {
    const float* e =
        o + CombatEnv::kPlayerObsSize + slot * CombatEnv::kEnemyObsStride;
    if (slot >= static_cast<int>(v.enemies.size()) || !v.enemies[slot].alive) {
      ASSERT_EQ(e[0], 0.0f) << "slot " << slot;
      continue;
    }
    const EnemyView& ev = v.enemies[slot];
    ASSERT_EQ(e[0], 1.0f);
    ASSERT_EQ(e[1], ev.hp);
    ASSERT_EQ(e[2], ev.block);
    for (int i = 0; i < kNumDebuffs; ++i) {
      ASSERT_EQ(e[3 + i], stacks_in(ev.debuffs, kObsDebuffOrder[i]));
    }
    for (int i = 0; i < kNumEnemyPowers; ++i) {
      ASSERT_EQ(e[3 + kNumDebuffs + i],
                stacks_in(ev.powers, kObsEnemyPowerOrder[i]));
    }
    const float* in = e + 3 + CombatEnv::kEnemyStatusSize;
    ASSERT_EQ(in[0], ev.intent.attacking ? 1.0f : 0.0f);
    ASSERT_EQ(in[1], ev.intent.damage);
    ASSERT_EQ(in[2], ev.intent.blocking ? 1.0f : 0.0f);
    ASSERT_EQ(in[3], ev.intent.buffing ? 1.0f : 0.0f);
    ASSERT_EQ(in[4], ev.intent.debuffing ? 1.0f : 0.0f);
    ASSERT_EQ(in[5], ev.intent.escaping ? 1.0f : 0.0f);
    ASSERT_EQ(in[6], ev.intent.splitting ? 1.0f : 0.0f);
    ASSERT_EQ(in[7], ev.intent.hits);
  }
  ASSERT_EQ(o[CombatEnv::kTurnObsIndex], v.turn);
}

TEST(FightView, IsTheObservationByName) {
  for (EncounterPool pool :
       {EncounterPool::Weak, EncounterPool::Strong, EncounterPool::Elite}) {
    for (uint32_t seed = 0; seed < 15; ++seed) {
      CombatEnv env(0.0f, pool);
      env.reset(seed);
      std::mt19937 rng(seed);
      for (int step = 0; step < 300; ++step) {
        expect_view_is_the_obs(env.fight_view(), env.obs().data());
        if (env.outcome() != Outcome::InProgress) break;
        std::vector<int> legal;
        for (int a = 0; a < CombatEnv::kNumActions; ++a) {
          if (env.action_mask()[a]) legal.push_back(a);
        }
        ASSERT_FALSE(legal.empty());
        env.step(legal[rng() % legal.size()]);
      }
    }
  }
}

TEST(FightView, APlayedCardIsNotADebuff) {
  // The TUI's drifted slice read the cards-played count as Frail.
  CombatState s = make_minimal_state(0);
  s.current_hand = {Card{CardId::Strike}, Card{CardId::Defend}};
  CombatEnv env(s);
  env.step(card_action(CardId::Strike));
  ASSERT_EQ(env.state().character.cards_played_this_turn, 1);
  const FightView v = env.fight_view();
  EXPECT_TRUE(v.character.debuffs.empty());
  EXPECT_TRUE(v.character.powers.empty());
}

TEST(FightView, AnEnemysStatusesAndIntentAreNamed) {
  CombatState s = make_minimal_state(0);
  s.enemies[0].debuffs[Debuff::Vulnerable] = 2;
  s.enemies[0].powers[Power::Strength] = 3;
  const FightView v = CombatEnv(s).fight_view();
  ASSERT_EQ(v.enemies.size(), 1u);
  const EnemyView& e = v.enemies[0];
  EXPECT_TRUE(e.alive);
  EXPECT_EQ(e.kind, EnemyKind::JawWorm);
  EXPECT_EQ(stacks_in(e.debuffs, Debuff::Vulnerable), 2);
  EXPECT_EQ(stacks_in(e.powers, Power::Strength), 3);
  EXPECT_EQ(e.max_hp, s.enemies[0].max_hp);
}

TEST(FightView, ADeadEnemyKeepsItsSlotAndShowsNothing) {
  CombatState s = make_minimal_state(0);
  s.enemies.push_back(make_jaw_worm(s.rng));
  s.enemies[0].hp = 0;
  const FightView v = CombatEnv(s).fight_view();
  ASSERT_EQ(v.enemies.size(), 2u);
  EXPECT_FALSE(v.enemies[0].alive);
  EXPECT_EQ(v.enemies[0].hp, 0);
  EXPECT_FALSE(v.enemies[0].intent.attacking);
  EXPECT_TRUE(v.enemies[1].alive);
  EXPECT_EQ(v.enemies[1].slot, 1);
}

TEST(FightBelt, AnAimedPotionCanBeDrunkAtEachLivingEnemy) {
  CombatState s = make_minimal_state(0);
  s.enemies.push_back(make_jaw_worm(s.rng));
  s.potions = {PotionId::FirePotion, PotionId::BlockPotion};
  const std::vector<PotionSlotView> belt = CombatEnv(s).belt();
  ASSERT_EQ(belt.size(), 2u);
  const int fire = static_cast<int>(PotionId::FirePotion);
  for (int t = 0; t < kMaxEnemies; ++t) {
    EXPECT_EQ(belt[0].drink_actions[t],
              t < 2 ? encode_action(ActionBlock::PotionUse, fire, t) : -1)
        << t;
  }
  EXPECT_EQ(belt[0].discard_action,
            encode_action(ActionBlock::PotionDiscard, fire));
  // A Block Potion targets no enemy: slot 0 only.
  EXPECT_GE(belt[1].drink_actions[0], 0);
  for (int t = 1; t < kMaxEnemies; ++t) EXPECT_EQ(belt[1].drink_actions[t], -1);
}

}  // namespace
}  // namespace minispire
