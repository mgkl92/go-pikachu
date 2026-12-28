#include "pkq/repository.hpp"

#include <sqlite3.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <algorithm>
#include <unordered_set>
#include <vector>

namespace pkq {
namespace {

// Schema v1: the layout every database before the version stamp already has
// (the CREATE TABLE IF NOT EXISTS script below is idempotent, so it also tops up
// anything an older binary left out).
constexpr const char* kSchema = R"SQL(
CREATE TABLE IF NOT EXISTS account(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  name TEXT NOT NULL UNIQUE,
  token TEXT NOT NULL,
  created_at INTEGER NOT NULL DEFAULT (strftime('%s','now')));
CREATE TABLE IF NOT EXISTS role(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  account_id INTEGER NOT NULL REFERENCES account(id),
  name TEXT NOT NULL,
  level INTEGER NOT NULL DEFAULT 1,
  exp INTEGER NOT NULL DEFAULT 0,
  gold INTEGER NOT NULL DEFAULT 0,
  diamond INTEGER NOT NULL DEFAULT 0,
  energy INTEGER NOT NULL DEFAULT 120,
  highest_stage INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS ger(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  role_id INTEGER NOT NULL REFERENCES role(id),
  type_id INTEGER NOT NULL,
  star INTEGER NOT NULL DEFAULT 0,
  level INTEGER NOT NULL DEFAULT 1,
  exp INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS item(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  role_id INTEGER NOT NULL REFERENCES role(id),
  item_id INTEGER NOT NULL,
  count INTEGER NOT NULL DEFAULT 0,
  UNIQUE(role_id, item_id));
CREATE TABLE IF NOT EXISTS battle_log(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  role_id INTEGER NOT NULL,
  stage_id INTEGER NOT NULL,
  seed INTEGER NOT NULL,
  win INTEGER NOT NULL,
  created_at INTEGER NOT NULL DEFAULT (strftime('%s','now')));
CREATE TABLE IF NOT EXISTS world_boss(
  role_id INTEGER PRIMARY KEY,
  name TEXT NOT NULL,
  damage INTEGER NOT NULL DEFAULT 0,
  claimed INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS world_boss_season(
  id INTEGER PRIMARY KEY CHECK(id = 1),
  end_time INTEGER NOT NULL,
  last_hitter_role_id INTEGER NOT NULL DEFAULT 0);
CREATE UNIQUE INDEX IF NOT EXISTS idx_account_name ON account(name);
CREATE INDEX IF NOT EXISTS idx_ger_role ON ger(role_id);
)SQL";

}  // namespace

Repository::~Repository() { Close(); }

// The highest schema version this binary understands. Every bump needs a step in
// Migrate(), an assertion in tools/persistence_check.py and a row in
// M7_PERSISTENCE.md.
constexpr int kSchemaVersion = 86;

namespace {

std::string EncodeAwakeSkills(const std::array<uint16_t, 5>& skills) {
  std::string out;
  for (size_t i = 0; i < skills.size(); ++i) {
    if (i != 0) out.push_back(',');
    out += std::to_string(skills[i]);
  }
  return out;
}

void DecodeAwakeSkills(const char* text,
                       std::array<uint16_t, 5>* out) {
  out->fill(0);
  if (text == nullptr) return;
  size_t slot = 0;
  const char* p = text;
  while (*p != '\0' && slot < out->size()) {
    char* end = nullptr;
    const unsigned long value = std::strtoul(p, &end, 10);
    if (end == p) break;
    if (value <= 0xFFFF) (*out)[slot] = static_cast<uint16_t>(value);
    ++slot;
    p = end;
    if (*p == ',') ++p;
  }
}

std::string EncodeAwakeResets(const std::array<std::vector<uint16_t>, 5>& resets) {
  std::string out;
  for (size_t i = 0; i < resets.size(); ++i) {
    if (resets[i].empty()) continue;
    if (!out.empty()) out.push_back(';');
    out += std::to_string(i + 1);
    out.push_back(':');
    for (size_t j = 0; j < resets[i].size(); ++j) {
      if (j != 0) out.push_back(',');
      out += std::to_string(resets[i][j]);
    }
  }
  return out;
}

void DecodeAwakeResets(const char* text,
                       std::array<std::vector<uint16_t>, 5>* out) {
  for (auto& list : *out) list.clear();
  if (text == nullptr) return;
  const char* p = text;
  while (*p != '\0') {
    char* end = nullptr;
    const unsigned long slot = std::strtoul(p, &end, 10);
    if (end == p) break;
    p = end;
    if (*p != ':') break;
    ++p;
    if (slot < 1 || slot > 5) break;
    std::vector<uint16_t>& list = (*out)[slot - 1];
    while (*p != '\0' && *p != ';') {
      const unsigned long value = std::strtoul(p, &end, 10);
      if (end == p) break;
      if (value <= 0xFFFF) list.push_back(static_cast<uint16_t>(value));
      p = end;
      if (*p == ',') ++p;
    }
    if (*p == ';') ++p;
  }
}

}  // namespace

bool Repository::Open(const std::string& path) {
  Close();
  if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
    std::fprintf(stderr, "[db] open failed: %s\n", sqlite3_errmsg(db_));
    Close();
    return false;
  }
  // journal_mode lives in the file, but foreign_keys is a per-connection
  // setting: it has to be re-enabled on every open, whatever the version.
  if (!Exec("PRAGMA journal_mode=WAL") || !Exec("PRAGMA foreign_keys=ON")) {
    Close();
    return false;
  }
  if (!Migrate()) {
    Close();
    return false;
  }
  CheckIntegrity();
  return true;
}


void Repository::Close() {
  if (db_ != nullptr) {
    sqlite3_close(db_);
    db_ = nullptr;
  }
}

bool Repository::Exec(const char* sql) {
  char* error = nullptr;
  if (sqlite3_exec(db_, sql, nullptr, nullptr, &error) != SQLITE_OK) {
    std::fprintf(stderr, "[db] exec failed: %s\n", error == nullptr ? "?" : error);
    sqlite3_free(error);
    return false;
  }
  return true;
}

namespace {

struct Statement {
  sqlite3_stmt* stmt = nullptr;
  Statement(sqlite3* db, const char* sql) { sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr); }
  ~Statement() { if (stmt) sqlite3_finalize(stmt); }
  Statement(const Statement&) = delete;
  Statement& operator=(const Statement&) = delete;

