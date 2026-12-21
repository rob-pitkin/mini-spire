// Neow's blessings (docs/design/neow.md). None of these depends on which
// bonus, card, relic or potion a draw produced: each tests a pure function,
// builds the blessing it needs, replays a roll on a copy, or asserts an
// invariant over seeds.

#include <gtest/gtest.h>

#include <algorithm>
#include <set>
#include <vector>

#include "run_state.h"

namespace minispire {
namespace {

bool in(const std::vector<CardId>& pool, CardId id) {
  return std::find(pool.begin(), pool.end(), id) != pool.end();
}

bool in(const std::vector<NeowBonus>& options, NeowBonus bonus) {
  return std::find(options.begin(), options.end(), bonus) != options.end();
}

int count_of(const RunState& run, CardId id) {
  return static_cast<int>(std::count_if(
      run.master_deck.begin(), run.master_deck.end(),
      [id](const Card& card) { return card.card_id == id; }));
}

// A run at Neow whose slot for `blessing` offers exactly it.
RunState at_neow_with(NeowBlessing blessing, uint64_t seed = 1) {
  RunState run = RunState::start(seed);
  run.neow_blessings[neow_slot(blessing.bonus)] = blessing;
  return run;
}

// ----------------------------------------------------------- the pure half

TEST(NeowBlessings, EachSlotOffersItsOwnList) {
  EXPECT_EQ(neow_bonus_options(0).size(), 6u);
  EXPECT_EQ(neow_bonus_options(1).size(), 5u);
  EXPECT_EQ(neow_bonus_options(2, NeowDrawback::TakeDamage).size(), 7u);
  EXPECT_EQ(neow_bonus_options(3).size(), 1u);
  EXPECT_EQ(neow_bonus_options(3)[0], NeowBonus::BossRelic);
}

// The 19 bonuses split across the four slots with none in two, which is what
// lets one action per bonus name its slot (neow.md N2).
TEST(NeowBlessings, EveryBonusBelongsToExactlyOneSlot) {
  std::set<int> seen;
  for (int slot = 0; slot < kNumNeowSlots; ++slot) {
    for (NeowBonus b : neow_bonus_options(slot, NeowDrawback::TakeDamage)) {
      EXPECT_TRUE(seen.insert(static_cast<int>(b)).second);
      EXPECT_EQ(neow_slot(b), slot);
    }
  }
  EXPECT_EQ(static_cast<int>(seen.size()), kNumNeowBonuses);
}

// Each drawback rules out one bonus; taking damage rules out none.
TEST(NeowBlessings, SlotTwosDrawbackRulesOutOneBonus) {
  const std::vector<NeowBonus> curse = neow_bonus_options(2, NeowDrawback::Curse);
  const std::vector<NeowBonus> no_gold =
      neow_bonus_options(2, NeowDrawback::LoseAllGold);
  const std::vector<NeowBonus> hp_loss =
      neow_bonus_options(2, NeowDrawback::LoseMaxHp);
  EXPECT_EQ(curse.size(), 6u);
  EXPECT_FALSE(in(curse, NeowBonus::RemoveTwo));
  EXPECT_EQ(no_gold.size(), 6u);
  EXPECT_FALSE(in(no_gold, NeowBonus::TwoFiftyGold));
  EXPECT_EQ(hp_loss.size(), 6u);
  EXPECT_FALSE(in(hp_loss, NeowBonus::LargeMaxHp));
}

// (int)(maxHealth * 0.1f) and currentHealth / 10 * 3 (neow.md N1).
TEST(NeowBlessings, TheHpAmountsFollowTheGamesFormulas) {
  EXPECT_EQ(neow_hp_bonus(80), 8);
  EXPECT_EQ(neow_hp_bonus(70), 7) << "the wiki's Silent +6 is not the code's";
  EXPECT_EQ(neow_hp_bonus(75), 7);
  EXPECT_EQ(neow_hp_bonus(79), 7);
  EXPECT_EQ(neow_damage(80), 24);
  EXPECT_EQ(neow_damage(75), 21);
  EXPECT_EQ(neow_damage(9), 0);
}

// Over seeds: each slot's bonus from its list, only slot 2 with a drawback,
// and slot 2's bonus never the one its drawback rules out.
TEST(NeowBlessings, RolledBlessingsComeFromTheirLists) {
  for (uint64_t seed = 0; seed < 200; ++seed) {
    std::mt19937 rng(static_cast<uint32_t>(seed));
    const std::array<NeowBlessing, kNumNeowSlots> b = roll_neow_blessings(rng);
    for (int slot = 0; slot < kNumNeowSlots; ++slot) {
      EXPECT_EQ(neow_slot(b[slot].bonus), slot) << "seed " << seed;
      EXPECT_TRUE(in(neow_bonus_options(slot, b[slot].drawback), b[slot].bonus))
          << "seed " << seed << ", slot " << slot;
      EXPECT_EQ(b[slot].drawback == NeowDrawback::None, slot != 2)
          << "seed " << seed << ", slot " << slot;
    }
  }
}

// run-tui.md Q15: a bonus or drawback with no row would draw as a blank
// button, and only a played run that happened to roll it would show it.
TEST(NeowBlessings, EveryBonusAndDrawbackHasItsButtonText) {
  for (int i = 0; i < kNumNeowBonuses; ++i) {
    EXPECT_STRNE(neow_bonus_description(static_cast<NeowBonus>(i)), "")
        << "bonus " << i;
  }
  for (int i = 1; i <= kNumNeowDrawbacks; ++i) {
    EXPECT_STRNE(neow_drawback_description(static_cast<NeowDrawback>(i)), "")
        << "drawback " << i;
  }
  EXPECT_STREQ(neow_drawback_description(NeowDrawback::None), "");
}

TEST(NeowBlessings, TheBlessingActionsAreTheirOwnBlock) {
  for (int i = 0; i < kNumNeowBonuses; ++i) {
    const DecodedAction d = decode_action(kNeowBlessingBlock + i);
    EXPECT_EQ(d.block, ActionBlock::NeowBlessing);
    EXPECT_EQ(d.entity, i);
  }
}

// ------------------------------------------------------------- the screen

// start() opens on the four, rolled on the Neow stream.
TEST(Neow, ARunOpensOnFourBlessings) {
  for (uint64_t seed = 0; seed < 20; ++seed) {
    const RunState run = RunState::start(seed);
    EXPECT_EQ(run.phase, Phase::Neow);
    EXPECT_EQ(run.floor, 0);
    std::mt19937 rng = make_stream(seed, RngStream::Neow);
    const std::array<NeowBlessing, kNumNeowSlots> expected =
        roll_neow_blessings(rng);
    ASSERT_EQ(run.neow_blessings.size(), 4u);
    for (int slot = 0; slot < kNumNeowSlots; ++slot) {
      EXPECT_EQ(run.neow_blessings[slot].bonus, expected[slot].bonus);
      EXPECT_EQ(run.neow_blessings[slot].drawback, expected[slot].drawback);
    }
  }
}

// No way past Neow but a blessing: the map is shut and a move does nothing.
TEST(Neow, TheMapIsShutUntilABlessingIsTaken) {
  RunState run = RunState::start(1);
  EXPECT_TRUE(run.available_paths().empty());
  run.phase = Phase::Map;
  const int column = run.available_paths()[0];
  run.phase = Phase::Neow;
  run.choose_path(column);
  EXPECT_EQ(run.floor, 0);
  EXPECT_EQ(run.phase, Phase::Neow);
}

TEST(Neow, ABonusNotOnOfferIsRefused) {
  RunState run = at_neow_with({NeowBonus::HundredGold});
  run.neow_blessings[0] = {NeowBonus::RemoveCard};
  EXPECT_FALSE(run.choose_neow_blessing(NeowBonus::ThreeCards));
  EXPECT_EQ(run.phase, Phase::Neow);
  EXPECT_EQ(run.neow_blessings.size(), 4u);
}

TEST(Neow, OnlyOneBlessingIsTaken) {
  RunState run = at_neow_with({NeowBonus::HundredGold});
  ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::HundredGold));
  EXPECT_TRUE(run.neow_blessings.empty());
  EXPECT_FALSE(run.choose_neow_blessing(NeowBonus::HundredGold));
  EXPECT_EQ(run.gold, kIroncladStartingGold + 100);
}

