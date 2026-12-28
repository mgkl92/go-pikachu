// SQLite persistence for the MVP: account / role / ger / item / battle_log.
#ifndef PKQ_REPOSITORY_HPP_
#define PKQ_REPOSITORY_HPP_

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "pkq/domain.hpp"

struct sqlite3;

namespace pkq {

inline constexpr size_t kArenaReplayHistory = 8;

class Repository {
 public:
  Repository() = default;
  ~Repository();
  Repository(const Repository&) = delete;
  Repository& operator=(const Repository&) = delete;

  bool Open(const std::string& path);
  void Close();

  std::optional<Account> FindAccount(const std::string& name);
  std::optional<Account> FindAccountById(int64_t account_id);
  std::optional<Account> FindAccountByToken(const std::string& token);
  std::optional<Account> CreateAccount(const std::string& name, const std::string& token);

  std::optional<Role> LoadRoleByAccount(int64_t account_id);
  // Friend-home queries (0x4eef / 0x4f04 / 0x4eff / 0x4efc) need a target role
  // that may not be logged in; this loads the same full Role a login would.
  std::optional<Role> LoadRoleById(int64_t role_id);
  // Used when a socket reaches the game protocol without cs_account_login (the
  // forced loading scene opens a fresh socket and never logs in). Single-player
  // server: any persisted role is better than the one-byte "no role" reply.
  std::optional<Role> LoadFirstRole();

  // 竞技场 ladder (M13 slice 5.1). Every persisted role except the caller is a
  // possible opponent now that the server is not single-role any more, so 0x2A32
  // reads a roster instead of only the fabricated ladder. One join keeps it to a
  // single query: the list needs a card (name/level/rank) plus each rival's
  // spirits for its 战力 number, and a fight needs the rival's front spirit right
  // away. `gers` is ordered by ger id, i.e. gers.front() is the one that fights.
  struct ArenaRival {
    int64_t role_id = 0;
    std::string name;
    uint16_t level = 1;
    uint16_t pvp_rank = 0;
    uint16_t pvp_best_rank = 0;
    std::vector<std::pair<uint32_t, uint16_t>> gers;  // (type_id, level)
  };
  std::vector<ArenaRival> LoadArenaRivals(int64_t exclude_role_id);
  // A real PvP win moves the beaten role down, and that role is usually offline,
  // so the swap cannot go through SaveRole (which would need the whole row and
  // would rewrite items/mail for a two-column change).
  bool SetRolePvpRank(int64_t role_id, uint16_t pvp_rank, uint16_t pvp_best_rank);
  // PVP 前八战报 / 回放 (M13 13.7, schema v60). The client's 0x2A37 list rows
  // carry two names, a rank, a u64 report uid and a u32 timestamp; 0x2A39 asks
  // for the stored structDatas replay behind that uid. The feed is global and
  // bounded to the newest kArenaReplayHistory rows.
  struct ArenaReplay {
    uint64_t uid = 0;
    std::string winner_name;
    std::string loser_name;
    uint16_t winner_rank = 0;
    uint32_t created_at = 0;
  };
  uint64_t AppendArenaReplay(int64_t role_id, const std::string& winner_name,
                             const std::string& loser_name,
                             uint16_t winner_rank, uint32_t created_at,
                             const std::vector<uint8_t>& replay);
  std::vector<ArenaReplay> LoadRecentArenaReplays();
  std::optional<std::vector<uint8_t>> LoadArenaReplay(uint64_t uid);
  // 飞机赛季排行榜 (0x3a01). Only roles that signed up for the plane war have a
  // `karos` row, and `damage` is cumulative (Role::KarosToday only resets the
  // daily challenge/buy counters), so it doubles as the season score. Win/loss
  // counts are not part of this server's model and stay 0 in the frame.
  struct KarosRankRow {
    int64_t role_id = 0;
    std::string name;
    uint16_t level = 1;
    uint32_t damage = 0;
  };
  std::vector<KarosRankRow> LoadKarosRankBoard();

