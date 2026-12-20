#pragma once

// What each screen of a run shows a human, with the action each button takes
// (docs/design/run-tui.md §4.1). Built for the TUI, never per training step.
//
// Two rules hold for every view here:
//  - Only what the game shows: no room odds, no event lists, no RNG (§3).
//  - A button carries the action it takes, built with encode_action, or -1
//    when it is shown but cannot be pressed (sold, unaffordable, greyed out).
//    An action is set exactly when the run's mask says it is legal, so a
//    greyed-out button and an illegal action cannot disagree. Python adds no
//    offsets.
//
// In a fight the main tab is the fight screen, read through combat_view.h's
// accessors on run.combat; only the header comes from here.

#include <array>
#include <optional>
#include <vector>

#include "card.h"
#include "encounter.h"
#include "event.h"
#include "map.h"
#include "neow.h"
#include "potion.h"
#include "relic.h"
#include "run_loop.h"
#include "run_obs.h"
#include "run_state.h"

namespace minispire {

// No action at any enemy slot.
inline constexpr std::array<int, kMaxEnemies> kNoTargetActions = [] {
  std::array<int, kMaxEnemies> a{};
  for (int& x : a) x = -1;
  return a;
}();

struct RelicSlotView {
  RelicId id = RelicId::BurningBlood;
  // relic_icon's value: the number drawn on it, -1 greyed out, 0 nothing.
  int icon = 0;
};

// One potion on the belt, in slot order.
struct PotionSlotView {
  PotionId id = PotionId::BloodPotion;
  int discard_action = -1;
  // Drinking it at each enemy slot, -1 where it cannot be drunk. Out of a
  // fight, and for a potion that targets no enemy, only slot 0 is ever set.
  // Defaults to -1, not 0: 0 is a real action index.
  std::array<int, kMaxEnemies> drink_actions = kNoTargetActions;
};

// The top bar, drawn on every tab. In a fight it is the fight's: HP, gold, the
// belt and the relics' in-fight icons, as the observation's prefix has them.
struct HeaderView {
  int hp = 0;
  int max_hp = 0;
  int gold = 0;
  int floor = 0;
  int final_floor = 0;
  BossId boss = BossId::SlimeBoss;
  int potion_slots = 0;
  std::vector<PotionSlotView> potions;
  std::vector<RelicSlotView> relics;
};

struct MapNodeView {
  int x = 0;
  int y = 0;
  RoomType room = RoomType::None;
  // The columns its edges lead to, on row y + 1.
  std::vector<int> next_columns;
  // On the path walked so far.
  bool visited = false;
  // Moving here, while a path is being chosen; else -1.
  int action = -1;
};

// The whole map, for the map tab and for choosing a path.
struct MapView {
  std::vector<MapNodeView> nodes;  // every room, bottom row first
  // Where the player stands: floor 0 is before the first room.
  int floor = 0;
  int column = 0;
  BossId boss = BossId::SlimeBoss;
};

struct CardOptionView {
  CardId card = CardId::Strike;
  int action = -1;
};

struct NeowOptionView {
  NeowBonus bonus = NeowBonus::BossRelic;
  NeowDrawback drawback = NeowDrawback::None;
  int action = -1;
};

struct NeowView {
  std::vector<NeowOptionView> options;
};

struct PotionOptionView {
  PotionId id = PotionId::BloodPotion;
  int action = -1;  // -1 with the belt full, or under Sozu
};

// A card reward and the potions waiting with it.
struct RewardView {
  std::vector<CardOptionView> cards;
  int take_max_hp_action = -1;  // Singing Bowl
  std::vector<PotionOptionView> potions;
  // Card rewards rolled with this one and shown after it: Prayer Wheel's
  // second, Orrery's other four.
  int more_card_rewards = 0;
  // Skip the cards, or, with only potions left, proceed.
  int decline_action = -1;
};

struct ShopCardView {
  CardId card = CardId::Strike;
  CardRarity rarity = CardRarity::Common;
  int price = 0;
  bool sold = false;
  bool on_sale = false;
  int action = -1;
  // The action names the card, not the slot, and buys the cheapest affordable
  // copy (Rob, R4). True on the slot it would buy.
  bool buys_this = false;
};

struct ShopRelicView {
  RelicId id = RelicId::BurningBlood;
  int price = 0;
  bool sold = false;
  int action = -1;
};

struct ShopPotionView {
  PotionId id = PotionId::BloodPotion;
  int price = 0;
  bool sold = false;
  int action = -1;
  bool buys_this = false;
};

struct ShopView {
  std::vector<ShopCardView> cards;
  std::vector<ShopRelicView> relics;
  std::vector<ShopPotionView> potions;
  int removal_price = 0;
  bool removal_used = false;
  int removal_action = -1;
  int leave_action = -1;
};

struct RestOptionView {
  RestOption option = RestOption::Rest;
  int action = -1;
};

// CampfireUI.initializeButtons: Rest and Smith always, then each relic's own
// option (Girya's Lift, Peace Pipe's Toke, Shovel's Dig), greyed out rather
// than hidden when it cannot be used.
struct RestView {
  std::vector<RestOptionView> options;
  int leave_action = -1;  // only when no option can be used
};

struct EventOptionView {
  EventOption option = EventOption::BigFishBanana;
  int action = -1;
};

// The event, its screen, and the numbers its options state, fixed on entry
// (EventState). Every option of the screen is listed; one the event does not
// offer now is greyed out.
struct EventView {
  EventId id = EventId::BigFish;
  int screen = 0;
  int hp_amount = 0;
  int hp_amount2 = 0;
  int gold_amount = 0;
  int attempts = 0;
  // We Meet Again's offers: a potion from the belt, a card from the deck.
  std::optional<PotionId> offered_potion;
  std::optional<CardId> offered_card;
  // Dead Adventurer: the elite under the body, which the observation also
  // carries (v2-spec §5.2.1).
  std::optional<DeadAdventurerElite> elite;
  std::vector<EventOptionView> options;
};

// A chest left for the player to open or not (Cursed Key).
struct ChestView {
  ChestSize size = ChestSize::Small;
  int open_action = -1;
  int leave_action = -1;
};

// A choice over the master deck.
struct GridView {
  RunScreenKind kind = RunScreenKind::Remove;
  // What opened it: a relic, an event, Neow, or a service (the shop's removal,
  // Smith, Toke).
  std::optional<RelicId> relic;
  std::optional<EventId> event;
  bool neow = false;
  DeckChoiceService service = DeckChoiceService::None;
  int picks = 1;
  std::vector<CardId> staged;
  std::vector<CardOptionView> candidates;
  int cancel_action = -1;  // the three services only
};

struct DeckCardView {
  CardId card = CardId::Strike;
  bool bottled = false;
};

// Everything the TUI draws for a run. The map, the deck and the header are
// always built, for their tabs. Of the rest, only the screen on top is set.
struct RunView {
  RunScreen screen = RunScreen::Room;
  Phase phase = Phase::Neow;
  Outcome outcome = Outcome::InProgress;
  HeaderView header;
  MapView map;
  std::vector<DeckCardView> deck;
  std::optional<NeowView> neow;
  std::optional<RewardView> reward;
  std::optional<ShopView> shop;
  std::optional<RestView> rest;
  std::optional<EventView> event;
  std::optional<ChestView> chest;
  std::optional<GridView> grid;
};

RunView run_view(const RunState& run);

}  // namespace minispire
