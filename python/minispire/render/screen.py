"""rich-based screen rendering for the Mini-Spire TUI.

Reads the env's named views (fight_view, choice_view, state_piles) to render
the fight. Pure rendering — no input handling.

The fight board used to be read from the observation with offsets kept here,
and they drifted: the player-status slice started 4 floats early once the
player block grew from 5 base floats to 9, so a played card showed as Frail
and a run's gold as Entangle. The views name every value instead
(run-tui.md Q4), and a C++ test pins them to the observation.
"""
from __future__ import annotations

import functools
import io
import itertools

from rich.console import Console, Group
from rich.panel import Panel
from rich.style import Style
from rich.table import Table
from rich.text import Text

from minispire import _core
from minispire.render import avatars, sprites
from minispire.render.intent import intent_text
from minispire.render import menus
from minispire.render.menus import pretty

MAX_ENEMIES = _core.CombatEnv.MAX_ENEMIES


def living_enemy_slots(env) -> list[int]:
    """Slot indices of living enemies, in slot order."""
    return [e.slot for e in env.fight_view().enemies if e.alive]


STATUS_COLORS = {
    "Vulnerable": "orange3",
    "Weak": "purple",
    "Frail": "cyan",
    "Entangle": "magenta",
    "Strength": "red",
    "Dexterity": "green",
    "Ritual": "yellow",
    "Metallicize": "bright_black",
    "Enrage": "bright_red",
    "Artifact": "bright_yellow",
    # Player powers (Stage 4a). Unlisted names fall back to white.
    "DemonForm": "bright_red",
    "Combust": "orange3",
    "FeelNoPain": "cyan",
    "DarkEmbrace": "purple",
    "Evolve": "bright_green",
    "FireBreathing": "orange3",
    "Rupture": "red",
    "Juggernaut": "bright_magenta",
    "Rage": "bright_red",
    "FlameBarrier": "orange1",
    "Brutality": "red",
    "Berserk": "bright_yellow",
}

HP_BAR_WIDTH = 16


def cost_str(cost: int) -> str:
    """Display a card cost: 'X' for X-cost cards (kXCost sentinel, ROB-80),
    else the number."""
    return "X" if cost < 0 else str(cost)


def format_hp_bar(hp: int, max_hp: int, width: int = HP_BAR_WIDTH) -> Text:
    """Return a colored HP bar: filled '#' segments + empty '-' segments.

    Color reflects HP fraction: green > 60%, yellow 30-60%, red < 30%.
    """
    hp = max(hp, 0)
    if max_hp <= 0:
        filled = 0
    else:
        # ceil so any positive HP shows at least one filled segment.
        filled = (hp * width + max_hp - 1) // max_hp
    filled = max(0, min(filled, width))

    frac = (hp / max_hp) if max_hp > 0 else 0.0
    if frac > 0.6:
        color = "green"
    elif frac >= 0.3:
        color = "yellow"
    else:
        color = "red"

    bar = Text()
    bar.append("[", style="white")
    bar.append("#" * filled, style=color)
    bar.append("-" * (width - filled), style="dim")
    bar.append("]", style="white")
    return bar


def _status_line(debuffs, powers) -> Text:
    """Build a colored status-effects line from a view's stacks, debuffs
    first, in the observation's order. Empty Text if there are none."""
    out = Text()
    for i, stack in enumerate(list(debuffs) + list(powers)):
        if i > 0:
            out.append("  ")
        name = stack.id.name
        out.append(f"{name}({stack.stacks})", style=STATUS_COLORS.get(name, "white"))
    return out


def _energy_pips(energy: int, per_turn: int) -> Text:
    out = Text()
    for i in range(max(energy, 0)):
        if i > 0:
            out.append(" ")
        out.append("●", style="yellow")  # ●
    out.append(f"  {energy}/{per_turn}", style="white")
    return out


@functools.lru_cache(maxsize=1)
def _has_color() -> bool:
    """Whether the terminal can show colour at all.

    Deliberately NOT a truecolor check. Rich quantizes RGB down to 256 or 16
    colours by itself, and a quantized sprite still reads as a creature, so
    demanding truecolor would drop good terminals to ASCII for no reason. Only
    a genuinely colourless output — a pipe, a dumb terminal — needs the
    fallback, and there the sprite would be a field of identical blocks.

    `--ascii-only` remains the escape hatch for terminals that render colour
    fine but misalign unicode.
    """
    return Console().color_system is not None


def _avatar(name: str, hp: int, max_hp: int, ascii_only: bool) -> Text:
    """The creature's picture: a 12x12 sprite, or ASCII where colour is not
    available. `hp` picks the expression, not the palette (ROB-83)."""
    if not ascii_only and _has_color():
        sprite = sprites.SPRITES.get(name)
        if sprite is not None:
            hurt = max_hp > 0 and hp / max_hp <= avatars.CRITICAL_THRESHOLD
            return sprite.render("hurt" if hurt else "normal")
    return Text(avatars.select_avatar(name, hp, max_hp), style="bold")


def _entity_block(
    title: str,
    avatar_name: str,
    hp: int,
    max_hp: int,
    block: int,
    status: Text,
    extra_lines: list[Text] | None = None,
    ascii_only: bool = False,
) -> Group:
    """Render one entity: avatar, name, HP bar, block, plus extra lines."""
    lines: list = []
    lines.append(_avatar(avatar_name, hp, max_hp, ascii_only))
    lines.append(Text(title, style="bold white"))

    hp_line = Text("HP  ")
    hp_line.append_text(format_hp_bar(hp, max_hp))
    hp_line.append(f"  {max(hp, 0)}/{max_hp}", style="white")
    lines.append(hp_line)

    if block > 0:
        blk = Text("BLK ", style="cyan")
        blk.append("#" * min(block, 10), style="cyan")
        blk.append(f"  {block}", style="white")
        lines.append(blk)

    if status.plain:
        lines.append(status)

    if extra_lines:
        lines.extend(extra_lines)

    return Group(*lines)


