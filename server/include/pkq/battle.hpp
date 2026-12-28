// Deterministic, seeded battle resolution. The server is authoritative: the
// client only sends "challenge stage N" and receives the resulting log.
#ifndef PKQ_BATTLE_HPP_
#define PKQ_BATTLE_HPP_

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "pkq/catalog.hpp"
#include "pkq/domain.hpp"

namespace pkq {

class SkillCatalog;

// Client-side placement uses at most 10 slots per side; M46 starts with the
// standard 6v6 team size while keeping the wire slot encoding explicit.
inline constexpr size_t kMaxBattleTeamSize = 6;

struct BattleBuff {
  uint32_t buff_id = 0;
  uint16_t source_action_id = 0;
  uint8_t stacks = 1;
  uint8_t turns_left = 0;
  bool is_debuff = false;
  bool is_overlying = false;
  bool is_permanent = false;
  int32_t attack_percent = 0;
  int32_t attack_flat = 0;
  int32_t defense_percent = 0;
  int32_t armor_flat = 0;        // flat armor bonus (formation / awake stat)
  int32_t armor_break_flat = 0;  // flat armor-break bonus
  int32_t magic_resist_flat = 0;
  int32_t magic_pen_flat = 0;
  int32_t crit_flat = 0;         // crit points (10000 = 100%)
  int32_t speed_percent = 0;
  int32_t speed_flat = 0;        // flat speed delta (M49b trainer round slow)
  int32_t damage_taken_percent = 0;
  int32_t damage_dealt_percent = 0;    // outgoing damage bonus, e.g. damage auras
  int32_t shield_percent = 0;          // absorb this share of the next hit
  uint64_t shield_hp = 0;              // one-shot HP shield pool (0 = none)
  uint64_t shield_hp_max = 0;          // initial pool, used to expire spent shield
  uint8_t shield_charges = 0;          // remaining hits the shield can absorb
  uint8_t shield_max_charges = 0;      // rechargeable shield capacity (0 = one-shot)
  uint8_t shield_recharge_delay = 0;   // rounds to wait before refilling charges
  uint8_t shield_recharge_left = 0;    // countdown while depleted
  int32_t dot_percent_per_turn = 0;    // damage-over-time share of max HP
  int32_t dot_energy_percent_per_turn = 0;  // damage share of target energy cap
  uint8_t attacks_per_turn = 0;        // >1: extra basic attacks each round (combo 7)
  int32_t mark_attack_percent_per_stack = 0;  // pre-action hit share of source ATK
  uint64_t source_attack = 0;          // source ATK snapshot for mark ticks
  uint64_t source_uid = 0;             // mark owner for death-triggered cleanup
  int8_t source_slot = 0;              // source wire slot for logs
  uint8_t max_stacks = 1;              // stacking limit for mark/buff refresh
  int32_t heal_percent_per_turn = 0;   // heal-over-time share of max HP
  int32_t heal_taken_percent = 0;      // outgoing healing modifier on this target
  int32_t reflect_percent = 0;         // reflected share in basis points (100% = 10000)
  int32_t lifesteal_percent = 0;       // outgoing lifesteal modifier in basis points
  int32_t link_share_bp = 0;           // life-link extra share per linked ally (100% = 10000)
  int32_t dot_attack_percent_per_stack = 0;  // burn tick share of source ATK per stack
  bool is_undispellable = false;       // dispel cannot remove this debuff
  bool is_stun = false;                // skip the actor's turn while active
  bool is_silence = false;             // block skills but allow basic attacks
  bool is_curse = false;               // 38075 curse: only attacks own allies
};

struct BattleActor {
  uint32_t type_id = 0;
  std::string name;
  bool is_divine = false;  // 神宠: built from a `supergeneral` row
  // 精灵系别 (xml/general enchantType 1..8), used by the 111000..114000
  // trainer-specialization talent trees. 0 = unknown / legacy actors.
  uint8_t enchant_type = 0;
  uint16_t level = 1;
  uint32_t max_hp = 0;
  uint32_t hp = 0;
  uint32_t attack = 0;
  uint32_t speed = 0;

