#pragma once

// The run environment (docs/design/run-env.md §5): one episode is one run,
// from Neow to its end. It mirrors CombatEnv: reset, step, the observation and
// mask buffers, the reward, and clone() for MCTS. Python reaches it in step 4.

#include <array>
#include <cstdint>
#include <vector>

#include "combat_view.h"
#include "query.h"  // effective_cost
#include "run_obs.h"
#include "run_state.h"
#include "run_view.h"
#include "turn_loop.h"

namespace minispire {

// run-reward.md §4: reward = terminal + γ·Φ(s′) − Φ(s), with
// Φ(s) = α·floors_cleared + β·hp/HP_REF and Φ = 0 at a terminal state. Fixed
// for the env's lifetime. α = β = 0 is pure win/loss: Φ is then 0 everywhere,
// so the shaping term vanishes with no separate code path.
//
// The defaults (Rob S3, 2026-11-28): γ is run-reward.md §5.1's floor for a
// run-scoped episode, and α and β keep Φ below the win reward. Φ peaks at 14
// floors cleared, 14 × 0.04 + 0.2 × hp/80 ≈ 0.76 at 80 HP, so the winning step
// still pays a positive reward.
struct RunRewardConfig {
  float floor_coeff = 0.04f;  // α
  float hp_coeff = 0.2f;      // β
  float gamma = 0.999f;       // must equal the learner's (run-reward.md §5)
  float win_reward = 1.0f;
  float loss_reward = -1.0f;
};

class RunEnv {
 public:
  static constexpr int kObsSize = RunObs::kSize;
  static constexpr int kNumActions = kTotalActions;
  // v2-spec §12: a failsafe far above any run, so it never fires in play.
  static constexpr int kDefaultStepCap = 10000;
  // HP_REF (run-reward.md §4): a constant, never the current Max HP, so that
  // gaining Max HP does not lower Φ.
  static constexpr float kHpRef = 80.0f;

  explicit RunEnv(RunRewardConfig reward = {}, int step_cap = kDefaultStepCap);
  // From an existing run: restoring one, an MCTS rollout from mid-run, or a
  // test's built state.
  explicit RunEnv(RunState state, RunRewardConfig reward = {},
                  int step_cap = kDefaultStepCap);

  // A new run at Neow (v2-spec §2).
  void reset(uint64_t seed);

  // Applies the action. Throws std::invalid_argument if it is out of range or
  // masked off, which includes any step after the run ended or was truncated.
  void step(int action);

  // The shaped reward of the most recent step, 0 after reset.
  float reward() const { return reward_; }
  // The same step's unshaped reward: the terminal win or loss, else 0. Every
  // evaluation uses this one (run-reward.md §5).
  float raw_reward() const { return raw_reward_; }

  bool terminated() const { return state_.is_terminal(); }
  // The step cap was reached in an unfinished run. A truncation is a bug
  // report (v2-spec §12): truncations() counts them over the env's life, so
  // the Python wrapper can warn on each.
  bool truncated() const { return truncated_; }
  int truncations() const { return truncations_; }
  int steps() const { return steps_; }
  int step_cap() const { return step_cap_; }

  const std::array<float, kObsSize>& obs() const { return obs_buffer_; }
  const std::vector<uint8_t>& action_mask() const { return mask_buffer_; }
  const RunState& state() const { return state_; }
  const RunRewardConfig& reward_config() const { return reward_config_; }

  RunEnv clone() const { return *this; }

  // What the TUI draws (run-tui.md §4.1): the header, the map, the deck, and
  // the screen on top.
  RunView view() const { return run_view(state_); }

  // The run's fight, through the accessors CombatEnv has (run-tui.md §4.3,
  // Rob Q2), so the TUI's fight screen takes either env. Each throws
  // std::logic_error when the run is not in a fight: run.combat then holds
  // the last fight, and reading it would draw a fight that has ended.
  StatePiles state_piles() const { return minispire::state_piles(fight()); }
  FightView fight_view() const { return minispire::fight_view(fight()); }
  ChoiceView choice_view() const { return minispire::choice_view(fight()); }
  std::vector<int> enemy_max_hps() const {
    return minispire::enemy_max_hps(fight());
  }
  std::vector<EnemyKind> enemy_kinds() const {
    return minispire::enemy_kinds(fight());
  }
  int effective_cost(CardId card) const {
    return minispire::effective_cost(fight(), card);
  }
  int play_action(int hand_index, int target) const {
    return minispire::play_action(fight(), hand_index, target);
  }
  int choice_action(int option_index) const {
    return minispire::choice_action(fight(), option_index);
  }
  int turn_number() const { return fight().turn_number; }

  // run-env.md S2: a floor counts once its room is left. Inside floor f's
  // room (a fight, a shop, its reward screen) f − 1 are cleared; on the map
  // after it, f; at Neow, none.
  static int floors_cleared(const RunState& run);
  // Φ(s). HP is the fight's live HP in a fight and the run's outside one;
  // 0 once the run has ended.
  static float potential(const RunState& run, const RunRewardConfig& reward);

 private:
  const CombatState& fight() const;
  void refresh_buffers();

  RunState state_;
  RunRewardConfig reward_config_;
  int step_cap_;
  int steps_ = 0;
  bool truncated_ = false;
  int truncations_ = 0;
  float reward_ = 0.0f;
  float raw_reward_ = 0.0f;
  std::array<float, kObsSize> obs_buffer_{};
  std::vector<uint8_t> mask_buffer_;
};

}  // namespace minispire
