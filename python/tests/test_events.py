"""Events (run-tui.md §9.6, Q25-Q26).

The drawing tests hand menus.py views built in the test. The app tests start
from event_fixture_run_env, a run in the event's room after its entry rolls,
so the screen is known by construction; where a roll sets a number (Goop's
loss, the Dead Adventurer's elite) they read it from the view and assert what
holds for any roll.
"""
from __future__ import annotations

import io
from types import SimpleNamespace as NS

import pytest
from rich.console import Console
from textual.widgets import Static

from minispire import _core
from minispire.render import menus, screen
from minispire.render.app import MIN_COLUMNS, MIN_ROWS, MinispireApp

SIZE = (MIN_COLUMNS, MIN_ROWS)
E, O, C, P = _core.EventId, _core.EventOption, _core.CardId, _core.PotionId


def _lines(renderable, width: int = 100) -> list[str]:
    console = Console(width=width, record=True, color_system=None, file=io.StringIO())
    console.print(renderable)
    return console.export_text().splitlines()


def _option(option, action=1, amount=0, amount2=0):
    return NS(option=option, action=action, amount=amount, amount2=amount2)


def _event(id_, options, *, potion=None, card=None, elite=None):
    return NS(id=id_, options=options, offered_potion=potion, offered_card=card,
              elite=elite)


def _view(event):
    return NS(neow=None, reward=None, shop=None, rest=None, event=event, chest=None,
              grid=None, phase=_core.Phase.Event)


# --- the event screen, drawn ----------------------------------------------


def test_a_button_is_its_label_then_what_it_does_with_the_views_numbers():
    menu = menus.build_menu(_view(_event(E.ScrapOoze, [
        _option(O.ScrapOozeReachIn, 7, amount=5, amount2=45),
        _option(O.ScrapOozeLeave, 8)])))
    assert menu.title == "Scrap Ooze"
    assert [b.label for b in menu.buttons] == [
        "Reach Inside   Lose 5 HP. 45% chance to find a Relic.",
        "Leave          Nothing happens."]
    assert [b.action for b in menu.buttons] == [7, 8]


def test_a_greyed_button_says_what_it_requires():
    menu = menus.build_menu(_view(_event(E.TheCleric, [
        _option(O.ClericHeal, 3, amount=20),
        _option(O.ClericPurify, -1),
        _option(O.ClericLeave, 5)])))
    labels = [b.label for b in menu.buttons]
    assert labels[0].endswith("35 Gold: Heal 20 HP.")
    assert labels[1].endswith("Requires: 50 Gold.")
    assert not menu.buttons[1].enabled


def test_we_meet_again_names_what_it_asks_for():
    menu = menus.build_menu(_view(_event(E.WeMeetAgain, [
        _option(O.WeMeetAgainGivePotion, 1),
        _option(O.WeMeetAgainGiveGold, 2, amount=87),
        _option(O.WeMeetAgainGiveCard, 3),
        _option(O.WeMeetAgainAttack, 4)], potion=P.FirePotion, card=C.InflamePlus)))
    labels = [b.label for b in menu.buttons]
    assert labels[0].endswith("Lose Fire Potion. Obtain a Relic.")
    assert labels[1].endswith("Lose 87 Gold. Obtain a Relic.")
    assert labels[2].endswith("Lose Inflame+. Obtain a Relic.")


def test_the_dead_adventurer_says_which_elite_may_return():
    menu = menus.build_menu(_view(_event(E.DeadAdventurer, [
        _option(O.DeadAdventurerSearch, 1, amount=50),
        _option(O.DeadAdventurerLeave, 2)], elite=_core.DeadAdventurerElite.GremlinNob)))
    assert menu.notes == ["The elite that may return: Gremlin Nob."]
    assert menu.buttons[0].label.endswith(
        "Find loot. 50% chance the elite returns and you fight it.")


