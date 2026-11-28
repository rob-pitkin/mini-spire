// The treasure room's open-or-leave decision (docs/design/treasure-room.md,
// task #55). With Cursed Key held, a chest waits closed; otherwise the room
// opens it and exits as it always did.
//
// No test here depends on which chest or relic a seed produces. Each one builds
// its state, replays the floor's stream on the same platform, or asserts what
// holds for every draw.

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <vector>

#include "relic.h"
#include "run_rng.h"
#include "run_state.h"

namespace minispire {
namespace {

// A run on the map at `floor`, holding `relics`: the state a treasure room is
// entered from. Built rather than walked, because which rooms a seed's map
// holds is not what these tests are about.
RunState before_a_chest(std::vector<RelicId> relics, uint64_t seed = 1,
                        int floor = 9) {
  RunState run = RunState::start(seed);
  run.neow_blessings.clear();
  run.phase = Phase::Map;
  run.floor = floor;
  for (RelicId r : relics) run.obtain_relic(r);
  return run;
}

std::vector<RelicId> relic_ids(const RunState& run) {
  std::vector<RelicId> out;
  for (const HeldRelic& r : run.relics) out.push_back(r.id);
  return out;
}

std::vector<CardId> deck_ids(const RunState& run) {
  std::vector<CardId> out;
  for (const Card& c : run.master_deck) out.push_back(c.card_id);
  return out;
}

// After the room is opened it exits, unless a Bottled relic from the chest
// opened a deck choice, which holds the exit (leave_room). True for every draw.
void expect_the_room_exited(const RunState& run) {
  if (run.has_pending_deck_choice()) {
    EXPECT_TRUE(run.leave_room_after_deck_choice);
  } else {
    EXPECT_EQ(run.phase, Phase::Map);
  }
}

TEST(TreasureRoom, CursedKeyHoldsTheChestClosed) {
  RunState run = before_a_chest({RelicId::CursedKey});
  const std::vector<CardId> deck = deck_ids(run);
  const std::vector<RelicId> relics = relic_ids(run);
  const int gold = run.gold;

  run.enter_room(RoomType::Treasure);

  EXPECT_EQ(run.phase, Phase::Treasure);
  EXPECT_TRUE(run.closed_chest.has_value());
  EXPECT_TRUE(run.available_paths().empty()) << "the map is open";
  // Nothing opened: no curse, no gold, no relic.
  EXPECT_EQ(deck_ids(run), deck);
  EXPECT_EQ(relic_ids(run), relics);
  EXPECT_EQ(run.gold, gold);
}

// The size shown is the first draw of the floor's Relic stream, the draw
// open_chest makes. Replayed here with the same library, so both sides agree on
// any platform.
TEST(TreasureRoom, TheClosedChestShowsTheSizeTheFloorsStreamRolls) {
  for (int floor = 1; floor < kMapHeight; ++floor) {
    RunState run = before_a_chest({RelicId::CursedKey}, /*seed=*/7, floor);
    run.enter_room(RoomType::Treasure);
    ASSERT_TRUE(run.closed_chest.has_value());

    std::mt19937 replay = make_stream(run.run_seed, RngStream::Relic,
                                      static_cast<uint32_t>(floor));
    const ChestSize expected =
        chest_size_for_roll(std::uniform_int_distribution<int>(0, 99)(replay));
    EXPECT_EQ(*run.closed_chest, expected) << "floor " << floor;
    EXPECT_EQ(run.floor_chest_size(), expected) << "floor " << floor;
  }
}

// What opens is the chest that was shown. A small chest never pays a rare and
// a large one never a common (§4.0.1), and gold, when paid, is in the shown
// size's range, which no other size's range overlaps (#70). Holds for every
// seed.
TEST(TreasureRoom, TheChestThatOpensIsTheOneShown) {
  for (uint64_t seed = 1; seed <= 40; ++seed) {
    RunState run = before_a_chest({RelicId::CursedKey}, seed);
    run.enter_room(RoomType::Treasure);
    ASSERT_TRUE(run.closed_chest.has_value());
    const ChestSize shown = *run.closed_chest;
    const std::size_t held = run.relics.size();
    const int gold = run.gold;

    ASSERT_TRUE(run.open_treasure_chest());

    const int paid = run.gold - gold;
    if (paid > 0) {
      EXPECT_GE(paid, chest_gold_amount(shown, 0.0f)) << "seed " << seed;
      EXPECT_LE(paid, chest_gold_amount(shown, 1.0f)) << "seed " << seed;
    }
    ASSERT_GT(run.relics.size(), held) << "seed " << seed;
    const RelicTier tier = relic_tier(run.relics[held].id);
    if (shown == ChestSize::Small) {
      EXPECT_NE(tier, RelicTier::Rare) << "seed " << seed;
    }
    if (shown == ChestSize::Large) {
      EXPECT_NE(tier, RelicTier::Common) << "seed " << seed;
    }
  }
}

TEST(TreasureRoom, LeavingItClosedTakesNothing) {
  RunState run = before_a_chest({RelicId::CursedKey, RelicId::Matryoshka,
                                 RelicId::NlothsHungryFace});
  const std::vector<CardId> deck = deck_ids(run);
  const std::vector<RelicId> relics = relic_ids(run);
  const auto pools = run.relic_pools;
  const int gold = run.gold;
  const int matryoshka = run.held_relic(RelicId::Matryoshka)->counter;
  const int face = run.held_relic(RelicId::NlothsHungryFace)->counter;

  run.enter_room(RoomType::Treasure);
  ASSERT_TRUE(run.leave_chest_closed());

  EXPECT_EQ(run.phase, Phase::Map);
  EXPECT_FALSE(run.closed_chest.has_value());
  EXPECT_EQ(deck_ids(run), deck) << "a curse with the chest left closed";
  EXPECT_EQ(relic_ids(run), relics);
  EXPECT_EQ(run.relic_pools, pools) << "a relic left the pools";
  EXPECT_EQ(run.gold, gold);
  EXPECT_EQ(run.held_relic(RelicId::Matryoshka)->counter, matryoshka);
  EXPECT_EQ(run.held_relic(RelicId::NlothsHungryFace)->counter, face);
}

// Opening does exactly what open_chest does, run on a copy, and then the room
// exits.
TEST(TreasureRoom, OpeningIsOpenChestAndThenTheExit) {
  RunState run = before_a_chest({RelicId::CursedKey});
  run.enter_room(RoomType::Treasure);
  RunState replay = run;
  replay.open_chest();

  ASSERT_TRUE(run.open_treasure_chest());

  EXPECT_FALSE(run.closed_chest.has_value());
  EXPECT_EQ(deck_ids(run), deck_ids(replay));
  EXPECT_EQ(relic_ids(run), relic_ids(replay));
  EXPECT_EQ(run.relic_pools, replay.relic_pools);
  EXPECT_EQ(run.gold, replay.gold);
  expect_the_room_exited(run);
}

// Without Cursed Key nothing changes: the chest opens on arrival, exactly as
// open_chest then leave_room, and nothing waits.
TEST(TreasureRoom, WithoutCursedKeyTheRoomIsStillAPassThrough) {
  RunState run = before_a_chest({});
  RunState replay = run;
  replay.open_chest();

  run.enter_room(RoomType::Treasure);

  EXPECT_FALSE(run.closed_chest.has_value());
  EXPECT_EQ(deck_ids(run), deck_ids(replay));
  EXPECT_EQ(relic_ids(run), relic_ids(replay));
  EXPECT_EQ(run.gold, replay.gold);
  expect_the_room_exited(run);
}

// A `?` that turns into a chest is the same room. Tiny Chest, one room short,
// forces the Treasure result, so no roll decides the room here.
TEST(TreasureRoom, AQuestionRoomThatBecomesAChestWaitsToo) {
  RunState run = before_a_chest({RelicId::CursedKey, RelicId::TinyChest});
  run.held_relic(RelicId::TinyChest)->counter = kTinyChestRooms - 1;

  const RoomType room = run.resolve_unknown_room();
  ASSERT_EQ(room, RoomType::Treasure);
  run.enter_room(room, /*unknown_node=*/true);

  EXPECT_EQ(run.phase, Phase::Treasure);
  EXPECT_TRUE(run.closed_chest.has_value());
}

TEST(TreasureRoom, NeitherAnswerOutsideAClosedChest) {
  // On the map.
  RunState map = before_a_chest({RelicId::CursedKey});
  EXPECT_FALSE(map.open_treasure_chest());
  EXPECT_FALSE(map.leave_chest_closed());
  EXPECT_EQ(map.phase, Phase::Map);

  // At Neow.
  RunState neow = RunState::start(1);
  EXPECT_FALSE(neow.open_treasure_chest());
  EXPECT_FALSE(neow.leave_chest_closed());
  EXPECT_EQ(neow.phase, Phase::Neow);
  EXPECT_EQ(neow.neow_blessings.size(), static_cast<std::size_t>(kNumNeowSlots));

  // In the treasure phase with no chest closed: where a Bottled relic from an
  // opened chest leaves the run while its deck choice is open.
  RunState opened = before_a_chest({RelicId::CursedKey});
  opened.phase = Phase::Treasure;
  const std::vector<CardId> deck = deck_ids(opened);
  EXPECT_FALSE(opened.open_treasure_chest());
  EXPECT_FALSE(opened.leave_chest_closed());
  EXPECT_EQ(opened.phase, Phase::Treasure);
  EXPECT_EQ(deck_ids(opened), deck);

  // A second answer.
  RunState left = before_a_chest({RelicId::CursedKey});
  left.enter_room(RoomType::Treasure);
  ASSERT_TRUE(left.leave_chest_closed());
  EXPECT_FALSE(left.leave_chest_closed());
  EXPECT_FALSE(left.open_treasure_chest());
  EXPECT_EQ(deck_ids(left), deck_ids(before_a_chest({RelicId::CursedKey})))
      << "the chest opened after it was left";
}

// While a deck choice is open every other run action refuses (run_state.h).
TEST(TreasureRoom, NeitherAnswerWhileADeckChoiceIsOpen) {
  RunState run = before_a_chest({RelicId::CursedKey});
  run.enter_room(RoomType::Treasure);
  PendingDeckChoice choice{};
  choice.purpose = DeckChoicePurpose::Remove;
  run.pending_deck_choices.push_back(choice);

  EXPECT_FALSE(run.open_treasure_chest());
  EXPECT_FALSE(run.leave_chest_closed());
  EXPECT_TRUE(run.closed_chest.has_value());
}

}  // namespace
}  // namespace minispire
