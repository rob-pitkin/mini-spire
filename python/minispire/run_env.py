"""The run environment: one episode is one Slay the Spire run, Neow to the end.

A thin Gymnasium wrapper around the C++ ``RunEnv`` (docs/design/run-env.md).
The engine owns the rules, the reward and the step cap; this file adds only the
Gymnasium surface, the optional scaling of the observation, and a warning when
the step cap cuts a run off.
"""

from __future__ import annotations

import warnings

import gymnasium as gym
import numpy as np

from minispire._core import LAYOUT_VERSION
from minispire._core import RunEnv as _RunEnv
from minispire._core import run_obs_scale


class RunTruncatedWarning(UserWarning):
    """The step cap cut a run off before it ended.

    v2-spec.md §12 treats this as a bug report, not a routine outcome: the cap
    sits far above any run measured (run-env.md §5.2), so either the engine
    stalled or a policy found a stall nobody predicted.
    """


class MinispireRunEnv(gym.Env):
    """A whole run as one episode (docs/design/run-env.md).

    Observations are ``Box(-inf, inf, (OBS_SIZE,))``: ``CombatEnv``'s
    observation as the prefix, then the run's own blocks (run-env.md §4). With
    ``normalize=True`` (the default, Rob N2) each float is divided by a fixed,
    published constant, ``run_obs_scale()`` (§6.1 explains why). With
    ``normalize=False`` the raw buffer is returned, as a zero-copy view that the
    next step overwrites.

    Actions are ``Discrete(NUM_ACTIONS)``, the same v2 layout as ``CombatEnv``.
    Use ``action_masks()``, which MaskablePPO calls; an illegal action raises.

    The reward is run-reward.md's: the terminal win/loss plus potential-based
    shaping. ``gamma`` must equal the learner's. ``info["raw_reward"]`` is the
    unshaped reward, and every evaluation should use it (run-reward.md §5).
    """

    metadata = {"render_modes": []}

    OBS_SIZE = _RunEnv.OBS_SIZE
    NUM_ACTIONS = _RunEnv.NUM_ACTIONS
    LAYOUT_VERSION = LAYOUT_VERSION

    def __init__(
        self,
        floor_reward_coeff: float = 0.04,
        hp_reward_coeff: float = 0.2,
        gamma: float = 0.999,
        win_reward: float = 1.0,
        loss_reward: float = -1.0,
        step_cap: int = _RunEnv.DEFAULT_STEP_CAP,
        normalize: bool = True,
    ):
        super().__init__()
        self._env = _RunEnv(
            floor_reward_coeff=floor_reward_coeff,
            hp_reward_coeff=hp_reward_coeff,
            gamma=gamma,
            win_reward=win_reward,
            loss_reward=loss_reward,
            step_cap=step_cap,
        )
        self.normalize = normalize
        self._scale = run_obs_scale() if normalize else None
        self.observation_space = gym.spaces.Box(
            low=-np.inf, high=np.inf, shape=(self.OBS_SIZE,), dtype=np.float32
        )
        self.action_space = gym.spaces.Discrete(self.NUM_ACTIONS)

    def _observe(self, obs: np.ndarray) -> np.ndarray:
        return obs / self._scale if self.normalize else obs

    def reset(self, *, seed: int | None = None, options: dict | None = None):
        # The engine has its own seeded generators; np_random only picks a
        # seed when none is given, as MinispireEnv does.
        super().reset(seed=seed)
        cpp_seed = seed if seed is not None else int(self.np_random.integers(0, 2**32 - 1))
        obs, info = self._env.reset(cpp_seed)
        return self._observe(obs), info

    def step(self, action: int):
        obs, reward, terminated, truncated, info = self._env.step(int(action))
        if truncated:
            warnings.warn(
                f"the run was cut off at the {self._env.step_cap}-step cap on "
                f"floor {info['floor']}: a stall, or an engine bug (v2-spec.md §12)",
                RunTruncatedWarning,
                stacklevel=2,
            )
        return self._observe(obs), reward, terminated, truncated, info

    def action_masks(self) -> np.ndarray:
        """The boolean action mask. MaskablePPO calls this."""
        return self._env.action_mask()

    @property
    def core(self) -> _RunEnv:
        """The C++ env, for ``clone()`` (MCTS) and inspection."""
        return self._env
