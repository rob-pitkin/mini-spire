"""Gymnasium wrapper around minispire._core.CombatEnv."""
from __future__ import annotations

import gymnasium as gym
import numpy as np

from minispire._core import CardId
from minispire._core import CombatEnv as _CombatEnv
from minispire._core import EncounterPool
from minispire._core import combat_obs_scale


class MinispireEnv(gym.Env):
    """Single-combat Slay the Spire environment wrapping the C++ engine.

    Action space is `Discrete(NUM_ACTIONS)` — the v2 layout
    (docs/design/v2-spec.md §6): flat, masked, and entity-indexed, so index k
    means the same thing in every state. A combat env only ever makes two
    regions live, and they are mutually exclusive:

    * **combat** — play a card, or ``END_TURN_ACTION``. Legal only when no
      choice is pending. A play names its copy as (card, cost, target):
      copies of one card can cost different amounts, and "Bash at cost 0" and
      "Bash at cost 2" are different actions (v2-spec.md §6.5).
    * **card selection** — answer a pending mid-card choice (Armaments,
      Warcry, ...) by picking the (card, cost), not its position in the
      offer. Legal only *during* a choice, with ``DECLINE_ACTION`` when it is
      optional.

    Never build an index by adding offsets. Use :meth:`play_action` and
    :meth:`choice_action` for a specific copy, and
    ``minispire._core.encode_action`` / ``decode_action`` otherwise. The block
    constants are published for inspection, not for arithmetic; offset math
    repeated at call sites is how ``end-turn = size - 1`` once broke the TUI
    and 13 tests at once.

    Observation space is `Box(-inf, inf, shape=(OBS_SIZE,), dtype=float32)`
    — raw, unnormalized values per ROB-40. The shape is fixed whether or not a
    choice is pending; the trailing choice block says which.

    Use with sb3-contrib MaskablePPO: the env exposes `action_masks()` which
    MaskablePPO calls between policy forward passes.
    """

    metadata = {"render_modes": ["human"]}
    OBS_SIZE = _CombatEnv.OBS_SIZE
    NUM_ACTIONS = _CombatEnv.NUM_ACTIONS
    # Action-layout landmarks, engine-sourced so they can never drift.
    END_TURN_ACTION = _CombatEnv.END_TURN_ACTION
    CARD_SELECT_BLOCK = _CombatEnv.CARD_SELECT_BLOCK
    DECLINE_ACTION = _CombatEnv.DECLINE_ACTION
    NUM_OPTION_SLOTS = _CombatEnv.NUM_OPTION_SLOTS

    def __init__(
        self,
        hp_reward_coeff: float = 0.0,
        render_mode: str | None = None,
        pool: EncounterPool = EncounterPool.Weak,
        deck: list[CardId] | None = None,
        normalize: bool = False,
    ):
        super().__init__()
        if render_mode is not None and render_mode not in self.metadata["render_modes"]:
            raise ValueError(
                f"render_mode={render_mode!r} is not supported. "
                f"Supported: {self.metadata['render_modes']}."
            )
        self.render_mode = render_mode
        # Reward-shaping hyperparameter (ROB-52). 0.0 = sparse +1/-1/0; >0 adds
        # an HP-retention bonus on wins. Fixed for the env's lifetime.
        self.hp_reward_coeff = hp_reward_coeff
        # Encounter pool + deck (ROB-66). deck=None -> Ironclad starter. Both
        # fixed for the env's lifetime; reset(seed) samples from the pool.
        self.pool = pool
        self._env = _CombatEnv(
            hp_reward_coeff=hp_reward_coeff, pool=pool, deck=deck or []
        )
        # Divide each float by its fixed, published scale (run-env.md §6.1,
        # Rob N2). Off by default, so v1.0.0's raw observation is unchanged.
        # _last_obs stays raw, because the renderer reads raw values.
        self.normalize = normalize
        self._scale = combat_obs_scale() if normalize else None
        self._last_obs: np.ndarray | None = None
        self._console = None  # lazily created on first human render
        self.observation_space = gym.spaces.Box(
            low=-np.inf,
            high=np.inf,
            shape=(self.OBS_SIZE,),
            dtype=np.float32,
        )
        self.action_space = gym.spaces.Discrete(self.NUM_ACTIONS)

    def reset(self, *, seed: int | None = None, options: dict | None = None):
        # super().reset(seed=seed) initializes self.np_random per Gymnasium's
        # contract. We don't use np_random for actual env randomness — the
        # C++ engine has its own seeded mt19937 — but env_checker validates
        # we make the call.
        super().reset(seed=seed)
        if seed is not None:
            cpp_seed = seed
        else:
            cpp_seed = int(self.np_random.integers(0, 2**32 - 1))
        obs, info = self._env.reset(cpp_seed)
        self._last_obs = obs
        return self._observe(obs), info

    def step(self, action: int):
        obs, reward, terminated, truncated, info = self._env.step(int(action))
        self._last_obs = obs
        return self._observe(obs), reward, terminated, truncated, info

    def _observe(self, obs: np.ndarray) -> np.ndarray:
        return obs / self._scale if self.normalize else obs

    def render(self):
        """Render the current state. Only render_mode='human' is supported.

        Draws the fight panel via the rich renderer. Returns None per the
        Gymnasium human-mode convention.
        """
        if self.render_mode is None:
            return None
        if self._last_obs is None:
            raise RuntimeError("render() called before reset()")
        # Import here so the renderer (and rich) is only pulled in when
        # actually rendering, keeping the training import path lean — rich lives
        # in the optional `tui` extra, so a training-only install will not have
        # it. require_tui() turns that into an explanation rather than a
        # ModuleNotFoundError from three frames down.
        from minispire.render import require_tui

        require_tui()

        from rich.console import Console

        from minispire.render import screen

        if self._console is None:
            self._console = Console()
        screen.render_fight(self._console, self)
        return None

    def action_masks(self) -> np.ndarray:
        """Return the boolean action mask. MaskablePPO calls this."""
        return self._env.action_mask()

    def state_piles(self):
        """Return pile contents (hand/draw/discard/exhaust). For the TUI /
        inspection — not used in the training loop. See ROB-46."""
        return self._env.state_piles()

    def fight_view(self):
        """The fight board by name: the character, each enemy with its
        statuses and intent, and the turn (run-tui.md Q4). For the TUI, which
        drew the board from the observation with its own offsets until they
        drifted."""
        return self._env.fight_view()

    def belt(self):
        """The potion belt's buttons: each potion's discard and drink
        actions, -1 where illegal (run-tui.md Q8). For the TUI."""
        return self._env.belt()

    def choice_view(self):
        """Return the pending mid-card choice, if any (Stage 4c).

        Answer ``options[i]`` with :meth:`choice_action`. Choices are
        entity-indexed, so the action is the option's (card, cost) index in
        the card-selection block, not ``i``. The obs already encodes the offer
        for the agent; this is the named-value form for the TUI and for
        inspection — not used in the training loop.
        """
        return self._env.choice_view()

    def choice_action(self, i: int) -> int:
        """The global action that picks ``options[i]`` of the pending choice.

        The engine builds it — (card, cost column), v2-spec.md §6.5 — so the
        layout, and the rule for a copy's cost column, live in one place.
        """
        return self._env.choice_action(i)

    def play_action(self, hand_index: int, target: int) -> int:
        """The global action that plays the copy at ``hand_index`` at enemy
        slot ``target``.

        Names THAT copy — (card, cost column, target), v2-spec.md §6.5 — so a
        discounted copy and a full-price one are different plays. Not a
        legality check; read :meth:`action_masks`.
        """
        return self._env.play_action(hand_index, target)

    def effective_cost(self, card_id) -> int:
        """What `card_id` costs to play right now.

        Not always CardData.cost: Infernal Blade makes a card free for the turn,
        and Blood for Blood drops a point per HP loss this combat. The TUI
        displayed the base cost and so showed a number the engine would not
        charge. For rendering and inspection — not the training loop.
        """
        return self._env.effective_cost(card_id)

    def enemy_max_hps(self):
        """Per-enemy-slot max HP (the obs omits enemy max_hp; ROB-59). For the
        TUI's enemy HP bars — not used in the training loop."""
        return self._env.enemy_max_hps()

    def enemy_kinds(self):
        """Per-enemy-slot EnemyKind (ROB-79). For the TUI to name each enemy —
        not used in the training loop."""
        return self._env.enemy_kinds()

    @property
    def outcome(self):
        return self._env.outcome

    @property
    def turn_number(self) -> int:
        return self._env.turn_number

    @property
    def reward(self) -> float:
        return self._env.reward

    # close() intentionally not overridden — the default no-op is correct
    # (no file handles, no network, no subprocesses). When ROB-45 adds a
    # TUI, close() may need to override to clean up terminal state.