  void BindText(int index, const std::string& value) {
    sqlite3_bind_text(stmt, index, value.c_str(), -1, SQLITE_TRANSIENT);
  }
  void BindInt64(int index, int64_t value) { sqlite3_bind_int64(stmt, index, value); }
  void BindInt(int index, int value) { sqlite3_bind_int(stmt, index, value); }
};

Account ReadAccount(sqlite3_stmt* stmt) {
  Account account;
  account.id = sqlite3_column_int64(stmt, 0);
  const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
  const auto* token = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
  account.name = name == nullptr ? "" : name;
  account.token = token == nullptr ? "" : token;
  return account;
}

// The two reward maps of a mail are stored as "id:count,id:count" in one TEXT
// column each. They hold a handful of entries at most, so a flat list is easier
// to inspect with sqlite3 than a second table would be.
std::string EncodeStacks(const std::vector<ItemStack>& stacks) {
  std::string out;
  for (const ItemStack& stack : stacks) {
    if (!out.empty()) out.push_back(',');
    out += std::to_string(stack.item_id);
    out.push_back(':');
    out += std::to_string(stack.count);
  }
  return out;
}

std::vector<ItemStack> DecodeStacks(const char* text) {
  std::vector<ItemStack> stacks;
  if (text == nullptr) return stacks;
  const std::string raw(text);
  size_t pos = 0;
  while (pos < raw.size()) {
    const size_t end = raw.find(',', pos);
    const std::string entry = raw.substr(pos, end == std::string::npos ? end : end - pos);
    const size_t colon = entry.find(':');
    if (colon != std::string::npos) {
      ItemStack stack;
      stack.item_id = static_cast<uint32_t>(std::strtoul(entry.substr(0, colon).c_str(), nullptr, 10));
      stack.count = static_cast<uint32_t>(std::strtoul(entry.substr(colon + 1).c_str(), nullptr, 10));
      if (stack.item_id != 0 && stack.count != 0) stacks.push_back(stack);
    }
    if (end == std::string::npos) break;
    pos = end + 1;
  }
  return stacks;
}

}  // namespace

int Repository::UserVersion() {
  Statement stmt(db_, "PRAGMA user_version");
  return sqlite3_step(stmt.stmt) == SQLITE_ROW ? sqlite3_column_int(stmt.stmt, 0) : 0;
}

bool Repository::SetUserVersion(int version) {
  // PRAGMAs cannot take bound parameters and the value is an int we formatted
  // ourselves, so concatenation is safe here.
  const std::string sql = "PRAGMA user_version = " + std::to_string(version);
  Statement stmt(db_, sql.c_str());
  return sqlite3_step(stmt.stmt) == SQLITE_DONE;
}

bool Repository::Migrate() {
  const int from = UserVersion();
  if (from > kSchemaVersion) {
    std::fprintf(stderr, "[db] schema version %d is newer than this binary (%d)\n",
                 from, kSchemaVersion);
    return false;
  }
  int version = from;
  // v0 -> v1. A brand-new file and every pre-stamp database both land here: the
  // script creates what is missing and leaves what exists alone.
  if (version < 1) {
    if (!Exec(kSchema)) return false;
    version = 1;
    if (!SetUserVersion(version)) return false;
  }
  // v1 -> v2: energy bookkeeping for the offline regeneration (P0-3). Old rows
  // get 0, which the regeneration treats as "the clock never ran".
  if (version < 2) {
    if (!Exec("ALTER TABLE role ADD COLUMN energy_updated_at INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    version = 2;
    if (!SetUserVersion(version)) return false;
  }
  // v2 -> v3: the season's own parameters. They used to be compile-time
  // constants, so changing the boss meant rebuilding the server.
  if (version < 3) {
    const char* const kSeasonColumns[] = {
        "ALTER TABLE world_boss_season ADD COLUMN boss_type INTEGER NOT NULL DEFAULT 5020",
        "ALTER TABLE world_boss_season ADD COLUMN boss_level INTEGER NOT NULL DEFAULT 10",
        "ALTER TABLE world_boss_season ADD COLUMN max_hp INTEGER NOT NULL DEFAULT 1000000",
        "ALTER TABLE world_boss_season ADD COLUMN duration INTEGER NOT NULL DEFAULT 3600",
        "ALTER TABLE world_boss_season ADD COLUMN reward_gold INTEGER NOT NULL DEFAULT 5000",
    };
    for (const char* sql : kSeasonColumns) {
      if (!Exec(sql)) return false;
    }
    version = 3;
    if (!SetUserVersion(version)) return false;
  }
  // v3 -> v4: the star rating of every cleared stage. It is its own table
  // because a replay can beat the old result and only the best one counts.
  if (version < 4) {
    if (!Exec("CREATE TABLE IF NOT EXISTS stage_clear("
              "role_id INTEGER NOT NULL,"
              "stage_id INTEGER NOT NULL,"
              "stars INTEGER NOT NULL DEFAULT 0,"
              "best_rounds INTEGER NOT NULL DEFAULT 0,"
              "updated_at INTEGER NOT NULL DEFAULT (strftime('%s','now')),"
              "PRIMARY KEY(role_id, stage_id))")) {
      return false;
    }
    version = 4;
    if (!SetUserVersion(version)) return false;
  }
  // v4 -> v5: ratings moved from chapters to dungeons. The v4 rows were keyed by
  // chapter id (1001...) and can never match a dungeon id (30001...), so they
  // are dropped instead of being translated: only this binary ever wrote them
  // and the demo database has none.
  if (version < 5) {
    if (!Exec("DROP TABLE IF EXISTS stage_clear")) return false;
    if (!Exec("CREATE TABLE IF NOT EXISTS dungeon_clear("
              "role_id INTEGER NOT NULL,"
              "dungeon_id INTEGER NOT NULL,"
              "stars INTEGER NOT NULL DEFAULT 0,"
              "best_rounds INTEGER NOT NULL DEFAULT 0,"
              "updated_at INTEGER NOT NULL DEFAULT (strftime('%s','now')),"
              "PRIMARY KEY(role_id, dungeon_id))")) {
      return false;
    }
    version = 5;
    if (!SetUserVersion(version)) return false;
  }
  // v5 -> v6: chapter star boxes. `claimed` is a bitmask (bit 0 = box 1) that is
  // sent back as PM_ChapterRewardState.rewardState.
  if (version < 6) {
    if (!Exec("CREATE TABLE IF NOT EXISTS chapter_reward("
              "role_id INTEGER NOT NULL,"
              "chapter_id INTEGER NOT NULL,"
              "claimed INTEGER NOT NULL DEFAULT 0,"
              "updated_at INTEGER NOT NULL DEFAULT (strftime('%s','now')),"
              "PRIMARY KEY(role_id, chapter_id))")) {
      return false;
    }
    version = 6;
    if (!SetUserVersion(version)) return false;
  }
  // v6 -> v7: the per-chapter boss box (xml/chapter/boss_reward) is claimed once
  // and shares the chapter_reward row with the star-box bitmask.
  if (version < 7) {
    if (!Exec("ALTER TABLE chapter_reward ADD COLUMN boss_claimed INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    version = 7;
    if (!SetUserVersion(version)) return false;
  }
  // v7 -> v8: per-dungeon daily attempts (`maxtimes`). `day` is the local date
  // the counters belong to, so a new day just resets them on read.
  if (version < 8) {
    if (!Exec("CREATE TABLE IF NOT EXISTS dungeon_attempt("
              "role_id INTEGER NOT NULL,"
              "dungeon_id INTEGER NOT NULL,"
              "day INTEGER NOT NULL DEFAULT 0,"
              "used INTEGER NOT NULL DEFAULT 0,"
              "reset_times INTEGER NOT NULL DEFAULT 0,"
              "updated_at INTEGER NOT NULL DEFAULT (strftime('%s','now')),"
              "PRIMARY KEY(role_id, dungeon_id))")) {
      return false;
    }
    version = 8;
    if (!SetUserVersion(version)) return false;
  }
  if (version < 9) {
    if (!Exec("ALTER TABLE role ADD COLUMN energy_buy_times INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    version = 9;
    if (!SetUserVersion(version)) return false;
  }
  // v9 -> v10: shop purchase counters. `BuyNum` in xml/shop/goods caps how many
  // units a role may buy; the client asks for the counters with cs_shop_buy_num
  // (0x29CD) while loading, so they have to outlive a restart.
  if (version < 10) {
    if (!Exec("CREATE TABLE IF NOT EXISTS shop_purchase("
              "role_id INTEGER NOT NULL,"
              "goods_id INTEGER NOT NULL,"
              "bought INTEGER NOT NULL DEFAULT 0,"
              "updated_at INTEGER NOT NULL DEFAULT (strftime('%s','now')),"
              "PRIMARY KEY(role_id, goods_id))")) {
      return false;
    }
    version = 10;
    if (!SetUserVersion(version)) return false;
  }
  // v10 -> v11: the mailbox. A mail is owned by a role, carries its template id
  // (xml/email_system) and its two reward maps, and is deleted once claimed, so
  // the table only ever holds what cs_mail_info still has to hand out.
  if (version < 11) {
    if (!Exec("CREATE TABLE IF NOT EXISTS mail("
              "id INTEGER PRIMARY KEY AUTOINCREMENT,"
              "role_id INTEGER NOT NULL,"
              "box INTEGER NOT NULL DEFAULT 1,"
              "tid INTEGER NOT NULL DEFAULT 0,"
              "title TEXT NOT NULL DEFAULT '',"
              "content TEXT NOT NULL DEFAULT '',"
              "send_time INTEGER NOT NULL DEFAULT 0,"
              "expire_time INTEGER NOT NULL DEFAULT 0,"
              "is_read INTEGER NOT NULL DEFAULT 0,"
              "items TEXT NOT NULL DEFAULT '',"
              "gers TEXT NOT NULL DEFAULT '',"
              "created_at INTEGER NOT NULL DEFAULT (strftime('%s','now')))")) {
      return false;
    }
    if (!Exec("CREATE INDEX IF NOT EXISTS idx_mail_role ON mail(role_id)")) return false;
    version = 11;
    if (!SetUserVersion(version)) return false;
  }
  // v11 -> v12: the world-boss HP pool becomes table derived. The old column
  // default was a 1,000,000 placeholder that no xml row carried; 0 now means
  // "derive from xml/general" (World::NanmMaxHp). Only the placeholder is
  // rewritten, so a deliberately pinned pool survives.
  if (version < 12) {
    if (!Exec("UPDATE world_boss_season SET max_hp = 0 WHERE max_hp = 1000000")) {
      return false;
    }
    version = 12;
    if (!SetUserVersion(version)) return false;
  }
  // v12 -> v13: 道馆 progress. The panel only shows three states per chapter
  // (locked / open / passed) and the chain opens the next one off `passed`, so
  // one row per beaten chapter is all that has to survive a restart.
  if (version < 13) {
    if (!Exec("CREATE TABLE IF NOT EXISTS dojang_clear("
              "role_id INTEGER NOT NULL,"
              "chapter_id INTEGER NOT NULL,"
              "cleared_at INTEGER NOT NULL DEFAULT (strftime('%s','now')),"
              "PRIMARY KEY(role_id, chapter_id))")) {
      return false;
    }
    version = 13;
    if (!SetUserVersion(version)) return false;
  }
  // v13 -> v14: 道馆's daily counters. The panel shows 剩余扫荡次数 and
  // 今日已买/可买次数; both are a daily allowance, so the row is keyed by role and
  // carries the local date it belongs to (`day`, YYYYMMDD). `bought` is already
  // here so cs_battle_dojang_buy does not need another migration. A row from an
  // older day reads as zero usage on every load.
  if (version < 14) {
    if (!Exec("CREATE TABLE IF NOT EXISTS dojang_daily("
              "role_id INTEGER NOT NULL,"
              "day INTEGER NOT NULL DEFAULT 0,"
              "sweeps_used INTEGER NOT NULL DEFAULT 0,"
              "bought INTEGER NOT NULL DEFAULT 0,"
              "updated_at INTEGER NOT NULL DEFAULT (strftime('%s','now')),"
              "PRIMARY KEY(role_id))")) {
      return false;
    }
    version = 14;
    if (!SetUserVersion(version)) return false;
  }
  // v14 -> v15: tutorial state. The client reports it with
  // cs_role_log_guide_state (0x2798, u16) and reads it back on login
  // (cs_role_get_guide_state, 0x27A9); with 0 it replays the guide from step 1
  // on every cold start.
  if (version < 15) {
    if (!Exec("ALTER TABLE role ADD COLUMN guide_state INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    version = 15;
    if (!SetUserVersion(version)) return false;
  }
  // v15 -> v16: 竞技场 ladder position. cs_pvp_get_list (0x2A31) heads its reply
  // with 当前排名 and tails it with 历史最高, and the arena panel's 当前排名 line
  // reads the role snapshot's setRoleRank slot, so both numbers have to survive
  // a restart. Existing roles start at the same 2000 the struct defaults to.
  if (version < 16) {
    if (!Exec("ALTER TABLE role ADD COLUMN pvp_rank INTEGER NOT NULL DEFAULT 2000") ||
        !Exec("ALTER TABLE role ADD COLUMN pvp_best_rank INTEGER NOT NULL DEFAULT 2000")) {
      return false;
    }
    version = 16;
    if (!SetUserVersion(version)) return false;
  }
  // v16 -> v17: 竞技场's daily attempt counter. The panel shows 剩余次数 15/15 and
  // cs_pvp_fight (0x2A34) spends one; like the dungeon/dojang counters the row
  // carries the local date, so a row from an older day reads as zero used.
  if (version < 17) {
    if (!Exec("ALTER TABLE role ADD COLUMN pvp_day INTEGER NOT NULL DEFAULT 0") ||
        !Exec("ALTER TABLE role ADD COLUMN pvp_used INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    version = 17;
    if (!SetUserVersion(version)) return false;
  }
  // v17 -> v18: the arena's two rewards. sc_pvp_fight's result page labels the
  // two u32 it carries 竞技场奖章 (currency type 11, TK_RoleData+0xa0) and 徽章
  // (type 3, +0x80), so both need a home in the role row before the fight pays
  // them.
  if (version < 18) {
    if (!Exec("ALTER TABLE role ADD COLUMN badge INTEGER NOT NULL DEFAULT 0") ||
        !Exec("ALTER TABLE role ADD COLUMN pvp_point INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    version = 18;
    if (!SetUserVersion(version)) return false;
  }
  // v18 -> v19: 勇气鼓舞. The world-boss buff is a percent of extra damage for
  // the current season (cs_nanm_buff 0x3075); the panel reads it back out of
  // sc_nanm_open's +0x4c slot, so it has to outlive a restart and a new season
  // clears it (World::RollNanmSeasonIfDue -> ResetNanmBuffs).
  if (version < 19) {
    if (!Exec("ALTER TABLE role ADD COLUMN nanm_buff_percent INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    version = 19;
    if (!SetUserVersion(version)) return false;
  }
  // v19 -> v20: 新签到 days (cs_dSign_info 0x4206 / cs_dSign_sign 0x4208).
  // One row per signed day keeps the month bitmap, the 累计签到天数 and the
  // "already signed today" check all derivable from the same set, and the local
  // date survives a restart and a month rollover.
  if (version < 20) {
    if (!Exec("CREATE TABLE IF NOT EXISTS daily_sign("
              "role_id INTEGER NOT NULL,"
              "day INTEGER NOT NULL,"
              "signed_at INTEGER NOT NULL DEFAULT (strftime('%s','now')),"
              "PRIMARY KEY(role_id, day))")) {
      return false;
    }
    version = 20;
    if (!SetUserVersion(version)) return false;
  }
  // v20 -> v21: 新签到 slice 3 (7-day box 0x420C / monthly box 0x420E / 喂养
  // 0x4210). `dsign_progress` holds the two 7-day counters and the last feed day;
  // `dsign_month` one row per claimed month (local YYYYMM), because the monthly
  // box pays once per calendar month and the claim has to survive a restart.
  if (version < 21) {
    if (!Exec("CREATE TABLE IF NOT EXISTS dsign_progress("
              "role_id INTEGER PRIMARY KEY,"
              "seven_claimed INTEGER NOT NULL DEFAULT 0,"
              "seven_streak INTEGER NOT NULL DEFAULT 0,"
              "feed_day INTEGER NOT NULL DEFAULT 0)") ||
        !Exec("CREATE TABLE IF NOT EXISTS dsign_month("
              "role_id INTEGER NOT NULL,"
              "month INTEGER NOT NULL,"
              "claimed INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, month))")) {
      return false;
    }
    version = 21;
    if (!SetUserVersion(version)) return false;
  }
  // v21 -> v22: 任务 (xml/task, M16). One row per *claimed* task; everything
  // below status 2 is recomputed from the table on every sc_task_get_info
  // (0x4E88), so the table only has to remember which boxes were already paid.
  if (version < 22) {
    if (!Exec("CREATE TABLE IF NOT EXISTS task("
              "role_id INTEGER NOT NULL,"
              "task_id INTEGER NOT NULL,"
              "status INTEGER NOT NULL DEFAULT 0,"
              "value INTEGER NOT NULL DEFAULT 0,"
              "claimed_at INTEGER NOT NULL DEFAULT (strftime('%s','now')),"
              "PRIMARY KEY(role_id, task_id))")) {
      return false;
    }
    version = 22;
    if (!SetUserVersion(version)) return false;
  }
  // v22 -> v23: the local day a task claim was paid on (M16 slice 2). Daily rows
  // (`xml/task` type 2, which now includes the 活跃度 boxes' sources) have to
  // become claimable again when the day changes, and nothing else in the row can
  // answer that. Old rows keep day 0, i.e. "paid before this column existed" and
  // therefore already stale for daily tasks.
  if (version < 23) {
    if (!Exec("ALTER TABLE task ADD COLUMN day INTEGER NOT NULL DEFAULT 0")) return false;
    version = 23;
    if (!SetUserVersion(version)) return false;
  }
  // v23 -> v24: per-day counters for the daily task conditions (M16 slice 3).
  // `key` is a small enum in world.hpp (购买体力 / 消耗钻石 / ...); only the
  // current day is stored, so the table holds a handful of rows per role.
  if (version < 24) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_daily("
              "role_id INTEGER NOT NULL,"
              "day INTEGER NOT NULL,"
              "key INTEGER NOT NULL,"
              "value INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, day, key))")) {
      return false;
    }
    version = 24;
    if (!SetUserVersion(version)) return false;
  }
  // v24 -> v25: 资质 (aptitude) of every spirit. `intelligence_lv` is a 1-based
  // row of xml/ger_intelligence/ger_intelligence_level and `intelligence_exp` is
  // the cumulative exp behind it; both travel in the ger record
  // (GerData+0x1a8/+0x1b0) and the client refuses an unknown level, so the
  // default is 1 rather than 0.
  if (version < 25) {
    if (!Exec("ALTER TABLE ger ADD COLUMN intelligence_lv INTEGER NOT NULL DEFAULT 1") ||
        !Exec("ALTER TABLE ger ADD COLUMN intelligence_exp INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    version = 25;
    if (!SetUserVersion(version)) return false;
  }
  // v25 -> v26: 转生 rank on the role. role_info field 55 (`setRoleRank`,
  // TK_RoleData+0x1a4) carries it, the 训练师RANK panel needs it to offer 转生, and
  // 道馆 11-16 open one rank later. Legacy rows are 0 = never transmigrated.
  if (version < 26) {
    if (!Exec("ALTER TABLE role ADD COLUMN role_rank INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    version = 26;
    if (!SetUserVersion(version)) return false;
  }
  // v26 -> v27: 图鉴宝箱 claims (M17 slice 2). xml/pokedex_reward has 12 one-shot
  // boxes (1001-1006 normal tabs, 2001-2006 闪光), so one row per paid box is the
  // whole state; the progress behind a box is recomputed from the role's spirits
  // on every 0x2D5A/0x2D55.
  if (version < 27) {
    if (!Exec("CREATE TABLE IF NOT EXISTS pokedex_claim("
              "role_id INTEGER NOT NULL,"
              "box_id INTEGER NOT NULL,"
              "claimed_at INTEGER NOT NULL DEFAULT (strftime('%s','now')),"
              "PRIMARY KEY(role_id, box_id))")) {
      return false;
    }
    version = 27;
    if (!SetUserVersion(version)) return false;
  }
  // v27 -> v28: 宝典 collect-task claims (M20 slice 1). xml/ger_handbook_task has
  // 83 one-shot rows and no reward column, so the only stored state is "which
  // task_id was paid"; progress is recomputed from the role's spirits on every
  // 0x5AA7/0x5AAA.
  if (version < 28) {
    if (!Exec("CREATE TABLE IF NOT EXISTS handbook_claim("
              "role_id INTEGER NOT NULL,"
              "task_id INTEGER NOT NULL,"
              "claimed_at INTEGER NOT NULL DEFAULT (strftime('%s','now')),"
              "PRIMARY KEY(role_id, task_id))")) {
      return false;
    }
    version = 28;
    if (!SetUserVersion(version)) return false;
  }
  // 家园 (cs_home_info 0x5141 / cs_home_build 0x5143). Two tables because the
  // two halves have different cardinality: one stage + 悬赏胜率 per role, and one
  // level per building. A building row only exists once it has been built, so
  // level 0 means "no row".
  if (version < 29) {
    if (!Exec("CREATE TABLE IF NOT EXISTS homeland("
              "role_id INTEGER PRIMARY KEY,"
              "stage INTEGER NOT NULL DEFAULT 1,"
              "win_rate INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS homeland_build("
              "role_id INTEGER NOT NULL,"
              "build_type INTEGER NOT NULL,"
              "level INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, build_type))")) {
      return false;
    }
    version = 29;
    if (!SetUserVersion(version)) return false;
  }
  // 家园种植 (cs_homestead_get_info 0x4eed / cs_homestead_seeding 0x4ef7). One row
  // per planted machine; an empty machine has no row at all.
  if (version < 30) {
    if (!Exec("CREATE TABLE IF NOT EXISTS homeland_machine("
              "role_id INTEGER NOT NULL,"
              "number INTEGER NOT NULL,"
              "seed_item INTEGER NOT NULL,"
              "start_sec INTEGER NOT NULL,"
              "end_sec INTEGER NOT NULL,"
              "harvest INTEGER NOT NULL,"
              "add_energy INTEGER NOT NULL DEFAULT 0,"
              "add_energy_stop INTEGER NOT NULL DEFAULT 0,"
              "product_times INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, number))")) {
      return false;
    }
    version = 30;
    if (!SetUserVersion(version)) return false;
  }
  // 龙穴 (cs_carlos_relic_info 0x3a0f / cs_carlos_relic_war_base_info 0x3a11). One
  // row per role: the daily counters carry the day they belong to, so a stale day
  // reads as "nothing used yet" instead of needing a reset job.
  if (version < 31) {
    if (!Exec("CREATE TABLE IF NOT EXISTS dragon("
              "role_id INTEGER PRIMARY KEY,"
              "day INTEGER NOT NULL DEFAULT 0,"
              "plane_level INTEGER NOT NULL DEFAULT 1,"
              "battles_used INTEGER NOT NULL DEFAULT 0,"
              "bought INTEGER NOT NULL DEFAULT 0,"
              "box_opened INTEGER NOT NULL DEFAULT 0,"
              "sign INTEGER NOT NULL DEFAULT 0,"
              "attack INTEGER NOT NULL DEFAULT 0,"
              "damage INTEGER NOT NULL DEFAULT 0,"
              "punish_until INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    version = 31;
    if (!SetUserVersion(version)) return false;
  }
  // 龙穴 island pools (schema v32). The war map is shared, so one row per island
  // rather than one per role: attacking an island has to move the bar every
  // client sees. Only hit islands get a row; a missing one reads as full HP.
  if (version < 32) {
    if (!Exec("CREATE TABLE IF NOT EXISTS dragon_island("
              "targ_id INTEGER PRIMARY KEY,"
              "max_hp INTEGER NOT NULL,"
              "now_hp INTEGER NOT NULL)")) {
      return false;
    }
    version = 32;
    if (!SetUserVersion(version)) return false;
  }
  // v32 -> v33: 公会. `guild` is the world-level row and `guild_member` the
  // membership, so a role's guild survives even when the role is not loaded. The
  // member row keeps the snapshot the client's PM_FamilyMember::create needs
  // (name/level/power/head), because an offline member is not in `roles_`.
  if (version < 33) {
    if (!Exec("CREATE TABLE IF NOT EXISTS guild("
              "id INTEGER PRIMARY KEY AUTOINCREMENT,"
              "name TEXT NOT NULL UNIQUE,"
              "level INTEGER NOT NULL DEFAULT 1,"
              "owner_role_id INTEGER NOT NULL,"
              "owner_name TEXT NOT NULL DEFAULT '',"
              "create_role_id INTEGER NOT NULL DEFAULT 0,"
              "create_role_name TEXT NOT NULL DEFAULT '',"
              "notice TEXT NOT NULL DEFAULT '',"
              "slogan TEXT NOT NULL DEFAULT '',"
              "active_points INTEGER NOT NULL DEFAULT 0,"
              "score INTEGER NOT NULL DEFAULT 0,"
              "create_time INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS guild_member("
              "role_id INTEGER PRIMARY KEY,"
              "guild_id INTEGER NOT NULL,"
              "name TEXT NOT NULL DEFAULT '',"
              "level INTEGER NOT NULL DEFAULT 1,"
              "fight_power INTEGER NOT NULL DEFAULT 0,"
              "head_id INTEGER NOT NULL DEFAULT 0,"
              "is_male INTEGER NOT NULL DEFAULT 0,"
              "title INTEGER NOT NULL DEFAULT 0,"
              "contribution INTEGER NOT NULL DEFAULT 0,"
              "join_time INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    if (!Exec("CREATE INDEX IF NOT EXISTS idx_guild_member_guild ON guild_member(guild_id)")) {
      return false;
    }
    version = 33;
    if (!SetUserVersion(version)) return false;
  }
  // v33 -> v34: 飞机 (PM_KarosManager). One row per role with the 报名 marker, the
  // daily challenge/buy counters and the mine the role occupies. `mine` 0 = none;
  // `mine_until` is the ownSec the map counts down.
  if (version < 34) {
    if (!Exec("CREATE TABLE IF NOT EXISTS karos("
              "role_id INTEGER PRIMARY KEY,"
              "day INTEGER NOT NULL DEFAULT 0,"
              "battles_used INTEGER NOT NULL DEFAULT 0,"
              "bought INTEGER NOT NULL DEFAULT 0,"
              "sign INTEGER NOT NULL DEFAULT 0,"
              "attack INTEGER NOT NULL DEFAULT 0,"
              "damage INTEGER NOT NULL DEFAULT 0,"
              "mine INTEGER NOT NULL DEFAULT 0,"
              "mine_until INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    version = 34;
    if (!SetUserVersion(version)) return false;
  }
  // v34 -> v35: 好友送体力 (batch 5 slice 3). One row per (owner, day, friend)
  // holding the two flags the friend list renders; the counters stay in
  // role_daily (keys 6/7). A friend *is* another role row, so no relation table
  // is needed -- see Repository::LoadFriendEnergy.
  if (version < 35) {
    if (!Exec("CREATE TABLE IF NOT EXISTS friend_energy("
              "owner_id INTEGER NOT NULL,"
              "day INTEGER NOT NULL,"
              "other_id INTEGER NOT NULL,"
              "sent INTEGER NOT NULL DEFAULT 0,"
              "pending INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(owner_id, day, other_id))")) {
      return false;
    }
    version = 35;
    if (!SetUserVersion(version)) return false;
  }
  // v35 -> v36: 宝典已读行 (M20_GERBOOK.md). cs_gerBook_info marks owned rows
  // that are not in this table red; cs_gerBook_ger inserts the one the player
  // just opened. No acquisition table changes, just the read marker.
  if (version < 36) {
    if (!Exec("CREATE TABLE IF NOT EXISTS handbook_read("
              "role_id INTEGER NOT NULL,"
              "ger_id INTEGER NOT NULL,"
              "rank INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, ger_id, rank))")) {
      return false;
    }
    version = 36;
    if (!SetUserVersion(version)) return false;
  }
  // v36 -> v37: 家园收尾. The unlocked plots move from a client-side assumption
  // (all six) into the `homeland` row, and the guardian / mating bookkeeping gets
  // the same one-row-per-role storage (0x4ef1/0x4efa/0x4efc).
  if (version < 37) {
    const char* const kHomelandColumns[] = {
        "ALTER TABLE homeland ADD COLUMN unlocked INTEGER NOT NULL DEFAULT 1",
        "ALTER TABLE homeland ADD COLUMN monster_uid INTEGER NOT NULL DEFAULT 0",
        "ALTER TABLE homeland ADD COLUMN mating_times INTEGER NOT NULL DEFAULT 0",
        "ALTER TABLE homeland ADD COLUMN mating_cool_until INTEGER NOT NULL DEFAULT 0",
        "ALTER TABLE homeland ADD COLUMN mating_add INTEGER NOT NULL DEFAULT 0",
    };
    for (const char* sql : kHomelandColumns) {
      if (!Exec(sql)) return false;
    }
    version = 37;
    if (!SetUserVersion(version)) return false;
  }
  // v37 -> v38: 招财次数. The client reads getCoinBuyTimes from snapshot field
  // 31 (+0xce) and compares it with role_vip_config's coinbuymax; persisting it
  // keeps the diamond ladder (role_buyenergy coinbug) and the daily 招财 limit
  // from restarting on every login.
  if (version < 38) {
    if (!Exec("ALTER TABLE role ADD COLUMN coin_buy_times INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    version = 38;
    if (!SetUserVersion(version)) return false;
  }
  // v38 -> v39: 宝典/迷你装备 flags and 主线任务引导 flags. The client sends
  // 0x608e / 0x4015 on every login and expects its stored value back; kind 1 is
  // PM_CommonDataManager, kind 2 is TK_TutorialManager.
  if (version < 39) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_flag("
              "role_id INTEGER NOT NULL,"
              "kind INTEGER NOT NULL,"
              "flag_key INTEGER NOT NULL,"
              "flag_value INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, kind, flag_key))")) {
      return false;
    }
    version = 39;
    if (!SetUserVersion(version)) return false;
  }
  // v39 -> v40: 飞机模板 id. PM_KarosManager's planeLevel is the current
  // aircraft template id of xml/item/megaaircraft (1..55), so it is what
  // 0x39d3 advances and what the war rows carry as `fly`/speed. The v34 karos
  // table only stored the daily counters and the mine, so add the column here.
  if (version < 40) {
    bool has_plane_level = false;
    {
      Statement stmt(db_, "PRAGMA table_info(karos)");
      while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
        const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 1));
        if (name != nullptr && std::string(name) == "plane_level") {
          has_plane_level = true;
          break;
        }
      }
    }
    if (!has_plane_level &&
        !Exec("ALTER TABLE karos ADD COLUMN plane_level INTEGER NOT NULL DEFAULT 1")) {
      return false;
    }
    version = 40;
    if (!SetUserVersion(version)) return false;
  }
  // v40 -> v41: 特殊飞机 (B4 tail). `karos.special_display_type` is the 0x3a33
  // field PM_KarosManager::getSepcailDisplayType (+0x210) holds; `karos_plane`
  // keeps one row per unlocked special template with -1 = permanent or the
  // rental expiry unix second (the same validTime map 0x3a33 fills).
  if (version < 41) {
    bool has_special = false;
    {
      Statement stmt(db_, "PRAGMA table_info(karos)");
      while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
        const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 1));
        if (name != nullptr && std::string(name) == "special_display_type") {
          has_special = true;
          break;
        }
      }
    }
    if (!has_special &&
        !Exec("ALTER TABLE karos ADD COLUMN special_display_type "
              "INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS karos_plane("
              "role_id INTEGER NOT NULL,"
              "plane_id INTEGER NOT NULL,"
              "valid_time INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, plane_id))")) {
      return false;
    }
    version = 41;
    if (!SetUserVersion(version)) return false;
  }
  // v41 -> v42: 飞机装配 (PM_PlaneEquipManager). One row per (role, plane, slot)
  // holding the equipped Type-105 item id; the client's 0x5b0c info frame lists
  // up to four slots for each template. The auto-increment uid in this MVP is
  // the item id itself, so a role can equip a given item only once.
  if (version < 42) {
    if (!Exec("CREATE TABLE IF NOT EXISTS plane_equip("
              "role_id INTEGER NOT NULL,"
              "plane_id INTEGER NOT NULL,"
              "slot INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, plane_id, slot))")) {
      return false;
    }
    version = 42;
    if (!SetUserVersion(version)) return false;
  }
  // v42 -> v43: 飞机技能冷却. `use_time` is the unix second sc_carlos_self
  // (0x39e5) reports for that skill; keying by skill id keeps the cooldown
  // attached to the skill when a later unlock reorders the four slot rows.
  if (version < 43) {
    if (!Exec("CREATE TABLE IF NOT EXISTS plane_skill_cd("
              "role_id INTEGER NOT NULL,"
              "skill_id INTEGER NOT NULL,"
              "use_time INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, skill_id))")) {
      return false;
    }
    version = 43;
    if (!SetUserVersion(version)) return false;
  }
  // v43 -> v44: 成长主线任务 claims (M16 slice 6). xml/maintasks has 331 one-shot
  // rows (ids 1001..1331) and the current task is the first row not in
  // maintask_claim, so only the paid ids are stored.
  if (version < 44) {
    if (!Exec("CREATE TABLE IF NOT EXISTS maintask_claim("
              "role_id INTEGER NOT NULL,"
              "task_id INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, task_id))")) {
      return false;
    }
    version = 44;
    if (!SetUserVersion(version)) return false;
  }
  // v44 -> v45: 新签到 slice 4 (lottery pool 0x4212 / slot machine 0x4214 /
  // chip exchange 0x4216). One row per role keeps the chip wallet, the pool
  // level/progress and the daily free-draw counter across restarts.
  if (version < 45) {
    if (!Exec("CREATE TABLE IF NOT EXISTS dsign_lottery("
              "role_id INTEGER PRIMARY KEY,"
              "chips INTEGER NOT NULL DEFAULT 0,"
              "pool_lv INTEGER NOT NULL DEFAULT 1,"
              "pool_draws INTEGER NOT NULL DEFAULT 0,"
              "draw_day INTEGER NOT NULL DEFAULT 0,"
              "pool_left INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    version = 45;
    if (!SetUserVersion(version)) return false;
  }
  // v45 -> v46: 点券 (ticket) wallet for 传奇扭蛋 (PM_TicketInterface, 0x2efe).
  // Existing roles start with 0 点券.
  if (version < 46) {
    if (!Exec("ALTER TABLE role ADD COLUMN ticket INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    version = 46;
    if (!SetUserVersion(version)) return false;
  }
  // v46 -> v47: 旧签到 (113, PM_DailyRewardDataManager, 0x50dd/0x50e0). One row
  // per role per month holds the sequential signed-day count (sumSignCount) and
  // the local YYYYMMDD of the last sign (isGetSignReward); legacy_sign_sum holds
  // the claimed cumulative thresholds (5/10/15/20/25/30) for that month.
  if (version < 47) {
    if (!Exec("CREATE TABLE IF NOT EXISTS legacy_sign("
              "role_id INTEGER NOT NULL,"
              "month INTEGER NOT NULL,"
              "signed_days INTEGER NOT NULL DEFAULT 0,"
              "last_day INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, month))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS legacy_sign_sum("
              "role_id INTEGER NOT NULL,"
              "month INTEGER NOT NULL,"
              "threshold INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, month, threshold))")) {
      return false;
    }
    version = 47;
    if (!SetUserVersion(version)) return false;
  }
  // v47 -> v48: shop-only currencies + encounter shop state (109 商店补齐).
  // role gains the five TK_RoleData currency slots (公会货币/奥义结晶/荣誉/飞行石/
  // 修行积分); shop_refresh stores the 6666/50000 countdown and shop_limit_use the
  // guild-limit purchase counters. Existing roles start with 0/defaults.
  if (version < 48) {
    // The columns are added conditionally so a database copied from a current
    // file but rewound to an older user_version (the migration fixtures) does
    // not fail on a duplicate-column ALTER.
    const std::pair<const char*, const char*> kRoleColumns[] = {
        {"union_coin", "ALTER TABLE role ADD COLUMN union_coin INTEGER NOT NULL DEFAULT 0"},
        {"resolve_coin",
         "ALTER TABLE role ADD COLUMN resolve_coin INTEGER NOT NULL DEFAULT 0"},
        {"honor", "ALTER TABLE role ADD COLUMN honor INTEGER NOT NULL DEFAULT 0"},
        {"fly_stone", "ALTER TABLE role ADD COLUMN fly_stone INTEGER NOT NULL DEFAULT 0"},
        {"practiceland_point",
         "ALTER TABLE role ADD COLUMN practiceland_point INTEGER NOT NULL DEFAULT 0"},
    };
    for (const auto& [name, sql] : kRoleColumns) {
      bool present = false;
      {
        Statement stmt(db_, "PRAGMA table_info(role)");
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
          const unsigned char* col = sqlite3_column_text(stmt.stmt, 1);
          if (col != nullptr && std::string_view(reinterpret_cast<const char*>(col)) ==
                                   name) {
            present = true;
            break;
          }
        }
      }
      if (!present && !Exec(sql)) return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS shop_refresh("
              "role_id INTEGER NOT NULL,"
              "shop_id INTEGER NOT NULL,"
              "refresh_sec INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, shop_id))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS shop_limit_use("
              "role_id INTEGER NOT NULL,"
              "shop_id INTEGER NOT NULL,"
              "use_times INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, shop_id))")) {
      return false;
    }
    version = 48;
    if (!SetUserVersion(version)) return false;
  }
  // v48 -> v49: 膜拜钻石兽 (404). The role row carries the one active type-6
  // worship task, its deterministic assignment sequence, the challenge-done
  // byte and the promised diamond reward until claim. The guild row carries the
  // daily worship counters and shared diamond pool; existing rows start at 0.
  // Columns are added conditionally for the same migration fixtures as v48.
  if (version < 49) {
    const std::pair<const char*, const char*> kRoleColumns[] = {
        {"worship_task_id",
         "ALTER TABLE role ADD COLUMN worship_task_id INTEGER NOT NULL DEFAULT 0"},
        {"worship_seq",
         "ALTER TABLE role ADD COLUMN worship_seq INTEGER NOT NULL DEFAULT 0"},
        {"worship_task_fought",
         "ALTER TABLE role ADD COLUMN worship_task_fought INTEGER NOT NULL DEFAULT 0"},
        {"worship_fight_reward",
         "ALTER TABLE role ADD COLUMN worship_fight_reward INTEGER NOT NULL DEFAULT 0"},
    };
    for (const auto& [name, sql] : kRoleColumns) {
      bool present = false;
      {
        Statement stmt(db_, "PRAGMA table_info(role)");
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
          const unsigned char* col = sqlite3_column_text(stmt.stmt, 1);
          if (col != nullptr && std::string_view(reinterpret_cast<const char*>(col)) ==
                                   name) {
            present = true;
            break;
          }
        }
      }
      if (!present && !Exec(sql)) return false;
    }
    const std::pair<const char*, const char*> kGuildColumns[] = {
        {"worship_day",
         "ALTER TABLE guild ADD COLUMN worship_day INTEGER NOT NULL DEFAULT 0"},
        {"worship_times",
         "ALTER TABLE guild ADD COLUMN worship_times INTEGER NOT NULL DEFAULT 0"},
        {"worship_reward",
         "ALTER TABLE guild ADD COLUMN worship_reward INTEGER NOT NULL DEFAULT 0"},
    };
    for (const auto& [name, sql] : kGuildColumns) {
      bool present = false;
      {
        Statement stmt(db_, "PRAGMA table_info(guild)");
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
          const unsigned char* col = sqlite3_column_text(stmt.stmt, 1);
          if (col != nullptr && std::string_view(reinterpret_cast<const char*>(col)) ==
                                   name) {
            present = true;
            break;
          }
        }
      }
      if (!present && !Exec(sql)) return false;
    }
    version = 49;
    if (!SetUserVersion(version)) return false;
  }
  // v49 -> v50: 联系GM (110, PM_FeedBackInterface). cs_role_suggest 0x2796
  // carries two length-prefixed strings (title, content); accepted rows are
  // kept with their server timestamp so the 600s throttle survives a restart.
  if (version < 50) {
    if (!Exec("CREATE TABLE IF NOT EXISTS feedback("
              "id INTEGER PRIMARY KEY AUTOINCREMENT,"
              "role_id INTEGER NOT NULL,"
              "title TEXT NOT NULL,"
              "content TEXT NOT NULL,"
              "created_at INTEGER NOT NULL)")) {
      return false;
    }
    if (!Exec("CREATE INDEX IF NOT EXISTS idx_feedback_role "
              "ON feedback(role_id, created_at)")) {
      return false;
    }
    version = 50;
    if (!SetUserVersion(version)) return false;
  }
  // v50 -> v51: 家园任务 / 悬赏 / 魔藤 and the 家园点 wallet. `homeland` gains
  // the point counter (sc_role_info field 51 / 0x279f), home_task stores the
  // state machine of both task lists, and home_cirrus keeps the per-index
  // production state so a restart cannot refund/duplicate rewards.
  if (version < 51) {
    if (!Exec("ALTER TABLE homeland ADD COLUMN homeland_point INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS home_task("
              "role_id INTEGER NOT NULL,"
              "template_id INTEGER NOT NULL,"
              "kind INTEGER NOT NULL,"
              "quality INTEGER NOT NULL,"
              "task_level INTEGER NOT NULL,"
              "target_num INTEGER NOT NULL,"
              "point INTEGER NOT NULL,"
              "name_id INTEGER NOT NULL,"
              "state INTEGER NOT NULL,"
              "assignee_id INTEGER NOT NULL,"
              "owner_role_id INTEGER NOT NULL,"
              "role_level INTEGER NOT NULL,"
              "timeout INTEGER NOT NULL,"
              "finish_time INTEGER NOT NULL,"
              "ger1 INTEGER NOT NULL DEFAULT 0,"
              "ger2 INTEGER NOT NULL DEFAULT 0,"
              "ger3 INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, template_id))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS home_cirrus("
              "role_id INTEGER NOT NULL,"
              "cirrus_index INTEGER NOT NULL,"
              "is_win INTEGER NOT NULL DEFAULT 0,"
              "timestamp INTEGER NOT NULL DEFAULT 0,"
              "ger_id INTEGER NOT NULL DEFAULT 0,"
              "cost_type INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, cirrus_index))")) {
      return false;
    }
    version = 51;
    if (!SetUserVersion(version)) return false;
  }
  // v51 -> v52: 装备槽 (M41). Before this table the MVP hard-coded the formation
  // gem onto the first fielded spirit at position 33 whenever it was owned;
  // seed that same row so existing roles keep the gem equipped after login, then
  // let cs_item_up_equip / cs_item_down_equip manage it from here. The one row
  // per item id matches the bag uid == itemID model.
  if (version < 52) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_equip("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "ger_id INTEGER NOT NULL,"
              "pos INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, item_id),"
              "UNIQUE(role_id, ger_id, pos))")) {
      return false;
    }
    if (!Exec("INSERT OR IGNORE INTO item_equip(role_id,item_id,ger_id,pos) "
              "SELECT i.role_id, i.item_id, "
              "(SELECT g.id FROM ger g WHERE g.role_id=i.role_id ORDER BY g.id LIMIT 1), "
              "33 FROM item i WHERE i.item_id=3503 AND i.count>0 AND EXISTS "
              "(SELECT 1 FROM ger g WHERE g.role_id=i.role_id)")) {
      return false;
    }
    version = 52;
    if (!SetUserVersion(version)) return false;
  }
  // v52 -> v53: 布阵槽位 (M46b-3). The MVP always wrote role->gers in order as
  // slots 1..6; seed the same first six spirits per role so existing accounts
  // keep their fielded team. `pos` is 1-based (TK_TeamData+0x20 index + 1) and
  // `ger_id` 0 marks an intentionally empty slot on later saves.
  if (version < 53) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_formation("
              "role_id INTEGER NOT NULL,"
              "pos INTEGER NOT NULL,"
              "ger_id INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id,pos))")) {
      return false;
    }
    if (!Exec("INSERT OR IGNORE INTO role_formation(role_id,pos,ger_id) "
              "SELECT g.role_id, "
              "(SELECT COUNT(*) FROM ger g2 WHERE g2.role_id=g.role_id "
              " AND g2.id<=g.id), g.id FROM ger g "
              "WHERE (SELECT COUNT(*) FROM ger g2 WHERE g2.role_id=g.role_id "
              " AND g2.id<=g.id) <= 6")) {
      return false;
    }
    version = 53;
    if (!SetUserVersion(version)) return false;
  }
  // v53 -> v54: 觉醒 (M46f phase 2). The two wire fields sc_ger_info carries
  // per spirit (awakeMap slot->skillID and resetAwakeMap slot->candidate
  // list) live on the ger row as compact text so a restart preserves active
  // skills and unpaid recast picks.
  if (version < 54) {
    // Guard each column: migration fixtures copy a current database and then
    // rewind user_version, so the columns may already exist.
    const std::pair<const char*, const char*> kGerColumns[] = {
        {"awake_skills",
         "ALTER TABLE ger ADD COLUMN awake_skills TEXT NOT NULL DEFAULT ''"},
        {"awake_resets",
         "ALTER TABLE ger ADD COLUMN awake_resets TEXT NOT NULL DEFAULT ''"},
    };
    for (const auto& [name, sql] : kGerColumns) {
      bool present = false;
      {
        Statement stmt(db_, "PRAGMA table_info(ger)");
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
          const unsigned char* col = sqlite3_column_text(stmt.stmt, 1);
          if (col != nullptr && std::string_view(reinterpret_cast<const char*>(col)) ==
                                   name) {
            present = true;
            break;
          }
        }
      }
      if (!present && !Exec(sql)) return false;
    }
    version = 54;
    if (!SetUserVersion(version)) return false;
  }
  // v54 -> v55: 奖章 (M46g). Instance inventory (medal), handbook seen flags
  // (medal_state) and claimed medal task ids (medal_task). All three are
  // idempotent CREATE TABLE IF NOT EXISTS because migration fixtures rewind
  // user_version over a current file.
  if (version < 55) {
    if (!Exec("CREATE TABLE IF NOT EXISTS medal("
              "id INTEGER PRIMARY KEY AUTOINCREMENT,"
              "role_id INTEGER NOT NULL REFERENCES role(id),"
              "item_id INTEGER NOT NULL,"
              "kind INTEGER NOT NULL DEFAULT 0,"
              "slot INTEGER NOT NULL DEFAULT 0,"
              "ger_id INTEGER NOT NULL DEFAULT 0,"
              "attr_value INTEGER NOT NULL DEFAULT 0,"
              "level INTEGER NOT NULL DEFAULT 1)")) {
      return false;
    }
    if (!Exec("CREATE INDEX IF NOT EXISTS idx_medal_role ON medal(role_id)")) return false;
    if (!Exec("CREATE TABLE IF NOT EXISTS medal_state("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, item_id))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS medal_task("
              "role_id INTEGER NOT NULL,"
              "task_id INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, task_id))")) {
      return false;
    }
    version = 55;
    if (!SetUserVersion(version)) return false;
  }
  // v55 -> v56: 天赋树 (M46i). One frontier/cooldown row per studied tree
  // (role_talent) and the bought study-times counter (role_talent_meta). Both
  // CREATE TABLE IF NOT EXISTS because migration fixtures rewind user_version.
  if (version < 56) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_talent("
              "role_id INTEGER NOT NULL REFERENCES role(id),"
              "talent_id INTEGER NOT NULL,"
              "now_active INTEGER NOT NULL DEFAULT 0,"
              "cooldown_until INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, talent_id))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_talent_meta("
              "role_id INTEGER PRIMARY KEY REFERENCES role(id),"
              "study_buy_times INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    version = 56;
    if (!SetUserVersion(version)) return false;
  }
  // v56 -> v57: trainer specialization (PM_TrainerData). One row per role
  // stores the sc_trSpecial_info u32 trainer id and u16 specialization id
  // (0 = none, 1001..1004 = trid 1..4). CREATE TABLE IF NOT EXISTS keeps the
  // migration idempotent for fixture databases with a rewound user_version.
  if (version < 57) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_trainer("
              "role_id INTEGER PRIMARY KEY REFERENCES role(id),"
              "trainer_id INTEGER NOT NULL DEFAULT 0,"
              "special_id INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    version = 57;
    if (!SetUserVersion(version)) return false;
  }
  // v57 -> v58: 幻影队伍 (M47, PM_TeamShadowManager). Slots are the client's
  // wire uint8 slot (1..7 usable), values are Ger.id. Idempotent CREATE TABLE
  // IF NOT EXISTS because migration fixtures rewind user_version over a
  // current database.
  if (version < 58) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_mirage_team("
              "role_id INTEGER NOT NULL REFERENCES role(id),"
              "slot INTEGER NOT NULL,"
              "ger_id INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, slot))")) {
      return false;
    }
    version = 58;
    if (!SetUserVersion(version)) return false;
  }
  // v58 -> v59: 训练师职业修为 and 战斗训练师技能 (M48,
  // PM_TrainerProfManager / PM_TrainerSkillManager). kind 0 = career level
  // (xml/item/trainer_career), kind 1 = battle skill level
  // (xml/item/battle_trainer). Idempotent CREATE TABLE IF NOT EXISTS because
  // migration fixtures rewind user_version over a current database.
  if (version < 59) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_trainer_prof("
              "role_id INTEGER NOT NULL REFERENCES role(id),"
              "kind INTEGER NOT NULL,"
              "type INTEGER NOT NULL,"
              "level INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, kind, type))")) {
      return false;
    }
    version = 59;
    if (!SetUserVersion(version)) return false;
  }
  // v59 -> v60: PVP 前八战报与回放 (M13 13.7). One row per arena fight, newest
  // 8 kept (uid autoincrement orders the feed and identifies 0x2A39 requests).
  // Idempotent CREATE TABLE IF NOT EXISTS because migration fixtures rewind
  // user_version over a current database.
  if (version < 60) {
    if (!Exec("CREATE TABLE IF NOT EXISTS arena_replay("
              "uid INTEGER PRIMARY KEY AUTOINCREMENT,"
              "role_id INTEGER NOT NULL,"
              "winner_name TEXT NOT NULL,"
              "loser_name TEXT NOT NULL,"
              "winner_rank INTEGER NOT NULL,"
              "created_at INTEGER NOT NULL,"
              "replay BLOB NOT NULL)")) {
      return false;
    }
    version = 60;
    if (!SetUserVersion(version)) return false;
  }
  // v60 -> v61: 家园首领 (M53 slice 2). One row per role holds the current
  // 3x5 stage, live blood, reward-box bit, read bit and the daily fight/buy
  // counters. Idempotent CREATE TABLE IF NOT EXISTS for rewound fixtures.
  if (version < 61) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_homeboss("
              "role_id INTEGER PRIMARY KEY REFERENCES role(id),"
              "day INTEGER NOT NULL DEFAULT 0,"
              "stage INTEGER NOT NULL DEFAULT 0,"
              "hp INTEGER NOT NULL DEFAULT 0,"
              "reward_state INTEGER NOT NULL DEFAULT 0,"
              "is_read INTEGER NOT NULL DEFAULT 0,"
              "fight_used INTEGER NOT NULL DEFAULT 0,"
              "buy_times INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    version = 61;
    if (!SetUserVersion(version)) return false;
  }
  // v61 -> v62: 装备强化等级 (M41 切片 2, `cs_item_reinforce`). One row per
  // role/item stores the client's ItemData level; level 1 is the implicit
  // default, so existing databases need no seed rows.
  if (version < 62) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_level("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "level INTEGER NOT NULL DEFAULT 1,"
              "PRIMARY KEY(role_id, item_id))")) {
      return false;
    }
    version = 62;
    if (!SetUserVersion(version)) return false;
  }
  // v62 -> v63: 装备附魔 (M41 切片 5, `cs_item_enchant`). One row per role/item
  // stores ItemData+0x60 enchantType (1..8) and +0x61 enchantLevel (1..20);
  // unenchanted items have no row.
  if (version < 63) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_enchant("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "enchant_type INTEGER NOT NULL DEFAULT 0,"
              "enchant_level INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, item_id))")) {
      return false;
    }
    version = 63;
    if (!SetUserVersion(version)) return false;
  }
  // v63 -> v64: 粉色装备升星 (M41 切片 6, `cs_item_up_star`). One row per
  // role/item stores ItemData+0x64 upStar (1..35); un-up-starred items have
  // no row.
  if (version < 64) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_up_star("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "up_star INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, item_id))")) {
      return false;
    }
    version = 64;
    if (!SetUserVersion(version)) return false;
  }
  // v64 -> v65: 装备升品 (M41 切片 7, `cs_item_up_rank`). One row per
  // role/item stores ItemData+0x2c itemRank (1..15); un-ranked items have no
  // row. Normal up-rank writes 1..10; perfect enhance may later store 11..15.
  if (version < 65) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_rank("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "item_rank INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, item_id))")) {
      return false;
    }
    version = 65;
    if (!SetUserVersion(version)) return false;
  }
  // v65 -> v66: 传奇锻造等级 (M41 切片 10, `cs_legend_uprank`). One row per
  // role/item stores ItemData+0x62 legendLevel (1..5); unrefined legendary
  // items have no row.
  if (version < 66) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_legend("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "legend_level INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, item_id))")) {
      return false;
    }
    version = 66;
    if (!SetUserVersion(version)) return false;
  }
  // v66 -> v67: 符文精炼经验 (M41 `cs_item_stone_uprank` 0x29A8). One row per
  // role/item stores ItemData+0x5c exp; fresh runes have no row.
  if (version < 67) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_exp("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "item_exp INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, item_id))")) {
      return false;
    }
    version = 67;
    if (!SetUserVersion(version)) return false;
  }
  // v67 -> v68: 粉色装备升品经验 (M41 `cs_item_up_rank_pink` 0x29B6). One row
  // per role/item stores ItemData+0x4c rankOverTim; fresh pink gear has no row.
  if (version < 68) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_rank_over_tim("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "rank_over_tim INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, item_id))")) {
      return false;
    }
    version = 68;
    if (!SetUserVersion(version)) return false;
  }
  // v68 -> v69: 日常奖励面板 (M41 切片 24, `cs_daily_get_list` 0x2AF9 /
  // `cs_daily_draw` 0x2AFD). The 90-day login reward sequence keeps the last
  // paid reward id and its local day key, and the ten title rewards are a bitmask.
  if (version < 69) {
    // Column presence must be checked: the v36 migration fixture clones a live
    // v69 database and only rewinds user_version, so a blind ALTER would fail
    // with "duplicate column name".
    const std::pair<const char*, const char*> kRoleColumns[] = {
        {"daily_reward_claimed_day",
         "ALTER TABLE role ADD COLUMN daily_reward_claimed_day "
         "INTEGER NOT NULL DEFAULT 0"},
        {"daily_reward_generic_id",
         "ALTER TABLE role ADD COLUMN daily_reward_generic_id "
         "INTEGER NOT NULL DEFAULT 0"},
        {"daily_reward_title_mask",
         "ALTER TABLE role ADD COLUMN daily_reward_title_mask "
         "INTEGER NOT NULL DEFAULT 0"},
    };
    for (const auto& [name, sql] : kRoleColumns) {
      bool present = false;
      {
        Statement stmt(db_, "PRAGMA table_info(role)");
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
          const unsigned char* col = sqlite3_column_text(stmt.stmt, 1);
          if (col != nullptr &&
              std::string_view(reinterpret_cast<const char*>(col)) == name) {
            present = true;
            break;
          }
        }
      }
      if (!present && !Exec(sql)) return false;
    }
    version = 69;
    if (!SetUserVersion(version)) return false;
  }
  // v69 -> v70: Z 纯晶属性与精炼候选 (M41 切片 25, PM_ZEquipManager
  // 0x29C0/0x29C2/0x29C4/0x29C5). `item_z_attr` stores only refined slot
  // overrides (missing slots use the deterministic four-slot default);
  // `item_z_refine` stores the pending 1/10-candidate roll exactly as the
  // client's TK_ZItemAttribute stream.
  if (version < 70) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_z_attr("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "slot INTEGER NOT NULL,"
              "attr_type INTEGER NOT NULL,"
              "attr_value INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, item_id, slot))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS item_z_refine("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "slot INTEGER NOT NULL,"
              "choices TEXT NOT NULL,"
              "PRIMARY KEY(role_id, item_id))")) {
      return false;
    }
    version = 70;
    if (!SetUserVersion(version)) return false;
  }
  // v70 -> v71: formation gem attributes and pending refine rolls (M41
  // slice 26, PM_FormationEquipManager 0x46B7/0x46B9/0x46BA). Tables mirror
  // item_z_attr/item_z_refine but allow up to 7 attribute slots.
  if (version < 71) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_formation_attr("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "slot INTEGER NOT NULL,"
              "attr_type INTEGER NOT NULL,"
              "attr_value INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, item_id, slot))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS item_formation_refine("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "slot INTEGER NOT NULL,"
              "choices TEXT NOT NULL,"
              "PRIMARY KEY(role_id, item_id))")) {
      return false;
    }
    version = 71;
    if (!SetUserVersion(version)) return false;
  }
  // v71 -> v72: 巨化 state on every spirit (M41 slice 30, PM_AlphaGerManager
  // cs_alphaGer_up_enormous_exp 0x48C7). The three columns mirror
  // GerData+0x1b8/+0x1c0/+0x1c4 and default to 0 for legacy rows. Column
  // presence is checked because older migration fixtures rewind user_version
  // over a database that already has them.
  if (version < 72) {
    const std::pair<const char*, const char*> kGerColumns[] = {
        {"enormous_exp",
         "ALTER TABLE ger ADD COLUMN enormous_exp INTEGER NOT NULL DEFAULT 0"},
        {"enormous_level",
         "ALTER TABLE ger ADD COLUMN enormous_level INTEGER NOT NULL DEFAULT 0"},
        {"enormous_skin",
         "ALTER TABLE ger ADD COLUMN enormous_skin INTEGER NOT NULL DEFAULT 0"},
    };
    for (const auto& [name, sql] : kGerColumns) {
      bool present = false;
      {
        Statement stmt(db_, "PRAGMA table_info(ger)");
        while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
          const unsigned char* col = sqlite3_column_text(stmt.stmt, 1);
          if (col != nullptr &&
              std::string_view(reinterpret_cast<const char*>(col)) == name) {
            present = true;
            break;
          }
        }
      }
      if (!present && !Exec(sql)) return false;
    }
    version = 72;
    if (!SetUserVersion(version)) return false;
  }
  // v72 -> v73: Alpha equipment diamond sockets (M41 slice 32,
  // cs_alphaEquip_inlay_diamond 0x4913). One row per inlaid socket; wire slots
  // 0x2d..0x2f, one diamond item id per slot and globally unique per role.
  if (version < 73) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_alpha_diamond("
              "role_id INTEGER NOT NULL,"
              "equip_item_id INTEGER NOT NULL,"
              "slot INTEGER NOT NULL,"
              "diamond_item_id INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, equip_item_id, slot),"
              "UNIQUE(role_id, diamond_item_id))")) {
      return false;
    }
    version = 73;
    if (!SetUserVersion(version)) return false;
  }
  // v73 -> v74: Alpha equipment ranks (M41 slice 36,
  // cs_alphaEquip_alphaRankUp 0x4920). One row per ranked Type 125..130 item;
  // rank 0 is implicit and has no row.
  if (version < 74) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_alpha_rank("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "alpha_rank INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, item_id))")) {
      return false;
    }
    version = 74;
    if (!SetUserVersion(version)) return false;
  }
  // v74 -> v75: Alpha equipment souls (M41 slice 38,
  // cs_alphaEquip_spirit 0x4925). One row per souled Type 125..130 item; soul
  // 0 is implicit and has no row.
  if (version < 75) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_alpha_soul("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "alpha_soul_id INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, item_id))")) {
      return false;
    }
    version = 75;
    if (!SetUserVersion(version)) return false;
  }
  // v75 -> v76: per-spirit crystal progression (cs_crystal_info 0x533a,
  // cs_crystal_uplevel 0x5335, cs_crystal_uprank 0x5337). Rank 1 / level 1 /
  // zero exp is the implicit default and has no row.
  if (version < 76) {
    if (!Exec("CREATE TABLE IF NOT EXISTS ger_crystal("
              "role_id INTEGER NOT NULL,"
              "ger_id INTEGER NOT NULL,"
              "crystal_type INTEGER NOT NULL,"
              "crystal_rank INTEGER NOT NULL,"
              "crystal_level INTEGER NOT NULL,"
              "level_exp INTEGER NOT NULL,"
              "rank_exp INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, ger_id, crystal_type))")) {
      return false;
    }
    version = 76;
    if (!SetUserVersion(version)) return false;
  }
  // v76 -> v77: 灵源装备词条 (cs_soulEquip_extra_z_attr 0x60ed). One row per
  // filled word-affix slot on a Type 115..118 item; empty slots have no row.
  if (version < 77) {
    if (!Exec("CREATE TABLE IF NOT EXISTS item_soul_attr("
              "role_id INTEGER NOT NULL,"
              "item_id INTEGER NOT NULL,"
              "slot INTEGER NOT NULL,"
              "attr_type INTEGER NOT NULL,"
              "attr_value INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, item_id, slot))")) {
      return false;
    }
    version = 77;
    if (!SetUserVersion(version)) return false;
  }
  // v77 -> v78: 饲育机位 (M54 A2 切片 10, PM_BroodManager 0x41A1..0x41AB). One
  // row per occupied product (kind 1) / brood (kind 2) seat; idle seats have
  // no row. parent*/egg_item fields keep the recipe snapshot needed by mature.
  if (version < 78) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_brood("
              "role_id INTEGER NOT NULL,"
              "kind INTEGER NOT NULL,"
              "slot INTEGER NOT NULL,"
              "parent1_type INTEGER NOT NULL,"
              "parent1_quality INTEGER NOT NULL,"
              "parent2_type INTEGER NOT NULL,"
              "parent2_quality INTEGER NOT NULL,"
              "egg_item_id INTEGER NOT NULL,"
              "finish_at INTEGER NOT NULL,"
              "duration INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, kind, slot))")) {
      return false;
    }
    version = 78;
    if (!SetUserVersion(version)) return false;
  }
  // v78 -> v79: 协调训练师 progress (M54 A2 切片 11, PM_BalanceTrainerManager
  // 0x54D8/0x54DA). One row per trained body part; level 0 / exp 0 has no row.
  if (version < 79) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_balance_trainer("
              "role_id INTEGER NOT NULL,"
              "ger_type INTEGER NOT NULL,"
              "position_id INTEGER NOT NULL,"
              "level INTEGER NOT NULL,"
              "exp INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, ger_type, position_id))")) {
      return false;
    }
    version = 79;
    if (!SetUserVersion(version)) return false;
  }
  // v79 -> v80: 精灵养成 (M54 A2 切片 12, PM_RaiseManager 0x571D..0x5747).
  // role_pet_raise stores the role-level counters/selection, role_pet_raise_scene
  // the four scene rows (unlock/status/adventure) and role_pet_raise_pet every
  // owned raise pet with its five attributes and scene slot.
  if (version < 80) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_pet_raise("
              "role_id INTEGER PRIMARY KEY,"
              "end_time INTEGER NOT NULL DEFAULT 0,"
              "adv_total INTEGER NOT NULL DEFAULT 0,"
              "evolved_count INTEGER NOT NULL DEFAULT 0,"
              "current_scene INTEGER NOT NULL DEFAULT 0,"
              "current_pet INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_pet_raise_scene("
              "role_id INTEGER NOT NULL,"
              "scene_id INTEGER NOT NULL,"
              "unlocked INTEGER NOT NULL DEFAULT 0,"
              "status INTEGER NOT NULL DEFAULT 1,"
              "adv_status INTEGER NOT NULL DEFAULT 1,"
              "adv_map INTEGER NOT NULL DEFAULT 0,"
              "adv_pet INTEGER NOT NULL DEFAULT 0,"
              "adv_end INTEGER NOT NULL DEFAULT 0,"
              "adv_cost INTEGER NOT NULL DEFAULT 0,"
              "adv_free INTEGER NOT NULL DEFAULT 1,"
              "PRIMARY KEY(role_id, scene_id))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_pet_raise_pet("
              "role_id INTEGER NOT NULL,"
              "pet_uid INTEGER NOT NULL,"
              "ger_id INTEGER NOT NULL,"
              "level INTEGER NOT NULL DEFAULT 1,"
              "growth INTEGER NOT NULL DEFAULT 0,"
              "satiety INTEGER NOT NULL DEFAULT 0,"
              "satiety_end INTEGER NOT NULL DEFAULT 0,"
              "feed_count INTEGER NOT NULL DEFAULT 0,"
              "quality INTEGER NOT NULL DEFAULT 1,"
              "obtained_at INTEGER NOT NULL DEFAULT 0,"
              "attr1 INTEGER NOT NULL DEFAULT 0,"
              "attr2 INTEGER NOT NULL DEFAULT 0,"
              "attr3 INTEGER NOT NULL DEFAULT 0,"
              "attr4 INTEGER NOT NULL DEFAULT 0,"
              "attr5 INTEGER NOT NULL DEFAULT 0,"
              "scene_id INTEGER NOT NULL DEFAULT 0,"
              "scene_slot INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, pet_uid))")) {
      return false;
    }
    version = 80;
    if (!SetUserVersion(version)) return false;
  }
  // v80 -> v81: 队伍标签/图标 (M54 A2 切片 13, PM_NewTeamManager
  // 0x28C0..0x28CF). role_team_tag_state holds now_tag/max_tag,
  // role_team_tag the per-tag icon + saved flag + formation type,
  // role_team_tag_member each saved fielded/lieutenant row and
  // role_team_tag_entry its ordered equipment/medal and diamond items.
  if (version < 81) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_team_tag_state("
              "role_id INTEGER PRIMARY KEY,"
              "now_tag INTEGER NOT NULL DEFAULT 0,"
              "max_tag INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_team_tag("
              "role_id INTEGER NOT NULL,"
              "tag INTEGER NOT NULL,"
              "icon_id INTEGER NOT NULL DEFAULT 0,"
              "saved INTEGER NOT NULL DEFAULT 0,"
              "formation_type INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, tag))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_team_tag_member("
              "role_id INTEGER NOT NULL,"
              "tag INTEGER NOT NULL,"
              "kind INTEGER NOT NULL,"
              "pos INTEGER NOT NULL,"
              "ger_uid INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, tag, kind, pos))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_team_tag_entry("
              "role_id INTEGER NOT NULL,"
              "tag INTEGER NOT NULL,"
              "kind INTEGER NOT NULL,"
              "member_pos INTEGER NOT NULL,"
              "entry_kind INTEGER NOT NULL,"
              "ord INTEGER NOT NULL,"
              "entry_pos INTEGER NOT NULL,"
              "entry_uid INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, tag, kind, member_pos, entry_kind, ord))")) {
      return false;
    }
    version = 81;
    if (!SetUserVersion(version)) return false;
  }
  // v81 -> v82: 精灵皮肤 (M54 A2 切片 14, PM_GerSkinManager 0x28BC/0x28F6
  // and ItemManager cs_item_use 0x2979). `ger.skin_id` is the selected skin
  // (+0x1a4, 0 default) and `role_ger_skin` the role-wide unlocked skin ids.
  // Column presence is checked because older migration fixtures rewind
  // user_version over a database that already has skin_id.
  if (version < 82) {
    bool present = false;
    {
      Statement stmt(db_, "PRAGMA table_info(ger)");
      while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
        const unsigned char* col = sqlite3_column_text(stmt.stmt, 1);
        if (col != nullptr &&
            std::string_view(reinterpret_cast<const char*>(col)) == "skin_id") {
          present = true;
          break;
        }
      }
    }
    if (!present &&
        !Exec("ALTER TABLE ger ADD COLUMN skin_id INTEGER NOT NULL DEFAULT 0")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_ger_skin("
              "role_id INTEGER NOT NULL,"
              "skin_id INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, skin_id))")) {
      return false;
    }
    version = 82;
    if (!SetUserVersion(version)) return false;
  }
  // v82 -> v83: 精灵特训 (M54 A3 切片 15, PM_SpecialTrainingManager
  // 0x5BCD..0x5BD6). Camps + six instructors are shared by all pets of a role,
  // the buff stacks are per pet per camp per instructor.
  if (version < 83) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_special_training_state("
              "role_id INTEGER PRIMARY KEY,"
              "next_refresh INTEGER NOT NULL DEFAULT 0,"
              "roll INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_special_training_camp("
              "role_id INTEGER NOT NULL,"
              "room_id INTEGER NOT NULL,"
              "ultimate_available INTEGER NOT NULL DEFAULT 1,"
              "PRIMARY KEY(role_id, room_id))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_special_training_master("
              "role_id INTEGER NOT NULL,"
              "room_id INTEGER NOT NULL,"
              "slot INTEGER NOT NULL,"
              "instructor_id INTEGER NOT NULL DEFAULT 0,"
              "monster_tid INTEGER NOT NULL DEFAULT 0,"
              "quality INTEGER NOT NULL DEFAULT 0,"
              "active INTEGER NOT NULL DEFAULT 1,"
              "PRIMARY KEY(role_id, room_id, slot))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_special_training_buff("
              "role_id INTEGER NOT NULL,"
              "ger_id INTEGER NOT NULL,"
              "room_id INTEGER NOT NULL,"
              "instructor_id INTEGER NOT NULL,"
              "stack INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, ger_id, room_id, instructor_id))")) {
      return false;
    }
    version = 83;
    if (!SetUserVersion(version)) return false;
  }
  // v83 -> v84: 双打联赛 (M54 A3 切片 16, PM_DoubleBattleManager
  // 0x52DB..0x52EA + TK_GroupData 0x52D3/0x52D8). State/lineup/records are
  // per role; each record stores the four role rows and the encoded fight body.
  if (version < 84) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_double_battle_state("
              "role_id INTEGER PRIMARY KEY,"
              "signed_up INTEGER NOT NULL DEFAULT 0,"
              "score INTEGER NOT NULL DEFAULT 0,"
              "can_battle_time INTEGER NOT NULL DEFAULT 0,"
              "max_time INTEGER NOT NULL DEFAULT 0,"
              "next_buy_cost INTEGER NOT NULL DEFAULT 0,"
              "season_time INTEGER NOT NULL DEFAULT 0,"
              "rank_type INTEGER NOT NULL DEFAULT 1,"
              "rank_level INTEGER NOT NULL DEFAULT 0,"
              "rank_num INTEGER NOT NULL DEFAULT 0,"
              "local_rank INTEGER NOT NULL DEFAULT 0,"
              "last_rank INTEGER NOT NULL DEFAULT 0,"
              "last_grade INTEGER NOT NULL DEFAULT 0,"
              "last_grade_level INTEGER NOT NULL DEFAULT 0,"
              "last_score INTEGER NOT NULL DEFAULT 0,"
              "last_sign_time INTEGER NOT NULL DEFAULT 0,"
              "day INTEGER NOT NULL DEFAULT 0,"
              "record_seq INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_double_battle_lineup("
              "role_id INTEGER NOT NULL,"
              "pos INTEGER NOT NULL,"
              "ger_id INTEGER NOT NULL,"
              "PRIMARY KEY(role_id, pos))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_double_battle_record("
              "role_id INTEGER NOT NULL,"
              "record_id INTEGER NOT NULL,"
              "timestamp INTEGER NOT NULL DEFAULT 0,"
              "win INTEGER NOT NULL DEFAULT 0,"
              "flag0 INTEGER NOT NULL DEFAULT 0,"
              "flag1 INTEGER NOT NULL DEFAULT 0,"
              "players_blob BLOB,"
              "fight_blob BLOB,"
              "PRIMARY KEY(role_id, record_id))")) {
      return false;
    }
    version = 84;
    if (!SetUserVersion(version)) return false;
  }
  // v84 -> v85: 赏金/史诗副本 (M54 A3 切片 17, PM_BountyManager
  // 0x3BC7..0x3BD4). One state row (cycle deadline + unlocked tier), per-tier
  // attempt counters and per-boss opened/passed/rewarded flags.
  if (version < 85) {
    if (!Exec("CREATE TABLE IF NOT EXISTS role_bounty_state("
              "role_id INTEGER PRIMARY KEY,"
              "cycle_end INTEGER NOT NULL DEFAULT 0,"
              "unlocked_tier INTEGER NOT NULL DEFAULT 1)")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_bounty_tier("
              "role_id INTEGER NOT NULL,"
              "tier INTEGER NOT NULL,"
              "remaining INTEGER NOT NULL DEFAULT 0,"
              "bought INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, tier))")) {
      return false;
    }
    if (!Exec("CREATE TABLE IF NOT EXISTS role_bounty_unit("
              "role_id INTEGER NOT NULL,"
              "chapter_id INTEGER NOT NULL,"
              "opened INTEGER NOT NULL DEFAULT 0,"
              "passed INTEGER NOT NULL DEFAULT 0,"
              "rewarded INTEGER NOT NULL DEFAULT 0,"
              "PRIMARY KEY(role_id, chapter_id))")) {
      return false;
    }
    version = 85;
    if (!SetUserVersion(version)) return false;
  }
  // v85 -> v86: 奖章任务真实进度 (M46g follow-up). Cumulative battle damage
  // for the type 17/21 tasks; one row per role (missing = 0). Idempotent
  // CREATE TABLE IF NOT EXISTS because migration fixtures rewind user_version.
  if (version < 86) {
    if (!Exec("CREATE TABLE IF NOT EXISTS medal_progress("
              "role_id INTEGER PRIMARY KEY REFERENCES role(id),"
              "battle_damage INTEGER NOT NULL DEFAULT 0)")) {
      return false;
    }
    version = 86;
    if (!SetUserVersion(version)) return false;
  }
  std::printf("[db] schema at version %d (was %d)\n", version, from);
  return true;
}

