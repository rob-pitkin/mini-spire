# What each pile copy costs, in the observation (#29)

**Status: agreed 2026-12-13 (Rob ruled on Q1–Q4, §7).** Option A, with
Corruption modelled as StS writes it (§4.1) rather than logged as a divergence.
Built in two steps: §4.1's cost model first, then the planes.

A human can open the draw, discard and exhaust piles at any point in a fight
and read each copy's cost off the card. The observation counts pile copies by
card type only; it has per-copy costs for the hand alone (the five cost planes,
relic-effects.md §6.28). Under observation-space.md §1 that is a defect: the
agent cannot see what a human sees.

## 1. Sources

Decompiled StS (`aeubanks/sts`): `DrawPileViewScreen`, `DiscardPileViewScreen`,
`ExhaustPileViewScreen` (`open`), `AbstractCard` (`renderEnergy`, `getCost`,
`freeToPlay`, `resetAttributes`, `clearPowers`, `makeStatEquivalentCopy`,
`tookDamage`), `Soul` (the arrival switch), `CardGroup` (`moveTo*`),
`ExhaustCardEffect`, `ApplyPowerAction` (the Corruption branch),
`CorruptionPower`, `ConfusionPower`, `AbstractPlayer.updateCardsOnDamage`,
`BloodForBlood`, `ShowCardAndAddToHandEffect`, `ShowCardAndAddToDrawPileEffect`,
`ShowCardAndAddToDiscardEffect`. Saved under scratchpad `s29/`.

The wiki does not describe the pile screens' cost display. Everything here
rests on the decompiled code.

## 2. What a human sees

**S1. The three screens.**
- The draw pile view shows the real card objects, sorted by rarity and type,
  then by name. The order is hidden unless the player holds Frozen Eye, which
  v2-spec excludes from the pool.
- The discard pile view shows the real objects, in pile order.
- The exhaust pile view shows a `makeStatEquivalentCopy` of each card, sorted.
  The copy keeps `cost`, `costForTurn`, `isCostModified` and `freeToPlayOnce`.

**S2. The number on each card.** `renderEnergy` draws `getCost()`: "X" for an
X-cost card, "0" when `freeToPlay()` (`freeToPlayOnce`, or a Watcher power not
in the pool), and otherwise `costForTurn`. Nothing is drawn for an unplayable
card (cost -2), nor for a Status or Curse, except Slimed and Pride. The number
is tinted when the cost is modified, which says no more than the number does.

**S3. Entering a pile resets the turn's cost.** When a card arrives in the
draw or the discard pile, `Soul` calls `clearPowers`, which calls
`resetAttributes` and sets `costForTurn = cost`. `ExhaustCardEffect` calls
`resetAttributes` for the exhaust pile. `freeToPlayOnce` survives all three. So
a pile copy shows 0 if it is free once, and otherwise its combat-layer cost
(`cost`).

**S4. The pile copies whose number differs from the printed cost:**
- **Blood for Blood**, the common one: each HP loss lowers the cost of every
  copy in the hand, discard and draw pile by 1 (`updateCardsOnDamage`, not the
  exhaust pile).
- **Snecko Eye**: Confusion writes its 0–3 roll into `cost` when a card is
  drawn, so every card that returns to a pile shows its roll. Reachable in
  Act 1 through Neow's boss-relic swap.
- **Madness** (0 for the combat), **Enlightenment+** (1 for the combat), and the
  cards **Chrysalis** and **Metamorphosis** make (0 for the combat).
- **Forethought**'s card at the bottom of the draw pile, free once (0).
- **Corruption**: §4.

A discount for this turn only (Infernal Blade's card, Enlightenment,
Discovery) is gone by S3 once the card reaches a pile.

## 3. What the engine has

