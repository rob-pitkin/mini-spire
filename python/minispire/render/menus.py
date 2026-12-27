"""The run's screens as plain menus, from its views (run-tui.md Q7, Q9).

Until a screen has its own drawing (steps 4-7), the main tab lists the screen
on top's buttons by name: numbered, greyed where the action is -1. A screen
with a drawing (the map, from step 3) still takes its buttons from here, so
the keys press the same list whatever is drawn. Every action comes from the
view, which sets it exactly when the run's mask says it is legal
(run_view.h), so a menu can reach every legal action (§4.2) and adds no
offsets.

Pure functions over a view, so they are tested on views built in the test,
with no terminal.
"""
from __future__ import annotations

import re
from collections import Counter
from dataclasses import dataclass, field

from minispire import _core


@dataclass(frozen=True)
class MenuButton:
    label: str
    action: int  # -1: shown, but cannot be pressed

    @property
    def enabled(self) -> bool:
        return self.action >= 0


@dataclass(frozen=True)
class Menu:
    title: str
    buttons: list[MenuButton] = field(default_factory=list)
    # Lines of context above the buttons: the cards staged on a grid, and so on.
    notes: list[str] = field(default_factory=list)


def pretty(member) -> str:
    """An enum member's name as words: ``GoldenIdolTake`` -> ``Golden Idol
    Take``. Descriptions of what each does come with #78."""
    name = member.name if hasattr(member, "name") else str(member)
    return re.sub(r"(?<=[a-z0-9])(?=[A-Z])", " ", name)


def _is_none(member) -> bool:
    return getattr(member, "name", None) == "None"


def neow_label(option) -> str:
    """A blessing as the game's button reads it: the drawback, then the
    bonus, with the numbers the view carries (run-tui.md §9.3, Q14-Q15)."""
    bonus = _core.neow_bonus_description(option.bonus).format(option.bonus_amount)
    if _is_none(option.drawback):
        return bonus
    drawback = _core.neow_drawback_description(option.drawback)
    return f"{drawback.format(option.drawback_amount)} {bonus}"


def choosing_path(view) -> bool:
    """Whether the screen on top is the map, a room being chosen."""
    return view.screen == _core.RunScreen.Room and view.phase == _core.Phase.Map


def map_choices(map_view) -> list:
    """The rooms that can be entered, in the order their buttons are numbered:
    column order. The map drawing numbers them from this same list, so the
    numbers drawn are the buttons the keys press (run-tui.md §9.3)."""
    return sorted((n for n in map_view.nodes if n.action >= 0), key=lambda n: n.x)


def potion_note(view) -> str | None:
    """Why the reward screen's or the shop's potions are greyed, when the belt
    or Sozu is why. The view greys them under Sozu and with the belt full
    (run_view.h); which one is read from the header. Sozu first: discarding
    would not help. A shop potion greyed only by its price needs no note: its
    price is drawn red (run-tui.md §9.5)."""
    if view.shop is not None:
        potions, verb = [p for p in view.shop.potions if not p.sold], "buy"
    else:
        potions, verb = view.reward.potions, "take"
    if not any(p.action < 0 for p in potions):
        return None
    header = view.header
    if any(r.id == _core.RelicId.Sozu for r in header.relics):
        return "Sozu: potions cannot be obtained"
    if len(header.potions) >= header.potion_slots:
        return f"Potion belt full: discard one (b) to {verb} a potion"
    return None


def rest_text(option) -> str:
    """What a campfire button does, or why it is greyed (run-tui.md Q22): the
    engine's text with the view's numbers in it. Rest's "{}" is its heal;
    Lift's and Girya's reason's is Girya's use cap."""
    if not _is_none(option.unusable):
        return _core.rest_unusable_description(option.unusable).format(_core.GIRYA_MAX_USES)
    text = _core.rest_option_description(option.option)
    if option.option == _core.RestOption.Rest:
        text = text.format(option.heal_amount)
        if option.regal_pillow_heal:
            pillow = _core.relic_name(_core.RelicId.RegalPillow)
            text += f" +{option.regal_pillow_heal} from {pillow}."
        return text
    return text.format(_core.GIRYA_MAX_USES)