void Repository::CheckIntegrity() {
  // Log-only: a corrupt page should not stop a single-player server from trying
  // to run, but it has to show up in the log instead of surfacing later as a
  // mysterious missing row.
  Statement stmt(db_, "PRAGMA quick_check");
  if (sqlite3_step(stmt.stmt) != SQLITE_ROW) {
    std::fprintf(stderr, "[db] quick_check did not run: %s\n", sqlite3_errmsg(db_));
    return;
  }
  const auto* result = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 0));
  if (result == nullptr || std::string(result) != "ok") {
    std::fprintf(stderr, "[db] quick_check failed: %s\n", result == nullptr ? "?" : result);
  }
}

std::optional<Account> Repository::FindAccount(const std::string& name) {
  Statement stmt(db_, "SELECT id,name,token FROM account WHERE name=?1");
  stmt.BindText(1, name);
  if (sqlite3_step(stmt.stmt) != SQLITE_ROW) return std::nullopt;
  return ReadAccount(stmt.stmt);
}

std::optional<Account> Repository::FindAccountById(int64_t account_id) {
  Statement stmt(db_, "SELECT id,name,token FROM account WHERE id=?1");
  stmt.BindInt64(1, account_id);
  if (sqlite3_step(stmt.stmt) != SQLITE_ROW) return std::nullopt;
  return ReadAccount(stmt.stmt);
}

std::optional<Account> Repository::FindAccountByToken(const std::string& token) {
  Statement stmt(db_, "SELECT id,name,token FROM account WHERE token=?1");
  stmt.BindText(1, token);
  if (sqlite3_step(stmt.stmt) != SQLITE_ROW) return std::nullopt;
  return ReadAccount(stmt.stmt);
}

std::optional<Account> Repository::CreateAccount(const std::string& name, const std::string& token) {
  Statement stmt(db_, "INSERT INTO account(name,token) VALUES(?1,?2)");
  stmt.BindText(1, name);
  stmt.BindText(2, token);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] create account failed: %s\n", sqlite3_errmsg(db_));
    return std::nullopt;
  }
  Account account;
  account.id = sqlite3_last_insert_rowid(db_);
  account.name = name;
  account.token = token;
  return account;
}

std::optional<Role> Repository::LoadRoleByAccount(int64_t account_id) {
  return LoadRoleWithQuery(
      "SELECT id,account_id,name,level,exp,gold,diamond,energy,highest_stage,"
      "energy_updated_at,energy_buy_times,guide_state,pvp_rank,pvp_best_rank,"
      "pvp_day,pvp_used,badge,pvp_point,nanm_buff_percent,role_rank,coin_buy_times,"
      "ticket,union_coin,resolve_coin,honor,fly_stone,practiceland_point,"
      "worship_task_id,worship_seq,worship_task_fought,worship_fight_reward,"
      "daily_reward_claimed_day,daily_reward_generic_id,daily_reward_title_mask "
      "FROM role WHERE account_id=?1 ORDER BY id LIMIT 1",
      account_id);
}

std::optional<Role> Repository::LoadRoleById(int64_t role_id) {
  return LoadRoleWithQuery(
      "SELECT id,account_id,name,level,exp,gold,diamond,energy,highest_stage,"
      "energy_updated_at,energy_buy_times,guide_state,pvp_rank,pvp_best_rank,"
      "pvp_day,pvp_used,badge,pvp_point,nanm_buff_percent,role_rank,coin_buy_times,"
      "ticket,union_coin,resolve_coin,honor,fly_stone,practiceland_point,"
      "worship_task_id,worship_seq,worship_task_fought,worship_fight_reward,"
      "daily_reward_claimed_day,daily_reward_generic_id,daily_reward_title_mask "
      "FROM role WHERE id=?1 LIMIT 1",
      role_id);
}

std::optional<Role> Repository::LoadRoleWithQuery(const char* sql, int64_t key) {
  Statement stmt(db_, sql);
  stmt.BindInt64(1, key);
  if (sqlite3_step(stmt.stmt) != SQLITE_ROW) return std::nullopt;

  Role role;
  role.id = sqlite3_column_int64(stmt.stmt, 0);
  role.account_id = sqlite3_column_int64(stmt.stmt, 1);
  const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 2));
  role.name = name == nullptr ? "" : name;
  role.level = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 3));
  role.exp = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 4));
  role.gold = sqlite3_column_int64(stmt.stmt, 5);
  role.diamond = sqlite3_column_int64(stmt.stmt, 6);
  role.energy = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 7));
  role.highest_stage = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 8));
  role.energy_updated_at = sqlite3_column_int64(stmt.stmt, 9);
  role.energy_buy_times = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 10));
  role.guide_state = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 11));
  role.pvp_rank = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 12));
  role.pvp_best_rank = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 13));
  role.arena_daily.day = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 14));
  role.arena_daily.used = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 15));
  role.badge = static_cast<uint64_t>(sqlite3_column_int64(stmt.stmt, 16));
  role.pvp_point = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 17));
  role.nanm_buff_percent = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 18));
  role.role_rank = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 19));
  role.coin_buy_times = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 20));
  role.ticket = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 21));
  role.union_coin = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 22));
  role.resolve_coin = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 23));
  role.honor = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 24));
  role.fly_stone = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 25));
  role.practiceland_point = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 26));
  role.worship_task_id = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 27));
  role.worship_seq = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 28));
  role.worship_task_fought =
      static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 29));
  role.worship_fight_reward = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 30));
  role.daily_reward_claimed_day =
      static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 31));
  role.daily_reward_generic_id =
      static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 32));
  role.daily_reward_title_mask =
      static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 33));

  LoadGers(&role);
  LoadGerSkins(&role);
  LoadSpecialTraining(&role);
  LoadDoubleBattle(&role);
  LoadBounty(&role);
  LoadGerCrystals(&role);
  LoadItems(&role);
  LoadItemLevels(&role);
  LoadItemEnchants(&role);
  LoadItemUpStars(&role);
  LoadItemRanks(&role);
  LoadItemLegends(&role);
  LoadItemExps(&role);
  LoadItemRankOverTims(&role);
  LoadItemZAttrs(&role);
  LoadItemZRefines(&role);
  LoadItemFormationAttrs(&role);
  LoadItemFormationRefines(&role);
  LoadItemAlphaDiamonds(&role);
  LoadItemAlphaRanks(&role);
  LoadItemAlphaSouls(&role);
  LoadItemSoulAttrs(&role);
  LoadMedals(&role);
  LoadMedalStates(&role);
  LoadMedalTasks(&role);
  LoadMedalProgress(&role);
  LoadTalents(&role);
  LoadTrainer(&role);
  LoadMirageTeam(&role);
  LoadTrainerProf(&role);
  LoadBrood(&role);
  LoadBalanceTrainer(&role);
  LoadPetRaise(&role);
  LoadTeamTags(&role);
  LoadEquips(&role);
  LoadFormation(&role);
  LoadDungeonClears(&role);
  LoadChapterRewards(&role);
  LoadDungeonAttempts(&role);
  LoadShopPurchases(&role);
  LoadShopState(&role);
  LoadMails(&role);
  LoadDojangClears(&role);
  LoadPokedexBoxes(&role);
  LoadHandbookClaims(&role);
  LoadMaintaskClaims(&role);
  LoadHandbookReads(&role);
  LoadRoleFlags(&role);
  LoadHomeland(&role);
  LoadHomelandMachines(&role);
  LoadHomeBoss(&role);
  LoadHomeTasks(&role);
  LoadHomeCirrus(&role);
  LoadDragon(&role);
  LoadKaros(&role);
  LoadGuildId(&role);
  LoadDojangDaily(&role);
  LoadDailySigns(&role);
  LoadDailySignProgress(&role);
  LoadLegacySign(&role);
  LoadTaskClaims(&role);
  LoadDailyCounters(&role);
  return role;
}

std::optional<Role> Repository::LoadFirstRole() {
  Statement stmt(db_, "SELECT account_id FROM role ORDER BY id LIMIT 1");
  if (sqlite3_step(stmt.stmt) != SQLITE_ROW) return std::nullopt;
  return LoadRoleByAccount(sqlite3_column_int64(stmt.stmt, 0));
}

bool Repository::LoadGers(Role* role) {
  Statement stmt(db_,
                 "SELECT id,type_id,star,level,exp,intelligence_lv,intelligence_exp,"
                 "awake_skills,awake_resets,enormous_exp,enormous_level,"
                 "enormous_skin,skin_id FROM ger WHERE role_id=?1 ORDER BY id");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    Ger ger;
    ger.id = sqlite3_column_int64(stmt.stmt, 0);
    ger.type_id = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1));
    ger.star = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 2));
    ger.level = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 3));
    ger.exp = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 4));
    const int lv = sqlite3_column_int(stmt.stmt, 5);
    ger.intelligence_lv = static_cast<uint8_t>(lv <= 0 ? 1 : lv);
    ger.intelligence_exp = static_cast<uint64_t>(sqlite3_column_int64(stmt.stmt, 6));
    DecodeAwakeSkills(
        reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 7)),
        &ger.awake_skill_ids);
    DecodeAwakeResets(
        reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 8)),
        &ger.reset_awake_skill_ids);
    const sqlite3_int64 enormous_exp = sqlite3_column_int64(stmt.stmt, 9);
    ger.enormous_exp =
        enormous_exp < 0 ? 0 : static_cast<uint64_t>(enormous_exp);
    const int enormous_level = sqlite3_column_int(stmt.stmt, 10);
    ger.enormous_level =
        enormous_level < 0 ? 0 : static_cast<uint32_t>(enormous_level);
    const int enormous_skin = sqlite3_column_int(stmt.stmt, 11);
    ger.enormous_skin =
        enormous_skin < 0 ? 0 : static_cast<uint8_t>(enormous_skin & 0xFF);
    const sqlite3_int64 skin_id = sqlite3_column_int64(stmt.stmt, 12);
    ger.skin_id = skin_id < 0 || skin_id > 0xFFFFFFFFLL
                      ? 0
                      : static_cast<uint32_t>(skin_id);
    role->gers.push_back(ger);
  }
  return true;
}

bool Repository::LoadGerSkins(Role* role) {
  role->owned_ger_skins.clear();
  bool clean = true;
  {
    Statement stmt(db_,
                   "SELECT skin_id FROM role_ger_skin WHERE role_id=?1 "
                   "ORDER BY skin_id");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const sqlite3_int64 skin_id = sqlite3_column_int64(stmt.stmt, 0);
      if (skin_id <= 0 || skin_id > 0xFFFFFFFFLL) {
        clean = false;
        continue;
      }
      if (!role->owned_ger_skins.insert(static_cast<uint32_t>(skin_id)).second) {
        clean = false;
      }
    }
  }
  role->ger_skins_dirty = !clean;
  return true;
}

bool Repository::LoadSpecialTraining(Role* role) {
  role->special_training_camps.clear();
  role->special_training_buffs.clear();
  role->special_training_next_refresh = 0;
  role->special_training_roll = 0;
  bool clean = true;
  {
    Statement stmt(db_,
                   "SELECT next_refresh,roll FROM "
                   "role_special_training_state WHERE role_id=?1");
    stmt.BindInt64(1, role->id);
    if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      role->special_training_next_refresh = sqlite3_column_int64(stmt.stmt, 0);
      const sqlite3_int64 roll = sqlite3_column_int64(stmt.stmt, 1);
      role->special_training_roll =
          roll < 0 || roll > 0xFFFFFFFFLL ? 0 : static_cast<uint32_t>(roll);
    }
  }
  {
    Statement stmt(db_,
                   "SELECT room_id,ultimate_available FROM "
                   "role_special_training_camp WHERE role_id=?1 ORDER BY room_id");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const int room = sqlite3_column_int(stmt.stmt, 0);
      if (room <= 0 || room > 0xFF) {
        clean = false;
        continue;
      }
      SpecialTrainingCampState& camp =
          role->special_training_camps[static_cast<uint8_t>(room)];
      camp.ultimate_available = sqlite3_column_int(stmt.stmt, 1) != 0;
      for (SpecialTrainingMasterState& master : camp.masters) {
        master = SpecialTrainingMasterState{};
        master.active = false;
      }
    }
  }
  {
    std::unordered_set<uint64_t> seen;
    Statement stmt(db_,
                   "SELECT room_id,slot,instructor_id,monster_tid,quality,"
                   "active FROM role_special_training_master WHERE role_id=?1 "
                   "ORDER BY room_id,slot");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const int room = sqlite3_column_int(stmt.stmt, 0);
      const int slot = sqlite3_column_int(stmt.stmt, 1);
      if (room <= 0 || room > 0xFF || slot < 0 ||
          slot >= static_cast<int>(kSpecialTrainingMasterSlots)) {
        clean = false;
        continue;
      }
      const uint64_t key = (static_cast<uint64_t>(room) << 32) |
                           static_cast<uint32_t>(slot);
      if (!seen.insert(key).second) {
        clean = false;
        continue;
      }
      SpecialTrainingCampState& camp =
          role->special_training_camps[static_cast<uint8_t>(room)];
      SpecialTrainingMasterState& master =
          camp.masters[static_cast<size_t>(slot)];
      const sqlite3_int64 instructor = sqlite3_column_int64(stmt.stmt, 2);
      const sqlite3_int64 monster = sqlite3_column_int64(stmt.stmt, 3);
      master.instructor_id =
          instructor < 0 ? 0 : static_cast<uint32_t>(instructor);
      master.monster_tid = monster < 0 ? 0 : static_cast<uint32_t>(monster);
      master.quality =
          static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 4) & 0xFF);
      master.active = sqlite3_column_int(stmt.stmt, 5) != 0;
    }
  }
  {
    Statement stmt(db_,
                   "SELECT ger_id,room_id,instructor_id,stack FROM "
                   "role_special_training_buff WHERE role_id=?1 "
                   "ORDER BY ger_id,room_id,instructor_id");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const int64_t ger_id = sqlite3_column_int64(stmt.stmt, 0);
      const int room = sqlite3_column_int(stmt.stmt, 1);
      const sqlite3_int64 instructor = sqlite3_column_int64(stmt.stmt, 2);
      const int stack = sqlite3_column_int(stmt.stmt, 3);
      if (ger_id <= 0 || room <= 0 || room > 0xFF || instructor <= 0 ||
          instructor > 0xFFFFFFFFLL || stack <= 0) {
        clean = false;
        continue;
      }
      auto& rooms = role->special_training_buffs[ger_id];
      auto& instructors = rooms[static_cast<uint8_t>(room)];
      if (!instructors
               .emplace(static_cast<uint32_t>(instructor),
                        static_cast<uint32_t>(stack))
               .second) {
        clean = false;
      }
    }
  }
  role->special_training_dirty = !clean;
  role->special_training_buffs_dirty = !clean;
  return true;
}

bool Repository::LoadFormation(Role* role) {
  role->formation.fill(0);
  int rows = 0;
  {
    Statement stmt(db_, "SELECT pos,ger_id FROM role_formation WHERE role_id=?1");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      ++rows;
      const int raw_pos = sqlite3_column_int(stmt.stmt, 0);
      const int64_t ger_id = sqlite3_column_int64(stmt.stmt, 1);
      if (raw_pos < 1 || raw_pos > static_cast<int>(Role::kFormationSlots)) {
        role->formation_dirty = true;
        continue;
      }
      role->formation[static_cast<size_t>(raw_pos - 1)] =
          ger_id < 0 ? 0 : ger_id;
    }
  }
  if (rows == 0) {
    // Legacy databases (pre-v53 or a role that never saved a formation) use
    // the old MVP rule: the first six owned spirits in roster order.
    const size_t legacy_count = std::min<size_t>(role->gers.size(), 6);
    for (size_t i = 0; i < legacy_count; ++i) {
      role->formation[i] = role->gers[i].id;
    }
    role->formation_dirty = true;
  } else if (rows < static_cast<int>(Role::kFormationSlots)) {
    // Partial rows (the v52->v53 migration seed) must expand to all eight
    // slots so an intentionally emptied slot survives the next login.
    role->formation_dirty = true;
  }
  role->NormalizeFormation();
  return true;
}

bool Repository::LoadMedals(Role* role) {
  Statement stmt(db_,
                 "SELECT id,item_id,kind,slot,ger_id,attr_value,level "
                 "FROM medal WHERE role_id=?1 ORDER BY id");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    Medal medal;
    medal.id = sqlite3_column_int64(stmt.stmt, 0);
    medal.item_id = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1));
    medal.kind = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 2));
    medal.slot = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 3));
    medal.ger_id = sqlite3_column_int64(stmt.stmt, 4);
    medal.attr_value = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 5));
    medal.level = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 6));
    role->medals.push_back(medal);
  }
  return true;
}

bool Repository::LoadMedalStates(Role* role) {
  Statement stmt(db_, "SELECT item_id FROM medal_state WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->medal_states.insert(static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0)));
  }
  return true;
}

bool Repository::LoadMedalTasks(Role* role) {
  Statement stmt(db_, "SELECT task_id FROM medal_task WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->medal_task_claims.insert(static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0)));
  }
  return true;
}

bool Repository::LoadMedalProgress(Role* role) {
  Statement stmt(db_, "SELECT battle_damage FROM medal_progress WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->medal_battle_damage =
        static_cast<uint64_t>(sqlite3_column_int64(stmt.stmt, 0));
  }
  return true;
}

bool Repository::LoadTalents(Role* role) {
  {
    Statement stmt(db_,
                   "SELECT talent_id,now_active,cooldown_until FROM role_talent "
                   "WHERE role_id=?1");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      TalentState state;
      state.now_active =
          static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 1));
      state.cooldown_until = sqlite3_column_int64(stmt.stmt, 2);
      if (state.now_active != 0 || state.cooldown_until != 0) {
        role->talents[static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0))] =
            state;
      }
    }
  }
  {
    Statement stmt(db_,
                   "SELECT study_buy_times FROM role_talent_meta WHERE role_id=?1");
    stmt.BindInt64(1, role->id);
    if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      role->talent_study_buy_times =
          static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 0));
    }
  }
  return true;
}

bool Repository::LoadTrainer(Role* role) {
  Statement stmt(db_, "SELECT trainer_id,special_id FROM role_trainer WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->trainer_id = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0));
    const uint16_t special =
        static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 1));
    role->trainer_special_id =
        IsValidTrainerSpecialId(special) ? special : 0;
  }
  return true;
}