TEST(Neow, NoBlessingOutsideNeow) {
  RunState run = at_neow_with({NeowBonus::HundredGold});
  run.phase = Phase::Map;
  EXPECT_FALSE(run.choose_neow_blessing(NeowBonus::HundredGold));
  EXPECT_EQ(run.gold, kIroncladStartingGold);
}

// A blessing that opens no screen leaves Neow at once, onto the map.
TEST(Neow, ABlessingWithNoScreenOpensTheMap) {
  RunState run = at_neow_with({NeowBonus::HundredGold});
  ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::HundredGold));
  EXPECT_EQ(run.phase, Phase::Map);
  EXPECT_FALSE(run.available_paths().empty());
}

// -------------------------------------------------------- the drawbacks

// activate applies the drawback first: 80 -> 56, then +16 Max HP heals 16.
// The bonus first would be 96/96, then 27 damage, 69/96.
TEST(NeowDrawbacks, TheDrawbackComesBeforeTheBonus) {
  RunState run = at_neow_with({NeowBonus::LargeMaxHp, NeowDrawback::TakeDamage});
  ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::LargeMaxHp));
  EXPECT_EQ(run.max_hp, 96);
  EXPECT_EQ(run.hp, 72);
}

TEST(NeowDrawbacks, LoseMaxHpTakesTheTenPercent) {
  RunState run = at_neow_with({NeowBonus::TwoFiftyGold, NeowDrawback::LoseMaxHp});
  ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::TwoFiftyGold));
  EXPECT_EQ(run.max_hp, 72);
  EXPECT_EQ(run.hp, 72);  // clamped to the new maximum
  EXPECT_EQ(run.gold, kIroncladStartingGold + 250);
}