def shop_order(shop) -> dict[str, int]:
    """The first button of each shelf in the shop's menu, in the drawing's
    reading order (run-tui.md §9.5): the cards, the card removal, the relics,
    the potions."""
    removal = len(shop.cards)
    return {"cards": 0, "removal": removal, "relics": removal + 1,
            "potions": removal + 1 + len(shop.relics)}


def _buys(item) -> int:
    """A shop slot's action. One action names every copy of a card or potion
    and buys the cheapest (run-env.md R4), so only the slot the view marks
    `buys_this` carries it; a dearer copy is greyed, and a note says why."""
    return item.action if item.buys_this else -1


def _copy_notes(items, first: int, name) -> list[str]:
    """For each greyed copy that the same action would buy elsewhere, which
    slot is bought."""
    notes = []
    for item in items:
        if item.action < 0 or item.buys_this:
            continue
        cheaper = next(i for i, other in enumerate(items)
                       if other.buys_this and _id(other) == _id(item))
        notes.append(f"{name(_id(item))}: the cheaper copy, ({first + cheaper}), is the one bought")
    return notes


def _id(item):
    """A shelf slot's card or potion."""
    return item.card if hasattr(item, "card") else item.id


#: A grid's kind as the verb in its title (run-tui.md §9.4), keyed by
#: RunScreenKind name so a new kind fails loudly. CardReward is the reward
#: screen, never a grid.
GRID_VERBS = {
    "Bottle": "Bottle",
    "Remove": "Remove",
    "Transform": "Transform",
    "TransformAndUpgrade": "Transform and upgrade",
    "Upgrade": "Upgrade",
    "Offer": "Offer",
    "Store": "Store",
    "Duplicate": "Duplicate",
}

#: The services' grids, named for what opened them.
SERVICE_NAMES = {"ShopRemoval": "The merchant", "Smith": "Smith", "Toke": "Toke"}


def _cards(n: int) -> str:
    return "a card" if n == 1 else f"{n} cards"


def grid_title(grid) -> str:
    """ "Upgrade a card · Smith": the kind, the picks and what opened it."""
    title = f"{GRID_VERBS[grid.kind.name]} {_cards(grid.picks)}"
    if grid.neow:
        source = "Neow"
    elif grid.event is not None:
        source = _core.event_name(grid.event)
    elif not _is_none(grid.service):
        source = SERVICE_NAMES[grid.service.name]
    elif grid.relic is not None:
        source = _core.relic_name(grid.relic)
    else:
        return title
    return f"{title} · {source}"


def _named(counts: Counter, name) -> list[str]:
    return [name(key) + (f" x{n}" if n > 1 else "") for key, n in counts.items()]


def changes(before, after) -> list[str]:
    """What one step changed, read from the views either side of it (run-tui.md
    Q17): gold, Max HP, HP, relics, potions and the deck. Net changes, not
    their sources, and nothing that is not in the views. A step in an event
    room is headed with the event's name (Q26)."""
    out = []
    b, a = before.header, after.header
    for label, was, now in (("Gold", b.gold, a.gold), ("Max HP", b.max_hp, a.max_hp),
                            ("HP", b.hp, a.hp)):
        if now != was:
            out.append(f"{label} {now - was:+d}")

    relics_was = Counter(r.id for r in b.relics)
    relics_now = Counter(r.id for r in a.relics)
    out += ["Obtained " + n for n in _named(relics_now - relics_was, _core.relic_name)]
    out += ["Lost " + n for n in _named(relics_was - relics_now, _core.relic_name)]

    potions_was = Counter(p.id for p in b.potions)
    potions_now = Counter(p.id for p in a.potions)
    out += ["Obtained " + n for n in _named(potions_now - potions_was, _core.potion_name)]
    out += [n + " gone" for n in _named(potions_was - potions_now, _core.potion_name)]

    # Counters keep first-seen order, so the cards read in deck order. A card
    # that left while its upgrade arrived was upgraded.
    deck_was = Counter(c.card for c in before.deck)
    deck_now = Counter(c.card for c in after.deck)
    gone, added = deck_was - deck_now, deck_now - deck_was
    upgraded = Counter()
    for card in list(gone):
        up = _core.upgraded_card(card)
        pairs = min(gone[card], added[up]) if up != card else 0
        if pairs:
            upgraded[card] += pairs
            gone[card] -= pairs
            added[up] -= pairs
    out += ["Upgraded " + n for n in _named(+upgraded, _core.card_name)]
    out += ["Removed " + n for n in _named(+gone, _core.card_name)]
    out += ["Added " + n for n in _named(+added, _core.card_name)]
    return _in_event(before, after, out)