def build_fight(env, *, ascii_only: bool = False) -> Panel:
    """Build the main fight panel from the env's fight view, without drawing
    it.

    Split from render_fight (ROB-83) so the same renderable can be printed to a
    Console OR returned from a Textual widget's render(). Textual draws Rich
    renderables natively, so the migration reuses this code rather than
    reimplementing it.
    """
    view = env.fight_view()
    c = view.character

    char = _entity_block(
        "IRONCLAD",
        "IRONCLAD",
        c.hp,
        c.max_hp,
        c.block,
        _status_line(c.debuffs, c.powers),
        extra_lines=[Text("NRG ").append_text(_energy_pips(c.energy, c.energy_per_turn))],
        ascii_only=ascii_only,
    )

    # One column per living enemy, labeled with its real per-slot name (ROB-79).
    enemy_columns: list[Group] = []
    for e in view.enemies:
        if not e.alive:
            continue
        i = e.intent
        intent = Text("Intent: ")
        intent.append_text(
            intent_text(
                is_attacking=i.attacking,
                attack_damage=i.damage,
                hits=i.hits,
                is_blocking=i.blocking,
                is_buffing=i.buffing,
                is_debuffing=i.debuffing,
                is_escaping=i.escaping,
                is_splitting=i.splitting,
                ascii_only=ascii_only,
            )
        )
        enemy_columns.append(
            _entity_block(
                f"[{e.slot}] {_core.enemy_name(e.kind).upper()}",
                avatars.avatar_key(e.kind),
                e.hp,
                e.max_hp,
                e.block,
                _status_line(e.debuffs, e.powers),
                extra_lines=[intent],
                ascii_only=ascii_only,
            )
        )

    grid = Table.grid(expand=True, padding=(0, 4))
    grid.add_column(ratio=1)  # character
    for _ in enemy_columns:
        grid.add_column(ratio=1)
    grid.add_row(char, *enemy_columns)

    return Panel(
        grid, title=f"MINI-SPIRE  ·  Turn {view.turn}", border_style="bright_blue"
    )


def render_fight(console: Console, env, *, ascii_only: bool = False) -> None:
    """Clear the screen and draw the fight panel. Used by the policy viewer;
    the Textual widgets call build_fight() and return the panel instead.
    """
    console.clear()
    console.print(build_fight(env, ascii_only=ascii_only))


def copy_playable(env, mask, hand_index: int) -> bool:
    """True if the copy at `hand_index` can be played at any target.

    A play names its copy — (card, cost, target), v2-spec.md §6.5 — so this
    asks about THAT copy: a full-price Bash can be unaffordable while a free
    one beside it is not. The env builds each action; nothing here knows the
    layout.
    """
    return any(bool(mask[env.play_action(hand_index, t)])
               for t in range(MAX_ENEMIES))


#: Marker on the focused entry. A style alone is not enough — reverse video is
#: invisible in some terminal themes, and a colour cannot be seen at all by a
#: player who cannot distinguish it. The caret carries the meaning; the style
#: reinforces it.
FOCUS_MARK = "▸"
FOCUS_STYLE = "bold black on bright_white"
_FOCUS = Style.parse(FOCUS_STYLE)


def _is_focus(segment) -> bool:
    style = segment.style
    if FOCUS_MARK in segment.text:
        return True
    return (style is not None and style.color == _FOCUS.color
            and style.bgcolor == _FOCUS.bgcolor)


def focus_rows(renderable, width: int) -> tuple[int, int] | None:
    """The first and last line the highlight is drawn on at `width`, or None.

    Every list draws its highlight with FOCUS_MARK or in FOCUS_STYLE: a card
    box by its border, a row by its mark (a greyed row keeps the mark and not
    the style). So the app keeps the highlight in view by finding those lines
    instead of asking each builder where it put it (run-tui.md §9.2).
    """
    console = Console(width=width, file=io.StringIO())
    lines = console.render_lines(renderable, console.options, pad=False)
    rows = [y for y, line in enumerate(lines) if any(_is_focus(seg) for seg in line)]
    return (rows[0], rows[-1]) if rows else None

#: Cards per row in the hand and choice grids. Published because the app moves
#: focus by whole rows on up/down, and a width it guessed independently would
#: send the highlight somewhere the player is not looking.
HAND_COLUMNS = 3

#: Width of a rendered card box (run-tui.md Q20). The title is the name and
#: cost, "Jack of All Trades+ {0}" at the longest, 23 characters, and Rich
#: keeps about 5 columns of border beside a title, so 28. The number a list
#: gives a card is on the bottom border: in the title, at 24 wide, it cut
#: the cost off 134 of the 271 card ids. Three across are 86 columns.
CARD_BOX_WIDTH = 28
CARD_COLUMNS = 3

#: Fixed box height, so boxes in one row line up. Without it Rich sizes each to
#: its own text and a row of three comes out ragged — Strike three rows tall
#: beside Bash at four, which reads as broken rather than as a grid.
#:
#: 7 = 2 border + 5 text lines, and 5 is the longest description in the pool
#: (Forethought+, wrapped at 24 columns) rather than a guess. A new card
#: longer than that would be clipped, which test_card_boxes_fit_their_
#: descriptions catches.
CARD_BOX_HEIGHT = 7


