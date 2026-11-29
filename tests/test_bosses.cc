// The Act 1 bosses (docs/design/bosses.md): step 1, the run's boss and the
// Slime Boss.
//
// Each test builds the fight or state it checks. Which boss a seed draws is a
// random draw, so the run tests set the boss rather than rely on one; the one
// test of the draw compares it with a replay of its stream (CLAUDE.md, rule 3).

#include <gtest/gtest.h>

#include <algorithm>
#include <random>

#include "combat_env.h"
#include "encounter.h"
#include "enemy.h"
#include "run_env.h"
#include "run_obs.h"
#include "run_state.h"
#include "test_helpers.h"
#include "turn_loop.h"

namespace minispire {
namespace {

CombatState against(Enemy boss) {
  CombatState s = minispire::testing::make_minimal_state(0);
  s.enemies = {std::move(boss)};
  s.is_boss = true;
  s.character.max_hp = 500;  // survives every Slam the tests sit through
  s.character.hp = 500;
  return s;
}

int count_in(const std::vector<Card>& pile, CardId id) {
  return static_cast<int>(std::count_if(pile.begin(), pile.end(),
                                        [id](const Card& c) { return c.card_id == id; }));
}

const TriggeredEffect* split_trigger(const Enemy& e) {
  for (const TriggeredEffect& t : e.triggered_effects) {
    if (t.trigger == Trigger::HpAtOrBelow && t.move == MoveName::Split) return &t;
  }
  return nullptr;
}

// ------------------------------------------------------------- Slime Boss

TEST(SlimeBoss, IsTheA0Boss) {
  std::mt19937 rng(1);
  const Enemy e = make_slime_boss(rng);
  EXPECT_EQ(e.kind, EnemyKind::SlimeBoss);
  EXPECT_EQ(e.max_hp, 140);
  EXPECT_EQ(e.hp, 140);
  EXPECT_EQ(*e.last_move, MoveName::GoopSpray) << "turn 1 is Goop Spray";
  EXPECT_EQ(e.moves.at(MoveName::Slam).damage, 35);
  ASSERT_NE(split_trigger(e), nullptr);
  EXPECT_EQ(split_trigger(e)->param, 70);
  ASSERT_EQ(e.split_children.size(), 2u);
  EXPECT_EQ(e.split_children[0].kind, EnemyKind::SpikeSlimeL) << "spawned first";
  EXPECT_EQ(e.split_children[1].kind, EnemyKind::AcidSlimeL);
}

// Goop Spray, Preparing, Slam, Goop Spray: a fixed cycle.
TEST(SlimeBoss, CyclesGoopSprayPreparingSlam) {
  std::mt19937 rng(2);
  CombatState s = against(make_slime_boss(rng));
  const MoveName expected[] = {MoveName::GoopSpray, MoveName::Preparing,
                               MoveName::Slam, MoveName::GoopSpray,
                               MoveName::Preparing, MoveName::Slam};
  for (MoveName move : expected) {
    ASSERT_EQ(*s.enemies[0].last_move, move);
    ASSERT_TRUE(apply_action(s, kEndTurnAction));
  }
}

TEST(SlimeBoss, GoopSprayAddsThreeSlimedToTheDiscardPile) {
  std::mt19937 rng(3);
  CombatState s = against(make_slime_boss(rng));
  s.current_hand.clear();
  const int before = count_in(s.discard_pile, CardId::Slimed);
  ASSERT_TRUE(apply_action(s, kEndTurnAction));
  EXPECT_EQ(count_in(s.discard_pile, CardId::Slimed) +
                count_in(s.draw_pile, CardId::Slimed) +
                count_in(s.current_hand, CardId::Slimed),
            before + 3);
}

TEST(SlimeBoss, AHitToHalfHpInterruptsTheIntentToSplit) {
  std::mt19937 rng(4);
  Enemy boss = make_slime_boss(rng);
  boss.hp = 75;
  CombatState s = against(std::move(boss));
  s.current_hand = {Card{CardId::Bash}};  // 8: 75 -> 67, at or below 70
  s.character.energy = 3;
  ASSERT_TRUE(apply_action(s, encode_action(ActionBlock::Combat,
                                            static_cast<int>(CardId::Bash), 0, 2)));
  ASSERT_EQ(s.enemies[0].hp, 67);
  EXPECT_EQ(*s.enemies[0].last_move, MoveName::Split);
}

// The two Large slimes take the boss's HP as current and max, and split again
// at half of THAT (StS's constructor sets the HP; damage() compares against
// maxHealth / 2). Their own rolled HP set the threshold before.
TEST(SlimeBoss, ItsSlimesTakeItsHpAndSplitAtHalfOfIt) {
  std::mt19937 rng(5);
  Enemy boss = make_slime_boss(rng);
  boss.hp = 61;
  boss.last_move = MoveName::Split;
  CombatState s = against(std::move(boss));
  ASSERT_TRUE(apply_action(s, kEndTurnAction));

  std::vector<const Enemy*> living;
  for (const Enemy& e : s.enemies) if (e.hp > 0) living.push_back(&e);
  ASSERT_EQ(living.size(), 2u);
  EXPECT_EQ(living[0]->kind, EnemyKind::SpikeSlimeL);
  EXPECT_EQ(living[1]->kind, EnemyKind::AcidSlimeL);
  for (const Enemy* e : living) {
    EXPECT_EQ(e->hp, 61);
    EXPECT_EQ(e->max_hp, 61);
    ASSERT_NE(split_trigger(*e), nullptr);
    EXPECT_EQ(split_trigger(*e)->param, 30) << "half of 61, not of its rolled HP";
  }
  EXPECT_EQ(s.outcome, Outcome::InProgress);
}

// --------------------------------------------------------------- the run

RunState on_the_map(uint64_t seed = 1) {
  RunState run = RunState::start(seed);
  run.neow_blessings.clear();
  run.phase = Phase::Map;
  return run;
}

// Rob B1: uniform over the three, on the Boss stream. Replayed here with the
// same library, so both sides agree on any platform.
TEST(RunBoss, TheBossIsDrawnAtStartOnItsOwnStream) {
  for (uint64_t seed = 1; seed <= 20; ++seed) {
    const RunState run = RunState::start(seed);
    std::mt19937 replay = make_stream(seed, RngStream::Boss);
    const int expected = std::uniform_int_distribution<int>(0, kNumBosses - 1)(replay);
    EXPECT_EQ(static_cast<int>(run.boss), expected) << "seed " << seed;
  }
}

TEST(RunBoss, TheBossIsObservedFromTheStart) {
  RunState run = RunState::start(3);
  run.boss = BossId::TheGuardian;
  std::vector<float> o(RunObs::kSize);
  RunObs::write(run, o.data());
  EXPECT_EQ(o[RunObs::kBossIndex + 0], 0.0f);
  EXPECT_EQ(o[RunObs::kBossIndex + 2], 1.0f);
}

// Rob B2: leaving the last floor's room goes straight into the boss fight.
TEST(RunBoss, LeavingTheLastFloorEntersTheBossFight) {
  RunState run = on_the_map();
  run.boss = BossId::SlimeBoss;
  run.floor = kMapHeight;
  run.phase = Phase::Rest;
  ASSERT_TRUE(run.rest_heal());
  EXPECT_EQ(run.phase, Phase::Combat);
  EXPECT_EQ(run.floor, kMapHeight + 1);
  EXPECT_FALSE(run.is_terminal());
  EXPECT_TRUE(run.combat.is_boss);
  ASSERT_EQ(run.combat.enemies.size(), 1u);
  EXPECT_EQ(run.combat.enemies[0].kind, EnemyKind::SlimeBoss);
  EXPECT_EQ(run.combat_source, RewardSource::Boss);
}

// Until its step lands, a boss that is not built ends the run as before
// (bosses.md §8). Removed with step 3.
TEST(RunBoss, ABossNotBuiltYetEndsTheRunOnTheLastFloor) {
  RunState run = on_the_map();
  run.boss = BossId::Hexaghost;
  run.floor = kMapHeight;
  run.phase = Phase::Rest;
  ASSERT_TRUE(run.rest_heal());
  EXPECT_EQ(run.outcome, Outcome::Won);
}

RunState in_the_boss_fight() {
  RunState run = on_the_map();
  run.boss = BossId::SlimeBoss;
  run.floor = kMapHeight;
  run.enter_boss_room();
  return run;
}

// Rob B3: the boss's death wins the run, with no reward.
TEST(RunBoss, KillingTheBossWinsTheRun) {
  RunState run = in_the_boss_fight();
  run.combat.enemies[0].hp = 0;
  run.combat.outcome = Outcome::Won;
  run.end_combat();
  EXPECT_EQ(run.outcome, Outcome::Won);
  EXPECT_TRUE(run.card_reward.empty());
  EXPECT_NE(run.phase, Phase::Reward);
}

TEST(RunBoss, DyingToTheBossLosesTheRun) {
  RunState run = in_the_boss_fight();
  run.combat.character.hp = 0;
  run.combat.outcome = Outcome::Lost;
  run.end_combat();
  EXPECT_EQ(run.outcome, Outcome::Lost);
}

// SmokeBomb.canUse: no escape from a boss fight, the split's slimes included
// (the dead boss still counts).
TEST(RunBoss, SmokeBombCannotEscapeTheBoss) {
  RunState run = in_the_boss_fight();
  run.combat.potions = {PotionId::SmokeBomb};
  const int smoke = encode_action(ActionBlock::PotionUse,
                                  static_cast<int>(PotionId::SmokeBomb), 0);
  EXPECT_FALSE(valid_actions(run.combat)[smoke]);
  // As after the split: the boss dead, two slimes alive.
  std::mt19937 rng(6);
  run.combat.enemies[0].hp = 0;
  run.combat.enemies.push_back(make_spike_slime_l(rng));
  EXPECT_FALSE(valid_actions(run.combat)[smoke]);
  // The control: the same belt in an ordinary fight can escape.
  run.combat.is_boss = false;
  EXPECT_TRUE(valid_actions(run.combat)[smoke]);
}

TEST(RunBoss, PantographHealsTwentyFiveAtTheBossFight) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::Pantograph);
  run.boss = BossId::SlimeBoss;
  run.floor = kMapHeight;
  run.hp = 40;
  run.enter_boss_room();
  EXPECT_EQ(run.combat.character.hp, 65);
}