bool Repository::LoadMirageTeam(Role* role) {
  role->mirage_team.fill(0);
  bool clean = true;
  std::unordered_set<int64_t> seen;
  Statement stmt(db_,
                 "SELECT slot,ger_id FROM role_mirage_team WHERE role_id=?1 "
                 "ORDER BY slot");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int slot = sqlite3_column_int(stmt.stmt, 0);
    const int64_t ger_id = sqlite3_column_int64(stmt.stmt, 1);
    if (slot < Role::kMirageTeamMinSlot || slot > Role::kMirageTeamMaxSlot ||
        ger_id <= 0 || role->FindGer(ger_id) == nullptr ||
        !seen.insert(ger_id).second) {
      clean = false;
      continue;
    }
    role->mirage_team[static_cast<size_t>(slot)] = ger_id;
  }
  role->mirage_team_dirty = !clean;
  return true;
}

bool Repository::LoadTrainerProf(Role* role) {
  role->trainer_career_levels.clear();
  role->trainer_skill_levels.clear();
  bool clean = true;
  Statement stmt(db_,
                 "SELECT kind,type,level FROM role_trainer_prof WHERE role_id=?1 "
                 "ORDER BY kind,type");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t kind = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t type = sqlite3_column_int64(stmt.stmt, 1);
    const int64_t level = sqlite3_column_int64(stmt.stmt, 2);
    if (kind == 0) {
      if (type <= 0 || type > 255 || level <= 0 || level > 255 ||
          role->trainer_career_levels.count(static_cast<uint8_t>(type)) != 0) {
        clean = false;
        continue;
      }
      role->trainer_career_levels[static_cast<uint8_t>(type)] =
          static_cast<uint8_t>(level);
    } else if (kind == 1) {
      if (type <= 0 || type > 255 || level <= 0 || level > 65535 ||
          role->trainer_skill_levels.count(static_cast<uint8_t>(type)) != 0) {
        clean = false;
        continue;
      }
      role->trainer_skill_levels[static_cast<uint8_t>(type)] =
          static_cast<uint16_t>(level);
    } else {
      clean = false;
    }
  }
  role->trainer_prof_dirty = !clean;
  return true;
}

bool Repository::LoadBrood(Role* role) {
  role->brood_machines.clear();
  bool clean = true;
  Statement stmt(db_,
                 "SELECT kind,slot,parent1_type,parent1_quality,parent2_type,"
                 "parent2_quality,egg_item_id,finish_at,duration "
                 "FROM role_brood WHERE role_id=?1 ORDER BY kind,slot");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t kind = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t slot = sqlite3_column_int64(stmt.stmt, 1);
    const int64_t p1_type = sqlite3_column_int64(stmt.stmt, 2);
    const int64_t p1_quality = sqlite3_column_int64(stmt.stmt, 3);
    const int64_t p2_type = sqlite3_column_int64(stmt.stmt, 4);
    const int64_t p2_quality = sqlite3_column_int64(stmt.stmt, 5);
    const int64_t egg_item = sqlite3_column_int64(stmt.stmt, 6);
    const int64_t finish_at = sqlite3_column_int64(stmt.stmt, 7);
    const int64_t duration = sqlite3_column_int64(stmt.stmt, 8);
    bool valid = (kind == 1 || kind == 2) && slot >= 0 &&
                 slot < kBroodMaxSeats && finish_at > 0 && duration > 0 &&
                 duration <= 0xFFFFFFFFLL;
    if (valid && kind == 1) {
      valid = p1_type > 0 && p1_type <= 0xFFFF && p2_type > 0 &&
              p2_type <= 0xFFFF && p1_quality >= 0 && p1_quality <= 0xFF &&
              p2_quality >= 0 && p2_quality <= 0xFF;
    } else if (valid) {
      valid = egg_item > 0 && egg_item <= 0xFFFF;
    }
    if (!valid) {
      clean = false;
      continue;
    }
    bool duplicate = false;
    for (const BroodMachine& existing : role->brood_machines) {
      if (existing.kind == static_cast<uint8_t>(kind) &&
          existing.slot == static_cast<uint8_t>(slot)) {
        duplicate = true;
        break;
      }
    }
    if (duplicate) {
      clean = false;
      continue;
    }
    BroodMachine machine;
    machine.kind = static_cast<uint8_t>(kind);
    machine.slot = static_cast<uint8_t>(slot);
    machine.parent1_type = static_cast<uint16_t>(p1_type);
    machine.parent1_quality = static_cast<uint8_t>(p1_quality);
    machine.parent2_type = static_cast<uint16_t>(p2_type);
    machine.parent2_quality = static_cast<uint8_t>(p2_quality);
    machine.egg_item_id = static_cast<uint32_t>(egg_item);
    machine.finish_at = finish_at;
    machine.duration = static_cast<uint32_t>(duration);
    role->brood_machines.push_back(machine);
  }
  role->brood_machines_dirty = !clean;
  return true;
}

bool Repository::LoadBalanceTrainer(Role* role) {
  role->balance_trainer_parts.clear();
  bool clean = true;
  Statement stmt(db_,
                 "SELECT ger_type,position_id,level,exp FROM role_balance_trainer "
                 "WHERE role_id=?1 ORDER BY ger_type,position_id");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t ger_type = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t position = sqlite3_column_int64(stmt.stmt, 1);
    const int64_t level = sqlite3_column_int64(stmt.stmt, 2);
    const int64_t exp = sqlite3_column_int64(stmt.stmt, 3);
    const bool valid = ger_type > 0 && ger_type <= 0xFFFF &&
                       position >= 1 && position <= 6 && level >= 0 &&
                       level <= 100 && exp >= 0 && exp <= 0xFFFFFFFFLL &&
                       !(level == 0 && exp == 0);
    if (!valid) {
      clean = false;
      continue;
    }
    const uint32_t key = Role::BalanceTrainerKey(
        static_cast<uint16_t>(ger_type), static_cast<uint8_t>(position));
    if (role->balance_trainer_parts.count(key) != 0) {
      clean = false;
      continue;
    }
    role->balance_trainer_parts[key] = BalanceTrainerPartState{
        static_cast<uint32_t>(level), static_cast<uint32_t>(exp)};
  }
  role->balance_trainer_parts_dirty = !clean;
  return true;
}

bool Repository::LoadPetRaise(Role* role) {
  role->pet_raise_pets.clear();
  role->pet_raise_end_time = 0;
  role->pet_raise_adv_total = 0;
  role->pet_raise_evolved_count = 0;
  role->pet_raise_current_scene = 0;
  role->pet_raise_current_pet = 0;
  for (PetRaiseSceneState& scene : role->pet_raise_scenes) {
    scene = PetRaiseSceneState{};
  }
  bool clean = true;
  {
    Statement stmt(db_,
                   "SELECT end_time,adv_total,evolved_count,current_scene,"
                   "current_pet FROM role_pet_raise WHERE role_id=?1");
    stmt.BindInt64(1, role->id);
    if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const int64_t end_time = sqlite3_column_int64(stmt.stmt, 0);
      const int64_t adv_total = sqlite3_column_int64(stmt.stmt, 1);
      const int64_t evolved = sqlite3_column_int64(stmt.stmt, 2);
      const int64_t scene = sqlite3_column_int64(stmt.stmt, 3);
      const int64_t pet = sqlite3_column_int64(stmt.stmt, 4);
      const bool valid = end_time >= 0 && end_time <= 0xFFFFFFFFLL &&
                         adv_total >= 0 && adv_total <= 0xFFFFFFFFLL &&
                         evolved >= 0 && evolved <= 0xFFFF && scene >= 0 &&
                         scene <= 4 && pet >= 0 && pet <= 0xFFFF;
      if (valid) {
        role->pet_raise_end_time = static_cast<uint32_t>(end_time);
        role->pet_raise_adv_total = static_cast<uint32_t>(adv_total);
        role->pet_raise_evolved_count = static_cast<uint16_t>(evolved);
        role->pet_raise_current_scene = static_cast<uint8_t>(scene);
        role->pet_raise_current_pet = static_cast<uint16_t>(pet);
      } else {
        clean = false;
      }
    }
  }
  {
    Statement stmt(db_,
                   "SELECT scene_id,unlocked,status,adv_status,adv_map,adv_pet,"
                   "adv_end,adv_cost,adv_free FROM role_pet_raise_scene "
                   "WHERE role_id=?1 ORDER BY scene_id");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const int64_t scene_id = sqlite3_column_int64(stmt.stmt, 0);
      const int64_t unlocked = sqlite3_column_int64(stmt.stmt, 1);
      const int64_t status = sqlite3_column_int64(stmt.stmt, 2);
      const int64_t adv_status = sqlite3_column_int64(stmt.stmt, 3);
      const int64_t adv_map = sqlite3_column_int64(stmt.stmt, 4);
      const int64_t adv_pet = sqlite3_column_int64(stmt.stmt, 5);
      const int64_t adv_end = sqlite3_column_int64(stmt.stmt, 6);
      const int64_t adv_cost = sqlite3_column_int64(stmt.stmt, 7);
      const int64_t adv_free = sqlite3_column_int64(stmt.stmt, 8);
      const bool valid = scene_id >= 1 && scene_id <= 4 &&
                         unlocked >= 0 && unlocked <= 1 && status >= 1 &&
                         status <= 3 && adv_status >= 1 && adv_status <= 3 &&
                         adv_map >= 0 && adv_map <= 0xFFFF && adv_pet >= 0 &&
                         adv_pet <= 0xFFFF && adv_end >= 0 &&
                         adv_end <= 0xFFFFFFFFLL && adv_cost >= 0 &&
                         adv_cost <= 0xFFFF && adv_free >= 1 &&
                         adv_free <= 0xFF;
      if (!valid) {
        clean = false;
        continue;
      }
      PetRaiseSceneState& scene =
          role->pet_raise_scenes[static_cast<size_t>(scene_id - 1)];
      scene.unlocked = static_cast<uint8_t>(unlocked);
      scene.status = static_cast<uint8_t>(status);
      scene.adv_status = static_cast<uint8_t>(adv_status);
      scene.adv_map = static_cast<uint16_t>(adv_map);
      scene.adv_pet_uid = static_cast<uint16_t>(adv_pet);
      scene.adv_end = static_cast<uint32_t>(adv_end);
      scene.adv_cost = static_cast<uint16_t>(adv_cost);
      scene.adv_free = static_cast<uint8_t>(adv_free);
    }
  }
  {
    Statement stmt(db_,
                   "SELECT pet_uid,ger_id,level,growth,satiety,satiety_end,"
                   "feed_count,quality,obtained_at,attr1,attr2,attr3,attr4,"
                   "attr5,scene_id,scene_slot FROM role_pet_raise_pet "
                   "WHERE role_id=?1 ORDER BY pet_uid");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const int64_t uid = sqlite3_column_int64(stmt.stmt, 0);
      const int64_t ger_id = sqlite3_column_int64(stmt.stmt, 1);
      const int64_t level = sqlite3_column_int64(stmt.stmt, 2);
      const int64_t growth = sqlite3_column_int64(stmt.stmt, 3);
      const int64_t satiety = sqlite3_column_int64(stmt.stmt, 4);
      const int64_t satiety_end = sqlite3_column_int64(stmt.stmt, 5);
      const int64_t feed_count = sqlite3_column_int64(stmt.stmt, 6);
      const int64_t quality = sqlite3_column_int64(stmt.stmt, 7);
      const int64_t obtained_at = sqlite3_column_int64(stmt.stmt, 8);
      const int64_t a1 = sqlite3_column_int64(stmt.stmt, 9);
      const int64_t a2 = sqlite3_column_int64(stmt.stmt, 10);
      const int64_t a3 = sqlite3_column_int64(stmt.stmt, 11);
      const int64_t a4 = sqlite3_column_int64(stmt.stmt, 12);
      const int64_t a5 = sqlite3_column_int64(stmt.stmt, 13);
      const int64_t scene_id = sqlite3_column_int64(stmt.stmt, 14);
      const int64_t scene_slot = sqlite3_column_int64(stmt.stmt, 15);
      const std::array<int64_t, 5> attrs{a1, a2, a3, a4, a5};
      bool valid = uid >= 1 && uid <= 0xFFFF && ger_id >= 1 &&
                   ger_id <= 0xFFFF && level >= 1 && level <= 100 &&
                   growth >= 0 && growth <= 0xFFFFFFFFLL && satiety >= 0 &&
                   satiety <= 200 && satiety_end >= 0 &&
                   satiety_end <= 0xFFFFFFFFLL && feed_count >= 0 &&
                   feed_count <= 0xFFFFFFFFLL && quality >= 1 &&
                   quality <= 5 && obtained_at >= 0 &&
                   obtained_at <= 0xFFFFFFFFLL && scene_id >= 0 &&
                   scene_id <= 4 && scene_slot >= 0 && scene_slot <= 3;
      for (int64_t value : attrs) {
        if (value < 0 || value > 0x7FFFFFFFFFFFFFFFLL) valid = false;
      }
      if (valid && role->FindPetRaisePet(static_cast<uint16_t>(uid)) != nullptr) {
        valid = false;
      }
      if (valid && scene_id != 0) {
        for (const PetRaisePetState& existing : role->pet_raise_pets) {
          if (existing.scene_id == scene_id &&
              existing.scene_slot == scene_slot) {
            valid = false;
            break;
          }
        }
      }
      if (!valid) {
        clean = false;
        continue;
      }
      PetRaisePetState pet;
      pet.uid = static_cast<uint16_t>(uid);
      pet.ger_id = static_cast<uint16_t>(ger_id);
      pet.level = static_cast<uint16_t>(level);
      pet.growth = static_cast<uint32_t>(growth);
      pet.satiety = static_cast<uint16_t>(satiety);
      pet.satiety_end = static_cast<uint32_t>(satiety_end);
      pet.feed_count = static_cast<uint32_t>(feed_count);
      pet.quality = static_cast<uint8_t>(quality);
      pet.obtained_at = static_cast<uint32_t>(obtained_at);
      for (size_t i = 0; i < attrs.size(); ++i) {
        pet.attrs[i] = static_cast<uint64_t>(attrs[i]);
      }
      pet.scene_id = static_cast<uint8_t>(scene_id);
      pet.scene_slot = static_cast<uint8_t>(scene_slot);
      role->pet_raise_pets.push_back(pet);
    }
  }
  role->EnsurePetRaiseDefaults();
  role->pet_raise_dirty = !clean;
  return true;
}

bool Repository::LoadTeamTags(Role* role) {
  for (TeamTagSnapshot& snapshot : role->team_tag_snapshots) {
    snapshot = TeamTagSnapshot{};
  }
  role->team_tag_icons.fill(0);
  role->team_tag_now = 0;
  role->team_tag_max = 0;
  bool clean = true;
  {
    Statement stmt(db_,
                   "SELECT now_tag,max_tag FROM role_team_tag_state "
                   "WHERE role_id=?1");
    stmt.BindInt64(1, role->id);
    if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const int64_t now = sqlite3_column_int64(stmt.stmt, 0);
      const int64_t max = sqlite3_column_int64(stmt.stmt, 1);
      const bool valid = now >= 0 && now < static_cast<int64_t>(kTeamTagSlotCount) &&
                         max >= 0 && max <= static_cast<int64_t>(kTeamTagSlotCount) &&
                         ((max == 0 && now == 0) || (max > 0 && now < max));
      if (valid) {
        role->team_tag_now = static_cast<uint8_t>(now);
        role->team_tag_max = static_cast<uint8_t>(max);
      } else {
        clean = false;
      }
    }
  }
  std::array<bool, kTeamTagSlotCount> tag_seen{};
  {
    Statement stmt(db_,
                   "SELECT tag,icon_id,saved,formation_type FROM role_team_tag "
                   "WHERE role_id=?1 ORDER BY tag");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const int64_t tag = sqlite3_column_int64(stmt.stmt, 0);
      const int64_t icon = sqlite3_column_int64(stmt.stmt, 1);
      const int64_t saved = sqlite3_column_int64(stmt.stmt, 2);
      const int64_t formation = sqlite3_column_int64(stmt.stmt, 3);
      const bool valid = tag >= 0 &&
                         tag < static_cast<int64_t>(kTeamTagSlotCount) &&
                         icon >= 0 && icon <= 0xFF && (saved == 0 || saved == 1) &&
                         formation >= 0 && formation <= 0xFF &&
                         !tag_seen[static_cast<size_t>(tag)];
      if (!valid) {
        clean = false;
        continue;
      }
      tag_seen[static_cast<size_t>(tag)] = true;
      role->team_tag_icons[static_cast<size_t>(tag)] =
          static_cast<uint8_t>(icon);
      TeamTagSnapshot& snapshot =
          role->team_tag_snapshots[static_cast<size_t>(tag)];
      snapshot.saved = saved != 0;
      snapshot.formation_type = static_cast<uint8_t>(formation);
    }
  }
  std::array<std::array<std::array<bool, 256>, 2>, kTeamTagSlotCount>
      member_seen{};
  {
    Statement stmt(db_,
                   "SELECT tag,kind,pos,ger_uid FROM role_team_tag_member "
                   "WHERE role_id=?1 ORDER BY tag,kind,pos");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const int64_t tag = sqlite3_column_int64(stmt.stmt, 0);
      const int64_t kind = sqlite3_column_int64(stmt.stmt, 1);
      const int64_t pos = sqlite3_column_int64(stmt.stmt, 2);
      const int64_t uid = sqlite3_column_int64(stmt.stmt, 3);
      const bool valid = tag >= 0 &&
                         tag < static_cast<int64_t>(kTeamTagSlotCount) &&
                         tag_seen[static_cast<size_t>(tag)] && (kind == 0 || kind == 1) &&
                         pos >= 0 && pos <= 0xFF &&
                         (kind != 0 || (pos >= 1 && pos <= 8)) &&
                         (kind != 1 || pos >= 1) && uid > 0;
      if (!valid ||
          member_seen[static_cast<size_t>(tag)][static_cast<size_t>(kind)]
                     [static_cast<size_t>(pos)]) {
        clean = false;
        continue;
      }
      member_seen[static_cast<size_t>(tag)][static_cast<size_t>(kind)]
                 [static_cast<size_t>(pos)] = true;
      TeamTagMember member;
      member.pos = static_cast<uint8_t>(pos);
      member.ger_uid = static_cast<uint64_t>(uid);
      if (kind == 0) {
        role->team_tag_snapshots[static_cast<size_t>(tag)].members.push_back(
            std::move(member));
      } else {
        role->team_tag_snapshots[static_cast<size_t>(tag)].lieutenants.push_back(
            std::move(member));
      }
    }
  }
  {
    Statement stmt(db_,
                   "SELECT tag,kind,member_pos,entry_kind,ord,entry_pos,"
                   "entry_uid FROM role_team_tag_entry WHERE role_id=?1 "
                   "ORDER BY tag,kind,member_pos,entry_kind,ord");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const int64_t tag = sqlite3_column_int64(stmt.stmt, 0);
      const int64_t kind = sqlite3_column_int64(stmt.stmt, 1);
      const int64_t member_pos = sqlite3_column_int64(stmt.stmt, 2);
      const int64_t entry_kind = sqlite3_column_int64(stmt.stmt, 3);
      const int64_t ord = sqlite3_column_int64(stmt.stmt, 4);
      const int64_t pos = sqlite3_column_int64(stmt.stmt, 5);
      const int64_t uid = sqlite3_column_int64(stmt.stmt, 6);
      const bool valid = tag >= 0 &&
                         tag < static_cast<int64_t>(kTeamTagSlotCount) &&
                         tag_seen[static_cast<size_t>(tag)] && (kind == 0 || kind == 1) &&
                         member_pos >= 0 && member_pos <= 0xFF &&
                         (entry_kind == 0 || entry_kind == 1) && ord >= 0 &&
                         ord <= 0xFFFF && pos >= 0 && pos <= 0xFF && uid > 0;
      if (!valid) {
        clean = false;
        continue;
      }
      TeamTagSnapshot& snapshot =
          role->team_tag_snapshots[static_cast<size_t>(tag)];
      std::vector<TeamTagMember>& members =
          kind == 0 ? snapshot.members : snapshot.lieutenants;
      TeamTagMember* member = nullptr;
      for (TeamTagMember& candidate : members) {
        if (candidate.pos == static_cast<uint8_t>(member_pos)) {
          member = &candidate;
          break;
        }
      }
      if (member == nullptr) {
        clean = false;
        continue;
      }
      std::vector<TeamTagItem>& entries =
          entry_kind == 0 ? member->items : member->diamonds;
      const bool duplicate = std::any_of(
          entries.begin(), entries.end(), [&](const TeamTagItem& existing) {
            return existing.pos == static_cast<uint8_t>(pos) &&
                   existing.uid == static_cast<uint64_t>(uid);
          });
      if (duplicate) {
        clean = false;
        continue;
      }
      entries.push_back(TeamTagItem{static_cast<uint8_t>(pos),
                                    static_cast<uint64_t>(uid)});
    }
  }
  role->team_tags_dirty = !clean;
  return true;
}

bool Repository::LoadItems(Role* role) {
  Statement stmt(db_, "SELECT item_id,count FROM item WHERE role_id=?1 ORDER BY item_id");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->items.push_back(ItemStack{static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0)),
                                    static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1))});
  }
  return true;
}

bool Repository::SaveItemLevels(const Role& role) {
  if (!role.item_levels_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_level WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, level] : role.item_levels) {
    if (level <= 1 || level > kMaxItemReinforceLevel) continue;
    if (role.FindItem(item_id) == nullptr) continue;
    Statement insert(db_,
                     "INSERT INTO item_level(role_id,item_id,level) "
                     "VALUES(?1,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt64(2, item_id);
    insert.BindInt(3, static_cast<int>(level));
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::LoadItemLevels(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,level FROM item_level WHERE role_id=?1 "
                 "ORDER BY item_id");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int raw_level = sqlite3_column_int(stmt.stmt, 1);
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL ||
        raw_level <= 1 || raw_level > kMaxItemReinforceLevel) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    role->item_levels[item_id] = static_cast<uint16_t>(raw_level);
  }
  if (pruned) role->item_levels_dirty = true;
  return true;
}

bool Repository::SaveItemEnchants(const Role& role) {
  if (!role.item_enchants_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_enchant WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, state] : role.item_enchants) {
    if (state.type < 1 || state.type > 8 || state.level < 1 ||
        state.level > kMaxItemEnchantLevel) {
      continue;
    }
    if (role.FindItem(item_id) == nullptr) continue;
    Statement insert(db_,
                     "INSERT INTO item_enchant(role_id,item_id,enchant_type,"
                     "enchant_level) VALUES(?1,?2,?3,?4)");
    insert.BindInt64(1, role.id);
    insert.BindInt64(2, item_id);
    insert.BindInt(3, state.type);
    insert.BindInt(4, state.level);
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::LoadItemEnchants(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,enchant_type,enchant_level FROM item_enchant "
                 "WHERE role_id=?1 ORDER BY item_id");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int type = sqlite3_column_int(stmt.stmt, 1);
    const int level = sqlite3_column_int(stmt.stmt, 2);
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || type < 1 || type > 8 ||
        level < 1 || level > kMaxItemEnchantLevel) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    role->item_enchants[item_id] = ItemEnchantState{
        static_cast<uint8_t>(type), static_cast<uint8_t>(level)};
  }
  if (pruned) role->item_enchants_dirty = true;
  return true;
}

bool Repository::SaveItemUpStars(const Role& role) {
  if (!role.item_up_stars_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_up_star WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, up_star] : role.item_up_stars) {
    if (up_star == 0 || up_star > kMaxItemUpStarLevel) continue;
    if (role.FindItem(item_id) == nullptr) continue;
    Statement insert(db_,
                     "INSERT INTO item_up_star(role_id,item_id,up_star) "
                     "VALUES(?1,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt64(2, item_id);
    insert.BindInt(3, static_cast<int>(up_star));
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::LoadItemUpStars(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,up_star FROM item_up_star WHERE role_id=?1 "
                 "ORDER BY item_id");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int up_star = sqlite3_column_int(stmt.stmt, 1);
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || up_star <= 0 ||
        up_star > kMaxItemUpStarLevel) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    role->item_up_stars[item_id] = static_cast<uint16_t>(up_star);
  }
  if (pruned) role->item_up_stars_dirty = true;
  return true;
}

bool Repository::SaveItemRanks(const Role& role) {
  if (!role.item_ranks_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_rank WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, rank] : role.item_ranks) {
    if (rank == 0 || rank > kMaxStoredItemRank) continue;
    if (role.FindItem(item_id) == nullptr) continue;
    Statement insert(db_,
                     "INSERT INTO item_rank(role_id,item_id,item_rank) "
                     "VALUES(?1,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt64(2, item_id);
    insert.BindInt(3, static_cast<int>(rank));
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::LoadItemRanks(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,item_rank FROM item_rank WHERE role_id=?1 "
                 "ORDER BY item_id");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int rank = sqlite3_column_int(stmt.stmt, 1);
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || rank <= 0 ||
        rank > kMaxStoredItemRank) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    role->item_ranks[item_id] = static_cast<uint8_t>(rank);
  }
  if (pruned) role->item_ranks_dirty = true;
  return true;
}

bool Repository::SaveItemLegends(const Role& role) {
  if (!role.item_legends_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_legend WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, level] : role.item_legends) {
    if (level == 0 || level > kMaxItemLegendLevel) continue;
    if (role.FindItem(item_id) == nullptr) continue;
    Statement insert(db_,
                     "INSERT INTO item_legend(role_id,item_id,legend_level) "
                     "VALUES(?1,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt64(2, item_id);
    insert.BindInt(3, static_cast<int>(level));
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::LoadItemLegends(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,legend_level FROM item_legend WHERE role_id=?1 "
                 "ORDER BY item_id");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int level = sqlite3_column_int(stmt.stmt, 1);
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || level <= 0 ||
        level > kMaxItemLegendLevel) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    role->item_legends[item_id] = static_cast<uint8_t>(level);
  }
  if (pruned) role->item_legends_dirty = true;
  return true;
}

bool Repository::SaveItemExps(const Role& role) {
  if (!role.item_exps_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_exp WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, exp] : role.item_exps) {
    if (exp == 0) continue;
    if (role.FindItem(item_id) == nullptr) continue;
    Statement insert(db_,
                     "INSERT INTO item_exp(role_id,item_id,item_exp) "
                     "VALUES(?1,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt64(2, item_id);
    insert.BindInt64(3, static_cast<int64_t>(exp));
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::LoadItemExps(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,item_exp FROM item_exp WHERE role_id=?1 "
                 "ORDER BY item_id");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t raw_exp = sqlite3_column_int64(stmt.stmt, 1);
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || raw_exp <= 0 ||
        raw_exp > 0xFFFFFFFFLL) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    role->item_exps[item_id] = static_cast<uint32_t>(raw_exp);
  }
  if (pruned) role->item_exps_dirty = true;
  return true;
}

namespace {

std::string EncodeZRefineChoices(const std::vector<ZEquipAttr>& choices) {
  std::string out;
  for (const ZEquipAttr& attr : choices) {
    if (!out.empty()) out.push_back(';');
    out += std::to_string(static_cast<unsigned>(attr.slot));
    out.push_back(':');
    out += std::to_string(static_cast<unsigned>(attr.type));
    out.push_back(':');
    out += std::to_string(static_cast<unsigned>(attr.value));
  }
  return out;
}

bool DecodeZRefineChoices(const std::string& text,
                          std::vector<ZEquipAttr>* out) {
  out->clear();
  if (text.empty() || text.size() > 4096) return false;
  size_t start = 0;
  while (start <= text.size()) {
    const size_t end = text.find(';', start);
    const std::string token = text.substr(
        start, end == std::string::npos ? std::string::npos : end - start);
    if (token.empty()) return false;
    unsigned slot = 0;
    unsigned type = 0;
    unsigned long long value = 0;
    if (std::sscanf(token.c_str(), "%u:%u:%llu", &slot, &type, &value) != 3) {
      return false;
    }
    if (slot == 0 || slot > 20 || type == 0 || type > 0xFF ||
        value == 0 || value > 0xFFFFFFFFULL) {
      return false;
    }
    out->push_back(ZEquipAttr{static_cast<uint8_t>(slot),
                              static_cast<uint8_t>(type),
                              static_cast<uint32_t>(value)});
    if (out->size() > 20) return false;
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return !out->empty();
}

}  // namespace

bool Repository::SaveItemZAttrs(const Role& role) {
  if (!role.item_z_attrs_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_z_attr WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, attrs] : role.item_z_attrs) {
    if (role.FindItem(item_id) == nullptr) continue;
    for (const ZEquipAttr& attr : attrs) {
      if (attr.type == 0 || attr.value == 0) continue;
      if (attr.slot < 1 || attr.slot > 4) continue;
      Statement insert(db_,
                       "INSERT INTO item_z_attr(role_id,item_id,slot,"
                       "attr_type,attr_value) VALUES(?1,?2,?3,?4,?5)");
      insert.BindInt64(1, role.id);
      insert.BindInt64(2, item_id);
      insert.BindInt(3, attr.slot);
      insert.BindInt(4, attr.type);
      insert.BindInt64(5, static_cast<int64_t>(attr.value));
      if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
    }
  }
  return true;
}

bool Repository::LoadItemZAttrs(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,slot,attr_type,attr_value FROM item_z_attr "
                 "WHERE role_id=?1 ORDER BY item_id,slot");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t raw_slot = sqlite3_column_int64(stmt.stmt, 1);
    const int64_t raw_type = sqlite3_column_int64(stmt.stmt, 2);
    const int64_t raw_value = sqlite3_column_int64(stmt.stmt, 3);
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || raw_slot < 1 ||
        raw_slot > 4 || raw_type < 1 || raw_type > 0xFF || raw_value <= 0 ||
        raw_value > 0xFFFFFFFFLL) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    role->item_z_attrs[item_id][static_cast<size_t>(raw_slot - 1)] =
        ZEquipAttr{static_cast<uint8_t>(raw_slot),
                   static_cast<uint8_t>(raw_type),
                   static_cast<uint32_t>(raw_value)};
  }
  if (pruned) role->item_z_attrs_dirty = true;
  return true;
}

bool Repository::SaveItemZRefines(const Role& role) {
  if (!role.item_z_refines_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_z_refine WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, pending] : role.item_z_refines) {
    if (role.FindItem(item_id) == nullptr) continue;
    if (pending.slot < 1 || pending.slot > 4 || pending.choices.empty()) {
      continue;
    }
    Statement insert(db_,
                     "INSERT INTO item_z_refine(role_id,item_id,slot,choices) "
                     "VALUES(?1,?2,?3,?4)");
    insert.BindInt64(1, role.id);
    insert.BindInt64(2, item_id);
    insert.BindInt(3, pending.slot);
    insert.BindText(4, EncodeZRefineChoices(pending.choices));
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::LoadItemZRefines(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,slot,choices FROM item_z_refine "
                 "WHERE role_id=?1 ORDER BY item_id");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t raw_slot = sqlite3_column_int64(stmt.stmt, 1);
    const unsigned char* choices_text =
        sqlite3_column_text(stmt.stmt, 2);
    std::vector<ZEquipAttr> choices;
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || raw_slot < 1 ||
        raw_slot > 4 || choices_text == nullptr ||
        !DecodeZRefineChoices(
            reinterpret_cast<const char*>(choices_text), &choices)) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    role->item_z_refines[item_id] =
        ZEquipPendingRefine{static_cast<uint8_t>(raw_slot),
                            std::move(choices)};
  }
  if (pruned) role->item_z_refines_dirty = true;
  return true;
}

namespace {

std::string EncodeFormationRefineChoices(
    const std::vector<FormationEquipAttr>& choices) {
  std::string out;
  for (const FormationEquipAttr& attr : choices) {
    if (!out.empty()) out.push_back(';');
    out += std::to_string(static_cast<unsigned>(attr.slot));
    out.push_back(':');
    out += std::to_string(static_cast<unsigned>(attr.type));
    out.push_back(':');
    out += std::to_string(static_cast<unsigned>(attr.value));
  }
  return out;
}

bool DecodeFormationRefineChoices(const std::string& text,
                                  std::vector<FormationEquipAttr>* out) {
  out->clear();
  if (text.empty() || text.size() > 4096) return false;
  size_t start = 0;
  while (start <= text.size()) {
    const size_t end = text.find(';', start);
    const std::string token = text.substr(
        start, end == std::string::npos ? std::string::npos : end - start);
    if (token.empty()) return false;
    unsigned slot = 0;
    unsigned type = 0;
    unsigned long long value = 0;
    if (std::sscanf(token.c_str(), "%u:%u:%llu", &slot, &type, &value) != 3) {
      return false;
    }
    if (slot == 0 || slot > 20 || type == 0 || type > 0xFF ||
        value == 0 || value > 0xFFFFFFFFULL) {
      return false;
    }
    out->push_back(FormationEquipAttr{static_cast<uint8_t>(slot),
                                      static_cast<uint8_t>(type),
                                      static_cast<uint32_t>(value)});
    if (out->size() > 20) return false;
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return !out->empty();
}

}  // namespace

bool Repository::SaveItemFormationAttrs(const Role& role) {
  if (!role.item_formation_attrs_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_formation_attr WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, attrs] : role.item_formation_attrs) {
    if (role.FindItem(item_id) == nullptr) continue;
    for (const FormationEquipAttr& attr : attrs) {
      if (attr.type == 0 || attr.value == 0) continue;
      if (attr.slot < 1 || attr.slot > kFormationEquipAttrSlots) continue;
      Statement insert(db_,
                       "INSERT INTO item_formation_attr(role_id,item_id,slot,"
                       "attr_type,attr_value) VALUES(?1,?2,?3,?4,?5)");
      insert.BindInt64(1, role.id);
      insert.BindInt64(2, item_id);
      insert.BindInt(3, attr.slot);
      insert.BindInt(4, attr.type);
      insert.BindInt64(5, static_cast<int64_t>(attr.value));
      if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
    }
  }
  return true;
}

