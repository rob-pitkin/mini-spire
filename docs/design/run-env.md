# The run environment (#9)

Status: **step 1 agreed and built (Rob, 2026-11-28: R1–R4, §2.6; 34fda09).**
Step 2 (§4) ruled 2026-11-28 (O1–O8, O4 as (c)) and built (§4.6; 6a14db4,
f05bd9f). Step 3 ruled 2026-11-28 (S1–S5 as recommended) and built (§5.2; 3e1d4fc).
Step 4 ruled 2026-11-28 (N1–N4 as recommended) and built (§6.4).

Rob placed this before bosses (#8) on 2026-11-28. v2-spec §5–8 and
`run-reward.md` design most of it. What does not exist is any code that lets an
agent play a run: `RunState` is driven by direct method calls (`choose_path`,
`buy_card`, `rest_smith`, …), has no action mask, no observation and no
reward, and is not bound to Python. The walk tests fake every fight by editing
HP and calling `end_combat()`, so no run has ever been played through the
action space.

## 1. The steps

Each step ends somewhere testable, as v2-spec §11 asks.

1. **Run actions and mask (C++).** One function gives the legal actions in any
   run state, and one applies an action. Combat inside the run uses the
   combat engine's own mask and dispatch. A fuzz test plays thousands of
   seeded runs through it. No observation, no reward, no Python.
2. **The run observation.** First a recount: v2-spec §5.2 was sized on
   v1.0.0's 1,772-float combat prefix, and `CombatEnv.OBS_SIZE` is now 4,111.
   Then its open questions (§3.1 here) and the encoder.
3. **Reward and the step cap.** `run-reward.md`'s potential-based shaping, and
   v2-spec §12's 10,000-step truncation. Proposed in §5 to arrive with a C++
   `RunEnv`, since both need a `step()` (S1).
4. **The Python surface.** `RunEnv`'s bindings, a Gymnasium wrapper and the
   normalisation constants (O8).

Step 1 comes first because it is the step that plays whole runs, so it is the
one that will find the engine's run-layer bugs. It also settles things the
observation depends on, such as which grid can be open and why.

## 2. Step 1: run actions and mask

### 2.1 Interface

A new `src/run_loop.{h,cc}`, alongside `turn_loop` (combat's):

- `std::vector<bool> run_valid_actions(const RunState&)`: `kTotalActions`
  wide.
- `bool run_apply_action(RunState&, int action)`: true if the action was
  legal and applied; false, with nothing changed, otherwise.
- `std::vector<int> run_legal_actions(const RunState&)`: the legal indices,
  which v2-spec §10.4 asks for because MCTS wants a list, not a mask scan.

In `Phase::Combat` both delegate to `valid_actions` and `apply_action` on
`run.combat`, using the same indices. After a combat action that ends the
fight, `run_apply_action` calls `end_combat()`, which either loses the run or
opens the reward screen.

### 2.2 Which screen is on top

A phase is not enough to say what can be done. A card reward can be open in
`Neow`, `Event`, `Rest` (Dream Catcher), `Shop` (Orrery) and `Reward`, and a
deck choice can be open over any of them. So the mask works from the top
screen down, and only the top screen's actions are live:

1. **The run is over:** nothing is legal.
2. **A fight:** the combat engine's mask.
3. **A deck choice (a grid):** CardSelect over its candidates. Decline only if
   the grid can be cancelled (R2).
4. **A reward screen** (a card reward, waiting potion rewards, or both):
   - CardSelect over the card reward;
   - TakeMaxHp with Singing Bowl;
   - PotionSelect over the waiting potions (R1);
   - Decline: skip the card reward, or close the potion screen when no card
     reward is open.
5. **The room itself, by phase:**
   - Neow: NeowBlessing.
   - Map: Map.
   - Shop: CardSelect to buy a card, RelicSelect to buy a relic,
     PotionSelect to buy a potion, Purpose to open card removal (R3), Decline
     to leave.
   - Rest: RestOption.
   - Event: EventOption.
   - Treasure: OpenChest and Decline (`treasure-room.md`).

Potion actions sit beside screens 4 and 5, but not over a grid, because
`drink_potion` and `discard_potion` refuse while a deck choice is open:

- PotionDiscard for each potion held. This is how a full belt makes room for
  a potion reward.
- PotionUse at target 0 for the three potions drinkable out of combat (Blood
  Potion, Fruit Juice, Entropic Brew), where `drink_potion` allows it.

### 2.3 From an entity action to the engine's index

The engine's methods take positions (a shop slot, a deck index, a reward
index). The actions name entities:

- **Map:** grid position `row × 7 + column`. Legal when `row` is the next
  floor's and the column is in `available_paths()`. Calls
  `choose_path(column)`.
- **Card reward:** (CardId, cost) maps to the matching card's index. A reward
  is drawn without replacement, so it holds no two of one card.
- **Shop card or potion:** maps to the cheapest unsold, affordable slot holding
  it (R4).
- **Shop relic:** maps to its slot. The shelf's relics are distinct draws.
- **Deck choices:** the existing `resolve_deck_choice(CardId)`.
  - Master-deck cards carry no combat cost layers, so a card's cost column is
    its printed cost, and (CardId, cost) and CardId name the same cards.
  - Which copy is taken is the engine's existing rule (§6.30 P2: prefer an
    unbottled copy). `docs/research/choice-copy-options.md` Q4 stays open.
- **Rest and event options:** their enumerators.

### 2.4 New engine state

Under R2, the shop's card removal and the campfire's Smith and Toke become
deck choices that can be cancelled: a `PendingDeckChoice` with a `cancellable`
flag and a shop or campfire source.

- **Opening:** the Purpose action or the rest option opens the grid. Nothing
  is paid or used yet.
