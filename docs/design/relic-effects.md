# Relic and potion effects — trigger taxonomy

**Status: AGREED (Rob, 2026-09-12).** The taxonomy and the expression model are
settled; implementation follows the batching in §5.

This is task A of the §11 step 7 remainder: classify all 140 relics by *where
they fire*, so the hook architecture is designed against the real distribution
rather than a guess.

**Decisions taken:**

- **§4.1 — expression model: Option B**, a `switch (id)` at each trigger site.
  Not the declarative `CardData`-style table proposed first: costing it against
  the real `initRelics` showed only ~8–10 of 46 combat-start relics fit a
  uniform "gain N of X" row, so a declarative table would have been a dispatch
  table with 80% of its entries deferring to an escape hatch. The deciding
  argument is parity review — *"at combat start, in what order, does what
  happen?"* is the question we ask repeatedly, and B is the only shape that
  answers it by reading one function top to bottom.
- **§4.2 — relic ORDER: half of it is now settled by implementation.** The
  *engine* ordering question turned concrete in batch 4 and is answered in §6.7:
  relics fire **sequentially**, not batched, wherever one can read what another
  just changed. What remains deferred is only whether the OBSERVATION exposes
  acquisition order, below.
- **§4.2 — relic order in the observation: deferred, not blocking.** The engine
  fires in acquisition order for parity regardless of what the observation
  shows, so the order of the `relics` vector matters either way and no batch
  below depends on the answer. The v2 observation is not built, so adding a channel
  later costs nothing that §5.4's published constants do not already cover.
  Revisit if an implemented relic turns out genuinely order-sensitive.

---

## 1. What this document settles, and what it does not

**Settles:** which trigger point each of the 140 relics hangs off, and therefore
what set of trigger points the engine needs.

**Does not settle:** the exact effect of any individual relic — the numbers.
Those are cross-checked against the wiki *per implementation batch*, immediately
before they enter code, for the reason §15 correction #11 exists: a display
string read as a spec (`"Take 30% Hp damage."` against a real `floor(hp/10)*3`)
is the failure mode that matters, and it is caught by checking a number, not by
checking a category.

Classifying first and verifying numbers per batch also keeps each wiki check
adjacent to the code it validates, rather than 173 checks in one pass whose
results have gone stale by the time they are used.

---

## 2. Sourcing: what `sts_lightspeed` could and could not tell us

The taxonomy below was derived by mapping every `R::` / `RelicId::` reference in
`sts_lightspeed` to its enclosing function — the enclosing function *is* the
trigger point, so this reads its taxonomy directly rather than inferring one.

**This worked well and is the bulk of the classification below.** Two cautions
came out of doing it, both worth recording.

### 2.1 A narrow search reports zero, not "narrow"

Searching only `BattleContext.cpp` and `GameContext.cpp` — the two obvious files
— left **31** relics with no trigger site. That list included The Boot and
Centennial Puzzle, both plainly live combat relics, which is what made the result
obviously wrong rather than quietly wrong.

Widening to every `.cpp` brought it to 16; most of the missing hooks were in
`Player.cpp`. Nothing about the first result announced that it was partial.

### 2.2 `sts_lightspeed` does not implement every relic — and the gaps are structural

Of the remaining 16, **seven appear nowhere in the reference at all**:

| relic | real effect | consequence for the taxonomy |
|---|---|---|
| **The Boot** | unblocked attack damage ≤ 4 → raise to 5 | needs an **outgoing damage modifier** hook |
| **Gremlin Horn** | on enemy death: +1 energy, draw 1 | needs an **on-enemy-death** hook |
| **Hand Drill** | on breaking enemy Block: 2 Vulnerable | needs an **on-block-broken** hook |
| Toy Ornithopter | on drinking a potion: heal 5 | existing potion hook |
| Orrery | shop: choose 5 cards to add | run layer |
| Dolly's Mirror | shop: duplicate a card | run layer |
| Frozen Eye | see draw pile order | observation only |

The first three matter beyond their own row: **three trigger categories exist in
the real game that `sts_lightspeed`'s taxonomy has no site for.** A taxonomy
derived purely from its trigger sites would not contain them, and those seven
relics would have been silently classified "no effect" — a dead-index bug of
exactly the kind §5.1 rule 5 exists to prevent, arrived at by trusting a
reimplementation as an oracle.

The remaining nine of the 16 are present but only behind spawn gating
(`relicCanSpawn`), which is not an effect: Singing Bowl, Darkstone Periapt, Old
Coin, Shovel, Wing Boots, Peace Pipe, plus Ginger / Turnip / Champion Belt, which
live in headers as query modifiers rather than event hooks (§3.3).

**Standing rule this confirms:** `sts_lightspeed` is evidence of how a mechanic
*can* be structured, never evidence that a mechanic does not exist. Absence
there means only that that codebase does not implement it.

---

## 3. The taxonomy

Three kinds of hook, taken from how the relics group rather than from a
structure chosen in advance.

### 3.1 Event triggers — combat

Fire at a moment. Push `Action`s onto the queue like everything else; no relic
mutates state directly (`effects-architecture.md`).

| # | trigger | n | relics |
|---|---|---|---|
| 0 | **CombatStartPreDraw** | 1 | Toolbox — resolves BEFORE the opening hand is dealt, and can PAUSE the fight there (§6.9) |
| 1 | **CombatStart** | 45 | Akabeko, Anchor, AncientTeaSet, BagOfMarbles, BagOfPreparation, BloodVial, Brimstone, BronzeScales, BustedCrown, ClockworkSouvenir, CoffeeDripper, CursedKey, DuVuDoll, Ectoplasm, FossilizedHelix, FusionHammer, GamblingChip, Girya, GremlinVisage, HappyFlower, IncenseBurner, InkBottle, Lantern, LizardTail, MarkOfPain, MercuryHourglass, NeowsLament, Nunchaku, OddlySmoothStone, Omamori, Pantograph, PenNib, PhilosophersStone, PreservedInsect, RedSkull, RunicDome, SlaversCollar, SlingOfCourage, SneckoEye, Sozu, Sundial, ThreadAndNeedle, Vajra, VelvetChoker, WarpedTongs |
| 2 | **TurnStart** | 8 | ArtOfWar, Brimstone, CaptainsWheel, HappyFlower, HornCleat, IncenseBurner, MercuryHourglass, OrangePellets |
| 3 | **EnergyRecharge** (within turn start) | 5 | Akabeko, IceCream, InkBottle, LetterOpener, Nunchaku |
| 4 | **TurnEnd** | 2 | Orichalcum, StoneCalendar |
| 5 | **CombatEnd** | 10 | BurningBlood, HappyFlower, IncenseBurner, InkBottle, LizardTail, MeatOnTheBone, NeowsLament, Nunchaku, PenNib, Sundial |
| 6 | **PlayAttack** | 7 | InkBottle, Kunai, Nunchaku, OrangePellets, OrnamentalFan, PenNib, Shuriken |
| 7 | **PlaySkill** | 4 | InkBottle, LetterOpener, MummifiedHand, OrangePellets |
| 8 | **PlayPower** | 4 | BirdFacedUrn, InkBottle, MummifiedHand, OrangePellets |
| 9 | **PlayStatusOrCurse** | 3 | BlueCandle, InkBottle, MedicalKit |
| 10 | **AfterAnyCard** | 1 | StrangeSpoon |
| 11 | **Exhaust** | 2 | CharonsAshes, DeadBranch |
| 12 | **Shuffle** | 2 | Sundial, TheAbacus |
| 13 | **HpLost** | 4 | CentennialPuzzle, RedSkull, RunicCube, SelfFormingClay |
| 14 | **Damaged** | 1 | TungstenRod |
| 15 | **PlayerDeath** | 2 | LizardTail, SacredBark |
| 16 | **DrinkPotion** | 2 | SacredBark, **ToyOrnithopter** |
| 17 | **ObtainPotion** | 1 | Sozu |
| 18 | **AfterMonsterTurns** | 1 | Calipers |
| 19 | **DiscardAtEndOfTurn** | 1 | RunicPyramid |
| 20 | **EnemyDeath** ⚠️ | 1 | **GremlinHorn** — no site in the reference |
| 21 | **BlockBroken** ⚠️ | 1 | **HandDrill** — no site in the reference |

**Lizard Tail's three rows are not its behaviour** (corrected 2026-10-17). The
decompiled class has only `onTrigger` and `setCounter`: nothing at combat start
or end. Row 15 is not a hook either. StS's `AbstractPlayer.damage` checks Fairy
in a Bottle and then Lizard Tail by name, and the engine does the same
(`potion-effects.md` §5.4). Sacred Bark is in row 15 only because it doubles
the Fairy's heal.

Note **CombatStart is 46 of 140** — a third of the vocabulary on one trigger.
That is the single largest implementation batch and also the one whose internal
ordering is most likely to matter (§4.2).

### 3.2 Event triggers — run layer

No combat hook at all; these fire between fights.

| trigger | n | relics |
|---|---|---|
| **Pickup** (`obtainRelic`) | 21 | Astrolabe, BottledFlame, BottledLightning, BottledTornado, BurningBlood, CallingBell, Cauldron, EmptyCage, LeesWaffle, Mango, MawBank, NeowsLament, Omamori, PandorasBox, Pear, PotionBelt, PrismaticShard, Strawberry, TinyHouse, WarPaint, Whetstone |
| **ObtainCard** | 5 | CeramicFish, FrozenEgg, MoltenEgg, Omamori, ToxicEgg — the Eggs also fire on the PREVIEW path (reward and shop generation) and on pickup; §6.19 |
| **EnterRoom** | 3 | EternalFeather, MawBank, SsserpentHead |
| **CardReward generation** | 3 | BustedCrown, PrismaticShard, QuestionCard |
| **CombatReward generation** | 3 | BlackStar, GoldenIdol, PrayerWheel |
| **PotionReward generation** | 1 | WhiteBeastStatue *(already implemented)* |
| **Chest** | 3 | CursedKey, Matryoshka, NlothsHungryFace |
| **Campfire options** | 3 | DreamCatcher, Girya, RegalPillow |
| **Shop pricing** | 3 | MembershipCard, SmilingMask, TheCourier |
| **Gold change** | 2 | Ectoplasm, MawBank |
| **Event options** | 4 | BloodVial, GoldenIdol, OddMushroom, WarpedTongs |
| **Face Trader** | 5 | CultistHeadpiece, FaceOfCleric, GremlinVisage, NlothsHungryFace, SsserpentHead |
| **Map / room resolution** | 2 | JuzuBracelet, TinyChest — ✅ wired in `resolve_unknown_room` (§6.18). An earlier revision of this table claimed they were implemented before they were. |
| **AfterBattle** | 1 | FaceOfCleric |
| **Neow** | 1 | NeowsLament |

### 3.3 Query modifiers — not triggers at all

These have no event. They change a value that is *computed*, and the natural home
is `query.cc` alongside `DamageRule` — this is exactly the pattern `CardData`
already uses, where "the card only says which rule applies."

| relic | modifies |
|---|---|
| Ginger | cannot gain Weak |
| Turnip | cannot gain Frail |
| The Boot ⚠️ | outgoing unblocked attack damage floor |
| PaperPhrog, StrikeDummy | damage calculation |
| ~~ChampionBelt~~ | ⚠️ **miscategorised here** — it is a TRIGGER, not a query modifier. `ApplyPowerAction` calls the relic's `onTrigger` to apply a *separate* Weak; nothing computes a modified value. Wired in §6.17. |
| BlueCandle, MedicalKit | card playability / cost |
| Calipers | block retention |
| RunicPyramid | end-of-turn discard |
| VelvetChoker | cards playable per turn |
| FrozenEye ⚠️ | draw pile visibility — **observation only** |
| SlaversCollar, BustedCrown, CoffeeDripper, FusionHammer, Ectoplasm, PhilosophersStone, MarkOfPain, RunicDome, Sozu, CursedKey | energy / passive combat parameters |

Several appear in §3.1 too: a relic can both fire at combat start (to set up) and
carry a standing modifier. Ink Bottle appears in six trigger rows because it
counts every card played.

---

## 4. Two decisions needed

### 4.1 How is per-relic behaviour expressed?

**Option A — declarative table, like `CardData`.** A `RelicData` row per relic
with trigger + parameters. Fits the ~half that are "at trigger T, apply N of X"
(Vajra: +1 Strength at CombatStart; Anchor: +10 Block). Needs an escape hatch
for the rest, exactly as `DamageRule` is one for cards.

**Option B — a `switch (id)` at each trigger site.** Ordering within a trigger is
explicit and reviewable in one place, which is the parity-critical property. 140
relics spread across ~21 switches, though most relics have one trigger.

**Recommendation: A with B as the escape hatch** — the idiom already used for
cards. Declarative
rows for the regular shapes, a named-rule enum for the irregular ones, dispatched
at trigger sites. It keeps `CombatState::clone()` a plain copy, since the table
is static and only `HeldRelic{id, counter}` is per-state.

### 4.2 Does relic *order* need to be observable?

In StS, when several relics fire on one trigger, they fire in **acquisition
order**. With 46 relics on CombatStart, that ordering changes results rather
than being a formality.

But §5.2 block 8 specifies relics-held as a **multi-hot**, which discards order.
Under §1 — *the observation should match what a human player can see* — a human
sees their relic bar in acquisition order, so this may be a parity gap in the
observation, in the same category as any engine parity bug.

Options: keep the multi-hot and accept it; or carry an order channel (140 floats
of normalised position, or a fixed-length ordered id list).

**This is cheaper to settle now than after 140 effects are wired to an ordering
the agent cannot see.** It is also independent of 4.1.

---

## 5. Proposed batching

Ordered so the trigger infrastructure is built before the bulk of the relics,
and the largest single group is not first.

| batch | contents | n |
|---|---|---|
| 0 | Trigger infrastructure: sites fire, nothing wired. Includes the three trigger points the reference lacks (EnemyDeath, BlockBroken, outgoing damage modifier). | — |
| 1 | Query modifiers (§3.3) — no event plumbing, validates the declarative path | ~20 |
| 2 | Run-layer triggers (§3.2) — no combat coupling | ~40 |
| 3 | CombatStart (§3.1 row 1) — the largest group, after the pattern is proven | 46 |
| 4 | Turn boundaries + CombatEnd | ~20 |
| 5 | Card-play and damage triggers | ~25 |
| 6 | Potions | 33 |

Each batch cross-checks its own effect numbers against the wiki before coding,
per §1.

---

## 7. Status: 139 of 140 wired