  // M46 runtime fields. The legacy 1v1 callers leave these at their defaults;
  // MakeActor/MakeEnemy fill the placement fields and the team layer assigns
  // uids on Add().
  uint64_t uid = 0;
  uint8_t camp = 0;        // 0 player, 1 enemy
  int8_t slot = 0;         // wire slot: 1..10 player, -1..-10 enemy; 0 = auto on Add
  uint32_t effect_id = 0;  // wire +0x48 harm (keep 0 for normal spirits)
  uint64_t damage_dealt = 0;  // wire +0x40 extra / settlement damage
  uint32_t anger = 0;
  uint32_t energy_max = 0;
  std::vector<uint32_t> skill_ids;
  // Raw XML slot values: indices 0..11 = skill1..skill12, index 12 = skill100.
  // Battle uses index 0 as normal skill and index 1 as ultimate; later slots
  // are passive/talent candidates.
  std::array<uint16_t, 13> skill_slots{};
  // M46d auxiliary passives. Awake ids use their own namespace and must be
  // resolved via SkillCatalog::FindAwake; medal ids alias main-table rows.
  // Both stay empty for existing seeded battles so behavior is unchanged.
  std::vector<uint16_t> awake_skill_ids;
  std::vector<uint16_t> medal_skill_ids;
  std::vector<uint16_t> medal_combination_ids;
  // M46i talent points unlocked by this role (all living team members share
  // the same list); empty for enemies and untouched roles.
  std::vector<uint32_t> talent_point_ids;
  // 训练师专精 id (0 = none, 1001..1004) shared by the role's team. The
  // 111000..114000 talent trees scale their stat bonus by whether this
  // actor's enchant_type matches the specialization pair.
  uint16_t trainer_special_id = 0;
  // M49b battle trainer skill passives (types 3..6), derived by
  // MakePlayerActor from xml/item/battle_trainer_attr. All zero = inactive.
  int32_t trainer_crush_chance_bp = 0;      // type 3: chance for bonus damage
  uint8_t trainer_crush_multiplier = 0;     // type 3: 0 off, 3 or 4
  int32_t trainer_shield_reduction_bp = 0;  // type 4: shield damage reduction
  int32_t trainer_round_slow_points = 0;    // type 5: speed points per round
  uint8_t trainer_round_slow_targets = 0;   // type 5: 2 or 4 random enemies
  int32_t trainer_control_cleanse_bp = 0;   // type 6: cleanse chance on hit
  uint8_t revive_charges = 0;
  uint16_t revive_hp_percent = 100;
  uint8_t revive_anger_percent = 100;  // 43022: revive restores 50% anger
  uint32_t revive_skill_id = 0;
  bool revive_blocked = false;  // set by anti-revive hits (37202/47199)
  uint8_t charge_left = 0;      // remaining charge turns before release
  uint16_t charge_skill_id = 0; // skill being charged
  uint32_t chakra = 0;          // current chakra pool (0 = no chakra resource)
  uint32_t chakra_max = 0;      // chakra cap installed by chakra passives
  uint32_t chakra_cost_attack = 0;   // chakra cost per attack action
  uint32_t chakra_cost_damaged = 0;  // chakra cost per incoming hit
  int32_t chakra_mitigation_bp = 0;  // share of incoming hit mitigated (100% = 10000)
  int32_t chakra_attack_multiplier_bp = 10000;  // outgoing attack multiplier
  uint16_t special_revive_skill_id = 0;  // 47193/38085/37236/47234 passive
  uint8_t special_revive_kind = 0;  // 1=edo two-stage, 2=edo repair, 3=star core
  uint8_t special_revive_stage = 0;  // form-specific stage
  uint8_t repair_left = 0;           // 1 while in the untargetable repair state
  uint8_t special_state_round = 0;   // round when repair/core state started
  uint16_t dodge_bp = 0;  // percentage dodge chance, 10000 = 100%
  int32_t hit_bp = 0;       // accuracy points subtracted from the target dodge
  int32_t tenacity_bp = 0;  // control/tenacity points from talent trees
  int32_t stun_resist_bp = 0;  // stun-resistance points from talent trees
  bool control_immune = false;  // 37257/47255 moon: immune to control and ghost marks
  bool moon_guard = false;      // 37257/47255 moon: lethal damage leaves 1 HP
  bool lunar_stance = false;    // 37259 月之誓约: toggling full/new moon
  uint8_t lunar_phase = 0;      // 0 = full moon, 1 = new moon
  bool lunar_protect = false;   // 37259 full-moon protected ally (1 HP floor)
  uint8_t duel_guard_hits = 0;  // 37137/47137: remaining duel hits fully ignored
  bool duel_last_stand_used = false;  // 37137/47137: once per life
  bool clone_applied = false;         // 17337/27337: on-enter enemy copy fired
  bool clone_flash = false;           // 27337: copied flash variant
  uint8_t clone_advance_level = 0;    // 5/10/15/20/25/30 from clone upgrades
  uint32_t clone_source_type_id = 0;  // appearance copied from this enemy type
  bool necrozma_stance = false;       // 38014 ultimate moon stance
  bool necrozma_day = false;          // 38015 ultimate sun form upgrade
  uint8_t necrozma_form = 0;          // 0 = moon, 1 = day
  bool necrozma_blessed = false;      // 38014 blessing: lethal damage leaves 1 HP
  bool divine_domain = false;         // 38017 神之领域: hostile skill effects immune
  bool action_ignore_invulnerability = false;  // 38074 per-action 5% vs 神宠
  uint32_t flame_hits = 0;            // 38074 attack count for execute chance
  uint32_t ko_hits = 0;               // 47138 K.O attack count for execute chance
  // 37141/47139 修养生息: outside duel, 50% chance to negate an enemy basic
  // attack or ultimate direct damage. 1 = 37141, 2 = 47139 (cannot negate
  // damage from a 神宠 source).
  uint8_t rest_recovery_mode = 0;
  uint8_t ghost_servants = 0;         // 38075 servants created from duel kills
  std::vector<BattleBuff> buffs;
};

struct BattleLogEntry {
  uint8_t round = 0;
  uint8_t actor = 0;   // 0 = player, 1 = enemy
  uint32_t damage = 0;
  uint32_t hp_left = 0;
  int8_t target_slot = 0;
  uint16_t action_id = 0;
  uint16_t flags = 0;
  uint64_t heal = 0;
  bool lethal = false;
  int8_t actor_slot = 0;
  uint16_t skill_id = 0;
  bool revived = false;  // internal marker for on-revive passive refresh
  // Internal marker only: never serialized into p_fighter/p_action wire frames.
  bool critical = false;
};

struct BattleResult {
  bool win = false;
  uint64_t seed = 0;
  uint32_t exp = 0;
  uint32_t gold = 0;
  // Star rating inputs: the HP the team kept and the number of rounds fought.
  uint8_t rounds = 0;
  uint32_t player_hp_left = 0;
  uint32_t player_max_hp = 0;
  uint64_t player_damage = 0;  // player team damage dealt (sum of HP loss logs)
  std::vector<BattleLogEntry> log;
};

struct BattleStats {
  uint64_t max_hp = 0;
  uint64_t hp = 0;
  uint64_t attack = 0;
  uint64_t defense = 0;
  uint64_t armor = 0;        // armor bonus
  uint64_t armor_break = 0;  // armor-break amount
  uint64_t magic_resist = 0;
  uint64_t magic_pen = 0;
  int32_t crit = 0;          // crit points (10000 = 100%)
  int32_t dodge_bp = 0;
  int32_t hit_bp = 0;
  int32_t tenacity_bp = 0;
  int32_t stun_resist_bp = 0;
  uint64_t speed = 0;
  int32_t damage_taken_percent = 0;
  int32_t damage_dealt_percent = 0;
};

// Deterministic damage roll shared by basic attacks and duel attacks.
// `damage_type` follows SkillDef::damage_type: 5..8 consume armor_break,
// 1..4 consume magic_pen, and 0 consumes neither. Penetration only reduces the
// built-in defense mitigation (defender_max_hp / 40) and never goes below zero.
uint64_t DamageFromRoll(uint64_t attack, uint64_t defender_max_hp, uint64_t roll,
                        int32_t damage_taken_percent,
                        uint64_t armor_break = 0, uint64_t magic_pen = 0,
                        uint8_t damage_type = 0);

// Keeps the wire/domain actor fields and runtime buff modifiers separate from
// stored state. No client-side buff display config is consulted here: the
// server is authoritative for all numbers.
class StatsResolver {
 public:
  struct DamageResult {
    uint64_t hp_loss = 0;
    uint64_t shield_absorbed = 0;
    uint64_t dealt_damage = 0;
    bool lethal = false;
    bool revived = false;
    uint32_t revived_hp = 0;
  };

