#include "run_loop.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>

#include "event.h"
#include "neow.h"
#include "potion.h"
#include "turn_loop.h"

namespace minispire {

int printed_cost_column(CardId id) {
  const CardData& data = CARD_DATABASE.at(id);
  if (data.cost == kXCost || data.unplayable) return 0;
  assert(data.cost >= 0 && data.cost <= kMaxCardCost &&
         "a printed cost outside the action space's cost columns");
  return data.cost;
}

namespace {

// What is on top of the run, which decides what can be done (run-env.md
// §2.2). Only the top screen's actions are live.
enum class Screen {
  Over,    // the run has ended
  Combat,  // a fight: the combat engine's own mask
  Grid,    // a deck choice, over everything below it
  Reward,  // a card reward or waiting potion rewards, over the room
  Room,    // the room's own menu
};

Screen top_screen(const RunState& run) {
  if (run.is_terminal()) return Screen::Over;
  if (run.phase == Phase::Combat) return Screen::Combat;
  if (run.has_pending_deck_choice()) return Screen::Grid;
  if (!run.card_reward.empty() || !run.pending_potion_rewards.empty()) {
    return Screen::Reward;
  }
  return Screen::Room;
}

int card_select(CardId id) {
  return encode_action(ActionBlock::CardSelect, static_cast<int>(id), 0,
                       printed_cost_column(id));
}

void add_unique(std::vector<int>& out, int action) {
  if (std::find(out.begin(), out.end(), action) == out.end()) {
    out.push_back(action);
  }
}

// obtain_potion's test: Sozu takes no potion, and a full belt takes none.
bool can_take_a_potion(const RunState& run) {
  return !run.has_relic(RelicId::Sozu) &&
         static_cast<int>(run.potions.size()) < run.potion_slots;
}

// The three potions whose canUse holds out of combat (drink_potion).
bool drinkable_out_of_combat(PotionId id) {
  return id == PotionId::BloodPotion || id == PotionId::FruitJuice ||
         id == PotionId::EntropicBrew;
}

// The potion belt, beside a reward screen or a room. Not under a grid:
// drink_potion and discard_potion refuse while a deck choice is open.
void add_belt_actions(const RunState& run, std::vector<int>& out) {
  if (run.potions_locked()) return;
  for (PotionId id : run.potions) {
    add_unique(out, encode_action(ActionBlock::PotionDiscard,
                                  static_cast<int>(id)));
    if (drinkable_out_of_combat(id)) {
      add_unique(out, encode_action(ActionBlock::PotionUse,
                                    static_cast<int>(id), 0));
    }
  }
}

void add_reward_actions(const RunState& run, std::vector<int>& out) {
  for (const Card& card : run.card_reward) add_unique(out, card_select(card.card_id));
  if (!run.card_reward.empty() && run.has_relic(RelicId::SingingBowl)) {
    out.push_back(encode_action(ActionBlock::TakeMaxHp));
  }
  // Claimed only into a free slot (Rob, R1); discarding makes one.
  if (can_take_a_potion(run)) {
    for (PotionId id : run.pending_potion_rewards) {
      add_unique(out, encode_action(ActionBlock::PotionSelect,
                                    static_cast<int>(id)));
    }
  }
  // Skip the card reward, or proceed past the potions (run_apply_action).
  out.push_back(encode_action(ActionBlock::Decline));
}

void add_shop_actions(const RunState& run, std::vector<int>& out) {
  for (const ShopItem& item : run.shop_cards) {
    if (!item.sold && run.gold >= item.price) {
      add_unique(out, card_select(item.card.card_id));
    }
  }
  for (const ShopRelic& relic : run.shop_relics) {
    // obtain_relic refuses a relic already held, which buy_relic passes on.
    if (!relic.sold && run.gold >= relic.price && !run.has_relic(relic.id)) {
      out.push_back(encode_action(ActionBlock::RelicSelect,
                                  static_cast<int>(relic.id)));
    }
  }
  if (can_take_a_potion(run)) {
    for (const ShopPotion& potion : run.shop_potions) {
      if (!potion.sold && run.gold >= potion.price) {
        add_unique(out, encode_action(ActionBlock::PotionSelect,
                                      static_cast<int>(potion.id)));
      }
    }
  }
  if (run.can_open_card_removal()) {
    out.push_back(encode_action(ActionBlock::Purpose, 0));
  }
  out.push_back(encode_action(ActionBlock::Decline));  // leave
}

void add_room_actions(const RunState& run, std::vector<int>& out) {
  switch (run.phase) {
    case Phase::Neow:
      for (const NeowBlessing& b : run.neow_blessings) {
        out.push_back(encode_action(ActionBlock::NeowBlessing,
                                    static_cast<int>(b.bonus)));
      }
      break;
    case Phase::Map:
      // The next floor is the map's row `floor`: floor f stands on row f - 1.
      for (int column : run.available_paths()) {
        out.push_back(encode_action(ActionBlock::Map,
                                    run.floor * kMapWidth + column));
      }
      break;
    case Phase::Shop:
      add_shop_actions(run, out);
      break;
    case Phase::Rest: {
      const std::vector<RestOption> options = run.rest_options();
      for (RestOption option : options) {
        out.push_back(encode_action(ActionBlock::RestOption,
                                    static_cast<int>(option)));
      }
      // CampfireUI: nothing usable, so the room is complete (leave_campfire).
      if (options.empty()) out.push_back(encode_action(ActionBlock::Decline));
      break;
    }
    case Phase::Event:
      for (EventOption option : run.event_options()) {
        out.push_back(encode_action(ActionBlock::EventOption,
                                    static_cast<int>(option)));
      }
      break;
    case Phase::Treasure:
      if (run.closed_chest) {
        out.push_back(encode_action(ActionBlock::OpenChest));
        out.push_back(encode_action(ActionBlock::Decline));
      }
      break;
    case Phase::Combat:
    case Phase::Reward:
      break;  // a fight is its own screen; a reward screen covers the room
  }
}

int potion_index(const std::vector<PotionId>& potions, PotionId id) {
  const auto it = std::find(potions.begin(), potions.end(), id);
  return it == potions.end() ? -1 : static_cast<int>(it - potions.begin());
}

int card_reward_index(const RunState& run, CardId id) {
  for (int i = 0; i < static_cast<int>(run.card_reward.size()); ++i) {
    if (run.card_reward[i].card_id == id) return i;
  }
  return -1;
}

// The cheapest unsold, affordable slot selling `id` (Rob, R4): The Courier's
// restock can put one card or potion on the shelf twice. Ties go to the
// first.
int cheapest_shop_card(const RunState& run, CardId id) {
  int pick = -1;
  for (int i = 0; i < static_cast<int>(run.shop_cards.size()); ++i) {
    const ShopItem& item = run.shop_cards[i];
    if (item.sold || item.card.card_id != id || run.gold < item.price) continue;
    if (pick < 0 || item.price < run.shop_cards[pick].price) pick = i;
  }
  return pick;
}

int cheapest_shop_potion(const RunState& run, PotionId id) {
  int pick = -1;
  for (int i = 0; i < static_cast<int>(run.shop_potions.size()); ++i) {
    const ShopPotion& potion = run.shop_potions[i];
    if (potion.sold || potion.id != id || run.gold < potion.price) continue;
    if (pick < 0 || potion.price < run.shop_potions[pick].price) pick = i;
  }
  return pick;
}

int shop_relic_index(const RunState& run, RelicId id) {
  for (int i = 0; i < static_cast<int>(run.shop_relics.size()); ++i) {
    if (!run.shop_relics[i].sold && run.shop_relics[i].id == id) return i;
  }
  return -1;
}

bool apply_rest_option(RunState& run, RestOption option) {
  switch (option) {
    case RestOption::Rest:
      return run.rest_heal();
    case RestOption::Smith:
      return run.open_smith();
    case RestOption::Lift:
      return run.rest_lift();
    case RestOption::Toke:
      return run.open_toke();
    case RestOption::Dig:
      return run.rest_dig();
  }
  return false;
}

bool apply_decline(RunState& run, Screen screen) {
  switch (screen) {
    case Screen::Grid:
      return run.cancel_deck_choice();
    case Screen::Reward:
      // A card reward is skipped. With only potions waiting it is Proceed:
      // in a shop (Cauldron) the screen closes over the shelves, and
      // anywhere else the room is left, as skip_card_reward does.
      if (run.card_reward.empty() && run.phase == Phase::Shop) {
        return run.close_potion_rewards();
      }
      return run.skip_card_reward();
    case Screen::Room:
      switch (run.phase) {
        case Phase::Shop:
          return run.leave_shop();
        case Phase::Rest:
          return run.leave_campfire();
        case Phase::Treasure:
          return run.leave_chest_closed();
        default:
          return false;
      }
    case Screen::Over:
    case Screen::Combat:
      return false;
  }
  return false;
}

}  // namespace

std::vector<int> run_legal_actions(const RunState& run) {
  std::vector<int> out;
  switch (top_screen(run)) {
    case Screen::Over:
      return out;
    case Screen::Combat: {
      const std::vector<bool> mask = valid_actions(run.combat);
      for (int a = 0; a < kTotalActions; ++a) {
        if (mask[a]) out.push_back(a);
      }
      return out;
    }
    case Screen::Grid:
      for (CardId id : run.deck_choice_candidates()) {
        out.push_back(card_select(id));
      }
      if (run.pending_deck_choices.front().cancellable()) {
        out.push_back(encode_action(ActionBlock::Decline));
      }
      break;
    case Screen::Reward:
      add_reward_actions(run, out);
      add_belt_actions(run, out);
      break;
    case Screen::Room:
      add_room_actions(run, out);
      add_belt_actions(run, out);
      break;
  }
  std::sort(out.begin(), out.end());
  return out;
}

void write_run_valid_actions(const RunState& run, uint8_t* out) {
  if (top_screen(run) == Screen::Combat) {
    write_valid_actions(run.combat, out);
    return;
  }
  std::memset(out, 0, kTotalActions);
  for (int a : run_legal_actions(run)) out[a] = 1;
}

std::vector<bool> run_valid_actions(const RunState& run) {
  std::array<uint8_t, kTotalActions> bytes{};
  write_run_valid_actions(run, bytes.data());
  return std::vector<bool>(bytes.begin(), bytes.end());
}

bool run_apply_action(RunState& run, int action) {
  if (action < 0 || action >= kTotalActions) return false;
  const Screen screen = top_screen(run);

  if (screen == Screen::Combat) {
    if (!apply_action(run.combat, action)) return false;
    if (run.combat.outcome != Outcome::InProgress) run.end_combat();
    return true;
  }

  const std::vector<int> legal = run_legal_actions(run);
  if (!std::binary_search(legal.begin(), legal.end(), action)) return false;

  const DecodedAction d = decode_action(action);
  switch (d.block) {
    case ActionBlock::CardSelect:
      if (screen == Screen::Grid) return run.resolve_deck_choice(d.card());
      if (screen == Screen::Reward) {
        return run.take_card_reward(card_reward_index(run, d.card()));
      }
      return run.buy_card(cheapest_shop_card(run, d.card()));
    case ActionBlock::PotionSelect: {
      const PotionId id = static_cast<PotionId>(d.entity);
      if (screen == Screen::Reward) {
        return run.take_potion_reward(
            potion_index(run.pending_potion_rewards, id));
      }
      return run.buy_potion(cheapest_shop_potion(run, id));
    }
    case ActionBlock::RelicSelect:
      return run.buy_relic(shop_relic_index(run, static_cast<RelicId>(d.entity)));
    case ActionBlock::TakeMaxHp:
      return run.take_max_hp_instead();
    case ActionBlock::Purpose:
      return run.open_card_removal();
    case ActionBlock::Decline:
      return apply_decline(run, screen);
    case ActionBlock::Map:
      return run.choose_path(d.entity % kMapWidth);
    case ActionBlock::NeowBlessing:
      return run.choose_neow_blessing(static_cast<NeowBonus>(d.entity));
    case ActionBlock::RestOption:
      return apply_rest_option(run, static_cast<RestOption>(d.entity));
    case ActionBlock::EventOption:
      return run.choose_event_option(static_cast<EventOption>(d.entity));
    case ActionBlock::OpenChest:
      return run.open_treasure_chest();
    case ActionBlock::PotionUse:
      return run.drink_potion(
          potion_index(run.potions, static_cast<PotionId>(d.entity)));
    case ActionBlock::PotionDiscard:
      return run.discard_potion(
          potion_index(run.potions, static_cast<PotionId>(d.entity)));
    case ActionBlock::Combat:
    case ActionBlock::EndTurn:
      return false;  // only in a fight, handled above
  }
  return false;
}

}  // namespace minispire
