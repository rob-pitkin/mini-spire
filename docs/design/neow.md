# Neow (task #64)

**Status: agreed and built, 2026-11-27.** Rob ruled N1–N7 as recommended (2026-11-27):
the decompiled Max HP formula, an appended 19-action block, each StS generator
mapped to ours, no no-op draw, Tiny House's card reward and Calling Bell's
hidden roll in this batch with #55 as its own commit after, the observation
block recorded for #9, and the starting gold fixed first as its own commit
(#69). Rob placed #64 after #67 (2026-11-25). v2-spec §4.4 specified Neow from
`sts_lightspeed` and wiki.gg; this doc re-sources it from the decompiled game,
which corrects §4.4 in four places (§4 below).

Neow is what makes boss relics, Neow's Lament, Calling Bell, Cursed Key,
Tiny House and Black Star's floor-0 case reachable at all (v2-spec §9: Neow's
slot 3 is the only boss-relic source in an Act 1 run).

## 1. Sources

Decompiled `neow/NeowEvent` (`blessing`, `miniBlessing`, `buttonEffect`,
`update`), `neow/NeowReward` (both constructors, `getRewardOptions`,
`getRewardDrawbackOptions`, `activate`, `update`, `getRewardCards`,
`getColorlessRewardCards`, `rollRarity`, `getCard`), `neow/NeowRoom`,
`relics/NeowsLament`, `relics/TinyHouse.onEquip`, `relics/CallingBell.update`,
`screens/CardRewardScreen.open`, `screens/CombatRewardScreen.setupItemReward`,
`dungeons/AbstractDungeon` (`transformCard`,
`returnTrulyRandomCardFromAvailable`, `getCard(rarity, rng)`,
`getColorlessCardFromPool`, `getCardWithoutRng`, `returnRandomCurse`),
`helpers/CardLibrary.getCurse`, `helpers/PotionHelper.getRandomPotion`,
`cards/CardGroup` (`getPurgeableCards`, `getUpgradableCards`),
`core/AbstractCreature` (`increaseMaxHp`, `decreaseMaxHealth`). wiki.gg Neow,
checked 2026-11-27. Fetched copies are in the session scratchpad (`neow/`).

## 2. What StS does

### 2.1 The four blessings

`blessing()` seeds `NeowEvent.rng = new Random(Settings.seed)` and builds four
`NeowReward`s, one per category, in order. Each constructor first sets
`hp_bonus = (int)(maxHealth × 0.1f)`, then picks uniformly from its category's
list on `NeowEvent.rng`.

| slot | drawback | bonus list |
|---|---|---|
| 0 | none | Three cards (choose 1) · One random rare card · Remove a card · Upgrade a card · Transform a card · Random colorless (choose 1) — **6** |
| 1 | none | Three potions · Random common relic · Max HP + `hp_bonus` · Neow's Lament · 100 gold — **5** |
| 2 | one of 4, picked first | Rare colorless (choose 1) · Remove two · Rare relic · Three rare cards (choose 1) · 250 gold · Transform two · Max HP + `2 × hp_bonus` — **7**, less one per drawback below |
| 3 | none (the bonus loses the starter relic itself) | Boss relic — **1** |

Slot 2's drawback is one of: lose `hp_bonus` Max HP, lose all gold, obtain a
curse, take `currentHealth / 10 × 3` damage. It removes one bonus from the list
before the pick: obtain a curse removes Remove two, lose all gold removes 250
gold, lose Max HP removes the Max HP gain. Taking damage removes nothing. So
slot 2 draws from 6, 6, 6 or 7 bonuses, 25 pairs in all.

The 19 bonuses are disjoint across slots, so a bonus names its slot.

Slot 3's pick is from a one-item list: this is the "no-op" `r.random(0, 0)`
v2-spec §3.5 and §15 describe (N4).

The two-blessing screen (`miniBlessing`, for a player who has not reached the
Act 1 boss) is out of scope: v2-spec §8 rules four always.

### 2.2 Choosing one

`buttonEffect` calls `activate()` on the chosen reward. `activate` applies the
**drawback first, then the bonus**:

- **Lose Max HP:** `decreaseMaxHealth(hp_bonus)` (current HP clamps only above
  the new maximum).
