"""Keypress -> intent translation for the TUI (ROB-83 part 1).

A pure function, deliberately: `App.run_test()` can drive a real terminal, but
a table of (key, mode) -> intent needs no terminal at all, and the interactive
loop is the part of the old TUI that `test_play.py` declares untestable.
Keeping the decision here means the widgets only have to render.

It knows nothing about the game. It does not know what a card is, that some
cards need a target, or that a choice is pending — only that the screen is
showing N options and the player pressed something. Targeting and a mid-card
choice are therefore the SAME mode to it: pick one of N. Which of the two is
happening, and what to do with the answer, is the app's business.

That split is what keeps this testable. The moment this function knows a card
needs a target, it needs to remember a half-finished selection, and a pure
function with memory is just a state machine wearing a hat.
"""
from __future__ import annotations

import enum
from dataclasses import dataclass


class Mode(enum.Enum):
    """What the screen is currently showing.

    CHOOSE covers every "pick one of N" screen — enemy targeting, Armaments'
    upgrade menu, Exhume's pile. They differ in what the options MEAN, which is
    exactly the thing this module is not allowed to care about.
    """

    PLAY = "play"        # hand + end turn
    INSPECT = "inspect"  # a read-only tab (piles, map, deck, relics); action keys are inert
    CHOOSE = "choose"    # pick one of N


@dataclass(frozen=True)
class Select:
    """Pick option `index` outright (a number key)."""

    index: int


@dataclass(frozen=True)
class MoveFocus:
    """Move the highlight by `delta` options, wrapping at the ends."""

    delta: int


@dataclass(frozen=True)
class MoveRow:
    """Move the highlight `delta` ROWS, wrapping at the ends.

    Separate from MoveFocus because the hand is drawn as a grid, and pressing
    down should drop to the card below rather than step one to the right.
    How wide a row is belongs to whoever laid the grid out, so this reports the
    intent and the app resolves it — keeping this module free of layout, the
    same way it is free of game rules.
    """

    delta: int


@dataclass(frozen=True)
class StartNumber:
    """A digit that begins a listed two-digit number (run-tui.md Q23): on a
    screen with more than 10 options, 1 of (13). The app moves the highlight
    to option `digit` and waits; the next key is read with `pending_digit`
    set to it, so a second digit completes the number and Enter takes the
    option highlighted."""

    digit: int


@dataclass(frozen=True)
class Confirm:
    """Take the focused option (Enter). Carries the index so the caller does
    not have to re-read focus and risk disagreeing about it."""

    index: int


class _Singleton:
    __slots__ = ()

    def __repr__(self) -> str:  # pragma: no cover - debugging aid
        return type(self).__name__

    def __eq__(self, other: object) -> bool:
        return type(self) is type(other)

    def __hash__(self) -> int:
        return hash(type(self))


class Cancel(_Singleton):
    """Back out of the current screen without acting (Escape)."""


@dataclass(frozen=True)
class SwitchTab:
    """Move to the next (+1) or previous (-1) tab (Tab, Shift-Tab)."""

    delta: int


@dataclass(frozen=True)
class GoToTab:
    """Jump to the tab a letter names (run-tui.md §4.4)."""

    name: str


class Decline(_Singleton):
    """Take the screen's way out, whichever it has: skip, done, proceed, leave
    or cancel (run-tui.md Q9). The app knows which, or that there is none."""


class OpenBelt(_Singleton):
    """Open the potion belt (run-tui.md Q8)."""


@dataclass(frozen=True)
class ScrollPage:
    """Scroll the view a page up (-1) or down (+1), leaving the highlight
    where it is (Page Up, Page Down; run-tui.md Q12)."""

    delta: int


@dataclass(frozen=True)
class ScrollLine:
    """Scroll the view a line up (-1) or down (+1). The arrows' meaning where
    there is nothing to highlight (Rob, 2026-12-21)."""

    delta: int


class Quit(_Singleton):
    """Leave the game."""


Intent = (
    Select | StartNumber | MoveFocus | MoveRow | Confirm | Cancel | SwitchTab
    | GoToTab | Decline | OpenBelt | ScrollPage | ScrollLine | Quit
)

