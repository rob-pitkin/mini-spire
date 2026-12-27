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


def _header(**fields):
    """A HeaderView at the Ironclad's start: Burning Blood, an empty belt."""
    header = dict(hp=80, max_hp=80, gold=99, potion_slots=3, potions=[],
                  relics=[NS(id=_core.RelicId.BurningBlood, icon=-1)])
    header.update(fields)
    return NS(**header)


def _view(**screens):
    """A RunView with only the given screens set, as run_view() leaves the
    others None."""
    fields = dict(neow=None, reward=None, shop=None, rest=None, event=None,
                  chest=None, grid=None, room_event=None, screen=_core.RunScreen.Room,
                  phase=_core.Phase.Neow, map=NS(nodes=[], floor=0),
                  header=_header(), deck=[])
    fields.update(screens)
    return NS(**fields)


def test_pretty_splits_an_enum_name_into_words():
    assert menus.pretty(_core.EventOption.GoldenIdolTake) == "Golden Idol Take"
    assert menus.pretty(_core.BossId.TheGuardian) == "The Guardian"


def _blessing(bonus, drawback=_NONE_DRAWBACK, bonus_amount=0, drawback_amount=0, action=0):
    return NS(bonus=bonus, drawback=drawback, bonus_amount=bonus_amount,
              drawback_amount=drawback_amount, action=action)


def test_neow_reads_as_the_games_buttons_with_the_views_numbers():
    # run-tui.md §9.3: the drawback, then the bonus, with the numbers the
    # view carries (Q14) put into the engine's text (Q15).
    view = _view(neow=NS(options=[
        _blessing(_core.NeowBonus.BossRelic, action=7),
        _blessing(_core.NeowBonus.LargeMaxHp, _core.NeowDrawback.TakeDamage,
                  bonus_amount=16, drawback_amount=24, action=9),
        _blessing(_core.NeowBonus.TwoFiftyGold, _core.NeowDrawback.LoseMaxHp,
                  drawback_amount=8, action=11),
    ]))
    menu = menus.build_menu(view)
    assert [b.action for b in menu.buttons] == [7, 9, 11]
    assert [b.label for b in menu.buttons] == [
        "Replace your starter relic with a random Boss Relic.",
        "Take 24 damage. Gain 16 Max HP.",
        "Lose 8 Max HP. Gain 250 Gold.",
    ]


def test_every_blessing_reads_as_text_with_nothing_left_unfilled():
    # Every bonus with every drawback, pairs the game never offers included:
    # the label is the engine's text with its slots filled.
    drawbacks = list(_core.NeowDrawback.__members__.values())
    for bonus in _core.NeowBonus.__members__.values():
        for drawback in drawbacks:
            label = menus.neow_label(_blessing(bonus, drawback, 31, 47))
            assert label and "{" not in label and "}" not in label, (bonus, drawback)
            assert label.endswith(_core.neow_bonus_description(bonus).replace("{}", "31"))


def test_a_real_neow_screen_has_its_numbers_filled_in():
    # Whatever the seed rolled, which this does not depend on.
    env = _core.RunEnv()
    env.reset(3)
    menu = menus.build_menu(env.view())
    assert len(menu.buttons) == 4
    for button in menu.buttons:
        assert button.enabled and "{" not in button.label


def test_a_shop_greys_what_cannot_be_bought_and_names_its_way_out():
    # In the drawing's order (run-tui.md §9.5): the cards, the card removal,
    # the relics, the potions.
    view = _view(phase=_core.Phase.Shop, shop=NS(
        cards=[NS(card=_core.CardId.Anger, price=45, sold=False, on_sale=True, action=3,
                  buys_this=True),
               NS(card=_core.CardId.Clash, price=50, sold=True, on_sale=False, action=-1,
                  buys_this=False)],
        relics=[NS(id=_core.RelicId.Anchor, price=150, sold=False, action=-1)],
        potions=[], removal_price=75, removal_used=False, removal_action=11,
        leave_action=12))
    menu = menus.build_menu(view)
    assert [(b.enabled, b.action) for b in menu.buttons] == [
        (True, 3), (False, -1), (True, 11), (False, -1)]
    assert "(on sale)" in menu.buttons[0].label
    assert "SOLD" in menu.buttons[1].label
    assert menus.decline(view) == (12, "leave")


def test_a_reward_skips_its_cards_or_proceeds_past_its_potions():
    cards = _view(phase=_core.Phase.Reward, reward=NS(
        cards=[NS(card=_core.CardId.Anger, action=4)], take_max_hp_action=-1,
        potions=[], more_card_rewards=0, decline_action=20))
    assert menus.decline(cards) == (20, "skip")
    full = [NS(id=_core.PotionId.BlockPotion)] * 3
    potions = _view(phase=_core.Phase.Reward, header=_header(potions=full), reward=NS(
        cards=[], take_max_hp_action=-1,
        potions=[NS(id=_core.PotionId.FirePotion, action=-1)],
        more_card_rewards=0, decline_action=20))
    assert menus.decline(potions) == (20, "proceed")
    menu = menus.build_menu(potions)
    assert not menu.buttons[0].enabled
    assert any("belt full" in note for note in menu.notes)


def _potion_reward(header):
    return _view(phase=_core.Phase.Reward, header=header, reward=NS(
        cards=[], take_max_hp_action=-1, more_card_rewards=0, decline_action=20,
        potions=[NS(id=_core.PotionId.FirePotion, action=-1)]))


