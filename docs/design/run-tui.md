# A terminal interface for a whole run (#76)

**Status: agreed, 2026-12-19.** Rob's shaping answers are in §1, his rulings
on the details in §10.

`minispire-play` plays one fight. This doc makes it play a whole run by hand:
Neow, the map, every room, and the boss. It comes before the README (#72) and
the v2.0.0 tag (Rob, 2026-12-19).

## 1. Ruled so far (Rob, 2026-12-19)

1. `minispire-play` plays a full run. The single fight stays, for testing.
2. The TUI reads named views from C++, as it reads `ChoiceView` today, not
   the run observation.
3. `RunEnv` exposes the run's fight through the accessors `CombatEnv` has, so
   the fight screen is reused.
4. Relics, potions, events and Neow get descriptions of their mechanics in
   our own words, with no flavour text. The card descriptions are checked
   against the mechanics and corrected where wrong.
5. The deck, the relics and their counters, the potion belt, the map, and
   gold and HP can all be viewed.
6. Whole runs are recorded, as fights are.
7. Full-screen views as tabs, like a small web browser. Agreed with four
   details: only the main tab acts; the map is both a tab and the path-choice
   screen; a header on every tab; tab keys that do not clash with the number
   keys and arrows. A minimum terminal size is set (§8).

## 2. What exists

python/minispire/render/ and play.py, 2,403 lines (`wc -l`), in three layers,
kept:
- `keys.key_to_intent`: a key and a mode in, an intent out. Pure, and knows
  nothing about the game.
- `MinispireApp` (app.py): holds the env and the mode (play, choose, piles),
  and owns the two-phase card-then-target selection.
- `screen.build_*`: builds Rich renderables, and knows nothing about input.

The app drives `MinispireEnv`, which wraps `CombatEnv`. From `RunEnv` Python
can read the observation, the mask, `phase`, `floor`, `outcome` and `boss`,
and nothing else named. `card_name`, `card_description` and `enemy_name` are
bound; `relic_name`, `potion_name` and `event_name` exist in C++ and are not.

The fight screen reads the observation with offsets of its own
(screen.py: `CHAR_HP = 0`, `ENEMY_OFF_IS_ALIVE = 0`, `_INTENT = 3 + ...`).
CLAUDE.md forbids offset arithmetic outside the encoder. §10 Q4 asks what to
do about it.

## 3. The rule for every screen

The TUI shows what the game shows a human, and only that: observation-space.md
§1's rule, applied to the TUI. `RunState` holds things no screen shows: the
room odds (`monster_chance`, `shop_chance`, `treasure_chance`), the card
rarity factor, the event lists and every RNG stream. The views do not carry
them.

And every action the run can take is reachable from the TUI, and nothing
else is. §4.2's test checks both.

## 4. Architecture

### 4.1 Views, in C++

A new `run_view.h`/`.cc` builds named views from a `RunState`, and the
bindings expose them read-only, as `ChoiceView` is.

- **The header**, on every tab: HP and Max HP, gold, floor, the boss, the
  potion belt and its slots, and the relics with what each icon shows
  (`relic_icon`: its counter, or greyed out).
- **One view per screen**: Neow, the map, the reward screen, the shop, the
  rest site, the event, the chest, a deck grid, and the run's end (§5).
- **Every element a human can press carries its action index**, built in C++
  with `encode_action`. Python never computes an offset, which is the rule
  `ChoiceView` and `play_action` already follow.
- **Which screen is on top** comes from the run loop's own `top_screen`
  (combat, a deck grid, a reward, the room, or over), so the TUI and the mask
  cannot disagree about it.

### 4.2 The coverage test

For random play over many seeds: the actions carried by the screen on top,
plus the potion belt's, equal the mask's legal actions exactly. A legal action
no view carries is a decision the TUI cannot make. A view action the mask
refuses is a button that does nothing. The assertion holds for every draw,
so the seed loop is allowed (CLAUDE.md, rule 3).

### 4.3 The run's fight

`CombatEnv`'s accessors (`choice_view`, `state_piles`, `play_action`,
`choice_action`, `enemy_kinds`, `enemy_max_hps`, `effective_cost`, ...) are
methods over its own `CombatState`. In a run the fight is `run.combat`. §10 Q2
asks how `RunEnv` gets the same accessors. Either way, the fight screen is
handed something with `CombatEnv`'s interface and does not know which env it
is in.

The run observation's first 8,773 floats are the combat observation
(run_obs.h), so the fight screen's observation reads work unchanged in a run.

### 4.4 The app: a header, tabs, and one tab that acts

- **The header** is always drawn, above the tab bar.
- **The main tab** shows the screen on top: the fight, a reward, the shop,
  the map when a path is being chosen, and so on. It is the only tab whose
  keys take actions.
- **The inspect tabs** are full-screen and read-only: the map, the deck, the
  relics, and, in a fight, the draw, discard and exhaust piles (today's
  piles mode).
- **Keys** (§10 Q3): the number keys and arrows keep their meaning on the main
  tab. Tabs switch with Tab and Shift-Tab, and each has a letter: `m` map, `d`
  deck, `r` relics, `p` piles, `g` back to the game. Tab and Shift-Tab no
  longer move the highlight; the arrows do (Rob, 2026-12-19, §11). A half-made selection
  (a card waiting for its target) is kept while another tab is open, since
  looking changes nothing.
- keys.py stays pure: it gains the tab intents and still knows nothing about
  the game.

Textual 8.2.8 is installed, and has `TabbedContent` and `ContentSwitcher`.

## 5. The screens

For each, the source of what the screen does is the design doc named, and the
action space (run-env.md §2) is the list of its buttons.

- **Neow** (neow.md): the four blessings, each with its drawback.
- **The map** (v2-spec, map.h): 15 floors by 7 columns, each node's room
  type, the edges, the path taken, where the player is, and the boss at the
  top. On the main tab while a path is chosen, the next nodes are selectable.
  On the map tab, they are only marked.
- **The fight**: today's screen, plus the potion belt (#6 step 7: drink,
  discard, and a target when the potion needs one) and the end of the fight.
  Today every outcome but Won renders as a loss, so Smoke Bomb's escape needs
  its own result.
- **The reward screen** (run-env.md): the card reward with its skip, Singing
  Bowl's Max HP, the potion rewards, and the other queued card rewards.
- **The shop** (relic-effects.md §6.33): cards with price, rarity and the sale
  tag, relics, potions, card removal with its price, and the sold items marked.
- **The rest site**: Rest, Smith, and the relic options (Lift, Toke, Dig),
  each greyed out when it cannot be taken.
- **Events** (events.md): the event's name, its description and options in
  our own words (§6), with the amounts fixed on entry (`EventState`), and the
  options it greys out.
- **The chest** (treasure-room.md): its size, and under Cursed Key the choice
  to open it or leave it closed.
- **Deck grids**: the 9 kinds the run observation names (`RunScreenKind`):
  card reward, Bottle, Remove, Transform, Astrolabe's transform-and-upgrade,
  Upgrade, Offer, Store, Duplicate. Each shows its candidates, the picks
  staged, the picks left, and a cancel for the three services (the shop's
  removal, Smith, Toke).
- **The run's end**: won or lost, the floor reached, and the log's path.

## 6. Text

Descriptions of the mechanics in our own words, sourced as the mechanics are
(decompiled StS, cross-checked against wiki.gg), with no flavour text:
140 relics, 33 potions, 25 events and their options (56 option ids), and 19
Neow blessings and their drawbacks. Stored as the cards' are, in `.inc`
files, and bound to Python.