- **Lose all gold:** `loseGold(gold)`.
- **Take damage:** `damage(currentHealth / 10 × 3, HP_LOSS)`, recomputed at
  activation, which is the label's number since HP has not changed.
- **Obtain a curse:** sets a flag; `update()` obtains the curse on the next
  frame, after the bonus has opened any screen. The curse is
  `CardLibrary.getCurse()`: uniform on `cardRng` over every curse except
  Ascender's Bane, Necronomicurse, Curse of the Bell and Pride, which is the
  engine's 10-card `CURSE_POOL`.

The order is visible. Take damage with the Max HP gain: 80 → 56 HP, then +16
Max HP heals 16, so 72/96. Bonus first would be 96/96, then 27 damage, 69/96.

Then the bonus:

| bonus | effect | draws on |
|---|---|---|
| Three cards | a card reward of 3: each card's rarity is uncommon 33% of the time (`randomBoolean(0.33f)`), else common, **never rare**; then uniform over that rarity's pool, redrawn while it repeats a card already offered | `NeowEvent.rng` |
| Three rare cards | the same, every rarity set to rare (the 0.33 roll is still drawn) | `NeowEvent.rng` |
| Random colorless | a card reward of 3 colorless, the 0.33 roll drawn and a common promoted to uncommon, so **always uncommon** | roll on `NeowEvent.rng`, card on `cardRng` |
| Rare colorless | the same, rare | as above |
| One random rare card | `getCard(RARE, NeowEvent.rng)`, obtained | `NeowEvent.rng` |
| Remove a card / Remove two | grid select of 1 / 2 over `getPurgeableCards`, not cancellable | — |
| Upgrade a card | grid select of 1 over `getUpgradableCards` | — |
| Transform a card / Transform two | grid select of 1 / 2 over `getPurgeableCards`; `transformCard(c, false, NeowEvent.rng)`: no upgrade, a uniform card from the class pools other than `c` | `NeowEvent.rng` |
| Three potions | 3 × `getRandomPotion()`, uniform over every potion with no rarity roll, onto `combatRewardScreen` (see §2.3) | `potionRng` |
| Random common relic / Rare relic | `returnRandomRelic(tier)`: the front of the pool, no screenless redraw | the pools |
| Boss relic | `loseRelic(relics.get(0))`, the starter relic, **then** `returnRandomRelic(BOSS)` | the boss pool |
| Neow's Lament | the relic | — |
| Max HP + `hp_bonus` / + `2 × hp_bonus` | `increaseMaxHp(n, true)`, which heals `n` | — |
| 100 / 250 gold | `gainGold` | — |

All card rewards are `cardRewardScreen.open(cards, null, …)`, which sets
`skippable = true`. None reads or moves the card rarity counter.

Losing Burning Blood before the boss draw is why Black Blood never spawns
(`canSpawn` is `hasRelic("Burning Blood")`), as `relic.h` records.

### 2.3 The room's reward screen rolls a card reward

`CombatRewardScreen.open()` calls `setupItemReward`, which appends a card reward
unless the room is a treasure or rest room or its event sets
`noCardsInRewards`. `NeowEvent` never sets it. `NeowRoom` keeps
`AbstractRoom`'s card odds, 3 rare and 37 uncommon, with the rarity counter
read and moved. Three things open that screen at Neow:

- **Three potions** opens it, then removes the card reward: rolled, moving the
  counter and `cardRng`, and never shown.
- **Calling Bell** (a boss relic, so reachable only from slot 3) opens it, then
  clears it for its three relics: the same hidden roll.
- **Tiny House** (also only from slot 3) opens it and keeps it: a real card
  reward at 3/37, on top of its upgrade, 5 Max HP, 50 gold and potion. This is
  the half `run_state.cc` records as missing (relic-effects.md §7).

The engine already models this pattern for Cauldron, at a shop's odds
(`roll_card_reward(RewardSource::Shop)`, rolled then removed).

### 2.4 Neow's Lament

`counter = 3`. `atBattleStart`, while the counter is above 0: decrement it, set
every monster's `currentHealth` to 1 (max HP untouched), and at 0 set the
counter to −2 and mark the relic used up. So the next three combats, of any
kind, start with every enemy at 1 HP. Monsters spawned later in a fight are not
touched.