def test_a_greyed_potion_says_why():
    # §9.4: the view greys a potion reward under Sozu and with the belt full.
    sozu = [NS(id=_core.RelicId.BurningBlood, icon=-1), NS(id=_core.RelicId.Sozu, icon=-1)]
    full = [NS(id=_core.PotionId.BlockPotion)] * 3
    assert menus.potion_note(_potion_reward(_header(relics=sozu))) == "Sozu: potions cannot be obtained"
    assert "belt full" in menus.potion_note(_potion_reward(_header(potions=full)))
    # Sozu with a full belt: Sozu, since discarding would not help.
    assert "Sozu" in menus.potion_note(_potion_reward(_header(relics=sozu, potions=full)))
    takeable = _potion_reward(_header())
    takeable.reward.potions[0].action = 7
    assert menus.potion_note(takeable) is None


def test_singing_bowls_row_states_the_engines_amount():
    view = _view(phase=_core.Phase.Reward, reward=NS(
        cards=[NS(card=_core.CardId.Anger, action=4)], take_max_hp_action=9,
        potions=[], more_card_rewards=2, decline_action=20))
    menu = menus.build_menu(view)
    assert menu.buttons[1].label == f"Singing Bowl: gain {_core.SINGING_BOWL_MAX_HP} Max HP instead"
    assert menu.buttons[1].action == 9
    assert "2 more card rewards after this one" in menu.notes


# ------------------------------------------------------------ deck grids


def _grid(kind, *, picks=1, relic=None, event=None, neow=False, service=None, staged=()):
    return NS(kind=kind, picks=picks, relic=relic, event=event, neow=neow,
              service=service or _core.DeckChoiceService.__members__["None"],
              staged=list(staged), candidates=[], cancel_action=-1)


def test_every_grid_kind_has_a_verb():
    kinds = set(_core.RunScreenKind.__members__) - {"CardReward"}
    assert set(menus.GRID_VERBS) == kinds
    services = set(_core.DeckChoiceService.__members__) - {"None"}
    assert set(menus.SERVICE_NAMES) == services


def test_a_grids_title_names_its_kind_its_picks_and_what_opened_it():
    K = _core.RunScreenKind
    assert menus.grid_title(_grid(K.Upgrade, service=_core.DeckChoiceService.Smith)) == "Upgrade a card · Smith"
    assert menus.grid_title(_grid(K.Remove, picks=2, neow=True)) == "Remove 2 cards · Neow"
    assert menus.grid_title(_grid(K.Bottle, relic=_core.RelicId.BottledFlame)) == "Bottle a card · Bottled Flame"
    assert menus.grid_title(_grid(K.TransformAndUpgrade, picks=3, relic=_core.RelicId.Astrolabe)) == (
        "Transform and upgrade 3 cards · Astrolabe")
    assert menus.grid_title(_grid(K.Remove, service=_core.DeckChoiceService.ShopRemoval)) == (
        "Remove a card · The merchant")
    event = menus.grid_title(_grid(K.Offer, event=_core.EventId.BonfireSpirits))
    assert event == f"Offer a card · {_core.event_name(_core.EventId.BonfireSpirits)}"


def test_a_grid_lists_what_is_staged():
    view = _view(grid=_grid(_core.RunScreenKind.Remove, picks=2, neow=True,
                            staged=[_core.CardId.Strike]))
    assert menus.build_menu(view).notes == ["Choose 2 cards", "Selected: Strike"]


# ------------------------------------------------------------ the changes


def _seen(header, deck=(), **screens):
    """What changes() reads: the header and deck, and for Q26 the event
    screens and the room's event, none unless given."""
    fields = dict(event=None, grid=None, room_event=None, phase=_core.Phase.Map)
    fields.update(screens)
    return NS(header=header, deck=[NS(card=c, bottled=False) for c in deck], **fields)


def test_nothing_changed_is_no_line():
    view = _seen(_header(), [_core.CardId.Strike])
    assert menus.changes(view, view) == []


def test_the_changes_read_gold_hp_relics_potions_and_cards():
    C = _core.CardId
    before = _seen(_header(), [C.Strike, C.Strike, C.Bash])
    after = _seen(_header(gold=116, hp=86, max_hp=88,
                          relics=[NS(id=_core.RelicId.BurningBlood, icon=-1),
                                  NS(id=_core.RelicId.Anchor, icon=-1)],
                          potions=[NS(id=_core.PotionId.FirePotion)]),
                  [C.Strike, C.BashPlus, C.Anger])
    assert menus.changes(before, after) == [
        "Gold +17", "Max HP +8", "HP +6", "Obtained Anchor", "Obtained Fire Potion",
        "Upgraded Bash", "Removed Strike", "Added Anger"]


def test_losses_are_changes_too():
    C = _core.CardId
    before = _seen(_header(potions=[NS(id=_core.PotionId.FirePotion)]),
                   [C.Strike, C.Strike, C.Defend])
    after = _seen(_header(gold=0, max_hp=72, hp=72, relics=[NS(id=_core.RelicId.Anchor, icon=-1)]),
                  [C.Defend])
    assert menus.changes(before, after) == [
        "Gold -99", "Max HP -8", "HP -8", "Obtained Anchor", "Lost Burning Blood",
        "Fire Potion gone", "Removed Strike x2"]


def test_a_card_and_its_upgrade_both_added_is_no_upgrade():
    # Upgraded means one left while its upgrade arrived. Two arriving is two
    # cards added.
    C = _core.CardId
    before = _seen(_header(), [C.Strike])
    after = _seen(_header(), [C.Strike, C.Bash, C.BashPlus])
    assert menus.changes(before, after) == ["Added Bash", "Added Bash+"]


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
    assert menu.title == "Choose the room on floor 1"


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
