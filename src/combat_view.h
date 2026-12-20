#pragma once

// What a fight shows a human, read from a CombatState (run-tui.md §4.3, Rob
// Q2). Free functions, so CombatEnv and RunEnv (whose fight is run.combat)
// share one implementation, and the TUI's fight screen is handed either env.
// Not called per training step; allocation is acceptable.

#include <unordered_map>
#include <vector>

#include "card.h"
#include "combat_state.h"
#include "relic.h"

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
