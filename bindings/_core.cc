// Pybind11 bindings for the minispire C++ engine.
//
// Exposes CombatEnv with zero-copy numpy views over the env's internal
// observation and action-mask buffers. The buffers are stable for the
// env's lifetime (per CombatEnv's design); the keep_alive parent on each
// array ensures Python won't garbage-collect the env while a view exists.

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <vector>

#include "card.h"
#include "combat_env.h"
#include "combat_state.h"
#include "enemy.h"  // make_jaw_worm, for the two-enemy fixture
#include "run_env.h"
#include "run_obs.h"
#include "status_effect.h"
#include "turn_loop.h"

namespace py = pybind11;
using namespace minispire;

namespace {

// Zero-copy numpy view over the env's observation buffer.
py::array_t<float> obs_view(CombatEnv& self) {
  return py::array_t<float>(
      {CombatEnv::kObsSize},                                       // shape
      {static_cast<py::ssize_t>(sizeof(float))},                   // strides
      self.obs().data(),                                           // pointer
      py::cast(&self, py::return_value_policy::reference));        // owner
}

// Zero-copy numpy view over the env's action-mask buffer.
// uint8_t and bool have the same size and layout on supported platforms.
py::array_t<bool> mask_view(CombatEnv& self) {
  return py::array_t<bool>(
      {CombatEnv::kNumActions},
      {static_cast<py::ssize_t>(sizeof(uint8_t))},
      reinterpret_cast<const bool*>(self.action_mask().data()),
      py::cast(&self, py::return_value_policy::reference));
}

// Build the Gym info dict — shared by reset() and step() so the keys are
// uniform across both calls (ROB-58). Includes outcome/turn_number plus the
// metrics a training callback aggregates: won, final_hp, hp_fraction.
py::dict make_info(CombatEnv& self) {
  const Character& c = self.state().character;
  py::dict info;
  info["outcome"] = self.outcome();
  info["turn_number"] = self.turn_number();
  info["won"] = self.won();  // an escape counts (potion-effects.md V1)
  info["escaped"] = self.escaped();
  info["final_hp"] = c.hp;
  info["hp_fraction"] =
      c.max_hp > 0 ? static_cast<float>(c.hp) / static_cast<float>(c.max_hp)
                   : 0.0f;
  return info;
}

// The run env's zero-copy views, as obs_view and mask_view above.
py::array_t<float> run_obs_view(RunEnv& self) {
  return py::array_t<float>(
      {RunEnv::kObsSize}, {static_cast<py::ssize_t>(sizeof(float))},
      self.obs().data(), py::cast(&self, py::return_value_policy::reference));
}

py::array_t<bool> run_mask_view(RunEnv& self) {
  return py::array_t<bool>(
      {RunEnv::kNumActions}, {static_cast<py::ssize_t>(sizeof(uint8_t))},
      reinterpret_cast<const bool*>(self.action_mask().data()),
      py::cast(&self, py::return_value_policy::reference));
}

// The run's info dict, the same keys after reset and step (run-env.md §6.2).
// raw_reward is the unshaped reward every evaluation uses (run-reward.md §5).
py::dict make_run_info(RunEnv& self) {
  py::dict info;
  info["raw_reward"] = self.raw_reward();
  info["phase"] = self.state().phase;
  info["floor"] = self.state().floor;
  info["outcome"] = self.state().outcome;
  info["steps"] = self.steps();
  info["truncations"] = self.truncations();
  info["truncated_by_cap"] = self.truncated();
  info["layout_version"] = kLayoutVersion;
  return info;
}

template <std::size_t N>
py::array_t<float> to_numpy(const std::array<float, N>& values) {
  return py::array_t<float>(static_cast<py::ssize_t>(N), values.data());  // a copy
}

}  // namespace

