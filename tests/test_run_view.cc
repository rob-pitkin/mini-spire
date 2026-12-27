// The run's views for the TUI (docs/design/run-tui.md §4): each screen on a
// state built for it, the run's fight through the shared accessors, and the
// coverage rule of §4.2 over played runs.
//
// The built tests construct their states. The coverage test plays random runs,
// and asserts only what holds for every state they reach (CLAUDE.md, rule 3).

#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "combat_env.h"
#include "combat_view.h"
#include "run_env.h"
#include "run_loop.h"
#include "run_state.h"
#include "run_view.h"

namespace minispire {
namespace {

RunState on_the_map(uint64_t seed = 1) {
  RunState run = RunState::start(seed);
  run.neow_blessings.clear();
  run.phase = Phase::Map;
  return run;
}

int card_select(CardId id) {
  return encode_action(ActionBlock::CardSelect, static_cast<int>(id), 0,
                       printed_cost_column(id));
}

void add(std::set<int>& out, int action) {
  if (action >= 0) out.insert(action);
}

// Every action a button on the run's screens takes: the header's belt, the
// map, and the screen on top. In a fight, the fight screen's buttons, built
// from the shared accessors as the TUI builds them: each card in hand at each
// target, each option of an open choice, Decline when the choice may be
// declined, and End Turn.
std::set<int> view_actions(const RunState& run) {
  const RunView v = run_view(run);
  std::set<int> out;
  for (const PotionSlotView& slot : v.header.potions) {
    add(out, slot.discard_action);
    for (int a : slot.drink_actions) add(out, a);
  }
  for (const MapNodeView& node : v.map.nodes) add(out, node.action);
  if (v.neow) {
    for (const NeowOptionView& o : v.neow->options) add(out, o.action);
  }
  if (v.reward) {
    for (const CardOptionView& c : v.reward->cards) add(out, c.action);
    add(out, v.reward->take_max_hp_action);
    for (const PotionOptionView& p : v.reward->potions) add(out, p.action);
    add(out, v.reward->decline_action);
  }
  if (v.shop) {
    for (const ShopCardView& c : v.shop->cards) add(out, c.action);
    for (const ShopRelicView& r : v.shop->relics) add(out, r.action);
    for (const ShopPotionView& p : v.shop->potions) add(out, p.action);
    add(out, v.shop->removal_action);
    add(out, v.shop->leave_action);
  }
  if (v.rest) {
    for (const RestOptionView& o : v.rest->options) add(out, o.action);
    add(out, v.rest->leave_action);
  }
  if (v.event) {
    for (const EventOptionView& o : v.event->options) add(out, o.action);
  }
  if (v.chest) {
    add(out, v.chest->open_action);
    add(out, v.chest->leave_action);
  }
  if (v.grid) {
    for (const CardOptionView& c : v.grid->candidates) add(out, c.action);
    add(out, v.grid->cancel_action);
  }
  if (v.screen == RunScreen::Combat) {
    const CombatState& fight = run.combat;
    const std::vector<bool> legal = valid_actions(fight);
    auto add_if_legal = [&](int a) {
      if (legal[a]) out.insert(a);
    };
    for (int i = 0; i < static_cast<int>(fight.current_hand.size()); ++i) {
      for (int t = 0; t < kMaxEnemies; ++t)
        add_if_legal(play_action(fight, i, t));
    }
    const ChoiceView choice = choice_view(fight);
    for (int k = 0; k < static_cast<int>(choice.options.size()); ++k) {
      add_if_legal(choice_action(fight, k));
    }
    if (choice.active && choice.is_optional) add_if_legal(kDeclineAction);
    add_if_legal(kEndTurnAction);
  }
  return out;
}

std::set<int> legal_actions(const RunState& run) {
  const std::vector<int> v = run_legal_actions(run);
  return std::set<int>(v.begin(), v.end());
}

// ------------------------------------------------------------- coverage

TEST(RunViewCoverage, TheButtonsAreExactlyTheLegalActions) {
  // §4.2. A legal action no button takes is a decision the TUI cannot make;
  // a button whose action is illegal does nothing. HP is raised so random
  // play gets past the first fights and onto more screens; the assertion
  // holds for every state whichever screens a seed reaches.
  for (uint64_t seed = 1; seed <= 20; ++seed) {
    RunState run = RunState::start(seed);
    run.max_hp = 999;
    run.hp = 999;
    std::mt19937 rng(static_cast<uint32_t>(seed));
    for (int step = 0; step < 1500 && !run.is_terminal(); ++step) {
      const std::set<int> want = legal_actions(run);
      ASSERT_EQ(view_actions(run), want)
          << "seed " << seed << " step " << step << " phase "
          << static_cast<int>(run.phase) << " screen "
          << static_cast<int>(run_screen(run));
      std::vector<int> legal(want.begin(), want.end());
      ASSERT_FALSE(legal.empty());
      ASSERT_TRUE(run_apply_action(run, legal[rng() % legal.size()]));
    }
  }
}

// ------------------------------------------------------------- screens

TEST(RunView, OnlyTheScreenOnTopIsBuilt) {
  // A forced grid over a card reward: the grid is drawn, the reward is not.
  RunState run = on_the_map();
  run.phase = Phase::Reward;
  run.card_reward = {Card{CardId::Anger}};
  run.obtain_relic(RelicId::BottledFlame);
  ASSERT_TRUE(run.has_pending_deck_choice());
  const RunView v = run_view(run);
  EXPECT_EQ(v.screen, RunScreen::Grid);
  ASSERT_TRUE(v.grid.has_value());
  EXPECT_FALSE(v.reward.has_value());
  EXPECT_EQ(v.grid->kind, RunScreenKind::Bottle);
  EXPECT_EQ(v.grid->relic, RelicId::BottledFlame);
  EXPECT_EQ(v.grid->cancel_action, -1) << "a relic's grid cannot be cancelled";
}

TEST(RunView, AShopShowsEveryShelfAndBuysTheCheapestCopy) {
  // R4: the action names the card, so three Angers share it, and it buys the
  // cheapest affordable one. A sold card and an unaffordable relic are shown
  // with no action.
  RunState run = on_the_map();
  run.phase = Phase::Shop;
  run.gold = 100;
  run.shop_cards = {
      ShopItem{Card{CardId::Anger}, CardRarity::Common, 45},
      ShopItem{Card{CardId::Anger}, CardRarity::Common, 30},
      ShopItem{Card{CardId::Anger}, CardRarity::Common, 60},
      ShopItem{Card{CardId::Clash}, CardRarity::Common, 50, true}};
  run.shop_relics = {ShopRelic{RelicId::Anchor, 150}};
  run.shop_potions = {ShopPotion{PotionId::FirePotion, 50}};
  run.shop_remove_price = 75;
  const RunView v = run_view(run);
  ASSERT_TRUE(v.shop.has_value());
  const ShopView& s = *v.shop;
  ASSERT_EQ(s.cards.size(), 4u);
  for (int i = 0; i < 3; ++i) {
    EXPECT_EQ(s.cards[i].action, card_select(CardId::Anger)) << i;
    EXPECT_EQ(s.cards[i].buys_this, i == 1) << i;
  }
  EXPECT_TRUE(s.cards[3].sold);
  EXPECT_EQ(s.cards[3].action, -1);
  ASSERT_EQ(s.relics.size(), 1u);
  EXPECT_EQ(s.relics[0].price, 150);
  EXPECT_EQ(s.relics[0].action, -1) << "100 gold cannot buy it";
  ASSERT_EQ(s.potions.size(), 1u);
  EXPECT_TRUE(s.potions[0].buys_this);
  EXPECT_EQ(s.removal_price, 75);
  EXPECT_FALSE(s.removal_used);
  EXPECT_EQ(s.removal_action, encode_action(ActionBlock::Purpose, 0));
  EXPECT_EQ(s.leave_action, kDeclineAction);
}

TEST(RunView, AUsedRemovalShowsAsUsed) {
  RunState run = on_the_map();
  run.phase = Phase::Shop;
  run.gold = 500;
  run.shop_remove_price = -1;
  const RunView v = run_view(run);
  ASSERT_TRUE(v.shop.has_value());
  EXPECT_TRUE(v.shop->removal_used);
  EXPECT_EQ(v.shop->removal_price, 0);
  EXPECT_EQ(v.shop->removal_action, -1);
}

TEST(RunView, TheCampfireGreysOutWhatItCannotDo) {
  // CampfireUI.initializeButtons: Rest and Smith are always there; Coffee
  // Dripper greys Rest rather than hiding it; Girya adds Lift.
  RunState run = on_the_map();
  run.phase = Phase::Rest;
  run.relics.push_back(HeldRelic{RelicId::CoffeeDripper});
  run.relics.push_back(HeldRelic{RelicId::Girya});
  const RunView v = run_view(run);
  ASSERT_TRUE(v.rest.has_value());
  ASSERT_EQ(v.rest->options.size(), 3u);
  EXPECT_EQ(v.rest->options[0].option, RestOption::Rest);
  EXPECT_EQ(v.rest->options[0].action, -1) << "Coffee Dripper";
  EXPECT_EQ(v.rest->options[1].option, RestOption::Smith);
  EXPECT_GE(v.rest->options[1].action, 0) << "the starter deck can upgrade";
  EXPECT_EQ(v.rest->options[2].option, RestOption::Lift);
  EXPECT_GE(v.rest->options[2].action, 0);
  EXPECT_EQ(v.rest->leave_action, -1) << "only when nothing can be used";
}

RunState at_campfire(int max_hp, int hp, std::vector<RelicId> relics = {}) {
  RunState run = on_the_map();
  run.phase = Phase::Rest;
  run.max_hp = max_hp;
  run.hp = hp;
  for (RelicId id : relics) run.relics.push_back(HeldRelic{id});
  return run;
}

const RestOptionView& rest_button(const RunView& v, RestOption option) {
  for (const RestOptionView& o : v.rest->options) {
    if (o.option == option) return o;
  }
  throw std::logic_error("no such campfire button");
}

TEST(RunView, RestsNumbersAreWhatRestingHeals) {
  // run-tui.md Q22. 89 x 0.3 is 26.7, so truncating (RestOption's `(int)`)
  // and rounding differ; Regal Pillow's 15 is a second number, as RestOption's
  // button gives it.
  for (const bool pillow : {false, true}) {
    RunState run = at_campfire(89, 10);
    if (pillow) run.relics.push_back(HeldRelic{RelicId::RegalPillow});
    const RestOptionView rest = rest_button(run_view(run), RestOption::Rest);
    EXPECT_EQ(rest.heal_amount, 26);
    EXPECT_EQ(rest.regal_pillow_heal, pillow ? kRegalPillowHeal : 0);
    ASSERT_TRUE(run.rest_heal());
    EXPECT_EQ(run.hp, 10 + rest.heal_amount + rest.regal_pillow_heal);
  }
  // The button states the heal uncapped, as StS's does: at full HP it still
  // reads 26, and resting then heals nothing.
  RunState full = at_campfire(89, 89);
  EXPECT_EQ(rest_button(run_view(full), RestOption::Rest).heal_amount, 26);
  ASSERT_TRUE(full.rest_heal());
  EXPECT_EQ(full.hp, 89);
}

TEST(RunView, AGreyedCampfireButtonSaysWhy) {
  struct Case {
    const char* name;
    std::vector<RelicId> relics;
    std::vector<CardId> deck;  // empty: the starter deck
    int girya_uses;
    RestOption option;
    RestUnusable reason;
  };
  const std::vector<Case> cases = {
      {"Coffee Dripper",
       {RelicId::CoffeeDripper},
       {},
       0,
       RestOption::Rest,
       RestUnusable::CoffeeDripper},
      {"Fusion Hammer",
       {RelicId::FusionHammer},
       {},
       0,
       RestOption::Smith,
       RestUnusable::FusionHammer},
      // A curse cannot be upgraded, and can be removed.
      {"nothing to upgrade",
       {RelicId::PeacePipe},
       {CardId::Injury},
       0,
       RestOption::Smith,
       RestUnusable::NothingToUpgrade},
      {"Girya used up",
       {RelicId::Girya},
       {},
       kGiryaMaxUses,
       RestOption::Lift,
       RestUnusable::GiryaUsedUp},
      {"nothing to remove",
       {RelicId::PeacePipe},
       {CardId::CurseOfTheBell},
       0,
       RestOption::Toke,
       RestUnusable::NothingToRemove},
      {"Dig never greys",
       {RelicId::Shovel},
       {},
       0,
       RestOption::Dig,
       RestUnusable::None},
  };
  for (const Case& c : cases) {
    RunState run = at_campfire(80, 40, c.relics);
    if (!c.deck.empty()) {
      run.master_deck.clear();
      for (CardId id : c.deck) run.master_deck.push_back(Card{id});
    }
    for (HeldRelic& r : run.relics) {
      if (r.id == RelicId::Girya) r.counter = c.girya_uses;
    }
    const RunView v = run_view(run);
    EXPECT_EQ(rest_button(v, c.option).unusable, c.reason) << c.name;
    // Every button, not just the one under test: the action is set exactly
    // when no reason is.
    for (const RestOptionView& o : v.rest->options) {
      EXPECT_EQ(o.action >= 0, o.unusable == RestUnusable::None)
          << c.name << ", button " << static_cast<int>(o.option);
    }
  }
}

TEST(RunView, EveryCampfireButtonAndReasonHasItsText) {
  // "{}" goes where Python puts a number: Rest's heal_amount, and Girya's use
  // cap on Lift and on its reason. A "{}" anywhere else would print as is.
  for (int i = 0; i < kNumRestOptions; ++i) {
    const auto option = static_cast<RestOption>(i);
    const std::string text = rest_option_description(option);
    EXPECT_FALSE(text.empty()) << i;
    EXPECT_EQ(text.find("{}") != std::string::npos,
              option == RestOption::Rest || option == RestOption::Lift)
        << text;
  }
  EXPECT_EQ(std::string(rest_unusable_description(RestUnusable::None)), "");
  for (const RestUnusable reason :
       {RestUnusable::CoffeeDripper, RestUnusable::FusionHammer,
        RestUnusable::NothingToUpgrade, RestUnusable::GiryaUsedUp,
        RestUnusable::NothingToRemove}) {
    const std::string text = rest_unusable_description(reason);
    EXPECT_FALSE(text.empty()) << static_cast<int>(reason);
    EXPECT_EQ(text.find("{}") != std::string::npos,
              reason == RestUnusable::GiryaUsedUp)
        << text;
  }
}

TEST(RunView, AnEventListsEveryOptionAndGreysTheUnaffordable) {
  // The Cleric with 40 gold: Heal (35) can be bought, Purify (50) cannot.
  RunState run = on_the_map();
  run.gold = 40;
  run.begin_event(EventId::TheCleric);
  const RunView v = run_view(run);
  ASSERT_TRUE(v.event.has_value());
  ASSERT_EQ(v.event->options.size(), 3u);
  EXPECT_EQ(v.event->options[0].option, EventOption::ClericHeal);
  EXPECT_GE(v.event->options[0].action, 0);
  EXPECT_EQ(v.event->options[1].option, EventOption::ClericPurify);
  EXPECT_EQ(v.event->options[1].action, -1);
  EXPECT_EQ(v.event->options[2].option, EventOption::ClericLeave);
  EXPECT_GE(v.event->options[2].action, 0);
}

TEST(RunView, GoldenIdolsFirstScreenShowsOnlyItsOwnOptions) {
  RunState run = on_the_map();
  run.begin_event(EventId::GoldenIdol);
  const RunView v = run_view(run);
  ASSERT_TRUE(v.event.has_value());
  ASSERT_EQ(v.event->options.size(), 2u);
  EXPECT_EQ(v.event->options[0].option, EventOption::GoldenIdolTake);
  EXPECT_EQ(v.event->options[1].option, EventOption::GoldenIdolLeave);
}

// Where every event can be entered with every option live: past the late
// floor, 200 gold (the Cleric's Purify, any We Meet Again gift), a potion, a
// card that is neither a starter nor a curse and deals 10 (Give Card,
// Destroy), and 30 HP missing, so no heal is capped. Standing in a `?`.
RunState at_any_event() {
  RunState run = on_the_map();
  run.floor = kEventsLateFloor + 1;
  run.gold = 200;
  run.hp = run.max_hp - 30;
  run.add_card(Card{CardId::Clothesline});
  run.obtain_potion(PotionId::FirePotion);
  run.current_room = RoomType::Unknown;
  return run;
}

int placeholders(const std::string& text) {
  int n = 0;
  for (size_t at = text.find("{}"); at != std::string::npos;
       at = text.find("{}", at + 2)) {
    ++n;
  }
  return n;
}

EventOptionView event_button(const RunState& run, EventOption option) {
  const RunView v = run_view(run);
  if (v.event) {
    for (const EventOptionView& o : v.event->options) {
      if (o.option == option) return o;
    }
  }
  throw std::logic_error("no such event button");
}

TEST(RunView, EveryEventOptionHasItsButton) {
  // The ten options an event can grey (RunState::event_options' conditions)
  // say why; no other has a locked text, which would never show.
  const std::set<EventOption> greyable = {
      EventOption::ClericHeal,          EventOption::ClericPurify,
      EventOption::WingStatueDestroy,   EventOption::LivingWallGrow,
      EventOption::ShiningLightEnter,   EventOption::UpgradeShrinePray,
      EventOption::OminousForgeForge,   EventOption::WeMeetAgainGivePotion,
      EventOption::WeMeetAgainGiveGold, EventOption::WeMeetAgainGiveCard};
  for (int i = 0; i < kNumEventOptionIds; ++i) {
    const auto option = static_cast<EventOption>(i);
    EXPECT_STRNE(event_option_label(option), "") << i;
    EXPECT_STRNE(event_option_description(option), "") << i;
    EXPECT_EQ(std::string(event_option_locked(option)).empty(),
              greyable.count(option) == 0)
        << i;
  }
}

TEST(RunView, EachGreyableEventOptionGreys) {
  // The other half of the set above: each of the ten really is greyed, in
  // the state its condition names. From a fresh run: 99 gold, no potion, and
  // the starter deck, whose biggest hit is Bash's 8 and every card a starter.
  struct Case {
    EventId event;
    EventOption option;
    void (*setup)(RunState&);
  };
  const Case cases[] = {
      {EventId::TheCleric, EventOption::ClericHeal,
       [](RunState& r) { r.gold = kClericHealCost - 1; }},
      {EventId::TheCleric, EventOption::ClericPurify,
       [](RunState& r) { r.gold = kClericPurifyCost - 1; }},
      {EventId::WingStatue, EventOption::WingStatueDestroy, [](RunState&) {}},
      {EventId::LivingWall, EventOption::LivingWallGrow,
       [](RunState& r) { r.master_deck.clear(); }},
      {EventId::ShiningLight, EventOption::ShiningLightEnter,
       [](RunState& r) { r.master_deck.clear(); }},
      {EventId::UpgradeShrine, EventOption::UpgradeShrinePray,
       [](RunState& r) { r.master_deck.clear(); }},
      {EventId::OminousForge, EventOption::OminousForgeForge,
       [](RunState& r) { r.master_deck.clear(); }},
      {EventId::WeMeetAgain, EventOption::WeMeetAgainGivePotion,
       [](RunState&) {}},
      {EventId::WeMeetAgain, EventOption::WeMeetAgainGiveGold,
       [](RunState& r) { r.gold = kWeMeetAgainMinGold - 1; }},
      {EventId::WeMeetAgain, EventOption::WeMeetAgainGiveCard,
       [](RunState&) {}},
  };
  for (const Case& c : cases) {
    RunState run = on_the_map();
    c.setup(run);
    run.begin_event(c.event);
    EXPECT_EQ(event_button(run, c.option).action, -1)
        << static_cast<int>(c.option);
  }
}

TEST(RunView, EventTextHasANumberExactlyWhereTheViewHasOne) {
  // As Neow's: a "{}" with no amount would print 0, and an amount with no
  // "{}" would never be shown. at_any_event makes every amount above 0 for any
  // roll (Goop's loss is at least 20, We Meet Again's gift at least 50).
  // Golden Idol's second screen is reached by Take.
  std::set<EventOption> seen;
  for (int i = 0; i < kNumEvents; ++i) {
    const auto id = static_cast<EventId>(i);
    RunState run = at_any_event();
    run.begin_event(id);
    std::vector<EventOptionView> options;
    if (const RunView v = run_view(run); v.event) options = v.event->options;
    if (id == EventId::GoldenIdol) {
      ASSERT_TRUE(run.choose_event_option(EventOption::GoldenIdolTake));
      // Held in a variable: a range-for over run_view(run).event->options
      // would iterate a destroyed temporary (its lifetime is extended only
      // for the expression's own result, not one reached through ->).
      const RunView second = run_view(run);
      options.insert(options.end(), second.event->options.begin(),
                     second.event->options.end());
    }
    const RunView v = run_view(run);
    for (const EventOptionView& o : options) {
      seen.insert(o.option);
      const std::string text = event_option_description(o.option);
      const int slots = placeholders(text);
      EXPECT_LE(slots, 2) << text;
      EXPECT_EQ(slots >= 1, o.amount > 0) << text;
      EXPECT_EQ(slots >= 2, o.amount2 > 0) << text;
      const bool potion = o.option == EventOption::WeMeetAgainGivePotion;
      const bool card = o.option == EventOption::WeMeetAgainGiveCard ||
                        o.option == EventOption::NoteForYourselfTakeAndGive;
      EXPECT_EQ(text.find("{potion}") != std::string::npos, potion) << text;
      EXPECT_EQ(text.find("{card}") != std::string::npos, card) << text;
      // A name the text asks for is there whenever the button can be pressed.
      if (potion && o.action >= 0) {
        EXPECT_TRUE(v.event->offered_potion.has_value());
      }
      if (card && o.action >= 0) EXPECT_TRUE(v.event->offered_card.has_value());
    }
  }
  for (int i = 0; i < kNumEventOptionIds; ++i) {
    EXPECT_TRUE(seen.count(static_cast<EventOption>(i)))
        << "never shown: " << i;
  }
}

TEST(RunView, EventNumbersAreWhatTheOptionChanges) {
  // Options whose change is the amount alone, for every roll; one whose
  // result also draws a relic (Scrap Ooze, We Meet Again) is not here, since
  // the relic can change HP or gold too.
  struct Case {
    EventId event;
    EventOption option;
    int RunState::* field;
    int sign;  // +1: the field rises by the amount; -1: it falls
  };
  const Case cases[] = {
      {EventId::BigFish, EventOption::BigFishBanana, &RunState::hp, +1},
      {EventId::TheCleric, EventOption::ClericHeal, &RunState::hp, +1},
      {EventId::Mushrooms, EventOption::MushroomsEat, &RunState::hp, +1},
      {EventId::ShiningLight, EventOption::ShiningLightEnter, &RunState::hp,
       -1},
      {EventId::FaceTrader, EventOption::FaceTraderTouch, &RunState::hp, -1},
      {EventId::WorldOfGoop, EventOption::GoopLeave, &RunState::gold, -1},
  };
  for (const Case& c : cases) {
    RunState run = at_any_event();
    run.begin_event(c.event);
    const int amount = event_button(run, c.option).amount;
    const int before = run.*c.field;
    ASSERT_TRUE(run.choose_event_option(c.option));
    EXPECT_EQ(run.*c.field - before, c.sign * amount)
        << static_cast<int>(c.option);
  }
  // Golden Idol's second screen, after Take: Smash's damage, Hide's Max HP.
  for (const auto& [option, field] :
       {std::pair{EventOption::GoldenIdolSmash, &RunState::hp},
        std::pair{EventOption::GoldenIdolHide, &RunState::max_hp}}) {
    RunState run = at_any_event();
    run.begin_event(EventId::GoldenIdol);
    ASSERT_TRUE(run.choose_event_option(EventOption::GoldenIdolTake));
    const int amount = event_button(run, option).amount;
    const int before = run.*field;
    ASSERT_TRUE(run.choose_event_option(option));
    EXPECT_EQ(before - run.*field, amount) << static_cast<int>(option);
  }
  // The noted card is the one obtained.
  RunState run = at_any_event();
  run.begin_event(EventId::NoteForYourself);
  const std::optional<CardId> noted = run_view(run).event->offered_card;
  ASSERT_TRUE(noted.has_value());
  const size_t deck = run.master_deck.size();
  ASSERT_TRUE(run.choose_event_option(EventOption::NoteForYourselfTakeAndGive));
  ASSERT_EQ(run.master_deck.size(), deck + 1);
  EXPECT_EQ(run.master_deck.back().card_id, *noted);
}

TEST(RunView, RepeatedEventButtonsStateTheNextAttempt) {
  // Dead Adventurer's chance rises by 25 a reward found; Scrap Ooze's damage
  // by 1 and its stated chance by 10 a failed attempt: 3, 4, 5 and 25, 35, 45.
  RunState run = at_any_event();
  run.begin_event(EventId::DeadAdventurer);
  EXPECT_EQ(event_button(run, EventOption::DeadAdventurerSearch).amount, 25);
  run.event.attempts = 2;
  EXPECT_EQ(event_button(run, EventOption::DeadAdventurerSearch).amount, 75);

  run = at_any_event();
  run.begin_event(EventId::ScrapOoze);
  EventOptionView reach = event_button(run, EventOption::ScrapOozeReachIn);
  EXPECT_EQ(reach.amount, 3);
  EXPECT_EQ(reach.amount2, 25);
  run.event.attempts = 2;
  reach = event_button(run, EventOption::ScrapOozeReachIn);
  EXPECT_EQ(reach.amount, 5);
  EXPECT_EQ(reach.amount2, 45);
}

TEST(RunView, EventOptionTextsStateTheEnginesConstants) {
  // The numbers written into the text, checked against the constants the
  // engine applies, so a change to one cannot leave the other behind.
  const std::pair<const char*, int> cases[] = {
      {event_option_description(EventOption::BigFishDonut), kBigFishMaxHp},
      {event_option_description(EventOption::ClericHeal), kClericHealCost},
      {event_option_locked(EventOption::ClericHeal), kClericHealCost},
      {event_option_description(EventOption::ClericPurify), kClericPurifyCost},
      {event_option_locked(EventOption::ClericPurify), kClericPurifyCost},
      {event_option_description(EventOption::WingStatuePray),
       kWingStatueDamage},
      {event_option_description(EventOption::WingStatueDestroy),
       kWingStatueGoldMin},
      {event_option_description(EventOption::WingStatueDestroy),
       kWingStatueGoldMax},
      {event_option_locked(EventOption::WingStatueDestroy),
       kWingStatueAttackDamage},
      {event_option_description(EventOption::GoopGather), kGoopGold},
      {event_option_description(EventOption::GoopGather), kGoopDamage},
      {event_option_description(EventOption::SsssserpentAgree),
       kSsssserpentGold},
      {event_option_description(EventOption::ShiningLightEnter),
       kShiningLightUpgrades},
      {event_option_description(EventOption::GoldenShrinePray),
       kGoldenShrineGold},
      {event_option_description(EventOption::GoldenShrineDesecrate),
       kGoldenShrineDesecrateGold},
      {event_option_description(EventOption::FaceTraderTouch), kFaceTraderGold},
      {event_option_locked(EventOption::WeMeetAgainGiveGold),
       kWeMeetAgainMinGold},
      {event_option_description(EventOption::WomanInBlueBuyOne),
       kWomanInBlueCostOne},
      {event_option_description(EventOption::WomanInBlueBuyTwo),
       kWomanInBlueCostTwo},
      {event_option_description(EventOption::WomanInBlueBuyThree),
       kWomanInBlueCostThree},
  };
  for (const auto& [text, number] : cases) {
    EXPECT_NE(std::string(text).find(std::to_string(number)), std::string::npos)
        << text << " / " << number;
  }
}

TEST(RunView, RoomEventNamesTheEventUntilTheNextRoom) {
  RunState run = at_any_event();
  run.begin_event(EventId::Purifier);
  EXPECT_EQ(run_view(run).room_event, EventId::Purifier);
  // Its last screen advances by itself, back to the map, still in its room.
  ASSERT_TRUE(run.choose_event_option(EventOption::PurifierLeave));
  ASSERT_EQ(run.phase, Phase::Map);
  EXPECT_EQ(run_view(run).room_event, EventId::Purifier);
  run.enter_room(RoomType::Rest);
  EXPECT_FALSE(run_view(run).room_event.has_value());
  // A `?` that became a fight is entered as that fight's room.
  run = at_any_event();
  run.enter_room(RoomType::Monster, /*unknown_node=*/true);
  EXPECT_FALSE(run_view(run).room_event.has_value());
}

TEST(RunView, TheMapOffersTheFirstRowBeforeTheFirstRoom) {
  const RunState run = on_the_map();
  const RunView v = run_view(run);
  int offered = 0;
  for (const MapNodeView& node : v.map.nodes) {
    EXPECT_FALSE(node.visited);
    if (node.y == 0) {
      EXPECT_EQ(node.action, encode_action(ActionBlock::Map, node.x))
          << "column " << node.x;
      ++offered;
    } else {
      EXPECT_EQ(node.action, -1);
    }
  }
  EXPECT_EQ(offered, static_cast<int>(run.available_paths().size()));
}

TEST(RunView, TheMapMarksThePathWalked) {
  RunState run = on_the_map();
  const int column = run.available_paths().front();
  ASSERT_TRUE(run.choose_path(column));
  const RunView v = run_view(run);
  int visited = 0;
  for (const MapNodeView& node : v.map.nodes) {
    if (!node.visited) continue;
    EXPECT_EQ(node.y, 0);
    EXPECT_EQ(node.x, column);
    ++visited;
  }
  EXPECT_EQ(visited, 1);
}

TEST(RunView, ACancellableGridIsAService) {
  RunState run = on_the_map();
  run.phase = Phase::Shop;
  run.gold = 500;
  run.shop_remove_price = 75;
  ASSERT_TRUE(run.open_card_removal());
  const RunView v = run_view(run);
  ASSERT_TRUE(v.grid.has_value());
  EXPECT_EQ(v.grid->kind, RunScreenKind::Remove);
  EXPECT_EQ(v.grid->service, DeckChoiceService::ShopRemoval);
  EXPECT_FALSE(v.grid->relic.has_value());
  EXPECT_EQ(v.grid->cancel_action, kDeclineAction);
}

TEST(RunView, AMultiPickGridShowsItsStagedCards) {
  RunState run = on_the_map();
  ASSERT_TRUE(run.queue_neow_deck_choice(DeckChoicePurpose::Transform, 2));
  ASSERT_TRUE(run.resolve_deck_choice(CardId::Strike));
  const RunView v = run_view(run);
  ASSERT_TRUE(v.grid.has_value());
  EXPECT_TRUE(v.grid->neow);
  EXPECT_EQ(v.grid->picks, 2);
  EXPECT_EQ(v.grid->staged, std::vector<CardId>{CardId::Strike});
}

TEST(RunView, AFullBeltCannotTakeAPotionReward) {
  RunState run = on_the_map();
  run.phase = Phase::Reward;
  run.potions = {PotionId::FirePotion, PotionId::FirePotion,
                 PotionId::FirePotion};
  run.pending_potion_rewards = {PotionId::BlockPotion};
  const RunView v = run_view(run);
  ASSERT_TRUE(v.reward.has_value());
  ASSERT_EQ(v.reward->potions.size(), 1u);
  EXPECT_EQ(v.reward->potions[0].id, PotionId::BlockPotion);
  EXPECT_EQ(v.reward->potions[0].action, -1);
  EXPECT_EQ(v.reward->decline_action, kDeclineAction) << "proceed";
  // The belt's own buttons: discard each, drink none (Fire Potion needs a
  // fight).
  ASSERT_EQ(v.header.potions.size(), 3u);
  EXPECT_GE(v.header.potions[0].discard_action, 0);
  for (int a : v.header.potions[0].drink_actions) EXPECT_EQ(a, -1);
}

TEST(RunView, SingingBowlOffersMaxHpForTheCards) {
  RunState run = on_the_map();
  run.phase = Phase::Reward;
  run.card_reward = {Card{CardId::Anger}, Card{CardId::Bludgeon}};
  run.relics.push_back(HeldRelic{RelicId::SingingBowl});
  const RunView v = run_view(run);
  ASSERT_TRUE(v.reward.has_value());
  ASSERT_EQ(v.reward->cards.size(), 2u);
  EXPECT_EQ(v.reward->cards[1].action, card_select(CardId::Bludgeon));
  EXPECT_EQ(v.reward->take_max_hp_action,
            encode_action(ActionBlock::TakeMaxHp));
}

TEST(RunView, AClosedChestCanBeOpenedOrLeft) {
  RunState run = on_the_map();
  run.phase = Phase::Treasure;
  run.closed_chest = ChestSize::Large;
  const RunView v = run_view(run);
  ASSERT_TRUE(v.chest.has_value());
  EXPECT_EQ(v.chest->size, ChestSize::Large);
  EXPECT_EQ(v.chest->open_action, encode_action(ActionBlock::OpenChest));
  EXPECT_EQ(v.chest->leave_action, kDeclineAction);
}

TEST(RunView, NeowOffersHisFourBlessings) {
  const RunState run = RunState::start(3);
  const RunView v = run_view(run);
  ASSERT_TRUE(v.neow.has_value());
  ASSERT_EQ(v.neow->options.size(), run.neow_blessings.size());
  for (std::size_t i = 0; i < run.neow_blessings.size(); ++i) {
    EXPECT_EQ(v.neow->options[i].bonus, run.neow_blessings[i].bonus);
    EXPECT_EQ(v.neow->options[i].drawback, run.neow_blessings[i].drawback);
    EXPECT_GE(v.neow->options[i].action, 0);
  }
}

// A run at Neow offering `blessing` in its slot, at HP and Max HP off the
// Ironclad's 80/80 so that a number read from the wrong one shows: hp_bonus
// is 9 from Max HP 93 and 5 from HP 57; the damage is 15 from HP 57 and 27
// from Max HP 93.
RunState at_neow_with(NeowBlessing blessing) {
  RunState run = RunState::start(1);
  run.max_hp = 93;
  run.hp = 57;
  run.neow_blessings[neow_slot(blessing.bonus)] = blessing;
  return run;
}

NeowOptionView neow_option_for(const RunState& run, NeowBonus bonus) {
  const RunView v = run_view(run);
  for (const NeowOptionView& o : v.neow->options) {
    if (o.bonus == bonus) return o;
  }
  throw std::logic_error("the blessing is not on offer");
}

TEST(RunView, NeowsNumbersAreWhatTakingTheBlessingChanges) {
  // Q14: the button's numbers, checked against what choosing it does. Only
  // blessings whose HP effect draws nothing: a relic bonus could roll Mango.
  struct Case {
    NeowBlessing blessing;
    int bonus_amount;
    int drawback_amount;
    int max_hp_after;
    int hp_after;
  };
  const Case cases[] = {
      {{NeowBonus::MaxHp}, 9, 0, 102, 66},
      {{NeowBonus::LargeMaxHp, NeowDrawback::TakeDamage}, 18, 15, 111, 60},
      {{NeowBonus::TwoFiftyGold, NeowDrawback::LoseMaxHp}, 0, 9, 84, 57},
      {{NeowBonus::TwoFiftyGold, NeowDrawback::TakeDamage}, 0, 15, 93, 42},
      {{NeowBonus::HundredGold}, 0, 0, 93, 57},
  };
  for (const Case& c : cases) {
    RunState run = at_neow_with(c.blessing);
    const NeowOptionView o = neow_option_for(run, c.blessing.bonus);
    const std::string name = neow_bonus_description(c.blessing.bonus);
    EXPECT_EQ(o.bonus_amount, c.bonus_amount) << name;
    EXPECT_EQ(o.drawback_amount, c.drawback_amount) << name;
    ASSERT_TRUE(run.choose_neow_blessing(c.blessing.bonus)) << name;
    EXPECT_EQ(run.max_hp, c.max_hp_after) << name;
    EXPECT_EQ(run.hp, c.hp_after) << name;
  }
}

TEST(RunView, NeowsTextHasANumberExactlyWhereTheViewHasOne) {
  // Q14 and Q15 meet here: a "{}" with no amount would print 0, and an amount
  // with no "{}" would never be shown. Every bonus, with TakeDamage in slot 2
  // (it rules none out); then every drawback, beside Transform two (which no
  // drawback rules out).
  for (int i = 0; i < kNumNeowBonuses; ++i) {
    const auto bonus = static_cast<NeowBonus>(i);
    const NeowDrawback drawback =
        neow_slot(bonus) == 2 ? NeowDrawback::TakeDamage : NeowDrawback::None;
    const RunState run = at_neow_with({bonus, drawback});
    const std::string text = neow_bonus_description(bonus);
    EXPECT_EQ(text.find("{}") != std::string::npos,
              neow_option_for(run, bonus).bonus_amount != 0)
        << text;
  }
  for (int i = 1; i <= kNumNeowDrawbacks; ++i) {
    const auto drawback = static_cast<NeowDrawback>(i);
    const RunState run = at_neow_with({NeowBonus::TransformTwo, drawback});
    const std::string text = neow_drawback_description(drawback);
    EXPECT_EQ(
        text.find("{}") != std::string::npos,
        neow_option_for(run, NeowBonus::TransformTwo).drawback_amount != 0)
        << text;
  }
}

TEST(RunView, InAFightTheHeaderIsTheFights) {
  // The fight owns HP, gold, the belt and the relics while it lasts. Built:
  // the fight's HP differs from the run's, and the belt can drink at the
  // fight's living enemy.
  RunState run = on_the_map();
  run.potions = {PotionId::FirePotion};
  run.begin_combat(EncounterPool::Weak);
  ASSERT_EQ(run.phase, Phase::Combat);
  run.combat.character.hp = 17;
  const RunView v = run_view(run);
  EXPECT_EQ(v.screen, RunScreen::Combat);
  EXPECT_EQ(v.header.hp, 17);
  ASSERT_EQ(v.header.potions.size(), 1u);
  EXPECT_EQ(v.header.potions[0].drink_actions[0],
            encode_action(ActionBlock::PotionUse,
                          static_cast<int>(PotionId::FirePotion), 0));
}

TEST(RunView, EachBottleNamesTheCardItHolds) {
  // Built, not chosen: the three bottles held and a card of each type marked
  // as theirs, beside a relic that bottles nothing. A second Strike is left
  // unbottled, so the mark, not the card id, picks the card.
  RunState run = on_the_map();
  run.master_deck.clear();
  for (CardId id :
       {CardId::Strike, CardId::Strike, CardId::ShrugItOff, CardId::Inflame}) {
    run.add_card(Card{id});
  }
  run.master_deck[1].bottle = Bottle::Flame;
  run.master_deck[2].bottle = Bottle::Lightning;
  run.master_deck[3].bottle = Bottle::Tornado;
  run.relics = {HeldRelic{RelicId::BurningBlood, 0},
                HeldRelic{RelicId::BottledFlame, 0},
                HeldRelic{RelicId::BottledLightning, 0},
                HeldRelic{RelicId::BottledTornado, 0}};
  const auto check = [](const RunView& v) {
    ASSERT_EQ(v.header.relics.size(), 4u);
    EXPECT_FALSE(v.header.relics[0].bottled.has_value());
    EXPECT_EQ(v.header.relics[1].bottled, CardId::Strike);
    EXPECT_EQ(v.header.relics[2].bottled, CardId::ShrugItOff);
    EXPECT_EQ(v.header.relics[3].bottled, CardId::Inflame);
  };
  check(run_view(run));
  // In a fight the header's relics are the fight's; the marks are still the
  // master deck's.
  run.begin_combat(EncounterPool::Weak);
  ASSERT_EQ(run.phase, Phase::Combat);
  check(run_view(run));
}

TEST(RunView, ABottleWithNothingInItNamesNoCard) {
  RunState run = on_the_map();
  run.relics.push_back(HeldRelic{RelicId::BottledFlame, 0});
  const RunView v = run_view(run);
  EXPECT_FALSE(v.header.relics.back().bottled.has_value());
}

// ------------------------------------------------------- the run's fight

TEST(RunEnvFight, TheFightAccessorsReadTheRunsFight) {
  RunState run = on_the_map();
  run.begin_combat(EncounterPool::Weak);
  const RunEnv env(run);
  const CombatEnv alone(run.combat);
  EXPECT_EQ(env.state_piles().hand, alone.state_piles().hand);
  EXPECT_EQ(env.enemy_kinds(), alone.enemy_kinds());
  EXPECT_EQ(env.enemy_max_hps(), alone.enemy_max_hps());
  EXPECT_EQ(env.turn_number(), alone.turn_number());
  EXPECT_EQ(env.choice_view().active, alone.choice_view().active);
  ASSERT_FALSE(run.combat.current_hand.empty());
  EXPECT_EQ(env.play_action(0, 0), alone.play_action(0, 0));
}

TEST(RunEnvFight, OutsideAFightTheAccessorsRefuse) {
  const RunEnv env(on_the_map());
  EXPECT_THROW(env.state_piles(), std::logic_error);
  EXPECT_THROW(env.choice_view(), std::logic_error);
  EXPECT_THROW(env.play_action(0, 0), std::logic_error);
  EXPECT_THROW(env.turn_number(), std::logic_error);
}

}  // namespace
}  // namespace minispire
