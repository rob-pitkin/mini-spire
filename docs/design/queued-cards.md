# Cards waiting in the card queue, in the observation (#43)

**Status: agreed and built, 2026-12-19.** Rob's rulings are in §7, what was
built in §11.

A card that something other than the player is playing waits in
`CombatState::card_queue` until every pending action has run
(card-queue.md). While it waits it is in no pile, so it is in no pile plane.
The agent can decide while cards wait only when a choice is open, and the
observation shows none of them. card-queue.md §4 Q1 accepted this on
2026-10-10 and logged it as #43, to review with the run env (#9). #9 is done
and kept it separate.

Reading StS's render path for this doc changed two things Q1 assumed (§3):
only one of the two kinds of waiting card is on screen, and the case is not
narrow (§2).

## 1. Sources

- Decompiled StS1 (`aeubanks/sts`):
  - `actions/common/PlayTopCardAction`, `actions/utility/UnlimboAction` and
    `actions/utility/NewQueueCardAction`: how Havoc, Mayhem and Distilled Chaos
    take a card.
  - `powers/DoubleTapPower` and `powers/DuplicationPower` (`onUseCard`): how
    a replay is made.
  - `actions/GameActionManager` (`getNextAction`'s card branch): how a
    waiting card is played.
  - The draw calls: `dungeons/AbstractDungeon.render`, `rooms/AbstractRoom.render`,
    `core/OverlayMenu.render`, `characters/AbstractPlayer` (`render`,
    `renderHand`, `useCard`), and `showBlackScreen` in
    `screens/select/GridCardSelectScreen` and `HandCardSelectScreen`.
- wiki.gg describes what the cards do, not what is drawn where, so §3 rests on
  the decompiled code alone.
- The engine: `play_queued_cards` and the replay loop in `handle_play_card`
  (turn_loop.cc), the `TakeTopCard` executor (action.cc), and `QueuedPlay`
  (action_types.h).

## 2. When the agent decides with cards waiting

`play_queued_cards` plays the queue until it is empty, a choice is pending or
the fight is over, and the end of a fight clears it. So the queue holds cards
at a decision point only while a choice is open. That happens two ways.

**1. A card's own choice, with its replay waiting.** The engine queues a
Double Tap or Duplication replay as the charge is spent, before the card's
choice is queued (`handle_play_card`: the replay loop, then `queue_choice`).
StS does the same. `useCard` runs the card's `use()`, which queues its actions,
then constructs a `UseCardAction`, whose constructor fires `onUseCard`. So the
copy is in the card queue before any of the card's actions has run, its choice
included. This needs one power and one card:
- Double Tap with Headbutt or Headbutt+, the only Attacks that open a choice;
- Duplication with any of the 24 card types that open one.

The 24, of which 2 are Attacks, were counted by a scratch program over
`CARD_DATABASE` (every id whose `requests_choice` is not `None`): Armaments,
Warcry, Headbutt, Exhume, Dual Wield, Burning Pact, Discovery, Forethought,
Purity, Secret Technique, Secret Weapon and Thinking Ahead, each with its
upgrade, plus True Grit+. Armaments+ upgrades the whole hand and opens none.

**2. A waiting card's choice, with other cards behind it.** Distilled Chaos
takes 3 cards (6 with Sacred Bark), Mayhem with 2 or more stacks takes one per
stack, and Havoc with Duplication takes two. A taken card with a choice of its
own opens it with the others still waiting. A waiting card's replays wait
behind it the same way.

Q1 named only the second, and called it narrow. The first is not: Double Tap
and Headbutt are both Ironclad cards.

**End-of-turn autoplays** (Burn, Decay, Regret, Doubt, Shame) also wait in the
queue. They stay in the hand while they wait, in StS and in the engine
(`resolve_end_of_turn_card` removes the card from the hand only when it
plays), and none of them opens a choice. So no decision point sees them in the
queue.

The card whose choice is open is not in the queue (it was popped to be
played). The choice header carries it as `source_card`.

## 3. What a human sees

The two kinds of waiting card are drawn differently.

**A replay is on screen.** `DoubleTapPower` and `DuplicationPower` put the copy
in `limbo` (`limbo.addToBottom(tmp)`, moving to 300 px left of centre), then
queue it. `OverlayMenu.render` calls `AbstractPlayer.renderHand`, which draws
`limbo` every frame with no check on the open screen, so the copy stays drawn
until it is played. When a choice menu is open it is drawn under the menu's
black overlay at 75% (`showBlackScreen(0.75f)` in both select screens), so it
is dimmed and still visible.

**A taken card is not on screen while it waits.** `PlayTopCardAction` moves the
card from the draw pile into `limbo`. Then it calls `addToTop` three times:
`NewQueueCardAction`, `UnlimboAction`, `WaitAction`. Each `addToTop` goes in
front of the one before, so they run in the reverse order:
1. the wait, during which the card is drawn (`ACTION_DUR_MED`, or
   `ACTION_DUR_FASTER` in fast mode);
2. `UnlimboAction`, which removes it from `limbo`;
3. `NewQueueCardAction`, which adds it to the card queue.

Once queued, the card is in no card group, is not `cardInUse`, and is not in
`limbo`. The draw calls in a fight are the following, read in
`AbstractDungeon.render` and the methods it calls:
- the room (the player's body, the monsters, the room's potions and relics);
- the effects;
- `OverlayMenu.render`, whose `renderHand` draws the hand, the hovered card,
  `cardInUse` and `limbo`;
- the black overlay;
- the open screen.

None of them draws the card queue. The card is drawn again when
`getNextAction` plays it and `useCard` makes it `cardInUse`.

So during the choice, a human looking at the screen sees every waiting replay
and no waiting taken card. A human who watched saw each taken card for the
length of one wait, as it left the draw pile. The agent cannot see that
moment, because no decision point falls between taking a card and the choice.
The only trace it gets is indirect: an agent with memory can compare the draw
pile planes with the ones it saw before the play.

## 4. Why it matters

The question from observation-space.md §1.1 is whether two states the agent
cannot tell apart behave differently. Here they do:

- **Duplication with Burning Pact.** With Duplication at 1, Burning Pact is
  played and the charge is spent. The replay waits, and the agent picks a card
  to exhaust. Now take the same hand with no Duplication at all. The
  observation is the same, since Duplication reads 0 in both. But in the first
  state a second exhaust and draw follow, and the first pick can depend on
  that.
- **Distilled Chaos taking Burning Pact first.** At its choice, what plays next
  is in no plane. If Second Wind waits behind it, it will exhaust every
  non-Attack left in the hand. That changes which card is best to exhaust
  with Burning Pact.

## 5. Options

- **A. One `queued` plane: a count per card type of every waiting card,
  replays and taken cards alike (+271).** For replays this is exactly what the
  screen shows. For taken cards it is what a human who watched knows, which the
  agent cannot see at any decision point (§3). It skips end-of-turn autoplays,
  which are already in the hand plane.
- **B. Replays only (+271).** Exactly what the screen shows during the choice.
  Taken cards stay a logged gap. v2-spec §5.4's `?` rooms are the precedent:
  there, remembering what was shown is "memory, not observation". But in that case
  the agent sees each outcome at the moment it happens, and here it never sees
  the taken card at all.
- **C. Two planes, replays and taken cards apart (+542).** Like A, and it also
  says which is which. A human tells them apart by where they are. The
  difference matters later: a taken card goes to the discard pile (or the
  exhaust pile, after Havoc) once played, and a replay enters no pile.
- **D. Ordered slots, the queue's 16 entries as card ids (+16, or +32 with a
  replay flag).** Smaller, and it adds the play order. The screen does not show
  the order: replays are all drawn at one spot, and taken cards are not drawn.
  This shows more than a human sees. It also brings back slots, which the
  observation's card blocks avoid: every pile is a count vector per card type
  (observation-space.md §2), as the potion belt is (v2-spec §5.6).

