"""Textual app for human play (ROB-83), a whole run since #76.

Replaces the print-and-prompt loop. The reason for the framework is not the
fight — turn-based combat is the friendliest case for print-and-prompt, since
nothing updates concurrently — it is the run: screens with lists, prices and
nested selection, tabs, plus scrolling.

Layering, which is the part worth protecting:

    keys.key_to_intent   pure, knows nothing about the game
    menus.build_menu     pure, a run screen's view -> its buttons
    MinispireApp         holds state, owns the multi-step selections
    screen.build_*       builds Rich renderables, knows nothing about input

The app is the only piece that knows a card or a potion might need a target.
keys.py sees "pick one of N" and cannot tell targeting from a mid-card choice;
screen.py draws what it is handed. That is deliberate — see keys.py's module
docstring.

The screen (docs/design/run-tui.md §4.4): a header and a tab bar on every
tab, then the tab. Only the game tab acts; the map, deck and relics tabs are
read-only. In a run the game tab is the fight screen during a fight, the map
while a room is chosen, and otherwise the screen on top: the reward screen,
a deck grid, the shop, or the menu panel (Neow, the rest site, an event, the
chest). Outside a fight, the tab bar says what the last step changed (Q17,
Q18). A run is recorded to logs/ as gzipped JSON lines (§9.7, Q29).

Between the tab bar and the footer the screen scrolls (Q10). In a fight the
board is pinned and the list under it scrolls (Q11), and after every redraw
the view moves the least that shows the highlight.
"""
from __future__ import annotations

import numpy as np
from rich.console import Group
from rich.text import Text
from textual import events
from textual.app import App, ComposeResult
from textual.containers import Vertical, VerticalScroll
from textual.geometry import Region
from textual.widgets import Static

from minispire import _core, playlog
from minispire.env import MinispireEnv
from minispire.render import menus, screen
from minispire.render.keys import (
    Cancel,
    Confirm,
    Decline,
    GoToTab,
    Mode,
    MoveFocus,
    MoveRow,
    OpenBelt,
    Quit,
    ScrollLine,
    ScrollPage,
    Select,
    StartNumber,
    SwitchTab,
    key_to_intent,
)

# Process exit codes, unchanged from the print-and-prompt loop so scripts and
# the docs keep working.
EXIT_WIN = 0
EXIT_LOSS = 1
EXIT_QUIT = 2

#: The smallest terminal the screens fit, columns x rows (run-tui.md §8).
#: Rows, measured 2026-12-21 (Q19): the tallest opening fight over 40 seeds of
#: each encounter pool, a 5-card hand, is 33 rows of board and hand, and a
#: run's header, tab bar and footer take 5 (the header is HP and gold, the
#: belt, and the relics), so 38. The single fight's header has no relics line
#: and needs 37; 37 was the minimum until runs became the default. Columns:
#: at 100 a three-enemy board draws its HP bars in full (at 80 they are cut
#: short; the numbers still show). A bigger hand, a long choice, a long menu,
#: or a relics line that wraps is taller than this and scrolls (Q10). Below
#: the minimum the app says so rather than drawing a broken screen.
MIN_COLUMNS = 100
MIN_ROWS = 38


def resolve_play_action(env, hand_index: int,
                        living_slots: list[int]) -> int | None:
    """The action for playing the copy at `hand_index`, or None if the player
    must pick a target.

    Separate from the app for the same reason keys.py is: it is a decision,
    and a decision inside an event handler can only be tested by driving a
    terminal. Three cases —

      * untargeted card -> canonical slot 0
      * one living enemy -> auto-target it, since there is nothing to choose
      * two or more -> None, and the caller opens the targeting screen

    Auto-targeting matters beyond convenience: prompting for a target when only
    one exists is a keypress the player cannot get wrong but still has to make.

    The action names THIS copy — (card, cost, target), v2-spec.md §6.5 — and
    the env builds it, so no layout arithmetic happens here.
    """
    card_id = env.state_piles().hand[hand_index]
    if not _core.card_targets_enemy(card_id):
        return env.play_action(hand_index, 0)
    if len(living_slots) == 1:
        return env.play_action(hand_index, living_slots[0])
    return None