bool Repository::LoadItemFormationAttrs(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,slot,attr_type,attr_value "
                 "FROM item_formation_attr WHERE role_id=?1 "
                 "ORDER BY item_id,slot");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t raw_slot = sqlite3_column_int64(stmt.stmt, 1);
    const int64_t raw_type = sqlite3_column_int64(stmt.stmt, 2);
    const int64_t raw_value = sqlite3_column_int64(stmt.stmt, 3);
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || raw_slot < 1 ||
        raw_slot > kFormationEquipAttrSlots || raw_type < 1 ||
        raw_type > 0xFF || raw_value <= 0 || raw_value > 0xFFFFFFFFLL) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    role->item_formation_attrs[item_id]
                              [static_cast<size_t>(raw_slot - 1)] =
        FormationEquipAttr{static_cast<uint8_t>(raw_slot),
                           static_cast<uint8_t>(raw_type),
                           static_cast<uint32_t>(raw_value)};
  }
  if (pruned) role->item_formation_attrs_dirty = true;
  return true;
}

bool Repository::SaveItemFormationRefines(const Role& role) {
  if (!role.item_formation_refines_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_formation_refine WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, pending] : role.item_formation_refines) {
    if (role.FindItem(item_id) == nullptr) continue;
    if (pending.slot < 1 || pending.slot > kFormationEquipAttrSlots ||
        pending.choices.empty()) {
      continue;
    }
    Statement insert(
        db_,
        "INSERT INTO item_formation_refine(role_id,item_id,slot,choices) "
        "VALUES(?1,?2,?3,?4)");
    insert.BindInt64(1, role.id);
    insert.BindInt64(2, item_id);
    insert.BindInt(3, pending.slot);
    insert.BindText(4, EncodeFormationRefineChoices(pending.choices));
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::LoadItemFormationRefines(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,slot,choices FROM item_formation_refine "
                 "WHERE role_id=?1 ORDER BY item_id");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t raw_slot = sqlite3_column_int64(stmt.stmt, 1);
    const unsigned char* choices_text = sqlite3_column_text(stmt.stmt, 2);
    std::vector<FormationEquipAttr> choices;
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || raw_slot < 1 ||
        raw_slot > kFormationEquipAttrSlots || choices_text == nullptr ||
        !DecodeFormationRefineChoices(
            reinterpret_cast<const char*>(choices_text), &choices)) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    role->item_formation_refines[item_id] =
        FormationEquipPendingRefine{static_cast<uint8_t>(raw_slot),
                                    std::move(choices)};
  }
  if (pruned) role->item_formation_refines_dirty = true;
  return true;
}

bool Repository::SaveItemAlphaDiamonds(const Role& role) {
  if (!role.item_alpha_diamonds_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_alpha_diamond WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  std::unordered_set<uint32_t> seen_diamonds;
  for (const auto& [equip_id, state] : role.item_alpha_diamonds) {
    if (role.FindItem(equip_id) == nullptr) continue;
    for (size_t i = 0; i < state.diamond_ids.size(); ++i) {
      const uint32_t diamond_id = state.diamond_ids[i];
      if (diamond_id == 0 || diamond_id == equip_id) continue;
      if (role.FindItem(diamond_id) == nullptr) continue;
      if (!seen_diamonds.insert(diamond_id).second) continue;
      const uint8_t slot =
          static_cast<uint8_t>(kAlphaEquipDiamondSlotMin + i);
      Statement insert(
          db_,
          "INSERT INTO item_alpha_diamond(role_id,equip_item_id,slot,"
          "diamond_item_id) VALUES(?1,?2,?3,?4)");
      insert.BindInt64(1, role.id);
      insert.BindInt64(2, equip_id);
      insert.BindInt64(3, slot);
      insert.BindInt64(4, diamond_id);
      if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
    }
  }
  return true;
}

bool Repository::LoadItemAlphaDiamonds(Role* role) {
  Statement stmt(
      db_,
      "SELECT equip_item_id,slot,diamond_item_id FROM item_alpha_diamond "
      "WHERE role_id=?1 ORDER BY equip_item_id,slot");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  std::unordered_set<uint32_t> seen_diamonds;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_equip = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t raw_slot = sqlite3_column_int64(stmt.stmt, 1);
    const int64_t raw_diamond = sqlite3_column_int64(stmt.stmt, 2);
    if (raw_equip <= 0 || raw_equip > 0xFFFFFFFFLL ||
        raw_slot < kAlphaEquipDiamondSlotMin ||
        raw_slot > kAlphaEquipDiamondSlotMax || raw_diamond <= 0 ||
        raw_diamond > 0xFFFFFFFFLL || raw_diamond == raw_equip) {
      pruned = true;
      continue;
    }
    const uint32_t equip_id = static_cast<uint32_t>(raw_equip);
    const uint32_t diamond_id = static_cast<uint32_t>(raw_diamond);
    if (role->FindItem(equip_id) == nullptr ||
        role->FindItem(diamond_id) == nullptr ||
        !seen_diamonds.insert(diamond_id).second) {
      pruned = true;
      continue;
    }
    const uint8_t slot = static_cast<uint8_t>(raw_slot);
    if (role->AlphaEquipDiamondAt(equip_id, slot) != 0 ||
        role->AlphaEquipDiamondOwner(diamond_id).first != 0) {
      pruned = true;
      continue;
    }
    role->item_alpha_diamonds[equip_id].diamond_ids[static_cast<size_t>(
        slot - kAlphaEquipDiamondSlotMin)] = diamond_id;
  }
  if (pruned) role->item_alpha_diamonds_dirty = true;
  return true;
}

bool Repository::SaveItemAlphaRanks(const Role& role) {
  if (!role.item_alpha_ranks_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_alpha_rank WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, rank] : role.item_alpha_ranks) {
    if (rank == 0) continue;
    if (role.FindItem(item_id) == nullptr) continue;
    Statement insert(
        db_,
        "INSERT INTO item_alpha_rank(role_id,item_id,alpha_rank) "
        "VALUES(?1,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt64(2, item_id);
    insert.BindInt(3, static_cast<int>(rank));
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::LoadItemAlphaRanks(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,alpha_rank FROM item_alpha_rank "
                 "WHERE role_id=?1 ORDER BY item_id");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t raw_rank = sqlite3_column_int64(stmt.stmt, 1);
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || raw_rank <= 0 ||
        raw_rank > 0xFFFFLL) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    role->item_alpha_ranks[item_id] = static_cast<uint16_t>(raw_rank);
  }
  if (pruned) role->item_alpha_ranks_dirty = true;
  return true;
}

bool Repository::SaveItemAlphaSouls(const Role& role) {
  if (!role.item_alpha_souls_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_alpha_soul WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, soul_id] : role.item_alpha_souls) {
    if (soul_id == 0) continue;
    if (role.FindItem(item_id) == nullptr) continue;
    Statement insert(
        db_,
        "INSERT INTO item_alpha_soul(role_id,item_id,alpha_soul_id) "
        "VALUES(?1,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt64(2, item_id);
    insert.BindInt(3, static_cast<int>(soul_id));
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::LoadItemAlphaSouls(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,alpha_soul_id FROM item_alpha_soul "
                 "WHERE role_id=?1 ORDER BY item_id");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t raw_soul = sqlite3_column_int64(stmt.stmt, 1);
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || raw_soul <= 0 ||
        raw_soul > 0xFFFFLL) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    role->item_alpha_souls[item_id] = static_cast<uint16_t>(raw_soul);
  }
  if (pruned) role->item_alpha_souls_dirty = true;
  return true;
}

bool Repository::SaveItemSoulAttrs(const Role& role) {
  if (!role.item_soul_attrs_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_soul_attr WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, attrs] : role.item_soul_attrs) {
    if (role.FindItem(item_id) == nullptr) continue;
    for (const SoulEquipAttr& attr : attrs) {
      if (attr.type == 0 || attr.value == 0) continue;
      if (attr.slot < 1 || attr.slot > kSoulEquipAttrSlots) continue;
      Statement insert(db_,
                       "INSERT INTO item_soul_attr(role_id,item_id,slot,"
                       "attr_type,attr_value) VALUES(?1,?2,?3,?4,?5)");
      insert.BindInt64(1, role.id);
      insert.BindInt64(2, item_id);
      insert.BindInt(3, attr.slot);
      insert.BindInt(4, attr.type);
      insert.BindInt64(5, static_cast<int64_t>(attr.value));
      if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
    }
  }
  return true;
}

bool Repository::LoadItemSoulAttrs(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,slot,attr_type,attr_value FROM item_soul_attr "
                 "WHERE role_id=?1 ORDER BY item_id,slot");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t raw_slot = sqlite3_column_int64(stmt.stmt, 1);
    const int64_t raw_type = sqlite3_column_int64(stmt.stmt, 2);
    const int64_t raw_value = sqlite3_column_int64(stmt.stmt, 3);
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || raw_slot < 1 ||
        raw_slot > kSoulEquipAttrSlots || raw_type < 1 || raw_type > 0xFF ||
        raw_value <= 0 || raw_value > 0xFFFFFFFFLL) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    const uint8_t slot = static_cast<uint8_t>(raw_slot);
    if (role->ItemSoulAttr(item_id, slot).type != 0) {
      pruned = true;
      continue;
    }
    role->item_soul_attrs[item_id][static_cast<size_t>(slot - 1)] =
        SoulEquipAttr{slot, static_cast<uint8_t>(raw_type),
                      static_cast<uint32_t>(raw_value)};
  }
  if (pruned) role->item_soul_attrs_dirty = true;
  return true;
}

bool Repository::SaveGerCrystals(const Role& role) {
  if (!role.ger_crystals_dirty) return true;
  {
    Statement del(db_, "DELETE FROM ger_crystal WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [key, state] : role.ger_crystals) {
    if (state.IsDefault()) continue;
    if (role.FindGer(key.first) == nullptr) continue;
    if (state.rank < 1 || state.rank > 7 || state.level < 1 ||
        state.level > 0xFFFF || state.rank_exp > 0x7FFFFFFFFFFFFFFFULL ||
        state.level_exp > 0x7FFFFFFFFFFFFFFFULL) {
      continue;
    }
    Statement insert(
        db_,
        "INSERT INTO ger_crystal(role_id,ger_id,crystal_type,crystal_rank,"
        "crystal_level,level_exp,rank_exp) VALUES(?1,?2,?3,?4,?5,?6,?7)");
    insert.BindInt64(1, role.id);
    insert.BindInt64(2, key.first);
    insert.BindInt(3, static_cast<int>(key.second));
    insert.BindInt(4, static_cast<int>(state.rank));
    insert.BindInt(5, static_cast<int>(state.level));
    insert.BindInt64(6, static_cast<int64_t>(state.level_exp));
    insert.BindInt64(7, static_cast<int64_t>(state.rank_exp));
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::LoadGerCrystals(Role* role) {
  Statement stmt(db_,
                 "SELECT ger_id,crystal_type,crystal_rank,crystal_level,"
                 "level_exp,rank_exp FROM ger_crystal WHERE role_id=?1 "
                 "ORDER BY ger_id,crystal_type");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t ger_id = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t raw_type = sqlite3_column_int64(stmt.stmt, 1);
    const int64_t raw_rank = sqlite3_column_int64(stmt.stmt, 2);
    const int64_t raw_level = sqlite3_column_int64(stmt.stmt, 3);
    const int64_t raw_level_exp = sqlite3_column_int64(stmt.stmt, 4);
    const int64_t raw_rank_exp = sqlite3_column_int64(stmt.stmt, 5);
    if (ger_id <= 0 || raw_type < 1 || raw_type > 12 || raw_rank < 1 ||
        raw_rank > 7 || raw_level < 1 || raw_level > 0xFFFF ||
        raw_level_exp < 0 || raw_rank_exp < 0 ||
        role->FindGer(ger_id) == nullptr) {
      pruned = true;
      continue;
    }
    GerCrystalState state;
    state.rank = static_cast<uint8_t>(raw_rank);
    state.level = static_cast<uint16_t>(raw_level);
    state.level_exp = static_cast<uint64_t>(raw_level_exp);
    state.rank_exp = static_cast<uint64_t>(raw_rank_exp);
    if (state.IsDefault()) continue;
    role->ger_crystals[{ger_id, static_cast<uint8_t>(raw_type)}] = state;
  }
  if (pruned) role->ger_crystals_dirty = true;
  return true;
}

bool Repository::SaveItemRankOverTims(const Role& role) {
  if (!role.item_rank_over_tims_dirty) return true;
  {
    Statement del(db_, "DELETE FROM item_rank_over_tim WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, exp] : role.item_rank_over_tims) {
    if (exp == 0) continue;
    if (role.FindItem(item_id) == nullptr) continue;
    Statement insert(db_,
                     "INSERT INTO item_rank_over_tim(role_id,item_id,"
                     "rank_over_tim) VALUES(?1,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt64(2, item_id);
    insert.BindInt64(3, static_cast<int64_t>(exp));
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::LoadItemRankOverTims(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,rank_over_tim FROM item_rank_over_tim "
                 "WHERE role_id=?1 ORDER BY item_id");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t raw_exp = sqlite3_column_int64(stmt.stmt, 1);
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || raw_exp <= 0 ||
        raw_exp > 0xFFFFFFFFLL) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    if (role->FindItem(item_id) == nullptr) {
      pruned = true;
      continue;
    }
    role->item_rank_over_tims[item_id] =
        static_cast<uint32_t>(raw_exp);
  }
  if (pruned) role->item_rank_over_tims_dirty = true;
  return true;
}

bool Repository::SaveFormation(Role& role) {
  role.NormalizeFormation();
  if (!role.formation_dirty) return true;
  {
    Statement del(db_, "DELETE FROM role_formation WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (size_t i = 0; i < Role::kFormationSlots; ++i) {
    Statement insert(db_,
                     "INSERT INTO role_formation(role_id,pos,ger_id) "
                     "VALUES(?1,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt(2, static_cast<int>(i + 1));
    insert.BindInt64(3, role.formation[i]);
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::SaveEquips(Role& role) {
  bool changed = role.equips_dirty;
  for (auto it = role.equips.begin(); it != role.equips.end();) {
    const EquipRecord& rec = it->second;
    const bool ger_ok = rec.ger_id == kTrainerEquipGerId ||
                        role.FindGer(static_cast<int64_t>(rec.ger_id)) != nullptr;
    if (role.FindItem(it->first) == nullptr || !ger_ok || rec.pos == 0) {
      it = role.equips.erase(it);
      changed = true;
    } else {
      ++it;
    }
  }
  if (!changed) return true;
  {
    Statement del(db_, "DELETE FROM item_equip WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [item_id, rec] : role.equips) {
    Statement insert(db_,
                     "INSERT INTO item_equip(role_id,item_id,ger_id,pos) "
                     "VALUES(?1,?2,?3,?4)");
    insert.BindInt64(1, role.id);
    insert.BindInt64(2, item_id);
    insert.BindInt64(3, static_cast<int64_t>(rec.ger_id));
    insert.BindInt(4, rec.pos);
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::LoadEquips(Role* role) {
  Statement stmt(db_,
                 "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=?1 "
                 "ORDER BY item_id");
  stmt.BindInt64(1, role->id);
  bool pruned = false;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t raw_item = sqlite3_column_int64(stmt.stmt, 0);
    const int64_t raw_ger = sqlite3_column_int64(stmt.stmt, 1);
    const int raw_pos = sqlite3_column_int(stmt.stmt, 2);
    if (raw_item <= 0 || raw_item > 0xFFFFFFFFLL || raw_ger <= 0 || raw_pos <= 0 ||
        raw_pos > 0xFF) {
      pruned = true;
      continue;
    }
    const uint32_t item_id = static_cast<uint32_t>(raw_item);
    const uint64_t ger_id = static_cast<uint64_t>(raw_ger);
    if (role->FindItem(item_id) == nullptr ||
        (ger_id != kTrainerEquipGerId &&
         role->FindGer(static_cast<int64_t>(ger_id)) == nullptr)) {
      pruned = true;
      continue;
    }
    role->equips[item_id] =
        EquipRecord{item_id, ger_id, static_cast<uint8_t>(raw_pos)};
  }
  if (pruned) role->equips_dirty = true;
  return true;
}

bool Repository::LoadDungeonClears(Role* role) {
  Statement stmt(db_,
                 "SELECT dungeon_id,stars,best_rounds FROM dungeon_clear WHERE role_id=?1 "
                 "ORDER BY dungeon_id");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    DungeonClear clear;
    clear.stars = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 1));
    clear.best_rounds = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 2));
    role->dungeon_clears[static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0))] = clear;
  }
  return true;
}

bool Repository::LoadChapterRewards(Role* role) {
  Statement stmt(db_,
                 "SELECT chapter_id,claimed,boss_claimed FROM chapter_reward WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const uint32_t chapter_id = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0));
    role->chapter_rewards[chapter_id] = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 1));
    if (sqlite3_column_int(stmt.stmt, 2) != 0) role->boss_claimed.insert(chapter_id);
  }
  return true;
}

bool Repository::LoadDungeonAttempts(Role* role) {
  Statement stmt(db_,
                 "SELECT dungeon_id,day,used,reset_times FROM dungeon_attempt WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    DungeonAttempt attempt;
    attempt.day = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1));
    attempt.used = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 2));
    attempt.reset_times = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 3));
    role->dungeon_attempts[static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0))] = attempt;
  }
  return true;
}

bool Repository::LoadShopPurchases(Role* role) {
  Statement stmt(db_, "SELECT goods_id,bought FROM shop_purchase WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->shop_purchases[static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0))] =
        static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1));
  }
  return true;
}

bool Repository::SaveShopPurchases(const Role& role) {
  if (!role.shop_purchases_dirty) return true;
  for (const auto& [goods_id, bought] : role.shop_purchases) {
    Statement stmt(db_,
                   "INSERT INTO shop_purchase(role_id,goods_id,bought) VALUES(?1,?2,?3) "
                   "ON CONFLICT(role_id,goods_id) DO UPDATE SET bought=?3");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, goods_id);
    stmt.BindInt(3, static_cast<int>(bought));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save shop purchase failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::SaveShopState(const Role& role) {
  if (role.shop_refresh_dirty) {
    for (const auto& [shop_id, refresh_sec] : role.shop_refresh_sec) {
      Statement stmt(db_,
                     "INSERT INTO shop_refresh(role_id,shop_id,refresh_sec) VALUES(?1,?2,?3) "
                     "ON CONFLICT(role_id,shop_id) DO UPDATE SET refresh_sec=?3");
      stmt.BindInt64(1, role.id);
      stmt.BindInt64(2, shop_id);
      stmt.BindInt64(3, refresh_sec);
      if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
        std::fprintf(stderr, "[db] save shop refresh failed: %s\n", sqlite3_errmsg(db_));
        return false;
      }
    }
  }
  if (role.family_limit_uses_dirty) {
    for (const auto& [shop_id, use_times] : role.family_limit_uses) {
      Statement stmt(db_,
                     "INSERT INTO shop_limit_use(role_id,shop_id,use_times) VALUES(?1,?2,?3) "
                     "ON CONFLICT(role_id,shop_id) DO UPDATE SET use_times=?3");
      stmt.BindInt64(1, role.id);
      stmt.BindInt64(2, shop_id);
      stmt.BindInt(3, use_times);
      if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
        std::fprintf(stderr, "[db] save shop limit use failed: %s\n", sqlite3_errmsg(db_));
        return false;
      }
    }
  }
  return true;
}

bool Repository::LoadShopState(Role* role) {
  {
    Statement stmt(db_, "SELECT shop_id,refresh_sec FROM shop_refresh WHERE role_id=?1");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      role->shop_refresh_sec[static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0))] =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1));
    }
  }
  {
    Statement stmt(db_, "SELECT shop_id,use_times FROM shop_limit_use WHERE role_id=?1");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      role->family_limit_uses[
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0))] =
          static_cast<uint16_t>(sqlite3_column_int64(stmt.stmt, 1));
    }
  }
  return true;
}

bool Repository::CreateRole(Role* role) {
  Statement stmt(db_,
                 "INSERT INTO role(account_id,name,energy_updated_at) VALUES(?1,?2,?3)");
  stmt.BindInt64(1, role->account_id);
  stmt.BindText(2, role->name);
  stmt.BindInt64(3, role->energy_updated_at);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] create role failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  role->id = sqlite3_last_insert_rowid(db_);

  for (Ger& ger : role->gers) {
    Statement insert(db_, "INSERT INTO ger(role_id,type_id,star,level,exp) VALUES(?1,?2,?3,?4,?5)");
    insert.BindInt64(1, role->id);
    insert.BindInt64(2, ger.type_id);
    insert.BindInt(3, ger.star);
    insert.BindInt(4, ger.level);
    insert.BindInt64(5, ger.exp);
    sqlite3_step(insert.stmt);
    ger.id = sqlite3_last_insert_rowid(db_);
  }
  SaveItems(*role);
  return true;
}

bool Repository::SaveGers(Role& role) {
  for (Ger& ger : role.gers) {
    // New gers (e.g. the starter created in OnRoleSelectGer) carry id==0;
    // UPDATE with id=0 matches no row, so the row (and the client-visible
    // gerID) never materializes -- the client then logs
    // "UID:0 ger instance not exist" and cannot leave the create scene.
    if (ger.id == 0) {
      Statement insert(
          db_,
          "INSERT INTO ger(role_id,type_id,star,level,exp,intelligence_lv,intelligence_exp,"
          "awake_skills,awake_resets,enormous_exp,enormous_level,enormous_skin,"
          "skin_id) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13)");
      insert.BindInt64(1, role.id);
      insert.BindInt64(2, ger.type_id);
      insert.BindInt(3, ger.star);
      insert.BindInt(4, ger.level);
      insert.BindInt64(5, ger.exp);
      insert.BindInt(6, ger.intelligence_lv);
      insert.BindInt64(7, static_cast<int64_t>(ger.intelligence_exp));
      insert.BindText(8, EncodeAwakeSkills(ger.awake_skill_ids));
      insert.BindText(9, EncodeAwakeResets(ger.reset_awake_skill_ids));
      insert.BindInt64(10, static_cast<int64_t>(ger.enormous_exp));
      insert.BindInt(11, static_cast<int>(ger.enormous_level));
      insert.BindInt(12, static_cast<int>(ger.enormous_skin));
      insert.BindInt64(13, static_cast<int64_t>(ger.skin_id));
      sqlite3_step(insert.stmt);
      ger.id = sqlite3_last_insert_rowid(db_);
      continue;
    }
    // type_id is mutable: mega evolution (0x339C) and mirror commit (0x28F3)
    // rewrite it in place, so the UPDATE has to carry it as well.
    Statement stmt(
        db_,
        "UPDATE ger SET type_id=?1,level=?2,exp=?3,star=?4,intelligence_lv=?5,"
        "intelligence_exp=?6,awake_skills=?7,awake_resets=?8,"
        "enormous_exp=?9,enormous_level=?10,enormous_skin=?11,skin_id=?12 "
        "WHERE id=?13");
    stmt.BindInt(1, ger.type_id);
    stmt.BindInt(2, ger.level);
    stmt.BindInt64(3, ger.exp);
    stmt.BindInt(4, ger.star);
    stmt.BindInt(5, ger.intelligence_lv);
    stmt.BindInt64(6, static_cast<int64_t>(ger.intelligence_exp));
    stmt.BindText(7, EncodeAwakeSkills(ger.awake_skill_ids));
    stmt.BindText(8, EncodeAwakeResets(ger.reset_awake_skill_ids));
    stmt.BindInt64(9, static_cast<int64_t>(ger.enormous_exp));
    stmt.BindInt(10, static_cast<int>(ger.enormous_level));
    stmt.BindInt(11, static_cast<int>(ger.enormous_skin));
    stmt.BindInt64(12, static_cast<int64_t>(ger.skin_id));
    stmt.BindInt64(13, ger.id);
    sqlite3_step(stmt.stmt);
  }
  // Drop the rows this role no longer owns.  Without this, removing a spirit
  // from role->gers (the 升星 material consumed by 0x28B8, and later 出售) only
  // vanished in memory: the row stayed in the table and LoadGers resurrected it
  // on the next login, so the sacrificed duplicate came back for free.
  std::vector<int64_t> dead;
  {
    std::vector<int64_t> owned(role.gers.size());
    std::transform(role.gers.begin(), role.gers.end(), owned.begin(),
                   [](const Ger& g) { return g.id; });
    Statement q(db_, "SELECT id FROM ger WHERE role_id=?1");
    q.BindInt64(1, role.id);
    while (sqlite3_step(q.stmt) == SQLITE_ROW) {
      const int64_t id = sqlite3_column_int64(q.stmt, 0);
      if (std::find(owned.begin(), owned.end(), id) == owned.end()) dead.push_back(id);
    }
  }
  for (const int64_t id : dead) {
    Statement del(db_, "DELETE FROM ger WHERE id=?1");
    del.BindInt64(1, id);
    sqlite3_step(del.stmt);
  }
  return true;
}