Recommendation: **A.** It removes both cases of aliasing in §4 with one plane
and no new distinctions in the encoder. B leaves case 2 aliased, although the
human it is meant to match saw the cards being taken. C's extra plane carries
only where a card goes after it plays, a second-order fact. The pile planes
show that once it has happened.

**What a waiting card shows besides its type**, left out under every option:
- **Cost.** Every waiting card plays without spending energy (`autoplayCard`,
  `ignoreEnergyOnUse`). Its cost matters only once it lands in a pile, and
  #29's planes show it there.
- **Target.** No targeting arrow is drawn for a waiting card. A replay's face
  shows damage worked out against its target, which the card type and the
  enemy block already determine.
- **Havoc's exhaust flag and an X-cost card's X.** Neither is drawn.

## 6. Placement

- **(a) In the choice block, after the staged plane.** The queued plane is
  non-zero only while a choice is open (§2), like the rest of the block, and it
  sits next to the other plane of cards in no pile, the staged picks. The
  potion and relic blocks move, and both are read through `kPotionObsIndex`
  and `kRelicObsIndex`.
- **(b) In the pile block, as plane 24.** It keeps "where each card is"
  together for an extractor that reshapes the pile block. But
  `kNumPilePlanes` would stop being `kNumPiles × (1 + kNumCostPlanes)`, and
  `NUM_PILE_PLANES` was just published on that shape.

Recommendation: **(a).**

## 7. Rulings

Ruled by Rob, 2026-12-19, each as recommended.

- **Q1.** Which waiting cards: A (all, one plane), B (replays only), C (two
  planes), or D (ordered slots)? **A** (§5).
