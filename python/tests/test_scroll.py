"""Scrolling (run-tui.md Q10-Q12): the body scrolls under a pinned fight
board, and the view follows the highlight.

The fight tests play an opening hand, which is always 5 cards, in a terminal
too short for it: the minimum height is lowered so the app draws there. No
test depends on which cards were drawn; each reads the option count and the
drawn lines.
"""
from __future__ import annotations

import io

import pytest
from rich.console import Console, Group
from rich.text import Text
from textual.geometry import Region
from textual.widgets import Static

from minispire import _core
from minispire.env import make_single_enemy_env, make_two_enemy_env
from minispire.render import app as app_module
from minispire.render import screen
from minispire.render.app import MIN_COLUMNS, MinispireApp, ScrollRegion
from minispire.render.menus import Menu, MenuButton

#: The board (11-14 rows) and the header, tab bar and footer (4) leave the
#: body 10 to 13 rows here, fewer than a 5-card hand's 19.
SHORT = (MIN_COLUMNS, 28)


@pytest.fixture
def short_terminal(monkeypatch):
    monkeypatch.setattr(app_module, "MIN_ROWS", 4)


def _text(app, widget_id: str) -> str:
    console = Console(width=200, record=True, color_system=None, file=io.StringIO())
    console.print(app.query_one(f"#{widget_id}", Static).content)
    return console.export_text()


def _body(app) -> ScrollRegion:
    return app.query_one("#body", ScrollRegion)


def _visible(app) -> range:
    body = _body(app)
    top = round(body.scroll_y)
    return range(top, top + body.scrollable_content_region.height)


def _highlight(app) -> tuple[int, int]:
    rows = screen.focus_rows(app._panel_content, app.query_one("#panel", Static).size.width)
    assert rows is not None, "the highlight was not found in the body"
    return rows


def _drawn_line(app, row: int) -> str:
    """Line `row` of the body as Textual drew it."""
    panel = app.query_one("#panel", Static)
    return panel.render_lines(Region(0, row, panel.size.width, 1))[0].text


# ------------------------------------------------------------- focus_rows


def test_focus_rows_finds_the_line_in_the_focus_style():
    group = Group(Text("a"), Text("b", style=screen.FOCUS_STYLE), Text("c"))
    assert screen.focus_rows(group, 40) == (1, 1)


def test_a_greyed_row_is_found_by_its_mark():
    # A greyed button keeps the mark and not the style (screen._numbered).
    menu = Menu("T", [MenuButton("open", 3), MenuButton("shut", -1)])
    panel = screen.build_menu_panel(menu, focus=1)
    assert screen.focus_rows(panel, 60) == (2, 2)  # border, row 0, row 1


def test_nothing_highlighted_is_none():
    menu = Menu("T", [MenuButton("open", 3)])
    assert screen.focus_rows(screen.build_menu_panel(menu, focus=None), 60) is None


def test_a_card_box_spans_its_whole_height():
    env, _obs = make_single_enemy_env(0)
    panel, _map = screen.build_hand(env, focus=0)
    top, bottom = screen.focus_rows(panel, 100)
    assert bottom - top + 1 == screen.CARD_BOX_HEIGHT


def test_every_list_draws_a_highlight_that_is_found():
    # run-tui.md §9.2: a list that drew its highlight some other way would not
    # be scrolled into view. Each list the keys can index, at every option.
    env, _obs = make_single_enemy_env(0, potions=[_core.PotionId.ElixirPotion])
    _panel, action_map = screen.build_hand(env)
    for i in range(len(action_map) + 1):  # the hand and End Turn
        assert screen.focus_rows(screen.build_hand(env, focus=i)[0], 100), i
    _panel, count = screen.build_piles(env)
    for i in range(count):
        assert screen.focus_rows(screen.build_piles(env, focus=i)[0], 100), i
    belt = env.belt()
    assert screen.focus_rows(screen.build_belt(belt, focus=0), 100)
    for i in range(len(screen.BELT_USE)):
        assert screen.focus_rows(screen.build_belt_use(belt[0], focus=i), 100), i
    env.step(belt[0].drink_actions[0])  # Elixir opens a choice over the hand
    assert env.choice_view().active
    for i in range(len(env.choice_view().options)):
        assert screen.focus_rows(screen.build_choice(env, focus=i)[0], 100), i


# ---------------------------------------------------------------- the app