def build_card_box(card_id, cost: int, index: int | None = None,
                   focused: bool = False, dim: bool = False,
                   note: Text | None = None) -> Panel:
    """One card drawn as a card: name and cost on top, rules text below,
    and `index`, the number its list gives it, on the bottom border, with
    `note` after it (the shop's price and rarity).

    For the screens where the player has STOPPED to read — a pending choice, a
    pile they opened. The in-combat hand deliberately stays a compact list with
    detail on the focused card only: a card box is ~7 rows, so a ten-card hand
    at three across is over 30 rows and does not fit an 80x24 terminal. Real
    StS makes the same split, compact in hand and full when you inspect.
    """
    title = Text()
    title.append(_core.card_name(card_id), style="dim" if dim else "bold")
    title.append(f" {{{cost_str(cost)}}}", style="dim" if dim else "yellow")
    number = None
    if index is not None:
        number = Text(f"({index})", style="dim" if dim else "bold white")
    if note is not None:
        number = Text(" ") if number is None else number + Text(" ")
        number.append_text(note)

    body = Text(
        _core.card_description(card_id), style="dim" if dim else "italic"
    )
    return Panel(
        body,
        title=title,
        subtitle=number,
        subtitle_align="left",
        width=CARD_BOX_WIDTH,
        height=CARD_BOX_HEIGHT,
        border_style=FOCUS_STYLE if focused else ("grey35" if dim else "grey50"),
        padding=(0, 1),
    )


def _card_grid(boxes: list[Panel], columns: int = CARD_COLUMNS) -> Table:
    """Lay card boxes out in a grid, padding the last row so it aligns."""
    table = Table.grid(padding=(0, 1))
    for _ in range(columns):
        table.add_column()
    row: list = []
    for box in boxes:
        row.append(box)
        if len(row) == columns:
            table.add_row(*row)
            row = []
    if row:
        while len(row) < columns:
            row.append(Text(""))
        table.add_row(*row)
    return table


def build_hand(env, *, focus: int | None = None) -> tuple[Panel, list]:
    """Build the hand panel and the local-index -> hand-position map together.

    The map holds hand POSITIONS, not CardIds: two Bashes at different costs
    are different plays (v2-spec.md §6.5), and a keypress must play the copy
    whose box the player pressed. ``env.play_action(position, target)`` turns
    a position into the action.

    Returned as a pair on purpose (ROB-83). The map is what a keypress indexes
    into, and the panel is what the player read before pressing — deriving them
    in separate passes is how a selection ends up meaning a different card than
    the one on screen. One pass, one source, no chance of disagreement.

    Each playable card slot gets a local index; targeting is resolved by the
    caller, since a card's global action depends on the chosen target (ROB-60).
    The end-turn local index is len(action_map), and End Turn is drawn as a real
    entry so the highlight can land somewhere visible when it is selected.

    The hand renders as card boxes, same as the choice and pile screens. It was
    a compact list first, on the reasoning that boxes cost too much vertical
    space to play from — but reading a card's text should not require arrowing
    onto it, and one consistent way of drawing a card beats two.

    Unplayable cards still render, dimmed and unnumbered, because knowing what
    you are holding and cannot afford is part of planning the turn.
    """
    mask = env.action_masks()
    piles = env.state_piles()
    hand = piles.hand

    action_map: list = []  # local index -> hand position
    boxes: list = []
    # Each copy's own cost, not CardData.cost and not env.effective_cost(id).
    # The base cost is a number the engine would not charge once Infernal Blade
    # or Blood for Blood has acted; the per-type cost is the CHEAPEST copy, so
    # one Madness'd Strike showed every Strike in hand as free.
    for position, (card_id, cost) in enumerate(zip(hand, piles.hand_costs)):
        playable = copy_playable(env, mask, position)
        index = None
        if playable:
            index = len(action_map)
            action_map.append(position)
        boxes.append(
            build_card_box(
                card_id,
                cost,
                index=index,
                focused=(index is not None and index == focus),
                dim=not playable,
            )
        )

    body: list = [Text("HAND:", style="bold")]
    body.append(_card_grid(boxes) if hand else Text("   (empty)", style="dim"))

    # End Turn is an option like any other, so it gets an index and can hold the
    # highlight. Previously it existed only in the footer text, which meant
    # arrowing onto it looked like the highlight had vanished.
    end_index = len(action_map)
    end = Text()
    end.append(f"{FOCUS_MARK} " if focus == end_index else "  ")
    end.append(f"({end_index}) End Turn", style="bold white")
    if focus == end_index:
        end.stylize(FOCUS_STYLE)
    body.append(Text(""))
    body.append(end)

    return Panel(Group(*body), border_style="grey50"), action_map


# Human-readable prompt per ChoiceKind. Keyed by enum name so a new kind shows
# up as a missing-key error rather than silently rendering the wrong prompt.
CHOICE_PROMPTS = {
    "UpgradeCardInHand": "Upgrade a card in your hand",
    "HandToTopOfDraw": "Put a card from your hand on top of your draw pile",
    "DiscardToTopOfDraw": "Put a card from your discard pile on top of your draw pile",
    "ExhaustToHand": "Put a card from your exhaust pile into your hand",
    "CopyAttackOrPowerInHand": "Choose an Attack or Power to copy",
    "ExhaustCardInHand": "Exhaust a card from your hand",
    "DiscoverCard": "Choose a card to add to your hand",
    "DiscoverColorlessCard": "Choose a Colorless card to add to your hand",
    "DrawPileSkillToHand": "Choose a Skill from your draw pile",
    "DrawPileAttackToHand": "Choose an Attack from your draw pile",
    "HandToBottomOfDraw": "Put a card from your hand on the bottom of your draw pile",
    "DiscardForDraw": "Discard any number of cards, then draw that many",
    "DiscardToHand": "Return a card from your discard pile to your hand",
}

# A Discover menu's prompt names what it rolled from (potion-effects.md S2):
# the Attack, Skill and Power Potions offer one card type, and the kind alone
# cannot say which. Keyed by GenerationPool name; the kind's prompt stands for
# any pool not listed.
DISCOVER_PROMPTS = {
    "ClassAttack": "Choose an Attack to add to your hand",
    "ClassSkill": "Choose a Skill to add to your hand",
    "ClassPower": "Choose a Power to add to your hand",
}

#: The "no source card" sentinel: the choice was opened by a relic (Toolbox)
#: rather than by a card. Fetched with getattr because Python cannot spell
#: ``CardId.None`` — the same reason ``ChoiceKind.None`` is read this way.
NO_SOURCE_CARD = getattr(_core.CardId, "None")


