#ifndef MINISPIRE_RUN_STATE_H
#define MINISPIRE_RUN_STATE_H

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "card.h"
#include "combat_state.h"
#include "encounter.h"
#include "event.h"
#include "map.h"
#include "run_rng.h"
#include "neow.h"
#include "turn_loop.h"  // IRONCLAD_MAX_HP, start_combat, starter_deck

namespace minispire {

// A mode that persists across steps, with a varying legal-action set — exactly
// how combat already works. Not one decision. See docs/design/v2-spec.md §4.
//
// The declaration order IS the observation's phase one-hot (block 5), so these
// values are an interface: renumbering them silently changes the observation.
//
// NOTE: these are NOT the map's room types, which are a different 7 and look
// interchangeable (§5.4). Do not share an enum between them.
enum class Phase {
  Neow = 0,   // run start; exits when a blessing is chosen
  Map,        // after any room resolves; exits when a path node is chosen
  Combat,     // monster/elite/boss node; exits when all enemies die or you do
  Reward,     // combat won; exits when rewards are taken or skipped
  Shop,       // merchant node; exits when the player leaves
  Rest,       // rest node; exits when an option is taken
  Event,      // event node; exits when the event resolves
  Treasure,   // chest — a pass-through, unless Cursed Key is held: then it
              // waits for open or leave-closed (treasure-room.md)
};

inline constexpr int kNumPhases = 8;

// Rarity of an obtainable card. Only the three a reward can roll — Basic and
// Special are not drawn from (§4.2).
enum class CardRarity { Common, Uncommon, Rare };

// How many cards a normal reward offers. Question Card makes it 4 (§8); that
// relic does not exist yet.
inline constexpr int kCardRewardSize = 3;

// The room a reward came from. Elites roll better, and a boss reward is always
// rare (§4.2). Shop is a card reward rolled in a shop — only Cauldron's, which
// StS creates and then removes (potion-effects.md §6.2, Rob W2). Event is a
// fight an event started (events.md §4.6): no room gold, the potion roll, and
// the normal card odds, since an EventRoom is not a MonsterRoom.
enum class RewardSource { Monster, Elite, Boss, Shop, Event };

// The rarity a card-reward roll lands on, the pity counter already added:
// AbstractRoom.getCardRarity's thresholds for the room. Rare below the rare
// chance (3, elite 10, shop 9), then uncommon for the next 37 (elite 40).
// A boss reward never rolls. Pure, so the thresholds are tested exhaustively.
CardRarity card_rarity_for_roll(int roll, RewardSource source);

// The pool a CARD REWARD draws from at one rarity. `prismatic` widens it to
// include the Colorless cards of that rarity (§6.16, §6.8's ruling).
//
// Declared here rather than left file-local so the widening can be tested
// DIRECTLY: it is a pure function, so membership is provable exhaustively
// instead of being sampled from draws. The earlier version of that test drew
// rewards across 40 seeds and asserted a colorless card turned up, which made
// an RNG-independent fact depend on the RNG.
//
// NOT the shop's pool. `pool_of` in run_state.cc feeds the shop's typed slots,
// and Prismatic Shard must not touch shop stock.
std::vector<CardId> reward_pool(CardRarity rarity, bool prismatic);

// What you can do at a campfire (§8).
//
// Five, not six: Recall obtains the Ruby Key and is Act 4 content, so it can
// never occur in v2.0.0 and reserving a slot for it would be a dead index
// (§5.1 rule 5).
//
// Lift, Toke and Dig each need a relic — Girya, Peace Pipe, Shovel — all of
// which ARE reachable in Act 1, so they keep their slots even though relics do
// not exist yet.
enum class RestOption {
  Rest = 0,   // heal 30% of max HP
  Smith,      // upgrade a card in the master deck
  Lift,       // Girya
  Toke,       // Peace Pipe
  Dig,        // Shovel
};

inline constexpr int kNumRestOptions = 5;
// The action space reserves exactly this many indices for rest options
// (turn_loop.h). Declared twice because run_state.h includes turn_loop.h and
// not the reverse; this assert is what stops the two drifting.
static_assert(kNumRestOptions == kRestOptionBlockSize,
              "rest options and their action block must be the same width");

// Fraction of max HP a campfire restores. Truncated, as the game does.
inline constexpr float kRestHealFraction = 0.30f;

// Girya's Lift can be used three times in a run, for +3 Strength total. The cap
// is on USES, not on Strength, which is the same thing only because each Lift
// gives exactly 1.
inline constexpr int kGiryaMaxUses = 3;

// Regal Pillow's extra healing — a FLAT bonus added after the percentage, not a
// change to the fraction.
inline constexpr int kRegalPillowHeal = 15;

// What Rest heals before the cap at Max HP, Regal Pillow aside: 30% of Max HP,
// truncated. RestOption's button states this number, uncapped, so the view and
// rest_heal share it (run-tui.md Q22).
inline int rest_heal_amount(int max_hp) {
  return static_cast<int>(static_cast<float>(max_hp) * kRestHealFraction);
}

// Why a campfire button is greyed out (run-tui.md Q22), or None when it can be
// used. One reason per button, decided by RunState::rest_unusable.
enum class RestUnusable {
  None = 0,
  CoffeeDripper,     // Rest
  FusionHammer,      // Smith
  NothingToUpgrade,  // Smith
  GiryaUsedUp,       // Lift
  NothingToRemove,   // Toke
};

// Which tier a relic reward comes from for MOST sources, elites included:
// 50% common, 33% uncommon, 17% rare (wiki-confirmed).
//
// Deliberately its own constant even though it currently matches
// kChestSizeChances digit for digit. They are unrelated mechanics that happen to
// share three numbers, and sharing the array would mean a correction to chest
// sizes silently reassigned every elite relic.
inline constexpr int kRelicTierChances[] = {50, 33, 17};
RelicTier relic_tier_standard(std::mt19937& rng);

// The shop's own tier roll for its first two relic shelves, and not the one
// above: ShopScreen.rollRelicTier is `roll < 48` common, `roll < 82` uncommon,
// else rare, on merchantRng (relic-effects.md §6.32, Rob P1). sts_lightspeed
// agrees; wiki.gg's Merchant page gives 50/33/17, the general figure.
inline constexpr int kShopRelicTierChances[] = {48, 34, 18};
RelicTier shop_relic_tier_for_roll(int roll);  // roll in [0, 99]
RelicTier shop_relic_tier(std::mt19937& rng);

// Which end of a relic pool a draw takes. The shop takes the back
// (returnRandomRelicEnd); every other source takes the front
// (returnRandomRelic).
enum class PoolEnd { Front, Back };

inline constexpr int kNumRelicTiers = static_cast<int>(RelicTier::Special) + 1;

// Treasure chests do NOT use the standard distribution. A chest first rolls a
// size — 50% small, 33% medium, 17% large — and the size sets the tier odds:
//
//   small   75 / 25 /  0
//   medium  35 / 50 / 15
//   large    0 / 75 / 25
//
// So a large chest can never give a common, and a small can never give a rare.
// Cross-checked against the wiki's published aggregate of 49 / 42 / 9, which
// these reconstruct once weighted by size: .50(75)+.33(35)+.17(0) = 49.05,
// .50(25)+.33(50)+.17(75) = 41.75, .50(0)+.33(15)+.17(25) = 9.2.
enum class ChestSize { Small, Medium, Large };

inline constexpr int kChestSizeChances[] = {50, 33, 17};
// {common, uncommon} per size; rare is the remainder.
inline constexpr int kChestTierChances[3][2] = {{75, 25}, {35, 50}, {0, 75}};
inline constexpr int kChestGoldChances[] = {50, 35, 50};
// Each size's GOLD_AMT: the middle of what the chest pays, not the amount
// (chest_gold_amount).
inline constexpr int kChestGoldAmounts[] = {25, 50, 75};

// A chest's outcome as pure functions of its rolls (each 0..99, and the gold's
// unit draw). open_chest draws the rolls and calls these; they are exposed so
// the size, tier and gold rules can be tested over every roll instead of
// sampled across seeds.
ChestSize chest_size_for_roll(int size_roll);
RelicTier chest_tier_for_roll(ChestSize size, int roll);
// Whether this roll pays gold.
bool chest_pays_gold(ChestSize size, int roll);
// What a paying chest pays, for a unit draw in [0, 1): AbstractChest.open's
// Math.round(treasureRng.random(GOLD_AMT * 0.9f, GOLD_AMT * 1.1f)), where
// random(start, end) is start + nextFloat() * (end - start). Small 23–27,
// medium 45–55 (45 and 55 at half the weight of the rest), large 68–82
// (treasure-room.md §6, #70).
int chest_gold_amount(ChestSize size, float unit);

// A run's opening gold: Ironclad.getLoadout's CharSelectInfo(…, 80, 80, 0, 99,
// 5, …), which AbstractPlayer.initializeClass reads as `gold = info.gold`
// (neow.md N7, task #69).
inline constexpr int kIroncladStartingGold = 99;

// --- shops (§4.3) ---

// Base prices by card rarity: common, uncommon, rare.
inline constexpr int kCardRarityPrices[] = {50, 75, 150};

// Card removal starts here and gets permanently dearer each time it is used —
// the counter is per RUN, not per shop, which makes removal a resource the
// whole run competes for rather than a per-shop choice.
inline constexpr int kBaseRemovePrice = 75;
inline constexpr int kRemovePriceIncrease = 25;

// Shop discount relics. Applied one after the other, The Courier first, each
// rounded on its own (ShopScreen.applyDiscount), so holding both is about
// x0.40, the wiki's "a total 60%", and not exactly it (relic-effects.md
// §6.33, P-b).
inline constexpr float kMembershipCardFactor = 0.50f;
inline constexpr float kCourierFactor = 0.80f;

// Smiling Mask pins card removal here, immune to the two factors above.
inline constexpr int kSmilingMaskRemovalPrice = 50;

// The chance a colorless card The Courier restocks is rare, whichever slot it
// replaces: Exordium's colorlessRareChance.
inline constexpr float kColorlessRestockRareChance = 0.3f;

// libGDX's MathUtils.round, which every StS shop price that rounds goes
// through: to nearest, halves up.
int gdx_round(float x);

// ShopScreen.applyDiscount for each discount relic held, in init's order: The
// Courier's x0.8, then Membership Card's x0.5, each rounded (§6.33, P-b).
int shop_discount_for(int price, bool courier, bool membership);

// What card removal costs after `removals_bought` removals this run. init
// recomputes it from the base for each discount relic, so only the last one
// held counts: x0.5 with Membership Card whether or not The Courier is held
// (§6.33, P-d, Rob C2). Smiling Mask pins it at 50 over both.
int removal_price_for(int removals_bought, bool smiling_mask, bool courier,
                      bool membership);

// The price ShopScreen.setPrice gives a card The Courier restocks: the rarity
// price x jitter, x1.2 if colorless, x0.8 for The Courier, x0.5 for
// Membership Card, truncated once after every factor.
int restock_card_price_for(int rarity_price, float jitter, bool colorless,
                           bool courier, bool membership);

// Golden Idol's extra gold. The BONUS is rounded and added, rather than the
// whole 1.25x product being rounded — the same operation the reference uses.
inline constexpr float kGoldenIdolBonus = 0.25f;

// Question Card adds a card reward option; Busted Crown removes two.
inline constexpr int kQuestionCardExtraCards = 1;
inline constexpr int kBustedCrownFewerCards = 2;

// A shop's five class-card slots. Two attacks, two skills, one power, and the
// power slot promotes a COMMON roll to UNCOMMON.
inline constexpr int kShopCardSlots = 5;

// The two colorless slots that follow them: one UNCOMMON, one RARE, always in
// that order. They are priced from the same rarity table as class cards, times
// a markup — 75 and 150 become 90 and 180 before the random jitter.
inline constexpr float kColorlessShopMarkup = 1.2f;

// Why a deck choice is open — the pending_purpose of v2-spec §6.1, which the
// observation will need so "pick a card to bottle" does not alias another
// purpose. APPEND ONLY: the order will be block 18's.
// Bottle: the Bottled relics. Remove and Transform: Empty Cage and Astrolabe
// (relic-effects.md §6.30) and the events. Upgrade, Offer (Bonfire Spirits:
// removed, for a reward set by its rarity) and Store (Note For Yourself:
// removed): the events (events.md §3.3). Duplicate: Dolly's Mirror (§6.31).
enum class DeckChoicePurpose : uint8_t {
  Bottle, Remove, Transform, Upgrade, Offer, Store, Duplicate,
};

// A grid the player opened from a menu, and can cancel (run-env.md R2): the
// shop's card removal, the campfire's Smith and Toke. StS opens each with
// canCancel = true (ShopScreen, CampfireSmithEffect, CampfireTokeEffect), and
// cancelling returns to the shop or the campfire. Every other grid is forced:
// Neow's, the events' and the relics' open with no cancel.
enum class DeckChoiceService : uint8_t { None, ShopRemoval, Smith, Toke };

// One forced choice over the master deck, and what opened it.
struct PendingDeckChoice {
  DeckChoicePurpose purpose;
  // The relic that opened it, when `event` is empty.
  RelicId relic;
  // How many cards the choice takes. StS's grid select makes every pick before
  // anything happens, so picks are staged (by uid) and applied together, in
  // pick order, once the last is made: a card transformed by the first pick
  // can never be offered to the second.
  int picks = 1;
  std::vector<int> staged_uids;
  // The event that opened it, if an event did. Its Remove, Transform, Offer
  // and Store list getGroupWithoutBottledCards, so no bottled card is offered,
  // and its transforms do not upgrade (transformCard(c, false, miscRng)).
  std::optional<EventId> event;
  // Neow opened it (neow.md §5): getPurgeableCards or getUpgradableCards, as
  // a relic's, and transforms that do not upgrade, on Neow's generator.
  bool neow = false;
  // The cards the grid listed when it opened, by uid, when that is fixed.
  // StS opens a grid select on a group computed then, so a card obtained
  // while it is open is in the deck and not on the grid: Neow's curse, which
  // arrives after Transform two opens. Unset means "the deck as it is now".
  std::optional<std::vector<int>> eligible_uids;
  // A service grid (above). Answering it runs the service — buy_card_removal,
  // rest_smith or rest_toke — on the chosen copy.
  DeckChoiceService service = DeckChoiceService::None;