- **Answering:** CardSelect applies what the methods do today
  (`buy_card_removal`, `rest_smith`, `rest_toke`).
- **Cancelling:** Decline closes the grid and returns to the shop or
  campfire, as StS's cancel button does.

### 2.5 Tests

- **Per-screen unit tests on constructed states:** each screen's legal set,
  that each action does what its method does, and that a refused action
  changes nothing.
- **A fuzz test over seeded runs.** For every seed:
  - every state before the end has at least one legal action;
  - every legal action applies;
  - a sample of illegal actions is refused and changes nothing;
  - every run ends within v2-spec §12's 10,000 steps;
  - the same seed and action sequence reproduce the same run.
- **The fuzz agent:** uniformly random outside combat. In combat it mixes
  random play with "play everything playable, then end the turn", so that runs
  reach the later floors. The invariants above hold whatever the agent does,
  so the test depends on no particular draw (CLAUDE.md, rule 3).

### 2.6 Questions for Rob

**R1. Picking a potion.** Nothing in the action space claims a potion from a
reward screen or buys one at a shop.

- **(a) A new 33-action PotionSelect block, appended last.** Recommended.
  Like CardSelect, what it means comes from the screen: on a reward screen it
  claims the potion, and in a shop it buys it. A potion reward screen covers
  the shop (`shop_is_covered`), so the two never meet.
- **(b) Reuse PotionDiscard's indices** with a meaning set by the screen.
  Rejected, because discarding is legal on the same screens, so the indices
  would collide.

**Ruled (a).** Rob: the actions are legal in the shop, or on a potion reward
when a slot is free. A shop potion is likewise legal only with a free slot,
since `buy_potion` refuses on a full belt, as StS's shop does.

**R2. Grids that can be cancelled.**

- **(a) Model the shop's card removal, Smith and Toke as deck choices that
  can be cancelled, with Decline as the cancel.** Recommended. Decompiled
  `ShopScreen`, `CampfireSmithEffect` and `CampfireTokeEffect` open their grid
  with `canCancel = true`.
- **(b) Answer each in one action**, as the methods do now. This would need
  a separate CardSelect meaning per purpose, which is the collision v2-spec
  §6.1 exists to avoid.

Every other grid stays uncancellable (Neow's `canCancel = false`, and the
Bottled relics' and events' grids).

**Ruled (a).**

**R3. The Purpose block is 6 actions, and the run uses one of them.**

v2-spec §6.1 listed buy, remove, smith and transform as purposes, but the game
resolves most of them without a purpose action:

- buying a card is one click on the card;
- Smith and Toke are rest options (R2);
- Neow and the events choose through their own menus.

That leaves the shop's card-removal service as the only purpose to choose.

- **(a) Shrink the block to 1 action, "open card removal".** Recommended. It
  moves TakeMaxHp, Decline, NeowBlessing and OpenChest down by 5: 8,633 actions
  become 8,628, and 8,661 with R1's block. Nothing has trained on the v2
  layout, so renumbering costs nothing now, and that stops being true once
  training starts.
- **(b) Keep 6, with 5 indices that can never be legal.** v2-spec §5.1 rule 5
  rejects dead indices, which is why Recall has no rest action.

**Ruled (a).**

**R4. The same item twice on a shelf.** The Courier's restock does not check
the rest of the shelf, so two slots can sell one card or potion at different
prices (say one is on sale). One action names both.

- **(a) Buy the cheapest.** Recommended. The two are the same item, and a
  human would not pay more.
- **(b) Buy the first slot.**

**Ruled (a).**

### 2.7 As built (step 1, 2026-11-28)

**Files.**

- `src/run_loop.{h,cc}`: `run_legal_actions`, `run_valid_actions`,
  `run_apply_action` and `printed_cost_column`.
- `RunState`, for R2:
  - `DeckChoiceService` and `PendingDeckChoice::service`, which mark a grid as
    one that can be cancelled;
  - `cancel_deck_choice`;
  - `open_card_removal` with its test `can_open_card_removal`, `open_smith`
    and `open_toke`.
- `RunState::leave_campfire` (see below).
- 18 decision methods (`choose_path`, `buy_card`, `rest_smith`, …) now return
  whether they applied. The fuzz test relies on that to catch a mask that lights
  something the engine refuses.
- The layout:
  - Purpose is 1 action (R3);
  - PotionSelect is 33 actions, appended (R1);
  - `kTotalActions` is 8,661;
  - Python gets `ActionBlock.PotionSelect` and `POTION_SELECT_BLOCK`.

**What Decline means, by the screen on top:**

| screen | Decline |
|---|---|
| a grid that can be cancelled | cancel it: back to the shop or campfire, nothing spent |
| a card reward | skip it |
| potions only, in a shop (Cauldron) | close the screen over the shelves |
| potions only, anywhere else | Proceed: leave the room, unclaimed potions with it |
| the shop | leave |
| a campfire with nothing usable | leave (below) |
| a closed chest | leave it closed (`treasure-room.md`) |

**Two engine corrections, found while building it.** Both come from the
decompiled game.

1. **Toke's usable rule.** `PeacePipe.addCampfireOption` makes Toke usable
   while `getGroupWithoutBottledCards(getPurgeableCards())` is not empty.
   `rest_options` offered it whenever the deck was not empty, which would open
   an empty grid.
2. **A campfire with nothing usable.** `CampfireUI.initializeButtons` marks the
   room complete when no option is usable, so the player walks on. Before this,
   such a campfire stranded the run. It is reachable: Coffee Dripper from Neow,
   no other campfire relic, and nothing left to upgrade. Decline leaves it.
   The layout has no separate proceed action, and Decline is the one that
   serves as proceed everywhere else (the table above), so it serves here too
   (Rob, 2026-11-28).

