"""The reward screen, the deck grids and the change line (run-tui.md §9.4,
Q16-Q19).

The drawing tests hand screen.py views built in the test. The app tests start
from neow_fixture_run_env, a run at Neow offering a chosen blessing, so the
screen after Neow is known by construction: a grid, a card reward, potions,
or a known change. Where a blessing rolls something (which cards, which
potions), the tests read what was rolled and assert only what holds for any
roll.
"""
from __future__ import annotations

import io
from types import SimpleNamespace as NS

import pytest
from rich.console import Console
from textual.geometry import Region
from textual.widgets import Static

from minispire import _core
from minispire.render import menus, screen
from minispire.render.app import MIN_COLUMNS, MIN_ROWS, MinispireApp, ScrollRegion

SIZE = (MIN_COLUMNS, MIN_ROWS)
C, B = _core.CardId, _core.NeowBonus
_NO_SERVICE = _core.DeckChoiceService.__members__["None"]


def _lines(renderable, width: int = 100) -> list[str]:
    console = Console(width=width, record=True, color_system=None, file=io.StringIO())
    console.print(renderable)
    return console.export_text().splitlines()


def _reward_view(cards, *, bowl=-1, potions=()):
    return NS(neow=None, shop=None, reward=NS(
        cards=[NS(card=c, action=10 + i) for i, c in enumerate(cards)],
        take_max_hp_action=bowl,
        potions=[NS(id=p, action=30 + i) for i, p in enumerate(potions)],
        more_card_rewards=0, decline_action=20),
        header=NS(potions=[], potion_slots=3, relics=[]))


def _grid_view(kind, cards):
    return NS(neow=None, reward=None, shop=None, rest=None, event=None, chest=None,
              grid=NS(kind=kind, picks=1, relic=None, event=None, neow=True,
                      service=_NO_SERVICE, staged=[], cancel_action=-1,
                      candidates=[NS(card=c, action=40 + i) for i, c in enumerate(cards)]))


# ------------------------------------------------------------ the reward


def test_the_reward_numbers_cards_then_singing_bowl_then_potions():
    view = _reward_view([C.Anger, C.Clash, C.Uppercut], bowl=9,
                        potions=[_core.PotionId.FirePotion])
    menu = menus.build_menu(view)
    lines = _lines(screen.build_reward(view, menu))
    text = "\n".join(lines)
    for i in range(len(menu.buttons)):
        assert text.count(f"({i})") == 1, i
    titles = next(l for l in lines if "Anger {" in l)
    assert titles.index("Anger") < titles.index("Clash") < titles.index("Uppercut")
    assert f"(3) {menu.buttons[3].label}" in text and "Singing Bowl" in menu.buttons[3].label
    # Under "Potions", the potions and nothing else.
    below = lines[next(i for i, l in enumerate(lines) if "Potions" in l) + 1:]
    assert [l for l in below if "(" in l and ")" in l] == [
        next(l for l in lines if "(4) Fire Potion" in l)]


def test_every_reward_option_draws_a_highlight_that_is_found():
    # run-tui.md §9.2: a highlight focus_rows cannot find is never scrolled to.
    view = _reward_view([C.Anger, C.Clash], bowl=9,
                        potions=[_core.PotionId.FirePotion, _core.PotionId.BlockPotion])
    menu = menus.build_menu(view)
    for i in range(len(menu.buttons)):
        panel = screen.build_reward(view, menu, focus=i)
        rows = screen.focus_rows(panel, 100)
        assert rows is not None, i
        # A card box's number is on its bottom border (Q20); a row's on its line.
        assert f"({i})" in _lines(panel)[rows[1]], i


# ------------------------------------------------------------ the grids


def test_a_grid_is_one_numbered_line_per_card():
    view = _grid_view(_core.RunScreenKind.Remove, [C.Strike, C.Defend, C.Bash])
    menu = menus.build_menu(view)
    _pinned, panel = screen.build_grid(view, menu, focus=2)
    lines = _lines(panel)
    for i, card in enumerate([C.Strike, C.Defend, C.Bash]):
        line = next(l for l in lines if f"({i})" in l)
        assert _core.card_name(card) in line
        assert f"{{{screen.cost_str(_core.card_data(card).cost)}}}" in line
    rows = screen.focus_rows(panel, 100)
    assert rows is not None and "(2) Bash" in lines[rows[0]]


