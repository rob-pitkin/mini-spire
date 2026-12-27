#include "run_state.h"

#include <algorithm>

#include "action.h"  // Hook, ResolutionContext, fire_relic_hooks, drain

namespace minispire {

void RunState::apply_egg_upgrades(Card& card) const {
  // StS's `canUpgrade() && !upgraded`. The canUpgrade half is
  // upgrade_card_in_place's own no-op on a card with no upgrade; the one card it
  // would still move, SearingBlow5, is already caught here as upgraded.
  if (is_upgraded(card.card_id)) return;
  const CardType type = CARD_DATABASE.at(card.card_id).type;
  if ((has_relic(RelicId::FrozenEgg) && type == CardType::Power) ||
      (has_relic(RelicId::MoltenEgg) && type == CardType::Attack) ||
      (has_relic(RelicId::ToxicEgg) && type == CardType::Skill)) {
    upgrade_card_in_place(card);
  }
}

void RunState::add_card(Card card) {
  // Omamori FIRST, as both StS obtain effects check it in their constructors:
  // a curse it negates takes a charge and never joins the deck, and no relic
  // hears of it — no Eggs, no Ceramic Fish, no Darkstone Periapt
  // (curse-effects.md §6.1). A curse transformed into a curse is negated the
  // same way, which is how Astrolabe ends up removing it (wiki.gg Omamori).
  if (omamori_negates(card)) return;
  add_card_past_omamori(card);
}

bool RunState::omamori_negates(const Card& card) {
  if (CARD_DATABASE.at(card.card_id).type != CardType::Curse) return false;
  HeldRelic* omamori = held_relic(RelicId::Omamori);
  if (!omamori || omamori->counter <= 0) return false;
  --omamori->counter;
  return true;
}

void RunState::add_card_past_omamori(Card card) {
  const bool curse = CARD_DATABASE.at(card.card_id).type == CardType::Curse;

  // Eggs BEFORE the card joins the deck: StS fires onObtainCard ahead of
  // souls.obtain, which is what adds it. A card offered by a reward or the shop
  // was already previewed and arrives upgraded; this call is what catches every
  // other way into the deck.
  apply_egg_upgrades(card);
  card.uid = next_card_uid++;
  master_deck.push_back(card);

  // Ceramic Fish: 9 gold for every card that joins the deck (decompiled
  // CeramicFish.onObtainCard). Through gain_gold, so Ectoplasm refuses it like
  // any other gain.
  //
  // This is the single deck-add path — the shop, card rewards and events all
  // arrive here — which is what lets the relic be written once. RunState::start
  // deals the ten starter cards through it as well, and that would pay out ten
  // times; it does not, because start obtains only Burning Blood before dealing
  // and nothing can grant Ceramic Fish on floor 0. Unreachable rather than
  // guarded, and worth re-checking if a Neow bonus ever hands out a relic
  // before the deck exists.
  if (has_relic(RelicId::CeramicFish)) gain_gold(kCeramicFishGold);

  // Darkstone Periapt: increaseMaxHp(6), which heals 6 as well, for every
  // curse obtained — one Omamori did not negate, above.
  if (curse && has_relic(RelicId::DarkstonePeriapt)) {
    gain_max_hp(kDarkstoneMaxHp);
  }
}

RunState RunState::start(uint64_t run_seed) {
  RunState run;
  run.run_seed = run_seed;
  run.floor = 0;
  run.hp = IRONCLAD_MAX_HP;
  run.max_hp = IRONCLAD_MAX_HP;
  run.gold = kIroncladStartingGold;

  // The starter relic. Every Ironclad run begins holding Burning Blood, and the
  // relic vocabulary's count depends on it: Black Blood is excluded from the 141
  // precisely because relicCanSpawn(BLACK_BLOOD) tests has(BURNING_BLOOD) and
  // that is true (relic.h). A run that did not hold it would make the exclusion
  // unjustified and quietly cost ~6 HP a fight once effects land.
  //
  // The relic pools come first, so obtain_relic has them to take from. StS
  // fills and shuffles them once, in Exordium's constructor (TheCity does not
  // call initializeRelicList), so they last the whole run (§6.32). One
  // generator per pool, as StS seeds each with its own java.util.Random.
  for (RelicTier tier : {RelicTier::Common, RelicTier::Uncommon,
                         RelicTier::Rare, RelicTier::Shop, RelicTier::Boss}) {
    std::vector<RelicId>& pool = run.relic_pools[static_cast<int>(tier)];
    pool = relic_pool(tier);
    std::mt19937 rng = make_stream(run_seed, RngStream::RelicPool,
                                   static_cast<uint32_t>(tier));
    std::shuffle(pool.begin(), pool.end(), rng);
  }
  run.obtain_relic(RelicId::BurningBlood);

  for (const Card& card : starter_deck()) run.add_card(card);
  run.map = generate_map(derive_stream_seed(run_seed, RngStream::Map));

  // The act's event lists, in StS's order (events.md §2.1). The one-time list
  // holds only the 8 that can pass their gate in Act 1; the other 6 never
  // enter a candidate list here, so leaving them out changes no pick.
  run.event_list = {EventId::BigFish,        EventId::TheCleric,
                    EventId::DeadAdventurer, EventId::GoldenIdol,
                    EventId::WingStatue,     EventId::WorldOfGoop,
                    EventId::TheSsssserpent, EventId::LivingWall,
                    EventId::Mushrooms,      EventId::ScrapOoze,
                    EventId::ShiningLight};
  run.shrine_list = {EventId::MatchAndKeep,   EventId::GoldenShrine,
                     EventId::Transmogrifier, EventId::Purifier,
                     EventId::UpgradeShrine,  EventId::WheelOfChange};
  run.one_time_list = {EventId::OminousForge,   EventId::BonfireSpirits,
                       EventId::FaceTrader,     EventId::DivineFountain,
                       EventId::Lab,            EventId::NoteForYourself,
                       EventId::WeMeetAgain,    EventId::WomanInBlue};
  run.event_rng = make_stream(run_seed, RngStream::Event);

  // Neow (neow.md §5): the run opens on the four blessings. NeowEvent seeds
  // its generator from the run seed when the screen comes up, and nothing
  // before it draws on that stream, so rolling them here is the same.
  // The act's boss (Rob B1): StS shuffles the three once all have been seen,
  // which is a uniform pick. Its own stream, so no other draw moves.
  {
    std::mt19937 boss_rng = make_stream(run_seed, RngStream::Boss);
    run.boss = static_cast<BossId>(
        std::uniform_int_distribution<int>(0, kNumBosses - 1)(boss_rng));
  }
  run.neow_rng = make_stream(run_seed, RngStream::Neow);
  const std::array<NeowBlessing, kNumNeowSlots> blessings =
      roll_neow_blessings(run.neow_rng);
  run.neow_blessings.assign(blessings.begin(), blessings.end());
  run.phase = Phase::Neow;
  return run;
}

std::vector<int> RunState::edge_paths() const {
  std::vector<int> columns;
  if (is_terminal()) return columns;

  if (floor == 0) {
    // Standing before the map: any room on the first row is an opening.
    for (int x = 0; x < kMapWidth; ++x) {
      if (map[0][x].is_room()) columns.push_back(x);
    }
    return columns;
  }

  const int row = floor - 1;
  if (row < 0 || row >= kMapHeight) return columns;
  for (const MapEdge& edge : map[row][column].edges) {
    columns.push_back(edge.dst_x);
  }
  return columns;
}

std::vector<int> RunState::available_paths() const {
  // Only the map moves: not at Neow before a blessing, not over a room's
  // screens (neow.md §5).
  if (phase != Phase::Map) return {};
  std::vector<int> columns = edge_paths();

  // Wing Boots: with a charge left, every room on the next row is reachable,
  // connected or not (MapRoomNode.wingedIsConnectedTo — "node.y == edge.dstY",
  // i.e. the row the current node's edges lead to). From floor 0 every
  // first-row room is already open, and the top row has no next row, so
  // flight only ever adds rooms between those.
  const HeldRelic* boots = nullptr;
  for (const HeldRelic& r : relics) {
    if (r.id == RelicId::WingBoots) boots = &r;
  }
  if (is_terminal() || floor == 0 || !boots || boots->counter <= 0) {
    return columns;
  }
  const int next_row = floor;  // map row of the floor after this one
  if (next_row >= kMapHeight) return columns;
  for (int x = 0; x < kMapWidth; ++x) {
    if (!map[next_row][x].is_room()) continue;
    if (std::find(columns.begin(), columns.end(), x) == columns.end()) {
      columns.push_back(x);
    }
  }
  std::sort(columns.begin(), columns.end());
  return columns;
}

bool RunState::has_relic(RelicId id) const {
  for (const HeldRelic& r : relics) {
    if (r.id == id) return true;
  }
  return false;
}

HeldRelic* RunState::held_relic(RelicId id) {
  for (HeldRelic& r : relics) {
    if (r.id == id) return &r;
  }
  return nullptr;
}

void RunState::gain_max_hp(int amount) {
  // Gaining Max HP HEALS by the same amount — the general rule in StS, not a
  // per-relic quirk, and the reason Strawberry is worth 7 HP now as well as 7
  // capacity. (Mark of the Bloom blocks the heal, but it is an Act 2+ event
  // relic and outside the vocabulary.)
  max_hp += amount;
  hp += amount;
  if (hp > max_hp) hp = max_hp;
}

void RunState::lose_max_hp(int amount) {
  // Deliberately not the inverse of gain_max_hp. Decompiled decreaseMaxHealth:
  // the maximum drops, floors at 1, and current HP follows ONLY if it is now
  // above the maximum. Gaining heals; losing does not wound.
  if (amount <= 0) return;
  max_hp -= amount;
  if (max_hp < 1) max_hp = 1;
  if (hp > max_hp) hp = max_hp;
}

namespace {

// Which Bottle a relic fills, and what card type it takes.
Bottle bottle_of(RelicId id) {
  switch (id) {
    case RelicId::BottledFlame: return Bottle::Flame;
    case RelicId::BottledLightning: return Bottle::Lightning;
    case RelicId::BottledTornado: return Bottle::Tornado;
    default: return Bottle::None;
  }
}

CardType bottle_type(Bottle b) {
  switch (b) {
    case Bottle::Flame: return CardType::Attack;
    case Bottle::Lightning: return CardType::Skill;
    default: return CardType::Power;
  }
}

// May the front choice pick this copy? The Bottles take any card of their
// type, starters included, from getPurgeableCards — which drops only
// Necronomicurse, Curse of the Bell and Ascender's Bane, none of them an
// Attack, Skill or Power. A copy already in another Bottle is excluded for
// clarity; its type rules it out anyway.
bool bottle_can_take(const Card& card, Bottle b) {
  return card.bottle == Bottle::None &&
         CARD_DATABASE.at(card.card_id).type == bottle_type(b);
}

// getPurgeableCards' exclusions. Of the three, only Curse of the Bell exists
// here: Necronomicurse is Act 2+, Ascender's Bane Ascension 10+.
bool is_purgeable(const Card& card) {
  return card.card_id != CardId::CurseOfTheBell;
}

// The unupgraded id: StS compares cardID, which an upgrade does not change, so
// a transform of Strike+ must not become Strike. Searing Blow's rungs chain
// through CARD_UPGRADES, hence the loop. A lookup, never a draw, so the map's
// iteration order cannot reach the RNG.
CardId base_card_id(CardId id) {
  bool stepped = true;
  while (stepped) {
    stepped = false;
    for (const auto& [from, to] : CARD_UPGRADES) {
      if (to == id) {
        id = from;
        stepped = true;
        break;
      }
    }
  }
  return id;
}

bool contains(const std::vector<CardId>& pool, CardId id) {
  return std::find(pool.begin(), pool.end(), id) != pool.end();
}

// One uniform draw from `pool`.
CardId draw_from(const std::vector<CardId>& pool, std::mt19937& rng) {
  return pool[std::uniform_int_distribution<size_t>(0, pool.size() - 1)(rng)];
}

}  // namespace

std::vector<CardId> transform_pool(CardId id) {
  const CardId base = base_card_id(id);
  std::vector<CardId> pool;
  if (CARD_DATABASE.at(base).type == CardType::Curse) {
    // CardLibrary.getCurse(prohibited, rng): every curse but itself,
    // Necronomicurse, Ascender's Bane, Curse of the Bell and Pride — CURSE_POOL
    // already holds none of the last four.
    pool = CURSE_POOL;
  } else if (contains(COLORLESS_UNCOMMON_POOL, base) ||
             contains(COLORLESS_RARE_POOL, base)) {
    // returnTrulyRandomColorlessCardFromAvailable: srcColorlessCardPool, healing
    // cards included.
    pool = COLORLESS_UNCOMMON_POOL;
    pool.insert(pool.end(), COLORLESS_RARE_POOL.begin(),
                COLORLESS_RARE_POOL.end());
  } else {
    // returnTrulyRandomCardFromAvailable: the class's common, uncommon and rare
    // pools — the starters are BASIC and in none of them.
    pool = class_card_pool();
  }
  pool.erase(std::remove(pool.begin(), pool.end(), base), pool.end());
  return pool;
}

std::vector<CardId> class_card_pool() {
  std::vector<CardId> pool = IRONCLAD_COMMON_POOL;
  pool.insert(pool.end(), IRONCLAD_UNCOMMON_POOL.begin(),
              IRONCLAD_UNCOMMON_POOL.end());
  pool.insert(pool.end(), IRONCLAD_RARE_POOL.begin(), IRONCLAD_RARE_POOL.end());
  return pool;
}

std::vector<int> RunState::purgeable_card_indices() const {
  std::vector<int> indices;
  for (int i = 0; i < static_cast<int>(master_deck.size()); ++i) {
    if (is_purgeable(master_deck[i])) indices.push_back(i);
  }
  return indices;
}

namespace {

// May the front choice take this copy?
// A service grid (run-env.md R2): the shop's removal and Toke remove one
// card, Smith upgrades one. Which cards each may take is choice_can_take's.
PendingDeckChoice service_grid(DeckChoiceService service) {
  const DeckChoicePurpose purpose = service == DeckChoiceService::Smith
                                        ? DeckChoicePurpose::Upgrade
                                        : DeckChoicePurpose::Remove;
  return PendingDeckChoice{purpose, RelicId::BurningBlood, 1, {}, std::nullopt,
                           false, std::nullopt, service};
}

bool choice_can_take(const PendingDeckChoice& choice, const Card& card) {
  if (choice.purpose == DeckChoicePurpose::Bottle) {
    return bottle_can_take(card, bottle_of(choice.relic));
  }
  // Dolly's Mirror: gridSelectScreen.open(masterDeck, …) — every card, curses
  // and bottled cards included (§6.31).
  if (choice.purpose == DeckChoicePurpose::Duplicate) return true;
  if (std::find(choice.staged_uids.begin(), choice.staged_uids.end(),
                card.uid) != choice.staged_uids.end()) {
    return false;  // already picked
  }
  // A grid listed when it opened: a card that joined the deck since is not on
  // it (Neow's curse, neow.md §5).
  if (choice.eligible_uids &&
      std::find(choice.eligible_uids->begin(), choice.eligible_uids->end(),
                card.uid) == choice.eligible_uids->end()) {
    return false;
  }
  // Upgrade: getUpgradableCards, which keeps bottled cards (the Bottle follows
  // the upgrade, bottledCardUpgradeCheck).
  if (choice.purpose == DeckChoicePurpose::Upgrade) {
    Card probe = card;
    return upgrade_card_in_place(probe);
  }
  // Remove, Transform, Offer, Store: getPurgeableCards. A relic's keeps
  // bottled cards (Empty Cage, Astrolabe); an event's, the shop's removal and
  // Toke wrap it in getGroupWithoutBottledCards.
  if (!is_purgeable(card)) return false;
  const bool keeps_bottled =
      !choice.event.has_value() && choice.service == DeckChoiceService::None;
  return keeps_bottled || card.bottle == Bottle::None;
}

}  // namespace

std::vector<CardId> RunState::deck_choice_candidates() const {
  std::vector<CardId> ids;
  if (pending_deck_choices.empty()) return ids;
  const PendingDeckChoice& choice = pending_deck_choices.front();
  for (const Card& card : master_deck) {
    if (!choice_can_take(choice, card)) continue;
    if (std::find(ids.begin(), ids.end(), card.card_id) == ids.end()) {
      ids.push_back(card.card_id);
    }
  }
  std::sort(ids.begin(), ids.end());
  return ids;
}

bool RunState::resolve_deck_choice(CardId id) {
  if (pending_deck_choices.empty()) return false;
  PendingDeckChoice& choice = pending_deck_choices.front();
  // Copies of one CardId are interchangeable (v2-spec §6.2), except that a
  // Remove or Transform can take a bottled copy; it takes an unbottled one
  // when there is one (Rob, relic-effects.md §6.30 P2). A Bottle cannot take a
  // bottled card at all, so for it this is simply the first eligible copy.
  int pick = -1;
  for (int i = 0; i < static_cast<int>(master_deck.size()); ++i) {
    const Card& card = master_deck[i];
    if (card.card_id != id || !choice_can_take(choice, card)) continue;
    if (pick < 0 || (master_deck[pick].bottle != Bottle::None &&
                     card.bottle == Bottle::None)) {
      pick = i;
    }
  }
  if (pick < 0) return false;

  // A service grid runs the service on the chosen copy: off the queue first,
  // because each service refuses while a choice is open.
  if (choice.service != DeckChoiceService::None) {
    const DeckChoiceService service = choice.service;
    pending_deck_choices.erase(pending_deck_choices.begin());
    switch (service) {
      case DeckChoiceService::ShopRemoval:
        return buy_card_removal(pick);
      case DeckChoiceService::Smith:
        return rest_smith(pick);
      case DeckChoiceService::Toke:
        return rest_toke(pick);
      case DeckChoiceService::None:
        break;
    }
    return false;
  }

  if (choice.purpose == DeckChoicePurpose::Duplicate) {
    // makeStatEquivalentCopy with the bottle flags cleared, then obtained, so
    // Omamori, Ceramic Fish, Darkstone Periapt and the Eggs see it; add_card
    // mints its uid. Every copy of a CardId gives the same copy, so which one
    // was picked does not matter (§6.31). Off the queue first, as below.
    Card copy = master_deck[pick];
    copy.bottle = Bottle::None;
    pending_deck_choices.erase(pending_deck_choices.begin());
    add_card(copy);
    if (pending_deck_choices.empty() && leave_room_after_deck_choice) {
      leave_room_after_deck_choice = false;
      leave_room();
    }
    return true;
  }

  if (choice.purpose == DeckChoicePurpose::Bottle) {
    master_deck[pick].bottle = bottle_of(choice.relic);
  } else {
    choice.staged_uids.push_back(master_deck[pick].uid);
    if (static_cast<int>(choice.staged_uids.size()) < choice.picks) {
      return true;  // more picks to make before anything happens
    }
    // Copied out: apply_deck_change adds cards, and the queue's front must be
    // gone before the last answer can let the room exit.
    const PendingDeckChoice done = choice;
    pending_deck_choices.erase(pending_deck_choices.begin());
    if (done.neow) {
      apply_neow_deck_change(done.purpose, done.staged_uids);
    } else if (done.event) {
      apply_event_deck_change(done.purpose, done.staged_uids);
    } else {
      apply_deck_change(done.purpose, done.relic, done.staged_uids);
    }
    if (pending_deck_choices.empty() && leave_room_after_deck_choice) {
      leave_room_after_deck_choice = false;
      leave_room();
    }
    return true;
  }
  pending_deck_choices.erase(pending_deck_choices.begin());
  if (pending_deck_choices.empty() && leave_room_after_deck_choice) {
    leave_room_after_deck_choice = false;
    leave_room();
  }
  return true;
}

bool RunState::cancel_deck_choice() {
  if (pending_deck_choices.empty()) return false;
  if (!pending_deck_choices.front().cancellable()) return false;
  pending_deck_choices.erase(pending_deck_choices.begin());
  return true;
}

void RunState::apply_deck_change(DeckChoicePurpose purpose, RelicId relic,
                                 const std::vector<int>& uids) {
  // The relic's own stream (RngStream::RelicEffect), as War Paint's upgrades.
  // StS draws Astrolabe's transforms from miscRng; the distribution is the
  // game's, the stream is ours.
  std::mt19937 rng = make_stream(run_seed, RngStream::RelicEffect,
                                 static_cast<uint32_t>(relic));
  for (int uid : uids) {
    const auto it =
        std::find_if(master_deck.begin(), master_deck.end(),
                     [uid](const Card& card) { return card.uid == uid; });
    if (it == master_deck.end()) continue;
    const Card old = *it;
    // masterDeck.removeCard: Parasite's 3 Max HP on the way out, for a
    // transform as for a removal (wiki.gg).
    if (!remove_card_from_deck(static_cast<int>(it - master_deck.begin()),
                               /*allow_bottled=*/true)) {
      continue;
    }
    if (purpose == DeckChoicePurpose::Transform) {
      // transformCard(card, autoUpgrade = true, rng), then obtained: a fresh
      // card with no bottle, through add_card — the Eggs and Ceramic Fish.
      Card fresh{draw_from(transform_pool(old.card_id), rng)};
      upgrade_card_in_place(fresh);
      add_card(fresh);
    }
  }
}

bool RunState::relic_can_spawn(RelicId id) const {
  // Decompiled canSpawn. Flame and Lightning want a NON-basic card of their
  // type, so no Bottle can spawn on a starter deck; Tornado wants any Power
  // (CardHelper.hasCardType). The floor gates on these three all clear Act 1.
  const auto deck_has = [&](CardType type, bool non_basic) {
    for (const Card& card : master_deck) {
      if (CARD_DATABASE.at(card.card_id).type != type) continue;
      if (non_basic && is_basic_card(card.card_id)) continue;
      return true;
    }
    return false;
  };
  switch (id) {
    case RelicId::BottledFlame: return deck_has(CardType::Attack, true);
    case RelicId::BottledLightning: return deck_has(CardType::Skill, true);
    case RelicId::BottledTornado: return deck_has(CardType::Power, false);

    // `!(getCurrRoom() instanceof ShopRoom)`: never stocked on a shop shelf
    // (wiki.gg: Maw Bank "cannot be bought from the Merchant"). enter_room sets
    // the phase before generate_shop runs, so the phase is the room here.
    case RelicId::TheCourier:
    case RelicId::MawBank:
    case RelicId::OldCoin:
    case RelicId::SmilingMask:
      return phase != Phase::Shop;

    // Fewer than two of the three campfire relics HELD. wiki.gg says "once two
    // have been OFFERED", which the decompiled gate does not say: it counts
    // relics held, and a skipped offer leaves the third reachable (§6.24).
    case RelicId::Girya:
    case RelicId::PeacePipe:
    case RelicId::Shovel:
      return campfire_relics_held() < kMaxCampfireRelics;

    default: return true;
  }
}

int RunState::campfire_relics_held() const {
  return static_cast<int>(has_relic(RelicId::Girya)) +
         static_cast<int>(has_relic(RelicId::PeacePipe)) +
         static_cast<int>(has_relic(RelicId::Shovel));
}

bool RunState::remove_card_from_deck(int index, bool allow_bottled) {
  if (index < 0 || index >= static_cast<int>(master_deck.size())) return false;
  const CardData& data = CARD_DATABASE.at(master_deck[index].card_id);
  // Curse of the Bell: "cannot be removed from your deck", and per the wiki it
  // cannot be transformed either — the same gate, since a transform removes.
  if (data.cannot_be_removed) return false;
  // A bottled card cannot be removed either (wiki.gg). StS's removal screens —
  // the shop's and Peace Pipe's Toke — list getGroupWithoutBottledCards, so
  // the copy is never offered; refusing it here covers both. Empty Cage and
  // Astrolabe list getPurgeableCards instead, which keeps bottled cards.
  if (!allow_bottled && master_deck[index].bottle != Bottle::None) return false;

  // Parasite: 3 Max HP when it leaves the MASTER DECK (decompiled
  // Parasite.onRemoveFromMasterDeck -> decreaseMaxHealth(3)). Not on exhaust,
  // which is why Blue Candle is the intended out.
  const int penalty = data.max_hp_loss_on_removal;
  master_deck.erase(master_deck.begin() + index);
  if (penalty > 0) lose_max_hp(penalty);
  return true;
}

int RunState::upgrade_random_cards(std::optional<CardType> type, int count,
                                   RelicId source) {
  // Indexed by the relic's own id (see RngStream::RelicEffect): two relics can
  // be picked up on the same floor, so a floor index would give both the same
  // upgrades.
  std::mt19937 rng =
      make_stream(run_seed, RngStream::RelicEffect,
                  static_cast<uint32_t>(source));
  return upgrade_random_cards(type, count, rng);
}

int RunState::upgrade_random_cards(std::optional<CardType> type, int count,
                                   std::mt19937& rng) {
  // Eligible = right type AND actually upgradable. A deck of already-upgraded
  // Strikes leaves War Paint nothing to do, which is a real outcome rather than
  // an error.
  //
  // No type means every upgradable card is eligible — Tiny House, which shuffles
  // all of them together rather than filtering.
  std::vector<int> eligible;
  for (size_t i = 0; i < master_deck.size(); ++i) {
    if (type && CARD_DATABASE.at(master_deck[i].card_id).type != *type) continue;
    Card probe = master_deck[i];
    if (upgrade_card_in_place(probe)) eligible.push_back(static_cast<int>(i));
  }

  // Drawn WITHOUT REPLACEMENT, the same discipline as card rewards and shop
  // stock: a retry loop would consume a variable number of draws and shift
  // every later roll in the run.
  int upgraded = 0;
  for (int n = 0; n < count && !eligible.empty(); ++n) {
    const size_t pick = std::uniform_int_distribution<size_t>(
        0, eligible.size() - 1)(rng);
    if (upgrade_card_in_place(master_deck[eligible[pick]])) ++upgraded;
    eligible.erase(eligible.begin() + static_cast<long>(pick));
  }
  return upgraded;
}

bool RunState::obtain_relic(RelicId id) {
  if (has_relic(id)) return false;
  relics.push_back(HeldRelic{id, 0});

  // Out of its pool (Rob, §6.32 P2). Every tier relic a run holds was popped
  // to get it, so in a run this finds nothing; a hand-built state that is
  // given a relic must not draw it again.
  std::vector<RelicId>& pool = relic_pools[static_cast<int>(relic_tier(id))];
  pool.erase(std::remove(pool.begin(), pool.end(), id), pool.end());

  // Pickup effects (§3.2). These fire once, the moment the relic is taken —
  // they are not combat triggers and do not go through the action queue,
  // because there is no fight to queue into.
  switch (id) {
    // Potion Belt widens the belt the moment it is picked up, so a potion that
    // would not have fit a second ago now does.
    case RelicId::PotionBelt:
      potion_slots += 2;
      break;

    case RelicId::Strawberry: gain_max_hp(7); break;
    case RelicId::Pear: gain_max_hp(10); break;
    case RelicId::Mango: gain_max_hp(14); break;

    case RelicId::LeesWaffle:
      // +7 Max HP *and* a full heal — not the same as the other three, whose
      // heal is only the incidental Max-HP one.
      gain_max_hp(7);
      hp = max_hp;
      break;

    case RelicId::WarPaint:
      upgrade_random_cards(CardType::Skill, 2, id);
      break;
    case RelicId::Whetstone:
      upgrade_random_cards(CardType::Attack, 2, id);
      break;

    // The Eggs upgrade what is ALREADY on offer, not only what comes later.
    // Two StS paths, one line here: onEquip previews the pending card reward,
    // and StoreRelic.purchaseRelic previews the shop shelf. Each list is empty
    // outside its own phase, so walking both is exact.
    //
    // An elite that drops an Egg therefore upgrades that fight's card reward:
    // end_combat collects the relic before the player can take a card, which is
    // StS's "take the relic first" order (§6.19).
    case RelicId::FrozenEgg:
    case RelicId::MoltenEgg:
    case RelicId::ToxicEgg:
      for (Card& offer : card_reward) apply_egg_upgrades(offer);
      for (std::vector<Card>& queued : queued_card_rewards) {
        for (Card& offer : queued) apply_egg_upgrades(offer);
      }
      for (ShopItem& item : shop_cards) apply_egg_upgrades(item.card);
      break;

    // The charges live on the counter. StS's constructor sets it to 2; ours
    // defaults to 0, which would read as already spent.
    case RelicId::Matryoshka:
      held_relic(id)->counter = kMatryoshkaCharges;
      break;

    // The same, at 3 (WingBoots' constructor).
    case RelicId::NeowsLament:
      held_relic(id)->counter = kNeowsLamentCombats;
      break;

    case RelicId::WingBoots:
      held_relic(id)->counter = kWingBootsCharges;
      break;

    // And at 1 (NlothsMask's constructor). open_chest spends it.
    case RelicId::NlothsHungryFace:
      held_relic(id)->counter = kNlothsHungryFaceCharges;
      break;

    // And at 2 (Omamori's constructor). add_card spends them (curse-effects.md
    // §6.3).
    case RelicId::Omamori:
      held_relic(id)->counter = kOmamoriCharges;
      break;

    // Empty Cage and Astrolabe (§6.30): a grid select over the purgeable cards,
    // exactly N, no cancel — unless there are N or fewer, which are all taken
    // at once.
    case RelicId::EmptyCage:
    case RelicId::Astrolabe: {
      const DeckChoicePurpose purpose = id == RelicId::Astrolabe
                                            ? DeckChoicePurpose::Transform
                                            : DeckChoicePurpose::Remove;
      const int picks =
          id == RelicId::Astrolabe ? kAstrolabeCards : kEmptyCageCards;
      const std::vector<int> purgeable = purgeable_card_indices();
      if (static_cast<int>(purgeable.size()) <= picks) {
        std::vector<int> uids;
        for (int i : purgeable) uids.push_back(master_deck[i].uid);
        apply_deck_change(purpose, id, uids);
      } else {
        pending_deck_choices.push_back(
            PendingDeckChoice{purpose, id, picks, {}, std::nullopt, false,
                              std::nullopt, DeckChoiceService::None});
      }
      break;
    }

    // Pandora's Box (§6.30): every starter Strike and Defend — upgraded and
    // bottled too, not Bash — leaves the deck, straight from the list as StS
    // does, and as many returnTrulyRandomCards arrive: uniform over the class
    // pools, which hold no starter card because starters are BASIC. No choice;
    // StS shows a confirmation grid.
    case RelicId::PandorasBox: {
      int count = 0;
      for (auto it = master_deck.begin(); it != master_deck.end();) {
        const CardId base = it->card_id;
        if (base == CardId::Strike || base == CardId::StrikePlus ||
            base == CardId::Defend || base == CardId::DefendPlus) {
          it = master_deck.erase(it);
          ++count;
        } else {
          ++it;
        }
      }
      std::mt19937 rng = make_stream(run_seed, RngStream::RelicEffect,
                                     static_cast<uint32_t>(id));
      const std::vector<CardId> pool = class_card_pool();
      // add_card applies the Eggs (StS's onPreviewObtainCard) and Ceramic Fish.
      for (int i = 0; i < count; ++i) add_card(Card{draw_from(pool, rng)});
      break;
    }

    // Calling Bell (curse-effects.md §6.3, Rob D4): Curse of the Bell first,
    // through add_card, so an Omamori or Darkstone Periapt ALREADY held acts on
    // it. Then a Common, an Uncommon and a Rare relic, granted as the engine
    // grants chest and elite relics (v2-spec.md §6.4) rather than on StS's
    // reward screen. Because they arrive after the curse, an Omamori or
    // Darkstone among them is too late for it (wiki.gg, both relics).
    // returnRandomScreenlessRelic redraws past the four relics that open a
    // screen on pickup. All three are drawn before any is obtained, as StS
    // puts all three on the screen first.
    case RelicId::CallingBell: {
      add_card(Card{CardId::CurseOfTheBell});
      // CallingBell.update opens combatRewardScreen, whose setupItemReward
      // rolls a card reward, then clears it for the three relics: the roll
      // moves the rarity counter and the card stream, and is never shown. At
      // the room's odds, Neow's being the default 3/37 (RewardSource::Event):
      // Neow is the only place Act 1 hands out a boss relic (neow.md §2.3).
      roll_card_reward(RewardSource::Event);  // rolled, then cleared
      std::vector<RelicId> granted;
      for (RelicTier tier :
           {RelicTier::Common, RelicTier::Uncommon, RelicTier::Rare}) {
        if (const std::optional<RelicId> drawn = draw_screenless_relic(tier)) {
          granted.push_back(*drawn);
        }
      }
      for (RelicId relic : granted) obtain_relic(relic);
      break;
    }

    // Cauldron (potion-effects.md §6.2, Rob W2): five uniform draws over every
    // potion, on the floor's potion stream, onto a reward screen. StS opens
    // that screen with open(), whose setupItemReward rolls a card reward that
    // onEquip then removes; the roll is kept for its effect on the rarity
    // counter, at shop odds. The offer the player may already be looking at is
    // left as it was.
    case RelicId::Cauldron: {
      std::vector<PotionId> brewed;
      for (int i = 0; i < kCauldronPotions; ++i) {
        brewed.push_back(any_potion(potion_rng_for_floor()));
      }
      roll_card_reward(RewardSource::Shop);  // rolled, then removed
      offer_potion_rewards(brewed);
      break;
    }

    // Orrery (§6.31): four addCardToRewards and setupItemReward's fifth, all
    // rolled now at the shop's odds and shown over the shop, which they cover
    // until the last is resolved. Shop-only, so RewardSource::Shop.
    case RelicId::Orrery:
      for (int i = 0; i < kOrreryCardRewards; ++i) {
        queue_card_reward(roll_card_reward(RewardSource::Shop));
      }
      break;

    // Dolly's Mirror (§6.31): a grid select over the whole master deck, one
    // card, no cancel; resolve_deck_choice copies it. Queued only when there
    // is a card to copy, as the Bottles are.
    case RelicId::DollysMirror:
      if (!master_deck.empty()) {
        pending_deck_choices.push_back(
            PendingDeckChoice{DeckChoicePurpose::Duplicate, id, 1, {},
                              std::nullopt, false, std::nullopt,
                              DeckChoiceService::None});
      }
      break;

    // The Bottles open a forced choice over the deck (§6.23). StS opens it only
    // when a candidate exists; with none, the relic is simply held. Spawn
    // gating makes that unreachable for a DRAWN Bottle, but the check keeps an
    // empty choice from ever being queued.
    //
    // Checked against THIS relic, not via deck_choice_candidates(), which
    // answers for the front of the queue — a second Bottle from the same chest
    // would otherwise be judged by the first one's card type.
    case RelicId::BottledFlame:
    case RelicId::BottledLightning:
    case RelicId::BottledTornado: {
      const Bottle b = bottle_of(id);
      const bool any = std::any_of(
          master_deck.begin(), master_deck.end(),
          [b](const Card& card) { return bottle_can_take(card, b); });
      if (any) {
        pending_deck_choices.push_back(
            PendingDeckChoice{DeckChoicePurpose::Bottle, id});
      }
      break;
    }

    // Straight through gain_gold, so Ectoplasm refuses it exactly as it refuses
    // every other gain. StS routes this through player.gainGold for the same
    // reason.
    case RelicId::OldCoin:
      gain_gold(kOldCoinGold);
      break;

    case RelicId::TinyHouse: {
      // FIVE payouts in StS: one random upgrade, +5 Max HP, 50 gold, a potion,
      // and a CARD REWARD.
      //
      // The card is easy to miss in the source, and this code first shipped
      // claiming the game does not grant one. It does. onEquip adds only gold
      // and a potion, then calls combatRewardScreen.open — and open() calls
      // setupItemReward(), which is what appends the card reward, for every
      // room that is not a Treasure or Rest room. An absent line in onEquip is
      // not an absent effect (CLAUDE.md: only reading proves absence).
      upgrade_random_cards(std::nullopt, 1, id);
      gain_max_hp(kTinyHouseMaxHp);
      gain_gold(kTinyHouseGold);

      // A FLAT draw over every potion, not the rarity-weighted roll a combat
      // drop uses: getRandomPotion picks uniformly from the whole potion list.
      //
      // This stream is seeded identically to the one upgrade_random_cards just
      // built, since both index RelicEffect by this relic's id, so the potion
      // and the upgrade are drawn from the same first value. They land in
      // different ranges and so look independent; it is an artifact of each
      // helper owning its own generator, recorded rather than hidden.
      std::mt19937 rng = make_stream(run_seed, RngStream::RelicEffect,
                                     static_cast<uint32_t>(id));
      const PotionId rolled = static_cast<PotionId>(
          std::uniform_int_distribution<int>(0, kNumPotions - 1)(rng));
      // A full belt, or Sozu, means the potion is simply lost — obtain_potion
      // is the single authority on that, the same as every other award.
      obtain_potion(rolled);

      // The card reward, at the room's odds: Neow's, the default 3/37
      // (RewardSource::Event), since Neow is the only place Act 1 hands out a
      // boss relic (neow.md §2.3). Kept, unlike Calling Bell's and Neow's
      // potions' rolls. Neow ends when it closes.
      queue_card_reward(roll_card_reward(RewardSource::Event));
      break;
    }

    default:
      break;
  }
  return true;
}

bool RunState::obtain_potion(PotionId id) {
  // Sozu means no potions at all; the belt being full is an ordinary and
  // deliberate part of play rather than a failure.
  if (has_relic(RelicId::Sozu)) return false;
  if (static_cast<int>(potions.size()) >= potion_slots) return false;
  potions.push_back(id);
  return true;
}

bool RunState::discard_potion(int index) {
  if (has_pending_deck_choice() || potions_locked()) return false;
  if (index < 0 || index >= static_cast<int>(potions.size())) return false;
  potions.erase(potions.begin() + index);
  return true;
}

bool RunState::potions_locked() const {
  // `event` is the room's event until enter_room resets it, so this holds on
  // the map after We Meet Again and lifts in the next room.
  return event.id == EventId::WeMeetAgain;
}

std::mt19937& RunState::potion_rng_for_floor() {
  if (floor_potion_rng_floor != floor) {
    floor_potion_rng =
        make_stream(run_seed, RngStream::Potion, static_cast<uint32_t>(floor));
    floor_potion_rng_floor = floor;
  }
  return floor_potion_rng;
}

std::mt19937& RunState::card_rng_for_floor() {
  if (floor_card_rng_floor != floor) {
    floor_card_rng = make_stream(run_seed, RngStream::CardReward,
                                 static_cast<uint32_t>(floor));
    floor_card_rng_floor = floor;
  }
  return floor_card_rng;
}

std::mt19937& RunState::shop_rng_for_floor() {
  if (floor_shop_rng_floor != floor) {
    floor_shop_rng =
        make_stream(run_seed, RngStream::Shop, static_cast<uint32_t>(floor));
    floor_shop_rng_floor = floor;
  }
  return floor_shop_rng;
}

int RunState::potion_potency(PotionId id) const {
  const int base = potion_base_potency(id);
  return has_relic(RelicId::SacredBark) ? base * 2 : base;
}

void RunState::offer_potion_rewards(const std::vector<PotionId>& offered) {
  // RewardItem.claimReward with Sozu flashes the relic and consumes the
  // reward: nothing to choose, so nothing waits.
  if (has_relic(RelicId::Sozu)) return;
  std::vector<PotionId> all = pending_potion_rewards;
  all.insert(all.end(), offered.begin(), offered.end());
  // All fit: take them all. Holding a potion is never worse than leaving it,
  // since discard is free, so the automatic take decides nothing.
  const int free_slots = potion_slots - static_cast<int>(potions.size());
  if (static_cast<int>(all.size()) <= free_slots) {
    for (PotionId id : all) obtain_potion(id);
    pending_potion_rewards.clear();
    return;
  }
  pending_potion_rewards = all;
}

bool RunState::take_potion_reward(int index) {
  if (has_pending_deck_choice()) return false;
  if (index < 0 || index >= static_cast<int>(pending_potion_rewards.size())) {
    return false;
  }
  // claimReward returns false on a full belt and the reward stays.
  if (!obtain_potion(pending_potion_rewards[index])) return false;
  pending_potion_rewards.erase(pending_potion_rewards.begin() + index);
  return true;
}

bool RunState::close_potion_rewards() {
  if (pending_potion_rewards.empty()) return false;
  pending_potion_rewards.clear();
  return true;
}

void RunState::heal(int amount) {
  if (amount <= 0) return;
  hp = std::min(max_hp, hp + amount);
}

bool RunState::drink_potion(int index) {
  if (phase == Phase::Combat || has_pending_deck_choice() || potions_locked()) {
    return false;
  }
  if (index < 0 || index >= static_cast<int>(potions.size())) return false;
  const PotionId id = potions[index];
  // AbstractPotion.canUse is combat-only; these three override it.
  if (id != PotionId::BloodPotion && id != PotionId::FruitJuice &&
      id != PotionId::EntropicBrew) {
    return false;
  }

  // PotionPopUp: the potion's use, every relic's onUsePotion, then the slot
  // is freed. Entropic Brew's potions arrive as effects that run after that,
  // so it refills its own slot.
  std::vector<PotionId> brewed;
  switch (id) {
    case PotionId::BloodPotion:
      // (int)(maxHealth * potency / 100f); the integer form is exact (§5.4).
      heal(max_hp * potion_potency(id) / 100);
      break;
    case PotionId::FruitJuice:
      gain_max_hp(potion_potency(id));
      break;
    case PotionId::EntropicBrew:
      // Out of combat: unlimited (Fruit Juice can appear), one roll per belt
      // slot, and with Sozu nothing is rolled at all.
      if (!has_relic(RelicId::Sozu)) {
        for (int i = 0; i < potion_slots; ++i) {
          brewed.push_back(random_potion(potion_rng_for_floor(), false));
        }
      }
      break;
    default:
      break;
  }
  // Out of combat, so Magic Flower does not apply.
  if (has_relic(RelicId::ToyOrnithopter)) heal(kToyOrnithopterHeal);
  potions.erase(potions.begin() + index);
  for (PotionId p : brewed) obtain_potion(p);
  return true;
}

RelicTier relic_tier_standard(std::mt19937& rng) {
  const int roll = std::uniform_int_distribution<int>(0, 99)(rng);
  if (roll < kRelicTierChances[0]) return RelicTier::Common;
  if (roll < kRelicTierChances[0] + kRelicTierChances[1]) {
    return RelicTier::Uncommon;
  }
  return RelicTier::Rare;
}

RelicTier shop_relic_tier_for_roll(int roll) {
  if (roll < kShopRelicTierChances[0]) return RelicTier::Common;
  if (roll < kShopRelicTierChances[0] + kShopRelicTierChances[1]) {
    return RelicTier::Uncommon;
  }
  return RelicTier::Rare;
}

RelicTier shop_relic_tier(std::mt19937& rng) {
  return shop_relic_tier_for_roll(
      std::uniform_int_distribution<int>(0, 99)(rng));
}

std::optional<RelicId> RunState::draw_relic(RelicTier tier, PoolEnd end) {
  std::vector<RelicId>& pool = relic_pools[static_cast<int>(tier)];
  std::optional<RelicId> drawn;
  if (pool.empty()) {
    // Both of StS's variants fall through by calling returnRandomRelicKey,
    // so the next pool is taken from the FRONT even by a shop's back draw.
    switch (tier) {
      case RelicTier::Common:
      case RelicTier::Shop:
        drawn = draw_relic(RelicTier::Uncommon, PoolEnd::Front);
        break;
      case RelicTier::Uncommon:
        drawn = draw_relic(RelicTier::Rare, PoolEnd::Front);
        break;
      default:
        // Rare would give Circlet and boss Red Circlet; neither is in the
        // vocabulary (relic.h). Starter and special are never pooled.
        return std::nullopt;
    }
  } else if (end == PoolEnd::Front || tier == RelicTier::Boss) {
    // The boss pool is `remove(0)` in returnEndRandomRelicKey too.
    drawn = pool.front();
    pool.erase(pool.begin());
  } else {
    drawn = pool.back();
    pool.pop_back();
  }
  // Popped BEFORE the test, and not put back: a relic that cannot spawn now is
  // gone for the run. The retry is returnEndRandomRelicKey on the original
  // tier, so it takes the back. Each retry pops, so this ends.
  if (drawn && !relic_can_spawn(*drawn)) {
    return draw_relic(tier, PoolEnd::Back);
  }
  return drawn;
}

std::optional<RelicId> RunState::draw_screenless_relic(RelicTier tier) {
  // A loop over draw_relic, as returnRandomScreenlessRelic loops over
  // returnRandomRelicKey: each relic passed over has been popped.
  const auto opens_a_screen = [](RelicId id) {
    return id == RelicId::BottledFlame || id == RelicId::BottledLightning ||
           id == RelicId::BottledTornado || id == RelicId::Whetstone;
  };
  std::optional<RelicId> drawn = draw_relic(tier);
  while (drawn && opens_a_screen(*drawn)) drawn = draw_relic(tier);
  return drawn;
}

std::optional<RelicId> RunState::draw_noncampfire_relic(RelicTier tier) {
  const auto campfire = [](RelicId id) {
    return id == RelicId::Girya || id == RelicId::PeacePipe ||
           id == RelicId::Shovel;
  };
  std::optional<RelicId> drawn = draw_relic(tier);
  while (drawn && campfire(*drawn)) drawn = draw_relic(tier);
  return drawn;
}

void RunState::roll_potion_drop(int rewards_already_on_screen, bool grant,
                                bool no_chance) {
  // The floor's generator, continued — after a fight it is the one combat
  // handed back, so an Entropic Brew drunk there and this roll never share
  // numbers (§5.6).
  std::mt19937& rng = potion_rng_for_floor();

  // Elite and normal fights drop potions at the same rate — the fight's kind
  // does not enter into it, which is why this takes no RewardSource. The one
  // exception is a normal fight whose enemies all escaped: addPotionToRewards
  // leaves its base chance at 0 (thievery.md §1).
  //
  // The order is StS's and it matters: that 0 is the BASE, so White Beast
  // Statue's 100 still overrides it and the escaped fight drops a potion.
  int chance = no_chance ? 0 : 40 + potion_chance_bonus;
  if (has_relic(RelicId::WhiteBeastStatue)) chance = 100;

  // A reward screen already holding four things drops no potion (§4.2). This
  // couples potions to the gold and relic rewards rather than leaving them
  // independent. The card reward is not on the list yet (#47).
  //
  // Note this sets the chance to zero rather than returning: the roll still
  // happens and still MISSES, so the +10 drift applies. A suppressed screen
  // makes the next fight likelier to drop, exactly as the spec has it. Bailing
  // out early would quietly lower the cumulative drop rate of any run that hit
  // several full screens. A zero base chance misses the same way.
  if (rewards_already_on_screen >= 4) chance = 0;

  const int roll = std::uniform_int_distribution<int>(0, 99)(rng);
  if (roll >= chance) {
    // Missed: the next fight is likelier to drop one.
    potion_chance_bonus += 10;
    return;
  }

  // Hit: the chance goes DOWN. Symmetric drift, not a one-way pity counter.
  potion_chance_bonus -= 10;

  // returnRandomPotion(): rarity roll (65 / 25 / 10), then a draw.
  const PotionId drop = random_potion(rng, /*limited=*/false);

  // Onto the reward screen: taken at once if there is room, else it waits
  // for the player to make room (Rob W1, §6.3) — it is no longer lost.
  if (grant) offer_potion_rewards({drop});
}

ChestSize chest_size_for_roll(int size_roll) {
  if (size_roll < kChestSizeChances[0]) return ChestSize::Small;
  if (size_roll < kChestSizeChances[0] + kChestSizeChances[1]) {
    return ChestSize::Medium;
  }
  return ChestSize::Large;
}

RelicTier chest_tier_for_roll(ChestSize size, int roll) {
  const int s = static_cast<int>(size);
  const int common_chance = kChestTierChances[s][0];
  const int uncommon_chance = kChestTierChances[s][1];
  if (roll < common_chance) return RelicTier::Common;
  if (roll < common_chance + uncommon_chance) return RelicTier::Uncommon;
  return RelicTier::Rare;
}

bool chest_pays_gold(ChestSize size, int roll) {
  // The wiki states the rule directly: a chest gives gold only if it also rolled
  // the LOWEST rarity available to that chest size. Reading gold off the SAME
  // roll as the tier reproduces that exactly, because each size's gold band sits
  // inside its lowest-tier band — small 50 within common 75, medium 35 within
  // common 35, large 50 within uncommon 75 (a large chest has no common).
  //
  // So for a large chest this is a hard exclusion, not a tendency: a rare from a
  // large chest can never come with gold. Two independent rolls would leave both
  // marginals looking correct and silently break that.
  return roll < kChestGoldChances[static_cast<int>(size)];
}

int chest_gold_amount(ChestSize size, float unit) {
  // Java's float arithmetic one step at a time. Each step rounds to float, as
  // Java's does, and keeping the multiply and the add in separate statements
  // stops clang fusing them into one multiply-add, which Java never does.
  // Fusing would change a result only where start + offset falls within one
  // float step of a .5. The top of the range is such a place: in StS itself the
  // last 4 of nextFloat's 2^24 values pay 28 from a small chest and 83 from a
  // large one (treasure-room.md §6).
  const float amount =
      static_cast<float>(kChestGoldAmounts[static_cast<int>(size)]);
  const float start = amount * 0.9f;
  const float end = amount * 1.1f;
  const float offset = unit * (end - start);
  return gdx_round(start + offset);
}

namespace {

// The chest's size: the FIRST draw of its stream. open_chest and
// floor_chest_size both take it through here, so a chest shown closed and the
// chest that then opens are the same draw (treasure-room.md §4.4).
ChestSize roll_chest_size(std::mt19937& rng) {
  return chest_size_for_roll(std::uniform_int_distribution<int>(0, 99)(rng));
}

}  // namespace

ChestSize RunState::floor_chest_size() const {
  std::mt19937 rng =
      make_stream(run_seed, RngStream::Relic, static_cast<uint32_t>(floor));
  return roll_chest_size(rng);
}

// closed_chest alone says a chest is waiting: only entering a treasure room
// sets it, both answers clear it, and the map is shut in between, so it implies
// Phase::Treasure and a live run.
bool RunState::open_treasure_chest() {
  if (!closed_chest || has_pending_deck_choice()) return false;
  closed_chest.reset();
  open_chest();
  // A Bottled relic from the chest holds this exit until its deck choice is
  // answered, as on arrival (leave_room).
  leave_room();
  return true;
}

bool RunState::leave_chest_closed() {
  if (!closed_chest || has_pending_deck_choice()) return false;
  // Nothing is drawn: no curse, no relic popped off the pools, and Matryoshka
  // and N'loth's Hungry Face keep their charges for the next chest.
  closed_chest.reset();
  leave_room();
  return true;
}

void RunState::open_chest() {
  // Cursed Key (curse-effects.md §6.3): AbstractChest.open fires onChestOpen
  // BEFORE the chest rolls or adds anything, so the curse is in the deck before
  // the chest's relic — an Omamori from this chest cannot block it. A uniform
  // pick over CURSE_POOL, which is getCurse's ten. StS draws it from cardRng,
  // the card-reward stream; this is the floor's card stream, which a treasure
  // floor never otherwise draws from (Rob, D2). Every chest here is a non-boss
  // chest. With Cursed Key held the room waits for the player, who may leave
  // the chest closed instead (treasure-room.md, #55); this runs only once they
  // open it.
  if (has_relic(RelicId::CursedKey)) {
    add_card(Card{draw_from(CURSE_POOL, card_rng_for_floor())});
  }

  // The RELIC stream, not the treasure stream — §4 and RngStream's own comment
  // both assign a chest's relic here, and it is the stream the elite reward
  // already uses. The two relic sources agreeing matters more than the name:
  // drawing from Treasure needed a magic floor offset to dodge a collision with
  // award_combat_gold, which is a sign of using the wrong stream, not a fix.
  std::mt19937 rng =
      make_stream(run_seed, RngStream::Relic, static_cast<uint32_t>(floor));

  const ChestSize size = roll_chest_size(rng);

  // ONE roll decides both whether there is gold and which tier the relic is,
  // and the correlation that creates is the mechanic rather than a side effect
  // (see chest_pays_gold).
  const int roll = std::uniform_int_distribution<int>(0, 99)(rng);

  // Through gain_gold: a chest's gold is a reward item StS claims with
  // player.gainGold, so Ectoplasm refuses it. This was a bare `gold +=` that
  // Ectoplasm could not see. (No Golden Idol bonus — RewardItem skips it in a
  // TreasureRoom — and gain_gold applies none.)
  if (chest_pays_gold(size, roll)) {
    // The amount is drawn only when gold is paid, as AbstractChest.open draws
    // it, and before Matryoshka's roll below, so holding Matryoshka still
    // cannot change anything the chest rolls (treasure-room.md §6, #70).
    const float unit = std::uniform_real_distribution<float>(0.0f, 1.0f)(rng);
    gain_gold(chest_gold_amount(size, unit));
  }

  const RelicTier tier = chest_tier_for_roll(size, roll);

  // Matryoshka (§6.20). Its roll comes AFTER every chest roll above, so holding
  // it cannot change what the chest itself rolls — the stream is an interface.
  // Its relic is POPPED first, though: StS fires onChestOpen before the chest
  // adds its own relic (AbstractChest.open), so when both draw from one tier
  // Matryoshka's is the front relic and the chest's the next (§6.32). It is
  // obtained first too, and acquisition order is hook order later.
  //
  // The chest's relics in reward-list order: Matryoshka's, added in
  // onChestOpen, then the chest's own.
  std::vector<RelicId> relics_on_offer;

  // `counter > 0`, as StS checks it, which also rules out the spent -2.
  HeldRelic* matryoshka = held_relic(RelicId::Matryoshka);
  if (matryoshka && matryoshka->counter > 0) {
    --matryoshka->counter;
    if (matryoshka->counter == 0) matryoshka->counter = kMatryoshkaUsedUp;

    const RelicTier extra_tier =
        std::uniform_int_distribution<int>(0, 99)(rng) < kMatryoshkaCommonChance
            ? RelicTier::Common
            : RelicTier::Uncommon;
    if (const std::optional<RelicId> extra = draw_relic(extra_tier)) {
      relics_on_offer.push_back(*extra);
    }
  }
  if (const std::optional<RelicId> chest_relic = draw_relic(tier)) {
    relics_on_offer.push_back(*chest_relic);
  }

  // N'loth's Hungry Face (onChestOpenAfter, after the chest has added its
  // relic): removeOneRelicFromRewards takes the FIRST relic on the list, so
  // with Matryoshka it is Matryoshka's that goes and the chest's own stays.
  // The charge is spent whether or not a relic was there to take. Every chest
  // here is a non-boss chest. Nothing is drawn differently, so the stream is
  // the same with or without the relic.
  HeldRelic* face = held_relic(RelicId::NlothsHungryFace);
  if (face && face->counter > 0) {
    --face->counter;
    if (!relics_on_offer.empty()) relics_on_offer.erase(relics_on_offer.begin());
    if (face->counter == 0) face->counter = kNlothsHungryFaceUsedUp;
  }

  for (RelicId id : relics_on_offer) obtain_relic(id);
}

void RunState::award_combat_gold(RewardSource source) {
  std::mt19937 rng =
      make_stream(run_seed, RngStream::Treasure, static_cast<uint32_t>(floor));

  int amount;
  switch (source) {
    case RewardSource::Elite:
      amount = std::uniform_int_distribution<int>(25, 35)(rng);
      break;
    case RewardSource::Boss:
      amount = 100 + std::uniform_int_distribution<int>(-5, 5)(rng);
      break;
    case RewardSource::Monster:
    default:
      amount = std::uniform_int_distribution<int>(10, 20)(rng);
      break;
  }
  gain_gold_reward(amount);
}

void RunState::gain_gold_reward(int amount) {
  // Golden Idol: +25%, rounding the BONUS to nearest and adding it — not
  // rounding the whole 1.25x product. The two agree on most values and are not
  // the same operation, so the reference's form is reproduced exactly. On the
  // reward's TOTAL: addGoldToRewards merges into one reward and
  // incrementGold re-applies the bonus to the sum, so an event's two amounts
  // are rounded once, together.
  if (has_relic(RelicId::GoldenIdol)) {
    amount += static_cast<int>(
        std::lround(static_cast<float>(amount) * kGoldenIdolBonus));
  }

  // Ectoplasm is applied by gain_gold, LAST, so it overrides Golden Idol rather
  // than racing it — a run holding both gains nothing, which is the only
  // reading that makes sense of "you can no longer gain Gold".
  gain_gold(amount);
}

void RunState::gain_gold(int amount) {
  if (amount <= 0) return;
  // The single gold-gain path, so Ectoplasm cannot be forgotten by a new
  // caller. Golden Idol deliberately does NOT live here: in StS its +25% is
  // applied to a combat's REWARD pile, so Hand of Greed's kill gold — which
  // comes straight through here — is not boosted by it.
  if (has_relic(RelicId::Ectoplasm)) return;
  gold += amount;
}

void RunState::spend_gold(int amount) {
  // A zero-gold payment is not a spend, so it does not trip Maw Bank. Callers
  // have already checked they can afford the price; this debits and notifies
  // rather than authorising, so it does not re-check affordability either.
  if (amount <= 0) return;
  // loseGold floors gold at 0 (Rob B3).
  gold = std::max(0, gold - amount);

  // Maw Bank stops the first time gold is spent AT A SHOP. MawBank.onSpendGold
  // itself has no room check; the check is one call up, in loseGold, which
  // calls onSpendGold only `instanceof ShopRoom` (events.md §4.3). An earlier
  // version of this comment read the relic alone and concluded "on anything".
  // Every caller of this function is a shop purchase; gold lost anywhere else
  // goes through lose_gold.
  if (HeldRelic* maw = held_relic(RelicId::MawBank)) {
    maw->counter = kMawBankUsedUp;
  }
}

void RunState::lose_gold(int amount) {
  if (amount <= 0) return;
  // loseGold floors gold at 0 (Rob B3). No caller can reach it today: every
  // event's cost is capped at the gold held or gated on it.
  gold = std::max(0, gold - amount);
}

std::vector<int> RunState::smithable_cards() const {
  std::vector<int> indices;
  for (size_t i = 0; i < master_deck.size(); ++i) {
    // is_upgradable covers both the ordinary "+" edge and a rung ladder's top,
    // where Searing Blow stays upgradable forever.
    Card probe = master_deck[i];
    if (upgrade_card_in_place(probe)) indices.push_back(static_cast<int>(i));
  }
  return indices;
}

namespace {

bool offers(const std::vector<RestOption>& options, RestOption option) {
  return std::find(options.begin(), options.end(), option) != options.end();
}

}  // namespace

// The grids open over the campfire, and not while a Dream Catcher reward
// waits after resting: that rest site has already been used.
bool RunState::open_smith() {
  if (has_pending_deck_choice() || !card_reward.empty()) return false;
  if (!offers(rest_options(), RestOption::Smith)) return false;
  pending_deck_choices.push_back(service_grid(DeckChoiceService::Smith));
  return true;
}

bool RunState::open_toke() {
  if (has_pending_deck_choice() || !card_reward.empty()) return false;
  if (!offers(rest_options(), RestOption::Toke)) return false;
  pending_deck_choices.push_back(service_grid(DeckChoiceService::Toke));
  return true;
}

bool RunState::leave_campfire() {
  if (has_pending_deck_choice() || !card_reward.empty()) return false;
  if (phase != Phase::Rest || !rest_options().empty()) return false;
  leave_room();
  return true;
}

std::vector<RestOption> RunState::rest_options() const {
  std::vector<RestOption> options;
  if (phase != Phase::Rest) return options;
  for (RestOption option : campfire_buttons()) {
    if (rest_unusable(option) == RestUnusable::None) options.push_back(option);
  }
  return options;
}

std::vector<RestOption> RunState::campfire_buttons() const {
  // Lift / Toke / Dig are unlocked by Girya / Peace Pipe / Shovel.
  std::vector<RestOption> buttons = {RestOption::Rest, RestOption::Smith};
  if (has_relic(RelicId::Girya)) buttons.push_back(RestOption::Lift);
  if (has_relic(RelicId::PeacePipe)) buttons.push_back(RestOption::Toke);
  if (has_relic(RelicId::Shovel)) buttons.push_back(RestOption::Dig);
  return buttons;
}

RestUnusable RunState::rest_unusable(RestOption option) const {
  switch (option) {
    case RestOption::Rest:
      // Coffee Dripper removes Rest outright — the only thing that can.
      return has_relic(RelicId::CoffeeDripper) ? RestUnusable::CoffeeDripper
                                               : RestUnusable::None;
    case RestOption::Smith:
      // Fusion Hammer forbids it; else it drops out when there is nothing left
      // to upgrade.
      if (has_relic(RelicId::FusionHammer)) return RestUnusable::FusionHammer;
      return smithable_cards().empty() ? RestUnusable::NothingToUpgrade
                                       : RestUnusable::None;
    case RestOption::Lift:
      // Girya is capped: three uses, tracked on the relic's own counter.
      return girya_uses() < kGiryaMaxUses ? RestUnusable::None
                                          : RestUnusable::GiryaUsedUp;
    case RestOption::Toke:
      // PeacePipe.addCampfireOption: usable while getGroupWithoutBottledCards(
      // getPurgeableCards()) is not empty. A deck of only bottled cards and
      // Curse of the Bell has nothing Toke could take.
      return std::any_of(master_deck.begin(), master_deck.end(),
                         [](const Card& c) {
                           return is_purgeable(c) && c.bottle == Bottle::None;
                         })
                 ? RestUnusable::None
                 : RestUnusable::NothingToRemove;
    case RestOption::Dig:
      return RestUnusable::None;
  }
  return RestUnusable::None;
}

int RunState::girya_uses() const {
  for (const HeldRelic& r : relics) {
    if (r.id == RelicId::Girya) return r.counter;
  }
  return 0;
}

bool RunState::rest_heal() {
  if (has_pending_deck_choice()) return false;
  if (phase != Phase::Rest) return false;
  if (has_relic(RelicId::CoffeeDripper)) return false;  // not an option at all

  int healed = rest_heal_amount(max_hp);
  // Regal Pillow: a FLAT extra 15, added after the percentage rather than
  // folded into it. Scaling the fraction instead would make the bonus depend on
  // Max HP, which it does not.
  if (has_relic(RelicId::RegalPillow)) healed += kRegalPillowHeal;
  hp = std::min(max_hp, hp + healed);

  // Dream Catcher fires on REST specifically, not on any campfire option — the
  // wiki is explicit, and it is why this sits here rather than in leave_room.
  // The card reward is generated before leaving, so the room exits into the
  // reward screen the way a fight does.
  if (has_relic(RelicId::DreamCatcher)) {
    generate_card_reward(RewardSource::Monster);
    return true;  // leave_room happens when the reward is taken or skipped
  }
  leave_room();
  return true;
}

bool RunState::rest_smith(int index) {
  if (has_pending_deck_choice()) return false;
  if (phase != Phase::Rest) return false;
  if (has_relic(RelicId::FusionHammer)) return false;
  if (index < 0 || index >= static_cast<int>(master_deck.size())) return false;
  // Mutates the master deck directly: a campfire smith is permanent and never
  // passes through a fight, which is why it needs no write-back machinery.
  if (!upgrade_card_in_place(master_deck[index])) return false;
  leave_room();
  return true;
}

bool RunState::rest_lift() {
  if (has_pending_deck_choice()) return false;
  if (phase != Phase::Rest) return false;
  if (!has_relic(RelicId::Girya) || girya_uses() >= kGiryaMaxUses) return false;

  // The counter IS the Strength. Girya grants "1 Strength at the start of every
  // combat" per Lift used, so the relic's run-scoped counter is read at combat
  // start rather than a separate permanent-Strength field being kept in sync.
  for (HeldRelic& r : relics) {
    if (r.id == RelicId::Girya) ++r.counter;
  }
  leave_room();
  return true;
}

bool RunState::rest_toke(int index) {
  if (has_pending_deck_choice()) return false;
  if (phase != Phase::Rest) return false;
  if (!has_relic(RelicId::PeacePipe)) return false;
  // A refused removal does not consume the rest site: in StS the card simply
  // cannot be picked on the Toke screen, so the option is still there.
  if (!remove_card_from_deck(index)) return false;
  leave_room();
  return true;
}

bool RunState::rest_dig() {
  if (has_pending_deck_choice()) return false;
  if (phase != Phase::Rest) return false;
  if (!has_relic(RelicId::Shovel)) return false;

  // Dig gives a relic on the standard tier roll, the same distribution an elite
  // pays — NOT the chest's size-based one (§4.0.1), which is a different
  // mechanic that happens to share three numbers.
  std::mt19937 rng =
      make_stream(run_seed, RngStream::Relic, static_cast<uint32_t>(floor));
  if (const std::optional<RelicId> drawn =
          draw_relic(relic_tier_standard(rng))) {
    obtain_relic(*drawn);
  }
  leave_room();
  return true;
}

namespace {

// The Ironclad pool of one rarity, filtered to one card type. A shop's slots
// are typed — two attacks, two skills, one power — so it draws from these
// rather than from a rarity pool wholesale.
std::vector<CardId> pool_of(CardRarity rarity, CardType type) {
  const std::vector<CardId>& pool = rarity == CardRarity::Rare
                                        ? IRONCLAD_RARE_POOL
                                        : rarity == CardRarity::Uncommon
                                              ? IRONCLAD_UNCOMMON_POOL
                                              : IRONCLAD_COMMON_POOL;
  std::vector<CardId> out;
  for (CardId id : pool) {
    if (CARD_DATABASE.at(id).type == type) out.push_back(id);
  }
  return out;
}

}  // namespace

// What a CARD REWARD draws from at one rarity. Prismatic Shard widens it to
// include the Colorless cards of that rarity.
//
// Deliberately NOT pool_of, and deliberately not a change to it: pool_of feeds
// the shop's typed slots, and Prismatic Shard does not touch shop stock. StS
// puts the check inside the reward loop only (AbstractDungeon's
// `player.hasRelic("PrismaticShard") ? CardLibrary.getAnyColorCard(rarity)
// : AbstractDungeon.getCard(rarity)`), and the relic appears in exactly three
// files of the decompiled game, none of them shop generation.
//
// `getAnyColorCard` filters out only Curse, Status and locked cards and applies
// NO colour filter, so in the real game this is every character's cards plus
// Colorless. The other three characters are outside this vocabulary by design,
// which makes our version Ironclad + Colorless — a documented divergence
// (§6.8, and the README's divergence list).
//
// Two properties worth stating because they are easy to lose:
//
//  - The rarity is rolled BEFORE this is called and is untouched. The relic
//    changes which pool a rarity draws from, never the odds of hitting it, so
//    Question Card, Busted Crown and the pity counter all behave as before.
//  - Colorless has no common tier (card.h says so outright), so a Common roll
//    is unaffected. In this engine the relic only ever widens Uncommon and Rare
//    draws. Real StS widens Common too, across the other characters; we cannot,
//    and that is a second-order consequence of §6.8 rather than a new choice.
//
// The Colorless ids are APPENDED, so an Ironclad id keeps its index in the
// candidate list and a run without the relic draws exactly what it drew before.
std::vector<CardId> reward_pool(CardRarity rarity, bool prismatic) {
  const std::vector<CardId>& base = rarity == CardRarity::Rare
                                        ? IRONCLAD_RARE_POOL
                                        : rarity == CardRarity::Uncommon
                                              ? IRONCLAD_UNCOMMON_POOL
                                              : IRONCLAD_COMMON_POOL;
  if (!prismatic) return base;

  std::vector<CardId> out = base;
  if (rarity == CardRarity::Rare) {
    out.insert(out.end(), COLORLESS_RARE_POOL.begin(),
               COLORLESS_RARE_POOL.end());
  } else if (rarity == CardRarity::Uncommon) {
    out.insert(out.end(), COLORLESS_UNCOMMON_POOL.begin(),
               COLORLESS_UNCOMMON_POOL.end());
  }
  return out;
}

void RunState::stock_shop_relics(std::mt19937& rng) {
  // Three relics. The first two roll a tier at the shop's own odds; the THIRD
  // is always Shop tier, which is what makes shop-exclusive relics obtainable
  // at all. ShopScreen.initRelics draws them with returnRandomRelicEnd, from
  // the BACK of each pool (§6.32). Popping is what keeps two shelves of one
  // tier from offering the same relic.
  shop_relics.clear();
  for (int i = 0; i < 3; ++i) {
    const RelicTier tier = i == 2 ? RelicTier::Shop : shop_relic_tier(rng);
    const std::optional<RelicId> drawn = draw_relic(tier, PoolEnd::Back);
    // Empty only where StS would stock Circlet, which Act 1 cannot reach.
    if (!drawn) continue;
    ShopRelic offer;
    offer.id = *drawn;
    // Priced by the relic's OWN tier, as StoreRelic reads relic.getPrice(): a
    // relic that fell through from an empty pool costs what its tier costs.
    offer.price = shop_relic_or_potion_price(
        kRelicTierPrices[static_cast<int>(relic_tier(*drawn))], rng);
    shop_relics.push_back(offer);
  }
}

namespace {

// returnRandomPotion at the shop: rarity 65/25/10, then uniform over it.
PotionRarity roll_shop_potion_rarity(std::mt19937& rng) {
  const int roll = std::uniform_int_distribution<int>(0, 99)(rng);
  return roll < 65 ? PotionRarity::Common
         : roll < 90 ? PotionRarity::Uncommon
                     : PotionRarity::Rare;
}

}  // namespace

int gdx_round(float x) {
  // MathUtils.round is (int)(x + 16384.5f) - 16384, which floors x + 0.5 for
  // any price.
  return static_cast<int>(std::floor(x + 0.5f));
}

int shop_discount_for(int price, bool courier, bool membership) {
  if (courier) price = gdx_round(static_cast<float>(price) * kCourierFactor);
  if (membership) {
    price = gdx_round(static_cast<float>(price) * kMembershipCardFactor);
  }
  return price;
}

int removal_price_for(int removals_bought, bool smiling_mask, bool courier,
                      bool membership) {
  if (smiling_mask) return kSmilingMaskRemovalPrice;
  const int base = kBaseRemovePrice + kRemovePriceIncrease * removals_bought;
  // Each applyDiscount sets removal to round(base x factor), from the BASE,
  // so Membership Card's overwrites The Courier's.
  if (membership) {
    return gdx_round(static_cast<float>(base) * kMembershipCardFactor);
  }
  if (courier) return gdx_round(static_cast<float>(base) * kCourierFactor);
  return base;
}

int restock_card_price_for(int rarity_price, float jitter, bool colorless,
                           bool courier, bool membership) {
  // setPrice multiplies in this order, in float, and truncates once.
  float price = static_cast<float>(rarity_price) * jitter;
  if (colorless) price *= kColorlessShopMarkup;
  if (courier) price *= kCourierFactor;
  if (membership) price *= kMembershipCardFactor;
  return static_cast<int>(price);
}

CardRarity RunState::roll_shop_card_rarity(std::mt19937& rng) const {
  // Shop rarity uses a DIFFERENT base rare chance from a combat reward — 9
  // against 3 — but shares card_rarity_factor with it. So buying at a shop and
  // taking card rewards drift each other's odds; they are not independent.
  constexpr int kBaseRare = 9;
  constexpr int kBaseUncommon = 37;
  const int roll =
      std::uniform_int_distribution<int>(0, 99)(rng) + card_rarity_factor;
  if (roll < kBaseRare) return CardRarity::Rare;
  if (roll >= kBaseRare + kBaseUncommon) return CardRarity::Common;
  return CardRarity::Uncommon;
}

int RunState::shop_relic_or_potion_price(int base, std::mt19937& rng) const {
  const float jitter = std::uniform_real_distribution<float>(0.95f, 1.05f)(rng);
  return shop_discount(gdx_round(static_cast<float>(base) * jitter));
}

void RunState::generate_shop() {
  shop_cards.clear();

  std::mt19937& rng = shop_rng_for_floor();

  auto roll_shop_rarity = [&]() { return roll_shop_card_rarity(rng); };

  // Draw without replacement: remove what is already on the shelf from the
  // candidate list, then take ONE draw. No retry loop — a retry loop consumes a
  // variable number of draws (so the same seed can diverge on an unrelated
  // change) and has to give up eventually, at which point it returns a
  // duplicate anyway.
  auto draw_distinct = [&](CardType type, CardRarity rarity) {
    std::vector<CardId> candidates;
    for (CardId id : pool_of(rarity, type)) {
      bool already_stocked = false;
      for (const ShopItem& item : shop_cards) {
        if (item.card.card_id == id) already_stocked = true;
      }
      if (!already_stocked) candidates.push_back(id);
    }
    // A rarity band can in principle be exhausted by earlier slots; widen to
    // the whole type rather than fail.
    if (candidates.empty()) {
      for (CardRarity r : {CardRarity::Common, CardRarity::Uncommon,
                           CardRarity::Rare}) {
        for (CardId id : pool_of(r, type)) {
          bool already_stocked = false;
          for (const ShopItem& item : shop_cards) {
            if (item.card.card_id == id) already_stocked = true;
          }
          if (!already_stocked) candidates.push_back(id);
        }
      }
    }
    return candidates[std::uniform_int_distribution<size_t>(
        0, candidates.size() - 1)(rng)];
  };

  const CardType slot_types[kShopCardSlots] = {
      CardType::Attack, CardType::Attack, CardType::Skill, CardType::Skill,
      CardType::Power};

  for (int i = 0; i < kShopCardSlots; ++i) {
    CardRarity rarity = roll_shop_rarity();
    // The power slot never sells a common. A COMMON roll is promoted rather
    // than re-rolled, so it does not consume another draw.
    if (slot_types[i] == CardType::Power && rarity == CardRarity::Common) {
      rarity = CardRarity::Uncommon;
    }
    ShopItem item;
    item.card = Card{draw_distinct(slot_types[i], rarity)};
    item.rarity = rarity;
    const float jitter = std::uniform_real_distribution<float>(0.9f, 1.1f)(rng);
    // Truncated (initCards' `(int)tmpPrice`). The discounts come after the
    // sale, below.
    item.price = static_cast<int>(
        static_cast<float>(kCardRarityPrices[static_cast<int>(rarity)]) *
        jitter);
    shop_cards.push_back(item);
  }

  // Exactly one of the five is half price.
  const int sale = std::uniform_int_distribution<int>(0, kShopCardSlots - 1)(rng);
  shop_cards[sale].price /= 2;
  shop_cards[sale].on_sale = true;
  // Then the discount relics, as init's applyDiscount runs after initCards:
  // the sale card is halved first and discounted after (§6.33, P-c).
  for (ShopItem& item : shop_cards) item.price = shop_discount(item.price);

  // Relic-aware: Smiling Mask pins it, the discount relics scale it.
  shop_remove_price = removal_price();

  stock_shop_relics(rng);

  // Three potions.
  shop_potions.clear();
  for (int i = 0; i < 3; ++i) {
    const PotionRarity rarity = roll_shop_potion_rarity(rng);
    const std::vector<PotionId>& pool = potion_pool(rarity);
    ShopPotion offer;
    offer.id = pool[std::uniform_int_distribution<size_t>(0, pool.size() - 1)(rng)];
    offer.price = shop_relic_or_potion_price(
        kPotionRarityPrices[static_cast<int>(rarity)], rng);
    shop_potions.push_back(offer);
  }

  // The two colorless slots (§4.3): one uncommon, one rare, in that order.
  //
  // Stocked AFTER the sale roll deliberately — StS discounts one of the first
  // five card slots, so a colorless card is never the half-price one.
  //
  // The healing exclusion does NOT apply here: it is a rule about random
  // generation DURING combat (Bandage Up can be bought, just never conjured),
  // so these draw from the full pools.
  const std::pair<const std::vector<CardId>*, CardRarity> colorless_slots[] = {
      {&COLORLESS_UNCOMMON_POOL, CardRarity::Uncommon},
      {&COLORLESS_RARE_POOL, CardRarity::Rare},
  };
  for (const auto& [pool, rarity] : colorless_slots) {
    ShopItem item;
    item.card = Card{(*pool)[std::uniform_int_distribution<size_t>(
        0, pool->size() - 1)(rng)]};
    item.rarity = rarity;
    const float jitter = std::uniform_real_distribution<float>(0.9f, 1.1f)(rng);
    item.price = shop_discount(static_cast<int>(
        static_cast<float>(kCardRarityPrices[static_cast<int>(rarity)]) *
        jitter * kColorlessShopMarkup));
    shop_cards.push_back(item);
  }

  // The Eggs preview the whole shelf, colored and colorless (ShopScreen's
  // initCards). Last, for the same reason as generate_card_reward's pass:
  // draw_distinct compares shelf ids against unupgraded pool ids.
  for (ShopItem& item : shop_cards) apply_egg_upgrades(item.card);
}

int RunState::shop_discount(int price) const {
  // One discount after the other, each rounded, not one product: with both
  // relics a price of 71 is 29 (57, then 28.5), where x0.40 at once gives 28.
  // Adding the discounts (50 + 20 = 70% off) would be further off still.
  return shop_discount_for(price, has_relic(RelicId::TheCourier),
                           has_relic(RelicId::MembershipCard));
}

int RunState::removal_price() const {
  // Smiling Mask pins the removal service at a flat 50 and is IMMUNE to the
  // discount relics.
  //
  // sts_lightspeed DISAGREES: its Shop::getRemoveCost sets the cost to 50 and
  // then applies the Courier/Membership factors, giving 25 with Membership
  // Card. The wiki is explicit the other way — "Price-reduction effects will
  // not affect the price of card removals if the player possesses Smiling Mask.
  // It will always set the price of the card removal service to 50 Gold even if
  // its price would otherwise be lower." Per CLAUDE.md's parity corollary the
  // wiki is the check, so the wiki's reading is what ships. Logged in
  // v2-spec.md §15 as a live disagreement rather than a settled fact.
  //
  // The two disagree on the discounts too: sts_lightspeed gives x0.40 with
  // both relics, and the decompiled init gives x0.50 (§6.33, P-d, Rob C2).
  //
  // Deliberately does NOT read shop_remove_price, which carries the per-visit
  // "already used here" sentinel (-1). This answers "what does removal cost at
  // this point in the run", and generate_shop stores the answer.
  return removal_price_for(shop_remove_count, has_relic(RelicId::SmilingMask),
                           has_relic(RelicId::TheCourier),
                           has_relic(RelicId::MembershipCard));
}

// Cauldron's and Orrery's reward screens sit over the shop: until they are
// closed, nothing on the shelves can be bought and the shop cannot be left
// (potion-effects.md §6.2, relic-effects.md §6.31).
bool RunState::shop_is_covered() const {
  return phase == Phase::Shop &&
         (!pending_potion_rewards.empty() || !card_reward.empty());
}

bool RunState::buy_relic(int index) {
  if (has_pending_deck_choice() || shop_is_covered()) return false;
  if (phase != Phase::Shop) return false;
  if (index < 0 || index >= static_cast<int>(shop_relics.size())) return false;
  ShopRelic& offer = shop_relics[index];
  if (offer.sold || gold < offer.price) return false;

  // Acquire FIRST, then charge. obtain_relic refuses a relic already held, and
  // paying before checking would take the gold and the slot in exchange for
  // nothing.
  if (!obtain_relic(offer.id)) return false;
  spend_gold(offer.price);

  // StoreRelic.purchaseRelic: applyDiscount(0.5, true) over the whole shelf,
  // each price rounded, and removal recomputed from its base, unless it was
  // already used here (§6.33, P-e). Before the restock, which getNewPrice
  // then prices with Membership Card held.
  if (offer.id == RelicId::MembershipCard) {
    for (ShopItem& item : shop_cards) {
      item.price = gdx_round(static_cast<float>(item.price) * kMembershipCardFactor);
    }
    for (ShopRelic& relic : shop_relics) {
      relic.price = gdx_round(static_cast<float>(relic.price) * kMembershipCardFactor);
    }
    for (ShopPotion& potion : shop_potions) {
      potion.price = gdx_round(static_cast<float>(potion.price) * kMembershipCardFactor);
    }
    if (shop_remove_price >= 0) shop_remove_price = removal_price();
  }

  if (has_relic(RelicId::TheCourier)) {
    restock_relic(index);
  } else {
    offer.sold = true;
  }
  return true;
}

bool RunState::buy_potion(int index) {
  if (has_pending_deck_choice() || shop_is_covered()) return false;
  if (phase != Phase::Shop) return false;
  if (index < 0 || index >= static_cast<int>(shop_potions.size())) return false;
  ShopPotion& offer = shop_potions[index];
  if (offer.sold || gold < offer.price) return false;

  // Acquire FIRST, then charge — and let obtain_potion be the single authority
  // on whether it can be. Re-checking only the full-belt case inline would miss
  // Sozu, and a Sozu run would pay for potions it can never receive.
  if (!obtain_potion(offer.id)) return false;
  spend_gold(offer.price);
  if (has_relic(RelicId::TheCourier)) {
    restock_potion(index);
  } else {
    offer.sold = true;
  }
  return true;
}

bool RunState::buy_card(int index) {
  if (has_pending_deck_choice() || shop_is_covered()) return false;
  if (phase != Phase::Shop) return false;
  if (index < 0 || index >= static_cast<int>(shop_cards.size())) return false;
  ShopItem& item = shop_cards[index];
  if (item.sold || gold < item.price) return false;

  spend_gold(item.price);
  // add_card mints the uid: the card acquires identity when bought, not when
  // it was put on the shelf. A copy, because a restock replaces the slot.
  const Card bought = item.card;
  if (has_relic(RelicId::TheCourier)) {
    restock_card(index);
  } else {
    item.sold = true;
  }
  add_card(bought);
  return true;
}

void RunState::restock_card(int index) {
  std::mt19937& rng = shop_rng_for_floor();
  ShopItem& item = shop_cards[index];
  const bool colorless = index >= kShopCardSlots;

  // ShopScreen.purchaseCard. Rarity, then the card, then setPrice's jitter.
  CardRarity rarity;
  CardId id;
  if (colorless) {
    // Rare or uncommon whichever slot it was, so the uncommon slot can
    // restock a rare.
    rarity = std::uniform_real_distribution<float>(0.0f, 1.0f)(rng) <
                     kColorlessRestockRareChance
                 ? CardRarity::Rare
                 : CardRarity::Uncommon;
    const std::vector<CardId>& pool = rarity == CardRarity::Rare
                                          ? COLORLESS_RARE_POOL
                                          : COLORLESS_UNCOMMON_POOL;
    id = pool[std::uniform_int_distribution<size_t>(0, pool.size() - 1)(rng)];
  } else {
    // getCardFromPool(rollRarity(), type of the card bought): the shop's
    // odds, the same type, and a common Power falls through to uncommon.
    // Nothing excludes the cards already on the shelf.
    const CardType type = CARD_DATABASE.at(item.card.card_id).type;
    rarity = roll_shop_card_rarity(rng);
    if (type == CardType::Power && rarity == CardRarity::Common) {
      rarity = CardRarity::Uncommon;
    }
    const std::vector<CardId> pool = pool_of(rarity, type);
    id = pool[std::uniform_int_distribution<size_t>(0, pool.size() - 1)(rng)];
  }

  item.card = Card{id};
  apply_egg_upgrades(item.card);  // onPreviewObtainCard, before setPrice
  item.rarity = rarity;
  const float jitter = std::uniform_real_distribution<float>(0.9f, 1.1f)(rng);
  item.price = restock_card_price_for(
      kCardRarityPrices[static_cast<int>(rarity)], jitter, colorless,
      has_relic(RelicId::TheCourier), has_relic(RelicId::MembershipCard));
  item.sold = false;
  item.on_sale = false;
}

void RunState::restock_relic(int index) {
  std::mt19937& rng = shop_rng_for_floor();
  ShopRelic& offer = shop_relics[index];
  // StoreRelic.purchaseRelic: returnRandomRelicEnd(rollRelicTier()), never
  // the Shop tier. Its redraw loop over Old Coin, Smiling Mask, Maw Bank and
  // The Courier never repeats here: canSpawn refuses all four in a shop, and
  // draw_relic has already consumed and replaced any of them.
  const std::optional<RelicId> drawn =
      draw_relic(shop_relic_tier(rng), PoolEnd::Back);
  // Empty only where StS would stock Circlet, which Act 1 cannot reach.
  if (!drawn) {
    offer.sold = true;
    return;
  }
  offer.id = *drawn;
  offer.price = shop_relic_or_potion_price(
      kRelicTierPrices[static_cast<int>(relic_tier(*drawn))], rng);
  offer.sold = false;
}

void RunState::restock_potion(int index) {
  std::mt19937& rng = shop_rng_for_floor();
  ShopPotion& offer = shop_potions[index];
  // StorePotion.purchasePotion: returnRandomPotion, priced by getNewPrice.
  const PotionRarity rarity = roll_shop_potion_rarity(rng);
  const std::vector<PotionId>& pool = potion_pool(rarity);
  offer.id = pool[std::uniform_int_distribution<size_t>(0, pool.size() - 1)(rng)];
  offer.price = shop_relic_or_potion_price(
      kPotionRarityPrices[static_cast<int>(rarity)], rng);
  offer.sold = false;
}

bool RunState::buy_card_removal(int deck_index) {
  if (has_pending_deck_choice() || shop_is_covered()) return false;
  if (phase != Phase::Shop) return false;
  if (shop_remove_price < 0 || gold < shop_remove_price) return false;

  // The card leaves BEFORE the gold does. A refused removal — Curse of the
  // Bell, or an index off the end — must not charge for nothing, and must
  // leave the shop's one removal still unspent.
  if (!remove_card_from_deck(deck_index)) return false;

  spend_gold(shop_remove_price);
  ++shop_remove_count;
  // One removal per shop; the next one costs more, for the rest of the run.
  shop_remove_price = -1;
  return true;
}

bool RunState::can_open_card_removal() const {
  if (has_pending_deck_choice() || shop_is_covered()) return false;
  if (phase != Phase::Shop) return false;
  if (shop_remove_price < 0 || gold < shop_remove_price) return false;
  const PendingDeckChoice grid = service_grid(DeckChoiceService::ShopRemoval);
  return std::any_of(
      master_deck.begin(), master_deck.end(),
      [&grid](const Card& c) { return choice_can_take(grid, c); });
}

bool RunState::open_card_removal() {
  if (!can_open_card_removal()) return false;
  pending_deck_choices.push_back(service_grid(DeckChoiceService::ShopRemoval));
  return true;
}

bool RunState::leave_shop() {
  if (has_pending_deck_choice() || shop_is_covered()) return false;
  if (phase != Phase::Shop) return false;
  // All three shelves, not just the cards: the header documents the whole block
  // as empty outside Phase::Shop, and anything reading it later — the v2
  // observation's shop slots, a serializer, the renderer — would otherwise see
  // a shop that is not there.
  shop_cards.clear();
  shop_relics.clear();
  shop_potions.clear();
  leave_room();
  return true;
}

RoomType RunState::resolve_unknown_room() {
  // The run's one event stream, advanced by this draw. StS draws the roll from
  // a copy of eventRng and then keeps the copy, which is the same thing; the
  // event pick that may follow draws from a copy it throws away, so the NEXT
  // `?` reads the number that pick's shrine check read (events.md §2.3). A
  // fresh stream per floor would break that, and with it the shrine re-entry
  // bug v2-spec §4.1 rules must be reproduced.
  const int roll = static_cast<int>(
      std::uniform_real_distribution<float>(0.0f, 1.0f)(event_rng) * 100.0f);

  // Bands are cumulative, and the shop band collapses to nothing when the last
  // room was a shop — its probability falls through to treasure and event
  // rather than being redistributed.
  const int monster_size = static_cast<int>(monster_chance * 100);
  const int shop_size =
      (last_room_was_shop ? 0 : static_cast<int>(shop_chance * 100)) +
      monster_size;
  const int treasure_size =
      static_cast<int>(treasure_chance * 100) + shop_size;

  RoomType choice;
  if (roll < monster_size) {
    choice = RoomType::Monster;
  } else if (roll < shop_size) {
    choice = RoomType::Shop;
  } else if (roll < treasure_size) {
    choice = RoomType::Treasure;
  } else {
    // Event is the FALLBACK, and therefore the common outcome — roughly 85% of
    // a first `?`. It is not a low-probability roll that drifts upward.
    choice = RoomType::Unknown;
  }

  // Tiny Chest overrides the roll, it does not replace it: the roll above is
  // drawn either way, and the forced chest then drifts like any other Treasure
  // result — treasure resets, monster and shop rise.
  if (HeldRelic* chest = held_relic(RelicId::TinyChest)) {
    if (++chest->counter == kTinyChestRooms) {
      chest->counter = 0;
      choice = RoomType::Treasure;
    }
  }

  // Drift applies to the final choice, with one exception: a monster Juzu
  // Bracelet swaps away still resets the monster chance. Note the counter still
  // increments when an outcome did not happen even though its band was
  // suppressed — a shop skipped because the last room was a shop still makes
  // shops likelier next time.
  if (choice == RoomType::Monster) {
    // Juzu swaps the ROOM, not the drift: the chance below still resets as if
    // a fight had happened (EventHelper.roll does both in this branch). There
    // is no re-roll — the monster band's whole share becomes Event. Rewriting
    // `choice` here leaves the shop and treasure drift below unchanged, since
    // Monster and Event are both "not a shop" and "not a treasure".
    if (has_relic(RelicId::JuzuBracelet)) choice = RoomType::Unknown;
    monster_chance = 0.10f;
  } else {
    monster_chance += 0.10f;
  }
  if (choice == RoomType::Shop) {
    shop_chance = 0.03f;
  } else {
    shop_chance += 0.03f;
  }
  if (choice == RoomType::Treasure) {
    treasure_chance = 0.02f;
  } else {
    treasure_chance += 0.02f;
  }
  return choice;
}

void RunState::fire_room_entry_relics(RoomType room, bool unknown_node) {
  // Acquisition order, iterating `relics` as it stands — the same rule and the
  // same reason as fire_relic_hooks. None of these three reads what another
  // wrote today, but sorting or grouping the loop would be a silent ordering
  // change the moment one does.
  for (HeldRelic& r : relics) {
    switch (r.id) {
      case RelicId::MawBank:
        // Every room, not only shops, and until the latch trips.
        if (r.counter != kMawBankUsedUp) gain_gold(kMawBankGold);
        break;

      case RelicId::MealTicket:
        // Shops only. Clamped, because a heal cannot carry HP above the
        // maximum.
        if (room == RoomType::Shop) {
          hp = std::min(max_hp, hp + kMealTicketHeal);
        }
        break;

      case RelicId::EternalFeather:
        // Rest sites only. floor(deck / 5) * 3, integer division exactly as
        // `masterDeck.size() / 5 * 3` does it — a 23-card deck heals 12, and
        // the remainder is dropped rather than rounded anywhere.
        //
        // On ENTERING, before any rest option is chosen (wiki.gg), which is
        // what this loop running ahead of enter_room's switch already gives.
        //
        // A plain clamped heal, not a funnelled one: Magic Flower boosts
        // healing only DURING COMBAT, and a rest site is not combat (§6.14).
        if (room == RoomType::Rest) {
          const int healed = static_cast<int>(master_deck.size()) /
                             kEternalFeatherCardsPer * kEternalFeatherHeal;
          hp = std::min(max_hp, hp + healed);
        }
        break;

      case RelicId::AncientTeaSet:
        // Armed on ENTERING, whatever option is then taken (wiki.gg). Setting a
        // flag rather than adding is what makes a second rest site before the
        // next fight worth nothing extra. Spent at CombatStart (action.cc); the
        // counter is run-scoped, so it waits across rooms until a fight uses it.
        if (room == RoomType::Rest) r.counter = kAncientTeaSetArmed;
        break;

      case RelicId::SsserpentHead:
        // Every `?` NODE, whatever it became (task #17). StS's onEnterRoom
        // runs before the `?` roll, while the room is still the EventRoom, so a
        // `?` that turns into a fight, shop or chest pays too. The roll does
        // not read gold, so paying after it here changes nothing; the event
        // gates do read gold, and they run after this (enter_room).
        if (unknown_node) gain_gold(kSsserpentHeadGold);
        break;

      default:
        break;
    }
  }
}

void RunState::enter_room(RoomType room, bool unknown_node) {
  current_room = room;
  fought_in_this_room = false;
  last_room_was_shop = room == RoomType::Shop;
  // A new room has no event until begin_event gives it one; the last room's
  // stops being the room's event here, as StS's does (Rob B1).
  event = EventState{};

  // BEFORE the room resolves. A Treasure room opens its chest and calls
  // leave_room below, so firing afterwards would miss those rooms entirely —
  // and Maw Bank's gold has to be in hand before a shop can take it.
  fire_room_entry_relics(room, unknown_node);

  switch (room) {
    case RoomType::Monster:
      begin_combat(EncounterPool::Weak);
      break;
    case RoomType::Elite:
      begin_combat(EncounterPool::Elite);
      break;
    case RoomType::Rest:
      phase = Phase::Rest;
      break;
    case RoomType::Shop:
      phase = Phase::Shop;
      // Stock is rolled on ENTERING the shop, not at map generation — a player
      // who reloads before walking in would otherwise see different goods
      // (§3.5 roll timing).
      generate_shop();
      break;
    case RoomType::Treasure:
      phase = Phase::Treasure;
      // With Cursed Key held, opening costs a curse, so the player may leave
      // the chest closed: the room waits with its size showing, and
      // open_treasure_chest or leave_chest_closed exits it (treasure-room.md,
      // Rob C1). StS's TreasureRoom is COMPLETE from construction, so its
      // proceed button never waited on the chest.
      if (has_relic(RelicId::CursedKey)) {
        closed_chest = floor_chest_size();
        break;
      }
      // Otherwise a pass-through (§4): leaving a chest closed never pays, so it
      // opens on arrival and the room EXITS in the same call. Setting the phase
      // without leaving would strand the run on floor 9, where every generated
      // map puts a chest.
      open_chest();
      leave_room();
      break;
    case RoomType::Unknown:
      // A `?` that stayed a `?` — an actual event (events.md §2). Every list
      // exhausted is not reachable in one act, but would leave the room empty
      // rather than stranding the run.
      if (const std::optional<EventId> picked = generate_event()) {
        begin_event(*picked);
      } else {
        leave_room();
      }
      break;
    case RoomType::None:
      phase = Phase::Map;
      break;
  }
}

bool RunState::choose_path(int chosen_column) {
  if (is_terminal()) return false;
  if (phase != Phase::Map) return false;
  if (has_pending_deck_choice()) return false;

  const std::vector<int> options = available_paths();
  if (std::find(options.begin(), options.end(), chosen_column) == options.end()) {
    return false;
  }

  // A Wing Boots charge goes only on a move no edge allows: the click handler
  // spends it when `!normalConnection && wingedConnection`, so taking a
  // connected room with charges left costs nothing.
  const std::vector<int> by_edge = edge_paths();
  if (std::find(by_edge.begin(), by_edge.end(), chosen_column) == by_edge.end()) {
    if (HeldRelic* boots = held_relic(RelicId::WingBoots)) {
      if (--boots->counter <= 0) boots->counter = kWingBootsUsedUp;
    }
  }

  ++floor;
  column = chosen_column;
  path.push_back(chosen_column);

  RoomType room = map[floor - 1][column].room;
  // The map records a `?`; what it becomes is decided now, on entry, and is
  // never written back into the map (§5.4).
  const bool unknown_node = room == RoomType::Unknown;
  if (unknown_node) room = resolve_unknown_room();

  enter_room(room, unknown_node);
  return true;
}

CombatSetup RunState::combat_setup() {
  // Indexed by floor: the same fight on the same floor of the same run always
  // shuffles and rolls identically, whatever happened elsewhere in the run.
  const uint64_t combat_seed = derive_stream_seed(
      run_seed, RngStream::Combat, static_cast<uint32_t>(floor));

  // The fight is CONSTRUCTED from the run's state, not built fresh and then
  // patched into shape. Setup reads this — HP, relics, potions — so anything
  // assigned afterwards would be read too late (§3.2).
  CombatSetup setup;
  setup.seed = static_cast<uint32_t>(combat_seed);
  // Card generation gets its own stream, indexed by floor like the fight's.
  // Nothing else may draw from it: the whole point is that a generation roll
  // cannot shift a shuffle, or vice versa (§3.5).
  setup.card_seed = static_cast<uint32_t>(
      derive_stream_seed(run_seed, RngStream::CardRandom,
                         static_cast<uint32_t>(floor)));
  setup.deck = master_deck;
  setup.hp = hp;
  setup.max_hp = max_hp;
  setup.relics = relics;
  setup.potions = potions;
  setup.potion_slots = potion_slots;
  // Lent to the fight and taken back by end_combat (potion-effects.md §5.6).
  setup.potion_rng = potion_rng_for_floor();
  // So is the gold: a Looter steals from it mid-fight (thievery.md §3).
  setup.gold = gold;
  return setup;
}

void RunState::begin_combat(EncounterPool pool) {
  CombatSetup setup = combat_setup();
  setup.pool = pool;
  combat = start_combat(std::move(setup));

  in_combat = true;
  fought_in_this_room = true;
  phase = Phase::Combat;

  // An elite pays a better reward (§4.2). Boss fights are not an EncounterPool
  // yet — bosses are Phase 7 — so nothing produces RewardSource::Boss today.
  combat_source = pool == EncounterPool::Elite ? RewardSource::Elite
                                               : RewardSource::Monster;
}

void RunState::enter_boss_room() {
  ++floor;
  // What enter_room does for every room. The boss floor is not on the map, so
  // it has no RoomType; RoomType::None fires only the relics that pay in any
  // room (Maw Bank).
  current_room = RoomType::None;
  fought_in_this_room = false;
  last_room_was_shop = false;
  event = EventState{};
  fire_room_entry_relics(RoomType::None, false);

  CombatSetup setup = combat_setup();
  setup.boss = boss;
  combat = start_combat(std::move(setup));
  in_combat = true;
  fought_in_this_room = true;
  phase = Phase::Combat;
  combat_source = RewardSource::Boss;
}

void RunState::begin_event_combat(EventEncounter encounter,
                                  bool elite_trigger) {
  CombatSetup setup = combat_setup();
  setup.event_encounter = encounter;
  setup.elite_trigger = elite_trigger;
  combat = start_combat(std::move(setup));

  in_combat = true;
  fought_in_this_room = true;
  phase = Phase::Combat;
  combat_source = RewardSource::Event;
}

void RunState::end_combat() {
  // End-of-combat relics fire on the FIGHT's state, before anything is written
  // back — so Burning Blood's heal lands in one place and is carried out by the
  // write-back below, rather than being applied twice or to the wrong copy.
  //
  // Only on a win. A dead Ironclad does not heal 6 and get back up; Lizard Tail
  // is the relic for that and is a different hook.
  //
  // In AbstractRoom.endBattle's order: Meat on the Bone's onTrigger first, then
  // player.onVictory() — Burning Blood, Face of Cleric and the rest — in
  // acquisition order. Meat on the Bone therefore reads HP BEFORE any victory
  // heal: at 35 of 80 it heals 12 and Burning Blood then 6, 18 in all (task
  // #63; this comment and the code had the two reversed until 2026-11-07).
  //
  // Each hook still fires SEQUENTIALLY, draining after every relic, so a
  // victory relic that reads what an earlier one changed sees the change.
  if (combat.character.hp > 0) {
    fire_relic_hooks_sequentially(combat, Hook::CombatEndPreVictory);
    fire_relic_hooks_sequentially(combat, Hook::CombatEnd);
  }

  // The gold the fight was lent comes back as the fight left it: less what a
  // thief took, plus Hand of Greed's kill gold, which the fight already
  // refused under Ectoplasm (thievery.md §3, Rob L1). Copied, not gained: the
  // gold was the run's all along.
  gold = combat.gold;

  // Carried: HP and Max HP. Max HP because Feed and Neow can raise it mid-fight.
  hp = combat.character.hp;
  max_hp = combat.character.max_hp;

  // Relic counters carry — all of them, with nothing resetting at the boundary
  // (§3.3). Potions carry too, so any drunk during the fight are simply gone.
  relics = combat.relics;
  potions = combat.potions;
  // The floor's potion generator comes back as the fight left it, so the drop
  // below continues after any Entropic Brew drunk in the fight (§5.6). The
  // floor is recorded with it, or the drop would take a generator from a
  // different floor as stale and derive a fresh one over it.
  floor_potion_rng = combat.potion_rng;
  floor_potion_rng_floor = floor;

  // Discarded: every pile. The master deck is the truth, so combat's copies —
  // including any Wound/Dazed/Slimed/Burn the enemy added — simply go away.
  // Nothing needs to identify status cards for removal; not carrying the piles
  // forward is what removes them.
  //
  // Permanent card changes would be written back here by matching uid (§3.2).
  // Today that path has no callers: Rampage's growth and a mid-combat Armaments
  // upgrade are both combat-scoped by design, a campfire smith mutates the
  // master deck directly without going through a fight, and Feed raises max_hp
  // rather than changing a card. Ritual Dagger — the one Ironclad card whose
  // card state is genuinely run-scoped — is not implemented. The uid exists so
  // that when it lands, the write-back has something to match on.

  in_combat = false;

  // What an event put on the room before its fight is this screen's now
  // (events.md §4.6), and leaves the run state whatever the fight's result.
  const bool event_fight = combat_source == RewardSource::Event;
  const int event_gold = event_fight_gold;
  const std::vector<RelicId> event_relics = std::move(event_fight_relics);
  event_fight_gold = 0;
  event_fight_relics.clear();

  if (hp <= 0) {
    outcome = Outcome::Lost;
  } else if (combat_source == RewardSource::Boss) {
    // The boss is dead: the run is won (Rob B3). v2.0.0 ends at the Act 1
    // boss, so there is no boss reward, relic or Act 2 (v2-spec §1, §9).
    outcome = Outcome::Won;
  } else {
    phase = Phase::Reward;

    // The screen's CONTENTS are decided before anything is granted.
    //
    // This ordering is the whole point. A reward screen in StS is rolled as a
    // unit and then collected, so a relic won from this fight cannot change what
    // else this fight offered. Granting as we went made it possible: an elite
    // dropping White Beast Statue would have had roll_potion_drop see the relic
    // already held and force the drop chance to 100 — that very fight
    // guaranteeing its own potion. Question Card and Prayer Wheel are the same
    // trap against the card reward. Rolling first removes the class, rather than
    // each relic separately.
    //
    // The potion roll counts what is ON THE ROOM'S LIST when it runs (§4.2,
    // correction #26): gold and the elite's relics. Not the card reward —
    // StS creates that afterwards, when the screen opens, and sts_lightspeed
    // adds it after its potion roll too.
    //
    // A Smoke Bomb escape (potion-effects.md §5.5, Rob V2) runs StS's same
    // reward block and then opens a screen that grants nothing. Rolls that
    // leave state behind still happen — the elite's relic draw, the potion's
    // drift — and gold and the card reward, which leave none, are not rolled.
    const bool smoked = combat.outcome == Outcome::Escaped;
    // A normal fight whose enemies ALL escaped pays no gold and drops no
    // potion, though the roll is still taken (MonsterGroup.haveMonstersEscaped:
    // every monster, so one that died is enough to pay). The card reward stands.
    // An elite room takes its own branch first, so this is normal fights only
    // (thievery.md §1, Rob L3). In Act 1 only a lone Looter can do it.
    const bool all_escaped =
        combat_source == RewardSource::Monster && !combat.enemies.empty() &&
        std::all_of(combat.enemies.begin(), combat.enemies.end(),
                    [](const Enemy& e) { return e.escaped; });
    // Gold a dead thief carried, one STOLEN_GOLD reward. Through gain_gold, so
    // Ectoplasm refuses it; no Golden Idol bonus, which applyGoldBonus(theft)
    // skips. A Smoke Bomb's screen sets up no rewards, so it is lost then too.
    const int stolen = combat.stolen_gold_reward;
    combat.stolen_gold_reward = 0;
    if (stolen > 0 && !smoked) gain_gold(stolen);
    // An event's fight pays no room gold (an EventRoom is not a MonsterRoom),
    // only the event's one gold reward, Golden Idol's bonus on its total.
    if (!smoked && !all_escaped && !event_fight) {
      award_combat_gold(combat_source);
    }
    if (!smoked && event_gold > 0) gain_gold_reward(event_gold);
    const bool elite = combat_source == RewardSource::Elite;

    // Black Star: an elite drops a SECOND relic. Both are drawn here, before
    // anything is granted, so neither can influence the other's tier roll or
    // the rest of the screen.
    std::vector<RelicId> elite_relics;
    if (elite) {
      std::mt19937 relic_rng =
          make_stream(run_seed, RngStream::Relic, static_cast<uint32_t>(floor));
      if (const std::optional<RelicId> drawn =
              draw_relic(relic_tier_standard(relic_rng))) {
        elite_relics.push_back(*drawn);
      }
      // Black Star's extra relic is never a campfire relic: StS draws it with
      // returnRandomNonCampfireRelic, which re-draws past Girya, Peace Pipe
      // and Shovel, consuming each (MonsterRoomElite.dropReward; wiki.gg
      // agrees).
      if (has_relic(RelicId::BlackStar)) {
        if (const std::optional<RelicId> drawn =
                draw_noncampfire_relic(relic_tier_standard(relic_rng))) {
          elite_relics.push_back(*drawn);
        }
      }
    }

    // Prayer Wheel: normal enemies drop an ADDITIONAL card reward, and
    // explicitly not on elites or bosses (setupItemReward's instanceof checks).
    const int extra_card_rewards = combat_source == RewardSource::Monster &&
                                           has_relic(RelicId::PrayerWheel)
                                       ? 1
                                       : 0;

    // Counted the same when smoked: StS rolls the potion before it opens the
    // screen that turns out to show nothing. A dead thief's gold is on the
    // room's list from the moment it died, so it counts; combat gold is not on
    // it when every enemy escaped.
    // An event's gold and relics were on the list before the fight began.
    const int room_gold = all_escaped || event_fight ? 0 : 1;
    const int on_screen = room_gold + (event_gold > 0 ? 1 : 0) +
                          (stolen > 0 ? 1 : 0) +
                          static_cast<int>(elite_relics.size()) +
                          static_cast<int>(event_relics.size());
    roll_potion_drop(on_screen, /*grant=*/!smoked, /*no_chance=*/all_escaped);

    if (smoked) {
      // Nothing to collect and nothing to decide: StS's smoked screen offers
      // only Proceed. No card reward was made, so none is owed, Prayer
      // Wheel's included. An event's gold and relics are lost with it:
      // openCombat(smoked) never calls setupItemReward.
      leave_room();
      return;
    }

    // Every card reward is rolled now, as setupItemReward rolls them all when
    // the screen opens, so the queue holds what a human can see (§6.31).
    generate_card_reward(combat_source);
    for (int i = 0; i < extra_card_rewards; ++i) {
      queue_card_reward(roll_card_reward(combat_source));
    }

    // Collected last, so nothing above could read them.
    for (RelicId id : elite_relics) obtain_relic(id);
    for (RelicId id : event_relics) obtain_relic(id);
  }
}

void RunState::advance_to_next_floor(EncounterPool pool) {
  if (is_terminal()) return;
  ++floor;
  begin_combat(pool);
}

CardRarity card_rarity_for_roll(int roll, RewardSource source) {
  int rare_chance = 3;
  int uncommon_chance = 37;
  switch (source) {
    case RewardSource::Elite:
      rare_chance = 10;
      uncommon_chance = 40;
      break;
    case RewardSource::Shop:
      // ShopRoom's baseRareCardChance, and getCardRarity(roll, false): no
      // relic alters a shop's odds.
      rare_chance = 9;
      break;
    case RewardSource::Boss:
      return CardRarity::Rare;
    case RewardSource::Monster:
    case RewardSource::Event:
      // An EventRoom keeps AbstractRoom's 3 and 37, as a MonsterRoom does.
      break;
  }
  if (roll < rare_chance) return CardRarity::Rare;
  if (roll < rare_chance + uncommon_chance) return CardRarity::Uncommon;
  return CardRarity::Common;
}

CardRarity RunState::roll_card_rarity(std::mt19937& rng, RewardSource source) {
  // A boss reward is always rare, and bypasses the roll entirely — but it still
  // resets the pity counter, which is easy to miss.
  if (source == RewardSource::Boss) {
    card_rarity_factor = 5;
    return CardRarity::Rare;
  }

  // random(99) is inclusive of 99 in the source we ported from.
  const int roll =
      static_cast<int>(std::uniform_int_distribution<int>(0, 99)(rng)) +
      card_rarity_factor;
  const CardRarity rarity = card_rarity_for_roll(roll, source);

  // Drift. Uncommon leaves the counter ALONE — only commons walk it down and
  // only a rare resets it. Treating uncommon as a decrement would make rares
  // far too frequent.
  if (rarity == CardRarity::Common) {
    card_rarity_factor = std::max(card_rarity_factor - 1, -40);
  } else if (rarity == CardRarity::Rare) {
    card_rarity_factor = 5;
  }
  return rarity;
}

std::vector<Card> RunState::roll_card_reward(RewardSource source) {
  std::vector<Card> reward;

  // The floor's generator, continued: a second reward on the floor draws after
  // the first, as StS's cardRng does (task #66).
  std::mt19937& rng = card_rng_for_floor();

  // Question Card adds an option, Busted Crown removes two, and they STACK —
  // holding both gives 3 + 1 - 2 = 2, which the wiki confirms. Floored at zero
  // rather than one: nothing in Act 1 can reduce it that far today, but a
  // negative loop count would be a silent infinite-ish bug rather than an empty
  // screen.
  int size = kCardRewardSize;
  if (has_relic(RelicId::QuestionCard)) size += kQuestionCardExtraCards;
  if (has_relic(RelicId::BustedCrown)) size -= kBustedCrownFewerCards;
  if (size < 0) size = 0;

  for (int i = 0; i < size; ++i) {
    const CardRarity rarity = roll_card_rarity(rng, source);
    // Prismatic Shard widens the pool, never the rarity odds. Every card
    // reward reaches this one function — the combat reward, Prayer Wheel's
    // second, Dream Catcher's, Orrery's five and Cauldron's hidden roll — so
    // the relic applies to all of them the way StS's check inside
    // getRewardCards does.
    const std::vector<CardId> pool =
        reward_pool(rarity, has_relic(RelicId::PrismaticShard));

    // One reward never offers the same card twice. Drawn WITHOUT REPLACEMENT —
    // build the candidate list, take one draw — rather than re-rolling until
    // distinct. A retry loop consumes a variable number of draws, so an
    // unrelated change to the pools would shift every later roll in the run.
    std::vector<CardId> candidates;
    for (CardId id : pool) {
      bool already_offered = false;
      for (const Card& offered : reward) {
        if (offered.card_id == id) already_offered = true;
      }
      if (!already_offered) candidates.push_back(id);
    }
    const CardId chosen = candidates[std::uniform_int_distribution<size_t>(
        0, candidates.size() - 1)(rng)];

    // Not in the master deck yet, so no uid: it is an offer, not a possession.
    reward.push_back(Card{chosen});
  }

  // The Eggs preview every offer, so the screen shows what will be received
  // (getRewardCards calls onPreviewObtainCard on each card).
  //
  // A SEPARATE PASS, after every card is chosen — as StS does it, over retVal2.
  // Upgrading inside the loop would break the distinctness filter above, which
  // compares offered ids against unupgraded pool ids: an offered Bash+ no longer
  // matches Bash, and the same card could be offered twice.
  for (Card& offer : reward) apply_egg_upgrades(offer);
  return reward;
}

void RunState::generate_card_reward(RewardSource source) {
  card_reward = roll_card_reward(source);
}

void RunState::queue_card_reward(std::vector<Card> reward) {
  if (reward.empty()) return;
  if (card_reward.empty()) {
    card_reward = std::move(reward);
  } else {
    queued_card_rewards.push_back(std::move(reward));
  }
}

bool RunState::take_card_reward(int index) {
  if (has_pending_deck_choice()) return false;
  if (index < 0 || index >= static_cast<int>(card_reward.size())) return false;
  // add_card is what mints the uid — the card acquires identity at the moment
  // it becomes the player's, not when it was offered.
  add_card(card_reward[index]);
  skip_card_reward();
  return true;
}

bool RunState::take_max_hp_instead() {
  if (has_pending_deck_choice()) return false;
  if (!has_relic(RelicId::SingingBowl)) return false;
  if (card_reward.empty()) return false;
  // gain_max_hp heals by the same amount, which is the `true` in StS's
  // increaseMaxHp(2, true). Outside combat, so Magic Flower does not apply.
  gain_max_hp(kSingingBowlMaxHp);
  // Then the reward closes exactly as a skip does — the button removes the card
  // reward from the screen — so a Prayer Wheel's second screen still follows.
  skip_card_reward();
  return true;
}

bool RunState::skip_card_reward() {
  if (has_pending_deck_choice()) return false;
  card_reward.clear();

  // Prayer Wheel's extra reward is a separate reward, not more cards on the
  // first — the wiki is explicit ("otherwise functionally identical to a
  // normal card reward") — and so is each of Orrery's. All were rolled when the
  // screen opened; resolving one brings the next up, in roll order (§6.31 O3).
  if (!queued_card_rewards.empty()) {
    card_reward = std::move(queued_card_rewards.front());
    queued_card_rewards.erase(queued_card_rewards.begin());
    return true;
  }
  // Orrery's screen sits over the shop; closing it leaves the player there.
  if (phase == Phase::Shop) return true;
  leave_room();
  return true;
}

void RunState::leave_room() {
  if (is_terminal()) return;
  // Potion rewards left on the screen are lost with it (§6.3).
  pending_potion_rewards.clear();

  // A room that pays a Bottled relic — a chest, a Dig — does not exit while
  // the choice is open: in StS the grid select sits over the room. The exit is
  // recorded and taken when resolve_deck_choice answers the last choice. One
  // rule here rather than a check at every caller.
  if (has_pending_deck_choice()) {
    leave_room_after_deck_choice = true;
    return;
  }

  if (floor == final_floor) {
    // The map is done: the boss is next, with no decision to make (Rob B2).
    // The run ends when the boss fight does (end_combat).
    enter_boss_room();
    return;
  }
  phase = Phase::Map;
}

// ============================================================================
// Events (docs/design/events.md)
// ============================================================================

namespace {

// `(int)((float)maxHealth * f)`, as the events write it. Java multiplies in
// single precision, and so does this, so the truncation matches: 0.08f is not
// exactly 0.08, and the integer shortcut max_hp * 8 / 100 is not guaranteed to
// agree with the float product.
int truncated_share(int max_hp, float fraction) {
  return static_cast<int>(static_cast<float>(max_hp) * fraction);
}

// libGDX MathUtils.round, which Shining Light uses: `(int)(x + 16384.5f) -
// 16384`. Half up for the values it sees.
int libgdx_round(float x) {
  return static_cast<int>(x + 16384.5f) - 16384;
}

void erase_event(std::vector<EventId>& list, EventId id) {
  list.erase(std::remove(list.begin(), list.end(), id), list.end());
}

bool any_upgradable(const std::vector<Card>& deck) {
  for (const Card& card : deck) {
    Card probe = card;
    if (upgrade_card_in_place(probe)) return true;
  }
  return false;
}

// Dead Adventurer's getMonster: the elite under the body, its Lagavulin awake.
EventEncounter dead_adventurer_encounter(DeadAdventurerElite elite) {
  switch (elite) {
    case DeadAdventurerElite::ThreeSentries:
      return EventEncounter::ThreeSentries;
    case DeadAdventurerElite::GremlinNob:
      return EventEncounter::GremlinNob;
    case DeadAdventurerElite::Lagavulin:
      return EventEncounter::LagavulinAwake;
  }
  return EventEncounter::LagavulinAwake;
}

}  // namespace

bool RunState::is_cursed() const {
  // isCursed skips Necronomicurse, Curse of the Bell and Ascender's Bane —
  // getPurgeableCards' three — of which only Curse of the Bell exists here.
  for (const Card& card : master_deck) {
    if (CARD_DATABASE.at(card.card_id).type != CardType::Curse) continue;
    if (is_purgeable(card)) return true;
  }
  return false;
}

namespace {

// Each event's gate, read when the candidate lists are built (events.md §2.2).
// Face Trader's ("act 1 or 2") always passes in Act 1, and the shrines have
// none.
bool event_gate_passes(EventId id, const RunState& run) {
  switch (id) {
    case EventId::DeadAdventurer:
    case EventId::Mushrooms:
      return run.floor > kEventsLateFloor;
    case EventId::TheCleric:
      return run.gold >= kClericMinGold;
    case EventId::WomanInBlue:
      return run.gold >= kWomanInBlueMinGold;
    case EventId::DivineFountain:
      return run.is_cursed();
    default:
      return true;
  }
}

}  // namespace

std::vector<EventId> RunState::event_candidates() const {
  std::vector<EventId> out;
  for (EventId id : event_list) {
    if (event_gate_passes(id, *this)) out.push_back(id);
  }
  return out;
}

std::vector<EventId> RunState::shrine_candidates() const {
  // getShrine: every shrine, then each one-time event whose gate passes.
  std::vector<EventId> out = shrine_list;
  for (EventId id : one_time_list) {
    if (event_gate_passes(id, *this)) out.push_back(id);
  }
  return out;
}

std::optional<EventId> RunState::generate_event() {
  // A COPY: the pick never moves event_rng, so its first number is the one the
  // next `?` roll will read (events.md §2.3).
  std::mt19937 rng = event_rng;
  const float shrine_check =
      std::uniform_real_distribution<float>(0.0f, 1.0f)(rng);

  const auto pick_from = [&rng](const std::vector<EventId>& candidates) {
    return candidates[std::uniform_int_distribution<size_t>(
        0, candidates.size() - 1)(rng)];
  };
  const auto pick_shrine = [&]() -> std::optional<EventId> {
    const std::vector<EventId> candidates = shrine_candidates();
    // StS would index an empty list here; an act has too few `?` rooms to
    // reach it.
    if (candidates.empty()) return std::nullopt;
    const EventId picked = pick_from(candidates);
    erase_event(shrine_list, picked);
    erase_event(one_time_list, picked);
    return picked;
  };
  const auto pick_event = [&]() -> std::optional<EventId> {
    const std::vector<EventId> candidates = event_candidates();
    // getEvent falls back to getShrine when no event passes its gate.
    if (candidates.empty()) return pick_shrine();
    const EventId picked = pick_from(candidates);
    erase_event(event_list, picked);
    return picked;
  };

  if (shrine_check < kShrineChance) {
    if (!shrine_list.empty() || !one_time_list.empty()) return pick_shrine();
    if (!event_list.empty()) return pick_event();
    return std::nullopt;
  }
  return pick_event();
}

std::mt19937& RunState::event_rng_for_floor() {
  if (floor_event_rng_floor != floor) {
    floor_event_rng = make_stream(run_seed, RngStream::EventMisc,
                                  static_cast<uint32_t>(floor));
    floor_event_rng_floor = floor;
  }
  return floor_event_rng;
}

void RunState::begin_event(EventId id) {
  phase = Phase::Event;
  event = EventState{};
  event.active = true;
  event.id = id;

  // The numbers each event's constructor computes or rolls (events.md §5).
  switch (id) {
    case EventId::BigFish:
      event.hp_amount = max_hp / 3;  // Banana's heal
      break;
    case EventId::GoldenIdol:
      event.hp_amount = truncated_share(max_hp, 0.25f);  // Smash
      event.hp_amount2 = std::max(1, truncated_share(max_hp, 0.08f));  // Hide
      break;
    case EventId::WorldOfGoop: {
      // Leave's loss, capped at the gold the player has.
      const int loss = std::uniform_int_distribution<int>(
          kGoopLossMin, kGoopLossMax)(event_rng_for_floor());
      event.gold_amount = std::min(loss, gold);
      break;
    }
    case EventId::ShiningLight:
      event.hp_amount = libgdx_round(static_cast<float>(max_hp) * 0.2f);
      break;
    case EventId::FaceTrader:
      event.hp_amount = std::max(1, max_hp / 10);  // Touch
      break;
    case EventId::TheCleric:
      event.hp_amount = truncated_share(max_hp, 0.25f);  // Heal
      break;
    case EventId::BonfireSpirits:
      // Both screens have one option, so the offer opens at once; nothing
      // happens when no card can be offered.
      queue_event_deck_choice(DeckChoicePurpose::Offer);
      break;
    case EventId::WheelOfChange:
      // Spin is the only option: the result is rolled and applied at once.
      apply_wheel_result(std::uniform_int_distribution<int>(
          0, kWheelResults - 1)(event_rng_for_floor()));
      break;
    case EventId::Lab:
      // Search is the only option: three potions, on the reward screen.
      offer_event_potions(kLabPotions);
      break;
    case EventId::DeadAdventurer: {
      // The constructor's two misc rolls, in order: the rewards shuffled
      // (GOLD, NOTHING, RELIC), then the elite.
      std::mt19937& rng = event_rng_for_floor();
      event.rewards = {DeadAdventurerReward::Gold,
                       DeadAdventurerReward::Nothing,
                       DeadAdventurerReward::Relic};
      std::shuffle(event.rewards.begin(), event.rewards.end(), rng);
      event.elite = static_cast<DeadAdventurerElite>(
          std::uniform_int_distribution<int>(0, 2)(rng));
      break;
    }
    case EventId::Mushrooms:
      event.hp_amount = truncated_share(max_hp, 0.25f);  // Eat's heal
      break;
    case EventId::MatchAndKeep:
      // Auto-resolved (v2-spec §9): its screens are Play, Continue and Leave,
      // each the only option, and the game between them is the engine's.
      resolve_match_and_keep(match_and_keep_board());
      break;
    case EventId::WeMeetAgain: {
      // Three offers, rolled in this order, each only when there is something
      // to offer (getRandomPotion and getRandomNonBasicCard return null on an
      // empty list before drawing; getGoldAmount returns 0 under 50).
      std::mt19937& rng = event_rng_for_floor();
      if (!potions.empty()) {
        event.potion_index = std::uniform_int_distribution<int>(
            0, static_cast<int>(potions.size()) - 1)(rng);
      }
      if (gold >= kWeMeetAgainMinGold) {
        event.gold_amount = std::uniform_int_distribution<int>(
            kWeMeetAgainMinGold, std::min(gold, kWeMeetAgainMaxGold))(rng);
      }
      // From the whole master deck, bottled cards included.
      std::vector<int> uids;
      for (const Card& card : master_deck) {
        const DeckCardRarity rarity = deck_card_rarity(card.card_id);
        if (rarity == DeckCardRarity::Basic ||
            rarity == DeckCardRarity::Curse) {
          continue;
        }
        uids.push_back(card.uid);
      }
      if (!uids.empty()) {
        event.card_uid = uids[std::uniform_int_distribution<size_t>(
            0, uids.size() - 1)(rng)];
      }
      break;
    }
    default:
      break;
  }

  // Nothing to decide: the event ends. Lab, Wheel of Change, Match and Keep
  // and Bonfire Spirits always end here (their screens each have one option,
  // events.md §3.2); Bonfire Spirits' room exit waits for its offer.
  if (event_options().empty()) finish_event();
}

std::vector<EventOption> RunState::event_options() const {
  if (phase != Phase::Event || !event.active || is_terminal()) return {};
  using O = EventOption;
  switch (event.id) {
    case EventId::BigFish:
      // No Leave: the event cannot be declined (Rob W1).
      return {O::BigFishBanana, O::BigFishDonut, O::BigFishBox};
    case EventId::GoldenIdol:
      if (event.screen == 0) return {O::GoldenIdolTake, O::GoldenIdolLeave};
      return {O::GoldenIdolOutrun, O::GoldenIdolSmash, O::GoldenIdolHide};
    case EventId::WorldOfGoop:
      return {O::GoopGather, O::GoopLeave};
    case EventId::TheSsssserpent:
      return {O::SsssserpentAgree, O::SsssserpentDisagree};
    case EventId::ScrapOoze:
      return {O::ScrapOozeReachIn, O::ScrapOozeLeave};
    case EventId::ShiningLight: {
      // Enter is disabled with nothing to upgrade.
      std::vector<EventOption> out;
      if (any_upgradable(master_deck)) out.push_back(O::ShiningLightEnter);
      out.push_back(O::ShiningLightLeave);
      return out;
    }
    case EventId::GoldenShrine:
      return {O::GoldenShrinePray, O::GoldenShrineDesecrate,
              O::GoldenShrineLeave};
    case EventId::DivineFountain:
      return {O::DivineFountainDrink, O::DivineFountainLeave};
    case EventId::FaceTrader:
      return {O::FaceTraderTouch, O::FaceTraderTrade, O::FaceTraderLeave};
    case EventId::TheCleric: {
      std::vector<EventOption> out;
      if (gold >= kClericHealCost) out.push_back(O::ClericHeal);
      if (gold >= kClericPurifyCost) out.push_back(O::ClericPurify);
      out.push_back(O::ClericLeave);
      return out;
    }
    case EventId::WingStatue: {
      // Destroy needs an Attack whose BASE damage is at least 10
      // (CardHelper.hasCardWithXDamage reads baseDamage).
      const bool can_attack = std::any_of(
          master_deck.begin(), master_deck.end(), [](const Card& card) {
            const CardData& data = CARD_DATABASE.at(card.card_id);
            return data.type == CardType::Attack &&
                   data.damage >= kWingStatueAttackDamage;
          });
      std::vector<EventOption> out = {O::WingStatuePray};
      if (can_attack) out.push_back(O::WingStatueDestroy);
      out.push_back(O::WingStatueLeave);
      return out;
    }
    case EventId::LivingWall: {
      std::vector<EventOption> out = {O::LivingWallForget, O::LivingWallChange};
      if (any_upgradable(master_deck)) out.push_back(O::LivingWallGrow);
      return out;
    }
    case EventId::Transmogrifier:
      return {O::TransmogrifierPray, O::TransmogrifierLeave};
    case EventId::Purifier:
      return {O::PurifierPray, O::PurifierLeave};
    case EventId::UpgradeShrine: {
      std::vector<EventOption> out;
      if (any_upgradable(master_deck)) out.push_back(O::UpgradeShrinePray);
      out.push_back(O::UpgradeShrineLeave);
      return out;
    }
    case EventId::OminousForge: {
      std::vector<EventOption> out;
      if (any_upgradable(master_deck)) out.push_back(O::OminousForgeForge);
      out.push_back(O::OminousForgeRummage);
      out.push_back(O::OminousForgeLeave);
      return out;
    }
    case EventId::NoteForYourself:
      return {O::NoteForYourselfTakeAndGive, O::NoteForYourselfIgnore};
    case EventId::WeMeetAgain: {
      std::vector<EventOption> out;
      if (event.potion_index >= 0) out.push_back(O::WeMeetAgainGivePotion);
      if (event.gold_amount > 0) out.push_back(O::WeMeetAgainGiveGold);
      if (event.card_uid >= 0) out.push_back(O::WeMeetAgainGiveCard);
      out.push_back(O::WeMeetAgainAttack);
      return out;
    }
    case EventId::WomanInBlue:
      // Never masked: the gate is 50 gold, and the dearest costs 40.
      return {O::WomanInBlueBuyOne, O::WomanInBlueBuyTwo,
              O::WomanInBlueBuyThree, O::WomanInBlueLeave};
    case EventId::DeadAdventurer:
      return {O::DeadAdventurerSearch, O::DeadAdventurerLeave};
    case EventId::Mushrooms:
      return {O::MushroomsStomp, O::MushroomsEat};
    default:
      // No decision: Bonfire Spirits, Wheel of Change, Lab, Match and Keep.
      return {};
  }
}

void RunState::finish_event() {
  event.active = false;
  // combatRewardScreen.open: potions that did not all fit wait on the reward
  // screen, which has no card reward (noCardsInRewards). Proceed there is
  // skip_card_reward, which leaves the room.
  if (!pending_potion_rewards.empty()) {
    card_reward.clear();
    phase = Phase::Reward;
    return;
  }
  leave_room();
}

void RunState::offer_event_potions(int count) {
  // Drawn even with Sozu: the rewards are made, and claiming them gets nothing.
  std::vector<PotionId> offered;
  for (int i = 0; i < count; ++i) {
    offered.push_back(any_potion(potion_rng_for_floor()));
  }
  offer_potion_rewards(offered);
}

DeckCardRarity deck_card_rarity(CardId id) {
  // By the card the id grew or was upgraded from: an upgrade or a Rampage rung
  // keeps its card's rarity. Both ladders are walked back, since a rung can sit
  // on either (CARD_UPGRADES, CARD_GROWTH).
  CardId base = id;
  for (bool stepped = true; stepped;) {
    stepped = false;
    for (const auto* edges : {&CARD_UPGRADES, &CARD_GROWTH}) {
      for (const auto& [from, to] : *edges) {
        if (to == base) {
          base = from;
          stepped = true;
          break;
        }
      }
      if (stepped) break;
    }
  }
  if (CARD_DATABASE.at(base).type == CardType::Curse) {
    return DeckCardRarity::Curse;
  }
  if (is_basic_card(base)) return DeckCardRarity::Basic;
  if (contains(IRONCLAD_COMMON_POOL, base)) return DeckCardRarity::Common;
  if (contains(IRONCLAD_UNCOMMON_POOL, base) ||
      contains(COLORLESS_UNCOMMON_POOL, base)) {
    return DeckCardRarity::Uncommon;
  }
  if (contains(IRONCLAD_RARE_POOL, base) ||
      contains(COLORLESS_RARE_POOL, base)) {
    return DeckCardRarity::Rare;
  }
  return DeckCardRarity::Special;
}

bool RunState::queue_event_deck_choice(DeckChoicePurpose purpose) {
  PendingDeckChoice choice{purpose, RelicId::BurningBlood, 1, {}, event.id,
                           false, std::nullopt, DeckChoiceService::None};
  const bool any = std::any_of(
      master_deck.begin(), master_deck.end(),
      [&choice](const Card& card) { return choice_can_take(choice, card); });
  if (any) pending_deck_choices.push_back(choice);
  return any;
}

void RunState::apply_event_deck_change(DeckChoicePurpose purpose,
                                       const std::vector<int>& uids) {
  for (int uid : uids) {
    const auto it =
        std::find_if(master_deck.begin(), master_deck.end(),
                     [uid](const Card& card) { return card.uid == uid; });
    if (it == master_deck.end()) continue;
    const int index = static_cast<int>(it - master_deck.begin());
    const Card picked = *it;
    switch (purpose) {
      case DeckChoicePurpose::Upgrade:
        upgrade_card_in_place(master_deck[index]);
        break;
      case DeckChoicePurpose::Remove:
      case DeckChoicePurpose::Store:
        // Note For Yourself stores the card for a next run that never comes
        // (Rob E8), so storing is a removal.
        remove_card_from_deck(index);
        break;
      case DeckChoicePurpose::Transform:
        // removeCard, then transformCard(c, false, miscRng): no upgrade, and
        // obtained through add_card (Omamori, the Eggs, Ceramic Fish).
        if (remove_card_from_deck(index)) {
          add_card(Card{draw_from(transform_pool(picked.card_id),
                                  event_rng_for_floor())});
        }
        break;
      case DeckChoicePurpose::Offer:
        // Bonfire Spirits: setReward by the offered card's rarity, THEN
        // removeCard, so a Parasite pays Spirit Poop and then its 3 Max HP.
        switch (deck_card_rarity(picked.card_id)) {
          case DeckCardRarity::Curse:
            // Circlet if Spirit Poop is held, which needs this event twice.
            obtain_relic(RelicId::SpiritPoop);
            break;
          case DeckCardRarity::Basic:
            break;
          case DeckCardRarity::Common:
          case DeckCardRarity::Special:
            heal(kBonfireCommonHeal);
            break;
          case DeckCardRarity::Uncommon:
            heal(max_hp);
            break;
          case DeckCardRarity::Rare:
            // increaseMaxHp(10, false), which heals 10, then heal to full.
            gain_max_hp(kBonfireRareMaxHp);
            heal(max_hp);
            break;
        }
        remove_card_from_deck(index);
        break;
      case DeckChoicePurpose::Bottle:
      case DeckChoicePurpose::Duplicate:
        break;  // relics' purposes; no event opens one
    }
  }
}

void RunState::apply_wheel_result(int result) {
  switch (result) {
    case 0:
      gain_gold(kWheelGold);
      break;
    case 1: {
      // A relic on a reward screen, claimed: obtained.
      std::mt19937 rng =
          make_stream(run_seed, RngStream::Relic, static_cast<uint32_t>(floor));
      if (const std::optional<RelicId> relic =
              draw_screenless_relic(relic_tier_standard(rng))) {
        obtain_relic(*relic);
      }
      break;
    }
    case 2:
      heal(max_hp);
      break;
    case 3:
      add_card(Card{CardId::Decay});
      break;
    case 4:
      // Skipped when nothing can be removed.
      queue_event_deck_choice(DeckChoicePurpose::Remove);
      break;
    default:
      // HP_LOSS with no owner: only Tungsten Rod changes it.
      take_event_damage(truncated_share(max_hp, kWheelHpLossFraction),
                        EventDamage::HpLoss);
      break;
  }
}

bool RunState::choose_event_option(EventOption option) {
  if (has_pending_deck_choice()) return false;
  const std::vector<EventOption> offered = event_options();
  if (std::find(offered.begin(), offered.end(), option) == offered.end()) {
    return false;
  }

  // The relic an option grants: the standard tier roll, then a screenless
  // relic of that tier, on the floor's relic stream as chests, elites and Dig
  // draw (events.md §4.4).
  const auto random_event_relic = [this]() -> std::optional<RelicId> {
    std::mt19937 rng =
        make_stream(run_seed, RngStream::Relic, static_cast<uint32_t>(floor));
    return draw_screenless_relic(relic_tier_standard(rng));
  };

  switch (option) {
    case EventOption::BigFishBanana:
      heal(event.hp_amount);
      break;
    case EventOption::BigFishDonut:
      gain_max_hp(kBigFishMaxHp);
      break;
    case EventOption::BigFishBox:
      // Regret and a relic, curse first for Omamori and relic first for
      // everything else (§4.2). An exhausted tier would be Circlet in StS,
      // which no Act 1 run can reach.
      if (const std::optional<RelicId> relic = random_event_relic()) {
        obtain_curse_then_relic(CardId::Regret, *relic);
      } else {
        add_card(Card{CardId::Regret});
      }
      break;

    case EventOption::GoldenIdolTake:
      // Circlet if Golden Idol is already held, which needs this event twice.
      obtain_relic(RelicId::GoldenIdol);
      event.screen = 1;
      return true;
    case EventOption::GoldenIdolLeave:
      break;
    case EventOption::GoldenIdolOutrun:
      add_card(Card{CardId::Injury});
      break;
    case EventOption::GoldenIdolSmash:
      take_event_damage(event.hp_amount, EventDamage::Unowned);
      break;
    case EventOption::GoldenIdolHide:
      lose_max_hp(event.hp_amount2);
      break;

    case EventOption::GoopGather:
      // Damage, then the gold.
      take_event_damage(kGoopDamage, EventDamage::Player);
      if (!is_terminal()) gain_gold(kGoopGold);
      break;
    case EventOption::GoopLeave:
      lose_gold(event.gold_amount);
      break;

    case EventOption::SsssserpentAgree: {
      // StS's order: the curse's Omamori check, the gold, then the curse
      // joins the deck when its effect finishes.
      const Card doubt{CardId::Doubt};
      const bool negated = omamori_negates(doubt);
      gain_gold(kSsssserpentGold);
      if (!negated) add_card_past_omamori(doubt);
      break;
    }
    case EventOption::SsssserpentDisagree:
      break;

    case EventOption::ScrapOozeReachIn: {
      take_event_damage(
          kScrapOozeDamage + event.attempts * kScrapOozeDamageStep,
          EventDamage::Unowned);
      if (is_terminal()) return true;
      const int roll =
          std::uniform_int_distribution<int>(0, 99)(event_rng_for_floor());
      const int chance =
          kScrapOozeChance + event.attempts * kScrapOozeChanceStep;
      if (!scrap_ooze_finds_relic(roll, chance)) {
        ++event.attempts;  // the screen repeats, dearer and likelier
        return true;
      }
      if (const std::optional<RelicId> relic = random_event_relic()) {
        obtain_relic(*relic);
      }
      break;
    }
    case EventOption::ScrapOozeLeave:
      break;

    case EventOption::ShiningLightEnter:
      // Damage, then two random upgrades (one if only one card can be).
      take_event_damage(event.hp_amount, EventDamage::Player);
      if (!is_terminal()) {
        upgrade_random_cards(std::nullopt, kShiningLightUpgrades,
                             event_rng_for_floor());
      }
      break;
    case EventOption::ShiningLightLeave:
      break;

    case EventOption::GoldenShrinePray:
      gain_gold(kGoldenShrineGold);
      break;
    case EventOption::GoldenShrineDesecrate:
      gain_gold(kGoldenShrineDesecrateGold);
      add_card(Card{CardId::Regret});
      break;
    case EventOption::GoldenShrineLeave:
      break;

    case EventOption::DivineFountainDrink:
      // Every curse that can leave, last first as StS walks the deck. Curse of
      // the Bell refuses in remove_card_from_deck; Parasite charges its 3 Max
      // HP there.
      for (int i = static_cast<int>(master_deck.size()) - 1; i >= 0; --i) {
        if (CARD_DATABASE.at(master_deck[i].card_id).type == CardType::Curse) {
          remove_card_from_deck(i);
        }
      }
      break;
    case EventOption::DivineFountainLeave:
      break;

    case EventOption::FaceTraderTouch:
      // The gold, then the damage.
      gain_gold(kFaceTraderGold);
      take_event_damage(event.hp_amount, EventDamage::Unowned);
      break;
    case EventOption::FaceTraderTrade: {
      // A face not already held, each equally likely; Circlet once all five
      // are held, which one Face Trader per run cannot reach.
      std::vector<RelicId> faces;
      for (RelicId face : face_trader_faces()) {
        if (!has_relic(face)) faces.push_back(face);
      }
      if (!faces.empty()) {
        obtain_relic(faces[std::uniform_int_distribution<size_t>(
            0, faces.size() - 1)(event_rng_for_floor())]);
      }
      break;
    }
    case EventOption::FaceTraderLeave:
      break;

    // Each deck choice below is opened only when a card is eligible, as StS's
    // events guard their grids, and the event then ends; the room exits once
    // the choice is answered (leave_room waits for it).
    case EventOption::ClericHeal:
      lose_gold(kClericHealCost);
      heal(event.hp_amount);
      break;
    case EventOption::ClericPurify:
      // No card to remove: no grid, and no gold taken.
      if (queue_event_deck_choice(DeckChoicePurpose::Remove)) {
        lose_gold(kClericPurifyCost);
      }
      break;
    case EventOption::ClericLeave:
      break;

    case EventOption::WingStatuePray:
      // The damage (owned by the player), then the removal.
      take_event_damage(kWingStatueDamage, EventDamage::Player);
      if (!is_terminal()) queue_event_deck_choice(DeckChoicePurpose::Remove);
      break;
    case EventOption::WingStatueDestroy:
      gain_gold(std::uniform_int_distribution<int>(
          kWingStatueGoldMin, kWingStatueGoldMax)(event_rng_for_floor()));
      break;
    case EventOption::WingStatueLeave:
      break;

    case EventOption::LivingWallForget:
      queue_event_deck_choice(DeckChoicePurpose::Remove);
      break;
    case EventOption::LivingWallChange:
      queue_event_deck_choice(DeckChoicePurpose::Transform);
      break;
    case EventOption::LivingWallGrow:
      queue_event_deck_choice(DeckChoicePurpose::Upgrade);
      break;

    case EventOption::TransmogrifierPray:
      queue_event_deck_choice(DeckChoicePurpose::Transform);
      break;
    case EventOption::PurifierPray:
      queue_event_deck_choice(DeckChoicePurpose::Remove);
      break;
    case EventOption::UpgradeShrinePray:
      queue_event_deck_choice(DeckChoicePurpose::Upgrade);
      break;
    case EventOption::TransmogrifierLeave:
    case EventOption::PurifierLeave:
    case EventOption::UpgradeShrineLeave:
      break;

    case EventOption::OminousForgeForge:
      queue_event_deck_choice(DeckChoicePurpose::Upgrade);
      break;
    case EventOption::OminousForgeRummage:
      obtain_curse_then_relic(CardId::Pain, RelicId::WarpedTongs);
      break;
    case EventOption::OminousForgeLeave:
      break;

    case EventOption::NoteForYourselfTakeAndGive:
      // The noted card: a fresh profile's Iron Wave (Rob E8). StS adds it
      // directly with every relic's onObtainCard (the Eggs, Ceramic Fish) and
      // no Omamori check, which add_card is for a card that is not a curse.
      // Then a card is stored: removed, and the Iron Wave may be the one.
      add_card(Card{CardId::IronWave});
      queue_event_deck_choice(DeckChoicePurpose::Store);
      break;
    case EventOption::NoteForYourselfIgnore:
      break;

    // Each gift is paid, then a relic obtained at once (spawnRelicAndObtain).
    case EventOption::WeMeetAgainGivePotion:
      // The slot cannot have moved: the lock keeps every potion in place.
      if (event.potion_index < static_cast<int>(potions.size())) {
        potions.erase(potions.begin() + event.potion_index);
      }
      if (const std::optional<RelicId> relic = random_event_relic()) {
        obtain_relic(*relic);
      }
      break;
    case EventOption::WeMeetAgainGiveGold:
      lose_gold(event.gold_amount);
      if (const std::optional<RelicId> relic = random_event_relic()) {
        obtain_relic(*relic);
      }
      break;
    case EventOption::WeMeetAgainGiveCard: {
      // masterDeck.removeCard, which does not check bottles: a bottled card
      // leaves with its bottle mark.
      const auto it = std::find_if(
          master_deck.begin(), master_deck.end(),
          [this](const Card& card) { return card.uid == event.card_uid; });
      remove_card_from_deck(static_cast<int>(it - master_deck.begin()),
                            /*allow_bottled=*/true);
      if (const std::optional<RelicId> relic = random_event_relic()) {
        obtain_relic(*relic);
      }
      break;
    }
    case EventOption::WeMeetAgainAttack:
      break;

    // Paid, then the potions on the reward screen (finish_event opens it if
    // they do not all fit).
    case EventOption::WomanInBlueBuyOne:
      lose_gold(kWomanInBlueCostOne);
      offer_event_potions(1);
      break;
    case EventOption::WomanInBlueBuyTwo:
      lose_gold(kWomanInBlueCostTwo);
      offer_event_potions(2);
      break;
    case EventOption::WomanInBlueBuyThree:
      lose_gold(kWomanInBlueCostThree);
      offer_event_potions(3);
      break;
    case EventOption::WomanInBlueLeave:
      break;

    case EventOption::DeadAdventurerSearch:
      search_dead_adventurer(
          std::uniform_int_distribution<int>(0, 99)(event_rng_for_floor()));
      return true;
    case EventOption::DeadAdventurerLeave:
      break;

    case EventOption::MushroomsStomp:
      // The fight's rewards first: gold misc 20-30 and Odd Mushroom (Circlet
      // if already held, which needs this event twice).
      event_fight_gold = std::uniform_int_distribution<int>(
          kMushroomsFightGoldMin,
          kMushroomsFightGoldMax)(event_rng_for_floor());
      event_fight_relics.push_back(RelicId::OddMushroom);
      event.active = false;
      begin_event_combat(EventEncounter::MushroomLair, /*elite_trigger=*/false);
      return true;
    case EventOption::MushroomsEat:
      // The heal, then Parasite through ShowCardAndObtainEffect, so Omamori
      // can stop it.
      heal(event.hp_amount);
      add_card(Card{CardId::Parasite});
      break;

    default:
      return false;  // not an option event_options offers
  }
  finish_event();
  return true;
}

void RunState::search_dead_adventurer(int roll) {
  if (roll < dead_adventurer_chance(event.attempts)) {
    // The elite returns. Its gold (misc 25-35) goes on the room's list, then,
    // as "Fight!" advances, each reward not yet found: 30 more gold into the
    // same reward, and a relic of the standard tier, which addRelicToRewards
    // does not restrict to screenless ones.
    event_fight_gold = std::uniform_int_distribution<int>(
        kDeadAdventurerFightGoldMin,
        kDeadAdventurerFightGoldMax)(event_rng_for_floor());
    std::mt19937 relic_rng =
        make_stream(run_seed, RngStream::Relic, static_cast<uint32_t>(floor));
    for (int i = event.attempts; i < kDeadAdventurerRewards; ++i) {
      if (event.rewards[i] == DeadAdventurerReward::Gold) {
        event_fight_gold += kDeadAdventurerGold;
      } else if (event.rewards[i] == DeadAdventurerReward::Relic) {
        if (const std::optional<RelicId> relic =
                draw_relic(relic_tier_standard(relic_rng))) {
          event_fight_relics.push_back(*relic);
        }
      }
    }
    event.active = false;
    begin_event_combat(dead_adventurer_encounter(event.elite),
                       /*elite_trigger=*/true);
    return;
  }

  // The next reward in the shuffled order, and the chance rises by 25.
  const DeadAdventurerReward found = event.rewards[event.attempts];
  ++event.attempts;
  if (found == DeadAdventurerReward::Gold) {
    gain_gold(kDeadAdventurerGold);  // player.gainGold: no Golden Idol
  } else if (found == DeadAdventurerReward::Relic) {
    // returnRandomScreenlessRelic, obtained at once, as the other events'.
    std::mt19937 rng =
        make_stream(run_seed, RngStream::Relic, static_cast<uint32_t>(floor));
    if (const std::optional<RelicId> relic =
            draw_screenless_relic(relic_tier_standard(rng))) {
      obtain_relic(*relic);
    }
  }
  // After the third, only "Leave" is left, which advances on its own.
  if (event.attempts >= kDeadAdventurerRewards) finish_event();
}

std::vector<CardId> play_match_and_keep(std::vector<CardId> board,
                                        std::mt19937& rng, int attempts) {
  std::vector<CardId> kept;
  // Twelve cards and five attempts never leave fewer than two; the guard is
  // for a board a caller builds smaller.
  for (int a = 0; a < attempts && board.size() >= 2; ++a) {
    // Two different face-down cards: the second is drawn from the rest.
    const int n = static_cast<int>(board.size());
    const int first = std::uniform_int_distribution<int>(0, n - 1)(rng);
    int second = std::uniform_int_distribution<int>(0, n - 2)(rng);
    if (second >= first) ++second;
    // Not a pair: both turn back over, and nothing is remembered.
    if (board[first] != board[second]) continue;
    kept.push_back(board[first]);
    board.erase(board.begin() + std::max(first, second));
    board.erase(board.begin() + std::min(first, second));
  }
  return kept;
}

std::vector<CardId> RunState::match_and_keep_board() {
  // initializeCards' order. getCard draws the class pools, so Prismatic
  // Shard does not widen them; getCurse is CURSE_POOL; the start card is Bash.
  // StS draws the colorless card on shuffleRng and the rest on cardRng; the
  // engine's cards use the floor's card stream (E3).
  std::mt19937& rng = card_rng_for_floor();
  std::vector<CardId> board;
  board.push_back(draw_from(IRONCLAD_RARE_POOL, rng));
  board.push_back(draw_from(IRONCLAD_UNCOMMON_POOL, rng));
  board.push_back(draw_from(IRONCLAD_COMMON_POOL, rng));
  board.push_back(draw_from(COLORLESS_UNCOMMON_POOL, rng));
  board.push_back(draw_from(CURSE_POOL, rng));
  board.push_back(CardId::Bash);
  // Each card, then its copy (makeStatEquivalentCopy).
  const std::vector<CardId> firsts = board;
  board.insert(board.end(), firsts.begin(), firsts.end());
  return board;
}

void RunState::resolve_match_and_keep(std::vector<CardId> board) {
  std::shuffle(board.begin(), board.end(), event_rng_for_floor());
  std::mt19937 rng = make_stream(run_seed, RngStream::AutoResolve,
                                 static_cast<uint32_t>(floor));
  // A match obtains makeCopy(), an unupgraded card, through
  // ShowCardAndObtainEffect: Omamori may stop a curse, and the Eggs upgrade
  // it in onObtainCard. add_card is that path.
  for (CardId id : play_match_and_keep(std::move(board), rng,
                                       kMatchAndKeepAttempts)) {
    add_card(Card{id});
  }
}

void RunState::take_event_damage(int amount, EventDamage kind) {
  const int lost = event_damage_after_relics(
      amount, kind, has_relic(RelicId::TheBoot), has_relic(RelicId::Torii),
      has_relic(RelicId::TungstenRod));
  if (lost <= 0) return;
  hp = std::max(0, hp - lost);
  if (hp >= 1) return;

  // The death intercept, as at the end of AbstractPlayer.damage (§4.1; task #7,
  // potion-effects.md §5.4): Fairy in a Bottle first, else an unused Lizard
  // Tail. Out of combat, so Magic Flower's bonus does not apply.
  const auto fairy =
      std::find(potions.begin(), potions.end(), PotionId::FairyPotion);
  if (fairy != potions.end()) {
    potions.erase(fairy);
    heal(std::max(1, max_hp * potion_potency(PotionId::FairyPotion) / 100));
    return;
  }
  if (HeldRelic* tail = held_relic(RelicId::LizardTail);
      tail && tail->counter != kLizardTailUsedUp) {
    tail->counter = kLizardTailUsedUp;
    heal(std::max(1, max_hp / 2));
    return;
  }
  outcome = Outcome::Lost;
}

void RunState::obtain_curse_then_relic(CardId curse, RelicId relic) {
  const Card card{curse};
  const bool negated = omamori_negates(card);
  obtain_relic(relic);
  if (!negated) add_card_past_omamori(card);
}

// ============================================================================
// Neow (docs/design/neow.md)
// ============================================================================

bool RunState::lose_relic(RelicId id) {
  const auto it =
      std::find_if(relics.begin(), relics.end(),
                   [id](const HeldRelic& held) { return held.id == id; });
  if (it == relics.end()) return false;
  relics.erase(it);
  return true;
}

std::vector<Card> RunState::roll_neow_card_reward(bool rare_only) {
  std::vector<Card> reward;
  for (int i = 0; i < kCardRewardSize; ++i) {
    // NeowReward.rollRarity, drawn even when rare_only overrides it.
    const bool uncommon =
        std::uniform_real_distribution<float>(0.0f, 1.0f)(neow_rng) < 0.33f;
    const CardRarity rarity = rare_only  ? CardRarity::Rare
                              : uncommon ? CardRarity::Uncommon
                                         : CardRarity::Common;
    const std::vector<CardId>& pool = rarity == CardRarity::Rare
                                          ? IRONCLAD_RARE_POOL
                                          : rarity == CardRarity::Uncommon
                                                ? IRONCLAD_UNCOMMON_POOL
                                                : IRONCLAD_COMMON_POOL;
    // `while (retVal.contains(card))` redraws a repeat: the same as one draw
    // over the cards not yet offered, which keeps the draw count fixed.
    std::vector<CardId> candidates;
    for (CardId id : pool) {
      const bool offered =
          std::any_of(reward.begin(), reward.end(),
                      [id](const Card& card) { return card.card_id == id; });
      if (!offered) candidates.push_back(id);
    }
    reward.push_back(Card{draw_from(candidates, neow_rng)});
  }
  return reward;
}

std::vector<Card> RunState::roll_neow_colorless_reward(bool rare_only) {
  std::vector<Card> reward;
  for (int i = 0; i < kCardRewardSize; ++i) {
    // The roll is drawn and then overridden: rare, or a common promoted to
    // uncommon, so the rarity is fixed by the blessing.
    std::uniform_real_distribution<float>(0.0f, 1.0f)(neow_rng);
    const std::vector<CardId>& pool =
        rare_only ? COLORLESS_RARE_POOL : COLORLESS_UNCOMMON_POOL;
    std::vector<CardId> candidates;
    for (CardId id : pool) {
      const bool offered =
          std::any_of(reward.begin(), reward.end(),
                      [id](const Card& card) { return card.card_id == id; });
      if (!offered) candidates.push_back(id);
    }
    // getColorlessCardFromPool draws on cardRng (neow.md N3).
    reward.push_back(Card{draw_from(candidates, card_rng_for_floor())});
  }
  return reward;
}

bool RunState::queue_neow_deck_choice(DeckChoicePurpose purpose, int picks) {
  PendingDeckChoice choice{purpose, RelicId::BurningBlood, picks, {},
                           std::nullopt, /*neow=*/true, std::nullopt,
                           DeckChoiceService::None};
  std::vector<int> eligible;
  for (const Card& card : master_deck) {
    if (choice_can_take(choice, card)) eligible.push_back(card.uid);
  }
  if (eligible.empty()) return false;
  choice.eligible_uids = std::move(eligible);
  pending_deck_choices.push_back(std::move(choice));
  return true;
}

void RunState::apply_neow_deck_change(DeckChoicePurpose purpose,
                                      const std::vector<int>& uids) {
  for (int uid : uids) {
    const auto it =
        std::find_if(master_deck.begin(), master_deck.end(),
                     [uid](const Card& card) { return card.uid == uid; });
    if (it == master_deck.end()) continue;
    const int index = static_cast<int>(it - master_deck.begin());
    const Card picked = *it;
    switch (purpose) {
      case DeckChoicePurpose::Upgrade:
        upgrade_card_in_place(master_deck[index]);
        break;
      case DeckChoicePurpose::Remove:
        remove_card_from_deck(index, /*allow_bottled=*/true);
        break;
      case DeckChoicePurpose::Transform:
        // removeCard, then transformCard(c, false, NeowEvent.rng): no upgrade,
        // and obtained through add_card. Transform two removes both before
        // either transform in StS; the draws come in the same order here.
        if (remove_card_from_deck(index, /*allow_bottled=*/true)) {
          add_card(Card{draw_from(transform_pool(picked.card_id), neow_rng)});
        }
        break;
      default:
        break;  // Neow opens no other purpose
    }
  }
}

bool RunState::choose_neow_blessing(NeowBonus bonus) {
  if (is_terminal() || phase != Phase::Neow) return false;
  const auto it = std::find_if(
      neow_blessings.begin(), neow_blessings.end(),
      [bonus](const NeowBlessing& b) { return b.bonus == bonus; });
  if (it == neow_blessings.end()) return false;
  const NeowBlessing chosen = *it;
  neow_blessings.clear();

  // hp_bonus is set when the blessings are rolled; Max HP cannot change
  // between that and the choice, so reading it now is the same number.
  const int hp_bonus = neow_hp_bonus(max_hp);

  // NeowReward.activate: the drawback first. Take damage with the large Max
  // HP gain ends at 72/96 this way round, 69/96 the other.
  switch (chosen.drawback) {
    case NeowDrawback::LoseMaxHp:
      lose_max_hp(hp_bonus);
      break;
    case NeowDrawback::LoseAllGold:
      lose_gold(gold);
      break;
    case NeowDrawback::TakeDamage:
      take_event_damage(neow_damage(hp), EventDamage::HpLoss);
      break;
    case NeowDrawback::Curse:  // after the bonus, below
    case NeowDrawback::None:
      break;
  }

  switch (chosen.bonus) {
    case NeowBonus::ThreeCards:
      queue_card_reward(roll_neow_card_reward(false));
      break;
    case NeowBonus::ThreeRareCards:
      queue_card_reward(roll_neow_card_reward(true));
      break;
    case NeowBonus::RandomColorless:
      queue_card_reward(roll_neow_colorless_reward(false));
      break;
    case NeowBonus::RareColorless:
      queue_card_reward(roll_neow_colorless_reward(true));
      break;
    case NeowBonus::OneRandomRareCard:
      // getCard(RARE, NeowEvent.rng), obtained.
      add_card(Card{draw_from(IRONCLAD_RARE_POOL, neow_rng)});
      break;
    case NeowBonus::RemoveCard:
      queue_neow_deck_choice(DeckChoicePurpose::Remove, 1);
      break;
    case NeowBonus::RemoveTwo:
      queue_neow_deck_choice(DeckChoicePurpose::Remove, 2);
      break;
    case NeowBonus::UpgradeCard:
      queue_neow_deck_choice(DeckChoicePurpose::Upgrade, 1);
      break;
    case NeowBonus::TransformCard:
      queue_neow_deck_choice(DeckChoicePurpose::Transform, 1);
      break;
    case NeowBonus::TransformTwo:
      queue_neow_deck_choice(DeckChoicePurpose::Transform, 2);
      break;
    case NeowBonus::ThreePotions: {
      // Three getRandomPotion, a flat draw over every potion, on potionRng.
      std::vector<PotionId> potions_offered;
      for (int i = 0; i < 3; ++i) {
        potions_offered.push_back(any_potion(potion_rng_for_floor()));
      }
      // combatRewardScreen.open() rolls a card reward at Neow's 3/37, which
      // the blessing then removes: never shown, but the counter has moved
      // (neow.md §2.3), as with Cauldron's at a shop.
      roll_card_reward(RewardSource::Event);  // rolled, then removed
      offer_potion_rewards(potions_offered);
      break;
    }
    case NeowBonus::RandomCommonRelic:
      // returnRandomRelic: the front of the pool, with no screenless redraw.
      if (const std::optional<RelicId> drawn = draw_relic(RelicTier::Common)) {
        obtain_relic(*drawn);
      }
      break;
    case NeowBonus::RareRelic:
      if (const std::optional<RelicId> drawn = draw_relic(RelicTier::Rare)) {
        obtain_relic(*drawn);
      }
      break;
    case NeowBonus::BossRelic:
      // loseRelic(relics.get(0)), the starter relic, BEFORE the draw: that is
      // why Black Blood, which wants Burning Blood held, never spawns
      // (relic.h).
      if (!relics.empty()) lose_relic(relics.front().id);
      if (const std::optional<RelicId> drawn = draw_relic(RelicTier::Boss)) {
        obtain_relic(*drawn);
      }
      break;
    case NeowBonus::NeowsLament:
      obtain_relic(RelicId::NeowsLament);
      break;
    case NeowBonus::MaxHp:
      gain_max_hp(hp_bonus);
      break;
    case NeowBonus::LargeMaxHp:
      gain_max_hp(2 * hp_bonus);
      break;
    case NeowBonus::HundredGold:
      gain_gold(100);
      break;
    case NeowBonus::TwoFiftyGold:
      gain_gold(250);
      break;
  }

  // NeowReward.update obtains the curse a frame after activate, once the
  // bonus has opened its screen, so Transform two's grid does not list it.
  // CardLibrary.getCurse, on cardRng.
  if (chosen.drawback == NeowDrawback::Curse) {
    add_card(Card{draw_from(CURSE_POOL, card_rng_for_floor())});
  }

  // Neow ends now, or when its last screen closes: skip_card_reward and
  // resolve_deck_choice both reach leave_room, which waits for any deck
  // choice still open.
  if (card_reward.empty()) leave_room();
  return true;
}

}  // namespace minispire
