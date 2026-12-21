"""The map (run-tui.md §9.3, Q13): drawn on the game tab while a room is
chosen, and read-only on the map tab.

The drawing tests hand screen.build_map a map built in the test. The app tests
walk a run to its first choice of room, which every run reaches whatever Neow
rolled, and floor 1 always offers at least two rooms: map generation starts
its second path in a different column from its first (map.cc).
"""
from __future__ import annotations

import io
from types import SimpleNamespace as NS

import numpy as np
import pytest
from rich.console import Console
from rich.style import Style
from textual.widgets import Static

from minispire import _core
from minispire.render import menus, screen
from minispire.render.app import MIN_COLUMNS, MIN_ROWS, MinispireApp, ScrollRegion
from minispire.render.keys import Mode

SIZE = (MIN_COLUMNS, MIN_ROWS)
_NONE_DRAWBACK = _core.NeowDrawback.__members__["None"]
M, E, Q = _core.RoomType.Monster, _core.RoomType.Elite, _core.RoomType.Unknown


def _node(x, y, room=M, *, next_columns=(), visited=False, action=-1):
    return NS(x=x, y=y, room=room, next_columns=list(next_columns),
              visited=visited, action=action)


def _map(nodes, *, floor=0, column=0, boss=_core.BossId.TheGuardian):
    return NS(nodes=nodes, floor=floor, column=column, boss=boss)


def _lines(panel) -> list[str]:
    console = Console(width=100, record=True, color_system=None, file=io.StringIO())
    console.print(panel)
    return console.export_text().splitlines()


def _floor_line(lines: list[str], floor: int) -> str:
    """The drawn line of `floor`'s rooms, inside the border."""
    return next(line for line in lines if line[1:].lstrip().startswith(f"{floor} ")
                and line[1:4].strip() == str(floor))


def _col(x: int) -> int:
    """Where room column x's letter is, counting the border's column."""
    return screen._room_col(x) + 2  # "│ " before the map


# ------------------------------------------------------------- the drawing


def test_every_room_type_has_a_letter():
    names = {name for name in _core.RoomType.__members__ if name != "None"}
    assert set(screen.ROOM_MARKS) == names
    letters = [letter for letter, _style, _name in screen.ROOM_MARKS.values()]
    assert len(set(letters)) == len(letters)


def test_the_drawn_numbers_are_the_buttons_the_keys_press():
    # Nodes out of column order, as nothing promises the view's order: the
    # number drawn on each room is its button's index in build_menu.
    view = NS(neow=None, reward=None, shop=None, rest=None, event=None,
              chest=None, grid=None, screen=_core.RunScreen.Room,
              phase=_core.Phase.Map,
              map=_map([_node(5, 0, action=12), _node(1, 0, E, action=10),
                        _node(3, 0, Q, action=11)]))
    buttons = menus.build_menu(view).buttons
    line = _floor_line(_lines(screen.build_map(view.map, numbered=True)), 1)
    for node in view.map.nodes:
        index = int(line[_col(node.x) - 1])
        assert buttons[index].action == node.action
        assert line[_col(node.x)] == screen.ROOM_MARKS[node.room.name][0]


def test_the_highlight_is_on_the_focused_room_and_is_found():
    nodes = [_node(1, 0, action=10), _node(3, 0, action=11)]
    for focus in range(2):
        panel = screen.build_map(_map(nodes), numbered=True, focus=focus)
        line = _floor_line(_lines(panel), 1)
        mark = _col(nodes[focus].x) - 3
        assert line[mark:mark + 4] == f"{screen.FOCUS_MARK} {focus}M"
        assert line.count(screen.FOCUS_MARK) == 1
        rows = screen.focus_rows(panel, 100)
        assert rows is not None and _lines(panel)[rows[0]] == line


def test_the_map_tab_marks_the_rooms_and_highlights_none():
    nodes = [_node(1, 0, action=10), _node(3, 0, action=11)]
    panel = screen.build_map(_map(nodes))
    line = _floor_line(_lines(panel), 1)
    assert line[_col(1) - 1:_col(1) + 1] == "*M" and line[_col(3) - 1:_col(3) + 1] == "*M"
    assert screen.focus_rows(panel, 100) is None
    assert not any(ch.isdigit() for ch in line[4:])


def test_the_path_is_bracketed_and_where_the_player_stands_is_squared():
    # Floor 2, having come up column 2 then column 3. The `?` stays a `?`.
    nodes = [_node(2, 0, Q, next_columns=[3], visited=True),
             _node(3, 1, next_columns=[3], visited=True), _node(3, 2)]
    lines = _lines(screen.build_map(_map(nodes, floor=2, column=3)))
    assert _floor_line(lines, 1)[_col(2) - 1:_col(2) + 2] == "(?)"
    assert _floor_line(lines, 2)[_col(3) - 1:_col(3) + 2] == "[M]"
    assert _floor_line(lines, 3)[_col(3) - 1:_col(3) + 2] == " M "


def test_each_edge_is_drawn_between_its_floors():
    nodes = [_node(3, 0, next_columns=[2, 3, 4]),
             _node(2, 1), _node(3, 1), _node(4, 1)]
    lines = _lines(screen.build_map(_map(nodes)))
    edges = lines[lines.index(_floor_line(lines, 1)) - 1]
    half = screen._ROOM_SPACING // 2
    assert edges[_col(3)] == "|"
    assert edges[_col(3) + half] == "/"
    assert edges[_col(3) - half] == "\\"


