#include "pkq/skill_engine.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace pkq {

uint64_t ApplyTrainerCrushDamage(const BattleActor& attacker, uint64_t damage,
                                 std::mt19937_64& rng) {
  if (damage == 0 || attacker.trainer_crush_chance_bp <= 0 ||
      attacker.trainer_crush_multiplier < 2) {
    return damage;
  }
  const int32_t chance = std::max<int32_t>(
      0, std::min<int32_t>(10000, attacker.trainer_crush_chance_bp));
  std::uniform_int_distribution<int> dist(0, 9999);
  if (dist(rng) >= chance) return damage;
  const __uint128_t scaled =
      static_cast<__uint128_t>(damage) * attacker.trainer_crush_multiplier;
  if (scaled > std::numeric_limits<uint64_t>::max()) {
    return std::numeric_limits<uint64_t>::max();
  }
  return static_cast<uint64_t>(scaled);
}

void ApplyTrainerControlCleanse(BattleActor& target, std::mt19937_64& rng) {
  if (target.hp == 0 || target.trainer_control_cleanse_bp <= 0) return;
  bool has_control = false;
  for (const BattleBuff& buff : target.buffs) {
    if (buff.is_stun || buff.is_silence || buff.is_curse) {
      has_control = true;
      break;
    }
  }
  if (!has_control) return;
  const int32_t chance = std::max<int32_t>(
      0, std::min<int32_t>(10000, target.trainer_control_cleanse_bp));
  std::uniform_int_distribution<int> dist(0, 9999);
  if (dist(rng) >= chance) return;
  target.buffs.erase(
      std::remove_if(target.buffs.begin(), target.buffs.end(),
                     [](const BattleBuff& buff) {
                       return buff.is_stun || buff.is_silence ||
                              buff.is_curse;
                     }),
      target.buffs.end());
}

namespace {

bool HasFamilyMask(uint32_t mask, uint32_t bit) {
  return (mask & bit) != 0;
}

SkillPrimitive MakePrimitive(SkillPrimitiveKind kind, const SkillDef& def,
                             int32_t basis_points, int16_t times = 1) {
  SkillPrimitive primitive;
  primitive.kind = kind;
  primitive.target_shape = def.target_shape;
  primitive.basis_points = basis_points;
  primitive.chance_bp = def.chance_bp;
  primitive.flat_value = def.flat_value;
  primitive.energy_value = def.energy_value;
  primitive.charge_count = def.charge_count;
  primitive.reflect_bp = def.reflect_bp;
  primitive.duration = def.duration;
  primitive.times = times;
  primitive.stat_mask = def.stat_mask;
  return primitive;
}

}  // namespace

const GeneratedSkillEffect* FindGeneratedSkill(uint16_t id) {
  for (size_t i = 0; i < kGeneratedSkillEffectCount; ++i) {
    if (kGeneratedSkillEffects[i].id == id) return &kGeneratedSkillEffects[i];
  }
  return nullptr;
}

const GeneratedAwakeSkillEffect* FindGeneratedAwakeSkill(uint16_t id) {
  for (const GeneratedAwakeSkillEffect& effect : kGeneratedAwakeSkillEffects) {
    if (effect.id == id) return &effect;
  }
  return nullptr;
}

const GeneratedTalentPointEffect* FindGeneratedTalentPoint(uint32_t point_id) {
  for (const GeneratedTalentPointEffect& effect : kGeneratedTalentPointEffects) {
    if (effect.point_id == point_id) return &effect;
  }
  return nullptr;
}

const GeneratedMedalSkill* FindGeneratedMedalSkill(uint16_t skill_id) {
  for (const GeneratedMedalSkill& row : kGeneratedMedalSkills) {
    if (row.skill_id == skill_id) return &row;
  }
  return nullptr;
}

const GeneratedMedalCombinationEffect* FindGeneratedMedalCombination(uint16_t id) {
  for (const GeneratedMedalCombinationEffect& effect :
       kGeneratedMedalCombinationEffects) {
    if (effect.id == id) return &effect;
  }
  return nullptr;
}

const GeneratedZSkillEffect* FindGeneratedZSkill(uint16_t row_id) {
  for (const GeneratedZSkillEffect& effect : kGeneratedZSkillEffects) {
    if (effect.row_id == row_id) return &effect;
  }
  return nullptr;
}

const GeneratedZEquipItem* FindGeneratedZEquip(uint32_t item_id) {
  for (const GeneratedZEquipItem& item : kGeneratedZEquipItems) {
    if (item.item_id == item_id) return &item;
  }
  return nullptr;
}