def build_choice(env, *, focus: int | None = None) -> tuple[Panel, int]:
    """Build the pending-choice panel and its option count.

    Local index i is answered with ``env.choice_action(i)``. Choices are
    entity-indexed, so the global action is the card's own index in the
    card-selection block rather than anything derived from i, and the caller
    needs no mapping table of its own. The count is returned alongside the panel
    for the same reason build_hand returns its map: it is what a keypress is
    bounds-checked against, and it must describe the panel actually shown.
    """
    view = env.choice_view()
    prompt = DISCOVER_PROMPTS.get(view.pool.name) or CHOICE_PROMPTS.get(
        view.kind.name, f"Choose a card ({view.kind.name})"
    )

    header = Text()
    # Only a CARD-opened choice gets the "<card>:" prefix. Toolbox's menu is
    # opened by a relic and has no source card, and naming one there would
    # attribute the prompt to a card the player never played.
    if view.source_card != NO_SOURCE_CARD:
        header.append(f"{_core.card_name(view.source_card)}: ", style="bold yellow")
    header.append(prompt, style="bold white")
    if view.copies > 1:
        header.append(f"  (x{view.copies} copies)", style="yellow")
    if view.arrives_free:
        header.append("  (costs 0 this turn)", style="yellow")

    # Full card boxes, not a name list. This is the screen where the player has
    # stopped to decide, and choosing which card to Exhume or upgrade is not
    # answerable from a name once the pool is 154 cards deep.
    table = _card_grid([
        build_card_box(card_id, cost, index=i, focused=(i == focus))
        for i, (card_id, cost) in enumerate(zip(view.options, view.option_costs))
    ])

    body: list = [header, Text(""), table]
    # A multi-select's staged picks have left the offer (and, from the hand,
    # the hand), so they are listed here or nowhere.
    if len(view.staged) > 0:
        names = ", ".join(_core.card_name(c) for c in view.staged)
        body.append(Text(f"\nSelected: {names}", style="cyan"))
    if view.is_optional:
        # Decline ends a multi-select once anything is picked; before that, and
        # for a single pick, it skips.
        label = "done" if len(view.staged) > 0 else "skip"
        body.append(Text(f"\n(s) {label}", style="dim"))

    return Panel(Group(*body), border_style="yellow", title="CHOOSE"), len(view.options)


#: Above this many cards a pile renders as a name list rather than card boxes.
#: A 40-card draw pile as boxes is ~14 rows of grid — past the point where
#: "inspect one card" turns into "scroll past everything".
PILE_BOX_LIMIT = 12


def build_piles(env, *, focus: int | None = None) -> tuple[Panel, int]:
    """Build the pile-view panel (toggled with 'p') and its focusable count.

    Small piles render as card boxes, because opening the exhaust pile is
    usually a question about ONE card's text. Large piles stay a name list:
    boxes stop helping the moment they no longer fit on screen together.

    Focus moves a highlight across every boxed card, in render order —
    draw, then discard, then exhaust — so the pile view is browsable rather
    than a static dump. Nothing here is selectable; keys.py refuses to turn a
    keypress into an action while the piles are open.
    """
    piles = env.state_piles()
    boxed = 0  # running count, so focus indexes match render order

    # Discard and exhaust are lists of copies, so each copy shows its own cost.
    def fmt_list(cards, costs) -> Text | Table:
        nonlocal boxed
        if not cards:
            return Text("    (empty)", style="dim")
        if len(cards) <= PILE_BOX_LIMIT:
            grid = _card_grid([
                build_card_box(c, cost, focused=(focus == boxed + i))
                for i, (c, cost) in enumerate(zip(cards, costs))
            ])
            boxed += len(cards)
            return grid
        out = Text()
        for c, cost in zip(cards, costs):
            out.append(f"    {_core.card_name(c):<20}", style="white")
            out.append(f"{{{cost_str(cost)}}}\n", style="yellow")
        return out

    def fmt_counts(cost_map) -> Text | Table:
        nonlocal boxed
        if not cost_map:
            return Text("    (empty)", style="dim")
        # One entry per (type, cost), sorted by CardId and then cost. Copies of
        # a type can differ in cost (Madness, a Snecko roll), and StS's
        # draw-pile screen shows each copy's own; sorting, rather than pile
        # order, is what keeps the draw order hidden.
        entries = [
            (c, cost, len(list(group)))
            for c in sorted(cost_map, key=lambda x: int(x))
            for cost, group in itertools.groupby(cost_map[c])
        ]
        if len(entries) <= PILE_BOX_LIMIT:
            grid = _card_grid([
                build_card_box(c, cost, focused=(focus == boxed + i))
                for i, (c, cost, _) in enumerate(entries)
            ])
            boxed += len(entries)
            return grid
        out = Text()
        for c, cost, count in entries:
            out.append(f"    {_core.card_name(c):<20}", style="white")
            out.append(f"x{count}  ", style="bright_white")
            out.append(f"{{{cost_str(cost)}}}\n", style="yellow")
        return out

    draw_total = sum(piles.draw.values())
    # Built in render order on purpose: `boxed` accumulates as each section is
    # laid out, so a focus index means the same card the player is looking at.
    draw_section = fmt_counts(piles.draw_costs)
    discard_section = fmt_list(piles.discard, piles.discard_costs)
    exhaust_section = fmt_list(piles.exhaust, piles.exhaust_costs)
    body = Group(
        Text(f"DRAW ({draw_total}, shuffled — order hidden):", style="bold"),
        draw_section,
        Text(f"DISCARD ({len(piles.discard)}, top-most last):", style="bold"),
        discard_section,
        Text(f"EXHAUST ({len(piles.exhaust)}):", style="bold"),
        exhaust_section,
    )
    return Panel(body, title="PILES", border_style="grey50"), boxed


