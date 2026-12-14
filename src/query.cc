#include "query.h"

#include <cassert>
#include <cstring>

#include "action.h"     // get_status
#include "turn_loop.h"  // STARTING_HAND_SIZE

namespace minispire {

namespace {

// Does this card's display name contain "Strike"? Perfected Strike's bonus is
// a NAME-substring rule in StS ("counts ALL cards with the word Strike in its
// title"), not a card-id list — so it automatically covers Strike, Strike+,
// Twin Strike, Pommel Strike, and Perfected Strike itself as the pool grows.
bool is_strike_named(CardId id) {
  return std::strstr(CARD_DATABASE.at(id).name, "Strike") != nullptr;
}

// Count "Strike"-named cards in the player's DECK: hand + draw + discard.
// The exhaust pile does NOT count — in StS1 exhausting a Strike reduces
// Perfected Strike's damage (verified; the StS2 rework added exhaust, we model
// StS1). The played Perfected Strike is in flight (already out of hand) when
// this is computed, so it counts itself via the +1 at the call site.
int count_strikes_in_deck(const CombatState& state) {
  int n = 0;
  for (const Card& c : state.current_hand) n += is_strike_named(c.card_id);
  for (const Card& c : state.draw_pile) n += is_strike_named(c.card_id);
  for (const Card& c : state.discard_pile) n += is_strike_named(c.card_id);
  return n;
}

}  // namespace

bool corruption_frees_skill(const CombatState& state, CardId card) {
  return CARD_DATABASE.at(card).type == CardType::Skill &&
         get_status(state.character.powers, Power::Corruption) > 0;
}

int hand_size(const CombatState& state) {
  return STARTING_HAND_SIZE +
         (state.has_relic(RelicId::SneckoEye) ? kSneckoEyeExtraDraw : 0);
}

namespace {

// What a copy with NO instance state would cost — the answer for a CardId with
// no copy in hand (the TUI asking about a card in a pile).
//
// Kept apart from the instance path deliberately. Folding the two together made
// them mutually recursive in effect once: asking an undiscounted copy what it
// costs found a DIFFERENT discounted copy in hand and answered 0, so every copy
// looked free and the cheapest-copy search picked an arbitrary one.
int fresh_copy_cost(const CombatState& state, CardId card) {
  const CardData& data = CARD_DATABASE.at(card);
  // No Corruption here: StS writes Corruption's 0 into a copy's layers, at
  // its application and when the copy reaches the hand (pile-costs.md §4.1),
  // so a copy with no instance state shows its printed cost.
  // Blood for Blood: a copy made now starts reduced by every HP-loss event so
  // far (decompiled makeCopy, `updateCost(-damagedThisCombat)`).
  if (data.cost_drops_per_hp_loss) {
    const int reduced = data.cost - state.character.hp_loss_events;
    return reduced < 0 ? 0 : reduced;
  }
  return data.cost;
}

}  // namespace

int instance_effective_cost(const CombatState& state, const Card& card) {
  const CardData& data = CARD_DATABASE.at(card.card_id);
  if (data.cost == kXCost) return kXCost;  // "spend all" — not a number
  // The copy's own layers, which are what the player reads off THAT card
  // (colorless-effects.md D2). They never consult other copies. Corruption is
  // in them: StS writes its 0 where it does (pile-costs.md §4.1), so a Skill
  // in a pile can show a cost under Corruption, as it does in StS. Paying is
  // a separate rule (C6, handle_play_card).
  if (card.free_once) return 0;
  return turn_layer_cost(card);
}

int cost_column(const CombatState& state, const Card& card) {
  const CardData& data = CARD_DATABASE.at(card.card_id);
  if (data.cost == kXCost || data.unplayable) return 0;
  const int cost = instance_effective_cost(state, card);
  assert(cost >= 0 && cost <= kMaxCardCost &&
         "an effective cost outside the action space's cost columns");
  return cost;
}

namespace {

// How long a copy's discount lasts, as the order to spend it in: 0 expires at
// end of turn, 1 survives being played, 2 is spent by playing.
int discount_durability(const Card& c) {
  if (c.free_once) return 2;
  if (c.turn_cost != kNoCostOverride) return 0;
  return 1;
}

}  // namespace

bool taken_before(const Card& a, const Card& b) {
  const int da = discount_durability(a);
  const int db = discount_durability(b);
  if (da != db) return da < db;
  return a.sorts_before(b);
}

int potion_potency(const CombatState& state, PotionId id) {
  const int base = potion_base_potency(id);
  return state.has_relic(RelicId::SacredBark) ? base * 2 : base;
}

bool potion_can_be_drunk(const CombatState& state, PotionId id) {
  if (state.outcome != Outcome::InProgress) return false;
  // Rob, 2026-10-04 (Q8): not while a card choice is open. StS may allow it;
  // it changes no outcome, so it is not listed as a divergence.
  if (state.pending_choice.active()) return false;
  // SmokeBomb.canUse: not against a boss (§5.5).
  if (id == PotionId::SmokeBomb && state.is_boss) return false;
  return potion_effect_implemented(id);
}

int effective_cost(const CombatState& state, CardId card) {
  const CardData& data = CARD_DATABASE.at(card);
  if (data.cost == kXCost) return kXCost;  // "spend all" — not a number

  // The CHEAPEST copy in hand. A per-type answer: a play pays its own copy's
  // cost (v2-spec.md §6.5). With no copy in hand — the TUI asking about a card
  // in a pile — this is the type's cost.
  int best = -1;
  for (const Card& c : state.current_hand) {
    if (c.card_id != card) continue;
    const int cost = instance_effective_cost(state, c);
    if (best < 0 || cost < best) best = cost;
  }
  return best >= 0 ? best : fresh_copy_cost(state, card);
}

bool block_resets_at_turn_start(const CombatState& state) {
  // Barricade: block is NOT removed at the start of your turn.
  return get_status(state.character.powers, Power::Barricade) == 0;
}

int block_after_turn_start(const CombatState& state) {
  const int current = state.character.current_block;
  // Three cases, not two — which is why this returns an amount rather than the
  // bool it replaced at the call site. Barricade keeps everything, Calipers
  // loses exactly 15 (wiki-confirmed), otherwise all block goes.
  //
  // Barricade wins when both are held: "block is not removed" is strictly
  // stronger than "lose 15 rather than all".
  if (!block_resets_at_turn_start(state)) return current;
  if (state.has_relic(RelicId::Calipers)) {
    const int kept = current - 15;
    return kept > 0 ? kept : 0;
  }
  return 0;
}

int energy_after_turn_start(const CombatState& state) {
  const int allowance = state.character.energy_per_turn;
  // Ice Cream: "Energy is now conserved between turns." StS implements this in
  // EnergyManager::recharge(), which ADDS the allowance when the relic is held
  // and otherwise replaces the total — IceCream.java itself is an empty class
  // with no hooks, which is why this lives in the query layer and not in a
  // relic arm. No cap: leftover energy accumulates for as long as it goes
  // unspent.
  if (state.has_relic(RelicId::IceCream)) {
    return state.character.energy + allowance;
  }
  return allowance;
}

int reduce_player_hp_loss(const CombatState& state, int amount,
                          bool from_attack) {
  if (amount <= 0) return amount;
  // Torii first, then Tungsten Rod. The wiki states the order outright on the
  // Tungsten Rod page ("Torii activates before Tungsten Rod"), and it changes
  // the result: a 5-damage hit becomes 1 and then 0, where the other order
  // would leave 4.
  //
  // Torii takes ATTACK damage only, 2 through 5, reduced to 1 — StS's
  // onAttacked excludes DamageType HP_LOSS and THORNS and requires an attacker.
  // Damage of exactly 1 is already at the floor and is left alone. It applies
  // per HIT, which falls out of being called from the per-hit damage path: the
  // wiki's example is a 4x3 attack landing as 1x3.
  if (from_attack && state.has_relic(RelicId::Torii) && amount > 1 &&
      amount <= 5) {
    amount = 1;
  }
  // Tungsten Rod applies to ALL HP loss, not only attacks — StS hooks it as
  // onLoseHpLast, after every other reduction.
  if (state.has_relic(RelicId::TungstenRod)) {
    amount -= 1;
    if (amount < 0) amount = 0;
  }
  return amount;
}

int boost_player_heal(const CombatState& state, int amount) {
  if (amount <= 0) return amount;
  // Magic Flower: "Healing is 50% more effective during combat." The
  // combat-only condition IS the relic — MagicFlower.onPlayerHeal returns the
  // amount untouched unless RoomPhase.COMBAT — so taking a CombatState is not
  // an accident of where this lives. A rest site's heal, Meal Ticket's and
  // Eternal Feather's never reach here, and must not.
  //
  // Round HALF UP, which StS gets from MathUtils.round = floor(x + 0.5) and the
  // wiki states outright. Done in integers: (n * 3 + 1) / 2 is exactly that for
  // x1.5, and keeps a cross-platform-critical number off the float path.
  if (state.has_relic(RelicId::MagicFlower)) {
    amount = (amount * kMagicFlowerHealNumerator +
              kMagicFlowerHealDenominator / 2) /
             kMagicFlowerHealDenominator;
  }
  return amount;
}

bool player_is_immune_to(const CombatState& state, Debuff d) {
  // Ginger and Turnip. The ORDER matters and is the detail the wiki is explicit
  // about: both trigger BEFORE Artifact, so a player holding Ginger who would
  // receive Weak keeps their Artifact charge. Checking immunity after Artifact
  // — the natural place, since Artifact is already first in apply_debuff —
  // would burn a charge on a debuff that was never going to land.
  switch (d) {
    case Debuff::Weak:
      return state.has_relic(RelicId::Ginger);
    case Debuff::Frail:
      return state.has_relic(RelicId::Turnip);
    default:
      return false;
  }
}

int relic_bonus_energy(const CombatState& state, bool elite_or_boss) {
  // The boss energy relics. Each reads "Gain 1 Energy at the start of each
  // turn", which is exactly what energy_per_turn means here, so this is summed
  // once at setup rather than fired every turn. Safe because no relic is gained
  // mid-combat.
  //
  // They STACK: holding two is +2. Nothing in the game prevents it, and the
  // Ironclad can hold several boss relics in a full run.
  static const RelicId kFlatEnergyRelics[] = {
      RelicId::CoffeeDripper, RelicId::FusionHammer, RelicId::Ectoplasm,
      RelicId::PhilosophersStone, RelicId::MarkOfPain, RelicId::RunicDome,
      RelicId::CursedKey, RelicId::BustedCrown, RelicId::Sozu,
      RelicId::VelvetChoker,
  };
  int bonus = 0;
  for (RelicId id : kFlatEnergyRelics) {
    if (state.has_relic(id)) ++bonus;
  }
  // Slaver's Collar is the one conditional member: "During Boss and Elite
  // combats, gain 1 Energy at the start of your turn." In a normal fight it
  // does nothing at all.
  if (elite_or_boss && state.has_relic(RelicId::SlaversCollar)) ++bonus;
  return bonus;
}

bool hand_discards_at_turn_end(const CombatState& state) {
  // Runic Pyramid: the hand is kept. Ethereal cards still EXHAUST (a different
  // fate from discarding) — see the DiscardHand executor. Cards with an
  // end-of-turn effect still leave too, but earlier: they play from the card
  // queue before the hand is discarded (curse-effects.md §3.1).
  return !state.has_relic(RelicId::RunicPyramid);
}

bool can_draw(const CombatState& state) {
  // Battle Trance: no additional draws for the rest of this turn.
  return get_status(state.character.debuffs, Debuff::NoDraw) == 0;
}

int base_card_damage(const CombatState& state, CardId card) {
  const CardData& data = CARD_DATABASE.at(card);
  switch (data.damage_rule) {
    case DamageRule::Normal:
      return data.damage;
    case DamageRule::EqualToBlock:
      // Body Slam: damage = the player's current block at resolution time.
      return state.character.current_block;
    case DamageRule::EqualToDrawPile:
      // Mind Blast: damage = cards left in the draw pile. Read at resolution,
      // after the card has left the hand — so playing it never changes its own
      // number, and any draw earlier in the same turn already shrank the pile.
      return static_cast<int>(state.draw_pile.size());
    case DamageRule::PerStrikeInDeck:
      // Perfected Strike: base + bonus per "Strike"-named card. +1 counts the
      // card being played, which is in flight (out of hand) at this point.
      return data.damage +
             data.damage_rule_amount * (count_strikes_in_deck(state) + 1);
    case DamageRule::SearingBlow:
      // Depends on the card INSTANCE's upgrade count, so it cannot be answered
      // from the type alone — instance_card_damage handles it. Reaching here
      // means a caller used the type-level query on a per-instance card;
      // return the id's own baseline rather than silently reporting 0.
      return card == CardId::SearingBlowPlus ? 16 : 12;
  }
  return data.damage;
}

int instance_card_damage(const CombatState& state, const Card& card) {
  const CardData& data = CARD_DATABASE.at(card.card_id);
  if (data.damage_rule == DamageRule::SearingBlow) {
    // n(n+7)/2 + 12 at n upgrades — matches the wiki's published progression
    // (12, 16, 21, 27, 34, 42, ...). Unbounded by design.
    //
    // The upgrade count is carried by the card's IDENTITY up to the cap
    // (ROB-87): each rung is its own CardId, so Card::upgrades is overflow-only
    // and non-zero solely above rung 5. This also retires the ROB-85
    // SearingBlowPlus patch — that id is simply rung 1 now, and a
    // default-constructed Card{SearingBlowPlus} can no longer read as
    // unupgraded.
    const int n = searing_blow_rung(card.card_id) + card.upgrades;
    return n * (n + 7) / 2 + 12;
  }
  // Rampage's accumulated bonus rides on the instance; every other rule is
  // type-level.
  int damage = base_card_damage(state, card.card_id) + card.bonus_damage;

  // Strike Dummy: +3 to any card with "Strike" in its NAME — the same
  // name-based test Perfected Strike uses, not a card-type or id check. Applied
  // to the card's damage (so Strength and Vulnerable then scale the boosted
  // number), which is what makes it a query-layer modifier rather than a hook.
  if (state.has_relic(RelicId::StrikeDummy) && is_strike_named(card.card_id)) {
    damage += 3;
  }
  return damage;
}

float vulnerable_damage_multiplier(const CombatState& state) {
  // Paper Phrog: Vulnerable enemies take 75% more rather than 50%
  // (wiki-confirmed). A multiplier rather than a flag, because the two are the
  // same rule at different magnitudes.
  return state.has_relic(RelicId::PaperPhrog) ? 1.75f : 1.5f;
}

float player_vulnerable_multiplier(const CombatState& state) {
  // Odd Mushroom: a Vulnerable player takes 25% more from NORMAL damage rather
  // than 50% (VulnerablePower.atDamageReceive). An enemy attack is NORMAL; the
  // callers are the hit itself and the intent a human reads.
  return state.has_relic(RelicId::OddMushroom) ? 1.25f : 1.5f;
}

int boot_adjusted_damage(const CombatState& state, int unblocked) {
  // The Boot: raise 4-or-less UNBLOCKED attack damage to 5.
  //
  // Three details the wiki is explicit about and all of which are easy to get
  // wrong:
  //   1. It applies to the damage remaining AFTER block, not to the card's
  //      damage — an attack fully absorbed by block stays absorbed.
  //   2. Zero is excluded. An attack reduced to 0 (negative Strength, or fully
  //      blocked) is NOT raised to 5, so the range is [1, 4].
  //   3. It applies after Intangible-style damage limits, so a 1-damage cap
  //      still becomes 5.
  //
  // sts_lightspeed does not implement this relic at all (relic-effects.md
  // §2.2), so the wiki is the only source and there is nothing to cross-check
  // it against.
  if (!state.has_relic(RelicId::TheBoot)) return unblocked;
  if (unblocked <= 0 || unblocked >= 5) return unblocked;
  return 5;
}

int strength_multiplier(CardId card) {
  // Heavy Blade: Strength affects it 3x (5x upgraded).
  const int m = CARD_DATABASE.at(card).strength_mult;
  return m > 0 ? m : 1;
}

bool is_playable(const CombatState& state, CardId card) {
  const CardData& data = CARD_DATABASE.at(card);
  if (data.unplayable) {
    // Medical Kit: "Unplayable Status cards can now be played." Blue Candle is
    // the curse equivalent: AbstractCard.canUse lets a curse through when it is
    // held (curse-effects.md §3.6). Slimed is untouched either way: it is
    // already playable by design (cost 1, exhausts on play), exactly as in StS.
    const bool medical_kit_status =
        data.type == CardType::Status && state.has_relic(RelicId::MedicalKit);
    const bool blue_candle_curse =
        data.type == CardType::Curse && state.has_relic(RelicId::BlueCandle);
    if (!medical_kit_status && !blue_candle_curse) return false;  // ROB-65
  }
  // Normality and Velvet Choker cap the cards played this turn. Both are
  // canPlay checks inside StS's hasEnoughEnergy, so they bind every card,
  // including one Havoc or Mayhem plays from the card queue, and a curse Blue
  // Candle would let through — Normality included (curse-effects.md §3.3).
  // Normality only while it is in hand: exhausting it lifts the cap.
  const int played = state.character.cards_played_this_turn;
  if (state.has_relic(RelicId::VelvetChoker) && played >= kVelvetChokerCards) {
    return false;
  }
  for (const Card& c : state.current_hand) {
    const int cap = CARD_DATABASE.at(c.card_id).cards_playable_cap_in_hand;
    if (cap > 0 && played >= cap) return false;
  }
  // Entangle blocks all Attack-type cards for a turn (ROB-75).
  if (data.type == CardType::Attack &&
      get_status(state.character.debuffs, Debuff::Entangle) > 0) {
    return false;
  }
  // Clash: only playable if every OTHER card in hand is an Attack. The Clash
  // being played is still in hand when the mask is computed, and it's itself an
  // Attack, so a plain "all cards in hand are Attacks" check is equivalent.
  if (data.attacks_only_in_hand) {
    for (const Card& c : state.current_hand) {
      if (CARD_DATABASE.at(c.card_id).type != CardType::Attack) return false;
    }
  }
  // Secret Technique / Secret Weapon: the DRAW PILE must hold a card of the
  // required type. In StS the card greys out with "no valid cards" rather than
  // resolving to nothing, so this is legality, not a fizzling effect — and
  // legality belongs here, where the mask and resolution both read it.
  if (data.requires_draw_pile_type) {
    bool found = false;
    for (const Card& c : state.draw_pile) {
      if (CARD_DATABASE.at(c.card_id).type == data.required_draw_pile_type) {
        found = true;
        break;
      }
    }
    if (!found) return false;
  }
  return true;
}

}  // namespace minispire
