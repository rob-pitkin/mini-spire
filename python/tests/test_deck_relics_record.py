"""The deck and relics tabs, the run's recording and its end (run-tui.md
§9.7, Q27-Q29).

The drawings take views built in the test. The app tests start from
event_fixture_run_env, so the deck and the relics are known by construction;
the starting deck's order is the engine's starter list, not a draw. A bottled
card is built (a bottle relic and its mark), never chosen.
"""
from __future__ import annotations

import gzip
import io
import json
import shutil
from types import SimpleNamespace as NS

import numpy as np
import pytest
from rich.console import Console
from textual.widgets import Static

from minispire import _core
from minispire import playlog
from minispire.render import menus, screen
from minispire.render.app import MIN_COLUMNS, MIN_ROWS, MinispireApp

SIZE = (MIN_COLUMNS, MIN_ROWS)
E, C, R = _core.EventId, _core.CardId, _core.RelicId


def _lines(renderable, width: int = 100) -> list[str]:
    console = Console(width=width, record=True, color_system=None, file=io.StringIO())
    console.print(renderable)
    return console.export_text().splitlines()


def _relic(id_, icon=0, bottled=None):
    return NS(id=id_, icon=icon, bottled=bottled)


def _view(deck=(), relics=(), *, bottled=()):
    deck = [NS(card=c, bottled=i in bottled) for i, c in enumerate(deck)]
    header = NS(relics=list(relics), hp=50, max_hp=80, floor=3, final_floor=15,
                boss=_core.BossId.TheGuardian)
    return NS(deck=deck, header=header, outcome=_core.Outcome.InProgress)


# --- the deck tab ----------------------------------------------------------


def test_the_deck_lists_every_copy_in_the_decks_order_without_numbers():
    view = _view([C.Strike, C.Strike, C.Bash, C.Clothesline])
    _pinned, panel = screen.build_deck(view)
    lines = _lines(panel)
    assert "DECK · 4 CARDS" in lines[0]
    names = [line.strip("│ ▸").split()[0] for line in lines[1:-1]]
    assert names == ["Strike", "Strike", "Bash", "Clothesline"]
    assert not any("(0)" in line for line in lines), "read-only: no numbers"


def test_the_highlighted_card_is_drawn_in_full_above_the_list():
    view = _view([C.Strike, C.Bash])
    pinned, panel = screen.build_deck(view, focus=1)
    assert "Bash" in "\n".join(_lines(pinned))
    assert "Deal 8 damage" in "\n".join(_lines(pinned))
    assert [line for line in _lines(panel) if screen.FOCUS_MARK in line][0].count("Bash") == 1
    pinned, _panel = screen.build_deck(view)
    assert pinned is None


def test_a_bottled_copy_names_its_bottle():
    # Two Strikes, the second bottled: the mark picks the copy, the card id
    # the bottle (each bottle takes its own card type).
    view = _view([C.Strike, C.Strike], [_relic(R.BottledFlame, bottled=C.Strike)],
                 bottled={1})
    lines = [line for line in _lines(screen.build_deck(view)[1]) if "Strike" in line]
    assert "bottled" not in lines[0]
    assert "bottled (Bottled Flame)" in lines[1]


# --- the relics tab --------------------------------------------------------


def test_the_relics_tab_shows_each_relics_icon_and_a_bottles_card():
    view = _view(relics=[_relic(R.BurningBlood), _relic(R.PenNib, icon=3),
                         _relic(R.Anchor, icon=-1), _relic(R.BottledFlame, bottled=C.Bash)])
    lines = _lines(screen.build_relics(view))
    assert "RELICS · 4" in lines[0]
    body = {name: next(line for line in lines if name in line)
            for name in ("Burning Blood", "Pen Nib", "Anchor", "Bottled Flame")}
    assert body["Burning Blood"].rstrip(" │").endswith("Burning Blood")
    assert body["Pen Nib"].rstrip(" │").endswith("3")
    # Greyed says so in words, not by colour alone.
    assert body["Anchor"].rstrip(" │").endswith("greyed out")
    assert body["Bottled Flame"].rstrip(" │").endswith("holds Bash")


def test_every_relic_name_fits_its_column():
    longest = max(len(_core.relic_name(r)) for r in R.__members__.values())
    assert longest + 2 == screen.RELIC_NAME_WIDTH


# --- the run's end ---------------------------------------------------------


def _ended(outcome, floor):
    view = _view()
    view.outcome = outcome
    view.header.floor = floor
    return view


def test_a_won_run_names_the_boss_beaten():
    text = "\n".join(_lines(screen.build_run_end(_ended(_core.Outcome.Won, 16))))
    assert "THE RUN IS WON" in text and "Beat The Guardian." in text


def test_a_run_lost_before_the_boss_does_not_name_it():
    # Floor 15 is the top row, the last before the boss (final_floor).
    text = "\n".join(_lines(screen.build_run_end(_ended(_core.Outcome.Lost, 15))))
    assert "THE RUN IS OVER" in text and "Floor 15, HP 50/80" in text
    assert "Guardian" not in text


def test_a_run_lost_at_the_boss_says_it_reached_it():
    text = "\n".join(_lines(screen.build_run_end(_ended(_core.Outcome.Lost, 16))))
    assert "Reached the boss: The Guardian." in text


def test_the_end_says_when_the_step_cap_stopped_the_run_and_where_it_was_saved():
    text = "\n".join(_lines(screen.build_run_end(
        _ended(_core.Outcome.InProgress, 9), truncated=True, log_path="logs/x.jsonl.gz")))
    assert "The step cap was reached." in text
    assert "Run saved to logs/x.jsonl.gz" in text


