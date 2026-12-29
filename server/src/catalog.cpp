#include "pkq/catalog.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string_view>
#include <unordered_set>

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

int32_t ToI32(const std::string* text) {
  if (text == nullptr || text->empty()) return 0;
  return static_cast<int32_t>(std::strtol(text->c_str(), nullptr, 10));
}

float ToFloat(const std::string* text) {
  if (text == nullptr || text->empty()) return 0.0f;
  return std::strtof(text->c_str(), nullptr);
}

double ToDouble(const std::string* text) {
  if (text == nullptr || text->empty()) return 0.0;
  return std::strtod(text->c_str(), nullptr);
}

uint32_t FirstU32InText(const std::string& text) {
  size_t pos = 0;
  while (pos < text.size() &&
         std::isdigit(static_cast<unsigned char>(text[pos])) == 0) {
    ++pos;
  }
  if (pos == text.size()) return 0;
  uint32_t value = 0;
  while (pos < text.size() &&
         std::isdigit(static_cast<unsigned char>(text[pos])) != 0) {
    value = value * 10 + static_cast<uint32_t>(text[pos] - '0');
    ++pos;
  }
  return value;
}

// Recover the p_medal_task row fields that the reward page renders. The client
// formats `80821000 + type` (special-casing type 1 with need/10 and type 4 with
// the first list item's template name), and the handbook's `condition` column
// is the matching human-readable target, e.g. item 43001 "在战斗中打出888万的
// 伤害" -> type 17 ("战斗过程中造成%d万的伤害") with need 888.
void FillMedalTaskFields(MedalHandbookProto* proto) {
  const std::string& condition = proto->condition;
  if (condition.empty()) return;
  proto->task_need = FirstU32InText(condition);
  if (proto->task_need == 0) return;
  if (condition.find("在战斗中打出") != std::string::npos) {
    proto->task_type =
        condition.find("亿") != std::string::npos ? 21 : 17;
  } else if (condition.find("修行之地") != std::string::npos) {
    proto->task_type = 16;
  } else if (condition.find("大冒险") != std::string::npos) {
    proto->task_type = 8;
  } else if (condition.find("友谊比拼") != std::string::npos) {
    proto->task_type =
        condition.find("团队") != std::string::npos ? 19 : 18;
  } else if (condition.find("钓鱼活动") != std::string::npos) {
    proto->task_type = 5;
  } else if (condition.find("圣堂复刻") != std::string::npos) {
    proto->task_type = 4;
    if (condition.find("超究极球") != std::string::npos) {
      proto->task_item = 21517;  // 复刻.超究极球
    } else if (condition.find("究极球") != std::string::npos) {
      proto->task_item = 21514;  // 复刻.究极球
    } else if (condition.find("梦境球") != std::string::npos) {
      proto->task_item = 21518;  // 复刻.梦境球
    }
  } else if (condition.find("累计充值") != std::string::npos) {
    proto->task_type = 20;
  } else if (condition.find("糖豆活动") != std::string::npos) {
    proto->task_type = 2;
  } else if (condition.find("捕捉") != std::string::npos) {
    proto->task_type = 7;
  } else if (condition.find("时空要塞") != std::string::npos) {
    proto->task_type = 6;
  } else if (condition.find("宝可梦消消乐") != std::string::npos) {
    proto->task_type = 11;
  } else if (condition.find("排位赛") != std::string::npos) {
    proto->task_type = 13;
  } else if (condition.find("世界BOSS") != std::string::npos) {
    proto->task_type = 12;
  }
  // "活动获得" rows (43027..43030) have no template text and are not task rows.
  if (proto->task_type == 0) proto->task_need = 0;
}

// `car_ger/car_ger_17183.pvr.ccz` and `car_ger_17183.pvr.ccz` are the same
// picture, so the index is keyed by the basename without the texture suffix.
std::string CardImageKey(std::string_view image) {
  const size_t slash = image.find_last_of('/');
  if (slash != std::string_view::npos) image.remove_prefix(slash + 1);
  constexpr std::string_view kSuffix = ".pvr.ccz";
  if (image.size() > kSuffix.size() && image.substr(image.size() - kSuffix.size()) == kSuffix) {
    image.remove_suffix(kSuffix.size());
  }
  return std::string(image);
}

// Numeric value of `name="123"` inside one raw tag. The tables write
// `rewardid= "10101"` (space before the quote), so the search starts after the
// attribute name and skips to the first quote.
uint32_t AttrU32(const std::string& tag, const std::string& name) {
  const size_t at = tag.find(name);
  if (at == std::string::npos) return 0;
  const size_t quote = tag.find('"', at + name.size());
  if (quote == std::string::npos) return 0;
  const size_t end = tag.find('"', quote + 1);
  if (end == std::string::npos) return 0;
  const std::string value = tag.substr(quote + 1, end - quote - 1);
  return static_cast<uint32_t>(std::strtoul(value.c_str(), nullptr, 10));
}

double AttrDouble(const std::string& tag, const std::string& name, double fallback) {
  const size_t at = tag.find(name);
  if (at == std::string::npos) return fallback;
  const size_t quote = tag.find('"', at + name.size());
  if (quote == std::string::npos) return fallback;
  const size_t end = tag.find('"', quote + 1);
  if (end == std::string::npos) return fallback;
  const std::string value = tag.substr(quote + 1, end - quote - 1);
  if (value.empty()) return fallback;
  return std::strtod(value.c_str(), nullptr);
}

}  // namespace

Catalog::ItemEnhanceQuote Catalog::ItemEnhanceCost(
    uint32_t item_id, uint16_t type, uint8_t star, uint16_t current_level,
    bool trainer) const {
  const bool pink = IsPinkEquip(item_id);
  const bool special_type =
      type == 61 || type == 62 || (type >= 108 && type <= 111);
  const std::unordered_map<uint16_t, uint32_t>* table = nullptr;
  if (trainer) {
    table = pink ? &enhance_pink_trainer_level_costs_
                 : &enhance_trainer_level_costs_;
  } else if (special_type) {
    table = pink ? &accelerate_consume_pink_costs_
                 : &accelerate_consume_costs_;
  } else {
    table = pink ? &enhance_level_costs_pink_ : &enhance_level_costs_;
  }
  const auto base_it = table->find(current_level);
  if (base_it == table->end() || base_it->second == 0) return {};
  // PM_NodeEquipmentTrainRoleItemUpdate::onRefreshCost returns the trainer
  // table value unchanged and pays currency 3. The spirit path additionally
  // scales it by itemtype.EnhanceCostRatio, enhance_star_ratio and (for types
  // 61/62/108..111) bg_speed_equip.levelrate.
  if (trainer) {
    return ItemEnhanceQuote{base_it->second, 3};
  }
  const auto type_it = item_type_enhance_ratios_.find(type);
  const auto star_it = enhance_star_ratios_.find(star);
  if (type_it == item_type_enhance_ratios_.end() ||
      star_it == enhance_star_ratios_.end()) {
    return {};
  }
  const uint8_t currency = special_type ? 3 : 2;
  // Match ItemManager::getEnhanceItemCostByUID @0x1da64c0: each ratio is an
  // integer percent stored in a float and the final product is truncated to
  // int. Keeping the float operations also preserves its precision loss for
  // the large level-600 costs.
  const float level_cost = static_cast<float>(base_it->second);
  const float type_ratio =
      static_cast<float>(static_cast<double>(type_it->second) / 100.0);
  const float star_ratio =
      static_cast<float>(static_cast<double>(star_it->second) / 100.0);
  const float level_rate =
      special_type
          ? static_cast<float>(static_cast<double>(ItemLevelRate(item_id)) / 100.0)
          : 1.0f;
  const float result = type_ratio * level_cost * star_ratio * level_rate;
  if (!(result > 0.0f)) return {};
  return ItemEnhanceQuote{
      static_cast<uint32_t>(static_cast<int32_t>(result)), currency};
}

bool Catalog::ItemInRandomCategory(uint16_t type, uint8_t category) const {
  // Mirrors the client candidate pickers for the seven `RandomCombine`
  // sections (NSGameHelper get*ItemsFromItemManagerByStar):
  //  2 装备: every item type except speed (61/62) and energy (108..111);
  //  3 训练师装备: old trainer gear 47..55 (types 112..114 are filtered out);
  //  4 加速装备: types 61/62;
  //  5 专属装备: subdivisions 101..104;
  //  6 训练师新装备: ItemManager 0x1e8, types 112..114;
  //  7 能量装备: subdivisions 108..111.
  switch (category) {
    case 2:
      return type != 61 && type != 62 && !(type >= 108 && type <= 111);
    case 3:
      return type >= 47 && type <= 55;
    case 4:
      return type == 61 || type == 62;
    case 5:
      return type >= 101 && type <= 104;
    case 6:
      return type >= 112 && type <= 114;
    case 7:
      return type >= 108 && type <= 111;
    default:
      return false;
  }
}

std::vector<uint32_t> Catalog::RandomCombineItemCandidates(uint8_t category,
                                                            uint8_t star) const {
  std::vector<uint32_t> out;
  if (category < 2 || category > 7) return out;
  for (const auto& [id, proto] : items_) {
    if (proto.star == star && ItemInRandomCategory(proto.type, category)) out.push_back(id);
  }
  std::sort(out.begin(), out.end());
  return out;
}

