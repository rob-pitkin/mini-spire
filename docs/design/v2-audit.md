# The v2.0.0 audit (#77)

**Status: AGREED, 2026-12-27.** A1–A7 ruled by Rob, 2026-12-27 (§9).

Rob, 2026-12-19: before the v2.0.0 tag, a full audit of correctness and
performance, run by subagents across several sessions, with one central log
of findings that every session reads and adds to. The log was ruled then
(option a of three): a committed directory, `docs/audit/v2/`, one file per
finding plus an index. Subagents report to the orchestrating session, which
verifies each finding with a separate pass before logging it. Linear issues
and an Artifact page with a shared database were rejected.

This document is the rest: what is audited, how the work is split, what
counts as verified, and the log's format.

The method borrows from the architecture review (ROB-84,
`architecture-review.md` §2), which found real drift the test suite could not
see. Its two rules carry over unchanged: **read the files, do not grep them**
for any claim of absence, and **report, do not fix**.

---

## 1. What the audit looks for

**Correctness:**

- *Defects*: wrong behaviour. A crash, undefined behaviour (an uninitialised
  read, an out-of-bounds index, a dangling reference), a broken invariant
  (the queue not empty at a decision point, a legal action refused, an
  observation that disagrees with the state), or a parity bug (the engine
  differs from StS).
- *Hazards*: correct today, but a structure that will produce a defect when
  something nearby changes. ROB-84 called these erosion: `pile_count` called
  once per card type, and `kObsCardOrder` guarded only by a size assert.
- *Stale text*: a comment or design doc that contradicts the code, including
  a count that is wrong.

**Performance:** work that grows with something it should not (deck size,
pool size, the number of relics), heap allocation on the step path, and work
done twice per step. A performance finding carries a measured number. Small
constant-factor speedups are not findings; v2's figures were measured in #23
(step 2.37 µs, env path 192k steps/sec) and are not being re-tuned here.

**Not in scope:** new features, parity questions already ruled in a design
doc (they are rulings, not findings), cross-platform reproducibility of a
seed (ROB-100; `std::shuffle` is not specified to agree across standard
libraries), and the TUI's look.

---

## 2. What already checks the engine

The audit should not redo these. Counts as of 56b210d.

- C++ suite: 1925 tests (ctest). Python suite: 413 (pytest). Both run in CI
  on Linux, on Python 3.11–3.13.
- `RunLoopFuzz.EverySeededRunPlaysThroughTheActionSpaceToAnEnd`
  (`tests/test_run_loop.cc`): 150 seeded runs through the action space to an
  end, with a random illegal action refused and the state unchanged at every
  step, and a replay of the same actions reaching the same end.
- `MaskOracle.EngineMaskMatchesAnIndependentDerivation`
  (`tests/test_mask_oracle.cc`): the combat mask against a second derivation,
  300 seeds × 3 pools × up to 60 steps, with coverage counters so a branch it
  never reaches is visible.
- Warnings: `-Wall -Wextra -Wpedantic` (CMakeLists.txt). No sanitizer build
  exists, in CI or locally.
- Mutation checks on each change's new tests: a deliberate break that a new
  test must catch.

What none of these can see is what the audit is for: undefined behaviour
that happens to produce the right answer, invariants nobody wrote a test
for, structures that have outlived their reasoning, and parity bugs where
the test encodes the same wrong belief as the code.

---

## 3. The slices

Every file in `src/`, `bindings/` and `python/minispire/` is in exactly one
slice (`action.cc` and `run_state.cc` are split at their section markers).
The 13 slices total 30,008 lines: `src/` 23,334, `bindings/` 1,743,
`python/minispire/` 4,931. Counted with `wc -l` at 56b210d.

