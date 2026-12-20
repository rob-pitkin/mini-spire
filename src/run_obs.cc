#include "run_obs.h"

#include <algorithm>

#include "run_loop.h"

namespace minispire {

RunScreenKind grid_kind(const PendingDeckChoice& choice) {
  switch (choice.purpose) {
    case DeckChoicePurpose::Bottle:
      return RunScreenKind::Bottle;
    case DeckChoicePurpose::Remove:
      return RunScreenKind::Remove;
    case DeckChoicePurpose::Transform:
      // A relic's transform is Astrolabe's, which upgrades what it makes;
      // Neow's and the events' do not (neow.md §5, events.md §3.3).
      return !choice.event && !choice.neow ? RunScreenKind::TransformAndUpgrade
                                           : RunScreenKind::Transform;
    case DeckChoicePurpose::Upgrade:
      return RunScreenKind::Upgrade;
    case DeckChoicePurpose::Offer:
      return RunScreenKind::Offer;
    case DeckChoicePurpose::Store:
      return RunScreenKind::Store;
    case DeckChoicePurpose::Duplicate:
      return RunScreenKind::Duplicate;
  }
  return RunScreenKind::Remove;
}

RelicIconContext run_relic_icon_context(const RunState& run) {
  RelicIconContext context;
  context.curses_in_deck = static_cast<int>(
      std::count_if(run.master_deck.begin(), run.master_deck.end(),
                    [](const Card& c) {
                      return CARD_DATABASE.at(c.card_id).type == CardType::Curse;
                    }));
  context.fought_in_this_room = run.fought_in_this_room;
  return context;
}

namespace {

static_assert(RunObs::kChoiceIndex + CombatEnv::kChoiceObsSize ==
                  CombatEnv::kPotionObsIndex,
              "the choice block is not where RunObs::kChoiceIndex says it is");

// One card in the choice block's slot format: occupied, card id, damage, cost
// column. Out of a fight the damage and cost are the printed ones.
void write_card_slot(const Card& card, float* slot) {
  slot[0] = 1.0f;
  slot[1] = static_cast<float>(static_cast<int>(card.card_id));
  slot[2] = static_cast<float>(CARD_DATABASE.at(card.card_id).damage);
  slot[3] = static_cast<float>(printed_cost_column(card.card_id));
}

float run_screen_kind(RunScreenKind kind) {
  return static_cast<float>(kNumChoiceKinds + static_cast<int>(kind));
}


// The choice block out of a fight (Rob O3): the run's card screen on top, a
// deck grid over a card reward, as the action mask has them (run-env.md §2.2).
void write_card_screen(const RunState& run, float* o) {
  float* slots = o + CombatEnv::kChoiceHeaderSize;
  float* staged = o + CombatEnv::kChoiceStagedOffset;
  if (run.has_pending_deck_choice()) {
    const PendingDeckChoice& choice = run.pending_deck_choices.front();
    o[0] = 1.0f;
    o[1] = run_screen_kind(grid_kind(choice));
    o[2] = RunObs::kMasterDeckPile;
    o[3] = static_cast<float>(static_cast<int>(CardId::None));  // no card opened it
    o[4] = choice.cancellable() ? 1.0f : 0.0f;
    o[7] = static_cast<float>(choice.picks -
                              static_cast<int>(choice.staged_uids.size()));
    const std::vector<CardId> candidates = run.deck_choice_candidates();
    for (std::size_t i = 0; i < candidates.size() && i < kNumOptionSlots; ++i) {
      write_card_slot(Card{candidates[i]},
                      slots + i * CombatEnv::kChoiceSlotStride);
    }
    for (int uid : choice.staged_uids) {
      for (const Card& card : run.master_deck) {
        if (card.uid == uid) staged[static_cast<int>(card.card_id)] += 1.0f;
      }
    }
    return;
  }
  if (!run.card_reward.empty()) {
    o[0] = 1.0f;
    o[1] = run_screen_kind(RunScreenKind::CardReward);
    o[2] = 4.0f;  // generated, as Discovery's are
    o[3] = static_cast<float>(static_cast<int>(CardId::None));
    o[4] = 1.0f;  // a reward can be skipped
    o[7] = 1.0f;
    for (std::size_t i = 0; i < run.card_reward.size(); ++i) {
      write_card_slot(run.card_reward[i],
                      slots + i * CombatEnv::kChoiceSlotStride);
    }
  }
}

// The prefix out of a fight (Rob O1): the top bar's HP, Max HP and gold in the
// player block, the belt, the relics, and the run's card screen in the choice
// block. The combat-only fields, enemies, piles and turn stay zero.
void write_prefix_out_of_combat(const RunState& run, float* o) {
  o[0] = static_cast<float>(run.hp);
  o[1] = static_cast<float>(run.max_hp);
  o[CombatEnv::kGoldSlot] = static_cast<float>(run.gold);
  for (PotionId p : run.potions) {
    o[CombatEnv::kPotionObsIndex + static_cast<int>(p)] += 1.0f;
  }
  o[CombatEnv::kPotionObsIndex + kNumPotions] =
      static_cast<float>(run.potion_slots);
  CombatEnv::write_relic_obs(run.relics, run_relic_icon_context(run), o);
  write_card_screen(run, o + RunObs::kChoiceIndex);
}

void write_event_params(const RunState& run, float* o) {
  const EventState& e = run.event;
  // Every event that sets them states them in an option (begin_event).
  o[0] = static_cast<float>(e.hp_amount);
  o[1] = static_cast<float>(e.hp_amount2);
  switch (e.id) {
    case EventId::DeadAdventurer:
      o[2] = static_cast<float>(e.attempts);
      o[7 + static_cast<int>(e.elite)] = 1.0f;
      break;
    case EventId::WorldOfGoop:
      o[3] = static_cast<float>(e.gold_amount);
      break;
    case EventId::WeMeetAgain:
      o[4] = static_cast<float>(e.gold_amount);
      break;
    case EventId::ScrapOoze:
      o[5] = static_cast<float>(kScrapOozeDamage +
                                e.attempts * kScrapOozeDamageStep);
      o[6] = static_cast<float>(kScrapOozeChance +
                                e.attempts * kScrapOozeChanceStep);
      break;
    default:
      break;
  }
}

void write_map(const RunState& run, float* o) {
  const int rows = std::min(static_cast<int>(run.map.size()), kMapHeight);
  for (int r = 0; r < rows; ++r) {
    const int columns =
        std::min(static_cast<int>(run.map[r].size()), kMapWidth);
    for (int c = 0; c < columns; ++c) {
      const MapNode& node = run.map[r][c];
      const int position = r * kMapWidth + c;
      o[RunObs::kMapTypesIndex + position * kNumRoomTypes + static_cast<int>(node.room)] = 1.0f;
      for (const MapEdge& edge : node.edges) {
        const int slot = edge.dst_x - c + 1;  // c-1, c, c+1
        if (slot >= 0 && slot < 3) {
          o[RunObs::kMapEdgesIndex + position * 3 + slot] = 1.0f;
        }
      }
    }
  }
  for (int r = 0; r < static_cast<int>(run.path.size()) && r < kMapHeight; ++r) {
    o[RunObs::kMapVisitedIndex + r * kMapWidth + run.path[r]] = 1.0f;
  }
  if (run.floor >= 1 && run.column >= 0 && run.column < kMapWidth) {
    o[RunObs::kMapColumnIndex + run.column] = 1.0f;
  }
}

void write_shop(const RunState& run, float* o) {
  auto offer = [](float& slot, int price) {
    const float value = static_cast<float>(price + 1);
    if (slot == 0.0f || value < slot) slot = value;  // the cheapest copy
  };
  for (const ShopItem& item : run.shop_cards) {
    if (!item.sold) {
      offer(o[RunObs::kShopCardsIndex + static_cast<int>(item.card.card_id)],
            item.price);
    }
  }
  for (const ShopRelic& relic : run.shop_relics) {
    if (!relic.sold) {
      offer(o[RunObs::kShopRelicsIndex + static_cast<int>(relic.id)],
            relic.price);
    }
  }
  for (const ShopPotion& potion : run.shop_potions) {
    if (!potion.sold) {
      offer(o[RunObs::kShopPotionsIndex + static_cast<int>(potion.id)],
            potion.price);
    }
  }
}

}  // namespace

std::array<float, RunObs::kSize> RunObs::scale() {
  std::array<float, kSize> s;
  s.fill(1.0f);  // one-hots, multi-hots and flags
  const std::array<float, CombatEnv::kObsSize> prefix = CombatEnv::obs_scale();
  std::copy(prefix.begin(), prefix.end(), s.begin());
  auto set = [&s](int first, int count, float value) {
    std::fill(s.begin() + first, s.begin() + first + count, value);
  };
  s[kScalarsIndex + 0] = 15.0f;   // floor
  s[kScalarsIndex + 1] = 200.0f;  // removal price
  const int e = kEventParamsIndex;
  s[e + 0] = 100.0f;  // HP amounts
  s[e + 1] = 100.0f;
  s[e + 2] = 3.0f;    // Dead Adventurer's searches
  s[e + 3] = 100.0f;  // gold
  s[e + 4] = 100.0f;
  s[e + 5] = 10.0f;   // Scrap Ooze's damage
  s[e + 6] = 100.0f;  // and chance, a percent
  set(kMasterDeckIndex, kNumCardTypes, 10.0f);  // bottled copies stay 1
  for (int i = 0; i < kMaxQueuedRewards * kMaxRewardCards; ++i) {
    const int slot = kQueuedRewardsIndex + i * CombatEnv::kChoiceSlotStride;
    s[slot + 1] = static_cast<float>(kNumCardTypes);
    s[slot + 2] = 50.0f;
    s[slot + 3] = static_cast<float>(kMaxCardCost);
  }
  set(kShopCardsIndex, kNumCardTypes + kNumRelics + kNumPotions, 300.0f);
  set(kPotionRewardsIndex, kNumPotions, 5.0f);
  return s;
}

void RunObs::write(const RunState& run, float* o) {
  std::fill(o, o + kSize, 0.0f);

  // --- the prefix ---
  if (run.phase == Phase::Combat) {
    CombatEnv::write_obs(run.combat, o);
  } else {
    write_prefix_out_of_combat(run, o);
  }

  // --- phase and scalars ---
  o[kPhaseIndex + static_cast<int>(run.phase)] = 1.0f;
  o[kScalarsIndex + 0] = static_cast<float>(run.floor);
  if (run.phase == Phase::Shop) {
    o[kScalarsIndex + 1] = static_cast<float>(std::max(run.shop_remove_price, 0));
    o[kScalarsIndex + 2] = run.shop_remove_price < 0 ? 1.0f : 0.0f;
  }

  // --- the event ---
  const bool in_event = run.phase == Phase::Event && run.event.active;
  if (in_event) {
    write_event_params(run, o + kEventParamsIndex);
    o[kEventIndex + static_cast<int>(run.event.id)] = 1.0f;
    // Its options, while its screen is the one on top.
    if (!run.has_pending_deck_choice() && run.card_reward.empty() &&
        run.pending_potion_rewards.empty()) {
      for (EventOption option : run.event_options()) {
        o[kEventOptionsIndex + static_cast<int>(option)] = 1.0f;
      }
    }
  }

  // --- the deck ---
  for (const Card& card : run.master_deck) {
    o[kMasterDeckIndex + static_cast<int>(card.card_id)] += 1.0f;
    if (card.bottle != Bottle::None) {
      o[kBottledIndex + static_cast<int>(card.card_id)] += 1.0f;
    }
  }

  write_map(run, o);

  // --- the queued card rewards ---
  for (int q = 0; q < kMaxQueuedRewards &&
                  q < static_cast<int>(run.queued_card_rewards.size());
       ++q) {
    const std::vector<Card>& reward = run.queued_card_rewards[q];
    for (int k = 0; k < kMaxRewardCards && k < static_cast<int>(reward.size());
         ++k) {
      write_card_slot(reward[k],
                      o + kQueuedRewardsIndex +
                          (q * kMaxRewardCards + k) * CombatEnv::kChoiceSlotStride);
    }
  }

  if (run.phase == Phase::Shop) write_shop(run, o);

  for (PotionId p : run.pending_potion_rewards) {
    o[kPotionRewardsIndex + static_cast<int>(p)] += 1.0f;
  }

  if (run.phase == Phase::Neow) {
    for (const NeowBlessing& b : run.neow_blessings) {
      o[kNeowIndex + static_cast<int>(b.bonus)] = 1.0f;
      if (b.drawback != NeowDrawback::None) {
        o[kNeowIndex + kNumNeowBonuses + static_cast<int>(b.drawback) - 1] =
            1.0f;
      }
    }
  }

  if (run.closed_chest) {
    o[kChestIndex + static_cast<int>(*run.closed_chest)] = 1.0f;
  }

  o[kBossIndex + static_cast<int>(run.boss)] = 1.0f;
}

}  // namespace minispire