# --- the tabs in the app ---------------------------------------------------


def _text(app, widget_id: str) -> str:
    console = Console(width=200, record=True, color_system=None, file=io.StringIO())
    console.print(app.query_one(f"#{widget_id}", Static).content)
    return console.export_text()


@pytest.mark.asyncio
async def test_the_arrows_choose_the_card_drawn_in_full_and_nothing_is_played():
    env = _core.event_fixture_run_env(1, E.BigFish, cards=[C.Clothesline])
    app = MinispireApp(log=False, run_env=env)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        await pilot.press("d")
        await pilot.pause()
        deck = [c.card for c in app.view.deck]
        assert app.option_count() == len(deck)
        assert _core.card_name(deck[0]) in _text(app, "board")
        last = len(deck) - 1
        await pilot.press(*["down"] * last)
        await pilot.pause()
        assert deck[last] == C.Clothesline
        assert "Clothesline" in _text(app, "board")
        # Only the main tab acts: a number here takes nothing.
        await pilot.press("1")
        await pilot.pause()
        assert app.tab == "deck" and app.view.event is not None


@pytest.mark.asyncio
async def test_the_relics_tab_lists_what_is_held_in_order():
    env = _core.event_fixture_run_env(1, E.BigFish, [R.Anchor, R.PenNib])
    app = MinispireApp(log=False, run_env=env)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        await pilot.press("r")
        await pilot.pause()
        panel = _text(app, "panel")
        at = [panel.index(_core.relic_name(r)) for r in (R.BurningBlood, R.Anchor, R.PenNib)]
        assert at == sorted(at)


# --- recording -------------------------------------------------------------


def _read(path) -> list[dict]:
    with gzip.open(path, "rt") as f:
        return [json.loads(line) for line in f]


@pytest.mark.asyncio
async def test_a_run_is_recorded_line_by_line(tmp_path):
    env = _core.event_fixture_run_env(5, E.BigFish)
    app = MinispireApp(log=True, log_dir=str(tmp_path), run_env=env)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        first_obs = np.array(app.obs)
        first_mask = list(env.action_mask())
        donut = menus.build_menu(app.view).buttons[1].action
        await pilot.press("1")  # Donut
        await pilot.pause()
        after_obs = np.array(app.obs)
    lines = _read(app.log_path)
    assert app.log_path.endswith("-run-seed5.jsonl.gz")
    assert [line["event"] for line in lines] == ["run", "state", "action", "state"]
    run, before, action, after = lines
    assert run["seed"] == 5
    assert run["obs_size"] == _core.RunEnv.OBS_SIZE == len(before["obs"])
    assert run["num_actions"] == len(first_mask) == len(before["action_mask"])
    assert run["layout_version"] == _core.LAYOUT_VERSION
    assert before["obs"] == [float(x) for x in first_obs]
    assert before["action_mask"] == [bool(b) for b in first_mask]
    assert before["phase"] == str(_core.Phase.Event) and before["turn"] is None
    assert action == {"event": "action", "floor": 1, "action": donut,
                      "reward": action["reward"], "terminated": False, "truncated": False}
    assert after["obs"] == [float(x) for x in after_obs]
    assert after["phase"] == str(_core.Phase.Map)


def test_a_log_whose_writer_was_killed_reads_to_its_last_line(tmp_path):
    # The file is copied while still open, as a killed app leaves it: no
    # gzip trailer. Every line written is in the copy, because each is
    # flushed; reading it ends in EOFError after the last one.
    env = _core.event_fixture_run_env(1, E.BigFish)
    log, path = playlog.open_log(env.run_seed, tmp_path, run=True)
    playlog.log_run_start(log, env)
    playlog.log_run_state(log, env, env.obs())
    playlog.log_run_action(log, env.floor, 7, 0.0, False, False)
    shutil.copy(path, tmp_path / "killed.gz")
    log.close()
    read = []
    with pytest.raises(EOFError):
        with gzip.open(tmp_path / "killed.gz", "rt") as f:
            for line in f:
                read.append(json.loads(line))
    assert [line["event"] for line in read] == ["run", "state", "action"]


def test_a_fight_is_still_logged_as_plain_lines(tmp_path):
    log, path = playlog.open_log(3, tmp_path)
    log.write("{}\n")
    log.close()
    assert path.endswith("-seed3.jsonl")
    assert (tmp_path / path.split("/")[-1]).read_text() == "{}\n"


@pytest.mark.asyncio
async def test_a_run_lost_in_an_event_ends_on_its_screen_with_the_log(tmp_path):
    # Reach Inside costs 3 HP before its roll, so at 1 HP it ends the run on
    # any roll.
    env = _core.event_fixture_run_env(1, E.ScrapOoze, hp=1)
    app = MinispireApp(log=True, log_dir=str(tmp_path), run_env=env)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        await pilot.press("0")
        await pilot.pause()
        assert app.finished
        panel = _text(app, "panel")
        assert "THE RUN IS OVER" in panel and "Floor 1, HP 0/" in panel
        assert f"Run saved to {app.log_path}" in panel
    last = _read(app.log_path)[-2]
    assert last["event"] == "action" and last["terminated"] is True


@pytest.mark.asyncio
async def test_a_run_the_step_cap_stops_says_so():
    # A cap of one step: the first blessing taken truncates the run.
    env = _core.RunEnv(step_cap=1)
    env.reset(2)
    app = MinispireApp(log=False, run_env=env)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        first = next(i for i, b in enumerate(menus.build_menu(app.view).buttons) if b.enabled)
        await pilot.press(str(first))
        await pilot.pause()
        assert app.finished
        assert "The step cap was reached." in _text(app, "panel")