TEST(NeowDrawbacks, LoseAllGoldEmptiesThePurse) {
  RunState run = at_neow_with({NeowBonus::TransformTwo, NeowDrawback::LoseAllGold});
  ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::TransformTwo));
  EXPECT_EQ(run.gold, 0);
}

TEST(NeowDrawbacks, TakeDamageIsATenthTimesThree) {
  RunState run = at_neow_with({NeowBonus::TwoFiftyGold, NeowDrawback::TakeDamage});
  ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::TwoFiftyGold));
  EXPECT_EQ(run.hp, 80 - 24);
  EXPECT_EQ(run.max_hp, 80);
}

// The curse comes from CURSE_POOL, after the bonus.
TEST(NeowDrawbacks, TheCurseIsARandomCurse) {
  for (uint64_t seed = 0; seed < 20; ++seed) {
    RunState run = at_neow_with(
        {NeowBonus::TwoFiftyGold, NeowDrawback::Curse}, seed);
    const size_t before = run.master_deck.size();
    ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::TwoFiftyGold));
    ASSERT_EQ(run.master_deck.size(), before + 1);
    EXPECT_TRUE(in(CURSE_POOL, run.master_deck.back().card_id))
        << "seed " << seed;
  }
}

// Transform two's grid lists the deck as it opened: the curse that arrives
// after it is in the deck, visible, and cannot be picked.
TEST(NeowDrawbacks, TheCurseIsNotOnTransformTwosGrid) {
  for (uint64_t seed = 0; seed < 20; ++seed) {
    RunState run = at_neow_with(
        {NeowBonus::TransformTwo, NeowDrawback::Curse}, seed);
    ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::TransformTwo));
    const CardId curse = run.master_deck.back().card_id;
    ASSERT_TRUE(in(CURSE_POOL, curse));
    ASSERT_TRUE(run.has_pending_deck_choice());
    const std::vector<CardId> grid = run.deck_choice_candidates();
    EXPECT_FALSE(std::find(grid.begin(), grid.end(), curse) != grid.end())
        << "seed " << seed;
    EXPECT_FALSE(run.resolve_deck_choice(curse)) << "seed " << seed;
  }
}