def build_end_screen(env, outcome, log_path: str | None) -> Panel:
    """Build the end-of-fight screen.

    Split out (ROB-86) because the Textual app exited the instant the fight
    ended, and Textual tears the screen down on exit — so a player who won saw
    their terminal prompt, not a result. The app now renders this and waits for
    a keypress, which is what the print-and-prompt loop did all along.

    Smoke Bomb's escape is its own result. It used to render as a loss, since
    every outcome but Won did.
    """
    banners = {
        _core.Outcome.Won: ("*** YOU WIN ***", "bold green"),
        _core.Outcome.Escaped: ("*** YOU ESCAPED ***", "bold yellow"),
    }
    words, style = banners.get(outcome, ("*** YOU LOSE ***", "bold red"))
    banner = Text(words, style=style, justify="center")

    view = env.fight_view()
    c = view.character
    summary = Text()
    summary.append(f"\nIRONCLAD  HP {max(c.hp, 0)}/{c.max_hp}\n", style="white")
    living = [e for e in view.enemies if e.alive]
    if living:
        for e in living:
            name = _core.enemy_name(e.kind).upper()
            summary.append(f"{name}  HP {max(e.hp, 0)}/{e.max_hp}\n", style="white")
    else:
        summary.append("All enemies defeated.\n", style="white")
    summary.append(f"\nCombat lasted {view.turn} turns.\n", style="white")
    if log_path:
        summary.append(f"Trajectory saved to {log_path}\n", style="dim")

    return Panel(
        Group(banner, summary), title="MINI-SPIRE", border_style="bright_blue"
    )


def render_end_screen(console: Console, env, outcome, log_path: str | None) -> None:
    """Draw the end screen. Used by the policy viewer, which is not interactive."""
    console.clear()
    console.print(build_end_screen(env, outcome, log_path))


# --- The run's shell (run-tui.md §4.4, step 2) -----------------------------


def _belt_line(belt, potion_slots: int) -> Text:
    out = Text("Potions ")
    for i in range(max(potion_slots, len(belt))):
        name = _core.potion_name(belt[i].id) if i < len(belt) else "empty"
        out.append(f"[{name}]", style="magenta" if i < len(belt) else "dim")
        out.append(" ")
    return out


def build_header(header) -> Text:
    """The top bar on every tab: HP, gold, floor, the boss, the belt and the
    relics with what each icon shows (run_view.h's HeaderView)."""
    top = Text()
    top.append(f"HP {header.hp}/{header.max_hp}", style="bold red")
    top.append(f"   Gold {header.gold}", style="yellow")
    top.append(f"   Floor {header.floor}/{header.final_floor}")
    top.append(f"   Boss: {pretty(header.boss)}", style="bold")
    top.append("\n")
    top.append_text(_belt_line(header.potions, header.potion_slots))
    if len(header.relics) > 0:
        top.append("\nRelics ")
        for i, r in enumerate(header.relics):
            if i:
                top.append(", ")
            label = _core.relic_name(r.id)
            if r.icon > 0:
                label += f" ({r.icon})"
            top.append(label, style="dim" if r.icon < 0 else "white")
    return top


def build_fight_header(env) -> Text:
    """The single fight's top bar: a fight on its own has no floor, gold or
    relics to speak of, so HP and the belt."""
    view = env.fight_view()
    belt = env.belt()
    top = Text("Single fight", style="bold")
    top.append(f"   HP {view.character.hp}/{view.character.max_hp}", style="bold red")
    top.append("\n")
    top.append_text(_belt_line(belt, max(len(belt), 3)))
    return top


#: Each tab's name as the bar shows it, and the letter that opens it
#: (keys.TAB_KEYS).
TAB_LABELS = {"game": "g Game", "map": "m Map", "deck": "d Deck",
              "relics": "r Relics", "piles": "p Piles"}


def build_tabs(tabs: list[str], current: str, changes: list[str] | None = None) -> Text:
    """The tab bar. On its right, what the last step changed (Q17, Q18) in
    place of the switching hint. The app's CSS keeps it to one line, cut
    with "…" where the terminal ends."""
    out = Text()
    for name in tabs:
        label = f" {TAB_LABELS[name]} "
        out.append(label, style="bold black on bright_white" if name == current else "dim")
        out.append(" ")
    if changes:
        out.append("   ")
        out.append_text(build_changes(changes))
    else:
        out.append("   Tab / Shift-Tab to switch", style="dim")
    return out


def _numbered(i: int, label: str, *, enabled: bool, focus: int | None) -> Text:
    mark = FOCUS_MARK if i == focus else " "
    line = Text(f" {mark} ({i}) {label}")
    if not enabled:
        line.stylize("dim strike")
    elif i == focus:
        line.stylize(FOCUS_STYLE)
    return line


def build_menu_panel(menu, *, focus: int | None = None) -> Panel:
    """A run screen without a drawing of its own yet, as a list of its
    buttons (run-tui.md Q7). Greyed buttons cannot be pressed."""
    body: list = [Text(note, style="cyan") for note in menu.notes]
    if body:
        body.append(Text(""))
    for i, button in enumerate(menu.buttons):
        body.append(_numbered(i, button.label, enabled=button.enabled, focus=focus))
    if not menu.buttons:
        body.append(Text("(nothing to choose)", style="dim"))
    return Panel(Group(*body), title=menu.title.upper(), border_style="yellow")


def build_belt(belt, *, focus: int | None = None) -> Panel:
    """The belt opened with b (run-tui.md Q8): pick a potion."""
    body = []
    for i, slot in enumerate(belt):
        usable = slot.discard_action >= 0 or any(a >= 0 for a in slot.drink_actions)
        body.append(_numbered(i, _core.potion_name(slot.id), enabled=usable, focus=focus))
    body.append(Text("\n(esc to close)", style="dim"))
    return Panel(Group(*body), title="POTIONS", border_style="magenta")


#: The drink-or-discard menu's two rows, numbered as every list in the TUI is.
BELT_USE = ("Drink", "Discard")


