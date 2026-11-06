#include "pkq/catalog.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "pkq/tables.hpp"

namespace pkq {
namespace {

std::string ReadFile(const std::string& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) return {};
  std::ostringstream buffer;
  buffer << input.rdbuf();
  return buffer.str();
}

uint32_t ToU32(const std::string* text) {
  if (text == nullptr || text->empty()) return 0;
  return static_cast<uint32_t>(std::strtoul(text->c_str(), nullptr, 10));
}

}  // namespace

uint32_t ExpToNext(uint32_t level) {
  // 16 * L^1.85, matching the rescaled curve documented in UPGRADE_COST.md.
  return static_cast<uint32_t>(std::llround(16.0 * std::pow(static_cast<double>(level), 1.85)));
}

uint32_t TotalExpToLevel(uint32_t level) {
  uint32_t total = 0;
  for (uint32_t l = 1; l < level && l < kMaxLevel; ++l) total += ExpToNext(l);
  return total;
}

bool Catalog::LoadFrom(const std::string& decoded_dir) {
  const std::string general = ReadFile(decoded_dir + "/xml/general");
  if (general.empty()) {
    std::fprintf(stderr, "[catalog] cannot read %s/xml/general\n", decoded_dir.c_str());
    return false;
  }
  for (const XmlRow& row : ParseXmlRows(general, "general")) {
    GerProto proto;
    proto.type_id = ToU32(row.Get("gertypeid"));
    if (proto.type_id == 0) continue;
    if (const std::string* name = row.Get("gername")) proto.name = *name;
    proto.star = static_cast<uint8_t>(ToU32(row.Get("gestar")));
    proto.attack = ToU32(row.Get("gerAttack"));
    proto.hp = ToU32(row.Get("gerHpMax"));
    gers_[proto.type_id] = std::move(proto);
  }

  const std::string chapters = ReadFile(decoded_dir + "/xml/chapter/chapterlist");
  if (!chapters.empty()) {
    for (const XmlRow& row : ParseXmlRows(chapters, "chapter")) {
      StageProto stage;
      stage.id = ToU32(row.Get("id"));
      if (stage.id == 0) continue;
      stage.number = ToU32(row.Get("number"));
      if (const std::string* name = row.Get("name")) stage.name = *name;
      stage.need_level = ToU32(row.Get("activeneedlevel"));
      stage.type = static_cast<uint16_t>(ToU32(row.Get("type")));
      stage.need_pass = static_cast<uint16_t>(ToU32(row.Get("activeneedpass")));
      // Reward scale is a design choice for the MVP; the client tables only
      // carry chapter-level reward ids, not per-battle exp/gold.
      stage.reward_exp = 500 * (stage.number == 0 ? 1 : stage.number);
      stage.reward_gold = 1000 * (stage.number == 0 ? 1 : stage.number);
      stages_.push_back(std::move(stage));
    }
  }

  // Each chapter file lists its dungeons; the MVP fights the first one, so take
  // the spawn from there instead of reusing the player's own starter. Evidence
  // that `dungeon_icon` is a `general` type id: of the 967 dungeon rows under
  // chapters 1001-1100, 953 have a `general` row with that id whose gername
  // equals the dungeon Name (the other 14 are truncated names such as
  // "猛毒瓦斯1" vs "猛毒瓦斯"). `dungeon_level` is the enemy level.
  size_t spawns = 0;
  for (StageProto& stage : stages_) {
    const std::string dungeons =
        ReadFile(decoded_dir + "/xml/chapter/chapter_" + std::to_string(stage.id));
    if (dungeons.empty()) continue;
    const std::vector<XmlRow> rows = ParseXmlRows(dungeons, "Dungeon");
    if (rows.empty()) continue;
    stage.enemy_type_id = ToU32(rows.front().Get("dungeon_icon"));
    const uint32_t level = ToU32(rows.front().Get("dungeon_level"));
    stage.enemy_level = static_cast<uint16_t>(level == 0 ? 1 : level);
    if (stage.enemy_type_id != 0) ++spawns;
  }

  for (size_t i = 0; i < stages_.size(); ++i) stage_index_[stages_[i].id] = i;
  std::printf("[catalog] %zu spirits, %zu stages, %zu with a dungeon spawn\n", gers_.size(),
              stages_.size(), spawns);
  return !gers_.empty();
}

const GerProto* Catalog::FindGer(uint32_t type_id) const {
  const auto it = gers_.find(type_id);
  return it == gers_.end() ? nullptr : &it->second;
}

const StageProto* Catalog::FindStage(uint32_t id) const {
  const auto it = stage_index_.find(id);
  return it == stage_index_.end() ? nullptr : &stages_[it->second];
}

const StageProto* Catalog::StageByIndex(size_t index) const {
  return index < stages_.size() ? &stages_[index] : nullptr;
}

}  // namespace pkq
