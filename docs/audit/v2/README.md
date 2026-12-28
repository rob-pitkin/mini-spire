# The v2.0.0 audit: index

The method is `docs/design/v2-audit.md`. Read its §5 (what counts as
verified) and §7 (how a session picks up the work) before adding anything
here.

- **Audited code:** 56b210d. A slice audited at a later commit says so in
  its row.
- **Who writes here:** the orchestrating session only, after verifying.
  Subagents report to it and never edit this directory.
- **Ids:** F-NNNN, given in the order findings are verified. The next is
  **F-0151**.

## Tool passes (§4)

| Pass | Status | Result |
|---|---|---|
| Sanitizers (ASan + UBSan) on ctest and the run fuzz | done 2026-12-27 | ctest 1925/1925 with ASan, UBSan and asserts on (`-O1 -g`, no `NDEBUG`); the soak under the same build, 300 seeds: only F-0001. Instrumentation checked: 23 sanitizer report hooks in the test binary, and a signed-overflow canary aborts |
| Invariant soak | done 2026-12-27 | 3,000 seeded runs, 389,807 steps, 1,319,665 legal actions applied to copies, 314,652 fight decision points (5,340 in a choice), 299,245 clone steps. Checks: a legal action exists; every legal action is accepted; mask bytes equal `run_legal_actions`; no staged or queued action outside a choice; a mid-run clone matches at every later step; obs and reward finite. Five of the six checks were shown to fail on an injected fault (finiteness was not). Found F-0001 (5 runs) |
| Profile of `RunEnv::step` | done 2026-12-27 | Release build, fight steps timed by part at deck 10/40/80 and 0/10/30 extra relics, 300 seeds each; `sample` profiles at 0 and 30 relics. obs grows about 9 ns per deck card (per-copy pile planes, expected). apply grows with relics, traced to queue construction: F-0003. Sizes: F-0004. The harness's own `run_legal_actions` dominated the raw profile and was excluded |

## Code slices (§3)

Status: not started, in progress, read (coverage reported), verified (every
candidate verified or rejected).

