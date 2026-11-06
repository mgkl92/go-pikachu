// Static game data loaded from the client's decoded tables.
#ifndef PKQ_CATALOG_HPP_
#define PKQ_CATALOG_HPP_

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace pkq {

struct GerProto {
  uint32_t type_id = 0;
  std::string name;
  uint8_t star = 0;
  uint32_t attack = 0;
  uint32_t hp = 0;
};

struct StageProto {
  uint32_t id = 0;
  uint32_t number = 0;
  std::string name;
  uint32_t need_level = 1;
  uint16_t type = 0;        // chapterlist `type`: 0 = normal, 1 = elite
  uint16_t need_pass = 0;   // chapterlist `activeneedpass`: chapter that unlocks this
  uint32_t reward_exp = 0;
  uint32_t reward_gold = 0;
  // First dungeon of the chapter (xml/chapter/chapter_<id>). The MVP fights one
  // dungeon per chapter; `dungeon_icon` is the `general` type id it spawns and
  // `dungeon_level` is the enemy's level. 0 = no dungeon row, MakeEnemy falls
  // back to the old starter encounter.
  uint32_t enemy_type_id = 0;
  uint16_t enemy_level = 1;
};

// Level curve used by the MVP: exp_to_next(L) = 16 * L^1.85, capped at level 50.
// The original table (`general_exp`) goes to level 600 with a 15-trillion total
// and is unusable for a self-hosted server (see UPGRADE_COST.md).
inline constexpr uint32_t kMaxLevel = 50;

uint32_t ExpToNext(uint32_t level);
uint32_t TotalExpToLevel(uint32_t level);

class Catalog {
 public:
  // `decoded_dir` is the directory produced by the .xb extraction, e.g.
  // ~/pi-cwd/20261023/pkq/reverse/work/decoded_xb, so files live at <dir>/xml/general.
  bool LoadFrom(const std::string& decoded_dir);

  [[nodiscard]] const GerProto* FindGer(uint32_t type_id) const;
  [[nodiscard]] const StageProto* FindStage(uint32_t id) const;
  [[nodiscard]] const std::vector<StageProto>& stages() const { return stages_; }
  [[nodiscard]] size_t ger_count() const { return gers_.size(); }

  // First N stages, ordered by their table order, for the initial progression.
  [[nodiscard]] const StageProto* StageByIndex(size_t index) const;

 private:
  std::unordered_map<uint32_t, GerProto> gers_;
  std::vector<StageProto> stages_;
  std::unordered_map<uint32_t, size_t> stage_index_;
};

}  // namespace pkq

#endif  // PKQ_CATALOG_HPP_
