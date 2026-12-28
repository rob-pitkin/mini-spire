# The v2.0.0 audit: index

The method is `docs/design/v2-audit.md`. Read its §5 (what counts as
verified) and §7 (how a session picks up the work) before adding anything
here.

- **Audited code:** 56b210d. A slice audited at a later commit says so in
  its row.
- **Who writes here:** the orchestrating session only, after verifying.
  Subagents report to it and never edit this directory.
- **Ids:** F-NNNN, given in the order findings are verified. The next is
  **F-0077**.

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
| R1 | Run state: rooms, rewards, shop, rest, chest | verified 2026-12-27 | run_state.h (1,280 lines) and run_state.cc 1–2763 in full: 4,043; run_loop.cc (359) for the mask chain; 36 decompiled canSpawn overrides | F-0072–F-0076 |
| R2 | Events and Neow | in progress | | |
| R3 | Relics, potions, the map, run RNG | in progress | | |
| R4 | The run env, its obs, loop and mask | not started | | |
| B1 | Views and bindings | not started | | |
| P1 | Python env, training and logging | not started | | |
| P2 | The TUI, where it reads the engine | not started | | |
| T1 | The tests | not started | | |

## Parity slices (§3.1)

| Slice | Content | Items | Status | Findings |
|---|---|---|---|---|
| K1 | Ironclad cards 1–25 | 25 | not started | |
| K2 | Ironclad cards 26–50 | 25 | not started | |
| K3 | Ironclad cards 51–75 | 25 | not started | |
| K4 | Colorless cards | 35 | not started | |
| K5 | Curses and statuses | 15 | not started | |
| E1 | Normal enemies and encounter tables | 20 | not started | |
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
| [F-0032](F-0032.md) | A played card reaches its pile before its own draw, so a reshuffle can include it | C3 | parity | open |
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
| [F-0053](F-0053.md) | The choice observation shows a Perfected Strike in a pile with itself counted twice | C4 | defect | open |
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
- **Q11 (C5), RULED by Rob 2026-12-27: cut it before the tag. Logged as F-0071.** Is EnemyKind::Mugger a dead index under §5.1 rule 5?** No Act 1
  encounter, event or boss builds a Mugger; in StS it appears only in Act 2's
  "2 Thieves" (MonsterHelper.java:456–457), and thievery.md:8–9 already
  calls it "an Act 2 enemy, outside the Act 1 pools". It is counted in
  `kNumEnemyKinds`, so it takes one float in each of the 5 enemy slots'
  kind one-hot. §5.1's note on inherited v1.0.0 content covers the 189 cards
  only.

## Rejected candidates

One line each: the slice, the claim, and why it failed verification.

- Seed 2, part: card.h:2597's "at 154" as a stale row count. It is historical ("survivable at 8 cards and is not at 154"), not a claim about the table's size.
- C1 question (premise changed by F-0043; re-examine when F-0043 is fixed): Hemokinesis, Bloodletting and Offering queue their HP loss after the card's other effects; StS queues `LoseHPAction` first (Hemokinesis.java:35–36). No observable difference found: the draws HP loss triggers (Runic Cube, Centennial Puzzle) are `push_back` either way, and a Hemokinesis at exactly the player's HP that kills the last enemy ends in a loss in both, because the player's terminal check runs first (`scratchpad/agents/c1/hemo_order.cc`: `outcome=2 player_hp=0 enemy_hp=0`).
- C1 note on F-0005: `Enemy::consecutive_count` (enemy.h:293) has no initialiser. C6's struct sweep already scanned Enemy's five uninitialised members at their construction sites and reported no read before a factory sets them; `Character::current_block` is already in F-0005.
- C6 #6: the suspended queue's size and clone timing in combat_state.h:159–162. A duplicate of F-0004, logged first; its clone measurement is added there.
- Soak: an out-of-range action reaching `decode_action`'s assert. The harness called `decode_action` itself while printing; `run_apply_action` range-checks first (run_loop.cc:300) and `RunEnv::step` throws.