TEST(RunBoss, PantographDoesNothingInAnOrdinaryFight) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::Pantograph);
  run.floor = 1;
  run.hp = 40;
  run.begin_combat(EncounterPool::Weak);
  EXPECT_EQ(run.combat.character.hp, 40);
}

// "During Boss and Elite combats, gain 1 Energy at the start of each turn."
TEST(RunBoss, SlaversCollarGivesEnergyAgainstTheBoss) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::SlaversCollar);
  run.boss = BossId::SlimeBoss;
  run.floor = kMapHeight;
  run.enter_boss_room();
  EXPECT_EQ(run.combat.character.energy_per_turn, IRONCLAD_ENERGY_PER_TURN + 1);
}

// Maw Bank pays on entering every room, the boss's included.
TEST(RunBoss, MawBankPaysOnTheBossFloor) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::MawBank);
  run.boss = BossId::SlimeBoss;
  run.floor = kMapHeight;
  const int gold = run.gold;
  run.enter_boss_room();
  EXPECT_EQ(run.gold, gold + kMawBankGold);
}

// The env's reward: the boss's death is the run's win, raw +1.
TEST(RunBoss, TheEnvPaysTheWinOnTheBossKill) {
  RunState run = in_the_boss_fight();
  run.combat.enemies[0].hp = 1;
  run.combat.current_hand = {Card{CardId::Strike}};
  run.combat.character.energy = 3;
  RunEnv env(run);
  env.step(encode_action(ActionBlock::Combat, static_cast<int>(CardId::Strike), 0, 1));
  EXPECT_TRUE(env.terminated());
  EXPECT_EQ(env.raw_reward(), 1.0f);
}

}  // namespace
}  // namespace minispire