std::vector<uint16_t> Catalog::RandomCombineGerCandidates(uint8_t star) const {
  std::vector<uint16_t> out;
  if (star == 0) return out;
  for (const auto& [id, proto] : gers_) {
    if (proto.star == star && proto.enchant_type != 0) {
      out.push_back(static_cast<uint16_t>(id));
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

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
  // The general rows carry a nested `<Atrributes>` block that ParseXmlRows cannot
  // see (it only reads the open tag), so split the file into one block per spirit
  // first and parse both the row and its attributes out of that block.
  size_t general_pos = 0;
  while ((general_pos = general.find("<general", general_pos)) != std::string::npos) {
    const size_t after = general_pos + 8;
    if (after < general.size() && general[after] != ' ' && general[after] != '\t' &&
        general[after] != '\r' && general[after] != '\n' && general[after] != '>' &&
        general[after] != '/') {
      general_pos = after;
      continue;
    }
    const size_t open_end = general.find('>', general_pos);
    if (open_end == std::string::npos) break;
    const size_t close = general.find("</general>", open_end);
    const size_t block_end = close == std::string::npos ? general.size() : close + 10;
    const std::string_view block(general.data() + general_pos, block_end - general_pos);
    general_pos = block_end;
    const std::vector<XmlRow> rows = ParseXmlRows(block, "general");
    if (rows.empty()) continue;
    const XmlRow& row = rows.front();
    GerProto proto;
    proto.type_id = ToU32(row.Get("gertypeid"));
    if (proto.type_id == 0) continue;
    if (const std::string* name = row.Get("gername")) proto.name = *name;
    proto.star = static_cast<uint8_t>(ToU32(row.Get("gestar")));
    proto.spconst = static_cast<uint16_t>(ToU32(row.Get("spconst")));
    proto.rank_god1 = static_cast<uint16_t>(ToU32(row.Get("rankgod1")));
    proto.rank_saint1 = static_cast<uint16_t>(ToU32(row.Get("ranksaint1")));
    proto.importance = static_cast<uint16_t>(ToU32(row.Get("gerimportance")));
    proto.is_light = ToU32(row.Get("islight")) != 0;
    proto.is_physics = ToU32(row.Get("IsPhy")) != 0;
    proto.enchant_type = static_cast<uint8_t>(ToU32(row.Get("enchantType")));
    proto.attack = ToU32(row.Get("gerAttack"));
    proto.hp = ToU32(row.Get("gerHpMax"));
    for (const XmlRow& attribute : ParseXmlRows(block, "Attribute")) {
      const uint32_t type = ToU32(attribute.Get("Type"));
      if (type == 0 || type > 255) continue;
      proto.attributes[static_cast<uint8_t>(type)] = ToU32(attribute.Get("Value"));
    }
    // Parse `<skills><skillN skillID="..."/>` without running ParseXmlRows 13
    // times per spirit (2387 rows x 13 would be needlessly costly).
    size_t skill_pos = 0;
    while ((skill_pos = block.find("<skill", skill_pos)) != std::string_view::npos) {
      size_t digit_start = skill_pos + 6;
      size_t digit_end = digit_start;
      while (digit_end < block.size() &&
             std::isdigit(static_cast<unsigned char>(block[digit_end])) != 0) {
        ++digit_end;
      }
      if (digit_end == digit_start) {
        skill_pos = digit_start;
        continue;
      }
      const std::string slot_text(block.substr(digit_start, digit_end - digit_start));
      const int slot = std::atoi(slot_text.c_str());
      const size_t tag_end = block.find('>', skill_pos);
      if (tag_end == std::string_view::npos) break;
      const uint32_t skill_id = AttrU32(
          std::string(block.substr(skill_pos, tag_end - skill_pos)), "skillID");
      if (slot >= 1 && slot <= 12 && skill_id <= 0xFFFF) {
        proto.skill_ids[static_cast<size_t>(slot - 1)] = static_cast<uint16_t>(skill_id);
      } else if (slot == 100 && skill_id <= 0xFFFF) {
        proto.skill_ids[12] = static_cast<uint16_t>(skill_id);
      }
      skill_pos = tag_end + 1;
    }
    // Every form of the spirit, so a dojang row's `gerImage` (which is the 3rd
    // card of the 馆长's spirit) resolves back to the type id.
    for (const char* key : {"gercard", "gercard2", "gercard3", "gercard4", "gerchangecard1",
                            "gerchangecard2"}) {
      if (const std::string* image = row.Get(key); image != nullptr && !image->empty()) {
        ger_card_index_.try_emplace(CardImageKey(*image), proto.type_id);
      }
    }
    gers_[proto.type_id] = std::move(proto);
  }

  // `xml/supergeneral`: the super/神宠 forms (38010.., 47150 暗金.七夕苍鸾)
  // used by the compose furnace's alpha compose and nirvana evolution. Kept in
  // a separate map so existing gacha/pokedex pools over `gers_` do not change.
  // Its `<skill skillid="..." rank="..."/>` list is ordered like the general
  // sheet slots, but uses lowercase `skillid` and no numeric slot prefix.
  {
    const std::string super_text = ReadFile(decoded_dir + "/xml/supergeneral");
    size_t super_pos = 0;
    while ((super_pos = super_text.find("<sgeneral", super_pos)) !=
           std::string::npos) {
      const size_t after = super_pos + 9;
      if (after < super_text.size() && super_text[after] != ' ' &&
          super_text[after] != '\t' && super_text[after] != '\r' &&
          super_text[after] != '\n' && super_text[after] != '>') {
        super_pos = after;
        continue;
      }
      const size_t open_end = super_text.find('>', super_pos);
      if (open_end == std::string::npos) break;
      const size_t close = super_text.find("</sgeneral>", open_end);
      const size_t block_end =
          close == std::string::npos ? super_text.size() : close + 11;
      const std::string_view block(super_text.data() + super_pos,
                                   block_end - super_pos);
      super_pos = block_end;
      const std::vector<XmlRow> rows = ParseXmlRows(block, "sgeneral");
      if (rows.empty()) continue;
      const XmlRow& row = rows.front();
      GerProto proto;
      proto.type_id = ToU32(row.Get("gertypeid"));
      if (proto.type_id == 0) continue;
      proto.is_divine = true;
      if (const std::string* name = row.Get("gername")) proto.name = *name;
      proto.star = static_cast<uint8_t>(ToU32(row.Get("gestar")));
      // initTempleteSRGer writes setSubStar(1) before reading `super_star`,
      // which may override it to 0/1/2.
      proto.sub_star = 1;
      if (const std::string* value = row.Get("super_star")) {
        proto.sub_star = static_cast<uint8_t>(ToU32(value));
      }
      proto.importance = static_cast<uint16_t>(ToU32(row.Get("gerimportance")));
      proto.is_light = ToU32(row.Get("islight")) != 0;
      proto.is_physics = ToU32(row.Get("IsPhy")) != 0;
      proto.enchant_type = static_cast<uint8_t>(ToU32(row.Get("enchantType")));
      proto.attack = ToU32(row.Get("gerAttack"));
      proto.hp = ToU32(row.Get("gerHpMax"));
      size_t skill_pos = 0;
      size_t slot = 0;
      while (slot < proto.skill_ids.size() &&
             (skill_pos = block.find("<skill", skill_pos)) !=
                 std::string_view::npos) {
        const size_t tag_end = block.find('>', skill_pos);
        if (tag_end == std::string_view::npos) break;
        const std::string tag(block.substr(skill_pos, tag_end - skill_pos));
        uint32_t skill_id = AttrU32(tag, "skillid");
        if (skill_id == 0) skill_id = AttrU32(tag, "skillID");
        if (skill_id != 0 && skill_id <= 0xFFFF) {
          proto.skill_ids[slot++] = static_cast<uint16_t>(skill_id);
        }
        skill_pos = tag_end + 1;
      }
      super_gers_[proto.type_id] = std::move(proto);
    }
  }

  // `xml/mirgeneral`: 62 phantom/shadow-team spirits (type ids 50000.. / 60000..).
  // The sheet has no </general> closing tags, so rows are split at the next
  // `<general` open tag. Kept separate from gers_ so existing gacha/pokedex
  // pools do not change, while `FindAnyGer` still resolves them for role rows
  // inserted by the shadow team.
  {
    const std::string mirage_text = ReadFile(decoded_dir + "/xml/mirgeneral");
    size_t mirage_pos = 0;
    while ((mirage_pos = mirage_text.find("<general", mirage_pos)) !=
           std::string::npos) {
      const size_t after = mirage_pos + 8;
      if (after < mirage_text.size() && mirage_text[after] != ' ' &&
          mirage_text[after] != '\t' && mirage_text[after] != '\r' &&
          mirage_text[after] != '\n' && mirage_text[after] != '>' &&
          mirage_text[after] != '/') {
        mirage_pos = after;
        continue;
      }
      const size_t open_end = mirage_text.find('>', mirage_pos);
      if (open_end == std::string::npos) break;
      // xml/mirgeneral has no </general> closing tags: each <general ...> row
      // is followed by <Atrributes>/<skills> and then the next <general>.
      // Searching for </general> collapsed the whole file into the first block
      // and loaded only type 50000, so split at the next row start instead.
      const size_t next = mirage_text.find("<general", open_end + 1);
      const size_t block_end = next == std::string::npos ? mirage_text.size() : next;
      const std::string_view block(mirage_text.data() + mirage_pos,
                                   block_end - mirage_pos);
      mirage_pos = block_end;
      const std::vector<XmlRow> rows = ParseXmlRows(block, "general");
      if (rows.empty()) continue;
      const XmlRow& row = rows.front();
      GerProto proto;
      proto.type_id = ToU32(row.Get("gertypeid"));
      if (proto.type_id == 0) continue;
      proto.is_mirage = true;
      proto.born_medal_slot =
          static_cast<uint8_t>(ToU32(row.Get("bornMedalSlot")));
      if (const std::string* name = row.Get("gername")) proto.name = *name;
      proto.star = static_cast<uint8_t>(ToU32(row.Get("gestar")));
      proto.is_physics = ToU32(row.Get("IsPhy")) != 0;
      proto.enchant_type = static_cast<uint8_t>(ToU32(row.Get("enchantType")));
      proto.attack = ToU32(row.Get("gerAttack"));
      proto.hp = ToU32(row.Get("gerHpMax"));
      for (const XmlRow& attribute : ParseXmlRows(block, "Attribute")) {
        const uint32_t type = ToU32(attribute.Get("Type"));
        if (type == 0 || type > 255) continue;
        proto.attributes[static_cast<uint8_t>(type)] =
            ToU32(attribute.Get("Value"));
      }
      size_t skill_pos = 0;
      size_t slot = 0;
      while (slot < proto.skill_ids.size() &&
             (skill_pos = block.find("<skill", skill_pos)) !=
                 std::string_view::npos) {
        if (skill_pos + 6 < block.size() &&
            block[skill_pos + 6] != ' ' && block[skill_pos + 6] != '>' &&
            block[skill_pos + 6] != '/') {
          skill_pos += 6;
          continue;
        }
        const size_t tag_end = block.find('>', skill_pos);
        if (tag_end == std::string_view::npos) break;
        const std::string tag(block.substr(skill_pos, tag_end - skill_pos));
        uint32_t skill_id = AttrU32(tag, "skillID");
        if (skill_id == 0) skill_id = AttrU32(tag, "skillid");
        if (skill_id != 0 && skill_id <= 0xFFFF) {
          proto.skill_ids[slot] = static_cast<uint16_t>(skill_id);
        }
        ++slot;
        skill_pos = tag_end + 1;
      }
      mirage_gers_[proto.type_id] = std::move(proto);
    }
  }

  // `xml/skill/skill`: the shared skill definition table referenced by
  // `general`'s `<skills>` slots. The first header/type rows are skipped by
  // ParseTsv; rows whose skillID is not numeric are ignored.
  {
    const std::string skill_text = ReadFile(decoded_dir + "/xml/skill/skill");
    if (!skill_text.empty()) {
      const TsvTable table = ParseTsv(skill_text);
      const int id_col = table.ColumnIndex("skillID");
      const int name_col = table.ColumnIndex("skillName");
      const int damage_col = table.ColumnIndex("damageType");
      const int desc_col = table.ColumnIndex("skillDescription");
      if (id_col >= 0) {
        for (const auto& row : table.rows) {
          if (row.size() <= static_cast<size_t>(id_col)) continue;
          const uint32_t id = ToU32(&row[static_cast<size_t>(id_col)]);
          if (id == 0 || id > 0xFFFF) continue;
          SkillProto proto;
          proto.id = static_cast<uint16_t>(id);
          if (name_col >= 0 && row.size() > static_cast<size_t>(name_col)) {
            proto.name = row[static_cast<size_t>(name_col)];
          }
          if (damage_col >= 0 && row.size() > static_cast<size_t>(damage_col)) {
            proto.damage_type = static_cast<uint8_t>(ToU32(&row[static_cast<size_t>(damage_col)]));
          }
          if (desc_col >= 0 && row.size() > static_cast<size_t>(desc_col)) {
            proto.description = row[static_cast<size_t>(desc_col)];
          }
          skills_[proto.id] = std::move(proto);
        }
      }
    } else {
      std::fprintf(stderr, "[catalog] cannot read %s/xml/skill/skill\n", decoded_dir.c_str());
    }
  }

  // `xml/skill/awakeSkill`: awaken passives, separate from the main skill id
  // namespace (1101..1106 collide with main rows). Keep the raw row values; the
  // generated table carries the source-specific classification.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/skill/awakeSkill");
    if (!text.empty()) {
      for (const XmlRow& row : ParseXmlRows(text, "skill")) {
        AwakeSkillProto proto;
        const uint32_t id = ToU32(row.Get("skillID"));
        if (id == 0 || id > 0xFFFF) continue;
        proto.id = static_cast<uint16_t>(id);
        proto.rank = static_cast<uint8_t>(ToU32(row.Get("skillRank")));
        if (const std::string* value = row.Get("skillName")) proto.name = *value;
        if (const std::string* value = row.Get("skillIcon")) proto.icon = *value;
        if (const std::string* value = row.Get("skillDescription")) {
          proto.description = *value;
        }
        proto.value1 = ToFloat(row.Get("value1"));
        proto.value2 = ToFloat(row.Get("value2"));
        awake_skill_index_[proto.id] = awake_skills_.size();
        awake_skills_.push_back(std::move(proto));
      }
    }
  }

  // `xml/description/awakeunlock`: three `awakeger` rows (index 0 regular,
  // 1 mega, 2 super) with MaxAwakeSkill and UnlockGerRank1..5.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/description/awakeunlock");
    if (!text.empty()) {
      for (const XmlRow& row : ParseXmlRows(text, "awakeger")) {
        const uint32_t index = ToU32(row.Get("index"));
        if (index > 2) continue;
        AwakeUnlockProto proto;
        proto.class_id = static_cast<uint8_t>(index);
        proto.max_awake_skill = static_cast<uint8_t>(ToU32(row.Get("MaxAwakeSkill")));
        for (size_t slot = 0; slot < proto.unlock_ranks.size(); ++slot) {
          const std::string key = "UnlockGerRank" + std::to_string(slot + 1);
          proto.unlock_ranks[slot] = static_cast<uint8_t>(ToU32(row.Get(key)));
        }
        awake_unlocks_[index] = proto;
      }
    }
  }
  // The two awake cost tables are nested, so parse their blocks by hand.
  // AwakeConsume root children are `<IsMega value=N>` -> `<level ...>` ->
  // `<ConsumeItem itemtypeid number/>`; ResetAwakeConsume root children are
  // `<level value=N>` with either flat ConsumeItem rows (levels 1..3) or one
  // `<Ger typeID=...>` block per spirit (levels 4..5).
  {
    const auto collect_items = [](std::string_view body,
                                  std::vector<AwakeConsumeItemProto>* out) {
      size_t pos = 0;
      while ((pos = body.find("<ConsumeItem", pos)) != std::string_view::npos) {
        const size_t end = body.find('>', pos);
        if (end == std::string_view::npos) break;
        const std::string tag(body.substr(pos, end - pos));
        AwakeConsumeItemProto item;
        item.item_type_id = AttrU32(tag, "itemtypeid");
        item.item_num = AttrU32(tag, "number");
        if (item.item_type_id != 0 && item.item_num != 0) out->push_back(item);
        pos = end + 1;
      }
    };
    const std::string awake_text = ReadFile(decoded_dir + "/xml/item/AwakeConsume");
    size_t class_pos = 0;
    while ((class_pos = awake_text.find("<IsMega", class_pos)) != std::string::npos) {
      const size_t open_end = awake_text.find('>', class_pos);
      if (open_end == std::string::npos) break;
      const uint32_t class_id = AttrU32(awake_text.substr(class_pos, open_end - class_pos),
                                        "value");
      size_t class_end = awake_text.find("</IsMega>", open_end);
      if (class_end == std::string::npos) class_end = awake_text.size();
      const std::string_view class_body(awake_text.data() + open_end + 1,
                                        class_end - open_end - 1);
      class_pos = class_end + 9;
      if (class_id > 2) continue;
      size_t level_pos = 0;
      while ((level_pos = class_body.find("<level", level_pos)) !=
             std::string_view::npos) {
        const size_t level_open_end = class_body.find('>', level_pos);
        if (level_open_end == std::string_view::npos) break;
        const std::string level_tag(
            class_body.substr(level_pos, level_open_end - level_pos));
        const uint32_t level = AttrU32(level_tag, "value");
        size_t level_end = class_body.find("</level>", level_open_end);
        if (level_end == std::string_view::npos) level_end = class_body.size();
        const std::string_view level_body(
            class_body.substr(level_open_end + 1, level_end - level_open_end - 1));
        level_pos = level_end + 8;
        if (level == 0 || level > 5) continue;
        AwakeLevelConsumeProto& consume = awake_consumes_[class_id][level];
        consume.level = static_cast<uint8_t>(level);
        consume.consume_same_ger_num =
            static_cast<uint8_t>(AttrU32(level_tag, "ConsumeSameGerNum"));
        collect_items(level_body, &consume.items);
      }
    }
    const std::string reset_text =
        ReadFile(decoded_dir + "/xml/item/ResetAwakeConsume");
    size_t level_pos = 0;
    while ((level_pos = reset_text.find("<level", level_pos)) != std::string::npos) {
      const size_t open_end = reset_text.find('>', level_pos);
      if (open_end == std::string::npos) break;
      const std::string level_tag(reset_text.substr(level_pos, open_end - level_pos));
      const uint32_t level = AttrU32(level_tag, "value");
      size_t level_end = reset_text.find("</level>", open_end);
      if (level_end == std::string::npos) level_end = reset_text.size();
      const std::string level_body =
          reset_text.substr(open_end + 1, level_end - open_end - 1);
      level_pos = level_end + 8;
      if (level == 0 || level > 5) continue;
      ResetAwakeLevelProto& row = reset_awake_consumes_[level];
      row.level = static_cast<uint8_t>(level);
      size_t ger_pos = 0;
      bool found_ger = false;
      while ((ger_pos = level_body.find("<Ger", ger_pos)) != std::string::npos) {
        const size_t ger_open_end = level_body.find('>', ger_pos);
        if (ger_open_end == std::string::npos) break;
        const std::string ger_tag(
            level_body.substr(ger_pos, ger_open_end - ger_pos));
        size_t ger_end = level_body.find("</Ger>", ger_open_end);
        if (ger_end == std::string::npos) ger_end = level_body.size();
        const uint16_t type_id = static_cast<uint16_t>(AttrU32(ger_tag, "typeID"));
        const std::string ger_body =
            level_body.substr(ger_open_end + 1, ger_end - ger_open_end - 1);
        if (type_id != 0) {
          found_ger = true;
          collect_items(ger_body, &row.ger_items[type_id]);
        }
        ger_pos = ger_end + 6;
      }
      if (!found_ger) collect_items(level_body, &row.items);
    }
  }

  // `xml/skill/roletalent`: 39 talent trees, each owning a <points max> block
  // and point rows. The tree block must be isolated because ParseXmlRows cannot
  // associate nested point rows with their parent talent.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/skill/roletalent");
    size_t pos = 0;
    while ((pos = text.find("<talent", pos)) != std::string::npos) {
      const size_t after = pos + 7;
      if (after < text.size() && text[after] != ' ' && text[after] != '\t' &&
          text[after] != '\r' && text[after] != '\n' && text[after] != '>' &&
          text[after] != '/') {
        pos = after;
        continue;
      }
      const size_t open_end = text.find('>', pos);
      if (open_end == std::string::npos) break;
      const size_t close = text.find("</talent>", open_end);
      const size_t block_end = close == std::string::npos ? text.size() : close + 9;
      const std::string block = text.substr(pos, block_end - pos);
      pos = block_end;
      const std::vector<XmlRow> talent_rows = ParseXmlRows(block, "talent");
      if (talent_rows.empty()) continue;
      const XmlRow& row = talent_rows.front();
      TalentProto talent;
      talent.id = ToU32(row.Get("talentid"));
      if (talent.id == 0) continue;
      talent.pos_x = ToU32(row.Get("posx"));
      talent.pos_y = ToU32(row.Get("posy"));
      talent.rank_cost = ToU32(row.Get("rankcost"));
      if (const std::string* value = row.Get("name")) talent.name = *value;
      if (const std::string* value = row.Get("name1")) talent.name1 = *value;
      if (const std::string* value = row.Get("icon")) talent.icon = *value;
      if (const std::string* value = row.Get("icon1")) talent.icon1 = *value;
      for (const XmlRow& locks_row : ParseXmlRows(block, "locks")) {
        talent.total_talent = ToU32(locks_row.Get("tatoltalent"));
      }
      for (const XmlRow& lock_row : ParseXmlRows(block, "lock")) {
        TalentLockProto lock;
        lock.need_id = ToU32(lock_row.Get("needid"));
        lock.need_point = ToU32(lock_row.Get("needpoint"));
        if (lock.need_id != 0 || lock.need_point != 0) {
          talent.locks.push_back(lock);
        }
      }
      for (const XmlRow& points_row : ParseXmlRows(block, "points")) {
        talent.max_points = ToU32(points_row.Get("max"));
      }
      for (const XmlRow& point_row : ParseXmlRows(block, "point")) {
        TalentPointProto point;
        point.id = ToU32(point_row.Get("pointid"));
        if (point.id == 0) continue;
        point.talent_id = talent.id;
        point.level = static_cast<uint16_t>(ToU32(point_row.Get("level1")));
        point.rank = static_cast<uint8_t>(ToU32(point_row.Get("rank")));
        point.num1 = ToI32(point_row.Get("num1"));
        point.update_need = ToU32(point_row.Get("updateneed"));
        point.time = ToU32(point_row.Get("time"));
        if (const std::string* value = point_row.Get("des")) point.description = *value;
        talent.point_ids.push_back(point.id);
        talent_point_index_[point.id] = talent_points_.size();
        talent_points_.push_back(std::move(point));
      }
      talent_index_[talent.id] = talents_.size();
      talents_.push_back(std::move(talent));
    }
  }

  // `xml/item/trainer_career`: career templates and per-level upgrade tasks.
  // XML comments document career types 1 战斗 / 2 饲育 / 3 协调 (the shipped
  // file has only 1 and 2) and task types 1 等级 / 2 战斗力 / 3 通关章节 /
  // 4 天赋 / 5 拥有X个Y星精灵 / 6 道具消耗.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/item/trainer_career");
    size_t pos = 0;
    while ((pos = text.find("<career", pos)) != std::string::npos) {
      const size_t after = pos + 7;
      if (after < text.size() && text[after] != ' ' && text[after] != '\t' &&
          text[after] != '\r' && text[after] != '\n' && text[after] != '>') {
        pos = after;
        continue;
      }
      const size_t open_end = text.find('>', pos);
      if (open_end == std::string::npos) break;
      const std::vector<XmlRow> career_rows =
          ParseXmlRows(text.substr(pos, open_end - pos + 1), "career");
      if (career_rows.empty()) {
        pos = open_end + 1;
        continue;
      }
      TrainerCareerProto career;
      career.type = static_cast<uint8_t>(ToU32(career_rows.front().Get("type")));
      career.lvmax = static_cast<uint8_t>(ToU32(career_rows.front().Get("lvmax")));
      const size_t close = text.find("</career>", open_end);
      const size_t block_end = close == std::string::npos ? text.size() : close + 9;
      const std::string block =
          text.substr(open_end + 1, block_end - open_end - 1);
      size_t trainer_pos = 0;
      while ((trainer_pos = block.find("<trainer", trainer_pos)) !=
             std::string::npos) {
        const size_t t_after = trainer_pos + 8;
        if (t_after < block.size() && block[t_after] != ' ' &&
            block[t_after] != '\t' && block[t_after] != '\r' &&
            block[t_after] != '\n' && block[t_after] != '>') {
          trainer_pos = t_after;
          continue;
        }
        const size_t t_open = block.find('>', trainer_pos);
        if (t_open == std::string::npos) break;
        const std::vector<XmlRow> trainer_rows =
            ParseXmlRows(block.substr(trainer_pos, t_open - trainer_pos + 1),
                         "trainer");
        if (trainer_rows.empty()) {
          trainer_pos = t_open + 1;
          continue;
        }
        TrainerCareerLevelProto level;
        level.lv = static_cast<uint8_t>(ToU32(trainer_rows.front().Get("lv")));
        const size_t t_close = block.find("</trainer>", t_open);
        const size_t t_end =
            t_close == std::string::npos ? block.size() : t_close + 10;
        const std::string t_block = block.substr(t_open + 1, t_end - t_open - 1);
        for (const XmlRow& task_row : ParseXmlRows(t_block, "task")) {
          TrainerCareerTaskProto task;
          task.type = static_cast<uint8_t>(ToU32(task_row.Get("type")));
          task.num1 = ToU32(task_row.Get("num1"));
          task.num2 = ToU32(task_row.Get("num2"));
          if (task.type != 0) level.tasks.push_back(task);
        }
        if (level.lv != 0) career.levels.push_back(std::move(level));
        trainer_pos = t_end;
      }
      if (career.type != 0) trainer_careers_.push_back(std::move(career));
      pos = block_end;
    }
  }

  // `xml/item/battle_trainer`: battle career skill unlock levels and the
  // 20035 cost curve for each target skill level.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/item/battle_trainer");
    size_t pos = 0;
    while ((pos = text.find("<skill", pos)) != std::string::npos) {
      const size_t after = pos + 6;
      if (after < text.size() && text[after] != ' ' && text[after] != '\t' &&
          text[after] != '\r' && text[after] != '\n' && text[after] != '>') {
        pos = after;
        continue;
      }
      const size_t open_end = text.find('>', pos);
      if (open_end == std::string::npos) break;
      const std::vector<XmlRow> skill_rows =
          ParseXmlRows(text.substr(pos, open_end - pos + 1), "skill");
      if (skill_rows.empty()) {
        pos = open_end + 1;
        continue;
      }
      TrainerSkillProto skill;
      skill.type =
          static_cast<uint8_t>(ToU32(skill_rows.front().Get("type")));
      skill.unlock_lv =
          static_cast<uint8_t>(ToU32(skill_rows.front().Get("unlocklv")));
      const size_t close = text.find("</skill>", open_end);
      const size_t block_end = close == std::string::npos ? text.size() : close + 8;
      const std::string block =
          text.substr(open_end + 1, block_end - open_end - 1);
      for (const XmlRow& point_row : ParseXmlRows(block, "point")) {
        TrainerSkillCostProto point;
        point.lv = static_cast<uint16_t>(ToU32(point_row.Get("lv")));
        point.upcost = ToU32(point_row.Get("upcost"));
        if (point.lv != 0) skill.costs.push_back(point);
      }
      if (skill.type != 0) trainer_skills_.push_back(std::move(skill));
      pos = block_end;
    }
  }

  // `xml/item/battle_trainer_attr`: per-career-level caps and value columns
  // for the battle skills. The rows are keyed by (skill type, trainerlv).
  {
    const std::string text =
        ReadFile(decoded_dir + "/xml/item/battle_trainer_attr");
    size_t pos = 0;
    while ((pos = text.find("<skill", pos)) != std::string::npos) {
      const size_t after = pos + 6;
      if (after < text.size() && text[after] != ' ' && text[after] != '\t' &&
          text[after] != '\r' && text[after] != '\n' && text[after] != '>') {
        pos = after;
        continue;
      }
      const size_t open_end = text.find('>', pos);
      if (open_end == std::string::npos) break;
      const std::vector<XmlRow> skill_rows =
          ParseXmlRows(text.substr(pos, open_end - pos + 1), "skill");
      if (skill_rows.empty()) {
        pos = open_end + 1;
        continue;
      }
      const uint8_t skill_type =
          static_cast<uint8_t>(ToU32(skill_rows.front().Get("type")));
      TrainerSkillProto* skill = nullptr;
      for (TrainerSkillProto& row : trainer_skills_) {
        if (row.type == skill_type) {
          skill = &row;
          break;
        }
      }
      if (skill == nullptr) {
        if (skill_type == 0) {
          pos = open_end + 1;
          continue;
        }
        trainer_skills_.push_back(TrainerSkillProto{});
        skill = &trainer_skills_.back();
        skill->type = skill_type;
        skill->unlock_lv =
            static_cast<uint8_t>(ToU32(skill_rows.front().Get("unlocklv")));
      }
      const size_t close = text.find("</skill>", open_end);
      const size_t block_end = close == std::string::npos ? text.size() : close + 8;
      const std::string block =
          text.substr(open_end + 1, block_end - open_end - 1);
      for (const XmlRow& point_row : ParseXmlRows(block, "points")) {
        TrainerSkillAttrProto attr;
        attr.trainer_lv =
            static_cast<uint8_t>(ToU32(point_row.Get("trainerlv")));
        attr.lvmax = static_cast<uint16_t>(ToU32(point_row.Get("lvmax")));
        attr.value1 = ToDouble(point_row.Get("value1"));
        attr.value2 = ToDouble(point_row.Get("value2"));
        attr.value3 = ToDouble(point_row.Get("value3"));
        attr.value4 = ToDouble(point_row.Get("value4"));
        attr.add_value1 = ToDouble(point_row.Get("addvalue1"));
        if (attr.trainer_lv != 0) skill->attrs.push_back(attr);
      }
      pos = block_end;
    }
  }

  // `xml/description/trspecail`: 28 trskill rows for the trainer
  // specializations. Four are icon rows (trid 1..4) and 24 are skill cards
  // (101..106, 201..206, 301..306, 401..406); the numeric `%%d%%` markers are
  // literal placeholders in v9.7.1, so keep the raw text.
  {
    const std::string text =
        ReadFile(decoded_dir + "/xml/description/trspecail");
    if (!text.empty()) {
      for (const XmlRow& row : ParseXmlRows(text, "trskill")) {
        TrainerSpecialSkillProto proto;
        proto.id = static_cast<uint16_t>(ToU32(row.Get("trid")));
        if (proto.id == 0) continue;
        if (const std::string* value = row.Get("normal")) proto.normal = *value;
        if (const std::string* value = row.Get("selected")) proto.selected = *value;
        if (const std::string* value = row.Get("trname")) proto.name = *value;
        if (const std::string* value = row.Get("trdes")) proto.description = *value;
        if (const std::string* value = row.Get("trcondition")) {
          proto.condition = *value;
        }
        if (const std::string* value = row.Get("treffect")) proto.effect = *value;
        const size_t index = trainer_special_skills_.size();
        trainer_special_skill_index_[proto.id] = index;
        trainer_special_skills_.push_back(std::move(proto));
      }
    }
  }

  // `xml/description/trspecail_character`: one parent `<trskill trid=N>`
  // owns three `<trcharacter id=101..103>` cards. Track the open parent because
  // the row itself has no trainer id attribute.
  {
    const std::string text =
        ReadFile(decoded_dir + "/xml/description/trspecail_character");
    size_t pos = 0;
    while (!text.empty() &&
           (pos = text.find("<trskill", pos)) != std::string::npos) {
      const size_t after = pos + 8;
      if (after < text.size() && text[after] != ' ' && text[after] != '\t' &&
          text[after] != '\r' && text[after] != '\n' && text[after] != '>' &&
          text[after] != '/') {
        pos = after;
        continue;
      }
      const size_t open_end = text.find('>', pos);
      if (open_end == std::string::npos) break;
      const std::vector<XmlRow> head_rows =
          ParseXmlRows(text.substr(pos, open_end - pos + 1), "trskill");
      const size_t close = text.find("</trskill>", open_end);
      const size_t block_end =
          close == std::string::npos ? text.size() : close + 10;
      if (!head_rows.empty()) {
        const uint8_t trainer_id =
            static_cast<uint8_t>(ToU32(head_rows.front().Get("trid")));
        const std::string block =
            text.substr(open_end + 1, block_end - open_end - 1);
        if (trainer_id != 0) {
          for (const XmlRow& row : ParseXmlRows(block, "trcharacter")) {
            TrainerSpecialCharacterProto proto;
            proto.trainer_id = trainer_id;
            proto.id = static_cast<uint8_t>(ToU32(row.Get("id")));
            if (proto.id == 0) continue;
            if (const std::string* value = row.Get("pic")) proto.pic = *value;
            if (const std::string* value = row.Get("chades")) {
              proto.description = *value;
            }
            const uint16_t key =
                static_cast<uint16_t>((trainer_id << 8) | proto.id);
            const size_t index = trainer_special_characters_.size();
            trainer_special_character_index_[key] = index;
            trainer_special_characters_.push_back(std::move(proto));
          }
        }
      }
      pos = block_end;
    }
  }

  // `xml/zskill_des`: 96 description rows for 24 flash/Z skill ids absent from
  // the main skill table. Row 29 duplicates 27350 level 1 with a 27360 name;
  // preserve every raw row and keep the first row for (skill_id, level).
  {
    const std::string text = ReadFile(decoded_dir + "/xml/zskill_des");
    if (!text.empty()) {
      const TsvTable table = ParseTsv(text);
      const int id_col = table.ColumnIndex("id");
      const int skill_col = table.ColumnIndex("skill_id");
      const int level_col = table.ColumnIndex("skill_level");
      const int name_col = table.ColumnIndex("skill_name");
      const int des_col = table.ColumnIndex("skill_des");
      if (id_col >= 0 && skill_col >= 0 && level_col >= 0) {
        for (const auto& row : table.rows) {
          if (row.size() <= static_cast<size_t>(id_col) ||
              row.size() <= static_cast<size_t>(skill_col) ||
              row.size() <= static_cast<size_t>(level_col)) {
            continue;
          }
          const uint32_t row_id = ToU32(&row[static_cast<size_t>(id_col)]);
          const uint32_t skill_id = ToU32(&row[static_cast<size_t>(skill_col)]);
          const uint32_t level = ToU32(&row[static_cast<size_t>(level_col)]);
          if (row_id == 0 || row_id > 0xFFFF || skill_id == 0 ||
              skill_id > 0xFFFF || level == 0 || level > 5) {
            continue;
          }
          ZSkillProto proto;
          proto.row_id = static_cast<uint16_t>(row_id);
          proto.skill_id = static_cast<uint16_t>(skill_id);
          proto.level = static_cast<uint8_t>(level);
          if (name_col >= 0 && row.size() > static_cast<size_t>(name_col)) {
            proto.name = row[static_cast<size_t>(name_col)];
          }
          if (des_col >= 0 && row.size() > static_cast<size_t>(des_col)) {
            proto.description = row[static_cast<size_t>(des_col)];
          }
          const size_t index = z_skills_.size();
          z_skill_row_index_[proto.row_id] = index;
          const uint32_t key = (skill_id << 8) | level;
          z_skill_level_index_.emplace(key, index);
          z_skills_.push_back(std::move(proto));
        }
      }
    }
  }

  // `xml/zequip`: key-stone items map to Z skill id, power level (1..4) and
  // energy (5..8). Rows without a skill id are unrelated placeholders.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/zequip");
    if (!text.empty()) {
      const TsvTable table = ParseTsv(text);
      const int id_col = table.ColumnIndex("id");
      const int energy_col = table.ColumnIndex("energy");
      const int power_col = table.ColumnIndex("power_level");
      const int ger_col = table.ColumnIndex("ger_id");
      const int skill_col = table.ColumnIndex("skill_id");
      if (id_col >= 0 && skill_col >= 0) {
        for (const auto& row : table.rows) {
          if (row.size() <= static_cast<size_t>(id_col) ||
              row.size() <= static_cast<size_t>(skill_col)) {
            continue;
          }
          const uint32_t item_id = ToU32(&row[static_cast<size_t>(id_col)]);
          const uint32_t skill_id = ToU32(&row[static_cast<size_t>(skill_col)]);
          if (item_id == 0 || skill_id == 0 || skill_id > 0xFFFF) continue;
          ZEquipProto proto;
          proto.item_id = item_id;
          proto.skill_id = static_cast<uint16_t>(skill_id);
          if (energy_col >= 0 && row.size() > static_cast<size_t>(energy_col)) {
            proto.energy =
                static_cast<uint8_t>(ToU32(&row[static_cast<size_t>(energy_col)]));
          }
          if (power_col >= 0 && row.size() > static_cast<size_t>(power_col)) {
            proto.power_level =
                static_cast<uint8_t>(ToU32(&row[static_cast<size_t>(power_col)]));
          }
          if (ger_col >= 0 && row.size() > static_cast<size_t>(ger_col)) {
            const uint32_t ger_id = ToU32(&row[static_cast<size_t>(ger_col)]);
            if (ger_id <= 0xFFFF) proto.ger_id = static_cast<uint16_t>(ger_id);
          }
          const size_t index = z_equips_.size();
          z_equip_index_[proto.item_id] = index;
          if (proto.power_level != 0) {
            const uint32_t key =
                (static_cast<uint32_t>(proto.skill_id) << 8) | proto.power_level;
            z_equip_skill_level_index_.emplace(key, index);
          }
          z_equips_.push_back(std::move(proto));
        }
      }
    }
  }

  // `xml/medal/medal_handbook_list`: 90 rows (30 normal, 30 alpha, 30 shadow).
  // The three types share item ids 43001..43030 and are keyed by (type, item).
  {
    const std::string text = ReadFile(decoded_dir + "/xml/medal/medal_handbook_list");
    if (!text.empty()) {
      const TsvTable table = ParseTsv(text);
      const int id_col = table.ColumnIndex("id");
      const int medal_id_col = table.ColumnIndex("medal_id");
      const int item_id_col = table.ColumnIndex("item_id");
      const int type_col = table.ColumnIndex("type");
      const int quality_col = table.ColumnIndex("quality");
      const int mystic_col = table.ColumnIndex("mystic");
      const int subtype_col = table.ColumnIndex("subtype");
      const int name_col = table.ColumnIndex("name");
      const int des_col = table.ColumnIndex("des");
      const int effect_type_col = table.ColumnIndex("effect_type");
      const int effect_col = table.ColumnIndex("effect");
      const int condition_col = table.ColumnIndex("condition");
      const int skill_col = table.ColumnIndex("medal_skill_id");
      const int attr_col = table.ColumnIndex("medal_attr");
      const int min_col = table.ColumnIndex("medal_range_min");
      const int max_col = table.ColumnIndex("medal_range_max");
      const int percent_col = table.ColumnIndex("medal_percent");
      if (id_col >= 0 && item_id_col >= 0 && type_col >= 0) {
        for (const auto& row : table.rows) {
          if (row.size() <= static_cast<size_t>(id_col) ||
              row.size() <= static_cast<size_t>(item_id_col) ||
              row.size() <= static_cast<size_t>(type_col)) {
            continue;
          }
          const uint32_t id = ToU32(&row[static_cast<size_t>(id_col)]);
          const uint32_t item_id = ToU32(&row[static_cast<size_t>(item_id_col)]);
          const uint32_t type = ToU32(&row[static_cast<size_t>(type_col)]);
          if (id == 0 || item_id == 0 || type == 0 || type > 3) continue;
          MedalHandbookProto proto;
          proto.id = id;
          proto.item_id = item_id;
          proto.type = static_cast<uint8_t>(type);
          if (medal_id_col >= 0 && row.size() > static_cast<size_t>(medal_id_col)) {
            proto.medal_id =
                static_cast<uint16_t>(ToU32(&row[static_cast<size_t>(medal_id_col)]));
          }
          if (quality_col >= 0 && row.size() > static_cast<size_t>(quality_col)) {
            proto.quality =
                static_cast<uint8_t>(ToU32(&row[static_cast<size_t>(quality_col)]));
          }
          if (mystic_col >= 0 && row.size() > static_cast<size_t>(mystic_col)) {
            proto.mystic =
                static_cast<uint8_t>(ToU32(&row[static_cast<size_t>(mystic_col)]));
          }
          if (subtype_col >= 0 && row.size() > static_cast<size_t>(subtype_col)) {
            proto.subtype =
                static_cast<uint8_t>(ToU32(&row[static_cast<size_t>(subtype_col)]));
          }
          if (name_col >= 0 && row.size() > static_cast<size_t>(name_col)) {
            proto.name = row[static_cast<size_t>(name_col)];
          }
          if (des_col >= 0 && row.size() > static_cast<size_t>(des_col)) {
            proto.description = row[static_cast<size_t>(des_col)];
          }
          if (effect_type_col >= 0 && row.size() > static_cast<size_t>(effect_type_col)) {
            proto.effect_type =
                static_cast<uint8_t>(ToU32(&row[static_cast<size_t>(effect_type_col)]));
          }
          if (effect_col >= 0 && row.size() > static_cast<size_t>(effect_col)) {
            proto.effect = row[static_cast<size_t>(effect_col)];
          }
          if (condition_col >= 0 && row.size() > static_cast<size_t>(condition_col)) {
            proto.condition = row[static_cast<size_t>(condition_col)];
            FillMedalTaskFields(&proto);
          }
          if (skill_col >= 0 && row.size() > static_cast<size_t>(skill_col)) {
            proto.medal_skill_id =
                static_cast<uint16_t>(ToU32(&row[static_cast<size_t>(skill_col)]));
          }
          if (attr_col >= 0 && row.size() > static_cast<size_t>(attr_col)) {
            proto.medal_attr = ToU32(&row[static_cast<size_t>(attr_col)]);
          }
          if (min_col >= 0 && row.size() > static_cast<size_t>(min_col)) {
            proto.medal_range_min = ToU32(&row[static_cast<size_t>(min_col)]);
          }
          if (max_col >= 0 && row.size() > static_cast<size_t>(max_col)) {
            proto.medal_range_max = ToU32(&row[static_cast<size_t>(max_col)]);
          }
          if (percent_col >= 0 && row.size() > static_cast<size_t>(percent_col)) {
            proto.medal_percent =
                static_cast<uint8_t>(ToU32(&row[static_cast<size_t>(percent_col)]));
          }
          const size_t index = medal_handbooks_.size();
          medal_handbook_index_[proto.id] = index;
          const uint64_t key = (static_cast<uint64_t>(proto.type) << 32) | proto.item_id;
          medal_handbook_item_index_[key] = index;
          medal_handbooks_.push_back(std::move(proto));
        }
      }
    }
  }

  // `xml/medal/medal_skill`: medals reuse main-table skill ids (43001..43030);
  // preserve the row's raw damage_type while main skill metadata stays canonical.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/medal/medal_skill");
    if (!text.empty()) {
      const TsvTable table = ParseTsv(text);
      const int id_col = table.ColumnIndex("id");
      const int action_col = table.ColumnIndex("action_id");
      const int skill_col = table.ColumnIndex("skill_id");
      const int name_col = table.ColumnIndex("skill_name");
      const int damage_col = table.ColumnIndex("damage_type");
      const int desc_col = table.ColumnIndex("skill_description");
      if (id_col >= 0 && skill_col >= 0) {
        for (const auto& row : table.rows) {
          if (row.size() <= static_cast<size_t>(id_col) ||
              row.size() <= static_cast<size_t>(skill_col)) {
            continue;
          }
          const uint32_t row_id = ToU32(&row[static_cast<size_t>(id_col)]);
          const uint32_t skill_id = ToU32(&row[static_cast<size_t>(skill_col)]);
          if (row_id == 0 || row_id > 0xFFFF || skill_id == 0 || skill_id > 0xFFFF) {
            continue;
          }
          MedalSkillProto proto;
          proto.id = static_cast<uint16_t>(row_id);
          proto.skill_id = static_cast<uint16_t>(skill_id);
          if (action_col >= 0 && row.size() > static_cast<size_t>(action_col)) {
            proto.action_id = ToU32(&row[static_cast<size_t>(action_col)]);
          }
          if (name_col >= 0 && row.size() > static_cast<size_t>(name_col)) {
            proto.name = row[static_cast<size_t>(name_col)];
          }
          if (damage_col >= 0 && row.size() > static_cast<size_t>(damage_col)) {
            proto.damage_type =
                static_cast<uint8_t>(ToU32(&row[static_cast<size_t>(damage_col)]));
          }
          if (desc_col >= 0 && row.size() > static_cast<size_t>(desc_col)) {
            proto.description = row[static_cast<size_t>(desc_col)];
          }
          const size_t index = medal_skills_.size();
          medal_skill_index_[proto.skill_id] = index;
          medal_skill_row_index_[proto.id] = index;
          medal_skills_.push_back(std::move(proto));
        }
      }
    }
  }

  // `xml/medal/medal_combination`: formation definitions. Format parsed here so
  // battle startup can activate team-wide bonuses without client authority.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/medal/medal_combination");
    if (!text.empty()) {
      const TsvTable table = ParseTsv(text);
      const int id_col = table.ColumnIndex("id");
      const int type_col = table.ColumnIndex("combination_type");
      const int name_col = table.ColumnIndex("combination_name");
      const int compose_col = table.ColumnIndex("combination_compose_medal");
      const int desc_col = table.ColumnIndex("combination_des");
      if (id_col >= 0 && compose_col >= 0) {
        for (const auto& row : table.rows) {
          if (row.size() <= static_cast<size_t>(id_col) ||
              row.size() <= static_cast<size_t>(compose_col)) {
            continue;
          }
          const uint32_t id = ToU32(&row[static_cast<size_t>(id_col)]);
          if (id == 0 || id > 0xFFFF) continue;
          MedalCombinationProto proto;
          proto.id = static_cast<uint16_t>(id);
          if (type_col >= 0 && row.size() > static_cast<size_t>(type_col)) {
            proto.type = static_cast<uint8_t>(ToU32(&row[static_cast<size_t>(type_col)]));
          }
          if (name_col >= 0 && row.size() > static_cast<size_t>(name_col)) {
            proto.name = row[static_cast<size_t>(name_col)];
          }
          if (desc_col >= 0 && row.size() > static_cast<size_t>(desc_col)) {
            proto.description = row[static_cast<size_t>(desc_col)];
          }
          const std::string& compose = row[static_cast<size_t>(compose_col)];
          size_t start = 0;
          while (start <= compose.size()) {
            const size_t comma = compose.find(',', start);
            const size_t end = comma == std::string::npos ? compose.size() : comma;
            const std::string item = compose.substr(start, end - start);
            if (!item.empty()) {
              const uint32_t medal_id = ToU32(&item);
              if (medal_id > 0 && medal_id <= 0xFFFF) {
                proto.medal_skill_ids.push_back(static_cast<uint16_t>(medal_id));
              }
            }
            if (comma == std::string::npos) break;
            start = comma + 1;
          }
          const size_t index = medal_combinations_.size();
          medal_combination_index_[proto.id] = index;
          medal_combinations_.push_back(std::move(proto));
        }
      }
    }
  }

  // Three chapter lists, one per difficulty page: chapterlist is the normal page
  // (1), chapterlist2 the hard page (2) and chapterlist3 the archipelago page
  // (4). The page id, not the row's own `type` column, is what the client groups
  // progress by (see StageProto::page). chapterpage5's 4xxx chapters have no
  // chapterlist and belong to the special dungeons, so they stay out.
  struct ChapterList {
    const char* file;
    uint16_t page;
  };
  for (const ChapterList& list :
       {ChapterList{"chapterlist", 1}, ChapterList{"chapterlist2", 2},
        ChapterList{"chapterlist3", 4}}) {
    const std::string text = ReadFile(decoded_dir + "/xml/chapter/" + list.file);
    if (text.empty()) continue;
    for (const XmlRow& row : ParseXmlRows(text, "chapter")) {
      StageProto stage;
      stage.id = ToU32(row.Get("id"));
      if (stage.id == 0) continue;
      stage.number = ToU32(row.Get("number"));
      if (const std::string* name = row.Get("name")) stage.name = *name;
      stage.need_level = ToU32(row.Get("activeneedlevel"));
      stage.page = list.page;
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
  // `xml/role_head_frame`: 头像框 ids used by TK_DataShowPic kind 5 (0x2d51).
  {
    const TsvTable table = ParseTsv(ReadFile(decoded_dir + "/xml/role_head_frame"));
    for (const std::vector<std::string>& row : table.rows) {
      if (row.empty() || row[0].empty() ||
          !std::all_of(row[0].begin(), row[0].end(),
                       [](unsigned char c) { return std::isdigit(c) != 0; })) {
        continue;
      }
      const uint32_t id = static_cast<uint32_t>(std::strtoul(row[0].c_str(), nullptr, 10));
      if (id != 0) role_head_frames_.push_back(id);
    }
  }

  // 精灵二转升星 cost (xml/ger_rank_second): <types><type id="7001|7002|7003">
  // holds one <item quility="..." coin="..." gerconstnum="..."/> per segment.
  // Quality 24 is absent: it routes to cs_ger_second_transmigration instead.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/ger_rank_second");
    size_t type_pos = 0;
    while ((type_pos = text.find("<type", type_pos)) != std::string::npos) {
      const size_t after = type_pos + 5;
      if (after < text.size() && text[after] != ' ' && text[after] != '\t' &&
          text[after] != '\r' && text[after] != '\n' && text[after] != '>') {
        type_pos = after;
        continue;
      }
      const size_t open_end = text.find('>', type_pos);
      if (open_end == std::string::npos) break;
      const std::string_view open_tag(text.data() + type_pos,
                                      open_end + 1 - type_pos);
      size_t close = text.find("</type>", open_end + 1);
      if (close == std::string::npos) close = text.size();
      const std::string_view block(text.data() + type_pos, close - type_pos);
      type_pos = close + 7;
      const std::vector<XmlRow> type_rows = ParseXmlRows(open_tag, "type");
      if (type_rows.empty()) continue;
      const uint32_t spconst = ToU32(type_rows.front().Get("id"));
      if (spconst != 7001 && spconst != 7002 && spconst != 7003) continue;
      std::array<GerSecondRankCostProto, 8> rows{};
      for (const XmlRow& item : ParseXmlRows(block, "item")) {
        const uint32_t quality = ToU32(item.Get("quility"));
        size_t index = 0;
        if (quality >= 20 && quality <= 23) {
          index = quality - 20;
        } else if (quality >= 25 && quality <= 28) {
          index = quality - 21;
        } else {
          continue;
        }
        rows[index].coin = ToU32(item.Get("coin"));
        rows[index].food_count = ToU32(item.Get("gerconstnum"));
      }
      ger_second_rank_costs_[static_cast<uint16_t>(spconst)] = rows;
    }
  }

  // 精灵二转换体 cost (xml/ger_rank_god): <god><ger id="30007"> holds the
  // item type/num pairs for the quality-24 (rankgod1) and quality-29
  // (ranksaint1) breakthrough. The ids are 10001..40019 in the shipped sheet.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/ger_rank_god");
    size_t ger_pos = 0;
    while ((ger_pos = text.find("<ger", ger_pos)) != std::string::npos) {
      const size_t after = ger_pos + 4;
      if (after < text.size() && text[after] != ' ' && text[after] != '\t' &&
          text[after] != '\r' && text[after] != '\n' && text[after] != '>') {
        ger_pos = after;
        continue;
      }
      const size_t open_end = text.find('>', ger_pos);
      if (open_end == std::string::npos) break;
      size_t close = text.find("</ger>", open_end + 1);
      if (close == std::string::npos) close = text.size();
      const std::string_view block(text.data() + ger_pos, close - ger_pos);
      ger_pos = close == text.size() ? close : close + 6;
      const std::vector<XmlRow> rows = ParseXmlRows(block, "ger");
      if (rows.empty()) continue;
      const uint32_t rank_id = ToU32(rows.front().Get("id"));
      if (rank_id == 0 || rank_id > 0xFFFF) continue;
      GerRankGodCostProto cost;
      cost.rank_id = static_cast<uint16_t>(rank_id);
      for (const XmlRow& item : ParseXmlRows(block, "item")) {
        const uint32_t type_id = ToU32(item.Get("typeid"));
        const uint32_t num = ToU32(item.Get("num"));
        if (type_id == 0 || num == 0) continue;
        cost.items.push_back(AwakeConsumeItemProto{type_id, num});
      }
      if (!cost.items.empty()) {
        ger_rank_god_costs_[cost.rank_id] = std::move(cost);
      }
    }
  }

  // 普通升星 cost (xml/ger_rank): one <rank star="gestar" quality="step"
  // type="..." coin="..." itemcost="..."/> per template gestar 1..7 and
  // target quality 0..30. The `type` 7001/7003 marker is ignored here; the
  // batch handler charges the coin and 20071 星之砂 sums for the steps crossed.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/ger_rank");
    for (const XmlRow& row : ParseXmlRows(text, "rank")) {
      const uint32_t star = ToU32(row.Get("star"));
      const uint32_t quality = ToU32(row.Get("quality"));
      if (star < 1 || star > 7 || quality > 30) continue;
      GerRankCostProto cost;
      cost.coin = ToU32(row.Get("coin"));
      cost.item_cost = ToU32(row.Get("itemcost"));
      if (cost.coin == 0 && cost.item_cost == 0) continue;
      ger_rank_costs_[static_cast<uint16_t>((star << 8) | quality)] = cost;
    }
  }

  // 闪光升阶 cost (xml/superger_rank): each <gerrank gerid="..." rank="...">
  // carries rewardtype 1 (coin 20007 / item stacks) and rewardtype 2 (same-tree
  // super spirit food, with the sheet's `rank` attr as the quality floor).
  {
    const std::string text = ReadFile(decoded_dir + "/xml/superger_rank");
    size_t ger_pos = 0;
    while ((ger_pos = text.find("<gerrank", ger_pos)) != std::string::npos) {
      const size_t after = ger_pos + 8;
      if (after < text.size() && text[after] != ' ' && text[after] != '\t' &&
          text[after] != '\r' && text[after] != '\n' && text[after] != '>' &&
          text[after] != '/') {
        ger_pos = after;
        continue;
      }
      const size_t open_end = text.find('>', ger_pos);
      if (open_end == std::string::npos) break;
      size_t close = text.find("</gerrank>", open_end + 1);
      if (close == std::string::npos) close = text.size();
      const std::string_view block(text.data() + ger_pos, close - ger_pos);
      ger_pos = close == text.size() ? close : close + 10;
      const std::vector<XmlRow> rows = ParseXmlRows(block, "gerrank");
      if (rows.empty()) continue;
      const uint32_t ger_id = ToU32(rows.front().Get("gerid"));
      const uint32_t quality = ToU32(rows.front().Get("rank"));
      if (ger_id == 0 || ger_id > 0xFFFF || quality > 0xFF) continue;
      GerSuperRankCostProto cost;
      for (const XmlRow& reward : ParseXmlRows(block, "reward")) {
        const uint32_t type = ToU32(reward.Get("rewardtype"));
        const uint32_t value = ToU32(reward.Get("rewardvalue"));
        const uint32_t number = ToU32(reward.Get("rewardnum"));
        const uint32_t limit = ToU32(reward.Get("rank"));
        if ((type != 1 && type != 2) || value == 0 || value > 0xFFFF ||
            number == 0) {
          continue;
        }
        cost.rewards.push_back(GerSuperRankRewardProto{
            static_cast<uint8_t>(type), static_cast<uint16_t>(value), number,
            static_cast<uint16_t>(limit > 0xFFFF ? 0xFFFF : limit)});
      }
      if (!cost.rewards.empty()) {
        super_ger_rank_costs_[
            static_cast<uint32_t>((ger_id << 8) | quality)] = std::move(cost);
      }
    }
  }

  // 闪光转分支 tree (xml/ger_evolution/evolution_more):
  // gerTypeID1 is the rank-up tree base, gerTypeID2 a branch target, and rank
  // the minimum current quality accepted by IsRankUpTreeGer for that target.
  {
    const TsvTable table = ParseTsv(
        ReadFile(decoded_dir + "/xml/ger_evolution/evolution_more"));
    for (const std::vector<std::string>& row : table.rows) {
      if (row.size() < 4) continue;
      const uint32_t base = ToU32(&row[1]);
      const uint32_t branch = ToU32(&row[2]);
      const uint32_t rank = ToU32(&row[3]);
      if (base == 0 || base > 0xFFFF || branch == 0 || branch > 0xFFFF ||
          rank > 0xFF) {
        continue;
      }
      super_ger_rank_trees_[static_cast<uint16_t>(base)]
                           [static_cast<uint16_t>(branch)] =
          static_cast<uint8_t>(rank);
      super_ger_rank_bases_[static_cast<uint16_t>(branch)] =
          static_cast<uint16_t>(base);
    }
  }

  // 精灵养成 (PM_RaiseManager, M54 A2 切片 12, xml/pet/*): all nine TSV
  // tables are loaded from xml/pet with a UTF-8 BOM in the header. `pet_ger`
  // lists the 51 pet forms (the 22 base forms end in ...1), `pet_ger_exp` the
  // cumulative growth curve to level 100, `pet_ger_map` the three adventure
  // maps, `pet_ger_eat` the twelve feed items, `pet_ger_uprank` the evolution
  // edges and their three task strings, `pet_ger_effect` the passive effect
  // type per pet, `pet_ger_raise_reward`/`pet_ger_rank_reward` the reward
  // ladders and `pet_ger_unlock_ground` the scene unlock thresholds.
  {
    auto is_u32 = [](const std::string& text) {
      if (text.empty()) return false;
      for (unsigned char c : text) {
        if (std::isdigit(c) == 0) return false;
      }
      return true;
    };
    auto u32 = [](const std::string& text) {
      return static_cast<uint32_t>(std::strtoul(text.c_str(), nullptr, 10));
    };
    auto read_pet_tsv = [&](const std::string& name) {
      std::string text = ReadFile(decoded_dir + "/xml/pet/" + name);
      if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
          static_cast<unsigned char>(text[1]) == 0xBB &&
          static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);
      }
      return ParseTsv(text);
    };

    const TsvTable pet_ger = read_pet_tsv("pet_ger");
    const int ger_id_col = pet_ger.ColumnIndex("gerId");
    const int ger_name_col = pet_ger.ColumnIndex("gerName");
    if (ger_id_col >= 0 && ger_name_col >= 0) {
      for (const auto& row : pet_ger.rows) {
        if (static_cast<int>(row.size()) <= std::max(ger_id_col, ger_name_col) ||
            !is_u32(row[ger_id_col])) {
          continue;
        }
        const uint32_t ger_id = u32(row[ger_id_col]);
        if (ger_id == 0 || ger_id > 0xFFFF) continue;
        PetRaiseGerProto proto;
        proto.ger_id = static_cast<uint16_t>(ger_id);
        proto.name = row[ger_name_col];
        pet_raise_ger_index_[proto.ger_id] = pet_raise_gers_.size();
        pet_raise_gers_.push_back(proto);
        if (ger_id % 10 == 1) {
          pet_raise_base_gers_.push_back(static_cast<uint16_t>(ger_id));
        }
      }
    }

    const TsvTable pet_exp = read_pet_tsv("pet_ger_exp");
    const int exp_level_col = pet_exp.ColumnIndex("level");
    const int exp_value_col = pet_exp.ColumnIndex("exp");
    std::array<uint32_t, 201> exp_by_level{};
    std::array<bool, 201> exp_have{};
    uint16_t max_level = 0;
    if (exp_level_col >= 0 && exp_value_col >= 0) {
      for (const auto& row : pet_exp.rows) {
        if (static_cast<int>(row.size()) <= std::max(exp_level_col, exp_value_col) ||
            !is_u32(row[exp_level_col]) || row[exp_value_col].empty() ||
            std::isdigit(static_cast<unsigned char>(row[exp_value_col][0])) == 0) {
          continue;
        }
        const uint32_t level = u32(row[exp_level_col]);
        if (level == 0 || level > 200) continue;
        exp_by_level[level] = u32(row[exp_value_col]);
        exp_have[level] = true;
        if (level > max_level) max_level = static_cast<uint16_t>(level);
      }
    }
    pet_raise_max_level_ = max_level;
    pet_raise_level_exp_.assign(static_cast<size_t>(max_level) + 1, 0);
    for (uint16_t level = 1; level <= max_level; ++level) {
      if (exp_have[level]) {
        pet_raise_level_exp_[level] = exp_by_level[level];
      }
    }

    const TsvTable pet_map = read_pet_tsv("pet_ger_map");
    const int map_id_col = pet_map.ColumnIndex("mapId");
    const int map_unlock_col = pet_map.ColumnIndex("unlockLv");
    const int map_name_col = pet_map.ColumnIndex("Name");
    if (map_id_col >= 0 && map_unlock_col >= 0 && map_name_col >= 0) {
      for (const auto& row : pet_map.rows) {
        if (static_cast<int>(row.size()) <=
            std::max({map_id_col, map_unlock_col, map_name_col}) ||
            !is_u32(row[map_id_col]) || !is_u32(row[map_unlock_col])) {
          continue;
        }
        const uint32_t map_id = u32(row[map_id_col]);
        if (map_id == 0 || map_id > 0xFFFF) continue;
        PetRaiseMapProto proto;
        proto.map_id = static_cast<uint16_t>(map_id);
        proto.unlock_lv = u32(row[map_unlock_col]);
        proto.name = row[map_name_col];
        pet_raise_maps_.push_back(std::move(proto));
      }
    }

    const TsvTable pet_eat = read_pet_tsv("pet_ger_eat");
    const int eat_item_col = pet_eat.ColumnIndex("itemid");
    const int eat_desc_col = pet_eat.ColumnIndex("Desc");
    const int eat_full_col = pet_eat.ColumnIndex("FullValue");
    // The 32129 row ends with a replacement character after "25", so accept a
    // leading decimal run for FullValue instead of rejecting the row.
    auto leading_u32 = [](const std::string& text, uint32_t* out) {
      if (text.empty() || text[0] < '0' || text[0] > '9') return false;
      uint64_t value = 0;
      for (char c : text) {
        if (c < '0' || c > '9') break;
        value = value * 10 + static_cast<uint64_t>(c - '0');
        if (value > 0xFFFFFFFFULL) return false;
      }
      *out = static_cast<uint32_t>(value);
      return true;
    };
    if (eat_item_col >= 0 && eat_desc_col >= 0 && eat_full_col >= 0) {
      for (const auto& row : pet_eat.rows) {
        uint32_t full_value = 0;
        if (static_cast<int>(row.size()) <=
                std::max({eat_item_col, eat_desc_col, eat_full_col}) ||
            !is_u32(row[eat_item_col]) ||
            !leading_u32(row[eat_full_col], &full_value)) {
          continue;
        }
        PetRaiseEatProto proto;
        proto.item_id = u32(row[eat_item_col]);
        proto.desc = row[eat_desc_col];
        proto.full_value = full_value;
        if (proto.item_id == 0) continue;
        pet_raise_eat_index_[proto.item_id] = pet_raise_eats_.size();
        pet_raise_eats_.push_back(std::move(proto));
      }
    }

    const TsvTable pet_uprank = read_pet_tsv("pet_ger_uprank");
    const int up_ger_col = pet_uprank.ColumnIndex("gerId");
    const int up_new_col = pet_uprank.ColumnIndex("newGerId");
    std::array<int, 3> up_task_cols{-1, -1, -1};
    for (int i = 0; i < 3; ++i) {
      up_task_cols[static_cast<size_t>(i)] =
          pet_uprank.ColumnIndex("task" + std::to_string(i + 1));
    }
    if (up_ger_col >= 0 && up_new_col >= 0) {
      for (const auto& row : pet_uprank.rows) {
        if (static_cast<int>(row.size()) <= std::max(up_ger_col, up_new_col) ||
            !is_u32(row[up_ger_col]) || !is_u32(row[up_new_col])) {
          continue;
        }
        const uint32_t ger_id = u32(row[up_ger_col]);
        const uint32_t new_id = u32(row[up_new_col]);
        if (ger_id == 0 || ger_id > 0xFFFF || new_id == 0 || new_id > 0xFFFF) {
          continue;
        }
        PetRaiseUprankProto proto;
        proto.ger_id = static_cast<uint16_t>(ger_id);
        proto.new_ger_id = static_cast<uint16_t>(new_id);
        for (size_t i = 0; i < 3; ++i) {
          const int col = up_task_cols[i];
          if (col >= 0 && static_cast<int>(row.size()) > col) {
            proto.tasks[i] = row[col];
          }
        }
        pet_raise_uprank_index_[proto.ger_id] = pet_raise_upranks_.size();
        pet_raise_upranks_.push_back(std::move(proto));
      }
    }

    const TsvTable pet_effect = read_pet_tsv("pet_ger_effect");
    const int eff_ger_col = pet_effect.ColumnIndex("gerId");
    const int eff_type_col = pet_effect.ColumnIndex("effectType");
    const int eff_desc_col = pet_effect.ColumnIndex("Desc");
    if (eff_ger_col >= 0 && eff_type_col >= 0 && eff_desc_col >= 0) {
      for (const auto& row : pet_effect.rows) {
        if (static_cast<int>(row.size()) <=
            std::max({eff_ger_col, eff_type_col, eff_desc_col}) ||
            !is_u32(row[eff_ger_col]) || !is_u32(row[eff_type_col])) {
          continue;
        }
        const uint32_t ger_id = u32(row[eff_ger_col]);
        if (ger_id == 0 || ger_id > 0xFFFF) continue;
        PetRaiseEffectProto proto;
        proto.ger_id = static_cast<uint16_t>(ger_id);
        proto.effect_type = static_cast<uint8_t>(u32(row[eff_type_col]) & 0xFF);
        proto.desc = row[eff_desc_col];
        pet_raise_effect_index_[proto.ger_id] = pet_raise_effects_.size();
        pet_raise_effects_.push_back(std::move(proto));
      }
    }

    const TsvTable pet_ground = read_pet_tsv("pet_ger_unlock_ground");
    const int ground_id_col = pet_ground.ColumnIndex("groundId");
    const int ground_name_col = pet_ground.ColumnIndex("groundName");
    const int ground_type_col = pet_ground.ColumnIndex("conditionType1");
    const int ground_value_col = pet_ground.ColumnIndex("conditionValue1");
    if (ground_id_col >= 0 && ground_name_col >= 0 && ground_type_col >= 0) {
      for (const auto& row : pet_ground.rows) {
        if (static_cast<int>(row.size()) <=
            std::max({ground_id_col, ground_name_col, ground_type_col}) ||
            !is_u32(row[ground_id_col]) || !is_u32(row[ground_type_col])) {
          continue;
        }
        const uint32_t ground_id = u32(row[ground_id_col]);
        if (ground_id == 0 || ground_id > 0xFF) continue;
        PetRaiseGroundProto proto;
        proto.ground_id = static_cast<uint8_t>(ground_id);
        proto.name = row[ground_name_col];
        proto.condition_type = u32(row[ground_type_col]);
        uint32_t ground_value = 0;
        if (ground_value_col >= 0 &&
            static_cast<int>(row.size()) > ground_value_col &&
            leading_u32(row[ground_value_col], &ground_value)) {
          proto.condition_value = ground_value;
        }
        pet_raise_ground_index_[proto.ground_id] = pet_raise_grounds_.size();
        pet_raise_grounds_.push_back(std::move(proto));
      }
    }

    const TsvTable pet_raise_reward = read_pet_tsv("pet_ger_raise_reward");
    const int rr_id_col = pet_raise_reward.ColumnIndex("rewardid");
    const int rr_min_col = pet_raise_reward.ColumnIndex("rank2");
    auto parse_reward_ladder_entries = [&](const std::vector<std::string>& row,
                                           std::vector<RewardEntry>* out) {
      for (int slot = 1; slot <= 4; ++slot) {
        const int value_col =
            pet_raise_reward.ColumnIndex("reward" + std::to_string(slot));
        const int num_col =
            pet_raise_reward.ColumnIndex("rewardnum" + std::to_string(slot));
        if (value_col < 0 || num_col < 0 ||
            static_cast<int>(row.size()) <= std::max(value_col, num_col) ||
            !is_u32(row[value_col]) || !is_u32(row[num_col])) {
          continue;
        }
        const uint32_t value = u32(row[value_col]);
        const uint32_t count = u32(row[num_col]);
        if (value == 0 || count == 0) continue;
        RewardEntry entry;
        entry.type = 1;
        entry.value = value;
        entry.count = count;
        out->push_back(entry);
      }
    };
    if (rr_id_col >= 0 && rr_min_col >= 0) {
      for (const auto& row : pet_raise_reward.rows) {
        if (static_cast<int>(row.size()) <= std::max(rr_id_col, rr_min_col) ||
            !is_u32(row[rr_id_col]) || !is_u32(row[rr_min_col])) {
          continue;
        }
        PetRaiseRewardProto proto;
        proto.id = u32(row[rr_id_col]);
        proto.rank_min = u32(row[rr_min_col]);
        proto.rank_max = proto.rank_min;
        parse_reward_ladder_entries(row, &proto.entries);
        if (proto.id == 0 || proto.entries.empty()) continue;
        pet_raise_rewards_.push_back(std::move(proto));
      }
      std::sort(pet_raise_rewards_.begin(), pet_raise_rewards_.end(),
                [](const PetRaiseRewardProto& a, const PetRaiseRewardProto& b) {
                  return a.rank_min < b.rank_min;
                });
    }

    const TsvTable pet_rank_reward = read_pet_tsv("pet_ger_rank_reward");
    const int rk_id_col = pet_rank_reward.ColumnIndex("rewardid");
    const int rk_min_col = pet_rank_reward.ColumnIndex("rank1");
    const int rk_max_col = pet_rank_reward.ColumnIndex("rank2");
    auto parse_rank_entries = [&](const std::vector<std::string>& row,
                                  std::vector<RewardEntry>* out) {
      for (int slot = 1; slot <= 4; ++slot) {
        const int value_col =
            pet_rank_reward.ColumnIndex("reward" + std::to_string(slot));
        const int num_col =
            pet_rank_reward.ColumnIndex("rewardnum" + std::to_string(slot));
        if (value_col < 0 || num_col < 0 ||
            static_cast<int>(row.size()) <= std::max(value_col, num_col) ||
            !is_u32(row[value_col]) || !is_u32(row[num_col])) {
          continue;
        }
        const uint32_t value = u32(row[value_col]);
        const uint32_t count = u32(row[num_col]);
        if (value == 0 || count == 0) continue;
        RewardEntry entry;
        entry.type = 1;
        entry.value = value;
        entry.count = count;
        out->push_back(entry);
      }
    };
    if (rk_id_col >= 0 && rk_min_col >= 0 && rk_max_col >= 0) {
      for (const auto& row : pet_rank_reward.rows) {
        if (static_cast<int>(row.size()) <=
                std::max({rk_id_col, rk_min_col, rk_max_col}) ||
            !is_u32(row[rk_id_col]) || !is_u32(row[rk_min_col]) ||
            !is_u32(row[rk_max_col])) {
          continue;
        }
        PetRaiseRewardProto proto;
        proto.id = u32(row[rk_id_col]);
        proto.rank_min = u32(row[rk_min_col]);
        proto.rank_max = u32(row[rk_max_col]);
        parse_rank_entries(row, &proto.entries);
        if (proto.id == 0 || proto.entries.empty()) continue;
        pet_raise_rank_rewards_.push_back(std::move(proto));
      }
      std::sort(pet_raise_rank_rewards_.begin(),
                pet_raise_rank_rewards_.end(),
                [](const PetRaiseRewardProto& a, const PetRaiseRewardProto& b) {
                  return a.rank_min < b.rank_min;
                });
    }
  }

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

  // Special dungeons (chapter_special.xml). 39 rows: 13 groups of an elite, a
  // treasure and an adventure dungeon, each group belonging to one 4xxx chapter.
  // The client lists them through cs_battle_elite (0x27FE), not the chapter page.
  size_t special_count = 0;
  if (const std::string text = ReadFile(decoded_dir + "/xml/chapter/chapter_special");
      !text.empty()) {
    for (const XmlRow& row : ParseXmlRows(text, "Dungeon")) {
      SpecialDungeonProto dungeon;
      dungeon.id = ToU32(row.Get("ID"));
      if (dungeon.id == 0) continue;
      dungeon.belong_chapter_id = ToU32(row.Get("belongChapterID"));
      dungeon.special_type = static_cast<uint16_t>(ToU32(row.Get("specialType")));
      dungeon.number = ToU32(row.Get("Number"));
      if (const std::string* name = row.Get("Name")) dungeon.name = *name;
      dungeon.need_pass = ToU32(row.Get("activeneedpass"));
      dungeon.energy_cost = std::max<uint32_t>(1, ToU32(row.Get("costenergy")));
      dungeon.reward_exp = ToU32(row.Get("exprole"));
      dungeon.reward_general_exp = ToU32(row.Get("expgeneral"));
      dungeon.reward_gold = ToU32(row.Get("coin"));
      dungeon.drop_item1 = ToU32(row.Get("dropitem1"));
      dungeon.drop_item2 = ToU32(row.Get("dropitem2"));
      dungeon.enemy_type_id = ToU32(row.Get("dungeon_icon"));
      dungeon.enemy_level =
          static_cast<uint16_t>(std::max<uint32_t>(1, ToU32(row.Get("dungeon_level"))));
      dungeon.max_times = static_cast<uint16_t>(ToU32(row.Get("maxtimes")));
      special_dungeon_index_[dungeon.id] = special_dungeons_.size();
      special_dungeons_.push_back(std::move(dungeon));
      ++special_count;
    }
  }

  // 赏金/史诗副本 (function type 837, PM_BountyManager). Two tables:
  // `xml/bounty/bountyrreward` maps rewardid -> reward rows and
  // `xml/bounty/bounty_dungeon` lists three dun_id groups of ten bosses. The
  // client sets each boss' nextChapterID to the next <boss> in file order, so
  // the server reproduces that order here.
  size_t bounty_reward_count = 0;
  const std::string bounty_reward_text =
      ReadFile(decoded_dir + "/xml/bounty/bountyrreward");
  {
    const std::string open_tag = "<bountyreward";
    const std::string close_tag = "</bountyreward>";
    size_t pos = 0;
    while ((pos = bounty_reward_text.find(open_tag, pos)) !=
           std::string::npos) {
      const size_t after = pos + open_tag.size();
      if (after < bounty_reward_text.size() &&
          bounty_reward_text[after] != ' ' &&
          bounty_reward_text[after] != '\t' &&
          bounty_reward_text[after] != '\r' &&
          bounty_reward_text[after] != '\n' &&
          bounty_reward_text[after] != '>') {
        pos = after;
        continue;
      }
      const size_t close = bounty_reward_text.find(close_tag, pos);
      if (close == std::string::npos) break;
      const std::string block =
          bounty_reward_text.substr(pos, close - pos);
      const std::vector<XmlRow> head = ParseXmlRows(block, "bountyreward");
      if (!head.empty()) {
        BountyRewardProto proto;
        proto.id = ToU32(head.front().Get("rewardid"));
        for (const XmlRow& row : ParseXmlRows(block, "reward")) {
          RewardEntry entry;
          entry.type = static_cast<uint8_t>(ToU32(row.Get("rewardtype")));
          entry.value = ToU32(row.Get("rewardvalue"));
          entry.count = ToU32(row.Get("rewardnum"));
          if (entry.value == 0 || entry.count == 0) continue;
          proto.entries.push_back(entry);
        }
        if (proto.id != 0 && !proto.entries.empty()) {
          bounty_rewards_[proto.id] = std::move(proto);
          ++bounty_reward_count;
        }
      }
      pos = close + close_tag.size();
    }
  }
  const std::string bounty_dungeon_text =
      ReadFile(decoded_dir + "/xml/bounty/bounty_dungeon");
  size_t bounty_boss_count = 0;
  if (!bounty_dungeon_text.empty()) {
    const std::string open_tag = "<bounty_dungeon";
    const std::string close_tag = "</bounty_dungeon>";
    size_t pos = 0;
    while ((pos = bounty_dungeon_text.find(open_tag, pos)) !=
           std::string::npos) {
      const size_t after = pos + open_tag.size();
      if (after < bounty_dungeon_text.size() &&
          bounty_dungeon_text[after] != ' ' &&
          bounty_dungeon_text[after] != '\t' &&
          bounty_dungeon_text[after] != '\r' &&
          bounty_dungeon_text[after] != '\n' &&
          bounty_dungeon_text[after] != '>') {
        pos = after;
        continue;
      }
      const size_t close = bounty_dungeon_text.find(close_tag, pos);
      if (close == std::string::npos) break;
      const std::string block =
          bounty_dungeon_text.substr(pos, close - pos);
      const std::vector<XmlRow> head = ParseXmlRows(block, "bounty_dungeon");
      const uint32_t dun_id =
          head.empty() ? 0 : ToU32(head.front().Get("dun_id"));
      const uint8_t tier = static_cast<uint8_t>(dun_id);
      uint8_t order = 0;
      size_t previous_index = bounty_bosses_.size();
      for (const XmlRow& row : ParseXmlRows(block, "boss")) {
        BountyBossProto boss;
        boss.id = static_cast<uint16_t>(ToU32(row.Get("id")));
        if (boss.id == 0) continue;
        boss.tier = tier;
        boss.order = order++;
        if (const std::string* name = row.Get("boss_name")) boss.name = *name;
        boss.icon = static_cast<uint16_t>(ToU32(row.Get("boss_ico1")));
        boss.reward_id = ToU32(row.Get("rewardid"));
        if (previous_index < bounty_bosses_.size() &&
            bounty_bosses_[previous_index].tier == boss.tier) {
          bounty_bosses_[previous_index].next_id = boss.id;
        }
        const size_t index = bounty_bosses_.size();
        bounty_boss_index_[boss.id] = index;
        bounty_bosses_.push_back(std::move(boss));
        previous_index = index;
        ++bounty_boss_count;
      }
      pos = close + close_tag.size();
    }
  }
  if (bounty_boss_count != 0 || bounty_reward_count != 0) {
    std::printf("[catalog] %zu bounty bosses, %zu bounty reward groups\n",
                bounty_boss_count, bounty_reward_count);
  }

  for (size_t i = 0; i < stages_.size(); ++i) stage_index_[stages_[i].id] = i;

  // 道馆 (function type 813). One row per card of PM_LayerDojangMain. The root
  // carries the feature gate: `unlockchapterid="1006"` is 第6章 of the normal
  // page, i.e. the chapter that has to be cleared before the first 道馆 opens.
  // Note that each row's `lockdesc` names its own (later) chapter
  // (第15/20/25/…章); the server follows this root attribute and treats
  // `lockdesc` as the text a locked card shows (M11_DOJANG.md §4).
  if (const std::string text = ReadFile(decoded_dir + "/xml/dojangchapter"); !text.empty()) {
    for (const XmlRow& row : ParseXmlRows(text, "chapters")) {
      dojang_unlock_chapter_ = ToU32(row.Get("unlockchapterid"));
      break;  // one root element
    }
    for (const XmlRow& row : ParseXmlRows(text, "chapter")) {
      DojangChapterProto chapter;
      chapter.id = ToU32(row.Get("id"));
      if (chapter.id == 0) continue;
      if (const std::string* name = row.Get("name")) chapter.name = *name;
      if (const std::string* desc = row.Get("lockdesc")) chapter.lock_desc = *desc;
      chapter.reward_item1 = ToU32(row.Get("reward1"));
      chapter.reward_item2 = ToU32(row.Get("reward2"));
      if (const std::string* image = row.Get("gerImage")) {
        chapter.boss_type_id = FindGerByCardImage(*image);
      }
      dojang_chapters_.push_back(std::move(chapter));
    }
  }

  // `xml/allbuy` is the price ladder of the generic 「买次数」 dialog
  // (PM_BuyChanceManager::initTemplate @0x11f146c reads id/costType/costArray).
  // PM_LayerDojangMain::onBuyChance @0x1465bdc always opens it with id 1, which
  // is the dojang's 200/400/600 diamond ladder; every row is kept so the same
  // lookup can serve the other modules later.
  if (const std::string text = ReadFile(decoded_dir + "/xml/allbuy"); !text.empty()) {
    for (const XmlRow& row : ParseXmlRows(text, "Buy")) {
      BuyChanceProto chance;
      chance.id = ToU32(row.Get("id"));
      if (chance.id == 0) continue;
      chance.cost_type = ToU32(row.Get("costType"));
      if (const std::string* list = row.Get("costArray")) {
        size_t pos = 0;
        while (pos <= list->size()) {
          const size_t comma = list->find(',', pos);
          const std::string piece =
              list->substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
          chance.prices.push_back(static_cast<uint32_t>(std::strtoul(piece.c_str(), nullptr, 10)));
          if (comma == std::string::npos) break;
          pos = comma + 1;
        }
      }
      if (chance.prices.empty()) continue;
      buy_chances_[chance.id] = std::move(chance);
    }
  }

  // Star boxes: the chapter page owns the mapping (chapter -> ordered reward
  // ids), the chapterreward table owns the contents. The page files also list
  // elite chapters (2001...) that chapterlist does not have; they are skipped
  // by the stage_index_ lookup.
  size_t box_count = 0;
  for (int page = 1; page <= 5; ++page) {
    const std::string text =
        ReadFile(decoded_dir + "/xml/chapter/chapterpage" + std::to_string(page));
    if (text.empty()) continue;
    // `<chapter id="1001" ...>` opens a block, `<reward id="10101" .../>` rows
    // inside its <rewards> section belong to it. ParseXmlRows would flatten the
    // nesting, so walk the text and remember the last chapter tag.
    size_t pos = 0;
    uint32_t chapter_id = 0;
    StageProto* stage = nullptr;
    while (pos < text.size()) {
      const size_t chapter_at = text.find("<chapter ", pos);
      const size_t reward_at = text.find("<reward ", pos);
      if (chapter_at == std::string::npos && reward_at == std::string::npos) break;
      if (chapter_at != std::string::npos &&
          (reward_at == std::string::npos || chapter_at < reward_at)) {
        const size_t close = text.find('>', chapter_at);
        if (close == std::string::npos) break;
        chapter_id = AttrU32(text.substr(chapter_at, close - chapter_at + 1), "id");
        const auto it = stage_index_.find(chapter_id);
        stage = it == stage_index_.end() ? nullptr : &stages_[it->second];
        pos = close + 1;
        continue;
      }
      const size_t close = text.find('>', reward_at);
      if (close == std::string::npos) break;
      const uint32_t reward_id = AttrU32(text.substr(reward_at, close - reward_at + 1), "id");
      // The pages overlap (chapterpage3 repeats 1001-1040 of chapterpage1), so a
      // chapter can list the same box twice; keep the first occurrence.
      if (stage != nullptr && reward_id != 0 &&
          std::find(stage->reward_ids.begin(), stage->reward_ids.end(), reward_id) ==
              stage->reward_ids.end()) {
        stage->reward_ids.push_back(reward_id);
      }
      pos = close + 1;
    }
  }

  // Boss boxes: one <bossreward chapterID="1001"><dungeon dungeonID="30002"> per
  // chapter, with the same reward rows as chapterreward. The dungeon is always
  // the last dungeon of the chapter.
  const std::string boss_text = ReadFile(decoded_dir + "/xml/chapter/boss_reward");
  size_t boss_pos = 0;
  size_t boss_count = 0;
  while (boss_pos < boss_text.size()) {
    const size_t open = boss_text.find("<bossreward ", boss_pos);
    if (open == std::string::npos) break;
    const size_t open_close = boss_text.find('>', open);
    if (open_close == std::string::npos) break;
    const size_t close = boss_text.find("</bossreward>", open_close);
    if (close == std::string::npos) break;
    const std::string block = boss_text.substr(open_close + 1, close - open_close - 1);
    const uint32_t chapter_id = AttrU32(boss_text.substr(open, open_close - open + 1), "chapterID");
    const auto stage_it = stage_index_.find(chapter_id);
    const size_t dungeon_open = block.find("<dungeon ");
    const size_t dungeon_close = block.find('>', dungeon_open == std::string::npos ? 0 : dungeon_open);
    if (stage_it != stage_index_.end() && dungeon_open != std::string::npos &&
        dungeon_close != std::string::npos) {
      StageProto& stage = stages_[stage_it->second];
      stage.boss_dungeon_id =
          AttrU32(block.substr(dungeon_open, dungeon_close - dungeon_open + 1), "dungeonID");
      for (const XmlRow& row : ParseXmlRows(block, "reward")) {
        RewardEntry entry;
        entry.type = static_cast<uint8_t>(ToU32(row.Get("rewardtype")));
        entry.value = ToU32(row.Get("rewardvalue"));
        entry.count = ToU32(row.Get("rewardnum"));
        if (entry.value == 0 || entry.count == 0) continue;
        stage.boss_rewards.push_back(entry);
      }
      if (stage.boss_dungeon_id != 0) ++boss_count;
    }
    boss_pos = close + 13;
  }

  const std::string reward_text = ReadFile(decoded_dir + "/xml/chapter/chapterreward");
  size_t pos = 0;
  while (pos < reward_text.size()) {
    const size_t open = reward_text.find("<chapterreward ", pos);
    if (open == std::string::npos) break;
    const size_t open_close = reward_text.find('>', open);
    if (open_close == std::string::npos) break;
    const size_t close = reward_text.find("</chapterreward>", open_close);
    if (close == std::string::npos) break;
    ChapterRewardProto reward;
    reward.id = AttrU32(reward_text.substr(open, open_close - open + 1), "rewardid");
    const std::string block = reward_text.substr(open_close + 1, close - open_close - 1);
    for (const XmlRow& row : ParseXmlRows(block, "reward")) {
      RewardEntry entry;
      entry.type = static_cast<uint8_t>(ToU32(row.Get("rewardtype")));
      entry.value = ToU32(row.Get("rewardvalue"));
      entry.count = ToU32(row.Get("rewardnum"));
      if (entry.value == 0 || entry.count == 0) continue;
      reward.entries.push_back(entry);
    }
    if (reward.id != 0) chapter_rewards_[reward.id] = std::move(reward);
    pos = close + 13;
  }

  // role_buyenergy is one <rolebuyenergy> block of <energybuy times="N" gold="P"/>
  // rows: the diamond price of each successive refill that day.
  const std::string energy_text = ReadFile(decoded_dir + "/xml/role_buyenergy");
  if (!energy_text.empty()) {
    std::vector<std::pair<uint32_t, uint32_t>> rows;
    for (const XmlRow& row : ParseXmlRows(energy_text, "energybuy")) {
      rows.emplace_back(ToU32(row.Get("times")), ToU32(row.Get("gold")));
    }
    if (!rows.empty()) {
      uint32_t max_times = 0;
      for (const auto& [times, price] : rows) max_times = std::max(max_times, times);
      energy_buy_prices_.assign(max_times + 1, 0);
      for (const auto& [times, price] : rows) energy_buy_prices_[times] = price;
    }
  }
  // 招财 (`<coinbug times="N" gold="P"/>` in the same role_buyenergy file):
  // the table has 501 rows (times 0..500), each `gold` being the diamond cost of
  // the N-th coin purchase of the day.
  if (!energy_text.empty()) {
    std::vector<std::pair<uint32_t, uint32_t>> rows;
    for (const XmlRow& row : ParseXmlRows(energy_text, "coinbug")) {
      rows.emplace_back(ToU32(row.Get("times")), ToU32(row.Get("gold")));
    }
    if (!rows.empty()) {
      uint32_t max_times = 0;
      for (const auto& [times, price] : rows) max_times = std::max(max_times, times);
      coin_buy_prices_.assign(max_times + 1, 0);
      for (const auto& [times, price] : rows) coin_buy_prices_[times] = price;
    }
  }

  // VIP purchase allowances (`xml/role_vip_config`, 25 rows level 0..24).
  const std::string vip_text = ReadFile(decoded_dir + "/xml/role_vip_config");
  if (!vip_text.empty()) {
    std::vector<std::pair<uint32_t, uint32_t>> rows;
    for (const XmlRow& row : ParseXmlRows(vip_text, "vip")) {
      rows.emplace_back(ToU32(row.Get("level")), ToU32(row.Get("coinbuymax")));
    }
    if (!rows.empty()) {
      uint32_t max_level = 0;
      for (const auto& [level, limit] : rows) max_level = std::max(max_level, level);
      vip_coin_buy_max_.assign(max_level + 1, 0);
      for (const auto& [level, limit] : rows) vip_coin_buy_max_[level] = limit;
    }
  }

  // Activity centre config (`xml/activatys`, plain XML rather than a .xb):
  // PM_ActivatyConfigure::init reads the root's `activatys` children and
  // PM_NodeSubActivatyEntry::init keys the entry icon CCB by `type`. The server
  // reuses the same `type` numbers as activityID on cs_activity_get_list.
  {
    const std::string activatys_text = ReadFile(decoded_dir + "/xml/activatys");
    for (const XmlRow& row : ParseXmlRows(activatys_text, "activaty")) {
      ActivityItemProto item;
      item.type = ToU32(row.Get("type"));
      if (item.type == 0) continue;
      item.need_level = ToU32(row.Get("level"));
      if (const std::string* name = row.Get("name")) item.name = *name;
      if (const std::string* ccbi = row.Get("activateccbi")) item.activate_ccbi = *ccbi;
      activity_items_.push_back(std::move(item));
    }
  }

  // Shops: xml/shop/shop lists each page's GoodsIDs, xml/shop/goods holds the
  // price/currency/limit and the <Reward> rows of every goods. The client owns
  // both tables (TK_ShopManager::initShopGoods), so the server only needs them
  // to resolve cs_shop_buy and to answer cs_shop_buy_num.
  const std::string goods_text = ReadFile(decoded_dir + "/xml/shop/goods");
  size_t goods_pos = 0;
  while (goods_pos < goods_text.size()) {
    const size_t open = goods_text.find("<GoodsItem ", goods_pos);
    if (open == std::string::npos) break;
    const size_t open_close = goods_text.find('>', open);
    if (open_close == std::string::npos) break;
    const size_t close = goods_text.find("</GoodsItem>", open_close);
    if (close == std::string::npos) break;
    const std::string head = goods_text.substr(open, open_close - open + 1);
    ShopGoodsProto goods;
    goods.id = AttrU32(head, "GoodsID");
    if (goods.id != 0) {
      const std::vector<XmlRow> head_rows = ParseXmlRows(head, "GoodsItem");
      if (!head_rows.empty()) {
        if (const std::string* name = head_rows.front().Get("GoodsName")) goods.name = *name;
      }
      goods.goods_type = static_cast<uint16_t>(AttrU32(head, "GoodsType"));
      goods.star = static_cast<uint8_t>(AttrU32(head, "Star"));
      goods.money_type = static_cast<uint8_t>(AttrU32(head, "MoneyType"));
      goods.price = AttrU32(head, "Price");
      // BuyNum is -1 for unlimited; AttrU32 wraps that to 0xFFFFFFFF.
      const uint32_t limit = AttrU32(head, "BuyNum");
      goods.limit = limit == 0xFFFFFFFFu ? -1 : static_cast<int32_t>(limit);
      const uint32_t vip = AttrU32(head, "needVipLevel");
      goods.need_vip = static_cast<int16_t>(vip == 0xFFFFFFFFu ? -1 : static_cast<int32_t>(vip));
      const std::string block = goods_text.substr(open_close + 1, close - open_close - 1);
      for (const XmlRow& row : ParseXmlRows(block, "Reward")) {
        RewardEntry entry;
        entry.type = static_cast<uint8_t>(ToU32(row.Get("RewardType")));
        entry.value = ToU32(row.Get("RewardValue"));
        entry.count = ToU32(row.Get("BuyNumOnce"));
        if (entry.value == 0 || entry.count == 0) continue;
        goods.rewards.push_back(entry);
      }
      shop_goods_.emplace(goods.id, std::move(goods));
    }
    goods_pos = close + 12;
  }

  // 扭蛋/宝箱商店 prices (`xml/shop/box`) and the item metadata its reward
  // pools need (`xml/item/item`). `box` is a flat table; item rows carry nested
  // `<Attribute>` children, so parse each `<Item ...>` block explicitly.
  {
    const std::string box_text = ReadFile(decoded_dir + "/xml/shop/box");
    for (const XmlRow& row : ParseXmlRows(box_text, "box")) {
      ShopBoxProto box;
      box.id = ToU32(row.Get("id"));
      box.cost1 = ToU32(row.Get("cost1"));
      box.cost10 = ToU32(row.Get("cost10"));
      if (box.id == 0) continue;
      shop_boxes_[box.id] = box;
    }
    const std::string item_text = ReadFile(decoded_dir + "/xml/item/item");
    size_t item_pos = 0;
    while ((item_pos = item_text.find("<Item", item_pos)) != std::string::npos) {
      const size_t after = item_pos + 5;  // strlen("<Item")
      if (after >= item_text.size() ||
          (item_text[after] != ' ' && item_text[after] != '\t' &&
           item_text[after] != '\r' && item_text[after] != '\n' &&
           item_text[after] != '>')) {
        item_pos = after;
        continue;
      }
      const size_t open_close = item_text.find('>', item_pos);
      if (open_close == std::string::npos) break;
      const bool self_closing = open_close > item_pos &&
                                item_text[open_close - 1] == '/';
      const std::string head =
          item_text.substr(item_pos, open_close - item_pos + 1);
      const std::vector<XmlRow> head_rows = ParseXmlRows(head, "Item");
      if (head_rows.empty()) {
        item_pos = open_close + 1;
        continue;
      }
      const XmlRow& row = head_rows.front();
      ItemProto item;
      item.id = ToU32(row.Get("Id"));
      item.type = static_cast<uint16_t>(ToU32(row.Get("Type")));
      item.star = static_cast<uint8_t>(ToU32(row.Get("Star")));
      item.sub_star = static_cast<uint8_t>(ToU32(row.Get("SubStar")));
      item.sub_type = static_cast<uint8_t>(ToU32(row.Get("SType")));
      item.rank_max = static_cast<uint8_t>(ToU32(row.Get("RankMax")));
      item.cost = ToU32(row.Get("Cost"));
      if (const std::string* name = row.Get("Name")) item.name = *name;
      size_t block_end = open_close + 1;
      if (!self_closing) {
        const size_t close = item_text.find("</Item>", open_close + 1);
        block_end = close == std::string::npos ? item_text.size() : close;
        const std::string_view body(item_text.data() + open_close + 1,
                                    block_end - (open_close + 1));
        for (const XmlRow& attr : ParseXmlRows(body, "Attribute")) {
          const uint32_t type = ToU32(attr.Get("Type"));
          if (type == 0 || type > 0xFFFFu) continue;
          ItemProto::AttributeProto attribute;
          attribute.type = static_cast<uint16_t>(type);
          attribute.value = ToU32(attr.Get("Value"));
          item.attributes.push_back(attribute);
        }
        item_pos = close == std::string::npos ? item_text.size() : close + 7;
      } else {
        item_pos = open_close + 1;
      }
      if (item.id == 0) continue;
      items_by_type_[item.type].push_back(item.id);
      items_[item.id] = std::move(item);
    }
    // M41 Alpha equipment diamond sockets (slice 32): xml/diamond_choose maps
    // the six Type 125..130 equipments to their accepted 131..136 chip types.
    {
      const std::string text = ReadFile(decoded_dir + "/xml/diamond_choose");
      const TsvTable table = ParseTsv(text);
      const int equip_col = table.ColumnIndex("equip");
      const int diamond_col = table.ColumnIndex("diamond1");
      if (equip_col >= 0 && diamond_col >= 0) {
        for (const auto& row : table.rows) {
          if (row.size() <= static_cast<size_t>(equip_col) ||
              row.size() <= static_cast<size_t>(diamond_col)) {
            continue;
          }
          const uint32_t equip = ToU32(&row[static_cast<size_t>(equip_col)]);
          const uint32_t diamond =
              ToU32(&row[static_cast<size_t>(diamond_col)]);
          if (equip == 0 || equip > 0xFFFF || diamond == 0 ||
              diamond > 0xFFFF) {
            continue;
          }
          alpha_diamond_choose_[static_cast<uint16_t>(equip)] =
              static_cast<uint16_t>(diamond);
        }
      }
    }
    // M41 Alpha equipment diamond reinforce cost (slice 34):
    // xml/item/diamond_quality maps quality ordinal (`id`) to chip star.
    {
      const std::string text =
          ReadFile(decoded_dir + "/xml/item/diamond_quality");
      const TsvTable table = ParseTsv(text);
      const int id_col = table.ColumnIndex("id");
      const int star_col = table.ColumnIndex("star");
      if (id_col >= 0 && star_col >= 0) {
        for (const auto& row : table.rows) {
          if (row.size() <= static_cast<size_t>(id_col) ||
              row.size() <= static_cast<size_t>(star_col)) {
            continue;
          }
          const uint32_t id = ToU32(&row[static_cast<size_t>(id_col)]);
          const uint32_t star = ToU32(&row[static_cast<size_t>(star_col)]);
          if (id == 0 || star == 0 || star > 255) continue;
          alpha_diamond_qualities_.push_back(
              AlphaDiamondQualityProto{id, static_cast<uint8_t>(star)});
        }
        std::sort(alpha_diamond_qualities_.begin(),
                  alpha_diamond_qualities_.end(),
                  [](const AlphaDiamondQualityProto& lhs,
                     const AlphaDiamondQualityProto& rhs) {
                    return lhs.id < rhs.id;
                  });
      }
    }
    // M41 Alpha equipment rank-up rates (slice 36):
    // xml/alpha_ger_equip/alphaequip_rankrate (`level`,`success`, per 10000)
    // and scroll_rate (`id`,`success`, per 10000 per selected scroll).
    {
      const std::string text =
          ReadFile(decoded_dir + "/xml/alpha_ger_equip/alphaequip_rankrate");
      const TsvTable table = ParseTsv(text);
      const int level_col = table.ColumnIndex("level");
      const int success_col = table.ColumnIndex("success");
      if (level_col >= 0 && success_col >= 0) {
        for (const auto& row : table.rows) {
          if (row.size() <= static_cast<size_t>(level_col) ||
              row.size() <= static_cast<size_t>(success_col)) {
            continue;
          }
          const uint32_t level = ToU32(&row[static_cast<size_t>(level_col)]);
          const uint32_t success =
              ToU32(&row[static_cast<size_t>(success_col)]);
          if (level == 0 || level > 0xFFFF || success == 0) continue;
          alpha_rank_rates_[static_cast<uint16_t>(level)] = success;
        }
      }
    }
    {
      const std::string text =
          ReadFile(decoded_dir + "/xml/alpha_ger_equip/scroll_rate");
      const TsvTable table = ParseTsv(text);
      const int id_col = table.ColumnIndex("id");
      const int success_col = table.ColumnIndex("success");
      if (id_col >= 0 && success_col >= 0) {
        for (const auto& row : table.rows) {
          if (row.size() <= static_cast<size_t>(id_col) ||
              row.size() <= static_cast<size_t>(success_col)) {
            continue;
          }
          const uint32_t id = ToU32(&row[static_cast<size_t>(id_col)]);
          const uint32_t success =
              ToU32(&row[static_cast<size_t>(success_col)]);
          if (id == 0 || success == 0) continue;
          alpha_scroll_rates_[id] = success;
        }
      }
    }
    // M41 Alpha equipment soul/洗灵 (slice 38):
    // xml/alpha_ger_equip/alphaequip_soul_information (`id`,`type`,`quality`).
    // The table prints the attribute in des1 ("神.暴击+6%"); derive the server
    // attr row from the family/quality ladder documented in catalog.hpp.
    {
      const std::string text = ReadFile(
          decoded_dir + "/xml/alpha_ger_equip/alphaequip_soul_information");
      const TsvTable table = ParseTsv(text);
      const int id_col = table.ColumnIndex("id");
      const int type_col = table.ColumnIndex("type");
      const int quality_col = table.ColumnIndex("quality");
      if (id_col >= 0 && type_col >= 0 && quality_col >= 0) {
        for (const auto& row : table.rows) {
          if (row.size() <= static_cast<size_t>(id_col) ||
              row.size() <= static_cast<size_t>(type_col) ||
              row.size() <= static_cast<size_t>(quality_col)) {
            continue;
          }
          const uint32_t id = ToU32(&row[static_cast<size_t>(id_col)]);
          const uint32_t type = ToU32(&row[static_cast<size_t>(type_col)]);
          const uint32_t quality =
              ToU32(&row[static_cast<size_t>(quality_col)]);
          if (id == 0 || id > 0xFFFF || type < 1 || type > 10 ||
              quality < 1 || quality > 3) {
            continue;
          }
          AlphaSoulProto soul;
          soul.id = static_cast<uint16_t>(id);
          soul.type = static_cast<uint8_t>(type);
          soul.quality = static_cast<uint8_t>(quality);
          if (type <= 3) {
            soul.attr_type = 113;  // 神暴击率
            soul.attr_value =
                static_cast<uint32_t>(quality * 300u + 300u);
          } else if (type <= 6) {
            soul.attr_type = 107;  // 神攻击%
            soul.attr_value =
                static_cast<uint32_t>(quality * 300u + 300u);
          } else if (type <= 8) {
            soul.attr_type = 108;  // 神生命%
            soul.attr_value =
                static_cast<uint32_t>(quality * 300u + 300u);
          } else if (type == 9) {
            soul.attr_type = 115;  // 神控制命中
            soul.attr_value =
                static_cast<uint32_t>(quality * 3u + 3u);
          } else {
            soul.attr_type = 116;  // 神控制闪避
            soul.attr_value =
                static_cast<uint32_t>(quality * 3u + 3u);
          }
          alpha_souls_.push_back(soul);
        }
        std::sort(alpha_souls_.begin(), alpha_souls_.end(),
                  [](const AlphaSoulProto& lhs, const AlphaSoulProto& rhs) {
                    return lhs.id < rhs.id;
                  });
        for (size_t i = 0; i < alpha_souls_.size(); ++i) {
          alpha_soul_index_[alpha_souls_[i].id] = i;
        }
      }
    }
    // M41 日常奖励面板: xml/item/reward_daily (`reward id`) and
    // xml/item/reward_title (`reward Id`) share `<values type value number>`
    // rows. Type 1 is an item/currency, type 2 a spirit template.
    auto parse_reward_map = [&decoded_dir](
                                const std::string& path, const char* id_attr,
                                bool allow_zero_id,
                                std::unordered_map<uint32_t, std::vector<RewardEntry>>* out) {
      const std::string text = ReadFile(decoded_dir + "/" + path);
      size_t pos = 0;
      while ((pos = text.find("<reward", pos)) != std::string::npos) {
        const size_t tag_end = text.find('>', pos);
        if (tag_end == std::string::npos) break;
        const size_t after = pos + 7;  // strlen("<reward")
        const char delim = text[after];
        if (delim != ' ' && delim != '\t' && delim != '\r' && delim != '\n' && delim != '>') {
          pos = after;
          continue;
        }
        const std::vector<XmlRow> heads =
            ParseXmlRows(std::string_view(text).substr(pos, tag_end - pos + 1), "reward");
        pos = tag_end + 1;
        if (heads.empty()) continue;
        const uint32_t id = ToU32(heads.front().Get(id_attr));
        const size_t close = text.find("</reward>", pos);
        const size_t block_end = close == std::string::npos ? text.size() : close;
        if (id != 0 || allow_zero_id) {
          auto& entries = (*out)[id];
          for (const XmlRow& row :
               ParseXmlRows(std::string_view(text).substr(pos, block_end - pos), "values")) {
            RewardEntry entry;
            entry.type = static_cast<uint8_t>(ToU32(row.Get("type")));
            entry.value = ToU32(row.Get("value"));
            entry.count = ToU32(row.Get("number"));
            if (entry.value == 0 || entry.count == 0) continue;
            entries.push_back(entry);
          }
        }
        if (close == std::string::npos) break;
        pos = close + 9;  // strlen("</reward>")
      }
    };
    parse_reward_map("xml/item/reward_daily", "id", false, &daily_rewards_);
    parse_reward_map("xml/item/reward_title", "Id", true, &title_rewards_);
    // xml/saleitem is a one-column TSV after three header rows (`saleitem` /
    // `物品id` / `INT`). Only numeric data rows name sellable items.
    // M41 技能宝石合成: xml/item/skillstone chains 3101 -> 3102 -> 3201 ...
    // through NextID/PreID; three copies of a row's gem combine into NextID and
    // pay the target row's coin.
    const std::string skillstone_text =
        ReadFile(decoded_dir + "/xml/item/skillstone");
    for (const XmlRow& row : ParseXmlRows(skillstone_text, "skillstone")) {
      SkillStoneProto stone;
      stone.id = ToU32(row.Get("id"));
      stone.next_id = ToU32(row.Get("NextID"));
      stone.pre_id = ToU32(row.Get("PreID"));
      stone.coin = ToU32(row.Get("coin"));
      if (stone.id == 0) continue;
      skill_stones_[stone.id] = stone;
    }
    // M41 专属装备升级经验: xml/ger_exclusive/equip_exp rows
    // `id star_id level max_exp acc_exp` for star 4..7, level 1..100.
    const TsvTable exclusive_exp = ParseTsv(
        ReadFile(decoded_dir + "/xml/ger_exclusive/equip_exp"));
    for (const std::vector<std::string>& row : exclusive_exp.rows) {
      if (row.size() < 3) continue;
      const uint32_t star =
          static_cast<uint32_t>(std::strtoul(row[1].c_str(), nullptr, 10));
      const uint32_t level =
          static_cast<uint32_t>(std::strtoul(row[2].c_str(), nullptr, 10));
      if (star < 4 || star > 7 || level == 0 || level > 0xFFFF) continue;
      ExclusiveEquipLevelProto proto;
      proto.star = static_cast<uint8_t>(star);
      proto.level = static_cast<uint16_t>(level);
      proto.max_exp =
          row.size() > 3
              ? static_cast<uint32_t>(std::strtoul(row[3].c_str(), nullptr, 10))
              : 0;
      proto.acc_exp =
          row.size() > 4
              ? static_cast<uint32_t>(std::strtoul(row[4].c_str(), nullptr, 10))
              : 0;
      exclusive_equip_levels_[proto.star][proto.level] = proto;
      if (proto.level > exclusive_equip_max_levels_[proto.star]) {
        exclusive_equip_max_levels_[proto.star] = proto.level;
      }
    }
    const TsvTable sale_items =
        ParseTsv(ReadFile(decoded_dir + "/xml/saleitem"));
    for (const std::vector<std::string>& row : sale_items.rows) {
      if (row.empty() || row[0].empty() ||
          !std::all_of(row[0].begin(), row[0].end(),
                       [](unsigned char c) { return std::isdigit(c) != 0; })) {
        continue;
      }
      const uint32_t item_id =
          static_cast<uint32_t>(std::strtoul(row[0].c_str(), nullptr, 10));
      if (item_id != 0) sale_item_ids_.insert(item_id);
    }
    // M41 equipment reinforcement cost tables. The level-keyed XML tables are
    // indexed by the item's *current* level (the client's 1-based
    // ItemData::getItemLevel), and the ratios multiply the base cost the same
    // way ItemManager::getEnhanceItemCostByUID does.
    auto load_level_costs = [&](const char* file,
                                std::unordered_map<uint16_t, uint32_t>* out) {
      const std::string text =
          ReadFile(decoded_dir + "/xml/description/" + file);
      for (const XmlRow& row : ParseXmlRows(text, "level")) {
        const uint16_t level =
            static_cast<uint16_t>(ToU32(row.Get("value")));
        if (level == 0) continue;
        (*out)[level] = ToU32(row.Get("exp"));
      }
    };
    load_level_costs("enhance_level_cost", &enhance_level_costs_);
    load_level_costs("enhance_level_cost_pink", &enhance_level_costs_pink_);
    load_level_costs("enhance_trianer_level_cost",
                     &enhance_trainer_level_costs_);
    load_level_costs("enhance_pink_trianer_level_cost",
                     &enhance_pink_trainer_level_costs_);
    load_level_costs("accelerate_consume", &accelerate_consume_costs_);
    load_level_costs("accelerate_consume_pink",
                     &accelerate_consume_pink_costs_);
    const std::string item_type_text =
        ReadFile(decoded_dir + "/xml/description/itemtype");
    for (const XmlRow& row : ParseXmlRows(item_type_text, "ItemType")) {
      const uint16_t type = static_cast<uint16_t>(ToU32(row.Get("Type")));
      const std::string* ratio = row.Get("EnhanceCostRatio");
      if (type == 0 || ratio == nullptr) continue;
      item_type_enhance_ratios_[type] =
          static_cast<uint16_t>(ToU32(ratio));
    }
    const std::string star_ratio_text =
        ReadFile(decoded_dir + "/xml/description/enhance_star_ratio");
    for (const XmlRow& row : ParseXmlRows(star_ratio_text, "star")) {
      const uint8_t star = static_cast<uint8_t>(ToU32(row.Get("num")));
      if (star == 0) continue;
      enhance_star_ratios_[star] =
          static_cast<uint16_t>(ToU32(row.Get("EnhanceCostRatio")));
    }
    const std::string super_equip_text =
        ReadFile(decoded_dir + "/xml/item/super_equip");
    for (const XmlRow& row : ParseXmlRows(super_equip_text, "item")) {
      const std::string* id = row.Get("itemid");
      if (id == nullptr) continue;
      const uint32_t item_id = ToU32(id);
      if (item_id != 0) pink_equips_.insert(item_id);
    }
    // M41 pink-equipment refine (cs_item_up_rank_pink 0x29B6):
    // PM_NodePinkEquipmentTrainEnhance::initConfig picks one of the six
    // `<ranklevel levelid needexp>` tables from the target Type/SubStar, and
    // ItemManager::initPinkEquip loads the matching material exp maps:
    // super_equip_rank_cost, super_stone_rank_cost,
    // super_trainer_equip_rank_cost and blackgold_equip_rank_cost (keyed by
    // target equipment id plus material id).
    {
      auto load_rank_levels = [&](const char* path, PinkRankKind kind) {
        const std::string text = ReadFile(decoded_dir + path);
        std::vector<PinkRankLevelProto>& rows =
            pink_rank_levels_[static_cast<size_t>(kind)];
        for (const XmlRow& row : ParseXmlRows(text, "ranklevel")) {
          PinkRankLevelProto proto;
          proto.level = static_cast<uint8_t>(ToU32(row.Get("levelid")));
          proto.need_exp = ToU32(row.Get("needexp"));
          rows.push_back(proto);
        }
        std::sort(rows.begin(), rows.end(),
                  [](const PinkRankLevelProto& a,
                     const PinkRankLevelProto& b) {
                    return a.level < b.level;
                  });
      };
      load_rank_levels("/xml/item/super_equip_rank_level",
                       PinkRankKind::kSuperEquip);
      load_rank_levels("/xml/item/super_speed_equip_rank_level",
                       PinkRankKind::kSpeed);
      load_rank_levels("/xml/item/blackgold_equip_rank_level",
                       PinkRankKind::kBlackgold);
      load_rank_levels("/xml/item/super_stone_equip_rank_level",
                       PinkRankKind::kStoneEquip);
      load_rank_levels("/xml/item/super_stone_essence_rank_level",
                       PinkRankKind::kStoneEssence);
      load_rank_levels("/xml/item/super_trainer_equip_rank_level",
                       PinkRankKind::kTrainer);
      auto load_material_costs = [&](const char* path, const char* row_tag,
                                     std::unordered_map<uint32_t, uint32_t>* out) {
        const std::string text = ReadFile(decoded_dir + path);
        for (const XmlRow& row : ParseXmlRows(text, row_tag)) {
          const uint32_t material_id = ToU32(row.Get("itemid"));
          const uint32_t exp = ToU32(row.Get("exp"));
          if (material_id == 0 || exp == 0) continue;
          (*out)[material_id] = exp;
        }
      };
      load_material_costs("/xml/item/super_equip_rank_cost", "material",
                          &pink_equip_rank_costs_);
      load_material_costs("/xml/item/super_stone_rank_cost", "material",
                          &pink_stone_rank_costs_);
      load_material_costs("/xml/item/super_trainer_equip_rank_cost",
                          "trainer", &pink_trainer_rank_costs_);
      const std::string blackgold_text =
          ReadFile(decoded_dir + "/xml/item/blackgold_equip_rank_cost");
      size_t blackgold_pos = 0;
      while ((blackgold_pos = blackgold_text.find("<material ", blackgold_pos)) !=
             std::string::npos) {
        const size_t open_end = blackgold_text.find('>', blackgold_pos);
        if (open_end == std::string::npos) break;
        const std::string head =
            blackgold_text.substr(blackgold_pos, open_end - blackgold_pos + 1);
        const std::vector<XmlRow> heads = ParseXmlRows(head, "material");
        const size_t close =
            blackgold_text.find("</material>", open_end + 1);
        if (heads.empty() || close == std::string::npos) {
          blackgold_pos = open_end + 1;
          continue;
        }
        const uint32_t material_id = ToU32(heads.front().Get("itemid"));
        const uint32_t exp = ToU32(heads.front().Get("exp"));
        const std::string block =
            blackgold_text.substr(open_end + 1, close - open_end - 1);
        if (material_id != 0 && exp != 0) {
          for (const XmlRow& equip_row : ParseXmlRows(block, "equip")) {
            const uint32_t target_id = ToU32(equip_row.Get("itemid"));
            if (target_id == 0) continue;
            pink_blackgold_rank_costs_[target_id][material_id] = exp;
          }
        }
        blackgold_pos = close + 11;
      }
    }
    // xml/pink_equip_starup_idmap + xml/pink_equip_starup: pink-equipment
    // up-star (cs_item_up_star 0x5B0F). `getUpStarConfigID` reads the
    // `tableid` column of the idmap for the item id and looks up
    // `tableid * 100 + level` in the cost table; cost_item 0 means max level.
    {
      const TsvTable idmap = ParseTsv(
          ReadFile(decoded_dir + "/xml/pink_equip_starup_idmap"));
      const int item_col = idmap.ColumnIndex("Qitemid");
      const int table_col = idmap.ColumnIndex("tableid");
      if (item_col >= 0 && table_col >= 0) {
        for (const auto& row : idmap.rows) {
          if (row.size() <= static_cast<size_t>(item_col) ||
              row.size() <= static_cast<size_t>(table_col)) {
            continue;
          }
          const uint32_t item_id = ToU32(&row[static_cast<size_t>(item_col)]);
          const uint32_t table_id = ToU32(&row[static_cast<size_t>(table_col)]);
          if (item_id == 0 || table_id == 0 || table_id > 0xFFFF) continue;
          pink_equip_starup_table_[item_id] =
              static_cast<uint16_t>(table_id);
        }
      }
      const TsvTable costs =
          ParseTsv(ReadFile(decoded_dir + "/xml/pink_equip_starup"));
      const int id_col = costs.ColumnIndex("id");
      const int cost_item_col = costs.ColumnIndex("cost_item");
      const int cost_num_col = costs.ColumnIndex("cost_num");
      if (id_col >= 0 && cost_item_col >= 0 && cost_num_col >= 0) {
        for (const auto& row : costs.rows) {
          if (row.size() <= static_cast<size_t>(id_col) ||
              row.size() <= static_cast<size_t>(cost_item_col) ||
              row.size() <= static_cast<size_t>(cost_num_col)) {
            continue;
          }
          const uint32_t config_id = ToU32(&row[static_cast<size_t>(id_col)]);
          if (config_id == 0) continue;
          pink_equip_starup_costs_[config_id] = PinkUpStarCostProto{
              ToU32(&row[static_cast<size_t>(cost_item_col)]),
              ToU32(&row[static_cast<size_t>(cost_num_col)])};
        }
      }
    }
    // xml/item/EnchantConsume: target level -> {counsumeStoneNum, ConsumeItem x2}.
    // The client reads this in PM_EnchantManage::initEnchantConsumeXml and
    // indexes it by the enchant level being reached (1-based, max 20).
    {
      const std::string consume_text =
          ReadFile(decoded_dir + "/xml/item/EnchantConsume");
      size_t pos = 0;
      while ((pos = consume_text.find("<level", pos)) != std::string::npos) {
        const size_t open_end = consume_text.find('>', pos);
        if (open_end == std::string::npos) break;
        const size_t close = consume_text.find("</level>", open_end);
        if (close == std::string::npos) break;
        const std::string block =
            consume_text.substr(pos, close + 8 - pos);
        const std::string head =
            consume_text.substr(pos, open_end - pos + 1);
        pos = close + 8;
        const std::vector<XmlRow> heads = ParseXmlRows(head, "level");
        EnchantConsumeProto proto;
        uint8_t level = 0;
        if (!heads.empty()) {
          const std::string* value = heads.front().Get("value");
          if (value != nullptr) level = static_cast<uint8_t>(ToU32(value));
          const std::string* stones = heads.front().Get("counsumeStoneNum");
          if (stones != nullptr) {
            proto.stone_count = static_cast<uint8_t>(ToU32(stones));
          }
        }
        for (const XmlRow& row : ParseXmlRows(block, "ConsumeItem")) {
          EnchantConsumeItemProto item;
          const std::string* id = row.Get("itemtypeid");
          const std::string* count = row.Get("number");
          if (id != nullptr) item.item_id = ToU32(id);
          if (count != nullptr) item.count = ToU32(count);
          if (item.item_id != 0) proto.items.push_back(item);
        }
        if (level != 0) enchant_consumes_[level] = std::move(proto);
      }
    }
    // M41 equipment up-rank cost tables: cumulative coin/reputation per
    // [star 1..7][quality 0..10]. `trainer_item_rank` and
    // `accelerate_rank` are byte-identical in this build, but keep them
    // separate so a future table change is picked up per equipment family.
    auto load_rank_costs = [&](const char* file, const char* cost_attr,
                               std::array<std::array<uint32_t, 11>, 8>* out) {
      const std::string text = ReadFile(decoded_dir + "/xml/item/" + file);
      for (const XmlRow& row : ParseXmlRows(text, "rank")) {
        const uint32_t star = ToU32(row.Get("star"));
        const uint32_t quality = ToU32(row.Get("quality"));
        if (star == 0 || star > 7 || quality > 10) continue;
        (*out)[star][quality] = ToU32(row.Get(cost_attr));
      }
    };
    load_rank_costs("item_rank", "coin", &item_rank_costs_);
    load_rank_costs("trainer_item_rank", "reputation", &trainer_rank_costs_);
    load_rank_costs("accelerate_rank", "reputation", &accelerate_rank_costs_);
    // M41 legendary forge: xml/description/legendary_item maps a pink precursor
    // (`item`) to its legendary result (`legitem`) and names the consume list
    // (`costtype`; -1 marks the reverse/already-legendary rows), while
    // xml/legendary holds the `<legendary typeID>` consume blocks. The client
    // reads both via PM_LegendManager and PM_NodeEquipmentTrainLayerLegendMain.
    {
      const std::string transform_text =
          ReadFile(decoded_dir + "/xml/description/legendary_item");
      for (const XmlRow& row : ParseXmlRows(transform_text, "item")) {
        LegendaryTransformProto proto;
        proto.item_id = ToU32(row.Get("item"));
        proto.leg_item_id = ToU32(row.Get("legitem"));
        proto.cost_type = static_cast<int16_t>(ToI32(row.Get("costtype")));
        if (proto.item_id == 0 || proto.leg_item_id == 0) continue;
        legendary_transforms_[proto.item_id] = proto;
      }
      const std::string consume_text =
          ReadFile(decoded_dir + "/xml/legendary");
      size_t pos = 0;
      while ((pos = consume_text.find("<legendary ", pos)) !=
             std::string::npos) {
        const size_t open_end = consume_text.find('>', pos);
        if (open_end == std::string::npos) break;
        const size_t close = consume_text.find("</legendary>", open_end);
        if (close == std::string::npos) break;
        const std::string block =
            consume_text.substr(pos, close + 12 - pos);
        const std::vector<XmlRow> heads =
            ParseXmlRows(block.substr(0, open_end - pos + 1), "legendary");
        pos = close + 12;
        if (heads.empty()) continue;
        const uint32_t type_id = ToU32(heads.front().Get("typeID"));
        if (type_id == 0 || type_id > 0xFFFF) continue;
        std::vector<LegendaryConsumeProto> consumes;
        for (const XmlRow& row : ParseXmlRows(block, "consume")) {
          LegendaryConsumeProto consume;
          consume.item_id = ToU32(row.Get("itemId"));
          consume.num = ToU32(row.Get("num"));
          if (consume.item_id != 0 && consume.num != 0) {
            consumes.push_back(consume);
          }
        }
        legendary_consumes_[static_cast<uint16_t>(type_id)] =
            std::move(consumes);
      }
    }
    // M41 perfect refine: xml/item/rank_item_perfect has 36 Item blocks
    // (10719..10730, 10750..10755 and legendary 10769..10786) each carrying
    // five normal stages (rank 1..5) with coin/rankstone/item counts plus
    // optional legendary stages (legendary=101..105) owned by 0x29B0. Parse
    // only the normal stages here; AttrU32 is safe because the normal consume
    // tag has explicit coin/rankstone/standalone item attributes.
    {
      const std::string text =
          ReadFile(decoded_dir + "/xml/item/rank_item_perfect");
      size_t pos = 0;
      while ((pos = text.find("<Item ", pos)) != std::string::npos) {
        const size_t open_end = text.find('>', pos);
        if (open_end == std::string::npos) break;
        const std::string item_tag =
            text.substr(pos, open_end - pos + 1);
        uint32_t item_id = AttrU32(item_tag, "Id");
        if (item_id == 0) item_id = AttrU32(item_tag, "ID");
        const size_t close = text.find("</Item>", open_end);
        if (close == std::string::npos) break;
        const std::string block =
            text.substr(open_end + 1, close - open_end - 1);
        pos = close + 7;
        if (item_id == 0) continue;
        size_t stage_pos = 0;
        while ((stage_pos = block.find("<stage", stage_pos)) !=
               std::string::npos) {
          const size_t stage_open = block.find('>', stage_pos);
          if (stage_open == std::string::npos) break;
          const std::string stage_tag =
              block.substr(stage_pos, stage_open - stage_pos + 1);
          const size_t stage_close = block.find("</stage>", stage_open);
          if (stage_close == std::string::npos) break;
          const std::string stage_body =
              block.substr(stage_open + 1, stage_close - stage_open - 1);
          stage_pos = stage_close + 8;
          const uint32_t stage_rank = AttrU32(stage_tag, "rank");
          const uint32_t legendary_rank = AttrU32(stage_tag, "legendary");
          const size_t consume_pos = stage_body.find("<consume");
          if (consume_pos == std::string::npos) continue;
          const size_t consume_end = stage_body.find('>', consume_pos);
          if (consume_end == std::string::npos) continue;
          const std::string consume_tag =
              stage_body.substr(consume_pos, consume_end - consume_pos + 1);
          if (legendary_rank >= 100) {
            PerfectLegendStepProto step;
            step.legendary_rank = static_cast<uint8_t>(legendary_rank);
            step.need_rank = static_cast<uint8_t>(AttrU32(stage_tag, "needrank"));
            for (size_t i = 0; i < step.phy.size(); ++i) {
              const std::string name = "phyitem" + std::to_string(i + 1);
              step.phy[i] = AttrU32(consume_tag, name);
              const std::string mname = "magitem" + std::to_string(i + 1);
              step.mag[i] = AttrU32(consume_tag, mname);
            }
            perfect_legend_steps_[item_id].push_back(step);
            continue;
          }
          if (stage_rank == 0 || stage_rank > 5) continue;
          if (consume_tag.find("coin") == std::string::npos ||
              consume_tag.find("rankstone") == std::string::npos) {
            continue;
          }
          PerfectEnhanceStepProto step;
          step.rank = static_cast<uint8_t>(stage_rank);
          step.coin = AttrU32(consume_tag, "coin");
          step.rankstone = AttrU32(consume_tag, "rankstone");
          step.material_count = AttrU32(consume_tag, " item");
          if (step.material_count == 0) {
            step.material_count = AttrU32(consume_tag, "\titem");
          }
          perfect_enhance_steps_[item_id].push_back(step);
        }
        auto& steps = perfect_enhance_steps_[item_id];
        std::sort(steps.begin(), steps.end(),
                  [](const PerfectEnhanceStepProto& a,
                     const PerfectEnhanceStepProto& b) {
                    return a.rank < b.rank;
                  });
        auto& legend_steps = perfect_legend_steps_[item_id];
        std::sort(legend_steps.begin(), legend_steps.end(),
                  [](const PerfectLegendStepProto& a,
                     const PerfectLegendStepProto& b) {
                    return a.legendary_rank < b.legendary_rank;
                  });
      }
    }
    // M41 god forge (cs_item_god_forge 0x29B8): the three tables all map a
    // source equipment/stone id to its upgraded id plus one material stack.
    // transformpink is XML (`itemid`/`pinkitemid` + one `reward` child), while
    // blackgold_forge and pink_trainer_pink are 3-header-line TSVs.
    {
      const std::string text =
          ReadFile(decoded_dir + "/xml/item/transformpink");
      size_t pos = 0;
      while ((pos = text.find("<item ", pos)) != std::string::npos) {
        const size_t open_end = text.find('>', pos);
        if (open_end == std::string::npos) break;
        const std::string tag = text.substr(pos, open_end - pos + 1);
        const size_t close = text.find("</item>", open_end);
        if (close == std::string::npos) break;
        const std::string block =
            text.substr(open_end + 1, close - open_end - 1);
        pos = close + 7;
        ForgeRecipeProto recipe;
        recipe.old_item_id = AttrU32(tag, "itemid");
        recipe.new_item_id = AttrU32(tag, "pinkitemid");
        const size_t reward = block.find("<reward ");
        if (reward != std::string::npos) {
          const size_t reward_end = block.find('>', reward);
          if (reward_end != std::string::npos) {
            const std::string rtag =
                block.substr(reward, reward_end - reward + 1);
            recipe.material_id = AttrU32(rtag, "itemid");
            recipe.material_count = AttrU32(rtag, "itemnum");
          }
        }
        recipe.kind = 1;
        if (recipe.old_item_id != 0 && recipe.new_item_id != 0 &&
            recipe.material_id != 0 && recipe.material_count != 0) {
          forge_recipes_.emplace(recipe.old_item_id, recipe);
        }
      }
      const auto load_tsv_forge = [&](const char* file, uint8_t kind) {
        std::istringstream lines(
            ReadFile(decoded_dir + "/xml/" + file));
        std::string line;
        while (std::getline(lines, line)) {
          if (line.empty() ||
              std::isdigit(static_cast<unsigned char>(line[0])) == 0) {
            continue;
          }
          std::vector<std::string> cols;
          size_t start = 0;
          while (start <= line.size()) {
            const size_t tab = line.find('\t', start);
            if (tab == std::string::npos) {
              cols.push_back(line.substr(start));
              break;
            }
            cols.push_back(line.substr(start, tab - start));
            start = tab + 1;
          }
          if (cols.size() < 4) continue;
          ForgeRecipeProto recipe;
          recipe.old_item_id = ToU32(&cols[0]);
          recipe.new_item_id = ToU32(&cols[1]);
          recipe.material_id = ToU32(&cols[2]);
          recipe.material_count = ToU32(&cols[3]);
          recipe.kind = kind;
          if (recipe.old_item_id != 0 && recipe.new_item_id != 0 &&
              recipe.material_id != 0 && recipe.material_count != 0) {
            forge_recipes_.emplace(recipe.old_item_id, recipe);
          }
        }
      };
      load_tsv_forge("blackgold_forge", 2);
      load_tsv_forge("pink_trainer_pink", 3);
    }
    // M41 rune refine (cs_item_stone_uprank 0x29A8): cumulative coin table
    // split into <stone> (old/second-kind runes) and <stoneessence> (essences),
    // plus the two exp-level tables with their XML order preserved.
    {
      const std::string consume_text =
          ReadFile(decoded_dir + "/xml/item/stone_level_consume");
      const auto load_consume_section = [&](const char* open,
                                            const char* close,
                                            std::vector<StoneEnhanceCostProto>* out) {
        size_t start = consume_text.find(open);
        if (start == std::string::npos) return;
        start += std::string(open).size();
        size_t end = consume_text.find(close, start);
        if (end == std::string::npos) end = consume_text.size();
        for (const XmlRow& row :
             ParseXmlRows(std::string_view(consume_text).substr(
                              start, end - start),
                          "rank")) {
          StoneEnhanceCostProto cost;
          cost.star = static_cast<uint8_t>(ToU32(row.Get("star")));
          cost.ranks = static_cast<uint8_t>(ToU32(row.Get("ranks")));
          cost.coin = ToU32(row.Get("coin"));
          if (cost.star == 0 || cost.ranks == 0) continue;
          out->push_back(cost);
        }
      };
      load_consume_section("<stone>", "</stone>", &stone_costs_);
      load_consume_section("<stoneessence>", "</stoneessence>",
                           &stone_essence_costs_);

      const auto load_exp_table = [&](const char* file,
                                      std::vector<StoneExpProto>* out) {
        const std::string text = ReadFile(decoded_dir + file);
        for (const XmlRow& row : ParseXmlRows(text, "level")) {
          StoneExpProto proto;
          proto.level = static_cast<uint8_t>(ToU32(row.Get("value")));
          proto.star = static_cast<uint8_t>(ToU32(row.Get("star")));
          proto.second_kind = static_cast<uint8_t>(ToU32(row.Get("type")));
          proto.is_pink = static_cast<uint8_t>(ToU32(row.Get("ispink")));
          proto.is_god = static_cast<uint8_t>(ToU32(row.Get("isgod")));
          proto.exp = ToU32(row.Get("exp"));
          if (proto.level == 0 || proto.star == 0) continue;
          out->push_back(proto);
        }
      };
      load_exp_table("/xml/item/stone_exp", &stone_exp_);
      load_exp_table("/xml/item/stone_essence_exp", &stone_essence_exp_);
    }
    // M41 treasure refine (cs_item_eat 0x2989): cumulative rank thresholds
    // from xml/item/treasure_exp (`exp` for normal stars, `exp5` for star 5).
    {
      const std::string treasure_text =
          ReadFile(decoded_dir + "/xml/item/treasure_exp");
      for (const XmlRow& row : ParseXmlRows(treasure_text, "level")) {
        const uint8_t level =
            static_cast<uint8_t>(ToU32(row.Get("value")));
        if (level >= treasure_exp_.size()) continue;
        treasure_exp_[level] =
            static_cast<uint16_t>(ToU32(row.Get("exp")));
        treasure_exp5_[level] =
            static_cast<uint16_t>(ToU32(row.Get("exp5")));
      }
    }
    const std::string speed_text =
        ReadFile(decoded_dir + "/xml/item/bg_speed_equip");
    {
      std::istringstream lines(speed_text);
      std::string line;
      while (std::getline(lines, line)) {
        if (line.empty() ||
            std::isdigit(static_cast<unsigned char>(line[0])) == 0) {
          continue;
        }
        const size_t first_tab = line.find('\t');
        if (first_tab == std::string::npos) continue;
        const size_t second_tab = line.find('\t', first_tab + 1);
        if (second_tab == std::string::npos) continue;
        const std::string id_text = line.substr(0, first_tab);
        const std::string rate_text =
            line.substr(first_tab + 1, second_tab - first_tab - 1);
        const size_t third_tab = line.find('\t', second_tab + 1);
        const std::string rank_rate_text =
            line.substr(second_tab + 1,
                        third_tab == std::string::npos
                            ? std::string::npos
                            : third_tab - second_tab - 1);
        const uint32_t item_id = ToU32(&id_text);
        if (item_id == 0) continue;
        bg_speed_equip_level_rates_[item_id] =
            static_cast<uint16_t>(ToU32(&rate_text));
        bg_speed_equip_rank_rates_[item_id] = ToU32(&rank_rate_text);
      }
    }
  }

  const std::string shop_text = ReadFile(decoded_dir + "/xml/shop/shop");
  size_t shop_pos = 0;
  while (shop_pos < shop_text.size()) {
    const size_t open = shop_text.find("<ShopItem ", shop_pos);
    if (open == std::string::npos) break;
    const size_t open_close = shop_text.find('>', open);
    if (open_close == std::string::npos) break;
    const size_t close = shop_text.find("</ShopItem>", open_close);
    if (close == std::string::npos) break;
    const std::string head = shop_text.substr(open, open_close - open + 1);
    ShopProto shop;
    shop.id = AttrU32(head, "ShopId");
    if (const std::vector<XmlRow> head_rows = ParseXmlRows(head, "ShopItem");
        !head_rows.empty()) {
      if (const std::string* name = head_rows.front().Get("ShopName")) shop.name = *name;
    }
    const std::string block = shop_text.substr(open_close + 1, close - open_close - 1);
    size_t id_pos = 0;
    while ((id_pos = block.find("<GoodsID>", id_pos)) != std::string::npos) {
      const size_t id_close = block.find("</GoodsID>", id_pos);
      if (id_close == std::string::npos) break;
      const uint32_t goods_id = static_cast<uint32_t>(
          std::strtoul(block.substr(id_pos + 9, id_close - id_pos - 9).c_str(), nullptr, 10));
      const auto goods_it = shop_goods_.find(goods_id);
      if (goods_id != 0 && goods_it != shop_goods_.end()) {
        goods_it->second.shop_id = shop.id;
        shop.goods_ids.push_back(goods_id);
      }
      id_pos = id_close + 10;
    }
    if (shop.id != 0) {
      shop_index_[shop.id] = shops_.size();
      shops_.push_back(std::move(shop));
    }
    shop_pos = close + 11;
  }
  // The client synthesizes two encounter shops in TK_ShopManager::initShopData:
  // the mystery shop 0x1a0a (6666) and the guild-coin shop 50000. The goods rows
  // no table shop claims are their rotating pools: MoneyType 2/3 (金币/徽章)
  // belong to the mystery shop and MoneyType 6 (公会货币) to shop 50000.
  size_t mystery_pool = 0;
  size_t union_coin_pool = 0;
  for (auto& [goods_id, goods] : shop_goods_) {
    (void)goods_id;
    if (goods.shop_id != 0) continue;
    if (goods.money_type == 6) {
      goods.shop_id = kShopUnionCoinId;
      ++union_coin_pool;
    } else if (goods.money_type == 2 || goods.money_type == 3) {
      goods.shop_id = kShopMysteryId;
      ++mystery_pool;
    }
  }
  if (mystery_pool != 0 || union_coin_pool != 0) {
    std::printf("[catalog] synthesized shop pools: mystery 0x%x=%zu, union %u=%zu\n",
                kShopMysteryId, mystery_pool, kShopUnionCoinId, union_coin_pool);
  }

  // 新签到 (xml/sign, function type 818). PM_NewDailyRewardDataManager::
  // initDailyXml @0x12408d0 reads `<signs>`; each `<sign day type price>` owns
  // its `<reward rewardtype rewardvalue rewardnum/>` rows. The client renders the
  // day cards from this table itself, so the server only needs the rewards to pay
  // cs_dSign_sign (0x4208) and the 补签 price for the next slice.
  const std::string sign_text = ReadFile(decoded_dir + "/xml/sign");
  size_t sign_pos = 0;
  while ((sign_pos = sign_text.find("<sign ", sign_pos)) != std::string::npos) {
    const size_t close = sign_text.find("</sign>", sign_pos);
    if (close == std::string::npos) break;
    const std::string block = sign_text.substr(sign_pos, close - sign_pos);
    const std::vector<XmlRow> head_rows = ParseXmlRows(block, "sign");
    if (!head_rows.empty()) {
      DailySignProto sign;
      sign.day = static_cast<uint8_t>(ToU32(head_rows.front().Get("day")));
      sign.kind = static_cast<uint8_t>(ToU32(head_rows.front().Get("type")));
      sign.price = ToU32(head_rows.front().Get("price"));
      for (const XmlRow& row : ParseXmlRows(block, "reward")) {
        RewardEntry entry;
        entry.type = static_cast<uint8_t>(ToU32(row.Get("rewardtype")));
        entry.value = ToU32(row.Get("rewardvalue"));
        entry.count = ToU32(row.Get("rewardnum"));
        if (entry.value == 0 || entry.count == 0) continue;
        sign.rewards.push_back(entry);
      }
      if (sign.day != 0) {
        daily_signs_.emplace(sign.day, std::move(sign));
      }
    }
    sign_pos = close + 7;
  }

  // `<senvenreward>` is the 7-day box (cs_dSign_get_sevenReward 0x420C): three
  // `<reward rewardtype rewardvalue rewardnum/>` rows, i.e. item 81/84/63 x1 in
  // this build. The box itself has no threshold column - the client's own
  // progress bar counts SevenConDays out of 7 (see `changeBoxStatus`).
  const size_t seven_open = sign_text.find("<senvenreward");
  if (seven_open != std::string::npos) {
    const size_t seven_close = sign_text.find("</senvenreward>", seven_open);
    if (seven_close != std::string::npos) {
      for (const XmlRow& row :
           ParseXmlRows(sign_text.substr(seven_open, seven_close - seven_open), "reward")) {
        RewardEntry entry;
        entry.type = static_cast<uint8_t>(ToU32(row.Get("rewardtype")));
        entry.value = ToU32(row.Get("rewardvalue"));
        entry.count = ToU32(row.Get("rewardnum"));
        if (entry.value == 0 || entry.count == 0) continue;
        daily_sign_seven_.push_back(entry);
      }
    }
  }

  // `<rewardmouth mouth=... itemid=... itemid1=... itemid2=... gertypeid=.../>`:
  // one row per month, the monthly box's payout (0x420E). The rows are flat (no
  // counts, no tier column), so the server decides the counts; `gertypeid` is a
  // `supergeneral` id resolved later through FindSuperGer/FindAnyGer.
  for (const XmlRow& row : ParseXmlRows(sign_text, "rewardmouth")) {
    DailySignMonthProto month;
    month.month = static_cast<uint8_t>(ToU32(row.Get("mouth")));
    if (month.month == 0) continue;
    month.item_ids[0] = ToU32(row.Get("itemid"));
    month.item_ids[1] = ToU32(row.Get("itemid1"));
    month.item_ids[2] = ToU32(row.Get("itemid2"));
    month.ger_type_id = ToU32(row.Get("gertypeid"));
    daily_sign_months_[month.month] = month;
  }

  // 新签到 lottery pool / slot machine / chip exchange (xml/sign_lottery,
  // PM_NewDailyRewardDataManager::initDailyPoolXml @0x1341480). The root
  // `<lotteries min max ctod dtoc>` holds the bet bounds and the two exchange
  // rates; each `<lottery typeid=N>` owns `<reward id type itemid num/>` rows
  // that are payouts of pool level N (1..6).
  {
    const std::string lottery_text = ReadFile(decoded_dir + "/xml/sign_lottery");
    const size_t root_open = lottery_text.find("<lotteries");
    if (root_open != std::string::npos) {
      const size_t root_close = lottery_text.find('>', root_open);
      if (root_close != std::string::npos) {
        const std::string root_tag =
            lottery_text.substr(root_open, root_close - root_open + 1);
        daily_lottery_min_bet_ = AttrU32(root_tag, "min");
        const uint32_t max_bet = AttrU32(root_tag, "max");
        if (max_bet != 0) daily_lottery_max_bet_ = max_bet;
        daily_lottery_ctod_ = AttrDouble(root_tag, "ctod", daily_lottery_ctod_);
        daily_lottery_dtoc_ = AttrDouble(root_tag, "dtoc", daily_lottery_dtoc_);
      }
      size_t lottery_pos = root_open;
      while ((lottery_pos = lottery_text.find("<lottery ", lottery_pos)) !=
             std::string::npos) {
        const size_t open_close = lottery_text.find('>', lottery_pos);
        if (open_close == std::string::npos) break;
        const size_t close = lottery_text.find("</lottery>", open_close);
        if (close == std::string::npos) break;
        DailyLotteryLevelProto level;
        level.type_id = static_cast<uint8_t>(
            AttrU32(lottery_text.substr(lottery_pos, open_close - lottery_pos + 1),
                    "typeid"));
        const std::string block =
            lottery_text.substr(open_close + 1, close - open_close - 1);
        for (const XmlRow& row : ParseXmlRows(block, "reward")) {
          const uint32_t item_id = ToU32(row.Get("itemid"));
          const uint32_t count = ToU32(row.Get("num"));
          const uint32_t kind = ToU32(row.Get("type"));
          if (item_id == 0 || count == 0) continue;
          RewardEntry entry;
          entry.type = static_cast<uint8_t>(kind == 0 ? 1 : kind);
          entry.value = item_id;
          entry.count = count;
          level.rewards.push_back(entry);
        }
        if (level.type_id != 0 && !level.rewards.empty()) {
          daily_lottery_levels_.push_back(std::move(level));
        }
        lottery_pos = close + 10;
      }
    }
    std::sort(daily_lottery_levels_.begin(), daily_lottery_levels_.end(),
              [](const DailyLotteryLevelProto& a, const DailyLotteryLevelProto& b) {
                return a.type_id < b.type_id;
              });
    for (const DailyLotteryLevelProto& level : daily_lottery_levels_) {
      daily_lottery_level_index_[level.type_id] = &level - daily_lottery_levels_.data();
    }
  }

  // 传奇扭蛋 (function type 802, PM_TicketInterface). The manager's constructor
  // reads xml/item/showGer twice: once for the banner spirit list (mega array,
  // +0x38) and once for the effect map (showGerEffect). Only the spirit ids are
  // needed server-side; de-duplicate because the file repeats some rows.
  {
    const std::string show_ger = ReadFile(decoded_dir + "/xml/item/showGer");
    for (const XmlRow& row : ParseXmlRows(show_ger, "Ger")) {
      const uint32_t type_id = ToU32(row.Get("gertypeid"));
      if (type_id == 0) continue;
      if (std::find(ticket_spirits_.begin(), ticket_spirits_.end(), type_id) ==
          ticket_spirits_.end()) {
        ticket_spirits_.push_back(type_id);
      }
    }
  }

  // 任务 (xml/task, M16). PM_TaskConfigure::initTaskTemplete @0x1bf5db4 loads
  // the file into PM_TaskData rows; the client then pairs each row with the
  // server's PM_TaskServerData by id. Every `<task>` block owns `<condition>`
  // rows and a `<rewards>` list of `<reward typeid rewardType value/>`, so the
  // file is scanned block by block (a flat ParseXmlRows pass would lose the
  // parent/child relation).
  const std::string task_text = ReadFile(decoded_dir + "/xml/task");
  size_t task_pos = 0;
  while ((task_pos = task_text.find("<task ", task_pos)) != std::string::npos) {
    const size_t close = task_text.find("</task>", task_pos);
    if (close == std::string::npos) break;
    const std::string block = task_text.substr(task_pos, close - task_pos);
    const std::vector<XmlRow> heads = ParseXmlRows(block, "task");
    if (!heads.empty()) {
      const XmlRow& head = heads.front();
      TaskProto task;
      task.id = ToU32(head.Get("id"));
      task.type = static_cast<uint8_t>(ToU32(head.Get("type")));
      task.display = static_cast<uint8_t>(ToU32(head.Get("display")));
      task.quality = static_cast<uint8_t>(ToU32(head.Get("quality")));
      task.distype = static_cast<uint8_t>(ToU32(head.Get("distype")));
      task.sort = static_cast<uint16_t>(ToU32(head.Get("sort")));
      if (const std::string* name = head.Get("name")) task.name = *name;
      if (const std::string* desc = head.Get("description")) task.description = *desc;
      for (const XmlRow& row : ParseXmlRows(block, "condition")) {
        TaskConditionProto condition;
        condition.type = static_cast<uint16_t>(ToU32(row.Get("type")));
        condition.target = ToU32(row.Get("target"));
        condition.value = ToU32(row.Get("value"));
        condition.show_type = static_cast<uint8_t>(ToU32(row.Get("showType")));
        task.conditions.push_back(condition);
      }
      for (const XmlRow& row : ParseXmlRows(block, "reward")) {
        // `typeid` is the item id and `value` the count; `rewardType` only
        // tells the client which icon family to draw. A non-numeric `value`
        // (`<reward typeid="20008" rewardType="2" value="???"/>` in task
        // 64001) parses as 0 and is dropped instead of paying nothing.
        RewardEntry entry;
        entry.type = 1;
        entry.value = ToU32(row.Get("typeid"));
        entry.count = ToU32(row.Get("value"));
        if (entry.value == 0 || entry.count == 0) continue;
        task.rewards.push_back(entry);
      }
      if (task.id != 0) {
        task_index_[task.id] = tasks_.size();
        task_types_[task.type].push_back(task.id);
        tasks_.push_back(std::move(task));
      }
    }
    task_pos = close + 7;
  }

  // 成长主线任务 (M16 slice 6): PM_SevenGrowManager::initGrowMainTaskConfig
  // @0x1ccd9ec reads xml/maintasks.xml into PM_GrowMainTask rows keyed by id.
  // 331 rows (ids 1001..1331). The decoded file carries a stray 0xef byte after
  // </maintasks>, so it is scanned block by block rather than with a strict XML
  // parser; `<reward type typeid num/>` counts use `num` (not `value`).
  const std::string main_task_text = ReadFile(decoded_dir + "/xml/maintasks");
  size_t main_task_pos = 0;
  while ((main_task_pos = main_task_text.find("<maintask ", main_task_pos)) !=
         std::string::npos) {
    const size_t close = main_task_text.find("</maintask>", main_task_pos);
    if (close == std::string::npos) break;
    const std::string block = main_task_text.substr(main_task_pos, close - main_task_pos);
    const std::vector<XmlRow> heads = ParseXmlRows(block, "maintask");
    if (!heads.empty()) {
      const XmlRow& head = heads.front();
      MainTaskProto task;
      task.id = ToU32(head.Get("id"));
      if (const std::string* desc = head.Get("desc")) task.desc = *desc;
      task.funtype = ToU32(head.Get("funtype"));
      task.funtype1 = ToU32(head.Get("funtype1"));
      task.value = static_cast<uint64_t>(std::strtoull(
          head.Get("value") == nullptr ? "0" : head.Get("value")->c_str(), nullptr, 10));
      if (const std::string* bg = head.Get("bgImg")) task.bg_img = *bg;
      for (const XmlRow& row : ParseXmlRows(block, "reward")) {
        RewardEntry entry;
        entry.type = 1;
        entry.value = ToU32(row.Get("typeid"));
        entry.count = ToU32(row.Get("num"));
        if (entry.value == 0 || entry.count == 0) continue;
        task.rewards.push_back(entry);
      }
      if (task.id != 0) {
        main_task_index_[task.id] = main_tasks_.size();
        main_tasks_.push_back(std::move(task));
      }
    }
    main_task_pos = close + 12;
  }

  // 图鉴 (M17, PM_LayerPokedex). `xml/description/pokedex` holds one <index> per
  // 形态: id/gerID/area/shapecount/gerlight map straight onto PokeDexData's five
  // setters (0x1762ed0-0x1762ef4). The panel builds its 346 cells from this table
  // locally, so the server only has to answer which forms the role owns; area is
  // the tab (1..5) and shapecount the form index inside one spirit.
  if (const std::string text = ReadFile(decoded_dir + "/xml/description/pokedex");
      !text.empty()) {
    for (const XmlRow& row : ParseXmlRows(text, "index")) {
      PokedexFormProto form;
      form.id = ToU32(row.Get("id"));
      form.ger_id = static_cast<uint16_t>(ToU32(row.Get("gerID")));
      form.area = static_cast<uint8_t>(ToU32(row.Get("area")));
      form.shapecount = static_cast<uint8_t>(ToU32(row.Get("shapecount")));
      form.light_id = static_cast<uint16_t>(ToU32(row.Get("gerlight")));
      if (form.id == 0 || form.ger_id == 0 || form.area == 0 || form.shapecount == 0) {
        continue;
      }
      std::vector<uint8_t>& shapes = pokedex_forms_by_ger_[form.ger_id];
      if (std::find(shapes.begin(), shapes.end(), form.shapecount) == shapes.end()) {
        shapes.push_back(form.shapecount);
      }
      std::vector<uint16_t>& area_gers = pokedex_area_gers_[form.area];
      if (std::find(area_gers.begin(), area_gers.end(), form.ger_id) == area_gers.end()) {
        area_gers.push_back(form.ger_id);
      }
      pokedex_area_of_ger_.emplace(form.ger_id, form.area);
      if (form.light_id != 0) pokedex_area_of_light_.emplace(form.light_id, form.area);
      if (std::find(pokedex_all_gers_.begin(), pokedex_all_gers_.end(), form.ger_id) ==
          pokedex_all_gers_.end()) {
        pokedex_all_gers_.push_back(form.ger_id);
      }
      pokedex_forms_.push_back(form);
    }
  }

  // 图鉴宝箱 (xml/pokedex_reward, 12 rows). PM_PokedexManager::initReward
  // @0x1c8ed80 keys them by `rewardid`; the box a tap on the panel resolves to
  // takes that id as its claim argument, so the table is the reward side of
  // 0x2D5B. `rewardtype="1"` is the same "item" encoding xml/sign uses.
  if (const std::string text = ReadFile(decoded_dir + "/xml/pokedex_reward");
      !text.empty()) {
    // Each <pokereward> block owns its <reward> children, and ParseXmlRows
    // would flatten the nesting, so walk the closing tags and parse one block
    // at a time.
    size_t pos = 0;
    while (true) {
      const size_t close = text.find("</pokereward>", pos);
      if (close == std::string::npos) break;
      const std::string block = text.substr(pos, close - pos);
      pos = close + 1;
      PokedexRewardProto reward;
      const std::vector<XmlRow> heads = ParseXmlRows(block, "pokereward");
      if (heads.empty()) continue;
      reward.id = ToU32(heads.front().Get("rewardid"));
      for (const XmlRow& entry_row : ParseXmlRows(block, "reward")) {
        RewardEntry entry;
        entry.type = 1;
        entry.value = ToU32(entry_row.Get("rewardvalue"));
        entry.count = ToU32(entry_row.Get("rewardnum"));
        if (entry.value == 0 || entry.count == 0) continue;
        reward.entries.push_back(entry);
      }
      if (reward.id == 0 || reward.entries.empty()) continue;
      pokedex_reward_index_[reward.id] = pokedex_rewards_.size();
      pokedex_rewards_.push_back(std::move(reward));
    }
  }

  // `xml/ger_handbook_task` (宝典, not 图鉴 -- see HandbookTaskProto) is a TSV
  // (like xml/general's siblings, its rows are \r-terminated and the first three
  // lines are header/中文名/INT|STRING types), so only rows whose first cell is
  // numeric are data.
  {
    const TsvTable table = ParseTsv(ReadFile(decoded_dir + "/xml/ger_handbook_task"));
    for (const std::vector<std::string>& row : table.rows) {
      if (row.size() < 3 || row[0].empty() ||
          std::any_of(row[0].begin(), row[0].end(),
                      [](unsigned char c) { return std::isdigit(c) == 0; })) {
        continue;
      }
      HandbookTaskProto task;
      task.id = static_cast<uint32_t>(std::strtoul(row[0].c_str(), nullptr, 10));
      task.type = static_cast<uint8_t>(std::strtoul(row[1].c_str(), nullptr, 10));
      task.sum_max = static_cast<uint32_t>(std::strtoul(row[2].c_str(), nullptr, 10));
      if (row.size() > 3) task.description = row[3];
      if (task.id == 0) continue;
      handbook_tasks_.push_back(std::move(task));
    }
  }

  // `xml/ger_handbook` (宝典, 797 rows): one 形态 of one spirit with the tab it is
  // listed on. The client builds its whole 图册 from this table (initConfig
  // @0x13cdf94) and only asks the server which rows the role owns, so the server
  // keeps the rows to answer 0x5AA3 - the frame carries (ger_id, rank), not ids.
  {
    const TsvTable table = ParseTsv(ReadFile(decoded_dir + "/xml/ger_handbook"));
    for (const std::vector<std::string>& row : table.rows) {
      if (row.size() < 5 || row[0].empty() ||
          !std::all_of(row[0].begin(), row[0].end(),
                       [](unsigned char c) { return std::isdigit(c) != 0; })) {
        continue;
      }
      HandbookRowProto entry;
      entry.id = static_cast<uint32_t>(std::strtoul(row[0].c_str(), nullptr, 10));
      entry.ger_id = static_cast<uint16_t>(std::strtoul(row[1].c_str(), nullptr, 10));
      entry.rank = static_cast<uint8_t>(std::strtoul(row[2].c_str(), nullptr, 10));
      entry.normal_id = static_cast<uint8_t>(std::strtoul(row[3].c_str(), nullptr, 10));
      entry.label_id = static_cast<uint8_t>(std::strtoul(row[4].c_str(), nullptr, 10));
      if (entry.id == 0 || entry.ger_id == 0 || entry.label_id == 0) continue;
      handbook_rows_.push_back(entry);
    }
    // The pointers must stay valid, so the per-label index is built after the
    // vector has reached its final size.
    handbook_rows_by_label_.clear();
    for (const HandbookRowProto& entry : handbook_rows_) {
      handbook_rows_by_label_[entry.label_id].push_back(&entry);
      if (entry.rank == 0) handbook_base_rows_.emplace(entry.ger_id, &entry);
    }
  }

  // `xml/ger_handbook_flash` (52 rows): the 闪光能力 ladder of each 系别. TSV with
  // three header lines, so only a row whose first cell is numeric is data. The
  // rows are filed under `department_id` in level order; the frame of
  // sc_gerBook_ability addresses them by that id.
  {
    const TsvTable table = ParseTsv(ReadFile(decoded_dir + "/xml/ger_handbook_flash"));
    for (const std::vector<std::string>& row : table.rows) {
      if (row.size() < 6 || row[0].empty() ||
          !std::all_of(row[0].begin(), row[0].end(),
                       [](unsigned char c) { return std::isdigit(c) != 0; })) {
        continue;
      }
      HandbookFlashRowProto entry;
      entry.department_id = static_cast<uint8_t>(std::strtoul(row[1].c_str(), nullptr, 10));
      entry.level = static_cast<uint8_t>(std::strtoul(row[3].c_str(), nullptr, 10));
      entry.threshold = static_cast<uint16_t>(std::strtoul(row[4].c_str(), nullptr, 10));
      entry.department_name = row[2];
      if (entry.department_id == 0 || entry.level == 0) continue;
      handbook_flash_rows_.push_back(std::move(entry));
    }
    std::sort(handbook_flash_rows_.begin(), handbook_flash_rows_.end(),
              [](const HandbookFlashRowProto& a, const HandbookFlashRowProto& b) {
                if (a.department_id != b.department_id) return a.department_id < b.department_id;
                return a.level < b.level;
              });
    flash_rows_by_department_.clear();
    for (const HandbookFlashRowProto& entry : handbook_flash_rows_) {
      flash_rows_by_department_[entry.department_id].push_back(&entry);
    }
  }

  // `xml/homeland`: six planting machines (`Number` + `needLevel` + `needDiamond`),
  // five seed items (`typeid` + `type`) and one product row per player level
  // (`basecoin` + `basereputation`). The client builds its plots from this table and
  // only takes the per-machine state from the server, so the server needs the same
  // gate (role level) and the same payout numbers.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/homeland");
    for (const XmlRow& row : ParseXmlRows(text, "Machine")) {
      HomeMachineProto machine;
      machine.number = static_cast<uint8_t>(ToU32(row.Get("Number")));
      machine.need_level = static_cast<uint16_t>(ToU32(row.Get("needLevel")));
      machine.need_diamond = static_cast<uint16_t>(ToU32(row.Get("needDiamond")));
      if (machine.number == 0) continue;
      home_machines_.push_back(machine);
    }
    std::sort(home_machines_.begin(), home_machines_.end(),
              [](const HomeMachineProto& a, const HomeMachineProto& b) {
                return a.number < b.number;
              });
    for (const XmlRow& row : ParseXmlRows(text, "Seed")) {
      HomeSeedProto seed;
      seed.item_id = ToU32(row.Get("typeid"));
      seed.type = static_cast<uint8_t>(ToU32(row.Get("type")));
      if (seed.item_id == 0) continue;
      home_seed_index_[seed.item_id] = seed;
    }
    for (const XmlRow& row : ParseXmlRows(text, "Product")) {
      HomeProductProto product;
      product.level = static_cast<uint16_t>(ToU32(row.Get("level")));
      product.coin = ToU32(row.Get("basecoin"));
      product.reputation = ToU32(row.Get("basereputation"));
      if (product.level == 0) continue;
      home_products_.push_back(product);
    }
    std::sort(home_products_.begin(), home_products_.end(),
              [](const HomeProductProto& a, const HomeProductProto& b) {
                return a.level < b.level;
              });
  }

  // `xml/ger_compose`: 家园合成的精灵碎片 rows (`<compose itemid costnum gerID/>`).
  // The client's compose list looks both the cost and the target up through
  // ItemManager::getItemTempleteByID, so only rows whose ids exist in xml/item/item
  // and whose target is a real spirit survive. The mega-stone recipes are the
  // client's own prefix pairs (isMegaFragment 7200..7299 / 7800..7899 and
  // isMegaStone 7000..7090 / 7500..7599): 7210..7280 -> 7010..7080 and
  // 7801..7820 -> 7501..7520, 80 fragments each. Together that is the 64-row
  // cs_homestead_compose_list catalog.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/ger_compose");
    const auto add_recipe = [this](const GerComposeProto& recipe) {
      if (recipe.cost_type_id == 0 || recipe.need_num == 0 || recipe.get_num == 0 ||
          recipe.target_id == 0) {
        return;
      }
      if (FindItem(recipe.cost_type_id) == nullptr || FindItem(recipe.target_id) == nullptr) {
        return;
      }
      if (recipe.target_is_ger && FindGer(recipe.target_id) == nullptr) return;
      if (ger_compose_index_.find(recipe.cost_type_id) != ger_compose_index_.end()) return;
      ger_compose_index_[recipe.cost_type_id] = ger_composes_.size();
      ger_composes_.push_back(recipe);
    };
    for (const XmlRow& row : ParseXmlRows(text, "compose")) {
      GerComposeProto recipe;
      recipe.cost_type_id = static_cast<uint16_t>(ToU32(row.Get("itemid")));
      recipe.need_num = static_cast<uint16_t>(ToU32(row.Get("costnum")));
      recipe.get_num = 1;
      recipe.target_id = static_cast<uint16_t>(ToU32(row.Get("gerID")));
      recipe.target_is_ger = true;
      add_recipe(recipe);
    }
    for (uint16_t id = 7210; id <= 7280; id = static_cast<uint16_t>(id + 10)) {
      add_recipe(GerComposeProto{id, 80, 1, static_cast<uint16_t>(id - 200), false});
    }
    for (uint16_t id = 7801; id <= 7820; ++id) {
      add_recipe(GerComposeProto{id, 80, 1, static_cast<uint16_t>(id - 300), false});
    }
    std::printf("[catalog] ger_compose rows=%zu (xml + mega)\n", ger_composes_.size());
  }

  // `xml/item/dragonmine` + `xml/item/dragonBox`: the 龙穴 island templates and its
  // four reward boxes. PM_DragonManager::initDragonIslandTempLete @0x136af00 and
  // initDragonBoxTemplete @0x136b460 load the same two files, so the names the
  // panel prints come from here and never from the server.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/item/dragonmine");
    for (const XmlRow& row : ParseXmlRows(text, "mine")) {
      DragonIslandProto island;
      island.enchant = static_cast<uint16_t>(ToU32(row.Get("enchant")));
      if (const std::string* name = row.Get("mine_name")) island.name = *name;
      // 1..20 only: the client indexes its slots with nature - 1 and its CCB
      // placeholders with nature + 61000, so a bigger byte would walk off both.
      if (island.enchant == 0 || island.enchant > 20) continue;
      dragon_islands_.push_back(std::move(island));
    }
    std::sort(dragon_islands_.begin(), dragon_islands_.end(),
              [](const DragonIslandProto& a, const DragonIslandProto& b) {
                return a.enchant < b.enchant;
              });
    const std::string box_text = ReadFile(decoded_dir + "/xml/item/dragonBox");
    for (const XmlRow& row : ParseXmlRows(box_text, "reward")) {
      DragonBoxProto box;
      box.id = static_cast<uint8_t>(ToU32(row.Get("Id")));
      box.quality = static_cast<uint8_t>(ToU32(row.Get("quality")));
      box.time = ToU32(row.Get("Time"));
      if (const std::string* name = row.Get("Name")) box.name = *name;
      if (box.id == 0) continue;
      dragon_boxes_.push_back(std::move(box));
    }
    std::sort(dragon_boxes_.begin(), dragon_boxes_.end(),
              [](const DragonBoxProto& a, const DragonBoxProto& b) { return a.id < b.id; });
  }

  // `xml/mineresource`: the 飞机 map's mines. TSV with three header lines, so only
  // a row whose first cell is numeric is data. `resurceid` is the id the map
  // nodes carry (a signed char on the wire), so ids above 127 are dropped.
  {
    const TsvTable table = ParseTsv(ReadFile(decoded_dir + "/xml/mineisland/mineresource"));
    for (const std::vector<std::string>& row : table.rows) {
      if (row.size() < 4 || row[0].empty() ||
          !std::all_of(row[0].begin(), row[0].end(),
                       [](unsigned char c) { return std::isdigit(c) != 0; })) {
        continue;
      }
      const unsigned long id = std::strtoul(row[0].c_str(), nullptr, 10);
      if (id == 0 || id > 127) continue;
      KarosMineProto mine;
      mine.id = static_cast<uint8_t>(id);
      mine.name = row[2];
      mine.size = static_cast<uint8_t>(std::strtoul(row[3].c_str(), nullptr, 10));
      if (row.size() >= 6) {
        mine.x = std::strtof(row[4].c_str(), nullptr);
        mine.y = std::strtof(row[5].c_str(), nullptr);
      }
      if (mine.size == 0) continue;
      karos_mines_.push_back(std::move(mine));
    }
    std::sort(karos_mines_.begin(), karos_mines_.end(),
              [](const KarosMineProto& a, const KarosMineProto& b) { return a.id < b.id; });
    for (const KarosMineProto& mine : karos_mines_) karos_mine_index_[mine.id] = mine;
  }

  // `xml/airplane_skill/airplane_skill`: PM_KarosManager::initPlaneSkillXml
  // reads the 60 skill rows into a map keyed by `id`. The file is otherwise
  // malformed XML for strict parsers, but every `<skill .../>` tag is complete.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/airplane_skill/airplane_skill");
    for (const XmlRow& row : ParseXmlRows(text, "skill")) {
      const uint32_t id = ToU32(row.Get("id"));
      if (id == 0 || id > 0xFFFF) continue;
      AirplaneSkillProto skill;
      skill.id = static_cast<uint16_t>(id);
      skill.level = static_cast<uint8_t>(ToU32(row.Get("level")));
      skill.passive = ToU32(row.Get("passive")) != 0;
      skill.skill_cx = static_cast<uint16_t>(ToU32(row.Get("skillcx")));
      skill.skill_cd = static_cast<uint16_t>(ToU32(row.Get("skillcd")));
      if (const std::string* name = row.Get("name")) skill.name = *name;
      airplane_skills_.push_back(std::move(skill));
    }
    std::sort(airplane_skills_.begin(), airplane_skills_.end(),
              [](const AirplaneSkillProto& a, const AirplaneSkillProto& b) {
                return a.id < b.id;
              });
    for (const AirplaneSkillProto& skill : airplane_skills_) {
      airplane_skill_index_[skill.id] = skill;
    }
  }

  // `xml/item/megaaircraft`: the 55 aircraft templates and their
  // `<updateneed><item/></updateneed>` cost rows. Nested item tags need the
  // per-`<aircraft>` block, so split on `<aircraft` before parsing.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/item/megaaircraft");
    size_t pos = 0;
    while ((pos = text.find("<aircraft", pos)) != std::string::npos) {
      const size_t after = pos + 9;
      if (after < text.size() && text[after] != ' ' && text[after] != '\t' &&
          text[after] != '\r' && text[after] != '\n' && text[after] != '>') {
        pos = after;
        continue;
      }
      const size_t open_end = text.find('>', pos);
      if (open_end == std::string::npos) break;
      const size_t close = text.find("</aircraft>", open_end);
      const size_t block_end = close == std::string::npos ? text.size() : close + 11;
      const std::string_view block(text.data() + pos, block_end - pos);
      pos = block_end;
      const std::vector<XmlRow> rows = ParseXmlRows(block, "aircraft");
      if (rows.empty()) continue;
      const XmlRow& row = rows.front();
      const uint32_t id = ToU32(row.Get("Id"));
      if (id == 0 || id > 0xFFFF) continue;
      MegaAircraftProto craft;
      craft.id = static_cast<uint16_t>(id);
      craft.next_id = static_cast<uint16_t>(ToU32(row.Get("nextid")));
      craft.speed = static_cast<uint16_t>(ToU32(row.Get("speed")));
      if (const std::string* name = row.Get("Name")) craft.name = *name;
      for (const XmlRow& item : ParseXmlRows(block, "item")) {
        MegaAircraftCostProto cost;
        cost.item_id = ToU32(item.Get("typeid"));
        cost.num = ToU32(item.Get("num"));
        cost.limit = static_cast<uint8_t>(ToU32(item.Get("limit")));
        if (cost.item_id != 0 && cost.num != 0) craft.need.push_back(cost);
      }
      mega_aircraft_.push_back(std::move(craft));
    }
    std::sort(mega_aircraft_.begin(), mega_aircraft_.end(),
              [](const MegaAircraftProto& a, const MegaAircraftProto& b) {
                return a.id < b.id;
              });
    for (const MegaAircraftProto& craft : mega_aircraft_) {
      mega_aircraft_index_[craft.id] = craft;
    }
  }

  // 飞机装配/外观 tables (B4 tail). All three are TSV with the shared
  // name / 中文名 / INT|STRING header block; only rows whose first cell is
  // numeric are data. The combine table's final byte is a stray U+FFFD in the
  // decoded dump, so strtoul's digit prefix is the safe reader for the last row.
  {
    const auto is_numeric = [](const std::string& cell) {
      return !cell.empty() && std::all_of(cell.begin(), cell.end(), [](unsigned char c) {
        return std::isdigit(c) != 0;
      });
    };
    const TsvTable natures =
        ParseTsv(ReadFile(decoded_dir + "/xml/airport_nature"));
    for (const std::vector<std::string>& row : natures.rows) {
      if (row.size() < 3 || !is_numeric(row[0])) continue;
      AirportNatureProto proto;
      proto.id = static_cast<uint16_t>(std::strtoul(row[0].c_str(), nullptr, 10));
      if (proto.id == 0) continue;
      for (size_t col = 1; col + 1 < row.size(); col += 2) {
        if (!is_numeric(row[col])) continue;
        const uint16_t attr_type =
            static_cast<uint16_t>(std::strtoul(row[col].c_str(), nullptr, 10));
        const int32_t attr_value =
            static_cast<int32_t>(std::strtol(row[col + 1].c_str(), nullptr, 10));
        if (attr_type != 0) proto.attrs.emplace_back(attr_type, attr_value);
      }
      airport_nature_index_[proto.id] = proto;
      airport_natures_.push_back(std::move(proto));
    }
    std::sort(airport_natures_.begin(), airport_natures_.end(),
              [](const AirportNatureProto& a, const AirportNatureProto& b) {
                return a.id < b.id;
              });
    for (const AirportNatureProto& proto : airport_natures_) {
      airport_nature_index_[proto.id] = proto;
    }

    const TsvTable signs =
        ParseTsv(ReadFile(decoded_dir + "/xml/plane_equip_sign"));
    for (const std::vector<std::string>& row : signs.rows) {
      if (row.size() < 2 || !is_numeric(row[0])) continue;
      PlaneEquipSignProto proto;
      proto.plane_id =
          static_cast<uint16_t>(std::strtoul(row[0].c_str(), nullptr, 10));
      if (proto.plane_id == 0) continue;
      proto.icon = row[1];
      plane_equip_sign_index_[proto.plane_id] = proto;
      plane_equip_signs_.push_back(std::move(proto));
    }
    std::sort(plane_equip_signs_.begin(), plane_equip_signs_.end(),
              [](const PlaneEquipSignProto& a, const PlaneEquipSignProto& b) {
                return a.plane_id < b.plane_id;
              });
    for (const PlaneEquipSignProto& proto : plane_equip_signs_) {
      plane_equip_sign_index_[proto.plane_id] = proto;
    }

    const TsvTable combines =
        ParseTsv(ReadFile(decoded_dir + "/xml/plane_equip_combine"));
    for (const std::vector<std::string>& row : combines.rows) {
      if (row.size() < 2 || !is_numeric(row[0])) continue;
      PlaneEquipCombineProto proto;
      proto.item_id =
          static_cast<uint32_t>(std::strtoul(row[0].c_str(), nullptr, 10));
      if (proto.item_id == 0) continue;
      proto.coin_use =
          static_cast<uint32_t>(std::strtoul(row[1].c_str(), nullptr, 10));
      plane_equip_combine_index_[proto.item_id] = proto;
      plane_equip_combines_.push_back(std::move(proto));
    }
    std::sort(plane_equip_combines_.begin(), plane_equip_combines_.end(),
              [](const PlaneEquipCombineProto& a, const PlaneEquipCombineProto& b) {
                return a.item_id < b.item_id;
              });
    for (const PlaneEquipCombineProto& proto : plane_equip_combines_) {
      plane_equip_combine_index_[proto.item_id] = proto;
    }
  }

  // `xml/buildings_up_level`: the 家园 buildings, each with one `<build_level
  // level="N">` row per level. ParseXmlRows only reads self-closing rows, and
  // these have children, so scan the text instead: split on `<building ` and
  // count the levels inside each block. Prices live in `PM_MainOperateManager`
  // (client-side), so the count is the only thing the server needs.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/buildings_up_level");
    size_t pos = text.find("<building ");
    while (pos != std::string::npos) {
      const size_t next = text.find("<building ", pos + 1);
      const std::string block = text.substr(pos, next == std::string::npos ? next : next - pos);
      const size_t type_at = block.find("type=\"");
      if (type_at != std::string::npos) {
        const size_t value_at = type_at + 6;
        const uint32_t local_type = static_cast<uint32_t>(
            std::strtoul(block.c_str() + value_at, nullptr, 10));
        uint8_t levels = 0;
        for (size_t at = block.find("<build_level"); at != std::string::npos;
             at = block.find("<build_level", at + 1)) {
          ++levels;
        }
        if (local_type != 0 && levels != 0) home_build_max_level_[local_type] = levels;
      }
      pos = next;
    }
  }

  // `xml/home/home_state`: per-state <updateneed> rows. The client rebuilds its
  // upgrade gate from these, so keep both the item and build requirements.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/home/home_state");
    size_t pos = 0;
    while ((pos = text.find("<home ", pos)) != std::string::npos) {
      const size_t open_end = text.find('>', pos);
      if (open_end == std::string::npos) break;
      const size_t close = text.find("</home>", open_end);
      if (close == std::string::npos) break;
      const std::string block = text.substr(pos, close + 7 - pos);
      const std::string open_tag = text.substr(pos, open_end - pos + 1);
      HomeStateProto proto;
      proto.state = static_cast<uint8_t>(AttrU32(open_tag, "state"));
      for (const XmlRow& row : ParseXmlRows(block, "item")) {
        HomeStateItemNeed need;
        need.item_id = ToU32(row.Get("typeid"));
        need.count = ToU32(row.Get("num"));
        if (need.item_id != 0 && need.count != 0) proto.items.push_back(need);
      }
      for (const XmlRow& row : ParseXmlRows(block, "build")) {
        HomeStateBuildNeed need;
        need.build_type = ToU32(row.Get("typeid"));
        need.level = ToU32(row.Get("num"));
        if (need.build_type != 0 && need.level != 0) proto.builds.push_back(need);
      }
      if (proto.state != 0) home_states_.push_back(std::move(proto));
      pos = close + 7;
    }
    std::sort(home_states_.begin(), home_states_.end(),
              [](const HomeStateProto& a, const HomeStateProto& b) {
                return a.state < b.state;
              });
    for (size_t i = 0; i < home_states_.size(); ++i) {
      home_state_index_[home_states_[i].state] = i;
    }
  }

  // `xml/home/homecirrus`: eight 魔藤 rows. The client parses this table in
  // PM_HomeLandManager::initMotengCoinfig and expects one PM_HomeCirrusData per
  // position; rewards are flattened from both chance and must containers.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/home/homecirrus");
    size_t pos = 0;
    while ((pos = text.find("<HomeCirrus ", pos)) != std::string::npos) {
      const size_t open_end = text.find('>', pos);
      if (open_end == std::string::npos) break;
      const size_t close = text.find("</HomeCirrus>", open_end);
      if (close == std::string::npos) break;
      const std::string block = text.substr(pos, close + 13 - pos);
      const std::string open_tag = text.substr(pos, open_end - pos + 1);
      HomeCirrusProto proto;
      proto.pos = AttrU32(open_tag, "pos");
      const size_t dungeon_at = block.find("<dungeon ");
      if (dungeon_at != std::string::npos) {
        const size_t dungeon_end = block.find('>', dungeon_at);
        if (dungeon_end != std::string::npos) {
          const std::string dungeon_tag =
              block.substr(dungeon_at, dungeon_end - dungeon_at + 1);
          proto.role_lv = AttrU32(dungeon_tag, "rolelv");
          proto.cirrus_lv = AttrU32(dungeon_tag, "cirruslv");
          proto.min_lv = AttrU32(dungeon_tag, "minlv");
        }
      }
      const std::vector<XmlRow> ger_rows = ParseXmlRows(block, "Ger");
      if (!ger_rows.empty()) {
        for (size_t i = 0; i < proto.ger_types.size(); ++i) {
          const std::string key = "ger" + std::to_string(i + 1);
          const uint32_t id = ToU32(ger_rows.front().Get(key));
          if (id <= 0xFFFFu) proto.ger_types[i] = static_cast<uint16_t>(id);
        }
      }
      for (const XmlRow& row : ParseXmlRows(block, "reward")) {
        RewardEntry reward;
        reward.type = static_cast<uint8_t>(ToU32(row.Get("rewardtype")));
        reward.value = ToU32(row.Get("rewardvalue"));
        reward.count = ToU32(row.Get("rewardnum"));
        if (reward.type == 0 || reward.value == 0 || reward.count == 0) continue;
        proto.rewards.push_back(reward);
      }
      if (proto.pos != 0) home_cirrus_.push_back(std::move(proto));
      pos = close + 13;
    }
    std::sort(home_cirrus_.begin(), home_cirrus_.end(),
              [](const HomeCirrusProto& a, const HomeCirrusProto& b) {
                return a.pos < b.pos;
              });
    for (size_t i = 0; i < home_cirrus_.size(); ++i) {
      home_cirrus_index_[home_cirrus_[i].pos] = i;
    }
  }

  // 资质 curve and its exp items (xml/ger_intelligence/*). Both files are TSV
  // with three header lines (name / 中文名 / INT|STRING types), so only a row
  // whose first cell is purely numeric is data -- the same rule as
  // ger_handbook_task above.
  {
    const auto is_numeric = [](const std::string& cell) {
      return !cell.empty() && std::all_of(cell.begin(), cell.end(), [](unsigned char c) {
        return std::isdigit(c) != 0;
      });
    };
    const TsvTable levels =
        ParseTsv(ReadFile(decoded_dir + "/xml/ger_intelligence/ger_intelligence_level"));
    for (const std::vector<std::string>& row : levels.rows) {
      if (row.size() < 4 || !is_numeric(row[0])) continue;
      GerIntelligenceLevelProto level;
      level.level = static_cast<uint8_t>(std::strtoul(row[0].c_str(), nullptr, 10));
      level.exp = static_cast<uint32_t>(std::strtoul(row[1].c_str(), nullptr, 10));
      level.desc = row[2];
      level.attr_addition = static_cast<uint32_t>(std::strtoul(row[3].c_str(), nullptr, 10));
      // The client indexes this table by level, so a gap would shift every
      // following row; the build has 1..85 with no holes.
      if (level.level != intelligence_levels_.size() + 1) continue;
      intelligence_levels_.push_back(std::move(level));
    }
    const TsvTable items =
        ParseTsv(ReadFile(decoded_dir + "/xml/ger_intelligence/ger_intelligence_item"));
    for (const std::vector<std::string>& row : items.rows) {
      if (row.size() < 2 || !is_numeric(row[0])) continue;
      const uint32_t item_id = static_cast<uint32_t>(std::strtoul(row[0].c_str(), nullptr, 10));
      if (item_id == 0) continue;
      intelligence_item_exp_[item_id] =
          static_cast<uint32_t>(std::strtoul(row[1].c_str(), nullptr, 10));
    }
  }

  // 分解炉 (115): equip_decompose star exp table, equip_dec_grade thresholds
  // and the special-skill-book decompose table (xml/decompose_book).
  {
    const std::string eq_text = ReadFile(decoded_dir + "/xml/item/equip_decompose");
    struct KindBlock { const char* tag; uint8_t kind; };
    static constexpr KindBlock kBlocks[] = {
        {"ger", 1}, {"gerEquip", 2}, {"gerStone", 3}, {"trainerEquip", 4}};
    for (const KindBlock& block : kBlocks) {
      const std::string open_tag = std::string("<") + block.tag + ">";
      const std::string close_tag = std::string("</") + block.tag + ">";
      const size_t open = eq_text.find(open_tag);
      if (open == std::string::npos) continue;
      const size_t close = eq_text.find(close_tag, open + open_tag.size());
      if (close == std::string::npos) continue;
      const std::string_view body(eq_text.data() + open + open_tag.size(),
                                  close - open - open_tag.size());
      for (const XmlRow& row : ParseXmlRows(body, "rank")) {
        const uint32_t star = ToU32(row.Get("star"));
        if (star == 0 || star > 7) continue;
        const std::string* exp = row.Get("exp");
        if (exp == nullptr) continue;
        equip_decompose_exp_[block.kind][star] = std::strtod(exp->c_str(), nullptr);
      }
    }
    const std::string grade_text = ReadFile(decoded_dir + "/xml/item/equip_dec_grade");
    for (const XmlRow& row : ParseXmlRows(grade_text, "value")) {
      decompose_grade_thresholds_.push_back(ToU32(row.Get("exp")));
    }
    std::sort(decompose_grade_thresholds_.begin(), decompose_grade_thresholds_.end());
    const std::string book_text = ReadFile(decoded_dir + "/xml/decompose_book");
    size_t book_pos = 0;
    while ((book_pos = book_text.find("<ditem", book_pos)) != std::string::npos) {
      const size_t open_end = book_text.find('>', book_pos);
      if (open_end == std::string::npos) break;
      const size_t close = book_text.find("</ditem>", open_end);
      if (close == std::string::npos) break;
      const std::string block = book_text.substr(book_pos, close - book_pos);
      DecomposeBookProto proto;
      proto.item_id = AttrU32(block.substr(0, open_end - book_pos + 1), "itemid");
      for (const XmlRow& row : ParseXmlRows(block, "reward")) {
        proto.reward_type = static_cast<uint8_t>(ToU32(row.Get("rewardtype")));
        proto.reward_item = ToU32(row.Get("itemtid"));
        proto.reward_count = ToU32(row.Get("num"));
        break;
      }
      if (proto.item_id != 0 && proto.reward_item != 0 && proto.reward_count != 0) {
        decompose_book_[proto.item_id] = proto;
      }
      book_pos = close + 8;
    }
  }

  // 合成炉 (103): xml/item/combine recipes, RandomCombine cost grid,
  // description/mega + item/megaGer, xml/mirror ranges, alphager_compose TSV
  // and the commonconfig compose keys for the nirvana evolution.
  {
    const std::string combine_text = ReadFile(decoded_dir + "/xml/item/combine");
    for (const XmlRow& row : ParseXmlRows(combine_text, "compose")) {
      CombineRecipeProto proto;
      proto.id = static_cast<uint16_t>(ToU32(row.Get("id")));
      proto.type = static_cast<uint16_t>(ToU32(row.Get("type")));
      proto.target = static_cast<uint16_t>(ToU32(row.Get("target")));
      proto.coin = ToU32(row.Get("coin"));
      if (const std::string* material = row.Get("material")) {
        size_t start = 0;
        while (start <= material->size() && proto.materials.size() < 4) {
          const size_t comma = material->find(',', start);
          const std::string part =
              material->substr(start, comma == std::string::npos ? std::string::npos
                                                                 : comma - start);
          const uint16_t value = static_cast<uint16_t>(std::strtoul(part.c_str(), nullptr, 10));
          if (value != 0) proto.materials.push_back(value);
          if (comma == std::string::npos) break;
          start = comma + 1;
        }
      }
      if (proto.id == 0 || proto.type == 0 || proto.target == 0) continue;
      combine_recipe_index_[proto.id] = combine_recipes_.size();
      combine_recipes_.push_back(std::move(proto));
    }

    const std::string random_text = ReadFile(decoded_dir + "/xml/item/RandomCombine");
    struct RandomSection {
      const char* tag;
      uint8_t category;
    };
    static constexpr RandomSection kRandomSections[] = {
        {"Monster", 1}, {"Item", 2},           {"TrainerEquip", 3},
        {"accelerateEquip", 4}, {"exclusiveEquip", 5}, {"TrainerNewEquip", 6},
        {"NewEquip", 7}};
    for (const RandomSection& section : kRandomSections) {
      const std::string open_tag = std::string("<") + section.tag + ">";
      const std::string close_tag = std::string("</") + section.tag + ">";
      const size_t open = random_text.find(open_tag);
      if (open == std::string::npos) continue;
      const size_t close = random_text.find(close_tag, open + open_tag.size());
      if (close == std::string::npos) continue;
      const std::string_view body(random_text.data() + open + open_tag.size(),
                                  close - open - open_tag.size());
      for (const XmlRow& row : ParseXmlRows(body, "Combine")) {
        const uint32_t star = ToU32(row.Get("star"));
        const uint32_t cost = ToU32(row.Get("cost"));
        if (star == 0 || star > 7) continue;
        RandomCombineCostProto proto;
        proto.category = section.category;
        proto.star = static_cast<uint8_t>(star);
        proto.cost = cost;
        const uint16_t key = static_cast<uint16_t>(
            (static_cast<uint16_t>(proto.category) << 8) | proto.star);
        random_combine_cost_index_[key] = cost;
        random_combine_costs_.push_back(proto);
      }
    }

    // `item/megaGer` is the server-side "can mega" whitelist; `description/mega`
    // carries the base -> result pairs. Only pairs whose result is a real
    // spirit row are kept.
    for (const XmlRow& row : ParseXmlRows(ReadFile(decoded_dir + "/xml/item/megaGer"),
                                          "Ger")) {
      const uint16_t id = static_cast<uint16_t>(ToU32(row.Get("gertypeid")));
      if (id != 0 && ToU32(row.Get("iscanmega")) != 0) mega_ger_ids_.insert(id);
    }
    for (const XmlRow& row : ParseXmlRows(ReadFile(decoded_dir + "/xml/description/mega"),
                                          "mega")) {
      CombineMegaProto proto;
      proto.ger_id = static_cast<uint16_t>(ToU32(row.Get("gerID")));
      proto.mega_ger_id = static_cast<uint16_t>(ToU32(row.Get("megaGerID")));
      proto.rank = static_cast<uint8_t>(ToU32(row.Get("rank")));
      if (proto.ger_id == 0 || proto.mega_ger_id == 0) continue;
      if (!mega_ger_ids_.empty() && mega_ger_ids_.count(proto.mega_ger_id) == 0) continue;
      if (FindAnyGer(proto.mega_ger_id) == nullptr) continue;
      combine_megas_.push_back(proto);
    }
    std::sort(combine_megas_.begin(), combine_megas_.end(),
              [](const CombineMegaProto& a, const CombineMegaProto& b) {
                return a.mega_ger_id < b.mega_ger_id;
              });
    for (const CombineMegaProto& proto : combine_megas_) {
      mega_by_base_[proto.ger_id] = &proto;
      mega_by_result_[proto.mega_ger_id] = &proto;
    }

    for (const XmlRow& row : ParseXmlRows(ReadFile(decoded_dir + "/xml/mirror"),
                                          "actiontime")) {
      MirrorRangeProto proto;
      proto.star = static_cast<uint8_t>(ToU32(row.Get("star")));
      proto.min_tid = static_cast<uint16_t>(ToU32(row.Get("minTID")));
      proto.max_tid = static_cast<uint16_t>(ToU32(row.Get("maxTID")));
      if (proto.star == 0 || proto.min_tid == 0 || proto.max_tid < proto.min_tid) continue;
      mirror_ranges_.push_back(proto);
    }

    const TsvTable zupgrade =
        ParseTsv(ReadFile(decoded_dir + "/xml/zequip_ger_upgrade"));
    {
      const int main_col = zupgrade.ColumnIndex("main_id");
      const int aim_col = zupgrade.ColumnIndex("aim_id");
      const int aim_num_col = zupgrade.ColumnIndex("aim_num");
      const int need1_col = zupgrade.ColumnIndex("need_id1");
      const int need1_num_col = zupgrade.ColumnIndex("need_num1");
      const int need2_col = zupgrade.ColumnIndex("need_id2");
      const int need2_num_col = zupgrade.ColumnIndex("need_num2");
      const int need3_col = zupgrade.ColumnIndex("need_id3");
      const int need3_num_col = zupgrade.ColumnIndex("need_num3");
      if (main_col >= 0 && aim_col >= 0) {
        for (const std::vector<std::string>& row : zupgrade.rows) {
          if (row.size() <= static_cast<size_t>(main_col) ||
              row.size() <= static_cast<size_t>(aim_col)) {
            continue;
          }
          const std::string& raw_main = row[static_cast<size_t>(main_col)];
          if (raw_main.empty() ||
              !std::all_of(raw_main.begin(), raw_main.end(),
                           [](unsigned char c) { return std::isdigit(c) != 0; })) {
            continue;
          }
          auto cell = [&row](int col) -> uint32_t {
            if (col < 0 || row.size() <= static_cast<size_t>(col)) return 0;
            const std::string& raw = row[static_cast<size_t>(col)];
            if (raw.empty() ||
                !std::all_of(raw.begin(), raw.end(),
                             [](unsigned char c) { return std::isdigit(c) != 0; })) {
              return 0;
            }
            return static_cast<uint32_t>(std::strtoul(raw.c_str(), nullptr, 10));
          };
          ZEquipUpgradeProto proto;
          proto.main_id = static_cast<uint32_t>(std::strtoul(raw_main.c_str(), nullptr, 10));
          proto.aim_id = cell(aim_col);
          proto.aim_num = cell(aim_num_col);
          proto.need_id1 = cell(need1_col);
          proto.need_num1 = cell(need1_num_col);
          proto.need_id2 = cell(need2_col);
          proto.need_num2 = cell(need2_num_col);
          proto.need_id3 = cell(need3_col);
          proto.need_num3 = cell(need3_num_col);
          if (proto.main_id == 0 || proto.aim_id == 0) continue;
          if (proto.aim_num == 0) proto.aim_num = 1;
          z_equip_upgrade_index_[proto.main_id] = z_equip_upgrades_.size();
          z_equip_upgrades_.push_back(proto);
        }
      }
    }

    const TsvTable zcompose =
        ParseTsv(ReadFile(decoded_dir + "/xml/zequip_trainer_compose"));
    for (const std::vector<std::string>& row : zcompose.rows) {
      if (row.size() < 5 || row[0].empty() ||
          !std::all_of(row[0].begin(), row[0].end(),
                       [](unsigned char c) { return std::isdigit(c) != 0; })) {
        continue;
      }
      TrainerZEquipComposeProto proto;
      proto.aim_id = static_cast<uint32_t>(std::strtoul(row[0].c_str(), nullptr, 10));
      proto.need_id = static_cast<uint32_t>(std::strtoul(row[1].c_str(), nullptr, 10));
      proto.need_num = static_cast<uint32_t>(std::strtoul(row[2].c_str(), nullptr, 10));
      proto.coin_id = static_cast<uint32_t>(std::strtoul(row[3].c_str(), nullptr, 10));
      proto.coin_num = static_cast<uint32_t>(std::strtoul(row[4].c_str(), nullptr, 10));
      if (proto.aim_id == 0 || proto.need_id == 0 || proto.need_num == 0) continue;
      trainer_z_compose_index_[static_cast<uint16_t>(proto.aim_id)] = proto;
      if (trainer_z_compose_by_need_.find(static_cast<uint16_t>(proto.need_id)) ==
          trainer_z_compose_by_need_.end()) {
        trainer_z_compose_by_need_[static_cast<uint16_t>(proto.need_id)] = proto;
      }
    }

    const TsvTable formation_slot =
        ParseTsv(ReadFile(decoded_dir + "/xml/formation/formation_slot"));
    {
      auto cell = [](const std::vector<std::string>& row, int col) -> uint32_t {
        if (col < 0 || row.size() <= static_cast<size_t>(col)) return 0;
        const std::string& raw = row[static_cast<size_t>(col)];
        if (raw.empty() ||
            !std::all_of(raw.begin(), raw.end(),
                         [](unsigned char c) { return std::isdigit(c) != 0; })) {
          return 0;
        }
        return static_cast<uint32_t>(std::strtoul(raw.c_str(), nullptr, 10));
      };
      const int stype_col = formation_slot.ColumnIndex("stype");
      const int star_col = formation_slot.ColumnIndex("star");
      if (stype_col >= 0 && star_col >= 0) {
        for (const std::vector<std::string>& row : formation_slot.rows) {
          if (row.size() <= static_cast<size_t>(stype_col) ||
              row.size() <= static_cast<size_t>(star_col)) {
            continue;
          }
          const uint32_t stype = cell(row, stype_col);
          const uint32_t star = cell(row, star_col);
          if (stype == 0 || star == 0 || star > 7) continue;
          FormationEquipSlotProto proto;
          proto.stype = static_cast<uint8_t>(stype);
          proto.star = static_cast<uint8_t>(star);
          for (uint32_t slot = 1; slot <= 7; ++slot) {
            const std::string col_name = "slot" + std::to_string(slot);
            const uint32_t pool = cell(row, formation_slot.ColumnIndex(col_name));
            if (pool != 0) proto.pools.push_back(pool);
          }
          if (proto.pools.empty()) continue;
          const uint32_t key = (stype << 16) | star;
          formation_equip_slot_index_[key] = formation_equip_slots_.size();
          formation_equip_slots_.push_back(std::move(proto));
        }
      }
    }

    const TsvTable formation_poor =
        ParseTsv(ReadFile(decoded_dir + "/xml/formation/formation_poor"));
    {
      const int id_col = formation_poor.ColumnIndex("id");
      if (id_col >= 0) {
        for (const std::vector<std::string>& row : formation_poor.rows) {
          if (row.size() <= static_cast<size_t>(id_col)) continue;
          const std::string& raw_id = row[static_cast<size_t>(id_col)];
          if (raw_id.empty() ||
              !std::all_of(raw_id.begin(), raw_id.end(),
                           [](unsigned char c) { return std::isdigit(c) != 0; })) {
            continue;
          }
          auto cell = [&row](int col) -> uint32_t {
            if (col < 0 || row.size() <= static_cast<size_t>(col)) return 0;
            const std::string& raw = row[static_cast<size_t>(col)];
            if (raw.empty() ||
                !std::all_of(raw.begin(), raw.end(),
                             [](unsigned char c) { return std::isdigit(c) != 0; })) {
              return 0;
            }
            return static_cast<uint32_t>(std::strtoul(raw.c_str(), nullptr, 10));
          };
          FormationEquipAttrPoolProto proto;
          proto.id = static_cast<uint32_t>(std::strtoul(raw_id.c_str(), nullptr, 10));
          for (uint32_t i = 1; i <= 9; ++i) {
            const std::string suffix = std::to_string(i);
            const uint32_t type =
                cell(formation_poor.ColumnIndex("attr" + suffix));
            const uint32_t min_value =
                cell(formation_poor.ColumnIndex("min_val" + suffix));
            const uint32_t max_value =
                cell(formation_poor.ColumnIndex("max_val" + suffix));
            if (type == 0 || type > 0xFF || max_value < min_value) continue;
            proto.attrs.push_back(FormationEquipPoolAttrProto{
                static_cast<uint8_t>(type), min_value, max_value});
          }
          if (proto.id == 0 || proto.attrs.empty()) continue;
          formation_equip_pools_[proto.id] = std::move(proto);
        }
      }
    }

    const TsvTable alpha =
        ParseTsv(ReadFile(decoded_dir + "/xml/alpha_ger_equip/alphager_compose"));
    for (const std::vector<std::string>& row : alpha.rows) {
      if (row.size() < 8 || row[0].empty() ||
          !std::all_of(row[0].begin(), row[0].end(),
                       [](unsigned char c) { return std::isdigit(c) != 0; })) {
        continue;
      }
      AlphaGerComposeProto proto;
      proto.id = static_cast<uint16_t>(std::strtoul(row[0].c_str(), nullptr, 10));
      proto.ger1 = static_cast<uint16_t>(std::strtoul(row[1].c_str(), nullptr, 10));
      proto.item1_id = static_cast<uint16_t>(std::strtoul(row[2].c_str(), nullptr, 10));
      proto.item1_num = static_cast<uint32_t>(std::strtoul(row[3].c_str(), nullptr, 10));
      proto.ger2 = static_cast<uint16_t>(std::strtoul(row[4].c_str(), nullptr, 10));
      proto.item2_id = static_cast<uint16_t>(std::strtoul(row[5].c_str(), nullptr, 10));
      proto.item2_num = static_cast<uint32_t>(std::strtoul(row[6].c_str(), nullptr, 10));
      proto.target = static_cast<uint16_t>(std::strtoul(row[7].c_str(), nullptr, 10));
      if (proto.id == 0 || proto.ger1 == 0 || proto.ger2 == 0 || proto.target == 0) continue;
      alpha_ger_composes_.push_back(proto);
    }

    const std::string config = ReadFile(decoded_dir + "/xml/commonconfig");
    auto config_u32 = [&config](const char* key) -> uint32_t {
      const size_t at = config.find(key);
      if (at == std::string::npos) return 0;
      const size_t equals = config.find('=', at + std::strlen(key));
      if (equals == std::string::npos) return 0;
      return static_cast<uint32_t>(std::strtoul(config.c_str() + equals + 1, nullptr, 10));
    };
    compose_target_type_id_ = static_cast<uint16_t>(config_u32("compose_target_typeid"));
    compose_use_item_id_ = config_u32("compose_use_item_typeid");
    compose_use_item_num_ = config_u32("compose_use_item_num");
    compose_ger_need_levels_ = {
        0, static_cast<uint16_t>(config_u32("compose_ger_need_level1")),
        static_cast<uint16_t>(config_u32("compose_ger_need_level2")),
        static_cast<uint16_t>(config_u32("compose_ger_need_level3"))};
    // PM_ExcluEquipManager reads these two keys in its constructor; the client
    // table spells them `excluisve_item_id` / `excluisve_item_exp`.
    exclusive_equip_cost_item_ = config_u32("excluisve_item_id");
    exclusive_equip_add_exp_ = config_u32("excluisve_item_exp");
    if (exclusive_equip_cost_item_ == 0) exclusive_equip_cost_item_ = 34100;
    if (exclusive_equip_add_exp_ == 0) exclusive_equip_add_exp_ = 10;
    z_equip_refine_cost_item_ = config_u32("zequip_refine_costid");
    z_equip_refine_cost_num_ = config_u32("zequip_refine_costnum");
    if (z_equip_refine_cost_item_ == 0) z_equip_refine_cost_item_ = 20134;
    if (z_equip_refine_cost_num_ == 0) z_equip_refine_cost_num_ = 5;
    formation_equip_refine_cost_item_ =
        config_u32("formationequip_refine_costid");
    formation_equip_refine_cost_num_ =
        config_u32("formationequip_refine_costnum");
    if (formation_equip_refine_cost_item_ == 0) {
      formation_equip_refine_cost_item_ = 20325;
    }
    if (formation_equip_refine_cost_num_ == 0) {
      formation_equip_refine_cost_num_ = 5;
    }
    // 巨化 (PM_LayerMainAlphaGerEnormous::refreshGerInfo reads these from
    // commonconfig; the server enforces enormous_max_level = 150).
    const uint32_t enormous_max_level = config_u32("enormous_max_level");
    if (enormous_max_level != 0) enormous_max_level_ = enormous_max_level;
  }

  {
    const TsvTable enormous_exp =
        ParseTsv(ReadFile(decoded_dir + "/xml/alphager_enormous/enormous_exp"));
    const int exp_level_col = enormous_exp.ColumnIndex("level");
    const int exp_value_col = enormous_exp.ColumnIndex("exp");
    if (exp_level_col >= 0 && exp_value_col >= 0) {
      for (const std::vector<std::string>& row : enormous_exp.rows) {
        if (row.size() <= static_cast<size_t>(std::max(exp_level_col,
                                                       exp_value_col))) {
          continue;
        }
        const std::string& raw_level = row[static_cast<size_t>(exp_level_col)];
        const std::string& raw_exp = row[static_cast<size_t>(exp_value_col)];
        if (raw_level.empty() || raw_exp.empty() ||
            !std::all_of(raw_level.begin(), raw_level.end(),
                         [](unsigned char c) { return std::isdigit(c) != 0; }) ||
            !std::all_of(raw_exp.begin(), raw_exp.end(),
                         [](unsigned char c) { return std::isdigit(c) != 0; })) {
          continue;
        }
        const uint32_t level =
            static_cast<uint32_t>(std::strtoul(raw_level.c_str(), nullptr, 10));
        const uint64_t exp = std::strtoull(raw_exp.c_str(), nullptr, 10);
        if (level == 0) continue;
        enormous_exp_by_level_[level] = exp;
      }
    }

    const TsvTable enormous_materials = ParseTsv(
        ReadFile(decoded_dir + "/xml/alphager_enormous/enormous_materials"));
    const int material_id_col = enormous_materials.ColumnIndex("id");
    const int material_ger_col = enormous_materials.ColumnIndex("ger_typeid");
    const int material_item_col =
        enormous_materials.ColumnIndex("materials");
    const int material_exp_col = enormous_materials.ColumnIndex("exp");
    if (material_id_col >= 0 && material_ger_col >= 0 &&
        material_item_col >= 0 && material_exp_col >= 0) {
      const int max_col = std::max(
          std::max(material_id_col, material_ger_col), material_item_col);
      const int max_col_all = std::max(max_col, material_exp_col);
      for (const std::vector<std::string>& row : enormous_materials.rows) {
        if (row.size() <= static_cast<size_t>(max_col_all)) continue;
        auto cell = [&row](int col) -> std::string {
          return row[static_cast<size_t>(col)];
        };
        const std::string raw_id = cell(material_id_col);
        const std::string raw_ger = cell(material_ger_col);
        const std::string raw_item = cell(material_item_col);
        const std::string raw_exp = cell(material_exp_col);
        auto numeric = [](const std::string& raw) {
          return !raw.empty() &&
                 std::all_of(raw.begin(), raw.end(), [](unsigned char c) {
                   return std::isdigit(c) != 0;
                 });
        };
        if (!numeric(raw_ger) || !numeric(raw_item) || !numeric(raw_exp)) {
          continue;
        }
        EnormousMaterialProto proto;
        proto.id = numeric(raw_id)
                       ? static_cast<uint32_t>(
                             std::strtoul(raw_id.c_str(), nullptr, 10))
                       : 0;
        proto.ger_type_id = static_cast<uint32_t>(
            std::strtoul(raw_ger.c_str(), nullptr, 10));
        proto.material_item_id = static_cast<uint32_t>(
            std::strtoul(raw_item.c_str(), nullptr, 10));
        proto.exp = std::strtoull(raw_exp.c_str(), nullptr, 10);
        if (proto.ger_type_id == 0 || proto.material_item_id == 0 ||
            proto.exp == 0) {
          continue;
        }
        enormous_materials_by_item_[proto.material_item_id] = proto;
      }
    }
  }

  // 水晶 (xml/crystal): 12 crystal types x 7 ranks. `type/rank` index the
  // per-spirit crystal state; `lmax`/ExpSum/RankCost drive level/rank formulas;
  // `roleLevle` and the gerRank/pinkrank/gerAwake columns gate which slots are
  // visible for a spirit. Type 6 (physical) and 12 (non-physical) share slot 5.
  {
    const std::string text = ReadFile(decoded_dir + "/xml/crystal");
    for (const XmlRow& row : ParseXmlRows(text, "crystal")) {
      const uint32_t type = ToU32(row.Get("type"));
      const uint32_t rank = ToU32(row.Get("rank"));
      const uint32_t max_level = ToU32(row.Get("lmax"));
      if (type < 1 || type > 12 || rank < 1 || rank > 7 ||
          max_level == 0) {
        continue;
      }
      GerCrystalProto proto;
      proto.type = static_cast<uint8_t>(type);
      proto.rank = static_cast<uint8_t>(rank);
      proto.max_level =
          static_cast<uint16_t>(max_level > 0xFFFF ? 0xFFFF : max_level);
      const uint32_t role_level = ToU32(row.Get("roleLevle"));
      proto.unlock_role_level =
          static_cast<uint16_t>(role_level > 0xFFFF ? 0xFFFF : role_level);
      const uint32_t ger_rank = ToU32(row.Get("gerRank"));
      proto.unlock_ger_rank =
          static_cast<uint16_t>(ger_rank > 0xFFFF ? 0xFFFF : ger_rank);
      const uint32_t pink_rank = ToU32(row.Get("pinkrank"));
      proto.unlock_pink_rank =
          static_cast<uint16_t>(pink_rank > 0xFFFF ? 0xFFFF : pink_rank);
      const uint32_t ger_awake = ToU32(row.Get("gerAwake"));
      proto.unlock_ger_awake =
          static_cast<uint16_t>(ger_awake > 0xFFFF ? 0xFFFF : ger_awake);
      if (const std::string* exp_sum = row.Get("ExpSum")) {
        proto.exp_sum = std::strtoull(exp_sum->c_str(), nullptr, 10);
      }
      proto.rank_cost = ToU32(row.Get("RankCost"));
      ger_crystals_[static_cast<uint16_t>((type << 8) | rank)] = proto;
    }
  }

  // 灵源装备词条书 (xml/soulequip_book): id/type/bookid TSV, 76 rows. Type
  // 115..118 picks the 19 Type-119 books a soul-equipment item may roll.
  {
    const TsvTable table = ParseTsv(
        ReadFile(decoded_dir + "/xml/soulequip_book"));
    for (const std::vector<std::string>& row : table.rows) {
      if (row.size() < 3 || row[0].empty() || row[1].empty() ||
          row[2].empty() ||
          !std::all_of(row[0].begin(), row[0].end(),
                       [](unsigned char c) { return std::isdigit(c) != 0; })) {
        continue;
      }
      SoulEquipBookProto proto;
      proto.id = static_cast<uint32_t>(
          std::strtoul(row[0].c_str(), nullptr, 10));
      const uint32_t type = static_cast<uint32_t>(
          std::strtoul(row[1].c_str(), nullptr, 10));
      proto.book_id = static_cast<uint32_t>(
          std::strtoul(row[2].c_str(), nullptr, 10));
      if (proto.id == 0 || type == 0 || type > 0xFF ||
          proto.book_id == 0) {
        continue;
      }
      proto.type = static_cast<uint8_t>(type);
      soul_equip_books_.push_back(proto);
      soul_equip_books_by_type_[proto.type].push_back(proto.book_id);
    }
  }

  // 饲育产蛋/孵化 (xml/item/egg_cultivate): 21 `<product>` star-pair recipes
  // and 21 `<egg>` incubation rows (items 31001..31021).
  {
    const std::string text =
        ReadFile(decoded_dir + "/xml/item/egg_cultivate");
    for (const XmlRow& row : ParseXmlRows(text, "product")) {
      BroodProductProto proto;
      proto.star1 = static_cast<uint8_t>(ToU32(row.Get("star1")));
      proto.star2 = static_cast<uint8_t>(ToU32(row.Get("star2")));
      proto.time_minutes = ToU32(row.Get("time"));
      if (const std::string* ids = row.Get("itemid")) {
        size_t start = 0;
        while (start <= ids->size() && proto.item_count < 3) {
          const size_t comma = ids->find(',', start);
          const std::string token =
              ids->substr(start, comma == std::string::npos
                                     ? std::string::npos
                                     : comma - start);
          const uint32_t id =
              static_cast<uint32_t>(std::strtoul(token.c_str(), nullptr, 10));
          if (id != 0 && id <= 0xFFFF) {
            proto.item_ids[proto.item_count++] = static_cast<uint16_t>(id);
          }
          if (comma == std::string::npos) break;
          start = comma + 1;
        }
      }
      if (proto.star1 == 0 || proto.star2 == 0 ||
          proto.time_minutes == 0 || proto.item_count == 0) {
        continue;
      }
      brood_products_.push_back(proto);
    }
    for (const XmlRow& row : ParseXmlRows(text, "egg")) {
      BroodEggProto proto;
      const uint32_t item_id = ToU32(row.Get("itemid"));
      proto.time_minutes = ToU32(row.Get("time"));
      if (item_id == 0 || item_id > 0xFFFF || proto.time_minutes == 0) {
        continue;
      }
      proto.item_id = static_cast<uint16_t>(item_id);
      if (const std::string* img = row.Get("img")) proto.img = *img;
      brood_eggs_[proto.item_id] = proto;
    }
  }

  // 协调训练师 (PM_BalanceTrainerManager, function type 836): four TSV tables
  // under xml/profession_coordination. position_to_ger lists the 57 trainable
  // spirits and their five active body parts; position_level carries the six
  // per-position level ladders (0..100); ger_exp maps (gerimportance, quality)
  // to the material exp; item_exp lists the six breakthrough stones 33109..33114
  // in position order.
  {
    auto is_u32 = [](const std::string& text) {
      if (text.empty()) return false;
      for (unsigned char c : text) {
        if (std::isdigit(c) == 0) return false;
      }
      return true;
    };
    auto u32 = [](const std::string& text) {
      return static_cast<uint32_t>(std::strtoul(text.c_str(), nullptr, 10));
    };
    for (auto& rows : balance_trainer_levels_) rows.assign(101, {});
    const TsvTable levels = ParseTsv(
        ReadFile(decoded_dir + "/xml/profession_coordination/position_level"));
    const int lv_pos = levels.ColumnIndex("position_id");
    const int lv_level = levels.ColumnIndex("level");
    const int lv_exp = levels.ColumnIndex("level_exp");
    const int lv_rank = levels.ColumnIndex("rank");
    const int lv_max = levels.ColumnIndex("level_max");
    const int lv_attr_type = levels.ColumnIndex("attr_type");
    const int lv_attr_value = levels.ColumnIndex("attr_value");
    if (lv_pos >= 0 && lv_level >= 0 && lv_exp >= 0 && lv_rank >= 0 &&
        lv_max >= 0 && lv_attr_type >= 0 && lv_attr_value >= 0) {
      const int max_col = std::max({lv_pos, lv_level, lv_exp, lv_rank, lv_max,
                                    lv_attr_type, lv_attr_value});
      for (const auto& row : levels.rows) {
        if (static_cast<int>(row.size()) <= max_col ||
            !is_u32(row[lv_pos]) || !is_u32(row[lv_level])) {
          continue;
        }
        const uint32_t position_id = u32(row[lv_pos]);
        const uint32_t level = u32(row[lv_level]);
        if (position_id < 1 || position_id > 6 || level > 100) continue;
        BalanceTrainerLevelProto proto;
        proto.level_exp = u32(row[lv_exp]);
        proto.rank = u32(row[lv_rank]);
        proto.level_max = u32(row[lv_max]);
        proto.attr_type = u32(row[lv_attr_type]);
        proto.attr_value = u32(row[lv_attr_value]);
        balance_trainer_levels_[position_id - 1][level] = proto;
      }
    }

    const TsvTable position_to_ger = ParseTsv(
        ReadFile(decoded_dir + "/xml/profession_coordination/position_to_ger"));
    for (const auto& row : position_to_ger.rows) {
      if (row.size() < 26 || !is_u32(row[0]) || !is_u32(row[1])) continue;
      BalanceTrainerGerProto proto;
      proto.id = u32(row[0]);
      const uint32_t ger_id = u32(row[1]);
      if (proto.id == 0 || ger_id == 0 || ger_id > 0xFFFF) continue;
      proto.ger_id = static_cast<uint16_t>(ger_id);
      for (size_t slot = 0; slot < 6; ++slot) {
        const size_t base = 2 + slot * 4;
        if (!is_u32(row[base])) continue;
        const uint32_t position_id = u32(row[base]);
        if (position_id == 0) continue;
        if (position_id > 6) continue;
        BalanceTrainerPartProto part;
        part.position_id = static_cast<uint8_t>(position_id);
        part.name = row[base + 1];
        part.image = row[base + 2];
        part.talk = row[base + 3];
        proto.parts.push_back(std::move(part));
      }
      if (proto.parts.empty()) continue;
      balance_trainer_ger_index_[proto.ger_id] = balance_trainer_gers_.size();
      balance_trainer_gers_.push_back(std::move(proto));
    }

    const TsvTable ger_exp = ParseTsv(
        ReadFile(decoded_dir + "/xml/profession_coordination/ger_exp"));
    const int ge_key = ger_exp.ColumnIndex("gerimportance");
    std::array<int, 31> ge_cols;
    ge_cols.fill(-1);
    for (int q = 0; q <= 30; ++q) {
      ge_cols[static_cast<size_t>(q)] =
          ger_exp.ColumnIndex("ger_" + std::to_string(q) + "_exp");
    }
    if (ge_key >= 0) {
      for (const auto& row : ger_exp.rows) {
        if (static_cast<int>(row.size()) <= ge_key || !is_u32(row[ge_key])) {
          continue;
        }
        const uint32_t importance = u32(row[ge_key]);
        if (importance > 0xFFFF) continue;
        std::vector<uint32_t> exps(31, 0);
        for (int q = 0; q <= 30; ++q) {
          const int col = ge_cols[static_cast<size_t>(q)];
          if (col >= 0 && static_cast<int>(row.size()) > col &&
              is_u32(row[col])) {
            exps[static_cast<size_t>(q)] = u32(row[col]);
          }
        }
        balance_material_exp_[static_cast<uint16_t>(importance)] =
            std::move(exps);
      }
    }

    const TsvTable item_exp = ParseTsv(
        ReadFile(decoded_dir + "/xml/profession_coordination/item_exp"));
    for (const auto& row : item_exp.rows) {
      if (row.empty() || !is_u32(row[0])) continue;
      const uint32_t item_id = u32(row[0]);
      if (item_id == 0 || item_id > 0xFFFF) continue;
      balance_breakthrough_items_.push_back(item_id);
    }
    std::sort(balance_breakthrough_items_.begin(),
              balance_breakthrough_items_.end());
  }

  // 精灵特训 (M54 A3, PM_SpecialTrainingManager): sPractice lists the seven
  // camps and instructor lists their training attributes. The instructor rows
  // with blank `instructor_attr` (10001..10007) are the 终极教官 placeholders,
  // assigned to the seven camps in table order.
  {
    auto read_tsv = [&decoded_dir](const std::string& file) {
      std::string text = ReadFile(decoded_dir + "/" + file);
      if (text.size() >= 3 &&
          static_cast<unsigned char>(text[0]) == 0xEF &&
          static_cast<unsigned char>(text[1]) == 0xBB &&
          static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);
      }
      return ParseTsv(text);
    };
    std::vector<uint32_t> instructor_ids;
    const TsvTable instructors = read_tsv("xml/sPractice/instructor");
    const int instructor_col = instructors.ColumnIndex("instructor_id");
    if (instructor_col >= 0) {
      for (const auto& row : instructors.rows) {
        if (static_cast<int>(row.size()) <= instructor_col) continue;
        const uint32_t id =
            ToU32(&row[static_cast<size_t>(instructor_col)]);
        if (id == 0) continue;
        if (special_training_instructors_.insert(id).second) {
          instructor_ids.push_back(id);
        }
      }
    }
    const TsvTable camps = read_tsv("xml/sPractice/sPractice");
    const int id_col = camps.ColumnIndex("sPractice_id");
    const int name_col = camps.ColumnIndex("sPractice_name");
    const int camp_col = camps.ColumnIndex("camp_name");
    if (id_col >= 0) {
      for (const auto& row : camps.rows) {
        if (static_cast<int>(row.size()) <= id_col) continue;
        const uint32_t id = ToU32(&row[static_cast<size_t>(id_col)]);
        if (id == 0 || id > 0xFF) continue;
        SpecialTrainingRoomProto proto;
        proto.id = static_cast<uint8_t>(id);
        if (name_col >= 0 && static_cast<int>(row.size()) > name_col) {
          proto.practice_name = row[static_cast<size_t>(name_col)];
        }
        if (camp_col >= 0 && static_cast<int>(row.size()) > camp_col) {
          proto.camp_name = row[static_cast<size_t>(camp_col)];
        }
        for (uint32_t instructor_id : instructor_ids) {
          if (instructor_id / 100 == static_cast<uint32_t>(id)) {
            proto.instructor_ids.push_back(instructor_id);
          }
        }
        std::sort(proto.instructor_ids.begin(), proto.instructor_ids.end());
        special_training_rooms_.push_back(std::move(proto));
      }
    }
    for (size_t i = 0; i < special_training_rooms_.size(); ++i) {
      const uint32_t ultimate_id = 10001u + static_cast<uint32_t>(i);
      if (special_training_instructors_.count(ultimate_id) != 0) {
        special_training_rooms_[i].ultimate_instructor_id = ultimate_id;
      }
    }
  }

  // 双打联赛 (M54 A3, PM_DoubleBattleManager): xml/doublebattle is a single XML
  // file with `<rank type=.. name=..>` blocks, each holding `<level num=.. score=..>`
  // thresholds and a `<rewards><reward rewardtype=.. rewardvalue=.. rewardnum=..>`
  // block. The client's initTemplete parses this exact tree (Resource1/2 aside).
  {
    const std::string text = ReadFile(decoded_dir + "/xml/doublebattle");
    size_t pos = 0;
    while ((pos = text.find("<rank", pos)) != std::string::npos) {
      const size_t after = pos + 5;
      if (after < text.size() && text[after] != ' ' && text[after] != '\t' &&
          text[after] != '\r' && text[after] != '\n' && text[after] != '>') {
        pos = after;
        continue;
      }
      const size_t tag_end = text.find('>', pos);
      if (tag_end == std::string::npos) break;
      size_t next = text.find("<rank", tag_end);
      if (next != std::string::npos) {
        const size_t next_after = next + 5;
        if (next_after < text.size() && text[next_after] != ' ' &&
            text[next_after] != '\t' && text[next_after] != '\r' &&
            text[next_after] != '\n' && text[next_after] != '>') {
          next = std::string::npos;
        }
      }
      const std::string block =
          text.substr(pos, (next == std::string::npos ? text.size() : next) - pos);
      std::vector<XmlRow> rows =
          ParseXmlRows(block.substr(0, tag_end - pos + 1), "rank");
      if (!rows.empty()) {
        DoubleBattleRankProto proto;
        const XmlRow& row = rows.front();
        const uint32_t type = ToU32(row.Get("type"));
        if (type != 0 && type <= 0xFF) {
          proto.type = static_cast<uint8_t>(type);
          if (const std::string* name = row.Get("name")) proto.name = *name;
          for (const XmlRow& level : ParseXmlRows(block, "level")) {
            DoubleBattleRankLevelProto entry;
            entry.num = static_cast<uint16_t>(ToU32(level.Get("num")));
            if (const std::string* score = level.Get("score")) {
              entry.score = std::strtoull(score->c_str(), nullptr, 10);
            }
            proto.levels.push_back(entry);
          }
          for (const XmlRow& reward : ParseXmlRows(block, "reward")) {
            RewardEntry entry;
            entry.type = static_cast<uint8_t>(ToU32(reward.Get("rewardtype")));
            entry.value = ToU32(reward.Get("rewardvalue"));
            entry.count = ToU32(reward.Get("rewardnum"));
            proto.rewards.push_back(entry);
          }
          double_battle_ranks_.push_back(std::move(proto));
        }
      }
      pos = tag_end;
    }
  }

  // 精灵皮肤 (M54 A2 切片 14, PM_GerSkinManager): SuperGer_Skin_2 maps the
  // 39 skin ids onto their owning spirit type, and gertype_remap functionid 834
  // maps the dark-gold forms to the base form so the client's
  // getSkinIDByGerTypeID accepts both. The final row of SuperGer_Skin_2 ends
  // with a replacement character after "38090"; ToU32 parses its leading run.
  {
    auto read_tsv = [&decoded_dir](const std::string& file) {
      std::string text = ReadFile(decoded_dir + "/" + file);
      if (text.size() >= 3 &&
          static_cast<unsigned char>(text[0]) == 0xEF &&
          static_cast<unsigned char>(text[1]) == 0xBB &&
          static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);
      }
      return ParseTsv(text);
    };
    const TsvTable skins = read_tsv("xml/SuperGer_Skin_2");
    const int skin_col = skins.ColumnIndex("skinid");
    const int ger_col = skins.ColumnIndex("ger_id");
    if (skin_col >= 0 && ger_col >= 0) {
      const int max_col = std::max(skin_col, ger_col);
      for (const auto& row : skins.rows) {
        if (static_cast<int>(row.size()) <= max_col) continue;
        const uint32_t skin_id = ToU32(&row[static_cast<size_t>(skin_col)]);
        const uint32_t ger_id = ToU32(&row[static_cast<size_t>(ger_col)]);
        if (skin_id == 0 || ger_id == 0) continue;
        ger_skins_[skin_id] = ger_id;
      }
    }
    const TsvTable remap = read_tsv("xml/gertype_remap");
    const int fid_col = remap.ColumnIndex("functionid");
    const int src_col = remap.ColumnIndex("srcid");
    const int dst_col = remap.ColumnIndex("dstid");
    if (fid_col >= 0 && src_col >= 0 && dst_col >= 0) {
      const int max_col = std::max({fid_col, src_col, dst_col});
      for (const auto& row : remap.rows) {
        if (static_cast<int>(row.size()) <= max_col) continue;
        if (ToU32(&row[static_cast<size_t>(fid_col)]) != 834) continue;
        const uint32_t src = ToU32(&row[static_cast<size_t>(src_col)]);
        const uint32_t dst = ToU32(&row[static_cast<size_t>(dst_col)]);
        if (src == 0 || dst == 0) continue;
        ger_type_remap_834_[src] = dst;
      }
    }
  }

  for (const StageProto& stage : stages_) {
    for (uint32_t reward_id : stage.reward_ids) {
      if (chapter_rewards_.find(reward_id) != chapter_rewards_.end()) ++box_count;
    }
  }
  std::printf("[catalog] %zu spirits, %zu chapters, %zu dungeons, %zu special dungeons, "
              "%zu star boxes, %zu boss boxes, %zu energy prices\n",
              gers_.size(), stages_.size(), dungeon_count, special_count, box_count,
              boss_count, energy_buy_prices_.size());
  std::printf("[catalog] %zu shops, %zu goods\n", shops_.size(), shop_goods_.size());
  std::printf("[catalog] %zu daily-reward rows, %zu title-reward rows\n",
              daily_rewards_.size(), title_rewards_.size());
  std::printf("[catalog] %zu z-equip upgrade rows, refine cost item=%u x%u\n",
              z_equip_upgrades_.size(), z_equip_refine_cost_item_,
              z_equip_refine_cost_num_);
  std::printf("[catalog] %zu enormous exp rows, %zu enormous materials, "
              "max level=%u\n",
              enormous_exp_by_level_.size(),
              enormous_materials_by_item_.size(), enormous_max_level_);
  std::printf("[catalog] %zu formation-equip slots, %zu attr pools, "
              "refine cost item=%u x%u\n",
              formation_equip_slots_.size(), formation_equip_pools_.size(),
              formation_equip_refine_cost_item_,
              formation_equip_refine_cost_num_);
  std::printf("[catalog] %zu daily-sign days\n", daily_signs_.size());
  std::printf("[catalog] daily-sign 7-day box: %zu rewards, %zu month rows\n",
              daily_sign_seven_.size(), daily_sign_months_.size());
  std::printf("[catalog] daily-lottery: %zu pool levels (min=%u max=%u ctod=%.2f "
              "dtoc=%.2f)\n",
              daily_lottery_levels_.size(), daily_lottery_min_bet_,
              daily_lottery_max_bet_, daily_lottery_ctod_, daily_lottery_dtoc_);
  std::printf("[catalog] %zu ticket-shop spirits (xml/item/showGer)\n",
              ticket_spirits_.size());
  std::printf("[catalog] %zu tasks (%zu main, %zu daily, %zu achievement, %zu union, "
              "%zu wor, %zu positive)\n",
              tasks_.size(), TaskIdsOfType(1).size(), TaskIdsOfType(2).size(),
              TaskIdsOfType(3).size(), TaskIdsOfType(4).size(), TaskIdsOfType(6).size(),
              TaskIdsOfType(7).size());
  std::printf("[catalog] %zu 成长主线任务 (xml/maintasks)\n", main_tasks_.size());
  std::printf("[catalog] %zu dojang chapters, unlocked at chapter %u\n",
              dojang_chapters_.size(), dojang_unlock_chapter_);
  std::printf("[catalog] %zu pokedex forms over %zu spirits / %zu areas, %zu boxes\n",
              pokedex_forms_.size(), pokedex_forms_by_ger_.size(), pokedex_area_gers_.size(),
              pokedex_rewards_.size());
  std::printf("[catalog] %zu 宝典 collect tasks, %zu 图册 rows over %zu spirits / %zu tabs\n",
              handbook_tasks_.size(), handbook_rows_.size(), handbook_base_rows_.size(),
              handbook_rows_by_label_.size());
  std::printf("[catalog] %zu 资质 levels (1..%u), %zu 资质 exp items\n",
              intelligence_levels_.size(),
              intelligence_levels_.empty() ? 0u : intelligence_levels_.back().level,
              intelligence_item_exp_.size());
  std::printf("[catalog] decompose: %zu 特性书 rows, %zu grade thresholds, "
              "exp ger(7)=%.1f gear(7)=%.1f rune(5)=%.1f trainer(5)=%.1f\n",
              decompose_book_.size(), decompose_grade_thresholds_.size(),
              EquipDecomposeExp(1, 7), EquipDecomposeExp(2, 7),
              EquipDecomposeExp(3, 5), EquipDecomposeExp(4, 5));
  std::printf("[catalog] compose: %zu recipes, %zu random costs, %zu megas, "
              "%zu mirror ranges, %zu alpha recipes, %zu supergeneral rows "
              "(target=%u item=%u x%u)\n",
              combine_recipes_.size(), random_combine_costs_.size(), combine_megas_.size(),
              mirror_ranges_.size(), alpha_ger_composes_.size(), super_gers_.size(),
              compose_target_type_id_, compose_use_item_id_, compose_use_item_num_);
  std::printf("[catalog] %zu 龙穴 islands (nature 1..20), %zu 龙穴 boxes, %zu 飞机 mines\n",
              dragon_islands_.size(), dragon_boxes_.size(), karos_mines_.size());
  std::printf("[catalog] %zu 飞机 skills, %zu 飞机 templates\n",
              airplane_skills_.size(), mega_aircraft_.size());
  std::printf("[catalog] %zu 飞机 nature rows, %zu 飞机 sign rows, %zu 飞机 combine rows\n",
              airport_natures_.size(), plane_equip_signs_.size(),
              plane_equip_combines_.size());
  size_t exclusive_levels = 0;
  for (const auto& levels : exclusive_equip_levels_) exclusive_levels += levels.size();
  std::printf("[catalog] %zu exclusive equip levels (cost=%u add_exp=%u)\n",
              exclusive_levels, exclusive_equip_cost_item_,
              exclusive_equip_add_exp_);
  if (const BuyChanceProto* chance = FindBuyChance(1); chance != nullptr) {
    std::printf("[catalog] buy-chance 1: costType=%u prices=%zu (first %u)\n",
                chance->cost_type, chance->prices.size(), chance->prices.front());
  }
  size_t ger_skill_slots = 0;
  for (const auto& [type_id, ger] : gers_) {
    (void)type_id;
    for (uint16_t skill_id : ger.skill_ids) {
      if (skill_id != 0) ++ger_skill_slots;
    }
  }
  std::printf("[catalog] %zu skills (xml/skill/skill), %zu spirit skill slots (xml/general)\n",
              skills_.size(), ger_skill_slots);
  std::printf("[catalog] %zu awake skills, %zu talents / %zu talent points, %zu medal skills, "
              "%zu medal formations, %zu Z skills / %zu Z equip items\n",
              awake_skills_.size(), talents_.size(), talent_points_.size(),
              medal_skills_.size(), medal_combinations_.size(),
              z_skills_.size(), z_equips_.size());
  std::printf("[catalog] %zu 转生突破 rank rows (xml/ger_rank_god)\n",
              ger_rank_god_costs_.size());
  std::printf("[catalog] %zu 升星 cost rows (xml/ger_rank)\n",
              ger_rank_costs_.size());
  std::printf("[catalog] %zu 闪光升阶 cost rows (xml/superger_rank), "
              "%zu branch tree bases / %zu branch targets\n",
              super_ger_rank_costs_.size(), super_ger_rank_trees_.size(),
              super_ger_rank_bases_.size());
  std::printf("[catalog] %zu crystal rows (xml/crystal)\n",
              ger_crystals_.size());
  std::printf("[catalog] %zu soul-equip book rows (xml/soulequip_book), "
              "%zu equipment types\n",
              soul_equip_books_.size(), soul_equip_books_by_type_.size());
  std::printf("[catalog] %zu brood products, %zu brood eggs "
              "(xml/item/egg_cultivate)\n",
              brood_products_.size(), brood_eggs_.size());
  std::printf("[catalog] %zu 协调训练师 targets, %zu material exp rows, "
              "%zu breakthrough items (xml/profession_coordination)\n",
              balance_trainer_gers_.size(), balance_material_exp_.size(),
              balance_breakthrough_items_.size());
  std::printf("[catalog] %zu 精灵养成 pets (%zu base), max level %u, "
              "%zu maps, %zu feed items, %zu evolution rows, %zu rewards "
              "(xml/pet)\n",
              pet_raise_gers_.size(), pet_raise_base_gers_.size(),
              static_cast<unsigned>(pet_raise_max_level_),
              pet_raise_maps_.size(), pet_raise_eats_.size(),
              pet_raise_upranks_.size(), pet_raise_rewards_.size());
  std::printf("[catalog] %zu trainer specialization skill rows, %zu character rows\n",
              trainer_special_skills_.size(), trainer_special_characters_.size());
  std::printf("[catalog] %zu 精灵特训 camps, %zu instructors (xml/sPractice)\n",
              special_training_rooms_.size(),
              special_training_instructors_.size());
  std::printf("[catalog] %zu 精灵皮肤 rows, %zu gertype remap rows\n",
              ger_skins_.size(), ger_type_remap_834_.size());
  std::printf("[catalog] %zu 双打联赛 ranks (xml/doublebattle)\n",
              double_battle_ranks_.size());
  return !gers_.empty();
}

