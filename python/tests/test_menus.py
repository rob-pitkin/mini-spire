"""The run's screens as menus (render/menus.py; run-tui.md Q7, Q9).

The menu builders are pure functions over a view, so most tests here hand them
a view built in the test. The coverage test plays random runs and checks, in
every state, that the TUI's buttons reach exactly the legal actions: an
invariant true of every draw (CLAUDE.md, rule 3).
"""
from __future__ import annotations

from types import SimpleNamespace as NS

import numpy as np

from minispire import _core
from minispire.render import menus
from minispire.render.app import RunFight

_NONE_DRAWBACK = _core.NeowDrawback.__members__["None"]


def _view(**screens):
    """A RunView with only the given screens set, as run_view() leaves the
    others None."""
    fields = dict(neow=None, reward=None, shop=None, rest=None, event=None,
                  chest=None, grid=None, screen=_core.RunScreen.Room,
                  phase=_core.Phase.Neow, map=NS(nodes=[], floor=0))
    fields.update(screens)
    return NS(**fields)


def test_pretty_splits_an_enum_name_into_words():
    assert menus.pretty(_core.EventOption.GoldenIdolTake) == "Golden Idol Take"
    assert menus.pretty(_core.BossId.TheGuardian) == "The Guardian"


def test_neow_shows_each_blessing_and_its_cost():
    view = _view(neow=NS(options=[
        NS(bonus=_core.NeowBonus.BossRelic, drawback=_NONE_DRAWBACK, action=7),
        NS(bonus=_core.NeowBonus.TwoFiftyGold, drawback=_core.NeowDrawback.Curse, action=9),
    ]))
    menu = menus.build_menu(view)
    assert [b.action for b in menu.buttons] == [7, 9]
    assert menu.buttons[0].label == "Boss Relic"
    assert menu.buttons[1].label == "Two Fifty Gold  (cost: Curse)"


def test_a_shop_greys_what_cannot_be_bought_and_names_its_way_out():
    view = _view(phase=_core.Phase.Shop, shop=NS(
        cards=[NS(card=_core.CardId.Anger, price=45, sold=False, on_sale=True, action=3),
               NS(card=_core.CardId.Clash, price=50, sold=True, on_sale=False, action=-1)],
        relics=[NS(id=_core.RelicId.Anchor, price=150, sold=False, action=-1)],
        potions=[], removal_price=75, removal_used=False, removal_action=11,
        leave_action=12))
    menu = menus.build_menu(view)
    assert [(b.enabled, b.action) for b in menu.buttons] == [
        (True, 3), (False, -1), (False, -1), (True, 11)]
    assert "(on sale)" in menu.buttons[0].label
    assert "SOLD" in menu.buttons[1].label
    assert menus.decline(view) == (12, "leave")


def test_a_reward_skips_its_cards_or_proceeds_past_its_potions():
    cards = _view(phase=_core.Phase.Reward, reward=NS(
        cards=[NS(card=_core.CardId.Anger, action=4)], take_max_hp_action=-1,
        potions=[], more_card_rewards=0, decline_action=20))
    assert menus.decline(cards) == (20, "skip")
    potions = _view(phase=_core.Phase.Reward, reward=NS(
        cards=[], take_max_hp_action=-1,
        potions=[NS(id=_core.PotionId.FirePotion, action=-1)],
        more_card_rewards=0, decline_action=20))
    assert menus.decline(potions) == (20, "proceed")
    menu = menus.build_menu(potions)
    assert not menu.buttons[0].enabled
    assert any("belt full" in note for note in menu.notes)


def test_a_screen_with_no_way_out_has_none():
    view = _view(event=NS(id=_core.EventId.BigFish, options=[
        NS(option=_core.EventOption.BigFishBanana, action=5)]))
    assert menus.decline(view) == (-1, "")


def test_the_map_offers_its_choosable_nodes_in_column_order():
    view = _view(phase=_core.Phase.Map, map=NS(floor=0, nodes=[
        NS(x=4, y=0, room=_core.RoomType.Monster, action=40),
        NS(x=1, y=0, room=_core.RoomType.Monster, action=10),
        NS(x=2, y=1, room=_core.RoomType.Elite, action=-1),
    ]))
    menu = menus.build_menu(view)
    assert [b.action for b in menu.buttons] == [10, 40]
    assert menu.title == "Choose a path to floor 1"


# ------------------------------------------------------------- coverage


def _reachable(env) -> set[int]:
    """Every action a player can take through the TUI now: the menu's
    buttons and its way out, the belt, and in a fight the hand at each
    target, an open choice's options and its decline, and End Turn."""
    view = env.view()
    out: set[int] = set()
    for slot in view.header.potions:
        out.update(a for a in (slot.discard_action, *slot.drink_actions) if a >= 0)
    if view.screen == _core.RunScreen.Combat:
        fight = RunFight(env)
        mask = fight.action_masks()
        for i in range(len(fight.state_piles().hand)):
            out.update(a for t in range(_core.CombatEnv.MAX_ENEMIES)
                       if mask[a := fight.play_action(i, t)])
        choice = fight.choice_view()
        out.update(a for k in range(len(choice.options))
                   if mask[a := fight.choice_action(k)])
        action, _label = menus.fight_decline(fight)
        if action >= 0:
            out.add(action)
        if mask[_core.CombatEnv.END_TURN_ACTION]:
            out.add(_core.CombatEnv.END_TURN_ACTION)
        return out
    menu = menus.build_menu(view)
    if menu is not None:
        out.update(b.action for b in menu.buttons if b.enabled)
    action, _label = menus.decline(view)
    if action >= 0:
        out.add(action)
    return out


def test_the_tui_reaches_exactly_the_legal_actions():
    # run-tui.md §4.2 through the layers the player uses (Q7, Q8, Q9). A
    # legal action missing here is a decision the TUI cannot make.
    for seed in range(1, 13):
        env = _core.RunEnv()
        env.reset(seed)
        rng = np.random.default_rng(seed)
        for _step in range(400):
            if env.terminated or env.truncated:
                break
            legal = set(np.flatnonzero(env.action_mask()).tolist())
            assert _reachable(env) == legal, (seed, _step, env.phase)
            env.step(int(rng.choice(sorted(legal))))