  bool cancellable() const { return service != DeckChoiceService::None; }
};

// A deck card's rarity as StS's CardRarity has it, which Bonfire Spirits pays
// by and We Meet Again filters on. Wider than CardRarity, which models only
// what a reward can roll. Pure, so every card is checked.
enum class DeckCardRarity : uint8_t {
  Basic, Common, Uncommon, Rare, Special, Curse,
};
DeckCardRarity deck_card_rarity(CardId id);

// Match and Keep's auto-resolve policy (v2-spec §9, Rob E9 (a)): each of
// `attempts` turns over two of the cards left on `board`, chosen uniformly,
// with no memory of earlier attempts. Two cards with the same id are a pair
// (GremlinMatchGame compares cardID): they leave the board and are kept.
// Returns the kept ids in the order matched. Pure, so the policy is tested on
// boards the test builds.
std::vector<CardId> play_match_and_keep(std::vector<CardId> board,
                                        std::mt19937& rng, int attempts);

// What a transform of `id` can become (AbstractDungeon.transformCard): a class
// card any common, uncommon or rare Ironclad card but itself; a colorless card
// any colorless card but itself; a curse any curse in CURSE_POOL but itself.
// Compared by base id, so Strike+ cannot become Strike. Pure, so the pools are
// tested exhaustively (relic-effects.md §6.30).
std::vector<CardId> transform_pool(CardId id);

// returnTrulyRandomCard's pool: every common, uncommon and rare Ironclad card,
// with no exclusion (Pandora's Box).
std::vector<CardId> class_card_pool();

// One item on offer.
struct ShopItem {
  Card card;
  // Visible to a player as the card's border colour, and what sets the price.
  CardRarity rarity = CardRarity::Common;
  int price = 0;
  bool sold = false;
  // The shop marks one card as discounted, and a player sees that tag. It is
  // not inferable from the price — a halved rare still costs more than a
  // full-price common — so under §1's parity rule it has to be state.
  bool on_sale = false;
};

struct ShopRelic {
  RelicId id = RelicId::BurningBlood;
  int price = 0;
  bool sold = false;
};

struct ShopPotion {
  PotionId id = PotionId::BloodPotion;
  int price = 0;
  bool sold = false;
};

// The room's event (events.md §3.1), StS's getCurrRoom().event. `active` is
// false once its last screen has advanced. The record itself lasts until the
// next room is entered, which resets it, because the room's event does in StS:
// We Meet Again's potion lock reads it on the map after the event (Rob B1).
//
// The amounts are the numbers an option states, fixed when the event is
// entered, as StS computes them in the event's constructor. Named for the
// observation slots they will fill (v2-spec §5.2.1, task #9), with each
// event's use noted where it is set.
// The card A Note For Yourself gives: a fresh profile's, an unupgraded Iron
// Wave, because an episode has no previous run to have stored one (events.md
// E8).
inline constexpr CardId kNoteForYourselfCard = CardId::IronWave;

struct EventState {
  bool active = false;
  EventId id = EventId::BigFish;
  // Which decision screen is showing. Golden Idol has two; the rest one.
  int screen = 0;
  int hp_amount = 0;
  int hp_amount2 = 0;
  int gold_amount = 0;
  // Failed attempts so far (Scrap Ooze).
  int attempts = 0;
  // We Meet Again's other two offers: a slot in `potions`, and a master-deck
  // card by uid. -1 when there is none to offer.
  int potion_index = -1;
  int card_uid = -1;
  // Dead Adventurer: the order its three rewards are found in, shuffled on
  // entry, and the elite under the body. `attempts` counts the searches that
  // found something, and sets the fight chance.
  std::array<DeadAdventurerReward, kDeadAdventurerRewards> rewards{};
  DeadAdventurerElite elite = DeadAdventurerElite::ThreeSentries;
};

// The run above the fight. See docs/design/v2-spec.md §3.
//
// RunState is the owner of record ACROSS fights. A fight is a projection of run
// state into a CombatState (begin_combat) and a write-back of the results
// (end_combat). Within a fight, CombatState holds what it needs outright —
// including relics and potions once those land (§3.0.1), so the combat
// environment stays usable standalone rather than being a fragment that only
// works inside a run.
//
// No `ascension` and no `act` field: v2.0.0 is Act 1 at Ascension 0, and a
// constant occupies no state (§3.0).
struct RunState {
  // One seed per run. Every random system draws from its own stream derived
  // from this (§3.5) — never from a single shared generator.
  uint64_t run_seed = 0;