const GerProto* Catalog::FindGer(uint32_t type_id) const {
  const auto it = gers_.find(type_id);
  return it == gers_.end() ? nullptr : &it->second;
}

std::vector<uint32_t> Catalog::GerSkinIdsForType(uint32_t ger_type) const {
  std::vector<uint32_t> out;
  if (ger_type == 0) return out;
  uint32_t remapped = 0;
  const auto remap_it = ger_type_remap_834_.find(ger_type);
  if (remap_it != ger_type_remap_834_.end()) remapped = remap_it->second;
  for (const auto& [skin_id, owner] : ger_skins_) {
    if (owner == ger_type || (remapped != 0 && owner == remapped)) {
      out.push_back(skin_id);
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

bool Catalog::IsGerSkinForType(uint32_t skin_id, uint32_t ger_type) const {
  if (skin_id == 0 || ger_type == 0) return false;
  const auto it = ger_skins_.find(skin_id);
  if (it == ger_skins_.end()) return false;
  if (it->second == ger_type) return true;
  const auto remap_it = ger_type_remap_834_.find(ger_type);
  return remap_it != ger_type_remap_834_.end() &&
         remap_it->second == it->second;
}

const GerSecondRankCostProto* Catalog::FindGerSecondRankCost(
    uint16_t spconst, uint8_t quality) const {
  if (spconst == 0) return nullptr;
  size_t index = 0;
  if (quality >= 20 && quality <= 23) {
    index = quality - 20;
  } else if (quality >= 25 && quality <= 28) {
    index = quality - 21;
  } else {
    return nullptr;
  }
  const auto it = ger_second_rank_costs_.find(spconst);
  if (it == ger_second_rank_costs_.end()) return nullptr;
  const GerSecondRankCostProto& cost = it->second[index];
  if (cost.coin == 0 || cost.food_count == 0) return nullptr;
  return &cost;
}

const GerRankGodCostProto* Catalog::FindGerRankGodCost(uint16_t rank_id) const {
  if (rank_id == 0) return nullptr;
  const auto it = ger_rank_god_costs_.find(rank_id);
  if (it == ger_rank_god_costs_.end() || it->second.items.empty()) {
    return nullptr;
  }
  return &it->second;
}

const GerRankCostProto* Catalog::FindGerRankCost(uint8_t star,
                                                 uint8_t quality) const {
  if (star < 1 || star > 7 || quality > 30) return nullptr;
  const auto it = ger_rank_costs_.find(
      static_cast<uint16_t>((static_cast<uint16_t>(star) << 8) | quality));
  if (it == ger_rank_costs_.end()) return nullptr;
  if (it->second.coin == 0 && it->second.item_cost == 0) return nullptr;
  return &it->second;
}

const GerSuperRankCostProto* Catalog::FindSuperGerRankCost(
    uint16_t ger_type_id, uint8_t quality) const {
  if (ger_type_id == 0) return nullptr;
  const auto it = super_ger_rank_costs_.find(
      (static_cast<uint32_t>(ger_type_id) << 8) | quality);
  if (it == super_ger_rank_costs_.end() || it->second.rewards.empty()) {
    return nullptr;
  }
  return &it->second;
}

const GerCrystalProto* Catalog::FindGerCrystal(uint8_t type,
                                                 uint8_t rank) const {
  if (type < 1 || type > 12 || rank < 1 || rank > 7) return nullptr;
  const auto it = ger_crystals_.find(
      static_cast<uint16_t>((static_cast<uint16_t>(type) << 8) | rank));
  return it == ger_crystals_.end() ? nullptr : &it->second;
}

uint64_t Catalog::GerCrystalLevelUpExp(uint8_t type, uint8_t rank,
                                       uint16_t level) const {
  const GerCrystalProto* proto = FindGerCrystal(type, rank);
  if (proto == nullptr || proto->max_level == 0 || proto->exp_sum == 0) {
    return 0;
  }
  // PM_CrystalManager::getCurrentRankPerLevelUpExp:
  //   d = level*20/maxLevel + 5
  //   floor((d*d*(ExpSum/maxLevel)/250)/1000)*1000
  const double d = static_cast<double>(level) * 20.0 /
                       static_cast<double>(proto->max_level) +
                   5.0;
  const double raw = ((d * d *
                       (static_cast<double>(proto->exp_sum) /
                        static_cast<double>(proto->max_level))) /
                      250.0) /
                     1000.0;
  return static_cast<uint64_t>(static_cast<int64_t>(raw)) * 1000ULL;
}

bool Catalog::IsSuperGerRankBranchType(uint16_t ger_type_id) const {
  if (ger_type_id == 0) return false;
  uint16_t base = ger_type_id;
  const auto base_it = super_ger_rank_bases_.find(ger_type_id);
  if (base_it != super_ger_rank_bases_.end()) base = base_it->second;
  return super_ger_rank_trees_.count(base) != 0;
}

bool Catalog::IsSuperGerRankTreeFood(uint16_t family_type, uint8_t quality,
                                     uint16_t food_type) const {
  if (family_type == 0 || food_type == 0) return false;
  if (food_type == family_type) return true;
  const auto base_it = super_ger_rank_trees_.find(family_type);
  if (base_it == super_ger_rank_trees_.end()) return false;
  const auto branch_it = base_it->second.find(food_type);
  if (branch_it == base_it->second.end()) return false;
  return quality <= branch_it->second;
}

bool Catalog::IsSuperGerRankBranchUpTarget(
    uint16_t source_type, uint8_t quality, uint16_t branch_type) const {
  if (source_type == 0 || branch_type == 0) return false;
  const auto tree_it = super_ger_rank_trees_.find(source_type);
  if (tree_it == super_ger_rank_trees_.end()) return false;
  const auto branch_it = tree_it->second.find(branch_type);
  return branch_it != tree_it->second.end() &&
         branch_it->second == quality;
}

bool Catalog::IsSuperGerExchangeTarget(uint16_t ger_type_id,
                                       uint8_t quality) const {
  if (ger_type_id == 0 || ger_type_id == 37350) return false;
  const auto super_it = super_gers_.find(ger_type_id);
  if (super_it == super_gers_.end() || super_it->second.sub_star != 1) {
    return false;
  }
  const auto base_it = super_ger_rank_bases_.find(ger_type_id);
  if (base_it == super_ger_rank_bases_.end() ||
      base_it->second == ger_type_id) {
    return true;
  }
  const auto tree_it = super_ger_rank_trees_.find(base_it->second);
  if (tree_it == super_ger_rank_trees_.end()) return false;
  const auto branch_it = tree_it->second.find(ger_type_id);
  if (branch_it == tree_it->second.end()) return false;
  return quality > branch_it->second;
}

const SkillProto* Catalog::FindSkill(uint16_t id) const {
  const auto it = skills_.find(id);
  return it == skills_.end() ? nullptr : &it->second;
}

const AwakeSkillProto* Catalog::FindAwakeSkill(uint16_t id) const {
  const auto it = awake_skill_index_.find(id);
  return it == awake_skill_index_.end() ? nullptr : &awake_skills_[it->second];
}

uint8_t Catalog::AwakeClassOf(uint16_t type_id) const {
  const GerProto* proto = FindAnyGer(type_id);
  if (proto == nullptr) return 255;
  if (proto->sub_star != 0) return 2;
  if (mega_ger_ids_.count(type_id) != 0) return 1;
  return 0;
}

uint8_t Catalog::AwakeMaxSkills(uint16_t type_id) const {
  const uint8_t class_id = AwakeClassOf(type_id);
  if (class_id > 2) return 0;
  return awake_unlocks_[class_id].max_awake_skill;
}

uint8_t Catalog::AwakeUnlockRank(uint16_t type_id, uint8_t slot) const {
  const uint8_t class_id = AwakeClassOf(type_id);
  if (class_id > 2 || slot == 0 || slot > 5) return 0;
  const AwakeUnlockProto& row = awake_unlocks_[class_id];
  if (slot > row.max_awake_skill) return 0;
  return row.unlock_ranks[slot - 1];
}

const AwakeLevelConsumeProto* Catalog::FindAwakeConsume(uint8_t class_id,
                                                        uint8_t level) const {
  if (class_id > 2 || level == 0 || level > 5) return nullptr;
  const AwakeLevelConsumeProto& row = awake_consumes_[class_id][level];
  if (row.level != level) return nullptr;
  return &row;
}

bool Catalog::FindResetAwakeConsume(uint8_t slot, uint16_t type_id,
                                    std::vector<AwakeConsumeItemProto>* out) const {
  if (slot == 0 || slot > 5) return false;
  const ResetAwakeLevelProto& row = reset_awake_consumes_[slot];
  if (row.level != slot) return false;
  if (!row.ger_items.empty()) {
    const auto it = row.ger_items.find(type_id);
    if (it == row.ger_items.end()) return false;
    if (out != nullptr) *out = it->second;
    return true;
  }
  if (row.items.empty()) return false;
  if (out != nullptr) *out = row.items;
  return true;
}

const TalentProto* Catalog::FindTalent(uint32_t id) const {
  const auto it = talent_index_.find(id);
  return it == talent_index_.end() ? nullptr : &talents_[it->second];
}

const TalentPointProto* Catalog::FindTalentPoint(uint32_t id) const {
  const auto it = talent_point_index_.find(id);
  return it == talent_point_index_.end() ? nullptr : &talent_points_[it->second];
}

const TrainerCareerProto* Catalog::FindTrainerCareer(uint8_t type) const {
  for (const TrainerCareerProto& career : trainer_careers_) {
    if (career.type == type) return &career;
  }
  return nullptr;
}

const TrainerCareerLevelProto* Catalog::FindTrainerCareerLevel(
    uint8_t type, uint8_t lv) const {
  const TrainerCareerProto* career = FindTrainerCareer(type);
  if (career == nullptr) return nullptr;
  for (const TrainerCareerLevelProto& level : career->levels) {
    if (level.lv == lv) return &level;
  }
  return nullptr;
}

const TrainerSkillProto* Catalog::FindTrainerSkill(uint8_t type) const {
  for (const TrainerSkillProto& skill : trainer_skills_) {
    if (skill.type == type) return &skill;
  }
  return nullptr;
}

const TrainerSkillCostProto* Catalog::FindTrainerSkillCost(
    uint8_t type, uint16_t lv) const {
  const TrainerSkillProto* skill = FindTrainerSkill(type);
  if (skill == nullptr) return nullptr;
  for (const TrainerSkillCostProto& cost : skill->costs) {
    if (cost.lv == lv) return &cost;
  }
  return nullptr;
}

const TrainerSkillAttrProto* Catalog::FindTrainerSkillAttr(
    uint8_t type, uint8_t trainer_lv) const {
  const TrainerSkillProto* skill = FindTrainerSkill(type);
  if (skill == nullptr) return nullptr;
  for (const TrainerSkillAttrProto& attr : skill->attrs) {
    if (attr.trainer_lv == trainer_lv) return &attr;
  }
  return nullptr;
}

uint16_t Catalog::TrainerSkillMaxLevel(uint8_t type, uint8_t career_lv) const {
  const TrainerSkillAttrProto* attr = FindTrainerSkillAttr(type, career_lv);
  return attr == nullptr ? 0 : attr->lvmax;
}

const TrainerSpecialSkillProto* Catalog::FindTrainerSpecialSkill(
    uint16_t id) const {
  const auto it = trainer_special_skill_index_.find(id);
  return it == trainer_special_skill_index_.end()
             ? nullptr
             : &trainer_special_skills_[it->second];
}

const TrainerSpecialCharacterProto* Catalog::FindTrainerSpecialCharacter(
    uint8_t trainer_id, uint8_t id) const {
  const uint16_t key = static_cast<uint16_t>((trainer_id << 8) | id);
  const auto it = trainer_special_character_index_.find(key);
  return it == trainer_special_character_index_.end()
             ? nullptr
             : &trainer_special_characters_[it->second];
}

const ZSkillProto* Catalog::FindZSkillRow(uint16_t row_id) const {
  const auto it = z_skill_row_index_.find(row_id);
  return it == z_skill_row_index_.end() ? nullptr : &z_skills_[it->second];
}

const ZSkillProto* Catalog::FindZSkill(uint16_t skill_id, uint8_t level) const {
  const uint32_t key = (static_cast<uint32_t>(skill_id) << 8) | level;
  const auto it = z_skill_level_index_.find(key);
  return it == z_skill_level_index_.end() ? nullptr : &z_skills_[it->second];
}

const ZEquipProto* Catalog::FindZEquip(uint32_t item_id) const {
  const auto it = z_equip_index_.find(item_id);
  return it == z_equip_index_.end() ? nullptr : &z_equips_[it->second];
}

const ZEquipProto* Catalog::FindZEquipBySkillLevel(
    uint16_t skill_id, uint8_t power_level) const {
  const uint32_t key = (static_cast<uint32_t>(skill_id) << 8) | power_level;
  const auto it = z_equip_skill_level_index_.find(key);
  return it == z_equip_skill_level_index_.end() ? nullptr : &z_equips_[it->second];
}

const MedalHandbookProto* Catalog::FindMedalHandbook(uint32_t id) const {
  const auto it = medal_handbook_index_.find(id);
  return it == medal_handbook_index_.end() ? nullptr : &medal_handbooks_[it->second];
}

const MedalHandbookProto* Catalog::FindMedalHandbookByItem(
    uint32_t item_id, uint8_t type) const {
  const uint64_t key = (static_cast<uint64_t>(type) << 32) | item_id;
  const auto it = medal_handbook_item_index_.find(key);
  return it == medal_handbook_item_index_.end() ? nullptr : &medal_handbooks_[it->second];
}

const MedalSkillProto* Catalog::FindMedalSkill(uint16_t skill_id) const {
  const auto it = medal_skill_index_.find(skill_id);
  return it == medal_skill_index_.end() ? nullptr : &medal_skills_[it->second];
}

const MedalSkillProto* Catalog::FindMedalSkillRow(uint16_t row_id) const {
  const auto it = medal_skill_row_index_.find(row_id);
  return it == medal_skill_row_index_.end() ? nullptr : &medal_skills_[it->second];
}

const MedalCombinationProto* Catalog::FindMedalCombination(uint16_t id) const {
  const auto it = medal_combination_index_.find(id);
  if (it == medal_combination_index_.end()) return nullptr;
  return &medal_combinations_[it->second];
}

void Catalog::ResolveDoubleBattleRank(uint64_t score, uint8_t* type,
                                       uint16_t* level) const {
  uint8_t best_type = 1;
  uint16_t best_level = 0;
  bool matched = false;
  for (const DoubleBattleRankProto& rank : double_battle_ranks_) {
    for (const DoubleBattleRankLevelProto& row : rank.levels) {
      if (row.score > score) continue;
      if (!matched || rank.type > best_type ||
          (rank.type == best_type && row.num > best_level)) {
        best_type = rank.type;
        best_level = row.num;
        matched = true;
      }
    }
  }
  if (type != nullptr) *type = best_type;
  if (level != nullptr) *level = best_level;
}

uint32_t Catalog::FindGerByCardImage(std::string_view image) const {
  const auto it = ger_card_index_.find(CardImageKey(image));
  return it == ger_card_index_.end() ? 0 : it->second;
}

const StageProto* Catalog::FindStage(uint32_t id) const {
  const auto it = stage_index_.find(id);
  return it == stage_index_.end() ? nullptr : &stages_[it->second];
}

const DungeonProto* Catalog::FindDungeon(uint32_t id) const {
  const auto it = dungeon_index_.find(id);
  return it == dungeon_index_.end() ? nullptr : &dungeons_[it->second];
}

const ChapterRewardProto* Catalog::FindChapterReward(uint32_t id) const {
  const auto it = chapter_rewards_.find(id);
  return it == chapter_rewards_.end() ? nullptr : &it->second;
}

const SpecialDungeonProto* Catalog::FindSpecialDungeon(uint32_t id) const {
  const auto it = special_dungeon_index_.find(id);
  return it == special_dungeon_index_.end() ? nullptr : &special_dungeons_[it->second];
}

const BountyBossProto* Catalog::FindBountyBoss(uint16_t id) const {
  const auto it = bounty_boss_index_.find(id);
  return it == bounty_boss_index_.end() ? nullptr : &bounty_bosses_[it->second];
}

const BountyBossProto* Catalog::FindBountyBossByReward(
    uint32_t reward_id) const {
  for (const BountyBossProto& boss : bounty_bosses_) {
    if (boss.reward_id == reward_id) return &boss;
  }
  return nullptr;
}

const BountyRewardProto* Catalog::FindBountyReward(uint32_t id) const {
  const auto it = bounty_rewards_.find(id);
  return it == bounty_rewards_.end() ? nullptr : &it->second;
}

const ShopProto* Catalog::FindShop(uint32_t id) const {
  const auto it = shop_index_.find(id);
  return it == shop_index_.end() ? nullptr : &shops_[it->second];
}

const ShopGoodsProto* Catalog::FindShopGoods(uint32_t id) const {
  const auto it = shop_goods_.find(id);
  return it == shop_goods_.end() ? nullptr : &it->second;
}

std::vector<const ShopGoodsProto*> Catalog::ShopGoodsOfShop(uint32_t shop_id) const {
  std::vector<const ShopGoodsProto*> out;
  out.reserve(shop_id == kShopUnionCoinId ? 725 : 64);
  for (const auto& [id, goods] : shop_goods_) {
    (void)id;
    if (goods.shop_id == shop_id) out.push_back(&goods);
  }
  std::sort(out.begin(), out.end(), [](const ShopGoodsProto* a, const ShopGoodsProto* b) {
    return a->id < b->id;
  });
  return out;
}

const std::vector<uint32_t>& Catalog::DungeonsOfChapter(uint32_t chapter_id) const {
  static const std::vector<uint32_t> kEmpty;
  const auto it = chapter_dungeons_.find(chapter_id);
  return it == chapter_dungeons_.end() ? kEmpty : it->second;
}

const StageProto* Catalog::StageByIndex(size_t index) const {
  return index < stages_.size() ? &stages_[index] : nullptr;
}

uint8_t Catalog::GerIntelligenceLevelForExp(uint64_t exp) const {
  if (intelligence_levels_.empty()) return 1;
  uint8_t level = 1;
  for (const GerIntelligenceLevelProto& row : intelligence_levels_) {
    if (exp < row.exp) break;
    level = row.level;
  }
  return level;
}

std::vector<uint16_t> Catalog::AlphaSoulCandidatesForMaterial(
    uint32_t material_item_id) const {
  std::vector<uint16_t> candidates;
  if (material_item_id < kAlphaSoulMaterialMin ||
      material_item_id > kAlphaSoulMaterialMax) {
    return candidates;
  }
  const uint32_t offset = material_item_id - kAlphaSoulMaterialMin;
  const uint8_t quality = static_cast<uint8_t>(
      offset / kAlphaSoulMaterialPerQuality + 1u);
  const uint32_t group = offset % kAlphaSoulMaterialPerQuality;
  for (const AlphaSoulProto& soul : alpha_souls_) {
    if (soul.quality != quality) continue;
    bool match = false;
    if (group == 0) {
      match = soul.type >= 1 && soul.type <= 3;
    } else if (group == 1) {
      match = soul.type >= 4 && soul.type <= 6;
    } else if (group == 2) {
      match = soul.type >= 7 && soul.type <= 8;
    } else {
      match = soul.type >= 9 && soul.type <= 10;
    }
    if (match) candidates.push_back(soul.id);
  }
  return candidates;
}

uint16_t Catalog::AlphaSoulForMaterial(uint32_t material_item_id,
                                       uint32_t roll) const {
  const std::vector<uint16_t> candidates =
      AlphaSoulCandidatesForMaterial(material_item_id);
  if (candidates.empty()) return 0;
  return candidates[static_cast<size_t>(roll) % candidates.size()];
}

std::vector<ItemProto::AttributeProto> Catalog::AlphaSoulAttrs(
    uint16_t soul_id) const {
  std::vector<ItemProto::AttributeProto> attrs;
  if (const AlphaSoulProto* soul = FindAlphaSoul(soul_id)) {
    attrs.push_back(ItemProto::AttributeProto{soul->attr_type,
                                              soul->attr_value});
  }
  return attrs;
}

}  // namespace pkq