| Slice | Subject | Files | Lines |
|---|---|---|---|
| C1 | Turn loop: translation, turn boundaries | `turn_loop.{h,cc}` | 2,392 |
| C2 | Mutators and hook dispatch | `action.h`, `action_types.h`, `action.cc` 1–2004 | 2,887 |
| C3 | Executors, drain, mid-card choices | `action.cc` 2005–3684 | 1,680 |
| C4 | Card data and queries | `card.h`, `card_descriptions.inc`, `query.{h,cc}`, `status_effect.h` | 3,759 |
| C5 | Enemies and encounters | `enemy.{h,cc}`, `encounter.{h,cc}` | 1,884 |
| C6 | Combat state, the fight env, its obs and mask | `combat_state.{h,cc}`, `combat_env.{h,cc}` | 1,003 |
| R1 | Run state: rooms, rewards, shop, rest, chest | `run_state.h`, `run_state.cc` 1–2763 | 4,043 |
| R2 | Events and Neow | `run_state.cc` 2764–3923, `event.{h,cc}`, `neow.{h,cc}`, five text `.inc` files | 1,815 |
| R3 | Relics, potions, the map, run RNG | `relic.{h,cc}`, `potion.{h,cc}`, `map.{h,cc}`, `run_rng.h` | 1,567 |
| R4 | The run env, its obs, loop and mask | `run_env.{h,cc}`, `run_obs.{h,cc}`, `run_loop.{h,cc}` | 1,117 |
| B1 | Views and bindings | `combat_view.{h,cc}`, `run_view.{h,cc}`, `bindings/_core.cc` | 2,930 |
| P1 | Python env, training and logging | `python/minispire/*.py` (10 files) | 1,306 |
| P2 | The TUI | `python/minispire/render/*.py` (9 files) | 3,625 |

A slice is read against its design docs, which the agent is given by name
(C1–C3: `effects-architecture.md`, `ordering-notes.md`, `card-queue.md`;
C6 and R4: `observation-space.md`, `v2-spec.md` §5–6, `mask-buffer.md`; and
so on).

P2 is read only where the TUI reads the engine (A3 (b)): the observation
offsets in `screen.py` (seed 3), the views it reads, and the action numbers
it sends.

**T1, the tests** (A2 (a)): 44 C++ test files (31,630 lines) and 30 Python
test files (5,299 lines). Candidates are located by pattern (seed loops,
fixtures that name a seed, assertions on a generated card, pool member or
encounter) and each is then read to conclude. It reports tests whose
assertion depends on a random draw, and tests whose assertion cannot fail.
"No matches" for a pattern is reported with what the pattern could not see.

### 3.1 The parity slices (A1 (c): all content)

Every content item is checked against the decompiled StS source
(`aeubanks/sts`) and its wiki.gg page. Counted from the bindings' enums and
card.h's pool tables at 56b210d: 125 cards behind 271 card ids (75
Ironclad, 35 colorless, 11 curses, 4 statuses; the ids include upgrades and
Searing Blow's and Rampage's rungs), 140 relics, 33 potions, 26 enemy kinds,
25 events, and Neow.

| Slice | Content | Items |
|---|---|---|
| K1–K3 | Ironclad cards, in `CardId` order, 25 per slice | 75 |
| K4 | Colorless cards | 35 |
| K5 | Curses and statuses | 15 |
| E1 | Enemies outside elites and bosses, with the encounter tables | 20 |
| E2 | The 3 elites and the 3 bosses | 6 |
| L1–L7 | Relics, in `RelicId` order, 20 per slice | 140 |
| O1 | Potions | 33 |
| V1–V2 | Events, in `EventId` order (13 and 12) | 25 |
| N1 | Neow: the four slots, the blessings, the drawbacks | 1 |
| G1 | The run's rules (A7 (a)) | — |
| G2 | Combat's rules (A7 (a)) | — |

For each item the agent reads the Java class **and its call chain** (the
actions it queues, every hook it overrides, and code elsewhere that tests
for it by id, found with the code search CLAUDE.md gives), then the wiki.gg
page, then our implementation: the data row, the effect code, and the tests
that name it. It compares, for a card: cost, type, rarity, target, every
number before and after the upgrade, its flags (exhaust, ethereal, innate,
retain, unplayable), the order of its effects, what it triggers, and what
it does at an edge (no living target, a full hand, an empty draw pile). For
a relic, potion, enemy, event or Neow, the same: numbers, timing, order,
and edges.

It returns one line per item, as coverage: the Java files read, our
locations read, and the result (matches; a candidate; or a divergence
already ruled, with the doc that rules it). Agents are given the ruled
divergences up front, so they do not raise them: `ordering-notes.md`,
`v2-spec.md` §9 (Frozen Eye excluded), and each content design doc's
rulings.

