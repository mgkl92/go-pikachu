// Static game data loaded from the client's decoded tables.
#ifndef PKQ_CATALOG_HPP_
#define PKQ_CATALOG_HPP_

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace pkq {

struct GerProto {
  uint32_t type_id = 0;
  std::string name;
  // 神宠 marker from `xml/supergeneral`: 38017 神之领域 and the clone
  // "不能复制超级精灵" rules need to distinguish super spirits from the
  // regular `xml/general` rows.
  bool is_divine = false;
  // `xml/mirgeneral`: phantom/shadow-team spirits ("幻.*"), `Templete::isMirage`
  // at +0x77. Their main-team medal row renders 8 slots (0..7) and skips the
  // normal/alpha star gate; `born_medal_slot` is the row's `bornMedalSlot`.
  bool is_mirage = false;
  uint8_t born_medal_slot = 0;
  uint8_t star = 0;
  // `general.spconst` selects the client's `TK_GerSpCostTemplete` row; 7001 /
  // 7002 / 7003 are the three 二转升星 (`ger_rank_second`) cost families.
  uint16_t spconst = 0;
  // `general.rankgod1` / `general.ranksaint1`: the `xml/ger_rank_god` row
  // consumed by the quality-24 / quality-29 二转换体 breakthrough.
  uint16_t rank_god1 = 0;
  uint16_t rank_saint1 = 0;
  // `supergeneral.super_star` (0/1/2; 0 for regular `general` rows), the
  // GerTemplete "sub star" that selects awake unlock and consume tables.
  uint8_t sub_star = 0;
  // `gerimportance` (general/supergeneral): 70 = ordinary 7-star fodder,
  // 71 = regular 7-star coordinator spirit, 72 = 闪光, 73 = 超神精灵,
  // 74 = 暗金. 协调训练师 (function 836) accepts only importance <= 70 as
  // upgrade material (`onCheckImportance` rejects > 70).
  uint16_t importance = 0;
  // `general.islight` = 1 for the 闪光 variant (22010 for 2010 etc.). The
  // pokedex counts those separately (ger_handbook_task type 9).
  bool is_light = false;
  // `general/supergeneral.IsPhy`: GerTemplete::getIsphysics. sc_crystal_info
  // sends 1 + is_physics as the GerData::setIsPhysics flag (1 false, 2 true),
  // and crystal slot 5 is type 6 when physical else type 12.
  bool is_physics = false;
  // `general.enchantType` 1..8, the 系别 the 闪光能力 page groups spirits by (see
  // HandbookFlashRowProto). 0 for rows that are not usable spirits (trainers).
  uint8_t enchant_type = 0;
  uint32_t attack = 0;
  uint32_t hp = 0;
  // `<Atrributes><Attribute Type="N" Value="V"/>`: the base attribute sheet
  // (1 攻击 / 2 生命 / 3 破甲 / 4 护甲 / 5 法穿 / 6 法抗 / 7 暴击 / ... / 27 速度).
  // `sc_ger_detail` reads 20 of these by type; a missing type answers 0.
  std::unordered_map<uint8_t, uint32_t> attributes;
  // `<skills>` slots from `xml/general`: index 0..11 = skill1..skill12,
  // index 12 = skill100. 0 means the slot is empty. Slot semantics are still
  // being catalogued in M46; the raw IDs are kept so the battle skill engine can
  // resolve them without guessing.
  std::array<uint16_t, 13> skill_ids{};

  [[nodiscard]] uint32_t Attribute(uint32_t type) const {
    const auto it = attributes.find(static_cast<uint8_t>(type));
    return it == attributes.end() ? 0 : it->second;
  }

  [[nodiscard]] uint16_t SkillId(int slot) const {
    if (slot >= 1 && slot <= 12) return skill_ids[static_cast<size_t>(slot - 1)];
    if (slot == 100) return skill_ids[12];
    return 0;
  }
};

// One non-transmigration segment of `xml/ger_rank_second` (quality 20..23 /
// 25..28) for one `spconst` family. `coin` is deducted from role gold and
// `food_count` same-star, non-light, quality-0 bodies are consumed.
struct GerSecondRankCostProto {
  uint32_t coin = 0;
  uint32_t food_count = 0;
};

// One row of `xml/skill/skill` (1483 rows in v9.7.1). `damage_type` follows
// TK_SkillData::getIsPhysics: 5..8 physical, 0..4 non-physical; the exact
// element names are not verified yet, so only the raw value is stored here.
struct SkillProto {
  uint16_t id = 0;
  std::string name;
  uint8_t damage_type = 0;
  std::string description;
};

// One row of `xml/skill/awakeSkill` (191 rows in v9.7.1). The ids live in a
// separate namespace from `xml/skill/skill`: 1101..1106 collide numerically with
// main skills such as 魔龙之力 but describe different awaken passives.
struct AwakeSkillProto {
  uint16_t id = 0;
  uint8_t rank = 0;
  std::string name;
  std::string icon;
  std::string description;
  float value1 = 0.0f;
  float value2 = 0.0f;
};

// One row of `xml/description/awakeunlock` (3 rows in v9.7.1): class 0 is
// regular spirits, class 1 mega spirits (xml/item/megaGer), class 2 super
// spirits (supergeneral.super_star != 0). unlock_ranks[slot - 1] is the wire
// gerQuallity required to activate that slot; 0 means slot 1 is free.
struct AwakeUnlockProto {
  uint8_t class_id = 0;
  uint8_t max_awake_skill = 0;
  std::array<uint8_t, 5> unlock_ranks{};
};

struct AwakeConsumeItemProto {
  uint32_t item_type_id = 0;
  uint32_t item_num = 0;
};

// One row of `xml/ger_rank_god` (`<ger id="30007">` + item type/num pairs).
// The quality-24 / quality-29 special breakthrough in
// `cs_ger_second_transmigration` consumes these items instead of coins/food.
struct GerRankGodCostProto {
  uint16_t rank_id = 0;
  std::vector<AwakeConsumeItemProto> items;
};

// One row of `xml/ger_rank` (`<rank star="template gestar 1..7"
// quality="target star step 0..30" coin="..." itemcost="..."/>`).
// `xml/ger_rank_light` ships the same rows. Coin is deducted from
// `role.gold`; item_cost is the count of item 20071 星之砂 consumed for the
// normal `cs_ger_batch_uprank` evolution steps below quality 20.
struct GerRankCostProto {
  uint32_t coin = 0;
  uint32_t item_cost = 0;
};

// One row of `xml/crystal` (`<crystal type="1..12" rank="1..7" .../>`).
// Crystals are per-spirit progression entries sent by cs_crystal_info
// (0x533a) and advanced by cs_crystal_uplevel/uprank (0x5335/0x5337).
// ExpSum/max_level feed getCurrentRankPerLevelUpExp; RankCost is the number of
// item 32024 needed to advance from this rank; unlock_* picks which crystal
// slots are visible for the spirit.
struct GerCrystalProto {
  uint8_t type = 0;
  uint8_t rank = 0;
  uint16_t max_level = 0;
  uint16_t unlock_role_level = 0;
  uint16_t unlock_ger_rank = 0;
  uint16_t unlock_pink_rank = 0;
  uint16_t unlock_ger_awake = 0;
  uint64_t exp_sum = 0;
  uint32_t rank_cost = 0;
};

// One row of `xml/soulequip_book`: a soul-equipment item type (115..118) may
// roll only the 19 Type-119 affix books listed for it (columns id/type/bookid).
struct SoulEquipBookProto {
  uint32_t id = 0;
  uint8_t type = 0;
  uint32_t book_id = 0;
};

// One `<product star1 star2 time itemid/>` row of `xml/item/egg_cultivate`.
// The client's getPredictDuration uses the unordered star pair to find the
// row's minute count, and the comma list is the pool of eggs the product
// machine can pay when it matures.
struct BroodProductProto {
  uint8_t star1 = 0;
  uint8_t star2 = 0;
  uint32_t time_minutes = 0;
  std::array<uint16_t, 3> item_ids{};
  uint8_t item_count = 0;
};

// One `<egg itemid time img/>` row of `xml/item/egg_cultivate`: an egg item
// placed into the brood (incubation) machine and its minute count.
struct BroodEggProto {
  uint16_t item_id = 0;
  uint32_t time_minutes = 0;
  std::string img;
};

// `xml/profession_coordination/position_to_ger`: one coordinator spirit row
// (table `id` + `ger_id`) with the active body parts of that spirit. Each
// spirit lists five active parts; the unused slot has position_id 0.
struct BalanceTrainerPartProto {
  uint8_t position_id = 0;
  std::string name;
  std::string image;
  std::string talk;
};

struct BalanceTrainerGerProto {
  uint32_t id = 0;
  uint16_t ger_id = 0;
  std::vector<BalanceTrainerPartProto> parts;
};

// `xml/profession_coordination/position_level`: one (position, level) row.
// `level_exp` is the exp needed to reach the next level, `level_max` the cap
// of the current rank block (5/10/.../100), and `attr_type`/`attr_value` the
// secondary attribute granted at that level (37..42 pass through
// serverAttrToClientAttr unchanged).
struct BalanceTrainerLevelProto {
  uint32_t level_exp = 0;
  uint32_t rank = 0;
  uint32_t level_max = 0;
  uint32_t attr_type = 0;
  uint32_t attr_value = 0;
};

// One `<reward>` under `xml/superger_rank`'s `<gerrank gerid="..." rank="...">`.
// reward_type 1 is currency/items (value_id 20007 = coin, other ids = item
// stacks); reward_type 2 is the required count of matching super spirits with
// quality >= limit (the sheet spells the threshold as `rank`).
struct GerSuperRankRewardProto {
  uint8_t reward_type = 0;
  uint16_t value_id = 0;
  uint32_t number = 0;
  uint16_t limit = 0;
};

struct GerSuperRankCostProto {
  std::vector<GerSuperRankRewardProto> rewards;
};

// One `<level>` row under `xml/item/AwakeConsume`'s `<IsMega value="N">`.
struct AwakeLevelConsumeProto {
  uint8_t level = 0;
  uint8_t consume_same_ger_num = 0;
  std::vector<AwakeConsumeItemProto> items;
};

// One `<level>` row of `xml/item/ResetAwakeConsume`. Levels 1..3 carry generic
// items; levels 4..5 carry one `<Ger typeID=...>` cost block per spirit id.
struct ResetAwakeLevelProto {
  uint8_t level = 0;
  std::vector<AwakeConsumeItemProto> items;
  std::unordered_map<uint16_t, std::vector<AwakeConsumeItemProto>> ger_items;
};

struct TalentLockProto {
  uint32_t need_id = 0;
  uint32_t need_point = 0;
};

// One node of `xml/skill/roletalent` (39 talent trees / 4920 point rows in
// v9.7.1). Point ids exceed uint16 and are role-level passives, not spirit
// skill slots.
struct TalentProto {
  uint32_t id = 0;
  uint32_t pos_x = 0;
  uint32_t pos_y = 0;
  uint32_t rank_cost = 0;
  uint32_t max_points = 0;
  uint32_t total_talent = 0;
  std::string name;
  std::string name1;
  std::string icon;
  std::string icon1;
  std::vector<TalentLockProto> locks;
  std::vector<uint32_t> point_ids;
};

struct TalentPointProto {
  uint32_t id = 0;
  uint32_t talent_id = 0;
  uint16_t level = 0;
  uint8_t rank = 0;
  int32_t num1 = 0;
  uint32_t update_need = 0;
  uint32_t time = 0;
  std::string description;
};

// One row of `xml/zskill_des` (96 rows / 24 flash/Z skill ids in v9.7.1).
// These ids (27130..37290) are absent from the main `xml/skill/skill` table and
// carry descriptions per level instead of a damageType column. Row 29 is a
// duplicate 27350 level-1 row named 闪光·呆呆; the raw row is preserved and
// `FindZSkill(skill_id, level)` keeps the first row (row 13).
struct ZSkillProto {
  uint16_t row_id = 0;
  uint16_t skill_id = 0;
  uint8_t level = 0;
  std::string name;
  std::string description;
};

// One row of `xml/zequip` with a non-zero skill_id (96 key-stone items in
// v9.7.1): item 164xx/165xx/166xx/167xx map to power_level 1..4 and energy
// 5..8 for the 24 Z skills.
struct ZEquipProto {
  uint32_t item_id = 0;
  uint8_t energy = 0;
  uint8_t power_level = 0;
  uint16_t ger_id = 0;
  uint16_t skill_id = 0;
};

// One row of `xml/medal/medal_handbook_list` (30 normal + 30 alpha + 30 shadow
// rows in v9.7.1). `id` is the handbook row id, `type` is 1 normal / 2 alpha /
// 3 shadow, and the three types reuse the same `item_id` (43001..43030) and
// `medal_id` (1..30). `medal_attr` is the attribute template; the instance value
// is rolled in [medal_range_min, medal_range_max] and formatted as a percent of
// 100 when `medal_percent` is 1.
struct MedalHandbookProto {
  uint32_t id = 0;
  uint16_t medal_id = 0;
  uint32_t item_id = 0;
  uint8_t type = 0;            // 1 normal, 2 alpha, 3 shadow
  uint8_t quality = 0;         // 1..5
  uint8_t mystic = 0;
  uint8_t subtype = 0;
  std::string name;
  std::string description;
  uint8_t effect_type = 0;     // 1 team-wide
  std::string effect;
  std::string condition;
  // Medal task row rendered by PM_LayerMedalRewardUnit::getTaskDesc: the client
  // looks up text key 0x4D13B08 + type (`80821000 + type`); type 4 also reads
  // `list[0]` as an item id for the `%s` name. Derived from `condition` at load
  // time; 0 means the row has no task row (condition "活动获得").
  uint8_t task_type = 0;
  uint32_t task_need = 0;
  uint64_t task_item = 0;
  uint16_t medal_skill_id = 0;
  uint32_t medal_attr = 0;
  uint32_t medal_range_min = 0;
  uint32_t medal_range_max = 0;
  uint8_t medal_percent = 0;
};

// One data row of `xml/medal/medal_skill` (30 rows in v9.7.1). Its skill_id
// always exists in the main skill table; the row's own damage_type=1 conflicts
// with the main table's damageType=8, so the main row stays authoritative for
// combat and the raw medal row is preserved for audit.
struct MedalSkillProto {
  uint16_t id = 0;
  uint32_t action_id = 0;
  uint16_t skill_id = 0;
  uint8_t damage_type = 0;
  std::string name;
  std::string description;
};

// One row of `xml/medal/medal_combination` (7 formations in v9.7.1).
// combination_type 1 = 3-medal formation, 2 = 4-medal formation. The compose
// column lists the medal skill ids required to activate the formation.
struct MedalCombinationProto {
  uint16_t id = 0;
  uint8_t type = 0;
  std::string name;
  std::vector<uint16_t> medal_skill_ids;
  std::string description;
};

// One line of a chapterreward block (xml/chapter/chapterreward). `type` is the
// table's rewardtype: 1 = item. 20007 and 20008 are the gold and diamond
// currencies (they live on the role, not in the bag); everything else is a bag
// item.
struct RewardEntry {
  uint8_t type = 0;
  uint32_t value = 0;  // `rewardvalue`: item id
  uint32_t count = 0;  // `rewardnum`
};

// A star box of one chapter. `id` is the chapterreward `rewardid`:
// 10000 + tier * 100 + chapter number, so 10101 = tier 1 chapter 1 and
// 10301 = tier 3 chapter 1. The chapter page lists which boxes a chapter has,
// in box order (chapterpage1 <chapter><rewards><reward id=.../>).
// 精灵养成 (PM_RaiseManager, M54 A2 切片 12, xml/pet/*): the client loads six
// TSV tables under xml/pet and drives the raise scene from their contents.
// `pet_ger` lists the 51 pet forms (22 base forms ending in ...1 and 29
// evolutions); `pet_ger_exp` is the cumulative growth curve up to level 100;
// `pet_ger_map` are the three adventure maps (the client sums the four scene
// pet levels against `unlockLv`); `pet_ger_eat` maps the twelve feed items to
// a satiety value; `pet_ger_uprank` carries the three visible evolution task
// strings for each edge; `pet_ger_effect` selects the passive effect per pet;
// `pet_ger_raise_reward` is the score-threshold reward ladder and
// `pet_ger_rank_reward` the seasonal rank ladder; `pet_ger_unlock_ground`
// opens scenes 2..4 at 4/8/12 successful evolutions.
struct PetRaiseGerProto {
  uint16_t ger_id = 0;
  std::string name;
};

struct PetRaiseMapProto {
  uint16_t map_id = 0;
  uint32_t unlock_lv = 0;
  std::string name;
};

struct PetRaiseEatProto {
  uint32_t item_id = 0;
  std::string desc;
  uint32_t full_value = 0;
};

struct PetRaiseUprankProto {
  uint16_t ger_id = 0;
  uint16_t new_ger_id = 0;
  std::array<std::string, 3> tasks;
};

struct PetRaiseEffectProto {
  uint16_t ger_id = 0;
  uint8_t effect_type = 0;
  std::string desc;
};

struct PetRaiseGroundProto {
  uint8_t ground_id = 0;
  uint32_t condition_type = 0;
  uint32_t condition_value = 0;
  std::string name;
};

struct PetRaiseRewardProto {
  uint32_t id = 0;
  uint32_t rank_min = 0;
  uint32_t rank_max = 0;
  std::vector<RewardEntry> entries;
};

// 精灵特训 (M54 A3, PM_SpecialTrainingManager 0x5BCD..0x5BD6).
// `xml/sPractice/sPractice` lists the seven camps (`sPractice_id` 11, 12, 21,
// 31, 32, 41, 42) and `xml/sPractice/instructor` lists their instructors
// (ids 1101..4208, grouped by `instructor_id / 100 == sPractice_id`; the seven
// blank-attr rows 10001..10007 are the 终极教官 placeholders).
struct SpecialTrainingRoomProto {
  uint8_t id = 0;
  std::string practice_name;
  std::string camp_name;
  std::vector<uint32_t> instructor_ids;
  uint32_t ultimate_instructor_id = 0;
};

// 双打联赛 (M54 A3, PM_DoubleBattleManager 0x52DB..0x52EA).
// `xml/doublebattle` is a single XML file with seven `rank` rows (type 1..7,
// names 英勇青铜..最强王者); each row carries `level num/score` thresholds and a
// `rewards` block of `rewardtype/rewardvalue/rewardnum` season rewards. The
// client's PM_DoubleBattleManager::initTemplete inserts one template per type
// and derives the player's current rank/level from the score.
struct DoubleBattleRankLevelProto {
  uint16_t num = 0;      // 1..5 (type 1 also has num 0 at score 0)
  uint64_t score = 0;
};

struct DoubleBattleRankProto {
  uint8_t type = 0;
  std::string name;
  std::vector<DoubleBattleRankLevelProto> levels;
  std::vector<RewardEntry> rewards;
};

struct ChapterRewardProto {
  uint32_t id = 0;
  std::vector<RewardEntry> entries;
};

struct StageProto {
  uint32_t id = 0;
  uint32_t number = 0;
  std::string name;
  uint32_t need_level = 1;
  // Difficulty page: 1 = chapterpage1 (normal, chapterlist), 2 = chapterpage2
  // (hard, chapterlist2), 4 = chapterpage4 (archipelago, chapterlist3).
  // PM_AbsolvedConfigure keeps five page lists indexed by `type - 1`
  // (queryChapterPage @0x1185040 rejects anything outside 1..5), so this page id
  // is the `type` byte sc_battle_progress and cs_battle_info must carry; the
  // chapter rows' own `type` column is 0 for every chapter.
  uint16_t page = 1;
  uint16_t need_pass = 0;   // chapterlist `activeneedpass`: chapter that unlocks this
  // chapterreward ids of this chapter's star boxes, in box order (1-based box
  // index = position + 1). Chapter 1001 has one box, 1003 has two.
  std::vector<uint32_t> reward_ids;
  // Boss box (xml/chapter/boss_reward): the last dungeon of the chapter pays
  // these once, after it has been cleared. 0 when the chapter has no boss row.
  uint32_t boss_dungeon_id = 0;
  std::vector<RewardEntry> boss_rewards;
};

// One dungeon of a chapter (xml/chapter/chapter_<chapterId>). The chapter page
// lists these; cs_battle_challenge and the reward/reset commands carry the
// dungeon id, while cs_battle_info carries the chapter id (the chapter row owns
// the list). The dungeon's own activeneedpass is what chains them (the first
// dungeon of the next chapter needs the last dungeon of the previous one).
struct DungeonProto {
  uint32_t id = 0;
  uint32_t chapter_id = 0;
  uint32_t number = 0;        // 1-based position inside the chapter
  std::string name;
  uint32_t need_pass = 0;     // dungeon id that unlocks this one; 0 = first
  uint32_t energy_cost = 1;   // `costenergy`
  uint32_t reward_exp = 0;    // `exprole`
  uint32_t reward_gold = 0;   // `coin`
  uint32_t enemy_type_id = 0; // `dungeon_icon`, a `general` type id
  uint16_t enemy_level = 1;   // `dungeon_level`
  uint16_t max_times = 0;     // `maxtimes`, sent back as PM_DungeonInfo.restTimes
};

// One row of `xml/dojangchapter` (道馆, function type 813). The table holds 16
// rows; PM_DojangManager::initTemplate @0x1261fcc reads exactly these attributes
// (unlockchapterid on the root, then id/reward1/reward2/spine/animation/
// gerImage/lockdesc/name/bgimg per <chapter>) and PM_LayerDojangMain::init
// @0x1466144 builds one card per row from that template map.
struct DojangChapterProto {
  uint32_t id = 0;
  std::string name;      // name="枯叶道馆"
  // lockdesc="通关普通副本第15章解锁". PM_NodeDojangUnit::onResetWnd @0x1992584
  // writes it into m_pTTFLockDesc (+0x220) when the chapter's state is 1, so it
  // is the text a locked card shows.
  std::string lock_desc;
  // reward1/reward2 are `xml/item/item` ids, not reward-table ids:
  // 7804 = 大翼黑龙石碎片, 7230 = 炎系键石碎片. PM_NodeDojangUnit::init builds the
  // two reward icons from them (PM_NodeDojangItem::init(tid) @0x199276c).
  uint32_t reward_item1 = 0;
  uint32_t reward_item2 = 0;
  // The spirit the card shows is resolved from `gerImage` (chapter 1's
  // car_ger_17183 is 大翼黑龙 = general 7200): the table has no numeric enemy
  // column, but every `car_ger_*.pvr.ccz` doubles as a `general.gercard*`, so the
  // dojang fight can field the 馆长's real spirit. 0 = not resolvable.
  uint32_t boss_type_id = 0;
};

// One row of `xml/allbuy`: the price ladder behind PM_LayerBuyChance, the generic
// 「买次数」 dialog. PM_BuyChanceManager::initTemplate @0x11f146c reads
// `id`/`costType`/`costArray`; getCost @0x11f0fac returns costArray[index] and
// clamps to the last entry once the array runs out. PM_LayerDojangMain::
// onBuyChance @0x1465bdc always opens the dialog with id 1, which is
// `costType="20008"` (钻石) and `costArray="200,400,600"`: three purchases a
// day, priced by how many were already bought today.
struct BuyChanceProto {
  uint32_t id = 0;
  uint32_t cost_type = 0;        // 20008 = 钻石, 20007 = 金币 (xml/item/item ids)
  std::vector<uint32_t> prices;  // `costArray`, index = purchases made today
  [[nodiscard]] uint32_t PriceAt(uint32_t index) const {
    if (prices.empty()) return 0;
    const size_t i = index < prices.size() ? index : prices.size() - 1;
    return prices[i];
  }
};

// A special dungeon from `xml/chapter/chapter_special.xml`. The file holds three
// kinds of one-off dungeons (the header comment: 1 = elite, 2 = treasure,
// 3 = adventure); they belong to the 4xxx chapters but no `chapter_<id>` file or
// chapterlist row exists for those, so they are not part of the chapter chain.
// Their protocol is the `cs_battle_elite` family, not `cs_battle_info`.
struct SpecialDungeonProto {
  uint32_t id = 0;
  uint32_t belong_chapter_id = 0;  // `belongChapterID`, 4001-4080
  uint16_t special_type = 0;       // `specialType`: 1 elite, 2 treasure, 3 adventure
  uint32_t number = 0;             // `Number`
  std::string name;
  uint32_t need_pass = 0;    // `activeneedpass`, another dungeon id; 0 = open
  uint32_t energy_cost = 1;  // `costenergy`
  uint32_t reward_exp = 0;   // `exprole`
  uint32_t reward_general_exp = 0;  // `expgeneral`
  uint32_t reward_gold = 0;  // `coin`
  uint32_t drop_item1 = 0;   // `dropitem1`, a preview item for PM_RewardInfo
  uint32_t drop_item2 = 0;   // `dropitem2`
  uint32_t enemy_type_id = 0;  // `dungeon_icon`, a `general` type id
  uint16_t enemy_level = 1;    // `dungeon_level`
  uint16_t max_times = 0;      // `maxtimes`
};

// 赏金/史诗副本 (function type 837, PM_BountyManager). `bounty_dungeon` holds
// 3 `<bounty_dungeon>` groups of 10 `<boss>` rows; the boss `id` doubles as the
// chapter id and the `rewardid` of `bountyrreward`.
struct BountyBossProto {
  uint16_t id = 0;
  uint8_t tier = 0;  // 1..3 (dun_id)
  uint8_t order = 0; // 0-based position within the tier
  std::string name;
  uint16_t icon = 0;       // boss_ico1, a general type id
  uint32_t reward_id = 0;  // `rewardid` in bountyrreward
  uint16_t next_id = 0;    // previous boss' next pointer; 0 = tier last
};

struct BountyRewardProto {
  uint32_t id = 0;
  std::vector<RewardEntry> entries;
};

// One day of `xml/sign` (新签到, function type 818). PM_NewDailyRewardDataManager::
// initDailyXml @0x12408d0 loads that file; the client renders the day cards from
// it locally and the server only sends which days are already signed. `price` is
// the 补签 diamond cost of that day and `kind` is the table's own type column
// (1 = normal day, 2 = mega fragment day 7/14/21/28).
struct DailySignProto {
  uint8_t day = 0;      // 1..31
  uint8_t kind = 0;     // `type`
  uint32_t price = 0;   // `price`, diamonds for cs_dSign_reSign
  std::vector<RewardEntry> rewards;
};

// One row of xml/sign's `<rewardmouth mouth="1" itemid=".." itemid1=".."
// itemid2=".." gertypeid=".."/>`: the monthly box (cs_dSign_get_monReward
// 0x420E). `item_ids` are the three fragment items the box pays and shows;
// `ger_type_id` is the month's spirit, which in this client is a
// `supergeneral` id (37350) rather than a `general` row, so the server cannot
// grant it yet - see M15_DSIGN.md §7.
struct DailySignMonthProto {
  uint8_t month = 0;          // `mouth`, 1..12
  uint32_t item_ids[3] = {0, 0, 0};  // `itemid` / `itemid1` / `itemid2`
  uint32_t ger_type_id = 0;   // `gertypeid`
};

// One `<lottery typeid=N>` block of `xml/sign_lottery` (新签到 lottery pool).
// The client's PM_LayerDailyRewardPool draws from the block matching the
// server's PoolLv; the root `<lotteries min max ctod dtoc>` also drives the
// slot-machine bet bounds and the diamond<->chip exchange rates.
struct DailyLotteryLevelProto {
  uint8_t type_id = 0;  // `typeid`, 1..6 (pool level)
  std::vector<RewardEntry> rewards;
};

// One row of `xml/activatys` (plain XML: <activaty type="502" name="招财"
// level="1" activateccbi="ccbfiles/obj_event_btn_4.ccbi"/>). The `type` doubles
// as the FunctionManager id of the activity panel (501 = 0x1F5 体力泉水, 502 =
// 0x1F6 招财, ...), which is what cs_activity_get_list (0x2E7E) carries in its
// activityID field. `activateccbi` is the entry button CCB loaded by
// PM_NodeSubActivatyEntry::init via PM_ActivatyConfigure::queryActivatyItemByType.
struct ActivityItemProto {
  uint32_t type = 0;
  uint32_t need_level = 0;
  std::string name;
  std::string activate_ccbi;
};

// One row of `xml/ger_intelligence/ger_intelligence_level`: the 资质 (spirit
// aptitude) curve. `exp` is a *cumulative* threshold, not a per-level delta:
// PM_NodeGerIntelligence::onResetWnd @0x1b40d2c draws the bar as
// (exp - level.exp) / (next.exp - level.exp) and PM_DataHelper::canIntelligenceUp
// @0x13504a4 looks the level up directly by exp, so a row's exp is "total exp
// needed to sit at this level". `attr_addition` is a 万分比 (100 = +1%): the panel
// prints it as value * 0.01 next to the level's `desc` (普通I, 究极神兽12星, ...).
// 85 rows in this build, level 1 = 0 万分比 (no bonus yet).
struct GerIntelligenceLevelProto {
  uint8_t level = 0;
  uint32_t exp = 0;
  std::string desc;
  uint32_t attr_addition = 0;
};

// Synthesized encounter shops: the client's `TK_ShopManager::initShopData`
// appends the mystery shop 0x1a0a (6666) and the guild-coin shop 50000 itself;
// neither appears as a <ShopItem> in xml/shop/shop. Goods rows that no table
// shop claims belong to these two pools: MoneyType 2/3 (金币/徽章) to 6666 and
// MoneyType 6 (公会货币) to 50000. `catalog.cpp` assigns `shop_id` after parsing
// shop.xml so cs_shop_buy can validate and `cs_shop_encounter` can list them.
inline constexpr uint32_t kShopMysteryId = 0x1A0A;   // 6666, TK_ShopMystery
inline constexpr uint32_t kShopUnionCoinId = 50000;  // PM_UnionShop's first tab
inline constexpr uint32_t kShopSeedId = 0x1A14;      // 6676, 家园种子商店

// One row of xml/shop/goods. `money_type` is the shop's currency id, which is
// the same enum as `xml/description/currency` (`Type`) and
// TK_RoleData::getCurrency(kmCurrency_Type) @0x1e2f7c8:
//   1 钻石 (+0x88 getGold)      2 金币 (+0x78 getCoin)
//   3 徽章 (+0x80 getReputation) 4 积分 (+0x90 getGoldUsed)
//   6 公会货币 (+0x94)           9 奥义结晶 (+0x98)
//   10 荣誉 (+0x9c)  11 竞技场奖章 (+0xa0)  12 砸蛋积分  13 飞行石 (+0x1a0)
//   14 修行积分 (+0xa4)  15 精灵印记 (+0xa8)  16 联盟金币
// Currency 5 (勇气) and 7/8 return 0 from getCurrency, i.e. no role field.
// `limit` is `BuyNum` (-1 = unlimited), `price` is per unit and `need_vip` is
// `needVipLevel` (-1/0 = no requirement).
struct ShopGoodsProto {
  uint32_t id = 0;
  uint32_t shop_id = 0;
  std::string name;
  uint16_t goods_type = 0;
  uint8_t star = 0;
  int32_t limit = -1;
  uint8_t money_type = 0;
  uint32_t price = 0;
  int16_t need_vip = -1;
  // One entry per <Reward RewardType RewardValue BuyNumOnce level/>: type 0 is
  // a spirit (value = ger type id) and type 1 an item (value = item id).
  std::vector<RewardEntry> rewards;
};

// One row of xml/shop/shop: a shop page and the goods it lists, in table order.
struct ShopProto {
  uint32_t id = 0;
  std::string name;
  std::vector<uint32_t> goods_ids;
};

// One row of `xml/shop/box` (扭蛋/宝箱商店): `cost1` and `cost10` are the
// diamond prices of a single and a ten-pull. The table has ids 24001..24004,
// all 400/4000, while the gacha panel's item tab is 24001 (精灵), 24002
// (精灵装备) and 24100 (训练师装备, which the client remaps 24003 -> 24100 in
// TK_ShopManager::cs_box_shop @0x1f62530). The latter id is absent from the
// table, so a missing row falls back to the same 400/4000 ladder.
struct ShopBoxProto {
  uint32_t id = 0;
  uint32_t cost1 = 0;
  uint32_t cost10 = 0;
};

// The subset of one `xml/item/item` row the 扭蛋 shop needs to pick a reward:
// `type` separates spirits' equipment (50..55 = 武器/手套/圣衣/眼镜/战靴/手环)
// from trainers' Z equipment (94/95 = 钥石/纯晶), and `star` filters the draw
// band. The other columns (icon, description, ...) stay on the client.
// One `<ConsumeItem>` row of `xml/item/EnchantConsume`. The table carries two
// virtual currency ids (20007 金币, 20006 徽章) plus `counsumeStoneNum` stones of
// the selected enchant type (mapping in ItemManager::cs_item_enchant /
// PM_EnchantManage::getEnchantStoneUidByEnchantType).
struct EnchantConsumeItemProto {
  uint32_t item_id = 0;
  uint32_t count = 0;
};

struct EnchantConsumeProto {
  uint8_t stone_count = 0;
  std::vector<EnchantConsumeItemProto> items;
};

// One `xml/pink_equip_starup` row reached through
// `PM_DataHelper::getUpStarConfigID(itemID, level) = tableid * 100 + level`.
// The client's PM_NodePinkEquipmentTrainUpStar::onResetWnd and
// PM_NodeEquipMentTrainButton::isCanUpStar check `cost_item == 0` as max level;
// `xml/pink_equip_starup_idmap` maps the 222 pink equipment ids to tableid 1..36.
struct PinkUpStarCostProto {
  uint32_t cost_item = 0;
  uint32_t cost_num = 0;
};

// One row of the six pink-equipment refine level tables loaded by
// PM_NodePinkEquipmentTrainEnhance::initConfig @0x19cf6d8:
// super_equip, super_speed_equip, super_stone_equip, super_stone_essence,
// super_trainer_equip and blackgold_equip. `need_exp` is the cumulative
// threshold (RankOverTim) for reaching `level`.
struct PinkRankLevelProto {
  uint8_t level = 0;
  uint32_t need_exp = 0;
};

// One row of `xml/description/legendary_item` (36 rows in v9.7.1). The
// forward rows map a rank-10 pink item (`item` 10719..10730 / 10750..10755)
// to its legendary form (`legitem` 10769..10786) and name the `xml/legendary`
// consume list (`costtype` 1/2/5). The reverse rows carry `costtype="-1"` and
// let the server answer status 5 (已经是传奇) for an already-forged item.
struct LegendaryTransformProto {
  uint32_t item_id = 0;
  uint32_t leg_item_id = 0;
  int16_t cost_type = 0;
};

// One `<consume itemId num/>` line of `xml/legendary`. Item ids 20006/20007/20008
// are the 徽章/金币/钻石 wallets, matching the client's initWnd special cases;
// every other id is summed from the bag.
struct LegendaryConsumeProto {
  uint32_t item_id = 0;
  uint32_t num = 0;
};

// One normal (rank 1..5) stage of `xml/item/rank_item_perfect` used by
// ItemManager cs_item_pft_uprank (0x29A6 -> 0x29A7). The client's
// PM_PerfectEnhanceManager maps the current itemRank 10..14 to stage
// itemRank - 9 and consumes `coin`, `rankstone` (item 20044) and
// `material_count` copies of the same id (or the precursor id from
// xml/description/legendary_item for reverse rows). Legendary stages
// (legendary=101..105) belong to cs_legend_uprank 0x29B0 instead.
struct PerfectEnhanceStepProto {
  uint8_t rank = 0;
  uint32_t coin = 0;
  uint32_t rankstone = 0;
  uint32_t material_count = 0;
};

// One legendary stage (legendary=101..105, needrank=11..15) of
// xml/item/rank_item_perfect used by cs_legend_uprank (0x29B0 -> 0x29B1).
// phyitem1..5 / magitem1..5 are five slot counts mapped to the cost-type's
// material ids (see OnItemLegendUpRank).
struct PerfectLegendStepProto {
  uint8_t legendary_rank = 0;
  uint8_t need_rank = 0;
  std::array<uint32_t, 5> phy{};
  std::array<uint32_t, 5> mag{};
};

// One row of `xml/item/skillstone` (技能宝石合成链). `NextID` is the target gem
// and `coin` on the target row is the 金币 cost per combine charged by
// ItemManager cs_diamond_combine 0x5462; three copies of `id` make one copy of
// `next_id`.
struct SkillStoneProto {
  uint32_t id = 0;
  uint32_t next_id = 0;
  uint32_t pre_id = 0;
  uint32_t coin = 0;
};

// One row of xml/ger_exclusive/equip_exp (专属装备升级经验表): star 4..7 and
// level 1..100, where acc_exp is the cumulative exp needed to enter `level` and
// max_exp is the span to `level + 1`. PM_ExcluEquipManager::getAccExp /
// getMaxExp / getMaxLevel read the same three columns.
struct ExclusiveEquipLevelProto {
  uint8_t star = 0;
  uint16_t level = 0;
  uint32_t max_exp = 0;
  uint32_t acc_exp = 0;
};

struct ItemProto {
  uint32_t id = 0;
  uint16_t type = 0;
  uint8_t star = 0;
  uint8_t sub_star = 0;
  // `SType` in xml/item/item. Trainer gems (Type 47..49), Z crystals (Type 95)
  // and Z keystones use it as the per-colour family that may only occupy one
  // equipment slot at a time.
  uint8_t sub_type = 0;
  // `RankMax` in xml/item/item (15/10/100 depending on the family). The god
  // forge 0x29B8 rank gate is the source item's RankMax.
  uint8_t rank_max = 0;
  // `Cost` in xml/item/item: the 金币 paid per unit by ItemManager sell.
  uint32_t cost = 0;
  std::string name;
  // One `<Attribute Type="N" Value="V"/>` child row (e.g. Alpha equipment
  // 40001 has 101=750 and 103=25). Order is preserved; both the server and the
  // client use the same attribute codes.
  struct AttributeProto {
    uint16_t type = 0;
    uint32_t value = 0;
  };
  std::vector<AttributeProto> attributes;
};

// One row of the three god-forge tables used by cs_item_god_forge 0x29B8:
//   kind 1 = xml/item/transformpink (God forge, 10769 -> 10801 + 32100 x1)
//   kind 2 = xml/blackgold_forge (unique forge, 10837 -> 13001 + 32159 x5)
//   kind 3 = xml/pink_trainer_pink (trainer pink, 15813 -> 16813 + 32150 x2)
struct ForgeRecipeProto {
  uint32_t old_item_id = 0;
  uint32_t new_item_id = 0;
  uint32_t material_id = 0;
  uint32_t material_count = 0;
  uint8_t kind = 0;
};

// One `<rank ranks star coin>` row of xml/item/stone_level_consume. The coin
// is cumulative through `ranks` (1..10), split into `<stone>` (kind 1) and
// `<stoneessence>` (kind 2).
struct StoneEnhanceCostProto {
  uint8_t star = 0;
  uint8_t ranks = 0;
  uint64_t coin = 0;
};

// One `<level value star exp [type] [ispink] [isgod]>` row of
// xml/item/stone_exp or stone_essence_exp. Order is preserved because the
// client's getLevelByStarAndExp overwrites the level on every matching row.
struct StoneExpProto {
  uint8_t level = 0;
  uint8_t star = 0;
  uint8_t second_kind = 0;
  uint8_t is_pink = 0;
  uint8_t is_god = 0;
  uint32_t exp = 0;
};

// `xml/decompose_book` row (特性书分解): item_id -> one reward row. The
// client's PM_LayerHomelandCompose::sendResolve sends kind 5 to
// cs_item_decompose for these items, and the reward is what this table names.
struct DecomposeBookProto {
  uint32_t item_id = 0;
  uint8_t reward_type = 1;
  uint32_t reward_item = 0;
  uint32_t reward_count = 0;
};

// `xml/item/combine` row (PM_ComposeTemplate::init @0x0131fd84): `type` 1
// names a spirit target and 2 an item target; `materials` are the first four
// comma-separated ids of the `material` attribute.
struct CombineRecipeProto {
  uint16_t id = 0;
  uint16_t type = 0;
  uint16_t target = 0;
  uint32_t coin = 0;
  std::vector<uint16_t> materials;
};

// `description/mega` row: base spirit `ger_id` mega-evolves into `mega_ger_id`
// at `rank` (always 5 in this build). The 20 rows cover the 5/6/7-star base
// spirits and their 7-star mega results.
struct CombineMegaProto {
  uint16_t ger_id = 0;
  uint16_t mega_ger_id = 0;
  uint8_t rank = 0;
};

// `xml/item/RandomCombine` cost cell: category (1 Monster, 2 Item, 3
// TrainerEquip, 4 accelerateEquip, 5 exclusiveEquip, 6 TrainerNewEquip,
// 7 NewEquip) and input star -> 金币 cost of a 5-material random combine.
struct RandomCombineCostProto {
  uint8_t category = 0;
  uint8_t star = 0;
  uint32_t cost = 0;
};

// `xml/mirror` row: a star-5/6/7 spirit can be mirror-converted to a random
// spirit of the same star whose type id lies in [min_tid, max_tid].
struct MirrorRangeProto {
  uint8_t star = 0;
  uint16_t min_tid = 0;
  uint16_t max_tid = 0;
};

// `xml/zequip_trainer_compose` row (PM_LayerTrainerZEquipLevelUp): aim_id is
// the resulting item (a Z-equipment tier), need_id1 x need_num1 is the
// material item, need_id2 (20007) x need_num2 is the 金币 cost.
struct TrainerZEquipComposeProto {
  uint32_t aim_id = 0;
  uint32_t need_id = 0;
  uint32_t need_num = 0;
  uint32_t coin_id = 0;
  uint32_t coin_num = 0;
};

// `xml/zequip_ger_upgrade` row (PM_LayerZEquipUpgrade): a Z crystal `main_id`
// advances to `aim_id` by consuming `aim_num` results and `need_idN x
// need_numN` materials (need_id1 is the same crystal, need_id2 is 20007 金币).
struct ZEquipUpgradeProto {
  uint32_t main_id = 0;
  uint32_t aim_id = 0;
  uint32_t aim_num = 0;
  uint32_t need_id1 = 0;
  uint32_t need_num1 = 0;
  uint32_t need_id2 = 0;
  uint32_t need_num2 = 0;
  uint32_t need_id3 = 0;
  uint32_t need_num3 = 0;
};

// `xml/formation/formation_slot` row: maps an item's SType (`stype`) and Star
// to the attr pool id of each attribute slot (slot1..slot7, count == star).
struct FormationEquipSlotProto {
  uint8_t stype = 0;
  uint8_t star = 0;
  std::vector<uint32_t> pools;
};

// One (attr type, min, max) entry of an `xml/formation/formation_poor` pool.
// Values are stored in the client's display units (percent attrs in basis
// points, matching the Z-crystal convention).
struct FormationEquipPoolAttrProto {
  uint8_t type = 0;
  uint32_t min_value = 0;
  uint32_t max_value = 0;
};

// `xml/formation/formation_poor` row: one attr pool referenced by
// FormationEquipSlotProto::pools.
struct FormationEquipAttrPoolProto {
  uint32_t id = 0;
  std::vector<FormationEquipPoolAttrProto> attrs;
};

// `xml/alpha_ger_equip/alphager_compose` row (PM_LayerAlphaGerCompose): two
// spirits plus their materials compose into `target` (a supergeneral spirit).
struct AlphaGerComposeProto {
  uint16_t id = 0;
  uint16_t ger1 = 0;
  uint16_t item1_id = 0;
  uint32_t item1_num = 0;
  uint16_t ger2 = 0;
  uint16_t item2_id = 0;
  uint32_t item2_num = 0;
  uint16_t target = 0;
};

// `xml/alphager_enormous/enormous_exp` row (PM_AlphaGerManager): the cumulative
// exp needed to reach `level` (1..150).
struct EnormousExpProto {
  uint32_t level = 0;
  uint64_t exp = 0;
};

// `xml/alphager_enormous/enormous_materials` row: one material item and the
// enormous exp it contributes for one super spirit type.
struct EnormousMaterialProto {
  uint32_t id = 0;
  uint32_t ger_type_id = 0;
  uint32_t material_item_id = 0;
  uint64_t exp = 0;
};

// `xml/item/diamond_quality` row: quality ordinal (`id`) and the chip template
// star (`star`) that selects this reinforce-cost tier.
struct AlphaDiamondQualityProto {
  uint32_t id = 0;
  uint8_t star = 0;
};

// `xml/alpha_ger_equip/alphaequip_soul_information` row. `type` selects the
// soul's family (1..3 暴击, 4..6 攻击, 7..8 生命, 9 命中, 10 闪避) and `quality`
// is 1..3. The table only prints the attribute in des1 ("神.暴击+6%"), so the
// client/server numeric attr row is derived deterministically: percent attrs
// 107/108/113 store basis points 600/900/1200 and non-decimal 115/116 store
// 6/9/12. Material 42001..42012 picks a quality (groups of four, star 5..7)
// and family (自然/强攻/守护/灵魂) uniformly through the roll seed.
struct AlphaSoulProto {
  uint16_t id = 0;
  uint8_t type = 0;
  uint8_t quality = 0;
  uint16_t attr_type = 0;
  uint32_t attr_value = 0;
};
inline constexpr uint32_t kAlphaSoulMaterialMin = 42001;
inline constexpr uint32_t kAlphaSoulMaterialMax = 42012;
inline constexpr uint32_t kAlphaSoulMaterialPerQuality = 4;

// The six task lists `sc_task_get_info` (0x4E88) carries, in wire order. The
// values are `xml/task`'s own `type` column, which is the same enum
// PM_TaskSystemInterface::getTaskCountByType @0x1bfa954 and
// getTaskServerData @0x1bfc0e0 switch on (1 main / 2 daily / 3 achievement /
// 4 union / 6 wor / 7 positive; 5 is skipped, i.e. the positive list is 7).
// The wire order is *not* 1..7: sc_task_get_info @0x1bfb170 appends to the six
// CCArrays at PM_TaskSystemInterface+0xa0/+0xd8/+0x68/+0x110/+0x180/+0x1b8,
// and the getters name those main / daily / achievement / union / wor /
// positive, so `wor` comes before `positive`.
inline constexpr uint8_t kTaskTypes[] = {1, 2, 3, 4, 6, 7};
inline constexpr uint16_t kTaskTypeKind(uint8_t type) {
  switch (type) {
    case 1: return 0;
    case 2: return 1;
    case 3: return 2;
    case 4: return 3;
    case 6: return 4;
    case 7: return 5;
    default: return 0xFFFF;
  }
}

// One `<condition type target value showType/>` of a xml/task row. `type` is the
// client's condition enum (PM_TaskData::init @0x1bf8954): 300 = 等级, 104 =
// 通关副本 (target = dungeon id), 800-803 = 家园/收集 counting, 2xxx = player
// stats (2001 战力, 2002 竞技场排名, 2011/2012 金币/钻石消费, 2201-2208 组队/转生,
// 2222/2224 活跃度/VIP, 3003/3004 ...). Only `300` is evaluated by M16 slice 1;
// see M16_TASK.md §4.
struct TaskConditionProto {
  uint16_t type = 0;
  uint32_t target = 0;
  uint32_t value = 0;    // the amount the condition wants
  uint8_t show_type = 0;  // `showType`, a display hint only
};

// One row of `xml/task`: 308 rows in this build. `type` picks one of the six
// sc_task_get_info lists, `display` picks the tab inside the 任务 panel
// (PM_LayerTaskMain's five onMenuXClick handlers filter the achievement array by
// it), and `distype` is the client's "how to jump there" hint.
//
// The rewards are `<reward typeid rewardType value/>`, i.e. the opposite column
// order from `xml/sign`'s `<reward rewardtype rewardvalue rewardnum/>`. Every
// `typeid` is an `xml/item` id (20007 金币 / 20008 钻石 / 20006 徽章 / 20041
// 竞技场奖章 / 2xxxx currency rows / 1xx gift boxes), so the row is normalised
// to RewardEntry{type = 1, value = typeid, count = value} and flows through the
// same GrantRewards path as every other table.
struct TaskProto {
  uint32_t id = 0;
  uint8_t type = 0;     // kTaskTypes
  uint8_t display = 0;  // tab inside PM_LayerTaskMain (0 = not listed there)
  uint8_t quality = 0;
  uint8_t distype = 0;
  uint16_t sort = 0;
  std::string name;
  std::string description;
  std::vector<TaskConditionProto> conditions;
  std::vector<RewardEntry> rewards;
};

// One row of `xml/maintasks` (331 rows, ids 1001..1331) - the 成长主线任务 card
// PM_LayerGrowMainTask draws. PM_SevenGrowManager::initGrowMainTaskConfig
// @0x1ccd9ec parses it into PM_GrowMainTask: `funtype`/`funtype1` are the Go
// button's changePageID/smallChangePageID (so they are jump targets, not
// conditions), `value` is the target the card prints as finish/value and
// `desc` is the only place a threshold ("训练师等级达到2级") is spelled out.
// Children are `<reward type typeid num/>`, normalised like xml/task to
// RewardEntry{type = 1, value = typeid, count = num}.
struct MainTaskProto {
  uint32_t id = 0;
  std::string desc;
  uint32_t funtype = 0;
  uint32_t funtype1 = 0;
  uint64_t value = 0;
  std::string bg_img;
  std::vector<RewardEntry> rewards;
};

// One row of `xml/description/pokedex` (346 rows): one 形态 of one spirit.
// PM_LayerPokedex builds one PokeDexData per row (`index`/`gerID`/`area`/
// `shapecount`/`gerlight` map 1:1 onto setindex/setGerTypeID/setArea/
// setShapecount/setLightid, see PokeDexData's getters at 0x1762ed0-0x1762ef4),
// so `area` is the tab the cell lives on and `shapecount` is the form index
// inside that spirit's row. A spirit has one row per form: 3 forms for 2-6 star
// spirits, 4 for the 7-star ones (xml/ger_handbook carries the same set as
// `rank` 0/10/20/30 and 0/4/7/10/13, i.e. the 转生 steps).
struct PokedexFormProto {
  uint32_t id = 0;         // `id`, PokeDexData.index
  uint16_t ger_id = 0;     // `gerID`, a general type id
  uint8_t area = 0;        // `area`, 1..5 (PokeDexData.area)
  uint8_t shapecount = 0;  // `shapecount`, 1..4 (bit index = shapecount - 1)
  uint16_t light_id = 0;   // `gerlight`, the 闪光 type id
};

// One row of `xml/pokedex_reward` (12 rows, 1001-1006 / 2001-2006): one 图鉴宝箱
// (M17, `PM_PokedexManager::initReward @0x1c8ed80`). The client keys them by
// `rewardid` and renders the list with `getChapterRewardByID @0x1c8eb2c` when a
// box is tapped, so the server hands the same rows back in the claim reply
// (0x2D5C). `rewardtype="1"` = item, `rewardvalue` = item id, `rewardnum` =
// count, exactly like `xml/sign`'s rewards.
//
// Which box is which is not written down in any table; see M17_POKEDEX.md §2.6
// for the mapping this server uses (1001 = all 5 areas, 1002-1006 = area 1-5,
// 2001-2006 the same six for the 闪光 tabs) and the evidence behind it: 1001's
// item list is exactly the union of 1002-1006's, and PM_LayerPokedex draws one
// box per tab.
struct PokedexRewardProto {
  uint32_t id = 0;  // `rewardid`
  std::vector<RewardEntry> entries;
};

// One row of `xml/ger_handbook_task` (83 rows): a 宝典 collect task. This is
// **not** a 图鉴 table: the only reader in the client is
// `PM_GerHandBookManager::initTaskConfig @0x13cdf94` (the 宝典 window), and the
// 图鉴 panel's collect units only ever drive its six boxes (M17_POKEDEX.md §2.5).
// `type` is the table's `task_type` (0 = all forms, 1..6 = 2..7 star forms,
// 7 = 7-star Mega, 8 = 7-star pink, 9 = 闪光, 10..12 = 1..3 转); `sum_max` is the
// amount that completes the row. The table carries **no reward column**, so the
// payout is this server's model (see M20_GERBOOK.md).
struct HandbookTaskProto {
  uint32_t id = 0;     // `task_id`
  uint8_t type = 0;    // `task_type`
  uint32_t sum_max = 0;  // `sum_max`
  std::string description;  // `task_des`
};

// One row of `xml/ger_handbook` (797 rows): the 宝典 图册, i.e. one 形态 of one
// spirit. `PM_GerHandBookManager::initConfig @0x13cdf94` turns every row into a
// `PM_GerHandBookGerData{id, ger_id, normal_id, rank, label_id, spine_file,
// ger_name_type}` and files it under `label_id`, which is what the window's eight
// tabs iterate - so the server never sends this table, it only answers *which*
// rows the role owns (see M20_GERBOOK.md).
struct HandbookRowProto {
  uint32_t id = 0;       // `id`, the 图册 id (1..797)
  uint16_t ger_id = 0;   // `ger_id`, a general type id (22010 = 闪光.草伊布)
  uint8_t rank = 0;      // `rank`, the 形态 step (0/10/20/30, also 4/7/13)
  uint8_t normal_id = 0;  // `normal_id`, 1 = ordinary form, 0 = 闪光 form
  uint8_t label_id = 0;  // `label_id` 1..8, the tab the row is listed on
};

// `xml/homeland`: the 家园 planting side. A machine row is one of six plots
// (`Number` 1..6) gated by the role's level; a seed row is one of the five seed
// items the plot can hold; a product row is what one harvest of the role's level
// pays (the client only displays it, the server pays it).
struct HomeMachineProto {
  uint8_t number = 0;
  uint16_t need_level = 0;
  uint16_t need_diamond = 0;
};

struct HomeSeedProto {
  uint32_t item_id = 0;   // `typeid`, a bag item (30005/30010/30013/30014/30015)
  uint8_t type = 0;       // `type` 1..5, the seed family the client draws
};

struct HomeProductProto {
  uint16_t level = 0;     // player level
  uint32_t coin = 0;      // `basecoin`
  uint32_t reputation = 0;  // `basereputation`
};

// `xml/home/home_state`: the <updateneed> rows of one home state. The client's
// PM_LayerHomeLandBook compares item rows against TK_RoleData::getHomelandPoint
// and build rows against the current building level, so both lists are kept.
struct HomeStateItemNeed {
  uint32_t item_id = 0;
  uint32_t count = 0;
};
struct HomeStateBuildNeed {
  uint32_t build_type = 0;
  uint32_t level = 0;
};
struct HomeStateProto {
  uint8_t state = 0;
  std::vector<HomeStateItemNeed> items;
  std::vector<HomeStateBuildNeed> builds;
};

// `xml/home/homecirrus`: one PM_MotengConfig row (eight in the table). Pos 1..8
// is the cirrus index; rewards are the flattened <chancereward>/<mustreward>
// rows (type 1 item, type 2 spirit), matching PM_MotengConfig's p_moteng_reward.
struct HomeCirrusProto {
  uint32_t pos = 0;
  uint32_t role_lv = 0;
  uint32_t cirrus_lv = 0;
  uint32_t min_lv = 0;
  std::array<uint16_t, 6> ger_types{};
  std::vector<RewardEntry> rewards;
};

// One 家园合成 row (cs_homestead_compose_list 0x4f0b). `xml/ger_compose` gives
// the 精灵 fragment recipes (`itemid`, `costnum`, `gerID`); the 28 mega-stone
// recipes are the client's isMegaFragment/isMegaStone pairs (72xx -> 70xx,
// 7801..7820 -> 7501..7520), whose targets are bag items. The client's compose
// panel looks both `costTypeID` and `targetID` up in xml/item/item, so the
// catalog only keeps rows that table can draw (see Catalog::LoadFrom).
struct GerComposeProto {
  uint16_t cost_type_id = 0;
  uint16_t need_num = 0;
  uint16_t get_num = 1;
  uint16_t target_id = 0;
  bool target_is_ger = false;
};

// `xml/item/dragonmine`: the 龙穴 island templates. PM_DragonManager::
// initDragonIslandTempLete @0x136af00 keys them by `enchant` (the island's 系别),
// and PM_DragonLayerDragonMain indexes its own per-nature slots with
// `nature_type - 1` (layer+0x348) and its map placeholders by `nature_type +
// 61000` (CCB tags 61001..61020), so only natures 1..20 are addressable on the
// wire. The four `enchant` 1001..1004 rows are the NPC trainers (小智/小霞/武藏/
// 小次郎); a u8 natureType cannot name them, so the server never sends them.
struct DragonIslandProto {
  uint16_t enchant = 0;  // `enchant`, the nature the client's map slot is keyed by
  std::string name;      // `mine_name`, e.g. 疯狂的轰天龟甲兽
};

// `xml/item/dragonBox`: the reward boxes sc_carlos_relic_info lists in
// PM_DragonReward rows (initDragonBoxTemplete @0x136b460). `time` is the box's
// own 300/600s window and `quality` its star count; the price is not in the table.
struct DragonBoxProto {
  uint8_t id = 0;       // `Id` 1..4
  uint8_t quality = 0;  // `quality` 5..2, the star colour setData paints with
  uint32_t time = 0;    // `Time`
  std::string name;     // `Name`, e.g. 龙灵宝箱
};

// `xml/mineresource`: the 飞机 map's mine templates (263 rows), keyed by
// `resurceid`. PM_KarosManager::initMineTemplete @0x1409xxx reads the same file
// into a map keyed by the `signed char` the map node carries, which is why `id`
// has to stay below 128: the server hands that byte out as an attack's targetID
// and as the `mine` field of cs_carlos_info.
struct KarosMineProto {
  uint8_t id = 0;       // `resurceid` 1..127
  uint8_t size = 0;     // `resourcesize` 1..3, the mine's tier
  std::string name;     // `resourcename`, e.g. 海洋之眼#1
  float x = 0.0f;       // `resx`
  float y = 0.0f;       // `resy`
};

// `xml/airplane_skill/airplane_skill`: PM_KarosManager::initPlaneSkillXml loads
// the 60 skill rows (15 families x levels 1..4) into a map keyed by the row's
// `id` (1001..4015). `skill_cd` is the cooldown sc_carlos_use_plane_skill
// counts down; passive skills have passive=1 and skill_cd=0.
struct AirplaneSkillProto {
  uint16_t id = 0;       // `id`, e.g. 1001 隐形
  uint8_t level = 0;     // `level` 1..4
  bool passive = false;  // `passive` 1 = 被动技能
  uint16_t skill_cx = 0; // `skillcx`
  uint16_t skill_cd = 0; // `skillcd`, seconds
  std::string name;      // `name`, e.g. 隐形
};

// One `<updateneed><item .../></updateneed>` entry of a megaaircraft row.
// `limit` is 0 permanent unlock, 1 temporary (the rental keys' descriptions
// say 7 days); the three season/consumable keys carry 2 with no expiry text.
// Cost item 20007 is 金币 and 20008 is 钻石; every other typeid is a bag item.
struct MegaAircraftCostProto {
  uint32_t item_id = 0;  // `typeid`
  uint32_t num = 0;      // `num`
  uint8_t limit = 0;     // `limit`
};

// `xml/item/megaaircraft`: the 55 aircraft templates PM_KarosManager reads into
// getAirCraftTempleteByID (keyed by `Id`) and walks through `nextid` for the
// 0x39d3 upgrade. `speed` is what the war row's speed column carries / 10.
struct MegaAircraftProto {
  uint16_t id = 0;       // `Id` 1..55
  uint16_t next_id = 0;  // `nextid`, 0 = no further upgrade
  uint16_t speed = 0;    // `speed`
  std::string name;      // `Name`, e.g. 滑翔机
  std::vector<MegaAircraftCostProto> need;  // updateneed items
};

// `xml/airport_nature`: the twelve attack/HP/... attribute slots per aircraft
// template (ids 1..55). The values are all zero in the shipped table; the server
// still parses the row shape so a future tuning change stays data-driven.
struct AirportNatureProto {
  uint16_t id = 0;
  std::vector<std::pair<uint16_t, int32_t>> attrs;  // (attrtype, attrvalue)
};

// `xml/plane_equip_sign`: the special display icon for an aircraft template.
struct PlaneEquipSignProto {
  uint16_t plane_id = 0;
  std::string icon;
};

// `xml/plane_equip_combine`: the gold cost of composing one Type-105 plane
// equipment item into the next level (item_id -> item_id + 100).
struct PlaneEquipCombineProto {
  uint32_t item_id = 0;
  uint32_t coin_use = 0;
};

// One line of `xml/ger_handbook_flash` (52 rows = 8 系别 x their levels), the
// 闪光能力 ladder behind cs_gerBook_ability 0x5AB2. `department_id` is
// `general.enchantType`, i.e. the 系别 a spirit belongs to, and `threshold` is the
// table's 等级数量下限: how many spirits of that 系别 the role must have collected
// before the level opens. The server never sends this table either - it only
// answers the per-department level and value (see M20_GERBOOK.md §2.8).
struct HandbookFlashRowProto {
  uint8_t department_id = 0;
  uint8_t level = 0;
  uint16_t threshold = 0;
  std::string department_name;
};

// 训练师职业/修为 (PM_TrainerProfManager, 0x40D9/0x40DC) and 战斗训练师技能
// (PM_TrainerSkillManager, 0x410B/0x410E/0x4110). These three XML files are
// loaded by the client's managers, not sent on the wire:
//   xml/item/trainer_career: career type (1 战斗 / 2 饲育; 3 协调 is only in the
//     header comment), per-level `trainer` rows and their task conditions
//     (1 level, 2 fight power, 3 chapter frontier, 4 active talent,
//      5 owned X-star spirits, 6 consume item).
//   xml/item/battle_trainer: battle skill type/unlock level and the 20035
//     神奇果实 cost for each target level.
//   xml/item/battle_trainer_attr: per-career-level cap and attribute values
//     (value1..4/addvalue1) for the same skill type. M49a consumes type 1/2
//     stat values in MakePlayerActor; M49b consumes type 3..6 special chance /
//     damage reduction / round-slow / control-cleanse values.
struct TrainerCareerTaskProto {
  uint8_t type = 0;
  uint32_t num1 = 0;
  uint32_t num2 = 0;
};

struct TrainerCareerLevelProto {
  uint8_t lv = 0;
  std::vector<TrainerCareerTaskProto> tasks;
};

struct TrainerCareerProto {
  uint8_t type = 0;
  uint8_t lvmax = 0;
  std::vector<TrainerCareerLevelProto> levels;
};

struct TrainerSkillCostProto {
  uint16_t lv = 0;
  uint32_t upcost = 0;
};

struct TrainerSkillAttrProto {
  uint8_t trainer_lv = 0;
  uint16_t lvmax = 0;
  double value1 = 0.0;
  double value2 = 0.0;
  double value3 = 0.0;
  double value4 = 0.0;
  double add_value1 = 0.0;
};

struct TrainerSkillProto {
  uint8_t type = 0;
  uint8_t unlock_lv = 0;
  std::vector<TrainerSkillCostProto> costs;
  std::vector<TrainerSkillAttrProto> attrs;
};

// `xml/description/trspecail`: 28 `<trskill>` rows. trid 1..4 are the four
// specialization icon rows (`normal`/`selected` only); trid 101..106, 201..206,
// 301..306 and 401..406 are the 24 specialization skills. Their descriptions
// still contain literal `%%d%%`/`%%d` placeholders in v9.7.1 - no numeric table
// or client formatting source supplies those values, so the rows are preserved
// verbatim for audit rather than converted into guessed battle numbers.
struct TrainerSpecialSkillProto {
  uint16_t id = 0;  // `trid`
  std::string normal;
  std::string selected;
  std::string name;
  std::string description;
  std::string condition;
  std::string effect;
};

// `xml/description/trspecail_character`: 4 `<trskill trid=1..4>` groups with
// three `<trcharacter id=101..103>` cards each. `PM_GuideFightManager::
// initTrDesXml @0x013ea7c8` reads them into PM_TrspecialTotalData keyed by trid.
struct TrainerSpecialCharacterProto {
  uint8_t trainer_id = 0;  // parent `<trskill trid>` 1..4
  uint8_t id = 0;          // `<trcharacter id>` 101..103
  std::string pic;
  std::string description;
};

// Level curve used by the MVP: exp_to_next(L) = 16 * L^1.85. The original
// table (`general_exp`) goes to level 600 with a 15-trillion total and is
// unusable for a self-hosted server (see UPGRADE_COST.md), so spirit exp uses
// the kMaxLevel=50 design cap while the role (trainer) cap follows 转生 below.
inline constexpr uint32_t kMaxLevel = 50;

// Role (trainer) level cap. The client's own tables pin both bands:
//   - xml/role_level_exp has 600 rows and TK_RoleDetail / refreshBasicInfo stop
//     drawing exp at level 601 (0x259);
//   - PM_LayerMainTrainerRank::onResetWnd @0x17d8ae4 prints level%300 (0 shows
//     as 300) and compares the raw level against the server's needLevel;
//   - PM_LayerFormationTrainerEquip::onResetWnd @0x164d338 hides the 转生 node
//     at level >= 301 (0x12d), i.e. 300 is the end of the first band.
// So a fresh role caps at 300 and 转生 adds 300 more (rank 1 -> 600); the
// client's exp table has no rows past 600, so that is the hard ceiling.
inline constexpr uint32_t kRoleBaseMaxLevel = 300;
inline constexpr uint32_t kRoleRankLevelBonus = 300;
inline constexpr uint32_t kRoleLevelTableMax = 600;

inline uint32_t RoleLevelCapForRank(uint32_t role_rank) {
  const uint64_t cap = static_cast<uint64_t>(kRoleBaseMaxLevel) +
                       static_cast<uint64_t>(kRoleRankLevelBonus) * role_rank;
  return static_cast<uint32_t>(cap < kRoleLevelTableMax ? cap : kRoleLevelTableMax);
}

uint32_t ExpToNext(uint32_t level);
uint32_t TotalExpToLevel(uint32_t level);

class Catalog {
 public:
  // `decoded_dir` is the directory produced by the .xb extraction, e.g.
  // ~/pi-cwd/20261023/pkq/reverse/work/decoded_xb, so files live at <dir>/xml/general.
  bool LoadFrom(const std::string& decoded_dir);

  [[nodiscard]] const GerProto* FindGer(uint32_t type_id) const;
  [[nodiscard]] const GerSecondRankCostProto* FindGerSecondRankCost(
      uint16_t spconst, uint8_t quality) const;
  [[nodiscard]] const GerRankGodCostProto* FindGerRankGodCost(
      uint16_t rank_id) const;
  [[nodiscard]] const GerRankCostProto* FindGerRankCost(
      uint8_t star, uint8_t quality) const;
  [[nodiscard]] const GerSuperRankCostProto* FindSuperGerRankCost(
      uint16_t ger_type_id, uint8_t quality) const;
  [[nodiscard]] const GerCrystalProto* FindGerCrystal(uint8_t type,
                                                       uint8_t rank) const;
  // `xml/soulequip_book`: the allowed Type-119 affix books for one soul
  // equipment type (115 火炮 / 116 腰带 / 117 戒指 / 118 项链).
  [[nodiscard]] bool IsSoulEquipItemType(uint8_t type) const {
    const auto it = soul_equip_books_by_type_.find(type);
    return it != soul_equip_books_by_type_.end() && !it->second.empty();
  }
  [[nodiscard]] const std::vector<uint32_t>& SoulEquipBookIds(uint8_t type) const {
    static const std::vector<uint32_t> kEmpty;
    const auto it = soul_equip_books_by_type_.find(type);
    return it == soul_equip_books_by_type_.end() ? kEmpty : it->second;
  }
  [[nodiscard]] size_t soul_equip_book_count() const {
    return soul_equip_books_.size();
  }
  // `xml/item/egg_cultivate`: the two parent star values select the product
  // duration (minutes) and egg pool; egg item id selects the incubation time.
  [[nodiscard]] const BroodProductProto* FindBroodProduct(
      uint8_t star_a, uint8_t star_b) const {
    for (const BroodProductProto& row : brood_products_) {
      if ((row.star1 == star_a && row.star2 == star_b) ||
          (row.star1 == star_b && row.star2 == star_a)) {
        return &row;
      }
    }
    return nullptr;
  }
  [[nodiscard]] const BroodEggProto* FindBroodEgg(uint32_t item_id) const {
    if (item_id == 0 || item_id > 0xFFFF) return nullptr;
    const auto it = brood_eggs_.find(static_cast<uint16_t>(item_id));
    return it == brood_eggs_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] const std::vector<BroodProductProto>& brood_products() const {
    return brood_products_;
  }
  // 协调训练师 (PM_BalanceTrainerManager, function type 836): the 57 target
  // spirits of xml/profession_coordination/position_to_ger, the six
  // position_level tables (levels 0..100), the material exp table ger_exp
  // keyed by gerimportance and quality, and the six breakthrough stones from
  // item_exp (33109..33114 in position order).
  [[nodiscard]] const BalanceTrainerGerProto* FindBalanceTrainerGer(
      uint32_t ger_id) const {
    const auto it = balance_trainer_ger_index_.find(ger_id);
    if (it == balance_trainer_ger_index_.end()) return nullptr;
    if (it->second >= balance_trainer_gers_.size()) return nullptr;
    return &balance_trainer_gers_[it->second];
  }
  [[nodiscard]] const BalanceTrainerLevelProto* FindBalanceTrainerLevel(
      uint8_t position_id, uint32_t level) const {
    if (position_id < 1 || position_id > 6) return nullptr;
    const auto& rows = balance_trainer_levels_[position_id - 1];
    if (level >= rows.size()) return nullptr;
    return &rows[level];
  }
  [[nodiscard]] uint32_t BalanceMaterialExp(uint16_t importance,
                                            uint8_t quality) const {
    const auto it = balance_material_exp_.find(importance);
    if (it == balance_material_exp_.end()) return 0;
    if (quality >= it->second.size()) return 0;
    return it->second[quality];
  }
  [[nodiscard]] uint32_t BalanceBreakthroughItem(uint8_t position_id) const {
    if (position_id < 1 ||
        static_cast<size_t>(position_id) > balance_breakthrough_items_.size()) {
      return 0;
    }
    return balance_breakthrough_items_[position_id - 1];
  }
  [[nodiscard]] const std::vector<BalanceTrainerGerProto>&
  balance_trainer_gers() const {
    return balance_trainer_gers_;
  }
  // 精灵养成 (PM_RaiseManager, xml/pet/*).
  [[nodiscard]] const PetRaiseGerProto* FindPetRaiseGer(
      uint16_t ger_id) const {
    const auto it = pet_raise_ger_index_.find(ger_id);
    if (it == pet_raise_ger_index_.end()) return nullptr;
    return &pet_raise_gers_[it->second];
  }
  [[nodiscard]] const PetRaiseUprankProto* FindPetRaiseUprank(
      uint16_t ger_id) const {
    const auto it = pet_raise_uprank_index_.find(ger_id);
    if (it == pet_raise_uprank_index_.end()) return nullptr;
    return &pet_raise_upranks_[it->second];
  }
  [[nodiscard]] const PetRaiseEffectProto* FindPetRaiseEffect(
      uint16_t ger_id) const {
    const auto it = pet_raise_effect_index_.find(ger_id);
    if (it == pet_raise_effect_index_.end()) return nullptr;
    return &pet_raise_effects_[it->second];
  }
  [[nodiscard]] const PetRaiseEatProto* FindPetRaiseEat(
      uint32_t item_id) const {
    const auto it = pet_raise_eat_index_.find(item_id);
    if (it == pet_raise_eat_index_.end()) return nullptr;
    return &pet_raise_eats_[it->second];
  }
  [[nodiscard]] const PetRaiseGroundProto* FindPetRaiseGround(
      uint8_t ground_id) const {
    const auto it = pet_raise_ground_index_.find(ground_id);
    if (it == pet_raise_ground_index_.end()) return nullptr;
    return &pet_raise_grounds_[it->second];
  }
  [[nodiscard]] const std::vector<PetRaiseGerProto>& pet_raise_gers() const {
    return pet_raise_gers_;
  }
  [[nodiscard]] const std::vector<uint16_t>& pet_raise_base_gers() const {
    return pet_raise_base_gers_;
  }
  [[nodiscard]] const std::vector<PetRaiseMapProto>& pet_raise_maps() const {
    return pet_raise_maps_;
  }
  [[nodiscard]] const std::vector<PetRaiseRewardProto>&
  pet_raise_rewards() const {
    return pet_raise_rewards_;
  }
  [[nodiscard]] const std::vector<PetRaiseRewardProto>&
  pet_raise_rank_rewards() const {
    return pet_raise_rank_rewards_;
  }
  [[nodiscard]] uint16_t PetRaiseMaxLevel() const {
    return pet_raise_max_level_;
  }
  [[nodiscard]] uint32_t PetRaiseLevelExp(uint16_t level) const {
    if (level >= pet_raise_level_exp_.size()) return 0;
    return pet_raise_level_exp_[level];
  }
  [[nodiscard]] uint16_t PetRaiseLevelForGrowth(uint32_t growth) const {
    uint16_t level = 1;
    for (uint16_t l = 2; l <= pet_raise_max_level_; ++l) {
      if (l < pet_raise_level_exp_.size() && growth >= pet_raise_level_exp_[l]) {
        level = l;
      } else {
        break;
      }
    }
    return level;
  }
  // Largest raise-reward threshold not above `score`; nullptr when below the
  // first tier (1,860 养成度). Rows are parsed in table order (increasing).
  // 精灵特训 (M54 A3, xml/sPractice/sPractice + instructor).
  [[nodiscard]] const std::vector<SpecialTrainingRoomProto>&
  special_training_rooms() const {
    return special_training_rooms_;
  }
  [[nodiscard]] const SpecialTrainingRoomProto* FindSpecialTrainingRoom(
      uint8_t id) const {
    for (const SpecialTrainingRoomProto& room : special_training_rooms_) {
      if (room.id == id) return &room;
    }
    return nullptr;
  }
  [[nodiscard]] bool IsSpecialTrainingInstructor(uint32_t id) const {
    return special_training_instructors_.count(id) != 0;
  }
  // 双打联赛 (xml/doublebattle): rank templates keyed by rank type 1..7 and the
  // score -> (type, level) lookup the client performs against `level` rows.
  [[nodiscard]] const std::vector<DoubleBattleRankProto>&
  double_battle_ranks() const {
    return double_battle_ranks_;
  }
  [[nodiscard]] const DoubleBattleRankProto* FindDoubleBattleRank(
      uint8_t type) const {
    for (const DoubleBattleRankProto& rank : double_battle_ranks_) {
      if (rank.type == type) return &rank;
    }
    return nullptr;
  }
  void ResolveDoubleBattleRank(uint64_t score, uint8_t* type,
                               uint16_t* level) const;
  [[nodiscard]] const PetRaiseRewardProto* PetRaiseRewardForScore(
      uint32_t score) const {
    const PetRaiseRewardProto* best = nullptr;
    for (const PetRaiseRewardProto& row : pet_raise_rewards_) {
      if (row.rank_min <= score) best = &row;
      else break;
    }
    return best;
  }
  // PM_CrystalManager::getCurrentRankPerLevelUpExp: the gold/level-exp step at
  // `level` for a crystal type/rank, floored to 1000 like the client.
  [[nodiscard]] uint64_t GerCrystalLevelUpExp(uint8_t type, uint8_t rank,
                                               uint16_t level) const;
  // `xml/ger_evolution/evolution_more`: whether the type belongs to a branch
  // rank-up tree (getRankUpTreeBase -> IsBranchRankUpGer), and the client's
  // IsRankUpTreeGer(family_type, quality, food_type) relation.
  [[nodiscard]] bool IsSuperGerRankBranchType(uint16_t ger_type_id) const;
  [[nodiscard]] bool IsSuperGerRankTreeFood(uint16_t family_type,
                                             uint8_t quality,
                                             uint16_t food_type) const;
  // 闪光分支升阶 (cs_pinkger_branch_up_rank 0x35fd): PM_NodeGerRankUpInfo::
  // refresh lists every evolution_more row whose gerTypeID1 matches the
  // target type and whose rank equals its current quality; the selected
  // gerTypeID2 is the branch target (including a self row).
  [[nodiscard]] bool IsSuperGerRankBranchUpTarget(
      uint16_t source_type, uint8_t quality, uint16_t branch_type) const;
  // 小百变怪换体 (cs_ger2_exchange 0x47e7): the client's getSRGerListByRank
  // builds its choices from supergeneral rows with super_star == 1 (excluding
  // 37350). A branch target (evolution_more gerTypeID2) only appears once the
  // current quality is strictly greater than the row's threshold.
  [[nodiscard]] bool IsSuperGerExchangeTarget(uint16_t ger_type_id,
                                              uint8_t quality) const;
  [[nodiscard]] const SkillProto* FindSkill(uint16_t id) const;
  [[nodiscard]] const std::unordered_map<uint16_t, SkillProto>& skills() const {
    return skills_;
  }
  [[nodiscard]] const AwakeSkillProto* FindAwakeSkill(uint16_t id) const;
  [[nodiscard]] const std::vector<AwakeSkillProto>& awake_skills() const {
    return awake_skills_;
  }
  // Awake class for a spirit: 0 regular, 1 mega (megaGer whitelist), 2 super
  // (supergeneral super_star != 0). 255 when the type id is unknown.
  [[nodiscard]] uint8_t AwakeClassOf(uint16_t type_id) const;
  [[nodiscard]] uint8_t AwakeMaxSkills(uint16_t type_id) const;
  [[nodiscard]] uint8_t AwakeUnlockRank(uint16_t type_id, uint8_t slot) const;
  [[nodiscard]] const AwakeLevelConsumeProto* FindAwakeConsume(uint8_t class_id,
                                                               uint8_t level) const;
  // Fills `out` with the reset cost of activating `slot` on `type_id`.
  [[nodiscard]] bool FindResetAwakeConsume(uint8_t slot, uint16_t type_id,
                                           std::vector<AwakeConsumeItemProto>* out) const;
  [[nodiscard]] const TalentProto* FindTalent(uint32_t id) const;
  [[nodiscard]] const std::vector<TalentProto>& talents() const { return talents_; }
  [[nodiscard]] const TalentPointProto* FindTalentPoint(uint32_t id) const;
  [[nodiscard]] const std::vector<TalentPointProto>& talent_points() const {
    return talent_points_;
  }
  [[nodiscard]] const TrainerCareerProto* FindTrainerCareer(uint8_t type) const;
  [[nodiscard]] const std::vector<TrainerCareerProto>& trainer_careers() const {
    return trainer_careers_;
  }
  [[nodiscard]] const TrainerCareerLevelProto* FindTrainerCareerLevel(
      uint8_t type, uint8_t lv) const;
  [[nodiscard]] const TrainerSkillProto* FindTrainerSkill(uint8_t type) const;
  [[nodiscard]] const std::vector<TrainerSkillProto>& trainer_skills() const {
    return trainer_skills_;
  }
  [[nodiscard]] const TrainerSkillCostProto* FindTrainerSkillCost(
      uint8_t type, uint16_t lv) const;
  [[nodiscard]] const TrainerSkillAttrProto* FindTrainerSkillAttr(
      uint8_t type, uint8_t trainer_lv) const;
  // `lvmax` of the attr row whose `trainerlv` equals the battle career level;
  // 0 when the skill is not available at that career level.
  [[nodiscard]] uint16_t TrainerSkillMaxLevel(uint8_t type,
                                              uint8_t career_lv) const;
  [[nodiscard]] const TrainerSpecialSkillProto* FindTrainerSpecialSkill(
      uint16_t id) const;
  [[nodiscard]] const std::vector<TrainerSpecialSkillProto>&
  trainer_special_skills() const {
    return trainer_special_skills_;
  }
  [[nodiscard]] const TrainerSpecialCharacterProto* FindTrainerSpecialCharacter(
      uint8_t trainer_id, uint8_t id) const;
  [[nodiscard]] const std::vector<TrainerSpecialCharacterProto>&
  trainer_special_characters() const {
    return trainer_special_characters_;
  }
  [[nodiscard]] const ZSkillProto* FindZSkillRow(uint16_t row_id) const;
  // First row for (skill_id, level); all 96 raw rows stay in `z_skills()`.
  [[nodiscard]] const ZSkillProto* FindZSkill(uint16_t skill_id,
                                               uint8_t level) const;
  [[nodiscard]] const std::vector<ZSkillProto>& z_skills() const {
    return z_skills_;
  }
  [[nodiscard]] const ZEquipProto* FindZEquip(uint32_t item_id) const;
  [[nodiscard]] const ZEquipProto* FindZEquipBySkillLevel(
      uint16_t skill_id, uint8_t power_level) const;
  [[nodiscard]] const std::vector<ZEquipProto>& z_equips() const {
    return z_equips_;
  }
  [[nodiscard]] const MedalHandbookProto* FindMedalHandbook(uint32_t id) const;
  // `type` is the handbook type (1 normal, 2 alpha, 3 shadow), matching the
  // client's getMedalByItemId(type = kind + 1, item_id).
  [[nodiscard]] const MedalHandbookProto* FindMedalHandbookByItem(
      uint32_t item_id, uint8_t type) const;
  [[nodiscard]] const std::vector<MedalHandbookProto>& medal_handbooks() const {
    return medal_handbooks_;
  }
  [[nodiscard]] const MedalSkillProto* FindMedalSkill(uint16_t skill_id) const;
  [[nodiscard]] const MedalSkillProto* FindMedalSkillRow(uint16_t row_id) const;
  [[nodiscard]] const std::vector<MedalSkillProto>& medal_skills() const {
    return medal_skills_;
  }
  [[nodiscard]] const MedalCombinationProto* FindMedalCombination(uint16_t id) const;
  [[nodiscard]] const std::vector<MedalCombinationProto>& medal_combinations() const {
    return medal_combinations_;
  }
  // Spirit that uses `image` (a `gerImage`/`gercard` value such as
  // "car_ger/car_ger_17183.pvr.ccz") as one of its card images. 0 when no row
  // carries it.
  [[nodiscard]] uint32_t FindGerByCardImage(std::string_view image) const;
  [[nodiscard]] const StageProto* FindStage(uint32_t id) const;
  [[nodiscard]] const DungeonProto* FindDungeon(uint32_t id) const;
  [[nodiscard]] const SpecialDungeonProto* FindSpecialDungeon(uint32_t id) const;
  [[nodiscard]] const ChapterRewardProto* FindChapterReward(uint32_t id) const;
  [[nodiscard]] const ShopProto* FindShop(uint32_t id) const;
  [[nodiscard]] const ShopGoodsProto* FindShopGoods(uint32_t id) const;
  // xml/saleitem: the bag items PM_LayerSaleList accepts for sale.
  [[nodiscard]] bool IsSaleItem(uint32_t item_id) const {
    return sale_item_ids_.count(item_id) != 0;
  }
  [[nodiscard]] size_t sale_item_count() const { return sale_item_ids_.size(); }
  // TK_GerManager::getSalePrice @0x01fa3954: types 2..9 map to shop goods
  // 12001..12008 and return that goods' Price; every other type returns 0.
  [[nodiscard]] uint32_t GerSalePrice(uint16_t ger_type_id) const {
    if (ger_type_id < 2 || ger_type_id > 9) return 0;
    const ShopGoodsProto* goods =
        FindShopGoods(static_cast<uint32_t>(12001 + ger_type_id - 2));
    return goods == nullptr ? 0 : goods->price;
  }
  // Goods assigned to a shop in goods-id order. Real table shops keep their
  // xml/shop/shop order; the two synthesized pools (6666/50000) sort by id.
  [[nodiscard]] std::vector<const ShopGoodsProto*> ShopGoodsOfShop(uint32_t shop_id) const;
  // xml/item/reward_daily (`<reward id>` with `<values type value number>`):
  // the 90 day rows paid by cs_daily_draw (0x2AFD).
  [[nodiscard]] const std::vector<RewardEntry>* FindDailyReward(uint32_t id) const {
    const auto it = daily_rewards_.find(id);
    return it == daily_rewards_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] size_t daily_reward_rows() const { return daily_rewards_.size(); }
  // xml/item/reward_title (`<reward Id>`): the 10 title boxes paid once each
  // behind cs_daily_draw type 2.
  [[nodiscard]] const std::vector<RewardEntry>* FindTitleReward(uint32_t id) const {
    const auto it = title_rewards_.find(id);
    return it == title_rewards_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] size_t title_reward_rows() const { return title_rewards_.size(); }
  [[nodiscard]] const DailySignProto* FindDailySign(uint8_t day) const {
    const auto it = daily_signs_.find(day);
    return it == daily_signs_.end() ? nullptr : &it->second;
  }
  // xml/sign `<senvenreward>`: the 7-day box's payout
  // (cs_dSign_get_sevenReward 0x420C). Three rows in this build.
  [[nodiscard]] const std::vector<RewardEntry>& daily_sign_seven() const {
    return daily_sign_seven_;
  }
  [[nodiscard]] const DailySignMonthProto* FindDailySignMonth(uint8_t month) const {
    const auto it = daily_sign_months_.find(month);
    return it == daily_sign_months_.end() ? nullptr : &it->second;
  }
  // xml/sign_lottery: the pool-level reward blocks plus the root exchange / bet
  // bounds used by cs_dSign_draw (0x4212) and cs_dSign_convert_chip (0x4216).
  [[nodiscard]] const std::vector<DailyLotteryLevelProto>& daily_lottery_levels() const {
    return daily_lottery_levels_;
  }
  // `xml/item/showGer`: the legendary-egg banner spirits (PM_TicketInterface::
  // initTemplelete @0x1d084c0 reads exactly these <Ger gertypeid .../> rows).
  // Ordered by first appearance and de-duplicated, so the ticket shop draws
  // only spirits the client can render.
  [[nodiscard]] const std::vector<uint32_t>& ticket_spirits() const {
    return ticket_spirits_;
  }
  [[nodiscard]] const DailyLotteryLevelProto* FindDailyLotteryLevel(uint8_t type_id) const {
    const auto it = daily_lottery_level_index_.find(type_id);
    return it == daily_lottery_level_index_.end() ? nullptr
                                                 : &daily_lottery_levels_[it->second];
  }
  [[nodiscard]] uint32_t daily_lottery_min_bet() const { return daily_lottery_min_bet_; }
  [[nodiscard]] uint32_t daily_lottery_max_bet() const { return daily_lottery_max_bet_; }
  [[nodiscard]] double daily_lottery_chip_to_diamond() const { return daily_lottery_ctod_; }
  [[nodiscard]] double daily_lottery_diamond_to_chip() const { return daily_lottery_dtoc_; }
  [[nodiscard]] const TaskProto* FindTask(uint32_t id) const {
    const auto it = task_index_.find(id);
    return it == task_index_.end() ? nullptr : &tasks_[it->second];
  }
  // Every `xml/task` row of one `type`, in table order (= `sort` order per
  // type, because the client re-sorts each list itself).
  [[nodiscard]] const std::vector<uint32_t>& TaskIdsOfType(uint8_t type) const {
    static const std::vector<uint32_t> kEmpty;
    const auto it = task_types_.find(type);
    return it == task_types_.end() ? kEmpty : it->second;
  }
  [[nodiscard]] size_t task_count() const { return tasks_.size(); }
  [[nodiscard]] const MainTaskProto* FindMainTask(uint32_t id) const {
    const auto it = main_task_index_.find(id);
    return it == main_task_index_.end() ? nullptr : &main_tasks_[it->second];
  }
  // Every `xml/maintasks` row in table order (ids 1001..1331).
  [[nodiscard]] const std::vector<MainTaskProto>& main_tasks() const { return main_tasks_; }
  [[nodiscard]] size_t main_task_count() const { return main_tasks_.size(); }
  [[nodiscard]] const std::vector<ShopProto>& shops() const { return shops_; }
  [[nodiscard]] size_t shop_goods_count() const { return shop_goods_.size(); }
  // `xml/shop/box` rows keyed by id (扭蛋/宝箱商店 prices).
  [[nodiscard]] const ShopBoxProto* FindShopBox(uint32_t id) const {
    const auto it = shop_boxes_.find(id);
    return it == shop_boxes_.end() ? nullptr : &it->second;
  }
  // `xml/item/item` lookup used to synthesize gacha rewards and the box detail
  // icons. `ItemsOfType` returns ids in table order.
  [[nodiscard]] const ItemProto* FindItem(uint32_t id) const {
    const auto it = items_.find(id);
    return it == items_.end() ? nullptr : &it->second;
  }
  // `xml/diamond_choose` (equip -> diamond1): Type 125..130 Alpha equipment
  // accepts only the mapped 131..136 modification chip type. 0 = unknown.
  [[nodiscard]] uint16_t AlphaDiamondTypeForEquip(uint16_t equip_type) const {
    const auto it = alpha_diamond_choose_.find(equip_type);
    return it == alpha_diamond_choose_.end() ? 0 : it->second;
  }
  [[nodiscard]] size_t alpha_diamond_choose_count() const {
    return alpha_diamond_choose_.size();
  }
  // `xml/item/diamond_quality`: chip quality id -> template star. The actual
  // reinforce cost ladder is server-pushed and absent from decoded_xb, so use
  // a deterministic quality_id * 10 * level ladder for levels 1..9.
  [[nodiscard]] const std::vector<AlphaDiamondQualityProto>&
  alpha_diamond_qualities() const {
    return alpha_diamond_qualities_;
  }
  [[nodiscard]] size_t alpha_diamond_quality_count() const {
    return alpha_diamond_qualities_.size();
  }
  [[nodiscard]] uint32_t AlphaDiamondReinforceCost(uint8_t star,
                                                    uint8_t level) const {
    if (level == 0) return 0;
    for (const AlphaDiamondQualityProto& quality : alpha_diamond_qualities_) {
      if (quality.star == star) return quality.id * 10u * level;
    }
    return 0;
  }
  // `xml/alpha_ger_equip/alphaequip_rankrate` (`level` -> per-10000 success)
  // and `scroll_rate` (`id` -> per-10000 boost per selected scroll). The
  // client looks the rate up by current alpha rank + 1, so 0 means max rank.
  [[nodiscard]] size_t alpha_rank_rate_count() const {
    return alpha_rank_rates_.size();
  }
  [[nodiscard]] size_t alpha_scroll_rate_count() const {
    return alpha_scroll_rates_.size();
  }
  [[nodiscard]] uint16_t alpha_rank_max_level() const {
    uint16_t max_level = 0;
    for (const auto& [level, rate] : alpha_rank_rates_) {
      (void)rate;
      if (level > max_level) max_level = level;
    }
    return max_level;
  }
  [[nodiscard]] uint32_t AlphaRankRateForLevel(uint16_t current_rank) const {
    if (current_rank >= 0xFFFF) return 0;
    const auto it = alpha_rank_rates_.find(
        static_cast<uint16_t>(current_rank + 1));
    return it == alpha_rank_rates_.end() ? 0 : it->second;
  }
  [[nodiscard]] uint32_t AlphaScrollRateForItem(uint32_t item_id) const {
    const auto it = alpha_scroll_rates_.find(item_id);
    return it == alpha_scroll_rates_.end() ? 0 : it->second;
  }
  // The server does not receive the rank-up base material table; use a
  // deterministic 10 * (current_rank + 1) 32185 cost, 0 at max rank.
  [[nodiscard]] uint16_t AlphaRankUpCost(uint16_t current_rank) const {
    if (current_rank >= alpha_rank_max_level()) return 0;
    return static_cast<uint16_t>(10u * (static_cast<uint32_t>(current_rank) + 1u));
  }
  // `xml/alpha_ger_equip/alphaequip_soul_information` (30 rows, quality
  // 1..3 x type 1..10). The numeric attribute is parsed out of des1 as the
  // deterministic 600/900/1200% or 6/9/12 ladder above.
  [[nodiscard]] size_t alpha_soul_count() const {
    return alpha_souls_.size();
  }
  [[nodiscard]] const std::vector<AlphaSoulProto>& alpha_souls() const {
    return alpha_souls_;
  }
  [[nodiscard]] const AlphaSoulProto* FindAlphaSoul(uint16_t id) const {
    const auto it = alpha_soul_index_.find(id);
    return it == alpha_soul_index_.end() ? nullptr : &alpha_souls_[it->second];
  }
  // 42001..42012: offset / 4 selects quality 1..3, offset % 4 selects family
  // 0 自然 (types 1..3), 1 强攻 (4..6), 2 守护 (7..8), 3 灵魂 (9..10).
  [[nodiscard]] std::vector<uint16_t> AlphaSoulCandidatesForMaterial(
      uint32_t material_item_id) const;
  [[nodiscard]] uint16_t AlphaSoulForMaterial(uint32_t material_item_id,
                                               uint32_t roll) const;
  [[nodiscard]] std::vector<ItemProto::AttributeProto> AlphaSoulAttrs(
      uint16_t soul_id) const;
  // M41 diamond combine (`cs_diamond_combine` 0x5462).
  [[nodiscard]] const SkillStoneProto* FindSkillStone(uint32_t id) const {
    const auto it = skill_stones_.find(id);
    return it == skill_stones_.end() ? nullptr : &it->second;
  }
  // M41 exclusive-equipment level-up (`cs_exclue_equip_levelup` 0x2985).
  // `xml/ger_exclusive/equip_exp`: star 4..7, level 1..100.
  [[nodiscard]] const ExclusiveEquipLevelProto* FindExclusiveEquipLevel(
      uint8_t star, uint16_t level) const {
    if (star >= exclusive_equip_levels_.size()) return nullptr;
    const auto& levels = exclusive_equip_levels_[star];
    const auto it = levels.find(level);
    return it == levels.end() ? nullptr : &it->second;
  }
  [[nodiscard]] uint16_t ExclusiveEquipMaxLevel(uint8_t star) const {
    return star < exclusive_equip_max_levels_.size()
               ? exclusive_equip_max_levels_[star]
               : 0;
  }
  [[nodiscard]] uint32_t ExclusiveEquipCostItem() const {
    return exclusive_equip_cost_item_;
  }
  [[nodiscard]] uint32_t ExclusiveEquipAddExp() const {
    return exclusive_equip_add_exp_;
  }
  // Z 纯晶 (PM_ZEquipManager): refine cost commonconfig keys and the
  // xml/zequip_ger_upgrade table.
  [[nodiscard]] uint32_t ZEquipRefineCostItem() const {
    return z_equip_refine_cost_item_;
  }
  [[nodiscard]] uint32_t ZEquipRefineCostNum() const {
    return z_equip_refine_cost_num_;
  }
  [[nodiscard]] const ZEquipUpgradeProto* FindZEquipUpgrade(uint32_t main_id) const {
    const auto it = z_equip_upgrade_index_.find(main_id);
    if (it == z_equip_upgrade_index_.end() ||
        it->second >= z_equip_upgrades_.size()) {
      return nullptr;
    }
    return &z_equip_upgrades_[it->second];
  }
  [[nodiscard]] const std::vector<ZEquipUpgradeProto>& z_equip_upgrades() const {
    return z_equip_upgrades_;
  }
  // Formation equipment (PM_FormationEquipManager 0x46B7/0x46B9/0x46BA):
  // xml/formation/formation_slot + formation_poor and commonconfig refine cost.
  [[nodiscard]] const FormationEquipSlotProto* FindFormationEquipSlot(
      uint8_t stype, uint8_t star) const {
    const uint32_t key = (static_cast<uint32_t>(stype) << 16) |
                         static_cast<uint32_t>(star);
    const auto it = formation_equip_slot_index_.find(key);
    if (it == formation_equip_slot_index_.end() ||
        it->second >= formation_equip_slots_.size()) {
      return nullptr;
    }
    return &formation_equip_slots_[it->second];
  }
  [[nodiscard]] const FormationEquipAttrPoolProto* FindFormationEquipAttrPool(
      uint32_t id) const {
    const auto it = formation_equip_pools_.find(id);
    return it == formation_equip_pools_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] uint32_t FormationEquipRefineCostItem() const {
    return formation_equip_refine_cost_item_;
  }
  [[nodiscard]] uint32_t FormationEquipRefineCostNum() const {
    return formation_equip_refine_cost_num_;
  }
  // M41 equipment reinforcement (`cs_item_reinforce` 0x297C / 0x297D).
  // `currency` uses TK_RoleData::getCurrency's values: 2 = 金币 (Role::gold),
  // 3 = 徽章 (Role::badge). Mirrors ItemManager::getEnhanceItemCostByUID and
  // PM_NodeEquipmentTrainRoleItemUpdate::onRefreshCost: item types 61/62 and
  // 108..111 plus trainer gear (gerID=1000) pay 徽章, everything else 金币;
  // pink gear (`xml/item/super_equip`) and trainer gear each pick their own
  // cost table.
  struct ItemEnhanceQuote {
    uint32_t cost = 0;
    uint8_t currency = 0;
  };
  [[nodiscard]] bool IsPinkEquip(uint32_t item_id) const {
    return pink_equips_.find(item_id) != pink_equips_.end();
  }
  // M41 pink-equipment refine (`cs_item_up_rank_pink` 0x29B6 / 0x29B7).
  // initConfig selects one of six level tables from ItemTemplete Type/SubStar;
  // init/addExpByType select the matching material exp map and scale each
  // level's needexp by bg_speed_equip.rankrate (100 = identity).
  enum class PinkRankKind : uint8_t {
    kSuperEquip = 0,
    kSpeed = 1,
    kBlackgold = 2,
    kStoneEquip = 3,
    kStoneEssence = 4,
    kTrainer = 5,
  };
  [[nodiscard]] static PinkRankKind PinkRankKindFor(uint16_t type,
                                                     uint8_t sub_star) {
    if (type == 61 || type == 62 || (type >= 108 && type <= 111)) {
      return PinkRankKind::kSpeed;
    }
    if (type >= 73 && type <= 76) return PinkRankKind::kStoneEquip;
    if (type >= 77 && type <= 80) return PinkRankKind::kStoneEssence;
    if ((type >= 47 && type <= 55) || (type >= 112 && type <= 114)) {
      return PinkRankKind::kTrainer;
    }
    if (sub_star == 2) return PinkRankKind::kBlackgold;
    return PinkRankKind::kSuperEquip;
  }
  [[nodiscard]] const std::vector<PinkRankLevelProto>* FindPinkRankLevels(
      const ItemProto& proto) const {
    const size_t index = static_cast<size_t>(
        PinkRankKindFor(proto.type, proto.sub_star));
    if (index >= pink_rank_levels_.size() || pink_rank_levels_[index].empty()) {
      return nullptr;
    }
    return &pink_rank_levels_[index];
  }
  [[nodiscard]] uint32_t PinkRankNeedExp(uint32_t item_id,
                                         uint32_t base_exp) const {
    const auto it = bg_speed_equip_rank_rates_.find(item_id);
    if (it == bg_speed_equip_rank_rates_.end() || it->second == 0) {
      return base_exp;
    }
    const float scaled =
        static_cast<float>(it->second * base_exp) / 100.0f;
    return scaled <= 0.0f ? 0 : static_cast<uint32_t>(scaled);
  }
  [[nodiscard]] uint32_t PinkMaterialExp(uint32_t item_id,
                                         const ItemProto& proto,
                                         uint32_t material_id) const {
    if (material_id == 0) return 0;
    if (IsRuneItemType(proto.type)) {
      const auto it = pink_stone_rank_costs_.find(material_id);
      return it == pink_stone_rank_costs_.end() ? 0 : it->second;
    }
    if ((proto.type >= 47 && proto.type <= 55) ||
        (proto.type >= 112 && proto.type <= 114)) {
      const auto it = pink_trainer_rank_costs_.find(material_id);
      return it == pink_trainer_rank_costs_.end() ? 0 : it->second;
    }
    if (proto.sub_star == 2) {
      const auto target_it = pink_blackgold_rank_costs_.find(item_id);
      if (target_it == pink_blackgold_rank_costs_.end()) return 0;
      const auto mat_it = target_it->second.find(material_id);
      return mat_it == target_it->second.end() ? 0 : mat_it->second;
    }
    const auto it = pink_equip_rank_costs_.find(material_id);
    return it == pink_equip_rank_costs_.end() ? 0 : it->second;
  }
  [[nodiscard]] uint16_t ItemLevelRate(uint32_t item_id) const {
    const auto it = bg_speed_equip_level_rates_.find(item_id);
    return it == bg_speed_equip_level_rates_.end() ? 100 : it->second;
  }
  [[nodiscard]] ItemEnhanceQuote ItemEnhanceCost(
      uint32_t item_id, uint16_t type, uint8_t star, uint16_t current_level,
      bool trainer) const;
  // M41 equipment up-rank (`cs_item_up_rank` 0x2981 / 0x2982). The three
  // shipped tables are cumulative [star][quality] costs:
  // `xml/item/item_rank` (金币), `trainer_item_rank` and `accelerate_rank`
  // (identical rows, 徽章). `quality` is the rank level 0..10.
  [[nodiscard]] uint32_t ItemUpRankCost(bool trainer, bool special_type,
                                        uint8_t star, uint8_t quality) const {
    if (star == 0 || star > 7 || quality > 10) return 0;
    const auto& rows = trainer ? trainer_rank_costs_
                      : special_type ? accelerate_rank_costs_
                                     : item_rank_costs_;
    return rows[star][quality];
  }
  // xml/item/EnchantConsume: the level (1..20) is the enchant level *after*
  // the operation, matching PM_NodeEquipMentTrainButton::isPreCanEnhant's
  // `getEnchantLevel() + 1` lookup.
  [[nodiscard]] const EnchantConsumeProto* FindEnchantConsume(
      uint8_t level) const {
    const auto it = enchant_consumes_.find(level);
    return it == enchant_consumes_.end() ? nullptr : &it->second;
  }
  // `xml/pink_equip_starup`: the cost to raise `item_id` from
  // target_level-1 to target_level. Returns nullptr when the item is not in the
  // idmap, the row is missing, or `cost_item == 0` (the client's max-level
  // sentinel).
  // M41 legendary forge (`cs_item_make_legend` 0x29AE / 0x29AF).
  // `xml/description/legendary_item` maps the pink precursor to its legendary
  // form and `xml/legendary` holds the consume list keyed by costtype.
  // M41 perfect refine (`cs_item_pft_uprank` 0x29A6 / 0x29A7).
  [[nodiscard]] const PerfectEnhanceStepProto* FindPerfectEnhanceStep(
      uint32_t item_id, uint32_t stage_rank) const {
    const auto it = perfect_enhance_steps_.find(item_id);
    if (it == perfect_enhance_steps_.end()) return nullptr;
    for (const PerfectEnhanceStepProto& step : it->second) {
      if (step.rank == stage_rank) return &step;
    }
    return nullptr;
  }
  [[nodiscard]] size_t PerfectEnhanceStepCount(uint32_t item_id) const {
    const auto it = perfect_enhance_steps_.find(item_id);
    return it == perfect_enhance_steps_.end() ? 0 : it->second.size();
  }
  [[nodiscard]] const PerfectLegendStepProto* FindPerfectLegendStep(
      uint32_t item_id, uint32_t legendary_rank) const {
    const auto it = perfect_legend_steps_.find(item_id);
    if (it == perfect_legend_steps_.end()) return nullptr;
    for (const PerfectLegendStepProto& step : it->second) {
      if (step.legendary_rank == legendary_rank) return &step;
    }
    return nullptr;
  }
  [[nodiscard]] size_t PerfectLegendStepCount(uint32_t item_id) const {
    const auto it = perfect_legend_steps_.find(item_id);
    return it == perfect_legend_steps_.end() ? 0 : it->second.size();
  }
  [[nodiscard]] const ForgeRecipeProto* FindForgeRecipe(
      uint32_t item_id) const {
    const auto it = forge_recipes_.find(item_id);
    return it == forge_recipes_.end() ? nullptr : &it->second;
  }
  // M41 rune refine (`cs_item_stone_uprank` 0x29A8 / 0x29A9) and legendary
  // rune forge (`cs_item_stone_legend` 0x29B2 / 0x29B3). Item types accepted
  // by the client are 41..44 (old runes), 57..60 (old essences), 73..76 (god
  // runes), 77..80 (god essences), 81..84 (second-kind runes) and 85..88
  // (second-kind essences).
  [[nodiscard]] static bool IsRuneItemType(uint16_t type) {
    return (type >= 41 && type <= 44) || (type >= 57 && type <= 60) ||
           (type >= 73 && type <= 80) || (type >= 81 && type <= 88);
  }
  [[nodiscard]] static bool IsGodStoneType(uint16_t type) {
    return type >= 73 && type <= 80;
  }
  [[nodiscard]] static bool IsEssenceStoneType(uint16_t type) {
    return (type >= 57 && type <= 60) || (type >= 77 && type <= 80) ||
           (type >= 85 && type <= 88);
  }
  [[nodiscard]] static bool IsSecondKindStoneType(uint16_t type) {
    return type >= 81 && type <= 88;
  }
  [[nodiscard]] const StoneEnhanceCostProto* FindStoneEnhanceCost(
      uint8_t star, uint8_t ranks, bool essence) const {
    const auto& rows = essence ? stone_essence_costs_ : stone_costs_;
    for (const StoneEnhanceCostProto& row : rows) {
      if (row.star == star && row.ranks == ranks) return &row;
    }
    return nullptr;
  }
  // Replicates TK_StoneData::getLevelByStarAndExp /
  // getSpecialLevelByStarAndExp: scan in XML order and keep the level of the
  // last row whose star, ispink and type match and whose exp <= current exp.
  [[nodiscard]] uint8_t StoneLevelForExp(uint32_t item_id, uint16_t type,
                                         uint8_t star, uint32_t exp) const {
    const bool essence = IsEssenceStoneType(type);
    const uint8_t pink = IsPinkEquip(item_id) ? 1 : 0;
    const uint8_t second_kind = IsSecondKindStoneType(type) ? 1 : 0;
    const auto& rows = essence ? stone_essence_exp_ : stone_exp_;
    uint8_t level = 0;
    for (const StoneExpProto& row : rows) {
      if (row.star == star && row.is_pink == pink &&
          row.second_kind == second_kind && row.exp <= exp) {
        level = row.level;
      }
    }
    return level;
  }
  // TK_StoneData::getStoneOriginalExpByStar / getStoneSpecialOriginalExpByStar
  // (called by PM_NodeEquipmentTrainStoneUpdate::caculateAddExp for each eaten
  // material). `type` is the material template Type and `star` its template
  // Star. Returns 0 when the table has no row for that star.
  [[nodiscard]] static uint32_t StoneMaterialBaseExp(uint16_t type,
                                                     uint8_t star) {
    const bool special_material =
        (type >= 57 && type <= 60) || (type >= 85 && type <= 88);
    if (special_material) {
      if (star < 5 || star > 7) return 0;
      if (type >= 85 && type <= 88) {
        static constexpr uint32_t kTable[3] = {1800, 3600, 6000};
        return kTable[star - 5];
      }
      static constexpr uint32_t kTable[3] = {600, 1200, 2000};
      return kTable[star - 5];
    }
    if (type == 40) {
      if (star < 2 || star > 7) return 0;
      static constexpr uint32_t kTable[6] = {18, 72, 300, 600, 1200, 1800};
      return kTable[star - 2];
    }
    if (type >= 81 && type <= 84) {
      if (star < 5 || star > 7) return 0;
      static constexpr uint32_t kTable[3] = {900, 1800, 3000};
      return kTable[star - 5];
    }
    if (star < 2 || star > 7) return 0;
    static constexpr uint32_t kTable[6] = {9, 36, 150, 300, 600, 1000};
    return kTable[star - 2];
  }
  // Highest exp threshold (level 10) in the target's stone_exp /
  // stone_essence_exp table. Mirrors the matching criteria of
  // TK_StoneData::getLevelByStarAndExp: star, isPink (super_equip set) and
  // isSecondKind (Types 81..88).
  [[nodiscard]] uint32_t StoneMaxExp(uint32_t item_id, uint16_t type,
                                     uint8_t star) const {
    const bool essence = IsEssenceStoneType(type);
    const uint8_t pink = IsPinkEquip(item_id) ? 1 : 0;
    const uint8_t second_kind = IsSecondKindStoneType(type) ? 1 : 0;
    const auto& rows = essence ? stone_essence_exp_ : stone_exp_;
    uint32_t max_exp = 0;
    for (const StoneExpProto& row : rows) {
      if (row.star == star && row.is_pink == pink &&
          row.second_kind == second_kind && row.exp > max_exp) {
        max_exp = row.exp;
      }
    }
    return max_exp;
  }
  // M41 treasure refine (`cs_item_eat` 0x2989): xml/item/treasure_exp rows
  // 0..8 hold the cumulative exp needed to pass each rank (normal and 5-star
  // columns). The client caps rank at 9; `getExpByRank` only switches to the
  // 5-star column when the template star is exactly 5.
  [[nodiscard]] uint16_t TreasureExpForRank(uint8_t star,
                                            uint8_t rank) const {
    if (rank >= treasure_exp_.size()) return 0;
    return star == 5 ? treasure_exp5_[rank] : treasure_exp_[rank];
  }
  [[nodiscard]] uint8_t TreasureRankForExp(uint8_t star,
                                           uint32_t exp) const {
    const auto& table = star == 5 ? treasure_exp5_ : treasure_exp_;
    uint8_t rank = 0;
    for (uint16_t threshold : table) {
      if (threshold == 0 || exp < threshold) break;
      ++rank;
    }
    return rank > 9 ? 9 : rank;
  }
  [[nodiscard]] uint16_t TreasureMaxExp(uint8_t star) const {
    return star == 5 ? treasure_exp5_[8] : treasure_exp_[8];
  }
  // Rankable non-rune items are the treasure-refine targets/materials. The
  // decoded v9.7.1 xml/item/item has no legacy Types 4..17 / 25..32, so the
  // handler accepts any RankMax>0 non-rune item; materials additionally need
  // Star<5 and rank 0 (mirrors TK_LayerListTreasureEnhance / onAutoComplete).
  [[nodiscard]] static bool IsTreasureRankItem(const ItemProto& proto) {
    return proto.rank_max > 0 && !IsRuneItemType(proto.type);
  }
  [[nodiscard]] const LegendaryTransformProto* FindLegendaryTransform(
      uint32_t item_id) const {
    const auto it = legendary_transforms_.find(item_id);
    return it == legendary_transforms_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] const std::vector<LegendaryConsumeProto>*
  FindLegendaryConsumes(uint16_t cost_type) const {
    const auto it = legendary_consumes_.find(cost_type);
    return it == legendary_consumes_.end() ? nullptr : &it->second;
  }
  // M41 rune legendary forge (`cs_item_stone_legend` 0x29B2): maps base rune
  // Types 41..44 -> god Types 73..76 (items 5063..5066) and essences 57..60 ->
  // god Types 77..80 (items 5059..5062); the god item is that Type's Star-7
  // row. Returns 0 for any other source Type.
  [[nodiscard]] uint32_t FindLegendaryStoneTarget(uint32_t item_id) const {
    const ItemProto* source = FindItem(item_id);
    if (source == nullptr) return 0;
    uint16_t target_type = 0;
    if (source->type >= 41 && source->type <= 44) {
      target_type = static_cast<uint16_t>(source->type + 32);
    } else if (source->type >= 57 && source->type <= 60) {
      target_type = static_cast<uint16_t>(source->type + 20);
    } else {
      return 0;
    }
    const auto it = items_by_type_.find(target_type);
    if (it == items_by_type_.end()) return 0;
    for (uint32_t id : it->second) {
      const ItemProto* target = FindItem(id);
      if (target != nullptr && target->star == 7) return id;
    }
    return 0;
  }
  [[nodiscard]] const PinkUpStarCostProto* FindPinkUpStarCost(
      uint32_t item_id, uint16_t target_level) const {
    const auto table_it = pink_equip_starup_table_.find(item_id);
    if (table_it == pink_equip_starup_table_.end()) return nullptr;
    const uint32_t config_id =
        static_cast<uint32_t>(table_it->second) * 100u + target_level;
    const auto row_it = pink_equip_starup_costs_.find(config_id);
    if (row_it == pink_equip_starup_costs_.end() ||
        row_it->second.cost_item == 0) {
      return nullptr;
    }
    return &row_it->second;
  }
  [[nodiscard]] const DecomposeBookProto* FindDecomposeBook(uint32_t item_id) const {
    const auto it = decompose_book_.find(item_id);
    return it == decompose_book_.end() ? nullptr : &it->second;
  }
  // `xml/item/equip_decompose`: kind 1 ger / 2 精灵装备 / 3 符文 / 4 训练师装备,
  // star 1..7 -> exp. Missing cells are 0.
  [[nodiscard]] double EquipDecomposeExp(uint8_t kind, uint8_t star) const {
    if (kind < 1 || kind > 4 || star > 7) return 0.0;
    return equip_decompose_exp_[kind][star];
  }
  // `xml/item/equip_dec_grade`: thresholds 0/10/100/1000/5000 -> grade 0..4.
  [[nodiscard]] uint8_t DecomposeGrade(uint32_t value) const {
    uint8_t grade = 0;
    for (uint32_t threshold : decompose_grade_thresholds_) {
      if (value >= threshold) grade = static_cast<uint8_t>(grade + 1);
    }
    return grade == 0 ? 0 : static_cast<uint8_t>(grade - 1);
  }
  [[nodiscard]] const std::vector<uint32_t>& decompose_grade_thresholds() const {
    return decompose_grade_thresholds_;
  }
  // 合成炉 (103) tables: xml/item/combine recipes, xml/item/RandomCombine,
  // xml/mirror, xml/item/megaGer + description/mega, and
  // xml/alpha_ger_equip/alphager_compose. See M30_COMBINE.md.
  [[nodiscard]] const std::vector<CombineRecipeProto>& combine_recipes() const {
    return combine_recipes_;
  }
  [[nodiscard]] const CombineRecipeProto* FindCombineRecipe(uint16_t id) const {
    const auto it = combine_recipe_index_.find(id);
    return it == combine_recipe_index_.end() ? nullptr : &combine_recipes_[it->second];
  }
  [[nodiscard]] const std::vector<RandomCombineCostProto>& random_combine_costs() const {
    return random_combine_costs_;
  }
  [[nodiscard]] bool HasRandomCombineCost(uint8_t category, uint8_t star) const {
    const uint16_t key =
        static_cast<uint16_t>((static_cast<uint16_t>(category) << 8) | star);
    return random_combine_cost_index_.find(key) !=
           random_combine_cost_index_.end();
  }
  [[nodiscard]] uint32_t RandomCombineCost(uint8_t category, uint8_t star) const {
    const auto it = random_combine_cost_index_.find(
        static_cast<uint16_t>((static_cast<uint16_t>(category) << 8) | star));
    return it == random_combine_cost_index_.end() ? 0 : it->second;
  }
  [[nodiscard]] const std::vector<CombineMegaProto>& combine_megas() const {
    return combine_megas_;
  }
  [[nodiscard]] const CombineMegaProto* FindMegaByBase(uint16_t ger_id) const {
    const auto it = mega_by_base_.find(ger_id);
    return it == mega_by_base_.end() ? nullptr : it->second;
  }
  [[nodiscard]] const CombineMegaProto* FindMegaByResult(uint16_t mega_ger_id) const {
    const auto it = mega_by_result_.find(mega_ger_id);
    return it == mega_by_result_.end() ? nullptr : it->second;
  }
  [[nodiscard]] const MirrorRangeProto* FindMirrorRange(uint8_t star) const {
    for (const MirrorRangeProto& row : mirror_ranges_) {
      if (row.star == star) return &row;
    }
    return nullptr;
  }
  [[nodiscard]] const std::vector<MirrorRangeProto>& mirror_ranges() const {
    return mirror_ranges_;
  }
  [[nodiscard]] const std::vector<AlphaGerComposeProto>& alpha_ger_composes() const {
    return alpha_ger_composes_;
  }
  [[nodiscard]] const TrainerZEquipComposeProto* FindTrainerZCompose(
      uint16_t aim_id) const {
    const auto it = trainer_z_compose_index_.find(aim_id);
    return it == trainer_z_compose_index_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] const TrainerZEquipComposeProto* FindTrainerZComposeByNeed(
      uint16_t need_id) const {
    const auto it = trainer_z_compose_by_need_.find(need_id);
    return it == trainer_z_compose_by_need_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] const AlphaGerComposeProto* FindAlphaGerCompose(uint16_t ger1,
                                                               uint16_t ger2) const {
    for (const AlphaGerComposeProto& row : alpha_ger_composes_) {
      if ((row.ger1 == ger1 && row.ger2 == ger2) ||
          (row.ger1 == ger2 && row.ger2 == ger1)) {
        return &row;
      }
    }
    return nullptr;
  }
  // 巨化 (PM_AlphaGerManager 0x48C7): enormous exp ladder, material table and
  // commonconfig enormous_max_level.
  [[nodiscard]] uint32_t EnormousMaxLevel() const {
    return enormous_max_level_;
  }
  [[nodiscard]] const EnormousMaterialProto* FindEnormousMaterial(
      uint32_t item_id) const {
    const auto it = enormous_materials_by_item_.find(item_id);
    return it == enormous_materials_by_item_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] uint64_t EnormousExpForLevel(uint32_t level) const {
    const auto it = enormous_exp_by_level_.find(level);
    return it == enormous_exp_by_level_.end() ? 0 : it->second;
  }
  [[nodiscard]] uint32_t EnormousLevelForExp(uint64_t exp) const {
    uint32_t level = 0;
    for (uint32_t i = 1; i <= enormous_max_level_; ++i) {
      const auto it = enormous_exp_by_level_.find(i);
      if (it == enormous_exp_by_level_.end() || exp < it->second) break;
      level = i;
    }
    return level;
  }
  // Target star / item category pools used by random combine: the item types
  // of each `RandomCombine` category, and every catalog item of a star in that
  // category (table order). Category 1 (Monster) is handled against spirits.
  [[nodiscard]] bool ItemInRandomCategory(uint16_t type, uint8_t category) const;
  [[nodiscard]] std::vector<uint32_t> RandomCombineItemCandidates(uint8_t category,
                                                                  uint8_t star) const;
  [[nodiscard]] std::vector<uint16_t> RandomCombineGerCandidates(uint8_t star) const;
  // `xml/supergeneral` row lookup: compose targets 38010../47150 live only in
  // the supergeneral sheet, not in xml/general.
  [[nodiscard]] const GerProto* FindSuperGer(uint32_t type_id) const {
    const auto it = super_gers_.find(type_id);
    return it == super_gers_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] const GerProto* FindMirageGer(uint32_t type_id) const {
    const auto it = mirage_gers_.find(type_id);
    return it == mirage_gers_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] bool IsMirageGer(uint32_t type_id) const {
    return mirage_gers_.find(type_id) != mirage_gers_.end();
  }
  [[nodiscard]] const GerProto* FindAnyGer(uint32_t type_id) const {
    if (const GerProto* proto = FindGer(type_id)) return proto;
    if (const GerProto* proto = FindSuperGer(type_id)) return proto;
    return FindMirageGer(type_id);
  }
  // 精灵皮肤 (M54 A2 切片 14, PM_GerSkinManager): `xml/SuperGer_Skin_2`
  // maps skin ids (1001..1381, which are also the Type-19 skin item ids) to
  // their owning spirit type, and `xml/gertype_remap` functionid 834 maps the
  // dark-gold forms (e.g. 47010) back to the base type (37010). The client's
  // getSkinIDByGerTypeID accepts a skin when either type matches.
  [[nodiscard]] uint32_t FindGerSkinOwner(uint32_t skin_id) const {
    const auto it = ger_skins_.find(skin_id);
    return it == ger_skins_.end() ? 0 : it->second;
  }
  [[nodiscard]] std::vector<uint32_t> GerSkinIdsForType(uint32_t ger_type) const;
  [[nodiscard]] bool IsGerSkinForType(uint32_t skin_id, uint32_t ger_type) const;
  // `xml/commonconfig` compose keys: 暗金.七夕苍鸾 (47150) + 100x 凤凰精血石
  // (22056) -> 神宠.浴火凤凰 (38060), with the four level gates 0/100/200/300.
  [[nodiscard]] uint16_t compose_target_type_id() const { return compose_target_type_id_; }
  [[nodiscard]] uint32_t compose_use_item_id() const { return compose_use_item_id_; }
  [[nodiscard]] uint32_t compose_use_item_num() const { return compose_use_item_num_; }
  [[nodiscard]] const std::array<uint16_t, 4>& compose_ger_need_levels() const {
    return compose_ger_need_levels_;
  }
  [[nodiscard]] const std::vector<uint32_t>& ItemsOfType(uint16_t type) const {
    static const std::vector<uint32_t> kEmpty;
    const auto it = items_by_type_.find(type);
    return it == items_by_type_.end() ? kEmpty : it->second;
  }
  // Every spirit row in `xml/general` in table order (`type_id` ascending not
  // guaranteed), used by the spirit gacha's rarity pools.
  [[nodiscard]] const std::unordered_map<uint32_t, GerProto>& gers() const {
    return gers_;
  }
  // Dungeon ids of one chapter in table order; empty when the chapter file is
  // missing.
  [[nodiscard]] const std::vector<uint32_t>& DungeonsOfChapter(uint32_t chapter_id) const;
  [[nodiscard]] const std::vector<DungeonProto>& dungeons() const { return dungeons_; }
  [[nodiscard]] const std::vector<SpecialDungeonProto>& special_dungeons() const {
    return special_dungeons_;
  }
  [[nodiscard]] const std::vector<BountyBossProto>& bounty_bosses() const {
    return bounty_bosses_;
  }
  [[nodiscard]] const BountyBossProto* FindBountyBoss(uint16_t id) const;
  [[nodiscard]] const BountyBossProto* FindBountyBossByReward(
      uint32_t reward_id) const;
  [[nodiscard]] const BountyRewardProto* FindBountyReward(uint32_t id) const;
  [[nodiscard]] const std::vector<DojangChapterProto>& dojang_chapters() const {
    return dojang_chapters_;
  }
  [[nodiscard]] const DojangChapterProto* FindDojangChapter(uint32_t id) const {
    for (const DojangChapterProto& chapter : dojang_chapters_) {
      if (chapter.id == id) return &chapter;
    }
    return nullptr;
  }
  // `xml/dojangchapter` root `unlockchapterid` (1006 = 普通第6章): the normal
  // chapter that has to be cleared before the first 道馆 opens. 0 = no gate.
  [[nodiscard]] uint32_t dojang_unlock_chapter() const { return dojang_unlock_chapter_; }
  // `xml/allbuy` rows, keyed by `id`. The dojang's buy-attempts dialog uses 1.
  [[nodiscard]] const BuyChanceProto* FindBuyChance(uint32_t id) const {
    const auto it = buy_chances_.find(id);
    return it == buy_chances_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] const std::vector<StageProto>& stages() const { return stages_; }
  // Diamond price of the N-th energy refill, from role_buyenergy's
  // <energybuy times="N" gold="P"/> rows. Zero when the table ran out.
  [[nodiscard]] uint32_t EnergyBuyPrice(uint16_t times) const {
    return times < energy_buy_prices_.size() ? energy_buy_prices_[times] : 0;
  }
  [[nodiscard]] size_t energy_buy_prices() const { return energy_buy_prices_.size(); }
  // 招财 (xml/role_buyenergy `<coinbug times="N" gold="P"/>`): diamond price of
  // the N-th coin purchase of the day, and the role_vip_config `coinbuymax`
  // allowance per VIP level.
  [[nodiscard]] uint32_t CoinBuyPrice(uint32_t times) const {
    return times < coin_buy_prices_.size() ? coin_buy_prices_[times] : 0;
  }
  [[nodiscard]] uint32_t CoinBuyMax(uint8_t vip_level) const {
    return vip_level < vip_coin_buy_max_.size() ? vip_coin_buy_max_[vip_level] : 0;
  }
  [[nodiscard]] const ActivityItemProto* FindActivityItem(uint32_t type) const {
    for (const ActivityItemProto& row : activity_items_) {
      if (row.type == type) return &row;
    }
    return nullptr;
  }
  [[nodiscard]] size_t ger_count() const { return gers_.size(); }

  // 图鉴收藏 (`cs_gather_manual_info` 0x2D59 / `cs_gather_manual_info_for_tag`
  // 0x2D54). `pokedex_forms()` is the whole xml/description/pokedex table in
  // table order; `PokedexFormsOfGer` is the shapecount list of one spirit (1..4)
  // and `PokedexGersOfArea` the distinct spirit ids of one tab (1..5), both in
  // table order. `PokedexAllGers` is the same set across all five areas (104) and
  // is what the panel's shared progress denominator means.
  [[nodiscard]] const std::vector<PokedexFormProto>& pokedex_forms() const {
    return pokedex_forms_;
  }
  [[nodiscard]] const std::vector<uint8_t>& PokedexFormsOfGer(uint16_t ger_id) const {
    static const std::vector<uint8_t> kEmpty;
    const auto it = pokedex_forms_by_ger_.find(ger_id);
    return it == pokedex_forms_by_ger_.end() ? kEmpty : it->second;
  }
  [[nodiscard]] const std::vector<uint16_t>& PokedexGersOfArea(uint8_t area) const {
    static const std::vector<uint16_t> kEmpty;
    const auto it = pokedex_area_gers_.find(area);
    return it == pokedex_area_gers_.end() ? kEmpty : it->second;
  }
  [[nodiscard]] const std::vector<uint16_t>& PokedexAllGers() const {
    return pokedex_all_gers_;
  }
  // Tab of one spirit type id (0 when the id is not in the table) and of one
  // 闪光 type id (`gerlight`). A role's spirits are matched against both, which
  // is how the boxes count what the role owns.
  [[nodiscard]] uint8_t PokedexAreaOfGer(uint16_t ger_id) const {
    const auto it = pokedex_area_of_ger_.find(ger_id);
    return it == pokedex_area_of_ger_.end() ? 0 : it->second;
  }
  [[nodiscard]] uint8_t PokedexAreaOfLight(uint16_t light_id) const {
    const auto it = pokedex_area_of_light_.find(light_id);
    return it == pokedex_area_of_light_.end() ? 0 : it->second;
  }
  // 图鉴宝箱 (`xml/pokedex_reward`, 12 rows). nullptr for an unknown id, which is
  // what makes 0x2D5B answer "unknown box" instead of paying an arbitrary row.
  [[nodiscard]] const PokedexRewardProto* FindPokedexReward(uint32_t reward_id) const {
    const auto it = pokedex_reward_index_.find(reward_id);
    return it == pokedex_reward_index_.end() ? nullptr : &pokedex_rewards_[it->second];
  }
  [[nodiscard]] const std::vector<PokedexRewardProto>& pokedex_rewards() const {
    return pokedex_rewards_;
  }
  // xml/ger_handbook_task: 宝典's collect tasks, not part of the 图鉴 frame.
  [[nodiscard]] const std::vector<HandbookTaskProto>& handbook_tasks() const {
    return handbook_tasks_;
  }
  // xml/ger_handbook rows of one tab (label_id 1..8) in table order.
  [[nodiscard]] const std::vector<const HandbookRowProto*>& HandbookRowsOfLabel(
      uint8_t label_id) const {
    static const std::vector<const HandbookRowProto*> kEmpty;
    const auto it = handbook_rows_by_label_.find(label_id);
    return it == handbook_rows_by_label_.end() ? kEmpty : it->second;
  }
  // Every xml/ger_handbook row (797), in table order. This is the denominator of
  // the 限时图册 progress (sc_gerBook_timeLimitRank row+0x2e), the same "N/M" the
  // tabs render per label.
  [[nodiscard]] const std::vector<HandbookRowProto>& handbook_rows() const {
    return handbook_rows_;
  }
  // `xml/role_head_frame` ids in table order (1..117). 0x2d51 kind 5 hands these
  // to TK_DataShowPic +0x60, where PM_ChangeHead's 头像框 page draws them.
  [[nodiscard]] const std::vector<uint32_t>& role_head_frames() const {
    return role_head_frames_;
  }
  // The 形态 step a spirit's base form sits on: 0 for most spirits, but the
  // 闪光/Mega lines start their own ladder. 0 when the table has no (ger_id, 0)
  // row at all.
  [[nodiscard]] const HandbookRowProto* FindHandbookBaseRow(uint16_t ger_id) const {
    const auto it = handbook_base_rows_.find(ger_id);
    return it == handbook_base_rows_.end() ? nullptr : it->second;
  }
  // 闪光能力 ladder of one 系别 (`general.enchantType` 1..8), ordered by level. The
  // frame's rows are keyed by this id, so the department must match the table's.
  [[nodiscard]] const std::vector<const HandbookFlashRowProto*>& HandbookFlashRowsOf(
      uint8_t department_id) const {
    static const std::vector<const HandbookFlashRowProto*> kEmpty;
    const auto it = flash_rows_by_department_.find(department_id);
    return it == flash_rows_by_department_.end() ? kEmpty : it->second;
  }
  // 家园 buildings (xml/buildings_up_level): how many levels the table gives one
  // *local* build type (713/805/716/804/801/109/103/708). The client draws one
  // icon per level, so this is the ceiling the server must respect; 0 means the
  // table has no such building.
  [[nodiscard]] const std::vector<HomeMachineProto>& home_machines() const {
    return home_machines_;
  }
  [[nodiscard]] const std::vector<HomeStateProto>& home_states() const {
    return home_states_;
  }
  [[nodiscard]] const HomeStateProto* FindHomeState(uint8_t state) const {
    const auto it = home_state_index_.find(state);
    return it == home_state_index_.end() ? nullptr : &home_states_[it->second];
  }
  [[nodiscard]] const std::vector<HomeCirrusProto>& home_cirrus() const {
    return home_cirrus_;
  }
  [[nodiscard]] const HomeCirrusProto* FindHomeCirrus(uint32_t pos) const {
    const auto it = home_cirrus_index_.find(pos);
    return it == home_cirrus_index_.end() ? nullptr : &home_cirrus_[it->second];
  }
  [[nodiscard]] const std::vector<GerComposeProto>& ger_composes() const {
    return ger_composes_;
  }
  [[nodiscard]] const GerComposeProto* FindGerCompose(uint16_t cost_type_id) const {
    const auto it = ger_compose_index_.find(cost_type_id);
    return it == ger_compose_index_.end() ? nullptr : &ger_composes_[it->second];
  }
  [[nodiscard]] const HomeSeedProto* FindHomeSeed(uint32_t item_id) const {
    const auto it = home_seed_index_.find(item_id);
    return it == home_seed_index_.end() ? nullptr : &it->second;
  }
  // The product row for a player level: the highest row at or below it. xml/homeland
  // starts its ladder at level 25, so a role below that pays the first row instead
  // of nothing (the table's own `HomeLand level="25"` is the level the feature
  // opens at).
  [[nodiscard]] const HomeProductProto* HomeProductAt(uint16_t level) const {
    if (home_products_.empty()) return nullptr;
    const HomeProductProto* best = &home_products_.front();
    for (const HomeProductProto& row : home_products_) {
      if (row.level <= level) best = &row;
    }
    return best;
  }
  [[nodiscard]] uint8_t HomeBuildMaxLevel(uint32_t local_type) const {
    const auto it = home_build_max_level_.find(local_type);
    return it == home_build_max_level_.end() ? 0 : it->second;
  }
  // 龙穴 islands (xml/item/dragonmine) the wire can address: natures 1..20, in
  // table order. See DragonIslandProto for why the NPC rows are dropped.
  [[nodiscard]] const std::vector<DragonIslandProto>& dragon_islands() const {
    return dragon_islands_;
  }
  // 龙穴 reward boxes (xml/item/dragonBox) in table order; the info frame lists
  // the first three (PM_LayerDragonReward::setData @0x1591838 draws `i < 3`).
  [[nodiscard]] const std::vector<DragonBoxProto>& dragon_boxes() const {
    return dragon_boxes_;
  }
  // 飞机 mines (xml/mineresource) in table order, and the lookup the attack
  // command uses to decide whether a targetID names a real mine.
  [[nodiscard]] const std::vector<KarosMineProto>& karos_mines() const {
    return karos_mines_;
  }
  [[nodiscard]] const KarosMineProto* FindKarosMine(uint8_t mine_id) const {
    const auto it = karos_mine_index_.find(mine_id);
    return it == karos_mine_index_.end() ? nullptr : &it->second;
  }
  // 飞机技能模板 (xml/airplane_skill/airplane_skill) and 飞机模板
  // (xml/item/megaaircraft), both keyed by their table id.
  [[nodiscard]] const std::vector<AirplaneSkillProto>& airplane_skills() const {
    return airplane_skills_;
  }
  [[nodiscard]] const AirplaneSkillProto* FindAirplaneSkill(uint16_t skill_id) const {
    const auto it = airplane_skill_index_.find(skill_id);
    return it == airplane_skill_index_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] const std::vector<MegaAircraftProto>& mega_aircraft() const {
    return mega_aircraft_;
  }
  [[nodiscard]] const MegaAircraftProto* FindMegaAircraft(uint16_t aircraft_id) const {
    const auto it = mega_aircraft_index_.find(aircraft_id);
    return it == mega_aircraft_index_.end() ? nullptr : &it->second;
  }
  // 飞机装配/外观 (xml/airport_nature, plane_equip_sign, plane_equip_combine).
  [[nodiscard]] const std::vector<AirportNatureProto>& airport_natures() const {
    return airport_natures_;
  }
  [[nodiscard]] const AirportNatureProto* FindAirportNature(uint16_t id) const {
    const auto it = airport_nature_index_.find(id);
    return it == airport_nature_index_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] const std::vector<PlaneEquipSignProto>& plane_equip_signs() const {
    return plane_equip_signs_;
  }
  [[nodiscard]] const PlaneEquipSignProto* FindPlaneEquipSign(uint16_t plane_id) const {
    const auto it = plane_equip_sign_index_.find(plane_id);
    return it == plane_equip_sign_index_.end() ? nullptr : &it->second;
  }
  [[nodiscard]] const std::vector<PlaneEquipCombineProto>& plane_equip_combines() const {
    return plane_equip_combines_;
  }
  [[nodiscard]] const PlaneEquipCombineProto* FindPlaneEquipCombine(uint32_t item_id) const {
    const auto it = plane_equip_combine_index_.find(item_id);
    return it == plane_equip_combine_index_.end() ? nullptr : &it->second;
  }

  // 资质 (精灵资质, cs_ger_intelligence_up_preview 0x2902 / cs_ger_up_intelligence
  // 0x2900). `FindGerIntelligenceLevel` is 1-based like the table; a missing
  // level (0 or above 85) returns nullptr, which makes the client's
  // PM_GerIntelligenceManager::getGerIntelligenceDataByLevel bail out early.
  [[nodiscard]] const GerIntelligenceLevelProto* FindGerIntelligenceLevel(uint8_t level) const {
    if (level == 0 || level > intelligence_levels_.size()) return nullptr;
    return &intelligence_levels_[level - 1];
  }
  // Highest level whose cumulative threshold `exp` reaches; 1 when even the first
  // row is above it, clamped to the last row.
  [[nodiscard]] uint8_t GerIntelligenceLevelForExp(uint64_t exp) const;
  // `attr_addition` (万分比) of one level; 0 for an unknown level.
  [[nodiscard]] uint32_t GerIntelligenceAttr(uint8_t level) const {
    const GerIntelligenceLevelProto* row = FindGerIntelligenceLevel(level);
    return row == nullptr ? 0 : row->attr_addition;
  }
  // `xml/ger_intelligence/ger_intelligence_item` `exp_addition` of an item id:
  // the 资质 exp item that goes into the panel's second slot (20327 = 5000,
  // 20328 = 10000). 0 when the item is not one of them.
  [[nodiscard]] uint32_t GerIntelligenceItemExp(uint32_t item_id) const {
    const auto it = intelligence_item_exp_.find(item_id);
    return it == intelligence_item_exp_.end() ? 0 : it->second;
  }
  [[nodiscard]] size_t ger_intelligence_levels() const { return intelligence_levels_.size(); }

  // First N stages, ordered by their table order, for the initial progression.
  [[nodiscard]] const StageProto* StageByIndex(size_t index) const;

 private:
  std::unordered_map<uint32_t, GerProto> gers_;
  std::unordered_map<uint16_t, SkillProto> skills_;
  // basename of every general row's gercard/gercard2/3/4/gerchangecard* ->
  // type id. Built while parsing `xml/general` so the dojang table can name its
  // 馆长 by picture instead of by a numeric column it does not have.
  std::unordered_map<std::string, uint32_t> ger_card_index_;
  std::vector<StageProto> stages_;
  std::unordered_map<uint32_t, size_t> stage_index_;
  std::vector<DungeonProto> dungeons_;
  std::unordered_map<uint32_t, size_t> dungeon_index_;
  std::unordered_map<uint32_t, std::vector<uint32_t>> chapter_dungeons_;
  std::vector<SpecialDungeonProto> special_dungeons_;
  std::unordered_map<uint32_t, size_t> special_dungeon_index_;
  std::vector<BountyBossProto> bounty_bosses_;
  std::unordered_map<uint32_t, size_t> bounty_boss_index_;
  std::unordered_map<uint32_t, BountyRewardProto> bounty_rewards_;
  std::vector<DojangChapterProto> dojang_chapters_;
  uint32_t dojang_unlock_chapter_ = 0;
  std::unordered_map<uint32_t, BuyChanceProto> buy_chances_;
  std::vector<ShopProto> shops_;
  std::unordered_map<uint32_t, size_t> shop_index_;
  std::unordered_map<uint32_t, ShopGoodsProto> shop_goods_;
  std::unordered_set<uint32_t> sale_item_ids_;
  std::unordered_map<uint32_t, ShopBoxProto> shop_boxes_;
  std::unordered_map<uint32_t, ItemProto> items_;
  std::unordered_map<uint16_t, std::vector<uint32_t>> items_by_type_;
  std::unordered_map<uint32_t, uint32_t> ger_skins_;
  std::unordered_map<uint32_t, uint32_t> ger_type_remap_834_;
  // `xml/diamond_choose` (`equip`, `diamond1`): Alpha equipment type -> the
  // chip type it accepts (125->131, 128->132, 126->133, 127->134, 129->135,
  // 130->136).
  std::unordered_map<uint16_t, uint16_t> alpha_diamond_choose_;
  std::vector<AlphaDiamondQualityProto> alpha_diamond_qualities_;
  std::unordered_map<uint16_t, uint32_t> alpha_rank_rates_;
  std::unordered_map<uint32_t, uint32_t> alpha_scroll_rates_;
  std::vector<AlphaSoulProto> alpha_souls_;
  std::unordered_map<uint16_t, size_t> alpha_soul_index_;
  std::unordered_map<uint32_t, SkillStoneProto> skill_stones_;
  std::array<std::unordered_map<uint16_t, ExclusiveEquipLevelProto>, 8>
      exclusive_equip_levels_;
  std::array<uint16_t, 8> exclusive_equip_max_levels_{};
  uint32_t exclusive_equip_cost_item_ = 34100;
  uint32_t exclusive_equip_add_exp_ = 10;
  uint32_t z_equip_refine_cost_item_ = 20134;
  uint32_t z_equip_refine_cost_num_ = 5;
  uint32_t formation_equip_refine_cost_item_ = 20325;
  uint32_t formation_equip_refine_cost_num_ = 5;
  std::vector<FormationEquipSlotProto> formation_equip_slots_;
  std::unordered_map<uint32_t, size_t> formation_equip_slot_index_;
  std::unordered_map<uint32_t, FormationEquipAttrPoolProto>
      formation_equip_pools_;
  // M41 reinforce tables, indexed by the client's level/star/type keys.
  std::unordered_map<uint16_t, uint32_t> enhance_level_costs_;
  std::unordered_map<uint16_t, uint32_t> enhance_level_costs_pink_;
  std::unordered_map<uint16_t, uint32_t> enhance_trainer_level_costs_;
  std::unordered_map<uint16_t, uint32_t> enhance_pink_trainer_level_costs_;
  std::unordered_map<uint16_t, uint32_t> accelerate_consume_costs_;
  std::unordered_map<uint16_t, uint32_t> accelerate_consume_pink_costs_;
  std::unordered_map<uint16_t, uint16_t> item_type_enhance_ratios_;
  std::unordered_map<uint8_t, uint16_t> enhance_star_ratios_;
  std::unordered_map<uint32_t, uint16_t> bg_speed_equip_level_rates_;
  std::unordered_map<uint32_t, uint32_t> bg_speed_equip_rank_rates_;
  std::unordered_set<uint32_t> pink_equips_;
  std::array<std::vector<PinkRankLevelProto>, 6> pink_rank_levels_;
  std::unordered_map<uint32_t, uint32_t> pink_equip_rank_costs_;
  std::unordered_map<uint32_t, uint32_t> pink_stone_rank_costs_;
  std::unordered_map<uint32_t, uint32_t> pink_trainer_rank_costs_;
  std::unordered_map<uint32_t, std::unordered_map<uint32_t, uint32_t>>
      pink_blackgold_rank_costs_;
  std::unordered_map<uint8_t, EnchantConsumeProto> enchant_consumes_;
  std::unordered_map<uint32_t, uint16_t> pink_equip_starup_table_;
  std::unordered_map<uint32_t, PinkUpStarCostProto> pink_equip_starup_costs_;
  // M41 up-rank tables, indexed [star 1..7][quality 0..10].
  std::array<std::array<uint32_t, 11>, 8> item_rank_costs_{};
  std::array<std::array<uint32_t, 11>, 8> trainer_rank_costs_{};
  std::array<std::array<uint32_t, 11>, 8> accelerate_rank_costs_{};
  std::unordered_map<uint32_t, ForgeRecipeProto> forge_recipes_;
  std::vector<StoneEnhanceCostProto> stone_costs_;
  std::vector<StoneEnhanceCostProto> stone_essence_costs_;
  std::vector<StoneExpProto> stone_exp_;
  std::vector<StoneExpProto> stone_essence_exp_;
  std::array<uint16_t, 9> treasure_exp_{};
  std::array<uint16_t, 9> treasure_exp5_{};
  std::unordered_map<uint32_t, LegendaryTransformProto>
      legendary_transforms_;
  std::unordered_map<uint32_t, std::vector<PerfectEnhanceStepProto>>
      perfect_enhance_steps_;
  std::unordered_map<uint32_t, std::vector<PerfectLegendStepProto>>
      perfect_legend_steps_;
  std::unordered_map<uint16_t, std::vector<LegendaryConsumeProto>>
      legendary_consumes_;
  std::unordered_map<uint32_t, DecomposeBookProto> decompose_book_;
  std::array<std::array<double, 8>, 5> equip_decompose_exp_{};
  std::vector<uint32_t> decompose_grade_thresholds_;
  std::unordered_map<uint16_t, std::array<GerSecondRankCostProto, 8>>
      ger_second_rank_costs_;
  std::unordered_map<uint16_t, GerRankGodCostProto> ger_rank_god_costs_;
  std::unordered_map<uint16_t, GerRankCostProto> ger_rank_costs_;
  std::unordered_map<uint32_t, GerSuperRankCostProto> super_ger_rank_costs_;
  std::unordered_map<uint16_t, GerCrystalProto> ger_crystals_;
  std::vector<SoulEquipBookProto> soul_equip_books_;
  std::unordered_map<uint8_t, std::vector<uint32_t>>
      soul_equip_books_by_type_;
  std::vector<BroodProductProto> brood_products_;
  std::unordered_map<uint16_t, BroodEggProto> brood_eggs_;
  std::vector<BalanceTrainerGerProto> balance_trainer_gers_;
  std::unordered_map<uint32_t, size_t> balance_trainer_ger_index_;
  std::array<std::vector<BalanceTrainerLevelProto>, 6>
      balance_trainer_levels_;
  std::unordered_map<uint16_t, std::vector<uint32_t>> balance_material_exp_;
  std::vector<uint32_t> balance_breakthrough_items_;
  std::vector<PetRaiseGerProto> pet_raise_gers_;
  std::unordered_map<uint16_t, size_t> pet_raise_ger_index_;
  std::vector<uint16_t> pet_raise_base_gers_;
  std::vector<uint32_t> pet_raise_level_exp_;
  uint16_t pet_raise_max_level_ = 0;
  std::vector<PetRaiseMapProto> pet_raise_maps_;
  std::vector<PetRaiseEatProto> pet_raise_eats_;
  std::unordered_map<uint32_t, size_t> pet_raise_eat_index_;
  std::vector<PetRaiseUprankProto> pet_raise_upranks_;
  std::unordered_map<uint16_t, size_t> pet_raise_uprank_index_;
  std::vector<PetRaiseEffectProto> pet_raise_effects_;
  std::unordered_map<uint16_t, size_t> pet_raise_effect_index_;
  std::vector<PetRaiseGroundProto> pet_raise_grounds_;
  std::unordered_map<uint8_t, size_t> pet_raise_ground_index_;
  std::vector<PetRaiseRewardProto> pet_raise_rewards_;
  std::vector<PetRaiseRewardProto> pet_raise_rank_rewards_;
  std::vector<SpecialTrainingRoomProto> special_training_rooms_;
  std::unordered_set<uint32_t> special_training_instructors_;
  std::vector<DoubleBattleRankProto> double_battle_ranks_;
  std::unordered_map<uint16_t, std::unordered_map<uint16_t, uint8_t>>
      super_ger_rank_trees_;
  std::unordered_map<uint16_t, uint16_t> super_ger_rank_bases_;
  std::unordered_map<uint32_t, GerProto> super_gers_;
  std::unordered_map<uint32_t, GerProto> mirage_gers_;
  std::vector<CombineRecipeProto> combine_recipes_;
  std::unordered_map<uint16_t, size_t> combine_recipe_index_;
  std::vector<RandomCombineCostProto> random_combine_costs_;
  std::unordered_map<uint16_t, uint32_t> random_combine_cost_index_;
  std::vector<CombineMegaProto> combine_megas_;
  std::unordered_map<uint16_t, const CombineMegaProto*> mega_by_base_;
  std::unordered_map<uint16_t, const CombineMegaProto*> mega_by_result_;
  std::vector<MirrorRangeProto> mirror_ranges_;
  std::vector<AlphaGerComposeProto> alpha_ger_composes_;
  std::unordered_map<uint32_t, uint64_t> enormous_exp_by_level_;
  std::unordered_map<uint32_t, EnormousMaterialProto>
      enormous_materials_by_item_;
  uint32_t enormous_max_level_ = 150;
  std::unordered_map<uint16_t, TrainerZEquipComposeProto> trainer_z_compose_index_;
  std::unordered_map<uint16_t, TrainerZEquipComposeProto> trainer_z_compose_by_need_;
  std::vector<ZEquipUpgradeProto> z_equip_upgrades_;
  std::unordered_map<uint32_t, size_t> z_equip_upgrade_index_;
  uint16_t compose_target_type_id_ = 0;
  uint32_t compose_use_item_id_ = 0;
  uint32_t compose_use_item_num_ = 0;
  std::array<uint16_t, 4> compose_ger_need_levels_{};
  std::unordered_map<uint32_t, std::vector<RewardEntry>> daily_rewards_;
  std::unordered_map<uint32_t, std::vector<RewardEntry>> title_rewards_;
  std::unordered_map<uint8_t, DailySignProto> daily_signs_;
  std::vector<RewardEntry> daily_sign_seven_;
  std::unordered_map<uint8_t, DailySignMonthProto> daily_sign_months_;
  std::vector<DailyLotteryLevelProto> daily_lottery_levels_;
  std::unordered_map<uint8_t, size_t> daily_lottery_level_index_;
  std::vector<uint32_t> ticket_spirits_;
  uint32_t daily_lottery_min_bet_ = 0;
  uint32_t daily_lottery_max_bet_ = 1000;
  double daily_lottery_ctod_ = 9.0;
  double daily_lottery_dtoc_ = 0.1;
  std::vector<TaskProto> tasks_;
  std::unordered_map<uint32_t, size_t> task_index_;
  std::unordered_map<uint8_t, std::vector<uint32_t>> task_types_;
  std::vector<MainTaskProto> main_tasks_;
  std::unordered_map<uint32_t, size_t> main_task_index_;
  std::vector<PokedexFormProto> pokedex_forms_;
  // ger id -> its shapecount values in table order.
  std::unordered_map<uint16_t, std::vector<uint8_t>> pokedex_forms_by_ger_;
  // area (1..5) -> distinct ger ids in table order.
  std::unordered_map<uint8_t, std::vector<uint16_t>> pokedex_area_gers_;
  // All five areas merged: 104 distinct spirit ids in table order.
  std::vector<uint16_t> pokedex_all_gers_;
  std::unordered_map<uint16_t, uint8_t> pokedex_area_of_ger_;
  std::unordered_map<uint16_t, uint8_t> pokedex_area_of_light_;
  std::vector<PokedexRewardProto> pokedex_rewards_;
  std::unordered_map<uint32_t, size_t> pokedex_reward_index_;
  std::vector<HandbookTaskProto> handbook_tasks_;
  std::vector<HandbookRowProto> handbook_rows_;
  std::vector<HandbookFlashRowProto> handbook_flash_rows_;
  std::vector<uint32_t> role_head_frames_;
  std::unordered_map<uint32_t, uint8_t> home_build_max_level_;
  std::vector<HomeStateProto> home_states_;
  std::unordered_map<uint32_t, size_t> home_state_index_;
  std::vector<HomeCirrusProto> home_cirrus_;
  std::unordered_map<uint32_t, size_t> home_cirrus_index_;
  std::vector<HomeMachineProto> home_machines_;
  std::unordered_map<uint32_t, HomeSeedProto> home_seed_index_;
  std::vector<HomeProductProto> home_products_;
  std::vector<GerComposeProto> ger_composes_;
  std::unordered_map<uint16_t, size_t> ger_compose_index_;
  std::vector<DragonIslandProto> dragon_islands_;
  std::vector<DragonBoxProto> dragon_boxes_;
  std::vector<KarosMineProto> karos_mines_;
  std::unordered_map<uint8_t, KarosMineProto> karos_mine_index_;
  std::vector<AirplaneSkillProto> airplane_skills_;
  std::unordered_map<uint16_t, AirplaneSkillProto> airplane_skill_index_;
  std::vector<MegaAircraftProto> mega_aircraft_;
  std::unordered_map<uint16_t, MegaAircraftProto> mega_aircraft_index_;
  std::vector<AirportNatureProto> airport_natures_;
  std::unordered_map<uint16_t, AirportNatureProto> airport_nature_index_;
  std::vector<PlaneEquipSignProto> plane_equip_signs_;
  std::unordered_map<uint16_t, PlaneEquipSignProto> plane_equip_sign_index_;
  std::vector<PlaneEquipCombineProto> plane_equip_combines_;
  std::unordered_map<uint32_t, PlaneEquipCombineProto> plane_equip_combine_index_;
  std::unordered_map<uint8_t, std::vector<const HandbookFlashRowProto*>>
      flash_rows_by_department_;
  std::unordered_map<uint8_t, std::vector<const HandbookRowProto*>> handbook_rows_by_label_;
  // (ger_id, rank 0) -> row: the form every owned spirit of this server counts
  // as, and therefore the row that decides its tab and its 图册 id.
  std::unordered_map<uint16_t, const HandbookRowProto*> handbook_base_rows_;
  std::unordered_map<uint32_t, ChapterRewardProto> chapter_rewards_;
  std::vector<uint32_t> energy_buy_prices_;
  std::vector<uint32_t> coin_buy_prices_;
  std::vector<uint32_t> vip_coin_buy_max_;
  std::vector<ActivityItemProto> activity_items_;
  // index = level - 1, so [0] is level 1.
  std::vector<GerIntelligenceLevelProto> intelligence_levels_;
  std::unordered_map<uint32_t, uint32_t> intelligence_item_exp_;
  std::vector<AwakeSkillProto> awake_skills_;
  std::unordered_map<uint16_t, size_t> awake_skill_index_;
  std::array<AwakeUnlockProto, 3> awake_unlocks_{};
  std::array<std::array<AwakeLevelConsumeProto, 6>, 3> awake_consumes_{};
  std::array<ResetAwakeLevelProto, 6> reset_awake_consumes_{};
  std::unordered_set<uint16_t> mega_ger_ids_;
  std::vector<TalentProto> talents_;
  std::unordered_map<uint32_t, size_t> talent_index_;
  std::vector<TalentPointProto> talent_points_;
  std::unordered_map<uint32_t, size_t> talent_point_index_;
  std::vector<TrainerCareerProto> trainer_careers_;
  std::vector<TrainerSkillProto> trainer_skills_;
  std::vector<TrainerSpecialSkillProto> trainer_special_skills_;
  std::unordered_map<uint16_t, size_t> trainer_special_skill_index_;
  std::vector<TrainerSpecialCharacterProto> trainer_special_characters_;
  std::unordered_map<uint16_t, size_t> trainer_special_character_index_;
  std::vector<ZSkillProto> z_skills_;
  std::unordered_map<uint16_t, size_t> z_skill_row_index_;
  std::unordered_map<uint32_t, size_t> z_skill_level_index_;
  std::vector<ZEquipProto> z_equips_;
  std::unordered_map<uint32_t, size_t> z_equip_index_;
  std::unordered_map<uint32_t, size_t> z_equip_skill_level_index_;
  std::vector<MedalHandbookProto> medal_handbooks_;
  std::unordered_map<uint32_t, size_t> medal_handbook_index_;
  std::unordered_map<uint64_t, size_t> medal_handbook_item_index_;
  std::vector<MedalSkillProto> medal_skills_;
  std::unordered_map<uint16_t, size_t> medal_skill_index_;
  std::unordered_map<uint16_t, size_t> medal_skill_row_index_;
  std::vector<MedalCombinationProto> medal_combinations_;
  std::unordered_map<uint16_t, size_t> medal_combination_index_;
};

}  // namespace pkq

#endif  // PKQ_CATALOG_HPP_
