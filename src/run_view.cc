#include "run_view.h"

#include <cstdint>
#include <utility>

#include "combat_view.h"
#include "turn_loop.h"

namespace minispire {
namespace {

// The run's mask, read once per view: every button's action is checked
// against it, so a view never offers what the run refuses.
class Legal {
 public:
  explicit Legal(const RunState& run) : mask_(kTotalActions) {
    write_run_valid_actions(run, mask_.data());
  }
  // `action` if it is legal now, else -1.
  int operator()(int action) const { return mask_[action] ? action : -1; }
  const uint8_t* mask() const { return mask_.data(); }

 private:
  std::vector<uint8_t> mask_;
};

int card_select(CardId id) {
  return encode_action(ActionBlock::CardSelect, static_cast<int>(id), 0,
                       printed_cost_column(id));
}

std::vector<RelicSlotView> relic_slots(const std::vector<HeldRelic>& relics,
                                       const RelicIconContext& context) {
  std::vector<RelicSlotView> out;
  for (const HeldRelic& relic : relics) {
    out.push_back(RelicSlotView{relic.id, relic_icon(relic, context)});
  }
  return out;
}

HeaderView header(const RunState& run, const Legal& legal) {
  HeaderView h;
  h.floor = run.floor;
  h.final_floor = run.final_floor;
  h.boss = run.boss;
  if (run.phase == Phase::Combat) {
    // The fight owns these while it lasts (v2-spec §3): the prefix of the
    // observation reads them from run.combat too.
    const CombatState& fight = run.combat;
    h.hp = fight.character.hp;
    h.max_hp = fight.character.max_hp;
    h.gold = fight.gold;
    h.potion_slots = fight.potion_slots;
    h.potions = belt_view(fight.potions, legal.mask());
    h.relics = relic_slots(fight.relics, combat_relic_icon_context(fight));
  } else {
    h.hp = run.hp;
    h.max_hp = run.max_hp;
    h.gold = run.gold;
    h.potion_slots = run.potion_slots;
    h.potions = belt_view(run.potions, legal.mask());
    h.relics = relic_slots(run.relics, run_relic_icon_context(run));
  }
  // The master deck is the run's in a fight too; the bottle marks live there.
  for (RelicSlotView& slot : h.relics) {
    const Bottle bottle = bottle_of(slot.id);
    if (bottle == Bottle::None) continue;
    for (const Card& card : run.master_deck) {
      if (card.bottle == bottle) slot.bottled = card.card_id;
    }
  }
  return h;
}

MapView map_view(const RunState& run, const Legal& legal) {
  MapView m;
  m.floor = run.floor;
  m.column = run.column;
  m.boss = run.boss;
  const bool choosing =
      run_screen(run) == RunScreen::Room && run.phase == Phase::Map;
  for (int y = 0; y < static_cast<int>(run.map.size()); ++y) {
    for (int x = 0; x < static_cast<int>(run.map[y].size()); ++x) {
      const MapNode& node = run.map[y][x];
      if (!node.is_room()) continue;
      MapNodeView v;
      v.x = x;
      v.y = y;
      v.room = node.room;
      for (const MapEdge& edge : node.edges) {
        if (edge.dst_y == y + 1) v.next_columns.push_back(edge.dst_x);
      }
      // path[f - 1] is floor f's column, and floor f stands on row f - 1.
      v.visited = y < static_cast<int>(run.path.size()) && run.path[y] == x;
      // The next floor is row `floor` (add_room_actions).
      if (choosing && y == run.floor) {
        v.action = legal(encode_action(ActionBlock::Map, y * kMapWidth + x));
      }
      m.nodes.push_back(v);
    }
  }
  return m;
}

RewardView reward_view(const RunState& run, const Legal& legal) {
  RewardView r;
  for (const Card& card : run.card_reward) {
    r.cards.push_back(
        CardOptionView{card.card_id, legal(card_select(card.card_id))});
  }
  r.take_max_hp_action = legal(encode_action(ActionBlock::TakeMaxHp));
  for (PotionId id : run.pending_potion_rewards) {
    r.potions.push_back(PotionOptionView{
        id,
        legal(encode_action(ActionBlock::PotionSelect, static_cast<int>(id)))});
  }
  r.more_card_rewards = static_cast<int>(run.queued_card_rewards.size());
  r.decline_action = legal(encode_action(ActionBlock::Decline));
  return r;
}

ShopView shop_view(const RunState& run, const Legal& legal) {
  ShopView s;
  for (int i = 0; i < static_cast<int>(run.shop_cards.size()); ++i) {
    const ShopItem& item = run.shop_cards[i];
    ShopCardView v;
    v.card = item.card.card_id;
    v.rarity = item.rarity;
    v.price = item.price;
    v.sold = item.sold;
    v.on_sale = item.on_sale;
    v.action = item.sold ? -1 : legal(card_select(item.card.card_id));
    v.buys_this = v.action >= 0 && cheapest_shop_card(run, v.card) == i;
    s.cards.push_back(v);
  }
  for (const ShopRelic& relic : run.shop_relics) {
    ShopRelicView v;
    v.id = relic.id;
    v.price = relic.price;
    v.sold = relic.sold;
    v.action = relic.sold ? -1
                          : legal(encode_action(ActionBlock::RelicSelect,
                                                static_cast<int>(relic.id)));
    s.relics.push_back(v);
  }
  for (int i = 0; i < static_cast<int>(run.shop_potions.size()); ++i) {
    const ShopPotion& potion = run.shop_potions[i];
    ShopPotionView v;
    v.id = potion.id;
    v.price = potion.price;
    v.sold = potion.sold;
    v.action = potion.sold ? -1
                           : legal(encode_action(ActionBlock::PotionSelect,
                                                 static_cast<int>(potion.id)));
    v.buys_this = v.action >= 0 && cheapest_shop_potion(run, v.id) == i;
    s.potions.push_back(v);
  }
  // As the observation has them: a negative price is the used sentinel.
  s.removal_price = run.shop_remove_price < 0 ? 0 : run.shop_remove_price;
  s.removal_used = run.shop_remove_price < 0;
  s.removal_action = legal(encode_action(ActionBlock::Purpose, 0));
  s.leave_action = legal(encode_action(ActionBlock::Decline));
  return s;
}

RestView rest_view(const RunState& run, const Legal& legal) {
  RestView r;
  for (RestOption option : run.campfire_buttons()) {
    RestOptionView v;
    v.option = option;
    v.unusable = run.rest_unusable(option);
    if (option == RestOption::Rest) {
      v.heal_amount = rest_heal_amount(run.max_hp);
      v.regal_pillow_heal =
          run.has_relic(RelicId::RegalPillow) ? kRegalPillowHeal : 0;
    }
    v.action =
        legal(encode_action(ActionBlock::RestOption, static_cast<int>(option)));
    r.options.push_back(v);
  }
  r.leave_action = legal(encode_action(ActionBlock::Decline));
  return r;
}

// Every option the event's current screen shows, available or not. Option
// ids are grouped by event in the order StS shows them (event.h); Golden
// Idol's two screens use disjoint ids.
std::vector<EventOption> screen_options(EventId id, int screen) {
  if (id == EventId::GoldenIdol) {
    if (screen == 0)
      return {EventOption::GoldenIdolTake, EventOption::GoldenIdolLeave};
    return {EventOption::GoldenIdolOutrun, EventOption::GoldenIdolSmash,
            EventOption::GoldenIdolHide};
  }
  std::vector<EventOption> out;
  for (int i = 0; i < kNumEventOptionIds; ++i) {
    const EventOption option = static_cast<EventOption>(i);
    if (event_of(option) == id) out.push_back(option);
  }
  return out;
}

// The numbers `option`'s button states, in the order of its text's "{}":
// the ones the option applies (RunState::choose_event_option reads the
// same fields), or, for the two that repeat, what the next attempt costs and
// risks.
std::pair<int, int> event_option_amounts(const EventState& e,
                                         EventOption option) {
  using O = EventOption;
  switch (option) {
    case O::BigFishBanana:      // heal
    case O::ClericHeal:         // heal
    case O::GoldenIdolSmash:    // damage
    case O::MushroomsEat:       // heal
    case O::ShiningLightEnter:  // damage
    case O::FaceTraderTouch:    // damage
      return {e.hp_amount, 0};
    case O::GoldenIdolHide:  // Max HP
      return {e.hp_amount2, 0};
    case O::GoopLeave:            // gold lost
    case O::WeMeetAgainGiveGold:  // gold given
      return {e.gold_amount, 0};
    case O::DeadAdventurerSearch:
      return {dead_adventurer_chance(e.attempts), 0};
    case O::ScrapOozeReachIn:
      return {scrap_ooze_damage(e.attempts), scrap_ooze_chance(e.attempts)};
    default:
      return {0, 0};
  }
}

EventView event_view(const RunState& run, const Legal& legal) {
  const EventState& e = run.event;
  EventView v;
  v.id = e.id;
  v.screen = e.screen;
  v.hp_amount = e.hp_amount;
  v.hp_amount2 = e.hp_amount2;
  v.gold_amount = e.gold_amount;
  v.attempts = e.attempts;
  if (e.id == EventId::WeMeetAgain) {
    if (e.potion_index >= 0 &&
        e.potion_index < static_cast<int>(run.potions.size())) {
      v.offered_potion = run.potions[e.potion_index];
    }
    for (const Card& card : run.master_deck) {
      if (card.uid == e.card_uid) v.offered_card = card.card_id;
    }
  }
  if (e.id == EventId::NoteForYourself) v.offered_card = kNoteForYourselfCard;
  if (e.id == EventId::DeadAdventurer) v.elite = e.elite;
  for (EventOption option : screen_options(e.id, e.screen)) {
    const auto [amount, amount2] = event_option_amounts(e, option);
    v.options.push_back(
        EventOptionView{option,
                        legal(encode_action(ActionBlock::EventOption,
                                            static_cast<int>(option))),
                        amount, amount2});
  }
  return v;
}

GridView grid_view(const RunState& run, const Legal& legal) {
  const PendingDeckChoice& choice = run.pending_deck_choices.front();
  GridView g;
  g.kind = grid_kind(choice);
  g.event = choice.event;
  g.neow = choice.neow;
  g.service = choice.service;
  if (!choice.event && !choice.neow &&
      choice.service == DeckChoiceService::None) {
    g.relic = choice.relic;
  }
  g.picks = choice.picks;
  for (int uid : choice.staged_uids) {
    for (const Card& card : run.master_deck) {
      if (card.uid == uid) g.staged.push_back(card.card_id);
    }
  }
  for (CardId id : run.deck_choice_candidates()) {
    g.candidates.push_back(CardOptionView{id, legal(card_select(id))});
  }
  g.cancel_action = legal(encode_action(ActionBlock::Decline));
  return g;
}

// A blessing with its button's numbers (Q14), worked out as
// choose_neow_blessing works them: hp_bonus from Max HP before the drawback,
// and the damage from HP. Nothing changes either between the roll and the
// choice, so the numbers shown are the ones applied.
NeowOptionView neow_option(const RunState& run, const NeowBlessing& b,
                           const Legal& legal) {
  NeowOptionView o;
  o.bonus = b.bonus;
  o.drawback = b.drawback;
  const int hp_bonus = neow_hp_bonus(run.max_hp);
  if (b.bonus == NeowBonus::MaxHp) o.bonus_amount = hp_bonus;
  if (b.bonus == NeowBonus::LargeMaxHp) o.bonus_amount = 2 * hp_bonus;
  if (b.drawback == NeowDrawback::LoseMaxHp) o.drawback_amount = hp_bonus;
  if (b.drawback == NeowDrawback::TakeDamage) {
    o.drawback_amount = neow_damage(run.hp);
  }
  o.action = legal(
      encode_action(ActionBlock::NeowBlessing, static_cast<int>(b.bonus)));
  return o;
}

}  // namespace

RunView run_view(const RunState& run) {
  const Legal legal(run);
  RunView v;
  v.screen = run_screen(run);
  v.phase = run.phase;
  v.outcome = run.outcome;
  v.header = header(run, legal);
  v.map = map_view(run, legal);
  for (const Card& card : run.master_deck) {
    v.deck.push_back(DeckCardView{card.card_id, card.bottle != Bottle::None});
  }
  // A `?` that stays a `?` is an event (enter_room), and `run.event` is the
  // room's until the next room resets it. The one `?` with no event, every
  // list exhausted, is not reachable in an act: a path has at most 12 `?`
  // floors and the lists hold 25 events.
  if (run.current_room == RoomType::Unknown) v.room_event = run.event.id;
  switch (v.screen) {
    case RunScreen::Grid:
      v.grid = grid_view(run, legal);
      break;
    case RunScreen::Reward:
      v.reward = reward_view(run, legal);
      break;
    case RunScreen::Room:
      switch (run.phase) {
        case Phase::Neow:
          v.neow = NeowView{};
          for (const NeowBlessing& b : run.neow_blessings) {
            v.neow->options.push_back(neow_option(run, b, legal));
          }
          break;
        case Phase::Shop:
          v.shop = shop_view(run, legal);
          break;
        case Phase::Rest:
          v.rest = rest_view(run, legal);
          break;
        case Phase::Event:
          if (run.event.active) v.event = event_view(run, legal);
          break;
        case Phase::Treasure:
          if (run.closed_chest) {
            v.chest = ChestView{*run.closed_chest,
                                legal(encode_action(ActionBlock::OpenChest)),
                                legal(encode_action(ActionBlock::Decline))};
          }
          break;
        case Phase::Map:  // the map is always built
        case Phase::Combat:
        case Phase::Reward:
          break;
      }
      break;
    case RunScreen::Combat:  // the fight screen reads run.combat
    case RunScreen::Over:
      break;
  }
  return v;
}

namespace {

struct RestOptionText {
  RestOption option;
  const char* text;
};

struct RestUnusableText {
  RestUnusable reason;
  const char* text;
};

// Keyed rows, as Neow's: a row out of order names the wrong id visibly.
constexpr RestOptionText kRestOptionTexts[] = {
#include "rest_option_descriptions.inc"  // NOLINT
};

constexpr RestUnusableText kRestUnusableTexts[] = {
#include "rest_unusable_descriptions.inc"  // NOLINT
};

struct EventOptionText {
  EventOption option;
  const char* label;
  const char* text;
  const char* locked;
};

constexpr EventOptionText kEventOptionTexts[] = {
#include "event_option_descriptions.inc"  // NOLINT
};

const EventOptionText* event_option_text(EventOption option) {
  for (const EventOptionText& row : kEventOptionTexts) {
    if (row.option == option) return &row;
  }
  return nullptr;
}

}  // namespace

const char* rest_option_description(RestOption option) {
  for (const RestOptionText& row : kRestOptionTexts) {
    if (row.option == option) return row.text;
  }
  return "";
}

const char* rest_unusable_description(RestUnusable reason) {
  for (const RestUnusableText& row : kRestUnusableTexts) {
    if (row.reason == reason) return row.text;
  }
  return "";
}

const char* event_option_label(EventOption option) {
  const EventOptionText* row = event_option_text(option);
  return row ? row->label : "";
}

const char* event_option_description(EventOption option) {
  const EventOptionText* row = event_option_text(option);
  return row ? row->text : "";
}

const char* event_option_locked(EventOption option) {
  const EventOptionText* row = event_option_text(option);
  return row ? row->locked : "";
}

}  // namespace minispire
