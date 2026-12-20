#include "run_env.h"

#include <algorithm>
#include <stdexcept>
#include <utility>  // std::move

#include "run_loop.h"

namespace minispire {

RunEnv::RunEnv(RunRewardConfig reward, int step_cap)
    : RunEnv(RunState::start(0), reward, step_cap) {}

RunEnv::RunEnv(RunState state, RunRewardConfig reward, int step_cap)
    : state_(std::move(state)),
      reward_config_(reward),
      step_cap_(step_cap),
      mask_buffer_(kNumActions, 0) {
  refresh_buffers();
}

void RunEnv::reset(uint64_t seed) {
  state_ = RunState::start(seed);
  steps_ = 0;
  truncated_ = false;
  reward_ = 0.0f;
  raw_reward_ = 0.0f;
  refresh_buffers();
}

int RunEnv::floors_cleared(const RunState& run) {
  switch (run.phase) {
    case Phase::Neow:
      return 0;
    case Phase::Map:
      return run.floor;
    default:
      return run.floor - 1;  // inside floor `floor`'s room
  }
}

float RunEnv::potential(const RunState& run, const RunRewardConfig& reward) {
  if (run.is_terminal()) return 0.0f;  // required, not an optimisation
  const int hp = run.phase == Phase::Combat ? run.combat.character.hp : run.hp;
  return reward.floor_coeff * static_cast<float>(floors_cleared(run)) +
         reward.hp_coeff * static_cast<float>(hp) / kHpRef;
}

void RunEnv::step(int action) {
  if (action < 0 || action >= kNumActions) {
    throw std::invalid_argument("RunEnv::step: action out of range");
  }
  if (!mask_buffer_[action]) {
    throw std::invalid_argument(
        "RunEnv::step: action is masked off (illegal, or the run is over)");
  }
  const float before = potential(state_, reward_config_);
  if (!run_apply_action(state_, action)) {
    // Unreachable: the mask is run_valid_actions, which run_apply_action
    // agrees with by construction.
    throw std::invalid_argument("RunEnv::step: run_apply_action refused");
  }
  ++steps_;

  raw_reward_ = 0.0f;
  if (state_.outcome == Outcome::Won) raw_reward_ = reward_config_.win_reward;
  if (state_.outcome == Outcome::Lost) raw_reward_ = reward_config_.loss_reward;
  reward_ = raw_reward_ +
            reward_config_.gamma * potential(state_, reward_config_) - before;

  if (!terminated() && steps_ >= step_cap_) {
    truncated_ = true;
    ++truncations_;
  }
  refresh_buffers();
}

const CombatState& RunEnv::fight() const {
  if (state_.phase != Phase::Combat) {
    throw std::logic_error("RunEnv: the run is not in a fight");
  }
  return state_.combat;
}

void RunEnv::refresh_buffers() {
  RunObs::write(state_, obs_buffer_.data());
  if (truncated_) {
    std::fill(mask_buffer_.begin(), mask_buffer_.end(), 0);
    return;
  }
  // Straight into the buffer Python sees (mask-buffer.md, #15).
  static_assert(kNumActions == kTotalActions,
                "write_run_valid_actions writes kTotalActions bytes");
  write_run_valid_actions(state_, mask_buffer_.data());
}

}  // namespace minispire
