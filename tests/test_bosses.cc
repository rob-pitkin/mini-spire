// The Act 1 bosses (docs/design/bosses.md): step 1, the run's boss and the
// Slime Boss.
//
// Each test builds the fight or state it checks. Which boss a seed draws is a
// random draw, so the run tests set the boss rather than rely on one; the one
// test of the draw compares it with a replay of its stream (CLAUDE.md, rule 3).

#include <gtest/gtest.h>

#include <algorithm>
#include <random>

#include "action.h"
#include "combat_env.h"
#include "encounter.h"
#include "enemy.h"
#include "run_env.h"
#include "run_obs.h"
#include "run_state.h"
#include "test_helpers.h"
#include "turn_loop.h"

namespace minispire {
namespace {

CombatState against(Enemy boss) {
  CombatState s = minispire::testing::make_minimal_state(0);
  s.enemies = {std::move(boss)};
  s.is_boss = true;
  s.character.max_hp = 500;  // survives every Slam the tests sit through
  s.character.hp = 500;
  return s;
}

int count_in(const std::vector<Card>& pile, CardId id) {
  return static_cast<int>(std::count_if(pile.begin(), pile.end(),
                                        [id](const Card& c) { return c.card_id == id; }));
}

const TriggeredEffect* split_trigger(const Enemy& e) {
  for (const TriggeredEffect& t : e.triggered_effects) {
    if (t.trigger == Trigger::HpAtOrBelow && t.move == MoveName::Split) return &t;
  }
  return nullptr;
}

// ------------------------------------------------------------- Slime Boss

TEST(SlimeBoss, IsTheA0Boss) {
  std::mt19937 rng(1);
  const Enemy e = make_slime_boss(rng);
  EXPECT_EQ(e.kind, EnemyKind::SlimeBoss);
  EXPECT_EQ(e.max_hp, 140);
  EXPECT_EQ(e.hp, 140);
  EXPECT_EQ(*e.last_move, MoveName::GoopSpray) << "turn 1 is Goop Spray";
  EXPECT_EQ(e.moves.at(MoveName::Slam).damage, 35);
  ASSERT_NE(split_trigger(e), nullptr);
  EXPECT_EQ(split_trigger(e)->param, 70);
  ASSERT_EQ(e.split_children.size(), 2u);
  EXPECT_EQ(e.split_children[0].kind, EnemyKind::SpikeSlimeL) << "spawned first";
  EXPECT_EQ(e.split_children[1].kind, EnemyKind::AcidSlimeL);
}

// Goop Spray, Preparing, Slam, Goop Spray: a fixed cycle.
TEST(SlimeBoss, CyclesGoopSprayPreparingSlam) {
  std::mt19937 rng(2);
  CombatState s = against(make_slime_boss(rng));
  const MoveName expected[] = {MoveName::GoopSpray, MoveName::Preparing,
                               MoveName::Slam, MoveName::GoopSpray,
                               MoveName::Preparing, MoveName::Slam};
  for (MoveName move : expected) {
    ASSERT_EQ(*s.enemies[0].last_move, move);
    ASSERT_TRUE(apply_action(s, kEndTurnAction));
  }
}

TEST(SlimeBoss, GoopSprayAddsThreeSlimedToTheDiscardPile) {
  std::mt19937 rng(3);
  CombatState s = against(make_slime_boss(rng));
  s.current_hand.clear();
  const int before = count_in(s.discard_pile, CardId::Slimed);
  ASSERT_TRUE(apply_action(s, kEndTurnAction));
  EXPECT_EQ(count_in(s.discard_pile, CardId::Slimed) +
                count_in(s.draw_pile, CardId::Slimed) +
                count_in(s.current_hand, CardId::Slimed),
            before + 3);
}

TEST(SlimeBoss, AHitToHalfHpInterruptsTheIntentToSplit) {
  std::mt19937 rng(4);
  Enemy boss = make_slime_boss(rng);
  boss.hp = 75;
  CombatState s = against(std::move(boss));
  s.current_hand = {Card{CardId::Bash}};  // 8: 75 -> 67, at or below 70
  s.character.energy = 3;
  ASSERT_TRUE(apply_action(s, encode_action(ActionBlock::Combat,
                                            static_cast<int>(CardId::Bash), 0, 2)));
  ASSERT_EQ(s.enemies[0].hp, 67);
  EXPECT_EQ(*s.enemies[0].last_move, MoveName::Split);
}

// The two Large slimes take the boss's HP as current and max, and split again
// at half of THAT (StS's constructor sets the HP; damage() compares against
// maxHealth / 2). Their own rolled HP set the threshold before.
TEST(SlimeBoss, ItsSlimesTakeItsHpAndSplitAtHalfOfIt) {
  std::mt19937 rng(5);
  Enemy boss = make_slime_boss(rng);
  boss.hp = 61;
  boss.last_move = MoveName::Split;
  CombatState s = against(std::move(boss));
  ASSERT_TRUE(apply_action(s, kEndTurnAction));

  std::vector<const Enemy*> living;
  for (const Enemy& e : s.enemies) if (e.hp > 0) living.push_back(&e);
  ASSERT_EQ(living.size(), 2u);
  EXPECT_EQ(living[0]->kind, EnemyKind::SpikeSlimeL);
  EXPECT_EQ(living[1]->kind, EnemyKind::AcidSlimeL);
  for (const Enemy* e : living) {
    EXPECT_EQ(e->hp, 61);
    EXPECT_EQ(e->max_hp, 61);
    ASSERT_NE(split_trigger(*e), nullptr);
    EXPECT_EQ(split_trigger(*e)->param, 30) << "half of 61, not of its rolled HP";
  }
  EXPECT_EQ(s.outcome, Outcome::InProgress);
}

// -------------------------------------------------------------- Hexaghost

// End the player's turn, so the enemy acts. The hand is discarded as usual,
// so a Burn drawn into it stays in the fight.
void enemy_turn(CombatState& s) { ASSERT_TRUE(apply_action(s, kEndTurnAction)); }

int count_everywhere(const CombatState& s, CardId id) {
  return count_in(s.draw_pile, id) + count_in(s.discard_pile, id) +
         count_in(s.current_hand, id);
}

TEST(Hexaghost, IsTheA0Boss) {
  std::mt19937 rng(1);
  const Enemy e = make_hexaghost(rng);
  EXPECT_EQ(e.kind, EnemyKind::Hexaghost);
  EXPECT_EQ(e.max_hp, 250);
  EXPECT_EQ(*e.last_move, MoveName::HexActivate);
  EXPECT_EQ(e.moves.at(MoveName::HexActivate).damage, 0) << "Activate does nothing";
}

// Activate, Divider, then Sear, Tackle, Sear, Inflame, Tackle, Sear, Inferno,
// and the loop again.
TEST(Hexaghost, ActivateDividerThenItsSevenMoveLoop) {
  std::mt19937 rng(2);
  CombatState s = against(make_hexaghost(rng));
  const MoveName expected[] = {
      MoveName::HexActivate, MoveName::Divider,    MoveName::Sear1,
      MoveName::HexTackle1,  MoveName::Sear2,      MoveName::Inflame,
      MoveName::HexTackle2,  MoveName::Sear3,      MoveName::Inferno,
      MoveName::Sear1};
  for (MoveName move : expected) {
    ASSERT_EQ(*s.enemies[0].last_move, move);
    enemy_turn(s);
  }
}

// Divider's damage per hit is the player's HP when Activate resolves, / 12
// + 1, hit six times.
TEST(Hexaghost, DividerIsSetFromTheHpAtActivateAndHitsSixTimes) {
  std::mt19937 rng(3);
  CombatState s = against(make_hexaghost(rng));
  s.character.max_hp = 100;
  s.character.hp = 50;
  enemy_turn(s);  // Activate
  ASSERT_EQ(*s.enemies[0].last_move, MoveName::Divider);
  EXPECT_EQ(s.enemies[0].moves.at(MoveName::Divider).damage, 50 / 12 + 1);
  s.character.hp = 90;  // HP changing now does not move it
  enemy_turn(s);        // Divider: 6 x 5
  EXPECT_EQ(s.character.hp, 90 - 6 * 5);
}

// Each hit is its own DamageAction: Strength adds to every hit, and the
// player's Vulnerable rounds down per hit, so 2 hits of 7 under Vulnerable
// are 2 x 10, not 21.
TEST(Hexaghost, EveryHitOfAMultiHitIsComputedOnItsOwn) {
  std::mt19937 rng(4);
  Enemy hex = make_hexaghost(rng);
  hex.powers[Power::Strength] = 2;
  hex.last_move = MoveName::HexTackle1;
  CombatState s = against(std::move(hex));
  s.character.debuffs[Debuff::Vulnerable] = 3;
  const int hp = s.character.hp;
  enemy_turn(s);
  EXPECT_EQ(hp - s.character.hp, 2 * 10);
}

TEST(Hexaghost, InflameGivesTwelveBlockAndTwoStrength) {
  std::mt19937 rng(9);
  Enemy hex = make_hexaghost(rng);
  hex.last_move = MoveName::Inflame;
  CombatState s = against(std::move(hex));
  enemy_turn(s);
  EXPECT_EQ(s.enemies[0].current_block, 12);
  EXPECT_EQ(s.enemies[0].powers[Power::Strength], 2);
}

TEST(Hexaghost, SearHitsForSixAndAddsABurn) {
  std::mt19937 rng(5);
  Enemy hex = make_hexaghost(rng);
  hex.last_move = MoveName::Sear1;
  CombatState s = against(std::move(hex));
  const int hp = s.character.hp;
  const int burns = count_everywhere(s, CardId::Burn);
  enemy_turn(s);
  EXPECT_EQ(hp - s.character.hp, 6);
  EXPECT_EQ(count_everywhere(s, CardId::Burn), burns + 1);
}

// BurnIncreaseAction: the draw and discard piles' Burns become Burn+, three
// Burn+ are added, an exhausted Burn is untouched, and later Sears add Burn+.
TEST(Hexaghost, InfernoUpgradesTheBurnsAndLaterSearsAddBurnPlus) {
  std::mt19937 rng(6);
  Enemy hex = make_hexaghost(rng);
  hex.last_move = MoveName::Inferno;
  CombatState s = against(std::move(hex));
  s.draw_pile.push_back(Card{CardId::Burn});
  s.discard_pile.push_back(Card{CardId::Burn});
  s.exhaust_pile.push_back(Card{CardId::Burn});
  enemy_turn(s);
  EXPECT_EQ(count_everywhere(s, CardId::Burn), 0);
  EXPECT_EQ(count_everywhere(s, CardId::BurnPlus), 2 + 3);
  EXPECT_EQ(count_in(s.exhaust_pile, CardId::Burn), 1);

  ASSERT_EQ(*s.enemies[0].last_move, MoveName::Sear1);
  enemy_turn(s);
  EXPECT_EQ(count_everywhere(s, CardId::BurnPlus), 2 + 3 + 1);
  EXPECT_EQ(count_everywhere(s, CardId::Burn), 0);
}

// The same fight with a Burn+ in hand loses 2 more HP than with a Burn: 4
// against 2 (Burn.upgrade, upgradeMagicNumber(2)). Comparing the two cancels
// whatever the enemy does that turn.
TEST(Hexaghost, BurnPlusDealsFourAtTheEndOfTheTurn) {
  auto hp_lost_holding = [](CardId card) {
    CombatState s = minispire::testing::make_minimal_state(0);
    s.current_hand = {Card{card}};
    const int hp = s.character.hp;
    EXPECT_TRUE(apply_action(s, kEndTurnAction));
    return hp - s.character.hp;
  };
  EXPECT_EQ(hp_lost_holding(CardId::BurnPlus) - hp_lost_holding(CardId::Burn), 2);
  EXPECT_EQ(CARD_DATABASE.at(CardId::BurnPlus).end_of_turn_damage_in_hand, 4);
}

TEST(Hexaghost, NothingButInfernoUpgradesABurn) {
  EXPECT_FALSE(is_upgradable(CardId::Burn));
  EXPECT_FALSE(is_upgradable(CardId::BurnPlus));
}

// A revive mid-attack takes the rest of the hits, as StS's queued
// DamageActions keep coming.
TEST(Hexaghost, ARevivedPlayerTakesTheRestOfTheHits) {
  std::mt19937 rng(7);
  Enemy hex = make_hexaghost(rng);
  hex.last_move = MoveName::HexTackle1;  // 5 x 2
  CombatState s = against(std::move(hex));
  s.character.max_hp = 100;
  s.character.hp = 3;
  s.relics = {HeldRelic{RelicId::LizardTail, 0}};
  enemy_turn(s);
  EXPECT_EQ(s.outcome, Outcome::InProgress);
  EXPECT_EQ(s.character.hp, 50 - 5) << "revived to half, then the second hit";
}

// The intent shows the hit count (bosses.md §5), and Inferno reads as a
// debuff although it adds no card list.
TEST(Hexaghost, TheIntentShowsItsHitCount) {
  std::mt19937 rng(8);
  CombatState s = against(make_hexaghost(rng));
  s.character.max_hp = 100;
  s.character.hp = 60;
  enemy_turn(s);  // Activate -> Divider, 6 x 6
  std::vector<float> o(CombatEnv::kObsSize);
  CombatEnv::write_obs(s, o.data());
  const int intent = CombatEnv::kPlayerObsSize + 3 + CombatEnv::kEnemyStatusSize;
  EXPECT_EQ(o[intent + 0], 1.0f);  // attacking
  EXPECT_EQ(o[intent + 1], 6.0f);  // per hit
  EXPECT_EQ(o[intent + 7], 6.0f);  // hits

  s.enemies[0].last_move = MoveName::Inferno;
  CombatEnv::write_obs(s, o.data());
  EXPECT_EQ(o[intent + 4], 1.0f) << "debuff";
  EXPECT_EQ(o[intent + 7], 6.0f);
}

TEST(Hexaghost, IsARunsBoss) {
  RunState run = RunState::start(1);
  run.neow_blessings.clear();
  run.phase = Phase::Map;
  run.boss = BossId::Hexaghost;
  run.floor = kMapHeight;
  run.enter_boss_room();
  ASSERT_EQ(run.combat.enemies.size(), 1u);
  EXPECT_EQ(run.combat.enemies[0].kind, EnemyKind::Hexaghost);
}

// ----------------------------------------- retaliation between the hits (#73)

// Flame Barrier and Thorns are StS's addToTop: each lands before the
// attacker's next hit. Hexaghost at 9 HP dies to the third hit's retaliation
// (2 + 2 a hit), so the player takes 3 of Divider's 6 hits. Both powers are
// used, so either one queued at the back changes the count.
TEST(Retaliation, LandsBeforeTheAttackersNextHit) {
  std::mt19937 rng(10);
  Enemy hex = make_hexaghost(rng);
  hex.moves.at(MoveName::Divider).damage = 6;
  hex.last_move = MoveName::Divider;
  hex.hp = 9;
  CombatState s = against(std::move(hex));
  s.character.powers[Power::FlameBarrier] = 2;
  s.character.powers[Power::Thorns] = 2;
  const int hp = s.character.hp;
  enemy_turn(s);
  EXPECT_EQ(s.outcome, Outcome::Won);
  EXPECT_EQ(hp - s.character.hp, 3 * 6);
}

// DamageAction drops a dying owner's damage. With a second enemy the fight
// goes on, so it is the attacker's death, not the end of the fight, that
// stops Divider's last three hits.
TEST(Retaliation, ADeadAttackersRemainingHitsDoNotLand) {
  std::mt19937 rng(11);
  Enemy hex = make_hexaghost(rng);
  hex.moves.at(MoveName::Divider).damage = 6;
  hex.last_move = MoveName::Divider;
  hex.hp = 9;
  Enemy worm = make_jaw_worm(rng);
  worm.last_move = MoveName::Bellow;  // no attack, so no damage of its own
  CombatState s = against(std::move(hex));
  s.enemies.push_back(std::move(worm));
  s.character.powers[Power::FlameBarrier] = 4;
  const int hp = s.character.hp;
  enemy_turn(s);
  EXPECT_EQ(s.outcome, Outcome::InProgress);
  EXPECT_EQ(s.enemies[0].hp, 0);
  EXPECT_EQ(hp - s.character.hp, 3 * 6);
}

// ----------------------------------------------------------- The Guardian

void play(CombatState& s, CardId card, int cost = 1) {
  s.current_hand.push_back(Card{card});
  s.character.energy = 3;
  ASSERT_TRUE(apply_action(
      s, encode_action(ActionBlock::Combat, static_cast<int>(card), 0, cost)));
}

// A Guardian that has just switched to defensive mode once.
Enemy closed_guardian(std::mt19937& rng) {
  Enemy g = make_the_guardian(rng);
  g.powers.erase(Power::ModeShift);
  g.mode_shift_threshold = 40;
  g.guardian_open = false;
  g.last_move = MoveName::CloseUp;
  return g;
}

TEST(TheGuardian, IsTheA0Boss) {
  std::mt19937 rng(20);
  const Enemy g = make_the_guardian(rng);
  EXPECT_EQ(g.kind, EnemyKind::TheGuardian);
  EXPECT_EQ(g.max_hp, 240);
  EXPECT_EQ(get_status(g.powers, Power::ModeShift), 30);
  EXPECT_EQ(g.mode_shift_threshold, 30);
  EXPECT_TRUE(g.guardian_open);
  EXPECT_EQ(*g.last_move, MoveName::ChargingUp);
}

TEST(TheGuardian, ItsOffensiveLoop) {
  std::mt19937 rng(21);
  CombatState s = against(make_the_guardian(rng));
  const MoveName expected[] = {MoveName::ChargingUp, MoveName::FierceBash,
                               MoveName::VentSteam, MoveName::Whirlwind,
                               MoveName::ChargingUp};
  for (MoveName move : expected) {
    ASSERT_EQ(*s.enemies[0].last_move, move);
    enemy_turn(s);
  }
}

TEST(TheGuardian, ItsOffensiveMoves) {
  auto after = [](MoveName move) {
    std::mt19937 rng(22);
    Enemy g = make_the_guardian(rng);
    g.last_move = move;
    CombatState s = against(std::move(g));
    enemy_turn(s);
    return s;
  };
  EXPECT_EQ(after(MoveName::ChargingUp).enemies[0].current_block, 9);
  EXPECT_EQ(500 - after(MoveName::FierceBash).character.hp, 32);
  const CombatState vent = after(MoveName::VentSteam);
  EXPECT_EQ(get_status(vent.character.debuffs, Debuff::Weak), 2);
  EXPECT_EQ(get_status(vent.character.debuffs, Debuff::Vulnerable), 2);
  EXPECT_EQ(500 - after(MoveName::Whirlwind).character.hp, 4 * 5);
}

// HP lost while open counts against Mode Shift; blocked damage loses no HP.
TEST(TheGuardian, HpItLosesCountsDownModeShiftAndBlockedDamageDoesNot) {
  std::mt19937 rng(23);
  CombatState s = against(make_the_guardian(rng));
  play(s, CardId::Strike);
  EXPECT_EQ(get_status(s.enemies[0].powers, Power::ModeShift), 30 - 6);
  EXPECT_EQ(s.enemies[0].mode_shift_damage, 6);

  s.enemies[0].current_block = 10;
  play(s, CardId::Strike);
  EXPECT_EQ(get_status(s.enemies[0].powers, Power::ModeShift), 30 - 6);
}

// At 30 HP lost: Mode Shift gone, 20 block, the threshold 40, intent Close Up.
TEST(TheGuardian, ThirtyHpLostSwitchesItToDefensiveMode) {
  std::mt19937 rng(24);
  CombatState s = against(make_the_guardian(rng));
  s.enemies[0].mode_shift_damage = 26;
  s.enemies[0].powers[Power::ModeShift] = 4;
  play(s, CardId::Strike);
  const Enemy& g = s.enemies[0];
  EXPECT_EQ(g.powers.count(Power::ModeShift), 0u);
  EXPECT_EQ(g.current_block, 20);
  EXPECT_EQ(g.mode_shift_threshold, 40);
  EXPECT_FALSE(g.guardian_open);
  EXPECT_EQ(*g.last_move, MoveName::CloseUp);
}

// The switch is queued at the back: Twin Strike's second hit lands on HP
// before the 20 block arrives. Once triggered nothing more counts.
TEST(TheGuardian, TheSwitchWaitsForTheRestOfTheCard) {
  std::mt19937 rng(25);
  CombatState s = against(make_the_guardian(rng));
  s.enemies[0].mode_shift_damage = 27;
  play(s, CardId::TwinStrike);
  EXPECT_EQ(s.enemies[0].hp, 240 - 2 * 5);
  EXPECT_EQ(s.enemies[0].current_block, 20);
  EXPECT_EQ(s.enemies[0].mode_shift_damage, 0);
}

TEST(TheGuardian, NothingCountsWhileItIsClosed) {
  std::mt19937 rng(26);
  CombatState s = against(closed_guardian(rng));
  play(s, CardId::Strike);
  EXPECT_EQ(s.enemies[0].mode_shift_damage, 0);
  EXPECT_EQ(*s.enemies[0].last_move, MoveName::CloseUp);
}

// Close Up, Roll Attack, Twin Slam, then the offensive loop from Whirlwind.
TEST(TheGuardian, ItsDefensiveModeThenWhirlwind) {
  std::mt19937 rng(27);
  CombatState s = against(closed_guardian(rng));
  enemy_turn(s);  // Close Up
  EXPECT_EQ(get_status(s.enemies[0].powers, Power::SharpHide), 3);
  ASSERT_EQ(*s.enemies[0].last_move, MoveName::RollAttack);
  int hp = s.character.hp;
  enemy_turn(s);
  EXPECT_EQ(hp - s.character.hp, 9);
  ASSERT_EQ(*s.enemies[0].last_move, MoveName::TwinSlam);
  hp = s.character.hp;
  enemy_turn(s);
  EXPECT_EQ(hp - s.character.hp, 2 * 8);
  EXPECT_EQ(*s.enemies[0].last_move, MoveName::Whirlwind);
}

// Twin Slam opens it again: Mode Shift back at the risen threshold, Sharp
// Hide gone.
TEST(TheGuardian, TwinSlamReopensItAtTheRisenThreshold) {
  std::mt19937 rng(28);
  Enemy g = closed_guardian(rng);
  g.powers[Power::SharpHide] = 3;
  g.last_move = MoveName::TwinSlam;
  CombatState s = against(std::move(g));
  enemy_turn(s);
  EXPECT_TRUE(s.enemies[0].guardian_open);
  EXPECT_EQ(get_status(s.enemies[0].powers, Power::ModeShift), 40);
  EXPECT_EQ(s.enemies[0].powers.count(Power::SharpHide), 0u);
}

// StS queues the re-arm behind Twin Slam's hits: a retaliation lands while it
// is open but before the reset, so it is counted and then discarded.
TEST(TheGuardian, ARetaliationDuringTwinSlamDoesNotCount) {
  std::mt19937 rng(29);
  Enemy g = closed_guardian(rng);
  g.last_move = MoveName::TwinSlam;
  CombatState s = against(std::move(g));
  s.character.powers[Power::FlameBarrier] = 4;
  enemy_turn(s);
  EXPECT_EQ(s.enemies[0].hp, 240 - 2 * 4);
  EXPECT_EQ(get_status(s.enemies[0].powers, Power::ModeShift), 40);
  EXPECT_EQ(s.enemies[0].mode_shift_damage, 0);
}

// The re-arm loses the block it had when it opened (LoseBlockAction). The
// enemy phase clears enemy block first, so no fight reaches this with block;
// the executor is checked on its own.
TEST(TheGuardian, OpeningLosesTheBlockItHad) {
  std::mt19937 rng(30);
  CombatState s = against(closed_guardian(rng));
  s.enemies[0].current_block = 12;
  ActionQueue q;
  ResolutionContext ctx;
  Action open;
  open.kind = ActionKind::GuardianOffensiveMode;
  open.target = 0;
  q.push_back(open);
  drain(s, q, ctx);
  EXPECT_EQ(s.enemies[0].current_block, 0);
  EXPECT_EQ(get_status(s.enemies[0].powers, Power::ModeShift), 40);
}

// Flame Barrier during its own Whirlwind can switch it mid-turn: the switch
// overrides the Charging Up its turn had set.
TEST(TheGuardian, ASwitchDuringItsOwnTurnMakesCloseUpItsNextMove) {
  std::mt19937 rng(31);
  Enemy g = make_the_guardian(rng);
  g.last_move = MoveName::Whirlwind;
  g.mode_shift_damage = 22;
  g.powers[Power::ModeShift] = 8;
  CombatState s = against(std::move(g));
  s.character.powers[Power::FlameBarrier] = 4;
  enemy_turn(s);
  EXPECT_EQ(s.enemies[0].hp, 240 - 4 * 4);
  EXPECT_EQ(s.enemies[0].current_block, 20);
  EXPECT_EQ(*s.enemies[0].last_move, MoveName::CloseUp);
}

// Sharp Hide: once per Attack card, not per hit, and not for a Skill.
TEST(TheGuardian, SharpHideHitsOncePerAttackCard) {
  std::mt19937 rng(32);
  Enemy g = closed_guardian(rng);
  g.powers[Power::SharpHide] = 3;
  CombatState s = against(std::move(g));
  int hp = s.character.hp;
  play(s, CardId::TwinStrike);
  EXPECT_EQ(hp - s.character.hp, 3);
  hp = s.character.hp;
  play(s, CardId::Defend);
  EXPECT_EQ(hp - s.character.hp, 0);
  EXPECT_EQ(s.character.current_block, 5) << "thorns on a Skill would take 3 of it";
}

// It is THORNS damage: block takes it, and Flame Barrier does not answer it.
TEST(TheGuardian, SharpHideIsThornsDamage) {
  std::mt19937 rng(33);
  Enemy g = closed_guardian(rng);
  g.powers[Power::SharpHide] = 3;
  CombatState s = against(std::move(g));
  s.character.powers[Power::FlameBarrier] = 4;
  play(s, CardId::Strike);
  EXPECT_EQ(s.enemies[0].hp, 240 - 6);
  s.character.current_block = 2;
  const int hp = s.character.hp;
  play(s, CardId::Strike);
  EXPECT_EQ(hp - s.character.hp, 1);
  EXPECT_EQ(s.enemies[0].hp, 240 - 12);
}

// The Attack that kills the Guardian still takes Sharp Hide's damage: StS
// queued it when the card was played, and the kill does not remove it
// (post-win-queue.md §4 D1).
TEST(TheGuardian, SharpHideHitsBackForTheKillingAttack) {
  std::mt19937 rng(36);
  Enemy g = closed_guardian(rng);
  g.powers[Power::SharpHide] = 3;
  g.hp = 6;
  CombatState s = against(std::move(g));
  const int hp = s.character.hp;
  play(s, CardId::Strike);
  EXPECT_EQ(s.enemies[0].hp, 0);
  EXPECT_EQ(hp - s.character.hp, 3);
  EXPECT_EQ(s.outcome, Outcome::Won);
}

// At 3 HP that damage kills the player, and a death after the last kill is a
// loss (StS's DeathScreen sets is_victory = false).
TEST(TheGuardian, AKillingAttackAtThreeHpLosesTheFight) {
  std::mt19937 rng(37);
  Enemy g = closed_guardian(rng);
  g.powers[Power::SharpHide] = 3;
  g.hp = 6;
  CombatState s = against(std::move(g));
  s.character.hp = 3;
  play(s, CardId::Strike);
  EXPECT_EQ(s.enemies[0].hp, 0);
  EXPECT_EQ(s.character.hp, 0);
  EXPECT_EQ(s.outcome, Outcome::Lost);
}

// Both powers are observed with their amounts, as the player sees them.
TEST(TheGuardian, ItsPowersAreObserved) {
  std::mt19937 rng(34);
  Enemy g = make_the_guardian(rng);
  g.powers[Power::SharpHide] = 3;
  CombatState s = against(std::move(g));
  std::vector<float> o(CombatEnv::kObsSize);
  CombatEnv::write_obs(s, o.data());
  const int powers = CombatEnv::kPlayerObsSize + 3 + kNumDebuffs;
  EXPECT_EQ(o[powers + 7], 30.0f);  // Mode Shift
  EXPECT_EQ(o[powers + 8], 3.0f);   // Sharp Hide
}

TEST(TheGuardian, IsARunsBoss) {
  RunState run = RunState::start(1);
  run.neow_blessings.clear();
  run.phase = Phase::Map;
  run.boss = BossId::TheGuardian;
  run.floor = kMapHeight;
  run.enter_boss_room();
  ASSERT_EQ(run.combat.enemies.size(), 1u);
  EXPECT_EQ(run.combat.enemies[0].kind, EnemyKind::TheGuardian);
}

// --------------------------------------------------------------- the run

RunState on_the_map(uint64_t seed = 1) {
  RunState run = RunState::start(seed);
  run.neow_blessings.clear();
  run.phase = Phase::Map;
  return run;
}

// Rob B1: uniform over the three, on the Boss stream. Replayed here with the
// same library, so both sides agree on any platform.
TEST(RunBoss, TheBossIsDrawnAtStartOnItsOwnStream) {
  for (uint64_t seed = 1; seed <= 20; ++seed) {
    const RunState run = RunState::start(seed);
    std::mt19937 replay = make_stream(seed, RngStream::Boss);
    const int expected = std::uniform_int_distribution<int>(0, kNumBosses - 1)(replay);
    EXPECT_EQ(static_cast<int>(run.boss), expected) << "seed " << seed;
  }
}

TEST(RunBoss, TheBossIsObservedFromTheStart) {
  RunState run = RunState::start(3);
  run.boss = BossId::TheGuardian;
  std::vector<float> o(RunObs::kSize);
  RunObs::write(run, o.data());
  EXPECT_EQ(o[RunObs::kBossIndex + 0], 0.0f);
  EXPECT_EQ(o[RunObs::kBossIndex + 2], 1.0f);
}

// Rob B2: leaving the last floor's room goes straight into the boss fight.
TEST(RunBoss, LeavingTheLastFloorEntersTheBossFight) {
  RunState run = on_the_map();
  run.boss = BossId::SlimeBoss;
  run.floor = kMapHeight;
  run.phase = Phase::Rest;
  ASSERT_TRUE(run.rest_heal());
  EXPECT_EQ(run.phase, Phase::Combat);
  EXPECT_EQ(run.floor, kMapHeight + 1);
  EXPECT_FALSE(run.is_terminal());
  EXPECT_TRUE(run.combat.is_boss);
  ASSERT_EQ(run.combat.enemies.size(), 1u);
  EXPECT_EQ(run.combat.enemies[0].kind, EnemyKind::SlimeBoss);
  EXPECT_EQ(run.combat_source, RewardSource::Boss);
}

// Every boss is fought: no run ends on the last floor (bosses.md §10).
TEST(RunBoss, EveryBossIsFoughtAfterTheLastFloor) {
  const std::pair<BossId, EnemyKind> bosses[] = {
      {BossId::SlimeBoss, EnemyKind::SlimeBoss},
      {BossId::Hexaghost, EnemyKind::Hexaghost},
      {BossId::TheGuardian, EnemyKind::TheGuardian}};
  for (const auto& [boss, kind] : bosses) {
    RunState run = on_the_map();
    run.boss = boss;
    run.floor = kMapHeight;
    run.phase = Phase::Rest;
    ASSERT_TRUE(run.rest_heal());
    EXPECT_FALSE(run.is_terminal());
    ASSERT_EQ(run.combat.enemies.size(), 1u);
    EXPECT_EQ(run.combat.enemies[0].kind, kind);
  }
}

RunState in_the_boss_fight() {
  RunState run = on_the_map();
  run.boss = BossId::SlimeBoss;
  run.floor = kMapHeight;
  run.enter_boss_room();
  return run;
}

// Rob B3: the boss's death wins the run, with no reward.
TEST(RunBoss, KillingTheBossWinsTheRun) {
  RunState run = in_the_boss_fight();
  run.combat.enemies[0].hp = 0;
  run.combat.outcome = Outcome::Won;
  run.end_combat();
  EXPECT_EQ(run.outcome, Outcome::Won);
  EXPECT_TRUE(run.card_reward.empty());
  EXPECT_NE(run.phase, Phase::Reward);
}

TEST(RunBoss, DyingToTheBossLosesTheRun) {
  RunState run = in_the_boss_fight();
  run.combat.character.hp = 0;
  run.combat.outcome = Outcome::Lost;
  run.end_combat();
  EXPECT_EQ(run.outcome, Outcome::Lost);
}

// SmokeBomb.canUse: no escape from a boss fight, the split's slimes included
// (the dead boss still counts).
TEST(RunBoss, SmokeBombCannotEscapeTheBoss) {
  RunState run = in_the_boss_fight();
  run.combat.potions = {PotionId::SmokeBomb};
  const int smoke = encode_action(ActionBlock::PotionUse,
                                  static_cast<int>(PotionId::SmokeBomb), 0);
  EXPECT_FALSE(valid_actions(run.combat)[smoke]);
  // As after the split: the boss dead, two slimes alive.
  std::mt19937 rng(6);
  run.combat.enemies[0].hp = 0;
  run.combat.enemies.push_back(make_spike_slime_l(rng));
  EXPECT_FALSE(valid_actions(run.combat)[smoke]);
  // The control: the same belt in an ordinary fight can escape.
  run.combat.is_boss = false;
  EXPECT_TRUE(valid_actions(run.combat)[smoke]);
}

TEST(RunBoss, PantographHealsTwentyFiveAtTheBossFight) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::Pantograph);
  run.boss = BossId::SlimeBoss;
  run.floor = kMapHeight;
  run.hp = 40;
  run.enter_boss_room();
  EXPECT_EQ(run.combat.character.hp, 65);
}