def _in_event(before, after, out: list[str]) -> list[str]:
    """Names the event a step happened in (run-tui.md §9.6, Q26): a step that
    entered an event room, or that started on the event's screen or on a grid
    it opened. Its screens advance by themselves once a result is shown, and
    four events have none, so without this "Gold +100" would not say it was
    Wheel of Change.

    With nothing changed: no line when the step only arrived at the event's
    screen, which names it; the name alone when the event handed over to a
    fight, a grid or the reward screen (Lab's potions are not changes until
    claimed); otherwise "nothing"."""
    event = after.room_event
    if event is None:
        return out
    entered = before.room_event != event
    on_event = before.event is not None or (
        before.grid is not None and before.grid.event is not None)
    if not (entered or on_event):
        return out
    name = _core.event_name(event)
    if out:
        return [f"{name}: {out[0]}"] + out[1:]
    if entered and after.event is not None:
        return []
    if after.event is not None or after.phase == _core.Phase.Map:
        return [f"{name}: nothing"]
    return [name]


#: The event buttons' label column: the longest labels, "Take and Give" and
#: "Buy 3 Potions" (13), and two spaces (run-tui.md §9.6).
EVENT_LABEL_WIDTH = 15


def event_text(event, option) -> str:
    """What an event button says (run-tui.md §9.6, Q25): what it does, with
    the view's numbers and offers, or why it is greyed."""
    locked = _core.event_option_locked(option.option)
    if option.action < 0 and locked:
        return locked
    potion = _core.potion_name(event.offered_potion) if event.offered_potion is not None else ""
    card = _core.card_name(event.offered_card) if event.offered_card is not None else ""
    return _core.event_option_description(option.option).format(
        option.amount, option.amount2, potion=potion, card=card)