G1 and G2 (A7 (a)) check the rules that belong to no single item. G1, the
run's: map generation, `?` room odds, card rewards and rarity, gold, potion
drops, shop stock and prices, the rest site, the chest, removal and
upgrades. G2, combat's: damage and block arithmetic, debuff ticks, the
turn's order, draw and shuffle, energy, the hand limit. Each rule is
checked like an item: the Java that implements it, its call chain, wiki.gg,
then ours.

---

## 4. Tool passes

These run before the reading, because they are cheap and their output says
where to read.

- **Sanitizers.** Build the C++ suite with `-fsanitize=address,undefined`
  (Apple clang supports both) and run ctest plus the run fuzz. This finds
  out-of-bounds access, use after free and signed overflow when they happen
  on a path the tests reach. It does **not** find uninitialised reads: that
  needs MemorySanitizer, which is Linux-only and needs an instrumented
  standard library. The `Character` seed below is that class, so
  uninitialised members are covered by reading instead (C6 reads every
  struct in `src/*.h` for members without initialisers, and the slice
  reports the count it read). The build then joins CI (A4 (a)).
- **Invariant soak.** A scratchpad harness over seeded random runs, checking
  what §2's tests do not, after reading them to confirm they do not:
  every action the mask allows is accepted; a run's `clone()` taken at a
  random step and given the same actions reaches the same end as the
  original; every observation value is finite; the queue is empty at every
  decision point. Each failure becomes a candidate finding.
- **Profile.** Sample `RunEnv::step` (with obs and mask) over random runs,
  then time the step at deck sizes 10, 40 and 80 and with 0, 10 and 30
  relics. Growth with either is a candidate; the functions at the top of
  the profile are read in their slice with that in mind.

Harnesses stay in the scratchpad. Whether any becomes a committed test is a
triage decision (§8).

---

## 5. From a subagent's report to the log

**A subagent** reads its slice in full against the docs it is given, and
returns, for each candidate:

- where: file and line, at the audited commit;
- the claim, in one sentence;
- the evidence: the lines that show it, and for parity the decompiled StS
  path and method, and the wiki.gg page;
- how to show it: a test, a script or a sequence of actions that would make
  it observable, or "unobservable today" and why;
- its kind (§1).

It also returns its **coverage**: the line ranges it read in full. A slice
with no candidates is reported as "read these ranges, no candidates". That
is logged as coverage, never as "no defects". Subagents do not write to
`docs/audit/`.

**The orchestrating session** verifies each candidate before it is logged.
What counts as verified depends on the kind:

| Kind | Verified by |
|---|---|
| Defect, observable | The session runs the reproduction itself, and the F-file records the command and its output |
| Defect, unobservable today | The session reads the cited lines and every call site, and the F-file says what change would make it observable |
| Parity | The session reads the decompiled source's call chain (not one method, CLAUDE.md) and the wiki.gg page. If the two disagree, it is logged as a question for Rob, not a defect |
| Hazard | The session reads the cited lines and their callers, and the F-file names the change that would turn it into a defect |
| Performance | The session reruns the measurement, and the F-file records the command, the machine and the numbers |
| Stale text | The session recounts any number with a command, recorded in the F-file |

A candidate that fails verification is rejected, with a reason (A6).

