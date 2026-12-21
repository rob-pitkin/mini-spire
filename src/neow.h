#pragma once

// Neow's blessings, the run's floor-0 choice (docs/design/neow.md).
//
// The pure half: what can be offered and how the four are rolled. Applying a
// blessing changes the run, so that is RunState::choose_neow_blessing.

#include <array>
#include <cstdint>
#include <random>
#include <vector>

namespace minispire {

// StS's NeowRewardType, the 19 a four-blessing screen can offer, grouped by the
// slot that offers them and in getRewardOptions' order within each. The order
// is the NeowBlessing action block's (v2-spec §6), so APPEND ONLY.
//
// The slots' lists are disjoint, so a bonus names the slot it came from: one
// action per bonus is unambiguous on any screen (neow.md N2).
enum class NeowBonus : uint8_t {
  // Slot 0.
  ThreeCards,         // THREE_CARDS: choose 1 of 3, common or uncommon
  OneRandomRareCard,  // ONE_RANDOM_RARE_CARD
  RemoveCard,         // REMOVE_CARD
  UpgradeCard,        // UPGRADE_CARD
  TransformCard,      // TRANSFORM_CARD
  RandomColorless,    // RANDOM_COLORLESS: choose 1 of 3 uncommon colorless
  // Slot 1.
  ThreePotions,       // THREE_SMALL_POTIONS
  RandomCommonRelic,  // RANDOM_COMMON_RELIC
  MaxHp,              // TEN_PERCENT_HP_BONUS: + neow_hp_bonus
  NeowsLament,        // THREE_ENEMY_KILL
  HundredGold,        // HUNDRED_GOLD
  // Slot 2, after its drawback.
  RareColorless,      // RANDOM_COLORLESS_2: choose 1 of 3 rare colorless
  RemoveTwo,          // REMOVE_TWO
  RareRelic,          // ONE_RARE_RELIC
  ThreeRareCards,     // THREE_RARE_CARDS: choose 1 of 3 rares
  TwoFiftyGold,       // TWO_FIFTY_GOLD
  TransformTwo,       // TRANSFORM_TWO_CARDS
  LargeMaxHp,         // TWENTY_PERCENT_HP_BONUS: + 2 x neow_hp_bonus
  // Slot 3.
  BossRelic,          // BOSS_RELIC: lose the starter relic, gain a boss relic
};
inline constexpr int kNumNeowBonuses = 19;
static_assert(static_cast<int>(NeowBonus::BossRelic) + 1 == kNumNeowBonuses);

// NeowRewardDrawback. Only slot 2 has one; getRewardDrawbackOptions' order.
enum class NeowDrawback : uint8_t {
  None,
  LoseMaxHp,    // TEN_PERCENT_HP_LOSS: - neow_hp_bonus Max HP
  LoseAllGold,  // NO_GOLD
  Curse,        // CURSE
  TakeDamage,   // PERCENT_DAMAGE: neow_damage(hp), as HP loss
};
inline constexpr int kNumNeowDrawbacks = 4;  // excluding None

struct NeowBlessing {
  NeowBonus bonus;
  NeowDrawback drawback = NeowDrawback::None;
};

inline constexpr int kNumNeowSlots = 4;

// The slot (0-3) that offers `bonus`.
int neow_slot(NeowBonus bonus);

// What slot `slot` picks from (getRewardOptions). Slot 2's list loses the
// bonus its drawback rules out: Curse drops RemoveTwo, LoseAllGold drops
// TwoFiftyGold, LoseMaxHp drops LargeMaxHp. `drawback` is ignored elsewhere.
std::vector<NeowBonus> neow_bonus_options(int slot,
                                          NeowDrawback drawback = NeowDrawback::None);

// NeowEvent.blessing: one uniform pick per slot, in slot order, with slot 2's
// drawback drawn before its bonus. Slot 3's list has one bonus and draws
// nothing (neow.md N4: our streams do not replay java.util.Random, so StS's
// random(0, 0) there has nothing to stay in step with).
std::array<NeowBlessing, kNumNeowSlots> roll_neow_blessings(std::mt19937& rng);

// NeowReward's hp_bonus, `(int)(maxHealth * 0.1f)` in single precision: 8 at
// the Ironclad's 80 (neow.md N1). The Max HP gain, the Max HP loss, and half
// the large gain.
int neow_hp_bonus(int max_hp);

// The damage drawback, `currentHealth / 10 * 3`: 24 at 80 HP.
int neow_damage(int hp);

// What a bonus's or a drawback's button says (run-tui.md §9.3, Q15), from
// neow_bonus_descriptions.inc and neow_drawback_descriptions.inc. "{}" marks
// where the button's number goes: NeowOptionView's bonus_amount or
// drawback_amount. The drawback None is "".
const char* neow_bonus_description(NeowBonus bonus);
const char* neow_drawback_description(NeowDrawback drawback);

}  // namespace minispire