The 1 not wired, enumerated against the `RelicId` enum on 2026-11-28 (not
estimated): Frozen Eye, excluded by design. Pantograph shipped with the first
boss (`bosses.md` §3, task #8). Neow's Lament shipped with Neow
(`neow.md` §2.4, task #64). Orrery and Dolly's Mirror
shipped with §6.31 (task #65). The table below groups them by blocker. Ssserpent Head, Face of Cleric
and N'loth's Hungry Face shipped with events step 1 (`events.md` §10; task
#17), the last two because Face Trader can give them. Spirit Poop and Warped
Tongs shipped with step 2, for Bonfire Spirits and Ominous Forge. Spirit Poop
has no effect in play (StS subtracts one point from the score), so being
obtainable is all of it. Odd Mushroom shipped with step 4, for Hypnotizing
Colored Mushrooms: a Vulnerable player takes 25% more from NORMAL damage, not
50% (`VulnerablePower.atDamageReceive`), on the hit and on the intent shown.

⚠️ **Velvet Choker was counted for 125 while only half wired** (found
2026-10-18, task #51): its +1 energy sat in the energy-relic list, so the
command below counted it, and its 6-card cap did not exist. The cap shipped
with the curse work (`curse-effects.md` §3.3), so the count is now whole again.
Tiny House was counted with a half missing (its card reward) until Neow made
it reachable and the card reward shipped with it (`neow.md` §2.3, task #64).
The Courier was counted the same way (found 2026-11-25, §6.32) until its
restock shipped with §6.33 (task #67). Both were counted, because the command
counts a relic whose id the code references.

Counted from the source, not estimated — a relic counts as wired when its
`RelicId` is referenced from code (not from the pool tables or a comment).
Running the count is what caught the Juzu Bracelet / Tiny Chest error in §3.2.

The command, recorded so successive counts are comparable:

    grep -oh "RelicId::[A-Za-z_]*" src/*.cc src/*.h | sort -u | wc -l

`bindings/` is excluded: it names every `RelicId` to bind the enum, so including
it reports 140 whatever is implemented.

This is written down because the number drifted. §7 read **88**, while the same
command run against that same commit reported **89** — and no `RelicId::` in the
tree appears only on a comment line, so the discrepancy is not comment noise.
One of the two counts used a different rule and neither recorded which, which is
the whole argument for pinning the command here.

The one remaining, Frozen Eye, is excluded by design. The struck rows below
are blockers already cleared:

| blocker | relics waiting | note |
|---|---|---|
| ~~**Missing `Power`s**~~ | ~~Bronze Scales, Akabeko, Incense Burner, Fossilized Helix, Thread and Needle, Pen Nib~~ | ✅ **done.** All six Powers exist: Vigor, PenNibCharge, Intangible, Buffer, Thorns, PlatedArmor. Intangible is the one power that ticks — a named exception to the status model (Rob, 2026-09-12). Regen and Duplication have since joined it, and since 2026-10-10 it ticks at the end of the round rather than the player's turn, so Incense Burner's Intangible protects the enemy phase (`debuff-timing.md`). |
| ~~**No curse acquisition**~~ | ~~Omamori, Darkstone Periapt, Calling Bell, and the unreachable halves of Du-Vu Doll and Cursed Key~~ | ✅ **cleared** (2026-10-18, `curse-effects.md`). All eleven curses' effects work, Blue Candle with them, and `add_card` is the obtain step: Omamori negates first, Darkstone Periapt counts what gets through, Calling Bell and Cursed Key bring curses in (§6 there). Calling Bell and Cursed Key stay unreachable until Neow. One gap is recorded: leaving a chest closed under Cursed Key (`v2-spec.md` §9) |
| ~~**No colorless cards**~~ | ~~Toolbox, half of Prismatic Shard~~ | ✅ **cleared.** All 35 colorless cards are implemented (`colorless-effects.md`) and the shop's 2 colorless slots now stock. **Toolbox** is wired: a 1-of-3 colorless choice that pauses combat setup BEFORE the opening hand (§6.9 — Rob ruled, 2026-09-20). **Prismatic Shard** is now unblocked: §6.8 was ruled (Rob, 2026-09-21) to the Colorless half only, a deliberate divergence recorded in the README. ⚠️ CORRECTED earlier: Orrery, Dolly's Mirror and Cauldron never needed colorless — Cauldron is potions only, and the other two need a shop CHOICE SCREEN over normal card rewards. |
| ~~**Needs a shop choice screen**~~ | ~~Orrery, Dolly's Mirror~~ | ✅ **wired** (Rob, 2026-11-25, §6.31). Orrery: five card rewards over the shop at the shop's odds, on a queue shared with Prayer Wheel. Dolly's Mirror: a Duplicate deck choice over the whole deck. Both had been stocked by the shop and did nothing when bought. Building Orrery found task #66: the floor's card stream restarted on every draw, so Prayer Wheel's second reward mostly repeated the first |
| ~~**Needs potion effects**~~ | ~~Cauldron~~ | ✅ **done** with potion step 6 (2026-10-18, `potion-effects.md` §6.2): five uniform potions onto a potion reward screen, and the hidden card reward StS rolls and removes. Cauldron moved here from the colorless row. ✅ **Toy Ornithopter and Sacred Bark wired** with potion step 1 (2026-10-05): `Hook::PotionDrunk` fires after a potion's effects, and Sacred Bark doubles `potion_potency`. |
| ~~**Reachable, not wired**~~ | ~~Warped Tongs~~ | ✅ **wired** with events step 2 (Rob, 2026-11-07), since Ominous Forge's Rummage gives it. `atTurnStartPostDraw`, every turn: `UpgradeRandomCardAction`, one random card in hand that can be upgraded (not a Status) upgraded for the rest of combat. StS shuffles on `shuffleRng`, so the pick is on the combat stream, and nothing is drawn when no card qualifies. wiki.gg agrees |
| ~~**No events**~~ | ~~Neow's Lament~~, ~~Odd Mushroom~~, ~~Warped Tongs~~, ~~Spirit Poop~~, ~~Ssserpent Head~~ | ✅ **Neow's Lament wired** with Neow (2026-11-27, `neow.md` §2.4): its next three combats start with every enemy at 1 HP. ✅ Odd Mushroom with step 4 (Mushrooms). ✅ Spirit Poop with step 2 (Bonfire Spirits). ✅ **Ssserpent Head wired** with events step 1 (2026-11-05): every `?` node pays 50, whatever it becomes (§6.18's note). Golden Idol, Gremlin Visage and Cultist Headpiece were referenced from code already |
| ~~**Reachable, not wired**~~ | ~~Face of Cleric, N'loth's Hungry Face~~ | ✅ **wired** with events step 1 (Rob, 2026-11-07), since Face Trader gives them. Face of Cleric: `onVictory`, +1 Max HP through `GainMaxHp` on the combat-end hook, so its heal passes Magic Flower and a Smoke Bomb escape counts (`escape()` reaches `endBattle`). N'loth's Hungry Face: counter 1; `onChestOpenAfter` takes the FIRST relic on the chest's list (`removeOneRelicFromRewards`), which with Matryoshka is Matryoshka's, then it is spent. Nothing is drawn differently, so the chest's stream is unchanged |
| **Excluded by design** | Frozen Eye | not in any pool: it reveals draw-pile order, which nothing can show (`v2-spec.md` §9). Missing from this table until the 2026-10-18 recount |
| ~~**Hooks not yet wired**~~ | ~~Gremlin Horn (EnemyDeath), Hand Drill (BlockBroken), Sundial + The Abacus (Shuffle)~~ | ✅ **done** (§6.10). All three hooks now fire and all four relics are wired. **Toy Ornithopter + Sacred Bark** still wait on PotionDrunk, which needs potions to be drinkable — moved to the potions row. |
| ~~**No boss encounter**~~ | ~~Pantograph~~ | ✅ **wired** with the Slime Boss (2026-11-28, `bosses.md` §3): `atBattleStart`, a HealAction of 25 when any monster in the room is a boss |
| ~~**Needs a choice screen**~~ | ~~Gambling Chip~~, ~~Empty Cage~~, ~~Astrolabe~~, ~~Pandora's Box~~, ~~Tiny House's card reward~~ | all pause for player input. ✅ **Tiny House's card reward** shipped with Neow (2026-11-27, `neow.md` §2.3): Neow's room rolls it at 3/37, and it waits on the card reward screen. ✅ **Empty Cage, Astrolabe and Pandora's Box wired** (2026-10-18, §6.30) on the run-layer deck choice with new Remove and Transform purposes; Pandora's Box turned out to need no choice at all. Calling Bell moved to the curse row. ✅ **Gambling Chip wired** with potion step 2 (2026-10-10): it is Gambler's Brew's discard-any-then-draw choice on turn 1's post-draw hook (`potion-effects.md` §5.7), and it left `v2-spec.md` §9's divergence table. Tiny House is the one relic that is half wired: its other four payouts shipped in §6.14, and its card reward did not (§6.14 explains why that half was missed). **A run-layer deck choice now exists** (§6.23, `pending_deck_choices`) — Empty Cage (remove 2) and Astrolabe (transform 3) need a new purpose on it, not a new mechanism |
| ~~**Nothing blocking**~~ | **0** — ✅ **cleared.** The `~` this row once carried was drifting: it read ~20 and then ~18 by subtracting shipped relics from a figure nobody had recounted, and the enumeration was 17 the whole time. All 17 shipped: Juzu Bracelet and Tiny Chest in §6.18, the three Eggs in §6.19, Matryoshka and Ancient Tea Set in §6.20, Chemical X and Pocketwatch in §6.21, Dead Branch in §6.22, the three Bottled relics in §6.23, Singing Bowl and Wing Boots in §6.25, Unceasing Top in §6.26, Snecko Eye in §6.28 (on the cost layers of §6.27). Every remaining relic waits on another row | ⚠️ **the "~25" here was an undercount** (corrected 2026-09-20): classifying all 66 then-remaining against the blocker rows left ~42 with nothing blocking them. 6 shipped in §6.11, 5 in §6.12, and Maw Bank, Meal Ticket, Ceramic Fish, Old Coin and Tiny House in §6.14. The Bottled relics did need a card-selection screen at pickup, which §6.23 built; the Eggs did not (§6.19). **Magic Flower needs no funnel** — it is combat-only, and `heal_player` is already the single combat heal path (§6.14 retracts the earlier claim) |
| ~~**Needs an HP-threshold detector**~~ | ~~Red Skull~~ | ✅ **done** (2026-10-18, §6.29): a bloodied flag kept by the HP write functions, the revive heal included, with the Strength change queued to resolve next |
| ~~**Needs a death intercept**~~ | ~~Lizard Tail~~ | ✅ **done** with potion step 4 (2026-10-17, `potion-effects.md` §5.4): a fixed intercept beside Fairy in a Bottle, not a hook (Rob, U1) |

**What this says about sequencing.** Updated 2026-09-20. The earlier advice here
was to build the missing Powers and the curse and colorless card gaps before
more relics, because each unblocked more than the relics behind it. The Powers
are done, all 35 colorless cards are done, and the three dead hooks are wired,
which is what moved the count from 69 to 74.

What is left splits cleanly: about 25 relics with nothing blocking them, and the
rest waiting on potions, events, curse acquisition, a boss encounter, or a
choice screen. Those four are separate pieces of work with their own tasks, so
the next relic batch is the 25, not another dependency hunt.

---

## 6. Known gaps

Recorded as they are found, so a later batch does not rediscover them as bugs.

### 6.1 A combat-start death fires no on-death hooks

`start_combat` drains twice around the opening draw and shares one
`ResolutionContext`, but never calls `process_deaths`. An enemy killed during a
combat-start drain would therefore record a death that nothing processes —
`Hook::EnemyDeath` and `BecameLastEnemy` would not fire.

**Unreachable today**: no wired combat-start relic deals damage. It becomes
reachable in batch 3 with **Mercury Hourglass** (3 damage to all enemies) and
**Preserved Insect** (elite enemies start at 75% HP).

Needs a ruling then, not now: does a combat-start kill fire on-death hooks?
`process_deaths`'s own comment states the invariant — *every drain that can
damage an enemy must reach one of the two death paths* — so the answer is
probably yes, and the fix is to call it after the second drain. What needs
deciding is whether an enemy that dies before the player has acted should
trigger Spore Cloud and the other on-death effects at all.

### 6.2 The boss energy relics have their upside but not their drawback

Batch 1c wired `+1 energy` for eleven relics. Each also has a drawback, and
those live in later batches — so **each of these is currently strictly stronger
than the real relic.**

| relic | drawback | lands in |
|---|---|---|
| Sozu | no potions | ✅ done |
| Coffee Dripper | cannot Rest | ✅ done (batch 2b) |
| Fusion Hammer | cannot Smith | ✅ done (batch 2b) |
| Ectoplasm | cannot gain gold | ✅ done (batch 2d) |
| Busted Crown | fewer card reward options | ✅ done (batch 2d) |
| Cursed Key | chests give a Curse | ✅ done (2026-10-18, `curse-effects.md` §6). Leaving a chest closed to avoid it is a recorded gap until Neow (`v2-spec.md` §9) |
| Philosopher's Stone | all enemies +1 Strength | batch 3 (combat start) |
| Mark of Pain | 2 Wounds into the draw pile | batch 3 — needs card generation |
| Velvet Choker | max 6 cards per turn | ✅ done (2026-10-18, `curse-effects.md` §3.3): the cards-played counter Normality also reads, and an `is_playable` rule |
| Runic Dome | cannot see enemy intent | **needs the v2 observation** |
| Slaver's Collar | none (conditional upside) | ✅ complete |

**Why this is safe right now, and exactly when it stops being safe.** Every one
of these is Boss tier, and no run can obtain a Boss-tier relic today: the three
`random_relic` call sites pass chest tiers, `relic_tier_standard`
(common/uncommon/rare) and `RelicTier::Shop` — never `Boss`. Neow is the only
boss-relic source in an Act 1 run (§4.4) and is not implemented. Verified by
reading all three sites, not by grep. (Since §6.32 the draws are `draw_relic`
and its two redraw loops, at more sites; none passes `Boss`, and the boss pool
exists for Neow.)

**So when Neow is implemented, this becomes a live parity bug** — an agent would
train against eleven relics that are pure upside. Neow must not ship before the
drawbacks, or must exclude these from its boss-relic pool until they do.

Runic Dome is the hardest case: its drawback is an *observation* change (hiding
intent), so it cannot be fixed in the engine at all and is blocked on the v2
observation work. It is the one relic here whose parity depends on §5.

### 6.3 Taxonomy corrections found while implementing

Two relics were classified from the reference's `initRelics` and are in the
wrong row of §3.1. The reference is not wrong — `initRelics` runs at combat
start, which is also turn 1's start, so a per-turn effect looks identical there.
Reading the wiki's effect text is what separated them.

| relic | §3.1 said | actually | why it matters |
|---|---|---|---|
| **Brimstone** | CombatStart | **TurnStart** — "at the start of your turn, gain 2 Strength and ALL enemies gain 1" | fires every turn, not once. A combat-start reading caps it at +2/+1 for the whole fight. ✅ fixed in batch 3b |
| **Red Skull** | CombatStart | **dynamic on HP change** — "while your HP is at or below 50%, you have 3 additional Strength", gained *and removed* as HP crosses the threshold, even on the enemy's turn | not a grant at all; it needs an HP-change hook and a removal path. |

Both are deferred to batch 4/5 rather than implemented wrongly now.

### 6.4 Du-Vu Doll is correct but unreachable: no curse can enter a deck

**Corrected 2026-09-20.** This section used to say "no curse card is
implemented". That is no longer true and was misleading even then: all 11 curse
rows exist in `CARD_DATABASE` (the vocabulary is 189 + 70 + **11**). The real
blocker is ACQUISITION — nothing puts a curse into a deck, so a deck's curse
count is always zero and Du-Vu Doll always grants 0 Strength. Cursed Key
(§6.2) is in the same state, and both stay blocked until events, Neow and
Cursed Key's own chest can add one.

Of the 11, **4 already work** by riding machinery that exists for other cards:
Clumsy (`ethereal`), Decay (`end_of_turn_damage_in_hand`, Burn's field), Writhe
(`innate`), and Injury, whose whole rule is being an unplayable clog.

**7 are data-only.** Their `CardData` fields are set and asserted by
`Curses.TheUnwiredCursesCarryTheirData`, and no engine code reads them —
Regret, Doubt, Shame, Pain and Normality (combat), Parasite and Curse of the
Bell (run layer). The test is honest about this; it says so in its name.

Two of those seven were worse than unwired — they were **wrong**, because the
deck already had removal paths that ignored them. `buy_card_removal` and
`rest_toke` each erased from `master_deck` directly, so Curse of the Bell could
be removed at a shop and Parasite cost nothing. Both now route through
`RunState::remove_card_from_deck`, which is the only place a card leaves the
master deck. Note `lose_max_hp` is deliberately NOT `gain_max_hp` with a
negative: gaining Max HP heals by the same amount, losing it only clamps.

⚠️ Still owed: when the run-layer action space lands, Curse of the Bell must be
excluded from the removal MASK as well. Refusing it in the method keeps the
state correct, but an agent can still spend a step asking.

### 6.7 Relics fire SEQUENTIALLY, not batched — found by a failing test

The action queue batches: hooks push, and the queue drains once at the end. For
relics that is **wrong wherever one relic reads what another just changed**,
because StS applies relics one at a time — a relic's effect is applied before
the next one reads any state.

**Burning Blood + Meat on the Bone is the case that proves it.** Burning Blood
heals 6; Meat on the Bone then asks whether HP is at or below half. At 35 of 80:

| | Meat on the Bone sees | fires? | total heal |
|---|---|---|---|
| batched (both read pre-heal HP) | 35 — below half | yes | **18** |
| sequential (reads 41, post-heal) | 41 — above half | no | **6** |

`fire_relic_hooks_sequentially` drains after each relic and is what `end_combat`
uses. The batched `fire_relic_hooks` remains for hooks whose relics commute.

> ⚠️ **Corrected 2026-11-07 (task #63, Rob): the example above has StS's order
> backwards.** Decompiled `AbstractRoom.endBattle` calls Meat on the Bone's
> `onTrigger` first and `player.onVictory()` after it, so Meat on the Bone reads
> HP **before** Burning Blood heals. At 35 of 80 the real game heals 12 and then
> 6, **18**: the "batched" row's total, though for a different reason.
> `potion-effects.md` §5.5 had the order right; this section did not, and the
> engine followed this section. Meat on the Bone now has its own hook,
> `Hook::CombatEndPreVictory`, fired before `CombatEnd`. The rule below still
> stands for the victory relics among themselves.

**The general rule**: use the sequential form wherever one relic on a hook can
read state another changed. Combat start is currently safe — its relics grant
Strength, Block, energy and debuffs without reading each other — but that is a
property of which relics are wired, not a guarantee. Anything added there that
*reads* HP, block or a power must move that hook to the sequential form.

Found because a test asserted the interaction rather than each relic alone. The
naive version passes every single-relic test.

### 6.8 Prismatic Shard reaches OUTSIDE the card vocabulary — RULED

*"Combat reward screens now contain Colorless cards and cards from other
colors."*

The colorless half is implementable now that the 35 colorless cards exist. The
**other-colors half is not**: it means Silent, Defect and Watcher cards, which
are deliberately absent from the 270-card vocabulary (189 Ironclad + 70
colorless + 11 curses) and outside Act 1 scope.

This is a category the blocker table did not previously have. Prismatic Shard is
**not a dead index** — it is a Shop-tier relic, genuinely obtainable, so §5.1
rule 5 is satisfied. The problem is that half its *effect* reaches content the
vocabulary excludes by design.

Two options, and neither is obviously right:

| | cost |
|---|---|
| implement the colorless half only | a strictly weaker relic — the same failure mode as shipping a boss relic's upside without its drawback (§6.2), and as shipping an obtainable-but-unplayable card |
| widen the vocabulary to other classes | contradicts the Act 1 scope rule, and adds ~450 card ids for one relic |

⚠️ That row said **~600** until it was counted (2026-09-21). The decompiled
`cards/` holds 75 green, 76 blue and 77 purple card classes — 228 — and this
vocabulary gives each card a second id for its upgraded form, so the real figure
is ~456. The Ironclad ratio is higher (75 red classes become 189 ids), but that
gap is the rung ladders — Searing Blow, Rampage — which the other three
characters do not have. The estimate was never checked before being used in an
argument; the conclusion is unchanged, since ~456 still nearly triples a
270-card vocabulary.

**Ruled (Rob, 2026-09-21): the Colorless half only.** The vocabulary stays
Colorless + Ironclad.

The deciding argument is not the card count by itself but what the count drags
with it. `CardId` indexes the observation's card-type block *and* the action
space's card-indexed blocks (`ActionBlock::CardSelect` among them), so ~456 new
ids expand the vocabulary, the observation and the action space together — and
every one of those indices is dead for an entire run unless this single
Shop-tier relic is held. That is the opposite of the §5.1 reasoning that cut
Black Blood to avoid dead indices.

So Prismatic Shard is implementable in full, as *we* define it: Colorless cards
start appearing in card rewards, which they otherwise never do. It is weaker
than the game's version, and that is a **deliberate divergence** rather than a
gap to close later — written into the README's divergence list, because a reader
comparing this engine against the game should find it stated rather than have to
discover it.

### 6.5 The remaining counter relics need powers that do not exist

Happy Flower is done (batch 3b) and Girya (2b) uses its counter too, so §3.3's
run-scoped counters are now exercised end to end. Four counter relics remain,
and each is blocked on a missing `Power`, not on the counter machinery:

**✅ All four are now wired** (corrected 2026-09-20 — the table below described
the state before `Power::Intangible`, `Power::PenNibCharge` and the card-play
hook existed, and was read as current while planning a later batch):

| relic | was blocked on | now |
|---|---|---|
| **Incense Burner** | `Power::Intangible` — every 6 turns | ✅ the Power exists; wired in `fire_turn_start_relic` |
| **Pen Nib** | a "next Attack deals double" power | ✅ `Power::PenNibCharge`, granted on the ninth Attack so the tenth is the doubled one |
| **Nunchaku** | the card-play hook | ✅ `fire_card_played_relic`, run-scoped counter |
| **Ink Bottle** | the card-play hook | ✅ same, counting every card rather than a type |

Intangible in particular is a real engine addition (damage reduced to 1 from all
sources), not a relic detail.

### 6.6 A turn-start relic must fire from TWO call sites

Turn 1's start *is* combat start, so anything firing every turn has to be
handled at both `Hook::CombatStart` and `Hook::TurnStartPlayer` — and exactly
once between them. `fire_turn_start_relic` exists so the two cannot drift:
both call sites route through it rather than duplicating the arms.

This is the same confusion that misclassified Brimstone and Red Skull (§6.3).
The reference has a single `initRelics` call site where a per-turn effect and a
once-per-fight effect are indistinguishable, and reproducing that shape would
have reproduced the ambiguity.

### 6.9 A fight can now BEGIN in a choice — Toolbox pauses combat setup

Toolbox ("at the start of each combat, choose 1 of 3 random Colorless cards and
add it to your hand") is the first relic whose effect *interrupts* combat setup
rather than adding to it, and the interruption is the mechanic.

**The ruling (Rob, 2026-09-20).** The choice resolves PRE-DRAW — before the
opening hand exists. I initially proposed resolving it after the draw and
claimed the two were observationally identical. **That was wrong.** In StS the
prompt appears before the hand is dealt, so a human chooses blind; an agent
choosing after the draw could pick the card that fits the hand it was given.
That is strictly more information than a human has, which `observation-space.md`
§1 makes a parity defect rather than a convenience.

**What changed.** `start_combat` used to be imperative — fire pre-draw hooks,
drain, deal the hand, fire the rest, drain — and an imperative call has nowhere
to be interrupted. The opening draw and the two post-draw hooks are now
`ActionKind::DrawOpeningHand` and `ActionKind::CombatStartPostDraw`, queued
behind the pre-draw hooks and drained once. A relic that pauses at
`RequestChoice` therefore parks the draw in `suspended_queue` with everything
after it, and answering the choice resumes the sequence in order.

**A state nothing produced before.** A `CombatState` can be returned from `start_combat`
already paused, with an empty hand and a live `pending_choice`. Nothing else
produces this, and anything that assumes "a fresh fight has a hand" is now
wrong — the env's very first observation may be a choice screen. Four tests in
`test_relic_triggers.cc` pin it, including that the answer is reachable through
the action space on step 0 and that the parked `CombatStart` hooks (Vajra's
Strength) still run afterwards.

**No discount.** Unlike Discovery, whose card text grants the free copy, Toolbox
hands the card over at full price. `ChoiceKind::DiscoverColorlessCard` shares
Discovery's rolled-options path — three distinct cards drawn without
replacement — and differs only in pool and in not setting a cost override.

**`CardId::None`, because a relic's menu has no source card.**
`PendingChoice::source_card` means "the card that caused the pause" and
defaulted to `CardId::Strike`, so Toolbox's prompt reported Strike as its
source — in the observation and in the TUI header both. Rob ruled for a
sentinel (2026-09-20) over a parallel `source_relic` field or leaving it.

The sentinel costs nothing because `kNumCardTypes` is a literal `270` rather than a
count of the enum: `None` is **appended** and has **no `CARD_DATABASE` row**, so
it sits one past the last real id, the `CARD_DATABASE.size() == kNumCardTypes`
assert still holds, and `encode_action` cannot reach it — the action space did
not grow for it (2,135 then; 8,615 once `v2-spec.md` §6.5 added the cost
dimension; 8,613 once the event block lost two dead ids, §6.3; 8,632 with Neow's
block, 8,633 with the chest's, and 8,661 with run-env.md R1 and R3). In the obs it encodes as its ordinal (270), uniform with the other
enum ordinals in the choice header rather than a special-cased `-1`.

Two consequences worth knowing: `card_name` had to become total (it is
`CARD_DATABASE.at()`, which throws, and the TUI calls it on `source_card`), and
Python cannot write `CardId.None` — readers use `getattr(CardId, "None")`, as
they already do for `ChoiceKind.None`. Shop and event screens inherit all of
this when they arrive.

**The same default was wrong in four places**, and fixing one would have left
the others to reintroduce it: `Action::card`, `CardData::generated_card`,
`fire_player_power_hooks`'s `card` parameter and `ChoiceView::source_card` all
defaulted to Strike. All four now default to `None`, which changes a silent
wrong answer into a throw — so every read site was read before the flip, not
inferred from a green suite:

| read | why the sentinel is safe |
|---|---|
| `Hook::CardPlayed` → `.at(card).type` | fired only from `CardPlayedHook`, which always sets the id |
| `Hook::CardDrawn` → `.at(card).type` | fired with the drawn card |
| `Hook::PlayerAttacked` | never reads `card` — keys on `attacker_slot`. This is the cardless path: an ENEMY attack |
| `TakeTopCard` (Havoc, Mayhem, Distilled Chaos) | takes the drawn card's own instance; `a.card` is unread. Replaced `PlayCard` with the card queue (`card-queue.md`) |
| `AddCardToPile` | guarded by `generated_count > 0` |
| `ExhaustCard`, `DiscardCard`, `PlaceOnBottomOfDraw`, `ArmBomb` | every push site sets the card, via `carry()` or directly. A Double Tap replay is no longer an action at all: it is a `QueuedPlay` carrying its own instance |

The remaining hazard is a NEW read added to a cardless path, which now throws
instead of silently using Strike's row. `TurnLoop.AnEnemyAttackCarriesNoCard`
pins it.

### 6.10 Three hooks existed but nothing fired them

`EnemyDeath`, `ShuffleDrawPile` and `BlockBroken` sat in the `Hook` enum with no
call site, so Gremlin Horn, Sundial, The Abacus and Hand Drill were unreachable
however correctly they were written. Each needed a parity question answered
first, and in each case the answer was narrower than the card text.

**Only some shuffles fire the hook.** StS fires `onShuffle` from
`EmptyDeckShuffleAction`'s constructor and from `ShuffleAction` only when it is
constructed with `triggerRelics`. The COMBAT-START shuffle goes through neither:
`CardGroup.initializeDeck` calls `shuffle()` directly, so **Sundial and The
Abacus do not trigger on turn 1**. Our three qualifying sites — the draw-dry
reshuffle, Deep Breath, and Havoc/Mayhem's reshuffle — now share
`reshuffle_discard_into_draw`, which fires the hook; `start_combat`'s shuffle
deliberately does not call it. `RelicTriggers.TheOpeningShuffleDoesNotCountAsAShuffle`
tests this. Without it, every fight with The Abacus would start with 6 block.

This is why `draw_one` now takes an `ActionQueue&`: drawing can reshuffle, and a
reshuffle is an event relics answer, so the function performing it has to be
able to emit.

**Gremlin Horn does not pay for the last kill.** The decompiled relic guards on
`!areMonstersBasicallyDead()` — true when every monster is dying or escaping —
so the killing blow that ends the fight grants no energy and no card. The wiki
text omits this. `CheckDeath` applies the guard once for the whole resolution
rather than per relic, since the condition is about the fight, not the relic.

**Hand Drill is enemy-only, and equality breaks block.** `onBlockBroken` takes
an `AbstractCreature`, but `brokeBlock()` only loops the relics when
`this instanceof AbstractMonster` — so a player whose own block breaks triggers
nothing, and a direct port of the signature would have applied the Vulnerable to
the player. `decrementBlock` also shows two details worth having: damage EQUAL
to block breaks it (same branch as `>`), and `DamageType.HP_LOSS` never breaks
block at all. Thorns-type damage is not HP loss, so our fixed-damage path fires
the hook alongside the attack path — wiring only the attack path would have left
Combust and Fire Breathing unable to trigger the relic.

### 6.11 The turn-boundary batch, and the energy bug it exposed

Six relics on §5's batch 4: Art of War, Captain's Wheel, Horn Cleat, Mercury
Hourglass, Orange Pellets and Ice Cream. 74 → 80. Each needed a small piece of
shared machinery rather than a bespoke arm.

**End-of-turn energy was being discarded, and that destroyed Ice Cream.**
`handle_end_turn` set `character.energy = 0` before the enemy phase. Without Ice
Cream this is invisible — the turn-start refill replaces the total either way —
so no test could have caught it. With Ice Cream the leftover is exactly what
carries forward, and the relic silently did nothing. The discard is removed:
`query.cc`'s `energy_after_turn_start` is now the single authority on what
energy a turn begins with, and it replaces the total unless Ice Cream is held,
in which case it adds. Nothing reads energy between the two points.

Ice Cream lives in the query layer and not in a relic arm because that is where
StS puts it: `IceCream.java` is an empty class with no hooks, and
`EnergyManager::recharge()` branches on holding it.

**Orange Pellets clears more than the Debuff enum.** StS's `RemoveDebuffsAction`
removes every power whose `type` is DEBUFF, and `StrengthPower` reports DEBUFF
whenever its amount is negative. So a Strength reduction from Disarm or
Shockwave is cleared along with Weak and Vulnerable. Our Strength is a `Power`,
so clearing the debuff map alone would have left it — the executor now also
erases any power holding a negative value. Two tests pin both halves: the
reduction goes, and Inflame's +2 stays.

**Horn Cleat and Captain's Wheel key on `turn_number`, not a counter.** StS
resets their counters in `atBattleStart`, but our `fire_turn_start_relic` runs
BEFORE the CombatStart arm (§6.6's two call sites), so a reset there would erase
turn 1's increment. `turn_number` is per-combat by construction and cannot
double-fire; the relic counter still carries the countdown the icon displays.

**Art of War reads the flag the previous turn left behind.** Three per-turn
`played_*_this_turn` flags on `Character` are set by the `CardPlayedHook`
executor — so a card played by Havoc, Mayhem or Double Tap counts exactly as a
hand-played one does — and cleared at turn start immediately AFTER the hooks
have read them. Art of War never fires on turn 1, matching StS's `firstTurn`
guard: there is no previous turn to have played an Attack in.

**Lizard Tail was split out** (§3.1 row 15 pairs it with Sacred Bark under
PlayerDeath). `Hook::PlayerDeath` does not exist in the enum at all, and adding
it means intercepting `check_character_terminal` so a listener can cancel the
death — a change to how a fight ends, not a turn-boundary addition.

**Built 2026-10-17** with potion step 4 (`potion-effects.md` §5.4), and not as
described above. StS revives the player inside the hit that kills, not at the
terminal check, and has no hook: the intercept is a fixed function at the end
of the player's HP loss, Fairy in a Bottle first (Rob, U1).

### 6.12 The incoming-damage batch, and why there are now two HP-loss hooks

Five relics: Tungsten Rod, Torii, Centennial Puzzle, Runic Cube and
Self-Forming Clay. 80 → 85.

**One choke point for reductions.** `query.cc`'s `reduce_player_hp_loss` is
called by every path that removes player HP — attack damage after block, fixed
damage after block, and the block-bypassing `LoseHp` — so a new damage source
cannot skip a reduction. Two relics live there and the ORDER between them is
specified, not incidental: the wiki's Tungsten Rod page states "Torii activates
before Tungsten Rod", and it changes the result, since a 5-damage hit becomes 1
and then 0 where the other order would leave 4.

Torii is narrower than it first looks. StS's `onAttacked` requires an attacker
and excludes `DamageType` HP_LOSS and THORNS, so Burn's tick and a thorns
retaliation are untouched — which is why `damage_player` now takes a
`from_attack` flag. It also reads the UNBLOCKED number (StS runs those relics
after `decrementBlock`), so 9 damage into 5 block is reduced, and it applies per
HIT: the wiki's example is a 4x3 attack landing as 1x3.

**Two HP-loss hooks, deliberately.** `Hook::HpLostPlayer` is Rupture's, and
Rupture fires only on loss from a card or power — never on enemy damage
(ordering-notes §9), and not on Burn's tick either. The three drawing relics key
on "whenever you lose HP", from any source. Rather than widen the existing hook
and add a hidden filter, `Hook::PlayerHpLostAny` is fired from all three sites
and consumed only by relics. Two hooks with one meaning each; no existing
behaviour moved.

**`Power::NextTurnBlock`** is new, for Self-Forming Clay: block granted at the
next turn start, then the power removes itself, exactly as StS's
`NextTurnBlockPower` does. It stacks within a turn. Adding a power widens the
player observation block by one float (`kNumPlayerPowers` 33 → 34), which also
means a `bindings/_core.cc` `.value()` line — omitted at first, and caught
mechanically by `test_every_player_power_is_bound` (33 ≠ 34), which is the bug
class that test exists for.

**A test-writing trap worth recording.** The first Self-Forming Clay test ended
the turn and expected 3 block, and read 6. The enemy's attack during the enemy
phase is itself an HP loss, so the relic banks again — correct behaviour, and
now pinned by its own test. Any test that ends a turn is also testing the enemy
phase.

### 6.13 The card-play batch: sharing an executor, and a near-miss

Three relics — Mummified Hand, Medical Kit, Strange Spoon. 85 → 88. All three
change what happens when a card is PLAYED, which is why they batch together.

**Medical Kit** is a query-layer exception, not an effect: `is_playable` lets a
Status through when the relic is held, and the pile move exhausts it. Status
only — Blue Candle is the curse equivalent, wired since 2026-10-18 on the same
two sites plus its 1 HP (`curse-effects.md` §3.6). Slimed is untouched by
either: it is already playable by design (cost 1, exhausts), exactly as in StS.

**Strange Spoon** rolls 50% to discard a card that would exhaust. Three details
from the source rather than the card text: it applies only to the PLAYED card's
own exhaust (StS puts it in `UseCardAction`, so a card exhausted from hand by
Second Wind or Fiend Fire is untouched), it excludes Powers, and it rolls from
`cardRandomRng` — our `card_rng`, the same stream Discovery and Infernal Blade
use. The Power exclusion needs no code: our pile move is already gated on
non-Power.

**Mummified Hand shares Madness's executor** rather than duplicating it, and the
two differ in exactly two ways, both now carried on the action instead of being
hardcoded: Madness writes the combat layer and falls back when every card is
already discounted, while Mummified Hand writes the turn layer with no fallback
— StS filters it on `cost > 0 && costForTurn > 0 && !freeToPlayOnce` and stops
there.

⚠️ **Corrected in §6.27: this section first shipped the duration as
`UntilPlayed`, which was a misreading of the wiki.** The wiki says the card
"costs 0 that turn", and its note that "the description is somewhat misleading,
as the Energy-reduction effect will be lost once played" means the discount
ALSO ends early when played — not that it outlives the turn. The decompiled
`setCostForTurn(0)` says the same: the turn layer, reset at end of turn and on
entering the discard. `UntilPlayed` let an unplayed discounted card stay free
into later turns.

⚠️ **The near-miss worth recording.** Madness pushed a bare
`Action{ActionKind::DiscountRandomCardInHand}`, so `card_cost_duration`
defaulted to `None`. Moving the duration onto the action would have silently set
Madness's discount to `None` and disabled its fallback tier — a live bug in a
shipped card, introduced by a change to a different relic. Caught by reading the
push site before writing, not by a test, and now pinned by
`RelicTriggers.MadnessStillDiscountsForTheWholeCombat`. Sharing an executor
means auditing every existing caller for the fields it never had to set.

**Red Skull was split out** (task, and a new blocker row above). It keys on
crossing 50% Max HP in both directions — `onBloodied` and `onNotBloodied` — so
it fires on HEALING as well as damage and cannot ride this batch's hook. Note
also the wiki detail that its removal is applied as an invisible debuff, so
Artifact can block it and leave the player at +3 with another +3 available; that
is unreachable for us while `Power::Artifact` is enemy-only. (Corrected
2026-10-18: Ancient Potion gives the player Artifact since potion step 1, so it
is reachable; §6.29.)

### 6.14 The run-layer batch, and a gold path that was not a path

Maw Bank, Meal Ticket, Ceramic Fish, Old Coin and Tiny House. The first run-layer
batch (§3.2), and the first to add no `Hook` values at all: these fire from
`RunState` directly, the way `obtain_relic`'s pickup switch already did, because
there is no fight to queue into.

**Sourced from decompiled StS1 Java, then cross-checked on wiki.gg.**

⚠️ An earlier revision of this section said the wiki was unreachable and that
this batch therefore rested on one source. That was wrong, and it is the reason
the Tiny House error below got through. The **Fandom** wiki returns HTTP 402 to
`WebFetch`; this project's wiki is
[slaythespire.wiki.gg](https://slaythespire.wiki.gg), which fetches fine — as
`v2-spec.md` §0 already required and the design docs already cite throughout.
Reaching for the wrong host and concluding "the wiki is down" removed the check
that would have caught the mistake immediately. CLAUDE.md now names the host.

**Gold was spent in four places and gained in one.** `gain_gold` was already the
single gain path, with a comment explaining that Ectoplasm must not be
forgettable by a new caller. Spending had no such path: `buy_relic`, `buy_potion`,
`buy_card` and `buy_card_removal` each wrote `gold -=` themselves. Maw Bank stops
working the first time gold is spent, so it needed all four. Added `spend_gold`
as the mirror, and routed them through it.

This is the shape of §6.7's removal bug exactly — two erase sites, a rule held in
neither — and it was already latent here before any relic needed it.

⚠️ **Maw Bank disables on ANY spend, not on shop purchases.**
`MawBank.onSpendGold` has no room check. Every spend site today happens to be a
shop, so "disabled by buying something" would pass every current test and be
wrong the moment anything else costs gold. The rule lives in `spend_gold` for
that reason, not in the four callers.

⚠️ **Tiny House DOES grant a card — and this section first claimed it does
not.** The correction is kept in full, because the mistake has a name and will
recur otherwise.

`onEquip` calls `addGoldToRewards(50)` and `addPotionToRewards(...)` and adds no
card reward. Read that method alone and the conclusion looks forced. It is
wrong. The last thing `onEquip` does is `combatRewardScreen.open(...)`, and
`open` calls `setupItemReward`, which appends a `RewardItem` card reward for
every room that is not a Treasure room, a Rest room, or an event flagged
`noCardsInRewards`. The card comes from the screen, one call further down.

**An absent line is not an absent effect.** This is CLAUDE.md's "only reading
proves absence" applied to a call chain rather than to a grep, and it was
published here as a bold correction of the *right* answer.

The corroboration was already in hand and read past: wiki.gg's Prismatic Shard
page lists Tiny House among the relic-triggered **card** rewards that relic
modifies, which only makes sense if a card exists.

What shipped is the four deterministic payouts — one random upgrade, +5 Max HP,
50 gold, one potion. The card is a player CHOICE and needs the boss reward
screen (§11 step 8), so Tiny House now appears in §7's "needs a choice screen"
row as well. Ruled by Rob, 2026-09-21: keep the four, record the fifth. Its test
pins the current partial behaviour, says so in the assertion, and must be
inverted when the card reward lands.

**Built 2026-11-27** with Neow (task #64, `neow.md` §2.3), which is the only
place Act 1 hands out a boss relic. The card reward is rolled at Neow's room
odds, 3/37 with the counter moved, and the test is inverted:
`RunLayerRelics.TinyHousePaysGoldMaxHpAPotionAndACardReward` and
`TinyHousesCardRewardIsAnEventOddsReward`.

It does upgrade exactly ONE card: the two-card branch calls
`bottledCardUpgradeCheck` on indices 0 and 1 but `upgrade()` on index 0 only.
Pinned by `RunLayerRelics.TinyHouseUpgradesExactlyOneCard`.

Its potion is a FLAT draw over all 33, not the rarity-weighted roll a combat drop
uses — `getRandomPotion` picks uniformly from the whole list. `PotionId` is dense,
so this is one uniform draw over `[0, kNumPotions)` and needs no new pool.

**Tiny House is correct but unreachable.** It is Boss tier, and `random_relic` is
never called with `RelicTier::Boss` at any of its four sites — nothing awards a
boss relic yet (still true of `draw_relic` since §6.32). Same standing as Du-Vu Doll in §6.4: implemented, tested by
calling `obtain_relic` directly, and waiting on the boss encounter (§11 step 8).

**Ceramic Fish needed no funnel** — `add_card` was already the only way a card
joins the master deck. Worth stating because the gold case next to it was the
opposite, and the difference was not visible without checking. `RunState::start`
deals the ten starter cards through `add_card` too, which would pay 90 gold; it
cannot, because only Burning Blood is obtained before the deal. Unreachable
rather than guarded, and worth re-checking if a Neow bonus ever grants a relic
before the deck exists.

**`upgrade_random_cards` now takes `std::optional<CardType>`.** War Paint and
Whetstone filter to Skills and Attacks; Tiny House upgrades any card. One path
with an optional filter rather than a second copy of the without-replacement
discipline.

Minor, recorded rather than hidden: `upgrade_random_cards` builds its own stream
from `(RelicEffect, TinyHouse)`, and Tiny House's potion draw builds one from the
same index, so both start from the same seed. They map that value onto different
ranges and so look independent — an artifact of each helper owning its generator,
not a designed correlation.

**§7's count was one short.** The same command run against the pre-batch commit
reported 89 where §7 said 88, and no `RelicId::` in the tree appears only on a
comment line. The command is now written into §7 so the next count is comparable.

⚠️ **A follow-up recorded here was wrong, and is retracted.** This section first
said Magic Flower wants a run-layer `heal()` funnel, reasoning that healing had
the same scattered shape gold spending did — `rest_heal` doing its own
arithmetic, Meal Ticket its own clamped `std::min`.

It needs no funnel. `MagicFlower.onPlayerHeal` multiplies by 1.5 **only while
`getCurrRoom().phase == RoomPhase.COMBAT`**, and wiki.gg says it in one line:
*"Healing is 50% more effective during combat."* `rest_heal`, Meal Ticket and
Eternal Feather all heal outside combat, so the relic never reads them.

The combat path is already single: every heal reaches `heal_player`
(`action.cc`) through the Heal executor, which is why Reaper and Burning Blood
share it. One hook point, no refactor.

The pattern worth noticing is that the false conclusion came from **reasoning by
analogy with the previous fix** rather than from the source. `spend_gold` had
just been built, four scattered sites had just been funnelled, and healing looked
like the same shape. Checking `MagicFlower.java` would have taken one fetch. This
was written into a task and would have sent a later session refactoring three
call sites for a relic that reads none of them.

### 6.15 Eternal Feather and Magic Flower: one room-entry relic, one query modifier

Two relics, deliberately from different layers, and the pairing is the point:
Eternal Feather attaches to the `fire_room_entry_relics` loop §6.14 built, and
Magic Flower is the first relic to modify a *computed* heal rather than trigger
on anything.

**Ssserpent Head was dropped from this batch.** It was planned as the third,
on the belief that it and Eternal Feather were both cheap follow-ons to the
room-entry loop. It is Special tier and obtainable **only from the Face Trader
event**, so it is unreachable until §11 step 7, and it ships with the events
work rather than as an untriggerable arm. Worth recording the trigger detail
before it is lost: `onEnterRoom` checks `room instanceof EventRoom`, which is
**narrower** than the wiki's "whenever you enter a ? room" — a `?` that resolved
into a shop is a ShopRoom and pays nothing. Our `enter_room` already receives
the resolved type, so `room == RoomType::Unknown` is the faithful check.

**Eternal Feather** heals `floor(deck / 5) * 3` on entering a Rest site.
Integer division, written as `masterDeck.size() / 5 * 3` in the source, so a
14-card deck heals 6 exactly as a 10-card one does — the remainder pays nothing.
The wiki adds the timing, that it lands before any rest option is chosen, and
the §6.14 loop already runs ahead of `enter_room`'s switch, so that came free.

**Magic Flower is combat-only**, and that condition is the entire relic. It
lives in `query.cc` beside `reduce_player_hp_loss` as `boost_player_heal`, is
called from `heal_player`, and applies **before** the add and before the max-HP
clamp — the order `AbstractCreature::heal` uses (relics, then powers, then add,
then clamp). Taking a `CombatState` is not incidental: the run layer's heals
cannot reach it, and must not.

⚠️ **Rounds HALF UP, and is computed in integers.** StS uses libGDX
`MathUtils.round` = `floor(x + 0.5)`, so a 3 heal becomes 5, not the 4 a cast
would give. The multiplier is held as a ratio and applied as
`(n * 3 + 1) / 2` — exactly round-half-up for x1.5 — rather than as a float.
A first draft used `1.5f`. ROB-100 is open precisely because
`std::uniform_int_distribution` already disagrees across standard libraries;
adding a float rounding path to a number that must be identical on every
platform would be volunteering for the same class of bug this project has now
hit twice.

**`gain_max_hp` was rerouted, and this is a parity fix independent of Magic
Flower.** It did `max_hp += n; hp += n;`, touching HP directly. Decompiled
`increaseMaxHp` is `maxHealth += amount; this.heal(amount, true);` — the healing
half goes through the relic modifiers. So Feed on a player holding Magic Flower
heals 1.5x while the Max HP gain stays at face value, which is the distinction
wiki.gg draws and which a direct `hp += n` silently loses. Pinned by
`MagicFlower.BoostsFeedsHealButNotItsMaxHpGain`.

⚠️ **A process finding, recorded because it invalidated evidence.** Local
`uv run pytest` does **not** see C++ changes: scikit-build-core caches the built
extension, and this venv lacks `editable.rebuild=true`. The installed `_core.so`
was a day older than every `src/` file changed during this batch, so the
"196 Python tests pass" reported repeatedly after C++ edits was exercising the
previous binary. Nothing shipped broken — CI installs clean and was green — but
the local runs proved nothing about the changes they were quoted for. It is the
vacuous-pass shape again, this time in the process rather than in a test.
CLAUDE.md already documents the caveat; it was not applied. Tracked as a task.

### 6.16 Prismatic Shard, as we define it

The Colorless half, per §6.8's ruling. Card rewards now draw from
**Ironclad + Colorless** at the rolled rarity instead of Ironclad alone.

⚠️ **`PrismaticShard.onEquip` has nothing to do with card rewards.** It sets
`masterMaxOrbs = 1` for a non-Defect character and that is all. Reading the
relic class alone leads to "this relic does nothing to rewards" — §6.14's lesson
pointing the other way. The real implementation is one line inside
`AbstractDungeon`'s reward loop:

    card = player.hasRelic("PrismaticShard")
         ? CardLibrary.getAnyColorCard(rarity)
         : AbstractDungeon.getCard(rarity);

So it is a **per-card pool substitution**, applied after the rarity is rolled.
`getAnyColorCard` filters out only Curse, Status and locked cards and applies no
colour filter at all.

**Three properties that follow, and each is worth stating because each is easy
to lose:**

1. **The rarity roll is untouched.** The relic changes which pool a rarity draws
   from, never the odds of hitting it, so Question Card, Busted Crown and the
   rarity pity counter behave exactly as before.
2. **A Common roll is unaffected here.** Colorless has no common tier — `card.h`
   says so outright — so in this engine the relic only ever widens Uncommon and
   Rare draws. Real StS widens Common too, across the other characters' cards;
   ours cannot. That is a second-order consequence of §6.8's divergence rather
   than a new decision.
3. **Every card reward inherits it.** The combat reward, Dream Catcher's
   rest-site reward, Prayer Wheel's second and Orrery's five (§6.31) all route
   through `roll_card_reward`, which is the same reason StS gets it everywhere
   by hooking inside `getRewardCards`.

**`reward_pool` is a SIBLING of `pool_of`, deliberately not a change to it.**
`pool_of` feeds the shop's typed slots, and Prismatic Shard does not touch shop
stock: the wiki lists only combat, boss and relic-triggered rewards, and the
relic appears in exactly three files of the decompiled game, none of them shop
generation. Modifying `pool_of` would have leaked Colorless cards into the shop
and nothing else would have caught it, so
`RewardRelics.PrismaticShardDoesNotChangeTheShop` pins it.

**The Colorless ids are APPENDED**, so an Ironclad id keeps its index in the
candidate list and a run without the relic draws exactly what it drew before.
The whole suite staying green with no expectation changes is the evidence for
that, not an assumption about it.

⚠️ **Testing note — and the first version of this note was wrong.**

The widening is proved DIRECTLY on `reward_pool`, which was lifted out of an
anonymous namespace into `run_state.h` so a test can call it. It is a pure
function, so membership is checked exhaustively: every Ironclad rare still
present, every colorless rare added, the Common pool untouched, and the Ironclad
ids still at their original indices (which is what makes a run without the relic
draw exactly what it drew before).

The first version instead drew rewards across 40 seeds and asserted that some
colorless card turned up, defended right here as "a property of the pool's
composition, identical on every platform". That defence was wrong in kind rather
than in degree: it is a probability argument about a fact the RNG has nothing to
do with, and dressing it in a hypergeometric calculation made it look rigorous.
Rob's rule, now in CLAUDE.md: **unless the randomness itself is under test, a
test must not depend on it — period.**

What remains seed-driven is one integration test asserting an invariant true of
every draw — every offered card lies inside Ironclad + Colorless. A loop over
seeds is fine there, because the assertion holds for all of them.

### 6.17 Charon's Ashes and Champion Belt: a dead hook, and a miscategorisation

Two combat-layer relics that drop into sites the engine already had. **Unceasing
Top was planned as the third and split out** (task, Rob's call): its trigger is a
post-drain check in `apply_action`, the hot path M2's throughput number is
measured on, so it gets its own batch and its own measurement rather than riding
along.

**Charon's Ashes: the hook existed and nothing fired it.** `Hook::CardExhausted`
was already declared and already fired for *powers* — Feel No Pain and Dark
Embrace — but `fire_relic_hooks` was never called with it. Exactly the §6.10
shape. So most of this relic was one line of wiring at the `ExhaustCard`
executor, and the arm itself is four.

It fires on ANY exhaust, not only a played card's, which falls out of hanging off
the executor rather than off the play path. The damage is `DamageAllEnemies`, the
engine's fixed-damage path, so "unscaled by Strength, Weak and Vulnerable, and
cannot trigger an enemy's Thorns" holds **by construction** rather than by
remembering to exclude them — which is what StS's `createDamageMatrix(3, true)`
with `DamageType.THORNS` means, and what the wiki's consequences confirm (the
damage does not change Writhing Mass' intent, and does not make the player take
Thorns damage). Two tests pin the Strength and Vulnerable cases, because that
property would break silently if it ever moved to the attack path.

⚠️ **§3.3 had Champion Belt in the wrong category**, listed under "Query
modifiers — not triggers at all" as *"Vulnerable also applies Weak"*. It is a
trigger: `ApplyPowerAction` calls the relic's `onTrigger`, which applies a
separate Weak power. Nothing computes a modified value. The §3.3 row is now
struck through and corrected.

**Champion Belt's guard is five conditions, and four collapse here.** StS:

    hasRelic("Champion Belt") && source != null && source.isPlayer
      && target != source && powerToApply.ID.equals("Vulnerable")
      && !target.hasPower("Artifact")

`source.isPlayer` and `target != source` are automatic in our `ApplyDebuff`
enemy branch, because nothing in this engine applies a debuff from one enemy to
another. The Vulnerable check is explicit. And the Artifact guard coincides with
`apply_debuff`'s return value, which is false in exactly the negated case — so
hanging the relic off the *successful* branch is faithful rather than
convenient.

That last one is the trap worth naming: the natural misreading is "the Vulnerable
was negated, but the Weak still lands". StS checks `!hasPower("Artifact")`
*before* the charge is spent, so an Artifact-bearing enemy gets neither.
`ArtifactBlocksChampionBeltsWeakAsWellAsTheVulnerable` pins it, including that
exactly one charge is consumed.

**The pushed Weak re-enters the same executor, and that is correct rather than
accidental.** Sadistic Nature fires on ANY debuff applied to an enemy, so the
Weak earns its damage exactly as a Weak from a card would. It cannot recurse:
Weak is not Vulnerable, so the second pass returns immediately.

**A naming trap for the next person.** The class file is `ChampionsBelt.java`
(plural) while the in-game ID is `"Champion Belt"` (singular), which is what our
enum uses. A `gh api` fetch of `ChampionBelt.java` 404s; the code search is what
finds it.

⚠️ **The multi-enemy fixture is BUILT, not sampled**, and the first draft got
this wrong twice. Charon's Ashes hits *all* enemies, so the test needs more than
one — but `fight_with` samples its encounter from the Weak pool, which holds
single enemies as well as groups, so a fixed seed can give a lone Jaw Worm and
the loop runs once, passing while proving nothing.

The first correction swept seeds until a group appeared, justified as "a
property of the pool's composition". That justification does not hold: WHICH
encounter a seed draws is platform-dependent (ROB-100), so the sweep could pass
locally and fail on CI for reasons unrelated to the relic — the Chrysalis shape
again (§6.14), one layer up. Rob caught it before it shipped.

The fixture now pushes two Jaw Worms directly, which is what `test_choice.cc`
already does for Sword Boomerang, the other fixed-damage-to-everything effect.
The general rule: when a test needs a particular SHAPE of state, construct that
shape. Sampling until the shape appears makes the test depend on the sampler.

### 6.18 Juzu Bracelet and Tiny Chest: two relics that rewrite a `?` roll

Both live entirely in decompiled `EventHelper.roll`; the relic classes carry no
behaviour beyond Tiny Chest's `onEquip` setting its counter to 0. wiki.gg agrees
("Regular enemy combats are no longer encountered in ? rooms"; "Every 4th ? room
is a Treasure room") but is silent on everything below, so the source is the
only authority for these details. Both are wired in `resolve_unknown_room`.

**The roll is always drawn, once.** Neither relic re-rolls or skips the draw.
Our Event stream is also rebuilt from `(run_seed, floor)` on every call, so no
relic could shift a later roll even if it did.

**Tiny Chest** increments its counter on EVERY `?`, the forced one included, and
at 4 wraps to 0 and forces Treasure. The force happens after the band lookup and
before drift, so the forced chest drifts as a Treasure result: treasure resets,
monster and shop rise.

**Juzu Bracelet replaces the room, not the drift.** A Monster result becomes an
Event, with no re-roll — the monster band's whole share goes to Event, and shop
and treasure odds are unchanged. The monster chance still **resets** to 0.10, as
if the fight had happened, because StS swaps the choice inside the same branch
that resets the chance. Swapping before drift would raise it instead. The
outcome difference is smaller than that sounds: every monster roll becomes an
Event either way, and the shop and treasure bands keep their widths, only
shifting upward. They start losing share only once the monster band grows far
enough to push them past 100 — so the wrong ordering is mostly invisible in
play and would survive any test that only checked room types.
`JuzuBraceletTurnsAMonsterIntoAnEventAndStillResetsTheChance` asserts the
chance itself for that reason.

Juzu only touches monsters, so a chest Tiny Chest forces stays a chest when both
are held.

**The tests construct the roll, not sample it.** Setting the monster band to
cover every possible roll makes the outcome independent of what the stream
draws. The band is 1.01, not 1.0: `uniform_real_distribution<float>` may return
exactly 1.0 on some standard libraries, which reads as 100 and would fall
through to Event. A control test without Juzu confirms the stacked band really
produces a Monster, so the Juzu test cannot pass on a roll that was never one.

⚠️ **Found while sourcing: relic room hooks fire at two different moments.**
`AbstractDungeon.nextRoomTransition` calls `onEnterRoom` BEFORE the `?` is
rolled — the room is still the unresolved `EventRoom` — and `justEnteredRoom`
after it, on the resolved room. Our `fire_room_entry_relics` runs once, after
resolution. Every relic wired today is unaffected: Maw Bank fires on any room,
Eternal Feather on rest sites (a `?` never becomes one), and Meal Ticket uses
`justEnteredRoom`, so a `?` that becomes a shop does heal. **Ssserpent Head is
affected**: its `onEnterRoom` pays 50 gold on every `?` NODE, including ones
that roll into a fight, so it must read the map symbol rather than the resolved
room. It is unreachable until events exist; fix it when it is wired.

✅ **Done with events step 1 (2026-11-05, task #17).** `choose_path` passes
whether the map put a `?` there (`unknown_node`) to `enter_room` and
`fire_room_entry_relics`, and Ssserpent Head pays on that. It still fires after
the roll; nothing in the roll reads gold, and the event gates, which do, run
after it (`events.md` §2.2).

### 6.19 The Eggs: one rule, three entry points

Frozen, Molten and Toxic Egg are one mechanism differing by a card type (Power,
Attack, Skill), shipped as one batch rather than split (Rob, 2026-09-27). The
decompiled classes are `FrozenEgg2`, `MoltenEgg2`, `ToxicEgg2` — IDs `"Frozen
Egg 2"` and so on, from a Weekly Patch 10 rework — and are identical apart from
the type. The rule in all three: upgrade the card if `type matches &&
canUpgrade() && !upgraded`. **No selection screen**, which settles the question
§7 left open.

wiki.gg agrees on everything it covers: only cards *added to the deck* are
upgraded, never cards generated mid-combat (Infernal Blade, Nilry's Codex), and
the reward screen and shop shelf show the upgrade. Our combat generation writes
to `CombatState`'s piles and never reaches `RunState::add_card`, so the
mid-combat exclusion holds by the layer split rather than by a check.

**Three entry points, and `onObtainCard` is only one of them:**

| StS | our site |
|---|---|
| `onObtainCard`, from `FastCardObtainEffect` / `ShowCardAndObtainEffect` — every way into the deck | `add_card`, before the uid is minted |
| `onPreviewObtainCard`, from `getRewardCards` and the shop's `initCards` | `roll_card_reward`, `generate_shop` |
| `onEquip` (pending combat reward) and `StoreRelic.purchaseRelic` (shop shelf) | the Egg cases in `obtain_relic`, over `card_reward`, `queued_card_rewards` (§6.31) and `shop_cards` |

The preview path is what makes the **observation** right. A human sees "Bash+"
on the reward screen; upgrading only in `add_card` would get the deck right and
show the agent the wrong offer.

**The preview is a SEPARATE PASS after every card is chosen**, as StS does it
over `retVal2`. Both generators filter duplicates by comparing offered ids
against unupgraded pool ids, so upgrading inside the draw loop would let an
offered Bash+ fail to match a later Bash, and the same card could be offered
twice. The first draft of this batch did exactly that and was caught before the
build. `EveryCardRewardOfferIsPreviewed` and `EveryShopCardIsPreviewed` assert
distinct ids as an invariant over every draw.

**`!upgraded` needed a new helper.** Upgrades here are id swaps, so there is no
flag; `is_upgraded(CardId)` is true when some `CARD_UPGRADES` edge leads to the
id. It is not `!is_upgradable`: Searing Blow's middle rungs are both upgraded
and upgradable, and an Egg must leave a Searing Blow+ alone. War Paint,
Whetstone and Tiny House are unaffected — StS uses `canUpgrade()` alone for
them, so they can take a Searing Blow+ to +2, and `upgrade_random_cards`
already does.

**An elite that drops an Egg upgrades that fight's card reward.** In StS the
player chooses the order: take the relic first and `onEquip` upgrades the
pending card; take the card first and it arrives unupgraded. `end_combat`
collects the elite's relic after rolling the reward and before the player can
act, which is the relic-first order — never worse for the player. Kept rather
than modelled as a choice (Rob, 2026-09-27), and logged here as the ordering
it is.

No RNG is drawn anywhere on these paths, so every stream is unchanged.

### 6.20 Matryoshka and Ancient Tea Set

**Matryoshka** (decompiled `Matryoshka.onChestOpen`, called from
`AbstractChest.open`; wiki.gg agrees). The next 2 non-boss chests each add a
second relic, 75% Common and otherwise Uncommon. The counter starts at 2 in
StS's constructor; ours defaults to 0, which would read as spent, so
`obtain_relic` sets it. It becomes -2 when the last charge goes, the used-up
value Maw Bank also uses. The boss-chest exclusion (`BossChest.open` skips
Matryoshka) needs no code: the scope is Act 1, and a boss chest never opens.

Two orderings, deliberately different:

- **Draw order: after the chest.** The chest's size, gold/tier roll and relic
  are drawn first, then Matryoshka's 75/25 roll and relic from the same
  floor-indexed Relic stream, excluding the chest's relic. Holding a charge
  therefore cannot change what the chest itself rolls. StS draws these from
  different RNGs (`treasureRng` for the chest, `relicRng` for Matryoshka), and
  our chest already uses the Relic stream, so draw-order parity was never
  available; stream stability was.
- **Acquisition order: Matryoshka's relic first.** `onChestOpen` fires before
  the chest adds its own relic, and acquisition order is hook order later.

`MatryoshkaDoesNotChangeWhatTheChestItselfRolls` compares a charged Matryoshka
against a SPENT one, not against none. `random_relic` excludes held relics, so
a baseline without Matryoshka has a different candidate list and could draw a
different chest relic for that reason alone. Since §6.32 Matryoshka's relic is
also POPPED first, so the test asserts the chest's gold and tier, and that when
the two share a tier Matryoshka took the relic the chest would have had.

**Ancient Tea Set** (decompiled `AncientTeaSet`; wiki.gg agrees). Entering a Rest
site arms it — in `fire_room_entry_relics`, beside Eternal Feather — whatever
option is then taken. The next fight's first turn gains 2 Energy and disarms it,
in the `CombatStart` switch beside Lantern, which is the same `atTurnStart`
first-turn shape. Arming sets a flag rather than adding, so two rest sites
before a fight give 2 Energy, not 4. The charge survives any number of
non-combat rooms, because relic counters are run-scoped (v2-spec §3.3).

The counter is a plain flag, 1 armed and 0 idle (Rob, 2026-09-28). StS uses -2
and -1, but neither is displayed — the relic glows instead — and our default
of 0 could not mirror -1 without a special case.

### 6.21 Chemical X and Pocketwatch, and a post-draw hook that fired once

**Chemical X** has no logic in its own class. StS puts `if hasRelic("Chemical
X") effect += 2` inside each X-cost card's ACTION (`WhirlwindAction`,
`TransmutationAction`, …), after `effect` is read from `energyOnUse`. wiki.gg
states the consequences: it raises the effect, not the energy spent, and it
applies to X cards played for free (Havoc, Mayhem) and to duplicated plays.

Here X is settled once, in `handle_play_card`, so the bonus is applied there to
a separate `x_effect`, used for Whirlwind's hits and Transmutation's card count.
Every use of `x` in that function was read, not grepped: those two plus the
Double Tap replay's `copies`. **The replay keeps the RAW X.** StS's replay
builds a fresh action from the same `energyOnUse`, and that action adds its
own +2; carrying `x_effect` would make the replay X+4.
`ChemicalXAppliesOnceToEachDoubleTapPlay` pins it — with X = 1, 6 hits rather
than 8.

**Correction (#42, 2026-10-17).** This section used to end "A Havoc play has
`forced_x = 0` and gets 2 hits, as the wiki says." The wiki says no such thing:
its "no Energy is spent on them" is about what the card costs. A Havoc,
Mayhem or Distilled Chaos play has X = the energy when the card was taken, plus
Chemical X's 2, and spends nothing (`card-queue.md` §3.2).

**Pocketwatch** (decompiled; wiki.gg gives only the description). The counter
is cards played this turn, raised in `fire_card_played_relic` beside Ink
Bottle, which counts the same set: StS's `onPlayCard` fires for every card that
resolves from the card queue, Havoc and Double Tap copies included, and not for
an unplayable card Havoc exhausts. At `TurnStartPostDraw`, if the turn is not
the first and the count is 3 or fewer, draw 3; then reset. Turn 1 only resets,
which is StS's `firstTurn` flag, and also clears the previous fight's count
from the run-scoped counter.

⚠️ **`Hook::TurnStartPostDraw` fired on turn 1 only.** `CombatStartPostDraw`
fired it after the opening hand, and the per-turn start in `turn_loop.cc` drew
5 and stopped — the §6.10 shape again, a hook declared and listened for but
unreachable after the first turn. Nothing was wired to it, so nothing was
wrong until Pocketwatch. Now a new `ActionKind::TurnStartPostDraw` is queued
behind the turn's `DrawCards` action (Rob, 2026-09-28). It must be a queued
action rather than a call: a hook fired before `drain` would run before the
draw resolves. Warped Tongs, which upgrades a card in hand every turn, will
need exactly this.

### 6.22 Dead Branch, and why Snecko Eye was split out

**Dead Branch** (decompiled `DeadBranch.onExhaust`; wiki.gg agrees on every
point). Whenever a card is exhausted, a random class card is added to the hand
at its normal cost. It sits in the `CardExhausted` relic switch beside Charon's
Ashes, so it sees the same exhausts — the `ExhaustCard` executor is the single
path for played Exhaust cards, Ethereal cards at end of turn, True Grit, Havoc
and Corruption. The card is a `GenerateCards` action with `ClassAny`, which is
exactly StS's `returnTrulyRandomCardInCombat`: the Ironclad rarity pools minus
HEALING cards, never Colorless (Prismatic Shard does not reach it, as the wiki
notes). A full hand overflows to the discard through `add_card_to_hand`.

The guard is StS's `!areMonstersBasicallyDead()`: once no enemy has HP left —
the same test the win check makes, and escapes set HP to 0 — exhausting the card
that ended the fight makes nothing.

**Snecko Eye was planned for this batch and split out** (task, pending design).
Its `onEquip` raises `masterHandSize` by 2, so every draw including the opening
hand is 7, where the engine uses the constant `STARTING_HAND_SIZE`. And its
Confusion power's `onCardDraw` sets the drawn card's *base* cost to a roll of
0–3 for the rest of combat. `Card` has one `cost_override` slot, shared by
Madness, Mummified Hand, Forethought and Infernal Blade; Mummified Hand's "0
until played" on a Snecko-rolled card would, when played, clear back to the
printed cost instead of the rolled one. That needs a layered cost model, which
is a design decision rather than a relic.

### 6.23 The Bottled relics, and a run-layer deck choice

Bottled Flame, Lightning and Tornado are one mechanism differing by card type
(Attack, Skill, Power), shipped as one batch. Decompiled `Bottled*`,
`CardGroup.initializeDeck` / `getPurgeableCards` /
`getGroupWithoutBottledCards` and `AbstractCard`'s `inBottle*` flags; wiki.gg
agrees on every point it covers. Four decisions, all Rob's (2026-09-28):

**1. The marker is on the card instance.** `Card::bottle` (none / flame /
lightning / tornado), as StS keeps `inBottleFlame` and friends on the card. It
survives an upgrade (an id swap), rides into a fight on the deck copy, and makes
the copy unremovable. The alternative — the card's uid in the relic's counter —
would have put a meaningless integer into the relic-counter observation.
`same_as` ignores it: a bottled Strike in hand plays exactly as any other. Which
card is bottled is something a human sees (the deck view's bottle icon, the
relic's tooltip), so the run observation will need it (task #9).

**2. A pending run-layer deck choice.** Pickup opens StS's grid select over the
deck's purgeable cards of the type — starter Strikes and Bash included — with no
cancel. `RunState::pending_deck_choices` is that screen, and it is v2-spec
§6.1's `pending_purpose`: `DeckChoicePurpose::Bottle`, answered entity-indexed
by `resolve_deck_choice(CardId)` (§6.2 — copies of a CardId are
interchangeable). Three properties the tests pin:

- **A queue, not a slot.** Matryoshka makes one chest pay two relics and Black
  Star one elite; StS collects those one at a time, each opening its own
  screen, and ours are collected together, so the screens wait in acquisition
  order. The first draft judged "is there anything to bottle" by the queue's
  FRONT, which would have tested a second Bottle against the first one's card
  type; it now checks the relic being taken.
- **Every other run action refuses while one is open** — paths, rewards, shop,
  campfire, potion discard. It overlays the phase rather than replacing it, as
  the grid select sits over the room in StS.
- **A room does not exit under an open choice.** A chest and a Dig both call
  `leave_room` straight after paying; `leave_room` records the exit and
  `resolve_deck_choice` takes it once the queue empties. One rule in
  `leave_room` rather than a check at every caller.

**3. Spawn gating, and the wider gap it exposed.** StS's `canSpawn` for the
Bottles reads the deck: Flame wants a NON-basic Attack, Lightning a non-basic
Skill, Tornado any Power. A starter deck has none, so no Bottle can spawn until
a card is added — which our pools did not know. `RunState::relic_can_spawn` now
applies those gates inside `random_relic`, skipping the relic without removing
it, as StS falls back to the pool's end. `CardRarity` has no Basic, so
`is_basic_card` enumerates the starters. ⚠️ Corrected 2026-11-25 (§6.32): StS
does remove it. `returnRandomRelicKey` pops the relic before it tests
`canSpawn`, and a relic that fails is not put back.

⚠️ `relic.h` said every conditional gate was *satisfiable* in Act 1, which is
true and was read as "can be ignored". Reading all 35 decompiled `canSpawn`
overrides finds two more groups that read the run and are still not applied:
Courier / Maw Bank / Old Coin / Smiling Mask are never stocked in a shop, and
Girya / Peace Pipe / Shovel spawn only while fewer than two of those three are
held. Recorded as a task, pending Rob.

**4. Every Innate and bottled card reaches the opening hand.** StS's
`initializeDeck` puts them all on top and queues an extra draw for however many
exceed the hand size. `draw_opening_hand` capped them at 5, a pre-existing
divergence that three Bottles plus Innate cards could now reach; it now pulls
all of them and fills the rest of the hand as before.

A bottled card cannot be removed — StS's shop and Toke screens list
`getGroupWithoutBottledCards` — so `remove_card_from_deck` refuses it, which
covers both. A transform would unbottle it (wiki.gg); there are no transforms
yet.

### 6.24 The remaining run-state spawn gates, and Black Star's exclusion

§6.23 applied the Bottles' `canSpawn`; reading all 35 decompiled overrides found
two more Act 1 groups that read the run, now applied in `relic_can_spawn` (Rob,
2026-09-28):

- **Courier, Maw Bank, Old Coin, Smiling Mask** — `!(getCurrRoom() instanceof
  ShopRoom)`, so never stocked on a shop shelf (wiki.gg: Maw Bank "cannot be
  bought from the Merchant"). `enter_room` sets the phase before
  `generate_shop`, so `phase != Phase::Shop` is the room test.
- **Girya, Peace Pipe, Shovel** — spawn only while fewer than two of the three
  are held.

⚠️ **wiki.gg and the decompiled source disagree on the campfire cap.** The wiki:
"once two have been *offered*, the third will no longer be accessible by any
means." The code counts relics *held*. The two effects are separate: StS also
POPS every drawn relic from its tier pool, so an offered relic is gone whether
or not it was taken. Take neither of two offered campfire relics and the third
is still reachable — which the wiki's "by any means" says it is not. The
decompiled gate ships; our pools are not consumed at all yet, which is its own
gap (task, pending Rob).

**Black Star's extra relic is never a campfire relic.** Not a `canSpawn` rule:
`MonsterRoomElite.dropReward` draws the second relic with
`returnRandomNonCampfireRelic`, which re-draws past Girya, Peace Pipe and
Shovel (wiki.gg agrees). `end_combat` adds the three to the second draw's
exclusion list. `BlackStarsExtraRelicIsNeverACampfireRelic` was checked by
disabling the exclusion: 8 of its 60 seeds then fail.

A sibling, `returnRandomScreenlessRelic`, re-draws past the three Bottles and
Whetstone. Only Calling Bell and events call it; apply it when they land.

### 6.25 Singing Bowl and Wing Boots

Two run-layer relics whose effects live outside their own classes (decompiled;
wiki.gg agrees on both).

**Singing Bowl.** The relic class is empty. `CardRewardScreen.reopen` shows
`SingingBowlButton` on every normal card reward while the relic is held —
not on draft, Codex, Discovery or choose-one screens — and the button calls
`increaseMaxHp(2, true)` and removes the card reward. `take_max_hp_instead()`
does the same: `gain_max_hp(2)`, which heals 2 as the `true` does, then closes
the screen exactly as `skip_card_reward` does, so a Prayer Wheel's second
screen still follows and the room exits after the last one. Only
`roll_card_reward` makes a card reward, and every caller is a normal reward —
combat, elite, Prayer Wheel, Dream Catcher, and since §6.31 Orrery — so every
screen offers it, which is the wiki's list. v2-spec §6 already reserves the action block.

**Wing Boots.** Three charges, set in `obtain_relic` (the constructor sets
them in StS; our counter defaults to 0). While a charge remains,
`MapRoomNode.wingedIsConnectedTo` makes every node on the next row reachable,
so `available_paths()` adds every room on that row. The charge is spent ONLY
by a move no edge allows — the click handler tests
`!normalConnection && wingedConnection` — which is why the edge-only list is
now its own function, `edge_paths()`, for `choose_path` to compare against. At
zero the counter becomes -2, the used-up value. The tests run on a hand-built
map (rooms in three columns, each with one edge straight up), since which nodes
a generated map connects depends on the map RNG.

### 6.26 Unceasing Top: a check where control returns to the player

Decompiled `UnceasingTop.onRefreshHand`, called from
`CardGroup.refreshHandLayout`, which `GameActionManager.update` calls each time
its action queue drains and control returns to the player. wiki.gg agrees: it
fires "right before control is handed back to the player", never during an
effect that empties the hand mid-resolution (Calculated Gamble, Storm of
Steel), and "no longer triggers after status and curse autoplays".

**The trigger point is the end of `apply_action`.** That is our decision point,
with the queue empty by the standing invariant, so "queue empty" and "not
mid-effect" hold by construction. `apply_action` has three exits — a played
card, the end of the turn, a resolved choice — so its body became
`apply_action_inner` and the public function runs `refresh_hand` after it: one
call rather than one per exit (Rob, 2026-10-03).

**The nine conditions, mapped** (the full table is in `refresh_hand`'s comment):
hand empty (tested first — the usual cost is one comparison), the player's turn,
no open choice, the relic held, no No Draw, a non-empty draw or discard pile,
and the fight still in progress, which is also `refreshHandLayout`'s early return
when every monster is dead. Two need no code. `canDraw` is false only before the
first turn starts, where the one reachable decision point is a combat-start
choice, already refused. And `disabledUntilEndOfTurn`:

⚠️ **The handover's reason for ignoring `disabledUntilEndOfTurn` was wrong; the
conclusion holds.** It said no card auto-plays at end of turn. Reading every
`CardQueueItem` constructor call shows Burn, Decay, Doubt, Regret and Shame all
queue end-of-turn autoplay items, and Burn is in the engine. The flag is
harmless for a different reason: it is set after End Turn is pressed and cleared
at the next turn's start, a window with no decision point in our engine, so
nothing could ever observe it.

**The draw** is a queued `DrawCards`, so CardDrawn listeners fire, followed by
the death and terminal checks the per-turn start makes (Fire Breathing can kill).
It **loops**, because StS re-checks after every drain: a draw that left the hand
empty again would draw again. No card does that today; the loop ends as soon as
a card stays in hand or both piles are empty.

A played Attack lands in the discard before the check, so with an empty draw
pile the top reshuffles and can draw the card just played — StS's order too
(`UseCardAction` resolves before control returns).

**Cost on the hot path is unmeasured**, deliberately: Rob deferred benchmarking
to one pass after relics and the other additions (task). The expected cost is
the one hand-size comparison on every step where the hand is not empty.

### 6.27 Card costs in three layers, for Snecko Eye (design — Rob, 2026-10-03)

Snecko Eye's Confusion sets a drawn card's cost for the rest of combat to a roll
of 0–3. Our `Card` had one `cost_override` slot with a `CostDuration`, which
every effect overwrote; StS keeps three layers per instance (decompiled
`AbstractCard`), and Snecko cannot be expressed without them. So the model was
rebuilt to StS's, in two commits: the layers first, Snecko second.

**The layers** (replacing `cost_override` / `cost_duration` on `Card`):

| ours | StS | reset |
|---|---|---|
| `combat_cost` | `cost` | never within a fight |
| `turn_cost` | `costForTurn` | end of turn; and on entering the draw, discard or exhaust pile (`Soul` → `clearPowers` → `resetAttributes`, and `ExhaustCardEffect`) |
| `free_once` | `freeToPlayOnce` | by every `UseCardAction`: a play from the hand or the card queue, and a queued card moved without being played (#32); Confusion clears it on draw |

`kNoCostOverride` on either cost layer means "follows the layer below" — an
unset `turn_cost` is `costForTurn == cost`, an unset `combat_cost` is the
printed cost. Effective cost, in order: X → `free_once` → `turn_cost` →
`combat_cost` → printed. (Corruption used to sit above `free_once` as a query.
Since 2026-12-13 it is written into the layers where StS writes it, rows C1–C5
below, and a Skill played under it spends no energy whatever it shows: #29,
pile-costs.md §4.1.)

**Every writer, on the layer StS uses:**

| effect | StS | layer |
|---|---|---|
| Madness | `cost = costForTurn = 0` | combat (turn cleared) |
| Chrysalis, Metamorphosis | `cost = costForTurn = 0` if `cost > 0` | combat |
| Enlightenment | `costForTurn > 1 → 1`; upgraded also `cost > 1 → 1` — two independent tests | turn; + combat |
| Infernal Blade, Discovery, Transmutation | `setCostForTurn(0)` | turn |
| Mummified Hand | `setCostForTurn(0)` on a card with `cost > 0 && costForTurn > 0 && !freeToPlayOnce` | turn |
| Forethought | `freeToPlayOnce = true` | once |
| Blood for Blood | `updateCost(-1)` per HP loss, over hand, draw and discard; a copy made mid-combat starts reduced (`makeCopy`) | combat (turn shifted with it) |
| Confusion (Snecko, commit 2) | `cost = costForTurn = roll` | combat |
| Corruption, C1: applied | `modifyCostForCombat(-9)` on every Skill in hand, draw, discard and exhaust | combat (turn cleared) |
| Corruption, C2–C4: a Skill drawn, generated into the hand, or exhumed | `setCostForTurn(-9)` | turn |
| Corruption, C5: after each draw, discard and exhaust | `modifyCostForCombat(-9)` on each hand Skill whose `costForTurn` is not 0 | combat (turn cleared) |

**A copy of a card in play inherits all three layers (task #32, Rob
2026-11-25).** StS
makes these copies with `makeStatEquivalentCopy`, which sets `cost`,
`costForTurn` and `freeToPlayOnce` from the original (`AbstractCard.java`
810–834); `makeSameInstanceOf` is the same call plus the uuid. Of their
callers (GitHub code search: 51 files and 11), four effects in our pool copy a
card that is in play. Anger's copy and the two replays are made while the
played card still has its `freeToPlayOnce`, before `UseCardAction.update`
clears it:

| copy | made in | engine before #32 |
|---|---|---|
| Anger's self-copy | `Anger.use()`, via `MakeTempCardInDiscardAction` | id, upgrades, bonus only |
| Double Tap / Duplication replay | `onUseCard`, called from `UseCardAction`'s constructor | id, upgrades, bonus only |
| Dual Wield's copies | `DualWieldAction`, from a card in hand | all three layers already |

Anger's copy then enters the discard pile, and the layers table's `turn_cost`
row applies: its
`ShowCardAndAddToDiscardEffect` ends in a Soul, so `clearPowers` resets the
turn layer on arrival, as it does for every played card. The combat layer and
`free_once` survive. A replay enters no pile and is free, so its layers show
only through what it makes, which is Anger's copy. So under Snecko Eye, an
Anger rolled to 3 leaves a copy that costs 3 until the copy is drawn and
rolled again; with Double Tap it leaves two.

`free_once` is spent on every played card, not only one played from the hand.
StS clears it in `UseCardAction.update`, whether or not `dontTriggerOnUseCard`
is set, so the clear also runs for a card Havoc, Mayhem or Distilled Chaos
plays, for one of theirs that cannot be played and is only moved, for a
replay, and for an end-of-turn card. The engine cleared it only when a card
left the hand, so a Forethought'd card that Havoc played, or took and could not
play, reached its pile still free, and Exhume could return it free. It is now
cleared on all of those paths. No end-of-turn card can carry the flag today,
because Forethought marks only a card that costs more than 0 and every
end-of-turn card is unplayable. The engine clears it there too, so the rule has
no exception.

**Behaviour changes, all toward StS:**

- ⚠️ **Mummified Hand's discount now ends with the turn** (task). It was
  `UntilPlayed`, so an unplayed discounted card stayed free, through the
  discard, until it was finally played.
- A turn discount ends when its card enters the draw or discard pile mid-turn
  — played and returned to hand the same turn, it costs its normal price.
- Enlightenment+ caps the COMBAT cost of a card that is free this turn; the
  old cap skipped any card already at 1 or less.
- Madness's fallback reads the combat cost, not the printed one.
- **Upgrading mid-combat follows `upgradeBaseCost`.** Where an upgrade changes
  the printed cost (15 cards — Seeing Red, Dark Embrace, Body Slam, Blood for
  Blood, Entrench, Barricade, Corruption, Exhume, Havoc, Infernal Blade, Madness,
  Mind Blast, Apotheosis, Magnetism, Mayhem), the combat cost BECOMES the new
  printed cost and the turn cost moves by the same gap if it was above 0. A
  Madness'd card from that list loses its discount when upgraded, as in StS.
  Blood for Blood's `upgrade()` is the exception StS writes out: `cost < 4 →
  upgradeBaseCost(cost − 1)`, so an already-reduced copy drops one more.
  `upgrade_card_in_place` does this for every caller; master-deck cards carry no
  layers, so for them it reduces to the plain id swap.

**Blood for Blood moves off the query.** Under Snecko it is rolled on draw and
each later HP loss subtracts from the ROLL, which "printed − HP-loss events"
cannot say. `hp_loss_events` stays: it is what a copy made mid-combat starts
reduced by, and the observation's player block reads it.

**Commit 2 — Snecko Eye itself:** `hand_size(state)` (5, or 7 with Snecko Eye)
for the opening hand and every turn's draw; `Debuff::Confusion`, applied at
`CombatStartPreDraw` so the opening hand is rolled (`atPreBattle` queues it
before the opening draw); the roll on every card that reaches the hand, from
`card_rng`, skipping X-cost and unplayable cards. **The observation's
"free this turn" plane becomes five planes — hand copies at effective cost 0,
1, 2, 3, 4** (Rob). Four is the highest printed cost in the pool (Blood for
Blood, read from the database; `Card.MaxPrintedCostIsBloodForBloods` pins it),
and no effect sets a cost above 4. Confusion and Snecko Oil can raise a card
above its printed cost (a 0-cost card can roll 3), but they roll at most 3, and
every other writer sets a cost at or below the printed one. This sentence used
to say that nothing raises a cost above its printed value, which Confusion
contradicts. X-cost and unplayable cards appear in no cost plane:
their cost never changes, so their CardId already says it. (#29, 2026-12-13:
the draw, discard and exhaust piles have the same five planes each, since the
pile screens show each copy's cost too; `pile-costs.md`.)

### 6.28 Snecko Eye

Built on §6.27's layers (decompiled `SneckoEye`, `ConfusionPower`,
`AbstractPlayer.preBattlePrep`; wiki.gg agrees). With it, every relic §7 once
listed as "nothing blocking" has shipped.

**Hand size.** `onEquip` raises `masterHandSize` by 2, so every turn's draw and
the opening hand deal 7. `hand_size(state)` replaces the `STARTING_HAND_SIZE`
constant at both sites.

**Confusion is a Debuff that does not tick** (Rob, 2026-10-03). StS types it
`DEBUFF`, so Orange Pellets removes it and Artifact would negate it — a real
combo: after Pellets, later draws keep their cost, and cards already rolled keep
their roll. But `ConfusionPower` has no end-of-round decrement, so it is the one
named exception in `tick_debuffs`, the mirror of Intangible among powers. Being a
Debuff also puts it in the observation's debuff block, as a human sees its icon.
The alternative, a Power, would have needed no exception but broken Pellets.

**When it lands.** `preBattlePrep` ends in `applyPreCombatLogic`, the relics'
`atPreBattle`, which queues Confusion before the room queues the opening draw —
so the opening hand is rolled too. It is applied at `CombatStartPreDraw`,
through `ApplyDebuff`; no Artifact can exist that early.

**The roll** (`confuse_drawn_card`) is `ConfusionPower.onCardDraw`: for a card
whose cost is not negative — X-cost and unplayable skipped; ours prints
unplayables at 0, so the flag is what excludes them — roll 0–3 from `card_rng`
(StS's `cardRandomRng.random(3)`); if it differs from the combat cost, set
`cost = costForTurn = roll`; and in every case clear `freeToPlayOnce`, so a
Forethought'd card loses its freebie when drawn. It runs wherever a card is
DRAWN — `draw_one`, and the opening hand's Innate/bottled pull, which StS also
draws — and nowhere a card is merely moved into the hand.

**Tests.** The roll assertion is an invariant over every draw (0 ≤ cost ≤ 3), on
a deck of Blood for Blood: printed at 4, so a card that was not rolled fails. On
a starter deck the same assertion would pass with no roll at all, since every
starter costs 3 or less. Disabling the roll in the opening pull makes it fail.

**Display.** The TUI first printed `effective_cost(card_id)` — the cheapest copy
in hand — on every copy, so two Snecko-rolled Strikes showed the same cost. It
now prints each copy's own cost in the hand, the choice menu, and the discard
and exhaust piles, from per-copy lists on `StatePiles` and `ChoiceView`
(2026-10-04).

### 6.29 Red Skull: a bloodied flag on every HP write (task #3)

**Status: agreed with Rob 2026-10-18, and built.** R1: match StS — the
Strength change is queued to resolve next, not applied in place. R2: Blood
Vial's heal to the front, as StS.

**Sources.** Decompiled `relics/RedSkull`, `relics/MeatOnTheBone`,
`relics/BloodVial`, `AbstractPlayer.damage`, `AbstractPlayer.heal`,
`AbstractPlayer.preBattlePrep`, `AbstractCreature.heal`. A code search finds
`isBloodied` only in `AbstractCreature`, `AbstractPlayer` and `RedSkull`, and
`onNotBloodied` only there and in `MeatOnTheBone` and `AbstractRelic`. wiki.gg
Red Skull, checked 2026-10-18.

**What StS does.**
- The player's `isBloodied` flag:
  - Set at the start of every fight in `preBattlePrep`:
    `currentHealth <= maxHealth / 2`.
  - Set on the way down in `damage`, after the HP is subtracted and before the
    death intercept (§5.4 of `potion-effects.md`): if HP ≤ maxHP / 2 and not
    already bloodied, it is set and every relic's `onBloodied` fires.
  - Cleared on the way up in every `heal`: if HP > maxHP / 2 and bloodied, it is
    cleared and every relic's `onNotBloodied` fires. Gaining max HP heals, so it
    is checked there too.
  - All three tests are the same as `2 × HP ≤ maxHP` in integers: 40 of 80 is
    bloodied, 41 is not; of 81, 40 is and 41 is not. wiki.gg: "at or below
    50%", rounded down, "with 75 max HP, it activates at 37".
- Red Skull's own `isActive` flag, cleared at the start of a fight and on
  victory:
  - At fight start it queues an action (`addToBot`) that, if the player is
    bloodied and the flag is clear, adds +3 Strength directly and sets the flag.
  - `onBloodied`, in combat and with the flag clear: +3 Strength through
    `ApplyPowerAction` on `addToTop`, and the flag is set.
  - `onNotBloodied`, in combat and with the flag set: −3 Strength through
    `ApplyPowerAction` on `addToTop`. The flag is cleared either way.

**Consequences.**
- **Artifact blocks the −3**, which is a negative Strength application. The
  flag is still cleared, so the next drop to half adds +3 again: 6 Strength in
  all (wiki.gg). The player can hold Artifact since Ancient Potion (potion step
  1). Orange Pellets does not undo the −3, which is a number, not a debuff
  (wiki.gg); in the engine a negative Strength is likewise not a debuff entry.
- **It repeats** whenever HP crosses the line again in the same fight.
- **A revive** (`potion-effects.md` §5.4): the drop to 0 sets the flag and
  gives +3 before Fairy or Lizard Tail heals. A plain Fairy (30%) or Lizard
  Tail (to exactly half) leaves the player bloodied, so the +3 stays. A Sacred
  Bark Fairy (60%) or a revive boosted by Magic Flower lifts HP above half:
  −3.
- **Blood Vial at fight start** heals 2 with `addToTop`, so it resolves before
  Red Skull's `addToBot` check, whatever the relic order. At 40 of 80 with both,
  the heal lands first (42), the flag is cleared, and no Strength is gained.

**Engine design.**
- `Character::bloodied`, set in `start_combat` before any combat-start hook
  (`2 × hp ≤ max_hp`), and `Character::red_skull_active`, false there.
- The crossings are detected in the HP write functions, the single write path:
  - `subtract_player_hp`, before the revive: a crossing down;
  - `heal_player` and `revive_player`, after the heal: a crossing up.
  - `gain_max_hp` heals through `heal_player`, so it is covered.
- Red Skull's response to a crossing (R1, as ruled): its flag changes at once,
  as StS's handler sets it, and the +3 or −3 is an `ApplyPower` action that
  resolves next — StS's `addToTop`. The HP functions have no queue, so they
  stage the action on `CombatState` (a small fixed array, so `clone()` stays a
  plain copy), and `drain` moves staged actions to the front of the queue
  right after the action that staged them. `drain` is the one place an action
  executes (`execute` has no other caller), and every combat HP change happens
  inside an executor, so one flush point covers them all. Staged actions go to
  the front in the order they were staged, each in front of the one before,
  which is what successive `addToTop` calls do: a death and revive above half
  stages +3 then −3, and the −3 resolves first. The `ApplyPower` executor is
  where Artifact negates the −3.
- The fight-start check is a new action queued by Red Skull's CombatStart hook.
  It reads `bloodied` when it runs and adds +3 directly.
- Blood Vial's heal moves to the front of the queue (R2).
- Nothing outside combat: StS's handlers check for combat, and the next fight
  recomputes the flag from HP.

**The questions as they were put** (ruled above):
- **R1. When the Strength changes.** StS queues it with `addToTop`, so it
  resolves next. Recommended applying it synchronously, inside the HP write
  function, through `apply_power`; Rob ruled to match StS and queue it, which
  the staged-action flush in `drain` does without threading the queue through
  the HP functions.
  - In every case the engine can reach, nothing reads Strength between the HP
    write and the next action, so the result is the same as StS's.
  - It keeps the detector where every HP change already passes. The
    alternative, queueing the change at the front, needs the queue passed into
    the HP functions, or a list of pending crossings that every executor calling
    them must remember to flush. A forgotten flush would lose a crossing
    silently.
  - It does break the convention that relics act through queued actions. The
    death intercept (§5.4) already does the same, as StS does.
- **R2. Blood Vial's heal to the front of the queue.** StS heals with
  `addToTop`; the engine queues it at the back, in relic order. Recommended
  matching StS, so it lands before Red Skull's check whatever the order of the
  two relics. It changes nothing else that can be seen: no other combat-start
  action reads HP.
  - **Correction (2026-10-18, found by mutation testing):** the order is not
    visible either. With Red Skull's check first, it gives +3 and the heal
    then takes it back (−3): 0 Strength, the same as StS. Only Artifact held
    at the very start of a fight could tell the two apart, and nothing gives
    the player Artifact that early. The proposal said the outcome depended on
    relic order; it does not. The heal moved to the front anyway, as ruled,
    since it is StS's order.

**As built.** `stage_top`, `cross_into_bloodied` and `cross_out_of_bloodied`
in `action.cc`; the flush in `drain`; `ActionKind::RedSkullCombatStart`;
`Character::bloodied` and `red_skull_active`; `CombatState::staged_top`
(capacity 4: one action stages at most two, a drop and a revive);
`kRedSkullStrength`.

**Tests** (`tests/test_relic_triggers.cc`, `RedSkull.*`, every fight built):
1. Crossing down gives +3, once: 41 → 40 of 80, then another hit adds nothing.
2. Crossing up removes it: 40 → 41 with a heal.
3. Odd max HP rounds down: of 81, 41 is not bloodied and 40 is.
4. An enemy attack and a card's HP loss cross, as fixed damage does in the
   others. The enemy's powers are cleared, so the encounter drawn cannot
   change the damage.
5. Bloodied at the start of a fight: +3.
6. Blood Vial with Red Skull, in both orders: 42 HP, no Strength.
7. Artifact blocks the −3, and the next drop adds +3 again (6).
8. It repeats: down, up, down gives +3.
9. A plain Fairy keeps the +3; a Sacred Bark Fairy takes it back.
10. The drop to 0 counts before the revive: a Sacred Bark Fairy with Artifact
    keeps +3 and spends the charge.
11. Gaining max HP above the line (Feed) removes it.
12. The Strength resolves next: a 6-damage attack already queued behind the
    crossing hit deals 9.

**Mutation checks.** Caught: the crossing checked after the revive (test 10
only — the others cannot see it, since +3 then −3 nets the same 0 as no
crossing), staged actions sent to the back (12), the threshold made strict
(seven tests), no flag at fight start (5), no check in `heal_player` (five
tests), no check in `revive_player` (9, 10). One survives and is equivalent:
Blood Vial's heal at the back of the queue (see the R2 correction above).

### 6.30 Empty Cage, Astrolabe and Pandora's Box: removing and transforming deck cards (task #50)

**Status: agreed with Rob 2026-10-18, and built.** P1: Empty Cage, Astrolabe
and Pandora's Box together; Calling Bell with the curse work. P2: a pick takes
an unbottled copy when one exists.

**Sources.** Decompiled `relics/EmptyCage`, `relics/Astrolabe`,
`relics/PandorasBox`, `relics/CallingBell`, `CardGroup.getPurgeableCards`,
`AbstractDungeon.transformCard`, `returnTrulyRandomCardFromAvailable`,
`returnTrulyRandomColorlessCardFromAvailable`, `returnTrulyRandomCard`,
`CardLibrary.getCurse`. wiki.gg Empty Cage, Astrolabe and Pandora's Box,
checked 2026-10-18.

**Reachability.** All four are boss relics. A run ends at the Act 1 boss, so
their only way in is Neow's slot 4, which swaps the starter relic for a random
boss relic (`v2-spec.md` §4.4). Neow is specified but not built, so until it
is, these are reached only by `obtain_relic` in tests. Neow's own "remove a
card", "remove 2", "transform a card" and "transform 2" are the same
operations, as are several events' (task #7), so what is built here serves
them too.

**What StS does.**
- **Purgeable cards** (`getPurgeableCards`): the master deck without
  Necronomicurse, Curse of the Bell and Ascender's Bane. Bottled cards ARE
  purgeable. The shop's removal and Peace Pipe's Toke use a different list,
  `getGroupWithoutBottledCards`, which is why `remove_card_from_deck` refuses
  a bottled card today.
- **Empty Cage**: two or fewer purgeable cards are all removed at once.
  Otherwise a grid select over the purgeable cards, exactly 2, no cancel. Each
  removal goes through `masterDeck.removeCard`, so Parasite costs 3 max HP.
- **Astrolabe**: the same with 3 cards. Each chosen card is removed (Parasite
  included) and replaced by `transformCard(card, autoUpgrade = true,
  miscRng)`, obtained as a new card. All picks are made before any is
  transformed, so a transformed card cannot be picked again.
- **Transform** (`transformCard`):
  - a class card becomes a uniform draw over the class's common, uncommon and
    rare pools, excluding its own id — basic cards included, healing cards not
    excluded, no colorless;
  - a colorless card becomes a colorless card other than itself;
  - a curse becomes a random curse other than itself, Necronomicurse,
    Ascender's Bane, Curse of the Bell and Pride;
  - then, for Astrolabe, upgraded if it can be.
  wiki.gg: "Transformed cards become a random card of any rarity."
- **Pandora's Box**: every card tagged `STARTER_STRIKE` or `STARTER_DEFEND` is
  removed — upgraded and bottled ones too, Bash not — straight from the deck
  list, and as many `returnTrulyRandomCard`s are added: uniform over the
  class's common, uncommon and rare pools with no exclusion, so a Strike can
  come back. The Eggs preview each. The grid shown is a confirmation, not a
  choice.
- **Obtaining**: the new cards arrive through the obtain path, so Ceramic Fish
  pays 9 gold for each (wiki.gg: 27 for Astrolabe), and the Eggs upgrade by
  type (wiki.gg notes Astrolabe's own upgrade is wasted on such a card).
- **Calling Bell** is not in this batch (P1): Curse of the Bell, then a reward
  screen of three relics (common, uncommon, rare) from
  `returnRandomScreenlessRelic`.

**Engine design.**
- `purgeable_card_indices()`: the master deck minus the three named curses
  (of which the engine has Curse of the Bell), bottled cards included.
- A removal that allows a bottled card, sharing `remove_card_from_deck`'s
  Curse of the Bell refusal and Parasite penalty: a flag on it, so the shop's
  and Toke's path is unchanged.
- `transform_card(card, upgrade, rng)`: the rules above, a pure function of the
  card and the generator, returning the new `Card` for `add_card`.
- Two new `DeckChoicePurpose`s, Remove and Transform, each carrying how many
  picks remain. `resolve_deck_choice(CardId)` marks one copy as picked and takes
  it out of the candidates; when the last pick is made, all are applied in pick
  order. Two or fewer (three or fewer) purgeable cards skip the choice.
- Randomness: the `RelicEffect` stream indexed by the relic's id, as War Paint
  and Whetstone use. StS draws Astrolabe's transforms from `miscRng` and
  Pandora's cards from `cardRandomRng`; the engine reproduces the distribution,
  not the stream.

**The questions as they were put** (ruled above):
- **P1. Batch.** Recommended Empty Cage, Astrolabe and Pandora's Box together:
  the same purgeable list, removal path and card generation. Calling Bell goes
  with the curse work (#4): its Curse of the Bell must pass through Omamori and
  Darkstone Periapt, which wait on that work, and it needs a relic reward
  screen that nothing else has yet.
- **P2. Copies that differ only by being bottled.** Deck choices name a CardId,
  and copies are taken as interchangeable (§6.23). Empty Cage and Astrolabe can
  take a bottled card, so a Strike pick could mean the bottled Strike or a plain
  one. Recommended: a pick takes an unbottled copy when one exists. A human could
  deliberately remove or transform the bottled copy instead; this rule removes
  that rare choice. It is the same open question already recorded for the run
  env (task #9, "B3 cannot tell them apart"), and the alternative — picks named
  by (CardId, bottled) — would settle it there for every deck choice at once.

**As built.** `run_state.h`/`.cc`: `DeckChoicePurpose::Remove` and
`Transform`; `PendingDeckChoice::picks` and `staged_uids`;
`purgeable_card_indices`; `apply_deck_change`; `remove_card_from_deck`'s
`allow_bottled`; `transform_pool` and `class_card_pool`, built from the
ordered pool vectors (never by iterating `CARD_DATABASE`, an unordered map);
the three `obtain_relic` cases. `relic.h`: `kEmptyCageCards`,
`kAstrolabeCards`.

**Tests** (`tests/test_relic_state.cc`, `DeckChange.*`; decks built through
`add_card`; every transform assertion holds for any draw):
1. Purgeable: Curse of the Bell excluded, a bottled card included.
2. Transform pools, exhaustively: a class card (and its upgrade) → the class
   pools minus its base; a starter → the whole class pool; a Searing Blow rung
   → minus Searing Blow; a colorless card → the colorless pools minus itself,
   Bandage Up included; a curse → `CURSE_POOL` minus itself.
3. Empty Cage: a 2-pick choice, Curse of the Bell not offered, nothing removed
   until the second pick.
4. Empty Cage with two purgeable cards: both gone at once, Parasite's 3 Max HP
   paid, Curse of the Bell kept.
5. A picked copy is not offered again; nothing is transformed before the last
   pick; other run actions refuse meanwhile.
6. Astrolabe: three picks become three upgraded class cards; Ceramic Fish pays
   27.
7. Astrolabe with three or fewer purgeable cards transforms them at once.
8. P2: the unbottled copy is taken when there is one; a lone bottled copy is
   taken.
9. Pandora's Box: every Strike and Defend gone, upgraded and bottled too, Bash
   kept, as many class cards added, none bottled, Ceramic Fish paying 45.

**Mutation checks, all caught:** each pick applied at once instead of staged
(3, 5); a pick not preferring the unbottled copy (8); a transform without the
upgrade (6); the pool keeping the card's own id (2); "N or fewer" made strict
(4); a deck change refusing a bottled card (8).

### 6.31 Orrery and Dolly's Mirror: card rewards over the shop, and a duplicate deck choice (task #65)

**Status: agreed with Rob 2026-11-25, and built.** O1: the floor card stream
(#66) is fixed in this batch. O2: one queue for Prayer Wheel and Orrery,
rolled eagerly. O3: the rewards resolve front first, in roll order, and the
run observation must show the whole queue (`v2-spec.md` §5.2's rulings).

**Sources.** Decompiled `relics/Orrery`, `relics/DollysMirror`,
`screens/CombatRewardScreen` (`open`, `setupItemReward`),
`screens/CardRewardScreen.takeReward`, `rewards/RewardItem.claimReward`,
`rooms/AbstractRoom` (`addCardToRewards`, `getCardRarity`), `rooms/ShopRoom`,
`AbstractDungeon` (`getRewardCards`, `rollRarity`, `update`),
`shop/StoreRelic.purchaseRelic`, `vfx/cardManip/ShowCardAndObtainEffect`,
`core/OverlayMenu.update`. wiki.gg Orrery and Dolly's Mirror, checked
2026-11-25.

**Reachability, and a live bug.** Both are Shop-tier relics, so the shop's
shop-relic slot stocks them today, and buying one takes the gold and does
nothing. wiki.gg: both come only from the Merchant, and a shop has at most one
Shop relic. The Courier's restock cannot add a second: `purchaseRelic`
restocks from `rollRelicTier`, which is common, uncommon or rare. So Orrery,
Dolly's Mirror and Cauldron are never bought in the same shop.

**What StS does: Orrery.**
- `onEquip` calls `addCardToRewards` four times, then
  `combatRewardScreen.open`. `open` runs `setupItemReward`, which copies the
  room's rewards and, because a `ShopRoom` is not an event, treasure or rest
  room, adds a fifth card reward. Prayer Wheel's extra reward is
  `MonsterRoom`-only, so it does not apply. Five card rewards, as wiki.gg says
  ("choose and add 5 cards"). Reading `onEquip` alone gives four: this is the
  same `open` call that gives Tiny House its card (§6.14).
- All five are rolled at purchase, in that order, before the player sees any:
  five `getRewardCards` calls on `cardRng`.
- Odds: `ShopRoom` sets `baseRareCardChance` 9 (uncommon 37) and calls
  `getCardRarity(roll, false)`, so no relic alters them. The rarity offset
  applies and drifts as in any reward. `RewardSource::Shop` already encodes
  this, for Cauldron's hidden roll (§6.2 of `potion-effects.md`).
- Each is a normal card reward: Question Card +1, Busted Crown −2, Prismatic
  Shard's pool, no duplicate within one reward, the Eggs preview. The upgrade
  chance is 0 in Act 1. wiki.gg confirms Question Card, Busted Crown, Singing
  Bowl (+2 Max HP for each reward skipped that way, 10 for all five) and the
  Eggs.
- Presentation: one screen listing five card rewards. Opening one shows its
  cards, and Skip closes back to the list with the reward still on it:
  `takeReward` removes a reward only when a card is taken or Singing Bowl's
  HP is chosen. So **a human sees every reward's cards before committing to
  any**, and resolves them in any order. A cancel button closes the screen and
  drops whatever is left, and the player is back in the shop and can keep
  buying.
- The order of resolution has no mechanical effect. All five are rolled before
  any is resolved, and resolving one changes no other. Only what the player
  knows depends on presentation.

**What StS does: Dolly's Mirror.**
- `onEquip` opens a grid select over the whole master deck: one card, no
  cancel. On selection, `makeStatEquivalentCopy` with the three bottle flags
  cleared, obtained through `ShowCardAndObtainEffect`.
- Candidates: every card, curses and bottled cards included. wiki.gg: a
  bottled card can be copied, and the copy is not bottled.
- The copy keeps upgrades and per-card values (wiki.gg: Searing Blow keeps the
  original's current value). In the engine a Searing Blow rung is its CardId,
  and the bottle is the only other per-copy field in the master deck, which the
  copy drops. So every copy of a CardId gives the same result, and a pick named
  by CardId is exact. The §6.30 P2 question does not arise.
- Obtaining: `ShowCardAndObtainEffect`'s own Omamori check (a copied curse is
  negated and spends a charge), then `Soul.obtain`: Ceramic Fish, Darkstone
  Periapt, the Eggs. `add_card` is that step in the engine.
- No purge in a shop. `ShopRoom.update` purges any card left in
  `gridSelectScreen.selectedCards`, but it runs only from `room.update()`,
  which the grid and shop screens skip (`AbstractDungeon.update`'s GRID case
  calls it only while peeking). The relic reads and clears the selection in
  `OverlayMenu.update` in the same frame. Bottled relics bought in a shop take
  the same path.
- No randomness.

**A bug in the floor's card stream (task #66), which Orrery depends on.**
`generate_card_reward` makes the floor's CardReward stream fresh from
`(run_seed, CardReward, floor)` on every call. So a floor with two card rewards
replays the first one's draws for the second, and only the rarity counter
differs between them. Prayer Wheel's second screen has this today: a probe over
seeds 1–200 (macOS) found it identical to the first screen in 175. In StS both
rewards draw in turn from one `cardRng`. Orrery's five rewards would match each
other the same way. The other draws on the floor's card stream (Cursed Key's
chest curse, Match and Keep's board, Cauldron's hidden roll, Dream Catcher's
reward) are each the only card draw on their floor today, so they are
unaffected. The fix is the
pattern `potion_rng_for_floor` already uses: `card_rng_for_floor()`, made on
the floor's first card draw and continued after that, used by every draw site.
Only Prayer Wheel's second screen changes; no fight moves, since the combat
streams are separate.

**Engine design.**
- **Floor card stream.** `card_rng_for_floor()` as above; every
  `make_stream(run_seed, RngStream::CardReward, floor)` call site switches to
  it.
- **Queued card rewards.** `card_reward` stays the reward on screen, and
  `queued_card_rewards` (a vector of rewards) holds the ones rolled after it.
  Taking, skipping or Singing Bowl's HP resolves the front reward and moves the
  next one up. Prayer Wheel's second reward is rolled eagerly with the first,
  as `setupItemReward` does, replacing the `pending_extra_card_rewards` count.
  With the floor stream fixed, eager and lazy rolling give the same cards. The
  queue is for the observation (O3).
- **Orrery.** `obtain_relic(Orrery)` rolls five rewards with
  `RewardSource::Shop` into `card_reward` and the queue. In `Phase::Shop` the
  card reward actions work while a reward is up. `shop_is_covered()` is also
  true while `card_reward` is non-empty, which closes the shelves and the exit.
  When the last reward is resolved the player is still in the shop; a combat's
  rewards leave the room as now. `card_reward`'s header note ("Empty outside
  `Phase::Reward`") changes to name the shop case.
- StS's cancel button, which drops every remaining reward, has the same effect
  as skipping each in turn, so there is no separate action for it.
- **Dolly's Mirror.** A new `DeckChoicePurpose::Duplicate`, appended (the enum
  is the future `pending_purpose` one-hot's order). The action layout does not
  change: the Purpose action block is the shop and rest menu, not this enum.
  `obtain_relic(DollysMirror)` queues the choice when the master deck has a
  card, as the Bottles do; the empty deck is unreachable, but an empty choice
  is never queued. Candidates: every CardId in the master deck. Resolving
  copies the first copy of the CardId, clears its uid and bottle, and passes it
  to `add_card`.
- `buy_relic` already acquires before charging, so the gold is taken when the
  screen opens. In StS it is too.

**As built.** `run_state.h`/`.cc`: `card_rng_for_floor()` with
`floor_card_rng` and `floor_card_rng_floor`, used by `roll_card_reward`,
`open_chest`'s Cursed Key curse and `match_and_keep_board`;
`roll_card_reward` (split out of `generate_card_reward`), `queue_card_reward`
and `queued_card_rewards`, replacing `pending_extra_card_rewards`;
`skip_card_reward` bringing the next reward up and staying in a shop;
`shop_is_covered` counting a card reward; the Eggs' onEquip walking the queue;
`DeckChoicePurpose::Duplicate` in `choice_can_take` and
`resolve_deck_choice`; the Orrery and Dolly's Mirror `obtain_relic` cases;
Cauldron's hidden roll now a plain `roll_card_reward`. `relic.h`:
`kOrreryCardRewards`.

**Tests** (`tests/test_relic_state.cc`; each holds for any draw; decks built
through `add_card`):
1. `FloorCardStream.*`: a second reward advances the floor's generator past
   where the first left it; a new floor starts from a fresh one; Cursed Key's
   curse and Match and Keep's board draw from it.
2. `RewardRelics.PrayerWheel*`, `SingingBowlLeavesPrayerWheelsSecondScreen`:
   the second reward is queued at the end of the fight and comes up when the
   first is resolved; none on an elite; the room is left after the last.
3. `OrreryRelic.*`: buying it charges the price and puts five rewards over the
   shop, Question Card and Busted Crown sizing each; the shelves and exit stay
   closed until the last is resolved, and the player is then still in the shop;
   a taken card joins the deck; Singing Bowl pays 2 Max HP per reward; over 64
   seeds the five equal a twin's five `RewardSource::Shop` rolls, in order.
4. `DollysMirrorRelic.*`: candidates are every CardId in the deck, Regret and
   Curse of the Bell included; Bash+ and a Searing Blow rung copy exactly, with
   a uid of their own; a bottled card's copy is unbottled and the original
   keeps its bottle; Omamori negates a copied curse and spends a charge;
   Ceramic Fish pays 9 and Molten Egg upgrades a copied Strike; an empty deck
   opens no choice; the shop waits while the choice is open and stays open
   after, with nothing removed.
5. `EggRelics.PickingUpAnEggUpgradesTheQueuedCardRewards`.

**Mutation checks, all caught** (the tests that failed in brackets): a reward
on a fresh stream (1), or on a copy of the floor's (1); Cursed Key's curse and
Match and Keep's board on their own copies (1); the floor generator never
re-seeded (1); Prayer Wheel's reward not queued (2); the last reward leaving
the shop (3); `shop_is_covered` ignoring card rewards (3); Orrery at a fight's
odds (3, the seed sweep); four rewards instead of five (3); the queue resolved
back first (3); the copy keeping its bottle (4); the copy bypassing Omamori
(4); candidates falling back to the purgeable list (4, Curse of the Bell); the
choice left pending (4); the Eggs skipping the queue (5); an empty deck
queuing a choice (4).

**The questions as they were put** (ruled above):
- **O1. Fix the floor card stream (#66) in this batch.** Recommended: yes.
  Orrery cannot work without it, the fix reuses the potion stream's pattern,
  and it corrects Prayer Wheel's second screen.
- **O2. One queue for Prayer Wheel and Orrery, rolled eagerly.** Recommended:
  yes. One mechanism instead of a count for one relic and a list for the
  other, and the state then holds what a human can see.
- **O3. Presentation.** A human sees all queued rewards' cards before choosing
  any. Recommended: the agent resolves them front first, in roll order, and
  every queued reward stays in the state so the run observation (#9) can show
  them all; record that as a requirement on #9's observation design. Order has
  no mechanical effect, so front first loses nothing a human has, provided the
  observation shows the queue. The alternatives: observe only the front reward
  (Prayer Wheel's model today, a recorded gap), or a (reward, card) action that
  picks from any reward (an action-space change with no mechanical benefit).

### 6.32 Relic pools consumed on draw (task #22)

**Status: agreed with Rob 2026-11-25, and built.** The outline: a run-scoped
pool per tier, shuffled once per run, popped on draw, with StS's fallthrough
from an empty tier. P1: the shop rolls relic tiers at the decompiled
48/34/18, fixed in this batch. P2: `obtain_relic` takes the relic out of its
pool. P3: an exhausted rare or boss pool gives nothing; Circlet and Red
Circlet stay out of the vocabulary. P4: a new `RngStream::RelicPool`, one
generator per tier. The Courier's restock (#67) followed, in §6.33.

**Sources.** Decompiled `dungeons/AbstractDungeon` (`initializeRelicList`,
`returnRandomRelicKey`, `returnEndRandomRelicKey`, `returnRandomRelic`,
`returnRandomRelicEnd`, `returnRandomScreenlessRelic`,
`returnRandomNonCampfireRelic`, `returnRandomRelicTier`),
`dungeons/Exordium` and `dungeons/TheCity` (constructors),
`shop/ShopScreen` (`initRelics`, `rollRelicTier`), `shop/StoreRelic`
(constructor, `purchaseRelic`), `relics/AbstractRelic.getPrice`,
`rooms/AbstractRoom` (`addRelicToRewards`, `addNoncampRelicToRewards`),
`rooms/MonsterRoomElite.dropReward`, `rewards/chests/AbstractChest.open`,
`relics/Matryoshka.onChestOpen`, `vfx/campfire/CampfireDigEffect`,
`relics/CallingBell`, and the events `BigFish`, `DeadAdventurer`,
`GremlinWheelGame`, `ScrapOoze`, `WeMeetAgain`. `sts_lightspeed`
`GameContext::returnRandomRelic` and `Shop::setupRelics` /
`Shop::rollRelicTier`. wiki.gg Relics and Merchant, checked 2026-11-25.

**What StS does.**

- **One set of pools per run.** `initializeRelicList` fills the common,
  uncommon, rare, shop and boss pools for the class and shuffles each with its
  own `java.util.Random(relicRng.randomLong())`, in that order. Only
  `Exordium`'s constructor calls it; `TheCity` does not, so the pools last the
  whole run. wiki.gg: "relics can only be encountered once in a run."
- **A draw pops.** `returnRandomRelicKey(tier)` removes the pool's first relic
  (`remove(0)`) and returns it. Nothing puts a relic back, so a relic that is
  offered and not taken is gone: a shop shelf left unbought, a skipped reward,
  a smoked elite's relic, the relic N'loth's Hungry Face removes.
- **The shop takes from the back.** `ShopScreen.initRelics` calls
  `returnRandomRelicEnd`, which removes the pool's last relic. Every other
  source calls `returnRandomRelic` and takes the first. The boss tier is the
  exception: `remove(0)` in both variants.
- **An empty tier falls through.** Common to uncommon, uncommon to rare, rare
  to Circlet, shop to uncommon, boss to Red Circlet. Both variants fall through
  by calling `returnRandomRelicKey` on the next tier, so a shop draw from an
  empty common pool takes the **front** of the uncommon pool.
- **A relic that cannot spawn is consumed.** Both variants pop first and test
  `canSpawn` after. A relic that fails is not put back: the draw retries with
  `returnEndRandomRelicKey` on the original tier, which pops from the back and
  tests again. So a Bottled Flame drawn while the deck has no non-basic Attack
  is gone for the run, and so is a Courier, Maw Bank, Old Coin or Smiling Mask
  drawn for a shop shelf.
- **The redraw loops consume.** `returnRandomScreenlessRelic` calls
  `returnRandomRelicKey` again while the result is Bottled Flame, Lightning,
  Tornado or Whetstone, and `returnRandomNonCampfireRelic` while it is Girya,
  Peace Pipe or Shovel. Each call pops, so every relic the loop passes over is
  gone too.
- **Matryoshka pops before the chest.** `AbstractChest.open` calls every
  relic's `onChestOpen` before it adds the chest's own relic. The chest's tier
  was fixed when the chest was made (`randomizeReward`).
- **A shop relic's price is its own tier's.** `StoreRelic`'s constructor reads
  `relic.getPrice()`, so a relic that fell through to another tier is priced
  by the tier it came from.
- **The shop's tier odds are not the elite's.** `ShopScreen.rollRelicTier`
  rolls `merchantRng.random(99)`: under 48 common, under 82 uncommon, else
  rare, so 48/34/18. Elites, Dig and events use 50/33/17. `sts_lightspeed`'s
  `Shop::rollRelicTier` has the same 48 and 82. wiki.gg's Merchant page gives
  50/33/17 for the shop (P1).

**What the engine does today.** `random_relic` draws uniformly from the static
`relic_pool(tier)` minus held relics, an `exclude` list and relics that cannot
spawn, and removes nothing. So:

- an unbought or skipped relic can be offered again;
- an empty tier returns nothing instead of falling through;
- a relic that cannot spawn stays available. §6.23 says this matches StS
  ("skipping the relic without removing it, as StS falls back to the pool's
  end"). It does not: `remove(0)` has already taken it out;
- the redraw filters exclude the relics without consuming them;
- the chest draws its relic before Matryoshka draws;
- the shop rolls relic tiers at 50/33/17 and prices by the rolled tier.

Each draw also takes one uniform pick from the floor's stream, which StS does
not: its pops use no random numbers.

**The engine design.**

- `RunState::relic_pools`: one `std::vector<RelicId>` per tier, indexed by
  `RelicTier`. Common, uncommon, rare, shop and boss are filled; starter and
  special stay empty. `RunState::start` fills them from `relic_pool(tier)` and
  shuffles each before the starter relic is obtained. Plain vectors, so
  `clone()` stays a copy.
- `draw_relic(tier, PoolEnd)` is `returnRandomRelicKey` (`PoolEnd::Front`) or
  `returnEndRandomRelicKey` (`PoolEnd::Back`), with the fallthrough and the
  `canSpawn` retry above. `draw_screenless_relic(tier)` and
  `draw_noncampfire_relic(tier)` are the two redraw loops. None takes a
  generator. They replace `random_relic` and `random_screenless_relic`, and
  the `exclude` parameter goes: popping already keeps a shelf, a chest and an
  elite screen from offering one relic twice.
- The tier rolls stay where they are, on the floor's Relic stream (the shop's
  on the Shop stream, as StS rolls them on `merchantRng`).
- The draw sites:

| site | StS call | end | redraw |
|---|---|---|---|
| chest (`open_chest`) | `addRelicToRewards(tier)` | front | — |
| Matryoshka, popped before the chest | `addRelicToRewards(COMMON or UNCOMMON)` | front | — |
| Dig (`rest_dig`) | `returnRandomRelic(returnRandomRelicTier())` | front | — |
| elite | `addRelicToRewards(tier)` | front | — |
| Black Star's second relic | `addNoncampRelicToRewards` | front | campfire |
| shop shelves 0–2 | `returnRandomRelicEnd` | back | — |
| Big Fish, Scrap Ooze, We Meet Again, Wheel of Change, Dead Adventurer's search | `returnRandomScreenlessRelic` | front | screenless |
| Dead Adventurer's fight | `addRelicToRewards(returnRandomRelicTier())` | front | — |
| Calling Bell, three relics | `returnRandomScreenlessRelic` | front | screenless |

Neow (#64) will draw from these pools, including the boss pool for its slot 3.

**What changes in the streams.** The uniform pick goes, so every later draw on
the floor's Relic and Shop streams moves: Matryoshka's and Black Star's tier
rolls, and in a shop the later shelves' rolls and jitters, the potions and the
colorless cards, which it rolls after the relics. Calling Bell's three relics
have fixed tiers, so its RelicEffect stream is no longer read at all. Every
seed's relics and shops change, as #66 changed every seed's card rewards. A new stream, `RngStream::RelicPool`, is appended for the
shuffles (P4).

I checked for the #66 bug on the Relic stream: 7 sites build it fresh from
(run_seed, Relic, floor), and no room reaches two of them. Dead Adventurer has
both a search draw and a fight draw, but its three rewards hold one relic, so
it draws once.

**Not observed.** A human cannot see the pools or their order, so the run
observation does not include them.

**As built.**
- `RunState::relic_pools`, `draw_relic`, `draw_screenless_relic`,
  `draw_noncampfire_relic`, `shop_relic_tier_for_roll` and `shop_relic_tier`,
  `kShopRelicTierChances`, `PoolEnd`, `RngStream::RelicPool`. `random_relic`,
  `random_screenless_relic` and every `exclude` list are gone.
- `RunState::start` fills and shuffles the pools before it obtains Burning
  Blood. `obtain_relic` erases the relic from its tier's pool.
- The shop's relic shelves are their own member, `stock_shop_relics(rng)`,
  which `generate_shop` calls where the loop was, so a test can replay the
  shelf rolls on a copy of the generator. The draws are unchanged by the move.
- Calling Bell draws all three relics, then obtains them, as StS puts all
  three on its screen before any is claimed. It no longer reads its
  RelicEffect stream.
- The curse tests' `hold_all_of_tier_except` now also leaves only `keep` in
  the pool, as a run that had drawn the others would. It had pushed relics
  into `relics` without `obtain_relic`, so the pools still held them and
  Calling Bell's test drew something else.
- `Chest.MatryoshkaDoesNotChangeWhatTheChestItselfRolls` asserted the chest's
  relic was the same with or without a charge. That is no longer StS's
  behaviour, so it now asserts the gold and the tier, and that when the two
  share a tier Matryoshka took the relic the chest would have had.

**Tests.** None depends on which relic a draw produced: each sets the pools
it needs, or asserts what holds for every seed. C++ 1630/1630 (21 new tests,
2 of them replacing the two removed; net +19), pytest 209/209.

1. `RelicState.ObtainingARelicTakesItOutOfItsPool` (P2), and
   `Bottles.ABottleThatCannotSpawnIsConsumed`, which replace the two tests of
   the old exclusion.
2. `RelicPools`: `StartFillsEachPoolWithItsTiersRelics` (a permutation of the
   tier, over 20 seeds) and `EachPoolIsShuffledOnItsOwnGenerator` (P4, against
   the same shuffle computed in the test).
3. `RelicPools`: `AFrontDrawPopsTheFirstRelic`, `ABackDrawPopsTheLastRelic`,
   `TheBossPoolPopsItsFrontFromEitherEnd`,
   `AnEmptyPoolFallsThroughToTheNextPoolsFront` (from both ends),
   `AnEmptyRareOrBossPoolGivesNothing` (P3).
4. `RelicPools`: `ARelicThatCannotSpawnIsConsumedAndTheDrawRetriesFromTheBack`,
   `TheCourierDrawnForAShopShelfIsConsumed`,
   `TheScreenlessDrawConsumesWhatItPassesOver`,
   `TheNonCampfireDrawConsumesWhatItPassesOver`.
5. `RelicPools`: `TheShopShelvesComeFromThePoolsBacks` (and stay out of the
   pools after the shop), `AShelfRelicThatFellThroughIsPricedByItsOwnTier`,
   `TheShopRollsRelicTiersAt48_34_18` (every roll 0–99),
   `TheShopShelvesRollTheShopsOwnTierOdds` (the replay, over 100 seeds).
6. `RelicPools`: `AnElitesRelicLeavesThePoolEvenWhenSmoked`,
   `MatryoshkaPopsBeforeTheChest`,
   `CallingBellDrawsEachPoolsFrontPastTheScreenRelics`.
7. `BigFish.TheBoxsRelicIsDrawnPastTheScreenRelics`, over floors 1–15.

The replay test (5) holds on every seed. Whether it can catch the shop
using the elite's odds depends on the rolls, because the two tables differ
only at rolls 48, 49 and 82. Its 200 shelves reach one on this platform; the
mutation below confirms it. Test 7 is the same: the box's tier is rolled,
and a rare roll cannot show the redraw, since no rare relic opens a screen.

**Mutation checks, all caught** (the tests that failed in brackets): a front
draw taking the back (11); a boss back draw taking the back (1); a
fallthrough keeping the caller's end (1); an empty common pool, or an empty
uncommon pool, giving nothing (1; 3); a relic that cannot spawn put back (3);
the spawn retry taking the front (1); no screenless redraw (4); no
noncampfire redraw (2); `obtain_relic` leaving the pool (2); the pools not
shuffled (1); every pool on one generator (1); the shelves from the front
(1); a shelf priced by its rolled tier (1); the shelves at the elite's odds
(1, the replay); the shop table at 50/33/17 (1); the chest popping before
Matryoshka (1); a smoked elite drawing nothing (1); Black Star's relic, Calling
Bell's relics or the event relics without their redraw (1; 2; 1).

**The questions as they were put** (ruled above):

- **P1. The shop's relic tier odds.** The decompiled `ShopScreen.rollRelicTier`
  and `sts_lightspeed` both give 48/34/18. wiki.gg's Merchant page gives
  50/33/17, the figure its Relics page gives for "most sources".
  Recommended: 48/34/18, fixed in this batch. The decompiled code is the game,
  a second source agrees, and it is the same loop the pool changes.
- **P2. Held relics and the pools.** In StS every tier relic a run holds came
  out of a pop, so the pools and the held relics never overlap; no Act 1
  source grants a tier relic any other way. A test that calls `obtain_relic`
  by hand does create an overlap, and a later draw could return a held relic
  that `obtain_relic` then refuses. Recommended: `obtain_relic` takes the
  relic out of its pool. In a real run that removes nothing, so it does not
  change parity.
- **P3. Circlet and Red Circlet.** relic.h leaves both out of the vocabulary
  because StS awards them "only when every relic is already collected". With
  popping, a rare draw reaches Circlet once the 28 rare relics have left the
  pool, collected or not. Recommended: keep returning nothing for an exhausted
  rare or boss tier, as now, and correct relic.h's reason. A run must pop all
  28 rare relics in Act 1 first, and rare draws need a rare tier roll (17% or
  18%) or the uncommon pool empty.
- **P4. The shuffle's stream.** Recommended: append `RngStream::RelicPool`
  and seed one generator per tier, `make_stream(run_seed, RelicPool, tier)`,
  as StS seeds one `java.util.Random` per pool. Each tier's order then does not
  depend on the others' sizes. `std::shuffle`, as the draw pile uses (its
  cross-platform caveat is #10).

**Found on the way: The Courier's restock is not built** (task #67). §7
counts The Courier as wired under shop pricing, and only its discount is.
`StoreRelic.purchaseRelic` restocks a bought relic from the back of a pool,
on a shop tier roll, and the cards and potions restock too (wiki.gg Merchant:
"all cards, relics, and potions sold restock when bought"; "Shop Relics are
NOT restocked"). It needs this section's back draw and a shop generator that
continues after the shop is made. Built in §6.33.

### 6.33 The Courier's restock, and shop prices (tasks #67, #68)

**Status: agreed and built, 2026-11-27.** Rob ruled C1–C3 as recommended:
#68 is fixed in this batch, removal with both discount relics is base × 0.5,
and the restock continues the floor's Shop generator. Rob placed #67 after
#22 and before Neow (2026-11-25). #68 was found while sourcing it.

**Sources.** Decompiled `shop/ShopScreen` (`init`, `initCards`, `initRelics`,
`initPotions`, `applyDiscount`, `purchaseCard`, `setPrice`, `getNewPrice`,
`rollRelicTier`), `shop/StoreRelic.purchaseRelic`,
`shop/StorePotion.purchasePotion`, `relics/Courier`, `rooms/ShopRoom`,
`rooms/AbstractRoom.getCardRarity`, `dungeons/AbstractDungeon`
(`getCardFromPool`, `getColorlessCardFromPool`, `rollRarity`), `dungeons/
Exordium` (`colorlessRareChance = 0.3f`). `sts_lightspeed` `Shop.cpp`
(`buyCard`, `buyPotion`, `buyRelic`, `getNewCardPrice`, `getNewPrice`,
`getRemoveCost`, `applyDiscount`). wiki.gg Merchant, checked 2026-11-27.

**What the engine does today.** Only The Courier's discount is built.
`buy_card`, `buy_relic` and `buy_potion` mark a slot sold, and nothing
restocks it. §7 counts the relic as wired because its id is referenced.

**What StS does: the restock.** With The Courier held, every card, relic and
potion bought is replaced in the same slot at once. The removal service is
not. The new item is never on sale.

- **Class card** (`purchaseCard`): rarity `rollRarity()`, the shop's own
  roll (base 9 rare, 37 uncommon, with the rarity counter added). It reads the
  counter and does not move it, because `ShopRoom.getCardRarity` passes
  `useAlternation = false`. The card is `getCardFromPool(rarity, type of the
  card bought, false)`: same type, uniform over that rarity's pool, with no
  check against the other shelf cards. A common Power falls through to
  uncommon, as `generate_shop`'s promotion does. Then the Eggs preview it, and
  `setPrice` prices it as `(int)(rarity price × merchantRng(0.9, 1.1) × 0.8 ×
  0.5 if Membership Card)`: one truncation, after every factor.
- **Colorless card:** rare if `merchantRng.random() < 0.3`, else uncommon,
  whichever slot it was. So a slot that sold an uncommon can restock a rare.
  The card is from that colorless pool, the Eggs preview it, and `setPrice`
  prices it as above with the 1.2 markup.
- **Relic** (`purchaseRelic`): `returnRandomRelicEnd(rollRelicTier())`, so
  the back of a common, uncommon or rare pool at 48/34/18. A bought Shop
  relic is never replaced by another Shop relic (wiki.gg: "Shop Relics are NOT
  restocked"). The draw repeats while it gives Old Coin, Smiling Mask, Maw
  Bank or The Courier. `canSpawn` already refuses those four in a shop, so the
  loop never repeats. The price is `getNewPrice`: round(tier price ×
  merchantRng(0.95, 1.05)), then round(× 0.8), then round(× 0.5) if Membership
  Card is held.
- **Potion** (`purchasePotion`): `returnRandomPotion()`, priced by
  `getNewPrice` as a relic is.
- The draw order per restock: rarity or tier, then the item, then the price
  jitter.

**What StS does: shop prices, and where ours differ** (#68). These apply
with or without The Courier.

- **P-a. A relic's or potion's price rounds.** `initRelics` and `initPotions`
  set `MathUtils.round(price × merchantRng(0.95, 1.05))`, and
  `sts_lightspeed` uses `std::round`. wiki.gg's ranges agree: relics 143–158,
  238–263 and 285–315, potions 48–53, 71–79 and 95–105. The engine truncates
  (142–157, 237–262, …), so about half of all relic and potion prices are one
  gold low. Card prices truncate in StS too (`(int)tmpPrice`), and ours
  match.
- **P-b. Each discount rounds separately.** `init` calls `applyDiscount(0.8)`
  for The Courier and then `applyDiscount(0.5)` for Membership Card. Each
  sets every price to `MathUtils.round(price × factor)`. The engine rounds
  once, on price × 0.4. With both relics held, a price of 71 is 29 in StS
  (57, then 28.5 rounds to 29) and 28 here.
- **P-c. The sale halves before the discounts.** `initCards` halves the sale
  card, then `init` discounts. The engine discounts first and halves after.
  With The Courier held, a card at 77 is 30 in StS (38, then 30.4) and 31 here
  (62, then 31).
- **P-d. Card removal takes only the last discount.** `applyDiscount`
  recomputes removal from the base each time (`round(purgeCost × factor)`),
  so with both relics held removal costs base × 0.5, not × 0.4: 38 at the
  first removal, not 30. Smiling Mask still pins it at 50. `sts_lightspeed`'s
  `getRemoveCost` multiplies both (× 0.4), and wiki.gg says only that the two
  relics "reduce prices by a total 60%" without naming removal (C2).
  `purgeCard` does compute base × 0.8 × 0.5 after a removal is bought, but
  that price is never paid: it sets `purgeAvailable` false for the rest of
  the shop, and the next shop's `init` recomputes removal from the base as
  above. That branch is probably where `sts_lightspeed`'s × 0.4 comes from.
- **P-e. Buying Membership Card in a shop discounts the rest of it.**
  `purchaseRelic` calls `applyDiscount(0.5, true)`: every price on the shelf
  becomes round(price × 0.5), and removal round(base × 0.5) (50 with Smiling
  Mask). The engine fixes prices when the shop is made, so a Membership Card
  bought there changes nothing until the next shop. It is a Shop relic, so
  the third shelf can stock it. A removal already bought in that shop stays
  bought: the new removal price is set, and `purgeAvailable` stays false.
  `purchaseRelic` also pins removal at 50 when the relic bought is Smiling
  Mask, which cannot happen: `canSpawn` keeps Smiling Mask off a shop shelf.

**`sts_lightspeed` is not a second source for the restock.** Its
`getNewPrice` replaces the base price with the rounded jitter (so a restocked
relic or potion costs about 1) and throws the discounts away, its
`getNewCardPrice` tests The Courier twice and never Membership Card, and its
class-card restock ignores the bought card's type. The decompiled code is the
source here.

**As built** (2026-11-27).

- **One shop generator per floor, continued.** `shop_rng_for_floor()`, as
  `card_rng_for_floor()` and `potion_rng_for_floor()`: `generate_shop` draws
  from it, and so does every restock after (C3). The opening shelf's draws
  are unchanged in number and order, so no shelf item moved.
- **Prices**, as pure functions in `run_state.h`. `gdx_round` is
  `MathUtils.round`. `shop_discount_for(price, courier, membership)`:
  round(× 0.8), then round(× 0.5). `removal_price_for(count, smiling_mask,
  courier, membership)`: 50 with Smiling Mask, else round(base × 0.5) with
  Membership Card, else round(base × 0.8) with The Courier, else the base
  (C2). `restock_card_price_for(rarity price, jitter, colorless, courier,
  membership)`: `setPrice`'s one truncation. The members `shop_discount` and
  `removal_price` pass the relics held. Relics and potions:
  `shop_relic_or_potion_price`, `shop_discount(round(base × jitter))`, for
  the opening shelf and a restock alike. Class cards: `(int)(base × jitter)`,
  the sale halves one of the five, then `shop_discount`. Colorless:
  `shop_discount((int)(base × jitter × 1.2))`. `shop_price_multiplier` and
  `discounted_price` are gone.
- **Membership Card bought in a shop** halves every shelf price, rounded, in
  `buy_relic` after `obtain_relic` and before the restock, and sets removal
  to `removal_price()` unless it was used in that shop. Every price, sold
  slots included, as `applyDiscount` does; the design said unsold ones, and
  the two differ only on a sold slot's price, which nothing reads.
- **Restock.** With The Courier held, `buy_card`, `buy_relic` and
  `buy_potion` call `restock_card(i)`, `restock_relic(i)` or
  `restock_potion(i)` in place of marking the slot sold. `buy_card` restocks
  before `add_card` and adds a copy of the card bought. The class card's
  rarity is `roll_shop_card_rarity`, lifted out of `generate_shop`. A relic
  restock that finds every pool empty marks the slot sold (StS would stock
  Circlet, which Act 1 cannot reach).
- **The observation.** No matches for `shop_cards`, `shop_relics` or
  `shop_potions` outside `run_state.{h,cc}` in `src/`, `bindings/` or
  `python/`: nothing outside the run state reads the shelves yet. When the
  shop slots of v2-obs-notes ("On Courier") are built, a restock changes
  their contents, as a human sees.

**Tests.** 24 new, 3 retired, 2 rewritten under their old names: C++
1630 → 1651. None depends on which item a draw produced: each asserts an
invariant over seeds, a replayed roll on a copy of the generator, a pure
function, or a constructed shelf or pool.

- Price arithmetic (`ShopDiscounts`): `NoRelicsMeansNoDiscount` and
  `TheCourierTakesTwentyPercent` rewritten on `shop_discount_for`;
  `MembershipCardHalvesPricesRoundingHalvesUp` and
  `BothDiscountsRoundOneAtATime` (71 → 29) replace
  `MembershipCardHalvesPrices`, `PricesRoundToNearestWithHalvesUp` and
  `MembershipCardAndCourierMultiplyToSixtyPercentOff`;
  `RemovalTakesOnlyTheLastDiscount`;
  `ARestockedCardIsTruncatedOnceAfterEveryFactor`;
  `EveryShelfPriceIsTheUndiscountedPriceDiscounted` (twin shops over 60
  seeds and three relic sets, the relics held without `obtain_relic` so both
  draw the same stock: every price is the bare price through
  `shop_discount_for`, the sale card included).
- P-a: `Shop.RelicAndPotionPricesFallInTheWikisRanges`, and
  `RelicPools.AShelfRelicThatFellThroughIsPricedByItsOwnTier` now 238–263.
- P-e: `BuyingMembershipCardHalvesTheRestOfTheShop`,
  `…WithTheCourierSetsRemovalFromItsBase` (38, not 30),
  `…LeavesAUsedRemovalUsed`, `…UnderSmilingMaskKeepsRemovalAtFifty`,
  `BuyingAnotherRelicChangesNoPrice`.
- The restock (`Courier`): `WithoutItABoughtSlotIsSold`;
  `ABoughtClassCardIsReplacedByOneOfTheSameTypeAtTheShopsOdds` (the rarity
  replayed, the counter set to 3 and unmoved);
  `ABoughtColorlessCardIsReplacedRareThirtyPercentOfRolls` (the roll
  replayed, both slots); `ARestockedCardIsPricedBySetPrice`;
  `ARestockedCardGoesThroughTheEggs`;
  `ABoughtRelicIsReplacedFromTheBackOfTheRolledTiersPool` (pools set by hand,
  every slot, the Shop pool untouched); `ARestockedRelicIsPricedByGetNewPrice`;
  `ARestockedPotionIsPricedByGetNewPrice`;
  `MembershipCardBoughtWithItPricesItsRestockWithBoth`;
  `ABoughtPotionIsReplacedFromThePotionPools`;
  `ARefusedPotionPurchaseRestocksNothing`;
  `RestocksContinueTheFloorsShopGenerator`; `RemovalIsNotRestocked`.

The planned "twin shops, one with a purchase, have equal shelves before it"
became `RestocksContinueTheFloorsShopGenerator`, which checks the property it
was for: the stocking advances the floor's generator rather than a copy, and
each restock advances it again.

**Mutations** (scratchpad `sts22/mut67.py`, each applied alone, the suite
run without MaskOracle): 31, all detected, 30 by a failing test and M17 by
the suite crashing. M1 both discounts rounded once; M2 Membership Card's
discount first; M3 `gdx_round` truncates; M4 relic and potion jitter
truncated; M5 the sale halves after the discounts; M6 removal × 0.4 with both
relics; M7 removal takes The Courier's over Membership Card's; M8–M11
Membership Card bought mid-shop halves nothing, leaves removal, reopens a used
removal, or halves removal's current price; M12–M14 no card, relic or potion
restock; M15 the class restock ignores the bought type; M16 always common;
M17 no Power promotion (a common Power indexes an empty pool, SIGSEGV); M31
promotes to rare; M18 colorless rare at 50%; M19 colorless keeps the slot's
rarity; M20 a restocked sale card stays on sale; M21 no Eggs; M22 a restocked
card priced like the opening shelf; M23 relic restock from the front; M24 a
bought Shop relic restocks a Shop relic; M25 `generate_shop` on a copy of the
generator; M26–M28 a restock on a fresh generator; M29 the deck gets the
restocked card; M30 a restocked relic left sold.

M2 was missed on the first run. `EveryShelfPriceIsTheUndiscountedPriceDiscounted`
computes its expected prices with `shop_discount_for`, so a change inside that
function moves the expectation with it, and the literal cases were 100 and
71, which give the same price in either order. A price of 73 does not (29
with The Courier first, 30 with Membership Card first), and is now in
`BothDiscountsRoundOneAtATime`.

**Questions as put, ruled as recommended (Rob, 2026-11-27).**

- **C1. Fix the shop prices (#68) in this batch.** Recommended: yes. The
  restock's prices need the same discount steps, and the changes are in the
  same functions. P-a changes about half of all relic and potion prices by one
  gold, with or without any relic.
- **C2. Removal with both discount relics.** The decompiled code gives
  base × 0.5, because each `applyDiscount` recomputes removal from the base.
  `sts_lightspeed` gives base × 0.4, and wiki.gg's "a total 60%" is about
  prices in general. Recommended: × 0.5, the decompiled code.
- **C3. One stream for the restock.** StS spreads the restock over four
  generators: `merchantRng` for the prices, relic tier and colorless rarity,
  `cardRng` for the class rarity and colorless card, `potionRng` for the
  potion, and the unseeded `MathUtils` for the class card itself.
  `generate_shop` already puts every shop draw on the Shop stream, and an
  unseeded draw cannot exist in an engine that must replay from its seed
  (v2-spec §3.5). Recommended: the floor's Shop generator, continued.