  // 0 is Neow, before the map. Floor N is map row N-1, so floor 15 is the top
  // row and floor 16 would be the boss.
  int floor = 0;

  // Where on the current row the player is standing. Meaningless at floor 0.
  int column = 0;

  // The column stood on at each floor walked: path[f - 1] is floor f's. The
  // map's visited block (v2-spec §5.3 block 14) is this path.
  std::vector<int> path;

  // The map's last floor. Leaving its room enters the boss fight on the floor
  // above it (bosses.md §3, Rob B2), and the run is won when the boss dies
  // (B3).
  int final_floor = kMapHeight;

  // The act's boss, drawn at start() and visible from floor 1 (v2-spec §5.10
  // rule 3, observation block 16).
  BossId boss = BossId::SlimeBoss;

  // The act's map, generated at run start and fixed thereafter.
  Map map;

  int hp = IRONCLAD_MAX_HP;
  int max_hp = IRONCLAD_MAX_HP;
  int gold = kIroncladStartingGold;

  // The truth about what the player owns. Combat gets a copy.
  std::vector<Card> master_deck;

  // Monotonic source of card identity. Reproducible from the run seed because
  // it depends only on the order cards are acquired, which is itself seeded —
  // deliberately not a hash or a global (§3.2).
  int next_card_uid = 0;

  // The pity counter behind card-reward rarity (§4.2). Starts at +5 and is
  // ADDED to the roll, so a LOWER value makes rares more likely; commons walk
  // it down to a floor of -40 and a rare resets it.
  //
  // The wiki describes the same system with the opposite sign (an offset from
  // -5 rising to +40, applied to the rare chance). Both are the same mechanic:
  // offset_wiki == -card_rarity_factor. Do not "fix" one into the other — see
  // §15's standing traps.
  int card_rarity_factor = 5;

  // The card reward on screen. Empty except in Phase::Reward, and in
  // Phase::Shop while Orrery's rewards are up (relic-effects.md §6.31).
  std::vector<Card> card_reward;

  // Card rewards rolled with the one on screen and shown after it, in roll
  // order: Prayer Wheel's second, Orrery's other four. StS rolls every reward
  // on a screen when it opens and shows them all at once, so a human sees these
  // too; the agent resolves them front first (Rob, §6.31 O3), and the run
  // observation must show them (task #9).
  std::vector<std::vector<Card>> queued_card_rewards;

  // Which kind of fight is in progress, so the reward it pays out can be rolled
  // correctly. Set by begin_combat from the encounter pool.
  RewardSource combat_source = RewardSource::Monster;

  // The `?` room pity counters (§4.1). Each rises when its outcome does NOT
  // happen and resets when it does; Event is the fallback taken when none hit,
  // which is why it has no counter and is the common result.
  float monster_chance = 0.10f;
  float shop_chance = 0.03f;
  float treasure_chance = 0.02f;

  // A `?` cannot become a shop if the previous room was one — and this is set
  // whether that shop was a Shop room or a `?` that resolved into one.
  bool last_room_was_shop = false;

  // --- events (docs/design/events.md) ---

  // The `?` roll's stream, ONE for the run (RngStream::Event, index 0), and
  // never re-derived per floor. resolve_unknown_room draws from it; the event
  // pick draws from a copy and leaves it where it was, so the next `?` roll
  // reads the number the shrine check just read (§2.3). Seeded by start().
  std::mt19937 event_rng;

