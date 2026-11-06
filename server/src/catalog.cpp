#include "pkq/catalog.hpp"

#include <algorithm>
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
      stages_.push_back(std::move(stage));
    }
  }

  // Each chapter file lists its dungeons. The chapter page, cs_battle_info and
  // cs_battle_challenge all work with these ids, and the dungeon's own
  // activeneedpass is the chain: chapter 1002's first dungeon (30011) needs
  // 30002, the last dungeon of 1001. Evidence that `dungeon_icon` is a
  // `general` type id: of the 967 dungeon rows under chapters 1001-1100, 953
  // have a `general` row with that id whose gername equals the dungeon Name
  // (the other 14 are truncated names such as "猛毒瓦斯1" vs "猛毒瓦斯").
  size_t dungeon_count = 0;
  for (const StageProto& stage : stages_) {
    const std::string text =
        ReadFile(decoded_dir + "/xml/chapter/chapter_" + std::to_string(stage.id));
    if (text.empty()) continue;
    for (const XmlRow& row : ParseXmlRows(text, "Dungeon")) {
      DungeonProto dungeon;
      dungeon.id = ToU32(row.Get("ID"));
      if (dungeon.id == 0) continue;
      dungeon.chapter_id = stage.id;
      dungeon.number = ToU32(row.Get("Number"));
      if (const std::string* name = row.Get("Name")) dungeon.name = *name;
      dungeon.need_pass = ToU32(row.Get("activeneedpass"));
      dungeon.energy_cost = std::max<uint32_t>(1, ToU32(row.Get("costenergy")));
      dungeon.reward_exp = ToU32(row.Get("exprole"));
      dungeon.reward_gold = ToU32(row.Get("coin"));
      dungeon.enemy_type_id = ToU32(row.Get("dungeon_icon"));
      dungeon.enemy_level =
          static_cast<uint16_t>(std::max<uint32_t>(1, ToU32(row.Get("dungeon_level"))));
      dungeon.max_times = static_cast<uint16_t>(ToU32(row.Get("maxtimes")));
      dungeon_index_[dungeon.id] = dungeons_.size();
      chapter_dungeons_[stage.id].push_back(dungeon.id);
      dungeons_.push_back(std::move(dungeon));
      ++dungeon_count;
    }
  }

  for (size_t i = 0; i < stages_.size(); ++i) stage_index_[stages_[i].id] = i;
  std::printf("[catalog] %zu spirits, %zu chapters, %zu dungeons\n", gers_.size(),
              stages_.size(), dungeon_count);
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

const DungeonProto* Catalog::FindDungeon(uint32_t id) const {
  const auto it = dungeon_index_.find(id);
  return it == dungeon_index_.end() ? nullptr : &dungeons_[it->second];
}

const std::vector<uint32_t>& Catalog::DungeonsOfChapter(uint32_t chapter_id) const {
  static const std::vector<uint32_t> kEmpty;
  const auto it = chapter_dungeons_.find(chapter_id);
  return it == chapter_dungeons_.end() ? kEmpty : it->second;
}

const StageProto* Catalog::StageByIndex(size_t index) const {
  return index < stages_.size() ? &stages_[index] : nullptr;
}

}  // namespace pkq