def _style_at(panel, row: int, col: int):
    """The style of the cell at (row, col) of the drawn panel."""
    console = Console(width=100, color_system="truecolor", file=io.StringIO())
    line = console.render_lines(panel, console.options, pad=False)[row]
    x = 0
    for segment in line:
        if x <= col < x + len(segment.text):
            return segment.style
        x += len(segment.text)
    raise IndexError(col)


def test_the_edges_walked_are_drawn_in_the_paths_colour():
    # Up column 2 to floor 2: that edge is the path's, its neighbour is not.
    nodes = [_node(2, 0, next_columns=[2, 3], visited=True),
             _node(2, 1, visited=True), _node(3, 1)]
    panel = screen.build_map(_map(nodes, floor=2, column=2))
    lines = _lines(panel)
    row = lines.index(_floor_line(lines, 1)) - 1
    path = Style.parse(screen.PATH_STYLE)
    assert _style_at(panel, row, _col(2)).color == path.color
    assert _style_at(panel, row, _col(2) + screen._ROOM_SPACING // 2).color != path.color


def test_two_edges_crossing_are_drawn_as_one_x():
    # StS's generator never crosses two edges; if a map ever did, the drawing
    # says so rather than letting one edge hide the other.
    nodes = [_node(2, 0, next_columns=[3]), _node(3, 0, next_columns=[2]),
             _node(2, 1), _node(3, 1)]
    lines = _lines(screen.build_map(_map(nodes)))
    edges = lines[lines.index(_floor_line(lines, 1)) - 1]
    assert edges[_col(2) + screen._ROOM_SPACING // 2] == "X"


def test_at_the_boss_the_boss_is_where_the_player_stands():
    top = _node(0, _core.MAP_HEIGHT - 1, visited=True)
    lines = _lines(screen.build_map(_map([top], floor=_core.MAP_HEIGHT + 1)))
    assert any("[BOSS: THE GUARDIAN]" in line for line in lines)
    before = _lines(screen.build_map(_map([top], floor=_core.MAP_HEIGHT, column=0)))
    assert not any("[BOSS" in line for line in before)


def test_the_map_is_one_height_whatever_its_rooms():
    # The boss line, 15 floors and the 14 rows of edges between them, inside
    # a border: 32 lines, which is what lets it fit the minimum terminal.
    for nodes in ([], [_node(0, 0)], [_node(x, y) for x in range(7) for y in range(15)]):
        assert len(_lines(screen.build_map(_map(nodes)))) == 2 * _core.MAP_HEIGHT + 2


# ------------------------------------------------------------------ the app


async def _walk_to_the_first_room(app, pilot) -> None:
    """Take a blessing with no drawback, then the lowest legal action, until
    the first room is being chosen."""
    for _ in range(50):
        if menus.choosing_path(app.view):
            return
        if app.view.neow is not None:
            action = next(o.action for o in app.view.neow.options
                          if o.drawback == _NONE_DRAWBACK)
        else:
            action = int(np.flatnonzero(app.run_env.action_mask())[0])
        app._step(action)
        await pilot.pause()
    raise AssertionError("never reached the map")


def _text(app, widget_id: str) -> str:
    console = Console(width=200, record=True, color_system=None, file=io.StringIO())
    console.print(app.query_one(f"#{widget_id}", Static).content)
    return console.export_text()


@pytest.mark.asyncio
async def test_the_game_tab_draws_the_map_and_a_digit_enters_its_room():
    app = MinispireApp(log=False, seed=3, run=True)
    async with app.run_test(size=SIZE) as pilot:
        await _walk_to_the_first_room(app, pilot)
        assert "CHOOSE THE ROOM ON FLOOR 1" in _text(app, "panel")
        assert "BOSS:" in _text(app, "panel")
        assert app.query_one("#body", ScrollRegion).max_scroll_y == 0, "the map fits"
        choices = menus.map_choices(app.view.map)
        assert app.option_count() == len(choices) >= 2
        await pilot.press("1")
        await pilot.pause()
        assert app.view.map.floor == 1 and app.view.map.column == choices[1].x


@pytest.mark.asyncio
async def test_the_arrows_move_the_highlight_across_the_rooms():
    app = MinispireApp(log=False, seed=3, run=True)
    async with app.run_test(size=SIZE) as pilot:
        await _walk_to_the_first_room(app, pilot)
        choices = menus.map_choices(app.view.map)
        await pilot.press("right")
        await pilot.pause()
        assert app.focus == 1
        line = _floor_line(_text(app, "panel").splitlines(), 1)
        mark = _col(choices[1].x) - 3
        assert line[mark:mark + 3] == f"{screen.FOCUS_MARK} 1"
        await pilot.press("enter")
        await pilot.pause()
        assert app.view.map.floor == 1 and app.view.map.column == choices[1].x


@pytest.mark.asyncio
async def test_the_map_tab_is_the_map_and_read_only():
    app = MinispireApp(log=False, seed=3, run=True)
    async with app.run_test(size=SIZE) as pilot:
        await _walk_to_the_first_room(app, pilot)
        choices = menus.map_choices(app.view.map)
        await pilot.press("m")
        await pilot.pause()
        assert app.tab == "map" and app.mode is Mode.INSPECT
        line = _floor_line(_text(app, "panel").splitlines(), 1)
        for node in choices:
            letter = screen.ROOM_MARKS[node.room.name][0]
            assert line[_col(node.x) - 1:_col(node.x) + 1] == f"*{letter}"
        assert app.option_count() == 0
        await pilot.press("0", "enter")
        await pilot.pause()
        assert app.view.map.floor == 0, "the map tab must not act"