def test_the_highlighted_card_is_pinned_in_full():
    view = _grid_view(_core.RunScreenKind.Remove, [C.Strike, C.Bash])
    menu = menus.build_menu(view)
    pinned, _panel = screen.build_grid(view, menu, focus=1)
    text = "\n".join(_lines(pinned))
    assert "Bash" in text and "Bash+" not in text
    assert _core.card_description(C.Bash).split()[0] in text
    assert screen.build_grid(view, menu, focus=None)[0] is None


def test_an_upgrade_grid_pins_the_card_beside_its_upgrade():
    view = _grid_view(_core.RunScreenKind.Upgrade, [C.Strike, C.Bash])
    menu = menus.build_menu(view)
    pinned, _panel = screen.build_grid(view, menu, focus=1)
    text = "\n".join(_lines(pinned))
    assert _core.card_name(_core.upgraded_card(C.Bash)) in text
    assert "->" in text


def test_astrolabes_grid_has_no_upgrade_preview():
    # What each card becomes is random, so there is nothing to show beside it.
    view = _grid_view(_core.RunScreenKind.TransformAndUpgrade, [C.Bash])
    pinned, _panel = screen.build_grid(view, menus.build_menu(view), focus=0)
    assert "Bash+" not in "\n".join(_lines(pinned))


# -------------------------------------------------------- the change line


def test_the_tab_bar_shows_the_changes_in_place_of_its_hint():
    bar = screen.build_tabs(["game", "map"], "game", ["Gold +17", "Obtained Anchor"])
    assert "Gold +17 · Obtained Anchor" in bar.plain
    assert "Tab / Shift-Tab" not in bar.plain
    assert "Tab / Shift-Tab" in screen.build_tabs(["game", "map"], "game", []).plain




# ------------------------------------------------------------- the fixture


def test_the_fixture_builds_only_a_blessing_the_game_offers():
    env = _core.neow_fixture_run_env(3, B.UpgradeCard)
    assert env.view().neow.options[0].bonus == B.UpgradeCard
    with pytest.raises(ValueError):
        _core.neow_fixture_run_env(3, B.RemoveTwo, _core.NeowDrawback.Curse)
    with pytest.raises(ValueError):
        _core.neow_fixture_run_env(3, B.HundredGold, _core.NeowDrawback.Curse)


# ------------------------------------------------------------------ the app


def _text(app, widget_id: str) -> str:
    console = Console(width=200, record=True, color_system=None, file=io.StringIO())
    console.print(app.query_one(f"#{widget_id}", Static).content)
    return console.export_text()


def _app(bonus, drawback=None):
    args = (3, bonus) if drawback is None else (3, bonus, drawback)
    return MinispireApp(log=False, run_env=_core.neow_fixture_run_env(*args))


def _slot_key(app, bonus) -> str:
    """The digit of the Neow button offering `bonus`."""
    options = app.view.neow.options
    return str(next(i for i, o in enumerate(options) if o.bonus == bonus))


def _deck(app) -> list:
    return [c.card for c in app.view.deck]


@pytest.mark.asyncio
async def test_a_blessing_with_no_screen_says_what_it_changed_on_the_tab_bar():
    app = _app(B.MaxHp)
    async with app.run_test(size=SIZE) as pilot:
        assert "Tab / Shift-Tab" in _text(app, "tabs"), "nothing has changed yet"
        await pilot.press(_slot_key(app, B.MaxHp))
        await pilot.pause()
        assert menus.choosing_path(app.view)
        assert "Max HP +8 · HP +8" in _text(app, "tabs")
        assert app.query_one("#body", ScrollRegion).max_scroll_y == 0, "the map fits"
        await pilot.press("0")  # floor 1 is a fight on every map
        await pilot.pause()
        assert app.main_screen() == "fight"
        # A fight's board shows what its steps change, so the bar does not,
        # whatever the last step changed.
        app._changes = ["HP -6"]
        app._redraw()
        await pilot.pause()
        assert "Tab / Shift-Tab" in _text(app, "tabs") and "HP -6" not in _text(app, "tabs")