@pytest.mark.asyncio
async def test_the_view_follows_the_highlight_through_a_hand_taller_than_it(short_terminal):
    env, _obs = make_single_enemy_env(0)
    app = MinispireApp(log=False, env=env)
    async with app.run_test(size=SHORT) as pilot:
        await pilot.pause()
        assert _body(app).max_scroll_y > 0, "the hand must overflow, or this proves nothing"
        scrolled = False
        for index in range(app.option_count()):  # each card, then End Turn
            assert app.focus == index
            top, bottom = _highlight(app)
            assert top in _visible(app) and bottom in _visible(app), index
            # Textual drew this option's number where focus_rows found it: a
            # card box's bottom border (Q20), End Turn's single line.
            assert f"({index})" in _drawn_line(app, bottom), index
            scrolled = scrolled or _body(app).scroll_y > 0
            await pilot.press("right")
            await pilot.pause()
        assert scrolled, "no highlight was below the fold"


@pytest.mark.asyncio
async def test_the_fight_board_stays_pinned_while_the_body_scrolls(short_terminal):
    env, _obs = make_single_enemy_env(0)
    app = MinispireApp(log=False, env=env)
    async with app.run_test(size=SHORT) as pilot:
        await pilot.pause()
        board = app.query_one("#board-region", ScrollRegion)
        before = board.region
        await pilot.press("pagedown")
        await pilot.pause()
        assert _body(app).scroll_y > 0
        assert board.display and board.region == before
        assert "Turn" in _text(app, "board")


@pytest.mark.asyncio
async def test_page_down_leaves_the_highlight_and_the_next_move_returns_to_it(short_terminal):
    env, _obs = make_single_enemy_env(0)
    app = MinispireApp(log=False, env=env)
    async with app.run_test(size=SHORT) as pilot:
        await pilot.press("pagedown")
        await pilot.pause()
        body = _body(app)
        assert body.scroll_y == body.max_scroll_y > 0
        assert app.focus == 0
        assert _highlight(app)[0] not in _visible(app), "Page Down kept the highlight in view"
        await pilot.press("pageup")
        await pilot.pause()
        assert body.scroll_y == 0
        await pilot.press("pagedown", "right")
        await pilot.pause()
        assert app.focus == 1
        top, bottom = _highlight(app)
        assert top in _visible(app) and bottom in _visible(app)


@pytest.mark.asyncio
async def test_the_target_prompt_is_followed(short_terminal):
    env, _obs = make_two_enemy_env(0, potions=[_core.PotionId.FirePotion])
    app = MinispireApp(log=False, env=env)
    async with app.run_test(size=SHORT) as pilot:
        await pilot.press("b", "0", "0")  # Fire Potion: Drink, which asks for a target
        await pilot.pause()
        assert app.pending == ("potion", 0)
        top, bottom = _highlight(app)
        assert top in _visible(app) and bottom in _visible(app)
        assert f"{screen.FOCUS_MARK} (0)" in _drawn_line(app, top)


@pytest.mark.asyncio
async def test_a_new_tab_starts_at_its_top(short_terminal):
    env, _obs = make_single_enemy_env(0)
    app = MinispireApp(log=False, env=env)
    async with app.run_test(size=SHORT) as pilot:
        await pilot.press("pagedown")
        await pilot.pause()
        assert _body(app).scroll_y > 0
        await pilot.press("p")
        await pilot.pause()
        assert app.tab == "piles" and _body(app).scroll_y == 0


@pytest.mark.asyncio
async def test_no_region_takes_focus_or_a_key_keys_py_leaves_unbound(short_terminal):
    # keys.py is the only place a key gets a meaning. A focusable region
    # brings Textual's own scroll bindings, and End and Home then scrolled it.
    env, _obs = make_single_enemy_env(0)
    app = MinispireApp(log=False, env=env)
    async with app.run_test(size=SHORT) as pilot:
        await pilot.pause()
        assert app.focused is None
        await pilot.press("end")
        await pilot.pause()
        assert _body(app).scroll_y == 0


@pytest.mark.asyncio
async def test_a_menu_is_drawn_in_the_body_with_no_board():
    app = MinispireApp(log=False, seed=3, run=True)
    async with app.run_test(size=(MIN_COLUMNS, app_module.MIN_ROWS)):
        assert not app.query_one("#board-region", ScrollRegion).display
        assert "NEOW" in _text(app, "panel")


@pytest.mark.asyncio
async def test_the_arrows_scroll_a_tab_with_nothing_to_highlight(short_terminal):
    app = MinispireApp(log=False, seed=3, run=True)
    async with app.run_test(size=(MIN_COLUMNS, 6)) as pilot:
        await pilot.press("r")  # the relics tab: a list with nothing to highlight
        await pilot.pause()
        body = _body(app)
        assert app.option_count() == 0 and body.max_scroll_y > 0
        await pilot.press("down")
        await pilot.pause()
        assert body.scroll_y == 1
        await pilot.press("up")
        await pilot.pause()
        assert body.scroll_y == 0
