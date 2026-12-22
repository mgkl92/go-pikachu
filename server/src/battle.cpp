#include "pkq/battle.hpp"

#include <algorithm>
#include <limits>
#include <random>
#include <utility>

namespace pkq {
namespace {

uint64_t DamageFromRoll(uint64_t attack, uint64_t defender_max_hp, uint64_t roll,
                        int32_t damage_taken_percent) {
  const uint64_t base = std::max<uint64_t>(1, attack / 2);
  const uint64_t mitigation = defender_max_hp / 40;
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

uint64_t RollSpread(std::mt19937_64* rng, uint64_t attack) {
  const uint64_t spread = std::max<uint64_t>(1, attack / 4);
  std::uniform_int_distribution<uint64_t> roll(0, spread);
  return roll(*rng);
}

}  // namespace

uint32_t ScaleStat(uint32_t base, uint16_t level) {
  if (level <= 1) return base;
  return base + static_cast<uint32_t>(static_cast<uint64_t>(base) * 8 * (level - 1) / 100);
}

BattleActor MakeActor(const GerProto& proto, uint16_t level) {
  BattleActor actor;
  actor.type_id = proto.type_id;
  actor.name = proto.name;
  actor.level = level;
  actor.max_hp = ScaleStat(proto.hp, level);
  actor.hp = actor.max_hp;
  actor.attack = ScaleStat(proto.attack, level);
  // Speed is derived from attack so the client table's SpeedGrow is not needed.
  actor.speed = actor.attack;
  actor.camp = 0;
  actor.slot = 1;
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
  int32_t speed_percent = 0;
  int32_t damage_taken_percent = 0;
  for (const BattleBuff& buff : actor.buffs) {
    const int32_t stacks = std::max<int32_t>(1, buff.stacks);
    attack_percent += buff.attack_percent * stacks;
    speed_percent += buff.speed_percent * stacks;
    damage_taken_percent += buff.damage_taken_percent * stacks;
  }
  stats.attack = ScaleByPercent(stats.attack, attack_percent);
  stats.speed = ScaleByPercent(stats.speed, speed_percent);
  stats.damage_taken_percent = damage_taken_percent;
  if (stats.hp > stats.max_hp) stats.hp = stats.max_hp;
  return stats;
}

StatsResolver::DamageResult StatsResolver::ApplyDamage(BattleActor& target,
                                                      uint64_t raw) const {
  DamageResult result;
  if (raw == 0) return result;
  const BattleStats stats = Resolve(target);
  uint64_t remaining = ScaleByPercent(raw, stats.damage_taken_percent);
  uint64_t absorbed = 0;
  for (BattleBuff& buff : target.buffs) {
    if (buff.shield_percent <= 0 || buff.shield_charges == 0) continue;
    const int32_t percent =
        std::max<int32_t>(0, std::min<int32_t>(100, buff.shield_percent));
    const uint64_t absorb = remaining * static_cast<uint64_t>(percent) / 100;
    remaining -= absorb;
    absorbed += absorb;
    --buff.shield_charges;
  }
  target.buffs.erase(
      std::remove_if(target.buffs.begin(), target.buffs.end(),
                     [](const BattleBuff& buff) {
                       return buff.shield_percent > 0 && buff.shield_charges == 0;
                     }),
      target.buffs.end());
  const uint64_t hp_loss = std::min<uint64_t>(remaining, target.hp);
  target.hp -= static_cast<uint32_t>(hp_loss);
  result.hp_loss = hp_loss;
  result.shield_absorbed = absorbed;
  result.dealt_damage = hp_loss + absorbed;
  result.lethal = hp_loss > 0 && target.hp == 0;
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

  const bool player_first = self.speed >= foe.speed;
  auto damage_of = [&rng](const BattleActor& attacker, const BattleActor& defender) {
    const uint32_t spread = std::max<uint32_t>(1, attacker.attack / 4);
    std::uniform_int_distribution<uint32_t> roll(0, spread);
    const uint64_t roll_value = roll(rng);
    return static_cast<uint32_t>(
        DamageFromRoll(attacker.attack, defender.max_hp, roll_value, 0));
  };

  for (uint8_t round = 1; round <= 20; ++round) {
    result.rounds = round;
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
    if (self.hp == 0 || foe.hp == 0) break;
  }

  result.win = foe.hp == 0 && self.hp > 0;
  result.player_hp_left = self.hp;
  result.player_max_hp = self.max_hp;
  if (result.win) {
    result.exp = reward_exp;
    result.gold = reward_gold;
  } else {
    result.exp = reward_exp / 4;
    result.gold = reward_gold / 4;
  }
  return result;
}

BattleResult ResolveTeamBattle(const BattleTeam& player, const BattleTeam& enemy,
                               uint64_t seed, uint32_t reward_exp, uint32_t reward_gold) {
  BattleResult result;
  result.seed = seed;
  BattleTeam teams[2] = {player, enemy};
  teams[0].camp = 0;
  teams[1].camp = 1;
  for (size_t camp = 0; camp < 2; ++camp) {
    for (size_t i = 0; i < teams[camp].count; ++i) {
      teams[camp].members[i].camp = static_cast<uint8_t>(camp);
      teams[camp].members[i].damage_dealt = 0;
    }
  }
  std::mt19937_64 rng(seed);
  StatsResolver resolver;

  struct TurnEntry {
    BattleActor* actor;
    uint64_t speed;
  };

  constexpr uint8_t kMaxRounds = 30;
  for (uint8_t round = 1; round <= kMaxRounds; ++round) {
    result.rounds = round;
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
    for (const TurnEntry& entry : order) {
      BattleActor& attacker = *entry.actor;
      if (attacker.hp == 0) continue;
      BattleTeam& own_team = teams[attacker.camp];
      BattleTeam& foe_team = teams[1 - attacker.camp];
      BattleActor* defender = foe_team.FirstAlive();
      if (defender == nullptr) break;
      const BattleStats attacker_stats = resolver.Resolve(attacker);
      const BattleStats defender_stats = resolver.Resolve(*defender);
      const uint64_t roll = RollSpread(&rng, attacker_stats.attack);
      const uint64_t raw_damage = DamageFromRoll(
          attacker_stats.attack, defender_stats.max_hp, roll, 0);
      const StatsResolver::DamageResult applied =
          resolver.ApplyDamage(*defender, raw_damage);
      const uint64_t damage = applied.hp_loss;
      attacker.damage_dealt += damage;
      BattleLogEntry log_entry;
      log_entry.round = round;
      log_entry.actor = attacker.camp;
      log_entry.damage = static_cast<uint32_t>(damage);
      log_entry.hp_left = defender->hp;
      log_entry.target_slot = defender->slot;
      log_entry.action_id = 21;
      log_entry.lethal = defender->hp == 0;
      log_entry.actor_slot = attacker.slot;
      result.log.push_back(log_entry);
      acted = true;
      if (own_team.AllDead() || foe_team.AllDead()) break;
    }
    if (teams[0].AllDead() || teams[1].AllDead()) break;
    if (!acted) break;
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