  // The three lists an event is drawn from, built at the start of the act. An
  // event leaves its list when it is picked (§2.1).
  std::vector<EventId> event_list;
  std::vector<EventId> shrine_list;
  std::vector<EventId> one_time_list;

  EventState event;

  // --- Neow (docs/design/neow.md) ---

  // The four blessings on offer, rolled by start() in slot order. Emptied when
  // one is chosen, so it is empty everywhere but the Neow screen itself.
  std::vector<NeowBlessing> neow_blessings;

  // NeowEvent.rng (RngStream::Neow): the blessings, Neow's card rewards, its
  // rare card and its transforms. Kept, because a transform draws when its
  // deck choice resolves, after the blessing was chosen.
  std::mt19937 neow_rng;

  // --- the treasure room (docs/design/treasure-room.md) ---

  // A chest waiting for the player to open it or leave it closed. Set on
  // entering a treasure room only while Cursed Key is held (Rob, C1): without
  // it, leaving a chest closed never pays, so the room opens the chest and
  // exits as it always did. Holds the size because the size is all a player
  // sees of a closed chest (each size has its own sprite); the tier and the
  // gold stay hidden until it opens. Empty everywhere else.
  std::optional<ChestSize> closed_chest;

  // What an event put on its room's reward list before starting a fight
  // (events.md §4.6): one gold reward, merged as addGoldToRewards merges, and
  // relics. end_combat pays them with the fight's own rewards, and clears them.
  int event_fight_gold = 0;
  std::vector<RelicId> event_fight_relics;

  // The current floor's generator for an event's own rolls (StS's miscRng,
  // re-seeded per floor; §2.4). Continued across a floor's draws, as Scrap
  // Ooze rolls once per attempt. Read it through event_rng_for_floor().
  std::mt19937 floor_event_rng;
  int floor_event_rng_floor = -1;

  // What the `?` on the current floor turned into. Equals the map's room type
  // for every other room. The map itself never records this: a `?` stays `?`
  // (§5.4), and this is what the phase is derived from.
  RoomType current_room = RoomType::None;

  // Owned, not inherited (§3). Populated by begin_combat.
  CombatState combat;
  bool in_combat = false;

  // A fight has happened in the room the player is in, as a relic icon shows
  // it: Anchor, Fossilized Helix and Centennial Puzzle stay grey from their
  // fight until the next room (justEnteredRoom). begin_combat and
  // begin_event_combat set it; enter_room clears it.
  bool fought_in_this_room = false;

  Phase phase = Phase::Neow;

  // Run-level result, reusing combat's Outcome rather than defining a parallel
  // enum. InProgress until the player dies; Won needs a boss to kill, which is
  // Phase 7 work (§1, roadmap).
  Outcome outcome = Outcome::InProgress;

  bool is_terminal() const { return outcome != Outcome::InProgress; }

  // Owned ACROSS fights; projected into CombatState for the duration of one
  // (§3.0.1). Relic order is acquisition order, which is a stated parity defect
  // rather than a limitation (§5.8) — the real game's ordering affects trigger
  // resolution.
  std::vector<HeldRelic> relics;
  std::vector<PotionId> potions;

  // The relics still to be drawn this run, one pool per tier, indexed by
  // RelicTier (relic-effects.md §6.32). Common, uncommon, rare, shop and boss
  // are filled and shuffled by start(); starter and special stay empty. A draw
  // pops, so a relic offered and not taken is gone for the run, as in StS.
  // Not observed: a human cannot see the pools.
  std::array<std::vector<RelicId>, kNumRelicTiers> relic_pools;

  // Potion Belt raises this by 2; Sozu takes potions away entirely.
  int potion_slots = kBasePotionSlots;

  // Potion drop chance drifts by ±10 around a 40% base (§4.2). Note it goes
  // DOWN after a drop — it is not a one-way pity counter, and modelling it as
  // one would make potions far too common.
  int potion_chance_bonus = 0;

  // The current floor's potion generator (potion-effects.md §5.6). Every
  // potion draw on a floor continues it — combat's Entropic Brew, the drop,
  // Cauldron, an Entropic Brew drunk out of combat — so no two of them replay
  // the same numbers, as two freshly derived generators would. Combat borrows
  // it through CombatSetup and end_combat takes it back. Shop stock keeps its
  // own stream. Read it through potion_rng_for_floor().
  std::mt19937 floor_potion_rng;
  int floor_potion_rng_floor = -1;

  // The current floor's card generator, StS's cardRng, on the same pattern:
  // every card-stream draw on a floor continues it — the card rewards
  // (Prayer Wheel's second, Orrery's five, Cauldron's hidden roll, Dream
  // Catcher's), Cursed Key's curse, Match and Keep's board. Freshly derived
  // generators replayed the same numbers, so Prayer Wheel's second screen
  // mostly repeated the first (task #66). Read it through card_rng_for_floor().
  std::mt19937 floor_card_rng;
  int floor_card_rng_floor = -1;

  // The current floor's shop generator, on the same pattern: generate_shop
  // stocks the shelves from it, and The Courier's restocks continue it
  // (relic-effects.md §6.33, Rob C3). Read it through shop_rng_for_floor().
  std::mt19937 floor_shop_rng;
  int floor_shop_rng_floor = -1;

  // Potion rewards waiting to be claimed (potion-effects.md §6.3, Rob W1).
  // Empty unless more potions were offered than the belt had room for: when
  // they all fit they are taken at once. Leaving the room, or closing
  // Cauldron's screen, loses what is left.
  std::vector<PotionId> pending_potion_rewards;

  // Puts a card into the master deck, giving it a fresh identity. This is the
  // ONLY place a run-scoped uid is minted.
  void add_card(Card card);

  // add_card's two halves, which StS runs at different moments: Omamori in the
  // obtain effect's constructor, everything else when the effect finishes
  // (events.md §4.2). add_card runs both at once; obtain_curse_then_relic puts
  // a relic between them. omamori_negates takes a charge when it negates.
  bool omamori_negates(const Card& card);
  void add_card_past_omamori(Card card);

  // Frozen, Molten and Toxic Egg: upgrade `card` if a held Egg covers its type
  // and it is upgradable and not already upgraded. No RNG.
  //
  // Called wherever StS calls onObtainCard OR onPreviewObtainCard — add_card,
  // and the reward and shop generators — plus on picking up an Egg, over what
  // is currently on offer. The preview sites are what make the observation
  // right: a human sees "Bash+" on the reward screen, not "Bash".
  void apply_egg_upgrades(Card& card) const;

  // Starts a run: seeds the RNG and deals the Ironclad the starter deck, each
  // card with its own uid.
  static RunState start(uint64_t run_seed);

  // Projects run state into a fight on the current floor (§3.2 "Entering a
  // fight"). Draws from stream Combat indexed by floor, so this fight replays
  // identically regardless of what happened on any other floor.
  void begin_combat(EncounterPool pool);

  // The fight an event starts (events.md §4.6), in the event's room: the
  // encounter it chose, and eliteTrigger for Dead Adventurer. Its rewards are
  // the ones the event put on the room first (event_fight_gold and
  // event_fight_relics), paid by end_combat as RewardSource::Event.
  void begin_event_combat(EventEncounter encounter, bool elite_trigger);