def make_single_enemy_env(seed: int = 0, potions=None) -> tuple[MinispireEnv, np.ndarray]:
    """A MinispireEnv fixed to the canonical single Jaw Worm fight (ROB-66).

    reset() now samples a random Act 1 encounter, so tests/tools that need a
    deterministic ONE-enemy fight use this instead. The returned env is already
    in the fixture state — do NOT call reset() (it would re-sample). `potions`
    (a list of PotionId) fills the belt, for the TUI's belt tests. Returns
    (env, obs).
    """
    from minispire._core import single_enemy_fixture_env

    return _wrap_fixture(single_enemy_fixture_env(seed, list(potions or [])))


def make_two_enemy_env(seed: int = 0, potions=None) -> tuple[MinispireEnv, np.ndarray]:
    """The single Jaw Worm fight with a second Jaw Worm: two living enemies.

    For tests that need a multi-enemy fight. Built, not found by searching
    seeds: which encounter a seed samples differs between standard libraries
    (ROB-100). Already in the fixture state — do NOT call reset(). The opening
    hand comes from the starter deck, which has only four Defends, so every
    hand holds a card that targets an enemy. Returns (env, obs).
    """
    from minispire._core import two_enemy_fixture_env

    return _wrap_fixture(two_enemy_fixture_env(seed, list(potions or [])))


def _wrap_fixture(core_env) -> tuple[MinispireEnv, np.ndarray]:
    env = MinispireEnv()
    env._env = core_env
    obs = np.asarray(env._env.obs())
    env._last_obs = obs
    return env, obs
