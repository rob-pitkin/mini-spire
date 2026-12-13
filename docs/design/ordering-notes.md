# Action-queue ordering notes

The divergence ledger required by the effects-architecture doc (§7): every
place where queue ordering differs from the pre-queue nested resolution, and
whether that difference is observable at an agent decision point. Policy
reminder: hook responses default to `push_back` (≈ StS `addToBottom`);
documented StS interactions override case-by-case.

## Stage 2 (queue under card resolution)

### 1. On-damaged responses resolve after the card's remaining actions

Pre-queue, `fire_on_damaged` applied trigger responses *immediately, between
hits*. Queued responses land at the back, after the card's pre-queued actions.

- **Curl Up vs multi-hit** — the one *observable* divergence, and a parity
  FIX: in StS, Curl Up's `GainBlockAction` is addToBottom'd during the first
  hit's damage action, so the remaining already-queued hits resolve before the
  block exists. Twin Strike on a fresh Louse now damages with both hits; the
  pre-queue engine wrongly absorbed hit 2. Pinned by
  `TurnLoop.CurlUpBlockDoesNotAbsorbRemainingMultiHits` (deliberate §8
  change).
- **Lagavulin damage-wake** — `RewriteIntent(Stunned)` / `Wake` /
  `RemoveSelfPower(Metallicize)` now execute at the end of the drain instead
  of mid-card. Unobservable: intent and Metallicize are only read at the next
  enemy phase, and both orderings finish before the decision point. Note the
  wake executes *after* later hits of a multi-hit fire their triggers, so a
  second hit re-fires the still-guarded wake effects; every response is
  idempotent (same rewrite, same erase, same flag), so the final state is
  identical. The existing Lagavulin tests all pass unchanged.