// ----------------------------------------------------------- the bonuses

TEST(NeowBonuses, MaxHpAddsTheTenPercentAndHeals) {
  RunState run = at_neow_with({NeowBonus::MaxHp});
  ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::MaxHp));
  EXPECT_EQ(run.max_hp, 88);
  EXPECT_EQ(run.hp, 88);
}

TEST(NeowBonuses, TheGoldBonuses) {
  RunState hundred = at_neow_with({NeowBonus::HundredGold});
  ASSERT_TRUE(hundred.choose_neow_blessing(NeowBonus::HundredGold));
  EXPECT_EQ(hundred.gold, 199);
  RunState two_fifty =
      at_neow_with({NeowBonus::TwoFiftyGold, NeowDrawback::TakeDamage});
  ASSERT_TRUE(two_fifty.choose_neow_blessing(NeowBonus::TwoFiftyGold));
  EXPECT_EQ(two_fifty.gold, 349);
}

TEST(NeowBonuses, NeowsLamentIsHeldWithThreeCharges) {
  RunState run = at_neow_with({NeowBonus::NeowsLament});
  ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::NeowsLament));
  ASSERT_TRUE(run.has_relic(RelicId::NeowsLament));
  EXPECT_EQ(run.held_relic(RelicId::NeowsLament)->counter, kNeowsLamentCombats);
}

// returnRandomRelic: what draw_relic gives from the front of the pool, which a
// copy of the run shows without any random draw.
TEST(NeowBonuses, TheRelicsComeFromTheFrontOfTheirPools) {
  for (uint64_t seed = 0; seed < 20; ++seed) {
    for (const auto& [bonus, drawback, tier] :
         {std::tuple{NeowBonus::RandomCommonRelic, NeowDrawback::None,
                     RelicTier::Common},
          std::tuple{NeowBonus::RareRelic, NeowDrawback::TakeDamage,
                     RelicTier::Rare}}) {
      RunState run = at_neow_with({bonus, drawback}, seed);
      RunState copy = run;
      const std::optional<RelicId> expected = copy.draw_relic(tier);
      ASSERT_TRUE(expected.has_value());
      ASSERT_TRUE(run.choose_neow_blessing(bonus));
      EXPECT_TRUE(run.has_relic(*expected)) << "seed " << seed;
      EXPECT_EQ(run.relics[1].id, *expected) << "seed " << seed;
    }
  }
}

// loseRelic(relics.get(0)) and then the boss pool's front: Burning Blood is
// gone, and the boss relic is what the pool gives once it is.
TEST(NeowBonuses, TheBossRelicReplacesBurningBlood) {
  for (uint64_t seed = 0; seed < 40; ++seed) {
    RunState run = at_neow_with({NeowBonus::BossRelic}, seed);
    RunState copy = run;
    ASSERT_TRUE(copy.lose_relic(RelicId::BurningBlood));
    const std::optional<RelicId> expected = copy.draw_relic(RelicTier::Boss);
    ASSERT_TRUE(expected.has_value());
    ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::BossRelic));
    EXPECT_FALSE(run.has_relic(RelicId::BurningBlood)) << "seed " << seed;
    EXPECT_TRUE(run.has_relic(*expected)) << "seed " << seed;
    EXPECT_EQ(relic_tier(run.relics[0].id), RelicTier::Boss) << "seed " << seed;
  }
}