The number is already there. `instance_effective_cost` returns, for any copy,
0 if `free_once`, else `turn_layer_cost`, which falls back to the combat layer
when the turn layer is unset. The engine resets the turn layer at every pile
entry (relic-effects.md §6.27: `move_to_discard`, `move_to_exhaust`, Warcry,
Forethought, and the turn-end reset over all piles). Blood for Blood's per-copy
drop follows `updateCardsOnDamage`, the exhaust pile excepted
(`record_hp_loss_event`). The renderer already reads it for every pile
(`CombatEnv::state_piles`). Only the observation leaves it out, and its comment
gives the wrong reason ("a card waiting in the draw pile shows no cost to the
player", combat_env.cc).

## 4. The one mismatch: Corruption in a pile

- **StS:** Corruption's `ApplyPowerAction` sets `cost` to 0 on every Skill in
  all four piles when it is applied. `CorruptionPower.onCardDraw` sets the
  turn's cost to 0 on each Skill drawn. A Skill generated into the hand later is
  zeroed too (`ShowCardAndAddToHandEffect`), but one generated into the draw or
  discard pile is not, and shows its printed cost there until drawn. Under
  Snecko Eye, Confusion's roll overwrites the 0 in `cost` on every draw, so a
  Skill that has been drawn shows its roll once it is back in a pile.
- **Engine:** `corruption_frees_skill` makes every Skill cost 0, in every pile.
- **Effect:** display only. Every such Skill costs 0 the moment it is drawn, in
  both. The pile number StS shows tells a human nothing about what the card will
  cost, and Corruption itself is in the observation.

### 4.1 Matching StS (Rob, Q2)

The engine's one query ("every Skill costs 0 under Corruption") is replaced by
the writes StS makes, where it makes them. Code search for `"Corruption"` and
`CorruptionPower` in `aeubanks/sts` finds 11 files and 2; every one that touches
a cost is below.

| # | StS | When | Write | Engine |
|---|---|---|---|---|
| C1 | `ApplyPowerAction`, the Corruption branch | Corruption is applied | every Skill in hand, draw, discard and exhaust: `modifyCostForCombat(-9)`, both layers to 0 | the ApplyPower executor |
| C2 | `CorruptionPower.onCardDraw` | a Skill is drawn, after Confusion's roll (Confusion is applied before combat, so it is earlier in the power list) | `setCostForTurn(-9)`: the turn layer to 0 | `draw_one`, after `confuse_drawn_card` |
| C3 | `ShowCardAndAddToHandEffect` | a Skill is generated into the hand (not when a full hand sends it to the discard) | `setCostForTurn(-9)` | `add_card_to_hand`, on the hand branch |
| C4 | `ExhumeAction` | a Skill comes back from the exhaust pile | `setCostForTurn(-9)` | the ExhaustToHand choice |
| C5 | `AbstractPlayer.onCardDrawOrDiscard` | after each draw (`draw()`), and each move to the discard or exhaust pile (`CardGroup.moveToDiscardPile`, `moveToExhaustPile`) | every Skill in hand whose turn cost is not 0: `modifyCostForCombat(-9)` | `draw_one`, and the DiscardCard and ExhaustCard executors |
| C6 | `AbstractPlayer.useCard` | a Skill is played | no energy spent, whatever it shows; `hasEnoughEnergy` still needs energy for the shown cost | `handle_play_card`'s payment |

**Not every move into the discard pile runs C5.** A card *created* there
(`MakeTempCardInDiscardAction`, a full hand's overflow, Hexaghost's Burn+) goes
through `discardPile.addToTop`, not `moveToDiscardPile`. That is why C5 sits in
the two executors and not in `move_to_discard`, which generation also calls. An
enemy move's Status for the discard (Slimed) was queued as a DiscardCard; it
becomes an AddCardToPile into the discard, which is
`MakeTempCardInDiscardAction` and runs no C5. Both kinds are removed after a win
(post-win-queue.md §9.3), so that is unchanged.

**What it changes.** The hand and every pile then hold the number StS shows. In
the hand that is 0 at every decision point in all but contrived cases (a Skill
pulled into the hand by Secret Technique keeps its cost until the next draw or
discard, which its own pile move provides). In a pile it is §4's list: 0 for a
Skill that was there when Corruption was applied, the printed cost for one
generated into a pile later, the Snecko roll for one drawn since. Play is
unchanged: C6 keeps every Skill free to play. X-cost and unplayable Skills are
left alone, as both StS setters leave a negative cost alone (Transmutation still
spends all its energy, through its own action).

**Also removed:** `corruption_frees_skill` from `instance_effective_cost`, from
`fresh_copy_cost`, and from Madness and Mummified Hand's turn-cost read
(action.cc), which now reads the turn layer directly.

## 5. The layout today

The pile block is 9 planes of `kNumCardTypes` (271): the hand, draw, discard
and exhaust counts, then the hand's copies at cost 0, 1, 2, 3, 4. That is 2,439
floats, inside `CombatEnv`'s 4,437, which is the prefix of the run
observation's 6,813 (`kLayoutVersion` 4).

## 6. Options

**A. Cost planes for each pile (recommended).**
- Each of the draw, discard and exhaust piles gets five cost planes, the hand's
  rule exactly: plane k counts the copies of type T in that pile whose
  `instance_effective_cost` is k. X-cost and unplayable cards appear in no cost
  plane, as in the hand, since their number never changes. The count planes
  stay.
- **Size:** 3 × 5 × 271 = **4,065** floats. The pile block becomes 24 planes
  (6,504), `CombatEnv` 8,502 and the run observation 10,878.
- **Exact:** it says everything S2 shows, for every copy.
- **Against:** the largest addition. Most of it is zero most of the time.
  observation-space.md §1 rules size out as an argument against parity, but it
  is still the input width of the policy's first layer, and the buffer #75's
  speed work writes every step.

**B. One "total cost" plane for each pile.**
- Per pile, the sum of the costs of the copies of each type. With the count
  plane, the agent gets the mean.
- **Size:** 3 × 271 = **813** floats (`CombatEnv` 5,250, run 7,626).
- **Exact only when every copy of a type in a pile costs the same.** That holds
  for Blood for Blood (every copy drops together), Madness, Forethought and the
  combat-wide 0s. It fails under Snecko Eye, where two Strikes in the discard at
  0 and 2 look the same as two at 1, and Snecko Eye is the case where a pile's
  costs vary most.

**C. Accept the gap and document it.** No change. The agent stays blind to a
Blood for Blood at 2 in the draw pile.

A per-copy list (observation-space.md §7, C1 and C3) was rejected for the hand
in the v2 design, for reasons that apply to the piles too: it breaks
permutation invariance, or truncates.

## 7. Questions for Rob

- **Q1.** A, B or C? I recommend A, under §1: it is the only exact one, and the
  case B loses (Snecko Eye) is reachable. **Ruled (Rob, 2026-12-13): A.**
- **Q2.** Corruption (§4). Encode the engine's 0 (the cost the card will have
  when drawn), and log the display difference here as a known divergence, or
  model StS's display? Modelling it means writing Corruption into each Skill's
  combat layer at application instead of answering it as a query, a change to
  §6.27's cost model for a number that never affects play. I recommend the 0.
  **Ruled: match StS, to keep known divergences few.** §4.1.
