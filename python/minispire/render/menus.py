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


def build_menu(view) -> Menu | None:
    """The screen on top as a menu, or None when there is none to draw: in a
    fight (the fight screen draws it) or once the run is over."""
    if view.neow is not None:
        buttons = [MenuButton(neow_label(o), o.action) for o in view.neow.options]
        return Menu("Neow offers a blessing", buttons)

    if view.reward is not None:
        r = view.reward
        buttons = [MenuButton(f"Take {_core.card_name(c.card)}", c.action) for c in r.cards]
        if r.take_max_hp_action >= 0:
            buttons.append(MenuButton("Singing Bowl: Max HP instead of a card", r.take_max_hp_action))
        buttons += [MenuButton(f"Take {_core.potion_name(p.id)}", p.action) for p in r.potions]
        notes = []
        if r.more_card_rewards:
            notes.append(f"{r.more_card_rewards} more card reward(s) after this one")
        if any(p.action < 0 for p in r.potions):
            notes.append("Potion belt full: discard one (b) to take a potion")
        return Menu("Rewards", buttons, notes)

    if view.shop is not None:
        s = view.shop
        buttons = []
        for c in s.cards:
            tag = "  SOLD" if c.sold else ("  (on sale)" if c.on_sale else "")
            buttons.append(MenuButton(f"{_core.card_name(c.card)}  {c.price}g{tag}", c.action))
        for r in s.relics:
            tag = "  SOLD" if r.sold else ""
            buttons.append(MenuButton(f"{_core.relic_name(r.id)}  {r.price}g{tag}", r.action))
        for p in s.potions:
            tag = "  SOLD" if p.sold else ""
            buttons.append(MenuButton(f"{_core.potion_name(p.id)}  {p.price}g{tag}", p.action))
        removal = ("Card removal  (used)" if s.removal_used
                   else f"Remove a card  {s.removal_price}g")
        buttons.append(MenuButton(removal, s.removal_action))
        return Menu("The merchant", buttons)

    if view.rest is not None:
        buttons = [MenuButton(pretty(o.option), o.action) for o in view.rest.options]
        notes = [] if any(b.enabled for b in buttons) else ["Nothing here can be used"]
        return Menu("Rest site", buttons, notes)

    if view.event is not None:
        e = view.event
        buttons = [MenuButton(pretty(o.option), o.action) for o in e.options]
        return Menu(_core.event_name(e.id), buttons)

    if view.chest is not None:
        size = pretty(view.chest.size).lower()
        return Menu("Treasure", [MenuButton(f"Open the {size} chest", view.chest.open_action)])

    if view.grid is not None:
        g = view.grid
        buttons = [MenuButton(_core.card_name(c.card), c.action) for c in g.candidates]
        notes = [f"Choose {g.picks} card(s)"]
        if len(g.staged) > 0:
            notes.append("Selected: " + ", ".join(_core.card_name(c) for c in g.staged))
        return Menu(pretty(g.kind), buttons, notes)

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