TEST(NeowBonuses, OneRandomRareCardJoinsTheDeck) {
  for (uint64_t seed = 0; seed < 20; ++seed) {
    RunState run = at_neow_with({NeowBonus::OneRandomRareCard}, seed);
    const size_t before = run.master_deck.size();
    ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::OneRandomRareCard));
    ASSERT_EQ(run.master_deck.size(), before + 1);
    EXPECT_TRUE(in(IRONCLAD_RARE_POOL, run.master_deck.back().card_id));
    EXPECT_EQ(run.phase, Phase::Map);
  }
}

// Three cards: distinct, never rare, and skippable. The first card's rarity is
// the first draw on Neow's generator, so a copy of it says which it is.
TEST(NeowBonuses, ThreeCardsAreCommonOrUncommonAtThirtyThreePercent) {
  for (uint64_t seed = 0; seed < 60; ++seed) {
    RunState run = at_neow_with({NeowBonus::ThreeCards}, seed);
    const int factor = run.card_rarity_factor;
    std::mt19937 replay = run.neow_rng;
    const bool uncommon =
        std::uniform_real_distribution<float>(0.0f, 1.0f)(replay) < 0.33f;
    ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::ThreeCards));
    ASSERT_EQ(run.card_reward.size(), 3u);
    std::set<CardId> ids;
    for (const Card& card : run.card_reward) {
      ids.insert(card.card_id);
      EXPECT_TRUE(in(IRONCLAD_COMMON_POOL, card.card_id) ||
                  in(IRONCLAD_UNCOMMON_POOL, card.card_id))
          << "seed " << seed;
    }
    EXPECT_EQ(ids.size(), 3u) << "seed " << seed;
    EXPECT_EQ(in(IRONCLAD_UNCOMMON_POOL, run.card_reward[0].card_id), uncommon)
        << "seed " << seed;
    EXPECT_EQ(run.card_rarity_factor, factor);
    EXPECT_EQ(run.phase, Phase::Neow);
    run.skip_card_reward();
    EXPECT_EQ(run.phase, Phase::Map);
  }
}

TEST(NeowBonuses, ThreeRareCardsAreRare) {
  for (uint64_t seed = 0; seed < 20; ++seed) {
    RunState run = at_neow_with({NeowBonus::ThreeRareCards, NeowDrawback::Curse},
                                seed);
    ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::ThreeRareCards));
    ASSERT_EQ(run.card_reward.size(), 3u);
    std::set<CardId> ids;
    for (const Card& card : run.card_reward) {
      ids.insert(card.card_id);
      EXPECT_TRUE(in(IRONCLAD_RARE_POOL, card.card_id)) << "seed " << seed;
    }
    EXPECT_EQ(ids.size(), 3u);
    run.take_card_reward(0);
    EXPECT_EQ(run.phase, Phase::Map);
  }
}

TEST(NeowBonuses, TheColorlessBlessingsHaveOneRarityEach) {
  for (uint64_t seed = 0; seed < 20; ++seed) {
    for (const auto& [bonus, drawback, pool] :
         {std::tuple{NeowBonus::RandomColorless, NeowDrawback::None,
                     &COLORLESS_UNCOMMON_POOL},
          std::tuple{NeowBonus::RareColorless, NeowDrawback::TakeDamage,
                     &COLORLESS_RARE_POOL}}) {
      RunState run = at_neow_with({bonus, drawback}, seed);
      ASSERT_TRUE(run.choose_neow_blessing(bonus));
      ASSERT_EQ(run.card_reward.size(), 3u);
      std::set<CardId> ids;
      for (const Card& card : run.card_reward) {
        ids.insert(card.card_id);
        EXPECT_TRUE(in(*pool, card.card_id)) << "seed " << seed;
      }
      EXPECT_EQ(ids.size(), 3u);
    }
  }
}