SkillCatalog::SkillCatalog(const Catalog* catalog) {
  std::unordered_map<uint16_t, bool> seen;
  std::unordered_set<uint16_t> medal_ids;
  for (const GeneratedMedalSkill& row : kGeneratedMedalSkills) {
    medal_ids.insert(row.skill_id);
    medal_row_to_skill_[row.row_id] = row.skill_id;
  }
  skills_.reserve(kGeneratedSkillEffectCount);
  for (size_t i = 0; i < kGeneratedSkillEffectCount; ++i) {
    const GeneratedSkillEffect& generated = kGeneratedSkillEffects[i];
    SkillDef def;
    def.id = generated.id;
    def.source = SkillSource::kMain;
    def.source_mask = SkillSourceBit(SkillSource::kMain);
    if (medal_ids.count(generated.id) != 0) {
      def.source_mask |= SkillSourceBit(SkillSource::kMedal);
    }
    def.damage_type = generated.damage_type;
    def.primary_family = generated.primary_family;
    def.target_shape = generated.target_shape;
    def.family_mask = generated.family_mask;
    def.tag_mask = generated.tag_mask;
    def.stat_mask = generated.stat_mask;
    def.ratio_bp = generated.ratio_bp;
    def.ratio2_bp = generated.ratio2_bp;
    def.percent_bp = generated.percent_bp;
    def.percent2_bp = generated.percent2_bp;
    def.chance_bp = generated.chance_bp;
    def.flat_value = generated.flat_value;
    def.energy_value = generated.energy_value;
    def.charge_count = generated.charge_count;
    def.reflect_bp = generated.reflect_bp;
    def.multiplier_bp = generated.multiplier_bp;
    def.timing_mask = generated.timing_mask;
    def.condition_mask = generated.condition_mask;
    def.duration = generated.duration;
    def.times = generated.times;
    def.charge_turns = generated.charge_turns;
    def.chakra_max = generated.chakra_max;
    def.chakra_cost_attack = generated.chakra_cost_attack;
    def.chakra_cost_damaged = generated.chakra_cost_damaged;
    if (catalog != nullptr) {
      if (const SkillProto* proto = catalog->FindSkill(static_cast<uint16_t>(def.id))) {
        def.name = proto->name;
        def.description = proto->description;
      } else {
        ++generated_only_count_;
      }
    }
    if (seen.find(def.id) != seen.end()) continue;  // generated table must be unique
    seen[def.id] = true;
    by_id_[def.id] = def;
    skills_.push_back(std::move(def));
  }
  if (catalog != nullptr) {
    for (const auto& [id, proto] : catalog->skills()) {
      if (by_id_.find(id) != by_id_.end()) continue;
      ++catalog_only_count_;
      SkillDef def;
      def.id = id;
      def.name = proto.name;
      def.description = proto.description;
      def.damage_type = proto.damage_type;
      def.primary_family = SkillFamily::kUnknown;
      def.family_mask = kSkillFamilyMask_Unknown;
      by_id_[id] = def;
      skills_.push_back(std::move(def));
    }
  }
  for (uint16_t id : medal_ids) {
    if (by_id_.find(id) != by_id_.end()) medal_skill_ids_.insert(id);
  }

  // Awake skills keep their own namespace; 1101..1106 intentionally do not
  // overwrite the main-table rows in by_id_.
  awake_skills_.reserve(kGeneratedAwakeSkillEffectCount);
  for (const GeneratedAwakeSkillEffect& generated : kGeneratedAwakeSkillEffects) {
    SkillDef def;
    def.id = generated.id;
    def.source = SkillSource::kAwake;
    def.source_mask = SkillSourceBit(SkillSource::kAwake);
    def.value1 = generated.value1;
    def.value2 = generated.value2;
    def.primary_family = generated.primary_family;
    def.target_shape = generated.target_shape;
    def.family_mask = generated.family_mask;
    def.tag_mask = generated.tag_mask;
    def.stat_mask = generated.stat_mask;
    def.ratio_bp = generated.ratio_bp;
    def.ratio2_bp = generated.ratio2_bp;
    def.percent_bp = generated.percent_bp;
    def.percent2_bp = generated.percent2_bp;
    def.chance_bp = generated.chance_bp;
    def.flat_value = generated.flat_value;
    def.energy_value = generated.energy_value;
    def.reflect_bp = generated.reflect_bp;
    def.multiplier_bp = generated.multiplier_bp;
    def.timing_mask = generated.timing_mask;
    def.condition_mask = generated.condition_mask;
    def.duration = generated.duration;
    def.times = generated.times;
    if (catalog != nullptr) {
      if (const AwakeSkillProto* proto = catalog->FindAwakeSkill(generated.id)) {
        def.name = proto->name;
        def.description = proto->description;
      }
    }
    if (awake_by_id_.find(static_cast<uint16_t>(def.id)) != awake_by_id_.end()) {
      continue;
    }
    awake_by_id_[static_cast<uint16_t>(def.id)] = def;
    awake_skills_.push_back(std::move(def));
  }

  // Role talent point effects use pointid (11001..122030) and are not spirit
  // skill slots; ApplyTalentPassives applies active rows through this lookup.
  talent_points_.reserve(kGeneratedTalentPointEffectCount);
  for (const GeneratedTalentPointEffect& generated : kGeneratedTalentPointEffects) {
    SkillDef def;
    def.id = generated.point_id;
    def.level = generated.level;
    def.source = SkillSource::kTalentPoint;
    def.source_mask = SkillSourceBit(SkillSource::kTalentPoint);
    def.primary_family = generated.primary_family;
    def.target_shape = generated.target_shape;
    def.family_mask = generated.family_mask;
    def.tag_mask = generated.tag_mask;
    def.stat_mask = generated.stat_mask;
    def.ratio_bp = generated.ratio_bp;
    def.ratio2_bp = generated.ratio2_bp;
    def.percent_bp = generated.percent_bp;
    def.percent2_bp = generated.percent2_bp;
    def.chance_bp = generated.chance_bp;
    def.flat_value = generated.flat_value;
    def.energy_value = generated.energy_value;
    def.reflect_bp = generated.reflect_bp;
    def.multiplier_bp = generated.multiplier_bp;
    def.timing_mask = generated.timing_mask;
    def.condition_mask = generated.condition_mask;
    def.duration = generated.duration;
    def.times = generated.times;
    if (catalog != nullptr) {
      if (const TalentPointProto* proto = catalog->FindTalentPoint(generated.point_id)) {
        def.description = proto->description;
        if (const TalentProto* talent = catalog->FindTalent(proto->talent_id)) {
          def.name = talent->name;
        }
      }
    }
    if (talent_point_by_id_.find(def.id) != talent_point_by_id_.end()) continue;
    talent_point_by_id_[def.id] = def;
    talent_points_.push_back(std::move(def));
  }

  // Medal formation effects use their own id namespace (1..7) because the
  // medal_combination ids collide with low main-table skill ids.
  medal_combinations_.reserve(kGeneratedMedalCombinationEffectCount);
  for (const GeneratedMedalCombinationEffect& generated :
       kGeneratedMedalCombinationEffects) {
    SkillDef def;
    def.id = generated.id;
    def.source = SkillSource::kMedalCombination;
    def.source_mask = SkillSourceBit(SkillSource::kMedalCombination);
    def.primary_family = generated.primary_family;
    def.target_shape = generated.target_shape;
    def.family_mask = generated.family_mask;
    def.tag_mask = generated.tag_mask;
    def.stat_mask = generated.stat_mask;
    def.ratio_bp = generated.ratio_bp;
    def.ratio2_bp = generated.ratio2_bp;
    def.percent_bp = generated.percent_bp;
    def.percent2_bp = generated.percent2_bp;
    def.chance_bp = generated.chance_bp;
    def.flat_value = generated.flat_value;
    def.energy_value = generated.energy_value;
    def.reflect_bp = generated.reflect_bp;
    def.multiplier_bp = generated.multiplier_bp;
    def.timing_mask = generated.timing_mask;
    def.condition_mask = generated.condition_mask;
    def.duration = generated.duration;
    def.times = generated.times;
    if (catalog != nullptr) {
      if (const MedalCombinationProto* proto =
              catalog->FindMedalCombination(generated.id)) {
        def.name = proto->name;
        def.description = proto->description;
      }
    }
    if (medal_combination_by_id_.find(generated.id) !=
        medal_combination_by_id_.end()) {
      continue;
    }
    medal_combination_by_id_[generated.id] = def;
    medal_combinations_.push_back(std::move(def));
  }

  // Z/flash skills keep a separate id namespace (24 ids absent from the main
  // table). All 96 raw rows are exposed; (skill_id, level) keeps the first row
  // so the duplicate 27350 level-1 row 29 stays queryable only by row id.
  z_skills_.reserve(kGeneratedZSkillEffectCount);
  for (const GeneratedZSkillEffect& generated : kGeneratedZSkillEffects) {
    SkillDef def;
    def.id = generated.skill_id;
    def.row_id = generated.row_id;
    def.level = generated.level;
    def.source = SkillSource::kZSkill;
    def.source_mask = SkillSourceBit(SkillSource::kZSkill);
    def.primary_family = generated.primary_family;
    def.target_shape = generated.target_shape;
    def.family_mask = generated.family_mask;
    def.tag_mask = generated.tag_mask;
    def.stat_mask = generated.stat_mask;
    def.ratio_bp = generated.ratio_bp;
    def.ratio2_bp = generated.ratio2_bp;
    def.percent_bp = generated.percent_bp;
    def.percent2_bp = generated.percent2_bp;
    def.chance_bp = generated.chance_bp;
    def.flat_value = generated.flat_value;
    def.energy_value = generated.energy_value;
    def.reflect_bp = generated.reflect_bp;
    def.multiplier_bp = generated.multiplier_bp;
    def.timing_mask = generated.timing_mask;
    def.condition_mask = generated.condition_mask;
    def.duration = generated.duration;
    def.times = generated.times;
    if (catalog != nullptr) {
      if (const ZSkillProto* proto = catalog->FindZSkillRow(generated.row_id)) {
        def.name = proto->name;
        def.description = proto->description;
      }
    }
    const uint32_t level_key =
        (static_cast<uint32_t>(generated.skill_id) << 8) | generated.level;
    z_skill_by_level_.emplace(level_key, def);
    z_skill_by_row_[generated.row_id] = def;
    z_skills_.push_back(std::move(def));
  }
}

const SkillDef* SkillCatalog::Find(uint16_t id) const {
  const auto it = by_id_.find(id);
  return it == by_id_.end() ? nullptr : &it->second;
}

const SkillDef* SkillCatalog::FindAwake(uint16_t id) const {
  const auto it = awake_by_id_.find(id);
  return it == awake_by_id_.end() ? nullptr : &it->second;
}

const SkillDef* SkillCatalog::FindTalentPoint(uint32_t point_id) const {
  const auto it = talent_point_by_id_.find(point_id);
  return it == talent_point_by_id_.end() ? nullptr : &it->second;
}

const SkillDef* SkillCatalog::FindMedalSkill(uint16_t skill_id) const {
  if (medal_skill_ids_.find(skill_id) == medal_skill_ids_.end()) return nullptr;
  return Find(skill_id);
}

const SkillDef* SkillCatalog::FindMedalSkillByRow(uint16_t row_id) const {
  const auto it = medal_row_to_skill_.find(row_id);
  if (it == medal_row_to_skill_.end()) return nullptr;
  return FindMedalSkill(it->second);
}

const SkillDef* SkillCatalog::FindMedalCombination(uint16_t id) const {
  const auto it = medal_combination_by_id_.find(id);
  return it == medal_combination_by_id_.end() ? nullptr : &it->second;
}

const SkillDef* SkillCatalog::FindZSkill(uint16_t skill_id, uint8_t level) const {
  const uint32_t key = (static_cast<uint32_t>(skill_id) << 8) | level;
  const auto it = z_skill_by_level_.find(key);
  return it == z_skill_by_level_.end() ? nullptr : &it->second;
}

const SkillDef* SkillCatalog::FindZSkillByRow(uint16_t row_id) const {
  const auto it = z_skill_by_row_.find(row_id);
  return it == z_skill_by_row_.end() ? nullptr : &it->second;
}

