# What runs after the last enemy dies (#74)

**Status: agreed 2026-12-13 (Rob ruled on P1–P9, §7), and built (§10).**
D1 was fixed first (21f85c4). Drafting the classification (§9) found D4–D6
(§4), which are fixed with the rest.

When the last enemy dies, some actions are still queued: the rest of the card
that killed it, hook responses, cards waiting in the card queue. StS runs some
of these and drops the rest. Whatever runs can change state the run carries
out of the fight (HP, max HP, gold, potions, relic counters), and damage to the
player can turn a won fight into a lost one.

## 1. Sources

Decompiled StS (`aeubanks/sts`): `GameActionManager` (`clearPostCombatActions`,
`getNextAction`, `addToBottom`, `addToTop`, `clear`), `DamageAction`,
`AbstractGameAction`, `AbstractRoom` (`update`, `endTurn`, `endBattle`),
`AbstractMonster` (`die`, `updateDeathAnimation`), `AbstractPlayer` (`damage`,
`useCard`, `updateInput`), `AbstractCard.cardPlayable`, `UseCardAction`,
`DeathScreen`, `SharpHidePower`, `Burn`, `RegenPower`, `RegenAction`,
`Sundial`, `DrawCardAction`, `DamageRandomEnemyAction`, `LoseHPAction`,
`HealAction`, `GainBlockAction`.

The wiki (slaythespire.wiki.gg) is silent on almost all of this. The pages for
Burn, Stone Calendar and The Guardian say nothing about effects after the last
kill, with one exception, on the Stone Calendar page: "Stone Calendar triggers
before Combust, so no HP will be lost if the relic's damage ends the fight."
That agrees with S4 below. Everything else here rests on the decompiled code
alone.

## 2. What StS does

**S1. The filter.** When a damage action leaves every monster dying
(`areMonstersBasicallyDead`), it calls `clearPostCombatActions`. GitHub code
search lists 25 action classes that call it, including `DamageAction`,
`DamageAllEnemiesAction`, `LoseHPAction` and `PoisonLoseHpAction`.
`DamageRandomEnemyAction` (Juggernaut) does not call it itself, but it stages a
`DamageAction`, which does. The filter keeps four kinds of queued action and
removes the rest:

- `HealAction`;
- `GainBlockAction`;
- `UseCardAction` (moving a played card to its pile);
- any action whose `actionType` is `DAMAGE`. That includes `DamageAction`,
  `LoseHPAction` and `RegenAction`, whose type is `DAMAGE` although it heals.

Draws, energy, powers, discards, exhausts and card creation are removed. The
card queue is not touched.

**S2. What is kept still runs.** The fight ends only when the last monster's
death animation finishes (S5), and until then the action manager keeps
executing. New actions can still be queued: `addToBottom` and `addToTop` check
that the room is in combat, and it still is. `DamageAction` cancels a hit
whose source is dying or whose target is dead, unless the damage is THORNS.
THORNS damage lands whatever its source's state.

**S3. Queued cards.** `cardPlayable` returns false for every card once all
monsters are basically dead, so nothing in the card queue is played. The
exception is an end-of-turn card (Burn, Decay, Regret, Doubt, Shame). These
are queued with `dontTriggerOnUseCard`, and `getNextAction` plays a card with
that flag without asking `canUse`. Burn's `use` then queues THORNS damage to
the player, and Regret's queues a `LoseHPAction`.

**S4. The turn does not end.** `AbstractRoom.update` calls the player's
`updateInput` only while some monster is alive, and only `updateInput` sets
`isEndingTurn`. So after the last kill, `AbstractRoom.endTurn` never runs, and
neither do the `atEndOfTurn` powers (Combust, Regen), the end-of-turn discard
or the monsters' turn.

**S5. The fight ends when the death animation does.** `die()` sets a death
timer of 1.8 seconds, or 1.0 in Fast Mode. When it runs out,
`updateDeathAnimation` calls `endBattle`, which fires the victory relics
(Meat on the Bone, then `onVictory`) and then `actionManager.clear()`. That
drops whatever is still queued, the card queue included.

**S6. A death in that window is a loss.** `AbstractPlayer.damage` at 0 HP
tries Fairy in a Bottle and Lizard Tail, then sets `isDead` and opens the
`DeathScreen`, whose constructor sets `is_victory = false`.

