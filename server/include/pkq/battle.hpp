// Deterministic, seeded battle resolution. The server is authoritative: the
// client only sends "challenge stage N" and receives the resulting log.
#ifndef PKQ_BATTLE_HPP_
#define PKQ_BATTLE_HPP_

#include <cstdint>
#include <string>
#include <vector>

#include "pkq/catalog.hpp"
#include "pkq/domain.hpp"

namespace pkq {

struct BattleActor {
  uint32_t type_id = 0;
  std::string name;
  uint16_t level = 1;
  uint32_t max_hp = 0;
  uint32_t hp = 0;
  uint32_t attack = 0;
  uint32_t speed = 0;
};

struct BattleLogEntry {
  uint8_t round = 0;
  uint8_t actor = 0;   // 0 = player, 1 = enemy
  uint32_t damage = 0;
  uint32_t hp_left = 0;
};

struct BattleResult {
  bool win = false;
  uint64_t seed = 0;
  uint32_t exp = 0;
  uint32_t gold = 0;
  std::vector<BattleLogEntry> log;
};

// Scales a base stat by level (8% of base per level above 1).
uint32_t ScaleStat(uint32_t base, uint16_t level);

BattleActor MakeActor(const GerProto& proto, uint16_t level);
BattleActor MakeEnemy(const Catalog& catalog, const StageProto& stage);

// Deterministic for a given (player, enemy, seed).
BattleResult ResolveBattle(const BattleActor& player, const BattleActor& enemy,
                           uint64_t seed, uint32_t reward_exp, uint32_t reward_gold);

}  // namespace pkq

#endif  // PKQ_BATTLE_HPP_
