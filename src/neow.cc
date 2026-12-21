#include "neow.h"

namespace minispire {

int neow_slot(NeowBonus bonus) {
  const int b = static_cast<int>(bonus);
  if (b <= static_cast<int>(NeowBonus::RandomColorless)) return 0;
  if (b <= static_cast<int>(NeowBonus::HundredGold)) return 1;
  if (b <= static_cast<int>(NeowBonus::LargeMaxHp)) return 2;
  return 3;
}

std::vector<NeowBonus> neow_bonus_options(int slot, NeowDrawback drawback) {
  switch (slot) {
    case 0:
      return {NeowBonus::ThreeCards,    NeowBonus::OneRandomRareCard,
              NeowBonus::RemoveCard,    NeowBonus::UpgradeCard,
              NeowBonus::TransformCard, NeowBonus::RandomColorless};
    case 1:
      return {NeowBonus::ThreePotions, NeowBonus::RandomCommonRelic,
              NeowBonus::MaxHp, NeowBonus::NeowsLament, NeowBonus::HundredGold};
    case 2: {
      std::vector<NeowBonus> options{NeowBonus::RareColorless};
      if (drawback != NeowDrawback::Curse) options.push_back(NeowBonus::RemoveTwo);
      options.push_back(NeowBonus::RareRelic);
      options.push_back(NeowBonus::ThreeRareCards);
      if (drawback != NeowDrawback::LoseAllGold) {
        options.push_back(NeowBonus::TwoFiftyGold);
      }
      options.push_back(NeowBonus::TransformTwo);
      if (drawback != NeowDrawback::LoseMaxHp) {
        options.push_back(NeowBonus::LargeMaxHp);
      }
      return options;
    }
    default:
      return {NeowBonus::BossRelic};
  }
}

std::array<NeowBlessing, kNumNeowSlots> roll_neow_blessings(std::mt19937& rng) {
  const auto pick = [&rng](const std::vector<NeowBonus>& options) {
    return options[std::uniform_int_distribution<size_t>(
        0, options.size() - 1)(rng)];
  };
  std::array<NeowBlessing, kNumNeowSlots> blessings{};
  blessings[0] = {pick(neow_bonus_options(0)), NeowDrawback::None};
  blessings[1] = {pick(neow_bonus_options(1)), NeowDrawback::None};
  // getRewardOptions(2) draws the drawback first, from its four.
  const NeowDrawback drawback = static_cast<NeowDrawback>(
      1 + std::uniform_int_distribution<int>(0, kNumNeowDrawbacks - 1)(rng));
  blessings[2] = {pick(neow_bonus_options(2, drawback)), drawback};
  blessings[3] = {NeowBonus::BossRelic, NeowDrawback::None};
  return blessings;
}

int neow_hp_bonus(int max_hp) {
  return static_cast<int>(static_cast<float>(max_hp) * 0.1f);
}

int neow_damage(int hp) { return hp / 10 * 3; }

namespace {

struct BonusText {
  NeowBonus bonus;
  const char* text;
};

struct DrawbackText {
  NeowDrawback drawback;
  const char* text;
};

// Keyed rows rather than an array indexed by the enum, so a row out of order
// names the wrong id visibly instead of shifting every text after it.
constexpr BonusText kBonusTexts[] = {
#include "neow_bonus_descriptions.inc"  // NOLINT
};

constexpr DrawbackText kDrawbackTexts[] = {
#include "neow_drawback_descriptions.inc"  // NOLINT
};

}  // namespace

const char* neow_bonus_description(NeowBonus bonus) {
  for (const BonusText& row : kBonusTexts) {
    if (row.bonus == bonus) return row.text;
  }
  return "";
}

const char* neow_drawback_description(NeowDrawback drawback) {
  for (const DrawbackText& row : kDrawbackTexts) {
    if (row.drawback == drawback) return row.text;
  }
  return "";
}

}  // namespace minispire