bool Repository::SaveMedals(Role& role) {
  if (!role.medals_dirty) return true;
  std::vector<int64_t> owned;
  owned.reserve(role.medals.size());
  for (const Medal& medal : role.medals) {
    if (medal.id != 0) owned.push_back(medal.id);
  }
  std::vector<int64_t> dead;
  {
    Statement q(db_, "SELECT id FROM medal WHERE role_id=?1");
    q.BindInt64(1, role.id);
    while (sqlite3_step(q.stmt) == SQLITE_ROW) {
      const int64_t id = sqlite3_column_int64(q.stmt, 0);
      if (std::find(owned.begin(), owned.end(), id) == owned.end()) dead.push_back(id);
    }
  }
  for (const int64_t id : dead) {
    Statement del(db_, "DELETE FROM medal WHERE role_id=?1 AND id=?2");
    del.BindInt64(1, role.id);
    del.BindInt64(2, id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (Medal& medal : role.medals) {
    if (medal.id == 0) {
      Statement insert(db_,
                       "INSERT INTO medal(role_id,item_id,kind,slot,ger_id,attr_value,level) "
                       "VALUES(?1,?2,?3,?4,?5,?6,?7)");
      insert.BindInt64(1, role.id);
      insert.BindInt64(2, medal.item_id);
      insert.BindInt(3, medal.kind);
      insert.BindInt(4, medal.slot);
      insert.BindInt64(5, medal.ger_id);
      insert.BindInt64(6, medal.attr_value);
      insert.BindInt(7, medal.level);
      if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
      medal.id = sqlite3_last_insert_rowid(db_);
      continue;
    }
    Statement stmt(db_,
                   "UPDATE medal SET item_id=?1,kind=?2,slot=?3,ger_id=?4,"
                   "attr_value=?5,level=?6 WHERE id=?7 AND role_id=?8");
    stmt.BindInt64(1, medal.item_id);
    stmt.BindInt(2, medal.kind);
    stmt.BindInt(3, medal.slot);
    stmt.BindInt64(4, medal.ger_id);
    stmt.BindInt64(5, medal.attr_value);
    stmt.BindInt(6, medal.level);
    stmt.BindInt64(7, medal.id);
    stmt.BindInt64(8, role.id);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) return false;
  }
  role.medals_dirty = false;
  return true;
}

bool Repository::SaveMedalStates(const Role& role) {
  if (!role.medal_states_dirty) return true;
  {
    Statement del(db_, "DELETE FROM medal_state WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const uint32_t item_id : role.medal_states) {
    Statement ins(db_, "INSERT INTO medal_state(role_id,item_id) VALUES(?1,?2)");
    ins.BindInt64(1, role.id);
    ins.BindInt64(2, item_id);
    if (sqlite3_step(ins.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::SaveMedalTasks(const Role& role) {
  if (!role.medal_tasks_dirty) return true;
  {
    Statement del(db_, "DELETE FROM medal_task WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const uint32_t task_id : role.medal_task_claims) {
    Statement ins(db_, "INSERT INTO medal_task(role_id,task_id) VALUES(?1,?2)");
    ins.BindInt64(1, role.id);
    ins.BindInt64(2, task_id);
    if (sqlite3_step(ins.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::SaveMedalProgress(const Role& role) {
  if (!role.medal_progress_dirty) return true;
  if (role.medal_battle_damage == 0) {
    Statement del(db_, "DELETE FROM medal_progress WHERE role_id=?1");
    del.BindInt64(1, role.id);
    return sqlite3_step(del.stmt) == SQLITE_DONE;
  }
  Statement stmt(db_,
                 "INSERT INTO medal_progress(role_id,battle_damage) VALUES(?1,?2) "
                 "ON CONFLICT(role_id) DO UPDATE SET battle_damage=?2");
  stmt.BindInt64(1, role.id);
  stmt.BindInt64(2, static_cast<int64_t>(role.medal_battle_damage));
  return sqlite3_step(stmt.stmt) == SQLITE_DONE;
}

bool Repository::SaveTalents(const Role& role) {
  if (!role.talents_dirty) return true;
  {
    Statement del(db_, "DELETE FROM role_talent WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [talent_id, state] : role.talents) {
    if (state.now_active == 0 && state.cooldown_until == 0) continue;
    Statement ins(db_,
                  "INSERT INTO role_talent(role_id,talent_id,now_active,cooldown_until) "
                  "VALUES(?1,?2,?3,?4)");
    ins.BindInt64(1, role.id);
    ins.BindInt64(2, talent_id);
    ins.BindInt(3, state.now_active);
    ins.BindInt64(4, state.cooldown_until);
    if (sqlite3_step(ins.stmt) != SQLITE_DONE) return false;
  }
  Statement meta(db_,
                 "INSERT INTO role_talent_meta(role_id,study_buy_times) VALUES(?1,?2) "
                 "ON CONFLICT(role_id) DO UPDATE SET study_buy_times=?2");
  meta.BindInt64(1, role.id);
  meta.BindInt(2, role.talent_study_buy_times);
  if (sqlite3_step(meta.stmt) != SQLITE_DONE) return false;
  return true;
}

bool Repository::SaveTrainer(const Role& role) {
  if (!role.trainer_dirty) return true;
  if (role.trainer_id == 0 && role.trainer_special_id == 0) {
    Statement del(db_, "DELETE FROM role_trainer WHERE role_id=?1");
    del.BindInt64(1, role.id);
    return sqlite3_step(del.stmt) == SQLITE_DONE;
  }
  Statement stmt(db_,
                 "INSERT INTO role_trainer(role_id,trainer_id,special_id) "
                 "VALUES(?1,?2,?3) "
                 "ON CONFLICT(role_id) DO UPDATE SET "
                 "trainer_id=?2,special_id=?3");
  stmt.BindInt64(1, role.id);
  stmt.BindInt64(2, role.trainer_id);
  stmt.BindInt(3, role.trainer_special_id);
  return sqlite3_step(stmt.stmt) == SQLITE_DONE;
}

bool Repository::SaveMirageTeam(Role& role) {
  if (!role.mirage_team_dirty) return true;
  {
    Statement del(db_, "DELETE FROM role_mirage_team WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  std::unordered_set<int64_t> seen;
  for (uint8_t slot = Role::kMirageTeamMinSlot;
       slot <= Role::kMirageTeamMaxSlot; ++slot) {
    int64_t ger_id = role.mirage_team[slot];
    if (ger_id <= 0 || role.FindGer(ger_id) == nullptr ||
        !seen.insert(ger_id).second) {
      role.mirage_team[slot] = 0;
      continue;
    }
    Statement insert(db_,
                     "INSERT INTO role_mirage_team(role_id,slot,ger_id) "
                     "VALUES(?1,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt(2, static_cast<int>(slot));
    insert.BindInt64(3, ger_id);
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::SaveTrainerProf(const Role& role) {
  if (!role.trainer_prof_dirty) return true;
  {
    Statement del(db_, "DELETE FROM role_trainer_prof WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [type, level] : role.trainer_career_levels) {
    if (type == 0 || level == 0) continue;
    Statement insert(db_,
                     "INSERT INTO role_trainer_prof(role_id,kind,type,level) "
                     "VALUES(?1,0,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt(2, type);
    insert.BindInt(3, level);
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  for (const auto& [type, level] : role.trainer_skill_levels) {
    if (type == 0 || level == 0) continue;
    Statement insert(db_,
                     "INSERT INTO role_trainer_prof(role_id,kind,type,level) "
                     "VALUES(?1,1,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt(2, type);
    insert.BindInt(3, level);
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::SaveBalanceTrainer(const Role& role) {
  if (!role.balance_trainer_parts_dirty) return true;
  {
    Statement del(db_, "DELETE FROM role_balance_trainer WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] delete role_balance_trainer failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  for (const auto& [key, state] : role.balance_trainer_parts) {
    if (state.level == 0 && state.exp == 0) continue;
    const int64_t ger_type = static_cast<int64_t>((key >> 8) & 0xFFFF);
    const int64_t position = static_cast<int64_t>(key & 0xFF);
    Statement stmt(
        db_,
        "INSERT INTO role_balance_trainer(role_id,ger_type,position_id,level,exp) "
        "VALUES(?1,?2,?3,?4,?5)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, ger_type);
    stmt.BindInt64(3, position);
    stmt.BindInt64(4, static_cast<int64_t>(state.level));
    stmt.BindInt64(5, static_cast<int64_t>(state.exp));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert role_balance_trainer failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::SavePetRaise(const Role& role) {
  if (!role.pet_raise_dirty) return true;
  {
    Statement del(db_, "DELETE FROM role_pet_raise WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
    Statement del2(db_, "DELETE FROM role_pet_raise_scene WHERE role_id=?1");
    del2.BindInt64(1, role.id);
    if (sqlite3_step(del2.stmt) != SQLITE_DONE) return false;
    Statement del3(db_, "DELETE FROM role_pet_raise_pet WHERE role_id=?1");
    del3.BindInt64(1, role.id);
    if (sqlite3_step(del3.stmt) != SQLITE_DONE) return false;
  }
  {
    Statement stmt(
        db_,
        "INSERT INTO role_pet_raise(role_id,end_time,adv_total,evolved_count,"
        "current_scene,current_pet) VALUES(?1,?2,?3,?4,?5,?6)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, static_cast<int64_t>(role.pet_raise_end_time));
    stmt.BindInt64(3, static_cast<int64_t>(role.pet_raise_adv_total));
    stmt.BindInt64(4, static_cast<int64_t>(role.pet_raise_evolved_count));
    stmt.BindInt64(5, static_cast<int64_t>(role.pet_raise_current_scene));
    stmt.BindInt64(6, static_cast<int64_t>(role.pet_raise_current_pet));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert role_pet_raise failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  for (size_t i = 0; i < role.pet_raise_scenes.size(); ++i) {
    const PetRaiseSceneState& scene = role.pet_raise_scenes[i];
    Statement stmt(
        db_,
        "INSERT INTO role_pet_raise_scene(role_id,scene_id,unlocked,status,"
        "adv_status,adv_map,adv_pet,adv_end,adv_cost,adv_free) "
        "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, static_cast<int64_t>(i + 1));
    stmt.BindInt64(3, static_cast<int64_t>(scene.unlocked));
    stmt.BindInt64(4, static_cast<int64_t>(scene.status));
    stmt.BindInt64(5, static_cast<int64_t>(scene.adv_status));
    stmt.BindInt64(6, static_cast<int64_t>(scene.adv_map));
    stmt.BindInt64(7, static_cast<int64_t>(scene.adv_pet_uid));
    stmt.BindInt64(8, static_cast<int64_t>(scene.adv_end));
    stmt.BindInt64(9, static_cast<int64_t>(scene.adv_cost));
    stmt.BindInt64(10, static_cast<int64_t>(scene.adv_free));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert role_pet_raise_scene failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  for (const PetRaisePetState& pet : role.pet_raise_pets) {
    Statement stmt(
        db_,
        "INSERT INTO role_pet_raise_pet(role_id,pet_uid,ger_id,level,growth,"
        "satiety,satiety_end,feed_count,quality,obtained_at,attr1,attr2,"
        "attr3,attr4,attr5,scene_id,scene_slot) "
        "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,?17)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, static_cast<int64_t>(pet.uid));
    stmt.BindInt64(3, static_cast<int64_t>(pet.ger_id));
    stmt.BindInt64(4, static_cast<int64_t>(pet.level));
    stmt.BindInt64(5, static_cast<int64_t>(pet.growth));
    stmt.BindInt64(6, static_cast<int64_t>(pet.satiety));
    stmt.BindInt64(7, static_cast<int64_t>(pet.satiety_end));
    stmt.BindInt64(8, static_cast<int64_t>(pet.feed_count));
    stmt.BindInt64(9, static_cast<int64_t>(pet.quality));
    stmt.BindInt64(10, static_cast<int64_t>(pet.obtained_at));
    for (size_t a = 0; a < pet.attrs.size(); ++a) {
      stmt.BindInt64(11 + static_cast<int>(a),
                     static_cast<int64_t>(pet.attrs[a]));
    }
    stmt.BindInt64(16, static_cast<int64_t>(pet.scene_id));
    stmt.BindInt64(17, static_cast<int64_t>(pet.scene_slot));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert role_pet_raise_pet failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::SaveGerSkins(const Role& role) {
  if (!role.ger_skins_dirty) return true;
  {
    Statement del(db_, "DELETE FROM role_ger_skin WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] clear ger skins failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  std::vector<uint32_t> skin_ids(role.owned_ger_skins.begin(),
                                 role.owned_ger_skins.end());
  std::sort(skin_ids.begin(), skin_ids.end());
  for (uint32_t skin_id : skin_ids) {
    Statement stmt(db_,
                   "INSERT INTO role_ger_skin(role_id,skin_id) VALUES(?1,?2)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, static_cast<int64_t>(skin_id));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert role_ger_skin failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::SaveSpecialTraining(const Role& role) {
  if (!role.special_training_dirty && !role.special_training_buffs_dirty) {
    return true;
  }
  for (const char* sql :
       {"DELETE FROM role_special_training_state WHERE role_id=?1",
        "DELETE FROM role_special_training_camp WHERE role_id=?1",
        "DELETE FROM role_special_training_master WHERE role_id=?1",
        "DELETE FROM role_special_training_buff WHERE role_id=?1"}) {
    Statement del(db_, sql);
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] clear special training failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  {
    Statement stmt(db_,
                   "INSERT INTO role_special_training_state(role_id,"
                   "next_refresh,roll) VALUES(?1,?2,?3)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, role.special_training_next_refresh);
    stmt.BindInt64(3, static_cast<int64_t>(role.special_training_roll));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert special training state failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  for (const auto& [room_id, camp] : role.special_training_camps) {
    Statement camp_stmt(
        db_,
        "INSERT INTO role_special_training_camp(role_id,room_id,"
        "ultimate_available) VALUES(?1,?2,?3)");
    camp_stmt.BindInt64(1, role.id);
    camp_stmt.BindInt64(2, static_cast<int64_t>(room_id));
    camp_stmt.BindInt64(3, camp.ultimate_available ? 1 : 0);
    if (sqlite3_step(camp_stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert special training camp failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
    for (size_t slot = 0; slot < camp.masters.size(); ++slot) {
      const SpecialTrainingMasterState& master = camp.masters[slot];
      Statement stmt(
          db_,
          "INSERT INTO role_special_training_master(role_id,room_id,slot,"
          "instructor_id,monster_tid,quality,active) VALUES(?1,?2,?3,?4,?5,?6,?7)");
      stmt.BindInt64(1, role.id);
      stmt.BindInt64(2, static_cast<int64_t>(room_id));
      stmt.BindInt64(3, static_cast<int64_t>(slot));
      stmt.BindInt64(4, static_cast<int64_t>(master.instructor_id));
      stmt.BindInt64(5, static_cast<int64_t>(master.monster_tid));
      stmt.BindInt64(6, static_cast<int64_t>(master.quality));
      stmt.BindInt64(7, master.active ? 1 : 0);
      if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
        std::fprintf(stderr, "[db] insert special training master failed: %s\n",
                     sqlite3_errmsg(db_));
        return false;
      }
    }
  }
  for (const auto& [ger_id, rooms] : role.special_training_buffs) {
    for (const auto& [room_id, instructors] : rooms) {
      for (const auto& [instructor_id, stack] : instructors) {
        if (stack == 0) continue;
        Statement stmt(db_,
                       "INSERT INTO role_special_training_buff(role_id,"
                       "ger_id,room_id,instructor_id,stack) "
                       "VALUES(?1,?2,?3,?4,?5)");
        stmt.BindInt64(1, role.id);
        stmt.BindInt64(2, ger_id);
        stmt.BindInt64(3, static_cast<int64_t>(room_id));
        stmt.BindInt64(4, static_cast<int64_t>(instructor_id));
        stmt.BindInt64(5, static_cast<int64_t>(stack));
        if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
          std::fprintf(stderr, "[db] insert special training buff failed: %s\n",
                       sqlite3_errmsg(db_));
          return false;
        }
      }
    }
  }
  return true;
}

bool Repository::LoadBounty(Role* role) {
  role->bounty = BountyState{};
  bool clean = true;
  {
    Statement stmt(db_,
                   "SELECT cycle_end,unlocked_tier FROM role_bounty_state "
                   "WHERE role_id=?1");
    stmt.BindInt64(1, role->id);
    if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const sqlite3_int64 cycle_end = sqlite3_column_int64(stmt.stmt, 0);
      const int tier = sqlite3_column_int(stmt.stmt, 1);
      if (cycle_end < 0 || cycle_end > 0xFFFFFFFFLL) {
        clean = false;
      } else {
        role->bounty.cycle_end = static_cast<uint32_t>(cycle_end);
      }
      if (tier < 1 || tier > static_cast<int>(kBountyTierCount)) {
        clean = false;
        role->bounty.unlocked_tier = 1;
      } else {
        role->bounty.unlocked_tier = static_cast<uint8_t>(tier);
      }
    }
  }
  {
    Statement stmt(db_,
                   "SELECT tier,remaining,bought FROM role_bounty_tier "
                   "WHERE role_id=?1 ORDER BY tier");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const int tier = sqlite3_column_int(stmt.stmt, 0);
      const sqlite3_int64 remaining = sqlite3_column_int64(stmt.stmt, 1);
      const sqlite3_int64 bought = sqlite3_column_int64(stmt.stmt, 2);
      if (tier < 1 || tier > static_cast<int>(kBountyTierCount) ||
          remaining < 0 || remaining > 0xFFFFFFFFLL || bought < 0 ||
          bought > 0xFFFFFFFFLL) {
        clean = false;
        continue;
      }
      BountyTierState& state =
          role->bounty.tiers[static_cast<size_t>(tier - 1)];
      state.remaining = static_cast<uint32_t>(remaining);
      state.bought = static_cast<uint32_t>(bought);
    }
  }
  {
    Statement stmt(db_,
                   "SELECT chapter_id,opened,passed,rewarded FROM "
                   "role_bounty_unit WHERE role_id=?1 ORDER BY chapter_id");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const int chapter_id = sqlite3_column_int(stmt.stmt, 0);
      if (chapter_id <= 0 || chapter_id > 0xFFFF) {
        clean = false;
        continue;
      }
      BountyUnitState unit;
      unit.opened = sqlite3_column_int(stmt.stmt, 1) != 0;
      unit.passed = sqlite3_column_int(stmt.stmt, 2) != 0;
      unit.rewarded = sqlite3_column_int(stmt.stmt, 3) != 0;
      if (!role->bounty.units
               .emplace(static_cast<uint16_t>(chapter_id), unit)
               .second) {
        clean = false;
      }
    }
  }
  role->bounty_dirty = !clean;
  return true;
}

bool Repository::LoadDoubleBattle(Role* role) {
  role->double_battle = DoubleBattleState{};
  bool clean = true;
  {
    Statement stmt(db_,
                   "SELECT signed_up,score,can_battle_time,max_time,"
                   "next_buy_cost,season_time,rank_type,rank_level,rank_num,"
                   "local_rank,last_rank,last_grade,last_grade_level,"
                   "last_score,last_sign_time,day,record_seq FROM "
                   "role_double_battle_state WHERE role_id=?1");
    stmt.BindInt64(1, role->id);
    if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      DoubleBattleState& state = role->double_battle;
      state.signed_up = sqlite3_column_int(stmt.stmt, 0) != 0;
      state.score = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1));
      state.can_battle_time =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 2));
      state.max_time = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 3));
      state.next_buy_cost =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 4));
      state.season_time =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 5));
      const int rank_type = sqlite3_column_int(stmt.stmt, 6);
      state.rank_type = rank_type <= 0 || rank_type > 0xFF
                            ? 1
                            : static_cast<uint8_t>(rank_type);
      state.rank_level =
          static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 7));
      state.rank_num = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 8));
      state.local_rank =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 9));
      state.last_rank =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 10));
      state.last_grade =
          static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 11));
      state.last_grade_level =
          static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 12));
      state.last_score =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 13));
      state.last_sign_time =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 14));
      state.day = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 15));
      state.record_seq =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 16));
    }
  }
  {
    std::unordered_set<int64_t> seen;
    Statement stmt(db_,
                   "SELECT pos,ger_id FROM role_double_battle_lineup "
                   "WHERE role_id=?1 ORDER BY pos");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      const int pos = sqlite3_column_int(stmt.stmt, 0);
      const int64_t ger_id = sqlite3_column_int64(stmt.stmt, 1);
      if (pos < 0 || pos >= 6 || ger_id <= 0 || !seen.insert(ger_id).second) {
        clean = false;
        continue;
      }
      role->double_battle.lineup.push_back(ger_id);
    }
  }
  {
    Statement stmt(db_,
                   "SELECT record_id,timestamp,win,flag0,flag1,players_blob,"
                   "fight_blob FROM role_double_battle_record WHERE role_id=?1 "
                   "ORDER BY record_id");
    stmt.BindInt64(1, role->id);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      DoubleBattleRecordState rec;
      const sqlite3_int64 record_id = sqlite3_column_int64(stmt.stmt, 0);
      if (record_id <= 0) {
        clean = false;
        continue;
      }
      rec.record_id = static_cast<uint64_t>(record_id);
      rec.timestamp =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1));
      rec.win = sqlite3_column_int(stmt.stmt, 2) != 0 ? 1 : 0;
      rec.flag0 = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 3));
      rec.flag1 = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 4));
      const void* players = sqlite3_column_blob(stmt.stmt, 5);
      const int players_len = sqlite3_column_bytes(stmt.stmt, 5);
      if (players != nullptr && players_len > 0) {
        rec.players_blob.assign(static_cast<const uint8_t*>(players),
                                static_cast<const uint8_t*>(players) +
                                    players_len);
      }
      const void* fight = sqlite3_column_blob(stmt.stmt, 6);
      const int fight_len = sqlite3_column_bytes(stmt.stmt, 6);
      if (fight != nullptr && fight_len > 0) {
        rec.fight_blob.assign(static_cast<const uint8_t*>(fight),
                              static_cast<const uint8_t*>(fight) + fight_len);
      }
      role->double_battle.records.push_back(std::move(rec));
    }
  }
  role->double_battle_dirty = !clean;
  return true;
}

bool Repository::SaveBounty(const Role& role) {
  if (!role.bounty_dirty) return true;
  for (const char* sql :
       {"DELETE FROM role_bounty_state WHERE role_id=?1",
        "DELETE FROM role_bounty_tier WHERE role_id=?1",
        "DELETE FROM role_bounty_unit WHERE role_id=?1"}) {
    Statement del(db_, sql);
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] clear bounty failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  {
    Statement stmt(db_,
                   "INSERT INTO role_bounty_state(role_id,cycle_end,"
                   "unlocked_tier) VALUES(?1,?2,?3)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, static_cast<int64_t>(role.bounty.cycle_end));
    stmt.BindInt64(3, static_cast<int64_t>(role.bounty.unlocked_tier));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert bounty state failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  for (size_t i = 0; i < role.bounty.tiers.size(); ++i) {
    const BountyTierState& tier = role.bounty.tiers[i];
    Statement stmt(db_,
                   "INSERT INTO role_bounty_tier(role_id,tier,remaining,"
                   "bought) VALUES(?1,?2,?3,?4)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, static_cast<int64_t>(i + 1));
    stmt.BindInt64(3, static_cast<int64_t>(tier.remaining));
    stmt.BindInt64(4, static_cast<int64_t>(tier.bought));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert bounty tier failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  for (const auto& [chapter_id, unit] : role.bounty.units) {
    Statement stmt(db_,
                   "INSERT INTO role_bounty_unit(role_id,chapter_id,opened,"
                   "passed,rewarded) VALUES(?1,?2,?3,?4,?5)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, static_cast<int64_t>(chapter_id));
    stmt.BindInt64(3, unit.opened ? 1 : 0);
    stmt.BindInt64(4, unit.passed ? 1 : 0);
    stmt.BindInt64(5, unit.rewarded ? 1 : 0);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert bounty unit failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::SaveDoubleBattle(const Role& role) {
  if (!role.double_battle_dirty) return true;
  for (const char* sql :
       {"DELETE FROM role_double_battle_state WHERE role_id=?1",
        "DELETE FROM role_double_battle_lineup WHERE role_id=?1",
        "DELETE FROM role_double_battle_record WHERE role_id=?1"}) {
    Statement del(db_, sql);
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] clear double battle failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  const DoubleBattleState& state = role.double_battle;
  {
    Statement stmt(
        db_,
        "INSERT INTO role_double_battle_state(role_id,signed_up,score,"
        "can_battle_time,max_time,next_buy_cost,season_time,rank_type,"
        "rank_level,rank_num,local_rank,last_rank,last_grade,"
        "last_grade_level,last_score,last_sign_time,day,record_seq) "
        "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,"
        "?17,?18)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, state.signed_up ? 1 : 0);
    stmt.BindInt64(3, static_cast<int64_t>(state.score));
    stmt.BindInt64(4, static_cast<int64_t>(state.can_battle_time));
    stmt.BindInt64(5, static_cast<int64_t>(state.max_time));
    stmt.BindInt64(6, static_cast<int64_t>(state.next_buy_cost));
    stmt.BindInt64(7, static_cast<int64_t>(state.season_time));
    stmt.BindInt64(8, static_cast<int64_t>(state.rank_type));
    stmt.BindInt64(9, static_cast<int64_t>(state.rank_level));
    stmt.BindInt64(10, static_cast<int64_t>(state.rank_num));
    stmt.BindInt64(11, static_cast<int64_t>(state.local_rank));
    stmt.BindInt64(12, static_cast<int64_t>(state.last_rank));
    stmt.BindInt64(13, static_cast<int64_t>(state.last_grade));
    stmt.BindInt64(14, static_cast<int64_t>(state.last_grade_level));
    stmt.BindInt64(15, static_cast<int64_t>(state.last_score));
    stmt.BindInt64(16, static_cast<int64_t>(state.last_sign_time));
    stmt.BindInt64(17, static_cast<int64_t>(state.day));
    stmt.BindInt64(18, static_cast<int64_t>(state.record_seq));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert double battle state failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  for (size_t i = 0; i < state.lineup.size(); ++i) {
    Statement stmt(db_,
                   "INSERT INTO role_double_battle_lineup(role_id,pos,ger_id) "
                   "VALUES(?1,?2,?3)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, static_cast<int64_t>(i));
    stmt.BindInt64(3, state.lineup[i]);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert double battle lineup failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  for (const DoubleBattleRecordState& rec : state.records) {
    Statement stmt(
        db_,
        "INSERT INTO role_double_battle_record(role_id,record_id,timestamp,"
        "win,flag0,flag1,players_blob,fight_blob) VALUES(?1,?2,?3,?4,?5,?6,"
        "?7,?8)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, static_cast<int64_t>(rec.record_id));
    stmt.BindInt64(3, static_cast<int64_t>(rec.timestamp));
    stmt.BindInt64(4, rec.win != 0 ? 1 : 0);
    stmt.BindInt64(5, static_cast<int64_t>(rec.flag0));
    stmt.BindInt64(6, static_cast<int64_t>(rec.flag1));
    const uint8_t empty_byte = 0;
    const void* players =
        rec.players_blob.empty()
            ? static_cast<const void*>(&empty_byte)
            : static_cast<const void*>(rec.players_blob.data());
    sqlite3_bind_blob(stmt.stmt, 7, players,
                      static_cast<int>(rec.players_blob.size()),
                      SQLITE_TRANSIENT);
    const void* fight =
        rec.fight_blob.empty()
            ? static_cast<const void*>(&empty_byte)
            : static_cast<const void*>(rec.fight_blob.data());
    sqlite3_bind_blob(stmt.stmt, 8, fight,
                      static_cast<int>(rec.fight_blob.size()), SQLITE_TRANSIENT);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert double battle record failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::SaveTeamTags(const Role& role) {
  if (!role.team_tags_dirty) return true;
  {
    for (const char* sql :
         {"DELETE FROM role_team_tag WHERE role_id=?1",
          "DELETE FROM role_team_tag_member WHERE role_id=?1",
          "DELETE FROM role_team_tag_entry WHERE role_id=?1",
          "DELETE FROM role_team_tag_state WHERE role_id=?1"}) {
      Statement del(db_, sql);
      del.BindInt64(1, role.id);
      if (sqlite3_step(del.stmt) != SQLITE_DONE) {
        std::fprintf(stderr, "[db] clear team tag failed: %s\n",
                     sqlite3_errmsg(db_));
        return false;
      }
    }
  }
  {
    Statement stmt(db_,
                   "INSERT INTO role_team_tag_state(role_id,now_tag,max_tag) "
                   "VALUES(?1,?2,?3)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, static_cast<int64_t>(role.team_tag_now));
    stmt.BindInt64(3, static_cast<int64_t>(role.team_tag_max));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert role_team_tag_state failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  for (size_t tag = 0; tag < kTeamTagSlotCount; ++tag) {
    const TeamTagSnapshot& snapshot = role.team_tag_snapshots[tag];
    const uint8_t icon = role.team_tag_icons[tag];
    if (icon == 0 && !snapshot.saved) continue;
    {
      Statement stmt(db_,
                     "INSERT INTO role_team_tag(role_id,tag,icon_id,saved,"
                     "formation_type) VALUES(?1,?2,?3,?4,?5)");
      stmt.BindInt64(1, role.id);
      stmt.BindInt64(2, static_cast<int64_t>(tag));
      stmt.BindInt64(3, static_cast<int64_t>(icon));
      stmt.BindInt64(4, snapshot.saved ? 1 : 0);
      stmt.BindInt64(5, static_cast<int64_t>(snapshot.formation_type));
      if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
        std::fprintf(stderr, "[db] insert role_team_tag failed: %s\n",
                     sqlite3_errmsg(db_));
        return false;
      }
    }
    if (!snapshot.saved) continue;
    for (int kind = 0; kind < 2; ++kind) {
      const std::vector<TeamTagMember>& members =
          kind == 0 ? snapshot.members : snapshot.lieutenants;
      for (const TeamTagMember& member : members) {
        {
          Statement stmt(db_,
                         "INSERT INTO role_team_tag_member(role_id,tag,kind,"
                         "pos,ger_uid) VALUES(?1,?2,?3,?4,?5)");
          stmt.BindInt64(1, role.id);
          stmt.BindInt64(2, static_cast<int64_t>(tag));
          stmt.BindInt64(3, kind);
          stmt.BindInt64(4, static_cast<int64_t>(member.pos));
          stmt.BindInt64(5, static_cast<int64_t>(member.ger_uid));
          if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
            std::fprintf(stderr,
                         "[db] insert role_team_tag_member failed: %s\n",
                         sqlite3_errmsg(db_));
            return false;
          }
        }
        for (int entry_kind = 0; entry_kind < 2; ++entry_kind) {
          const std::vector<TeamTagItem>& entries =
              entry_kind == 0 ? member.items : member.diamonds;
          for (size_t ord = 0; ord < entries.size(); ++ord) {
            const TeamTagItem& entry = entries[ord];
            Statement stmt(
                db_,
                "INSERT INTO role_team_tag_entry(role_id,tag,kind,member_pos,"
                "entry_kind,ord,entry_pos,entry_uid) "
                "VALUES(?1,?2,?3,?4,?5,?6,?7,?8)");
            stmt.BindInt64(1, role.id);
            stmt.BindInt64(2, static_cast<int64_t>(tag));
            stmt.BindInt64(3, kind);
            stmt.BindInt64(4, static_cast<int64_t>(member.pos));
            stmt.BindInt64(5, entry_kind);
            stmt.BindInt64(6, static_cast<int64_t>(ord));
            stmt.BindInt64(7, static_cast<int64_t>(entry.pos));
            stmt.BindInt64(8, static_cast<int64_t>(entry.uid));
            if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
              std::fprintf(stderr,
                           "[db] insert role_team_tag_entry failed: %s\n",
                           sqlite3_errmsg(db_));
              return false;
            }
          }
        }
      }
    }
  }
  return true;
}

bool Repository::SaveItems(const Role& role) {
  // A stack consumed down to zero is erased from role.items, so an upsert-only
  // save left its last nonzero row in the table and LoadItems resurrected it on
  // the next login (same failure SaveGers already guards against). Delete any
  // row the role no longer owns before writing the current stacks.
  std::vector<uint32_t> owned;
  owned.reserve(role.items.size());
  for (const ItemStack& stack : role.items) owned.push_back(stack.item_id);
  std::vector<uint32_t> dead;
  {
    Statement q(db_, "SELECT item_id FROM item WHERE role_id=?1");
    q.BindInt64(1, role.id);
    while (sqlite3_step(q.stmt) == SQLITE_ROW) {
      const uint32_t item_id = static_cast<uint32_t>(sqlite3_column_int64(q.stmt, 0));
      if (std::find(owned.begin(), owned.end(), item_id) == owned.end()) {
        dead.push_back(item_id);
      }
    }
  }
  for (const uint32_t item_id : dead) {
    Statement del(db_, "DELETE FROM item WHERE role_id=?1 AND item_id=?2");
    del.BindInt64(1, role.id);
    del.BindInt64(2, item_id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) return false;
  }
  for (const ItemStack& stack : role.items) {
    Statement stmt(db_,
                   "INSERT INTO item(role_id,item_id,count) VALUES(?1,?2,?3) "
                   "ON CONFLICT(role_id,item_id) DO UPDATE SET count=?3");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, stack.item_id);
    stmt.BindInt(3, static_cast<int>(stack.count));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) return false;
  }
  return true;
}

bool Repository::SaveBrood(const Role& role) {
  if (!role.brood_machines_dirty) return true;
  {
    Statement del(db_, "DELETE FROM role_brood WHERE role_id=?1");
    del.BindInt64(1, role.id);
    if (sqlite3_step(del.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] delete role_brood failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  for (const BroodMachine& machine : role.brood_machines) {
    if (!machine.occupied()) continue;
    Statement stmt(db_,
                   "INSERT INTO role_brood(role_id,kind,slot,parent1_type,"
                   "parent1_quality,parent2_type,parent2_quality,egg_item_id,"
                   "finish_at,duration) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt(2, machine.kind);
    stmt.BindInt(3, machine.slot);
    stmt.BindInt(4, machine.parent1_type);
    stmt.BindInt(5, machine.parent1_quality);
    stmt.BindInt(6, machine.parent2_type);
    stmt.BindInt(7, machine.parent2_quality);
    stmt.BindInt(8, machine.egg_item_id);
    stmt.BindInt64(9, machine.finish_at);
    stmt.BindInt(10, machine.duration);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] insert role_brood failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::SaveRole(Role& role) {
  return SaveRoleImpl(role, 0, 0);
}

bool Repository::SaveRoleReplacingGer(Role& role, int64_t old_ger_id,
                                      size_t new_ger_index) {
  if (old_ger_id == 0 || new_ger_index >= role.gers.size()) return false;
  return SaveRoleImpl(role, old_ger_id, new_ger_index);
}

bool Repository::SaveRoleImpl(Role& role, int64_t replaced_ger_id,
                              size_t replacement_index) {
  if (!Exec("BEGIN")) return false;
  Statement stmt(db_,
                 "UPDATE role SET level=?1,exp=?2,gold=?3,diamond=?4,energy=?5,"
                 "highest_stage=?6,energy_updated_at=?7,energy_buy_times=?8,"
                 "guide_state=?9,pvp_rank=?10,pvp_best_rank=?11,pvp_day=?12,pvp_used=?13,"
                 "badge=?14,pvp_point=?15,nanm_buff_percent=?16,role_rank=?17,"
                 "coin_buy_times=?18,ticket=?19,union_coin=?20,resolve_coin=?21,"
                 "honor=?22,fly_stone=?23,practiceland_point=?24,worship_task_id=?25,"
                 "worship_seq=?26,worship_task_fought=?27,worship_fight_reward=?28,"
                 "daily_reward_claimed_day=?29,daily_reward_generic_id=?30,"
                 "daily_reward_title_mask=?31 WHERE id=?32");
  stmt.BindInt(1, role.level);
  stmt.BindInt64(2, role.exp);
  stmt.BindInt64(3, role.gold);
  stmt.BindInt64(4, role.diamond);
  stmt.BindInt(5, role.energy);
  stmt.BindInt64(6, role.highest_stage);
  stmt.BindInt64(7, role.energy_updated_at);
  stmt.BindInt(8, role.energy_buy_times);
  stmt.BindInt(9, role.guide_state);
  stmt.BindInt(10, role.pvp_rank);
  stmt.BindInt(11, role.pvp_best_rank);
  stmt.BindInt64(12, role.arena_daily.day);
  stmt.BindInt(13, role.arena_daily.used);
  stmt.BindInt64(14, static_cast<int64_t>(role.badge));
  stmt.BindInt64(15, role.pvp_point);
  stmt.BindInt(16, role.nanm_buff_percent);
  stmt.BindInt64(17, role.role_rank);
  stmt.BindInt(18, role.coin_buy_times);
  stmt.BindInt64(19, role.ticket);
  stmt.BindInt64(20, role.union_coin);
  stmt.BindInt64(21, role.resolve_coin);
  stmt.BindInt64(22, role.honor);
  stmt.BindInt64(23, role.fly_stone);
  stmt.BindInt64(24, role.practiceland_point);
  stmt.BindInt64(25, role.worship_task_id);
  stmt.BindInt64(26, role.worship_seq);
  stmt.BindInt(27, role.worship_task_fought);
  stmt.BindInt64(28, role.worship_fight_reward);
  stmt.BindInt64(29, role.daily_reward_claimed_day);
  stmt.BindInt(30, role.daily_reward_generic_id);
  stmt.BindInt(31, role.daily_reward_title_mask);
  stmt.BindInt64(32, role.id);
  const bool row_ok = sqlite3_step(stmt.stmt) == SQLITE_DONE;
  const bool gers_ok = SaveGers(role);
  if (gers_ok && replaced_ger_id != 0 &&
      replacement_index < role.gers.size()) {
    const int64_t new_ger_id = role.gers[replacement_index].id;
    if (new_ger_id <= 0) {
      Exec("ROLLBACK");
      return false;
    }
    bool formation_changed = false;
    for (int64_t& slot : role.formation) {
      if (slot == replaced_ger_id) {
        slot = new_ger_id;
        formation_changed = true;
      }
    }
    if (formation_changed) role.formation_dirty = true;
    bool mirage_changed = false;
    for (int64_t& slot : role.mirage_team) {
      if (slot == replaced_ger_id) {
        slot = new_ger_id;
        mirage_changed = true;
      }
    }
    if (mirage_changed) role.mirage_team_dirty = true;
    bool equips_changed = false;
    for (auto it = role.equips.begin(); it != role.equips.end();) {
      if (it->second.ger_id == static_cast<uint64_t>(replaced_ger_id)) {
        it = role.equips.erase(it);
        equips_changed = true;
      } else {
        ++it;
      }
    }
    if (equips_changed) role.equips_dirty = true;
    bool medals_changed = false;
    for (Medal& medal : role.medals) {
      if (medal.ger_id == replaced_ger_id) {
        medal.ger_id = new_ger_id;
        medals_changed = true;
      }
    }
    if (medals_changed) role.medals_dirty = true;
    bool crystals_changed = false;
    std::vector<std::pair<std::pair<int64_t, uint8_t>, GerCrystalState>>
        moved_crystals;
    for (auto it = role.ger_crystals.begin();
         it != role.ger_crystals.end();) {
      if (it->first.first != replaced_ger_id) {
        ++it;
        continue;
      }
      moved_crystals.emplace_back(
          std::make_pair(new_ger_id, it->first.second), it->second);
      it = role.ger_crystals.erase(it);
      crystals_changed = true;
    }
    for (auto& entry : moved_crystals) {
      role.ger_crystals[entry.first] = entry.second;
    }
    if (crystals_changed) role.ger_crystals_dirty = true;
  }
  const bool ger_crystals_ok = SaveGerCrystals(role);
  const bool formation_ok = SaveFormation(role);
  const bool mirage_ok = SaveMirageTeam(role);
  const bool items_ok = SaveItems(role);
  const bool medals_ok = SaveMedals(role);
  const bool medal_states_ok = SaveMedalStates(role);
  const bool medal_tasks_ok = SaveMedalTasks(role);
  const bool medal_progress_ok = SaveMedalProgress(role);
  const bool talents_ok = SaveTalents(role);
  const bool trainer_ok = SaveTrainer(role);
  const bool trainer_prof_ok = SaveTrainerProf(role);
  const bool brood_ok = SaveBrood(role);
  const bool balance_trainer_ok = SaveBalanceTrainer(role);
  const bool pet_raise_ok = SavePetRaise(role);
  const bool team_tags_ok = SaveTeamTags(role);
  const bool ger_skins_ok = SaveGerSkins(role);
  const bool special_training_ok = SaveSpecialTraining(role);
  const bool double_battle_ok = SaveDoubleBattle(role);
  const bool bounty_ok = SaveBounty(role);
  const bool equips_ok = SaveEquips(role);
  const bool item_levels_ok = SaveItemLevels(role);
  const bool item_enchants_ok = SaveItemEnchants(role);
  const bool item_up_stars_ok = SaveItemUpStars(role);
  const bool item_ranks_ok = SaveItemRanks(role);
  const bool item_legends_ok = SaveItemLegends(role);
  const bool item_exps_ok = SaveItemExps(role);
  const bool item_rank_over_tims_ok = SaveItemRankOverTims(role);
  const bool item_z_attrs_ok = SaveItemZAttrs(role);
  const bool item_z_refines_ok = SaveItemZRefines(role);
  const bool item_formation_attrs_ok = SaveItemFormationAttrs(role);
  const bool item_formation_refines_ok = SaveItemFormationRefines(role);
  const bool item_alpha_diamonds_ok = SaveItemAlphaDiamonds(role);
  const bool item_alpha_ranks_ok = SaveItemAlphaRanks(role);
  const bool item_alpha_souls_ok = SaveItemAlphaSouls(role);
  const bool item_soul_attrs_ok = SaveItemSoulAttrs(role);
  const bool clears_ok = SaveDungeonClears(role);
  const bool rewards_ok = SaveChapterRewards(role);
  const bool attempts_ok = SaveDungeonAttempts(role);
  const bool shop_ok = SaveShopPurchases(role);
  const bool shop_state_ok = SaveShopState(role);
  const bool mails_ok = SaveMails(role);
  const bool dojang_ok = SaveDojangClears(role);
  const bool pokedex_ok = SavePokedexBoxes(role);
  const bool handbook_ok = SaveHandbookClaims(role);
  const bool maintask_ok = SaveMaintaskClaims(role);
  const bool handbook_read_ok = SaveHandbookReads(role);
  const bool flags_ok = SaveRoleFlags(role);
  const bool homeland_ok = SaveHomeland(role);
  const bool homeland_machines_ok = SaveHomelandMachines(role);
  const bool homeboss_ok = SaveHomeBoss(role);
  const bool home_tasks_ok = SaveHomeTasks(role);
  const bool home_cirrus_ok = SaveHomeCirrus(role);
  const bool dragon_ok = SaveDragon(role);
  const bool karos_ok = SaveKaros(role);
  const bool dojang_daily_ok = SaveDojangDaily(role);
  const bool daily_sign_ok = SaveDailySigns(role);
  const bool dsign_progress_ok = SaveDailySignProgress(role);
  const bool legacy_sign_ok = SaveLegacySign(role);
  const bool task_ok = SaveTaskClaims(role);
  const bool daily_counters_ok = SaveDailyCounters(role);
  if (!row_ok || !gers_ok || !ger_crystals_ok || !formation_ok || !mirage_ok || !items_ok || !medals_ok ||
      !medal_states_ok || !medal_tasks_ok || !medal_progress_ok ||
      !talents_ok || !trainer_ok ||
      !trainer_prof_ok || !brood_ok || !balance_trainer_ok || !pet_raise_ok ||
      !team_tags_ok || !ger_skins_ok || !special_training_ok ||
      !double_battle_ok || !bounty_ok || !equips_ok || !item_levels_ok ||
      !item_enchants_ok ||
      !item_up_stars_ok || !item_ranks_ok || !item_legends_ok ||
      !item_exps_ok || !item_rank_over_tims_ok || !item_z_attrs_ok ||
      !item_z_refines_ok || !item_formation_attrs_ok ||
      !item_formation_refines_ok || !item_alpha_diamonds_ok ||
      !item_alpha_ranks_ok || !item_alpha_souls_ok || !item_soul_attrs_ok ||
      !clears_ok ||
      !rewards_ok || !attempts_ok ||
      !shop_ok || !shop_state_ok || !mails_ok || !dojang_ok || !dojang_daily_ok || !daily_sign_ok ||
      !dsign_progress_ok || !legacy_sign_ok || !task_ok || !daily_counters_ok || !pokedex_ok ||
      !handbook_ok || !maintask_ok || !handbook_read_ok || !flags_ok || !homeland_ok ||
      !homeland_machines_ok || !homeboss_ok || !home_tasks_ok || !home_cirrus_ok ||
      !dragon_ok || !karos_ok) {
    Exec("ROLLBACK");
    return false;
  }
  if (!Exec("COMMIT")) return false;
  role.dungeon_clears_dirty = false;
  role.ger_crystals_dirty = false;
  role.formation_dirty = false;
  role.mirage_team_dirty = false;
  role.equips_dirty = false;
  role.item_levels_dirty = false;
  role.item_enchants_dirty = false;
  role.item_up_stars_dirty = false;
  role.item_ranks_dirty = false;
  role.item_legends_dirty = false;
  role.item_exps_dirty = false;
  role.item_rank_over_tims_dirty = false;
  role.item_z_attrs_dirty = false;
  role.item_z_refines_dirty = false;
  role.item_formation_attrs_dirty = false;
  role.item_formation_refines_dirty = false;
  role.item_alpha_diamonds_dirty = false;
  role.item_alpha_ranks_dirty = false;
  role.item_alpha_souls_dirty = false;
  role.item_soul_attrs_dirty = false;
  role.chapter_rewards_dirty = false;
  role.dungeon_attempts_dirty = false;
  role.shop_purchases_dirty = false;
  role.shop_refresh_dirty = false;
  role.family_limit_uses_dirty = false;
  role.dojang_clears_dirty = false;
  role.pokedex_boxes_dirty = false;
  role.dojang_daily_dirty = false;
  role.arena_daily_dirty = false;
  role.daily_sign_dirty = false;
  role.daily_sign_progress_dirty = false;
  role.daily_sign_months_dirty = false;
  role.dsign_lottery_dirty = false;
  role.legacy_sign_dirty = false;
  role.daily_reward_dirty = false;
  role.task_claims_dirty = false;
  role.daily_counters_dirty = false;
  role.common_flags_dirty = false;
  role.maintask_flags_dirty = false;
  role.maintask_claims_dirty = false;
  role.homeland_dirty = false;
  role.homeland_machines_dirty = false;
  role.homeboss_dirty = false;
  role.home_tasks_dirty = false;
  role.home_cirrus_dirty = false;
  role.dragon_dirty = false;
  role.karos_dirty = false;
  role.talents_dirty = false;
  role.trainer_dirty = false;
  role.trainer_prof_dirty = false;
  role.brood_machines_dirty = false;
  role.balance_trainer_parts_dirty = false;
  role.pet_raise_dirty = false;
  role.team_tags_dirty = false;
  role.ger_skins_dirty = false;
  role.special_training_dirty = false;
  role.special_training_buffs_dirty = false;
  role.double_battle_dirty = false;
  role.bounty_dirty = false;
  return true;
}

bool Repository::SaveMails(Role& role) {
  if (!role.mails_dirty) return true;
  for (int64_t mail_id : role.mails_removed) {
    Statement stmt(db_, "DELETE FROM mail WHERE id=?1");
    stmt.BindInt64(1, mail_id);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] delete mail failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  role.mails_removed.clear();
  for (Mail& mail : role.mails) {
    const std::string items = EncodeStacks(mail.items);
    const std::string gers = EncodeStacks(mail.gers);
    if (mail.id == 0) {
      Statement stmt(db_,
                     "INSERT INTO mail(role_id,box,tid,title,content,send_time,"
                     "expire_time,is_read,items,gers) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10)");
      stmt.BindInt64(1, role.id);
      stmt.BindInt(2, mail.box);
      stmt.BindInt(3, mail.tid);
      stmt.BindText(4, mail.title);
      stmt.BindText(5, mail.content);
      stmt.BindInt64(6, mail.send_time);
      stmt.BindInt64(7, mail.expire_time);
      stmt.BindInt(8, mail.is_read);
      stmt.BindText(9, items);
      stmt.BindText(10, gers);
      if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
        std::fprintf(stderr, "[db] insert mail failed: %s\n", sqlite3_errmsg(db_));
        return false;
      }
      // The id has to be stable from here on: the client keeps it and claims the
      // mail with it, so a renumber on the next save would lose the claim.
      mail.id = sqlite3_last_insert_rowid(db_);
      continue;
    }
    Statement stmt(db_,
                   "UPDATE mail SET box=?1,tid=?2,title=?3,content=?4,send_time=?5,"
                   "expire_time=?6,is_read=?7,items=?8,gers=?9 WHERE id=?10");
    stmt.BindInt(1, mail.box);
    stmt.BindInt(2, mail.tid);
    stmt.BindText(3, mail.title);
    stmt.BindText(4, mail.content);
    stmt.BindInt64(5, mail.send_time);
    stmt.BindInt64(6, mail.expire_time);
    stmt.BindInt(7, mail.is_read);
    stmt.BindText(8, items);
    stmt.BindText(9, gers);
    stmt.BindInt64(10, mail.id);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] update mail failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  role.mails_dirty = false;
  return true;
}

bool Repository::LoadMails(Role* role) {
  Statement stmt(db_,
                 "SELECT id,box,tid,title,content,send_time,expire_time,is_read,items,gers "
                 "FROM mail WHERE role_id=?1 ORDER BY id");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    Mail mail;
    mail.id = sqlite3_column_int64(stmt.stmt, 0);
    mail.box = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 1));
    mail.tid = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 2));
    const auto* title = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 3));
    const auto* content = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 4));
    mail.title = title == nullptr ? "" : title;
    mail.content = content == nullptr ? "" : content;
    mail.send_time = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 5));
    mail.expire_time = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 6));
    mail.is_read = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 7));
    mail.items = DecodeStacks(
        reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 8)));
    mail.gers = DecodeStacks(
        reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 9)));
    role->mails.push_back(std::move(mail));
  }
  return true;
}

