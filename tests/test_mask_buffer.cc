// The action mask written straight into the env's byte buffer
// (docs/design/mask-buffer.md, #15).
//
// The buffer outlives each write, so the new failure is a stale byte: an
// action legal last step still set now. These tests compare the env's buffer,
// and writes into a buffer full of junk, against the vector<bool> wrappers,
// which start from a fresh zeroed array on every call.

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <vector>

#include "combat_env.h"
#include "run_env.h"
#include "run_loop.h"
#include "test_helpers.h"
#include "turn_loop.h"

namespace minispire {
namespace {

using testing::card_action;
using testing::make_minimal_state;

// A legal action, chosen by `rng`. -1 if none.
int random_legal(const std::vector<uint8_t>& mask, std::mt19937& rng) {
  std::vector<int> legal;
  for (int a = 0; a < static_cast<int>(mask.size()); ++a) {
    if (mask[a]) legal.push_back(a);
  }
  if (legal.empty()) return -1;
  return legal[rng() % legal.size()];
}

// Every byte of `bytes` is exactly 1 where `want` is legal and 0 elsewhere.
void expect_mask(const uint8_t* bytes, const std::vector<bool>& want,
                 const char* where) {
  ASSERT_EQ(want.size(), static_cast<std::size_t>(kTotalActions));
  for (int a = 0; a < kTotalActions; ++a) {
    ASSERT_EQ(bytes[a], want[a] ? 1 : 0) << where << ", action " << a;
  }
}

TEST(MaskBuffer, CombatEnvsMaskIsTheFreshMaskAfterEveryStep) {
  // Random play, but the assertion holds for every draw: whatever was played,
  // the buffer equals a mask built from nothing for the state it is in.
  for (uint32_t seed = 0; seed < 20; ++seed) {
    CombatEnv env(0.0f, EncounterPool::Weak);
    env.reset(seed);
    std::mt19937 rng(seed);
    for (int step = 0; step < 200; ++step) {
      expect_mask(env.action_mask().data(), valid_actions(env.state()),
                  "CombatEnv");
      if (env.outcome() != Outcome::InProgress) break;
      const int a = random_legal(env.action_mask(), rng);
      ASSERT_GE(a, 0) << "seed " << seed << " step " << step;
      env.step(a);
    }
  }
}

TEST(MaskBuffer, RunEnvsMaskIsTheFreshMaskAfterEveryStep) {
  // Through Neow, the map and its rooms, and fights: every screen's mask
  // replaces the last one's in the same buffer.
  for (uint64_t seed = 1; seed <= 20; ++seed) {
    RunEnv env;
    env.reset(seed);
    std::mt19937 rng(static_cast<uint32_t>(seed));
    for (int step = 0; step < 400; ++step) {
      expect_mask(env.action_mask().data(), run_valid_actions(env.state()),
                  "RunEnv");
      if (env.terminated() || env.truncated()) break;
      const int a = random_legal(env.action_mask(), rng);
      ASSERT_GE(a, 0) << "seed " << seed << " step " << step;
      env.step(a);
    }
  }
}

TEST(MaskBuffer, ThePlayedStrikeIsIllegalInTheNextMask) {
  // Built: one Strike and 1 energy. Strike's action is legal, then, once it
  // is played, not.
  CombatState s = make_minimal_state(0);
  s.enemies[0].hp = 100;
  s.character.energy = 1;
  s.current_hand = {Card{CardId::Strike}};
  CombatEnv env(s);
  const int strike = card_action(CardId::Strike);
  ASSERT_EQ(env.action_mask()[strike], 1);
  env.step(strike);
  EXPECT_EQ(env.action_mask()[strike], 0);
  EXPECT_EQ(env.action_mask()[kEndTurnAction], 1);
}

TEST(MaskBuffer, TheWritersSetEveryByteOfADirtyBuffer) {
  std::vector<uint8_t> dirty(kTotalActions);

  // A fight in progress, a fight with a choice open, and a fight that is over.
  CombatState fight = make_minimal_state(0);
  fight.current_hand = {Card{CardId::Strike}, Card{CardId::Defend}};
  CombatState choosing = make_minimal_state(0);
  choosing.current_hand = {Card{CardId::BurningPact}, Card{CardId::Strike},
                           Card{CardId::Defend}};
  ASSERT_TRUE(apply_action(choosing, card_action(CardId::BurningPact)));
  ASSERT_TRUE(choosing.pending_choice.active());
  CombatState won = make_minimal_state(0);
  won.outcome = Outcome::Won;
  for (const CombatState* s : {&fight, &choosing, &won}) {
    std::fill(dirty.begin(), dirty.end(), uint8_t{0x5A});
    write_valid_actions(*s, dirty.data());
    expect_mask(dirty.data(), valid_actions(*s), "write_valid_actions");
  }

  // A run at Neow, off the combat screen. In a fight the run's writer is
  // write_valid_actions, checked above.
  RunEnv env;
  env.reset(1);
  std::fill(dirty.begin(), dirty.end(), uint8_t{0x5A});
  write_run_valid_actions(env.state(), dirty.data());
  expect_mask(dirty.data(), run_valid_actions(env.state()),
              "write_run_valid_actions at Neow");
}

}  // namespace
}  // namespace minispire