  BattleStats Resolve(const BattleActor& actor) const;
  static uint64_t ScaleByPercent(uint64_t base, int32_t percent);
  // Applies the target's damage-taken modifiers, consumes shield charges, and
  // removes the target's HP. Returns the HP loss and absorbed damage.
  // `damage_type` follows SkillDef::damage_type (1..4 magic, 5..8 physical,
  // 0 special): typed hits subtract the defender's resolved magic_resist or
  // armor from the post-% damage, flooring at 1 when mitigation applies.
  DamageResult ApplyDamage(BattleActor& target, uint64_t raw,
                           bool ignore_mitigation = false,
                           uint8_t damage_type = 0) const;
};

// Ordered 6v6 roster. Add() fills a missing uid/slot deterministically so a
// replay is stable for a given seed and team order.
struct BattleTeam {
  uint8_t camp = 0;
  std::array<BattleActor, kMaxBattleTeamSize> members{};
  size_t count = 0;

  bool Add(BattleActor actor);
  bool Empty() const { return count == 0; }
  bool AllDead() const;
  uint64_t TotalDamage() const;
  uint64_t TotalHp() const;
  uint64_t TotalMaxHp() const;
  BattleActor* FindBySlot(int8_t slot);
  const BattleActor* FindBySlot(int8_t slot) const;
  BattleActor* FirstAlive();
  const BattleActor* FirstAlive() const;
};

// Reserved buff id for effects created by a medal formation (1..7).
inline constexpr uint32_t MedalCombinationBuffId(uint16_t combination_id) {
  return 0x4D430000u | static_cast<uint32_t>(combination_id);
}

// Reserved buff id for awakeSkill effects. Low 16 bits retain the awake id so
// action logs still show it while avoiding collisions with main skill buffs.
inline constexpr uint32_t AwakeSkillBuffId(uint16_t awake_id) {
  return 0x41000000u | static_cast<uint32_t>(awake_id);
}

// Reserved buff id for role talent point stat buffs (point ids are < 2^24).
inline constexpr uint32_t TalentPointBuffId(uint32_t point_id) {
  return 0x7A000000u | (point_id & 0x00FFFFFFu);
}

// Reserved buff id for trainer battle-skill passives (1 attack, 2 defense).
inline constexpr uint32_t TrainerProfBuffId(uint8_t skill_type) {
  return 0x4D480000u | static_cast<uint32_t>(skill_type);
}

// Applies active medal formations to every living member of `team`. Active
// ids come from BattleActor::medal_combination_ids; duplicate ids are applied
// once. Does nothing when the actors have no formations.
void ApplyMedalCombinations(const SkillCatalog& skills, BattleTeam& team);

// Applies awakeSkill on-enter stat/aura/crit passives to every living member
// of `team` using BattleActor::awake_skill_ids. Does nothing for empty slots.
void ApplyAwakeStartup(const SkillCatalog& skills, BattleTeam& team);

// Applies the role's unlocked roletalent point effects using
// BattleActor::talent_point_ids. Unconditional flat stat/percent rows become
// permanent buffs (or direct HP/dodge/accuracy fields); conditional and
// per-round rows are handled by ApplyTalentBattlePassives below. Does nothing
// for empty lists.
void ApplyTalentPassives(const SkillCatalog& skills, BattleTeam& team);

// Phase for conditional/per-round talent rows that need live battle state.
// kOnEnter installs on-enter enemy debuffs and positional/team-count rows;
// kRoundStart re-evaluates team-count conditions and applies per-round energy
// or stacking penetration; kRoundEnd applies per-round healing and logs.
enum class TalentPassivePhase : uint8_t {
  kOnEnter = 0,
  kRoundStart = 1,
  kRoundEnd = 2,
};

// Applies conditional and per-round roletalent effects once per team (unique
// point ids are deduplicated across members). `log` receives heal entries for
// kRoundEnd and may be null when only state assertions are needed.
void ApplyTalentBattlePassives(const SkillCatalog& skills, BattleTeam& own,
                               BattleTeam& foe, TalentPassivePhase phase,
                               uint8_t round,
                               std::vector<BattleLogEntry>* log);

// Control resistance: tenacity reduces all control chances; stun resistance
// additionally reduces stun (not silence) chances. Both are basis-point
// values (10000 = 100%). Returns the post-resistance chance in basis points;
// `chance_bp <= 0` follows the existing "guaranteed" convention.
inline int32_t ControlResistBp(const BattleActor& target, bool is_stun) {
  int64_t resist = target.tenacity_bp;
  if (is_stun) resist += target.stun_resist_bp;
  if (resist <= 0) return 0;
  if (resist >= 10000) return 10000;
  return static_cast<int32_t>(resist);
}

inline int32_t ScaleControlChanceBp(int32_t chance_bp,
                                    const BattleActor& target, bool is_stun) {
  const int32_t base = chance_bp <= 0 ? 10000 : std::min(chance_bp, 10000);
  const int32_t resist = ControlResistBp(target, is_stun);
  if (resist <= 0) return base;
  return static_cast<int32_t>(
      static_cast<int64_t>(base) * static_cast<int64_t>(10000 - resist) /
      10000);
}

// Scales a base stat by level (8% of base per level above 1).
uint32_t ScaleStat(uint32_t base, uint16_t level);

BattleActor MakeActor(const GerProto& proto, uint16_t level);
// Player-side actor: MakeActor at the spirit's level, the spirit's aptitude
// attr_addition (xml/ger_intelligence/ger_intelligence_level, per 10000) applied
// to attack/HP, then the role's unlocked battle trainer skill bonuses
// (xml/item/battle_trainer_attr type 1/2). `intelligence_lv` is
// Ger::intelligence_lv (1-based; 0/unknown means no aptitude bonus).
BattleActor MakePlayerActor(const Catalog& catalog, const Role& role,
                            const GerProto& proto, uint16_t level,
                            uint8_t intelligence_lv);
BattleActor MakeEnemy(const Catalog& catalog, const DungeonProto& dungeon);
// Shared with the special dungeons, which carry the same `dungeon_icon` /
// `dungeon_level` pair without a DungeonProto.
BattleActor MakeEnemy(const Catalog& catalog, uint32_t enemy_type_id, uint16_t enemy_level);

// Legacy 1v1 entry point kept byte-for-byte compatible with the existing world
// handlers until they migrate to ResolveTeamBattle.
BattleResult ResolveBattle(const BattleActor& player, const BattleActor& enemy,
                           uint64_t seed, uint32_t reward_exp, uint32_t reward_gold);

// Deterministic 6v6 simulation. Both teams are copied; dead members are skipped,
// living members act in speed order (ties by camp, slot, uid), and each actor
// attacks the first living opponent. When `skills` is supplied and an actor has
// skill slots/skill_ids, slot 0 is used as the normal skill and slot 1 as the
// ultimate (once anger reaches 100, or immediately with an on-enter +100 energy
// skill). Passive slots 2..12 schedule energy, aura, reflect and revive effects
// once at battle start.
BattleResult ResolveTeamBattle(const BattleTeam& player, const BattleTeam& enemy,
                               uint64_t seed, uint32_t reward_exp, uint32_t reward_gold,
                               const SkillCatalog* skills = nullptr);

// 17337/27337 clone I plus 17333-17338/27333-27338 upgrades: returns the
// copied advancement level (5..30), or 0 when the actor has no clone skill.
uint8_t ResolveCloneAdvanceLevel(const BattleActor& actor);

// 38074 flame space execute chance after `attack_count` attacks: starts at 1%
// and gains +1% per 10 attacks (10000 = 100%).
int32_t FlameExecuteChanceBp(uint32_t attack_count);

// 0 for a loss, 1-3 for a win. None of the decrypted tables carries the real
// star formula, so the server scores what the settlement page can show: the HP
// the team kept (>= 80% is three stars, >= 40% two, anything else one). The
// round count is persisted alongside but does not score yet.
uint8_t BattleStars(const BattleResult& result);

}  // namespace pkq

#endif  // PKQ_BATTLE_HPP_