bool Repository::LoadDojangClears(Role* role) {
  Statement stmt(db_, "SELECT chapter_id FROM dojang_clear WHERE role_id=?1 ORDER BY chapter_id");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->dojang_clears.insert(static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0)));
  }
  return true;
}

bool Repository::SaveDojangClears(const Role& role) {
  if (!role.dojang_clears_dirty) return true;
  for (uint32_t chapter_id : role.dojang_clears) {
    Statement stmt(db_,
                   "INSERT INTO dojang_clear(role_id,chapter_id) VALUES(?1,?2) "
                   "ON CONFLICT(role_id,chapter_id) DO NOTHING");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, chapter_id);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save dojang clear failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadPokedexBoxes(Role* role) {
  Statement stmt(db_, "SELECT box_id FROM pokedex_claim WHERE role_id=?1 ORDER BY box_id");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->pokedex_boxes_claimed.insert(static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0)));
  }
  return true;
}

bool Repository::SavePokedexBoxes(const Role& role) {
  if (!role.pokedex_boxes_dirty) return true;
  for (uint32_t box_id : role.pokedex_boxes_claimed) {
    Statement stmt(db_,
                   "INSERT INTO pokedex_claim(role_id,box_id) VALUES(?1,?2) "
                   "ON CONFLICT(role_id,box_id) DO NOTHING");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, box_id);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save pokedex box failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadHandbookClaims(Role* role) {
  Statement stmt(db_, "SELECT task_id FROM handbook_claim WHERE role_id=?1 ORDER BY task_id");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->handbook_claims.insert(static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0)));
  }
  return true;
}

bool Repository::SaveHandbookClaims(const Role& role) {
  if (!role.handbook_claims_dirty) return true;
  for (uint32_t task_id : role.handbook_claims) {
    Statement stmt(db_,
                   "INSERT INTO handbook_claim(role_id,task_id) VALUES(?1,?2) "
                   "ON CONFLICT(role_id,task_id) DO NOTHING");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, task_id);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save handbook claim failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadMaintaskClaims(Role* role) {
  Statement stmt(db_, "SELECT task_id FROM maintask_claim WHERE role_id=?1 ORDER BY task_id");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->maintask_claims.insert(static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0)));
  }
  return true;
}

bool Repository::SaveMaintaskClaims(const Role& role) {
  if (!role.maintask_claims_dirty) return true;
  for (uint32_t task_id : role.maintask_claims) {
    Statement stmt(db_,
                   "INSERT INTO maintask_claim(role_id,task_id) VALUES(?1,?2) "
                   "ON CONFLICT(role_id,task_id) DO NOTHING");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, task_id);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save maintask claim failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadHandbookReads(Role* role) {
  Statement stmt(db_, "SELECT ger_id,rank FROM handbook_read WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const uint32_t ger_id = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0));
    const uint32_t rank = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1));
    role->handbook_read.insert((ger_id << 16) | (rank & 0xFFFFu));
  }
  return true;
}

bool Repository::SaveHandbookReads(const Role& role) {
  if (!role.handbook_read_dirty) return true;
  for (uint32_t key : role.handbook_read) {
    Statement stmt(db_,
                   "INSERT INTO handbook_read(role_id,ger_id,rank) VALUES(?1,?2,?3) "
                   "ON CONFLICT(role_id,ger_id,rank) DO NOTHING");
    stmt.BindInt64(1, role.id);
    stmt.BindInt(2, static_cast<int>(key >> 16));
    stmt.BindInt(3, static_cast<int>(key & 0xFFFFu));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save handbook read failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadRoleFlags(Role* role) {
  Statement stmt(db_, "SELECT kind,flag_key,flag_value FROM role_flag WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int kind = sqlite3_column_int(stmt.stmt, 0);
    const uint64_t key = static_cast<uint64_t>(
        static_cast<int64_t>(sqlite3_column_int64(stmt.stmt, 1)));
    const uint8_t value = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 2));
    if (kind == 1) {
      role->common_flags[key] = value;
    } else if (kind == 2) {
      role->maintask_flags[key] = value;
    }
  }
  return true;
}

bool Repository::SaveRoleFlags(const Role& role) {
  const auto save = [&](int kind, const std::unordered_map<uint64_t, uint8_t>& flags,
                        bool dirty) {
    if (!dirty) return true;
    for (const auto& [key, value] : flags) {
      Statement stmt(db_,
                     "INSERT INTO role_flag(role_id,kind,flag_key,flag_value) "
                     "VALUES(?1,?2,?3,?4) "
                     "ON CONFLICT(role_id,kind,flag_key) DO UPDATE SET flag_value=?4");
      stmt.BindInt64(1, role.id);
      stmt.BindInt(2, kind);
      stmt.BindInt64(3, static_cast<int64_t>(key));
      stmt.BindInt(4, static_cast<int>(value));
      if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
        std::fprintf(stderr, "[db] save role flag failed: %s\n", sqlite3_errmsg(db_));
        return false;
      }
    }
    return true;
  };
  return save(1, role.common_flags, role.common_flags_dirty) &&
         save(2, role.maintask_flags, role.maintask_flags_dirty);
}

bool Repository::LoadHomeland(Role* role) {
  Statement stmt(db_,
                 "SELECT stage,win_rate,unlocked,monster_uid,mating_times,"
                 "mating_cool_until,mating_add,homeland_point FROM homeland WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->homeland_stage = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 0));
    role->homeland_win_rate = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1));
    const int unlocked = sqlite3_column_int(stmt.stmt, 2);
    role->homeland_unlocked =
        static_cast<uint8_t>(unlocked < 1 ? 1 : (unlocked > 6 ? 6 : unlocked));
    role->homeland_monster_uid = sqlite3_column_int64(stmt.stmt, 3);
    role->homeland_mating_times = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 4));
    role->homeland_mating_cool_until =
        static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 5));
    role->homeland_mating_add = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 6));
    role->homeland_point = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 7));
  }
  Statement builds(db_, "SELECT build_type,level FROM homeland_build WHERE role_id=?1");
  builds.BindInt64(1, role->id);
  while (sqlite3_step(builds.stmt) == SQLITE_ROW) {
    const int64_t type = sqlite3_column_int64(builds.stmt, 0);
    if (type < 1 || type > 8) continue;  // a stale row must not index past the array
    role->homeland_builds[type] = static_cast<uint8_t>(sqlite3_column_int(builds.stmt, 1));
  }
  return true;
}

bool Repository::SaveHomeland(const Role& role) {
  if (!role.homeland_dirty) return true;
  {
    Statement stmt(db_,
                   "INSERT INTO homeland(role_id,stage,win_rate,unlocked,monster_uid,"
                   "mating_times,mating_cool_until,mating_add,homeland_point) "
                   "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9) "
                   "ON CONFLICT(role_id) DO UPDATE SET stage=?2,win_rate=?3,unlocked=?4,"
                   "monster_uid=?5,mating_times=?6,mating_cool_until=?7,mating_add=?8,"
                   "homeland_point=?9");
    stmt.BindInt64(1, role.id);
    stmt.BindInt(2, role.homeland_stage);
    stmt.BindInt64(3, role.homeland_win_rate);
    stmt.BindInt(4, role.homeland_unlocked);
    stmt.BindInt64(5, role.homeland_monster_uid);
    stmt.BindInt(6, role.homeland_mating_times);
    stmt.BindInt64(7, role.homeland_mating_cool_until);
    stmt.BindInt(8, role.homeland_mating_add);
    stmt.BindInt64(9, role.homeland_point);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save homeland failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  for (int type = 1; type <= 8; ++type) {
    const uint8_t level = role.homeland_builds[type];
    if (level == 0) continue;
    Statement stmt(db_,
                   "INSERT INTO homeland_build(role_id,build_type,level) VALUES(?1,?2,?3) "
                   "ON CONFLICT(role_id,build_type) DO UPDATE SET level=?3");
    stmt.BindInt64(1, role.id);
    stmt.BindInt(2, type);
    stmt.BindInt(3, level);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save homeland build failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadHomelandMachines(Role* role) {
  Statement stmt(db_,
                 "SELECT number,seed_item,start_sec,end_sec,harvest,add_energy,"
                 "add_energy_stop,product_times FROM homeland_machine WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t number = sqlite3_column_int64(stmt.stmt, 0);
    if (number < 1 || number > 6) continue;  // xml/homeland has six machines
    Role::HomelandMachine machine;
    machine.seed_item = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 1));
    machine.start_sec = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 2));
    machine.end_sec = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 3));
    machine.harvest = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 4));
    machine.add_energy = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 5));
    machine.add_energy_stop = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 6));
    machine.product_times = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 7));
    role->homeland_machines[static_cast<uint8_t>(number)] = machine;
  }
  return true;
}

bool Repository::SaveHomelandMachines(const Role& role) {
  if (!role.homeland_machines_dirty) return true;
  // The planted set is pruned to a handful of rows and a machine can be emptied,
  // so rewrite the role's rows instead of reasoning about deletions.
  {
    Statement stmt(db_, "DELETE FROM homeland_machine WHERE role_id=?1");
    stmt.BindInt64(1, role.id);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] clear homeland machines failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  for (const auto& [number, machine] : role.homeland_machines) {
    if (!machine.planted()) continue;
    Statement stmt(db_,
                   "INSERT INTO homeland_machine(role_id,number,seed_item,start_sec,"
                   "end_sec,harvest,add_energy,add_energy_stop,product_times) "
                   "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt(2, number);
    stmt.BindInt(3, machine.seed_item);
    stmt.BindInt64(4, machine.start_sec);
    stmt.BindInt64(5, machine.end_sec);
    stmt.BindInt64(6, machine.harvest);
    stmt.BindInt64(7, machine.add_energy);
    stmt.BindInt64(8, machine.add_energy_stop);
    stmt.BindInt(9, machine.product_times);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save homeland machine failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadHomeBoss(Role* role) {
  Statement stmt(db_,
                 "SELECT day,stage,hp,reward_state,is_read,fight_used,buy_times "
                 "FROM role_homeboss WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->homeboss.day = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0));
    role->homeboss.stage =
        static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 1) % 15);
    role->homeboss.hp = static_cast<uint64_t>(sqlite3_column_int64(stmt.stmt, 2));
    role->homeboss.reward_state =
        static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 3));
    role->homeboss.is_read = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 4));
    role->homeboss.fight_used =
        static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 5));
    role->homeboss.buy_times = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 6));
  }
  return true;
}

bool Repository::SaveHomeBoss(const Role& role) {
  if (!role.homeboss_dirty) return true;
  Statement stmt(db_,
                 "INSERT INTO role_homeboss(role_id,day,stage,hp,reward_state,"
                 "is_read,fight_used,buy_times) VALUES(?1,?2,?3,?4,?5,?6,?7,?8) "
                 "ON CONFLICT(role_id) DO UPDATE SET day=?2,stage=?3,hp=?4,"
                 "reward_state=?5,is_read=?6,fight_used=?7,buy_times=?8");
  stmt.BindInt64(1, role.id);
  stmt.BindInt64(2, role.homeboss.day);
  stmt.BindInt(3, role.homeboss.stage);
  stmt.BindInt64(4, static_cast<int64_t>(role.homeboss.hp));
  stmt.BindInt(5, role.homeboss.reward_state);
  stmt.BindInt(6, role.homeboss.is_read);
  stmt.BindInt(7, role.homeboss.fight_used);
  stmt.BindInt(8, role.homeboss.buy_times);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] save homeboss failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  return true;
}

bool Repository::LoadHomeTasks(Role* role) {
  Statement stmt(db_,
                 "SELECT template_id,kind,quality,task_level,target_num,point,name_id,"
                 "state,assignee_id,owner_role_id,role_level,timeout,finish_time,"
                 "ger1,ger2,ger3 FROM home_task WHERE role_id=?1 ORDER BY template_id");
  stmt.BindInt64(1, role->id);
  role->home_tasks.clear();
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    Role::HomeTask task;
    task.template_id = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0));
    task.kind = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 1));
    task.quality = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 2));
    task.task_level = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 3));
    task.target_num = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 4));
    task.point = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 5));
    task.name_id = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 6));
    task.state = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 7));
    task.assignee_id = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 8));
    task.owner_role_id = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 9));
    task.role_level = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 10));
    task.timeout = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 11));
    task.finish_time = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 12));
    task.ger_uids[0] = static_cast<uint64_t>(sqlite3_column_int64(stmt.stmt, 13));
    task.ger_uids[1] = static_cast<uint64_t>(sqlite3_column_int64(stmt.stmt, 14));
    task.ger_uids[2] = static_cast<uint64_t>(sqlite3_column_int64(stmt.stmt, 15));
    if (task.template_id == 0) continue;
    if (task.target_num == 0) task.target_num = 3;
    role->home_tasks.push_back(task);
  }
  return true;
}

bool Repository::SaveHomeTasks(const Role& role) {
  if (!role.home_tasks_dirty) return true;
  {
    Statement stmt(db_, "DELETE FROM home_task WHERE role_id=?1");
    stmt.BindInt64(1, role.id);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] clear home tasks failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  for (const Role::HomeTask& task : role.home_tasks) {
    Statement stmt(
        db_,
        "INSERT INTO home_task(role_id,template_id,kind,quality,task_level,target_num,"
        "point,name_id,state,assignee_id,owner_role_id,role_level,timeout,finish_time,"
        "ger1,ger2,ger3) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,?17)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, task.template_id);
    stmt.BindInt(3, task.kind);
    stmt.BindInt(4, task.quality);
    stmt.BindInt64(5, task.task_level);
    stmt.BindInt(6, task.target_num);
    stmt.BindInt64(7, task.point);
    stmt.BindInt64(8, task.name_id);
    stmt.BindInt(9, task.state);
    stmt.BindInt64(10, task.assignee_id);
    stmt.BindInt64(11, task.owner_role_id);
    stmt.BindInt64(12, task.role_level);
    stmt.BindInt64(13, task.timeout);
    stmt.BindInt64(14, task.finish_time);
    stmt.BindInt64(15, static_cast<int64_t>(task.ger_uids[0]));
    stmt.BindInt64(16, static_cast<int64_t>(task.ger_uids[1]));
    stmt.BindInt64(17, static_cast<int64_t>(task.ger_uids[2]));
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save home task failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadHomeCirrus(Role* role) {
  role->home_cirrus = {};
  Statement stmt(db_,
                 "SELECT cirrus_index,is_win,timestamp,ger_id,cost_type "
                 "FROM home_cirrus WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t index = sqlite3_column_int64(stmt.stmt, 0);
    if (index < 1 || index > 8) continue;
    Role::HomeCirrusState& state = role->home_cirrus[static_cast<size_t>(index - 1)];
    state.is_win = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 1));
    state.timestamp = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 2));
    state.ger_id = static_cast<uint64_t>(sqlite3_column_int64(stmt.stmt, 3));
    state.cost_type = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 4));
  }
  return true;
}

bool Repository::SaveHomeCirrus(const Role& role) {
  if (!role.home_cirrus_dirty) return true;
  {
    Statement stmt(db_, "DELETE FROM home_cirrus WHERE role_id=?1");
    stmt.BindInt64(1, role.id);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] clear home cirrus failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  for (uint32_t pos = 1; pos <= 8; ++pos) {
    const Role::HomeCirrusState& state = role.home_cirrus[pos - 1];
    Statement stmt(db_,
                   "INSERT INTO home_cirrus(role_id,cirrus_index,is_win,timestamp,"
                   "ger_id,cost_type) VALUES(?1,?2,?3,?4,?5,?6)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt(2, pos);
    stmt.BindInt(3, state.is_win);
    stmt.BindInt64(4, state.timestamp);
    stmt.BindInt64(5, static_cast<int64_t>(state.ger_id));
    stmt.BindInt(6, state.cost_type);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save home cirrus failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadDragon(Role* role) {
  Statement stmt(db_,
                 "SELECT day,plane_level,battles_used,bought,box_opened,sign,attack,damage,"
                 "punish_until FROM dragon WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  if (sqlite3_step(stmt.stmt) != SQLITE_ROW) return true;  // no row: every counter is 0
  role->dragon.day = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0));
  role->dragon.plane_level = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 1));
  role->dragon.battles_used = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 2));
  role->dragon.bought = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 3));
  role->dragon.box_opened = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 4));
  role->dragon.sign = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 5));
  role->dragon.attack = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 6));
  role->dragon.damage = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 7));
  role->dragon.punish_until = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 8));
  return true;
}

bool Repository::SaveDragon(const Role& role) {
  if (!role.dragon_dirty) return true;
  Statement stmt(db_,
                 "INSERT INTO dragon(role_id,day,plane_level,battles_used,bought,box_opened,"
                 "sign,attack,damage,punish_until) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10) "
                 "ON CONFLICT(role_id) DO UPDATE SET day=?2,plane_level=?3,battles_used=?4,"
                 "bought=?5,box_opened=?6,sign=?7,attack=?8,damage=?9,punish_until=?10");
  stmt.BindInt64(1, role.id);
  stmt.BindInt64(2, role.dragon.day);
  stmt.BindInt(3, role.dragon.plane_level);
  stmt.BindInt(4, role.dragon.battles_used);
  stmt.BindInt(5, role.dragon.bought);
  stmt.BindInt(6, role.dragon.box_opened);
  stmt.BindInt(7, role.dragon.sign);
  stmt.BindInt(8, role.dragon.attack);
  stmt.BindInt64(9, role.dragon.damage);
  stmt.BindInt64(10, role.dragon.punish_until);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] save dragon failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  return true;
}

std::vector<Repository::DragonIslandPool> Repository::LoadDragonIslands() {
  std::vector<DragonIslandPool> pools;
  Statement stmt(db_, "SELECT targ_id,max_hp,now_hp FROM dragon_island ORDER BY targ_id");
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    DragonIslandPool pool;
    pool.targ_id = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0));
    pool.max_hp = static_cast<uint64_t>(sqlite3_column_int64(stmt.stmt, 1));
    pool.now_hp = static_cast<uint64_t>(sqlite3_column_int64(stmt.stmt, 2));
    pools.push_back(pool);
  }
  return pools;
}

bool Repository::SaveDragonIsland(const DragonIslandPool& pool) {
  Statement stmt(db_,
                 "INSERT INTO dragon_island(targ_id,max_hp,now_hp) VALUES(?1,?2,?3) "
                 "ON CONFLICT(targ_id) DO UPDATE SET max_hp=?2,now_hp=?3");
  stmt.BindInt64(1, pool.targ_id);
  stmt.BindInt64(2, static_cast<int64_t>(pool.max_hp));
  stmt.BindInt64(3, static_cast<int64_t>(pool.now_hp));
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] save dragon island failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  return true;
}

bool Repository::LoadKaros(Role* role) {
  Statement stmt(db_,
                 "SELECT day,battles_used,bought,sign,attack,damage,mine,mine_until,"
                 "plane_level,special_display_type FROM karos WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->karos.day = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0));
    role->karos.battles_used = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 1));
    role->karos.bought = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 2));
    role->karos.sign = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 3));
    role->karos.attack = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 4));
    role->karos.damage = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 5));
    role->karos.mine = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 6));
    role->karos.mine_until = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 7));
    const int plane_level = sqlite3_column_int(stmt.stmt, 8);
    role->karos.plane_level =
        static_cast<uint16_t>(plane_level <= 0 ? 1 : plane_level);
    role->karos.special_display_type = static_cast<uint8_t>(
        sqlite3_column_int(stmt.stmt, 9));
  }
  Statement planes(db_,
                   "SELECT plane_id,valid_time FROM karos_plane WHERE role_id=?1");
  planes.BindInt64(1, role->id);
  while (sqlite3_step(planes.stmt) == SQLITE_ROW) {
    const int plane_id = sqlite3_column_int(planes.stmt, 0);
    if (plane_id <= 0 || plane_id > 0xFFFF) continue;
    role->karos.plane_valid[static_cast<uint16_t>(plane_id)] =
        sqlite3_column_int64(planes.stmt, 1);
  }
  Statement equips(db_,
                   "SELECT plane_id,slot,item_id FROM plane_equip WHERE role_id=?1");
  equips.BindInt64(1, role->id);
  while (sqlite3_step(equips.stmt) == SQLITE_ROW) {
    const int plane_id = sqlite3_column_int(equips.stmt, 0);
    const int slot = sqlite3_column_int(equips.stmt, 1);
    const int item_id = sqlite3_column_int(equips.stmt, 2);
    if (plane_id <= 0 || plane_id > 0xFFFF || slot < 1 || slot > 4 || item_id <= 0) {
      continue;
    }
    role->karos.plane_equip[{static_cast<uint16_t>(plane_id),
                             static_cast<uint8_t>(slot)}] =
        static_cast<uint32_t>(item_id);
  }
  Statement skill_cd(db_,
                     "SELECT skill_id,use_time FROM plane_skill_cd WHERE role_id=?1");
  skill_cd.BindInt64(1, role->id);
  while (sqlite3_step(skill_cd.stmt) == SQLITE_ROW) {
    const int skill_id = sqlite3_column_int(skill_cd.stmt, 0);
    const int64_t use_time = sqlite3_column_int64(skill_cd.stmt, 1);
    if (skill_id <= 0 || skill_id > 0xFFFF || use_time < 0) continue;
    role->karos.plane_skill_cd[static_cast<uint16_t>(skill_id)] =
        static_cast<uint32_t>(use_time);
  }
  return true;
}