std::vector<SkillPrimitive> BuildSkillPrimitives(const SkillDef& def) {
  std::vector<SkillPrimitive> out;
  const int32_t damage_basis = def.ratio_bp != 0 ? def.ratio_bp : def.percent_bp;
  const bool has_damage =
      def.primary_family != SkillFamily::kAura &&
      (HasFamilyMask(def.family_mask, kSkillFamilyMask_DamageSingle) ||
       HasFamilyMask(def.family_mask, kSkillFamilyMask_DamageAoe) ||
       HasFamilyMask(def.family_mask, kSkillFamilyMask_MultiHit));
  const bool charge_multi_hit =
      def.HasTag(kSkillTagMask_Charge) && def.times > 1;
  if (has_damage) {
    if (HasFamilyMask(def.family_mask, kSkillFamilyMask_MultiHit) ||
        charge_multi_hit) {
      out.push_back(MakePrimitive(SkillPrimitiveKind::kMultiHit, def, damage_basis,
                                  std::max<int16_t>(1, def.times)));
    } else {
      out.push_back(MakePrimitive(SkillPrimitiveKind::kDamage, def, damage_basis));
    }
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_Lifesteal)) {
    const int32_t lifesteal_basis = def.percent2_bp != 0 ? def.percent2_bp : def.percent_bp;
    out.push_back(MakePrimitive(SkillPrimitiveKind::kLifesteal, def, lifesteal_basis));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_Heal)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kHeal, def, damage_basis));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_Shield)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kShield, def, damage_basis));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_StatDebuff)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kStatDebuff, def, damage_basis));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_StatBuff)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kStatBuff, def, damage_basis));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_BuffDebuff)) {
    const int32_t dot_basis = def.percent2_bp != 0 ? def.percent2_bp : def.percent_bp;
    out.push_back(MakePrimitive(SkillPrimitiveKind::kBuffDebuff, def, dot_basis));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_Control)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kControl, def, def.percent_bp));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_Reflect)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kReflect, def, def.reflect_bp));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_Revive)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kRevive, def, def.percent_bp));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_Energy)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kEnergy, def, damage_basis));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_Dispel)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kDispel, def, 0));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_ComboChase)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kComboChase, def, def.ratio_bp,
                                std::max<int16_t>(1, def.times)));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_Aura)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kAura, def, damage_basis));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_Trigger)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kTrigger, def, damage_basis));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_Conditional)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kConditional, def, damage_basis));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_Passive)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kPassive, def, damage_basis));
  }
  if (HasFamilyMask(def.family_mask, kSkillFamilyMask_Special)) {
    out.push_back(MakePrimitive(SkillPrimitiveKind::kSpecial, def, damage_basis));
  }
  return out;
}


namespace {

bool RollBasisPoints(int32_t chance_bp, std::mt19937_64* rng) {
  if (chance_bp <= 0) return true;
  std::uniform_int_distribution<int> dist(0, 9999);
  return dist(*rng) < std::min<int>(chance_bp, 10000);
}

std::vector<BattleActor*> AliveMembers(BattleTeam& team) {
  std::vector<BattleActor*> out;
  for (size_t i = 0; i < team.count; ++i) {
    if (team.members[i].hp > 0) out.push_back(&team.members[i]);
  }
  return out;
}

bool IsFriendlyPrimitive(SkillPrimitiveKind kind) {
  switch (kind) {
    case SkillPrimitiveKind::kHeal:
    case SkillPrimitiveKind::kShield:
    case SkillPrimitiveKind::kStatBuff:
    case SkillPrimitiveKind::kReflect:
    case SkillPrimitiveKind::kEnergy:
    case SkillPrimitiveKind::kRevive:
      return true;
    default:
      return false;
  }
}

int RandomTargetCount(const SkillDef& def) {
  if (def.HasTag(kSkillTagMask_TargetRandom1)) return 1;
  if (def.HasTag(kSkillTagMask_TargetRandom2)) return 2;
  if (def.HasTag(kSkillTagMask_TargetRandom3)) return 3;
  if (def.HasTag(kSkillTagMask_TargetRandom4)) return 4;
  if (def.HasTag(kSkillTagMask_TargetRandom6)) return 6;
  return 0;
}

std::vector<BattleActor*> SelectTargets(const SkillDef& def,
                                        SkillPrimitiveKind kind,
                                        BattleActor& caster, BattleTeam& allies,
                                        BattleTeam& enemies, std::mt19937_64& rng) {
  if (kind == SkillPrimitiveKind::kEnergy ||
      kind == SkillPrimitiveKind::kRevive) {
    return {&caster};
  }
  const bool friendly = IsFriendlyPrimitive(kind) ||
                        (kind == SkillPrimitiveKind::kDispel &&
                         !def.HasTag(kSkillTagMask_TargetEnemy));
  BattleTeam& source = friendly ? allies : enemies;
  std::vector<BattleActor*> alive = AliveMembers(source);
  if (kind == SkillPrimitiveKind::kDispel && !friendly) {
    // Dispel still acts on the living enemy team even when the caster is not
    // on the ally side.
  }
  if (alive.empty()) {
    if (friendly && kind != SkillPrimitiveKind::kHeal) return {&caster};
    return {};
  }
  if (kind == SkillPrimitiveKind::kDispel &&
      def.HasTag(kSkillTagMask_TargetEnemy)) {
    if (def.target_shape == SkillTargetShape::kAoe ||
        def.HasTag(kSkillTagMask_TargetAll)) {
      return alive;
    }
    return {alive.front()};
  }
  if (friendly) {
    if (def.HasTag(kSkillTagMask_TargetAll) ||
        def.HasTag(kSkillTagMask_TeamEffect) ||
        def.target_shape == SkillTargetShape::kAoe) {
      return alive;
    }
    if (kind == SkillPrimitiveKind::kShield &&
        def.HasTag(kSkillTagMask_TargetAlly)) {
      std::uniform_int_distribution<size_t> pick(0, alive.size() - 1);
      return {alive[pick(rng)]};
    }
    if (def.HasTag(kSkillTagMask_TargetSelf) ||
        kind == SkillPrimitiveKind::kEnergy ||
        kind == SkillPrimitiveKind::kRevive) {
      return {&caster};
    }
    if (def.HasTag(kSkillTagMask_TargetAlly)) {
      return {alive.front()};
    }
    return {&caster};
  }
  // Hostile targeting.
  if (caster.lunar_stance && caster.lunar_phase == 1) return alive;
  if (def.HasTag(kSkillTagMask_TargetLowestHp)) {
    BattleActor* lowest = alive.front();
    for (BattleActor* actor : alive) {
      if (actor->hp < lowest->hp) lowest = actor;
    }
    return {lowest};
  }
  const int random_count = RandomTargetCount(def);
  if (random_count > 0 && random_count < static_cast<int>(alive.size())) {
    std::shuffle(alive.begin(), alive.end(), rng);
    alive.resize(static_cast<size_t>(random_count));
    return alive;
  }
  if (def.target_shape == SkillTargetShape::kAoe ||
      def.HasTag(kSkillTagMask_TargetAll)) {
    if (def.HasTag(kSkillTagMask_TargetFront) && alive.size() > 3) {
      alive.resize(3);
    } else if (def.HasTag(kSkillTagMask_TargetBack) && alive.size() > 3) {
      alive.erase(alive.begin(), alive.end() - 3);
    }
    return alive;
  }
  if (def.HasTag(kSkillTagMask_TargetSingle)) {
    return {alive.front()};
  }
  return {alive.front()};
}

void PushDamageLog(SkillCastResult* result, const SkillDef& skill,
                   uint8_t round, const BattleActor& caster,
                   const BattleActor& target, uint32_t damage, bool lethal) {
  BattleLogEntry entry;
  entry.round = round;
  entry.actor = caster.camp;
  entry.damage = damage;
  entry.hp_left = target.hp;
  entry.target_slot = target.slot;
  entry.action_id = 51;
  entry.flags = static_cast<uint16_t>(lethal ? 0x0030 : 0x0020);
  entry.lethal = lethal;
  entry.actor_slot = caster.slot;
  entry.skill_id = static_cast<uint16_t>(skill.id);
  result->log.push_back(entry);
}

void PushHealLog(SkillCastResult* result, const SkillDef& skill, uint8_t round,
                 const BattleActor& caster, const BattleActor& target,
                 uint64_t heal) {
  BattleLogEntry entry;
  entry.round = round;
  entry.actor = caster.camp;
  entry.damage = 0;
  entry.hp_left = target.hp;
  entry.target_slot = target.slot;
  entry.heal = heal;
  entry.actor_slot = caster.slot;
  entry.skill_id = static_cast<uint16_t>(skill.id);
  result->log.push_back(entry);
}

uint64_t ScaleBasis(uint64_t base, int32_t basis_points) {
  return static_cast<uint64_t>(
      static_cast<__uint128_t>(base) * static_cast<uint64_t>(basis_points) / 10000);
}

std::vector<uint32_t> PassiveSkillIds(const BattleActor& actor) {
  return CollectPassiveSkillIds(actor);
}

void ApplyOnDodgePassives(BattleActor& target) {
  // 43029 style dodge charge: a successful avoid prepares a doubled next hit.
  // Reuses the existing damage_negate roll without consuming extra RNG.
  for (uint32_t id : PassiveSkillIds(target)) {
    if (id == 0 || id > 0xFFFF) continue;
    const GeneratedSkillEffect* effect =
        FindGeneratedSkill(static_cast<uint16_t>(id));
    if (effect == nullptr) continue;
    if ((effect->timing_mask & kSkillTimingMask_OnDodge) == 0) continue;
    if ((effect->tag_mask & kSkillTagMask_DodgeCharge) == 0) continue;
    if (effect->multiplier_bp <= 10000) continue;
    const int32_t boost = effect->multiplier_bp / 100 - 100;
    target.buffs.erase(
        std::remove_if(target.buffs.begin(), target.buffs.end(),
                       [&](const BattleBuff& buff) {
                         return buff.buff_id == effect->id;
                       }),
        target.buffs.end());
    BattleBuff buff;
    buff.buff_id = effect->id;
    buff.is_debuff = false;
    buff.is_permanent = false;
    // Survives this round's end-of-round decrement and expires after the
    // following round so the next action is doubled.
    buff.turns_left = 2;
    buff.attack_percent += boost;
    target.buffs.push_back(buff);
  }
}

bool RollNegatePassive(BattleActor& carrier, bool require_team_tag,
                       BattleActor& attacker, std::mt19937_64& rng) {
  if (carrier.hp == 0) return false;
  for (uint32_t id : PassiveSkillIds(carrier)) {
    if (id == 0 || id > 0xFFFF) continue;
    const GeneratedSkillEffect* effect =
        FindGeneratedSkill(static_cast<uint16_t>(id));
    if (effect == nullptr) continue;
    if ((effect->tag_mask & kSkillTagMask_DamageNegate) == 0) continue;
    if (require_team_tag &&
        (effect->tag_mask & kSkillTagMask_TargetAlly) == 0) {
      continue;
    }
    if ((effect->timing_mask &
         (kSkillTimingMask_OnAttacked | kSkillTimingMask_OnDamaged)) == 0) {
      continue;
    }
    int32_t chance_bp = effect->chance_bp > 0 ? effect->chance_bp
                                              : effect->percent_bp;
    if (chance_bp <= 0) chance_bp = 10000;
    std::uniform_int_distribution<int> dist(0, 9999);
    if (dist(rng) >= std::min<int32_t>(10000, chance_bp)) continue;
    if (attacker.hp > 0 &&
        (effect->tag_mask & kSkillTagMask_NegateStun) != 0) {
      int32_t stun_chance = effect->percent2_bp > 0 ? effect->percent2_bp
                                                    : 10000;
      const int32_t effective =
          ScaleControlChanceBp(stun_chance, attacker, true);
      if (effective > 0 && dist(rng) < effective) {
        BattleBuff stun;
        stun.buff_id = effect->id;
        stun.is_debuff = true;
        stun.is_stun = true;
        stun.turns_left = 1;
        attacker.buffs.push_back(stun);
      }
    }
    return true;
  }
  return false;
}

}  // namespace