### 2.5 After the blessing

Neow's room ends once the blessing's screens close: the grid select, the card
reward, the potion rewards, and any screen the bonus's relic opens (Astrolabe,
Empty Cage, Calling Bell, Tiny House). Then the map opens at floor 0.

## 3. What wiki.gg says

Agrees with §2 on the tiers, the three drawback exclusions, the damage formula
and the Ironclad's numbers (+8, +16, −8). Silent on order, rarity and
skippability. It gives the Silent +6 / +12 for the gains and −7 for the loss.
The code computes all three from one `hp_bonus`, `(int)(70 × 0.1f) = 7`, so
the wiki's Silent row contradicts itself and the code (N1).

## 4. Where v2-spec §4.4 is wrong or incomplete

- **Max HP amounts are a percentage, not flat values.** §4.4 rules "implement
  the flat values" from the wiki, and correction #12 in §15 calls the
  percentage a coincidence that holds only for the Ironclad. The game computes
  `(int)(maxHealth × 0.1f)` (N1).
- **The no-op draw cannot desynchronise anything here.** §3.5 and §15 say every
  later Neow-stream draw desynchronises if it is skipped. That holds for a
  bit-exact port of `java.util.Random`. Our streams are `mt19937` seeded by
  splitmix, so no draw lines up with StS's anyway (N4).
- **The card blessings' rarities.** §4.4's tier table says "choose 1 of 3
  cards" and "uncommon colorless" without the rule: the three cards are
  common or uncommon at 67/33 and never rare, and both colorless blessings are
  a fixed rarity.
- **Order and timing.** §4.4 does not say the drawback applies first, or that
  the curse comes after the bonus's screen opens.

## 5. Engine design, as built (2026-11-27)

- **The pure half, `src/neow.{h,cc}`.** `NeowBonus` (19, the action block's
  order, append only), `NeowDrawback`, `NeowBlessing`, `neow_slot`,
  `neow_bonus_options(slot, drawback)`, `roll_neow_blessings(rng)`,
  `neow_hp_bonus(max_hp)` = `(int)(max_hp × 0.1f)` and `neow_damage(hp)` =
  `hp / 10 × 3`.
- **Start.** `RunState::start` ends in `Phase::Neow` with
  `neow_blessings` rolled on `neow_rng`, a new `RngStream::Neow` (appended)
  kept for the room, since a transform draws when its deck choice resolves.
- **Choosing.** `choose_neow_blessing(NeowBonus)`: refused outside
  `Phase::Neow`, for a bonus not on offer, and once one is taken
  (`neow_blessings` is emptied). The drawback, then the bonus, then the
  curse, through the existing paths: `lose_max_hp`, `lose_gold`,
  `take_event_damage(…, HpLoss)`, `gain_max_hp`, `gain_gold`, `add_card`,
  `draw_relic(tier)` (the front) and `obtain_relic`, `offer_potion_rewards`
  with `any_potion` on the floor's potion stream, `queue_card_reward`.
  `hp_bonus` is read at the choice; Max HP cannot change between the roll and
  the choice, so it is the rolled number. A new `lose_relic` takes Burning
  Blood off before the boss draw.
- **Card rewards.** `roll_neow_card_reward(rare_only)` and
  `roll_neow_colorless_reward(rare_only)`: the 0.33 roll on `neow_rng` for
  every card, drawn without replacement where StS redraws a repeat (the same
  distribution, a fixed draw count). Class cards on `neow_rng`, colorless on
  `card_rng_for_floor()`. No Egg preview, no counter.
- **Deck choices.** `PendingDeckChoice` gains `neow` and `eligible_uids`.
  `queue_neow_deck_choice(purpose, picks)` records the eligible cards when it
  opens, and `choice_can_take` refuses any card not recorded, so the curse is
  in the deck and visible during Transform two, and not on its grid.
  `apply_neow_deck_change` removes, upgrades, or transforms without upgrading
  on `neow_rng`. Eligibility is a relic's (`getPurgeableCards`, bottled cards
  allowed); no card can be bottled on floor 0 anyway.
