#pragma once

#include <cstdint>
#include <random>
#include <vector>

#include "enemy.h"

namespace minispire {

// Act 1 encounter pools (ROB-66). StS draws normal fights from a Weak pool (the
// first ~3 combats) then a Strong pool; elites are a separate pool. The future
// map (M8) picks the pool per node. Weights are Ascension-0 wiki values.
enum class EncounterPool {
  Weak,
  Strong,
  Elite,
};

// Sample one encounter from `pool`: a weighted pick of an encounter, whose
// generator then resolves its own internal randomness (e.g. a Louse's red/green
// coin flip, the gremlin-gang draw) using `rng`. Returns the enemy vector for a
// fresh fight (each enemy primed with its turn-1 intent).
//
// DEFERRED (ROB-66 / M4-M5): the StS "no immediate repeat" rule (an encounter
// won't recur consecutively) is a sequential-RUN concern needing cross-fight
// history. Single-fight now -> plain weighted sampling per reset.
std::vector<Enemy> sample_encounter(EncounterPool pool, std::mt19937& rng);

// The fights an event starts, by MonsterHelper's names (events.md §4.6): Dead
// Adventurer's three elites, its Lagavulin awake ("Lagavulin Event"), and
// Hypnotizing Colored Mushrooms' "The Mushroom Lair". Named rather than
// sampled: the event has already chosen.
enum class EventEncounter : uint8_t {
  ThreeSentries,
  GremlinNob,
  LagavulinAwake,
  MushroomLair,
};

std::vector<Enemy> make_event_encounter(EventEncounter encounter,
                                        std::mt19937& rng);

// The Act 1 bosses (docs/design/bosses.md), in v2-spec §5.2 block 16's order.
// The run picks one at its start (Rob B1).
enum class BossId : uint8_t { SlimeBoss, Hexaghost, TheGuardian };
inline constexpr int kNumBosses = 3;

// Whether the boss's fight exists yet. The bosses are built one per step
// (bosses.md §6, Rob B5); a run whose boss is not built still ends on leaving
// floor 15, as every run did before (bosses.md §8).
bool boss_is_built(BossId boss);

// The boss fight's enemies. Only a built boss may be asked for.
std::vector<Enemy> make_boss_encounter(BossId boss, std::mt19937& rng);

}  // namespace minispire