  // The boss floor (bosses.md §3): the floor above the map's last, entered on
  // leaving that floor's room. Fires the room-entry relics (Maw Bank pays in
  // every room), then the boss fight, which is RewardSource::Boss.
  void enter_boss_room();

  // The run's half of every fight's setup: seeds, deck, HP, relics, potions
  // and gold. begin_combat and begin_event_combat add what the fight is.
  CombatSetup combat_setup();

  // Writes the fight's results back (§3.2 "On fight end"). HP and Max HP carry;
  // the piles are discarded because the master deck is the truth.
  //
  // Sets outcome to Lost if the player died, otherwise moves to Reward.
  void end_combat();

  // Columns the player may move to from where they stand. From floor 0 this is
  // every room on the map's first row; otherwise it is the current node's
  // out-edges, plus every room on the next row while Wing Boots has a charge.
  // Empty once there is nowhere left to go.
  std::vector<int> available_paths() const;

  // The columns reachable along the map's edges alone — available_paths
  // without Wing Boots. choose_path compares against it to decide whether a
  // move spent a charge.
  std::vector<int> edge_paths() const;

  // Moves to `column` on the next floor and enters whatever is there. A `?` is
  // resolved here, on entry (§4.1) — which is the only moment its contents are
  // decided.
  //
  // Ignores a column that is not in available_paths(), and any move outside
  // Phase::Map: a run cannot walk past Neow (neow.md §5). The action mask is
  // what should have prevented either.
  bool choose_path(int column);

  // Directly starts a fight on the current floor. Used by choose_path, and by
  // tests that want a fight without walking a map.
  void advance_to_next_floor(EncounterPool pool);

  // Rolls one card's rarity and advances the pity counter (§4.2).
  CardRarity roll_card_rarity(std::mt19937& rng, RewardSource source);

  // One card reward: kCardRewardSize distinct cards (Question Card and Busted
  // Crown adjust the count), drawn from the floor's card stream and previewed
  // by the Eggs. Advances the stream and the pity counter; puts nothing on the
  // screen.
  std::vector<Card> roll_card_reward(RewardSource source);

  // Rolls one reward onto the screen, replacing what was there. Called on
  // entering Phase::Reward.
  void generate_card_reward(RewardSource source);

  // Puts a rolled reward on the screen if none is up, else at the back of
  // queued_card_rewards. An empty reward is dropped, as addCardToRewards drops
  // one with no cards.
  void queue_card_reward(std::vector<Card> reward);

  // Takes the card at `index` from the reward into the master deck, then
  // resolves the reward as a skip does. Out-of-range is ignored rather than
  // fatal — the action mask is what should have prevented it.
  bool take_card_reward(int index);

  // Resolves the reward on screen without taking anything. The next queued
  // reward comes up; after the last, a combat's or rest site's reward leaves
  // the room, and Orrery's leaves the player in the shop.
  bool skip_card_reward();

  // Singing Bowl: +2 Max HP (and +2 HP) in place of the card, then closes the
  // screen as a skip does. Refused without the relic, without an open card
  // reward, or while a deck choice is pending. The v2 action space reserves a
  // block for it (v2-spec §6, "take Max HP instead").
  bool take_max_hp_instead();

  // Pays out a fight's gold (§4.2): 10–20 normal, 25–35 elite, 100±5 boss.
  void award_combat_gold(RewardSource source);

  // Claims one gold reward of `amount`: Golden Idol's bonus on the whole
  // reward (RewardItem.applyGoldBonus), then gain_gold.
  void gain_gold_reward(int amount);

  // Add gold from any source, refusing it if Ectoplasm is held. Every gain goes
  // through here; award_combat_gold applies Golden Idol first and then calls it.
  void gain_gold(int amount);

  // Pay `amount` gold. The mirror of gain_gold, and the single spend path for
  // the same reason: Maw Bank stops working the first time you spend gold
  // (decompiled MawBank.onSpendGold), so a spend site that decremented `gold`
  // itself would leave the relic paying out forever.
  //
  // NOT gain_gold with a negative — Ectoplasm refuses gains and must not refuse
  // payments.
  //
  // The caller still checks it can afford the price. This debits and notifies;
  // it does not authorise.
  //
  // The SHOP's spend path. StS's loseGold tells relics (onSpendGold) only in a
  // ShopRoom, so gold an event takes goes through lose_gold instead.
  void spend_gold(int amount);

  // Gold taken outside a shop: World of Goop, The Cleric, We Meet Again, The
  // Woman in Blue. loseGold notifies onSpendGold only in a ShopRoom, so Maw
  // Bank keeps paying (wiki.gg Maw Bank: "will not break when spending Gold at
  // an Event"; events.md §4.3). Both stop at 0, as loseGold does (Rob B3).
  void lose_gold(int amount);

  // --- relics and potions ---

  bool has_relic(RelicId id) const;

  // The held relic's mutable record, or nullptr when it is not held. For the
  // run-layer relics that carry state: Maw Bank latches itself off the first
  // time gold is spent, and that latch lives in HeldRelic::counter.
  //
  // has_relic answers "is it held", which is all most callers need. Reaching
  // for `relics` directly to find the counter is the same shape as the bug in
  // §6.7 — the accessor exists so the search is written once.
  HeldRelic* held_relic(RelicId id);

  // Takes a relic. Duplicates are ignored: you cannot hold two of the same.
  // False when nothing was gained — the relic is already held. Callers that
  // charge for it MUST check, or the payment buys nothing.
  //
  // Also fires the relic's PICKUP effect, if it has one (Strawberry's Max HP,
  // War Paint's upgrades). Those run here rather than at a trigger site because
  // there is no fight to queue them into.
  //
  // And takes the relic out of its pool, if it is still there (Rob, §6.32 P2).
  // In a run that removes nothing, since every tier relic held was popped to
  // get it; it keeps a hand-built state from drawing a relic it holds.
  bool obtain_relic(RelicId id);

  // --- pending deck choices (§6.23; v2-spec §6.1) ---
  //
  // A choice over the master deck that a pickup forces before anything else can
  // happen: StS opens a grid select with no cancel. The Bottled relics open
  // one, and Empty Cage and Astrolabe one with several picks (§6.30); Dolly's
  // Mirror, Neow and the events will reuse it.
  //
  // A QUEUE, front first, because one room can open two: Matryoshka makes a
  // chest pay two relics, and Black Star makes an elite drop two. StS collects
  // relics one at a time, each opening its own screen; ours are collected
  // together, so the screens wait in acquisition order.
  //
  // While one is pending every other run action refuses. It overlays the
  // phase rather than replacing it — the reward, shop or chest is still there
  // underneath, as the grid select sits over it in StS.
  std::vector<PendingDeckChoice> pending_deck_choices;

  bool has_pending_deck_choice() const { return !pending_deck_choices.empty(); }

  // leave_room was called while a choice was open; resolve_deck_choice takes
  // the exit once the queue empties.
  bool leave_room_after_deck_choice = false;

  // The distinct CardIds the front choice may pick, ascending. Entity-indexed
  // (v2-spec §6.2): two copies of a CardId are interchangeable, so one entry
  // stands for all of them. Empty when nothing is pending.
  std::vector<CardId> deck_choice_candidates() const;

  // Answer the front choice with `id`, applying it to the first eligible copy.
  // False, and nothing changes, if nothing is pending or `id` is not a
  // candidate. A treasure room that was waiting on the choice leaves once the
  // last one is answered. A Remove or Transform choice stages one pick per
  // call, preferring an unbottled copy when there is one (Rob, §6.30 P2), and
  // applies them all with the last.
  bool resolve_deck_choice(CardId id);

