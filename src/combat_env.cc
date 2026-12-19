#include "combat_env.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <stdexcept>
#include <utility>

#include "action.h"  // choice_pile
#include "card.h"
#include "enemy.h"
#include "query.h"  // instance_card_damage (per-instance cards)
#include "status_effect.h"
#include "turn_loop.h"

namespace minispire {

namespace {

// CardId ordering for the obs pile-count layout.
//
// DERIVED, not hand-listed (ROB-87). CardId values are dense 0..kNumCardTypes-1
// and CARD_DATABASE holds exactly one row per value, so the obs order simply IS
// the enum order — which is precisely what the previous 154-entry hand-written
// table spelled out. Verified identical before it was deleted.
//
// Deriving it removes a real failure mode, not just typing. The old table's
// only guard was a SIZE assert, so a duplicated entry paired with a missing one
// compiled clean, silently making one card invisible in the observation while
// double-counting another — and every card added made that likelier. The
// density/completeness invariant it depended on is now pinned by a test
// (CombatEnv.CardIdsAreDenseAndComplete) rather than by careful typing.
constexpr std::array<CardId, kNumCardTypes> make_obs_card_order() {
  std::array<CardId, kNumCardTypes> order{};
  for (int i = 0; i < kNumCardTypes; ++i) {
    order[static_cast<std::size_t>(i)] = static_cast<CardId>(i);
  }
  return order;
}
constexpr std::array<CardId, kNumCardTypes> kObsCardOrder = make_obs_card_order();
static_assert(kObsCardOrder.size() == kNumCardTypes,
              "kObsCardOrder must cover every card type");

// Per-entity status block = [debuffs then powers] (ROB-78). Each order array
// must list every real value of its enum (excluding the None sentinel) and match
// its count (static_asserts below).
constexpr std::array<Debuff, kNumDebuffs> kObsDebuffOrder = {
    Debuff::Vulnerable,
    Debuff::Weak,
    Debuff::Frail,
    Debuff::Entangle,
    Debuff::NoDraw,
    Debuff::NoBlock,
    Debuff::Confusion,
};
static_assert(kObsDebuffOrder.size() == kNumDebuffs,
              "kObsDebuffOrder must list every debuff");
// Per-entity power orders (Stage 4a): the player block lists EVERY power, the
// enemy block only the enemy-relevant prefix — player powers would be 15
// always-zero floats in each of the 5 enemy slots. Both arrays must match the
// Power enum's declaration order (static_asserts below).
constexpr std::array<Power, kNumEnemyPowers> kObsEnemyPowerOrder = {
    Power::Strength,
    Power::Dexterity,
    Power::Ritual,
    Power::Metallicize,
    Power::Enrage,
    Power::Artifact,
    Power::Shackled,
    Power::ModeShift,
    Power::SharpHide,
};
static_assert(kObsEnemyPowerOrder.size() == kNumEnemyPowers,
              "kObsEnemyPowerOrder must list every enemy power");
constexpr std::array<Power, kNumPlayerPowers> kObsPlayerPowerOrder = {
    Power::Strength,     Power::Dexterity,     Power::Ritual,
    Power::Metallicize,  Power::Enrage,        Power::Artifact,
    Power::Shackled,     Power::ModeShift,     Power::SharpHide,
    Power::DemonForm,    Power::Combust,
    Power::FeelNoPain,   Power::DarkEmbrace,   Power::Evolve,
    Power::FireBreathing, Power::Rupture,      Power::Juggernaut,
    Power::Rage,         Power::FlameBarrier,  Power::Brutality,
    Power::Berserk,      Power::Corruption,    Power::Barricade,
    Power::DoubleTap,    Power::Vigor,         Power::Thorns,
    Power::PlatedArmor,  Power::Intangible,    Power::Buffer,
    Power::PenNibCharge, Power::Magnetism,     Power::Panache,
    Power::SadisticNature, Power::Mayhem,      Power::StrengthDown,
    Power::NextTurnBlock, Power::Regen,        Power::DexterityDown,
    Power::Duplication,
};
static_assert(kObsPlayerPowerOrder.size() == kNumPlayerPowers,
              "kObsPlayerPowerOrder must list every power");
// The enemy order must be a prefix of the player order (the Power enum's
// layout contract) so a stack means the same thing in both blocks.
static_assert(kObsEnemyPowerOrder[kNumEnemyPowers - 1] ==
                  kObsPlayerPowerOrder[kNumEnemyPowers - 1],
              "enemy power order must prefix the player power order");

template <typename Effect>
float status_stacks(const std::unordered_map<Effect, int>& effects, Effect e) {
  auto it = effects.find(e);
  return it == effects.end() ? 0.0f : static_cast<float>(it->second);
}

}  // namespace

CombatEnv::CombatEnv(float hp_reward_coeff, EncounterPool pool,
                     std::vector<Card> deck)
    : mask_buffer_(kNumActions, 0),
      hp_reward_coeff_(hp_reward_coeff),
      pool_(pool),
      deck_(deck.empty() ? starter_deck() : std::move(deck)) {
  // Engine invariant: the action space is the v2 layout (v2-spec.md §6). The
  // combat block still starts at 0 and end-turn still closes it; everything
  // after is the run-layer blocks, sized and reserved whether or not their
  // phases exist yet.
  static_assert(kEndTurnAction == kNumCardTypes * kNumCostColumns * kMaxEnemies,
                "end-turn must be the last index of the combat block");
  static_assert(kNumActions == kTotalActions,
                "the env's action count must be the published layout's total");
  // Card selection covers every (card type, cost column), so a pile choice can
  // never overflow — a pile cannot hold more distinct (card, cost) pairs than
  // exist, and truncation would be a parity bug.
  static_assert(kCardSelectBlock + kNumCardTypes * kNumCostColumns <=
                    kTotalActions,
                "card selection must fit inside the action space");
  // And kNumCardTypes must match the actual card database.
  assert(static_cast<int>(CARD_DATABASE.size()) == kNumCardTypes &&
         "kNumCardTypes out of sync with CARD_DATABASE");
  // A negative reward bonus is meaningless; catch it in debug builds. Other
  // values (including unusual ones) are trusted — it's a hyperparameter.
  assert(hp_reward_coeff_ >= 0.0f && "hp_reward_coeff must be >= 0");
}

CombatEnv::CombatEnv(CombatState state, float hp_reward_coeff)
    : state_(std::move(state)),
      mask_buffer_(kNumActions, 0),
      hp_reward_coeff_(hp_reward_coeff) {
  assert(hp_reward_coeff_ >= 0.0f && "hp_reward_coeff must be >= 0");
  // Make the buffers consistent with the injected state immediately.
  compute_obs();
  compute_mask();
}

void CombatEnv::reset(uint32_t seed) {
  // Passing deck_ as an lvalue copies it exactly once, into start_combat's
  // by-value parameter; from there it is moved through to the draw pile. The
  // copy is deliberate — start_combat consumes what it is given and reset() may
  // be called again — but it is one copy, and this is the reset-latency path.
  state_ = start_combat(seed, pool_, deck_);
  reward_ = 0.0f;
  compute_obs();
  compute_mask();
}

void CombatEnv::step(int action) {
  if (action < 0 || action >= kNumActions) {
    throw std::invalid_argument("CombatEnv::step: action out of range");
  }
  if (!mask_buffer_[action]) {
    throw std::invalid_argument(
        "CombatEnv::step: action is masked off (illegal in current state)");
  }

  bool ok = apply_action(state_, action);
  if (!ok) {
    // Should be unreachable: the mask check above mirrors valid_actions.
    throw std::invalid_argument("CombatEnv::step: apply_action rejected action");
  }

  switch (state_.outcome) {
    // An escape is scored as a win, HP bonus included (potion-effects.md Q1).
    case Outcome::Escaped:
    case Outcome::Won: {
      // Sparse +1 plus an optional HP-retention bonus (ROB-52). Read the
      // character's (survivor's) post-step HP; float division.
      const Character& c = state_.character;
      float hp_frac = c.max_hp > 0
                          ? static_cast<float>(c.hp) / static_cast<float>(c.max_hp)
                          : 0.0f;
      reward_ = 1.0f + hp_reward_coeff_ * hp_frac;
      break;
    }
    case Outcome::Lost:       reward_ = -1.0f; break;
    case Outcome::InProgress: reward_ =  0.0f; break;
  }

  compute_obs();
  compute_mask();
}

void CombatEnv::compute_obs() { write_obs(state_, obs_buffer_.data()); }

void CombatEnv::write_obs(const CombatState& state, float* o) {
  // Layout per ROB-40 + ROB-59 (multi-enemy). All values are raw — downstream
  // consumers can normalize. Section offsets are derived from constants so the
  // layout has no hand-maintained magic numbers (the off-by-one risk).
  std::fill(o, o + kObsSize, 0.0f);

  const Character& c = state.character;

  // --- Player (slots 0..6) ---
  o[0] = static_cast<float>(c.hp);
  o[1] = static_cast<float>(c.max_hp);  // player keeps max_hp; enemies do not
  o[2] = static_cast<float>(c.current_block);
  o[3] = static_cast<float>(c.energy);
  o[4] = static_cast<float>(c.energy_per_turn);
  // Query-layer counters the player can read off the cards (ROB-40 B1): Blood
  // for Blood displays a cost reduced by hp_loss_events, and Combust's tooltip
  // displays the HP its casts will cost.
  o[5] = static_cast<float>(c.hp_loss_events);
  o[6] = static_cast<float>(c.combust_casts);
  // Normality's "you have played N cards this turn" (curse-effects.md §3.7).
  o[kCardsPlayedSlot] = static_cast<float>(c.cards_played_this_turn);
  // The top bar's gold, which a Looter takes from during the fight.
  o[kGoldSlot] = static_cast<float>(state.gold);

  // --- Player status = [debuffs then powers] ---
  constexpr int kStatusBase = CombatEnv::kPlayerBaseSize;
  for (std::size_t i = 0; i < kObsDebuffOrder.size(); ++i) {
    o[kStatusBase + i] = status_stacks(c.debuffs, kObsDebuffOrder[i]);
  }
  for (std::size_t i = 0; i < kObsPlayerPowerOrder.size(); ++i) {
    o[kStatusBase + kNumDebuffs + i] =
        status_stacks(c.powers, kObsPlayerPowerOrder[i]);
  }

  // --- Enemies: kMaxEnemies blocks of kEnemyObsStride floats each ---
  // Per block: [0] is_alive, [1] hp, [2] block, then status (kNumStatusEffects),
  // then intent (4: is_attacking, atk_dmg, is_blocking, is_buffing). Offsets are
  // derived from constants so adding a status can't drift the layout.
  constexpr int kEnemyBase = kPlayerObsSize;
  constexpr int kStatusOff = 3;
  constexpr int kIntentOff = kStatusOff + CombatEnv::kEnemyStatusSize;
  for (std::size_t slot = 0; slot < kMaxEnemies; ++slot) {
    const int base = kEnemyBase + static_cast<int>(slot) * kEnemyObsStride;
    if (slot >= state.enemies.size()) continue;  // empty slot: leave zeros
    const Enemy& e = state.enemies[slot];
    if (e.hp <= 0) continue;  // dead: leave zeros (is_alive stays 0)

    o[base + 0] = 1.0f;  // is_alive
    o[base + 1] = static_cast<float>(e.hp);
    o[base + 2] = static_cast<float>(e.current_block);
    // Status = [debuffs then powers].
    for (std::size_t i = 0; i < kObsDebuffOrder.size(); ++i) {
      o[base + kStatusOff + i] = status_stacks(e.debuffs, kObsDebuffOrder[i]);
    }
    for (std::size_t i = 0; i < kObsEnemyPowerOrder.size(); ++i) {
      o[base + kStatusOff + kNumDebuffs + i] =
          status_stacks(e.powers, kObsEnemyPowerOrder[i]);
    }
    // Intent. last_move is primed at combat start and each enemy turn, but
    // guard defensively (a freshly-spawned split child may not be primed yet).
    if (e.last_move.has_value()) {
      auto move_it = e.moves.find(*e.last_move);
      if (move_it != e.moves.end()) {
        const Move& m = move_it->second;
        const bool is_attacking = m.damage > 0;
        o[base + kIntentOff + 0] = is_attacking ? 1.0f : 0.0f;
        // Displayed attack damage (enemy Strength/Weak + player Vulnerable
        // factored in) — matches what the TUI shows.
        o[base + kIntentOff + 1] =
            is_attacking ? static_cast<float>(compute_attack_damage(
                               m.damage, e.powers, e.debuffs, c.debuffs,
                               /*strength_mult=*/1,
                               player_vulnerable_multiplier(state)))
                         : 0.0f;
        o[base + kIntentOff + 2] = m.block > 0 ? 1.0f : 0.0f;

        // Buff and debuff are SEPARATE intents (ROB-96). One flag used to mean
        // "applies something", conflating an enemy strengthening itself with an
        // enemy weakening the player — StS draws those as different icons, and
        // they are exactly the moves that tell a Red Louse (Grow, +3 Strength)
        // apart from a Green Louse (Spit Web, 2 Weak).
        bool buffs_self = false, debuffs_player = false;
        for (const PowerApplication& p : m.applies_powers) {
          // A power on the actor strengthens it; one on the player is a
          // debuff in StS terms (Lagavulin's Siphon Soul is -1 Str / -1 Dex).
          if (p.target == Target::Enemy) {
            buffs_self = true;
          } else {
            debuffs_player = true;
          }
        }
        for (const DebuffApplication& d : m.applies_debuffs) {
          if (d.target == Target::Character) debuffs_player = true;
        }
        // A move that shuffles a status card in reads as a debuff intent, per
        // the same ruling: the player is told the Slimed is coming.
        if (!m.adds_to_discard.empty()) debuffs_player = true;
        // Inferno's Burn+ come from its BurnIncreaseAction, not a card list,
        // and StS shows it as an attack-debuff intent.
        if (m.upgrades_burns) debuffs_player = true;

        o[base + kIntentOff + 3] = buffs_self ? 1.0f : 0.0f;
        o[base + kIntentOff + 4] = debuffs_player ? 1.0f : 0.0f;
        o[base + kIntentOff + 5] = m.escapes ? 1.0f : 0.0f;
        o[base + kIntentOff + 6] = m.splits ? 1.0f : 0.0f;
        o[base + kIntentOff + 7] =
            is_attacking ? static_cast<float>(m.hits) : 0.0f;
      }
    }

    // Which enemy this is, one-hot. Identity determines the AI table, the HP
    // range and the whole move set, and it reached the observation nowhere at
    // all before ROB-96 — a Red Louse and a Green Louse at the same HP with the
    // same telegraphed Bite were byte-identical.
    constexpr int kKindOff = kIntentOff + CombatEnv::kEnemyIntentSize;
    const int kind = static_cast<int>(e.kind);
    if (kind >= 0 && kind < kNumEnemyKinds) o[base + kKindOff + kind] = 1.0f;
  }

  // --- Pile counts per CardId: hand/draw/discard/exhaust, each a
  // kNumCardTypes-long count vector. Stride derives from kNumCardTypes so
  // adding a card type can't drift the per-pile offsets. ---
  constexpr int kPileBase = kEnemyBase + kMaxEnemies * kEnemyObsStride;
  constexpr int kStride = kNumCardTypes;
  // One pass per pile, indexing straight into the plane (ROB-81).
  //
  // This was a pile_count() call per card type per pile — 4 x kNumCardTypes
  // scans of the whole pile every step, so O(card types x deck size) when the
  // work is really O(deck size). It also got slower as the pool grew: the same
  // ten-card deck cost ~1,540 comparisons at 154 card types and ~1,890 at 189,
  // which is the opposite of what adding cards should do to a count.
  //
  // The direct index is sound because CardId values are dense 0..N-1 and the
  // obs order is the enum order — the same invariant kObsCardOrder is derived
  // from, pinned by CombatEnv.CardIdsAreDenseAndComplete. The buffer was zeroed
  // above, so these accumulate from 0.
  auto count_pile = [&o](const std::vector<Card>& pile, int plane) {
    const int base = kPileBase + plane * kStride;
    for (const Card& c : pile) o[base + static_cast<int>(c.card_id)] += 1.0f;
  };
  count_pile(state.current_hand, 0);
  count_pile(state.draw_pile, 1);
  count_pile(state.discard_pile, 2);
  count_pile(state.exhaust_pile, 3);
  // The cost planes: for each pile, plane cost_plane(pile, k) counts its
  // copies of each type whose EFFECTIVE cost is k — the number the player
  // reads off that card, in the hand or in the pile's screen, every cost layer
  // included (§6.28). A copy in a pile shows its cost too: StS's pile screens
  // render each card's getCost(), and entering a pile resets only the turn's
  // cost, which instance_effective_cost already follows (pile-costs.md §2–3).
  // X-cost and unplayable cards are skipped — their cost never changes, so the
  // card type already carries it.
  auto cost_planes = [&](const std::vector<Card>& pile, int pile_index) {
    for (const Card& c : pile) {
      const CardData& data = CARD_DATABASE.at(c.card_id);
      if (data.unplayable || data.cost == kXCost) continue;
      const int cost = instance_effective_cost(state, c);
      // Unreachable; pinned by test.
      if (cost < 0 || cost > kMaxCardCost) continue;
      o[kPileBase + CombatEnv::cost_plane(pile_index, cost) * kStride +
        static_cast<int>(c.card_id)] += 1.0f;
    }
  };
  cost_planes(state.current_hand, 0);
  cost_planes(state.draw_pile, 1);
  cost_planes(state.discard_pile, 2);
  cost_planes(state.exhaust_pile, 3);

  // --- Turn number ---
  // Pinned to the published constant so a consumer reading CombatEnv's
  // kTurnObsIndex and the writer here cannot drift apart.
  constexpr int kTurnOff = kPileBase + kPileObsSize;
  static_assert(kTurnOff == CombatEnv::kTurnObsIndex,
                "turn float is not where kTurnObsIndex says it is");
  o[kTurnOff] = static_cast<float>(state.turn_number);

  // --- Choice block (Stage 4c) ---
  // Header, then one descriptor per option slot. Written every step (zeroed by
  // the fill above when no choice pends), so the agent can always tell whether
  // a menu is open — the NLE failure mode this block exists to prevent.
  constexpr int kChoiceBase = kTurnOff + 1;
  const PendingChoice& pc = state.pending_choice;
  if (pc.active()) {
    o[kChoiceBase + 0] = 1.0f;
    o[kChoiceBase + 1] = static_cast<float>(static_cast<int>(pc.kind));
    // 0 hand, 1 draw, 2 discard, 3 exhaust, 4 external (generated options).
    // The engine's own mapping, which also decides where a staged pick waits.
    o[kChoiceBase + 2] = static_cast<float>(choice_pile(pc.kind));
    // Enum ordinal, like the two floats above it — including CardId::None,
    // which encodes as kNumCardTypes and means "no card opened this menu"
    // (a relic did). No special case: one rule for the whole header.
    o[kChoiceBase + 3] = static_cast<float>(static_cast<int>(pc.source_card));
    o[kChoiceBase + 4] = pc.is_optional ? 1.0f : 0.0f;
    // What the menu says that nothing above does (potion-effects.md S7).
    o[kChoiceBase + 5] = static_cast<float>(pc.copies);
    o[kChoiceBase + 6] = pc.arrives_free ? 1.0f : 0.0f;
    o[kChoiceBase + 7] = static_cast<float>(pc.max_picks - pc.picks_made);
    const int slots = kChoiceBase + kChoiceHeaderSize;
    for (int i = 0; i < pc.num_options; ++i) {
      const int base = slots + i * kChoiceSlotStride;
      o[base + 0] = 1.0f;  // occupied
      o[base + 1] =
          static_cast<float>(static_cast<int>(pc.options[i].card_id));
      // Payload value: for card options this is the INSTANCE damage, so two
      // Rampages at different bonuses are distinguishable in the obs and not
      // just in the mask. (v2's shop reuses this float for gold cost.)
      o[base + 2] =
          static_cast<float>(instance_card_damage(state, pc.options[i]));
      // The cost column this option's action names (§6.5).
      o[base + 3] = static_cast<float>(cost_column(state, pc.options[i]));
    }
    // Staged picks (S6, #33): the cards a human sees as already selected. A
    // hand pick has left the hand plane; a discard pick (Liquid Memories) is
    // still counted in the discard plane, because it is still in the pile.
    const int staged = kChoiceBase + kChoiceStagedOffset;
    for (int i = 0; i < pc.picks_made; ++i) {
      o[staged + static_cast<int>(pc.staged[i].card_id)] += 1.0f;
    }
    // The cards waiting in the card queue (queued-cards.md, #43). The queue
    // holds cards at a decision point only while a choice is open, so like the
    // rest of the block this is zero otherwise. End-of-turn autoplays are
    // skipped: they wait in the hand, and the hand plane counts them.
    const int queued = kChoiceBase + kChoiceQueuedOffset;
    for (int i = 0; i < state.card_queue.size(); ++i) {
      const QueuedPlay& p = state.card_queue.at(i);
      if (p.end_of_turn) continue;
      o[queued + static_cast<int>(p.instance.card_id)] += 1.0f;
    }
  }

  // --- Potion block (potion-effects.md §3.2) ---
  // Counts held per PotionId, then the slot capacity. Written every step, like
  // the choice block — the fill above zeroes it first.
  static_assert(kChoiceBase + kChoiceObsSize == CombatEnv::kPotionObsIndex,
                "potion block is not where kPotionObsIndex says it is");
  for (PotionId p : state.potions) {
    o[CombatEnv::kPotionObsIndex + static_cast<int>(p)] += 1.0f;
  }
  o[CombatEnv::kPotionObsIndex + kNumPotions] =
      static_cast<float>(state.potion_slots);

  // --- Relic blocks (run-env.md §4) ---
  static_assert(CombatEnv::kPotionObsIndex + kPotionObsSize ==
                    CombatEnv::kRelicObsIndex,
                "relic blocks are not where kRelicObsIndex says they are");
  RelicIconContext context;
  context.in_combat = true;
  context.turn_number = state.turn_number;
  context.fought_in_this_room = true;
  // Du-Vu Doll counts the master deck's curses. In a fight every master-deck
  // card is in one of these piles, and an Act 1 fight creates no curse.
  for (const std::vector<Card>* pile :
       {&state.current_hand, &state.draw_pile, &state.discard_pile,
        &state.exhaust_pile}) {
    for (const Card& card : *pile) {
      if (CARD_DATABASE.at(card.card_id).type == CardType::Curse) {
        ++context.curses_in_deck;
      }
    }
  }
  write_relic_obs(state.relics, context, o);
}

std::array<float, CombatEnv::kObsSize> CombatEnv::obs_scale() {
  std::array<float, kObsSize> s;
  s.fill(1.0f);  // one-hots and flags
  auto set = [&s](int first, int count, float value) {
    std::fill(s.begin() + first, s.begin() + first + count, value);
  };
  // --- player: HP, Max HP, block, energy, energy per turn, the three
  // per-fight counters, gold; then status stacks ---
  s[0] = 100.0f;
  s[1] = 100.0f;
  s[2] = 100.0f;
  s[3] = 10.0f;
  s[4] = 10.0f;
  s[5] = 10.0f;
  s[6] = 10.0f;
  s[kCardsPlayedSlot] = 10.0f;
  s[kGoldSlot] = 1000.0f;
  set(kPlayerBaseSize, kPlayerStatusSize, 10.0f);
  // --- enemies: alive, HP (the largest Act 1 boss), block, status, intent
  // (its damage at index 1, the rest flags), kind one-hot ---
  for (int slot = 0; slot < kMaxEnemies; ++slot) {
    const int base = kPlayerObsSize + slot * kEnemyObsStride;
    s[base + 1] = 250.0f;
    s[base + 2] = 100.0f;
    set(base + 3, kEnemyStatusSize, 10.0f);
    // Mode Shift counts HP, up to the Guardian's 60 after three shifts (N1's
    // rule: a round number near the float's Act 1 maximum).
    s[base + 3 + kNumDebuffs + 7] = 50.0f;
    s[base + 3 + kEnemyStatusSize + 1] = 50.0f;  // damage per hit
    s[base + 3 + kEnemyStatusSize + 7] = 10.0f;  // hits (Divider's and Inferno's 6)
  }
  // --- piles and the hand's cost planes: counts ---
  set(kPlayerObsSize + kMaxEnemies * kEnemyObsStride, kPileObsSize, 10.0f);
  s[kTurnObsIndex] = 20.0f;
  // --- the choice block: header, option slots, staged and queued counts ---
  const int choice = kTurnObsIndex + 1;
  s[choice + 1] = static_cast<float>(kChoiceKindScale);
  s[choice + 2] = 5.0f;  // source pile, 0..5
  s[choice + 3] = static_cast<float>(kNumCardTypes);  // None reads 1.0
  s[choice + 5] = 5.0f;  // copies
  s[choice + 7] = 5.0f;  // picks left
  for (int i = 0; i < kNumOptionSlots; ++i) {
    const int slot = choice + kChoiceHeaderSize + i * kChoiceSlotStride;
    s[slot + 1] = static_cast<float>(kNumCardTypes);  // card id
    s[slot + 2] = 50.0f;                              // damage
    s[slot + 3] = static_cast<float>(kMaxCardCost);   // cost column
  }
  set(choice + kChoiceStagedOffset, kChoiceStagedSize, 5.0f);
  // Distilled Chaos under Sacred Bark can queue 6 of one type: 1.2.
  set(choice + kChoiceQueuedOffset, kChoiceQueuedSize, 5.0f);
  // --- the belt: counts, then its slots ---
  set(kPotionObsIndex, kPotionObsSize, 5.0f);
  // --- relics: held (flags), then each icon's number ---
  set(kRelicObsIndex + kNumRelics, kNumRelics, 10.0f);
  return s;
}

void CombatEnv::write_relic_obs(const std::vector<HeldRelic>& relics,
                                const RelicIconContext& context, float* o) {
  for (const HeldRelic& relic : relics) {
    const int id = static_cast<int>(relic.id);
    o[kRelicObsIndex + id] = 1.0f;
    o[kRelicObsIndex + kNumRelics + id] =
        static_cast<float>(relic_icon(relic, context));
  }
}

void CombatEnv::compute_mask() {
  // Straight into the buffer Python sees (mask-buffer.md, #15). The copy from
  // a vector<bool> this replaced was 5.0 µs of a 6.9 µs step at 8,691
  // actions. mask_buffer_ was sized to kNumActions in the constructor.
  static_assert(kNumActions == kTotalActions,
                "write_valid_actions writes kTotalActions bytes");
  write_valid_actions(state_, mask_buffer_.data());
}

StatePiles CombatEnv::state_piles() const {
  StatePiles out;
  out.hand.reserve(state_.current_hand.size());
  out.discard.reserve(state_.discard_pile.size());
  out.exhaust.reserve(state_.exhaust_pile.size());
  out.hand_costs.reserve(state_.current_hand.size());
  out.discard_costs.reserve(state_.discard_pile.size());
  out.exhaust_costs.reserve(state_.exhaust_pile.size());
  for (const Card& c : state_.current_hand) {
    out.hand.push_back(c.card_id);
    out.hand_costs.push_back(instance_effective_cost(state_, c));
  }
  for (const Card& c : state_.discard_pile) {
    out.discard.push_back(c.card_id);
    out.discard_costs.push_back(instance_effective_cost(state_, c));
  }
  for (const Card& c : state_.exhaust_pile) {
    out.exhaust.push_back(c.card_id);
    out.exhaust_costs.push_back(instance_effective_cost(state_, c));
  }
  // Draw pile: tally per CardId. Order is not exposed (see StatePiles doc), so
  // each type's costs are sorted rather than left in pile order.
  for (const Card& c : state_.draw_pile) {
    ++out.draw[c.card_id];
    out.draw_costs[c.card_id].push_back(instance_effective_cost(state_, c));
  }
  for (auto& [id, costs] : out.draw_costs) std::sort(costs.begin(), costs.end());
  return out;
}

ChoiceView CombatEnv::choice_view() const {
  ChoiceView out;
  const PendingChoice& pc = state_.pending_choice;
  out.active = pc.active();
  if (!out.active) return out;
  out.kind = pc.kind;
  out.source_card = pc.source_card;
  out.is_optional = pc.is_optional;
  out.copies = pc.copies;
  out.arrives_free = pc.arrives_free;
  out.picks_left = pc.max_picks - pc.picks_made;
  out.pool = pc.pool;
  out.staged.reserve(pc.picks_made);
  for (int i = 0; i < pc.picks_made; ++i) out.staged.push_back(pc.staged[i].card_id);
  for (int i = 0; i < state_.card_queue.size(); ++i) {
    const QueuedPlay& p = state_.card_queue.at(i);
    if (!p.end_of_turn) out.queued.push_back(p.instance.card_id);
  }
  out.options.reserve(pc.num_options);
  out.option_damage.reserve(pc.num_options);
  out.option_costs.reserve(pc.num_options);
  for (int i = 0; i < pc.num_options; ++i) {
    out.options.push_back(pc.options[i].card_id);
    out.option_damage.push_back(instance_card_damage(state_, pc.options[i]));
    out.option_costs.push_back(instance_effective_cost(state_, pc.options[i]));
  }
  return out;
}

std::vector<int> CombatEnv::enemy_max_hps() const {
  std::vector<int> out;
  out.reserve(state_.enemies.size());
  for (const Enemy& e : state_.enemies) out.push_back(e.max_hp);
  return out;
}

std::vector<EnemyKind> CombatEnv::enemy_kinds() const {
  std::vector<EnemyKind> out;
  out.reserve(state_.enemies.size());
  for (const Enemy& e : state_.enemies) out.push_back(e.kind);
  return out;
}

int CombatEnv::effective_cost(CardId card) const {
  return minispire::effective_cost(state_, card);
}

// Out-of-range indices throw rather than assert: these are called from Python,
// where pybind11 turns std::out_of_range into an IndexError, and an assert
// compiled out of a release build would hand encode_action a bad index.
int CombatEnv::play_action(int hand_index, int target) const {
  if (hand_index < 0 ||
      hand_index >= static_cast<int>(state_.current_hand.size())) {
    throw std::out_of_range("play_action: no card at that hand position");
  }
  if (target < 0 || target >= kMaxEnemies) {
    throw std::out_of_range("play_action: target is not an enemy slot");
  }
  const Card& c = state_.current_hand[static_cast<std::size_t>(hand_index)];
  return encode_action(ActionBlock::Combat, static_cast<int>(c.card_id), target,
                       cost_column(state_, c));
}

int CombatEnv::choice_action(int option_index) const {
  const PendingChoice& pc = state_.pending_choice;
  if (!pc.active() || option_index < 0 || option_index >= pc.num_options) {
    throw std::out_of_range("choice_action: no such option");
  }
  const Card& c = pc.options[option_index];
  return encode_action(ActionBlock::CardSelect, static_cast<int>(c.card_id), 0,
                       cost_column(state_, c));
}

}  // namespace minispire