// Which generator each draw is on (neow.md N3): the class cards on Neow's,
// the colorless cards and the curse on the floor's card stream (cardRng).
// Nothing before Neow touches the card stream, so it is unmade until one of
// them draws on it.
TEST(NeowBonuses, EachDrawIsOnTheStreamStsNames) {
  RunState cards = at_neow_with({NeowBonus::ThreeCards});
  ASSERT_EQ(cards.floor_card_rng_floor, -1);
  ASSERT_TRUE(cards.choose_neow_blessing(NeowBonus::ThreeCards));
  EXPECT_EQ(cards.floor_card_rng_floor, -1) << "a class card drew on cardRng";

  for (NeowBlessing blessing :
       {NeowBlessing{NeowBonus::RandomColorless},
        NeowBlessing{NeowBonus::TwoFiftyGold, NeowDrawback::Curse}}) {
    RunState run = at_neow_with(blessing);
    const std::mt19937 neow_before = run.neow_rng;
    ASSERT_TRUE(run.choose_neow_blessing(blessing.bonus));
    EXPECT_EQ(run.floor_card_rng_floor, 0);
    EXPECT_FALSE(run.floor_card_rng ==
                 make_stream(run.run_seed, RngStream::CardReward, 0))
        << "the card stream did not move";
    if (blessing.bonus == NeowBonus::TwoFiftyGold) {
      EXPECT_TRUE(run.neow_rng == neow_before) << "the curse drew on Neow's";
    }
  }
}

TEST(NeowBonuses, RemoveACard) {
  RunState run = at_neow_with({NeowBonus::RemoveCard});
  ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::RemoveCard));
  ASSERT_TRUE(run.has_pending_deck_choice());
  EXPECT_EQ(run.pending_deck_choices.front().picks, 1);
  EXPECT_EQ(run.phase, Phase::Neow);
  ASSERT_TRUE(run.resolve_deck_choice(CardId::Strike));
  EXPECT_EQ(count_of(run, CardId::Strike), 4);
  EXPECT_EQ(run.master_deck.size(), 9u);
  EXPECT_EQ(run.phase, Phase::Map);
}

TEST(NeowBonuses, RemoveTwo) {
  RunState run = at_neow_with({NeowBonus::RemoveTwo, NeowDrawback::TakeDamage});
  ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::RemoveTwo));
  ASSERT_TRUE(run.resolve_deck_choice(CardId::Strike));
  EXPECT_EQ(run.master_deck.size(), 10u) << "nothing happens before both picks";
  EXPECT_EQ(run.phase, Phase::Neow);
  ASSERT_TRUE(run.resolve_deck_choice(CardId::Defend));
  EXPECT_EQ(run.master_deck.size(), 8u);
  EXPECT_EQ(run.phase, Phase::Map);
}

TEST(NeowBonuses, UpgradeACard) {
  RunState run = at_neow_with({NeowBonus::UpgradeCard});
  ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::UpgradeCard));
  ASSERT_TRUE(run.resolve_deck_choice(CardId::Bash));
  EXPECT_EQ(count_of(run, CardId::Bash), 0);
  EXPECT_EQ(count_of(run, CardId::BashPlus), 1);
  EXPECT_EQ(run.phase, Phase::Map);
}

// transformCard(c, false, NeowEvent.rng): never the card it replaced, never
// upgraded.
TEST(NeowBonuses, TransformsDoNotUpgrade) {
  for (uint64_t seed = 0; seed < 40; ++seed) {
    RunState run = at_neow_with({NeowBonus::TransformCard}, seed);
    ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::TransformCard));
    ASSERT_TRUE(run.resolve_deck_choice(CardId::Strike));
    ASSERT_EQ(run.master_deck.size(), 10u);
    const CardId fresh = run.master_deck.back().card_id;
    EXPECT_TRUE(in(transform_pool(CardId::Strike), fresh)) << "seed " << seed;
    EXPECT_FALSE(is_upgraded(fresh)) << "seed " << seed;
    EXPECT_EQ(count_of(run, CardId::Strike), 4);
  }
}

