#include "pkq/battle.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <random>
#include <utility>

#include "pkq/skill_engine.hpp"

namespace pkq {
namespace {

uint64_t RollSpread(std::mt19937_64* rng, uint64_t attack) {
  const uint64_t spread = std::max<uint64_t>(1, attack / 4);
  std::uniform_int_distribution<uint64_t> roll(0, spread);
  return roll(*rng);
}

void ApplyTrainerRoundSlow(const BattleActor& source,
                           std::vector<BattleActor*> targets,
                           std::mt19937_64& rng) {
  if (source.trainer_round_slow_points <= 0 ||
      source.trainer_round_slow_targets == 0) {
    return;
  }
  targets.erase(
      std::remove_if(targets.begin(), targets.end(),
                     [](const BattleActor* target) {
                       return target == nullptr || target->hp == 0;
                     }),
      targets.end());
  if (targets.empty()) return;
  const int want = std::min<int>(targets.size(),
                                 source.trainer_round_slow_targets);
  const int32_t points = std::min<int32_t>(
      source.trainer_round_slow_points, std::numeric_limits<int32_t>::max());
  for (int i = 0; i < want && !targets.empty(); ++i) {
    size_t picked = 0;
    if (targets.size() > 1) {
      std::uniform_int_distribution<size_t> pick(0, targets.size() - 1);
      picked = pick(rng);
    }
    BattleActor* target = targets[picked];
    BattleBuff slow;
    slow.buff_id = TrainerProfBuffId(5);
    slow.is_debuff = true;
    slow.is_permanent = false;
    slow.turns_left = 1;
    slow.speed_flat = -points;
    target->buffs.push_back(slow);
    targets.erase(targets.begin() + static_cast<long>(picked));
  }
}

uint32_t ApplyIntelligenceBonus(uint32_t base, uint32_t attr_addition) {
  if (base == 0 || attr_addition == 0) return base;
  const uint64_t bonus =
      static_cast<uint64_t>(base) * attr_addition / 10000u;
  const uint64_t total = static_cast<uint64_t>(base) + bonus;
  return total > std::numeric_limits<uint32_t>::max()
             ? std::numeric_limits<uint32_t>::max()
             : static_cast<uint32_t>(total);
}

}  // namespace

uint64_t DamageFromRoll(uint64_t attack, uint64_t defender_max_hp, uint64_t roll,
                        int32_t damage_taken_percent, uint64_t armor_break,
                        uint64_t magic_pen, uint8_t damage_type) {
  const uint64_t base = std::max<uint64_t>(1, attack / 2);
  uint64_t mitigation = defender_max_hp / 40;
  uint64_t penetration = 0;
  if (damage_type >= 5 && damage_type <= 8) {
    penetration = armor_break;
  } else if (damage_type >= 1 && damage_type <= 4) {
    penetration = magic_pen;
  }
  mitigation = penetration >= mitigation ? 0 : mitigation - penetration;
  const int64_t raw = static_cast<int64_t>(base) + static_cast<int64_t>(roll) -
                      static_cast<int64_t>(mitigation);
  uint64_t damage = raw <= 0 ? 1u : static_cast<uint64_t>(raw);
  if (damage_taken_percent != 0) {
    const int64_t percent = 100 + static_cast<int64_t>(damage_taken_percent);
    if (percent <= 0) return 1u;
    const __int128 scaled = static_cast<__int128>(damage) * percent / 100;
    damage = scaled <= 0 ? 1u : static_cast<uint64_t>(scaled);
  }
  return std::max<uint64_t>(1, damage);
}

uint32_t ScaleStat(uint32_t base, uint16_t level) {
  if (level <= 1) return base;
  return base + static_cast<uint32_t>(static_cast<uint64_t>(base) * 8 * (level - 1) / 100);
}

BattleActor MakeActor(const GerProto& proto, uint16_t level) {
  BattleActor actor;
  actor.type_id = proto.type_id;
  actor.name = proto.name;
  actor.is_divine = proto.is_divine;
  actor.enchant_type = proto.enchant_type;
  actor.level = level;
  actor.max_hp = ScaleStat(proto.hp, level);
  actor.hp = actor.max_hp;
  actor.attack = ScaleStat(proto.attack, level);
  // Speed is derived from attack so the client table's SpeedGrow is not needed.
  actor.speed = actor.attack;
  actor.camp = 0;
  actor.slot = 1;
  actor.skill_slots = proto.skill_ids;
  for (uint16_t skill_id : proto.skill_ids) {
    if (skill_id != 0) actor.skill_ids.push_back(skill_id);
  }
  return actor;
}

BattleActor MakeEnemy(const Catalog& catalog, const DungeonProto& dungeon) {
  // The dungeon row names the spirit it spawns (`dungeon_icon` is a general
  // type id); a row without one keeps the old starter encounter.
  if (dungeon.enemy_type_id == 0) return MakeEnemy(catalog, 5020, 1);
  return MakeEnemy(catalog, dungeon.enemy_type_id, dungeon.enemy_level);
}

BattleActor MakePlayerActor(const Catalog& catalog, const Role& role,
                            const GerProto& proto, uint16_t level,
                            uint8_t intelligence_lv) {
  BattleActor actor = MakeActor(proto, level);
  // Aptitude attr_addition is a per-10000 bonus on the spirit's scaled
  // attack/HP, matching 0x2903's preview rows and the panel's percentage display.
  // Apply it before the trainer's percentage/flat bonuses so every player-side
  // snapshot, battle actor and power figure uses one order. Speed is derived
  // from base attack in MakeActor and intentionally stays unboosted, like the
  // trainer attack bonuses.
  const uint32_t intelligence_attr =
      catalog.GerIntelligenceAttr(intelligence_lv);
  if (intelligence_attr != 0) {
    actor.attack = ApplyIntelligenceBonus(actor.attack, intelligence_attr);
    actor.max_hp = ApplyIntelligenceBonus(actor.max_hp, intelligence_attr);
    actor.hp = actor.max_hp;
  }
  const uint8_t career_level = role.TrainerCareerLevel(1);
  if (career_level == 0) return actor;

  auto scaled = [](double per_level, uint16_t skill_level, double add_value) {
    return static_cast<int64_t>(
        std::llround(per_level * static_cast<double>(skill_level) + add_value));
  };
  auto clamp_add = [](uint64_t base, int64_t flat) {
    if (flat <= 0) return base;
    const uint64_t add = static_cast<uint64_t>(flat);
    return add > std::numeric_limits<uint64_t>::max() - base
               ? std::numeric_limits<uint64_t>::max()
               : base + add;
  };

  int32_t attack_percent = 0;
  int64_t attack_flat = 0;
  int32_t hp_percent = 0;
  int64_t hp_flat = 0;
  int64_t armor_break = 0;
  int64_t magic_pen = 0;
  int64_t armor = 0;
  int64_t magic_resist = 0;
  for (uint8_t skill_type : {uint8_t{1}, uint8_t{2}}) {
    const uint16_t skill_level = role.TrainerSkillLevel(skill_type);
    if (skill_level == 0) continue;
    const TrainerSkillAttrProto* attr =
        catalog.FindTrainerSkillAttr(skill_type, career_level);
    if (attr == nullptr || attr->lvmax == 0) continue;
    const uint16_t effective_level = std::min(skill_level, attr->lvmax);
    if (skill_type == 1) {
      attack_flat = scaled(attr->value1, effective_level, attr->add_value1);
      attack_percent = static_cast<int32_t>(
          std::clamp<int64_t>(
              scaled(attr->value2, effective_level, attr->add_value1), 0,
              std::numeric_limits<int32_t>::max()));
      armor_break = scaled(attr->value3, effective_level, attr->add_value1);
      magic_pen = scaled(attr->value4, effective_level, attr->add_value1);
    } else {
      hp_flat = scaled(attr->value1, effective_level, attr->add_value1);
      hp_percent = static_cast<int32_t>(
          std::clamp<int64_t>(
              scaled(attr->value2, effective_level, attr->add_value1), 0,
              std::numeric_limits<int32_t>::max()));
      armor = scaled(attr->value3, effective_level, attr->add_value1);
      magic_resist = scaled(attr->value4, effective_level, attr->add_value1);
    }
  }

  for (uint8_t skill_type : {uint8_t{3}, uint8_t{4}, uint8_t{5},
                             uint8_t{6}}) {
    const uint16_t skill_level = role.TrainerSkillLevel(skill_type);
    if (skill_level == 0) continue;
    const TrainerSkillAttrProto* attr =
        catalog.FindTrainerSkillAttr(skill_type, career_level);
    if (attr == nullptr || attr->lvmax == 0) continue;
    const uint16_t effective_level = std::min(skill_level, attr->lvmax);
    const double raw_value =
        attr->value1 * static_cast<double>(effective_level) +
        attr->add_value1;
    if (skill_type == 3 || skill_type == 4 || skill_type == 6) {
      const int32_t bp = static_cast<int32_t>(
          std::clamp<int64_t>(std::llround(raw_value * 100.0), 0, 10000));
      if (skill_type == 3) {
        actor.trainer_crush_chance_bp = bp;
        actor.trainer_crush_multiplier =
            static_cast<uint8_t>(attr->trainer_lv >= 4 ? 4 : 3);
      } else if (skill_type == 4) {
        actor.trainer_shield_reduction_bp = bp;
      } else {
        actor.trainer_control_cleanse_bp = bp;
      }
    } else {
      const int32_t points = static_cast<int32_t>(std::clamp<int64_t>(
          std::llround(raw_value), 0,
          std::numeric_limits<int32_t>::max()));
      actor.trainer_round_slow_points = points;
      actor.trainer_round_slow_targets =
          points > 0 ? static_cast<uint8_t>(attr->trainer_lv >= 5 ? 4 : 2)
                     : 0;
    }
  }

  if (attack_percent > 0) {
    actor.attack = static_cast<uint32_t>(std::min<uint64_t>(
        StatsResolver::ScaleByPercent(actor.attack, attack_percent),
        std::numeric_limits<uint32_t>::max()));
  }
  if (attack_flat > 0) {
    actor.attack = static_cast<uint32_t>(std::min<uint64_t>(
        clamp_add(actor.attack, attack_flat),
        std::numeric_limits<uint32_t>::max()));
  }
  if (hp_percent > 0 || hp_flat > 0) {
    uint64_t max_hp = actor.max_hp;
    uint64_t hp = actor.hp;
    if (hp_percent > 0) {
      max_hp = StatsResolver::ScaleByPercent(max_hp, hp_percent);
      hp = StatsResolver::ScaleByPercent(hp, hp_percent);
    }
    if (hp_flat > 0) {
      max_hp = clamp_add(max_hp, hp_flat);
      hp = clamp_add(hp, hp_flat);
    }
    actor.max_hp = static_cast<uint32_t>(std::min<uint64_t>(
        max_hp, std::numeric_limits<uint32_t>::max()));
    actor.hp = static_cast<uint32_t>(
        std::min<uint64_t>(hp, actor.max_hp));
  }

  auto clamp_buff = [](int64_t value) {
    return static_cast<int32_t>(std::clamp<int64_t>(
        value, 0, std::numeric_limits<int32_t>::max()));
  };
  if (armor != 0 || magic_resist != 0) {
    BattleBuff buff;
    buff.buff_id = TrainerProfBuffId(2);
    buff.is_permanent = true;
    buff.armor_flat = clamp_buff(armor);
    buff.magic_resist_flat = clamp_buff(magic_resist);
    actor.buffs.push_back(buff);
  }
  if (armor_break != 0 || magic_pen != 0) {
    BattleBuff buff;
    buff.buff_id = TrainerProfBuffId(1);
    buff.is_permanent = true;
    buff.armor_break_flat = clamp_buff(armor_break);
    buff.magic_pen_flat = clamp_buff(magic_pen);
    actor.buffs.push_back(buff);
  }
  return actor;
}

BattleActor MakeEnemy(const Catalog& catalog, uint32_t type_id, uint16_t level) {
  if (const GerProto* proto = catalog.FindGer(type_id)) {
    BattleActor actor = MakeActor(*proto, level);
    actor.camp = 1;
    actor.slot = -1;
    return actor;
  }
  BattleActor fallback;
  fallback.name = "野生精灵";
  fallback.level = level;
  fallback.max_hp = 200 + 40 * level;
  fallback.hp = fallback.max_hp;
  fallback.attack = 40 + 8 * level;
  fallback.speed = fallback.attack;
  fallback.camp = 1;
  fallback.slot = -1;
  return fallback;
}

uint64_t StatsResolver::ScaleByPercent(uint64_t base, int32_t percent) {
  if (percent == 0) return base;
  const __int128 scaled = static_cast<__int128>(base) * (100 + percent) / 100;
  if (scaled <= 0) return 0;
  if (scaled > static_cast<__int128>(std::numeric_limits<uint64_t>::max())) {
    return std::numeric_limits<uint64_t>::max();
  }
  return static_cast<uint64_t>(scaled);
}

BattleStats StatsResolver::Resolve(const BattleActor& actor) const {
  BattleStats stats;
  stats.max_hp = actor.max_hp;
  stats.hp = actor.hp;
  stats.attack = actor.attack;
  stats.speed = actor.speed;
  int32_t attack_percent = 0;
  int64_t attack_flat = 0;
  int32_t speed_percent = 0;
  int64_t speed_flat = 0;
  int32_t damage_taken_percent = 0;
  int32_t damage_dealt_percent = 0;
  int64_t armor_flat = 0;
  int64_t armor_break_flat = 0;
  int64_t magic_resist_flat = 0;
  int64_t magic_pen_flat = 0;
  int64_t crit_points = 0;
  for (const BattleBuff& buff : actor.buffs) {
    const int32_t stacks = std::max<int32_t>(1, buff.stacks);
    attack_percent += buff.attack_percent * stacks;
    attack_flat += static_cast<int64_t>(buff.attack_flat) * stacks;
    speed_percent += buff.speed_percent * stacks;
    speed_flat += static_cast<int64_t>(buff.speed_flat) * stacks;
    damage_taken_percent += buff.damage_taken_percent * stacks;
    damage_dealt_percent += buff.damage_dealt_percent * stacks;
    armor_flat += static_cast<int64_t>(buff.armor_flat) * stacks;
    armor_break_flat += static_cast<int64_t>(buff.armor_break_flat) * stacks;
    magic_resist_flat +=
        static_cast<int64_t>(buff.magic_resist_flat) * stacks;
    magic_pen_flat += static_cast<int64_t>(buff.magic_pen_flat) * stacks;
    crit_points += static_cast<int64_t>(buff.crit_flat) * stacks;
  }
  stats.attack = ScaleByPercent(stats.attack, attack_percent);
  if (attack_flat > 0) {
    stats.attack += static_cast<uint64_t>(attack_flat);
  } else if (attack_flat < 0) {
    const uint64_t drop = static_cast<uint64_t>(-attack_flat);
    stats.attack = drop >= stats.attack ? 0 : stats.attack - drop;
  }
  stats.armor = armor_flat > 0 ? static_cast<uint64_t>(armor_flat) : 0;
  stats.armor_break =
      armor_break_flat > 0 ? static_cast<uint64_t>(armor_break_flat) : 0;
  stats.magic_resist =
      magic_resist_flat > 0 ? static_cast<uint64_t>(magic_resist_flat) : 0;
  stats.magic_pen =
      magic_pen_flat > 0 ? static_cast<uint64_t>(magic_pen_flat) : 0;
  stats.crit = static_cast<int32_t>(
      std::max<int64_t>(0, std::min<int64_t>(10000, crit_points)));
  stats.dodge_bp = static_cast<int32_t>(actor.dodge_bp);
  stats.hit_bp = actor.hit_bp;
  stats.tenacity_bp = actor.tenacity_bp;
  stats.stun_resist_bp = actor.stun_resist_bp;
  stats.speed = ScaleByPercent(stats.speed, speed_percent);
  if (speed_flat > 0) {
    const uint64_t add = static_cast<uint64_t>(speed_flat);
    stats.speed = add > std::numeric_limits<uint64_t>::max() - stats.speed
                      ? std::numeric_limits<uint64_t>::max()
                      : stats.speed + add;
  } else if (speed_flat < 0) {
    const uint64_t drop = static_cast<uint64_t>(-speed_flat);
    stats.speed = drop >= stats.speed ? 0 : stats.speed - drop;
  }
  stats.damage_taken_percent = damage_taken_percent;
  stats.damage_dealt_percent = damage_dealt_percent;
  if (stats.hp > stats.max_hp) stats.hp = stats.max_hp;
  return stats;
}

StatsResolver::DamageResult StatsResolver::ApplyDamage(
    BattleActor& target, uint64_t raw, bool ignore_mitigation,
    uint8_t damage_type) const {
  DamageResult result;
  if (raw == 0) return result;
  if (target.repair_left > 0) return result;  // 秽土 repair state ignores damage
  const BattleStats stats = Resolve(target);
  uint64_t remaining =
      ignore_mitigation ? raw : ScaleByPercent(raw, stats.damage_taken_percent);
  if (!ignore_mitigation && remaining > 0) {
    uint64_t flat_mitigation = 0;
    if (damage_type >= 5 && damage_type <= 8) {
      flat_mitigation = stats.armor;
    } else if (damage_type >= 1 && damage_type <= 4) {
      flat_mitigation = stats.magic_resist;
    }
    if (flat_mitigation > 0) {
      remaining = remaining > flat_mitigation
                      ? remaining - flat_mitigation
                      : 1;
    }
  }
  if (!ignore_mitigation && remaining > 0 && target.chakra_max > 0 &&
      target.chakra_cost_damaged > 0 && target.chakra_mitigation_bp > 0 &&
      target.chakra >= target.chakra_cost_damaged) {
    target.chakra -= target.chakra_cost_damaged;
    const int32_t keep_bp = std::max<int32_t>(
        0, 10000 - std::min<int32_t>(10000, target.chakra_mitigation_bp));
    remaining = static_cast<uint64_t>(
        static_cast<__uint128_t>(remaining) * static_cast<uint64_t>(keep_bp) /
        10000);
    if (remaining == 0) return result;
  }
  if (!ignore_mitigation && remaining > 0 &&
      target.trainer_shield_reduction_bp > 0) {
    bool has_shield = false;
    for (const BattleBuff& buff : target.buffs) {
      if (buff.shield_hp > 0 ||
          (buff.shield_percent > 0 && buff.shield_charges > 0)) {
        has_shield = true;
        break;
      }
    }
    if (has_shield) {
      const int32_t bp = std::max<int32_t>(
          0, std::min<int32_t>(10000, target.trainer_shield_reduction_bp));
      remaining = static_cast<uint64_t>(
          static_cast<__uint128_t>(remaining) *
          static_cast<uint64_t>(10000 - bp) / 10000);
      if (remaining == 0) return result;
    }
  }
  uint64_t absorbed = 0;
  for (BattleBuff& buff : target.buffs) {
    if (buff.shield_hp > 0 && remaining > 0) {
      const uint64_t absorb = std::min<uint64_t>(remaining, buff.shield_hp);
      buff.shield_hp -= absorb;
      remaining -= absorb;
      absorbed += absorb;
    }
    if (buff.shield_percent <= 0 || buff.shield_charges == 0 || remaining == 0) {
      continue;
    }
    const int32_t percent =
        std::max<int32_t>(0, std::min<int32_t>(100, buff.shield_percent));
    const uint64_t absorb = remaining * static_cast<uint64_t>(percent) / 100;
    remaining -= absorb;
    absorbed += absorb;
    --buff.shield_charges;
    if (buff.shield_charges == 0 && buff.shield_recharge_delay > 0) {
      buff.shield_recharge_left = buff.shield_recharge_delay;
    }
  }
  target.buffs.erase(
      std::remove_if(target.buffs.begin(), target.buffs.end(),
                     [](const BattleBuff& buff) {
                       return (buff.shield_percent > 0 &&
                               buff.shield_charges == 0 &&
                               buff.shield_recharge_delay == 0) ||
                              (buff.shield_hp_max > 0 && buff.shield_hp == 0);
                     }),
      target.buffs.end());
  uint64_t hp_loss = std::min<uint64_t>(remaining, target.hp);
  if ((target.moon_guard || target.lunar_protect ||
       target.necrozma_blessed) &&
      hp_loss >= target.hp) {
    hp_loss = target.hp > 1 ? static_cast<uint64_t>(target.hp - 1) : 0;
  }
  target.hp -= static_cast<uint32_t>(hp_loss);
  result.hp_loss = hp_loss;
  result.shield_absorbed = absorbed;
  result.dealt_damage = hp_loss + absorbed;
  result.lethal = hp_loss > 0 && target.hp == 0;
  if (result.lethal && target.revive_charges > 0 && !target.revive_blocked) {
    --target.revive_charges;
    const uint32_t pct = target.revive_hp_percent == 0 ? 100 : target.revive_hp_percent;
    uint64_t restored = static_cast<uint64_t>(target.max_hp) * pct / 100;
    if (restored == 0) restored = 1;
    if (restored > target.max_hp) restored = target.max_hp;
    target.hp = static_cast<uint32_t>(restored);
    if (target.energy_max > 0) {
      const uint32_t anger_pct =
          target.revive_anger_percent == 0 ? 100 : target.revive_anger_percent;
      target.anger = static_cast<uint32_t>(
          static_cast<uint64_t>(target.energy_max) * anger_pct / 100);
    }
    result.revived = true;
    result.revived_hp = target.hp;
    result.lethal = false;
    target.duel_last_stand_used = false;
    target.duel_guard_hits = 0;
  }
  return result;
}

bool BattleTeam::Add(BattleActor actor) {
  if (count >= members.size()) return false;
  actor.camp = camp;
  if (actor.uid == 0) {
    actor.uid = (static_cast<uint64_t>(camp + 1) << 32) | static_cast<uint64_t>(count + 1);
  }
  if (actor.slot == 0) {
    actor.slot = camp == 0 ? static_cast<int8_t>(count + 1)
                           : static_cast<int8_t>(-(static_cast<int>(count) + 1));
  }
  members[count++] = std::move(actor);
  return true;
}

bool BattleTeam::AllDead() const {
  if (count == 0) return true;
  for (size_t i = 0; i < count; ++i) {
    if (members[i].hp > 0) return false;
  }
  return true;
}

uint64_t BattleTeam::TotalDamage() const {
  uint64_t total = 0;
  for (size_t i = 0; i < count; ++i) total += members[i].damage_dealt;
  return total;
}

uint64_t BattleTeam::TotalHp() const {
  uint64_t total = 0;
  for (size_t i = 0; i < count; ++i) total += members[i].hp;
  return total;
}

uint64_t BattleTeam::TotalMaxHp() const {
  uint64_t total = 0;
  for (size_t i = 0; i < count; ++i) total += members[i].max_hp;
  return total;
}

BattleActor* BattleTeam::FindBySlot(int8_t slot) {
  for (size_t i = 0; i < count; ++i) {
    if (members[i].slot == slot) return &members[i];
  }
  return nullptr;
}

const BattleActor* BattleTeam::FindBySlot(int8_t slot) const {
  for (size_t i = 0; i < count; ++i) {
    if (members[i].slot == slot) return &members[i];
  }
  return nullptr;
}

BattleActor* BattleTeam::FirstAlive() {
  for (size_t i = 0; i < count; ++i) {
    if (members[i].hp > 0) return &members[i];
  }
  return nullptr;
}

const BattleActor* BattleTeam::FirstAlive() const {
  for (size_t i = 0; i < count; ++i) {
    if (members[i].hp > 0) return &members[i];
  }
  return nullptr;
}

BattleResult ResolveBattle(const BattleActor& player, const BattleActor& enemy,
                           uint64_t seed, uint32_t reward_exp, uint32_t reward_gold) {
  BattleResult result;
  result.seed = seed;

  BattleActor self = player;
  BattleActor foe = enemy;
  std::mt19937_64 rng(seed);

  bool player_first = self.speed >= foe.speed;
  auto damage_of = [&rng](const BattleActor& attacker, const BattleActor& defender) {
    const uint32_t spread = std::max<uint32_t>(1, attacker.attack / 4);
    std::uniform_int_distribution<uint32_t> roll(0, spread);
    const uint64_t roll_value = roll(rng);
    uint64_t damage =
        DamageFromRoll(attacker.attack, defender.max_hp, roll_value, 0);
    damage = ApplyTrainerCrushDamage(attacker, damage, rng);
    return static_cast<uint32_t>(
        std::min<uint64_t>(damage, std::numeric_limits<uint32_t>::max()));
  };

  for (uint8_t round = 1; round <= 20; ++round) {
    result.rounds = round;
    const bool self_slow = self.trainer_round_slow_points > 0 &&
                           self.trainer_round_slow_targets > 0;
    const bool foe_slow = foe.trainer_round_slow_points > 0 &&
                          foe.trainer_round_slow_targets > 0;
    if (self_slow || foe_slow) {
      if (self_slow) ApplyTrainerRoundSlow(self, {&foe}, rng);
      if (foe_slow) ApplyTrainerRoundSlow(foe, {&self}, rng);
      const StatsResolver resolver;
      player_first = resolver.Resolve(self).speed >=
                     resolver.Resolve(foe).speed;
    }
    for (int turn = 0; turn < 2; ++turn) {
      const bool self_attacks = (turn == 0) == player_first;
      BattleActor& attacker = self_attacks ? self : foe;
      BattleActor& defender = self_attacks ? foe : self;
      const uint32_t damage = damage_of(attacker, defender);
      defender.hp = damage >= defender.hp ? 0 : defender.hp - damage;
      result.log.push_back(BattleLogEntry{round, static_cast<uint8_t>(self_attacks ? 0 : 1),
                                          damage, defender.hp});
      if (defender.hp == 0) break;
    }
    for (BattleActor* actor : {&self, &foe}) {
      actor->buffs.erase(
          std::remove_if(actor->buffs.begin(), actor->buffs.end(),
                         [](const BattleBuff& buff) {
                           return buff.buff_id == TrainerProfBuffId(5) &&
                                  !buff.is_permanent;
                         }),
          actor->buffs.end());
    }
    if (self.hp == 0 || foe.hp == 0) break;
  }

  result.win = foe.hp == 0 && self.hp > 0;
  result.player_hp_left = self.hp;
  result.player_max_hp = self.max_hp;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor == 0) result.player_damage += entry.damage;
  }
  if (result.win) {
    result.exp = reward_exp;
    result.gold = reward_gold;
  } else {
    result.exp = reward_exp / 4;
    result.gold = reward_gold / 4;
  }
  return result;
}