# Textual's key names. Left/right step one option; up/down move a whole row,
# because the hand is drawn as a grid and treating down as +1 made the
# highlight crawl sideways when the player expected it to drop. Tab and
# Shift-Tab switch tabs instead (Rob, 2026-12-19, run-tui.md §11).
_BACK = {"left"}
_FORWARD = {"right"}

# The tabs' letters (run-tui.md §4.4): taken in every mode, as Tab is.
TAB_KEYS = {"g": "game", "m": "map", "d": "deck", "r": "relics", "p": "piles"}
_ROW_BACK = {"up"}
_ROW_FORWARD = {"down"}


def key_to_intent(
    key: str,
    *,
    mode: Mode,
    option_count: int,
    focus: int = 0,
    pending_digit: int | None = None,
) -> Intent | None:
    """Translate a keypress into an intent, or None if the key does nothing.

    `option_count` is however many things are selectable on screen right now,
    including End Turn when the hand is showing — the caller decides what the
    options are and keeps them in the same order it rendered them.

    `pending_digit` is the first digit of a two-digit number the player has
    started (StartNumber), or None. The caller holds it, as it holds `focus`,
    which keeps this a function of its arguments.

    None is returned rather than raising: an unbound key is the normal case,
    not an error, and every unhandled keypress in a TUI has to be survivable.
    """
    if key in ("q", "Q"):
        return Quit()
    if key == "tab":
        return SwitchTab(1)
    if key == "shift+tab":
        return SwitchTab(-1)
    if key.lower() in TAB_KEYS and len(key) == 1:
        return GoToTab(TAB_KEYS[key.lower()])
    if key == "escape":
        return Cancel()
    # The way out and the belt act, so a read-only tab ignores them, as it
    # ignores the digits below.
    if key in ("s", "b") and mode is Mode.INSPECT:
        return None
    if key == "s":
        return Decline()
    if key == "b":
        return OpenBelt()

    # Reading acts on nothing, so Page Up and Page Down work in every mode.
    if key == "pageup":
        return ScrollPage(-1)
    if key == "pagedown":
        return ScrollPage(1)

    if option_count <= 0:
        # Nothing to highlight, so up and down scroll instead (run-tui.md
        # Q12). Where there is a highlight they move it, and the view follows.
        if key in _ROW_BACK:
            return ScrollLine(-1)
        if key in _ROW_FORWARD:
            return ScrollLine(1)
        return None

    # Movement is allowed everywhere, including the pile view: browsing a pile
    # means moving a highlight over cards to read them.
    if key in _BACK:
        return MoveFocus(-1)
    if key in _FORWARD:
        return MoveFocus(1)
    if key in _ROW_BACK:
        return MoveRow(-1)
    if key in _ROW_FORWARD:
        return MoveRow(1)

    # ACTING is what the pile view forbids. A digit or Enter pressed while
    # browsing your discard must not play a card — the old loop guarded this
    # with an early `continue`, and that guard is exactly the kind that gets
    # lost moving into a widget tree, because nothing fails loudly when it
    # goes missing. Note this sits AFTER movement, not before: the first
    # version returned early for every key and made the pile view unbrowsable.
    if mode is Mode.INSPECT:
        return None

    if key == "enter":
        # A stale focus (the hand shrank under it) must not select whatever
        # happens to sit at that index now.
        return Confirm(focus) if 0 <= focus < option_count else None

    if len(key) == 1 and key.isdigit():
        digit = int(key)
        if pending_digit is not None:
            # A second digit that makes no listed number does nothing, and the
            # wait goes on: guessing what it meant could buy the wrong thing.
            index = pending_digit * 10 + digit
            return Select(index) if index < option_count else None
        if digit >= option_count:
            return None
        # Wait only when a listed number starts with this digit: on a screen
        # of 14, 1 does (10-13) and 2 to 9 act at once, as 0 always does.
        if digit > 0 and digit * 10 < option_count:
            return StartNumber(digit)
        return Select(digit)

    return None