  // Cancels the front choice when it is a service grid (run-env.md R2),
  // leaving the player in the shop or at the campfire with nothing spent.
  // False, and nothing changes, for a forced grid or none.
  bool cancel_deck_choice();

  // The shop's card-removal service (run-env.md R3): opens the removal grid
  // over getGroupWithoutBottledCards(getPurgeableCards()). Refused unless in
  // an uncovered shop, the removal is unused and affordable, and some card can
  // go. The gold is paid when a card is chosen, not here.
  bool open_card_removal();
  // open_card_removal's test, without opening anything: what the run's action
  // mask asks (run-env.md §2.2).
  bool can_open_card_removal() const;

  // The campfire's Smith and Toke, as grids (run-env.md R2). Each is refused
  // when rest_options() does not offer it.
  bool open_smith();
  bool open_toke();

  // Leaves a campfire that offers nothing usable. StS's CampfireUI marks the
  // room complete when every option is unusable, so the player walks on:
  // Coffee Dripper with nothing left to upgrade, say. Refused while any
  // option is on offer.
  bool leave_campfire();

  // getPurgeableCards: indices into master_deck of every card but
  // Necronomicurse, Curse of the Bell and Ascender's Bane. Bottled cards
  // included — unlike the shop's and Toke's removal.
  std::vector<int> purgeable_card_indices() const;

  // Removes or transforms the cards with these uids, in this order — the end
  // of a Remove or Transform choice, or the whole effect when there were too
  // few purgeable cards to choose from. Transforms upgrade (Astrolabe).
  void apply_deck_change(DeckChoicePurpose purpose, RelicId relic,
                         const std::vector<int>& uids);

  // StS's relic canSpawn, for the relics whose gate depends on the run rather
  // than the floor. draw_relic consumes a relic this refuses and draws again.
  bool relic_can_spawn(RelicId id) const;

  // How many of Girya, Peace Pipe and Shovel are held — the campfire relics,
  // which stop spawning at kMaxCampfireRelics.
  int campfire_relics_held() const;

  // Raise Max HP by `amount` and heal by the same — gaining Max HP heals in
  // StS, which is a general rule rather than a per-relic quirk.
  void gain_max_hp(int amount);

  // Lower Max HP by `amount`. NOT gain_max_hp with a negative: gaining Max HP
  // heals, losing it does not hurt. StS's decreaseMaxHealth lowers the maximum,
  // floors it at 1, and clamps current HP only when it now exceeds that
  // maximum — so a player at 20/80 who loses 3 Max HP is at 20/77, not 17/77.
  void lose_max_hp(int amount);

  // Take the card at `index` out of the master deck, applying the two rules
  // every removal owes: Curse of the Bell refuses to leave at all, and Parasite
  // charges 3 Max HP on the way out. Returns whether the card actually left, so
  // a caller can decline to charge for a removal that did not happen.
  //
  // Every removal path goes through here — the shop's purchase and Peace Pipe's
  // Toke — because the rules held in NEITHER while each erased the deck itself.
  //
  // `allow_bottled` is for getPurgeableCards' users (Empty Cage, Astrolabe),
  // which may take a bottled card; the shop and Toke list
  // getGroupWithoutBottledCards and may not.
  bool remove_card_from_deck(int index, bool allow_bottled = false);

  // Upgrade up to `count` random upgradable cards of `type` in the master deck,
  // drawn without replacement. Returns how many were actually upgraded, which
  // can be fewer than asked when the deck has run out of eligible cards.
  // `source` indexes the RNG stream, so each relic's draw is its own.
  //
  // `type` of nullopt means ANY type. War Paint and Whetstone filter to Skills
  // and Attacks; Tiny House upgrades one card of any kind (decompiled
  // TinyHouse.onEquip shuffles every canUpgrade card together). One path rather
  // than two, so the without-replacement discipline is stated once.
  int upgrade_random_cards(std::optional<CardType> type, int count,
                           RelicId source);
  // The same, drawing from `rng`: an event's upgrades use the floor's event
  // stream rather than a relic's (Shining Light).
  int upgrade_random_cards(std::optional<CardType> type, int count,
                           std::mt19937& rng);

  // Takes a potion if a slot is free. Returns false when the belt is full,
  // which is a real decision point in the game rather than an error.
  bool obtain_potion(PotionId id);

  // Discards the potion at `index`. Refused while potions_locked().
  bool discard_potion(int index);

  // We Meet Again's lock: AbstractPotion.canUse and canDiscard refuse while
  // the room's event is We Meet Again, which lasts from entry until the next
  // room, the map after the event included (events.md §5, Rob B1). It keeps
  // the potion the event asked for in its slot.
  bool potions_locked() const;

  // Rolls a post-combat potion drop and its drift (§4.2). Takes how many
  // rewards are already on the screen, because four suppresses the drop —
  // potions are coupled to the other rewards, not independent of them.
  //
  // `grant` false rolls without taking the potion: a Smoke Bomb escape still
  // rolls, and moves the drift, but the screen shows nothing
  // (potion-effects.md §5.5). `no_chance` makes the base chance 0, for a
  // normal fight whose enemies all escaped; White Beast Statue still sets 100
  // over it (thievery.md §1).
  void roll_potion_drop(int rewards_already_on_screen, bool grant = true,
                        bool no_chance = false);

  // The floor's potion generator, made from (seed, Potion, floor) on the
  // floor's first potion draw and continued after that.
  std::mt19937& potion_rng_for_floor();

  // The floor's card generator, made from (seed, CardReward, floor) on the
  // floor's first card draw and continued after that.
  std::mt19937& card_rng_for_floor();

  // The floor's shop generator, made from (seed, Shop, floor) when the shop
  // is stocked and continued by every restock after that.
  std::mt19937& shop_rng_for_floor();

  // A potion's getPotency with Sacred Bark's doubling, for run-layer use.
  int potion_potency(PotionId id) const;

  // Puts potions on the reward screen (§6.3). All taken at once if they all
  // fit; otherwise all left in pending_potion_rewards for the player to
  // choose from. With Sozu a claim obtains nothing, so they are lost.
  void offer_potion_rewards(const std::vector<PotionId>& offered);

  // Claims pending_potion_rewards[index] into a free slot. Refused when the
  // belt is full: discard_potion makes room.
  bool take_potion_reward(int index);

  // Proceed on a potion reward screen: whatever was not claimed is lost.
  bool close_potion_rewards();

  // Drinks potions[index] out of combat (potion-effects.md §6.1). Only Blood
  // Potion, Fruit Juice and Entropic Brew can be; refused for any other, in
  // Phase::Combat (combat has its own action), while a deck choice is open,
  // and while potions_locked(). Toy Ornithopter heals 5.
  bool drink_potion(int index);

  // Heals the player outside combat, capped at max HP. Magic Flower does not
  // apply out of combat.
  void heal(int amount);

