# Treasure room: leaving a chest closed (#55)

Status: **agreed (Rob, 2026-11-28: C1, C2 and G1 as recommended).** #55 is
built from §4; #70 from §6, in its own commit.

Task #55 records the gap (Rob, D3, 2026-10-18, `curse-effects.md` §6.4): with
Cursed Key held, a human can leave a non-boss chest closed and so avoid its
curse, and the engine opens every chest. The decision was deferred until Neow
made Cursed Key obtainable, which #64 did (Neow's slot 3 draws a boss relic).

## 1. Sources

Decompiled StS (`aeubanks/sts`):

- `rooms/TreasureRoom.java`: the constructor, `onPlayerEntry`.
- `rooms/AbstractRoom.java`: `update`, the `COMPLETE` branch.
- `dungeons/AbstractDungeon.java`: `getRandomChest`.
- `rewards/chests/AbstractChest.java`: `randomizeReward`, `open`, `update`.
- `rewards/chests/SmallChest.java`, `MediumChest.java`, `LargeChest.java`.
- `relics/CursedKey.java`, `relics/Matryoshka.java`, `relics/NlothsMask.java`.

wiki.gg: [Cursed Key](https://slaythespire.wiki.gg/wiki/Cursed_Key) and
[Chest](https://slaythespire.wiki.gg/wiki/Chest).

## 2. What StS does

### 2.1 The room is complete on arrival

`TreasureRoom`'s constructor sets `phase = RoomPhase.COMPLETE`. In
`AbstractRoom.update`, a `COMPLETE` room with no event shows the proceed button
once its reward pop-out timer runs out. Nothing in that path checks whether the
chest is open, so the player can walk to the map with the chest closed.

The wiki says the same about Cursed Key: *"If the player skips the Chest without
opening it, they will avoid gaining a Curse."* And: *"If the player opens the
Chest but does not collect any of its contents, they will still gain the
Curse."*

### 2.2 The chest is rolled on entry, and its size is visible

`onPlayerEntry` calls `getRandomChest`, which draws `treasureRng.random(0, 99)`
for the size. Each chest's constructor then calls `randomizeReward`, which draws
one more `treasureRng.random(0, 99)` to set both `goldReward` and the relic
tier.

Each size has its own sprite: `S_CHEST`, `M_CHEST` and `L_CHEST`. A player
standing in front of a closed chest therefore knows its size. The tier and the
gold stay hidden until it opens.

### 2.3 What opening does, in order

`AbstractChest.open(false)`:

1. `onChestOpen` on every held relic. Cursed Key obtains
   `returnRandomCurse()`. Matryoshka, while charged, adds one more relic (75%
   common, 25% uncommon, on `relicRng`).
2. If `goldReward`, gold of
   `Math.round(treasureRng.random(GOLD_AMT * 0.9f, GOLD_AMT * 1.1f))`. See §6:
   the engine pays `GOLD_AMT` exactly.
3. The chest's relic, of the tier rolled on entry.
4. The Sapphire Key, only when `Settings.isFinalActAvailable`. That needs acts
   2–4, so it is out of scope (v2-spec §1).
5. `onChestOpenAfter` on every held relic. N'loth's Hungry Face, while charged,
   removes the first relic from the rewards.
6. The reward screen.

### 2.4 Which relics react to an opening

A code search for `onChestOpen` finds `CursedKey`, `Matryoshka` and
`NlothsMask`, plus `AbstractRelic` (the empty default), `AbstractChest` and
`BossChest` (the callers). Code search is not exhaustive, so this list is
evidence, not proof. Each of the three relics was read.

## 3. The engine today

- `enter_room`'s `Treasure` case sets `Phase::Treasure`, calls `open_chest`,
  then `leave_room`, all in one call. This is v2-spec §4's pass-through ruling
  (Rob, 2026-08-13), which reads: *"An Act 1 treasure chest grants exactly one
  relic and the player has no choice."* A `?` that rolls Treasure takes the
  same case.
- `open_chest` draws the size and then the tier-and-gold roll from
  `make_stream(run_seed, RngStream::Relic, floor)`. It then applies Cursed Key
  (the curse on the floor's card stream, ruling D2), the gold, Matryoshka, the
  chest's relic and N'loth's Hungry Face, in StS's order.
- Chest relics are granted without a choice (v2-spec §6.4).

## 4. Proposed design

### 4.1 When the decision exists (C1)

Recommended: only while Cursed Key is held. Otherwise the room stays the
pass-through it is today. The argument is in C1.

### 4.2 The actions (C2)

- **Open:** a new one-action block, `OpenChest`, appended after
  `NeowBlessing`. `kTotalActions` goes from 8,632 to 8,633, and no existing
  index moves. `TakeMaxHp` (Singing Bowl) is the precedent for a one-action
  block.
- **Leave it closed:** the existing Decline action, whose §6 row already reads
  "decline / skip / leave".

### 4.3 State and flow

- `RunState` gains `std::optional<ChestSize> closed_chest`. Entering a
  treasure room with Cursed Key held sets it and leaves the run in
  `Phase::Treasure`. The map stays shut, because `available_paths` and
  `choose_path` already require `Phase::Map` (#64).
- `bool open_treasure_chest()` clears `closed_chest`, calls `open_chest`, then
  `leave_room`. If the chest's relic is a Bottled relic, its deck choice still
  holds the exit, as it does today.
- `bool leave_chest_closed()` clears `closed_chest` and calls `leave_room`.
  Nothing is drawn or granted.
- Both return false and change nothing unless `phase == Phase::Treasure` and a
  chest is closed.
- `open_chest()` stays as the effect itself. Its 16 call sites in the tests are
  unchanged.
- A `?` that rolls Treasure goes through the same case, so it gets the same
  decision. (The wiki's Cursed Key page records a patch that made the relic
  pulse in those rooms too.)

### 4.4 RNG

On entry, the size is read from the first draw of the floor's Relic stream.
That is the same draw `open_chest` makes, so:

- opening yields exactly the chest that was shown;
- a run without Cursed Key draws exactly what it draws today, so no seed
  changes;
- leaving the chest closed draws nothing. No curse is added, no relic is
  popped from the pools, and Matryoshka and N'loth's Hungry Face keep their
  charges.

### 4.5 Observation

By observation-space.md §1, the size is observed, because a human sees it.
This adds block 21, "closed chest": 3 floats, a one-hot of the size, zero
unless a chest is waiting. The total goes from 4,138 to 4,141. Like block 20,
it is recorded for #9 and not built.

The phase one-hot already shows `treasure`, and with this design the run only
waits in that phase while a chest is closed.

### 4.6 Documents changed

- **v2-spec:**
  - §4: the phase table's `treasure` exit becomes "chest opened, or left
    closed". The 2026-08-13 ruling is amended to "a pass-through unless Cursed
    Key is held".
  - §5.2: block 21.
  - §6: the `OpenChest` row and the new total.
  - §9: the Cursed Key auto-resolve row leaves the table, with a note, as
    Gambling Chip's did.
  - §15: a corrections row.
- **curse-effects.md** §6.4 D3: marked built.
- **`Phase::Treasure`'s comment** in `run_state.h`.

## 5. Questions for Rob

**C1. When is "leave it closed" offered?**

- **(a) Only while Cursed Key is held.** Recommended.
- **(b) At every chest.**

The case for (a) is that, without Cursed Key, I found no way for a closed chest
to leave the player better off. Opening does four things in this engine:

- **Gold:** never harmful. Ectoplasm refuses it rather than costing anything.
- **The chest's relic:** granted under §6.4's no-choice ruling, so opening
  gives the player a relic and leaving the chest closed gives none.
- **Matryoshka:** spends a charge on an extra relic now. Left closed, the
  charge waits for a later chest and pays out there instead.
- **N'loth's Hungry Face:** spends its charge emptying this chest. Left closed,
  the charge empties the next chest instead, and this chest's gold is lost.

So without Cursed Key, "leave it closed" never yields more. Offering it at
every chest would add a decision point to each chest in a run, and its only
outcome would be letting the agent forfeit a relic.

(b) is closer to the screen and costs no extra actions, since the same two
actions serve. It is the safe choice if the argument above has a hole, for
example a relic hook that §2.4's code search missed.

**C2. The open action.**

- **(a) A new one-action `OpenChest` block.** Recommended.
- **(b) A new event option id in the `EventOption` block.**

(b) saves a block, but event option ids describe the live event to the
observation (§6.3), and a chest is not an event.

**G1. Chest gold (§6).** Fix it as proposed there, in its own commit after
#55's?

## 6. Related finding: chest gold is a range (task #70)

The engine pays each size's `GOLD_AMT` exactly: 25, 50 or 75
(`kChestGoldAmounts`, `chest_gold_for_roll`). StS pays
`Math.round(treasureRng.random(GOLD_AMT * 0.9f, GOLD_AMT * 1.1f))`
(`AbstractChest.open`). `Random.random(float, float)` is
`start + nextFloat() * (end - start)`, so the amount lies in
[22.5, 27.5), [45, 55) and [67.5, 82.5), which rounds to:

- small: 23–27;
- medium: 45–55;
- large: 68–82.

wiki.gg's Chest page lists the same three ranges.

v2-spec §4.0.1's table gives the fixed amounts, and corrections row 23 calls
the chest wiki-confirmed. The gold chances and the shared roll were confirmed;
the amounts were not.

Proposed fix:

- A pure function from a size and a unit draw in [0, 1) to the amount, using
  the shop's `gdx_round`. Its tests pin the endpoints of each range without
  any random draw.
- The draw is taken only when the chest pays gold, as StS does.
- It is taken on the chest's own stream, right after the tier roll and before
  Matryoshka's. That way, holding Matryoshka still cannot change anything the
  chest rolls, which is the property `open_chest`'s comment states.
- The changes are kept separate from #55, which does not touch the gold.

### 6.1 As built (#70, 2026-11-28)

The exact distribution, counted over all 2^24 values of `nextFloat` in Java's
float arithmetic (scratchpad `g70/enum.cc`, session 68fe42ba):

| chest | amounts paid |
|---|---|
| small | 23–27, plus 28 on 4 of the 2^24 values |
| medium | 45–55; 45 and 55 each half as often as 46–54 |
| large | 68–82, plus 83 on 4 of the 2^24 values |

The ranges are wiki.gg's. The two less obvious details come from the same
formula:

- **Medium's endpoints:** 45 covers [45, 45.5) and 55 covers [54.5, 55). Each
  is half a rounding step, so each is half as likely as the amounts between.
- **The extra 28 and 83:** at the last few `nextFloat` values,
  `start + nextFloat * span` rounds up to exactly 27.5 or 82.5 in float, and
  `Math.round` takes that up.

What was built:

- `chest_pays_gold` (a bool) replaces `chest_gold_for_roll`, and
  `chest_gold_amount(size, unit)` is the amount.
- `chest_gold_amount` computes the formula one step at a time, so clang cannot
  fuse the multiply and the add, which Java never does.
- `open_chest` draws the unit with `uniform_real_distribution<float>` only when
  the chest pays gold, between the tier roll and Matryoshka's.

Tests:

- `GoldIsTheSizesAmountGiveOrTakeTenPercent`: over a grid of unit draws, every
  amount in each range occurs and nothing else does.
- `GoldFollowsRoundedStartPlusUnitTimesSpan`: the bottom, middle and top of
  each range, and medium's half-width endpoint steps.
- `MatryoshkaDoesNotChangeWhatTheChestItselfRolls` (existing): holding a
  charged Matryoshka never changes the gold paid. It caught the mutation that
  drew the amount after Matryoshka's roll.
- `TheGoldAmountIsDrawnOnlyWhenGoldIsPaid`: Matryoshka's tier, replayed from
  the stream, shows whether the gold draw was taken.
- `TreasureRoom.TheChestThatOpensIsTheOneShown` now checks the gold against
  the shown size's range. The three ranges, read from `chest_gold_amount` at 0
  and 1, are 23–28, 45–55 and 68–83, and none overlaps another.

## 7. Tests (planned)

None of these depend on which chest or relic a draw produced. Each either
constructs its state or compares against a replay.

- **Entering with Cursed Key held:** the phase is `Treasure`, the map offers no
  path, and `closed_chest` equals the size the floor's Relic stream rolls. The
  test replays that stream with `make_stream`, so both sides use the same
  library.
- **Leaving it closed:** no curse, no gold change, no new relic, and the relic
  pools unchanged. Matryoshka's and N'loth's Hungry Face's counters are
  unchanged. The phase is `Map`.
- **Opening:** the deck, gold and relics equal `open_chest` run on a copy, and
  the room then exits.
- **Without Cursed Key:** the room is still a pass-through. This is covered by
  the existing walk tests.
- **A `?` forced to Treasure by Tiny Chest:** the counter is set one short, so
  the decision appears without a random draw deciding the room.
- **Refusals:** both methods refuse on the map, at Neow, after the chest is
  opened or left, and on a second call.
- **Layout:** `kTotalActions` is 8,633, the last block is `OpenChest`, and
  Decline keeps its index.
- **Mutation check:** each of the above is broken on purpose to confirm a test
  notices.

## 8. As built (#55, 2026-11-28)

As §4 describes, with two changes made while building it:

- **Fewer guards on the two answers.** `open_treasure_chest` and
  `leave_chest_closed` check only `closed_chest` and an open deck choice. §4.3
  also named the phase, but `closed_chest` implies `Phase::Treasure` and a run
  still in progress: only entering a treasure room sets it, both answers clear
  it, and the map is shut in between. A mutation that deleted either extra
  check could not be caught, so they were left out.
- **One size draw for both paths.** `roll_chest_size` is the size draw, shared
  by `open_chest` and `floor_chest_size`, so the chest shown and the chest
  opened cannot come from different draws.

Files:

- `src/run_state.{h,cc}`: `closed_chest`, `floor_chest_size`,
  `open_treasure_chest`, `leave_chest_closed`, and the Treasure case of
  `enter_room`.
- `src/turn_loop.{h,cc}`: `kOpenChestAction`, `ActionBlock::OpenChest`,
  `kTotalActions` 8,633, and the refusals in both of `apply_action`'s
  switches.
- `bindings/_core.cc`: `ActionBlock.OpenChest`, plus `OPEN_CHEST_ACTION` and
  `NEOW_BLESSING_BLOCK` (#64 had not published the latter).

Tests:

- `tests/test_treasure_room.cc`: 9 tests, the §7 list.
- `ChoiceEncoding.RunLayerBlocksAreRejectedDuringAChoice`: new. It covers the
  open-choice switch, which no test reached before.
- `RunLayerBlocksAreRejectedInCombat` now lists `NeowBlessing` and
  `OpenChest`.
- The layout tests (C++ and Python) are updated.

Mutation check: 19 mutations, all caught (scratchpad `sts22/mut55.py`, session
68fe42ba). The weakest catch is M5, where the opened chest is drawn from
another floor's stream than the chest shown. Only
`TheChestThatOpensIsTheOneShown` catches it. That test is an invariant over 40
seeds, so it holds for every draw, but which seeds expose the mutation depends
on the platform.
