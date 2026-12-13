# What runs after the last enemy dies (#74)

**Status: proposed 2026-11-29. Rob ruled on P1–P4 on 2026-12-13 (§7).**
Option A is agreed. Its classification table (§9) still needs Rob's review
before the filter is written. D1 is fixed.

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

**Checked and matching:**
- Regen's heal after a Combust kill: `RegenAction` is DAMAGE-typed, so it is
  kept, and the engine heals too.
- Reaper's heal and every `LoseHp`: kept in both.
- A hit from an enemy that died mid-multi-hit: dropped in both (#73).
- Phase C after a Phase A win: skipped in both. The wiki's Combust note agrees.
- Ordinary queued cards after a win (Havoc, Double Tap replays): unplayed in
  both.
- Victory relics: fired after the queue in both (`RunState::end_combat`).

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

## 8. Tests (planned)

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
