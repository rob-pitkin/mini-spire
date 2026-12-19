// Pybind11 bindings for the minispire C++ engine.
//
// Exposes CombatEnv with zero-copy numpy views over the env's internal
// observation and action-mask buffers. The buffers are stable for the
// env's lifetime (per CombatEnv's design); the keep_alive parent on each
// array ensures Python won't garbage-collect the env while a view exists.

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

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
      [](uint32_t seed) { return CombatEnv(start_v1_combat(seed)); },
      py::arg("seed") = 0,
      "A CombatEnv wrapping the canonical deterministic single Jaw Worm fight "
      "(fixed, not sampled). For tests/debugging that need one known enemy.");

  // The same fight with a second Jaw Worm, for tests that need two living
  // enemies. Built rather than sampled: which encounter a seed draws differs
  // between standard libraries (ROB-100), so no test may search for one.
  m.def(
      "two_enemy_fixture_env",
      [](uint32_t seed) {
        CombatState state = start_v1_combat(seed);
        std::mt19937 rng(seed);
        state.enemies.push_back(make_jaw_worm(rng));
        return CombatEnv(std::move(state));
      },
      py::arg("seed") = 0,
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
      .def_property_readonly("reward", &RunEnv::reward)
      .def_property_readonly("raw_reward", &RunEnv::raw_reward)
      .def_property_readonly("terminated", &RunEnv::terminated)
      .def_property_readonly("truncated", &RunEnv::truncated)
      .def_property_readonly("truncations", &RunEnv::truncations)
      .def_property_readonly("steps", &RunEnv::steps)
      .def_property_readonly("step_cap", &RunEnv::step_cap)
      .def_property_readonly("phase", [](const RunEnv& e) { return e.state().phase; })
      .def_property_readonly("floor", [](const RunEnv& e) { return e.state().floor; })
      .def_property_readonly("outcome", [](const RunEnv& e) { return e.state().outcome; })
      .def_property_readonly("boss", [](const RunEnv& e) { return e.state().boss; });
}
