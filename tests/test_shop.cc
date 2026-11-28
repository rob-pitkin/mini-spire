// Gold and shops (docs/design/v2-spec.md §4.2, §4.3).

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <random>
#include <set>
#include <utility>
#include <vector>

#include "run_state.h"

namespace minispire {
namespace {

RunState at_a_shop(uint64_t seed = 1, int gold = 500) {
  RunState run = RunState::start(seed);
  run.floor = 5;
  run.gold = gold;
  run.phase = Phase::Shop;
  run.generate_shop();
  return run;
}

// ------------------------------------------------------------------ gold

TEST(Gold, ANormalFightPaysTenToTwenty) {
  for (uint64_t s = 0; s < 60; ++s) {
    RunState run = RunState::start(s);
    run.begin_combat(EncounterPool::Weak);
    run.end_combat();
    EXPECT_GE(run.gold - kIroncladStartingGold, 10) << "seed " << s;
    EXPECT_LE(run.gold - kIroncladStartingGold, 20) << "seed " << s;
  }
}

TEST(Gold, AnElitePaysMoreThanANormalFight) {
  long normal = 0, elite = 0;
  for (uint64_t s = 0; s < 60; ++s) {
    RunState a = RunState::start(s);
    a.begin_combat(EncounterPool::Weak);
    a.end_combat();
    normal += a.gold;

    RunState b = RunState::start(s);
    b.begin_combat(EncounterPool::Elite);
    b.end_combat();
    elite += b.gold;
  }
  EXPECT_GT(elite, normal);
}

TEST(Gold, AccumulatesAcrossFights) {
  RunState run = RunState::start(3);
  run.begin_combat(EncounterPool::Weak);
  run.end_combat();
  const int after_one = run.gold;
  run.skip_card_reward();

  run.advance_to_next_floor(EncounterPool::Weak);
  run.end_combat();
  EXPECT_GT(run.gold, after_one);
}

// Dying pays nothing — the reward screen never opens.
TEST(Gold, ALostFightPaysNothing) {
  RunState run = RunState::start(3);
  run.begin_combat(EncounterPool::Weak);
  run.combat.character.hp = 0;
  run.end_combat();
  EXPECT_EQ(run.gold, kIroncladStartingGold);
}

// ------------------------------------------------------------- shop stock

// ------------------------------------------------- colorless slots (§4.3)

namespace {

bool in_pool(const std::vector<CardId>& pool, CardId id) {
  for (CardId candidate : pool) {
    if (candidate == id) return true;
  }
  return false;
}

}  // namespace

TEST(Shop, StocksAColorlessUncommonAndRareAfterTheClassCards) {
  RunState run = at_a_shop();

  ASSERT_EQ(run.shop_cards.size(), static_cast<size_t>(kShopCardSlots + 2));
  const ShopItem& uncommon = run.shop_cards[kShopCardSlots];
  const ShopItem& rare = run.shop_cards[kShopCardSlots + 1];
  EXPECT_EQ(uncommon.rarity, CardRarity::Uncommon);
  EXPECT_EQ(rare.rarity, CardRarity::Rare);
  EXPECT_TRUE(in_pool(COLORLESS_UNCOMMON_POOL, uncommon.card.card_id))
      << card_name(uncommon.card.card_id);
  EXPECT_TRUE(in_pool(COLORLESS_RARE_POOL, rare.card.card_id))
      << card_name(rare.card.card_id);
}

// StS discounts one of the FIRST FIVE card slots, so a colorless card is never
// the half-price one.
TEST(Shop, ColorlessSlotsAreNeverOnSale) {
  for (uint64_t s = 0; s < 40; ++s) {
    RunState run = at_a_shop(s);
    for (size_t i = kShopCardSlots; i < run.shop_cards.size(); ++i) {
      EXPECT_FALSE(run.shop_cards[i].on_sale) << "seed " << s;
    }
  }
}

// 75 and 150 from the rarity table, times the 1.2 colorless markup, times the
// 0.9-1.1 jitter.
TEST(Shop, ColorlessPricesCarryTheMarkup) {
  for (uint64_t s = 0; s < 40; ++s) {
    RunState run = at_a_shop(s);
    const int uncommon = run.shop_cards[kShopCardSlots].price;
    const int rare = run.shop_cards[kShopCardSlots + 1].price;
    EXPECT_GE(uncommon, 81) << "seed " << s;
    EXPECT_LE(uncommon, 99) << "seed " << s;
    EXPECT_GE(rare, 162) << "seed " << s;
    EXPECT_LE(rare, 198) << "seed " << s;
  }
}

// The whole reason the colorless block was built: these are now buyable.
TEST(Shop, BuyingAColorlessCardAddsItToTheDeck) {
  RunState run = at_a_shop();
  const size_t before = run.master_deck.size();
  const CardId id = run.shop_cards[kShopCardSlots].card.card_id;
  const int price = run.shop_cards[kShopCardSlots].price;
  const int gold = run.gold;

  run.buy_card(kShopCardSlots);

  EXPECT_EQ(run.gold, gold - price);
  ASSERT_EQ(run.master_deck.size(), before + 1);
  EXPECT_EQ(run.master_deck.back().card_id, id);
  EXPECT_TRUE(run.shop_cards[kShopCardSlots].sold);
  EXPECT_NE(run.master_deck.back().uid, kCombatScopedCardUid)
      << "a bought card gets a run identity";
}

TEST(Shop, StocksFiveClassCardsAndTwoColorless) {
  RunState run = at_a_shop();
  EXPECT_EQ(run.shop_cards.size(), static_cast<size_t>(kShopCardSlots + 2));
}

// Two attacks, two skills, one power — the CLASS slots are typed. The two
// colorless slots that follow are typed by their pools instead, so they are
// deliberately outside this count.
TEST(Shop, SlotTypesAreTwoAttacksTwoSkillsOnePower) {
  for (uint64_t s = 0; s < 40; ++s) {
    RunState run = at_a_shop(s);
    int attacks = 0, skills = 0, powers = 0;
    for (int i = 0; i < kShopCardSlots; ++i) {
      const ShopItem& item = run.shop_cards[i];
      switch (CARD_DATABASE.at(item.card.card_id).type) {
        case CardType::Attack: ++attacks; break;
        case CardType::Skill: ++skills; break;
        case CardType::Power: ++powers; break;
        default: break;
      }
    }
    EXPECT_EQ(attacks, 2) << "seed " << s;
    EXPECT_EQ(skills, 2) << "seed " << s;
    EXPECT_EQ(powers, 1) << "seed " << s;
  }
}

TEST(Shop, NeverStocksTheSameCardTwice) {
  for (uint64_t s = 0; s < 60; ++s) {
    RunState run = at_a_shop(s);
    std::set<CardId> ids;
    for (const ShopItem& item : run.shop_cards) ids.insert(item.card.card_id);
    EXPECT_EQ(ids.size(), run.shop_cards.size()) << "seed " << s;
  }
}

// The power slot promotes a COMMON roll to UNCOMMON, so a shop never sells a
// common power.
TEST(Shop, NeverSellsACommonPower) {
  std::set<CardId> commons;
  for (CardId id : IRONCLAD_COMMON_POOL) commons.insert(id);

  for (uint64_t s = 0; s < 100; ++s) {
    RunState run = at_a_shop(s);
    for (const ShopItem& item : run.shop_cards) {
      if (CARD_DATABASE.at(item.card.card_id).type != CardType::Power) continue;
      EXPECT_EQ(commons.count(item.card.card_id), 0u)
          << "seed " << s << " sold a common power";
    }
  }
}

TEST(Shop, StockComesFromTheIroncladPools) {
  std::set<CardId> pool;
  for (CardId id : IRONCLAD_COMMON_POOL) pool.insert(id);
  for (CardId id : IRONCLAD_UNCOMMON_POOL) pool.insert(id);
  for (CardId id : IRONCLAD_RARE_POOL) pool.insert(id);

  for (uint64_t s = 0; s < 40; ++s) {
    RunState run = at_a_shop(s);
    // The CLASS slots only: the last two come from the colorless pools, which
    // StocksAColorlessUncommonAndRareAfterTheClassCards checks instead.
    for (int i = 0; i < kShopCardSlots; ++i) {
      EXPECT_EQ(pool.count(run.shop_cards[i].card.card_id), 1u)
          << "seed " << s;
    }
  }
}

// ------------------------------------------------------------------ prices

TEST(Shop, PricesArePositive) {
  for (uint64_t s = 0; s < 40; ++s) {
    RunState run = at_a_shop(s);
    for (const ShopItem& item : run.shop_cards) EXPECT_GT(item.price, 0);
  }
}

// Exactly one of the five slots is half price. Asserted on the sale tag rather
// than on the price: a halved RARE still costs more than a full-price common,
// so price alone cannot identify the discounted card — which is also why the
// tag has to be observable state.
TEST(Shop, ExactlyOneCardIsOnSale) {
  for (uint64_t s = 0; s < 60; ++s) {
    RunState run = at_a_shop(s);
    int on_sale = 0;
    for (const ShopItem& item : run.shop_cards) {
      if (item.on_sale) ++on_sale;
    }
    EXPECT_EQ(on_sale, 1) << "seed " << s;
  }
}

// And the discount is real: the sale card falls below its own rarity's
// undiscounted floor, while every other card sits inside its band. This needs
// the rarity — which is why ShopItem records it.
TEST(Shop, TheSaleCardIsGenuinelyHalfPrice) {
  for (uint64_t s = 0; s < 60; ++s) {
    RunState run = at_a_shop(s);
    // The CLASS slots only. A colorless card carries the 1.2 markup, so it
    // sits ABOVE this band by design — ColorlessPricesCarryTheMarkup checks
    // that one — and it can never be the sale card anyway.
    for (int i = 0; i < kShopCardSlots; ++i) {
      const ShopItem& item = run.shop_cards[i];
      const int base = kCardRarityPrices[static_cast<int>(item.rarity)];
      const int floor_price = static_cast<int>(static_cast<float>(base) * 0.9f);
      const int ceil_price = static_cast<int>(static_cast<float>(base) * 1.1f);
      if (item.on_sale) {
        EXPECT_LE(item.price, ceil_price / 2 + 1) << "seed " << s;
      } else {
        EXPECT_GE(item.price, floor_price) << "seed " << s;
        EXPECT_LE(item.price, ceil_price) << "seed " << s;
      }
    }
  }
}

// ------------------------------------------------------------------ buying

TEST(Shop, BuyingSpendsGoldAndAddsTheCard) {
  RunState run = at_a_shop();
  const int price = run.shop_cards[0].price;
  const CardId id = run.shop_cards[0].card.card_id;
  const size_t deck = run.master_deck.size();

  run.buy_card(0);

  EXPECT_EQ(run.gold, 500 - price);
  ASSERT_EQ(run.master_deck.size(), deck + 1);
  EXPECT_EQ(run.master_deck.back().card_id, id);
  EXPECT_TRUE(run.shop_cards[0].sold);
}

// A bought card is a possession and gets an identity; on the shelf it had none.
TEST(Shop, ABoughtCardGetsAnIdentity) {
  RunState run = at_a_shop();
  EXPECT_EQ(run.shop_cards[0].card.uid, kCombatScopedCardUid);
  run.buy_card(0);
  EXPECT_NE(run.master_deck.back().uid, kCombatScopedCardUid);
}

TEST(Shop, CannotAffordMeansNoPurchase) {
  RunState run = at_a_shop(1, /*gold=*/0);
  const size_t deck = run.master_deck.size();
  run.buy_card(0);

  EXPECT_EQ(run.gold, 0);
  EXPECT_EQ(run.master_deck.size(), deck);
  EXPECT_FALSE(run.shop_cards[0].sold);
}

TEST(Shop, ACardCannotBeBoughtTwice) {
  RunState run = at_a_shop();
  run.buy_card(0);
  const int gold_after = run.gold;
  const size_t deck = run.master_deck.size();

  run.buy_card(0);
  EXPECT_EQ(run.gold, gold_after);
  EXPECT_EQ(run.master_deck.size(), deck);
}

// ---------------------------------------------------------------- removal

TEST(Shop, RemovalStartsAtSeventyFive) {
  RunState run = at_a_shop();
  EXPECT_EQ(run.shop_remove_price, kBaseRemovePrice);
}

TEST(Shop, RemovalTakesTheCardOutOfTheDeck) {
  RunState run = at_a_shop();
  const size_t deck = run.master_deck.size();
  const int uid = run.master_deck[0].uid;

  run.buy_card_removal(0);

  ASSERT_EQ(run.master_deck.size(), deck - 1);
  for (const Card& c : run.master_deck) EXPECT_NE(c.uid, uid);
  EXPECT_EQ(run.gold, 500 - kBaseRemovePrice);
}

TEST(Shop, OnlyOneRemovalPerShop) {
  RunState run = at_a_shop();
  run.buy_card_removal(0);
  const size_t deck = run.master_deck.size();

  run.buy_card_removal(0);
  EXPECT_EQ(run.master_deck.size(), deck) << "removed twice in one shop";
}

// Curse of the Bell's entire rule is that it cannot leave the deck. Removal
// used to erase whatever index it was handed, so a shop could remove it.
TEST(Shop, CurseOfTheBellCannotBeRemoved) {
  RunState run = at_a_shop();
  run.master_deck.push_back(Card{CardId::CurseOfTheBell});
  const size_t deck = run.master_deck.size();
  const int bell = static_cast<int>(deck) - 1;

  run.buy_card_removal(bell);

  EXPECT_EQ(run.master_deck.size(), deck) << "the Bell was removed";
  EXPECT_EQ(run.gold, 500) << "a refused removal still charged";
  EXPECT_EQ(run.shop_remove_price, kBaseRemovePrice)
      << "a refused removal used up the shop's one removal";
}

// Parasite costs 3 Max HP on the way out (decompiled: onRemoveFromMasterDeck
// -> decreaseMaxHealth(3)). Current HP is NOT charged — it only clamps.
TEST(Shop, RemovingParasiteCostsThreeMaxHp) {
  RunState run = at_a_shop();
  run.master_deck.push_back(Card{CardId::Parasite});
  const int max_before = run.max_hp;
  run.hp = max_before - 20;  // comfortably below the new maximum
  const int hp_before = run.hp;

  run.buy_card_removal(static_cast<int>(run.master_deck.size()) - 1);

  EXPECT_EQ(run.max_hp, max_before - 3);
  EXPECT_EQ(run.hp, hp_before)
      << "losing Max HP wounded the player; it should only clamp";
}

// The clamp, which is the only way current HP moves here.
TEST(Shop, RemovingParasiteAtFullHpDragsCurrentHpDown) {
  RunState run = at_a_shop();
  run.master_deck.push_back(Card{CardId::Parasite});
  run.hp = run.max_hp;
  const int max_before = run.max_hp;

  run.buy_card_removal(static_cast<int>(run.master_deck.size()) - 1);

  EXPECT_EQ(run.max_hp, max_before - 3);
  EXPECT_EQ(run.hp, run.max_hp) << "current HP must follow the maximum down";
}

// An ordinary card still removes, so the guards did not break the common path.
TEST(Shop, RemovingAnOrdinaryCardCostsNoMaxHp) {
  RunState run = at_a_shop();
  const int max_before = run.max_hp;
  const size_t deck = run.master_deck.size();

  run.buy_card_removal(0);

  EXPECT_EQ(run.master_deck.size(), deck - 1);
  EXPECT_EQ(run.max_hp, max_before);
}

// Removal gets permanently dearer across the RUN, not per shop — which makes
// deck thinning something the whole run competes for.
TEST(Shop, RemovalGetsDearerForTheRestOfTheRun) {
  RunState run = at_a_shop();
  run.buy_card_removal(0);
  ASSERT_EQ(run.shop_remove_count, 1);

  run.leave_shop();
  run.floor = 9;
  run.phase = Phase::Shop;
  run.generate_shop();

  EXPECT_EQ(run.shop_remove_price, kBaseRemovePrice + kRemovePriceIncrease);
}

// -------------------------------------------------------------- determinism

TEST(Shop, StockIsDeterministicPerFloor) {
  auto stock = [](uint64_t seed, int floor) {
    RunState run = RunState::start(seed);
    run.floor = floor;
    run.phase = Phase::Shop;
    run.generate_shop();
    std::vector<int> out;
    for (const ShopItem& item : run.shop_cards) {
      out.push_back(static_cast<int>(item.card.card_id));
      out.push_back(item.price);
    }
    return out;
  };

  EXPECT_EQ(stock(11, 5), stock(11, 5));
  EXPECT_NE(stock(11, 5), stock(11, 6));
  EXPECT_NE(stock(11, 5), stock(12, 5));
}

TEST(Shop, LeavingClearsTheStock) {
  RunState run = at_a_shop();
  run.leave_shop();
  EXPECT_TRUE(run.shop_cards.empty());
  EXPECT_EQ(run.phase, Phase::Map);
}

// ------------------------------------------------- the relic and potion shelves

TEST(Shop, StocksThreeRelicsAndThreePotions) {
  RunState run = at_a_shop();
  EXPECT_EQ(run.shop_relics.size(), 3u);
  EXPECT_EQ(run.shop_potions.size(), 3u);
}

// The third slot is always Shop tier, which is the only way shop-exclusive
// relics enter a run at all.
TEST(Shop, TheThirdRelicSlotIsAlwaysShopTier) {
  for (uint64_t s = 0; s < 40; ++s) {
    RunState run = at_a_shop(s);
    ASSERT_EQ(run.shop_relics.size(), 3u) << "seed " << s;
    EXPECT_EQ(relic_tier(run.shop_relics[2].id), RelicTier::Shop) << "seed " << s;
  }
}

// A shelf must never offer the same relic twice. Two slots can roll the same
// tier, and a draw that excluded only HELD relics would let both land on the
// same id — the player then pays full price for the second and receives
// nothing, because obtain_relic refuses a duplicate.
TEST(Shop, NeverStocksTheSameRelicTwice) {
  for (uint64_t s = 0; s < 500; ++s) {
    RunState run = at_a_shop(s);
    std::set<RelicId> seen;
    for (const ShopRelic& offer : run.shop_relics) {
      EXPECT_TRUE(seen.insert(offer.id).second)
          << "seed " << s << ": the same relic was stocked in two slots";
    }
  }
}

TEST(Shop, AShelfNeverOffersARelicAlreadyHeld) {
  for (uint64_t s = 0; s < 200; ++s) {
    RunState run = RunState::start(s);
    run.floor = 5;
    run.gold = 500;
    run.phase = Phase::Shop;
    // Hold every common, so a common slot must draw from elsewhere.
    for (RelicId id : relic_pool(RelicTier::Common)) run.obtain_relic(id);
    run.generate_shop();
    for (const ShopRelic& offer : run.shop_relics) {
      EXPECT_FALSE(run.has_relic(offer.id))
          << "seed " << s << ": stocked a relic the run already holds";
    }
  }
}

// ------------------------------------------------------------- buying them

TEST(Shop, BuyingARelicTakesTheGoldAndGivesTheRelic) {
  RunState run = at_a_shop();
  const RelicId id = run.shop_relics[0].id;
  const int price = run.shop_relics[0].price;
  const int gold_before = run.gold;

  run.buy_relic(0);

  EXPECT_TRUE(run.has_relic(id));
  EXPECT_EQ(run.gold, gold_before - price);
  EXPECT_TRUE(run.shop_relics[0].sold);
}

TEST(Shop, BuyingARelicYouAlreadyHoldCostsNothing) {
  RunState run = at_a_shop();
  const RelicId id = run.shop_relics[0].id;
  run.obtain_relic(id);
  const int gold_before = run.gold;

  run.buy_relic(0);

  EXPECT_EQ(run.gold, gold_before) << "gold was taken for a relic already held";
  EXPECT_FALSE(run.shop_relics[0].sold);
}

TEST(Shop, CannotBuyARelicYouCannotAfford) {
  RunState run = at_a_shop(1, /*gold=*/0);
  const RelicId id = run.shop_relics[0].id;
  run.buy_relic(0);
  EXPECT_FALSE(run.has_relic(id));
  EXPECT_EQ(run.gold, 0);
}

TEST(Shop, BuyingAPotionTakesTheGoldAndGivesThePotion) {
  RunState run = at_a_shop();
  const PotionId id = run.shop_potions[0].id;
  const int price = run.shop_potions[0].price;
  const int gold_before = run.gold;

  run.buy_potion(0);

  ASSERT_EQ(run.potions.size(), 1u);
  EXPECT_EQ(run.potions[0], id);
  EXPECT_EQ(run.gold, gold_before - price);
  EXPECT_TRUE(run.shop_potions[0].sold);
}

// Sozu is the case an inline full-belt check misses: the belt has room, but the
// relic refuses potions outright. Paying before asking would take the gold and
// the slot in exchange for nothing.
TEST(Shop, SozuMeansAPotionPurchaseIsRefusedRatherThanWasted) {
  RunState run = at_a_shop();
  run.obtain_relic(RelicId::Sozu);
  const int gold_before = run.gold;

  run.buy_potion(0);

  EXPECT_EQ(run.gold, gold_before) << "gold was taken for a potion Sozu refuses";
  EXPECT_TRUE(run.potions.empty());
  EXPECT_FALSE(run.shop_potions[0].sold);
}

TEST(Shop, AFullBeltRefusesThePurchaseRatherThanWastingTheGold) {
  RunState run = at_a_shop();
  while (static_cast<int>(run.potions.size()) < run.potion_slots) {
    run.obtain_potion(PotionId::FirePotion);
  }
  const int gold_before = run.gold;
  const size_t held = run.potions.size();

  run.buy_potion(0);

  EXPECT_EQ(run.gold, gold_before);
  EXPECT_EQ(run.potions.size(), held);
  EXPECT_FALSE(run.shop_potions[0].sold);
}

// The header documents the whole shop block as empty outside Phase::Shop.
// Clearing only the cards left stale relic and potion offers visible to anything
// reading the block later — the v2 observation's shop slots, a serializer, the
// renderer.
TEST(Shop, LeavingClearsEveryShelfNotJustTheCards) {
  RunState run = at_a_shop();
  ASSERT_FALSE(run.shop_relics.empty());
  ASSERT_FALSE(run.shop_potions.empty());

  run.leave_shop();

  EXPECT_TRUE(run.shop_cards.empty());
  EXPECT_TRUE(run.shop_relics.empty()) << "stale relic offers survived the shop";
  EXPECT_TRUE(run.shop_potions.empty()) << "stale potion offers survived the shop";
}

// ============================================= shop discount relics (batch 2c)

namespace {

RunState at_a_shop_with(std::vector<RelicId> ids, uint64_t seed = 1) {
  RunState run = RunState::start(seed);
  run.floor = 5;
  run.gold = 500;
  for (RelicId id : ids) run.obtain_relic(id);
  run.phase = Phase::Shop;
  run.generate_shop();
  return run;
}

}  // namespace

// The price arithmetic (relic-effects.md §6.33): ShopScreen.applyDiscount
// once per relic held, The Courier first, each rounded with MathUtils.round.

TEST(ShopDiscounts, NoRelicsMeansNoDiscount) {
  for (int price : {1, 50, 71, 77, 150}) {
    EXPECT_EQ(shop_discount_for(price, false, false), price);
  }
}

// Rounding is to nearest, halves UP.
TEST(ShopDiscounts, MembershipCardHalvesPricesRoundingHalvesUp) {
  EXPECT_EQ(shop_discount_for(100, false, true), 50);
  EXPECT_EQ(shop_discount_for(75, false, true), 38);  // 37.5 -> 38
  EXPECT_EQ(shop_discount_for(51, false, true), 26);  // 25.5 -> 26
  EXPECT_EQ(shop_discount_for(50, false, true), 25);
}

TEST(ShopDiscounts, TheCourierTakesTwentyPercent) {
  EXPECT_EQ(shop_discount_for(100, true, false), 80);
  EXPECT_EQ(shop_discount_for(71, true, false), 57);  // 56.8
  EXPECT_EQ(shop_discount_for(38, true, false), 30);  // 30.4
}

// The two apply one after the other, each rounded (P-b). Together they are
// about the wiki's "a total 60%"; adding them would give 70% off, and one
// product rounded once gives a different price whenever the first rounding
// moves.
TEST(ShopDiscounts, BothDiscountsRoundOneAtATime) {
  EXPECT_EQ(shop_discount_for(100, true, true), 40)
      << "additive stacking would give 30";
  EXPECT_EQ(shop_discount_for(71, true, true), 29)  // 57, then 28.5
      << "x0.40 rounded once gives 28";
  // The order shows at 73: The Courier first gives 58, then 29; Membership
  // Card first would give 37, then 30. The twin-shop test below cannot see
  // the order, because its expected prices come from this function.
  EXPECT_EQ(shop_discount_for(73, true, true), 29)
      << "Membership Card's discount applied first gives 30";
}

// init recomputes removal from its base for each discount relic, so
// Membership Card's overwrites The Courier's (P-d, Rob C2).
TEST(ShopDiscounts, RemovalTakesOnlyTheLastDiscount) {
  EXPECT_EQ(removal_price_for(0, false, false, false), 75);
  EXPECT_EQ(removal_price_for(0, false, true, false), 60);
  EXPECT_EQ(removal_price_for(0, false, false, true), 38);  // 37.5
  EXPECT_EQ(removal_price_for(0, false, true, true), 38)
      << "x0.40, sts_lightspeed's reading, gives 30";
  EXPECT_EQ(removal_price_for(1, false, true, true), 50);
  EXPECT_EQ(removal_price_for(2, false, true, false), 100);
  EXPECT_EQ(removal_price_for(3, true, true, true), kSmilingMaskRemovalPrice);
}

// setPrice multiplies every factor in float and truncates once, where the
// opening shelf truncates the jitter and rounds each discount.
TEST(ShopDiscounts, ARestockedCardIsTruncatedOnceAfterEveryFactor) {
  // 50 x 1.078 is 53.9. The opening shelf makes it 53, then round(42.4) = 42.
  // setPrice makes it (int)(43.12) = 43.
  EXPECT_EQ(shop_discount_for(static_cast<int>(50 * 1.078f), true, false), 42);
  EXPECT_EQ(restock_card_price_for(50, 1.078f, false, true, false), 43);
  // Colorless, both relics: 75 x 1.05 x 1.2 is 94.5, so (int)(37.8) = 37,
  // where the opening shelf gives 94, then 75, then round(37.5) = 38.
  EXPECT_EQ(restock_card_price_for(75, 1.05f, true, true, true), 37);
  EXPECT_EQ(shop_discount_for(static_cast<int>(75 * 1.05f * 1.2f), true, true),
            38);
  // No relic but The Courier's own restock still truncates.
  EXPECT_EQ(restock_card_price_for(150, 1.0f, false, true, false), 120);
}

// Every shelf price with the discount relics is the undiscounted price, then
// the discounts: the sale card is halved first and discounted after (P-b,
// P-c), and removal is removal_price_for. The relics are held without
// obtain_relic, so both shops draw the same stock from the same pools.
TEST(ShopDiscounts, EveryShelfPriceIsTheUndiscountedPriceDiscounted) {
  for (const auto& [courier, membership] :
       {std::pair{true, false}, std::pair{false, true}, std::pair{true, true}}) {
    for (uint64_t s = 0; s < 60; ++s) {
      RunState bare = RunState::start(s);
      bare.floor = 5;
      bare.phase = Phase::Shop;
      bare.generate_shop();

      RunState with = RunState::start(s);
      with.floor = 5;
      if (courier) with.relics.push_back(HeldRelic{RelicId::TheCourier, 0});
      if (membership) {
        with.relics.push_back(HeldRelic{RelicId::MembershipCard, 0});
      }
      with.phase = Phase::Shop;
      with.generate_shop();

      ASSERT_EQ(with.shop_cards.size(), bare.shop_cards.size());
      for (size_t i = 0; i < bare.shop_cards.size(); ++i) {
        ASSERT_EQ(with.shop_cards[i].card.card_id,
                  bare.shop_cards[i].card.card_id);
        EXPECT_EQ(with.shop_cards[i].price,
                  shop_discount_for(bare.shop_cards[i].price, courier,
                                    membership))
            << "seed " << s << ", card " << i
            << (bare.shop_cards[i].on_sale ? " (on sale)" : "");
      }
      ASSERT_EQ(with.shop_relics.size(), bare.shop_relics.size());
      for (size_t i = 0; i < bare.shop_relics.size(); ++i) {
        ASSERT_EQ(with.shop_relics[i].id, bare.shop_relics[i].id);
        EXPECT_EQ(with.shop_relics[i].price,
                  shop_discount_for(bare.shop_relics[i].price, courier,
                                    membership))
            << "seed " << s << ", relic " << i;
      }
      ASSERT_EQ(with.shop_potions.size(), bare.shop_potions.size());
      for (size_t i = 0; i < bare.shop_potions.size(); ++i) {
        ASSERT_EQ(with.shop_potions[i].id, bare.shop_potions[i].id);
        EXPECT_EQ(with.shop_potions[i].price,
                  shop_discount_for(bare.shop_potions[i].price, courier,
                                    membership))
            << "seed " << s << ", potion " << i;
      }
      EXPECT_EQ(with.shop_remove_price,
                removal_price_for(0, false, courier, membership));
    }
  }
}

// Every shelf is discounted, not just the cards.
TEST(ShopDiscounts, EveryShelfIsCheaperWithMembershipCard) {
  const RunState full = at_a_shop_with({});
  const RunState cheap = at_a_shop_with({RelicId::MembershipCard});

  ASSERT_EQ(full.shop_cards.size(), cheap.shop_cards.size());
  for (size_t i = 0; i < full.shop_cards.size(); ++i) {
    EXPECT_LT(cheap.shop_cards[i].price, full.shop_cards[i].price) << "card " << i;
  }
  ASSERT_EQ(full.shop_relics.size(), cheap.shop_relics.size());
  for (size_t i = 0; i < full.shop_relics.size(); ++i) {
    EXPECT_LT(cheap.shop_relics[i].price, full.shop_relics[i].price)
        << "relic " << i;
  }
  ASSERT_EQ(full.shop_potions.size(), cheap.shop_potions.size());
  for (size_t i = 0; i < full.shop_potions.size(); ++i) {
    EXPECT_LT(cheap.shop_potions[i].price, full.shop_potions[i].price)
        << "potion " << i;
  }
}

TEST(ShopDiscounts, CardRemovalIsDiscountedToo) {
  const RunState full = at_a_shop_with({});
  const RunState cheap = at_a_shop_with({RelicId::MembershipCard});
  EXPECT_LT(cheap.shop_remove_price, full.shop_remove_price);
}

// ------------------------------------------------------------ Smiling Mask

TEST(ShopDiscounts, SmilingMaskPinsRemovalAtFifty) {
  RunState run = at_a_shop_with({RelicId::SmilingMask});
  EXPECT_EQ(run.shop_remove_price, kSmilingMaskRemovalPrice);
}

// Smiling Mask holds at 50 even once the base price has climbed past it.
TEST(ShopDiscounts, SmilingMaskHoldsAsTheBasePriceClimbs) {
  RunState run = RunState::start(1);
  run.obtain_relic(RelicId::SmilingMask);
  run.shop_remove_count = 5;  // base would be 75 + 125 = 200
  EXPECT_EQ(run.removal_price(), kSmilingMaskRemovalPrice);
}

// The disagreement, pinned by a test so the decision cannot drift silently.
//
// sts_lightspeed sets the cost to 50 and THEN applies the discount factors,
// which gives 25 with Membership Card. The wiki says price-reduction effects do
// not affect removal at all when Smiling Mask is held — "always 50 Gold even if
// its price would otherwise be lower". CLAUDE.md's parity corollary makes the
// wiki the check, so 50 is what ships.
TEST(ShopDiscounts, SmilingMaskOverridesTheDiscountRelics) {
  RunState run = at_a_shop_with(
      {RelicId::SmilingMask, RelicId::MembershipCard, RelicId::TheCourier});
  EXPECT_EQ(run.shop_remove_price, kSmilingMaskRemovalPrice)
      << "the discount relics reached a Smiling Mask removal price "
         "(sts_lightspeed's reading, which the wiki contradicts)";
}

// The discounts still apply to everything else while Smiling Mask is held —
// the override is scoped to removal alone.
TEST(ShopDiscounts, SmilingMaskDoesNotProtectTheOtherShelves) {
  const RunState full = at_a_shop_with({RelicId::SmilingMask});
  const RunState cheap =
      at_a_shop_with({RelicId::SmilingMask, RelicId::MembershipCard});
  ASSERT_FALSE(full.shop_cards.empty());
  EXPECT_LT(cheap.shop_cards[0].price, full.shop_cards[0].price);
}

// Buying still works against the discounted price, not the undiscounted one.
TEST(ShopDiscounts, APurchaseChargesTheDiscountedPrice) {
  RunState run = at_a_shop_with({RelicId::MembershipCard});
  const int price = run.shop_cards[0].price;
  const int gold_before = run.gold;
  run.buy_card(0);
  EXPECT_EQ(run.gold, gold_before - price);
}

// ------------------------------------------- relic and potion prices round

namespace {

// wiki.gg Merchant's ranges, round(base x [0.95, 1.05]): a truncated jitter
// reaches one below each.
std::pair<int, int> wiki_relic_price_range(RelicTier tier) {
  switch (tier) {
    case RelicTier::Uncommon: return {238, 263};
    case RelicTier::Rare: return {285, 315};
    default: return {143, 158};  // common and shop, both 150
  }
}

std::pair<int, int> wiki_potion_price_range(PotionRarity rarity) {
  switch (rarity) {
    case PotionRarity::Uncommon: return {71, 79};
    case PotionRarity::Rare: return {95, 105};
    default: return {48, 53};
  }
}

}  // namespace

// P-a: initRelics and initPotions round the jitter, where class cards
// truncate it.
TEST(Shop, RelicAndPotionPricesFallInTheWikisRanges) {
  for (uint64_t s = 0; s < 200; ++s) {
    const RunState run = at_a_shop(s);
    for (const ShopRelic& offer : run.shop_relics) {
      const auto [lo, hi] = wiki_relic_price_range(relic_tier(offer.id));
      EXPECT_GE(offer.price, lo) << "seed " << s;
      EXPECT_LE(offer.price, hi) << "seed " << s;
    }
    for (const ShopPotion& offer : run.shop_potions) {
      const auto [lo, hi] = wiki_potion_price_range(potion_rarity(offer.id));
      EXPECT_GE(offer.price, lo) << "seed " << s;
      EXPECT_LE(offer.price, hi) << "seed " << s;
    }
  }
}

// ------------------------------------- Membership Card bought in the shop

namespace {

// A shop whose third shelf is Membership Card, put there by hand. It stays
// in the shop pool until obtain_relic takes it out.
RunState at_a_shop_selling_membership_card(uint64_t seed,
                                           std::vector<RelicId> held = {}) {
  RunState run = at_a_shop_with(std::move(held), seed);
  run.gold = 5000;
  run.shop_relics[2] = ShopRelic{RelicId::MembershipCard, 150, false};
  return run;
}

}  // namespace

// StoreRelic.purchaseRelic calls applyDiscount(0.5, true): every price on the
// shelf halves, rounded, and removal is recomputed from its base (P-e).
TEST(ShopDiscounts, BuyingMembershipCardHalvesTheRestOfTheShop) {
  for (uint64_t s = 0; s < 20; ++s) {
    RunState run = at_a_shop_selling_membership_card(s);
    const RunState before = run;
    run.buy_relic(2);
    ASSERT_TRUE(run.has_relic(RelicId::MembershipCard)) << "seed " << s;
    EXPECT_TRUE(run.shop_relics[2].sold);
    for (size_t i = 0; i < run.shop_cards.size(); ++i) {
      EXPECT_EQ(run.shop_cards[i].price,
                gdx_round(static_cast<float>(before.shop_cards[i].price) * 0.5f))
          << "seed " << s << ", card " << i;
    }
    for (int i = 0; i < 2; ++i) {
      EXPECT_EQ(run.shop_relics[i].price,
                gdx_round(static_cast<float>(before.shop_relics[i].price) * 0.5f))
          << "seed " << s << ", relic " << i;
    }
    for (size_t i = 0; i < run.shop_potions.size(); ++i) {
      EXPECT_EQ(run.shop_potions[i].price,
                gdx_round(static_cast<float>(before.shop_potions[i].price) * 0.5f))
          << "seed " << s << ", potion " << i;
    }
    EXPECT_EQ(run.shop_remove_price, 38) << "seed " << s;  // 75 x 0.5
  }
}

// With The Courier already held, removal is recomputed from the base, not
// halved from The Courier's 60: 38, where halving 60 gives 30.
TEST(ShopDiscounts, BuyingMembershipCardWithTheCourierSetsRemovalFromItsBase) {
  RunState run = at_a_shop_selling_membership_card(1, {RelicId::TheCourier});
  ASSERT_EQ(run.shop_remove_price, 60);
  run.buy_relic(2);
  EXPECT_EQ(run.shop_remove_price, 38);
}

TEST(ShopDiscounts, BuyingMembershipCardLeavesAUsedRemovalUsed) {
  RunState run = at_a_shop_selling_membership_card(1);
  run.buy_card_removal(0);
  ASSERT_EQ(run.shop_remove_price, -1);
  run.buy_relic(2);
  EXPECT_EQ(run.shop_remove_price, -1);
}

TEST(ShopDiscounts, BuyingMembershipCardUnderSmilingMaskKeepsRemovalAtFifty) {
  RunState run = at_a_shop_selling_membership_card(1, {RelicId::SmilingMask});
  run.buy_relic(2);
  EXPECT_EQ(run.shop_remove_price, kSmilingMaskRemovalPrice);
}

// Any other relic leaves the shelf's prices where they were.
TEST(ShopDiscounts, BuyingAnotherRelicChangesNoPrice) {
  RunState run = at_a_shop(1, 5000);
  const RunState before = run;
  run.buy_relic(0);
  ASSERT_TRUE(run.shop_relics[0].sold);
  for (size_t i = 0; i < run.shop_cards.size(); ++i) {
    EXPECT_EQ(run.shop_cards[i].price, before.shop_cards[i].price);
  }
  EXPECT_EQ(run.shop_relics[1].price, before.shop_relics[1].price);
  EXPECT_EQ(run.shop_remove_price, before.shop_remove_price);
}

// ================================== The Courier's restock (relic-effects.md
// §6.33). None of these depends on which item a restock draws.

namespace {

RunState at_a_courier_shop(uint64_t seed, std::vector<RelicId> also = {}) {
  also.insert(also.begin(), RelicId::TheCourier);
  RunState run = at_a_shop_with(std::move(also), seed);
  run.gold = 5000;
  return run;
}

bool in_class_pool(CardId id, CardRarity rarity) {
  return in_pool(rarity == CardRarity::Rare       ? IRONCLAD_RARE_POOL
                 : rarity == CardRarity::Uncommon ? IRONCLAD_UNCOMMON_POOL
                                                  : IRONCLAD_COMMON_POOL,
                 id);
}

}  // namespace

// Without The Courier a bought slot sells out, on every shelf.
TEST(Courier, WithoutItABoughtSlotIsSold) {
  // The relic last: one that opens a choice or covers the shop would refuse
  // the purchases after it.
  RunState run = at_a_shop(1, 5000);
  run.buy_card(0);
  run.buy_card(kShopCardSlots);
  run.buy_potion(0);
  run.buy_relic(0);
  EXPECT_TRUE(run.shop_cards[0].sold);
  EXPECT_TRUE(run.shop_cards[kShopCardSlots].sold);
  EXPECT_TRUE(run.shop_relics[0].sold);
  EXPECT_TRUE(run.shop_potions[0].sold);
}

// purchaseCard: getCardFromPool(rollRarity(), type of the card bought). The
// rarity is the shop's roll, which reads card_rarity_factor and does not move
// it, so replaying it on a copy of the generator gives the new card's rarity.
TEST(Courier, ABoughtClassCardIsReplacedByOneOfTheSameTypeAtTheShopsOdds) {
  for (uint64_t s = 0; s < 40; ++s) {
    for (int i = 0; i < kShopCardSlots; ++i) {
      RunState run = at_a_courier_shop(s);
      run.card_rarity_factor = 3;  // off its start, so the roll must read it
      const ShopItem bought = run.shop_cards[i];
      const CardType type = CARD_DATABASE.at(bought.card.card_id).type;
      std::mt19937 replay = run.floor_shop_rng;
      CardRarity rarity = run.roll_shop_card_rarity(replay);
      if (type == CardType::Power && rarity == CardRarity::Common) {
        rarity = CardRarity::Uncommon;
      }

      run.buy_card(i);

      ASSERT_EQ(run.master_deck.back().card_id, bought.card.card_id);
      const ShopItem& item = run.shop_cards[i];
      EXPECT_FALSE(item.sold) << "seed " << s << ", slot " << i;
      EXPECT_FALSE(item.on_sale) << "seed " << s << ", slot " << i;
      EXPECT_EQ(CARD_DATABASE.at(item.card.card_id).type, type)
          << "seed " << s << ", slot " << i;
      EXPECT_EQ(item.rarity, rarity) << "seed " << s << ", slot " << i;
      EXPECT_TRUE(in_class_pool(item.card.card_id, item.rarity))
          << "seed " << s << ", slot " << i;
      EXPECT_EQ(run.card_rarity_factor, 3);
    }
  }
}

// Rare when merchantRng.random() < 0.3, in either colorless slot.
TEST(Courier, ABoughtColorlessCardIsReplacedRareThirtyPercentOfRolls) {
  for (uint64_t s = 0; s < 60; ++s) {
    for (int i = kShopCardSlots; i < kShopCardSlots + 2; ++i) {
      RunState run = at_a_courier_shop(s);
      std::mt19937 replay = run.floor_shop_rng;
      const bool rare =
          std::uniform_real_distribution<float>(0.0f, 1.0f)(replay) < 0.3f;

      run.buy_card(i);

      const ShopItem& item = run.shop_cards[i];
      EXPECT_FALSE(item.sold);
      EXPECT_FALSE(item.on_sale);
      EXPECT_EQ(item.rarity, rare ? CardRarity::Rare : CardRarity::Uncommon)
          << "seed " << s << ", slot " << i;
      EXPECT_TRUE(in_pool(rare ? COLORLESS_RARE_POOL : COLORLESS_UNCOMMON_POOL,
                          item.card.card_id))
          << "seed " << s << ", slot " << i;
    }
  }
}

// setPrice over the whole jitter range: (int)(rarity price x [0.9, 1.1]
// x 1.2 if colorless x 0.8).
TEST(Courier, ARestockedCardIsPricedBySetPrice) {
  for (uint64_t s = 0; s < 60; ++s) {
    for (int i = 0; i < kShopCardSlots + 2; ++i) {
      RunState run = at_a_courier_shop(s);
      run.buy_card(i);
      const ShopItem& item = run.shop_cards[i];
      const bool colorless = i >= kShopCardSlots;
      const int base = kCardRarityPrices[static_cast<int>(item.rarity)];
      EXPECT_GE(item.price,
                restock_card_price_for(base, 0.9f, colorless, true, false))
          << "seed " << s << ", slot " << i;
      EXPECT_LE(item.price,
                restock_card_price_for(base, 1.1f, colorless, true, false))
          << "seed " << s << ", slot " << i;
    }
  }
}

// onPreviewObtainCard runs on the new card before setPrice: after the
// restock the Eggs have nothing left to upgrade on it.
TEST(Courier, ARestockedCardGoesThroughTheEggs) {
  int upgraded = 0;
  for (uint64_t s = 0; s < 20; ++s) {
    for (int i = 0; i < kShopCardSlots + 2; ++i) {
      RunState run = at_a_courier_shop(
          s, {RelicId::MoltenEgg, RelicId::ToxicEgg, RelicId::FrozenEgg});
      run.buy_card(i);
      Card again = run.shop_cards[i].card;
      run.apply_egg_upgrades(again);
      EXPECT_EQ(again.card_id, run.shop_cards[i].card.card_id)
          << "seed " << s << ", slot " << i;
      if (is_upgraded(again.card_id)) ++upgraded;
    }
  }
  EXPECT_GT(upgraded, 0) << "no restocked card was upgradable";
}

// StoreRelic.purchaseRelic: returnRandomRelicEnd(rollRelicTier()), whatever
// was bought, the Shop relic included. The pools are set by hand after the
// shop is stocked, to relics not on its shelf, so the back of every tier is
// known; the tier is the replayed roll.
TEST(Courier, ABoughtRelicIsReplacedFromTheBackOfTheRolledTiersPool) {
  for (uint64_t s = 0; s < 40; ++s) {
    for (int slot = 0; slot < 3; ++slot) {
      RunState run = at_a_courier_shop(s);
      std::map<RelicTier, RelicId> back;
      for (RelicTier tier : {RelicTier::Common, RelicTier::Uncommon,
                             RelicTier::Rare, RelicTier::Shop}) {
        std::vector<RelicId> pool;
        for (RelicId id : relic_pool(tier)) {
          bool on_shelf = false;
          for (const ShopRelic& offer : run.shop_relics) {
            if (offer.id == id) on_shelf = true;
          }
          if (!on_shelf && !run.has_relic(id) && run.relic_can_spawn(id)) {
            pool.push_back(id);
          }
        }
        ASSERT_GE(pool.size(), 2u);
        pool.erase(pool.begin(), pool.end() - 2);
        back[tier] = pool.back();
        run.relic_pools[static_cast<int>(tier)] = pool;
      }
      std::mt19937 replay = run.floor_shop_rng;
      const RelicTier tier = shop_relic_tier(replay);
      const RelicId bought = run.shop_relics[slot].id;

      run.buy_relic(slot);

      ASSERT_TRUE(run.has_relic(bought)) << "seed " << s << ", slot " << slot;
      const ShopRelic& offer = run.shop_relics[slot];
      EXPECT_FALSE(offer.sold) << "seed " << s << ", slot " << slot;
      EXPECT_EQ(offer.id, back[tier]) << "seed " << s << ", slot " << slot;
      EXPECT_EQ(run.relic_pools[static_cast<int>(tier)].size(), 1u);
      EXPECT_EQ(run.relic_pools[static_cast<int>(RelicTier::Shop)].size(), 2u)
          << "a restock never draws a Shop relic";
    }
  }
}

// getNewPrice: round(tier price x [0.95, 1.05]), then round(x 0.8).
TEST(Courier, ARestockedRelicIsPricedByGetNewPrice) {
  for (uint64_t s = 0; s < 60; ++s) {
    for (int slot = 0; slot < 3; ++slot) {
      RunState run = at_a_courier_shop(s);
      run.buy_relic(slot);
      const ShopRelic& relic = run.shop_relics[slot];
      ASSERT_FALSE(relic.sold);
      // The relic bought may have been Membership Card, which then prices
      // the restock too.
      const bool membership = run.has_relic(RelicId::MembershipCard);
      const auto [lo, hi] = wiki_relic_price_range(relic_tier(relic.id));
      EXPECT_GE(relic.price, shop_discount_for(lo, true, membership))
          << "seed " << s;
      EXPECT_LE(relic.price, shop_discount_for(hi, true, membership))
          << "seed " << s;
    }
  }
}

TEST(Courier, ARestockedPotionIsPricedByGetNewPrice) {
  for (uint64_t s = 0; s < 60; ++s) {
    for (int slot = 0; slot < 3; ++slot) {
      RunState run = at_a_courier_shop(s);
      run.buy_potion(slot);
      const ShopPotion& potion = run.shop_potions[slot];
      ASSERT_FALSE(potion.sold);
      ASSERT_EQ(run.potions.size(), 1u);
      const auto [lo, hi] = wiki_potion_price_range(potion_rarity(potion.id));
      EXPECT_GE(potion.price, shop_discount_for(lo, true, false)) << "seed " << s;
      EXPECT_LE(potion.price, shop_discount_for(hi, true, false)) << "seed " << s;
    }
  }
}

// Membership Card bought with The Courier held: the shelf halves first, then
// the restock is priced with both relics held.
TEST(Courier, MembershipCardBoughtWithItPricesItsRestockWithBoth) {
  for (uint64_t s = 0; s < 40; ++s) {
    RunState run = at_a_shop_selling_membership_card(s, {RelicId::TheCourier});
    run.buy_relic(2);
    const ShopRelic& offer = run.shop_relics[2];
    ASSERT_FALSE(offer.sold) << "seed " << s;
    const auto [lo, hi] = wiki_relic_price_range(relic_tier(offer.id));
    EXPECT_GE(offer.price, shop_discount_for(lo, true, true)) << "seed " << s;
    EXPECT_LE(offer.price, shop_discount_for(hi, true, true)) << "seed " << s;
  }
}

// The restocked potion is returnRandomPotion's, and the slot holds it unsold.
TEST(Courier, ABoughtPotionIsReplacedFromThePotionPools) {
  for (uint64_t s = 0; s < 40; ++s) {
    RunState run = at_a_courier_shop(s);
    run.buy_potion(1);
    ASSERT_EQ(run.potions.size(), 1u);
    const ShopPotion& offer = run.shop_potions[1];
    EXPECT_FALSE(offer.sold);
    const std::vector<PotionId>& pool = potion_pool(potion_rarity(offer.id));
    EXPECT_NE(std::find(pool.begin(), pool.end(), offer.id), pool.end());
  }
}

// A purchase the belt refuses restocks nothing.
TEST(Courier, ARefusedPotionPurchaseRestocksNothing) {
  RunState run = at_a_courier_shop(1);
  run.potion_slots = 0;
  const ShopPotion before = run.shop_potions[0];
  run.buy_potion(0);
  EXPECT_EQ(run.shop_potions[0].id, before.id);
  EXPECT_EQ(run.shop_potions[0].price, before.price);
  EXPECT_FALSE(run.shop_potions[0].sold);
}

// generate_shop stocks from the floor's shop generator, and each restock
// continues it (Rob C3): none replays numbers an earlier draw used.
TEST(Courier, RestocksContinueTheFloorsShopGenerator) {
  RunState run = at_a_courier_shop(1);
  ASSERT_EQ(run.floor_shop_rng_floor, run.floor);
  EXPECT_FALSE(run.floor_shop_rng ==
               make_stream(run.run_seed, RngStream::Shop,
                           static_cast<uint32_t>(run.floor)))
      << "the stocking drew from a copy";
  // The relic last, as in WithoutItABoughtSlotIsSold.
  std::mt19937 last = run.floor_shop_rng;
  run.buy_card(0);
  EXPECT_FALSE(run.floor_shop_rng == last) << "the card restock";
  last = run.floor_shop_rng;
  run.buy_potion(0);
  EXPECT_FALSE(run.floor_shop_rng == last) << "the potion restock";
  last = run.floor_shop_rng;
  run.buy_relic(0);
  EXPECT_FALSE(run.floor_shop_rng == last) << "the relic restock";
}

// Removal is a service, not stock: buying it restocks nothing.
TEST(Courier, RemovalIsNotRestocked) {
  RunState run = at_a_courier_shop(1);
  run.buy_card_removal(0);
  EXPECT_EQ(run.shop_remove_price, -1);
}

}  // namespace
}  // namespace minispire