def test_every_button_fits_on_one_line_at_the_minimum_width():
    # A line too long for the panel wraps back to its left edge, under the
    # number. The longest each could be: three-digit numbers, and the longest
    # potion and card names the offers can hold.
    potion = max((_core.potion_name(p) for p in P.__members__.values()), key=len)
    card = max((_core.card_name(c) for c in C.__members__.values()), key=len)
    for option in O.__members__.values():
        for text in (_core.event_option_description(option),
                     _core.event_option_locked(option)):
            label = (f"{_core.event_option_label(option):<{menus.EVENT_LABEL_WIDTH}}"
                     f"{text.format(999, 999, potion=potion, card=card)}")
            panel = screen.build_menu_panel(menus.Menu("Event", [menus.MenuButton(label, 1)]))
            assert len(_lines(panel, MIN_COLUMNS)) == 3, label


# --- the change line names the event (Q26) ------------------------------


def _header(gold=99, hp=80, max_hp=80):
    return NS(gold=gold, hp=hp, max_hp=max_hp, relics=[], potions=[])


def _step(*, header=None, deck=(C.Strike,), room_event=None, event=None, grid=None,
          phase=_core.Phase.Map):
    return NS(header=header or _header(), deck=[NS(card=c, bottled=False) for c in deck],
              room_event=room_event, event=event, grid=grid, phase=phase)


_ON_SCREEN = NS()  # an event view; changes() asks only whether there is one


def test_a_screenless_event_heads_what_it_changed():
    before = _step()
    after = _step(header=_header(gold=199), room_event=E.WheelOfChange)
    assert menus.changes(before, after) == ["Wheel of Change: Gold +100"]


def test_a_screenless_event_that_changed_nothing_says_so():
    after = _step(room_event=E.MatchAndKeep)
    assert menus.changes(_step(), after) == ["Match and Keep!: nothing"]


def test_arriving_at_an_events_screen_adds_no_line():
    after = _step(room_event=E.TheCleric, event=_ON_SCREEN, phase=_core.Phase.Event)
    assert menus.changes(_step(), after) == []


def test_an_event_that_hands_over_to_a_reward_is_named_alone():
    after = _step(room_event=E.Lab, phase=_core.Phase.Reward)
    assert menus.changes(_step(), after) == ["Lab"]


def test_leaving_an_event_says_nothing_happened():
    before = _step(room_event=E.TheCleric, event=_ON_SCREEN, phase=_core.Phase.Event)
    after = _step(room_event=E.TheCleric)
    assert menus.changes(before, after) == ["The Cleric: nothing"]


def test_a_grid_the_event_opened_is_the_events_step():
    before = _step(room_event=E.Purifier, grid=NS(event=E.Purifier),
                   deck=(C.Strike, C.Defend))
    after = _step(room_event=E.Purifier, deck=(C.Defend,))
    assert menus.changes(before, after) == ["Purifier: Removed Strike"]


def test_after_the_event_its_room_is_not_named():
    # Lab's reward screen, then a potion claimed: a step in the room, but not
    # in the event.
    before = _step(room_event=E.Lab, phase=_core.Phase.Reward)
    after = _step(header=NS(**{**vars(_header()), "potions": [NS(id=P.FirePotion)]}),
                  room_event=E.Lab)
    assert menus.changes(before, after) == ["Obtained Fire Potion"]


def test_a_room_that_is_no_event_is_not_named():
    after = _step(header=_header(gold=111))
    assert menus.changes(_step(), after) == ["Gold +12"]


# --- the fixture ----------------------------------------------------------


def test_the_fixture_stands_in_the_event_with_what_it_was_given():
    env = _core.event_fixture_run_env(1, E.WeMeetAgain, [_core.RelicId.Anchor],
                                      cards=[C.Clothesline], potions=[P.FirePotion],
                                      gold=120, hp=50, floor=4)
    v = env.view()
    assert v.event.id == E.WeMeetAgain and v.room_event == E.WeMeetAgain
    assert (v.header.gold, v.header.hp, v.map.floor) == (120, 50, 4)
    assert C.Clothesline in [c.card for c in v.deck]
    assert [p.id for p in v.header.potions] == [P.FirePotion]
    assert _core.RelicId.Anchor in [r.id for r in v.header.relics]
    assert v.event.offered_potion == P.FirePotion
    assert v.event.offered_card == C.Clothesline


