#include "pkq/battle.hpp"

#include <algorithm>
#include <random>

namespace pkq {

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
  return actor;
}

BattleActor MakeEnemy(const Catalog& catalog, const StageProto& stage) {
  // The chapter's first dungeon names the spirit it spawns; chapters without a
  // dungeon row keep the old starter encounter so older saves still work.
  const uint32_t type_id = stage.enemy_type_id != 0 ? stage.enemy_type_id : 5020;
  const uint16_t level = stage.enemy_type_id != 0
                             ? stage.enemy_level
                             : static_cast<uint16_t>(std::max<uint32_t>(1, stage.need_level));
  if (const GerProto* proto = catalog.FindGer(type_id)) return MakeActor(*proto, level);
  BattleActor fallback;
  fallback.name = "野生精灵";
  fallback.level = level;
  fallback.max_hp = 200 + 40 * level;
  fallback.hp = fallback.max_hp;
  fallback.attack = 40 + 8 * level;
  fallback.speed = fallback.attack;
  return fallback;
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
    const uint32_t base = std::max<uint32_t>(1, attacker.attack / 2);
    const uint32_t spread = std::max<uint32_t>(1, attacker.attack / 4);
    std::uniform_int_distribution<uint32_t> roll(0, spread);
    const uint32_t mitigation = defender.max_hp / 40;
    // Signed on purpose: a low-attack enemy (chapter 1 spawns attack 13) has
    // base + spread below the defender's mitigation, and the unsigned wrap
    // turned that into a 4-billion hit that one-shot the player.
    const int64_t raw = static_cast<int64_t>(base) + static_cast<int64_t>(roll(rng)) -
                        static_cast<int64_t>(mitigation);
    return raw <= 0 ? 1u : static_cast<uint32_t>(raw);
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

uint8_t BattleStars(const BattleResult& result) {
  if (!result.win || result.player_max_hp == 0) return 0;
  const uint64_t kept = static_cast<uint64_t>(result.player_hp_left) * 100;
  const uint64_t max_hp = result.player_max_hp;
  if (kept >= max_hp * 80) return 3;
  if (kept >= max_hp * 40) return 2;
  return 1;
}

}  // namespace pkq
