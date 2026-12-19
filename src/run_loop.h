#pragma once

// The run's action space: the v2 layout (turn_loop.h) over a whole run
// (docs/design/run-env.md §2).
//
// In a fight these delegate to combat's own valid_actions and apply_action on
// run.combat, at the same indices. Out of one, the screen on top of the run
// decides what is legal: a deck choice covers everything, a reward screen
// covers its room, and otherwise the room's own menu is live, with the potion
// belt beside the last two (run-env.md §2.2).
//
// run_legal_actions is the one place legality is decided out of combat.
// run_valid_actions marks its list and run_apply_action refuses anything not
// on it, so the mask and the dispatch cannot disagree.

#include <vector>

#include "card.h"
#include "run_state.h"

namespace minispire {

// The legal action indices, ascending. Empty once the run is over.
std::vector<int> run_legal_actions(const RunState& run);

// Validity mask over the full action space, written into
// out[0, kTotalActions): 1 legal, 0 illegal, every byte set (mask-buffer.md,
// #15). RunEnv's step path.
void write_run_valid_actions(const RunState& run, uint8_t* out);
// The same mask as a vector<bool>, for callers off the step path. A wrapper
// over write_run_valid_actions.
std::vector<bool> run_valid_actions(const RunState& run);

// Applies `action` if it is legal: true if it was applied, false (and nothing
// changed) otherwise. A combat action that ends the fight also ends it for the
// run (end_combat), which loses the run or opens the reward screen.
bool run_apply_action(RunState& run, int action);

// A master-deck, reward or shop card's cost column: its printed cost, with
// X-cost and unplayable cards at column 0, as cost_column (query.h) has them.
// Outside a fight no card carries a cost layer, so the printed cost is the
// number on the card.
int printed_cost_column(CardId id);

}  // namespace minispire
