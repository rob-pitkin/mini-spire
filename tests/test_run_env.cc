// The run environment (docs/design/run-env.md §5): reset, step, the shaped and
// raw rewards, the potential, the step cap and clone. The reward tests build
// their states; the played-run tests assert what holds for every draw
// (CLAUDE.md, rule 3).

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <vector>

#include "enemy.h"
#include "run_env.h"
#include "run_loop.h"
#include "run_obs.h"

namespace minispire {
namespace {

RunState on_the_map(uint64_t seed = 1) {
  RunState run = RunState::start(seed);
  run.neow_blessings.clear();
  run.phase = Phase::Map;
  return run;
}

// A legal action, mostly playing cards in a fight so runs go somewhere.
int pick(const RunEnv& env, std::mt19937& rng) {
  std::vector<int> legal;
  std::vector<int> plays;
  for (int a = 0; a < RunEnv::kNumActions; ++a) {
    if (!env.action_mask()[a]) continue;
    legal.push_back(a);
    if (a != kEndTurnAction) plays.push_back(a);
  }
  const bool in_fight = env.state().phase == Phase::Combat;
  if (in_fight && !plays.empty() &&
      std::uniform_int_distribution<int>(0, 9)(rng) > 0) {
    return plays[std::uniform_int_distribution<std::size_t>(0, plays.size() - 1)(rng)];
  }
  return legal[std::uniform_int_distribution<std::size_t>(0, legal.size() - 1)(rng)];
}

// ---------------------------------------------------------------- the surface

TEST(RunEnv, ResetStartsARunAtNeow) {
  RunEnv env;
  env.reset(5);
  EXPECT_EQ(env.state().phase, Phase::Neow);
  EXPECT_EQ(env.reward(), 0.0f);
  EXPECT_EQ(env.steps(), 0);
  EXPECT_FALSE(env.terminated());
  EXPECT_FALSE(env.truncated());
  std::vector<float> expected(RunObs::kSize);
  RunObs::write(env.state(), expected.data());
  EXPECT_TRUE(std::equal(expected.begin(), expected.end(), env.obs().begin()));
  const std::vector<bool> legal = run_valid_actions(env.state());
  for (int a = 0; a < RunEnv::kNumActions; ++a) {
    ASSERT_EQ(env.action_mask()[a] != 0, legal[a]) << a;
  }
}

TEST(RunEnv, StepRefusesAnIllegalAction) {
  RunEnv env;
  env.reset(5);
  EXPECT_THROW(env.step(-1), std::invalid_argument);
  EXPECT_THROW(env.step(RunEnv::kNumActions), std::invalid_argument);
  const int map_move = encode_action(ActionBlock::Map, 0);
  ASSERT_FALSE(env.action_mask()[map_move]);
  EXPECT_THROW(env.step(map_move), std::invalid_argument);
  EXPECT_EQ(env.steps(), 0);
}

// -------------------------------------------------------------- the potential

TEST(RunEnv, AFloorCountsOnceItsRoomIsLeft) {
  RunState run = on_the_map();
  EXPECT_EQ(RunEnv::floors_cleared(run), 0);
  run.floor = 3;
  EXPECT_EQ(RunEnv::floors_cleared(run), 3) << "on the map after floor 3";
  run.floor = 4;
  for (Phase p : {Phase::Combat, Phase::Reward, Phase::Shop, Phase::Rest,
                  Phase::Event, Phase::Treasure}) {
    run.phase = p;
    EXPECT_EQ(RunEnv::floors_cleared(run), 3) << "inside floor 4's room";
  }
  RunState neow = RunState::start(1);
  EXPECT_EQ(RunEnv::floors_cleared(neow), 0);
}

// HP_REF is a constant: gaining Max HP must not lower Φ (run-reward.md §4).
TEST(RunEnv, ThePotentialDividesHpByAConstant) {
  const RunRewardConfig reward;
  RunState run = on_the_map();
  run.floor = 2;
  run.hp = 40;
  run.max_hp = 80;
  const float phi = RunEnv::potential(run, reward);
  EXPECT_FLOAT_EQ(phi, 2 * reward.floor_coeff + reward.hp_coeff * 40.0f / 80.0f);
  run.max_hp = 100;
  EXPECT_FLOAT_EQ(RunEnv::potential(run, reward), phi);
}

TEST(RunEnv, InAFightThePotentialReadsTheLiveHp) {
  const RunRewardConfig reward;
  RunState run = on_the_map();
  run.floor = 1;  // a fight is always in a floor's room
  run.begin_combat(EncounterPool::Weak);
  run.hp = 70;
  run.combat.character.hp = 30;
  EXPECT_FLOAT_EQ(RunEnv::potential(run, reward),
                  0 * reward.floor_coeff + reward.hp_coeff * 30.0f / 80.0f)
      << "floor 1's fight: no floor cleared yet";
}

TEST(RunEnv, ThePotentialIsZeroOnceTheRunEnds) {
  RunState run = on_the_map();
  run.floor = 9;
  run.outcome = Outcome::Lost;
  EXPECT_EQ(RunEnv::potential(run, RunRewardConfig{}), 0.0f);
}

// ---------------------------------------------------------------- the reward

// A step's reward is raw + γ·Φ(s′) − Φ(s).
TEST(RunEnv, AStepPaysTheShapingOfItsTwoStates) {
  const RunRewardConfig cfg;
  RunState run = on_the_map();
  run.floor = 4;
  run.phase = Phase::Rest;
  run.hp = 50;
  const float before = RunEnv::potential(run, cfg);
  RunEnv env(run, cfg);
  env.step(encode_action(ActionBlock::RestOption, static_cast<int>(RestOption::Rest)));
  ASSERT_EQ(env.state().phase, Phase::Map);
  const float after = RunEnv::potential(env.state(), cfg);
  EXPECT_GT(after, before) << "a floor cleared and HP healed";
  EXPECT_EQ(env.raw_reward(), 0.0f);
  // A difference of close floats: compare within a tolerance, not bit for bit.
  EXPECT_NEAR(env.reward(), cfg.gamma * after - before, 1e-6);
}

// The boss fight, built: a 1-HP Slime Boss and a Strike, so the Strike wins
// the run (bosses.md §3).
RunState at_the_boss_with_it_at_one_hp() {
  RunState run = on_the_map();
  run.floor = kMapHeight;
  run.boss = BossId::SlimeBoss;
  run.hp = 80;
  run.enter_boss_room();
  run.combat.enemies[0].hp = 1;
  run.combat.current_hand = {Card{CardId::Strike}};
  run.combat.character.energy = 3;
  run.combat.character.hp = 80;
  return run;
}

const int kStrike =
    encode_action(ActionBlock::Combat, static_cast<int>(CardId::Strike), 0, 1);

// Rob S3: Φ stays below the win reward, so the winning step pays.
TEST(RunEnv, TheWinningStepPaysAPositiveReward) {
  const RunRewardConfig cfg;
  RunState run = at_the_boss_with_it_at_one_hp();
  const float before = RunEnv::potential(run, cfg);
  RunEnv env(run, cfg);
  env.step(kStrike);
  ASSERT_EQ(env.state().outcome, Outcome::Won);
  EXPECT_TRUE(env.terminated());
  EXPECT_EQ(env.raw_reward(), cfg.win_reward);
  EXPECT_NEAR(env.reward(), cfg.win_reward - before, 1e-6);
  EXPECT_GT(env.reward(), 0.0f);
}

// The losing step pays the loss reward and gives up all of Φ. Scrap Ooze's
// reach-in costs 3 HP, so at 1 HP it ends the run.
TEST(RunEnv, TheLosingStepPaysTheLossRewardLessThePotential) {
  const RunRewardConfig cfg;
  RunState run = on_the_map();
  run.floor = 6;
  run.begin_event(EventId::ScrapOoze);
  run.hp = 1;
  const float before = RunEnv::potential(run, cfg);
  ASSERT_GT(before, 0.0f);
  RunEnv env(run, cfg);
  env.step(encode_action(ActionBlock::EventOption,
                         static_cast<int>(EventOption::ScrapOozeReachIn)));
  ASSERT_EQ(env.state().outcome, Outcome::Lost);
  EXPECT_EQ(env.raw_reward(), cfg.loss_reward);
  EXPECT_NEAR(env.reward(), cfg.loss_reward - before, 1e-6);
}

// A run that ends on the cap's own step ended; it was not cut off.
TEST(RunEnv, ARunThatEndsOnTheCapsStepIsNotTruncated) {
  RunEnv env(at_the_boss_with_it_at_one_hp(), RunRewardConfig{}, /*step_cap=*/1);
  env.step(kStrike);
  ASSERT_TRUE(env.terminated());
  EXPECT_FALSE(env.truncated());
  EXPECT_EQ(env.truncations(), 0);
}

// Rob S4: a fight inside a run pays nothing of its own; only the shaping moves.
TEST(RunEnv, WinningAFightPaysOnlyTheShaping) {
  const RunRewardConfig cfg;
  RunState run = on_the_map();
  run.floor = 1;
  run.begin_combat(EncounterPool::Weak);
  std::mt19937 rng(1);
  run.combat.enemies = {make_jaw_worm(rng)};
  run.combat.enemies[0].hp = 1;
  run.combat.current_hand = {Card{CardId::Strike}};
  run.combat.character.energy = 3;
  const float before = RunEnv::potential(run, cfg);
  RunEnv env(run, cfg);
  env.step(encode_action(ActionBlock::Combat, static_cast<int>(CardId::Strike), 0, 1));
  ASSERT_EQ(env.state().phase, Phase::Reward);
  EXPECT_EQ(env.raw_reward(), 0.0f);
  EXPECT_NEAR(env.reward(),
              cfg.gamma * RunEnv::potential(env.state(), cfg) - before, 1e-6);
}

// α = β = 0 is pure win/loss with no separate code path: every step's reward
// is its raw reward.
TEST(RunEnv, ZeroCoefficientsArePureWinLoss) {
  RunRewardConfig cfg;
  cfg.floor_coeff = 0.0f;
  cfg.hp_coeff = 0.0f;
  RunEnv env(cfg);
  for (uint64_t seed = 1; seed <= 10; ++seed) {
    env.reset(seed);
    std::mt19937 rng(static_cast<uint32_t>(seed));
    while (!env.terminated() && !env.truncated()) {
      env.step(pick(env, rng));
      ASSERT_EQ(env.reward(), env.raw_reward()) << "seed " << seed;
    }
  }
}

// run-reward.md §3: over a whole run the shaping telescopes, so the discounted
// shaped return is the discounted raw return minus Φ(s₀). Holds for every run.
TEST(RunEnv, TheShapingTelescopesOverARun) {
  const RunRewardConfig cfg;
  RunEnv env(cfg);
  for (uint64_t seed = 1; seed <= 20; ++seed) {
    env.reset(seed);
    const double phi0 = RunEnv::potential(env.state(), cfg);
    std::mt19937 rng(static_cast<uint32_t>(seed) * 7u);
    double shaped = 0.0, raw = 0.0, discount = 1.0;
    while (!env.terminated() && !env.truncated()) {
      env.step(pick(env, rng));
      shaped += discount * env.reward();
      raw += discount * env.raw_reward();
      discount *= cfg.gamma;
    }
    ASSERT_TRUE(env.terminated()) << "seed " << seed;
    EXPECT_NEAR(shaped, raw - phi0, 1e-3) << "seed " << seed;
  }
}

// ------------------------------------------------------------------- the cap

TEST(RunEnv, TheCapTruncatesWithoutTerminating) {
  RunEnv env(RunRewardConfig{}, /*step_cap=*/5);
  env.reset(3);
  std::mt19937 rng(3);
  for (int i = 0; i < 5; ++i) {
    ASSERT_FALSE(env.truncated());
    env.step(pick(env, rng));
  }
  // No run can end within 5 steps of Neow: no fight can yet have killed
  // an 80-HP player, and winning needs 15 floors.
  ASSERT_FALSE(env.terminated());
  EXPECT_TRUE(env.truncated());
  EXPECT_EQ(env.truncations(), 1);
  for (int a = 0; a < RunEnv::kNumActions; ++a) ASSERT_EQ(env.action_mask()[a], 0);
  EXPECT_THROW(env.step(0), std::invalid_argument);

  env.reset(4);
  EXPECT_FALSE(env.truncated());
  EXPECT_EQ(env.steps(), 0);
  EXPECT_EQ(env.truncations(), 1) << "counted over the env's life";
}

TEST(RunEnv, TheDefaultCapIsTenThousand) {
  EXPECT_EQ(RunEnv().step_cap(), 10000);
}

// --------------------------------------------------------------------- clone

TEST(RunEnv, ACloneIsIndependentAndReplaysTheSame) {
  RunEnv env;
  env.reset(8);
  std::mt19937 rng(8);
  for (int i = 0; i < 20 && !env.terminated(); ++i) env.step(pick(env, rng));
  RunEnv copy = env.clone();
  const int a = pick(env, rng);
  env.step(a);
  EXPECT_EQ(copy.steps() + 1, env.steps());
  copy.step(a);
  EXPECT_TRUE(std::equal(copy.obs().begin(), copy.obs().end(), env.obs().begin()));
  EXPECT_EQ(copy.reward(), env.reward());
}

}  // namespace
}  // namespace minispire