std::vector<uint32_t> CollectPassiveSkillIds(const BattleActor& actor) {
  std::vector<uint32_t> ids;
  bool has_slots = false;
  for (uint16_t slot : actor.skill_slots) {
    if (slot != 0) {
      has_slots = true;
      break;
    }
  }
  if (has_slots) {
    for (size_t slot = 2; slot < actor.skill_slots.size(); ++slot) {
      if (actor.skill_slots[slot] != 0) ids.push_back(actor.skill_slots[slot]);
    }
  } else if (actor.skill_ids.size() > 2) {
    for (size_t slot = 2; slot < actor.skill_ids.size(); ++slot) {
      if (actor.skill_ids[slot] != 0) ids.push_back(actor.skill_ids[slot]);
    }
  }
  for (uint16_t id : actor.medal_skill_ids) {
    if (id != 0) ids.push_back(id);
  }
  return ids;
}

std::vector<uint16_t> CollectAwakeSkillIds(const BattleActor& actor) {
  std::vector<uint16_t> ids;
  ids.reserve(actor.awake_skill_ids.size());
  for (uint16_t id : actor.awake_skill_ids) {
    if (id != 0) ids.push_back(id);
  }
  return ids;
}

bool TryNegateIncomingDamage(BattleActor& target, BattleTeam* target_team,
                             BattleActor& attacker, std::mt19937_64& rng,
                             BattleTeam* attacker_team,
                             DodgeRedirect* redirect) {
  bool dodged = false;
  const int32_t effective_dodge =
      std::max<int32_t>(0, std::min<int32_t>(10000, target.dodge_bp) -
                               attacker.hit_bp);
  if (effective_dodge > 0) {
    std::uniform_int_distribution<int> dist(0, 9999);
    if (dist(rng) < effective_dodge) {
      dodged = true;
    }
  }
  if (!dodged && RollNegatePassive(target, false, attacker, rng)) {
    dodged = true;
  }
  if (!dodged && target_team != nullptr) {
    for (size_t i = 0; i < target_team->count; ++i) {
      BattleActor& carrier = target_team->members[i];
      if (&carrier == &target || carrier.hp == 0) continue;
      if (RollNegatePassive(carrier, true, attacker, rng)) {
        dodged = true;
        break;
      }
    }
  }
  if (!dodged) return false;
  ApplyOnDodgePassives(target);
  if (redirect != nullptr) {
    for (uint32_t id : PassiveSkillIds(target)) {
      if (id == 0 || id > 0xFFFF) continue;
      const GeneratedSkillEffect* effect =
          FindGeneratedSkill(static_cast<uint16_t>(id));
      if (effect == nullptr) continue;
      if ((effect->timing_mask & kSkillTimingMask_OnDodge) == 0) continue;
      if ((effect->condition_mask & kSkillConditionMask_Dodge) == 0) continue;
      if ((effect->tag_mask & kSkillTagMask_DodgeCharge) != 0) continue;
      if (effect->multiplier_bp <= 10000) continue;
      BattleActor* recipient = nullptr;
      auto find_marked = [&](BattleTeam* team) {
        if (team == nullptr || recipient != nullptr) return;
        for (size_t i = 0; i < team->count; ++i) {
          BattleActor& candidate = team->members[i];
          if (&candidate == &target || candidate.hp == 0) continue;
          bool marked = false;
          for (const BattleBuff& buff : candidate.buffs) {
            if (buff.is_debuff && buff.buff_id == 37173) {
              marked = true;
              break;
            }
          }
          if (marked) {
            recipient = &candidate;
            return;
          }
        }
      };
      find_marked(target_team);
      find_marked(attacker_team);
      if (recipient != nullptr) {
        redirect->recipient = recipient;
        redirect->skill_id = effect->id;
        redirect->multiplier_bp = effect->multiplier_bp;
      }
      break;
    }
  }
  return true;
}

uint64_t ApplyLinkCascade(BattleActor& victim, BattleTeam& victim_side,
                          BattleTeam& other_side, uint64_t damage,
                          uint8_t round, std::vector<BattleLogEntry>& log) {
  if (damage == 0) return 0;
  struct LinkGroup {
    uint64_t source_uid = 0;
    uint16_t skill_id = 0;
    int32_t share_bp = 0;
    int8_t source_slot = 0;
    uint8_t owner_camp = 0;
    bool owner_found = false;
  };
  std::vector<LinkGroup> groups;
  for (const BattleBuff& buff : victim.buffs) {
    if (buff.link_share_bp <= 0) continue;
    bool seen = false;
    for (const LinkGroup& group : groups) {
      if (group.source_uid == buff.source_uid &&
          group.skill_id == buff.buff_id) {
        seen = true;
        break;
      }
    }
    if (seen) continue;
    LinkGroup group;
    group.source_uid = buff.source_uid;
    group.skill_id = static_cast<uint16_t>(buff.buff_id);
    group.share_bp = buff.link_share_bp;
    group.source_slot = buff.source_slot;
    group.owner_camp = buff.source_slot >= 0 ? 0 : 1;
    groups.push_back(group);
  }
  if (groups.empty()) return 0;
  auto find_owner = [&](uint64_t uid) -> BattleActor* {
    for (size_t i = 0; i < victim_side.count; ++i) {
      if (victim_side.members[i].uid == uid) return &victim_side.members[i];
    }
    for (size_t i = 0; i < other_side.count; ++i) {
      if (other_side.members[i].uid == uid) return &other_side.members[i];
    }
    return nullptr;
  };
  for (LinkGroup& group : groups) {
    BattleActor* owner = find_owner(group.source_uid);
    if (owner != nullptr) {
      group.source_slot = owner->slot;
      group.owner_camp = owner->camp;
      group.owner_found = true;
    }
  }
  StatsResolver resolver;
  uint64_t total_extra = 0;
  auto apply_to_actor = [&](BattleActor& actor) {
    if (&actor == &victim || actor.hp == 0) return;
    for (const LinkGroup& group : groups) {
      int32_t share_bp = 0;
      for (const BattleBuff& buff : actor.buffs) {
        if (buff.link_share_bp <= 0) continue;
        if (buff.source_uid != group.source_uid) continue;
        share_bp = std::max(share_bp, buff.link_share_bp);
      }
      if (share_bp <= 0) continue;
      const uint64_t extra_raw = std::max<uint64_t>(
          1, static_cast<uint64_t>(
                 static_cast<__uint128_t>(damage) *
                 static_cast<uint64_t>(share_bp) / 10000));
      const StatsResolver::DamageResult applied =
          resolver.ApplyDamage(actor, extra_raw);
      if (applied.hp_loss == 0 && applied.shield_absorbed == 0) continue;
      total_extra += applied.hp_loss;
      BattleLogEntry entry;
      entry.round = round;
      entry.actor = group.owner_camp;
      entry.damage = static_cast<uint32_t>(applied.hp_loss);
      entry.hp_left = actor.hp;
      entry.target_slot = actor.slot;
      entry.action_id = 51;
      entry.flags = static_cast<uint16_t>(
          applied.lethal ? 0x0030 : 0x0020);
      entry.lethal = applied.lethal;
      entry.actor_slot = group.source_slot;
      entry.skill_id = group.skill_id;
      log.push_back(entry);
      if (applied.revived && actor.hp > 0) {
        BattleLogEntry revive_log;
        revive_log.round = round;
        revive_log.actor = actor.camp;
        revive_log.hp_left = actor.hp;
        revive_log.target_slot = actor.slot;
        revive_log.actor_slot = actor.slot;
        revive_log.heal = applied.revived_hp;
        revive_log.skill_id = static_cast<uint16_t>(actor.revive_skill_id);
        revive_log.revived = true;
        log.push_back(revive_log);
      }
    }
  };
  for (size_t i = 0; i < victim_side.count; ++i) {
    apply_to_actor(victim_side.members[i]);
  }
  for (size_t i = 0; i < other_side.count; ++i) {
    apply_to_actor(other_side.members[i]);
  }
  return total_extra;
}