// Transform two's draws are on Neow's generator: a copy of it replays both.
TEST(NeowBonuses, TransformTwoDrawsOnNeowsGenerator) {
  for (uint64_t seed = 0; seed < 20; ++seed) {
    RunState run = at_neow_with(
        {NeowBonus::TransformTwo, NeowDrawback::TakeDamage}, seed);
    ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::TransformTwo));
    std::mt19937 replay = run.neow_rng;
    std::vector<CardId> expected;
    for (CardId id : {CardId::Strike, CardId::Defend}) {
      const std::vector<CardId> pool = transform_pool(id);
      expected.push_back(
          pool[std::uniform_int_distribution<size_t>(0, pool.size() - 1)(replay)]);
    }
    ASSERT_TRUE(run.resolve_deck_choice(CardId::Strike));
    ASSERT_TRUE(run.resolve_deck_choice(CardId::Defend));
    ASSERT_EQ(run.master_deck.size(), 10u);
    EXPECT_EQ(run.master_deck[8].card_id, expected[0]) << "seed " << seed;
    EXPECT_EQ(run.master_deck[9].card_id, expected[1]) << "seed " << seed;
    EXPECT_EQ(run.phase, Phase::Map);
  }
}

// Three getRandomPotion on the potion stream, then the reward screen's card
// roll at 3/37, removed: a copy of the run replays both.
TEST(NeowBonuses, ThreePotionsAndAHiddenCardRoll) {
  for (uint64_t seed = 0; seed < 20; ++seed) {
    RunState run = at_neow_with({NeowBonus::ThreePotions}, seed);
    RunState copy = run;
    std::vector<PotionId> expected;
    for (int i = 0; i < 3; ++i) {
      expected.push_back(any_potion(copy.potion_rng_for_floor()));
    }
    copy.roll_card_reward(RewardSource::Event);
    ASSERT_TRUE(run.choose_neow_blessing(NeowBonus::ThreePotions));
    EXPECT_EQ(run.potions, expected) << "seed " << seed;
    EXPECT_TRUE(run.card_reward.empty());
    EXPECT_EQ(run.card_rarity_factor, copy.card_rarity_factor);
    EXPECT_TRUE(run.floor_card_rng == copy.floor_card_rng);
    EXPECT_EQ(run.phase, Phase::Map);
  }
}

// ---------------------------------------------------------- Neow's Lament

// Three fights with every enemy at 1 HP, max HP untouched, and the fourth at
// full: the counter goes 3, 2, 1, then -2.
TEST(NeowsLament, ThreeFightsStartWithEveryEnemyAtOneHp) {
  RunState run = RunState::start(5);
  run.phase = Phase::Map;
  ASSERT_TRUE(run.obtain_relic(RelicId::NeowsLament));
  const int expected_counter[] = {2, 1, kNeowsLamentUsedUp};
  for (int fight = 0; fight < 4; ++fight) {
    run.begin_combat(EncounterPool::Weak);
    bool any = false;
    for (const Enemy& e : run.combat.enemies) {
      if (e.max_hp <= 0) continue;
      any = true;
      if (fight < 3) {
        EXPECT_EQ(e.hp, 1) << "fight " << fight;
        EXPECT_GT(e.max_hp, 1) << "fight " << fight;
      } else {
        EXPECT_EQ(e.hp, e.max_hp) << "fight " << fight;
      }
    }
    EXPECT_TRUE(any);
    const int counter = run.combat.relics.back().counter;
    EXPECT_EQ(counter, fight < 3 ? expected_counter[fight] : kNeowsLamentUsedUp)
        << "fight " << fight;
    run.combat.character.hp = std::max(1, run.combat.character.hp);
    run.end_combat();
    run.skip_card_reward();
    run.phase = Phase::Map;
  }
}

}  // namespace
}  // namespace minispire