  // 好友送体力 (batch 5 slice 3, schema v35). A friend is every other persisted
  // role, exactly like the arena roster, so no 申请/同意 flow is needed. Only the
  // per-day per-pair flags have to be stored:
  //   sent    — I already gave this friend energy today (his row renders
  //             canSendEnergy = 2, TK_DataFriend::setCanSendEnergy @+0x5a)
  //   pending — this friend gave me energy today and I have not claimed it yet
  //             (canGiveEnergy = 1; sc_friend_send_energy_me 0x2ddf sets it)
  // Today's send/claim counters live in role_daily (keys 6 and 7) instead: they
  // are plain "how many times today" numbers, which is what that table is for.
  struct FriendEnergy {
    bool sent = false;
    bool pending = false;
  };
  // Today's flags of one owner, keyed by the other role's id.
  std::map<int64_t, FriendEnergy> LoadFriendEnergy(int64_t owner_id, int64_t day);
  // Upserts one pair. The pending side is written for a friend who may be
  // offline, which is why this cannot go through SaveRole.
  bool SetFriendEnergy(int64_t owner_id, int64_t day, int64_t other_id,
                       const FriendEnergy& state);
  // Rows of previous days are dead weight; call this on the first write of a day.
  bool PurgeFriendEnergyBefore(int64_t day);

  // World-boss season state. It has to outlive the process: the leaderboard is
  // what 0x307D renders, and the claim flag is what keeps a restart from paying
  // the reward a second time.
  struct WorldBossEntry {
    int64_t role_id = 0;
    std::string name;
    uint64_t damage = 0;
    bool claimed = false;
  };
  std::vector<WorldBossEntry> LoadWorldBoss();
  bool SaveWorldBoss(const WorldBossEntry& entry);
  bool ResetWorldBoss();                 // new season: drop every damage/claim row
  // New season: the 勇气鼓舞 percent belongs to the boss that was fought, so
  // every role's buff drops back to 0 with the board.
  bool ResetNanmBuffs();
  // Everything about the season that is not per role. Keeping end_time here
  // stops a restart from handing out a fresh hour, and last_hitter_role_id keeps
  // the report's 最后一击 row pointing at the role that really fought last.
  struct WorldBossSeason {
    int64_t end_time = 0;                // unix seconds, 0 = never written
    int64_t last_hitter_role_id = 0;
    // Season parameters (schema v3). Defaults match the values that used to be
    // compile-time constants in world.hpp, so an upgraded row behaves the same.
    // max_hp 0 = "derive from xml/general" (World::NanmMaxHp); schema v12
    // rewrites the old 1,000,000 placeholder to it.
    uint32_t boss_type = 5020;
    uint16_t boss_level = 10;
    uint64_t max_hp = 0;
    uint32_t duration = 3600;
    int64_t reward_gold = 5000;
  };
  [[nodiscard]] WorldBossSeason LoadWorldBossSeason();
  bool SaveWorldBossSeason(const WorldBossSeason& season);
  // 龙穴 islands are one shared HP bar per island, not one per role: the war map
  // is the same for everyone, so the pools live outside the `dragon` row. Keyed by
  // the wire targID (island slot 1..5, or 6 for 大boss), which is what the attack
  // command carries. Only slots somebody actually hit have a row; the rest read full.
  struct DragonIslandPool {
    uint32_t targ_id = 0;
    uint64_t max_hp = 0;
    uint64_t now_hp = 0;
  };
  std::vector<DragonIslandPool> LoadDragonIslands();
  bool SaveDragonIsland(const DragonIslandPool& pool);
  // 公会 (schema v33) is world-level state like the island pools: one `guild`
  // row plus its `guild_member` rows. LoadGuilds reads both in one pass (members
  // are appended to their guild, ordered by join time) so World only has to build
  // its id/name indexes; the save helpers are called right after a create, a
  // join and a leave/disband.
  std::vector<Guild> LoadGuilds();
  bool SaveGuild(Guild& guild);          // assigns guild.id on insert
  // 联系GM (110, schema v50): every accepted feedback row is kept for the GM
  // inbox. The latest timestamp for a role is the server-side 600s throttle
  // (the client keeps its own FeedBackTime too, but a restart must not forget).
  bool SaveFeedback(int64_t role_id, const std::string& title,
                    const std::string& content, int64_t created_at);
  std::optional<int64_t> LastFeedbackAt(int64_t role_id);
  bool SaveGuildMember(const GuildMember& member, int64_t guild_id);
  bool DeleteGuildMember(int64_t role_id);
  bool DeleteGuild(int64_t guild_id);    // also drops the guild's member rows
  bool CreateRole(Role* role);           // assigns id, persists role + gers + items
  bool SaveRole(Role& role);             // role row + gers + items in one transaction;
                                         // gers with id==0 are INSERTed and get rowids
  // Atomic branch replacement (cs_pinkger_branch_up_rank 0x35fd): SaveRole
  // plus, after SaveGers assigns the new rowid at new_ger_index, move every
  // reference to old_ger_id (formation, mirage team, medals, ger crystals) to
  // the new id and unequip the old spirit. Rolls back as one transaction.
  bool SaveRoleReplacingGer(Role& role, int64_t old_ger_id,
                            size_t new_ger_index);