bool DivineDomainBlocksSkillEffect(const BattleActor& target,
                                   const BattleActor& source) {
  return target.divine_domain && !source.is_divine;
}

void AddSunMark(BattleActor& target, const BattleActor& owner, int stacks) {
  if (stacks <= 0 || target.hp == 0) return;
  if (DivineDomainBlocksSkillEffect(target, owner)) return;
  BattleBuff* existing = nullptr;
  for (BattleBuff& buff : target.buffs) {
    if (buff.buff_id == 38015 && buff.is_debuff) {
      existing = &buff;
      break;
    }
  }
  if (existing != nullptr) {
    existing->stacks = static_cast<uint8_t>(
        std::min<int>(20, static_cast<int>(existing->stacks) + stacks));
    existing->max_stacks = 20;
    existing->mark_attack_percent_per_stack = 800;
    existing->source_attack = owner.attack;
    existing->source_uid = owner.uid;
    existing->source_slot = owner.slot;
    return;
  }
  BattleBuff mark;
  mark.buff_id = 38015;
  mark.is_debuff = true;
  mark.is_permanent = true;
  mark.stacks = static_cast<uint8_t>(std::min(20, stacks));
  mark.max_stacks = 20;
  mark.mark_attack_percent_per_stack = 800;
  mark.source_attack = owner.attack;
  mark.source_uid = owner.uid;
  mark.source_slot = owner.slot;
  target.buffs.push_back(mark);
}

void ConsumeMoonMark(BattleActor& target, const BattleActor& owner) {
  if (!owner.necrozma_stance || owner.necrozma_form != 0) return;
  if (DivineDomainBlocksSkillEffect(target, owner)) return;
  int32_t stacks = 0;
  for (const BattleBuff& buff : target.buffs) {
    if (buff.buff_id == 38015 && buff.is_debuff) {
      stacks += std::max<int32_t>(1, buff.stacks);
    }
  }
  if (stacks <= 0) return;
  target.buffs.erase(
      std::remove_if(target.buffs.begin(), target.buffs.end(),
                     [](const BattleBuff& buff) {
                       return buff.buff_id == 38015 && buff.is_debuff;
                     }),
      target.buffs.end());
  const int32_t debuff = 8 * stacks;
  for (BattleBuff& buff : target.buffs) {
    if (buff.buff_id == 38014 && buff.is_debuff) {
      buff.damage_taken_percent += debuff;
      return;
    }
  }
  BattleBuff resistance;
  resistance.buff_id = 38014;
  resistance.is_debuff = true;
  resistance.is_permanent = true;
  resistance.stacks = 1;
  resistance.damage_taken_percent = debuff;
  target.buffs.push_back(resistance);
}

uint64_t ApplyOnDamagedPassives(BattleActor& victim, BattleTeam& victim_allies,
                                BattleTeam& victim_enemies, BattleActor& attacker,
                                uint64_t damage_taken, bool from_skill,
                                bool lethal, std::mt19937_64& rng,
                                uint8_t round, std::vector<BattleLogEntry>& log) {
  (void)attacker;
  if (damage_taken == 0) return 0;
  int32_t total_reflect = 0;
  for (const BattleBuff& buff : victim.buffs) {
    total_reflect += buff.reflect_percent;
  }
  const bool has_reflect = total_reflect > 0;
  if (!has_reflect) return 0;
  const StatsResolver resolver;
  uint64_t total = 0;
  for (uint32_t id : PassiveSkillIds(victim)) {
    if (id == 0 || id > 0xFFFF) continue;
    const GeneratedSkillEffect* effect =
        FindGeneratedSkill(static_cast<uint16_t>(id));
    if (effect == nullptr) continue;
    if ((effect->timing_mask & kSkillTimingMask_OnDamaged) == 0) continue;
    if ((effect->tag_mask & kSkillTagMask_ReflectLink) == 0) continue;
    if (effect->percent_bp <= 0) continue;
    std::vector<BattleActor*> targets;
    for (size_t i = 0; i < victim_enemies.count; ++i) {
      if (victim_enemies.members[i].hp > 0) {
        targets.push_back(&victim_enemies.members[i]);
      }
    }
    if (targets.empty()) continue;
    BattleActor* target = targets.front();
    if (targets.size() > 1) {
      std::uniform_int_distribution<size_t> pick(0, targets.size() - 1);
      target = targets[pick(rng)];
    }
    const uint64_t linked = std::max<uint64_t>(
        1, static_cast<uint64_t>(
               static_cast<__uint128_t>(damage_taken) *
               static_cast<uint64_t>(effect->percent_bp) / 10000));
    // Reflect-link damage explicitly ignores further reflection and negation.
    const StatsResolver::DamageResult applied =
        resolver.ApplyDamage(*target, linked);
    if (applied.hp_loss == 0 && applied.shield_absorbed == 0) continue;
    // 27235 is source-agnostic: basic hits, skill hits and lethal hits all
    // trigger it once a reflect buff is active. The flags stay in the signature
    // so future on_damaged passives can gate on them without another refactor.
    (void)from_skill;
    (void)lethal;
    victim.damage_dealt += applied.hp_loss;
    total += applied.hp_loss;
    BattleLogEntry entry;
    entry.round = round;
    entry.actor = victim.camp;
    entry.damage = static_cast<uint32_t>(applied.hp_loss);
    entry.hp_left = target->hp;
    entry.target_slot = target->slot;
    entry.action_id = 51;
    entry.flags = static_cast<uint16_t>(applied.lethal ? 0x0030 : 0x0020);
    entry.lethal = applied.lethal;
    entry.actor_slot = victim.slot;
    entry.skill_id = static_cast<uint16_t>(effect->id);
    log.push_back(entry);
    if (applied.revived) {
      BattleLogEntry revive_log;
      revive_log.round = round;
      revive_log.actor = target->camp;
      revive_log.hp_left = target->hp;
      revive_log.target_slot = target->slot;
      revive_log.actor_slot = target->slot;
      revive_log.heal = applied.revived_hp;
      revive_log.skill_id = static_cast<uint16_t>(target->revive_skill_id);
      revive_log.revived = true;
      log.push_back(revive_log);
    }
    ApplyLinkCascade(*target, victim_enemies, victim_allies, applied.hp_loss,
                     round, log);
  }
  (void)victim_allies;
  return total;
}

