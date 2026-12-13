#pragma once

#include <array>
#include <cassert>
#include <unordered_map>

#include "card.h"
#include "enemy.h"
#include "status_effect.h"

// POD action value types, split out of action.h (Stage 4c) so that
// CombatState can hold a suspended ActionQueue without a circular include:
// action.h needs CombatState (executors mutate it), while CombatState now
// needs ActionQueue (the paused mid-card queue persists on the state).
// Nothing here depends on CombatState.

namespace minispire {

// Entity addressing: enemy slot index, or kPlayerSlot for the player.
// kNoSlot marks an unused actor/target field.
inline constexpr int kPlayerSlot = -1;
inline constexpr int kNoSlot = -2;


// Helper: look up a stack count in a debuff/power map, returning 0 if absent.
template <typename Effect>
int get_status(const std::unordered_map<Effect, int>& m, Effect e) {
  auto it = m.find(e);
  return it == m.end() ? 0 : it->second;
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

enum class ActionKind {
  // Mutations
  DealDamage,   // actor attacks target for `amount` base damage (one hit)
  DealFixedDamage,  // thorns-type damage (Juggernaut, Combust, Fire Breathing,
                    // Flame Barrier): ignores Strength/Weak/Vulnerable, but IS
                    // absorbed by block. Fires no attack-only enemy triggers.
  DamageAllEnemies,   // fan out fixed damage to every living enemy (Combust,
                      // Fire Breathing) — expands at execution so the target
                      // set is current
  DamageRandomEnemy,  // fixed damage to one uniformly-random living enemy
                      // (Juggernaut) — rolled at execution, per trigger
  DamageRandomEnemyAttack,  // as above but an ATTACK (Strength/Weak/Vulnerable
                            // apply, and it fires the attack-damage hooks) —
                            // Sword Boomerang. Rolled per hit at execution.
  LoseHp,       // direct player HP loss — bypasses block, can kill (ROB-80)
  GainBlock,    // target gains `amount` block; card_block applies Dex/Frail
  GainEnergy,   // player gains `amount` energy
  DrawCards,    // player draws `amount` cards
  ApplyDebuff,  // apply debuff x amount to target (Artifact-checked)
  ApplyPower,   // apply power x amount to target
  RemovePower,  // erase `power` from target (Lagavulin's Metallicize on wake)
  RewriteIntent,  // set target's last_move = move (interrupt the queued intent)
  Wake,           // set target's is_asleep = false
  ExhaustCard,    // put `card` in the exhaust pile (played or generated)
  DiscardCard,    // put `card` in the discard pile
  UpgradeBurns,   // Hexaghost's Inferno: Burns in draw and discard -> Burn+,
                  // 3 Burn+ into discard, and actor's Sears add Burn+ after
  GuardianDefensiveMode,  // the Guardian's Mode Shift ran out: 20 block, the
                          // threshold +10, intent Close Up (target = slot)
  GuardianOffensiveMode,  // Twin Slam, before its hits: open again, and the
                          // re-arm queued at the back (target = slot)
  GuardianRearmModeShift,  // Mode Shift at the threshold, the count reset, and
                           // `amount` block lost (target = slot)
  MultiplyStrength,  // Limit Break: player Strength *= amount
  Heal,        // player regains `amount` HP (Reaper)
  GainMaxHp,   // player's max HP rises by `amount`, and current HP with it
               // (Feed). Both of these existed only as direct calls to the
               // Stage-1 mutators until ROB-91 — an undocumented hole in the
               // single-write-path rule, which is how a fourth one appears.
  // Structure
  TakeTopCard,    // Havoc, Mayhem, Distilled Chaos (StS's PlayTopCardAction):
                  // take the top card of the draw pile, reshuffling first if it
                  // is empty, and put it at the BACK of the card queue to be
                  // played once every action has run (card-queue.md). `target`
                  // is the slot rolled when this was queued; `amount` is 1 for
                  // Havoc's "and Exhaust it".
  MayhemRoll,     // Mayhem, once per stack: roll the target NOW and queue the
                  // TakeTopCard at the back — behind the turn's draw and its
                  // post-draw actions (MayhemPower's wrapper action).
  UpgradeHand,    // Armaments+: upgrade every card in hand
  UpgradeAllPiles,  // Apotheosis: upgrade every upgradable card in hand, draw,
                    // discard AND exhaust. Queued BEFORE the card's own pile
                    // move, because StS never upgrades Apotheosis itself.
  DrawPileToHand,   // Violence: move `amount` random cards of `card_type` from
                    // the draw pile to the hand; overflow past the hand limit
                    // goes to the discard pile
  GainGold,         // Hand of Greed: add `amount` to the fight's gold, which the
                    // run lent and takes back (thievery.md §3); not under
                    // Ectoplasm
  DiscountRandomCardInHand,  // Madness: one random eligible card in hand costs
                             // 0 for the rest of the combat
  CapHandCost,    // Enlightenment: every card in hand costing more than 1 drops
                  // to 1, for this turn or (upgraded) the whole combat
  RemoveAllDebuffs,     // Orange Pellets: clear every debuff on the player at
                        // once. An action rather than a direct map clear so it
                        // goes through the executors like every other mutation.
  RandomizeHandCosts,   // Snecko Oil: every hand card with a cost rolls a new
                        // one, 0-3, for the rest of the combat
                        // (RandomizeHandCostAction)
  RedSkullCombatStart,  // Red Skull's atBattleStart check: +3 Strength if the
                        // player is bloodied when it runs (relic-effects.md
                        // §6.29)
  ObtainPotion,         // Entropic Brew: put `amount` (a PotionId, rolled when
                        // the Brew was drunk) in the first empty slot; Sozu or
                        // a full belt loses it (ObtainPotionAction)
  DrawOpeningHand,      // the fight's first hand, Innate-aware. An ACTION so a
                        // pre-draw relic that pauses for a choice (Toolbox)
                        // parks the draw behind it instead of being overtaken
                        // by it — the decision must be made without seeing the
                        // opening hand.
  CombatStartPostDraw,  // the two relic hooks that follow the opening draw,
                        // queued so they ride behind a parked draw. Turns 2+
                        // fire Hook::TurnStartPostDraw as the turn-start queue
                        // is built, as StS does (card-queue.md §3).
  PlaceOnBottomOfDraw,  // Forethought: the carried card goes UNDER the draw
                        // pile, costing 0 until played. An action rather than
                        // an inline move so the multi-select path and the
                        // single-pick path share one implementation.
  ArmBomb,        // The Bomb: start a fuse at its full length (`card` says
                  // which Bomb, since the two differ only in damage)
  TickBombs,      // The Bomb: end of turn — the slot that has run out fires at
                  // every enemy, then the remaining fuses shift down one
  GenerateCards,  // roll `amount` cards from `gen_pool` into `gen_pile`
                  // (Infernal Blade, Jack of All Trades, Transmutation,
                  // Magnetism). Rolled from the CardRandom stream at execution.
                  // Replaces MakeCardFree, whose pool was every Attack id in
                  // CARD_DATABASE and whose rolls came from the combat stream.
  AddCardToPile,  // generate a card into a pile (Wild Strike's Wound, Power
                  // Through's Wounds, Immolate's Burn, Anger's self-copy).
                  // `amount` is the GeneratedPile.
  EnemyEscape,    // target flees: hp -> 0, NOT a death (no on-death; ROB-74)
  EnemySplit,     // target dies and spawns its split_children at its current
                  // HP (ROB-64) — the reallocation is one flat executor step
  // Bookkeeping
  CardPlayedHook,  // fire Hook::CardPlayed listeners for `card` (Enrage, Rage)
  CheckDeath,      // process deaths recorded this resolution (on-death,
                   // became-last) — replaces the hand-rolled died_slots deferral
  ShuffleDiscardIntoDraw,  // Deep Breath. Distinct from draw_one's automatic
                           // reshuffle, which fires only when the draw pile has
                           // run dry; this happens regardless.
  DiscardHand,     // end of turn: ethereal cards exhaust, the rest discard
                   // (routed through the executors so Feel No Pain / Dark
                   // Embrace see the exhausts)
  RequestChoice,   // PAUSES the drain: build the candidate list for the
                   // ChoiceKind in `amount`, with the settings in `choice`,
                   // and suspend until resolve_choice() supplies an answer
                   // (Stage 4c; docs/design/decision-points.md)
  ApplyChoice,     // apply the answered choice — pushed by resolve_choice(),
                   // carries the chosen CardId in `card`
  StealGold,       // the thief in `actor` takes up to `amount` of the player's
                   // gold, ahead of its hit (thievery.md §3)
  UpgradeRandomCardInHand,  // Warped Tongs: one random upgradable card in hand
                            // upgraded for the rest of combat
                            // (UpgradeRandomCardAction)
  // A new kind goes above this line, and needs kNumActionKinds updated and a
  // row in post_win_rule below.
};

inline constexpr int kNumActionKinds = 52;
static_assert(static_cast<int>(ActionKind::UpgradeRandomCardInHand) ==
                  kNumActionKinds - 1,
              "kNumActionKinds is out of step with the ActionKind enum");

// What a queued action does once every enemy is dead (post-win-queue.md §9).
// StS's clearPostCombatActions keeps HealAction, GainBlockAction,
// UseCardAction and every DAMAGE-typed action, and removes the rest; each kind
// is classified by the StS action it stands for, not by its name.
enum class PostWinRule : uint8_t {
  Unclassified,    // only the fallback below returns this; the static_assert
                   // after post_win_rule rejects it
  Kept,
  KeptAndClears,   // kept, and finishing one while every enemy is dead runs
                   // the filter again, as StS's 25 damage actions do (R1, R2)
  Removed,
  KeptIfUsesCard,  // kept only as the played card's pile move (§9.4)
};

constexpr PostWinRule post_win_rule(ActionKind k) {
  using R = PostWinRule;
  switch (k) {
    // The damage actions: DamageAction, DamageAllEnemiesAction,
    // DamageRandomEnemyAction, SwordBoomerangAction, LoseHPAction, and The
    // Bomb's DamageAllEnemiesAction. All DAMAGE, all call the filter.
    case ActionKind::DealDamage:
    case ActionKind::DealFixedDamage:
    case ActionKind::DamageAllEnemies:
    case ActionKind::DamageRandomEnemy:
    case ActionKind::DamageRandomEnemyAttack:
    case ActionKind::LoseHp:
    case ActionKind::TickBombs:
      return R::KeptAndClears;
    // GainBlockAction (BLOCK, kept by class). Entrench and Second Wind stand
    // for DoubleYourBlockAction and BlockPerNonAttackAction, which StS removes,
    // but each is among its card's first actions with nothing before it that
    // can kill, so neither is ever waiting at a kill (§9.4).
    case ActionKind::GainBlock:
    // HealAction (HEAL, kept by class), RegenAction (DAMAGE), direct heals.
    case ActionKind::Heal:
    // FeedAction (DAMAGE); Fruit Juice and Face of Cleric's direct
    // increaseMaxHp.
    case ActionKind::GainMaxHp:
    // GreedAction (DAMAGE).
    case ActionKind::GainGold:
    // DamageAction.stealGold (DAMAGE).
    case ActionKind::StealGold:
    // SuicideAction (DAMAGE) with SpawnMonsterAction.
    case ActionKind::EnemySplit:
    // UseCardAction's constructor: StS runs it at play, so nothing removes it.
    // What it queues is filtered when it runs after the kill (R3).
    case ActionKind::CardPlayedHook:
    // AbstractMonster.die, called inside the damage action. Also returns a
    // dead thief's gold.
    case ActionKind::CheckDeath:
    // Direct calls in StS, not queued actions: Lagavulin's damage wake, the
    // Guardian's mode shift in damage(), and the post-draw relic hooks.
    case ActionKind::Wake:
    case ActionKind::GuardianDefensiveMode:
    case ActionKind::CombatStartPostDraw:
      return R::Kept;
    // UseCardAction when it is the played card's pile move; ExhaustAction,
    // ExhaustSpecificCardAction, DiscardAction, MakeTempCardInDiscardAction or
    // DiscardAtEndOfTurnAction otherwise.
    case ActionKind::ExhaustCard:
    case ActionKind::DiscardCard:
      return R::KeptIfUsesCard;
    case ActionKind::GainEnergy:              // GainEnergyAction (none)
    case ActionKind::DrawCards:               // DrawCardAction (DRAW)
    case ActionKind::ApplyDebuff:             // ApplyPowerAction (POWER)
    case ActionKind::ApplyPower:              // ApplyPowerAction (POWER)
    case ActionKind::RemovePower:             // RemoveSpecificPowerAction
    case ActionKind::RewriteIntent:           // SetMoveAction (none)
    case ActionKind::UpgradeBurns:            // BurnIncreaseAction (WAIT)
    case ActionKind::GuardianOffensiveMode:   // ChangeStateAction (SPECIAL)
    case ActionKind::GuardianRearmModeShift:  // ApplyPowerAction (POWER)
    case ActionKind::MultiplyStrength:        // LimitBreakAction (WAIT)
    case ActionKind::TakeTopCard:             // PlayTopCardAction (WAIT)
    case ActionKind::MayhemRoll:              // MayhemPower's action (none)
    case ActionKind::UpgradeHand:             // ArmamentsAction
    case ActionKind::UpgradeAllPiles:         // ApotheosisAction (WAIT)
    case ActionKind::DrawPileToHand:          // DrawPileToHandAction
    case ActionKind::DiscountRandomCardInHand:  // MadnessAction
    case ActionKind::CapHandCost:             // EnlightenmentAction
    case ActionKind::RemoveAllDebuffs:        // RemoveDebuffsAction (none)
    case ActionKind::RandomizeHandCosts:      // RandomizeHandCostAction
    case ActionKind::RedSkullCombatStart:     // Red Skull's action (none)
    case ActionKind::ObtainPotion:            // ObtainPotionAction (SPECIAL)
    case ActionKind::DrawOpeningHand:         // DrawCardAction (DRAW)
    case ActionKind::PlaceOnBottomOfDraw:     // ForethoughtAction
    case ActionKind::ArmBomb:                 // ApplyPowerAction (POWER)
    case ActionKind::GenerateCards:           // MakeTempCardInHandAction etc.
    case ActionKind::AddCardToPile:           // MakeTempCardIn*Action
    case ActionKind::EnemyEscape:             // EscapeAction (TEXT)
    case ActionKind::ShuffleDiscardIntoDraw:  // ShuffleAction (SHUFFLE)
    case ActionKind::DiscardHand:             // DiscardAtEndOfTurnAction (none)
    case ActionKind::RequestChoice:           // the choice's own action
    case ActionKind::ApplyChoice:             // the same action's second half
    case ActionKind::UpgradeRandomCardInHand:  // UpgradeRandomCardAction
      return R::Removed;
  }
  return R::Unclassified;
}

constexpr bool every_action_kind_classified() {
  for (int i = 0; i < kNumActionKinds; ++i) {
    if (post_win_rule(static_cast<ActionKind>(i)) == PostWinRule::Unclassified) {
      return false;
    }
  }
  return true;
}
static_assert(every_action_kind_classified(),
              "an ActionKind has no post-win rule: add it to post_win_rule "
              "(post-win-queue.md §9.3)");

// Does the filter run again after this kind finishes (R1)?
constexpr bool clears_after_win(ActionKind k) {
  return post_win_rule(k) == PostWinRule::KeptAndClears;
}

// A small, clone-safe tagged value. No closures, no pointers into state —
// actors and targets are slot indices / enums. Extend fields as kinds demand
// (POD only).
struct Action {
  ActionKind kind;
  int actor = kNoSlot;   // damage source: kPlayerSlot or an enemy slot
  // Recipient: kPlayerSlot or an enemy slot. TakeTopCard (Havoc, Mayhem,
  // Distilled Chaos) carries the slot rolled when it was QUEUED, from the
  // card-random stream — StS's PlayTopCardAction takes its monster as an
  // argument (potion-effects.md T3, T4). kNoSlot when no enemy was alive.
  int target = kNoSlot;
  int amount = 0;
  // For card-carrying kinds. None means "this action carries no card", which
  // is the truth for most kinds: an enemy's DealDamage, a Mayhem PlayCard that
  // takes the top of the draw pile, a relic's RequestChoice. It defaulted to
  // Strike, and that silently became a REAL answer wherever an unset field was
  // read — Toolbox's choice reported Strike as the card that opened it.
  //
  // Every executor that reads this field was audited when the default changed:
  // each either sets it at every push site (ExhaustCard, DiscardCard,
  // CardPlayedHook, AddCardToPile, ArmBomb, PlaceOnBottomOfDraw, and the
  // Double Tap replay) or never reads it on the cardless path.
  CardId card = CardId::None;
  // Strength multiplier for this hit (Heavy Blade's 3x/5x, Stage 4b), read
  // only by DamageRandomEnemyAttack, the one player hit whose damage is
  // computed at execution (curse-effects.md §3.8). A targeted DealDamage
  // carries damage that already includes it. Explicit rather than re-derived
  // from `card`, whose default would silently stand in for "no card".
  int strength_mult = 1;
  Debuff debuff = Debuff::None;    // ApplyDebuff payload
  Power power = Power::None;       // ApplyPower / RemovePower payload
  // DrawPileToHand payload: which card type to filter the draw pile by. A
  // separate field rather than reusing `card`, which names a specific card —
  // Violence wants "any Attack", not "this Attack".
  CardType card_type = CardType::Attack;
  // GenerateCards payload: which pool, where the cards land, and what happens
  // to them on arrival.
  GenerationPool gen_pool = GenerationPool::None;
  GeneratedPile gen_pile = GeneratedPile::Hand;
  bool gen_upgraded = false;        // Transmutation+
  bool gen_free_this_turn = false;  // Transmutation, Infernal Blade: turn layer
  bool gen_free_this_combat = false;  // Chrysalis, Metamorphosis: combat layer
  // CapHandCost: does the cap also reach the combat layer (Enlightenment+)?
  bool cost_cap_for_combat = false;
  // DiscountRandomCardInHand: which cost layer the 0 goes on — Madness writes
  // the combat layer, Mummified Hand the turn layer (§6.27).
  CostLayer discount_layer = CostLayer::None;
  MoveName move = MoveName::None;  // RewriteIntent payload
  bool card_block = false;  // GainBlock from a played card: apply Dex/Frail
  // ExhaustCard / DiscardCard that is the played card's own pile move, StS's
  // UseCardAction, which survives the post-win filter when other exhausts and
  // discards do not (post-win-queue.md §9.4). Set only where a played card is
  // sent to its pile: handle_play_card, resolve_queued_play and
  // resolve_end_of_turn_card.
  bool uses_card = false;
  // ApplyDebuff on the player: StS's isSourceMonster argument, set by a player
  // effect. Doubt and Shame construct their Weak and Frail with it true, so a
  // new one starts just applied (curse-effects.md §3.2). An enemy actor implies
  // it; this is for the cases where the source is not an enemy.
  bool as_source_monster = false;
  // RequestChoice: what the choice may do; ApplyChoice: the copies and cost-0
  // it applies with (potion-effects.md S1). Replaced a bare `copies`, which was
  // the only setting back when a choice's other settings came from its card.
  ChoiceSettings choice{};
  // Per-instance card state for card-moving kinds (ExhaustCard, DiscardCard,
  // AddCardToPile). Carried alongside `card` so a Rampage returning to the
  // discard pile keeps its accumulated bonus, and an upgraded Searing Blow
  // keeps its counter. Zero for cards with no instance state.
  //
  // The cost layers belong to the same family and for the same reason: a
  // Madness-discounted card discarded at end of turn must still be free when it
  // is drawn again. Leaving them out silently reset every combat discount at
  // the turn boundary — two tests caught it.
  int card_bonus_damage = 0;
  int card_upgrades = 0;
  int card_combat_cost = kNoCostOverride;
  int card_turn_cost = kNoCostOverride;
  bool card_free_once = false;

  // Rebuild the card instance this action carries.
  Card as_card() const {
    Card c{card, card_bonus_damage, card_upgrades};
    c.combat_cost = card_combat_cost;
    c.turn_cost = card_turn_cost;
    c.free_once = card_free_once;
    return c;
  }

  // Carry one card's full instance state onto this action. Preferred over
  // setting the fields one at a time, which is how the cost override came to be
  // dropped at three of the four call sites.
  void carry(const Card& c) {
    card = c.card_id;
    card_bonus_damage = c.bonus_damage;
    card_upgrades = c.upgrades;
    card_combat_cost = c.combat_cost;
    card_turn_cost = c.turn_cost;
    card_free_once = c.free_once;
  }
};

// Does this queued action survive the post-win filter (post-win-queue.md §9)?
constexpr bool kept_after_win(const Action& a) {
  switch (post_win_rule(a.kind)) {
    case PostWinRule::Kept:
    case PostWinRule::KeptAndClears:
      return true;
    case PostWinRule::KeptIfUsesCard:
      return a.uses_card;
    case PostWinRule::Removed:
    case PostWinRule::Unclassified:
      return false;
  }
  return false;
}

// Fixed-capacity ring buffer (no steady-state allocation — constraint §3.3).
// push_back ≈ StS addToBottom (the default); push_front ≈ addToTop
// ("immediately next"). Capacity covers the worst realistic card (X-cost
// multi-hit AoE at high energy) with a wide margin; overflow is a bug.
class ActionQueue {
 public:
  bool empty() const { return count_ == 0; }

  void push_back(const Action& a) {
    assert(count_ < kCapacity && "ActionQueue overflow");
    buf_[(head_ + count_) % kCapacity] = a;
    ++count_;
  }

  void push_front(const Action& a) {
    assert(count_ < kCapacity && "ActionQueue overflow");
    head_ = (head_ + kCapacity - 1) % kCapacity;
    buf_[head_] = a;
    ++count_;
  }

  Action pop_front() {
    assert(count_ > 0 && "pop from empty ActionQueue");
    Action a = buf_[head_];
    head_ = (head_ + 1) % kCapacity;
    --count_;
    return a;
  }

  int size() const { return count_; }

  // Keep, in order, the actions from position `from` on that `keep` accepts;
  // the ones before `from` are untouched. The post-win filter
  // (post-win-queue.md §9.2) is the one user.
  template <typename Keep>
  void retain(Keep keep, int from = 0) {
    int out = from;
    for (int i = from; i < count_; ++i) {
      const Action a = buf_[(head_ + i) % kCapacity];
      if (keep(a)) buf_[(head_ + out++) % kCapacity] = a;
    }
    count_ = out;
  }

 private:
  static constexpr int kCapacity = 128;
  std::array<Action, kCapacity> buf_;
  int head_ = 0;
  int count_ = 0;
};

// Which pile a replayed card's original went to when it was played.
enum class OriginPile : uint8_t { None, Discard, Exhaust };

// One card waiting in the card queue (docs/design/card-queue.md): a card that
// something other than the player is playing. StS's CardQueueItem.
struct QueuedPlay {
  Card instance{CardId::Strike};  // the copy to play, with its instance state
  int target = kNoSlot;           // enemy slot, rolled or inherited
  // A Double Tap / Duplication copy — StS's purgeOnUse: it enters no pile and
  // is never replayed itself.
  bool replay = false;
  // The raw X an X-cost card plays at — StS's energyOnUse. A replay's is the
  // original play's X; a card taken off the draw pile's is the player's energy
  // when it was taken (card-queue.md §3.2). Chemical X is added at play.
  int x = 0;
  // Havoc's exhaustOnUseOnce: the card exhausts whether or not it is played.
  bool exhausts = false;
  // A replay shares its original's uuid in StS (makeSameInstanceOf), so
  // Rampage's growth reaches the original and every sibling replay
  // (GetAllInBattleInstances; task #44). The engine has no uuid, so a replay
  // carries the link: a lineage number shared with its siblings, and the
  // original's identity and the pile it went to. 0 = no lineage.
  int lineage = 0;
  Card original{CardId::Strike};
  OriginPile original_pile = OriginPile::None;
  // An end-of-turn autoplay: Burn, Decay, Regret, Doubt or Shame, queued from
  // the hand when the turn ends (curse-effects.md §3.1). StS's
  // dontTriggerOnUseCard: no on-play hooks, no play count, no Pain, no Blue
  // Candle. Only the card's end-of-turn effect, then its discard.
  bool end_of_turn = false;
  // Regret's HP loss: the hand size when it was queued, which counts Regret
  // itself and every other card still in hand (StS sets magicNumber in
  // triggerOnEndOfTurnForPlayingCard). Unused by the other autoplays.
  int hand_count = 0;
};

// The card queue (card-queue.md): cards waiting to be played once every
// pending action has run, which is when StS's GameActionManager reads its
// cardQueue. A replay goes to the FRONT, right behind the card that spawned it
// (addCardQueueItem(copy, true)); a card taken off the draw pile goes to the
// BACK (NewQueueCardAction). Fixed-capacity and POD, so clone() stays a plain
// copy, as for ActionQueue.
class CardQueue {
 public:
  bool empty() const { return count_ == 0; }
  int size() const { return count_; }
  void clear() { count_ = 0; head_ = 0; }

  void push_back(const QueuedPlay& p) {
    assert(count_ < kCapacity && "CardQueue overflow");
    buf_[(head_ + count_) % kCapacity] = p;
    ++count_;
  }

  void push_front(const QueuedPlay& p) {
    assert(count_ < kCapacity && "CardQueue overflow");
    head_ = (head_ + kCapacity - 1) % kCapacity;
    buf_[head_] = p;
    ++count_;
  }

  QueuedPlay pop_front() {
    assert(count_ > 0 && "pop from empty CardQueue");
    QueuedPlay p = buf_[head_];
    head_ = (head_ + 1) % kCapacity;
    --count_;
    return p;
  }

  // The i-th waiting card, front first.
  const QueuedPlay& at(int i) const {
    assert(i >= 0 && i < count_);
    return buf_[(head_ + i) % kCapacity];
  }
  QueuedPlay& at(int i) {
    assert(i >= 0 && i < count_);
    return buf_[(head_ + i) % kCapacity];
  }

 private:
  // Distilled Chaos under Sacred Bark takes 6; Mayhem stacks and replays add a
  // few more. Overflow is a bug.
  static constexpr int kCapacity = 16;
  std::array<QueuedPlay, kCapacity> buf_{};
  int head_ = 0;
  int count_ = 0;
};

}  // namespace minispire
