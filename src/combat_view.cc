#include "combat_view.h"

#include <algorithm>
#include <stdexcept>

#include "action.h"  // compute_attack_damage, player_vulnerable_multiplier
#include "enemy.h"
#include "query.h"
#include "turn_loop.h"

namespace minispire {

StatePiles state_piles(const CombatState& state) {
  StatePiles out;
  out.hand.reserve(state.current_hand.size());
  out.discard.reserve(state.discard_pile.size());
  out.exhaust.reserve(state.exhaust_pile.size());
  out.hand_costs.reserve(state.current_hand.size());
  out.discard_costs.reserve(state.discard_pile.size());
  out.exhaust_costs.reserve(state.exhaust_pile.size());
  for (const Card& c : state.current_hand) {
    out.hand.push_back(c.card_id);
    out.hand_costs.push_back(instance_effective_cost(state, c));
  }
  for (const Card& c : state.discard_pile) {
    out.discard.push_back(c.card_id);
    out.discard_costs.push_back(instance_effective_cost(state, c));
  }
  for (const Card& c : state.exhaust_pile) {
    out.exhaust.push_back(c.card_id);
    out.exhaust_costs.push_back(instance_effective_cost(state, c));
  }
  // Draw pile: tally per CardId. Order is not exposed (see StatePiles doc), so
  // each type's costs are sorted rather than left in pile order.
  for (const Card& c : state.draw_pile) {
    ++out.draw[c.card_id];
    out.draw_costs[c.card_id].push_back(instance_effective_cost(state, c));
  }
  for (auto& [id, costs] : out.draw_costs)
    std::sort(costs.begin(), costs.end());
  return out;
}

ChoiceView choice_view(const CombatState& state) {
  ChoiceView out;
  const PendingChoice& pc = state.pending_choice;
  out.active = pc.active();
  if (!out.active) return out;
  out.kind = pc.kind;
  out.source_card = pc.source_card;
  out.is_optional = pc.is_optional;
  out.copies = pc.copies;
  out.arrives_free = pc.arrives_free;
  out.picks_left = pc.max_picks - pc.picks_made;
  out.pool = pc.pool;
  out.staged.reserve(pc.picks_made);
  for (int i = 0; i < pc.picks_made; ++i)
    out.staged.push_back(pc.staged[i].card_id);
  for (int i = 0; i < state.card_queue.size(); ++i) {
    const QueuedPlay& p = state.card_queue.at(i);
    if (!p.end_of_turn) out.queued.push_back(p.instance.card_id);
  }
  out.options.reserve(pc.num_options);
  out.option_damage.reserve(pc.num_options);
  out.option_costs.reserve(pc.num_options);
  for (int i = 0; i < pc.num_options; ++i) {
    out.options.push_back(pc.options[i].card_id);
    out.option_damage.push_back(instance_card_damage(state, pc.options[i]));
    out.option_costs.push_back(instance_effective_cost(state, pc.options[i]));
  }
  return out;
}

std::vector<int> enemy_max_hps(const CombatState& state) {
  std::vector<int> out;
  out.reserve(state.enemies.size());
  for (const Enemy& e : state.enemies) out.push_back(e.max_hp);
  return out;
}

std::vector<EnemyKind> enemy_kinds(const CombatState& state) {
  std::vector<EnemyKind> out;
  out.reserve(state.enemies.size());
  for (const Enemy& e : state.enemies) out.push_back(e.kind);
  return out;
}

int play_action(const CombatState& state, int hand_index, int target) {
  if (hand_index < 0 ||
      hand_index >= static_cast<int>(state.current_hand.size())) {
    throw std::out_of_range("play_action: no card at that hand position");
  }
  if (target < 0 || target >= kMaxEnemies) {
    throw std::out_of_range("play_action: target is not an enemy slot");
  }
  const Card& c = state.current_hand[static_cast<std::size_t>(hand_index)];
  return encode_action(ActionBlock::Combat, static_cast<int>(c.card_id), target,
                       cost_column(state, c));
}

int choice_action(const CombatState& state, int option_index) {
  const PendingChoice& pc = state.pending_choice;
  if (!pc.active() || option_index < 0 || option_index >= pc.num_options) {
    throw std::out_of_range("choice_action: no such option");
  }
  const Card& c = pc.options[option_index];
  return encode_action(ActionBlock::CardSelect, static_cast<int>(c.card_id), 0,
                       cost_column(state, c));
}

IntentView enemy_intent(const CombatState& state, const Enemy& e) {
  IntentView intent;
  // last_move is primed at combat start and each enemy turn, but guard
  // defensively (a freshly-spawned split child may not be primed yet).
  if (e.hp <= 0 || !e.last_move.has_value()) return intent;
  const auto move_it = e.moves.find(*e.last_move);
  if (move_it == e.moves.end()) return intent;
  const Move& m = move_it->second;
  intent.attacking = m.damage > 0;
  if (intent.attacking) {
    // Displayed attack damage: enemy Strength/Weak and player Vulnerable
    // factored in.
    intent.damage = compute_attack_damage(
        m.damage, e.powers, e.debuffs, state.character.debuffs,
        /*strength_mult=*/1, player_vulnerable_multiplier(state));
    intent.hits = m.hits;
  }
  intent.blocking = m.block > 0;
  // Buff and debuff are SEPARATE intents (ROB-96). One flag used to mean
  // "applies something", conflating an enemy strengthening itself with an
  // enemy weakening the player — StS draws those as different icons, and
  // they are exactly the moves that tell a Red Louse (Grow, +3 Strength)
  // apart from a Green Louse (Spit Web, 2 Weak).
  for (const PowerApplication& p : m.applies_powers) {
    // A power on the actor strengthens it; one on the player is a debuff in
    // StS terms (Lagavulin's Siphon Soul is -1 Str / -1 Dex).
    if (p.target == Target::Enemy) {
      intent.buffing = true;
    } else {
      intent.debuffing = true;
    }
  }
  for (const DebuffApplication& d : m.applies_debuffs) {
    if (d.target == Target::Character) intent.debuffing = true;
  }
  // A move that shuffles a status card in reads as a debuff intent, per the
  // same ruling: the player is told the Slimed is coming.
  if (!m.adds_to_discard.empty()) intent.debuffing = true;
  // Inferno's Burn+ come from its BurnIncreaseAction, not a card list, and
  // StS shows it as an attack-debuff intent.
  if (m.upgrades_burns) intent.debuffing = true;
  intent.escaping = m.escapes;
  intent.splitting = m.splits;
  return intent;
}

namespace {

template <typename Effect, std::size_t N, typename Stack>
std::vector<Stack> stacks_of(const std::unordered_map<Effect, int>& held,
                             const std::array<Effect, N>& order) {
  std::vector<Stack> out;
  for (Effect e : order) {
    const auto it = held.find(e);
    if (it != held.end() && it->second != 0)
      out.push_back(Stack{e, it->second});
  }
  return out;
}

}  // namespace

std::vector<PotionSlotView> belt_view(const std::vector<PotionId>& potions,
                                      const uint8_t* mask) {
  auto legal = [mask](int action) { return mask[action] ? action : -1; };
  std::vector<PotionSlotView> out;
  for (PotionId id : potions) {
    PotionSlotView slot;
    slot.id = id;
    const int p = static_cast<int>(id);
    slot.discard_action = legal(encode_action(ActionBlock::PotionDiscard, p));
    for (int target = 0; target < kMaxEnemies; ++target) {
      slot.drink_actions[target] =
          legal(encode_action(ActionBlock::PotionUse, p, target));
    }
    out.push_back(slot);
  }
  return out;
}

FightView fight_view(const CombatState& state) {
  FightView v;
  const Character& c = state.character;
  v.character.hp = c.hp;
  v.character.max_hp = c.max_hp;
  v.character.block = c.current_block;
  v.character.energy = c.energy;
  v.character.energy_per_turn = c.energy_per_turn;
  v.character.debuffs =
      stacks_of<Debuff, kNumDebuffs, DebuffStack>(c.debuffs, kObsDebuffOrder);
  v.character.powers = stacks_of<Power, kNumPlayerPowers, PowerStack>(
      c.powers, kObsPlayerPowerOrder);
  for (int slot = 0; slot < static_cast<int>(state.enemies.size()); ++slot) {
    const Enemy& e = state.enemies[slot];
    EnemyView ev;
    ev.slot = slot;
    ev.kind = e.kind;
    ev.max_hp = e.max_hp;
    // A dead enemy's block is all zeros in the observation; the view says so.
    ev.alive = e.hp > 0;
    if (ev.alive) {
      ev.hp = e.hp;
      ev.block = e.current_block;
      ev.debuffs = stacks_of<Debuff, kNumDebuffs, DebuffStack>(e.debuffs,
                                                               kObsDebuffOrder);
      ev.powers = stacks_of<Power, kNumEnemyPowers, PowerStack>(
          e.powers, kObsEnemyPowerOrder);
      ev.intent = enemy_intent(state, e);
    }
    v.enemies.push_back(ev);
  }
  v.turn = state.turn_number;
  return v;
}

RelicIconContext combat_relic_icon_context(const CombatState& state) {
  RelicIconContext context;
  context.in_combat = true;
  context.turn_number = state.turn_number;
  context.fought_in_this_room = true;
  // Du-Vu Doll counts the master deck's curses. In a fight every master-deck
  // card is in one of these piles, and an Act 1 fight creates no curse.
  for (const std::vector<Card>* pile :
       {&state.current_hand, &state.draw_pile, &state.discard_pile,
        &state.exhaust_pile}) {
    for (const Card& card : *pile) {
      if (CARD_DATABASE.at(card.card_id).type == CardType::Curse) {
        ++context.curses_in_deck;
      }
    }
  }
  return context;
}

}  // namespace minispire