BattleBuff* FindOrAddMarkBuff(BattleActor& target, uint32_t buff_id,
                              int32_t speed_percent_per_stack,
                              int32_t attack_percent_per_stack,
                              int16_t duration, uint8_t max_stacks,
                              int8_t source_slot, uint64_t source_attack) {
  const uint8_t turns =
      static_cast<uint8_t>(std::max<int>(1, std::min<int>(255, duration)));
  BattleBuff* existing = nullptr;
  for (BattleBuff& buff : target.buffs) {
    if (buff.buff_id == buff_id && buff.is_debuff) {
      existing = &buff;
      break;
    }
  }
  if (existing == nullptr) {
    BattleBuff buff;
    buff.buff_id = buff_id;
    buff.is_debuff = true;
    buff.is_permanent = false;
    buff.stacks = 1;
    buff.max_stacks = std::max<uint8_t>(1, max_stacks);
    buff.turns_left = turns;
    buff.speed_percent = speed_percent_per_stack;
    buff.mark_attack_percent_per_stack = attack_percent_per_stack;
    buff.source_slot = source_slot;
    buff.source_attack = source_attack;
    target.buffs.push_back(buff);
    return &target.buffs.back();
  }
  const uint8_t cap = std::max<uint8_t>(1, max_stacks);
  if (cap > 1 && existing->stacks < cap) {
    ++existing->stacks;
  } else if (cap <= 1) {
    existing->stacks = 1;
  }
  existing->max_stacks = cap;
  existing->turns_left = std::max<uint8_t>(existing->turns_left, turns);
  existing->speed_percent = speed_percent_per_stack;
  existing->mark_attack_percent_per_stack = attack_percent_per_stack;
  existing->source_slot = source_slot;
  existing->source_attack = source_attack;
  return existing;
}

