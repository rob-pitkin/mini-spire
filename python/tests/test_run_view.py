"""The run's views and fight accessors through the bindings (run-tui.md §4).

The C++ tests (tests/test_run_view.cc) check what each view holds. These check
what Python sees: every new enum is complete, the views arrive with their
actions, and the fight accessors refuse outside a fight.
"""
from __future__ import annotations

import pytest

from minispire import _core


def _values(enum) -> list[int]:
    return sorted(int(v) for v in enum.__members__.values())


@pytest.mark.parametrize(
    ("enum", "block"),
    [
        (_core.RelicId, _core.ActionBlock.RelicSelect),
        (_core.PotionId, _core.ActionBlock.PotionSelect),
        (_core.EventOption, _core.ActionBlock.EventOption),
        (_core.NeowBonus, _core.ActionBlock.NeowBlessing),
        (_core.RestOption, _core.ActionBlock.RestOption),
    ],
)
def test_an_enum_with_an_action_block_fills_it_exactly(enum, block):
    # The block's width is the engine's count: its last entity encodes, one
    # more is refused. The enum's values are 0..n-1 with none missing.
    n = len(enum.__members__)
    assert _values(enum) == list(range(n))
    _core.encode_action(block, n - 1)
    with pytest.raises(ValueError):
        _core.encode_action(block, n)


def test_every_event_is_bound():
    # The run observation's event block is one float per EventId.
    n = _core.RunEnv.EVENT_OPTIONS_INDEX - _core.RunEnv.EVENT_INDEX
    assert _values(_core.EventId) == list(range(n))


def test_the_names_are_bound():
    assert _core.relic_name(_core.RelicId.BurningBlood) == "Burning Blood"
    assert isinstance(_core.potion_name(_core.PotionId.FirePotion), str)
    assert isinstance(_core.event_name(_core.EventId.BigFish), str)


def test_a_new_run_shows_neow_with_legal_buttons():
    env = _core.RunEnv()
    env.reset(3)
    view = env.view()
    assert view.screen == _core.RunScreen.Room
    assert view.phase == _core.Phase.Neow
    assert view.neow is not None and view.shop is None
    mask = env.action_mask()
    assert len(view.neow.options) == 4
    for option in view.neow.options:
        assert mask[option.action]
    assert view.header.hp == view.header.max_hp
    assert len(view.deck) > 0


def test_the_fight_accessors_refuse_outside_a_fight():
    env = _core.RunEnv()
    env.reset(3)
    with pytest.raises(RuntimeError):
        env.state_piles()
    with pytest.raises(RuntimeError):
        env.play_action(0, 0)