bool Repository::SaveKaros(const Role& role) {
  if (!role.karos_dirty) return true;
  Statement stmt(db_,
                 "INSERT INTO karos(role_id,day,battles_used,bought,sign,attack,damage,"
                 "mine,mine_until,plane_level,special_display_type) "
                 "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11) "
                 "ON CONFLICT(role_id) DO UPDATE SET day=?2,battles_used=?3,bought=?4,"
                 "sign=?5,attack=?6,damage=?7,mine=?8,mine_until=?9,plane_level=?10,"
                 "special_display_type=?11");
  stmt.BindInt64(1, role.id);
  stmt.BindInt64(2, role.karos.day);
  stmt.BindInt(3, role.karos.battles_used);
  stmt.BindInt(4, role.karos.bought);
  stmt.BindInt(5, role.karos.sign);
  stmt.BindInt(6, role.karos.attack);
  stmt.BindInt64(7, role.karos.damage);
  stmt.BindInt(8, role.karos.mine);
  stmt.BindInt64(9, role.karos.mine_until);
  stmt.BindInt(10, role.karos.plane_level);
  stmt.BindInt(11, role.karos.special_display_type);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] save karos failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  Statement clear(db_, "DELETE FROM karos_plane WHERE role_id=?1");
  clear.BindInt64(1, role.id);
  if (sqlite3_step(clear.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] clear karos_plane failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  for (const auto& [plane_id, valid_time] : role.karos.plane_valid) {
    Statement insert(db_,
                     "INSERT INTO karos_plane(role_id,plane_id,valid_time) "
                     "VALUES(?1,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt(2, plane_id);
    insert.BindInt64(3, valid_time);
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save karos_plane failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  Statement clear_equip(db_, "DELETE FROM plane_equip WHERE role_id=?1");
  clear_equip.BindInt64(1, role.id);
  if (sqlite3_step(clear_equip.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] clear plane_equip failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  for (const auto& [key, item_id] : role.karos.plane_equip) {
    Statement insert(db_,
                     "INSERT INTO plane_equip(role_id,plane_id,slot,item_id) "
                     "VALUES(?1,?2,?3,?4)");
    insert.BindInt64(1, role.id);
    insert.BindInt(2, key.first);
    insert.BindInt(3, key.second);
    insert.BindInt64(4, item_id);
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save plane_equip failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  Statement clear_skill_cd(db_, "DELETE FROM plane_skill_cd WHERE role_id=?1");
  clear_skill_cd.BindInt64(1, role.id);
  if (sqlite3_step(clear_skill_cd.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] clear plane_skill_cd failed: %s\n",
                 sqlite3_errmsg(db_));
    return false;
  }
  for (const auto& [skill_id, use_time] : role.karos.plane_skill_cd) {
    Statement insert(db_,
                     "INSERT INTO plane_skill_cd(role_id,skill_id,use_time) "
                     "VALUES(?1,?2,?3)");
    insert.BindInt64(1, role.id);
    insert.BindInt(2, skill_id);
    insert.BindInt64(3, use_time);
    if (sqlite3_step(insert.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save plane_skill_cd failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadGuildId(Role* role) {
  Statement stmt(db_, "SELECT guild_id FROM guild_member WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->guild_id = sqlite3_column_int64(stmt.stmt, 0);
  }
  return true;
}

std::vector<Guild> Repository::LoadGuilds() {
  std::vector<Guild> guilds;
  Statement stmt(db_,
                 "SELECT id,name,level,owner_role_id,owner_name,create_role_id,"
                 "create_role_name,notice,slogan,active_points,score,create_time,"
                 "worship_day,worship_times,worship_reward "
                 "FROM guild ORDER BY id");
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    Guild guild;
    guild.id = sqlite3_column_int64(stmt.stmt, 0);
    const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 1));
    guild.name = name == nullptr ? "" : name;
    guild.level = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 2));
    guild.owner_role_id = sqlite3_column_int64(stmt.stmt, 3);
    const auto* owner = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 4));
    guild.owner_name = owner == nullptr ? "" : owner;
    guild.create_role_id = sqlite3_column_int64(stmt.stmt, 5);
    const auto* creator = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 6));
    guild.create_name = creator == nullptr ? "" : creator;
    const auto* notice = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 7));
    guild.notice = notice == nullptr ? "" : notice;
    const auto* slogan = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 8));
    guild.slogan = slogan == nullptr ? "" : slogan;
    guild.active_points = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 9));
    guild.score = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 10));
    guild.create_time = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 11));
    guild.worship_day = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 12));
    guild.worship_times = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 13));
    guild.worship_reward = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 14));
    guilds.push_back(std::move(guild));
  }
  // One pass over the members keeps the row order stable (
  // PM_FamilyInfo::update walks them in wire order and inserts each into a map).
  Statement members(db_,
                    "SELECT guild_id,role_id,name,level,fight_power,head_id,is_male,title,"
                    "contribution,join_time FROM guild_member ORDER BY join_time,role_id");
  while (sqlite3_step(members.stmt) == SQLITE_ROW) {
    const int64_t guild_id = sqlite3_column_int64(members.stmt, 0);
    GuildMember member;
    member.role_id = sqlite3_column_int64(members.stmt, 1);
    const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(members.stmt, 2));
    member.name = name == nullptr ? "" : name;
    member.level = static_cast<uint16_t>(sqlite3_column_int(members.stmt, 3));
    member.fight_power = static_cast<uint64_t>(sqlite3_column_int64(members.stmt, 4));
    member.head_id = static_cast<uint32_t>(sqlite3_column_int64(members.stmt, 5));
    member.is_male = sqlite3_column_int(members.stmt, 6) != 0;
    member.title = static_cast<uint8_t>(sqlite3_column_int(members.stmt, 7));
    member.contribution = static_cast<uint32_t>(sqlite3_column_int64(members.stmt, 8));
    member.join_time = static_cast<uint32_t>(sqlite3_column_int64(members.stmt, 9));
    for (Guild& guild : guilds) {
      if (guild.id != guild_id) continue;
      guild.members.push_back(std::move(member));
      break;
    }
  }
  return guilds;
}

std::vector<Repository::KarosRankRow> Repository::LoadKarosRankBoard() {
  // 飞机赛季排行榜 (0x3a01). A role enters the board by signing up (that is the
  // only path that writes a `karos` row), and the score is the cumulative
  // `damage` the role dealt in the war: Role::KarosToday only resets the daily
  // challenge/buy counters, so this column survives the day rollover. Ties are
  // broken by role id, which also keeps the order stable across restarts.
  Statement stmt(db_,
                 "SELECT r.id,r.name,r.level,k.damage FROM karos k "
                 "JOIN role r ON r.id=k.role_id WHERE k.sign!=0 "
                 "ORDER BY k.damage DESC,r.id");
  std::vector<KarosRankRow> board;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    KarosRankRow row;
    row.role_id = sqlite3_column_int64(stmt.stmt, 0);
    const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 1));
    row.name = name == nullptr ? "" : name;
    row.level = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 2));
    row.damage = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 3));
    board.push_back(std::move(row));
  }
  return board;
}

std::vector<Repository::ArenaRival> Repository::LoadArenaRivals(int64_t exclude_role_id) {
  // One join instead of LoadRoleByAccount per rival: the list is rebuilt on every
  // 0x2A31 (each time the panel opens) and a full role load also reads items,
  // mail, tasks and shop purchases that the arena never looks at.
  Statement stmt(db_,
                 "SELECT r.id,r.name,r.level,r.pvp_rank,r.pvp_best_rank,g.type_id,g.level "
                 "FROM role r LEFT JOIN ger g ON g.role_id=r.id "
                 "WHERE r.id!=?1 ORDER BY r.id,g.id");
  stmt.BindInt64(1, exclude_role_id);
  std::vector<ArenaRival> rivals;
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const int64_t role_id = sqlite3_column_int64(stmt.stmt, 0);
    if (rivals.empty() || rivals.back().role_id != role_id) {
      ArenaRival rival;
      rival.role_id = role_id;
      const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 1));
      rival.name = name == nullptr ? "" : name;
      rival.level = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 2));
      rival.pvp_rank = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 3));
      rival.pvp_best_rank = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 4));
      rivals.push_back(std::move(rival));
    }
    if (sqlite3_column_type(stmt.stmt, 5) != SQLITE_NULL) {
      rivals.back().gers.emplace_back(
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 5)),
          static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 6)));
    }
  }
  return rivals;
}

bool Repository::SetRolePvpRank(int64_t role_id, uint16_t pvp_rank,
                                uint16_t pvp_best_rank) {
  Statement stmt(db_, "UPDATE role SET pvp_rank=?2,pvp_best_rank=?3 WHERE id=?1");
  stmt.BindInt64(1, role_id);
  stmt.BindInt(2, pvp_rank);
  stmt.BindInt(3, pvp_best_rank);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] set pvp rank failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  return true;
}

uint64_t Repository::AppendArenaReplay(int64_t role_id,
                                       const std::string& winner_name,
                                       const std::string& loser_name,
                                       uint16_t winner_rank, uint32_t created_at,
                                       const std::vector<uint8_t>& replay) {
  Statement stmt(db_,
                 "INSERT INTO arena_replay(role_id,winner_name,loser_name,"
                 "winner_rank,created_at,replay) VALUES(?1,?2,?3,?4,?5,?6)");
  stmt.BindInt64(1, role_id);
  stmt.BindText(2, winner_name);
  stmt.BindText(3, loser_name);
  stmt.BindInt(4, winner_rank);
  stmt.BindInt64(5, created_at);
  const uint8_t empty_byte = 0;
  const void* blob =
      replay.empty() ? static_cast<const void*>(&empty_byte)
                     : static_cast<const void*>(replay.data());
  sqlite3_bind_blob(stmt.stmt, 6, blob, static_cast<int>(replay.size()),
                    SQLITE_TRANSIENT);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] insert arena replay failed: %s\n",
                 sqlite3_errmsg(db_));
    return 0;
  }
  const uint64_t uid = static_cast<uint64_t>(sqlite3_last_insert_rowid(db_));
  Statement prune(db_,
                  "DELETE FROM arena_replay WHERE uid NOT IN "
                  "(SELECT uid FROM arena_replay ORDER BY uid DESC LIMIT ?1)");
  prune.BindInt(1, static_cast<int>(kArenaReplayHistory));
  if (sqlite3_step(prune.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] prune arena replay failed: %s\n",
                 sqlite3_errmsg(db_));
  }
  return uid;
}

std::vector<Repository::ArenaReplay> Repository::LoadRecentArenaReplays() {
  std::vector<ArenaReplay> rows;
  Statement stmt(db_,
                 "SELECT uid,winner_name,loser_name,winner_rank,created_at "
                 "FROM arena_replay ORDER BY uid DESC LIMIT ?1");
  stmt.BindInt(1, static_cast<int>(kArenaReplayHistory));
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    ArenaReplay row;
    row.uid = static_cast<uint64_t>(sqlite3_column_int64(stmt.stmt, 0));
    const auto* winner =
        reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 1));
    const auto* loser =
        reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 2));
    row.winner_name = winner == nullptr ? "" : winner;
    row.loser_name = loser == nullptr ? "" : loser;
    row.winner_rank = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 3));
    row.created_at =
        static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 4));
    rows.push_back(std::move(row));
  }
  return rows;
}

std::optional<std::vector<uint8_t>> Repository::LoadArenaReplay(uint64_t uid) {
  Statement stmt(db_, "SELECT replay FROM arena_replay WHERE uid=?1");
  stmt.BindInt64(1, static_cast<int64_t>(uid));
  if (sqlite3_step(stmt.stmt) != SQLITE_ROW) return std::nullopt;
  const void* blob = sqlite3_column_blob(stmt.stmt, 0);
  const int bytes = sqlite3_column_bytes(stmt.stmt, 0);
  if (bytes <= 0 || blob == nullptr) return std::nullopt;
  const auto* begin = static_cast<const uint8_t*>(blob);
  return std::vector<uint8_t>(begin, begin + bytes);
}

std::map<int64_t, Repository::FriendEnergy> Repository::LoadFriendEnergy(
    int64_t owner_id, int64_t day) {
  std::map<int64_t, FriendEnergy> rows;
  Statement stmt(db_,
                 "SELECT other_id,sent,pending FROM friend_energy "
                 "WHERE owner_id=?1 AND day=?2");
  stmt.BindInt64(1, owner_id);
  stmt.BindInt64(2, day);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    FriendEnergy state;
    state.sent = sqlite3_column_int(stmt.stmt, 1) != 0;
    state.pending = sqlite3_column_int(stmt.stmt, 2) != 0;
    rows[sqlite3_column_int64(stmt.stmt, 0)] = state;
  }
  return rows;
}

bool Repository::SetFriendEnergy(int64_t owner_id, int64_t day, int64_t other_id,
                                 const FriendEnergy& state) {
  Statement stmt(db_,
                 "INSERT INTO friend_energy(owner_id,day,other_id,sent,pending) "
                 "VALUES(?1,?2,?3,?4,?5) "
                 "ON CONFLICT(owner_id,day,other_id) DO UPDATE SET "
                 "sent=?4,pending=?5");
  stmt.BindInt64(1, owner_id);
  stmt.BindInt64(2, day);
  stmt.BindInt64(3, other_id);
  stmt.BindInt(4, state.sent ? 1 : 0);
  stmt.BindInt(5, state.pending ? 1 : 0);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] set friend energy failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  return true;
}

bool Repository::PurgeFriendEnergyBefore(int64_t day) {
  Statement stmt(db_, "DELETE FROM friend_energy WHERE day<?1");
  stmt.BindInt64(1, day);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] purge friend energy failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  return true;
}

bool Repository::SaveGuild(Guild& guild) {
  if (guild.id == 0) {
    Statement stmt(db_,
                   "INSERT INTO guild(name,level,owner_role_id,owner_name,create_role_id,"
                   "create_role_name,notice,slogan,active_points,score,create_time,"
                   "worship_day,worship_times,worship_reward) "
                   "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14)");
    stmt.BindText(1, guild.name);
    stmt.BindInt(2, guild.level);
    stmt.BindInt64(3, guild.owner_role_id);
    stmt.BindText(4, guild.owner_name);
    stmt.BindInt64(5, guild.create_role_id);
    stmt.BindText(6, guild.create_name);
    stmt.BindText(7, guild.notice);
    stmt.BindText(8, guild.slogan);
    stmt.BindInt64(9, guild.active_points);
    stmt.BindInt64(10, guild.score);
    stmt.BindInt64(11, guild.create_time);
    stmt.BindInt64(12, guild.worship_day);
    stmt.BindInt64(13, guild.worship_times);
    stmt.BindInt64(14, guild.worship_reward);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save guild failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
    guild.id = sqlite3_last_insert_rowid(db_);
    return true;
  }
  Statement stmt(db_,
                 "UPDATE guild SET name=?2,level=?3,owner_role_id=?4,owner_name=?5,"
                 "create_role_id=?6,create_role_name=?7,notice=?8,slogan=?9,"
                 "active_points=?10,score=?11,create_time=?12,worship_day=?13,"
                 "worship_times=?14,worship_reward=?15 WHERE id=?1");
  stmt.BindInt64(1, guild.id);
  stmt.BindText(2, guild.name);
  stmt.BindInt(3, guild.level);
  stmt.BindInt64(4, guild.owner_role_id);
  stmt.BindText(5, guild.owner_name);
  stmt.BindInt64(6, guild.create_role_id);
  stmt.BindText(7, guild.create_name);
  stmt.BindText(8, guild.notice);
  stmt.BindText(9, guild.slogan);
  stmt.BindInt64(10, guild.active_points);
  stmt.BindInt64(11, guild.score);
  stmt.BindInt64(12, guild.create_time);
  stmt.BindInt64(13, guild.worship_day);
  stmt.BindInt64(14, guild.worship_times);
  stmt.BindInt64(15, guild.worship_reward);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] save guild failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  return true;
}

bool Repository::SaveFeedback(int64_t role_id, const std::string& title,
                              const std::string& content, int64_t created_at) {
  Statement stmt(db_, "INSERT INTO feedback(role_id, title, content, created_at) "
                      "VALUES(?, ?, ?, ?)");
  if (stmt.stmt == nullptr) return false;
  stmt.BindInt64(1, role_id);
  stmt.BindText(2, title);
  stmt.BindText(3, content);
  stmt.BindInt64(4, created_at);
  return sqlite3_step(stmt.stmt) == SQLITE_DONE;
}

std::optional<int64_t> Repository::LastFeedbackAt(int64_t role_id) {
  Statement stmt(db_, "SELECT MAX(created_at) FROM feedback WHERE role_id = ?");
  if (stmt.stmt == nullptr) return std::nullopt;
  stmt.BindInt64(1, role_id);
  if (sqlite3_step(stmt.stmt) != SQLITE_ROW ||
      sqlite3_column_type(stmt.stmt, 0) == SQLITE_NULL) {
    return std::nullopt;
  }
  return sqlite3_column_int64(stmt.stmt, 0);
}

bool Repository::SaveGuildMember(const GuildMember& member, int64_t guild_id) {
  Statement stmt(db_,
                 "INSERT INTO guild_member(role_id,guild_id,name,level,fight_power,head_id,"
                 "is_male,title,contribution,join_time) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10) "
                 "ON CONFLICT(role_id) DO UPDATE SET guild_id=?2,name=?3,level=?4,"
                 "fight_power=?5,head_id=?6,is_male=?7,title=?8,contribution=?9,join_time=?10");
  stmt.BindInt64(1, member.role_id);
  stmt.BindInt64(2, guild_id);
  stmt.BindText(3, member.name);
  stmt.BindInt(4, member.level);
  stmt.BindInt64(5, static_cast<int64_t>(member.fight_power));
  stmt.BindInt64(6, member.head_id);
  stmt.BindInt(7, member.is_male ? 1 : 0);
  stmt.BindInt(8, member.title);
  stmt.BindInt64(9, member.contribution);
  stmt.BindInt64(10, member.join_time);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] save guild member failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  return true;
}

bool Repository::DeleteGuildMember(int64_t role_id) {
  Statement stmt(db_, "DELETE FROM guild_member WHERE role_id=?1");
  stmt.BindInt64(1, role_id);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] delete guild member failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  return true;
}

bool Repository::DeleteGuild(int64_t guild_id) {
  Statement members(db_, "DELETE FROM guild_member WHERE guild_id=?1");
  members.BindInt64(1, guild_id);
  if (sqlite3_step(members.stmt) != SQLITE_DONE) return false;
  Statement stmt(db_, "DELETE FROM guild WHERE id=?1");
  stmt.BindInt64(1, guild_id);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] delete guild failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  return true;
}

bool Repository::LoadDojangDaily(Role* role) {
  Statement stmt(db_, "SELECT day,sweeps_used,bought FROM dojang_daily WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  if (sqlite3_step(stmt.stmt) != SQLITE_ROW) return true;  // no row: both counters are 0
  role->dojang_daily.day = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0));
  role->dojang_daily.sweeps_used =
      static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1));
  role->dojang_daily.bought = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 2));
  return true;
}

bool Repository::SaveDojangDaily(const Role& role) {
  if (!role.dojang_daily_dirty) return true;
  Statement stmt(db_,
                 "INSERT INTO dojang_daily(role_id,day,sweeps_used,bought) "
                 "VALUES(?1,?2,?3,?4) "
                 "ON CONFLICT(role_id) DO UPDATE SET day=?2,sweeps_used=?3,bought=?4");
  stmt.BindInt64(1, role.id);
  stmt.BindInt64(2, role.dojang_daily.day);
  stmt.BindInt64(3, role.dojang_daily.sweeps_used);
  stmt.BindInt64(4, role.dojang_daily.bought);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] save dojang daily failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  return true;
}

bool Repository::LoadDailySigns(Role* role) {
  Statement stmt(db_, "SELECT day FROM daily_sign WHERE role_id=?1 ORDER BY day");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->daily_sign_days.insert(static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0)));
  }
  return true;
}

bool Repository::SaveDailySigns(const Role& role) {
  if (!role.daily_sign_dirty) return true;
  for (uint32_t day : role.daily_sign_days) {
    Statement stmt(db_,
                   "INSERT INTO daily_sign(role_id,day) VALUES(?1,?2) "
                   "ON CONFLICT(role_id,day) DO NOTHING");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, day);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save daily sign failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadDailySignProgress(Role* role) {
  {
    Statement stmt(db_,
                   "SELECT seven_claimed,seven_streak,feed_day FROM dsign_progress "
                   "WHERE role_id=?1");
    stmt.BindInt64(1, role->id);
    if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      role->seven_claimed =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0));
      role->seven_streak = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1));
      role->feed_day = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 2));
    }
  }
  Statement stmt(db_, "SELECT month,claimed FROM dsign_month WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    role->daily_sign_months[static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0))] =
        static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 1));
  }
  {
    Statement lottery(db_,
                      "SELECT chips,pool_lv,pool_draws,draw_day,pool_left "
                      "FROM dsign_lottery WHERE role_id=?1");
    lottery.BindInt64(1, role->id);
    if (sqlite3_step(lottery.stmt) == SQLITE_ROW) {
      role->dsign_chips =
          static_cast<uint32_t>(sqlite3_column_int64(lottery.stmt, 0));
      const uint16_t pool_lv =
          static_cast<uint16_t>(sqlite3_column_int(lottery.stmt, 1));
      role->dsign_pool_lv = pool_lv == 0 ? 1 : pool_lv;
      role->dsign_pool_draws =
          static_cast<uint32_t>(sqlite3_column_int64(lottery.stmt, 2));
      role->dsign_lottery_day =
          static_cast<uint32_t>(sqlite3_column_int64(lottery.stmt, 3));
      role->dsign_pool_left =
          static_cast<uint16_t>(sqlite3_column_int(lottery.stmt, 4));
    }
  }
  return true;
}

bool Repository::SaveDailySignProgress(const Role& role) {
  if (role.daily_sign_progress_dirty) {
    Statement stmt(db_,
                   "INSERT INTO dsign_progress(role_id,seven_claimed,seven_streak,feed_day) "
                   "VALUES(?1,?2,?3,?4) "
                   "ON CONFLICT(role_id) DO UPDATE SET seven_claimed=?2,seven_streak=?3,"
                   "feed_day=?4");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, role.seven_claimed);
    stmt.BindInt64(3, role.seven_streak);
    stmt.BindInt64(4, role.feed_day);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save dsign progress failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  if (role.daily_sign_months_dirty) {
    for (const auto& [month, claimed] : role.daily_sign_months) {
      Statement stmt(db_,
                     "INSERT INTO dsign_month(role_id,month,claimed) VALUES(?1,?2,?3) "
                     "ON CONFLICT(role_id,month) DO UPDATE SET claimed=?3");
      stmt.BindInt64(1, role.id);
      stmt.BindInt64(2, month);
      stmt.BindInt(3, claimed);
      if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
        std::fprintf(stderr, "[db] save dsign month failed: %s\n", sqlite3_errmsg(db_));
        return false;
      }
    }
  }
  if (role.dsign_lottery_dirty) {
    Statement stmt(db_,
                   "INSERT INTO dsign_lottery(role_id,chips,pool_lv,pool_draws,draw_day,"
                   "pool_left) VALUES(?1,?2,?3,?4,?5,?6) "
                   "ON CONFLICT(role_id) DO UPDATE SET chips=?2,pool_lv=?3,"
                   "pool_draws=?4,draw_day=?5,pool_left=?6");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, role.dsign_chips);
    stmt.BindInt(3, role.dsign_pool_lv);
    stmt.BindInt64(4, role.dsign_pool_draws);
    stmt.BindInt64(5, role.dsign_lottery_day);
    stmt.BindInt(6, role.dsign_pool_left);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save dsign lottery failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadLegacySign(Role* role) {
  {
    Statement stmt(db_,
                   "SELECT month,signed_days,last_day FROM legacy_sign "
                   "WHERE role_id=?1 ORDER BY month DESC LIMIT 1");
    stmt.BindInt64(1, role->id);
    if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      role->legacy_sign_month =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0));
      role->legacy_sign_days =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1));
      role->legacy_sign_last_day =
          static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 2));
    }
  }
  if (role->legacy_sign_month != 0) {
    Statement stmt(db_,
                   "SELECT threshold FROM legacy_sign_sum WHERE role_id=?1 AND month=?2");
    stmt.BindInt64(1, role->id);
    stmt.BindInt64(2, role->legacy_sign_month);
    while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
      role->legacy_sign_sums.insert(
          static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 0)));
    }
  }
  return true;
}

bool Repository::SaveLegacySign(const Role& role) {
  if (!role.legacy_sign_dirty) return true;
  if (role.legacy_sign_month == 0) return true;
  {
    Statement stmt(db_,
                   "INSERT INTO legacy_sign(role_id,month,signed_days,last_day) "
                   "VALUES(?1,?2,?3,?4) "
                   "ON CONFLICT(role_id,month) DO UPDATE SET signed_days=?3,last_day=?4");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, role.legacy_sign_month);
    stmt.BindInt64(3, role.legacy_sign_days);
    stmt.BindInt64(4, role.legacy_sign_last_day);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save legacy sign failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  for (uint8_t threshold : role.legacy_sign_sums) {
    Statement stmt(db_,
                   "INSERT INTO legacy_sign_sum(role_id,month,threshold) "
                   "VALUES(?1,?2,?3) ON CONFLICT(role_id,month,threshold) DO NOTHING");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, role.legacy_sign_month);
    stmt.BindInt(3, threshold);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save legacy sign sum failed: %s\n",
                   sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadTaskClaims(Role* role) {
  Statement stmt(db_, "SELECT task_id,status,value,day FROM task WHERE role_id=?1");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    TaskRecord record;
    record.status = static_cast<uint8_t>(sqlite3_column_int(stmt.stmt, 1));
    record.value = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 2));
    record.day = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 3));
    role->task_claims[static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0))] = record;
  }
  return true;
}

bool Repository::SaveTaskClaims(const Role& role) {
  if (!role.task_claims_dirty) return true;
  for (const auto& [task_id, record] : role.task_claims) {
    Statement stmt(db_,
                   "INSERT INTO task(role_id,task_id,status,value,day) "
                   "VALUES(?1,?2,?3,?4,?5) "
                   "ON CONFLICT(role_id,task_id) DO UPDATE SET status=?3,value=?4,day=?5");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, task_id);
    stmt.BindInt(3, record.status);
    stmt.BindInt64(4, record.value);
    stmt.BindInt64(5, record.day);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save task claim failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::LoadDailyCounters(Role* role) {
  Statement stmt(db_, "SELECT day,key,value FROM role_daily WHERE role_id=?1 ORDER BY day");
  stmt.BindInt64(1, role->id);
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    const uint32_t day = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 0));
    if (day != role->daily_counters_day) {
      // A row from an older day can only exist when the process died between a
      // write and a rollover; keep the newest day, which is what ORDER BY gives.
      role->daily_counters.clear();
      role->daily_counters_day = day;
    }
    role->daily_counters[static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 1))] =
        static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 2));
  }
  return true;
}

bool Repository::SaveDailyCounters(const Role& role) {
  if (!role.daily_counters_dirty) return true;
  {
    Statement stmt(db_, "DELETE FROM role_daily WHERE role_id=?1");
    stmt.BindInt64(1, role.id);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] clear daily counters failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  for (const auto& [key, value] : role.daily_counters) {
    Statement stmt(db_,
                   "INSERT INTO role_daily(role_id,day,key,value) VALUES(?1,?2,?3,?4)");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, role.daily_counters_day);
    stmt.BindInt64(3, key);
    stmt.BindInt64(4, value);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save daily counter failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::SaveDungeonClears(const Role& role) {
  if (!role.dungeon_clears_dirty) return true;
  for (const auto& [dungeon_id, clear] : role.dungeon_clears) {
    Statement stmt(db_,
                   "INSERT INTO dungeon_clear(role_id,dungeon_id,stars,best_rounds) "
                   "VALUES(?1,?2,?3,?4) "
                   "ON CONFLICT(role_id,dungeon_id) DO UPDATE SET stars=?3,best_rounds=?4");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, dungeon_id);
    stmt.BindInt(3, clear.stars);
    stmt.BindInt(4, clear.best_rounds);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save dungeon clear failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::SaveChapterRewards(const Role& role) {
  if (!role.chapter_rewards_dirty) return true;
  for (const auto& [chapter_id, claimed] : role.chapter_rewards) {
    Statement stmt(db_,
                   "INSERT INTO chapter_reward(role_id,chapter_id,claimed,boss_claimed) "
                   "VALUES(?1,?2,?3,?4) "
                   "ON CONFLICT(role_id,chapter_id) DO UPDATE SET claimed=?3,boss_claimed=?4");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, chapter_id);
    stmt.BindInt(3, claimed);
    stmt.BindInt(4, role.BossRewardClaimed(chapter_id) ? 1 : 0);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save chapter reward failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

bool Repository::SaveDungeonAttempts(const Role& role) {
  if (!role.dungeon_attempts_dirty) return true;
  for (const auto& [dungeon_id, attempt] : role.dungeon_attempts) {
    Statement stmt(db_,
                   "INSERT INTO dungeon_attempt(role_id,dungeon_id,day,used,reset_times) "
                   "VALUES(?1,?2,?3,?4,?5) "
                   "ON CONFLICT(role_id,dungeon_id) DO UPDATE SET day=?3,used=?4,reset_times=?5");
    stmt.BindInt64(1, role.id);
    stmt.BindInt64(2, dungeon_id);
    stmt.BindInt64(3, attempt.day);
    stmt.BindInt(4, attempt.used);
    stmt.BindInt(5, attempt.reset_times);
    if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
      std::fprintf(stderr, "[db] save dungeon attempt failed: %s\n", sqlite3_errmsg(db_));
      return false;
    }
  }
  return true;
}

int64_t Repository::InsertBattle(int64_t role_id, uint32_t stage_id, uint64_t seed, bool win) {
  Statement stmt(db_, "INSERT INTO battle_log(role_id,stage_id,seed,win) VALUES(?1,?2,?3,?4)");
  stmt.BindInt64(1, role_id);
  stmt.BindInt64(2, stage_id);
  stmt.BindInt64(3, static_cast<int64_t>(seed));
  stmt.BindInt(4, win ? 1 : 0);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) return 0;
  return sqlite3_last_insert_rowid(db_);
}

bool Repository::InsertMail(int64_t role_id, Mail& mail) {
  // Same row shape SaveMails writes, but addressed by role id: the mail payout
  // channel also pays roles that are not loaded (nobody is logged in when a
  // season ends), and loading the whole role just to append one mail would drag
  // every other table through the transaction.
  Statement stmt(db_,
                 "INSERT INTO mail(role_id,box,tid,title,content,send_time,"
                 "expire_time,is_read,items,gers) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10)");
  stmt.BindInt64(1, role_id);
  stmt.BindInt(2, mail.box);
  stmt.BindInt(3, mail.tid);
  stmt.BindText(4, mail.title);
  stmt.BindText(5, mail.content);
  stmt.BindInt64(6, mail.send_time);
  stmt.BindInt64(7, mail.expire_time);
  stmt.BindInt(8, mail.is_read);
  stmt.BindText(9, EncodeStacks(mail.items));
  stmt.BindText(10, EncodeStacks(mail.gers));
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] insert mail for role %lld failed: %s\n",
                 static_cast<long long>(role_id), sqlite3_errmsg(db_));
    return false;
  }
  mail.id = sqlite3_last_insert_rowid(db_);
  return true;
}

std::vector<Repository::WorldBossEntry> Repository::LoadWorldBoss() {
  std::vector<WorldBossEntry> entries;
  Statement stmt(db_, "SELECT role_id,name,damage,claimed FROM world_boss ORDER BY role_id");
  while (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    WorldBossEntry entry;
    entry.role_id = sqlite3_column_int64(stmt.stmt, 0);
    const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(stmt.stmt, 1));
    entry.name = name == nullptr ? "" : name;
    entry.damage = static_cast<uint64_t>(sqlite3_column_int64(stmt.stmt, 2));
    entry.claimed = sqlite3_column_int(stmt.stmt, 3) != 0;
    entries.push_back(std::move(entry));
  }
  return entries;
}

bool Repository::SaveWorldBoss(const WorldBossEntry& entry) {
  Statement stmt(db_,
                 "INSERT INTO world_boss(role_id,name,damage,claimed) VALUES(?1,?2,?3,?4) "
                 "ON CONFLICT(role_id) DO UPDATE SET "
                 "name=?2,damage=?3,claimed=?4");
  stmt.BindInt64(1, entry.role_id);
  stmt.BindText(2, entry.name);
  stmt.BindInt64(3, static_cast<int64_t>(entry.damage));
  stmt.BindInt(4, entry.claimed ? 1 : 0);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] save world boss failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  return true;
}

Repository::WorldBossSeason Repository::LoadWorldBossSeason() {
  WorldBossSeason season;
  Statement stmt(db_,
                 "SELECT end_time,last_hitter_role_id,boss_type,boss_level,max_hp,duration,"
                 "reward_gold FROM world_boss_season WHERE id=1");
  if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
    season.end_time = sqlite3_column_int64(stmt.stmt, 0);
    season.last_hitter_role_id = sqlite3_column_int64(stmt.stmt, 1);
    season.boss_type = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 2));
    season.boss_level = static_cast<uint16_t>(sqlite3_column_int(stmt.stmt, 3));
    season.max_hp = static_cast<uint64_t>(sqlite3_column_int64(stmt.stmt, 4));
    season.duration = static_cast<uint32_t>(sqlite3_column_int64(stmt.stmt, 5));
    season.reward_gold = static_cast<int64_t>(sqlite3_column_int64(stmt.stmt, 6));
  }
  return season;
}

bool Repository::SaveWorldBossSeason(const WorldBossSeason& season) {
  Statement stmt(db_,
                 "INSERT INTO world_boss_season(id,end_time,last_hitter_role_id,boss_type,"
                 "boss_level,max_hp,duration,reward_gold) VALUES(1,?1,?2,?3,?4,?5,?6,?7) "
                 "ON CONFLICT(id) DO UPDATE SET end_time=?1,last_hitter_role_id=?2,"
                 "boss_type=?3,boss_level=?4,max_hp=?5,duration=?6,reward_gold=?7");
  stmt.BindInt64(1, season.end_time);
  stmt.BindInt64(2, season.last_hitter_role_id);
  stmt.BindInt64(3, static_cast<int64_t>(season.boss_type));
  stmt.BindInt(4, season.boss_level);
  stmt.BindInt64(5, static_cast<int64_t>(season.max_hp));
  stmt.BindInt64(6, static_cast<int64_t>(season.duration));
  stmt.BindInt64(7, season.reward_gold);
  if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
    std::fprintf(stderr, "[db] save world boss season failed: %s\n", sqlite3_errmsg(db_));
    return false;
  }
  return true;
}

bool Repository::ResetWorldBoss() {
  if (!Exec("DELETE FROM world_boss")) return false;
  return true;
}

bool Repository::ResetNanmBuffs() {
  return Exec("UPDATE role SET nanm_buff_percent = 0 WHERE nanm_buff_percent != 0");
}

}  // namespace pkq