PYBIND11_MODULE(_core, m) {
  m.doc() = "Mini-Spire C++ engine bindings.";

  py::enum_<Outcome>(m, "Outcome")
      .value("InProgress", Outcome::InProgress)
      .value("Won", Outcome::Won)
      .value("Lost", Outcome::Lost)
      .value("Escaped", Outcome::Escaped);

  // CardId is exposed so Python code (the TUI in ROB-47) can identify cards
  // in StatePiles without needing to also expose CARD_DATABASE.
  py::enum_<CardId>(m, "CardId")
      .value("Strike", CardId::Strike)
      .value("Defend", CardId::Defend)
      .value("Bash", CardId::Bash)
      .value("StrikePlus", CardId::StrikePlus)
      .value("DefendPlus", CardId::DefendPlus)
      .value("BashPlus", CardId::BashPlus)
      .value("Slimed", CardId::Slimed)
      .value("Dazed", CardId::Dazed)
      // Ironclad Tier A (ROB-80).
      .value("Cleave", CardId::Cleave)
      .value("CleavePlus", CardId::CleavePlus)
      .value("Clothesline", CardId::Clothesline)
      .value("ClotheslinePlus", CardId::ClotheslinePlus)
      .value("Flex", CardId::Flex)
      .value("FlexPlus", CardId::FlexPlus)
      .value("IronWave", CardId::IronWave)
      .value("IronWavePlus", CardId::IronWavePlus)
      .value("Thunderclap", CardId::Thunderclap)
      .value("ThunderclapPlus", CardId::ThunderclapPlus)
      .value("TwinStrike", CardId::TwinStrike)
      .value("TwinStrikePlus", CardId::TwinStrikePlus)
      .value("Carnage", CardId::Carnage)
      .value("CarnagePlus", CardId::CarnagePlus)
      .value("Disarm", CardId::Disarm)
      .value("DisarmPlus", CardId::DisarmPlus)
      .value("GhostlyArmor", CardId::GhostlyArmor)
      .value("GhostlyArmorPlus", CardId::GhostlyArmorPlus)
      .value("Intimidate", CardId::Intimidate)
      .value("IntimidatePlus", CardId::IntimidatePlus)
      .value("Pummel", CardId::Pummel)
      .value("PummelPlus", CardId::PummelPlus)
      .value("Shockwave", CardId::Shockwave)
      .value("ShockwavePlus", CardId::ShockwavePlus)
      .value("Uppercut", CardId::Uppercut)
      .value("UppercutPlus", CardId::UppercutPlus)
      .value("Whirlwind", CardId::Whirlwind)
      .value("WhirlwindPlus", CardId::WhirlwindPlus)
      .value("Bludgeon", CardId::Bludgeon)
      .value("BludgeonPlus", CardId::BludgeonPlus)
      // Ironclad Tier B (ROB-80).
      .value("PommelStrike", CardId::PommelStrike)
      .value("PommelStrikePlus", CardId::PommelStrikePlus)
      .value("ShrugItOff", CardId::ShrugItOff)
      .value("ShrugItOffPlus", CardId::ShrugItOffPlus)
      .value("Bloodletting", CardId::Bloodletting)
      .value("BloodlettingPlus", CardId::BloodlettingPlus)
      .value("Hemokinesis", CardId::Hemokinesis)
      .value("HemokinesisPlus", CardId::HemokinesisPlus)
      .value("SeeingRed", CardId::SeeingRed)
      .value("SeeingRedPlus", CardId::SeeingRedPlus)
      .value("Offering", CardId::Offering)
      .value("OfferingPlus", CardId::OfferingPlus)
      // Tier C (Stage 4a) — player powers.
      .value("Inflame", CardId::Inflame)
      .value("InflamePlus", CardId::InflamePlus)
      .value("Impervious", CardId::Impervious)
      .value("ImperviousPlus", CardId::ImperviousPlus)
      .value("DemonForm", CardId::DemonForm)
      .value("DemonFormPlus", CardId::DemonFormPlus)
      .value("Combust", CardId::Combust)
      .value("CombustPlus", CardId::CombustPlus)
      .value("FeelNoPain", CardId::FeelNoPain)
      .value("FeelNoPainPlus", CardId::FeelNoPainPlus)
      .value("DarkEmbrace", CardId::DarkEmbrace)
      .value("DarkEmbracePlus", CardId::DarkEmbracePlus)
      .value("Evolve", CardId::Evolve)
      .value("EvolvePlus", CardId::EvolvePlus)
      .value("FireBreathing", CardId::FireBreathing)
      .value("FireBreathingPlus", CardId::FireBreathingPlus)
      .value("Rupture", CardId::Rupture)
      .value("RupturePlus", CardId::RupturePlus)
      .value("Juggernaut", CardId::Juggernaut)
      .value("JuggernautPlus", CardId::JuggernautPlus)
      .value("Rage", CardId::Rage)
      .value("RagePlus", CardId::RagePlus)
      .value("FlameBarrier", CardId::FlameBarrier)
      .value("FlameBarrierPlus", CardId::FlameBarrierPlus)
      .value("Brutality", CardId::Brutality)
      .value("BrutalityPlus", CardId::BrutalityPlus)
      .value("Berserk", CardId::Berserk)
      .value("BerserkPlus", CardId::BerserkPlus)
      .value("Metallicize", CardId::Metallicize)
      .value("MetallicizePlus", CardId::MetallicizePlus)
      // Tier D (Stage 4b) — query/modifier layer.
      .value("BodySlam", CardId::BodySlam)
      .value("BodySlamPlus", CardId::BodySlamPlus)
      .value("Clash", CardId::Clash)
      .value("ClashPlus", CardId::ClashPlus)
      .value("HeavyBlade", CardId::HeavyBlade)
      .value("HeavyBladePlus", CardId::HeavyBladePlus)
      .value("PerfectedStrike", CardId::PerfectedStrike)
      .value("PerfectedStrikePlus", CardId::PerfectedStrikePlus)
      .value("BattleTrance", CardId::BattleTrance)
      .value("BattleTrancePlus", CardId::BattleTrancePlus)
      .value("BloodForBlood", CardId::BloodForBlood)
      .value("BloodForBloodPlus", CardId::BloodForBloodPlus)
      .value("Dropkick", CardId::Dropkick)
      .value("DropkickPlus", CardId::DropkickPlus)
      .value("Entrench", CardId::Entrench)
      .value("EntrenchPlus", CardId::EntrenchPlus)
      .value("SeverSoul", CardId::SeverSoul)
      .value("SeverSoulPlus", CardId::SeverSoulPlus)
      .value("Barricade", CardId::Barricade)
      .value("BarricadePlus", CardId::BarricadePlus)
      .value("Corruption", CardId::Corruption)
      .value("CorruptionPlus", CardId::CorruptionPlus)
      // Tier E (Stage 4c) — the choice cards.
      .value("Armaments", CardId::Armaments)
      .value("ArmamentsPlus", CardId::ArmamentsPlus)
      .value("Warcry", CardId::Warcry)
      .value("WarcryPlus", CardId::WarcryPlus)
      .value("Headbutt", CardId::Headbutt)
      .value("HeadbuttPlus", CardId::HeadbuttPlus)
      .value("Exhume", CardId::Exhume)
      .value("ExhumePlus", CardId::ExhumePlus)
      .value("DualWield", CardId::DualWield)
      .value("DualWieldPlus", CardId::DualWieldPlus)
      // Per-instance cards.
      .value("Rampage", CardId::Rampage)
      .value("RampagePlus", CardId::RampagePlus)
      .value("SearingBlow", CardId::SearingBlow)
      .value("SearingBlowPlus", CardId::SearingBlowPlus)
      .value("Wound", CardId::Wound)
      .value("Burn", CardId::Burn)
      .value("BurnPlus", CardId::BurnPlus)
      .value("WildStrike", CardId::WildStrike)
      .value("WildStrikePlus", CardId::WildStrikePlus)
      .value("PowerThrough", CardId::PowerThrough)
      .value("PowerThroughPlus", CardId::PowerThroughPlus)
      .value("Immolate", CardId::Immolate)
      .value("ImmolatePlus", CardId::ImmolatePlus)
      .value("RecklessCharge", CardId::RecklessCharge)
      .value("RecklessChargePlus", CardId::RecklessChargePlus)
      .value("Anger", CardId::Anger)
      .value("AngerPlus", CardId::AngerPlus)
      .value("SwordBoomerang", CardId::SwordBoomerang)
      .value("SwordBoomerangPlus", CardId::SwordBoomerangPlus)
      .value("LimitBreak", CardId::LimitBreak)
      .value("LimitBreakPlus", CardId::LimitBreakPlus)
      .value("SpotWeakness", CardId::SpotWeakness)
      .value("SpotWeaknessPlus", CardId::SpotWeaknessPlus)
      // Exhaust-driven cards.
      .value("TrueGrit", CardId::TrueGrit)
      .value("TrueGritPlus", CardId::TrueGritPlus)
      .value("BurningPact", CardId::BurningPact)
      .value("BurningPactPlus", CardId::BurningPactPlus)
      .value("SecondWind", CardId::SecondWind)
      .value("SecondWindPlus", CardId::SecondWindPlus)
      .value("FiendFire", CardId::FiendFire)
      .value("FiendFirePlus", CardId::FiendFirePlus)
      .value("Sentinel", CardId::Sentinel)
      .value("SentinelPlus", CardId::SentinelPlus)
      // Life-total cards.
      .value("Feed", CardId::Feed)
      .value("FeedPlus", CardId::FeedPlus)
      .value("Reaper", CardId::Reaper)
      .value("ReaperPlus", CardId::ReaperPlus)
      // Meta-cards.
      .value("DoubleTap", CardId::DoubleTap)
      .value("DoubleTapPlus", CardId::DoubleTapPlus)
      .value("Havoc", CardId::Havoc)
      .value("HavocPlus", CardId::HavocPlus)
      .value("InfernalBlade", CardId::InfernalBlade)
      .value("InfernalBladePlus", CardId::InfernalBladePlus)
      // ROB-87 rung ladders. Every id the engine can produce must be nameable
      // from Python — an unbound value leaves obs/action slots that nothing on
      // this side can refer to.
      .value("SearingBlow2", CardId::SearingBlow2)
      .value("SearingBlow3", CardId::SearingBlow3)
      .value("SearingBlow4", CardId::SearingBlow4)
      .value("SearingBlow5", CardId::SearingBlow5)
      .value("Rampage5", CardId::Rampage5)
      .value("Rampage10", CardId::Rampage10)
      .value("Rampage15", CardId::Rampage15)
      .value("Rampage20", CardId::Rampage20)
      .value("Rampage25", CardId::Rampage25)
      .value("Rampage30", CardId::Rampage30)
      .value("RampagePlus5", CardId::RampagePlus5)
      .value("RampagePlus8", CardId::RampagePlus8)
      .value("RampagePlus10", CardId::RampagePlus10)
      .value("RampagePlus13", CardId::RampagePlus13)
      .value("RampagePlus15", CardId::RampagePlus15)
      .value("RampagePlus16", CardId::RampagePlus16)
      .value("RampagePlus18", CardId::RampagePlus18)
      .value("RampagePlus20", CardId::RampagePlus20)
      .value("RampagePlus21", CardId::RampagePlus21)
      .value("RampagePlus23", CardId::RampagePlus23)
      .value("RampagePlus24", CardId::RampagePlus24)
      .value("RampagePlus25", CardId::RampagePlus25)
      .value("RampagePlus26", CardId::RampagePlus26)
      .value("RampagePlus28", CardId::RampagePlus28)
      .value("RampagePlus29", CardId::RampagePlus29)
      .value("RampagePlus30", CardId::RampagePlus30)
      .value("RampagePlus31", CardId::RampagePlus31)
      .value("RampagePlus32", CardId::RampagePlus32)
      .value("RampagePlus33", CardId::RampagePlus33)
      .value("RampagePlus34", CardId::RampagePlus34)
      .value("RampagePlus36", CardId::RampagePlus36)
      .value("RampagePlus37", CardId::RampagePlus37)
      .value("RampagePlus38", CardId::RampagePlus38)
      .value("RampagePlus39", CardId::RampagePlus39)
      .value("RampagePlus40", CardId::RampagePlus40)
      // --- Colorless (v2), uncommon pool ---
      .value("BandageUp", CardId::BandageUp)
      .value("BandageUpPlus", CardId::BandageUpPlus)
      .value("Blind", CardId::Blind)
      .value("BlindPlus", CardId::BlindPlus)
      .value("DarkShackles", CardId::DarkShackles)
      .value("DarkShacklesPlus", CardId::DarkShacklesPlus)
      .value("DeepBreath", CardId::DeepBreath)
      .value("DeepBreathPlus", CardId::DeepBreathPlus)
      .value("Discovery", CardId::Discovery)
      .value("DiscoveryPlus", CardId::DiscoveryPlus)
      .value("DramaticEntrance", CardId::DramaticEntrance)
      .value("DramaticEntrancePlus", CardId::DramaticEntrancePlus)
      .value("Enlightenment", CardId::Enlightenment)
      .value("EnlightenmentPlus", CardId::EnlightenmentPlus)
      .value("Finesse", CardId::Finesse)
      .value("FinessePlus", CardId::FinessePlus)
      .value("FlashOfSteel", CardId::FlashOfSteel)
      .value("FlashOfSteelPlus", CardId::FlashOfSteelPlus)
      .value("GoodInstincts", CardId::GoodInstincts)
      .value("GoodInstinctsPlus", CardId::GoodInstinctsPlus)
      .value("Forethought", CardId::Forethought)
      .value("ForethoughtPlus", CardId::ForethoughtPlus)
      .value("Impatience", CardId::Impatience)
      .value("ImpatiencePlus", CardId::ImpatiencePlus)
      .value("JackOfAllTrades", CardId::JackOfAllTrades)
      .value("JackOfAllTradesPlus", CardId::JackOfAllTradesPlus)
      .value("Madness", CardId::Madness)
      .value("MadnessPlus", CardId::MadnessPlus)
      .value("MindBlast", CardId::MindBlast)
      .value("MindBlastPlus", CardId::MindBlastPlus)
      .value("Panacea", CardId::Panacea)
      .value("PanaceaPlus", CardId::PanaceaPlus)
      .value("PanicButton", CardId::PanicButton)
      .value("PanicButtonPlus", CardId::PanicButtonPlus)
      .value("Purity", CardId::Purity)
      .value("PurityPlus", CardId::PurityPlus)
      .value("SwiftStrike", CardId::SwiftStrike)
      .value("SwiftStrikePlus", CardId::SwiftStrikePlus)
      .value("Trip", CardId::Trip)
      .value("TripPlus", CardId::TripPlus)
      // --- Colorless (v2), rare pool ---
      .value("Apotheosis", CardId::Apotheosis)
      .value("ApotheosisPlus", CardId::ApotheosisPlus)
      .value("HandOfGreed", CardId::HandOfGreed)
      .value("HandOfGreedPlus", CardId::HandOfGreedPlus)
      .value("MasterOfStrategy", CardId::MasterOfStrategy)
      .value("MasterOfStrategyPlus", CardId::MasterOfStrategyPlus)
      .value("Violence", CardId::Violence)
      .value("ViolencePlus", CardId::ViolencePlus)
      .value("Chrysalis", CardId::Chrysalis)
      .value("ChrysalisPlus", CardId::ChrysalisPlus)
      .value("Metamorphosis", CardId::Metamorphosis)
      .value("MetamorphosisPlus", CardId::MetamorphosisPlus)
      .value("Transmutation", CardId::Transmutation)
      .value("TransmutationPlus", CardId::TransmutationPlus)
      .value("Magnetism", CardId::Magnetism)
      .value("MagnetismPlus", CardId::MagnetismPlus)
      .value("Mayhem", CardId::Mayhem)
      .value("MayhemPlus", CardId::MayhemPlus)
      .value("Panache", CardId::Panache)
      .value("PanachePlus", CardId::PanachePlus)
      .value("SadisticNature", CardId::SadisticNature)
      .value("SadisticNaturePlus", CardId::SadisticNaturePlus)
      .value("SecretTechnique", CardId::SecretTechnique)
      .value("SecretTechniquePlus", CardId::SecretTechniquePlus)
      .value("SecretWeapon", CardId::SecretWeapon)
      .value("SecretWeaponPlus", CardId::SecretWeaponPlus)
      .value("TheBomb", CardId::TheBomb)
      .value("TheBombPlus", CardId::TheBombPlus)
      .value("ThinkingAhead", CardId::ThinkingAhead)
      .value("ThinkingAheadPlus", CardId::ThinkingAheadPlus)
      // --- Curses (v2). No upgraded forms: curses cannot be upgraded. ---
      .value("Clumsy", CardId::Clumsy)
      .value("Decay", CardId::Decay)
      .value("Doubt", CardId::Doubt)
      .value("Injury", CardId::Injury)
      .value("Normality", CardId::Normality)
      .value("Pain", CardId::Pain)
      .value("Parasite", CardId::Parasite)
      .value("Regret", CardId::Regret)
      .value("Shame", CardId::Shame)
      .value("Writhe", CardId::Writhe)
      .value("CurseOfTheBell", CardId::CurseOfTheBell)
      // The "no card" sentinel. Python cannot spell CardId.None, so readers
      // reach it with getattr(CardId, "None") — same shape as ChoiceKind.None
      // above, which has shipped this way since Stage 4c.
      .value("None", CardId::None);

  // EnemyKind (ROB-79) — so the TUI can name per-slot enemies via enemy_kinds().
  py::enum_<EnemyKind>(m, "EnemyKind")
      .value("JawWorm", EnemyKind::JawWorm)
      .value("Cultist", EnemyKind::Cultist)
      .value("RedLouse", EnemyKind::RedLouse)
      .value("GreenLouse", EnemyKind::GreenLouse)
      .value("AcidSlimeS", EnemyKind::AcidSlimeS)
      .value("AcidSlimeM", EnemyKind::AcidSlimeM)
      .value("SpikeSlimeS", EnemyKind::SpikeSlimeS)
      .value("SpikeSlimeM", EnemyKind::SpikeSlimeM)
      .value("FungiBeast", EnemyKind::FungiBeast)
      .value("BlueSlaver", EnemyKind::BlueSlaver)
      .value("RedSlaver", EnemyKind::RedSlaver)
      .value("Looter", EnemyKind::Looter)
      .value("Mugger", EnemyKind::Mugger)
      .value("AcidSlimeL", EnemyKind::AcidSlimeL)
      .value("SpikeSlimeL", EnemyKind::SpikeSlimeL)
      .value("FatGremlin", EnemyKind::FatGremlin)
      .value("MadGremlin", EnemyKind::MadGremlin)
      .value("SneakyGremlin", EnemyKind::SneakyGremlin)
      .value("GremlinWizard", EnemyKind::GremlinWizard)
      .value("ShieldGremlin", EnemyKind::ShieldGremlin)
      .value("Lagavulin", EnemyKind::Lagavulin)
      .value("GremlinNob", EnemyKind::GremlinNob)
      .value("Sentry", EnemyKind::Sentry)
      .value("SlimeBoss", EnemyKind::SlimeBoss)
      .value("Hexaghost", EnemyKind::Hexaghost)
      .value("TheGuardian", EnemyKind::TheGuardian);

  py::class_<StatePiles>(m, "StatePiles")
      .def_readonly("hand", &StatePiles::hand)
      .def_readonly("draw", &StatePiles::draw)
      .def_readonly("discard", &StatePiles::discard)
      .def_readonly("exhaust", &StatePiles::exhaust)
      .def_readonly("hand_costs", &StatePiles::hand_costs)
      .def_readonly("discard_costs", &StatePiles::discard_costs)
      .def_readonly("exhaust_costs", &StatePiles::exhaust_costs)
      .def_readonly("draw_costs", &StatePiles::draw_costs);

  // Mid-card choices (Stage 4c).
  py::enum_<ChoiceKind>(m, "ChoiceKind")
      .value("None", ChoiceKind::None)
      .value("UpgradeCardInHand", ChoiceKind::UpgradeCardInHand)
      .value("HandToTopOfDraw", ChoiceKind::HandToTopOfDraw)
      .value("DiscardToTopOfDraw", ChoiceKind::DiscardToTopOfDraw)
      .value("ExhaustToHand", ChoiceKind::ExhaustToHand)
      .value("CopyAttackOrPowerInHand", ChoiceKind::CopyAttackOrPowerInHand)
      .value("ExhaustCardInHand", ChoiceKind::ExhaustCardInHand)
      // Added by the colorless batches and by Toolbox. All five were missing
      // until 2026-09-20, so the TUI's prompt table could not name them and
      // every one fell through to the generic "Choose a card (...)" label.
      .value("DiscoverCard", ChoiceKind::DiscoverCard)
      .value("DrawPileSkillToHand", ChoiceKind::DrawPileSkillToHand)
      .value("DrawPileAttackToHand", ChoiceKind::DrawPileAttackToHand)
      .value("HandToBottomOfDraw", ChoiceKind::HandToBottomOfDraw)
      .value("DiscoverColorlessCard", ChoiceKind::DiscoverColorlessCard)
      // The choice potions (potion-effects.md §5.7).
      .value("DiscardForDraw", ChoiceKind::DiscardForDraw)
      .value("DiscardToHand", ChoiceKind::DiscardToHand);
  // Where a Discover menu rolled its options — the TUI names the card type
  // from it ("Choose a Power card"). None for every pile choice.
  py::enum_<GenerationPool>(m, "GenerationPool")
      .value("None", GenerationPool::None)
      .value("Colorless", GenerationPool::Colorless)
      .value("ClassAny", GenerationPool::ClassAny)
      .value("ClassAttack", GenerationPool::ClassAttack)
      .value("ClassSkill", GenerationPool::ClassSkill)
      .value("ClassPower", GenerationPool::ClassPower);
  // The fight board by name (combat_view.h; run-tui.md Q4).
  py::class_<IntentView>(m, "IntentView")
      .def_readonly("attacking", &IntentView::attacking)
      .def_readonly("damage", &IntentView::damage)
      .def_readonly("hits", &IntentView::hits)
      .def_readonly("blocking", &IntentView::blocking)
      .def_readonly("buffing", &IntentView::buffing)
      .def_readonly("debuffing", &IntentView::debuffing)
      .def_readonly("escaping", &IntentView::escaping)
      .def_readonly("splitting", &IntentView::splitting);
  py::class_<DebuffStack>(m, "DebuffStack")
      .def_readonly("id", &DebuffStack::id)
      .def_readonly("stacks", &DebuffStack::stacks);
  py::class_<PowerStack>(m, "PowerStack")
      .def_readonly("id", &PowerStack::id)
      .def_readonly("stacks", &PowerStack::stacks);
  py::class_<CharacterView>(m, "CharacterView")
      .def_readonly("hp", &CharacterView::hp)
      .def_readonly("max_hp", &CharacterView::max_hp)
      .def_readonly("block", &CharacterView::block)
      .def_readonly("energy", &CharacterView::energy)
      .def_readonly("energy_per_turn", &CharacterView::energy_per_turn)
      .def_readonly("debuffs", &CharacterView::debuffs)
      .def_readonly("powers", &CharacterView::powers);
  py::class_<EnemyView>(m, "EnemyView")
      .def_readonly("slot", &EnemyView::slot)
      .def_readonly("kind", &EnemyView::kind)
      .def_readonly("alive", &EnemyView::alive)
      .def_readonly("hp", &EnemyView::hp)
      .def_readonly("max_hp", &EnemyView::max_hp)
      .def_readonly("block", &EnemyView::block)
      .def_readonly("debuffs", &EnemyView::debuffs)
      .def_readonly("powers", &EnemyView::powers)
      .def_readonly("intent", &EnemyView::intent);
  py::class_<FightView>(m, "FightView")
      .def_readonly("character", &FightView::character)
      .def_readonly("enemies", &FightView::enemies)
      .def_readonly("turn", &FightView::turn);
  py::class_<ChoiceView>(m, "ChoiceView")
      .def_readonly("active", &ChoiceView::active)
      .def_readonly("kind", &ChoiceView::kind)
      .def_readonly("source_card", &ChoiceView::source_card)
      .def_readonly("is_optional", &ChoiceView::is_optional)
      .def_readonly("copies", &ChoiceView::copies)
      .def_readonly("arrives_free", &ChoiceView::arrives_free)
      .def_readonly("picks_left", &ChoiceView::picks_left)
      .def_readonly("staged", &ChoiceView::staged)
      .def_readonly("queued", &ChoiceView::queued)
      .def_readonly("pool", &ChoiceView::pool)
      .def_readonly("options", &ChoiceView::options)
      .def_readonly("option_damage", &ChoiceView::option_damage)
      .def_readonly("option_costs", &ChoiceView::option_costs);

  // Card data model (ROB-49 -> ROB-78) — lets the TUI render what each card does.
  py::enum_<Debuff>(m, "Debuff")
      .value("Vulnerable", Debuff::Vulnerable)
      .value("Weak", Debuff::Weak)
      .value("Frail", Debuff::Frail)
      .value("Entangle", Debuff::Entangle)
      .value("NoDraw", Debuff::NoDraw)
      .value("NoBlock", Debuff::NoBlock)
      .value("Confusion", Debuff::Confusion);
  py::enum_<Power>(m, "Power")
      .value("Strength", Power::Strength)
      .value("Dexterity", Power::Dexterity)
      .value("Ritual", Power::Ritual)
      .value("Metallicize", Power::Metallicize)
      .value("Enrage", Power::Enrage)
      .value("Artifact", Power::Artifact)
      .value("Shackled", Power::Shackled)
      .value("ModeShift", Power::ModeShift)
      .value("SharpHide", Power::SharpHide)
      // Player powers (Stage 4a). Order matters: the Python side derives the
      // obs status labels from __members__, and enum order IS obs order.
      .value("DemonForm", Power::DemonForm)
      .value("Combust", Power::Combust)
      .value("FeelNoPain", Power::FeelNoPain)
      .value("DarkEmbrace", Power::DarkEmbrace)
      .value("Evolve", Power::Evolve)
      .value("FireBreathing", Power::FireBreathing)
      .value("Rupture", Power::Rupture)
      .value("Juggernaut", Power::Juggernaut)
      .value("Rage", Power::Rage)
      .value("FlameBarrier", Power::FlameBarrier)
      .value("Brutality", Power::Brutality)
      .value("Berserk", Power::Berserk)
      // Query-layer powers (Stage 4b).
      .value("Corruption", Power::Corruption)
      .value("Barricade", Power::Barricade)
      .value("DoubleTap", Power::DoubleTap)
      .value("Vigor", Power::Vigor)
      .value("Thorns", Power::Thorns)
      .value("PlatedArmor", Power::PlatedArmor)
      .value("Intangible", Power::Intangible)
      .value("Buffer", Power::Buffer)
      .value("PenNibCharge", Power::PenNibCharge)
      .value("Magnetism", Power::Magnetism)
      .value("Panache", Power::Panache)
      .value("SadisticNature", Power::SadisticNature)
      .value("Mayhem", Power::Mayhem)
      .value("StrengthDown", Power::StrengthDown)
      // Self-Forming Clay banks block here for the next turn.
      .value("NextTurnBlock", Power::NextTurnBlock)
      // Potion powers (docs/design/potion-effects.md).
      .value("Regen", Power::Regen)
      .value("DexterityDown", Power::DexterityDown)
      .value("Duplication", Power::Duplication);

  // --- The v2 action layout (v2-spec.md §6) -------------------------------
  //
  // Python gets the SAME encode/decode pair the engine uses, so no caller —
  // TUI, training script, analysis notebook — ever builds an index by adding
  // block offsets. That re-derivation at call sites is the bug class that once
  // shipped `end-turn = size - 1` into the TUI and 13 tests at once.
  py::enum_<ActionBlock>(m, "ActionBlock")
      .value("Combat", ActionBlock::Combat)
      .value("EndTurn", ActionBlock::EndTurn)
      .value("Map", ActionBlock::Map)
      .value("CardSelect", ActionBlock::CardSelect)
      .value("RelicSelect", ActionBlock::RelicSelect)
      .value("PotionUse", ActionBlock::PotionUse)
      .value("PotionDiscard", ActionBlock::PotionDiscard)
      .value("EventOption", ActionBlock::EventOption)
      .value("RestOption", ActionBlock::RestOption)
      .value("Purpose", ActionBlock::Purpose)
      .value("TakeMaxHp", ActionBlock::TakeMaxHp)
      .value("Decline", ActionBlock::Decline)
      .value("NeowBlessing", ActionBlock::NeowBlessing)
      .value("OpenChest", ActionBlock::OpenChest)
      .value("PotionSelect", ActionBlock::PotionSelect);

  py::class_<DecodedAction>(m, "DecodedAction")
      .def_readonly("block", &DecodedAction::block)
      .def_readonly("entity", &DecodedAction::entity)
      .def_readonly("target", &DecodedAction::target)
      .def_readonly("cost", &DecodedAction::cost)
      .def("card", &DecodedAction::card,
           "The CardId, for the card-indexed blocks (Combat, CardSelect).");

  // The engine's encode_action ASSERTS its range, which aborts a debug build
  // and silently produces a wrong index in a release one. A Python caller
  // deserves an exception instead, so the range is checked here against the
  // same layout table before crossing into C++.
  m.def(
      "encode_action",
      [](ActionBlock block, int entity, int target, int cost) {
        const ActionBlockSpan& b = kActionBlocks[static_cast<std::size_t>(block)];
        if (entity < 0 || entity * b.stride() >= b.size) {
          throw py::value_error("entity out of range for its action block");
        }
        if (target < 0 || target >= b.targets) {
          throw py::value_error("target out of range for its action block");
        }
        if (cost < 0 || cost >= b.costs) {
          throw py::value_error("cost column out of range for its action block");
        }
        return encode_action(block, entity, target, cost);
      },
      py::arg("block"), py::arg("entity") = 0, py::arg("target") = 0,
      py::arg("cost") = 0,
      "The global action index for `entity` (and `target`, and for the two "
      "card blocks the cost column) within `block`. Prefer "
      "CombatEnv.play_action / choice_action for a specific copy: they derive "
      "the cost column from the engine.");
  m.def(
      "decode_action",
      [](int action) {
        if (action < 0 || action >= kTotalActions) {
          throw py::index_error("action outside the action space");
        }
        return decode_action(action);
      },
      py::arg("action"),
      "Which block an action index belongs to, and its entity and target.");

  py::enum_<Target>(m, "Target")
      .value("Character", Target::Character)
      .value("Enemy", Target::Enemy);
  py::class_<DebuffApplication>(m, "DebuffApplication")
      .def_readonly("effect", &DebuffApplication::effect)
      .def_readonly("amount", &DebuffApplication::amount)
      .def_readonly("target", &DebuffApplication::target);
  py::class_<PowerApplication>(m, "PowerApplication")
      .def_readonly("effect", &PowerApplication::effect)
      .def_readonly("amount", &PowerApplication::amount)
      .def_readonly("target", &PowerApplication::target);

  py::class_<CardData>(m, "CardData")
      .def_readonly("cost", &CardData::cost)
      .def_readonly("damage", &CardData::damage)
      .def_readonly("block", &CardData::block)
      .def_readonly("applies_debuffs", &CardData::applies_debuffs)
      .def_readonly("applies_powers", &CardData::applies_powers)
      .def_readonly("exhaust", &CardData::exhaust);

  // Look up the static card definition for a CardId. Backed by CARD_DATABASE.
  m.def(
      "card_data",
      [](CardId id) { return CARD_DATABASE.at(id); },
      py::arg("card_id"),
      "Return the CardData (cost / damage / block / applies / exhaust) for a "
      "CardId.");

  // Whether a card targets an enemy (ROB-60). Exposed so the TUI knows which
  // cards need a target without reimplementing the predicate — single source of
  // truth with the engine's masking/decode.
  m.def(
      "card_targets_enemy",
      [](CardId id) { return card_targets_enemy(CARD_DATABASE.at(id)); },
      py::arg("card_id"),
      "True if the card acts on a chosen enemy (deals damage or applies an "
      "enemy status); False for self/untargeted cards like Defend.");

  // Display names, engine-sourced (ROB-79) — the TUI reads these so it never
  // maintains its own name maps.
  m.def(
      "card_name", [](CardId id) { return std::string(card_name(id)); },
      py::arg("card_id"), "Display name for a card.");
  // Rules text (ROB-97). Engine-sourced for the same reason as the name: the
  // TUI showed name + cost only, which cannot convey Sentinel's on-exhaust
  // energy or a grown Rampage's damage. Rung cards report their own number.
  m.def(
      "card_description", [](CardId id) { return card_description(id); },
      py::arg("card_id"), "Rules text for a card, as printed on it.");
  m.def(
      "enemy_name",
      [](EnemyKind kind) { return std::string(enemy_name(kind)); },
      py::arg("kind"), "Display name for an enemy kind.");

  // Upgrades (Stage 4c). Exposed so the TUI's choice screen and any
  // non-combat decision layer read the engine's table rather than deriving
  // upgrades from card names.
  m.def("is_upgradable", &is_upgradable, py::arg("card_id"),
        "Whether this card can be upgraded (false for already-upgraded and "
        "Status cards).");
  m.def("upgraded_card", &upgraded_card, py::arg("card_id"),
        "The upgraded form of a card, or the card itself if it cannot be "
        "upgraded.");

  // A deterministic single-enemy (Jaw Worm) test/debug fixture env. reset()
  // samples a random encounter (ROB-66), so tests that need a known single-enemy
  // fight build one from the canonical start_v1_combat state instead.
  m.def(
      "single_enemy_fixture_env",
      [](uint32_t seed, std::vector<PotionId> potions) {
        CombatState state = start_v1_combat(seed);
        state.potions = std::move(potions);
        return CombatEnv(std::move(state));
      },
      py::arg("seed") = 0, py::arg("potions") = std::vector<PotionId>{},
      "A CombatEnv wrapping the canonical deterministic single Jaw Worm fight "
      "(fixed, not sampled), holding `potions`. For tests/debugging that need "
      "one known enemy.");

  // The same fight with a second Jaw Worm, for tests that need two living
  // enemies. Built rather than sampled: which encounter a seed draws differs
  // between standard libraries (ROB-100), so no test may search for one.
  m.def(
      "two_enemy_fixture_env",
      [](uint32_t seed, std::vector<PotionId> potions) {
        CombatState state = start_v1_combat(seed);
        std::mt19937 rng(seed);
        state.enemies.push_back(make_jaw_worm(rng));
        state.potions = std::move(potions);
        return CombatEnv(std::move(state));
      },
      py::arg("seed") = 0, py::arg("potions") = std::vector<PotionId>{},
      "A CombatEnv wrapping the single Jaw Worm fight with a second Jaw Worm "
      "added (fixed, not sampled). For tests that need two living enemies.");

  // Act 1 encounter pool selector (ROB-66) — which table reset() samples from.
  py::enum_<EncounterPool>(m, "EncounterPool")
      .value("Weak", EncounterPool::Weak)
      .value("Strong", EncounterPool::Strong)
      .value("Elite", EncounterPool::Elite);

  py::class_<CombatEnv>(m, "CombatEnv")
      // deck is a list of CardId (empty -> Ironclad starter); pool selects the
      // encounter table reset() draws from (ROB-66).
      .def(py::init([](float hp_reward_coeff, EncounterPool pool,
                       const std::vector<CardId>& deck) {
             std::vector<Card> cards;
             cards.reserve(deck.size());
             for (CardId id : deck) cards.push_back(Card{id});
             return CombatEnv(hp_reward_coeff, pool, std::move(cards));
           }),
           py::arg("hp_reward_coeff") = 0.0f,
           py::arg("pool") = EncounterPool::Weak,
           py::arg("deck") = std::vector<CardId>{})
      .def_readonly_static("OBS_SIZE", &CombatEnv::kObsSize)
      .def_readonly_static("NUM_ACTIONS", &CombatEnv::kNumActions)
      // Max enemy slots — the action target stride (action = card*MAX_ENEMIES +
      // target). Exposed so the TUI encodes targets without hardcoding N.
      .def_readonly_static("MAX_ENEMIES", &kMaxEnemies)
      // Obs-layout constants so the TUI derives slot offsets instead of
      // hardcoding them (they drift as statuses/cards are added). Single source
      // of truth across the C++/Python boundary.
      .def_readonly_static("PLAYER_OBS_SIZE", &CombatEnv::kPlayerObsSize)
      .def_readonly_static("ENEMY_OBS_STRIDE", &CombatEnv::kEnemyObsStride)
      .def_readonly_static("PLAYER_STATUS_SIZE", &CombatEnv::kPlayerStatusSize)
      .def_readonly_static("ENEMY_STATUS_SIZE", &CombatEnv::kEnemyStatusSize)
      // The enemy block's two trailing sub-blocks (ROB-96). Without these the
      // intent floats can't be located from Python except by re-deriving the
      // stride, which is exactly the hardcoding the other constants exist to
      // prevent.
      .def_readonly_static("ENEMY_INTENT_SIZE", &CombatEnv::kEnemyIntentSize)
      .def_readonly_static("ENEMY_KIND_SIZE", &CombatEnv::kEnemyKindSize)
      .def_readonly_static("NUM_ENEMY_KINDS", &kNumEnemyKinds)
      // NOT OBS_SIZE - 1: the choice block sits after the turn float. Computing
      // it that way made the TUI render a choice-channel float as the turn
      // counter for every fight.
      .def_readonly_static("TURN_OBS_INDEX", &CombatEnv::kTurnObsIndex)
      .def_readonly_static("NUM_DEBUFFS", &kNumDebuffs)
      .def_readonly_static("NUM_CHOICE_KINDS", &kNumChoiceKinds)
      .def_readonly_static("NUM_ENEMY_POWERS", &kNumEnemyPowers)
      .def_readonly_static("NUM_PLAYER_POWERS", &kNumPlayerPowers)
      .def_readonly_static("NUM_CARD_TYPES", &kNumCardTypes)
      .def_readonly_static("NUM_COST_PLANES", &CombatEnv::kNumCostPlanes)
      // The pile block's shape (pile-costs.md, #29): NUM_PILE_PLANES planes of
      // NUM_CARD_TYPES, starting at TURN_OBS_INDEX - PILE_OBS_SIZE. cost_plane
      // names the plane of one pile's copies at one cost, so a feature
      // extractor can reshape the block without re-deriving the order.
      .def_readonly_static("NUM_PILES", &CombatEnv::kNumPiles)
      .def_readonly_static("NUM_PILE_PLANES", &CombatEnv::kNumPilePlanes)
      .def_readonly_static("PILE_OBS_SIZE", &CombatEnv::kPileObsSize)
      .def_static("cost_plane", &CombatEnv::cost_plane, py::arg("pile"),
                  py::arg("cost"),
                  "Plane index, within the pile block, of pile `pile`'s copies "
                  "at cost `cost` (pile 0 hand, 1 draw, 2 discard, 3 exhaust).")
      // Action-layout landmarks — the v2 layout (v2-spec.md §6). Every block's
      // first index is published so Python never re-derives one. END_TURN_ACTION
      // is the last index of the COMBAT block, not of the action space; never
      // derive end-turn as NUM_ACTIONS - 1.
      //
      // FIRST_OPTION_SLOT is gone: choices are entity-indexed now (§6.2), by
      // (CardId, cost column) (§6.5) — use choice_action(i), never an offset.
      .def_readonly_static("NUM_COST_COLUMNS", &kNumCostColumns)
      .def_readonly_static("END_TURN_ACTION", &kEndTurnAction)
      .def_readonly_static("MAP_BLOCK", &kMapBlock)
      .def_readonly_static("CARD_SELECT_BLOCK", &kCardSelectBlock)
      .def_readonly_static("RELIC_SELECT_BLOCK", &kRelicSelectBlock)
      .def_readonly_static("POTION_USE_BLOCK", &kPotionUseBlock)
      .def_readonly_static("POTION_DISCARD_BLOCK", &kPotionDiscardBlock)
      .def_readonly_static("EVENT_OPTION_BLOCK", &kEventOptionBlock)
      .def_readonly_static("REST_OPTION_BLOCK", &kRestOptionBlock)
      .def_readonly_static("PURPOSE_BLOCK", &kPurposeBlock)
      .def_readonly_static("TAKE_MAX_HP_ACTION", &kTakeMaxHpAction)
      .def_readonly_static("DECLINE_ACTION", &kDeclineAction)
      .def_readonly_static("NEOW_BLESSING_BLOCK", &kNeowBlessingBlock)
      .def_readonly_static("OPEN_CHEST_ACTION", &kOpenChestAction)
      .def_readonly_static("POTION_SELECT_BLOCK", &kPotionSelectBlock)
      // Still published: the OBSERVATION's choice block remains positional
      // (slot i describes the i-th offered card), and this is its slot count.
      .def_readonly_static("NUM_OPTION_SLOTS", &kNumOptionSlots)
      .def_readonly_static("CHOICE_HEADER_SIZE", &CombatEnv::kChoiceHeaderSize)
      .def_readonly_static("CHOICE_SLOT_STRIDE", &CombatEnv::kChoiceSlotStride)
      .def_readonly_static("CHOICE_STAGED_SIZE", &CombatEnv::kChoiceStagedSize)
      .def_readonly_static("CHOICE_QUEUED_SIZE", &CombatEnv::kChoiceQueuedSize)
      .def_readonly_static("CHOICE_OBS_SIZE", &CombatEnv::kChoiceObsSize)
      .def_readonly_static("NUM_GENERATION_POOLS", &kNumGenerationPools)
      // The potion block (potion-effects.md §3.2): a count per PotionId, then
      // the slot capacity, after the choice block.
      .def_readonly_static("POTION_OBS_INDEX", &CombatEnv::kPotionObsIndex)
      .def_readonly_static("POTION_OBS_SIZE", &CombatEnv::kPotionObsSize)
      .def_readonly_static("GOLD_SLOT", &CombatEnv::kGoldSlot)
      .def_readonly_static("RELIC_OBS_INDEX", &CombatEnv::kRelicObsIndex)
      .def_readonly_static("RELIC_OBS_SIZE", &CombatEnv::kRelicObsSize)
      .def(
          "reset",
          [](CombatEnv& self, uint32_t seed) {
            self.reset(seed);
            return py::make_tuple(obs_view(self), make_info(self));
          },
          py::arg("seed"),
          "Reset the env with the given seed. Returns (obs, info).")
      .def(
          "step",
          [](CombatEnv& self, int action) {
            self.step(action);
            return py::make_tuple(obs_view(self),
                                  self.reward(),
                                  self.terminated(),
                                  self.truncated(),
                                  make_info(self));
          },
          py::arg("action"),
          "Apply an action. Returns (obs, reward, terminated, truncated, info).")
      .def("action_mask", &mask_view,
           "Boolean mask of legal actions (length NUM_ACTIONS).")
      .def("fight_view", &CombatEnv::fight_view,
           "The fight board by name: the character, each enemy with its "
           "statuses and intent, and the turn (run-tui.md Q4).")
      .def("belt", &CombatEnv::belt,
           "The potion belt's buttons: each potion's discard and drink "
           "actions, -1 where illegal (run-tui.md Q8).")
      .def("choice_view", &CombatEnv::choice_view,
           "The pending mid-card choice, if any (Stage 4c). options[i] is "
           "answered with choice_action(i). For the TUI; allocates, so not for "
           "the training loop.")
      .def("play_action", &CombatEnv::play_action, py::arg("hand_index"),
           py::arg("target"),
           "The action that plays the copy at this hand position at this enemy "
           "slot: (CardId, cost column, target), v2-spec.md §6.5. Not a "
           "legality check — read the mask.")
      .def("choice_action", &CombatEnv::choice_action, py::arg("option_index"),
           "The action that picks option i of the pending choice: (CardId, "
           "cost column), v2-spec.md §6.5.")
      .def("state_piles", &CombatEnv::state_piles,
           "Read pile contents (hand/draw/discard/exhaust) as CardId lists. "
           "Allocates — not for use in the training loop.")
      .def("enemy_max_hps", &CombatEnv::enemy_max_hps,
           "Per-enemy-slot max HP, in slot order (the obs omits enemy max_hp). "
           "Debug accessor for the TUI; not for the training loop.")
      .def("enemy_kinds", &CombatEnv::enemy_kinds,
           "Per-enemy-slot EnemyKind, in slot order. For the TUI to name each "
           "enemy; not for the training loop.")
      .def("effective_cost", &CombatEnv::effective_cost, py::arg("card_id"),
           "What the card costs to play right now — not always CardData.cost. "
           "Infernal Blade's grant makes a card free for the turn, and Blood "
           "for Blood drops a point per HP loss this combat.")
      .def("obs", &obs_view,
           "Current observation as a zero-copy numpy view (same buffer as "
           "reset/step return). For inspecting a state without stepping.")
      .def("clone", &CombatEnv::clone,
           "Deep-copy clone of the env (for MCTS).")
      .def_property_readonly("outcome", &CombatEnv::outcome)
      .def_property_readonly("turn_number", &CombatEnv::turn_number)
      .def_property_readonly("reward", &CombatEnv::reward)
      .def_property_readonly("terminated", &CombatEnv::terminated)
      .def_property_readonly("truncated", &CombatEnv::truncated);

  // --- the run (docs/design/run-env.md) ---

  m.attr("LAYOUT_VERSION") = kLayoutVersion;
  // The map's rows (floors 1 to 15) and columns, for drawing it (run-tui.md
  // §9.3).
  m.attr("MAP_HEIGHT") = kMapHeight;
  m.attr("MAP_WIDTH") = kMapWidth;
  // Singing Bowl's Max HP, for its button on the reward screen (§9.4).
  m.attr("SINGING_BOWL_MAX_HP") = kSingingBowlMaxHp;
  // Girya's use cap, for the Lift button's text (§9.5, Q22).
  m.attr("GIRYA_MAX_USES") = kGiryaMaxUses;
  m.def("combat_obs_scale", [] { return to_numpy(CombatEnv::obs_scale()); },
        "CombatEnv's fixed per-float scales (run-env.md §6, N1): divide the "
        "raw observation by these. A copy.");
  m.def("run_obs_scale", [] { return to_numpy(RunObs::scale()); },
        "RunEnv's fixed per-float scales, CombatEnv's as the prefix. A copy.");

  py::enum_<BossId>(m, "BossId")
      .value("SlimeBoss", BossId::SlimeBoss)
      .value("Hexaghost", BossId::Hexaghost)
      .value("TheGuardian", BossId::TheGuardian);

  py::enum_<Phase>(m, "Phase")
      .value("Neow", Phase::Neow)
      .value("Map", Phase::Map)
      .value("Combat", Phase::Combat)
      .value("Reward", Phase::Reward)
      .value("Shop", Phase::Shop)
      .value("Rest", Phase::Rest)
      .value("Event", Phase::Event)
      .value("Treasure", Phase::Treasure);

  // --- The run's views for the TUI (docs/design/run-tui.md §4.1) ---
  // Enums generated from their C++ definitions (session 68fe42ba scratch
  // t76/gen_enums.py), so no value is copied by hand. A value named None is
  // reached with getattr, as for CardId and ChoiceKind.
  py::enum_<RelicId>(m, "RelicId")
      .value("BurningBlood", RelicId::BurningBlood)
      .value("Whetstone", RelicId::Whetstone)
      .value("TheBoot", RelicId::TheBoot)
      .value("BloodVial", RelicId::BloodVial)
      .value("MealTicket", RelicId::MealTicket)
      .value("PenNib", RelicId::PenNib)
      .value("Akabeko", RelicId::Akabeko)
      .value("Lantern", RelicId::Lantern)
      .value("RegalPillow", RelicId::RegalPillow)
      .value("BagOfPreparation", RelicId::BagOfPreparation)
      .value("AncientTeaSet", RelicId::AncientTeaSet)
      .value("SmilingMask", RelicId::SmilingMask)
      .value("PotionBelt", RelicId::PotionBelt)
      .value("PreservedInsect", RelicId::PreservedInsect)
      .value("Omamori", RelicId::Omamori)
      .value("MawBank", RelicId::MawBank)
      .value("ArtOfWar", RelicId::ArtOfWar)
      .value("ToyOrnithopter", RelicId::ToyOrnithopter)
      .value("CeramicFish", RelicId::CeramicFish)
      .value("Vajra", RelicId::Vajra)
      .value("CentennialPuzzle", RelicId::CentennialPuzzle)
      .value("Strawberry", RelicId::Strawberry)
      .value("HappyFlower", RelicId::HappyFlower)
      .value("OddlySmoothStone", RelicId::OddlySmoothStone)
      .value("WarPaint", RelicId::WarPaint)
      .value("BronzeScales", RelicId::BronzeScales)
      .value("JuzuBracelet", RelicId::JuzuBracelet)
      .value("DreamCatcher", RelicId::DreamCatcher)
      .value("Nunchaku", RelicId::Nunchaku)
      .value("TinyChest", RelicId::TinyChest)
      .value("Orichalcum", RelicId::Orichalcum)
      .value("Anchor", RelicId::Anchor)
      .value("BagOfMarbles", RelicId::BagOfMarbles)
      .value("RedSkull", RelicId::RedSkull)
      .value("BottledTornado", RelicId::BottledTornado)
      .value("Sundial", RelicId::Sundial)
      .value("Kunai", RelicId::Kunai)
      .value("Pear", RelicId::Pear)
      .value("BlueCandle", RelicId::BlueCandle)
      .value("EternalFeather", RelicId::EternalFeather)
      .value("StrikeDummy", RelicId::StrikeDummy)
      .value("SingingBowl", RelicId::SingingBowl)
      .value("Matryoshka", RelicId::Matryoshka)
      .value("InkBottle", RelicId::InkBottle)
      .value("TheCourier", RelicId::TheCourier)
      .value("FrozenEgg", RelicId::FrozenEgg)
      .value("OrnamentalFan", RelicId::OrnamentalFan)
      .value("BottledLightning", RelicId::BottledLightning)
      .value("GremlinHorn", RelicId::GremlinHorn)
      .value("HornCleat", RelicId::HornCleat)
      .value("ToxicEgg", RelicId::ToxicEgg)
      .value("LetterOpener", RelicId::LetterOpener)
      .value("QuestionCard", RelicId::QuestionCard)
      .value("BottledFlame", RelicId::BottledFlame)
      .value("Shuriken", RelicId::Shuriken)
      .value("MoltenEgg", RelicId::MoltenEgg)
      .value("MeatOnTheBone", RelicId::MeatOnTheBone)
      .value("DarkstonePeriapt", RelicId::DarkstonePeriapt)
      .value("MummifiedHand", RelicId::MummifiedHand)
      .value("Pantograph", RelicId::Pantograph)
      .value("WhiteBeastStatue", RelicId::WhiteBeastStatue)
      .value("MercuryHourglass", RelicId::MercuryHourglass)
      .value("SelfFormingClay", RelicId::SelfFormingClay)
      .value("PaperPhrog", RelicId::PaperPhrog)
      .value("Ginger", RelicId::Ginger)
      .value("OldCoin", RelicId::OldCoin)
      .value("BirdFacedUrn", RelicId::BirdFacedUrn)
      .value("UnceasingTop", RelicId::UnceasingTop)
      .value("Torii", RelicId::Torii)
      .value("StoneCalendar", RelicId::StoneCalendar)
      .value("Shovel", RelicId::Shovel)
      .value("WingBoots", RelicId::WingBoots)
      .value("ThreadAndNeedle", RelicId::ThreadAndNeedle)
      .value("Turnip", RelicId::Turnip)
      .value("IceCream", RelicId::IceCream)
      .value("Calipers", RelicId::Calipers)
      .value("LizardTail", RelicId::LizardTail)
      .value("PrayerWheel", RelicId::PrayerWheel)
      .value("Girya", RelicId::Girya)
      .value("DeadBranch", RelicId::DeadBranch)
      .value("DuVuDoll", RelicId::DuVuDoll)
      .value("Pocketwatch", RelicId::Pocketwatch)
      .value("Mango", RelicId::Mango)
      .value("IncenseBurner", RelicId::IncenseBurner)
      .value("GamblingChip", RelicId::GamblingChip)
      .value("PeacePipe", RelicId::PeacePipe)
      .value("CaptainsWheel", RelicId::CaptainsWheel)
      .value("FossilizedHelix", RelicId::FossilizedHelix)
      .value("TungstenRod", RelicId::TungstenRod)
      .value("MagicFlower", RelicId::MagicFlower)
      .value("CharonsAshes", RelicId::CharonsAshes)
      .value("ChampionBelt", RelicId::ChampionBelt)
      .value("SlingOfCourage", RelicId::SlingOfCourage)
      .value("HandDrill", RelicId::HandDrill)
      .value("Toolbox", RelicId::Toolbox)
      .value("ChemicalX", RelicId::ChemicalX)
      .value("LeesWaffle", RelicId::LeesWaffle)
      .value("Orrery", RelicId::Orrery)
      .value("DollysMirror", RelicId::DollysMirror)
      .value("OrangePellets", RelicId::OrangePellets)
      .value("PrismaticShard", RelicId::PrismaticShard)
      .value("ClockworkSouvenir", RelicId::ClockworkSouvenir)
      .value("FrozenEye", RelicId::FrozenEye)
      .value("TheAbacus", RelicId::TheAbacus)
      .value("MedicalKit", RelicId::MedicalKit)
      .value("Cauldron", RelicId::Cauldron)
      .value("StrangeSpoon", RelicId::StrangeSpoon)
      .value("MembershipCard", RelicId::MembershipCard)
      .value("Brimstone", RelicId::Brimstone)
      .value("FusionHammer", RelicId::FusionHammer)
      .value("VelvetChoker", RelicId::VelvetChoker)
      .value("RunicDome", RelicId::RunicDome)
      .value("SlaversCollar", RelicId::SlaversCollar)
      .value("SneckoEye", RelicId::SneckoEye)
      .value("PandorasBox", RelicId::PandorasBox)
      .value("CursedKey", RelicId::CursedKey)
      .value("BustedCrown", RelicId::BustedCrown)
      .value("Ectoplasm", RelicId::Ectoplasm)
      .value("TinyHouse", RelicId::TinyHouse)
      .value("Sozu", RelicId::Sozu)
      .value("PhilosophersStone", RelicId::PhilosophersStone)
      .value("Astrolabe", RelicId::Astrolabe)
      .value("BlackStar", RelicId::BlackStar)
      .value("SacredBark", RelicId::SacredBark)
      .value("EmptyCage", RelicId::EmptyCage)
      .value("RunicPyramid", RelicId::RunicPyramid)
      .value("CallingBell", RelicId::CallingBell)
      .value("CoffeeDripper", RelicId::CoffeeDripper)
      .value("MarkOfPain", RelicId::MarkOfPain)
      .value("RunicCube", RelicId::RunicCube)
      .value("NeowsLament", RelicId::NeowsLament)
      .value("GoldenIdol", RelicId::GoldenIdol)
      .value("OddMushroom", RelicId::OddMushroom)
      .value("WarpedTongs", RelicId::WarpedTongs)
      .value("SpiritPoop", RelicId::SpiritPoop)
      .value("FaceOfCleric", RelicId::FaceOfCleric)
      .value("SsserpentHead", RelicId::SsserpentHead)
      .value("GremlinVisage", RelicId::GremlinVisage)
      .value("NlothsHungryFace", RelicId::NlothsHungryFace)
      .value("CultistHeadpiece", RelicId::CultistHeadpiece);

  py::enum_<PotionId>(m, "PotionId")
      .value("BloodPotion", PotionId::BloodPotion)
      .value("BlockPotion", PotionId::BlockPotion)
      .value("DexterityPotion", PotionId::DexterityPotion)
      .value("EnergyPotion", PotionId::EnergyPotion)
      .value("ExplosivePotion", PotionId::ExplosivePotion)
      .value("FirePotion", PotionId::FirePotion)
      .value("StrengthPotion", PotionId::StrengthPotion)
      .value("SwiftPotion", PotionId::SwiftPotion)
      .value("WeakPotion", PotionId::WeakPotion)
      .value("FearPotion", PotionId::FearPotion)
      .value("AttackPotion", PotionId::AttackPotion)
      .value("SkillPotion", PotionId::SkillPotion)
      .value("PowerPotion", PotionId::PowerPotion)
      .value("ColorlessPotion", PotionId::ColorlessPotion)
      .value("FlexPotion", PotionId::FlexPotion)
      .value("SpeedPotion", PotionId::SpeedPotion)
      .value("BlessingOfTheForge", PotionId::BlessingOfTheForge)
      .value("ElixirPotion", PotionId::ElixirPotion)
      .value("RegenPotion", PotionId::RegenPotion)
      .value("AncientPotion", PotionId::AncientPotion)
      .value("LiquidBronze", PotionId::LiquidBronze)
      .value("GamblersBrew", PotionId::GamblersBrew)
      .value("EssenceOfSteel", PotionId::EssenceOfSteel)
      .value("DuplicationPotion", PotionId::DuplicationPotion)
      .value("DistilledChaos", PotionId::DistilledChaos)
      .value("LiquidMemories", PotionId::LiquidMemories)
      .value("HeartOfIron", PotionId::HeartOfIron)
      .value("CultistPotion", PotionId::CultistPotion)
      .value("FruitJuice", PotionId::FruitJuice)
      .value("SneckoOil", PotionId::SneckoOil)
      .value("FairyPotion", PotionId::FairyPotion)
      .value("SmokeBomb", PotionId::SmokeBomb)
      .value("EntropicBrew", PotionId::EntropicBrew);

  py::enum_<EventId>(m, "EventId")
      .value("BigFish", EventId::BigFish)
      .value("TheCleric", EventId::TheCleric)
      .value("DeadAdventurer", EventId::DeadAdventurer)
      .value("GoldenIdol", EventId::GoldenIdol)
      .value("WingStatue", EventId::WingStatue)
      .value("WorldOfGoop", EventId::WorldOfGoop)
      .value("TheSsssserpent", EventId::TheSsssserpent)
      .value("LivingWall", EventId::LivingWall)
      .value("Mushrooms", EventId::Mushrooms)
      .value("ScrapOoze", EventId::ScrapOoze)
      .value("ShiningLight", EventId::ShiningLight)
      .value("MatchAndKeep", EventId::MatchAndKeep)
      .value("GoldenShrine", EventId::GoldenShrine)
      .value("Transmogrifier", EventId::Transmogrifier)
      .value("Purifier", EventId::Purifier)
      .value("UpgradeShrine", EventId::UpgradeShrine)
      .value("WheelOfChange", EventId::WheelOfChange)
      .value("OminousForge", EventId::OminousForge)
      .value("BonfireSpirits", EventId::BonfireSpirits)
      .value("FaceTrader", EventId::FaceTrader)
      .value("DivineFountain", EventId::DivineFountain)
      .value("Lab", EventId::Lab)
      .value("NoteForYourself", EventId::NoteForYourself)
      .value("WeMeetAgain", EventId::WeMeetAgain)
      .value("WomanInBlue", EventId::WomanInBlue);

  py::enum_<EventOption>(m, "EventOption")
      .value("BigFishBanana", EventOption::BigFishBanana)
      .value("BigFishDonut", EventOption::BigFishDonut)
      .value("BigFishBox", EventOption::BigFishBox)
      .value("ClericHeal", EventOption::ClericHeal)
      .value("ClericPurify", EventOption::ClericPurify)
      .value("ClericLeave", EventOption::ClericLeave)
      .value("DeadAdventurerSearch", EventOption::DeadAdventurerSearch)
      .value("DeadAdventurerLeave", EventOption::DeadAdventurerLeave)
      .value("GoldenIdolTake", EventOption::GoldenIdolTake)
      .value("GoldenIdolLeave", EventOption::GoldenIdolLeave)
      .value("GoldenIdolOutrun", EventOption::GoldenIdolOutrun)
      .value("GoldenIdolSmash", EventOption::GoldenIdolSmash)
      .value("GoldenIdolHide", EventOption::GoldenIdolHide)
      .value("WingStatuePray", EventOption::WingStatuePray)
      .value("WingStatueDestroy", EventOption::WingStatueDestroy)
      .value("WingStatueLeave", EventOption::WingStatueLeave)
      .value("GoopGather", EventOption::GoopGather)
      .value("GoopLeave", EventOption::GoopLeave)
      .value("SsssserpentAgree", EventOption::SsssserpentAgree)
      .value("SsssserpentDisagree", EventOption::SsssserpentDisagree)
      .value("LivingWallForget", EventOption::LivingWallForget)
      .value("LivingWallChange", EventOption::LivingWallChange)
      .value("LivingWallGrow", EventOption::LivingWallGrow)
      .value("MushroomsStomp", EventOption::MushroomsStomp)
      .value("MushroomsEat", EventOption::MushroomsEat)
      .value("ScrapOozeReachIn", EventOption::ScrapOozeReachIn)
      .value("ScrapOozeLeave", EventOption::ScrapOozeLeave)
      .value("ShiningLightEnter", EventOption::ShiningLightEnter)
      .value("ShiningLightLeave", EventOption::ShiningLightLeave)
      .value("GoldenShrinePray", EventOption::GoldenShrinePray)
      .value("GoldenShrineDesecrate", EventOption::GoldenShrineDesecrate)
      .value("GoldenShrineLeave", EventOption::GoldenShrineLeave)
      .value("TransmogrifierPray", EventOption::TransmogrifierPray)
      .value("TransmogrifierLeave", EventOption::TransmogrifierLeave)
      .value("PurifierPray", EventOption::PurifierPray)
      .value("PurifierLeave", EventOption::PurifierLeave)
      .value("UpgradeShrinePray", EventOption::UpgradeShrinePray)
      .value("UpgradeShrineLeave", EventOption::UpgradeShrineLeave)
      .value("OminousForgeForge", EventOption::OminousForgeForge)
      .value("OminousForgeRummage", EventOption::OminousForgeRummage)
      .value("OminousForgeLeave", EventOption::OminousForgeLeave)
      .value("FaceTraderTouch", EventOption::FaceTraderTouch)
      .value("FaceTraderTrade", EventOption::FaceTraderTrade)
      .value("FaceTraderLeave", EventOption::FaceTraderLeave)
      .value("DivineFountainDrink", EventOption::DivineFountainDrink)
      .value("DivineFountainLeave", EventOption::DivineFountainLeave)
      .value("NoteForYourselfTakeAndGive",
             EventOption::NoteForYourselfTakeAndGive)
      .value("NoteForYourselfIgnore", EventOption::NoteForYourselfIgnore)
      .value("WeMeetAgainGivePotion", EventOption::WeMeetAgainGivePotion)
      .value("WeMeetAgainGiveGold", EventOption::WeMeetAgainGiveGold)
      .value("WeMeetAgainGiveCard", EventOption::WeMeetAgainGiveCard)
      .value("WeMeetAgainAttack", EventOption::WeMeetAgainAttack)
      .value("WomanInBlueBuyOne", EventOption::WomanInBlueBuyOne)
      .value("WomanInBlueBuyTwo", EventOption::WomanInBlueBuyTwo)
      .value("WomanInBlueBuyThree", EventOption::WomanInBlueBuyThree)
      .value("WomanInBlueLeave", EventOption::WomanInBlueLeave);

  py::enum_<DeadAdventurerElite>(m, "DeadAdventurerElite")
      .value("ThreeSentries", DeadAdventurerElite::ThreeSentries)
      .value("GremlinNob", DeadAdventurerElite::GremlinNob)
      .value("Lagavulin", DeadAdventurerElite::Lagavulin);

  py::enum_<NeowBonus>(m, "NeowBonus")
      .value("ThreeCards", NeowBonus::ThreeCards)
      .value("OneRandomRareCard", NeowBonus::OneRandomRareCard)
      .value("RemoveCard", NeowBonus::RemoveCard)
      .value("UpgradeCard", NeowBonus::UpgradeCard)
      .value("TransformCard", NeowBonus::TransformCard)
      .value("RandomColorless", NeowBonus::RandomColorless)
      .value("ThreePotions", NeowBonus::ThreePotions)
      .value("RandomCommonRelic", NeowBonus::RandomCommonRelic)
      .value("MaxHp", NeowBonus::MaxHp)
      .value("NeowsLament", NeowBonus::NeowsLament)
      .value("HundredGold", NeowBonus::HundredGold)
      .value("RareColorless", NeowBonus::RareColorless)
      .value("RemoveTwo", NeowBonus::RemoveTwo)
      .value("RareRelic", NeowBonus::RareRelic)
      .value("ThreeRareCards", NeowBonus::ThreeRareCards)
      .value("TwoFiftyGold", NeowBonus::TwoFiftyGold)
      .value("TransformTwo", NeowBonus::TransformTwo)
      .value("LargeMaxHp", NeowBonus::LargeMaxHp)
      .value("BossRelic", NeowBonus::BossRelic);

  py::enum_<NeowDrawback>(m, "NeowDrawback")
      .value("None", NeowDrawback::None)
      .value("LoseMaxHp", NeowDrawback::LoseMaxHp)
      .value("LoseAllGold", NeowDrawback::LoseAllGold)
      .value("Curse", NeowDrawback::Curse)
      .value("TakeDamage", NeowDrawback::TakeDamage);

  // The buttons' text (run-tui.md §9.3, Q15): "{}" is where the view's
  // bonus_amount or drawback_amount goes.
  m.def(
      "neow_bonus_description",
      [](NeowBonus bonus) {
        return std::string(neow_bonus_description(bonus));
      },
      py::arg("bonus"), "What a Neow bonus's button says.");
  m.def(
      "neow_drawback_description",
      [](NeowDrawback drawback) {
        return std::string(neow_drawback_description(drawback));
      },
      py::arg("drawback"),
      "What a Neow drawback's button says; \"\" for None.");

  py::enum_<RoomType>(m, "RoomType")
      .value("None", RoomType::None)
      .value("Monster", RoomType::Monster)
      .value("Elite", RoomType::Elite)
      .value("Unknown", RoomType::Unknown)
      .value("Rest", RoomType::Rest)
      .value("Shop", RoomType::Shop)
      .value("Treasure", RoomType::Treasure);

  py::enum_<RestOption>(m, "RestOption")
      .value("Rest", RestOption::Rest)
      .value("Smith", RestOption::Smith)
      .value("Lift", RestOption::Lift)
      .value("Toke", RestOption::Toke)
      .value("Dig", RestOption::Dig);

  py::enum_<RestUnusable>(m, "RestUnusable")
      .value("None", RestUnusable::None)
      .value("CoffeeDripper", RestUnusable::CoffeeDripper)
      .value("FusionHammer", RestUnusable::FusionHammer)
      .value("NothingToUpgrade", RestUnusable::NothingToUpgrade)
      .value("GiryaUsedUp", RestUnusable::GiryaUsedUp)
      .value("NothingToRemove", RestUnusable::NothingToRemove);

  // The campfire buttons' text (run-tui.md §9.5, Q22): "{}" is Rest's
  // heal_amount, or GIRYA_MAX_USES on Lift and on Girya's reason.
  m.def(
      "rest_option_description",
      [](RestOption option) {
        return std::string(rest_option_description(option));
      },
      py::arg("option"), "What a campfire button does.");
  m.def(
      "rest_unusable_description",
      [](RestUnusable reason) {
        return std::string(rest_unusable_description(reason));
      },
      py::arg("reason"), "Why a campfire button is greyed out; \"\" for None.");

  // The event options' buttons (run-tui.md §9.6, Q25): "{}" is amount then
  // amount2, "{potion}" and "{card}" the EventView's offers.
  m.def(
      "event_option_label",
      [](EventOption option) {
        return std::string(event_option_label(option));
      },
      py::arg("option"), "An event option's button name.");
  m.def(
      "event_option_description",
      [](EventOption option) {
        return std::string(event_option_description(option));
      },
      py::arg("option"), "What an event option does.");
  m.def(
      "event_option_locked",
      [](EventOption option) {
        return std::string(event_option_locked(option));
      },
      py::arg("option"),
      "What a greyed event option says; \"\" for one no event greys.");

  py::enum_<ChestSize>(m, "ChestSize")
      .value("Small", ChestSize::Small)
      .value("Medium", ChestSize::Medium)
      .value("Large", ChestSize::Large);

  py::enum_<CardRarity>(m, "CardRarity")
      .value("Common", CardRarity::Common)
      .value("Uncommon", CardRarity::Uncommon)
      .value("Rare", CardRarity::Rare);

  py::enum_<DeckChoiceService>(m, "DeckChoiceService")
      .value("None", DeckChoiceService::None)
      .value("ShopRemoval", DeckChoiceService::ShopRemoval)
      .value("Smith", DeckChoiceService::Smith)
      .value("Toke", DeckChoiceService::Toke);

  py::enum_<RunScreenKind>(m, "RunScreenKind")
      .value("CardReward", RunScreenKind::CardReward)
      .value("Bottle", RunScreenKind::Bottle)
      .value("Remove", RunScreenKind::Remove)
      .value("Transform", RunScreenKind::Transform)
      .value("TransformAndUpgrade", RunScreenKind::TransformAndUpgrade)
      .value("Upgrade", RunScreenKind::Upgrade)
      .value("Offer", RunScreenKind::Offer)
      .value("Store", RunScreenKind::Store)
      .value("Duplicate", RunScreenKind::Duplicate);

  py::enum_<RunScreen>(m, "RunScreen")
      .value("Over", RunScreen::Over)
      .value("Combat", RunScreen::Combat)
      .value("Grid", RunScreen::Grid)
      .value("Reward", RunScreen::Reward)
      .value("Room", RunScreen::Room);

  py::class_<RelicSlotView>(m, "RelicSlotView")
      .def_readonly("id", &RelicSlotView::id)
      .def_readonly("icon", &RelicSlotView::icon)
      .def_readonly("bottled", &RelicSlotView::bottled);

  py::class_<PotionSlotView>(m, "PotionSlotView")
      .def_readonly("id", &PotionSlotView::id)
      .def_readonly("discard_action", &PotionSlotView::discard_action)
      .def_readonly("drink_actions", &PotionSlotView::drink_actions);

  py::class_<HeaderView>(m, "HeaderView")
      .def_readonly("hp", &HeaderView::hp)
      .def_readonly("max_hp", &HeaderView::max_hp)
      .def_readonly("gold", &HeaderView::gold)
      .def_readonly("floor", &HeaderView::floor)
      .def_readonly("final_floor", &HeaderView::final_floor)
      .def_readonly("boss", &HeaderView::boss)
      .def_readonly("potion_slots", &HeaderView::potion_slots)
      .def_readonly("potions", &HeaderView::potions)
      .def_readonly("relics", &HeaderView::relics);

  py::class_<MapNodeView>(m, "MapNodeView")
      .def_readonly("x", &MapNodeView::x)
      .def_readonly("y", &MapNodeView::y)
      .def_readonly("room", &MapNodeView::room)
      .def_readonly("next_columns", &MapNodeView::next_columns)
      .def_readonly("visited", &MapNodeView::visited)
      .def_readonly("action", &MapNodeView::action);

  py::class_<MapView>(m, "MapView")
      .def_readonly("nodes", &MapView::nodes)
      .def_readonly("floor", &MapView::floor)
      .def_readonly("column", &MapView::column)
      .def_readonly("boss", &MapView::boss);

  py::class_<CardOptionView>(m, "CardOptionView")
      .def_readonly("card", &CardOptionView::card)
      .def_readonly("action", &CardOptionView::action);

  py::class_<NeowOptionView>(m, "NeowOptionView")
      .def_readonly("bonus", &NeowOptionView::bonus)
      .def_readonly("drawback", &NeowOptionView::drawback)
      .def_readonly("bonus_amount", &NeowOptionView::bonus_amount)
      .def_readonly("drawback_amount", &NeowOptionView::drawback_amount)
      .def_readonly("action", &NeowOptionView::action);

  py::class_<NeowView>(m, "NeowView")
      .def_readonly("options", &NeowView::options);

  py::class_<PotionOptionView>(m, "PotionOptionView")
      .def_readonly("id", &PotionOptionView::id)
      .def_readonly("action", &PotionOptionView::action);

  py::class_<RewardView>(m, "RewardView")
      .def_readonly("cards", &RewardView::cards)
      .def_readonly("take_max_hp_action", &RewardView::take_max_hp_action)
      .def_readonly("potions", &RewardView::potions)
      .def_readonly("more_card_rewards", &RewardView::more_card_rewards)
      .def_readonly("decline_action", &RewardView::decline_action);

  py::class_<ShopCardView>(m, "ShopCardView")
      .def_readonly("card", &ShopCardView::card)
      .def_readonly("rarity", &ShopCardView::rarity)
      .def_readonly("price", &ShopCardView::price)
      .def_readonly("sold", &ShopCardView::sold)
      .def_readonly("on_sale", &ShopCardView::on_sale)
      .def_readonly("action", &ShopCardView::action)
      .def_readonly("buys_this", &ShopCardView::buys_this);

  py::class_<ShopRelicView>(m, "ShopRelicView")
      .def_readonly("id", &ShopRelicView::id)
      .def_readonly("price", &ShopRelicView::price)
      .def_readonly("sold", &ShopRelicView::sold)
      .def_readonly("action", &ShopRelicView::action);

  py::class_<ShopPotionView>(m, "ShopPotionView")
      .def_readonly("id", &ShopPotionView::id)
      .def_readonly("price", &ShopPotionView::price)
      .def_readonly("sold", &ShopPotionView::sold)
      .def_readonly("action", &ShopPotionView::action)
      .def_readonly("buys_this", &ShopPotionView::buys_this);

  py::class_<ShopView>(m, "ShopView")
      .def_readonly("cards", &ShopView::cards)
      .def_readonly("relics", &ShopView::relics)
      .def_readonly("potions", &ShopView::potions)
      .def_readonly("removal_price", &ShopView::removal_price)
      .def_readonly("removal_used", &ShopView::removal_used)
      .def_readonly("removal_action", &ShopView::removal_action)
      .def_readonly("leave_action", &ShopView::leave_action);

  py::class_<RestOptionView>(m, "RestOptionView")
      .def_readonly("option", &RestOptionView::option)
      .def_readonly("unusable", &RestOptionView::unusable)
      .def_readonly("heal_amount", &RestOptionView::heal_amount)
      .def_readonly("regal_pillow_heal", &RestOptionView::regal_pillow_heal)
      .def_readonly("action", &RestOptionView::action);

  py::class_<RestView>(m, "RestView")
      .def_readonly("options", &RestView::options)
      .def_readonly("leave_action", &RestView::leave_action);

  py::class_<EventOptionView>(m, "EventOptionView")
      .def_readonly("option", &EventOptionView::option)
      .def_readonly("action", &EventOptionView::action)
      .def_readonly("amount", &EventOptionView::amount)
      .def_readonly("amount2", &EventOptionView::amount2);

  py::class_<EventView>(m, "EventView")
      .def_readonly("id", &EventView::id)
      .def_readonly("screen", &EventView::screen)
      .def_readonly("hp_amount", &EventView::hp_amount)
      .def_readonly("hp_amount2", &EventView::hp_amount2)
      .def_readonly("gold_amount", &EventView::gold_amount)
      .def_readonly("attempts", &EventView::attempts)
      .def_readonly("offered_potion", &EventView::offered_potion)
      .def_readonly("offered_card", &EventView::offered_card)
      .def_readonly("elite", &EventView::elite)
      .def_readonly("options", &EventView::options);

  py::class_<ChestView>(m, "ChestView")
      .def_readonly("size", &ChestView::size)
      .def_readonly("open_action", &ChestView::open_action)
      .def_readonly("leave_action", &ChestView::leave_action);

  py::class_<GridView>(m, "GridView")
      .def_readonly("kind", &GridView::kind)
      .def_readonly("relic", &GridView::relic)
      .def_readonly("event", &GridView::event)
      .def_readonly("neow", &GridView::neow)
      .def_readonly("service", &GridView::service)
      .def_readonly("picks", &GridView::picks)
      .def_readonly("staged", &GridView::staged)
      .def_readonly("candidates", &GridView::candidates)
      .def_readonly("cancel_action", &GridView::cancel_action);

  py::class_<DeckCardView>(m, "DeckCardView")
      .def_readonly("card", &DeckCardView::card)
      .def_readonly("bottled", &DeckCardView::bottled);

  py::class_<RunView>(m, "RunView")
      .def_readonly("screen", &RunView::screen)
      .def_readonly("phase", &RunView::phase)
      .def_readonly("outcome", &RunView::outcome)
      .def_readonly("header", &RunView::header)
      .def_readonly("map", &RunView::map)
      .def_readonly("deck", &RunView::deck)
      .def_readonly("neow", &RunView::neow)
      .def_readonly("reward", &RunView::reward)
      .def_readonly("shop", &RunView::shop)
      .def_readonly("rest", &RunView::rest)
      .def_readonly("event", &RunView::event)
      .def_readonly("chest", &RunView::chest)
      .def_readonly("grid", &RunView::grid)
      .def_readonly("room_event", &RunView::room_event);

  m.def(
      "relic_name", [](RelicId id) { return std::string(relic_name(id)); },
      py::arg("relic_id"));
  m.def(
      "potion_name", [](PotionId id) { return std::string(potion_name(id)); },
      py::arg("potion_id"));
  m.def(
      "event_name", [](EventId id) { return std::string(event_name(id)); },
      py::arg("event_id"));

  py::class_<RunEnv>(m, "RunEnv")
      .def(py::init([](float floor_reward_coeff, float hp_reward_coeff,
                       float gamma, float win_reward, float loss_reward,
                       int step_cap) {
             RunRewardConfig reward;
             reward.floor_coeff = floor_reward_coeff;
             reward.hp_coeff = hp_reward_coeff;
             reward.gamma = gamma;
             reward.win_reward = win_reward;
             reward.loss_reward = loss_reward;
             return RunEnv(reward, step_cap);
           }),
           py::arg("floor_reward_coeff") = RunRewardConfig{}.floor_coeff,
           py::arg("hp_reward_coeff") = RunRewardConfig{}.hp_coeff,
           py::arg("gamma") = RunRewardConfig{}.gamma,
           py::arg("win_reward") = RunRewardConfig{}.win_reward,
           py::arg("loss_reward") = RunRewardConfig{}.loss_reward,
           py::arg("step_cap") = RunEnv::kDefaultStepCap,
           "A run as one episode (run-env.md §5). gamma must equal the "
           "learner's (run-reward.md §5).")
      .def_readonly_static("OBS_SIZE", &RunEnv::kObsSize)
      .def_readonly_static("NUM_ACTIONS", &RunEnv::kNumActions)
      .def_readonly_static("DEFAULT_STEP_CAP", &RunEnv::kDefaultStepCap)
      .def_readonly_static("HP_REF", &RunEnv::kHpRef)
      // Every run-only block's offset (run_obs.h): published so Python never
      // re-derives one. The prefix's are CombatEnv's.
      .def_readonly_static("PREFIX_SIZE", &RunObs::kPrefixSize)
      .def_readonly_static("CHOICE_INDEX", &RunObs::kChoiceIndex)
      .def_readonly_static("PHASE_INDEX", &RunObs::kPhaseIndex)
      .def_readonly_static("SCALARS_INDEX", &RunObs::kScalarsIndex)
      .def_readonly_static("EVENT_PARAMS_INDEX", &RunObs::kEventParamsIndex)
      .def_readonly_static("MASTER_DECK_INDEX", &RunObs::kMasterDeckIndex)
      .def_readonly_static("BOTTLED_INDEX", &RunObs::kBottledIndex)
      .def_readonly_static("MAP_TYPES_INDEX", &RunObs::kMapTypesIndex)
      .def_readonly_static("MAP_EDGES_INDEX", &RunObs::kMapEdgesIndex)
      .def_readonly_static("MAP_VISITED_INDEX", &RunObs::kMapVisitedIndex)
      .def_readonly_static("MAP_COLUMN_INDEX", &RunObs::kMapColumnIndex)
      .def_readonly_static("EVENT_INDEX", &RunObs::kEventIndex)
      .def_readonly_static("EVENT_OPTIONS_INDEX", &RunObs::kEventOptionsIndex)
      .def_readonly_static("QUEUED_REWARDS_INDEX", &RunObs::kQueuedRewardsIndex)
      .def_readonly_static("SHOP_CARDS_INDEX", &RunObs::kShopCardsIndex)
      .def_readonly_static("SHOP_RELICS_INDEX", &RunObs::kShopRelicsIndex)
      .def_readonly_static("SHOP_POTIONS_INDEX", &RunObs::kShopPotionsIndex)
      .def_readonly_static("POTION_REWARDS_INDEX", &RunObs::kPotionRewardsIndex)
      .def_readonly_static("NEOW_INDEX", &RunObs::kNeowIndex)
      .def_readonly_static("CHEST_INDEX", &RunObs::kChestIndex)
      .def_readonly_static("BOSS_INDEX", &RunObs::kBossIndex)
      .def(
          "reset",
          [](RunEnv& self, uint64_t seed) {
            self.reset(seed);
            return py::make_tuple(run_obs_view(self), make_run_info(self));
          },
          py::arg("seed"), "Start a run at Neow. Returns (obs, info).")
      .def(
          "step",
          [](RunEnv& self, int action) {
            self.step(action);
            return py::make_tuple(run_obs_view(self), self.reward(),
                                  self.terminated(), self.truncated(),
                                  make_run_info(self));
          },
          py::arg("action"),
          "Apply an action. Returns (obs, reward, terminated, truncated, info).")
      .def("action_mask", &run_mask_view,
           "Boolean mask of legal actions (length NUM_ACTIONS).")
      .def("obs", &run_obs_view,
           "The current observation as a zero-copy numpy view.")
      .def("clone", &RunEnv::clone, "Deep copy of the env (for MCTS).")
      // What the TUI draws (run-tui.md §4.1), and the run's fight through
      // CombatEnv's accessors (§4.3). The fight accessors raise RuntimeError
      // when the run is not in a fight.
      .def("view", &RunEnv::view)
      .def("state_piles", &RunEnv::state_piles)
      .def("fight_view", &RunEnv::fight_view)
      .def("choice_view", &RunEnv::choice_view)
      .def("enemy_max_hps", &RunEnv::enemy_max_hps)
      .def("enemy_kinds", &RunEnv::enemy_kinds)
      .def("effective_cost", &RunEnv::effective_cost, py::arg("card_id"))
      .def("play_action", &RunEnv::play_action, py::arg("hand_index"),
           py::arg("target"))
      .def("choice_action", &RunEnv::choice_action, py::arg("option_index"))
      .def_property_readonly("turn_number", &RunEnv::turn_number)
      .def_property_readonly("reward", &RunEnv::reward)
      .def_property_readonly("raw_reward", &RunEnv::raw_reward)
      .def_property_readonly("terminated", &RunEnv::terminated)
      .def_property_readonly("truncated", &RunEnv::truncated)
      .def_property_readonly("truncations", &RunEnv::truncations)
      .def_property_readonly("steps", &RunEnv::steps)
      .def_property_readonly("step_cap", &RunEnv::step_cap)
      .def_property_readonly("run_seed",
                             [](const RunEnv& e) { return e.state().run_seed; })
      .def_property_readonly("phase", [](const RunEnv& e) { return e.state().phase; })
      .def_property_readonly("floor", [](const RunEnv& e) { return e.state().floor; })
      .def_property_readonly("outcome", [](const RunEnv& e) { return e.state().outcome; })
      .def_property_readonly("boss", [](const RunEnv& e) { return e.state().boss; });

  // A run at Neow whose slot for `bonus` offers exactly that blessing, for
  // tests that need a known screen after Neow (a card reward, a deck grid, a
  // known change). Built rather than rolled: which blessings a seed rolls is
  // a draw (CLAUDE.md, no test may depend on one). Only a blessing the game
  // can offer is built: the drawback is slot 2's alone, and must not be one
  // that rules the bonus out (neow_bonus_options).
  m.def(
      "neow_fixture_run_env",
      [](uint64_t seed, NeowBonus bonus, NeowDrawback drawback) {
        const int slot = neow_slot(bonus);
        if ((slot == 2) != (drawback != NeowDrawback::None)) {
          throw std::invalid_argument(
              "only slot 2's blessings have a drawback");
        }
        const std::vector<NeowBonus> offered =
            neow_bonus_options(slot, drawback);
        if (std::find(offered.begin(), offered.end(), bonus) == offered.end()) {
          throw std::invalid_argument("the drawback rules this bonus out");
        }
        RunState run = RunState::start(seed);
        run.neow_blessings[slot] = NeowBlessing{bonus, drawback};
        return RunEnv(std::move(run));
      },
      py::arg("seed"), py::arg("bonus"),
      py::arg("drawback") = NeowDrawback::None,
      "A RunEnv at Neow offering (bonus, drawback) in its slot. For tests.");

  // A run standing in a shop, a rest site or a treasure room (run-tui.md
  // §9.5), for the TUI's tests: Neow is skipped, the relics are obtained and
  // the gold and HP set, and then the run walks onto floor 1's first room, as
  // choose_path does, but enters `room` whatever the map put there. The
  // relics come first so they act on entry: Cursed Key keeps the chest
  // closed, Meal Ticket heals in a shop.
  m.def(
      "room_fixture_run_env",
      [](uint64_t seed, RoomType room, const std::vector<RelicId>& relics,
         std::optional<int> gold, std::optional<int> hp) {
        if (room != RoomType::Shop && room != RoomType::Rest &&
            room != RoomType::Treasure) {
          throw std::invalid_argument(
              "a shop, a rest site or a treasure room only");
        }
        RunState run = RunState::start(seed);
        run.neow_blessings.clear();
        run.phase = Phase::Map;
        for (RelicId id : relics) {
          if (!run.obtain_relic(id)) {
            throw std::invalid_argument("a relic listed twice");
          }
        }
        if (gold) {
          if (*gold < 0) throw std::invalid_argument("gold below 0");
          run.gold = *gold;
        }
        if (hp) {
          if (*hp < 1 || *hp > run.max_hp) {
            throw std::invalid_argument("HP outside 1 to Max HP");
          }
          run.hp = *hp;
        }
        const int column = run.available_paths().front();
        ++run.floor;
        run.column = column;
        run.path.push_back(column);
        run.enter_room(room);
        return RunEnv(std::move(run));
      },
      py::arg("seed"), py::arg("room"),
      py::arg("relics") = std::vector<RelicId>{},
      py::arg("gold") = std::nullopt, py::arg("hp") = std::nullopt,
      "A RunEnv standing in a shop, rest site or treasure room, with the "
      "relics obtained and the gold and HP set first. For tests.");

  m.def(
      "event_fixture_run_env",
      [](uint64_t seed, EventId event, const std::vector<RelicId>& relics,
         const std::vector<CardId>& cards, const std::vector<PotionId>& potions,
         std::optional<int> gold, std::optional<int> hp, int floor) {
        if (floor < 1 || floor > kMapHeight) {
          throw std::invalid_argument("floor outside 1 to 15");
        }
        RunState run = RunState::start(seed);
        run.neow_blessings.clear();
        run.phase = Phase::Map;
        for (RelicId id : relics) {
          if (!run.obtain_relic(id)) {
            throw std::invalid_argument("a relic listed twice");
          }
        }
        // As obtained, so a held Egg upgrades them, but past Omamori, which
        // would otherwise take a curse the test asked for.
        for (CardId id : cards) run.add_card_past_omamori(Card{id});
        for (PotionId id : potions) {
          if (!run.obtain_potion(id)) {
            throw std::invalid_argument("more potions than slots");
          }
        }
        if (gold) {
          if (*gold < 0) throw std::invalid_argument("gold below 0");
          run.gold = *gold;
        }
        if (hp) {
          if (*hp < 1 || *hp > run.max_hp) {
            throw std::invalid_argument("HP outside 1 to Max HP");
          }
          run.hp = *hp;
        }
        // Up the map's edges without entering a room, so the path is real.
        for (int f = 0; f < floor; ++f) {
          const int column = run.available_paths().front();
          ++run.floor;
          run.column = column;
          run.path.push_back(column);
        }
        if (!event_gate_passes(event, run)) {
          throw std::invalid_argument("the game would not offer this event");
        }
        // enter_room would draw the event; this is its `?` branch with the
        // event given. Room-entry relics do not fire.
        run.current_room = RoomType::Unknown;
        run.begin_event(event);
        return RunEnv(std::move(run));
      },
      py::arg("seed"), py::arg("event"),
      py::arg("relics") = std::vector<RelicId>{},
      py::arg("cards") = std::vector<CardId>{},
      py::arg("potions") = std::vector<PotionId>{},
      py::arg("gold") = std::nullopt, py::arg("hp") = std::nullopt,
      py::arg("floor") = 1,
      "A RunEnv in `event`'s room on `floor`, as begin_event leaves it, with "
      "the relics, cards and potions obtained and the gold and HP set first. "
      "Refuses an event whose gate the run does not pass. For tests.");
}