- **§2.3.** Three potions draws its potions, then
  `roll_card_reward(RewardSource::Event)` and discards it. `obtain_relic`'s
  Calling Bell case does the same before its three relics, and Tiny House's
  queues it. RewardSource::Event is the default 3/37 that NeowRoom keeps.
- **Neow's Lament.** `obtain_relic` sets its counter to 3
  (`kNeowsLamentCombats`); a `Hook::CombatStart` case in `action.cc`, beside
  Preserved Insect, sets each live enemy's HP to 1 while the counter is above
  0, counting it down, and sets −2 (`kNeowsLamentUsedUp`) at 0.
- **Ending.** `choose_neow_blessing` calls `leave_room` when no card reward is
  up; `leave_room` already waits for an open deck choice, and
  `skip_card_reward` reaches it when the last reward closes.
- **The map.** `available_paths()` is empty outside `Phase::Map`, and
  `choose_path` refuses outside it. The design named only `choose_path`;
  gating `available_paths` too keeps the set of legal moves the same as what
  `choose_path` accepts, which a mask built on it needs. Its only engine
  caller is `choose_path`.
- **Actions.** `ActionBlock::NeowBlessing`, 19 wide, appended after Decline:
  `kNeowBlessingBlock` = 8,613, `kTotalActions` 8,613 → 8,632, bound to
  Python. Combat refuses it, as it does every run block. No run dispatch
  exists yet (task #9), so nothing maps the block to `choose_neow_blessing`.
- **Observation.** Block 20 recorded in v2-spec §5.2 for task #9, not built.

## 6. Tests

35 new in `tests/test_neow.cc` and 2 in `tests/test_relic_state.cc`; 1 renamed
and inverted; C++ 1651 → 1688. None depends on which item a draw produced:
each tests a pure function, builds the blessing it needs, replays a roll on a
copy, or asserts an invariant over seeds.

- The pure half (`NeowBlessings`): the list sizes 6/5/7/1; every bonus in one
  slot; each drawback's exclusion; the HP formulas, 70 → 7 included;
  rolled blessings from their lists over 200 seeds; the action block.
- The screen (`Neow`): four blessings rolled on the Neow stream; the map shut
  until a blessing; a bonus not on offer refused; one blessing only; none
  outside Neow; a screen-free blessing opens the map.
- Drawbacks (`NeowDrawbacks`): drawback before bonus (72/96); lose Max HP;
  lose all gold; damage 24; the curse from `CURSE_POOL`; the curse not on
  Transform two's grid.
- Bonuses (`NeowBonuses`): both Max HP gains; both gold amounts; Neow's
  Lament at 3; the common and rare relics from their pools' fronts (a copy of
  the run shows which); the boss relic replacing Burning Blood; the rare card;
  three cards never rare, distinct, skippable, the first card's rarity from a
  replay of the 0.33 roll, the counter unmoved; three rare cards; both
  colorless rarities; which stream each draw is on; remove one and two;
  upgrade; transforms not upgraded and not the card replaced; Transform two
  replayed on Neow's generator; three potions and the hidden roll, replayed.
- Neow's Lament (`NeowsLament`): three fights at 1 HP with max HP untouched,
  the fourth at full, the counter 2, 1, −2.
- `RunLayerRelics.TinyHousePaysGoldMaxHpAPotionAndACardReward` (inverted),
  `TinyHousesCardRewardIsAnEventOddsReward`,
  `CallingBellRollsAHiddenCardReward`.

Changed: the layout tests (8,632, the last index the Neow block's, Decline
still 8,612); in `test_path_choice.cc`, the three whole-run walks leave Neow
by taking slot 1's blessing (`leave_neow`), the one-step tests stand on the
map at floor 0 (`on_the_map`), and two tests that moved twice without leaving
the room between now leave it by its real exit.