- **Q3.** Under A, append the 15 new planes after the hand's cost planes, so
  the existing 9 keep their offsets inside the block, or regroup the block by
  pile (hand, its costs, draw, its costs, ...)? Everything after the pile block
  shifts either way. I recommend appending: anything that indexes the existing
  planes stays correct. **Ruled: append.**
- **Q4.** #43 (cards waiting in the card queue, +271 as proposed) also changes
  the layout. Ship #29 alone as layout version 5, or design #43 first and ship
  both as one version? I recommend #29 alone: v2.0.0 is not tagged, so a version
  bump costs only the doc tables, and each change stays one testable unit.
  **Ruled: #29 alone.**

## 8. What changes (under A)

- `combat_env.h`: `kNumPilePlanes` 9 → 24 and its comment; `kPileObsSize`
  follows.
- `combat_env.cc`: the cost-plane loop runs over all four piles; the scale of
  the new planes is the pile planes' 10; the wrong comment goes.
- `run_obs.h`: the prefix and size asserts (8,502 and 10,878), and
  `kLayoutVersion` 5 with its line.
- The layout digest test, and the Python side wherever it reads a size (it
  reads the published constants, so nothing should hardcode them).
- Docs: observation-space.md (the cost-plane note), relic-effects.md §6.27's
  cost-plane paragraph ("hand copies" → every pile), run-env.md §4.2 (its pile
  row still says 2,430 = 9 × 270, stale since Burn+ made it 271), and v2-spec's
  observation size.

## 9. Tests (planned)

Each builds its state; none depends on a random draw.
- Blood for Blood in the draw pile after two HP losses sits in cost plane 2.
- Forethought's card at the bottom of the draw pile sits in plane 0.
- A Madness'd copy keeps plane 0 in the discard and the exhaust pile.
- A turn-only discount (a card made free this turn, then discarded) sits at
  its printed cost.