## 3. What the engine does

**E1. The drain does not stop at a win.** `drain` (action.cc) has a terminal
short-circuit, but nothing inside a drain sets the outcome. All five writes to
`CombatState::outcome` are in turn_loop.cc: the two terminal checks, two resets
at combat start, and Smoke Bomb's escape in `use_potion`. I read each one, and
all of them run between drains. So every queued action runs, whatever its kind,
and the fight's outcome is decided afterwards. The player's death is checked
first (`check_character_terminal`).

#74 as first written said the opposite ("the engine's drain discards the whole
queue at a terminal outcome"). That came from reading the short-circuit without
checking where the outcome is set, and it is wrong.

**E2. Queued cards are dropped at a win.** `play_queued_cards` stops once the
fight is over and clears the queue. End-of-turn cards are dropped the same way:
`handle_end_turn` returns after Phase A if Stone Calendar's damage ended the
fight (curse-effects.md §3, pinned by
`EndOfTurnOrder.AFightWonBeforeTheEndOfTurnCardsPlayLeavesThemUnplayed`).

**E3. Precedent.** Smoke Bomb already takes this approach: StS's escape takes 2.5
seconds, during which queued actions still run, and the engine drains
everything before it ends the fight (turn_loop.cc, `use_potion`).

## 4. Divergences

Each one was checked with a probe program against the engine (scratchpad
`s74/probe.cc`) or by reading the code path.

**D1. Sharp Hide after a killing Attack.**
- **StS:** `useCard` calls `card.use` and then constructs the `UseCardAction`. The
  constructor calls `SharpHidePower.onUseCard`, which queues 3 THORNS damage to
  the player. All of this happens when the card is played, before any of its
  damage has landed. The kill keeps that damage (S1, DAMAGE type), and it lands
  (S2, THORNS).
- **Engine:** the hook runs after the card's damage and skips an enemy at 0 HP
  (action.cc, the Sharp Hide loop). Probe: a Strike kills the Guardian with the
  player at 3 HP. The engine returns Won with the player at 3 HP. StS takes the
  player to 0, which loses the run.
- **Cause:** this is my own bug from #8 step 3 (24ba462). bosses.md §2.3 says
  "whenever the player plays an Attack card", with no exception for a Guardian
  that dies, and no test covered a kill.
- **Fixed** 2026-12-13, ahead of the rest (P4). `UseCardAction`'s monster loop
  has no alive check, so the engine's hook dropped its `hp <= 0` skip. Tests:
  `TheGuardian.SharpHideHitsBackForTheKillingAttack` and
  `TheGuardian.AKillingAttackAtThreeHpLosesTheFight`, both of which fail with
  the skip put back.

**D2. End-of-turn cards after a Stone Calendar win.**
- **StS:** Stone Calendar's 52 damage at the end of turn 7 kills everything. The
  end-of-turn cards still play (S3): Burn 2 (Burn+ 4), Decay 2, Regret's HP
  loss, Doubt and Shame's debuffs. The turn then does not end (S4), so nothing
  in Phase C runs.
- **Engine:** none of them play (E2).
- **Effect:** HP is carried, and the damage can turn the win into a loss. Hexaghost
  fills the deck with Burns, so a turn-7 Stone Calendar win with Burns in hand
  can happen.
- **Origin:** curse-effects.md applied card-queue.md's "Fight end" rule to these
  cards. That rule is right for ordinary queued cards (S3) but not for these.

**D3. Actions StS removes still run in the engine.**
- **The known case:** a draw after the kill can reshuffle the discard pile, and
  Sundial counts the shuffle. Its counter is set only in `onEquip`, so it
  carries between fights. Probe: Pommel Strike kills the last enemy with an
  empty draw pile. The engine's Sundial goes from 0 to 1; StS's stays at 0,
  because the `DrawCardAction` was removed.
- **Not yet classified:** the engine has 52 action kinds (action_types.h). The
  others StS would remove (energy, powers, exhausts, card creation) change
  nothing I know of that a fight carries out, but I have not gone through all
  52 kinds, so this is not a claim that none do.