def potion_targets(slot) -> list[int]:
    """The enemy slots a belt potion can be drunk at now (run-tui.md Q8). One
    slot means no target to pick: a potion that aims at nothing is drunk at
    slot 0, and an aimed one with one enemy alive at that enemy."""
    return [t for t, action in enumerate(slot.drink_actions) if action >= 0]


class RunFight:
    """The run's fight through the interface the fight screen reads
    (MinispireEnv's): RunEnv's fight accessors (run-tui.md §4.3), its mask
    under MinispireEnv's name, and the belt from the run's header."""

    def __init__(self, run_env) -> None:
        self._run = run_env

    def __getattr__(self, name):
        return getattr(self._run, name)

    def action_masks(self) -> np.ndarray:
        return np.asarray(self._run.action_mask())

    def belt(self):
        return self._run.view().header.potions


class ScrollRegion(VerticalScroll, can_focus=False, inherit_bindings=False):
    """A region that scrolls but takes no focus and binds no keys, so keys.py
    stays the only place a key gets a meaning. A plain VerticalScroll is
    focused on mount and brings its own bindings: the app still saw the keys
    keys.py maps, but End and Home scrolled whichever region had focus."""


class MinispireApp(App):
    """One interactive fight, or with `run=True` a whole run."""

    # The fight board's region is pinned above the body and capped at half the
    # space, past which it scrolls on its own (run-tui.md Q11); no measured
    # state reached the cap. A one-column scrollbar keeps the 100-column
    # minimum's HP bars whole.
    CSS = """
    Screen { layout: vertical; }
    #header { height: auto; }
    #tabs { height: auto; }
    #middle { height: 1fr; }
    #board-region { height: auto; max-height: 50%; }
    #body { height: 1fr; }
    ScrollRegion { scrollbar-size-vertical: 1; }
    #board { height: auto; }
    #panel { height: auto; }
    #footer { height: auto; color: $text-muted; }
    /* One line whatever the change line holds (Q18), cut with an ellipsis. */
    #tabs { height: 1; text-wrap: nowrap; text-overflow: ellipsis; }
    """

    def __init__(
        self,
        *,
        seed: int = 0,
        pool=None,
        deck=None,
        ascii_only: bool = False,
        log: bool = True,
        log_dir: str = "logs",
        env: MinispireEnv | None = None,
        run: bool = False,
        run_env=None,
    ) -> None:
        super().__init__()
        # `env`: a fight already set up, which the app plays as it stands
        # instead of resetting, as make_two_enemy_env returns one. For tests
        # that need a particular shape of fight; pool and deck do not apply.
        self._prepared = env is not None
        # `run_env`: a run already set up (neow_fixture_run_env), played as it
        # stands instead of reset, for tests that need a known screen.
        self._prepared_run = run_env is not None
        self.run_env = None
        if run or run_env is not None:
            self.run_env = run_env if run_env is not None else _core.RunEnv()
            env = RunFight(self.run_env)
        elif env is None:
            kwargs = {}
            if pool is not None:
                kwargs["pool"] = pool
            if deck is not None:
                kwargs["deck"] = deck
            env = MinispireEnv(**kwargs)
        self.env = env
        self._seed = seed
        self.ascii_only = ascii_only

        self.obs: np.ndarray | None = None
        self.view = None  # the run's RunView, refreshed after every step
        self.tab = "game"
        self.mode = Mode.PLAY
        self.focus = 0
        # The multi-step selections. A card or potion waiting for its target:
        # ("card", hand position) or ("potion", belt slot), with the slots it
        # can go to. Positions, not ids: two copies at different costs are
        # different plays (v2-spec.md §6.5).
        self.pending: tuple[str, int] | None = None
        self._targets: list[int] = []
        # The belt (Q8): None, "pick" (which potion) or "use" (drink or
        # discard `belt_slot`).
        self.belt_stage: str | None = None
        self.belt_slot = 0
        # The first digit of a two-digit number being typed (run-tui.md Q23),
        # or None. Held here and handed to key_to_intent, as focus is.
        self.pending_digit: int | None = None
        self._action_map: list = []
        self._pile_count = 0
        self._panel_content = Text("")  # what the body shows, for _follow_focus
        # What the last step changed (Q17), shown on the tab bar (Q18).
        self._changes: list[str] = []
        self.exit_code = EXIT_QUIT
        # Human games are the only expert trajectories this project has, so a
        # fight or run played and not recorded is data thrown away. Off in
        # tests, which would otherwise litter logs/ with a file per Pilot run;
        # the recording's own tests pass a temporary `log_dir`.
        self._want_log = log
        self._log_dir = log_dir
        self._log = None
        self.log_path: str | None = None
        # The run was stopped by the step cap rather than won or lost.
        self._truncated = False
        # True once the fight or run is over and the end screen is up. The app
        # stays alive in this state so the result can be read.
        self.finished = False
        # Textual sends a resize before on_mount has reset the env, and the
        # board drawn then read a fight that had not started: Character's
        # energy is uninitialised until reset (#77), and _energy_pips looped
        # over it. Nothing is drawn until the env is set up.
        self._mounted = False

    @property
    def pending_card(self):
        """The hand position waiting for a target, or None."""
        return self.pending[1] if self.pending and self.pending[0] == "card" else None

    # -- lifecycle ----------------------------------------------------------

    def compose(self) -> ComposeResult:
        yield Static(id="header")
        yield Static(id="tabs")
        with Vertical(id="middle"):
            with ScrollRegion(id="board-region"):
                yield Static(id="board")
            with ScrollRegion(id="body"):
                yield Static(id="panel")
        yield Static(id="footer")

    def on_mount(self) -> None:
        if self.run_env is not None:
            if not self._prepared_run:
                self.run_env.reset(self._seed)
            self.obs = np.asarray(self.run_env.obs())
            self.view = self.run_env.view()
        elif self._prepared:
            self.obs = self.env._last_obs
        else:
            self.obs, _ = self.env.reset(seed=self._seed)
        if self._want_log and self.run_env is not None:
            self._log, self.log_path = playlog.open_log(
                self.run_env.run_seed, self._log_dir, run=True)
            playlog.log_run_start(self._log, self.run_env)
            playlog.log_run_state(self._log, self.run_env, self.obs)
        elif self._want_log:
            self._log, self.log_path = playlog.open_log(self._seed, self._log_dir)
            playlog.log_state(self._log, self.env, self.obs)
        self._mounted = True
        self._settle()

    def on_unmount(self) -> None:
        # Close on the way out however the app ends — quit, win or loss. A log
        # left open loses its tail to the buffer.
        if self._log is not None:
            self._log.close()
            self._log = None

    def on_resize(self, _event: events.Resize) -> None:
        if self._mounted:
            self._redraw()

    # -- what is on screen --------------------------------------------------

    def main_screen(self) -> str:
        """What the game tab shows: "fight", "menu" or "over"."""
        if self.run_env is None:
            return "fight"
        if self.view.screen == _core.RunScreen.Combat:
            return "fight"
        if self.view.screen == _core.RunScreen.Over:
            return "over"
        return "menu"

    def tabs(self) -> list[str]:
        """The tabs on the bar. The piles exist only in a fight."""
        tabs = ["game"] if self.run_env is None else ["game", "map", "deck", "relics"]
        if self.main_screen() == "fight":
            tabs.append("piles")
        return tabs

    def menu(self):
        return menus.build_menu(self.view) if self.main_screen() == "menu" else None

    def belt(self):
        if self.run_env is not None:
            return self.view.header.potions
        return self.env.belt()

    def decline(self) -> tuple[int, str]:
        """The game tab's way out (Q9), or (-1, "")."""
        if self.main_screen() == "fight":
            return menus.fight_decline(self.env)
        if self.main_screen() == "menu":
            return menus.decline(self.view)
        return -1, ""

    # -- the option list ----------------------------------------------------
    #
    # Rendering and key handling BOTH go through this. They used to be derived
    # separately, and that is how a keypress comes to mean a different option
    # than the one the player was looking at.

    def option_count(self) -> int:
        """How many things the highlight can sit on right now.

        On a read-only tab these are browsable, not selectable — keys.py
        refuses to turn a keypress into an action there, so a count here does
        not make anything playable.
        """
        if self.tab == "piles":
            return self._pile_count
        if self.tab == "deck":
            return len(self.view.deck)
        if self.tab != "game":
            return 0
        if self.belt_stage == "pick":
            return len(self.belt())
        if self.belt_stage == "use":
            return len(screen.BELT_USE)
        if self.pending is not None:
            return len(self._targets)
        main = self.main_screen()
        if main == "menu":
            return len(self.menu().buttons)
        if main == "over":
            return 0
        view = self.env.choice_view()
        if view.active:
            return len(view.options)
        return len(self._action_map) + 1  # hand + End Turn

    def _settle(self) -> None:
        """Recompute the mode from the state, after a step or a tab change."""
        if self.tab not in self.tabs():
            self.tab = "game"
        if self.tab != "game":
            self.mode = Mode.INSPECT
        elif self.belt_stage or self.pending or self.main_screen() != "fight":
            self.mode = Mode.CHOOSE
        else:
            self.mode = Mode.CHOOSE if self.env.choice_view().active else Mode.PLAY
        self._redraw()

    # -- input --------------------------------------------------------------

    def on_key(self, event: events.Key) -> None:
        # The end screen takes any key. Routing it through key_to_intent would
        # mean a player who won and pressed "3" sat there wondering why nothing
        # happened — there is nothing left to decide.
        if self.finished:
            event.stop()
            self.exit(self.exit_code)
            return

        intent = key_to_intent(
            event.key,
            mode=self.mode,
            option_count=self.option_count(),
            focus=self.focus,
            pending_digit=self.pending_digit,
        )
        if intent is None:
            return
        event.stop()

        # Any key that does something ends a number being typed (Q23); the
        # second digit has already been read into a Select. Escape then does
        # only that, rather than also backing out of the screen.
        waiting, self.pending_digit = self.pending_digit, None
        if isinstance(intent, StartNumber):
            self.pending_digit = intent.digit
            self.focus = intent.digit
            self._redraw()
        elif isinstance(intent, Cancel) and waiting is not None:
            self._redraw()
        elif isinstance(intent, Quit):
            self.exit(self.exit_code)
        elif isinstance(intent, (SwitchTab, GoToTab)):
            self._switch_tab(intent)
        elif isinstance(intent, Cancel):
            self._cancel()
        elif isinstance(intent, Decline):
            action, _label = self.decline()
            if action >= 0 and self.belt_stage is None and self.pending is None:
                self._step(action)
        elif isinstance(intent, OpenBelt):
            if (self.belt_stage is None and self.pending is None
                    and self.main_screen() != "over" and len(self.belt()) > 0):
                self.belt_stage = "pick"
                self.focus = 0
                self._settle()
        elif isinstance(intent, (MoveFocus, MoveRow)):
            self._move(intent)
        elif isinstance(intent, ScrollPage):
            body = self.query_one("#body", ScrollRegion)
            if intent.delta < 0:
                body.scroll_page_up(animate=False)
            else:
                body.scroll_page_down(animate=False)
        elif isinstance(intent, ScrollLine):
            self.query_one("#body", ScrollRegion).scroll_relative(
                y=intent.delta, animate=False)
        elif isinstance(intent, (Select, Confirm)):
            self._choose(intent.index)

    def _switch_tab(self, intent) -> None:
        tabs = self.tabs()
        if isinstance(intent, SwitchTab):
            i = tabs.index(self.tab) if self.tab in tabs else 0
            self.tab = tabs[(i + intent.delta) % len(tabs)]
        elif intent.name in tabs:
            # A tab's letter on that tab goes back to the game, as p always
            # toggled the piles.
            self.tab = "game" if self.tab == intent.name else intent.name
        else:
            return
        # A half-made selection is kept: looking at another tab changes
        # nothing. The highlight starts over on the tab shown, and so does
        # the view.
        self.focus = 0
        self._scroll_home()
        self._settle()

    def _move(self, intent) -> None:
        count = self.option_count()
        if not count:
            return
        # A row is however wide the grid was drawn. keys.py reports "down a
        # row" without knowing that, which is why the width lives here next to
        # the rendering. The hand, a fight's choice and the piles are card
        # grids CARD_COLUMNS wide; targeting, menus and the belt are lists.
        step = intent.delta
        if isinstance(intent, MoveRow) and self._showing_card_grid():
            step *= screen.CARD_COLUMNS
        self.focus = (self.focus + step) % count  # wrap
        self._redraw()

    def _showing_card_grid(self) -> bool:
        if self.tab == "piles":
            return True
        return (self.tab == "game" and self.belt_stage is None
                and self.pending is None and self.main_screen() == "fight")

    def _cancel(self) -> None:
        """Back out one level (Escape)."""
        if self.pending is not None:
            kind, index = self.pending
            self.pending = None
            if kind == "potion":
                self.belt_stage, self.belt_slot = "use", index
        elif self.belt_stage == "use":
            self.belt_stage = "pick"
        elif self.belt_stage == "pick":
            self.belt_stage = None
        elif self.tab != "game":
            self.tab = "game"
        else:
            return
        self.focus = 0
        self._settle()

    def _choose(self, index: int) -> None:
        """Act on option `index` on the game tab."""
        if self.belt_stage == "pick":
            if 0 <= index < len(self.belt()):
                self.belt_stage, self.belt_slot = "use", index
                self.focus = 0
                self._settle()
            return
        if self.belt_stage == "use":
            self._use_potion(index)
            return
        if self.pending is not None:
            if not (0 <= index < len(self._targets)):
                return
            (kind, position), target = self.pending, self._targets[index]
            self.pending = None
            if kind == "card":
                self._step(self.env.play_action(position, target))
            else:
                self._step(self.belt()[position].drink_actions[target])
            return

        main = self.main_screen()
        if main == "menu":
            buttons = self.menu().buttons
            if 0 <= index < len(buttons) and buttons[index].enabled:
                self._step(buttons[index].action)
            return
        if main == "over":
            return

        if self.env.choice_view().active:
            # Entity-indexed (v2-spec.md §6.2): the env resolves option
            # `index` to its card's action, so the TUI adds no offsets.
            self._step(self.env.choice_action(index))
            return

        # PLAY: the hand, then End Turn.
        if index == len(self._action_map):
            self._step(_core.CombatEnv.END_TURN_ACTION)
            return
        if not (0 <= index < len(self._action_map)):
            return
        position = self._action_map[index]
        living = screen.living_enemy_slots(self.env)
        action = resolve_play_action(self.env, position, living)
        if action is not None:
            self._step(action)
            return
        # Two or more living enemies: enter the targeting phase. keys.py sees
        # this as an ordinary "pick one of N" — only the app knows it is a
        # target and that a card is waiting on it.
        self.pending = ("card", position)
        self._targets = living
        self.focus = 0
        self._settle()

    def _use_potion(self, index: int) -> None:
        slot = self.belt()[self.belt_slot]
        if index == 1:  # Discard
            if slot.discard_action >= 0:
                self._step(slot.discard_action)
            return
        if index != 0:
            return
        targets = potion_targets(slot)
        if not targets:
            return  # greyed: it cannot be drunk here
        if len(targets) == 1:
            self._step(slot.drink_actions[targets[0]])
            return
        self.belt_stage = None
        self.pending = ("potion", self.belt_slot)
        self._targets = targets
        self.focus = 0
        self._settle()

    # -- stepping -----------------------------------------------------------

    def _step(self, action: int) -> None:
        self.pending = None
        self.belt_stage = None
        self.focus = 0
        self._scroll_home()
        if self.run_env is not None:
            before = self.view
            floor = self.run_env.floor
            obs, reward, terminated, truncated, _info = self.run_env.step(action)
            self.obs = np.asarray(obs)
            playlog.log_run_action(self._log, floor, action, reward, terminated, truncated)
            playlog.log_run_state(self._log, self.run_env, self.obs)
            self.view = self.run_env.view()
            self._changes = menus.changes(before, self.view)
            self._truncated = bool(truncated)
            if terminated or truncated:
                won = self.run_env.outcome == _core.Outcome.Won
                self.exit_code = EXIT_WIN if won else EXIT_LOSS
                self.finished = True
            self._settle()
            return

        turn_before = self.env.turn_number
        self.obs, _reward, terminated, truncated, info = self.env.step(action)
        playlog.log_action(self._log, turn_before, action, _reward, terminated)
        playlog.log_state(self._log, self.env, self.obs)
        if terminated or truncated:
            # info["won"] comes from the engine (ROB-58) rather than being
            # inferred from the reward, which is shaped when hp_reward_coeff
            # is set and so is not a reliable win signal.
            won = bool(info.get("won", self.env.outcome == _core.Outcome.Won))
            self.exit_code = EXIT_WIN if won else EXIT_LOSS
            # Do NOT exit here. Textual tears the screen down on exit, so
            # exiting on the winning blow dropped the player straight back to a
            # shell prompt with no result — the fight simply vanished. Hold on
            # the end screen until a key is pressed, as the old loop did.
            self.finished = True
        self._settle()

    # -- rendering ----------------------------------------------------------

    def _too_small(self) -> bool:
        width, height = self.size
        return 0 < width < MIN_COLUMNS or 0 < height < MIN_ROWS

    def _redraw(self) -> None:
        header, tabs = self.query_one("#header", Static), self.query_one("#tabs", Static)
        if self.run_env is not None:
            header.update(screen.build_header(self.view.header))
        else:
            header.update(screen.build_fight_header(self.env))
        # What the last step changed (Q17), on the tab bar where it never
        # scrolls (Q18). Not in a fight, whose board shows what happens.
        changes = self._changes if self.main_screen() != "fight" else []
        tabs.update(screen.build_tabs(self.tabs(), self.tab, changes))
        board, panel = self._draw_tab()
        footer = self._footer()
        if self._too_small():
            # Drawn anyway, then covered: the hand's option map is built while
            # drawing, and keys index it, so a small terminal must not leave it
            # stale.
            width, height = self.size
            header.update(Text(
                f"The terminal is {width}x{height}. Mini-Spire needs at least "
                f"{MIN_COLUMNS}x{MIN_ROWS}: make the window bigger.", style="bold yellow"))
            tabs.update(Text(""))
            board, panel, footer = None, Text(""), Text("  q quit", style="dim")
        self._show(board, panel)
        self.query_one("#footer", Static).update(footer)

    def _show(self, board, panel) -> None:
        """Put the pinned board (None hides it) and the body's content up, then
        bring the highlight into view once they are laid out."""
        self.query_one("#board-region", ScrollRegion).display = board is not None
        self.query_one("#board", Static).update(board if board is not None else Text(""))
        self.query_one("#panel", Static).update(panel)
        self._panel_content = panel
        self.call_after_refresh(self._follow_focus)

    def _follow_focus(self) -> None:
        """Scroll the body the least amount that shows the highlight, found by
        its mark or style (run-tui.md §9.2)."""
        width = self.query_one("#panel", Static).size.width
        rows = screen.focus_rows(self._panel_content, width) if width > 0 else None
        if rows is None:
            return
        top, bottom = rows
        self.query_one("#body", ScrollRegion).scroll_to_region(
            Region(0, top, width, bottom - top + 1), animate=False, immediate=True)

    def _scroll_home(self) -> None:
        """A new screen or tab starts at its top. A highlight further down is
        then brought into view by _follow_focus."""
        if self._mounted:
            self.query_one("#body", ScrollRegion).scroll_home(animate=False, immediate=True)

    def _draw_tab(self):
        """The tab shown, as (pinned board or None, body). Only the fight board
        is pinned; everything else scrolls (run-tui.md Q11)."""
        if self.finished:
            if self.run_env is not None:
                return None, self._run_end()
            return None, screen.build_end_screen(self.env, self.env.outcome, self.log_path)
        if self.tab == "piles":
            content, self._pile_count = screen.build_piles(self.env, focus=self.focus)
            return self._fight_board(), content
        if self.tab == "map":
            # Read-only: the rooms that can be entered are marked, with no
            # highlight, so the arrows scroll it (run-tui.md §9.3).
            return None, screen.build_map(self.view.map)
        if self.tab == "deck":
            # Read-only, with a highlight: the arrows choose which card is
            # drawn in full above the list (run-tui.md §9.7).
            return screen.build_deck(self.view, focus=self.focus)
        if self.tab == "relics":
            return None, screen.build_relics(self.view)
        return self._draw_game_tab()

    def _run_end(self):
        return screen.build_run_end(self.view, truncated=self._truncated,
                                    log_path=self.log_path)

    def _fight_board(self):
        return screen.build_fight(self.env, ascii_only=self.ascii_only)

    def _belt_panel(self):
        """The open belt's panel, or None when it is closed."""
        if self.belt_stage == "pick":
            return screen.build_belt(self.belt(), focus=self.focus)
        if self.belt_stage == "use":
            return screen.build_belt_use(self.belt()[self.belt_slot], focus=self.focus)
        return None

    def _draw_game_tab(self):
        main = self.main_screen()
        focus = self.focus
        belt = self._belt_panel()
        if main == "over":
            return None, self._run_end()
        if main == "menu":
            # The highlight is on the belt while it is open, so the screen
            # under it shows none. The map is drawn as a map, numbered from
            # the menu's own list (menus.map_choices), so the keys still
            # press the menu's buttons.
            menu = self.menu()
            menu_focus = focus if belt is None else None
            pinned = None
            if menus.choosing_path(self.view):
                drawn = screen.build_map(self.view.map, title=menu.title,
                                         numbered=True, focus=menu_focus)
            elif self.view.reward is not None:
                drawn = screen.build_reward(self.view, menu, focus=menu_focus)
            elif self.view.grid is not None:
                # The highlighted card in full, pinned where the fight board
                # goes, so it stays in view however far the list scrolls.
                pinned, drawn = screen.build_grid(self.view, menu, focus=menu_focus)
            elif self.view.shop is not None:
                drawn = screen.build_shop(self.view, menu, focus=menu_focus)
            else:
                drawn = screen.build_menu_panel(menu, focus=menu_focus)
            return pinned, drawn if belt is None else Group(drawn, belt)

        board = self._fight_board()
        if belt is not None:
            return board, belt

        # Focus is only meaningful for the list the keys are indexing. While
        # targeting, that list is the enemies — so the hand must NOT also show a
        # highlight, or two things look selected at once.
        targeting = self.pending is not None
        if self.env.choice_view().active and not targeting:
            content, _count = screen.build_choice(self.env, focus=focus)
            self._action_map = []
        else:
            content, self._action_map = screen.build_hand(
                self.env, focus=None if targeting else focus
            )
        if targeting:
            prompt = Text("  target: ", style="bold yellow")
            for i, slot in enumerate(self._targets):
                name = _core.enemy_name(self.env.enemy_kinds()[slot])
                label = Text(f" {screen.FOCUS_MARK} ({i}) {name} " if i == focus
                             else f"   ({i}) {name} ")
                if i == focus:
                    label.stylize(screen.FOCUS_STYLE)
                prompt.append_text(label)
            prompt.append("   (esc to cancel)", style="dim")
            content = Group(content, prompt)
        return board, content

    def _footer(self) -> Text:
        if self.finished:
            return Text("  press any key to exit", style="dim")
        if self.tab != "game":
            # The arrows scroll only where there is nothing to highlight (Q12).
            scroll = "PgUp/PgDn scroll" if self.option_count() else "up/down PgUp/PgDn scroll"
            return Text(f"  read-only  ·  {scroll}  ·  g back to the game  ·  q quit",
                        style="dim")
        count = self.option_count()
        focus = self.focus if count else 0
        digits = "0-9 direct"
        if self.pending_digit is not None:
            digits = f"{self.pending_digit}… a second digit, or enter for ({self.pending_digit})"
        parts = [f"<- -> move ({focus + 1}/{count})", "enter select", digits]
        action, label = self.decline()
        if action >= 0 and self.belt_stage is None and self.pending is None:
            parts.append(f"s {label}")
        if len(self.belt()) > 0 and self.belt_stage is None and self.pending is None:
            parts.append("b potions")
        parts.append("q quit")
        return Text("  " + "  ·  ".join(parts), style="dim")


def run(
    seed: int = 0,
    *,
    pool=None,
    deck=None,
    ascii_only: bool = False,
    fight: bool = False,
) -> int:
    """Play a run, or with `fight` one fight. Returns the process exit code
    (0 win, 1 loss, 2 quit)."""
    app = MinispireApp(seed=seed, pool=pool, deck=deck, ascii_only=ascii_only,
                       run=not fight)
    result = app.run()
    if app.log_path:
        print(f"trajectory log: {app.log_path}")
    return result if isinstance(result, int) else app.exit_code