- A Snecko-rolled copy back in the discard sits at its roll (the roll is set on
  the constructed card, not drawn).
- X-cost and unplayable cards in a pile appear in no cost plane.
- Corruption (§4.1): applied, it zeroes a Skill in each pile; a Skill generated
  into the discard afterwards shows its printed cost there; a Snecko-rolled
  Skill drawn under Corruption costs 0 in hand and shows its roll once
  discarded; a Skill generated into the hand and an exhumed one cost 0; C5
  zeroes a hand Skill with a turn cost; a Skill showing 2 in hand is playable
  with 2 energy and spends none, and is not playable with 1.
- The sizes, the scale, and the layout digest.
- Each mutation-checked.

## 10. As built (2026-12-13)

**Step 1, Corruption as StS writes it (§4.1).**
- `action.cc`: `corruption_writes_to` (a Skill with a cost of 0 or more under
  Corruption) and `corruption_settle_hand` (C5); C1 in the ApplyPower executor;
  `on_card_drawn`, StS's `draw()`, for C2 and C5, called by `draw_one` and the
  opening hand's pulls; `add_card_to_hand`'s `corruption_zeroes_skill`, set by
  the five sites that generate a card into the hand or exhume one (C3, C4); C5
  in the DiscardCard and ExhaustCard executors; Madness and Mummified Hand read
  the turn layer.
- `turn_loop.cc`: C6 in `handle_play_card`'s payment; an enemy move's Status
  for the discard is an AddCardToPile.
- `query.cc`: Corruption out of `instance_effective_cost` and
  `fresh_copy_cost`. `corruption_frees_skill` is now C6's rule only.
- Docs: relic-effects.md §6.27 (the cost order, and writer rows for C1–C5),
  v2-spec's cost column, effects-architecture.md's query table.
- Two existing tests changed. `TurnLoop.CorruptionMakesSkillsFreeAndExhaustsThem`
  set the power directly, with a Defend in hand that never got C1; it now
  applies Corruption through the action. The mask oracle re-derived a cost with
  Corruption above the layers; it now reads the layers only, as StS's
  `hasEnoughEnergy` does, and its random Corruption checks that the mask does
  not read the power.
- The AddCardToPile change has no test: what it changes is a hand Skill's cost
  between an enemy's Status and the next turn's draw, and that draw is never
  empty (the Status is in the discard), so it runs C5 before any decision.

**Step 2, the planes (option A, appended, Q3).**
- `combat_env.h`: `kNumPiles`, `kNumPilePlanes` 24, and `cost_plane(pile,
  cost)`, the one place that knows where a cost plane sits.
- `combat_env.cc`: the cost-plane pass over all four piles; the wrong comment
  is gone. The scale was already the pile block's 10 over the whole block.
- `run_obs.h`: 8,502 and 10,878, `kLayoutVersion` 5. The layout digest now
  also covers where each pile's cost planes start and `kNumCostPlanes`, since a
  reordering keeps every size.
- Bindings: `NUM_PILES`, `NUM_PILE_PLANES`, `PILE_OBS_SIZE`, `cost_plane`.
- Docs: observation-space.md, relic-effects.md §6.27's cost-plane paragraph,
  run-env.md §4.2, v2-spec's observation size. bosses.md is unchanged: its §5
  has no size total, and the sizes in its §10 are a dated record of what step
  3 built.

**Tests.** `tests/test_pile_costs.cc`: `CorruptionWrites.*` (11) and
`PileCostPlanes.*` (9). C++ 1877/1877, pytest 220/220.

**Mutation check** (scratchpad `s29/mutate_c.py`, `s29/mutate_p.py`):
- Step 1: 13, all caught: C1–C6 each removed, C3 applied to every arrival, C5
  without its turn-cost test, C6 widened to Attacks, the X-cost guard removed,
  the query restored, and Corruption put back in `fresh_copy_cost`. The X-cost
  guard is invisible through `instance_effective_cost`, which answers X before
  any layer, so the test checks the layer, which is what Confusion reads.
- Step 2: 6, all caught: the hand's planes only, the draw and discard planes
  swapped, X-cost and unplayable cards counted, the combat layer read instead
  of the shown cost, the scale left at the old nine planes, and the plane order
  changed. The last passes `PileCostPlanes.*`, which reads through the same
  `cost_plane` it tests; the layout digest catches it.
