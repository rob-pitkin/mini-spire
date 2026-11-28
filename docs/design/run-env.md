# The run environment (#9)

Status: **step 1 agreed (Rob, 2026-11-28: R1–R4 as recommended, §2.6).**
Steps 2–4 are outlined in §3 and get their own design rounds.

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
   v2-spec §12's 10,000-step truncation.
4. **The Python surface.** A C++ `RunEnv` like `CombatEnv`, its bindings and a
   Gymnasium wrapper.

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

- 48 of the 150 runs reach floor 15, where the floor-count win stands in for
  the boss (#8). The other 102 die, 36 of them on floor 6.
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

Rulings that will be needed:

- **The recount.** Under the prefix-layout ruling (v2-spec §5.2), the run
  observation is `CombatEnv`'s 4,111 floats plus the run-only blocks, and
  §5.2's table predates that.
- **Relics** (potion ruling U2): held relics and their counters are not in the
  combat observation, and a human sees them. This includes Lizard Tail's spent
  state and Sacred Bark's effect on the belt.
- **Queued card rewards:** every reward in `queued_card_rewards` is observed,
  not just the one on screen (Rob, 2026-11-25, `relic-effects.md` §6.31 O3).
- **Open obs gaps:** #29 (per-copy costs in the piles) and #43 (cards waiting
  in the card queue during a choice).
- **The open grid's purpose** (block 18): its values follow from R2 and R3.
- **Blocks 20 and 21:** Neow's blessings and the closed chest.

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