SkillCastResult CastSkill(const SkillDef& skill, BattleActor& caster,
                          BattleTeam& allies, BattleTeam& enemies,
                          std::mt19937_64& rng, uint8_t round,
                          const SkillCastModifiers* modifiers) {
  SkillCastResult result;
  const std::vector<SkillPrimitive> primitives = BuildSkillPrimitives(skill);
  const StatsResolver resolver;
  uint64_t last_damage_total = 0;

  for (const SkillPrimitive& primitive : primitives) {
    switch (primitive.kind) {
      case SkillPrimitiveKind::kDamage:
      case SkillPrimitiveKind::kMultiHit:
      case SkillPrimitiveKind::kComboChase: {
        if (caster.hp == 0) continue;
        if (primitive.kind == SkillPrimitiveKind::kComboChase &&
            !RollBasisPoints(primitive.chance_bp, &rng)) {
          continue;
        }
        if (primitive.chance_bp > 0 &&
            primitive.kind != SkillPrimitiveKind::kComboChase &&
            !RollBasisPoints(primitive.chance_bp, &rng)) {
          continue;
        }
        const auto targets = SelectTargets(skill, primitive.kind, caster, allies,
                                           enemies, rng);
        if (targets.empty()) continue;
        const BattleStats caster_stats = resolver.Resolve(caster);
        const uint64_t attack = caster_stats.attack;
        int32_t basis = primitive.basis_points;
        if (basis <= 0) {
          basis = primitive.kind == SkillPrimitiveKind::kMultiHit ? 5000 : 10000;
        }
        const int hits = primitive.kind == SkillPrimitiveKind::kMultiHit
                             ? std::max<int>(1, primitive.times)
                             : 1;
        uint64_t per_hit = std::max<uint64_t>(1, ScaleBasis(attack, basis));
        if (caster_stats.damage_dealt_percent != 0) {
          per_hit = std::max<uint64_t>(
              1, StatsResolver::ScaleByPercent(per_hit,
                                               caster_stats.damage_dealt_percent));
        }
        if (modifiers != nullptr && modifiers->damage_bp != 10000) {
          per_hit = std::max<uint64_t>(1, ScaleBasis(per_hit, modifiers->damage_bp));
        }
        bool any = false;
        for (BattleActor* target : targets) {
          if (target == nullptr) continue;
          for (int hit = 0; hit < hits; ++hit) {
            if (target->hp == 0) break;
            uint64_t hit_damage = per_hit;
            if (modifiers != nullptr && modifiers->low_hp_threshold_bp > 0 &&
                modifiers->low_hp_damage_bp > 0 && target->max_hp > 0) {
              const uint64_t hp_scaled =
                  static_cast<uint64_t>(target->hp) * 10000ULL;
              const uint64_t threshold =
                  static_cast<uint64_t>(target->max_hp) *
                  static_cast<uint64_t>(modifiers->low_hp_threshold_bp);
              if (hp_scaled < threshold) {
                hit_damage = std::max<uint64_t>(
                    1, ScaleBasis(hit_damage, modifiers->low_hp_damage_bp));
              }
            }
            if (modifiers != nullptr &&
                modifiers->marked_target_buff_id != 0 &&
                modifiers->marked_target_damage_bp > 10000) {
              for (const BattleBuff& mark : target->buffs) {
                if (mark.buff_id == modifiers->marked_target_buff_id &&
                    mark.is_debuff) {
                  hit_damage = std::max<uint64_t>(
                      1, ScaleBasis(hit_damage,
                                    modifiers->marked_target_damage_bp));
                  break;
                }
              }
            }
            DodgeRedirect redirect;
            if (TryNegateIncomingDamage(*target, &enemies, caster, rng,
                                        &allies, &redirect)) {
              any = true;
              if (redirect.active() && redirect.recipient != nullptr &&
                  redirect.recipient->hp > 0) {
                const uint64_t redirected_raw = std::max<uint64_t>(
                    1, static_cast<uint64_t>(
                           static_cast<__uint128_t>(hit_damage) *
                           static_cast<uint64_t>(redirect.multiplier_bp) /
                           10000));
                const StatsResolver::DamageResult redirected =
                    resolver.ApplyDamage(*redirect.recipient, redirected_raw,
                                         false, skill.damage_type);
                if (redirected.hp_loss > 0 ||
                    redirected.shield_absorbed > 0) {
                  result.total_damage += redirected.hp_loss;
                  BattleLogEntry entry;
                  entry.round = round;
                  entry.actor = target->camp;
                  entry.damage = static_cast<uint32_t>(redirected.hp_loss);
                  entry.hp_left = redirect.recipient->hp;
                  entry.target_slot = redirect.recipient->slot;
                  entry.action_id = 51;
                  entry.flags = static_cast<uint16_t>(
                      redirected.lethal ? 0x0030 : 0x0020);
                  entry.lethal = redirected.lethal;
                  entry.actor_slot = target->slot;
                  entry.skill_id = redirect.skill_id;
                  result.log.push_back(entry);
                  ApplyLinkCascade(*redirect.recipient, enemies, allies,
                                   redirected.hp_loss, round, result.log);
                }
              }
              continue;
            }
            if (modifiers != nullptr && modifiers->is_ultimate &&
                target->rest_recovery_mode != 0 &&
                !(target->rest_recovery_mode == 2 && caster.is_divine) &&
                RollBasisPoints(5000, &rng)) {
              any = true;
              continue;
            }
            if (modifiers != nullptr && modifiers->anti_revive) {
              target->revive_blocked = true;
            }
            const bool ignore_invulnerability =
                modifiers != nullptr &&
                (modifiers->ignore_mitigation ||
                 (modifiers->ignore_invulnerability_vs_divine &&
                  target->is_divine));
            const uint64_t crushed =
                ApplyTrainerCrushDamage(caster, hit_damage, rng);
            const StatsResolver::DamageResult applied = resolver.ApplyDamage(
                *target, crushed, ignore_invulnerability, skill.damage_type);
            if (applied.hp_loss == 0 && applied.shield_absorbed == 0) {
              // A fully mitigated / invulnerable hit still counts as a cast so
              // the scheduler does not fall back to a second basic attack.
              any = true;
              continue;
            }
            if (target->hp > 0) {
              ApplyTrainerControlCleanse(*target, rng);
            }
            last_damage_total += applied.hp_loss;
            result.total_damage += applied.hp_loss;
            PushDamageLog(&result, skill, round, caster, *target,
                          static_cast<uint32_t>(applied.hp_loss), applied.lethal);
            if (applied.revived) {
              BattleLogEntry revive_log;
              revive_log.round = round;
              revive_log.actor = target->camp;
              revive_log.hp_left = target->hp;
              revive_log.target_slot = target->slot;
              revive_log.actor_slot = target->slot;
              revive_log.heal = applied.revived_hp;
              revive_log.skill_id = static_cast<uint16_t>(target->revive_skill_id);
              revive_log.revived = true;
              result.log.push_back(revive_log);
            }
            if (applied.hp_loss > 0) {
              if (target->necrozma_stance && target->necrozma_form == 1 &&
                  caster.hp > 0) {
                AddSunMark(caster, *target, 2);
              }
              if (caster.necrozma_stance) {
                if (caster.necrozma_form == 1) {
                  AddSunMark(*target, caster, 1);
                } else {
                  ConsumeMoonMark(*target, caster);
                }
              }
            }
            ApplyOnDamagedPassives(*target, enemies, allies, caster,
                                   applied.hp_loss, true, applied.lethal, rng,
                                   round, result.log);
            ApplyLinkCascade(*target, enemies, allies, applied.hp_loss, round,
                             result.log);
            // A reflect buff on the victim returns a share of this hit to the
            // caster. Reflection itself is not reflected again.
            int32_t reflect_bp = 0;
            uint32_t reflect_skill = 0;
            for (const BattleBuff& buff : target->buffs) {
              if (buff.reflect_percent != 0) {
                reflect_bp += buff.reflect_percent;
                if (buff.reflect_percent > 0 && reflect_skill == 0) {
                  reflect_skill = buff.buff_id;
                }
              }
            }
            if (reflect_bp < 0) reflect_bp = 0;
            if (reflect_bp > 0 && caster.hp > 0) {
              const uint64_t reflected_raw = std::max<uint64_t>(
                  1, hit_damage * static_cast<uint64_t>(reflect_bp) / 10000);
              const StatsResolver::DamageResult reflected =
                  resolver.ApplyDamage(caster, reflected_raw);
              if (reflected.hp_loss > 0 || reflected.shield_absorbed > 0) {
                BattleLogEntry reflect_log;
                reflect_log.round = round;
                reflect_log.actor = target->camp;
                reflect_log.damage = static_cast<uint32_t>(reflected.hp_loss);
                reflect_log.hp_left = caster.hp;
                reflect_log.target_slot = caster.slot;
                reflect_log.action_id = 51;
                reflect_log.flags = static_cast<uint16_t>(
                    reflected.lethal ? 0x0030 : 0x0020);
                reflect_log.lethal = reflected.lethal;
                reflect_log.actor_slot = target->slot;
                reflect_log.skill_id = static_cast<uint16_t>(reflect_skill);
                result.log.push_back(reflect_log);
                ApplyLinkCascade(caster, allies, enemies, reflected.hp_loss,
                                 round, result.log);
              }
              if (caster.hp == 0) {
                result.cast = true;
                return result;
              }
            }
            any = true;
          }
        }
        if (any) result.cast = true;
        break;
      }
      case SkillPrimitiveKind::kLifesteal: {
        int32_t lifesteal_bp = primitive.basis_points;
        for (const BattleBuff& buff : caster.buffs) {
          lifesteal_bp += buff.lifesteal_percent *
                          std::max<int32_t>(1, buff.stacks);
        }
        lifesteal_bp = std::max<int32_t>(0, std::min<int32_t>(10000, lifesteal_bp));
        if (lifesteal_bp <= 0 || last_damage_total == 0) break;
        const uint64_t want = ScaleBasis(last_damage_total, lifesteal_bp);
        const uint64_t room =
            caster.max_hp > caster.hp ? caster.max_hp - caster.hp : 0;
        const uint64_t healed = std::min(want, room);
        caster.hp += static_cast<uint32_t>(healed);
        result.total_heal += healed;
        if (healed > 0) PushHealLog(&result, skill, round, caster, caster, healed);
        result.cast = true;
        break;
      }
      case SkillPrimitiveKind::kHeal: {
        if (primitive.basis_points <= 0) break;
        const auto targets = SelectTargets(skill, primitive.kind, caster, allies,
                                           enemies, rng);
        bool any = false;
        for (BattleActor* target : targets) {
          if (target == nullptr || target->hp == 0) continue;
          uint64_t want =
              std::max<uint64_t>(1, ScaleBasis(target->max_hp, primitive.basis_points));
          int32_t heal_mod = 0;
          for (const BattleBuff& buff : target->buffs) {
            heal_mod += buff.heal_taken_percent * std::max<int32_t>(1, buff.stacks);
          }
          if (heal_mod != 0) {
            const int64_t pct = 100 + static_cast<int64_t>(heal_mod);
            want = pct <= 0
                       ? 0
                       : static_cast<uint64_t>(
                             static_cast<__uint128_t>(want) *
                             static_cast<uint64_t>(pct) / 100);
          }
          const uint64_t room =
              target->max_hp > target->hp ? target->max_hp - target->hp : 0;
          const uint64_t healed = std::min(want, room);
          target->hp += static_cast<uint32_t>(healed);
          result.total_heal += healed;
          PushHealLog(&result, skill, round, caster, *target, healed);
          any = true;
        }
        if (any) result.cast = true;
        break;
      }
      case SkillPrimitiveKind::kShield: {
        if (primitive.basis_points <= 0) break;
        const auto targets = SelectTargets(skill, primitive.kind, caster, allies,
                                           enemies, rng);
        bool any = false;
        const bool mitigation_aura =
            skill.primary_family == SkillFamily::kShield &&
            skill.HasTag(kSkillTagMask_TeamEffect) &&
            skill.HasTiming(kSkillTimingMask_OnEnter);
        const bool enemy_mitigation_aura =
            mitigation_aura && skill.HasTag(kSkillTagMask_TargetEnemy) &&
            !skill.HasTag(kSkillTagMask_TargetAlly);
        if (enemy_mitigation_aura) {
          auto enemy_targets = SelectTargets(skill, SkillPrimitiveKind::kStatDebuff,
                                             caster, allies, enemies, rng);
          bool any = false;
          for (BattleActor* target : enemy_targets) {
            if (target == nullptr || target->hp == 0) continue;
            if (DivineDomainBlocksSkillEffect(*target, caster)) {
              any = true;
              continue;
            }
            BattleBuff debuff;
            debuff.buff_id = skill.id;
            debuff.is_debuff = true;
            debuff.is_permanent = true;
            debuff.damage_dealt_percent -= primitive.basis_points / 100;
            target->buffs.push_back(debuff);
            any = true;
          }
          if (any) result.cast = true;
          break;
        }
        for (BattleActor* target : targets) {
          if (target == nullptr || target->hp == 0) continue;
          BattleBuff buff;
          buff.buff_id = skill.id;
          buff.is_debuff = false;
          if (mitigation_aura) {
            buff.is_permanent = primitive.duration <= 0;
            buff.turns_left = static_cast<uint8_t>(
                primitive.duration > 0 ? primitive.duration : 0);
            buff.damage_taken_percent -= primitive.basis_points / 100;
          } else {
            buff.shield_percent = primitive.basis_points / 100;
            buff.shield_charges = 1;
            buff.turns_left = static_cast<uint8_t>(
                std::max<int16_t>(1, primitive.duration));
          }
          target->buffs.push_back(buff);
          any = true;
        }
        if (any) result.cast = true;
        break;
      }
      case SkillPrimitiveKind::kStatBuff:
      case SkillPrimitiveKind::kStatDebuff:
      case SkillPrimitiveKind::kBuffDebuff: {
        if (primitive.chance_bp > 0 &&
            !RollBasisPoints(primitive.chance_bp, &rng)) {
          continue;
        }
        const int32_t percent = primitive.basis_points / 100;
        const int32_t flat = primitive.flat_value;
        if (percent == 0 && flat == 0) {
          break;
        }
        const auto targets = SelectTargets(skill, primitive.kind, caster, allies,
                                           enemies, rng);
        bool any = false;
        for (BattleActor* target : targets) {
          if (target == nullptr || target->hp == 0) continue;
          if (target->camp != caster.camp &&
              DivineDomainBlocksSkillEffect(*target, caster)) {
            any = true;
            continue;
          }
          BattleBuff buff;
          buff.buff_id = skill.id;
          buff.stacks = 1;
          buff.turns_left = static_cast<uint8_t>(
              primitive.duration > 0 ? primitive.duration : 0);
          buff.is_permanent = primitive.duration <= 0;
          if (primitive.kind == SkillPrimitiveKind::kStatDebuff) {
            buff.is_debuff = true;
            if (skill.HasTag(kSkillTagMask_HealReduction)) {
              buff.heal_taken_percent -= percent;
            } else if ((primitive.stat_mask & kSkillStatMask_Speed) != 0) {
              buff.speed_percent -= percent;
            } else if ((primitive.stat_mask & kSkillStatMask_Attack) != 0) {
              buff.attack_percent -= percent;
            } else {
              buff.damage_taken_percent += percent;
            }
          } else if (primitive.kind == SkillPrimitiveKind::kBuffDebuff) {
            buff.is_debuff = true;
            buff.dot_percent_per_turn = percent;
            if (buff.turns_left == 0) buff.turns_left = 1;
          } else {
            if ((primitive.stat_mask & kSkillStatMask_Attack) != 0 ||
                (primitive.stat_mask & kSkillStatMask_AllStats) != 0) {
              buff.attack_percent += percent;
            }
            if ((primitive.stat_mask & kSkillStatMask_Speed) != 0 ||
                (primitive.stat_mask & kSkillStatMask_AllStats) != 0) {
              buff.speed_percent += percent;
            }
            if ((primitive.stat_mask & kSkillStatMask_DamageValue) != 0 ||
                (primitive.stat_mask & kSkillStatMask_AllStats) != 0) {
              buff.damage_dealt_percent += percent;
            }
            if (flat > 0 &&
                ((primitive.stat_mask & kSkillStatMask_Attack) != 0 ||
                 (primitive.stat_mask & kSkillStatMask_AllStats) != 0)) {
              buff.attack_flat += flat;
            }
            // 全神贯注 auras (5008/5016/6008/6015) grant flat dodge to the
            // whole team; the client description explicitly says 神宠无效, so
            // divine targets are skipped.
            if (flat > 0 && buff.is_permanent &&
                (primitive.stat_mask & kSkillStatMask_Dodge) != 0 &&
                !target->is_divine) {
              target->dodge_bp = static_cast<uint16_t>(std::min<int32_t>(
                  10000,
                  static_cast<int32_t>(target->dodge_bp) + flat));
            }
            if (buff.is_permanent &&
                ((primitive.stat_mask & kSkillStatMask_Hp) != 0 ||
                 (primitive.stat_mask & kSkillStatMask_AllStats) != 0)) {
              if (percent != 0) {
                const uint64_t scaled_max =
                    StatsResolver::ScaleByPercent(target->max_hp, percent);
                const uint64_t scaled_hp =
                    StatsResolver::ScaleByPercent(target->hp, percent);
                target->max_hp = static_cast<uint32_t>(std::min<uint64_t>(
                    scaled_max, std::numeric_limits<uint32_t>::max()));
                target->hp = static_cast<uint32_t>(std::min<uint64_t>(
                    scaled_hp, target->max_hp));
              }
              if (flat > 0) {
                const uint64_t new_max = std::min<uint64_t>(
                    std::numeric_limits<uint32_t>::max(),
                    static_cast<uint64_t>(target->max_hp) +
                        static_cast<uint64_t>(flat));
                target->max_hp = static_cast<uint32_t>(new_max);
                target->hp = static_cast<uint32_t>(std::min<uint64_t>(
                    new_max, static_cast<uint64_t>(target->hp) +
                                 static_cast<uint64_t>(flat)));
              }
            }
          }
          target->buffs.push_back(buff);
          any = true;
        }
        if (any) result.cast = true;
        break;
      }
      case SkillPrimitiveKind::kControl: {
        const bool is_stun = !skill.HasTag(kSkillTagMask_Silence);
        bool has_resist = false;
        for (size_t i = 0; i < enemies.count; ++i) {
          if (enemies.members[i].hp > 0 &&
              ControlResistBp(enemies.members[i], is_stun) > 0) {
            has_resist = true;
            break;
          }
        }
        if (!has_resist) {
          // Preserve the legacy RNG sequence when no target has resistance.
          if (!RollBasisPoints(primitive.chance_bp, &rng)) break;
          const auto targets = SelectTargets(skill, primitive.kind, caster,
                                             allies, enemies, rng);
          bool any = false;
          for (BattleActor* target : targets) {
            if (target == nullptr || target->hp == 0) continue;
            if (target->control_immune ||
                DivineDomainBlocksSkillEffect(*target, caster)) {
              any = true;
              continue;
            }
            BattleBuff buff;
            buff.buff_id = skill.id;
            buff.is_debuff = true;
            if (!is_stun) {
              buff.is_silence = true;
            } else {
              buff.is_stun = true;
            }
            buff.turns_left = static_cast<uint8_t>(
                primitive.duration > 0 ? primitive.duration : 1);
            target->buffs.push_back(buff);
            any = true;
          }
          if (any) result.cast = true;
          break;
        }
        const auto targets = SelectTargets(skill, primitive.kind, caster,
                                           allies, enemies, rng);
        bool any = false;
        for (BattleActor* target : targets) {
          if (target == nullptr || target->hp == 0) continue;
          if (target->control_immune ||
              DivineDomainBlocksSkillEffect(*target, caster)) {
            any = true;
            continue;
          }
          const int32_t chance =
              ScaleControlChanceBp(primitive.chance_bp, *target, is_stun);
          if (chance <= 0 || !RollBasisPoints(chance, &rng)) continue;
          BattleBuff buff;
          buff.buff_id = skill.id;
          buff.is_debuff = true;
          if (!is_stun) {
            buff.is_silence = true;
          } else {
            buff.is_stun = true;
          }
          buff.turns_left = static_cast<uint8_t>(
              primitive.duration > 0 ? primitive.duration : 1);
          target->buffs.push_back(buff);
          any = true;
        }
        if (any) result.cast = true;
        break;
      }
      case SkillPrimitiveKind::kReflect: {
        const int32_t pct = primitive.reflect_bp > 0
                                ? primitive.reflect_bp
                                : primitive.basis_points;
        if (pct <= 0) break;
        const auto targets = SelectTargets(skill, primitive.kind, caster, allies,
                                           enemies, rng);
        bool any = false;
        for (BattleActor* target : targets) {
          if (target == nullptr || target->hp == 0) continue;
          BattleBuff buff;
          buff.buff_id = skill.id;
          buff.is_debuff = false;
          buff.reflect_percent = pct;
          buff.turns_left = static_cast<uint8_t>(
              primitive.duration > 0 ? primitive.duration : 0);
          buff.is_permanent = primitive.duration <= 0;
          target->buffs.push_back(buff);
          any = true;
        }
        if (any) result.cast = true;
        break;
      }
      case SkillPrimitiveKind::kDispel: {
        const bool target_ally = skill.HasTag(kSkillTagMask_TargetAlly);
        const bool hit_enemy = skill.HasTag(kSkillTagMask_TargetEnemy) || !target_ally;
        const bool hit_ally = target_ally;
        bool any = false;
        if (hit_enemy) {
          const auto targets = SelectTargets(skill, primitive.kind, caster, allies,
                                             enemies, rng);
          for (BattleActor* target : targets) {
            if (target == nullptr) continue;
            if (DivineDomainBlocksSkillEffect(*target, caster)) {
              any = true;
              continue;
            }
            const size_t before = target->buffs.size();
            target->buffs.erase(
                std::remove_if(target->buffs.begin(), target->buffs.end(),
                               [](const BattleBuff& buff) {
                                 return !buff.is_debuff;
                               }),
                target->buffs.end());
            if (target->buffs.size() != before) any = true;
          }
        }
        if (hit_ally) {
          for (size_t i = 0; i < allies.count; ++i) {
            BattleActor& target = allies.members[i];
            if (target.hp == 0) continue;
            const size_t before = target.buffs.size();
            target.buffs.erase(
                std::remove_if(target.buffs.begin(), target.buffs.end(),
                               [](const BattleBuff& buff) {
                                 return buff.is_debuff &&
                                        !buff.is_undispellable;
                               }),
                target.buffs.end());
            if (target.buffs.size() != before) any = true;
          }
        }
        if (any) result.cast = true;
        break;
      }
      case SkillPrimitiveKind::kEnergy: {
        if ((primitive.stat_mask & kSkillStatMask_EnergyMax) != 0 &&
            primitive.flat_value > 0) {
          caster.energy_max += static_cast<uint32_t>(primitive.flat_value);
          result.cast = true;
          break;
        }
        const int64_t gain =
            primitive.energy_value != 0
                ? primitive.energy_value
                : (primitive.flat_value > 0 ? primitive.flat_value
                                            : primitive.basis_points / 100);
        if (gain == 0) break;
        if (gain > 0) {
          caster.anger += static_cast<uint32_t>(gain);
          result.energy_gain += gain;
          result.cast = true;
          break;
        }
        const auto targets =
            SelectTargets(skill, primitive.kind, caster, allies, enemies, rng);
        bool drained = false;
        for (BattleActor* target : targets) {
          if (target == nullptr || target->hp == 0) continue;
          if (DivineDomainBlocksSkillEffect(*target, caster)) {
            drained = true;
            continue;
          }
          const uint32_t before = target->anger;
          const uint32_t cost = static_cast<uint32_t>(-gain);
          target->anger = before > cost ? before - cost : 0;
          result.energy_gain +=
              static_cast<int64_t>(target->anger) - static_cast<int64_t>(before);
          drained = true;
        }
        if (drained) result.cast = true;
        break;
      }
      case SkillPrimitiveKind::kRevive: {
        if (caster.hp != 0) break;
        caster.hp = caster.max_hp;
        result.total_heal += caster.max_hp;
        PushHealLog(&result, skill, round, caster, caster, caster.max_hp);
        result.cast = true;
        break;
      }
      case SkillPrimitiveKind::kAura:
      case SkillPrimitiveKind::kTrigger:
      case SkillPrimitiveKind::kConditional:
      case SkillPrimitiveKind::kPassive:
      case SkillPrimitiveKind::kSpecial:
        // These are scheduler/trigger metadata for now; executing them as
        // immediate primitives would double-apply auras and passives.
        break;
    }
  }
  return result;
}

}  // namespace pkq
