"""The run environment's Python surface (docs/design/run-env.md §6).

Each test either builds what it checks or asserts something true of every run
(CLAUDE.md, rule 3): every run ends, and a normalized observation is the raw
one divided by the published scale, whichever states the seed produces.
"""

from __future__ import annotations

import warnings

import gymnasium as gym
import numpy as np
import pytest

import minispire
from minispire import MinispireEnv, MinispireRunEnv, RunTruncatedWarning
from minispire import _core

INFO_KEYS = {
    "raw_reward",
    "phase",
    "floor",
    "outcome",
    "steps",
    "truncations",
    "truncated_by_cap",
    "layout_version",
}


def legal_action(env, rng: np.random.Generator) -> int:
    return int(rng.choice(np.flatnonzero(env.action_masks())))


def test_the_layout_is_published():
    assert MinispireRunEnv.OBS_SIZE == 10878
    assert MinispireRunEnv.NUM_ACTIONS == 8691
    assert _core.RunEnv.PREFIX_SIZE == _core.CombatEnv.OBS_SIZE
    assert _core.RunEnv.PHASE_INDEX == _core.RunEnv.PREFIX_SIZE
    assert minispire.LAYOUT_VERSION == 5
    assert len(_core.run_obs_scale()) == MinispireRunEnv.OBS_SIZE
    assert len(_core.combat_obs_scale()) == _core.CombatEnv.OBS_SIZE


def test_the_scales_are_positive_and_the_prefix_is_combats():
    run = _core.run_obs_scale()
    combat = _core.combat_obs_scale()
    assert np.all(run > 0)
    assert np.array_equal(run[: len(combat)], combat)
    assert combat[0] == 100.0  # HP
    assert combat[_core.CombatEnv.GOLD_SLOT] == 1000.0
    assert run[_core.RunEnv.SCALARS_INDEX] == 15.0  # floor
    # Every one-hot stays at 1: the phase block, say.
    assert np.all(run[_core.RunEnv.PHASE_INDEX : _core.RunEnv.SCALARS_INDEX] == 1.0)


def test_a_run_plays_from_neow_to_its_end():
    env = MinispireRunEnv()
    obs, info = env.reset(seed=11)
    assert obs.shape == (MinispireRunEnv.OBS_SIZE,)
    assert set(info) == INFO_KEYS
    assert info["phase"] == _core.Phase.Neow
    assert info["layout_version"] == minispire.LAYOUT_VERSION
    rng = np.random.default_rng(11)
    terminated = truncated = False
    while not (terminated or truncated):
        obs, reward, terminated, truncated, info = env.step(legal_action(env, rng))
        assert set(info) == INFO_KEYS
        assert np.all(np.isfinite(obs))
    assert terminated and not truncated
    assert info["raw_reward"] in (1.0, -1.0)
    assert info["outcome"] in (_core.Outcome.Won, _core.Outcome.Lost)


def test_the_run_env_scales_by_default():
    # Rob N2: the run env scales unless asked not to.
    assert MinispireRunEnv().normalize is True


def test_a_normalized_observation_is_the_raw_one_over_the_scale():
    raw_env = MinispireRunEnv(normalize=False)
    norm_env = MinispireRunEnv(normalize=True)
    scale = _core.run_obs_scale()
    raw, _ = raw_env.reset(seed=4)
    norm, _ = norm_env.reset(seed=4)
    np.testing.assert_allclose(norm, raw / scale)
    rng = np.random.default_rng(4)
    for _ in range(40):
        if raw_env.core.terminated:
            break
        action = legal_action(raw_env, rng)
        raw, *_ = raw_env.step(action)
        norm, *_ = norm_env.step(action)
        np.testing.assert_allclose(norm, raw / scale)


def test_the_raw_reward_is_reported_beside_the_shaped_one():
    env = MinispireRunEnv()
    env.reset(seed=2)
    _, _, terminated, _, info = env.step(legal_action(env, np.random.default_rng(2)))
    # Mid-run the unshaped reward is 0, whatever the shaping paid.
    assert not terminated
    assert info["raw_reward"] == 0.0


def test_the_step_cap_truncates_and_warns():
    env = MinispireRunEnv(step_cap=3)
    env.reset(seed=6)
    rng = np.random.default_rng(6)
    with warnings.catch_warnings():
        warnings.simplefilter("error", RunTruncatedWarning)
        env.step(legal_action(env, rng))
        env.step(legal_action(env, rng))
    with pytest.warns(RunTruncatedWarning):
        _, _, terminated, truncated, info = env.step(legal_action(env, rng))
    # No run can end within 3 steps of Neow.
    assert truncated and not terminated
    assert info["truncated_by_cap"] and info["truncations"] == 1
    assert not env.action_masks().any()


def test_an_illegal_action_raises():
    env = MinispireRunEnv()
    env.reset(seed=1)
    illegal = int(np.flatnonzero(~env.action_masks())[0])
    with pytest.raises(ValueError):
        env.step(illegal)


def test_a_clone_replays_the_same_run():
    env = MinispireRunEnv(normalize=False)
    env.reset(seed=9)
    rng = np.random.default_rng(9)
    for _ in range(10):
        env.step(legal_action(env, rng))
    copy = env.core.clone()
    action = legal_action(env, rng)
    obs, reward, *_ = env.step(action)
    copy_obs, copy_reward, *_ = copy.step(action)
    assert np.array_equal(obs, copy_obs) and reward == copy_reward


def test_gym_make_builds_the_run_env():
    env = gym.make("MinispireRun-v0")
    obs, _ = env.reset(seed=3)
    assert obs.shape == (MinispireRunEnv.OBS_SIZE,)


def test_the_combat_env_is_raw_unless_asked():
    raw_env = MinispireEnv()
    norm_env = MinispireEnv(normalize=True)
    raw, _ = raw_env.reset(seed=5)
    norm, _ = norm_env.reset(seed=5)
    assert raw_env.normalize is False
    np.testing.assert_allclose(norm, raw / _core.combat_obs_scale())