uint8_t ResolveCloneAdvanceLevel(const BattleActor& actor) {
  auto has_passive = [&actor](uint32_t id) {
    bool has_slots = false;
    for (uint16_t slot : actor.skill_slots) {
      if (slot != 0) {
        has_slots = true;
        break;
      }
    }
    if (has_slots) {
      for (size_t slot = 2; slot < actor.skill_slots.size(); ++slot) {
        if (actor.skill_slots[slot] == id) return true;
      }
      return false;
    }
    for (size_t slot = 2; slot < actor.skill_ids.size(); ++slot) {
      if (actor.skill_ids[slot] == id) return true;
    }
    return false;
  };
  if (!has_passive(17337) && !has_passive(27337)) return 0;
  if (has_passive(17336) || has_passive(27336)) return 30;
  if (has_passive(17335) || has_passive(27335)) return 25;
  if (has_passive(17334) || has_passive(27334)) return 20;
  if (has_passive(17333) || has_passive(27333)) return 15;
  if (has_passive(17338) || has_passive(27338)) return 10;
  return 5;
}

int32_t FlameExecuteChanceBp(uint32_t attack_count) {
  if (attack_count == 0) return 100;
  const int64_t bonus = static_cast<int64_t>((attack_count - 1) / 10) * 100;
  return static_cast<int32_t>(std::min<int64_t>(10000, 100 + bonus));
}

void ApplyMedalCombinations(const SkillCatalog& skills, BattleTeam& team) {
  std::vector<uint16_t> active;
  for (size_t i = 0; i < team.count; ++i) {
    for (uint16_t id : team.members[i].medal_combination_ids) {
      if (id == 0) continue;
      if (std::find(active.begin(), active.end(), id) == active.end() &&
          skills.FindMedalCombination(id) != nullptr) {
        active.push_back(id);
      }
    }
  }
  for (uint16_t id : active) {
    const SkillDef* def = skills.FindMedalCombination(id);
    if (def == nullptr) continue;
    const uint32_t buff_id = MedalCombinationBuffId(id);
    for (size_t i = 0; i < team.count; ++i) {
      BattleActor& actor = team.members[i];
      if (actor.hp == 0) continue;
      BattleBuff buff;
      buff.buff_id = buff_id;
      buff.is_debuff = false;
      bool has_effect = false;
      if (def->primary_family == SkillFamily::kStatBuff) {
        const int32_t percent = def->percent_bp / 100;
        if (def->flat_value != 0) {
          if (def->HasStat(kSkillStatMask_Attack)) {
            buff.attack_flat += def->flat_value;
            has_effect = true;
          }
          if (def->HasStat(kSkillStatMask_Armor)) {
            buff.armor_flat += def->flat_value;
            has_effect = true;
          }
          if (def->HasStat(kSkillStatMask_ArmorBreak)) {
            buff.armor_break_flat += def->flat_value;
            has_effect = true;
          }
        }
        if (percent != 0 && def->HasStat(kSkillStatMask_DamageValue)) {
          buff.damage_dealt_percent += percent;
          has_effect = true;
        }
        if (percent != 0 && def->HasStat(kSkillStatMask_Attack)) {
          buff.attack_percent += percent;
          has_effect = true;
        }
        if (percent != 0 && def->HasStat(kSkillStatMask_Armor)) {
          buff.defense_percent += percent;
          has_effect = true;
        }
        buff.is_permanent = true;
      } else if (def->primary_family == SkillFamily::kShield) {
        const int32_t percent = def->percent_bp / 100;
        if (def->HasTiming(kSkillTimingMask_OnEnter) &&
            def->HasStat(kSkillStatMask_Hp) && percent > 0) {
          uint64_t pool = static_cast<uint64_t>(actor.max_hp) *
                          static_cast<uint64_t>(percent) / 100;
          if (pool == 0) pool = 1;
          buff.shield_hp = pool;
          buff.shield_hp_max = pool;
          buff.is_permanent = true;
          has_effect = true;
        } else if (percent != 0) {
          buff.damage_taken_percent -= percent;
          buff.is_permanent = true;
          has_effect = true;
        }
      } else if (def->primary_family == SkillFamily::kComboChase &&
                 def->HasTiming(kSkillTimingMask_OnEnter) &&
                 def->times > 1) {
        buff.attacks_per_turn =
            static_cast<uint8_t>(std::min<int16_t>(255, def->times));
        buff.turns_left = static_cast<uint8_t>(
            std::max<int16_t>(1, std::min<int16_t>(255, def->duration)));
        buff.is_permanent = false;
        has_effect = true;
      }
      if (has_effect) actor.buffs.push_back(buff);
    }
  }
}

void ApplyAwakeStartup(const SkillCatalog& skills, BattleTeam& team) {
  for (size_t i = 0; i < team.count; ++i) {
    BattleActor& actor = team.members[i];
    if (actor.hp == 0) continue;
    for (uint16_t awake_id : actor.awake_skill_ids) {
      if (awake_id == 0) continue;
      const SkillDef* def = skills.FindAwake(awake_id);
      if (def == nullptr) continue;
      if (def->primary_family == SkillFamily::kStatBuff &&
          def->timing_mask == 0 && !def->HasTag(kSkillTagMask_Dot)) {
        BattleBuff buff;
        buff.buff_id = AwakeSkillBuffId(awake_id);
        buff.is_debuff = false;
        buff.is_permanent = true;
        bool has_buff = false;
        if (def->flat_value != 0) {
          if (def->HasStat(kSkillStatMask_Attack)) {
            buff.attack_flat += def->flat_value;
            has_buff = true;
          }
          if (def->HasStat(kSkillStatMask_ArmorBreak)) {
            buff.armor_break_flat += def->flat_value;
            has_buff = true;
          }
          if (def->HasStat(kSkillStatMask_MagicPen)) {
            buff.magic_pen_flat += def->flat_value;
            has_buff = true;
          }
          if (def->HasStat(kSkillStatMask_Armor)) {
            buff.armor_flat += def->flat_value;
            has_buff = true;
          }
          if (def->HasStat(kSkillStatMask_MagicResist)) {
            const int32_t resist =
                def->HasStat(kSkillStatMask_Armor) && def->value2 > 0.0f
                    ? static_cast<int32_t>(std::lround(def->value2))
                    : def->flat_value;
            buff.magic_resist_flat += resist;
            has_buff = true;
          }
          if (def->HasStat(kSkillStatMask_Hp)) {
            int32_t hp_add = def->flat_value;
            if (def->HasStat(kSkillStatMask_Attack) && def->value2 > 0.0f) {
              hp_add = static_cast<int32_t>(std::lround(def->value2));
            }
            if (hp_add > 0) {
              const uint64_t new_max = std::min<uint64_t>(
                  std::numeric_limits<uint32_t>::max(),
                  static_cast<uint64_t>(actor.max_hp) +
                      static_cast<uint64_t>(hp_add));
              actor.max_hp = static_cast<uint32_t>(new_max);
              actor.hp = static_cast<uint32_t>(std::min<uint64_t>(
                  new_max, static_cast<uint64_t>(actor.hp) +
                               static_cast<uint64_t>(hp_add)));
            }
          }
        }
        if (has_buff) actor.buffs.push_back(buff);
      } else if (def->primary_family == SkillFamily::kAura &&
                 def->HasTiming(kSkillTimingMask_OnEnter)) {
        const int32_t pct1 = def->percent_bp / 100;
        const int32_t pct2 =
            (def->percent2_bp > 0 ? def->percent2_bp : def->percent_bp) / 100;
        for (size_t j = 0; j < team.count; ++j) {
          BattleActor& ally = team.members[j];
          if (ally.hp == 0) continue;
          BattleBuff buff;
          buff.buff_id = AwakeSkillBuffId(awake_id);
          buff.is_debuff = false;
          buff.is_permanent = true;
          bool has_buff = false;
          if (def->HasStat(kSkillStatMask_Attack) && pct1 != 0) {
            buff.attack_percent += pct1;
            has_buff = true;
          }
          if (def->HasStat(kSkillStatMask_Hp) && pct2 != 0) {
            ally.max_hp = static_cast<uint32_t>(std::min<uint64_t>(
                std::numeric_limits<uint32_t>::max(),
                StatsResolver::ScaleByPercent(ally.max_hp, pct2)));
            ally.hp = static_cast<uint32_t>(std::min<uint64_t>(
                std::min<uint64_t>(ally.max_hp,
                                   std::numeric_limits<uint32_t>::max()),
                StatsResolver::ScaleByPercent(ally.hp, pct2)));
            if (ally.hp > ally.max_hp) ally.hp = ally.max_hp;
          }
          if (has_buff) ally.buffs.push_back(buff);
        }
      } else if (def->primary_family == SkillFamily::kPassive &&
                 def->HasStat(kSkillStatMask_Crit) &&
                 def->flat_value > 0) {
        BattleBuff buff;
        buff.buff_id = AwakeSkillBuffId(awake_id);
        buff.is_debuff = false;
        buff.is_permanent = true;
        buff.crit_flat += def->flat_value;
        actor.buffs.push_back(buff);
      }
    }
  }
}

namespace {

uint8_t ResolveAttackDamageType(const SkillCatalog* skills, uint16_t skill_id) {
  if (skills == nullptr) return 0;
  // Empty/missing skill slots perform a physical basic attack.
  if (skill_id == 0) return 5;
  if (const SkillDef* awake = skills->FindAwake(skill_id)) {
    return awake->damage_type;
  }
  const SkillDef* def = skills->Find(skill_id);
  return def == nullptr ? 5 : def->damage_type;
}

void AddTargetLowHpTalentPenetration(const SkillCatalog* skills,
                                     const BattleActor& attacker,
                                     const BattleActor& defender,
                                     uint64_t* armor_break,
                                     uint64_t* magic_pen) {
  if (skills == nullptr || defender.max_hp == 0 || defender.hp == 0) return;
  for (uint32_t point_id : attacker.talent_point_ids) {
    const SkillDef* def = skills->FindTalentPoint(point_id);
    if (def == nullptr ||
        !def->HasCondition(kSkillConditionMask_LowHpTarget) ||
        def->percent_bp <= 0 || def->flat_value <= 0) {
      continue;
    }
    const uint64_t threshold =
        static_cast<uint64_t>(defender.max_hp) *
        static_cast<uint64_t>(def->percent_bp);
    const uint64_t scaled_hp =
        static_cast<uint64_t>(defender.hp) * 10000ULL;
    if (scaled_hp >= threshold) continue;  // strictly below the HP threshold
    if (def->HasStat(kSkillStatMask_ArmorBreak) && armor_break != nullptr) {
      *armor_break += static_cast<uint64_t>(def->flat_value);
    }
    if (def->HasStat(kSkillStatMask_MagicPen) && magic_pen != nullptr) {
      *magic_pen += static_cast<uint64_t>(def->flat_value);
    }
  }
}

bool DescriptionIncreasesPercent(const std::string& text) {
  size_t pos = 0;
  while ((pos = text.find('%', pos)) != std::string::npos) {
    const size_t start = pos > 8 ? pos - 8 : 0;
    const std::string piece = text.substr(start, pos - start);
    if ((piece.find("增加") != std::string::npos ||
         piece.find("提高") != std::string::npos ||
         piece.find("提升") != std::string::npos) &&
        piece.find("降低") == std::string::npos &&
        piece.find("恢复") == std::string::npos) {
      return true;
    }
    ++pos;
  }
  return false;
}

// The four friendship specialization trees (111000..114000) pair each trid
// with two xml/general enchantType values (xml/item/EnchantTypeIcon +
// xml/description/trspecail):
//   trid 1 = water 1 + flying 5
//   trid 2 = fire 2 + psychic 7
//   trid 3 = grass 3 + rock 8
//   trid 4 = electric 4 + fighting 6
bool ActorMatchesTrainerSpecialization(const BattleActor& actor) {
  if (!IsValidTrainerSpecialId(actor.trainer_special_id)) return false;
  const uint16_t trid = static_cast<uint16_t>(actor.trainer_special_id - 1000);
  const uint8_t type = actor.enchant_type;
  switch (trid) {
    case 1: return type == 1 || type == 5;
    case 2: return type == 2 || type == 7;
    case 3: return type == 3 || type == 8;
    case 4: return type == 4 || type == 6;
    default: return false;
  }
}

}  // namespace

void ApplyTalentPassives(const SkillCatalog& skills, BattleTeam& team) {
  constexpr uint64_t kAllFlatStats =
      kSkillStatMask_Attack | kSkillStatMask_Hp | kSkillStatMask_Armor |
      kSkillStatMask_ArmorBreak | kSkillStatMask_MagicResist |
      kSkillStatMask_MagicPen | kSkillStatMask_Crit | kSkillStatMask_Dodge |
      kSkillStatMask_Hit | kSkillStatMask_Tenacity | kSkillStatMask_StunResist;
  for (size_t i = 0; i < team.count; ++i) {
    BattleActor& actor = team.members[i];
    if (actor.hp == 0) continue;
    for (uint32_t point_id : actor.talent_point_ids) {
      const SkillDef* def = skills.FindTalentPoint(point_id);
      if (def == nullptr) continue;
      const uint32_t tree = (point_id / 1000u) * 1000u;
      // 友谊树 (111000..114000 stat rows). The generator marks 111000 rows with
      // condition_mask Crit because their description mentions 暴击, but they
      // are unconditional passive crit grants once a specialization is set, so
      // handle them before the generic condition gate.
      if (tree >= 111000 && tree <= 114000) {
        // 友谊树: same-enchant spirits get the full value, all others half.
        // Without a chosen trainer specialization these rows stay inactive so
        // untouched roles keep their pre-111000 stats and RNG sequence.
        if (!IsValidTrainerSpecialId(actor.trainer_special_id)) continue;
        const bool same_type = ActorMatchesTrainerSpecialization(actor);
        const auto scaled = [same_type](int32_t value) {
          return same_type ? value : value / 2;
        };
        BattleBuff buff;
        buff.buff_id = TalentPointBuffId(point_id);
        buff.is_debuff = false;
        buff.is_permanent = true;
        bool has_buff = false;
        if (tree == 111000 && def->HasStat(kSkillStatMask_Crit) &&
            def->flat_value > 0) {
          buff.crit_flat += scaled(def->flat_value);
          has_buff = true;
        } else if (tree == 112000 && def->HasStat(kSkillStatMask_Attack) &&
                   def->percent_bp > 0) {
          const int32_t percent = scaled(def->percent_bp) / 100;
          if (percent > 0) {
            buff.attack_percent += percent;
            has_buff = true;
          }
        } else if (tree == 113000 && def->HasStat(kSkillStatMask_Hp) &&
                   def->percent_bp > 0) {
          const int32_t percent = scaled(def->percent_bp) / 100;
          if (percent > 0) {
            actor.max_hp = static_cast<uint32_t>(std::min<uint64_t>(
                std::numeric_limits<uint32_t>::max(),
                StatsResolver::ScaleByPercent(actor.max_hp, percent)));
            actor.hp = static_cast<uint32_t>(std::min<uint64_t>(
                std::min<uint64_t>(actor.max_hp,
                                   std::numeric_limits<uint32_t>::max()),
                StatsResolver::ScaleByPercent(actor.hp, percent)));
            if (actor.hp > actor.max_hp) actor.hp = actor.max_hp;
          }
        } else if (tree == 114000 && def->HasStat(kSkillStatMask_Tenacity) &&
                   def->flat_value > 0) {
          actor.tenacity_bp += scaled(def->flat_value);
        }
        if (has_buff) actor.buffs.push_back(buff);
        continue;
      }
      // Conditional/triggered rows need live battle state that this metadata
      // slice does not model yet; keeping them out avoids granting them
      // unconditionally.
      if (def->condition_mask != 0 || def->timing_mask != 0) continue;
      if (def->flat_value > 0 && (def->stat_mask & kAllFlatStats) != 0) {
        const int32_t amount = def->flat_value;
        BattleBuff buff;
        buff.buff_id = TalentPointBuffId(point_id);
        buff.is_debuff = false;
        buff.is_permanent = true;
        bool has_buff = false;
        if (def->HasStat(kSkillStatMask_Attack)) {
          buff.attack_flat += amount;
          has_buff = true;
        }
        if (def->HasStat(kSkillStatMask_Armor)) {
          buff.armor_flat += amount;
          has_buff = true;
        }
        if (def->HasStat(kSkillStatMask_ArmorBreak)) {
          buff.armor_break_flat += amount;
          has_buff = true;
        }
        if (def->HasStat(kSkillStatMask_MagicResist)) {
          buff.magic_resist_flat += amount;
          has_buff = true;
        }
        if (def->HasStat(kSkillStatMask_MagicPen)) {
          buff.magic_pen_flat += amount;
          has_buff = true;
        }
        if (def->HasStat(kSkillStatMask_Crit)) {
          buff.crit_flat += amount;
          has_buff = true;
        }
        if (def->HasStat(kSkillStatMask_Hp)) {
          const uint64_t add = static_cast<uint64_t>(amount);
          const uint64_t new_max = std::min<uint64_t>(
              std::numeric_limits<uint32_t>::max(),
              static_cast<uint64_t>(actor.max_hp) + add);
          actor.max_hp = static_cast<uint32_t>(new_max);
          actor.hp = static_cast<uint32_t>(std::min<uint64_t>(
              new_max, static_cast<uint64_t>(actor.hp) + add));
        }
        if (def->HasStat(kSkillStatMask_Dodge)) {
          actor.dodge_bp = static_cast<uint16_t>(
              std::min<int32_t>(10000, static_cast<int32_t>(actor.dodge_bp) + amount));
        }
        if (def->HasStat(kSkillStatMask_Hit)) actor.hit_bp += amount;
        if (def->HasStat(kSkillStatMask_Tenacity)) actor.tenacity_bp += amount;
        if (def->HasStat(kSkillStatMask_StunResist)) actor.stun_resist_bp += amount;
        if (has_buff) actor.buffs.push_back(buff);
      }
      if (def->percent_bp <= 0) continue;
      if (def->description.find("转奥义值") != std::string::npos) continue;
      if (!def->description.empty() &&
          !DescriptionIncreasesPercent(def->description)) {
        continue;
      }
      const int32_t percent = def->percent_bp / 100;
      if (percent <= 0) continue;
      BattleBuff buff;
      buff.buff_id = TalentPointBuffId(point_id);
      buff.is_debuff = false;
      buff.is_permanent = true;
      bool has_buff = false;
      if (def->HasStat(kSkillStatMask_Attack)) {
        buff.attack_percent += percent;
        has_buff = true;
      }
      if (def->HasStat(kSkillStatMask_Hp)) {
        actor.max_hp = static_cast<uint32_t>(std::min<uint64_t>(
            std::numeric_limits<uint32_t>::max(),
            StatsResolver::ScaleByPercent(actor.max_hp, percent)));
        actor.hp = static_cast<uint32_t>(std::min<uint64_t>(
            std::min<uint64_t>(actor.max_hp,
                               std::numeric_limits<uint32_t>::max()),
            StatsResolver::ScaleByPercent(actor.hp, percent)));
        if (actor.hp > actor.max_hp) actor.hp = actor.max_hp;
      }
      if (has_buff) actor.buffs.push_back(buff);
    }
  }
}

void ApplyTalentBattlePassives(const SkillCatalog& skills, BattleTeam& own,
                               BattleTeam& foe, TalentPassivePhase phase,
                               uint8_t round,
                               std::vector<BattleLogEntry>* log) {
  std::vector<uint32_t> point_ids;
  auto collect = [&](const BattleTeam& team) {
    for (size_t i = 0; i < team.count; ++i) {
      for (uint32_t pid : team.members[i].talent_point_ids) {
        if (std::find(point_ids.begin(), point_ids.end(), pid) ==
            point_ids.end()) {
          point_ids.push_back(pid);
        }
      }
    }
  };
  collect(own);

  auto find_buff = [](BattleActor& actor, uint32_t buff_id) -> BattleBuff* {
    for (BattleBuff& buff : actor.buffs) {
      if (buff.buff_id == buff_id) return &buff;
    }
    return nullptr;
  };
  auto find_owner_slot = [&](uint32_t point_id) -> int8_t {
    for (size_t i = 0; i < own.count; ++i) {
      const BattleActor& actor = own.members[i];
      if (actor.hp == 0) continue;
      if (std::find(actor.talent_point_ids.begin(),
                    actor.talent_point_ids.end(),
                    point_id) != actor.talent_point_ids.end()) {
        return actor.slot;
      }
    }
    return own.count > 0 ? own.members[0].slot : 0;
  };

  for (uint32_t pid : point_ids) {
    const SkillDef* def = skills.FindTalentPoint(pid);
    if (def == nullptr) continue;
    const uint32_t tree = (pid / 1000u) * 1000u;
    const uint32_t buff_id = TalentPointBuffId(pid);

    if (phase == TalentPassivePhase::kOnEnter) {
      if (tree == 31000 || tree == 32000 || tree == 33000 ||
          tree == 34000) {
        const bool want_front = tree == 32000 || tree == 34000;
        const bool want_dodge = tree == 33000 || tree == 34000;
        const int32_t amount = def->flat_value;
        if (amount <= 0) continue;
        for (size_t i = 0; i < own.count; ++i) {
          BattleActor& actor = own.members[i];
          if (actor.hp == 0) continue;
          const int slot_magnitude = actor.slot < 0 ? -static_cast<int>(actor.slot)
                                                   : static_cast<int>(actor.slot);
          const bool front = slot_magnitude >= 1 && slot_magnitude <= 4;
          if (front != want_front) continue;
          if (want_dodge) {
            actor.dodge_bp = static_cast<uint16_t>(
                std::min<int32_t>(10000, static_cast<int32_t>(actor.dodge_bp) +
                                             amount));
          } else {
            BattleBuff* buff = find_buff(actor, buff_id);
            if (buff == nullptr) {
              BattleBuff created;
              created.buff_id = buff_id;
              created.is_permanent = true;
              actor.buffs.push_back(created);
              buff = &actor.buffs.back();
            }
            buff->crit_flat = amount;
          }
        }
        continue;
      }
      if (tree == 91000 || tree == 94000) {
        const int8_t owner_slot = find_owner_slot(pid);
        for (size_t i = 0; i < foe.count; ++i) {
          BattleActor& target = foe.members[i];
          if (target.hp == 0) continue;
          BattleBuff* buff = find_buff(target, buff_id);
          if (buff == nullptr) {
            BattleBuff debuff;
            debuff.buff_id = buff_id;
            debuff.is_debuff = true;
            debuff.is_permanent = true;
            debuff.source_slot = owner_slot;
            target.buffs.push_back(debuff);
            buff = &target.buffs.back();
          }
          if (tree == 91000) {
            buff->reflect_percent = -def->percent_bp;
          } else {
            buff->lifesteal_percent = -def->percent_bp;
          }
        }
        continue;
      }
      // 111000..114000 specialization stat rows are handled as unconditional
      // stat passives by ApplyTalentPassives; nothing to do in battle phases.
    }

    if (tree == 22000 || tree == 23000) {
      if (phase != TalentPassivePhase::kOnEnter &&
          phase != TalentPassivePhase::kRoundStart) {
        continue;
      }
      size_t own_alive = 0;
      size_t foe_alive = 0;
      for (size_t i = 0; i < own.count; ++i) {
        if (own.members[i].hp > 0) ++own_alive;
      }
      for (size_t i = 0; i < foe.count; ++i) {
        if (foe.members[i].hp > 0) ++foe_alive;
      }
      const bool active =
          tree == 22000 ? foe_alive <= 3 : own_alive >= 3;
      for (size_t i = 0; i < own.count; ++i) {
        BattleActor& actor = own.members[i];
        if (actor.hp == 0) continue;
        BattleBuff* buff = find_buff(actor, buff_id);
        if (!active) {
          if (buff != nullptr) {
            actor.buffs.erase(
                std::remove_if(actor.buffs.begin(), actor.buffs.end(),
                               [&](const BattleBuff& item) {
                                 return item.buff_id == buff_id;
                               }),
                actor.buffs.end());
          }
          continue;
        }
        if (buff == nullptr) {
          BattleBuff created;
          created.buff_id = buff_id;
          created.is_permanent = true;
          actor.buffs.push_back(created);
          buff = &actor.buffs.back();
        }
        if (tree == 22000) {
          buff->armor_break_flat = def->flat_value;
          buff->magic_pen_flat = def->flat_value;
        } else {
          buff->armor_flat = def->flat_value;
          buff->magic_resist_flat = def->flat_value;
        }
      }
      continue;
    }

    if (phase == TalentPassivePhase::kRoundStart) {
      if (tree == 62000 && def->flat_value > 0) {
        for (size_t i = 0; i < own.count; ++i) {
          BattleActor& actor = own.members[i];
          if (actor.hp == 0) continue;
          BattleBuff* buff = find_buff(actor, buff_id);
          if (buff == nullptr) {
            BattleBuff created;
            created.buff_id = buff_id;
            created.is_permanent = true;
            actor.buffs.push_back(created);
            buff = &actor.buffs.back();
          }
          buff->armor_break_flat += def->flat_value;
          buff->magic_pen_flat += def->flat_value;
        }
      } else if (tree == 81000 && def->energy_value < 0) {
        const uint32_t cost =
            static_cast<uint32_t>(-def->energy_value);
        for (size_t i = 0; i < foe.count; ++i) {
          BattleActor& target = foe.members[i];
          if (target.hp == 0) continue;
          target.anger = target.anger > cost ? target.anger - cost : 0;
        }
      } else if (tree == 101000 && def->energy_value > 0) {
        const int32_t gain = def->energy_value;
        for (size_t i = 0; i < own.count; ++i) {
          BattleActor& actor = own.members[i];
          if (actor.hp == 0) continue;
          const uint32_t cap = actor.energy_max + 100;
          actor.anger = static_cast<uint32_t>(std::min<int64_t>(
              cap, static_cast<int64_t>(actor.anger) + gain));
        }
      }
      continue;
    }

    if (phase == TalentPassivePhase::kRoundEnd && tree == 63000 &&
        def->percent_bp > 0) {
      const int8_t owner_slot = find_owner_slot(pid);
      for (size_t i = 0; i < own.count; ++i) {
        BattleActor& target = own.members[i];
        if (target.hp == 0) continue;
        uint64_t amount = static_cast<uint64_t>(
            static_cast<__uint128_t>(target.max_hp) *
            static_cast<uint64_t>(def->percent_bp) / 10000);
        if (amount == 0) amount = 1;
        const uint64_t room =
            target.max_hp > target.hp ? target.max_hp - target.hp : 0;
        const uint64_t healed = std::min(amount, room);
        if (healed == 0) continue;
        target.hp += static_cast<uint32_t>(healed);
        if (log != nullptr) {
          BattleLogEntry heal_log;
          heal_log.round = round;
          heal_log.actor = own.camp;
          heal_log.hp_left = target.hp;
          heal_log.heal = healed;
          heal_log.target_slot = target.slot;
          heal_log.actor_slot = owner_slot;
          heal_log.skill_id = static_cast<uint16_t>(pid);
          log->push_back(heal_log);
        }
      }
    }
  }
}

