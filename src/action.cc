#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

#include "action.h"
#include "action_types.h"
#include "query.h"      // can_draw (Battle Trance)
#include "turn_loop.h"  // compute_attack_damage, HAND_SIZE_LIMIT

namespace minispire {

// ---------------------------------------------------------------------------
// Centralized mutators (Stage 1). EVERY gameplay stat mutation flows through
// these — they are the hook points of the action-queue architecture:
// Juggernaut fires inside gain_block, Rupture inside lose_player_hp, Feel No
// Pain / Dark Embrace inside move_to_exhaust, etc. Convention: no other code
// assigns to hp/block/energy or pushes to exhaust/discard for gameplay
// reasons.
// ---------------------------------------------------------------------------

void apply_damage_to_hp_block(int& hp, int& block, int amount) {
  int blocked = std::min(amount, block);
  block -= blocked;
  hp -= (amount - blocked);
  if (hp < 0) hp = 0;
}

void gain_block(CombatState& state, int slot, int amount) {
  if (amount <= 0) return;
  if (slot == kPlayerSlot) {
    state.character.current_block += amount;
  } else if (slot >= 0 && slot < static_cast<int>(state.enemies.size())) {
    state.enemies[slot].current_block += amount;
  }
}

// Buffer: prevent the next `stacks` times you would LOSE HP. Spends one stack,
// and only when HP would actually be lost — a fully blocked hit or a 0-damage
// attack spends nothing, which the wiki calls out as a deliberate fix.
//
// Returns true if the loss was absorbed.
bool buffer_absorbs_hp_loss(CombatState& state) {
  auto it = state.character.powers.find(Power::Buffer);
  if (it == state.character.powers.end() || it->second <= 0) return false;
  if (--it->second <= 0) state.character.powers.erase(it);
  return true;
}

// Intangible caps ANY incoming damage or HP loss at 1. Applied BEFORE block, so
// 20 damage into 5 block becomes 1 damage that the block then absorbs entirely
// — the cap is on the incoming number, not on what reaches HP.
int intangible_capped(const CombatState& state, int amount) {
  if (amount <= 0) return amount;
  if (get_status(state.character.powers, Power::Intangible) <= 0) return amount;
  return 1;
}

// An action to resolve NEXT, from code that has no queue (StS's addToTop).
// drain moves it to the front once the current action is done (§6.29).
void stage_top(CombatState& state, const Action& a) {
  assert(state.staged_top_count < CombatState::kMaxStagedTop &&
         "staged_top overflow");
  state.staged_top[state.staged_top_count++] = a;
}

// Red Skull's +3 or -3 Strength, as an ApplyPowerAction on addToTop. Through
// the ApplyPower executor, so Artifact can negate the -3.
void stage_red_skull_strength(CombatState& state, int amount) {
  Action a;
  a.kind = ActionKind::ApplyPower;
  a.target = kPlayerSlot;
  a.power = Power::Strength;
  a.amount = amount;
  stage_top(state, a);
}

// The crossings of half HP (relic-effects.md §6.29). StS's isBloodied is set
// in AbstractPlayer.damage and cleared in heal, and each relic answers in
// onBloodied / onNotBloodied. Red Skull is the only one with an effect; its
// flag changes here, at once, and the Strength resolves next.
void cross_into_bloodied(CombatState& state) {
  Character& c = state.character;
  if (c.bloodied || 2 * c.hp > c.max_hp) return;
  c.bloodied = true;
  if (state.has_relic(RelicId::RedSkull) && !c.red_skull_active) {
    c.red_skull_active = true;
    stage_red_skull_strength(state, kRedSkullStrength);
  }
}

void cross_out_of_bloodied(CombatState& state) {
  Character& c = state.character;
  if (!c.bloodied || 2 * c.hp <= c.max_hp) return;
  c.bloodied = false;
  if (!state.has_relic(RelicId::RedSkull)) return;
  // The -3 only if the +3 was given; the flag clears either way, so a -3 that
  // Artifact blocks leaves the +3 AND a fresh +3 to come.
  if (c.red_skull_active) stage_red_skull_strength(state, -kRedSkullStrength);
  c.red_skull_active = false;
}

// The revive's heal (potion-effects.md §5.4). StS sets HP to 0 and calls
// heal(), so Magic Flower applies. heal_player cannot do it: it refuses a
// player at 0 HP, which is the point of a revive.
void revive_player(CombatState& state, int amount) {
  state.character.hp = boost_player_heal(state, amount);
  if (state.character.hp > state.character.max_hp) {
    state.character.hp = state.character.max_hp;
  }
  // heal() is where onNotBloodied fires: a revive above half takes Red
  // Skull's Strength back.
  cross_out_of_bloodied(state);
}

// The death intercept at the end of StS's AbstractPlayer.damage (§5.4, Rob
// 2026-10-17 U1): once HP is below 1, Fairy in a Bottle revives the player,
// or else an unused Lizard Tail does. Not a hook — StS checks the potion and
// the relic by name, potion first. It runs inside the hit, so the rest of a
// multi-hit attack lands on the revived HP.
//
// The Fairy is not drunk: Toy Ornithopter's onUsePotion fires only from
// PotionPopUp, which this path never reaches.
void revive_if_dying(CombatState& state) {
  if (state.character.hp >= 1) return;
  const auto fairy = std::find(state.potions.begin(), state.potions.end(),
                               PotionId::FairyPotion);
  if (fairy != state.potions.end()) {
    state.potions.erase(fairy);
    const int percent = potion_potency(state, PotionId::FairyPotion);
    revive_player(state, std::max(1, state.character.max_hp * percent / 100));
    return;
  }
  for (HeldRelic& r : state.relics) {
    if (r.id != RelicId::LizardTail || r.counter == kLizardTailUsedUp) continue;
    r.counter = kLizardTailUsedUp;
    revive_player(state, std::max(1, state.character.max_hp / 2));
    return;
  }
}

// The one place the player's HP goes down: lose_player_hp and damage_player
// both end here, so neither can skip the intercept.
void subtract_player_hp(CombatState& state, int amount) {
  state.character.hp -= amount;
  if (state.character.hp < 0) state.character.hp = 0;
  // AbstractPlayer.damage sets isBloodied before its death intercept, so a
  // killing blow from above half gives Red Skull's +3 before any revive.
  cross_into_bloodied(state);
  revive_if_dying(state);
}

bool lose_player_hp(CombatState& state, int amount) {
  if (amount <= 0) return false;
  amount = intangible_capped(state, amount);
  // Tungsten Rod reduces ALL HP loss, including this path, which bypasses
  // block entirely. Torii cannot apply here: it takes attack damage only.
  amount = reduce_player_hp_loss(state, amount, /*from_attack=*/false);
  if (amount <= 0) return false;
  if (buffer_absorbs_hp_loss(state)) return false;
  subtract_player_hp(state, amount);
  return true;
}

// Damage TO the player: block absorbs first, then Buffer eats whatever would
// have reached HP. Block is still spent either way.
//
// The single path for damage aimed at the player, so a new damage source cannot
// quietly skip Buffer — there are three call sites (enemy attacks, fixed damage
// like Burn, and direct HP loss) and getting one of them wrong is invisible
// until the relic exists.
//
// Returns true if HP was actually lost.
bool damage_player(CombatState& state, int amount, bool from_attack) {
  if (amount <= 0) return false;
  // Intangible first: it caps the incoming number, and block then absorbs the
  // capped 1. Capping AFTER block would let a 20-damage hit chew through 20
  // block before being reduced.
  amount = intangible_capped(state, amount);
  const int blocked = std::min(amount, state.character.current_block);
  state.character.current_block -= blocked;
  // Torii and Tungsten Rod act on what is UNBLOCKED, which is why this comes
  // after the block subtraction — StS runs its onAttacked relics after
  // decrementBlock for the same reason.
  const int to_hp = reduce_player_hp_loss(state, amount - blocked, from_attack);
  if (to_hp <= 0) return false;  // fully blocked or reduced away
  if (buffer_absorbs_hp_loss(state)) return false;

  // Plated Armor loses a stack in its wasHPLost, which StS reaches only once HP
  // is actually lost — after block, Buffer and Tungsten Rod — and only for
  // damage from ANOTHER creature that is neither HP_LOSS nor THORNS. An enemy
  // attack is the one such damage in the engine; Burn and Decay are THORNS
  // from the player, so they never reduce it (curse-effects.md §1.4).
  if (from_attack) {
    auto it = state.character.powers.find(Power::PlatedArmor);
    if (it != state.character.powers.end() && it->second > 0) {
      if (--it->second <= 0) state.character.powers.erase(it);
    }
  }

  subtract_player_hp(state, to_hp);
  return true;
}

void gain_energy(CombatState& state, int amount) {
  state.character.energy += amount;
}

void spend_energy(CombatState& state, int amount) {
  state.character.energy -= amount;
}

int spend_all_energy(CombatState& state) {
  int x = state.character.energy;
  state.character.energy = 0;
  return x;
}

void heal_player(CombatState& state, int amount) {
  if (amount <= 0 || state.character.hp <= 0) return;
  // Relic modifiers run BEFORE the add and before the clamp, which is the order
  // AbstractCreature::heal uses: relics, then powers, then add, then clamp.
  // The dead-player guard above is its `isDying` early return.
  amount = boost_player_heal(state, amount);
  state.character.hp += amount;
  if (state.character.hp > state.character.max_hp) {
    state.character.hp = state.character.max_hp;
  }
  // AbstractCreature.heal's isBloodied check. gain_max_hp heals through here,
  // with the new maximum, as increaseMaxHp does.
  cross_out_of_bloodied(state);
}

void gain_max_hp(CombatState& state, int amount) {
  if (amount <= 0) return;
  // StS raises current HP alongside max HP, so Feed on a hurt player is a
  // real heal as well as a cap increase.
  //
  // The healing half goes through heal_player rather than touching hp directly.
  // Decompiled increaseMaxHp is `maxHealth += amount; this.heal(amount, true);`
  // — the heal passes the relic modifiers. So Feed on a player holding Magic
  // Flower heals 1.5x while the Max HP gain stays at face value, which is the
  // distinction wiki.gg draws and which a direct `hp += amount` would lose.
  state.character.max_hp += amount;
  heal_player(state, amount);
}

// Entering the exhaust or discard pile resets the turn cost layer: StS's
// ExhaustCardEffect calls resetAttributes, and the Soul that lands a card in
// the discard calls clearPowers -> resetAttributes (§6.27). So a card made free
// this turn and then played — or discarded — is back to its cost if it returns
// to hand the same turn.
void move_to_exhaust(CombatState& state, Card card) {
  reset_turn_cost(card);
  state.exhaust_pile.push_back(card);
}

void move_to_discard(CombatState& state, Card card) {
  reset_turn_cost(card);
  state.discard_pile.push_back(card);
}

// One HP-loss event, from any source. Blood for Blood counts them in two ways
// at once, both StS's: every copy in the hand, discard and draw pile takes
// updateCost(-1) (AbstractPlayer.updateCardsOnDamage — not the exhaust pile,
// not a card mid-play), and the count is kept so a copy made later starts
// reduced by all of them (makeCopy).
void record_hp_loss_event(CombatState& state) {
  state.character.hp_loss_events += 1;
  for (std::vector<Card>* pile :
       {&state.current_hand, &state.discard_pile, &state.draw_pile}) {
    for (Card& c : *pile) {
      if (CARD_DATABASE.at(c.card_id).cost_drops_per_hp_loss) {
        shift_combat_cost(c, -1);
      }
    }
  }
}

Card make_combat_copy(const CombatState& state, CardId id) {
  Card made{id};
  // Blood for Blood's makeCopy: `updateCost(-damagedThisCombat)`, so a copy
  // made mid-fight is as cheap as the copies that took every hit so far.
  if (CARD_DATABASE.at(id).cost_drops_per_hp_loss) {
    shift_combat_cost(made, -state.character.hp_loss_events);
  }
  return made;
}

namespace {

// A Skill whose cost Corruption's writes can reach (pile-costs.md §4.1). Both
// StS setters they use, modifyCostForCombat and setCostForTurn, leave a
// negative cost alone, so X-cost and unplayable cards are never touched.
bool corruption_writes_to(const CombatState& state, const Card& c) {
  if (get_status(state.character.powers, Power::Corruption) == 0) return false;
  const CardData& data = CARD_DATABASE.at(c.card_id);
  return data.type == CardType::Skill && !data.unplayable &&
         combat_layer_cost(c) >= 0;
}

// C5, AbstractPlayer.onCardDrawOrDiscard: after a draw, and after each move to
// the discard or exhaust pile, every Skill in hand whose turn cost is not 0
// gets modifyCostForCombat(-9), which leaves both layers at 0.
void corruption_settle_hand(CombatState& state) {
  for (Card& c : state.current_hand) {
    if (corruption_writes_to(state, c) && turn_layer_cost(c) != 0) {
      set_combat_cost(c, 0);
    }
  }
}

}  // namespace

void add_card_to_hand(CombatState& state, Card card,
                      bool corruption_zeroes_skill) {
  if (static_cast<int>(state.current_hand.size()) >= HAND_SIZE_LIMIT) {
    move_to_discard(state, card);
    return;
  }
  // C3 and C4: ShowCardAndAddToHandEffect and ExhumeAction give a Skill that
  // lands in the hand setCostForTurn(-9). One a full hand sends to the discard
  // went through ShowCardAndAddToDiscardEffect instead, which does not.
  if (corruption_zeroes_skill && corruption_writes_to(state, card)) {
    set_turn_cost(card, 0);
  }
  state.current_hand.push_back(card);
}

void reshuffle_discard_into_draw(CombatState& state, ActionQueue& q) {
  if (state.discard_pile.empty()) return;
  state.draw_pile.insert(state.draw_pile.end(), state.discard_pile.begin(),
                         state.discard_pile.end());
  state.discard_pile.clear();
  std::shuffle(state.draw_pile.begin(), state.draw_pile.end(), state.rng);
  // Fires the shuffle hook: Sundial counts shuffles, The Abacus gains block on
  // each one. All three reshuffle sites call this — the draw-dry reshuffle,
  // Deep Breath, and Havoc/Mayhem's — so none of them can skip the hook.
  //
  // The combat-start shuffle does not call this. StS shuffles the opening draw
  // pile in CardGroup.initializeDeck, which does not run the relic loop, so
  // Sundial and The Abacus do not fire on turn 1.
  fire_relic_hooks(state, Hook::ShuffleDrawPile, q);
}

std::optional<CardId> draw_one(CombatState& state, ActionQueue& q) {
  if (state.draw_pile.empty()) {
    if (state.discard_pile.empty()) return std::nullopt;
    reshuffle_discard_into_draw(state, q);
  }
  if (static_cast<int>(state.current_hand.size()) >= HAND_SIZE_LIMIT) {
    return std::nullopt;
  }
  state.current_hand.push_back(state.draw_pile.back());
  state.draw_pile.pop_back();
  on_card_drawn(state, state.current_hand.back());
  return state.current_hand.back().card_id;
}

void on_card_drawn(CombatState& state, Card& card) {
  // AbstractPlayer.draw(): the powers' onCardDraw in list order. Confusion is
  // applied before combat, so it is always ahead of Corruption: the roll
  // lands in the combat layer first, then C2 sets the turn layer to 0 over it.
  confuse_drawn_card(state, card);
  if (corruption_writes_to(state, card)) set_turn_cost(card, 0);  // C2
  // Then onCardDrawOrDiscard (C5). The card just drawn has a turn cost of 0
  // already, so it keeps its roll in the combat layer, which is what it shows
  // once it is back in a pile.
  corruption_settle_hand(state);
}

void confuse_drawn_card(CombatState& state, Card& card) {
  if (get_status(state.character.debuffs, Debuff::Confusion) == 0) return;
  // ConfusionPower.onCardDraw: `if (card.cost >= 0)` — X-cost and unplayable
  // cards (StS cost -1 and -2) are left alone. Ours prints unplayables at 0,
  // so the flag is what excludes them.
  const CardData& data = CARD_DATABASE.at(card.card_id);
  if (data.unplayable || combat_layer_cost(card) < 0) return;
  const int roll =
      std::uniform_int_distribution<int>(0, kConfusionMaxCost)(state.card_rng);
  // `if (card.cost != newCost) cost = costForTurn = newCost` — an equal roll
  // leaves a turn discount in place.
  if (roll != combat_layer_cost(card)) set_combat_cost(card, roll);
  // And always, inside that `cost >= 0` block: a Forethought'd card loses its
  // freeToPlayOnce the moment it is drawn.
  card.free_once = false;
}

int roll_card_target(CombatState& state) {
  std::vector<int> living;
  for (std::size_t i = 0; i < state.enemies.size(); ++i) {
    if (state.enemies[i].hp > 0) living.push_back(static_cast<int>(i));
  }
  if (living.empty()) return kNoSlot;
  std::uniform_int_distribution<std::size_t> pick(0, living.size() - 1);
  return living[pick(state.card_rng)];
}

bool strange_spoon_spares(CombatState& state) {
  if (!state.has_relic(RelicId::StrangeSpoon)) return false;
  std::uniform_int_distribution<int> coin(0, 1);
  return coin(state.card_rng) == 1;
}

namespace {

// Resolve a Target to the map to write into. Returns nullptr if the target
// slot is out of range (defensive).
std::unordered_map<Debuff, int>* debuff_map(CombatState& state, Target target,
                                            int enemy_target) {
  if (target == Target::Character) return &state.character.debuffs;
  if (enemy_target >= 0 &&
      enemy_target < static_cast<int>(state.enemies.size())) {
    return &state.enemies[enemy_target].debuffs;
  }
  return nullptr;
}
std::unordered_map<Power, int>* power_map(CombatState& state, Target target,
                                          int enemy_target) {
  if (target == Target::Character) return &state.character.powers;
  if (enemy_target >= 0 &&
      enemy_target < static_cast<int>(state.enemies.size())) {
    return &state.enemies[enemy_target].powers;
  }
  return nullptr;
}

}  // namespace

bool apply_debuff(CombatState& state, const DebuffApplication& app,
                  int enemy_target) {
  auto* m = debuff_map(state, app.target, enemy_target);
  if (!m) return false;

  // Relic immunity (Ginger / Turnip) is checked BEFORE Artifact, and the order
  // is the whole point: the wiki states that a player holding Ginger who would
  // receive Weak keeps their Artifact charge. Putting this after the Artifact
  // block below — the natural place, since Artifact reads first — would spend a
  // charge negating a debuff that could never have landed.
  if (app.target == Target::Character &&
      player_is_immune_to(state, app.effect)) {
    return false;
  }

  // Artifact (ROB-65): negates the whole debuff APPLICATION regardless of
  // stacks, consuming one Artifact charge. Checked on the same target's powers.
  auto* pm = power_map(state, app.target, enemy_target);
  if (pm) {
    auto art = pm->find(Power::Artifact);
    if (art != pm->end() && art->second > 0) {
      if (--art->second <= 0) pm->erase(art);
      return false;  // debuff negated
    }
  }
  // StS's justApplied (debuff-timing.md §1). A NEW debuff on the player takes
  // the flag its power's constructor would: Weak and Frail whenever an enemy
  // applies them, Vulnerable and No Block only when an enemy applies them
  // after the player's turn has ended. Stacking onto one already held keeps
  // its flag — ApplyPowerAction calls stackPower and drops the new object.
  if (app.target == Target::Character && m->find(app.effect) == m->end()) {
    bool just = false;
    if (app.from_enemy) {
      switch (app.effect) {
        case Debuff::Weak:
        case Debuff::Frail:
          just = true;
          break;
        case Debuff::Vulnerable:
        case Debuff::NoBlock:
          just = !state.character_turn;
          break;
        default:
          break;
      }
    }
    state.character.debuff_just_applied[static_cast<int>(app.effect)] = just;
  }
  // Entangle is non-stacking: SET to the applied amount, not accumulated. It's
  // 1-turn and boolean (ROB-75); stacking to 2 would wrongly last two turns.
  if (app.effect == Debuff::Entangle) {
    (*m)[app.effect] = app.amount;
  } else {
    (*m)[app.effect] += app.amount;
  }
  return true;
}

bool apply_power(CombatState& state, const PowerApplication& app,
                 int enemy_target) {
  auto* m = power_map(state, app.target, enemy_target);
  if (!m) return false;
  // Artifact also negates NEGATIVE power applications, not just Debuff ones:
  // in StS a negative buff *is* a debuff, so Disarm's "Enemy loses 2 Strength"
  // is eaten by a Sentry's Artifact charge (Rob's ruling from play experience;
  // the wiki states Artifact "negates any debuff" and confirms Strength Down is
  // negatable, but does not name the direct-negative case).
  //
  // Gated on amount < 0 deliberately: a POSITIVE application must never consume
  // a charge, or an enemy's own Ritual/Enrage Strength would burn its Artifact.
  //
  // The exception is a debuff-typed power (power_is_debuff): Flex's Strength
  // Down and Speed Potion's Dexterity Down are DEBUFFs in StS, so their
  // positive application is negated too (potion-effects.md §5.3). The
  // end-of-turn loss they cause is a negative Strength/Dexterity application,
  // so Artifact can also block that one instead — the wiki's "either".
  if (app.amount < 0 || power_is_debuff(app.effect)) {
    auto art = m->find(Power::Artifact);
    if (art != m->end() && art->second > 0) {
      if (--art->second <= 0) m->erase(art);
      return false;  // application negated
    }
  }
  (*m)[app.effect] += app.amount;
  return true;
}

// ---------------------------------------------------------------------------
// Hook dispatch
// ---------------------------------------------------------------------------

namespace {

Action make_action(ActionKind kind) {
  Action a;
  a.kind = kind;
  return a;
}

int count_living(const CombatState& state) {
  int n = 0;
  for (const Enemy& e : state.enemies) {
    if (e.hp > 0) n++;
  }
  return n;
}

}  // namespace

bool every_enemy_dead(const CombatState& state) {
  return count_living(state) == 0;
}

namespace {

// Sadistic Nature: an enemy the player just debuffed takes fixed damage.
// Pushed, never applied here, and only for a debuff that LANDED — StS deals
// nothing when Artifact eats it.
void push_sadistic_nature(const CombatState& state, int enemy_slot,
                          ActionQueue& q) {
  const int damage = get_status(state.character.powers, Power::SadisticNature);
  if (damage <= 0) return;
  Action a = make_action(ActionKind::DealFixedDamage);
  a.actor = kPlayerSlot;
  a.target = enemy_slot;
  a.amount = damage;
  q.push_back(a);
}

// Champion Belt: 1 Weak alongside a Vulnerable the player LANDS on an enemy.
//
// Called only from the branch where apply_debuff returned TRUE, and that is
// what makes it match StS rather than approximate it. ApplyPowerAction guards
// on `!target.hasPower("Artifact")` before firing, so an Artifact-bearing enemy
// gets neither the Vulnerable nor the Weak — and apply_debuff returns false in
// exactly that case. Reading it as "the Vulnerable was negated but the Weak
// still lands" would be the natural mistake.
//
// StS's other guards hold here by construction: the enemy branch is reached
// only by a player-sourced debuff, since nothing in this engine applies a
// debuff from one enemy to another, so `source.isPlayer` and `target != source`
// are both automatic.
//
// The pushed Weak goes back through this same executor. That is correct rather
// than accidental — Sadistic Nature fires on ANY debuff applied to an enemy, so
// the Weak earns its damage too, exactly as a Weak from a card would.
void push_champion_belt(const CombatState& state, Debuff applied,
                        int enemy_slot, ActionQueue& q) {
  if (applied != Debuff::Vulnerable) return;
  if (!state.has_relic(RelicId::ChampionBelt)) return;
  Action a = make_action(ActionKind::ApplyDebuff);
  a.target = enemy_slot;
  a.debuff = Debuff::Weak;
  a.amount = kChampionBeltWeak;
  q.push_back(a);
}

// First slot not holding a living enemy (dead corpse OR empty), or -1 if all
// slots are occupied by the living. A split overwrites a corpse (ROB-61 rule
// A).
int find_free_slot(const CombatState& state) {
  for (int i = 0; i < static_cast<int>(state.enemies.size()); ++i) {
    if (state.enemies[i].hp <= 0) return i;
  }
  // Slots beyond the current vector size are also "free" up to kMaxEnemies.
  if (static_cast<int>(state.enemies.size()) < kMaxEnemies) {
    return static_cast<int>(state.enemies.size());
  }
  return -1;
}

// Place one child into a free slot (overwriting a corpse or growing the vector
// up to kMaxEnemies). Throws if no slot is free (the living<=N invariant should
// make this impossible — a split is only legal with living <= N-1 beforehand).
void place_child(CombatState& state, const Enemy& child) {
  int slot = find_free_slot(state);
  if (slot < 0) {
    throw std::runtime_error(
        "split would exceed kMaxEnemies living enemies (mis-specified "
        "encounter: split-capable enemies must start with living <= N-1)");
  }
  if (slot < static_cast<int>(state.enemies.size())) {
    state.enemies[slot] = child;  // overwrite a corpse
  } else {
    state.enemies.push_back(child);
  }
}

// Translate one fired TriggeredEffect into its pushed response action.
// Magnitudes that read stacks (Enrage's GainStrengthFromPower) resolve at fire
// time; everything else resolves when the pushed action executes.
void push_trigger_response(CombatState& state, int slot,
                           const TriggeredEffect& fx, ActionQueue& q) {
  switch (fx.action) {
    case TriggeredAction::RewriteIntent: {
      Action a = make_action(ActionKind::RewriteIntent);
      a.target = slot;
      a.move = fx.move;
      q.push_back(a);
      break;
    }
    case TriggeredAction::GainStrength: {
      Action a = make_action(ActionKind::ApplyPower);
      a.target = slot;
      a.power = Power::Strength;
      a.amount = fx.amount;
      q.push_back(a);
      break;
    }
    case TriggeredAction::GainStrengthFromPower: {
      // Gain Strength = the enemy's stacks of fx.power (Gremlin Nob Enrage,
      // mirroring how start-of-turn Ritual grants Strength = Ritual stacks).
      Action a = make_action(ActionKind::ApplyPower);
      a.target = slot;
      a.power = Power::Strength;
      a.amount = get_status(state.enemies[slot].powers, fx.power);
      q.push_back(a);
      break;
    }
    case TriggeredAction::GainBlock: {
      Action a = make_action(ActionKind::GainBlock);
      a.target = slot;
      a.amount = fx.amount;
      q.push_back(a);
      break;
    }
    case TriggeredAction::ApplyPlayerDebuff: {
      Action a = make_action(ActionKind::ApplyDebuff);
      a.actor = slot;  // the enemy is the source (debuff-timing.md)
      a.target = kPlayerSlot;
      a.debuff = fx.debuff;
      a.amount = fx.amount;
      q.push_back(a);
      break;
    }
    case TriggeredAction::RemoveSelfPower: {
      Action a = make_action(ActionKind::RemovePower);
      a.target = slot;
      a.power = fx.power;
      q.push_back(a);
      break;
    }
    case TriggeredAction::Wake: {
      Action a = make_action(ActionKind::Wake);
      a.target = slot;
      q.push_back(a);
      break;
    }
  }
}

}  // namespace

void fire_enemy_hooks(CombatState& state, int slot, Hook hook, ActionQueue& q) {
  // Map the engine-wide Hook onto the per-enemy Trigger vocabulary. The two
  // enums unify when the two-regime period ends (Stage 3/4); until then
  // TriggeredEffect data tables keep their Trigger names. Hooks with no enemy
  // analog (player-power hooks) are no-ops here.
  Trigger which;
  switch (hook) {
    case Hook::CardPlayed:
      which = Trigger::OnPlayerSkill;
      break;
    case Hook::EnemyDamaged:
      which = Trigger::OnDamaged;
      break;
    case Hook::OnAnyDamage:
      which = Trigger::OnAnyDamage;
      break;
    case Hook::EnemyHpThreshold:
      which = Trigger::HpAtOrBelow;
      break;
    case Hook::EnemyDeath:
      which = Trigger::OnDeath;
      break;
    case Hook::EnemyWake:
      which = Trigger::OnWake;
      break;
    case Hook::BecameLastEnemy:
      which = Trigger::BecameLastEnemy;
      break;
    case Hook::TurnStartPlayer:
    case Hook::TurnEndPlayer:
    case Hook::TurnEndPlayerPreCards:
    case Hook::TurnStartEnemy:
    case Hook::TurnEndEnemy:
    case Hook::CardExhausted:
    case Hook::BlockGainedPlayer:
    case Hook::HpLostPlayer:
    case Hook::CardDrawn:
    case Hook::PlayerAttacked:
    case Hook::PlayerHpLostAny:
    // Relic hooks have no enemy-Trigger analog. Listed explicitly rather than
    // caught by a default so that adding a hook keeps failing to compile here
    // until someone decides whether enemies care about it.
    case Hook::CombatStartPreDraw:
    case Hook::CombatStart:
    case Hook::TurnStartPostDraw:
    case Hook::BlockBroken:
    case Hook::ShuffleDrawPile:
    case Hook::PotionDrunk:
    case Hook::CombatEnd:
    case Hook::CombatEndPreVictory:
      return;
  }

  // Iterate by index — responses only push (never mutate), but slot-indexing
  // per access is the anti-dangling convention.
  auto& effects = state.enemies[slot].triggered_effects;
  for (std::size_t i = 0; i < effects.size(); ++i) {
    TriggeredEffect& fx = effects[i];
    if (fx.trigger != which) continue;
    if (fx.once && fx.fired) continue;
    // Spore Cloud, the one OnDeath trigger (enemy.cc, the Fungi Beast):
    // SporeCloudPower.onDeath returns at once when isBattleEnding(), and die()
    // has already marked the dying monster. So the fight's last death applies
    // no Vulnerable (post-win-queue.md §4 D4). A new OnDeath trigger needs its
    // own StS power checked before it inherits this.
    if (which == Trigger::OnDeath && every_enemy_dead(state)) continue;
    // Guard: fire only while the enemy is asleep (Lagavulin's damage-wake; a
    // first hit AFTER a self-wake must not re-stun it mid-cycle).
    if (fx.requires_asleep && !state.enemies[slot].is_asleep) continue;
    // HpAtOrBelow: only fire while the enemy is alive and at/below threshold.
    if (which == Trigger::HpAtOrBelow) {
      const Enemy& e = state.enemies[slot];
      if (e.hp <= 0 || e.hp > fx.param) continue;
    }
    push_trigger_response(state, slot, fx, q);
    fx.fired = true;
  }
}

void fire_enemy_power_hooks(CombatState& state, int slot, Hook hook,
                            ActionQueue& q) {
  if (hook == Hook::TurnEndEnemy) {
    // Ritual: gain Strength = Ritual stacks (Cultist). It does NOT tick down.
    // Fires at the END of the bearer's turn, per the wiki ("At the end of its
    // turn, gains X Strength").
    //
    // This placement is load-bearing for the OBSERVATION, not for the damage
    // (ROB-85). Either placement yields the same Dark Strike sequence
    // 9/12/15..., because Incantation resolves during turn 1 and the gain lands
    // before turn 2's attack either way. But `intent_attack_dmg` is computed
    // live from the enemy's CURRENT Strength, so firing at turn start left the
    // player's whole turn showing a stale, understated intent — the agent saw
    // 6 and then took 9. End-of-turn makes the intent correct when it is read.
    const int ritual = get_status(state.enemies[slot].powers, Power::Ritual);
    if (ritual > 0) {
      Action a = make_action(ActionKind::ApplyPower);
      a.target = slot;
      a.power = Power::Strength;
      a.amount = ritual;
      q.push_back(a);
    }
    // Shackled (Dark Shackles): hand the Strength back at the end of the
    // bearer's turn, then remove the marker — StS's GainStrengthPower. The loss
    // therefore covers the enemy's own attack this round, which is the point of
    // the card.
    const int shackled =
        get_status(state.enemies[slot].powers, Power::Shackled);
    if (shackled > 0) {
      Action give_back = make_action(ActionKind::ApplyPower);
      give_back.target = slot;
      give_back.power = Power::Strength;
      give_back.amount = shackled;
      q.push_back(give_back);
      Action clear = make_action(ActionKind::RemovePower);
      clear.target = slot;
      clear.power = Power::Shackled;
      q.push_back(clear);
    }
    return;
  }

  if (hook != Hook::TurnStartEnemy) return;  // Stage 4 extends this registry

  // Metallicize: gain block = stacks at the start of the turn (ROB-65,
  // Lagavulin asleep). Queued AFTER the phase-start block reset, so an asleep
  // enemy shows exactly its Metallicize amount each turn (no accumulation).
  //
  // StS's *printed* rule is end-of-turn ("At the end of your turn, gain N
  // Block"), and start-of-turn placement is a deliberate divergence — see
  // docs/design/ordering-notes.md §24. It reproduces StS's observable for both
  // of Lagavulin's wake paths, which end-of-turn placement does not: on a
  // self-wake the grant lands BEFORE OnWake strips the power (so turn 3 keeps
  // its 8 block), while a damage-wake strips the power during the player's turn
  // (so the next phase reads 0 and grants nothing).
  const int metallicize =
      get_status(state.enemies[slot].powers, Power::Metallicize);
  if (metallicize > 0) {
    Action a = make_action(ActionKind::GainBlock);
    a.target = slot;
    a.amount = metallicize;
    q.push_back(a);
  }
}

namespace {

// Push one player-power response. Small helpers keep the registry switch flat.
void push_player_block(ActionQueue& q, int amount) {
  Action a = make_action(ActionKind::GainBlock);
  a.target = kPlayerSlot;
  a.amount = amount;
  q.push_back(a);
}
void push_player_strength(ActionQueue& q, int amount) {
  Action a = make_action(ActionKind::ApplyPower);
  a.target = kPlayerSlot;
  a.power = Power::Strength;
  a.amount = amount;
  q.push_back(a);
}
void push_draw(ActionQueue& q, int amount) {
  Action a = make_action(ActionKind::DrawCards);
  a.amount = amount;
  q.push_back(a);
}
// Gambler's Brew and Gambling Chip (GamblingChipAction): discard any number of
// cards from hand, zero allowed, then draw that many. StS asks for 99 picks;
// the hand limit bounds it the same way kMaxMultiSelectPicks does.
Action discard_for_draw_request() {
  Action a = make_action(ActionKind::RequestChoice);
  a.amount = static_cast<int>(ChoiceKind::DiscardForDraw);
  a.choice.max_picks = kMaxMultiSelectPicks;
  a.choice.min_picks = 0;
  return a;
}
void push_remove_player_power(ActionQueue& q, Power p) {
  Action a = make_action(ActionKind::RemovePower);
  a.target = kPlayerSlot;
  a.power = p;
  q.push_back(a);
}

void push_player_power(ActionQueue& q, Power p, int amount) {
  Action a = make_action(ActionKind::ApplyPower);
  a.target = kPlayerSlot;
  a.power = p;
  a.amount = amount;
  q.push_back(a);
}
void push_player_heal(ActionQueue& q, int amount) {
  Action a = make_action(ActionKind::Heal);
  a.amount = amount;
  q.push_back(a);
}
void push_player_energy(ActionQueue& q, int amount) {
  Action a = make_action(ActionKind::GainEnergy);
  a.amount = amount;
  q.push_back(a);
}
// Buff every LIVING enemy — Philosopher's Stone's drawback.
void push_power_all_enemies(CombatState& state, ActionQueue& q, Power p,
                            int amount) {
  for (int slot = 0; slot < static_cast<int>(state.enemies.size()); ++slot) {
    if (state.enemies[slot].hp <= 0) continue;
    Action a = make_action(ActionKind::ApplyPower);
    a.target = slot;
    a.power = p;
    a.amount = amount;
    q.push_back(a);
  }
}

// Debuff every LIVING enemy. Expanded here rather than at execution because the
// target set cannot change during a combat-start drain — nothing has acted yet.
void push_debuff_all_enemies(CombatState& state, ActionQueue& q, Debuff d,
                             int amount) {
  for (int slot = 0; slot < static_cast<int>(state.enemies.size()); ++slot) {
    if (state.enemies[slot].hp <= 0) continue;
    Action a = make_action(ActionKind::ApplyDebuff);
    a.target = slot;
    a.debuff = d;
    a.amount = amount;
    q.push_back(a);
  }
}

}  // namespace

namespace {

// The start of ONE player turn, for one relic.
//
// Shared by two call sites on purpose: the turn boundary fires it for turns 2+,
// and start_combat's CombatStart sub-phase fires it for turn 1 — because combat
// start IS turn 1's start. Counting turns in only one of those places is the
// bug this factoring exists to prevent, and it is exactly how Brimstone and Red
// Skull ended up misclassified (relic-effects.md §6.3): from the reference's
// single init call site, a per-turn effect and a once-per-fight effect are
// indistinguishable.
void fire_turn_start_relic(CombatState& state, HeldRelic& relic,
                           ActionQueue& q) {
  switch (relic.id) {
    case RelicId::MercuryHourglass: {
      // 3 damage to every enemy at the start of EVERY turn, turn 1 included.
      // THORNS-type in StS (createDamageMatrix(3, true)): unscaled by Strength,
      // Weak or Vulnerable, and it cannot trigger an enemy's Thorns — which is
      // what DamageAllEnemies already means here.
      Action a = make_action(ActionKind::DamageAllEnemies);
      a.amount = 3;
      q.push_back(a);
      break;
    }

    case RelicId::HornCleat:
      // "At the start of your 2nd turn, gain 14 Block." Keyed on turn_number
      // rather than a counter: StS resets the counter in atBattleStart, but
      // this function runs BEFORE the CombatStart arm, so a reset there would
      // erase turn 1's increment. turn_number is per-combat by construction and
      // cannot fire twice. The counter still carries the displayed countdown.
      relic.counter = 2 - state.turn_number;
      if (state.turn_number == 2) push_player_block(q, 14);
      break;

    case RelicId::CaptainsWheel:
      // The same, on the 3rd turn, for 18.
      relic.counter = 3 - state.turn_number;
      if (state.turn_number == 3) push_player_block(q, 18);
      break;

    case RelicId::ArtOfWar: {
      // "If you do not play any Attacks during your turn, gain an extra Energy
      // next turn." Read at the start of a turn against the flag the turn that
      // just ended left behind, and never on turn 1 — there is no previous turn
      // to have played an Attack in. StS uses a firstTurn flag for that.
      if (state.turn_number > 1 && !state.character.played_attack_this_turn) {
        Action a = make_action(ActionKind::GainEnergy);
        a.amount = 1;
        q.push_back(a);
      }
      break;
    }

    case RelicId::Brimstone:
      // Every turn, not once per fight. The enemies' Strength is the drawback,
      // and it compounds for as long as the fight runs.
      push_player_power(q, Power::Strength, 2);
      push_power_all_enemies(state, q, Power::Strength, 1);
      break;

    case RelicId::IncenseBurner:
      // Same shape as Happy Flower: a run-scoped turn counter that fires on
      // reaching its threshold and resets. 1 Intangible, which ticks away at
      // the end of that ROUND — after the enemy phase it protects, which is
      // the point of it. (Until #39 it ticked at the end of the player's turn
      // and protected nothing; debuff-timing.md.)
      if (++relic.counter >= kIncenseBurnerTurns) {
        relic.counter = 0;
        push_player_power(q, Power::Intangible, 1);
      }
      break;

    case RelicId::HappyFlower:
      // The counter is incremented at the START of the player's turn and is NOT
      // reset between combats — so a counter left at 2 fires on the first turn
      // of the NEXT fight. That run-scoped behaviour is §3.3's whole purpose,
      // and it is why the counter lives on HeldRelic rather than being rebuilt
      // per fight.
      //
      // Mutating the counter here is trigger bookkeeping, not an effect: the
      // no-direct-mutation rule exists to stop a live reference spanning a
      // state change, and writing an int on an element already in hand cannot
      // reallocate or invalidate anything. The ENERGY still goes through the
      // queue.
      if (++relic.counter >= kHappyFlowerTurns) {
        relic.counter = 0;
        push_player_energy(q, 1);
      }
      break;

    default:
      break;
  }
}

}  // namespace

namespace {
// One relic's response to one hook. Extracted so the batched and sequential
// entry points cannot diverge — they differ only in when they drain.
void fire_one_relic(CombatState& state, HeldRelic& relic, Hook hook,
                    ActionQueue& q, int slot = kNoSlot);
void fire_card_played_relic(CombatState& state, HeldRelic& relic, CardType type,
                            ActionQueue& q);
}  // namespace

void fire_relic_card_played(CombatState& state, CardType type, ActionQueue& q) {
  for (HeldRelic& relic : state.relics) {
    fire_card_played_relic(state, relic, type, q);
  }
}

void fire_relic_hooks_sequentially(CombatState& state, Hook hook) {
  // Indexed rather than range-based: the drain can push actions that touch the
  // relic vector, and an iterator held across it would be the exact dangling
  // shape the action queue exists to prevent.
  for (size_t i = 0; i < state.relics.size(); ++i) {
    ActionQueue q;
    ResolutionContext ctx;
    fire_one_relic(state, state.relics[i], hook, q);
    drain(state, q, ctx);
  }
}

void fire_relic_hooks(CombatState& state, Hook hook, ActionQueue& q, int slot) {
  // ACQUISITION order — the order of state.relics, which is the order the
  // player picked them up and the order their relic bar shows. Unlike the
  // powers registry below (Power-enum order), this loop must not be sorted or
  // grouped by hook: doing so would silently change resolution order.
  for (HeldRelic& relic : state.relics) {
    fire_one_relic(state, relic, hook, q, slot);
  }
}

namespace {

// One relic's response to a card being played. Split out because the two
// counter kinds behave differently enough that inlining them into the main
// switch would obscure which is which.
void fire_card_played_relic(CombatState& state, HeldRelic& relic, CardType type,
                            ActionQueue& q) {
  // Orange Pellets: "whenever you play a Power, Attack, and Skill in the same
  // turn, remove all of your Debuffs." The flags are set by the CardPlayedHook
  // executor just above this call, so the card being played is already counted.
  // StS clears the three flags after firing as well as at turn start, so a
  // second Attack/Skill/Power set in one turn fires it again.
  if (relic.id == RelicId::OrangePellets &&
      state.character.played_attack_this_turn &&
      state.character.played_skill_this_turn &&
      state.character.played_power_this_turn) {
    q.push_back(make_action(ActionKind::RemoveAllDebuffs));
    state.character.played_attack_this_turn = false;
    state.character.played_skill_this_turn = false;
    state.character.played_power_this_turn = false;
  }
  // Counts a card of `wanted` type and reports whether the threshold was just
  // reached, resetting when it was.
  const auto counted = [&](CardType wanted, int threshold) {
    if (type != wanted) return false;
    if (++relic.counter < threshold) return false;
    relic.counter = 0;
    return true;
  };

  switch (relic.id) {
    // --- PER TURN: "3 Attacks in a SINGLE TURN". The counter is cleared at
    // every turn boundary, so three Attacks spread over three turns do nothing.
    case RelicId::Kunai:
      if (counted(CardType::Attack, kPerTurnCardRelicThreshold)) {
        push_player_power(q, Power::Dexterity, 1);
      }
      break;
    case RelicId::Shuriken:
      if (counted(CardType::Attack, kPerTurnCardRelicThreshold)) {
        push_player_power(q, Power::Strength, 1);
      }
      break;
    case RelicId::OrnamentalFan:
      if (counted(CardType::Attack, kPerTurnCardRelicThreshold)) {
        push_player_block(q, 4);
      }
      break;
    case RelicId::LetterOpener:
      if (counted(CardType::Skill, kPerTurnCardRelicThreshold)) {
        // NOT attack damage: the wiki states Strength, Vulnerable and The Boot
        // do not apply. DamageAllEnemies is the fixed-damage path, so that
        // holds by construction rather than by remembering to exclude them.
        Action a = make_action(ActionKind::DamageAllEnemies);
        a.amount = 5;
        q.push_back(a);
      }
      break;

    // --- PERSISTENT: the counter is NOT reset between turns or combats, so
    // progress accumulates across the whole run (§3.3).
    case RelicId::Nunchaku:
      if (counted(CardType::Attack, kPersistentCardRelicThreshold)) {
        push_player_energy(q, 1);
      }
      break;
    case RelicId::InkBottle:
      // Counts EVERY card played, not just Attacks — so it cannot use the
      // type-matching helper above.
      if (++relic.counter >= kPersistentCardRelicThreshold) {
        relic.counter = 0;
        push_draw(q, 1);
      }
      break;

    case RelicId::Pocketwatch:
      // Every card played this turn, the same set Ink Bottle counts: StS's
      // onPlayCard fires for each card that resolves from the card queue,
      // Havoc and Double Tap copies included. Read and cleared by the next
      // turn's Hook::TurnStartPostDraw.
      ++relic.counter;
      break;

    case RelicId::MummifiedHand:
      // "Whenever you play a Power, a random card in your hand costs 0." StS
      // writes the TURN layer (setCostForTurn(0)), which resets at end of turn
      // and when the card enters the draw or discard pile — so playing it and
      // returning it to hand ends the discount, the wiki's rule, and so does
      // the turn ending. It was modelled as "until played" and outlived the
      // turn (§6.27).
      //
      // Pushed as an action rather than reaching into the hand here: relic
      // hooks push and never mutate. Madness shares the executor; the layer
      // on the action is what separates them.
      if (type == CardType::Power) {
        Action a = make_action(ActionKind::DiscountRandomCardInHand);
        a.discount_layer = CostLayer::Turn;
        q.push_back(a);
      }
      break;

    case RelicId::PenNib:
      // Every 10th Attack is doubled, and the counter persists across turns and
      // combats like Nunchaku's. The tenth Attack must be doubled ITSELF, not
      // the one after it — so the charge is granted on the ninth, ready for the
      // tenth to consume. Granting it on the tenth would boost the eleventh.
      if (type == CardType::Attack &&
          ++relic.counter >= kPersistentCardRelicThreshold - 1) {
        relic.counter = 0;
        push_player_power(q, Power::PenNibCharge, 1);
      }
      break;

    case RelicId::BirdFacedUrn:
      // No counter at all: every Power heals.
      if (type == CardType::Power) push_player_heal(q, 2);
      break;

    default:
      break;
  }
}

void fire_one_relic(CombatState& state, HeldRelic& relic, Hook hook,
                    ActionQueue& q, int slot) {
  {
    switch (hook) {
      case Hook::CombatStartPreDraw:
        // Toolbox: "choose 1 of 3 random Colorless cards and add the chosen
        // card into your hand". PRE-draw, and that is the point of the relic —
        // the choice is made before you know your opening hand, so it pauses
        // the whole combat-start sequence rather than resolving after it.
        if (relic.id == RelicId::Toolbox) {
          Action a = make_action(ActionKind::RequestChoice);
          a.amount = static_cast<int>(ChoiceKind::DiscoverColorlessCard);
          // No source CARD — the relic opened this menu. Set explicitly
          // because Action::card defaults to Strike, and the RequestChoice
          // executor copies it straight into PendingChoice::source_card.
          a.card = CardId::None;
          // One colorless card, mandatory, at FULL price — the relic hands it
          // over and does not discount it (potion-effects.md §5.2).
          a.choice.pool = GenerationPool::Colorless;
          q.push_back(a);
        }
        // Snecko Eye: Confused before the opening hand is drawn. StS queues the
        // power in atPreBattle, ahead of the battle-start draw, so the opening
        // hand is rolled too (§6.28). Through ApplyDebuff, so Artifact would
        // negate it — none can exist this early.
        if (relic.id == RelicId::SneckoEye) {
          Action a = make_action(ActionKind::ApplyDebuff);
          a.target = kPlayerSlot;
          a.debuff = Debuff::Confusion;
          a.amount = 1;
          q.push_back(a);
        }
        break;

      case Hook::CombatStart:
        // Turn 1's start. Anything that fires every turn must fire here too and
        // exactly once — routed through the same function the turn boundary
        // uses, rather than duplicated, so the two can never drift.
        fire_turn_start_relic(state, relic, q);
        switch (relic.id) {
          case RelicId::CentennialPuzzle:
            // Arm the once-per-combat latch. StS resets usedThisCombat in
            // atPreBattle, and the counter is run-scoped otherwise (§3.3).
            relic.counter = 0;
            break;
          case RelicId::Vajra:
            push_player_power(q, Power::Strength, 1);
            break;
          case RelicId::OddlySmoothStone:
            push_player_power(q, Power::Dexterity, 1);
            break;
          case RelicId::Anchor:
            push_player_block(q, 10);
            break;
          case RelicId::BloodVial: {
            // addToTop in StS (Rob R2, relic-effects.md §6.29), so the heal
            // lands before Red Skull's addToBot check whatever the relic order.
            Action heal = make_action(ActionKind::Heal);
            heal.amount = 2;
            q.push_front(heal);
            break;
          }
          case RelicId::RedSkull:
            // atBattleStart: a check queued at the back, which gives +3 if the
            // player is bloodied when it runs — after any heal ahead of it.
            q.push_back(make_action(ActionKind::RedSkullCombatStart));
            break;
          case RelicId::Lantern:
            push_player_energy(q, 1);
            break;
          case RelicId::AncientTeaSet:
            // Armed by a rest site (run_state.cc). atTurnStart on the first
            // turn, the same shape as Lantern, and disarmed as it fires.
            if (relic.counter == kAncientTeaSetArmed) {
              push_player_energy(q, kAncientTeaSetEnergy);
              relic.counter = 0;
            }
            break;
          case RelicId::BagOfMarbles:
            push_debuff_all_enemies(state, q, Debuff::Vulnerable, 1);
            break;

          // Philosopher's Stone's drawback, and the reason it is not free
          // energy: every enemy is permanently stronger.
          case RelicId::PhilosophersStone:
            push_power_all_enemies(state, q, Power::Strength, 1);
            break;

          // Gremlin Visage starts you Weakened. A drawback relic from the
          // Face Trader event, not a reward.
          case RelicId::GremlinVisage: {
            Action a = make_action(ActionKind::ApplyDebuff);
            a.target = kPlayerSlot;
            a.debuff = Debuff::Weak;
            a.amount = 1;
            q.push_back(a);
            break;
          }

          case RelicId::ClockworkSouvenir:
            push_player_power(q, Power::Artifact, 1);
            break;

          case RelicId::SlingOfCourage:
            // Elites only — the relic is worthless in a normal fight, which is
            // the whole trade.
            if (state.is_elite) push_player_power(q, Power::Strength, 2);
            break;

          case RelicId::DuVuDoll: {
            // +1 Strength per CURSE in the deck. Counted over the draw pile and
            // hand, which together are the whole deck at combat start — nothing
            // has been played or discarded yet.
            int curses = 0;
            for (const Card& c : state.draw_pile) {
              if (CARD_DATABASE.at(c.card_id).type == CardType::Curse) ++curses;
            }
            for (const Card& c : state.current_hand) {
              if (CARD_DATABASE.at(c.card_id).type == CardType::Curse) ++curses;
            }
            if (curses > 0) push_player_power(q, Power::Strength, curses);
            break;
          }

          case RelicId::MarkOfPain: {
            // Two Wounds SHUFFLED INTO THE DRAW PILE, and this hook fires after
            // the opening hand is dealt — which is what the wiki specifies, so
            // the Wounds can never appear in the opening five.
            for (int i = 0; i < 2; ++i) {
              Action a = make_action(ActionKind::AddCardToPile);
              a.card = CardId::Wound;
              a.amount = static_cast<int>(GeneratedPile::ShuffleDraw);
              q.push_back(a);
            }
            break;
          }

          case RelicId::Pantograph:
            // atBattleStart: a HealAction of 25 when any monster in the room
            // is a boss (bosses.md §3).
            if (state.is_boss) push_player_heal(q, kPantographHeal);
            break;

          case RelicId::NeowsLament:
            // atBattleStart, for three combats of any kind: every monster's
            // currentHealth set to 1, max HP untouched, and set directly for
            // the reason Preserved Insect's is. At 0 the counter goes to -2,
            // used up (neow.md §2.4). Monsters spawned later are not touched.
            if (relic.counter <= 0) break;
            if (--relic.counter == 0) relic.counter = kNeowsLamentUsedUp;
            for (Enemy& e : state.enemies) {
              if (e.hp > 0) e.hp = 1;
            }
            break;

          case RelicId::PreservedInsect: {
            // Elite enemies start at 75% HP. MAX HP is untouched — the wiki is
            // explicit that current HP drops "as if they had taken damage", so
            // a healed elite can climb back to its full maximum.
            //
            // Applied directly rather than as damage: routing it through
            // DealDamage would fire the on-damaged hooks and wake a sleeping
            // Lagavulin before the fight began.
            if (!state.is_elite) break;
            for (Enemy& e : state.enemies) {
              if (e.hp <= 0) continue;
              e.hp = e.hp * 3 / 4;
              if (e.hp < 1) e.hp = 1;
            }
            break;
          }
          case RelicId::BronzeScales:
            push_player_power(q, Power::Thorns, 3);
            break;

          case RelicId::ThreadAndNeedle:
            push_player_power(q, Power::PlatedArmor, 4);
            break;

          case RelicId::FossilizedHelix:
            push_player_power(q, Power::Buffer, 1);
            break;

          case RelicId::Akabeko:
            // 8 Vigor at combat start, so the FIRST Attack of the fight hits
            // for +8 per hit. It is a one-shot: the charge is spent by that
            // card, not refreshed each turn.
            push_player_power(q, Power::Vigor, 8);
            break;

          case RelicId::Girya:
            // The counter IS the Strength: one per Lift spent at a campfire,
            // carried across fights by the run-scoped counter (§3.3). A relic
            // held but never lifted is worth nothing, so a zero counter must
            // push nothing rather than a zero-stack power.
            if (relic.counter > 0) {
              push_player_power(q, Power::Strength, relic.counter);
            }
            break;
          case RelicId::BagOfPreparation:
            // Resolves after the opening hand is already dealt, so this is a
            // SECOND draw of 2 rather than a 7-card opening draw. The
            // distinction is observable: the shuffle is unchanged, but any
            // draw-triggered effect sees two separate draws.
            push_draw(q, 2);
            break;
          default:
            break;
        }
        break;

      case Hook::TurnStartPlayer:
        fire_turn_start_relic(state, relic, q);
        break;

      case Hook::TurnEndPlayer:
        // Per-turn card counters reset here. This is what separates Kunai from
        // Nunchaku: both count Attacks on the same hook, and only the clearing
        // makes one "3 in a single turn" and the other "10, ever".
        if (relic_counter_is_per_turn(relic.id)) relic.counter = 0;

        switch (relic.id) {
          case RelicId::Orichalcum:
            // EXACTLY zero block, not "low" block — 1 point is enough to
            // suppress it. Read at end of turn, before the block is cleared at
            // the next turn's start.
            if (state.character.current_block == 0) push_player_block(q, 6);
            break;

          case RelicId::StoneCalendar:
            // Turn 7 ONLY, not every seventh turn. And it is FIXED damage, not
            // an attack: the wiki notes Strength and Vulnerable do not apply,
            // so DealFixedDamage rather than the attack path.
            if (state.turn_number == kStoneCalendarTurn) {
              Action a = make_action(ActionKind::DamageAllEnemies);
              a.amount = kStoneCalendarDamage;
              q.push_back(a);
            }
            break;

          default:
            break;
        }
        break;

      case Hook::CombatEnd:
        switch (relic.id) {
          case RelicId::BurningBlood:
            push_player_heal(q, 6);
            break;

          case RelicId::FaceOfCleric: {
            // onVictory: increaseMaxHp(1, true), whose heal passes Magic Flower
            // since the room is still in combat here (gain_max_hp).
            Action a = make_action(ActionKind::GainMaxHp);
            a.amount = kFaceOfClericMaxHp;
            q.push_back(a);
            break;
          }

          default:
            break;
        }
        break;

      case Hook::CombatEndPreVictory:
        switch (relic.id) {
          case RelicId::MeatOnTheBone:
            // MeatOnTheBone.onTrigger, which endBattle calls before
            // player.onVictory(): "at or below 50%" is read before Burning Blood
            // heals, so at 35 of 80 both fire, 12 then 6 (task #63). The
            // engine had it the other way round until 2026-11-07.
            if (state.character.hp * 2 <= state.character.max_hp) {
              push_player_heal(q, 12);
            }
            break;

          default:
            break;
        }
        break;

      case Hook::TurnStartPostDraw:
        // Gambling Chip: once per combat, after the opening hand — the relic's
        // atTurnStartPostDraw behind an `activated` flag that
        // atBattleStartPreDraw clears, which is turn 1's post-draw hook. So the
        // cards Ring of the Snake and the Bottled relics add can be discarded
        // (wiki). The choice is Gambler's Brew's (potion-effects.md §5.7).
        if (relic.id == RelicId::GamblingChip && state.turn_number == 1) {
          q.push_back(discard_for_draw_request());
        }
        // Warped Tongs: atTurnStartPostDraw, every turn, so the opening hand
        // and whatever the post-draw relics added are all in hand first.
        if (relic.id == RelicId::WarpedTongs) {
          q.push_back(make_action(ActionKind::UpgradeRandomCardInHand));
        }
        if (relic.id == RelicId::Pocketwatch) {
          // Turn 1 only resets: StS's firstTurn flag skips the draw, and there
          // was no previous turn to have played few cards in. The counter is
          // run-scoped, so this reset is also what clears the last fight's.
          if (state.turn_number > 1 && relic.counter <= kPocketwatchMaxCards) {
            push_draw(q, kPocketwatchDraw);
          }
          relic.counter = 0;
        }
        break;

      case Hook::EnemyDeath:
        // Gremlin Horn: "whenever an enemy dies, gain 1 Energy and draw 1
        // card." Unconditional here — CheckDeath already withholds the fight's
        // last death, which is the relic's own !areMonstersBasicallyDead()
        // guard. The wiki notes the energy and card carry into the next turn
        // when the death happens during the enemies' turn; queueing them gives
        // that behaviour directly.
        if (relic.id == RelicId::GremlinHorn) {
          Action energy = make_action(ActionKind::GainEnergy);
          energy.amount = 1;
          q.push_back(energy);
          Action draw = make_action(ActionKind::DrawCards);
          draw.amount = 1;
          q.push_back(draw);
        }
        break;

      case Hook::ShuffleDrawPile:
        // Sundial: 2 Energy on every 3rd shuffle. The counter is RUN-scoped —
        // StS sets it in onEquip and never clears it per combat, so a fight can
        // end mid-count and the next one continues it.
        if (relic.id == RelicId::Sundial) {
          ++relic.counter;
          if (relic.counter >= 3) {
            relic.counter = 0;
            Action a = make_action(ActionKind::GainEnergy);
            a.amount = 2;
            q.push_back(a);
          }
        }
        // The Abacus: 6 Block on every shuffle. Relic block is never card
        // block, so Dexterity and Frail leave it alone.
        if (relic.id == RelicId::TheAbacus) {
          Action a = make_action(ActionKind::GainBlock);
          a.target = kPlayerSlot;
          a.amount = 6;
          q.push_back(a);
        }
        break;

      case Hook::PlayerHpLostAny:
        // Centennial Puzzle: "the first time you lose HP each combat, draw 3."
        // The counter is the per-combat latch, reset by the CombatStart arm —
        // StS uses a usedThisCombat flag reset in atPreBattle.
        if (relic.id == RelicId::CentennialPuzzle && relic.counter == 0) {
          relic.counter = 1;
          push_draw(q, 3);
        }
        // Runic Cube: "whenever you lose HP, draw 1." Every time, including
        // during the enemies' turn — the wiki notes those cards are simply
        // available next turn, which falls out of drawing them now.
        if (relic.id == RelicId::RunicCube) push_draw(q, 1);
        // Self-Forming Clay: "whenever you lose HP in combat, gain 3 Block NEXT
        // turn." A power rather than block now — StS applies NextTurnBlockPower,
        // which grants at the next turn start and then removes itself. It
        // stacks within a turn, which the wiki calls out explicitly.
        if (relic.id == RelicId::SelfFormingClay) {
          push_player_power(q, Power::NextTurnBlock, 3);
        }
        break;

      case Hook::BlockBroken:
        // Hand Drill: "whenever you break an enemy's Block, apply 2
        // Vulnerable." To THAT enemy — the slot the damage path handed us.
        // Never to the player: fire_block_broken is enemy-only, mirroring
        // StS's `this instanceof AbstractMonster` guard in brokeBlock().
        if (relic.id == RelicId::HandDrill && slot >= 0) {
          Action a = make_action(ActionKind::ApplyDebuff);
          a.target = slot;
          a.debuff = Debuff::Vulnerable;
          a.amount = 2;
          q.push_back(a);
        }
        break;

      case Hook::CardExhausted:
        // Charon's Ashes: 3 damage to ALL enemies whenever a card is exhausted
        // — by any means, not only by being played.
        //
        // DamageAllEnemies is the fixed-damage path, so "unscaled by Strength,
        // Weak and Vulnerable, and cannot trigger an enemy's Thorns" holds by
        // construction rather than by remembering to exclude them. That is
        // exactly what StS's createDamageMatrix(3, true) with
        // DamageType.THORNS means, and the wiki confirms the consequences:
        // the damage does not change Writhing Mass' intent and does not make
        // the player take Thorns damage.
        if (relic.id == RelicId::CharonsAshes) {
          Action a = make_action(ActionKind::DamageAllEnemies);
          a.amount = kCharonsAshesDamage;
          q.push_back(a);
        }
        // Dead Branch: a random class card into the hand, at its normal cost.
        // ClassAny is exactly StS's returnTrulyRandomCardInCombat — the three
        // rarity pools minus HEALING cards — and a full hand overflows to the
        // discard in add_card_to_hand. The guard is StS's
        // !areMonstersBasicallyDead(): once no enemy has HP left (escapes set
        // it to 0), exhausting the card that ended the fight makes nothing.
        if (relic.id == RelicId::DeadBranch) {
          bool any_alive = false;
          for (const Enemy& e : state.enemies) {
            if (e.hp > 0) any_alive = true;
          }
          if (any_alive) {
            Action a = make_action(ActionKind::GenerateCards);
            a.amount = 1;
            a.gen_pool = GenerationPool::ClassAny;
            a.gen_pile = GeneratedPile::Hand;
            q.push_back(a);
          }
        }
        break;

      case Hook::PotionDrunk:
        // Toy Ornithopter: "whenever you use a potion, heal 5 HP." StS's
        // onUsePotion runs after the potion's use() has queued its effects, so
        // the heal resolves after them (potion-effects.md §2).
        if (relic.id == RelicId::ToyOrnithopter) {
          push_player_heal(q, kToyOrnithopterHeal);
        }
        break;

      default:
        // Every other hook is wired in a later batch. Listed explicitly rather
        // than silently ignored so an unhandled hook is a visible gap.
        break;
    }
  }
}

}  // namespace

void push_potion_effects(CombatState& state, PotionId id, int target,
                         ActionQueue& q) {
  const int p = potion_potency(state, id);
  switch (id) {
    case PotionId::BloodPotion:
      // A percentage of max HP, truncated: (int)(maxHealth * potency / 100).
      push_player_heal(q, state.character.max_hp * p / 100);
      break;
    case PotionId::BlockPotion:
      // GainBlockAction, not a card's block: Dexterity and Frail do not apply.
      push_player_block(q, p);
      break;
    case PotionId::DexterityPotion:
      push_player_power(q, Power::Dexterity, p);
      break;
    case PotionId::EnergyPotion:
      push_player_energy(q, p);
      break;
    case PotionId::ExplosivePotion: {
      // Pure damage to every enemy with no owner: no Strength, no Vulnerable,
      // no attack-only triggers — what DamageAllEnemies already means.
      Action a = make_action(ActionKind::DamageAllEnemies);
      a.amount = p;
      q.push_back(a);
      break;
    }
    case PotionId::FirePotion: {
      // THORNS-type damage: Vulnerable multiplies only NORMAL damage, so the
      // fixed path is exact (potion-effects.md §5.1).
      Action a = make_action(ActionKind::DealFixedDamage);
      a.actor = kPlayerSlot;
      a.target = target;
      a.amount = p;
      q.push_back(a);
      break;
    }
    case PotionId::StrengthPotion:
      push_player_strength(q, p);
      break;
    case PotionId::SwiftPotion:
      push_draw(q, p);
      break;
    case PotionId::WeakPotion:
    case PotionId::FearPotion: {
      // The player applies it, so Sadistic Nature and Champion Belt answer
      // exactly as they do for a card's debuff.
      Action a = make_action(ActionKind::ApplyDebuff);
      a.actor = kPlayerSlot;
      a.target = target;
      a.debuff = id == PotionId::WeakPotion ? Debuff::Weak : Debuff::Vulnerable;
      a.amount = p;
      q.push_back(a);
      break;
    }
    case PotionId::FlexPotion:
      push_player_strength(q, p);
      push_player_power(q, Power::StrengthDown, p);
      break;
    case PotionId::SpeedPotion:
      push_player_power(q, Power::Dexterity, p);
      push_player_power(q, Power::DexterityDown, p);
      break;
    case PotionId::BlessingOfTheForge:
      // ArmamentsAction(true): every card in hand, for the rest of combat.
      q.push_back(make_action(ActionKind::UpgradeHand));
      break;
    case PotionId::RegenPotion:
      push_player_power(q, Power::Regen, p);
      break;
    case PotionId::AncientPotion:
      push_player_power(q, Power::Artifact, p);
      break;
    case PotionId::LiquidBronze:
      push_player_power(q, Power::Thorns, p);
      break;
    case PotionId::EssenceOfSteel:
      push_player_power(q, Power::PlatedArmor, p);
      break;
    case PotionId::HeartOfIron:
      push_player_power(q, Power::Metallicize, p);
      break;
    case PotionId::CultistPotion:
      push_player_power(q, Power::Ritual, p);
      break;
    case PotionId::FruitJuice: {
      // increaseMaxHp(p, true): max HP and current HP rise together.
      Action a = make_action(ActionKind::GainMaxHp);
      a.amount = p;
      q.push_back(a);
      break;
    }
    // The Discovery potions (potion-effects.md §5.2): DiscoveryAction, so the
    // chosen card costs 0 this turn and Sacred Bark's potency is the copies.
    // The typed three may be skipped; the Colorless Potion may not, because
    // DiscoveryAction passes `skippable = cardType != null` and the colorless
    // constructor sets no type. No source card — a potion opened the menu.
    case PotionId::AttackPotion:
    case PotionId::SkillPotion:
    case PotionId::PowerPotion:
    case PotionId::ColorlessPotion: {
      Action a = make_action(ActionKind::RequestChoice);
      const bool colorless = id == PotionId::ColorlessPotion;
      a.amount = static_cast<int>(colorless ? ChoiceKind::DiscoverColorlessCard
                                            : ChoiceKind::DiscoverCard);
      a.choice.copies = p;
      a.choice.min_picks = colorless ? 1 : 0;
      a.choice.arrives_free = true;
      a.choice.pool = id == PotionId::AttackPotion  ? GenerationPool::ClassAttack
                      : id == PotionId::SkillPotion ? GenerationPool::ClassSkill
                      : id == PotionId::PowerPotion ? GenerationPool::ClassPower
                                                    : GenerationPool::Colorless;
      q.push_back(a);
      break;
    }
    case PotionId::ElixirPotion: {
      // ExhaustAction(isRandom=false, anyNumber=true, canPickZero=true): any
      // number of cards from hand, zero allowed (§5.7).
      Action a = make_action(ActionKind::RequestChoice);
      a.amount = static_cast<int>(ChoiceKind::ExhaustCardInHand);
      a.choice.max_picks = kMaxMultiSelectPicks;
      a.choice.min_picks = 0;
      q.push_back(a);
      break;
    }
    case PotionId::GamblersBrew:
      // Checked when the potion is used, not when the action runs: StS's use()
      // tests the hand before it queues GamblingChipAction.
      if (!state.current_hand.empty()) q.push_back(discard_for_draw_request());
      break;
    case PotionId::LiquidMemories: {
      // BetterDiscardPileToHandAction(p, newCost=0): exactly p cards, not
      // optional, each costing 0 this turn (§5.7). Sacred Bark makes it 2.
      Action a = make_action(ActionKind::RequestChoice);
      a.amount = static_cast<int>(ChoiceKind::DiscardToHand);
      a.choice.max_picks = p;
      a.choice.min_picks = p;
      a.choice.arrives_free = true;
      q.push_back(a);
      break;
    }
    case PotionId::DuplicationPotion:
      // The next p cards are played twice (T2); spent per card (T1), and an
      // unused charge loses one at end of round (Q3).
      push_player_power(q, Power::Duplication, p);
      break;
    case PotionId::DistilledChaos:
      // `for i < potency: addToBot(PlayTopCardAction(getRandomMonster(null,
      // true, cardRandomRng), false))` — every target rolled NOW (T3), and no
      // forced exhaust. The takes run back to back, so all p cards are off the
      // pile before the first is played (card-queue.md §2.2).
      for (int i = 0; i < p; ++i) {
        Action a = make_action(ActionKind::TakeTopCard);
        a.target = roll_card_target(state);
        q.push_back(a);
      }
      break;
    case PotionId::SneckoOil:
      // Draw p, then randomize the hand's costs. Both addToBot, so a card
      // Evolve draws during the draw arrives after the costs are rolled and
      // keeps its own — the queue order reproduces that.
      push_draw(q, p);
      q.push_back(make_action(ActionKind::RandomizeHandCosts));
      break;
    // Fairy in a Bottle is never drunk (FairyPotion.canUse is false); it
    // revives the player from revive_if_dying instead (§5.4).
    case PotionId::FairyPotion:
      assert(false && "Fairy in a Bottle is never drinkable");
      break;
    // Smoke Bomb queues nothing: SmokeBomb.use only flags the room and starts
    // the escape. use_potion ends the fight once everything queued has run
    // (§5.5).
    case PotionId::SmokeBomb:
      break;
    case PotionId::EntropicBrew:
      // EntropicBrew.use in combat (§5.6): every potion is rolled NOW, one per
      // belt slot rather than per empty one, from the floor's potion stream,
      // limited (no Fruit Juice). Each lands when its ObtainPotion runs, after
      // use_potion has freed the Brew's own slot, so it refills that too.
      for (int i = 0; i < state.potion_slots; ++i) {
        Action obtain = make_action(ActionKind::ObtainPotion);
        obtain.amount =
            static_cast<int>(random_potion(state.potion_rng, /*limited=*/true));
        q.push_back(obtain);
      }
      break;
  }
}

void fire_player_power_hooks(CombatState& state, Hook hook, ActionQueue& q,
                             CardId card, int attacker_slot) {
  const auto& powers = state.character.powers;
  // Canonical firing order = Power enum order (§4.4 determinism rule). Each
  // arm reads its stacks and pushes; nothing mutates here.
  const int demon_form = get_status(powers, Power::DemonForm);
  const int combust = get_status(powers, Power::Combust);
  const int feel_no_pain = get_status(powers, Power::FeelNoPain);
  const int dark_embrace = get_status(powers, Power::DarkEmbrace);
  const int evolve = get_status(powers, Power::Evolve);
  const int fire_breathing = get_status(powers, Power::FireBreathing);
  const int rupture = get_status(powers, Power::Rupture);
  const int juggernaut = get_status(powers, Power::Juggernaut);
  const int rage = get_status(powers, Power::Rage);
  const int flame_barrier = get_status(powers, Power::FlameBarrier);
  const int brutality = get_status(powers, Power::Brutality);
  const int berserk = get_status(powers, Power::Berserk);
  const int metallicize = get_status(powers, Power::Metallicize);
  const int strength_down = get_status(powers, Power::StrengthDown);
  const int thorns = get_status(powers, Power::Thorns);
  const int plated_armor = get_status(powers, Power::PlatedArmor);
  const int magnetism = get_status(powers, Power::Magnetism);
  const int mayhem = get_status(powers, Power::Mayhem);
  const int next_turn_block = get_status(powers, Power::NextTurnBlock);
  const int ritual = get_status(powers, Power::Ritual);
  const int regen = get_status(powers, Power::Regen);
  const int dexterity_down = get_status(powers, Power::DexterityDown);

  switch (hook) {
    case Hook::TurnStartPlayer:
      if (demon_form > 0) push_player_strength(q, demon_form);
      if (brutality > 0) {
        Action a = make_action(ActionKind::LoseHp);
        a.amount = brutality;
        q.push_back(a);
        push_draw(q, brutality);
      }
      if (berserk > 0) {
        Action a = make_action(ActionKind::GainEnergy);
        a.amount = berserk;
        q.push_back(a);
      }
      // Magnetism: `stacks` random colorless cards, at full price — the card
      // says "add", not "add for free", unlike Transmutation.
      if (magnetism > 0) {
        Action a = make_action(ActionKind::GenerateCards);
        a.amount = magnetism;
        a.gen_pool = GenerationPool::Colorless;
        a.gen_pile = GeneratedPile::Hand;
        q.push_back(a);
      }
      // Mayhem: play the top card of the draw pile, once per stack — AFTER the
      // turn's draw (card-queue.md §2.1; the wiki: "Mayhem activates after
      // drawing cards"). MayhemPower.atStartOfTurn queues a wrapper per stack
      // that, when it runs, rolls the target and queues the take at the
      // bottom, behind the draw and the post-draw relics already queued. This
      // used to take the card on top before the draw.
      for (int i = 0; i < mayhem; ++i) {
        q.push_back(make_action(ActionKind::MayhemRoll));
      }
      // Self-Forming Clay's block, banked by last turn's HP losses. Granted
      // then cleared, exactly as StS's NextTurnBlockPower does in
      // atStartOfTurn. Not card block, so Dexterity and Frail leave it alone.
      if (next_turn_block > 0) {
        push_player_block(q, next_turn_block);
        push_remove_player_power(q, Power::NextTurnBlock);
      }
      // Flame Barrier is "this turn" from the play until the START of the next
      // player turn — it must survive the enemy phase to retaliate (ROB wiki
      // ruling), so it expires here rather than at end of turn.
      if (flame_barrier > 0) push_remove_player_power(q, Power::FlameBarrier);
      break;
    case Hook::TurnEndPlayer:
      if (combust > 0) {
        // Lose 1 HP per cast, then fixed damage to all enemies. `stacks` is the
        // accumulated damage; casts are counted separately (mixed upgrades).
        if (state.character.combust_casts > 0) {
          Action a = make_action(ActionKind::LoseHp);
          a.amount = state.character.combust_casts;
          q.push_back(a);
        }
        Action a = make_action(ActionKind::DamageAllEnemies);
        a.amount = combust;
        q.push_back(a);
      }
      // Rage lasts only the player's own turn.
      if (rage > 0) push_remove_player_power(q, Power::Rage);
      // Double Tap's charges are "this turn" too — unused ones are lost.
      if (get_status(state.character.powers, Power::DoubleTap) > 0) {
        push_remove_player_power(q, Power::DoubleTap);
      }
      // Flex's Strength Down: give back exactly what was gained, then clear the
      // marker. Queued LAST so anything this turn that read Strength (Combust
      // is fixed damage, but a future end-of-turn attack would not be) has
      // already resolved at the buffed value.
      if (strength_down > 0) {
        push_player_strength(q, -strength_down);
        push_remove_player_power(q, Power::StrengthDown);
      }
      // Speed Potion's Dexterity Down: the same shape as Strength Down.
      if (dexterity_down > 0) {
        push_player_power(q, Power::Dexterity, -dexterity_down);
        push_remove_player_power(q, Power::DexterityDown);
      }
      // Cultist Potion: the PLAYER's Ritual gains Strength at the end of each
      // of the player's turns, starting with the turn it was drunk. StS's
      // RitualPower does this in atEndOfTurn(isPlayer) for the player and in
      // atEndOfRound (with skipFirst) for an enemy; the enemy's lives in the
      // enemy hooks and is untouched (potion-effects.md Q5).
      if (ritual > 0) push_player_strength(q, ritual);
      // Regen Potion: heal by the current stacks. The stack is taken off by the
      // end-of-turn tick, after this drain (turn_loop.cc, handle_end_turn).
      if (regen > 0) push_player_heal(q, regen);
      break;
    case Hook::TurnEndPlayerPreCards:
      // StS's atEndOfTurnPreEndTurnCards: this block lands before Burn and the
      // end-of-turn curses play, so it can absorb Burn's damage
      // (curse-effects.md §1.1).
      if (metallicize > 0) push_player_block(q, metallicize);
      // Plated Armor's block is NOT card block: Dexterity and Frail do not
      // modify it. push_player_block leaves card_block false, so that holds by
      // construction rather than by remembering to exclude them.
      if (plated_armor > 0) push_player_block(q, plated_armor);
      break;
    case Hook::CardPlayed:
      // Rage: block whenever an Attack is played this turn.
      if (rage > 0 && CARD_DATABASE.at(card).type == CardType::Attack) {
        push_player_block(q, rage);
      }
      break;
    case Hook::CardExhausted:
      if (feel_no_pain > 0) push_player_block(q, feel_no_pain);
      if (dark_embrace > 0) push_draw(q, dark_embrace);
      break;
    case Hook::BlockGainedPlayer:
      // Juggernaut: fixed damage to a random enemy, rolled per trigger at
      // execution time.
      if (juggernaut > 0) {
        Action a = make_action(ActionKind::DamageRandomEnemy);
        a.amount = juggernaut;
        q.push_back(a);
      }
      break;
    case Hook::HpLostPlayer:
      // Rupture: only self-inflicted HP loss reaches this hook (it fires from
      // the LoseHp executor; enemy attack damage goes through DealDamage).
      if (rupture > 0) push_player_strength(q, rupture);
      break;
    case Hook::CardDrawn: {
      const CardType type = CARD_DATABASE.at(card).type;
      // Evolve: Status only. Fire Breathing: Status AND Curse.
      if (evolve > 0 && type == CardType::Status) push_draw(q, evolve);
      if (fire_breathing > 0 &&
          (type == CardType::Status || type == CardType::Curse)) {
        Action a = make_action(ActionKind::DamageAllEnemies);
        a.amount = fire_breathing;
        q.push_back(a);
      }
      break;
    }
    case Hook::PlayerAttacked:
      // Flame Barrier retaliates against THE ATTACKER (`attacker_slot`) on
      // every attack, whether or not the damage got through block.
      //
      // Both retaliations are StS's addToTop (FlameBarrierPower and
      // ThornsPower.onAttacked), so each lands before the attacker's next hit,
      // and one that kills it stops the rest of a multi-hit (ordering-notes.md
      // §26). Pushed to the back, every hit landed first.
      if (flame_barrier > 0 && attacker_slot >= 0) {
        Action a = make_action(ActionKind::DealFixedDamage);
        a.target = attacker_slot;
        a.amount = flame_barrier;
        stage_top(state, a);
      }
      // Thorns is Flame Barrier's shape with a different lifetime: it keys on
      // BEING ATTACKED, not on being hurt, so it fires through full block — and
      // unlike Flame Barrier it never expires. Fixed damage, so Strength and
      // Vulnerable do not scale it.
      if (thorns > 0 && attacker_slot >= 0) {
        Action a = make_action(ActionKind::DealFixedDamage);
        a.target = attacker_slot;
        a.amount = thorns;
        stage_top(state, a);
      }
      break;
    case Hook::TurnStartEnemy:
    case Hook::TurnEndEnemy:
    case Hook::EnemyDamaged:
    case Hook::OnAnyDamage:
    case Hook::EnemyHpThreshold:
    case Hook::EnemyDeath:
    case Hook::EnemyWake:
    case Hook::BecameLastEnemy:
      break;  // enemy-side hooks
    // Relic hooks: no player POWER responds to these. Relics answer them in
    // fire_relic_hooks. Enumerated for the same reason as the enemy registry —
    // a new hook should not compile until every registry has considered it.
    case Hook::PlayerHpLostAny:
    case Hook::CombatStartPreDraw:
    case Hook::CombatStart:
    case Hook::TurnStartPostDraw:
    case Hook::BlockBroken:
    case Hook::ShuffleDrawPile:
    case Hook::PotionDrunk:
    case Hook::CombatEnd:
    case Hook::CombatEndPreVictory:
      break;
  }
}

// ---------------------------------------------------------------------------
// Executors + drain
// ---------------------------------------------------------------------------

namespace {

bool valid_enemy_slot(const CombatState& state, int slot) {
  return slot >= 0 && slot < static_cast<int>(state.enemies.size());
}

// Shuffle a card into the draw pile: StS's CardGroup.addToRandomSpot, reached
// from ShowCardAndAddToDrawPileEffect's constructor, so the card is in the pile
// as the action runs. An empty pile takes it with no roll. Otherwise it goes in
// at cardRandomRng.random(size - 1), an index in [0, size - 1]: the top is the
// last element, so a card shuffled into a non-empty pile is never the next
// draw. The roll is the card-random stream's, not the combat stream's (task
// #31; docs/research/pile-card-storage.md (d) item 3).
void add_to_random_spot(CombatState& state, const Card& card) {
  std::vector<Card>& pile = state.draw_pile;
  if (pile.empty()) {
    pile.push_back(card);
    return;
  }
  std::uniform_int_distribution<std::size_t> pos(0, pile.size() - 1);
  pile.insert(pile.begin() + pos(state.card_rng), card);
}

// Remove one copy MATCHING `card` (id and instance state) from a pile.
// Returns false if absent. Matching the instance matters once two copies of a
// card can differ — taking an arbitrary one would be the wrong card.
bool take_from_pile(std::vector<Card>& pile, const Card& card) {
  for (auto it = pile.begin(); it != pile.end(); ++it) {
    if (it->same_as(card)) {
      pile.erase(it);
      return true;
    }
  }
  return false;
}

// Apply fixed (thorns-type) damage to one enemy: no Strength/Weak/Vulnerable
// modifiers, but block still absorbs it (verified: the wiki speaks of
// "unblocked damage" from such sources). Fires the ANY-damage hook family —
// the HP threshold interrupt, Lagavulin's wake — but NOT Hook::EnemyDamaged,
// whose listeners (Curl Up, Angry) are attack-only in StS.
// An enemy's block BREAKS when damage meets or exceeds it — equality counts
// (decompiled decrementBlock: `damageAmount == currentBlock` takes the same
// branch as `>`), and there must have been block to break.
//
// Two things this deliberately does not do. It is never called for the player:
// StS guards the relic loop with `this instanceof AbstractMonster`, so a player
// whose own block breaks triggers nothing — a direct port of onBlockBroken's
// signature would have applied Hand Drill's Vulnerable to the player. And it is
// not called from the HP-loss path, which decrementBlock skips outright.
void fire_block_broken(CombatState& state, int slot, int block_before,
                       int damage, ActionQueue& q) {
  if (block_before > 0 && damage >= block_before) {
    fire_relic_hooks(state, Hook::BlockBroken, q, slot);
  }
}

// The Guardian's Mode Shift (bosses.md §2.3), TheGuardian.damage. HP it loses
// while open adds to the count and takes the same off the power, if the power
// is there; nothing counts while it is dying or once the switch is queued
// (closeUpTriggered). Blocked damage loses no HP, so it does not count. When
// the count reaches the threshold the switch to defensive mode is queued at
// the back, as StS's ChangeStateAction is added to the bottom: a multi-hit
// card's later hits land first.
void count_mode_shift(CombatState& state, int slot, int hp_lost,
                      ActionQueue& q) {
  Enemy& e = state.enemies[slot];
  if (e.mode_shift_threshold <= 0) return;  // not the Guardian
  if (hp_lost <= 0 || e.hp <= 0 || !e.guardian_open || e.mode_shift_triggered) {
    return;
  }
  e.mode_shift_damage += hp_lost;
  auto power = e.powers.find(Power::ModeShift);
  if (power != e.powers.end()) power->second -= hp_lost;
  if (e.mode_shift_damage >= e.mode_shift_threshold) {
    e.mode_shift_damage = 0;
    e.mode_shift_triggered = true;
    Action shift;
    shift.kind = ActionKind::GuardianDefensiveMode;
    shift.target = slot;
    q.push_back(shift);
  }
}

void apply_fixed_damage(CombatState& state, int slot, int amount,
                        ActionQueue& q, ResolutionContext& ctx) {
  if (!valid_enemy_slot(state, slot) || amount <= 0) return;
  Enemy& e = state.enemies[slot];
  if (e.hp <= 0) return;
  const int hp_before = e.hp;
  // Thorns-type damage is still DAMAGE, not HP loss, so it breaks block and
  // Hand Drill answers it: decrementBlock skips only DamageType.HP_LOSS.
  const int block_before = e.current_block;
  apply_damage_to_hp_block(e.hp, e.current_block, amount);
  fire_block_broken(state, slot, block_before, amount, q);
  count_mode_shift(state, slot, hp_before - state.enemies[slot].hp, q);
  if (e.hp < hp_before) {
    const bool was_asleep = e.is_asleep;
    fire_enemy_hooks(state, slot, Hook::OnAnyDamage, q);
    if (was_asleep) fire_enemy_hooks(state, slot, Hook::EnemyWake, q);
    fire_enemy_hooks(state, slot, Hook::EnemyHpThreshold, q);
  }
  if (hp_before > 0 && state.enemies[slot].hp <= 0) ctx.record_death(slot);
}

// One player attack landing on one enemy slot: the shared damage path for
// targeted attacks and for Sword Boomerang's random hits. `dmg` is FINAL —
// Strength, Vigor, Weak, Vulnerable and Pen Nib are already in it, applied once
// when the card was played (curse-effects.md §3.8, StS's calculateCardDamage in
// useCard). What happens here is what StS's AbstractMonster.damage does with
// the number it is handed: block, The Boot, the on-damaged hooks.
void player_attack_enemy(CombatState& state, int slot, int dmg,
                         ActionQueue& q, ResolutionContext& ctx) {
  if (!valid_enemy_slot(state, slot)) return;
  if (state.enemies[slot].hp <= 0) return;
  const int hp_before = state.enemies[slot].hp;

  // The Boot acts on what is left AFTER block, so the block subtraction is
  // done here rather than inside apply_damage_to_hp_block: the relic needs to
  // see the unblocked remainder to decide, and a fully-absorbed attack must
  // stay absorbed.
  const int block_before = state.enemies[slot].current_block;
  const int blocked = std::min(dmg, block_before);
  state.enemies[slot].current_block -= blocked;
  fire_block_broken(state, slot, block_before, dmg, q);
  const int to_hp = boot_adjusted_damage(state, dmg - blocked);
  state.enemies[slot].hp -= to_hp;
  if (state.enemies[slot].hp < 0) state.enemies[slot].hp = 0;
  // Track what actually reached HP — Reaper heals the unblocked total.
  ctx.unblocked_damage_dealt += hp_before - state.enemies[slot].hp;
  count_mode_shift(state, slot, hp_before - state.enemies[slot].hp, q);
  if (state.enemies[slot].hp < hp_before) {
    // The on-damaged hook family. OnDamaged first: the damage-wake
    // RewriteIntent (guarded on is_asleep) sets the Stunned intent while still
    // asleep; then the wake itself; then HP-threshold interrupts.
    const bool was_asleep = state.enemies[slot].is_asleep;
    fire_enemy_hooks(state, slot, Hook::EnemyDamaged, q);
    fire_enemy_hooks(state, slot, Hook::OnAnyDamage, q);
    if (was_asleep) fire_enemy_hooks(state, slot, Hook::EnemyWake, q);
    fire_enemy_hooks(state, slot, Hook::EnemyHpThreshold, q);
  }
  if (hp_before > 0 && state.enemies[slot].hp <= 0) ctx.record_death(slot);
}

// A uniformly-random living enemy slot, or -1 if none. Consumes RNG only when
// there is a choice to make.
int pick_random_living_enemy(CombatState& state) {
  std::vector<int> living;
  for (std::size_t i = 0; i < state.enemies.size(); ++i) {
    if (state.enemies[i].hp > 0) living.push_back(static_cast<int>(i));
  }
  if (living.empty()) return -1;
  std::uniform_int_distribution<int> pick(0,
                                          static_cast<int>(living.size()) - 1);
  return living[pick(state.rng)];
}

// Defined with the rest of the choice code, below.
void open_multi_select(CombatState& state, const PendingChoice& built,
                       ActionQueue& q);

void execute(CombatState& state, const Action& a, ActionQueue& q,
             ResolutionContext& ctx) {
  switch (a.kind) {
    case ActionKind::DealDamage: {
      // One hit, either direction. Damage is computed at execution time —
      // Strength applies per hit (TwinStrike + Flex parity), and an enemy's
      // start-of-turn Ritual Strength (queued ahead of its attack) is visible.
      if (a.target == kPlayerSlot) {
        // Enemy -> player. Note this does NOT fire HpLostPlayer: Rupture keys
        // on self-inflicted HP loss only, never on enemy damage.
        if (!valid_enemy_slot(state, a.actor)) break;
        // DamageAction.update drops damage whose owner is dying, THORNS
        // excepted: the rest of a multi-hit from an enemy that a retaliation
        // killed never lands (ordering-notes.md §26).
        if (state.enemies[a.actor].hp <= 0) break;
        const int dmg = compute_attack_damage(
            a.amount, state.enemies[a.actor].powers,
            state.enemies[a.actor].debuffs, state.character.debuffs,
            /*strength_mult=*/1, player_vulnerable_multiplier(state));
        // Blood for Blood counts HP-loss events from ANY source, so unblocked
        // enemy damage counts too (Rupture, by contrast, does not fire here).
        if (damage_player(state, dmg, /*from_attack=*/true)) {
          record_hp_loss_event(state);
          // Centennial Puzzle, Runic Cube and Self-Forming Clay key on losing
          // HP from ANY source, so unlike Rupture they do fire here.
          fire_relic_hooks(state, Hook::PlayerHpLostAny, q);
        }
        // Flame Barrier retaliates on being attacked, even if fully blocked.
        // a.card is None here — an enemy attack has no card — and the
        // PlayerAttacked arm keys on attacker_slot and never reads it.
        fire_player_power_hooks(state, Hook::PlayerAttacked, q, a.card,
                                a.actor);
        break;
      }
      // Player -> enemy. The amount is final: handle_play_card computed it
      // when the card was played (curse-effects.md §3.8), so Strength gained
      // since — Red Skull's +3 from a loss mid-card — does not reach this hit.
      const bool target_was_alive = valid_enemy_slot(state, a.target) &&
                                    state.enemies[a.target].hp > 0;
      player_attack_enemy(state, a.target, a.amount, q, ctx);
      // Feed and Hand of Greed: "If Fatal". FeedAction raises max HP, and
      // GreedAction adds the gold, inside the action that killed, straight
      // after damage(), so both come before anything queued behind the card,
      // Sharp Hide's thorns included (post-win-queue.md §4 D6). Staged last,
      // so they run before what the hit itself staged, as an immediate call
      // would. None of the Act 1 roster are minions, the one case StS
      // excludes.
      if (target_was_alive && state.enemies[a.target].hp <= 0 &&
          a.card != CardId::None) {
        const CardData& card = CARD_DATABASE.at(a.card);
        if (card.max_hp_on_kill > 0) {
          Action feed = make_action(ActionKind::GainMaxHp);
          feed.amount = card.max_hp_on_kill;
          stage_top(state, feed);
        }
        if (card.gold_on_kill > 0) {
          Action greed = make_action(ActionKind::GainGold);
          greed.amount = card.gold_on_kill;
          stage_top(state, greed);
        }
      }
      break;
    }
    case ActionKind::DamageRandomEnemyAttack: {
      // Sword Boomerang: each hit rolls its own target at EXECUTION time, so a
      // hit that kills an enemy changes the pool for the next hit. The damage
      // is computed here too, against the target just rolled: StS's
      // AttackDamageRandomEnemyAction calls calculateCardDamage when it runs,
      // the one card damage that is not fixed at play.
      const int slot = pick_random_living_enemy(state);
      if (slot >= 0) {
        const int dmg = compute_attack_damage(
            a.amount, state.character.powers, state.character.debuffs,
            state.enemies[slot].debuffs, a.strength_mult,
            vulnerable_damage_multiplier(state));
        player_attack_enemy(state, slot, dmg, q, ctx);
      }
      break;
    }
    case ActionKind::DealFixedDamage:
      if (a.target == kPlayerSlot) {
        // Fixed damage TO the player: Burn and Decay at the end of the turn.
        // Blockable. Their DamageInfo has the PLAYER as its owner, so HP that
        // gets through fires Rupture, whose wasHPLost keys on
        // `info.owner == owner` (wiki Rupture: "Burn and Decay … will still
        // trigger Rupture, as long as the damage is not fully negated by
        // Block"). actor == kPlayerSlot marks that source; an enemy's
        // thorns-type damage would carry its own slot and not fire it.
        if (damage_player(state, a.amount, /*from_attack=*/false)) {
          record_hp_loss_event(state);  // Blood for Blood counts it
          if (a.actor == kPlayerSlot) {
            fire_player_power_hooks(state, Hook::HpLostPlayer, q);
          }
          fire_relic_hooks(state, Hook::PlayerHpLostAny, q);
        }
        break;
      }
      apply_fixed_damage(state, a.target, a.amount, q, ctx);
      break;
    case ActionKind::DamageAllEnemies: {
      // Expand at execution so the target set is current (an earlier action in
      // this same drain may have killed or spawned an enemy).
      for (std::size_t i = 0; i < state.enemies.size(); ++i) {
        if (state.enemies[i].hp > 0) {
          apply_fixed_damage(state, static_cast<int>(i), a.amount, q, ctx);
        }
      }
      break;
    }
    case ActionKind::DamageRandomEnemy: {
      // Juggernaut: a fresh uniform roll per trigger, at execution time.
      std::vector<int> living;
      for (std::size_t i = 0; i < state.enemies.size(); ++i) {
        if (state.enemies[i].hp > 0) living.push_back(static_cast<int>(i));
      }
      if (living.empty()) break;
      std::uniform_int_distribution<int> pick(
          0, static_cast<int>(living.size()) - 1);
      apply_fixed_damage(state, living[pick(state.rng)], a.amount, q, ctx);
      break;
    }
    case ActionKind::LoseHp:
      // Every reaction needs HP actually lost. Tungsten Rod taking Combust's 1
      // to 0, or Buffer stopping Regret, fires none of them — StS's
      // `if (damageAmount > 0)` in AbstractPlayer.damage, which the damage
      // paths below already follow.
      if (lose_player_hp(state, a.amount)) {
        // Blood for Blood counts HP-loss EVENTS from any source (Stage 4b).
        record_hp_loss_event(state);
        // Rupture: HP lost from a card or power (never from enemy damage).
        fire_player_power_hooks(state, Hook::HpLostPlayer, q);
        fire_relic_hooks(state, Hook::PlayerHpLostAny, q);
      }
      break;
    case ActionKind::GainBlock: {
      int amount = a.amount;
      if (a.card_block) {
        // Card block math (Dexterity adds, then Frail reduces 25%, floored —
        // StS order). Applies ONLY to block gained from cards.
        // If Dexterity is negative, we don't subtract block (you can't gain
        // negative block), the min is 0.
        amount =
            amount + get_status(state.character.powers, Power::Dexterity) >= 0
                ? amount + get_status(state.character.powers, Power::Dexterity)
                : 0;
        if (get_status(state.character.debuffs, Debuff::Frail) > 0) {
          amount =
              static_cast<int>(std::floor(static_cast<float>(amount) * 0.75f));
        }
        // Panic Button's No Block (Debuff::NoBlock) belongs here: it zeroes
        // block gained FROM CARDS for 2 turns, and this branch is exactly the
        // card-block path. Everything else — Metallicize, Plated Armor,
        // Entrench, relics — reaches gain_block with card_block false and must
        // keep working.
        if (get_status(state.character.debuffs, Debuff::NoBlock) > 0) {
          amount = 0;
        }
      }
      gain_block(state, a.target, amount);
      // Juggernaut: whenever the PLAYER gains block, from any source.
      if (a.target == kPlayerSlot && amount > 0) {
        fire_player_power_hooks(state, Hook::BlockGainedPlayer, q);
      }
      break;
    }
    case ActionKind::GainEnergy:
      gain_energy(state, a.amount);
      break;
    case ActionKind::DrawCards:
      // Battle Trance forbids further draws this turn (query, not a hook).
      if (!can_draw(state)) break;
      for (int i = 0; i < a.amount; ++i) {
        const std::optional<CardId> drawn = draw_one(state, q);
        // Evolve / Fire Breathing key on the drawn card's type.
        if (drawn.has_value()) {
          fire_player_power_hooks(state, Hook::CardDrawn, q, *drawn);
        }
      }
      break;
    case ActionKind::ApplyDebuff:
      if (a.target == kPlayerSlot) {
        // An enemy actor makes it StS's isSourceMonster (debuff-timing.md), as
        // does Doubt or Shame, which pass the flag themselves.
        apply_debuff(state,
                     DebuffApplication{a.debuff, a.amount, Target::Character,
                                       /*from_enemy=*/a.actor >= 0 ||
                                           a.as_source_monster},
                     kNoSlot);
      } else if (apply_debuff(state,
                              DebuffApplication{a.debuff, a.amount,
                                                Target::Enemy},
                              a.target)) {
        // Both hang off the debuff having actually LANDED. Sadistic Nature
        // first, then Champion Belt, so the Weak is queued behind the damage
        // the Vulnerable earned — a fixed order, since both are follow-ups to
        // the same application and neither reads what the other wrote.
        push_sadistic_nature(state, a.target, q);
        push_champion_belt(state, a.debuff, a.target, q);
      }
      break;
    case ActionKind::ApplyPower:
      if (a.target == kPlayerSlot) {
        apply_power(state,
                    PowerApplication{a.power, a.amount, Target::Character},
                    kNoSlot);
        // Combust's second counter: stacks hold the accumulated damage, so the
        // per-cast 1 HP loss is counted here (Combust + Combust+ = 2 HP, 12
        // dmg).
        if (a.power == Power::Combust) state.character.combust_casts += 1;
        // C1, ApplyPowerAction's Corruption branch: every Skill in the hand and
        // the three piles gets modifyCostForCombat(-9), on every application.
        // A card in flight or waiting in the card queue is in none of the four
        // groups StS loops over, and is left alone (pile-costs.md §4.1).
        if (a.power == Power::Corruption) {
          for (std::vector<Card>* pile :
               {&state.current_hand, &state.draw_pile, &state.discard_pile,
                &state.exhaust_pile}) {
            for (Card& c : *pile) {
              if (corruption_writes_to(state, c)) set_combat_cost(c, 0);
            }
          }
        }
      } else {
        const bool landed = apply_power(
            state, PowerApplication{a.power, a.amount, Target::Enemy},
            a.target);
        // A NEGATIVE power is a debuff in StS terms (Disarm's "lose Strength"),
        // so Sadistic Nature sees it — but never Shackled, which StS excludes
        // by name. That exclusion is what stops Dark Shackles triggering twice:
        // its Strength loss counts, the give-back does not.
        if (landed && a.amount < 0 && a.power != Power::Shackled) {
          push_sadistic_nature(state, a.target, q);
        }
      }
      break;
    case ActionKind::RemovePower:
      // Either side: enemy (Lagavulin dropping Metallicize on wake) or player
      // (Rage / Flame Barrier expiring at their turn boundary).
      if (a.target == kPlayerSlot) {
        state.character.powers.erase(a.power);
      } else if (valid_enemy_slot(state, a.target)) {
        state.enemies[a.target].powers.erase(a.power);
      }
      break;
    case ActionKind::RewriteIntent:
      // Only meaningful for a living enemy (a dead one takes no turn).
      if (valid_enemy_slot(state, a.target) && state.enemies[a.target].hp > 0) {
        state.enemies[a.target].last_move = a.move;
      }
      break;
    case ActionKind::Wake:
      if (valid_enemy_slot(state, a.target)) {
        state.enemies[a.target].is_asleep = false;
      }
      break;
    case ActionKind::ExhaustCard: {
      move_to_exhaust(state, a.as_card());
      corruption_settle_hand(state);  // C5: CardGroup.moveToExhaustPile
      // Sentinel: energy when THIS card is exhausted — by any means, and
      // notably not by being played (playing it discards instead). Corruption,
      // True Grit and Fiend Fire are the usual triggers.
      const int energy = CARD_DATABASE.at(a.card).energy_when_exhausted;
      if (energy > 0) gain_energy(state, energy);
      // Feel No Pain / Dark Embrace: whenever a card is exhausted.
      fire_player_power_hooks(state, Hook::CardExhausted, q, a.card);
      // Charon's Ashes hangs off the same event. The hook already existed and
      // nothing fired it for RELICS — the §6.10 shape, where a hook is present
      // but unreached — so this call is the wiring, not just the relic.
      //
      // Powers before relics, as everywhere else in the engine. Nothing here
      // reads what the other wrote: Feel No Pain gains block, Dark Embrace
      // draws, and Charon's Ashes damages enemies.
      fire_relic_hooks(state, Hook::CardExhausted, q);
      break;
    }
    case ActionKind::DiscardCard:
      // CardGroup.moveToDiscardPile, which runs C5. A card CREATED in the
      // discard (AddCardToPile, a full hand's overflow) goes through
      // discardPile.addToTop instead, which does not.
      move_to_discard(state, a.as_card());
      corruption_settle_hand(state);
      break;
    case ActionKind::GuardianDefensiveMode: {
      // changeState("Defensive Mode"): Mode Shift removed, 20 block, the
      // threshold +10, and the intent becomes Close Up at once.
      if (!valid_enemy_slot(state, a.target)) break;
      Enemy& g = state.enemies[a.target];
      if (g.hp <= 0) break;
      // The removal and the block are queued at the bottom in StS, and
      // nothing is queued behind this action that could come between.
      g.powers.erase(Power::ModeShift);
      g.current_block += 20;
      g.mode_shift_threshold += 10;
      g.guardian_open = false;
      // The intent, at once: during its own turn this overrides the move its
      // takeTurn already set, as the turn loop's interrupt check expects.
      g.last_move = MoveName::CloseUp;
      g.consecutive_count = 1;
      break;
    }
    case ActionKind::GuardianOffensiveMode: {
      // changeState("Offensive Mode"): open again at once, while the power,
      // the reset and the block loss are queued at the bottom, behind Twin
      // Slam's hits and its Sharp Hide removal. So HP lost to a retaliation
      // during the hits is counted and then discarded by the reset, and the
      // block lost is what it had now.
      if (!valid_enemy_slot(state, a.target)) break;
      Enemy& g = state.enemies[a.target];
      g.guardian_open = true;
      g.mode_shift_triggered = false;
      Action rearm;
      rearm.kind = ActionKind::GuardianRearmModeShift;
      rearm.target = a.target;
      rearm.amount = g.current_block;
      q.push_back(rearm);
      break;
    }
    case ActionKind::GuardianRearmModeShift: {
      // ApplyPowerAction(ModeShiftPower(dmgThreshold)), ChangeState("Reset
      // Threshold"), LoseBlockAction(the block when it opened). The power was
      // removed when it closed, so it is set rather than stacked.
      if (!valid_enemy_slot(state, a.target)) break;
      Enemy& g = state.enemies[a.target];
      g.powers[Power::ModeShift] = g.mode_shift_threshold;
      g.mode_shift_damage = 0;
      g.current_block = std::max(0, g.current_block - a.amount);
      break;
    }
    case ActionKind::UpgradeBurns: {
      // BurnIncreaseAction (bosses.md §2.2): the draw and discard piles only,
      // then three Burn+ shown and added to the discard pile.
      for (std::vector<Card>* pile : {&state.draw_pile, &state.discard_pile}) {
        for (Card& c : *pile) {
          if (c.card_id == CardId::Burn) c.card_id = CardId::BurnPlus;
        }
      }
      for (int i = 0; i < 3; ++i) move_to_discard(state, Card{CardId::BurnPlus});
      // burnUpgraded: every later Sear makes a Burn+.
      if (valid_enemy_slot(state, a.actor)) {
        for (auto& [name, move] : state.enemies[a.actor].moves) {
          for (CardId& card : move.adds_to_discard) {
            if (card == CardId::Burn) card = CardId::BurnPlus;
          }
        }
      }
      break;
    }
    case ActionKind::RandomizeHandCosts:
      // Snecko Oil (RandomizeHandCostAction): `if (card.cost < 0 ||
      // card.cost == (newCost = random(3))) continue; cost = costForTurn =
      // newCost`. Confusion's rule, applied to the whole hand at once, with
      // two differences that both fall out of the source: the roll is skipped
      // entirely for an X-cost or unplayable card (ours print unplayables at 0,
      // so the flag excludes them), and freeToPlayOnce is left alone —
      // Confusion clears it, this does not. An equal roll keeps a turn
      // discount, as Confusion's does.
      for (Card& c : state.current_hand) {
        if (CARD_DATABASE.at(c.card_id).unplayable || combat_layer_cost(c) < 0) {
          continue;
        }
        const int roll = std::uniform_int_distribution<int>(
            0, kConfusionMaxCost)(state.card_rng);
        if (roll != combat_layer_cost(c)) set_combat_cost(c, roll);
      }
      break;
    case ActionKind::UpgradeHand:
      // Armaments+: upgrade every card in hand, in place (Searing Blow bumps
      // its counter rather than swapping id).
      for (Card& c : state.current_hand) upgrade_card_in_place(c);
      break;
    case ActionKind::UpgradeRandomCardInHand: {
      // Warped Tongs (decompiled UpgradeRandomCardAction): every card in hand
      // that canUpgrade and is not a Status — upgrade_card_in_place refuses
      // Status, Curse and upgraded cards, and keeps Searing Blow going — then
      // one of them. StS shuffles the group with shuffleRng and takes the
      // first; a uniform pick on the combat stream is the same distribution.
      // Nothing is drawn when nothing qualifies, as StS skips the shuffle.
      std::vector<int> eligible;
      for (int i = 0; i < static_cast<int>(state.current_hand.size()); ++i) {
        Card probe = state.current_hand[i];
        if (upgrade_card_in_place(probe)) eligible.push_back(i);
      }
      if (eligible.empty()) break;
      std::uniform_int_distribution<std::size_t> pick(0, eligible.size() - 1);
      upgrade_card_in_place(state.current_hand[eligible[pick(state.rng)]]);
      break;
    }
    case ActionKind::UpgradeAllPiles:
      // Apotheosis. upgrade_card_in_place already refuses what cannot be
      // upgraded — already-upgraded cards, Status and Curse — which is exactly
      // StS's canUpgrade filter, so no second guard is needed here.
      for (std::vector<Card>* pile :
           {&state.current_hand, &state.draw_pile, &state.discard_pile,
            &state.exhaust_pile}) {
        for (Card& c : *pile) upgrade_card_in_place(c);
      }
      break;
    case ActionKind::DrawPileToHand: {
      // Violence: N random cards of a type, taken from ANYWHERE in the draw
      // pile. Selection is without replacement, so a pile holding fewer
      // matches than asked for simply yields fewer — StS does the same.
      std::vector<int> matching;
      for (int i = 0; i < static_cast<int>(state.draw_pile.size()); ++i) {
        if (CARD_DATABASE.at(state.draw_pile[i].card_id).type == a.card_type) {
          matching.push_back(i);
        }
      }
      std::shuffle(matching.begin(), matching.end(), state.rng);
      const int take =
          std::min(static_cast<int>(matching.size()), std::max(a.amount, 0));
      std::vector<int> chosen(matching.begin(), matching.begin() + take);
      // Erase from the highest index down, so the earlier indices stay valid.
      std::sort(chosen.begin(), chosen.end(),
                [](int lhs, int rhs) { return lhs > rhs; });
      for (int idx : chosen) {
        const Card card = state.draw_pile[static_cast<std::size_t>(idx)];
        state.draw_pile.erase(state.draw_pile.begin() + idx);
        // Overflow past the hand limit goes to the discard pile, which is what
        // add_card_to_hand already does for every other generated card.
        add_card_to_hand(state, card);
      }
      break;
    }
    case ActionKind::DiscountRandomCardInHand: {
      // Madness. StS picks a random card from the WHOLE hand and re-rolls until
      // it lands on an eligible one; picking uniformly from the eligible set is
      // the same distribution with a fixed number of draws, which is what keeps
      // the stream stable (the same ruling as Discovery's three).
      //
      // The two users read different layers (decompiled MadnessAction,
      // MummifiedHand.onUseCard; §6.27):
      //
      //   Madness — `costForTurn > 0`, and if no card qualifies, `cost > 0`
      //   (the combat layer). freeToPlayOnce is NOT checked, so a Forethought'd
      //   card can still be picked. Writes `cost = costForTurn = 0`.
      //
      //   Mummified Hand — `cost > 0 && costForTurn > 0 && !freeToPlayOnce`,
      //   with no fallback, so a hand of already-free cards gives it nothing.
      //   Writes setCostForTurn(0).
      //
      // `costForTurn` here is the turn layer, which holds Corruption's 0 now
      // that Corruption writes it (pile-costs.md §4.1), not the full effective
      // cost, which would also fold in free_once. X-cost cards are never
      // eligible: their layers are negative.
      const bool madness = a.discount_layer == CostLayer::Combat;
      const auto cost_for_turn = [](const Card& c) {
        return turn_layer_cost(c);
      };
      std::vector<int> better, fallback;
      for (int i = 0; i < static_cast<int>(state.current_hand.size()); ++i) {
        const Card& c = state.current_hand[i];
        if (madness) {
          if (cost_for_turn(c) > 0) better.push_back(i);
          if (combat_layer_cost(c) > 0) fallback.push_back(i);
        } else if (combat_layer_cost(c) > 0 && cost_for_turn(c) > 0 &&
                   !c.free_once) {
          better.push_back(i);
        }
      }
      const std::vector<int>& eligible =
          (!better.empty() || !madness) ? better : fallback;
      if (eligible.empty()) break;
      std::uniform_int_distribution<std::size_t> pick(0, eligible.size() - 1);
      Card& victim = state.current_hand[eligible[pick(state.card_rng)]];
      if (madness) {
        set_combat_cost(victim, 0);
      } else {
        set_turn_cost(victim, 0);
      }
      break;
    }
    case ActionKind::CapHandCost:
      // Enlightenment (decompiled EnlightenmentAction): two INDEPENDENT tests
      // per card. `costForTurn > 1` drops the turn layer to 1; upgraded, a
      // `cost > 1` also drops the combat layer to 1. So a card free this turn
      // (turn 0, combat 2) still has its combat cost capped by Enlightenment+.
      // X-cost cards are untouched — their layers are negative.
      for (Card& c : state.current_hand) {
        if (turn_layer_cost(c) > 1) set_turn_cost(c, 1);
        if (a.cost_cap_for_combat && combat_layer_cost(c) > 1) {
          // `cost = 1` alone: the turn layer keeps whatever it now holds, so a
          // card free this turn stays free this turn.
          const int turn = turn_layer_cost(c);
          set_combat_cost(c, 1);
          set_turn_cost(c, turn);
        }
      }
      break;
    case ActionKind::RemoveAllDebuffs:
      // Orange Pellets. StS's RemoveDebuffsAction removes every power whose
      // type is DEBUFF — and StrengthPower reports DEBUFF whenever its amount
      // is negative (StrengthPower.updateDescription). So a Strength reduction
      // from Disarm or Shockwave is cleared along with Weak and Vulnerable.
      //
      // Our Debuff enum is therefore NOT the whole set: negative Strength and
      // Dexterity live in `powers`. Clearing only the debuff map would leave a
      // -3 Strength in place, which the real relic removes.
      // Strength Down and Dexterity Down are DEBUFF-typed too
      // (power_is_debuff), so they go as well: the Flex Strength stays.
      state.character.debuffs.clear();
      for (auto it = state.character.powers.begin();
           it != state.character.powers.end();) {
        if (it->second < 0 || power_is_debuff(it->first)) {
          it = state.character.powers.erase(it);
        } else {
          ++it;
        }
      }
      break;
    case ActionKind::DrawOpeningHand:
      draw_opening_hand(state, q);
      break;
    case ActionKind::CombatStartPostDraw:
      // The two relic hooks that follow the opening hand. Queued so that a
      // pre-draw pause parks them too — resolve_choice resumes exactly here.
      fire_relic_hooks(state, Hook::CombatStart, q);
      fire_relic_hooks(state, Hook::TurnStartPostDraw, q);
      break;
    case ActionKind::PlaceOnBottomOfDraw: {
      // front() is the BOTTOM: draw_one pops the back. Cards placed in
      // selection order therefore come back in that order, which is what StS
      // describes — the card chosen first is drawn first.
      //
      // Forethought's discount is freeToPlayOnce, set only on a card whose
      // `cost` (the combat layer) is above 0, exactly as ForethoughtAction
      // guards it: a card that already costs 0 gains nothing and must not come
      // back marked as discounted.
      //
      // Entering the draw pile resets the turn layer (StS's Soul ->
      // clearPowers -> resetAttributes); free_once survives that, which is
      // why the card is still free when drawn.
      Card moved = a.as_card();
      if (combat_layer_cost(moved) > 0) moved.free_once = true;
      reset_turn_cost(moved);
      state.draw_pile.insert(state.draw_pile.begin(), moved);
      break;
    }
    case ActionKind::ArmBomb:
      // A fuse starts at its full length and the end-of-turn tick walks it
      // down, so a Bomb played this turn goes off at the end of the third —
      // counting this one, as StS does.
      if (a.card == CardId::TheBombPlus) {
        ++state.character.bombs_upgraded[kBombFuseTurns - 1];
      } else {
        ++state.character.bombs[kBombFuseTurns - 1];
      }
      break;
    case ActionKind::TickBombs: {
      Character& c = state.character;
      // Each Bomb in the expiring slot fires as its OWN all-enemy hit, which is
      // how StS resolves several at once — they are separate powers there. The
      // damage is read from the card database so the numbers live in one place.
      for (int i = 0; i < c.bombs[0]; ++i) {
        Action bang = make_action(ActionKind::DamageAllEnemies);
        bang.amount = CARD_DATABASE.at(CardId::TheBomb).bomb_damage;
        q.push_back(bang);
      }
      for (int i = 0; i < c.bombs_upgraded[0]; ++i) {
        Action bang = make_action(ActionKind::DamageAllEnemies);
        bang.amount = CARD_DATABASE.at(CardId::TheBombPlus).bomb_damage;
        q.push_back(bang);
      }
      for (int i = 0; i + 1 < kBombFuseTurns; ++i) {
        c.bombs[i] = c.bombs[i + 1];
        c.bombs_upgraded[i] = c.bombs_upgraded[i + 1];
      }
      c.bombs[kBombFuseTurns - 1] = 0;
      c.bombs_upgraded[kBombFuseTurns - 1] = 0;
      break;
    }
    case ActionKind::GainGold:
      // Hand of Greed, into the fight's gold, which the run lent and takes back
      // (thievery.md §3, Rob L1). Ectoplasm is checked here now: player.gainGold
      // refuses it in StS, and the run's write-back copies the number as it is.
      if (!state.has_relic(RelicId::Ectoplasm)) state.gold += a.amount;
      break;
    case ActionKind::StealGold: {
      // A thief's hit takes gold at its start, before the damage, so block does
      // not save it (DamageAction.stealGold). Skipped if the thief is dead, as
      // StS skips it for an attacker that isDying. It takes what the player
      // has, up to the amount, and the thief carries it (thievery.md §1).
      if (!valid_enemy_slot(state, a.actor) || state.enemies[a.actor].hp <= 0) {
        break;
      }
      const int taken = std::min(a.amount, state.gold);
      state.gold -= taken;
      state.enemies[a.actor].stolen_gold += taken;
      break;
    }
    case ActionKind::GenerateCards: {
      // Random in-combat generation: Infernal Blade, Jack of All Trades,
      // Transmutation and Magnetism all land here.
      //
      // The pool is a published, ordered list (card.h) of obtainable cards
      // minus the HEALING-tagged ones, NOT a scan of CARD_DATABASE — which is
      // what the old Infernal Blade did, and which since v2 would have rolled
      // colorless cards, upgraded ids and rung ladders as if they were Ironclad
      // Attacks. Rolls come from card_rng, the dedicated generation stream.
      const std::vector<CardId>& pool = generation_pool(a.gen_pool);
      if (pool.empty()) break;
      std::uniform_int_distribution<std::size_t> pick(0, pool.size() - 1);
      // Every card is picked before any is placed. Chrysalis and Metamorphosis
      // pick all of theirs in use() and queue one MakeTempCardInDrawPileAction
      // each, whose positions are rolled as those actions run, on the same
      // stream — so the draws are pick, pick, pick, then place, place, place.
      // The hand and the discard roll nothing on placing, so for them the two
      // orders agree.
      std::vector<Card> made_cards;
      made_cards.reserve(static_cast<std::size_t>(std::max(a.amount, 0)));
      for (int i = 0; i < a.amount; ++i) {
        // Each card is an INDEPENDENT roll — Jack of All Trades+ can hand you
        // the same card twice, and in StS it does.
        // makeCopy, then upgrade — StS's order, so an upgraded Blood for Blood
        // takes its upgrade rule from its already-reduced cost.
        Card made = make_combat_copy(state, pool[pick(state.card_rng)]);
        if (a.gen_upgraded) upgrade_card_in_place(made);
        if (a.gen_free_this_turn) {
          // Infernal Blade, Transmutation: setCostForTurn(0).
          set_turn_cost(made, 0);
        } else if (a.gen_free_this_combat) {
          // Chrysalis / Metamorphosis: `if (cost > 0) cost = costForTurn = 0`,
          // keeping the layer off cards that were already free.
          //
          // This is reachable, despite an earlier comment here claiming it
          // "matters for nothing today": the class Skill pool contains 0-cost
          // Skills, and whether one is picked depends on the platform's
          // std::uniform_int_distribution. Two tests asserted the layer
          // directly and so passed on macOS while failing on Linux CI. Assert
          // effective cost, not the field.
          if (combat_layer_cost(made) > 0) set_combat_cost(made, 0);
        }
        made_cards.push_back(made);
      }
      for (const Card& made : made_cards) {
        switch (a.gen_pile) {
          case GeneratedPile::Hand:
            add_card_to_hand(state, made,
                             /*corruption_zeroes_skill=*/true);  // C3
            break;
          case GeneratedPile::Discard:
            move_to_discard(state, made);
            break;
          case GeneratedPile::ShuffleDraw:
            add_to_random_spot(state, made);
            break;
        }
      }
      break;
    }
    case ActionKind::TakeTopCard: {
      // Havoc, Mayhem, Distilled Chaos — StS's PlayTopCardAction. The card
      // leaves the draw pile NOW and waits at the back of the card queue, in
      // no pile, until every action has run (card-queue.md). Reshuffle first if
      // the draw pile is empty ("it will shuffle your discard pile into your
      // draw pile and target the new top card").
      if (state.draw_pile.empty()) reshuffle_discard_into_draw(state, q);
      if (state.draw_pile.empty()) break;
      QueuedPlay p;
      p.instance = state.draw_pile.back();
      state.draw_pile.pop_back();
      p.target = a.target;      // rolled when this was queued (T3, T4)
      p.exhausts = a.amount == 1;  // Havoc's "and Exhaust it"
      // NewQueueCardAction reads energyOnUse as the card enters the queue: an
      // X-cost card plays at this X, spending nothing (card-queue.md §3.2).
      p.x = state.character.energy;
      state.card_queue.push_back(p);
      break;
    }
    case ActionKind::RedSkullCombatStart:
      // RedSkull.atBattleStart's action: if bloodied and not yet active, +3
      // Strength, added directly (player.addPower), and active.
      if (state.character.bloodied && !state.character.red_skull_active) {
        state.character.red_skull_active = true;
        apply_power(state,
                    PowerApplication{Power::Strength, kRedSkullStrength,
                                     Target::Character},
                    kNoSlot);
      }
      break;
    case ActionKind::ObtainPotion:
      // ObtainPotionAction: Sozu flashes and nothing is obtained; otherwise
      // AbstractPlayer.obtainPotion takes the first empty slot, or fails on a
      // full belt and the potion is lost.
      if (state.has_relic(RelicId::Sozu)) break;
      if (static_cast<int>(state.potions.size()) >= state.potion_slots) break;
      state.potions.push_back(static_cast<PotionId>(a.amount));
      break;
    case ActionKind::MayhemRoll: {
      // MayhemPower's wrapper: roll the target when this runs — after the
      // turn-start relics' actions, so Mercury Hourglass's kills are already
      // dead (Q2) — and queue the take at the BACK, behind the turn's draw and
      // the post-draw relics' actions.
      Action take = make_action(ActionKind::TakeTopCard);
      take.target = roll_card_target(state);
      q.push_back(take);
      break;
    }
    case ActionKind::MultiplyStrength: {
      // Limit Break. Multiplying keeps the sign, so a negative Strength
      // (Disarm, Siphon Soul) doubles into a worse debuff — faithful to StS.
      const int str = get_status(state.character.powers, Power::Strength);
      if (str != 0) {
        state.character.powers[Power::Strength] = str * a.amount;
      }
      break;
    }
    case ActionKind::Heal:
      // Reaper. Routed through an executor so "the player healed" has a single
      // write path and somewhere for a future listener to hang (ROB-91).
      heal_player(state, a.amount);
      break;
    case ActionKind::GainMaxHp:
      // Feed.
      gain_max_hp(state, a.amount);
      break;
    case ActionKind::AddCardToPile: {
      // A generated card is always fresh (no inherited instance state), except
      // Anger's self-copy, which carries the played copy's state.
      const Card made = a.as_card();
      switch (static_cast<GeneratedPile>(a.amount)) {
        case GeneratedPile::Discard:
          move_to_discard(state, made);
          break;
        case GeneratedPile::Hand:
          add_card_to_hand(state, made,
                           /*corruption_zeroes_skill=*/true);  // C3
          break;
        case GeneratedPile::ShuffleDraw:
          // Wild Strike's Wound, Reckless Charge's Dazed, Mark of Pain's
          // Wounds: MakeTempCardInDrawPileAction(randomSpot = true).
          add_to_random_spot(state, made);
          break;
      }
      break;
    }
    case ActionKind::EnemyEscape:
      // Escape (ROB-74): the enemy flees by setting its own hp to 0. It leaves
      // the fight — everything keys on hp>0, so it's no longer targetable or
      // acting and its slot frees. NOT a death: on-death hooks don't fire and
      // no death is recorded (a fleeing enemy doesn't split/spore).
      // check_enemy_terminal treats it as gone -> Won if it was the last one.
      // A thief that escapes keeps what it stole: its stolen_gold is simply never
      // moved to the reward. `escaped` marks how it left, for the all-escaped
      // reward rules at the fight's end (thievery.md §1).
      if (valid_enemy_slot(state, a.target)) {
        state.enemies[a.target].hp = 0;
        state.enemies[a.target].escaped = true;
      }
      break;
    case ActionKind::EnemySplit: {
      // Split (ROB-64): the enemy dies and spawns its children, each set to
      // the parent's CURRENT HP as both current and max — they aren't "real"
      // Mediums with rolled HP (verified faithful). Children are copied out
      // and the parent killed BEFORE placement: place_child may reallocate
      // state.enemies, and a dead parent's slot is a free slot a child can
      // reuse. As a flat executor step, no reference spans the reallocation.
      // on-death hooks are not fired (split is its own mechanic).
      if (!valid_enemy_slot(state, a.target)) break;
      const int inherited_hp = state.enemies[a.target].hp;
      std::vector<Enemy> children = state.enemies[a.target].split_children;
      state.enemies[a.target].hp = 0;  // parent dies
      for (Enemy child : children) {
        child.hp = inherited_hp;
        child.max_hp = inherited_hp;
        // A child that splits again, as the Slime Boss's Large slimes do,
        // splits at half its NEW max HP: StS's constructor sets the HP
        // (setHp) and damage() compares against maxHealth / 2. Its own
        // threshold was computed from the HP it rolled when it was built.
        for (TriggeredEffect& t : child.triggered_effects) {
          if (t.trigger == Trigger::HpAtOrBelow && t.move == MoveName::Split) {
            t.param = child.max_hp / 2;
          }
        }
        place_child(state, child);
      }
      break;
    }
    case ActionKind::CardPlayedHook: {
      // StS runs these hooks (onUseCard, onPlayCard) when the card is played,
      // before any of its damage lands, so what they queue is already waiting
      // when a kill's filter runs. This executor runs after the damage, so if
      // the card killed every enemy, what it queues is filtered here instead
      // (post-win-queue.md §9.2, R3). The counters it bumps directly are
      // direct calls in StS too, and stay.
      const bool after_win = every_enemy_dead(state);
      const int hooks_from = q.size();
      // Which types have been played this turn, for Art of War (no Attack) and
      // Orange Pellets (all three). Recorded here rather than at translation so
      // a card played from inside a resolution — Havoc, Mayhem, Double Tap —
      // counts exactly as a hand-played one does; they all reach this hook.
      ++state.character.cards_played_this_turn;
      switch (CARD_DATABASE.at(a.card).type) {
        case CardType::Attack: state.character.played_attack_this_turn = true; break;
        case CardType::Skill:  state.character.played_skill_this_turn = true; break;
        case CardType::Power:  state.character.played_power_this_turn = true; break;
        case CardType::Status:
        case CardType::Curse:
          break;  // neither relic counts them
      }
      // Panache counts cards played THIS TURN, firing on every fifth. The
      // countdown is mutated here, in an executor, rather than in the power
      // registry — that registry pushes actions and never touches state.
      if (get_status(state.character.powers, Power::Panache) > 0) {
        if (--state.character.panache_counter <= 0) {
          state.character.panache_counter = kPanacheCardsPerTrigger;
          Action bang = make_action(ActionKind::DamageAllEnemies);
          bang.amount = get_status(state.character.powers, Power::Panache);
          q.push_back(bang);
        }
      }
      // Player powers first (Rage: block when an Attack is played), then the
      // enemy side: playing a Skill fires every living enemy's OnPlayerSkill
      // effects (the Gremlin Nob's Enrage), independent of whether the card
      // dealt damage or killed anything (ROB-65). Fires mid-drain, after the
      // card's own effects — the pre-queue 5b position.
      fire_player_power_hooks(state, Hook::CardPlayed, q, a.card);

      // Next-attack modifiers are spent HERE, once per card, rather than per
      // hit. Both say "your next attack", and the wiki is explicit that a
      // multi-hit card gets the benefit on every hit — so a per-hit removal
      // would give a 3-hit card one boosted hit and two plain ones.
      //
      // This runs after the card's damage has already resolved (the hits are
      // queued ahead of this hook), so every hit read the power before it is
      // removed.
      if (CARD_DATABASE.at(a.card).type == CardType::Attack) {
        if (get_status(state.character.powers, Power::Vigor) > 0) {
          push_remove_player_power(q, Power::Vigor);
        }
        if (get_status(state.character.powers, Power::PenNibCharge) > 0) {
          push_remove_player_power(q, Power::PenNibCharge);
        }
      }

      // Relics next. They take the card's TYPE, not its id — the id is
      // resolved to a type here, once, rather than in each relic arm.
      fire_relic_card_played(state, CARD_DATABASE.at(a.card).type, q);
      if (CARD_DATABASE.at(a.card).type == CardType::Skill) {
        for (std::size_t i = 0; i < state.enemies.size(); ++i) {
          if (state.enemies[i].hp > 0) {
            fire_enemy_hooks(state, static_cast<int>(i), Hook::CardPlayed, q);
          }
        }
      }
      // Sharp Hide (SharpHidePower.onUseCard): once per Attack card played,
      // thorns damage to the player, after the card's own actions.
      //
      // A Guardian this card has just killed still deals it. StS queues the
      // damage in UseCardAction's constructor, which runs when the card is
      // played, before any of the card's damage lands, and its monster loop
      // has no alive check. The kill does not remove it (DAMAGE-type actions
      // survive clearPostCombatActions), and THORNS damage lands whatever
      // its source's state. So no hp check here: at 3 HP, a Strike that
      // kills the Guardian loses the fight (post-win-queue.md §4 D1).
      if (CARD_DATABASE.at(a.card).type == CardType::Attack) {
        for (std::size_t i = 0; i < state.enemies.size(); ++i) {
          const int hide = get_status(state.enemies[i].powers, Power::SharpHide);
          if (hide <= 0) continue;
          Action thorns{ActionKind::DealFixedDamage};
          thorns.actor = static_cast<int>(i);
          thorns.target = kPlayerSlot;
          thorns.amount = hide;
          q.push_back(thorns);
        }
      }
      // Every listener above queues with push_back, so what they queued is
      // exactly the tail from hooks_from on. Sharp Hide's damage is kept.
      if (after_win) q.retain(kept_after_win, hooks_from);
      break;
    }
    case ActionKind::RequestChoice: {
      const ChoiceKind requested = static_cast<ChoiceKind>(a.amount);
      if (requested == ChoiceKind::DiscoverCard ||
          requested == ChoiceKind::DiscoverColorlessCard) {
        // Discovery's options are ROLLED, not taken from a pile, so it cannot
        // go through build_choice (which reads piles and takes a const state).
        //
        // Three DISTINCT cards, drawn WITHOUT REPLACEMENT. StS re-rolls until
        // it has three different ids, which has the same distribution but a
        // variable number of draws — and a variable draw count shifts every
        // later roll in the stream. A fixed three draws keeps replay stable
        // (Rob, 2026-09-19); the offer itself is identical.
        //
        // The pool, skippability, copies and cost-0 are the opener's settings
        // (potion-effects.md §5.2): Discovery rolls the whole class pool and is
        // mandatory, the Attack/Skill/Power Potions roll one type and may be
        // skipped, Toolbox and the Colorless Potion roll the colorless pool.
        std::vector<CardId> candidates = generation_pool(a.choice.pool);
        PendingChoice pc;
        pc.kind = requested;
        pc.source_card = a.card;
        pc.apply(a.choice);
        const int wanted =
            std::min<int>(3, static_cast<int>(candidates.size()));
        for (int i = 0; i < wanted; ++i) {
          std::uniform_int_distribution<std::size_t> pick(
              0, candidates.size() - 1);
          const std::size_t idx = pick(state.card_rng);
          // makeCopy: a Blood for Blood offered here is already reduced.
          pc.options[pc.num_options++] = make_combat_copy(state, candidates[idx]);
          candidates.erase(candidates.begin() + static_cast<long>(idx));
        }
        if (pc.num_options == 0) break;
        state.pending_choice = pc;
        break;
      }
      // Build the candidate list. If nothing qualifies, the choice is simply
      // skipped — StS plays the card, the choice just has no legal target
      // (e.g. Exhume with an empty exhaust pile). No pause, drain continues.
      PendingChoice pc = build_choice(state, requested, a.card);
      pc.apply(a.choice);  // the opener's settings (potion-effects.md S1)
      if (pc.num_options == 0) break;
      // Multi-select (Purity, Forethought+, Elixir, Gambler's Brew, Liquid
      // Memories under Sacred Bark): it stays open for several picks, and may
      // finish here without pausing if the agent has no say in it.
      if (pc.is_multi()) {
        open_multi_select(state, pc, q);
        break;
      }
      if (pc.num_options == 1 && !pc.is_optional) {
        // Exactly one legal option: StS applies it without prompting ("if
        // there is only one card in your discard pile, it will automatically
        // be placed on top of your draw pile"). No pause — a choice with one
        // answer has no decision content, and pausing would cost the agent a
        // step whose mask has a single legal action.
        Action apply;
        apply.kind = ActionKind::ApplyChoice;
        apply.carry(pc.options[0]);
        apply.amount = a.amount;
        apply.choice = a.choice;
        q.push_front(apply);
        break;
      }
      state.pending_choice = pc;
      // The drain loop sees the active choice and suspends the remainder.
      break;
    }
    case ActionKind::ApplyChoice: {
      const ChoiceKind kind = static_cast<ChoiceKind>(a.amount);
      // The chosen INSTANCE: matching on the id alone would grab an arbitrary
      // copy, which is wrong once two Rampages differ.
      const Card chosen = a.as_card();
      switch (kind) {
        case ChoiceKind::UpgradeCardInHand:
          // Armaments: upgrade one matching copy in hand, in place (Searing
          // Blow bumps its counter rather than swapping id).
          for (Card& c : state.current_hand) {
            if (c.same_as(chosen)) {
              upgrade_card_in_place(c);
              break;
            }
          }
          break;
        case ChoiceKind::HandToTopOfDraw:
          // Warcry: hand -> top of draw. `back()` is the top (draw_one pops
          // it). Entering the draw pile resets the turn cost layer (StS's
          // Soul -> clearPowers), as entering the discard does.
          if (take_from_pile(state.current_hand, chosen)) {
            Card moved = chosen;
            reset_turn_cost(moved);
            state.draw_pile.push_back(moved);
          }
          break;
        case ChoiceKind::DiscardToTopOfDraw:
          // Headbutt: discard -> top of draw.
          if (take_from_pile(state.discard_pile, chosen)) {
            state.draw_pile.push_back(chosen);
          }
          break;
        case ChoiceKind::ExhaustToHand:
          // Exhume: exhaust -> hand. The exhaust pile only grows otherwise
          // (Rob's invariant), and this is the one sanctioned removal.
          if (take_from_pile(state.exhaust_pile, chosen)) {
            add_card_to_hand(state, chosen,
                             /*corruption_zeroes_skill=*/true);  // C4
          }
          break;
        case ChoiceKind::CopyAttackOrPowerInHand:
          // Dual Wield: ADD copies; the original stays in hand. The + adds 2.
          // Copies inherit the instance state (a copied +10 Rampage is +10).
          for (int i = 0; i < a.choice.copies; ++i) {
            add_card_to_hand(state, chosen,
                             /*corruption_zeroes_skill=*/true);  // C3
          }
          break;
        case ChoiceKind::ExhaustCardInHand:
          // Burning Pact / True Grit+: exhaust the chosen card. Queued as an
          // action so Feel No Pain, Dark Embrace and Sentinel all see it.
          if (take_from_pile(state.current_hand, chosen)) {
            Action ex = make_action(ActionKind::ExhaustCard);
            ex.carry(chosen);
            q.push_front(ex);
          }
          break;
        case ChoiceKind::DrawPileSkillToHand:
        case ChoiceKind::DrawPileAttackToHand:
          // Secret Technique / Secret Weapon: draw pile -> hand. A hand at the
          // limit sends the card to the discard instead, which is what
          // add_card_to_hand already does for every other arrival.
          if (take_from_pile(state.draw_pile, chosen)) {
            add_card_to_hand(state, chosen);
          }
          break;
        case ChoiceKind::HandToBottomOfDraw:
          // Forethought: hand -> the BOTTOM of the draw pile. Queued rather
          // than moved here, so the single pick and Forethought+'s multi-select
          // take the same path.
          if (take_from_pile(state.current_hand, chosen)) {
            Action place = make_action(ActionKind::PlaceOnBottomOfDraw);
            place.carry(chosen);
            q.push_back(place);
          }
          break;
        case ChoiceKind::DiscoverCard:
        case ChoiceKind::DiscoverColorlessCard:
          // A generated card: it comes from no pile, so nothing is removed.
          // Each copy costs 0 this turn when the opener says so — Discovery and
          // the Discovery potions do (DiscoveryAction's setCostForTurn(0)),
          // Toolbox does not. Copies go to hand one at a time while it has
          // room and to the discard after, which is DiscoveryAction's table
          // for 2 copies (potion-effects.md §5.2).
          for (int i = 0; i < a.choice.copies; ++i) {
            Card made = chosen;
            if (a.choice.arrives_free) set_turn_cost(made, 0);
            add_card_to_hand(state, made,
                             /*corruption_zeroes_skill=*/true);  // C3
          }
          break;
        case ChoiceKind::DiscardForDraw:
          // Gambler's Brew and Gambling Chip are always multi-selects, which
          // finish through push_multi_select_finish. A single pick means the
          // same thing: discard it, then draw one, ahead of everything else.
          if (take_from_pile(state.current_hand, chosen)) {
            Action draw = make_action(ActionKind::DrawCards);
            draw.amount = 1;
            q.push_front(draw);
            Action discard = make_action(ActionKind::DiscardCard);
            discard.carry(chosen);
            q.push_front(discard);
          }
          break;
        case ChoiceKind::DiscardToHand:
          // Liquid Memories: the card leaves the discard pile only if the hand
          // has room. BetterDiscardPileToHandAction otherwise leaves it where
          // it is, so it is not moved at all — not moved and put back.
          if (static_cast<int>(state.current_hand.size()) < HAND_SIZE_LIMIT &&
              take_from_pile(state.discard_pile, chosen)) {
            Card moved = chosen;
            if (a.choice.arrives_free) set_turn_cost(moved, 0);
            state.current_hand.push_back(moved);
          }
          break;
        case ChoiceKind::None:
          break;
      }
      break;
    }
    case ActionKind::ShuffleDiscardIntoDraw:
      // Deep Breath. Shuffles with the combat RNG, so the resulting draw order
      // is reproducible from the seed like every other shuffle.
      reshuffle_discard_into_draw(state, q);
      break;
    case ActionKind::DiscardHand: {
      // End of the player's turn, after the end-of-turn powers (StS's
      // DiscardAtEndOfTurnAction, queued behind atEndOfTurn): unplayed Ethereal
      // cards exhaust (ROB-65 Dazed), the rest discard. Routed through the
      // executors so an ethereal exhaust is seen by Feel No Pain / Dark
      // Embrace.
      //
      // Burn and the end-of-turn curses are already gone: they played from the
      // card queue before this (curse-effects.md §3.1), which is how they leave
      // even under Runic Pyramid. A Burn that arrived after they were queued —
      // drawn by Runic Cube off another Burn's damage — is an ordinary card
      // here, as it is in StS.
      //
      // Runic Pyramid keeps the hand, but ethereal cards still exhaust:
      // exhausting is a different fate from discarding, and the relic only
      // stops the discard.
      const bool discards = hand_discards_at_turn_end(state);
      std::vector<Card> kept;
      for (const Card& c : state.current_hand) {
        const CardData& cd = CARD_DATABASE.at(c.card_id);
        if (!discards && !cd.ethereal) {
          kept.push_back(c);
          continue;
        }
        Action move = make_action(cd.ethereal ? ActionKind::ExhaustCard
                                              : ActionKind::DiscardCard);
        // carry(), not the id alone: a card discounted for the COMBAT has to
        // still be discounted when it is drawn again next turn.
        move.carry(c);
        q.push_back(move);
      }
      state.current_hand = std::move(kept);
      break;
    }
    case ActionKind::CheckDeath:
      // Deferred death processing (ROB-62): on-death hooks fire after the
      // card's damage fully resolves. Then, if the kills left exactly one
      // living enemy, fire its BecameLastEnemy effects (ROB-77) — checked once
      // per resolution, not per death, so it can't double-fire.
      for (int i = 0; i < ctx.died_count; ++i) {
        fire_enemy_hooks(state, ctx.died_slots[i], Hook::EnemyDeath, q);
      }
      // A thief that dies gives back what it stole, as one STOLEN_GOLD reward
      // (Looter.die → addStolenGoldToRewards; thievery.md §3). Moved now, while
      // the slot still holds it; zeroed so a second pass cannot pay twice.
      for (int i = 0; i < ctx.died_count; ++i) {
        Enemy& dead = state.enemies[ctx.died_slots[i]];
        state.stolen_gold_reward += dead.stolen_gold;
        dead.stolen_gold = 0;
      }
      // Relics answer the same deaths — but NOT the killing blow that ends the
      // fight. Gremlin Horn's energy and card would have nowhere to go, and the
      // decompiled relic guards on !areMonstersBasicallyDead(), i.e. "some
      // monster is still neither dying nor escaping". Checked once here rather
      // than per relic, since the condition is about the fight, not the relic.
      if (ctx.died_count > 0 && count_living(state) > 0) {
        for (int i = 0; i < ctx.died_count; ++i) {
          fire_relic_hooks(state, Hook::EnemyDeath, q);
        }
      }
      if (ctx.died_count > 0 && count_living(state) == 1) {
        for (std::size_t i = 0; i < state.enemies.size(); ++i) {
          if (state.enemies[i].hp > 0) {
            fire_enemy_hooks(state, static_cast<int>(i), Hook::BecameLastEnemy,
                             q);
          }
        }
      }
      break;
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// Mid-card choices (Stage 4c)
// ---------------------------------------------------------------------------

namespace {

// Does this card qualify as an option for `kind`?
bool card_qualifies(ChoiceKind kind, CardId id) {
  const CardData& d = CARD_DATABASE.at(id);
  switch (kind) {
    case ChoiceKind::UpgradeCardInHand:
      return is_upgradable(id);  // already-upgraded and Status cards excluded
    case ChoiceKind::CopyAttackOrPowerInHand:
      return d.type == CardType::Attack || d.type == CardType::Power;
    case ChoiceKind::DrawPileSkillToHand:
      return d.type == CardType::Skill;
    case ChoiceKind::DrawPileAttackToHand:
      return d.type == CardType::Attack;
    case ChoiceKind::HandToTopOfDraw:
    case ChoiceKind::DiscardToTopOfDraw:
    case ChoiceKind::ExhaustToHand:
    case ChoiceKind::ExhaustCardInHand:
    case ChoiceKind::HandToBottomOfDraw:
    case ChoiceKind::DiscardForDraw:
    case ChoiceKind::DiscardToHand:
      return true;  // any card in the source pile
    case ChoiceKind::DiscoverCard:
    case ChoiceKind::DiscoverColorlessCard:
      // Never reaches here: these options are ROLLED, so the RequestChoice
      // executor builds them and build_choice is not called. Listed rather
      // than defaulted so a new kind still has to be considered.
      return false;
    case ChoiceKind::None:
      return false;
  }
  return false;
}

// Which pile does this choice draw its options from? (An External choice has
// none — its options are rolled — and is never built from a pile.)
const std::vector<Card>& source_pile(const CombatState& state,
                                     ChoiceKind kind) {
  switch (choice_pile(kind)) {
    case ChoicePile::Discard:
      return state.discard_pile;
    case ChoicePile::Exhaust:
      return state.exhaust_pile;
    case ChoicePile::Draw:
      // Options are deduplicated by identity, so this reveals WHAT is in the
      // pile but never its ORDER — the parity rule v2-spec.md §5.10 calls out,
      // and the same reason StS shows an unordered grid.
      return state.draw_pile;
    case ChoicePile::Hand:
    case ChoicePile::External:
      break;
  }
  return state.current_hand;
}

}  // namespace

ChoicePile choice_pile(ChoiceKind kind) {
  switch (kind) {
    case ChoiceKind::UpgradeCardInHand:
    case ChoiceKind::HandToTopOfDraw:
    case ChoiceKind::CopyAttackOrPowerInHand:
    case ChoiceKind::ExhaustCardInHand:
    case ChoiceKind::HandToBottomOfDraw:
    case ChoiceKind::DiscardForDraw:
      return ChoicePile::Hand;
    case ChoiceKind::DrawPileSkillToHand:
    case ChoiceKind::DrawPileAttackToHand:
      return ChoicePile::Draw;
    case ChoiceKind::DiscardToTopOfDraw:
    case ChoiceKind::DiscardToHand:
      return ChoicePile::Discard;
    case ChoiceKind::ExhaustToHand:
      return ChoicePile::Exhaust;
    case ChoiceKind::DiscoverCard:
    case ChoiceKind::DiscoverColorlessCard:
      return ChoicePile::External;  // generated, not taken from a pile
    case ChoiceKind::None:
      break;
  }
  return ChoicePile::Hand;
}

namespace {

// build_choice, holding `num_held` cards of the pile out of the offer — one
// copy per entry. A staged pick from any pile but the hand is still IN the pile
// (potion-effects.md §3.3), and must not be offered again.
PendingChoice build_choice_holding(const CombatState& state, ChoiceKind kind,
                                   CardId source_card, const Card* held,
                                   int num_held) {
  PendingChoice pc;
  pc.kind = kind;
  pc.source_card = source_card;
  if (kind == ChoiceKind::None) return pc;

  std::array<bool, kMaxMultiSelectPicks> held_used{};
  auto is_held = [&](const Card& c) {
    for (int j = 0; j < num_held; ++j) {
      if (!held_used[j] && held[j].same_as(c)) {
        held_used[j] = true;
        return true;
      }
    }
    return false;
  };

  // One option per (CardId, cost column) — one per CardSelect action (v2-spec.md
  // §6.5). Copies sharing a pair differ only in what the action cannot name (a
  // discount's layer, a bonus above the rung cap), so they collapse, and the
  // representative is the copy the action should take: taken_before, the least
  // durable discount first. It is a real copy from the pile, so ApplyChoice's
  // take_from_pile finds and removes exactly it.
  for (const Card& c : source_pile(state, kind)) {
    if (!card_qualifies(kind, c.card_id)) continue;
    if (is_held(c)) continue;
    const int column = cost_column(state, c);
    int existing = -1;
    for (int i = 0; i < pc.num_options; ++i) {
      if (pc.options[i].card_id == c.card_id &&
          cost_column(state, pc.options[i]) == column) {
        existing = i;
        break;
      }
    }
    if (existing >= 0) {
      if (taken_before(c, pc.options[existing])) pc.options[existing] = c;
      continue;
    }
    assert(pc.num_options < kNumOptionSlots);
    pc.options[pc.num_options++] = c;
  }
  // Canonical ordering: ascending CardId, then ascending cost column. The pairs
  // are unique, so the order is total and the same on every platform. Slot i of
  // the choice observation is option i.
  std::sort(pc.options.begin(), pc.options.begin() + pc.num_options,
            [&state](const Card& a, const Card& b) {
              if (a.card_id != b.card_id) return a.card_id < b.card_id;
              return cost_column(state, a) < cost_column(state, b);
            });
  return pc;
}

// Stage one multi-select pick. A hand pick leaves the hand now —
// HandCardSelectScreen lifts it out — and a pick from any other pile stays put
// until the finish (potion-effects.md §3.3). False, with nothing changed, if a
// hand pick is not in the hand.
bool stage_pick(CombatState& state, PendingChoice& pc, const Card& chosen) {
  if (choice_pile(pc.kind) == ChoicePile::Hand &&
      !take_from_pile(state.current_hand, chosen)) {
    return false;
  }
  pc.staged[pc.picks_made++] = chosen;
  return true;
}

// Rebuild an open multi-select's offer from what its pile holds now, keeping
// its settings and staged picks. Staged hand picks have already left the hand;
// any other pile's are held out of the offer.
void rebuild_offer(const CombatState& state, PendingChoice& pc) {
  const bool in_pile = choice_pile(pc.kind) != ChoicePile::Hand;
  PendingChoice rebuilt =
      build_choice_holding(state, pc.kind, pc.source_card, pc.staged.data(),
                           in_pile ? pc.picks_made : 0);
  rebuilt.picks_made = pc.picks_made;
  rebuilt.staged = pc.staged;
  rebuilt.apply(pc.settings());
  pc = rebuilt;
}

// Settle a multi-select whose offer was just built: while the agent has no say
// in it — one option, and Decline not yet legal — stage that option and
// rebuild. A single pick applies a lone mandatory option without pausing, for
// the same reason: a step with one legal action holds no decision (§5.7).
// True while the choice stays open for the agent; false once it is finished,
// with the pick limit reached or nothing left to offer.
bool settle_multi_select(CombatState& state) {
  PendingChoice& pc = state.pending_choice;
  while (pc.picks_made < pc.max_picks && pc.num_options > 0) {
    if (pc.is_optional || pc.num_options != 1) return true;
    const bool staged = stage_pick(state, pc, pc.options[0]);
    assert(staged && "an option of a hand choice must be in the hand");
    (void)staged;
    rebuild_offer(state, pc);
  }
  return false;
}

// Queue a finished multi-select's effects at the FRONT of `q`, in pick order,
// ahead of the rest of whatever opened it. Every staged card resolves together
// (colorless-effects.md D1): resolving per pick would let a Dark Embrace draw
// land between two of Purity's exhausts, so the agent could see — and pick — a
// card it had not drawn when the choice opened.
void push_multi_select_finish(const PendingChoice& done, ActionQueue& q) {
  // Gambler's Brew / Gambling Chip: GamblingChipAction queues the draw with
  // addToTop and then discards synchronously, so the draw resolves right
  // after the discards and ahead of everything else. Nothing picked, no draw.
  if (done.kind == ChoiceKind::DiscardForDraw && done.picks_made > 0) {
    Action draw = make_action(ActionKind::DrawCards);
    draw.amount = done.picks_made;
    q.push_front(draw);
  }
  // Walk backwards because each push_front puts its action ahead of the last,
  // so the first card picked ends up first in the queue. Forethought+ depends
  // on that: the card chosen first sits nearest the top of the draw pile and is
  // drawn first. Liquid Memories does too: with one slot left in the hand, the
  // first pick is the one that gets it.
  for (int i = done.picks_made - 1; i >= 0; --i) {
    Action a;
    switch (done.kind) {
      case ChoiceKind::ExhaustCardInHand:
        a = make_action(ActionKind::ExhaustCard);
        break;
      case ChoiceKind::HandToBottomOfDraw:
        a = make_action(ActionKind::PlaceOnBottomOfDraw);
        break;
      case ChoiceKind::DiscardForDraw:
        a = make_action(ActionKind::DiscardCard);
        break;
      case ChoiceKind::DiscardToHand:
        // Still in the discard pile. ApplyChoice moves it only if the hand
        // has room, judged card by card as the hand fills.
        a = make_action(ActionKind::ApplyChoice);
        a.amount = static_cast<int>(done.kind);
        a.choice = done.settings();
        break;
      default:
        continue;  // no other kind is a multi-select
    }
    a.carry(done.staged[i]);
    q.push_front(a);
  }
}

// Open a multi-select from the RequestChoice executor, mid-drain. A choice the
// agent has no say in finishes here, onto the live queue, without pausing.
void open_multi_select(CombatState& state, const PendingChoice& built,
                       ActionQueue& q) {
  state.pending_choice = built;
  PendingChoice& pc = state.pending_choice;
  // BetterDiscardPileToHandAction's shortcut: a pile holding no more cards
  // than the choice must take is taken whole, in pile order, with no screen.
  // Only a minimum above 1 reaches it — Liquid Memories under Sacred Bark —
  // since every other multi-select's minimum is 0.
  std::vector<Card> qualifying;
  for (const Card& c : source_pile(state, pc.kind)) {
    if (card_qualifies(pc.kind, c.card_id)) qualifying.push_back(c);
  }
  if (static_cast<int>(qualifying.size()) <= pc.min_picks) {
    for (const Card& c : qualifying) stage_pick(state, pc, c);
  } else if (settle_multi_select(state)) {
    return;  // open: the drain suspends on it
  }
  const PendingChoice done = pc;
  pc = PendingChoice{};
  push_multi_select_finish(done, q);
}

// Finish a multi-select the agent ended, by Decline or by its last pick, and
// resume the suspended drain.
bool finish_multi_select(CombatState& state) {
  const PendingChoice done = state.pending_choice;
  // Clear the pause BEFORE resuming, for the same reason the single-pick path
  // does: the resumed drain may request another choice.
  state.pending_choice = PendingChoice{};
  ActionQueue q = state.suspended_queue;
  state.suspended_queue = ActionQueue{};
  push_multi_select_finish(done, q);
  ResolutionContext ctx;
  drain(state, q, ctx);
  play_queued_cards(state);  // as for a single pick, in resolve_choice
  return true;
}

}  // namespace

PendingChoice build_choice(const CombatState& state, ChoiceKind kind,
                           CardId source_card) {
  return build_choice_holding(state, kind, source_card, nullptr, 0);
}

bool resolve_choice(CombatState& state, int option_index) {
  PendingChoice& pc = state.pending_choice;
  if (!pc.active()) return false;

  // Validate before mutating, so a bad index can't corrupt a paused state.
  const bool declining = option_index == kDeclineChoice;
  if (declining) {
    if (!pc.is_optional) return false;
  } else if (option_index < 0 || option_index >= pc.num_options) {
    return false;
  }

  // Multi-select: a pick STAGES a card and the choice stays open. Decline means
  // "done" once the minimum is met, and reaching the limit — or running out of
  // options — finishes it. The offer is rebuilt after every pick, which is
  // what keeps a second copy of the same card selectable: three Strikes can be
  // picked one at a time.
  if (pc.is_multi()) {
    if (!declining) {
      if (!stage_pick(state, pc, pc.options[option_index])) return false;
      rebuild_offer(state, pc);
      if (settle_multi_select(state)) return true;  // still open
    }
    return finish_multi_select(state);
  }

  const ChoiceKind kind = pc.kind;
  const ChoiceSettings settings = pc.settings();
  const Card chosen =
      declining ? Card{CardId::Strike} : pc.options[option_index];

  // Clear the pause BEFORE resuming: the resumed drain may itself request
  // another choice (v2's nested rest site), which needs a clean slot.
  pc = PendingChoice{};

  ActionQueue q = state.suspended_queue;
  state.suspended_queue = ActionQueue{};

  if (!declining) {
    Action a;
    a.kind = ActionKind::ApplyChoice;
    a.carry(chosen);
    a.amount = static_cast<int>(kind);
    a.choice = settings;
    q.push_front(a);  // the choice applies before the card's remaining actions
  }

  ResolutionContext ctx;
  drain(state, q, ctx);
  // The resumed resolution may have been a queued card's; the rest of the
  // queue plays now (card-queue.md). apply_action would do it too — this is
  // for callers that answer a choice directly.
  play_queued_cards(state);
  return true;
}

void drain(CombatState& state, ActionQueue& q, ResolutionContext& ctx) {
  while (!q.empty()) {
    Action a = q.pop_front();
    execute(state, a, q, ctx);
    // What the action staged resolves next (StS's addToTop): each to the
    // front, in staging order, so the last one staged runs first, as
    // successive addToTop calls do (relic-effects.md §6.29).
    for (int i = 0; i < state.staged_top_count; ++i) {
      q.push_front(state.staged_top[i]);
    }
    state.staged_top_count = 0;
    // The post-win filter (post-win-queue.md §9.2, R1). StS's damage actions
    // end with `if (areMonstersBasicallyDead()) clearPostCombatActions()`, so
    // every one that finishes while all monsters are dying filters again, and
    // what its hit queued with addToTop (the staged actions above) is filtered
    // with the rest. An action queued after a filter survives until the next.
    if (clears_after_win(a.kind) && every_enemy_dead(state)) {
      q.retain(kept_after_win);
    }
    if (state.outcome != Outcome::InProgress) {
      // Terminal short-circuit. A fight that ended mid-resolution discards any
      // pending choice: death takes precedence, and answering a choice on a
      // finished fight is meaningless. Cards waiting to be played go with it.
      state.pending_choice = PendingChoice{};
      state.suspended_queue = ActionQueue{};
      state.card_queue.clear();
      return;
    }
    if (state.pending_choice.active()) {
      // A RequestChoice executor armed a pause. Park the not-yet-executed
      // remainder; resolve_choice() resumes exactly here (Stage 4c).
      state.suspended_queue = q;
      return;
    }
  }
}

}  // namespace minispire
