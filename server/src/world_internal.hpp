// Internal helpers shared between the World translation units. Not part of the
// public pkq API; keep declarations here narrow and implementation in
// world_shared.cpp.
#ifndef PKQ_SRC_WORLD_INTERNAL_HPP_
#define PKQ_SRC_WORLD_INTERNAL_HPP_

#include <array>
#include <cstdint>
#include <random>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "pkq/battle.hpp"
#include "pkq/world.hpp"

namespace pkq {

// What one reward list paid out, in the shape p_reward_info2 needs.
struct GrantedRewards {
  uint32_t coin = 0;   // 20007, also added to role.gold
  uint32_t gold = 0;   // 20008, also added to role.diamond
  uint32_t badge = 0;  // 20006, also added to role.badge
  uint32_t medal = 0;  // 20041, also added to role.pvp_point
  std::vector<const RewardEntry*> items;
  // Item ids whose stack this grant *created*. They have to go out as sc_item_new
  // (0x2975); everything else already exists in the client's bag and must go out
  // as sc_item_update (0x2976), because 0x2975 appends the ItemData to the bag
  // array again and getItemEntityCount would then count it twice.
  std::vector<uint32_t> new_items;
  // Indices into role.gers of spirits this grant appended. Spawned spirits are
  // announced with sc_ger_new_list (0x28ea) so the bag count/list refreshes
  // immediately instead of waiting for the next cs_ger_info.
  std::vector<size_t> new_ger_indices;
};

// One row of the 跨服排行 (cs_gerBook_rank 0x5AA4) and of the 限时榜
// (cs_gerBook_timeLimitRank 0x5AB8).
struct GerBookRankRow {
  int64_t role_id = 0;
  const Role* role = nullptr;
  std::vector<const HandbookRowProto*> rows;  // owned rows, by 图册 id

  [[nodiscard]] uint32_t score() const {
    return static_cast<uint32_t>(rows.size());
  }
  [[nodiscard]] uint16_t showcase_ger() const {
    return rows.empty() ? 0 : rows.front()->ger_id;
  }
};

// Snapshot used when a spirit is acquired: owned (ger_id, rank) rows plus the
// per-department 闪光能力 levels before the acquisition.
struct GerBookOwnedState {
  std::unordered_set<uint32_t> rows;
  std::array<uint16_t, 9> dept_counts{};
  std::array<uint8_t, 9> dept_levels{};
};

// 宝典已读行 key = (ger_id << 16) | rank. 0x5AA3 / 0x5AAE use the same key.
inline uint32_t HandbookRowKey(uint16_t ger_id, uint16_t rank) {
  return (static_cast<uint32_t>(ger_id) << 16) | rank;
}

GrantedRewards GrantRewards(Role* role, const std::vector<RewardEntry>& entries);
void WriteRewardValue(SerBuffer* out, const RewardEntry& entry);
uint32_t ItemTotal(const Role& role, uint32_t item_id);
void WriteRewardInfo(SerBuffer* out, uint32_t coin, uint32_t role_exp,
                     uint32_t ger_exp, uint32_t gold, uint32_t reputation,
                     const std::vector<std::pair<uint32_t, uint32_t>>& items,
                     const std::vector<std::pair<uint32_t, uint32_t>>& gers = {});
void WriteMailRecord(const Mail& mail, SerBuffer* out);
const Ger* FirstFieldedGer(const Role& role);
GerBookRankRow GerBookRankOf(const Role& role, const Catalog& catalog);
uint64_t FightPowerOf(const Catalog& catalog, const Role& role);
GerBookOwnedState CaptureGerBookOwnedState(const Role& role,
                                           const Catalog& catalog);
uint32_t LocalDay(int64_t now);
void WriteStructDatas(SerBuffer* out, const BattleActor& player,
                      const BattleActor& enemy, const BattleResult& result,
                      uint64_t enemy_damage_total, uint64_t enemy_max_hp,
                      bool win);
void WriteTeamStructDatas(SerBuffer* out, const BattleTeam& player,
                          const BattleTeam& enemy, const BattleResult& result);
BattleTeam MakePlayerTeam(const Catalog& catalog, const Role& role);
BattleTeam MakeFreeFightEnemyTeam(const Catalog& catalog, const Role& role);
BattleTeam MakeRivalTeam(
    const Catalog& catalog,
    const std::vector<std::pair<uint32_t, uint16_t>>& gers);
BattleTeam MakeEnemyTeam(const BattleActor& enemy);
bool UseTeamBattle(const BattleTeam& player, const BattleTeam& enemy);
uint16_t KarosBattlesLeft(const Role::KarosState& state);
void WriteKarosRankRow(uint32_t role_id, const std::string& name,
                       uint16_t level, uint32_t score, uint32_t rank,
                       SerBuffer* out);
Ger* FindGerById(Role* role, uint64_t uid);
uint64_t CombineNextSeed(Role* role, uint64_t serial);
uint64_t CombinePick(std::mt19937_64& rng, size_t size);
uint32_t TalentSpentPoints(const Role& role);

}  // namespace pkq

#endif  // PKQ_SRC_WORLD_INTERNAL_HPP_