| Slice | Subject | Status | Coverage | Findings |
|---|---|---|---|---|
| C1 | Turn loop | verified 2026-12-27 | turn_loop.h (367 lines) and turn_loop.cc (2,025) in full; call sites in action.cc, run_loop.cc, bindings and combat_view read to settle candidates | F-0013–F-0021 |
| C2 | Mutators and hook dispatch | verified 2026-12-27 | action.h (343 lines), action_types.h (540), action.cc 1–2004 in full; call chains into C1's and C3's code read to settle candidates | F-0038–F-0049; Q6, Q7 |
| C3 | Executors, drain, mid-card choices | verified 2026-12-27 | action.cc 2005–3684 in full; action_types.h in full; call chains into action.cc 1–2004, turn_loop.cc, run_loop.cc and card.h read to settle candidates | F-0026–F-0036; Q5 |
| C4 | Card data and queries | verified 2026-12-27 | card.h (2,717 lines), card_descriptions.inc (243), query.h (160), query.cc (429), status_effect.h (210) in full: 3,759; CARD_DATABASE walked by a program (271 rows) | F-0052–F-0058; Q8, Q9 |
| C5 | Enemies and encounters | verified 2026-12-27 | enemy.h (400 lines), enemy.cc (1,221), encounter.h (52), encounter.cc (211) in full: 1,884; all 28 factory entry points walked by a program | F-0060–F-0071; Q10, Q11 |
| C6 | Combat state, the fight env, its obs and mask | verified 2026-12-27 | combat_state.{h,cc}, combat_env.{h,cc} in full; struct sweep of 70 definitions in 16 headers (48 members without initialisers, 81 construction sites scanned) | F-0005–F-0012; #6 duplicated F-0004 |
| R1 | Run state: rooms, rewards, shop, rest, chest | verified 2026-12-27 | run_state.h (1,280 lines) and run_state.cc 1–2763 in full: 4,043; run_loop.cc (359) for the mask chain; 35 decompiled canSpawn overrides | F-0072–F-0076 |
| R2 | Events and Neow | verified 2026-12-28 | run_state.cc 2764–3923, event.{h,cc}, neow.{h,cc}, five text .inc files in full: 1,815; every option of all 25 events and 57 Neow cases run to the map by a program; 25 decompiled event classes | F-0077–F-0079; Q12 |
| R3 | Relics, potions, the map, run RNG | verified 2026-12-28 | relic.{h,cc}, potion.{h,cc}, map.{h,cc}, run_rng.h in full: 1,567; all 140 relic and 33 potion rows checked against their decompiled classes by a program; generate_map compared with the decompiled generator over 300,000 seeds, byte-identical | F-0080–F-0089; Q13 |
| R4 | The run env, its obs, loop and mask | verified 2026-12-28 | run_env.{h,cc}, run_obs.{h,cc}, run_loop.{h,cc} in full: 1,117; a walker over 3,000 seeds checking mask, apply, obs and reward at every one of 388,577 steps | F-0090–F-0096, part of F-0089; Q14 |
| B1 | Views and bindings | verified 2026-12-28 | combat_view.{h,cc}, run_view.{h,cc}, bindings/_core.cc in full: 2,930; all 27 bound enums compared with C++ by a script; every move of 25 enemy factories against the decompiled intents | F-0097–F-0104 |
| P1 | Python env, training and logging | verified 2026-12-28 | python/minispire/*.py, 10 files in full: 1,306; SB3 DummyVecEnv and MaskablePPO read where they meet the wrappers; a 2,048-step training smoke run, W&B disabled | F-0105–F-0114; Q15, Q16 |
| P2 | The TUI, where it reads the engine | verified 2026-12-28 | render/, 9 files: 3,625 lines read for engine reads (A3 (b)); every view read, every `_step` call site (9) and every enum lookup checked; driven headless with Pilot | F-0115–F-0122; Q17; corrected F-0053 |
| T1 | The tests | verified 2026-12-28 | 1,925 C++ TESTs and 90 Python test functions located by pattern and each read (counts per pattern in the slice's report); 6 mutations and 11 alternative-distribution builds (plus a libstdc++ emulation, which fails nothing) run against the whole suite | F-0134–F-0149; notes added to F-0001 and F-0086 |

## Parity slices (§3.1)

| Slice | Content | Items | Status | Findings |
|---|---|---|---|---|
| K1 | Ironclad cards 1–25 (Strike … Inflame) | 25 (50 ids) | verified 2026-12-28 | F-0123, F-0124 |
| K2 | Ironclad cards 26–50 (Impervious … Corruption) | 25 (50 ids) | verified 2026-12-28 | F-0127–F-0133 |
| K3 | Ironclad cards 51–75 (Armaments … Infernal Blade) | 25 (50 ids and 35 rung ids) | verified 2026-12-28 | F-0150; extended F-0131 (Fiend Fire, Second Wind) and F-0032 (Havoc) |
| K4 | Colorless cards | 35 | in progress | |
| K5 | Curses and statuses | 15 | in progress | |
| E1 | Normal enemies and encounter tables | 20 | in progress | |
| E2 | Elites and bosses | 6 | not started | |
| L1 | Relics 1–20 | 20 | not started | |
| L2 | Relics 21–40 | 20 | not started | |
| L3 | Relics 41–60 | 20 | not started | |
| L4 | Relics 61–80 | 20 | not started | |
| L5 | Relics 81–100 | 20 | not started | |
| L6 | Relics 101–120 | 20 | not started | |
| L7 | Relics 121–140 | 20 | not started | |
| O1 | Potions | 33 | not started | |
| V1 | Events 1–13 | 13 | not started | |
| V2 | Events 14–25 | 12 | not started | |
| N1 | Neow | 1 | not started | |
| G1 | The run's rules | — | not started | |
| G2 | Combat's rules | — | not started | |

## Findings

| Id | Title | Slice | Kind | Status |
|---|---|---|---|---|
| [F-0001](F-0001.md) | Taking every potion from a potion-only reward screen leaves the run with no way out | soak (R1/R2 code) | defect | open |
| [F-0002](F-0002.md) | card.h's comments give CardData 42 fields and 189 positional rows; they are 77 and 190 | C4 (seed 2) | stale text | open |
| [F-0003](F-0003.md) | Half of a fight step's apply time is spent initialising 12 KB action queues | profile (C1/C2/R1 code) | performance | open |
| [F-0004](F-0004.md) | combat_state.h sizes the suspended queue at ~5 KB of 40-byte actions; it is 12,296 bytes of 96-byte actions | C6 | stale text | open |
| [F-0005](F-0005.md) | A default-constructed CombatEnv holds nine indeterminate fields, and public accessors read them before reset | C6 | defect | open |
| [F-0006](F-0006.md) | A CombatEnv built from a CombatState starts a fight with no cards when reset | C6 | defect | open |
| [F-0007](F-0007.md) | The Bomb's pending damage is not in the observation, though D3 ruled three floats for it | C6 | defect | open |
| [F-0008](F-0008.md) | A louse's Curl Up amount, and whether it has fired, are not in the observation | C6 | parity | open |
| [F-0009](F-0009.md) | Panache's countdown is not in the observation | C6 | parity | open |
| [F-0010](F-0010.md) | The observation scale for Mode Shift is found by a hand-counted 7 | C6 | hazard | open |
| [F-0011](F-0011.md) | kObsCardOrder is unused and its static_assert cannot fail; card.h credits it with a check that is a runtime assert | C6 | hazard | open |
| [F-0012](F-0012.md) | Nine stale comments in C6's files and observation-space.md | C6 | stale text | open |
| [F-0013](F-0013.md) | Kills after a drain's last CheckDeath are never processed: on-death effects and a thief's stolen gold are lost | C1 | defect (parity) | open |
| [F-0014](F-0014.md) | A split child can act in the enemy phase it spawns in | C1 | defect (parity) | open |
| [F-0015](F-0015.md) | Second Wind gains its Block as one total instead of once per exhausted card | C1 | parity | open |
| [F-0016](F-0016.md) | A replayed Rampage can grow a different copy than the one played | C1 | parity | open |
| [F-0017](F-0017.md) | The enemy end-of-turn drain has no death or terminal processing | C1 | hazard | open |
| [F-0018](F-0018.md) | decode_action's "rather than UB" fallback does not cover a negative action | C1 | hazard | open |
| [F-0019](F-0019.md) | Ten stale comments in turn_loop.{h,cc} | C1 | stale text | open |
| [F-0020](F-0020.md) | effects-architecture.md and ordering-notes.md describe turn-loop behaviour that has changed | C1 | stale text | open |
| [F-0021](F-0021.md) | The turn loop heap-allocates on every attack and every end turn | C1 | performance | open |
| [F-0022](F-0022.md) | Panache counts its own play, so a new Panache starts at 4 instead of 5 (Q1, ruled) | C6 | parity | open |
| [F-0023](F-0023.md) | True Grit's random exhaust draws from the combat stream; StS draws it from cardRandomRng | C1 | parity | open |
| [F-0024](F-0024.md) | v2-spec says the choice observation's payload_id is retired; the shipped observation still writes it (Q2) | C6 | stale text | open |
| [F-0025](F-0025.md) | True Grit picks the card it exhausts when it is played, not when its exhaust runs (Q3, ruled) | C1 | parity | open |
| [F-0026](F-0026.md) | A kill or a player death in a resumed choice never ends the fight | C3 | defect | open |
| [F-0027](F-0027.md) | Forethought's single pick reaches the draw pile behind every action already queued | C3 | parity | open |
| [F-0028](F-0028.md) | Limit Break writes Strength directly, so Artifact does not stop it doubling a negative Strength | C3 | parity | open |
| [F-0029](F-0029.md) | Sword Boomerang, Juggernaut and Violence draw from the combat stream where StS uses cardRandomRng | C3 | parity | open |
| [F-0030](F-0030.md) | Exhume can retrieve an exhausted Exhume or Exhume+ | C3 | parity | open |
| [F-0031](F-0031.md) | A draw into a full hand still reshuffles the discard pile | C3 | parity | open |
| [F-0032](F-0032.md) | A played card reaches its pile before its own draw or Havoc's top-card play, so a reshuffle can include it | C3 | parity | open |
| [F-0033](F-0033.md) | A drain entered while a choice is pending runs an action, then overwrites the suspended queue | C3 | hazard | open |
| [F-0034](F-0034.md) | Only an assert stops a choice from writing past its 271 option slots, and the Python build has no asserts | C3 | hazard | open |
| [F-0035](F-0035.md) | Two executors allocate on every turn or every hit | C3 | performance | open |
| [F-0036](F-0036.md) | Two stale comments in the executors and the Action struct | C3 | stale text | open |
| [F-0037](F-0037.md) | Exhume with a full hand sends the card to the discard pile; StS leaves it exhausted (Q5, ruled) | C3 | parity | open |
| [F-0038](F-0038.md) | Kunai, Shuriken, Ornamental Fan and Letter Opener carry their per-turn count into the next fight | C2 | defect (parity) | open |
| [F-0039](F-0039.md) | Orange Pellets clears the shared "played an Attack" flag, so Art of War grants Energy after a turn with an Attack | C2 | defect | open |
| [F-0040](F-0040.md) | Pen Nib doubles every 9th Attack after its first, and a charge earned at the end of a fight is lost | C2 | parity | open |
| [F-0041](F-0041.md) | Buffer is checked after Tungsten Rod and Torii; StS spends Buffer first | C2 | parity | open |
| [F-0042](F-0042.md) | Regen heals after Combust's HP loss; StS heals first | C2 | parity | open |
| [F-0043](F-0043.md) | HP-loss responses go to the back of the queue; StS puts them on top | C2 | parity | open |
| [F-0044](F-0044.md) | Brutality and Demon Form fire before the turn's draw; StS fires them after it | C2 | parity | open |
| [F-0045](F-0045.md) | Mummified Hand picks its card after the Power resolves; StS picks when the Power is played (Q6) | C2 | parity | open |
| [F-0046](F-0046.md) | On exhaust, powers fire before relics, and Charon's Ashes is queued at the back | C2 | parity | open |
| [F-0047](F-0047.md) | A large Whirlwind overflows the action queue: Debug aborts, Release drops hits and duplicates the card | C2 | defect | open |
| [F-0048](F-0048.md) | fire_enemy_power_hooks is still if-based, the ROB-84 review's finding 2.3 | C2 | hazard | open |
| [F-0049](F-0049.md) | Sixteen stale comments in action.h, action.cc and action_types.h | C2 | stale text | open |
| [F-0050](F-0050.md) | The card-played hooks run after the card's actions; StS runs them when the card is played (Q6, ruled) | C2 | parity | open |
| [F-0051](F-0051.md) | effects-architecture.md says player powers fire in Power enum order; the code fires them in its own arm order (Q7, ruled) | C2 | stale text | open |
| [F-0052](F-0052.md) | Perfected Strike counts itself when the card queue plays it; StS does not | C4 | parity | open |
| [F-0053](F-0053.md) | The choice observation shows a Perfected Strike in a pile with itself counted twice (TUI half corrected by P2) | C4 | defect | open |
| [F-0054](F-0054.md) | Brutality's rules text says "Innate"; only Brutality+ is Innate | C4 | defect | open |
| [F-0055](F-0055.md) | The static_asserts that guard the status order tables cannot fail | C4 | hazard | open |
| [F-0056](F-0056.md) | Two type-level card queries are wrong for rung ids; neither is reached today | C4 | hazard | open |
| [F-0057](F-0057.md) | Fourteen stale comments in card.h | C4 | stale text | open |
| [F-0058](F-0058.md) | Seven stale comments in query.h, query.cc, status_effect.h and ordering-notes.md | C4 | stale text | open |
| [F-0059](F-0059.md) | Note 13 and query.cc say StS matches Strikes by name; StS matches a card tag (Q8, ruled) | C4 | stale text | open |
| [F-0060](F-0060.md) | A run draws every normal fight from the Weak pool; StS builds an act list of 3 Weak fights, then Strong ones | C5 | parity | open |
| [F-0061](F-0061.md) | The monster group is drawn on the fight's combat stream; v2-spec §3.5 gives it to the encounter stream, which nothing uses | C5 | defect | open |
| [F-0062](F-0062.md) | Small Slimes and the "weak wildlife" slot are drawn with the wrong odds | C5 | parity | open |
| [F-0063](F-0063.md) | Small Slimes and Lots of Slimes put their enemies in a different slot order from StS | C5 | parity | open |
| [F-0064](F-0064.md) | Acid Slime (M) and (L) spread a banned move's chance pro rata; StS re-rolls with fixed odds | C5 | parity | open |
| [F-0065](F-0065.md) | Jaw Worm's conditional move odds are the wiki's rounded figures, not the game's | C5 | parity | open |
| [F-0066](F-0066.md) | A sleeping Lagavulin starts with 0 Block; StS gives it 8, so the engine wakes it on attacks StS's block absorbs | C5 | parity | open |
| [F-0067](F-0067.md) | RewriteIntent changes an enemy's last move but keeps the old move's repeat count | C5 | hazard | open |
| [F-0068](F-0068.md) | Large slimes and the Slime Boss hold their split children from fight start, and every clone copies them | C5 | performance | open |
| [F-0069](F-0069.md) | Ten stale comments in enemy.h, enemy.cc, encounter.cc, bosses.md and observation-space.md | C5 | stale text | open |
| [F-0070](F-0070.md) | v2-spec §3.5 does not list enemy HP and in-group composition rolls on the fight's stream (Q10, ruled) | C5 | stale text | open |
| [F-0071](F-0071.md) | EnemyKind::Mugger is a dead index: no Act 1 fight can contain one (Q11, ruled) | C5 | defect | open |
| [F-0072](F-0072.md) | The shop's second Attack and second Skill are drawn with different odds from StS | R1 | parity | open |
| [F-0073](F-0073.md) | The `?` roll gives a different room from StS at index 99 once the bands pass 100, and can reach index 100 on libc++ | R1 | parity | open |
| [F-0074](F-0074.md) | With a Dream Catcher reward up, the five rest methods accept a second campfire action | R1 | hazard | open |
| [F-0075](F-0075.md) | Tiny House's upgrade pick and its potion are correlated; the code and relic-effects.md say they "look independent" | R1 | parity | open |
| [F-0076](F-0076.md) | Nine stale comments in run_state.h and run_state.cc | R1 | stale text | open |
| [F-0077](F-0077.md) | Wing Statue hides Destroy for a deck whose only qualifying Attack is Searing Blow or Fiend Fire+ (Q12, ruled) | R2 | parity | open |
| [F-0078](F-0078.md) | "As StS's events guard their grids" is false for four events | R2 | stale text | open |
| [F-0079](F-0079.md) | The event and Neow text headers list fewer departures from wiki.gg than the rows make | R2 | stale text | open |
| [F-0080](F-0080.md) | Frozen Eye is in every run's shop pool and can be stocked and bought; v2-spec §9 excludes it (Q13, ruled) | R3 | defect | open |
| [F-0081](F-0081.md) | Velvet Choker's icon is always 0 in a fight; StS shows the cards played this turn | R3 | defect | open |
| [F-0082](F-0082.md) | The run observation marks positions with no room on floors 1, 9 and 15 as rooms | R3 | defect | open |
| [F-0083](F-0083.md) | Stone Calendar's icon is plain on the reward screen after it fires; StS keeps it grey until the next room | R3 | parity | open |
| [F-0084](F-0084.md) | Stream seeds are cut to 32 bits, so about 1 run in 100,000 has two streams that are the same generator | R3 | hazard | open |
| [F-0085](F-0085.md) | The map, which never changes after generation, is most of the cost of copying a RunState | R3 | performance | open |
| [F-0086](F-0086.md) | v2-spec §4.1 and map.cc say the sibling rule covers six room types; the game's covers five | R3 | stale text | open |
| [F-0087](F-0087.md) | Ten stale comments in relic.h, relic.cc, map.h, map.cc and run_rng.h | R3 | stale text | open |
| [F-0088](F-0088.md) | v2-spec's stream table, map steps and relic notes are behind the code | R3 | stale text | open |
| [F-0089](F-0089.md) | Seven tables and observation blocks are indexed by an enum or a hand count with no size check | R3, R4 | hazard | open |
| [F-0090](F-0090.md) | We Meet Again's offered potion and card are not in the run observation | R4 | defect | open |
| [F-0091](F-0091.md) | Four floats of the current-event one-hot can never be set | R4 | defect | open |
| [F-0092](F-0092.md) | Two copies of one potion on the shop shelf look the same as one copy (Q14, ruled) | R4 | defect | open |
| [F-0093](F-0093.md) | An elite's Bottled relic opens its grid before the player can see or take the card reward | R4 | parity | open |
| [F-0094](F-0094.md) | In a fight, RunObs::write zeroes the 8,773-float prefix twice | R4 | performance | open |
| [F-0095](F-0095.md) | The run observation restates the combat layout by literal index | R4 | hazard | open |
| [F-0096](F-0096.md) | Four stale comments in the run env and loop, and three stale numbers in run-env.md | R4 | stale text | open |
| [F-0097](F-0097.md) | Du-Vu Doll's icon drops while a curse is staged in a choice or waiting in the card queue | B1 | defect | open |
| [F-0098](F-0098.md) | An enemy's intent damage ignores the player's Intangible; StS shows 1 | B1 | parity | open |
| [F-0099](F-0099.md) | The Guardian's Twin Slam intent is not flagged as a buff; StS declares ATTACK_BUFF | B1 | parity | open |
| [F-0100](F-0100.md) | Out-of-range enum values built in Python reach unchecked table lookups: wrong results and a segfault | B1 | defect | open |
| [F-0101](F-0101.md) | After truncation, RunEnv's views offer actions that step refuses, and writing the mask array lets step run past the cap | B1 | defect | open |
| [F-0102](F-0102.md) | The fight view's CharacterView leaves out three numbers a player can see | B1 | defect | open |
| [F-0103](F-0103.md) | Three bindings test fixtures restate run-loop steps in bindings/ | B1 | hazard | open |
| [F-0104](F-0104.md) | Seven stale comments in combat_view and the bindings | B1 | stale text | open |
| [F-0105](F-0105.md) | The Gymnasium wrappers return the engine's own buffer, so the stored terminal observation is the next episode's first; on the run env this corrupts PPO's truncation bootstrap (Q15, ruled) | P1 | defect | open |
| [F-0106](F-0106.md) | eval.py compares every policy with 52.8%, the random win rate of the single Jaw Worm fight, not of the env it evaluates | P1 | stale text | open |
| [F-0107](F-0107.md) | Evaluation results carry no layout version or git SHA, which v2-spec requires of every published result | P1 | defect | open |
| [F-0108](F-0108.md) | `Minispire-v0` keeps its id though its spaces changed, against the registration's own comment | P1 | stale text | open |
| [F-0109](F-0109.md) | A fight's play log cannot replay a game played with `--pool` or `--deck`: nothing records them | P1 | defect | open |
| [F-0110](F-0110.md) | SB3's `make_vec_env("Minispire-v0")` fails; `MinispireRun-v0` works | P1 | defect | open |
| [F-0111](F-0111.md) | `minispire-play --deck none` accepts the CardId.None sentinel and crashes at reset | P1 | defect | open |
| [F-0112](F-0112.md) | Training runs with adjacent `--seed` values share 7 of their 8 environments' seed streams | P1 | hazard | open |
| [F-0113](F-0113.md) | `evaluate()` fixes the pool, the deck and `normalize` to their defaults and records none of them | P1 | hazard | open |
| [F-0114](F-0114.md) | Ten stale comments and doc lines in the Python package and v2-spec | P1 | stale text | open |
| [F-0115](F-0115.md) | The fight's choice screen never shows how many cards to pick, and says "a card" on menus that take several | P2 | defect | open |
| [F-0116](F-0116.md) | The three bosses are drawn with the knockout frame, "(dead)", while alive | P2 | defect | open |
| [F-0117](F-0117.md) | During the boss fight the header reads "Floor 16/15" | P2 | defect | open |
| [F-0118](F-0118.md) | Unplayable cards are drawn with a cost of {0}; StS draws no cost | P2 | defect | open |
| [F-0119](F-0119.md) | A Searing Blow upgraded past +5 is shown as Searing Blow+5 with 42 damage, and its upgrade shows as "nothing" | P2 | defect | open |
| [F-0120](F-0120.md) | The TUI's card boxes show the printed damage and block; StS shows them after Strength, Dexterity, Weak and Frail | P2 | defect | open |
| [F-0121](F-0121.md) | Sleep, Stun and Unknown intents have no flag, so the TUI shows "(none)" and the observation's intent block is all zero | P2 | parity | open |
| [F-0122](F-0122.md) | Two stale comments about what the TUI reads | P2 | stale text | open |
| [F-0123](F-0123.md) | Iron Wave deals its damage before it gains its block; in StS the block comes first, so Juggernaut's hit lands before Curl Up's block | K1 | parity | open |
| [F-0124](F-0124.md) | A debuff from a card whose hit killed the target still lands on the corpse, and Champion Belt and Sadistic Nature fire for it | K1 | hazard | open |
| [F-0125](F-0125.md) | The TUI's run log records only the shaped reward; run-reward.md §5 requires the raw return beside it (Q16, ruled) | P1 | defect | open |
| [F-0126](F-0126.md) | The observation cannot tell Searing Blow+5 from +6 and above, which a run can reach (Q17, ruled) | P2 | defect | open |
| [F-0127](F-0127.md) | No Draw stacks and loses one stack a turn, so a second application blocks the next turn's draw; in StS No Draw never stacks | K2 | parity | open |
| [F-0128](F-0128.md) | Battle Trance's No Draw is applied in the late drain, so draws its own play triggers still happen; StS refuses them | K2 | parity | open |
| [F-0129](F-0129.md) | No Draw is removed after the end-of-turn drain, so Dark Embrace's draws from ethereal exhausts are refused; in StS they are kept | K2 | parity | open |
| [F-0130](F-0130.md) | Dark Embrace draws after the last enemy dies; StS's power checks for that and does not draw | K2 | parity | open |
| [F-0131](F-0131.md) | Sever Soul, Fiend Fire and Second Wind take the hand at translation; StS reads it when the action runs, so cards drawn first are counted too | K2 | parity | open |
| [F-0132](F-0132.md) | Block has no 999 cap | K2 | parity | open |
| [F-0133](F-0133.md) | Playing Barricade or Corruption a second time stacks the power to 2; StS skips the second application | K2 | parity | open |
| [F-0134](F-0134.md) | Seven "every enemy" tests run on a lone Jaw Worm, so they cannot fail | T1 | defect | open |
| [F-0135](F-0135.md) | PreservedInsectDoesNotWakeASleepingEnemy asserts a tautology, and its comment is false | T1 | defect | open |
| [F-0136](F-0136.md) | Du-Vu Doll's Strength per curse has no test, and the comment says it cannot be tested | T1 | defect | open |
| [F-0137](F-0137.md) | The "observation updates after a step" tests hold when the observation never changes | T1 | defect | open |
| [F-0138](F-0138.md) | OrichalcumGivesBlockWhenYouEndTurnWithNone asserts nothing | T1 | defect | open |
| [F-0139](F-0139.md) | Eleven tests depend on which Weak encounter seed 1 draws, and fail under valid alternative distributions | T1 | hazard | open |
| [F-0140](F-0140.md) | GremlinWizardChargeCycle requires HP 23–25; the engine and the game roll 21–25 | T1 | defect | open |
| [F-0141](F-0141.md) | The Scrap Ooze test assumes the relic found never changes HP | T1 | hazard | open |
| [F-0142](F-0142.md) | The treasure chest test counts Old Coin's 300 gold as chest gold | T1 | hazard | open |
| [F-0143](F-0143.md) | Three "free for the turn" tests assert cost 0 on every generated card; an X-cost card keeps X, in the engine and in StS | T1 | hazard | open |
| [F-0144](F-0144.md) | GenerationUsesItsOwnRngStream asserts that two draws differ | T1 | hazard | open |
| [F-0145](F-0145.md) | Seed sweeps wait for the sampler to produce a shape, and one can run its assertion zero times | T1 | hazard | open |
| [F-0146](F-0146.md) | The Python "greedy attack" policy indexes the mask by CardId, so it never plays the cards it lists | T1 | hazard | open |
| [F-0147](F-0147.md) | test_reset_different_seeds_produce_different_trajectories rests on a probability, and its comment describes the old fight | T1 | hazard | open |
| [F-0148](F-0148.md) | Stale comments in the tests | T1 | stale text | open |
| [F-0149](F-0149.md) | A test pins the generatable colorless pool at 34 where the count can be derived | T1 | hazard | open |
| [F-0150](F-0150.md) | Second Wind's exhausts keep a card's Forethought discount; StS's ExhaustSpecificCardAction clears it | K3 | parity | open |

## Questions for Rob

Raised by a slice, verified as far as the sources go, and needing a ruling
rather than a fix.

- **Q1 (C6), RULED by Rob 2026-12-27: use StS1, a new Panache starts at 5. Logged as F-0022.** Does Panache count its own play? colorless-effects.md
  Batch 5 rules that it does (Rob, 2026-09-19, "from play"), reasoning that
  "`use()` queues the power before `UseCardAction` triggers `onUseCard`".
  The decompiled call chain says otherwise. `AbstractPlayer.useCard` runs
  `c.use()` (AbstractPlayer.java:1351), and Panache's `use()` only queues
  `addToBot(new ApplyPowerAction(... new PanachePower ...))`
  (Panache.java:26). The next line constructs `UseCardAction`
  (AbstractPlayer.java:1352), whose constructor calls `onUseCard` on the
  powers held at that moment (UseCardAction.java:37–40), before the queued
  power is applied. So in StS1 a newly played Panache starts at 5. The
  engine gives 4. The wiki says nothing on it. The ruling may describe
  StS2.
- **Q2 (C6), RULED by Rob 2026-12-27: option (a), replace the slots with a (CardId, cost) observation before the tag. Recorded in F-0024.** Is decision-points.md §5.2's revisit condition met? ROB-89
  kept the shared option-slot channel "until v2's decision types turn out
  not to need" it. Since then v2-spec §6.2 replaced the positional channel,
  map, shop, event and rest got their own blocks, and the combat choice
  block holds only card screens (run-env.md O3). Not a defect; a design
  question.
- **Q3 (C1), RULED by Rob 2026-12-27: not accepted; pick at the exhaust step, as StS does. Logged as F-0025.** Is True Grit's exhaust roll at translation accepted? The
  ROB-84 review's finding 1.3 (architecture-review.md §4, Slice 1): the
  random exhaust is rolled when the card is translated (turn_loop.cc:285–297,
  `state.rng`), not when the exhaust resolves. It still stands as described,
  and it has no line in the review's §5 dispositions and no ordering-notes
  entry. Accepted debt, or a finding? (Separately, the roll uses the wrong
  stream: F-0023.)
- **Q4 (C1), RULED by Rob 2026-12-27: option (b), a per-instance id the replay carries. Recorded in F-0016.** Does card-queue.md §3.1 stand? Its premise, "growing a copy
  that is not the original cannot be seen", fails when the copies differ in
  a cost layer (F-0016). Either the identity takes the cost layers, or §3.1
  records the divergence as accepted.

- **Q5 (C3), RULED by Rob 2026-12-27: follow StS, Exhume does nothing with a full hand. Logged as F-0037.** Does ordering-notes note 22 stand for Exhume? Note 22
  applies Dual Wield's wiki rule ("if a copy surpasses the hand size limit,
  it goes to the discard pile") to Exhume, through the shared
  `add_card_to_hand`. StS's `ExhumeAction.update` does nothing at all when
  the hand holds 10, and checks it before any grid opens
  (ExhumeAction.java:36–40); the card stays exhausted. Reachable when Havoc,
  Mayhem or Distilled Chaos plays Exhume into a 10-card hand. The wiki's
  Exhume page does not cover a full hand.

- **Q6 (C2), RULED by Rob 2026-12-27: no; run the card-played hooks when the card is played, as StS does. Logged as F-0050.** Is CardPlayedHook's position accepted? The engine runs the
  card-played hooks (relics' and powers' `onUseCard`) as an action after the
  card's own actions. StS calls `onUseCard` from `UseCardAction`'s
  constructor, during `useCard`, after `use()` has queued the card's actions
  and before any of them run (AbstractPlayer.java:1351–1352). What a hook
  queues with `addToBot` lands behind the card's actions either way; what it
  does at once does not: Mummified Hand's pick (F-0045), Pen Nib's and
  Kunai's counts, and Panache's countdown (F-0022, whose fix this decides).
  post-win-queue.md R3 calls it "D1's timing question again"; Enrage
  (ordering-notes note 3) and the Pen Nib and Vigor spending in
  curse-effects §3.8 are written as relying on the current position. No
  ordering-notes entry accepts it.
- **Q7 (C2), RULED by Rob 2026-12-27: keep a fixed order, documented as the code's arm order; record StS's application order as a divergence. Logged as F-0051.** Is "Power enum order" still the firing-order rule?
  effects-architecture.md (lines 220–223) makes player powers fire "in a
  fixed canonical order (Power enum order)". StS fires them in the order
  they were applied (the `powers` list). The engine's hook arms follow
  neither: Flame Barrier precedes Brutality in the enum and fires after it,
  and Ritual fires after Combust (F-0049 row 14). No observable effect was
  found; the question is which rule the code and the doc should state.
- **Q8 (C4), RULED by Rob 2026-12-27: yes, cite the tag; no code change. Logged as F-0059.** Should ordering-notes note 13 state the Strike rule as StS's
  tag? Note 13 and query.cc:13–16 define "a Strike" as a card with
  "Strike" in its name. StS uses `CardTags.STRIKE` (PerfectedStrike.isStrike,
  StrikeDummy). Today the two give the same set: the red and colorless cards
  with the tag are Perfected Strike, Pommel Strike, Strike, Twin Strike, Wild
  Strike and Swift Strike (code search for `"CardTags.STRIKE"` in
  aeubanks/sts), and `CARD_DATABASE` has exactly those 6 cards, 12 ids, with
  "Strike" in the name. Not a defect; a question of which rule the note
  states.
- **Q9 (C4), RULED by Rob 2026-12-27: from the v2.0.0 tag on, and the comments say so. Recorded in F-0057 (row 1).** When does "CardIds are append-only" start to bind? card.h:16–18
  says enumerator values are action indices and must only be appended. Burn+
  was inserted mid-enum (c5e21e6), shifting 152 ids, and the v2 action
  layout changed every block anyway. Does the rule bind from the v2.0.0 tag
  on, and should the comment say so?
- **Q10 (C5), RULED by Rob 2026-12-27: keep one combat stream; the §3.5 row names HP and composition rolls. Logged as F-0070.** Should enemy HP and in-group composition rolls share the
  fight's stream with the shuffle?** v2-spec §3.5 puts shuffles and enemy AI
  on `combat[floor]`. The engine also draws each enemy's HP and the group's
  composition there, so how many draws an encounter's factories take changes
  the deck order: the same seed and deck deal in a different order in a Weak
  fight and an Elite fight on 510 of 1000 seeds
  (`scratchpad/agents/c5/stream.cc`). StS keeps separate generators
  (shuffleRng, aiRng, monsterHpRng, miscRng), so its shuffle does not depend
  on the enemies. Distributions are unaffected either way.
- **Q11 (C5), RULED by Rob 2026-12-27: cut it before the tag. Logged as F-0071.** Is EnemyKind::Mugger a dead index under §5.1 rule 5? No Act 1
  encounter, event or boss builds a Mugger; in StS it appears only in Act 2's
  "2 Thieves" (MonsterHelper.java:456–457), and thievery.md:8–9 already
  calls it "an Act 2 enemy, outside the Act 1 pools". It is counted in
  `kNumEnemyKinds`, so it takes one float in each of the 5 enemy slots'
  kind one-hot. §5.1's note on inherited v1.0.0 content covers the 189 cards
  only.
- **Q12 (R2), RULED by Rob 2026-12-28: option (a), a query for StS's `baseDamage`. Recorded in F-0077.** Where should Wing Statue read StS's `baseDamage` for the
  cards whose damage is computed (F-0077)?** (a) A query returning StS's
  `baseDamage`: `CardData.damage`, except `damage_per_exhausted` for Fiend
  Fire and the rung's baseline plus the copy's upgrades for Searing Blow. The
  gate calls it, and `CardData.damage` stays what combat reads. It is the
  function F-0056 already asks `base_card_damage` to be for Searing Blow. (b)
  Store `baseDamage` in `CardData.damage` for those cards. Combat reads that
  field, so every damage path for them would need checking for double
  counting. (c) Special-case the two cards in the gate.
- **Q13 (R3), RULED by Rob 2026-12-28: cut it from the vocabulary, 140 → 139 relics. Recorded in F-0080.** Once Frozen Eye leaves the shop pool (F-0080), does it leave
  the vocabulary?** Nothing else in Act 1 can grant a Shop-tier relic, so it
  would be a dead index under §5.1 rule 5: `RELICS` 140 → 139, the Shop pool
  17 → 16. Black Blood was cut from `RELICS` on the same grounds (§5.1,
  Rob 2026-08-27). Or §9 means "kept in the vocabulary, never stocked".
  B1 adds: while it stays buyable, a holder in StS sees the draw pile in
  order, which neither the observation nor `state_piles` (a count map,
  combat_view.h:30–33) shows, and its effect is not built.
- **Q14 (R4), RULED by Rob 2026-12-28: no; add a copy count. StS1's source allows repeats. Recorded in F-0092.** Does run-env.md's R4 ruling accept hiding a second copy of a
  potion on the shop shelf (F-0092)?** R4 ruled that a purchase takes the
  cheapest copy, when asked about The Courier's restock, and v2-spec §5.9's
  as-built note describes "the cheapest unsold copy". Repeats need no
  Courier: 9.9% of 20,000 generated shops have one. If R4 covers the
  observation, O5's "one deliberate omission" (run-env.md:463) needs a second
  entry and F-0092 becomes stale text.
- **Q15 (P1), RULED by Rob 2026-12-28: option (a), copy at the wrapper. Recorded in F-0105.** Should the Gymnasium wrappers copy the observation (F-0105)?**
  (a) Copy at the wrapper, about 1.5 µs a step; the core's views stay
  zero-copy for callers who want them. (b) Keep the view and document that
  SB3's `terminal_observation` and Gymnasium's `final_obs` are unusable.
  CLAUDE.md and README.md:27–28 promise zero copy and "no per-step
  allocation", but the run env's default (`normalize=True`) already
  allocates every step.
- **Q16 (P1), RULED by Rob 2026-12-28: yes. Logged as F-0125.** Does run-reward.md §5 ("always log the RAW UNSHAPED return
  alongside the shaped one") cover the TUI's run log?** The run log's
  `"reward"` is the shaped reward under the TUI's default coefficients
  (app.py:188, `_core.RunEnv()`), and the log records neither `raw_reward`
  nor the coefficients.
- **Q17 (P2), RULED by Rob 2026-12-28: option (c), a float per pile for upgrades past +5. Logged as F-0126.** observation-space.md A2 rests on the tail past the top rung
  being unreachable; in a run it is reachable. Does A2 still hold?** A2
  (observation-space.md:192–199, 427–430) accepts that the observation and
  action ids saturate at the top rung, "a region no realistic combat
  reaches", written when Searing Blow could upgrade only through Armaments
  in one fight. In a run, rest sites, the Upgrade Shrine, Whetstone and the
  Egg relics upgrade the master deck, and past Searing Blow+5 the copy
  counts `upgrades` (run_state.cc:1521). Six upgrades on one card in Act 1
  is rare but possible, and the observation then cannot tell +5 (42 damage)
  from +6 (51). F-0119 covers the views and the TUI.

## Rejected candidates

One line each: the slice, the claim, and why it failed verification.

- Seed 2, part: card.h:2597's "at 154" as a stale row count. It is historical ("survivable at 8 cards and is not at 154"), not a claim about the table's size.
- C1 question (premise changed by F-0043; re-examine when F-0043 is fixed): Hemokinesis, Bloodletting and Offering queue their HP loss after the card's other effects; StS queues `LoseHPAction` first (Hemokinesis.java:35–36). No observable difference found: the draws HP loss triggers (Runic Cube, Centennial Puzzle) are `push_back` either way, and a Hemokinesis at exactly the player's HP that kills the last enemy ends in a loss in both, because the player's terminal check runs first (`scratchpad/agents/c1/hemo_order.cc`: `outcome=2 player_hp=0 enemy_hp=0`).
- C1 note on F-0005: `Enemy::consecutive_count` (enemy.h:293) has no initialiser. C6's struct sweep already scanned Enemy's five uninitialised members at their construction sites and reported no read before a factory sets them; `Character::current_block` is already in F-0005.
- C6 #6: the suspended queue's size and clone timing in combat_state.h:159–162. A duplicate of F-0004, logged first; its clone measurement is added there.
- Soak: an out-of-range action reaching `decode_action`'s assert. The harness called `decode_action` itself while printing; `run_apply_action` range-checks first (run_loop.cc:300) and `RunEnv::step` throws.
- K2 question: Brutality's arm (action.cc:1825–1830) loses its HP before its draw; `BrutalityPower.atStartOfTurnPostDraw` queues the draw first. No observable difference found, even with F-0043 fixed: the same cards are drawn in the same order, and the HP loss is DAMAGE-typed, so the post-win filter keeps it either way. Rejected on the precedent of the C1 Hemokinesis candidate above; the timing relative to the turn's draw is F-0044.