@pytest.mark.parametrize("event, kw", [
    (E.DeadAdventurer, dict(floor=6)),
    (E.Mushrooms, dict(floor=6)),
    (E.TheCleric, dict(gold=34)),
    (E.WomanInBlue, dict(gold=49)),
    (E.DivineFountain, {}),
    (E.BigFish, dict(floor=0)),
    (E.BigFish, dict(floor=16)),
    (E.BigFish, dict(potions=[P.FirePotion] * 4)),
    (E.BigFish, dict(gold=-1)),
    (E.BigFish, dict(hp=0)),
])
def test_the_fixture_refuses_what_the_game_would_not_offer(event, kw):
    with pytest.raises(ValueError):
        _core.event_fixture_run_env(1, event, **kw)


def test_the_gates_open_where_the_game_opens_them():
    for event, kw in [(E.DeadAdventurer, dict(floor=7)), (E.Mushrooms, dict(floor=7)),
                      (E.TheCleric, dict(gold=35)), (E.WomanInBlue, dict(gold=50)),
                      (E.DivineFountain, dict(cards=[C.Regret]))]:
        assert _core.event_fixture_run_env(1, event, **kw).view().room_event == event


# --- playing one ----------------------------------------------------------


def _text(app, widget_id: str) -> str:
    console = Console(width=200, record=True, color_system=None, file=io.StringIO())
    console.print(app.query_one(f"#{widget_id}", Static).content)
    return console.export_text()


def _app(event, **kw):
    return MinispireApp(log=False, run_env=_core.event_fixture_run_env(1, event, **kw))


@pytest.mark.asyncio
async def test_a_number_takes_the_option_its_button_names():
    app = _app(E.BigFish)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        assert "Donut          Max HP +5." in _text(app, "panel")
        max_hp = app.view.header.max_hp
        await pilot.press("1")
        await pilot.pause()
        assert app.view.header.max_hp == max_hp + 5
        assert "Big Fish: Max HP +5" in _text(app, "tabs")
        assert menus.choosing_path(app.view)


@pytest.mark.asyncio
async def test_banana_heals_what_its_button_says():
    app = _app(E.BigFish, hp=30)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        banana = app.view.event.options[0]
        assert banana.option == O.BigFishBanana
        assert f"Heal {banana.amount} HP." in _text(app, "panel")
        await pilot.press("0")
        await pilot.pause()
        assert app.view.header.hp == 30 + banana.amount
        assert f"Big Fish: HP +{banana.amount}" in _text(app, "tabs")


@pytest.mark.asyncio
async def test_leaving_goop_loses_the_gold_its_button_says():
    # The loss is rolled on entry; whatever it is, the button states it.
    app = _app(E.WorldOfGoop, gold=200)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        leave = app.view.event.options[1]
        assert leave.option == O.GoopLeave
        assert f"Lose {leave.amount} Gold." in _text(app, "panel")
        await pilot.press("1")
        await pilot.pause()
        assert app.view.header.gold == 200 - leave.amount


@pytest.mark.asyncio
async def test_a_greyed_option_cannot_be_taken():
    app = _app(E.TheCleric, gold=40)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        assert "Requires: 50 Gold." in _text(app, "panel")
        await pilot.press("1")
        await pilot.pause()
        assert app.view.event is not None and app.view.header.gold == 40


@pytest.mark.asyncio
async def test_a_removal_the_event_opened_is_named_when_it_is_made():
    app = _app(E.Purifier)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        await pilot.press("0")  # Pray
        await pilot.pause()
        assert app.view.grid is not None
        assert "REMOVE A CARD · PURIFIER" in _text(app, "panel")
        card = app.view.grid.candidates[0].card
        await pilot.press("0")
        await pilot.pause()
        assert f"Purifier: Removed {_core.card_name(card)}" in _text(app, "tabs")


@pytest.mark.asyncio
async def test_the_dead_adventurer_names_the_elite_it_rolled():
    app = _app(E.DeadAdventurer, floor=7)
    async with app.run_test(size=SIZE) as pilot:
        await pilot.pause()
        elite = menus.pretty(app.view.event.elite)
        assert f"The elite that may return: {elite}." in _text(app, "panel")
