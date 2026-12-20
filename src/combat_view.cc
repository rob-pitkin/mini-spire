#include "combat_view.h"

#include <algorithm>
#include <stdexcept>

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