The card descriptions are checked against the mechanics and corrected where
wrong. There are 236 of them, one per card (src/card_descriptions.inc,
counted by distinct `CardId::`; card.h's comment still says 154). card.h says
they are "verbatim from slaythespire.wiki.gg", which is the game's card text.
§10 Q6 asks what that means under ruling 4.

It is its own step (§9), so the screens do not wait for it: until a
description exists, a screen shows the name.

## 7. Recording

playlog.py records a fight as JSON lines: every state seen and every action
taken. A run records the same way, one file per run, with each step's screen
and action. Human runs are the only expert trajectories the project has.

## 8. Terminal size

The map is the tallest screen: 15 floors, plus the header and the tab bar.
Below the minimum size, the app says what size it needs instead of drawing a
broken screen. The minimum is measured in step 2 (§9) from the drawn screens,
not guessed here. It is 100x38 (Q19, 2026-12-21): a run's tallest opening
fight, with the run's 3-line header. It was 37 when measured on single
fights, whose header is 2 lines.

## 9. Build order

Each step is one commit, tested on built states, never on a random draw.

1. **Views and the run's fight** (C++ and bindings, no TUI): run_view.h, the
   header and every screen's view, the fight accessors for `RunEnv`, and
   §4.2's coverage test.
2. **The app shell**: the header, the tabs, the main tab's dispatch on the
   screen on top, `minispire-play` running a run (the single fight behind a
   flag), the fight screen inside a run, the potion belt (#6 step 7) and the
   fight's end including escape. The minimum terminal size.
3. **Neow and the map**: the map as main tab and as inspect tab.
4. **Rewards and the deck grids.**
5. **The shop, the rest site and the chest.**
6. **Events.**
7. **The deck and relics tabs, run recording, and the run's end screen.**

The text (§6) is a separate task, done alongside, and screens pick up each
description as it lands.

### 9.1 Step 2's questions (ruled by Rob, 2026-12-19: Q7–Q9 each as proposed)

- **Q7. A run before its screens exist.** After step 2 a run opens on Neow,
  whose screen is step 3's. Proposed: a plain fallback screen that lists the
  screen on top's buttons by name (from its view), numbered, greyed where
  their action is -1. A run can then be played end to end from step 2, and
  each later step replaces one fallback with the real screen. The coverage
  rule (§4.2) means the fallback can always reach every legal action.
- **Q8. The potion belt's keys.** StS: click a potion, then Drink or Discard
  in a small menu, then a target if it needs one. Proposed, on the main tab,
  in and out of a fight: `b` opens the belt; a digit picks a potion; a small
  menu offers `1` drink and `2` discard, greyed when the action is -1; a
  potion that needs a target asks for one as a card does; Escape backs out
  one level. Letters are taken by the tabs and `q`, so the menu uses digits.
- **Q9. One key for each screen's way out.** The choice screen's "(s) skip"
  has no handler today (§11). Proposed: `s` takes the screen's way out,
  whichever it has: skip or done on a fight's choice, skip on a card reward,
  proceed past potions, leave the shop, a campfire with nothing usable, or a
  closed chest, and cancel a service grid. Shown on the footer only when the
  action is legal.

## 10. Rulings

Ruled by Rob, 2026-12-19: Q1–Q6 each as recommended.


- **Q1. One view per screen, or one generic menu view?** **One struct per screen.** A generic view (a list
  of labelled options, each with an action) is less code. But the screens
  differ in shape: the map is a graph, the shop has three shelves and a
  service, a deck grid stages picks. I recommend one struct per screen, built
  from a shared "option with its action" element.
- **Q2. How `RunEnv` gets `CombatEnv`'s accessors.** **(a), free functions.**
  - (a) Move them to free functions over a `CombatState`, called by both envs
    (recommended). One implementation, and the fight screen is handed either
    env.
  - (b) `RunEnv` returns a small object wrapping `run.combat` with
    `CombatEnv`'s method names. No change to `CombatEnv`, but a second
    spelling of each accessor.
- **Q3. The keys** **Yes.**: Tab and Shift-Tab to cycle, and `m`, `d`, `r`, `p`, `g` to
  jump (§4.4)?
- **Q4. The fight screen's own observation offsets** (§2). **(a), in step 2.** (a) Move the fight
  screen onto views in step 2, while it is being reworked anyway. (b) Leave
  it, and log it for the audit (#77). It works and is tested today, but a
  layout change can break it silently, which is the bug class CLAUDE.md's
  rule exists for. I recommend (a), for the reads step 2 touches.
- **Q5. The build order** in §9, and the text (§6) as its own task? **Yes** (#78).
- **Q6. Where ruling 4's line falls.** **(a).** The 236 card descriptions are the
  game's card text, verbatim. Card rules text is functional ("Deal 6 damage.
  Apply 2 Vulnerable."), and our own wording of it would mostly come out the
  same. Event text is different: each event opens with a passage of narrative,
  which is creative writing.
  - (a) Functional rules text (cards, relic and potion effects, what an
    option does) may follow the game's phrasing. Narrative and flavour text
    are never copied: an event shows its name and what each option does.
    I recommend (a).
  - (b) Everything in our own words, the 236 cards rewritten too.

## 11. As built

### Step 1 (2026-12-19): the views and the run's fight

- combat_view.h/.cc: `StatePiles`, `ChoiceView` and the fight accessors
  (`state_piles`, `choice_view`, `enemy_max_hps`, `enemy_kinds`,
  `play_action`, `choice_action`, and the in-fight relic-icon context) as free
  functions over a `CombatState` (Q2). `CombatEnv`'s methods call them.
- run_view.h/.cc: `run_view(run)` builds the header, the map, the deck, and
  the view of the screen on top. A button's action is set exactly when the
  run's mask says it is legal, and is -1 otherwise, so a greyed-out button
  and an illegal action cannot disagree. Shown but greyed out: sold or
  unaffordable shop items, a used removal, campfire options (Coffee Dripper's
  Rest, Fusion Hammer's Smith; CampfireUI.initializeButtons, read in the
  decompiled source), and event options the event does not offer now.
- Shared with the mask and the observation rather than copied: `run_screen`
  (was run_loop.cc's `top_screen`), `cheapest_shop_card` and
  `cheapest_shop_potion` (R4's choice of slot), `grid_kind`, and the
  out-of-fight relic-icon context.
- `RunEnv::view()`, and `RunEnv`'s fight accessors over `run.combat`. Each
  throws (RuntimeError in Python) when the run is not in a fight, since
  `run.combat` then holds the last fight.
- Bindings: the views, `relic_name`, `potion_name`, `event_name`, and 14 new
  enums generated from their C++ definitions by a script (session 68fe42ba
  scratch t76/gen_enums.py), 317 values.

Tests: tests/test_run_view.cc (18) and python/tests/test_run_view.py (9).
The coverage test plays 20 runs with HP raised to 999, and checks §4.2 in
every state. Measured separately, those runs reach shops, rest sites, 15 of
the 25 events, 4 grid kinds, a chest, fight choices, and floor 16; the test
asserts none of that, since which screens a seed reaches is a fact about the
draw. C++ 1905/1905 (1887 before), pytest 229/229 (220 before). Twelve C++
mutations of the views and two of the bindings, all caught.

Found while building, for step 2:
- **The choice screen's "(s) skip" does nothing.** screen.py prints it for an
  optional choice, and keys.py has no intent for it (read in full: its
  `Intent` union has no decline), so an optional choice cannot be skipped and
  a multi-pick cannot be finished early in today's TUI. Step 2 adds the
  decline.
- **Tab and Shift-Tab already move the highlight** (keys.py `_FORWARD`,
  `_BACK`), which Q3's tab keys clashed with. Rob, 2026-12-19, option (a):
  Tab and Shift-Tab switch tabs, and only the arrows move the highlight.
  (b), Tab for the highlight and `[`/`]` to cycle tabs, was not taken.
  Step 2 removes Tab from keys.py's movement keys.
- **Gold and relic rewards are taken on the engine's side**, with no action,
  so the reward view has no row for them. A human sees "15 Gold" on the
  reward screen. Showing what was taken needs the engine to record it; a
  question for step 4.

### Step 2, first half (2026-12-19): the fight board by name

Building step 2 found the fight board's own observation offsets had drifted
(Q4). screen.py read the player's statuses from float 5, but the player block
has 9 base floats since the counters and gold were added. So floats 5–8 (two
counters, the cards-played count, gold) showed as Vulnerable, Weak, Frail and
Entangle, and the last four statuses were never drawn. Reproduced: one Strike
against a Jaw Worm drew the Ironclad with "Frail(1)". The intent display also
dropped the hit count, so 5x4 read as 5.

- combat_view.h: `fight_view(state)`: the character, each enemy with its
  statuses and intent, and the turn, by name. `enemy_intent()` is the intent
  logic lifted out of `write_obs`, which now writes its eight floats from it,
  so the screen and the observation share one implementation. The three
  status order tables moved here from combat_env.cc for the same reason.
- combat_view.h: `belt_view(potions, mask)`: each potion's discard and drink
  actions, from the env's own mask. `CombatEnv::belt()` and the run's header
  both call it.
- `CombatEnv::fight_view()`, `CombatEnv::belt()`, `RunEnv::fight_view()`,
  bound with the view structs.
- screen.py: the board, the end screen and `living_enemy_slots` read the
  fight view. Every observation offset in it is gone (`CHAR_*`, `ENEMY_*`,
  `TURN_NUMBER`, the status slices). The intent shows "5x4". The end screen
  shows Smoke Bomb's escape as an escape, not a loss.

Tests: tests/test_fight_view.cc (5): the view equals the observation, field
by field, over 45 random fights across the three pools; a played card is not
a debuff; an enemy's statuses and intent; a dead enemy keeps its slot; the
belt's targets. Python: a played card is not Frail, a run's gold is not
Entangle, the turn on screen is the engine's, the hit count, and the escape.
C++ 1910/1910, pytest 232/232. Six C++ mutations and four Python, all
caught; the escape mutation only after its test was added.

### Step 2, second half (2026-12-19): the app shell

- `minispire-play` plays a run; `--fight` plays one fight, and `--pool` and
  `--deck` without it are refused, since a run has its own encounters.
- The screen: a header (HP, gold, floor, boss, the belt, relics with their
  icons; a single fight shows HP and the belt) and a tab bar on every tab.
  The game tab is the only one that acts. In a run it shows the fight screen
  in a fight, the end of the run once it is over, and otherwise the screen on
  top as a numbered menu built from its view (Q7, render/menus.py), greyed
  where the action is -1. The map, deck and relics tabs say which step draws
  them; the piles tab is today's pile view, in a fight only.
- Keys (keys.py, still pure): Tab and Shift-Tab switch tabs and no longer
  move the highlight; `g`, `m`, `d`, `r`, `p` jump to a tab, and a tab's
  letter on that tab goes back to the game, as `p` always toggled the piles;
  `s` takes the screen's way out (Q9), shown on the footer only when there
  is one; `b` opens the belt (Q8). A read-only tab ignores `s`, `b` and the
  digits.
- The belt (Q8): pick a potion, then `0` Drink or `1` Discard, then a target
  when it can go at more than one enemy; Escape backs out one level. The menu
  numbers from 0, as every list in the TUI does; the ruling's "1 drink, 2
  discard" was written before that was checked.
- `RunFight` gives the fight screen `RunEnv`'s fight through `MinispireEnv`'s
  interface, so the fight screen is unchanged inside a run.
- Minimum terminal size (§8): 100 columns by 37 rows, measured. Rows: the
  tallest opening fight over 40 seeds of each pool, a 5-card hand, took 37
  at every width from 70 to 120. Columns: at 100 a three-enemy board draws
  its HP bars in full; at 80 they are cut short, though the numbers still
  show. Below it the app says what size it needs. The screens are still
  drawn underneath, because the hand's option map is built while drawing and
  keys index it.
- Run recording waits for step 7, as §9 has it: a run is not logged yet.
- The two fight fixtures take a `potions` list, for the belt's tests.

Found while building:
- **The app hung in tests.** Textual sends a resize before `on_mount` resets
  the env, and the board drawn then read a fight that had not started.
  `Character` (combat_state.h) has no initialisers for HP, Max HP, energy or
  energy per turn, so an unreset fight's energy was whatever was in memory,
  and `_energy_pips` looped over it. The app now draws nothing before it is
  mounted. The missing initialisers are an engine fault, logged for the
  audit (#77), not fixed in a TUI commit.
- **A screen can be taller than any minimum.** The hand grid is 3 cards wide,
  so a 10-card hand needs about 14 rows more than a 5-card one, and a deck
  grid over a 40-card deck is about 40 lines in the fallback menu. Nothing
  scrolls, so the lower part, End Turn included, would be cut off. §8
  assumed every screen fits. Put to Rob as Q10.

Tests: python/tests/test_menus.py (7): each screen's menu and way out, on
views built in the test, and the coverage rule through the layers the player
uses (menus, `s`, the belt, the fight's hand, choice and End Turn) over 12
random runs. python/tests/test_app_run.py (10): a run opens on Neow's menu
with the header and tabs, a digit presses a button, the tabs cycle and a
read-only tab does not act, the first fight draws the fight screen and the
piles tab, the belt drinks without and with a target and discards, Escape
backs out one level, `s` declines an optional choice and does nothing where
there is no way out, and a small terminal keeps its state current. Three CLI
tests in test_play.py. test_keys.py follows the new keys. pytest 273/273,
C++ 1910/1910. Thirteen mutations of menus.py and app.py, all caught.

### Scrolling (2026-12-21): Q10-Q12

- The screen is the header, the tab bar, a middle part and the footer. In
  the middle the fight board's region is pinned on top (in a fight and on
  the piles tab) and capped at half the middle, and the body under it
  scrolls. Every other screen (a menu, the run's end, a placeholder tab) is
  drawn in the body with the board's region hidden, so a menu moved there
  from the board's widget.
- After every redraw the body scrolls by the least amount that shows the
  highlight (`screen.focus_rows`, §9.2). A step or a tab change first sends
  the body back to its top.
- Keys: Page Up and Page Down scroll a page in every mode. Up and down
  scroll a line where there is nothing to highlight, and the read-only
  footer says which keys scroll.
- The regions take no focus and bind no keys. A plain `VerticalScroll` is
  focused on mount and brings Textual's bindings; the app still received
  the keys keys.py maps, but End and Home scrolled whichever region had
  focus. A test pins that no widget holds focus.
- Checked at 100x37: every opening fight over 40 seeds of each pool fits
  with nothing to scroll, and the board never reached its cap.

Tests: python/tests/test_scroll.py (13): `focus_rows` on a styled line, a
greyed row by its mark, nothing highlighted, a card box's full height, and
every list the keys index (the hand and End Turn, the piles, the belt, drink
or discard, a choice); in the app, an opening hand in a 28-row terminal (the
minimum lowered for the test) where each option in turn is on screen and
drawn on the line `focus_rows` found, the board's region unmoved under Page
Down, Page Down leaving the highlight and the next move returning to it, the
target prompt, a new tab at its top, no focus and End unbound, a menu in the
body, and the arrows scrolling a tab with nothing to highlight.
test_keys.py: 3 parametrized tests, 12 cases. pytest 298/298. Thirteen mutations of app.py, keys.py
and screen.py, all caught; the one first missed (a focusable region) led to
the focus test.

### Step 3 (2026-12-21): Neow and the map (§9.3, Q13–Q15)

- **Neow's numbers (Q14).** `NeowOptionView` gained `bonus_amount` (the
  Max HP gained: `neow_hp_bonus`, twice it for the large bonus) and
  `drawback_amount` (the Max HP lost, `neow_hp_bonus`, or the damage,
  `neow_damage(hp)`), 0 where the button has no number. run_view.cc works
  them out as `choose_neow_blessing` does, and a test checks each against
  what choosing the blessing does. The engine is unchanged.
- **Neow's text (Q15).** 23 rows in `src/neow_bonus_descriptions.inc` and
  `src/neow_drawback_descriptions.inc`, keyed by id, looked up by
  `neow_bonus_description` and `neow_drawback_description` (neow.h) and
  bound under the same names. `{}` marks where the view's number goes, and
  Python fills it (`menus.neow_label`). The wording follows the wiki's
  quotes of the buttons except: "Gain 100 Gold." for its "Receive 100
  Gold.", so both gold bonuses read alike; "Gain {} Max HP." for "Max HP
  +8", to read as the loss does; and "will have 1 HP" for "will have one
  health". Neow's screen stays a menu panel, its labels now the button
  text: "Lose 8 Max HP. Gain 250 Gold."
- **The map (Q13)**, `screen.build_map`. As §9.3 drew it, plus: two edges
  in one cell would draw as `X` (StS's generator never makes one); at the
  boss the boss line is bracketed as where the player stands; the main
  tab's legend explains `0M` as a room and its key, the map tab's `*M`.
  `_core.MAP_HEIGHT` and `MAP_WIDTH` are bound for it. The numbers come from
  `menus.map_choices`, the same list `build_menu` makes the buttons from,
  so the drawing cannot number a room differently from the key that enters
  it. The map menu's title became "Choose the room on floor N", which is
  the map panel's title.
- **The app.** The game tab draws the map while a room is chosen and keeps
  the menu's buttons for the keys; the map tab draws it read-only. The map
  is 32 lines on every seed and fits the minimum terminal unscrolled.

Tests: C++ 3 new (1913 in all): every bonus and drawback has text; the
view's numbers equal what choosing changes, on a state at 57/93 HP so a
number read from the wrong one differs; and the text has `{}` exactly where
the view has a number. Python 15 new (313 in all): test_map.py (13) on
built maps (every room type has a distinct letter, the drawn numbers are
the buttons, the highlight drawn and found, the map tab marked and
unhighlighted, the path and where the player stands, each edge, the path's
edges coloured, a crossing, the boss, one height for any map) and in the
app (the map on the game tab fits and a digit enters its room, the arrows
move the highlight, the map tab does not act); test_menus.py's Neow test
now checks the button text with numbers, every bonus and drawback pair
formats with nothing unfilled, and a real Neow screen has its numbers.
Mutations: 18 Python (menus.py, screen.py, app.py) and 9 C++ (run_view.cc,
neow.cc, the two .inc files), all caught.

### 9.2 Q10: screens taller than the terminal (ruled (a) by Rob, 2026-12-21)

- (a) The board and panel scroll between a fixed header, tab bar and footer,
  and moving the highlight scrolls it into view. One mechanism for every
  long screen: a big hand, a long choice, a deck grid.
- (b) Compact drawings for the long cases: a big hand as one line per card,
  a long grid in columns.
- (c) A minimum size that fits the worst case: about 51 rows for a 10-card
  hand (37 measured for 5 cards, plus two rows of 7-line card boxes; worked
  out, not measured), more for a deck grid over a large deck.

#### What the measurements say about (a)

Measured 2026-12-21 at 100 columns. The header, tab bar and footer take 4
rows. The fight board took 11 to 14 rows in every opening fight (40 seeds of
each pool) and 10 to 14 in all 2,250 fight states of 60 random runs. A
5-card hand's panel is 19 rows and a 7-card hand's 26, so a 7-card hand
already overflows 37 rows (it happened 18 times in those runs). Random runs
die in Act 1 and seldom gain powers, so a board with five enemies or a long
list of powers is not covered by these numbers.

With one scroll region, as (a) is written, highlighting a card in a hand's
lower rows scrolls the top of the board off, so the enemies' intents are
hidden while the card is picked. That is the question below.

#### Q11: what stays on screen in a fight (ruled (a) by Rob, 2026-12-21)

- (a) The fight board is pinned under the tab bar, and only the list below
  it scrolls: the hand, a choice, the belt, the target prompt, the piles. On
  every other screen everything between the tab bar and the footer scrolls,
  so a menu moves from the board's widget into the scroll region. At 37 rows
  the list keeps 19 to 23 rows, two rows of cards. The board is capped at
  half the space between the tab bar and the footer and scrolls on its own
  past that, a case not seen in the measurements. Recommended.
- (b) One region, as (a) is written: simpler, and the board scrolls away
  under a long hand.

#### Q12: scrolling without moving the highlight (ruled yes by Rob, 2026-12-21)

Page Up and Page Down scroll the region a page, and the mouse wheel scrolls
it (Textual gives that for free). The next highlight move scrolls back to
the highlight. Without them, a read-only tab with no highlight (the map and
relics, steps 3 and 7) could not be scrolled at all. Recommended.

Rob added the arrows (2026-12-21). An arrow cannot both move a highlight and
scroll, so: where the tab has nothing to highlight, up and down scroll a line;
everywhere else they move the highlight, which the view follows.

#### How the highlight is kept in view

Every list draws its highlight with `FOCUS_MARK` or in `FOCUS_STYLE`
(screen.py): a card box by its border's style, a row by its mark, since a
greyed row keeps the mark and not the style. After each redraw the app
renders the region's content at its width, finds the first and last lines
that carry either, and scrolls by the least amount that shows them. The builders keep their return types, and a list that drew its
highlight another way would fail the test that the highlight is visible.
Tests: an opening hand (always 5 cards) at a height below the minimum, set
by the test, so the hand overflows. That needs no particular draw.

### 9.3 Step 3: Neow and the map (2026-12-21; Q13–Q15 ruled (a) by Rob, 2026-12-21)

#### The map

The map is drawn as the game lays it out: floor 15 at the top under the
boss, floor 1 at the bottom, 7 columns, and the edges between floors as
`/`, `|` and `\`. StS's map generation never crosses two edges, so each
edge character has a cell of its own. Drawn from seed 3's real map at floor
3, on the main tab while the next room is chosen (a prototype, not the
final colours):

```
     BOSS: THE GUARDIAN                              M  monster
15     R           R     R     R                     E  elite
       |        /           \  |                     ?  unknown
14     M     ?                 M                     R  rest site
          \  |              /  |  \                  $  merchant
13           M           $     M     ?               T  treasure
   ...                                               [ ] you are here
 5     M           $     M                 ?         ( ) the path taken
       |        /     \  |              /
 4  ▸ 0M     M           M           ?
       |     |           |  \     /
 3    [M]    ?           ?     ?
       |  /           /     /     \
 2    (M)          M     ?           M
       |           |  /           /
 1    (M)          M           M
```

- Rooms are letters, each in its type's colour (the elite red, the rest site
  green, and so on), so the meaning never rests on colour alone.
- The path taken is in brackets with its edges coloured; where the player
  stands is `[ ]`. A `?` stays `?` after it is entered: the game sets the
  rolled room's map symbol back to `"?"` (AbstractDungeon.nextRoomTransition),
  and the view keeps the map's room type.
- **Main tab, choosing:** the rooms that can be entered are numbered in
  column order, the highlight sits on one, and the arrows, the digits and
  Enter work as on every list. The numbers and their order are
  `menus.build_menu`'s, which stays the option list, so the coverage test is
  unchanged. A Wing Boots room not joined by an edge is numbered the same.
- **Map tab:** the same drawing with the enterable rooms marked `*` and not
  numbered (§5), and no highlight, so the arrows scroll it (Q12).
- **Size:** the boss line, 15 floors and the 14 edge rows take 30 lines,
  32 with the panel's border; the middle has 33 rows at 100x37. About 50
  columns wide, so the legend sits to the right.

#### Neow

One panel with the four blessings in slot order, each as its drawback (when
it has one) and then its bonus, as the game's button reads: "Lose 8 Max HP.
Obtain 250 Gold." Four of the numbers on the buttons depend on HP
(NeowReward.java): the Max HP gained (10% of Max HP, twice that for the
large bonus), the Max HP lost (the same 10%), and the damage taken
(`hp / 10 * 3`). The gold is a fixed 100 or 250.

#### Q13: the map drawing (ruled (a) by Rob, 2026-12-21)

- (a) As above: letters in their colours, a legend, `( )` for the path
  taken, `[ ]` for where the player stands, numbers on the main tab, `*` on
  the map tab. Recommended: every terminal draws a letter one column wide,
  and `--ascii` needs letters anyway.
- (b) Unicode or emoji icons, nearer the game's pictures. Emoji are two
  columns wide in some terminals and one in others, which breaks the edge
  alignment.

#### Q14: Neow's numbers (ruled (a) by Rob, 2026-12-21)

`NeowOptionView` carries the bonus and drawback ids and no amounts. The
numbers depend on HP and Max HP, so working them out in Python would put
game logic in the TUI.
- (a) Add `bonus_amount` and `drawback_amount` to `NeowOptionView`, filled
  from `neow_hp_bonus` and `neow_damage`, the functions the engine applies.
  Recommended.
- (b) Show no numbers until later.

#### Q15: Neow's text now or with #78 (ruled (a) by Rob, 2026-12-21)

The Neow screen is nothing but its text: 19 bonuses and 4 drawbacks.
- (a) Write those 23 lines in step 3, phrased after the game's functional
  button text (Q6(a)) and sourced from the wiki with NeowReward.java's
  numbers. This moves Neow's part of #78 forward. Recommended.
- (b) Show the names ("Two Fifty Gold (cost: Curse)") until #78 lands.

### 9.4 Step 4: rewards and the deck grids (2026-12-21; Q16 and Q17 ruled (b) by Rob, 2026-12-21)

Both screens keep `menus.build_menu`'s buttons as the option list, as the
map does, so the coverage test is unchanged and the drawing only reads it.

#### The reward screen

`RewardView`: the card reward, Singing Bowl's Max HP, the potions waiting,
how many card rewards follow this one (Prayer Wheel, Orrery), and the way
out. It is on top after a fight, and over Neow, an event, a campfire (Dream
Catcher) or a shop (Orrery); the drawing is the same everywhere. Drawn from
the real card boxes (a prototype):

```
╭──────────────────────────────── REWARDS ─────────────────────────────────╮
│ Choose a card for your deck        1 more card reward after this one     │
│                                                                          │
│ ╭─── (0) Anger  {0} ───╮ ╭─── (1) Clash  {0} ───╮ ╭─ (2) Uppercut  {2} ──╮ │
│ │ Deal 6 damage. Add a │ │ Can only be played   │ │ Deal 13 damage.      │ │
│ │ copy of this card    │ │ if every card in     │ │ Apply 1 Weak. Apply  │ │
│ │ into your discard    │ │ your hand is an      │ │ 1 Vulnerable.        │ │
│ │ pile.                │ │ Attack. Deal 14      │ │                      │ │
│ │                      │ │ damage.              │ │                      │ │
│ ╰──────────────────────╯ ╰──────────────────────╯ ╰──────────────────────╯ │
│    (3) Singing Bowl: gain 2 Max HP instead                               │
│                                                                          │
│ Potions                                                                  │
│    (4) Fire Potion                                                       │
│    (5) Block Potion                                                      │
│ Potion belt full: discard one (b) to take a potion                       │
╰──────────────────────────────────────────────────────────────────────────╯
```

- The cards are card boxes, as on the fight's choice screen: name, cost and
  text. Then numbered rows: Singing Bowl's option, with its 2 bound from
  `kSingingBowlMaxHp` rather than written into the TUI, and the potions by
  name (their text comes with #78).
- A greyed potion says why. Today's note says the belt is full whenever any
  potion is greyed, which is wrong under Sozu, where the view greys every
  potion too (run_view.h). The note is chosen from the header: a full belt
  (potions held equal to the slots) or Sozu held.
- `s` skips the cards, or with only potions left proceeds (Q9, unchanged).
  The arrows move one option at a time: the screen holds at most 4 cards
  (Question Card), Singing Bowl's row and the potions.
- Height: a card row is 7 lines, and the screen above is 17 with its
  border (counted from the prototype), so it fits the 33-row middle with
  room for a second row of cards.

#### The deck grids

`GridView`: the kind (Bottle, Remove, Transform, Astrolabe's transform and
upgrade, Upgrade, Offer, Store, Duplicate), what opened it (a relic, an
event, Neow, or a service: the shop's removal, Smith, Toke), the picks, the
picks staged, the candidates, and a cancel for the services.

- **Title:** the kind as a verb and the source: "Upgrade a card · Smith",
  "Remove 2 cards · Neow", "Bottle a card · Bottled Flame".
- **Prompt:** "Choose 2 cards", then the picks staged so far ("Selected:
  Strike", the fight's choice screen's word). A staged copy drops out of the candidates, and another copy of
  the same card stays listed while the deck has one (`choice_can_take`).
- **One entry per card id.** The candidates are distinct ids, as the action
  space addresses copies (v2-spec §6.5): five Strikes are one entry.
- **The upgrade preview.** On an Upgrade grid (Smith, Neow's upgrade, an
  event's), the highlighted card and its upgraded form (`upgraded_card`) are
  drawn side by side, pinned above the grid in the region the fight board
  uses (Q11). StS shows the same pair after the card is clicked, on a
  confirm screen (GridCardSelectScreen: `forUpgrade` sets
  `upgradePreviewCard` to an upgraded copy). Our pick resolves when it is
  made, with no confirm, so the TUI shows the pair before the pick instead.
  Astrolabe's grid has no preview: what each card becomes is random.
- `s` cancels a service's grid (Q9, unchanged).

#### What a step gained: the gold and relics a reward gave

Step 1 found that the engine takes gold and relic rewards with no action
(v2-spec §6.4: "the engine awards it — no decision, no action"), so the
reward view has no row for them. A chest does the same, and goes straight
to the map (`open_chest`). In StS each is a row on the reward screen that
is clicked to take: "17 Gold", with Golden Idol's bonus in brackets, and
the relic's name (RewardItem.java). Without a row, a player learns what an
elite dropped only by reading the header.

#### Q16: how a deck grid is drawn (ruled (b) by Rob, 2026-12-21)

The starting deck is 3 distinct cards, and each card taken adds at most one
more. Act 1 has 15 floors before the boss, and a floor's rewards give at
most one card (two with Prayer Wheel), plus Neow's. So a player who takes a
card on most floors has 10 to 20 distinct cards near the boss. The middle
is 33 rows at 100x37, and 26 under an upgrade preview.

- (a) Card boxes three across, as the fight's choice screen draws them.
  Every card's text is on screen at once. 7 lines per row of 3, so up to
  12 cards fit (9 under the preview); a longer deck scrolls, with the view
  following the highlight.
- (b) One line per card (name and cost), with the highlighted card drawn
  in full in the pinned region above, beside its upgrade on an Upgrade
  grid. Only that card's text shows at a time. 29 cards fit (22 under the
  preview), so no Act 1 deck scrolls. Recommended: a grid is a choice over
  the whole deck, the names are what a player scans, and the card being
  considered is drawn in full where it cannot scroll away.

```
╭───── Bash  {2} ──────╮        ╭───── Bash+  {2} ─────╮
│ Deal 8 damage. Apply │        │ Deal 10 damage.      │
│ 2 Vulnerable.        │    ->  │ Apply 3 Vulnerable.  │
╰──────────────────────╯        ╰──────────────────────╯
╭──────────────── UPGRADE A CARD · SMITH ────────────────╮
│ Choose 1 card                                          │
│                                                        │
│    (0) Strike            {1}                           │
│    (1) Defend            {1}                           │
│  ▸ (2) Bash              {2}                           │
│    (3) Anger             {0}                           │
╰────────────────────────────────────────────────────────╯
```

The deck tab (step 7) is a read-only view of the same cards, so whichever
form is chosen here is the deck tab's too.

#### Q17: showing what a reward gave (ruled (b) by Rob, 2026-12-21)

- (a) The engine records what each reward screen gave (its gold, with
  Golden Idol's bonus, and its relics), and the reward screen shows them as
  rows already taken. This is StS's layout. It adds `RunState` fields only
  the TUI reads, cleared when the screen closes; a chest and an event give
  things with no reward screen, so each needs its own record and a place
  to show it.
- (b) After every step outside a fight, the top of the body says what
  changed: "Gold +17 · Obtained Anchor · HP +6". Python compares the view
  before the step with the view after it: gold, HP, Max HP, relics,
  potions, and cards added to or removed from the deck ("Upgraded Bash"
  where a card left and its upgrade arrived). One rule covers a fight's
  rewards, a chest, an event, Neow and the shop, with no engine change, and
  it cannot disagree with the state because it is read from the state. It
  shows net changes, not their sources: a fight's last step shows the gold
  and Burning Blood's heal together. Recommended.
- (c) Nothing: the header's gold and relics show the result.

#### Q18: where the change line goes (found while building step 4; ruled (a) by Rob, 2026-12-21)

The middle is 32 rows in a run at 100x37, not the 33 that §9.3 used: a
run's header is 3 lines (HP and gold, the potions, the relics), where the
single fight's is 2. Measured with the app (header 3, tab bar 1, footer 1).
The map is 32 lines, so it fits exactly and leaves no row for Q17's line
above it. The relics line also wraps once the relic names pass 100
columns, so the header can grow by a line or more later in a run.

The 37-row minimum (§8) has the same error: it was measured on single
fights (2-line header), where the tallest opening fight needed exactly 37
rows. In a run the same fight needs 38, so at 37 it scrolls by one line.
Scrolling (Q10) handles it, but §8's claim that the opening fights fit is
true only for the single fight.

- (a) The tab bar's right-hand side, in place of the "Tab / Shift-Tab to
  switch" hint while there is a change to show. It never scrolls, takes no
  row and is on every tab. The bar's tabs take 37 columns, which leaves
  about 60 for the line; a longer one is cut with "…".
- (b) The bottom border of the screen's panel, as its subtitle: no row
  either, but it scrolls with a screen taller than the view.
- (c) As designed, at the top of the body, with the minimum raised to 38
  rows. The map and the line then fit, and so does a run's tallest opening
  fight. A relics line that wraps still pushes the map into scrolling by a
  line, and the view following a low highlight then hides the change line.

#### Q19: the minimum height (found with Q18; ruled (a) by Rob, 2026-12-21)

- (a) Raise the minimum to 38 rows, so a run's tallest opening fight fits
  unscrolled, as §8 meant the minimum to guarantee. A run is what
  `minispire-play` opens now; the single fight is behind `--fight`.
  Recommended.
- (b) Keep 37, and correct §8 to say a run's tallest opening fight scrolls
  by a line there.

#### Q20: numbered card boxes cut their cost (found while building step 4; ruled (b) by Rob, 2026-12-21)

A numbered card box's title is "(0) Name  {cost}" on a box 24 wide, and
inside a grid the title is cut to the box: "(0) Searing Blow  {─". Counted
over every card id drawn numbered in a grid: 134 of the 271 lose their
cost. This predates step 4 (the fight's choice screen draws numbered
boxes), and the reward screen now shows it on most card rewards. Rich
needs about 5 columns of border beside a title, and the longest numbered
title, "(9) Jack of All Trades+  {0}", is 28 characters.

- (a) Boxes 32 wide with one space before the cost: every title fits, but
  three across are 98 columns, so a panel around them must drop its side
  padding to fit 100 columns.
- (b) The number moves to the box's bottom border, and the title is "Name
  {cost}", at most 23 characters, on boxes 28 wide. Counted: no card id is
  cut, and three across are 90 columns inside a padded panel. The
  highlight is the box's border style, so `focus_rows` is unaffected, and
  box heights do not change (a wider box wraps its text into no more
  lines). Recommended.
- (c) Keep 24 and cut the name instead of the cost ("(0) Jack of All
  Tr… {0}"). The cost always shows, but long names are cut on the screens
  where the player stops to read.

### Step 4 (2026-12-21): rewards and the deck grids (§9.4, Q16–Q19)

- **The reward screen**, `screen.build_reward`: the notes (card rewards to
  come, why a potion is greyed), "Choose a card for your deck", the cards
  as card boxes, Singing Bowl's row ("gain 2 Max HP instead", the 2 bound
  as `_core.SINGING_BOWL_MAX_HP`), then "Potions" and their rows. The
  numbers are `build_menu`'s buttons, in that order. The notes sit at the
  top, as on every menu panel, where §9.4's mockup put the potion note
  under the potions.
- **The potion note** (`menus.potion_note`) says Sozu when Sozu is held,
  else that the belt is full. The engine keeps nothing waiting under Sozu
  (`offer_potion_rewards`), so the Sozu note covers the case run_view.h
  states rather than one a run is known to reach. Potions that all fit
  the belt are taken with no screen (the same function), so a potion row
  appears only when the belt is short of room.
- **The deck grids (Q16 (b))**, `screen.build_grid`: one line per
  candidate, name and printed cost, under a title from `menus.grid_title`
  ("Upgrade a card · Neow"; the services are "The merchant", "Smith",
  "Toke"), with "Choose N cards" and "Selected: …". The highlighted card
  is drawn in full in the pinned region, beside its upgrade on an Upgrade
  grid; Astrolabe's grid shows the card alone.
- **The change line (Q17 (b), Q18 (a))**: `menus.changes` compares the
  views before and after each step: gold, Max HP, HP, relics obtained and
  lost, potions obtained and gone, cards upgraded (one left while its
  upgrade arrived), removed and added, copies counted ("Removed Strike
  x2"). It shows on the tab bar in place of the switching hint, on every
  tab, except during a fight. The bar is held to one line by CSS
  (`text-wrap: nowrap; text-overflow: ellipsis`): Rich's own `no_wrap` on
  the Text did not stop the wrap.
- **The minimum (Q19 (a))** is 100x38. Measured 2026-12-21: the tallest
  opening fight over 40 seeds of each pool is 33 rows of board and hand; a
  single fight's chrome is 4 rows and a run's 5 (checked on the first fight
  of 40 runs).
- **A test fixture**, `_core.neow_fixture_run_env(seed, bonus, drawback)`:
  a run at Neow offering that blessing in its slot, refusing any the game
  cannot offer. `MinispireApp(run_env=…)` plays a run as it stands. The app
  tests reach a grid, a card reward or a known change through it, never
  through a seed's roll.
- Found while building: Q18, Q19 (ruled), and Q20 (ruled after, below).

Tests: test_rewards.py (15): the reward's numbering and highlights, a
grid's lines and highlight, the pinned card, the upgrade pair and its
absence on Astrolabe's grid, the tab bar's line, the fixture's refusals;
in the app, a blessing's change on the tab bar (and none in a fight), an
upgrade grid with its preview pinned and the upgrade made, a two-pick
grid, Neow's card reward, potions that fit taken and named, a long line
cut with "…", and the minimum against a run's chrome plus the tallest
opening fight. test_menus.py (9 new, 1 changed): the potion notes, Singing
Bowl's amount, every grid kind's verb and service's name, grid titles, the
staged picks, and the change line. pytest 337 (313 + 24). Mutations: 22 Python and 2
on the fixture's checks, all caught; three were first missed (the potion
rows' numbering, the change line in a fight, the minimum), and each led to
a sharper test.

### Q20 (2026-12-21): the card box's number on its bottom border

- `build_card_box`: the title is the name and the cost with one space
  ("Searing Blow {2}"), and the number a list gives the card is on the
  bottom border, left ("(0)"). `CARD_BOX_WIDTH` is 28. Every box changes:
  the hand, a fight's choice, the piles, the reward screen and the grid's
  pinned card. Three across are 86 columns.
- Heights are unchanged: `CARD_BOX_HEIGHT` stays 7, the longest
  description now being Forethought+ at 5 lines of 24 columns; the tallest
  opening fight is still 33 rows (re-measured).

Tests: test_card_box.py's new test draws every card id numbered, three
across at 100 columns, and finds each title whole and each number on the
bottom border. Tests that read "(0) Bash  {0}" as one string now pair a
box's title with its bottom border by column (test_tui_display.py
`_numbered_costs`), and the scroll and reward tests look for a box's
number on its last line. pytest 338. Three mutations (the width back to
24, the number back in the title, the number not drawn), all caught.

### 9.5 Step 5: the shop, the rest site and the chest (2026-12-22; Q21–Q24 ruled (a) by Rob, 2026-12-27)

Each screen keeps `menus.build_menu`'s buttons as its option list, as steps
3 and 4 did, so the coverage test (§4.2) is unchanged and the drawing only
reads it. What a step gave or cost (a purchase, a heal, a chest's relic)
shows on the tab bar as the change line (Q17 (b), Q18 (a)): "Gold -72 ·
Added Pummel". That also covers what happens on entering a room: Meal
Ticket's heal at a shop, Eternal Feather's at a rest site, and a treasure
room without Cursed Key, which opens its chest and goes straight to the
map.

#### The shop

`ShopView`: 7 cards (5 of the class, then 2 colorless) with rarity, price,
sale and sold; 3 relics; 3 potions; the card removal with its price, or used;
and leaving. 14 options in every shop, The Courier's included (it restocks a
bought slot in place). Drawn after StS's layout (ShopScreen: the class cards
on the top row, the colorless cards at the left of the bottom row, the card
removal on the bottom row too), from 19 real shops (a prototype, seeds
1–79 played at random to a shop):

```
╭────────────────────────────────────────── THE MERCHANT ──────────────────────────────────────────╮
│ ╭─────── Pummel {1} ───────╮ ╭───── Whirlwind {X} ──────╮ ╭──────── Flex {0} ────────╮           │
│ │ Deal 2 damage 4 times.   │ │ Deal 5 damage to ALL     │ │ Gain 2 Strength. At the  │           │
│ │ Exhaust.                 │ │ enemies X times.         │ │ end of this turn, lose 2 │           │
│ │                          │ │                          │ │ Strength.                │           │
│ │                          │ │                          │ │                          │           │
│ │                          │ │                          │ │                          │           │
│ ╰─ (0) 72g · uncommon ─────╯ ╰─ (1) 34g sale · uncommon─╯ ╰─ (2) 46g · common ───────╯           │
│ ╭─────── Warcry {0} ───────╮ ╭────── Rupture {1} ───────╮                                        │
│ │ Draw 1 card. Put a card  │ │ Whenever you lose HP     │                                        │
│ │ from your hand onto the  │ │ from a card, gain 1      │                                        │
│ │ top of your draw pile.   │ │ Strength.                │                                        │
│ │ Exhaust.                 │ │                          │                                        │
│ │                          │ │                          │                                        │
│ ╰─ (3) 53g · common ───────╯ ╰─ (4) 81g · uncommon ─────╯                                        │
│ ╭──── Deep Breath {0} ─────╮ ╭─── Secret Weapon {0} ────╮ ╭────── Card removal ──────╮           │
│ │ Shuffle your discard     │ │ Put an Attack from your  │ │ Remove a card from your  │           │
│ │ pile into your draw      │ │ draw pile into your      │ │ deck.                    │           │
│ │ pile. Draw 1 card.       │ │ hand. Exhaust.           │ │                          │           │
│ │                          │ │                          │ │                          │           │
│ │                          │ │                          │ │                          │           │
│ ╰─ (5) 82g · uncommon ─────╯ ╰─ (6) 185g · rare ────────╯ ╰─ (7) 75g ────────────────╯           │
│                                                                                                  │
│ Relics                                Potions                                                    │
│     (8) Ink Bottle            262g       (11) Cultist Potion        101g                         │
│     (9) Darkstone Periapt     238g       (12) Explosive Potion      51g                          │
│    (10) Cauldron              154g       (13) Skill Potion          48g                          │
╰──────────────────────────────────────────────────────────────────────────────────────────────────╯
```

- **The cards** are card boxes, as on the reward screen: a shop's cards are
  offers the player has not seen, and StS shows every one in full. Each
  box's bottom border has its number, its price and its rarity, and "sale"
  on the sale card. The view carries the rarity; StS shows it in the card's
  frame.
- **Prices** are red when above the gold held, as StS draws them
  (ShopScreen: `Color.SALMON` when `price > gold`), and the sale card's
  is cyan (`Color.SKY`). An item the player cannot buy is also greyed, so
  red is never the only sign.
- **The order** of the numbers is the drawing's reading order: the cards,
  the card removal, the relics, the potions. Today's `build_menu` puts the
  removal last; it moves to after the cards. The arrows move one option at a
  time and wrap, as on every screen outside a fight.
- **A sold item keeps its place and its number**, drawn dim as "sold" (a
  card box titled "Sold", a shelf line reading "sold"). StS leaves a gap
  where a bought item was; keeping the slot keeps every other number where
  it was after a purchase. The used card removal reads "Sold out", StS's
  image for it.
- **The same card or potion twice** (The Courier's restock can do it,
  run-env.md R4): one action names both, and buys the cheapest affordable
  copy. Only the slot the view marks `buys_this` carries the action in the
  menu; the other is drawn greyed, and a note says which copy is bought:
  "Pummel: the cheaper copy, (0), is the one bought".
- **A greyed potion** says why, as on the reward screen (`potion_note`, with
  "buy" for "take"): Sozu, or the belt full with "discard one (b)". The belt
  works in the shop (Q8). A potion greyed only by its price needs no note:
  its price is red.
- **Relics and potions are names** until #78 writes their descriptions
  (§6). Once it does, the highlighted relic's or potion's text goes on a
  line under the shelves.
- **Height:** 30 lines with both notes shown, in every one of the 19
  shops; the middle is 33 rows at 100x38 (corrected 2026-12-27 from 32,
  which is the figure at 100x37; measured in the app). 100 columns wide (the longest
  potion name, "Blessing of the Forge", is 21 characters, and wrapped in a
  three-column shelf, which is why the removal moved up beside the
  colorless cards). The longest bottom border is "(1) 41g sale ·
  uncommon", 23 characters, exactly what a 28-wide box holds: only a class
  card goes on sale (ShopScreen.initCards), and an uncommon's price is at
  most 82 (75 × 1.1), so 41 on sale. A test checks every price a shelf can
  show.
- `s` leaves (Q9, unchanged). Buying the card removal opens step 4's grid
  ("Remove a card · The merchant"), which `s` cancels back to the shop.

#### The rest site

`RestView`: Rest and Smith always, then Lift (Girya), Toke (Peace Pipe) and
Dig (Shovel) when held, each greyed when it cannot be used
(CampfireUI.initializeButtons). One numbered line per option, with what it
does and, when greyed, why:

```
╭──────────────────────────────── REST SITE ────────────────────────────────╮
│  ▸ (0) Rest     Heal 24 HP (30% of your Max HP).                          │
│    (1) Smith    Upgrade a card in your deck.                              │
│    (2) Lift     Permanently gain 1 Strength (Girya, up to 3 times).       │
│    (3) Toke     Remove a card from your deck (Peace Pipe).                │
│    (4) Dig      Obtain a random relic (Shovel).                           │
╰───────────────────────────────────────────────────────────────────────────╯
```

- **Rest's number** is the heal StS's button states: `(int)(maxHealth *
  0.3)` (RestOption), and "+15 from Regal Pillow" after it when held. It is
  what the engine's `rest_heal` adds before capping at Max HP; StS's button
  states it uncapped too, so at full HP it still reads 24.
- **Why an option is greyed**, one reason each, from the engine's
  `rest_options`: Rest under Coffee Dripper; Smith under Fusion Hammer, or
  with no card that can be upgraded; Lift after Girya's third use; Toke
  with no card it can remove (bottled cards and Curse of the Bell are
  excluded). Dig is never greyed. Drawn as "(0) Rest   Coffee Dripper: you
  cannot rest." in dim strikethrough.
- With every option greyed, the existing note "Nothing here can be used"
  stays, and `s` leaves (Q9). Smith and Toke open step 4's grids, which `s`
  cancels back here; Rest under Dream Catcher opens the reward screen.
- The text is ours, after the game's functional button text (Q6 (a)), and
  goes in a `.inc` file bound to Python, as §6 has every description.

#### The chest

`ChestView` exists only with Cursed Key held (treasure-room.md C1 (a)):
without it the room opens the chest on arrival and goes to the map, and the
change line says what it gave.

```
╭──────────────── TREASURE ─────────────────╮
│ A small chest.                            │
│ Cursed Key: opening it adds a random      │
│ Curse to your deck.                       │
│                                           │
│  ▸ (0) Open the chest                     │
╰───────────────────────────────────────────╯
```

- The size is what StS shows (its sprite); the contents are not shown
  before opening, and the view does not carry them.
- The Cursed Key line is always true when the screen shows, so it needs no
  check. `s` leaves the chest closed (Q9, unchanged).

#### Testing

A fixture, as Neow's: `_core.room_fixture_run_env(seed, room, relics=(),
gold=None, hp=None)`, a run past Neow standing in a shop, a rest site or a
treasure room, with the relics obtained and the gold and HP set before
entering (so Cursed Key leaves the chest closed, Coffee Dripper greys Rest,
and Meal Ticket heals on entry). It refuses any other room. The app tests
reach each screen through it, and assert what holds for every shelf the
seed rolls: the number pressed buys the card or potion its slot shows and
spends its price, the removal opens its grid, Rest heals what its button
says up to Max HP. The drawing tests build views in the test.

#### Q21: how the shop is drawn (ruled (a) by Rob, 2026-12-27)

- (a) As above: the 7 cards as card boxes in StS's rows, the card removal
  beside the colorless pair, relics and potions as lines below. Every
  card's text is on screen, as in StS, and the reward screen draws offered
  cards the same way. 30 lines at most, so it fits unscrolled.
  Recommended.
- (b) As a deck grid (Q16 (b)): one line per item, the highlighted card
  drawn in full in the pinned region. Measured on the same shops: 31 lines
  without notes, 33 with both, which fills the 33-row middle exactly.
  (Corrected 2026-12-27, after the ruling: the draft said it scrolled by a
  line, from a middle of 32, the figure at 100x37.) Only one card's text
  shows at a time, for cards the player has not seen.

#### Q22: the rest site's numbers and reasons (ruled (a) by Rob, 2026-12-27)

`RestOptionView` carries the option and its action, and nothing about the
heal or why an option is greyed.

- (a) Add both to the view: the heal (and Regal Pillow's part), from the
  function `rest_heal` applies, and the reason an option is greyed (an
  enum: Coffee Dripper, Fusion Hammer, nothing to upgrade, Girya used up,
  nothing to remove), set where `rest_options` decides it. Python only
  looks up text. Recommended: it is Q14's rule (the numbers the engine
  applies come from the engine), and a reason worked out in Python would
  copy `rest_options`'s rules and go wrong silently when they change.
- (b) Python works both out from the header and the deck: 30% of Max HP,
  plus 15 if Regal Pillow is held; Coffee Dripper held greys Rest, and so
  on. No C++ change, but game rules in the TUI, which §4.1 rules out.

#### Q23: option numbers past 9 (found designing the shop; also step 4's grids; ruled (a) by Rob, 2026-12-27)

A digit takes its option at once (keys.py), and a key is one character, so
options 10 and up are drawn with numbers that cannot be typed: pressing
1 then 3 takes option 1. Step 4's deck grids have had this since a deck
passed 10 distinct cards; every shop has it, with 14 options.

- (a) Two-digit entry where a screen has more than 10 options. A digit
  that starts a listed two-digit number (only 1 on a shop, 1 and 2 on a
  grid of 21 to 30 cards) moves the highlight to its own option and waits;
  a second digit completes the number and takes it, Enter takes the one
  highlighted, Escape cancels, and the footer shows the digit waiting.
  Every other digit acts at once, as now. Every number drawn can be typed;
  the cost is that option 1 on such a screen takes 1 then Enter.
  Recommended: the shop is a screen every run visits, not a rare long list.
- (b) Number only options 0–9 and leave the rest unnumbered, reached with
  the arrows (they wrap, so the shop's last four are one to four presses of
  Up from the first). Digits always act at once.

#### Q24: rarity on card boxes outside the shop (ruled (a) by Rob, 2026-12-27)

StS shows every card's rarity in its frame. The shop's view carries rarity,
so its boxes show it (above). `CardData` has no rarity: the engine keeps
rarity as the card pools (card.h), so showing it on the reward screen, the
grid's pinned card and the piles needs a `card_rarity` function over the
pools, bound to Python.

- (a) The shop only, in step 5. The rest is a task for later, with #78's
  pass over the card text. Recommended: it keeps step 5 to its screens.
- (b) Every card box in step 5, with `card_rarity` added.

### Step 5 (2026-12-27): the shop, the rest site and the chest (§9.5, Q21–Q24)

- **The shop (Q21 (a))**, `screen.build_shop`: the five class cards as card
  boxes in rows of three and two, then the colorless pair with the card
  removal as a box beside them, then the relics and potions as two lists.
  A box's bottom border is its number, price and rarity, and "sale"
  (`build_card_box` gained a `note` after the number). Prices are red above
  the gold held and cyan on the sale card (`screen._price`). A sold slot is
  a dim box titled "Sold", a shelf line reading "sold", and "Sold out." for
  the used removal, each keeping its number.
- **The shop's menu** (`menus.build_menu`): the cards, the removal, the
  relics, the potions (`menus.shop_order`). A dearer copy of a card or
  potion is greyed (`menus._buys`: only the `buys_this` slot carries the
  action), with a note naming the copy bought. `potion_note` covers the
  shop's unsold potions too, with "buy".
- **The rest site (Q22 (a))**: `RunState::rest_unusable(option)` is the one
  place the campfire's rules live; `rest_options` keeps the buttons
  (`campfire_buttons`) it finds usable, as before. `RestOptionView` gained
  `unusable`, `heal_amount` (`rest_heal_amount`, which `rest_heal` now
  uses) and `regal_pillow_heal`. The text is in
  `rest_option_descriptions.inc` and `rest_unusable_descriptions.inc`,
  checked against wiki.gg's Rest Sites page; `menus.rest_text` fills in the
  heal and `GIRYA_MAX_USES`. The screen is the plain menu panel, whose
  labels now carry the text.
- **The chest**: the plain menu panel with the size and Cursed Key's note.
- **Numbers past 9 (Q23 (a))**: `keys.key_to_intent` takes `pending_digit`
  and returns `StartNumber(d)` for a digit that starts a listed two-digit
  number; the app moves the highlight to (d), holds the digit, and clears
  it after any other key, Escape doing only that. The footer shows the
  digit waiting. The rule is the screen's option count, so a fight with a
  10-card hand (End Turn is (10)) waits on 1 as a shop does.
- **Rarity (Q24 (a))**: on the shop's boxes only; the rest is task #79.
- **The fixture**, `_core.room_fixture_run_env(seed, room, relics, gold,
  hp)`, as §9.5 describes; it refuses other rooms, a relic listed twice,
  gold below 0 and HP outside 1 to Max HP.
- **Corrected**: §9.5 gave the middle as 32 rows at 100x38; it is 33
  (measured in the app; 32 is the figure at 100x37). Q21 (b) would then
  have fitted with both notes, exactly, rather than scrolling by a line.

Tests: C++ 1916 (3 new in test_run_view.cc: Rest's numbers against what
resting heals, with 89 Max HP so truncating and rounding differ; each
greyed button's reason and the action set exactly when there is none; every
button and reason has its text, with "{}" only where a number goes).
pytest 366 (338 + 28): test_shop_rest_chest.py (22) and 6 in test_keys.py.
Mutations: 27 Python, all caught, one after a fix (the shop drawn as the
plain menu: the purchase test now checks the box's bottom border); 10 engine
and 3 fixture mutations, all caught (one fixture mutation was first written
so that it changed nothing, and was rerun correctly).

### 9.6 Step 6: events (2026-12-27; Q25–Q26 ruled (a) by Rob, 2026-12-27)

`EventView`: the event, its screen, the amounts fixed on entry
(`EventState`), We Meet Again's offered potion and card, Dead Adventurer's
elite, and every option of the screen, an option the event does not offer
now greyed in place. Today `build_menu` lists them as enum names ("Big Fish
Banana"), which says nothing about what an option does. 25 events, 56
option ids (events.md §5); 4 events have no option at all (Match and Keep,
Wheel of Change, Lab and Bonfire Spirits resolve on arrival, events.md
§3.2), and every one-option screen (each Leave or Continue after a result)
advances by itself.

#### The event screen

The plain menu panel, titled with the event's name, one numbered line per
option: its label, as StS's button names it, then what it does, wrapped
under the text (a mockup drawn with the real panel; the text is
illustrative until Q25's sourcing pass):

```
╭──────────────────────────────────────── DEAD ADVENTURER ─────────────────────────────────────────╮
│ The elite nearby: Gremlin Nob.                                                                   │
│                                                                                                  │
│  ▸ (0) Search         Find loot. 25% chance the elite returns and you fight it.                  │
│    (1) Leave                                                                                     │
╰──────────────────────────────────────────────────────────────────────────────────────────────────╯

╭───────────────────────────────────────── WE MEET AGAIN ──────────────────────────────────────────╮
│    (0) Give Potion    Give up Fire Potion. Obtain a random relic.                                │
│  ▸ (1) Give Gold      Give up 87 Gold. Obtain a random relic.                                    │
│    (2) Give Card      Requires a card that is neither a starter card nor a curse.                │
│    (3) Attack         Leave with nothing.                                                        │
╰──────────────────────────────────────────────────────────────────────────────────────────────────╯
```

- **The numbers** on a button come from the engine, as Neow's (Q14) and
  the rest site's (Q22) do: `EventOptionView` gains `amount` and `amount2`,
  filled from the values the option applies. Most are `EventState`'s
  entry amounts (Big Fish's heal, Golden Idol's damage and Max HP loss,
  World of Goop's gold, Shining Light's and Face Trader's damage, the
  Cleric's and Mushrooms' heals, We Meet Again's gold). Two are worked out
  from the attempts so far, which is why Python must not do it: Dead
  Adventurer's fight chance (`dead_adventurer_chance`) and Scrap Ooze's
  damage and chance. Fixed numbers (the Cleric's 35 and 50 gold, Wing
  Statue's 50–80 gold, the Woman in Blue's prices) are in the text.
- **Scrap Ooze's chance** is shown as StS states it, "25%", though the
  real odds are 26% (`scrap_ooze_finds_relic`; the wiki gives the real
  odds).
  The TUI shows what the game shows.
- **A greyed option** shows its locked text in place of what it does, as
  StS does (`setDialogOption(…, true)` with its own text: GoldenWing's
  disabled Destroy is `OPTIONS[5] + 10 + OPTIONS[6]`, built around the 10
  damage it requires, in place of the enabled `OPTIONS[2] + 50 +
  OPTIONS[3] + 80 + OPTIONS[4]`).
  10 of the 56 options can be greyed (counted in `event_options`: Shining
  Light's Enter, the Cleric's Heal and Purify, Wing Statue's Destroy,
  Living Wall's Grow, Upgrade Shrine's Pray, Ominous Forge's Forge, and We
  Meet Again's three gifts), each for exactly one cause, so the locked
  text is fixed per option and needs no reason from the engine.
- **We Meet Again's offers** are named on their buttons from the view's
  `offered_potion` and `offered_card`, and the gold from `amount`.
- **Dead Adventurer's elite** is a note above the options. StS conveys it
  only through the body's description (narrative, so not copied, Q6 (a));
  the view carries it for that reason (v2-spec §5.2.1), and the note says
  it plainly.
- **Note For Yourself's card** is always an unupgraded Iron Wave (events.md
  E8), so its text names it.
- **What follows an option** is the screen the engine puts on top: a deck
  grid ("Remove a card · The Cleric", step 4), a fight, or the reward
  screen (Lab, the Woman in Blue, Wheel of Change's relic). Results show on
  the change line.
- Height: at most 4 options on a screen (We Meet Again, the Woman in
  Blue), so a few lines; nothing scrolls.

#### The text

56 rows in an `.inc` file, as Neow's and the rest site's: the option, its
label, what it does with "{}" where `amount` and `amount2` go, and its
locked text (empty for an option the engine never greys). Narrative and
flavour are never copied (Q6 (a)); the label and the functional text follow
the game's buttons, which wiki.gg's event pages quote. The 25 event names
are already bound (`event_name`).

#### Testing

A fixture, as the room fixture: `_core.event_fixture_run_env(seed, event,
relics=(), gold=None, hp=None, potions=(), floor=1)`, a run in the event's
room after its entry rolls, built as `begin_event` builds it. It refuses an
event whose gate the run does not pass (`event_gate_passes`, lifted out of
its anonymous namespace for this, as `reward_pool` was), so no test draws a
screen the game never shows: Dead Adventurer and Mushrooms need floor 7 or
more, the Cleric 35 gold, the Woman in Blue 50, the Divine Fountain a curse.
The `floor` walks the map's edges to that row without entering rooms, so
the map view stays a real path. The app tests assert what holds for every
roll: the number pressed applies the option the button names, and the
amount on the button is what changed.

#### Q25: the event text now or with #78 (ruled (a) by Rob, 2026-12-27: written in step 6, the event's name and what each option does, no narrative)

The event screen is nothing but its options' text: 56 options, each with a
label, what it does and, for the greyed ones, a locked text.

- (a) Write all 56 in step 6, sourced as Neow's were: the numbers and where
  they go from the decompiled event classes (`OPTIONS[0] + this.dmg +
  OPTIONS[1]`), the wording checked against each event's wiki.gg page.
  This moves the events' part of #78 forward, as Q15 did Neow's.
  Recommended: with names only, a player cannot tell Banana from Donut.
- (b) Show the labels ("Banana", "Donut") and the numbers bare until #78.

#### Q26: naming an event that has no screen of its own (ruled (a) by Rob, 2026-12-27)

Four events resolve on arrival (Match and Keep, Wheel of Change, Lab,
Bonfire Spirits), and every event's result screen advances by itself, so the
player lands on the map, a grid or the reward screen with only the change
line to say what happened: "Gold +100", with nothing saying it was Wheel of
Change. StS shows each event's name on its screens.

- (a) The change line starts with the event's name when a step entered an
  event room or ended its event: "Wheel of Change: Gold +100", "Match and
  Keep: Added Anger · Added Bash", and "Match and Keep: nothing" when no
  pair was found. The view says which event the room held, `room_event`,
  read from state the engine already keeps: a `?` that becomes an event is
  entered as `RoomType::Unknown`, and `run.event` stays the room's event
  until the next room (the rule We Meet Again's potion lock relies on). No
  new engine state. Recommended.
- (b) Nothing: the change line shows the result alone.

### Step 6 (2026-12-27): events (§9.6, Q25–Q26)

- **The text (Q25 (a))**: `src/event_option_descriptions.inc`, 56 rows of
  {option, label, what it does, locked text}, looked up by
  `event_option_label`, `event_option_description` and
  `event_option_locked`. Labels are StS's button names (Reach Inside,
  Gather Gold, Leave It); texts are the game's functional wording as the 21
  events' wiki.gg pages quote it, with the numbers placed where the
  decompiled class concatenates them. Ours, because the game's says less
  than the button shows or does: Stomp (the game's "Anger the Mushrooms"),
  Trade ("50%: Good Face. 50%: Bad Face."), Rummage (the wiki's "a special
  relic", where the button previews Warped Tongs), and nine of the ten
  locked texts, which neither source quotes. Destroy's follows the wiki.
- **The numbers**: `EventOptionView` gained `amount` and `amount2`
  (`event_option_amounts` in run_view.cc). `scrap_ooze_damage` and
  `scrap_ooze_chance` joined `dead_adventurer_chance` in event.h, and the
  engine now calls them, so the button and the attempt read one formula.
  Fixed numbers are written in the text; a test checks each against its
  constant. `{potion}` and `{card}` are the view's offers;
  `kNoteForYourselfCard` (run_state.h) is the noted card, used by the
  engine and set as Note For Yourself's `offered_card`.
- **The screen**: the plain menu panel, `f"{label:<15}{text}"`
  (`menus.EVENT_LABEL_WIDTH`, `menus.event_text`), a greyed button showing
  its locked text, and Dead Adventurer's note "The elite that may return:
  …". Every button fits one line at 100 columns with three-digit numbers
  and the longest potion and card names (tested).
- **The change line (Q26 (a))**: `RunView.room_event`, set while
  `current_room` is `Unknown`. `menus.changes` heads a step's changes with
  the event's name when the step entered the event's room or started on its
  screen or on a grid it opened. With nothing changed: no line on arriving
  at the event's screen (the screen names it), the name alone when the
  event hands over to a fight, grid or reward screen ("Lab"), and
  "{name}: nothing" otherwise (Leave, Match and Keep! with no pair, a
  search that found nothing).
- **The fixture**: `_core.event_fixture_run_env(seed, event, relics=(),
  cards=(), potions=(), gold=None, hp=None, floor=1)`. It sets
  `current_room` and calls `begin_event`, since `enter_room` would draw
  the event, so room-entry relics do not fire. `event_gate_passes` left
  run_state.cc's anonymous namespace for it. It refuses a failed gate, a
  floor outside 1 to 15, more potions than slots, a relic listed twice,
  gold below 0 and HP outside 1 to Max HP.
- **Corrected**: §9.6's fixture had no `cards`, so the Divine Fountain's
  gate, Give Card and Destroy could not be built; it has them now. The
  mockup's label column was 14; "Take and Give" then left one space, so it
  is 15. Note For Yourself's text lost its "Then" so that the longest card
  name fits.
- **Not followed**: StS relabels Dead Adventurer's Search as Continue after
  a reward, and Reach Inside after a failed attempt; each keeps its first
  label here, with the same text and numbers.

Tests: C++ 1923 (7 new in test_run_view.cc: every option has a label and a
text, and a locked text exactly when it can be greyed; each of those ten
greys in the state its condition names; "{}", "{potion}" and "{card}"
exactly where the view has a value, over all 56 options; the amount is what
the option changes, for the six whose change is the amount alone, Golden
Idol's two and the noted card; the repeated buttons state the next attempt;
the fixed numbers match the constants; `room_event` holds until the next
room). pytest 397 (366 + 31, all in test_events.py; test_menus.py's view
builders gained the fields `changes` reads). Mutations: 10 Python, 9 engine
and 4 fixture, all caught. A first run of the fixture four was void: a
same-length Python mutation restored within the same second left a stale
`.pyc`, which failed every later run; rerun with `PYTHONDONTWRITEBYTECODE=1`.

### 9.7 Step 7: the deck and relics tabs, run recording, the run's end (2026-12-27; Q27–Q29 ruled by Rob, 2026-12-27)

Today the deck and relics tabs are placeholders (`screen.build_placeholder`),
a run is not recorded (`MinispireApp._want_log = log and not run`), and the
run's end screen says won or lost with the floor and HP.

#### The deck tab

Read-only, so no numbers: only the main tab acts (§4.4). Q16 (b)'s list
form, since §9.4 made the grid's form the tab's: one line per card with its
cost, the arrows moving a highlight, and the highlighted card drawn in full
in the pinned region above. The view follows the highlight, as on a grid.
A bottled card says so on its line: StS's deck view draws the bottle's icon
on a hovered bottled card (MasterDeckViewScreen.render), and the obs
carries it (block 10, v2-spec.md §5.7).

```
╭───── Bash  {2} ──────╮
│ Deal 8 damage. Apply │
│ 2 Vulnerable.        │
╰──────────────────────╯
╭──────────────────────── DECK · 11 CARDS ───────────────────────╮
│    Strike                {1}                                    │
│    …                                                            │
│  ▸ Bash                  {2}   bottled (Bottled Flame)          │
│    Clothesline           {2}                                    │
╰─────────────────────────────────────────────────────────────────╯
```

#### Q27: the deck tab's order and copies (ruled (a) by Rob, 2026-12-27)

StS's deck view lists every copy in the master deck's order, which is the
order the cards were obtained (`sortOrder` null), and has four sort
buttons: obtained, type, cost and name (MasterDeckSortHeader).

- (a) Every copy, in the deck's order. Recommended: StS's default view,
  and the deck is short enough to read whole (29 lines fit, §9.4).
- (b) As (a), plus a key that cycles StS's four orders.
- (c) One line per distinct card, with a count ("Strike x5").

#### The relics tab

One line per held relic, in the order obtained, which is the header's
order. Each line has the relic's name (the longest is N'loth's Hungry
Face, 20 characters, counted over the 140), what its icon shows (its
number, or dim when it is greyed, as the header draws them), and for the
three bottles the card each holds: StS's tooltip names it
(BottledFlame.setDescriptionAfterLoading). The view needs that: a bottled
card's name per bottle relic, from the master deck's bottle marks.

#### Q28: the relics' descriptions (ruled (a) by Rob, 2026-12-27)

§6 makes the text its own task (#78), with a screen showing the name until
its description exists.

- (a) Names, icon state and the bottled cards now; the 140 descriptions
  with #78, which the tab picks up when they land. Recommended: §6's rule,
  and 140 relics sourced from decompiled StS and wiki.gg is a separate
  pass of its own, larger than this step.
- (b) Write the 140 descriptions in step 7, as Q15 and Q25 did for Neow
  and the events.

#### Recording

A run is recorded as a fight is (§7), one file per run in `logs/`, opened
when the run starts and closed however the app ends (`on_unmount`, as
today). Line by line:

- a first line naming the run: `{"event": "run", "seed", "obs_size",
  "num_actions", "version"}`, so a log says which layout it holds;
- before each decision, `{"event": "state", "floor", "phase", "screen",
  "turn", "outcome", "obs", "action_mask"}`, the full observation as the
  fight log keeps it ("this is training data, and which parts matter is
  not knowable when the line is written", playlog.py);
- after it, `{"event": "action", "floor", "action", "reward",
  "terminated", "truncated"}`.

`open_log` takes the directory, so tests write to a temporary one.

#### Q29: the recording's format (ruled (b) by Rob, 2026-12-27)

A run's observation is 11,149 floats and its mask 8,691 entries, of which
191 observation values are nonzero at the start of a run. Measured:

| format | one state line | a step (state and action) |
|---|---:|---:|
| plain JSON lines, as the fight log | 116,613 bytes | about 117 KB |
| gzipped, flushed after every line | — | 625 bytes (a 58-step random run) |
| sparse: nonzero entries and legal ids | 2,575 bytes | about 2.6 KB |

Random play dies by floor 8 within 94 steps (20 seeds); a run that reaches
the boss is several times longer, so plain lines make a run tens of
megabytes.

- (a) Plain JSON lines, the fight log's format.
- (b) The same lines, gzipped (`.jsonl.gz`) and flushed after every line.
  Recommended: the same lines and the same reader, about 190 times
  smaller. A file cut short is readable to the last flushed line (tested:
  a file cut at two thirds gave its first 76 lines, then `EOFError`), so a
  killed app loses only the line being written.
- (c) Sparse lines. Smaller than (a), but every reader must rebuild the
  arrays, and the fight log would differ from the run's.

The single fight's log is left as it is.

#### The run's end

§5: won or lost, the floor reached, and the log's path. The screen keeps
its banner and the floor and HP, and adds the boss when the run reached
it, "the step cap was reached" when it was truncated (10,000 steps by
default), and the log's path. On exit, the path is printed as a fight's is.

#### Testing

The deck and relics tabs are drawn from views built in the test, and in the
app from the fixtures (`event_fixture_run_env` takes cards and relics). The
bottled card is built with a bottle relic and its mark, never drawn. The
recording is tested by playing steps on a fixture into a temporary
directory and reading the file back: the run line, one state line per
decision with the observation and mask the env returned, one action line
per action, and a file cut short read to its last whole line. The end
screen from views built won, lost and truncated.

### Step 7 (2026-12-27): the deck and relics tabs, run recording, the run's end (§9.7, Q27–Q29)

- **The deck tab (Q27 (a))**, `screen.build_deck`: every copy in the
  deck's order, `_card_line` (the grid's line, now shared) with no number,
  the highlight's mark from `_marked`; the highlighted card in full in the
  pinned region. `option_count` is the deck's size on this tab, so the
  arrows move the highlight and the view follows it; the number keys stay
  inert (INSPECT mode). A bottled copy says "bottled (Bottled Flame)": each
  bottle takes its own card type, so the card id says which bottle, and
  the copy's mark which copy.
- **The relics tab (Q28 (a))**, `screen.build_relics`: one line per relic
  in the header's order, the name in a 22-wide column (`RELIC_NAME_WIDTH`,
  tested against the 140 names), then the icon's number, "greyed out"
  (dim, and in words), or "holds Bash" for a bottle. `RelicSlotView`
  gained `bottled`, filled in `header()` from the master deck's marks in
  and out of a fight; `bottle_of` left run_state.cc's anonymous namespace
  for it. `build_placeholder` is gone.
- **Recording (Q29 (b))**: `playlog.open_log(seed, directory, run=True)`
  opens `logs/{time}-run-seed{seed}.jsonl.gz`; `log_run_start`,
  `log_run_state` and `log_run_action` write the three line kinds of §9.7,
  each flushed. The run line also carries `layout_version`
  (`LAYOUT_VERSION`, the observation's), beside the package `version`. The
  seed is the run's own, `RunEnv.run_seed` (bound for this), so a run handed
  to the app ready-made is named by the seed it was started from. `turn` is
  `null` outside a fight, where `RunEnv.turn_number` raises. The app's
  `log_dir` is for tests. The fight's log is unchanged.
- **The run's end**: `build_run_end(view, truncated, log_path)` as §9.7
  says. The boss counts as reached above `final_floor`: floor 15 is the top
  row, not the boss.
- **Found, not fixed**: a relic counter at 0 is drawn as nothing, in the
  header since step 2 and now in this tab; StS draws it (task #80, a
  ruling owed on the fix).

Tests: C++ 1925 (2 new in test_run_view.cc: each bottle names the card its
mark holds, out of a fight and in one, with an unbottled copy of the same
card beside it; an empty bottle names none). pytest 413 (397 + 16, in
test_deck_relics_record.py: the deck's order and lines, its pinned card and
bottled copy; the relics tab's icons, greyed text and bottles, and its name
column; the end screen won, lost before and at the boss, truncated, and with
its log; the tabs in the app; a recorded run read back line by line against
the observation and mask the env returned; a log copied while still open,
as a killed app leaves it, read to its last line; the fight log still plain;
a run lost in an event; a run the step cap stops). Mutations: 20 Python and 2
engine, all caught. One was first written as a syntax error (an `if` removed
before its `elif`), which counted as caught without testing anything; it was
rerun as a real change and caught.