  // Pops a relic of `tier` from relic_pools (relic-effects.md §6.32):
  // returnRandomRelicKey from the front, returnEndRandomRelicKey from the back.
  // Draws no random numbers; the pools were shuffled at the start of the run.
  //
  // - An empty tier falls through: common to uncommon, uncommon to rare, shop
  //   to uncommon, always to the FRONT of the next pool, from either end.
  // - A relic that cannot spawn (relic_can_spawn) is consumed, and the draw
  //   retries from the back of the original tier.
  // - Empty where StS would give Circlet (rare exhausted) or Red Circlet (boss
  //   exhausted). Neither is in the vocabulary (relic.h; Rob, §6.32 P3).
  std::optional<RelicId> draw_relic(RelicTier tier,
                                    PoolEnd end = PoolEnd::Front);

  // returnRandomScreenlessRelic: draws again while the relic is one that opens
  // a screen on pickup (Bottled Flame, Lightning, Tornado, Whetstone). Each
  // relic passed over is consumed. Calling Bell's three relics and the event
  // relics (events.md §4.4).
  std::optional<RelicId> draw_screenless_relic(RelicTier tier);

  // returnRandomNonCampfireRelic: draws again past Girya, Peace Pipe and
  // Shovel, consuming each. Black Star's second elite relic.
  std::optional<RelicId> draw_noncampfire_relic(RelicTier tier);

  // Opens a treasure chest: rolls its size, then gold and the relic tier from
  // a SINGLE shared roll (§4).
  void open_chest();

  // The size of this floor's chest: the first draw of the floor's Relic stream,
  // which is the draw open_chest makes, so a chest shown closed opens as that
  // size. Draws from a fresh copy of the stream and advances nothing.
  ChestSize floor_chest_size() const;

  // The closed chest's two answers (treasure-room.md §4.3). The OpenChest
  // action opens it, then leaves the room; Decline leaves it closed and draws
  // nothing (no curse, no relic off the pools, no relic charge spent). Each
  // returns false and changes nothing unless a chest is closed (which implies
  // Phase::Treasure), or while a deck choice is open.
  bool open_treasure_chest();
  bool leave_chest_closed();

  // --- shops (§4.3) ---

  // What the current shop is selling. Empty outside Phase::Shop.
  //
  // Slots 0-4 are the class cards; 5 and 6 are the colorless uncommon and rare
  // (§4.3). One vector rather than two because a purchase is "buy shop card i"
  // either way, and the action space indexes the shelf, not the category.
  std::vector<ShopItem> shop_cards;
  std::vector<ShopRelic> shop_relics;
  std::vector<ShopPotion> shop_potions;

  // Price of removing a card here, or -1 once removal has been used.
  int shop_remove_price = 0;

  // How many times removal has been bought THIS RUN. Removal gets permanently
  // dearer, so this is run state rather than shop state.
  int shop_remove_count = 0;

  // Stocks the shop on arrival.
  void generate_shop();

  // The three relic shelves, on the shop's generator (generate_shop's, which
  // rolls the cards first). Per shelf: the tier (shop_relic_tier, or Shop for
  // the third), a draw from the back of that pool, then the price jitter.
  // Its own function so a test can replay those rolls on a copy of the
  // generator.
  void stock_shop_relics(std::mt19937& rng);

  // The shop's card rarity roll (ShopRoom's getCardRarity): 9 rare, then 37
  // uncommon, with card_rarity_factor added to the roll, which it does not
  // move.
  CardRarity roll_shop_card_rarity(std::mt19937& rng) const;

  // A relic's or potion's shelf price: round(base x jitter in [0.95, 1.05]),
  // then the discounts (§6.33, P-a). The opening shelf and a restock price
  // the same way (initRelics, initPotions and getNewPrice).
  int shop_relic_or_potion_price(int base, std::mt19937& rng) const;

  // Buys `shop_cards[index]` if it is affordable and unsold. With The Courier
  // held the slot restocks rather than selling out.
  bool buy_card(int index);

  // With The Courier held the slot restocks. Membership Card bought here
  // halves every price on the shelf and sets removal (§6.33, P-e).
  bool buy_relic(int index);

  // Refuses when the belt is full, rather than taking the gold for nothing.
  // With The Courier held the slot restocks.
  bool buy_potion(int index);

  // The Courier's restocks (relic-effects.md §6.33), on shop_rng_for_floor.
  // Each replaces the slot's item and price and leaves it unsold and not on
  // sale. A class card is the bought card's type at the shop's rarity odds,
  // with no check against the rest of the shelf; a colorless card is rare 30%
  // of the time; a relic is drawn from the back of a common, uncommon or rare
  // pool at 48/34/18, even when a Shop relic was bought.
  void restock_card(int index);
  void restock_relic(int index);
  void restock_potion(int index);

  // Pays for a removal and takes `master_deck[deck_index]` out of the deck.
  bool buy_card_removal(int deck_index);

  // Leaves the shop.
  bool leave_shop();

  // True while a reward screen is open over the shop — Cauldron's potions
  // until close_potion_rewards(), Orrery's card rewards until the last is
  // resolved — which closes the shelves and the exit.
  bool shop_is_covered() const;

  // `price` with the discount relics held applied: shop_discount_for.
  int shop_discount(int price) const;
  // What card removal costs at this point in the RUN, relic-aware:
  // removal_price_for. Does not know about the per-visit "already used"
  // sentinel that shop_remove_price carries — generate_shop stores this into
  // that field. Smiling Mask pins it at 50 and overrides the discounts; see
  // the implementation for a live disagreement with sts_lightspeed on exactly
  // that point.
  int removal_price() const;

  // --- campfire (§8) ---

  // Which campfire options are currently legal: the buttons shown, less those
  // rest_unusable greys out. Smith drops out when nothing in the deck can be
  // upgraded.
  std::vector<RestOption> rest_options() const;

  // The campfire's buttons, in CampfireUI.initializeButtons' order: Rest and
  // Smith always, then Lift, Toke and Dig while Girya, Peace Pipe and Shovel
  // are held. Shown, whether or not they can be used.
  std::vector<RestOption> campfire_buttons() const;

  // Why `option` cannot be used now, or RestUnusable::None when it can. The
  // one place the campfire's rules live; rest_options and the TUI's view both
  // read it.
  RestUnusable rest_unusable(RestOption option) const;

  // Heals rest_heal_amount (plus Regal Pillow's 15) up to Max HP, and leaves
  // the campfire.
  bool rest_heal();

  // Upgrades `master_deck[index]` and leaves the campfire. A campfire smith is
  // permanent — it mutates the master deck DIRECTLY rather than going through
  // a fight's write-back, which is why a mid-combat Armaments upgrade and this
  // do not need telling apart at the handoff (§3.2).
  bool rest_smith(int index);

  // Girya: +1 permanent Strength, up to kGiryaMaxUses times. The relic's own
  // counter holds how many Lifts have been spent, and combat start reads it —
  // there is no separate permanent-Strength field to keep in sync.
  bool rest_lift();
  int girya_uses() const;

  // Peace Pipe: remove `index` from the master deck.
  bool rest_toke(int index);

  // Shovel: dig up a relic, on the standard tier roll (not the chest's).
  bool rest_dig();

  // Which master-deck indices Smith may target.
  std::vector<int> smithable_cards() const;

  // Rolls what a `?` becomes, and advances the pity counters (§4.1). Public
  // because the distribution is worth testing directly — it is the piece most
  // likely to be implemented with the sign inverted.
  RoomType resolve_unknown_room();

  // Enters `room` on the current floor, setting the phase and doing whatever
  // the room does on arrival. `unknown_node` is true when the map put a `?`
  // here, whatever it resolved into.
  void enter_room(RoomType room, bool unknown_node = false);

