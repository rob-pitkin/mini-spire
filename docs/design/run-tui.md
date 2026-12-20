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
not guessed here.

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

### 9.2 Q10: screens taller than the terminal (2026-12-19, open)

- (a) The board and panel scroll between a fixed header, tab bar and footer,
  and moving the highlight scrolls it into view. One mechanism for every
  long screen: a big hand, a long choice, a deck grid.
- (b) Compact drawings for the long cases: a big hand as one line per card,
  a long grid in columns.
- (c) A minimum size that fits the worst case: about 51 rows for a 10-card
  hand (37 measured for 5 cards, plus two rows of 7-line card boxes; worked
  out, not measured), more for a deck grid over a large deck.