- **Q2.** Where: in the choice block after the staged plane, or in the pile
  block as plane 24? **The choice block** (§6).
- **Q3.** Leave out each waiting card's cost, target, Havoc's exhaust flag, X
  and the play order (§5)? **Yes, leave them out.**
- **Q4.** card-queue.md §4 Q1 says "a human sees them waiting on screen", and
  calls the case narrow. Both are wrong (§2, §3). Add a dated correction there,
  in the form colorless-effects.md uses for Mayhem's timing ("⚠️ ... was wrong;
  fixed ...")? **Yes.**

## 8. What changes (under A, in the choice block)

- `combat_env.h`: `kChoiceQueuedSize = kNumCardTypes`, after
  `kChoiceStagedSize` in `kChoiceObsSize`, and the block comment.
- `combat_env.cc`: the plane, one count per waiting entry that is not
  `end_of_turn`, by `instance.card_id`. Its scale is 5, as for the staged plane:
  both are counts of cards in a menu's context. Distilled Chaos under Sacred
  Bark can put 6 copies of one type in it, which reads 1.2.
- `ChoiceView` gets the waiting cards, front first, for the TUI.
- `run_obs.h`: `kLayoutVersion` 6, and the asserts: `CombatEnv` 8,773, the run
  observation 11,149.
- The layout digest, with the queued plane's offset in the choice block, since
  swapping it with the staged plane keeps every size.
- Bindings: `CHOICE_QUEUED_SIZE`, beside `CHOICE_STAGED_SIZE`.
- The size assertions in C++ and Python (test_combat_env.cc, test_run_obs.cc,
  test_run_env.py, test_bindings.py).
- Docs:
  - decision-points.md (the choice block);
  - card-queue.md §4 (Q4's correction);
  - observation-space.md;
  - run-env.md §4.2 (the choice row and the totals);
  - v2-spec's observation size (11,149, 6.29× v1.0.0's 1,772).

## 9. Tests

Each builds its fight; none depends on a random draw.
- Double Tap with Headbutt, two cards in the discard: at Headbutt's choice the
  plane counts one Headbutt.
- Duplication with Burning Pact: at its choice the plane counts one Burning
  Pact.
- Distilled Chaos over a built draw pile, Burning Pact on top, then Bash and
  Strike: at Burning Pact's choice the plane counts Bash and Strike once each,
  and Burning Pact, the open choice's source, not at all.
- Once the choice is answered and the queue has played out, the plane is zero.
- An end-of-turn autoplay in the queue is not counted. The state is built
  directly, with a choice pending, since play never produces it (§2).
- The sizes, the scale and the layout digest.
- Each mutation-checked.

## 10. Not in scope

- The TUI's choice screen showing the waiting cards. `ChoiceView` carries
  them, and the TUI follows engine work. If wanted, that is its own task.

## 11. As built (2026-12-19)

As §8, with one addition: the two planes' starts are named,
`kChoiceStagedOffset` and `kChoiceQueuedOffset`, from the start of the choice
block. The writer, the scale, `run_obs.cc`'s card screen and two tests that
computed the staged start by hand now read them, and the layout digest pins
both. `ChoiceView::queued` is bound to Python as `queued`.

The plane is written inside the choice block's `pc.active()` branch, so it is
zero whenever no choice is open, like the rest of the block.

Tests, in tests/test_queued_cards.cc:
- Double Tap with Headbutt: the plane counts one Headbutt. Once the first pick
  is made, the replay opens its own choice, and the plane is empty: the replay
  is that choice's source.
- Double Tap and Duplication with Headbutt: two Headbutts. Not in §9's plan;
  added because no planned test told a count from a flag.
- Duplication with Burning Pact counts one Burning Pact, and the same play
  without Duplication shows an empty plane (§4's aliasing).
- Distilled Chaos taking Burning Pact, Bash and Strike: Bash and Strike once
  each, Burning Pact not at all, `ChoiceView::queued` front first. Answered,
  the queue plays out and the plane is empty.
- An end-of-turn Burn pushed into the queue during a choice is not counted, in
  the plane or the view.
- Every float of the plane has scale 5.
- The sizes: `CombatEnv` 8,773, the run observation 11,149,
  `CHOICE_QUEUED_SIZE` and `CHOICE_STAGED_SIZE` 271, layout version 6 with
  its digest re-pinned.

C++ 1883/1883 (1877 before, plus the 6 above), pytest 220/220.

Ten mutations of the writer, the scale and the view, all caught, each by the
test written for it: counting end-of-turn autoplays (in the plane, and in the
view), counting replays only, counting taken cards only, writing at the
staged plane's offset, scale 10, the view back first, a flag instead of a
count, skipping the front card, and no plane at all. One change is not
observable: writing the plane outside the `pc.active()` branch, since the queue
is empty at every decision point without a choice (§2).
