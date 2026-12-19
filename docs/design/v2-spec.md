# v2.0.0 — full Act 1 run: implementable spec

**Status: ACCEPTED** (2026-08-29). Scope is settled (`v2-obs-notes.md` § SCOPE
DECIDED), human review is complete, and **nothing blocks implementation**.
Remaining known imprecision and deferred work are catalogued in §10 — read it
before starting, but none of it gates a start.

**Audience: an implementer with no prior context.** Everything needed to build
this should be here or linked.

**How to read this document**

- **Section bodies state what is currently true.** Read them as the spec.
- **⚠️ marks something still open** — a decision not taken, or a number not yet
  verified. Every one of them is listed in §10.
- **Confidence is labelled** wherever a figure is not a counted fact:
  *confirmed* (cross-checked against the wiki), *derived-not-verified* (taken
  from a reimplementation, no wiki source), or *estimate*.
- **§15 is the corrections log.** Several things in here were wrong earlier and
  were fixed; the history lives there rather than inline, so that the spec reads
  as a spec. Consult it when you want to know *why* something is the way it is —
  or before "fixing" something back.

**Sources.** Game mechanics are taken from
[`sts_lightspeed`](https://github.com/gamerpuppy/sts_lightspeed) and
[`sts_map_oracle`](https://github.com/Ru5ty0ne/sts_map_oracle) (both MIT, both
reimplementations, both cited), and **cross-checked against
[wiki.gg](https://slaythespire.wiki.gg)** before entering this spec. That check
is mandatory — see CLAUDE.md and `prior-art-sts-lightspeed.md` §7.5. We transfer
mechanics, not code.

---

## Contents

| § | | |
|---|---|---|
| 1 | [What v2.0.0 is](#1-what-v200-is) | scope, and what is excluded |
| 2 | [Episode definition](#2-episode-definition) | reset / step / terminate, episode length |
| 3 | [Architecture](#3-architecture) | `RunState`, the handoff contract, `clone()`, RNG streams |
| 4 | [Phases](#4-phases) | map generation, run content, shops, Neow |
| 5 | [Observation](#5-observation) | vocabularies, layout, encoding rationale |
| 6 | [Action space](#6-action-space) | entity indexing, two-phase selection, event options |
| 7 | [Reward](#7-reward) | potential-based shaping, configurability |
| 8 | [Decision points](#8-decision-points) | what the agent is asked, per phase |
| 9 | [Shape-breakers](#9-shape-breakers-auto-resolve) | auto-resolve, and the divergence table |
| 10 | [Open questions](#10-open-questions) | **what still blocks, and what is accepted** |
| 11 | [Implementation order](#11-suggested-implementation-order) | |
| 12 | [Non-termination hazard](#12-non-termination-hazard) | the turn cap |
| 13 | [Evaluation protocol](#13-evaluation-protocol-out-of-scope) | out of scope, retained as input |
| 14 | [The biggest research risk](#14-the-biggest-research-risk) | does drafting discriminate at A0? |
| 15 | [Corrections log](#15-corrections-log) | history and standing traps |

**Implementation status.** The spec describes the finished v2.0.0; only some of
it exists. Sections not listed here have no code behind them yet.

| § | | built |
|---|---|---|
| 3 | `RunState`, projection, write-back, episode boundary | ✅ `src/run_state.{h,cc}` |
| 3.2 | `Card::uid` | ✅ `src/card.h` — write-back path has no callers yet, see §3.2 |
| 3.5 | named RNG streams | ✅ `src/run_rng.h` |
| 4 | phase enum | ✅ `Phase` in `run_state.h`; `Combat`/`Reward`/`Map` reachable, `Map` a stub |
| 4.1 | map **generation** | ✅ `src/map.{h,cc}` — incl. StS's own RNG, so seeds are comparable with `sts_map_oracle` |
| 4.1 | map **path choice** + `?` resolution | ✅ `run_state.cc` — `RunState` holds the map, `Phase::Map` offers real options |
| 4.2 | card-reward rarity roll + pity counter | ✅ `run_state.cc`; pools in `card.h` |
| 4.2 | combat gold (10–20 / 25–35 / 100±5) | ✅ `run_state.cc` |
| 4.2 | potion drops, elite relics, treasure chests | ✅ `run_state.cc` |
| 4.3 | shops: 5 class cards + 2 colorless + 3 relics + 3 potions, pricing, sale slot, removal | ✅ **complete** — the colorless slots landed with the colorless card effects |
| 5.1 | `RelicId` (140) and `PotionId` (33) vocabularies | ✅ `relic.{h,cc}`, `potion.{h,cc}` |
| 3.0.1 | relics/potions as first-class `CombatState` | ✅ held, observed and usable; relic effects 139/140 (`relic-effects.md` §7), potion effects 33/33 (`potion-effects.md` §8 steps 1–6; the TUI belt is step 7) |
| 4.4 | Neow | ✅ `src/neow.{h,cc}`, `RunState::choose_neow_blessing` (task #64, `neow.md`) |
| 4 | the treasure room's closed chest (Cursed Key) | ✅ `RunState::open_treasure_chest` / `leave_chest_closed` (task #55, `treasure-room.md`) |
| 8 | rest sites (rest / smith) | ✅ `run_state.cc` |
| 5 | the v2 observation | ✅ `RunObs` (`src/run_obs.{h,cc}`): 6,761 floats, `CombatEnv`'s 4,391 as its prefix (relics added) and 2,370 run-only (task #9 step 2, `run-env.md` §4) |
| 6 | entity-indexed actions | ✅ the layout and the combat block (`kActionBlocks`, `encode_action`; the option-slot channel went in `a9198af`). The run layer's mask and dispatch: `src/run_loop.{h,cc}` (task #9, `run-env.md` step 1) |
| 7 | run reward | ✅ `RunEnv` (`src/run_env.{h,cc}`): terminal win/loss plus potential-based shaping, the raw reward beside it, and §12's step cap (task #9 step 3, `run-env.md` §5) |

The run is reachable from Python: `minispire.MinispireRunEnv`, registered as
`MinispireRun-v0`, over `_core.RunEnv` (task #9 step 4, `run-env.md` §6), with
the observation scaled by default by published constants and
`LAYOUT_VERSION` reported in `info`.

**Key figures**, all counted rather than estimated (§5.1):

| | |
|---|---:|
| `CARDS` | 271 (270 until Burn+, `bosses.md` §5) |
| `RELICS` | 140 |
| `POTIONS` | 33 |
| `EVENTS` | 25 |
| `EVENT_OPTIONS` | 56 (§6.3) |
| **observation** | **11,149 floats** (6.29× v1.0.0's 1,772), of which `CombatEnv`'s is the first 8,773 (`run-env.md` §4.2; 6,761 before the bosses' +52, `bosses.md` §8–10; 6,813 before #29's pile cost planes, +4,065, `pile-costs.md`; 10,878 before #43's queued plane, +271, `queued-cards.md`) |
| **action space** | **8,691** (78% of it the combat card × cost × target block, §6.5; 2,135 before the cost dimension) |

Every one of these is **Act 1-reachable content only** — no reserved indices for
acts 2–3 (§5.1 rule 5).

---

## 1. What v2.0.0 is

A **complete Act 1 run** of Slay the Spire as an Ironclad, as a Gymnasium
environment. One episode = one run: 15 map floors plus a boss, with everything
between fights that a human does — choosing a path, taking card rewards,
shopping, resting, resolving events.

v1.0.0 was one combat. This is the game around it.

**Why:** with a fixed deck against one fight there is no deck construction, and
deck construction is most of what makes Slay the Spire a hard decision problem.
See [`roadmap.md`](../../roadmap.md) § "The reordering, and why".

### Explicitly not in v2.0.0

Acts 2–4 · boss relics (structurally absent — see §9) · Frozen Eye · shrines as
player decisions · characters other than the Ironclad.

## 2. Episode definition

| | |
|---|---|
| `reset()` | starts a new run at **floor 0 (Neow)**, not in combat |
| `step()` | one decision, in whatever phase is current |
| terminates | player HP reaches 0 (**loss**), or the Act 1 boss dies (**win**) |
| truncates | never in v2.0.0 |
| typical length | **~400–700 steps** — see below |

A run does **not** begin in combat. `reset()` returns an observation in the
`neow` phase. This differs from v1.0.0 and is the first thing an implementer
will trip on.

**The starting state** is the Ironclad's loadout (decompiled
`Ironclad.getLoadout`): 80/80 HP, **99 gold**, the 10-card starter deck,
Burning Blood, 3 potion slots. The engine started runs at 0 gold until task
#69 (`neow.md` N7, Rob 2026-11-27).

**On episode length.** ~400–700 is an **estimate**, and it is built from:

- **One step is one card**, so a turn playing 3 cards is 4 steps with end-turn.
- **Cards with choices cost 2 steps** (Armaments, Exhume, Warcry) — the v1.0.0
  option-slot mechanism, still true here.
- **~16 floors, not 9**, and elites and the boss run long.
- **Non-combat decisions are more than 30** once shops (multiple purchases) and
  two-phase selection (§6.1) are counted.

⚠️ **Measure this on the walking skeleton rather than estimating again.** It
matters beyond trivia: episode length sets rollout buffer sizing, how far the
terminal reward has to propagate, and whether the §12 cap is anywhere near
normal play.

## 3. Architecture

```
RunState                     ← NEW. owns the run.
  ├── floor, gold
  ├── master deck  (vector<Card>)
  ├── relics       (vector<RelicId> — order matters, see §5.8)
  ├── potions      (vector<PotionId>)
  ├── map          (105 nodes + edges + visited)
  ├── card_removal_price
  ├── next_card_uid            (see §3.2)
  └── CombatState  ← EXISTING, extended. owned, not inherited.
```

### 3.0 Two scope decisions

**Ascension is hardcoded to 0 and is not in `RunState` or the observation.**
Ascension changes enemy HP, elite counts, starting HP and adds a curse — a real
experimental axis, but v2.0.0 does not yet have all four acts, and carrying an
ascension parameter through every system before that is scope creep. A0 is the
pinned benchmark; the field can be added later without moving anything already
built, because a constant occupies no observation slot.

**`act` is likewise omitted.** v2.0.0 is Act 1. `RunState` gains an act field
when there is a second act to distinguish, not before.

Both are recorded because *omitting* them is the decision — a reader who knows
Slay the Spire will otherwise assume they were forgotten. This also closes §10's
"Ascension is undefined": it is now defined as pinned at 0.

### 3.0.1 Relics and potions are first-class `CombatState`, not run-layer hooks

**Ruling (Rob, 2026-08-27): relics and potions live in `CombatState` as
full members — observable in the combat observation and usable through the
combat action space.** They are not `RunState` fields that reach into combat
through hooks.

The distinction is not cosmetic. Under the hook model, a relic's *effect* fires
during combat but the relic itself belongs to the run, so a standalone combat
env cannot show the agent which relics it holds or let it drink a potion — the
combat env is a fragment that only makes sense inside a run. Under this ruling
**the combat environment is complete on its own**:

| in `CombatState` | consequence |
|---|---|
| `relics` — the held list | appears in the combat observation; a human sees their relic bar during a fight, so §1's parity rule requires it |
| relic counters | likewise — the number drawn on the relic icon is visible |
| `potions` — the held inventory | observable **and actionable**: potion use and discard are combat actions (§6) |

**Why this is the right call beyond parity.** It keeps
`minispire` a legitimate standalone benchmark: a combat-only environment *with
relics and potions* is cheaper to train against than a full run, is already
published on PyPI with users, and is a reasonable research artifact in its own
right. The run layer then supplies these fields rather than owning them.

`RunState` remains the owner of record **across** fights (§3.2 write-back), but
within a fight `CombatState` holds them outright.

**Keep the additions non-breaking.** Relic and potion state defaults to empty, so
a `CombatEnv` constructed the v1.0.0 way behaves exactly as it does today. That
also disciplines the design — anything that *cannot* be additive is a genuine
coupling worth noticing rather than absorbing.

### 3.1 `CombatState` is modified

v2 changes `CombatState`. This is the largest piece of work in the project, and
it is forced four independent ways:

| # | what forces a change |
|---|---|
| 1 | **The card vocabulary widens 189 → 270.** `kNumOptionSlots = kNumCardTypes` (`card.h`), and `kEndTurnAction`, every §6 block offset and `kObsSize` all derive from it (`turn_loop.h`). So "combat's action space is unchanged" is **false**. |
| 2 | **Relics are combat state** (§3.0.1) — a held list plus per-combat counters, observable, with effects hooking the action queue (Vajra, Anchor, Kunai, Burning Blood). There is **zero relic code in `src/` today**. |
| 3 | **Potions are combat state and combat actions** — observable inventory, used mid-combat, effects entering the action queue, and action indices outside `decode_action`'s current range. |
| 4 | **Curses and colorless cards have in-combat behaviour**, and `CardId` has no curse enumerators. |

**This is accepted, not a problem to argue away.** It is the cost of the v2
scope. Some of v1.0.0's 447 tests will break, and that is expected.

What limits the damage is **ordering, not isolation**: §11's walking skeleton
touches almost none of combat, and relic/potion hooks arrive later and
separately. The scope is safe because the implementation defers touching combat
until the run layer works — not because combat is untouched.

**RESOLVED — the in-scope list, and what "unchanged" still claims.**

In scope for `CombatState` / `turn_loop`:

| # | change | when |
|---|---|---|
| 1 | `Card` gains `uid` (§3.2) | Phase 5, first |
| 2 | Card vocabulary 189 → `CARDS`; every derived constant in `turn_loop.h` moves | with the vocabulary count |
| 3 | Relic list + per-combat relic counters, and start-of-combat hooks | after the skeleton |
| 4 | Potion inventory, potion actions in `decode_action`, potion effects into the action queue | after the skeleton |
| 5 | Curse / colorless behaviour | with the vocabulary |
| 6 | Entity-indexed card selection replaces the positional option-slot channel (§6.2) | breaking; own task |

What **"unchanged" still guarantees**, precisely:

- **`clone()` stays a plain copy**, and every added field stays POD / fixed-array
  so it remains one. This is the one that matters most — MCTS depends on it.
- **The action-queue invariant holds**: the queue is empty at every agent
  decision point, including the new non-combat ones.
- **Combat semantics do not change** for a deck of existing cards with no relics
  and no potions — the v1.0.0 regression suite is the check (§3.0.1).

What it does **not** guarantee: struct layout, the numeric value of any obs or
action constant, or `kObsSize`. Those all move, by design.

⚠️ **Clone stays a plain copy, but "plain" must also stay cheap.** `RunState`
adds a master deck, a 105-node map and relic/potion vectors; a naive deep copy
per MCTS node is a throughput problem, not a correctness one. Measure
`clone()` on `RunState` before and after — v1.0.0 published 438k steps/sec and
that number now matters for the project's second milestone.

### 3.2 The handoff contract

`RunState` is the owner of record. A fight is a **projection** of run state into
a `CombatState`, and a **write-back** of the results. Specified field by field so
two implementers cannot disagree.

#### Entering a fight

| run state | becomes |
|---|---|
| `master_deck` | shuffled into `draw_pile` (stream `combat[floor]`) |
| `hp`, `max_hp` | `Character::hp`, `Character::max_hp` |
| `relics` | combat-relevant relics applied as start-of-combat effects |
| everything else | not visible to combat |

#### On fight end

| `CombatState` field | disposition | why |
|---|---|---|
| `hp` | **written back** | HP carries across the run — the core of a run |
| `max_hp` | **written back** | Feed and Neow can raise it mid-fight |
| `block` | **reset** | block does not survive combat |
| debuffs, powers | **reset** | combat-scoped by definition |
| `free_this_turn`, `hp_loss_events`, `combust_casts` | **reset** | per-combat counters |
| relic counters | **written back, all of them** | one run-scoped int per relic; nothing resets at a fight boundary (§3.3) |
| draw / discard / hand / exhaust piles | **discarded** | the master deck is the truth |
| status cards generated in combat (Wound, Dazed, Slimed, Burn) | **discarded** | nothing identifies them for removal — *not carrying the piles forward* is what removes them |
| **permanent card changes** | **written back by uid** — but see below, this has no callers yet | for Ritual Dagger, when it exists |

#### Card instance identity: `Card` gains a uid

`Card` currently carries `card_id`, `bonus_damage`, `upgrades` and **no unique
id**. v2 cannot work without one, because these are indistinguishable on
write-back:

| change | persists? |
|---|---|
| Armaments upgrading a card **mid-combat** | **no** — combat-scoped |
| Smithing the same card at a campfire | **yes** |
| Ritual Dagger / Feed growing permanently | **yes** |

Same `card_id`, same `upgrades`, opposite dispositions. Without a uid the engine
cannot tell which copy in the master deck to update, or whether to update at all.

**Decided:** `Card` gains a `uid`, assigned when a card enters the master deck
and preserved through the projection into combat. Write-back matches on `uid`,
and only changes flagged run-scoped are applied.

Implementation notes:

- **Assign from a `RunState` counter, not a hash or a global.** It must be
  reproducible from the run seed, and `clone()` must copy it — MCTS rollouts
  that mint fresh uids would write back to the wrong cards.
- **The uid must NOT enter the observation.** It is bookkeeping, not something a
  human perceives; the obs continues to see card *types* via count planes. Adding
  it would be a parity violation and would reintroduce a false ordinal.
- **Cards created during combat** (Wound, Dazed, Slimed, Burn, Infernal Blade's
  grant) get a sentinel uid marking them combat-scoped, so write-back skips them
  without a special case per card.

**Scope, as built (2026-08-30): additive and non-breaking.** Declaring `uid`
**last** with the sentinel as its default means every existing
`Card{id}` / `Card{id, bonus, upgrades}` aggregate initialisation stays valid
and picks up the sentinel — all 310 of them across `src/` and `tests/`, plus
`action_types.h`'s three-argument form. The 447-test suite passed unchanged
before a single new test was written.

> An earlier draft of this section predicted the opposite: "touches every test
> that builds a `Card` by hand… the single largest change to an existing type."
> That was wrong, and the field order is why.

#### What write-back actually applies today: nothing

The "written back by uid" row above is **currently vacuous**, and an implementer
should know that before going looking for the code path:

| change | why it does not reach write-back |
|---|---|
| Rampage's accumulated damage | combat-scoped by design; and it walks a rung ladder (`CardId::Rampage5`…) rather than persisting `bonus_damage` |
| A mid-combat Armaments upgrade | combat-scoped by design |
| A campfire smith | mutates the master deck **directly**; never passes through a fight |
| Feed | raises `max_hp`, which is `Character` state and already carried |

**Ritual Dagger — the one Ironclad card whose card state is genuinely run-scoped
— is not implemented.** So `end_combat` discards the piles and the master deck is
untouched. The uid exists so that when Ritual Dagger lands there is something to
match on; until then the mechanism has no callers.

### 3.3 Relic counters are per-run, uniformly

**RESOLVED 2026-08-29.** This section previously claimed the lifetime varied per
relic and demanded a per-relic table before implementation. **It does not vary,
and the earlier table had two of its four examples backwards.**

**The rule: every relic carries one integer that persists for the whole run.** It
is loaded into combat at fight start and written back at fight end. Nothing
resets at a fight boundary.

```
RelicInstance { RelicId id; int data; }     // one int, run-scoped
```

`sts_lightspeed` implements exactly this: `BattleContext` reads `r.data` into a
combat-local counter on entry and `updateRelicsOnExit` writes it back —
Happy Flower, Incense Burner, Ink Bottle, Nunchaku, Pen Nib, Sundial, Lizard
Tail, Neow's Lament.

**Wiki cross-check** (both, verbatim): *"The counter that keeps track of how many
Attacks have been played is not reset between turns or combats."* — the
[Nunchaku](https://slaythespire.wiki.gg/wiki/Nunchaku) and
[Pen Nib](https://slaythespire.wiki.gg/wiki/Pen_Nib) pages. Those are precisely
the two this spec had listed as *per-combat*.

**Not the same thing: per-turn combat trackers.** Kunai, Shuriken and Ornamental
Fan count attacks *within a turn*. They are combat internals with no displayed
counter, they are not part of block 9, and they do reset — but they were never
what "relic counter" meant.

`int data` is also general-purpose beyond visible counters: Omamori's remaining
charges, Matryoshka's, Tiny Chest's 0→3 cycle, and which card a Bottled relic
holds. One int per relic covers all of it, which is why block 9 is a flat
`RELICS`-wide vector.

**Consequence for §3.2:** relic counters are simply part of the write-back, with
no per-relic special-casing — the handoff table's "per relic — see §3.3" row
becomes "written back, all of them".

### 3.4 `clone()`

`RunState::clone()` must be a plain copy for MCTS.

**The requirement is: no raw pointers, no shared ownership — value semantics
throughout.** `std::vector` members are fine; `CombatState` already clones
correctly with them.

### 3.5 RNG streams

v1.0.0's determinism is per-`CombatState` (one `seed`, one `mt19937`). A run has
many random systems, and **sharing one stream across them is a trap**: adding a
Courier restock, or §9's random Match-and-Keep resolution, would consume draws
and shift *every downstream fight*. CLAUDE.md calls the RNG stream **an
interface** for exactly this reason.

**Rule: one run seed, from which independent named streams are derived. A draw
in one stream never perturbs another.**

| stream | governs |
|---|---|
| `map` | map generation for the act |
| `encounter` | which monster group each combat node holds |
| `combat[floor]` | shuffles and enemy AI **within one fight** — seeded per floor |
| `card_reward` | reward rarity rolls and card choices |
| `shop` | stock, prices, discount slot |
| `event` | the `?` roll and which event it becomes. **One persistent stream for the run**, not per floor, with the pick drawn from a copy (Rob E2, 2026-10-22): that is what reproduces the shrine re-entry bug (§4.1, `events.md` §2.3). An event's own rolls go on a separate per-floor stream (E3), as StS's `miscRng` is re-seeded per floor |
| `potion` | drop rolls (40% base, with drift) |
| `relic` | the tier a chest, elite, Dig or event relic is drawn from. Which relic is popped from the run's shuffled pools, which draw no numbers (`relic-effects.md` §6.32) |
| `relic_pool[tier]` | the shuffle of each relic tier's pool, once per run, one generator per tier (Rob P4, `relic-effects.md` §6.32) |
| `auto_resolve` | §9's engine-side policies — **must be its own stream**, so an auto-resolved shrine cannot shift the fights after it |

Derivation: `stream_seed = hash(run_seed, stream_id, index)` — splitmix or
similar. `combat[floor]` being indexed by floor means a fight replays identically
regardless of what happened on other floors, which preserves v1.0.0's guarantee
inside each fight.

**This matches the real game (Rob, 2026-08-13).** Slay the Spire mints one run
seed and derives every system's randomness from it; the same seed with the same
actions replays a run exactly. That is the target behaviour, and the named-stream
partition is *how* it is achieved rather than a departure from it — a single
shared stream would make replay fragile under any content change.

**Required test:** same run seed + same action sequence → identical trajectory,
cross-platform, in CI. Plus a stream-isolation test: toggling an auto-resolve
outcome must not change any combat's card order.

#### Roll timing is part of parity, not an implementation detail

#### Potion card-choices: rolled ON USE, from a stream that rarely advances

**RESOLVED 2026-08-15.** Rob's play observation was that Attack/Skill/Power
Potion options "don't change based on when you use the potion", suggesting they
are rolled at fight start. **The observation is correct; the mechanism is not
what it looks like, and the difference changes the implementation.**

`sts_lightspeed` `Actions::DiscoveryAction` generates the cards **inside the
action's lambda** — that is, when the action *executes*, i.e. when the potion is
drunk:

```cpp
Action Actions::DiscoveryAction(CardType type, int amount) {
    return {[=] (BattleContext &bc) {
        bc.openDiscoveryScreen(
            sts::generateDiscoveryCards(bc.cardRandomRng, bc.player.cc, type), amount);
    }};
}
```

So the roll happens on use. **Both observations are consistent** because
`cardRandomRng` is a *dedicated combat stream that almost nothing advances*.
Drinking the potion on turn 1 or turn 5 draws from the same stream position, so
the same cards come out — which looks exactly like a fight-start roll.

**Why the distinction matters:** anything else that draws from
`cardRandomRng` *does* change the offer. Infernal Blade uses
`getTrulyRandomCardInCombat(bc.cardRandomRng, …)`, as does another Discovery. So
in the real game, **playing an Infernal Blade before drinking an Attack Potion
changes which cards the potion offers.**

| model | matches "timing doesn't matter"? | matches the Infernal Blade interaction? |
|---|---|---|
| roll at fight start, store | ✅ | ❌ — offer would be frozen |
| **roll on use from `cardRandomRng`** | ✅ | ✅ |

**Implement: roll on use, drawing from a dedicated per-combat `cardRandomRng`.**
The "cannot re-roll by waiting" behaviour then falls out naturally, without
being special-cased — and the obscure interaction that *does* re-roll is
preserved for free.

⚠️ This makes `cardRandomRng` a **named stream in its own right** (§3.5), not a
convenience alias for the combat stream. Which draws land on it is now a parity
question: get the set wrong and potion offers desynchronise from the real game.

#### Roll timing for every random offer

Each of these is observable to a player who reloads a save, so each is a parity
claim rather than an implementation detail.

| offer | rolled | stream | source |
|---|---|---|---|
| Map (whole act) | at run start | `map` | `sts_map_oracle` |
| `?` room contents | **on entry** | `event` | `getEventRoomOutcomeHelper` (§4.1) |
| Which event a `?` becomes | on entry, after the `?` roll | `event` | `generateEvent` |
| Combat card reward | **at fight end** — `createCombatReward()` builds the reward and opens the screen in the same step | `card` | `GameContext.cpp` |
| Combat gold / potion drop | at fight end, same call | `treasure` / `potion` | as above |
| Elite relic | at fight end | `relic` | `createEliteCombatReward` |
| **Shop stock and prices** | **on entering the shop room** — `screenState = SHOP_ROOM` and `info.shop.setup(*this)` are the same two lines; nothing is generated at map time | `merchant` / `card` | `GameContext.cpp:834–835` |
| Potion card-choices | **on use** — see above | `cardRandom` | `Actions::DiscoveryAction` |

**The pattern: everything is rolled when its screen opens, not when the map is
generated.** The one exception is the map itself. Potion card-choices look like
an exception and are not — they are rolled when *their* screen opens, which is on
use (and appear frozen only because their stream rarely advances).

⚠️ **Consequence for `RunState`:** shop stock is **not** part of map generation
and must not be pre-computed at run start. Doing so would be observable — a
player who reloads before entering a shop gets different stock in our engine and
the same stock in the real game, or vice versa.

## 4. Phases

A **phase is a mode that persists across steps**, with a varying legal-action
set — exactly how combat already works. It is not one decision.

| # | phase | entered | exits when |
|---|---|---|---|
| 0 | `neow` | run start | blessing chosen |
| 1 | `map` | after any room resolves | a path node is chosen |
| 2 | `combat` | entering a monster/elite/boss node | all enemies dead, or player dies |
| 3 | `reward` | combat ends in a win | all reward choices taken or skipped |
| 4 | `shop` | entering a merchant node | player leaves |
| 5 | `rest` | entering a rest node | an option is taken |
| 6 | `event` | entering an event node | event resolves |
| 7 | `treasure` | entering a treasure node | chest opened, or left closed (a decision only while Cursed Key is held, below) |

**RESOLVED (Rob, 2026-08-13): `treasure` is a deterministic pass-through.** An
Act 1 treasure chest grants exactly one relic and the player has no choice, so
the engine awards it and advances. No agent decision, no action-space slot.

The phase one-hot slot is **retained** — the agent should still see that it is
on a treasure floor, and collapsing the enumerator would renumber the others for
no benefit. Which relic the chest grants is drawn from the `relic` stream (§3.5)
— the same stream the elite reward uses, so both relic sources agree.

Being a pass-through, entering the room opens the chest **and leaves it**: the
phase is set, the chest resolves, and the run returns to `map` in one step. It
never waits for an action, because there is none to wait for.

**Amended (Rob, 2026-11-28, `treasure-room.md` C1): except while Cursed Key is
held.** "The player has no choice" was never literally true: `TreasureRoom` is
`COMPLETE` from construction, so its proceed button never waits on the chest.
What holds is that leaving a chest closed never pays, and Cursed Key, which
puts a curse on every non-boss chest opened, is the one exception. With it
held, the room waits with the chest's size showing (each size has its own
sprite). The `OpenChest` action opens it, and Decline leaves it closed and
draws nothing (§6, task #55).

#### 4.0.1 What a chest contains

A chest rolls a **size** first, and the size — not the standard relic
distribution — sets everything else.

| Size | chance | relic C/U/R | gold chance | gold |
|------|--------|-------------|-------------|------|
| Small | 50% | 75 / 25 / 0 | 50% | 23–27 |
| Medium | 33% | 35 / 50 / 15 | 35% | 45–55 |
| Large | 17% | 0 / 75 / 25 | 50% | 68–82 |

So a large chest can never give a common and a small can never give a rare.

**The gold is a range (corrected 2026-11-28, task #70).** `AbstractChest.open`
pays `Math.round(treasureRng.random(GOLD_AMT * 0.9f, GOLD_AMT * 1.1f))`, with
`GOLD_AMT` 25 / 50 / 75, and wiki.gg's Chest page lists the same three ranges.
Counted over all 2^24 values of `nextFloat` in Java's float arithmetic: a medium
chest's 45 and 55 come up half as often as 46–54, because each covers half a
rounding step, and the last 4 values pay 28 from a small chest and 83 from a
large one. The engine computes the same expression (`chest_gold_amount`). It
draws the amount only when the chest pays gold, on the chest's stream after the
tier roll and before Matryoshka's (`treasure-room.md` §6).

**This is NOT the 50/33/17 used by elites** (§4.2). The two are easy to conflate
— they share the numbers 50/33/17, but there they are *sizes*, not tiers. The
constants are kept separate in code for that reason.

*Wiki cross-check.* The published aggregate rarity for chests is **49 / 42 / 9**,
which these per-size rows reconstruct once weighted by size:

```
common   = .50(75) + .33(35) + .17(0)  = 49.05
uncommon = .50(25) + .33(50) + .17(75) = 41.75
rare     = .50(0)  + .33(15) + .17(25) =  9.20
```

**Gold and relic tier come from ONE roll, and the correlation is the mechanic.**
The wiki states the rule directly: *a chest gives gold only if it also rolled the
lowest rarity available to that chest size.* A single roll reproduces this
exactly, because each size's gold band sits inside its lowest-tier band — small
50 within common 75, medium 35 within common 35, large 50 within uncommon 75.

For a large chest this is a hard exclusion rather than a tendency: **a rare from
a large chest never comes with gold.** Two independent rolls would leave both
marginals looking correct and silently break the joint distribution — which is
why this is written down rather than left as a code comment.

### 4.1 Map generation

**Reimplemented in C++, deriving from
[`sts_map_oracle`](https://github.com/Ru5ty0ne/sts_map_oracle) (MIT).** No Rust
enters the build — a whole toolchain for one algorithm is not a trade worth
making. The rules below are read from its `src/lib.rs` so an implementer knows
what "correct" means; the C++ port is the deliverable.

**Cite it.** `sts_map_oracle` is where these rules came from, and the derivation
belongs in the source header, the README's acknowledgements, and any write-up.
Rob's note stands: it is a very good starting point but **not verified as 100%
correct**, so treat divergence from the real game as a bug in our port *or* in
the reference, and check before assuming which.

#### Parameters

```
map_height   = 15      // grid rows; floor 16 is the boss, floor 17 the chest
map_width    = 7       // grid columns
path_density = 6       // paths carved, NOT the width — a floor holds ≤6 rooms
```

#### Room types

`MonsterRoom` · `MonsterRoomElite` · `EventRoom` (`?`) · `RestRoom` ·
`ShopRoom` · `TreasureRoom` — six, plus a seventh "no room here" state for empty
grid positions, giving the **7-wide** one-hot in §5.2 block 12.

⚠️ **`EventRoom` is the `?` node — it is not "a room containing an event".** It is
the node whose contents are unrolled until entered. The observation calls it
**Unknown** for clarity, and there is deliberately **no separate value for a
resolved event** — see §5.4.

#### Generation order

1. **Carve `path_density` paths** bottom to top. Edges reach only columns
   `c−1, c, c+1`; first-floor edges sharing a destination are trimmed.
2. **Fixed floors** override everything: floor 1 easy combat, **floor 9
   treasure**, **floor 15 rest**, floor 16 boss.
3. **Quota the remaining rooms** by chance × available count, in the fixed order
   `[Shop, Rest, Elite, Event]`; whatever is left becomes `MonsterRoom`.
   Chances: Monster 53%, Event 22%, Rest 12%, Elite 8%, Shop 5%.
4. **Assign to nodes** in row-major order, taking the first type from the quota
   list that passes all three rules.

#### The three placement rules (all must pass)

| rule | constraint |
|---|---|
| `rule_assignable_to_row` | **No Rest or Elite on rows ≤ 4.** **No Rest on rows ≥ 13.** |
| `rule_parent_matches` | A node may not take Rest / Treasure / Shop / Elite if **any parent** already has that type |
| `rule_sibling_matches` | A node may not take Rest / Treasure / Shop / Elite / Monster / Event if **any sibling** (another child of a shared parent) already has it |

Note the asymmetry: the sibling rule covers *all six* types, the parent rule only
four. Do not "tidy" that — it is the game's behaviour.

Row 0 is the documented escape hatch: if no type passes, row 0 takes the first
row-assignable type anyway.

#### The `?` resolution distribution

Room types are fixed at generation **except `EventRoom`**, whose contents are
rolled **on entry** (§5.10).

**Event is the fallback, and it is the common outcome.** Monster, Shop and
Treasure are rare rolls that drift upward until they hit. *(This is the reverse
of the intuitive reading — see §15.)*

| outcome | base | on failing to occur | on occurring |
|---|---:|---|---|
| **Monster** | 10% | +10% | reset to 10% |
| **Shop** | 3% | +3% | reset to 3% |
| **Treasure** | 2% | +2% | reset to 2% |
| **Event** | — | — | **the fallback: taken when none of the above hits** |

So a first `?` is ~85% an event, and consecutive non-monster `?` rooms make a
monster steadily more likely — the game's pity system. All three counters
**reset at act transitions**, which is unobservable within v2.0.0's single act
but should be implemented anyway so Act 2 does not inherit a silent bug.

**Sources — now confirmed against a third, and it is executable.**
`sts_lightspeed`'s `GameContext::getEventRoomOutcomeHelper` matches the wiki
numbers exactly. Confidence upgraded from "two secondary sources" to
"**two secondary sources plus a working implementation**".

- [wiki.gg — Map Locations](https://slaythespire.wiki.gg/wiki/Map_Locations) (mechanism only)
- [Fandom — Unknown Location](https://slay-the-spire.fandom.com/wiki/Unknown_Location) (numbers)
- [Spire Codex](https://spire-codex.com/mechanics/unknown-rooms) (numbers, but StS2)
- **`sts_lightspeed` `src/game/GameContext.cpp`** — the algorithm below

#### The exact algorithm (port this)

```
roll = eventRng.random()                      // [0,1)
idx  = (int)(roll * 100)

monsterSize  = monsterChance * 100                                  // 10
shopSize     = (lastRoomWasShop ? 0 : shopChance * 100) + monsterSize
treasureSize = treasureChance * 100 + shopSize

idx < monsterSize   -> MONSTER
idx < shopSize      -> SHOP
idx < treasureSize  -> TREASURE
else                -> EVENT

// drift, applied to the FINAL choice
MONSTER  ? monsterChance = 0.10 : monsterChance += 0.10
SHOP     ? shopChance    = 0.03 : shopChance    += 0.03
TREASURE ? treasureChance= 0.02 : treasureChance+= 0.02
```

**Three rules we did not have, all easy to get wrong. All three wiki-confirmed
(2026-08-14):**

1. ✅ **A `?` cannot become a Shop if the previous room was a Shop** —
   `lastRoomWasShop` zeroes the shop band for that roll. The band is *removed*,
   so its probability falls through to Treasure/Event, and `shopChance` still
   increments because the choice was not SHOP.
   ➕ **Wiki adds:** this applies whether the previous shop was a Shop *room* or
   a `?` that resolved to one. So `lastRoomWasShop` is set by both paths.
2. ✅ **Juzu Bracelet converts a MONSTER result into an EVENT.** Wiki: *"Regular
   enemy combats are no longer encountered in ? rooms."*
   ⚠️ **But the reset ordering is simulator-only and no wiki source can settle
   it.** In `sts_lightspeed` the conversion happens *inside* the
   `choice == MONSTER` branch, so `monsterChance` **still resets to 0.10** even
   though the room became an event. An implementation that checks the room type
   *after* the swap would increment instead — and the two drift apart over a run
   while both looking correct in any single-room test.
   **Follow the simulator here**, and record it as a derived-not-verified
   behaviour: it is an internal counter, invisible to a player except through
   long-run distribution, which is precisely why the wiki does not document it.
3. ✅ **Tiny Chest** forces every 4th `?` to TREASURE via a relic counter
   (0→3, reset on fire), *before* the roll — and the forced TREASURE then feeds
   the normal drift block, resetting `treasureChance`. Wiki: *"Every 4th ? room
   is a Treasure room."*

**Shrine vs event:** `generateEvent` rolls `SHRINE_CHANCE = 0.25` first. So a `?`
that resolves to EVENT is 25% a shrine, 75% a regular event, falling back to the
other list when either is exhausted.

✅ **`SHRINE_CHANCE = 0.25` is confirmed by the decompiled game**
(`AbstractDungeon.shrineChance = 0.25f`, read in `generateEvent`). No wiki source
states it; the game is the stronger source (`events.md` §2.2).

Note also that several "one-time" events (All-Knowing Skull, The Joust, Secret
Portal) are **internally treated as shrines**, which matches `Events.h` drawing
them through the shrine path rather than the per-act event lists. Confirmed:
`getShrine` draws from `shrineList` plus the gated one-time list.

#### The shrine re-entry bug — reproduce it

[Correlated Randomness in Slay the Spire](https://forgottenarbiter.github.io/Correlated-Randomness/)
documents a **bug in the real game**: after encountering a shrine event, the
first `?` room re-entered has roughly an **80% chance of being a regular enemy
encounter**, under some circumstances — the result of a coding error, not a
designed mechanic.

**DECIDED (Rob, 2026-08-14): reproduce it. Stay faithful to the game.**

The one real argument against reproducing a bug is that it might be patched,
turning today's parity into tomorrow's divergence. **That argument does not apply
here: Slay the Spire 1 is no longer being updated.** The game is a fixed target,
so its behaviour — including its bugs — is a stable specification rather than a
moving one.

That settles the general principle too, and it is worth stating once:

> **"Faithful to Slay the Spire" means faithful to the shipped artifact, not to
> the designers' intent.** Where they differ, the shipped artifact wins. An agent
> trained against the intended-but-nonexistent version is trained against a game
> nobody plays.

Consistent with what we already do: both `sts_map_oracle` and `sts_lightspeed`
chase bit-exact RNG including quirks. (This line also cited Neow's no-op
`r.random(0,0)` as preserved; that draw only matters to a bit-exact port, and
the engine does not draw it, `neow.md` N4.)

✅ **Mechanism found (2026-10-22, `events.md` §2.3; Rob E2).** The `?` roll draws
from a copy of `eventRng` and keeps the copy, so the stream advances one draw.
The event pick then draws from a second copy and discards it, so the stream does
not advance. The next `?` roll therefore reads the same float as this event's
shrine check. After a passed check (below 0.25) the next `?` is a fight with
probability `monsterChance / 0.25`, 80% at 0.2; after a failed one it cannot be a
fight while `monsterChance` is at most 0.25. Built by keeping one persistent
event stream for the run and copying it for the pick; the parity test asserts
that equality, not an outcome rate.

### 4.2 Run-content generation

From `sts_lightspeed` `src/game/GameContext.cpp`. This section was previously
listed as "entirely unspecified"; it is now specified except where marked.

#### Gold

| source | amount |
|---|---|
| normal combat | `treasureRng.random(10, 20)` |
| elite combat | `treasureRng.random(25, 35)` |
| boss combat | `100 + miscRng.random(-5, 5)` |

Golden Idol adds `round(gold * 0.25)` in all three cases. (Ascension ≥13 scales
boss gold to 75% — not reachable at our pinned A0, §3.0.)

A normal combat whose monsters all escaped pays no gold. A killed thief's stolen
gold is a separate reward, with no Golden Idol bonus (`thievery.md`).

#### Potion drops

```
chance = 40 + potionChance          // potionChance starts at 0
    // 0 instead for a normal combat whose monsters all escaped (thievery.md)
if White Beast Statue: chance = 100 // after the line above, so it overrides it
if (rewards already on the room's list) >= 4: chance = 0
    // gold + the elite's relic(s) (+ stolen gold, keys) — NOT the card reward

if potionRng.random(99) >= chance:  potionChance += 10      // no drop
else:                               drop a potion; potionChance -= 10
```

⚠️ **Three things a naive implementation gets wrong.** The drift is **±10 and
symmetric** — it goes *down* on a successful drop, so it is not a one-way pity
counter. **A reward list already holding 4 items suppresses potions
entirely**, which couples potion drops to the gold and relic rewards. And the
**card reward is not on that list yet**: StS rolls the potion
(`AbstractRoom.update`: `dropReward()`, then `addPotionToRewards()`) before
the reward screen opens, and the card reward is created only then, in
`CombatRewardScreen.setupItemReward`. `sts_lightspeed` agrees: its formula
includes `cardRewardCount`, but every combat reward calls `addPotionRewards`
before `addCardReward`, so that term is 0 there. In Act 1 the list holds at
most gold and two relics (Black Star), so the suppression cannot happen; it
needs stolen gold (#49) or Act 4's keys. Correction #26.

#### Card reward rarity

```
roll = cardRng.random(99) + cardRarityFactor      // cardRarityFactor starts at 5

if room == BOSS: RARE

rareChance     = (room == ELITE ? 10 : 3)
uncommonChance = (room == ELITE ? 40 : 37)
if room != REST and N'loth's Gift: rareChance *= 3

roll < rareChance                  -> RARE
roll < rareChance + uncommonChance -> UNCOMMON
else                               -> COMMON
```

Drift, applied per card rolled:

| result | effect on `cardRarityFactor` |
|---|---|
| COMMON | `max(factor − 1, −40)` |
| UNCOMMON | **unchanged** |
| RARE | reset to `5` |

⚠️ Note the factor is **added to the roll**, so a *lower* factor makes rares more
likely — it drifts from +5 down to −40. Uncommon leaving it untouched is easy to
miss and would otherwise make rares far too common.

#### Elite relics

`returnRandomRelic(returnRandomRelicTierElite(relicRng))`, drawn from `relicRng`.
Black Star adds a second. Burning elites set `emeraldKey` — not applicable to v2
(key/Act 4 content is out of scope).

### 4.3 Shops

From `src/game/Shop.cpp` and `include/game/Shop.h`.

**Cross-checked against [wiki.gg — Shop](https://slaythespire.wiki.gg/wiki/Shop);
every figure below matched exactly** — stock composition, the 75 + 25 removal
progression, and the single 50%-off card. No corrections needed.

**Stock is 5 class cards + 2 colorless + 3 relics + 3 potions + 1 removal.**

| slot | contents |
|---|---|
| 0, 1 | two **Attack** cards, distinct, rarity rolled per slot |
| 2, 3 | two **Skill** cards, distinct |
| 4 | one **Power** card — **rarity upgraded: a COMMON roll becomes UNCOMMON** |
| 5 | colorless **UNCOMMON** |
| 6 | colorless **RARE** |
| 7–9 | relics — slots 0/1 by tier roll, **slot 2 is always the SHOP tier** |

**Relic shelves** (decompiled `ShopScreen.initRelics` and `rollRelicTier`,
`relic-effects.md` §6.32, Rob P1): slots 0/1 roll their tier on `merchantRng`
at **48/34/18**, not the 50/33/17 of elites and Dig. wiki.gg's Merchant page
says 50/33/17; the decompiled code and `sts_lightspeed` agree on 48/34/18,
which ships. Every shelf is popped from the **back** of its pool, and priced by
the relic's own tier (`relic.getPrice()`), which differs from the rolled tier
only after an empty pool falls through.
| 10–12 | potions |
| 13 | card removal |

**Shop rarity roll** differs from the combat-reward roll (§4.2):

```
BASE_RARE_CHANCE = 9        // vs 3 for combat rewards
BASE_UNCOMMON_CHANCE = 37
roll = cardRng.random(99) + cardRarityFactor
roll < 9                 -> RARE
roll >= 9 + 37           -> COMMON
else                     -> UNCOMMON
```

⚠️ Note it shares `cardRarityFactor` with combat rewards, so **shop purchases and
card rewards drift each other's rarity odds**. Another coupling to model rather
than treat as independent.

**Pricing**

| item | price |
|---|---|
| class card | `(int)(cardRarityPrices[rarity] * merchantRng.random(0.9, 1.1))` |
| colorless uncommon (slot 5) | `(int)(75 * random(0.9, 1.1) * 1.2)` |
| colorless rare (slot 6) | `(int)(150 * random(0.9, 1.1) * 1.2)` |
| relic | `round(relicBasePrice * merchantRng.random(0.95, 1.05))` |
| potion | `round(potionRarityPrices[rarity] * merchantRng.random(0.95, 1.05))` |

Cards truncate and relics and potions round (`MathUtils.round`, halves up),
which wiki.gg's ranges confirm: relics 143–158, 238–263 and 285–315
(`relic-effects.md` §6.33, P-a).

`cardRarityPrices = {50, 75, 150, …}` (common, uncommon, rare).
`relicTierPrices = {150, 250, 300, 999, 150, 300, 400}`.
`potionRarityPrices = {50, 75, 100}`.

**One card slot of the first five is half price**:
`saleIdx = merchantRng.random(4); prices[saleIdx] /= 2`. This is the discount
slot §5.2 block 19 must expose.

**Card removal:**

```
cost = 75 + 25 * shopRemoveCount      // BASE_REMOVE_PRICE + REMOVE_PRICE_INCREASE
Membership Card: round(cost * 0.5)    // with or without The Courier
else The Courier: round(cost * 0.8)
Smiling Mask: flat 50, over both
```

`shopRemoveCount` is **per-run, not per-shop** — removal gets permanently more
expensive each time it is used. That is run state, and it belongs in `RunState`.

**Discounts** (decompiled `ShopScreen.init` and `applyDiscount`,
`relic-effects.md` §6.33): after the sale card is halved, every price is
rounded times 0.80 if The Courier is held, then rounded times 0.50 if
Membership Card is, one discount at a time. Removal is recomputed from its
base for each, so with both relics it is base × 0.50, not × 0.40 (Rob C2);
Smiling Mask's 50 overrides both. Membership Card bought in a shop applies
its discount to the rest of that shop at once. (Ascension ≥16 adds ×1.10 to
the shelf, not removal — not reachable at A0.)

**The Courier's restock** (`relic-effects.md` §6.33): with The Courier held, a
card, relic or potion bought is replaced in its slot at once, on the floor's
shop generator. Removal is not restocked.

### 4.4 Neow

From `src/game/Neow.cpp`, **cross-checked against
[wiki.gg — Neow](https://slaythespire.wiki.gg/wiki/Neow)**.

> **Re-sourced from the decompiled game (2026-11-27, task #64): `neow.md` is
> the design, and it corrects this section in four places**, marked below: the
> Max HP amounts are a percentage, the no-op draw does not matter here, the
> card blessings have fixed rarities, and the drawback applies before the
> bonus.

#### The 4-option ruling, precisely

The wiki and `sts_lightspeed` appear to disagree, and resolving it *strengthens*
§8 rather than undermining it:

| source | says |
|---|---|
| wiki.gg | **two or four** blessings — two if you did not reach the Act 1 boss on your previous run, four if you did |
| `sts_lightspeed` | `getOptions` returns `std::array<Option,4>` **unconditionally** |

They do not actually conflict. `sts_lightspeed` is a **single-run simulator with
no cross-run history**, so it cannot evaluate the condition and always takes the
4-option branch. That is the same reason §8 gives for our ruling.

**So: two independent projects diverge from the real game in the same direction,
for the same structural reason.** Our divergence is confirmed, and now precisely
statable:

> The real game shows 2 blessings to a player who has not yet reached the Act 1
> boss, and 4 otherwise. Mini-spire has no cross-run state, so it always shows 4.
> **A mini-spire run is therefore equivalent to a real run by a player who has
> previously reached the Act 1 boss** — never to a first-ever run.

That belongs in the README divergence table (§9) in exactly those terms, because
it is the difference between "we simplified" and "we pinned a well-defined
branch".

Each option is a `(Bonus, Drawback)` pair. Generation:

| slot | bonus | drawback |
|---|---|---|
| 0 | `random(0,5)` from tier 1 | **NONE** |
| 1 | `6 + random(0,4)` from tier 2 | **NONE** |
| 2 | from a pool **selected by the drawback** | `2 + random(0,3)` |
| 3 | **always `BOSS_RELIC`** | **always `LOSE_STARTER_RELIC`** |

**Tier contents wiki-confirmed (2026-08-14)** — counts match `sts_lightspeed`'s
index ranges exactly: 6 / 5 / 7.

| tier | contents |
|---|---|
| 1 (idx 0–5) | choose 1 of 3 cards (common or uncommon at 67/33, never rare) · random rare card · remove a card · upgrade a card · transform a card · choose 1 of 3 uncommon colorless |
| 2 (idx 6–10) | 3 potions · random common relic · **+8 Max HP** · Neow's Lament · 100 gold |
| 3 (idx 11–17) | choose 1 of 3 rare colorless · remove 2 · rare relic · choose 1 of 3 rare cards · 250 gold · transform 2 · **+16 Max HP** |
| drawbacks | **−8 Max HP** · `floor(hp/10)*3` damage · obtain a curse · lose all gold |

#### Max HP changes are 10% of Max HP (corrected 2026-11-27, `neow.md` N1)

The decompiled `NeowReward` sets `hp_bonus = (int)(maxHealth × 0.1f)` in its
constructor: the tier-2 gain and the Max HP loss are `hp_bonus`, the tier-3
gain `2 × hp_bonus`. For the Ironclad at 80 Max HP that is **+8, +16, −8**.

This section used to say the opposite: that the amounts are flat
per-character values and the percentage reading a coincidence of the
Ironclad's 80, so "implement the flat values anyway". That came from wiki.gg,
whose Silent row is +6 / +12 for the gains and −7 for the loss. The code
computes all three from one `hp_bonus`, which is 7 for the Silent's 70, so the
wiki's row contradicts both itself and the code. `sts_lightspeed`'s
`TEN_PERCENT_HP_BONUS` names were right, and are the game's own names. Rob
ruled the decompiled formula (N1).

Drawbacks: −10% Max HP · lose all gold · obtain a curse · HP damage ·
lose starter relic.

⚠️ **The damage drawback is not "30%".** `sts_lightspeed` labels it
`"Take 30% Hp damage."`, but wiki.gg gives the actual formula:

```
damage = floor(currentHp / 10) * 3
```

These differ. At 75 HP: `floor(7.5) * 3 = 21`, where a literal 30% would be 22.5.
**Implement the floor-based formula**, and treat the simulator's display string
as a label rather than a spec — a case where the wiki is the better source.

#### Black Blood is unreachable in Act 1 and is cut from `RELICS`

wiki.gg: *"Cannot switch to the stronger version of your character's Base
Relic."* For the Ironclad that means **Black Blood is never offered by Neow** (it
is the upgraded Burning Blood).

Neow is the *only* boss-relic source in v2.0.0 — post-boss relic awards happen
after the Act 1 boss, which is where the run ends — and **no Act 1 event grants a
boss relic**. So Black Blood cannot enter an Act 1 run by any path.

**It is therefore excluded from `RELICS` entirely** (Rob, 2026-08-27), leaving 21
of 22 boss relics. Keeping it would reserve an index the agent can never observe
set and can never select — see §5.1's no-dead-indices rule.

Slot 2's bonus pool depends on its drawback (e.g. NO_GOLD excludes the
250-gold bonus, CURSE excludes remove-two). `PERCENT_DAMAGE` draws from all of
tier 3.

**`r.random(0, 0)` at the end of `getOptions` (corrected 2026-11-27, `neow.md`
N4)** is slot 3's pick from its one-item list. It would matter to a bit-exact
port of `java.util.Random`, where skipping it desynchronises every later draw.
Our streams are `mt19937` seeded by splitmix and never line up with StS's, so
there is nothing to stay in step with: the engine does not draw it (Rob N4).
This paragraph used to require it.

**Order (`neow.md` §2.2):** the drawback applies first, then the bonus, and the
curse drawback's curse arrives after the bonus has opened its screen, so
Transform two cannot pick it.

#### Boss relics reach the run through Neow

Neow's slot 3 is *always* a boss relic, offered on floor 0 in exchange for the
starter relic — so **21 of the 22 are reachable in every run**, before the first
fight (all but Black Blood, below).
No *post-boss* relic is ever awarded, since the run ends at the Act 1 boss, but
that was never the only source.

Consequences:

1. **`RELICS` includes 21 boss relics** — all but Black Blood; see §5.1.
2. **Burning Blood can be lost**, so the relic multi-hot must represent a run
   with no starter relic. Any code assuming Burning Blood is always present is
   wrong.
3. **A boss relic on floor 0 is a large swing** — this is a real strategic
   decision the agent must be able to see and take, not an edge case.

## 5. Observation

Flat `Box(float32)`, one vector. **Unified** — combat and non-combat share one
observation, so a researcher may split it but the environment does not prescribe
one (`observation-space.md` §1; the environment ships the superset).

### 5.1 Vocabulary scoping

**The counts are not "how many exist in Slay the Spire". They are "how many are
reachable in v2.0.0's scope"**, and the scoping rules are the design decision —
counting is mechanical once they are fixed.

Rules:

1. **Ironclad + colorless only.** Silent / Defect / Watcher cards and
   class-specific relics and potions are unreachable and excluded.
2. **Boss relics included** — Neow offers one on floor 0 of every run (§4.4).
3. **Blights excluded** — not part of the base game's normal run.
4. **Upgraded variants count separately.** v1.0.0's 189 counts `Strike` and
   `Strike+` as distinct ids, and rung ladders add more (§ `observation-space.md` §5).
   Any colorless or curse count must be expanded the same way.
5. **Act 1 reachability, strictly — no dead indices.** If an entity cannot enter
   an Act 1 run by *any* path, it is excluded from the vocabulary.

   **Rob's ruling (2026-08-27), and it governs the whole spec:**

   > We should generally strive to not have dead indices, in the obs or action
   > space. If it's not in Act 1, we can cut scope and not include them […] it
   > doesn't actually help for Act 1 or research and we decided that was the
   > scope. Let's not be building for Act 2 and beyond right now.

   A reserved-but-unreachable index is not free. It is a slot the agent must
   learn is always zero, a published number that overstates the problem size, and
   a claim about scope the environment does not honour. Acts 2–3 will change far
   more than vocabulary sizes, so they are a new layout version regardless —
   reserving now buys nothing.

#### Sourcing

Counted from
[`gamerpuppy/sts_lightspeed`](https://github.com/gamerpuppy/sts_lightspeed)
`include/constants/` — `CardPools.h`, `RelicPools.h`, `Potions.h`, `Events.h`.
These are **declared array sizes in a working simulator**, so they are
machine-checkable and re-verifiable, unlike a wiki page summary.

An earlier pass used wiki fetches and produced "Total: 19+" for potions with a
note that it was not exhaustive. **A summary that says "19+" is not a count**,
and an incomplete enumeration is indistinguishable from a complete one — the
same discipline CLAUDE.md records for grep. The numbers below replace that pass.

#### CARDS

| group | base | upgrades? | ids |
|---|---:|---|---:|
| Ironclad obtainable pool | 72 | yes | 144 |
| Ironclad starters (Strike, Defend, Bash) | 3 | yes | 6 |
| Searing Blow rung ladder | — | — | ~35 |
| Statuses (Slimed, Dazed, Burn, Wound) | 4 | — | 4 |
| **= v1.0.0 today** | | | **189** ✅ |
| **Colorless** | **35** | yes | **+70** |
| **Curses** (random pool) | **10** | no | **+10** |
| **Curse of the Bell** | 1 | no | **+1** |
| **CARDS** | | | **270** |

- Ironclad pool is `RarityCardPool::groupSize[0] = {20, 36, 16}` → 72, matching
  `cardPoolSize[0]`. Independently confirms our 189.
- Colorless is `srcColorlessCardPoolSize = 35`, split `{0 common, 20 uncommon, 15
  rare}`. Reachable via shop colorless slots and Neow's colorless blessings.
- Curses are `curseCardPoolSize = 10`: Regret, Injury, Shame, Parasite,
  Normality, Doubt, Writhe, Pain, Decay, Clumsy. **Curses do not upgrade**, so
  the doubling rule does not apply to them.

**Special curses, resolved by source (rule 5):**

| curse | source | Act 1? |
|---|---|:--:|
| **Curse of the Bell** | Calling Bell, a **boss** relic → Neow slot 4 | ✅ **included** |
| Necronomicurse | Necronomicon, a special relic from **Cursed Tome (Act 2)** | ❌ cut |
| Pride | not granted anywhere in `sts_lightspeed`; no Act 1 source | ❌ cut |
| Ascender's Bane | granted at **Ascension 10+**; §3.0 pins us at 0 | ❌ cut |

⚠️ **Not audited: v1.0.0's existing 189.** Rule 5 has been applied to everything
v2 *adds*, but the inherited 189 has not been re-checked for Act 1 reachability —
`Dazed` in particular may have no Act 1 source. Cutting it would change shipped
v1.0.0 behaviour, so it is a separate question, not a silent inclusion.

#### RELICS — Ironclad pools

*Confidence: derived-not-verified — see the note below.*

| pool | count |
|---|---:|
| Starter (Burning Blood) | 1 |
| Common | 33 |
| Uncommon | 30 |
| Rare | 28 |
| Shop | 17 |
| Boss | 22 − 1 = **21** — Black Blood unreachable (§4.4) |
| **subtotal** | **130** |
| Special / event-granted | **10** of 20 — see below |
| **RELICS** | **140** |

**Cross-check.** `Relics.h`'s `relicTiers[]` array holds **181** entries (180 + an
`INVALID` sentinel) with tiers: 36 common, 36 uncommon, 34 rare, 30 boss, 20
special, 20 shop, 4 starter. Subtracting other-class relics gives exactly the
Ironclad pool sizes above (36→33, 36→30, 34→28, 30→22, 20→17, 4→1). **Two
independently declared structures agree**, which is the strongest confirmation
available short of enumerating the wiki.

#### Special relics: 10 of 20 are Act 1-reachable

`SPECIAL`-tier relics are granted by specific events rather than drawn from a
pool, so there is no act gate to read — reachability had to be traced per relic.

**Included (10):**

| relic | source | why Act 1 |
|---|---|---|
| Neow's Lament | Neow blessing, tier 2 | floor 0 |
| Golden Idol | **Golden Idol** event | `Act1::events` |
| Odd Mushroom | **Hypnotizing Colored Mushrooms** | `Act1::events` |
| Warped Tongs | **Ominous Forge** | one-time, ungated |
| Spirit Poop | **Bonfire Spirits** | one-time, ungated |
| Face of Cleric · Ssserpent Head · Gremlin Visage · N'loth's Hungry Face · Cultist Headpiece | **Face Trader** | one-time, gated `act == 1 \|\| act == 2` |

**Excluded (10):**

| relic | source | act |
|---|---|---|
| Bloody Idol | Forgotten Altar | 2 |
| Mutagenic Strength | Augmenter | 2 |
| Necronomicon · Nilry's Codex · Enchiridion | Cursed Tome | 2 |
| Red Mask | Masked Bandits | 2 |
| N'loth's Gift | N'loth | 2 |
| Mark of the Bloom | Mindbloom / The Moai Head | 3 |
| Circlet · Red Circlet | awarded only when *every* relic is already collected | unreachable in 16 floors |

**Two of these could not be resolved from `sts_lightspeed` at all.** Gremlin
Visage and Cultist Headpiece appear only in its enum and name tables — the
simulator never grants them. The wiki supplied the answer: all five "face"
relics come from **Face Trader**, which is Act 1–2. Another case where the
reimplementation is incomplete and the cross-check is what closed it.

⚠️ **Residual uncertainty.** The common/uncommon/rare/shop pools are assumed
fully Act 1-reachable. That holds for the ones checked, but individual relics can
carry their own spawn conditions (Tiny Chest, for instance, only spawns below
floor 36 — a *cap*, so Act 1 is fine). A per-relic sweep of those 108 has not
been done.

Per-class pools differ (Ironclad rare is 28, Defect 26, Watcher 27), so the
**Ironclad-specific arrays are the right source** — a generic total would be
wrong.

⚠️ **Confidence note.** These are `sts_lightspeed`'s declared `std::array`
literals: compiler-checked and re-verifiable, but **not independently confirmed
against the wiki**, and the wiki cannot confirm them by fetch — a summarising
fetch under-counts silently. Real verification means enumerating wiki category
listings item by item. See `prior-art-sts-lightspeed.md` §7.8 and §15.

⚠️ Still unhandled: Circlet / Red Circlet, awarded when every relic is collected.

#### POTIONS = 33

`Potions.h`: `potionPool[4][33]`, `poolSize = 33`. Per class, so 33 for Ironclad.

#### EVENTS = 25 reachable in Act 1

| group | count |
|---|---:|
| `Act1::events` | 11 |
| `Act1::shrines` | 6 |
| `oneTimeEventsAsc0`, **act-gated to Act 1** | **8** of 14 |
| **total** | **25** |

The one-time list is **14 at Ascension 0 and 13 at Ascension 15** (Note For
Yourself drops out) — a second place the §3.0 ascension pin changes a count. Of
those 14, `canAddOneTimeEvent` gates **6 out of Act 1** entirely; see §6.3 for
the per-event table.

**`EVENT_OPTIONS = 56`** — counted per event in §6.3, not estimated (58 before
Rob's E4 ruling, 2026-10-22).

#### Required engine change: `CardData` needs `rarity` and `color`

**`CardData` has neither today.** Its fields are name, cost, damage, hits, block,
target, debuffs, powers, `CardType`, exhaust, ethereal, unplayable.

v2 needs both: **rarity** drives card-reward rarity rolls (§4.2) and shop
pricing, and **color** separates Ironclad from colorless in shop stock. Adding
them touches all 189 rows of `CARD_DATABASE`, and is a prerequisite for
run-content generation rather than only for counting.

### 5.2 Layout

> **As built: `run-env.md` §4.2 (Rob, 2026-11-28, O1–O8).** The run
> observation is 6,761 floats: `CombatEnv`'s 4,391 (its 4,111 plus the relic
> blocks 8 and 9) as the prefix, then 2,370 run-only. `run-env.md` §4.1
> recounts each row of the table below against the code, and the table is kept
> for its rationale. What changed:
>
> - gold, the belt and the relics are in the prefix;
> - block 6 is 3 floats and 6b is 10;
> - block 18 is gone, because the combat choice block holds the run's card
>   screens (O3);
> - block 19 is the shop shelf only;
> - queued rewards (64), event options on screen (56) and potion rewards
>   waiting (33) are new;
> - block 16, the boss, comes with #8.

| # | block | size | contents |
|---|---|---:|---|
| 1 | player | 34 | unchanged from v1.0.0 |
| 2 | enemies | 220 | unchanged — 5 slots × 44 |
| 3 | combat piles | 5 × 270 = **1,350** | unchanged shape, wider vocabulary |
| 4 | turn | 1 | |
| 5 | phase | 8 | one-hot over §4 |
| 6 | run scalars | 6 | floor, gold, card-removal price, potions-held, potion-slots, removal-used-this-shop (**no ascension, no act — §3.0**) |
| 6b | event parameters | **4** | numeric stakes of the live event — see §5.2.1 |
| 7 | master deck | **270** | count per card type |
| 8 | relics held | **140** | multi-hot — **in `CombatState`** (§3.0.1) |
| 9 | relic counters | **140** | the number drawn on the relic icon; 0 where none |
| 10 | bottled cards | **270** | see §5.7 |
| 11 | potions | **33** | **count vector**, not slots — see §5.6 |
| 12 | map node types | **735** | 105 × 7 (6 generated types + "no room") — see §5.4 |
| 13 | map out-edges | 315 | 105 × 3 (edges reach columns c−1, c, c+1 only) |
| 14 | map visited | 105 | path walked so far |
| 15 | map column | 7 | current column; the floor is already in §6 |
| 16 | boss identity | 3 | one-hot — Act 1 has exactly 3 bosses (Slime Boss, Hexaghost, The Guardian); visible from floor 1 |
| 17 | current event | **25** | one-hot over reachable Act 1 events (§5.1); zero outside `event` |
| 18 | pending purpose | **~6** | which card-selection purpose is live (§6.1). Its values follow from which grids can be open (`run-env.md` R2, R3), and it is sized in that document's step 2 |
| 19 | offer prices | 270+140+33 = **443** | see §5.9 |
| 20 | Neow blessings | 19 + 4 = **23** | the 19 bonuses offered (multi-hot), and slot 2's drawback (one-hot of 4); zero outside `neow`. The amounts follow from the player block's HP and Max HP. Recorded for task #9, not built (`neow.md` N6) |
| 21 | closed chest | **3** | one-hot of the waiting chest's size (small, medium, large), the part of a closed chest a human sees; zero unless a chest waits (Cursed Key, §4). Recorded for task #9, not built (`treasure-room.md` §4.5) |

**Total = 4,141 floats** (**2.34×** v1.0.0's 1,772; 4,138 before block 21, 4,115 before block 20). Dominated by the pile planes
and the map.

> **Rulings for when the observation work is sequenced (Rob, 2026-09-14).** The
> observation is **not** current work. These were settled early and are recorded
> so they are not argued again.
>
> - **Env ownership: prefix layout.** `CombatEnv`'s observation is a prefix of the
>   run observation. The run env appends run-only blocks after it. This keeps
>   §3.0.1's complete standalone combat env, leaves no always-zero run blocks in
>   it (§5.1 rule 5), and a policy can still move between the two envs.
>   *Consequence:* the combat-visible blocks (relics 8, counters 9, potions 11,
>   and any others a fight shows) must come before the run-only blocks, so the
>   order in the table above changes when this is built.
>   Rejected: one 4,115 layout with run blocks zeroed in `CombatEnv` (~1,800 dead
>   floats), and a v2 obs for the run env only (contradicts §3.0.1).
> - **In-combat choices: leaning towards stretching blocks 18 and 19. Not final.**
>   *(Superseded: the combat choice block was built instead (Stage 4c), and
>   from 2026-11-28 it also holds the run's card screens, `run-env.md` O3.)*
>   v1's choice channel (header + 270 × 3) is retired with `payload_id` (§6.2).
>   The pending-purpose block (18) would also cover combat choice kinds, and the
>   offer block (19) would mark selectable cards at `cost + 1`. Open: block 19
>   would carry two meanings; the source card must stay visible (Burning Pact and
>   True Grit+ are the same kind of choice with different value); and
>   generated offers (Discovery) are in no pile.
> - **Blocks are added as their data sources land**, not laid out ahead of time
>   with zero writers. Each addition bumps the layout version (§10.4).
> - **Queued card rewards are observed (Rob, 2026-11-25, `relic-effects.md`
>   §6.31 O3).** StS shows every card reward on a screen at once, and a human
>   can open each before taking any: Prayer Wheel's two, Orrery's five. The
>   engine resolves them front first in roll order, which loses nothing
>   mechanically (no reward changes another), so the observation must show
>   every reward in `RunState::queued_card_rewards`, not only the one on
>   screen. No block carries them yet (task #9).
> - ⚠️ Stale row: the player block is **40** floats in code, not 34, after six
>   Powers were added (Vigor, Thorns, Plated Armor, Intangible, Buffer, Pen Nib
>   charge).

### 5.2.1 Event parameters (block 6b) = 4 floats

**The event one-hot says *which* event is live; it does not say what is at
stake.** "Lose 32 gold" and "lose 87 gold" are the same event and the same option
id, and a human sees the number. Under §1's parity rule the agent must too.

Entity-valued offers are **already covered** — an event offering a specific card,
relic or potion marks it in block 19 at `cost + 1` (§5.9), and event rewards
being free is exactly the case the `+1` exists for. What is left is purely
numeric, and for Act 1 it is four values:

| slot | meaning | events that write it |
|---|---|---|
| 0 | HP amount 0 | Big Fish, Face Trader, Golden Idol, Shining Light, The Cleric, The Woman in Blue |
| 1 | HP amount 1 | Golden Idol |
| 2 | phase / attempts remaining | Dead Adventurer |
| 3 | gold at stake | World of Goop |

> ⚠️ **Incomplete (2026-10-22, `events.md` §6; Rob E10).** Checked against the
> decompiled events, three values a human reads are missing: **We Meet Again's
> gold offer** (rolled on entry, stated in the option), **Scrap Ooze's damage and
> chance** (stated in the option, rising with each failed attempt), and **Dead
> Adventurer's elite** (the intro text describes the body, which tells a player
> which elite it is). One correction: The Woman in Blue writes no HP amount at
> A0; its HP cost is Ascension 15 only. 6b is re-sized when it is built, with
> task #9, not before.

Zero outside an event. Normalise each by a **fixed constant** (§5.4), never by a
varying denominator.

**Why generic slots rather than per-event fields:** block 17's event one-hot is
always present and identifies the live event, so slot meanings are disambiguated
by it — the same argument that lets §6.1 share one card-selection block across
five purposes. Per-event fields would be wider and almost entirely zero.

⚠️ `hpAmount2` exists in `sts_lightspeed` but **no Act 1 event writes it**, so it
is not reserved (§5.1 rule 5). Dead Adventurer's phase also drives an escalating
encounter chance (`phase * 25 + 25`); the phase is observable, the derived
probability is not, which matches what a player can see.

### 5.3 How the map is encoded

The map is three blocks over the same 105 grid positions (15 rows × 7 columns),
plus the current column:

| block | shape | what it holds |
|---|---|---|
| 12 — node types | 105 × 7 | one-hot per position: 6 generated room types + "no room here" |
| 13 — out-edges | **105 × 3** | for each position, does an edge run to column `c−1`, `c`, `c+1` on the row above |
| 14 — visited | 105 × 1 | the path walked so far |
| 15 — column | 7 | current column (the floor is already in block 6) |

**Edges are 3 wide, not 105 wide, because StS edges are structurally local.** A
node can only connect to the three positions diagonally-up-left, up, and
up-right. A full flattened adjacency matrix would be 105 × 105 = 11,025 floats
and would be **99.7% zeros** — every entry outside those three offsets is
structurally impossible, not merely absent.

So block 13 is a *local* edge mask: 315 floats, lossless, no wasted capacity. An
off-grid neighbour (column 0 has no `c−1`) is a hard 0.

### 5.4 Layout conventions — RATIFIED (Rob, 2026-08-29)

Block sizes alone are enough for two implementers to produce incompatible
buffers. These conventions close that, and are **ratified** — they go into a
header as `constexpr` constants with `static_assert`s against the code that
writes them, and everything downstream reads them rather than re-deriving.

| convention | choice | why |
|---|---|---|
| **Map flattening** | **floor-major**: `index = floor * 7 + column` | The current floor's 7 positions are then **contiguous**, which is what both the renderer and any incremental-update path want. Column-major scatters them by 15. |
| **Floor ordering** | floor 0 at index 0, ascending | Matches `RunState::floor` directly; no arithmetic to get it wrong. |
| **Edge slot order** | `[c−1, c, c+1]` ascending | Matches the generator's own ordering (`sts_map_oracle` edges reach `c−1, c, c+1`), so the port needs no remapping. |
| **Nonexistent neighbour** | hard `0.0` | Column 0 has no `c−1`. Structurally impossible ≠ "absent"; both read as 0, and no third value is needed because the node-type block already marks empty positions. |
| **Room type one-hot order** | `None, Monster, Elite, Unknown, Rest, Shop, Treasure` | **7 wide.** `None` first at index 0 so a zeroed buffer means "no room", the correct default for an unallocated map. |
| **Normalisation** | per-block **fixed constants**, published beside the offsets | Never a varying denominator — `run-reward.md` records the `hp/max_hp` bug. |
| **Offsets** | `constexpr` in a header, surfaced to Python | Exactly as `combat_env.h` does today. Re-deriving offsets caused the `TURN_NUMBER = OBS_SIZE − 1` bug. |

#### There is no separate "Event" room type (Rob, 2026-08-29)

An earlier draft listed **both** `Event` and `Unknown`, making the one-hot 8 wide.
That was a duplication of the same node, and §4.1 already contradicted it by
counting "six types plus no-room" — seven.

**`Unknown` *is* the `?` node.** Map generation calls it `EventRoom`, it is
displayed `?`, and its contents are rolled **on entry** (§4.1). So:

- Before entry it is `?` to the player, so it is `Unknown` in the observation.
- On entry it becomes a monster fight, shop, treasure or event — and **that is
  reported by the phase one-hot (block 5), not by the map block.**
- Afterwards the node is behind you. **The StS map is strictly forward: there is
  no path back to a visited node.** So a resolved type in the map block would be
  information the agent can never act on.

A resolved-`Event` value would therefore be a channel that is only ever set for
rooms already spent — the definition of a dead index (§5.1 rule 5).

⚠️ **The one thing this does hide, and it is correct that it does.** The `?`
resolution drift (§4.1) is hidden state, inferable only from *which* outcomes
previous `?` rooms produced. A human infers it by remembering. Under this
encoding the agent observes each resolution transiently — through the phase
one-hot at the moment of entry — and must likewise remember to infer the drift.

That is the right parity: the information is observable when it happens, and
retaining it is **memory, not observation**. Adding a resolution-history channel
would hand the agent perfect recall a human does not have. This is precisely the
partial observability M4 (memory architectures) exists to study.

⚠️ **The 7 room types are a *different* 7 from §4's phase enumeration.** Phases
include `neow`, `card_reward` and `combat`, which are not map positions; room
types include `None`, which is not a phase. **Do not share an enum between
them** — they look interchangeable and are not.

**Required:** a `static_assert` tying each block's published offset to the code
that writes it, mirroring how `kTurnObsIndex` is asserted against its writer
today. That assertion is what turns a layout doc into an enforced contract.

### 5.5 Count vectors and multi-hots: the learning cost

A fair question. The answer is *not in the way people usually fear, but there is
one real cost.*

**What is fine:**

- **Sparsity is normal.** A 250-wide deck vector with ~15 non-zero entries is
  exactly what DouZero (card matrices), gym-locm and the MTG work feed to dense
  nets. Large sparse binary/count input is routine.
- **Counts carry real information** that a multi-hot destroys: three Strikes
  plays very differently from one. Using counts is correct, not a compromise.
- **The dimensionality itself is cheap.** A 4,200-float input into a 512-unit
  layer is ~2M parameters — small by any modern standard.

**What actually needs care:**

- **Scale mismatch.** One-hots are 0/1; a deck count can be 5; gold reaches ~999.
  Feeding raw gold beside a one-hot means the first layer sees wildly different
  magnitudes. Normalise — but **by a fixed constant, never by a varying
  denominator.** `run-reward.md` records exactly this bug: dividing by current
  `max_hp` made gaining Max HP *lower* the value.

**The one real cost — and it is a genuine one:**

- **No parameter sharing across entities.** In a count vector, index 137 is just
  a coordinate. The network learns "card 137" from scratch, and learns nothing
  about it from having learned card 138 — even if they are Strike and Strike+.
  With ~15 card types seen per run and 250 in the vocabulary, most of the input
  space is visited rarely. §14 flags the same problem for the action space.

**Why the environment should still ship count vectors:** the fix is an
*architecture* — embeddings per card id, summed or attended over, giving
generalisation across cards. That is a feature extractor bolted on top, and by
**principle 3 it is the researcher's choice, not the environment's**. Count
vectors are lossless and algorithm-agnostic; an embedding layer can be built
from them, but a count vector cannot be recovered from someone else's embedding.

So: correct default, real limitation, documented rather than designed around.
This is worth a paragraph in the README when v2 ships — it is precisely the kind
of thing a researcher picking up the env wants told up front.

### 5.6 Potions are a count vector, not slots

`POTIONS` wide, value = how many of that potion are held. **Not** `slots ×
types`. Potion Belt (5 slots) and Ascension 11 (2 slots) then work with no shape
change, and potions match the pile-plane pattern instead of being the one
slot-indexed thing in the observation.

### 5.7 Bottled cards fit in one plane

Bottled Flame / Lightning / Tornado each bottle a specific card, which a human
sees. Naively that is 3 × CARDS. It is not needed: **each bottle constrains a
different card type** (Flame→Attack, Lightning→Skill, Tornado→Power), so "this
card is bottled" (block 10) plus "which bottles I hold" (block 8) determines
which bottle holds it. Lossless at one third the cost.

### 5.8 Relic order

Relic trigger order is acquisition order. Block 8 is unordered, so two states
with the same relics acquired in different orders alias.

⚠️ **Known limitation, accepted for v2.0.0.** Encoding order costs
`RELICS × RELICS` or an ordered index list. Revisit only if a real Act 1 relic
pair is found whose order changes an outcome.

### 5.9 Offer prices — and the aliasing trap

One float per entity: **`cost + 1` if currently offered, `0` if not.**

*(As built, `run-env.md` §4: this block is the shop's shelf, with the cheapest
unsold copy of each card. A card reward is in the choice block (O3), and
potion rewards have a block of their own.)*

The `+1` matters. Card rewards, Neow blessings and event rewards are
**free**, so a plain cost would encode 0 — identical to "not offered" — and a
three-card reward screen would be bit-identical to an empty one. That is a
§1.1 aliasing defect. An off-by-one on a magnitude costs nothing; invisible
offers are fatal.

**Do not rely on the action mask to convey what is offered.** Verified in
`sb3-contrib`: `MaskableActorCriticPolicy.forward` computes
`values = self.value_net(latent_vf)` from the observation, then applies masking
to the policy distribution only. **The value head never sees the mask.**

⚠️ This block is ~460 floats, nearly all zero outside a shop. It is the least
satisfying part of the design. Retained because the alternatives all reintroduce
rank-indexing.

### 5.10 Parity rules that are easy to get wrong

1. **Unknown map rooms must stay Unknown.** Room type is rolled *on entry*, not
   at generation. A human sees `?`. Encoding the resolved type gives the agent
   strictly more than a human — a §1 violation *in the opposite direction*,
   which is the failure mode nobody watches for. **Test this.**
2. **Draw-pile order stays hidden.** Unchanged from v1.0.0; the draw pile is a
   count map precisely so order cannot leak.
3. **The boss is visible from floor 1** (block 16). A human plans the act around
   it.

## 6. Action space

Flat `Discrete`, masked. **Stable indexing**: index *k* means the same thing in
every state, forever — never "the *k*th option offered".

| block | size | index means |
|---|---:|---|
| combat: card × cost × target | 271 × 5 × 5 = **6,775** | play a copy of card *c* that costs *k*, at enemy slot *t* (§6.5) |
| end turn | 1 | |
| map: choose node | 105 | move to grid position *p* |
| card selection: card × cost | 271 × 5 = **1,355** | pick a copy of card *c* that costs *k* — purpose comes from the live phase (§6.1, §6.5) |
| relic selection | **140** | pick relic *r* — **shop only** (§6.4) |
| potion: use × target | 33 × 5 = **165** | Fire/Fear/Weak/Poison potions target an enemy |
| potion: discard | **33** | |
| event option | **56** | globally-enumerated option id (§6.3); 58 until Rob E4, 2026-10-22 |
| rest option | **5** | rest, smith, lift, toke, dig — **no recall**, it is Act 4 content and would be a dead index (§5.1 rule 5) |
| purpose selection | **1** | open the shop's card removal (§6.1; 6 until `run-env.md` R3, Rob 2026-11-28) |
| take Max HP instead | 1 | Singing Bowl |
| decline / skip / leave | 1 | the run's one proceed action: skip a card reward, proceed past a potion screen, leave a shop or a campfire with nothing usable, cancel a cancellable grid, leave a chest closed, and in combat decline an optional choice (`run-env.md` §2.7). There is no separate proceed action (Rob, 2026-11-28) |
| neow blessing | **19** | one per Neow bonus, which names its slot (§4.4, `neow.md` N2). Appended after decline, so no earlier index moved |
| open chest | 1 | open the chest Cursed Key holds closed (§4, `treasure-room.md` C2). Leaving it closed is decline |
| potion selection | **33** | claim potion *p* from a reward screen, or buy it in a shop (`run-env.md` R1). Appended last |

**Total = 8,691** actions (8,661 before Burn+ widened the two card-indexed
blocks, `bosses.md` §5; 8,633 before the purpose block shrank to 1 and the
potion block was added; 8,632 before the chest action; 8,613 before the Neow
block; 8,615 until the event block lost two dead ids, §6.3).

Of that, **6,775 (78%) is the combat card×cost×target block**. It was 1,350
(card × target) until §6.5 added the cost dimension; the action count was 2,135
then. Everything the run layer adds comes to **831** plus the card-selection
block's cost dimension: 105 + 271 + 140 + 165 + 33 + 56 + 5 + 1 + 1 + 1 + 19 + 1
+ 33 (830 with 270 card types; 802 before `run-env.md` R1 and R3, 801 before the chest action, 782
before the Neow block; this line once said 786, which did not sum from the
table). Width is cheap: the mask walks the hand and the option
list, never the action space (`decision-points.md` §3).

### 6.1 The purpose collision

**The problem.** Card selection serves five purposes — take a reward, buy at a
shop, remove at a shop, transform (Neow/events), upgrade (Neow/smith). At a shop
"buy card *X*" and "remove card *X*" are legal *simultaneously* and would share
index `card_selection + X`.

**The resolution: selection is two-phase, because that is how the game works.**

In real Slay the Spire you never select a card in a vacuum. You click the removal
*service*, and only then does your deck open to pick from. You choose the Neow
blessing, then the card. You pick *Smith* at a campfire, then the card. **The
purpose is always chosen first, as a menu item, and the entity second.**

So the environment models it the same way:

1. An action in the phase's own menu selects the **purpose**
   (`buy_card` / `remove_card` / `smith` / `transform` / …).
2. The **card-selection block** then resolves, unambiguously, because exactly one
   purpose is live.

This is better than the alternatives on every axis that matters:

| | cost |
|---|---|
| **Two-phase (chosen)** | **no extra card actions; matches the real UI exactly** |
| Separate block per purpose | +5 × CARDS ≈ 1,250 actions, and diverges from the UI |
| `(purpose, entity)` tuple | abandons the flat space for a problem parity already solves |

**Observation requirement:** a `pending_purpose` one-hot (~6 values) so the agent
can tell *why* the card list is open. Without it, "choose a card to remove" and
"choose a card to upgrade" alias — §1.1. This is cheap and mandatory.

**Amended (Rob, 2026-11-28, `run-env.md` R2 and R3): one purpose action.** The
game's own menus choose most purposes. Buying a card is one click on it. Smith
and Toke are rest options, each opening a grid that can be cancelled, as
StS's `canCancel = true` grids are. Neow and the events choose through their
own options. That leaves the shop's card-removal service as the one purpose a
run selects by a purpose action. The two-phase principle is unchanged: the
removal grid opens first, and then card selection resolves unambiguously.

### 6.2 The positional option-slot channel is superseded

Two-phase selection means the card-selection block is unambiguous, so **card
choices are entity-indexed everywhere — in combat and out.**

That retires v1.0.0's positional option-slot channel, and it is exactly the fix
`decision-points.md` §5.2 identified as correct and rejected:

> "The fix that *would* work is to **index option slots by `CardId`** rather than
> by rank … It was rejected because it fits v1 only, not the v2 decisions that
> follow. Map paths, shop items, events and rest options have no `CardId`."

**That objection is now void.** Map positions, shop slots, events and rest
options each get their own entity-indexed block (§6), so nothing needs the
generic positional channel any more. The reason for the compromise is gone, along
with the compromise.

Consequences to carry out:

- `payload_id` disappears — the index *is* the identity.
- Ambiguity check: two cards of the same `CardId` in one pile are genuinely
  interchangeable (and rung IDs already make a grown Rampage a distinct `CardId`),
  so entity-indexing loses nothing.

  > ⚠️ **False once costs became per copy — amended by §6.5 (Rob, 2026-10-04).**
  > Madness, Enlightenment, Infernal Blade and Snecko Eye's Confusion give two
  > copies of one `CardId` different costs, and a human picks between them on
  > the card face. CardId alone then named "some copy", and a CardSelect took
  > the first option with that id, so a second copy could never be chosen. The
  > identity is now (`CardId`, cost).

#### What exactly is superseded in `decision-points.md`

Its **§5.3 "Canonical ordering (R2)"** declares slot order to be *part of the
public interface*:

> - **Card choices:** ascending `CardId`, deduplicated by type…
> - **Non-card choices (v2):** ascending natural index (map branch order, shop
>   slot order, event option order as authored).

That rule exists to *mitigate* rank-indexing — ordering slots by ascending
`CardId` makes slot *k* stable across states that share an option set. Under
§6.2 there are **no positional slots left to order**, so:

| §5.3 clause | status |
|---|---|
| card choices ordered by ascending `CardId` | **moot** — the action index *is* the (`CardId`, cost) pair (§6.5) |
| non-card choices by natural index | **superseded** — map/shop/event get their own entity blocks |
| "deduplicated by type; identical cards collapse to one slot" | **survives, and supports this change** — it already establishes that identical cards are interchangeable, which is why entity-indexing loses nothing |

⚠️ **Amend `decision-points.md` §5.3 explicitly** rather than leaving two
shipped design docs in contradiction. The mitigation was sound for v1.0.0; it is
obsoleted by removing the thing it mitigated.

### 6.3 Event options: one global enumeration

Rob's framing, which is cleaner than the spec's earlier `(event, option)` pair:

> Give all event options an ID. Entering a `?` room with three options exposes a
> `[EVENT_OPTION_SIZE]` action block, masked to just those three.

**Adopted — and it is the same construct stated better.** A global enumeration of
event options *is* a flattening of `(event, option)` pairs; the pair framing
implied two dimensions to index, which invited a needless second action
dimension. One flat block with masking is simpler and identical in expressiveness.

It also inherits the property §6 requires: **action *k* means the same option
forever.** "Take the gold from Big Fish" is one fixed index, never "the second
option on this screen".

#### `EVENT_OPTIONS = 56` — counted, not estimated

From `sts_lightspeed` `GameAction::getValidEventSelectBits`, which returns a
**bitmask of valid options per event** — the compact source for this, rather than
the ~1,400-line `chooseEventOption` switch. Recounted from the decompiled event
classes in `events.md` §5, which agree with every per-event figure below.

> **58 → 56 (Rob E4, 2026-10-22).** A screen with one option advances on its own
> (`events.md` §3.2), as a one-option choice already does in combat. Lab's
> "Search" and Wheel of Change's "Spin" are the only option on their screens, so
> their ids could never be chosen; §5.1 rule 5 removes them. The engine's
> `kNumEventOptions` is 56, asserted equal to `EventOption`'s count (`event.cc`).

| group | events | option ids |
|---|---|---:|
| Act 1 events | 11 | **29** |
| Act 1 shrines | 6 | **9** |
| One-time, **Act 1 reachable** | 8 | **18** |
| **total** | **25** | **56** |

**One-time events are act-gated, and most are not Act 1.**
`GameContext::canAddOneTimeEvent` gates each one:

| event | gate | Act 1? |
|---|---|:--:|
| Ominous Forge · Bonfire Spirits · Lab · Note For Yourself · We Meet Again | none (default `true`) | ✅ |
| Face Trader | `act == 1 \|\| act == 2` | ✅ |
| The Woman in Blue | `gold >= 50` | ✅ |
| The Divine Fountain | `player.isCursed()`: a curse other than Necronomicurse, Curse of the Bell and Ascender's Bane (decompiled; `sts_lightspeed` has `deck.hasCurse()`) | ✅ *(rare at A0 — needs a Neow curse drawback or an event curse, but reachable)* |
| Designer In-Spire | `(act == 2 \|\| act == 3) && gold >= 75` | ❌ |
| Duplicator | `act == 2 \|\| act == 3` | ❌ |
| Knowing Skull | `act == 2 && curHp > 12` | ❌ |
| N'loth | `act == 2 && relics.size() >= 2` | ❌ |
| The Joust | `act == 2 && gold >= 50` | ❌ |
| Secret Portal | `act == 3 && !speedrunPace` | ❌ |

So 6 of the 14 are unreachable in Act 1, removing 19 ids (Designer In-Spire 6,
Knowing Skull 4, N'loth 3, The Joust 2, Secret Portal 2, Duplicator 2).

**Sizing decision: `EVENT_OPTIONS` exact (58 then, 56 after E4) — do not reserve the other 19.**
The full-game enumeration is 77, but acts 2–3 would change far more than event
ids (new enemies, new encounters, new relic pools), so that is a new layout
version regardless. Reserving buys nothing and inflates every published number.

⚠️ This also settles §5.1's open question in the *opposite* direction from the
safe guess: the earlier note said counting all one-time events in was the safe
choice because a missing id costs a layout change. With the gates known, 6 events
are simply unreachable — including them would reserve dead indices the agent can
never use, which is its own (smaller) parity problem.

Per-event (max bit position used, since conditional options are masked in place):

| ids | events |
|---:|---|
| 1 → **0** | Lab · Wheel of Change — one option each, which advances on its own (E4) |
| 2 | Dead Adventurer · World of Goop · The Ssssserpent · Hypnotizing Mushrooms · Scrap Ooze · Shining Light · Transmorgrifier · Purifier · Upgrade Shrine · Duplicator · The Divine Fountain · Note For Yourself · Secret Portal · The Joust |
| 3 | Big Fish · The Cleric · Wing Statue · Living Wall · Golden Shrine · Ominous Forge · Face Trader · N'loth |
| 4 | Knowing Skull · The Woman in Blue · We Meet Again |
| 5 | **Golden Idol** — two phases on *disjoint* bit ranges (`0b11` then `0b11100`) |
| 6 | **Designer In-Spire** — five conditional options plus a fixed "leave" at bit 5 |
| — | **Match and Keep!** — returns 0, handled separately (§9 auto-resolve) |

**Three things this confirms:**

1. **Conditional options are masked in place, not renumbered.** Pleading Vagrant
   returns `0x7` with enough gold and `0b110` without — *the same bit positions*.
   The Cleric, Wing Statue, Living Wall, Purifier and others all follow this
   shape. Independent confirmation of the ruling above.
2. **Golden Idol proves multi-phase events need disjoint id ranges.** Its two
   phases use bits 0–1 and 2–4, commented *"map these to different selections"*.
   One event, five stable ids.
3. **Events carry internal state.** `gc.info.eventData` is a phase counter
   (Colosseum, Cursed Tome, Golden Idol). ⚠️ **`RunState` needs an event-phase
   field**, and it must be in the observation — a player can see which phase of
   an event they are in.

⚠️ **Do not inherit `BONFIRE_SPIRITS = 0`.** The comment says *"we skip the
select phase of this event"* — a deliberate simplification in `sts_lightspeed`,
not game behaviour. Bonfire Spirits asks the player to sacrifice a card, which in
our design is a **card-selection purpose** (§6.1), not an event-option id. It
contributes 0 to the 77 and one entry to the purpose enum.

**Conditionally-offered options get their own ids (Rob, 2026-08-15).** Where an
event branch is only available under a condition — enough gold, a relic held —
it is a **distinct id that the mask hides when unavailable**, not a shared id
whose meaning changes.

Same argument as everywhere else in §6: action *k* means one thing forever. A
shared id would make "pay 50 gold" and "leave" the same index under different
conditions, which is rank-indexing under another name — and it would alias two
genuinely different choices in the policy's output layer.

Note this is also why events need **no bespoke observation machinery**: block 17
holds the current event one-hot, the mask says which options are live, and the
option ids carry their own meaning. The earlier worry about events needing
individual carve-outs applies to their *effects*, not their encoding.

### 6.4 Relic selection is shop-only

There is no relic *selection* block for treasure or elites. Both grant a relic
automatically (§4), so the engine awards it — no decision, no action.

Relic actions exist only for **shop purchases**, where the player chooses which
of 3 relics to buy against a gold constraint. Boss relics, which *are* a real
choice, are structurally absent because the run ends at the Act 1 boss (§9).

### 6.5 Copies are addressed by (CardId, cost) (Rob, 2026-10-04)

**Ruling.** Both card-indexed blocks gain a cost dimension. A play is
(card, cost, target); a card selection is (card, cost). "Play a Bash that costs
0" and "play a Bash that costs 2" are different actions with fixed meanings.

**Why cost, and only cost.** Two copies of one `CardId` can differ in cost
(Madness, Enlightenment, Infernal Blade, Discovery, Snecko Eye's Confusion),
and a human picks between them by the number on the card face. How long a
discount lasts — this turn, this combat, until played — is not on the card face.
A human knows it only by remembering what caused it, a second-degree fact, so it
is not in the observation (Rob, 2026-10-04) and therefore not in the action
either. Prior art for this shape, chiefly Mahjong environments giving red fives
their own tile ids: [`../research/rl-action-representation.md`](../research/rl-action-representation.md).

**The cost column** of a copy is its effective cost (`instance_effective_cost`:
`free_once`, then the turn layer, the combat layer, the printed cost; Corruption
writes its 0 into the layers, pile-costs.md §4.1), from 0 to `kMaxCardCost` (4). **X-cost and unplayable cards use column
0.** Their cost never differs between copies, so the column carries nothing, and
a fixed column keeps one action per card.

**Mask.** Plays: each hand copy lights (card, its column, target) if it is
playable and affordable at its OWN cost. Choices: each option lights (card, its
column).

**The residual, and the tie-break.** Copies with the same (card, column) can
still differ in two ways:

- **the discount's layer**, which the card face does not show (the ruling above);
- **a Rampage or Searing Blow above its rung cap**, whose damage the card face
  DOES show. This is the above-cap aliasing `observation-space.md` §5 already
  accepted for the rung ladders. Nothing is lost relative to before §6.5, when
  a CardSelect took the first option with its id and a second such copy could
  not be chosen either.

One action then covers several copies, and the engine picks **the least durable
discount first**:

1. a turn-layer discount (expires at end of turn whether played or not);
2. printed cost or a combat-layer discount (survives being played);
3. `free_once` (spent by playing);

then the canonical `play_key` order, so the pick is deterministic. For plays
this never does worse than any other copy: the combat discount survives the play
and a free-once discount does not. For choices the one rule applies to every
kind; the known case where it is not the best pick is Dual Wield (copies inherit
the layers, so copying the durable copy is better). That is accepted: the agent
cannot see the difference it would be choosing on.

**Choices are deduplicated by (card, column)** — one option per action, with the
representative chosen by the tie-break. A menu whose only two copies differ
invisibly therefore offers one option and auto-resolves, where StS would open
the screen. The agent loses nothing it could observe.

**Observation.** Each choice option slot carries the option's cost column
(slot stride 3 → 4, +270 floats). Without it a pile choice — Exhume, Headbutt —
would offer (card, cost) actions whose costs the agent cannot see; the mask is
not an observation (§5.9: the value head never sees it). Hand copies already
show their costs in the hand's (card × cost) planes (`relic-effects.md` §6.28),
indexed the same way as the play action.

**What this retires.** `colorless-effects.md` D2 option A — "the cheapest copy is
the one played" — is gone: a play names its cost, so saving a combat-long
discount for a later turn is expressible. What remains is the invisible-layer
tie-break above, listed in §9's divergence table.

**Interface.** `kTotalActions` goes from 2,135 to 8,615, and every index after
the Combat block shifts. `encode_action` takes the cost column; `DecodedAction`
carries it. Python never computes a column: `CombatEnv.play_action(hand_index,
target)` and `choice_action(i)` return the action for a specific copy.

## 7. Reward

Fully specified in [`run-reward.md`](run-reward.md). Summary:

```
Φ(s) = α · floors_cleared(s) + β · (hp / HP_REF),   Φ(terminal) = 0   # HP_REF = 80
reward = terminal(win/loss) + γ·Φ(s′) − Φ(s)
```

Potential-based, so the optimal policy is provably unchanged for any α, β
(Ng, Harada & Russell 1999). **Two requirements must hold:** `Φ` must be 0 at
terminal states, and the shaping `γ` must equal the learner's.

### 7.1 The reward is configurable

**Users must be able to fall back to plain terminal win/loss, or supply their own
coefficients.** The env takes them as constructor parameters, following
`hp_reward_coeff` (ROB-52):

| parameter | default | effect |
|---|---|---|
| `floor_reward_coeff` (α) | tbd | dense progress signal |
| `hp_reward_coeff_run` (β) | tbd | HP as a resource in Φ |
| `gamma` (γ) | tbd | **must match the learner's** |
| `win_reward` / `loss_reward` | +1 / −1 | terminal |

`α = β = 0` is not a special code path — it makes `Φ ≡ 0`, so the shaping term
is identically zero and the reward *is* pure win/loss. Sparse reward falls out of
the same expression, which is why the parameter is safe.

⚠️ **Two things still to specify before implementation:**

1. **How v1.0.0's per-fight ±1 and `hp_reward_coeff` are suppressed inside a
   run.** A won fight is not a won *run*; if the per-fight terminal reward fires
   on every combat, the agent is paid nine times per run for something that is
   not the objective. Almost certainly: per-fight rewards are disabled when the
   env is in run mode, and `hp_reward_coeff` stays a v1.x-only knob.
2. **Defaults.** `run-reward.md` §7 leaves the α:β ratio and their ratio to the
   terminal reward open, with the one firm requirement that **the terminal reward
   dominates**.

`run-reward.md` §5 also requires logging the **raw unshaped return** alongside
the shaped one, so shaping never touches a reported metric.

## 8. Decision points

| phase | options | notes |
|---|---|---|
| Neow | **always 4 blessings** | see below |
| map | 2–4 next nodes | Wing Boots may allow ignoring edges — obs shows edges, mask shows legality |
| card reward | 3 cards (**4** with Question Card), or skip | Singing Bowl adds "+2 Max HP instead" |
| shop | 14 slots: 5 coloured cards, 2 colorless, 3 potions, 3 relics, 1 removal | multiple purchases; Courier restocks; prices are computed like `effective_cost` |
| rest | up to **5** | rest, smith, + Lift/Toke/Dig from Girya/Peace Pipe/Shovel. **Recall is excluded** — Act 4 only. Act 1 at A0 offers exactly rest and smith until relics land. |
| event | 2–4 | globally-enumerated option ids — see §6.3 |
| treasure | open, or leave closed | **only while Cursed Key is held**; otherwise a pass-through with no decision (§4, `treasure-room.md`) |
| combat | v1.0.0's action space | entity-indexed (§6.2) |

**Neow is always the 4-blessing set (Rob, 2026-08-13).** The real game offers a
reduced set when the *previous* run went badly — but an episode here is one run
with no history, and nothing persists across `reset()`. There is no state that
could select the reduced set, so the environment always presents the default
4-blessing screen.

This is a **deliberate, documented parity divergence**: real StS carries
cross-run state, and mini-spire does not. It belongs in §9's divergence list and
in the README, not buried here.

## 9. Shape-breakers: auto-resolve

Where a decision cannot be expressed, **the engine resolves it by a fixed
deterministic policy and the agent never sees it.** The content stays in the
game — the event still occupies a floor and consumes a room — where removing it
would change the run's distribution.

| case | policy |
|---|---|
| **Match and Keep!** (shrine: 12 face-down cards, 6 pairs, duplicate entities) | engine picks uniformly at random: each of the 5 attempts flips two face-down cards chosen uniformly from those left, with no memory of earlier flips, on the `AutoResolve` stream (Rob E9, 2026-10-22, `events.md`). It finds fewer pairs than a person, who remembers what was turned over |
| **Frozen Eye** (shows draw-pile *order*; informational, so auto-resolve does not apply) | **excluded from the shop pool** — the only true exclusion |

> **Cursed Key's closed chest left this table (#55, 2026-11-28).** It was
> listed as "the engine always opens the chest" until Neow made Cursed Key
> obtainable (`curse-effects.md` §6.4 D3). With Cursed Key held the treasure
> room is now a decision: open the chest, or leave it closed (§4,
> `treasure-room.md`).
>
> **Gambling Chip left this table (Rob, 2026-10-05).** It was listed as "engine
> discards nothing" because the engine could not express "discard any number".
> Multi-select (`colorless-effects.md` D1) added that for Purity, and Gambling
> Chip is now a real choice: Gambler's Brew's at the start of combat
> (`potion-effects.md` S5, §5.7).

**The cost:** a human makes these choices and the agent does not. A bounded,
documented parity divergence, strictly smaller than removing the content.

**These must be loud, not buried (Rob, 2026-08-13).** Every divergence in this
section gets its own **README section** once implementation is complete — not a
footnote in a design doc. The full list to publish:

| divergence | why |
|---|---|
| Match and Keep! resolved at random, without memory | subset choice over duplicate entities |
| Frozen Eye excluded from the shop pool | reveals draw-pile *order*; no way to show it |
| Neow always offers 4 blessings | no cross-run state exists (§8) |
| Note For Yourself always offers an unupgraded Iron Wave | the noted card is the one the previous run stored; with no previous run it is a fresh profile's default (Rob E8, 2026-10-22, `events.md`) |
| Relic order is insertion order | §5.4 — a real parity defect |
| **Copies that differ only invisibly share one action** | Actions name (`CardId`, cost), §6.5. Two copies at the same cost whose discounts differ in duration (turn, combat, until played) look identical on the card face, so the engine picks one: the least durable discount first. A human who remembers what caused each discount could choose otherwise. Replaced "the cheapest copy is the one played" (D2 option A, 2026-09-19), retired by §6.5 (Rob, 2026-10-04) |
| Ascension pinned at 0 | §3.0 |

A researcher comparing mini-spire win rates against CommunicationMod or
sts_lightspeed agents **cannot interpret the numbers without this table.** That
is the actual reason it goes in the README rather than politeness about
limitations.

### Boss relics are in scope

**Every run is offered a boss relic on floor 0**, as Neow's slot 3, in exchange
for the starter relic (§4.4). No *post-boss* relic is ever awarded — the run ends
at the Act 1 boss — but Neow makes 21 of the 22 reachable before the first fight
of every episode.

Consequences: `RELICS` includes 21 boss relics (§5.1); **Burning Blood is
losable**, so nothing may assume the starter relic is present; and the Neow
boss-relic swap is a real strategic decision the agent must see and be able to
take.

### Multi-select: deferred

The earlier claim was that multi-select "would be painful to retrofit", so the
shape should be reserved now. **Rob asked for that to be tested rather than
asserted. Having costed it: it is cheap to retrofit, so defer it.**

What multi-select needs, on top of what §6 already specifies:

| piece | cost | breaking? |
|---|---|---|
| A `confirm` action distinct from `decline` | 1 action | **no** — additive |
| A "currently selected" plane, `CARDS` wide | +250 floats | **no** — additive |
| Selections that accumulate instead of resolving immediately | a flag on the pending-choice record | **no** — new purposes only |

**Nothing on that list changes an existing index**, which is what made the
option-slot channel expensive to change and what makes this different. Under
two-phase selection (§6.1) the purpose already says how a selection resolves, so
a multi-select purpose slots in beside the single-select ones without disturbing
them.

**Decision: do not build it for v2.0.0.** No v2.0.0 decision is a subset choice
(Gambling Chip is auto-resolved, §9), and the retrofit is additive. Revisit when
a real multi-select case arrives.

> ⚠️ **Amended 2026-09-15: the premise was wrong, and the case has arrived.** Two
> reachable colorless cards are subset choices: **Purity** ("Exhaust up to 3
> cards") and **Forethought+** ("any number"). Neither needs the Confirm action
> or the accumulate flag costed above. Rob ruled they are **sequential single
> picks**: a picked card leaves the offer, Decline means "done", and every pick
> resolves together once the choice finishes. See `colorless-effects.md` D1.
> This section's table still stands for any future subset choice that cannot be
> framed that way.
>
> **Amended 2026-10-10:** two rows of that table are now built, inside the
> sequential model. The "currently selected" plane is the choice block's staged
> plane (`potion-effects.md` §3.3, #33), and a minimum-picks setting covers
> "choose exactly N" (Liquid Memories under Sacred Bark, S3). Gambling Chip, the
> case this section deferred, is a real choice.

**Why this is not the mistake `decision-points.md` records making.** That mistake
was shipping a *positional* channel that v2 then had to tear out — the shape was
wrong, and every index moved when it was fixed. Deferring an additive feature
whose cost has been enumerated is a different call, and the enumeration above is
what makes it safe. If any row of that table turns out to be breaking, this
decision should be revisited immediately.

## 10. Open questions

Everything that blocked implementation has been closed. What remains is one
ratification, one enumeration, and a set of items that are deliberately open.

### 10.1 Blocking implementation — none

**The design gate is closed (2026-08-29).** Every blocker has been settled;
what remains in §10.2 and §10.3 is imprecision we have chosen to accept and work
we have chosen to defer, neither of which gates a start.

The standing expectation, in Rob's words: *"any issues we have with it at this
point we'll discover during implementation."* That is the right posture now —
the design has been pushed as far as reading and cross-checking can push it, and
the next class of defect is the kind only a running engine surfaces.

**Closed 2026-08-29:**

- ~~Layout conventions ratification~~ (§5.4). Ratified.

- ~~Per-relic counter lifetimes~~ (§3.3). There is no per-relic variation: every
  relic carries one run-scoped int, loaded at fight start and written back at
  fight end. The section's own examples had Nunchaku and Pen Nib backwards, and
  the wiki says of both that the counter *"is not reset between turns or
  combats."*
- ~~Event-phase block sizing~~ (§5.2.1). Sized at **4 floats** by enumerating
  which numeric fields Act 1 events actually write. Entity-valued offers turned
  out to be already covered by block 19's `cost + 1`.

### 10.2 Known imprecision, accepted

| item | |
|---|---|
| **Common/uncommon/rare/shop relic pools** (§5.1) | Assumed fully Act 1-reachable. Individual relics can carry spawn conditions; a per-relic sweep of those 108 has not been done. The special, boss and starter tiers *have* been traced. |
| **v1.0.0's inherited 189 cards** (§5.1) | Rule 5 applied to everything v2 adds, but the existing vocabulary has not been re-audited — `Dazed` may lack an Act 1 source. Cutting it would change shipped behaviour, so it is a separate decision. |
| ~~**`SHRINE_CHANCE = 0.25`** (§4.1)~~ | **Resolved 2026-10-22:** the decompiled game sets `shrineChance = 0.25f` (`events.md` §2.2). |
| ~~**Juzu Bracelet reset ordering** (§4.1)~~ | **Resolved 2026-10-22:** decompiled `EventHelper.roll` swaps MONSTER to EVENT and sets `MONSTER_CHANCE = 0.1f` in the same branch, as the engine does. |
| **Relic pool sizes** (§5.1) | From declared arrays, cross-checked against a second declared structure, but not independently enumerated from the wiki. |
| **`EVENT_OPTIONS = 56` counts bit positions** (§6.3) | Taken from each event's valid-option bitmask. Where an event's highest bit is conditional, the count is its maximum, which is the correct reservation but may exceed what any single run can select. |
| **Shrine re-entry bug** (§4.1) | Decided: reproduce it. But *"under some circumstances"* is not a spec — the mechanism must be understood before implementing, and the 80% figure is approximate. |

### 10.3 Deliberately deferred

| item | |
|---|---|
| **Evaluation protocol** (§13) | Post-v2. This spec covers functional implementation. |
| **Multi-select** (§9) | Costed as fully additive, so deferring costs nothing. |
| **Raw-observation mode** | `normalize=False` would be principle-3 pure but nobody has asked; additive later. |
| **§14 experiment** | Runs after v2.0.0, against the real run layer. M5 stays provisional until it does. |

### 10.4 Engineering requirements carried into implementation

Not design questions — settled, but easy to lose between here and the code.

| requirement | why |
|---|---|
| **Version the obs/action layout**, and report the version with every published result | v1.0.0 froze a layout and published numbers against it. Any later recount invalidates them silently unless the layout is versioned. |
| **`compute_obs` must update incrementally** | The observation is 2.32× v1.0.0's and ~1,162 floats of it (the map) are constant within a fight. v1.0.0 published 438k/259k steps/sec. Not built: see the 2026-12-19 ruling below. |
| **Publish per-block offsets as header constants, `static_assert`ed against their writers** | §5.4. `sts_lightspeed`'s own `getObservationMaximums` is misaligned against the observation it describes — the bug this prevents. |
| **Add `legal_actions()`** | Additive; MCTS wants child enumeration, not a mask scan. |
| **Add a no-observation step path** | The comparable measurement against pure simulators, and what an MCTS rollout actually needs. |
| **Publish the normalisation constants** | Makes normalisation auditable rather than implicit. |

> **Ruled 2026-12-19 (Rob; #75, measured in #23).** On random play,
> `RunObs::write` is 0.94 µs of `RunEnv::step`'s 7.9 µs, so an incremental
> observation could save at most about 12%. It is not built. The mask copy,
> 4.4 µs of the same step and 5.0 µs of `CombatEnv::step`'s 6.9 µs, is fixed
> instead, before v2.0.0 (#15). `legal_actions()` exists in C++
> (`run_legal_actions`, run_loop.h), and `run_apply_action` steps a `RunState`
> without an observation. Binding either to Python, and a `RunEnv` step that
> skips the observation, wait until MCTS needs them.

### 10.5 The environment is not designed around SB3

A standing ruling, because it recurs:

> The env shouldn't be designed around sb3 and the limitations it provides. If
> it's not compatible with out-of-the-box MaskablePPO, that's unfortunate, but we
> shouldn't make the env more complex or worse as a result. Let's be explicit
> about what's not compatible and make appropriate tradeoffs.

So SB3 compatibility is a **reported property, not a design constraint**. Where
they conflict, parity and completeness win, and the incompatibility is
documented.

**Ship a compatibility table** in the README stating what works out of the box
and what needs custom code — e.g. a flat `Discrete` action space with a mask
works with `MaskablePPO` directly, while getting generalisation across cards
(§5.5, §14) needs a custom feature extractor that no library provides.

That table is more useful to a researcher than silent compatibility would be: it
says exactly where their work starts.
19. ~~The `roadmap.md` link in §1 is broken.~~ It was a bare code-span, not a
    link, so nothing was broken — but it is now a real relative link.

## 11. Suggested implementation order

Each step ends somewhere testable. **This is the authority on ordering** — where
a Linear board disagrees with it, the spec wins.

1. ✅ `RunState` + episode boundary; `reset()` starts at Neow. No map — a linear
   floor counter.
2. ✅ Sequential fights with HP and deck carrying across them.
3. ✅ Card rewards (simplest decision point; proves the loop).
4. ✅ **Walking skeleton complete** — 3 fights, card reward between each,
   terminates after N floors. No map, shop, events, or boss.
   ⚠️ Terminating on a floor count is the skeleton's stand-in for killing the
   Act 1 boss (`RunState::final_floor`), replaced in step 8. §12's step cap
   arrived with the env surface (`RunEnv`, `run-env.md` §5).
5. ✅ The map (generation, path choice, the Unknown-stays-Unknown test).
   ⚠️ Juzu Bracelet and Tiny Chest modify the `?` roll and need relics, which
   do not exist yet.
6. ✅ Rest sites (first resource-vs-investment tradeoff; the case the reward
   design was built around). ⚠️ Lift/Toke/Dig need relics.
7. Shops ✅ — all 14 slots stock, including the 2 colorless ones, which waited
   on the colorless card effects (`colorless-effects.md`). Relic and potion
   effects are the remainder of this step: relics 139/140
   (`relic-effects.md` §7), potions 33/33 (`potion-effects.md` §8).
   Events: designed and ruled (`events.md`, 2026-10-22), built in that
   document's five steps (§8 there), all built (2026-11-08).
8. Bosses → **M5: an agent that completes a run**. Built (`bosses.md`,
   2026-11-29): the run's boss and all three Act 1 bosses. A run is won by
   killing the boss on floor 16.

## 12. Non-termination hazard

§2 says "truncates: never", and `truncated()` is hardcoded `false`
(`combat_env.h`). **Slay the Spire has no turn limit**, so a stalling policy
(block forever, never attack) produces a non-terminating episode and a hung
rollout worker.

**Rob's assessment (2026-08-13): a true infinite stall is probably not reachable
in Act 1 at this scope** — the Ironclad card pool has no reliable infinite-block
engine at Act 1 card counts, and enemy damage scales past what a stalling deck
sustains.

**Ship the cap anyway, as an unreachable failsafe.** Set it far above any
plausible run (§2 measures ~400–700 steps; a cap around **10,000** is ~15× that)
so it never fires in normal play and exists purely to stop a hung rollout worker.

Two properties are required:

- **`truncated=True`, not `terminated=True`** — the value function must bootstrap
  rather than treat the cut-off as a real terminal state, or the agent learns
  that long runs end worthlessly.
- **Log every truncation.** A cap that fires is a bug report, not a routine
  outcome. If it ever trips, something is wrong with the engine or a policy found
  a stall we did not predict — and either way we want to know rather than absorb
  it silently.

## 13. Evaluation protocol (out of scope)

**Rob's ruling (2026-08-13): this spec is scoped to functional implementation.**
Training and evaluation come after v2.0.0 ships, and specifying an eval protocol
now would be designing against agents that do not exist on an environment that is
not built.

The material below is **retained as input to that later work**, not as a v2.0.0
requirement. Nothing in it blocks implementation.

One item does have a v2.0.0 dependency worth noting: the **same-seed →
same-trajectory CI test** is already required by §3.5, independently of any
evaluation protocol. Build that one now; it is a determinism test, not an eval
test.

| requirement | why |
|---|---|
| **Held-out eval seeds, disjoint from training seeds** | otherwise M3 measures seed memorisation |
| **≥500 eval episodes per point** | run-to-run variance is large |
| **≥5 training seeds**, binomial CIs on win rate | a single run's win rate means little |
| **Secondary metrics**: floors cleared, HP at boss, elite-fight rate, final deck size | win rate alone hides *how* |
| **Shipped baselines**: random-legal, and a scripted heuristic (tier-list drafter + greedy combat) | a PPO number with nothing to compare against is uninterpretable |
| **Simulator-calls-per-decision and wall-clock**, alongside env steps | MCTS spends orders of magnitude more per decision; without this the M3 table compares nothing |
| **Seed semantics stated**, plus a same-seed → same-trajectory CI test | does one seed fix map + encounters + shuffles + rewards + events? |
| **A divergence table** for §9's auto-resolves | win rates are not comparable to CommunicationMod / sts_lightspeed agents without it |

## 14. The biggest research risk

The reviewer's claim was that Act 1 at Ascension 0 is clearable with the starting
deck plus arbitrary junk, so a policy good at combat and random out of it would
complete runs — and **M5 ("an agent that completes a run") would score that as
success**, leaving the project's differentiator unsupported by its own headline
result.

**Rob's correction (2026-08-13, and he is the domain expert here): a fully
random policy does NOT win — not in combat, and not across sequential fights.**
The reviewer overstated it.

But the *narrow* version survives and is the one that matters:

> Does a **competent combat policy with random drafting** clear Act 1?

Not "random everything" — random only at the card-reward, shop and rest
decisions, with combat played well. That is the exact confound M5 cannot see,
because M5 measures run completion and both agents complete runs.

**This is empirically testable before the run layer exists**, and cheaply:
simulate sequential Act 1 fights with HP carrying over, using a scripted combat
heuristic, and compare

| arm | deck |
|---|---|
| A | starter deck only, no additions |
| B | starter + randomly chosen card rewards |
| C | starter + tier-list drafted rewards |

If **B ≈ C**, drafting does not discriminate in Act 1 at A0 and M5 needs
redefining. If **B ≪ C**, drafting matters and M5 is a valid milestone.

**Timing (Rob):** run it once v2.0.0 is built, not before — a meaningful version
needs the real run layer (sequential fights, HP carry, actual reward pools), and
an approximation against the v1 engine would answer a different question.

The consequence to accept: **M5 stays provisional until that experiment runs.**
If drafting turns out not to discriminate in Act 1 at A0, M5 is measuring combat
competence and reporting it as run completion, and the milestone — not the
environment — is what needs changing.

The scale of the problem: ~16 draft/shop/rest decisions per ~200-step episode,
each a ~250-arm contextual bandit whose payoff arrives ~100 steps later,
entangled with combat variance and map RNG. The floor shaping does not help —
`α·floors` fires on ~8% of steps and is **identical whichever card was drafted**.

**Pre-register the diagnostic now**, before any result exists: learned drafting
versus (a) random legal drafting and (b) a fixed tier-list drafter, all bolted
onto the *same* trained combat policy. If (a) ≈ learned, the claim fails — and
that is worth knowing before the blog post, not after.

Related: **entity-indexed actions give zero generalisation across cards.** The
policy learns "index 137" from scratch and sees perhaps 10–15 card types per run.
Stable indexing solved *semantics*, not *sample efficiency*, and the attribute
encoding considered in `v2-obs-notes.md` is the lever that would address this.

---

## 15. Corrections log

Things this spec got wrong, and what they were changed to. Kept because the
reasoning is why the current text is trustworthy — and because several of these
look "wrong" to someone who half-remembers the game and would otherwise be
"fixed" back.

The section bodies above state current truth; nothing here needs reading to
implement the spec.

### Design corrections

| # | was | is | why it changed |
|---|---|---|---|
| 1 | `CombatState` unchanged in v2 | **modified**, four ways (§3.1) | Card vocabulary widens, relics hook in, potions enter the action queue, curses need enumerators. "Unchanged" would have misled an implementer on the largest piece of work in the project. |
| 2 | `clone()` needs "POD members, fixed arrays, no heap-owned graphs" | **no raw pointers, no shared ownership** (§3.4) | The old constraint listed three `std::vector`s in the same breath. `CombatState` already clones correctly *with* vectors, so the rule as stated was self-contradicting. |
| 3 | Episode ≈ 200 steps | **~400–700**, to be measured (§2) | Computed as 9 fights × 18. Missed that one step is one card, that choice-cards cost 2 steps, that Act 1 is ~16 floors, and that shops add many decisions. |
| 4 | Positional option-slot channel carries v2's decisions | **entity-indexed everywhere** (§6.2) | `decision-points.md` §5.2 had already identified entity indexing as correct and rejected it because map/shop/event options have no `CardId`. Giving each its own block voids that objection. |
| 5 | Card selection needs a `(purpose, entity)` action dimension | **two-phase selection** (§6.1) | The real UI already chooses purpose first (click *removal service*, then the card). Parity dissolved the collision at zero action-space cost. |
| 6 | Evaluation protocol required in this spec | **out of scope** (§13) | This spec covers functional implementation; training and evaluation come after v2.0.0. The determinism test survives, because it is a determinism test, not an eval one. |
| 7 | Multi-select must be designed now — "painful to retrofit" | **deferred** (§9) | Costed rather than asserted: a confirm action, a selected-cards plane, an accumulate flag. All additive, none moving an existing index. |
| 8 | Ascension a live parameter | **pinned at 0** (§3.0) | Scope creep before all four acts exist. Also removes Ascender's Bane, shrinks the one-time event pool 14→13, and drops the boss-gold scaling branch. |
| 19 | Room-type one-hot had **both** `Event` and `Unknown`, 8 wide | **7 wide**, `Unknown` only (§5.4) | They are the same node. `EventRoom` in generation *is* the `?`; its contents resolve on entry and are reported by the phase one-hot, and the map is strictly forward so a resolved type could never be acted on. §4.1 already contradicted the sizing by counting six types plus no-room. −105 floats. |

### Parity corrections — mechanics we had wrong

| # | was | is | source |
|---|---|---|---|
| 9 | `?` event chance starts 10% and drifts **up** | **Event is the fallback** (~85% on a first `?`); Monster 10/+10, Shop 3/+3, Treasure 2/+2 drift (§4.1) | Inverted. wiki.gg + Fandom + `sts_lightspeed` all agree on the corrected form. |
| 10 | Boss relics structurally unreachable | **21 of 22 reachable** on floor 0 (§4.4, §9) | Neow's slot 3 is unconditionally a boss relic swap. The original reasoning only considered *post-boss* awards. Second "structurally unreachable" claim to have a second source — **distrust that phrase**. |
| 11 | Neow damage drawback = 30% of HP | **`floor(currentHp / 10) * 3`** (§4.4) | `sts_lightspeed`'s *display string* says 30%; its arithmetic and the wiki agree on the floor form. At 75 HP: 21, not 22.5. |
| 12 | Neow Max HP changes are 10% / 20% | **flat per-character**: +8 / +16 / −8 for the Ironclad (§4.4) | Their enum *names* say percent. Coincides only for the Ironclad (80 HP); the Silent's real values are +6/+12/−7. Latent defect that every Ironclad test would pass. | *Reversed by row 27.*
| 13 | `RELICS ≈ 104` | **140** (§5.1) | The 104 came from a *summarising wiki fetch* reporting 26 common relics against the declared pool's 33. A fetch summary under-counts silently. |
| 14 | Φ normalised by `hp / max_hp` | **`hp / HP_REF`**, a constant (`run-reward.md` §4) | Dividing by *current* `max_hp` made Φ **fall** when Max HP was gained — a wrong-signed incentive on exactly the resource-vs-investment decisions the reward design exists to protect. |
| 15 | PBRS "cannot bias playstyle" | **does not change the optimal policy** (`run-reward.md` §3) | Ng et al. preserve the optimum, not the learned policy — and under entropy-regularised objectives (PPO's bonus) invariance does not hold at all. |
| 16 | All 20 special relics included, on a "cost of knowing" argument | **10 of 20** (§5.1) | The exclusion was justified as too expensive to determine. Rob rejected the premise: dead indices are not free, and Act 1 is the scope. Tracing them took one pass — and *two* (Gremlin Visage, Cultist Headpiece) turned out to be ungrantable in `sts_lightspeed` at all, resolved only by the wiki (Face Trader). |
| 17 | Black Blood in `RELICS` | **cut** (§4.4) | Neow never offers the upgraded base relic, and Neow is the only boss-relic source in an Act 1 run. Unreachable by any path. |
| 18 | Relics/potions as run-layer hooks | **first-class `CombatState`** (§3.0.1) | A hook model leaves the standalone combat env unable to show held relics or use potions — a fragment that only works inside a run. |
| 20 | `Card::uid` "touches every test that builds a `Card` by hand… the single largest change to an existing type" | **additive; zero call sites changed** (§3.2) | Declaring `uid` last with a default sentinel keeps all 310 aggregate initialisations valid. The 447-test suite passed unchanged. A prediction about how much it would touch, made without checking the field order that determines it. |
| 21 | "permanent card changes written back by uid", stated as live behaviour | **the path has no callers** (§3.2) | Every per-instance change the engine can currently produce is combat-scoped, happens outside combat, or is `max_hp`. Ritual Dagger is not implemented. Found by trying to write the write-back and having nothing to put in it. |
| 22 | A run starts holding no relics | **Burning Blood from floor 0** (§4) | Not a spec claim — an *omission* in the implementation, which no test could catch because nothing thought to assert it. It also undercut correction #17: Black Blood is excluded precisely because `relicCanSpawn(BLACK_BLOOD)` tests `has(BURNING_BLOOD)` and finds it true. A run without the starter made that exclusion unjustified. |
| 23 | Chest gold and relic tier described only in code, with the correlation asserted as "the game's" and no source | **§4.0.1**, wiki-confirmed: gold only accompanies the **lowest rarity available to that chest size** | Taken from `sts_lightspeed` without the wiki cross-check the corollary requires — the one place in this phase where the standing rule was skipped. The mechanic turned out correct; the *comment* was wrong (it said "more likely to hold a common", which is impossible for a large chest), and there was no spec section to check either against. |
| 24 | Elite relic granted *before* the same screen's potion and card rolls | **all reward contents rolled, then granted** (§4.2) | An elite dropping White Beast Statue had `roll_potion_drop` see it already held and force that very fight's drop chance to 100. Question Card and Prayer Wheel are the same shape against the card reward. A screen in StS is rolled as a unit and then collected. |
| 25 | Potion drop suppressed by a full reward screen returned early | **chance set to 0, roll still taken** (§4.2) | The miss branch drifts `potionChance` up by 10. Returning early skipped the drift, so any run hitting several full screens ended with a materially lower cumulative drop rate. The spec had it right; the implementation shortcut it. |
| 26 | The potion drop's "4 on screen" count included the card reward (and Prayer Wheel's) | **gold and relics only** (§4.2) | `sts_lightspeed`'s formula names `cardRewardCount`, and was copied without its call order, where that count is always 0. The decompiled order agrees. The effect: every Black Star elite counted 4 and never dropped a potion, where StS counts 3. Logged as a source disagreement (#47) until the call order was read. |
| 27 | Neow Max HP changes are flat per character (row 12) | **`(int)(max_hp × 0.1f)`**, doubled for the tier-3 gain (§4.4, `neow.md` N1) | Decompiled `NeowReward.hp_bonus`. Row 12 trusted wiki.gg's Silent values, which contradict themselves: −7 for the loss and +6 for the gain, from one field. Same numbers for the Ironclad. |
| 28 | Neow's no-op `r.random(0, 0)` must be drawn or the stream desynchronises | **not drawn** (§4.4, `neow.md` N4) | True only of a bit-exact `java.util.Random` port. The engine's `mt19937` streams never line up with StS's. |
| 29 | A run starts with 0 gold | **99** (§2, task #69) | Decompiled `Ironclad.getLoadout`. Not a spec decision: `RunState::gold` defaulted to 0 and no doc stated an amount. |
| 30 | `treasure` is a pass-through because "the player has no choice" (§4) | **the player can always leave a chest closed**; it pays only with Cursed Key held, so the room waits for that decision then (§4, `treasure-room.md`, task #55) | Decompiled `TreasureRoom`: the room is `COMPLETE` from construction, so the proceed button never waited on the chest. The ruling's conclusion held for every case but Cursed Key, whose gap was recorded (`curse-effects.md` D3) while Cursed Key was unobtainable. |
| 31 | A chest pays its size's fixed gold: 25, 50 or 75 (§4.0.1) | **`Math.round(random(0.9, 1.1) × GOLD_AMT)`**: 23–27, 45–55, 68–82 (§4.0.1, task #70) | Decompiled `AbstractChest.open`; wiki.gg's Chest page agrees. Row 23's wiki check confirmed the gold chances and the shared roll, not the amounts. Found sourcing #55. |
| 32 | Card selection serves ~6 purposes chosen by a purpose action (§6.1) | **one purpose action**, the shop's card removal; Smith and Toke are rest options that open cancellable grids (§6.1, `run-env.md` R2–R3) | Found mapping each run decision to an action (task #9). The game's own UI separates buying (a click on the card) from removal (a grid), and the campfire and events already have menus. Shrinking the block renumbered the last four blocks, free while nothing has trained on the layout. |
| 33 | The run observation is 4,141 floats, sized on v1.0.0's 1,772-float combat prefix (§5.2) | **6,761**: `CombatEnv`'s 4,391 (relics added) as the prefix, then 2,370 run-only (`run-env.md` §4.2) | The combat observation had grown to 4,111 (cost planes, potions, the choice block, the 270-card vocabulary) while §5.2's table stood still. Found recounting it from the compiled constants (task #9 step 2). |

### Standing traps

Recorded because each is a place where a careful reader, checking against another
source, would "correct" the spec into being wrong.

| trap | |
|---|---|
| **Card-rarity sign** | wiki describes an offset starting −5 rising +1 per common, applied to the *rare chance*. `sts_lightspeed` uses a factor starting +5 falling −1, applied to the *roll*. `offset_wiki = −factor_lightspeed`. Same system; mixing conventions inverts it. |
| **Juzu Bracelet reset** | Converting MONSTER→EVENT still resets `monsterChance` to 0.10, because the conversion happens *inside* the `choice == MONSTER` branch. Checking room type after the swap increments instead. Invisible in any single-room test. |
| **Neow's no-op draw** | `getOptions` ends with `r.random(0, 0)` — consumes a draw, changes nothing. Skipping it desynchronises a bit-exact `java.util.Random` port; it cannot desynchronise this engine's `mt19937` streams, which never line up with StS's, so the engine does not draw it (row 28, `neow.md` N4). |
| **Read arithmetic, not names** | Three of four defects found by cross-checking `sts_lightspeed` were mislabelled-but-correct code (#11, #12, and the rarity sign). Treat every identifier and display string there as a comment. |
| **A formula without its call order** | A term can be in a formula and always be zero at the one place it is read. `addPotionRewards` counts `cardRewardCount`, but runs before any card reward exists (#26). Read where a function is called before transcribing what it computes. |
| **Chest 50/33/17 ≠ elite 50/33/17** | The same three numbers mean *sizes* for a chest and *tiers* for an elite. Sharing one constant makes a correction to either silently reassign the other. Kept separate on purpose (§4.0.1). |
| **Chest gold is not independent of tier** | One roll decides both, and for a large chest that is a hard exclusion — a rare never comes with gold. Both marginals look correct under two independent rolls, so nothing short of a joint-distribution check catches the "fix". |
| **Smiling Mask vs the discount relics — sources DISAGREE** | `sts_lightspeed`'s `Shop::getRemoveCost` sets removal to 50 and *then* multiplies by the Courier/Membership factors, giving **25** with Membership Card. The wiki says the opposite, explicitly: *"Price-reduction effects will not affect the price of card removals if the player possesses Smiling Mask. It will always set the price of the card removal service to 50 Gold even if its price would otherwise be lower."* Per the parity corollary in CLAUDE.md the wiki is the check, so **50** ships, pinned by `ShopDiscounts.SmilingMaskOverridesTheDiscountRelics`. This is the first outright contradiction between the two sources rather than a mislabelling, and it is unresolved — if anyone verifies in-game, that test is where the answer goes. |
| **Removal with both discount relics — sources DISAGREE** | `sts_lightspeed`'s `getRemoveCost` multiplies both factors, **× 0.40** (30 at the first removal). The decompiled `ShopScreen.init` gives **× 0.50** (38): each `applyDiscount` sets removal to `round(purgeCost × factor)` from the base, so Membership Card's overwrites The Courier's. `purgeCard` does compute × 0.8 × 0.5 after a removal is bought, but that price is never paid, since removal is then used for the shop and the next `init` recomputes it. The decompiled code ships (Rob C2, `relic-effects.md` §6.33 P-d), pinned by `ShopDiscounts.RemovalTakesOnlyTheLastDiscount`. |
| **A test harness that patches state is reporting a bug** | The treasure-room defect survived a green suite because the path-walking helper forced `Phase::Map` for every non-combat room, making a room that never exits look identical to one that does. Where a walk needs to reach past the engine, assert instead — `exit_current_room` in `test_path_choice.cc` pins its one remaining patch to the one room that has no exit yet. |
| **Room types ≠ phases** | The 8 map room types and the 8 phases are *different* 8s that look interchangeable. Do not share an enum. |
| **`kEndTurnAction` ≠ `size − 1`** | v1.0.0 precedent (CLAUDE.md): the option-slot channel sits after the combat block. Re-deriving offsets instead of reading published constants broke the TUI and 13 tests. |
