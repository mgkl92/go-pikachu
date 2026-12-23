// Data-driven skill metadata and effect planning. The generated table in
// skill_effects_generated.hpp is produced from xml/skill/skill by
// tools/skill_coverage.py; descriptions are never parsed on the server at runtime.
#ifndef PKQ_SKILL_ENGINE_HPP_
#define PKQ_SKILL_ENGINE_HPP_

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include <random>

#include "pkq/battle.hpp"
#include "pkq/catalog.hpp"
#include "pkq/skill_effects_generated.hpp"

namespace pkq {

// Merged view of one skill row: table text from Catalog plus the generated
// classification/parameter metadata.
struct SkillDef {
  uint16_t id = 0;
  std::string name;
  std::string description;
  uint8_t damage_type = 0;
  SkillFamily primary_family = SkillFamily::kUnknown;
  SkillTargetShape target_shape = SkillTargetShape::kSingle;
  uint32_t family_mask = 0;
  uint64_t tag_mask = 0;
  uint64_t stat_mask = 0;
  int32_t ratio_bp = 0;     // 100% = 10000
  int32_t ratio2_bp = 0;
  int32_t percent_bp = 0;
  int32_t percent2_bp = 0;
  int32_t chance_bp = 0;
  int32_t flat_value = 0;
  int32_t energy_value = 0;  // signed energy delta parsed from "N点能量"
  int16_t charge_count = 0;  // shield/jade charge count from description
  int32_t reflect_bp = 0;
  int32_t multiplier_bp = 0;
  uint32_t timing_mask = 0;
  uint32_t condition_mask = 0;
  int16_t duration = 0;
  int16_t times = 0;
  int16_t charge_turns = 0;  // charge turns before release (0 = not a charge skill)
  int32_t chakra_max = 0;           // chakra resource cap (0 = no chakra pool)
  int32_t chakra_cost_attack = 0;   // chakra spent per attack
  int32_t chakra_cost_damaged = 0;  // chakra spent per incoming hit

  [[nodiscard]] bool HasFamily(SkillFamily family) const {
    return (family_mask & (1u << static_cast<uint8_t>(family))) != 0;
  }
  [[nodiscard]] bool HasTag(uint64_t tag_mask_bit) const {
    return (tag_mask & tag_mask_bit) != 0;
  }
  [[nodiscard]] bool HasStat(uint64_t stat_mask_bit) const {
    return (stat_mask & stat_mask_bit) != 0;
  }
  [[nodiscard]] bool HasTiming(uint32_t timing_mask_bits) const {
    return (timing_mask & timing_mask_bits) != 0;
  }
  [[nodiscard]] bool HasCondition(uint32_t condition_mask_bits) const {
    return (condition_mask & condition_mask_bits) != 0;
  }
};

// Lookup over the generated table without requiring a loaded Catalog. Returns
// nullptr for an id outside the table.
const GeneratedSkillEffect* FindGeneratedSkill(uint16_t id);

// Skill definitions keyed by skillID. `catalog` may be null in unit tests; when
// present, the table's localized name/description are attached to each row.
class SkillCatalog {
 public:
  explicit SkillCatalog(const Catalog* catalog = nullptr);

  [[nodiscard]] const SkillDef* Find(uint16_t id) const;
  [[nodiscard]] const std::vector<SkillDef>& skills() const { return skills_; }
  [[nodiscard]] size_t CatalogOnlyCount() const { return catalog_only_count_; }
  [[nodiscard]] size_t GeneratedOnlyCount() const { return generated_only_count_; }