  // Fire the relics that respond to walking into a room, in ACQUISITION order —
  // the order `relics` is stored in, matching fire_relic_hooks. Called by
  // enter_room BEFORE the room resolves, because a Treasure room opens its
  // chest and leaves inside that same call.
  //
  // Maw Bank (any room), Meal Ticket (shops), Eternal Feather and Ancient Tea
  // Set (rest sites), and Ssserpent Head (every `?` node, `unknown_node`).
  void fire_room_entry_relics(RoomType room, bool unknown_node = false);

  // --- events (docs/design/events.md) ---

  // The candidates getEvent and getShrine would choose among now: the lists
  // filtered by each event's gate (§2.2). Exposed so the gates are tested as
  // pure functions instead of through draws.
  std::vector<EventId> event_candidates() const;
  std::vector<EventId> shrine_candidates() const;

  // generateEvent (§2.2): the shrine check, then a pick, both drawn from a COPY
  // of event_rng, which therefore does not move. Removes the picked event from
  // its list. Empty only if every list is exhausted.
  std::optional<EventId> generate_event();

  // Enters `id`: Phase::Event, and the numbers its options state, computed or
  // rolled as StS's constructor does. An event with no decision to make ends at
  // once. Called by enter_room after generate_event, and by tests that want one
  // event without walking a map to it.
  void begin_event(EventId id);

  // The options the live event offers now, unavailable ones masked out. Empty
  // outside an event.
  std::vector<EventOption> event_options() const;

  // Takes `option`. False, and nothing changes, when it is not on offer, a deck
  // choice is pending, or the run is over.
  bool choose_event_option(EventOption option);

  // The event's last screen has advanced: back to the map (leave_room), or to
  // the reward screen if potions wait on it (Lab, The Woman in Blue), which
  // is Phase::Reward with no card reward (events.md §4.7, Rob B2).
  void finish_event();

  // Lab's and The Woman in Blue's potions: getRandomPotion, a uniform draw on
  // the floor's potion stream, `count` times, then offer_potion_rewards.
  void offer_event_potions(int count);

  // Opens a one-card deck choice for the live event (§3.3), only if a card is
  // eligible: StS's events guard their grid on the list being non-empty. True
  // when it opened.
  bool queue_event_deck_choice(DeckChoicePurpose purpose);

  // The end of an event's deck choice: the picked cards removed, transformed
  // (on the floor's event stream, not upgraded), upgraded, offered to Bonfire
  // Spirits, or stored by Note For Yourself.
  void apply_event_deck_change(DeckChoicePurpose purpose,
                               const std::vector<int>& uids);

  // --- Neow (docs/design/neow.md) ---

  // NeowReward.activate for the blessing offering `bonus`: its drawback, then
  // the bonus, then the curse if that was the drawback. Neow ends at once, or
  // when the last screen the blessing opened closes. Refused outside
  // Phase::Neow, for a bonus not on offer, and once one has been chosen.
  bool choose_neow_blessing(NeowBonus bonus);

  // NeowReward.getRewardCards: three distinct class cards. Each rarity is
  // uncommon at 33% (randomBoolean(0.33f)), else common, and every one is
  // rare when `rare_only` (the roll is still drawn). Neow's generator for all
  // of it; the rarity counter is not read or moved, and nothing previews the
  // cards (StS calls no onPreviewObtainCard here).
  std::vector<Card> roll_neow_card_reward(bool rare_only);

  // getColorlessRewardCards: three distinct colorless cards, uncommon (a
  // common roll is promoted) or, when `rare_only`, rare. The rarity roll on
  // Neow's generator, the card on the floor's card stream (cardRng).
  std::vector<Card> roll_neow_colorless_reward(bool rare_only);

  // Opens Neow's grid select of `picks` cards: getPurgeableCards for Remove
  // and Transform, getUpgradableCards for Upgrade, fixed as the deck stands
  // now (PendingDeckChoice::eligible_uids). False, and nothing queued, when no
  // card is eligible.
  bool queue_neow_deck_choice(DeckChoicePurpose purpose, int picks);

  // The end of Neow's deck choice: the picked cards removed, upgraded, or
  // transformed without an upgrade on Neow's generator
  // (transformCard(c, false, NeowEvent.rng)).
  void apply_neow_deck_change(DeckChoicePurpose purpose,
                              const std::vector<int>& uids);

  // loseRelic: takes `id` off the run, and false if it was not held. Neow's
  // boss blessing is the only caller in Act 1, on the starter relic, which has
  // no onUnequip.
  bool lose_relic(RelicId id);

  // Wheel of Change's six results (`miscRng.random(0, 5)`), applied. Public so
  // each result is tested without depending on which one a draw lands.
  void apply_wheel_result(int result);

  // Dead Adventurer's Search with `roll` (`miscRng.random(0, 99)`): below the
  // chance, the elite's fight with every reward not yet found on its screen;
  // otherwise the next reward, and the event ends after the third. Public so
  // both outcomes and the boundary are tested without depending on the draw.
  void search_dead_adventurer(int roll);

  // Match and Keep's twelve cards, unshuffled (initializeCards at Ascension
  // 0): a rare, an uncommon and a common class card, an uncommon colorless
  // card, a curse, and Bash, each twice. Drawn on the floor's card stream.
  std::vector<CardId> match_and_keep_board();

  // Plays Match and Keep on `board`: shuffled on the floor's event stream, as
  // the constructor shuffles it, then play_match_and_keep on the AutoResolve
  // stream, each kept card obtained through add_card (ShowCardAndObtainEffect:
  // Omamori, then onObtainCard). Public so the obtain is tested on a board the
  // test builds.
  void resolve_match_and_keep(std::vector<CardId> board);

  // The floor's generator for an event's own rolls, made from (seed,
  // EventMisc, floor) on the floor's first draw and continued after that.
  std::mt19937& event_rng_for_floor();

  // A hit outside combat, through AbstractPlayer.damage's out-of-combat path
  // (events.md §4.1): The Boot, Torii and Tungsten Rod by the hit's kind, then
  // the death intercept — Fairy in a Bottle, else Lizard Tail, else the run is
  // lost. Combat-only reactions do not fire.
  void take_event_damage(int amount, EventDamage kind);

  // player.isCursed(): a curse in the deck other than the three nothing can
  // remove (The Divine Fountain's gate).
  bool is_cursed() const;

  // A curse and a relic from one option, in StS's order (§4.2): Omamori is
  // checked against the curse first, then the relic is obtained, then the
  // curse joins the deck — so a Darkstone Periapt or Ceramic Fish just obtained
  // hears of it, and an Omamori just obtained cannot block it.
  void obtain_curse_then_relic(CardId curse, RelicId relic);

  // Finishes with the current room: back to the map, or the run is won if this
  // was the last floor. Every room's exit goes through here so the win check
  // lives in exactly one place.
  void leave_room();
};

// Whether `id` may be drawn for `run` (events.md §2.2): Dead Adventurer and
// Mushrooms after floor 6, The Cleric with 35 gold, The Woman in Blue with 50,
// The Divine Fountain with a removable curse. Read when the candidate lists are
// built; public so a test fixture refuses an event the game would not offer.
bool event_gate_passes(EventId id, const RunState& run);

// Which Bottle a relic fills: Bottled Flame, Lightning and Tornado; None for
// every other relic.
Bottle bottle_of(RelicId id);

}  // namespace minispire

#endif  // MINISPIRE_RUN_STATE_H