BattleResult ResolveTeamBattle(const BattleTeam& player, const BattleTeam& enemy,
                               uint64_t seed, uint32_t reward_exp, uint32_t reward_gold,
                               const SkillCatalog* skills) {
  BattleResult result;
  result.seed = seed;
  BattleTeam teams[2] = {player, enemy};
  teams[0].camp = 0;
  teams[1].camp = 1;
  for (size_t camp = 0; camp < 2; ++camp) {
    for (size_t i = 0; i < teams[camp].count; ++i) {
      teams[camp].members[i].camp = static_cast<uint8_t>(camp);
      teams[camp].members[i].damage_dealt = 0;
      if (teams[camp].members[i].energy_max == 0) {
        teams[camp].members[i].energy_max = 100;
      }
    }
  }

  const StatsResolver resolver;
  std::mt19937_64 rng(seed);

  // 17337/27337: copy a random living enemy's appearance and active skills.
  // Super/神宠 enemies (xml/supergeneral) are excluded ("不能复制超级精灵").
  struct CloneSnapshot {
    uint32_t type_id = 0;
    std::string name;
    uint16_t normal = 0;
    uint16_t ultimate = 0;
  };
  std::array<std::vector<CloneSnapshot>, 2> clone_snapshots;
  for (size_t camp = 0; camp < 2; ++camp) {
    clone_snapshots[camp].reserve(teams[camp].count);
    for (size_t i = 0; i < teams[camp].count; ++i) {
      const BattleActor& actor = teams[camp].members[i];
      CloneSnapshot snap;
      snap.type_id = actor.type_id;
      snap.name = actor.name;
      snap.normal =
          actor.skill_slots[0] != 0
              ? actor.skill_slots[0]
              : (actor.skill_ids.empty() ? 0 : actor.skill_ids[0]);
      snap.ultimate =
          actor.skill_slots[1] != 0
              ? actor.skill_slots[1]
              : (actor.skill_ids.size() > 1 ? actor.skill_ids[1] : 0);
      clone_snapshots[camp].push_back(snap);
    }
  }
  for (size_t camp = 0; camp < 2; ++camp) {
    for (size_t i = 0; i < teams[camp].count; ++i) {
      BattleActor& actor = teams[camp].members[i];
      const uint8_t clone_level = ResolveCloneAdvanceLevel(actor);
      if (clone_level == 0) continue;
      const BattleTeam& foe = teams[1 - camp];
      std::vector<size_t> alive_indices;
      for (size_t j = 0; j < foe.count; ++j) {
        if (foe.members[j].hp > 0 && !foe.members[j].is_divine) {
          alive_indices.push_back(j);
        }
      }
      if (alive_indices.empty()) continue;
      size_t picked = alive_indices.front();
      if (alive_indices.size() > 1) {
        std::uniform_int_distribution<size_t> pick(0,
                                                   alive_indices.size() - 1);
        picked = alive_indices[pick(rng)];
      }
      const CloneSnapshot& snap = clone_snapshots[1 - camp][picked];
      actor.clone_applied = true;
      actor.clone_flash = false;
      for (size_t slot = 2; slot < actor.skill_slots.size(); ++slot) {
        if (actor.skill_slots[slot] == 27337) actor.clone_flash = true;
      }
      for (size_t slot = 2; slot < actor.skill_ids.size(); ++slot) {
        if (actor.skill_ids[slot] == 27337) actor.clone_flash = true;
      }
      actor.clone_advance_level = clone_level;
      actor.clone_source_type_id = snap.type_id;
      actor.type_id = snap.type_id;
      actor.name = snap.name;
      actor.skill_slots[0] = snap.normal;
      actor.skill_slots[1] = snap.ultimate;
      if (!actor.skill_ids.empty()) actor.skill_ids[0] = snap.normal;
      if (actor.skill_ids.size() > 1) actor.skill_ids[1] = snap.ultimate;
    }
  }

  auto collect_passive_ids = [](const BattleActor& actor) {
    return CollectPassiveSkillIds(actor);
  };
  auto has_medal_skill_id = [](const BattleActor& actor, uint16_t want) {
    for (uint16_t id : actor.medal_skill_ids) {
      if (id == want) return true;
    }
    return false;
  };
  auto try_interrupt_medal_attack = [&](const BattleTeam* defender_team) {
    if (defender_team == nullptr) return false;
    bool has_interrupt = false;
    for (size_t i = 0; i < defender_team->count; ++i) {
      const BattleActor& member = defender_team->members[i];
      if (member.hp > 0 && has_medal_skill_id(member, 43021)) {
        has_interrupt = true;
        break;
      }
    }
    if (!has_interrupt) return false;
    std::uniform_int_distribution<int> dist(0, 9999);
    return dist(rng) < 2500;
  };
  auto has_passive_id_any = [&](const BattleActor& actor, uint32_t want) {
    for (uint32_t id : collect_passive_ids(actor)) {
      if (id == want) return true;
    }
    return false;
  };
  auto trigger_chance_bp = [](const SkillDef& def) {
    if (def.chance_bp > 0) return def.chance_bp;
    if (def.percent_bp > 0) return def.percent_bp;
    return 10000;
  };
  auto roll_chance = [&rng](int32_t chance_bp) {
    if (chance_bp <= 0) return true;
    std::uniform_int_distribution<int> dist(0, 9999);
    return dist(rng) < std::min<int>(10000, chance_bp);
  };

  constexpr uint16_t kGhostMarkSkill = 37173;
  constexpr uint16_t kGhostChanceUpgrade = 37174;
  constexpr uint16_t kGhostPowerUpgrade = 37175;
  constexpr uint16_t kGhostMarkUpgradeII = 47174;
  auto is_ghost_owner = [&](const BattleActor& actor) {
    for (uint32_t id : collect_passive_ids(actor)) {
      if (id == kGhostMarkSkill || id == kGhostChanceUpgrade ||
          id == kGhostPowerUpgrade || id == kGhostMarkUpgradeII) {
        return true;
      }
    }
    return false;
  };
  auto count_ghost_marks = [&]() {
    int count = 0;
    for (size_t camp = 0; camp < 2; ++camp) {
      for (size_t i = 0; i < teams[camp].count; ++i) {
        for (const BattleBuff& buff : teams[camp].members[i].buffs) {
          if (buff.is_debuff && buff.buff_id == kGhostMarkSkill) ++count;
        }
      }
    }
    return count;
  };
  auto clear_ghost_marks_for = [&](uint64_t source_uid) {
    for (size_t camp = 0; camp < 2; ++camp) {
      for (size_t i = 0; i < teams[camp].count; ++i) {
        std::vector<BattleBuff>& buffs = teams[camp].members[i].buffs;
        buffs.erase(
            std::remove_if(buffs.begin(), buffs.end(),
                           [&](const BattleBuff& buff) {
                             return buff.is_debuff && !buff.is_curse &&
                                    (buff.buff_id == kGhostMarkSkill ||
                                     buff.buff_id == 38075) &&
                                    buff.source_uid == source_uid;
                           }),
            buffs.end());
      }
    }
  };

  // Passive scheduler for raw slot indices 2..12 (skill3..skill12, skill100):
  // energy passives add on-enter anger (e.g. 1003 初始能量 +100), aura/reflect
  // passives install permanent team/self buffs, and revive passives grant one
  // death save. Active slots 0/1 are never scheduled here, so a passive
  // damage-coefficient row cannot be mistaken for an attack buff.
  if (skills != nullptr) {
    for (size_t camp = 0; camp < 2; ++camp) {
      for (size_t i = 0; i < teams[camp].count; ++i) {
        BattleActor& actor = teams[camp].members[i];
        if (actor.hp == 0) continue;
        BattleTeam& own_team = teams[camp];
        BattleTeam& foe_team = teams[1 - camp];
        const std::vector<uint32_t> passive_ids = collect_passive_ids(actor);
        for (uint32_t skill_id : passive_ids) {
          if (skill_id == 0 || skill_id > 0xFFFF) continue;
          const SkillDef* def = skills->Find(static_cast<uint16_t>(skill_id));
          if (def == nullptr) continue;
          if (def->HasStat(kSkillStatMask_EnergyMax) &&
              def->flat_value > 0) {
            actor.energy_max += static_cast<uint32_t>(def->flat_value);
          }
          if (def->HasStat(kSkillStatMask_InitialEnergy) &&
              def->flat_value > 0) {
            actor.anger += static_cast<uint32_t>(def->flat_value);
          } else if (def->primary_family == SkillFamily::kEnergy &&
                     def->HasTiming(kSkillTimingMask_OnEnter) &&
                     def->flat_value > 0 &&
                     !def->HasStat(kSkillStatMask_EnergyMax)) {
            actor.anger += static_cast<uint32_t>(def->flat_value);
          }
          if (def->primary_family == SkillFamily::kPassive &&
              def->HasStat(kSkillStatMask_Dodge) &&
              def->HasCondition(kSkillConditionMask_Dodge) &&
              def->percent_bp > 0) {
            actor.dodge_bp = static_cast<uint16_t>(std::min<int32_t>(
                10000, static_cast<int32_t>(actor.dodge_bp) +
                           def->percent_bp));
          }
          if (def->id == 37259) {
            actor.lunar_stance = true;
            actor.lunar_phase = 0;
            actor.lunar_protect = false;
          }
          if (def->id == 38014) {
            actor.necrozma_stance = true;
            actor.necrozma_form = 0;
            actor.necrozma_blessed = true;
            std::vector<BattleActor*> candidates;
            for (size_t j = 0; j < own_team.count; ++j) {
              BattleActor* ally = &own_team.members[j];
              if (ally == &actor || ally->hp == 0) continue;
              candidates.push_back(ally);
            }
            for (int pick_count = 0;
                 pick_count < 2 && !candidates.empty(); ++pick_count) {
              std::uniform_int_distribution<size_t> pick(
                  0, candidates.size() - 1);
              const size_t idx = pick(rng);
              candidates[idx]->necrozma_blessed = true;
              candidates.erase(candidates.begin() +
                               static_cast<long>(idx));
            }
          }
          if (def->id == 38015) {
            actor.necrozma_day = true;
          }
          // 神之领域: every divine pet carries one of these nine passive ids
          // (究极奈克洛兹玛/阿尔宙斯/合众酋雷姆/魔神胡帕/多巴龙兽/浴火凤凰/
          // 炼炎.德赛德/威装.索罗亚克/无极汰那) and the client description is
          // identical; install the same divine_domain flag for all of them.
          if (def->id == 38017 || def->id == 38026 || def->id == 38036 ||
              def->id == 38047 || def->id == 38057 || def->id == 38066 ||
              def->id == 38076 || def->id == 38086 || def->id == 38096) {
            actor.divine_domain = true;
          }
          if (def->id == 37141 && actor.rest_recovery_mode == 0) {
            actor.rest_recovery_mode = 1;
          } else if (def->id == 47139) {
            actor.rest_recovery_mode = 2;
          }
          if (def->HasTag(kSkillTagMask_ControlImmune)) {
            actor.control_immune = true;
            actor.moon_guard = true;
            if (def->id == 47255) {
              actor.speed += 350;
              std::vector<BattleActor*> candidates;
              for (size_t j = 0; j < own_team.count; ++j) {
                BattleActor* ally = &own_team.members[j];
                if (ally == &actor || ally->hp == 0) continue;
                candidates.push_back(ally);
              }
              for (int pick_count = 0;
                   pick_count < 2 && !candidates.empty(); ++pick_count) {
                std::uniform_int_distribution<size_t> pick(
                    0, candidates.size() - 1);
                const size_t idx = pick(rng);
                candidates[idx]->moon_guard = true;
                candidates.erase(candidates.begin() +
                                 static_cast<long>(idx));
              }
            }
          }
          if (def->HasTag(kSkillTagMask_Chakra) &&
              (def->chakra_max > 0 || def->chakra_cost_attack > 0 ||
               def->chakra_cost_damaged > 0)) {
            if (def->chakra_max > 0) {
              actor.chakra_max = std::max<uint32_t>(
                  actor.chakra_max, static_cast<uint32_t>(def->chakra_max));
              actor.chakra = actor.chakra_max;
            }
            if (def->chakra_cost_attack > 0) {
              actor.chakra_cost_attack = std::max<uint32_t>(
                  actor.chakra_cost_attack,
                  static_cast<uint32_t>(def->chakra_cost_attack));
            }
            if (def->chakra_cost_damaged > 0) {
              actor.chakra_cost_damaged = std::max<uint32_t>(
                  actor.chakra_cost_damaged,
                  static_cast<uint32_t>(def->chakra_cost_damaged));
              const int32_t mitigation =
                  def->percent2_bp > 0 ? def->percent2_bp : def->percent_bp;
              actor.chakra_mitigation_bp =
                  std::max(actor.chakra_mitigation_bp, mitigation);
            }
            if (def->chakra_cost_attack > 0 && def->multiplier_bp > 10000) {
              actor.chakra_attack_multiplier_bp = std::max(
                  actor.chakra_attack_multiplier_bp, def->multiplier_bp);
            }
            if (def->percent2_bp > 0 && def->percent_bp > 0 &&
                (def->stat_mask &
                 (kSkillStatMask_Attack | kSkillStatMask_AllStats)) != 0) {
              const int32_t pct = def->percent_bp / 100;
              if (pct > 0) {
                BattleBuff buff;
                buff.buff_id = def->id;
                buff.is_debuff = false;
                buff.is_permanent = true;
                buff.attack_percent = pct;
                if ((def->stat_mask &
                     (kSkillStatMask_Armor | kSkillStatMask_MagicResist |
                      kSkillStatMask_AllStats)) != 0) {
                  buff.defense_percent = pct;
                }
                actor.buffs.push_back(buff);
              }
            }
          }
          if (def->HasTag(kSkillTagMask_Invulnerable) &&
              def->HasTiming(kSkillTimingMask_OnEnter) && def->duration > 0) {
            BattleBuff buff;
            buff.buff_id = def->id;
            buff.is_debuff = false;
            buff.is_permanent = false;
            buff.turns_left = static_cast<uint8_t>(def->duration);
            buff.damage_taken_percent -= 100;
            actor.buffs.push_back(buff);
          }
          if (!def->HasTag(kSkillTagMask_ReflectLink) &&
              (def->primary_family == SkillFamily::kAura ||
               def->primary_family == SkillFamily::kReflect ||
               (def->primary_family == SkillFamily::kShield &&
                def->HasTiming(kSkillTimingMask_OnEnter) &&
                def->HasTag(kSkillTagMask_TeamEffect)))) {
            // Permanent team/self buffs (attack aura, HP aura, damage aura,
            // damage mitigation aura, reflect aura, etc.). Strip attack/DoT
            // families so an aura whose description also mentions a strike
            // cannot deal silent damage during battle setup.
            SkillDef startup_def = *def;
            if (def->primary_family == SkillFamily::kAura) {
              startup_def.family_mask = kSkillFamilyMask_StatBuff;
            } else if (def->primary_family == SkillFamily::kReflect) {
              startup_def.family_mask = kSkillFamilyMask_Reflect;
            } else {
              startup_def.family_mask = kSkillFamilyMask_Shield;
            }
            CastSkill(startup_def, actor, own_team, foe_team, rng, 0);
          } else if (def->HasTag(kSkillTagMask_SelfMitigation) &&
                     def->percent_bp > 0) {
            BattleBuff buff;
            buff.buff_id = def->id;
            buff.is_debuff = false;
            buff.is_permanent = true;
            buff.damage_taken_percent -= def->percent_bp / 100;
            actor.buffs.push_back(buff);
          } else if (def->HasTag(kSkillTagMask_JadeShield) &&
                     def->percent_bp > 0) {
            const int charges = def->charge_count > 0 ? def->charge_count : 7;
            const int32_t percent = std::max<int32_t>(
                0, std::min<int32_t>(100, def->percent_bp / 100));
            BattleBuff buff;
            buff.buff_id = def->id;
            buff.is_debuff = false;
            buff.is_permanent = true;
            buff.shield_percent = percent;
            buff.shield_charges = static_cast<uint8_t>(
                std::min<int>(charges, std::numeric_limits<uint8_t>::max()));
            buff.shield_max_charges = buff.shield_charges;
            buff.shield_recharge_delay = 2;
            actor.buffs.push_back(buff);
          } else if (def->primary_family == SkillFamily::kRevive) {
            // 37136/37137/47136/47137 are duel-only revive/last-stand
            // upgrades; they must not install a generic out-of-duel revive.
            if (def->id == 37136 || def->id == 37137 ||
                def->id == 47136 || def->id == 47137) {
              continue;
            }
            if (def->HasCondition(kSkillConditionMask_State)) {
              actor.special_revive_skill_id = def->id;
              if ((def->stat_mask & kSkillStatMask_Hp) != 0) {
                actor.special_revive_kind = 3;  // star core (37236/47234)
              } else if (def->multiplier_bp > 10000) {
                actor.special_revive_kind = 2;  // 38085 repair + tailed beast hit
              } else {
                actor.special_revive_kind = 1;  // 47193 two-stage body
              }
              actor.special_revive_stage = 0;
              actor.repair_left = 0;
            } else if (actor.revive_charges == 0) {
              actor.revive_charges = 1;
              const int32_t pct = def->percent_bp > 0 ? def->percent_bp / 100 : 100;
              actor.revive_hp_percent =
                  static_cast<uint16_t>(std::max<int32_t>(1, std::min<int32_t>(100, pct)));
              actor.revive_skill_id = def->id;
              if (def->id == 43022) {
                const int32_t anger_pct =
                    def->ratio_bp > 0 ? def->ratio_bp / 100 : 100;
                actor.revive_anger_percent = static_cast<uint8_t>(
                    std::max<int32_t>(0, std::min<int32_t>(100, anger_pct)));
              }
            }
          }
          if (def->id == 38013) {
            actor.special_revive_skill_id = 38013;
            actor.special_revive_kind = 4;
            actor.special_revive_stage = 0;
            actor.repair_left = 0;
          }
        }
      }
    }
    for (size_t camp = 0; camp < 2; ++camp) {
      ApplyMedalCombinations(*skills, teams[camp]);
      ApplyAwakeStartup(*skills, teams[camp]);
      ApplyTalentPassives(*skills, teams[camp]);
    }
    for (size_t camp = 0; camp < 2; ++camp) {
      ApplyTalentBattlePassives(*skills, teams[camp], teams[1 - camp],
                                TalentPassivePhase::kOnEnter, 0, &result.log);
    }
  }

  auto has_stun = [](const BattleActor& actor) {
    if (actor.control_immune) return false;
    for (const BattleBuff& buff : actor.buffs) {
      if (buff.is_stun) return true;
    }
    return false;
  };
  auto has_silence = [](const BattleActor& actor) {
    if (actor.control_immune) return false;
    for (const BattleBuff& buff : actor.buffs) {
      if (buff.is_silence) return true;
    }
    return false;
  };
  auto has_curse = [](const BattleActor& actor) {
    for (const BattleBuff& buff : actor.buffs) {
      if (buff.is_curse) return true;
    }
    return false;
  };
  auto consume_stun_turn = [](BattleActor& actor) {
    for (BattleBuff& buff : actor.buffs) {
      if (!buff.is_stun) continue;
      if (buff.turns_left > 0) --buff.turns_left;
    }
    actor.buffs.erase(
        std::remove_if(actor.buffs.begin(), actor.buffs.end(),
                       [](const BattleBuff& buff) {
                         return buff.is_stun && buff.turns_left == 0;
                       }),
        actor.buffs.end());
  };

  auto apply_round_end_statuses = [&](uint8_t round) {
    for (size_t camp = 0; camp < 2; ++camp) {
      BattleTeam& own = teams[camp];
      BattleTeam& foe = teams[1 - camp];
      for (size_t i = 0; i < own.count; ++i) {
        BattleActor& actor = own.members[i];
        if (actor.hp == 0) continue;
        // Damage-over-time ticks before buffs expire. Copy the percentage first
        // because ApplyDamage may consume a shield buff.
        struct DotTick {
          int32_t percent_per_turn = 0;
          int32_t energy_percent_per_turn = 0;
          int32_t attack_percent_per_stack = 0;
          uint64_t source_attack = 0;
          int8_t source_slot = 0;
          uint8_t stacks = 1;
          uint32_t buff_id = 0;
        };
        std::vector<DotTick> dots;
        for (const BattleBuff& buff : actor.buffs) {
          if (buff.dot_percent_per_turn > 0 ||
              buff.dot_energy_percent_per_turn > 0 ||
              buff.dot_attack_percent_per_stack > 0) {
            DotTick tick;
            tick.percent_per_turn = buff.dot_percent_per_turn;
            tick.energy_percent_per_turn =
                buff.dot_energy_percent_per_turn;
            tick.attack_percent_per_stack =
                buff.dot_attack_percent_per_stack;
            tick.source_attack = buff.source_attack;
            tick.source_slot = buff.source_slot;
            tick.stacks =
                static_cast<uint8_t>(std::max<int32_t>(1, buff.stacks));
            tick.buff_id = buff.buff_id;
            dots.push_back(tick);
          }
        }
        for (size_t d = 0; d < dots.size(); ++d) {
          if (actor.hp == 0) break;
          uint64_t raw = 0;
          if (dots[d].percent_per_turn > 0) {
            raw = std::max<uint64_t>(
                1, static_cast<uint64_t>(actor.max_hp) *
                       static_cast<uint64_t>(dots[d].percent_per_turn) *
                       static_cast<uint64_t>(dots[d].stacks) / 100);
          } else if (dots[d].energy_percent_per_turn > 0) {
            raw = std::max<uint64_t>(
                1, static_cast<uint64_t>(actor.energy_max) *
                       static_cast<uint64_t>(dots[d].energy_percent_per_turn) /
                       100);
          } else {
            raw = std::max<uint64_t>(
                1, static_cast<uint64_t>(
                       static_cast<__uint128_t>(dots[d].source_attack) *
                       static_cast<uint64_t>(
                           dots[d].attack_percent_per_stack) *
                       static_cast<uint64_t>(dots[d].stacks) / 100));
          }
          const StatsResolver::DamageResult applied =
              resolver.ApplyDamage(actor, raw);
          if (applied.hp_loss == 0) continue;
          BattleLogEntry log_entry;
          log_entry.round = round;
          log_entry.actor = static_cast<uint8_t>(1 - actor.camp);
          log_entry.damage = static_cast<uint32_t>(applied.hp_loss);
          log_entry.hp_left = actor.hp;
          log_entry.target_slot = actor.slot;
          log_entry.action_id = 51;
          log_entry.flags = static_cast<uint16_t>(applied.lethal ? 0x0030 : 0x0020);
          log_entry.lethal = applied.lethal;
          BattleActor* burn_source = nullptr;
          if (dots[d].source_slot != 0) {
            for (size_t j = 0; j < foe.count; ++j) {
              if (foe.members[j].slot == dots[d].source_slot) {
                burn_source = &foe.members[j];
                break;
              }
            }
          }
          if (burn_source != nullptr) {
            log_entry.actor = burn_source->camp;
            log_entry.actor_slot = burn_source->slot;
            burn_source->damage_dealt += applied.hp_loss;
          } else if (const BattleActor* source = foe.FirstAlive()) {
            log_entry.actor_slot = source->slot;
          } else {
            log_entry.actor_slot = static_cast<int8_t>(actor.camp == 0 ? -1 : 1);
          }
          log_entry.skill_id = static_cast<uint16_t>(dots[d].buff_id);
          result.log.push_back(log_entry);
          ApplyLinkCascade(actor, own, foe, applied.hp_loss, round,
                           result.log);
        }
        // Heal-over-time ticks after damage-over-time. Dead actors skip HoT.
        if (actor.hp > 0) {
          uint64_t hot_total = 0;
          uint32_t hot_skill = 0;
          for (const BattleBuff& buff : actor.buffs) {
            if (buff.heal_percent_per_turn <= 0) continue;
            hot_total += std::max<uint64_t>(
                1, static_cast<uint64_t>(actor.max_hp) *
                       static_cast<uint64_t>(buff.heal_percent_per_turn) / 100);
            if (hot_skill == 0) hot_skill = buff.buff_id;
          }
          if (hot_total > 0) {
            int32_t heal_mod = 0;
            for (const BattleBuff& buff : actor.buffs) {
              heal_mod += buff.heal_taken_percent *
                          std::max<int32_t>(1, buff.stacks);
            }
            if (heal_mod != 0) {
              const int64_t pct = 100 + static_cast<int64_t>(heal_mod);
              hot_total = pct <= 0
                              ? 0
                              : static_cast<uint64_t>(
                                    static_cast<__uint128_t>(hot_total) *
                                    static_cast<uint64_t>(pct) / 100);
            }
            const uint64_t room = actor.max_hp > actor.hp
                                      ? static_cast<uint64_t>(actor.max_hp - actor.hp)
                                      : 0;
            const uint64_t healed = std::min(hot_total, room);
            if (healed > 0) {
              actor.hp += static_cast<uint32_t>(healed);
              BattleLogEntry heal_log;
              heal_log.round = round;
              heal_log.actor = actor.camp;
              heal_log.hp_left = actor.hp;
              heal_log.target_slot = actor.slot;
              heal_log.actor_slot = actor.slot;
              heal_log.heal = healed;
              heal_log.skill_id = static_cast<uint16_t>(hot_skill);
              result.log.push_back(heal_log);
            }
          }
        }
        // Recharge depleted multi-charge shields after their delay; timed buffs
        // still decrement normally.
        for (BattleBuff& buff : actor.buffs) {
          if (buff.shield_recharge_delay > 0 && buff.shield_charges == 0) {
            if (buff.shield_recharge_left > 0) --buff.shield_recharge_left;
            if (buff.shield_recharge_left == 0) {
              buff.shield_charges = buff.shield_max_charges;
            }
          }
          if (buff.is_stun || buff.is_permanent) continue;
          if (buff.turns_left > 0) --buff.turns_left;
        }
        actor.buffs.erase(
            std::remove_if(actor.buffs.begin(), actor.buffs.end(),
                           [](const BattleBuff& buff) {
                             return !buff.is_stun && !buff.is_permanent &&
                                    buff.turns_left == 0 &&
                                    buff.shield_charges == 0;
                           }),
            actor.buffs.end());
      }
    }
  };

  auto basic_attack = [&](BattleActor& attacker, BattleActor& defender,
                          uint16_t skill_id, bool grant_anger, uint8_t round,
                          BattleTeam* defender_team, bool critical) {
    if (try_interrupt_medal_attack(defender_team)) return;
    const BattleStats attacker_stats = resolver.Resolve(attacker);
    const BattleStats defender_stats = resolver.Resolve(defender);
    uint64_t armor_break = attacker_stats.armor_break;
    uint64_t magic_pen = attacker_stats.magic_pen;
    AddTargetLowHpTalentPenetration(skills, attacker, defender, &armor_break,
                                    &magic_pen);
    const uint8_t damage_type = ResolveAttackDamageType(skills, skill_id);
    DodgeRedirect dodge_redirect;
    if (TryNegateIncomingDamage(defender, defender_team, attacker, rng,
                                &teams[1 - defender.camp], &dodge_redirect)) {
      if (dodge_redirect.active() && dodge_redirect.recipient != nullptr &&
          dodge_redirect.recipient->hp > 0) {
        const uint64_t roll = RollSpread(&rng, attacker_stats.attack);
        uint64_t redirected_base = DamageFromRoll(
            attacker_stats.attack, defender_stats.max_hp, roll, 0,
            armor_break, magic_pen, damage_type);
        redirected_base = StatsResolver::ScaleByPercent(
            redirected_base, attacker_stats.damage_dealt_percent);
        const uint64_t redirected_raw = std::max<uint64_t>(
            1, static_cast<uint64_t>(
                   static_cast<__uint128_t>(redirected_base) *
                   static_cast<uint64_t>(dodge_redirect.multiplier_bp) /
                   10000));
        const StatsResolver::DamageResult redirected =
            resolver.ApplyDamage(*dodge_redirect.recipient, redirected_raw,
                                 false, damage_type);
        if (redirected.hp_loss > 0 || redirected.shield_absorbed > 0) {
          BattleLogEntry redirect_log;
          redirect_log.round = round;
          redirect_log.actor = defender.camp;
          redirect_log.damage = static_cast<uint32_t>(redirected.hp_loss);
          redirect_log.hp_left = dodge_redirect.recipient->hp;
          redirect_log.target_slot = dodge_redirect.recipient->slot;
          redirect_log.action_id = 51;
          redirect_log.flags = static_cast<uint16_t>(
              redirected.lethal ? 0x0030 : 0x0020);
          redirect_log.lethal = redirected.lethal;
          redirect_log.actor_slot = defender.slot;
          redirect_log.skill_id = dodge_redirect.skill_id;
          result.log.push_back(redirect_log);
          if (defender_team != nullptr) {
            ApplyLinkCascade(*dodge_redirect.recipient, *defender_team,
                             teams[attacker.camp], redirected.hp_loss, round,
                             result.log);
          }
        }
      }
      return;
    }
    if (defender.rest_recovery_mode != 0 &&
        !(defender.rest_recovery_mode == 2 && attacker.is_divine)) {
      std::uniform_int_distribution<int> rest_dist(0, 9999);
      if (rest_dist(rng) < 5000) return;
    }
    const uint64_t roll = RollSpread(&rng, attacker_stats.attack);
    uint64_t raw_damage = DamageFromRoll(
        attacker_stats.attack, defender_stats.max_hp, roll, 0,
        armor_break, magic_pen, damage_type);
    raw_damage = StatsResolver::ScaleByPercent(
        raw_damage, attacker_stats.damage_dealt_percent);
    uint32_t mark_buff_id = 0;
    int32_t mark_damage_bp = 10000;
    if (skills != nullptr) {
      for (uint32_t id : collect_passive_ids(attacker)) {
        if (id == 0 || id > 0xFFFF) continue;
        const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
        if (def == nullptr) continue;
        if (def->primary_family == SkillFamily::kStatDebuff &&
            def->HasCondition(kSkillConditionMask_Stack) &&
            def->ratio2_bp > 10000 && def->duration > 0) {
          mark_buff_id = def->id;
          mark_damage_bp = def->ratio2_bp;
          break;
        }
      }
    }
    if (mark_buff_id != 0 && mark_damage_bp > 10000) {
      for (const BattleBuff& buff : defender.buffs) {
        if (buff.buff_id == mark_buff_id && buff.is_debuff) {
          raw_damage = std::max<uint64_t>(
              1, StatsResolver::ScaleByPercent(
                     raw_damage, mark_damage_bp / 100 - 100));
          break;
        }
      }
    }
    if (attacker.chakra_cost_attack > 0 &&
        attacker.chakra_attack_multiplier_bp > 10000) {
      raw_damage = std::max<uint64_t>(
          1, static_cast<uint64_t>(
                 static_cast<__uint128_t>(raw_damage) *
                 static_cast<uint64_t>(attacker.chakra_attack_multiplier_bp) /
                 10000));
    }
    raw_damage = ApplyTrainerCrushDamage(attacker, raw_damage, rng);
    const bool ignore_invulnerability =
        attacker.action_ignore_invulnerability && defender.is_divine;
    if (has_medal_skill_id(attacker, 43023) && raw_damage >= defender.hp) {
      defender.revive_blocked = true;
    }
    const StatsResolver::DamageResult applied =
        resolver.ApplyDamage(defender, raw_damage, ignore_invulnerability,
                             damage_type);
    if ((applied.hp_loss > 0 || applied.shield_absorbed > 0) &&
        defender.hp > 0) {
      ApplyTrainerControlCleanse(defender, rng);
    }
    const uint64_t damage = applied.hp_loss;
    attacker.damage_dealt += damage;
    if (grant_anger) {
      attacker.anger = std::min<uint32_t>(attacker.energy_max + 100,
                                          attacker.anger + 50);
    }
    BattleLogEntry log_entry;
    log_entry.round = round;
    log_entry.actor = attacker.camp;
    log_entry.damage = static_cast<uint32_t>(damage);
    log_entry.hp_left = defender.hp;
    log_entry.target_slot = defender.slot;
    log_entry.action_id = 21;
    log_entry.lethal = defender.hp == 0;
    log_entry.actor_slot = attacker.slot;
    log_entry.skill_id = skill_id;
    log_entry.critical = critical;
    result.log.push_back(log_entry);
    if (applied.revived && defender.hp > 0) {
      BattleLogEntry revive_log;
      revive_log.round = round;
      revive_log.actor = defender.camp;
      revive_log.hp_left = defender.hp;
      revive_log.target_slot = defender.slot;
      revive_log.actor_slot = defender.slot;
      revive_log.heal = applied.revived_hp;
      revive_log.skill_id = static_cast<uint16_t>(defender.revive_skill_id);
      revive_log.revived = true;
      result.log.push_back(revive_log);
    }
    if (damage > 0) {
      if (defender.necrozma_stance && defender.necrozma_form == 1 &&
          attacker.hp > 0) {
        AddSunMark(attacker, defender, 2);
      }
      if (attacker.necrozma_stance) {
        if (attacker.necrozma_form == 1) {
          AddSunMark(defender, attacker, 1);
        } else {
          ConsumeMoonMark(defender, attacker);
        }
      }
    }
    if (defender_team != nullptr) {
      ApplyOnDamagedPassives(defender, *defender_team,
                             teams[1 - defender.camp], attacker, damage,
                             false, applied.lethal, rng, round, result.log);
      ApplyLinkCascade(defender, *defender_team, teams[attacker.camp], damage,
                       round, result.log);
    }
    // Basic attacks also trigger the defender's reflect buffs.
    int32_t reflect_bp = 0;
    uint32_t reflect_skill = 0;
    for (const BattleBuff& buff : defender.buffs) {
      if (buff.reflect_percent != 0) {
        reflect_bp += buff.reflect_percent;
        if (buff.reflect_percent > 0 && reflect_skill == 0) {
          reflect_skill = buff.buff_id;
        }
      }
    }
    if (reflect_bp < 0) reflect_bp = 0;
    if (reflect_bp > 0 && attacker.hp > 0) {
      const uint64_t reflected_raw = std::max<uint64_t>(
          1, raw_damage * static_cast<uint64_t>(reflect_bp) / 10000);
      const StatsResolver::DamageResult reflected =
          resolver.ApplyDamage(attacker, reflected_raw);
      if (reflected.hp_loss > 0 || reflected.shield_absorbed > 0) {
        defender.damage_dealt += reflected.hp_loss;
        BattleLogEntry reflect_log;
        reflect_log.round = round;
        reflect_log.actor = defender.camp;
        reflect_log.damage = static_cast<uint32_t>(reflected.hp_loss);
        reflect_log.hp_left = attacker.hp;
        reflect_log.target_slot = attacker.slot;
        reflect_log.action_id = 51;
        reflect_log.flags = static_cast<uint16_t>(
            reflected.lethal ? 0x0030 : 0x0020);
        reflect_log.lethal = reflected.lethal;
        reflect_log.actor_slot = defender.slot;
        reflect_log.skill_id = static_cast<uint16_t>(reflect_skill);
        result.log.push_back(reflect_log);
        ApplyLinkCascade(attacker, teams[attacker.camp],
                         defender_team != nullptr
                             ? *defender_team
                             : teams[defender.camp],
                         reflected.hp_loss, round, result.log);
      }
    }
  };

  auto run_attacked_counters = [&](BattleActor& attacker, BattleTeam& own,
                                   BattleTeam& foe, uint8_t round,
                                   size_t log_begin, size_t log_end) {
    if (skills == nullptr) return;
    std::vector<int8_t> countered;
    for (size_t idx = log_begin; idx < log_end; ++idx) {
      const BattleLogEntry& entry = result.log[idx];
      if (entry.damage == 0 || entry.actor != attacker.camp) continue;
      BattleActor* defender = nullptr;
      for (size_t i = 0; i < foe.count; ++i) {
        if (foe.members[i].hp > 0 &&
            foe.members[i].slot == entry.target_slot) {
          defender = &foe.members[i];
          break;
        }
      }
      if (defender == nullptr) continue;
      bool already = false;
      for (int8_t slot : countered) {
        if (slot == defender->slot) already = true;
      }
      if (already) continue;
      for (uint32_t id : collect_passive_ids(*defender)) {
        if (id == 0 || id > 0xFFFF) continue;
        const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
        if (def == nullptr || def->primary_family != SkillFamily::kPassive) {
          continue;
        }
        if (!def->HasTiming(kSkillTimingMask_OnAttacked) || def->times <= 0) {
          continue;
        }
        if (def->HasFamily(SkillFamily::kDamageSingle) ||
            def->HasFamily(SkillFamily::kDamageAoe) ||
            def->HasFamily(SkillFamily::kMultiHit) ||
            def->HasFamily(SkillFamily::kControl)) {
          continue;
        }
        countered.push_back(defender->slot);
        const int hits = std::max(1, std::min(15, static_cast<int>(def->times)));
        for (int h = 0; h < hits; ++h) {
          if (attacker.hp == 0 || defender->hp == 0) break;
          basic_attack(*defender, attacker, def->id, false, round, &own, false);
        }
        break;
      }
    }
  };

  auto cast_trigger_skill = [&](const SkillDef& def, BattleActor& actor,
                                BattleTeam& own, BattleTeam& foe, uint8_t round) {
    SkillCastResult cast = CastSkill(def, actor, own, foe, rng, round);
    if (cast.cast) {
      actor.damage_dealt += cast.total_damage;
      result.log.insert(result.log.end(), cast.log.begin(), cast.log.end());
    }
    return cast.cast;
  };

  auto run_pre_ultimate_passives = [&](BattleActor& actor, BattleTeam& own,
                                      BattleTeam& foe, uint8_t round) {
    if (skills == nullptr) return;
    for (uint32_t id : collect_passive_ids(actor)) {
      if (id == 0 || id > 0xFFFF) continue;
      const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
      if (def == nullptr) continue;
      if (!def->HasTiming(kSkillTimingMask_BeforeUltimate)) continue;
      if (def->primary_family == SkillFamily::kStatDebuff) {
        // Only keep the stat-debuff primitive; trigger passives often also list
        // buff_debuff/stat_buff families that would otherwise double as DoTs.
        SkillDef filtered = *def;
        filtered.family_mask = kSkillFamilyMask_StatDebuff;
        cast_trigger_skill(filtered, actor, own, foe, round);
      } else if (def->primary_family == SkillFamily::kControl ||
                 def->primary_family == SkillFamily::kDispel) {
        cast_trigger_skill(*def, actor, own, foe, round);
      } else {
        continue;
      }
      if (actor.hp == 0 || foe.AllDead()) break;
    }
  };

  auto run_post_action_passives = [&](BattleActor& actor, BattleTeam& own,
                                      BattleTeam& foe, uint8_t round,
                                      bool was_ultimate, size_t log_begin,
                                      size_t log_end) {
    if (skills == nullptr) return;
    for (uint32_t id : collect_passive_ids(actor)) {
      if (id == 0 || id > 0xFFFF) continue;
      const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
      if (def == nullptr) continue;
      if (has_medal_skill_id(actor, static_cast<uint16_t>(def->id)) &&
          (def->id == 43010 || def->id == 43014 || def->id == 43015 ||
           def->id == 43018 || def->id == 43019 || def->id == 43028)) {
        // These medal skills are handled by run_medal_ultimate_followups with
        // their exact single-ally / 3-or-5-hit semantics.
        continue;
      }
      if (def->id == 43023 && has_medal_skill_id(actor, 43023)) {
        // 43023: after defeating a target, the wearer deals 50% less damage
        // for the rest of the battle (applied once).
        bool killed = false;
        for (size_t idx = log_begin;
             idx < log_end && idx < result.log.size(); ++idx) {
          const BattleLogEntry& entry = result.log[idx];
          if (entry.actor == actor.camp && entry.lethal) {
            killed = true;
            break;
          }
        }
        if (killed) {
          bool has_penalty = false;
          for (const BattleBuff& buff : actor.buffs) {
            if (buff.buff_id == 43023) has_penalty = true;
          }
          if (!has_penalty) {
            BattleBuff penalty;
            penalty.buff_id = 43023;
            penalty.is_debuff = false;
            penalty.is_permanent = true;
            penalty.damage_dealt_percent = -50;
            actor.buffs.push_back(penalty);
          }
        }
        continue;
      }
      if (was_ultimate && has_medal_skill_id(actor, static_cast<uint16_t>(def->id)) &&
          def->primary_family == SkillFamily::kStatDebuff &&
          def->HasTiming(kSkillTimingMask_AfterUltimate |
                         kSkillTimingMask_Ultimate) &&
          def->percent_bp > 0 && def->duration > 0 &&
          (def->id == 43003 || def->id == 43007 || def->id == 43011)) {
        BattleActor* target = nullptr;
        for (size_t idx = log_end; idx > log_begin; --idx) {
          const BattleLogEntry& entry = result.log[idx - 1];
          if (entry.actor != actor.camp || entry.damage == 0) continue;
          for (size_t i = 0; i < foe.count; ++i) {
            if (foe.members[i].hp > 0 &&
                foe.members[i].slot == entry.target_slot) {
              target = &foe.members[i];
              break;
            }
          }
          if (target != nullptr) break;
        }
        if (target == nullptr) target = foe.FirstAlive();
        if (target != nullptr &&
            !DivineDomainBlocksSkillEffect(*target, actor)) {
          BattleBuff* existing = nullptr;
          for (BattleBuff& buff : target->buffs) {
            if (buff.buff_id == def->id && buff.is_debuff) {
              existing = &buff;
              break;
            }
          }
          if (existing == nullptr) {
            BattleBuff debuff;
            debuff.buff_id = def->id;
            debuff.is_debuff = true;
            debuff.is_permanent = false;
            debuff.turns_left = static_cast<uint8_t>(
                std::max<int>(1, std::min<int>(99, def->duration)));
            debuff.damage_taken_percent += def->percent_bp / 100;
            debuff.stacks = 1;
            debuff.max_stacks = 1;
            target->buffs.push_back(debuff);
          } else {
            existing->turns_left = std::max<uint8_t>(
                existing->turns_left,
                static_cast<uint8_t>(std::max<int>(1, def->duration)));
            existing->damage_taken_percent = def->percent_bp / 100;
          }
        }
        continue;
      }
      const bool chase_timing =
          was_ultimate
              ? def->HasTiming(kSkillTimingMask_AfterUltimate | kSkillTimingMask_Ultimate)
              : def->HasTiming(kSkillTimingMask_NormalAttack);
      if (def->HasTiming(kSkillTimingMask_AfterAttack) &&
          def->HasFamily(SkillFamily::kDispel) && def->ratio_bp > 0 &&
          def->duration > 0 && def->chance_bp > 0) {
        // 37173 鬼影缠身: after an attack, chance (100% with 37174) to apply a
        // 2-round ghost mark (max 2 on field). 37175/47174 raise the damage
        // amplification from 30% to 50%/75%; ghost owners are immune.
        int32_t bonus_pct = std::max<int32_t>(1, def->ratio_bp / 100);
        bool guaranteed = false;
        for (uint32_t pid : collect_passive_ids(actor)) {
          if (pid == kGhostChanceUpgrade) guaranteed = true;
          if (pid == kGhostPowerUpgrade) bonus_pct = 50;
          if (pid == kGhostMarkUpgradeII) bonus_pct = 75;
        }
        const int32_t chance = guaranteed ? 10000 : trigger_chance_bp(*def);
        if (!roll_chance(chance)) continue;
        std::vector<BattleActor*> candidates;
        for (size_t idx = log_begin;
             idx < log_end && idx < result.log.size(); ++idx) {
          const BattleLogEntry& entry = result.log[idx];
          if (entry.actor != actor.camp || entry.target_slot == 0) continue;
          BattleActor* target = nullptr;
          for (size_t i = 0; i < foe.count; ++i) {
            if (foe.members[i].hp > 0 &&
                foe.members[i].slot == entry.target_slot) {
              target = &foe.members[i];
              break;
            }
          }
          if (target == nullptr || is_ghost_owner(*target) ||
              target->control_immune ||
              DivineDomainBlocksSkillEffect(*target, actor)) {
            continue;
          }
          bool already = false;
          for (const BattleActor* candidate : candidates) {
            if (candidate == target) already = true;
          }
          if (!already) candidates.push_back(target);
        }
        if (candidates.empty()) continue;
        BattleActor* target = candidates.front();
        if (candidates.size() > 1) {
          std::uniform_int_distribution<size_t> pick(0, candidates.size() - 1);
          target = candidates[pick(rng)];
        }
        BattleBuff* existing = nullptr;
        for (BattleBuff& buff : target->buffs) {
          if (buff.buff_id == kGhostMarkSkill && buff.is_debuff) {
            existing = &buff;
            break;
          }
        }
        const uint8_t turns = static_cast<uint8_t>(
            std::max<int>(1, std::min<int>(99, def->duration)));
        if (existing != nullptr) {
          existing->turns_left =
              std::max<uint8_t>(existing->turns_left, turns);
          existing->damage_taken_percent = bonus_pct;
          existing->source_uid = actor.uid;
          existing->source_slot = actor.slot;
        } else if (count_ghost_marks() < 2) {
          BattleBuff mark;
          mark.buff_id = kGhostMarkSkill;
          mark.is_debuff = true;
          mark.is_permanent = false;
          mark.turns_left = turns;
          mark.damage_taken_percent = bonus_pct;
          mark.source_uid = actor.uid;
          mark.source_slot = actor.slot;
          mark.stacks = 1;
          mark.max_stacks = 1;
          target->buffs.push_back(mark);
        }
      } else if (def->primary_family == SkillFamily::kComboChase && chase_timing) {
        if (!roll_chance(trigger_chance_bp(*def))) continue;
        const int hits = std::max(
            1, std::min(15, static_cast<int>(def->times > 0 ? def->times : 1)));
        for (int h = 0; h < hits; ++h) {
          BattleActor* target = foe.FirstAlive();
          if (target == nullptr || actor.hp == 0) break;
          basic_attack(actor, *target, def->id, false, round, &foe, false);
        }
        if (foe.AllDead() || actor.hp == 0) break;
      } else if (was_ultimate && (def->id == 17348 || def->id == 27348)) {
        // 凛冬: every ultimate adds one self damage stack (max 3), +30% for
        // 17348 and +50% for 27348 per stack.
        BattleBuff* winter = nullptr;
        for (BattleBuff& buff : actor.buffs) {
          if (buff.buff_id == def->id && !buff.is_debuff) {
            winter = &buff;
            break;
          }
        }
        if (winter == nullptr) {
          BattleBuff created;
          created.buff_id = def->id;
          created.is_debuff = false;
          created.is_permanent = true;
          created.stacks = 0;
          actor.buffs.push_back(created);
          winter = &actor.buffs.back();
        }
        if (winter->stacks < 3) ++winter->stacks;
        winter->max_stacks = 3;
        winter->damage_dealt_percent = def->percent_bp / 100;
      } else if (was_ultimate &&
                 def->primary_family == SkillFamily::kEnergy &&
                 def->HasTiming(kSkillTimingMask_AfterUltimate |
                                kSkillTimingMask_Ultimate) &&
                 def->energy_value != 0) {
        if (!roll_chance(trigger_chance_bp(*def))) continue;
        if (def->energy_value > 0) {
          actor.anger = std::min<uint32_t>(
              actor.energy_max + 100,
              actor.anger + static_cast<uint32_t>(def->energy_value));
        } else {
          std::vector<BattleActor*> alive;
          for (size_t i = 0; i < foe.count; ++i) {
            if (foe.members[i].hp > 0) alive.push_back(&foe.members[i]);
          }
          if (!alive.empty()) {
            std::uniform_int_distribution<size_t> pick(0, alive.size() - 1);
            BattleActor& victim = *alive[pick(rng)];
            const uint32_t cost = static_cast<uint32_t>(-def->energy_value);
            victim.anger = victim.anger > cost ? victim.anger - cost : 0;
          }
        }
      } else if (was_ultimate && def->id >= 2001 && def->id <= 2008 &&
                 def->primary_family == SkillFamily::kEnergy &&
                 def->HasTiming(kSkillTimingMask_AfterUltimate |
                                kSkillTimingMask_Ultimate) &&
                 def->ratio_bp > 0 && def->energy_value == 0 &&
                 def->times == 0) {
        // 2002 爆炸: 2% chance to deal an extra burst equal to 50% of the
        // ultimate damage dealt to its target.
        if (!roll_chance(trigger_chance_bp(*def))) continue;
        int8_t target_slot = 0;
        for (size_t idx = log_end; idx > log_begin; --idx) {
          const BattleLogEntry& entry = result.log[idx - 1];
          if (entry.actor == actor.camp && entry.damage > 0) {
            target_slot = entry.target_slot;
            break;
          }
        }
        BattleActor* target = nullptr;
        for (size_t i = 0; i < foe.count; ++i) {
          if (foe.members[i].hp > 0 && foe.members[i].slot == target_slot) {
            target = &foe.members[i];
            break;
          }
        }
        if (target == nullptr) target = foe.FirstAlive();
        if (target == nullptr) continue;
        uint64_t base_damage = 0;
        for (size_t idx = log_begin;
             idx < log_end && idx < result.log.size(); ++idx) {
          const BattleLogEntry& entry = result.log[idx];
          if (entry.actor == actor.camp && entry.damage > 0 &&
              entry.target_slot == target->slot) {
            base_damage += entry.damage;
          }
        }
        if (base_damage == 0) continue;
        const uint64_t raw = std::max<uint64_t>(
            1, static_cast<uint64_t>(
                   static_cast<__uint128_t>(base_damage) *
                   static_cast<uint64_t>(def->ratio_bp) / 10000));
        const StatsResolver::DamageResult applied =
            resolver.ApplyDamage(*target, raw);
        if (applied.hp_loss > 0 || applied.shield_absorbed > 0) {
          BattleLogEntry burst;
          burst.round = round;
          burst.actor = actor.camp;
          burst.damage = static_cast<uint32_t>(applied.hp_loss);
          burst.hp_left = target->hp;
          burst.target_slot = target->slot;
          burst.action_id = 51;
          burst.flags = static_cast<uint16_t>(
              applied.lethal ? 0x0030 : 0x0020);
          burst.lethal = applied.lethal;
          burst.actor_slot = actor.slot;
          burst.skill_id = def->id;
          result.log.push_back(burst);
          actor.damage_dealt += applied.hp_loss;
          ApplyLinkCascade(*target, foe, own, applied.hp_loss, round,
                           result.log);
        }
      } else if (was_ultimate && def->id >= 2001 && def->id <= 2008 &&
                 def->primary_family == SkillFamily::kEnergy &&
                 def->HasTiming(kSkillTimingMask_AfterUltimate |
                                kSkillTimingMask_Ultimate) &&
                 def->times > 0 && def->energy_value == 0 &&
                 def->ratio_bp == 0) {
        // 2005 连击: 2% chance to enter rapid mode and make one extra normal
        // attack after the ultimate.
        if (!roll_chance(trigger_chance_bp(*def))) continue;
        const int hits = std::max(
            1, std::min(15, static_cast<int>(def->times)));
        for (int h = 0; h < hits && actor.hp > 0 && !foe.AllDead(); ++h) {
          BattleActor* target = foe.FirstAlive();
          if (target == nullptr) break;
          basic_attack(actor, *target, def->id, false, round, &foe, false);
        }
        if (foe.AllDead() || actor.hp == 0) break;
      } else if (was_ultimate && def->id >= 2001 && def->id <= 2008 &&
                 def->HasTag(kSkillTagMask_Dot) &&
                 def->HasCondition(kSkillConditionMask_Crit) &&
                 def->percent_bp > 0 && def->duration > 0 &&
                 def->percent2_bp == 0) {
        // 2006 流血: a critical ultimate applies a two-round bleed equal to
        // 10% of the damage dealt to each target.
        bool action_critical = false;
        for (size_t idx = log_begin;
             idx < log_end && idx < result.log.size(); ++idx) {
          const BattleLogEntry& entry = result.log[idx];
          if (entry.actor == actor.camp && entry.critical &&
              entry.damage > 0) {
            action_critical = true;
            break;
          }
        }
        if (!action_critical) continue;
        std::map<int8_t, uint64_t> damage_by_slot;
        for (size_t idx = log_begin;
             idx < log_end && idx < result.log.size(); ++idx) {
          const BattleLogEntry& entry = result.log[idx];
          if (entry.actor != actor.camp || entry.damage == 0) continue;
          damage_by_slot[entry.target_slot] += entry.damage;
        }
        const uint8_t turns = static_cast<uint8_t>(
            std::max<int>(1, std::min<int>(99, def->duration)));
        for (const auto& [slot, damage] : damage_by_slot) {
          if (damage == 0) continue;
          BattleActor* target = nullptr;
          for (size_t i = 0; i < foe.count; ++i) {
            if (foe.members[i].hp > 0 && foe.members[i].slot == slot) {
              target = &foe.members[i];
              break;
            }
          }
          if (target == nullptr) continue;
          BattleBuff* existing = nullptr;
          for (BattleBuff& buff : target->buffs) {
            if (buff.buff_id == def->id && buff.is_debuff) {
              existing = &buff;
              break;
            }
          }
          if (existing == nullptr) {
            BattleBuff bleed;
            bleed.buff_id = def->id;
            bleed.is_debuff = true;
            bleed.is_permanent = false;
            bleed.turns_left = turns;
            bleed.dot_attack_percent_per_stack = def->percent_bp / 100;
            bleed.source_attack = damage;
            bleed.source_slot = actor.slot;
            bleed.source_uid = actor.uid;
            bleed.stacks = 1;
            bleed.max_stacks = 1;
            target->buffs.push_back(bleed);
          } else {
            existing->turns_left = std::max(existing->turns_left, turns);
            existing->dot_attack_percent_per_stack = def->percent_bp / 100;
            existing->source_attack = damage;
            existing->source_slot = actor.slot;
            existing->source_uid = actor.uid;
          }
        }
      } else if (was_ultimate &&
                 def->primary_family == SkillFamily::kHeal &&
                 def->HasTiming(kSkillTimingMask_AfterUltimate |
                                kSkillTimingMask_Ultimate) &&
                 def->percent2_bp > 0) {
        if (!roll_chance(trigger_chance_bp(*def))) continue;
        const int32_t pct = def->percent2_bp / 100;
        const bool team_heal =
            def->HasTag(kSkillTagMask_TargetAll) ||
            def->HasTag(kSkillTagMask_TeamEffect) ||
            def->target_shape == SkillTargetShape::kAoe;
        std::vector<BattleActor*> heal_targets;
        if (team_heal) {
          for (size_t i = 0; i < own.count; ++i) {
            if (own.members[i].hp > 0) heal_targets.push_back(&own.members[i]);
          }
        } else if (actor.hp > 0) {
          heal_targets.push_back(&actor);
        }
        for (BattleActor* target : heal_targets) {
          uint64_t want = std::max<uint64_t>(
              1, static_cast<uint64_t>(target->max_hp) *
                     static_cast<uint64_t>(pct) / 100);
          int32_t heal_mod = 0;
          for (const BattleBuff& buff : target->buffs) {
            heal_mod += buff.heal_taken_percent * std::max<int32_t>(1, buff.stacks);
          }
          if (heal_mod != 0) {
            const int64_t modifier = 100 + static_cast<int64_t>(heal_mod);
            want = modifier <= 0
                       ? 0
                       : static_cast<uint64_t>(
                             static_cast<__uint128_t>(want) *
                             static_cast<uint64_t>(modifier) / 100);
          }
          const uint64_t room = target->max_hp > target->hp
                                    ? static_cast<uint64_t>(target->max_hp - target->hp)
                                    : 0;
          const uint64_t healed = std::min(want, room);
          if (healed > 0) {
            target->hp += static_cast<uint32_t>(healed);
            BattleLogEntry heal_log;
            heal_log.round = round;
            heal_log.actor = actor.camp;
            heal_log.hp_left = target->hp;
            heal_log.target_slot = target->slot;
            heal_log.actor_slot = actor.slot;
            heal_log.heal = healed;
            heal_log.skill_id = def->id;
            result.log.push_back(heal_log);
          }
        }
      } else if (was_ultimate &&
                 def->HasTiming(kSkillTimingMask_AfterUltimate |
                                kSkillTimingMask_Ultimate) &&
                 def->HasTag(kSkillTagMask_Invulnerable)) {
        const int duration = def->duration > 0 ? def->duration : 1;
        BattleBuff buff;
        buff.buff_id = def->id;
        buff.is_debuff = false;
        buff.is_permanent = false;
        buff.turns_left = static_cast<uint8_t>(
            std::max<int>(1, std::min<int>(99, duration + 1)));
        buff.damage_taken_percent -= 100;
        actor.buffs.push_back(buff);
      } else if (was_ultimate && def->HasTag(kSkillTagMask_Dot) &&
                 def->HasTiming(kSkillTimingMask_AfterUltimate |
                                kSkillTimingMask_Ultimate) &&
                 def->percent2_bp > 0 && def->duration > 0) {
        // 43027: chance-based post-ultimate DoT on the ultimate's victim.
        if (!roll_chance(trigger_chance_bp(*def))) continue;
        BattleActor* target = nullptr;
        for (size_t idx = log_end; idx > log_begin; --idx) {
          const BattleLogEntry& entry = result.log[idx - 1];
          if (entry.actor != actor.camp || entry.damage == 0) continue;
          for (size_t i = 0; i < foe.count; ++i) {
            if (foe.members[i].hp > 0 &&
                foe.members[i].slot == entry.target_slot) {
              target = &foe.members[i];
              break;
            }
          }
          if (target != nullptr) break;
        }
        if (target == nullptr) target = foe.FirstAlive();
        if (target != nullptr) {
          BattleBuff* existing = nullptr;
          for (BattleBuff& active : target->buffs) {
            if (active.buff_id == def->id && active.is_debuff) {
              existing = &active;
              break;
            }
          }
          if (existing == nullptr) {
            BattleBuff dot;
            dot.buff_id = def->id;
            dot.is_debuff = true;
            dot.is_permanent = false;
            dot.turns_left = static_cast<uint8_t>(
                std::max<int>(1, std::min<int>(99, def->duration)));
            dot.dot_percent_per_turn = def->percent2_bp / 100;
            dot.stacks = 1;
            dot.max_stacks = 1;
            target->buffs.push_back(dot);
          } else {
            existing->turns_left = std::max<uint8_t>(
                existing->turns_left,
                static_cast<uint8_t>(
                    std::max<int>(1, std::min<int>(99, def->duration))));
            existing->dot_percent_per_turn = def->percent2_bp / 100;
          }
        }
      } else if (def->primary_family == SkillFamily::kStatDebuff &&
                 def->HasCondition(kSkillConditionMask_Stack) &&
                 def->ratio2_bp > 10000 && def->percent2_bp > 0 &&
                 def->duration > 0 &&
                 def->HasTiming(kSkillTimingMask_AfterAction |
                                kSkillTimingMask_OnAttack |
                                kSkillTimingMask_NormalAttack |
                                kSkillTimingMask_Ultimate)) {
        // 38064: each hit marks a target with a stacking speed-down + pre-action
        // burn mark (max 5 stacks); marked targets also take 380% damage.
        std::vector<int8_t> hit_slots;
        for (size_t idx = log_begin; idx < log_end && idx < result.log.size();
             ++idx) {
          const BattleLogEntry& entry = result.log[idx];
          if (entry.actor != actor.camp || entry.damage == 0) continue;
          bool already = false;
          for (int8_t slot : hit_slots) {
            if (slot == entry.target_slot) already = true;
          }
          if (!already) hit_slots.push_back(entry.target_slot);
        }
        const uint64_t source_attack = resolver.Resolve(actor).attack;
        const int32_t speed_per_stack = -(def->ratio_bp / 100);
        const int32_t attack_pct_per_stack = def->percent2_bp / 100;
        for (int8_t slot : hit_slots) {
          for (size_t i = 0; i < foe.count; ++i) {
            BattleActor& target = foe.members[i];
            if (target.hp == 0 || target.slot != slot) continue;
            if (DivineDomainBlocksSkillEffect(target, actor)) continue;
            FindOrAddMarkBuff(target, def->id, speed_per_stack,
                              attack_pct_per_stack, def->duration, 5,
                              actor.slot, source_attack);
          }
        }
      } else if ((def->HasFamily(SkillFamily::kStatBuff) ||
                  def->primary_family == SkillFamily::kStatBuff) &&
                 !def->HasFamily(SkillFamily::kDamageSingle) &&
                 !def->HasFamily(SkillFamily::kDamageAoe) &&
                 !def->HasFamily(SkillFamily::kMultiHit) &&
                 !def->HasFamily(SkillFamily::kHeal) &&
                 !def->HasFamily(SkillFamily::kControl) &&
                 !def->HasFamily(SkillFamily::kComboChase) &&
                 (was_ultimate
                      ? def->HasTiming(kSkillTimingMask_AfterUltimate |
                                       kSkillTimingMask_Ultimate)
                      : (def->HasTiming(kSkillTimingMask_NormalAttack) &&
                         (def->stat_mask & kSkillStatMask_DamageValue) != 0)) &&
                 def->percent_bp > 0) {
        if (def->HasCondition(kSkillConditionMask_State) &&
            def->HasTag(kSkillTagMask_StatusEffect) &&
            def->HasTag(kSkillTagMask_DamageMitigation) &&
            def->chance_bp > 0 &&
            !roll_chance(trigger_chance_bp(*def))) {
          continue;
        }
        BattleBuff buff;
        buff.buff_id = def->id;
        buff.is_debuff = false;
        // Applied after the action, so keep one extra round-end tick to make
        // a 1-round buff cover the following round.
        buff.turns_left = static_cast<uint8_t>(
            std::max<int16_t>(1, def->duration) + 1);
        buff.is_permanent = false;
        const int32_t percent = def->percent_bp / 100;
        const int32_t percent2 = def->percent2_bp / 100;
        bool applied = false;
        if ((def->stat_mask & kSkillStatMask_DamageValue) != 0) {
          buff.damage_dealt_percent += percent;
          applied = true;
        }
        if ((def->stat_mask & kSkillStatMask_Attack) != 0 ||
            (def->stat_mask & kSkillStatMask_AllStats) != 0) {
          buff.attack_percent += percent;
          applied = true;
        }
        if ((def->stat_mask & kSkillStatMask_Speed) != 0 ||
            (def->stat_mask & kSkillStatMask_AllStats) != 0) {
          buff.speed_percent += percent;
          applied = true;
        }
        if (def->HasTag(kSkillTagMask_DamageMitigation)) {
          const int32_t mitigation = percent2 > 0 ? percent2 : percent;
          if (mitigation > 0) {
            buff.damage_taken_percent -= mitigation;
            applied = true;
          }
        }
        if (applied) {
          std::vector<BattleActor*> targets;
          const bool all_allies =
              def->HasTag(kSkillTagMask_TargetAll) ||
              def->HasTag(kSkillTagMask_TeamEffect) ||
              def->target_shape == SkillTargetShape::kAoe;
          if (all_allies) {
            for (size_t i = 0; i < own.count; ++i) {
              if (own.members[i].hp > 0) targets.push_back(&own.members[i]);
            }
          } else if (def->HasTag(kSkillTagMask_TargetAlly)) {
            for (size_t i = 0; i < own.count; ++i) {
              if (own.members[i].hp > 0) {
                targets.push_back(&own.members[i]);
                break;
              }
            }
          } else if (actor.hp > 0) {
            targets.push_back(&actor);
          }
          for (BattleActor* target : targets) {
            BattleBuff* existing = nullptr;
            for (BattleBuff& active : target->buffs) {
              if (active.buff_id == def->id) {
                existing = &active;
                break;
              }
            }
            if (existing == nullptr) {
              target->buffs.push_back(buff);
            } else if (def->HasCondition(kSkillConditionMask_Stack)) {
              if (existing->stacks < 4) ++existing->stacks;
              existing->turns_left =
                  std::max<uint8_t>(existing->turns_left, buff.turns_left);
            } else {
              existing->turns_left =
                  std::max<uint8_t>(existing->turns_left, buff.turns_left);
            }
          }
        }
      } else if (was_ultimate &&
                 def->primary_family == SkillFamily::kControl &&
                 def->HasTiming(kSkillTimingMask_AfterUltimate |
                                kSkillTimingMask_Ultimate)) {
        SkillDef filtered = *def;
        filtered.family_mask = kSkillFamilyMask_Control;
        cast_trigger_skill(filtered, actor, own, foe, round);
        if (foe.AllDead() || actor.hp == 0) break;
      }
    }
  };

  struct SunConfig {
    bool active = false;
    int suns = 1;
    int hits = 1;
    int32_t multiplier_bp = 30000;
    uint16_t skill_id = 0;
  };
  auto sun_config_for = [&](const BattleActor& actor) {
    SunConfig cfg;
    if (skills == nullptr) return cfg;
    bool has_plus_one = false;
    bool has_plus_two = false;
    bool super_summon = false;
    for (uint32_t id : collect_passive_ids(actor)) {
      if (id == 0 || id > 0xFFFF) continue;
      const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
      if (id == 37237) {
        cfg.active = true;
        if (cfg.skill_id == 0) cfg.skill_id = 37237;
        if (def != nullptr && def->multiplier_bp > 0) {
          cfg.multiplier_bp = def->multiplier_bp;
        }
      } else if (id == 47235) {
        cfg.active = true;
        cfg.skill_id = 47235;
        cfg.suns = 2;
        super_summon = true;
        if (def != nullptr) {
          if (def->multiplier_bp > 0) cfg.multiplier_bp = def->multiplier_bp;
          cfg.hits = std::max(1, static_cast<int>(def->times));
        }
      } else if (id == 37238) {
        if (def != nullptr && def->multiplier_bp > cfg.multiplier_bp) {
          cfg.multiplier_bp = def->multiplier_bp;
        }
      } else if (id == 37240) {
        has_plus_one = true;
      } else if (id == 37241) {
        has_plus_two = true;
      }
    }
    if (!cfg.active) return cfg;
    if (!super_summon) {
      cfg.hits = 1 + (has_plus_two ? 2 : (has_plus_one ? 1 : 0));
    } else if (has_plus_two || has_plus_one) {
      cfg.hits += has_plus_two ? 2 : 1;
    }
    return cfg;
  };
  auto build_cast_modifiers = [&](const BattleActor& actor, bool is_ultimate) {
    SkillCastModifiers modifiers;
    modifiers.is_ultimate = is_ultimate;
    if (skills == nullptr) return modifiers;
    for (uint32_t id : collect_passive_ids(actor)) {
      if (id == 0 || id > 0xFFFF) continue;
      const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
      if (def == nullptr) continue;
      if (def->primary_family == SkillFamily::kPassive &&
          (def->stat_mask & kSkillStatMask_DamageCoefficient) != 0 &&
          def->ratio_bp > 0) {
        const uint32_t timing = is_ultimate
                                    ? kSkillTimingMask_Ultimate
                                    : kSkillTimingMask_NormalAttack;
        if (def->HasTiming(timing)) {
          modifiers.damage_bp = std::max(modifiers.damage_bp, def->ratio_bp);
        }
      }
      if (is_ultimate && def->HasCondition(kSkillConditionMask_LowHpTarget) &&
          def->HasTiming(kSkillTimingMask_Ultimate) && def->percent_bp > 0 &&
          def->multiplier_bp > 0) {
        modifiers.low_hp_threshold_bp = def->percent_bp;
        modifiers.low_hp_damage_bp = def->multiplier_bp;
      }
      if (def->primary_family == SkillFamily::kStatDebuff &&
          def->HasCondition(kSkillConditionMask_Stack) &&
          def->ratio2_bp > 10000 && def->duration > 0) {
        modifiers.marked_target_buff_id = def->id;
        modifiers.marked_target_damage_bp = def->ratio2_bp;
      }
    }
    for (uint16_t awake_id : actor.awake_skill_ids) {
      if (awake_id == 0) continue;
      const SkillDef* def = skills->FindAwake(awake_id);
      if (def == nullptr) continue;
      if (def->primary_family != SkillFamily::kPassive ||
          (def->stat_mask & kSkillStatMask_DamageCoefficient) == 0 ||
          def->ratio_bp <= 0) {
        continue;
      }
      const bool applies_ultimate =
          is_ultimate && def->HasTiming(kSkillTimingMask_Ultimate);
      const bool applies_normal =
          !is_ultimate &&
          (def->HasTiming(kSkillTimingMask_NormalAttack) ||
           !def->HasTiming(kSkillTimingMask_Ultimate));
      if (!applies_ultimate && !applies_normal) continue;
      const int32_t add =
          applies_ultimate && def->ratio2_bp > 0 ? def->ratio2_bp : def->ratio_bp;
      if (add > 0) modifiers.damage_bp += add;
    }
    if (actor.chakra_cost_attack > 0 &&
        actor.chakra_attack_multiplier_bp > 10000) {
      modifiers.damage_bp =
          std::max(modifiers.damage_bp, actor.chakra_attack_multiplier_bp);
    }
    modifiers.ignore_invulnerability_vs_divine =
        actor.action_ignore_invulnerability;
    return modifiers;
  };

  std::vector<std::vector<bool>> death_handled;
  death_handled.resize(2);
  for (size_t camp = 0; camp < 2; ++camp) {
    death_handled[camp].assign(teams[camp].count, false);
  }
  auto has_other_living_ally = [&](size_t camp, const BattleActor& actor) {
    for (size_t j = 0; j < teams[camp].count; ++j) {
      if (&teams[camp].members[j] == &actor) continue;
      if (teams[camp].members[j].hp > 0) return true;
    }
    return false;
  };
  auto disable_special_revive = [](BattleActor& actor) {
    actor.special_revive_skill_id = 0;
    actor.special_revive_kind = 0;
    actor.special_revive_stage = 0;
    actor.repair_left = 0;
  };
  auto tailed_beast_volley = [&](BattleActor& dead, size_t camp,
                                 uint8_t round, const SkillDef& def) {
    BattleTeam& foe = teams[1 - camp];
    std::vector<BattleActor*> targets;
    for (size_t i = 0; i < foe.count; ++i) {
      if (foe.members[i].hp > 0) targets.push_back(&foe.members[i]);
    }
    const uint64_t attack = resolver.Resolve(dead).attack;
    const uint64_t raw = std::max<uint64_t>(
        1, static_cast<uint64_t>(
               static_cast<__uint128_t>(attack) *
               static_cast<uint64_t>(def.multiplier_bp) / 10000));
    int hits = 0;
    while (!targets.empty() && hits < 3) {
      std::uniform_int_distribution<size_t> pick(0, targets.size() - 1);
      const size_t idx = pick(rng);
      BattleActor* target = targets[idx];
      targets.erase(targets.begin() + static_cast<long>(idx));
      if (target == nullptr || target->hp == 0) continue;
      ++hits;
      const StatsResolver::DamageResult applied =
          resolver.ApplyDamage(*target, raw);
      if (applied.hp_loss == 0 && applied.shield_absorbed == 0) continue;
      dead.damage_dealt += applied.hp_loss;
      BattleLogEntry entry;
      entry.round = round;
      entry.actor = dead.camp;
      entry.damage = static_cast<uint32_t>(applied.hp_loss);
      entry.hp_left = target->hp;
      entry.target_slot = target->slot;
      entry.action_id = 51;
      entry.flags = static_cast<uint16_t>(
          applied.lethal ? 0x0030 : 0x0020);
      entry.lethal = applied.lethal;
      entry.actor_slot = dead.slot;
      entry.skill_id = def.id;
      result.log.push_back(entry);
    }
  };
  auto try_special_revive = [&](BattleActor& dead, size_t camp,
                                uint8_t round) {
    if (dead.special_revive_skill_id == 0 || dead.special_revive_kind == 0 ||
        skills == nullptr) {
      return false;
    }
    const SkillDef* def =
        skills->Find(static_cast<uint16_t>(dead.special_revive_skill_id));
    if (def == nullptr || dead.revive_blocked) {
      disable_special_revive(dead);
      return false;
    }
    auto push_revive_log = [&](uint64_t healed) {
      BattleLogEntry entry;
      entry.round = round;
      entry.actor = dead.camp;
      entry.hp_left = dead.hp;
      entry.target_slot = dead.slot;
      entry.actor_slot = dead.slot;
      entry.heal = healed;
      entry.skill_id = def->id;
      entry.revived = true;
      result.log.push_back(entry);
    };
    if (dead.special_revive_kind == 1) {
      // 47193: first death -> broken body (full HP/anger), second death ->
      // one-round repair state, then restore full HP/anger if allies survive.
      if (dead.special_revive_stage == 0) {
        dead.special_revive_stage = 1;
        dead.hp = dead.max_hp;
        dead.anger = dead.energy_max;
        push_revive_log(dead.max_hp);
        return true;
      }
      if (dead.special_revive_stage == 1) {
        if (!has_other_living_ally(camp, dead)) {
          disable_special_revive(dead);
          return false;
        }
        dead.special_revive_stage = 2;
        dead.repair_left = 1;
        dead.special_state_round = round;
        dead.hp = 1;
        dead.anger = 0;
        return true;
      }
      disable_special_revive(dead);
      return false;
    }
    if (dead.special_revive_kind == 2) {
      // 38085: death -> repair + immediate 5x tailed-beast volley on up to 3
      // random enemies; repair fails if no other ally is alive.
      if (dead.special_revive_stage == 0) {
        if (!has_other_living_ally(camp, dead)) {
          disable_special_revive(dead);
          return false;
        }
        dead.special_revive_stage = 2;
        dead.repair_left = 1;
        dead.special_state_round = round;
        dead.hp = 1;
        dead.anger = 0;
        tailed_beast_volley(dead, camp, round, *def);
        return true;
      }
      disable_special_revive(dead);
      return false;
    }
    if (dead.special_revive_kind == 3) {
      // 37236/47234: death -> star core with full HP/anger; if destroyed in
      // the next round it dies permanently, otherwise it evolves and dispels.
      if (dead.special_revive_stage == 0) {
        dead.special_revive_stage = 1;
        dead.special_state_round = round;
        dead.hp = dead.max_hp;
        dead.anger = dead.energy_max;
        push_revive_log(dead.max_hp);
        return true;
      }
      disable_special_revive(dead);
      return false;
    }
    if (dead.special_revive_kind == 4) {
      // 38013: death -> base form with full HP/anger and -70% damage taken;
      // if destroyed before next round it dies, otherwise it evolves.
      if (dead.special_revive_stage == 0) {
        dead.special_revive_stage = 1;
        dead.special_state_round = round;
        dead.hp = dead.max_hp;
        dead.anger = dead.energy_max;
        BattleBuff core;
        core.buff_id = 38013;
        core.is_debuff = false;
        core.is_permanent = true;
        core.damage_taken_percent = -70;
        dead.buffs.push_back(core);
        push_revive_log(dead.max_hp);
        return true;
      }
      dead.buffs.erase(
          std::remove_if(dead.buffs.begin(), dead.buffs.end(),
                         [](const BattleBuff& buff) {
                           return buff.buff_id == 38013;
                         }),
          dead.buffs.end());
      disable_special_revive(dead);
      return false;
    }
    disable_special_revive(dead);
    return false;
  };
  auto process_deaths = [&](uint8_t round) {
    if (skills == nullptr) return;
    for (size_t camp = 0; camp < 2; ++camp) {
      BattleTeam& own = teams[camp];
      for (size_t i = 0; i < own.count; ++i) {
        BattleActor& dead = own.members[i];
        if (dead.hp != 0 || death_handled[camp][i]) continue;
        death_handled[camp][i] = true;
        if (try_special_revive(dead, camp, round)) {
          death_handled[camp][i] = false;
          continue;
        }
        for (uint16_t medal_id : dead.medal_skill_ids) {
          if (medal_id != 43030) continue;
          const SkillDef* def = skills->FindMedalSkill(43030);
          if (def == nullptr || def->percent_bp <= 0 || def->duration <= 0) {
            continue;
          }
          const int32_t pct = def->percent_bp / 100;
          const uint8_t turns = static_cast<uint8_t>(
              std::max<int>(1, std::min<int>(99, def->duration)));
          for (size_t j = 0; j < own.count; ++j) {
            BattleActor& ally = own.members[j];
            if (&ally == &dead || ally.hp == 0) continue;
            BattleBuff* existing = nullptr;
            for (BattleBuff& buff : ally.buffs) {
              if (buff.buff_id == 43030) {
                existing = &buff;
                break;
              }
            }
            if (existing == nullptr) {
              BattleBuff hot;
              hot.buff_id = 43030;
              hot.is_debuff = false;
              hot.is_permanent = false;
              hot.turns_left = turns;
              hot.heal_percent_per_turn = pct;
              hot.stacks = 1;
              hot.max_stacks = 1;
              ally.buffs.push_back(hot);
            } else {
              existing->turns_left = std::max(existing->turns_left, turns);
              existing->heal_percent_per_turn = pct;
            }
          }
        }
        if (is_ghost_owner(dead) || has_passive_id_any(dead, 38075)) {
          clear_ghost_marks_for(dead.uid);
        }
        if (has_passive_id_any(dead, 38075)) {
          if (dead.ghost_servants > 0) {
            BattleTeam& foe = teams[1 - camp];
            const uint64_t atk = resolver.Resolve(dead).attack;
            const uint64_t raw = std::max<uint64_t>(
                1, static_cast<uint64_t>(
                       static_cast<__uint128_t>(atk) * 4ULL *
                       static_cast<uint64_t>(dead.ghost_servants)));
            for (size_t j = 0; j < foe.count; ++j) {
              BattleActor& victim = foe.members[j];
              if (victim.hp == 0) continue;
              const StatsResolver::DamageResult applied =
                  resolver.ApplyDamage(victim, raw);
              if (applied.hp_loss == 0 && applied.shield_absorbed == 0) {
                continue;
              }
              dead.damage_dealt += applied.hp_loss;
              BattleLogEntry bomb;
              bomb.round = round;
              bomb.actor = dead.camp;
              bomb.damage = static_cast<uint32_t>(applied.hp_loss);
              bomb.hp_left = victim.hp;
              bomb.target_slot = victim.slot;
              bomb.action_id = 51;
              bomb.flags = static_cast<uint16_t>(
                  applied.lethal ? 0x0030 : 0x0020);
              bomb.lethal = applied.lethal;
              bomb.actor_slot = dead.slot;
              bomb.skill_id = 38075;
              result.log.push_back(bomb);
              if (applied.revived && victim.hp > 0) {
                BattleLogEntry revive_log;
                revive_log.round = round;
                revive_log.actor = victim.camp;
                revive_log.hp_left = victim.hp;
                revive_log.target_slot = victim.slot;
                revive_log.actor_slot = victim.slot;
                revive_log.heal = applied.revived_hp;
                revive_log.skill_id =
                    static_cast<uint16_t>(victim.revive_skill_id);
                revive_log.revived = true;
                result.log.push_back(revive_log);
              }
            }
            dead.ghost_servants = 0;
          }
          int8_t killer_slot = 0;
          bool found_killer = false;
          for (size_t li = result.log.size(); li > 0; --li) {
            const BattleLogEntry& entry = result.log[li - 1];
            if (entry.target_slot == dead.slot && entry.damage > 0 &&
                entry.actor == static_cast<uint8_t>(1 - camp)) {
              killer_slot = entry.actor_slot;
              found_killer = true;
              break;
            }
          }
          if (found_killer) {
            BattleTeam& foe = teams[1 - camp];
            for (size_t j = 0; j < foe.count; ++j) {
              BattleActor& killer = foe.members[j];
              if (killer.slot != killer_slot || killer.hp == 0) continue;
              if (DivineDomainBlocksSkillEffect(killer, dead)) break;
              bool refreshed = false;
              for (BattleBuff& buff : killer.buffs) {
                if (buff.is_curse && buff.source_uid == dead.uid) {
                  buff.turns_left = 2;
                  refreshed = true;
                  break;
                }
              }
              if (!refreshed) {
                BattleBuff curse;
                curse.buff_id = 38075;
                curse.is_debuff = true;
                curse.is_curse = true;
                curse.is_permanent = false;
                curse.turns_left = 2;
                curse.source_uid = dead.uid;
                curse.source_slot = dead.slot;
                curse.stacks = 1;
                curse.max_stacks = 1;
                killer.buffs.push_back(curse);
              }
              break;
            }
          }
        }
        for (uint32_t id : collect_passive_ids(dead)) {
          if (id == 0 || id > 0xFFFF) continue;
          const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
          if (def == nullptr) continue;
          if (def->primary_family != SkillFamily::kHeal ||
              !def->HasTiming(kSkillTimingMask_OnDeath) ||
              def->percent_bp <= 0 || def->duration <= 0) {
            continue;
          }
          const int32_t pct = def->percent_bp / 100;
          for (size_t j = 0; j < own.count; ++j) {
            BattleActor& ally = own.members[j];
            if (ally.hp == 0 || &ally == &dead) continue;
            ally.buffs.erase(
                std::remove_if(ally.buffs.begin(), ally.buffs.end(),
                               [&](const BattleBuff& buff) {
                                 return buff.buff_id == def->id;
                               }),
                ally.buffs.end());
            BattleBuff hot;
            hot.buff_id = def->id;
            hot.is_debuff = false;
            hot.is_permanent = false;
            hot.turns_left = static_cast<uint8_t>(
                std::max<int16_t>(1, def->duration));
            hot.heal_percent_per_turn = pct;
            ally.buffs.push_back(hot);
          }
        }
      }
    }
    // Repair state fails immediately once every other ally is dead.
    for (size_t camp = 0; camp < 2; ++camp) {
      BattleTeam& own = teams[camp];
      for (size_t i = 0; i < own.count; ++i) {
        BattleActor& actor = own.members[i];
        if (actor.repair_left == 0) continue;
        if (has_other_living_ally(camp, actor)) continue;
        actor.hp = 0;
        disable_special_revive(actor);
        death_handled[camp][i] = true;
      }
    }
  };

  auto process_revives = [&](size_t log_begin, size_t log_end) {
    if (skills == nullptr) return;
    for (size_t idx = log_begin; idx < log_end && idx < result.log.size();
         ++idx) {
      const BattleLogEntry& entry = result.log[idx];
      if (!entry.revived) continue;
      BattleTeam& team = teams[entry.actor == 0 ? 0 : 1];
      for (size_t i = 0; i < team.count; ++i) {
        BattleActor& member = team.members[i];
        if (member.slot != entry.target_slot || member.hp == 0) continue;
        member.duel_last_stand_used = false;
        member.duel_guard_hits = 0;
        for (uint32_t id : collect_passive_ids(member)) {
          if (id == 0 || id > 0xFFFF) continue;
          const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
          if (def == nullptr) continue;
          if (!def->HasTag(kSkillTagMask_Invulnerable) ||
              !def->HasTiming(kSkillTimingMask_OnEnter) ||
              def->duration <= 0) {
            continue;
          }
          member.buffs.erase(
              std::remove_if(member.buffs.begin(), member.buffs.end(),
                             [&](const BattleBuff& buff) {
                               return buff.buff_id == def->id;
                             }),
              member.buffs.end());
          BattleBuff buff;
          buff.buff_id = def->id;
          buff.is_debuff = false;
          buff.is_permanent = false;
          buff.turns_left = static_cast<uint8_t>(
              std::max<int>(1, std::min<int>(99, def->duration + 1)));
          buff.damage_taken_percent -= 100;
          member.buffs.push_back(buff);
        }
      }
    }
  };

  auto advance_special_forms = [&](uint8_t round) {
    if (skills == nullptr) return;
    for (size_t camp = 0; camp < 2; ++camp) {
      BattleTeam& own = teams[camp];
      for (size_t i = 0; i < own.count; ++i) {
        BattleActor& actor = own.members[i];
        if (actor.hp == 0 || actor.special_revive_skill_id == 0) continue;
        const uint16_t skill_id = actor.special_revive_skill_id;
        auto push_heal_log = [&](uint64_t healed) {
          if (healed == 0) return;
          BattleLogEntry entry;
          entry.round = round;
          entry.actor = actor.camp;
          entry.hp_left = actor.hp;
          entry.target_slot = actor.slot;
          entry.actor_slot = actor.slot;
          entry.heal = healed;
          entry.skill_id = skill_id;
          result.log.push_back(entry);
        };
        if (actor.repair_left > 0 && round > actor.special_state_round) {
          actor.repair_left = 0;
          actor.special_revive_stage = 0;
          const uint32_t before = actor.hp;
          actor.hp = actor.max_hp;
          if (actor.special_revive_kind == 1 && actor.energy_max > 0) {
            actor.anger = actor.energy_max;
          }
          push_heal_log(static_cast<uint64_t>(actor.hp - before));
        } else if (actor.special_revive_kind == 3 &&
                   actor.special_revive_stage == 1 &&
                   actor.repair_left == 0 &&
                   round > actor.special_state_round) {
          actor.special_revive_stage = 0;
          actor.buffs.erase(
              std::remove_if(actor.buffs.begin(), actor.buffs.end(),
                             [](const BattleBuff& buff) {
                               return buff.is_debuff;
                             }),
              actor.buffs.end());
          const uint32_t before = actor.hp;
          actor.hp = actor.max_hp;
          if (actor.energy_max > 0) actor.anger = actor.energy_max;
          push_heal_log(static_cast<uint64_t>(actor.hp - before));
        } else if (actor.special_revive_kind == 4 &&
                   actor.special_revive_stage == 1 &&
                   round > actor.special_state_round) {
          actor.special_revive_stage = 0;
          actor.buffs.erase(
              std::remove_if(actor.buffs.begin(), actor.buffs.end(),
                             [](const BattleBuff& buff) {
                               return buff.is_debuff || buff.buff_id == 38013;
                             }),
              actor.buffs.end());
          const uint32_t before = actor.hp;
          actor.hp = actor.max_hp;
          if (actor.energy_max > 0) actor.anger = actor.energy_max;
          push_heal_log(static_cast<uint64_t>(actor.hp - before));
        }
      }
    }
  };

  auto is_life_link_skill = [](uint32_t id) {
    return id == 15034 || id == 17146 || id == 17254 || id == 27146 ||
           id == 27254;
  };
  auto apply_life_link_marks = [&](BattleActor& owner, BattleTeam& foe,
                                   size_t log_begin, size_t log_end) {
    if (skills == nullptr || owner.hp == 0 || foe.AllDead()) return;
    const SkillDef* link_def = nullptr;
    bool target_plus_one = false;
    bool target_all = false;
    int32_t amp_percent = 0;
    for (uint32_t id : collect_passive_ids(owner)) {
      if (id == 0 || id > 0xFFFF) continue;
      if (is_life_link_skill(id)) {
        const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
        if (def == nullptr || def->percent_bp <= 0) continue;
        if (link_def == nullptr || def->percent_bp > link_def->percent_bp) {
          link_def = def;
        }
      } else if (id == 17256) {
        target_plus_one = true;
      } else if (id == 27256) {
        target_all = true;
      } else if (id == 17255) {
        amp_percent = std::max<int32_t>(amp_percent, 50);
      } else if (id == 27255) {
        amp_percent = std::max<int32_t>(amp_percent, 100);
      }
    }
    if (link_def == nullptr) return;
    std::vector<BattleActor*> targets;
    if (target_all) {
      for (size_t i = 0; i < foe.count; ++i) {
        if (foe.members[i].hp > 0) targets.push_back(&foe.members[i]);
      }
    } else {
      for (size_t idx = log_begin;
           idx < log_end && idx < result.log.size(); ++idx) {
        const BattleLogEntry& entry = result.log[idx];
        if (entry.actor != owner.camp || entry.target_slot == 0) continue;
        BattleActor* hit = nullptr;
        for (size_t i = 0; i < foe.count; ++i) {
          if (foe.members[i].hp > 0 &&
              foe.members[i].slot == entry.target_slot) {
            hit = &foe.members[i];
            break;
          }
        }
        if (hit == nullptr) continue;
        bool already = false;
        for (const BattleActor* candidate : targets) {
          if (candidate == hit) already = true;
        }
        if (!already) targets.push_back(hit);
      }
      if (target_plus_one) {
        std::vector<BattleActor*> extras;
        for (size_t i = 0; i < foe.count; ++i) {
          BattleActor* candidate = &foe.members[i];
          if (candidate->hp == 0) continue;
          bool already = false;
          for (const BattleActor* hit : targets) {
            if (hit == candidate) already = true;
          }
          if (!already) extras.push_back(candidate);
        }
        if (!extras.empty()) {
          std::uniform_int_distribution<size_t> pick(0, extras.size() - 1);
          targets.push_back(extras[pick(rng)]);
        }
      }
    }
    if (targets.empty()) return;
    // A new ultimate link replaces this owner's previous link marks.
    for (size_t camp = 0; camp < 2; ++camp) {
      for (size_t i = 0; i < teams[camp].count; ++i) {
        std::vector<BattleBuff>& buffs = teams[camp].members[i].buffs;
        buffs.erase(
            std::remove_if(buffs.begin(), buffs.end(),
                           [&](const BattleBuff& buff) {
                             return buff.link_share_bp > 0 &&
                                    buff.source_uid == owner.uid;
                           }),
            buffs.end());
      }
    }
    for (BattleActor* target : targets) {
      if (target == nullptr || target->hp == 0) continue;
      BattleBuff link;
      link.buff_id = link_def->id;
      link.is_debuff = true;
      link.is_permanent = true;
      link.source_uid = owner.uid;
      link.source_slot = owner.slot;
      link.link_share_bp = link_def->percent_bp;
      link.damage_taken_percent = amp_percent;
      target->buffs.push_back(link);
    }
  };
  auto run_sun_followup = [&](BattleActor& actor, BattleTeam& foe,
                              uint8_t round) {
    if (skills == nullptr || actor.hp == 0 || foe.AllDead()) return;
    const SunConfig cfg = sun_config_for(actor);
    if (!cfg.active) return;
    const uint64_t attack = resolver.Resolve(actor).attack;
    bool sun_scorch = false;
    int32_t scorch_percent = 400;
    for (uint32_t id : collect_passive_ids(actor)) {
      if (id != 47238) continue;
      sun_scorch = true;
      const SkillDef* def = skills->Find(47238);
      if (def != nullptr && def->multiplier_bp > 0) {
        scorch_percent = def->multiplier_bp / 100;
      }
    }
    const uint64_t raw = std::max<uint64_t>(
        1, static_cast<uint64_t>(
               static_cast<__uint128_t>(attack) *
               static_cast<uint64_t>(cfg.multiplier_bp) / 10000));
    const int total_hits =
        std::max(1, cfg.suns) * std::max(1, cfg.hits);
    bool any = false;
    for (int hit = 0; hit < total_hits; ++hit) {
      if (actor.hp == 0 || foe.AllDead()) break;
      std::vector<BattleActor*> targets;
      for (size_t i = 0; i < foe.count; ++i) {
        if (foe.members[i].hp > 0) targets.push_back(&foe.members[i]);
      }
      if (targets.empty()) break;
      std::uniform_int_distribution<size_t> pick(0, targets.size() - 1);
      BattleActor* target = targets[pick(rng)];
      const StatsResolver::DamageResult applied = resolver.ApplyDamage(
          *target, raw,
          actor.action_ignore_invulnerability && target->is_divine);
      if (applied.hp_loss == 0 && applied.shield_absorbed == 0) continue;
      actor.damage_dealt += applied.hp_loss;
      BattleLogEntry entry;
      entry.round = round;
      entry.actor = actor.camp;
      entry.damage = static_cast<uint32_t>(applied.hp_loss);
      entry.hp_left = target->hp;
      entry.target_slot = target->slot;
      entry.action_id = 51;
      entry.flags = static_cast<uint16_t>(
          applied.lethal ? 0x0030 : 0x0020);
      entry.lethal = applied.lethal;
      entry.actor_slot = actor.slot;
      entry.skill_id = cfg.skill_id;
      result.log.push_back(entry);
      if (applied.revived && target->hp > 0) {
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
      if (sun_scorch) {
        BattleBuff* existing = nullptr;
        for (BattleBuff& buff : target->buffs) {
          if (buff.buff_id == 47238 && buff.is_debuff) {
            existing = &buff;
            break;
          }
        }
        if (existing == nullptr) {
          BattleBuff burn;
          burn.buff_id = 47238;
          burn.is_debuff = true;
          burn.is_permanent = true;
          burn.is_undispellable = true;
          burn.dot_attack_percent_per_stack = scorch_percent;
          burn.source_attack = attack;
          burn.source_uid = actor.uid;
          burn.source_slot = actor.slot;
          burn.stacks = 1;
          burn.max_stacks = 25;
          target->buffs.push_back(burn);
        } else {
          if (existing->stacks < 25) ++existing->stacks;
          existing->max_stacks = 25;
          existing->dot_attack_percent_per_stack = scorch_percent;
          existing->source_attack = attack;
          existing->source_uid = actor.uid;
          existing->source_slot = actor.slot;
        }
      }
      ApplyLinkCascade(*target, foe, teams[actor.camp], applied.hp_loss, round,
                       result.log);
      any = true;
    }
    if (any) process_deaths(round);
  };

  auto run_necrozma_day_followup = [&](BattleActor& actor, BattleTeam& own,
                                       BattleTeam& foe, uint8_t round) {
    if (skills == nullptr || !actor.necrozma_stance || !actor.necrozma_day ||
        actor.necrozma_form != 1 || actor.hp == 0 || foe.AllDead()) {
      return;
    }
    std::vector<BattleActor*> targets;
    for (size_t i = 0; i < foe.count; ++i) {
      if (foe.members[i].hp > 0) targets.push_back(&foe.members[i]);
    }
    if (targets.empty()) return;
    std::uniform_int_distribution<size_t> pick(0, targets.size() - 1);
    BattleActor* target = targets[pick(rng)];
    const uint64_t raw =
        std::max<uint64_t>(1, resolver.Resolve(actor).attack * 10ULL);
    const StatsResolver::DamageResult applied = resolver.ApplyDamage(
        *target, raw,
        actor.action_ignore_invulnerability && target->is_divine);
    if (applied.hp_loss == 0 && applied.shield_absorbed == 0) return;
    actor.damage_dealt += applied.hp_loss;
    BattleLogEntry entry;
    entry.round = round;
    entry.actor = actor.camp;
    entry.damage = static_cast<uint32_t>(applied.hp_loss);
    entry.hp_left = target->hp;
    entry.target_slot = target->slot;
    entry.action_id = 51;
    entry.flags = static_cast<uint16_t>(
        applied.lethal ? 0x0030 : 0x0020);
    entry.lethal = applied.lethal;
    entry.actor_slot = actor.slot;
    entry.skill_id = 38015;
    result.log.push_back(entry);
    if (applied.revived && target->hp > 0) {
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
    AddSunMark(*target, actor, 1);
    ApplyLinkCascade(*target, foe, own, applied.hp_loss, round, result.log);
    process_deaths(round);
  };

  auto run_duel = [&](BattleActor& attacker, BattleActor& defender,
                      uint8_t round, uint32_t duel_skill_id, int hits_each,
                      int* chase_out) {
    const uint32_t pre_duel_hp = attacker.hp;
    const uint32_t pre_duel_anger = attacker.anger;
    int chase_hits = 0;
    auto has_passive_id = [&](const BattleActor& actor, uint32_t want) {
      for (uint32_t id : collect_passive_ids(actor)) {
        if (id == want) return true;
      }
      return false;
    };
    auto crit_chance_bp = [&](const BattleActor& actor) {
      int32_t chance = 0;
      for (uint32_t id : collect_passive_ids(actor)) {
        if (id == 37138) chance = 10000;  // 终极打击: always crit
        if (id == 37135 && chance < 3000) chance = 3000;  // 要害打击 +30%
      }
      return chance;
    };
    auto extra_chance_bp = [&](const BattleActor& actor, bool* extra_crit) {
      int32_t chance = 0;
      *extra_crit = false;
      for (uint32_t id : collect_passive_ids(actor)) {
        if (id == 37134) chance = std::max(chance, 1000);  // 追打 10%
        if (id == 47136) {  // 角逐 35% + guaranteed crit
          chance = std::max(chance, 3500);
          *extra_crit = true;
        }
        if (id == 38073) {  // 炼炎空间 35% follow-up with guaranteed crit
          chance = std::max(chance, 3500);
          *extra_crit = true;
        }
      }
      return chance;
    };
    auto perform_hit = [&](BattleActor& atk, BattleActor& def,
                           bool force_crit) {
      if (atk.hp == 0 || def.hp == 0) return;
      const BattleStats atk_stats = resolver.Resolve(atk);
      const BattleStats def_stats = resolver.Resolve(def);
      uint64_t armor_break = atk_stats.armor_break;
      uint64_t magic_pen = atk_stats.magic_pen;
      AddTargetLowHpTalentPenetration(skills, atk, def, &armor_break,
                                      &magic_pen);
      const uint8_t damage_type = ResolveAttackDamageType(
          skills, static_cast<uint16_t>(duel_skill_id));
      const uint64_t roll = RollSpread(&rng, atk_stats.attack);
      uint64_t raw = DamageFromRoll(atk_stats.attack, def_stats.max_hp, roll, 0,
                                    armor_break, magic_pen, damage_type);
      raw = StatsResolver::ScaleByPercent(raw, atk_stats.damage_dealt_percent);
      bool critical = force_crit;
      const int32_t crit_bp = crit_chance_bp(atk);
      if (!critical && crit_bp > 0) {
        std::uniform_int_distribution<int> dist(0, 9999);
        if (dist(rng) < std::min<int32_t>(10000, crit_bp)) critical = true;
      }
      auto push_duel_log = [&](uint64_t hp_loss, bool lethal) {
        atk.damage_dealt += hp_loss;
        BattleLogEntry entry;
        entry.round = round;
        entry.actor = atk.camp;
        entry.damage = static_cast<uint32_t>(hp_loss);
        entry.hp_left = def.hp;
        entry.target_slot = def.slot;
        entry.action_id = 21;
        entry.lethal = lethal;
        entry.actor_slot = atk.slot;
        entry.skill_id = static_cast<uint16_t>(duel_skill_id);
        entry.critical = critical;
        result.log.push_back(entry);
      };
      if (def.duel_guard_hits > 0) {
        --def.duel_guard_hits;
        push_duel_log(0, false);
        return;
      }
      const bool has_last_stand = has_passive_id(def, 37137) ||
                                  has_passive_id(def, 47137) ||
                                  has_passive_id(def, 38073);
      if (has_last_stand && !def.duel_last_stand_used && def.hp > 0) {
        const uint64_t predicted =
            StatsResolver::ScaleByPercent(raw, def_stats.damage_taken_percent);
        if (predicted >= def.hp) {
          const uint64_t hp_loss = def.hp > 1 ? def.hp - 1 : 0;
          def.hp = 1;
          def.duel_last_stand_used = true;
          def.duel_guard_hits = 3;
          push_duel_log(hp_loss, false);
          return;
        }
      }
      bool execute = false;
      if (has_passive_id(atk, 38074) && def.hp > 0) {
        ++atk.flame_hits;
        const int32_t chance_bp = FlameExecuteChanceBp(atk.flame_hits);
        std::uniform_int_distribution<int> dist(0, 9999);
        if (dist(rng) < chance_bp) {
          execute = true;
          atk.flame_hits = 0;
        }
      }
      if (has_passive_id(atk, 47138) && def.hp > 0) {
        ++atk.ko_hits;
        const int32_t chance_bp = FlameExecuteChanceBp(atk.ko_hits);
        std::uniform_int_distribution<int> dist(0, 9999);
        if (dist(rng) < chance_bp) {
          execute = true;
          atk.ko_hits = 0;
        }
      }
      if (has_passive_id(atk, 37139) && def.hp > 0 && !execute) {
        std::uniform_int_distribution<int> dist(0, 9999);
        if (dist(rng) < 100) execute = true;
      }
      bool hit_ignore_invulnerability = false;
      if (has_passive_id(atk, 47138) && !def.is_divine) {
        std::uniform_int_distribution<int> dist(0, 9999);
        hit_ignore_invulnerability = dist(rng) < 500;
      }
      const uint64_t hit_raw =
          execute ? (static_cast<uint64_t>(def.hp) + 1000000ULL) : raw;
      const bool ignore_invulnerability =
          execute || hit_ignore_invulnerability ||
          (atk.action_ignore_invulnerability && def.is_divine);
      const StatsResolver::DamageResult applied =
          ignore_invulnerability
              ? resolver.ApplyDamage(def, hit_raw, true, damage_type)
              : resolver.ApplyDamage(def, raw, false, damage_type);
      if (applied.revived && def.hp > 0) {
        def.duel_last_stand_used = false;
        def.duel_guard_hits = 0;
      }
      push_duel_log(applied.hp_loss, def.hp == 0);
      if (applied.revived && def.hp > 0) {
        BattleLogEntry revive_log;
        revive_log.round = round;
        revive_log.actor = def.camp;
        revive_log.hp_left = def.hp;
        revive_log.target_slot = def.slot;
        revive_log.actor_slot = def.slot;
        revive_log.heal = applied.revived_hp;
        revive_log.skill_id = static_cast<uint16_t>(def.revive_skill_id);
        revive_log.revived = true;
        result.log.push_back(revive_log);
      }
    };
    auto perform_with_extra = [&](BattleActor& atk, BattleActor& def) {
      perform_hit(atk, def, false);
      if (atk.hp == 0 || def.hp == 0) return;
      bool extra_crit = false;
      const int32_t extra_bp = extra_chance_bp(atk, &extra_crit);
      if (extra_bp <= 0) return;
      std::uniform_int_distribution<int> dist(0, 9999);
      if (dist(rng) < std::min<int32_t>(10000, extra_bp)) {
        ++chase_hits;
        perform_hit(atk, def, extra_crit);
      }
    };
    for (int i = 0; i < hits_each; ++i) {
      if (attacker.hp == 0 || defender.hp == 0) break;
      perform_with_extra(attacker, defender);
      if (attacker.hp == 0 || defender.hp == 0) break;
      perform_with_extra(defender, attacker);
    }
    process_deaths(round);
    const bool restores_pre_duel =
        has_passive_id(attacker, 38074) || has_passive_id(attacker, 37133) ||
        has_passive_id(attacker, 47135);
    if (restores_pre_duel && attacker.hp > 0) {
      attacker.hp = pre_duel_hp;
      attacker.anger = pre_duel_anger;
    }
    if (has_passive_id(attacker, 38075)) {
      if (defender.hp > 0 &&
          !DivineDomainBlocksSkillEffect(defender, attacker)) {
        BattleBuff* existing = nullptr;
        for (BattleBuff& buff : defender.buffs) {
          if (buff.buff_id == 38075 && buff.is_debuff &&
              buff.source_uid == attacker.uid) {
            existing = &buff;
            break;
          }
        }
        if (existing != nullptr) {
          existing->turns_left = std::max<uint8_t>(existing->turns_left, 2);
          existing->damage_taken_percent = 100;
          existing->source_slot = attacker.slot;
        } else {
          BattleBuff ghost;
          ghost.buff_id = 38075;
          ghost.is_debuff = true;
          ghost.is_permanent = false;
          ghost.turns_left = 2;
          ghost.damage_taken_percent = 100;
          ghost.source_uid = attacker.uid;
          ghost.source_slot = attacker.slot;
          ghost.stacks = 1;
          ghost.max_stacks = 1;
          defender.buffs.push_back(ghost);
        }
      } else if (attacker.ghost_servants < 255) {
        ++attacker.ghost_servants;
      }
    }
    const bool duel_won = attacker.hp > 0 && defender.hp == 0;
    if (duel_won) {
      if (has_passive_id(attacker, 37140)) {
        BattleBuff* existing = nullptr;
        for (BattleBuff& buff : attacker.buffs) {
          if (buff.buff_id == 37140 && !buff.is_debuff) {
            existing = &buff;
            break;
          }
        }
        if (existing != nullptr) {
          existing->stacks = static_cast<uint8_t>(
              std::min<int32_t>(99, static_cast<int32_t>(existing->stacks) + 1));
        } else {
          BattleBuff buff;
          buff.buff_id = 37140;
          buff.is_debuff = false;
          buff.is_permanent = true;
          buff.attack_percent = 100;
          attacker.buffs.push_back(buff);
        }
      }
      if (has_passive_id(attacker, 47139)) {
        BattleBuff* existing = nullptr;
        for (BattleBuff& buff : attacker.buffs) {
          if (buff.buff_id == 47139 && !buff.is_debuff) {
            existing = &buff;
            break;
          }
        }
        if (existing != nullptr) {
          existing->stacks = static_cast<uint8_t>(
              std::min<int32_t>(99, static_cast<int32_t>(existing->stacks) + 1));
        } else {
          BattleBuff buff;
          buff.buff_id = 47139;
          buff.is_debuff = false;
          buff.is_permanent = true;
          buff.damage_dealt_percent = 150;
          attacker.buffs.push_back(buff);
        }
      }
      if (has_passive_id(attacker, 38074)) {
        BattleBuff* existing = nullptr;
        for (BattleBuff& buff : attacker.buffs) {
          if (buff.buff_id == 38074 && !buff.is_debuff) {
            existing = &buff;
            break;
          }
        }
        if (existing != nullptr) {
          existing->stacks = static_cast<uint8_t>(
              std::min<int32_t>(99, static_cast<int32_t>(existing->stacks) + 1));
        } else {
          BattleBuff buff;
          buff.buff_id = 38074;
          buff.is_debuff = false;
          buff.is_permanent = true;
          buff.damage_dealt_percent = 200;
          attacker.buffs.push_back(buff);
        }
      }
    }
    if (chase_out != nullptr) *chase_out = chase_hits;
    return duel_won;
  };

  auto run_duel_sequence = [&](BattleActor& attacker, BattleTeam& foe_team,
                               uint8_t round, uint32_t duel_skill_id,
                               int hits_each, bool chain_on_win) {
    int duel_guard = 0;
    bool keep_dueling = true;
    while (keep_dueling && attacker.hp > 0 && !foe_team.AllDead() &&
           duel_guard < 8) {
      std::vector<BattleActor*> targets;
      for (size_t i = 0; i < foe_team.count; ++i) {
        if (foe_team.members[i].hp > 0) targets.push_back(&foe_team.members[i]);
      }
      if (targets.empty()) break;
      std::uniform_int_distribution<size_t> pick(0, targets.size() - 1);
      BattleActor* target = targets[pick(rng)];
      int chase_hits = 0;
      const bool won = run_duel(attacker, *target, round, duel_skill_id,
                                hits_each, &chase_hits);
      ++duel_guard;
      const bool has_flame_boost = has_passive_id_any(attacker, 38074);
      if (has_flame_boost && attacker.hp > 0 && chase_hits > 0) {
        const uint64_t raw = std::max<uint64_t>(
            1, resolver.Resolve(attacker).attack *
                   static_cast<uint64_t>(chase_hits));
        BattleTeam& own = teams[attacker.camp];
        bool any = false;
        for (size_t i = 0; i < foe_team.count; ++i) {
          BattleActor& victim = foe_team.members[i];
          if (victim.hp == 0) continue;
          const StatsResolver::DamageResult applied = resolver.ApplyDamage(
              victim, raw,
              attacker.action_ignore_invulnerability && victim.is_divine);
          if (applied.hp_loss == 0 && applied.shield_absorbed == 0) continue;
          attacker.damage_dealt += applied.hp_loss;
          BattleLogEntry entry;
          entry.round = round;
          entry.actor = attacker.camp;
          entry.damage = static_cast<uint32_t>(applied.hp_loss);
          entry.hp_left = victim.hp;
          entry.target_slot = victim.slot;
          entry.action_id = 51;
          entry.flags = static_cast<uint16_t>(
              applied.lethal ? 0x0030 : 0x0020);
          entry.lethal = applied.lethal;
          entry.actor_slot = attacker.slot;
          entry.skill_id = 38074;
          result.log.push_back(entry);
          if (applied.revived && victim.hp > 0) {
            BattleLogEntry revive_log;
            revive_log.round = round;
            revive_log.actor = victim.camp;
            revive_log.hp_left = victim.hp;
            revive_log.target_slot = victim.slot;
            revive_log.actor_slot = victim.slot;
            revive_log.heal = applied.revived_hp;
            revive_log.skill_id =
                static_cast<uint16_t>(victim.revive_skill_id);
            revive_log.revived = true;
            result.log.push_back(revive_log);
          }
          ApplyLinkCascade(victim, foe_team, own, applied.hp_loss, round,
                           result.log);
          any = true;
        }
        if (any) process_deaths(round);
      }
      keep_dueling = won && (chain_on_win || has_flame_boost);
    }
  };

  auto crit_chance_for_action = [&](const BattleActor& actor,
                                    bool is_ultimate) {
    if (skills == nullptr) return 0;
    int32_t chance = 0;
    const uint32_t timing = is_ultimate ? kSkillTimingMask_Ultimate
                                        : kSkillTimingMask_NormalAttack;
    for (uint32_t id : collect_passive_ids(actor)) {
      if (id == 0 || id > 0xFFFF) continue;
      const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
      if (def == nullptr || def->primary_family != SkillFamily::kPassive) {
        continue;
      }
      if (!def->HasCondition(kSkillConditionMask_Crit)) continue;
      if ((def->stat_mask & kSkillStatMask_Crit) == 0) continue;
      if (!def->HasTiming(timing)) continue;
      const int32_t gain = def->percent_bp > 0 ? def->percent_bp : def->ratio_bp;
      if (gain > 0) chance += gain;
    }
    chance += resolver.Resolve(actor).crit;
    return std::max<int32_t>(0, std::min<int32_t>(10000, chance));
  };
  auto roll_action_crit = [&](const BattleActor& actor, bool is_ultimate) {
    const int32_t chance = crit_chance_for_action(actor, is_ultimate);
    if (chance <= 0) return false;
    std::uniform_int_distribution<int> dist(0, 9999);
    return dist(rng) < chance;
  };

  std::map<std::pair<uint64_t, uint32_t>, int> on_crit_triggers;
  auto run_on_crit_passives = [&](BattleActor& actor, BattleTeam& own,
                                  BattleTeam& foe, uint8_t round,
                                  bool was_ultimate) {
    if (skills == nullptr) return;
    bool crit_pending = true;
    bool chain_ultimate = was_ultimate;
    int guard = 0;
    while (crit_pending && guard < 8 && actor.hp > 0 && !foe.AllDead()) {
      crit_pending = false;
      ++guard;
      for (uint32_t id : collect_passive_ids(actor)) {
        if (id == 0 || id > 0xFFFF) continue;
        const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
        if (def == nullptr) continue;
        if (!def->HasTiming(kSkillTimingMask_OnCrit)) continue;
        if (!def->HasFamily(SkillFamily::kComboChase) &&
            def->primary_family != SkillFamily::kComboChase) {
          continue;
        }
        if (def->HasTiming(kSkillTimingMask_Ultimate) && !chain_ultimate) {
          continue;
        }
        const int max_triggers =
            def->times > 0 ? static_cast<int>(def->times) : 1;
        int& used = on_crit_triggers[{actor.uid, id}];
        if (used >= max_triggers) continue;
        ++used;
        if (def->energy_value > 0) {
          actor.anger = std::min<uint32_t>(
              actor.energy_max + 100,
              actor.anger + static_cast<uint32_t>(def->energy_value));
        }
        const uint32_t ult_id =
            actor.skill_slots[1] != 0
                ? actor.skill_slots[1]
                : (actor.skill_ids.size() > 1 ? actor.skill_ids[1] : 0);
        if (ult_id == 0 || ult_id > 0xFFFF) continue;
        const SkillDef* ult_def =
            skills->Find(static_cast<uint16_t>(ult_id));
        if (ult_def == nullptr) continue;
        const bool extra_crit = roll_action_crit(actor, true);
        const SkillCastModifiers mods = build_cast_modifiers(actor, true);
        const size_t begin = result.log.size();
        SkillCastResult cast =
            CastSkill(*ult_def, actor, own, foe, rng, round, &mods);
        if (cast.cast) {
          for (BattleLogEntry& e : cast.log) {
            if (e.damage > 0 && e.actor == actor.camp) {
              e.critical = extra_crit;
            }
          }
          actor.damage_dealt += cast.total_damage;
          result.log.insert(result.log.end(), cast.log.begin(), cast.log.end());
          run_attacked_counters(actor, own, foe, round, begin,
                                result.log.size());
          process_revives(begin, result.log.size());
          process_deaths(round);
        }
        if (extra_crit && actor.hp > 0 && !foe.AllDead()) {
          crit_pending = true;
          chain_ultimate = true;
          break;
        }
      }
    }
  };

  auto run_round_end_passives = [&](uint8_t round) {
    if (skills == nullptr) return;
    for (size_t camp = 0; camp < 2 && !teams[0].AllDead() &&
                         !teams[1].AllDead();
         ++camp) {
      BattleTeam& own = teams[camp];
      BattleTeam& foe = teams[1 - camp];
      for (size_t i = 0; i < own.count; ++i) {
        BattleActor& actor = own.members[i];
        if (actor.hp == 0) continue;
        for (uint32_t id : collect_passive_ids(actor)) {
          if (id == 0 || id > 0xFFFF) continue;
          const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
          if (def == nullptr) continue;
          if (!def->HasTiming(kSkillTimingMask_RoundEnd)) continue;
          if (def->primary_family != SkillFamily::kEnergy ||
              !def->HasTag(kSkillTagMask_ResourceEqualize)) {
            continue;
          }
          std::vector<BattleActor*> targets;
          for (size_t j = 0; j < foe.count; ++j) {
            if (foe.members[j].hp > 0) targets.push_back(&foe.members[j]);
          }
          if (targets.empty()) continue;
          BattleActor* chosen = targets.front();
          if (targets.size() > 1) {
            std::uniform_int_distribution<size_t> pick(0, targets.size() - 1);
            chosen = targets[pick(rng)];
          }
          uint64_t lowest = std::numeric_limits<uint64_t>::max();
          for (size_t c = 0; c < 2; ++c) {
            for (size_t j = 0; j < teams[c].count; ++j) {
              const BattleActor& m = teams[c].members[j];
              if (m.hp == 0) continue;
              lowest = std::min<uint64_t>(
                  lowest, static_cast<uint64_t>(m.hp) + m.anger);
            }
          }
          if (lowest == std::numeric_limits<uint64_t>::max()) continue;
          const uint64_t current =
              static_cast<uint64_t>(chosen->hp) + chosen->anger;
          if (current > lowest) {
            uint64_t excess = current - lowest;
            const uint32_t anger_drop = static_cast<uint32_t>(
                std::min<uint64_t>(chosen->anger, excess));
            chosen->anger -= anger_drop;
            excess -= anger_drop;
            if (excess > 0) {
              const uint64_t hp_drop =
                  std::min<uint64_t>(chosen->hp, excess);
              chosen->hp -= static_cast<uint32_t>(hp_drop);
              BattleLogEntry entry;
              entry.round = round;
              entry.actor = actor.camp;
              entry.damage = static_cast<uint32_t>(hp_drop);
              entry.hp_left = chosen->hp;
              entry.target_slot = chosen->slot;
              entry.action_id = 51;
              entry.flags = static_cast<uint16_t>(
                  chosen->hp == 0 ? 0x0030 : 0x0020);
              entry.lethal = chosen->hp == 0;
              entry.actor_slot = actor.slot;
              entry.skill_id = static_cast<uint16_t>(def->id);
              result.log.push_back(entry);
            }
          } else if (current < lowest) {
            uint64_t add = lowest - current;
            const uint64_t anger_cap =
                static_cast<uint64_t>(chosen->energy_max) + 100;
            const uint64_t anger_room =
                anger_cap > chosen->anger ? anger_cap - chosen->anger : 0;
            const uint64_t add_anger = std::min(add, anger_room);
            chosen->anger += static_cast<uint32_t>(add_anger);
            add -= add_anger;
            if (add > 0) {
              const uint64_t hp_room =
                  chosen->max_hp > chosen->hp ? chosen->max_hp - chosen->hp : 0;
              const uint64_t add_hp = std::min(add, hp_room);
              if (add_hp > 0) {
                chosen->hp += static_cast<uint32_t>(add_hp);
                BattleLogEntry entry;
                entry.round = round;
                entry.actor = actor.camp;
                entry.hp_left = chosen->hp;
                entry.target_slot = chosen->slot;
                entry.heal = add_hp;
                entry.actor_slot = actor.slot;
                entry.skill_id = static_cast<uint16_t>(def->id);
                result.log.push_back(entry);
              }
            }
          }
        }
      }
    }
  };

  auto apply_charge_aftermath = [&](BattleActor& caster, BattleTeam& foe,
                                    const SkillDef& def, size_t log_begin,
                                    size_t log_end) {
    if (!def.HasTag(kSkillTagMask_Dot) &&
        !def.HasTag(kSkillTagMask_AntiRevive)) {
      return;
    }
    std::vector<int8_t> hit_slots;
    for (size_t idx = log_begin; idx < log_end && idx < result.log.size();
         ++idx) {
      const BattleLogEntry& entry = result.log[idx];
      if (entry.actor != caster.camp || entry.target_slot == 0) continue;
      if (entry.skill_id != def.id) continue;
      bool already = false;
      for (int8_t slot : hit_slots) {
        if (slot == entry.target_slot) already = true;
      }
      if (!already) hit_slots.push_back(entry.target_slot);
    }
    for (int8_t slot : hit_slots) {
      for (size_t i = 0; i < foe.count; ++i) {
        BattleActor& target = foe.members[i];
        if (target.slot != slot) continue;
        if (def.HasTag(kSkillTagMask_AntiRevive)) {
          target.revive_blocked = true;
        }
        if (target.hp == 0 || !def.HasTag(kSkillTagMask_Dot) ||
            def.percent2_bp <= 0) {
          continue;
        }
        BattleBuff* existing = nullptr;
        for (BattleBuff& buff : target.buffs) {
          if (buff.buff_id == def.id && buff.is_debuff) {
            existing = &buff;
            break;
          }
        }
        if (existing == nullptr) {
          BattleBuff burn;
          burn.buff_id = def.id;
          burn.is_debuff = true;
          burn.is_permanent = true;
          burn.turns_left = 0;
          burn.dot_energy_percent_per_turn = def.percent2_bp / 100;
          burn.stacks = 1;
          burn.max_stacks = 1;
          target.buffs.push_back(burn);
        } else {
          existing->is_permanent = true;
          existing->turns_left = 0;
          existing->dot_energy_percent_per_turn = def.percent2_bp / 100;
        }
      }
    }
  };

  auto run_awake_post_action = [&](BattleActor& actor, BattleTeam& own,
                                   BattleTeam& foe, uint8_t round,
                                   size_t log_begin, size_t log_end) {
    if (skills == nullptr || actor.hp == 0) return;
    auto last_hit_target = [&]() -> BattleActor* {
      for (size_t idx = log_end; idx > log_begin; --idx) {
        const BattleLogEntry& entry = result.log[idx - 1];
        if (entry.actor != actor.camp || entry.damage == 0) continue;
        for (size_t i = 0; i < foe.count; ++i) {
          if (foe.members[i].hp > 0 &&
              foe.members[i].slot == entry.target_slot) {
            return &foe.members[i];
          }
        }
      }
      return foe.FirstAlive();
    };
    auto push_heal = [&](BattleActor& target, uint64_t amount,
                         uint16_t skill_id) {
      if (amount == 0 || target.hp == 0) return;
      const uint64_t room =
          target.max_hp > target.hp ? target.max_hp - target.hp : 0;
      const uint64_t healed = std::min(amount, room);
      if (healed == 0) return;
      target.hp += static_cast<uint32_t>(healed);
      BattleLogEntry heal_log;
      heal_log.round = round;
      heal_log.actor = actor.camp;
      heal_log.hp_left = target.hp;
      heal_log.target_slot = target.slot;
      heal_log.actor_slot = actor.slot;
      heal_log.heal = healed;
      heal_log.skill_id = skill_id;
      result.log.push_back(heal_log);
    };
    for (uint16_t awake_id : actor.awake_skill_ids) {
      if (actor.hp == 0 || foe.AllDead()) break;
      if (awake_id == 0) continue;
      const SkillDef* def = skills->FindAwake(awake_id);
      if (def == nullptr || !def->HasSource(SkillSource::kAwake)) continue;
      if (!def->HasTiming(kSkillTimingMask_Ultimate) &&
          !def->HasTiming(kSkillTimingMask_AfterUltimate)) {
        continue;
      }
      if (def->primary_family == SkillFamily::kControl) {
        BattleActor* target = last_hit_target();
        int32_t control_chance = def->percent_bp;
        if (target != nullptr && target->hp != 0 &&
            ControlResistBp(*target, true) > 0) {
          control_chance =
              ScaleControlChanceBp(control_chance, *target, true);
        }
        if (!roll_chance(control_chance)) continue;
        if (target == nullptr || target->hp == 0) continue;
        if (target->control_immune ||
            DivineDomainBlocksSkillEffect(*target, actor)) {
          continue;
        }
        const uint32_t buff_id = AwakeSkillBuffId(awake_id);
        BattleBuff* existing = nullptr;
        for (BattleBuff& buff : target->buffs) {
          if (buff.buff_id == buff_id && buff.is_debuff) {
            existing = &buff;
            break;
          }
        }
        const uint8_t turns = static_cast<uint8_t>(
            std::max<int>(1, std::min<int>(99, def->duration)));
        if (existing == nullptr) {
          BattleBuff stun;
          stun.buff_id = buff_id;
          stun.is_debuff = true;
          stun.is_stun = true;
          stun.turns_left = turns;
          target->buffs.push_back(stun);
        } else {
          existing->is_stun = true;
          existing->turns_left = std::max(existing->turns_left, turns);
        }
        continue;
      }
      if (def->primary_family == SkillFamily::kShield) {
        if (!roll_chance(def->percent_bp)) continue;
        const int32_t reduction = def->percent2_bp / 100;
        if (reduction <= 0) continue;
        const uint32_t buff_id = AwakeSkillBuffId(awake_id);
        actor.buffs.erase(
            std::remove_if(actor.buffs.begin(), actor.buffs.end(),
                           [&](const BattleBuff& buff) {
                             return buff.buff_id == buff_id;
                           }),
            actor.buffs.end());
        BattleBuff buff;
        buff.buff_id = buff_id;
        buff.is_debuff = false;
        buff.is_permanent = false;
        buff.turns_left = static_cast<uint8_t>(
            std::max<int>(1, std::min<int>(99, def->duration)));
        buff.damage_taken_percent = -reduction;
        buff.stacks = 1;
        buff.max_stacks = 1;
        actor.buffs.push_back(buff);
        continue;
      }
      if (def->primary_family == SkillFamily::kHeal) {
        if (!roll_chance(def->percent_bp)) continue;
        const int32_t heal_bp =
            def->percent2_bp > 0 ? def->percent2_bp : def->ratio_bp;
        if (heal_bp <= 0) continue;
        std::vector<BattleActor*> targets;
        const bool all_allies =
            def->HasTag(kSkillTagMask_TargetAll) ||
            def->HasTag(kSkillTagMask_TeamEffect) ||
            def->HasTag(kSkillTagMask_TargetAlly) ||
            def->target_shape == SkillTargetShape::kAoe;
        if (all_allies) {
          for (size_t i = 0; i < own.count; ++i) {
            if (own.members[i].hp > 0) targets.push_back(&own.members[i]);
          }
        } else if (actor.hp > 0) {
          targets.push_back(&actor);
        }
        for (BattleActor* target : targets) {
          uint64_t amount = std::max<uint64_t>(
              1, static_cast<uint64_t>(target->max_hp) *
                     static_cast<uint64_t>(heal_bp) / 10000);
          int32_t heal_mod = 0;
          for (const BattleBuff& buff : target->buffs) {
            heal_mod += buff.heal_taken_percent *
                        std::max<int32_t>(1, buff.stacks);
          }
          if (heal_mod != 0) {
            const int64_t factor = 100 + static_cast<int64_t>(heal_mod);
            amount = factor <= 0
                         ? 0
                         : static_cast<uint64_t>(
                               static_cast<__uint128_t>(amount) *
                               static_cast<uint64_t>(factor) / 100);
          }
          push_heal(*target, amount, awake_id);
        }
        continue;
      }
      if (def->primary_family == SkillFamily::kTrigger) {
        if (def->times > 0) {
          if (!roll_chance(def->percent_bp)) continue;
          const int hits =
              std::max(1, std::min(15, static_cast<int>(def->times)));
          for (int h = 0; h < hits && actor.hp > 0 && !foe.AllDead(); ++h) {
            BattleActor* target = foe.FirstAlive();
            if (target == nullptr) break;
            const size_t begin = result.log.size();
            basic_attack(actor, *target, awake_id, false, round, &foe, false);
            process_revives(begin, result.log.size());
            process_deaths(round);
          }
        } else {
          if (!roll_chance(def->percent_bp)) continue;
          BattleActor* target = last_hit_target();
          if (target == nullptr || target->hp == 0) continue;
          uint64_t base_damage = 0;
          for (size_t idx = log_begin;
               idx < log_end && idx < result.log.size(); ++idx) {
            const BattleLogEntry& entry = result.log[idx];
            if (entry.actor == actor.camp && entry.damage > 0 &&
                entry.target_slot == target->slot) {
              base_damage += entry.damage;
            }
          }
          if (base_damage == 0) continue;
          const int32_t pct_bp =
              def->percent2_bp > 0 ? def->percent2_bp : def->ratio_bp;
          if (pct_bp <= 0) continue;
          const uint64_t raw = std::max<uint64_t>(
              1, static_cast<uint64_t>(
                     static_cast<__uint128_t>(base_damage) *
                     static_cast<uint64_t>(pct_bp) / 10000));
          const StatsResolver::DamageResult applied =
              resolver.ApplyDamage(*target, raw);
          if (applied.hp_loss > 0 || applied.shield_absorbed > 0) {
            BattleLogEntry burst;
            burst.round = round;
            burst.actor = actor.camp;
            burst.damage = static_cast<uint32_t>(applied.hp_loss);
            burst.hp_left = target->hp;
            burst.target_slot = target->slot;
            burst.action_id = 51;
            burst.flags = static_cast<uint16_t>(
                applied.lethal ? 0x0030 : 0x0020);
            burst.lethal = applied.lethal;
            burst.actor_slot = actor.slot;
            burst.skill_id = awake_id;
            result.log.push_back(burst);
            actor.damage_dealt += applied.hp_loss;
            ApplyLinkCascade(*target, foe, own, applied.hp_loss, round,
                             result.log);
            process_deaths(round);
          }
        }
        continue;
      }
      if (def->primary_family == SkillFamily::kStatBuff &&
          def->HasTag(kSkillTagMask_Dot) &&
          def->HasCondition(kSkillConditionMask_Crit) &&
          def->percent_bp > 0 && def->duration > 0) {
        bool action_critical = false;
        for (size_t idx = log_begin;
             idx < log_end && idx < result.log.size(); ++idx) {
          const BattleLogEntry& entry = result.log[idx];
          if (entry.actor == actor.camp && entry.critical) {
            action_critical = true;
            break;
          }
        }
        if (!action_critical) continue;
        std::map<int8_t, uint64_t> damage_by_slot;
        for (size_t idx = log_begin;
             idx < log_end && idx < result.log.size(); ++idx) {
          const BattleLogEntry& entry = result.log[idx];
          if (entry.actor != actor.camp || entry.damage == 0) continue;
          damage_by_slot[entry.target_slot] += entry.damage;
        }
        const uint32_t buff_id = AwakeSkillBuffId(awake_id);
        const uint8_t turns = static_cast<uint8_t>(
            std::max<int>(1, std::min<int>(99, def->duration)));
        for (const auto& [slot, damage] : damage_by_slot) {
          if (damage == 0) continue;
          BattleActor* target = nullptr;
          for (size_t i = 0; i < foe.count; ++i) {
            if (foe.members[i].hp > 0 && foe.members[i].slot == slot) {
              target = &foe.members[i];
              break;
            }
          }
          if (target == nullptr) continue;
          BattleBuff* existing = nullptr;
          for (BattleBuff& buff : target->buffs) {
            if (buff.buff_id == buff_id && buff.is_debuff) {
              existing = &buff;
              break;
            }
          }
          if (existing == nullptr) {
            BattleBuff bleed;
            bleed.buff_id = buff_id;
            bleed.is_debuff = true;
            bleed.is_permanent = false;
            bleed.turns_left = turns;
            bleed.dot_attack_percent_per_stack = def->percent_bp / 100;
            bleed.source_attack = damage;
            bleed.source_slot = actor.slot;
            bleed.source_uid = actor.uid;
            bleed.stacks = 1;
            bleed.max_stacks = 1;
            target->buffs.push_back(bleed);
          } else {
            existing->turns_left = std::max(existing->turns_left, turns);
            existing->dot_attack_percent_per_stack = def->percent_bp / 100;
            existing->source_attack = damage;
            existing->source_slot = actor.slot;
            existing->source_uid = actor.uid;
          }
        }
        continue;
      }
    }
  };

  auto run_medal_ultimate_followups = [&](BattleActor& attacker,
                                          BattleTeam& own_team,
                                          BattleTeam& foe_team, uint8_t round,
                                          size_t log_begin, size_t log_end) {
    if (skills == nullptr || attacker.hp == 0) return;
    for (uint16_t medal_id : attacker.medal_skill_ids) {
      if (attacker.hp == 0 || foe_team.AllDead()) break;
      const SkillDef* def = skills->FindMedalSkill(medal_id);
      if (def == nullptr) continue;
      if (medal_id == 43010 || medal_id == 43014 || medal_id == 43018 ||
          medal_id == 43028) {
        // Low-voice / magic blessing: grant a random living ally a timed
        // damage-reduction buff, or (43028) a one-shot 30% HP shield.
        std::vector<BattleActor*> allies;
        for (size_t i = 0; i < own_team.count; ++i) {
          if (own_team.members[i].hp > 0) allies.push_back(&own_team.members[i]);
        }
        if (allies.empty()) continue;
        BattleActor* target = allies.front();
        if (allies.size() > 1) {
          std::uniform_int_distribution<size_t> pick(0, allies.size() - 1);
          target = allies[pick(rng)];
        }
        target->buffs.erase(
            std::remove_if(target->buffs.begin(), target->buffs.end(),
                           [&](const BattleBuff& buff) {
                             return buff.buff_id == def->id;
                           }),
            target->buffs.end());
        BattleBuff buff;
        buff.buff_id = def->id;
        buff.is_debuff = false;
        buff.is_permanent = false;
        buff.turns_left = static_cast<uint8_t>(
            std::max<int>(1, std::min<int>(99, def->duration)));
        if (medal_id == 43028) {
          buff.shield_percent = def->percent_bp / 100;
          buff.shield_charges = 1;
        } else {
          buff.damage_taken_percent = -(def->percent_bp / 100);
        }
        target->buffs.push_back(buff);
      } else if (medal_id == 43012 || medal_id == 43016 || medal_id == 43020) {
        // 秒杀 series: chance-based execution on the ultimate's victim.
        if (!roll_chance(def->percent_bp)) continue;
        BattleActor* victim = nullptr;
        for (size_t idx = log_end; idx > log_begin; --idx) {
          const BattleLogEntry& entry = result.log[idx - 1];
          if (entry.actor != attacker.camp || entry.damage == 0) continue;
          for (size_t i = 0; i < foe_team.count; ++i) {
            if (foe_team.members[i].hp > 0 &&
                foe_team.members[i].slot == entry.target_slot) {
              victim = &foe_team.members[i];
              break;
            }
          }
          if (victim != nullptr) break;
        }
        if (victim == nullptr) victim = foe_team.FirstAlive();
        if (victim == nullptr || victim->hp == 0) continue;
        const uint32_t old_hp = victim->hp;
        victim->revive_blocked = true;
        victim->hp = 0;
        BattleLogEntry kill_log;
        kill_log.round = round;
        kill_log.actor = attacker.camp;
        kill_log.damage = old_hp;
        kill_log.hp_left = 0;
        kill_log.target_slot = victim->slot;
        kill_log.action_id = 51;
        kill_log.flags = 0x0030;
        kill_log.lethal = true;
        kill_log.actor_slot = attacker.slot;
        kill_log.skill_id = medal_id;
        result.log.push_back(kill_log);
        process_deaths(round);
      } else if (medal_id == 43015 || medal_id == 43019) {
        // 旋风连攻: after ultimate, 3/5 random basic attacks without anger.
        const int hits = medal_id == 43015 ? 3 : 5;
        std::vector<BattleActor*> alive;
        for (size_t i = 0; i < foe_team.count; ++i) {
          if (foe_team.members[i].hp > 0) alive.push_back(&foe_team.members[i]);
        }
        for (int h = 0; h < hits && attacker.hp > 0 && !alive.empty(); ++h) {
          size_t idx = 0;
          if (alive.size() > 1) {
            std::uniform_int_distribution<size_t> pick(0, alive.size() - 1);
            idx = pick(rng);
          }
          BattleActor* target = alive[idx];
          if (target->hp == 0) {
            alive.erase(alive.begin() + static_cast<long>(idx));
            continue;
          }
          basic_attack(attacker, *target, medal_id, false, round, &foe_team,
                       false);
          alive.clear();
          for (size_t i = 0; i < foe_team.count; ++i) {
            if (foe_team.members[i].hp > 0) alive.push_back(&foe_team.members[i]);
          }
        }
        process_deaths(round);
      }
    }
  };

  auto execute_skill_action = [&](BattleActor& attacker, BattleTeam& own_team,
                                  BattleTeam& foe_team, uint8_t round,
                                  const SkillDef& def, bool use_ultimate,
                                  bool charged_release) {
    if (try_interrupt_medal_attack(&foe_team)) return true;
    if (use_ultimate) {
      run_pre_ultimate_passives(attacker, own_team, foe_team, round);
    }
    if (attacker.hp == 0 || foe_team.AllDead()) return false;
    SkillDef cast_def = def;
    if (charged_release) {
      cast_def.family_mask = kSkillFamilyMask_DamageSingle |
                             kSkillFamilyMask_DamageAoe |
                             kSkillFamilyMask_MultiHit;
    }
    if (cast_def.id == 38011 || cast_def.id == 38016 ||
        cast_def.id == 38018) {
      // 究极之光 aliases: the text classifier over-matches their "日月状态"
      // and "对单个目标造成300%" wording as stat buffs; only the 300%
      // single-target damage primitive is part of this skill.
      cast_def.family_mask = kSkillFamilyMask_DamageSingle;
    }
    SkillCastModifiers modifiers = build_cast_modifiers(attacker, use_ultimate);
    modifiers.ignore_invulnerability_vs_divine =
        attacker.action_ignore_invulnerability;
    if (charged_release) {
      modifiers.ignore_mitigation = true;
      modifiers.anti_revive = def.HasTag(kSkillTagMask_AntiRevive);
    }
    const bool action_critical = roll_action_crit(attacker, use_ultimate);
    const size_t action_log_begin = result.log.size();
    std::vector<std::pair<BattleActor*, bool>> revive_snapshot;
    if (has_medal_skill_id(attacker, 43023)) {
      for (size_t i = 0; i < foe_team.count; ++i) {
        BattleActor& target = foe_team.members[i];
        if (target.hp == 0) continue;
        revive_snapshot.push_back({&target, target.revive_blocked});
        target.revive_blocked = true;
      }
    }
    SkillCastResult cast = CastSkill(cast_def, attacker, own_team, foe_team,
                                     rng, round, &modifiers);
    for (const auto& entry : revive_snapshot) {
      if (entry.first->hp > 0) entry.first->revive_blocked = entry.second;
    }
    if (!cast.cast) return false;
    if (action_critical) {
      for (BattleLogEntry& e : cast.log) {
        if (e.damage > 0 && e.actor == attacker.camp) {
          e.critical = true;
        }
      }
    }
    attacker.damage_dealt += cast.total_damage;
    result.log.insert(result.log.end(), cast.log.begin(), cast.log.end());
    const size_t action_log_end = result.log.size();
    if (use_ultimate && !charged_release) {
      apply_life_link_marks(attacker, foe_team, action_log_begin,
                            action_log_end);
    }
    if (charged_release) {
      apply_charge_aftermath(attacker, foe_team, def, action_log_begin,
                             action_log_end);
    }
    run_attacked_counters(attacker, own_team, foe_team, round,
                          action_log_begin, action_log_end);
    process_revives(action_log_begin, result.log.size());
    process_deaths(round);
    if (use_ultimate) {
      attacker.anger = 0;
    } else {
      attacker.anger = std::min<uint32_t>(attacker.energy_max + 100,
                                          attacker.anger + 50);
    }
    if (!foe_team.AllDead() && attacker.hp > 0) {
      run_post_action_passives(attacker, own_team, foe_team, round,
                               use_ultimate, action_log_begin,
                               action_log_end);
      if (use_ultimate && attacker.hp > 0 && !foe_team.AllDead()) {
        run_medal_ultimate_followups(attacker, own_team, foe_team, round,
                                     action_log_begin, action_log_end);
      }
      if (use_ultimate && attacker.hp > 0 && !foe_team.AllDead()) {
        run_awake_post_action(attacker, own_team, foe_team, round,
                              action_log_begin, action_log_end);
      }
      if (action_critical && attacker.hp > 0 && !foe_team.AllDead()) {
        run_on_crit_passives(attacker, own_team, foe_team, round,
                             use_ultimate);
      }
    }
    return true;
  };

  struct TurnEntry {
    BattleActor* actor;
    uint64_t speed;
  };

  constexpr uint8_t kMaxRounds = 30;
  for (uint8_t round = 1; round <= kMaxRounds; ++round) {
    result.rounds = round;
    // 1001 愈战愈勇: after the first round, gain one +10% damage stack per
    // round (max 4) so each round hits 10% harder than the previous one.
    if (skills != nullptr && round > 1) {
      const SkillDef* fury = skills->Find(1001);
      const int32_t per_stack = fury == nullptr ? 10 : fury->percent_bp / 100;
      const uint8_t max_stacks = fury == nullptr
                                     ? 4
                                     : static_cast<uint8_t>(
                                           std::max<int>(1, std::min<int>(99, fury->times)));
      if (per_stack > 0) {
        for (size_t camp = 0; camp < 2; ++camp) {
          for (size_t i = 0; i < teams[camp].count; ++i) {
            BattleActor& actor = teams[camp].members[i];
            if (actor.hp == 0 || !has_passive_id_any(actor, 1001)) continue;
            BattleBuff* fury_buff = nullptr;
            for (BattleBuff& buff : actor.buffs) {
              if (buff.buff_id == 1001 && !buff.is_debuff) {
                fury_buff = &buff;
                break;
              }
            }
            if (fury_buff == nullptr) {
              BattleBuff created;
              created.buff_id = 1001;
              created.is_debuff = false;
              created.is_permanent = true;
              created.stacks = 0;
              actor.buffs.push_back(created);
              fury_buff = &actor.buffs.back();
            }
            if (fury_buff->stacks < max_stacks) ++fury_buff->stacks;
            fury_buff->damage_dealt_percent = per_stack;
          }
        }
      }
    }
    // 37259 月之誓约: round 1 starts in full moon, then toggles every round.
    for (size_t camp = 0; camp < 2; ++camp) {
      for (size_t i = 0; i < teams[camp].count; ++i) {
        teams[camp].members[i].lunar_protect = false;
      }
    }
    for (size_t camp = 0; camp < 2; ++camp) {
      for (size_t i = 0; i < teams[camp].count; ++i) {
        BattleActor& owner = teams[camp].members[i];
        if (!owner.lunar_stance || owner.hp == 0) continue;
        if (round > 1) owner.lunar_phase = owner.lunar_phase == 0 ? 1 : 0;
        if (owner.lunar_phase == 0) {
          std::vector<BattleActor*> candidates;
          for (size_t j = 0; j < teams[camp].count; ++j) {
            BattleActor& ally = teams[camp].members[j];
            if (&ally == &owner || ally.hp == 0) continue;
            candidates.push_back(&ally);
          }
          if (!candidates.empty()) {
            std::uniform_int_distribution<size_t> pick(0,
                                                       candidates.size() - 1);
            candidates[pick(rng)]->lunar_protect = true;
          }
        }
      }
    }
    // 38014/38015: moon form protects self + 2 allies; moon->day toggles every
    // round after round 1 and switching heals every blessed unit by 5% max HP.
    for (size_t camp = 0; camp < 2; ++camp) {
      for (size_t i = 0; i < teams[camp].count; ++i) {
        BattleActor& owner = teams[camp].members[i];
        if (!owner.necrozma_stance || owner.hp == 0) continue;
        if (round > 1 && owner.necrozma_day) {
          owner.necrozma_form = owner.necrozma_form == 0 ? 1 : 0;
          uint64_t heal_amount =
              static_cast<uint64_t>(owner.max_hp) * 500 / 10000;
          if (heal_amount == 0) heal_amount = 1;
          for (size_t j = 0; j < teams[camp].count; ++j) {
            BattleActor& ally = teams[camp].members[j];
            if (!ally.necrozma_blessed || ally.hp == 0) continue;
            const uint64_t room =
                ally.max_hp > ally.hp ? ally.max_hp - ally.hp : 0;
            const uint64_t healed = std::min(heal_amount, room);
            if (healed == 0) continue;
            ally.hp += static_cast<uint32_t>(healed);
            BattleLogEntry heal_log;
            heal_log.round = round;
            heal_log.actor = static_cast<uint8_t>(camp);
            heal_log.hp_left = ally.hp;
            heal_log.target_slot = ally.slot;
            heal_log.heal = healed;
            heal_log.actor_slot = owner.slot;
            heal_log.skill_id = 38014;
            result.log.push_back(heal_log);
          }
        }
      }
    }
    if (skills != nullptr) {
      // Round-start dispels (37081/47078): execute only the dispel primitive
      // and skip weather/state-gated awakenings (37058/47057).
      for (size_t camp = 0; camp < 2; ++camp) {
        for (size_t i = 0; i < teams[camp].count; ++i) {
          BattleActor& actor = teams[camp].members[i];
          if (actor.hp == 0) continue;
          for (uint32_t id : collect_passive_ids(actor)) {
            if (id == 0 || id > 0xFFFF) continue;
            const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
            if (def == nullptr) continue;
            if (def->primary_family != SkillFamily::kDispel ||
                !def->HasTiming(kSkillTimingMask_RoundStart) ||
                def->HasCondition(kSkillConditionMask_Weather |
                                  kSkillConditionMask_State)) {
              continue;
            }
            SkillDef filtered = *def;
            filtered.family_mask = kSkillFamilyMask_Dispel;
            CastSkill(filtered, actor, teams[camp], teams[1 - camp], rng,
                      round);
          }
        }
      }
      for (size_t camp = 0; camp < 2; ++camp) {
        ApplyTalentBattlePassives(*skills, teams[camp], teams[1 - camp],
                                  TalentPassivePhase::kRoundStart, round,
                                  &result.log);
      }
    }
    for (size_t camp = 0; camp < 2; ++camp) {
      BattleTeam& own = teams[camp];
      BattleTeam& foe = teams[1 - camp];
      const BattleActor* slow_source = nullptr;
      for (size_t i = 0; i < own.count; ++i) {
        const BattleActor& actor = own.members[i];
        if (actor.hp > 0 && actor.trainer_round_slow_points > 0 &&
            actor.trainer_round_slow_targets > 0) {
          slow_source = &actor;
          break;
        }
      }
      if (slow_source == nullptr) continue;
      std::vector<BattleActor*> targets;
      for (size_t i = 0; i < foe.count; ++i) {
        if (foe.members[i].hp > 0) targets.push_back(&foe.members[i]);
      }
      ApplyTrainerRoundSlow(*slow_source, targets, rng);
    }
    std::vector<TurnEntry> order;
    for (size_t camp = 0; camp < 2; ++camp) {
      for (size_t i = 0; i < teams[camp].count; ++i) {
        BattleActor& actor = teams[camp].members[i];
        if (actor.hp == 0) continue;
        order.push_back(TurnEntry{&actor, resolver.Resolve(actor).speed});
      }
    }
    std::sort(order.begin(), order.end(), [](const TurnEntry& a, const TurnEntry& b) {
      if (a.speed != b.speed) return a.speed > b.speed;
      if (a.actor->camp != b.actor->camp) return a.actor->camp < b.actor->camp;
      if (a.actor->slot != b.actor->slot) return a.actor->slot < b.actor->slot;
      return a.actor->uid < b.actor->uid;
    });

    bool acted = false;
    bool skipped = false;
    for (const TurnEntry& entry : order) {
      BattleActor& attacker = *entry.actor;
      if (attacker.hp == 0) continue;
      struct ActionFlagReset {
        BattleActor* actor;
        ~ActionFlagReset() { actor->action_ignore_invulnerability = false; }
      } action_flag_reset{&attacker};
      attacker.action_ignore_invulnerability = false;
      BattleTeam& own_team = teams[attacker.camp];
      BattleTeam& foe_team = teams[1 - attacker.camp];
      if (own_team.AllDead() || foe_team.AllDead()) break;
      if (has_stun(attacker)) {
        consume_stun_turn(attacker);
        skipped = true;
        continue;
      }
      if (attacker.repair_left > 0) {
        skipped = true;
        continue;
      }
      if (attacker.lunar_stance && attacker.lunar_phase == 0) {
        skipped = true;
        continue;
      }
      {
        // Stacking pre-action marks (38064): tick from a snapshot so damage
        // application cannot invalidate buff iteration.
        struct MarkTick {
          uint32_t buff_id = 0;
          uint64_t source_attack = 0;
          int32_t percent_per_stack = 0;
          uint8_t stacks = 1;
          int8_t source_slot = 0;
        };
        std::vector<MarkTick> marks;
        for (const BattleBuff& buff : attacker.buffs) {
          if (buff.mark_attack_percent_per_stack <= 0) continue;
          MarkTick tick;
          tick.buff_id = buff.buff_id;
          tick.source_attack = buff.source_attack;
          tick.percent_per_stack = buff.mark_attack_percent_per_stack;
          tick.stacks = static_cast<uint8_t>(std::max<int32_t>(1, buff.stacks));
          tick.source_slot = buff.source_slot;
          marks.push_back(tick);
        }
        for (const MarkTick& mark : marks) {
          if (attacker.hp == 0) break;
          uint64_t raw = static_cast<uint64_t>(mark.source_attack) *
                         static_cast<uint64_t>(mark.percent_per_stack) / 100 *
                         static_cast<uint64_t>(mark.stacks);
          if (raw == 0) raw = 1;
          const StatsResolver::DamageResult applied =
              resolver.ApplyDamage(attacker, raw);
          if (applied.hp_loss == 0) continue;
          BattleLogEntry log_entry;
          log_entry.round = round;
          log_entry.actor = static_cast<uint8_t>(1 - attacker.camp);
          log_entry.damage = static_cast<uint32_t>(applied.hp_loss);
          log_entry.hp_left = attacker.hp;
          log_entry.target_slot = attacker.slot;
          log_entry.action_id = 51;
          log_entry.flags = static_cast<uint16_t>(
              applied.lethal ? 0x0030 : 0x0020);
          log_entry.lethal = applied.lethal;
          log_entry.actor_slot = mark.source_slot;
          log_entry.skill_id = static_cast<uint16_t>(mark.buff_id);
          result.log.push_back(log_entry);
          for (size_t i = 0; i < foe_team.count; ++i) {
            if (foe_team.members[i].slot == mark.source_slot &&
                foe_team.members[i].hp > 0) {
              foe_team.members[i].damage_dealt += applied.hp_loss;
              break;
            }
          }
          ApplyLinkCascade(attacker, own_team, foe_team, applied.hp_loss,
                           round, result.log);
        }
        if (attacker.hp == 0) {
          process_deaths(round);
          acted = true;
          if (own_team.AllDead() || foe_team.AllDead()) break;
          continue;
        }
      }
      if (has_curse(attacker)) {
        std::vector<BattleActor*> own_targets;
        for (size_t i = 0; i < own_team.count; ++i) {
          BattleActor* ally = &own_team.members[i];
          if (ally == &attacker || ally->hp == 0) continue;
          own_targets.push_back(ally);
        }
        if (!own_targets.empty()) {
          std::uniform_int_distribution<size_t> pick(0,
                                                     own_targets.size() - 1);
          BattleActor* victim = own_targets[pick(rng)];
          const size_t log_begin = result.log.size();
          basic_attack(attacker, *victim, 0, false, round, &own_team, false);
          process_revives(log_begin, result.log.size());
          process_deaths(round);
          acted = true;
          if (own_team.AllDead() || foe_team.AllDead()) break;
          continue;
        }
      }
      // 38074 炼炎加持: each action has a 5% chance to ignore invulnerability,
      // effective only against 神宠 targets. Do not consume RNG when no living
      // divine enemy is present so non-divine battles stay deterministic.
      if (skills != nullptr && attacker.hp > 0 && !foe_team.AllDead() &&
          has_passive_id_any(attacker, 38074)) {
        bool has_divine_foe = false;
        for (size_t i = 0; i < foe_team.count; ++i) {
          if (foe_team.members[i].hp > 0 && foe_team.members[i].is_divine) {
            has_divine_foe = true;
            break;
          }
        }
        if (has_divine_foe) {
          std::uniform_int_distribution<int> dist(0, 9999);
          attacker.action_ignore_invulnerability = dist(rng) < 500;
        }
      }
      bool handled_by_skill = false;
      bool turn_action_done = false;
      if (skills != nullptr && attacker.hp > 0 && !foe_team.AllDead()) {
        uint16_t duel_skill_id = 0;
        int hits_each = 0;
        for (uint32_t id : collect_passive_ids(attacker)) {
          if (id == 0 || id > 0xFFFF) continue;
          const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
          if (def == nullptr) continue;
          if (def->primary_family != SkillFamily::kComboChase ||
              !def->HasTiming(kSkillTimingMask_NormalAttack) ||
              !def->HasCondition(kSkillConditionMask_Round) ||
              def->times <= 0) {
            continue;
          }
          duel_skill_id = static_cast<uint16_t>(id);
          hits_each = std::max(1, std::min(15, static_cast<int>(def->times)));
          break;
        }
        if (duel_skill_id != 0) {
          bool chain_duel = false;
          for (uint32_t id : collect_passive_ids(attacker)) {
            if (id == 37142 || id == 47139) chain_duel = true;
          }
          run_duel_sequence(attacker, foe_team, round, duel_skill_id,
                            hits_each, chain_duel);
          handled_by_skill = true;
          acted = true;
        }
      }
      if (!handled_by_skill && attacker.chakra_max > 0 &&
          attacker.chakra_cost_attack > 0) {
        if (attacker.chakra < attacker.chakra_cost_attack) {
          skipped = true;
          continue;
        }
        attacker.chakra -= attacker.chakra_cost_attack;
      }
      if (!handled_by_skill && skills != nullptr) {
        for (uint32_t id : collect_passive_ids(attacker)) {
          if (id == 0 || id > 0xFFFF) continue;
          const SkillDef* def = skills->Find(static_cast<uint16_t>(id));
          if (def == nullptr || !def->HasTiming(kSkillTimingMask_BeforeAction)) {
            continue;
          }
          if ((def->stat_mask & kSkillStatMask_Attack) == 0 ||
              def->multiplier_bp <= 10000) {
            continue;
          }
          if (!roll_chance(trigger_chance_bp(*def))) continue;
          const int32_t boost = def->multiplier_bp / 100 - 100;
          if (boost <= 0) continue;
          attacker.buffs.erase(
              std::remove_if(attacker.buffs.begin(), attacker.buffs.end(),
                             [&](const BattleBuff& buff) {
                               return buff.buff_id == def->id;
                             }),
              attacker.buffs.end());
          BattleBuff buff;
          buff.buff_id = def->id;
          buff.is_debuff = false;
          buff.attack_percent += boost;
          buff.turns_left = 1;
          attacker.buffs.push_back(buff);
        }
      }
      if (!handled_by_skill && skills != nullptr && !has_silence(attacker) &&
          (!attacker.skill_ids.empty() || attacker.skill_slots[0] != 0)) {
        if (attacker.charge_left > 0 && attacker.charge_skill_id != 0) {
          const uint32_t charged_id = attacker.charge_skill_id;
          const SkillDef* charged_def =
              skills->Find(static_cast<uint16_t>(charged_id));
          attacker.charge_left = 0;
          attacker.charge_skill_id = 0;
          if (charged_def != nullptr &&
              ((charged_id != 38016 && charged_id != 38018) ||
               attacker.necrozma_stance || attacker.necrozma_day)) {
            const uint32_t ultimate_id =
                attacker.skill_slots[1] != 0
                    ? attacker.skill_slots[1]
                    : (attacker.skill_ids.size() > 1 ? attacker.skill_ids[1]
                                                     : 0);
            const bool charged_ultimate = charged_id == ultimate_id;
            if (execute_skill_action(attacker, own_team, foe_team, round,
                                     *charged_def, charged_ultimate, true)) {
              handled_by_skill = true;
              acted = true;
              turn_action_done = true;
            }
          }
        } else {
          const uint32_t normal_id =
              attacker.skill_slots[0] != 0 ? attacker.skill_slots[0]
                                           : (attacker.skill_ids.empty() ? 0 : attacker.skill_ids[0]);
          const uint32_t ultimate_id =
              attacker.skill_slots[1] != 0
                  ? attacker.skill_slots[1]
                  : (attacker.skill_ids.size() > 1 ? attacker.skill_ids[1] : 0);
          const bool use_ultimate =
              ultimate_id != 0 && attacker.anger >= 100 && ultimate_id <= 0xFFFF &&
              skills->Find(static_cast<uint16_t>(ultimate_id)) != nullptr;
          const uint32_t chosen_id = use_ultimate ? ultimate_id : normal_id;
          if (chosen_id != 0 && chosen_id <= 0xFFFF) {
            const SkillDef* def = skills->Find(static_cast<uint16_t>(chosen_id));
            const bool light_state_ok =
                (chosen_id != 38016 && chosen_id != 38018) ||
                attacker.necrozma_stance || attacker.necrozma_day;
            if (def != nullptr && light_state_ok) {
              if (chosen_id == 37132 || chosen_id == 47134) {
                const int hits_each = std::max(
                    1, std::min(15, static_cast<int>(def->times)));
                bool chain_duel = false;
                for (uint32_t id : collect_passive_ids(attacker)) {
                  if (id == 37142 || id == 47139) chain_duel = true;
                }
                run_duel_sequence(attacker, foe_team, round, chosen_id,
                                  hits_each, chain_duel);
                if (use_ultimate) attacker.anger = 0;
                handled_by_skill = true;
                acted = true;
                turn_action_done = true;
              } else if (def->HasTag(kSkillTagMask_Charge) && def->charge_turns > 0) {
                attacker.charge_left = static_cast<uint8_t>(std::max<int>(
                    1, std::min<int>(99, def->charge_turns)));
                attacker.charge_skill_id = static_cast<uint16_t>(chosen_id);
                handled_by_skill = true;
                acted = true;
                turn_action_done = true;
              } else if (execute_skill_action(attacker, own_team, foe_team,
                                              round, *def, use_ultimate,
                                              false)) {
                handled_by_skill = true;
                acted = true;
                turn_action_done = true;
              }
            }
          }
        }
      }

      bool basic_action_done = false;
      if (!handled_by_skill) {
        std::vector<BattleActor*> basic_targets;
        if (attacker.lunar_stance && attacker.lunar_phase == 1) {
          for (size_t i = 0; i < foe_team.count; ++i) {
            if (foe_team.members[i].hp > 0) {
              basic_targets.push_back(&foe_team.members[i]);
            }
          }
        } else {
          BattleActor* defender = foe_team.FirstAlive();
          if (defender != nullptr) basic_targets.push_back(defender);
        }
        if (basic_targets.empty()) break;
        const bool action_critical = roll_action_crit(attacker, false);
        const size_t action_log_begin = result.log.size();
        for (BattleActor* defender : basic_targets) {
          if (attacker.hp == 0 || defender == nullptr || defender->hp == 0) {
            continue;
          }
          basic_attack(attacker, *defender, 0, true, round, &foe_team,
                       action_critical);
        }
        const size_t action_log_end = result.log.size();
        run_attacked_counters(attacker, own_team, foe_team, round,
                              action_log_begin, action_log_end);
        process_revives(action_log_begin, result.log.size());
        process_deaths(round);
        acted = true;
        turn_action_done = true;
        basic_action_done = true;
        if (!foe_team.AllDead() && attacker.hp > 0) {
          run_post_action_passives(attacker, own_team, foe_team, round, false,
                                   action_log_begin, action_log_end);
          if (action_critical && attacker.hp > 0 && !foe_team.AllDead()) {
            run_on_crit_passives(attacker, own_team, foe_team, round, false);
          }
        }
      }
      if (turn_action_done && attacker.hp > 0 && !foe_team.AllDead()) {
        int extra_attacks = 0;
        for (const BattleBuff& buff : attacker.buffs) {
          if (buff.attacks_per_turn > 1) {
            extra_attacks = std::max(
                extra_attacks,
                static_cast<int>(buff.attacks_per_turn) - 1);
          }
        }
        for (int extra = 0;
             extra < extra_attacks && attacker.hp > 0 && !foe_team.AllDead();
             ++extra) {
          BattleActor* target = foe_team.FirstAlive();
          if (target == nullptr) break;
          const size_t extra_begin = result.log.size();
          basic_attack(attacker, *target, 0, false, round, &foe_team, false);
          run_attacked_counters(attacker, own_team, foe_team, round,
                                extra_begin, result.log.size());
          process_revives(extra_begin, result.log.size());
          process_deaths(round);
        }
      }
      if (skills != nullptr && turn_action_done && attacker.hp > 0 &&
          !foe_team.AllDead() && has_passive_id_any(attacker, 38073)) {
        run_duel_sequence(attacker, foe_team, round, 38073, 15, false);
        acted = true;
      }
      if (basic_action_done && attacker.hp > 0 && !foe_team.AllDead()) {
        run_necrozma_day_followup(attacker, own_team, foe_team, round);
      }
      if (turn_action_done && attacker.hp > 0 && !foe_team.AllDead()) {
        run_sun_followup(attacker, foe_team, round);
      }
      if (own_team.AllDead() || foe_team.AllDead()) break;
    }
    if (teams[0].AllDead() || teams[1].AllDead()) break;
    if (acted || skipped) {
      // Round-end order: DoT -> HoT -> shield recharge -> buff decrement ->
      // round_end passives.
      apply_round_end_statuses(round);
      run_round_end_passives(round);
      if (skills != nullptr) {
        for (size_t camp = 0; camp < 2; ++camp) {
          ApplyTalentBattlePassives(*skills, teams[camp], teams[1 - camp],
                                    TalentPassivePhase::kRoundEnd, round,
                                    &result.log);
        }
      }
      process_deaths(round);
      advance_special_forms(round);
    }
    if (teams[0].AllDead() || teams[1].AllDead()) break;
    if (!acted && !skipped) break;
  }

  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor == 0) result.player_damage += entry.damage;
  }
  result.win = teams[1].AllDead() && !teams[0].AllDead();
  result.player_hp_left = static_cast<uint32_t>(
      std::min<uint64_t>(teams[0].TotalHp(), std::numeric_limits<uint32_t>::max()));
  result.player_max_hp = static_cast<uint32_t>(
      std::min<uint64_t>(teams[0].TotalMaxHp(), std::numeric_limits<uint32_t>::max()));
  if (result.win) {
    result.exp = reward_exp;
    result.gold = reward_gold;
  } else {
    result.exp = reward_exp / 4;
    result.gold = reward_gold / 4;
  }
  return result;
}

uint8_t BattleStars(const BattleResult& result) {
  if (!result.win || result.player_max_hp == 0) return 0;
  const uint64_t kept = static_cast<uint64_t>(result.player_hp_left) * 100;
  const uint64_t max_hp = result.player_max_hp;
  if (kept >= max_hp * 80) return 3;
  if (kept >= max_hp * 40) return 2;
  return 1;
}

}  // namespace pkq
