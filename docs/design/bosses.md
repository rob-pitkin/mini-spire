# The Act 1 bosses (#8)

Status: **built (2026-11-29).** Agreed by Rob 2026-11-28 (B1–B5 as
recommended). Step 1 is §8, step 2 §9, step 3 §10.

v2-spec §11 step 8, "Bosses → M5: an agent that completes a run". Until now a
run has ended as a win on leaving floor 15's room, a stand-in that
`RunState::final_floor` marks. This design replaces it with the real ending:
the Act 1 boss, fought on floor 16, and the run won when the boss dies.

## 1. Sources

Decompiled StS (`aeubanks/sts`):

- `monsters/exordium/SlimeBoss.java`, `Hexaghost.java`, `TheGuardian.java`;
- `cards/status/Burn.java`;
- `actions/unique/BurnIncreaseAction.java`;
- `powers/ModeShiftPower.java`, `SharpHidePower.java`;
- `dungeons/Exordium.java` (`initializeBoss`).

wiki.gg: [Slime Boss](https://slaythespire.wiki.gg/wiki/Slime_Boss),
[Hexaghost](https://slaythespire.wiki.gg/wiki/Hexaghost) and
[The Guardian](https://slaythespire.wiki.gg/wiki/The_Guardian). Where the two
disagree, it is noted in place.

## 2. The three bosses (A0)

### 2.1 Slime Boss: 140 HP

- **Pattern**, from turn 1, repeated: Goop Spray, Preparing, Slam.
  - Goop Spray adds 3 Slimed to the discard pile (intent: strong debuff).
  - Preparing does nothing (intent: unknown).
  - Slam deals 35.
- **Split.** When a hit leaves it at or below half its max HP (`currentHealth
  <= maxHealth / 2`) and its intent is not already Split, the intent becomes
  Split at once (the `damage` override). On its turn it dies and spawns a Spike
  Slime (L) and an Acid Slime (L), each with the boss's current HP as both
  current and max HP.
- The engine's Large slimes already split this way (`Move.splits`, the
  `HpAtOrBelow` trigger). The two it spawns are ordinary Large slimes, which
  split again at half of their own max HP.
- The wiki agrees.

### 2.2 Hexaghost: 250 HP

- **Turn 1, Activate** (intent: unknown) does nothing to the player. It sets
  Divider's damage per hit to `player HP / 12 + 1`, read **when Activate
  resolves** (`Hexaghost.takeTurn`).
- **Turn 2, Divider:** that damage, 6 times.
  - The wiki says "your HP at the start of the turn". That is the same HP
    unless something changes it between the enemy's turn and the player's next
    turn. The decompiled code governs.
- **Then a 7-move loop:** Sear, Tackle, Sear, Inflame, Tackle, Sear, Inferno.
  - Sear deals 6 and adds a Burn to the discard pile.
  - Tackle deals 5 × 2.
  - Inflame gives 12 block and +2 Strength.
  - Inferno deals 2 × 6, then `BurnIncreaseAction`: it upgrades every Burn in
    the **draw and discard piles** to Burn+, adds 3 Burn+ to the discard pile,
    and makes every later Sear add Burn+.
- **Burn:** unplayable. At the end of the turn, if it is in hand, it deals 2
  (Burn+ 4) to the player as THORNS damage, which block absorbs. The engine
  already has Burn from Immolate, with that end-of-turn damage
  (`turn_loop.cc`).
- **The wiki agrees**, apart from its own Inferno inconsistency (it lists 2 × 6
  and says "24 damage"). The 24 is 6 × (2 + 2 Strength from turn 6's Inflame).

### 2.3 The Guardian: 240 HP

- **Offensive mode**, repeated: Charging Up, Fierce Bash, Vent Steam,
  Whirlwind.
  - Charging Up gives 9 block.
  - Fierce Bash deals 32.
  - Vent Steam applies 2 Weak and 2 Vulnerable.
  - Whirlwind deals 5 × 4.
- **Mode Shift**, a power at 30 (`ModeShiftPower`).
  - While offensive, every point of **HP** it loses (blocked damage does not
    count) lowers the power's amount and adds to a running count.
  - When the count reaches the threshold, a queued state change (after the
    current hit finishes) sends it into defensive mode:
    - Mode Shift is removed;
    - it gains 20 block;
    - the threshold rises by 10;
    - its intent becomes Close Up.
- **Defensive mode:** Close Up, Roll Attack, Twin Slam, then the offensive loop
  from Whirlwind.
  - Close Up applies Sharp Hide 3.
  - Roll Attack deals 9.
  - Twin Slam deals 8 × 2, removes Sharp Hide, loses all its block, and
    re-applies Mode Shift at the new threshold.
- **Sharp Hide:** whenever the player plays an Attack card (once per card, not
  per hit), the player takes its amount as THORNS damage.
- The wiki agrees. It says "after losing X HP", and is silent on the block
  lost when it returns to offensive mode, which the decompiled
  `LoseBlockAction` settles.

### 2.4 Which boss

`Exordium.initializeBoss` depends on the save profile:

- A new profile meets the Guardian first, then Hexaghost, then Slime Boss.
- Once all three have been seen, the three are shuffled on `monsterRng` and the
  first is the act's boss.

See B1.

## 3. The run around the boss

- **The boss is chosen at run start** and is visible from floor 1 (v2-spec
  §5.10 rule 3), so a human plans the act around it. B1 covers how it is
  chosen.
- **Floor 16 is the boss.** The map has 15 rows (floors 1–15), with floor 15 a
  rest site. In StS the boss is a single node above the map's top row. B2
  covers how the run reaches it.
- **The run is won when the boss dies** (all its enemies dead, the Slime Boss's
  two slimes included), and lost if the player dies there. The floor-count
  stand-in goes: `final_floor` stops being a win condition. There is no boss
  reward, relic choice or Act 2, because v2.0.0 ends at the Act 1 boss
  (v2-spec §1, §9).
- **`CombatState::is_boss`** is set for the fight. Smoke Bomb's mask already
  reads it (`query.cc`). StS's `SmokeBomb.canUse` refuses if any monster in the
  room is a boss, dead ones included, so the Slime Boss still blocks it after
  splitting.
- **Pantograph** is wired: it heals 25 HP at the start of a boss fight. That
  makes the relic count 139 of 140, with only Frozen Eye left, excluded.
- **The reward's floor count.** In the boss fight 15 floors are cleared (S2),
  so Φ peaks at 15 × 0.04 + 0.2 × hp/80: 0.8 at 80 HP, 0.875 at 110. That is
  still below the win reward, so S3's property holds.
- **The fight's stream.** The boss fight is seeded like any other fight, on the
  floor's encounter stream, at floor 16.

## 4. Engine work

| piece | needed by | state now |
|---|---|---|
| multi-hit enemy moves: `Move.hits`, each hit applying Strength, Weak, the player's Vulnerable and block separately, and stopping if the player dies | Hexaghost (Tackle, Divider, Inferno), the Guardian (Whirlwind, Twin Slam) | missing: `Move` has one `damage` |
| a move's damage set at runtime | Hexaghost's Divider | missing |
| Burn+ | Hexaghost's Inferno and later Sears | missing; Burn exists |
| upgrading the Burns in the draw and discard piles, then adding 3 Burn+ | Inferno | missing |
| a running HP-lost counter with a rising threshold, and a state change queued after the hit | the Guardian's Mode Shift | missing (the July notes' "DamageAccumThreshold") |
| thorns on each Attack card played | Sharp Hide | missing |
| split into two Large slimes at the boss's HP | Slime Boss | built (`Move.splits`, `HpAtOrBelow`) |
| a deterministic move cycle | all three | built (the Markov table with probability-1 transitions, or enriched pseudo-moves) |

## 5. Observation changes

Each is required by observation-space.md §1, because a human sees it. Under
the 2026-09-14 ruling, each is added when its data source lands, and bumps
`LAYOUT_VERSION`.

| change | why a human sees it | size |
|---|---|---|
| a hit count in each enemy's intent | the intent reads "5×4" | +1 per enemy slot, +5 |
| Burn+ as a card type | its card face | the vocabulary goes 270 → 271: every card-indexed observation block gets one more entry, and the action space +30 (25 combat, 5 card selection) |
| three enemy kinds | the boss itself | the enemy-kind one-hot goes 23 → 26, +15 |
| Mode Shift (its amount: HP left before the shift) and Sharp Hide (its amount) as enemy powers | their icons and numbers | the enemy status block +2 per slot, +10 |
| run block 16: the boss, one-hot of 3 | the boss icon on the map | +3 |

## 6. Build order

Each step ends somewhere testable:

1. **The run's boss, and Slime Boss.** The boss chosen at run start, the boss
   floor, winning on the kill, `is_boss`, Pantograph, observation block 16, and
   the Slime Boss fight. It reuses the split.
2. **Hexaghost:** multi-hit moves (with the intent's hit count), Divider's
   damage set at runtime, and Burn+ with Inferno's upgrade.
3. **The Guardian:** the Mode Shift counter and threshold, and Sharp Hide.

## 7. Questions for Rob

**B1. How the boss is chosen.**

- **(a) Uniformly from the three**, StS's shuffle once all have been seen,
  drawn at run start on a new named stream (appended to `RngStream`).
  Recommended. A research env has no save profile. The fully unlocked shuffle
  is the general case, and it gives a policy all three bosses.
- **(b) The new-profile order**, the Guardian first. That would give every run
  the same boss.

**B2. Reaching the boss.**

- **(a) Leaving floor 15's room goes straight into the boss fight.**
  Recommended. There is one node and so no decision, as with the treasure room
  (v2-spec §4). A human can still drink potions at the rest site or in the
  fight, and the three potions drinkable out of combat are drinkable in combat
  too.
- **(b) A map action for the boss node.** This adds an action, outside the
  105-node grid, with no alternative ever legal beside it.

**B3. The run ends at the boss kill**, with no boss reward, relic or Act 2
(v2-spec §1, §9), and the floor-count win is removed. Recommended as stated.

**B4. The observation changes in §5.** Recommended as listed, each bumping
`LAYOUT_VERSION` in the step that lands it (1 → 2 → 3 → 4). Burn+ is the
costly one: one card type widens every card-indexed block.

**B5. The build order in §6.** Recommended as listed, each step its own design
check and commit.

## 8. As built: step 1 (2026-11-28)

**What landed:**

- **The boss.** `BossId` and `RunState::boss`, drawn uniformly at `start()` on
  a new `RngStream::Boss` (B1).
- **The boss floor.** `RunState::enter_boss_room` runs when the last floor's
  room is left (B2). It enters floor 16 and fires the room-entry relics (Maw
  Bank) with `RoomType::None`, because the boss floor is not on the map. Then
  it starts the boss fight as `RewardSource::Boss`.
- **The ending.** `end_combat` wins the run when that fight is won, with no
  reward (B3).
- **The fight.** `CombatSetup::boss` sets `is_boss` and builds the encounter.
  Smoke Bomb's mask reads `is_boss`, and Slaver's Collar now reads it too.
- **Pantograph** heals 25 at the boss fight's start. That makes 139 of 140
  relics, by the pinned command.
- **The Slime Boss:** `make_slime_boss`, with `EnemyKind::SlimeBoss` and the
  moves Goop Spray, Preparing and Slam, as §2.1 describes.
- **The observation:** block 16, the boss, at `RunObs::kBossIndex`, and one
  more enemy kind. That takes `CombatEnv` to 4,396 and the run observation to
  6,769, with `LAYOUT_VERSION` 2 and the layout digest re-pinned.

**A latent bug fixed: a split child's threshold.** `EnemySplit` gave each child
the parent's HP as current and max, but kept the child's split threshold, which
had been computed from the HP it rolled when built.

- That never mattered while the only splitters were Large slimes, whose
  Medium children do not split.
- The Slime Boss's children are Large slimes, and they split again. StS's
  constructor sets the HP (`setHp`) and `damage()` compares against
  `maxHealth / 2`, so a boss splitting at 61 gives slimes that split at 30.
- The split now recomputes the threshold.

**While steps 2 and 3 are outstanding.** `boss_is_built` is true only for the
Slime Boss. A run that draws Hexaghost or the Guardian still ends on leaving
floor 15, as every run did before bosses. The draw is already final, so those
steps only add their fights. This was not in B1–B5; Rob agreed it
(2026-11-28). `RunBoss.ABossNotBuiltYetEndsTheRunOnTheLastFloor` pins it until step 3
removes it. (Removed in step 3, §10.)

**Tests that depended on the boss draw, fixed.** These ended a run on the last
floor and expected a win: `WalkingSkeleton.*`, the path walk, and two RunEnv
tests. They passed only because their seeds did not draw the Slime Boss on
this platform. Which boss a seed draws comes from
`std::uniform_int_distribution`, which differs between standard libraries
(CLAUDE.md, rule 3). Each now sets its boss and fights it.

**Tests:** 17 in `tests/test_bosses.cc`. C++ 1806/1806, pytest 220/220.

**Mutation check:** 16 mutations, all caught (scratchpad `sts22/mut8a.py`,
session 68fe42ba).

## 9. As built: step 2, Hexaghost (2026-11-29)

**What landed:**

- **Multi-hit moves.** `Move::hits` makes `translate_enemy_move` queue one
  `DealDamage` per hit, each computed when it executes. So Strength and Weak,
  the player's Vulnerable (rounded down per hit) and block apply to every hit,
  as StS's separate `DamageAction`s do. A player revived mid-attack (Lizard
  Tail) takes the rest of the hits.
- **Divider.** `Move::sets_divider_damage` (Activate) sets the enemy's own
  Divider damage to `HP / 12 + 1` when Activate is translated. Activate has no
  other effect, so that is the moment it resolves.
- **Inferno.** `Move::upgrades_burns`, queued after its hits as the new
  `ActionKind::UpgradeBurns`. It turns the Burns in the draw and discard piles
  into Burn+, adds 3 Burn+ to the discard pile, and rewrites the actor's Sears
  to add Burn+.
- **Burn+:** `CardId::BurnPlus`, 4 damage at the end of the turn. It is not
  in `CARD_UPGRADES`, so only Inferno makes one.
- **`make_hexaghost`:** 250 HP, its 7-move loop as enriched states (`Sear1–3`,
  `HexTackle1–2`).
- **The observation:**
  - each enemy intent's hit count (scale 10);
  - Inferno shown as a debuff;
  - one more enemy kind;
  - the 271st card type.

  `CombatEnv` is now 4,420 floats, the run observation 6,796 and the action
  space 8,691, with `LAYOUT_VERSION` 3.

**Tests:** 12 in `tests/test_bosses.cc` (`Hexaghost.*`). The move loop,
Divider's damage and its 6 hits, per-hit Strength and Vulnerable, Sear's
Burn, Inflame, Inferno's upgrade, Burn+'s 4, the revived player, the intent's
hit count, and the run's boss. C++ 1818/1818, pytest 220/220.

**Mutation check:** 15 mutations, all caught (scratchpad `sts22/mut8b.py`,
session 68fe42ba). Only `InflameGivesTwelveBlockAndTwoStrength`, added when
the mutations were planned, catches Inflame's Strength.

## 10. As built: step 3, the Guardian (2026-11-29)

**What landed:**

- **`make_the_guardian`:** 240 HP, the offensive loop (Charging Up, Fierce
  Bash, Vent Steam, Whirlwind) and the defensive one (Close Up, Roll Attack,
  Twin Slam, then Whirlwind).
- **Mode Shift as `TheGuardian.java` has it.** Four fields on `Enemy`:
  - the threshold (`dmgThreshold`);
  - the running count (`dmgTaken`);
  - open or closed (`isOpen`);
  - whether the switch is queued (`closeUpTriggered`).

  The `ModeShift` power is what the player sees, and it can disagree with the
  count.
  - HP lost while open adds to the count, and takes the same off the power.
    Blocked damage loses no HP and does not count.
  - At the threshold, `GuardianDefensiveMode` is queued at the back, so the
    rest of the card lands first. It removes the power, gives 20 block, raises
    the threshold by 10, closes, and sets the intent to Close Up. During the
    Guardian's own turn that overrides the move already rolled, which the turn
    loop's interrupt check keeps.
  - Twin Slam opens it before its hits (`GuardianOffensiveMode`). The re-arm
    is queued behind the hits and the Sharp Hide removal
    (`GuardianRearmModeShift`): the power at the threshold, the count reset,
    and the block it had lost. So HP lost to a retaliation during Twin Slam is
    counted, then discarded by the reset, as in StS.
- **Sharp Hide:** after an Attack card's own actions, once per card, as
  THORNS damage. Block takes it and Flame Barrier does not answer it.
  - A Guardian that the card has just killed still deals it. Step 3 skipped
    that case, which turned a loss into a win at 3 HP. Fixed under #74
    (post-win-queue.md §4 D1).
- **Both powers in the observation.**
  - They are enemy powers 8 and 9.
  - The player block carries them too, as zeros, because it carries every
    power by the Power enum's layout contract.
  - Mode Shift's scale is 50.
- **The interim ending is gone.** `boss_is_built` and
  `RunBoss.ABossNotBuiltYetEndsTheRunOnTheLastFloor` are removed. Leaving
  floor 15 always enters the boss fight (`RunBoss.EveryBossIsFoughtAfterTheLastFloor`).
- Sizes: `CombatEnv` is 4,437 floats and the run observation 6,813. The
  action space is unchanged at 8,691. `LAYOUT_VERSION` is 4.

**Found on the way (#73, its own commit):** Flame Barrier and Thorns
retaliated at the back of the queue, after every remaining hit. StS uses
`addToTop`, and drops a dying attacker's damage. Hexaghost made this
observable; ordering-notes.md §26 has the details.

**Tests:**

- 17 in `tests/test_bosses.cc` for the Guardian (`TheGuardian.*` and the run
  test);
- 2 for #73 (`Retaliation.*`).

C++ 1836/1836, pytest 220/220.

**Mutation check:** 28 mutations, all caught (scratchpad `sts22/mut8c.py`,
session 68fe42ba). Two needed the tests changed:
- A Sharp Hide that fired on Skills was missed: the test's Defend absorbed the
  3 thorns, so HP never moved. The test now checks the block too.
- Counting while closed broke 56 unrelated tests. `guardian_open` was also
  what kept every other enemy out of the count, so a not-the-Guardian check now
  does that job, and the open check is caught by its own test only.

**Run length:** re-measured in run-env.md §5.2. No truncations in 1,200 runs;
the longest won run is 255 steps.

