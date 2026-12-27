#pragma once

// What a fight shows a human, read from a CombatState (run-tui.md §4.3, Rob
// Q2). Free functions, so CombatEnv and RunEnv (whose fight is run.combat)
// share one implementation, and the TUI's fight screen is handed either env.
// Not called per training step; allocation is acceptable.

#include <array>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

#include "card.h"
#include "combat_state.h"
#include "potion.h"
#include "relic.h"
#include "status_effect.h"

namespace minispire {

// Pile contents, returned by state_piles(). Used by the
// Python TUI (ROB-47) to render the pile-view. Not called per training step;
// allocation overhead is acceptable.
//
// Hand / discard / exhaust are ordered lists because the player sees them
// in order in real STS (hand left-to-right, discard top-most = most recently
// played, exhaust similarly).
//
// Draw is a **count map** because real STS shows the draw pile as a shuffled
// peek — the player can see *what* is in the draw pile but never the order.
// Exposing the engine's ordered draw_pile vector would leak the secret
// shuffle order to any consumer.
//
// The `*_costs` lists run parallel to hand / discard / exhaust: what THAT copy
// costs to play (instance_effective_cost). Copies of one CardId can differ —
// Snecko-rolled, Madness'd, made free this turn — and the player reads each
// card's own number, so a per-type cost would show the cheapest on all of them.
//
// `draw_costs` does the same for the draw pile without giving up its order:
// each CardId maps to its copies' costs sorted ascending. StS's draw-pile
// screen shows every copy with its own cost, sorted by type and name rather
// than by draw order (decompiled DrawPileViewScreen.open).
struct StatePiles {
  std::vector<CardId> hand;
  std::unordered_map<CardId, int> draw;
  std::vector<CardId> discard;
  std::vector<CardId> exhaust;
  std::vector<int> hand_costs;
  std::vector<int> discard_costs;
  std::vector<int> exhaust_costs;
  std::unordered_map<CardId, std::vector<int>> draw_costs;
};

// Pending-choice accessor for the TUI (Stage 4c). The obs already encodes this
// for the agent; the TUI wants it as named values rather than float offsets.
// `options[i]` is answered with encode_action(ActionBlock::CardSelect,
// options[i]) — entity-indexed (v2-spec.md §6.2), not a positional slot.
struct ChoiceView {
  bool active = false;
  ChoiceKind kind = ChoiceKind::None;
  // None when no card opened the menu: a relic did (Toolbox), or the view is
  // inactive. Mirrors PendingChoice::source_card, which this copies.
  CardId source_card = CardId::None;
  bool is_optional = false;
  int copies = 1;
  // The rest of what the menu tells a human (potion-effects.md §3.3): whether
  // the chosen card costs 0 this turn, how many more picks may be made, the
  // cards staged so far, and the pool a Discover menu rolled from — the TUI
  // names the card type from it ("Choose a Power card").
  bool arrives_free = false;
  int picks_left = 0;
  std::vector<CardId> staged;
  // The cards waiting in the card queue behind this menu, front first, except
  // end-of-turn autoplays, which are still in the hand (queued-cards.md §8).
  std::vector<CardId> queued;
  GenerationPool pool = GenerationPool::None;
  std::vector<CardId> options;
  // Per-option effective damage, parallel to `options`. Lets the TUI show two
  // Rampages apart ("Rampage (8)" vs "Rampage (13)"); 0 for non-attacks.
  std::vector<int> option_damage;
  // Per-option cost, parallel to `options`: what THAT copy costs to play — an
  // Exhume target, an Armaments pick — rather than the cheapest copy in hand.
  std::vector<int> option_costs;
};

// Per-entity status block = [debuffs then powers] (ROB-78). Each order array
// must list every real value of its enum (excluding the None sentinel) and
// match its count (static_asserts below).
inline constexpr std::array<Debuff, kNumDebuffs> kObsDebuffOrder = {
    Debuff::Vulnerable, Debuff::Weak,    Debuff::Frail,     Debuff::Entangle,
    Debuff::NoDraw,     Debuff::NoBlock, Debuff::Confusion,
};
static_assert(kObsDebuffOrder.size() == kNumDebuffs,
              "kObsDebuffOrder must list every debuff");
// Per-entity power orders (Stage 4a): the player block lists EVERY power, the
// enemy block only the enemy-relevant prefix — player powers would be 15
// always-zero floats in each of the 5 enemy slots. Both arrays must match the
// Power enum's declaration order (static_asserts below).
inline constexpr std::array<Power, kNumEnemyPowers> kObsEnemyPowerOrder = {
    Power::Strength,    Power::Dexterity, Power::Ritual,
    Power::Metallicize, Power::Enrage,    Power::Artifact,
    Power::Shackled,    Power::ModeShift, Power::SharpHide,
};
static_assert(kObsEnemyPowerOrder.size() == kNumEnemyPowers,
              "kObsEnemyPowerOrder must list every enemy power");
inline constexpr std::array<Power, kNumPlayerPowers> kObsPlayerPowerOrder = {
    Power::Strength,     Power::Dexterity,     Power::Ritual,
    Power::Metallicize,  Power::Enrage,        Power::Artifact,
    Power::Shackled,     Power::ModeShift,     Power::SharpHide,
    Power::DemonForm,    Power::Combust,       Power::FeelNoPain,
    Power::DarkEmbrace,  Power::Evolve,        Power::FireBreathing,
    Power::Rupture,      Power::Juggernaut,    Power::Rage,
    Power::FlameBarrier, Power::Brutality,     Power::Berserk,
    Power::Corruption,   Power::Barricade,     Power::DoubleTap,
    Power::Vigor,        Power::Thorns,        Power::PlatedArmor,
    Power::Intangible,   Power::Buffer,        Power::PenNibCharge,
    Power::Magnetism,    Power::Panache,       Power::SadisticNature,
    Power::Mayhem,       Power::StrengthDown,  Power::NextTurnBlock,
    Power::Regen,        Power::DexterityDown, Power::Duplication,
};
static_assert(kObsPlayerPowerOrder.size() == kNumPlayerPowers,
              "kObsPlayerPowerOrder must list every power");
// The enemy order must be a prefix of the player order (the Power enum's
// layout contract) so a stack means the same thing in both blocks.
static_assert(kObsEnemyPowerOrder[kNumEnemyPowers - 1] ==
                  kObsPlayerPowerOrder[kNumEnemyPowers - 1],
              "enemy power order must prefix the player power order");

// An enemy's intent as StS draws it, and as the observation carries it
// (combat_env.cc writes these fields). Zero for a dead enemy or one with no
// move primed yet.
struct IntentView {
  bool attacking = false;
  // The damage drawn per hit: the enemy's Strength and Weak and the player's
  // Vulnerable applied.
  int damage = 0;
  int hits = 0;  // "5x4": 0 when not attacking
  bool blocking = false;
  // Buff and debuff are separate icons (ROB-96): Red Louse's Grow strengthens
  // itself, Green Louse's Spit Web weakens the player.
  bool buffing = false;
  bool debuffing = false;
  bool escaping = false;
  bool splitting = false;
};
IntentView enemy_intent(const CombatState& state, const Enemy& enemy);

struct DebuffStack {
  Debuff id = Debuff::None;
  int stacks = 0;
};
struct PowerStack {
  Power id = Power::None;
  int stacks = 0;
};

// The fight board, for the TUI (run-tui.md Q4): what the observation's player
// and enemy blocks hold, by name. Statuses with no stacks are left out, in the
// observation's order; an enemy lists only the enemy powers, as its block does.
struct CharacterView {
  int hp = 0;
  int max_hp = 0;
  int block = 0;
  int energy = 0;
  int energy_per_turn = 0;
  std::vector<DebuffStack> debuffs;
  std::vector<PowerStack> powers;
};
struct EnemyView {
  int slot = 0;
  EnemyKind kind = EnemyKind::JawWorm;
  bool alive = false;
  int hp = 0;
  int max_hp = 0;
  int block = 0;
  std::vector<DebuffStack> debuffs;
  std::vector<PowerStack> powers;
  IntentView intent;
};
struct FightView {
  CharacterView character;
  std::vector<EnemyView> enemies;  // every slot the fight has, dead included
  int turn = 0;
};
FightView fight_view(const CombatState& state);

// No action at any enemy slot.
inline constexpr std::array<int, kMaxEnemies> kNoTargetActions = [] {
  std::array<int, kMaxEnemies> a{};
  for (int& x : a) x = -1;
  return a;
}();

struct RelicSlotView {
  RelicId id = RelicId::BurningBlood;
  // relic_icon's value: the number drawn on it, -1 greyed out, 0 nothing.
  int icon = 0;
  // A bottle's card, which its tooltip names (BottledFlame's description);
  // empty for every other relic, and in a fight outside a run, which has no
  // master deck.
  std::optional<CardId> bottled;
};

// One potion on the belt, in slot order (run-tui.md Q8).
struct PotionSlotView {
  PotionId id = PotionId::BloodPotion;
  int discard_action = -1;
  // Drinking it at each enemy slot, -1 where it cannot be drunk. Out of a
  // fight, and for a potion that targets no enemy, only slot 0 is ever set.
  // Defaults to -1, not 0: 0 is a real action index.
  std::array<int, kMaxEnemies> drink_actions = kNoTargetActions;
};

// The belt's buttons, each action set where `mask` (kTotalActions bytes, the
// env's own) says it is legal: discard, and drink at each target.
std::vector<PotionSlotView> belt_view(const std::vector<PotionId>& potions,
                                      const uint8_t* mask);

StatePiles state_piles(const CombatState& state);
ChoiceView choice_view(const CombatState& state);
std::vector<int> enemy_max_hps(const CombatState& state);
std::vector<EnemyKind> enemy_kinds(const CombatState& state);

// The action that plays the copy at `hand_index` at enemy slot `target`, or
// answers option `option_index` of the open choice: the encoder builds it, so
// no caller adds an offset. Out-of-range indices throw std::out_of_range,
// which pybind11 turns into an IndexError: these are called from Python, where
// an assert compiled out of a release build would let a bad index through.
int play_action(const CombatState& state, int hand_index, int target);
int choice_action(const CombatState& state, int option_index);

// What the relic icons show in a fight (relic_icon's context): the turn, and
// Du-Vu Doll's curses, counted across the fight's piles.
RelicIconContext combat_relic_icon_context(const CombatState& state);

}  // namespace minispire