**D4. Spore Cloud on the last enemy's death.**
- **StS:** `SporeCloudPower.onDeath` returns at once when `isBattleEnding()`,
  and `die()` has already set the dying monster's `isDying`. So the last Fungi
  Beast applies no Vulnerable.
- **Engine:** CheckDeath fires the enemy's death hooks whatever is left alive,
  and turn_loop.cc's comment says so on purpose ("a Spore Cloud from the last
  enemy still lands"). Gremlin Horn already has the guard (CheckDeath withholds
  relic death hooks on the last kill).
- **Effect:** none that the run carries. The Vulnerable outlives the fight by
  nothing, and no post-win damage is an attack it could multiply.

**D5. Headbutt's choice after a kill.**
- **StS:** Headbutt's `DiscardPileToTopOfDeckAction` is CARD_MANIPULATION, so the
  kill removes it and no choice opens.
- **Engine:** probe (`s74/probe2.cc`): a Headbutt that kills the last enemy
  returns `Won` with its choice still active. Nothing acts on it, because the
  mask is all false and `apply_action` refuses once the outcome is set, but the
  last combat observation shows an open choice, and the queue parked behind it
  (Headbutt's own pile move) never runs.
- **Effect:** none that the run carries.

**D6. Feed's max HP lands after Sharp Hide's thorns.**
- **StS:** `FeedAction` raises max HP (and heals by the same amount) inside the
  action that kills, right after `damage()`. Sharp Hide's thorns were queued
  behind it at play time, so they land second. A player at 2 HP goes to 5, then
  back to 2, and wins.
- **Engine:** Feed's GainMaxHp is a late effect (ROB-91): it runs in a second
  drain after the card's whole queue, after the thorns. Probe (`s74/probe3.cc`):
  at 2 HP the thorns take the player to 0, `heal_player` refuses a dead player,
  and the fight is lost.
- **Cause:** the order has always been different, but before 21f85c4 the thorns
  were skipped on a killing card, so it could not show. Fixing D1 made it
  reachable: since 21f85c4, a killing Feed on the Guardian at 3 HP or less (and
  not enough block) loses a fight StS wins.
- **Related, no effect today:** Hand of Greed's gold has the same order
  (`GreedAction` adds it inside the killing action). It would matter with Bloody
  Idol, whose heal comes with the gold, but Bloody Idol is not in the engine
  (relic.h).
- **Checked and matching:** Reaper. `VampireDamageAllEnemiesAction` queues its
  `HealAction` with `addToBot`, behind the thorns, so a killing Reaper at 2 HP
  loses in StS too, as it does in the engine.

**Checked and matching:**
- Regen's heal after a Combust kill: `RegenAction` is DAMAGE-typed, so it is
  kept, and the engine heals too.
- Reaper's heal and every `LoseHp`: kept in both.
- A hit from an enemy that died mid-multi-hit: dropped in both (#73).
- Phase C after a Phase A win: skipped in both. The wiki's Combust note agrees.
- Ordinary queued cards after a win (Havoc, Double Tap replays): unplayed in
  both.
- Victory relics: fired after the queue in both (`RunState::end_combat`).
- A kill during the enemy turn: StS starts no new player turn (the
  `turnHasEnded` branch of `getNextAction` requires
  `!areMonstersBasicallyDead()`), and the engine returns after the enemy loop
  (turn_loop.cc, step 2g). A Combust kill in Phase C returns too (step 1, Phase
  C), so there is no next-turn draw in either.
- Gremlin Horn on the last kill: no energy or draw in either.

## 5. Not modelled: the end of the death animation

StS drops what is left when the death timer runs out (S5). Whether a kept
action runs therefore depends on how long the queued actions take to animate,
against 1.8 seconds, or 1.0 in Fast Mode. Fast Mode is a player setting, so StS
itself gives two answers. I have not worked out how many actions fit in the
window. A short queue (Sharp Hide's one hit, one or two Burns) will finish in
it. A hand of several Burns in Fast Mode might not.

The engine has no clock. The proposal assumes the window outlasts the queue,
as Smoke Bomb's drain already does (E3).

## 6. Options

**A. Model the filter (recommended).**
- **Classify the action kinds.** Each of the 52 is marked kept or removed,
  according to the StS action it stands for, not its name. `GainMaxHp` stands
  for part of Feed's `FeedAction` and `GainGold` for part of Hand of Greed's
  `GreedAction`, both DAMAGE-typed, so both are kept. `DrawCards` is removed.
  `CardPlayedHook` stands for `UseCardAction`'s constructor, which StS ran when
  the card was played, so it is kept. The table goes in this doc for review
  before any code, and a `static_assert` over the enum forces any new kind to be
  classified.
- **Filter at the kill.** When an action leaves every enemy dead, the rest of
  the queue, the staged-top actions and any suspended queue are filtered to the
  kept kinds. They run, and then the terminal checks decide the outcome.
  (Refined in §9.2: StS filters after every damage action that finishes while
  all monsters are dying, not only the killing one.)
- **Play end-of-turn cards after a win (D2).** The card queue plays entries
  flagged `end_of_turn` and drops the rest. Phase C still does not run.
- **Sharp Hide fires for a Guardian that died during the card (D1).**
- **Cost and benefit:** the most work, since the table covers 52 kinds. Every
  action kind added later has to be classified, so a new kind cannot bring
  back D3 unnoticed.

**B. Fix the three cases.**
- **What it does:** D1 and D2 as in A, and for D3, draws (and so shuffles) do
  nothing once every enemy is dead.
- **Cost and benefit:** less work, but it leaves the other 51 kinds running as
  they do now. It also relies on the case list being complete, and §4 D3 says
  it may not be.

Under both options D1's fix is the same and small.

## 7. Questions for Rob

- **P1.** A or B? I recommend A, under the parity rule.
  **Ruled (Rob, 2026-12-13): A.**
- **P2.** Assume the death animation outlasts the queue (§5)? I recommend
  assuming it, as Smoke Bomb does. **Ruled: assume it.**
- **P3.** D2 reverses a written design (curse-effects.md §3) and an existing
  test. May I reverse both? **Ruled: yes.**
- **P4.** D1 is a bug in committed code. Should it be fixed now, as its own commit
  before the rest of #74, or with the rest? **Ruled: now.** Done (§4 D1).

Raised by the classification (§9), 2026-12-13:

- **P5.** Agree the classification in §9.3, and its rule that an engine action
  standing for a direct StS call (not a queued action) is kept?
  **Ruled (Rob, 2026-12-13): approved.**
- **P6.** ExhaustCard and DiscardCard are mixed (§9.4). I recommend a
  `uses_card` flag on `Action`, set by the three pile moves, over splitting the
  kinds. And GainBlock's two removed cases (Entrench, Second Wind) left as kept,
  because they can never be waiting at a kill? **Ruled: agreed, as
  recommended.**
- **P7.** Filter after every clearing action while every enemy is dead, as StS
  does (§9.1, R1), or only once, at the kill? I recommend every time.
  **Ruled: every time.**
- **P8.** D6: Feed's max HP and Hand of Greed's gold move into the killing hit.
  The DealDamage executor stages them at the top when its hit kills, as
  `FeedAction` and `GreedAction` do. This takes those two out of ROB-91's late
  drain (Reaper's heal stays there, which matches StS). I recommend doing it in
  #74, since 21f85c4 made the divergence reachable. **Ruled: yes, in #74.**
- **P9.** D4: give Spore Cloud StS's battle-ending guard? I recommend yes: one
  condition and a test, and it lets the turn_loop.cc comment stop claiming the
  opposite. **Ruled: yes.**

## 8. Tests (planned)

§9.5 adds the tests for R1–R4 and D5–D6. D1's tests are written (§4 D1).

- **D1:** a Strike that kills the Guardian still takes the player's 3 HP. At
  3 HP the fight is lost.
- **D2:** a Stone Calendar win with Burn in hand costs 2 HP; with Regret, its HP
  loss; at 2 HP with a Burn, the fight is lost.
- **D3:** Pommel Strike killing the last enemy over an empty draw pile leaves
  Sundial's counter alone.
- **Under A:** a test per kept kind showing it still runs after the kill (Feed's
  max HP, Hand of Greed's gold, Reaper's heal), and the `static_assert` that every
  kind is classified.
- Each test mutation-checked.

## 9. The classification (draft for review, 2026-12-13)

### 9.1 When StS filters, more exactly

§2 S1 said the filter runs "when the last monster dies". It runs more often
than that. `DamageAction`, `LoseHPAction` and the other 23 callers end with:

```java
if (AbstractDungeon.getCurrRoom().monsters.areMonstersBasicallyDead()) {
    AbstractDungeon.actionManager.clearPostCombatActions();
}
```

So every one of them that finishes while all monsters are dying filters the
queue again, not only the one that killed. Three consequences:

- What `damage()` queued during the hit (an `addToTop` from a death or damage
  hook) is in the queue when the filter runs, so it is filtered too.
- An action queued after a filter is not removed until another of these
  actions finishes. Feed's exhaust triggering Dark Embrace's draw is an
  example: the draw is queued by the kept `UseCardAction`, after the kill's
  filter, and it runs.
- `clearPostCombatActions` iterates `actions` only. The card queue is never
  filtered.

### 9.2 The engine's rule (proposed)

- **R1.** In `drain`, after an action of a *clearing* kind has executed and its
  staged-top actions are in place: if no enemy has HP above 0, remove every
  queued action whose kind is classified *removed*. An escaped enemy has HP 0,
  which matches `isEscaping` counting as basically dead.
- **R2.** The clearing kinds are the engine's stand-ins for the 25 callers:
  DealDamage, DealFixedDamage, DamageAllEnemies, DamageRandomEnemy,
  DamageRandomEnemyAttack, LoseHp and TickBombs (The Bomb's
  `DamageAllEnemiesAction`). That is 7.
- **R3.** When CardPlayedHook runs with no enemy above 0 HP, the actions it
  queues pass through the same filter. StS ran these hooks (`onUseCard`,
  `onPlayCard`) when the card was played, so what they queued was already
  waiting when the kill's filter ran. The engine runs them after the card's
  damage, so without R3 they would escape the filter. This is D1's timing
  question again. Example: Ink Bottle's 10th card is a Strike that kills. StS
  removes the bottle's `DrawCardAction`; without R3 the engine draws, and a
  reshuffle would move Sundial. R3 keeps the counter changes themselves, which
  are direct calls in StS and run inside CardPlayedHook either way. No Act 1
  relic or power uses `onAfterUseCard`, the one card-played hook StS runs later
  (code search: Beat of Death, Rebound, Slow, Time Maze and Time Warp only).
- **R4.** The card queue keeps its current rule for ordinary entries (dropped
  once the fight is over). Entries with `end_of_turn` set are played (D2).
  As built, the ordinary half needs no code: the outcome is set before the
  card queue is read again, except in Phase B, when only end-of-turn entries
  are waiting. A `cardPlayable` check in `resolve_queued_play` was tried and
  removed, because no path reached it.
- **Suspended queues need nothing extra.** A paused choice parks the rest of
  its queue in `suspended_queue`, and `resolve_choice` resumes it through
  `drain`, so R1 applies there too. No kill can happen while a queue is
  parked.

### 9.3 The 52 kinds

Types are each StS class's `actionType` field, read from the class
(`s74/acts/`); "none" means it sets none and the default is null. Kept means
`HealAction`, `GainBlockAction`, `UseCardAction` or DAMAGE type.

An engine action that stands for a *direct* StS call (one that is not queued,
like `increaseMaxHp` inside Fruit Juice) is classified kept. In StS such a
change either already happened before the kill or happens inside a kept
action, and either way no filter can remove it.

"Matters" says whether running or dropping the kind after the last kill can
change anything the run carries (HP, max HP, gold, potions, relic counters) or
the outcome. Rows marked "no" can still be wrong for parity, but nothing
outside the fight can see the difference.

| # | Kind | Stands for in StS (type) | After the last kill | Matters |
|---|---|---|---|---|
| 1 | DealDamage | `DamageAction`; the hits of `FeedAction`, `GreedAction`, Fiend Fire, Whirlwind; enemy attacks (DAMAGE) | kept, clears | yes |
| 2 | DealFixedDamage | `DamageAction` with THORNS: Flame Barrier, Thorns, Sharp Hide, Burn, Decay, Fire Potion, Sadistic Nature (DAMAGE) | kept, clears | yes |
| 3 | DamageAllEnemies | `DamageAllEnemiesAction`: Combust, Fire Breathing, Mercury Hourglass, Letter Opener, Explosive Potion (DAMAGE) | kept, clears | no |
| 4 | DamageRandomEnemy | `DamageRandomEnemyAction`, Juggernaut (DAMAGE) | kept, clears | no |
| 5 | DamageRandomEnemyAttack | `SwordBoomerangAction` (DAMAGE) | kept, clears | no |
| 6 | LoseHp | `LoseHPAction`: Hemokinesis, Offering, Bloodletting, Combust, Brutality, Pain, Regret, Blue Candle (DAMAGE) | kept, clears | yes |
| 7 | GainBlock | `GainBlockAction` (BLOCK, kept by class). Two exceptions: Entrench is `DoubleYourBlockAction` and Second Wind `BlockPerNonAttackAction`, both BLOCK but not `GainBlockAction`, so removed (§9.4) | kept | yes (absorbs post-win damage) |
| 8 | GainEnergy | `GainEnergyAction` (none) | removed | no |
| 9 | DrawCards | `DrawCardAction` (DRAW) | removed | yes (a reshuffle moves Sundial) |
| 10 | ApplyDebuff | `ApplyPowerAction` (POWER) | removed | no |
| 11 | ApplyPower | `ApplyPowerAction` (POWER) | removed | no |
| 12 | RemovePower | `RemoveSpecificPowerAction` (DEBUFF) | removed | no |
| 13 | RewriteIntent | `SetMoveAction` (none) | removed | no |
| 14 | Wake | Lagavulin's damage wake, a direct `changeState` call | kept | no |
| 15 | ExhaustCard | the played card's move is `UseCardAction` (kept); exhausts from hand are `ExhaustSpecificCardAction` / `ExhaustAction` (EXHAUST); an ethereal card at end of turn is inside `DiscardAtEndOfTurnAction` (none) | mixed (§9.4) | yes (Feel No Pain, Dark Embrace) |
| 16 | DiscardCard | the played card's move is `UseCardAction` (kept); an enemy's Slimed is `MakeTempCardInDiscardAction` (CARD_MANIPULATION); discard choices are `DiscardAction` (DISCARD) or `GamblingChipAction`; the end-of-turn discard is inside `DiscardAtEndOfTurnAction` (none) | mixed (§9.4) | no |
| 17 | UpgradeBurns | `BurnIncreaseAction` (WAIT) | removed | no |
| 18 | GuardianDefensiveMode | the Guardian's mode shift, a direct `changeState` call in `damage()` (not a `ChangeStateAction`) | kept | no |
| 19 | GuardianOffensiveMode | `ChangeStateAction` (SPECIAL), Twin Slam | removed | no |
| 20 | GuardianRearmModeShift | `ApplyPowerAction` (POWER) | removed | no |
| 21 | MultiplyStrength | `LimitBreakAction` (WAIT) | removed | no |
| 22 | Heal | `HealAction` (HEAL, kept by class); Regen's `RegenAction` (DAMAGE); direct `heal` calls | kept | yes |
| 23 | GainMaxHp | `FeedAction` (DAMAGE); Fruit Juice and Face of Cleric call `increaseMaxHp` directly | kept | yes |
| 24 | TakeTopCard | `PlayTopCardAction` (WAIT) | removed | yes (it reshuffles an empty draw pile) |
| 25 | MayhemRoll | `MayhemPower`'s anonymous action (none) | removed | no |
| 26 | UpgradeHand | `ArmamentsAction` (CARD_MANIPULATION) | removed | no |
| 27 | UpgradeAllPiles | `ApotheosisAction` (WAIT) | removed | no |
| 28 | DrawPileToHand | `DrawPileToHandAction` (CARD_MANIPULATION), Violence | removed | no |
| 29 | GainGold | `GreedAction` (DAMAGE) | kept | yes |
| 30 | DiscountRandomCardInHand | Madness's `MadnessAction` (CARD_MANIPULATION). Mummified Hand's discount is a direct `setCostForTurn` | removed | no |
| 31 | CapHandCost | `EnlightenmentAction` (CARD_MANIPULATION) | removed | no |
| 32 | RemoveAllDebuffs | `RemoveDebuffsAction` (none), Orange Pellets | removed | no |
| 33 | RandomizeHandCosts | `RandomizeHandCostAction` (CARD_MANIPULATION) | removed | no |
| 34 | RedSkullCombatStart | Red Skull's anonymous `atBattleStart` action (none) | removed | no |
| 35 | ObtainPotion | `ObtainPotionAction` (SPECIAL), Entropic Brew | removed | yes (potions carry) |
| 36 | DrawOpeningHand | `DrawCardAction` (DRAW) | removed | no (combat start) |
| 37 | CombatStartPostDraw | direct calls to the post-draw relic hooks | kept | no (combat start) |
| 38 | PlaceOnBottomOfDraw | `ForethoughtAction` (CARD_MANIPULATION) | removed | no |
| 39 | ArmBomb | `ApplyPowerAction` (POWER) | removed | no |
| 40 | TickBombs | `TheBombPower.atEndOfTurn`: `ReducePowerAction` (REDUCE_POWER) for the fuse, `DamageAllEnemiesAction` (DAMAGE) for the blast | kept, clears | no |
| 41 | GenerateCards | `MakeTempCardInHandAction` and kin (CARD_MANIPULATION) | removed | no |
| 42 | AddCardToPile | `MakeTempCardIn*Action` (CARD_MANIPULATION) | removed | no |
| 43 | EnemyEscape | `EscapeAction` (TEXT) | removed | no |
| 44 | EnemySplit | `SuicideAction` (DAMAGE) and `SpawnMonsterAction` (SPECIAL) | kept | no |
| 45 | CardPlayedHook | `UseCardAction`'s constructor: run at play, never queued | kept (with R3) | yes (relic counters, Sharp Hide) |
| 46 | CheckDeath | `AbstractMonster.die`, inside the damage action | kept | yes (a dead thief's gold) |
| 47 | ShuffleDiscardIntoDraw | `EmptyDeckShuffleAction` / `ShuffleAction` (SHUFFLE), Deep Breath | removed | yes (Sundial) |
| 48 | DiscardHand | `DiscardAtEndOfTurnAction` (none) | removed | yes (an ethereal exhaust can trigger Dark Embrace's draw) |
| 49 | RequestChoice | the choice's own action: `DiscardPileToTopOfDeckAction`, `PutOnDeckAction`, `ArmamentsAction`, `ExhumeAction`, `ExhaustAction` (EXHAUST), `DualWieldAction` (DRAW), `DiscoveryAction`, `SkillFromDeckToHandAction`, `AttackFromDeckToHandAction`, `ForethoughtAction`, `GamblingChipAction`, `BetterDiscardPileToHandAction`; CARD_MANIPULATION unless noted | removed | no (D5) |
| 50 | ApplyChoice | the second half of the same StS action | removed | no |
| 51 | StealGold | `DamageAction.stealGold` (DAMAGE) | kept | no (a dead thief's hit is cancelled anyway) |
| 52 | UpgradeRandomCardInHand | `UpgradeRandomCardAction` (CARD_MANIPULATION), Warped Tongs | removed | no |

Totals, counted from the table: 18 kept, 32 removed, 2 mixed. 7 of the kept kinds clear (R2).

### 9.4 The mixed kinds

- **ExhaustCard and DiscardCard.** The played card's pile move is
  `UseCardAction`, which is kept. Every other producer stands for an action
  StS removes. The pile move is queued in three places: `handle_play_card`,
  `resolve_queued_play` and `resolve_end_of_turn_card`. Proposal: a bool
  `uses_card` on `Action`, set by those three, and the filter keeps an
  ExhaustCard or DiscardCard only when it is set. `Action` stays POD, so
  `clone()` is unaffected. The alternative is new kinds for the pile move,
  which would duplicate both executors.
- **GainBlock.** Entrench and Second Wind stand for removed actions, but their
  GainBlock is always among their card's first actions, with nothing before it
  that can kill: Second Wind's exhausts and Pain's HP loss deal no damage to
  enemies. So neither can be waiting at a kill, and the proposal leaves
  GainBlock kept, with that reasoning in a comment.
- **DiscountRandomCardInHand, TickBombs, Wake, GuardianDefensiveMode.** Each
  has a removed half or a direct half, and none of it can change anything
  after the last kill. They are classified by the half listed in the table.

### 9.5 Tests this adds (to §8)

- **R1, the D3 case:** Pommel Strike kills the last enemy over an empty draw
  pile, and Sundial's counter does not move.
- **R1 and the turn start:** a turn-start kill (Mercury Hourglass) leaves the
  turn's draw undone.
- **R1, every time:** an action queued after the kill survives until the next
  clearing action, and a removed kind queued before it does not survive it.
- **R3:** Ink Bottle's 10th card kills, and no card is drawn; the counter still
  resets.
- **R4 / D2:** a Stone Calendar win with Burn in hand costs 2 HP, and at 2 HP
  the fight is lost.
- **D5:** a killing Headbutt leaves no open choice, and Headbutt reaches the
  discard pile.
- **D6:** a killing Feed on a Sharp Hide Guardian at 2 HP wins, at 2 HP and 3
  more max HP.
- **The table:** a `static_assert` that every kind has a classification, and a
  test per kept kind that it still runs after the kill.

## 10. As built (2026-12-13)

**Code.**
- `action_types.h`: `PostWinRule` and `post_win_rule`, one case per kind with
  the StS action it stands for; `kNumActionKinds` pinned to the enum; a
  `static_assert` that every kind is classified; `kept_after_win` and
  `clears_after_win`; `Action::uses_card`; `ActionQueue::size` and `retain`.
- `action.cc`:
  - `every_enemy_dead`, StS's `areMonstersBasicallyDead`.
  - R1 in `drain`, after the staged-top actions are placed.
  - R3 in the CardPlayedHook executor, on the tail its listeners queued.
  - D4 on the OnDeath trigger dispatch.
  - D6 in the DealDamage executor: GainMaxHp and GainGold staged when the hit
    kills.
- `turn_loop.cc`:
  - `uses_card` on the three pile moves.
  - D2: no win declared in Phase A; the enemy check moved from
    `resolve_end_of_turn_card` to after Phase B; the turn stops there.
  - D6: Feed and Hand of Greed out of the late drain.

**Docs changed with it.** curse-effects.md §3 (the Phase A rule reversed, P3),
card-queue.md "Fight end", ordering-notes.md (the end-of-turn phases), and the
comments on Spore Cloud and the late drain.

**Tests.**
- `tests/test_post_win.cc`, `PostWin.*` (14): the table's counts, `uses_card`,
  Pommel Strike and Sundial, the killing card's pile move, a turn-start kill,
  R1 once and again, Regen after Combust, Ink Bottle (R3), Rage's block against
  Sharp Hide, Headbutt (D5), Feed on the Guardian at 2 HP (D6), Hand of Greed,
  Reaper.
- `EndOfTurnOrder.*` in test_curse_effects.cc: the reversed Stone Calendar test
  and four beside it (Regret, a loss at 2 HP, Phase C skipped, an end-of-turn
  card that kills). The Runic Cube test now wins on the enemy turn, because a
  Combust kill removes the discard it watches.
- `TurnLoop.SporeCloud*`: the four existing tests gained a living partner, so
  they still test ROB-90's kill paths; `SporeCloudOnTheLastDeathAppliesNothing`
  is D4.

C++ 1857/1857, pytest 220/220.

**Mutation check:** 23 mutations (scratchpad `s74/mutate.py`, session
68fe42ba): R1 removed or limited to DealDamage, R3 removed, `uses_card`
ignored or unset at each pile move, the three D2 changes undone one at a time,
D4's guard, D6's two stagings, D1's skip, and nine reclassifications
(DrawCards kept; Heal, GainBlock, GainMaxHp or GainGold removed; RequestChoice
kept; DealFixedDamage, DamageAllEnemies or LoseHp not clearing). 22 were
caught on the first run.
- "LoseHp does not clear" was caught only by the table-count test, which a
  swap between two kinds would pass. `ALaterDamageOrHpLossFiltersAgain` now
  runs the LoseHp case too, and catches it.
- `uses_card` unset on `resolve_queued_play`'s pile move is not caught, and
  cannot be: that queue holds only the pile move, so no clearing action comes
  before it while it waits. The flag stays because that move is StS's
  `UseCardAction`.