def build_belt_use(slot, *, focus: int | None = None) -> Panel:
    drinkable = any(a >= 0 for a in slot.drink_actions)
    rows = [(BELT_USE[0], drinkable), (BELT_USE[1], slot.discard_action >= 0)]
    body = [_numbered(i, label, enabled=ok, focus=focus) for i, (label, ok) in enumerate(rows)]
    body.append(Text("\n(esc to go back)", style="dim"))
    return Panel(Group(*body), title=_core.potion_name(slot.id).upper(), border_style="magenta")


def build_run_end(view, *, truncated: bool = False, log_path: str | None = None) -> Panel:
    """The run's end (run-tui.md §5, §9.7): won or not, the floor and HP, the
    boss once the run reached it, the step cap when it stopped the run, and
    where the run was recorded."""
    won = view.outcome == _core.Outcome.Won
    banner = Text(
        "*** THE RUN IS WON ***" if won else "*** THE RUN IS OVER ***",
        style="bold green" if won else "bold red",
        justify="center",
    )
    h = view.header
    body = Text(f"\nFloor {h.floor}, HP {max(h.hp, 0)}/{h.max_hp}\n")
    boss = pretty(h.boss)
    if won:
        body.append(f"Beat {boss}.\n")
    elif h.floor > h.final_floor:
        body.append(f"Reached the boss: {boss}.\n")
    if truncated:
        body.append("The step cap was reached.\n")
    if log_path:
        body.append(f"\nRun saved to {log_path}\n", style="dim")
    return Panel(Group(banner, body), title="MINI-SPIRE", border_style="bright_blue")


# --- The deck and relics tabs (run-tui.md §9.7, Q27-Q28) ---------------------


def _card_line(card) -> str:
    """A card as a list draws it: the name, then its printed cost (Q16 (b))."""
    return f"{_core.card_name(card):<20}{{{cost_str(_printed_cost(card))}}}"


def _marked(i: int, label: str, *, focus: int | None) -> Text:
    """A line of a read-only list: the highlight's mark, and no number, since
    only the main tab acts (§4.4)."""
    line = Text(f" {FOCUS_MARK if i == focus else ' '} {label}")
    if i == focus:
        line.stylize(FOCUS_STYLE)
    return line


def build_deck(view, *, focus: int | None = None) -> tuple[Table | None, Panel]:
    """The deck tab (Q27 (a)): every card in the deck's order, which is the
    order obtained and StS's default deck view, one line each; the
    highlighted card drawn in full for the pinned region, as a grid does
    (Q16 (b)). A bottled card names its bottle. Returns (pinned or None,
    body)."""
    # Each bottle takes its own card type, so the card id says which bottle
    # holds it; the bottled flag says which copy.
    bottles = {r.bottled: r.id for r in view.header.relics if r.bottled is not None}
    body: list = []
    for i, card in enumerate(view.deck):
        label = _card_line(card.card)
        if card.bottled and card.card in bottles:
            label += f"   bottled ({_core.relic_name(bottles[card.card])})"
        body.append(_marked(i, label, focus=focus))
    if not view.deck:
        body.append(Text("(no cards)", style="dim"))
    count = len(view.deck)
    title = f"DECK · {count} CARD{'' if count == 1 else 'S'}"
    panel = Panel(Group(*body), title=title, border_style="grey50")
    if focus is None or not 0 <= focus < count:
        return None, panel
    card = view.deck[focus].card
    pinned = Table.grid()
    pinned.add_row(build_card_box(card, _printed_cost(card)))
    return pinned, panel


#: The relics tab's name column: N'loth's Hungry Face, the longest of the 140
#: names (20), and two spaces.
RELIC_NAME_WIDTH = 22


def build_relics(view) -> Panel:
    """The relics tab (Q28 (a)): every relic held, in the order obtained, with
    what its icon shows as the header draws it, and the card a bottle holds,
    which StS's tooltip names. Descriptions come with #78."""
    body: list = []
    for r in view.header.relics:
        line = Text(f"   {_core.relic_name(r.id):<{RELIC_NAME_WIDTH}}")
        if r.icon > 0:
            line.append(str(r.icon))
        elif r.icon < 0:
            line.append("greyed out")
        if r.bottled is not None:
            line.append(f"holds {_core.card_name(r.bottled)}")
        if r.icon < 0:
            line.stylize("dim")
        body.append(line)
    if not view.header.relics:
        body.append(Text("(no relics)", style="dim"))
    return Panel(Group(*body), title=f"RELICS · {len(view.header.relics)}",
                 border_style="grey50")


# --- The map (run-tui.md §9.3, Q13) -----------------------------------------

#: Each room type's letter, colour and name, keyed by RoomType name so a new
#: room type fails loudly rather than drawing a blank. The letter carries the
#: meaning and the colour repeats it, so the map reads the same without
#: colour.
ROOM_MARKS = {
    "Monster": ("M", "white", "monster"),
    "Elite": ("E", "bold red", "elite"),
    "Unknown": ("?", "cyan", "unknown"),
    "Rest": ("R", "green", "rest site"),
    "Shop": ("$", "yellow", "merchant"),
    "Treasure": ("T", "bright_magenta", "treasure"),
}
PATH_STYLE = "bold bright_cyan"
_EDGE_STYLE = "grey50"
#: Columns between two rooms. Half of it is where a diagonal edge is drawn.
_ROOM_SPACING = 6
#: Where column 0's room letter sits: after the floor number, with room on
#: its left for the highlight's mark and the room's number ("▸ 0M").
_FIRST_ROOM = 7
_MAP_WIDTH = _FIRST_ROOM + _ROOM_SPACING * (_core.MAP_WIDTH - 1) + 2


def _room_col(x: int) -> int:
    return _FIRST_ROOM + _ROOM_SPACING * x


class _Row:
    """One line of the map as cells, so rooms and edges are placed by column
    and the line is styled run by run afterwards."""

    def __init__(self) -> None:
        self.cells = [(" ", "")] * _MAP_WIDTH

    def put(self, col: int, text: str, style: str = "") -> None:
        for i, ch in enumerate(text):
            self.cells[col + i] = (ch, style)

    def text(self) -> Text:
        out = Text()
        for style, run in itertools.groupby(self.cells, key=lambda cell: cell[1]):
            out.append("".join(ch for ch, _ in run), style=style or None)
        out.rstrip()
        return out