def build_menu(view) -> Menu | None:
    """The screen on top as a menu, or None when there is none to draw: in a
    fight (the fight screen draws it) or once the run is over."""
    if view.neow is not None:
        buttons = [MenuButton(neow_label(o), o.action) for o in view.neow.options]
        return Menu("Neow offers a blessing", buttons)

    if view.reward is not None:
        # The order the reward screen draws them in (screen.build_reward):
        # the cards, Singing Bowl's row, then the potions.
        r = view.reward
        buttons = [MenuButton(f"Take {_core.card_name(c.card)}", c.action) for c in r.cards]
        if r.take_max_hp_action >= 0:
            buttons.append(MenuButton(
                f"Singing Bowl: gain {_core.SINGING_BOWL_MAX_HP} Max HP instead",
                r.take_max_hp_action))
        buttons += [MenuButton(_core.potion_name(p.id), p.action) for p in r.potions]
        notes = []
        if r.more_card_rewards:
            plural = "s" if r.more_card_rewards > 1 else ""
            notes.append(f"{r.more_card_rewards} more card reward{plural} after this one")
        note = potion_note(view)
        if note:
            notes.append(note)
        return Menu("Rewards", buttons, notes)

    if view.shop is not None:
        # The order the shop is drawn in (screen.build_shop, shop_order).
        s = view.shop
        order = shop_order(s)
        buttons = []
        for c in s.cards:
            tag = "  SOLD" if c.sold else ("  (on sale)" if c.on_sale else "")
            buttons.append(MenuButton(f"{_core.card_name(c.card)}  {c.price}g{tag}", _buys(c)))
        removal = ("Card removal  (used)" if s.removal_used
                   else f"Remove a card  {s.removal_price}g")
        buttons.append(MenuButton(removal, s.removal_action))
        for r in s.relics:
            tag = "  SOLD" if r.sold else ""
            buttons.append(MenuButton(f"{_core.relic_name(r.id)}  {r.price}g{tag}", r.action))
        for p in s.potions:
            tag = "  SOLD" if p.sold else ""
            buttons.append(MenuButton(f"{_core.potion_name(p.id)}  {p.price}g{tag}", _buys(p)))
        notes = (_copy_notes(s.cards, order["cards"], _core.card_name)
                 + _copy_notes(s.potions, order["potions"], _core.potion_name))
        note = potion_note(view)
        if note:
            notes.append(note)
        return Menu("The merchant", buttons, notes)

    if view.rest is not None:
        buttons = [MenuButton(f"{pretty(o.option):<9}{rest_text(o)}", o.action)
                   for o in view.rest.options]
        notes = [] if any(b.enabled for b in buttons) else ["Nothing here can be used"]
        return Menu("Rest site", buttons, notes)

    if view.event is not None:
        e = view.event
        buttons = [MenuButton(f"{_core.event_option_label(o.option):<{EVENT_LABEL_WIDTH}}"
                              f"{event_text(e, o)}", o.action)
                   for o in e.options]
        notes = []
        if e.elite is not None:
            # StS tells it only through the body's description, which is
            # narrative and not copied (Q6 (a)); the view carries it for this.
            notes.append(f"The elite that may return: {pretty(e.elite)}.")
        return Menu(_core.event_name(e.id), buttons, notes)

    if view.chest is not None:
        # Only with Cursed Key held (treasure-room.md C1 (a)), so the note is
        # always true when this screen shows (run-tui.md §9.5).
        size = pretty(view.chest.size).lower()
        key = _core.relic_name(_core.RelicId.CursedKey)
        notes = [f"A {size} chest.",
                 f"{key}: opening it adds a random Curse to your deck."]
        return Menu("Treasure", [MenuButton("Open the chest", view.chest.open_action)], notes)

    if view.grid is not None:
        g = view.grid
        buttons = [MenuButton(_core.card_name(c.card), c.action) for c in g.candidates]
        notes = [f"Choose {_cards(g.picks)}"]
        if len(g.staged) > 0:
            notes.append("Selected: " + ", ".join(_core.card_name(c) for c in g.staged))
        return Menu(grid_title(g), buttons, notes)

    if choosing_path(view):
        buttons = [MenuButton(f"Column {n.x}: {pretty(n.room)}", n.action)
                   for n in map_choices(view.map)]
        return Menu(f"Choose the room on floor {view.map.floor + 1}", buttons)

    return None


def decline(view) -> tuple[int, str]:
    """The screen's way out and its name, or (-1, "") when it has none (Q9)."""
    if view.reward is not None:
        return view.reward.decline_action, "skip" if len(view.reward.cards) > 0 else "proceed"
    if view.shop is not None:
        return view.shop.leave_action, "leave"
    if view.rest is not None:
        return view.rest.leave_action, "leave"
    if view.chest is not None:
        return view.chest.leave_action, "leave it closed"
    if view.grid is not None:
        return view.grid.cancel_action, "cancel"
    return -1, ""


def fight_decline(fight) -> tuple[int, str]:
    """A fight's way out: declining an optional choice, which is "done" once
    something is staged and "skip" before (screen.py's prompt)."""
    choice = fight.choice_view()
    action = _core.CombatEnv.DECLINE_ACTION
    if choice.active and choice.is_optional and fight.action_masks()[action]:
        return action, "done" if len(choice.staged) > 0 else "skip"
    return -1, ""