 private:
  std::vector<SkillDef> skills_;
  std::unordered_map<uint16_t, SkillDef> by_id_;
  size_t catalog_only_count_ = 0;
  size_t generated_only_count_ = 0;
};

enum class SkillPrimitiveKind : uint8_t {
  kDamage = 0,
  kMultiHit,
  kHeal,
  kShield,
  kStatBuff,
  kStatDebuff,
  kBuffDebuff,
  kControl,
  kLifesteal,
  kReflect,
  kRevive,
  kEnergy,
  kDispel,
  kComboChase,
  kAura,
  kTrigger,
  kConditional,
  kPassive,
  kSpecial,
};

// One effect primitive derived from the generated family/tag/parameter masks.
// This is intentionally a metadata plan; the battle executor applies concrete
// formulas to targets and logs.
struct SkillPrimitive {
  SkillPrimitiveKind kind = SkillPrimitiveKind::kSpecial;
  SkillTargetShape target_shape = SkillTargetShape::kSingle;
  int32_t basis_points = 0;  // 100% = 10000
  int32_t chance_bp = 0;
  int32_t flat_value = 0;
  int32_t energy_value = 0;
  int16_t charge_count = 0;
  int32_t reflect_bp = 0;
  int16_t duration = 0;
  int16_t times = 1;
  uint64_t stat_mask = 0;
};

std::vector<SkillPrimitive> BuildSkillPrimitives(const SkillDef& def);

// Result of executing one skill cast. The server remains authoritative: this
// updates actor/team HP, buffs and logs; the client only plays the resulting
// action stream.
struct SkillCastResult {
  bool cast = false;
  uint64_t total_damage = 0;
  uint64_t total_heal = 0;
  int64_t energy_gain = 0;
  std::vector<BattleLogEntry> log;
};

// Optional outgoing modifiers supplied by the battle scheduler, e.g. a
// passive that raises ultimate damage or a low-HP target conditional.
struct SkillCastModifiers {
  int32_t damage_bp = 10000;          // outgoing damage scale, 100% = 10000
  int32_t low_hp_threshold_bp = 0;   // target HP share threshold, 100% = 10000
  int32_t low_hp_damage_bp = 10000;  // multiplier when below the threshold
  // A stacking mark carried by a passive: targets already marked take this
  // outgoing damage multiplier (e.g. 38064 凤炎 -> 380%).
  uint32_t marked_target_buff_id = 0;
  int32_t marked_target_damage_bp = 10000;
  bool ignore_mitigation = false;  // ignores invulnerability / damage-reduction buffs
  // 38074 炼炎加持: this action's 5% ignore-invulnerability only applies when
  // the target is a 神宠 (`BattleActor::is_divine`).
  bool ignore_invulnerability_vs_divine = false;
  bool anti_revive = false;        // hits block the target's revive passives
};

// Applies a stacking mark buff to one target. Exposed for battle scheduling.
BattleBuff* FindOrAddMarkBuff(BattleActor& target, uint32_t buff_id,
                              int32_t speed_percent_per_stack,
                              int32_t attack_percent_per_stack,
                              int16_t duration, uint8_t max_stacks,
                              int8_t source_slot, uint64_t source_attack);

// Applies the immediate primitives of `skill` to the supplied teams using a
// caller-owned seeded RNG. Triggered/passive/conditional wrappers are metadata
// for the battle scheduler; this function executes the concrete effect part
// (damage, heal, buff/debuff, shield, control, dispel, energy, combo, revive).
// Filled when a successful dodge triggers an on-dodge damage redirect
// (37177 暗影诅咒 / 47175 幽影替身): a ghost-marked actor takes the hit
// instead, scaled by multiplier_bp.
struct DodgeRedirect {
  BattleActor* recipient = nullptr;
  uint16_t skill_id = 0;
  int32_t multiplier_bp = 0;
  [[nodiscard]] bool active() const {
    return recipient != nullptr && multiplier_bp > 10000;
  }
};

// Rolls self/team damage-negation passives (37195/47017/47195/43021/47194/
// 37096/47097) and the actor's percentage dodge chance for one incoming hit.
// Returns true when the hit is avoided. `attacker_team` is used to locate a
// ghost-marked redirect recipient; `redirect` is filled when the dodge passive
// redirects the hit (37177/47175).
bool TryNegateIncomingDamage(BattleActor& target, BattleTeam* target_team,
                             BattleActor& attacker, std::mt19937_64& rng,
                             BattleTeam* attacker_team = nullptr,
                             DodgeRedirect* redirect = nullptr);

// Propagates a direct hit through life-link marks (15034/17254/27254/27146/
// 17146): every other actor carrying a link mark from the same owner takes
// `damage * link_share_bp / 10000` extra damage. The extra damage does not
// recursively propagate. Returns the total extra HP lost and appends
// action_id=51 logs with the link skill id.
uint64_t ApplyLinkCascade(BattleActor& victim, BattleTeam& victim_side,
                          BattleTeam& other_side, uint64_t damage,
                          uint8_t round, std::vector<BattleLogEntry>& log);

// 38017 神之领域: hostile skill effects from non-divine pets are ignored by a
// target carrying the 38017 passive.
[[nodiscard]] bool DivineDomainBlocksSkillEffect(const BattleActor& target,
                                                 const BattleActor& source);

// 38015 sun marks: stack up to 20 on a target, ticking at the target's turn
// for `owner.attack * 8 * stacks` through the shared pre-action mark path.
void AddSunMark(BattleActor& target, const BattleActor& owner, int stacks);

// 38014 moon form: consume the target's sun marks and permanently add
// 8% * stacks damage-taken debuff (buff_id 38014) to the target.
void ConsumeMoonMark(BattleActor& target, const BattleActor& owner);

// Runs on-damaged passives of `victim` after an incoming hit has been applied.
// `victim_allies`/`victim_enemies` are the two sides from the victim's point of
// view. `from_skill` and `lethal` let each passive distinguish skill vs basic
// damage and lethal hits; the current 27235 linked-damage passive fires on any
// non-zero hit while a reflect buff is active. Appends logs with action_id 51
// and credits the produced damage to `victim.damage_dealt`.
uint64_t ApplyOnDamagedPassives(BattleActor& victim, BattleTeam& victim_allies,
                                BattleTeam& victim_enemies, BattleActor& attacker,
                                uint64_t damage_taken, bool from_skill,
                                bool lethal, std::mt19937_64& rng,
                                uint8_t round, std::vector<BattleLogEntry>& log);

SkillCastResult CastSkill(const SkillDef& skill, BattleActor& caster,
                          BattleTeam& allies, BattleTeam& enemies,
                          std::mt19937_64& rng, uint8_t round = 1,
                          const SkillCastModifiers* modifiers = nullptr);

}  // namespace pkq

#endif  // PKQ_SKILL_ENGINE_HPP_