@pytest.mark.asyncio
async def test_neows_upgrade_opens_a_grid_with_the_preview_pinned():
    app = _app(B.UpgradeCard)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.press(_slot_key(app, B.UpgradeCard))
        await pilot.pause()
        grid = app.view.grid
        assert grid is not None and grid.kind == _core.RunScreenKind.Upgrade
        assert "UPGRADE A CARD · NEOW" in _text(app, "panel")
        candidates = [c.card for c in grid.candidates]
        bash = candidates.index(C.Bash)
        for _ in range(bash):
            await pilot.press("right")
        await pilot.pause()
        board = app.query_one("#board-region", ScrollRegion)
        assert board.display
        pinned = _text(app, "board")
        assert "Bash" in pinned and _core.card_name(_core.upgraded_card(C.Bash)) in pinned
        await pilot.press("enter")
        await pilot.pause()
        assert C.BashPlus in _deck(app) and C.Bash not in _deck(app)
        assert "Upgraded Bash" in _text(app, "tabs")
        assert not board.display, "the map pins nothing"


@pytest.mark.asyncio
async def test_a_two_pick_grid_shows_its_first_pick_and_finishes_on_its_second():
    app = _app(B.RemoveTwo, _core.NeowDrawback.TakeDamage)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.press(_slot_key(app, B.RemoveTwo))
        await pilot.pause()
        size = len(app.view.deck)
        first = app.view.grid.candidates[0].card
        await pilot.press("0")
        await pilot.pause()
        assert app.view.grid is not None, "one pick of two leaves the grid open"
        assert f"Selected: {_core.card_name(first)}" in _text(app, "panel")
        await pilot.press("0")
        await pilot.pause()
        assert app.view.grid is None and len(app.view.deck) == size - 2


@pytest.mark.asyncio
async def test_neows_three_cards_are_a_card_reward_and_one_is_taken():
    app = _app(B.ThreeCards)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.press(_slot_key(app, B.ThreeCards))
        await pilot.pause()
        reward = app.view.reward
        assert reward is not None and len(reward.cards) == 3
        panel = _text(app, "panel")
        assert "REWARDS" in panel and "Choose a card for your deck" in panel
        for option in reward.cards:
            assert f"{_core.card_name(option.card)} {{" in panel
        assert all(f"({i})" in panel for i in range(len(reward.cards)))
        assert app.query_one("#body", ScrollRegion).max_scroll_y == 0
        taken = reward.cards[1].card
        await pilot.press("1")
        await pilot.pause()
        assert _deck(app).count(taken) == 1
        assert f"Added {_core.card_name(taken)}" in _text(app, "tabs")


@pytest.mark.asyncio
async def test_potions_that_fit_the_belt_are_taken_and_named_on_the_tab_bar():
    # offer_potion_rewards takes every potion that fits with no screen: an
    # empty belt holds Neow's three. The bar names the first (the line may be
    # cut after it) on one line, however long the names make it.
    app = _app(B.ThreePotions)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.press(_slot_key(app, B.ThreePotions))
        await pilot.pause()
        held = [p.id for p in app.view.header.potions]
        assert app.view.reward is None and len(held) == 3
        tabs = app.query_one("#tabs", Static)
        assert tabs.size.height == 1
        line = tabs.render_lines(Region(0, 0, tabs.size.width, 1))[0].text
        assert f"Obtained {_core.potion_name(held[0])}" in line


@pytest.mark.asyncio
async def test_a_change_line_too_long_for_the_bar_is_cut_with_an_ellipsis():
    app = _app(B.MaxHp)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        app._changes = ["Added Anger"] * 20
        app._redraw()
        await pilot.pause()
        tabs = app.query_one("#tabs", Static)
        assert tabs.size.height == 1
        line = tabs.render_lines(Region(0, 0, tabs.size.width, 1))[0].text
        assert line.rstrip().endswith("…")


#: Board and hand rows of the tallest opening fight, measured 2026-12-21 over
#: 40 seeds of each encounter pool (app.py, MIN_ROWS).
TALLEST_OPENING_FIGHT = 33


@pytest.mark.asyncio
async def test_the_minimum_holds_a_runs_chrome_and_the_tallest_opening_fight():
    # Q19: the minimum was once measured with the single fight's shorter
    # header. If a run's header, tab bar or footer grows, this says so.
    app = MinispireApp(log=False, seed=3, run=True)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        chrome = sum(app.query_one(f"#{w}", Static).size.height
                     for w in ("header", "tabs", "footer"))
        assert MIN_ROWS >= chrome + TALLEST_OPENING_FIGHT