def _edge_row(below: list, path_edges: set) -> Text:
    """The edges from the rooms on one floor to the floor above."""
    row = _Row()
    for node in below:
        for nx in node.next_columns:
            col = _room_col(node.x)
            ch, col = {0: ("|", col), 1: ("/", col + _ROOM_SPACING // 2),
                       -1: ("\\", col - _ROOM_SPACING // 2)}[nx - node.x]
            if row.cells[col][0] not in (" ", ch):
                ch = "X"  # two edges crossing; StS's generator never makes one
            on_path = (node.x, node.y, nx) in path_edges
            row.put(col, ch, PATH_STYLE if on_path else _EDGE_STYLE)
    return row.text()


def _map_legend(numbered: bool, marked: bool) -> Text:
    out = Text()
    for letter, style, name in ROOM_MARKS.values():
        out.append(f" {letter} ", style=style)
        out.append(f"  {name}\n")
    out.append("[ ]", style=PATH_STYLE)
    out.append("  you are here\n")
    out.append("( )", style=PATH_STYLE)
    out.append("  the path taken")
    if numbered:
        out.append("\n0M ", style="bold")
        out.append("  a room you can enter,\n     and its key")
    elif marked:
        out.append("\n*M ", style="bold")
        out.append("  a room you can enter")
    return out


def build_map(map_view, *, title: str = "Map", numbered: bool = False,
              focus: int | None = None) -> Panel:
    """The act's map as the game lays it out: the boss at the top, floor 1 at
    the bottom, and the edges between floors (run-tui.md §9.3).

    The rooms that can be entered are `menus.map_choices`, the list the keys
    press. `numbered` (the game tab, choosing) draws each with its number and
    the highlight on `focus`; otherwise (the map tab) they are marked `*`.
    A `?` stays a `?` once entered, as in StS.
    """
    nodes = {(n.x, n.y): n for n in map_view.nodes}
    choices = {(n.x, n.y): i for i, n in enumerate(menus.map_choices(map_view))}
    height = _core.MAP_HEIGHT
    here = (map_view.column, map_view.floor - 1) if 1 <= map_view.floor <= height else None
    at_boss = map_view.floor > height
    path_edges = {
        (n.x, n.y, nx) for n in map_view.nodes if n.visited for nx in n.next_columns
        if (above := nodes.get((nx, n.y + 1))) is not None and above.visited
    }

    boss = _Row()
    label = f"BOSS: {pretty(map_view.boss).upper()}"
    boss.put(_FIRST_ROOM - 3, f"[{label}]" if at_boss else label,
             PATH_STYLE if at_boss else "bold red")
    lines = [boss.text()]
    for y in range(height - 1, -1, -1):
        row = _Row()
        row.put(0, f"{y + 1:>2}", "dim")
        for x in range(_core.MAP_WIDTH):
            node = nodes.get((x, y))
            if node is None:
                continue
            letter, style, _name = ROOM_MARKS[node.room.name]
            col = _room_col(x)
            index = choices.get((x, y))
            if index is not None and numbered:
                if index == focus:
                    row.put(col - 3, f"{FOCUS_MARK} {index}{letter}", FOCUS_STYLE)
                else:
                    row.put(col - 1, str(index), "bold")
                    row.put(col, letter, style)
            elif index is not None:
                row.put(col - 1, "*", "bold")
                row.put(col, letter, style)
            elif (x, y) == here or node.visited:
                row.put(col - 1, "[" if (x, y) == here else "(", PATH_STYLE)
                row.put(col, letter, style)
                row.put(col + 1, "]" if (x, y) == here else ")", PATH_STYLE)
            else:
                row.put(col, letter, style)
        lines.append(row.text())
        if y > 0:
            lines.append(_edge_row([n for n in map_view.nodes if n.y == y - 1], path_edges))

    grid = Table.grid(padding=(0, 4))
    grid.add_column(no_wrap=True)
    grid.add_column(no_wrap=True)
    grid.add_row(Text("\n").join(lines),
                 _map_legend(numbered, marked=bool(choices) and not numbered))
    return Panel(grid, title=title.upper(), border_style="bright_blue")


# --- Rewards and the deck grids (run-tui.md §9.4) ---------------------------


def _printed_cost(card) -> int:
    """A card's cost out of a fight: rewards and the master deck carry no
    fight's cost changes, so it is the printed one (run-env.md §2.3)."""
    return _core.card_data(card).cost


def build_changes(changes: list[str]) -> Text:
    """What the last step changed (Q17), for the tab bar (Q18)."""
    return Text(" · ".join(changes), style="bold cyan")


def build_reward(view, menu, *, focus: int | None = None) -> Panel:
    """The reward screen: the card reward as card boxes, then Singing Bowl's
    row and the potions, numbered as `menu`'s buttons are (menus.build_menu
    lists them in this order)."""
    reward = view.reward
    n_cards = len(reward.cards)
    body: list = [Text(note, style="cyan") for note in menu.notes]
    if n_cards:
        if body:
            body.append(Text(""))
        body.append(Text("Choose a card for your deck", style="bold white"))
        body.append(_card_grid([
            build_card_box(option.card, _printed_cost(option.card), index=i,
                           focused=(i == focus), dim=not menu.buttons[i].enabled)
            for i, option in enumerate(reward.cards)
        ]))
    index = n_cards
    if reward.take_max_hp_action >= 0:
        button = menu.buttons[index]
        body.append(_numbered(index, button.label, enabled=button.enabled, focus=focus))
        index += 1
    if len(reward.potions) > 0:
        body += [Text(""), Text("Potions", style="bold")]
        for button in menu.buttons[index:]:
            body.append(_numbered(index, button.label, enabled=button.enabled, focus=focus))
            index += 1
    if not menu.buttons:
        body.append(Text("(nothing left to take)", style="dim"))
    return Panel(Group(*body), title="REWARDS", border_style="yellow")


def build_grid(view, menu, *, focus: int | None = None) -> tuple[Table | None, Panel]:
    """A choice over the deck (Q16 (b)): one line per card in the body, and
    the highlighted card drawn in full for the pinned region above, beside
    its upgraded form on an Upgrade grid. Returns (pinned or None, body)."""
    grid = view.grid
    body: list = [Text(note, style="cyan") for note in menu.notes]
    body.append(Text(""))
    for i, (button, option) in enumerate(zip(menu.buttons, grid.candidates)):
        body.append(_numbered(i, _card_line(option.card), enabled=button.enabled, focus=focus))
    if len(grid.candidates) == 0:
        body.append(Text("(nothing to choose)", style="dim"))
    panel = Panel(Group(*body), title=menu.title.upper(), border_style="yellow")

    if focus is None or not 0 <= focus < len(grid.candidates):
        return None, panel
    card = grid.candidates[focus].card
    boxes: list = [build_card_box(card, _printed_cost(card))]
    if grid.kind == _core.RunScreenKind.Upgrade:
        upgraded = _core.upgraded_card(card)
        boxes += [Text("\n\n  ->"), build_card_box(upgraded, _printed_cost(upgraded))]
    pinned = Table.grid(padding=(0, 2))
    pinned.add_row(*boxes)
    return pinned, panel


# --- The shop (run-tui.md §9.5, Q21 (a)) ------------------------------------


def _price(price: int, gold: int, *, sale: bool = False) -> Text:
    """A price as StS colours it (ShopScreen): red above the gold held, cyan
    on the sale card, else gold. An item that cannot be bought is greyed too,
    so the colour is never the only sign."""
    if price > gold:
        style = "red"
    else:
        style = "bright_cyan" if sale else "yellow"
    out = Text(f"{price}g", style=style)
    if sale:
        out.append(" sale", style="bright_cyan")
    return out


def _shop_card(card, index: int, gold: int, *, enabled: bool, focus) -> Panel:
    if card.sold:
        return Panel(Text(""), title=Text("Sold", style="dim"),
                     subtitle=Text(f"({index})", style="dim"), subtitle_align="left",
                     width=CARD_BOX_WIDTH, height=CARD_BOX_HEIGHT,
                     border_style=FOCUS_STYLE if index == focus else "grey35")
    note = _price(card.price, gold, sale=card.on_sale)
    note.append(f" · {pretty(card.rarity).lower()}", style="dim")
    return build_card_box(card.card, _printed_cost(card.card), index=index,
                          focused=(index == focus), dim=not enabled, note=note)


def _removal_box(shop, index: int, gold: int, *, enabled: bool, focus) -> Panel:
    if shop.removal_used:
        body = Text("Sold out.", style="dim")
        number = Text(f"({index})", style="dim")
    else:
        dim = not enabled
        body = Text("Remove a card from your deck.", style="dim" if dim else "italic")
        number = Text(f"({index}) ", style="dim" if dim else "bold white")
        number.append_text(_price(shop.removal_price, gold))
    return Panel(body, title=Text("Card removal", style="bold"), subtitle=number,
                 subtitle_align="left", width=CARD_BOX_WIDTH, height=CARD_BOX_HEIGHT,
                 border_style=FOCUS_STYLE if index == focus else "grey50", padding=(0, 1))


#: The widest shelf name, Blessing of the Forge, is 21 characters.
SHELF_NAME_WIDTH = 22


def _shelf_line(index: int, name: str, item, gold: int, *, enabled: bool, focus) -> Text:
    mark = FOCUS_MARK if index == focus else " "
    number = f"({index})"
    if item.sold:
        return Text(f" {mark} {number:>4} sold", style="dim")
    line = Text(f" {mark} {number:>4} {name:<{SHELF_NAME_WIDTH}}")
    if not enabled:
        line.stylize("dim strike")
    elif index == focus:
        line.stylize(FOCUS_STYLE)
    line.append_text(_price(item.price, gold))
    return line


def build_shop(view, menu, *, focus: int | None = None) -> Panel:
    """The shop after StS's layout: the class cards as card boxes, the
    colorless pair beside the card removal, then the relics and potions as
    two lists. Numbered as `menu`'s buttons are (menus.shop_order)."""
    shop, gold = view.shop, view.header.gold
    order = menus.shop_order(shop)
    enabled = [b.enabled for b in menu.buttons]
    body: list = [Text(note, style="cyan") for note in menu.notes]

    boxes = [_shop_card(c, i, gold, enabled=enabled[i], focus=focus)
             for i, c in enumerate(shop.cards)]
    removal = order["removal"]
    removal_box = _removal_box(shop, removal, gold, enabled=enabled[removal], focus=focus)
    # StS's rows: the five class cards on top, the colorless cards below with
    # the card removal on the same row.
    class_cards, colorless = boxes[:5], boxes[5:]
    grid = Table.grid(padding=(0, 1))
    for _ in range(CARD_COLUMNS):
        grid.add_column()
    rows = [class_cards[i:i + CARD_COLUMNS] for i in range(0, len(class_cards), CARD_COLUMNS)]
    rows.append(colorless + [removal_box])
    for row in rows:
        grid.add_row(*row, *[Text("")] * (CARD_COLUMNS - len(row)))
    body.append(grid)

    shelves = []
    for heading, items, first, name in (
            ("Relics", shop.relics, order["relics"], _core.relic_name),
            ("Potions", shop.potions, order["potions"], _core.potion_name)):
        lines = [Text(heading, style="bold")]
        lines += [_shelf_line(first + i, name(item.id), item, gold,
                              enabled=enabled[first + i], focus=focus)
                  for i, item in enumerate(items)]
        shelves.append(Group(*lines))
    table = Table.grid(padding=(0, 4))
    table.add_row(*shelves)
    body += [Text(""), table]
    return Panel(Group(*body), title=menu.title.upper(), border_style="yellow")