**Seeds.** Three candidates are already known (TASKS.md #77). They go
through the same verification:

1. `Character` (`combat_state.h`) declares `hp`, `max_hp`, `energy` and
   `energy_per_turn` without initialisers, so a default-constructed
   `CombatState` holds indeterminate values until reset.
2. `card.h`'s comments give row counts that may be stale: "at 154" beside
   `CARD_DESCRIPTIONS` (`card_descriptions.inc` has 236 lines matching
   `^ *{CardId::`), and "189 rows" for `CARD_DATABASE` (not checked).
3. `render/screen.py` reads the fight from the observation with its own
   offsets (`CHAR_HP = 0`, `_INTENT = 3 + ...`), which CLAUDE.md forbids.

---

## 6. The log

`docs/audit/v2/README.md` is the index. It holds:

- the audited commit, and a pointer to this document;
- the slice tables from §3 and §3.1 with a status column (not started, in progress,
  read, verified) and the coverage each slice reported;
- the findings table: id, title, slice, kind, status;
- the rejected candidates (if A6 is ruled yes): one line each, with the
  reason.

`docs/audit/v2/F-NNNN.md`, one per verified finding:

```markdown
# F-0001: <one-line claim>

- Slice: C6
- Kind: defect | parity | hazard | performance | stale text
- Where: src/combat_state.h:NN (at 56b210d)
- Found: <session or agent>, <date>
- Verified: <how, in one line>, <date>
- Status: open

## Claim

## Evidence

## Reproduction

## What would fix it

Options only. The fix is chosen at triage, not here.
```

Ids are given by the orchestrating session in the order findings are
verified, so they have no gaps and no two agents can take the same one.
Status moves from `open` to a triage ruling (`blocks v2.0.0`,
`after v2.0.0`, `won't fix: <reason>`), then to `fixed in <hash>`.

The log is committed as it grows, with Rob's approval as for any commit, so
a later session or machine reads the same state.

---

## 7. Running it across sessions

- A session starts by reading `docs/audit/v2/README.md`, then takes the next
  slice not started.
- Two or three slices run at once. The orchestrating session verifies every
  candidate itself, so its context, not the number of agents, is the limit.
- Slice order: the tool passes (§4) first, then C6 (it holds the seed and
  the struct sweep), then C1–C5, R1–R4, B1, P1, P2, then T1, then the parity
  slices (§3.1). The code slices come first because a structural defect
  found there can change what a parity check has to look at.
- Subagents are given: the slice's files and line ranges, its design docs,
  the audited commit, §1 and §5 of this document, and CLAUDE.md's
  verification rules. They are told to read, not grep, and to return
  coverage.

---

## 8. After the audit

Rob triages the findings: which block the tag, which wait, which are not
worth fixing. Fixes are ordinary tasks, each designed and approved like any
other change. A harness from §4 that found something becomes a candidate
committed test at the same point.

Before the tag, Rob runs `/code-review ultra` on the branch that carries
the fixes the tag waits on (Rob, 2026-12-27). It reviews a diff, so it
fits the fixes, not the audit of code already on main. What it reports is
verified like any other candidate.

---

## 9. Questions

**A1. How much parity is in scope?** Ruled (c), everything (Rob,
2026-12-27): every content item against the decompiled Java and wiki.gg.
§3.1. The recommendation was (b), content added before the decompiled
source was first cited (2026-09-19, 032bbaa).

**A2. Are the tests a slice?** The rule most often broken here is "no test
may depend on a random draw"; it has broken three times. 44 C++ test files
(31,630 lines) and 30 Python test files (5,299 lines).

- (a) Yes: locate candidates by pattern (seed loops, fixtures that name a
  seed), then read each to conclude, and report tests whose assertion
  depends on a draw or cannot fail.
- (b) No.

Ruled (a) (Rob, 2026-12-27): slice T1, §3.

**A3. How deep does P2 (the TUI) go?**

- (a) Every file, like the other slices.
- (b) Only where it reads engine data: the observation offsets (seed 3),
  the views it reads, and the action numbers it sends.

Ruled (b) (Rob, 2026-12-27).

**A4. Does the sanitizer build join CI?**

- (a) Yes, a Linux job building with ASan and UBSan and running ctest,
  added once the local run (§4) is clean or its findings are triaged.
- (b) No, a one-off local run.

Ruled (a) (Rob, 2026-12-27). The job is its own change, designed and
approved after the local run.

**A5. Report only, or fix small defects as found?**

- (a) Report only. Fixes come after triage (§8), as ROB-84 did.
- (b) Fix a defect at once when the fix is a few lines and the reproduction
  is a test.

Ruled (a) (Rob, 2026-12-27).

**A6. Are rejected candidates recorded?**

- (a) Yes, one line each in the index, with why it was rejected.
- (b) No, only verified findings.

Ruled (a) (Rob, 2026-12-27).

**A7. Are the rules that belong to no single item part of "all content"?**
A1's list names items: cards, relics, potions, enemies, events, Neow. The
run's rules (map generation, room odds, rewards, shop prices, rest, chest)
and combat's rules (damage and block arithmetic, debuff ticks, the turn's
order, draw and shuffle) are checked only where an item's check passes
through them.

- (a) Yes: slices G1 and G2 (§3.1).
- (b) No: they are checked only through the items.

Ruled (a) (Rob, 2026-12-27): slices G1 and G2, §3.1.