TEST(RunBoss, PantographDoesNothingInAnOrdinaryFight) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::Pantograph);
  run.floor = 1;
  run.hp = 40;
  run.begin_combat(EncounterPool::Weak);
  EXPECT_EQ(run.combat.character.hp, 40);
}

// "During Boss and Elite combats, gain 1 Energy at the start of each turn."
TEST(RunBoss, SlaversCollarGivesEnergyAgainstTheBoss) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::SlaversCollar);
  run.boss = BossId::SlimeBoss;
  run.floor = kMapHeight;
  run.enter_boss_room();
  EXPECT_EQ(run.combat.character.energy_per_turn, IRONCLAD_ENERGY_PER_TURN + 1);
}

// Maw Bank pays on entering every room, the boss's included.
TEST(RunBoss, MawBankPaysOnTheBossFloor) {
  RunState run = on_the_map();
  run.obtain_relic(RelicId::MawBank);
  run.boss = BossId::SlimeBoss;
  run.floor = kMapHeight;
  const int gold = run.gold;
  run.enter_boss_room();
  EXPECT_EQ(run.gold, gold + kMawBankGold);
}

// The env's reward: the boss's death is the run's win, raw +1.
TEST(RunBoss, TheEnvPaysTheWinOnTheBossKill) {
  RunState run = in_the_boss_fight();
  run.combat.enemies[0].hp = 1;
  run.combat.current_hand = {Card{CardId::Strike}};
  run.combat.character.energy = 3;
  RunEnv env(run);
  env.step(encode_action(ActionBlock::Combat, static_cast<int>(CardId::Strike), 0, 1));
  EXPECT_TRUE(env.terminated());
  EXPECT_EQ(env.raw_reward(), 1.0f);
}

}  // namespace
}  // namespace minispire
