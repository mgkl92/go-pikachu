// Domain model for the MVP vertical slice: account, role, spirits, items.
#ifndef PKQ_DOMAIN_HPP_
#define PKQ_DOMAIN_HPP_

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace pkq {

// A spirit owned by a role. `type_id` indexes the client's `general` table.
struct Ger {
  int64_t id = 0;
  uint32_t type_id = 0;
  uint8_t star = 0;
  uint16_t level = 1;
  uint32_t exp = 0;
  // 资质 (aptitude): `intelligence_lv` is a 1-based row of
  // xml/ger_intelligence/ger_intelligence_level and `intelligence_exp` is the
  // cumulative exp behind it (GerData+0x1a8 / +0x1b0 on the wire). The client
  // looks the level up in that table and bails out on an unknown level, so the
  // value is never allowed to drop to 0.
  uint8_t intelligence_lv = 1;
  uint64_t intelligence_exp = 0;
  // 觉醒槽 (M46f phase 2, schema v54): five wire slots (AwakeSkill slots
  // 1..5). awake_skill_ids is the active skill of each slot (0 = locked/empty)
  // and reset_awake_skill_ids holds the unpicked candidates of a paid recast.
  // Both are persisted as text on the `ger` row.
  std::array<uint16_t, 5> awake_skill_ids{};
  std::array<std::vector<uint16_t>, 5> reset_awake_skill_ids;
  // 巨化 (M41 slice 30, schema v72): GerData+0x1b8 enormousExp,
  // +0x1c0 enormousLevel and +0x1c4 enormousSkin. Only 8-star super spirits
  // level it up, but the three wire fields ride on every copyAlphaData row.
  uint64_t enormous_exp = 0;
  uint32_t enormous_level = 0;
  uint8_t enormous_skin = 0;
  // 精灵皮肤 (M54 A2 切片 14, schema v82): selected skin id
  // (GerData+0x1a4, 0 = default skin). Ownership is role-wide in
  // Role::owned_ger_skins.
  uint32_t skin_id = 0;
};

struct ItemStack {
  uint32_t item_id = 0;
  uint32_t count = 0;
};

// Per-spirit crystal progression (cs_crystal_* 0x5335/0x5337/0x533a, table
// `ger_crystal`, schema v76). A missing row is rank 1 / level 1 / 0 exp.
// Per (ger_type, position_id) 协调训练师 progress (schema v79,
// role_balance_trainer). Level 0 / exp 0 is the implicit default with no row.
struct BalanceTrainerPartState {
  uint32_t level = 0;
  uint32_t exp = 0;

  bool operator==(const BalanceTrainerPartState& other) const {
    return level == other.level && exp == other.exp;
  }
};

// 精灵养成 (PM_RaiseManager, M54 A2 切片 12, schema v80): one owned raise pet
// (pet kMaxPetRaiseScenePets per scene, 4 scenes) and the per-scene adventure /
// evolution state. `attrs[0..4]` are the client's attribute map keys 1..5:
// 力量 / 智力 / 敏捷 / 体质 / 速度. `growth` is the cumulative exp on the
// pet_ger_exp curve; `level` is cached from it.
inline constexpr size_t kPetRaiseSceneCount = 4;
inline constexpr size_t kPetRaiseScenePets = 4;
inline constexpr uint16_t kPetRaiseMaxPets = 80;

struct PetRaisePetState {
  uint16_t uid = 0;
  uint16_t ger_id = 0;
  uint16_t level = 1;
  uint32_t growth = 0;
  uint16_t satiety = 0;
  uint32_t satiety_end = 0;
  uint32_t feed_count = 0;
  uint8_t quality = 1;
  uint32_t obtained_at = 0;
  std::array<uint64_t, 5> attrs{};
  // 1..4 while placed in a scene slot; 0 means owned collection only (after an
  // end-reward cycle reset).
  uint8_t scene_id = 0;
  uint8_t scene_slot = 0;
};

struct PetRaiseSceneState {
  uint8_t unlocked = 0;
  uint8_t status = 1;
  uint8_t adv_status = 1;
  uint16_t adv_map = 0;
  uint16_t adv_pet_uid = 0;
  uint32_t adv_end = 0;
  uint16_t adv_cost = 0;
  uint8_t adv_free = 1;
};

// 队伍标签/图标 (PM_NewTeamManager cs_ger_set_icon/buy_tag/set_tag/change_tag/
// saved_tag 0x28C0..0x28CF, M54 A2 切片 13, schema v81). Ten preset slots 0..9;
// `max_tag` counts the unlocked slots (0..10) and `now_tag` is the active one.
// A saved tag snapshot mirrors PM_Ger_Tag_Del: fielded gers (pos 1..8) and
// lieutenants with their PM_Ger_Save_Del item lists (equipment + medals) and
// skill-diamond lists, plus the selected formation type.
inline constexpr size_t kTeamTagSlotCount = 10;

struct TeamTagItem {
  uint8_t pos = 0;
  uint64_t uid = 0;
};

struct TeamTagMember {
  uint8_t pos = 0;       // fielded slot 1..8 (main) or lieutenant slot 1..128
  uint64_t ger_uid = 0;
  std::vector<TeamTagItem> items;     // equipment/medal uids
  std::vector<TeamTagItem> diamonds;  // skill diamond ids/positions
};

struct TeamTagSnapshot {
  bool saved = false;
  uint8_t formation_type = 0;
  std::vector<TeamTagMember> members;
  std::vector<TeamTagMember> lieutenants;
};

struct GerCrystalState {
  uint8_t rank = 1;
  uint16_t level = 1;
  uint64_t level_exp = 0;
  uint64_t rank_exp = 0;

  [[nodiscard]] bool IsDefault() const {
    return rank == 1 && level == 1 && level_exp == 0 && rank_exp == 0;
  }
  bool operator==(const GerCrystalState& other) const {
    return rank == other.rank && level == other.level &&
           level_exp == other.level_exp && rank_exp == other.rank_exp;
  }
};

// 奖章 (M46g, schema v55). Each owned medal is one instance (`id` is the wire
// uid) of an item id 43001..43030 in one of the three handbook kinds (0 normal,
// 1 alpha, 2 shadow). `slot` is the 0..7 wear slot while `ger_id != 0`; an
// unworn medal has ger_id == 0. `attr_value` is the rolled instance value
// stored in the handbook row's [min, max] range (already in basis points when
// the row has medal_percent == 1).
struct Medal {
  int64_t id = 0;
  uint32_t item_id = 0;
  uint8_t kind = 0;
  uint8_t slot = 0;
  int64_t ger_id = 0;
  uint32_t attr_value = 0;
  uint8_t level = 1;
};

// 装备槽 (M41, schema v52 table `item_equip`). The MVP bag uses itemID as the
// item uid, so one row per owned item id stores which spirit (or trainer 1000)
// and slot position carry it. `pos` is the client's ItemData+0x48 equipment
// position: 1..65 on a spirit, or one of the trainer slots (111..114,
// 121..126, 131..142) when ger_id is 1000.
// 天赋树 (M46i, schema v56): one unlocked point frontier per roletalent tree
// plus the server-side cooldown deadline. `now_active` is the highest studied
// point index (0 = untouched); the point rows carry the cumulative effect.
struct TalentState {
  uint16_t now_active = 0;
  int64_t cooldown_until = 0;
};

// 训练师专精 (M46i, schema v57): mirrors PM_TrainerData's two wire fields.
// `trainer_id` is the u32 returned by sc_trSpecial_info (+0xd8) and
// `trainer_special_id` is the u16 specialization (+0xdc): 0 = none, otherwise
// 1001..1004 = trid 1..4 (water/flying, fire/psychic, grass/rock,
// electric/fighting).  The client also treats 1000+selection as the field it
// sends back in cs_trSpecial_select.
inline constexpr uint16_t kTrainerSpecialMin = 1001;
inline constexpr uint16_t kTrainerSpecialMax = 1004;
inline bool IsValidTrainerSpecialId(uint16_t special_id) {
  return special_id >= kTrainerSpecialMin && special_id <= kTrainerSpecialMax;
}

struct EquipRecord {
  uint32_t item_id = 0;
  uint64_t ger_id = 0;
  uint8_t pos = 0;
};
inline constexpr uint64_t kTrainerEquipGerId = 1000;
// Alpha equipment diamond sockets (M41 slice 32, schema v73 table
// `item_alpha_diamond`). The client stores three TK_ItemDiamond entries on the
// equipment ItemData (`+0x88`) with wire slots 0x2d..0x2f; the value is the
// mounted diamond item id (the MVP bag uses item ids as uids). One diamond can
// be inlaid on at most one equipment slot.
inline constexpr uint8_t kAlphaEquipDiamondSlotMin = 0x2D;
inline constexpr uint8_t kAlphaEquipDiamondSlotMax = 0x2F;
inline constexpr size_t kAlphaEquipDiamondSlots = 3;
inline bool IsAlphaEquipDiamondSlot(uint8_t slot) {
  return slot >= kAlphaEquipDiamondSlotMin &&
         slot <= kAlphaEquipDiamondSlotMax;
}
struct AlphaEquipDiamondState {
  std::array<uint32_t, kAlphaEquipDiamondSlots> diamond_ids{};
};
// M41 equipment reinforcement (`cs_item_reinforce` 0x297C): the client refuses
// to reinforce an item at or above the role level, and the shipped ladder
// (`xml/description/enhance_level_cost`) ends at level 600.
inline constexpr uint16_t kMaxItemReinforceLevel = 600;
// M41 equipment enchant (`cs_item_enchant` 0x299F): ItemData+0x60 enchantType
// (1..8, 0 = none) and +0x61 enchantLevel (1..20, 0 = none). `xml/item/EnchantConsume`
// has rows 1..20 and the client's isCanEnchant caps at 0x14.
inline constexpr uint8_t kMaxItemEnchantLevel = 20;
// M41 pink-equipment up-star (`cs_item_up_star` 0x5B0F): every row of
// xml/pink_equip_starup for tableid 1..36 has levels 0..35, and `cost_item` is
// zero only at level 0. ItemData+0x64 is a u16; stored rows use 1..35.
inline constexpr uint16_t kMaxItemUpStarLevel = 35;
// M41 equipment up-rank (`cs_item_up_rank` 0x2981): the normal upgrade caps
// ItemData+0x2c at 10 (PM_NodeEquipMentTrainButton::isRoleEquipCanEnhance checks
// getItemRank() < 10). Perfect-enhance ranks above 10 are a separate command.
inline constexpr uint8_t kMaxItemUpRankLevel = 10;
// ItemData+0x2c is a u8 rank byte. Normal up-rank stops at 10 and perfect
// refine at 15, while super/pink equipment (`xml/item/super_equip_rank_level`
// levels 0..100 and the god-forge blackgold rank>99 gate) legitimately reaches
// 100, so the shared persistence tables must keep values up to 100.
inline constexpr uint8_t kMaxStoredItemRank = 100;
// M41 legendary refine (`cs_legend_uprank` 0x29B0): six legendary stages
// legendary=101..105 raise ItemData+0x62 legendLevel 0..5 with needrank 11..15.
inline constexpr uint8_t kMaxItemLegendLevel = 5;

struct ItemEnchantState {
  uint8_t type = 0;
  uint8_t level = 0;
};

// Z 纯晶 attribute (M41 slice 25, PM_ZEquipManager 0x29C2/0x29C4/0x29C5).
// `slot` is 1..4 on an owned crystal, while a refine candidate row reuses the
// byte as its 1..10 candidate selection index (TK_ZItemAttribute::Read).
// `type` is the server attribute id (xml/itematrribute) and `value` is the
// displayed value (percent attrs store basis points).
struct ZEquipAttr {
  uint8_t slot = 0;
  uint8_t type = 0;
  uint32_t value = 0;
};

// 灵源装备词条属性 (M18 soul-equip family, table `item_soul_attr`, schema v77).
// `slot` is the 1..6 affix slot on the Type 115..118 equipment item, `type`
// is the server attribute id (converted by TK_ZItemAttribute::Read) and
// `value` is the stored value. All equipped soul-equipment word rows apply to
// every spirit through cs_soulEquip_extra_z_attr 0x60ED.
inline constexpr uint8_t kSoulEquipAttrSlots = 6;
struct SoulEquipAttr {
  uint8_t slot = 0;
  uint8_t type = 0;
  uint32_t value = 0;
};

// Pending refine result for one crystal (table `item_z_refine`, schema v70).
// `slot` is the old 1..4 attribute slot, `choices` are the rolled candidates.
struct ZEquipPendingRefine {
  uint8_t slot = 0;
  std::vector<ZEquipAttr> choices;
};

// Formation equipment attribute (M41 slice 26, PM_FormationEquipManager
// 0x46B7/0x46B9/0x46BA). `slot` is 1..7 on an owned gem (Star decides the
// count), while a refine candidate row reuses the byte as its 1..10 selection
// index (TK_ZItemAttribute::Read).
inline constexpr uint8_t kFormationEquipAttrSlots = 7;

struct FormationEquipAttr {
  uint8_t slot = 0;
  uint8_t type = 0;
  uint32_t value = 0;
};

// Pending refine result for one formation gem (table `item_formation_refine`,
// schema v71). `slot` is the old 1..7 attribute slot, `choices` are candidates.
struct FormationEquipPendingRefine {
  uint8_t slot = 0;
  std::vector<FormationEquipAttr> choices;
};

// One `xml/task` claim of one role (schema v22, table `task`). `status` is the
// client's PM_TaskServerData status byte as measured on device (M16_TASK.md
// §2.4): 2 = 进行中, 3 = 可提交（可领取）, 4 = 已完成（已领取）. Only claimed rows are
// persisted - anything below 3 is recomputed on every sc_task_get_info.
// `day` is the local YYYYMMDD the claim was paid on (schema v23). Daily rows
// (`xml/task` type 2) are claimable again on the next day; everything else keeps
// `day` as a record and stays claimed forever.
struct TaskRecord {
  uint8_t status = 0;
  uint32_t value = 0;
  uint32_t day = 0;
};

// One cleared dungeon.
struct DungeonClear {
  uint8_t stars = 0;        // 1-3, the best rating earned so far
  uint8_t best_rounds = 0;  // rounds of the clear that earned it
};

// Today's attempt counter of one dungeon (xml/chapter/chapter_<id> `maxtimes`).
// `day` is the local date the counters belong to, so a new day simply resets
// `used`; `reset_times` counts the paid resets of that day.
struct DungeonAttempt {
  uint32_t day = 0;  // YYYYMMDD
  uint16_t used = 0;
  uint16_t reset_times = 0;
};

// Today's 道馆 counters (schema v14). The two numbers the panel shows are
// 剩余扫荡次数 and 今日已买次数/今日可买次数: sweeps are a daily allowance that a
// purchase raises, and both counters restart when the calendar day changes.
// `day` is a local YYYYMMDD like DungeonAttempt, so a row from yesterday reads
// as zero usage / zero purchases.
struct DojangDaily {
  uint32_t day = 0;
  uint32_t sweeps_used = 0;
  uint32_t bought = 0;
};

// Today's 竞技场 fight counter (schema v17). The panel's 「剩余次数: %d/15」
// label caps at 15 in client code and the allowance resets when the local day
// changes, so one row per role carrying the day is enough.
struct ArenaDaily {
  uint32_t day = 0;
  uint16_t used = 0;
};

// One mail of a role's mailbox (schema v11). `box` is the kmMailsTable category
// the client asks cs_mail_info (0x2C89) for, 1..5; `tid` indexes the client's
// xml/email_system template. tid 0 means "no template": the client then falls
// back to its own "系统信息" title and renders `content` verbatim, which is what
// the server uses for mails whose text it invents. `items` and `gers` are the
// two reward maps of sMailCell (+0x48 and +0x78 on the client): item id -> count
// and spirit type id -> count. A mail is deleted once it is claimed, so there is
// no claimed flag.
struct Mail {
  int64_t id = 0;  // wire id; assigned by the repository on first save
  uint8_t box = 1;
  uint16_t tid = 0;
  std::string title;
  std::string content;
  uint32_t send_time = 0;
  uint32_t expire_time = 0;
  uint8_t is_read = 0;
  std::vector<ItemStack> items;
  std::vector<ItemStack> gers;
};

struct Account {
  int64_t id = 0;
  std::string name;
  std::string token;
};

// 公会 (schema v33). A guild is a world-level entity like the 龙穴 island pools:
// it outlives any one role and is keyed by its own id, so the tables live in
// Repository and not inside the role row. `members` mirrors PM_FamilyInfo's
// member array; `title` is that row's familyTitle byte (0 = 成员, 1 = 会长) and
// `cur_num` is simply `members.size()`.
struct GuildMember {
  int64_t role_id = 0;
  std::string name;
  uint16_t level = 1;
  uint64_t fight_power = 0;
  uint32_t head_id = 0;
  bool is_male = false;
  uint8_t title = 0;
  uint32_t contribution = 0;
  uint32_t join_time = 0;
};

struct Guild {
  int64_t id = 0;
  std::string name;
  uint16_t level = 1;
  int64_t owner_role_id = 0;
  std::string owner_name;
  int64_t create_role_id = 0;
  std::string create_name;
  std::string notice;
  std::string slogan;
  uint32_t active_points = 0;
  uint32_t score = 0;
  uint32_t create_time = 0;
  // 膜拜钻石兽 (404, schema v49). The guild runs one daily worship pool: every
  // successful worship adds `kWorshipRewardPerWorship` diamonds to `worship_reward`
  // and bumps `worship_times`; a challenge spends part of that pool at claim time.
  // `worship_day` is the local YYYYMMDD the two counters belong to, so a new day
  // resets them on the first query.
  uint32_t worship_day = 0;
  uint32_t worship_times = 0;
  uint32_t worship_reward = 0;
  std::vector<GuildMember> members;
};


// 饲育产蛋/孵化机位 (M54 A2 切片 10, PM_BroodManager 0x41A1..0x41AB). One
// occupied seat in the product (产蛋, kind 1) or brood (孵化, kind 2) machine.
// Idle seats are implicit and have no entry/row. `finish_at` is unix seconds
// (the client stores it in Machine+0x20 and compares with server time);
// `duration` is the original minute count * 60 shown by the progress bar.
inline constexpr uint8_t kBroodMaxSeats = 8;

struct BroodMachine {
  uint8_t kind = 0;  // 1 = product (产蛋), 2 = brood (孵化)
  uint8_t slot = 0;  // 0-based seat index (client local_e / Data+0x18)
  uint16_t parent1_type = 0;
  uint8_t parent1_quality = 0;
  uint16_t parent2_type = 0;
  uint8_t parent2_quality = 0;
  uint32_t egg_item_id = 0;  // kind 2: the egg item 31001..31021 being incubated
  int64_t finish_at = 0;
  uint32_t duration = 0;
  [[nodiscard]] bool occupied() const { return finish_at > 0; }
};

// 精灵特训 (M54 A3 切片 15, PM_SpecialTrainingManager 0x5BCD..0x5BD6,
// schema v83). Camps and their six instructors are shared by all pets of a
// role; the training buffs/proficiency/level are per pet per camp.
inline constexpr size_t kSpecialTrainingMasterSlots = 6;

struct SpecialTrainingMasterState {
  uint32_t instructor_id = 0;
  uint32_t monster_tid = 0;
  uint8_t quality = 0;
  bool active = true;
};

struct SpecialTrainingCampState {
  std::array<SpecialTrainingMasterState, kSpecialTrainingMasterSlots> masters{};
  bool ultimate_available = true;
};

// 双打联赛 (M54 A3 切片 16, PM_DoubleBattleManager 0x52DB..0x52EA + TK_GroupData
// 0x52D3/0x52D8). One record row is a finished 2v2 match: four PM_DoubleBattleRole
// rows serialized once into `players_blob` (u16 4 + 4 rows, exactly the wire
// layout of sc_doublematch_record_list / sc_doublematch_fight) and the encoded
// structDatas fight body replayed by sc_doublematch_replay.
struct DoubleBattleRecordState {
  uint64_t record_id = 0;
  uint32_t timestamp = 0;
  uint8_t win = 0;
  uint8_t flag0 = 0;
  uint8_t flag1 = 0;
  std::vector<uint8_t> players_blob;
  std::vector<uint8_t> fight_blob;
};

struct DoubleBattleState {
  bool signed_up = false;
  uint32_t score = 0;
  uint32_t can_battle_time = 0;  // remaining matches today
  uint32_t max_time = 0;         // daily cap (5 free + bought)
  uint32_t next_buy_cost = 0;    // gold cost of the next purchase
  uint32_t season_time = 0;      // unix seconds when the season rolls over
  uint8_t rank_type = 1;
  uint16_t rank_level = 0;
  uint32_t rank_num = 0;
  uint32_t local_rank = 0;
  uint32_t last_rank = 0;
  uint8_t last_grade = 0;
  uint16_t last_grade_level = 0;
  uint32_t last_score = 0;
  uint32_t last_sign_time = 0;
  uint32_t day = 0;          // local YYYYMMDD of the last daily reset
  uint32_t record_seq = 0;   // monotonically grows record ids
  std::vector<int64_t> lineup;  // ger ids of the saved double-battle lineup
  std::vector<DoubleBattleRecordState> records;  // newest appended last
};

// 赏金/史诗副本 (M54 A3 切片 17, PM_BountyManager 0x3BC7..0x3BD4, schema v85).
// Three difficulty tiers of ten bosses share one 3-day cycle. Each tier carries
// its remaining/bought attempts; each boss stores the client's three flags
// (opened/passed/rewarded).
inline constexpr size_t kBountyTierCount = 3;

struct BountyTierState {
  uint32_t remaining = 10;
  uint32_t bought = 0;
};

struct BountyUnitState {
  bool opened = false;
  bool passed = false;
  bool rewarded = false;
};

struct BountyState {
  uint32_t cycle_end = 0;
  uint8_t unlocked_tier = 1;
  std::array<BountyTierState, kBountyTierCount> tiers{};
  std::map<uint16_t, BountyUnitState> units;
};

// `exp_to_next` is injected by the caller so the curve stays configurable.
using ExpCurve = uint32_t (*)(uint32_t level);

struct Role {
  int64_t id = 0;
  int64_t account_id = 0;
  std::string name;
  uint16_t level = 1;
  uint32_t exp = 0;
  int64_t gold = 0;
  int64_t diamond = 0;
  // 徽章 (currency type 3, TK_RoleData::getReputation +0x80) and 竞技场奖章
  // (type 11, getPvpPoint +0xa0). The arena win is their only source today; the
  // panel shows them as the settlement's two reward icons.
  uint64_t badge = 0;
  uint32_t pvp_point = 0;
  // 点券 (schema v46): TK_RoleData::getTicket +0x19c, pushed by
  // sc_role_update_ticket 0x27b3 and carried in role_info field 53. The only
  // spender today is the 传奇扭蛋 shop (PM_TicketInterface 0x2efe).
  uint32_t ticket = 0;
  // Shop-only currencies (schema v48), matching the role_info snapshot fields
  // and TK_RoleData::getCurrency (`kmCurrency_Type`):
  //   union_coin     +0x94 公会货币 (6), field 43, push 0x2778
  //   resolve_coin   +0x98 奥义结晶 (9), field 45, push 0x27D8
  //   honor          +0x9c 荣誉     (10), field 46, push 0x27CB
  //   fly_stone      +0x1a0 飞行石  (13), field 54, push 0x27B4
  //   practiceland_point +0xa4 修行积分 (14), field 58, push 0x27C0
  uint32_t union_coin = 0;
  uint32_t resolve_coin = 0;
  uint32_t honor = 0;
  uint32_t fly_stone = 0;
  uint32_t practiceland_point = 0;
  uint16_t energy = 120;
  // Refills bought with diamonds (role_buyenergy's `times` counter). Persisted so
  // the price curve does not restart on every login.
  uint16_t energy_buy_times = 0;
  // 招财次数 (schema v38). Accumulates across days; the daily task counter
  // mirrors today's portion under kDailyCoinBuy.
  uint16_t coin_buy_times = 0;
  // Unix seconds the current energy interval started from (schema v2). The
  // offline regeneration divides the elapsed time by kEnergyRegenSeconds and
  // keeps the remainder here; 0 means "clock never ran" (legacy rows).
  int64_t energy_updated_at = 0;
  uint32_t highest_stage = 0;
  // Tutorial progress as the client reports it (cs_role_log_guide_state /
  // cs_role_set_guide_state, u16) and reads back on login
  // (cs_role_get_guide_state, 0x27A9). 0 = never reported, 189 = the client's own
  // "skipped" marker; the value is opaque here and only round-trips.
  uint16_t guide_state = 0;
  // 竞技场 ladder position (schema v16). `pvp_rank` is what the 0x2A32 list frame
  // heads with and what the panel calls 当前排名 (it keeps it in
  // TK_DataPVPManager+0x18, NOT in the role snapshot); `pvp_best_rank` is
  // 历史最高. Both are u16 on the wire and start at kArenaDefaultRank (2000).
  uint16_t pvp_rank = 2000;
  uint16_t pvp_best_rank = 2000;
  // 转生 rank (schema v26). This is what role_info field 55 (`setRoleRank`) really
  // is: TK_RoleData::getRoleRank/setRoleRank sit at +0x1a4, the 训练师RANK panel
  // reads it to decide whether to offer 转生, and sc_role_do_transmigration writes
  // 1 into it. It used to be filled with pvp_rank, which left the client convinced
  // the role had already transmigrated ~2000 times (measured: +0x1a4 = 1996), so
  // it never even asked cs_role_can_transmigration.
  uint32_t role_rank = 0;
  // Formation slots 1..8 of the client's main team (TK_TeamData+0x20; the
  // unlock levels come from xml/description/formation.xml: 0/1/20/40/60/80/
  // 240/301). Each entry stores a Ger.id or 0 for an empty slot. The client
  // sends cs_ger_standup / cs_ger_move_pos / cs_ger_unload against 1-based
  // positions, and sc_ger_pos_list echoes them verbatim.
  static constexpr size_t kFormationSlots = 8;
  std::array<int64_t, kFormationSlots> formation{};
  bool formation_dirty = false;
  std::vector<Ger> gers;
  std::vector<ItemStack> items;
  // 奖章 (M46g, schema v55): owned instances, handbook unlock/seen flags keyed
  // by item_id (0 unseen, present = seen after cs_medal_active) and the claimed
  // medal task ids.
  std::vector<Medal> medals;
  bool medals_dirty = false;
  std::unordered_set<uint32_t> medal_states;
  bool medal_states_dirty = false;
  std::unordered_set<uint32_t> medal_task_claims;
  bool medal_tasks_dirty = false;
  // 奖章任务真实进度 (schema v86): cumulative player-team battle damage used
  // by the type 17 (万伤害) and type 21 (亿伤害) medal tasks.
  uint64_t medal_battle_damage = 0;
  bool medal_progress_dirty = false;
  // 天赋树 (M46i, schema v56): talent_id -> study frontier/cooldown, and the
  // 研习次数 bought through cs_role_buy_energy type 7 (role_info field 44).
  std::unordered_map<uint32_t, TalentState> talents;
  bool talents_dirty = false;
  uint16_t talent_study_buy_times = 0;
  // 训练师职业修为与战斗技能等级 (M48, schema v59), persisted in
  // role_trainer_prof. Career types follow xml/item/trainer_career (1 战斗,
  // 2 饲育), skill types follow xml/item/battle_trainer (1 攻击, 2 生命, ...).
  std::map<uint8_t, uint8_t> trainer_career_levels;
  std::map<uint8_t, uint16_t> trainer_skill_levels;
  bool trainer_prof_dirty = false;
  // 饲育机位 (schema v78), persisted in role_brood. Capacity derives from the
  // 饲育 career level (type 2) via xml/item/trainer_career: 0/1/2/3/4/5 → 0/2/
  // 3/4/6/8 seats.
  std::vector<BroodMachine> brood_machines;
  bool brood_machines_dirty = false;
  // 协调训练师 (M54 A2 切片 11, schema v79), persisted in role_balance_trainer.
  // Key = (ger_type << 8) | position_id; a missing entry is level 0 / exp 0.
  std::map<uint32_t, BalanceTrainerPartState> balance_trainer_parts;
  bool balance_trainer_parts_dirty = false;
  // 精灵养成 (M54 A2 切片 12, schema v80), persisted in role_pet_raise*.
  std::vector<PetRaisePetState> pet_raise_pets;
  bool pet_raise_dirty = false;
  std::array<PetRaiseSceneState, kPetRaiseSceneCount> pet_raise_scenes{};
  uint32_t pet_raise_end_time = 0;
  uint32_t pet_raise_adv_total = 0;
  uint16_t pet_raise_evolved_count = 0;
  // 0 = none, 1..4 = current scene id; 0 = none current pet uid.
  uint8_t pet_raise_current_scene = 0;
  uint16_t pet_raise_current_pet = 0;
  // 队伍标签/图标 (M54 A2 切片 13, schema v81), persisted in role_team_tag*.
  std::array<TeamTagSnapshot, kTeamTagSlotCount> team_tag_snapshots{};
  std::array<uint8_t, kTeamTagSlotCount> team_tag_icons{};
  uint8_t team_tag_now = 0;
  uint8_t team_tag_max = 0;
  bool team_tags_dirty = false;
  // 精灵皮肤 (M54 A2 切片 14, schema v82), persisted in role_ger_skin. The
  // set holds skin ids unlocked by using their Type-19 skin item; each Ger's
  // selected skin lives in Ger::skin_id.
  std::unordered_set<uint32_t> owned_ger_skins;
  bool ger_skins_dirty = false;
  // 精灵特训 (M54 A3 切片 15, schema v83), persisted in
  // role_special_training*, role_special_training_master/camp and
  // role_special_training_buff. Buff stacks per pet/room/instructor drive both
  // the buff list and the derived proficiency/level.
  std::map<uint8_t, SpecialTrainingCampState> special_training_camps;
  std::map<int64_t, std::map<uint8_t, std::map<uint32_t, uint32_t>>>
      special_training_buffs;
  int64_t special_training_next_refresh = 0;
  uint32_t special_training_roll = 0;
  bool special_training_dirty = false;
  bool special_training_buffs_dirty = false;
  // 双打联赛 (M54 A3 切片 16, schema v84), persisted in
  // role_double_battle_state/lineup/record.
  DoubleBattleState double_battle;
  bool double_battle_dirty = false;
  // 赏金/史诗副本 (M54 A3 切片 17, schema v85), persisted in
  // role_bounty_state/tier/unit.
  BountyState bounty;
  bool bounty_dirty = false;
  // 训练师专精 (M46i, schema v57), persisted in role_trainer.
  uint32_t trainer_id = 0;
  uint16_t trainer_special_id = 0;
  bool trainer_dirty = false;
  // 幻影队伍 (M47, schema v58), persisted in role_mirage_team. Indexed by
  // the client's wire slot byte (PM_TeamShadowManager: this+0x18..+0x50);
  // slots 1..7 are the seven usable entries, 0 is the client's reserved slot
  // that its getTeamMemberByUId skips. Values are Ger.id or 0.
  static constexpr size_t kMirageTeamSlots = 8;
  static constexpr uint8_t kMirageTeamMinSlot = 1;
  static constexpr uint8_t kMirageTeamMaxSlot = 7;
  std::array<int64_t, kMirageTeamSlots> mirage_team{};
  bool mirage_team_dirty = false;
  [[nodiscard]] Medal* FindMedal(int64_t uid) {
    for (Medal& medal : medals) {
      if (medal.id == uid) return &medal;
    }
    return nullptr;
  }
  [[nodiscard]] const Medal* FindMedal(int64_t uid) const {
    for (const Medal& medal : medals) {
      if (medal.id == uid) return &medal;
    }
    return nullptr;
  }
  // item_id -> equipped spirit/slot (M41). Persisted by item_equip inside
  // SaveRole; a missing row means the item is idle in the bag.
  std::map<uint32_t, EquipRecord> equips;
  bool equips_dirty = false;
  // item_id -> reinforcement level (>1), persisted by item_level inside
  // SaveRole. Level 1 is the implicit default and has no row.
  std::map<uint32_t, uint16_t> item_levels;
  bool item_levels_dirty = false;
  // item_id -> enchant type/level (M41, table `item_enchant`). Unenchanted
  // items have no row; ConsumeItem clears the entry with the item.
  std::map<uint32_t, ItemEnchantState> item_enchants;
  bool item_enchants_dirty = false;
  // item_id -> pink-equipment up-star level (M41, table `item_up_star`).
  // Un-up-starred items have no row; ItemData+0x64 defaults to 0 (or 999 for
  // exclusive Tier-2 items, derived from ItemProto::sub_star == 2).
  std::map<uint32_t, uint16_t> item_up_stars;
  bool item_up_stars_dirty = false;
  // item_id -> equipment up-rank level (M41, table `item_rank`). Unranked
  // items have no row; ItemData+0x2c defaults to 0 (or 100 for exclusive
  // Tier-2 items, derived from ItemProto::sub_star == 2).
  std::map<uint32_t, uint8_t> item_ranks;
  bool item_ranks_dirty = false;
  // item_id -> legendary refine level (M41, table `item_legend`). Unrefined
  // legendary items have no row; ItemData+0x62 defaults to 0.
  std::map<uint32_t, uint8_t> item_legends;
  bool item_legends_dirty = false;
  // item_id -> rune refine exp (M41, table `item_exp`). Fresh runes have no row;
  // ItemData+0x5c defaults to 0. ConsumeItem clears the entry with the item.
  std::map<uint32_t, uint32_t> item_exps;
  bool item_exps_dirty = false;
  // item_id -> pink-equipment refine exp (M41, table `item_rank_over_tim`,
  // schema v68). Fresh pink equipment has no row; ItemData+0x4c defaults to 0.
  std::map<uint32_t, uint32_t> item_rank_over_tims;
  bool item_rank_over_tims_dirty = false;
  // item_id -> Z 纯晶 attribute overrides (M41 slice 25, table `item_z_attr`,
  // schema v70). Slots not present use the deterministic server default so a
  // freshly obtained crystal already has four usable attributes; refining one
  // slot stores an override.
  std::map<uint32_t, std::array<ZEquipAttr, 4>> item_z_attrs;
  bool item_z_attrs_dirty = false;
  // item_id -> pending refine candidates (M41 slice 25, table
  // `item_z_refine`). Pending results survive a relog so 0x29C2 can restore
  // the candidate overlay.
  std::map<uint32_t, ZEquipPendingRefine> item_z_refines;
  bool item_z_refines_dirty = false;
  // item_id -> formation gem attribute overrides (M41 slice 26, table
  // `item_formation_attr`, schema v71). Missing slots use the deterministic
  // default rolled from xml/formation/formation_slot + formation_poor.
  std::map<uint32_t, std::array<FormationEquipAttr, kFormationEquipAttrSlots>>
      item_formation_attrs;
  bool item_formation_attrs_dirty = false;
  // item_id -> pending formation refine candidates (table
  // `item_formation_refine`). Restored by 0x46B7 after a relog.
  std::map<uint32_t, FormationEquipPendingRefine> item_formation_refines;
  bool item_formation_refines_dirty = false;
  // item_id (Type 125..130 equipment) -> inlaid diamond ids per wire slot
  // 0x2d..0x2f (M41 slice 32, table `item_alpha_diamond`, schema v73).
  // Empty slots are 0; the map keeps a row only while at least one slot is set.
  std::map<uint32_t, AlphaEquipDiamondState> item_alpha_diamonds;
  bool item_alpha_diamonds_dirty = false;
  // item_id (Type 125..130 Alpha equipment) -> alpha rank (M41 slice 36, table
  // `item_alpha_rank`, schema v74). Rank 0 is implicit and has no row.
  std::map<uint32_t, uint16_t> item_alpha_ranks;
  bool item_alpha_ranks_dirty = false;
  // item_id (Type 125..130 Alpha equipment) -> alpha soul id (M41 slice 38,
  // table `item_alpha_soul`, schema v75). Soul 0 is implicit and has no row.
  std::map<uint32_t, uint16_t> item_alpha_souls;
  bool item_alpha_souls_dirty = false;
  // item_id (Type 115..118 灵源装备) -> six word-affix slots (schema v77,
  // table `item_soul_attr`). Empty slots have type 0 and no DB row.
  std::map<uint32_t, std::array<SoulEquipAttr, kSoulEquipAttrSlots>>
      item_soul_attrs;
  bool item_soul_attrs_dirty = false;
  // (ger_id, crystal_type) -> crystal progression (schema v76, table
  // `ger_crystal`). Missing entries are the rank-1/level-1 default.
  std::map<std::pair<int64_t, uint8_t>, GerCrystalState> ger_crystals;
  bool ger_crystals_dirty = false;
  // dungeon_id -> best clear. Kept out of highest_stage because the star rating
  // has to survive a worse replay: only an improvement overwrites the row.
  std::unordered_map<uint32_t, DungeonClear> dungeon_clears;
  // Set by RecordDungeonClear and cleared after a successful SaveRole, so the
  // 1 Hz autosave does not rewrite every row once a second for nothing.
  bool dungeon_clears_dirty = false;
  // chapter_id -> claimed star-box bits (bit 0 = box 1 ... bit 2 = box 3).
  // PM_ChapterRewardState.rewardState carries these back to the client.
  std::unordered_map<uint32_t, uint16_t> chapter_rewards;
  // Chapters whose boss box has been claimed (one per chapter, xml/chapter/
  // boss_reward). Kept beside the box bits because a boss claim always follows a
  // clear, so the chapter_reward row may not exist yet.
  std::unordered_set<uint32_t> boss_claimed;
  bool chapter_rewards_dirty = false;
  // dungeon_id -> today's attempts. Rows whose `day` is not today read as zero.
  std::unordered_map<uint32_t, DungeonAttempt> dungeon_attempts;
  bool dungeon_attempts_dirty = false;
  // goods_id -> units bought so far (xml/shop/goods `BuyNum` is the cap; -1 is
  // unlimited). The client keys its own counter by shop+goods, but a goods id
  // belongs to exactly one shop in the table, so one map is enough.
  std::unordered_map<uint32_t, uint32_t> shop_purchases;
  bool shop_purchases_dirty = false;
  // Encounter shop refresh countdowns (schema v48): shop_id -> unix second the
  // stored `refreshsec` reaches zero. Only the two synthesized shops (6666/50000)
  // use it today.
  std::unordered_map<uint32_t, uint32_t> shop_refresh_sec;
  bool shop_refresh_dirty = false;
  // Guild-limit shop purchase counters (schema v48): shop_id (1..4) -> uses.
  std::unordered_map<uint32_t, uint16_t> family_limit_uses;
  bool family_limit_uses_dirty = false;
  // Mailbox, ordered by id the way the client re-sorts it after insert().
  // `mails_removed` carries the ids a claim dropped so the delete lands in the
  // same transaction as the reward that was paid for it.
  std::vector<Mail> mails;
  std::vector<int64_t> mails_removed;
  bool mails_dirty = false;
  // 道馆 chapters this role has beaten (xml/dojangchapter `id`). The client only
  // needs the resulting state byte (3 = passed) in cs_battle_dojang_info, and the
  // chain opens chapter N+1 off it, so a set is all the server keeps.
  std::unordered_set<uint32_t> dojang_clears;
  bool dojang_clears_dirty = false;
  // 道馆 daily sweep/buy counters. Rows whose `day` is not today read as zero.
  DojangDaily dojang_daily;
  bool dojang_daily_dirty = false;
  // 竞技场 daily fight counter (schema v17). A row whose `day` is not today
  // reads as zero fights, which is what reopens the 15 attempts.
  ArenaDaily arena_daily;
  bool arena_daily_dirty = false;
  // 勇气鼓舞 of the current world-boss season (schema v19): the percent the
  // panel prints as 全体加攻+%d%% and the multiplier OnNanmFight applies. A new
  // season clears it, so the buff never outlives the boss it was bought for.
  uint16_t nanm_buff_percent = 0;
  // 图鉴宝箱 already paid (schema v27): xml/pokedex_reward ids 1001-1006 /
  // 2001-2006. A box is a one-shot, so a set is all the state there is; the
  // claim flag is only cleared by the DB (never in memory).
  std::unordered_set<uint32_t> pokedex_boxes_claimed;
  bool pokedex_boxes_dirty = false;
  // 宝典 collect tasks already paid (schema v28): xml/ger_handbook_task ids. Same
  // one-shot shape as the 图鉴宝箱 set above.
  std::unordered_set<uint32_t> handbook_claims;
  bool handbook_claims_dirty = false;
  // 宝典已读图册行 (schema v36): key = (ger_id << 16) | rank. Rows the role
  // owns but has not opened yet carry red=1 in sc_gerBook_info; clicking one
  // sends cs_gerBook_ger (0x5AAD) and moves the key here.
  std::unordered_set<uint32_t> handbook_read;
  bool handbook_read_dirty = false;
  // 宝典/迷你装备 flag map (schema v39): PM_CommonDataManager::setFlag keys from
  // cs_pkqBook_bit_flag 0x608e / cs_pkqBook_set_bit_flag 0x6090 and the client's
  // own setFlag(2/3, 1). The main-task tutorial flags (0x4015/0x4017) share the
  // table under a second kind because TK_TutorialManager owns a separate map.
  std::unordered_map<uint64_t, uint8_t> common_flags;
  bool common_flags_dirty = false;
  std::unordered_map<uint64_t, uint8_t> maintask_flags;
  bool maintask_flags_dirty = false;
  // 成长主线任务 (schema v44, xml/maintasks, PM_SevenGrowManager 0x4011/0x4013):
  // one-shot claims paid through cs_maintask_draw. The current task is simply
  // the first xml/maintasks row not in this set (331 rows, ids 1001..1331), so
  // only the paid ids are persisted; progress is recomputed on every 0x4012.
  // Separate from maintask_flags above, which is TK_TutorialManager's opaque
  // 0x4015/0x4017 flag map and not this chain.
  std::unordered_set<uint32_t> maintask_claims;
  bool maintask_claims_dirty = false;
  // 家园 (schema v29). `homeland_builds` is indexed by the *server* building id
  // 1..8; PM_HomeLandManager::getLocalBuildTypeByServerBuildType @0x13f4xxx maps
  // it to the client's own 713/805/716/804/801/109/103/708. Level 0 = 未建造, and
  // the ceiling is how many levels xml/buildings_up_level gives that building.
  uint8_t homeland_stage = 1;
  uint32_t homeland_win_rate = 0;  // needDountyWinRate, the tail of sc_home_info
  std::array<uint8_t, 9> homeland_builds{};
  // 家园点 (schema v51): sc_role_info field 51 setHomelandPoint (+0xb8), pushed
  // with 0x279f sc_role_update_homeland. Home tasks pay it, stage upgrades and
  // the admin-hall exchange spend it. Kept beside stage/builds in `homeland`.
  uint32_t homeland_point = 0;
  bool homeland_dirty = false;
  // 家园任务 (schema v51): the 7 own tasks (cs_home_task_info) and 5 bounty
  // tasks (cs_home_bounty_task_info). The layout mirrors PM_HomeTaskData; the
  // target Ger template ids and local name strings are derived from homecirrus
  // / hometask at serialization time, while the mutable state machine lives here.
  struct HomeTask {
    uint32_t template_id = 0;
    uint8_t kind = 0;  // 0 = own task list, 1 = bounty/share task list
    uint8_t quality = 0;
    uint32_t task_level = 0;
    uint8_t target_num = 0;
    uint32_t point = 0;
    uint32_t name_id = 0;
    uint8_t state = 0;
    uint32_t assignee_id = 0;  // wire roleID (+0x4c)
    uint32_t owner_role_id = 0;
    uint32_t role_level = 0;
    uint32_t timeout = 0;      // timeoutTimeStamp (+0x34)
    uint32_t finish_time = 0;  // finishTime (+0x38)
    std::array<uint64_t, 3> ger_uids{};
  };
  std::vector<HomeTask> home_tasks;
  bool home_tasks_dirty = false;
  // 魔藤 (schema v51): one PM_HomeCirrusData row per index 1..8. Only the
  // mutable fields have to survive a restart; costs/ger presentation are derived
  // from xml/home/homecirrus.xml.
  struct HomeCirrusState {
    uint8_t is_win = 0;  // 0 none, 1 cleared / producing, 3 claimed
    uint32_t timestamp = 0;
    uint64_t ger_id = 0;
    uint8_t cost_type = 0;  // 0 none, 1 TiLi, 2 gold
  };
  std::array<HomeCirrusState, 8> home_cirrus{};
  bool home_cirrus_dirty = false;
  // 家园种植 (schema v30): one row per planted machine, keyed by the machine
  // number 1..6 from xml/homeland. The fields mirror PM_HomeSteadMachine:
  // `seed_item` 0 means the machine is empty, otherwise it grows until `end_sec`
  // and pays `harvest` coins + the table's reputation.
  struct HomelandMachine {
    uint16_t seed_item = 0;
    uint32_t start_sec = 0;
    uint32_t end_sec = 0;
    uint32_t harvest = 0;
    uint32_t add_energy = 0;
    uint32_t add_energy_stop = 0;
    uint8_t product_times = 0;
    [[nodiscard]] bool planted() const { return seed_item != 0; }
  };
  std::unordered_map<uint8_t, HomelandMachine> homeland_machines;
  bool homeland_machines_dirty = false;
  // 家园收尾 (schema v37): `homeland` now carries the plots that have been
  // unlocked (1..6, prefix of xml/homeland Machines), the spirit left on guard
  // (0 = none) and the mating bookkeeping.
  uint8_t homeland_unlocked = 1;
  int64_t homeland_monster_uid = 0;
  uint8_t homeland_mating_times = 0;
  uint32_t homeland_mating_cool_until = 0;
  uint8_t homeland_mating_add = 0;
  // 家园首领 (M53 slice 2, schema v61): one row in role_homeboss. `stage` is the
  // 0..14 index into the 3 boss types x 5 homeemail dungeons; `hp` holds the
  // live boss blood (0 with reward_state=0 means full), `reward_state` 1 means
  // the boss died and its box waits to be claimed; `day` scopes the daily
  // fight/buy counters. The server's local tuning lives in world.cpp.
  struct HomeBossState {
    uint8_t stage = 0;
    uint64_t hp = 0;
    uint8_t reward_state = 0;
    uint8_t is_read = 0;
    uint32_t day = 0;
    uint8_t fight_used = 0;
    uint8_t buy_times = 0;
  };
  HomeBossState homeboss;
  bool homeboss_dirty = false;
  // 龙穴 (schema v31). One row per role, mirroring what the two frames answer:
  // `battles_used`/`bought`/`box_opened` are daily (stamped with `day` and reset
  // when LocalDay changes), while `plane_level`/`sign`/`attack`/`damage`/
  // `punish_until` persist. `box_opened` is a bitmask over the three box rows the
  // info frame lists, bit 0 = the first one.
  struct DragonState {
    uint32_t day = 0;
    uint16_t plane_level = 1;
    uint16_t battles_used = 0;
    uint16_t bought = 0;
    uint8_t box_opened = 0;
    uint8_t sign = 0;
    uint16_t attack = 0;
    uint32_t damage = 0;
    uint32_t punish_until = 0;
  };
  DragonState dragon;
  bool dragon_dirty = false;
  // Today's view of the 龙穴 row. A stored `day` that is not `day` rolls the daily
  // counters over first (and marks the row dirty, so the 1 Hz autosave - or the
  // next write command - persists it).
  DragonState& DragonToday(uint32_t day);
  // 公会 membership (schema v33). Only the id is on the role: the guild and its
  // member rows belong to the world (`Repository::LoadGuilds`), so a guild does
  // not vanish when its last loaded role is written back. 0 = no guild.
  int64_t guild_id = 0;
  // 膜拜钻石兽 (404, schema v49): the one active type-6 worship task, the
  // assignment sequence that walks xml/task type 6 deterministically, the
  // challenge-done flag for condition 803, and the diamond reward promised by
  // cs_family_worship_fight until cs_task_operate claims it.
  uint32_t worship_task_id = 0;
  uint32_t worship_seq = 0;
  uint8_t worship_task_fought = 0;
  uint32_t worship_fight_reward = 0;
  // 飞机 (schema v34). PM_KarosManager's 报名/挑战 state: the counters are daily
  // (stamped with `day`), while `sign` and the occupied `mine` carry over. `mine`
  // is the mine id the role holds, 0 = none; `mine_until` is when it expires and
  // is also what 0x39eb hands back as ownSec.
  struct KarosState {
    uint32_t day = 0;
    uint16_t battles_used = 0;
    uint16_t bought = 0;
    uint8_t sign = 0;
    uint16_t attack = 0;
    uint32_t damage = 0;
    uint8_t mine = 0;
    uint32_t mine_until = 0;
    // 飞机模板 id (xml/item/megaaircraft, 1..55). PM_KarosManager calls this
    // planeLevel (+0x1f8) but it is the current aircraft template id, not a
    // counter; 0x39d3 walks nextid to the next template.
    uint16_t plane_level = 1;
    // 0x3a31 解锁的特殊飞机: plane id -> valid time. -1 means permanently
    // unlocked; a positive value is the unix second the rental expires. This is
    // the map PM_KarosManager::getValidTimeByID (+0x140) is filled with by the
    // 0x3a33 push, so it is outside the daily reset above.
    std::map<uint16_t, int64_t> plane_valid;
    // 0x3a06 选中的展示飞机: 0 = use plane_level, otherwise the unlocked
    // special template PM_KarosManager::getSepcailDisplayType (+0x210) reads.
    uint8_t special_display_type = 0;
    // 0x5b05 飞机装配: (plane_id, slot 1..4) -> Type-105 item id. One item can
    // only sit in one slot; sc_plane_equip_info (0x5b0c) reports four slots per
    // template and the panel edits this map through 0x5b05 / 0x5b07.
    std::map<std::pair<uint16_t, uint8_t>, uint32_t> plane_equip;
    // 0x3a08 技能冷却: unlocked skill id -> unix second the skill is next usable.
    // Keyed by skill id (not slot position) so a later unlock that shifts the
    // slot ordering cannot transfer a cooldown to another skill. Persisted in
    // `plane_skill_cd` (schema v43) so a reconnect keeps the countdown.
    std::map<uint16_t, uint32_t> plane_skill_cd;
  };
  KarosState karos;
  bool karos_dirty = false;
  // Same daily rollover as DragonToday: a stored `day` that is not today resets
  // the two counters (the sign-up and the occupied mine stay).
  KarosState& KarosToday(uint32_t day);

  [[nodiscard]] uint8_t DungeonStars(uint32_t dungeon_id) const;
  // Records a win. Returns true when the stored rating improved (first clear or
  // more stars); a repeat with the same or fewer stars leaves the row alone.
  bool RecordDungeonClear(uint32_t dungeon_id, uint8_t stars, uint8_t rounds);
  [[nodiscard]] uint16_t ChapterRewardState(uint32_t chapter_id) const;
  // Marks one star box claimed. Returns false when the bit was already set.
  bool ClaimChapterReward(uint32_t chapter_id, uint16_t bit);
  [[nodiscard]] bool BossRewardClaimed(uint32_t chapter_id) const;
  // Returns false when the boss box was already claimed.
  bool ClaimBossReward(uint32_t chapter_id);
  [[nodiscard]] bool PokedexBoxClaimed(uint32_t box_id) const;
  // Marks one 图鉴宝箱 paid. Returns false when it was already claimed.
  bool ClaimPokedexBox(uint32_t box_id);
  [[nodiscard]] bool HandbookTaskClaimed(uint32_t task_id) const;
  // Marks one 宝典 collect task paid. Returns false when it already was.
  bool ClaimHandbookTask(uint32_t task_id);
  [[nodiscard]] uint16_t DungeonUsed(uint32_t dungeon_id, uint32_t day) const;
  [[nodiscard]] uint16_t DungeonResetTimes(uint32_t dungeon_id, uint32_t day) const;
  // Spends one attempt. Returns false when today's `max_times` is used up.
  bool ConsumeDungeonAttempt(uint32_t dungeon_id, uint16_t max_times, uint32_t day);
  // Clears today's usage and counts one paid reset.
  void ResetDungeonAttempt(uint32_t dungeon_id, uint32_t day);

  [[nodiscard]] bool DojangCleared(uint32_t chapter_id) const;
  // Records a dojang win. Returns false when the chapter was already passed.
  bool RecordDojangClear(uint32_t chapter_id);
  [[nodiscard]] uint32_t DojangSweepsUsed(uint32_t day) const;
  [[nodiscard]] uint32_t DojangBought(uint32_t day) const;
  // Spends one sweep of `day`. `allowance` is the day's total (base plus what
  // was bought); returns false when it is already used up.
  bool ConsumeDojangSweep(uint32_t allowance, uint32_t day);
  // Counts `count` purchased sweeps for `day` (cs_battle_dojang_buy). Returns the
  // new total bought today.
  uint32_t RecordDojangBuy(uint32_t count, uint32_t day);

  [[nodiscard]] uint16_t ArenaFightsUsed(uint32_t day) const;
  // Spends one arena attempt of `day`. Returns false when `allowance` is used
  // up; a fight costs an attempt whether it is won or lost.
  bool ConsumeArenaFight(uint16_t allowance, uint32_t day);

  [[nodiscard]] uint32_t ShopBought(uint32_t goods_id) const;
  // Records `count` more units of a goods. Returns the new total.
  uint32_t RecordShopPurchase(uint32_t goods_id, uint32_t count);

  [[nodiscard]] size_t MailCount(uint8_t box) const;
  [[nodiscard]] Mail* FindMail(int64_t mail_id);
  // Appends a mail with id 0 (the repository assigns the real one) and marks
  // the mailbox dirty.
  Mail* AddMail(Mail mail);
  // Drops a mail and remembers the id so SaveRole deletes the row.
  bool RemoveMail(int64_t mail_id);

  // 新签到 days (schema v20), keyed by the local date YYYYMMDD. One row per
  // signed day: cs_dSign_info (0x4206) rebuilds the month bitmap from it and
  // cs_dSign_sign (0x4208) refuses a second sign of the same day. The set also
  // answers 累计签到天数 (HistroySignTotal) without another column.
  std::unordered_set<uint32_t> daily_sign_days;
  bool daily_sign_dirty = false;
  [[nodiscard]] bool HasDailySign(uint32_t day) const { return daily_sign_days.count(day) != 0; }
  // Returns false when `day` was already signed.
  bool RecordDailySign(uint32_t day) {
    if (!daily_sign_days.insert(day).second) return false;
    daily_sign_dirty = true;
    return true;
  }

  // 新签到 slice 3 (schema v21): the 7-day box and the monthly box. The 7-day
  // box pays `<senvenreward>` once per completed 7-day streak, so the pair
  // (cycles paid, streak length when the last one was paid) is enough: a streak
  // that recovers to 7 again after a gap resets `seven_claimed`. `feed_day` is
  // the local YYYYMMDD of the last 喂养 report (cs_dSign_mark_mon 0x4210).
  uint32_t seven_claimed = 0;
  uint32_t seven_streak = 0;
  uint32_t feed_day = 0;
  bool daily_sign_progress_dirty = false;

  // 新签到 slice 4 (schema v45): lottery pool state and the slot-machine chip
  // wallet. `dsign_lottery_day` is the local YYYYMMDD whose free draw counter
  // `dsign_pool_left` belongs to; a different day reads as kDSignPoolDailyDraws.
  // `dsign_pool_draws` counts draws inside the current pool level and
  // `dsign_pool_lv` is 1..6 (xml/sign_lottery typeid).
  uint32_t dsign_chips = 0;
  uint16_t dsign_pool_lv = 1;
  uint32_t dsign_pool_draws = 0;
  uint32_t dsign_lottery_day = 0;
  uint16_t dsign_pool_left = 0;
  bool dsign_lottery_dirty = false;
  // 旧签到 (113, PM_DailyRewardDataManager, schema v47): the month list is
  // signed strictly in day order 1..N, one sign per calendar day. `legacy_sign_days`
  // is N (sumSignCount), `legacy_sign_last_day` is the local YYYYMMDD of the last
  // sign (isGetSignReward) and `legacy_sign_sums` are the cumulative thresholds
  // (5/10/15/20/25/30) already claimed for `legacy_sign_month` (YYYYMM).
  uint32_t legacy_sign_month = 0;
  uint32_t legacy_sign_days = 0;
  uint32_t legacy_sign_last_day = 0;
  std::unordered_set<uint8_t> legacy_sign_sums;
  bool legacy_sign_dirty = false;
  // 日常奖励面板 (M41 切片 24, schema v69). `daily_reward_claimed_day` is the
  // local YYYYMMDD of the last type-2 claim; `daily_reward_generic_id` is the
  // xml/item/reward_daily row (0 = none yet, 1..30 first month, 31..90 the
  // repeating 5-day loop) paid by that claim. `daily_reward_title_mask` flips
  // bit i once the xml/item/reward_title row i (0..9) has been paid.
  uint32_t daily_reward_claimed_day = 0;
  uint8_t daily_reward_generic_id = 0;
  uint16_t daily_reward_title_mask = 0;
  bool daily_reward_dirty = false;
  // Months (`YYYYMM`, local) whose monthly box was already claimed, 1 byte each.
  std::unordered_map<uint32_t, uint8_t> daily_sign_months;
  bool daily_sign_months_dirty = false;
  [[nodiscard]] bool MonthRewardClaimed(uint32_t month_key) const {
    const auto it = daily_sign_months.find(month_key);
    return it != daily_sign_months.end() && it->second != 0;
  }
  // Marks the month's box as claimed. Returns false when it already was.
  bool ClaimMonthReward(uint32_t month_key) {
    if (MonthRewardClaimed(month_key)) return false;
    daily_sign_months[month_key] = 1;
    daily_sign_months_dirty = true;
    return true;
  }
  // True when `streak` still owes a 7-day box. A streak shorter than the one the
  // last claim was paid at means the chain broke, so the count restarts.
  [[nodiscard]] bool SevenDayClaimable(uint32_t streak) const {
    if (streak < seven_streak) return false;
    return streak / 7 > seven_claimed;
  }
  // Pays one 7-day box: records the cycle the streak reached. Returns false when
  // this streak has no unclaimed cycle yet.
  bool ClaimSevenDay(uint32_t streak) {
    if (streak < seven_streak) {  // the chain broke: count from zero again
      seven_claimed = 0;
      seven_streak = 0;
      daily_sign_progress_dirty = true;
    }
    if (streak < 7) return false;
    const uint32_t cycles = streak / 7;
    if (cycles <= seven_claimed) return false;
    seven_claimed = cycles;
    seven_streak = streak;
    daily_sign_progress_dirty = true;
    return true;
  }
  // Records a 喂养 of `day`. Returns false when `day` was already recorded.
  bool RecordDailyFeed(uint32_t day) {
    if (feed_day == day) return false;
    feed_day = day;
    daily_sign_progress_dirty = true;
    return true;
  }

  // 任务 (M16, schema v22). Only *claims* are stored: `sc_task_get_info` (0x4E88)
  // recomputes every other task's progress from `xml/task` + the role, so a row
  // here means "already paid" (status 2). `value` keeps the progress the claim
  // was paid at, which is what the cell keeps showing after 领取.
  std::unordered_map<uint32_t, TaskRecord> task_claims;
  bool task_claims_dirty = false;
  [[nodiscard]] bool TaskClaimed(uint32_t task_id) const {
    const auto it = task_claims.find(task_id);
    return it != task_claims.end() && it->second.status != 0;
  }
  // Marks `task_id` as paid with the status byte the client showed for it
  // (`kTaskClaimed` = 4, 已领取) and the local day it was paid on. A row paid on
  // an earlier day is overwritten when `daily` (xml/task type 2): EvaluateTask
  // treats that row as unclaimed again, so refusing the write here would pay the
  // task on every later day without ever re-stamping the day.
  bool RecordTaskClaim(uint32_t task_id, uint8_t status, uint32_t value, uint32_t day,
                       bool daily) {
    const auto it = task_claims.find(task_id);
    if (it != task_claims.end() && it->second.status != 0 &&
        (!daily || it->second.day == day)) {
      return false;
    }
    task_claims[task_id] = TaskRecord{status, value, day};
    task_claims_dirty = true;
    return true;
  }

  // 每日计数器 (M16 slice 3, schema v24). The daily rows of `xml/task` ask "how
  // many times did you do X today" (购买体力 131 / 消耗钻石 145 / ...), which no
  // role field answers once the day changes; the arena counter has its own table
  // only because it predates this one. Only the current day is kept: a write for
  // a new day drops what the previous day left behind, so the table never grows.
  std::unordered_map<uint32_t, uint32_t> daily_counters;
  uint32_t daily_counters_day = 0;
  bool daily_counters_dirty = false;
  [[nodiscard]] uint32_t DailyCounterValue(uint32_t day, uint32_t key) const {
    if (daily_counters_day != day) return 0;
    const auto it = daily_counters.find(key);
    return it == daily_counters.end() ? 0 : it->second;
  }
  // Adds `amount` to `key` on `day` and returns the new total.
  uint32_t AddDailyCounter(uint32_t day, uint32_t key, uint32_t amount) {
    if (daily_counters_day != day) {
      daily_counters.clear();
      daily_counters_day = day;
    }
    const uint32_t total = daily_counters[key] + amount;
    daily_counters[key] = total;
    daily_counters_dirty = true;
    return total;
  }

  [[nodiscard]] Ger* FindGer(int64_t ger_id);
  [[nodiscard]] const Ger* FindGer(int64_t ger_id) const;
  // Number of formation slots unlocked by role level (formation.xml `level`).
  [[nodiscard]] size_t FormationSlotLimit() const;
  [[nodiscard]] int64_t FormationGerAt(uint8_t pos) const;
  // Places `ger_id` at 1-based `pos`, clearing any previous slot of the same
  // spirit. Caller has already checked the slot is unlocked.
  void SetFormationSlot(uint8_t pos, int64_t ger_id);
  // Prunes slots whose spirit is no longer owned or duplicated. Returns true
  // when anything changed (and marks formation_dirty).
  bool NormalizeFormation();
  [[nodiscard]] ItemStack* FindItem(uint32_t item_id);
  [[nodiscard]] const ItemStack* FindItem(uint32_t item_id) const;
  bool AddItem(uint32_t item_id, uint32_t count);
  bool ConsumeItem(uint32_t item_id, uint32_t count);
  // Equipment reinforcement level (M41, table `item_level`). Missing rows
  // mean the client's ItemData default level 1.
  [[nodiscard]] uint16_t ItemLevel(uint32_t item_id) const {
    const auto it = item_levels.find(item_id);
    return it == item_levels.end() ? 1 : it->second;
  }
  void SetItemLevel(uint32_t item_id, uint16_t level) {
    if (level <= 1) {
      if (item_levels.erase(item_id) != 0) item_levels_dirty = true;
      return;
    }
    const auto it = item_levels.find(item_id);
    if (it != item_levels.end() && it->second == level) return;
    item_levels[item_id] = level;
    item_levels_dirty = true;
  }
  // Alpha equipment rank (M41 slice 36, table `item_alpha_rank`, schema v74).
  // Missing rows mean rank 0.
  [[nodiscard]] uint16_t ItemAlphaRank(uint32_t item_id) const {
    const auto it = item_alpha_ranks.find(item_id);
    return it == item_alpha_ranks.end() ? 0 : it->second;
  }
  void SetItemAlphaRank(uint32_t item_id, uint16_t rank) {
    if (rank == 0) {
      if (item_alpha_ranks.erase(item_id) != 0) {
        item_alpha_ranks_dirty = true;
      }
      return;
    }
    const auto it = item_alpha_ranks.find(item_id);
    if (it != item_alpha_ranks.end() && it->second == rank) return;
    item_alpha_ranks[item_id] = rank;
    item_alpha_ranks_dirty = true;
  }
  // Alpha equipment soul (M41 slice 38, table `item_alpha_soul`, schema v75).
  // Missing rows mean no soul (0).
  [[nodiscard]] uint16_t ItemAlphaSoul(uint32_t item_id) const {
    const auto it = item_alpha_souls.find(item_id);
    return it == item_alpha_souls.end() ? 0 : it->second;
  }
  void SetItemAlphaSoul(uint32_t item_id, uint16_t soul_id) {
    if (soul_id == 0) {
      if (item_alpha_souls.erase(item_id) != 0) {
        item_alpha_souls_dirty = true;
      }
      return;
    }
    const auto it = item_alpha_souls.find(item_id);
    if (it != item_alpha_souls.end() && it->second == soul_id) return;
    item_alpha_souls[item_id] = soul_id;
    item_alpha_souls_dirty = true;
  }
  [[nodiscard]] GerCrystalState GerCrystal(int64_t ger_id,
                                           uint8_t crystal_type) const {
    const auto it = ger_crystals.find({ger_id, crystal_type});
    return it == ger_crystals.end() ? GerCrystalState{} : it->second;
  }
  void SetGerCrystal(int64_t ger_id, uint8_t crystal_type,
                     const GerCrystalState& state) {
    const auto key = std::make_pair(ger_id, crystal_type);
    if (state.IsDefault()) {
      if (ger_crystals.erase(key) != 0) ger_crystals_dirty = true;
      return;
    }
    const auto it = ger_crystals.find(key);
    if (it != ger_crystals.end() && it->second == state) return;
    ger_crystals[key] = state;
    ger_crystals_dirty = true;
  }
  // Equipment enchant state (M41, table `item_enchant`). Missing rows mean
  // type 0 / level 0 (not enchanted).
  [[nodiscard]] ItemEnchantState ItemEnchant(uint32_t item_id) const {
    const auto it = item_enchants.find(item_id);
    return it == item_enchants.end() ? ItemEnchantState{} : it->second;
  }
  void SetItemEnchant(uint32_t item_id, uint8_t type, uint8_t level) {
    if (type == 0 || level == 0) {
      if (item_enchants.erase(item_id) != 0) item_enchants_dirty = true;
      return;
    }
    const auto it = item_enchants.find(item_id);
    if (it != item_enchants.end() && it->second.type == type &&
        it->second.level == level) {
      return;
    }
    item_enchants[item_id] = ItemEnchantState{type, level};
    item_enchants_dirty = true;
  }
  // Pink-equipment up-star level (M41, table `item_up_star`). Missing rows mean
  // level 0 (no stars applied yet).
  [[nodiscard]] uint16_t ItemUpStar(uint32_t item_id) const {
    const auto it = item_up_stars.find(item_id);
    return it == item_up_stars.end() ? 0 : it->second;
  }
  void SetItemUpStar(uint32_t item_id, uint16_t level) {
    if (level == 0) {
      if (item_up_stars.erase(item_id) != 0) item_up_stars_dirty = true;
      return;
    }
    const auto it = item_up_stars.find(item_id);
    if (it != item_up_stars.end() && it->second == level) return;
    item_up_stars[item_id] = level;
    item_up_stars_dirty = true;
  }
  // Equipment up-rank level (M41, table `item_rank`). Missing rows mean 0.
  [[nodiscard]] uint8_t ItemRank(uint32_t item_id) const {
    const auto it = item_ranks.find(item_id);
    return it == item_ranks.end() ? 0 : it->second;
  }
  void SetItemRank(uint32_t item_id, uint8_t rank) {
    if (rank == 0) {
      if (item_ranks.erase(item_id) != 0) item_ranks_dirty = true;
      return;
    }
    const auto it = item_ranks.find(item_id);
    if (it != item_ranks.end() && it->second == rank) return;
    item_ranks[item_id] = rank;
    item_ranks_dirty = true;
  }

  // Legendary refine level (M41, table `item_legend`). Missing rows mean 0.
  [[nodiscard]] uint8_t ItemLegendLevel(uint32_t item_id) const {
    const auto it = item_legends.find(item_id);
    return it == item_legends.end() ? 0 : it->second;
  }

  void SetItemLegendLevel(uint32_t item_id, uint8_t level) {
    if (level == 0) {
      if (item_legends.erase(item_id) != 0) item_legends_dirty = true;
      return;
    }
    const auto it = item_legends.find(item_id);
    if (it != item_legends.end() && it->second == level) return;
    item_legends[item_id] = level;
    item_legends_dirty = true;
  }

  // Rune refine exp (M41, table `item_exp`). Missing rows mean exp 0.
  [[nodiscard]] uint32_t ItemExp(uint32_t item_id) const {
    const auto it = item_exps.find(item_id);
    return it == item_exps.end() ? 0 : it->second;
  }

  void SetItemExp(uint32_t item_id, uint32_t exp) {
    if (exp == 0) {
      if (item_exps.erase(item_id) != 0) item_exps_dirty = true;
      return;
    }
    const auto it = item_exps.find(item_id);
    if (it != item_exps.end() && it->second == exp) return;
    item_exps[item_id] = exp;
    item_exps_dirty = true;
  }

  // Pink-equipment refine exp (M41, table `item_rank_over_tim`, schema v68).
  // Missing rows mean exp 0.
  [[nodiscard]] uint32_t ItemRankOverTim(uint32_t item_id) const {
    const auto it = item_rank_over_tims.find(item_id);
    return it == item_rank_over_tims.end() ? 0 : it->second;
  }

  void SetItemRankOverTim(uint32_t item_id, uint32_t exp) {
    if (exp == 0) {
      if (item_rank_over_tims.erase(item_id) != 0) {
        item_rank_over_tims_dirty = true;
      }
      return;
    }
    const auto it = item_rank_over_tims.find(item_id);
    if (it != item_rank_over_tims.end() && it->second == exp) return;
    item_rank_over_tims[item_id] = exp;
    item_rank_over_tims_dirty = true;
  }
  // Z 纯晶 attribute override for one slot, or a zero attr when the slot uses
  // the deterministic default.
  [[nodiscard]] ZEquipAttr ItemZAttrOverride(uint32_t item_id,
                                             uint8_t slot) const {
    const auto it = item_z_attrs.find(item_id);
    if (it == item_z_attrs.end() || slot < 1 || slot > 4) return ZEquipAttr{};
    const ZEquipAttr& attr = it->second[static_cast<size_t>(slot - 1)];
    return attr.type == 0 ? ZEquipAttr{} : attr;
  }

  void SetItemZAttr(uint32_t item_id, uint8_t slot, uint8_t type,
                    uint32_t value) {
    if (slot < 1 || slot > 4 || type == 0) return;
    auto& slots = item_z_attrs[item_id];
    ZEquipAttr& attr = slots[static_cast<size_t>(slot - 1)];
    if (attr.slot == slot && attr.type == type && attr.value == value) return;
    attr = ZEquipAttr{slot, type, value};
    item_z_attrs_dirty = true;
  }

  void ClearItemZState(uint32_t item_id) {
    if (item_z_attrs.erase(item_id) != 0) item_z_attrs_dirty = true;
    if (item_z_refines.erase(item_id) != 0) item_z_refines_dirty = true;
  }

  // 灵源装备词条 slot accessors (table `item_soul_attr`, schema v77). Missing
  // slots or an all-zero entry mean the item has no word on that slot.
  [[nodiscard]] SoulEquipAttr ItemSoulAttr(uint32_t item_id,
                                           uint8_t slot) const {
    const auto it = item_soul_attrs.find(item_id);
    if (it == item_soul_attrs.end() || slot < 1 ||
        slot > kSoulEquipAttrSlots) {
      return SoulEquipAttr{};
    }
    const SoulEquipAttr& attr = it->second[static_cast<size_t>(slot - 1)];
    return attr.type == 0 ? SoulEquipAttr{} : attr;
  }

  [[nodiscard]] std::vector<SoulEquipAttr> ItemSoulAttrs(
      uint32_t item_id) const {
    std::vector<SoulEquipAttr> out;
    const auto it = item_soul_attrs.find(item_id);
    if (it == item_soul_attrs.end()) return out;
    for (const SoulEquipAttr& attr : it->second) {
      if (attr.slot >= 1 && attr.slot <= kSoulEquipAttrSlots &&
          attr.type != 0 && attr.value != 0) {
        out.push_back(attr);
      }
    }
    return out;
  }

  void SetItemSoulAttr(uint32_t item_id, uint8_t slot, uint8_t type,
                       uint32_t value) {
    if (item_id == 0 || slot < 1 || slot > kSoulEquipAttrSlots) return;
    auto it = item_soul_attrs.find(item_id);
    if (type == 0 || value == 0) {
      if (it == item_soul_attrs.end()) return;
      SoulEquipAttr& attr = it->second[static_cast<size_t>(slot - 1)];
      if (attr.type == 0 && attr.value == 0) return;
      attr = SoulEquipAttr{};
      bool any = false;
      for (const SoulEquipAttr& slot_attr : it->second) {
        if (slot_attr.type != 0 && slot_attr.value != 0) {
          any = true;
          break;
        }
      }
      if (!any) item_soul_attrs.erase(it);
      item_soul_attrs_dirty = true;
      return;
    }
    if (it == item_soul_attrs.end()) {
      it = item_soul_attrs.emplace(item_id, std::array<SoulEquipAttr,
                                                  kSoulEquipAttrSlots>{})
               .first;
    }
    SoulEquipAttr& attr = it->second[static_cast<size_t>(slot - 1)];
    if (attr.slot == slot && attr.type == type && attr.value == value) return;
    attr = SoulEquipAttr{slot, type, value};
    item_soul_attrs_dirty = true;
  }

  void ClearItemSoulAttrs(uint32_t item_id) {
    if (item_soul_attrs.erase(item_id) != 0) item_soul_attrs_dirty = true;
  }

  [[nodiscard]] const ZEquipPendingRefine* ZPendingRefine(
      uint32_t item_id) const {
    const auto it = item_z_refines.find(item_id);
    return it == item_z_refines.end() ? nullptr : &it->second;
  }

  void SetZPendingRefine(uint32_t item_id, uint8_t slot,
                         std::vector<ZEquipAttr> choices) {
    item_z_refines[item_id] = ZEquipPendingRefine{slot, std::move(choices)};
    item_z_refines_dirty = true;
  }

  void ClearZPendingRefine(uint32_t item_id) {
    if (item_z_refines.erase(item_id) != 0) item_z_refines_dirty = true;
  }
  // Formation equipment attribute override for one slot, or a zero attr when
  // the slot uses the deterministic config-derived default.
  [[nodiscard]] FormationEquipAttr ItemFormationAttrOverride(
      uint32_t item_id, uint8_t slot) const {
    const auto it = item_formation_attrs.find(item_id);
    if (it == item_formation_attrs.end() || slot < 1 ||
        slot > kFormationEquipAttrSlots) {
      return FormationEquipAttr{};
    }
    const FormationEquipAttr& attr =
        it->second[static_cast<size_t>(slot - 1)];
    return attr.type == 0 ? FormationEquipAttr{} : attr;
  }

  void SetItemFormationAttr(uint32_t item_id, uint8_t slot, uint8_t type,
                            uint32_t value) {
    if (slot < 1 || slot > kFormationEquipAttrSlots || type == 0) return;
    auto& slots = item_formation_attrs[item_id];
    FormationEquipAttr& attr = slots[static_cast<size_t>(slot - 1)];
    if (attr.slot == slot && attr.type == type && attr.value == value) return;
    attr = FormationEquipAttr{slot, type, value};
    item_formation_attrs_dirty = true;
  }

  void ClearItemFormationState(uint32_t item_id) {
    if (item_formation_attrs.erase(item_id) != 0) {
      item_formation_attrs_dirty = true;
    }
    if (item_formation_refines.erase(item_id) != 0) {
      item_formation_refines_dirty = true;
    }
  }
  // Alpha equipment diamond sockets (M41 slice 32). Slots use the client's wire
  // ids 0x2d..0x2f; diamond ids are item ids (the MVP uid).
  [[nodiscard]] uint32_t AlphaEquipDiamondAt(uint32_t equip_item_id,
                                             uint8_t slot) const {
    if (!IsAlphaEquipDiamondSlot(slot)) return 0;
    const auto it = item_alpha_diamonds.find(equip_item_id);
    if (it == item_alpha_diamonds.end()) return 0;
    return it->second.diamond_ids[static_cast<size_t>(
        slot - kAlphaEquipDiamondSlotMin)];
  }

  // Returns (equip_item_id, wire_slot) for a mounted diamond, or (0, 0).
  [[nodiscard]] std::pair<uint32_t, uint8_t> AlphaEquipDiamondOwner(
      uint32_t diamond_item_id) const {
    if (diamond_item_id == 0) return {0, 0};
    for (const auto& [equip_id, state] : item_alpha_diamonds) {
      for (size_t i = 0; i < state.diamond_ids.size(); ++i) {
        if (state.diamond_ids[i] == diamond_item_id) {
          return {equip_id, static_cast<uint8_t>(kAlphaEquipDiamondSlotMin + i)};
        }
      }
    }
    return {0, 0};
  }

  void SetAlphaEquipDiamond(uint32_t equip_item_id, uint8_t slot,
                            uint32_t diamond_item_id) {
    if (!IsAlphaEquipDiamondSlot(slot) || equip_item_id == 0 ||
        diamond_item_id == 0) {
      return;
    }
    if (AlphaEquipDiamondAt(equip_item_id, slot) == diamond_item_id) {
      const auto [owner, owner_slot] =
          AlphaEquipDiamondOwner(diamond_item_id);
      if (owner == equip_item_id && owner_slot == slot) return;
    }
    bool changed = false;
    for (auto it = item_alpha_diamonds.begin();
         it != item_alpha_diamonds.end();) {
      for (uint32_t& id : it->second.diamond_ids) {
        if (id == diamond_item_id) {
          id = 0;
          changed = true;
        }
      }
      bool any = false;
      for (uint32_t id : it->second.diamond_ids) {
        if (id != 0) {
          any = true;
          break;
        }
      }
      if (!any) {
        it = item_alpha_diamonds.erase(it);
      } else {
        ++it;
      }
    }
    auto& state = item_alpha_diamonds[equip_item_id];
    uint32_t& entry = state.diamond_ids[static_cast<size_t>(
        slot - kAlphaEquipDiamondSlotMin)];
    if (entry != diamond_item_id) {
      entry = diamond_item_id;
      changed = true;
    }
    if (changed) item_alpha_diamonds_dirty = true;
  }

  [[nodiscard]] const FormationEquipPendingRefine* FormationPendingRefine(
      uint32_t item_id) const {
    const auto it = item_formation_refines.find(item_id);
    return it == item_formation_refines.end() ? nullptr : &it->second;
  }

  void SetFormationPendingRefine(uint32_t item_id, uint8_t slot,
                                 std::vector<FormationEquipAttr> choices) {
    item_formation_refines[item_id] =
        FormationEquipPendingRefine{slot, std::move(choices)};
    item_formation_refines_dirty = true;
  }

  void ClearFormationPendingRefine(uint32_t item_id) {
    if (item_formation_refines.erase(item_id) != 0) {
      item_formation_refines_dirty = true;
    }
  }

  // Current role level cap for this role's 转生 rank (see catalog.hpp:
  // 300 at rank 0, 600 after the first 转生).
  [[nodiscard]] uint32_t LevelCap() const;
  // Adds role exp, rolling levels over while the curve allows it.
  void AddExp(uint32_t amount, ExpCurve exp_to_next);
  // Adds exp to one spirit, rolling its level over.
  bool AddGerExp(int64_t ger_id, uint32_t amount, ExpCurve exp_to_next);

  [[nodiscard]] uint8_t TrainerCareerLevel(uint8_t type) const {
    const auto it = trainer_career_levels.find(type);
    return it == trainer_career_levels.end() ? 0 : it->second;
  }
  void SetTrainerCareerLevel(uint8_t type, uint8_t level) {
    if (level == 0) {
      trainer_career_levels.erase(type);
    } else {
      trainer_career_levels[type] = level;
    }
    trainer_prof_dirty = true;
  }
  [[nodiscard]] uint16_t TrainerSkillLevel(uint8_t type) const {
    const auto it = trainer_skill_levels.find(type);
    return it == trainer_skill_levels.end() ? 0 : it->second;
  }
  void SetTrainerSkillLevel(uint8_t type, uint16_t level) {
    if (level == 0) {
      trainer_skill_levels.erase(type);
    } else {
      trainer_skill_levels[type] = level;
    }
    trainer_prof_dirty = true;
  }
  static uint32_t BalanceTrainerKey(uint16_t ger_type, uint8_t position_id) {
    return (static_cast<uint32_t>(ger_type) << 8) | position_id;
  }
  [[nodiscard]] BalanceTrainerPartState GetBalanceTrainerPart(
      uint16_t ger_type, uint8_t position_id) const {
    const auto it = balance_trainer_parts.find(
        BalanceTrainerKey(ger_type, position_id));
    return it == balance_trainer_parts.end() ? BalanceTrainerPartState{}
                                             : it->second;
  }
  void SetBalanceTrainerPart(uint16_t ger_type, uint8_t position_id,
                             uint32_t level, uint32_t exp) {
    const uint32_t key = BalanceTrainerKey(ger_type, position_id);
    if (level == 0 && exp == 0) {
      if (balance_trainer_parts.erase(key) != 0) {
        balance_trainer_parts_dirty = true;
      }
      return;
    }
    BalanceTrainerPartState& state = balance_trainer_parts[key];
    state.level = level;
    state.exp = exp;
    balance_trainer_parts_dirty = true;
  }
  void EnsurePetRaiseDefaults() {
    for (PetRaiseSceneState& scene : pet_raise_scenes) {
      if (scene.status < 1 || scene.status > 3) scene.status = 1;
      if (scene.adv_status < 1 || scene.adv_status > 3) scene.adv_status = 1;
      if (scene.adv_free == 0) scene.adv_free = 1;
    }
    pet_raise_scenes[0].unlocked = 1;
  }
  [[nodiscard]] PetRaisePetState* FindPetRaisePet(uint16_t uid) {
    if (uid == 0) return nullptr;
    for (PetRaisePetState& pet : pet_raise_pets) {
      if (pet.uid == uid) return &pet;
    }
    return nullptr;
  }
  [[nodiscard]] const PetRaisePetState* FindPetRaisePet(uint16_t uid) const {
    if (uid == 0) return nullptr;
    for (const PetRaisePetState& pet : pet_raise_pets) {
      if (pet.uid == uid) return &pet;
    }
    return nullptr;
  }
};

// 聊天（批 5 切片 2）。一行就是 `PM_TalkMessage::read` 的那 11 个字段，读序固定：
// `u8 channel, string roleName, string familyName, u8 familyTitle, u64 timeStamp,
// u32 roleID, u8 vip, string message, u32 head, u8 isMail, u8 location`。
// `timeStamp` 读成 u64 但客户端拿去 `localtime` + 跟 `SocketClient::getServerTime()`
// 相减（`TK_NodeChatInformation::updateTIme @0x…`），所以填的是 **秒**，不是毫秒。
// 历史只活在内存环里（同家园日志）：聊天不入库，重启后从空开始。
struct TalkMessage {
  uint8_t channel = 1;  // 1 = 世界, 2 = 公会
  std::string role_name;
  std::string family_name;
  // 0xFF = 无称号。客户端的 obj_chat_unit1/2.ccbi 没有 m_pTitle 成员，
  // 任何能查到称号模板的 id（含 0）都会让 PM_NodeMsgUnit::onResetWnd
  // 解引用空指针，所以无称号时发 0xFF（getTitleByID 返回 null 会跳过该块）。
  uint8_t family_title = 0xFF;
  uint64_t timestamp = 0;  // Unix 秒
  uint32_t role_id = 0;
  uint8_t vip = 0;
  std::string text;
  uint32_t head_id = 0;
  uint8_t is_mail = 0;
  uint8_t location = 0;
};

struct SessionState {
  uint64_t id = 0;
  std::string peer;
  int64_t account_id = 0;
  int64_t role_id = 0;
  // Name sent by cs_rolename_check: the role-create flow picks the name before
  // it asks for cs_account_create, which itself carries no name.
  std::string pending_role_name;
  // Set once cs_task_get_info (0x4E87) has been answered on this socket: the
  // client's PM_TaskSystemInterface then owns the six lists, so 0x4E8C
  // sc_task_notify_change has something to update. Before that the push is
  // dropped by the server side (see World::PushTaskChange).
  bool task_info_sent = false;
  // Achievement ids (xml/task type 3) whose claimable (status 3) state this
  // socket has already been told about, either through cs_task_get_info or an
  // earlier 0x4E8C push. PM_TaskSystemInterface::updateTask queues the global
  // 成就完成 popup every time a type-3 row with status 3 arrives, so a row is
  // pushed only on its 2 -> 3 transition; statuses below 3 drop the entry so a
  // later transition can announce again. Session-local: client restarts resend
  // cs_task_get_info, which rebuilds the set.
  std::unordered_set<uint32_t> achievement_claimable;
  // Set once cs_gather_manual_info (0x2D59) has been answered on this socket:
  // 0x2D57 sc_gather_manual_update merges into the manager's collect lists, which
  // only exist after that frame. See World::PushPokedexUpdate.
  bool pokedex_info_sent = false;
  // Last tab type requested by cs_gerBook_info (0x5AA1) on this socket: the
  // server pushes a refreshed 0x5AA3 for this tab after an unlock push so an
  // already-open 宝典 window reloads its table.
  uint8_t gerbook_tab = 0;
  [[nodiscard]] bool LoggedIn() const { return role_id != 0; }
};

}  // namespace pkq

#endif  // PKQ_DOMAIN_HPP_