  int64_t InsertBattle(int64_t role_id, uint32_t stage_id, uint64_t seed, bool win);
  // Writes one mail row for a role that may not be loaded (the mail payout
  // channel delivers to offline roles). Assigns mail.id, like SaveRole does.
  bool InsertMail(int64_t role_id, Mail& mail);

 private:
  bool Exec(const char* sql);
  // Versioned schema: Open() walks Migrate() so an old database file upgrades
  // in place instead of forcing a rebuild. See M7_PERSISTENCE.md (P0-2).
  void CheckIntegrity();                  // PRAGMA quick_check, log-only
  [[nodiscard]] int UserVersion();
  bool SetUserVersion(int version);
  bool Migrate();
  std::optional<Role> LoadRoleWithQuery(const char* sql, int64_t key);
  bool SaveRoleImpl(Role& role, int64_t replaced_ger_id,
                    size_t replacement_index);
  bool SaveGers(Role& role);             // INSERTs gers with id==0 and assigns rowids
  bool SaveItems(const Role& role);
  bool SaveMedals(Role& role);           // upserts/deletes medal instances, same transaction
  bool SaveMedalStates(const Role& role);    // rewrites seen handbook item ids
  bool SaveMedalTasks(const Role& role);     // rewrites claimed medal task ids
  bool SaveMedalProgress(const Role& role);  // v86 cumulative battle damage
  bool SaveTalents(const Role& role);        // rewrites talent frontiers + buy times
  bool SaveTrainer(const Role& role);        // upserts role_trainer (v57)
  bool SaveMirageTeam(Role& role);           // rewrites role_mirage_team (v58)
  bool SaveTrainerProf(const Role& role);    // rewrites role_trainer_prof (v59)
  bool SaveBrood(const Role& role);          // rewrites role_brood (v78)
  bool SaveBalanceTrainer(const Role& role);  // rewrites role_balance_trainer (v79)
  bool SavePetRaise(const Role& role);        // rewrites role_pet_raise* (v80)
  bool SaveTeamTags(const Role& role);        // rewrites role_team_tag* (v81)
  bool SaveGerSkins(const Role& role);        // rewrites role_ger_skin (v82)
  bool SaveSpecialTraining(const Role& role);  // rewrites role_special_training* (v83)
  bool SaveDoubleBattle(const Role& role);    // rewrites role_double_battle* (v84)
  bool SaveBounty(const Role& role);          // rewrites role_bounty* (v85)
  // 装备槽 (schema v52): rewrites item_equip when equips_dirty is set and
  // prunes rows whose item/ger vanished.
  bool SaveEquips(Role& role);
  // 装备强化等级 (schema v62): rewrites item_level when item_levels_dirty is
  // set; level 1 is implicit and rows for vanished items are pruned.
  bool SaveItemLevels(const Role& role);
  // 装备附魔 (schema v63): rewrites item_enchant when item_enchants_dirty is
  // set; unenchanted/invalid items have no row.
  bool SaveItemEnchants(const Role& role);
  // 粉色装备升星 (schema v64): rewrites item_up_star when item_up_stars_dirty
  // is set; un-up-starred/invalid items have no row.
  bool SaveItemUpStars(const Role& role);
  // 装备升品 (schema v65): rewrites item_rank when item_ranks_dirty is set;
  // un-ranked/invalid items have no row.
  bool SaveItemRanks(const Role& role);
  // 传奇锻造等级 (schema v66): rewrites item_legend when item_legends_dirty
  // is set; unrefined/invalid items have no row.
  bool SaveItemLegends(const Role& role);
  bool SaveItemExps(const Role& role);
  bool SaveItemRankOverTims(const Role& role);
  // Z 纯晶 (schema v70): per-slot attribute overrides (`item_z_attr`) and
  // pending refine candidates (`item_z_refine`), rewarmed inside SaveRole.
  bool SaveItemZAttrs(const Role& role);
  bool SaveItemZRefines(const Role& role);
  // Formation equipment (schema v71): per-slot attribute overrides
  // (`item_formation_attr`) and pending refine candidates.
  bool SaveItemFormationAttrs(const Role& role);
  bool SaveItemFormationRefines(const Role& role);
  // Alpha equipment diamond sockets (schema v73): one row per inlaid slot in
  // `item_alpha_diamond`, rewritten inside SaveRole.
  bool SaveItemAlphaDiamonds(const Role& role);
  // Alpha equipment ranks (schema v74): one row per ranked Type 125..130 item
  // in `item_alpha_rank`, rewritten inside SaveRole.
  bool SaveItemAlphaRanks(const Role& role);
  // Alpha equipment souls (schema v75): one row per souled Type 125..130 item
  // in `item_alpha_soul`, rewritten inside SaveRole.
  bool SaveItemAlphaSouls(const Role& role);
  // 灵源装备词条 (schema v77): one row per filled slot in `item_soul_attr`,
  // rewritten inside SaveRole.
  bool SaveItemSoulAttrs(const Role& role);
  // Per-spirit crystals (schema v76): one row per non-default crystal in
  // `ger_crystal`, rewritten inside SaveRole.
  bool SaveGerCrystals(const Role& role);
  // 布阵槽位 (schema v53): rewrites role_formation(role_id,pos,ger_id) when
  // formation_dirty is set; ValidateSave prunes stale spirits first.
  bool SaveFormation(Role& role);
  bool SaveDungeonClears(const Role& role);  // upserts dungeon_clear inside SaveRole's transaction
  bool SaveChapterRewards(const Role& role);  // upserts chapter_reward, same transaction
  bool SaveDungeonAttempts(const Role& role);  // upserts dungeon_attempt, same transaction
  bool SaveShopPurchases(const Role& role);   // upserts shop_purchase, same transaction
  bool SaveShopState(const Role& role);       // shop_refresh + shop_limit_use, same transaction
  bool SaveMails(Role& role);                // insert/update/delete mail, same transaction
  bool SaveDojangClears(const Role& role);   // upserts dojang_clear, same transaction
  // 图鉴宝箱 (schema v27): upserts the paid xml/pokedex_reward ids, same
  // transaction. Only claimed boxes are stored.
  bool SavePokedexBoxes(const Role& role);
  bool SaveHandbookClaims(const Role& role);
  // 成长主线任务 (schema v44): upserts the paid xml/maintasks ids, same
  // transaction. Only claims are stored; the current task is the first
  // unclaimed row of the table.
  bool SaveMaintaskClaims(const Role& role);
  bool SaveHandbookReads(const Role& role);
  // role_flag (schema v39): common flag map (kind 1) and main-task flag map
  // (kind 2), upserted inside SaveRole's transaction.
  bool SaveRoleFlags(const Role& role);
  // 家园 (schema v29): one homeland row (stage + 悬赏胜率) and one homeland_build
  // row per building, same transaction.
  bool SaveHomeland(const Role& role);
  bool SaveHomelandMachines(const Role& role);
  // 家园首领 (schema v61): one role_homeboss row, same transaction.
  bool SaveHomeBoss(const Role& role);
  bool SaveHomeTasks(const Role& role);
  bool SaveHomeCirrus(const Role& role);
  // 龙穴 (schema v31): one dragon row per role holding the daily counters, the box
  // bitmask and the war record, same transaction.
  bool SaveDragon(const Role& role);
  // 飞机 (schema v34): the 报名 marker, the daily counters and the occupied mine.
  bool SaveKaros(const Role& role);
  bool SaveDojangDaily(const Role& role);    // upserts the role's dojang_daily row
  bool SaveDailySigns(const Role& role);     // inserts the signed days, same transaction
  // 新签到 slice 3: the 7-day counters + last feed day (dsign_progress) and the
  // claimed months (dsign_month), same transaction.
  bool SaveDailySignProgress(const Role& role);
  // 旧签到 (schema v47): the month's signed-day count and the claimed cumulative
  // thresholds, upserted inside SaveRole's transaction.
  bool SaveLegacySign(const Role& role);
  // 任务 (schema v22): upserts the claimed rows of the `task` table, same
  // transaction. Only claims are stored; see TaskRecord in domain.hpp.
  bool SaveTaskClaims(const Role& role);
  // 每日计数器 (schema v24): rewrites the role's rows (they are pruned to the
  // current day, so a DELETE + INSERT keeps the table at a handful of rows),
  // same transaction.
  bool SaveDailyCounters(const Role& role);
  bool LoadGers(Role* role);
  bool LoadItems(Role* role);
  bool LoadMedals(Role* role);
  bool LoadMedalStates(Role* role);
  bool LoadMedalTasks(Role* role);
  bool LoadMedalProgress(Role* role);
  bool LoadTalents(Role* role);
  bool LoadTrainer(Role* role);
  bool LoadMirageTeam(Role* role);
  bool LoadTrainerProf(Role* role);
  bool LoadBrood(Role* role);
  bool LoadBalanceTrainer(Role* role);
  bool LoadPetRaise(Role* role);
  bool LoadTeamTags(Role* role);
  bool LoadGerSkins(Role* role);
  bool LoadSpecialTraining(Role* role);
  bool LoadDoubleBattle(Role* role);
  bool LoadBounty(Role* role);
  bool LoadEquips(Role* role);
  bool LoadItemLevels(Role* role);
  bool LoadItemEnchants(Role* role);
  bool LoadItemUpStars(Role* role);
  bool LoadItemRanks(Role* role);
  bool LoadItemLegends(Role* role);
  bool LoadItemExps(Role* role);
  bool LoadItemRankOverTims(Role* role);
  bool LoadItemZAttrs(Role* role);
  bool LoadItemZRefines(Role* role);
  bool LoadItemFormationAttrs(Role* role);
  bool LoadItemFormationRefines(Role* role);
  bool LoadItemAlphaDiamonds(Role* role);
  bool LoadItemAlphaRanks(Role* role);
  bool LoadItemAlphaSouls(Role* role);
  bool LoadItemSoulAttrs(Role* role);
  bool LoadGerCrystals(Role* role);
  bool LoadFormation(Role* role);
  bool LoadDungeonClears(Role* role);
  bool LoadChapterRewards(Role* role);
  bool LoadDungeonAttempts(Role* role);
  bool LoadShopPurchases(Role* role);
  bool LoadShopState(Role* role);
  bool LoadMails(Role* role);
  bool LoadDojangClears(Role* role);
  bool LoadPokedexBoxes(Role* role);
  bool LoadHandbookClaims(Role* role);
  bool LoadMaintaskClaims(Role* role);
  bool LoadHandbookReads(Role* role);
  bool LoadRoleFlags(Role* role);
  bool LoadHomeland(Role* role);
  bool LoadHomelandMachines(Role* role);
  bool LoadHomeBoss(Role* role);
  bool LoadHomeTasks(Role* role);
  bool LoadHomeCirrus(Role* role);
  bool LoadDragon(Role* role);
  bool LoadKaros(Role* role);           // 飞机 counters (schema v34)
  bool LoadGuildId(Role* role);         // membership lives in guild_member
  bool LoadDojangDaily(Role* role);
  bool LoadDailySigns(Role* role);
  bool LoadDailySignProgress(Role* role);
  bool LoadLegacySign(Role* role);
  bool LoadTaskClaims(Role* role);
  bool LoadDailyCounters(Role* role);

  sqlite3* db_ = nullptr;
};

}  // namespace pkq

#endif  // PKQ_REPOSITORY_HPP_