**Tests:** 31 in `tests/test_run_loop.cc`.

- The per-screen tests build their states.
- `RunLoopFuzz` plays seeds 1–150 through the action space. It asserts that
  every state has a legal action, that every legal action applies, that a
  random illegal action is refused and changes nothing, that every run ends
  within 10,000 steps, and that a replay reproduces the run.

The coverage, measured with the same agent (scratchpad `fuzz/cover.cc`,
session 68fe42ba):

- 48 of the 150 runs reach floor 15, where the floor-count win stood in for
  the boss until #8. The other 102 die, 36 of them on floor 6.
- Every action block is used except TakeMaxHp and OpenChest, which need Singing
  Bowl or Cursed Key; unit tests cover both.
- Runs average 115 steps, with a maximum of 233. That describes this aggressive
  agent, not a human's or a policy's run, so it is not v2-spec §2's episode
  length.

**Mutation check:** 27 mutations, all caught (scratchpad `sts22/mut9.py`,
session 68fe42ba). The first run missed one: the reward screen placed above an
open grid. That state is reachable, since an elite that drops a Bottled relic
opens its grid while the card reward waits. `AGridCoversARewardScreen` now
catches it.

**Not yet:** the observation, reward and Python surface (steps 2–4), and
bosses (#8).

## 3. Steps 2–4: what each will need

### 3.1 Step 2: the observation

Designed in §4.

### 3.2 Step 3: reward and the step cap

`run-reward.md` (accepted 2026-08-03) fixes the shape. To settle:

- the coefficients' defaults;
- what a floor counts as while the floor-count win stands in for the boss
  (#8);
- logging every truncation (§12).

### 3.3 Step 4: the Python surface

- `RunEnv` mirrors `CombatEnv`: `reset(seed)`, `step(action)`,
  `action_mask()`, `clone()`, and a zero-copy observation.
- Bound with pybind11, plus a Gymnasium `RunEnv` wrapper in `python/minispire`.
- Its layout is versioned, as v2-spec §10.4 requires.
- The v1.0.0 `MinispireEnv` (one fight) stays.

## 4. Step 2: the observation

### 4.1 The recount

`CombatEnv` emits 4,111 floats today (`CombatEnv.OBS_SIZE`). The block sizes
below were printed from the compiled constants (scratchpad `obs/count.cc`,
session 68fe42ba):

| block | floats | contents |
|---|---:|---|
| player | 53 | 9 base (HP, Max HP, block, energy, energy per turn, three counters, gold) + 44 status (7 debuffs, 37 powers) |
| enemies | 235 | 5 slots × 47 (3 + 14 status + 7 intent + 23 kind) |
| piles | 2,430 | 9 planes × 270: hand, draw, discard, exhaust, and 5 hand cost planes. (2,439 once Burn+ made it 271 types; 6,504 since #29, 24 planes × 271: each pile's 5 cost planes, `pile-costs.md`.) |
| turn | 1 | |
| choice | 1,358 | 8 header + 270 option slots × 4 + 270 staged. (1,363 once Burn+ made it 271 types; 1,634 since #43, with 271 queued, `queued-cards.md`.) |
| potions | 34 | 33 counts + the belt's slots |
| **total** | **4,111** | |

v2-spec §5.2 was sized on v1.0.0's 1,772-float combat prefix. Here is each of
its rows today:

| §5.2 row | now |
|---|---|
| 1–4 player, enemies, piles, turn | in the prefix, at 53, 235, 2,430 and 1 |
| 5 phase (8) | run-only, unchanged |
| 6 run scalars (6) | gold is in the player block, and the potion count and slots are in the potion block, so 3 are left: floor, removal price, removal used |
| 6b event parameters (4) | 10, re-sized as `events.md` §6 found (E10): + We Meet Again's gold, Scrap Ooze's damage and chance, Dead Adventurer's elite (one-hot of 3) |
| 7 master deck, 10 bottled (270 each) | run-only, unchanged |
| 8–9 relics and counters (140 each) | **in the prefix.** The 2026-09-14 ruling puts the blocks a fight shows ahead of the run-only ones, so `CombatEnv` gains them too |
| 11 potions (33) | in the prefix already |
| 12–15 map (1,162) | run-only, unchanged |
| 16 boss (3) | added with #8: "blocks are added as their data sources land" (2026-09-14) |
| 17 current event (25) | run-only, unchanged |
| 18 pending purpose (~6) | O3 |
| 19 offer prices (443) | the shop shelf; O3 and O5 settle the rest |
| 20 Neow (23), 21 closed chest (3) | run-only, unchanged |
| *(none)* the combat choice block (1,358) | built after §5.2 was written (Stage 4c). §5.2's "stretch blocks 18 and 19" leaning was never built |

### 4.2 Proposed layout

With every recommendation below taken:

| part | block | floats |
|---|---|---:|
| prefix (`CombatEnv`) | today's six blocks | 4,111 |
| | relics held | 140 |
| | relic counters (O2) | 140 |
| run-only | phase | 8 |
| | run scalars: floor, removal price, removal used | 3 |
| | event parameters | 10 |
| | master deck | 270 |
| | bottled cards | 270 |
| | map: node types, edges, visited, column | 1,162 |
| | current event | 25 |
| | event options on screen (O6) | 56 |
| | queued card rewards (O4) | 64 |
| | shop shelf: card, relic and potion prices at `cost + 1` | 443 |
| | potion rewards waiting | 33 |
| | Neow's blessings | 23 |
| | the closed chest | 3 |
| **total** | | **6,761** |

That is 3.82× v1.0.0's 1,772. The prefix is 4,391, and `CombatEnv` grows by
the 280 relic floats. (Bosses step 1 added 8: the Slime Boss's enemy kind,
5, and block 16, the boss, 3; 6,769 and `LAYOUT_VERSION` 2, `bosses.md` §8.
Step 2 added 27, all in the prefix: 6,796 and version 3, §9. Step 3 added 17,
all in the prefix: 6,813 and version 4, §10. #29 added 4,065, all in the prefix: the cost planes of the draw, discard and exhaust piles, 10,878 and version 5, `pile-costs.md`. #43 added 271, all in the prefix: the choice block's queued plane, 11,149 and version 6, `queued-cards.md`. The prefix is now 8,773.) (Drafted at 8,047, with the sale tag and O4 at 1,080.)

Not asked again, because it is already settled:

- the prefix order (2026-09-14);
- the map encoding (§5.3–5.4, ratified);
- potions as a count vector (§5.6);
- bottled cards in one plane (§5.7);
- relic order unobserved (§5.8);
- `cost + 1` for offers (§5.9);
- `?` rooms staying `?` and the draw-pile order hidden (§5.10);
- every queued reward observed (O3, 2026-11-25).

Potion rewards get their own block because Cauldron's free potions can sit
over a shelf that sells the same potions, and one block would collide.

### 4.3 Questions for Rob

**O1. The prefix outside a fight.** What do the combat blocks hold on the map,
in a shop, and so on?

- **(a) The player block carries the run's HP, Max HP and gold, and the potion
  block the belt.** Recommended. A human sees all four in the top bar at all
  times. The combat-only player fields, the enemies, piles and turn are zero,
  and the choice block holds the run's card screens (O3). This is why the run
  scalars need no HP, gold or potion fields.
- **(b) The whole prefix is zero outside a fight**, and the run scalars repeat
  HP, Max HP, gold and the belt. This duplicates them in a fight.

**Ruled (a)** (Rob, 2026-11-28).

**O2. Relic counters, and relics used up.** The counter plane is "the number
on the icon, 0 where none". Lizard Tail, Matryoshka, N'loth's Hungry Face and
Neow's Lament grey out when spent (counter −2), and show no number then.

- **(a) −1 in the counter plane for a spent relic.** Recommended. An icon
  shows a number or is grey, never both, so one float per relic is lossless.
- **(b) A third 140-wide plane, "used up".** +140 floats.

**Ruled (a).**

**O3. The run's card screens (a card reward, a deck grid, Smith and the other
service grids).**

- **(a) Reuse the combat choice block.** Recommended.
  - The header's kind gets the run's screens: card reward, and each grid
    purpose (bottle, remove, transform, transform-and-upgrade for Astrolabe,
    upgrade, offer, store, duplicate).
  - `is_optional` marks a reward or a grid that can be cancelled, and
    `picks_left` with the staged plane covers Neow's and Astrolabe's
    multi-pick grids.
  - "Choose a card from a list" then has one encoding in and out of a fight.
    §5.2's block 18 is dropped, since the kind says what the grid is for.
- **(b) §5.2's plan:** mark offered cards in block 19 at `cost + 1`, and say
  why in block 18. It has no staged picks and no "may stop" flag, so it would
  need more blocks for the multi-pick grids.

**Ruled (a).**

**O4. Queued card rewards.** At most 4 wait behind the one on screen: Orrery
rolls 5, and Prayer Wheel's second makes 1.

- **(a) 4 slots × a 270 multi-hot, in roll order.** Recommended. Each reward
  stays its own group, which matters because one card is taken per reward.
  1,080 floats, nearly all zero; size is the price of parity (§1).
- **(b) One 270 count over all of them.** 270 floats, but it loses which cards
  come together.

**Rob asked whether 4 × 270 is needed, or rewards shown one at a time.**

- **Showing one at a time hides rewards a human sees.** StS lists every reward
  on one screen (the 2026-11-25 ruling). It also matters for the decision: with
  Orrery's five, whether to take a card from this reward depends on what the
  later ones offer.
- **(c) Counter-proposal: the choice block's own slot format.** Recommended
  over (a).
  - 4 rewards × up to 4 cards × 4 floats (occupied, card id, damage, cost
    column) = **64 floats**.
  - A reward holds at most 4 cards: 3, plus Question Card's one.
  - It keeps each reward a group, and it is the encoding the reward on screen
    already has under O3, so the agent reads every card offer one way.
  - Out of a fight the damage and cost are the card's printed ones.

**Ruled (c)** (Rob, 2026-11-28).

**O5. The shop's sale tag.** One shelf card is on sale. `ShopItem` already
keeps the tag as state, because a player sees it and it cannot be inferred
from the price.

- **(a) Observe it: a 270 one-hot of the sale card.** Recommended under §1.
- **(b) Leave it out.** The price already says what the sale does to the
  decision. −270 floats.

**Ruled (b)** (Rob, 2026-11-28). The tag is visible but tells a player nothing
the price does not: it says the price was halved, and a card's rarity is fixed
by its id. **This is the observation's one deliberate omission of something a
human sees** (observation-space.md §1).

**O6. Event options on screen.** Nothing observes which options an event is
showing, and the mask is not an observation: the value head never sees it
(§5.9). Which options a screen shows follows from rules the agent would
otherwise have to work out:

- Wing Statue offers Destroy only with a 10-damage attack in the deck.
- We Meet Again offers each gift only if it rolled one on entry.
- Golden Idol replaces its first screen with the trap's three options.

- **(a) A 56 multi-hot of the options on screen.** Recommended.
- **(b) Nothing.**

**Ruled (a).**

**O7. #29 and #43**, the two open gaps in the combat observation: per-copy
costs in the draw, discard and exhaust piles, and cards waiting in the card
queue during a choice.

- **(a) Keep them as their own tasks**, decided separately. Recommended. They
  change `CombatEnv` for its own reasons, and #29's cost depends on a
  representation question that is not the run's.
- **(b) Fold them into step 2.**

**Ruled (a).** #29 and #43 stay open tasks of their own.

**O8. Raw or normalized values.** `CombatEnv` emits raw values (ROB-40, as
v1.0.0 shipped). v2-spec §5.4, ratified later, says each block is normalized by
a fixed constant published beside the offsets, and §10.3 treats raw as an
optional mode.

- **(a) Raw values in the buffer, with the fixed constants published beside
  the offsets.** Recommended. `CombatEnv` and the run obs then agree, and a
  wrapper or the researcher applies the constants (principle 3).
- **(b) Normalize in C++** for the run obs, and add a raw mode later.
- **(c) Normalize both**, which changes `CombatEnv`'s values.

**Ruled (a).**

### 4.4 Tests (planned)

- **Each block's offset:** `static_assert`ed against its writer, as
  `kTurnObsIndex` is (§5.4).
- **Construct-and-check per block:** a built state, then the floats expected.
  For example, a shop with two copies of one card shows the cheaper price, and
  a spent Lizard Tail reads −1.
- **The prefix:** in a fight, the run obs's first 4,391 floats equal
  `CombatEnv`'s for the same state.
- **Fuzz:** every step of the step-1 fuzz runs writes an observation that is
  finite, and the same seed and actions give the same observation.
- **Parity:** a `?` node reads `Unknown` after generation, and the draw pile's
  order does not change the observation.

### 4.5 What a relic's icon shows (block 9, O2)

The counter plane holds what the icon shows (`relic_icon`, `relic.h`):

- the number drawn on it;
- −1 while it is greyed out;
- 0 when it shows neither.

StS draws `counter` when it is above −1 and greys the icon through
`grayscale` (`usedUp()` sets both). The engine's `HeldRelic::counter` is its
own bookkeeping, and is not always the number drawn.

**Source.** All 188 decompiled relic classes were fetched and read for
`counter`, `grayscale` and `usedUp()`; code search had found only 30 of them.
32 classes use one of the three. Circlet and Inserter are not among the 140,
and `NlothsMask` is N'loth's Hungry Face, which leaves 30:

| kind | relics | the icon |
|---|---|---|
| charges, then spent | Matryoshka, N'loth's Hungry Face, Neow's Lament, Wing Boots, Lizard Tail, Maw Bank | the number, then grey at −2 |
| | Omamori | the number, then grey at 0 (`setCounter(0)` is its `usedUp()`) |
| run-long counters | Girya, Happy Flower, Incense Burner, Ink Bottle, Nunchaku, Pen Nib, Sundial, Tiny Chest | the number, in and out of fights |
| | Du-Vu Doll | the master deck's curses (the engine keeps no counter) |
| per-fight counters | Kunai, Shuriken, Ornamental Fan, Letter Opener, Pocketwatch, Velvet Choker | the number in a fight; nothing outside one (`onVictory` sets −1) |
| | Stone Calendar, Horn Cleat, Captain's Wheel | the turn count from 1 in a fight, grey once it fires (after turn 7, from turn 2, from turn 3); nothing outside |
| grey for the room | Anchor, Fossilized Helix | grey from the fight until the next room (`justEnteredRoom`) |
| | Centennial Puzzle | grey from when it draws until the next room |
| a glow | Ancient Tea Set | no number; 1 while armed, when it glows |

Every other relic shows 0.

**Where the engine's counter is not the icon:**

- Captain's Wheel and Horn Cleat count down (`3 − turn`, `2 − turn`).
- The per-fight counters keep their last value after a fight.
- Omamori's 0 means spent.
- Stone Calendar and Du-Vu Doll keep no counter.
- Ancient Tea Set's 1 is a flag.

Each case is tested against the engine's value, not against StS's
(`tests/test_relic_obs.cc`).

**Context.** `relic_icon` needs four things beyond the relic: whether a fight
is on, the turn, the master deck's curses, and whether a fight has happened in
this room. `CombatEnv` sets them from its fight: always in one, with the
curses counted over the four piles, where every master-deck card is during an
Act 1 fight. The run observation sets them from the run, which needs one new
field: a fight has happened in this room. `enter_room` clears it.

### 4.6 As built (step 2, 2026-11-28)

**Two commits.**

1. **The prefix** (`CombatEnv`):
   - the relic blocks (held, and `relic_icon`'s plane, §4.5) are appended
     after the potions, so no earlier offset moved: 4,111 → 4,391;
   - `CombatEnv::write_obs` is now static, for any `CombatState`, and
     `write_relic_obs` writes the relic blocks alone;
   - Python gets `RELIC_OBS_INDEX` and `RELIC_OBS_SIZE`.
2. **The run observation:** `src/run_obs.{h,cc}`, `RunObs::write`, 6,761
   floats.
   - Every offset is a constant chained from the one before it, and the total
     is pinned by a `static_assert`.
   - `RunState` gains two fields: `path`, the column of each floor walked
     (block 14 is this path), and `fought_in_this_room` (§4.5), which
     `begin_combat` and `begin_event_combat` set and `enter_room` clears.

**Choices made while building it:**

- **The choice block's run kinds are `RunScreenKind`, encoded at
  `kNumChoiceKinds` (14) + the ordinal**, so they never collide with a combat
  `ChoiceKind`, and the combat enum is untouched.
- **A grid's source pile is 5, the master deck**, after the combat piles 0–4.
  A card reward's is 4, generated, as Discovery's is.
- **A relic's transform is Astrolabe's**, which upgrades, so a Transform grid
  opened by a relic is `TransformAndUpgrade`. Neow's and the events' are
  `Transform`.
- **The HP amounts (6b slots 0 and 1) are written for whichever event set
  them.** Every assignment in `begin_event` is a number an option states, and
  that includes Mushrooms' heal, which §5.2.1's list missed.
- **The shelf is written whenever the run is in a shop**, including while
  Orrery's or Cauldron's screen covers it. The choice block or the
  potion-rewards block shows the covering screen. The shelf is unchanged
  underneath, and a player has just seen it.
- **The normalisation constants (O8) land with step 4**, where the offsets
  reach Python. This step publishes the offsets in C++.

**Tests:** 12 in `tests/test_relic_obs.cc` (§4.5) and 26 in
`tests/test_run_obs.cc`.

- **Layout:** the prefix is `CombatEnv`'s, and the total is 6,761.
- **Prefix:** in a fight it equals `CombatEnv::write_obs` of the run's fight.
  Out of one it holds HP, Max HP, gold, the belt and the relics, with zeros
  elsewhere.
- **Card screens:** a reward, a forced grid over a reward, a cancellable
  grid, a multi-pick grid's staged card, and Astrolabe's kind.
- **Each run-only block**, on a built state.
- **Parity:** a `?` entered still reads `Unknown` (§5.10 rule 1), and a
  reordered draw pile gives the same observation (rule 2).
- **Fuzz:** 40 seeded runs. Every observation is finite, a fight's prefix
  equals the combat observation, and a replay gives the same final
  observation.

**Mutation check:** 12 of 12 for the prefix (scratchpad `sts22/mut9a.py`)
and 29 of 29 for the run observation (`sts22/mut9b.py`, session 68fe42ba).
The first run of the second missed two, each a test that held for the wrong
reason:

- **The entered `?` showing its resolved type.** The test's `?` became an
  event, which the engine records as `Unknown`, so the mutation wrote the same
  value. Tiny Chest now forces a chest.
- **The shelf showing the last copy instead of the cheapest.** The test's last
  copy was the cheapest. It now has three copies whose cheapest, first and last
  differ.

## 5. Step 3: the reward and the step cap

`run-reward.md` (accepted 2026-08-03) fixes the shape, and v2-spec §12 the
cap. Settled, and not asked again:

- **The reward is** `terminal(win/loss) + γ·Φ(s′) − Φ(s)`, with
  `Φ(s) = α·floors_cleared + β·hp/HP_REF` and `HP_REF = 80`, a constant (the
  2026-08-13 correction).
- **Φ is 0 at a terminal state**, or the telescoping does not hold.
- **The shaping γ is the learner's.** It is a constructor parameter.
- **α, β, γ and the win and loss rewards are constructor parameters.**
  `α = β = 0` is pure win/loss, with no separate code path.
- **The raw, unshaped reward is reported beside the shaped one**, and every
  evaluation uses the raw one (§5 there).
- **Floors are counted flat.**
- **The cap is about 10,000 steps.** Reaching it is a truncation, not a
  termination, and every truncation is logged.

### 5.1 Questions for Rob

**S1. Where step 3 lives.** The reward and the cap both need a `step()`, and
the env surface was step 4's.

- **(a) Step 3 builds a C++ `RunEnv`.** Recommended. It mirrors `CombatEnv`:
  `reset(seed)`, `step(action)`, the observation and mask buffers, `reward()`,
  `raw_reward()`, `terminated()`, `truncated()` and `clone()`. It throws on an
  illegal action, as `CombatEnv` does. Step 4 is then the bindings, the
  Gymnasium wrapper and the normalisation constants.
- **(b) Step 3 is pure functions** (`potential`, `shaped_reward`), and the env
  and cap wait for step 4.

**S2. When a floor counts as cleared.**

- **(a) When its room is left.** Recommended. On the map after floor f's room,
  `floors_cleared` is f. Inside floor f's room (a fight, a shop, a reward
  screen) it is f − 1, and at Neow 0. The shaping then pays for finishing a
  room, which is what "cleared" says.
- **(b) When its room is entered** (`floors_cleared = floor`). This pays on
  walking into a fight before it is fought. Potential-based shaping keeps the
  optimum either way, but (b) pays for something not yet done.

**S3. Defaults.** run-reward.md §7.2 asks only that the terminal reward
dominate.

- **(a) γ = 0.999, α = 0.04, β = 0.2**, with ±1 at the end. Recommended.
  - γ is §5.1's floor for a run-scoped episode.
  - Φ peaks just before the last room is left, at 14 floors cleared:
    14 × 0.04 + 0.2 × hp/80 ≈ 0.76 at 80 HP, or 0.84 at 110.
  - So Φ stays below the win reward, and the winning step's reward
    (`+1 − Φ`) stays positive.
  - The per-step drift inside a floor, `(γ − 1)·Φ`, is under 0.001.
- **(b) α = β = 0**, pure win/loss, with the shaping opt-in.

**S4. A fight inside a run pays nothing of its own.**

- **(a) Recommended.** `RunEnv`'s reward is only the run's terminal and the
  shaping. `CombatEnv`'s per-fight ±1 and `hp_reward_coeff` stay v1.x-only,
  as v2-spec §7.1 expected ("almost certainly"). A won fight already raises Φ
  through the floor term once its room is left, and HP lost in it lowers Φ as
  it happens. Φ reads the live HP in a fight and the run's HP outside one.
- **(b) Keep a per-fight bonus.** It would pay many times per run for
  something that is not the objective.

**S5. The cap.**

- **(a) 10,000 applied actions, a constructor parameter.** Recommended.
  `truncated()` becomes true there, `terminated()` stays false, and `RunEnv`
  counts its truncations so step 4's wrapper can warn on each. v2-spec §12
  calls a truncation a bug report, not a routine outcome.
- **(b) No cap in C++, only in the wrapper.** Then a C++ caller (MCTS
  rollouts) could hang.

**Not questions, recorded so they are visible:**

- **Until bosses (#8), "won" was the floor-count stand-in.** Leaving floor
  15's room ended the run as a win, so +1 meant "reached the top". Since #8
  step 3 (2026-11-29) the boss's death earns it; the reward's form is
  unchanged.
- **A Smoke Bomb escape ends the fight, not the run.** It pays nothing.
- **`reset(seed)` starts at Neow**, as v2-spec §2 says.

### 5.2 As built (step 3, 2026-11-28)

- **The env:** `src/run_env.{h,cc}`: `RunEnv`, with `RunRewardConfig`
  (α 0.04, β 0.2, γ 0.999, ±1), `floors_cleared`, `potential`, the step cap
  and a truncation count.
- **Tests:** 16 in `tests/test_run_env.cc`, including that the shaping
  telescopes over 20 played runs (the discounted shaped return equals the
  discounted raw return − Φ(s₀), within 1e-3), and that α = β = 0 is pure
  win/loss.
- **Mutation check:** 17 mutations, all caught (scratchpad `sts22/mut9c.py`,
  session 68fe42ba). Planning it found two gaps, filled before the run:
  - nothing tested the loss reward, because the played-run tests compare the
    env's reward with its own raw reward, so a wrong loss value moves both;
  - nothing tested a run that ends on the cap's own step, which is a
    termination, not a truncation.

  Those two tests are the only ones that catch M7 and M12.

**Is 10,000 steps enough? (Rob, S5)** Measured over 300 seeds for each of four
agents (scratchpad `fuzz/length.cc`, session 68fe42ba):

| agent | reached the top | longest run | longest fight | most fights in a finished run |
|---|---:|---:|---:|---:|
| aggressive | 111 | 222 | 47 actions | 11 |
| greedy | 126 | 243 | 50 actions | 13 |
| uniform | 5 | 118 | 41 actions | 8 |
| turtle (plays Skills, attacks 10%) | 0 (best: floor 7) | 704 | **635 actions, 185 turns** | — |

No run was truncated. The finishing runs use at most 243 steps, 41× under
the cap. The turtle shows that a defensive policy can drag one fight past
600 actions. A run of 13 such fights would come to about 8,300 steps, under
the cap but only by about 1.2×. **For Rob:** 10,000 holds for everything
measured, but a trained defensive policy is the case to watch. Truncations are
counted, so one would show up.

**Re-measured with the bosses (2026-11-29, #8 step 3).** Same program, same
seeds; a win now means killing the boss on floor 16:

| agent | won | longest run | longest won run | longest fight | most fights in a won run |
|---|---:|---:|---:|---:|---:|
| aggressive | 7 | 255 | 218 | 70 actions | 12 |
| greedy | 16 | 282 | 255 | 73 actions | 12 |
| uniform | 0 | 140 | — | 41 actions | — |
| turtle | 0 (best: floor 7) | 704 | — | 635 actions, 185 turns | — |

No run was truncated. The longest fights grew from about 50 actions to about
70, which is the boss. The worst case becomes 14 fights (13 and the boss); at
the turtle's 635 actions each that is about 8,900 steps, 1.12× under the cap.
No stalling agent reached a boss, so a stalled boss fight is not measured.

## 6. Step 4: the Python surface

### 6.1 Why the observation needs scaling at all

Rob asked (2026-11-28) for this to be set out again before any constants are
chosen.

**The problem.** The buffer is raw (ROB-40; O8). Floats of very different
sizes sit side by side:

- one-hots and flags are 0 or 1;
- HP is around 80, block can reach 50, and gold can approach 1,000;
- shop prices run to about 300;
- the choice block's card ids are ordinals up to 270.

A network's first layer multiplies each float by a weight and sums them. With
raw inputs, the big floats dominate both that sum and the gradients:

- the network treats a 1-gold change as weighing about as much as a whole
  one-hot;
- one learning rate cannot suit a float on the scale of 1,000 and another on
  the scale of 1 at once;
- standard weight initialisation assumes inputs of about unit size.

Training is then slower and less stable, or fails. v2-spec §5.5 calls this
the scale mismatch. It is the one real cost of count vectors beside large
scalars.

**The two ways to scale, and why fixed constants:**

- **Running statistics**, which is what SB3's `VecNormalize` does to
  observations: it subtracts a running mean and divides by a running standard
  deviation. It adapts, but the same state then gives a different observation
  depending on how long training has run, and it differs between runs and
  between algorithms. That breaks the like-for-like comparison M3 exists for,
  and a saved policy needs its statistics saved alongside it.
- **A fixed constant per float**: divide HP by 100, gold by 1,000, and so on.
  The same state always gives the same observation, and the constants are
  published, so anyone can check them (v2-spec §5.4, §10.4).

**The trap to avoid: never divide by a value that varies.** run-reward.md
records the bug: HP divided by the *current* Max HP made gaining Max HP lower
the value. The same mistake in the observation would make "50 HP" read
differently depending on Max HP. That is why the constants are fixed and not
per-state.

**What O8 already settled:** the C++ buffer stays raw, the constants are
published beside the offsets, and the choice to apply them is left to the
user (principle 3: the environment takes no position on the algorithm). Open
now: what each constant is (N1), and whether the Python wrapper applies them by
default (N2).

### 6.2 The surface

The pattern is `CombatEnv`'s:

- **`_core.RunEnv`:**
  - `reset(seed) → (obs, info)` and
    `step(action) → (obs, reward, terminated, truncated, info)`;
  - `action_mask()`, `obs()` and `clone()`;
  - the zero-copy views `CombatEnv`'s bindings already use;
  - the reward parameters as constructor arguments (`floor_reward_coeff`,
    `hp_reward_coeff`, `gamma`, `win_reward`, `loss_reward`, `step_cap`);
  - every `RunObs` offset and size, published as a constant.
- **`info`** on every reset and step: `raw_reward`, `phase`, `floor`,
  `outcome`, `steps` and `truncations`. Every evaluation reads `raw_reward`
  (run-reward.md §5).
- **`minispire.MinispireRunEnv`**, a `gym.Env` registered as
  `MinispireRun-v0`:
  - `Box(-inf, inf, (6761,))` observations, `Discrete(8661)` actions;
  - `action_masks()` for MaskablePPO;
  - an unseeded `reset()` draws its seed from `np_random`, as `MinispireEnv`
    does.
- **`MinispireEnv` (one fight, v1.0.0) is unchanged**, apart from N2.

### 6.3 Questions for Rob

**N1. The constants.**

- **The rule (recommended):** divide each float by a round number near its
  Act 1 maximum, so typical values fall within about [0, 1]. Nothing is
  clipped, so a rare larger value is still seen. One-hots and flags keep 1.
  Ordinal ids divide by their vocabulary.
- **Proposed:**

| floats | constant |
|---|---|
| HP, Max HP | 100 |
| block (player and enemy) | 100 |
| energy, energy per turn | 10 |
| the three per-fight counters (HP losses, Combust casts, cards played) | 10 |
| gold | 1,000 |
| status stacks (player and enemy) | 10 |
| enemy HP | 250 (the largest Act 1 boss) |
| intent damage | 50 |
| pile and cost-plane counts, master-deck counts | 10 |
| turn | 20 |
| choice header kind | 23 (14 combat kinds + 9 run kinds) |
| choice header source pile | 5 |
| card ids (choice, queued rewards) | 270, so "no card" (270) reads 1.0 |
| copies, picks left, staged counts | 5 |
| slot damage | 50 |
| slot cost column | 4 |
| potion counts, belt slots | 5 |
| relic icon numbers | 10 (Pen Nib, Nunchaku and Ink Bottle reach 9) |
| floor | 15 |
| removal price | 200 |
| event HP amounts | 100 |
| event gold | 100 |
| Dead Adventurer's searches | 3 |
| Scrap Ooze's damage | 10 |
| Scrap Ooze's chance | 100 |
| shop prices (+1) | 300 |
| potion rewards waiting | 5 |
| every one-hot, multi-hot and flag (phase, kinds, map, event, relics held, Neow, chest, …) | 1 |

- **The one judgment call is the ordinal ids.** Divided by 270, a card id
  becomes a number in [0, 1] whose size means nothing: card 137 is not "half"
  card 270. That is equally true raw. A researcher who wants card embeddings
  reads the raw ids (N2's raw mode) and looks them up; the scaled form is only
  so that a plain MLP is not handed values near 270.

**N2. Who applies them.**

- **(a) `MinispireRunEnv(normalize=True)` by default**, dividing by the
  published constants. `normalize=False` gives the raw buffer, which is
  §10.3's raw mode. Recommended: the run env is new, and a default that
  trains sensibly with SB3 out of the box matters more there.
  `MinispireEnv` gains the same option with default `False`, so v1.0.0's
  behaviour is unchanged.
- **(b) Raw by default in both**, with the constants published only.

**Ruled (a).**

**N3. Logging truncations.**

- **(a) `warnings.warn` on every truncation**, plus `info["truncated_by_cap"]`.
  Recommended. v2-spec §12 calls a truncation a bug report, so it should be
  hard to miss.
- **(b) Only the info key and the count.**

**Ruled (a).**

**N4. The layout version (v2-spec §10.4).**

- **(a) Publish `LAYOUT_VERSION`**, start it at 1, and report it in `info` at
  reset. A test pins a digest of every observation and action offset and size,
  so changing the layout without bumping the version fails a test.
  Recommended.
- **(b) The package version only.**

**Ruled (a).** N1's rule and table were also ruled as recommended.

### 6.4 As built (step 4, 2026-11-28)

**What was built:**

- **C++:**
  - `CombatEnv::obs_scale()` and `RunObs::scale()` give N1's per-float
    constants. The prefix's are `CombatEnv`'s, and bottled copies keep 1, as a
    flag would.
  - `kLayoutVersion = 1` (`run_obs.h`).
- **Bindings:**
  - `_core.RunEnv`: `reset`, `step`, `action_mask`, `obs`, `clone`, the reward
    parameters, every run-only offset, and the zero-copy views.
  - `_core.Phase`, `combat_obs_scale()`, `run_obs_scale()`, `LAYOUT_VERSION`.
  - `CombatEnv.GOLD_SLOT`, newly published so a test does not re-derive it.
- **Python:**
  - `minispire.MinispireRunEnv`, registered as `MinispireRun-v0`, and
    `RunTruncatedWarning`.
  - `MinispireEnv(normalize=False)`. The TUI's renderer still reads the raw
    observation.

**Tests:**

- `tests/test_layout.cc`: 3 tests. The version is pinned to an FNV-1a digest
  of every action block and observation offset and size, so a layout change
  fails until both are re-pinned together.
- `python/tests/test_run_env.py`: 11 tests.
- Gymnasium's `check_env` is not run, as for `MinispireEnv`: it steps with
  unmasked random actions, which a masked env refuses (`test_env.py`).

**Mutation check:** 8 mutations, all caught: 3 in the C++ scales and 5 in the
Python wrappers (scratchpad `sts22/mut9d.py`, session 68fe42ba). The first
run reported all five Python mutations missed. That was the harness: the C++
mutations had touched `src/`, so the stale-extension guard (#13) stopped
pytest before any test ran, which is the guard working. The extension was
rebuilt and the Python mutations re-run.