**Mutations** (scratchpad `sts22/mut64.py`, each applied alone, the suite run
without MaskOracle): 43, all caught. M1 the damage drawback after the bonus;
M2 a flat Max HP amount; M3 damage as 30%; M4 slot 2 able to roll no
drawback; M5–M7 each drawback keeping the bonus it rules out; M8 three cards
uncommon at 50%; M9 three cards rare; M10 three rare cards not rare; M11 the
uncommon colorless blessing rare; M12 no grid snapshot; M13 the curse before
the bonus; M14 Neow's transform upgrading; M15 it on the event stream; M16 the
boss blessing keeping Burning Blood; M17 the common relic from the back;
M18–M21 Neow's Lament with no charges, never running out, setting max HP,
spent at 0; M22 Tiny House without its card reward; M23 at shop odds; M24
Calling Bell without its hidden roll; M25 three potions without theirs; M26
three potions rarity-weighted; M27 the map open at Neow; M28 Neow never
ending; M29 a second blessing; M30 a blessing outside Neow; M31–M32 the Max HP
gains swapped; M33 remove two taking one; M34 upgrade opening a removal; M35
slot 3 rolling from slot 0; M36 the blessings on the event stream; M37 the rare
card from the uncommon pool; M38–M40 the colorless cards, the curse and the
class cards each on the wrong stream; M41 card rewards that repeat; M42 the
starting gold at 0 (#69); M43 lose all gold keeping one.

Not mutated: losing Burning Blood after the boss draw instead of before. It
changes nothing here, because the only relic it would let spawn, Black Blood,
is not in the vocabulary, so no test could tell the two apart.

## 7. Questions as put, ruled as recommended (Rob, 2026-11-27)

- **N1. Max HP amounts.** The decompiled game computes `(int)(max_hp × 0.1f)`,
  doubled for slot 2's gain. v2-spec §4.4 rules flat per-character values from
  the wiki, whose Silent row contradicts itself. For the Ironclad at 80 Max HP
  both give +8, +16 and −8. Recommended: the decompiled formula, and correct
  §4.4 and correction #12 in §15.
- **N2. The action.** An appended `NeowBlessing` block of 19, one per bonus,
  after Decline so no existing index moves: `kTotalActions` 8,613 → 8,632.
  Alternative: Neow as an event, its 19 bonuses as event option ids (56 → 75),
  which would also make it an event in the observation's event one-hot.
  Recommended: the dedicated block, since `Phase::Neow` is already its own
  phase and a blessing is a generated (bonus, drawback) pair, not a fixed
  option.
- **N3. Streams.** StS draws Neow on three generators, none unseeded:
  `NeowEvent.rng`, `cardRng` (colorless cards, the curse) and `potionRng` (the
  potions). Recommended: map each to ours, a new `RngStream::Neow` for
  `NeowEvent.rng`, and `card_rng_for_floor()` and `potion_rng_for_floor()` at
  floor 0 for the other two. Alternative: everything on `RngStream::Neow`, as
  C3 did for the shop, which had an unseeded draw to place.
- **N4. The no-op draw.** Recommended: no draw for slot 3's one-item pick, and
  correct v2-spec §3.5 and §15, which say skipping it desynchronises the
  stream.
- **N5. Scope.** Tiny House's card reward and Calling Bell's hidden roll
  (§2.3) become reachable with Neow and come from the same room rule.
  Recommended: in this batch. #55 (leaving a chest closed under Cursed Key) is
  marked "build with Neow". Recommended: its own commit straight after this
  one, since it is a different room with its own action and mask.
- **N7. Starting gold (found 2026-11-27, task #69).** `Ironclad.getLoadout`
  is `CharSelectInfo(…, 80, 80, 0, 99, 5, …)`: a run starts with **99** gold.
  `RunState` starts with 0 (`int gold = 0;`, and `start` does not set it), and
  no design doc or the README states a starting amount (no matches for
  "starting gold" or "99 gold" in `docs/design/` or the README). It changes
  every first shop, The Woman in Blue's `gold >= 50` gate on floor 1, and
  Neow's "lose all gold". Recommended: fix it as its own commit before Neow,
  since it is a separate parity bug that Neow's tests would otherwise build
  on.
- **N6. The observation.** A human sees the four blessings. Recommended:
  record a 23-float block in v2-spec §5 for task #9, 19 bonuses offered and
  slot 2's drawback one-hot of 4. The amounts follow from the player's HP and
  Max HP, already observed. Not built now, since no run observation exists.