- **Angry (Mad Gremlin), split HP-threshold interrupt** — Strength stacks and
  intent rewrites are only read at the enemy phase. Unobservable.
  - **A rewrite during the enemy's OWN turn** (Thorns or Flame Barrier drops a
    Large slime to half HP while it attacks) lands after its move has run. It
    stands as the next intent, and the end-of-turn roll is skipped: StS's
    `AcidSlime_L.damage()` queues `SetMoveAction(SPLIT)` with `addToBottom`,
    behind the `RollMoveAction` its `takeTurn` already queued. Rolling from
    Split asserted for lack of a transition (#38, fixed 2026-10-10). Pinned by
    `TurnLoop.ThornsSplitDuringTheSlimesOwnTurnSplitsNextTurn`.

### 2. On-death responses resolve after the card's draw

Pre-queue order was deaths (6) → draw (6c); `CheckDeath` still executes before
`DrawCards`, but the *responses* it pushes (Spore Cloud's Vulnerable) land
behind `DrawCards` in the queue. Unobservable: applying a debuff consumes no
RNG and draw doesn't read debuffs, so the decision-point state and the RNG
stream are identical. (StS itself queues the power application during the
damage action, which can likewise land behind an already-queued draw.)

### 3. Enrage's Strength gain resolves after deferred deaths and draw

Pre-queue, `OnPlayerSkill` applied at step 5b (before deaths/draw). The
`CardPlayedHook` action still *fires* at the 5b position, but its pushed
`ApplyPower` executes at the back of the queue. Unobservable: enemy Strength
is only read at the enemy phase.

## Stage 3 (enemy phase on the queue)

Granularity decision (open question 4, resolved by Rob): enemy moves
translate to **per-effect actions on the same queue as cards** — StS resolves
an enemy's damage/block/debuff applications sequentially through the one
manager (visible in-game when a move applies several debuffs or attacks and
blocks in one turn).

### 4. One enemy turn = one translate + drain

Per-enemy interleaving is preserved exactly: the start-of-turn power hook
(Metallicize) and the primed move's per-effect actions drain fully, then the
end-of-turn power hook (Ritual) drains, all before the terminal check, debuff
tick, and `select_next_move` — so enemy B still acts strictly after enemy A's
move resolves and A's next intent is sampled at the same point in the RNG
stream as pre-queue. Damage computes at execution.

(Ritual moved from the start-of-turn hook to the end-of-turn hook in ROB-85;
see note 25. Metallicize stays at turn start — see note 24.)

### 5. Protect's ally roll happens at translation time

The random living ally for a `blocks_ally` move is rolled when the move is
translated, not when the `GainBlock` executes. No RNG consumer sits between
the two points and the ally set cannot change during the actor's own move, so
this is unobservable and keeps the RNG stream byte-identical.

### 6. Wake-on-resolve responses land behind the move's actions

Pre-queue, the Sleep3 mini-drain ran after the move's applies but before
escape/split handling; queued, the OnWake responses execute after all of the
move's actions. Lagavulin neither escapes nor splits, and the affected state
(Metallicize, is_asleep) is next read at the following enemy turn.
Unobservable.

## Stage 4a (player powers via the static registry)

### 7. End of turn: three phases (corrected 2026-10-18)

The end of the player's turn follows StS's order from the decompiled source
(`curse-effects.md` §1.1, §3.1):

1. **Phase A.** End-of-turn relics (Orichalcum, Stone Calendar), then the
   pre-card powers (Metallicize, Plated Armor; `Hook::TurnEndPlayerPreCards`).
   Every hand card with an end-of-turn effect (Burn, Decay, Regret, Doubt,
   Shame) joins the card queue, and Regret's count is taken now.
2. **Phase B.** Those cards play from the card queue, each in its own drain.
3. **Phase C.** The `TurnEndPlayer` powers (Combust, Regen, Rage), The Bomb,
   then `DiscardHand`: ethereal cards exhaust, the rest discard.

A win in Phase A (Stone Calendar) or during Phase B does not stop Phase B: the
end-of-turn cards all play, and the turn then stops before Phase C. A Combust
kill in Phase C removes the `DiscardHand` queued behind it, as StS's filter
removes `DiscardAtEndOfTurnAction` (post-win-queue.md §4 D2, §9).

**Correction.** This note used to say the hand is handled *before* the
end-of-turn powers, encoded as `DiscardHand` pushed ahead of the
`TurnEndPlayer` hook. The push order was real but the effect was not:
`DiscardHand`'s executor `push_back`ed its moves and Burn's damage, so they ran
after every power's action. StS also exhausts ethereal cards after the powers
(`AbstractRoom.endTurn` queues `DiscardAtEndOfTurnAction` behind
`atEndOfTurn`), so the ethereal timing was right by accident, while Regen ended
up healing before Burn's damage instead of after. A probe measured both before
the change. `EtherealExhaustAtEndOfTurnTriggersFeelNoPain` still holds: Feel No
Pain's block is up before the enemy acts. `EndOfTurnOrder.*` in
`test_curse_effects.cc` pins the new order.

### 8. Fixed (thorns-type) damage fires only the any-damage hooks

Juggernaut / Combust / Fire Breathing / Flame Barrier damage ignores
Strength / Weak / Vulnerable but IS absorbed by block. It fires
`Hook::OnAnyDamage` (Lagavulin's wake — the wiki says "if it takes any
damage"), `EnemyHpThreshold` (the split interrupt is pure HP), and death
recording — but NOT `Hook::EnemyDamaged`, whose listeners (Curl Up, Angry)
are worded "on taking **attack** damage" in StS, mirroring the documented rule
that Thorns doesn't trigger on power damage. This split the old `OnDamaged`
trigger into `OnDamaged` (attack-only) and `OnAnyDamage`; Lagavulin's
damage-wake moved to the latter. Pinned by `FixedDamageDoesNotTriggerCurlUp`.

### 9. Rupture keys on self-inflicted HP loss only

`Hook::HpLostPlayer` fires from the `LoseHp` executor, and from fixed damage
to the player whose source is the player (Burn and Decay; StS's Rupture keys on
`info.owner == owner`). Both fire it only when HP was actually lost: Tungsten
Rod or Buffer taking a loss to nothing fires nothing (`curse-effects.md` §1.4).
Enemy attack damage goes through `DealDamage`, which deliberately does not fire
it — so Rupture never triggers on being attacked. Pinned by
`RuptureDoesNotTriggerOnEnemyDamage` and `HpLossReactions.*`.

### 10. Expiry timing: Rage vs Flame Barrier

Rage expires at the end of the player's turn (`TurnEndPlayer` →
`RemovePower`). Flame Barrier must survive the enemy phase in order to
retaliate, so it expires at the START of the next player turn
(`TurnStartPlayer`). Both pinned by tests.

### 11. Combust needs two counters

`Power::Combust` stacks hold the accumulated damage (5 or 7 per cast) while
`Character::combust_casts` counts casts for the 1-HP-per-cast loss. One count
can't express both once upgrades mix: Combust + Combust+ = lose 2 HP, deal 12.

## Stage 4b (query/modifier layer)

Queries are **pull, not push**: consulted at computation sites, never fired.
The invariant they buy is that `valid_actions` and `handle_play_card` read the
*same* function, so the mask and the resolution path cannot disagree about
cost, legality, or damage.

### 12. Query values are resolved at PLAY time, not execution time

`base_card_damage` (Body Slam's block, Perfected Strike's Strike count) and
`effective_cost` are evaluated during translation, and the resulting number is
baked into the queued action. So a mid-card change — Juggernaut killing a
Strike-holder, a block gain landing between hits — cannot retroactively alter
already-queued damage. This matches what the player sees when choosing the
card.

**Since 2026-10-18 the modifiers are fixed at play too** (`curse-effects.md`
§3.8, Rob's C4 ruling). `handle_play_card` runs `compute_attack_damage`
(Strength, Vigor, Weak, Vulnerable, Pen Nib, Heavy Blade's multiplier) once per
target at translation, and every `DealDamage` hit carries the final number, as
StS's `useCard` → `calculateCardDamage` does. Before, the modifiers were applied
per hit at execution, so Strength gained mid-card reached the later hits. The
one exception is Sword Boomerang's `DamageRandomEnemyAttack`, which computes
when it lands against the target it rolls (`AttackDamageRandomEnemyAction`).
Enemy attacks are unchanged: they still compute at execution (§4).

### 13. Perfected Strike counts hand + draw + discard, NOT exhaust

StS1: exhausting a Strike *reduces* Perfected Strike's damage (verified on the
wiki and a dev-confirmed community thread; the StS2 rework added the exhaust
pile, which we do not model). The match is a NAME substring — "counts ALL
cards with the word Strike in its title" — so it covers Twin Strike, Pommel
Strike, and Perfected Strike itself automatically as the pool grows.

### 14. Blood for Blood counts any HP loss; Rupture counts only self-inflicted

Deliberately different scopes on the same event, both wiki-verified:
`Character::hp_loss_events` increments in the `LoseHp` executor **and** on
unblocked enemy damage, while `Hook::HpLostPlayer` (Rupture) fires only from
`LoseHp`. A fully-blocked attack is not an HP-loss event for either.

### 15. Sever Soul and Entrench resolve before the card's damage

Sever Soul's exhausts are queued ahead of its attack so Feel No Pain / Dark
Embrace respond first; Entrench's doubling likewise resolves before any Body
Slam-style read of block. Entrench's doubling is queued as a `GainBlock`, so
Juggernaut sees it as a real block gain (pinned by a test) — but it is *not*
`card_block`, so Dexterity and Frail do not apply to the doubled amount.

### 16. Corruption both discounts and exhausts

`effective_cost` returns 0 for Skills, and the pile-routing step converts a
played Skill's discard into an exhaust. Both halves are needed; the exhaust
half also means Corruption feeds Feel No Pain / Dark Embrace.

### 17. Dropkick checks Vulnerable before its own damage

The bonus is evaluated at translation, against the target's Vulnerable state
as the player sees it when choosing — not after the card's own hit resolves.

## Stage 4c (mid-card choices)

### 18. A choice card stays IN FLIGHT until its choice resolves

The played card's pile move is queued *after* its `RequestChoice`, so the card
is in no pile while its own choice is being built. Without this, **Exhume could
retrieve itself**, and **Headbutt's own discarded copy** turned a
should-auto-resolve single-card discard pile into a two-option prompt. Both
were caught by tests and fixed by the deferral; matches StS, where a card is in
flight for the whole of its resolution.

### 19. A single legal option auto-resolves

Wiki: "if there is only one card in your discard pile, it will automatically be
placed on top of your draw pile." One legal option means no decision content,
so the engine applies it and the drain continues — no pause, and the agent
doesn't spend a step on a mask with exactly one legal action. Zero options
likewise skips silently (Exhume with an empty exhaust pile still plays).

### 20. Choice-shape upgrades are parameters, not new ChoiceKinds

Armaments+ upgrades the **whole hand** (no choice at all, `upgrades_whole_hand`)
and Dual Wield+ adds **2 copies** (`choice_copies`). Both are data on the card;
the `ChoiceKind` vocabulary stays at one entry per *kind of decision*, which is
what keeps v2's map/shop/event additions cheap.

### 21. Warcry draws BEFORE offering its choice

Card text order is "Draw 1 card. Put a card from your hand onto the top of your
draw pile" — so a just-drawn card must be a legal option. The `RequestChoice`
is queued after `DrawCards`, and a test pins that the drawn card is on offer.

### 22. Copies overflow to the discard pile at the hand limit

Wiki (Dual Wield): "if a copy surpasses the hand size limit, it goes to the
discard pile." Applied to Exhume as well, via a shared `add_card_to_hand`.

### 23. A terminal outcome discards a pending choice

Consistent with the Offering rule (§note 7 of Stage 4a's death precedence): if
the fight ends mid-resolution, the pause and its suspended queue are dropped
rather than left awaiting an answer on a finished fight.

### 24. Enemy Metallicize fires at turn START, not turn end (ROB-85)

StS's printed rule is end-of-turn ("At the end of your turn, gain N Block" —
https://slaythespire.wiki.gg/wiki/Metallicize). The engine grants enemy
Metallicize from the `TurnStartEnemy` hook instead. This is a **deliberate
divergence**, and it is the placement that reproduces StS's observable for the
only v1 enemy with the power.

Lagavulin has Metallicize 8 while asleep and drops it on wake, so its two wake
paths pin the timing (Rob's ruling from play experience):

- **Self-wake** (3 turns, no damage): it still has the 8 block on the wake turn.
  Start-of-turn grants the block, *then* the Sleep3 move's `OnWake` response
  strips the power — so the block survives. End-of-turn placement would strip
  the power first and grant nothing, which is wrong.
- **Damage-wake**: no block. The power is removed during the *player's* turn, so
  the next enemy phase reads 0 stacks and grants nothing. Correct either way.

Pinned by `TurnLoop.LagavulinSelfWakeKeepsBlockTurn3ThenNone` and
`TurnLoop.LagavulinDamageWakeStunsAndDropsBlock`.

Caveat for later: the divergence becomes observable if a future enemy holds
Metallicize *while attacking*, because start-of-turn block would absorb Flame
Barrier retaliation that should land on bare HP. No v1 enemy does this. Revisit
alongside any such enemy — and note that a straight move to `TurnEndEnemy` is
not sufficient on its own; the wake-vs-grant ordering above has to be preserved.

### 25. Enemy Ritual fires at turn END — an OBSERVATION fix (ROB-85)

Wiki: Ritual grants Strength "at the end of its turn". The engine previously
fired it from `TurnStartEnemy`, justified on the grounds that the resulting
damage sequence is identical — which is true, and is why it went unnoticed:
Incantation resolves during the Cultist's turn 1, so either placement has the
Strength in hand before turn 2's Dark Strike. The sequence is 9/12/15 either
way, and the HP assertions in
`TurnLoop.CultistIncantationThenRampingDarkStrike` were unchanged by the move.

What the damage-equivalence argument missed is the **observation**.
`intent_attack_dmg` is computed live from the enemy's *current* Strength every
time an obs is built (`combat_env.cc`). With the gain deferred to the start of
the enemy's own turn, the player spent their entire turn looking at an intent
computed from stale Strength — the agent saw Dark Strike as 6 and then took 9,
and the gap widened every turn (9 vs 12, 12 vs 15).

For an RL environment that is a worse defect than a parity nit: the agent is
being trained against a systematically understated threat model, so blocking
decisions are made on numbers that never materialize. Firing at turn end puts
the Strength in place before the observation is read.

### 26. Retaliation lands before the attacker's next hit (#73)

**StS:** `FlameBarrierPower` and `ThornsPower.onAttacked` queue their
`DamageAction` with `addToTop`, so each retaliation resolves straight after the
hit that caused it. `DamageAction.update` drops damage whose owner is dying
(THORNS damage excepted), so a retaliation that kills a multi-hitting enemy
cancels the rest of its hits.

**The engine before #73** pushed both to the back of the queue. Every hit of a
multi-hit landed before any retaliation, and an enemy's hit landed whether or
not the enemy was still alive. Every Act 1 attack before the bosses was a
single hit, so neither difference could show until Hexaghost (Divider, Tackle,
Inferno) and the Guardian (Whirlwind, Twin Slam). Against Hexaghost at low HP,
Flame Barrier during Divider took all six hits instead of the ones before the
kill.

**Now:** both are staged with `stage_top`, the engine's `addToTop`, and the
enemy-to-player `DealDamage` branch does nothing when the attacker's HP is 0.
Tests: `Retaliation.LandsBeforeTheAttackersNextHit`,
`Retaliation.ADeadAttackersRemainingHitsDoNotLand`, and
`TheGuardian.ARetaliationDuringTwinSlamDoesNotCount`, where the order decides
whether the retaliation counts toward Mode Shift.

**Left as it is:** when both fire on one hit, StS resolves the power applied
last first, and the engine resolves Thorns first (they are staged in enum
order). Nothing can observe it: both are fixed damage to the same attacker,
neither is cancelled by the other's kill, and the Guardian's switch is queued
at the back either way.

## RNG stream

Unchanged by the queue: within a card resolution, only draws consume RNG;
within an enemy phase, only the Protect ally roll (translation-time, note 5)
and `select_next_move` (post-drain, per enemy) do — and their count and
relative order are identical to pre-queue. Same seed, same fight, before and
after.

Stage 4a adds one new RNG consumer: Juggernaut's random-enemy roll, taken at
execution time, once per trigger. It only draws when the power is in play, so
fights without Juggernaut have an unchanged stream.
