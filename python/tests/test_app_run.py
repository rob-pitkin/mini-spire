"""The app shell, driven headlessly by Pilot (run-tui.md step 2b).

A run's main tab and its tabs, the potion belt (Q8), the way out (Q9) and the
size check. The belt tests build their fights with the potions they need;
nothing here depends on which card or encounter a seed draws.
"""
from __future__ import annotations

import io

import numpy as np
import pytest
from rich.console import Console
from textual.widgets import Static

from minispire import _core
from minispire.env import make_single_enemy_env, make_two_enemy_env
from minispire.render.app import MIN_COLUMNS, MIN_ROWS, MinispireApp
from minispire.render.keys import Mode

SIZE = (MIN_COLUMNS, MIN_ROWS)
_NONE_DRAWBACK = _core.NeowDrawback.__members__["None"]


def _text(app, widget_id: str) -> str:
    """What a widget shows, as plain text: its Rich content rendered."""
    console = Console(width=200, record=True, color_system=None, file=io.StringIO())
    console.print(app.query_one(f"#{widget_id}", Static).content)
    return console.export_text()


# ------------------------------------------------------------------ a run


@pytest.mark.asyncio
async def test_a_run_opens_on_neows_menu_with_the_header_and_tabs():
    app = MinispireApp(log=False, seed=3, run=True)
    async with app.run_test(size=SIZE):
        assert app.main_screen() == "menu"
        assert app.menu().title.startswith("Neow")
        assert app.option_count() == 4
        assert app.mode is Mode.CHOOSE
        assert app.tabs() == ["game", "map", "deck", "relics"]
        header = _text(app, "header")
        assert f"HP {app.view.header.hp}/{app.view.header.max_hp}" in header
        assert "Gold 99" in header


@pytest.mark.asyncio
async def test_a_digit_presses_the_menus_button():
    app = MinispireApp(log=False, seed=3, run=True)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.press("0")
        assert app.run_env.steps == 1


@pytest.mark.asyncio
async def test_tabs_cycle_and_a_read_only_tab_does_not_act():
    app = MinispireApp(log=False, seed=3, run=True)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.press("tab")
        assert app.tab == "map" and app.mode is Mode.INSPECT
        await pilot.press("0")
        assert app.run_env.steps == 0, "a digit on the map tab must not act"
        await pilot.press("tab", "tab", "tab")
        assert app.tab == "game", "Tab wraps round to the game"
        await pilot.press("shift+tab")
        assert app.tab == "relics"
        await pilot.press("d")
        assert app.tab == "deck"
        await pilot.press("d")
        assert app.tab == "game", "a tab's letter on that tab goes back"


@pytest.mark.asyncio
async def test_the_first_fight_draws_the_fight_screen_and_opens_the_piles():
    # Walk to floor 1, a fight on every map (map.cc): a blessing with no
    # drawback at Neow, then the lowest legal action on whatever is up.
    app = MinispireApp(log=False, seed=3, run=True)
    async with app.run_test(size=SIZE) as pilot:
        for _ in range(50):
            if app.main_screen() == "fight":
                break
            if app.view.neow is not None:
                action = next(o.action for o in app.view.neow.options
                              if o.drawback == _NONE_DRAWBACK)
            else:
                action = int(np.flatnonzero(app.run_env.action_mask())[0])
            app._step(action)
            await pilot.pause()
        assert app.main_screen() == "fight"
        assert "piles" in app.tabs()
        assert app.mode is Mode.PLAY
        assert app.option_count() == len(app._action_map) + 1
        assert "Turn" in _text(app, "board")


# -------------------------------------------------------------- the belt


@pytest.mark.asyncio
async def test_b_opens_the_belt_and_a_block_potion_is_drunk_without_a_target():
    env, _obs = make_single_enemy_env(0, potions=[_core.PotionId.BlockPotion])
    app = MinispireApp(log=False, env=env)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.press("b")
        assert app.belt_stage == "pick" and app.option_count() == 1
        await pilot.press("0")
        assert app.belt_stage == "use"
        await pilot.press("0")  # Drink
        assert len(app.belt()) == 0
        assert app.env.fight_view().character.block > 0
        assert app.belt_stage is None


@pytest.mark.asyncio
async def test_an_aimed_potion_asks_for_a_target_and_escape_backs_out_a_level():
    env, _obs = make_two_enemy_env(0, potions=[_core.PotionId.FirePotion])
    app = MinispireApp(log=False, env=env)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.press("b", "0", "0")
        assert app.pending == ("potion", 0) and app._targets == [0, 1]
        await pilot.press("escape")
        assert app.pending is None and app.belt_stage == "use"
        await pilot.press("escape")
        assert app.belt_stage == "pick"
        await pilot.press("escape")
        assert app.belt_stage is None
        hp = app.env.fight_view().enemies[1].hp
        await pilot.press("b", "0", "0", "1")
        assert app.env.fight_view().enemies[1].hp < hp
        assert len(app.belt()) == 0


@pytest.mark.asyncio
async def test_a_potion_can_be_discarded():
    env, _obs = make_single_enemy_env(0, potions=[_core.PotionId.FirePotion])
    app = MinispireApp(log=False, env=env)
    async with app.run_test(size=SIZE) as pilot:
        hp = app.env.fight_view().enemies[0].hp
        await pilot.press("b", "0", "1")  # Discard
        assert len(app.belt()) == 0
        assert app.env.fight_view().enemies[0].hp == hp


# ----------------------------------------------------------- the way out


@pytest.mark.asyncio
async def test_s_declines_an_optional_choice():
    # The choice screen printed "(s) skip" with nothing behind it (run-tui.md
    # §11). Elixir's choice is optional from the start.
    env, _obs = make_single_enemy_env(0, potions=[_core.PotionId.ElixirPotion])
    app = MinispireApp(log=False, env=env)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.press("b", "0", "0")
        assert app.env.choice_view().active and app.env.choice_view().is_optional
        assert "s skip" in _text(app, "footer")
        await pilot.press("s")
        assert not app.env.choice_view().active


@pytest.mark.asyncio
async def test_s_does_nothing_where_there_is_no_way_out():
    app = MinispireApp(log=False, seed=3, run=True)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.press("s")  # Neow has no way out
        assert app.run_env.steps == 0
        assert " s " not in _text(app, "footer")


# ------------------------------------------------------------- the size


@pytest.mark.asyncio
async def test_a_small_terminal_says_so_and_keeps_the_state_current():
    app = MinispireApp(log=False, seed=1)
    async with app.run_test(size=(60, 20)) as pilot:
        assert "needs at least" in _text(app, "header")
        # The hand's option map is built while drawing; it must still be
        # current, or a key would index a stale one.
        assert app._action_map
        assert app.option_count() == len(app._action_map) + 1
        await pilot.press(str(len(app._action_map)))  # End Turn
        assert app.env.turn_number == 2
