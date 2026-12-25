#include "pkq/world.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <random>
#include <string>
#include <unordered_set>

#include "pkq/battle.hpp"
#include "pkq/battle_replay.hpp"
#include "pkq/fight_codec.hpp"
#include "pkq/generated_handlers.hpp"
#include <optional>

namespace pkq {
namespace {

std::string MakeToken(uint64_t seed) {
  std::mt19937_64 rng(seed);
  static constexpr char kAlphabet[] = "0123456789abcdef";
  std::string token;
  token.reserve(32);
  for (int i = 0; i < 32; ++i) token.push_back(kAlphabet[rng() % 16]);
  return token;
}

// A dungeon is enterable when its own chain says so: `activeneedpass` points at
// the previous dungeon, and the first dungeon of a chapter needs the last
// dungeon of the previous chapter (30011 needs 30002), so this one rule chains
// both dungeons and chapters.
// Local calendar day as YYYYMMDD; the dungeon attempt counters are daily and
// the server has no timezone setting, so it follows the host clock.
uint32_t LocalDay(int64_t now) {
  const std::time_t seconds = static_cast<std::time_t>(now);
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &seconds);
#else
  localtime_r(&seconds, &local);
#endif
  return static_cast<uint32_t>((local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 +
                               local.tm_mday);
}

// Minutes since local midnight. `PKQ_DAILY_CLOCK=HH:MM` pins the time of day (the
// calendar day still comes from the host clock), so the world-boss windows below
// can be exercised at any hour: without it, verifying 3003/3004 means waiting for
// 12:30 or 20:00. An unparsable value falls back to the host clock, and the probe
// only moves the window test, never the day keys (`role_daily.day`).
uint32_t LocalMinuteOfDay(int64_t now) {
  if (const char* probe = std::getenv("PKQ_DAILY_CLOCK")) {
    unsigned hour = 0;
    unsigned minute = 0;
    int consumed = 0;
    if (std::sscanf(probe, "%u:%u%n", &hour, &minute, &consumed) == 2 &&
        probe[consumed] == '\0' && hour < 24 && minute < 60) {
      return static_cast<uint32_t>(hour * 60 + minute);
    }
    static const bool warned = [] {
      std::printf("[world] ignoring malformed PKQ_DAILY_CLOCK (want HH:MM)\n");
      return true;
    }();
    (void)warned;
  }
  const std::time_t seconds = static_cast<std::time_t>(now);
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &seconds);
#else
  localtime_r(&seconds, &local);
#endif
  return static_cast<uint32_t>(local.tm_hour * 60 + local.tm_min);
}

// The two 世界首领 windows of xml/task 3003/3004 as [start, end) in minutes since
// midnight: a challenge at 13:30 or 21:00 belongs to neither window.
struct MinuteWindow {
  uint32_t start;
  uint32_t end;
};
constexpr MinuteWindow kNanmNoonWindow{12 * 60 + 30, 13 * 60 + 30};
constexpr MinuteWindow kNanmNightWindow{20 * 60, 21 * 60};

bool InWindow(const MinuteWindow& window, uint32_t minute) {
  return minute >= window.start && minute < window.end;
}

// The pieces cs_dSign_info needs to build the current month's bitmap. `day` is
// the local YYYYMMDD of `now` (same key daily_sign stores) and `year`/`month`
// are the local calendar values (month 1..12).
struct LocalDate {
  uint32_t day = 0;
  uint32_t year = 0;
  uint32_t month = 0;
  uint32_t mday = 0;
};

LocalDate LocalNow(int64_t now) {
  const std::time_t seconds = static_cast<std::time_t>(now);
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &seconds);
#else
  localtime_r(&seconds, &local);
#endif
  LocalDate date;
  date.year = static_cast<uint32_t>(local.tm_year + 1900);
  date.month = static_cast<uint32_t>(local.tm_mon + 1);
  date.mday = static_cast<uint32_t>(local.tm_mday);
  date.day = date.year * 10000 + date.month * 100 + date.mday;
  return date;
}

// Unix seconds of the first day of a local month at 00:00:00. cs_dSign_info's
// PM_EveryMonthData.start_time is handed to localtime(), and findMonthData
// matches tm_year/tm_mon against it, so the exact day does not matter as long as
// it belongs to the month.
uint32_t FirstDayOfMonth(uint32_t year, uint32_t month) {
  std::tm local{};
  local.tm_year = static_cast<int>(year) - 1900;
  local.tm_mon = static_cast<int>(month) - 1;
  local.tm_mday = 1;
  local.tm_hour = 0;
  local.tm_min = 0;
  local.tm_sec = 0;
  local.tm_isdst = -1;
  return static_cast<uint32_t>(std::mktime(&local));
}

// Unix seconds of the next local midnight. The 龙穴 window this server runs is
// "the rest of today": sc_carlos_relic_war_base_info's `endTime` is what
// PM_LayerDragonMain::init @0x15895xx compares with the server clock to decide
// whether the war is about to close (< 2401s left), and
// PM_LayerDragonTimeCount renders the same number as a countdown. A window that
// always ends at midnight keeps the panel open and the countdown moving.
uint32_t LocalDayEnd(int64_t now) {
  const std::time_t seconds = static_cast<std::time_t>(now);
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &seconds);
#else
  localtime_r(&seconds, &local);
#endif
  local.tm_mday += 1;
  local.tm_hour = 0;
  local.tm_min = 0;
  local.tm_sec = 0;
  local.tm_isdst = -1;
  return static_cast<uint32_t>(std::mktime(&local));
}

// Unix seconds of local midnight that starts the day containing `now`.
uint32_t LocalDayStart(int64_t now) {
  const std::time_t seconds = static_cast<std::time_t>(now);
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &seconds);
#else
  localtime_r(&seconds, &local);
#endif
  local.tm_hour = 0;
  local.tm_min = 0;
  local.tm_sec = 0;
  local.tm_isdst = -1;
  return static_cast<uint32_t>(std::mktime(&local));
}

// [start, end] of the local week that contains `now`: Monday 00:00:00 to Sunday
// 23:59:59. This is the window cs_gerBook_timeLimitInfo (0x5AB6) hands out: the
// client only offers its two 限时 sub-tabs while
// PM_GerHandBookManager::isOpenLimitRank() finds start < now < end, so the week
// has to contain the moment the panel is opened, not a fixed date.
struct LocalRange {
  uint32_t start = 0;
  uint32_t end = 0;
};

LocalRange LocalWeekWindow(int64_t now) {
  const std::time_t seconds = static_cast<std::time_t>(now);
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &seconds);
#else
  localtime_r(&seconds, &local);
#endif
  // tm_wday is 0 = Sunday; step back to this week's Monday.
  local.tm_mday -= (local.tm_wday + 6) % 7;
  local.tm_hour = 0;
  local.tm_min = 0;
  local.tm_sec = 0;
  local.tm_isdst = -1;
  const uint32_t start = static_cast<uint32_t>(std::mktime(&local));
  return {start, static_cast<uint32_t>(start + kGerBookLimitSeasonSeconds - 1)};
}

// Consecutive signed days ending today, i.e. what sc_dSign_info sends as
// SevenConDays and what the 7-day box counts. 0 when today is not signed yet,
// because a missed day breaks the chain. The loop bounds the walk at 400 days so
// a corrupt set cannot spin.
uint32_t DailySignStreak(const Role& role, int64_t now) {
  if (!role.HasDailySign(LocalNow(now).day)) return 0;
  uint32_t streak = 0;
  for (uint32_t i = 0; i < 400; ++i) {
    if (!role.HasDailySign(LocalDay(now - static_cast<int64_t>(i) * 86400))) break;
    ++streak;
  }
  return streak;
}

// Signed days belonging to one local month, keyed `YYYYMM` (the same
// year*100+month prefix daily_sign rows carry).
uint32_t MonthSignedDays(const Role& role, uint32_t month_key) {
  uint32_t days = 0;
  for (uint32_t key : role.daily_sign_days) {
    if (key / 100 == month_key) ++days;
  }
  return days;
}

// 新签到 slice 4: the lottery pool's daily free draws and level cadence. The
// table only names levels 1..6 (xml/sign_lottery typeid) and has no threshold
// column, so the server cadence is kDSignPoolDrawsPerLevel draws per level.
uint16_t DSignPoolLeftToday(const Role& role, uint32_t today) {
  return role.dsign_lottery_day == today ? role.dsign_pool_left : kDSignPoolDailyDraws;
}

uint8_t DSignPoolMaxLevel(const Catalog& catalog) {
  if (catalog.daily_lottery_levels().empty()) return 1;
  return catalog.daily_lottery_levels().back().type_id;
}

uint16_t DSignPoolLvUpLeft(const Role& role, const Catalog& catalog) {
  if (role.dsign_pool_lv >= DSignPoolMaxLevel(catalog)) return 0;
  const uint16_t done =
      static_cast<uint16_t>(role.dsign_pool_draws % kDSignPoolDrawsPerLevel);
  return static_cast<uint16_t>(kDSignPoolDrawsPerLevel - done);
}

// The fabricated arena ladder (M13): a single-player server has no other real
// roles, so cs_pvp_get_list answers with these five. `rank_offset` is how many
// places above the player each one sits (1..5 is exactly the window
// TK_DataPVPRank::getCanFight @0x1c76488 accepts), `power_percent` scales the
// player's own team strength so the numbers look plausible at any level.
struct ArenaNpc {
  const char* name;
  uint8_t is_male;
  uint16_t level_offset;
  uint8_t vip;
  uint32_t rank_offset;
  uint32_t power_percent;
};

constexpr std::array<ArenaNpc, kArenaOpponentCount> kArenaNpcs = {{
    {"小智", 1, 1, 0, 1, 92},
    {"小遥", 0, 0, 1, 2, 98},
    {"小刚", 1, 0, 0, 3, 104},
    {"小霞", 0, 1, 2, 4, 110},
    {"阿渡", 1, 2, 3, 5, 116},
}};

// The rank a ladder row advertises: `rank_offset` places above the player,
// never below 1. cs_pvp_get_list and cs_pvp_fight have to use the same formula
// or the row's 决斗 would be refused as "rank changed" right after it rendered.
uint16_t ArenaOpponentRank(uint16_t rank, uint32_t offset) {
  return rank > offset ? static_cast<uint16_t>(rank - offset) : 1;
}

// TK_DataPVPManager::canFight @0x1d76488, reproduced so the list only spends its
// five rows on targets the panel will actually let the player click.
bool ArenaClientCanFight(uint16_t own, uint16_t target) {
  if (own > 15) return target > 10;
  if (own > 6) return static_cast<uint16_t>(own - target - 1) < 5;
  return own != target && target < 7;
}

// The 战力 a list row advertises: the same sum WriteGerSnapshot puts on the wire
// for each spirit (attack*2+hp at its current level), so the fabricated rows and
// the real ones are comparable. A role without spirits still shows a floor.
uint64_t ArenaTeamPower(const Catalog& catalog, const std::vector<Ger>& gers) {
  uint64_t power = 0;
  for (const Ger& ger : gers) {
    const GerProto* proto = catalog.FindGer(ger.type_id);
    if (proto == nullptr) continue;
    power += static_cast<uint64_t>(ScaleStat(proto->attack, ger.level)) * 2 +
             ScaleStat(proto->hp, ger.level);
  }
  return power;
}

// The same number for a roster row, which only carries (type_id, level) pairs.
uint64_t ArenaTeamPowerOf(const Catalog& catalog,
                          const std::vector<std::pair<uint32_t, uint16_t>>& gers) {
  uint64_t power = 0;
  for (const auto& [type_id, level] : gers) {
    const GerProto* proto = catalog.FindGer(type_id);
    if (proto == nullptr) continue;
    power += static_cast<uint64_t>(ScaleStat(proto->attack, level)) * 2 +
             ScaleStat(proto->hp, level);
  }
  return power;
}

// The panel's 剩余次数 numerator: 15 fights a day, reset when LocalDay changes.
uint16_t ArenaTimesLeft(const Role& role, uint32_t day) {
  const uint16_t used = role.ArenaFightsUsed(day);
  return used >= kArenaDailyTimes ? 0 : static_cast<uint16_t>(kArenaDailyTimes - used);
}

bool DungeonUnlocked(const Role* role, const DungeonProto& dungeon) {
  if (dungeon.need_pass == 0) return true;
  return role != nullptr && role->DungeonStars(dungeon.need_pass) > 0;
}

// Absolute unix time at which the next energy point lands, or 0 when the bar is
// full. TK_LayerRoleDetail::tick @0x1d40d04 renders
// max(0, nextEnergyTime - SocketClient::getServerTime()) as mm:ss, so the value
// has to be an absolute timestamp, not a duration.
uint32_t NextEnergyTime(const Role& role) {
  if (role.energy >= kEnergyCap || role.energy_updated_at <= 0) return 0;
  return static_cast<uint32_t>(role.energy_updated_at + kEnergyRegenSeconds);
}

// How many dungeons of one difficulty page (1 = chapterlist, 2 = chapterlist2,
// 4 = chapterlist3) the role has cleared. 转生's "battleNormal/battleHard" lines
// are these two counts (TK_RoleData+0x1ac/+0x1b0).
uint32_t ClearedDungeonsOnPage(const Catalog& catalog, const Role& role, uint16_t page) {
  uint32_t cleared = 0;
  for (const DungeonProto& dungeon : catalog.dungeons()) {
    const StageProto* chapter = catalog.FindStage(dungeon.chapter_id);
    if (chapter == nullptr || chapter->page != page) continue;
    if (role.DungeonStars(dungeon.id) != 0) ++cleared;
  }
  return cleared;
}

bool ChapterCompleted(const Role* role, const Catalog& catalog, const StageProto& chapter) {
  const std::vector<uint32_t>& dungeons = catalog.DungeonsOfChapter(chapter.id);
  if (dungeons.empty()) return false;
  for (uint32_t dungeon_id : dungeons) {
    if (role == nullptr || role->DungeonStars(dungeon_id) == 0) return false;
  }
  return true;
}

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

// 20007 is 金币 and 20008 is 钻石: both live on the role (the client shows them
// in p_reward_info2's coin/gold fields and the top bar, not in the bag); every
// other item id goes to the bag and into the item list. 20006 (徽章) and 20041
// (竞技场奖章) are the two currencies `xml/item` also carries as item rows, and
// the arena shop spends them through Role::badge / Role::pvp_point, so a reward
// list that names them credits the currency instead of stacking a dead item.
GrantedRewards GrantRewards(Role* role, const std::vector<RewardEntry>& entries) {
  GrantedRewards granted;
  for (const RewardEntry& entry : entries) {
    if (entry.type != 1) continue;  // the tables only have type 1 today
    if (entry.value == kGoldItemId) {
      granted.coin += entry.count;
      role->gold += entry.count;
    } else if (entry.value == kDiamondItemId) {
      granted.gold += entry.count;
      role->diamond += entry.count;
    } else if (entry.value == kBadgeItemId) {
      granted.badge += entry.count;
      role->badge += entry.count;
    } else if (entry.value == kArenaMedalItemId) {
      granted.medal += entry.count;
      role->pvp_point += entry.count;
    } else {
      // "New" has to be sampled before AddItem folds the stack in: a created stack
      // is the only case the client may be told about with sc_item_new (0x2975).
      const bool created = role->FindItem(entry.value) == nullptr;
      if (role->AddItem(entry.value, entry.count)) {
        granted.items.push_back(&entry);
        if (created) granted.new_items.push_back(entry.value);
      }
    }
  }
  return granted;
}

// PM_RewardInfo::Read @0x11e9adc: five u32 counters, then a pItemView list and a
// p_ger_view list. pItemView::read @0x1e9cab4 is typeID/level/rank/num.
// This is also the `p_reward` block TK_RewardData::init @0x1e2c97c reads: the
// five counters land on +0x18/+0x1c/+0x20/+0x24/+0x28, which
// TK_RewardData's setCoin/setRoleExp/setGerExp/setGold/setReputation name
// (note the game's split: coin = 金币, gold = 钻石). Item rows are 7 bytes
// (typeID u16, level u16, rank u8, num u16) and ger rows 3 x u16. The client
// stores the three ger words verbatim at +0..+5 of p_ger_view and its reward
// conversion reads the spirit template id from +4 (the third word), e.g.
// TK_RewardData::convert2TemplateValueArray @0x1e2ae10 and getAllItemsDetail
// @0x1e2d??? read `*(u16*)(row + 4)`. Writing typeID first made every reward
// spirit resolve to id 0 and crashed GerTemplete::getGerName on the popup.
// So the wire row is (level, star, typeID).
void WriteRewardInfo(SerBuffer* out, uint32_t coin, uint32_t role_exp, uint32_t ger_exp,
                     uint32_t gold, uint32_t reputation,
                     const std::vector<std::pair<uint32_t, uint32_t>>& items,
                     const std::vector<std::pair<uint32_t, uint32_t>>& gers = {}) {
  out->WriteU32(coin);
  out->WriteU32(role_exp);
  out->WriteU32(ger_exp);
  out->WriteU32(gold);
  out->WriteU32(reputation);
  out->WriteU16(static_cast<uint16_t>(items.size()));
  for (const auto& [item_id, count] : items) {
    out->WriteU16(static_cast<uint16_t>(item_id));
    out->WriteU16(0);  // level
    out->WriteU8(0);   // rank
    out->WriteU16(static_cast<uint16_t>(count));
  }
  // A p_ger_view row has no count, so a stack of three spirits is three rows.
  // No mail carries a spirit today; the cap keeps a bad row from flooding the
  // popup if one ever does.
  size_t ger_rows = 0;
  for (const auto& [ger_type, count] : gers) {
    (void)ger_type;
    ger_rows += std::min<size_t>(count, 20);
  }
  out->WriteU16(static_cast<uint16_t>(ger_rows));
  for (const auto& [ger_type, count] : gers) {
    for (uint32_t i = 0; i < count && i < 20; ++i) {
      // p_ger_view keeps its typeID in the third u16 (+4 in TK_RewardData).
      out->WriteU16(1);  // level
      out->WriteU16(0);  // star: mail rewards do not carry one yet
      out->WriteU16(static_cast<uint16_t>(ger_type));
    }
  }
}

// One p_rewardValue as PM_RewardView::readRewardTemplateValue @0x1bc9a58 reads
// it. The wire type is *not* the table's rewardtype: 1 = 金币 (id pinned to
// 20007), 2 = 钻石/20008, 3 = 徽章/20006, 4 = 20005 and 5 = 20004, each followed
// by a u32 amount. Types 6 and 7 take one packed u32 (`id << 16 | count`) and
// differ only in the inner RewardTempleteValue type the parser stores:
//   6 -> item (`getItemTempleteByID`), 7 -> spirit
// (`TK_GerManager::getGerRealNameWithType`). Both 0x420D and 0x420F branch on
// that inner type while they build the reward icons, so an item sent as 7 shows
// an empty spirit icon (verified on device: the 7-day popup came up with an
// empty grid before this fix). The daily-sign table's rows are all rewardtype=1
// with an `xml/item` id, so the mapping has to happen here.
void WriteRewardValue(SerBuffer* out, const RewardEntry& entry) {
  uint8_t kind = 6;  // 道具, packed
  if (entry.value == kGoldItemId) {
    kind = 1;
  } else if (entry.value == kDiamondItemId) {
    kind = 2;
  } else if (entry.value == kBadgeItemId) {
    kind = 3;
  }
  out->WriteU8(kind);
  if (kind >= 6) {
    const uint32_t count = std::min<uint32_t>(entry.count, 0xFFFFu);
    out->WriteU32((entry.value << 16) | count);
  } else {
    out->WriteU32(entry.count);
  }
}

// 旧签到 (113, PM_DailyRewardDataManager): the client builds its calendar from
// the local month and expects one PM_SingleSignReward row per calendar day. The
// month list is signed strictly in order 1..N (tableCellAtIndex only lets day
// sumSignCount+1 be clicked while isGetSignReward is 0), and the cumulative box
// thresholds are 5/10/15/20/25 plus 30 for a month with at least 30 days: the
// client divides the progress bar by 25 when monthDays < 30 (sumSignCount << 2)
// and by 30 otherwise.
uint32_t DaysInLocalMonth(uint32_t year, uint32_t month) {
  static constexpr uint8_t kDays[12] = {31, 28, 31, 30, 31, 30,
                                        31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12) return 30;
  if (month == 2) {
    const bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    return leap ? 29 : 28;
  }
  return kDays[month - 1];
}

std::vector<uint8_t> LegacySignThresholds(uint32_t month_days) {
  std::vector<uint8_t> thresholds;
  for (uint8_t threshold = 5; threshold <= 30; threshold = threshold + 5) {
    if (threshold <= month_days) thresholds.push_back(threshold);
  }
  return thresholds;
}

void EnsureLegacySignMonth(Role* role, uint32_t month_key) {
  if (role->legacy_sign_month == month_key) return;
  role->legacy_sign_month = month_key;
  role->legacy_sign_days = 0;
  role->legacy_sign_last_day = 0;
  role->legacy_sign_sums.clear();
  role->legacy_sign_dirty = true;
}

void WriteLegacySignRow(SerBuffer* out, uint8_t sign_count,
                        const DailySignProto* proto, bool is_get) {
  out->WriteU8(sign_count);
  const size_t reward_count = proto == nullptr ? 0 : proto->rewards.size();
  out->WriteU16(static_cast<uint16_t>(reward_count));
  if (proto != nullptr) {
    for (const RewardEntry& entry : proto->rewards) WriteRewardValue(out, entry);
  }
  out->WriteU8(is_get ? 1 : 0);
}

// The preview the special-dungeon UI shows: `coin`/`exprole`/`expgeneral` and
// the two drop items. Gold and reputation have no column in chapter_special.
void WriteSpecialRewardInfo(SerBuffer* out, const SpecialDungeonProto& dungeon) {
  std::vector<std::pair<uint32_t, uint32_t>> items;
  if (dungeon.drop_item1 != 0) items.emplace_back(dungeon.drop_item1, 1);
  if (dungeon.drop_item2 != 0) items.emplace_back(dungeon.drop_item2, 1);
  WriteRewardInfo(out, dungeon.reward_gold, dungeon.reward_exp, dungeon.reward_general_exp, 0,
                  0, items);
}

// One sMailCell, in the order TK_MailsOperator::insert @0x1d8b48c reads it (see
// the field map in world.hpp). A wrong byte here does not fail a check, it makes
// the client walk the rest of the frame at the wrong offset, so the shape is the
// whole point of this function.
void WriteMailRecord(const Mail& mail, SerBuffer* out) {
  out->WriteU64(static_cast<uint64_t>(mail.id));
  out->WriteU8(0);  // sMailCell+0x08: 2 is the 好友 mail title, 0 = plain
  // +0x0c: a non-zero value makes PM_LayerSystemMailDetail skip its title and
  // content fallback, so it stays 0 for a mail we author ourselves.
  out->WriteU32(0);
  out->WriteString(mail.title);
  out->WriteString(mail.content);
  out->WriteU32(mail.send_time);
  out->WriteU16(mail.tid);
  // ParamListParser: the @(0)@ values a template can reference. Only a mail that
  // uses an xml/email_system tid would need entries, and the server sends tid 0.
  out->WriteU16(0);
  const bool has_reward = !mail.items.empty() || !mail.gers.empty();
  out->WriteU16(has_reward ? 1 : 0);
  if (has_reward) {
    out->WriteU16(static_cast<uint16_t>(mail.items.size()));
    for (const ItemStack& stack : mail.items) {
      out->WriteU16(static_cast<uint16_t>(stack.item_id));
      out->WriteU32(stack.count);
    }
    out->WriteU16(static_cast<uint16_t>(mail.gers.size()));
    for (const ItemStack& stack : mail.gers) {
      out->WriteU16(static_cast<uint16_t>(stack.item_id));
      out->WriteU32(stack.count);
    }
  }
  out->WriteU32(0);  // sMailCell+0xac
  out->WriteU8(0);   // sMailCell+0xb0
}

bool ChapterPerfect(const Role* role, const Catalog& catalog, const StageProto& chapter) {
  const std::vector<uint32_t>& dungeons = catalog.DungeonsOfChapter(chapter.id);
  if (dungeons.empty()) return false;
  for (uint32_t dungeon_id : dungeons) {
    if (role == nullptr || role->DungeonStars(dungeon_id) != 3) return false;
  }
  return true;
}

// A `structDatas` replay: the player and enemy fighter records (each carrying
// its damage in +0x40) followed by the real action stream reconstructed from
// TK_SceneGame's deterministic BattleResult.log and the trailing win byte
// (sc_fight+0x19, read by TK_SceneGame::delayOver).
//
// `enemy_damage_total` is the settlement damage the caller already reports (it
// may include the world-boss buff and pool clamp), `enemy_max_hp` is the HP bar
// maximum (the season pool for the world boss). Both units start at full HP;
// each logged hit is an attack animation on the attacker, a hurt animation on
// the defender and an HP delta on that defender, so the client's own
// changeBoold @0x1ef67e8 drives the bars and the result total instead of a
// synthetic number. The old empty action stream forced a phantom unit with 0 HP
// just to keep scene+0x5a0 non-zero; with real deltas the enemy node itself ends
// at `enemy_max_hp - enemy_damage_total`, so loadArmy's sum minus onMainOver's
// remaining HP is the same value without a second unit.
void WriteStructDatas(SerBuffer* out, const BattleActor& player, const BattleActor& enemy,
                      const BattleResult& result, uint64_t enemy_damage_total,
                      uint64_t enemy_max_hp, bool win) {
  constexpr uint8_t kPlayerSlot = 1;
  constexpr uint8_t kMonsterSlot = 0xFF;  // -1: wild/monster grid index 0
  const uint64_t enemy_start_hp = enemy_max_hp;
  const uint64_t enemy_target =
      std::min<uint64_t>(enemy_damage_total, enemy_start_hp);

  // Rebuild the enemy HP deltas from the log. A normal fight's sum already
  // matches enemy_target; the world-boss buff/pool clamp (and the legacy 1-damage
  // floor) scales the per-hit deltas proportionally so the final HP still
  // equals enemy_start_hp - enemy_target.
  std::vector<uint64_t> enemy_deltas;
  std::vector<uint64_t> enemy_raw;
  uint64_t natural_enemy_hp = enemy_start_hp;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor != 0) continue;
    const uint64_t applied = std::min<uint64_t>(entry.damage, natural_enemy_hp);
    natural_enemy_hp -= applied;
    enemy_raw.push_back(applied);
    enemy_deltas.push_back(applied);
  }
  const uint64_t natural_enemy_total = enemy_start_hp - natural_enemy_hp;
  if (natural_enemy_total != enemy_target && !enemy_deltas.empty()) {
    uint64_t weight_left = natural_enemy_total;
    uint64_t alloc_left = enemy_target;
    for (size_t i = 0; i < enemy_deltas.size(); ++i) {
      uint64_t delta = 0;
      if (i + 1 == enemy_deltas.size()) {
        delta = alloc_left;
      } else if (weight_left != 0) {
        delta = static_cast<uint64_t>(
            static_cast<__uint128_t>(enemy_raw[i]) * alloc_left / weight_left);
      }
      if (delta > alloc_left) delta = alloc_left;
      enemy_deltas[i] = delta;
      alloc_left -= delta;
      weight_left -= std::min<uint64_t>(weight_left, enemy_raw[i]);
    }
  } else if (natural_enemy_total == 0 && enemy_target != 0 && !enemy_deltas.empty()) {
    enemy_deltas.back() = enemy_target;
  }

  // The enemy's damage to the player is always the real HP loss from the log.
  uint64_t player_remaining = player.max_hp;
  std::vector<uint64_t> player_deltas;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor == 0) continue;
    const uint64_t applied = std::min<uint64_t>(entry.damage, player_remaining);
    player_remaining -= applied;
    player_deltas.push_back(applied);
  }
  uint64_t enemy_extra = 0;
  for (uint64_t delta : player_deltas) enemy_extra += delta;

  std::vector<FightActionWire> actions;
  const auto push_turn_marker = [&actions]() {
    FightActionWire action;
    action.action_id = 10;
    actions.push_back(action);
  };
  const auto push_attack = [&actions](int target) {
    FightActionWire action;
    action.action_id = 21;
    action.target = static_cast<int8_t>(target);
    actions.push_back(action);
  };
  const auto push_hurt = [&actions](int target, uint64_t damage, bool lethal) {
    FightActionWire action;
    action.action_id = 51;
    action.target = static_cast<int8_t>(target);
    action.has_flags = true;
    action.flags = static_cast<uint16_t>(lethal ? 0x0030 : 0x0020);
    action.hp_delta = -static_cast<int64_t>(damage);
    actions.push_back(action);
  };
  size_t player_hit = 0;
  size_t enemy_hit = 0;
  uint8_t last_round = 0;
  uint64_t enemy_hp_left = enemy_start_hp;
  uint64_t player_hp_left = player.max_hp;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.round != last_round) {
      last_round = entry.round;
      push_turn_marker();
    }
    if (entry.actor == 0) {
      const uint64_t delta =
          player_hit < enemy_deltas.size() ? enemy_deltas[player_hit++] : 0;
      push_attack(1);
      if (delta != 0) {
        const uint64_t applied = std::min(delta, enemy_hp_left);
        enemy_hp_left -= applied;
        push_hurt(-1, applied, enemy_hp_left == 0);
      }
    } else {
      const uint64_t delta =
          enemy_hit < player_deltas.size() ? player_deltas[enemy_hit++] : 0;
      push_attack(-1);
      if (delta != 0) {
        const uint64_t applied = std::min(delta, player_hp_left);
        player_hp_left -= applied;
        push_hurt(1, applied, player_hp_left == 0);
      }
    }
  }

  const uint64_t player_extra = enemy_target;
  FightActorWire player_wire;
  player_wire.uid = 1;
  player_wire.type_id = static_cast<uint16_t>(player.type_id);
  player_wire.slot = static_cast<int8_t>(kPlayerSlot);
  player_wire.hp = player.max_hp;
  player_wire.max_hp = player.max_hp;
  player_wire.attack = player.attack;
  player_wire.speed = player.speed;
  player_wire.pos1 = 1;
  player_wire.pos2 = 1;
  player_wire.camp = 0;
  player_wire.extra = player_extra;
  FightActorWire enemy_wire;
  enemy_wire.uid = 2;
  enemy_wire.type_id = static_cast<uint16_t>(enemy.type_id);
  enemy_wire.slot = static_cast<int8_t>(kMonsterSlot);
  enemy_wire.hp = enemy_start_hp;
  enemy_wire.max_hp = enemy_max_hp;
  enemy_wire.attack = enemy.attack;
  enemy_wire.speed = enemy.speed;
  enemy_wire.pos1 = 0xFFFF;
  enemy_wire.pos2 = 0xFFFF;
  enemy_wire.camp = 1;
  enemy_wire.extra = enemy_extra;
  const std::vector<FightActorWire> fighters = {player_wire, enemy_wire};
  FightFrameEncoder::WriteFightRequest(out, fighters, actions, win);
}

// First spirit standing in formation slots 1..8, in position order. Battle
// handlers use this as the legacy 1v1 front unit so unload/standup and the
// 6v6 roster agree on which spirit fights.
const Ger* FirstFieldedGer(const Role& role) {
  for (size_t slot = 0; slot < Role::kFormationSlots; ++slot) {
    const int64_t ger_id = role.formation[slot];
    if (ger_id == 0) continue;
    if (const Ger* ger = role.FindGer(ger_id)) return ger;
  }
  // Legacy fallback: an empty formation (e.g. after the fielded spirit was
  // consumed as upgrade material) keeps the old MVP behaviour of using the
  // first roster spirit for 1v1 fights, power and trainer info.
  return role.gers.empty() ? nullptr : &role.gers.front();
}

size_t FieldedGerCount(const Role& role) {
  size_t count = 0;
  for (size_t slot = 0; slot < Role::kFormationSlots; ++slot) {
    const int64_t ger_id = role.formation[slot];
    if (ger_id != 0 && role.FindGer(ger_id) != nullptr) ++count;
  }
  return count;
}

// M46b-3: build the player roster from the real formation slots. Slot numbers
// come from cs_ger_standup / cs_ger_move_pos / cs_ger_unload (1..8) and are
// kept as the wire slot; M46 caps a battle team at six members, so positions
// beyond the sixth occupied slot stay client-side until the cap is raised.
// M46g: attach worn medal skills and the formations satisfied by the medals
// worn on this spirit. Empty when the role owns no medals, so seeded battles
// keep their exact legacy actor state.
void AttachMedalLoadout(const Catalog& catalog, const Role& role, const Ger& ger,
                        BattleActor* actor) {
  if (role.medals.empty()) return;
  std::unordered_set<uint32_t> worn;
  for (const Medal& medal : role.medals) {
    if (medal.ger_id != ger.id) continue;
    const MedalHandbookProto* row = catalog.FindMedalHandbookByItem(
        medal.item_id, static_cast<uint8_t>(medal.kind + 1));
    if (row == nullptr) continue;
    worn.insert(medal.item_id);
    if (row->medal_skill_id != 0 &&
        std::find(actor->medal_skill_ids.begin(), actor->medal_skill_ids.end(),
                  row->medal_skill_id) == actor->medal_skill_ids.end()) {
      actor->medal_skill_ids.push_back(row->medal_skill_id);
    }
  }
  if (worn.empty()) return;
  for (const MedalCombinationProto& combo : catalog.medal_combinations()) {
    bool active = !combo.medal_skill_ids.empty();
    for (uint16_t required : combo.medal_skill_ids) {
      if (worn.find(required) == worn.end()) {
        active = false;
        break;
      }
    }
    if (active) actor->medal_combination_ids.push_back(combo.id);
  }
}

// M46i: attach one active roletalent point per tree. A point row already
// carries the cumulative effect for its level (11001 +1, 11002 +2, ...), so only
// the frontier row selected by `now_active` contributes; summing all earlier
// rows would double-count the tree.
void AttachTalentLoadout(const Catalog& catalog, const Role& role,
                         BattleActor* actor) {
  actor->trainer_special_id = role.trainer_special_id;
  if (role.talents.empty()) return;
  for (const auto& [talent_id, state] : role.talents) {
    if (state.now_active == 0) continue;
    const TalentProto* talent = catalog.FindTalent(talent_id);
    if (talent == nullptr || talent->point_ids.empty()) continue;
    const size_t frontier =
        std::min<size_t>(state.now_active, talent->point_ids.size());
    actor->talent_point_ids.push_back(talent->point_ids[frontier - 1]);
  }
}

BattleTeam MakePlayerTeam(const Catalog& catalog, const Role& role) {
  BattleTeam team;
  team.camp = 0;
  for (size_t slot = 0; slot < Role::kFormationSlots; ++slot) {
    if (team.count >= kMaxBattleTeamSize) break;
    const int64_t ger_id = role.formation[slot];
    if (ger_id == 0) continue;
    const Ger* ger = role.FindGer(ger_id);
    if (ger == nullptr) continue;
    const GerProto* proto = catalog.FindGer(ger->type_id);
    if (proto == nullptr) continue;
    BattleActor actor = MakePlayerActor(catalog, role, *proto, ger->level,
                                        ger->intelligence_lv);
    actor.uid = 0;
    actor.camp = 0;
    actor.slot = static_cast<int8_t>(slot + 1);
    AttachMedalLoadout(catalog, role, *ger, &actor);
    AttachTalentLoadout(catalog, role, &actor);
    team.Add(actor);
  }
  // Keep a legacy roster-only role (or one whose fielded spirit was consumed)
  // fighting with its first spirit instead of sending an empty team.
  if (team.count == 0 && !role.gers.empty()) {
    const Ger& ger = role.gers.front();
    if (const GerProto* proto = catalog.FindGer(ger.type_id)) {
      BattleActor actor = MakePlayerActor(catalog, role, *proto, ger.level,
                                          ger.intelligence_lv);
      actor.uid = 0;
      actor.camp = 0;
      actor.slot = 1;
      AttachMedalLoadout(catalog, role, ger, &actor);
      AttachTalentLoadout(catalog, role, &actor);
      team.Add(actor);
    }
  }
  return team;
}

// Build the opponent's full team for a friendly duel (free fight). The edge
// role is another persisted role whose formation and loadouts are attached by
// MakePlayerTeam; mirror it onto camp 1 while preserving the formation slot's
// front/back magnitude so talent passives keep working for the defender.
BattleTeam MakeFreeFightEnemyTeam(const Catalog& catalog, const Role& role) {
  const BattleTeam source = MakePlayerTeam(catalog, role);
  BattleTeam team;
  team.camp = 1;
  for (size_t i = 0; i < source.count; ++i) {
    BattleActor actor = source.members[i];
    actor.uid = 0;
    actor.camp = 1;
    const int magnitude = actor.slot < 0 ? -static_cast<int>(actor.slot)
                                         : static_cast<int>(actor.slot);
    actor.slot = static_cast<int8_t>(-std::max(1, magnitude));
    team.Add(actor);
  }
  return team;
}

BattleTeam MakeRivalTeam(const Catalog& catalog,
                         const std::vector<std::pair<uint32_t, uint16_t>>& gers) {
  BattleTeam team;
  team.camp = 1;
  for (const auto& [type_id, level] : gers) {
    if (team.count >= kMaxBattleTeamSize) break;
    BattleActor actor = MakeEnemy(catalog, type_id, level == 0 ? 1 : level);
    actor.uid = 0;
    actor.slot = 0;
    actor.camp = 1;
    team.Add(actor);
  }
  return team;
}

BattleTeam MakeEnemyTeam(const BattleActor& enemy) {
  BattleTeam team;
  team.camp = 1;
  BattleActor actor = enemy;
  actor.uid = 0;
  actor.slot = 0;
  actor.camp = 1;
  team.Add(actor);
  return team;
}

// Use the 6v6 replay writer only when the fight actually has more than the
// legacy two units; a single player + single enemy keeps byte-identical 1v1
// output (and every existing slice assertion).  Enabled by default after the
// M46b-4 device regression; set PKQ_TEAM_BATTLE=0 to opt back into the legacy
// 1v1 writer for an otherwise multi-unit fight.
bool TeamBattleEnabled() {
  const char* raw = std::getenv("PKQ_TEAM_BATTLE");
  return raw == nullptr || raw[0] == '\0' || std::string(raw) != "0";
}

bool UseTeamBattle(const BattleTeam& player, const BattleTeam& enemy) {
  return TeamBattleEnabled() && player.count + enemy.count > 2;
}

void WriteTeamStructDatas(SerBuffer* out, const BattleTeam& player,
                          const BattleTeam& enemy, const BattleResult& result) {
  const TeamReplayFrame frame = BuildTeamReplay(player, enemy, result);
  WriteTeamReplay(out, frame);
}

// Persist one arena battle's structDatas for the 0x2A37 list / 0x2A39 replay.
// Reports are a global feed in this single-player world: there is no official
// top-8 bracket model, so every arena fight (NPC or real rival) is appended and
// the repository keeps the newest kArenaReplayHistory rows.
void StoreArenaReplay(Repository* repository, int64_t role_id,
                      const std::string& winner_name,
                      const std::string& loser_name, uint16_t winner_rank,
                      uint32_t created_at, const std::vector<uint8_t>& replay) {
  if (repository == nullptr || replay.empty()) return;
  const uint64_t uid = repository->AppendArenaReplay(
      role_id, winner_name, loser_name, winner_rank, created_at, replay);
  if (uid == 0) {
    std::printf("[world] failed to store arena replay for role=%lld\n",
                static_cast<long long>(role_id));
  }
}

// One xml/task row's state for one role, as `sc_task_get_info` (0x4E88) sends it
// and as the 任务 panel's cells read it (PM_TaskServerData +0x1c status / +0x20
// value).
//
// Only claims are persisted, so everything else is derived here: a claimed task
// stays at 2 forever, and an unclaimed one is 1 as soon as its single condition
// is met. Every row in this build carries exactly one `<condition>`, so there is
// no need to fold a list; unknown condition types stay at 0 progress instead of
// counting as met (that would let the 领取 button pay out for anything).
// Total units of one `xml/item` id in the bag. Role keeps at most one stack per
// id (AddItem/ConsumeItem fold on item_id), but summing is cheap and immune to a
// future split.
uint32_t ItemTotal(const Role& role, uint32_t item_id) {
  uint32_t total = 0;
  for (const ItemStack& stack : role.items) {
    if (stack.item_id == item_id) total += stack.count;
  }
  return total;
}

// --- 图鉴收藏 (M17) ---------------------------------------------------------
// `p_ger_manual_unit.gerManual` is a form bitmask: bit (shapecount - 1) = that
// 形态 is collected (xml/description/pokedex gives one row per form, 3 for the
// 2-6 star spirits and 4 for the 7-star ones). This server does not model
// 转生, so a role only ever owns the base form, i.e. bit 0.
constexpr uint8_t kPokedexBaseForm = 1;

uint8_t PokedexFormMask(const Role& role, uint16_t ger_id) {
  for (const Ger& ger : role.gers) {
    if (ger.type_id == ger_id) return kPokedexBaseForm;
  }
  return 0;
}

// Collected 形态 of one scope: `area` 1..5 one tab, 0 all tabs. Every spirit has
// exactly one base form and one 闪光 form in xml/description/pokedex (the
// `gerlight` column), and this server owns at most the base form of a spirit, so
// the count is "distinct spirit type ids of that scope the role owns". `light`
// counts the 闪光 type ids instead (general.islight = 1), which stay at 0 here
// because nothing in this build hands out a 闪光 spirit.
uint32_t PokedexCollected(const Role& role, const Catalog& catalog, uint8_t area, bool light) {
  std::unordered_set<uint16_t> counted;
  for (const Ger& ger : role.gers) {
    if (ger.type_id == 0 || ger.type_id > 0xFFFF) continue;
    const auto type_id = static_cast<uint16_t>(ger.type_id);
    const uint8_t tab = light ? catalog.PokedexAreaOfLight(type_id)
                              : catalog.PokedexAreaOfGer(type_id);
    if (tab == 0 || (area != 0 && tab != area)) continue;
    counted.insert(type_id);
  }
  return static_cast<uint32_t>(counted.size());
}

// What one box asks for: the number of spirits on its tab (104 for the shared
// box). This is this server's model, not a table column: the client's own
// denominators are the 346 pokedex *rows* (manager+0x70) and, per tab,
// manager+0x48+4*tab, which no parser ever writes (M17_POKEDEX.md §2.6).
uint32_t PokedexBoxNeed(const Catalog& catalog, uint8_t area) {
  if (area == 0) return static_cast<uint32_t>(catalog.PokedexAllGers().size());
  return static_cast<uint32_t>(catalog.PokedexGersOfArea(area).size());
}

// One box row as p_collect_unit: `taskID` = xml/pokedex_reward id, `finish` =
// collected 形态, `state` = 0/1/2, `type` = 1 normal / 2 闪光, `tag` = the tab (0
// for the two shared boxes).
struct PokedexBox {
  uint32_t id = 0;
  uint8_t type = kPokedexBoxNormal;
  uint8_t tag = 0;
  uint32_t finish = 0;
  uint32_t need = 0;
  uint8_t state = kPokedexBoxOpen;
};

PokedexBox PokedexBoxOf(const Role* role, const Catalog& catalog, uint8_t area, bool light) {
  PokedexBox box;
  box.id = (light ? kPokedexBoxLightBase : kPokedexBoxAreaBase) + area;
  box.type = light ? kPokedexBoxLight : kPokedexBoxNormal;
  box.tag = area;
  box.finish = role == nullptr ? 0 : PokedexCollected(*role, catalog, area, light);
  box.need = PokedexBoxNeed(catalog, area);
  if (role != nullptr && role->PokedexBoxClaimed(box.id)) {
    box.state = kPokedexBoxClaimed;
  } else if (box.need != 0 && box.finish >= box.need) {
    box.state = kPokedexBoxClaimable;
  }
  return box;
}

void WriteCollectUnit(SerBuffer* out, const PokedexBox& box) {
  out->WriteU32(box.id);     // taskID
  out->WriteU32(box.finish);  // finish
  out->WriteU8(box.state);    // state
  out->WriteU8(box.type);     // type
  out->WriteU8(box.tag);      // tag
}

// --- 膜拜钻石兽 (404) collection helpers --------------------------------------
// Condition 801 asks for `value` spirits of `target` star; condition 802 asks
// for `value` pieces of 0-rank spirit equipment (types 50..55) of that star.
// "0 阶" is ItemProto::sub_star, the refinement rank on xml/item/item.
constexpr uint32_t kWorshipEquipTypeFirst = 50;
constexpr uint32_t kWorshipEquipTypeLast = 55;

uint32_t CountWorCollectGers(const Role& role, const Catalog& catalog, uint8_t star) {
  uint32_t count = 0;
  for (const Ger& ger : role.gers) {
    if (ger.type_id > 0xFFFF) continue;
    const GerProto* proto = catalog.FindGer(static_cast<uint16_t>(ger.type_id));
    if (proto != nullptr && proto->star == star) ++count;
  }
  return count;
}

uint32_t CountWorCollectEquips(const Role& role, const Catalog& catalog, uint8_t star) {
  uint32_t count = 0;
  for (const ItemStack& stack : role.items) {
    const ItemProto* proto = catalog.FindItem(stack.item_id);
    if (proto == nullptr || proto->star != star || proto->sub_star != 0) continue;
    if (proto->type < kWorshipEquipTypeFirst || proto->type > kWorshipEquipTypeLast) {
      continue;
    }
    count += stack.count;
  }
  return count;
}

// Removes `count` matching spirits; returns their uids for 0x28be. The caller
// has already checked the count, so a shortfall is only possible if the catalog
// changed between the two passes.
bool ConsumeWorCollectGers(Role& role, const Catalog& catalog, uint8_t star,
                           uint32_t count, std::vector<uint64_t>* removed) {
  for (size_t i = 0; i < role.gers.size() && count > 0;) {
    Ger& ger = role.gers[i];
    const GerProto* proto = ger.type_id <= 0xFFFF
                                ? catalog.FindGer(static_cast<uint16_t>(ger.type_id))
                                : nullptr;
    if (proto == nullptr || proto->star != star) {
      ++i;
      continue;
    }
    removed->push_back(static_cast<uint64_t>(ger.id));
    role.gers.erase(role.gers.begin() + static_cast<std::ptrdiff_t>(i));
    --count;
  }
  return count == 0;
}

bool ConsumeWorCollectEquips(Role& role, const Catalog& catalog, uint8_t star,
                             uint32_t count, std::vector<uint32_t>* changed) {
  for (size_t i = 0; i < role.items.size() && count > 0;) {
    ItemStack& stack = role.items[i];
    const ItemProto* proto = catalog.FindItem(stack.item_id);
    const bool match =
        proto != nullptr && proto->star == star && proto->sub_star == 0 &&
        proto->type >= kWorshipEquipTypeFirst && proto->type <= kWorshipEquipTypeLast;
    if (!match) {
      ++i;
      continue;
    }
    const uint32_t take = std::min(count, stack.count);
    stack.count -= take;
    count -= take;
    changed->push_back(stack.item_id);
    if (stack.count == 0) {
      if (role.item_enchants.erase(stack.item_id) != 0) {
        role.item_enchants_dirty = true;
      }
      if (role.item_up_stars.erase(stack.item_id) != 0) {
        role.item_up_stars_dirty = true;
      }
      if (role.item_ranks.erase(stack.item_id) != 0) {
        role.item_ranks_dirty = true;
      }
      if (role.item_legends.erase(stack.item_id) != 0) {
        role.item_legends_dirty = true;
      }
      role.items.erase(role.items.begin() + static_cast<std::ptrdiff_t>(i));
    } else {
      ++i;
    }
  }
  return count == 0;
}

uint32_t PickWorTask(const Role& role, const Catalog& catalog, uint32_t today,
                     uint32_t* next_seq) {
  const std::vector<uint32_t>& ids = catalog.TaskIdsOfType(kTaskTypeWor);
  if (ids.empty()) return 0;
  const size_t start = static_cast<size_t>(role.worship_seq) % ids.size();
  for (size_t offset = 0; offset < ids.size(); ++offset) {
    const uint32_t id = ids[(start + offset) % ids.size()];
    const TaskProto* task = catalog.FindTask(id);
    if (task == nullptr || task->conditions.empty()) continue;
    const auto claimed = role.task_claims.find(id);
    if (claimed != role.task_claims.end() && claimed->second.status != 0 &&
        claimed->second.day == today) {
      continue;
    }
    const TaskConditionProto& condition = task->conditions.front();
    bool eligible = false;
    switch (condition.type) {
      case kTaskConditionWorGift:
        eligible = true;
        break;
      case kTaskConditionWorCollectGer:
        eligible = CountWorCollectGers(role, catalog,
                                       static_cast<uint8_t>(condition.target)) >=
                   condition.value;
        break;
      case kTaskConditionWorCollectEquip:
        eligible = CountWorCollectEquips(role, catalog,
                                         static_cast<uint8_t>(condition.target)) >=
                   condition.value;
        break;
      case kTaskConditionWorFight:
        eligible = true;
        break;
      default:
        break;
    }
    if (!eligible) continue;
    *next_seq = role.worship_seq + static_cast<uint32_t>(offset) + 1;
    return id;
  }
  return 0;
}

// The guild's worship day rolls over on the first query after midnight; the
// caller persists the guild when this returns true.
bool ResetGuildWorshipDay(Guild& guild, uint32_t today) {
  if (guild.worship_day == today) return false;
  guild.worship_day = today;
  guild.worship_times = 0;
  guild.worship_reward = 0;
  return true;
}

uint64_t FightPowerOf(const Catalog& catalog, const Role& role);

TaskState EvaluateTask(const Role& role, const Catalog& catalog, const TaskProto& task,
                       uint32_t today, uint32_t nanm_rank = 0) {
  const auto claimed = role.task_claims.find(task.id);
  // A claimed row stays claimed unless it is a daily task of an earlier day
  // (schema v23). Daily rows are the only ones that reset, and their counters are
  // per-day anyway, so re-deriving the status is enough.
  const bool resets_daily =
      task.type == kTaskTypeDaily || task.type == kTaskTypeWor;
  if (claimed != role.task_claims.end() && claimed->second.status != 0 &&
      (!resets_daily || claimed->second.day == today)) {
    return TaskState{claimed->second.status, claimed->second.value};
  }
  if (task.conditions.empty()) return TaskState{};
  const TaskConditionProto& condition = task.conditions.front();
  // The condition's `value` is the amount it wants; the cell prints
  // `value / condition.value`, so the progress is capped at the target.
  switch (condition.type) {
    case kTaskConditionLevel: {
      const uint32_t level = role.level;
      const uint32_t progress = std::min(level, condition.value);
      const bool met = level >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress, progress};
    }
    case kTaskConditionChapter: {
      // 104 = 通关整章 (`target` is a chapter id, 1001-1100; the 100 rows are
      // named 战无不胜N and say 通关第N章 in the description). ChapterCompleted
      // already answers "every dungeon of this chapter has stars", which is
      // exactly the 3-star-free clear the task means.
      const StageProto* chapter = catalog.FindStage(condition.target);
      const bool met =
          chapter != nullptr && ChapterCompleted(&role, catalog, *chapter);
      return TaskState{met ? kTaskClaimable : kTaskInProgress, met ? 1u : 0u};
    }
    case kTaskConditionActivity: {
      // 2222 = 活跃度达到 N: the bag stack of 20038, which is also the number the
      // panel's 活跃值 bar prints.
      const uint32_t activity = ItemTotal(role, kActivityItemId);
      const bool met = activity >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(activity, condition.value)};
    }
    case kTaskConditionArenaFight: {
      // 2011 = 在竞技场中挑战 N 位对手: today's arena row (arena_daily.used).
      const uint32_t fights = role.ArenaFightsUsed(today);
      const bool met = fights >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(fights, condition.value)};
    }
    case kTaskConditionBuyEnergy: {
      // 131 = 购买 N 次体力: today's refill purchases (kDailyBuyEnergy).
      const uint32_t buys = role.DailyCounterValue(today, kDailyBuyEnergy);
      const bool met = buys >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(buys, condition.value)};
    }
    case kTaskConditionSpendDiamond: {
      // 145 = 消耗 N 钻: diamonds spent today on anything (kDailySpendDiamond).
      const uint32_t spent = role.DailyCounterValue(today, kDailySpendDiamond);
      const bool met = spent >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(spent, condition.value)};
    }
    case kTaskConditionCoinBuy: {
      // 2012 = 招财 N 次: today's role_daily counter (kDailyCoinBuy).
      const uint32_t buys = role.DailyCounterValue(today, kDailyCoinBuy);
      const bool met = buys >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(buys, condition.value)};
    }
    case kTaskConditionActivityEnergy: {
      // 130 = 在活动中心领取 N 次体力: today's claimed meal slots.
      const uint32_t claims = role.DailyCounterValue(today, kDailyEnergyGetCount);
      const bool met = claims >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(claims, condition.value)};
    }
    case kTaskConditionWorship: {
      // 125 = 每日膜拜一次精灵王: today's successful family worships.
      const uint32_t times = role.DailyCounterValue(today, kDailyWorship);
      const bool met = times >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(times, condition.value)};
    }
    case kTaskConditionFriendSend: {
      // 3009 = 向 N 位好友赠送体力: today's successful sends (key 6), shared
      // with the friend-energy list's 今日已送 count.
      const uint32_t sent = role.DailyCounterValue(today, kDailyFriendSend);
      const bool met = sent >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(sent, condition.value)};
    }
    case kTaskConditionHomePlant: {
      // 600 = 在家园进行 1 次种植: successful homestead seedings today (key 27).
      const uint32_t planted = role.DailyCounterValue(today, kDailyHomePlant);
      const bool met = planted >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(planted, condition.value)};
    }
    case kTaskConditionHomeBossAttack: {
      // 601 = 挑战 1 次家园首领: every status-1 cs_homeboss_attack bumps key 28.
      const uint32_t attacked = role.DailyCounterValue(today, kDailyHomeBossAttack);
      const bool met = attacked >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(attacked, condition.value)};
    }
    case kTaskConditionKarosJoin: {
      // 900 = 成功参与卡洛斯 1 次: successful cs_carlos_sign bumps key 29.
      const uint32_t joined = role.DailyCounterValue(today, kDailyKarosJoin);
      const bool met = joined >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(joined, condition.value)};
    }
    case kTaskConditionDragonRelicJoin: {
      // 902 = 成功参与巨龙遗迹 1 次: successful cs_carlos_relic_sign bumps key 30.
      const uint32_t joined = role.DailyCounterValue(today, kDailyDragonRelicJoin);
      const bool met = joined >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(joined, condition.value)};
    }
    case kTaskConditionWorGift: {
      // 800 = 膜拜赠礼: only the active type-6 task is claimable; the worship
      // command assigns one row per successful worship.
      if (task.type != kTaskTypeWor || role.worship_task_id != task.id) {
        return TaskState{};
      }
      return TaskState{kTaskClaimable, 1};
    }
    case kTaskConditionWorCollectGer: {
      if (task.type != kTaskTypeWor || role.worship_task_id != task.id) {
        return TaskState{};
      }
      const uint32_t have = CountWorCollectGers(
          role, catalog, static_cast<uint8_t>(condition.target));
      const bool met = have >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(have, condition.value)};
    }
    case kTaskConditionWorCollectEquip: {
      if (task.type != kTaskTypeWor || role.worship_task_id != task.id) {
        return TaskState{};
      }
      const uint32_t have = CountWorCollectEquips(
          role, catalog, static_cast<uint8_t>(condition.target));
      const bool met = have >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(have, condition.value)};
    }
    case kTaskConditionWorFight: {
      if (task.type != kTaskTypeWor || role.worship_task_id != task.id) {
        return TaskState{};
      }
      const bool done = role.worship_task_fought != 0;
      return TaskState{done ? kTaskClaimable : kTaskInProgress, done ? 1u : 0u};
    }
    case kTaskConditionNanmNoon:
    case kTaskConditionNanmNight: {
      // 3004/3003 = 挑战一次世界首领 inside the row's window. OnNanmFight already
      // decided whether the challenge fell inside it and bumped the matching
      // counter, so the row only has to read that counter back today.
      const uint32_t key = condition.type == kTaskConditionNanmNoon ? kDailyNanmNoon
                                                                    : kDailyNanmNight;
      const uint32_t fights = role.DailyCounterValue(today, key);
      const bool met = fights >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(fights, condition.value)};
    }
    case kTaskConditionFightPower: {
      // 2001 = 战斗力达到 N (xml/task 20031..20039, 5k .. 10亿). The power the
      // client shows and the arena ladder advertises is FightPowerOf, the same
      // number pushed by sc_role_info and sc_pvp_get_list.
      const uint64_t power = FightPowerOf(catalog, role);
      const bool met = power >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       static_cast<uint32_t>(std::min<uint64_t>(power, condition.value))};
    }
    case kTaskConditionArenaRank: {
      // 2002 = 竞技场名次达到 N (xml/task 20059..20067, 2000 down to 1). The
      // ladder starts at 2000; pvp_best_rank only improves, so a later loss never
      // takes a claimable row back.
      const uint32_t rank = role.pvp_best_rank;
      const bool met = rank != 0 && rank <= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       met ? condition.value : 0u};
    }
    case kTaskConditionFieldedGers: {
      // 2005 = 同时出战 N 只精灵 (xml/task 20040..20043, 3..6). The real
      // formation slots drive the count now that cs_ger_standup/unload exist.
      const uint32_t fielded = static_cast<uint32_t>(FieldedGerCount(role));
      const bool met = fielded >= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       std::min(fielded, condition.value)};
    }
    case kTaskConditionNanmNoonRank:
    case kTaskConditionNanmNightRank: {
      // 2202/2203 = 午间/晚间世界首领伤害前 N (xml/task 20165..20178). Both
      // 3004-style presence and the ranking are required: a fight in today's
      // window bumped the window counter, and NanmRankOfRole orders by the
      // season's accumulated damage (0 before the first hit).
      const uint32_t key = condition.type == kTaskConditionNanmNoonRank
                               ? kDailyNanmNoon
                               : kDailyNanmNight;
      const uint32_t fights = role.DailyCounterValue(today, key);
      const bool met = fights >= 1 && nanm_rank != 0 && nanm_rank <= condition.value;
      return TaskState{met ? kTaskClaimable : kTaskInProgress,
                       met ? condition.value : 0u};
    }
    case kTaskConditionPerfectRefine:
    case kTaskConditionPartnerCount:
    case kTaskConditionGerTurn1:
    case kTaskConditionGerTurn2:
    case kTaskConditionVipLevel:
    case kTaskConditionGerTurn3:
      // 409 完美精炼 / 2201 小伙伴 / 2207·2208·2225 精灵转生 / 2224 VIP: the
      // server has no refine, partner, per-spirit rebirth or recharge/VIP state,
      // so these rows stay at 0 progress instead of faking a condition.
      return TaskState{};
    default:
      return TaskState{};
  }
}

// --- 成长主线任务 (M16 slice 6, xml/maintasks) -------------------------------
// PM_GrowMainTask only stores desc, funtype/funtype1 (the Go button's
// changePageID/smallChangePageID, not a condition), value and the rewards, so
// each of the 331 rows is classified by its `desc` text. `value` is the target
// the card prints as finish/value: numeric rows fill up to it (战斗力, 上阵只数,
// 建筑等级) while the binary rows are 0 or value (= 1). The MVP cannot observe
// 精灵进化 +N / 一转 / 二转 / 装备强化 / 装备精炼, so those rows stay at 0
// progress (state 0) instead of claiming a condition the server cannot check.
struct MainTaskProgress {
  uint64_t finish = 0;
  bool done = false;
};

uint64_t NumberAfter(const std::string& text, size_t from) {
  while (from < text.size() && !std::isdigit(static_cast<unsigned char>(text[from]))) ++from;
  uint64_t value = 0;
  while (from < text.size() && std::isdigit(static_cast<unsigned char>(text[from]))) {
    value = value * 10 + static_cast<uint64_t>(text[from] - '0');
    ++from;
  }
  return value;
}

const StageProto* FindChapterByPageNumber(const Catalog& catalog, uint16_t page,
                                          uint32_t number) {
  for (const StageProto& stage : catalog.stages()) {
    if (stage.page == page && stage.number == number) return &stage;
  }
  return nullptr;
}

const MainTaskProto* FirstUnclaimedMainTask(const Catalog& catalog, const Role& role) {
  for (const MainTaskProto& task : catalog.main_tasks()) {
    if (role.maintask_claims.count(task.id) == 0) return &task;
  }
  return nullptr;
}

MainTaskProgress EvaluateMainTask(const Role& role, const Catalog& catalog,
                                  const MainTaskProto& task) {
  const uint64_t target = task.value == 0 ? 1 : task.value;
  const auto binary = [target](bool done) {
    return MainTaskProgress{done ? target : 0, done};
  };
  const std::string& d = task.desc;
  if (d.find("训练师完成转生") != std::string::npos) {
    return binary(role.role_rank > 0);
  }
  if (const size_t at = d.find("训练师等级达到"); at != std::string::npos) {
    const uint64_t want = NumberAfter(d, at);
    return binary(want != 0 && role.level >= want);
  }
  if (const size_t at = d.find("通过转生后普通关卡第"); at != std::string::npos) {
    // chapterlist3 (page 4) numbers its 90 rows 101..190 while the in-game name
    // says 第1章..第90章, so 转生后第N章 is the page-4 row with number 100+N.
    const uint32_t number = static_cast<uint32_t>(NumberAfter(d, at));
    const StageProto* chapter = FindChapterByPageNumber(catalog, 4, 100 + number);
    return binary(chapter != nullptr && ChapterCompleted(&role, catalog, *chapter));
  }
  if (const size_t at = d.find("通过普通关卡第"); at != std::string::npos) {
    const uint32_t number = static_cast<uint32_t>(NumberAfter(d, at));
    const StageProto* chapter = FindChapterByPageNumber(catalog, 1, number);
    return binary(chapter != nullptr && ChapterCompleted(&role, catalog, *chapter));
  }
  if (d.find("上阵") != std::string::npos && d.find("精灵") != std::string::npos) {
    if (d.find('+') != std::string::npos || d.find("转") != std::string::npos) {
      return MainTaskProgress{};
    }
    if (const size_t at = d.find("将一只上阵精灵升到"); at != std::string::npos) {
      const uint64_t want = NumberAfter(d, at);
      const Ger* ger = FirstFieldedGer(role);
      const bool done = ger != nullptr && ger->level >= want;
      return binary(done);
    }
    // 上阵N只精灵: count the real formation slots.
    const uint64_t fielded = FieldedGerCount(role);
    return MainTaskProgress{std::min(fielded, target), fielded >= target};
  }
  if (d.find("将上阵精灵穿戴的一件装备") != std::string::npos) {
    return MainTaskProgress{};  // 强化/精炼 not modelled
  }
  if (d.find("战斗力达到") != std::string::npos) {
    const uint64_t power = FightPowerOf(catalog, role);
    return MainTaskProgress{std::min(power, target), power >= target};
  }
  if (task.funtype == 804) {
    // funtype1 = local build type * 10 (8040 = 行政大厅 804, 1030 = 合成炉 103).
    const uint32_t local = task.funtype1 / 10;
    for (uint32_t server_type = 1; server_type < 9; ++server_type) {
      if (kHomeBuildLocalType[server_type] != local) continue;
      const uint64_t level = role.homeland_builds[server_type];
      return MainTaskProgress{std::min(level, target), level >= target};
    }
    return MainTaskProgress{};
  }
  return MainTaskProgress{};
}

// PROBE (M16_TASK.md §6): `PKQ_TASK_PROBE=cycle` reports `taskId % 5` as the
// status of every task instead of the real one, so all five status values can be
// compared side by side on one screen and the one that renders a working 领取
// button can be tapped. `PKQ_TASK_PROBE=lite` does the same but sends only the
// seven tasks this role can actually claim (20001 + 20085..20090), because the
// client sorts the list by status and 205 rows would need a lot of scrolling.
// Without the env var this is a no-op.
const char* TaskProbe() {
  const char* probe = std::getenv("PKQ_TASK_PROBE");
  if (probe == nullptr) return nullptr;
  const std::string value(probe);
  return value == "cycle" || value == "lite" ? probe : nullptr;
}

uint8_t ProbedStatus(uint32_t task_id, uint8_t status) {
  if (TaskProbe() == nullptr) return status;
  return static_cast<uint8_t>(task_id % 5);
}

bool TaskProbeLite(uint8_t type, uint32_t task_id) {
  const char* probe = TaskProbe();
  if (probe == nullptr || std::string(probe) != "lite") return false;
  if (type != 3) return true;  // only the achievement list is trimmed
  return !(task_id == 20001 || (task_id >= 20085 && task_id <= 20090));
}

}  // namespace

World::World(const Catalog* catalog, Repository* repository)
    : catalog_(catalog), repository_(repository), skill_catalog_(catalog) {
  RegisterGeneratedCommands(&generated_);
  std::printf("[world] %zu generated command stubs registered\n", generated_.size());
  LoadNanmState();
}

World::~World() { Stop(); }

void World::LoadNanmState() {
  // Restoring the leaderboard here keeps the report populated across restarts
  // and makes the claim flag survive them: without it a restart paid out the
  // world-boss reward again.
  size_t loaded = 0;
  for (const Repository::WorldBossEntry& row : repository_->LoadWorldBoss()) {
    NanmRankEntry& entry = nanm_ranks_[row.role_id];
    entry.name = row.name;
    entry.damage = row.damage;
    entry.claimed = row.claimed;
    ++loaded;
  }
  if (loaded != 0) {
    std::printf("[world] restored %zu world-boss entries\n", loaded);
  }

  const Repository::WorldBossSeason season = repository_->LoadWorldBossSeason();
  nanm_end_time_ = season.end_time;
  nanm_last_hitter_ = season.last_hitter_role_id;
  if (season.boss_type != 0) {
    // A brand-new file returns the struct defaults, which equal the constants.
    nanm_boss_type_ = season.boss_type;
    nanm_boss_level_ = season.boss_level;
    nanm_max_hp_ = season.max_hp;  // 0 = derive, see NanmMaxHp()
    nanm_duration_ = season.duration == 0 ? kNanmDurationSec : season.duration;
    nanm_reward_gold_ = season.reward_gold;
  }
  // A missing row means this database has never run a season: keep whatever the
  // leaderboard already holds and start the clock now. A row whose end_time has
  // passed means the season ended while the server was down.
  const bool force_roll = std::getenv("PKQ_NANM_RESET") != nullptr;
  RollNanmSeasonIfDue(/*force=*/force_roll);
  SaveNanmSeason();
}

void World::SaveNanmSeason() {
  Repository::WorldBossSeason season;
  season.end_time = nanm_end_time_;
  season.last_hitter_role_id = nanm_last_hitter_;
  season.boss_type = nanm_boss_type_;
  season.boss_level = nanm_boss_level_;
  season.max_hp = nanm_max_hp_;
  season.duration = nanm_duration_;
  season.reward_gold = nanm_reward_gold_;
  repository_->SaveWorldBossSeason(season);
}

uint64_t World::NanmMaxHp() const {
  if (nanm_max_hp_ != 0) return nanm_max_hp_;
  if (const GerProto* boss = catalog_->FindGer(nanm_boss_type_)) {
    return static_cast<uint64_t>(ScaleStat(boss->hp, nanm_boss_level_)) *
           kNanmBossHpScale;
  }
  return kNanmBossMaxHpFallback;
}

uint64_t World::NanmTakenDamage() const {
  uint64_t total = 0;
  for (const auto& [id, entry] : nanm_ranks_) {
    (void)id;
    total += entry.damage;
  }
  const uint64_t pool = NanmMaxHp();
  return total > pool ? pool : total;
}

void World::PushNanmDamageState(SessionState* session) {
  if (session == nullptr || session->role_id == 0) return;
  const auto self = nanm_ranks_.find(session->role_id);
  const uint64_t own = self == nanm_ranks_.end() ? 0 : self->second.damage;
  const uint64_t taken = NanmTakenDamage();
  SerBuffer init;
  init.WriteU64(taken);  // +0x50: HP bar, shared across roles
  init.WriteU64(own);    // +0x58: 累计伤害 for this role
  init.WriteU32(0);      // +0x60: unnamed u16 pair
  init.WriteU32(0);      // +0x64: boss alive, same flag as sc_nanm_fight
  QueuePush(session->id, kScNanmInitState, init.raw());

  // 0x3084 has two subscribers: TK_EventManager::sc_nanm_hp_sync (0x1c6a2b8)
  // reads one u64 and stores it at +0x50, and TK_NodeNanMan::sc_nanm_hp_sync
  // (0x1de6ac0) then re-renders the label and bar without touching the buffer.
  // So the frame must carry the u64 - an empty payload makes the EventManager
  // read fail and store a stale stack pointer, which renders as nonsense.
  SerBuffer hp;
  hp.WriteU64(taken);
  QueuePush(session->id, 0x3084, hp.raw());
}

void World::RollNanmSeasonIfDue(bool force) {
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  if (!force && nanm_end_time_ != 0 && now < nanm_end_time_) return;
  // The reward, the ranking and the claim flags all belong to one season, so
  // rolling over has to clear all three before the next one starts.
  if (nanm_end_time_ != 0 && !nanm_ranks_.empty()) {
    // Whatever is still in the board is about to be deleted, so a chest nobody
    // opened has to leave as a mail first (see SettleNanmSeasonBoard).
    SettleNanmSeasonBoard();
    repository_->ResetWorldBoss();
    nanm_ranks_.clear();
    // The 勇气鼓舞 percent was bought for this boss, so it dies with the board
    // (the role rows are cleared in one statement; the loaded copies below).
    repository_->ResetNanmBuffs();
    for (auto& [id, role] : roles_) {
      (void)id;
      role->nanm_buff_percent = 0;
    }
    std::printf("[world] world-boss season ended, board reset\n");
  }
  nanm_end_time_ = now + nanm_duration_;
  nanm_last_hitter_ = 0;
  // Persist the new deadline here and not only in the startup path: the tick
  // rolls a season too (every kTicksPerAutosave), and a row left holding the
  // expired end_time made the next startup roll the season a *second* time -
  // which silently cleared the fresh board and the 勇气鼓舞 percent again.
  SaveNanmSeason();
}

void World::SettleNanmSeasonBoard() {
  if (nanm_ranks_.empty()) return;
  // Rank by damage (ties by role id, so the mail text is stable across restarts)
  // and mail every chest that is still unclaimed. Roles are paid by id: the
  // settlement runs at season rollover, when the owner is usually offline.
  std::vector<std::pair<int64_t, const NanmRankEntry*>> ranked;
  ranked.reserve(nanm_ranks_.size());
  for (const auto& [role_id, entry] : nanm_ranks_) ranked.emplace_back(role_id, &entry);
  std::sort(ranked.begin(), ranked.end(),
            [](const std::pair<int64_t, const NanmRankEntry*>& lhs,
               const std::pair<int64_t, const NanmRankEntry*>& rhs) {
              if (lhs.second->damage != rhs.second->damage) {
                return lhs.second->damage > rhs.second->damage;
              }
              return lhs.first < rhs.first;
            });
  uint32_t rank = 0;
  size_t mailed = 0;
  for (const auto& [role_id, entry] : ranked) {
    ++rank;
    if (entry->damage == 0 || entry->claimed) continue;  // nothing earned / already paid
    Mail mail;
    mail.content = "世界首领赛季结束：第 " + std::to_string(rank) + " 名，累计伤害 " +
                   std::to_string(entry->damage) + "。未领取的宝箱奖励 " +
                   std::to_string(nanm_reward_gold_) + " 金币已存入邮箱。";
    mail.items.push_back(ItemStack{kGoldItemId, static_cast<uint32_t>(nanm_reward_gold_)});
    DeliverMail(role_id, std::move(mail), "nanm-season");
    ++mailed;
  }
  std::printf("[world] world-boss season settlement mailed %zu of %zu participants\n", mailed,
              ranked.size());
}

void World::DeliverMail(int64_t role_id, Mail mail, const char* source) {
  if (role_id == 0) return;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  // Defaults a producer may leave out: the system mailbox, no xml/email_system
  // template (tid 0 makes the client render its own 系统信息 title plus our
  // content verbatim), and the same 30-day validity the demo mail uses.
  if (mail.box == 0) mail.box = 1;
  if (mail.send_time == 0) mail.send_time = now;
  if (mail.expire_time == 0) mail.expire_time = now + kMailExpireSeconds;
  const size_t items = mail.items.size();
  const std::string content = mail.content;
  int64_t mail_id = 0;
  const auto it = roles_.find(role_id);
  if (it != roles_.end()) {
    // Loaded role: go through the mailbox so the next cs_mail_info sees the mail
    // without a reload, and let SaveRole assign the row id in its transaction.
    Mail* added = it->second->AddMail(std::move(mail));
    repository_->SaveRole(*it->second);
    mail_id = added->id;
  } else {
    // Offline role: write the row directly, nothing else of that role changed.
    if (!repository_->InsertMail(role_id, mail)) return;
    mail_id = mail.id;
  }
  std::printf("[world] mail delivered role=%lld mail=%lld source=%s items=%zu content=%.60s\n",
              static_cast<long long>(role_id), static_cast<long long>(mail_id), source, items,
              content.c_str());
}

void World::SettleRoleMailbox(Role* role) {
  if (role == nullptr) return;
  const uint32_t today = LocalDay(std::time(nullptr));
  // 竞技场每日排名奖励. The panel advertises 「今日奖励 80 钻石 / 20 / 20」 behind a
  // 「距离下次领奖」 countdown, but the client has no claim command for it
  // (M13_ARENA.md §6.3), so the day is settled into the mailbox instead.
  // arena_daily carries the date its counters belong to, so stamping today with
  // `used = 0` reads as "today's allowance, untouched": the settlement can never
  // run twice for one day, and the next fight starts from a full 15.
  const ArenaDaily daily = role->arena_daily;
  if (daily.day == 0 || daily.day == today || daily.used == 0) return;
  Mail mail;
  mail.content = "竞技场每日结算：排名 " + std::to_string(role->pvp_rank) + "，战斗 " +
                 std::to_string(daily.used) + " 场。今日奖励 " +
                 std::to_string(kArenaDailyDiamond) + " 钻石、" +
                 std::to_string(kArenaDailyMedal) + " 竞技场奖章、" +
                 std::to_string(kArenaDailyBadge) + " 徽章。";
  mail.items.push_back(ItemStack{kDiamondItemId, kArenaDailyDiamond});
  mail.items.push_back(ItemStack{kArenaMedalItemId, kArenaDailyMedal});
  mail.items.push_back(ItemStack{kBadgeItemId, kArenaDailyBadge});
  role->arena_daily = ArenaDaily{today, 0};
  role->arena_daily_dirty = true;  // saved by the DeliverMail transaction below
  DeliverMail(role->id, std::move(mail), "arena-daily");
}

uint32_t World::NanmRankOfRole(int64_t role_id) const {
  const auto mine = nanm_ranks_.find(role_id);
  if (mine == nanm_ranks_.end() || mine->second.damage == 0) return 0;
  uint32_t better = 0;
  for (const auto& [other_id, entry] : nanm_ranks_) {
    (void)other_id;
    if (entry.damage > mine->second.damage) ++better;
  }
  return better + 1;
}

void World::SaveNanmEntry(int64_t role_id) {
  const auto it = nanm_ranks_.find(role_id);
  if (it == nanm_ranks_.end()) return;
  Repository::WorldBossEntry row;
  row.role_id = role_id;
  row.name = it->second.name;
  row.damage = it->second.damage;
  row.claimed = it->second.claimed;
  repository_->SaveWorldBoss(row);
}

void World::Start() {
  running_.store(true);
  tick_thread_ = std::thread(&World::TickLoop, this);
}

void World::Stop() {
  if (!running_.exchange(false)) return;
  cv_.notify_all();
  if (tick_thread_.joinable()) tick_thread_.join();
  // Flush any logged-in role one last time.
  std::lock_guard<std::mutex> guard(mutex_);
  for (auto& [id, role] : roles_) {
    (void)id;
    repository_->SaveRole(*role);
  }
}

void World::OpenSession(uint64_t session_id, std::string peer) {
  std::lock_guard<std::mutex> guard(mutex_);
  SessionState session;
  session.id = session_id;
  session.peer = std::move(peer);
  sessions_[session_id] = std::move(session);
}

void World::CloseSession(uint64_t session_id) {
  std::lock_guard<std::mutex> guard(mutex_);
  const auto it = sessions_.find(session_id);
  if (it == sessions_.end()) return;
  if (it->second.role_id != 0) {
    const auto role_it = roles_.find(it->second.role_id);
    if (role_it != roles_.end()) repository_->SaveRole(*role_it->second);
  }
  sessions_.erase(it);
  pushes_.erase(session_id);
  pre_pushes_.erase(session_id);
  timed_pushes_.erase(session_id);
}

std::vector<uint8_t> World::Submit(uint64_t session_id, uint16_t cmd,
                                   std::span<const uint8_t> payload, bool* ok, bool* reply) {
  auto request = std::make_shared<Request>();
  request->session_id = session_id;
  request->cmd = cmd;
  request->payload.assign(payload.begin(), payload.end());
  request->reply = ShouldAnswer(cmd);
  {
    std::lock_guard<std::mutex> guard(mutex_);
    inbox_.push_back(request);
  }
  cv_.notify_one();

  std::unique_lock<std::mutex> lock(mutex_);
  cv_.wait(lock, [&request] { return request->done; });
  if (ok != nullptr) *ok = request->ok;
  if (reply != nullptr) *reply = request->reply;
  return std::move(request->response);
}

std::vector<Frame> World::TakePushes(uint64_t session_id) {
  std::lock_guard<std::mutex> guard(mutex_);
  std::vector<Frame> out;
  const auto it = pushes_.find(session_id);
  if (it == pushes_.end()) return out;
  out = std::move(it->second);
  pushes_.erase(it);
  return out;
}

void World::QueuePush(uint64_t session_id, uint16_t cmd, std::vector<uint8_t> payload) {
  Frame frame;
  frame.cmd = cmd;
  frame.payload = std::move(payload);
  pushes_[session_id].push_back(std::move(frame));
}

void World::AttachTimedPush(uint64_t session_id, TimedPushWriter writer) {
  std::lock_guard<std::mutex> guard(mutex_);
  // Only a session the IO thread already opened can take timed frames: the id is
  // the connection's, and a closed session must not resurrect an entry here.
  if (sessions_.find(session_id) == sessions_.end()) return;
  timed_pushes_[session_id] = std::move(writer);
  std::printf("[world] timed push attached to session %llu\n",
              static_cast<unsigned long long>(session_id));
}

void World::QueuePrePush(uint64_t session_id, uint16_t cmd, std::vector<uint8_t> payload) {
  Frame frame;
  frame.cmd = cmd;
  frame.payload = std::move(payload);
  pre_pushes_[session_id].push_back(std::move(frame));
}

void World::QueueStatePush(uint64_t session_id, uint16_t cmd,
                           std::vector<uint8_t> payload, bool pre_push) {
  if (pre_push) {
    QueuePrePush(session_id, cmd, std::move(payload));
  } else {
    QueuePush(session_id, cmd, std::move(payload));
  }
}

std::vector<Frame> World::TakePrePushes(uint64_t session_id) {
  std::lock_guard<std::mutex> guard(mutex_);
  std::vector<Frame> out;
  const auto it = pre_pushes_.find(session_id);
  if (it == pre_pushes_.end()) return out;
  out = std::move(it->second);
  pre_pushes_.erase(it);
  return out;
}

void World::PushCurrency(SessionState* session, bool pre_push) {
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  // See kScRoleUpdateCoin in world.hpp for the field map. 徽章 (+0x80) had no
  // Role field until the arena started paying it (M13 slice 2), and 竞技场奖章
  // (+0xa0) got one with the arena shop (M13 slice 3).
  SerBuffer coin;
  coin.WriteU64(static_cast<uint64_t>(role->gold));  // 金币 (+0x78, u64)
  coin.WriteU64(role->badge);                        // 徽章 (+0x80, u64)
  QueueStatePush(session->id, kScRoleUpdateCoin, coin.raw(), pre_push);
  SerBuffer diamond;
  diamond.WriteU32(static_cast<uint32_t>(role->diamond));  // 钻石 (+0x88, u32)
  QueueStatePush(session->id, kScRoleUpdateGold, diamond.raw(), pre_push);
  // 0x27C3 carries 竞技场奖章 (kScRoleUpdatePvpPoint). It goes out with every
  // currency change so the arena shop's 拥有 label has a fresh value the next
  // time PM_LayerCommonShop::onResetWnd rebuilds it -- the buy reply itself only
  // bumps the client's local per-goods counter.
  SerBuffer pvp_point;
  pvp_point.WriteU32(role->pvp_point);  // 竞技场奖章 (+0xa0, u32)
  QueueStatePush(session->id, kScRoleUpdatePvpPoint, pvp_point.raw(), pre_push);
}

void World::PushWalletCurrency(SessionState* session, uint8_t money_type, bool pre_push) {
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  // The five shop-only currencies each have their own TK_RoleData handler. They
  // are only sent when the moved currency is one of them so existing PushCurrency
  // frames (0x277D/0x277F/0x27C3) stay in the same order and count.
  uint16_t cmd = 0;
  uint32_t value = 0;
  switch (money_type) {
    case kCurrencyUnionCoin:
      cmd = kScRoleUpdateUnionCoin;
      value = role->union_coin;
      break;
    case kCurrencyResolveCoin:
      cmd = kScRoleUpdateResolveCoin;
      value = role->resolve_coin;
      break;
    case kCurrencyHonor:
      cmd = kScRoleUpdateHonor;
      value = role->honor;
      break;
    case kCurrencyFlyStone:
      cmd = kScRoleUpdateFlyStone;
      value = role->fly_stone;
      break;
    case kCurrencyPracticeland:
      cmd = kScRoleUpdatePracticeland;
      value = role->practiceland_point;
      break;
    default:
      return;  // diamond/gold/badge/pvp are already in PushCurrency
  }
  SerBuffer buf;
  buf.WriteU32(value);
  QueueStatePush(session->id, cmd, buf.raw(), pre_push);
}

void World::PushTicket(SessionState* session, bool pre_push) {
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  // 0x27b3 -> TK_RoleData::sc_role_update_ticket @0x1f3b938: one u32 written to
  // +0x19c, which PM_LayerTicketMain::onResetWnd prints as the 点券 balance.
  SerBuffer ticket;
  ticket.WriteU32(role->ticket);
  QueueStatePush(session->id, kScRoleUpdateTicket, ticket.raw(), pre_push);
}

void World::PushEnergy(SessionState* session, bool pre_push) {
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  // 0x2782 -> TK_RoleData::sc_role_update_energy @0x1e32140: u16 energy into
  // +0xc4 (setEnergy) then u32 nextEnergyTime into +0xdc. Both reads are guarded,
  // so the frame has to carry both fields or the countdown keeps its old value.
  SerBuffer energy;
  energy.WriteU16(role->energy);
  energy.WriteU32(NextEnergyTime(*role));
  QueueStatePush(session->id, kScRoleUpdateEnergy, energy.raw(), pre_push);
}

bool World::ShouldAnswer(uint16_t cmd) {
  // Offline-loading harness: keep every framed reply off the wire so the client's
  // shared-fd recv threads never see a burst. The loading data is injected through
  // SocketClient::testResponse instead (tools/frida_offline_loading.py).
  if (std::getenv("PKQ_LOADING_SILENT") != nullptr) return false;
  // Until a command's real reply layout is implemented, silence is the safer
  // answer: the shipped client builds its objects straight out of these replies
  // and several handlers crash on a mostly-zero payload.
  switch (cmd) {
    // cs_nanm_last_info is answered with 0x307C or 0x307D (see
    // World::OnNanmLastInfo). Letting the transport also send the generic
    // request+1 reply would deliver 0x307C *and* the chosen frame, and the
    // client creates the report node once per frame.
    case kCmdNanmLastInfo:
      return false;
    // cs_role_log_guide_state asks for no reply (the request's expected cmd is
    // 0), and the handler stores the value; a stray 0x2799 would only add noise.
    case kCmdRoleLogGuideState:
      return false;
    default:
      return true;
  }
}

void World::TickLoop() {
  using clock = std::chrono::steady_clock;
  const auto period = std::chrono::milliseconds(50);  // 20 TPS
  auto next = clock::now();

  while (running_.load()) {
    std::deque<std::shared_ptr<Request>> batch;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      cv_.wait_until(lock, next, [this] { return !inbox_.empty() || !running_.load(); });
      const size_t limit = std::min<size_t>(inbox_.size(), 128);
      for (size_t i = 0; i < limit; ++i) {
        batch.push_back(std::move(inbox_.front()));
        inbox_.pop_front();
      }
    }

    for (auto& request : batch) {
      HandleRequest(request.get());
      std::lock_guard<std::mutex> guard(mutex_);
      request->done = true;
      cv_.notify_all();
    }

    ++tick_;
    // Wall clock, not a tick modulus: this loop runs at 20 TPS only when the host
    // is idle (the emulator alone keeps it near 10), and the mine's gas is a
    // function of real seconds, so the re-announce rate must not follow the loop.
    const int64_t wall_now = static_cast<int64_t>(std::time(nullptr));
    if (wall_now != last_karos_push_) {
      last_karos_push_ = wall_now;
      PushKarosCollectionTick();
    }
    // 聊天的广播在这里落地：handler 只置一个标志（锁内），真正写帧在锁外，
    // 而且不跟着秒跳（一条聊天要在一帧内发出去，不能等到下一个整秒）。
    FlushTalkBroadcast();
    {
      std::lock_guard<std::mutex> guard(mutex_);
      const int64_t now = static_cast<int64_t>(std::time(nullptr));
      for (auto& [id, role] : roles_) {
        (void)id;
        RegenerateEnergy(role.get(), now);
        // Day rollover of an already loaded role: the arena reward is mailed as
        // soon as the calendar day changes, without waiting for a relog.
        SettleRoleMailbox(role.get());
      }
    }
    SettleHomesteadRipe(wall_now);
    if (tick_ % kTicksPerAutosave == 0) {
      std::lock_guard<std::mutex> guard(mutex_);
      for (auto& [id, role] : roles_) {
        repository_->SaveRole(*role);
        (void)id;
      }
      RollNanmSeasonIfDue(/*force=*/false);
    }

    next += period;
    const auto now = clock::now();
    if (next < now) next = now;  // fall behind: resync instead of spinning
  }
}

void World::HandleRequest(Request* request) {
  std::lock_guard<std::mutex> guard(mutex_);
  SerBuffer in;
  in.raw() = request->payload;
  SerBuffer out;

  const auto it = sessions_.find(request->session_id);
  if (it == sessions_.end()) {
    request->ok = false;
    return;
  }
  HandleCommand(&it->second, request->cmd, &in, &out);
  request->response = out.raw();
  request->ok = true;
}

void World::RegenerateEnergy(Role* role, int64_t now) {
  if (role == nullptr) return;
  if (role->energy >= kEnergyCap) {
    // Full bar: park the clock at now, so a later spend starts a fresh interval
    // instead of cashing in the whole time the bar sat full.
    role->energy_updated_at = now;
    return;
  }
  if (role->energy_updated_at <= 0) {
    // Legacy row (pre-v2) or first sight of the role: start the clock quietly,
    // nobody earns energy for time nobody was counting.
    role->energy_updated_at = now;
    return;
  }
  const int64_t gained = (now - role->energy_updated_at) / kEnergyRegenSeconds;
  if (gained <= 0) return;
  role->energy =
      static_cast<uint16_t>(std::min<int64_t>(kEnergyCap, role->energy + gained));
  role->energy_updated_at += gained * kEnergyRegenSeconds;  // keep the remainder
}

void World::EnsureRoleBound(SessionState* session) {
  if (session == nullptr || session->LoggedIn()) return;
  auto role = repository_->LoadFirstRole();
  if (!role.has_value()) return;
  session->account_id = role->account_id;
  session->role_id = role->id;
  roles_[role->id] = std::make_shared<Role>(*role);
  std::printf("[world] session %llu bound to role %lld without cs_account_login\n",
              static_cast<unsigned long long>(session->id),
              static_cast<long long>(role->id));
  EnsureStarterInventory(roles_[role->id].get());
  EnsureDemoMail(roles_[role->id].get());
  SettleRoleMailbox(roles_[role->id].get());
}

void World::EnsureStarterInventory(Role* role) {
  if (role == nullptr) return;
  // The formation screen scores every team slot by the Star of the ItemData
  // equipped at position 33 (ItemData+0x48), so the MVP role needs one gem in
  // the bag; sc_item_equip then attaches it to the fielded team slot. Roles
  // persisted before the gem existed are backfilled here.
  if (role->FindItem(kFormationGemItemId) != nullptr) return;
  if (!role->AddItem(kFormationGemItemId, 1)) return;
  if (!role->gers.empty()) {
    role->equips[kFormationGemItemId] =
        EquipRecord{kFormationGemItemId,
                    static_cast<uint64_t>(role->gers.front().id), kFormationGemPos};
    role->equips_dirty = true;
  }
  repository_->SaveRole(*role);
  std::printf("[world] role %lld backfilled with formation gem %u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(kFormationGemItemId));
}

void World::EnsureDemoMail(Role* role) {
  // PROBE: the shipped client has no way to author a system mail, so a real
  // device would show an empty mailbox and the record layout would stay
  // unverified. Behind an env var this plants one 系统信息 mail with a claimable
  // stack, which is exactly what the phone needs to exercise 0x2C8A/0x2C8F.
  if (role == nullptr || std::getenv("PKQ_MAIL_DEMO") == nullptr) return;
  if (role->MailCount(1) != 0) return;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  Mail rewarded;
  rewarded.box = 1;
  rewarded.tid = 0;  // no xml/email_system template: the client shows 系统信息
  rewarded.content = "Demo mail from the MVP server.";
  rewarded.send_time = now;
  rewarded.expire_time = now + 30u * 24u * 3600u;
  rewarded.items.push_back(ItemStack{kExpPotionItemId, 3});
  role->AddMail(std::move(rewarded));
  // A second, reward-less mail so the detail view's 删除 button has something to
  // delete: the client only offers it for mails it is allowed to drop.
  Mail plain;
  plain.box = 1;
  plain.tid = 0;
  plain.content = "Delete me: no reward attached.";
  plain.send_time = now;
  plain.expire_time = now + 30u * 24u * 3600u;
  role->AddMail(std::move(plain));
  repository_->SaveRole(*role);
  std::printf("[world] demo mail seeded for role %lld (2 mails)\n",
              static_cast<long long>(role->id));
}

void World::HandleCommand(SessionState* session, uint16_t cmd, SerBuffer* in, SerBuffer* out) {
  // The forced TK_SceneLoading path opens a fresh socket and never sends
  // cs_account_login, so without this every role-based handler answers with the
  // one-byte error stub and the loading scene has no data to build the city.
  EnsureRoleBound(session);
  switch (cmd) {
    case kCmdVersion: OnVersion(session, in, out); break;
    case kCmdAccountHeart: OnAccountHeart(session, in, out); break;
    case kCmdAccountLogin: OnLogin(session, in, out); break;
    case kCmdRoleNameCheck: OnRoleNameCheck(session, in, out); break;
    case kCmdAccountCreate: OnAccountCreate(session, in, out); break;
    case kCmdRoleSelectGer: OnRoleSelectGer(session, in, out); break;
    case kCmdHistGetList: OnHistGetList(session, in, out); break;
    case kCmdRoleInfo: OnRoleInfo(session, in, out); break;
    case kCmdRoleSuggestOpen: OnRoleSuggestOpen(session, in, out); break;
    case kCmdRoleSuggest: OnRoleSuggest(session, in, out); break;
    case kCmdRoleBuyEnergy: OnRoleBuyEnergy(session, in, out); break;
    case kCmdActivityGetList: OnActivityGetList(session, in, out); break;
    case kCmdActivityInfo: OnActivityInfo(session, in, out); break;
    case kCmdActivitySignEmperorInfo: OnActivitySignEmperorInfo(session, in, out); break;
    case kCmdIdolkingInfo: OnIdolkingInfo(session, in, out); break;
    case kCmdGerParkTime: OnGerParkTime(session, in, out); break;
    case kCmdQuestionnaireInfo: OnQuestionnaireInfo(session, in, out); break;
    case kCmdTvcardInfo: OnTvcardInfo(session, in, out); break;
    case kCmdTvcardSelect: OnTvcardSelect(session, in, out); break;
    case kCmdRoleBuyCoinValue: OnRoleBuyCoinValue(session, in, out); break;
    case kCmdRoleMultiBuyEnergy: OnRoleMultiBuyEnergy(session, in, out); break;
    case kCmdRoleGetEnergy: OnRoleGetEnergy(session, in, out); break;
    case kCmdActivityEnergy: OnActivityEnergy(session, in, out); break;
    case kCmdGerInfo: OnGerInfo(session, in, out); break;
    case kCmdGerIntelligencePreview: OnGerIntelligencePreview(session, in, out); break;
    case kCmdGerUpIntelligence: OnGerUpIntelligence(session, in, out); break;
    case kCmdRoleCanTransmigration: OnRoleCanTransmigration(session, in, out); break;
    case kCmdRoleDoTransmigration: OnRoleDoTransmigration(session, in, out); break;
    case kCmdGerEat: OnGerEat(session, in, out); break;
    case kCmdGerUpRank: OnGerUpRank(session, in, out); break;
    case kCmdAwakeGer: OnAwakeGer(session, in, out); break;
    case kCmdAwakeRecastGer: OnAwakeRecastGer(session, in, out); break;
    case kCmdAwakeExchangeSkill: OnAwakeExchangeSkill(session, in, out); break;
    case kCmdAwakeCancelSkill: OnAwakeCancelSkill(session, in, out); break;
    case kCmdTalentGetInfo: OnTalentGetInfo(session, in, out); break;
    case kCmdTalentStudy: OnTalentStudy(session, in, out); break;
    case kCmdTalentUndo: OnTalentUndo(session, in, out); break;
    case kCmdTalentCooldown: OnTalentCooldown(session, in, out); break;
    case kCmdMedalInfo: OnMedalInfo(session, in, out); break;
    case kCmdMedalHandbook: OnMedalHandbook(session, in, out); break;
    case kCmdMedalGetList: OnMedalGetList(session, in, out); break;
    case kCmdMedalGet: OnMedalGet(session, in, out); break;
    case kCmdMedalPsionics: OnMedalPsionics(session, in, out); break;
    case kCmdMedalActive: OnMedalActive(session, in, out); break;
    case kCmdMedalWear: OnMedalWear(session, in, out); break;
    case kCmdMedalTrans: OnMedalTrans(session, in, out); break;
    case kCmdMedalUp: OnMedalUp(session, in, out); break;
    case kCmdMedalBreak: OnMedalBreak(session, in, out); break;
    case kCmdMedalDestroy: OnMedalDestroy(session, in, out); break;
    case kCmdTrSpecialInfo: OnTrSpecialInfo(session, in, out); break;
    case kCmdTrSpecialSelect: OnTrSpecialSelect(session, in, out); break;
    case kCmdTrSpecialClear: OnTrSpecialClear(session, in, out); break;
    case kCmdMirageGerList: OnMirageGerList(session, in, out); break;
    case kCmdMirageStandup: OnMirageStandup(session, in, out); break;
    case kCmdMirageUnload: OnMirageUnload(session, in, out); break;
    case kCmdMirageMovePos: OnMirageMovePos(session, in, out); break;
    case kCmdTrainerProfInfo: OnTrainerProfInfo(session, in, out); break;
    case kCmdTrainerProfUpLevel: OnTrainerProfUpLevel(session, in, out); break;
    case kCmdTrainerBattleInfo: OnTrainerBattleInfo(session, in, out); break;
    case kCmdTrainerBattleUpLevel: OnTrainerBattleUpLevel(session, in, out); break;
    case kCmdTrainerBattleUnlock: OnTrainerBattleUnlock(session, in, out); break;
    case kCmdGerPosList: OnGerPosList(session, in, out); break;
    case kCmdGerStandup: OnGerStandup(session, in, out); break;
    case kCmdGerSell: OnGerSell(session, in, out); break;
    case kCmdGerMovePos: OnGerMovePos(session, in, out); break;
    case kCmdGerUnload: OnGerUnload(session, in, out); break;
    case kCmdGerDetail: OnGerDetail(session, in, out); break;
    case kCmdGerLieuPosList: OnGerLieuPosList(session, in, out); break;
    case kCmdGerLieuInfoList: OnGerLieuInfoList(session, in, out); break;
    case kCmdFormationEffect: OnFormationEffect(session, in, out); break;
    case kCmdBattleProgress: OnBattleProgress(session, in, out); break;
    case kCmdBattleInfo: OnBattleInfo(session, in, out); break;
    case kCmdBattleChallenge: OnBattleChallenge(session, in, out); break;
    case kCmdBattleStarReward: OnBattleStarReward(session, in, out); break;
    case kCmdBattleObtainBossReward: OnBattleObtainBossReward(session, in, out); break;
    case kCmdBattleResetDungeon: OnBattleResetDungeon(session, in, out); break;
    case kCmdBattleElite: OnBattleElite(session, in, out); break;
    case kCmdBattleEliteGet: OnBattleEliteGet(session, in, out); break;
    case kCmdBattleEliteRefresh: OnBattleEliteRefresh(session, in, out); break;
    case kCmdBattleDungeonRaids: OnBattleDungeonRaids(session, in, out); break;
    case kCmdRoleGetGuideState: OnRoleGetGuideState(session, in, out); break;
    case kCmdRoleLogGuideState: OnRoleLogGuideState(session, in, out); break;
    case kCmdRoleSetGuideState: OnRoleSetGuideState(session, in, out); break;
    case kCmdPvpGetList: OnPvpGetList(session, in, out); break;
    case kCmdPvpFight: OnPvpFight(session, in, out); break;
    case kCmdPvpGetFirstEightReplays: OnPvpGetFirstEightReplays(session, in, out); break;
    case kCmdPvpEightReplay: OnPvpEightReplay(session, in, out); break;
    case kCmdPvpFreeFight: OnPvpFreeFight(session, in, out); break;
    case kCmdPvpGetFreeFightLevel: OnPvpGetFreeFightLevel(session, in, out); break;
    case kCmdStoneInfo: OnStoneInfo(session, in, out); break;
    case kCmdDojangInfo: OnDojangInfo(session, in, out); break;
    case kCmdDojangFight: OnDojangFight(session, in, out); break;
    case kCmdDojangHarvest: OnDojangHarvest(session, in, out); break;
    case kCmdDojangBuy: OnDojangBuy(session, in, out); break;
    case kCmdShopBuyNum: OnShopBuyNum(session, in, out); break;
    case kCmdShopBuy: OnShopBuy(session, in, out); break;
    case kCmdShopEncounter: OnShopEncounter(session, in, out); break;
    case kCmdShopRefresh: OnShopRefresh(session, in, out); break;
    case kCmdShopFamilyLimitInfo: OnShopFamilyLimitInfo(session, in, out); break;
    case kCmdShopFamilyLimitBuy: OnShopFamilyLimitBuy(session, in, out); break;
    case kCmdShopSeed: OnShopSeed(session, in, out); break;
    case kCmdShopSetPayType: OnShopSetPayType(session, in, out); break;
    case kCmdRoleNewLimitAll: OnRoleNewLimitAll(session, in, out); break;
    case kCmdActivityGetPayExtInfo: OnActivityGetPayExtInfo(session, in, out); break;
    case kCmdBoxShopInfo: OnBoxShopInfo(session, in, out); break;
    case kCmdBoxGetSpiritEquipCount: OnBoxGetSpiritEquipCount(session, in, out); break;
    case kCmdBoxFreeInfo: OnBoxFreeInfo(session, in, out); break;
    case kCmdBoxFreeOpen: OnBoxFreeOpen(session, in, out); break;
    case kCmdBoxShop: OnBoxShop(session, in, out); break;
    case kCmdBoxItem: OnBoxItem(session, in, out); break;
    case kCmdBoxItemMulti: OnBoxItemMulti(session, in, out); break;
    case kCmdBoxShopBoxDtl: OnBoxShopBoxDtl(session, in, out); break;
    case kCmdBoxShopView: OnBoxShopView(session, in, out); break;
    case kCmdBoxShopRefresh: OnBoxShopRefresh(session, in, out); break;
    case kCmdBoxShopGet: OnBoxShopGet(session, in, out); break;
    case kCmdBoxFreeGet: OnBoxFreeGet(session, in, out); break;
    case kCmdBoxTicketInfo: OnBoxTicketInfo(session, in, out); break;
    case kCmdBoxTicketShop: OnBoxTicketShop(session, in, out); break;
    case kCmdRateInfo: OnRateInfo(session, in, out); break;
    case kCmdRateClass: OnRateClass(session, in, out); break;
    case kCmdRateSearch: OnRateSearch(session, in, out); break;
    case kCmdDSignInfo: OnDSignInfo(session, in, out); break;
    case kCmdDSignSign: OnDSignSign(session, in, out); break;
    case kCmdDSignReSign: OnDSignReSign(session, in, out); break;
    case kCmdDSignGetSevenReward: OnDSignGetSevenReward(session, in, out); break;
    case kCmdDSignGetMonReward: OnDSignGetMonReward(session, in, out); break;
    case kCmdDSignMarkMon: OnDSignMarkMon(session, in, out); break;
    case kCmdDSignDraw: OnDSignDraw(session, in, out); break;
    case kCmdDSignLaohuji: OnDSignLaohuji(session, in, out); break;
    case kCmdDSignConvertChip: OnDSignConvertChip(session, in, out); break;
    case kCmdSignRewardInfo: OnSignRewardInfo(session, in, out); break;
    case kCmdSignReward: OnSignReward(session, in, out); break;
    case kCmdGerViewOther: OnGerViewOther(session, in, out); break;
    case kCmdGerViewOtherDtl: OnGerViewOtherDtl(session, in, out); break;
    case kCmdTeamViewOther: OnTeamViewOther(session, in, out); break;
    case kCmdTeamViewOtherDtl: OnTeamViewOtherDtl(session, in, out); break;
    case kCmdTaskGetInfo: OnTaskGetInfo(session, in, out); break;
    case kCmdTaskOperate: OnTaskOperate(session, in, out); break;
    case kCmdMaintaskInfo: OnMaintaskInfo(session, in, out); break;
    case kCmdMaintaskDraw: OnMaintaskDraw(session, in, out); break;
    case kCmdGatherManualInfo: OnGatherManualInfo(session, in, out); break;
    case kCmdGatherManualInfoForTag: OnGatherManualInfoForTag(session, in, out); break;
    case kCmdGatherManualCollectDraw: OnGatherManualCollectDraw(session, in, out); break;
    case kCmdGerBookInfo: OnGerBookInfo(session, in, out); break;
    case kCmdGerBookGer: OnGerBookGer(session, in, out); break;
    case kCmdGerBookTask: OnGerBookTask(session, in, out); break;
    case kCmdGerBookCommitTask: OnGerBookCommitTask(session, in, out); break;
    case kCmdGerBookRank: OnGerBookRank(session, in, out); break;
    case kCmdGerBookTimeLimitInfo: OnGerBookTimeLimitInfo(session, in, out); break;
    case kCmdGerBookTimeLimitRank: OnGerBookTimeLimitRank(session, in, out); break;
    case kCmdGerBookRankReward: OnGerBookRankReward(session, in, out); break;
    case kCmdGerBookLimitRankReward: OnGerBookLimitRankReward(session, in, out); break;
    case kCmdGerBookAbility: OnGerBookAbility(session, in, out); break;
    case kCmdHomeInfo: OnHomeInfo(session, in, out); break;
    case kCmdHomeBuild: OnHomeBuild(session, in, out); break;
    case kCmdHomeGetFriend: OnHomeGetFriend(session, in, out); break;
    case kCmdHomeUpStage: OnHomeUpStage(session, in, out); break;
    case kCmdHomeTaskInfo: OnHomeTaskInfo(session, in, out); break;
    case kCmdHomeTaskOperate: OnHomeTaskOperate(session, in, out); break;
    case kCmdHomeBountyTaskInfo: OnHomeBountyTaskInfo(session, in, out); break;
    case kCmdHomeCirrusInfo: OnHomeCirrusInfo(session, in, out); break;
    case kCmdHomeCirrusFight: OnHomeCirrusFight(session, in, out); break;
    case kCmdHomeCirrusOperate: OnHomeCirrusOperate(session, in, out); break;
    case kCmdHomeExchange: OnHomeExchange(session, in, out); break;
    case kCmdHomesteadInfo: OnHomesteadInfo(session, in, out); break;
    case kCmdHomesteadSeeding: OnHomesteadSeeding(session, in, out); break;
    case kCmdHomesteadHarvest: OnHomesteadHarvest(session, in, out); break;
    case kCmdHomesteadUproot: OnHomesteadUproot(session, in, out); break;
    case kCmdHomesteadAddEnergy: OnHomesteadAddEnergy(session, in, out); break;
    case kCmdHomesteadGetLog: OnHomesteadGetLog(session, in, out); break;
    case kCmdHomesteadUnlockMachine: OnHomesteadUnlockMachine(session, in, out); break;
    case kCmdHomesteadFriendInfo: OnHomesteadFriendInfo(session, in, out); break;
    case kCmdHomesteadFriendLog: OnHomesteadFriendLog(session, in, out); break;
    case kCmdHomesteadComposeList: OnHomesteadComposeList(session, in, out); break;
    case kCmdHomesteadCompose: OnHomesteadCompose(session, in, out); break;
    case kCmdHomesteadChangeGer: OnHomesteadChangeGer(session, in, out); break;
    case kCmdHomesteadMating: OnHomesteadMating(session, in, out); break;
    case kCmdHomeBossInfo: OnHomeBossInfo(session, in, out); break;
    case kCmdHomeBossAttack: OnHomeBossAttack(session, in, out); break;
    case kCmdHomeBossSelf: OnHomeBossSelf(session, in, out); break;
    case kCmdHomeBossBuyTimes: OnHomeBossBuyTimes(session, in, out); break;
    case kCmdHomeBossGetReward: OnHomeBossGetReward(session, in, out); break;
    case kCmdDragonInfo: OnDragonInfo(session, in, out); break;
    case kCmdDragonWarInfo: OnDragonWarBaseInfo(session, in, out); break;
    case kCmdDragonSign: OnDragonSign(session, in, out); break;
    case kCmdDragonUnrequest: OnDragonUnrequest(session, in, out); break;
    case kCmdDragonBuy: OnDragonBuy(session, in, out); break;
    case kCmdDragonAttack: OnDragonAttack(session, in, out); break;
    case kCmdDragonOpenBox: OnDragonOpenBox(session, in, out); break;
    case kCmdDragonActive: OnDragonActive(session, in, out); break;
    case kCmdDragonRoleDtl: OnDragonRoleDtl(session, in, out); break;
    case kCmdDragonIslandDetail: OnDragonIslandDetail(session, in, out); break;
    case kCmdDragonSelf: OnDragonSelf(session, in, out); break;
    case kCmdDragonMove: OnDragonMove(session, in, out); break;
    case kCmdDragonMoveStop: OnDragonMoveStop(session, in, out); break;
    case kCmdDragonTalk: OnDragonTalk(session, in, out); break;
    case kCmdDragonGetTalk: OnDragonGetTalk(session, in, out); break;
    case kCmdFamilyInfo: OnFamilyInfo(session, in, out); break;
    case kCmdFamilyRequestList: OnFamilyRequestList(session, in, out); break;
    case kCmdFamilyGetMemberPower: OnFamilyGetMemberPower(session, in, out); break;
    case kCmdFamilyImpeachList: OnFamilyImpeachList(session, in, out); break;
    case kCmdFamilyKick: OnFamilyKick(session, in, out); break;
    case kCmdFamilyChangeNotice: OnFamilyChangeNotice(session, in, out); break;
    case kCmdFamilyChangeMemberPower:
      OnFamilyChangeMemberPower(session, in, out);
      break;
    case kCmdFamilyOwnerImpeach: OnFamilyOwnerImpeach(session, in, out); break;
    case kCmdFamilyChangeSlogan: OnFamilyChangeSlogan(session, in, out); break;
    case kCmdFamilyGetLogList: OnFamilyGetLogList(session, in, out); break;
    case kCmdFamilySearchByName: OnFamilySearchByName(session, in, out); break;
    case kCmdFamilyAgreeJoin: OnFamilyAgreeJoin(session, in, out); break;
    case kCmdFamilyRefuseJoin: OnFamilyRefuseJoin(session, in, out); break;
    case kCmdFamilyCancelJoin: OnFamilyCancelJoin(session, in, out); break;
    case kCmdFamilyInviteRequest: OnFamilyInviteRequest(session, in, out); break;
    case kCmdFamilyCreate: OnFamilyCreate(session, in, out); break;
    case kCmdFamilyCreateConsume: OnFamilyCreateConsume(session, in, out); break;
    case kCmdFamilyGetList: OnFamilyGetList(session, in, out); break;
    case kCmdFamilyRequestJoin: OnFamilyRequestJoin(session, in, out); break;
    case kCmdFamilyLeave: OnFamilyLeave(session, in, out); break;
    case kCmdFamilyMemberList: OnFamilyMemberList(session, in, out); break;
    case kCmdFamilyWorship: OnFamilyWorship(session, in, out); break;
    case kCmdFamilyWorshipFight: OnFamilyWorshipFight(session, in, out); break;
    case kCmdFamilyWorshipInfo: OnFamilyWorshipInfo(session, in, out); break;
    case kCmdFamilyWorshipLimit: OnFamilyWorshipLimit(session, in, out); break;
    case kCmdTalkWorld: OnTalkWorld(session, in, out); break;
    case kCmdTalkRecentList: OnTalkRecentList(session, in, out); break;
    case kCmdFriendGetAddList: OnFriendGetAddList(session, in, out); break;
    case kCmdFriendExplore: OnFriendExplore(session, in, out); break;
    case kCmdTitlebossDiscountTicketInfo:
      OnTitlebossDiscountTicketInfo(session, in, out);
      break;
    case kCmdPunchInfo: OnPunchInfo(session, in, out); break;
    case kCmdFriendGetList: OnFriendGetList(session, in, out); break;
    case kCmdFriendSendEnergy: OnFriendSendEnergy(session, in, out); break;
    case kCmdFriendGiveEnergy: OnFriendGiveEnergy(session, in, out); break;
    case kCmdFriendSendAllEnergy: OnFriendSendAllEnergy(session, in, out); break;
    case kCmdFriendGiveAllEnergy: OnFriendGiveAllEnergy(session, in, out); break;
    case kCmdKarosInfo: OnKarosInfo(session, in, out); break;
    case kCmdKarosPlaneUplevel: OnKarosPlaneUplevel(session, in, out); break;
    case kCmdKarosPlaneSelect: OnKarosPlaneSelect(session, in, out); break;
    case kCmdKarosPlaneChange: OnKarosPlaneChange(session, in, out); break;
    case kCmdPlaneEquipInfo: OnPlaneEquipInfo(session, in, out); break;
    case kCmdPlaneEquip: OnPlaneEquip(session, in, out); break;
    case kCmdPlaneDownEquip: OnPlaneDownEquip(session, in, out); break;
    case kCmdPlaneEquipComposeBatch: OnPlaneEquipComposeBatch(session, in, out); break;
    case kCmdKarosUsePlaneSkill: OnKarosUsePlaneSkill(session, in, out); break;
    case kCmdKarosSign: OnKarosSign(session, in, out); break;
    case kCmdKarosAttack: OnKarosAttack(session, in, out); break;
    case kCmdKarosUnrequest: OnKarosUnrequest(session, in, out); break;
    case kCmdKarosWarBaseInfo: OnKarosWarBaseInfo(session, in, out); break;
    case kCmdKarosSelf: OnKarosSelf(session, in, out); break;
    case kCmdKarosBuy: OnKarosBuy(session, in, out); break;
    case kCmdKarosOwnMine: OnKarosOwnMine(session, in, out); break;
    case kCmdKarosMove: OnKarosMove(session, in, out); break;
    case kCmdKarosMoveStop: OnKarosMoveStop(session, in, out); break;
    case kCmdKarosMineDetail: OnKarosMineDetail(session, in, out); break;
    case kCmdKarosRankList: OnKarosRankList(session, in, out); break;
    case kCmdKarosRoleDtl: OnKarosRoleDtl(session, in, out); break;
    case kCmdKarosReplay: OnKarosReplay(session, in, out); break;
    case kCmdKarosTalk: OnKarosTalk(session, in, out); break;
    case kCmdKarosGetTalk: OnKarosGetTalk(session, in, out); break;
    case kCmdKarosGetRank: OnKarosGetRank(session, in, out); break;
    case kCmdKarosReborn: OnKarosReborn(session, in, out); break;
    case kCmdKarosSeasonInfo: OnKarosSeasonInfo(session, in, out); break;
    case kCmdMailUnreadNum: OnMailUnreadNum(session, in, out); break;
    case kCmdMailInfo: OnMailInfo(session, in, out); break;
    case kCmdMailDrawReward: OnMailDrawReward(session, in, out); break;
    case kCmdMailDrawAll: OnMailDrawAll(session, in, out); break;
    case kCmdMailDelete: OnMailDelete(session, in, out); break;
    case kCmdMailGrant: OnMailGrant(session, in, out); break;
    case kCmdItemBag: OnItemBag(session, in, out); break;
    case kCmdItemEquip: OnItemEquip(session, in, out); break;
    case kCmdItemDownEquip: OnItemDownEquip(session, in, out); break;
    case kCmdItemUpEquip: OnItemUpEquip(session, in, out); break;
    case kCmdItemReinforce: OnItemReinforce(session, in, out); break;
    case kCmdItemMaxReinforce: OnItemMaxReinforce(session, in, out); break;
    case kCmdItemEnchant: OnItemEnchant(session, in, out); break;
    case kCmdItemUpStar: OnItemUpStar(session, in, out); break;
    case kCmdItemUpRank: OnItemUpRank(session, in, out); break;
    case kCmdItemMakeLegend: OnItemMakeLegend(session, in, out); break;
    case kCmdItemStoneLegend: OnItemStoneLegend(session, in, out); break;
    case kCmdItemPftUpRank: OnItemPftUpRank(session, in, out); break;
    case kCmdLegendUpRank: OnItemLegendUpRank(session, in, out); break;
    case kCmdItemStoneUpRank: OnItemStoneUpRank(session, in, out); break;
    case kCmdItemGodForge: OnItemGodForge(session, in, out); break;
    case kCmdItemAutoMaxReinforceForGer:
      OnItemAutoMaxReinforceForGer(session, in, out);
      break;
    case kCmdItemUse: OnItemUse(session, in, out); break;
    case kCmdItemSell: OnItemSell(session, in, out); break;
    case kCmdItemDecompose: OnItemDecompose(session, in, out); break;
    case kCmdItemDecomposeByMoney: OnItemDecomposeByMoney(session, in, out); break;
    case kCmdItemDecomposeAgain: OnItemDecomposeAgain(session, in, out); break;
    case kCmdItemDecomposeByMoneyCost: OnItemDecomposeByMoneyCost(session, in, out); break;
    case kCmdItemDecomposeAgainCost: OnItemDecomposeAgainCost(session, in, out); break;
    case kCmdCombineDo: OnCombineDo(session, in, out); break;
    case kCmdCombineInfo: OnCombineInfo(session, in, out); break;
    case kCmdCombineMegaInfo: OnCombineMegaInfo(session, in, out); break;
    case kCmdCombineDoMega: OnCombineDoMega(session, in, out); break;
    case kCmdCombineDecomposeBirds: OnCombineDecomposeBirds(session, in, out); break;
    case kCmdCombineEvolution: OnCombineEvolution(session, in, out); break;
    case kCmdGerMirrorInfo: OnGerMirrorInfo(session, in, out); break;
    case kCmdGerMirrorConvert: OnGerMirrorConvert(session, in, out); break;
    case kCmdGerMirrorCommit: OnGerMirrorCommit(session, in, out); break;
    case kHeartbeat: OnHeartbeat(session, in, out); break;
    case kCmdBattleReplay: OnBattleReplay(session, in, out); break;
    case kCmdNanmOpen: OnNanmOpen(session, in, out); break;
    case kCmdNanmFight: OnNanmFight(session, in, out); break;
    case kCmdNanmLastInfo: OnNanmLastInfo(session, in, out); break;
    case kCmdNanmGetReward: OnNanmGetReward(session, in, out); break;
    case kCmdNanmBuff: OnNanmBuff(session, in, out); break;
    case kCmdGatherGetList: OnGatherGetList(session, in, out); break;
    case kCmdPkqBookBitFlag: OnPkqBookBitFlag(session, in, out); break;
    case kCmdPkqBookSetBitFlag: OnPkqBookSetBitFlag(session, in, out); break;
    case kCmdMaintaskBitFlag: OnMaintaskBitFlag(session, in, out); break;
    case kCmdMaintaskSetBitFlag: OnMaintaskSetBitFlag(session, in, out); break;
    case kCmdRace2KnockoutFighter: OnRace2KnockoutFighter(session, in, out); break;
    case kCmdRace2OpenClose: OnRace2OpenClose(session, in, out); break;
    case kCmdRace2Info: OnRace2Info(session, in, out); break;
    case kCmdRace2GetFightRec: OnRace2GetFightRec(session, in, out); break;
    case kCmdTrumpetRecentList: OnTrumpetRecentList(session, in, out); break;
    case kCmdTrainerRearInfo: OnTrainerRearInfo(session, in, out); break;
    default: {
      // Fall through to the generated stubs: they decode the request using the
      // parameter types recovered from the client and answer with zeroed fields.
      const CommandInfo* info = generated_.Find(cmd);
      if (info == nullptr) {
        std::printf("[world] unknown cmd 0x%04x\n", cmd);
        out->WriteU8(1);  // 1 = unknown command
        break;
      }
      SerBuffer tmp;
      info->handler(session, in, &tmp);
      // Emit the zeroed fields only. An earlier version prefixed the payload with
      // `u8 0` + the command name; handlers that read a count then loop (e.g.
      // TK_ChatDataManager::sc_talk_recent_list) interpreted the name's length as
      // that count and dereferenced a null CCArray. Bare zeros keep every
      // precondition at its "nothing to do" value.
      //
      // Note: WriteBytes() would prepend a u16 length - that shifts every field by
      // two bytes and is just as fatal, so append the stub bytes one by one.
      for (uint8_t byte : tmp.raw()) out->WriteU8(byte);
      break;
    }
  }
}

Role* World::RoleOf(SessionState* session) {
  if (session == nullptr || session->role_id == 0) return nullptr;
  const auto it = roles_.find(session->role_id);
  return it == roles_.end() ? nullptr : it->second.get();
}

void World::WriteRoleSummary(const Role& role, SerBuffer* out) {
  out->WriteU64(static_cast<uint64_t>(role.id));
  out->WriteString(role.name);
  out->WriteU16(role.level);
  out->WriteU32(role.exp);
  out->WriteU64(static_cast<uint64_t>(role.gold));
  out->WriteU64(static_cast<uint64_t>(role.diamond));
  out->WriteU16(role.energy);
  out->WriteU32(role.highest_stage);
  out->WriteU16(static_cast<uint16_t>(role.gers.size()));
}


void World::WriteRoleSnapshot(const Role& role, SerBuffer* out) {
  // TK_RoleData::sc_role_info @0x1e38450 reads exactly 62 fields, one
  // SerBuffer::Read* per field, each guarded by "if the read failed, skip the
  // store but keep going". The authoritative table below came from following the
  // success edge of every read (the compiler hoisted each store into an
  // out-of-line block that then reads the *next* field, so a plain linear scan
  // of the function gets the order wrong) and from resolving the expected setter
  // pointer of every store block against the dynamic symbol table:
  //
  //   1 u32 setUID, 2 str setName, 3 u8 setSex, 4 str setDescription,
  //   5 u32 setClan, 6 u16 setLevel(+0x68), 7 u64 setEXP(+0x70),
  //   8 u64 setCoin(+0x78 金币), 9 u64 setReputation(+0x80 徽章),
  //  10 u32 setGold(+0x88 钻石), 11 u32 setGoldBoune, 12 u32 setGoldUsed,
  //  13 u8 setVipLevel(+0xbc), 14 u32 setGoldPay, 15 u16 setEnergy(+0xc4),
  //  16 u16 setEnergyBuyTimes, 17 u32 setNextEnergyTime(+0xdc),
  //  18 u16 setDiscoveryTimes, 19 u32 setNextDscvTime, 20 u16 setPVPTimes,
  //  21 u16 setPlunderTimes, 22 u8 setRandomPVPTime, 23 u8 setSinglePVPTime,
  //  24 u8 setTitle, 25 u8 setEnCounterFreeNum, 26 u8 ?, 27 u8 ?,
  //  28 u16 setDiscoveryBuyTimes, 29 u16 setPvpBuyTimes,
  //  30 u16 setPlunderBuyTimes, 31 u16 setCoinBuyTimes, 32 u8 setWeiboCount,
  //  33 u32 setNextPvpcvTime, 34 u32 setNextPlundercvTime,
  //  35 u16 setChallengeGodTimes, 36 u16 setChallengePayTimes,
  //  37 u32 (read and dropped), 38 u32 setHead, 39 u32 setPayInfoId,
  //  40 u8 (bool, +0x15c), 41 u8 + 42 u32 (read into the PM_Function 207 object),
  //  43 u32 setUnionCoin(+0x94 公会货币), 44 u16 setTalentstudyBuyTimes,
  //  45 u32 setResolveCoin(+0x98 奥义结晶), 46 u32 setHonor,
  //  47 u32 setPvpPoint, 48 u16 setTeamPkTimes, 49 u16 setTeamPkBuyTimes,
  //  50 u32 setNextTeamPkTime, 51 u32 setHomelandPoint, 52 u16 setFirstGerID,
  //  53 u32 setTicket, 54 u32 setFlyStone, 55 u32 setRoleRank,
  //  56 u32 setsGoldTotalPaid, 57 u8 setsvipLevel, 58 u32 setPracticelandScore,
  //  59 u32 setPetCoin, 60 u32 setTowerCoin, 61 u32 setLeagueCoin,
  //  62 u32 setCandyCoin.
  //
  // Two traps this table settles. First, the money slots sit right behind exp
  // (7/8/9/10), not at the end of the frame: the old 62-field writer put 金币 at
  // field 7 and 钻石 at field 8, so the client showed exp=金币, 金币=钻石 and
  // had nothing at all in 徽章/积分. Second, the previous "93 field" version
  // pushed those slots out to 66/68/72/75, past the end of the real frame, which
  // is why the top bar kept showing 0 for 金币 and 体力 while 等级 (field 6,
  // before the drift) looked fine. TK_RoleData+0xac is setTowerCoin, not the
  // stage progress the old comment claimed.
  //
  // Fields the MVP does not model go out as zero: the reads are guarded, so a
  // zero simply leaves the client's member at whatever it already had.
  out->WriteU32(static_cast<uint32_t>(role.id));         //  1 setUID
  out->WriteString(role.name);                           //  2 setName
  out->WriteU8(0);                                       //  3 setSex
  out->WriteString("");                                  //  4 setDescription
  out->WriteU32(0);                                      //  5 setClan
  out->WriteU16(role.level);                             //  6 setLevel  +0x68
  out->WriteU64(static_cast<uint64_t>(role.exp));        //  7 setEXP    +0x70
  out->WriteU64(static_cast<uint64_t>(role.gold));       //  8 setCoin   +0x78 金币
  out->WriteU64(role.badge);                             //  9 setReputation +0x80 徽章
  out->WriteU32(static_cast<uint32_t>(role.diamond));    // 10 setGold   +0x88 钻石
  out->WriteU32(0);                                      // 11 setGoldBoune
  out->WriteU32(0);                                      // 12 setGoldUsed
  out->WriteU8(0);                                       // 13 setVipLevel +0xbc
  out->WriteU32(0);                                      // 14 setGoldPay
  out->WriteU16(role.energy);                            // 15 setEnergy +0xc4
  out->WriteU16(role.energy_buy_times);                  // 16 setEnergyBuyTimes
  // 17 setNextEnergyTime is an absolute server timestamp: TK_LayerRoleDetail::
  // tick @0x1d40d04 does max(0, value - SocketClient::getServerTime()) and turns
  // the remainder into mm:ss, so 0 means "no countdown".
  out->WriteU32(NextEnergyTime(role));                   // 17 setNextEnergyTime
  out->WriteU16(0);                                      // 18 setDiscoveryTimes
  out->WriteU32(0);                                      // 19 setNextDscvTime
  // 20 setPVPTimes (+0xf0) is the arena panel's 「剩余次数」. The allowance is 15
  // fights a day (the cap the client's own label hard-codes in
  // PM_ChampionshipFunctionDialog::init @0x1205af4); cs_pvp_fight spends one and
  // pushes the remainder with 0x2784.
  out->WriteU16(ArenaTimesLeft(role, LocalDay(std::time(nullptr))));  // 20 setPVPTimes +0xf0
  out->WriteU16(0);                                      // 21 setPlunderTimes
  out->WriteU8(0);                                       // 22 setRandomPVPTime
  out->WriteU8(0);                                       // 23 setSinglePVPTime
  out->WriteU8(0);                                       // 24 setTitle
  out->WriteU8(0);                                       // 25 setEnCounterFreeNum
  out->WriteU8(0);                                       // 26 (unnamed)
  out->WriteU8(0);                                       // 27 (unnamed)
  out->WriteU16(0);                                      // 28 setDiscoveryBuyTimes
  out->WriteU16(0);                                      // 29 setPvpBuyTimes
  out->WriteU16(0);                                      // 30 setPlunderBuyTimes
  out->WriteU16(role.coin_buy_times);                    // 31 setCoinBuyTimes
  out->WriteU8(0);                                       // 32 setWeiboCount
  out->WriteU32(0);                                      // 33 setNextPvpcvTime
  out->WriteU32(0);                                      // 34 setNextPlundercvTime
  out->WriteU16(0);                                      // 35 setChallengeGodTimes
  out->WriteU16(0);                                      // 36 setChallengePayTimes
  out->WriteU32(0);                                      // 37 (read and dropped)
  out->WriteU32(0);                                      // 38 setHead
  out->WriteU32(0);                                      // 39 setPayInfoId
  out->WriteU8(0);                                       // 40 setPveHasFailed
  out->WriteU8(0);                                       // 41 (function 207 +0x30)
  out->WriteU32(0);                                      // 42 (function 207 +0x3c)
  out->WriteU32(role.union_coin);                        // 43 setUnionCoin  +0x94
  out->WriteU16(role.talent_study_buy_times);            // 44 setTalentstudyBuyTimes
  out->WriteU32(role.resolve_coin);                      // 45 setResolveCoin +0x98
  out->WriteU32(role.honor);                             // 46 setHonor
  out->WriteU32(role.pvp_point);                         // 47 setPvpPoint +0xa0 竞技场奖章
  out->WriteU16(0);                                      // 48 setTeamPkTimes
  out->WriteU16(0);                                      // 49 setTeamPkBuyTimes
  out->WriteU32(0);                                      // 50 setNextTeamPkTime
  out->WriteU32(role.homeland_point);                   // 51 setHomelandPoint
  const Ger* first_fielded = FirstFieldedGer(role);
  out->WriteU16(first_fielded == nullptr
                    ? 0
                    : static_cast<uint16_t>(first_fielded->type_id));  // 52 setFirstGerID
  out->WriteU32(role.ticket);                            // 53 setTicket
  out->WriteU32(role.fly_stone);                         // 54 setFlyStone
  // 55 setRoleRank (+0x1a4) is the 转生 rank, NOT the arena position: the arena
  // panel's 当前排名 is the head of the 0x2A32 list and lives in
  // TK_DataPVPManager+0x18. Writing pvp_rank here (as this used to) left the
  // client believing the role had transmigrated ~2000 times, which hid the whole
  // 训练师RANK flow (PM_LayerFormationMain::init only asks for the conditions when
  // getRoleRank() == 0). Measured on device: TK_RoleData+0x1a4 read back 1996.
  out->WriteU32(role.role_rank);                          // 55 setRoleRank +0x1a4
  out->WriteU32(0);                                      // 56 setsGoldTotalPaid
  out->WriteU8(0);                                       // 57 setsvipLevel
  out->WriteU32(role.practiceland_point);                // 58 setPracticelandScore
  out->WriteU32(0);                                      // 59 setPetCoin
  out->WriteU32(0);                                      // 60 setTowerCoin  +0xac
  out->WriteU32(0);                                      // 61 setLeagueCoin
  out->WriteU32(0);                                      // 62 setCandyCoin
}




void World::WriteGerSnapshot(const Role& role, const Ger& ger, SerBuffer* out) {
  const GerProto* proto = catalog_->FindAnyGer(ger.type_id);
  uint32_t attack = 0;
  uint32_t hp = 0;
  if (proto != nullptr) {
    const BattleActor actor = MakePlayerActor(
        *catalog_, role, *proto, ger.level, ger.intelligence_lv);
    attack = actor.attack;
    hp = actor.max_hp;
  }
  // 16 top-level fields, 78 bytes when every list is empty. The order is the
  // success path of GerData::copyData @0x1fae0a8, which reads one value, stores
  // it through a getter/setter-pointer pair and jumps back for the next one:
  //   u16 gerTypeID(+0x140), u16 gerQuallity(+0x142), u16 gerLevel,
  //   u64 gerAttack(+0x148), u64 gerHpMax(+0x150), u128 gerFightPower(+0x158),
  //   u64 gerExp(+0x168), u64 gerProMean(+0x170),
  //   u16 awake rows (+ n x {u8, u32, u8, u16 m, m x u32}),
  //   u16 damage-rate rows (+ n x {u8, u32, u32}),
  //   u32 skinID(+0x1a4), u32 speed(+0x180), u8 artifactLevel(+0x184),
  //   u8 intelligenceLv(+0x1a8), u64 intelligenceExp(+0x1b0),
  //   u16 destiny rows (+ n x TK_ZItemAttribute::Read = {u8, u8, u32}).
  // The u64 gerID goes first for cs_ger_info, which reads it itself and then
  // calls copyData(buf, true) (the `true` is what skips the uid).
  //
  // This used to be 31 fields / 151 bytes: that list came from a linear scan of
  // the decompiled function, so it counted the duplicated reads on the failure
  // path (the same mistake as the old "93-field" cs_role_info). Every field up
  // to gerExp sits at the same offset either way, which is why the panels looked
  // right, but the tail was 65 bytes too long -- a second spirit's record then
  // started in the middle of the first one. Keep this in sync with
  // tools/vertical_slice.py:read_ger_record.
  out->WriteU64(static_cast<uint64_t>(ger.id));       // uid (cs_ger_info reads this)
  out->WriteU16(static_cast<uint16_t>(ger.type_id));  //  1 gerTypeID
  out->WriteU16(ger.star);                            //  2 gerQuallity
  out->WriteU16(ger.level);                           //  3 gerLevel
  out->WriteU64(attack);                              //  4 gerAttack
  out->WriteU64(hp);                                  //  5 gerHpMax
  // 6 gerFightPower. SerBuffer::ReadUINT128 @0x1128fa0 splits the field into two
  // 64-bit limbs and uint128_t keeps the high limb first, so the value goes into
  // the second half; writing it first made the formation screen show 39.03十亿兆
  // instead of 1512.
  const uint64_t fight_power = static_cast<uint64_t>(attack) * 2 + hp;
  out->WriteU64(0);                                   //    high 64 bits
  out->WriteU64(fight_power);                         //    low 64 bits
  out->WriteU64(ger.exp);                             //  7 gerExp
  out->WriteU64(0);                                   //  8 gerProMean
  // 9 awake rows: one per slot carrying an active skill or a pending recast,
  // {u8 slot, u32 skillID, u8 active, u16 n, n x u32 resetAwakeIDs}. Empty
  // slots are omitted, so the default Ger still emits a single u16 zero here.
  uint16_t awake_rows = 0;
  for (size_t i = 0; i < ger.awake_skill_ids.size(); ++i) {
    if (ger.awake_skill_ids[i] != 0 || !ger.reset_awake_skill_ids[i].empty()) {
      ++awake_rows;
    }
  }
  out->WriteU16(awake_rows);
  for (size_t i = 0; i < ger.awake_skill_ids.size(); ++i) {
    const uint16_t skill_id = ger.awake_skill_ids[i];
    const std::vector<uint16_t>& resets = ger.reset_awake_skill_ids[i];
    if (skill_id == 0 && resets.empty()) continue;
    out->WriteU8(static_cast<uint8_t>(i + 1));
    out->WriteU32(skill_id);
    out->WriteU8(0);
    out->WriteU16(static_cast<uint16_t>(resets.size()));
    for (uint16_t candidate : resets) out->WriteU32(candidate);
  }
  out->WriteU16(0);                                   // 10 damage-rate rows (none)
  out->WriteU32(0);                                   // 11 skinID
  out->WriteU32(proto == nullptr ? 0 : proto->Attribute(27));  // 12 speed
  // 13 artifact level. Level 0 makes the formation screen index the artifact
  // table with -1 (PM_LayerFormationGerEquip::onResetWnd+2576), so keep it at 1.
  out->WriteU8(1);
  // 14/15 资质 level + cumulative exp. The client resolves the level in
  // xml/ger_intelligence/ger_intelligence_level and jumps to the epilogue when
  // the row is missing, so a 0 here renders an empty 资质 page.
  out->WriteU8(ger.intelligence_lv == 0 ? 1 : ger.intelligence_lv);
  out->WriteU64(ger.intelligence_exp);
  out->WriteU16(0);                                   // 16 destiny rows (none)
}

namespace {

uint64_t PlaneCopyUid(uint32_t item_id, uint32_t index) {
  if (index == 0) return static_cast<uint64_t>(item_id);
  return kPlaneCopyUidBase | (static_cast<uint64_t>(item_id) << 16) |
         static_cast<uint64_t>(index & 0xFFFFU);
}

uint32_t ResolvePlaneItemUid(uint64_t uid) {
  if (uid >= kPlaneCopyUidBase) {
    return static_cast<uint32_t>((uid >> 16) & 0xFFFFU);
  }
  if (uid <= 0xFFFFFFFFULL) return static_cast<uint32_t>(uid);
  return 0;
}

// Defined with the other M41 item helpers below; declared here because the bag
// and equip serializers above need the effective ItemData+0x2c rank byte.
uint8_t EffectiveItemRank(const Role& role, const ItemProto* proto,
                          uint32_t item_id);

}  // namespace

void World::WriteItemRecord(uint64_t uid, const ItemStack& stack, uint16_t level,
                           uint8_t rank, uint8_t enchant_type,
                           uint8_t enchant_level, uint16_t up_star,
                           uint8_t legend_level, uint32_t exp, SerBuffer* out) {
  // ItemData::ReadFromItemSteam(buf, b=1) @0x1c91aa8 - sc_item_new reads the u64
  // uid itself, so the record starts at itemID and takes exactly 38 bytes:
  //   u16 itemID, u16 level, u8 rank, u32 number, u32, u32, u8, u8, u8,
  //   u16 upStar, u16 attributeCount(+ (u8,u8,u32) each), u16 skillCount
  //   (+ (u16,u64) each), u16, u16, u64
  // ItemData::ReadFromItemSteam never aborts on a short buffer (a failed read
  // leaves the destination untouched), so an over-long record only showed up
  // with two bag items: the second record started ten bytes early and the client
  // looked up a garbage itemID in sendTheDataToArray.
  (void)uid;
  out->WriteU16(static_cast<uint16_t>(stack.item_id));  //  1 0x28 setItemID
  out->WriteU16(level == 0 ? 1 : level);                //  2 0x2a setItemLevel
  const bool exclusive_tier2 =
      catalog_ != nullptr &&
      (catalog_->FindItem(stack.item_id) != nullptr) &&
      catalog_->FindItem(stack.item_id)->sub_star == 2;
  out->WriteU8(rank);                                   // 3 0x2c setItemRank
  out->WriteU32(stack.count);                           //  4 0x30 setItemNumber
  out->WriteU32(0);                                     //  5 0x4c
  out->WriteU32(exp);                                   //  6 0x5c getExp/setExp
  out->WriteU8(enchant_type);                           //  7 0x60 setEnchantType
  out->WriteU8(enchant_level);                          //  8 0x61 setEnchantLevel
  out->WriteU8(legend_level);                           //  9 0x62 setLegendLevel
  out->WriteU16(up_star != 0 ? up_star : (exclusive_tier2 ? 999 : 0));
  // 10 0x64 setItemUpStar (unstored exclusive Tier-2 items read as 999)
  out->WriteU16(0);                                     // 11 attribute count
  out->WriteU16(0);                                     // 12 skill count
  out->WriteU16(0);                                     // 13 0x6a
  out->WriteU16(0);                                     // 14 0x6c
  out->WriteU64(0);                                     // 15 0x70
}

bool World::IsPlaneSplitItem(uint32_t item_id) const {
  const ItemProto* proto = catalog_ == nullptr ? nullptr : catalog_->FindItem(item_id);
  return proto != nullptr && proto->type == kPlaneEquipItemType;
}

bool World::IsBagCopySplitItem(uint32_t item_id) const {
  if (IsPlaneSplitItem(item_id)) return true;
  const ItemProto* proto = catalog_ == nullptr ? nullptr : catalog_->FindItem(item_id);
  return proto != nullptr && (proto->type == 94 || proto->type == 106);
}

void World::WriteItemBag(const Role& role, SerBuffer* out) {
  const std::vector<ItemStack>& items = role.items;
  // ItemManager::sc_item_bag @0x1cb0094 reads u16 a, u16 b, returns early when
  // a < b and replaces the whole bag when b == 1 (it then calls sc_item_new,
  // which reads the u16 count and one WriteItemRecord per item).
  //
  // Type-105 items are the plane equip/skill materials. PM_LayerPlaneEquipList::
  // onResetWnd counts idle/max copies from the bag CCArray rows that share an
  // item id, and ItemData::getUsed() looks at the row's planeID (+0x50). A single
  // row with number=5 therefore showed "闲置数量:1" and "最大消耗:0" and left the
  // batch compose button disabled. Emit one 1-count row per copy (deterministic
  // synthetic uids after row 0) so the panel's counts match the stack count.
  struct BagRow {
    uint64_t uid = 0;
    ItemStack stack;
  };
  std::vector<BagRow> rows;
  for (const ItemStack& stack : items) {
    if (stack.count == 0) continue;
    if (IsBagCopySplitItem(stack.item_id)) {
      const uint32_t copies = std::min(stack.count, kPlaneCopyMaxRows);
      for (uint32_t i = 0; i < copies; ++i) {
        rows.push_back(BagRow{PlaneCopyUid(stack.item_id, i),
                              ItemStack{stack.item_id, 1}});
      }
    } else {
      rows.push_back(BagRow{static_cast<uint64_t>(stack.item_id), stack});
    }
  }
  const auto count = static_cast<uint16_t>(rows.size());
  out->WriteU16(static_cast<uint16_t>(count + 1));  // a: total, must be >= b
  out->WriteU16(1);                                 // b: 1 = full refresh
  out->WriteU16(count);
  for (const BagRow& row : rows) {
    out->WriteU64(row.uid);
    const ItemEnchantState enchant = role.ItemEnchant(row.stack.item_id);
    const ItemProto* proto = catalog_ == nullptr
                                 ? nullptr
                                 : catalog_->FindItem(row.stack.item_id);
    const uint16_t up_star =
        role.ItemUpStar(row.stack.item_id) != 0
            ? role.ItemUpStar(row.stack.item_id)
            : (proto != nullptr && proto->sub_star == 2 ? 999 : 0);
    const uint8_t rank = EffectiveItemRank(role, proto, row.stack.item_id);
    WriteItemRecord(row.uid, row.stack, role.ItemLevel(row.stack.item_id),
                    rank, enchant.type, enchant.level, up_star,
                    role.ItemLegendLevel(row.stack.item_id),
                    role.ItemExp(row.stack.item_id), out);
  }
}

void World::WriteEquipList(const Role& role, SerBuffer* out) {
  std::vector<const EquipRecord*> rows;
  rows.reserve(role.equips.size());
  for (const auto& [item_id, rec] : role.equips) {
    if (role.FindItem(item_id) == nullptr) continue;
    if (rec.ger_id != kTrainerEquipGerId &&
        role.FindGer(static_cast<int64_t>(rec.ger_id)) == nullptr) {
      continue;
    }
    rows.push_back(&rec);
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const EquipRecord* rec : rows) {
    WriteEquipRecord(role, static_cast<uint64_t>(rec->item_id),
                     static_cast<uint16_t>(rec->item_id), rec->ger_id, rec->pos,
                     out);
  }
}

void World::PushEquips(SessionState* session, bool pre_push) {
  if (session == nullptr) return;
  Role* role = RoleOf(session);
  if (role == nullptr || role->equips.empty()) return;
  SerBuffer frame;
  WriteEquipList(*role, &frame);
  if (frame.size() <= 2) return;
  QueueStatePush(session->id, kScItemEquip, frame.raw(), pre_push);
}

void World::PushBagRefresh(SessionState* session, bool pre_push) {
  if (session == nullptr) return;
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  SerBuffer bag;
  WriteItemBag(*role, &bag);
  QueueStatePush(session->id, kScItemBag, bag.raw(), pre_push);
  PushEquips(session, pre_push);
}

void World::PushItems(SessionState* session, const std::vector<const RewardEntry*>& items,
                      const std::vector<uint32_t>& new_items, bool pre_push) {
  Role* role = RoleOf(session);
  if (role == nullptr || items.empty()) return;
  // A reward list can name the same item twice, and each frame's count has to
  // match the number of records written, so collect the ids first.
  std::vector<uint32_t> created;
  std::vector<uint32_t> grown;
  for (const RewardEntry* entry : items) {
    if (entry == nullptr) continue;
    if (role->FindItem(entry->value) == nullptr) continue;
    if (IsBagCopySplitItem(entry->value)) {
      // A Type-105 stack is announced row-by-row; 0x2975/0x2976 carry only one
      // uid/count, so a full 0x2984 refresh is the only frame that can rebuild
      // the copy rows without duplicating an existing uid.
      PushBagRefresh(session, pre_push);
      return;
    }
    const bool is_new = std::find(new_items.begin(), new_items.end(), entry->value) !=
                        new_items.end();
    std::vector<uint32_t>& bucket = is_new ? created : grown;
    if (std::find(bucket.begin(), bucket.end(), entry->value) != bucket.end()) continue;
    bucket.push_back(entry->value);
  }
  // 0x2975 sc_item_new for a stack the client does not have yet (u16 count + one
  // u64 uid + 38-byte record per stack), 0x2976 sc_item_update for one that is
  // already in its bag (u16 count + one u64 uid + u32 number per stack). Sending
  // an existing uid through 0x2975 again would append the same ItemData to the
  // bag array, and getItemEntityCount sums that array (see kScItemNew), so the
  // 活跃值/背包 counts would drift. Both frames reach a panel that is already open.
  if (!created.empty()) {
    SerBuffer frame;
    frame.WriteU16(static_cast<uint16_t>(created.size()));
    for (uint32_t item_id : created) {
      const ItemStack* stack = role->FindItem(item_id);
      frame.WriteU64(static_cast<uint64_t>(item_id));  // uid (MVP: id as uid)
      const ItemEnchantState enchant = role->ItemEnchant(item_id);
      const ItemProto* proto =
          catalog_ == nullptr ? nullptr : catalog_->FindItem(item_id);
      const uint16_t up_star =
          role->ItemUpStar(item_id) != 0
              ? role->ItemUpStar(item_id)
              : (proto != nullptr && proto->sub_star == 2 ? 999 : 0);
      const uint8_t rank = EffectiveItemRank(*role, proto, item_id);
      WriteItemRecord(static_cast<uint64_t>(item_id), *stack,
                      role->ItemLevel(item_id), rank, enchant.type,
                      enchant.level, up_star,
                      role->ItemLegendLevel(item_id),
                      role->ItemExp(item_id), &frame);
    }
    QueueStatePush(session->id, kScItemNew, frame.raw(), pre_push);
  }
  if (!grown.empty()) {
    SerBuffer frame;
    frame.WriteU16(static_cast<uint16_t>(grown.size()));
    for (uint32_t item_id : grown) {
      const ItemStack* stack = role->FindItem(item_id);
      frame.WriteU64(static_cast<uint64_t>(item_id));  // uid (MVP: id as uid)
      frame.WriteU32(stack->count);
    }
    QueueStatePush(session->id, kScItemUpdate, frame.raw(), pre_push);
  }
}

void World::PushItemCounts(SessionState* session, const std::vector<uint32_t>& item_ids,
                           bool pre_push) {
  // 0x2976 sc_item_update: {u16 count, count x {u64 uid, u32 number}}. The uid is
  // the item id in the MVP (see WriteItemBag). A stack the role ran out of is
  // erased from role.items, so the client would keep its old ItemData forever;
  // announce those uids with 0x297b sc_item_delete_notify instead, which removes
  // the entry from the bag array and the uid map outright.
  Role* role = RoleOf(session);
  if (session == nullptr || role == nullptr || item_ids.empty()) return;
  for (uint32_t item_id : item_ids) {
    if (IsBagCopySplitItem(item_id)) {
      // Same reason as PushItems: a split-copy count change (or deletion) has to
      // rebuild the copy rows, which only the full 0x2984 refresh can do.
      PushBagRefresh(session, pre_push);
      return;
    }
  }
  std::vector<std::pair<uint32_t, uint32_t>> rows;
  std::vector<uint32_t> removed;
  for (uint32_t item_id : item_ids) {
    const ItemStack* stack = role->FindItem(item_id);
    if (stack == nullptr) {
      removed.push_back(item_id);
    } else {
      rows.emplace_back(item_id, stack->count);
    }
  }
  if (!rows.empty()) {
    // The count comes first on the wire, so the rows are collected before writing.
    SerBuffer payload;
    payload.WriteU16(static_cast<uint16_t>(rows.size()));
    for (const auto& [item_id, count] : rows) {
      payload.WriteU64(static_cast<uint64_t>(item_id));
      payload.WriteU32(count);
    }
    QueueStatePush(session->id, kScItemUpdate, payload.raw(), pre_push);
  }
  if (!removed.empty()) {
    SerBuffer payload;
    payload.WriteU16(static_cast<uint16_t>(removed.size()));
    for (uint32_t item_id : removed) payload.WriteU64(static_cast<uint64_t>(item_id));
    QueueStatePush(session->id, kScItemDeleteNotify, payload.raw(), pre_push);
  }
}

void World::PushGerRemoved(SessionState* session, uint64_t ger_uid) {
  // 0x28be sc_ger_del: {u16 count, count x u64 uid}. cs_ger_up_rank gets away with
  // no such frame because sc_ger_up_rank removes the material itself; the 资质
  // reply only carries the new level/exp, so the sacrifice has to be announced.
  if (session == nullptr) return;
  SerBuffer payload;
  payload.WriteU16(1);
  payload.WriteU64(ger_uid);
  QueuePush(session->id, kScGerDel, payload.raw());
}

void World::PushGersNew(SessionState* session, const Role& role,
                        const std::vector<size_t>& indices, bool pre_push) {
  if (session == nullptr || indices.empty()) return;
  SerBuffer payload;
  payload.WriteU16(static_cast<uint16_t>(indices.size()));
  for (size_t index : indices) {
    if (index >= role.gers.size()) continue;
    WriteGerSnapshot(role, role.gers[index], &payload);
  }
  QueueStatePush(session->id, kScGerNewList, payload.raw(), pre_push);
}

void World::PushTaskChange(SessionState* session,
                           std::initializer_list<uint16_t> condition_types, bool boxes,
                           bool pre_push) {
  // The client's task cache is the thing this frame updates (updateTask /
  // deleteTaskByTaskId in PM_TaskSystemInterface::sc_task_notify_change
  // @0x1bfc968), so a socket that never asked for the six lists gets nothing.
  if (session == nullptr || !session->task_info_sent) return;
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  // The wire layout puts the count before the rows, so the states are collected
  // first: `u8 type (ignored), u16 n, n x {u32 id, u8 status, u32 value},
  // u16 removed, removed x u32 id` (PM_TaskServerData::read @0x1bf8110).
  std::vector<std::pair<uint32_t, TaskState>> rows;
  rows.reserve(24);
  for (uint32_t task_id : catalog_->TaskIdsOfType(kTaskTypeDaily)) {
    const TaskProto* task = catalog_->FindTask(task_id);
    if (task == nullptr || task->conditions.empty() || TaskProbeLite(kTaskTypeDaily, task_id)) {
      continue;
    }
    const bool is_box = task_id >= kTaskBoxFirstId && task_id <= kTaskBoxLastId;
    if (is_box) {
      if (!boxes) continue;
    } else if (std::find(condition_types.begin(), condition_types.end(),
                         task->conditions.front().type) == condition_types.end()) {
      continue;
    }
    rows.emplace_back(task_id,
                      EvaluateTask(*role, *catalog_, *task, today,
                                   NanmRankOfRole(role->id)));
  }
  if (rows.empty()) return;
  SerBuffer frame;
  frame.WriteU8(kTaskTypeDaily);
  frame.WriteU16(static_cast<uint16_t>(rows.size()));
  for (const auto& [task_id, state] : rows) {
    frame.WriteU32(task_id);
    frame.WriteU8(ProbedStatus(task_id, state.status));
    frame.WriteU32(state.value);
  }
  frame.WriteU16(0);  // removed ids: this server never deletes a daily row
  QueueStatePush(session->id, kScTaskNotifyChange, frame.raw(), pre_push);
}

void World::PushWorTaskChange(SessionState* session, uint32_t task_id, TaskState state,
                              bool removed, bool pre_push) {
  if (session == nullptr || !session->task_info_sent || task_id == 0) return;
  SerBuffer frame;
  frame.WriteU8(kTaskTypeWor);
  if (removed) {
    frame.WriteU16(0);
    frame.WriteU16(1);
    frame.WriteU32(task_id);
  } else {
    frame.WriteU16(1);
    frame.WriteU32(task_id);
    frame.WriteU8(ProbedStatus(task_id, state.status));
    frame.WriteU32(state.value);
    frame.WriteU16(0);
  }
  QueueStatePush(session->id, kScTaskNotifyChange, frame.raw(), pre_push);
}

void World::PushAchievementChange(
    SessionState* session, std::initializer_list<uint16_t> condition_types) {
  // PM_LayerTaskMain::sc_task_notify_change -> PM_TaskSystemInterface::updateTask
  // updates the achievement list and plays the 成就完成 popup for every row whose
  // status is 3, with no old-status check. Announce each claimable row once per
  // socket: dedupe through SessionState::achievement_claimable, and drop the id
  // when it stops being claimable so a later transition can announce again.
  if (session == nullptr || !session->task_info_sent) return;
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  const uint32_t nanm_rank = NanmRankOfRole(role->id);
  std::vector<std::pair<uint32_t, TaskState>> rows;
  for (uint32_t task_id : catalog_->TaskIdsOfType(kTaskTypeAchievement)) {
    const TaskProto* task = catalog_->FindTask(task_id);
    if (task == nullptr || task->conditions.empty() ||
        TaskProbeLite(kTaskTypeAchievement, task_id)) {
      continue;
    }
    if (std::find(condition_types.begin(), condition_types.end(),
                  task->conditions.front().type) == condition_types.end()) {
      continue;
    }
    const TaskState state =
        EvaluateTask(*role, *catalog_, *task, today, nanm_rank);
    if (state.status == kTaskClaimable) {
      if (session->achievement_claimable.insert(task_id).second) {
        rows.emplace_back(task_id, state);
      }
    } else {
      session->achievement_claimable.erase(task_id);
    }
  }
  if (rows.empty()) return;
  SerBuffer frame;
  frame.WriteU8(kTaskTypeAchievement);
  frame.WriteU16(static_cast<uint16_t>(rows.size()));
  for (const auto& [task_id, state] : rows) {
    frame.WriteU32(task_id);
    frame.WriteU8(ProbedStatus(task_id, state.status));
    frame.WriteU32(state.value);
  }
  frame.WriteU16(0);  // removed ids: achievements are never deleted
  QueueStatePush(session->id, kScTaskNotifyChange, frame.raw(),
                 /*pre_push=*/false);
}

void World::PushGuildWorship(SessionState* session, Guild* guild, bool personal) {
  if (guild == nullptr) return;
  const uint8_t guild_times =
      static_cast<uint8_t>(std::min<uint32_t>(guild->worship_times, 0xFFu));
  SerBuffer family;
  family.WriteU8(guild_times);
  family.WriteU32(guild->worship_reward);
  for (const auto& [session_id, peer] : sessions_) {
    (void)peer;
    const auto it = guild_of_role_.find(peer.role_id);
    if (it == guild_of_role_.end() || it->second != guild->id) continue;
    QueueStatePush(session_id, kScFamilyWorshipFamily, family.raw(), /*pre_push=*/false);
    const auto role_it = roles_.find(peer.role_id);
    const uint32_t fight_reward =
        role_it == roles_.end() ? 0 : role_it->second->worship_fight_reward;
    SerBuffer reward;
    reward.WriteU32(fight_reward);
    QueueStatePush(session_id, kScFamilyWorshipRefreshFightReward, reward.raw(),
                   /*pre_push=*/false);
  }
  if (personal && session != nullptr) {
    Role* role = RoleOf(session);
    if (role == nullptr) return;
    const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
    SerBuffer self;
    self.WriteU8(static_cast<uint8_t>(
        std::min<uint32_t>(role->DailyCounterValue(today, kDailyWorship), 0xFFu)));
    QueueStatePush(session->id, kScFamilyWorshipSelf, self.raw(), /*pre_push=*/false);
  }
}

void World::WriteEquipRecord(const Role& role, uint64_t item_uid,
                             uint16_t item_id, uint64_t ger_id, uint8_t pos,
                             SerBuffer* out) {
  // ItemData::ReadFromEquipSteam(buf, b=0) @0x1ca8a28 - unlike the bag record the
  // equip record carries the uid, the owning ger and the equipment position, and
  // it has no skill list. 49 bytes when attributeCount is zero.
  out->WriteU64(item_uid);  //  0 0x20 setItemUID
  out->WriteU16(item_id);   //  1 0x28 setItemID
  out->WriteU16(role.ItemLevel(item_id));  // 2 0x2a setItemLevel
  const ItemProto* item_proto =
      catalog_ == nullptr ? nullptr : catalog_->FindItem(item_id);
  const bool exclusive_tier2 =
      item_proto != nullptr && item_proto->sub_star == 2;
  out->WriteU8(EffectiveItemRank(role, item_proto, item_id));  // 3 0x2c setItemRank
  out->WriteU64(ger_id);    //  4 0x38 setItemGerID
  out->WriteU8(pos);        //  5 0x48 setItemPos
  out->WriteU32(0);         //  6 0x4c
  out->WriteU32(role.ItemExp(item_id));  // 7 0x5c getExp/setExp
  const ItemEnchantState enchant = role.ItemEnchant(item_id);
  out->WriteU8(enchant.type);   //  8 0x60 setEnchantType
  out->WriteU8(enchant.level);  //  9 0x61 setEnchantLevel
  out->WriteU8(role.ItemLegendLevel(item_id));  // 10 0x62 setLegendLevel
  const uint16_t stored_up_star = role.ItemUpStar(item_id);
  out->WriteU16(stored_up_star != 0
                    ? stored_up_star
                    : (exclusive_tier2 ? 999 : 0));
  // 11 0x64 setItemUpStar (unstored exclusive Tier-2 items read as 999)
  out->WriteU16(0);         // 12 attribute count
  out->WriteU16(0);         // 13 0x6a
  out->WriteU16(0);         // 14 0x6c
  out->WriteU64(0);         // 15 0x70
}

void World::OnVersion(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // Layout read by TK_LayerFirstLogin::onServerMsgRecv for proto 12302:
  //   SkipUINT16, SkipUINT8, ReadUINT16(value), ReadUINT8(result)
  // A zero `result` takes the error branch, so the client never sends
  // cs_account_login - that was the reason the login command never appeared.
  // The handler skips the frame header, reads the command id back out of the
  // buffer, then reads the first payload byte as the result: zero means failure
  // and the client never proceeds to cs_account_login.
  // The client closes the connection right after this reply, which suggests a
  // length mismatch rather than a bad field. PKQ_VERSION_LEN_SWEEP cycles the
  // payload size across reconnects so one run covers several guesses.
  int extra = 0;
  if (const char* sweep = std::getenv("PKQ_VERSION_LEN_SWEEP"); sweep != nullptr) {
    static std::atomic<int> attempt{0};
    static constexpr int kSizes[] = {3, 9, 17, 33, 65};
    extra = kSizes[attempt.fetch_add(1) % (sizeof(kSizes) / sizeof(kSizes[0]))] - 3;
    std::printf("[world] cs_version reply size sweep -> %d bytes\n", 3 + extra);
  }
  out->WriteU8(1);           // result: 1 = ok (client then calls cs_account_login)
  // The u16 is the role level cap. Before login there is no role yet, so this
  // is the rank-0 cap (300); a reconnect that already carries a role reports
  // its 转生-adjusted cap (rank 1 = 600). The shipped 0x300E handlers only read
  // the result byte, but the field stays protocol-accurate.
  const Role* version_role = RoleOf(session);
  out->WriteU16(static_cast<uint16_t>(
      version_role == nullptr ? kRoleBaseMaxLevel : version_role->LevelCap()));
  for (int i = 0; i < extra; ++i) out->WriteU8(0);
}

void World::OnAccountHeart(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // SocketHeartBit::onServerMsgRecv reads one UINT32 (server time) and logs
  // "server time < 0" when it is zero, so an empty payload keeps the missed-heart
  // counter climbing until the client drops to TK_SceneReconnect.
  out->WriteU32(static_cast<uint32_t>(std::time(nullptr)));
}

void World::OnLogin(SessionState* session, SerBuffer* in, SerBuffer* out) {
  std::string account_name;
  // Real TK_LayerFirstLogin::cs_account_login layout (0x01e06d1c):
  //   u32 accid, u32 valid_time, string account, string token, string mac,
  //   u16 server_id, string uni_string, u16 src_type, string qdevid, u32 age.
  // The account name is the third field, not the first. Older test clients sent
  // a bare string payload, so try the real layout first and fall back to it.
  bool parsed_real_layout = false;
  if (in->size() >= 10) {
    uint32_t acc_id = 0;
    uint32_t valid_time = 0;
    std::string candidate;
    if (in->ReadU32(&acc_id) && in->ReadU32(&valid_time) &&
        in->ReadString(&candidate) && !candidate.empty()) {
      bool printable = true;
      for (unsigned char ch : candidate) {
        if (ch < 0x20 || ch > 0x7e) {
          printable = false;
          break;
        }
      }
      if (printable) {
        account_name = candidate;
        parsed_real_layout = true;
      }
    }
  }
  if (!parsed_real_layout) {
    in->ResetRead();
    if (!in->ReadString(&account_name)) account_name.clear();
  }
  if (account_name.empty()) {
    account_name = "guest_" + std::to_string(session->id);
  }

  auto account = repository_->FindAccount(account_name);
  if (!account.has_value()) {
    const std::string token = MakeToken(session->id * 7919 + tick_);
    account = repository_->CreateAccount(account_name, token);
    if (!account.has_value()) {
      out->WriteU16(2);  // 2 = account creation failed
      return;
    }
  }

  auto role = repository_->LoadRoleByAccount(account->id);
  if (!role.has_value()) {
    Role created;
    created.account_id = account->id;
    created.name = account_name;
    created.energy = kEnergyCap;
    created.energy_updated_at = static_cast<int64_t>(std::time(nullptr));
    if (const GerProto* proto = catalog_->FindGer(kStarterTypeId)) {
      Ger starter;
      starter.type_id = proto->type_id;
      starter.star = proto->star;
      created.gers.push_back(starter);
    }
    created.AddItem(kExpPotionItemId, 5);
    created.AddItem(kFormationGemItemId, 1);
    if (!repository_->CreateRole(&created)) {
      out->WriteU16(3);  // 3 = role creation failed
      return;
    }
    if (!created.gers.empty()) {
      // The starter starts in formation slot 1 (schema v53 role_formation).
      created.formation.fill(0);
      created.formation[0] = created.gers.front().id;
      created.formation_dirty = true;
      created.equips[kFormationGemItemId] =
          EquipRecord{kFormationGemItemId,
                      static_cast<uint64_t>(created.gers.front().id), kFormationGemPos};
      created.equips_dirty = true;
      repository_->SaveRole(created);
    }
    role = std::move(created);
  }

  RegenerateEnergy(&*role, std::time(nullptr));
  session->account_id = account->id;
  session->role_id = role->id;
  roles_[role->id] = std::make_shared<Role>(*role);
  EnsureStarterInventory(roles_[role->id].get());
  EnsureDemoMail(roles_[role->id].get());
  // Pays the 竞技场 daily reward of the last day the role fought on (see
  // SettleRoleMailbox) before the client asks for its unread counters.
  SettleRoleMailbox(roles_[role->id].get());

  // Real layout (TK_LayerFirstLogin::sc_account_login): u16 code, then u8 flags.
  // flag1 is read as "role exists" (1): when 0 the client shows the role-create
  // scene even for accounts that already have one.
  out->WriteU16(1);  // 1 = ok
  out->WriteU8(1);   // flag1: role exists -> skip the create-role scene
  // flag2 is read right after flag1 (TK_LayerFirstLogin::sc_account_login at
  // 0x1d07a4c). The two arms are very different: flag2==1 reaches
  // TK_SceneLoading::create(false) at 0x1d07ce0 and enters the game world, while
  // flag2==0 only fires cs_role_info and leaves the client on the server list.
  // flag2==1 reaches TK_SceneLoading::create(false) at 0x1d07ce0, but in
  // practice that scene comes up fully black and the client issues zero requests,
  // so it needs a resource/data handshake we do not serve yet. Keep 0 for now.
  out->WriteU8(0);   // flag2: replay the campaign/starter flow
  out->WriteU8(0);   // flag3
  out->WriteString(account->token);
  WriteRoleSummary(*roles_[role->id], out);
  std::printf("[world] login account=%s role=%lld\n", account_name.c_str(),
              static_cast<long long>(role->id));
}

void World::OnRoleNameCheck(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // TK_SceneRoleCreate::sc_rolename_check reads one UINT8: 1 = name accepted,
  // and on 1 the client immediately fires cs_account_create().
  std::string name;
  const bool read = in->ReadString(&name);
  if (read && !name.empty()) session->pending_role_name = name;
  std::printf("[world] rolename_check name=%s -> 1\n", name.c_str());
  out->WriteU8(1);
}

void World::OnAccountCreate(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // The name was chosen in cs_rolename_check; this request carries no fields.
  // sc_account_create reads one UINT8 and, on 1, asks for the starter spirit.
  Role* role = RoleOf(session);
  if (role != nullptr && !session->pending_role_name.empty() &&
      role->name != session->pending_role_name) {
    role->name = session->pending_role_name;
    repository_->SaveRole(*role);
  }
  std::printf("[world] account_create role=%lld name=%s -> 1\n",
              static_cast<long long>(session->role_id),
              role == nullptr ? "?" : role->name.c_str());
  out->WriteU8(1);
}

void World::OnRoleSelectGer(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_role_select_ger carries the chosen starter's type id (u16). Both real
  // senders write the actual type id: PM_LayerSelectMonster::cs_role_select_ger
  // @0x018e8ce8 sends `+0x460` (initialized by init() from getSpecailID to one
  // of 5100/5120/5020/5130), and TK_SceneRoleCreate / PM_LayerCampaign send the
  // chooseger type id directly. sc_role_select_ger reads one UINT8; on 1 the
  // client asks for cs_role_info + cs_ger_info + cs_ger_pos_list and leaves the
  // create scene.
  Role* role = RoleOf(session);
  uint16_t type_id = 0;
  // Old probe senders (tools/frida_poll_select_ger.py) send 0 or 2 without going
  // through the spirit selector. A ger with type_id 0 makes the client consider
  // the role spiritless and re-enter login in a loop, so treat values below
  // 1000 as "use the default starter" - which for a selected trainer
  // specialization is the same type id PM_LayerSelectMonster preselects.
  if (!in->ReadU16(&type_id) || type_id < 1000) {
    type_id = role == nullptr
                  ? static_cast<uint16_t>(kStarterTypeId)
                  : DefaultStarterTypeIdForTrainerSpecial(
                        role->trainer_special_id);
  }
  if (role != nullptr) {
    if (const GerProto* proto = catalog_->FindGer(type_id)) {
      // The role is created with a default starter, so gating this on
      // gers.empty() silently ignored the player's pick and never persisted it.
      // A role that has not been through the picker has exactly the one default
      // spirit, so replace that instead.
      if (role->gers.size() <= 1) {
        role->gers.clear();
        Ger starter;
        starter.type_id = proto->type_id;
        starter.star = proto->star;
        role->gers.push_back(starter);
        role->formation.fill(0);
        role->formation_dirty = true;
        repository_->SaveRole(*role);  // assigns the new ger rowid
        if (!role->gers.empty()) {
          role->formation.fill(0);
          role->formation[0] = role->gers.front().id;
          role->formation_dirty = true;
          repository_->SaveRole(*role);
        }
      }
    }
  }
  std::printf("[world] role_select_ger role=%lld type=%u -> 1\n",
              static_cast<long long>(session->role_id), static_cast<unsigned>(type_id));
  out->WriteU8(1);
}

void World::OnHistGetList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  // TK_MailData::sc_hist_get_list (0x1d813b8):
  //   u8  type (1..5; anything else trips cc_assert_script_compatible)
  //   u8  clear_first (non-zero -> TK_MailsOperator::removeAll)
  //   u16 count -> TK_MailsOperator::insertHist reads its own u16 count
  //   u16 unread count
  // The request carries the mail type, so echo it; an empty list is safe because
  // insertHist returns immediately when its count is zero.
  uint8_t type = 4;
  (void)in->ReadU8(&type);
  if (type < 1 || type > 5) type = 4;
  out->WriteU8(type);  // mail type
  out->WriteU8(0);     // do not clear the existing list
  out->WriteU16(0);    // zero mails
  out->WriteU16(0);    // zero unread
}

void World::OnRoleInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(1);
    return;
  }
  // Full 93-field snapshot, NO status byte: TK_RoleData::sc_role_info @0x1e38450
  // starts straight with ReadUINT32 (uid) at 0x1e38488 -- the prologue contains
  // no skip or u8 read, and the dispatcher hands it the payload position (the
  // same position at which sc_mail_info's own u8 status lands correctly). The
  // leading u8 this reply used to carry shifted the whole frame by one byte, so
  // the client read the uid as 0 and the name length as 0x0100: that is why the
  // top bar showed 等级 300 / garbage 钻石 ever since the first slice.
  WriteRoleSnapshot(*role, out);
  // The snapshot has no energy-cap slot (the client keeps it in TK_RoleData+0x100
  // and fills it from sc_role_base_config 0x27CB, which the client never asks for
  // and does not dispatch when pushed -- see the 0x27CB note in world.hpp), so all
  // this push does is rebuild the 体力 label from the snapshot's value.
  PushEnergy(session);
}

void World::OnRoleSuggestOpen(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_role_suggest_open (0x2794) is empty; sc_role_suggest_open 0x2795 carries
  // one u8 that PM_FeedBackInterface stores at +0x21 and its allowShow()/getIsOpen()
  // return to the function-list filter. The shipped server has no maintenance
  // switch for 联系GM, so the panel is always open.
  out->WriteU8(1);
  std::printf("[world] feedback open=1 session=%llu\n",
              static_cast<unsigned long long>(session == nullptr ? 0 : session->id));
}

void World::OnRoleSuggest(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_role_suggest (0x2796) writes two length-prefixed strings through
  // SerBuffer::Write: {string title, string content}. PM_FeedBackInterface::
  // sc_role_suggest (0x2797) reads one u8: 0 means accepted (the client then
  // stamps FeedBackTime with server time), any other byte is a refusal. The
  // client checks title/content non-empty before sending; mirror that and keep
  // the same 600s window per role on the server. Rows are persisted in the v50
  // `feedback` table so a restart neither forgets a report nor reopens the window.
  std::string title;
  std::string content;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadString(&title) || !in->ReadString(&content) ||
      title.empty() || content.empty()) {
    out->WriteU8(kFeedbackRefused);
    std::printf("[world] feedback refused invalid payload role=%lld\n",
                role == nullptr ? 0LL : static_cast<long long>(role->id));
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const std::optional<int64_t> last = repository_->LastFeedbackAt(role->id);
  if (last.has_value() && now - *last < kFeedbackCooldownSeconds) {
    out->WriteU8(kFeedbackRefused);
    std::printf("[world] feedback refused cooldown role=%lld left=%llds\n",
                static_cast<long long>(role->id),
                static_cast<long long>(kFeedbackCooldownSeconds - (now - *last)));
    return;
  }
  if (!repository_->SaveFeedback(role->id, title, content, now)) {
    out->WriteU8(kFeedbackRefused);
    std::printf("[world] feedback store failed role=%lld\n",
                static_cast<long long>(role->id));
    return;
  }
  out->WriteU8(kFeedbackAccepted);
  std::printf("[world] feedback stored role=%lld title=%zu content=%zu\n",
              static_cast<long long>(role->id), title.size(), content.size());
}

void World::OnRoleCanTransmigration(SessionState* session, SerBuffer* in,
                                       SerBuffer* out) {
  (void)in;  // cs_role_can_transmigration has an empty body
  // sc_role_can_transmigration @0x1f3b130: seven u32 into TK_RoleData+0x1a8..+0x1c0.
  // The panel prints three of them as (have/need) pairs and copies canRank into
  // its own +0x208, which gates the confirm button.
  const Role* role = RoleOf(session);
  const uint32_t cleared_normal = role == nullptr ? 0 : ClearedDungeonsOnPage(*catalog_, *role, 1);
  const uint32_t cleared_hard = role == nullptr ? 0 : ClearedDungeonsOnPage(*catalog_, *role, 2);
  const uint32_t level = role == nullptr ? 0 : role->level;
  const uint32_t rank = role == nullptr ? 0 : role->role_rank;
  const bool can = rank == 0 && level >= kRoleRankNeedLevel &&
                   cleared_normal >= kRoleRankNeedNormal;
  out->WriteU32(can ? 1 : 0);       // +0x1a8 canRoleRank
  out->WriteU32(cleared_normal);    // +0x1ac battleNormal
  out->WriteU32(cleared_hard);      // +0x1b0 battleHard
  out->WriteU32(kRoleRankNeedLevel);   // +0x1b4 needLevel
  out->WriteU32(kRoleRankNeedGer);     // +0x1b8 needGer
  out->WriteU32(kRoleRankNeedNormal);  // +0x1bc needNormal
  out->WriteU32(0);                    // +0x1c0 needHard (no hard-page gate)
  std::printf("[world] role can_transmigration role=%lld rank=%u level=%u/%u "
              "normal=%u/%u hard=%u can=%d\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id), rank, level,
              kRoleRankNeedLevel, cleared_normal, kRoleRankNeedNormal, cleared_hard,
              can ? 1 : 0);
}

void World::OnRoleDoTransmigration(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_role_do_transmigration has an empty body
  // sc_role_do_transmigration @0x1f3af80 reads one u32; 1 is the only value that
  // moves the client to "transmigrated" (it then sets getRoleRank()=1 and
  // re-requests cs_battle_progress, which is what re-renders the chapter list and
  // the 道馆 gate). Everything else just shows a message.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU32(kTransmigrationRefused);
    return;
  }
  const uint32_t cleared_normal = ClearedDungeonsOnPage(*catalog_, *role, 1);
  const bool can = role->role_rank == 0 && role->level >= kRoleRankNeedLevel &&
                   cleared_normal >= kRoleRankNeedNormal;
  if (!can) {
    out->WriteU32(kTransmigrationRefused);
    std::printf("[world] role do_transmigration role=%lld refused rank=%u level=%u/%u "
                "normal=%u/%u\n",
                static_cast<long long>(role->id), role->role_rank, role->level,
                kRoleRankNeedLevel, cleared_normal, kRoleRankNeedNormal);
    return;
  }
  role->role_rank += 1;
  // 转生 real rules: level back to 1, exp cleared, cap +300 (300 -> 600).
  // Save before answering so a crash right after the reply cannot lose it, and
  // pre-push the two role fields the client caches (0x277B level / 0x277C exp)
  // so the role panel, main HUD and 成长/训练师 pages rebuild with the new level
  // instead of keeping the pre-转生 300 until the next relog.
  role->level = 1;
  role->exp = 0;
  repository_->SaveRole(*role);
  SerBuffer exp_frame;
  exp_frame.WriteU64(role->exp);
  QueueStatePush(session->id, kScRoleUpdateExp, exp_frame.raw(), /*pre_push=*/true);
  SerBuffer level_frame;
  level_frame.WriteU16(role->level);
  QueueStatePush(session->id, kScRoleUpdateLevel, level_frame.raw(), /*pre_push=*/true);
  out->WriteU32(kTransmigrationOk);
  std::printf("[world] role do_transmigration role=%lld rank 0 -> %u level 300 -> 1 "
              "cap=%u\n",
              static_cast<long long>(role->id), role->role_rank, role->LevelCap());
}

void World::OnGerInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(1);
    return;
  }
  // Real prefix (TK_GerManager::sc_ger_info @0x1eaf2c8): u16 a, u16 b, u16
  // count, then per spirit u64 uid followed by GerData::copyData's 31 fields.
  // A stray leading u8 here shifted every field by one byte: the client read
  // count as 0, never created a GerData, and the formation screen crashed on
  // the null team entry.
  out->WriteU16(0);   // a
  out->WriteU16(0);   // b (b <= a required by the client)
  out->WriteU16(static_cast<uint16_t>(role->gers.size()));
  for (const Ger& ger : role->gers) {
    WriteGerSnapshot(*role, ger, out);
  }
}

void World::OnGerIntelligencePreview(SessionState* session, SerBuffer* in,
                                        SerBuffer* out) {
  // cs_ger_intelligence_up_preview (0x2902) body is one u64 gerUID. The reply has
  // to start with that same uid: sc_ger_intelligence_up_preview @0x1ea35a4 does
  // `getGerDataByUID(uid)` and then dereferences the result+0x120 without a null
  // check, which is why the zero-filled stub reply crashed the client at fault
  // 0x120 the moment 详情 was tapped.
  uint64_t ger_uid = 0;
  Role* role = RoleOf(session);
  if (!in->ReadU64(&ger_uid)) {
    out->WriteU64(0);
    out->WriteU16(0);
    return;
  }
  const Ger* owned = nullptr;
  if (role != nullptr) {
    for (const Ger& ger : role->gers) {
      if (static_cast<uint64_t>(ger.id) == ger_uid) owned = &ger;
    }
  }
  // Rows are the attribute bonus the spirit's 资质 level grants. The client only
  // renders what it is given (PM_LayerGerIntelligenceDetail::updateList builds
  // one PM_NodeGerIntelligenceDetail per row, whose name comes from
  // ItemManager::getItemAttributeCommon(getType) and whose number from
  // NSGameHelper::getAttributeString(getValue)), so the row set is the server's
  // model: the two stats this server actually simulates, 攻击 and 生命, scaled by
  // the level's `attr_addition` (万分比, 100 = +1%).
  //
  //
  // The id in the row is the *server* attribute id: TK_ZItemAttribute::Read
  // @0x1d91684 runs it through PM_DataHelper::serverAttrToClientAttr (a 30-pair
  // table over 2..29, 61/62) and the result is what the row looks up in
  // xml/description/itematrribute.xml. So 攻击 is server 2 -> client 1 and 生命
  // is server 3 -> client 2; shipping the client ids directly mapped 2 to 1 and
  // printed "攻击" twice (measured on device 2026-11-12).
  constexpr uint8_t kServerAttrAttack = 2;
  constexpr uint8_t kServerAttrHp = 3;
  uint32_t attack_gain = 0;
  uint32_t hp_gain = 0;
  if (owned != nullptr) {
    const uint32_t per_ten_thousand = catalog_->GerIntelligenceAttr(owned->intelligence_lv);
    const GerProto* proto = catalog_->FindGer(owned->type_id);
    if (per_ten_thousand != 0 && proto != nullptr) {
      const uint32_t attack = ScaleStat(proto->attack, owned->level);
      const uint32_t hp = ScaleStat(proto->hp, owned->level);
      attack_gain =
          static_cast<uint32_t>(static_cast<uint64_t>(attack) * per_ten_thousand / 10000u);
      hp_gain = static_cast<uint32_t>(static_cast<uint64_t>(hp) * per_ten_thousand / 10000u);
    }
  }
  out->WriteU64(ger_uid);
  out->WriteU16(static_cast<uint16_t>((attack_gain != 0 ? 1 : 0) + (hp_gain != 0 ? 1 : 0)));
  if (attack_gain != 0) {
    out->WriteU8(0);                  // slotIndex, unused for spirits
    out->WriteU8(kServerAttrAttack);  // -> client 1 (攻击)
    out->WriteU32(attack_gain);
  }
  if (hp_gain != 0) {
    out->WriteU8(0);
    out->WriteU8(kServerAttrHp);  // -> client 2 (生命)
    out->WriteU32(hp_gain);
  }
  std::printf("[world] ger intelligence preview role=%lld uid=%llu owned=%d level=%u "
              "rows=%u attack+%u hp+%u\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              static_cast<unsigned long long>(ger_uid), owned != nullptr ? 1 : 0,
              owned == nullptr ? 0 : owned->intelligence_lv,
              static_cast<unsigned>((attack_gain != 0 ? 1 : 0) + (hp_gain != 0 ? 1 : 0)),
              attack_gain, hp_gain);
}

namespace {

// Level curve used by the 升级 slice until the real table is identified.
// Deliberately simple and monotonic: every level costs more than the last.
uint32_t GerExpForLevel(uint16_t level) {
  return 100u + static_cast<uint32_t>(level) * 50u;
}

Ger* FindGerById(Role* role, uint64_t uid) {
  if (role == nullptr) return nullptr;
  for (Ger& ger : role->gers) {
    if (static_cast<uint64_t>(ger.id) == uid) return &ger;
  }
  return nullptr;
}

}  // namespace

void World::OnGerEat(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_ger_eat (0x28b6) {u64 gerUID, u32 berryItemId, u32 count} ->
  // sc_ger_eat (0x28b7) {u8 status, u64 gerUID}.  Status 1 is the only value the
  // client treats as success (every other branch just shows a message), so a
  // rejection answers 2 with the uid echoed.
  uint64_t ger_uid = 0;
  uint32_t item_id = 0;
  uint32_t count = 0;
  Role* role = RoleOf(session);
  if (!in->ReadU64(&ger_uid) || !in->ReadU32(&item_id) || !in->ReadU32(&count)) {
    out->WriteU8(2);
    out->WriteU64(ger_uid);
    return;
  }
  Ger* ger = FindGerById(role, ger_uid);
  uint8_t status = 1;
  uint64_t gained = 0;
  if (ger == nullptr || count == 0) {
    status = 2;
  } else if (!role->ConsumeItem(item_id, count)) {
    // Not enough of the berry, or the stack is not a berry at all: the client
    // greys the button out in that case, so this only fires on a bad request.
    status = 2;
  } else {
    const uint64_t exp = static_cast<uint64_t>(count) * kGerExpPerBerry;
    uint64_t total = static_cast<uint64_t>(ger->exp) + exp;
    gained = exp;
    while (ger->level < kGerMaxLevel && total >= GerExpForLevel(ger->level)) {
      total -= GerExpForLevel(ger->level);
      ger->level = static_cast<uint16_t>(ger->level + 1);
    }
    if (ger->level >= kGerMaxLevel) total = 0;
    ger->exp = static_cast<uint32_t>(total);
    repository_->SaveRole(*role);
    PushAchievementChange(session, {kTaskConditionFightPower});
  }
  out->WriteU8(status);
  out->WriteU64(ger_uid);
  std::printf("[world] ger eat role=%lld uid=%llu item=%u n=%u status=%u "
              "level=%u exp=%u +%llu\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              static_cast<unsigned long long>(ger_uid), item_id, count, status,
              ger == nullptr ? 0 : ger->level, ger == nullptr ? 0 : ger->exp,
              static_cast<unsigned long long>(gained));
}

void World::OnGerUpRank(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_ger_up_rank (0x28b8) {u64 gerUID, u64 materialGerUID} ->
  // sc_ger_up_rank (0x28b9) {u8 status, u64 gerUID, u64 materialGerUID}.
  // On status 1 the client drops the material locally (removeGerByUID) and
  // re-requests cs_ger_detail for the surviving spirit, so the reply has to
  // carry both uids or the panel keeps showing the old star.
  uint64_t ger_uid = 0;
  uint64_t material_uid = 0;
  Role* role = RoleOf(session);
  if (!in->ReadU64(&ger_uid) || !in->ReadU64(&material_uid)) {
    out->WriteU8(2);
    out->WriteU64(ger_uid);
    out->WriteU64(material_uid);
    return;
  }
  Ger* ger = FindGerById(role, ger_uid);
  Ger* material = material_uid == 0 ? nullptr : FindGerById(role, material_uid);
  uint8_t status = 1;
  if (ger == nullptr || material == nullptr || material == ger ||
      material->type_id != ger->type_id || material->star != ger->star) {
    // 0x28b8's reply only carries a status byte, so the exact error code the
    // client expects for each rejection is not known yet; 2 is the generic
    // "cannot rank up" branch.
    status = 2;
  } else {
    if (role != nullptr) {
      role->gers.erase(std::remove_if(role->gers.begin(), role->gers.end(),
                                      [material_uid](const Ger& g) {
                                        return static_cast<uint64_t>(g.id) ==
                                               material_uid;
                                      }),
                       role->gers.end());
    }
    ger->star = static_cast<uint8_t>(ger->star + 1);
    repository_->SaveRole(*role);
    PushAchievementChange(session, {kTaskConditionFightPower});
  }
  out->WriteU8(status);
  out->WriteU64(ger_uid);
  out->WriteU64(material_uid);
  std::printf("[world] ger up_rank role=%lld uid=%llu material=%llu status=%u "
              "star=%u\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              static_cast<unsigned long long>(ger_uid),
              static_cast<unsigned long long>(material_uid), status,
              ger == nullptr ? 0 : ger->star);
}

void World::OnGerUpIntelligence(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_ger_up_intelligence (0x2900) {u64 gerUID, u64 materialGerUID, u32 itemId} ->
  // sc_ger_up_intelligence (0x2901) {u8 status, [u64 gerUID, u8 intelligenceLv,
  // u64 intelligenceExp] when status == 0}.
  //
  // The model (M18_GROWTH.md §4.2) is the one the panel itself spells out:
  //   * ten of item 0x4f66 (20326) are the cost -- PM_NodeGerIntelligence::
  //     onResetWnd prints "%d/10" and PM_DataHelper::canIntelligenceUp refuses
  //     below ten;
  //   * the sacrificed spirit (the second card slot) contributes its own 资质
  //     exp as fuel, multiplied by the exp item in the third slot
  //     (xml/ger_intelligence/ger_intelligence_item exp_addition, 万分比: 20327
  //     = +5000, 20328 = +10000 -> x1.5 / x2.0);
  //   * the level is then looked up from the total exp in
  //     xml/ger_intelligence/ger_intelligence_level, whose `exp` column is a
  //     cumulative threshold.
  uint64_t ger_uid = 0;
  uint64_t material_uid = 0;
  uint32_t item_id = 0;
  Role* role = RoleOf(session);
  if (!in->ReadU64(&ger_uid) || !in->ReadU64(&material_uid) || !in->ReadU32(&item_id)) {
    out->WriteU8(1);
    return;
  }
  Ger* ger = FindGerById(role, ger_uid);
  Ger* material = material_uid == 0 ? nullptr : FindGerById(role, material_uid);
  const uint32_t item_exp = catalog_->GerIntelligenceItemExp(item_id);
  const uint32_t max_level = catalog_->ger_intelligence_levels() == 0
                                 ? 1
                                 : static_cast<uint32_t>(catalog_->ger_intelligence_levels());
  uint8_t status = 0;
  uint64_t gained = 0;
  if (ger == nullptr) {
    status = 1;  // the panel's target spirit is gone
  } else if (material == nullptr || material == ger) {
    status = 2;  // no sacrificed spirit chosen (or the same one)
  } else if (ger->intelligence_lv >= max_level) {
    status = 3;  // already at the table's last row
  } else if (item_exp == 0) {
    status = 4;  // the third slot does not hold an 资质 exp item
  } else if (const ItemStack* stack = role->FindItem(kGerIntelligenceMaterialItemId);
             stack == nullptr || stack->count < kGerIntelligenceMaterialCount) {
    status = 5;  // fewer than ten 资质道具
  } else if (const ItemStack* stack = role->FindItem(item_id);
             stack == nullptr || stack->count == 0) {
    status = 6;  // the exp item is not in the bag
  } else {
    // Fuel = the sacrificed spirit's own 资质 exp, amplified by the exp item's
    // 万分比 (exp_addition * 0.0001 + 1.0 in onResetWnd's projection).
    gained = static_cast<uint64_t>(material->intelligence_exp) * (10000u + item_exp) / 10000u;
    if (gained == 0) gained = 1;  // a fresh spirit still moves the bar
    role->ConsumeItem(kGerIntelligenceMaterialItemId, kGerIntelligenceMaterialCount);
    role->ConsumeItem(item_id, 1);
    ger->intelligence_exp += gained;
    const uint8_t level = catalog_->GerIntelligenceLevelForExp(ger->intelligence_exp);
    ger->intelligence_lv = level == 0 ? 1 : level;
    // The sacrifice is consumed: drop it in memory (SaveGers reconciles the rows)
    // and tell the client, which cannot know it from the reply alone.
    role->gers.erase(std::remove_if(role->gers.begin(), role->gers.end(),
                                    [material_uid](const Ger& g) {
                                      return static_cast<uint64_t>(g.id) == material_uid;
                                    }),
                     role->gers.end());
    repository_->SaveRole(*role);
    PushItemCounts(session, {kGerIntelligenceMaterialItemId, item_id});
    PushGerRemoved(session, material_uid);
    PushAchievementChange(session, {kTaskConditionFightPower});
  }
  out->WriteU8(status);
  if (status == 0) {
    out->WriteU64(ger_uid);
    out->WriteU8(ger->intelligence_lv);
    out->WriteU64(ger->intelligence_exp);
  }
  std::printf("[world] ger up_intelligence role=%lld uid=%llu material=%llu item=%u "
              "status=%u level=%u exp=%llu +%llu\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              static_cast<unsigned long long>(ger_uid),
              static_cast<unsigned long long>(material_uid), item_id, status,
              ger == nullptr ? 0 : ger->intelligence_lv,
              static_cast<unsigned long long>(ger == nullptr ? 0 : ger->intelligence_exp),
              static_cast<unsigned long long>(gained));
}

namespace {

uint64_t CombineNextSeed(Role* role, uint64_t serial);

bool AwakeCostsAffordable(const Role& role,
                          const std::vector<AwakeConsumeItemProto>& items,
                          uint64_t multiplier) {
  for (const AwakeConsumeItemProto& item : items) {
    const uint64_t amount = static_cast<uint64_t>(item.item_num) * multiplier;
    switch (item.item_type_id) {
      case 20007:
        if (role.gold < 0 || static_cast<uint64_t>(role.gold) < amount) return false;
        break;
      case 20008:
        if (role.diamond < 0 || static_cast<uint64_t>(role.diamond) < amount) return false;
        break;
      case 20006:
        if (role.badge < amount) return false;
        break;
      case 20041:
        if (role.pvp_point < amount) return false;
        break;
      default: {
        if (amount > 0xFFFFFFFFULL) return false;
        const ItemStack* stack = role.FindItem(item.item_type_id);
        if (stack == nullptr || stack->count < static_cast<uint32_t>(amount)) return false;
        break;
      }
    }
  }
  return true;
}

// Deducts a validated awake cost. `gold_changed` covers the 金币 field (0x277D
// PushCurrency), `bag_ids` lists normal stacks to announce.
bool AwakePayCosts(Role* role, const std::vector<AwakeConsumeItemProto>& items,
                   uint64_t multiplier, bool* gold_changed,
                   std::vector<uint32_t>* bag_ids) {
  if (!AwakeCostsAffordable(*role, items, multiplier)) return false;
  for (const AwakeConsumeItemProto& item : items) {
    const uint64_t amount = static_cast<uint64_t>(item.item_num) * multiplier;
    switch (item.item_type_id) {
      case 20007:
        role->gold -= static_cast<int64_t>(amount);
        *gold_changed = true;
        break;
      case 20008:
        role->diamond -= static_cast<int64_t>(amount);
        *gold_changed = true;
        break;
      case 20006:
        role->badge -= amount;
        *gold_changed = true;
        break;
      case 20041:
        role->pvp_point -= static_cast<uint32_t>(amount);
        *gold_changed = true;
        break;
      default:
        role->ConsumeItem(item.item_type_id, static_cast<uint32_t>(amount));
        if (std::find(bag_ids->begin(), bag_ids->end(), item.item_type_id) ==
            bag_ids->end()) {
          bag_ids->push_back(item.item_type_id);
        }
        break;
    }
  }
  return true;
}

std::vector<uint16_t> RollAwakeCandidates(const Catalog& catalog, Role* role,
                                          uint64_t serial, size_t count,
                                          uint16_t exclude_id = 0) {
  std::vector<uint16_t> pool;
  pool.reserve(catalog.awake_skills().size());
  for (const AwakeSkillProto& skill : catalog.awake_skills()) {
    if (exclude_id != 0 && skill.id == exclude_id) continue;
    pool.push_back(skill.id);
  }
  std::mt19937_64 rng(CombineNextSeed(role, serial));
  std::shuffle(pool.begin(), pool.end(), rng);
  if (count < pool.size()) pool.resize(count);
  return pool;
}

}  // namespace

void World::OnAwakeGer(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_awake_ger (0x5079) {u64 gerUID, u8 slot} -> sc_awake_ger (0x507A)
  // {u8 status, u32 skillID, u64 gerUID, u8 slot}.
  // Activation rules come from xml/description/awakeunlock (class selected by
  // sub_star > 0 -> super, megaGer whitelist -> mega, else regular) and
  // xml/item/AwakeConsume (ConsumeSameGerNum duplicates + item costs).
  uint64_t ger_uid = 0;
  uint8_t slot = 0;
  Role* role = RoleOf(session);
  uint8_t status = 1;
  uint32_t skill_id = 0;
  bool gold_changed = false;
  std::vector<uint32_t> bag_ids;
  std::vector<uint64_t> removed_uids;
  if (!in->ReadU64(&ger_uid) || !in->ReadU8(&slot)) {
    status = 2;
  } else if (slot == 0 || slot > 5) {
    status = 3;
  } else if (role == nullptr) {
    status = 2;
  } else if (Ger* ger = FindGerById(role, ger_uid); ger == nullptr) {
    status = 2;
  } else {
    const uint8_t max_slots = catalog_->AwakeMaxSkills(static_cast<uint16_t>(ger->type_id));
    uint8_t next_slot = 1;
    while (next_slot <= 5 && ger->awake_skill_ids[next_slot - 1] != 0) ++next_slot;
    const uint8_t class_id = catalog_->AwakeClassOf(static_cast<uint16_t>(ger->type_id));
    const AwakeLevelConsumeProto* consume =
        catalog_->FindAwakeConsume(class_id, slot);
    const uint8_t unlock_rank =
        catalog_->AwakeUnlockRank(static_cast<uint16_t>(ger->type_id), slot);
    std::vector<uint64_t> duplicates;
    if (slot > max_slots || slot != next_slot || consume == nullptr) {
      status = 3;
    } else if (ger->star < unlock_rank) {
      status = 4;
    } else {
      if (consume->consume_same_ger_num != 0) {
        for (const Ger& other : role->gers) {
          if (other.id == ger->id || other.type_id != ger->type_id) continue;
          const bool fielded =
              std::find(role->formation.begin(), role->formation.end(), other.id) !=
              role->formation.end();
          if (!fielded) duplicates.push_back(static_cast<uint64_t>(other.id));
        }
        std::sort(duplicates.begin(), duplicates.end());
        if (duplicates.size() < consume->consume_same_ger_num) status = 5;
      }
    }
    if (status == 1 && !AwakeCostsAffordable(*role, consume->items, 1)) status = 5;
    if (status == 1) {
      const std::vector<uint16_t> pool = RollAwakeCandidates(
          *catalog_, role, ++next_combine_serial_, 1);
      if (pool.empty()) {
        status = 3;
      } else {
        skill_id = pool.front();
        // Mutate the target before erasing duplicates: erasing invalidates
        // vector iterators/references to other elements in role->gers.
        ger->awake_skill_ids[slot - 1] = static_cast<uint16_t>(skill_id);
        ger->reset_awake_skill_ids[slot - 1].clear();
        AwakePayCosts(role, consume->items, 1, &gold_changed, &bag_ids);
        const size_t remove_count = std::min<size_t>(
            consume->consume_same_ger_num, duplicates.size());
        removed_uids.assign(duplicates.begin(), duplicates.begin() + remove_count);
        role->gers.erase(
            std::remove_if(role->gers.begin(), role->gers.end(),
                           [&removed_uids](const Ger& g) {
                             return std::find(removed_uids.begin(), removed_uids.end(),
                                              static_cast<uint64_t>(g.id)) !=
                                    removed_uids.end();
                           }),
            role->gers.end());
        repository_->SaveRole(*role);
        if (gold_changed) PushCurrency(session);
        PushItemCounts(session, bag_ids);
        for (uint64_t removed : removed_uids) PushGerRemoved(session, removed);
        PushAchievementChange(session, {kTaskConditionFightPower});
      }
    }
  }
  out->WriteU8(status);
  if (status == 1) {
    out->WriteU32(skill_id);
    out->WriteU64(ger_uid);
    out->WriteU8(slot);
  }
  std::printf("[world] awake_ger role=%lld uid=%llu slot=%u status=%u skill=%u\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              static_cast<unsigned long long>(ger_uid), slot, status, skill_id);
}

void World::OnAwakeRecastGer(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_awake_recast_ger (0x507B) {u64 gerUID, u8 slot, u8 count} -> 0x507C
  // {u8 status, u16 count, count x u32 skillID, u64 gerUID, u8 slot}.
  // A recast keeps the active skill and replaces the slot's pending candidate
  // list. The cost is ResetAwakeConsume's row for the slot, multiplied by the
  // requested candidate count.
  uint64_t ger_uid = 0;
  uint8_t slot = 0;
  uint8_t count = 0;
  Role* role = RoleOf(session);
  uint8_t status = 1;
  std::vector<uint16_t> candidates;
  bool gold_changed = false;
  std::vector<uint32_t> bag_ids;
  std::vector<AwakeConsumeItemProto> costs;
  if (!in->ReadU64(&ger_uid) || !in->ReadU8(&slot) || !in->ReadU8(&count)) {
    status = 2;
  } else if (slot == 0 || slot > 5) {
    status = 3;
  } else if (role == nullptr) {
    status = 2;
  } else if (Ger* ger = FindGerById(role, ger_uid); ger == nullptr) {
    status = 2;
  } else if (ger->awake_skill_ids[slot - 1] == 0) {
    status = 3;
  } else if (count == 0 || count > 20 ||
             count > catalog_->awake_skills().size() ||
             !catalog_->FindResetAwakeConsume(slot,
                                              static_cast<uint16_t>(ger->type_id),
                                              &costs) ||
             !AwakeCostsAffordable(*role, costs, count)) {
    status = 4;
  } else {
    candidates = RollAwakeCandidates(*catalog_, role, ++next_combine_serial_, count,
                                     ger->awake_skill_ids[slot - 1]);
    ger->reset_awake_skill_ids[slot - 1] = candidates;
    AwakePayCosts(role, costs, count, &gold_changed, &bag_ids);
    repository_->SaveRole(*role);
    if (gold_changed) PushCurrency(session);
    PushItemCounts(session, bag_ids);
  }
  out->WriteU8(status);
  if (status == 1) {
    out->WriteU16(static_cast<uint16_t>(candidates.size()));
    for (uint16_t candidate : candidates) out->WriteU32(candidate);
    out->WriteU64(ger_uid);
    out->WriteU8(slot);
  }
  std::printf("[world] awake_recast role=%lld uid=%llu slot=%u count=%u status=%u\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              static_cast<unsigned long long>(ger_uid), slot, count, status);
}

void World::OnAwakeExchangeSkill(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_awake_exchange_skill (0x507D) {u64 gerUID, u8 slot, u32 skillID} -> 0x507E
  // {u8 status, u64 gerUID, u8 slot, u32 skillID}. The selected id must be one
  // of the slot's pending recast candidates; applying it clears the candidate
  // list and replaces the active skill.
  uint64_t ger_uid = 0;
  uint8_t slot = 0;
  uint32_t skill_id = 0;
  Role* role = RoleOf(session);
  uint8_t status = 1;
  if (!in->ReadU64(&ger_uid) || !in->ReadU8(&slot) || !in->ReadU32(&skill_id)) {
    status = 2;
  } else if (slot == 0 || slot > 5) {
    status = 3;
  } else if (role == nullptr) {
    status = 2;
  } else if (Ger* ger = FindGerById(role, ger_uid); ger == nullptr) {
    status = 2;
  } else if (ger->reset_awake_skill_ids[slot - 1].empty()) {
    status = 3;
  } else {
    std::vector<uint16_t>& pending = ger->reset_awake_skill_ids[slot - 1];
    const auto it = std::find(pending.begin(), pending.end(),
                              static_cast<uint16_t>(skill_id));
    if (skill_id > 0xFFFF || it == pending.end() ||
        catalog_->FindAwakeSkill(static_cast<uint16_t>(skill_id)) == nullptr) {
      status = 4;
    } else {
      ger->awake_skill_ids[slot - 1] = static_cast<uint16_t>(skill_id);
      pending.clear();
      repository_->SaveRole(*role);
    }
  }
  out->WriteU8(status);
  if (status == 1) {
    out->WriteU64(ger_uid);
    out->WriteU8(slot);
    out->WriteU32(skill_id);
  }
  std::printf("[world] awake_exchange role=%lld uid=%llu slot=%u skill=%u status=%u\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              static_cast<unsigned long long>(ger_uid), slot, skill_id, status);
}

void World::OnAwakeCancelSkill(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_awake_cancel_skill (0x5080) {u64 gerUID, u8 slot} -> 0x5081
  // {u8 status, u64 gerUID, u8 slot}. Drops a pending recast list without
  // touching the active skill (the client discards its cached picks).
  uint64_t ger_uid = 0;
  uint8_t slot = 0;
  Role* role = RoleOf(session);
  uint8_t status = 1;
  if (!in->ReadU64(&ger_uid) || !in->ReadU8(&slot)) {
    status = 2;
  } else if (slot == 0 || slot > 5) {
    status = 3;
  } else if (role == nullptr) {
    status = 2;
  } else if (Ger* ger = FindGerById(role, ger_uid); ger == nullptr) {
    status = 2;
  } else if (ger->reset_awake_skill_ids[slot - 1].empty()) {
    status = 3;
  } else {
    ger->reset_awake_skill_ids[slot - 1].clear();
    repository_->SaveRole(*role);
  }
  out->WriteU8(status);
  if (status == 1) {
    out->WriteU64(ger_uid);
    out->WriteU8(slot);
  }
  std::printf("[world] awake_cancel role=%lld uid=%llu slot=%u status=%u\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              static_cast<unsigned long long>(ger_uid), slot, status);
}

namespace {

uint32_t RollMedalAttr(Role* role, const MedalHandbookProto& row, uint64_t serial) {
  const uint32_t lo = std::min(row.medal_range_min, row.medal_range_max);
  const uint32_t hi = std::max(row.medal_range_min, row.medal_range_max);
  if (lo == hi) return lo;
  std::mt19937_64 rng(CombineNextSeed(role, serial));
  std::uniform_int_distribution<uint32_t> dist(lo, hi);
  return dist(rng);
}

uint32_t MedalBlueprintId(uint32_t item_id) {
  if (item_id < 43001 || item_id > 43030) return 0;
  return 44000 + (item_id - 43000);
}

}  // namespace

void World::WriteMedalInfo(const Role& role, const Medal& medal, SerBuffer* out) {
  (void)role;
  const MedalHandbookProto* row =
      catalog_ == nullptr ? nullptr
                          : catalog_->FindMedalHandbookByItem(
                                medal.item_id, static_cast<uint8_t>(medal.kind + 1));
  out->WriteU64(static_cast<uint64_t>(medal.id));
  out->WriteU64(static_cast<uint64_t>(medal.ger_id));
  out->WriteU8(medal.slot);
  out->WriteU32(medal.item_id);
  out->WriteU16(row == nullptr ? 0 : row->quality);
  out->WriteU16(medal.level);
  out->WriteU16(row == nullptr ? 0 : row->subtype);
  out->WriteU8(medal.kind);
  // p_medal_info+0x38: vector<p_medal_attr*> (u8 type, u64 value).
  out->WriteU16(1);
  out->WriteU8(row == nullptr ? 0 : row->subtype);
  out->WriteU64(medal.attr_value);
  // p_medal_info+0x50: vector<int> (medal skill ids).
  const bool has_skill = row != nullptr && row->medal_skill_id != 0;
  out->WriteU16(has_skill ? 1 : 0);
  if (has_skill) out->WriteU32(row->medal_skill_id);
  // p_medal_info+0x68: normal medals ({u8 type, u64 value}).
  if (medal.kind == 0) {
    out->WriteU16(1);
    out->WriteU8(row == nullptr ? 0 : row->subtype);
    out->WriteU64(medal.attr_value);
  } else {
    out->WriteU16(0);
  }
  // p_medal_info+0x70: alpha medals ({u16 type, u64 value}).
  if (medal.kind == 1) {
    out->WriteU16(1);
    out->WriteU16(row == nullptr ? 0 : row->subtype);
    out->WriteU64(medal.attr_value);
  } else {
    out->WriteU16(0);
  }
}

void World::WriteMedalList(const Role& role, SerBuffer* out) {
  std::vector<const Medal*> rows;
  rows.reserve(role.medals.size());
  for (const Medal& medal : role.medals) rows.push_back(&medal);
  std::sort(rows.begin(), rows.end(),
            [](const Medal* a, const Medal* b) { return a->id < b->id; });
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const Medal* medal : rows) WriteMedalInfo(role, *medal, out);
}

void World::PushMedalAdd(SessionState* session, const std::vector<Medal>& added) {
  if (session == nullptr || added.empty()) return;
  SerBuffer payload;
  payload.WriteU16(static_cast<uint16_t>(added.size()));
  for (const Medal& medal : added) {
    // The response path uses a Role only for consistency; serialization needs
    // no role state beyond the catalog row.
    Role empty;
    WriteMedalInfo(empty, medal, &payload);
  }
  QueuePush(session->id, kScMedalAdd, payload.raw());
}

namespace {

constexpr uint32_t kTalentMaxLevel = 600;

uint32_t TalentMaxPoints(uint16_t level) {
  if (level < kTalentUnlockLevel) return 0;
  const uint32_t capped = std::min<uint32_t>(level, kTalentMaxLevel);
  return (capped - 29u) * 20u;
}

uint32_t TalentSpentPoints(const Role& role) {
  uint32_t spent = 0;
  for (const auto& [talent_id, state] : role.talents) {
    (void)talent_id;
    spent += state.now_active;
  }
  return spent;
}

uint16_t TalentRestPoints(const Role& role) {
  const uint32_t max_points = TalentMaxPoints(role.level);
  const uint32_t spent = TalentSpentPoints(role);
  if (max_points <= spent) return 0;
  return static_cast<uint16_t>(std::min<uint32_t>(65535, max_points - spent));
}

const TalentProto* FindTalentRow(const Catalog& catalog, uint32_t talent_id) {
  return catalog.FindTalent(talent_id);
}

const TalentState* FindTalentState(const Role& role, uint32_t talent_id) {
  const auto it = role.talents.find(talent_id);
  return it == role.talents.end() ? nullptr : &it->second;
}

uint16_t TalentActivePoints(const Role& role, uint32_t talent_id) {
  const TalentState* state = FindTalentState(role, talent_id);
  return state == nullptr ? 0 : state->now_active;
}

bool TalentLocksMet(const Catalog& catalog, const Role& role,
                    const TalentProto& talent) {
  for (const TalentLockProto& lock : talent.locks) {
    if (catalog.FindTalent(lock.need_id) == nullptr) return false;
    if (TalentActivePoints(role, lock.need_id) < lock.need_point) return false;
  }
  // TK_NatureTemplete::checkIsUnlock also compares unLockNeedTotalTalent with
  // the already spent points (maxPoint - restPoint); every v9.7.1 row uses 0.
  return TalentSpentPoints(role) >= talent.total_talent;
}

int64_t TalentSpeedupGold(const TalentState& state, int64_t now) {
  if (state.cooldown_until <= now) return 0;
  const int64_t remaining = state.cooldown_until - now;
  const int64_t gold =
      (remaining + kTalentCooldownGoldPerSecond - 1) / kTalentCooldownGoldPerSecond;
  return std::max<int64_t>(1, gold);
}

}  // namespace

void World::PushTalentRestPoint(SessionState* session, bool pre_push) {
  Role* role = RoleOf(session);
  if (session == nullptr || role == nullptr) return;
  SerBuffer frame;
  frame.WriteU16(TalentRestPoints(*role));
  QueueStatePush(session->id, kScTalentRestPoint, frame.raw(), pre_push);
}

void World::OnTalentGetInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr || catalog_ == nullptr) {
    out->WriteU16(0);
    out->WriteU16(0);
    out->WriteU32(kTalentUnlockLevel);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  std::vector<std::pair<uint32_t, uint32_t>> rows;
  for (const TalentProto& talent : catalog_->talents()) {
    uint16_t active = TalentActivePoints(*role, talent.id);
    if (active > talent.point_ids.size()) {
      active = static_cast<uint16_t>(talent.point_ids.size());
    }
    if (active == 0) continue;
    const TalentState* state = FindTalentState(*role, talent.id);
    for (uint16_t i = 0; i < active; ++i) {
      const uint32_t cd =
          (i + 1 == active && state != nullptr && state->cooldown_until > now)
              ? static_cast<uint32_t>(
                    std::min<int64_t>(state->cooldown_until, 0xFFFFFFFFLL))
              : 0u;
      rows.emplace_back(talent.point_ids[i], cd);
    }
  }
  out->WriteU16(static_cast<uint16_t>(std::min<size_t>(65535, rows.size())));
  for (const auto& [point_id, cd_time] : rows) {
    out->WriteU32(point_id);
    out->WriteU32(cd_time);
  }
  out->WriteU16(TalentRestPoints(*role));
  out->WriteU32(kTalentUnlockLevel);
}

void World::OnTalentStudy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint32_t talent_id = 0;
  const auto respond = [&](uint8_t code, uint32_t point_id, uint32_t need_gold) {
    out->WriteU8(code);
    out->WriteU32(point_id);
    out->WriteU32(0);
    out->WriteU32(need_gold);
    out->WriteU16(kTalentStudyCanBuyTimes);
  };
  if (role == nullptr || catalog_ == nullptr || !in->ReadU32(&talent_id)) {
    respond(0, 0, 0);
    return;
  }
  const TalentProto* talent = FindTalentRow(*catalog_, talent_id);
  if (talent == nullptr || talent->point_ids.empty()) {
    respond(0, talent_id, 0);
    return;
  }
  const TalentState* state = FindTalentState(*role, talent_id);
  const uint16_t now_active = state == nullptr ? 0 : state->now_active;
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  if (state != nullptr && state->cooldown_until > now) {
    const int64_t need_gold = TalentSpeedupGold(*state, now);
    const uint32_t current_point = now_active == 0 ? 0 : talent->point_ids[now_active - 1];
    respond(4, current_point,
            static_cast<uint32_t>(std::min<int64_t>(0xFFFFFFFFLL, need_gold)));
    return;
  }
  if (now_active >= talent->max_points || now_active >= talent->point_ids.size()) {
    respond(6, now_active == 0 ? 0 : talent->point_ids[now_active - 1], 0);
    return;
  }
  const uint16_t max_points = static_cast<uint16_t>(TalentMaxPoints(role->level));
  const uint16_t rest = TalentRestPoints(*role);
  if (max_points == 0 || rest == 0) {
    respond(2, now_active == 0 ? 0 : talent->point_ids[now_active - 1], 0);
    return;
  }
  if (!TalentLocksMet(*catalog_, *role, *talent)) {
    respond(5, now_active == 0 ? 0 : talent->point_ids[now_active - 1], 0);
    return;
  }
  const uint16_t next_index = static_cast<uint16_t>(now_active + 1);
  const uint32_t next_point_id = talent->point_ids[now_active];
  const TalentPointProto* next_point = catalog_->FindTalentPoint(next_point_id);
  if (next_point == nullptr) {
    respond(0, next_point_id, 0);
    return;
  }
  uint8_t current_rank = 0;
  if (now_active > 0) {
    const TalentPointProto* current_point =
        catalog_->FindTalentPoint(talent->point_ids[now_active - 1]);
    if (current_point != nullptr) current_rank = current_point->rank;
  }
  uint32_t cost_item = 0;
  uint32_t cost_count = 0;
  const bool rank_up = next_point->rank != current_rank;
  if (rank_up) {
    if (next_point->rank != 1 || current_rank != 0 || talent->rank_cost == 0) {
      respond(6, next_point_id, 0);
      return;
    }
    cost_item = kTalentCostItem3;
    cost_count = talent->rank_cost;
  } else {
    cost_item = kTalentCostItem1;
    cost_count = next_point->update_need;
  }
  if (cost_count > 0) {
    const ItemStack* stack = role->FindItem(cost_item);
    if (stack == nullptr || stack->count < cost_count) {
      respond(rank_up ? 6 : 3, next_point_id, 0);
      return;
    }
  }
  if (cost_count > 0 && !role->ConsumeItem(cost_item, cost_count)) {
    respond(3, next_point_id, 0);
    return;
  }
  TalentState& updated = role->talents[talent_id];
  updated.now_active = next_index;
  updated.cooldown_until =
      next_point->time == 0 ? 0 : now + static_cast<int64_t>(next_point->time);
  role->talents_dirty = true;
  repository_->SaveRole(*role);
  respond(1, next_point_id, 0);
  PushTalentRestPoint(session);
  if (cost_count > 0) PushItemCounts(session, {cost_item});
  std::printf("[world] talent study role=%lld talent=%u point=%u -> active=%u cost=%u x%u\n",
              static_cast<long long>(role->id), talent_id, next_point_id,
              static_cast<unsigned>(next_index), cost_item, cost_count);
}

void World::OnTalentUndo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint32_t talent_id = 0;
  if (role == nullptr || catalog_ == nullptr || !in->ReadU32(&talent_id)) {
    out->WriteU8(0);
    return;
  }
  const auto it = role->talents.find(talent_id);
  if (it == role->talents.end() || it->second.now_active == 0) {
    out->WriteU8(2);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  if (it->second.cooldown_until > now) {
    out->WriteU8(4);
    return;
  }
  it->second.now_active =
      static_cast<uint16_t>(it->second.now_active - 1);
  it->second.cooldown_until = 0;
  if (it->second.now_active == 0) role->talents.erase(it);
  role->talents_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(1);
  PushTalentRestPoint(session);
  std::printf("[world] talent undo role=%lld talent=%u -> active=%u\n",
              static_cast<long long>(role->id), talent_id,
              static_cast<unsigned>(TalentActivePoints(*role, talent_id)));
}

void World::OnTalentCooldown(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint32_t talent_id = 0;
  if (role == nullptr || catalog_ == nullptr || !in->ReadU32(&talent_id)) {
    out->WriteU8(0);
    return;
  }
  auto it = role->talents.find(talent_id);
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  if (it == role->talents.end() || it->second.now_active == 0 ||
      it->second.cooldown_until <= now) {
    out->WriteU8(2);
    return;
  }
  if (role->talent_study_buy_times >= kTalentStudyCanBuyTimes) {
    out->WriteU8(4);
    return;
  }
  const int64_t need_gold = TalentSpeedupGold(it->second, now);
  if (role->diamond < need_gold) {
    out->WriteU8(2);
    return;
  }
  role->diamond -= need_gold;
  it->second.cooldown_until = 0;
  role->talent_study_buy_times = static_cast<uint16_t>(
      role->talent_study_buy_times + 1);
  role->talents_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(1);
  PushCurrency(session);
  std::printf("[world] talent cooldown role=%lld talent=%u gold=%lld buy_times=%u\n",
              static_cast<long long>(role->id), talent_id,
              static_cast<long long>(need_gold),
              static_cast<unsigned>(role->talent_study_buy_times));
}

void World::OnTalentStudyBuy(SessionState* session, SerBuffer* out) {
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(0);
    out->WriteU8(7);
    return;
  }
  if (role->talent_study_buy_times >= kTalentStudyCanBuyTimes) {
    out->WriteU8(4);
    out->WriteU8(7);
    out->WriteU16(0);
    out->WriteU16(role->talent_study_buy_times);
    return;
  }
  if (role->diamond < kTalentStudyBuyDiamondCost) {
    out->WriteU8(2);
    out->WriteU8(7);
    out->WriteU16(0);
    out->WriteU16(role->talent_study_buy_times);
    return;
  }
  role->diamond -= kTalentStudyBuyDiamondCost;
  role->talent_study_buy_times =
      static_cast<uint16_t>(role->talent_study_buy_times + 1);
  role->talents_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(1);
  out->WriteU8(7);
  out->WriteU16(0);
  out->WriteU16(role->talent_study_buy_times);
  PushCurrency(session);
  std::printf("[world] talent study buy role=%lld buy_times=%u cost=%lld\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(role->talent_study_buy_times),
              static_cast<long long>(kTalentStudyBuyDiamondCost));
}

void World::OnMedalInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU16(0);
    return;
  }
  WriteMedalList(*role, out);
}

void World::OnMedalHandbook(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  std::vector<const MedalHandbookProto*> rows;
  if (catalog_ != nullptr) {
    for (const MedalHandbookProto& row : catalog_->medal_handbooks()) {
      if (row.type == 1) rows.push_back(&row);
    }
  }
  std::sort(rows.begin(), rows.end(),
            [](const MedalHandbookProto* a, const MedalHandbookProto* b) {
              return a->id < b->id;
            });
  out->WriteU8(1);  // 灵能阵 entry visible
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const MedalHandbookProto* row : rows) {
    out->WriteU32(row->item_id);
    const bool seen =
        role != nullptr && role->medal_states.find(row->item_id) != role->medal_states.end();
    out->WriteU8(seen ? 1 : 0);
  }
}

void World::OnMedalGetList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  std::vector<const MedalHandbookProto*> rows;
  if (catalog_ != nullptr) {
    for (const MedalHandbookProto& row : catalog_->medal_handbooks()) {
      if (row.type == 1) rows.push_back(&row);
    }
  }
  std::sort(rows.begin(), rows.end(),
            [](const MedalHandbookProto* a, const MedalHandbookProto* b) {
              return a->id < b->id;
            });
  // `PM_LayerMedalRewardUnit::getTaskDesc` formats text key 80821000 + type
  // (type 4 also resolves list[0] for %s), and the handbook conditions carry
  // the matching type/need/list values. Rows with condition "活动获得"
  // (43027..43030) are event grants, not task rows.
  std::vector<const MedalHandbookProto*> tasks;
  for (const MedalHandbookProto* row : rows) {
    if (row->task_type != 0 && row->task_need != 0) tasks.push_back(row);
  }
  out->WriteU16(static_cast<uint16_t>(tasks.size()));
  for (const MedalHandbookProto* row : tasks) {
    const bool claimed =
        role != nullptr && role->medal_task_claims.find(row->id) != role->medal_task_claims.end();
    out->WriteU32(row->id);
    out->WriteU8(row->task_type);
    out->WriteU32(row->task_need);
    out->WriteU32(row->task_need);  // synthetic progress: tasks stay claimable
    out->WriteU8(claimed ? 1 : 0);
    out->WriteU32(row->item_id);
    out->WriteU8(0);
    if (row->task_item != 0) {
      out->WriteU16(1);
      out->WriteU64(row->task_item);
    } else {
      out->WriteU16(0);
    }
  }
}

void World::OnMedalGet(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint32_t task_id = 0;
  Role* role = RoleOf(session);
  uint8_t status = 1;
  bool added = false;
  Medal created;
  if (!in->ReadU32(&task_id) || role == nullptr) {
    task_id = 0;
  } else {
    const MedalHandbookProto* row =
        catalog_ == nullptr ? nullptr : catalog_->FindMedalHandbook(task_id);
    if (row == nullptr || row->type != 1) {
      status = 1;
    } else if (role->medal_task_claims.find(task_id) != role->medal_task_claims.end()) {
      status = 2;
    } else {
      Medal medal;
      medal.item_id = row->item_id;
      medal.kind = 0;
      medal.level = 1;
      medal.attr_value = RollMedalAttr(role, *row, ++next_combine_serial_);
      role->medals.push_back(medal);
      role->medal_task_claims.insert(task_id);
      role->medals_dirty = true;
      role->medal_tasks_dirty = true;
      repository_->SaveRole(*role);
      created = role->medals.back();
      added = true;
      status = 0;
    }
  }
  out->WriteU8(status);
  out->WriteU32(task_id);
  if (added) PushMedalAdd(session, {created});
}

void World::OnMedalPsionics(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  std::unordered_set<uint32_t> worn;
  if (role != nullptr) {
    for (const Medal& medal : role->medals) {
      if (medal.ger_id == 0) continue;
      if (role->FindGer(medal.ger_id) == nullptr) continue;
      worn.insert(medal.item_id);
    }
  }
  struct Entry {
    uint16_t id;
    std::vector<uint16_t> required;
  };
  std::vector<uint16_t> active;
  std::vector<Entry> inactive;
  if (catalog_ != nullptr) {
    for (const MedalCombinationProto& combo : catalog_->medal_combinations()) {
      bool all = !combo.medal_skill_ids.empty();
      for (uint16_t required : combo.medal_skill_ids) {
        if (worn.find(required) == worn.end()) {
          all = false;
          break;
        }
      }
      if (all) {
        active.push_back(combo.id);
      } else {
        inactive.push_back(Entry{combo.id, combo.medal_skill_ids});
      }
    }
  }
  out->WriteU16(static_cast<uint16_t>(active.size()));
  for (uint16_t id : active) out->WriteU32(id);
  out->WriteU16(static_cast<uint16_t>(inactive.size()));
  for (const Entry& entry : inactive) {
    out->WriteU32(entry.id);
    out->WriteU16(static_cast<uint16_t>(entry.required.size()));
    for (uint16_t id : entry.required) out->WriteU32(id);
  }
}

void World::OnMedalActive(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)out;
  uint32_t item_id = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU32(&item_id)) return;
  if (catalog_ == nullptr || catalog_->FindMedalHandbookByItem(item_id, 1) == nullptr) return;
  if (role->medal_states.insert(item_id).second) {
    role->medal_states_dirty = true;
    repository_->SaveRole(*role);
  }
}

void World::OnMedalWear(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint64_t uid = 0;
  uint64_t ger_uid = 0;
  uint8_t pos = 0;
  uint8_t wear = 0;
  uint8_t mirror = 0;
  Role* role = RoleOf(session);
  // sc_medal_wear status messages (PM_MedalManager::sc_medal_wear 0x1a07d74):
  //   1 80890004 "该徽章已穿戴在该位置"   -> slot already occupied
  //   2 80890005 "该徽章不能穿戴在该位置" -> bad slot/star gate/subtype
  //   3 80890002 "该徽章不存在"           -> medal uid not found
  //   4 80890006 "没有这个精灵"           -> spirit uid not found
  uint8_t status = 3;
  if (!in->ReadU64(&uid) || !in->ReadU64(&ger_uid) || !in->ReadU8(&pos) ||
      !in->ReadU8(&wear) || !in->ReadU8(&mirror) || role == nullptr) {
    status = 2;
  } else if (Medal* medal = role->FindMedal(static_cast<int64_t>(uid))) {
    if (wear == 0) {
      if (medal->ger_id == 0) {
        status = 2;
      } else if (ger_uid != 0 && medal->ger_id != static_cast<int64_t>(ger_uid)) {
        status = 2;
      } else {
        medal->ger_id = 0;
        medal->slot = 0;
        role->medals_dirty = true;
        repository_->SaveRole(*role);
        status = 0;
      }
    } else {
      Ger* ger = FindGerById(role, static_cast<int64_t>(ger_uid));
      const MedalHandbookProto* row =
          catalog_ == nullptr ? nullptr
                              : catalog_->FindMedalHandbookByItem(
                                    medal->item_id, static_cast<uint8_t>(medal->kind + 1));
      if (ger == nullptr) {
        status = 4;
      } else if (pos > 7 || row == nullptr) {
        status = 2;
      } else {
        const GerProto* ger_proto =
            catalog_ == nullptr ? nullptr : catalog_->FindAnyGer(ger->type_id);
        const bool is_mirage = ger_proto != nullptr && ger_proto->is_mirage;
        // The normal detail page hardcodes slot 7 (PM_LayerFormationGerEquip::
        // onMedalClick / refreshMedalInfo); shadow detail and the mirage
        // formation refresh scan slots 0..7 (observed on device: normal wear
        // sends pos=7 mirror=0, shadow wear sends pos=0..7 mirror=1). Normal
        // medals fit star < 8 spirits and alpha medals fit star 8, while mirage
        // spirits (xml/mirgeneral) have no star gate.
        if (!is_mirage && medal->kind == 0 && ger->star == 8) status = 2;
        if (!is_mirage && medal->kind == 1 && ger->star != 8) status = 2;
        if (status == 3) {
          status = 0;
          for (const Medal& other : role->medals) {
            if (other.id == medal->id || other.ger_id != static_cast<int64_t>(ger_uid)) {
              continue;
            }
            if (other.slot == pos) {
              status = 1;
              break;
            }
            const MedalHandbookProto* other_row =
                catalog_ == nullptr ? nullptr
                                    : catalog_->FindMedalHandbookByItem(
                                          other.item_id, static_cast<uint8_t>(other.kind + 1));
            if (other_row != nullptr && other_row->subtype == row->subtype) {
              status = 2;
              break;
            }
          }
        }
        if (status == 0) {
          medal->ger_id = static_cast<int64_t>(ger_uid);
          medal->slot = pos;
          role->medals_dirty = true;
          repository_->SaveRole(*role);
        }
      }
    }
  }
  (void)mirror;
  out->WriteU8(status);
  out->WriteU64(uid);
  out->WriteU64(ger_uid);
  out->WriteU8(pos);
  out->WriteU8(wear);
  out->WriteU8(mirror);
  std::printf("[world] medal_wear role=%lld uid=%llu ger=%llu pos=%u wear=%u mirror=%u status=%u\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              static_cast<unsigned long long>(uid), static_cast<unsigned long long>(ger_uid),
              pos, wear, mirror, status);
}

void World::OnMedalTrans(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint64_t uid = 0;
  uint8_t kind = 0;
  Role* role = RoleOf(session);
  uint8_t status = 1;
  if (!in->ReadU64(&uid) || !in->ReadU8(&kind) || role == nullptr) {
    status = 1;
  } else if (Medal* medal = role->FindMedal(static_cast<int64_t>(uid))) {
    if (kind > 2 || kind == medal->kind) {
      status = 2;
    } else {
      const MedalHandbookProto* row =
          catalog_ == nullptr ? nullptr
                              : catalog_->FindMedalHandbookByItem(
                                    medal->item_id, static_cast<uint8_t>(kind + 1));
      if (row == nullptr) {
        status = 2;
      } else {
        medal->kind = kind;
        medal->attr_value = RollMedalAttr(role, *row, ++next_combine_serial_);
        role->medals_dirty = true;
        repository_->SaveRole(*role);
        status = 0;
      }
    }
  }
  out->WriteU8(status);
  out->WriteU64(uid);
  out->WriteU8(kind);
}

void World::OnMedalUp(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)out;
  uint64_t uid = 0;
  uint8_t arg = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU64(&uid) || !in->ReadU8(&arg)) return;
  Medal* medal = role->FindMedal(static_cast<int64_t>(uid));
  if (medal == nullptr) return;
  const uint32_t count = arg == 0 ? 1 : static_cast<uint32_t>(arg);
  const uint32_t blueprint = MedalBlueprintId(medal->item_id);
  if (blueprint == 0 || role->FindItem(blueprint) == nullptr ||
      role->FindItem(blueprint)->count < count) {
    return;
  }
  role->ConsumeItem(blueprint, count);
  medal->level = static_cast<uint8_t>(std::min<uint32_t>(100, medal->level + count));
  const MedalHandbookProto* row =
      catalog_ == nullptr ? nullptr
                          : catalog_->FindMedalHandbookByItem(
                                medal->item_id, static_cast<uint8_t>(medal->kind + 1));
  if (row != nullptr) {
    medal->attr_value = RollMedalAttr(role, *row, ++next_combine_serial_);
  }
  role->medals_dirty = true;
  repository_->SaveRole(*role);
  std::printf("[world] medal_up role=%lld uid=%llu level=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned long long>(uid),
              medal->level);
}

void World::OnMedalBreak(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)out;
  uint64_t uid = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU64(&uid)) return;
  auto it = std::find_if(role->medals.begin(), role->medals.end(),
                         [uid](const Medal& medal) {
                           return medal.id == static_cast<int64_t>(uid);
                         });
  if (it == role->medals.end()) return;
  const uint32_t blueprint = MedalBlueprintId(it->item_id);
  role->medals.erase(it);
  role->medals_dirty = true;
  if (blueprint != 0) role->AddItem(blueprint, 1);
  repository_->SaveRole(*role);
}

void World::OnMedalDestroy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)out;
  uint64_t uid = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU64(&uid)) return;
  auto it = std::find_if(role->medals.begin(), role->medals.end(),
                         [uid](const Medal& medal) {
                           return medal.id == static_cast<int64_t>(uid);
                         });
  if (it == role->medals.end()) return;
  role->medals.erase(it);
  role->medals_dirty = true;
  repository_->SaveRole(*role);
}

void World::OnTrSpecialInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // PM_TrainerData::sc_trSpecial_info @0x1c0fa44 reads:
  //   u16 specailID -> this+0xdc, u32 trainerID -> this+0xd8, then
  //   PM_RewardInfo (u32 row count; zero = no forget cost rows).
  // PM_LayerSelectMonster::init uses specailID (1001..1004) to choose the
  // starter spirit: 1001 water 5100 / 1002 fire 5120 / 1003 grass 5020 /
  // 1004 electric 5130. 0 means no specialization selected yet.
  const Role* role = RoleOf(session);
  out->WriteU16(role == nullptr ? 0 : role->trainer_special_id);
  out->WriteU32(role == nullptr ? 0 : role->trainer_id);
  out->WriteU32(0);  // PM_RewardInfo batch count: empty forget cost
}

void World::OnTrSpecialSelect(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint16_t special_id = 0;
  Role* role = RoleOf(session);
  // cs_trSpecial_select @0x1d0faa0 writes the u16 specialization (trid+1000).
  // sc_trSpecial_select @0x1d0fb88 reads one u8 and only swaps the active id on
  // 1; any other value leaves the old selection untouched.
  if (role == nullptr || !in->ReadU16(&special_id) ||
      !IsValidTrainerSpecialId(special_id)) {
    out->WriteU8(0);
    std::printf("[world] trSpecial select refused role=%lld spec=%u\n",
                role == nullptr ? 0LL : static_cast<long long>(role->id),
                static_cast<unsigned>(special_id));
    return;
  }
  role->trainer_special_id = special_id;
  role->trainer_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(1);
  std::printf("[world] trSpecial select role=%lld spec=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(special_id));
}

void World::OnTrSpecialClear(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  // cs_trSpecial_clear @0x1d0fbf4 carries no fields; sc_trSpecial_clear
  // @0x1d0fcc8 resets +0xdc on 1 and only displays a toast on 2/3.
  if (role == nullptr) {
    out->WriteU8(0);
    return;
  }
  role->trainer_special_id = 0;
  role->trainer_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(1);
  std::printf("[world] trSpecial clear role=%lld\n",
              static_cast<long long>(role->id));
}

// M47 幻影队伍 (PM_TeamShadowManager). `xml/mirgeneral` rows are the only
// spirits allowed in the shadow team; the client's type-12 item picker filters
// on GerData::getTemplateIsMirage and the world map units only call standup for
// those gers.
bool IsMirageGer(const Catalog* catalog, const Ger* ger) {
  if (catalog == nullptr || ger == nullptr) return false;
  const GerProto* proto = catalog->FindAnyGer(ger->type_id);
  return proto != nullptr && proto->is_mirage;
}

size_t MirageTeamMemberCount(const Catalog* catalog, const Role& role) {
  size_t count = 0;
  for (uint8_t slot = Role::kMirageTeamMinSlot;
       slot <= Role::kMirageTeamMaxSlot; ++slot) {
    const int64_t ger_id = role.mirage_team[slot];
    if (ger_id != 0 && IsMirageGer(catalog, role.FindGer(ger_id))) ++count;
  }
  return count;
}

// PM_TeamShadowManager::sc_miriage_gerlist @0x1bfd810 reads:
//   u16 count, then count * {u64 gerUID, u8 slot, u16 extraCount,
//                            extraCount * (empty placeholder)}
// Slot 0 is skipped by getTeamMemberByUId @0x1bfdb88 and loadTeamData only
// walks 1..7, so the server stores and sends slots 1..7 in ascending order.
// The inner objects are allocated with all fields zero and no SerBuffer read,
// so the extra count is always sent as zero.
void WriteMirageTeamPayload(const Catalog* catalog, const Role& role,
                            SerBuffer* out) {
  std::vector<std::pair<uint8_t, const Ger*>> members;
  for (uint8_t slot = Role::kMirageTeamMinSlot;
       slot <= Role::kMirageTeamMaxSlot; ++slot) {
    const int64_t ger_id = role.mirage_team[slot];
    const Ger* ger = ger_id == 0 ? nullptr : role.FindGer(ger_id);
    if (!IsMirageGer(catalog, ger)) continue;
    members.emplace_back(slot, ger);
  }
  out->WriteU16(static_cast<uint16_t>(members.size()));
  for (const auto& [slot, ger] : members) {
    out->WriteU64(static_cast<uint64_t>(ger->id));
    out->WriteU8(slot);
    out->WriteU16(0);  // extra placeholder count: client reads no entry fields
  }
}

void World::WriteGerPosListPayload(const Role* role, SerBuffer* out) {
  std::vector<std::pair<uint8_t, const Ger*>> fielded;
  if (role != nullptr) {
    for (uint8_t pos = 1; pos <= Role::kFormationSlots; ++pos) {
      const int64_t ger_id = role->FormationGerAt(pos);
      if (ger_id == 0) continue;
      const Ger* ger = role->FindGer(ger_id);
      if (ger != nullptr) fielded.emplace_back(pos, ger);
    }
  }
  out->WriteU16(static_cast<uint16_t>(fielded.size()));
  for (const auto& [pos, ger] : fielded) {
    std::vector<uint32_t> fielded_equips;
    for (const auto& [item_id, rec] : role->equips) {
      if (rec.ger_id == static_cast<uint64_t>(ger->id) &&
          role->FindItem(item_id) != nullptr) {
        fielded_equips.push_back(item_id);
      }
    }
    out->WriteU64(static_cast<uint64_t>(ger->id));
    out->WriteU8(pos);
    out->WriteU16(static_cast<uint16_t>(fielded_equips.size()));
    for (uint32_t item_id : fielded_equips) {
      out->WriteU64(static_cast<uint64_t>(item_id));
    }
    out->WriteU16(0);  // per-slot extra attribute count
  }
  out->WriteU8(0);   // saved tag
  out->WriteU8(0);   // team flag
  out->WriteU16(0);  // icon count
}

void World::PushGerPosList(SessionState* session) {
  if (session == nullptr) return;
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  SerBuffer payload;
  WriteGerPosListPayload(role, &payload);
  QueuePush(session->id, kScGerPosList, payload.raw());
}

void World::OnMirageGerList(SessionState* session, SerBuffer* in,
                           SerBuffer* out) {
  (void)in;
  const Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU16(0);
    return;
  }
  WriteMirageTeamPayload(catalog_, *role, out);
}

void World::OnMirageStandup(SessionState* session, SerBuffer* in,
                            SerBuffer* out) {
  Role* role = RoleOf(session);
  // cs_mirage_standup @0x1cfd134 writes {u8 slot, u64 gerUID}.
  // sc_mirage_standup @0x1bfd3c8 reads {u8 status}; status 0 is followed by
  // {u64 gerUID, u8 slot, u16 extraCount}. PM_LayerGeneralItemList maps
  // 1 -> 50000045, 2 -> 60000079, 3 -> 80920002.
  uint8_t slot = 0;
  uint64_t uid = 0;
  if (role == nullptr || !in->ReadU8(&slot) || !in->ReadU64(&uid)) {
    out->WriteU8(1);
    return;
  }
  if (slot < Role::kMirageTeamMinSlot || slot > Role::kMirageTeamMaxSlot) {
    out->WriteU8(1);
    return;
  }
  Ger* ger = role->FindGer(static_cast<int64_t>(uid));
  if (!IsMirageGer(catalog_, ger)) {
    out->WriteU8(2);
    return;
  }
  for (uint8_t other = Role::kMirageTeamMinSlot;
       other <= Role::kMirageTeamMaxSlot; ++other) {
    if (role->mirage_team[other] == ger->id) {
      out->WriteU8(1);
      return;
    }
  }
  if (role->mirage_team[slot] != 0) {
    out->WriteU8(3);
    return;
  }
  role->mirage_team[slot] = ger->id;
  role->mirage_team_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(0);
  out->WriteU64(static_cast<uint64_t>(ger->id));
  out->WriteU8(slot);
  out->WriteU16(0);
  std::printf("[world] mirage standup role=%lld slot=%u uid=%llu\n",
              static_cast<long long>(role->id), static_cast<unsigned>(slot),
              static_cast<unsigned long long>(uid));
}

void World::OnMirageUnload(SessionState* session, SerBuffer* in,
                           SerBuffer* out) {
  Role* role = RoleOf(session);
  // cs_mirage_unload @0x1cfd218 writes {u8 slot}; sc_mirage_unload @0x1bfd5a0
  // reads {u8 status} and, only on 0, the removed {u8 slot}.
  // PM_LayerGeneralItemList maps 1 -> 50000045, 2 -> 80920003,
  // 3 -> 80920004 (the last shadow spirit cannot be unloaded, mirroring the
  // main formation's 20000353 guard in PM_LayerGeneralItemList::cs_ger_unload).
  uint8_t slot = 0;
  if (role == nullptr || !in->ReadU8(&slot)) {
    out->WriteU8(1);
    return;
  }
  if (slot < Role::kMirageTeamMinSlot || slot > Role::kMirageTeamMaxSlot) {
    out->WriteU8(1);
    return;
  }
  if (!IsMirageGer(catalog_, role->FindGer(role->mirage_team[slot]))) {
    out->WriteU8(2);
    return;
  }
  if (MirageTeamMemberCount(catalog_, *role) <= 1) {
    out->WriteU8(3);
    return;
  }
  role->mirage_team[slot] = 0;
  role->mirage_team_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(0);
  out->WriteU8(slot);
  std::printf("[world] mirage unload role=%lld slot=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(slot));
}

void World::OnMirageMovePos(SessionState* session, SerBuffer* in,
                            SerBuffer* out) {
  Role* role = RoleOf(session);
  // cs_mirage_move_pos @0x1cfd2e4 writes {u8 from, u8 to}; sc_mirage_move_pos
  // @0x1bfd690 reads {u8 status} then on 0 {u8 from, u8 to}, swaps the two
  // member pointers and rewrites each member's slot byte. Empty target slots
  // are allowed, matching the client's pointer swap.
  uint8_t from = 0;
  uint8_t to = 0;
  if (role == nullptr || !in->ReadU8(&from) || !in->ReadU8(&to)) {
    out->WriteU8(1);
    return;
  }
  if (from < Role::kMirageTeamMinSlot || from > Role::kMirageTeamMaxSlot ||
      to < Role::kMirageTeamMinSlot || to > Role::kMirageTeamMaxSlot) {
    out->WriteU8(1);
    return;
  }
  if (!IsMirageGer(catalog_, role->FindGer(role->mirage_team[from]))) {
    out->WriteU8(2);
    return;
  }
  if (from != to) {
    std::swap(role->mirage_team[from], role->mirage_team[to]);
    role->mirage_team_dirty = true;
    repository_->SaveRole(*role);
  }
  out->WriteU8(0);
  out->WriteU8(from);
  out->WriteU8(to);
  std::printf("[world] mirage move_pos role=%lld from=%u to=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(from),
              static_cast<unsigned>(to));
}

namespace {

// PM_NodeTrainerProfNeed::onResetWnd compares the normal-page frontier
// PM_ChapterProgress::getChapterId() (`sc_battle_progress` row with page=1)
// against the task's num2: `chapterId < num2` fails. Recompute that same
// frontier chapter here: the chapter of the first unlocked, uncleared dungeon
// (or the last chapter once the whole page is cleared).
bool TrainerCareerChapterReached(const Catalog& catalog, const Role& role,
                                 uint16_t target_chapter) {
  const StageProto* last_chapter = nullptr;
  for (const StageProto& chapter : catalog.stages()) {
    if (chapter.page != 1) continue;
    last_chapter = &chapter;
    for (uint32_t dungeon_id : catalog.DungeonsOfChapter(chapter.id)) {
      if (role.DungeonStars(dungeon_id) > 0) continue;
      const DungeonProto* dungeon = catalog.FindDungeon(dungeon_id);
      if (dungeon != nullptr && DungeonUnlocked(&role, *dungeon)) {
        return chapter.id >= target_chapter;
      }
    }
  }
  return last_chapter != nullptr && last_chapter->id >= target_chapter;
}

// `xml/item/trainer_career` task types (see PM_NodeTrainerProfNeed):
// 1 role level, 2 fight power, 3 chapter progress id, 4 active talent,
// 5 owned X-star spirits, 6 consume item. Type 6 is handled by the caller
// after every non-item condition has passed so a shortage consumes nothing.
bool TrainerCareerTaskMet(const Catalog& catalog, const Role& role,
                          const TrainerCareerTaskProto& task) {
  switch (task.type) {
    case 1:
      return role.level >= task.num1;
    case 2:
      return FightPowerOf(catalog, role) >= task.num1;
    case 3:
      return TrainerCareerChapterReached(
          catalog, role, static_cast<uint16_t>(task.num2));
    case 4: {
      const auto it = role.talents.find(task.num2);
      // Client compares `getNowActive() > 0 ? 1 : 0` with num1 (1/1 for 42000).
      const uint32_t active = it != role.talents.end() &&
                                      it->second.now_active > 0
                                  ? 1u
                                  : 0u;
      return active >= task.num1;
    }
    case 5: {
      uint32_t count = 0;
      for (const Ger& ger : role.gers) {
        // NSGameHelper::checkIsExperienceCard: type ids 2..9 are exp cards,
        // never counted as owned spirits by the career requirement.
        if (ger.type_id >= 2 && ger.type_id <= 9) continue;
        uint8_t star = ger.star;
        if (star == 0) {
          const GerProto* proto = catalog.FindAnyGer(ger.type_id);
          star = proto == nullptr ? 0 : proto->star;
        }
        if (star == task.num2) ++count;
      }
      return count >= task.num1;
    }
    default:
      return false;
  }
}

}  // namespace

void World::OnTrainerProfInfo(SessionState* session, SerBuffer* in,
                              SerBuffer* out) {
  (void)in;
  // PM_TrainerProfManager::sc_trainerprof_info @0x1d10d84 reads u16 count,
  // then count * {u8 career type, u8 career level} into the ordered tree at
  // +0x28 keyed by type. Only unlocked levels are reported (0 = locked).
  const Role* role = RoleOf(session);
  std::vector<std::pair<uint8_t, uint8_t>> rows;
  if (role != nullptr) {
    for (const auto& [type, level] : role->trainer_career_levels) {
      if (type != 0 && level != 0) rows.emplace_back(type, level);
    }
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const auto& [type, level] : rows) {
    out->WriteU8(type);
    out->WriteU8(level);
  }
  std::printf("[world] trainerprof info role=%lld careers=%zu\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              rows.size());
}

void World::OnTrainerProfUpLevel(SessionState* session, SerBuffer* in,
                                 SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t career_type = 0;
  // cs_trainerprof_uplevel @0x1d10f0c writes one u8 career type.
  // sc_trainerprof_uplevel @0x1d10fdc reads u8 status; on 1 it reads the new
  // {u8 level, u8 type} and updates the tree entry.
  if (role == nullptr || catalog_ == nullptr ||
      !in->ReadU8(&career_type)) {
    out->WriteU8(kTrainerUpInvalid);
    return;
  }
  const TrainerCareerProto* career =
      catalog_->FindTrainerCareer(career_type);
  if (career == nullptr || career->type == 0) {
    out->WriteU8(kTrainerUpInvalid);
    std::printf("[world] trainerprof uplevel role=%lld type=%u invalid\n",
                static_cast<long long>(role->id),
                static_cast<unsigned>(career_type));
    return;
  }
  const uint8_t current = role->TrainerCareerLevel(career_type);
  if (current >= career->lvmax) {
    out->WriteU8(kTrainerUpMax);
    std::printf("[world] trainerprof uplevel role=%lld type=%u max=%u\n",
                static_cast<long long>(role->id),
                static_cast<unsigned>(career_type),
                static_cast<unsigned>(current));
    return;
  }
  const uint8_t next_level = static_cast<uint8_t>(current + 1);
  const TrainerCareerLevelProto* level =
      catalog_->FindTrainerCareerLevel(career_type, next_level);
  if (level == nullptr) {
    out->WriteU8(kTrainerUpInvalid);
    return;
  }
  std::map<uint32_t, uint64_t> costs;
  for (const TrainerCareerTaskProto& task : level->tasks) {
    if (task.type == 6) {
      if (task.num2 == 0 || task.num1 == 0) {
        out->WriteU8(kTrainerUpInvalid);
        return;
      }
      costs[task.num2] += task.num1;
      continue;
    }
    if (!TrainerCareerTaskMet(*catalog_, *role, task)) {
      out->WriteU8(kTrainerUpLocked);
      std::printf("[world] trainerprof uplevel role=%lld type=%u -> %u "
                  "task=%u unmet (num1=%u num2=%u)\n",
                  static_cast<long long>(role->id),
                  static_cast<unsigned>(career_type),
                  static_cast<unsigned>(next_level),
                  static_cast<unsigned>(task.type), task.num1, task.num2);
      return;
    }
  }
  for (const auto& [item_id, need] : costs) {
    const ItemStack* stack = role->FindItem(item_id);
    if (stack == nullptr ||
        static_cast<uint64_t>(stack->count) < need) {
      out->WriteU8(kTrainerUpNeedItems);
      std::printf("[world] trainerprof uplevel role=%lld type=%u -> %u "
                  "short item=%u need=%llu have=%u\n",
                  static_cast<long long>(role->id),
                  static_cast<unsigned>(career_type),
                  static_cast<unsigned>(next_level), item_id,
                  static_cast<unsigned long long>(need),
                  stack == nullptr ? 0u : stack->count);
      return;
    }
  }
  std::vector<uint32_t> consumed;
  for (const auto& [item_id, need] : costs) {
    if (need == 0) continue;
    if (!role->ConsumeItem(item_id, static_cast<uint32_t>(need))) {
      out->WriteU8(kTrainerUpNeedItems);
      return;
    }
    consumed.push_back(item_id);
  }
  role->SetTrainerCareerLevel(career_type, next_level);
  repository_->SaveRole(*role);
  out->WriteU8(kTrainerUpOk);
  out->WriteU8(next_level);
  out->WriteU8(career_type);
  if (!consumed.empty()) PushItemCounts(session, consumed);
  std::printf("[world] trainerprof uplevel role=%lld type=%u %u -> %u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(career_type),
              static_cast<unsigned>(current),
              static_cast<unsigned>(next_level));
}

void World::OnTrainerBattleInfo(SessionState* session, SerBuffer* in,
                                SerBuffer* out) {
  (void)in;
  // PM_TrainerSkillManager::sc_trainerProf_battle_info @0x1d127b4 reads
  // u16 count, then count * {u8 skill type, u16 level}. It replaces the
  // manager's +0x38 array; only unlocked skills (level > 0) are reported.
  const Role* role = RoleOf(session);
  std::vector<std::pair<uint8_t, uint16_t>> rows;
  if (role != nullptr) {
    for (const auto& [type, level] : role->trainer_skill_levels) {
      if (type != 0 && level != 0) rows.emplace_back(type, level);
    }
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const auto& [type, level] : rows) {
    out->WriteU8(type);
    out->WriteU16(level);
  }
  std::printf("[world] trainerprof battle_info role=%lld skills=%zu\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              rows.size());
}

void World::OnTrainerBattleUnlock(SessionState* session, SerBuffer* in,
                                  SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t skill_type = 0;
  // cs_trainerProf_battle_unlock @0x1d1363c writes one u8 skill type.
  // sc_trainerProf_battle_unlock @0x1d13708 reads u8 status; only status 1
  // is followed by {u8 skill type} and adds a level-1 row client-side.
  if (role == nullptr || catalog_ == nullptr || !in->ReadU8(&skill_type)) {
    out->WriteU8(kTrainerUpInvalid);
    return;
  }
  const TrainerSkillProto* skill = catalog_->FindTrainerSkill(skill_type);
  if (skill == nullptr || skill->type == 0) {
    out->WriteU8(kTrainerUpInvalid);
    return;
  }
  if (role->TrainerSkillLevel(skill_type) != 0) {
    out->WriteU8(kTrainerUpLocked);
    std::printf("[world] trainerprof unlock role=%lld type=%u already\n",
                static_cast<long long>(role->id),
                static_cast<unsigned>(skill_type));
    return;
  }
  if (role->TrainerCareerLevel(1) < skill->unlock_lv) {
    out->WriteU8(kTrainerUpLocked);
    std::printf("[world] trainerprof unlock role=%lld type=%u career=%u "
                "need=%u\n",
                static_cast<long long>(role->id),
                static_cast<unsigned>(skill_type),
                static_cast<unsigned>(role->TrainerCareerLevel(1)),
                static_cast<unsigned>(skill->unlock_lv));
    return;
  }
  role->SetTrainerSkillLevel(skill_type, 1);
  repository_->SaveRole(*role);
  out->WriteU8(kTrainerUpOk);
  out->WriteU8(skill_type);
  std::printf("[world] trainerprof unlock role=%lld type=%u -> level=1\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(skill_type));
}

void World::OnTrainerBattleUpLevel(SessionState* session, SerBuffer* in,
                                   SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t skill_type = 0;
  // cs_trainerProf_battle_uplevel @0x1d128f4 writes one u8 skill type.
  // sc_trainerProf_battle_uplevel @0x1d129c0 reads u8 status; only status 1
  // is followed by {u8 skill type}, and the client increments that row's
  // stored level (the new level itself is not on the wire).
  if (role == nullptr || catalog_ == nullptr || !in->ReadU8(&skill_type)) {
    out->WriteU8(kTrainerUpInvalid);
    return;
  }
  const uint16_t current = role->TrainerSkillLevel(skill_type);
  if (current == 0) {
    out->WriteU8(kTrainerUpInvalid);
    std::printf("[world] trainerprof battle_uplevel role=%lld type=%u "
                "not unlocked\n",
                static_cast<long long>(role->id),
                static_cast<unsigned>(skill_type));
    return;
  }
  const TrainerSkillProto* skill = catalog_->FindTrainerSkill(skill_type);
  const uint8_t career_level = role->TrainerCareerLevel(1);
  const uint16_t max_level =
      skill == nullptr ? 0 : catalog_->TrainerSkillMaxLevel(skill_type, career_level);
  if (max_level == 0 || current >= max_level) {
    out->WriteU8(kTrainerUpMax);
    std::printf("[world] trainerprof battle_uplevel role=%lld type=%u "
                "level=%u max=%u career=%u\n",
                static_cast<long long>(role->id),
                static_cast<unsigned>(skill_type),
                static_cast<unsigned>(current),
                static_cast<unsigned>(max_level),
                static_cast<unsigned>(career_level));
    return;
  }
  const uint16_t next_level = static_cast<uint16_t>(current + 1);
  const TrainerSkillCostProto* cost =
      catalog_->FindTrainerSkillCost(skill_type, next_level);
  const uint32_t cost_count = cost == nullptr ? 0 : cost->upcost;
  if (cost_count > 0) {
    const ItemStack* stack = role->FindItem(kDecomposeMagicFruitItemId);
    if (stack == nullptr || stack->count < cost_count) {
      // sc_trainerProf_battle_uplevel only strings status 2..4, so the
      // insufficient-cost answer is 4 (kTrainerUpLocked), not the career-only 5.
      out->WriteU8(kTrainerUpLocked);
      std::printf("[world] trainerprof battle_uplevel role=%lld type=%u -> %u "
                  "short item=%u need=%u have=%u\n",
                  static_cast<long long>(role->id),
                  static_cast<unsigned>(skill_type),
                  static_cast<unsigned>(next_level),
                  kDecomposeMagicFruitItemId, cost_count,
                  stack == nullptr ? 0u : stack->count);
      return;
    }
    if (!role->ConsumeItem(kDecomposeMagicFruitItemId, cost_count)) {
      out->WriteU8(kTrainerUpLocked);
      return;
    }
  }
  role->SetTrainerSkillLevel(skill_type, next_level);
  repository_->SaveRole(*role);
  out->WriteU8(kTrainerUpOk);
  out->WriteU8(skill_type);
  if (cost_count > 0) {
    PushItemCounts(session, {kDecomposeMagicFruitItemId});
  }
  std::printf("[world] trainerprof battle_uplevel role=%lld type=%u "
              "%u -> %u cost=%u item=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(skill_type),
              static_cast<unsigned>(current),
              static_cast<unsigned>(next_level), cost_count,
              kDecomposeMagicFruitItemId);
}

void World::OnGerPosList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // TK_TeamData::sc_ger_pos_list (0x1e80b14) reads, in order:
  //   sc_ger_pos_list_readList (0x1e806d8) -> u16 count; 0 clears the team,
  //     otherwise per slot a u64 ger uid (looked up with
  //     TK_GerManager::getGerDataByUID, which logs "UID:%llu ger instance not
  //     exist" on a miss), u8 pos where the client indexes pos - 1, then a u16
  //     sub-group count
  //   u8 saved_tag, u8 team flag, then PM_NewTeamManager::recieve_icon
  //     (0x191764c) -> u16 icon count + count * (u8, u8)
  // The old 2-byte stub stopped after the flag, so the client read saved_tag and
  // the icon list past the end of the buffer and never learned which ger is
  // fielded.
  WriteGerPosListPayload(RoleOf(session), out);

  // 0x3B67 is a broadcast, not a reply: TK_TeamData::onServerMsgRecv and
  // TK_SceneLoading::onServerMsgRecv (loading index TRFIGHTPOWER) both wait for
  // it, but no cs_* sender exists. Push the current (MVP) team power after the
  // position list so the loading index can advance.
  SerBuffer power;
  power.WriteU64(0);
  QueuePush(session->id, 0x3B67, power.raw());
}

void World::OnGerStandup(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t pos = 0;
  uint64_t uid = 0;
  // TK_TeamData::cs_ger_standup writes {u8 pos, u64 gerUID}; 0x28a8 replies
  // {u8 status, u8 pos, u64 gerUID} on status 1. The client's
  // PM_NodeFormationTeamGer::onButtonClick1 passes the node's 0-based team
  // index (setData +0x2f0) into PM_LayerGeneralItemList, which adds one.
  if (role == nullptr || !in->ReadU8(&pos) || !in->ReadU64(&uid)) {
    out->WriteU8(2);
    return;
  }
  if (pos < 1 || pos > Role::kFormationSlots ||
      pos > role->FormationSlotLimit()) {
    out->WriteU8(2);
    return;
  }
  Ger* ger = role->FindGer(static_cast<int64_t>(uid));
  if (ger == nullptr) {
    out->WriteU8(2);
    return;
  }
  // If the spirit already stands in a different slot the client's gerUpByGerID
  // only overwrites the requested slot, so refuse instead of leaving a stale
  // duplicate client-side; dragging uses cs_ger_move_pos.
  for (uint8_t other = 1; other <= Role::kFormationSlots; ++other) {
    if (other != pos && role->formation[other - 1] == ger->id) {
      out->WriteU8(2);
      return;
    }
  }
  // gerUpByGerID clears the previous occupant of the target slot before
  // installing the new spirit; mirror that here.
  role->SetFormationSlot(pos, ger->id);
  repository_->SaveRole(*role);
  out->WriteU8(1);
  out->WriteU8(pos);
  out->WriteU64(static_cast<uint64_t>(ger->id));
  std::printf("[world] ger standup role=%lld pos=%u uid=%llu\n",
              static_cast<long long>(role->id), static_cast<unsigned>(pos),
              static_cast<unsigned long long>(uid));
}

void World::OnGerMovePos(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t from = 0;
  uint8_t to = 0;
  // TK_TeamData::cs_ger_move_pos writes {u8 from, u8 to}; 0x28aa replies
  // {u8 status, u8 from, u8 to} and the client swaps the two TeamDataStruct
  // pointers via exchangeGerPos (including an empty target slot).
  if (role == nullptr || !in->ReadU8(&from) || !in->ReadU8(&to)) {
    out->WriteU8(2);
    out->WriteU8(from);
    out->WriteU8(to);
    return;
  }
  if (from < 1 || from > Role::kFormationSlots || to < 1 ||
      to > Role::kFormationSlots || to > role->FormationSlotLimit()) {
    out->WriteU8(2);
    out->WriteU8(from);
    out->WriteU8(to);
    return;
  }
  if (from != to) {
    std::swap(role->formation[from - 1], role->formation[to - 1]);
    role->formation_dirty = true;
    repository_->SaveRole(*role);
  }
  out->WriteU8(1);
  out->WriteU8(from);
  out->WriteU8(to);
  std::printf("[world] ger move_pos role=%lld from=%u to=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(from),
              static_cast<unsigned>(to));
}

void World::OnGerUnload(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t pos = 0;
  // TK_TeamData::cs_ger_unload writes one u8 pos; 0x28ee replies
  // {u8 status, u8 pos} on status 1 (sc_ger_unload reads the pos again to find
  // the TeamDataStruct it must clear).
  if (role == nullptr || !in->ReadU8(&pos)) {
    out->WriteU8(2);
    return;
  }
  if (pos < 1 || pos > Role::kFormationSlots ||
      role->formation[pos - 1] == 0) {
    out->WriteU8(2);
    return;
  }
  role->formation[pos - 1] = 0;
  role->formation_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(1);
  out->WriteU8(pos);
  std::printf("[world] ger unload role=%lld pos=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(pos));
}

void World::OnGerDetail(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t ger_id = 0;
  if (role == nullptr || !in->ReadU64(&ger_id)) {
    out->WriteU8(1);
    return;
  }
  // Client refers to spirits by slot index (0-based) in the MVP.
  if (ger_id >= role->gers.size()) {
    out->WriteU8(2);
    return;
  }
  const Ger& ger = role->gers[static_cast<size_t>(ger_id)];
  const GerProto* proto = catalog_->FindGer(ger.type_id);
  // Real layout (TK_GerManager::sc_ger_detail @0x1faf8c0 -> readValue @0x1fa3c8c):
  // u64 uid, 16 attribute values (u16 except types 3..6, 0x1b, 0x22/0x23,
  // 0x31..0x34 and 100 which are u32), u16 super-attribute row count, then four
  // more u32 attributes (0x22 无视护甲, 0x23 无视法抗, 0x31 物防, 0x32 魔防).
  // The previous body wrote a fake u16 + copyData + u32: it advanced the client's
  // cursor the wrong way and left the 属性 subpage without its online attributes.
  // Type 100 is the speed-growth display value; readValue divides it by 1000 and
  // drops it, and the panel reads the growth from the template anyway.
  const auto attr = [proto](uint32_t type) { return proto == nullptr ? 0 : proto->Attribute(type); };
  out->WriteU64(static_cast<uint64_t>(ger.id));
  out->WriteU16(static_cast<uint16_t>(attr(0x0b)));  // 初始能量
  out->WriteU16(static_cast<uint16_t>(attr(0x0c)));  // 能量上限
  out->WriteU16(static_cast<uint16_t>(attr(7)));     // 暴击
  out->WriteU16(static_cast<uint16_t>(attr(8)));     // 韧性
  out->WriteU16(static_cast<uint16_t>(attr(9)));     // 命中
  out->WriteU16(static_cast<uint16_t>(attr(10)));    // 闪避
  out->WriteU16(static_cast<uint16_t>(attr(0x0d)));  // 吸血
  out->WriteU16(static_cast<uint16_t>(attr(0x0e)));  // 反弹
  out->WriteU16(static_cast<uint16_t>(attr(0x0f)));  // 击晕
  out->WriteU16(static_cast<uint16_t>(attr(0x10)));  // 抗晕
  out->WriteU32(attr(3));                            // 破甲
  out->WriteU32(attr(4));                            // 护甲
  out->WriteU32(attr(5));                            // 法穿
  out->WriteU32(attr(6));                            // 法抗
  out->WriteU32(attr(0x1b));                         // 速度
  out->WriteU32(0);                                  // 100 (discarded by readValue)
  out->WriteU16(0);                                  // super-attribute rows (none)
  out->WriteU32(attr(0x22));                         // 无视护甲
  out->WriteU32(attr(0x23));                         // 无视法抗
  out->WriteU32(attr(0x31));                         // 物防
  out->WriteU32(attr(0x32));                         // 魔防
}

void World::OnGerLieuPosList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // TK_TeamData::sc_ger_lieu_pos_list @0x1e7eef4 reads the lieutenant list with
  // sc_ger_lieu_pos_list_readList @0x1e7ec28 (u16 count, then per record
  // u64 gerUID, u8 slot-1, u16 equipCount + equipCount * u64 itemUID,
  // u16 extraCount + extraCount * (u8, u16)), then a u8 into TK_TeamData+0x150
  // and finally TK_GerManager::sortGerDataArray. The old one-byte stub left the
  // u16 count read past the end of the buffer, so the client looped over stack
  // garbage; the MVP has no lieutenants, so answer a well-formed empty list.
  out->WriteU16(0);  // lieutenant count
  out->WriteU8(0);   // saved flag stored at TK_TeamData+0x150
}

void World::OnGerLieuInfoList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // TK_TeamData::sc_ger_lieu_info_list @0x1e7a158 reads a u16 count and then per
  // lieutenant: u8 index-1, u16 specialID, u8 lock1, u16 atkID, u8 lock2,
  // u16 hp, u8 lock3. No lieutenants in the MVP, so the count alone is enough.
  out->WriteU16(0);
}

void World::OnFormationEffect(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  // PM_FormationEquipManager::sc_formationequip_effect @0x12a4a60 reads:
  //   u8 formation id -> manager+0x21, u16 effect count, per effect a variable
  //   record, then one trailing u8.
  // The generated zero stub left manager+0x21 at 0; PM_LayerFormationTeam::
  // onResetWnd then builds "formation_equip_name0" and
  // getFormationEffectTableIDEii(0, effectId) finds no row in table 61, so
  // PM_TableGetString returns null and createSpriteFrame(null) crashes at
  // PM_NodeFormationTeamEffect::onResetWnd+128.
  // The formation_effect table has rows for formation id 1 with effect ids
  // 1..5, so echo the requested id (default 1) and an empty effect list.
  uint8_t requested = 0;
  in->ReadU8(&requested);
  const uint8_t formation_id = requested == 0 ? 1 : requested;
  out->WriteU8(formation_id);
  // PM_LayerFormationTeam::init builds five effect nodes (ids 1..5). Each node
  // calls PM_FormationEquipManager::getActiveState/getEffectParam, and both fall
  // back to the map end node when the id is missing, which reads past the
  // manager object. Send all five ids with the "locked" flag; the inactive path
  // only touches table strings and labels.
  out->WriteU16(5);
  for (uint8_t id = 1; id <= 5; ++id) {
    out->WriteU8(id);  // effect id (map key)
    if (id == 1) {
      // One unlocked effect so the slot shows its real description and value.
      // FormationEquip_Effect param elements are {u64 value, u8 type}: the
      // value count and the type count must both be 1 for a single param.
      out->WriteU8(1);     // active flag -> FormationEquip_Effect+0x29
      out->WriteU16(1);    // param value count
      out->WriteU64(10);   // param value (shows as +10)
      out->WriteU16(1);    // param type count
      out->WriteU8(1);     // param type
    } else {
      out->WriteU8(0);     // locked
      out->WriteU16(0);    // param value count
      out->WriteU16(0);    // param type count
    }
  }
  out->WriteU8(0);     // trailing byte read after the list
}

void World::OnBattleProgress(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  // Real layout, decoded from PM_AbsolvedInterface::sc_battle_progress @0x118b0d8.
  // There is no status byte; the reply is three lists.
  //   u16 n, n x {u8 type, u16 dungeonId, u16 chapterId, u16 dungeonCount}
  //   u16 n, n x u16 perfectDungeonId
  //   u16 n, n x {u16 chapterId, u16 totalScore, u16 rewardState, u8 hasBossReward}
  // PM_ChapterProgress::read fills +0x18/+0x1a/+0x1c/+0x1e and the getters say
  // getDungeonId is +0x1a while getChapterId is +0x1c, so dungeonId comes before
  // chapterId (the first M8 slice had the two swapped).
  // PM_AbsolvedInterface keeps one PM_ChapterProgress per page
  // (getChapterProgressByType filters the array by `type`). PM_LayerAbsolvedIland
  // reads the chapter progress of the active page and the chapter island uses
  // getChapterId/getDungeonId as its frontier:
  //   chapterId  = chapter containing the next unlocked, uncleared dungeon
  //   dungeonId  = that dungeon (the first still-open node)
  //   dungeonCount = cleared dungeons in the frontier chapter
  // PM_LayerDungeonUnit::toFight @0x159da64 proves this semantics: after a win
  // it checks `progress.dungeonId <= clickedDungeonId`, advances the local
  // frontier to clickedId + 1 (or the first dungeon of chapterId + 1 when the
  // chapter ends), and unlocks the next node. Sending just one row per page
  // also replaces the old extra "chapter 2 is unlocked with dungeonId 0" row,
  // which left updateDungeonData with nothing touchable on the next chapter.
  struct ProgressRow {
    uint16_t type = 0;
    uint16_t dungeon_id = 0;
    uint16_t chapter_id = 0;
    uint16_t dungeon_count = 0;
  };
  std::vector<ProgressRow> rows;
  std::vector<uint16_t> pages;
  for (const StageProto& chapter : catalog_->stages()) {
    if (std::find(pages.begin(), pages.end(), chapter.page) == pages.end()) {
      pages.push_back(chapter.page);
    }
  }
  for (uint16_t page : pages) {
    const StageProto* last_chapter = nullptr;
    uint32_t last_dungeon_id = 0;
    uint16_t last_cleared = 0;
    bool found = false;
    for (const StageProto& chapter : catalog_->stages()) {
      if (chapter.page != page) continue;
      last_chapter = &chapter;
      uint16_t cleared = 0;
      for (uint32_t dungeon_id : catalog_->DungeonsOfChapter(chapter.id)) {
        last_dungeon_id = dungeon_id;
        const uint8_t stars = role == nullptr ? 0 : role->DungeonStars(dungeon_id);
        if (stars > 0) {
          ++cleared;
          continue;
        }
        if (found) continue;
        const DungeonProto* dungeon = catalog_->FindDungeon(dungeon_id);
        if (dungeon != nullptr && DungeonUnlocked(role, *dungeon)) {
          rows.push_back(ProgressRow{page, static_cast<uint16_t>(dungeon_id),
                                     static_cast<uint16_t>(chapter.id), cleared});
          found = true;
        }
      }
      last_cleared = cleared;
    }
    if (!found && last_chapter != nullptr && last_dungeon_id != 0) {
      // The whole page is cleared. Keep the last chapter as the frontier and
      // point one past its last dungeon so hasPassed/updateDungeonData treat
      // every node as cleared without inventing a chapter.
      rows.push_back(ProgressRow{page, static_cast<uint16_t>(last_dungeon_id + 1),
                                 static_cast<uint16_t>(last_chapter->id), last_cleared});
    }
  }

  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const ProgressRow& row : rows) {
    out->WriteU8(static_cast<uint8_t>(row.type));
    out->WriteU16(row.dungeon_id);
    out->WriteU16(row.chapter_id);
    out->WriteU16(row.dungeon_count);
  }

  // PM_AbsolvedInterface::addPerfectDungeonID feeds a std::set<u16> that
  // isDungeonPerfect(dungeonId) looks up, so these have to be dungeon ids.
  std::vector<uint16_t> perfect;
  for (const DungeonProto& dungeon : catalog_->dungeons()) {
    if (role != nullptr && role->DungeonStars(dungeon.id) == 3) {
      perfect.push_back(static_cast<uint16_t>(dungeon.id));
    }
  }
  out->WriteU16(static_cast<uint16_t>(perfect.size()));
  for (uint16_t dungeon_id : perfect) out->WriteU16(dungeon_id);

  // PM_ChapterRewardState::read is {u16 chapterId, u16 totalScore, u16
  // rewardState, u8 hasBossReward}. The reward list is per cleared chapter,
  // independent of the one frontier row per page above.
  struct ChapterScore {
    const StageProto* chapter = nullptr;
    uint16_t total_stars = 0;
  };
  std::vector<ChapterScore> scored;
  for (const StageProto& chapter : catalog_->stages()) {
    uint16_t cleared = 0;
    uint16_t total_stars = 0;
    for (uint32_t dungeon_id : catalog_->DungeonsOfChapter(chapter.id)) {
      const uint8_t stars = role == nullptr ? 0 : role->DungeonStars(dungeon_id);
      if (stars > 0) {
        ++cleared;
        total_stars = static_cast<uint16_t>(total_stars + stars);
      }
    }
    if (cleared > 0) scored.push_back(ChapterScore{&chapter, total_stars});
  }
  out->WriteU16(static_cast<uint16_t>(scored.size()));
  for (const ChapterScore& row : scored) {
    out->WriteU16(static_cast<uint16_t>(row.chapter->id));
    out->WriteU16(row.total_stars);
    // rewardState is the claimed star-box bitmask (bit 0 = box 1), which is
    // exactly what cs_battle_star_reward sets. The last byte is misnamed
    // hasBossReward: PM_AbsolvedInterface::sc_battle_progress copies it straight
    // into PM_ChapterInterface::setBossBoxState, and both the island node and
    // PM_LayerDungeonUnit switch on the state code rather than a bool:
    //   4 = boss cleared, box claimable (claim callback enabled)
    //   5 = boss box claimed
    //   6 = boss not ready / chapter still incomplete
    // Sending 1 left the island chest looking claimed and disabled its callback.
    out->WriteU16(role == nullptr ? 0 : role->ChapterRewardState(row.chapter->id));
    uint8_t boss_state = 6;
    if (role != nullptr && row.chapter->boss_dungeon_id != 0) {
      if (role->BossRewardClaimed(row.chapter->id)) {
        boss_state = 5;
      } else if (role->DungeonStars(row.chapter->boss_dungeon_id) > 0) {
        boss_state = 4;
      }
    }
    out->WriteU8(boss_state);
  }
  // PM_AbsolvedInterface::sc_battle_progress reads a trailing page hint:
  // 1 forces the normal page, 2 forces the archipelago page, anything else
  // leaves the client's current tab alone. The server does not track which
  // tab a client is viewing (or whether it is on the hard page), so 0 keeps
  // the page the player actually selected.
  out->WriteU8(0);
}

void World::OnBattleInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t type = 0;
  uint16_t chapter_id = 0;
  // cs_battle_info (0x27DB) is {u8 type, u16 chapterId}, not a dungeon id:
  // PM_ChapterInterface::onEntryClicked @0x120fe48 sends the interface's own
  // type (+0x28) and chapter id (+0x2c), and PM_ChapterInterface::sc_battle_info
  // @0x120fc2c rejects a reply whose type differs from that type. The chapter
  // row is what owns the dungeon list this reply carries.
  if (!in->ReadU8(&type) || !in->ReadU16(&chapter_id)) {
    out->WriteU8(0);
    out->WriteU16(0);
    out->WriteU8(0);
    out->WriteU16(0);
    out->WriteU16(0);
    out->WriteU16(0);
    return;
  }
  const StageProto* chapter = catalog_->FindStage(chapter_id);
  // PM_BattleInfo::read @0x1bca220: u8 type, u16 chapterId, then updateInfo:
  // u8 perfect, u16 n + n x PM_DungeonInfo{u16 dungeonID, u16 restTimes,
  // u8 bestScore, u16 resetTimes}, u16 totalDungeon, u16 starRewarded.
  out->WriteU8(chapter == nullptr ? 0 : static_cast<uint8_t>(chapter->page));
  out->WriteU16(chapter == nullptr ? 0 : static_cast<uint16_t>(chapter->id));
  if (chapter == nullptr) {
    out->WriteU8(0);
    out->WriteU16(0);
    out->WriteU16(0);
    out->WriteU16(0);
    return;
  }
  const std::vector<uint32_t>& dungeons = catalog_->DungeonsOfChapter(chapter->id);
  const uint32_t today = LocalDay(std::time(nullptr));
  out->WriteU8(ChapterPerfect(role, *catalog_, *chapter) ? 1 : 0);
  out->WriteU16(static_cast<uint16_t>(dungeons.size()));
  for (uint32_t id : dungeons) {
    const DungeonProto* entry = catalog_->FindDungeon(id);
    const uint16_t max_times = entry == nullptr ? 0 : entry->max_times;
    const uint16_t used = role == nullptr ? 0 : role->DungeonUsed(id, today);
    out->WriteU16(static_cast<uint16_t>(id));
    out->WriteU16(max_times > used ? max_times - used : 0);  // restTimes
    out->WriteU8(role == nullptr ? 0 : role->DungeonStars(id));  // bestScore
    out->WriteU16(role == nullptr ? 0 : role->DungeonResetTimes(id, today));  // resetTimes
  }
  out->WriteU16(static_cast<uint16_t>(dungeons.size()));  // totalDungeon
  // PM_BattleInfo::setStarRewarded: the same claimed-star-box bitmask
  // sc_battle_progress carries; PM_NodeChapterReward::onResetWnd draws the box
  // icons from it, so a fresh cs_battle_info must not zero it after a claim.
  out->WriteU16(role == nullptr ? 0 : role->ChapterRewardState(chapter->id));
}

void World::OnBattleChallenge(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t type = 0;
  uint16_t dungeon_id = 0;
  // cs_battle_challenge (0x27DE) is {u8 type, u16 dungeonId}
  // (PM_AbsolvedInterface::cs_battle_challenge @0x1189e50). The status bytes the
  // client maps to UI (TK_NetStructFight::sc_battle_challenge @0x1d9bfa4):
  // 1 = resolved battle + reward, 2 = daily limit text, 3 = recharge window,
  // 4 = "训练师，您还不能挑战这个关卡！", 0 = play the battle.
  if (role == nullptr || !in->ReadU8(&type) || !in->ReadU16(&dungeon_id)) {
    out->WriteU8(kBattleStatusLocked);
    return;
  }
  // Two catalogues share cs_battle_challenge: the chapter dungeons (type 0) and
  // the special dungeons from chapter_special.xml (type 1 elite, 2 treasure,
  // 3 adventure). The latter have no chapter row, so they only check their own
  // activeneedpass and skip the chapter level gate.
  const DungeonProto* dungeon = catalog_->FindDungeon(dungeon_id);
  const SpecialDungeonProto* special =
      dungeon == nullptr ? catalog_->FindSpecialDungeon(dungeon_id) : nullptr;
  const StageProto* chapter =
      dungeon == nullptr ? nullptr : catalog_->FindStage(dungeon->chapter_id);
  if (dungeon != nullptr) {
    if (chapter == nullptr || type != chapter->page) {
      out->WriteU8(kBattleStatusLocked);
      return;
    }
    // The chain: this dungeon's own activeneedpass, plus the chapter's level gate.
    if (role->level < chapter->need_level || !DungeonUnlocked(role, *dungeon)) {
      out->WriteU8(kBattleStatusLocked);
      return;
    }
  } else if (special != nullptr) {
    if (type != special->special_type) {
      out->WriteU8(kBattleStatusLocked);
      return;
    }
    if (special->need_pass != 0 && role->DungeonStars(special->need_pass) == 0) {
      out->WriteU8(kBattleStatusLocked);
      return;
    }
  } else {
    out->WriteU8(kBattleStatusLocked);
    return;
  }
  const uint32_t energy_cost = dungeon != nullptr ? dungeon->energy_cost : special->energy_cost;
  const uint16_t max_times = dungeon != nullptr ? dungeon->max_times : special->max_times;
  const uint32_t reward_exp = dungeon != nullptr ? dungeon->reward_exp : special->reward_exp;
  const uint32_t reward_gold = dungeon != nullptr ? dungeon->reward_gold : special->reward_gold;
  const uint32_t enemy_type_id =
      dungeon != nullptr ? dungeon->enemy_type_id : special->enemy_type_id;
  const uint16_t enemy_level = dungeon != nullptr ? dungeon->enemy_level : special->enemy_level;
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  // `maxtimes` is the daily attempt budget; the client shows the remainder as
  // PM_DungeonInfo.restTimes and status 2 pops 此关卡已经达到今日的冒险上限.
  if (max_times != 0 && role->DungeonUsed(dungeon_id, today) >= max_times) {
    out->WriteU8(kBattleStatusDailyLimit);
    return;
  }
  RegenerateEnergy(role, now);
  if (role->energy < energy_cost) {
    out->WriteU8(kBattleStatusEnergy);
    return;
  }
  const Ger* fielded = FirstFieldedGer(*role);
  if (fielded == nullptr) {
    out->WriteU8(kBattleStatusLocked);
    return;
  }

  const Ger& ger = *fielded;
  const GerProto* proto = catalog_->FindGer(ger.type_id);
  if (proto == nullptr) {
    out->WriteU8(kBattleStatusLocked);
    return;
  }
  const BattleActor player = MakePlayerActor(
      *catalog_, *role, *proto, ger.level, ger.intelligence_lv);
  const BattleActor enemy = MakeEnemy(*catalog_, enemy_type_id, enemy_level);

  role->energy = static_cast<uint16_t>(role->energy - energy_cost);
  // Attempts are spent on entering, win or lose, exactly like the energy.
  role->ConsumeDungeonAttempt(dungeon_id, max_times, today);
  const uint64_t seed = (static_cast<uint64_t>(role->id) << 32) ^ (++next_ger_id_);
  const BattleTeam player_team = MakePlayerTeam(*catalog_, *role);
  const BattleTeam enemy_team = MakeEnemyTeam(enemy);
  const bool team_battle = UseTeamBattle(player_team, enemy_team);
  BattleResult result;
  if (team_battle) {
    result = ResolveTeamBattle(player_team, enemy_team, seed, reward_exp,
                               reward_gold, &skill_catalog_);
  } else {
    result = ResolveBattle(player, enemy, seed, reward_exp, reward_gold);
  }

  role->AddGerExp(ger.id, result.exp, &ExpToNext);
  role->AddExp(result.exp, &ExpToNext);
  role->gold += result.gold;
  // Stars are the best rating ever earned on this dungeon, so a worse replay
  // must not overwrite a better one (RecordDungeonClear only keeps
  // improvements). highest_stage counts completed chapters for the role
  // snapshot; the chapter chain itself reads dungeon_clear.
  const uint8_t stars = BattleStars(result);
  if (result.win) {
    role->RecordDungeonClear(dungeon_id, stars, result.rounds);
    // highest_stage counts completed chapters, so the special dungeons (no
    // chapter row) never move it.
    // highest_stage is the number of cleared normal chapters; the hard and
    // archipelago pages restart their numbering at 1, so only page 1 moves it.
    if (dungeon != nullptr && chapter->page == 1 &&
        ChapterCompleted(role, *catalog_, *chapter) &&
        chapter->number > role->highest_stage) {
      role->highest_stage = chapter->number;
    }
  }
  repository_->InsertBattle(role->id, dungeon_id, seed, result.win);
  // Energy, exp, gold and the clear all changed. The 1 Hz autosave would pick
  // them up a second later, but a restart in between silently refunded the
  // energy and dropped the reward, so save while still holding the lock.
  repository_->SaveRole(*role);
  // The battle reply carries no money or energy, so the top bar has to be told:
  // 0x277D/0x277F for the gold the fight paid and 0x2782 for the energy it cost.
  PushCurrency(session);
  PushEnergy(session);
  // Chapter clears (104) and level/first-spirit exp (300/2001) are derived from
  // this fight; announce newly claimable achievement rows.
  PushAchievementChange(session,
                        {kTaskConditionLevel, kTaskConditionChapter,
                         kTaskConditionFightPower});

  // Status 1 is the settlement reply. TK_NetStructFight::sc_battle_challenge
  // @0x1d9bfa4 reads three payloads in order and then pushes
  // TK_SceneGame::scene: sc_fight_request @0x1d9bcb4 (the replay),
  // sc_fight_reward @0x1d9ae5c (the loot) and sc_fight_sore @0x1d9b11c (the
  // star rating). Status 0 has no branch in that switch - it returns nullptr and
  // PM_LayerDungeonUnit::toFight @0x149da64 drops the cached buffer - so this is
  // the only reply the client acts on.
  out->WriteU8(kBattleStatusSettle);
  out->WriteU16(static_cast<uint16_t>(dungeon_id));
  // sc_fight_request -> structDatas @0x1d9b334. The fighter list cannot be
  // empty: TK_SceneGame::loadArmy dereferences it and the old `u16 0` payload
  // was a guaranteed SIGSEGV the first time a real fight reached the scene
  // (M11 slice 2 found it through the dojang; the dungeon UI is unreachable on
  // this client, so nothing ever got here). WriteStructDatas replays the battle
  // log as real attack/hurt actions and fills the damage columns of both units.
  if (team_battle) {
    WriteTeamStructDatas(out, player_team, enemy_team, result);
  } else {
    uint64_t damage_dealt = 0;
    for (const BattleLogEntry& entry : result.log) {
      if (entry.actor == 0) damage_dealt += entry.damage;
    }
    damage_dealt = std::min<uint64_t>(damage_dealt, enemy.max_hp);
    if (damage_dealt == 0) damage_dealt = 1;
    WriteStructDatas(out, player, enemy, result, damage_dealt, enemy.max_hp, result.win);
  }
  // sc_fight_reward -> p_reward: u16 hasReward (its low byte must be non-zero,
  // 0 ends the parse), u32 exp, u32 coin, u16 spirit rows, u32 reputation,
  // u16 item rows, u16 ger rows, u32 trailer. p_reward always carries three
  // lists (TK_NetStructFight::sc_fight_reward @0x1e9ae5c reads the third one
  // before the trailer); we send no rows in any of them.
  out->WriteU16(1);
  out->WriteU32(result.exp);
  out->WriteU32(result.gold);
  out->WriteU16(0);  // spirit exp rows
  out->WriteU32(0);  // reputation
  out->WriteU16(0);  // item rows
  out->WriteU16(0);  // ger rows
  out->WriteU32(0);  // trailer
  // sc_fight_sore: the star rating the settlement page shows.
  out->WriteU8(stars);
  // Telemetry (never read by the client).
  out->WriteU32(dungeon_id);
  out->WriteU64(seed);
  out->WriteU32(result.exp);
  out->WriteU32(result.gold);
  out->WriteU16(static_cast<uint16_t>(result.log.size()));
  for (const BattleLogEntry& entry : result.log) {
    out->WriteU8(entry.round);
    out->WriteU8(entry.actor);
    out->WriteU32(entry.damage);
    out->WriteU32(entry.hp_left);
  }
  const uint32_t log_chapter = dungeon != nullptr ? chapter->id : special->belong_chapter_id;
  std::printf("[world] battle role=%lld dungeon=%u chapter=%u seed=%llu win=%d stars=%u "
              "exp=%u gold=%u rounds=%u hp=%u/%u\n",
              static_cast<long long>(role->id), dungeon_id, log_chapter,
              static_cast<unsigned long long>(seed), result.win ? 1 : 0, stars, result.exp,
              result.gold, result.rounds, result.player_hp_left, result.player_max_hp);
}

void World::OnBattleStarReward(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint16_t chapter_id = 0;
  uint16_t box = 0;
  // cs_battle_star_reward (0x27E9) is {u16 chapterId, u16 boxIndex}:
  // PM_ChapterInterface::cs_battle_star_reward @0x12100d0 writes the chapter id
  // from PM_ChapterData+0x18 and the box index from PM_NodeChapterReward+0x252
  // (set to 1/2/3 by on1/2/3Click); onToGetReward @0x1965848 is the sender.
  // Reply 0x27EA (PM_LayerDungeonUnit::onServerMsgRecv @0x159e85c):
  // u8 status; 1 means success and is followed by the new rewardState bitmask
  // (setStarRewarded), a u16 reward-row count and that many p_reward_info2
  // blocks (five u32 + item list + ger list). The client then reloads the box
  // icons from the bitmask, so sending the chapter id here (the old reply) left
  // the char's boxes wrong and misaligned the payload. Anything else maps to a
  // text id and shows no reward.
  if (role == nullptr || !in->ReadU16(&chapter_id) || !in->ReadU16(&box)) {
    out->WriteU8(kStarRewardRefused);
    return;
  }
  const StageProto* chapter = catalog_->FindStage(chapter_id);
  if (chapter == nullptr || box == 0 || box > chapter->reward_ids.size()) {
    out->WriteU8(kStarRewardRefused);
    return;
  }
  const ChapterRewardProto* reward =
      catalog_->FindChapterReward(chapter->reward_ids[box - 1]);
  const std::vector<uint32_t>& dungeons = catalog_->DungeonsOfChapter(chapter_id);
  // Thresholds match PM_NodeChapterReward::on1/2/3Click @0x1965a00/0x1965c78/
  // 0x1966108: box 1 needs one star per dungeon (max/3), box 2 two, box 3 all
  // three (max = 3 * dungeon count).
  uint32_t total_stars = 0;
  for (uint32_t dungeon_id : dungeons) total_stars += role->DungeonStars(dungeon_id);
  const uint32_t need_stars = static_cast<uint32_t>(dungeons.size()) * box;
  if (reward == nullptr || dungeons.empty() || total_stars < need_stars) {
    out->WriteU8(kStarRewardRefused);
    return;
  }
  const uint16_t bit = static_cast<uint16_t>(1u << (box - 1));
  if (!role->ClaimChapterReward(chapter_id, bit)) {
    out->WriteU8(kStarRewardRefused);
    return;
  }

  const GrantedRewards granted = GrantRewards(role, reward->entries);
  // The bag only refreshes on cs_item_bag (0x2969) and the client does not
  // resend that while a panel is open, so a grant must say what it added; both
  // pushes have to reach the client before the reply redraws the panel/top bar.
  PushItems(session, granted.items, granted.new_items, /*pre_push=*/true);
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0) {
    PushCurrency(session, /*pre_push=*/true);
  }
  repository_->SaveRole(*role);

  out->WriteU8(kStarRewardOk);
  // Full post-claim bitmask (bit0/1/2 = box1/2/3); the client calls
  // PM_BattleInfo::setStarRewarded with it before refreshing the box icons.
  out->WriteU16(role->ChapterRewardState(chapter_id));
  out->WriteU16(1);  // one p_reward_info2 block for this box
  // p_reward_info2::read @0x1e9cc70: coin, roleExp, gerExp, gold, reputation,
  // then pItemView items and p_ger_view spirits (none here). pItemView::read
  // @0x1e9cab4 fills +0x18/+0x1a/+0x1c/+0x1e and the setters say that is
  // typeID, level, rank, num - the count is the last u16, not the second one.
  out->WriteU32(granted.coin);
  out->WriteU32(0);  // role exp
  out->WriteU32(0);  // ger exp
  out->WriteU32(granted.gold);
  // 徽章 (currency 3): the box tables hand out 20006 next to 20007/20008 (10101
  // pays 10000 金币 + 100 徽章 + 100 钻石 + 3 装备神石), and GrantRewards routes it
  // onto Role::badge, so the popup's reputation counter is where it belongs.
  out->WriteU32(granted.badge);
  out->WriteU16(static_cast<uint16_t>(granted.items.size()));
  for (const RewardEntry* entry : granted.items) {
    out->WriteU16(static_cast<uint16_t>(entry->value));  // item type id
    out->WriteU16(0);                                    // item level
    out->WriteU8(0);                                     // item rank
    out->WriteU16(static_cast<uint16_t>(entry->count));   // item num
  }
  out->WriteU16(0);  // ger count
  std::printf("[world] star reward role=%lld chapter=%u box=%u coin=%u gold=%u items=%zu\n",
              static_cast<long long>(role->id), chapter_id, box, granted.coin, granted.gold,
              granted.items.size());
}

void World::OnBattleObtainBossReward(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t type = 0;
  uint16_t chapter_id = 0;
  uint16_t dungeon_id = 0;
  // cs_battle_obtain_boss_reward (0x27F1) is {u8 type, u16 chapterId, u16
  // dungeonId}: PM_LayerDungeonUnit::onBossBoxConmmit @0x1497ef0 sends the
  // chapter type, the chapter id and the current dungeon id.
  // Reply 0x27F2 (PM_AbsolvedInterface::sc_battle_obtain_boss_reward @0x1189d6c
  // and PM_NodeAbsolvedIland::onServerMsgRecv @0x1a2d284 case 0x27f2):
  // u8 status, u8 flag, u16 chapterId, u16 dungeonId, u16 rewardRows, then that
  // many TK_RewardData/p_reward_info2 rows. The client consumes all three u16s
  // and uses the last as the row count, so a reply ending at dungeonId makes it
  // read past the frame instead of showing the reward popup. The claim only
  // runs when status and flag are both 1.
  if (role == nullptr || !in->ReadU8(&type) || !in->ReadU16(&chapter_id) ||
      !in->ReadU16(&dungeon_id)) {
    out->WriteU8(kBossRewardRefused);
    out->WriteU8(0);
    out->WriteU16(0);
    out->WriteU16(0);
    return;
  }
  const StageProto* chapter = catalog_->FindStage(chapter_id);
  // The boss box belongs to the chapter's last dungeon and only opens once that
  // dungeon has been cleared; claiming is once per chapter.
  if (chapter == nullptr || type != chapter->page ||
      dungeon_id != chapter->boss_dungeon_id || chapter->boss_rewards.empty() ||
      role->DungeonStars(dungeon_id) == 0 || role->BossRewardClaimed(chapter_id)) {
    out->WriteU8(kBossRewardRefused);
    out->WriteU8(0);
    out->WriteU16(chapter_id);
    out->WriteU16(dungeon_id);
    return;
  }
  const GrantedRewards granted = GrantRewards(role, chapter->boss_rewards);
  // The bag only refreshes on cs_item_bag (0x2969) and the client does not
  // resend that while a panel is open, so the pushes must reach it before the
  // reply redraws the island/dungeon boss box.
  PushItems(session, granted.items, granted.new_items, /*pre_push=*/true);
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0 ||
      granted.medal != 0) {
    PushCurrency(session, /*pre_push=*/true);
  }
  role->ClaimBossReward(chapter_id);
  repository_->SaveRole(*role);

  out->WriteU8(kBossRewardOk);
  out->WriteU8(kBossRewardOk);
  out->WriteU16(chapter_id);
  out->WriteU16(dungeon_id);
  out->WriteU16(1);  // one TK_RewardData row for the whole boss box
  // p_reward_info2::read: coin, roleExp, gerExp, gold, reputation, then the
  // pItemView and p_ger_view lists (the same layout star rewards use).
  out->WriteU32(granted.coin);
  out->WriteU32(0);  // role exp
  out->WriteU32(0);  // ger exp
  out->WriteU32(granted.gold);
  out->WriteU32(granted.badge);
  out->WriteU16(static_cast<uint16_t>(granted.items.size()));
  for (const RewardEntry* entry : granted.items) {
    out->WriteU16(static_cast<uint16_t>(entry->value));  // item type id
    out->WriteU16(0);                                    // item level
    out->WriteU8(0);                                     // item rank
    out->WriteU16(static_cast<uint16_t>(entry->count));   // item num
  }
  out->WriteU16(0);  // ger count
  std::printf("[world] boss reward role=%lld chapter=%u dungeon=%u coin=%u gold=%u "
              "items=%zu\n",
              static_cast<long long>(role->id), chapter_id, dungeon_id, granted.coin,
              granted.gold, granted.items.size());
}

void World::OnBattleResetDungeon(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t type = 0;
  uint16_t dungeon_id = 0;
  // cs_battle_reset_dungeon (0x27EB) is {u8 type, u16 dungeonId}, sent by
  // PM_LayerDungeonUnit::goRestDungeon @0x1497ca0. Reply 0x27EC
  // (PM_ChapterInterface::sc_battle_reset_dungeon @0x12103f8): u8 status; 1 means
  // success and is followed by a u16 echo, any other value maps to a text id.
  if (role == nullptr || !in->ReadU8(&type) || !in->ReadU16(&dungeon_id)) {
    out->WriteU8(1);
    return;
  }
  const DungeonProto* dungeon = catalog_->FindDungeon(dungeon_id);
  const StageProto* chapter =
      dungeon == nullptr ? nullptr : catalog_->FindStage(dungeon->chapter_id);
  if (dungeon == nullptr || chapter == nullptr || type != chapter->page ||
      dungeon->max_times == 0 || role->gold < kDungeonResetCost) {
    out->WriteU8(kResetDungeonRefused);
    return;
  }
  role->gold -= kDungeonResetCost;
  role->ResetDungeonAttempt(dungeon_id, LocalDay(std::time(nullptr)));
  repository_->SaveRole(*role);
  out->WriteU8(kResetDungeonOk);
  out->WriteU16(dungeon_id);
  PushCurrency(session);  // 1000 金币 spent
  std::printf("[world] reset dungeon role=%lld dungeon=%u cost=%lld gold=%lld\n",
              static_cast<long long>(role->id), dungeon_id,
              static_cast<long long>(kDungeonResetCost), static_cast<long long>(role->gold));
}

void World::OnItemBag(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(1);
    return;
  }
  // Real layout (ItemManager::sc_item_bag -> sc_item_new): u16 a, u16 b == 1,
  // then u16 count and per item u64 uid + ReadFromItemSteam(b=1). The old reply
  // prefixed a stray u8, so sc_item_bag read b as 0x0100 (no refresh) and
  // sc_item_new read count = items << 8: one item survived on stale stack
  // values, two items made it look up a garbage itemID and crash.
  WriteItemBag(*role, out);

  // TK_SceneLoading::initData also registers 0x2984 (ItemManager::sc_item_bag)
  // and its loading index only advances on that command, so the same bag has to
  // follow as a separate server-initiated frame.
  PushBagRefresh(session, /*pre_push=*/false);

  // PushBagRefresh queues 0x296D sc_item_equip after the bag: it is the only
  // frame that carries ItemData+0x48, and sc_item_bag erases every ItemData.
}

void World::OnItemEquip(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // ItemManager::sc_item_equip @0x1ca9a44 reads u16 count and then one
  // ReadFromEquipSteam(b=0) record per item; it looks each uid up with
  // getItemDataByUID and calls setItemGerID/setItemPos on the existing ItemData.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU16(0);
    return;
  }
  WriteEquipList(*role, out);
}

namespace {

bool IsTrainerEquipPos(uint8_t pos) {
  if (pos >= 0x6f && pos <= 0x72) return true;
  if (pos >= 0x79 && pos <= 0x7e) return true;
  return pos >= 0x83 && pos <= 0x8e;
}

bool IsValidEquipPos(uint64_t ger_uid, uint8_t pos) {
  if (ger_uid == kTrainerEquipGerId) return IsTrainerEquipPos(pos);
  return pos >= 1 && pos <= kMaxSpiritEquipPos;
}

}  // namespace

void World::OnItemUpEquip(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t ger_uid = 0;
  uint8_t pos = 0;
  uint64_t item_uid = 0;
  uint64_t old_ger_uid = 0;
  if (role == nullptr || !in->ReadU64(&ger_uid) || !in->ReadU8(&pos) ||
      !in->ReadU64(&item_uid) || !in->ReadU64(&old_ger_uid)) {
    out->WriteU8(kItemEquipBadPos);
    std::printf("[world] item up_equip role=%lld malformed\n",
                role == nullptr ? 0LL : static_cast<long long>(role->id));
    return;
  }
  uint8_t status = kItemEquipOk;
  const uint32_t item_id =
      item_uid <= 0xFFFFFFFFULL ? static_cast<uint32_t>(item_uid) : 0;
  if (!IsValidEquipPos(ger_uid, pos)) {
    status = kItemEquipBadPos;
  } else if (ger_uid != kTrainerEquipGerId &&
             role->FindGer(static_cast<int64_t>(ger_uid)) == nullptr) {
    status = kItemEquipNoGer;
  } else if (item_id == 0 || role->FindItem(item_id) == nullptr) {
    status = kItemEquipNoItem;
  }
  if (status == kItemEquipOk) {
    const auto old_equips = role->equips;
    const bool old_dirty = role->equips_dirty;
    for (auto it = role->equips.begin(); it != role->equips.end();) {
      if (it->second.ger_id == ger_uid && it->second.pos == pos) {
        it = role->equips.erase(it);
      } else {
        ++it;
      }
    }
    role->equips.erase(item_id);
    role->equips[item_id] = EquipRecord{item_id, ger_uid, pos};
    role->equips_dirty = true;
    if (!repository_->SaveRole(*role)) {
      role->equips = old_equips;
      role->equips_dirty = old_dirty;
      status = kItemEquipFail;
    }
  }
  out->WriteU8(status);
  if (status == kItemEquipOk) {
    out->WriteU64(ger_uid);
    out->WriteU8(pos);
    out->WriteU64(static_cast<uint64_t>(item_id));
  }
  std::printf("[world] item up_equip role=%lld ger=%llu pos=%u item=%llu old_ger=%llu "
              "status=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned long long>(ger_uid),
              static_cast<unsigned>(pos), static_cast<unsigned long long>(item_uid),
              static_cast<unsigned long long>(old_ger_uid), static_cast<unsigned>(status));
}

void World::OnItemDownEquip(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t ger_uid = 0;
  uint8_t pos = 0;
  if (role == nullptr || !in->ReadU64(&ger_uid) || !in->ReadU8(&pos)) {
    out->WriteU8(kItemEquipBadPos);
    std::printf("[world] item down_equip role=%lld malformed\n",
                role == nullptr ? 0LL : static_cast<long long>(role->id));
    return;
  }
  uint8_t status = kItemEquipOk;
  uint32_t item_id = 0;
  if (!IsValidEquipPos(ger_uid, pos)) {
    status = kItemEquipBadPos;
  } else if (ger_uid != kTrainerEquipGerId &&
             role->FindGer(static_cast<int64_t>(ger_uid)) == nullptr) {
    status = kItemEquipNoGer;
  } else {
    for (const auto& [id, rec] : role->equips) {
      if (rec.ger_id == ger_uid && rec.pos == pos && role->FindItem(id) != nullptr) {
        item_id = id;
        break;
      }
    }
    if (item_id == 0) status = kItemEquipNoItem;
  }
  if (status == kItemEquipOk) {
    const auto old_equips = role->equips;
    const bool old_dirty = role->equips_dirty;
    role->equips.erase(item_id);
    role->equips_dirty = true;
    if (!repository_->SaveRole(*role)) {
      role->equips = old_equips;
      role->equips_dirty = old_dirty;
      status = kItemEquipFail;
    }
  }
  out->WriteU8(status);
  if (status == kItemEquipOk) {
    // sc_item_down_equip @0x1da9fc8 reads the gerID and pos back, then finds
    // the equipped ItemData by (gerID, pos) and clears its gerID/pos.
    out->WriteU64(ger_uid);
    out->WriteU8(pos);
  }
  std::printf("[world] item down_equip role=%lld ger=%llu pos=%u item=%u status=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned long long>(ger_uid),
              static_cast<unsigned>(pos), item_id, static_cast<unsigned>(status));
}

void World::OnItemReinforce(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t item_uid = 0;
  uint64_t ger_uid = 0;
  if (role == nullptr || !in->ReadU64(&item_uid) || !in->ReadU64(&ger_uid)) {
    out->WriteU8(kItemReinforceNoItem);
    std::printf("[world] item reinforce role=%lld malformed\n",
                role == nullptr ? 0LL : static_cast<long long>(role->id));
    return;
  }
  uint8_t status = kItemReinforceOk;
  uint32_t item_id = 0;
  uint32_t cost = 0;
  uint8_t currency = kCurrencyGold;
  uint16_t old_level = 1;
  uint16_t new_level = 1;
  const ItemProto* proto = nullptr;
  const bool trainer = ger_uid == kTrainerEquipGerId;
  if (item_uid == 0 || item_uid > UINT32_MAX) {
    status = kItemReinforceNoItem;
  } else {
    item_id = static_cast<uint32_t>(item_uid);
    const ItemStack* stack = role->FindItem(item_id);
    proto = catalog_->FindItem(item_id);
    if (stack == nullptr || stack->count == 0 || proto == nullptr) {
      status = kItemReinforceNoItem;
    } else {
      old_level = role->ItemLevel(item_id);
      // Trainer gear's PM_NodeEquipmentTrainRoleItemUpdate caps at 300; spirit
      // gear's PM_NodeEquipmentTrainLevelup caps at 600. Both refuse an item
      // whose current level is >= the role level while the role is below the
      // hard cap, which is the same as newLevel <= min(cap, role.level).
      const uint16_t hard_cap = trainer ? 300 : kMaxItemReinforceLevel;
      const uint16_t cap = std::min<uint16_t>(hard_cap, role->level);
      if (old_level >= cap) {
        status = kItemReinforceLevelCap;
      } else {
        const Catalog::ItemEnhanceQuote quote = catalog_->ItemEnhanceCost(
            item_id, proto->type, proto->star, old_level, trainer);
        cost = quote.cost;
        currency = quote.currency;
        if (cost == 0 || (currency != kCurrencyGold && currency != kCurrencyBadge)) {
          status = kItemReinforceFail;
        } else if (currency == kCurrencyBadge
                       ? role->badge < cost
                       : role->gold < static_cast<int64_t>(cost)) {
          status = kItemReinforceNoGold;
        } else {
          const int64_t old_gold = role->gold;
          const uint64_t old_badge = role->badge;
          const auto level_it = role->item_levels.find(item_id);
          const bool had_level = level_it != role->item_levels.end();
          const uint16_t previous = had_level ? level_it->second : 1;
          const bool old_dirty = role->item_levels_dirty;
          if (currency == kCurrencyBadge) {
            role->badge -= cost;
          } else {
            role->gold -= static_cast<int64_t>(cost);
          }
          role->SetItemLevel(item_id, static_cast<uint16_t>(old_level + 1));
          if (!repository_->SaveRole(*role)) {
            role->gold = old_gold;
            role->badge = old_badge;
            if (had_level) {
              role->item_levels[item_id] = previous;
            } else {
              role->item_levels.erase(item_id);
            }
            role->item_levels_dirty = old_dirty;
            status = kItemReinforceFail;
          } else {
            new_level = static_cast<uint16_t>(old_level + 1);
          }
        }
      }
    }
  }
  out->WriteU8(status);
  if (status == kItemReinforceOk) {
    out->WriteU64(item_uid);
    out->WriteU16(new_level);
    PushCurrency(session);
  }
  std::printf("[world] item reinforce role=%lld item=%u ger=%llu level=%u->%u "
              "cost=%u currency=%u gold=%lld badge=%llu status=%u\n",
              static_cast<long long>(role->id), item_id,
              static_cast<unsigned long long>(ger_uid), static_cast<unsigned>(old_level),
              static_cast<unsigned>(new_level), cost, static_cast<unsigned>(currency),
              static_cast<long long>(role->gold),
              static_cast<unsigned long long>(role->badge),
              static_cast<unsigned>(status));
}

namespace {

struct AutoMaxReinforceRun {
  uint8_t result = kItemReinforceFail;
  uint16_t old_level = 1;
  uint16_t new_level = 1;
  uint64_t cost = 0;
  uint8_t currency = kCurrencyGold;
  uint16_t increments = 0;
};

// One equipped item's leg of cs_item_auto_max_reinforce_for_ger (0x29AB).
// Walks the same per-level quotes as cs_item_max_reinforce, stopping at the
// first unaffordable or invalid level. The caller snapshots the wallet/levels
// and persists all rows with a single SaveRole.
AutoMaxReinforceRun ApplyAutoMaxReinforce(const Catalog& catalog, Role& role,
                                           uint32_t item_id,
                                           const ItemProto& proto,
                                           bool trainer) {
  AutoMaxReinforceRun run;
  run.old_level = role.ItemLevel(item_id);
  run.new_level = run.old_level;
  const uint16_t hard_cap = trainer ? 300 : kMaxItemReinforceLevel;
  const uint16_t cap = std::min<uint16_t>(hard_cap, role.level);
  if (run.old_level >= cap) {
    run.result = kItemReinforceLevelCap;
    return run;
  }
  uint64_t budget = 0;
  bool budget_known = false;
  bool quote_valid = false;
  uint16_t current = run.old_level;
  while (current < cap) {
    const Catalog::ItemEnhanceQuote quote = catalog.ItemEnhanceCost(
        item_id, proto.type, proto.star, current, trainer);
    if (quote.cost == 0 ||
        (quote.currency != kCurrencyGold &&
         quote.currency != kCurrencyBadge)) {
      break;
    }
    if (!budget_known) {
      run.currency = quote.currency;
      budget = run.currency == kCurrencyBadge
                   ? role.badge
                   : static_cast<uint64_t>(std::max<int64_t>(0, role.gold));
      budget_known = true;
    } else if (quote.currency != run.currency) {
      break;
    }
    quote_valid = true;
    if (run.cost + quote.cost > budget) break;
    run.cost += quote.cost;
    ++current;
  }
  if (current == run.old_level) {
    run.result = quote_valid ? kItemReinforceNoGold : kItemReinforceFail;
    return run;
  }
  if (run.currency == kCurrencyBadge) {
    role.badge -= run.cost;
  } else {
    role.gold -= static_cast<int64_t>(run.cost);
  }
  role.SetItemLevel(item_id, current);
  run.new_level = current;
  run.increments = static_cast<uint16_t>(current - run.old_level);
  run.result = kItemReinforceOk;
  return run;
}

}  // namespace

void World::OnItemMaxReinforce(SessionState* session, SerBuffer* in,
                               SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t item_uid = 0;
  uint64_t ger_uid = 0;
  if (role == nullptr || !in->ReadU64(&item_uid) || !in->ReadU64(&ger_uid)) {
    out->WriteU8(kItemReinforceNoItem);
    std::printf("[world] item max_reinforce role=%lld malformed\n",
                role == nullptr ? 0LL : static_cast<long long>(role->id));
    return;
  }
  uint8_t status = kItemReinforceOk;
  uint32_t item_id = 0;
  uint16_t old_level = 1;
  uint16_t final_level = 1;
  uint8_t currency = kCurrencyGold;
  uint64_t total_cost = 0;
  std::vector<uint16_t> levels;
  const bool trainer = ger_uid == kTrainerEquipGerId;
  if (item_uid == 0 || item_uid > UINT32_MAX) {
    status = kItemReinforceNoItem;
  } else {
    item_id = static_cast<uint32_t>(item_uid);
    const ItemStack* stack = role->FindItem(item_id);
    const ItemProto* proto = catalog_->FindItem(item_id);
    if (stack == nullptr || stack->count == 0 || proto == nullptr) {
      status = kItemReinforceNoItem;
    } else {
      old_level = role->ItemLevel(item_id);
      const uint16_t hard_cap = trainer ? 300 : kMaxItemReinforceLevel;
      const uint16_t cap = std::min<uint16_t>(hard_cap, role->level);
      if (old_level >= cap) {
        status = kItemReinforceLevelCap;
      } else {
        uint64_t budget = 0;
        bool budget_known = false;
        bool quote_valid = false;
        uint16_t current = old_level;
        while (current < cap) {
          const Catalog::ItemEnhanceQuote quote = catalog_->ItemEnhanceCost(
              item_id, proto->type, proto->star, current, trainer);
          if (quote.cost == 0 ||
              (quote.currency != kCurrencyGold &&
               quote.currency != kCurrencyBadge)) {
            break;
          }
          if (!budget_known) {
            currency = quote.currency;
            budget = currency == kCurrencyBadge
                         ? role->badge
                         : static_cast<uint64_t>(std::max<int64_t>(0, role->gold));
            budget_known = true;
          } else if (quote.currency != currency) {
            break;
          }
          quote_valid = true;
          if (total_cost + quote.cost > budget) break;
          total_cost += quote.cost;
          ++current;
          levels.push_back(current);
        }
        if (levels.empty()) {
          status = quote_valid ? kItemReinforceNoGold : kItemReinforceFail;
        } else {
          final_level = current;
          const int64_t old_gold = role->gold;
          const uint64_t old_badge = role->badge;
          const auto level_it = role->item_levels.find(item_id);
          const bool had_level = level_it != role->item_levels.end();
          const uint16_t previous = had_level ? level_it->second : 1;
          const bool old_dirty = role->item_levels_dirty;
          if (currency == kCurrencyBadge) {
            role->badge -= total_cost;
          } else {
            role->gold -= static_cast<int64_t>(total_cost);
          }
          role->SetItemLevel(item_id, final_level);
          if (!repository_->SaveRole(*role)) {
            role->gold = old_gold;
            role->badge = old_badge;
            if (had_level) {
              role->item_levels[item_id] = previous;
            } else {
              role->item_levels.erase(item_id);
            }
            role->item_levels_dirty = old_dirty;
            status = kItemReinforceFail;
            levels.clear();
          }
        }
      }
    }
  }
  out->WriteU8(status);
  if (status == kItemReinforceOk) {
    out->WriteU64(item_uid);
    out->WriteU16(static_cast<uint16_t>(levels.size()));
    for (const uint16_t level : levels) out->WriteU16(level);
    PushCurrency(session);
  }
  std::printf("[world] item max_reinforce role=%lld item=%u ger=%llu "
              "level=%u->%u steps=%zu cost=%llu currency=%u gold=%lld "
              "badge=%llu status=%u\n",
              static_cast<long long>(role->id), item_id,
              static_cast<unsigned long long>(ger_uid),
              static_cast<unsigned>(old_level),
              static_cast<unsigned>(final_level), levels.size(),
              static_cast<unsigned long long>(total_cost),
              static_cast<unsigned>(currency),
              static_cast<long long>(role->gold),
              static_cast<unsigned long long>(role->badge),
              static_cast<unsigned>(status));
}

void World::OnItemAutoMaxReinforceForGer(SessionState* session, SerBuffer* in,
                                         SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t ger_uid = 0;
  uint8_t mode = 0;
  if (role == nullptr || !in->ReadU64(&ger_uid) || !in->ReadU8(&mode)) {
    out->WriteU64(ger_uid);
    out->WriteU8(kItemReinforceFail);
    out->WriteU16(0);
    std::printf("[world] item auto_max_reinforce_for_ger role=%lld malformed\n",
                role == nullptr ? 0LL : static_cast<long long>(role->id));
    return;
  }
  const bool trainer = mode == 2 || ger_uid == kTrainerEquipGerId;
  const uint64_t target_ger = trainer ? kTrainerEquipGerId : ger_uid;
  bool target_valid = mode == 1 || mode == 2;
  if (target_valid && !trainer) {
    target_valid = ger_uid != 0 && ger_uid <= INT64_MAX &&
                   role->FindGer(static_cast<int64_t>(ger_uid)) != nullptr;
  }
  if (!target_valid) {
    out->WriteU64(ger_uid);
    out->WriteU8(kItemReinforceFail);
    out->WriteU16(0);
    std::printf("[world] item auto_max_reinforce_for_ger role=%lld ger=%llu "
                "mode=%u invalid\n",
                static_cast<long long>(role->id),
                static_cast<unsigned long long>(ger_uid),
                static_cast<unsigned>(mode));
    return;
  }
  std::vector<std::pair<uint8_t, uint32_t>> targets;
  for (const auto& [item_id, record] : role->equips) {
    if (record.ger_id != target_ger) continue;
    const ItemStack* stack = role->FindItem(item_id);
    if (stack == nullptr || stack->count == 0) continue;
    if (catalog_->FindItem(item_id) == nullptr) continue;
    targets.emplace_back(record.pos, item_id);
  }
  std::sort(targets.begin(), targets.end());
  struct PendingRow {
    uint32_t item_id = 0;
    uint16_t type_id = 0;
    AutoMaxReinforceRun run;
  };
  const int64_t old_gold = role->gold;
  const uint64_t old_badge = role->badge;
  const std::map<uint32_t, uint16_t> old_levels = role->item_levels;
  const bool old_dirty = role->item_levels_dirty;
  std::vector<PendingRow> rows;
  rows.reserve(targets.size());
  uint64_t total_cost = 0;
  bool wallet_changed = false;
  for (const auto& [pos, item_id] : targets) {
    (void)pos;
    const ItemProto* proto = catalog_->FindItem(item_id);
    AutoMaxReinforceRun run =
        ApplyAutoMaxReinforce(*catalog_, *role, item_id, *proto, trainer);
    if (run.result == kItemReinforceOk) {
      total_cost += run.cost;
      wallet_changed = true;
    }
    rows.push_back(PendingRow{item_id, static_cast<uint16_t>(proto->id), run});
  }
  uint8_t status = kItemReinforceOk;
  if (wallet_changed && !repository_->SaveRole(*role)) {
    role->gold = old_gold;
    role->badge = old_badge;
    role->item_levels = old_levels;
    role->item_levels_dirty = old_dirty;
    rows.clear();
    total_cost = 0;
    wallet_changed = false;
    status = kItemReinforceFail;
  }
  out->WriteU64(target_ger);
  out->WriteU8(status);
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const PendingRow& row : rows) {
    out->WriteU64(row.item_id);
    out->WriteU16(row.type_id);
    out->WriteU8(row.run.result);
    if (row.run.result == kItemReinforceOk) {
      out->WriteU16(row.run.increments);
      for (uint16_t i = 0; i < row.run.increments; ++i) out->WriteU16(1);
    } else {
      out->WriteU16(0);
    }
  }
  if (wallet_changed) PushCurrency(session);
  std::printf("[world] item auto_max_reinforce_for_ger role=%lld ger=%llu "
              "mode=%u rows=%zu cost=%llu gold=%lld badge=%llu status=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned long long>(target_ger),
              static_cast<unsigned>(mode), rows.size(),
              static_cast<unsigned long long>(total_cost),
              static_cast<long long>(role->gold),
              static_cast<unsigned long long>(role->badge),
              static_cast<unsigned>(status));
}


namespace {

// The six spirit-equipment item types PM_EnchantManage::
// getEnchantAddTypeByEquipType @0x0137f438 recognises (1, 2, 33, 34, 35, 36):
// 武器/头盔?/衣服/翅膀/神石/图腾. The client's 元素法阵 rule text
// (function_rule functionType 117) names exactly these six categories; every
// other item type is rejected with 60000062.
bool IsEnchantableItemType(uint16_t type) {
  return type == 1 || type == 2 || type == 33 || type == 34 || type == 35 ||
         type == 36;
}

// PM_EnchantManage::getEnchantStoneUidByEnchantType @0x0137f488:
//   1 水->7010, 2 炎->7030, 3 草->7020, 4 雷->7070,
//   5 飞行->7040, 6 格斗->7080, 7 超能->7060, 8 岩石->7050.
// These are the 键石 ids (Type 19, Star 5) in xml/item/item; 0 = invalid type.
uint32_t EnchantStoneItemId(uint8_t type) {
  switch (type) {
    case 1: return 7010;
    case 2: return 7030;
    case 3: return 7020;
    case 4: return 7070;
    case 5: return 7040;
    case 6: return 7080;
    case 7: return 7060;
    case 8: return 7050;
    default: return 0;
  }
}

// ItemData+0x64: the client starts exclusive Tier-2 (SubStar=2) items at 999
// so PM_DataHelper::isItemMaxUpStar sees a missing cost row, while every other
// pink item starts at 0. Anything stored in item_up_star overrides that.
uint16_t EffectiveItemUpStar(const Role& role, const ItemProto* proto,
                             uint32_t item_id) {
  const uint16_t stored = role.ItemUpStar(item_id);
  if (stored != 0) return stored;
  return proto != nullptr && proto->sub_star == 2 ? 999 : 0;
}

uint8_t EffectiveItemRank(const Role& role, const ItemProto* proto,
                          uint32_t item_id) {
  const uint8_t stored = role.ItemRank(item_id);
  if (stored != 0) return stored;
  return proto != nullptr && proto->sub_star == 2 ? 100 : 0;
}

bool IsTrainerEquipType(uint16_t type) {
  return (type >= 47 && type <= 55) || (type >= 112 && type <= 114);
}

bool IsAccelerateEquipType(uint16_t type) {
  return type == 61 || type == 62 || (type >= 108 && type <= 111);
}

bool IsUpRankEquipType(uint16_t type) {
  return type == 1 || type == 2 || (type >= 33 && type <= 36) ||
         (type >= 41 && type <= 44) || (type >= 47 && type <= 62) ||
         (type >= 73 && type <= 89) || (type >= 112 && type <= 118);
}

}  // namespace

void World::OnItemEnchant(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t enchant_type = 0;
  uint64_t ger_uid = 0;
  uint64_t item_uid = 0;
  uint8_t status = kItemEnchantNoItem;
  uint32_t item_id = 0;
  uint8_t old_level = 0;
  uint8_t new_level = 0;
  if (role == nullptr || !in->ReadU8(&enchant_type) || !in->ReadU64(&ger_uid) ||
      !in->ReadU64(&item_uid)) {
    out->WriteU8(status);
    return;
  }
  if (item_uid == 0 || item_uid > UINT32_MAX) {
    out->WriteU8(status);
    std::printf("[world] item enchant role=%lld item=%llu type=%u status=%u\n",
                static_cast<long long>(role->id),
                static_cast<unsigned long long>(item_uid),
                static_cast<unsigned>(enchant_type),
                static_cast<unsigned>(status));
    return;
  }
  item_id = static_cast<uint32_t>(item_uid);
  const ItemStack* stack = role->FindItem(item_id);
  const ItemProto* proto = catalog_ == nullptr ? nullptr : catalog_->FindItem(item_id);
  const uint32_t stone_item_id = EnchantStoneItemId(enchant_type);
  const ItemEnchantState old_enchant = role->ItemEnchant(item_id);
  old_level = old_enchant.level;

  if (stack == nullptr || stack->count == 0 || proto == nullptr) {
    status = kItemEnchantNoItem;
  } else if (stone_item_id == 0) {
    status = kItemEnchantBadType;
  } else if (!IsEnchantableItemType(proto->type)) {
    status = kItemEnchantUnsupported;
  } else if (role->level < kEnchantUnlockRoleLevel) {
    status = kItemEnchantLowLevel;
  } else if (old_enchant.type == enchant_type &&
             old_level >= kMaxItemEnchantLevel) {
    status = kItemEnchantMaxLevel;
  } else {
    // PM_EnchantMain::updateDescription shows the level-1 recipe and resets
    // the preview to level 1 whenever the selected type differs from the
    // item's current type (function_rule 117: 附魔其它属性会覆盖掉以前的附魔).
    const bool overwrite = old_enchant.type != 0 &&
                           old_enchant.type != enchant_type;
    new_level = overwrite ? 1 : static_cast<uint8_t>(old_level + 1);
    const EnchantConsumeProto* consume =
        catalog_->FindEnchantConsume(new_level);
    if (consume == nullptr) {
      status = kItemEnchantMaxLevel;
    } else {
      std::map<uint32_t, uint64_t> needs;
      for (const EnchantConsumeItemProto& row : consume->items) {
        if (row.item_id != 0 && row.count != 0) {
          needs[row.item_id] += row.count;
        }
      }
      if (consume->stone_count != 0) {
        needs[stone_item_id] += consume->stone_count;
      }
      bool affordable = !needs.empty();
      for (const auto& [need_id, need_count] : needs) {
        if (need_id == 20007) {
          if (need_count > static_cast<uint64_t>(INT64_MAX) ||
              role->gold < static_cast<int64_t>(need_count)) {
            affordable = false;
          }
        } else if (need_id == 20006) {
          if (role->badge < need_count) affordable = false;
        } else {
          const ItemStack* material = role->FindItem(need_id);
          if (material == nullptr ||
              static_cast<uint64_t>(material->count) < need_count) {
            affordable = false;
          }
        }
      }
      if (!affordable) {
        status = kItemEnchantNoConsume;
      } else {
        const int64_t old_gold = role->gold;
        const uint64_t old_badge = role->badge;
        const bool old_enchants_dirty = role->item_enchants_dirty;
        const bool had_enchant =
            role->item_enchants.find(item_id) != role->item_enchants.end();
        const ItemEnchantState old_enchant =
            had_enchant ? role->item_enchants[item_id] : ItemEnchantState{};
        struct MaterialSnapshot {
          uint32_t count = 0;
          bool had_enchant = false;
          ItemEnchantState enchant;
        };
        std::map<uint32_t, MaterialSnapshot> consumed;
        bool consumed_ok = true;
        for (const auto& [need_id, need_count] : needs) {
          if (need_id == 20007) {
            role->gold -= static_cast<int64_t>(need_count);
            continue;
          }
          if (need_id == 20006) {
            role->badge -= need_count;
            continue;
          }
          const ItemStack* material = role->FindItem(need_id);
          if (material == nullptr) {
            consumed_ok = false;
            break;
          }
          MaterialSnapshot snap;
          snap.count = material->count;
          const auto ench_it = role->item_enchants.find(need_id);
          snap.had_enchant = ench_it != role->item_enchants.end();
          snap.enchant =
              snap.had_enchant ? ench_it->second : ItemEnchantState{};
          consumed[need_id] = snap;
          if (need_count > UINT32_MAX ||
              !role->ConsumeItem(need_id, static_cast<uint32_t>(need_count))) {
            consumed_ok = false;
            break;
          }
        }
        auto restore_consumed = [&]() {
          role->gold = old_gold;
          role->badge = old_badge;
          for (const auto& [need_id, snap] : consumed) {
            ItemStack* material = role->FindItem(need_id);
            if (material == nullptr) {
              role->AddItem(need_id, snap.count);
            } else {
              material->count = snap.count;
            }
            if (snap.had_enchant) {
              role->item_enchants[need_id] = snap.enchant;
            } else {
              role->item_enchants.erase(need_id);
            }
          }
          role->item_enchants_dirty = old_enchants_dirty;
        };
        if (!consumed_ok) {
          restore_consumed();
          status = kItemEnchantNoConsume;
        } else {
          role->SetItemEnchant(item_id, enchant_type, new_level);
          if (!repository_->SaveRole(*role)) {
            restore_consumed();
            if (had_enchant) {
              role->item_enchants[item_id] = old_enchant;
            } else {
              role->item_enchants.erase(item_id);
            }
            role->item_enchants_dirty = old_enchants_dirty;
            status = kItemEnchantNoConsume;
          } else {
            status = kItemEnchantOk;
          }
        }
      }
    }
  }
  out->WriteU8(status);
  if (status == kItemEnchantOk) {
    const bool exclusive_tier2 =
        proto != nullptr && proto->sub_star == 2;
    uint64_t reply_ger = ger_uid;
    uint8_t reply_pos = 0;
    const auto equip_it = role->equips.find(item_id);
    if (equip_it != role->equips.end()) {
      reply_ger = equip_it->second.ger_id;
      reply_pos = equip_it->second.pos;
    }
    out->WriteU64(item_uid);
    out->WriteU16(static_cast<uint16_t>(item_id));
    out->WriteU16(role->ItemLevel(item_id));
    out->WriteU8(exclusive_tier2 ? 100 : 0);
    out->WriteU64(reply_ger);
    out->WriteU8(reply_pos);
    out->WriteU32(0);
    out->WriteU32(0);
    out->WriteU8(enchant_type);
    out->WriteU8(new_level);
    PushCurrency(session);
    PushEquips(session, /*pre_push=*/false);
  }
  std::printf("[world] item enchant role=%lld item=%u ger=%llu type=%u "
              "level=%u->%u gold=%lld badge=%llu status=%u\n",
              static_cast<long long>(role->id), item_id,
              static_cast<unsigned long long>(ger_uid),
              static_cast<unsigned>(enchant_type),
              static_cast<unsigned>(old_level),
              static_cast<unsigned>(new_level),
              static_cast<long long>(role->gold),
              static_cast<unsigned long long>(role->badge),
              static_cast<unsigned>(status));
}

void World::OnItemUpRank(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t item_uid = 0;
  uint64_t cost_uid = 0;
  uint64_t item_ger_uid = 0;
  uint64_t cost_ger_uid = 0;
  (void)item_ger_uid;
  (void)cost_ger_uid;
  uint8_t status = kItemUpRankUnknownError;
  uint32_t item_id = 0;
  uint32_t cost_id = 0;
  uint8_t new_rank = 0;
  uint32_t cost_amount = 0;
  uint64_t cost_uid_out = 0;
  bool consumed_same_id = false;
  bool badge_currency = false;
  uint32_t target_level = 1;
  if (role != nullptr && in->ReadU64(&item_uid) && in->ReadU64(&cost_uid) &&
      in->ReadU64(&item_ger_uid) && in->ReadU64(&cost_ger_uid)) {
    status = kItemUpRankNoItem;
    if (item_uid != 0 && item_uid <= UINT32_MAX) {
      item_id = static_cast<uint32_t>(item_uid);
      ItemStack* target = role->FindItem(item_id);
      const ItemProto* target_proto =
          catalog_ == nullptr ? nullptr : catalog_->FindItem(item_id);
      if (target != nullptr && target->count != 0 && target_proto != nullptr) {
        status = kItemUpRankNotEquip;
        if (IsUpRankEquipType(target_proto->type)) {
          const uint8_t current_stored = role->ItemRank(item_id);
          const uint8_t current_rank =
              EffectiveItemRank(*role, target_proto, item_id);
          status = kItemUpRankMaxRank;
          if (current_rank < kMaxItemUpRankLevel) {
            status = kItemUpRankNoMaterial;
            bool have_material = false;
            uint32_t material_count = 0;
            if (cost_uid != 0 && cost_uid <= UINT32_MAX) {
              cost_id = static_cast<uint32_t>(cost_uid);
              if (cost_id == item_id) {
                have_material = target->count >= 2;
                material_count = target->count;
              } else {
                ItemStack* material = role->FindItem(cost_id);
                have_material = material != nullptr && material->count != 0;
                material_count = have_material ? material->count : 0;
              }
            }
            const ItemProto* material_proto =
                have_material && catalog_ != nullptr
                    ? catalog_->FindItem(cost_id)
                    : nullptr;
            if (have_material && material_proto != nullptr) {
              status = kItemUpRankBadMaterial;
              const bool trainer = IsTrainerEquipType(target_proto->type);
              const bool same_kind =
                  material_proto->type == target_proto->type &&
                  material_proto->star == target_proto->star &&
                  (!trainer || material_proto->name == target_proto->name);
              if (same_kind && !catalog_->IsPinkEquip(cost_id)) {
                const uint8_t material_rank =
                    EffectiveItemRank(*role, material_proto, cost_id);
                status = kItemUpRankPerfectMaterial;
                if (material_rank <= kMaxItemUpRankLevel) {
                  const bool special =
                      IsAccelerateEquipType(target_proto->type);
                  badge_currency = trainer || special;
                  const uint8_t combined = static_cast<uint8_t>(
                      static_cast<uint8_t>(current_rank + material_rank) + 1);
                  new_rank = combined < kMaxItemUpRankLevel
                                 ? combined
                                 : kMaxItemUpRankLevel;
                  const uint32_t to_cost = catalog_->ItemUpRankCost(
                      trainer, special, target_proto->star, new_rank);
                  const uint32_t from_target = catalog_->ItemUpRankCost(
                      trainer, special, target_proto->star, current_rank);
                  const uint32_t from_material = catalog_->ItemUpRankCost(
                      trainer, special, target_proto->star, material_rank);
                  cost_amount = to_cost > from_target + from_material
                                    ? to_cost - from_target - from_material
                                    : 0;
                  status = badge_currency ? kItemUpRankNoBadge
                                          : kItemUpRankNoGold;
                  const bool affordable =
                      badge_currency
                          ? role->badge >= cost_amount
                          : role->gold >= static_cast<int64_t>(cost_amount);
                  if (affordable) {
                    const bool old_target_dirty = role->item_ranks_dirty;
                    const uint8_t old_material_stored =
                        cost_id == item_id ? 0 : role->ItemRank(cost_id);
                    const int64_t old_gold = role->gold;
                    const uint64_t old_badge = role->badge;
                    consumed_same_id = cost_id == item_id;
                    if (badge_currency) {
                      role->badge -= cost_amount;
                    } else {
                      role->gold -= static_cast<int64_t>(cost_amount);
                    }
                    bool consumed = false;
                    if (consumed_same_id) {
                      if (ItemStack* stack = role->FindItem(item_id)) {
                        stack->count -= 1;
                        consumed = true;
                      }
                    } else {
                      consumed = role->ConsumeItem(cost_id, 1);
                    }
                    if (consumed) {
                      role->SetItemRank(item_id, new_rank);
                      if (repository_->SaveRole(*role)) {
                        status = kItemUpRankOk;
                        cost_uid_out = consumed_same_id ? 0 : cost_id;
                        target_level = role->ItemLevel(item_id);
                      } else {
                        if (consumed_same_id) {
                          if (ItemStack* stack = role->FindItem(item_id)) {
                            stack->count = material_count;
                          }
                        } else {
                          if (ItemStack* stack = role->FindItem(cost_id)) {
                            stack->count = material_count;
                          } else {
                            role->AddItem(cost_id, material_count);
                          }
                          if (old_material_stored == 0) {
                            role->item_ranks.erase(cost_id);
                          } else {
                            role->item_ranks[cost_id] = old_material_stored;
                          }
                        }
                        if (current_stored == 0) {
                          role->item_ranks.erase(item_id);
                        } else {
                          role->item_ranks[item_id] = current_stored;
                        }
                        role->item_ranks_dirty = old_target_dirty;
                        role->gold = old_gold;
                        role->badge = old_badge;
                      }
                    }
                  }
                }
              }
            }
          }
        }
      }
    }
  }
  out->WriteU8(status);
  if (status == kItemUpRankOk) {
    out->WriteU64(item_id);
    out->WriteU64(cost_uid_out);
    out->WriteU16(static_cast<uint16_t>(target_level == 0 ? 1 : target_level));
    out->WriteU8(new_rank);
    PushCurrency(session);
    if (consumed_same_id) PushItemCounts(session, {item_id}, /*pre_push=*/false);
    PushEquips(session, /*pre_push=*/false);
  }
  std::printf("[world] item up_rank role=%lld item=%u cost=%u rank=%u "
              "cost_amount=%u badge=%d status=%u\n",
              role == nullptr ? -1LL : static_cast<long long>(role->id),
              item_id, cost_id, static_cast<unsigned>(new_rank), cost_amount,
              badge_currency ? 1 : 0, static_cast<unsigned>(status));
}

void World::OnItemPftUpRank(SessionState* session, SerBuffer* in,
                            SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t item_uid = 0;
  uint64_t item_ger_uid = 0;
  uint16_t material_count = 0;
  (void)item_ger_uid;
  std::vector<uint64_t> material_uids;
  uint8_t status = kItemPftUpRankNoItem;
  uint32_t item_id = 0;
  uint8_t new_rank = 0;
  const PerfectEnhanceStepProto* step = nullptr;
  uint32_t material_id = 0;
  uint32_t cost_coin = 0;
  uint32_t cost_rankstone = 0;
  if (role != nullptr && in->ReadU64(&item_uid) && in->ReadU64(&item_ger_uid) &&
      in->ReadU16(&material_count)) {
    status = kItemPftUpRankNotReady;
    if (material_count <= 64) {
      bool parsed = true;
      material_uids.reserve(material_count);
      for (uint16_t i = 0; i < material_count; ++i) {
        uint64_t uid = 0;
        if (!in->ReadU64(&uid)) {
          parsed = false;
          break;
        }
        material_uids.push_back(uid);
      }
      if (!parsed) {
        status = kItemPftUpRankNoMaterial;
      } else if (item_uid != 0 && item_uid <= UINT32_MAX) {
        item_id = static_cast<uint32_t>(item_uid);
        ItemStack* target = role->FindItem(item_id);
        const ItemProto* proto =
            catalog_ == nullptr ? nullptr : catalog_->FindItem(item_id);
        if (target == nullptr || target->count == 0 || proto == nullptr) {
          status = kItemPftUpRankNoItem;
        } else {
          const size_t stage_count =
              catalog_ == nullptr ? 0 : catalog_->PerfectEnhanceStepCount(item_id);
          if (stage_count == 0) {
            status = kItemPftUpRankCannot;
          } else {
            const uint8_t current_rank =
                EffectiveItemRank(*role, proto, item_id);
            if (current_rank < kPerfectEnhanceStartRank) {
              status = kItemPftUpRankNotReady;
            } else if (current_rank >= kMaxPerfectEnhanceRank) {
              status = kItemPftUpRankMaxLevel;
            } else {
              const uint32_t stage_rank =
                  static_cast<uint32_t>(current_rank) -
                  (kPerfectEnhanceStartRank - 1);
              step = catalog_->FindPerfectEnhanceStep(item_id, stage_rank);
              if (step == nullptr) {
                status = stage_rank > stage_count ? kItemPftUpRankMaxLevel
                                                  : kItemPftUpRankCannot;
              } else {
                material_id = item_id;
                const LegendaryTransformProto* transform =
                    catalog_->FindLegendaryTransform(item_id);
                if (transform != nullptr && transform->cost_type < 0) {
                  material_id = transform->leg_item_id;
                }
                cost_coin = step->coin;
                cost_rankstone = step->rankstone;
                status = kItemPftUpRankNotReady;
                bool materials_ok = true;
                for (uint64_t uid : material_uids) {
                  if (uid == 0 || uid > UINT32_MAX) {
                    status = kItemPftUpRankNoMaterial;
                    materials_ok = false;
                    break;
                  }
                  const uint32_t mid = static_cast<uint32_t>(uid);
                  ItemStack* stack = role->FindItem(mid);
                  const ItemProto* mproto = catalog_->FindItem(mid);
                  if (stack == nullptr || stack->count == 0 ||
                      mproto == nullptr) {
                    status = kItemPftUpRankNoMaterial;
                    materials_ok = false;
                    break;
                  }
                  if (mid != material_id ||
                      (material_id != item_id && mid == item_id)) {
                    status = kItemPftUpRankNotReady;
                    materials_ok = false;
                    break;
                  }
                  if (material_id != item_id) {
                    // Legendary form consumes precursor copies; a ranked or
                    // equipped precursor is not a valid perfect material
                    // (ItemData::getItemRank()==0 && getUsed()==false).
                    if (role->ItemRank(mid) != 0) {
                      status = kItemPftUpRankMaterialRanked;
                      materials_ok = false;
                      break;
                    }
                    if (role->equips.find(mid) != role->equips.end()) {
                      status = kItemPftUpRankNotReady;
                      materials_ok = false;
                      break;
                    }
                  }
                }
                if (materials_ok) {
                  if (material_count < step->material_count) {
                    status = kItemPftUpRankNoConsume;
                  } else if (material_count > step->material_count) {
                    status = kItemPftUpRankNotReady;
                  } else {
                    status = kItemPftUpRankNoConsume;
                    const uint32_t need_material = step->material_count;
                    ItemStack* material_stack = role->FindItem(material_id);
                    const uint32_t available =
                        material_stack == nullptr ? 0 : material_stack->count;
                    const uint32_t reserved = material_id == item_id ? 1 : 0;
                    const bool have_material =
                        material_stack != nullptr &&
                        available >= need_material + reserved;
                    ItemStack* stone =
                        role->FindItem(kPerfectEnhanceRankStoneItemId);
                    const bool have_stone =
                        cost_rankstone == 0 ||
                        (stone != nullptr && stone->count >= cost_rankstone);
                    const bool have_coin =
                        role->gold >= 0 &&
                        static_cast<uint64_t>(role->gold) >= cost_coin;
                    if (have_material && have_stone && have_coin) {
                      const std::vector<ItemStack> old_items = role->items;
                      const std::map<uint32_t, EquipRecord> old_equips =
                          role->equips;
                      const std::map<uint32_t, uint16_t> old_levels =
                          role->item_levels;
                      const std::map<uint32_t, ItemEnchantState> old_enchants =
                          role->item_enchants;
                      const std::map<uint32_t, uint16_t> old_up_stars =
                          role->item_up_stars;
                      const std::map<uint32_t, uint8_t> old_ranks =
                          role->item_ranks;
                      const bool old_equips_dirty = role->equips_dirty;
                      const bool old_levels_dirty = role->item_levels_dirty;
                      const bool old_enchants_dirty =
                          role->item_enchants_dirty;
                      const bool old_up_stars_dirty =
                          role->item_up_stars_dirty;
                      const bool old_ranks_dirty = role->item_ranks_dirty;
                      const int64_t old_gold = role->gold;
                      auto restore = [&]() {
                        role->items = old_items;
                        role->equips = old_equips;
                        role->item_levels = old_levels;
                        role->item_enchants = old_enchants;
                        role->item_up_stars = old_up_stars;
                        role->item_ranks = old_ranks;
                        role->equips_dirty = old_equips_dirty;
                        role->item_levels_dirty = old_levels_dirty;
                        role->item_enchants_dirty = old_enchants_dirty;
                        role->item_up_stars_dirty = old_up_stars_dirty;
                        role->item_ranks_dirty = old_ranks_dirty;
                        role->gold = old_gold;
                      };
                      bool consumed = true;
                      role->gold -= static_cast<int64_t>(cost_coin);
                      if (cost_rankstone != 0 &&
                          !role->ConsumeItem(kPerfectEnhanceRankStoneItemId,
                                             cost_rankstone)) {
                        consumed = false;
                      }
                      if (consumed) {
                        if (material_id == item_id) {
                          ItemStack* main_stack = role->FindItem(item_id);
                          if (main_stack != nullptr &&
                              main_stack->count > need_material) {
                            main_stack->count -= need_material;
                          } else {
                            consumed = false;
                          }
                        } else if (!role->ConsumeItem(material_id,
                                                      need_material)) {
                          consumed = false;
                        }
                      }
                      new_rank = static_cast<uint8_t>(current_rank + 1);
                      if (consumed) {
                        role->SetItemRank(item_id, new_rank);
                        if (repository_->SaveRole(*role)) {
                          status = kItemPftUpRankOk;
                        } else {
                          restore();
                          status = kItemPftUpRankCannot;
                        }
                      } else {
                        restore();
                        status = kItemPftUpRankNoConsume;
                      }
                    }
                  }
                }
              }
            }
          }
        }
      }
    } else {
      status = kItemPftUpRankNotReady;
    }
  }
  std::vector<uint16_t> reply_materials;
  if (status == kItemPftUpRankOk) {
    for (uint64_t uid : material_uids) {
      if (uid == item_uid) continue;
      reply_materials.push_back(static_cast<uint16_t>(uid));
    }
  }
  out->WriteU8(status);
  if (status == kItemPftUpRankOk) {
    out->WriteU8(new_rank);
    out->WriteU64(item_uid);
    out->WriteU16(static_cast<uint16_t>(reply_materials.size()));
    for (uint16_t uid : reply_materials) out->WriteU16(uid);
    PushCurrency(session);
    PushBagRefresh(session, /*pre_push=*/false);
  }
  std::printf("[world] item pft_uprank role=%lld item=%u material=%u "
              "rank=%u coin=%u stone=%u status=%u\n",
              role == nullptr ? -1LL : static_cast<long long>(role->id),
              item_id, material_id, static_cast<unsigned>(new_rank), cost_coin,
              cost_rankstone, static_cast<unsigned>(status));
}


void World::OnItemStoneUpRank(SessionState* session, SerBuffer* in,
                             SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t item_uid = 0;
  uint64_t item_ger_uid = 0;
  uint64_t cost_uid = 0;
  (void)item_ger_uid;
  uint8_t status = kItemStoneUpRankNoMain;
  uint32_t target_id = 0;
  uint32_t cost_id = 0;
  uint8_t new_rank = 0;
  uint16_t new_level = 1;
  uint32_t new_exp = 0;
  uint64_t cost_coin = 0;
  if (role != nullptr && in->ReadU64(&item_uid) && in->ReadU64(&item_ger_uid) &&
      in->ReadU64(&cost_uid)) {
    if (item_uid != 0 && item_uid <= UINT32_MAX) {
      target_id = static_cast<uint32_t>(item_uid);
    }
    if (cost_uid != 0 && cost_uid <= UINT32_MAX) {
      cost_id = static_cast<uint32_t>(cost_uid);
    }
    ItemStack* target = target_id == 0 ? nullptr : role->FindItem(target_id);
    const ItemProto* target_proto =
        catalog_ == nullptr || target_id == 0 ? nullptr
                                              : catalog_->FindItem(target_id);
    if (target != nullptr && target->count != 0 && target_proto != nullptr) {
      if (!Catalog::IsRuneItemType(target_proto->type)) {
        status = kItemStoneUpRankNotRune;
      } else {
        const uint8_t max_rank =
            target_proto->rank_max != 0 ? target_proto->rank_max : 10;
        const uint8_t current_rank =
            EffectiveItemRank(*role, target_proto, target_id);
        if (current_rank >= max_rank) {
          status = kItemStoneUpRankMaxRank;
        } else {
          const ItemStack* cost_stack =
              cost_id == 0 ? nullptr : role->FindItem(cost_id);
          const ItemProto* cost_proto =
              catalog_ == nullptr || cost_id == 0
                  ? nullptr
                  : catalog_->FindItem(cost_id);
          if (cost_stack == nullptr || cost_stack->count == 0 ||
              cost_proto == nullptr) {
            status = kItemStoneUpRankNoCost;
          } else if (cost_id == target_id ||
                     cost_proto->type != target_proto->type ||
                     cost_proto->star != target_proto->star) {
            status = kItemStoneUpRankCostKind;
          } else {
            const uint8_t cost_rank =
                EffectiveItemRank(*role, cost_proto, cost_id);
            uint32_t combined =
                static_cast<uint32_t>(current_rank) + cost_rank + 1;
            if (combined > max_rank) combined = max_rank;
            new_rank = static_cast<uint8_t>(combined);
            const bool essence =
                Catalog::IsEssenceStoneType(target_proto->type);
            const StoneEnhanceCostProto* next_cost =
                catalog_->FindStoneEnhanceCost(target_proto->star, new_rank,
                                               essence);
            if (next_cost == nullptr) {
              status = kItemStoneUpRankNoConfig;
            } else {
              cost_coin = next_cost->coin;
              if (const StoneEnhanceCostProto* current_cost =
                      catalog_->FindStoneEnhanceCost(target_proto->star,
                                                     current_rank, essence)) {
                cost_coin -= current_cost->coin;
              }
              if (const StoneEnhanceCostProto* material_cost =
                      catalog_->FindStoneEnhanceCost(target_proto->star,
                                                     cost_rank, essence)) {
                cost_coin -= material_cost->coin;
              }
              if (role->gold < 0 ||
                  static_cast<uint64_t>(role->gold) < cost_coin) {
                status = kItemStoneUpRankNoGold;
              } else {
                const uint64_t exp_sum =
                    static_cast<uint64_t>(role->ItemExp(target_id)) +
                    role->ItemExp(cost_id);
                new_exp = static_cast<uint32_t>(
                    std::min<uint64_t>(exp_sum, UINT32_MAX));
                const uint8_t computed_level = catalog_->StoneLevelForExp(
                    target_id, target_proto->type, target_proto->star,
                    new_exp);
                new_level = computed_level != 0
                                ? static_cast<uint16_t>(computed_level)
                                : role->ItemLevel(target_id);

                const std::vector<ItemStack> old_items = role->items;
                const std::map<uint32_t, EquipRecord> old_equips =
                    role->equips;
                const std::map<uint32_t, uint16_t> old_levels =
                    role->item_levels;
                const std::map<uint32_t, ItemEnchantState> old_enchants =
                    role->item_enchants;
                const std::map<uint32_t, uint16_t> old_up_stars =
                    role->item_up_stars;
                const std::map<uint32_t, uint8_t> old_ranks =
                    role->item_ranks;
                const std::map<uint32_t, uint8_t> old_legends =
                    role->item_legends;
                const std::map<uint32_t, uint32_t> old_exps =
                    role->item_exps;
                const bool old_equips_dirty = role->equips_dirty;
                const bool old_levels_dirty = role->item_levels_dirty;
                const bool old_enchants_dirty = role->item_enchants_dirty;
                const bool old_up_stars_dirty = role->item_up_stars_dirty;
                const bool old_ranks_dirty = role->item_ranks_dirty;
                const bool old_legends_dirty = role->item_legends_dirty;
                const bool old_exps_dirty = role->item_exps_dirty;
                auto restore = [&]() {
                  role->items = old_items;
                  role->equips = old_equips;
                  role->item_levels = old_levels;
                  role->item_enchants = old_enchants;
                  role->item_up_stars = old_up_stars;
                  role->item_ranks = old_ranks;
                  role->item_legends = old_legends;
                  role->item_exps = old_exps;
                  role->equips_dirty = old_equips_dirty;
                  role->item_levels_dirty = old_levels_dirty;
                  role->item_enchants_dirty = old_enchants_dirty;
                  role->item_up_stars_dirty = old_up_stars_dirty;
                  role->item_ranks_dirty = old_ranks_dirty;
                  role->item_legends_dirty = old_legends_dirty;
                  role->item_exps_dirty = old_exps_dirty;
                };
                role->gold -= static_cast<int64_t>(cost_coin);
                const bool consumed = role->ConsumeItem(cost_id, 1);
                if (consumed) {
                  role->SetItemLevel(target_id, new_level);
                  role->SetItemRank(target_id, new_rank);
                  role->SetItemExp(target_id, new_exp);
                }
                if (consumed && repository_ != nullptr &&
                    repository_->SaveRole(*role)) {
                  status = kItemStoneUpRankOk;
                } else {
                  restore();
                  status = kItemStoneUpRankNoMain;
                }
              }
            }
          }
        }
      }
    }
  }
  out->WriteU8(status);
  if (status == kItemStoneUpRankOk && role != nullptr) {
    const ItemStack* target = role->FindItem(target_id);
    const ItemProto* proto =
        catalog_ == nullptr ? nullptr : catalog_->FindItem(target_id);
    if (target != nullptr) {
      const ItemEnchantState enchant = role->ItemEnchant(target_id);
      const uint16_t up_star =
          role->ItemUpStar(target_id) != 0
              ? role->ItemUpStar(target_id)
              : (proto != nullptr && proto->sub_star == 2 ? 999 : 0);
      WriteItemRecord(static_cast<uint64_t>(target_id), *target,
                      role->ItemLevel(target_id),
                      EffectiveItemRank(*role, proto, target_id), enchant.type,
                      enchant.level, up_star,
                      role->ItemLegendLevel(target_id),
                      role->ItemExp(target_id), out);
      out->WriteU64(static_cast<uint64_t>(target_id));
      out->WriteU64(static_cast<uint64_t>(cost_id));
      PushCurrency(session);
      PushBagRefresh(session, /*pre_push=*/false);
    }
  }
  std::printf("[world] item stone_uprank role=%lld item=%u cost=%u "
              "rank=%u level=%u exp=%u coin=%llu status=%u\n",
              role == nullptr ? -1LL : static_cast<long long>(role->id),
              target_id, cost_id, static_cast<unsigned>(new_rank),
              static_cast<unsigned>(new_level), new_exp,
              static_cast<unsigned long long>(cost_coin),
              static_cast<unsigned>(status));
}

void World::OnItemGodForge(SessionState* session, SerBuffer* in,
                           SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t item_uid = 0;
  uint64_t item_ger_uid = 0;
  (void)item_ger_uid;
  uint8_t status = kItemGodForgeNotGod;
  uint32_t old_item_id = 0;
  uint16_t new_item_id = 0;
  uint32_t material_id = 0;
  uint32_t material_count = 0;
  uint8_t recipe_kind = 0;
  if (role != nullptr && in->ReadU64(&item_uid) && in->ReadU64(&item_ger_uid)) {
    if (item_uid != 0 && item_uid <= UINT32_MAX) {
      old_item_id = static_cast<uint32_t>(item_uid);
      ItemStack* target = role->FindItem(old_item_id);
      const ItemProto* proto =
          catalog_ == nullptr ? nullptr : catalog_->FindItem(old_item_id);
      const ForgeRecipeProto* recipe =
          catalog_ == nullptr ? nullptr : catalog_->FindForgeRecipe(old_item_id);
      if (target != nullptr && target->count != 0 && proto != nullptr &&
          recipe != nullptr &&
          catalog_->FindItem(recipe->new_item_id) != nullptr &&
          recipe->material_id != 0 && recipe->material_count != 0) {
        recipe_kind = recipe->kind;
        new_item_id = static_cast<uint16_t>(recipe->new_item_id);
        material_id = recipe->material_id;
        material_count = recipe->material_count;
        uint8_t need_rank = proto->rank_max;
        if (recipe->kind == 2) {
          need_rank = kForgeUniqueRank;
        } else if (recipe->kind == 3) {
          need_rank = kForgeTrainerRank;
        }
        const uint8_t current_rank =
            EffectiveItemRank(*role, proto, old_item_id);
        const LegendaryTransformProto* transform =
            catalog_->FindLegendaryTransform(old_item_id);
        const bool need_legend =
            recipe->kind == 1 && transform != nullptr &&
            transform->cost_type < 0;
        if (need_rank == 0 || current_rank < need_rank) {
          status = kItemGodForgeLowRefine;
        } else if (need_legend &&
                   role->ItemLegendLevel(old_item_id) <
                       kForgeMaxLegendLevel) {
          status = kItemGodForgeLowLegend;
        } else {
          const ItemStack* material = role->FindItem(material_id);
          if (material == nullptr ||
              static_cast<uint64_t>(material->count) < material_count) {
            status = kItemGodForgeNoMaterial;
          } else {
            const std::vector<ItemStack> old_items = role->items;
            const std::map<uint32_t, EquipRecord> old_equips = role->equips;
            const std::map<uint32_t, uint16_t> old_levels =
                role->item_levels;
            const std::map<uint32_t, ItemEnchantState> old_enchants =
                role->item_enchants;
            const std::map<uint32_t, uint16_t> old_up_stars =
                role->item_up_stars;
            const std::map<uint32_t, uint8_t> old_ranks = role->item_ranks;
            const std::map<uint32_t, uint8_t> old_legends =
                role->item_legends;
            const std::map<uint32_t, uint32_t> old_exps = role->item_exps;
            const bool old_equips_dirty = role->equips_dirty;
            const bool old_levels_dirty = role->item_levels_dirty;
            const bool old_enchants_dirty = role->item_enchants_dirty;
            const bool old_up_stars_dirty = role->item_up_stars_dirty;
            const bool old_ranks_dirty = role->item_ranks_dirty;
            const bool old_legends_dirty = role->item_legends_dirty;
            const bool old_exps_dirty = role->item_exps_dirty;
            auto restore = [&]() {
              role->items = old_items;
              role->equips = old_equips;
              role->item_levels = old_levels;
              role->item_enchants = old_enchants;
              role->item_up_stars = old_up_stars;
              role->item_ranks = old_ranks;
              role->item_legends = old_legends;
              role->item_exps = old_exps;
              role->equips_dirty = old_equips_dirty;
              role->item_levels_dirty = old_levels_dirty;
              role->item_enchants_dirty = old_enchants_dirty;
              role->item_up_stars_dirty = old_up_stars_dirty;
              role->item_ranks_dirty = old_ranks_dirty;
              role->item_legends_dirty = old_legends_dirty;
              role->item_exps_dirty = old_exps_dirty;
            };
            bool consumed = role->ConsumeItem(material_id, material_count);
            bool transformed = consumed;
            if (transformed) {
              ItemStack* old_stack = role->FindItem(old_item_id);
              if (old_stack == nullptr) {
                transformed = false;
              } else if (role->FindItem(new_item_id) != nullptr) {
                const uint32_t old_count = old_stack->count;
                const auto equip_it = role->equips.find(old_item_id);
                if (equip_it != role->equips.end()) {
                  EquipRecord rec = equip_it->second;
                  role->equips.erase(equip_it);
                  if (role->equips.find(new_item_id) == role->equips.end()) {
                    rec.item_id = new_item_id;
                    role->equips[new_item_id] = rec;
                  }
                  role->equips_dirty = true;
                }
                role->items.erase(
                    std::remove_if(role->items.begin(), role->items.end(),
                                   [old_item_id](const ItemStack& stack) {
                                     return stack.item_id == old_item_id;
                                   }),
                    role->items.end());
                if (ItemStack* merged = role->FindItem(new_item_id)) {
                  merged->count += old_count;
                }
                if (role->item_levels.erase(old_item_id) != 0) {
                  role->item_levels_dirty = true;
                }
                if (role->item_enchants.erase(old_item_id) != 0) {
                  role->item_enchants_dirty = true;
                }
                if (role->item_up_stars.erase(old_item_id) != 0) {
                  role->item_up_stars_dirty = true;
                }
                if (role->item_ranks.erase(old_item_id) != 0) {
                  role->item_ranks_dirty = true;
                }
                if (role->item_legends.erase(old_item_id) != 0) {
                  role->item_legends_dirty = true;
                }
                if (role->item_exps.erase(old_item_id) != 0) {
                  role->item_exps_dirty = true;
                }
              } else {
                old_stack->item_id = new_item_id;
                const auto equip_it = role->equips.find(old_item_id);
                if (equip_it != role->equips.end()) {
                  EquipRecord rec = equip_it->second;
                  rec.item_id = new_item_id;
                  role->equips.erase(equip_it);
                  role->equips[new_item_id] = rec;
                  role->equips_dirty = true;
                }
                auto rekey = [&](auto& rows, bool& dirty) {
                  const auto it = rows.find(old_item_id);
                  if (it == rows.end()) return;
                  const auto value = it->second;
                  rows.erase(it);
                  rows[new_item_id] = value;
                  dirty = true;
                };
                rekey(role->item_levels, role->item_levels_dirty);
                rekey(role->item_enchants, role->item_enchants_dirty);
                rekey(role->item_up_stars, role->item_up_stars_dirty);
                rekey(role->item_ranks, role->item_ranks_dirty);
                rekey(role->item_legends, role->item_legends_dirty);
                rekey(role->item_exps, role->item_exps_dirty);
              }
            }
            if (transformed && repository_->SaveRole(*role)) {
              status = kItemGodForgeOk;
            } else {
              restore();
              status = consumed ? kItemGodForgeNotGod
                                : kItemGodForgeNoMaterial;
            }
          }
        }
      }
    }
  }
  out->WriteU8(status);
  if (status == kItemGodForgeOk) {
    out->WriteU64(static_cast<uint64_t>(old_item_id));
    out->WriteU16(new_item_id);
    PushBagRefresh(session, /*pre_push=*/false);
  }
  std::printf("[world] item god_forge role=%lld item=%u material=%u "
              "new=%u kind=%u status=%u\n",
              role == nullptr ? -1LL : static_cast<long long>(role->id),
              old_item_id, material_id, static_cast<unsigned>(new_item_id),
              static_cast<unsigned>(recipe_kind),
              static_cast<unsigned>(status));
}

void World::OnItemLegendUpRank(SessionState* session, SerBuffer* in,
                               SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t item_uid = 0;
  uint64_t item_ger_uid = 0;
  uint8_t status = kLegendUpRankCannot;
  uint32_t item_id = 0;
  uint8_t new_level = 0;
  const PerfectLegendStepProto* step = nullptr;
  std::array<uint32_t, 5> material_ids{};
  std::array<uint32_t, 5> material_counts{};
  int16_t cost_type = 0;
  if (role != nullptr && in->ReadU64(&item_uid) && in->ReadU64(&item_ger_uid)) {
    status = kLegendUpRankNoItem;
    if (item_uid != 0 && item_uid <= UINT32_MAX) {
      item_id = static_cast<uint32_t>(item_uid);
      ItemStack* target = role->FindItem(item_id);
      const ItemProto* proto =
          catalog_ == nullptr ? nullptr : catalog_->FindItem(item_id);
      if (target == nullptr || target->count == 0 || proto == nullptr) {
        status = kLegendUpRankNoItem;
      } else if (catalog_ == nullptr ||
                 catalog_->PerfectLegendStepCount(item_id) == 0) {
        status = kLegendUpRankCannot;
      } else {
        const uint8_t current_level = role->ItemLegendLevel(item_id);
        if (current_level >= kMaxItemLegendLevel) {
          status = kLegendUpRankMaxLevel;
        } else {
          const uint32_t legendary_rank =
              101u + static_cast<uint32_t>(current_level);
          step = catalog_->FindPerfectLegendStep(item_id, legendary_rank);
          if (step == nullptr) {
            status = kLegendUpRankMaxLevel;
          } else {
            const uint8_t current_rank =
                EffectiveItemRank(*role, proto, item_id);
            const LegendaryTransformProto* transform =
                catalog_->FindLegendaryTransform(item_id);
            if (transform == nullptr) {
              status = kLegendUpRankCannot;
            } else if (transform->cost_type >= 0) {
              cost_type = transform->cost_type;
            } else {
              const LegendaryTransformProto* precursor =
                  catalog_->FindLegendaryTransform(transform->leg_item_id);
              cost_type = precursor == nullptr ? -1 : precursor->cost_type;
            }
            if (status != kLegendUpRankCannot) {
              if (current_rank < step->need_rank) {
                status = kLegendUpRankNeedPerfect;
              } else if (cost_type == 1) {
                material_ids = {32027, 32028, 32029, 32030, 32035};
                material_counts = step->phy;
              } else if (cost_type == 2) {
                material_ids = {32031, 32032, 32033, 32034, 32035};
                material_counts = step->mag;
              } else if (cost_type == 5) {
                material_ids = {32096, 32097, 32098, 32099, 32035};
                material_counts = step->mag;
              } else {
                status = kLegendUpRankCannot;
              }
            }
            if (status != kLegendUpRankCannot &&
                status != kLegendUpRankNeedPerfect) {
              bool have_all = true;
              for (size_t i = 0; i < material_ids.size(); ++i) {
                if (material_counts[i] == 0) {
                  have_all = false;
                  break;
                }
                ItemStack* stack = role->FindItem(material_ids[i]);
                if (stack == nullptr ||
                    stack->count < material_counts[i]) {
                  have_all = false;
                  break;
                }
              }
              if (!have_all) {
                status = kLegendUpRankNoMaterial;
              } else {
                const std::vector<ItemStack> old_items = role->items;
                const std::map<uint32_t, EquipRecord> old_equips =
                    role->equips;
                const std::map<uint32_t, uint16_t> old_levels =
                    role->item_levels;
                const std::map<uint32_t, ItemEnchantState> old_enchants =
                    role->item_enchants;
                const std::map<uint32_t, uint16_t> old_up_stars =
                    role->item_up_stars;
                const std::map<uint32_t, uint8_t> old_ranks =
                    role->item_ranks;
                const std::map<uint32_t, uint8_t> old_legends =
                    role->item_legends;
                const bool old_equips_dirty = role->equips_dirty;
                const bool old_levels_dirty = role->item_levels_dirty;
                const bool old_enchants_dirty = role->item_enchants_dirty;
                const bool old_up_stars_dirty = role->item_up_stars_dirty;
                const bool old_ranks_dirty = role->item_ranks_dirty;
                const bool old_legends_dirty = role->item_legends_dirty;
                auto restore = [&]() {
                  role->items = old_items;
                  role->equips = old_equips;
                  role->item_levels = old_levels;
                  role->item_enchants = old_enchants;
                  role->item_up_stars = old_up_stars;
                  role->item_ranks = old_ranks;
                  role->item_legends = old_legends;
                  role->equips_dirty = old_equips_dirty;
                  role->item_levels_dirty = old_levels_dirty;
                  role->item_enchants_dirty = old_enchants_dirty;
                  role->item_up_stars_dirty = old_up_stars_dirty;
                  role->item_ranks_dirty = old_ranks_dirty;
                  role->item_legends_dirty = old_legends_dirty;
                };
                bool consumed = true;
                for (size_t i = 0; i < material_ids.size(); ++i) {
                  if (!role->ConsumeItem(material_ids[i],
                                         material_counts[i])) {
                    consumed = false;
                    break;
                  }
                }
                new_level = static_cast<uint8_t>(current_level + 1);
                if (!consumed) {
                  restore();
                  status = kLegendUpRankNoMaterial;
                } else {
                  role->SetItemLegendLevel(item_id, new_level);
                  if (repository_->SaveRole(*role)) {
                    status = kLegendUpRankOk;
                  } else {
                    restore();
                    status = kLegendUpRankCannot;
                  }
                }
              }
            }
          }
        }
      }
    }
  }
  out->WriteU8(status);
  if (status == kLegendUpRankOk) {
    out->WriteU64(item_uid);
    out->WriteU8(new_level);
    PushBagRefresh(session, /*pre_push=*/false);
  }
  std::printf("[world] item legend_uprank role=%lld item=%u level=%u "
              "cost_type=%d status=%u\n",
              role == nullptr ? -1LL : static_cast<long long>(role->id),
              item_id, static_cast<unsigned>(new_level), cost_type,
              static_cast<unsigned>(status));
}

void World::OnItemMakeLegend(SessionState* session, SerBuffer* in,
                              SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t item_uid = 0;
  uint64_t item_ger_uid = 0;
  (void)item_ger_uid;
  uint8_t status = kItemMakeLegendBadMain;
  uint32_t old_item_id = 0;
  uint16_t new_item_id = 0;
  int16_t cost_type = 0;
  if (role != nullptr && in->ReadU64(&item_uid) && in->ReadU64(&item_ger_uid)) {
    status = kItemMakeLegendNoItem;
    if (item_uid != 0 && item_uid <= UINT32_MAX) {
      old_item_id = static_cast<uint32_t>(item_uid);
      ItemStack* target = role->FindItem(old_item_id);
      const ItemProto* proto =
          catalog_ == nullptr ? nullptr : catalog_->FindItem(old_item_id);
      if (target != nullptr && target->count != 0 && proto != nullptr) {
        status = kItemMakeLegendBadMain;
        const LegendaryTransformProto* transform =
            catalog_ == nullptr
                ? nullptr
                : catalog_->FindLegendaryTransform(old_item_id);
        if (transform == nullptr) {
          status = kItemMakeLegendBadMain;
        } else if (transform->cost_type < 0) {
          status = kItemMakeLegendAlready;
        } else if (EffectiveItemRank(*role, proto, old_item_id) <
                   kMaxItemUpRankLevel) {
          // PM_NodeEquipmentTrainLayerLegendMain::selectLegendCost only lists
          // pink items with itemRank > 9 as legendary precursors.
          status = kItemMakeLegendBadMain;
        } else {
          cost_type = transform->cost_type;
          new_item_id = static_cast<uint16_t>(transform->leg_item_id);
          const std::vector<LegendaryConsumeProto>* consumes =
              catalog_->FindLegendaryConsumes(static_cast<uint16_t>(cost_type));
          if (new_item_id == 0 || consumes == nullptr || consumes->empty()) {
            status = kItemMakeLegendBadConsume;
          } else {
            status = kItemMakeLegendBadConsume;
            bool recipe_ok = true;
            std::map<uint32_t, uint64_t> required;
            for (const LegendaryConsumeProto& consume : *consumes) {
              if (consume.item_id == 0 || consume.num == 0) {
                recipe_ok = false;
                break;
              }
              required[consume.item_id] += consume.num;
            }
            if (recipe_ok && !required.empty()) {
              bool have_all = true;
              for (const auto& [need_id, need] : required) {
                if (need_id == kLegendaryBadgeItemId) {
                  if (role->badge < need) {
                    have_all = false;
                    break;
                  }
                } else if (need_id == kLegendaryCoinItemId) {
                  if (role->gold < 0 ||
                      static_cast<uint64_t>(role->gold) < need) {
                    have_all = false;
                    break;
                  }
                } else if (need_id == kLegendaryDiamondItemId) {
                  if (role->diamond < 0 ||
                      static_cast<uint64_t>(role->diamond) < need) {
                    have_all = false;
                    break;
                  }
                } else {
                  const ItemStack* stack = role->FindItem(need_id);
                  if (stack == nullptr ||
                      static_cast<uint64_t>(stack->count) < need) {
                    have_all = false;
                    break;
                  }
                }
              }
              if (!have_all) {
                status = kItemMakeLegendNoMaterial;
              } else {
                const std::vector<ItemStack> old_items = role->items;
                const std::map<uint32_t, EquipRecord> old_equips =
                    role->equips;
                const std::map<uint32_t, uint16_t> old_levels =
                    role->item_levels;
                const std::map<uint32_t, ItemEnchantState> old_enchants =
                    role->item_enchants;
                const std::map<uint32_t, uint16_t> old_up_stars =
                    role->item_up_stars;
                const std::map<uint32_t, uint8_t> old_ranks = role->item_ranks;
                const bool old_equips_dirty = role->equips_dirty;
                const bool old_levels_dirty = role->item_levels_dirty;
                const bool old_enchants_dirty = role->item_enchants_dirty;
                const bool old_up_stars_dirty = role->item_up_stars_dirty;
                const bool old_ranks_dirty = role->item_ranks_dirty;
                const int64_t old_gold = role->gold;
                const int64_t old_diamond = role->diamond;
                const uint64_t old_badge = role->badge;
                auto restore = [&]() {
                  role->items = old_items;
                  role->equips = old_equips;
                  role->item_levels = old_levels;
                  role->item_enchants = old_enchants;
                  role->item_up_stars = old_up_stars;
                  role->item_ranks = old_ranks;
                  role->equips_dirty = old_equips_dirty;
                  role->item_levels_dirty = old_levels_dirty;
                  role->item_enchants_dirty = old_enchants_dirty;
                  role->item_up_stars_dirty = old_up_stars_dirty;
                  role->item_ranks_dirty = old_ranks_dirty;
                  role->gold = old_gold;
                  role->diamond = old_diamond;
                  role->badge = old_badge;
                };

                bool consumed = true;
                for (const auto& [need_id, need] : required) {
                  if (need_id == kLegendaryBadgeItemId) {
                    role->badge -= need;
                  } else if (need_id == kLegendaryCoinItemId) {
                    role->gold -= static_cast<int64_t>(need);
                  } else if (need_id == kLegendaryDiamondItemId) {
                    role->diamond -= static_cast<int64_t>(need);
                  } else if (!role->ConsumeItem(
                                 need_id, static_cast<uint32_t>(need))) {
                    consumed = false;
                    break;
                  }
                }

                bool transformed = consumed;
                if (transformed) {
                  ItemStack* old_stack = role->FindItem(old_item_id);
                  if (old_stack == nullptr) {
                    transformed = false;
                  } else if (role->FindItem(new_item_id) != nullptr) {
                    // The MVP bag keys stacks by item id, so a second copy of the
                    // legendary result merges into its existing stack and drops
                    // the precursor's per-item rows.
                    const uint32_t old_count = old_stack->count;
                    const auto equip_it = role->equips.find(old_item_id);
                    if (equip_it != role->equips.end()) {
                      EquipRecord rec = equip_it->second;
                      role->equips.erase(equip_it);
                      if (role->equips.find(new_item_id) ==
                          role->equips.end()) {
                        rec.item_id = new_item_id;
                        role->equips[new_item_id] = rec;
                      }
                      role->equips_dirty = true;
                    }
                    role->items.erase(
                        std::remove_if(role->items.begin(), role->items.end(),
                                       [old_item_id](const ItemStack& stack) {
                                         return stack.item_id == old_item_id;
                                       }),
                        role->items.end());
                    if (ItemStack* merged = role->FindItem(new_item_id)) {
                      merged->count += old_count;
                    }
                    if (role->item_levels.erase(old_item_id) != 0) {
                      role->item_levels_dirty = true;
                    }
                    if (role->item_enchants.erase(old_item_id) != 0) {
                      role->item_enchants_dirty = true;
                    }
                    if (role->item_up_stars.erase(old_item_id) != 0) {
                      role->item_up_stars_dirty = true;
                    }
                    if (role->item_ranks.erase(old_item_id) != 0) {
                      role->item_ranks_dirty = true;
                    }
                    if (role->item_legends.erase(old_item_id) != 0) {
                      role->item_legends_dirty = true;
                    }
                  } else {
                    old_stack->item_id = new_item_id;
                    const auto equip_it = role->equips.find(old_item_id);
                    if (equip_it != role->equips.end()) {
                      EquipRecord rec = equip_it->second;
                      rec.item_id = new_item_id;
                      role->equips.erase(equip_it);
                      role->equips[new_item_id] = rec;
                      role->equips_dirty = true;
                    }
                    auto rekey = [&](auto& rows, bool& dirty) {
                      const auto it = rows.find(old_item_id);
                      if (it == rows.end()) return;
                      const auto value = it->second;
                      rows.erase(it);
                      rows[new_item_id] = value;
                      dirty = true;
                    };
                    rekey(role->item_levels, role->item_levels_dirty);
                    rekey(role->item_enchants, role->item_enchants_dirty);
                    rekey(role->item_up_stars, role->item_up_stars_dirty);
                    rekey(role->item_ranks, role->item_ranks_dirty);
                    rekey(role->item_legends, role->item_legends_dirty);
                  }
                }

                if (transformed && repository_->SaveRole(*role)) {
                  status = kItemMakeLegendOk;
                } else {
                  restore();
                  status = transformed ? kItemMakeLegendBadMain
                                       : kItemMakeLegendNoMaterial;
                }
              }
            }
          }
        }
      }
    }
  }
  out->WriteU8(status);
  if (status == kItemMakeLegendOk) {
    out->WriteU64(item_uid);
    out->WriteU16(new_item_id);
    PushCurrency(session);
    PushBagRefresh(session, /*pre_push=*/false);
  }
  std::printf("[world] item make_legend role=%lld item=%u ger=%llu new=%u "
              "cost_type=%d status=%u\n",
              role == nullptr ? -1LL : static_cast<long long>(role->id),
              old_item_id, static_cast<unsigned long long>(item_ger_uid),
              static_cast<unsigned>(new_item_id),
              static_cast<int>(cost_type), static_cast<unsigned>(status));
}

void World::OnItemStoneLegend(SessionState* session, SerBuffer* in,
                               SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t item_uid = 0;
  uint64_t item_ger_uid = 0;
  (void)item_ger_uid;
  uint8_t status = kItemStoneLegendNoItem;
  uint32_t old_item_id = 0;
  uint32_t new_item_id = 0;
  uint16_t cost_type = 0;
  bool target_existed = false;
  uint8_t new_pos = 0;
  uint64_t new_ger_id = 0;
  if (role != nullptr && in->ReadU64(&item_uid) &&
      in->ReadU64(&item_ger_uid)) {
    if (item_uid != 0 && item_uid <= UINT32_MAX) {
      old_item_id = static_cast<uint32_t>(item_uid);
    }
    ItemStack* source =
        old_item_id == 0 ? nullptr : role->FindItem(old_item_id);
    const ItemProto* source_proto =
        catalog_ == nullptr || old_item_id == 0
            ? nullptr
            : catalog_->FindItem(old_item_id);
    if (source == nullptr || source->count == 0 ||
        source_proto == nullptr) {
      status = kItemStoneLegendNoItem;
    } else if (Catalog::IsGodStoneType(source_proto->type)) {
      status = kItemStoneLegendAlready;
    } else {
      const bool normal_rune =
          source_proto->type >= 41 && source_proto->type <= 44;
      const bool essence_rune =
          source_proto->type >= 57 && source_proto->type <= 60;
      if (normal_rune) {
        cost_type = kItemStoneLegendNormalCostType;
      } else if (essence_rune) {
        cost_type = kItemStoneLegendEssenceCostType;
      }
      new_item_id =
          catalog_ == nullptr ? 0
                              : catalog_->FindLegendaryStoneTarget(old_item_id);
      if (!normal_rune && !essence_rune) {
        status = kItemStoneLegendBadMain;
      } else if (source_proto->star != 7 ||
                 EffectiveItemRank(*role, source_proto, old_item_id) <
                     kMaxItemUpRankLevel) {
        status = kItemStoneLegendBadMain;
      } else {
        const std::vector<LegendaryConsumeProto>* consumes =
            catalog_ == nullptr ? nullptr
                                : catalog_->FindLegendaryConsumes(cost_type);
        if (new_item_id == 0 || consumes == nullptr || consumes->empty()) {
          status = kItemStoneLegendBadConsume;
        } else {
          status = kItemStoneLegendBadConsume;
          bool recipe_ok = true;
          std::map<uint32_t, uint64_t> required;
          for (const LegendaryConsumeProto& consume : *consumes) {
            if (consume.item_id == 0 || consume.num == 0) {
              recipe_ok = false;
              break;
            }
            required[consume.item_id] += consume.num;
          }
          if (recipe_ok && !required.empty()) {
            bool have_all = true;
            for (const auto& [need_id, need] : required) {
              if (need_id == kLegendaryBadgeItemId) {
                if (role->badge < need) {
                  have_all = false;
                  break;
                }
              } else if (need_id == kLegendaryCoinItemId) {
                if (role->gold < 0 ||
                    static_cast<uint64_t>(role->gold) < need) {
                  have_all = false;
                  break;
                }
              } else if (need_id == kLegendaryDiamondItemId) {
                if (role->diamond < 0 ||
                    static_cast<uint64_t>(role->diamond) < need) {
                  have_all = false;
                  break;
                }
              } else {
                const ItemStack* stack = role->FindItem(need_id);
                if (stack == nullptr ||
                    static_cast<uint64_t>(stack->count) < need) {
                  have_all = false;
                  break;
                }
              }
            }
            if (!have_all) {
              status = kItemStoneLegendNoMaterial;
            } else {
              target_existed = role->FindItem(new_item_id) != nullptr;
              const std::vector<ItemStack> old_items = role->items;
              const std::map<uint32_t, EquipRecord> old_equips = role->equips;
              const std::map<uint32_t, uint16_t> old_levels =
                  role->item_levels;
              const std::map<uint32_t, ItemEnchantState> old_enchants =
                  role->item_enchants;
              const std::map<uint32_t, uint16_t> old_up_stars =
                  role->item_up_stars;
              const std::map<uint32_t, uint8_t> old_ranks = role->item_ranks;
              const std::map<uint32_t, uint8_t> old_legends =
                  role->item_legends;
              const std::map<uint32_t, uint32_t> old_exps = role->item_exps;
              const bool old_equips_dirty = role->equips_dirty;
              const bool old_levels_dirty = role->item_levels_dirty;
              const bool old_enchants_dirty = role->item_enchants_dirty;
              const bool old_up_stars_dirty = role->item_up_stars_dirty;
              const bool old_ranks_dirty = role->item_ranks_dirty;
              const bool old_legends_dirty = role->item_legends_dirty;
              const bool old_exps_dirty = role->item_exps_dirty;
              const int64_t old_gold = role->gold;
              const int64_t old_diamond = role->diamond;
              const uint64_t old_badge = role->badge;
              auto restore = [&]() {
                role->items = old_items;
                role->equips = old_equips;
                role->item_levels = old_levels;
                role->item_enchants = old_enchants;
                role->item_up_stars = old_up_stars;
                role->item_ranks = old_ranks;
                role->item_legends = old_legends;
                role->item_exps = old_exps;
                role->equips_dirty = old_equips_dirty;
                role->item_levels_dirty = old_levels_dirty;
                role->item_enchants_dirty = old_enchants_dirty;
                role->item_up_stars_dirty = old_up_stars_dirty;
                role->item_ranks_dirty = old_ranks_dirty;
                role->item_legends_dirty = old_legends_dirty;
                role->item_exps_dirty = old_exps_dirty;
                role->gold = old_gold;
                role->diamond = old_diamond;
                role->badge = old_badge;
              };

              bool consumed = true;
              for (const auto& [need_id, need] : required) {
                if (need_id == kLegendaryBadgeItemId) {
                  role->badge -= need;
                } else if (need_id == kLegendaryCoinItemId) {
                  role->gold -= static_cast<int64_t>(need);
                } else if (need_id == kLegendaryDiamondItemId) {
                  role->diamond -= static_cast<int64_t>(need);
                } else if (!role->ConsumeItem(
                               need_id, static_cast<uint32_t>(need))) {
                  consumed = false;
                  break;
                }
              }

              bool transformed = consumed;
              if (transformed) {
                ItemStack* old_stack = role->FindItem(old_item_id);
                if (old_stack == nullptr) {
                  transformed = false;
                } else if (role->FindItem(new_item_id) != nullptr) {
                  const uint32_t old_count = old_stack->count;
                  const auto equip_it = role->equips.find(old_item_id);
                  if (equip_it != role->equips.end()) {
                    EquipRecord rec = equip_it->second;
                    role->equips.erase(equip_it);
                    if (role->equips.find(new_item_id) ==
                        role->equips.end()) {
                      rec.item_id = new_item_id;
                      role->equips[new_item_id] = rec;
                    }
                    role->equips_dirty = true;
                  }
                  role->items.erase(
                      std::remove_if(role->items.begin(), role->items.end(),
                                     [old_item_id](const ItemStack& stack) {
                                       return stack.item_id == old_item_id;
                                     }),
                      role->items.end());
                  if (ItemStack* merged = role->FindItem(new_item_id)) {
                    merged->count += old_count;
                  }
                  auto erase_row = [&](auto& rows, bool& dirty) {
                    if (rows.erase(old_item_id) != 0) dirty = true;
                  };
                  erase_row(role->item_levels, role->item_levels_dirty);
                  erase_row(role->item_enchants, role->item_enchants_dirty);
                  erase_row(role->item_up_stars, role->item_up_stars_dirty);
                  erase_row(role->item_ranks, role->item_ranks_dirty);
                  erase_row(role->item_legends, role->item_legends_dirty);
                  erase_row(role->item_exps, role->item_exps_dirty);
                } else {
                  old_stack->item_id = new_item_id;
                  const auto equip_it = role->equips.find(old_item_id);
                  if (equip_it != role->equips.end()) {
                    EquipRecord rec = equip_it->second;
                    rec.item_id = new_item_id;
                    role->equips.erase(equip_it);
                    role->equips[new_item_id] = rec;
                    role->equips_dirty = true;
                  }
                  auto rekey = [&](auto& rows, bool& dirty) {
                    const auto it = rows.find(old_item_id);
                    if (it == rows.end()) return;
                    const auto value = it->second;
                    rows.erase(it);
                    rows[new_item_id] = value;
                    dirty = true;
                  };
                  rekey(role->item_levels, role->item_levels_dirty);
                  rekey(role->item_enchants, role->item_enchants_dirty);
                  rekey(role->item_up_stars, role->item_up_stars_dirty);
                  rekey(role->item_ranks, role->item_ranks_dirty);
                  rekey(role->item_legends, role->item_legends_dirty);
                  rekey(role->item_exps, role->item_exps_dirty);
                }
              }

              if (transformed && repository_->SaveRole(*role)) {
                status = kItemStoneLegendOk;
                const auto equip_it = role->equips.find(new_item_id);
                if (equip_it != role->equips.end()) {
                  new_pos = equip_it->second.pos;
                  new_ger_id = equip_it->second.ger_id;
                }
              } else {
                restore();
                status = transformed ? kItemStoneLegendBadMain
                                     : kItemStoneLegendNoMaterial;
              }
            }
          }
        }
      }
    }
  }
  if (status == kItemStoneLegendOk && !target_existed &&
      session != nullptr) {
    const ItemStack* stack = role == nullptr ? nullptr
                                              : role->FindItem(new_item_id);
    if (stack != nullptr) {
      SerBuffer frame;
      frame.WriteU16(1);
      frame.WriteU64(static_cast<uint64_t>(new_item_id));
      const ItemEnchantState enchant = role->ItemEnchant(new_item_id);
      const ItemProto* proto =
          catalog_ == nullptr ? nullptr : catalog_->FindItem(new_item_id);
      const uint16_t up_star =
          role->ItemUpStar(new_item_id) != 0
              ? role->ItemUpStar(new_item_id)
              : (proto != nullptr && proto->sub_star == 2 ? 999 : 0);
      const uint8_t rank = EffectiveItemRank(*role, proto, new_item_id);
      WriteItemRecord(static_cast<uint64_t>(new_item_id), *stack,
                      role->ItemLevel(new_item_id), rank, enchant.type,
                      enchant.level, up_star,
                      role->ItemLegendLevel(new_item_id),
                      role->ItemExp(new_item_id), &frame);
      QueueStatePush(session->id, kScItemNew, frame.raw(),
                     /*pre_push=*/true);
    }
  }
  out->WriteU8(status);
  if (status == kItemStoneLegendOk) {
    out->WriteU64(static_cast<uint64_t>(new_item_id));
    out->WriteU64(static_cast<uint64_t>(old_item_id));
    out->WriteU8(new_pos);
    out->WriteU64(new_ger_id);
    PushBagRefresh(session, /*pre_push=*/false);
  }
  std::printf("[world] item stone_legend role=%lld item=%u ger=%llu new=%u "
              "cost_type=%u status=%u\n",
              role == nullptr ? -1LL : static_cast<long long>(role->id),
              old_item_id, static_cast<unsigned long long>(item_ger_uid),
              new_item_id, static_cast<unsigned>(cost_type),
              static_cast<unsigned>(status));
}

void World::OnItemUpStar(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t item_uid = 0;
  uint8_t status = kItemUpStarRefused;
  uint16_t new_up_star = 0;
  uint32_t cost_item = 0;
  if (role != nullptr && in->ReadU64(&item_uid) && item_uid != 0 &&
      item_uid <= UINT32_MAX) {
    const uint32_t item_id = static_cast<uint32_t>(item_uid);
    ItemStack* stack = role->FindItem(item_id);
    const ItemProto* proto =
        catalog_ == nullptr ? nullptr : catalog_->FindItem(item_id);
    if (stack != nullptr && stack->count != 0 && proto != nullptr) {
      const uint16_t current = EffectiveItemUpStar(*role, proto, item_id);
      const uint16_t target = static_cast<uint16_t>(current + 1);
      const PinkUpStarCostProto* cost =
          catalog_->FindPinkUpStarCost(item_id, target);
      if (cost != nullptr && cost->cost_item != 0 && cost->cost_num != 0) {
        ItemStack* material = role->FindItem(cost->cost_item);
        if (material != nullptr && material->count >= cost->cost_num) {
          cost_item = cost->cost_item;
          const uint32_t material_count = material->count;
          const uint16_t old_up_star = role->ItemUpStar(item_id);
          const bool old_dirty = role->item_up_stars_dirty;
          bool consumed = role->ConsumeItem(cost_item, cost->cost_num);
          if (consumed) {
            role->SetItemUpStar(item_id, target);
            if (repository_->SaveRole(*role)) {
              status = kItemUpStarOk;
              new_up_star = target;
            } else {
              if (ItemStack* restored = role->FindItem(cost_item)) {
                restored->count = material_count;
              } else {
                role->AddItem(cost_item, material_count);
              }
              if (old_up_star == 0) {
                role->item_up_stars.erase(item_id);
              } else {
                role->item_up_stars[item_id] = old_up_star;
              }
              role->item_up_stars_dirty = old_dirty;
            }
          }
        }
      }
    }
  }
  out->WriteU8(status);
  if (status == kItemUpStarOk) {
    out->WriteU64(item_uid);
    out->WriteU16(new_up_star);
    PushItemCounts(session, {cost_item}, /*pre_push=*/false);
  }
  std::printf("[world] item up_star role=%lld item=%llu up_star=%u "
              "cost_item=%u status=%u\n",
              role == nullptr ? -1LL : static_cast<long long>(role->id),
              static_cast<unsigned long long>(item_uid),
              static_cast<unsigned>(new_up_star),
              static_cast<unsigned>(cost_item),
              static_cast<unsigned>(status));
}

namespace {

uint64_t DecomposeMix(uint64_t value) {
  uint64_t z = value + 0x9E3779B97F4A7C15ULL;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}

// Rerolls must be able to move the reward amounts a little, while one request
// stays deterministic for its decomposeID/nonce. 0.75x .. 1.25x is enough for
// the popup to feel refreshed without letting a single stat explode.
double DecomposeNoise(uint64_t seed) {
  return 0.75 + static_cast<double>(DecomposeMix(seed) % 1001ULL) / 2000.0;
}

uint32_t ScaledDecomposeCount(double base, uint64_t seed, uint32_t floor_count) {
  if (base <= 0.0) return floor_count;
  const double rolled = base * DecomposeNoise(seed);
  const long long rounded = std::max<long long>(0, std::llround(rolled));
  uint64_t value = static_cast<uint64_t>(rounded);
  if (value < floor_count) value = floor_count;
  if (value > 0xFFFFFFULL) value = 0xFFFFFFULL;
  return static_cast<uint32_t>(value);
}

void AddDecomposeItem(std::unordered_map<uint32_t, uint32_t>& items, uint32_t item_id,
                      uint64_t count) {
  if (item_id == 0 || count == 0) return;
  uint64_t total = static_cast<uint64_t>(items[item_id]) + count;
  if (total > 0xFFFFFFULL) total = 0xFFFFFFULL;
  items[item_id] = static_cast<uint32_t>(total);
}

struct DecomposePlan {
  uint32_t badge = 0;
  uint32_t resolve_coin = 0;
  std::unordered_map<uint32_t, uint32_t> items;
};

uint8_t OreTierForStar(uint8_t star) {
  if (star <= 2) return 0;
  if (star == 3) return 1;
  if (star == 4) return 2;
  return 3;
}

DecomposePlan PlanDecomposeRewards(const PendingDecompose& pending) {
  DecomposePlan plan;
  plan.items = pending.fixed_book_items;
  // Kind 5 (特性书分解) only pays its xml/decompose_book rows. The five
  // furnace kinds pay the shared badge/奥义结晶 currencies plus the materials
  // tied to their own category.
  if (pending.input_count == 0) return plan;
  const double grade_scale = 1.0 + 0.25 * static_cast<double>(pending.grade);
  const uint64_t base_seed = pending.nonce * 0x9E3779B97F4A7C15ULL;
  plan.badge = ScaledDecomposeCount(
      static_cast<double>(pending.total_exp) * 0.25 * grade_scale, base_seed ^ 0x11ULL,
      pending.input_count);
  plan.resolve_coin = ScaledDecomposeCount(
      static_cast<double>(pending.total_exp) * 0.04 * grade_scale, base_seed ^ 0x22ULL, 1);
  if (pending.ger_count != 0) {
    AddDecomposeItem(plan.items, kDecomposeMagicFruitItemId,
                     ScaledDecomposeCount(pending.ger_exp * 0.10, base_seed ^ 0x31ULL,
                                          pending.ger_count));
    AddDecomposeItem(plan.items, kDecomposeMoonStoneItemId,
                     ScaledDecomposeCount(pending.ger_exp * 0.04, base_seed ^ 0x32ULL,
                                          pending.ger_count));
  }
  for (size_t tier = 0; tier < 4; ++tier) {
    if (pending.gear_tier_count[tier] != 0) {
      AddDecomposeItem(plan.items, kDecomposeOreBaseItemId + static_cast<uint32_t>(tier),
                       ScaledDecomposeCount(pending.gear_tier_exp[tier] / 8.0,
                                            base_seed ^ (0x40ULL + tier),
                                            pending.gear_tier_count[tier]));
    }
    if (pending.rune_tier_count[tier] != 0) {
      AddDecomposeItem(plan.items,
                       kDecomposeRuneEnergyBaseItemId + static_cast<uint32_t>(tier),
                       ScaledDecomposeCount(pending.rune_tier_exp[tier] / 8.0,
                                            base_seed ^ (0x50ULL + tier),
                                            pending.rune_tier_count[tier]));
    }
    if (pending.trainer_tier_count[tier] != 0) {
      AddDecomposeItem(plan.items, kDecomposeOreBaseItemId + static_cast<uint32_t>(tier),
                       ScaledDecomposeCount(pending.trainer_tier_exp[tier] / 120.0,
                                            base_seed ^ (0x60ULL + tier),
                                            pending.trainer_tier_count[tier]));
    }
  }
  if (pending.exclusive_count != 0) {
    AddDecomposeItem(plan.items, kDecomposeSourceStoneItemId,
                     ScaledDecomposeCount(pending.exclusive_exp / 6.0, base_seed ^ 0x71ULL,
                                          pending.exclusive_count));
  }
  return plan;
}

bool CanReplaceDecomposeRewards(const Role& role, const PendingDecompose& pending) {
  if (pending.last_badge == 0 && pending.last_resolve == 0 && pending.last_items.empty()) {
    return true;
  }
  if (role.badge < pending.last_badge || role.resolve_coin < pending.last_resolve) {
    return false;
  }
  for (const auto& [item_id, count] : pending.last_items) {
    const ItemStack* stack = role.FindItem(item_id);
    if (stack == nullptr || stack->count < count) return false;
  }
  return true;
}

void RemoveDecomposeRewards(Role* role, PendingDecompose* pending) {
  role->badge -= pending->last_badge;
  role->resolve_coin -= pending->last_resolve;
  for (const auto& [item_id, count] : pending->last_items) {
    if (count != 0) role->ConsumeItem(item_id, count);
  }
  pending->last_badge = 0;
  pending->last_resolve = 0;
  pending->last_items.clear();
}

void ApplyDecomposeRewards(Role* role, PendingDecompose* pending,
                           const DecomposePlan& plan) {
  role->badge += plan.badge;
  role->resolve_coin += plan.resolve_coin;
  for (const auto& [item_id, count] : plan.items) role->AddItem(item_id, count);
  pending->last_badge = plan.badge;
  pending->last_resolve = plan.resolve_coin;
  pending->last_items = plan.items;
}

// `PM_RewardView::readRewardTemplateValue` wire rows: 3 = badge inline amount,
// 6 = packed item id<<16|count. 奥义结晶 is displayed with its pseudo item id
// 20037 (the client's updateResolveCoin creates UID 1 for it); its real balance
// is the resolve_coin wallet, so the item is never put into Role::items.
uint16_t WriteDecomposeRewards(SerBuffer* out, const DecomposePlan& plan) {
  std::vector<std::pair<uint8_t, uint32_t>> rows;
  rows.reserve(plan.items.size() + 2);
  if (plan.badge != 0) rows.emplace_back(3, plan.badge);
  if (plan.resolve_coin != 0) {
    const uint32_t count = std::min<uint32_t>(plan.resolve_coin, 0xFFFFu);
    rows.emplace_back(6, (kDecomposeResolveItemId << 16) | count);
  }
  std::vector<uint32_t> ids;
  ids.reserve(plan.items.size());
  for (const auto& [item_id, count] : plan.items) {
    (void)count;
    if (item_id != 0) ids.push_back(item_id);
  }
  std::sort(ids.begin(), ids.end());
  for (uint32_t item_id : ids) {
    const uint32_t count = std::min<uint32_t>(plan.items.at(item_id), 0xFFFFu);
    rows.emplace_back(6, (item_id << 16) | count);
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const auto& [type, value] : rows) {
    out->WriteU8(type);
    out->WriteU32(value);
  }
  return static_cast<uint16_t>(rows.size());
}

uint8_t DecomposeKindForItemType(uint16_t type) {
  if ((type >= 1 && type <= 3) || (type >= 33 && type <= 36) || (type >= 61 && type <= 62)) {
    return 2;
  }
  if ((type >= 40 && type <= 44) || (type >= 57 && type <= 60) ||
      (type >= 81 && type <= 88)) {
    return 3;
  }
  if ((type >= 47 && type <= 55) || (type >= 112 && type <= 114)) return 4;
  if ((type >= 101 && type <= 104) || type == 106 || (type >= 108 && type <= 111)) {
    return 2;  // 精灵专属装备
  }
  return 0;
}

bool IsExclusiveDecomposeItem(uint16_t type) {
  return (type >= 101 && type <= 104) || type == 106 || (type >= 108 && type <= 111);
}

}  // namespace

void World::OnItemUse(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint32_t item_id = 0;
  uint32_t count = 0;
  uint64_t ger_slot = 0;
  if (role == nullptr || !in->ReadU32(&item_id) || !in->ReadU32(&count) || !in->ReadU64(&ger_slot)) {
    out->WriteU8(1);
    return;
  }
  if (!role->ConsumeItem(item_id, count)) {
    out->WriteU8(2);  // 2 = not enough items
    return;
  }
  uint32_t gained = 0;
  if (item_id == kExpPotionItemId) {
    if (ger_slot >= role->gers.size()) {
      role->AddItem(item_id, count);  // put it back: the slot does not exist
      repository_->SaveRole(*role);
      out->WriteU8(3);
      return;
    }
    Ger& ger = role->gers[static_cast<size_t>(ger_slot)];
    const uint32_t amount = kExpPotionValue * count;
    role->AddGerExp(ger.id, amount, &ExpToNext);
    gained = amount;
  }
  // The bag and the spirit's exp changed: save before answering, otherwise a
  // reload inside the 1 Hz autosave window hands the item back or drops the exp.
  repository_->SaveRole(*role);
  PushAchievementChange(session, {kTaskConditionFightPower});
  // Real layout (ItemManager::sc_item_use): u8, u64, u32.
  out->WriteU8(0);
  out->WriteU64(static_cast<uint64_t>(ger_slot));
  out->WriteU32(gained);
}

void World::OnItemSell(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kSellMissing);
    return;
  }
  uint16_t count = 0;
  if (!in->ReadU16(&count) || count == 0 || count > kSellMaxUids) {
    out->WriteU8(kSellMissing);
    return;
  }
  struct SoldItem {
    uint32_t item_id = 0;
    uint32_t sold = 0;
  };
  std::vector<SoldItem> sales;
  sales.reserve(count);
  std::unordered_set<uint32_t> seen;
  for (uint16_t i = 0; i < count; ++i) {
    uint64_t uid = 0;
    if (!in->ReadU64(&uid) || uid == 0 || uid > UINT32_MAX) {
      out->WriteU8(kSellMissing);
      return;
    }
    const uint32_t item_id = static_cast<uint32_t>(uid);
    if (!seen.insert(item_id).second) {
      out->WriteU8(kSellMissing);
      return;
    }
    const ItemStack* stack = role->FindItem(item_id);
    if (stack == nullptr) {
      out->WriteU8(kSellMissing);
      return;
    }
    const ItemProto* proto = catalog_->FindItem(item_id);
    if (!catalog_->IsSaleItem(item_id) || proto == nullptr) {
      out->WriteU8(kSellUnsellable);
      return;
    }
    sales.push_back(SoldItem{item_id, stack->count});
  }
  uint64_t total = 0;
  for (const SoldItem& sale : sales) {
    const ItemProto* proto = catalog_->FindItem(sale.item_id);
    if (proto == nullptr) {
      out->WriteU8(kSellUnsellable);
      return;
    }
    const uint64_t line = static_cast<uint64_t>(proto->cost) * sale.sold;
    if (total > UINT64_MAX - line) {
      out->WriteU8(kSellUnsellable);
      return;
    }
    total += line;
  }
  if (role->gold < 0 ||
      total > static_cast<uint64_t>(INT64_MAX - role->gold)) {
    out->WriteU8(kSellUnsellable);
    return;
  }
  for (const SoldItem& sale : sales) {
    (void)role->ConsumeItem(sale.item_id, sale.sold);
  }
  role->gold += static_cast<int64_t>(total);
  repository_->SaveRole(*role);
  PushCurrency(session);
  out->WriteU8(kSellOk);
  out->WriteU16(static_cast<uint16_t>(sales.size()));
  for (const SoldItem& sale : sales) {
    out->WriteU8(1);  // kind 1 = item, read by PM_LayerSale::sc_item_sell
    out->WriteU16(static_cast<uint16_t>(sale.item_id));
    out->WriteU32(sale.sold);
  }
  out->WriteU32(static_cast<uint32_t>(total));
  std::printf("[world] item sell role=%lld items=%zu gold=%lld total=%llu\n",
              static_cast<long long>(role->id), sales.size(),
              static_cast<long long>(role->gold),
              static_cast<unsigned long long>(total));
}

void World::OnItemDecompose(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  auto fail = [&]() { out->WriteU8(kDecomposeFail); };
  uint16_t entry_count = 0;
  if (role == nullptr || !in->ReadU16(&entry_count) || entry_count == 0 ||
      entry_count > kDecomposeMaxEntries) {
    fail();
    return;
  }
  struct Entry {
    uint8_t kind = 0;
    uint64_t uid = 0;
  };
  std::vector<Entry> entries;
  entries.reserve(entry_count);
  for (uint16_t i = 0; i < entry_count; ++i) {
    Entry entry;
    if (!in->ReadU8(&entry.kind) || !in->ReadU64(&entry.uid)) {
      fail();
      return;
    }
    entries.push_back(entry);
  }

  PendingDecompose pending;
  uint32_t furnace_count = 0;
  std::unordered_map<uint32_t, uint32_t> item_consumption;
  std::unordered_map<uint64_t, uint32_t> ger_consumption;
  for (const Entry& entry : entries) {
    if (entry.kind < 1 || entry.kind > 5) {
      fail();
      return;
    }
    if (entry.kind <= 4) {
      ++furnace_count;
      if (furnace_count > kDecomposeMaxFurnaceItems) {
        fail();
        return;
      }
      ++pending.input_count;
    }
    if (entry.kind == 1) {
      Ger* ger = FindGerById(role, entry.uid);
      if (ger == nullptr || ++ger_consumption[entry.uid] > 1) {
        fail();
        return;
      }
      uint8_t star = ger->star;
      if (star == 0) {
        if (const GerProto* proto = catalog_->FindGer(ger->type_id)) star = proto->star;
      }
      const double exp = catalog_->EquipDecomposeExp(1, star);
      ++pending.ger_count;
      pending.ger_exp += exp;
      pending.total_exp += exp;
      continue;
    }
    if (entry.uid == 0 || entry.uid > 0xFFFFFFFFULL) {
      fail();
      return;
    }
    const uint32_t item_id = static_cast<uint32_t>(entry.uid);
    const ItemStack* stack = role->FindItem(item_id);
    if (stack == nullptr || ++item_consumption[item_id] > stack->count) {
      fail();
      return;
    }
    if (entry.kind == 5) {
      const DecomposeBookProto* book = catalog_->FindDecomposeBook(item_id);
      if (book == nullptr || book->reward_item == 0 || book->reward_count == 0) {
        fail();
        return;
      }
      AddDecomposeItem(pending.fixed_book_items, book->reward_item, book->reward_count);
      continue;
    }
    const ItemProto* proto = catalog_->FindItem(item_id);
    if (proto == nullptr || DecomposeKindForItemType(proto->type) != entry.kind) {
      fail();
      return;
    }
    const double exp = catalog_->EquipDecomposeExp(entry.kind, proto->star);
    pending.total_exp += exp;
    if (entry.kind == 2) {
      if (IsExclusiveDecomposeItem(proto->type)) {
        ++pending.exclusive_count;
        pending.exclusive_exp += exp;
      } else {
        const uint8_t tier = OreTierForStar(proto->star);
        pending.gear_tier_exp[tier] += exp;
        ++pending.gear_tier_count[tier];
      }
    } else if (entry.kind == 3) {
      const uint8_t tier = OreTierForStar(proto->star);
      pending.rune_tier_exp[tier] += exp;
      ++pending.rune_tier_count[tier];
    } else {
      const uint8_t tier = OreTierForStar(proto->star);
      pending.trainer_tier_exp[tier] += exp;
      ++pending.trainer_tier_count[tier];
    }
  }
  if (pending.input_count != 0) {
    pending.grade = catalog_->DecomposeGrade(static_cast<uint32_t>(std::min(
        pending.total_exp, static_cast<double>(UINT32_MAX))));
  }
  if (pending.input_count == 0 && pending.fixed_book_items.empty()) {
    fail();
    return;
  }

  std::vector<uint64_t> removed_gers;
  removed_gers.reserve(ger_consumption.size());
  for (const auto& [uid, copies] : ger_consumption) {
    (void)copies;
    removed_gers.push_back(uid);
  }
  for (uint64_t uid : removed_gers) {
    role->gers.erase(std::remove_if(role->gers.begin(), role->gers.end(),
                                    [uid](const Ger& ger) {
                                      return static_cast<uint64_t>(ger.id) == uid;
                                    }),
                     role->gers.end());
  }
  bool item_changed = false;
  for (const auto& [item_id, count] : item_consumption) {
    if (!role->ConsumeItem(item_id, count)) {
      fail();
      return;
    }
    item_changed = true;
  }

  const uint64_t serial = ++next_decompose_serial_;
  pending.id = serial;
  pending.nonce = serial;
  const DecomposePlan plan = PlanDecomposeRewards(pending);
  ApplyDecomposeRewards(role, &pending, plan);
  pending_decomposes_[role->id] = pending;
  repository_->SaveRole(*role);

  for (uint64_t uid : removed_gers) PushGerRemoved(session, uid);
  if (item_changed || !plan.items.empty()) PushBagRefresh(session, /*pre_push=*/false);
  out->WriteU8(kDecomposeOk);
  out->WriteU64(pending.id);
  WriteDecomposeRewards(out, plan);
  PushCurrency(session);
  PushWalletCurrency(session, kCurrencyResolveCoin);
  std::printf("[world] item decompose role=%lld entries=%u furnace=%u id=%llu "
              "badge=%u resolve=%u items=%zu\n",
              static_cast<long long>(role->id), static_cast<unsigned>(entry_count),
              furnace_count, static_cast<unsigned long long>(pending.id),
              plan.badge, plan.resolve_coin, plan.items.size());
}

void World::OnItemDecomposeByMoney(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kDecomposeFail);
    return;
  }
  const auto it = pending_decomposes_.find(role->id);
  if (it == pending_decomposes_.end() || it->second.input_count == 0) {
    out->WriteU8(kDecomposeFail);
    return;
  }
  PendingDecompose& pending = it->second;
  if (role->diamond < static_cast<int64_t>(kDecomposeResolveDiamondCost) ||
      !CanReplaceDecomposeRewards(*role, pending)) {
    out->WriteU8(kDecomposeFail);
    return;
  }
  RemoveDecomposeRewards(role, &pending);
  role->diamond -= kDecomposeResolveDiamondCost;
  pending.nonce = ++next_decompose_serial_;
  const DecomposePlan plan = PlanDecomposeRewards(pending);
  ApplyDecomposeRewards(role, &pending, plan);
  repository_->SaveRole(*role);
  PushBagRefresh(session, /*pre_push=*/false);
  out->WriteU8(kDecomposeOk);
  WriteDecomposeRewards(out, plan);
  PushCurrency(session);
  PushWalletCurrency(session, kCurrencyResolveCoin);
  std::printf("[world] item decompose by_money role=%lld id=%llu diamond=%lld "
              "badge=%u resolve=%u items=%zu\n",
              static_cast<long long>(role->id),
              static_cast<unsigned long long>(pending.id),
              static_cast<long long>(role->diamond), plan.badge, plan.resolve_coin,
              plan.items.size());
}

void World::OnItemDecomposeAgain(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t decompose_id = 0;
  if (role == nullptr || !in->ReadU64(&decompose_id)) {
    out->WriteU8(kDecomposeFail);
    return;
  }
  const auto it = pending_decomposes_.find(role->id);
  if (it == pending_decomposes_.end() || it->second.id != decompose_id) {
    out->WriteU8(kDecomposeFail);
    return;
  }
  PendingDecompose& pending = it->second;
  const ItemStack* potion = role->FindItem(kDecomposePotionItemId);
  if (potion == nullptr || potion->count == 0) {
    out->WriteU8(kDecomposeNoPotion);
    return;
  }
  if (!CanReplaceDecomposeRewards(*role, pending)) {
    out->WriteU8(kDecomposeFail);
    return;
  }
  RemoveDecomposeRewards(role, &pending);
  if (!role->ConsumeItem(kDecomposePotionItemId, 1)) {
    out->WriteU8(kDecomposeNoPotion);
    return;
  }
  const uint64_t serial = ++next_decompose_serial_;
  pending.id = serial;
  pending.nonce = serial;
  const DecomposePlan plan = PlanDecomposeRewards(pending);
  ApplyDecomposeRewards(role, &pending, plan);
  repository_->SaveRole(*role);
  PushBagRefresh(session, /*pre_push=*/false);
  out->WriteU8(kDecomposeOk);
  out->WriteU64(pending.id);
  WriteDecomposeRewards(out, plan);
  PushCurrency(session);
  PushWalletCurrency(session, kCurrencyResolveCoin);
  std::printf("[world] item decompose again role=%lld id=%llu potion=%u badge=%u "
              "resolve=%u items=%zu\n",
              static_cast<long long>(role->id),
              static_cast<unsigned long long>(pending.id),
              role->FindItem(kDecomposePotionItemId) == nullptr
                  ? 0u
                  : role->FindItem(kDecomposePotionItemId)->count,
              plan.badge, plan.resolve_coin, plan.items.size());
}

void World::OnItemDecomposeByMoneyCost(SessionState* session, SerBuffer* in,
                                       SerBuffer* out) {
  (void)session;
  (void)in;
  out->WriteU8(kDecomposeOk);
  out->WriteU32(kDecomposeResolveDiamondCost);
}

void World::OnItemDecomposeAgainCost(SessionState* session, SerBuffer* in,
                                     SerBuffer* out) {
  (void)session;
  (void)in;
  out->WriteU8(kDecomposeOk);
  out->WriteU16(1);
  out->WriteU8(6);
  out->WriteU32((kDecomposePotionItemId << 16) | 1u);
}

void World::PushCombineGers(SessionState* session, const std::vector<Ger>& gers) {
  if (session == nullptr || gers.empty()) return;
  SerBuffer payload;
  payload.WriteU16(static_cast<uint16_t>(gers.size()));
  for (const Ger& ger : gers) {
    payload.WriteU16(static_cast<uint16_t>(ger.type_id));
    payload.WriteU16(ger.level);
    payload.WriteU8(ger.star);
  }
  payload.WriteU16(0);  // optional second row group (unused)
  QueuePush(session->id, kScCombineGer, payload.raw());
}

void World::PushCombineEquips(SessionState* session,
                              const std::vector<std::pair<uint32_t, uint32_t>>& items) {
  if (session == nullptr || items.empty()) return;
  SerBuffer payload;
  payload.WriteU16(static_cast<uint16_t>(items.size()));
  for (const auto& [item_id, count] : items) {
    const ItemProto* proto = catalog_->FindItem(item_id);
    payload.WriteU16(static_cast<uint16_t>(item_id));
    payload.WriteU32(count);
    payload.WriteU16(0);  // item level
    payload.WriteU8(proto == nullptr ? 0 : proto->star);
  }
  payload.WriteU16(0);  // optional second row group (unused)
  QueuePush(session->id, kScCombineEquip, payload.raw());
}

namespace {

// 合成炉 (103) shared planning. Every branch validates the whole request before
// touching the role, so a rejected combine consumes nothing.
struct CombinePlan {
  uint64_t gold_cost = 0;
  uint64_t diamond_cost = 0;
  std::unordered_map<uint32_t, uint32_t> consume_items;
  std::vector<uint64_t> remove_gers;
  std::vector<Ger> add_gers;
  std::vector<std::pair<uint32_t, uint32_t>> add_items;
};

uint64_t CombineNextSeed(Role* role, uint64_t serial) {
  uint64_t x = (static_cast<uint64_t>(role == nullptr ? 0 : role->id) << 32) ^
               (serial * 0x9E3779B97F4A7C15ULL);
  x ^= x >> 30;
  x *= 0xBF58476D1CE4E5B9ULL;
  x ^= x >> 27;
  x *= 0x94D049BB133111EBULL;
  x ^= x >> 31;
  return x;
}

uint64_t CombinePick(std::mt19937_64& rng, size_t size) {
  return size == 0 ? 0 : static_cast<uint64_t>(rng() % size);
}

uint8_t CombineGerStar(const Catalog& catalog, uint16_t type_id, uint8_t fallback) {
  if (const GerProto* proto = catalog.FindAnyGer(type_id)) return proto->star;
  return fallback;
}

// PM_LayerStoneCompose::ComposePosIsNotNull's 1..8 mode mapping: the item type
// family and star select one line of 3-item stone compose. Three items from the
// same family may mix type ids and produce one random next-star item from that
// family; the client shows 10M 金币 for 5-star inputs and 50M for 6-star inputs.
struct StoneMode {
  int mode = 0;
  uint32_t coin_cost = 0;
  uint16_t type_lo = 0;
  uint16_t type_hi = 0;
};

StoneMode ResolveStoneMode(const Catalog& catalog, uint32_t item_id) {
  StoneMode out;
  const ItemProto* proto = catalog.FindItem(item_id);
  if (proto == nullptr) return out;
  const uint16_t t = proto->type;
  if (proto->star == 5) {
    if (t >= 57 && t <= 60) {
      out = {1, 10000000, 57, 60};
    } else if (t >= 41 && t <= 44) {
      out = {2, 10000000, 41, 44};
    } else if (t >= 85 && t <= 88) {
      out = {6, 10000000, 85, 88};
    } else if (t >= 81 && t <= 84) {
      out = {5, 10000000, 81, 84};
    }
  } else if (proto->star == 6) {
    if (t >= 57 && t <= 60) {
      out = {3, 50000000, 57, 60};
    } else if (t >= 41 && t <= 44) {
      out = {4, 50000000, 41, 44};
    } else if (t >= 85 && t <= 88) {
      out = {7, 50000000, 85, 88};
    } else if (t >= 81 && t <= 84) {
      out = {8, 50000000, 81, 84};
    }
  }
  return out;
}

// Plan one or more random combine groups of 5 into `plan`. `uids` are item ids
// (categories 2..7) or spirit uids (category 1).
uint8_t PlanRandomCombine(const Catalog& catalog, const Role& role, uint8_t category,
                          const std::vector<uint64_t>& uids,
                          std::mt19937_64& rng, CombinePlan* plan) {
  if (category < 1 || category > 7 || uids.empty() || uids.size() % 5 != 0) {
    return kCombineFailBadTarget;
  }
  const size_t groups = uids.size() / 5;
  std::unordered_map<uint64_t, uint32_t> ger_uses;
  std::unordered_map<uint32_t, uint32_t> item_uses;
  // Hold newly produced units so a batch cannot feed on itself, then merge.
  std::vector<std::pair<uint32_t, uint32_t>> produced_items;
  std::vector<Ger> produced_gers;
  for (size_t g = 0; g < groups; ++g) {
    uint32_t star = 0;
    std::vector<uint32_t> group;
    for (size_t i = 0; i < 5; ++i) {
      const uint64_t uid = uids[g * 5 + i];
      if (category == 1) {
        const Ger* ger = FindGerById(const_cast<Role*>(&role), uid);
        if (ger == nullptr || ++ger_uses[uid] > 1) return kCombineFailNoGer;
        const uint8_t s = ger->star != 0 ? ger->star
                                         : CombineGerStar(catalog, ger->type_id, 0);
        if (star == 0) star = s;
        if (s != star || star < 1 || star > 7) return kCombineFailBadTarget;
      } else {
        if (uid == 0 || uid > 0xFFFFFFFFULL) return kCombineFailBadRequest;
        const uint32_t item_id = static_cast<uint32_t>(uid);
        const ItemProto* proto = catalog.FindItem(item_id);
        if (proto == nullptr ||
            !catalog.ItemInRandomCategory(proto->type, category)) {
          return kCombineFailBadTarget;
        }
        const ItemStack* stack = role.FindItem(item_id);
        const uint32_t available = stack == nullptr ? 0 : stack->count;
        if (++item_uses[item_id] > available) return kCombineFailItemShort;
        if (star == 0) star = proto->star;
        if (proto->star != star || star < 1 || star > 7) return kCombineFailBadTarget;
        group.push_back(item_id);
      }
    }
    const uint8_t input_star = static_cast<uint8_t>(star);
    // xml/item/RandomCombine has legitimate zero-cost Item cells for star 1..4.
    if (!catalog.HasRandomCombineCost(category, input_star)) {
      return kCombineFailBadTarget;
    }
    const uint32_t cost = catalog.RandomCombineCost(category, input_star);
    plan->gold_cost += cost;
    if (plan->gold_cost > static_cast<uint64_t>(std::max<int64_t>(0, role.gold))) {
      return kCombineFailNoCoin;
    }
    // Target star is one above the inputs.
    if (category == 1) {
      const std::vector<uint16_t> candidates =
          catalog.RandomCombineGerCandidates(static_cast<uint8_t>(star + 1));
      if (candidates.empty()) return kCombineFailBadTarget;
      const uint16_t target = candidates[CombinePick(rng, candidates.size())];
      const GerProto* proto = catalog.FindAnyGer(target);
      Ger ger;
      ger.type_id = target;
      ger.star = proto == nullptr ? static_cast<uint8_t>(star + 1) : proto->star;
      ger.level = 1;
      produced_gers.push_back(ger);
      for (size_t i = 0; i < 5; ++i) {
        plan->remove_gers.push_back(uids[g * 5 + i]);
      }
    } else {
      const std::vector<uint32_t> candidates =
          catalog.RandomCombineItemCandidates(category, static_cast<uint8_t>(star + 1));
      if (candidates.empty()) return kCombineFailBadTarget;
      const uint32_t target =
          candidates[CombinePick(rng, candidates.size())];
      produced_items.emplace_back(target, 1);
    }
  }
  for (const auto& [item_id, count] : item_uses) plan->consume_items[item_id] += count;
  for (const auto& item : produced_items) {
    bool found = false;
    for (auto& existing : plan->add_items) {
      if (existing.first == item.first) {
        existing.second += item.second;
        found = true;
        break;
      }
    }
    if (!found) plan->add_items.push_back(item);
  }
  for (const Ger& ger : produced_gers) plan->add_gers.push_back(ger);
  return kCombineFailNone;
}

// 72专场 (PM_RandomComposePlatformEx create72 -> PM_LayerComposePlatform
// platform type 5): three same-star 2转 spirits (wire quality 20) or three
// same-star category items combine into one next-star unit while the spirit
// quality stays 20.  The RandomCombine cost grid is charged for the input star.
uint8_t PlanRandom72(const Catalog& catalog, const Role& role, uint8_t category,
                     const std::vector<uint64_t>& uids, std::mt19937_64& rng,
                     CombinePlan* plan) {
  if (category < 1 || category > 7 || uids.size() != 3) {
    return kCombineFailBadTarget;
  }
  if (category == 1) {
    uint8_t star = 0;
    uint16_t quality = 0;
    std::unordered_set<uint64_t> seen;
    for (uint64_t uid : uids) {
      const Ger* ger = FindGerById(const_cast<Role*>(&role), uid);
      if (ger == nullptr || !seen.insert(uid).second) return kCombineFailBadTarget;
      const GerProto* proto = catalog.FindAnyGer(ger->type_id);
      if (proto == nullptr || proto->star < 1 || proto->star > 7) {
        return kCombineFailBadTarget;
      }
      if (star == 0) {
        star = proto->star;
        quality = ger->star;
      } else if (proto->star != star || ger->star != quality) {
        return kCombineFailBadTarget;
      }
    }
    if (quality != 20 || !catalog.HasRandomCombineCost(category, star)) {
      return kCombineFailBadTarget;
    }
    const uint32_t cost = catalog.RandomCombineCost(category, star);
    if (cost > static_cast<uint64_t>(std::max<int64_t>(0, role.gold))) {
      return kCombineFailNoCoin;
    }
    const std::vector<uint16_t> candidates =
        catalog.RandomCombineGerCandidates(static_cast<uint8_t>(star + 1));
    if (candidates.empty()) return kCombineFailBadTarget;
    const uint16_t target = candidates[CombinePick(rng, candidates.size())];
    plan->gold_cost += cost;
    plan->remove_gers = uids;
    Ger ger;
    ger.type_id = target;
    ger.star = quality;
    ger.level = 1;
    plan->add_gers.push_back(ger);
    return kCombineFailNone;
  }
  uint8_t star = 0;
  std::unordered_map<uint32_t, uint32_t> need;
  for (uint64_t uid : uids) {
    if (uid == 0 || uid > 0xFFFFFFFFULL) return kCombineFailBadRequest;
    const uint32_t item_id = static_cast<uint32_t>(uid);
    const ItemProto* proto = catalog.FindItem(item_id);
    if (proto == nullptr || !catalog.ItemInRandomCategory(proto->type, category)) {
      return kCombineFailBadTarget;
    }
    if (star == 0) {
      star = proto->star;
    } else if (proto->star != star) {
      return kCombineFailBadTarget;
    }
    ++need[item_id];
  }
  if (star < 1 || star > 7 || !catalog.HasRandomCombineCost(category, star)) {
    return kCombineFailBadTarget;
  }
  for (const auto& [item_id, n] : need) {
    const ItemStack* stack = role.FindItem(item_id);
    if (stack == nullptr || stack->count < n) return kCombineFailItemShort;
  }
  const uint32_t cost = catalog.RandomCombineCost(category, star);
  if (cost > static_cast<uint64_t>(std::max<int64_t>(0, role.gold))) {
    return kCombineFailNoCoin;
  }
  const std::vector<uint32_t> candidates =
      catalog.RandomCombineItemCandidates(category, static_cast<uint8_t>(star + 1));
  if (candidates.empty()) return kCombineFailBadTarget;
  plan->gold_cost += cost;
  for (const auto& [item_id, n] : need) plan->consume_items[item_id] += n;
  plan->add_items.emplace_back(candidates[CombinePick(rng, candidates.size())], 1);
  return kCombineFailNone;
}

// Template recipe (kind 1, and kind 2 when param2 names a recipe).
uint8_t PlanCombineRecipe(const Catalog& catalog, const Role& role, uint16_t recipe_id,
                          uint8_t recipe_type, const std::vector<uint64_t>& uids,
                          CombinePlan* plan) {
  const CombineRecipeProto* recipe = catalog.FindCombineRecipe(recipe_id);
  if (recipe == nullptr || recipe->type != recipe_type) return kCombineFailBadTarget;
  if (uids.size() != recipe->materials.size()) return kCombineFailBadTarget;
  std::unordered_map<uint32_t, uint32_t> need;
  for (uint16_t material : recipe->materials) ++need[material];
  std::unordered_map<uint32_t, uint32_t> given;
  for (uint64_t uid : uids) {
    if (uid == 0 || uid > 0xFFFFFFFFULL) return kCombineFailBadTarget;
    ++given[static_cast<uint32_t>(uid)];
  }
  if (given != need) return kCombineFailBadTarget;
  for (const auto& [item_id, count] : need) {
    const ItemStack* stack = role.FindItem(item_id);
    if (stack == nullptr || stack->count < count) return kCombineFailItemShort;
  }
  if (role.gold < static_cast<int64_t>(recipe->coin)) return kCombineFailNoCoin;
  plan->gold_cost += recipe->coin;
  for (const auto& [item_id, count] : need) plan->consume_items[item_id] += count;
  if (recipe->type == 1) {
    const GerProto* proto = catalog.FindGer(recipe->target);
    if (proto == nullptr) return kCombineFailBadTarget;
    Ger ger;
    ger.type_id = recipe->target;
    ger.star = proto->star;
    ger.level = 1;
    plan->add_gers.push_back(ger);
  } else {
    if (catalog.FindItem(recipe->target) == nullptr) return kCombineFailBadTarget;
    plan->add_items.emplace_back(recipe->target, 1);
  }
  return kCombineFailNone;
}

}  // namespace

void World::OnCombineInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // 0x3398 sc_combine_info: no lucky window / stars advertised, so the interface
  // simply shows the normal combine panels.
  out->WriteU32(0);
  out->WriteU16(0);  // empty string: u16 length in SerBuffer::WriteString form
  out->WriteU16(0);  // ger lucky star count
  out->WriteU16(0);  // item lucky star count
}

void World::OnCombineMegaInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // 0x339A sc_combine_mega_info: each row is {u16 megaGerID, 3 x u64, item rows,
  // ger rows}. The 20 description/mega rows carry no item cost, but the client
  // needs the base spirit row so the requirement label and the material picker
  // resolve the right owned spirit (empty ger rows left both showing the first
  // icon's Pikachu). A ger row is {u32 gerTypeID, u32 num, u32 level, u32 quality}.
  const std::vector<CombineMegaProto>& megas = catalog_->combine_megas();
  out->WriteU16(static_cast<uint16_t>(megas.size()));
  for (const CombineMegaProto& mega : megas) {
    out->WriteU16(mega.mega_ger_id);
    out->WriteU64(0);
    out->WriteU64(0);
    out->WriteU64(0);
    out->WriteU16(0);  // item rows
    out->WriteU16(1);  // ger rows
    out->WriteU32(mega.ger_id);
    out->WriteU32(1);
    out->WriteU32(0);
    out->WriteU32(mega.rank);
  }
}

void World::OnCombineDoMega(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint16_t mega_type = 0;
  uint64_t ger_uid = 0;
  if (role == nullptr || !in->ReadU16(&mega_type) || !in->ReadU64(&ger_uid)) {
    out->WriteU8(kCombineFailBadRequest);
    return;
  }
  Ger* ger = FindGerById(role, ger_uid);
  const CombineMegaProto* by_result = catalog_->FindMegaByResult(mega_type);
  const CombineMegaProto* by_base =
      ger == nullptr ? nullptr : catalog_->FindMegaByBase(static_cast<uint16_t>(ger->type_id));
  if (ger == nullptr || by_result == nullptr || by_base == nullptr ||
      by_base->mega_ger_id != mega_type || by_base->ger_id != ger->type_id) {
    out->WriteU8(kCombineFailNoGer);
    return;
  }
  const GerProto* target_proto = catalog_->FindAnyGer(mega_type);
  Ger replacement = *ger;
  replacement.type_id = mega_type;
  if (target_proto != nullptr && target_proto->star != 0) replacement.star = target_proto->star;
  const uint64_t old_uid = ger_uid;
  role->gers.erase(std::remove_if(role->gers.begin(), role->gers.end(),
                                  [old_uid](const Ger& g) {
                                    return static_cast<uint64_t>(g.id) == old_uid;
                                  }),
                   role->gers.end());
  role->gers.push_back(replacement);
  const size_t new_index = role->gers.size() - 1;
  repository_->SaveRole(*role);
  PushGerRemoved(session, old_uid);
  PushGersNew(session, *role, {new_index});
  out->WriteU8(kCombineFailNone);
  std::printf("[world] combine mega role=%lld mega=%u uid=%llu\n",
              static_cast<long long>(role->id), static_cast<unsigned>(mega_type),
              static_cast<unsigned long long>(old_uid));
}

void World::OnCombineDecomposeBirds(SessionState* session, SerBuffer* in,
                                    SerBuffer* out) {
  Role* role = RoleOf(session);
  uint16_t tab_type = 0;
  uint16_t count = 0;
  if (role == nullptr || !in->ReadU16(&tab_type) || !in->ReadU16(&count) ||
      count == 0 || count > kCombineMaxUids) {
    out->WriteU8(kCombineBirdFail);
    return;
  }
  std::vector<uint64_t> uids;
  uids.reserve(count);
  for (uint16_t i = 0; i < count; ++i) {
    uint64_t uid = 0;
    if (!in->ReadU64(&uid)) {
      out->WriteU8(kCombineBirdFail);
      return;
    }
    uids.push_back(uid);
  }
  if (tab_type != kCombineNirvanaBaseTypeId && tab_type != kCombineNirvanaTargetTypeId) {
    out->WriteU8(kCombineBirdFail);
    return;
  }
  // The first int is 47150 (暗金.七夕苍鸾) or 38060 (神宠.浴火凤凰); each
  // selected copy is consumed for one 22057/22058 material.
  const uint32_t reward_item = tab_type == kCombineNirvanaBaseTypeId
                                   ? kCombineNirvanaFragmentItemId
                                   : kCombineNirvanaCompleteItemId;
  std::unordered_set<uint64_t> unique;
  for (uint64_t uid : uids) {
    Ger* ger = FindGerById(role, uid);
    if (ger == nullptr || ger->type_id != tab_type || !unique.insert(uid).second) {
      out->WriteU8(kCombineBirdFail);
      return;
    }
  }
  for (uint64_t uid : uids) {
    role->gers.erase(std::remove_if(role->gers.begin(), role->gers.end(),
                                    [uid](const Ger& g) {
                                      return static_cast<uint64_t>(g.id) == uid;
                                    }),
                     role->gers.end());
  }
  role->AddItem(reward_item, count);
  repository_->SaveRole(*role);
  for (uint64_t uid : uids) PushGerRemoved(session, uid);
  PushBagRefresh(session, /*pre_push=*/false);
  out->WriteU8(kCombineBirdOk);
  out->WriteU16(count);
  std::printf("[world] combine decompose birds role=%lld tab=%u n=%u reward=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(tab_type),
              static_cast<unsigned>(count), static_cast<unsigned>(reward_item));
}

void World::OnCombineEvolution(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  // PM_NirvanaRoleMainLayer::getIsGerEvloutionById treats map *presence* as
  // "already evolved" and blocks decompose on those uids, so only the evolved
  // 38060 rows belong here; listing the base 47150 would lock their decompose.
  std::vector<const Ger*> rows;
  if (role != nullptr) {
    for (const Ger& ger : role->gers) {
      if (ger.type_id == kCombineNirvanaTargetTypeId) rows.push_back(&ger);
    }
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const Ger* ger : rows) {
    out->WriteU64(static_cast<uint64_t>(ger->id));
    out->WriteU16(1);  // evolved marker
  }
  std::printf("[world] combine evolution role=%lld rows=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), rows.size());
}

void World::OnCombineDo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t kind = 0;
  uint16_t param2 = 0;
  uint8_t param3 = 0;
  uint16_t count = 0;
  if (role == nullptr || !in->ReadU8(&kind) || !in->ReadU16(&param2) ||
      !in->ReadU8(&param3) || !in->ReadU16(&count) || count > kCombineMaxUids) {
    out->WriteU8(kCombineFailBadRequest);
    return;
  }
  std::vector<uint64_t> uids;
  uids.reserve(count);
  for (uint16_t i = 0; i < count; ++i) {
    uint64_t uid = 0;
    if (!in->ReadU64(&uid)) {
      out->WriteU8(kCombineFailBadRequest);
      return;
    }
    uids.push_back(uid);
  }
  CombinePlan plan;
  std::mt19937_64 rng(CombineNextSeed(role, ++next_combine_serial_));
  uint8_t status = kCombineFailNone;
  if (kind == 1) {
    status = PlanCombineRecipe(*catalog_, *role, param2, param3, uids, &plan);
  } else if (kind == 2 || kind == 3) {
    if (catalog_->FindCombineRecipe(param2) != nullptr) {
      status = PlanCombineRecipe(*catalog_, *role, param2, param3, uids, &plan);
    } else if (kind == 3) {
      status = PlanRandom72(*catalog_, *role, param3, uids, rng, &plan);
    } else {
      status = PlanRandomCombine(*catalog_, *role, param3, uids, rng, &plan);
    }
  } else if (kind == 4) {
    status = PlanRandomCombine(*catalog_, *role, param3, uids, rng, &plan);
  } else if (kind == 5) {
    // 3-item stone compose: three items from the same star/type family, which
    // may mix type ids inside that family, produce one random next-star item.
    if (uids.size() != 3) {
      status = kCombineFailBadRequest;
    } else {
      std::vector<uint32_t> items;
      for (uint64_t uid : uids) {
        if (uid == 0 || uid > 0xFFFFFFFFULL) {
          status = kCombineFailBadRequest;
          break;
        }
        items.push_back(static_cast<uint32_t>(uid));
      }
      if (status == kCombineFailNone) {
        const StoneMode mode = ResolveStoneMode(*catalog_, items[0]);
        if (mode.mode == 0) {
          status = kCombineFailBadTarget;
        } else {
          std::unordered_map<uint32_t, uint32_t> need;
          for (uint32_t item_id : items) {
            const StoneMode other = ResolveStoneMode(*catalog_, item_id);
            if (other.mode != mode.mode) {
              status = kCombineFailBadTarget;
              break;
            }
            ++need[item_id];
          }
          if (status == kCombineFailNone) {
            for (const auto& [item_id, n] : need) {
              const ItemStack* stack = role->FindItem(item_id);
              if (stack == nullptr || stack->count < n) {
                status = kCombineFailItemShort;
                break;
              }
            }
          }
          if (status == kCombineFailNone) {
            if (role->gold < static_cast<int64_t>(mode.coin_cost)) {
              status = kCombineFailNoCoin;
            } else {
              const ItemProto* first = catalog_->FindItem(items[0]);
              std::vector<uint32_t> candidates;
              if (first != nullptr) {
                const uint8_t target_star = static_cast<uint8_t>(first->star + 1);
                for (uint16_t t = mode.type_lo; t <= mode.type_hi; ++t) {
                  for (uint32_t item_id : catalog_->ItemsOfType(t)) {
                    const ItemProto* proto = catalog_->FindItem(item_id);
                    if (proto != nullptr && proto->star == target_star) {
                      candidates.push_back(item_id);
                    }
                  }
                }
              }
              if (candidates.empty()) {
                status = kCombineFailBadTarget;
              } else {
                const uint32_t target =
                    candidates[CombinePick(rng, candidates.size())];
                plan.gold_cost += mode.coin_cost;
                for (const auto& [item_id, n] : need) plan.consume_items[item_id] += n;
                plan.add_items.emplace_back(target, 1);
              }
            }
          }
        }
      }
    }
  } else if (kind == 6) {
    // Trainer Z equipment level-up (zequip_trainer_compose): aim id in param2.
    const TrainerZEquipComposeProto* recipe = catalog_->FindTrainerZCompose(param2);
    if (recipe == nullptr || uids.size() != recipe->need_num || recipe->coin_id != 20007) {
      status = kCombineFailBadTarget;
    } else {
      for (uint64_t uid : uids) {
        if (ResolvePlaneItemUid(uid) != recipe->need_id) {
          status = kCombineFailBadTarget;
          break;
        }
      }
      if (status == kCombineFailNone) {
        const ItemStack* stack = role->FindItem(recipe->need_id);
        if (stack == nullptr || stack->count < recipe->need_num) {
          status = kCombineFailItemShort;
        } else if (role->gold < static_cast<int64_t>(recipe->coin_num)) {
          status = kCombineFailNoCoin;
        } else if (catalog_->FindItem(recipe->aim_id) == nullptr) {
          status = kCombineFailBadTarget;
        } else {
          plan.gold_cost += recipe->coin_num;
          plan.consume_items[recipe->need_id] += recipe->need_num;
          plan.add_items.emplace_back(recipe->aim_id, 1);
        }
      }
    }
  } else if (kind == 7) {
    // 阵型装备升级 (PM_LayerFormationEquipLevelup): the first uid is the target
    // equipment and the rest are the two materials; the aim id comes from the
    // zequip_trainer_compose row whose need_id matches the target's item id.
    const uint32_t target_item = uids.empty() ? 0 : ResolvePlaneItemUid(uids[0]);
    const TrainerZEquipComposeProto* recipe =
        target_item == 0
            ? nullptr
            : catalog_->FindTrainerZComposeByNeed(static_cast<uint16_t>(target_item));
    if (recipe == nullptr || recipe->coin_id != 20007 ||
        uids.size() != recipe->need_num) {
      status = kCombineFailBadTarget;
    } else {
      for (uint64_t uid : uids) {
        if (ResolvePlaneItemUid(uid) != recipe->need_id) {
          status = kCombineFailBadTarget;
          break;
        }
      }
      if (status == kCombineFailNone) {
        const ItemStack* stack = role->FindItem(recipe->need_id);
        if (stack == nullptr || stack->count < recipe->need_num) {
          status = kCombineFailItemShort;
        } else if (role->gold < static_cast<int64_t>(recipe->coin_num)) {
          status = kCombineFailNoCoin;
        } else if (catalog_->FindItem(recipe->aim_id) == nullptr) {
          status = kCombineFailBadTarget;
        } else {
          plan.gold_cost += recipe->coin_num;
          plan.consume_items[recipe->need_id] += recipe->need_num;
          plan.add_items.emplace_back(recipe->aim_id, 1);
        }
      }
    }
  } else if (kind == 8) {
    // Alpha spirit compose: two spirits -> one supergeneral spirit.
    if (uids.size() != 2 || uids[0] == uids[1]) {
      status = kCombineFailBadRequest;
    } else {
      Ger* g1 = FindGerById(role, uids[0]);
      Ger* g2 = FindGerById(role, uids[1]);
      if (g1 == nullptr || g2 == nullptr) {
        status = kCombineFailNoGer;
      } else {
        const AlphaGerComposeProto* recipe =
            catalog_->FindAlphaGerCompose(static_cast<uint16_t>(g1->type_id),
                                          static_cast<uint16_t>(g2->type_id));
        if (recipe == nullptr) {
          status = kCombineFailBadTarget;
        } else {
          uint16_t item_a = 0;
          uint16_t item_b = 0;
          uint32_t num_a = 0;
          uint32_t num_b = 0;
          if (g1->type_id == recipe->ger1) {
            item_a = recipe->item1_id;
            num_a = recipe->item1_num;
            item_b = recipe->item2_id;
            num_b = recipe->item2_num;
          } else {
            item_a = recipe->item2_id;
            num_a = recipe->item2_num;
            item_b = recipe->item1_id;
            num_b = recipe->item1_num;
          }
          std::unordered_map<uint32_t, uint32_t> need;
          need[item_a] += num_a;
          need[item_b] += num_b;
          for (const auto& [item_id, n] : need) {
            const ItemStack* stack = role->FindItem(item_id);
            if (stack == nullptr || stack->count < n) {
              status = kCombineFailItemShort;
              break;
            }
          }
          if (status == kCombineFailNone) {
            const GerProto* proto = catalog_->FindAnyGer(recipe->target);
            if (proto == nullptr) {
              status = kCombineFailBadTarget;
            } else {
              for (const auto& [item_id, n] : need) plan.consume_items[item_id] += n;
              plan.remove_gers.push_back(uids[0]);
              plan.remove_gers.push_back(uids[1]);
              Ger ger;
              ger.type_id = recipe->target;
              ger.star = proto->star;
              ger.level = 1;
              plan.add_gers.push_back(ger);
            }
          }
        }
      }
    }
  } else if (kind == 9) {
    // 远古涅槃: four 47150 with level gates 0/100/200/300 + 100x 22056.
    if (uids.size() != 4 ||
        catalog_->compose_target_type_id() == 0 ||
        catalog_->compose_use_item_id() == 0 || catalog_->compose_use_item_num() == 0) {
      status = kCombineFailBadRequest;
    } else {
      std::unordered_set<uint64_t> unique;
      std::vector<uint16_t> levels;
      for (uint64_t uid : uids) {
        Ger* ger = FindGerById(role, uid);
        if (ger == nullptr) {
          status = kCombineFailNoGer;
          break;
        }
        if (ger->type_id != kCombineNirvanaBaseTypeId || !unique.insert(uid).second) {
          status = kCombineFailBadTarget;
          break;
        }
        // The client checks compose_ger_need_level1..3 for slots 1..3; slot 0 is
        // the selected base spirit with no gate, so the sorted ladder is 0/100/200/300.
        levels.push_back(ger->level);
      }
      if (status == kCombineFailNone) {
        std::sort(levels.begin(), levels.end());
        const auto& gates = catalog_->compose_ger_need_levels();
        for (size_t i = 0; i < 4; ++i) {
          if (levels[i] < gates[i]) {
            status = kCombineFailBadTarget;
            break;
          }
        }
      }
      if (status == kCombineFailNone) {
        const ItemStack* stack = role->FindItem(catalog_->compose_use_item_id());
        if (stack == nullptr || stack->count < catalog_->compose_use_item_num()) {
          status = kCombineFailItemShort;
        } else {
          const GerProto* proto = catalog_->FindAnyGer(catalog_->compose_target_type_id());
          if (proto == nullptr) {
            status = kCombineFailBadTarget;
          } else {
            plan.consume_items[catalog_->compose_use_item_id()] +=
                catalog_->compose_use_item_num();
            plan.remove_gers.insert(plan.remove_gers.end(), uids.begin(), uids.end());
            Ger ger;
            ger.type_id = catalog_->compose_target_type_id();
            ger.star = proto->star;
            ger.level = 1;
            plan.add_gers.push_back(ger);
          }
        }
      }
    }
  } else {
    status = kCombineFailUnsupported;
  }
  if (status == kCombineFailNone) {
    if (plan.gold_cost > static_cast<uint64_t>(std::max<int64_t>(0, role->gold))) {
      status = kCombineFailNoCoin;
    } else if (plan.diamond_cost > static_cast<uint64_t>(std::max<int64_t>(0, role->diamond))) {
      status = kCombineFailNoDiamond;
    }
  }
  if (status != kCombineFailNone) {
    std::printf("[world] combine fail role=%lld kind=%u p2=%u p3=%u n=%u status=%u\n",
                static_cast<long long>(role->id), static_cast<unsigned>(kind),
                static_cast<unsigned>(param2), static_cast<unsigned>(param3),
                static_cast<unsigned>(count), static_cast<unsigned>(status));
    out->WriteU8(status);
    return;
  }
  role->gold -= static_cast<int64_t>(plan.gold_cost);
  role->diamond -= static_cast<int64_t>(plan.diamond_cost);
  for (const auto& [item_id, n] : plan.consume_items) role->ConsumeItem(item_id, n);
  for (uint64_t uid : plan.remove_gers) {
    role->gers.erase(std::remove_if(role->gers.begin(), role->gers.end(),
                                    [uid](const Ger& g) {
                                      return static_cast<uint64_t>(g.id) == uid;
                                    }),
                     role->gers.end());
  }
  std::vector<size_t> new_ger_indices;
  for (const Ger& ger : plan.add_gers) {
    role->gers.push_back(ger);
    new_ger_indices.push_back(role->gers.size() - 1);
  }
  for (const auto& [item_id, n] : plan.add_items) role->AddItem(item_id, n);
  repository_->SaveRole(*role);
  out->WriteU8(kCombineFailNone);
  for (uint64_t uid : plan.remove_gers) PushGerRemoved(session, uid);
  PushGersNew(session, *role, new_ger_indices);
  if (!plan.remove_gers.empty()) PushGerPosList(session);
  if (!plan.add_gers.empty()) PushCombineGers(session, plan.add_gers);
  if (!plan.add_items.empty()) PushCombineEquips(session, plan.add_items);
  if (!plan.consume_items.empty() || !plan.add_items.empty()) {
    PushBagRefresh(session, /*pre_push=*/false);
  }
  if (plan.gold_cost != 0 || plan.diamond_cost != 0) PushCurrency(session);
  std::printf("[world] combine do role=%lld kind=%u p2=%u p3=%u n=%u gold=%llu "
              "gers+%zu items+%zu\n",
              static_cast<long long>(role->id), static_cast<unsigned>(kind),
              static_cast<unsigned>(param2), static_cast<unsigned>(param3),
              static_cast<unsigned>(count), static_cast<unsigned long long>(plan.gold_cost),
              plan.add_gers.size(), plan.add_items.size());
}

void World::OnGerSell(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kSellMissing);
    return;
  }
  uint16_t count = 0;
  if (!in->ReadU16(&count) || count == 0 || count > kSellMaxUids) {
    out->WriteU8(kSellMissing);
    return;
  }
  struct SoldGer {
    uint64_t uid = 0;
    uint16_t type_id = 0;
    uint32_t price = 0;
  };
  std::vector<SoldGer> sales;
  sales.reserve(count);
  std::unordered_set<uint64_t> seen;
  for (uint16_t i = 0; i < count; ++i) {
    uint64_t uid = 0;
    if (!in->ReadU64(&uid) || uid == 0 ||
        uid > static_cast<uint64_t>(INT64_MAX) || !seen.insert(uid).second) {
      out->WriteU8(kSellMissing);
      return;
    }
    Ger* ger = role->FindGer(static_cast<int64_t>(uid));
    if (ger == nullptr) {
      out->WriteU8(kSellMissing);
      return;
    }
    const uint32_t price = catalog_->GerSalePrice(ger->type_id);
    if (price == 0) {
      out->WriteU8(kSellUnsellable);
      return;
    }
    sales.push_back(SoldGer{uid, static_cast<uint16_t>(ger->type_id), price});
  }
  uint64_t total = 0;
  for (const SoldGer& sale : sales) total += sale.price;
  if (role->gold < 0 ||
      total > static_cast<uint64_t>(INT64_MAX - role->gold)) {
    out->WriteU8(kSellUnsellable);
    return;
  }
  // cs_ger_sell selects each spirit once; aggregate the response by type so
  // the title/detail rows group identical blocks (TK_GerManager::sc_ger_sell
  // formats one `sold <name> x<count>` row per response entry).
  std::vector<std::pair<uint16_t, uint32_t>> rows;
  for (const SoldGer& sale : sales) {
    auto it = std::find_if(rows.begin(), rows.end(),
                           [&sale](const auto& row) {
                             return row.first == sale.type_id;
                           });
    if (it == rows.end()) {
      rows.emplace_back(sale.type_id, 1);
    } else {
      ++it->second;
    }
  }
  for (const SoldGer& sale : sales) {
    role->gers.erase(
        std::remove_if(role->gers.begin(), role->gers.end(),
                       [&sale](const Ger& ger) {
                         return static_cast<uint64_t>(ger.id) == sale.uid;
                       }),
        role->gers.end());
    for (int64_t& slot : role->formation) {
      if (slot == static_cast<int64_t>(sale.uid)) {
        slot = 0;
        role->formation_dirty = true;
      }
    }
    for (int64_t& slot : role->mirage_team) {
      if (slot == static_cast<int64_t>(sale.uid)) {
        slot = 0;
        role->mirage_team_dirty = true;
      }
    }
  }
  bool equips_changed = false;
  for (auto it = role->equips.begin(); it != role->equips.end();) {
    const bool sold = std::any_of(
        sales.begin(), sales.end(), [&it](const SoldGer& sale) {
          return sale.uid == it->second.ger_id;
        });
    if (sold) {
      it = role->equips.erase(it);
      equips_changed = true;
    } else {
      ++it;
    }
  }
  if (equips_changed) role->equips_dirty = true;
  role->gold += static_cast<int64_t>(total);
  repository_->SaveRole(*role);
  for (const SoldGer& sale : sales) PushGerRemoved(session, sale.uid);
  if (equips_changed) PushEquips(session, /*pre_push=*/false);
  PushCurrency(session);
  out->WriteU8(kSellOk);
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const auto& [type_id, sold] : rows) {
    out->WriteU8(2);  // kind 2 = spirit, read by PM_LayerSale::sc_ger_sell
    out->WriteU16(type_id);
    out->WriteU32(sold);
  }
  std::printf("[world] ger sell role=%lld gers=%zu gold=%lld\n",
              static_cast<long long>(role->id), sales.size(),
              static_cast<long long>(role->gold));
}

void World::OnGerMirrorInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  const PendingMirror* pending = nullptr;
  if (role != nullptr) {
    const auto it = pending_mirrors_.find(role->id);
    if (it != pending_mirrors_.end()) pending = &it->second;
  }
  out->WriteU64(pending == nullptr ? 0 : pending->old_uid);
  out->WriteU16(pending == nullptr ? 0 : pending->new_type_id);
  out->WriteU16(static_cast<uint16_t>(kMirrorConvertDiamondCost.size()));
  for (uint32_t cost : kMirrorConvertDiamondCost) out->WriteU32(cost);
}

void World::OnGerMirrorConvert(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint64_t ger_uid = 0;
  if (role == nullptr || !in->ReadU64(&ger_uid)) {
    out->WriteU8(kMirrorConvertInvalidGer);
    return;
  }
  Ger* ger = FindGerById(role, ger_uid);
  if (ger == nullptr) {
    out->WriteU8(kMirrorConvertInvalidGer);
    return;
  }
  // The client mirror picker only lists 2转 spirits: `ger->star` is the
  // wire gerQuallity (1..30), while the 5/6/7-star tier lives on the template
  // (GerTemplete::getGerStar). Keying off ger->star made every real 2转
  // (quality 20) spirit fail here with BadStar and hid the whole list.
  const GerProto* ger_proto = catalog_->FindAnyGer(ger->type_id);
  const uint8_t star = ger_proto == nullptr ? 0 : ger_proto->star;
  if (star < 5 || star > 7) {
    out->WriteU8(kMirrorConvertBadStar);
    return;
  }
  const MirrorRangeProto* range = catalog_->FindMirrorRange(star);
  if (range == nullptr) {
    out->WriteU8(kMirrorConvertNoTarget);
    return;
  }
  std::vector<uint16_t> candidates;
  for (const auto& [type_id, proto] : catalog_->gers()) {
    if (type_id >= range->min_tid && type_id <= range->max_tid && proto.star == star &&
        type_id != ger->type_id) {
      candidates.push_back(static_cast<uint16_t>(type_id));
    }
  }
  std::sort(candidates.begin(), candidates.end());
  if (candidates.empty()) {
    out->WriteU8(kMirrorConvertNoTarget);
    return;
  }
  const uint32_t cost = kMirrorConvertDiamondCost[star - 5];
  if (role->diamond < static_cast<int64_t>(cost)) {
    out->WriteU8(kMirrorConvertNoDiamond);
    return;
  }
  std::mt19937_64 rng(CombineNextSeed(role, ++next_combine_serial_));
  const uint16_t new_type = candidates[CombinePick(rng, candidates.size())];
  PendingMirror pending;
  pending.old_uid = ger_uid;
  pending.old_type_id = static_cast<uint16_t>(ger->type_id);
  pending.new_type_id = new_type;
  pending.star = star;
  pending.cost = cost;
  pending_mirrors_[role->id] = pending;
  out->WriteU8(kMirrorConvertOk);
  out->WriteU16(new_type);
  std::printf("[world] ger mirror convert role=%lld uid=%llu %u->%u star=%u cost=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned long long>(ger_uid),
              static_cast<unsigned>(ger->type_id), static_cast<unsigned>(new_type),
              static_cast<unsigned>(star), static_cast<unsigned>(cost));
}

void World::OnGerMirrorCommit(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t raw_choice = 0;
  if (role == nullptr || !in->ReadU8(&raw_choice)) {
    out->WriteU8(kMirrorCommitFailed);
    return;
  }
  const int8_t choice = static_cast<int8_t>(raw_choice);
  const auto it = pending_mirrors_.find(role->id);
  if (it == pending_mirrors_.end()) {
    out->WriteU8(choice == 2 ? kMirrorCommitAbandoned : kMirrorCommitFailed);
    return;
  }
  if (choice == 2) {
    pending_mirrors_.erase(it);
    out->WriteU8(kMirrorCommitAbandoned);
    return;
  }
  if (choice != 1) {
    out->WriteU8(kMirrorCommitFailed);
    return;
  }
  const PendingMirror pending = it->second;
  Ger* ger = FindGerById(role, pending.old_uid);
  if (ger == nullptr ||
      role->diamond < static_cast<int64_t>(pending.cost)) {
    pending_mirrors_.erase(it);
    out->WriteU8(kMirrorCommitFailed);
    return;
  }
  role->diamond -= static_cast<int64_t>(pending.cost);
  ger->type_id = pending.new_type_id;
  // Mirror changes the form only; keep gerQuallity (2转 = 20) intact so the
  // converted spirit stays eligible for the same 5/6/7-star mirror tier.
  for (size_t i = 0; i < role->gers.size(); ++i) {
    if (static_cast<uint64_t>(role->gers[i].id) == pending.old_uid) {
      repository_->SaveRole(*role);
      PushGersNew(session, *role, {i});
      break;
    }
  }
  pending_mirrors_.erase(it);
  PushCurrency(session);
  out->WriteU8(kMirrorCommitDone);
  std::printf("[world] ger mirror commit role=%lld uid=%llu new=%u cost=%u diamond=%lld\n",
              static_cast<long long>(role->id),
              static_cast<unsigned long long>(pending.old_uid),
              static_cast<unsigned>(pending.new_type_id), static_cast<unsigned>(pending.cost),
              static_cast<long long>(role->diamond));
}

void World::OnNanmOpen(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // TK_EventManager::sc_nanm_open @0x1c693d0 stores:
  //   u8 -> +0x32   u32 -> +0x34   u64 -> +0x40   u16 -> +0x48
  //   u8 -> +0x4a   u16 -> +0x4c   u8 -> +0x4e/+0x38
  //   u32 -> +0x6c  u8 -> +0x70
  // TK_NodeNanMan renders Lv from +0x48, the HP bar from +0x40/+0x4c and the
  // countdown from +0x6c. The old stub wrote 24 zero bytes, which is why the
  // panel showed Lv:0, 0/0 and 00:00:00.
  //
  // State 2 (prepare phase) is what onResetWnd renders into a boss card plus a
  // "距离战斗阶段还剩" countdown (branch at 0x1de8e20); state 3 (fighting) takes
  // 0x1de8380 and would show the challenge panel, but the node only runs
  // onResetWnd once, when the layer is created, so the state has to be the one
  // the panel should render. Both branches build the boss card with
  // TK_GerManager::getGerTempleteByID(nanm+0x34), so +0x34 must stay a real ger
  // type (1 is not in xml/general and crashed at +3864).
  const uint32_t kBossTypeId = nanm_boss_type_;
  const uint64_t max_hp = NanmMaxHp();
  const uint32_t end_time = static_cast<uint32_t>(nanm_end_time_);
  // 勇气鼓舞 is per role, so the panel of one player never shows another's buff.
  const uint16_t role_buff_percent =
      session != nullptr && RoleOf(session) != nullptr ? RoleOf(session)->nanm_buff_percent : 0;
  // The panel renders its phase-dependent layout only once, when the layer is
  // created (TK_NodeNanMan::onResetWnd branches on +0x32 at 0x1de7fa0), so the
  // phase has to be chosen before the client opens it. PKQ_NANM_STATE lets us
  // exercise a phase without changing the code; state 4 (领奖) additionally
  // needs the +0x70 sub-state at 3 to reach its reward UI (0x1de8b8c).
  uint8_t state = 2;
  uint8_t sub_state = 0;
  if (const char* requested = std::getenv("PKQ_NANM_STATE"); requested != nullptr) {
    const int phase = std::atoi(requested);
    if (phase >= 1 && phase <= 4) {
      state = static_cast<uint8_t>(phase);
      if (state == 4) sub_state = 3;
    }
  }
  out->WriteU8(state);                               // phase, see below
  out->WriteU32(kBossTypeId);                        // boss ger type id
  out->WriteU64(max_hp);                             // max HP
  out->WriteU16(nanm_boss_level_);                   // boss level
  // +0x4a is the "already buffed" flag the card renders as 已鼓舞/未鼓舞 (it is
  // the same byte TK_EventManager::sc_nanm_buff sets to 1 on a successful 鼓舞),
  // and +0x4c is the 全体加攻 percent. Sending 0 here is what made a reopened
  // panel show 未鼓舞 even though the buff was still active.
  out->WriteU8(role_buff_percent != 0 ? 1 : 0);
  out->WriteU16(role_buff_percent);
  out->WriteU8(0);                                   // (unnamed)
  out->WriteU32(end_time);                           // countdown end (server clock)
  out->WriteU8(sub_state);                           // +0x70

  // The panel's HP line is "%lld/%lld": left = damage already taken off the
  // pool (+0x50), right = max HP (+0x40, written by sc_nanm_open above).
  // 累计伤害 (+0x58) is rendered once, in onResetWnd, but that happens ~40ms
  // after these frames are dispatched (measured with frida_nanm_hooks), so the
  // values have to be pushed here, with the reply, not at login.
  PushNanmDamageState(session);
  if (session != nullptr && session->role_id != 0) {
    // The 当前排名 line is fed by sc_nanm_cur_info (0x3082):
    // TK_EventManager::sc_nanm_cur_info @0x1c6a180 reads a u16 rank, a
    // ReadString name and a u64 harm, while TK_NodeNanMan's own handler
    // (0x1de6184) reads nothing and only re-formats the label.
    if (Role* role = RoleOf(session); role != nullptr) {
      const auto self = nanm_ranks_.find(session->role_id);
      const uint64_t damage = self == nanm_ranks_.end() ? 0 : self->second.damage;
      // 1 + the number of roles that out-damaged this one. Ties share a rank.
      uint16_t rank = 1;
      for (const auto& [id, entry] : nanm_ranks_) {
        if (id != session->role_id && entry.damage > damage) ++rank;
      }
      SerBuffer info;
      info.WriteU16(rank);
      QueuePush(session->id, kScNanmRankSync, info.raw());
    }
  }
  // PROBE: TK_LayerRewardMore is a global popup, so a 0x30A5 frame pushed right
  // after the panel opens should show the 获得奖励 dialog even though the panel
  // itself is torn down by the client a moment later. Kept behind an env var
  // because it hands out a reward the caller did not earn.
  if (std::getenv("PKQ_NANM_REWARD_DEMO") != nullptr) {
    SerBuffer demo;
    demo.WriteU8(1);                            // status 1: success
    demo.WriteU16(1);                           // one icon
    demo.WriteU8(1);                            // type 1: 金币 (id 20007)
    demo.WriteU32(static_cast<uint32_t>(nanm_reward_gold_));
    QueuePush(session->id, kScNanmGetReward, demo.raw());
  }
}

void World::OnNanmFight(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // TK_NodeNanMan::sc_nanm_fight switches on the first byte (1..6). Case 1 is
  // the win path and then calls TK_NetStructFight::sc_fight_request. structDatas
  // starts with a u16 subtype: 1 logs "only one fighter" and still parses the
  // fighter list, while 0 skips it and reads a u32 actionCount. Both must be
  // zero for the empty-battle path; otherwise the action loop hits
  // p_actionComplete with a null action and crashes.
  if (std::getenv("PKQ_NANM_SAFE_FIGHT") != nullptr) {
    // Older clients (fix20) crash in PM_LayerAllResult::showHarm2 on this win
    // payload because the enemy p_fighter array is empty. fix26 patches that
    // function to a no-op; set PKQ_NANM_SAFE_FIGHT=1 when running fix20.
    for (int i = 0; i < 15; ++i) out->WriteU8(0);
    return;
  }
  // World-boss battle result, fully mapped against the client:
  //
  // TK_NetStructFight::structDatas reads
  //   u16 count, count * p_fighter, u32 actionCount, u8 win
  // and stores the trailing byte at sc_fight+0x19. TK_SceneGame::delayOver
  // reads that byte as `win` and hands it to PM_LayerAllResult::createHulao
  // as the third argument (0 -> "lose" animation, 1 -> "win"). The old payload
  // had no such byte, so the off-by-one read took the high byte of the next u32
  // and the result screen always played "失败获得勇气值".
  //
  // p_fighter layout (0x60 bytes):
  //   u64 uid, u16 type, u8 slot, u64 hp, u64 max_hp, u64 attack, u64 speed,
  //   u16 pos, u16 pos2, u8 camp, u8, u8, u32 harm, u64 extra.
  // `slot` decides the container in TK_SceneGame::loadArmy: <= 0 builds the
  // wild/monster node at index |slot|-1, 1..10 builds a player node, > 10 builds
  // an enemy-grid node. Sending the same slot for both sides left the enemy
  // side empty and the battle ended without a real opponent.
  //
  // The "造成伤害" number is NOT one of the three trailing u32: loadArmy sums
  // every monster's hp (the boss starts at the season pool) into scene+0x5a0,
  // onMainOver subtracts the HP left on the grid node after the replayed hurt
  // actions, and delayOver passes the remainder to createHulao as its `long`
  // argument. WriteStructDatas scales the logged hits to damage_dealt so the
  // two stay equal without the old phantom unit.
  // Damage comes from the deterministic battle engine instead of a magic number:
  // the role's first spirit fights the boss at nanm_boss_level_ and the sum of the
  // player's hits is what the result screen shows and what the leaderboard
  // accumulates. Both actors come from xml/general (MakeActor), so the fight
  // frame carries the stats the tables actually give at that level and the boss
  // pool is the same NanmMaxHp() the panel bar shows.
  const uint64_t pool = NanmMaxHp();
  // HP the pool still had before this challenge. The per-challenge reward stops
  // once the pool is empty, so one season cannot pay more than
  // pool / kNanmGoldPerDamage.
  const uint64_t dealt_before = NanmTakenDamage();
  BattleActor player;
  BattleActor boss;
  BattleTeam player_team;
  BattleTeam enemy_team;
  bool team_battle = false;
  uint64_t reward_gold = 0;
  uint32_t damage_dealt = 0;
  BattleResult battle;
  if (Role* role = RoleOf(session); role != nullptr && !role->gers.empty()) {
    const Ger* fielded = FirstFieldedGer(*role);
    const GerProto* proto =
        fielded == nullptr ? nullptr : catalog_->FindGer(fielded->type_id);
    const GerProto* boss_proto = catalog_->FindGer(nanm_boss_type_);
    if (proto != nullptr && boss_proto != nullptr) {
      player = MakePlayerActor(*catalog_, *role, *proto, fielded->level,
                               fielded->intelligence_lv);
      boss = MakeActor(*boss_proto, nanm_boss_level_);
      player_team = MakePlayerTeam(*catalog_, *role);
      enemy_team = MakeEnemyTeam(boss);
      team_battle = UseTeamBattle(player_team, enemy_team);
      const uint64_t seed = (static_cast<uint64_t>(role->id) << 32) ^ (++nanm_fights_);
      if (team_battle) {
        battle = ResolveTeamBattle(player_team, enemy_team, seed, 0, 0,
                                   &skill_catalog_);
      } else {
        battle = ResolveBattle(player, boss, seed, 0, 0);
      }
      uint64_t total = 0;
      for (const BattleLogEntry& entry : battle.log) {
        if (entry.actor == 0) total += entry.damage;
      }
      // 勇气鼓舞 (kCmdNanmBuff) adds its percent on top of what the engine rolled,
      // so the panel's 全体加攻+X% is not a label that lies: the settlement, the
      // leaderboard and the gold all grow with it.
      total = total * (100 + role->nanm_buff_percent) / 100;
      damage_dealt = static_cast<uint32_t>(std::min<uint64_t>(total, pool));
      // Same rate the panel advertises on the result screen (see the trailing
      // WriteU32 calls below): kNanmGoldPerDamage damage per gold.
      const uint64_t room = pool > dealt_before ? pool - dealt_before : 0;
      reward_gold = std::min<uint64_t>(damage_dealt, room) / kNanmGoldPerDamage;
      if (reward_gold != 0) {
        role->gold += static_cast<int64_t>(reward_gold);
        repository_->SaveRole(*role);
        PushCurrency(session);
      }
    }
  }
  if (damage_dealt == 0) damage_dealt = 1;  // the boss has to take something
  // Fall back to the table-less defaults of MakeEnemy so the frame is still
  // well formed when the role or the boss row is missing.
  if (player.max_hp == 0) player = MakeEnemy(*catalog_, kNanmBossTypeId, 1);
  if (boss.max_hp == 0) boss = MakeEnemy(*catalog_, nanm_boss_type_, nanm_boss_level_);
  out->WriteU8(1);        // result: 1 = win
  out->WriteU16(0);       // sc_nanm_fight prefix
  // structDatas: the player and the 馆长/boss, with real actions and damage
  // columns (see WriteStructDatas).
  if (team_battle) {
    WriteTeamStructDatas(out, player_team, enemy_team, battle);
  } else {
    WriteStructDatas(out, player, boss, battle, damage_dealt, pool, true);
  }
  // After structDatas, sc_nanm_fight reads three more u32. The first one lands
  // in TK_NodeNanMan+0x64; the other two reach TK_SceneGame::setReward and
  // become initHulao's first two arguments, i.e. the counts of the two reward
  // icons it always builds (TK_NodeItem 20007 金币 and 20006 徽章, see
  // 0x1361350/0x13613e8). +0x64 is the "boss is dead" flag: onResetWnd
  // (0x1de88a8) shows m_pNodeDie (+0x220) and hides m_pNodeLife (+0x218) when it
  // is > 0, and onAutoBattleClick (0x1de7298) refuses to fight when it is
  // non-zero. 0 therefore means "boss alive", which is the state this MVP keeps
  // for the whole season. The badge icon stays at 0: the role has no 徽章
  // currency yet (PushCurrency always sends 0), so claiming otherwise on the
  // result screen would be a lie.
  out->WriteU32(0);                    // TK_NodeNanMan+0x64: boss alive
  out->WriteU32(static_cast<uint32_t>(reward_gold));  // 金币 actually paid
  out->WriteU32(0);                    // 徽章 actually paid

  // The next cs_nanm_open (the client sends one right after a fight) reports this
  // running total back to the panel, see OnNanmOpen.
  if (session != nullptr && session->role_id != 0) {
    NanmRankEntry& entry = nanm_ranks_[session->role_id];
    if (Role* role = RoleOf(session); role != nullptr) {
      entry.name = role->name;
      // Daily conditions 3004 (12:30-13:30) / 3003 (20:00-21:00): one challenge
      // made inside a window bumps that window's role_daily counter, which is
      // what the task row reads back (kTaskConditionNanmNoon/Night). Save it
      // here because a spent boss pool pays 0 gold and skips the SaveRole above.
      const int64_t now = static_cast<int64_t>(std::time(nullptr));
      const uint32_t minute = LocalMinuteOfDay(now);
      const uint32_t today = LocalDay(now);
      if (InWindow(kNanmNoonWindow, minute)) {
        role->AddDailyCounter(today, kDailyNanmNoon, 1);
        repository_->SaveRole(*role);
        std::printf("[world] nanm noon-window challenge role=%lld day=%u minute=%u\n",
                    static_cast<long long>(role->id), today, minute);
        PushTaskChange(session, {kTaskConditionNanmNoon}, /*boxes=*/false);
      } else if (InWindow(kNanmNightWindow, minute)) {
        role->AddDailyCounter(today, kDailyNanmNight, 1);
        repository_->SaveRole(*role);
        std::printf("[world] nanm night-window challenge role=%lld day=%u minute=%u\n",
                    static_cast<long long>(role->id), today, minute);
        PushTaskChange(session, {kTaskConditionNanmNight}, /*boxes=*/false);
      }
    }
    entry.damage += damage_dealt;
    nanm_last_hitter_ = session->role_id;
    SaveNanmEntry(session->role_id);
    SaveNanmSeason();
    // Damage changed the season ranking and maybe today's window counter, so
    // re-evaluate 2202/2203 (both, because a rank change matters to whichever
    // window was already fought today).
    PushAchievementChange(
        session,
        {kTaskConditionNanmNoonRank, kTaskConditionNanmNightRank});
  }
}

void World::OnNanmLastInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  (void)out;
  // The 战报 button sends cs_nanm_last_info (0x307B) and expects one of two
  // frames back, not request+1. Both create the report node
  // (TK_NodeHuLaoPreReport::create(2, true) in TK_NodeNanMan::sc_nanm_last_info_*
  // at 0x1de70d0/0x1de7114), but only 0x307D also fills TK_EventLastReport,
  // which is what the panel renders; 0x307C means "no record".
  //
  // TK_EventManager::sc_nanm_last_info_win @0x1c69cd0 reads:
  //   u16 -> setBossLevel   u32 -> setGerTypeID   u64 -> setBossMaxHp
  //   u16 count, then count * { ReadString name, u64 -> TK_EventHarm::setHarm }
  //     (the list is getHuaInfoList(), rendered as 累计伤害 + percent of max HP)
  //   u16 count, then count * { ReadString name }        (getLuckyRoleList())
  //   u32 -> setInterValSec
  //
  // Cell mapping, verified on the device with a three-row probe
  // (PKQ_NANM_REPORT_DEMO): the first harm row lands on 最后一击 and every
  // following row fills 贡献第一, 贡献第二, ... in the order sent. The client
  // neither sorts nor deduplicates, so the frame has to carry the order.
  if (session == nullptr || session->role_id == 0) return;
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  const auto self = nanm_ranks_.find(session->role_id);
  const uint64_t damage = self == nanm_ranks_.end() ? 0 : self->second.damage;
  SerBuffer report;
  if (damage == 0) {
    // Nothing fought yet: the panel shows 暂无战报 instead of an empty ranking.
    QueuePush(session->id, kScNanmLastInfoIgnore, report.raw());
    return;
  }
  // 最后一击 is the role that fought most recently; the battle model has no
  // killing-blow state, so "the last one to attack" is the honest stand-in.
  const int64_t last_hitter = nanm_last_hitter_ != 0 ? nanm_last_hitter_ : session->role_id;
  // Resolve the entry once: nanm_ranks_[...] would silently insert an empty row
  // for a role whose season has already been rolled over.
  const auto last_it = nanm_ranks_.find(last_hitter);
  const NanmRankEntry* last_entry =
      last_it == nanm_ranks_.end() || last_it->second.damage == 0 ? nullptr : &last_it->second;
  // Contribution ranking: damage descending, name ascending so equal damage
  // still renders deterministically.
  std::vector<const NanmRankEntry*> ranked;
  ranked.reserve(nanm_ranks_.size());
  for (const auto& [id, entry] : nanm_ranks_) {
    if (entry.damage > 0) ranked.push_back(&entry);
  }
  std::sort(ranked.begin(), ranked.end(),
            [](const NanmRankEntry* lhs, const NanmRankEntry* rhs) {
              if (lhs->damage != rhs->damage) return lhs->damage > rhs->damage;
              return lhs->name < rhs->name;
            });
  constexpr size_t kContributionCells = 10;  // 贡献第一..贡献第十
  std::vector<const NanmRankEntry*> rows;
  rows.reserve(1 + kContributionCells);
  if (last_entry != nullptr) rows.push_back(last_entry);
  size_t contribution_rows = 0;
  for (const NanmRankEntry* entry : ranked) {
    if (contribution_rows == kContributionCells) break;
    // The last hitter already owns the first cell; skipping it here keeps the
    // ranking free of a duplicate row.
    if (entry == last_entry) continue;
    rows.push_back(entry);
    ++contribution_rows;
  }
  report.WriteU16(nanm_boss_level_);
  report.WriteU32(nanm_boss_type_);
  report.WriteU64(NanmMaxHp());
  // PKQ_NANM_REPORT_DEMO exists to map the report cells: with a single real
  // role every row but 最后一击 stays empty, so the layout probe has to invent
  // rows. The names and harms are chosen so order and sorting both show up:
  // order-preserving renders this role/AAA/ZZZ, harm-sorted renders AAA first.
  if (std::getenv("PKQ_NANM_REPORT_DEMO") != nullptr) {
    struct DemoRow {
      const char* name;
      uint64_t harm;
    };
    constexpr DemoRow kRows[] = {
        {nullptr, 123456},  // placeholder for the real role, filled below
        {"AAA", 654321},
        {"ZZZ", 1},
    };
    constexpr uint16_t kRowCount = sizeof(kRows) / sizeof(kRows[0]);
    report.WriteU16(kRowCount);
    for (uint16_t i = 0; i < kRowCount; ++i) {
      report.WriteString(i == 0 ? role->name : kRows[i].name);
      report.WriteU64(i == 0 ? damage : kRows[i].harm);
    }
    report.WriteU16(1);  // one lucky role, to see whether it lands on 幸运奖
    report.WriteString("LUCKY1");
    report.WriteU32(nanm_duration_);
    QueuePush(session->id, kScNanmLastInfoWin, report.raw());
    return;
  }
  report.WriteU16(static_cast<uint16_t>(rows.size()));
  for (const NanmRankEntry* entry : rows) {
    report.WriteString(entry->name);
    report.WriteU64(entry->damage);
  }
  // 幸运奖 is a draw among the participants that miss the contribution list.
  // Deterministic pick (role id order) until the season has a real lottery.
  std::vector<int64_t> lucky_ids;
  for (const auto& [id, entry] : nanm_ranks_) {
    if (entry.damage == 0) continue;
    const bool in_rows = std::any_of(rows.begin(), rows.end(), [&entry](const NanmRankEntry* r) {
      return r == &entry;
    });
    if (!in_rows) lucky_ids.push_back(id);
  }
  std::sort(lucky_ids.begin(), lucky_ids.end());
  constexpr size_t kLuckyCells = 10;
  if (lucky_ids.size() > kLuckyCells) lucky_ids.resize(kLuckyCells);
  report.WriteU16(static_cast<uint16_t>(lucky_ids.size()));
  for (const int64_t id : lucky_ids) {
    report.WriteString(nanm_ranks_[id].name);
  }
  report.WriteU32(nanm_duration_);
  QueuePush(session->id, kScNanmLastInfoWin, report.raw());
}

void World::OnNanmGetReward(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // The 领取 button (TK_NodeNanMan::OnGetRewardClick @0x1de3628) sends
  // cs_nanm_get_reward (0x30A4) with no payload and waits for 0x30A5, which it
  // stores at SocketRequest+0x20 before sending.
  //
  // TK_NodeNanMan::onServerMsgRecv dispatches through the jump table at
  // 0x23fbf44 (index = cmd - 0x3072, 0x34 entries); 0x30A5 lands on 0x1de9a88,
  // which reads a single u8 status:
  //   1 -> success, then a u16 count of reward-icon records
  //   2 -> same, but shows text 60000064 first
  //   3 / 4 / 5 -> texts 60000065 / 66 / 67
  // A count of 0 still pops TK_LayerRewardMore, so the caller sees a 获得奖励
  // dialog; the per-record layout (u8 + five u32) is not reproduced yet, so the
  // dialog lists no icons.
  // A count of 0 still pops TK_LayerRewardMore, and a record is a u8 type
  // followed by a type-specific body: type 1 is the 金币 icon, which forces id
  // 20007 into the icon (0x1de9f00 strh) and reads a single u32 amount into
  // +0x20. 3..7 are other icon kinds with their own bodies.
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  NanmRankEntry& entry = nanm_ranks_[session->role_id];
  if (entry.name.empty()) entry.name = role->name;
  const bool granted = !entry.claimed;
  if (granted) {
    entry.claimed = true;
    SaveNanmEntry(session->role_id);
    role->gold += nanm_reward_gold_;
    repository_->SaveRole(*role);
    PushCurrency(session);
    std::printf("[world] role %lld claimed the world-boss reward (+%lld gold)\n",
                static_cast<long long>(role->id),
                static_cast<long long>(nanm_reward_gold_));
  }
  out->WriteU8(1);                    // success
  out->WriteU16(granted ? 1 : 0);     // one reward icon, none on a repeat claim
  if (granted) {
    out->WriteU8(1);                  // type 1: 金币 (id 20007)
    out->WriteU32(static_cast<uint32_t>(nanm_reward_gold_));
  }
}

void World::OnBattleElite(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  const Role* role = RoleOf(session);
  // cs_battle_elite (0x27FE) has an empty body. Reply 0x2800
  // (PM_AbsolvedInterface::sc_battle_elite @0x118a894): u16 n, then n x
  // PM_EliteInfo {u16 chapterID, u16 dungeonID, u8 rank, PM_RewardInfo}. The
  // setters @0x1187564/0x1187574/0x1187584 fix the field order and `rank` is the
  // cleared star count (0 = not cleared yet).
  const std::vector<SpecialDungeonProto>& dungeons = catalog_->special_dungeons();
  out->WriteU16(static_cast<uint16_t>(dungeons.size()));
  for (const SpecialDungeonProto& dungeon : dungeons) {
    out->WriteU16(static_cast<uint16_t>(dungeon.belong_chapter_id));
    out->WriteU16(static_cast<uint16_t>(dungeon.id));
    out->WriteU8(role == nullptr ? 0 : role->DungeonStars(dungeon.id));
    WriteSpecialRewardInfo(out, dungeon);
  }
}

void World::OnBattleEliteGet(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  uint16_t dungeon_id = 0;
  // cs_battle_elite_get (0x2801) is {u16 dungeonId}; reply 0x2802
  // (PM_AbsolvedInterface::sc_battle_elite_get @0x1188b14) reads u8 status,
  // u16 echo and one PM_RewardInfo (nothing else). Status 0 is the success path.
  const SpecialDungeonProto* dungeon =
      in->ReadU16(&dungeon_id) ? catalog_->FindSpecialDungeon(dungeon_id) : nullptr;
  if (dungeon == nullptr) {
    out->WriteU8(1);
    return;
  }
  out->WriteU8(0);
  out->WriteU16(dungeon_id);
  WriteSpecialRewardInfo(out, *dungeon);
}

void World::OnBattleEliteRefresh(SessionState* session, SerBuffer* in, SerBuffer* out) {
  const Role* role = RoleOf(session);
  uint16_t dungeon_id = 0;
  // cs_battle_elite_refresh (0x2803) is {u16 dungeonId}; reply 0x2804
  // (PM_AbsolvedInterface::sc_battle_elite_refresh @0x118aa68) reads u8 status,
  // and on status 0 a u16 echo plus the dungeon's new u8 rank. What a refresh is
  // supposed to reroll is not in the tables (the click handler
  // PM_LayerDoungenDetail_Essence::onRefreshClick @0x147987c just sends the id
  // with no local price check), so this stays idempotent and reports the rank.
  const SpecialDungeonProto* dungeon =
      in->ReadU16(&dungeon_id) ? catalog_->FindSpecialDungeon(dungeon_id) : nullptr;
  if (dungeon == nullptr) {
    out->WriteU8(1);
    return;
  }
  out->WriteU8(0);
  out->WriteU16(dungeon_id);
  out->WriteU8(role == nullptr ? 0 : role->DungeonStars(dungeon_id));
}

void World::OnBattleDungeonRaids(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint16_t dungeon_id = 0;
  // cs_battle_dungeon_raids (0x27E6) is {u16 dungeonId}. Reply 0x27E7
  // (PM_LayerDungeonUnit::sc_battle_dungeon_raids @0x149b568): u8 status; on 1 a
  // u8 attempt decrement (the client subtracts it from leftTime and restTimes,
  // not energy), u16 n and n p_reward blocks (PM_LayerDungeonUnit::onSetReward
  // @0x149b2dc reads u32 exp, u32 coin, u16 n1 + n1 x {u8, u32, u8}, u32
  // reputation, u16 n2 + n2 x pItemView, u16 n3 + n3 x p_ger_view, u32 trailer).
  // Status 2..7 are the texts 体力不足 / 冒险次数不足 / 该关卡没完成3星通过 /
  // 该关卡未解锁 / vip等级不足 / 等级不足.
  if (role == nullptr || !in->ReadU16(&dungeon_id)) {
    out->WriteU8(kRaidStatusLocked);
    return;
  }
  const DungeonProto* dungeon = catalog_->FindDungeon(dungeon_id);
  const SpecialDungeonProto* special =
      dungeon == nullptr ? catalog_->FindSpecialDungeon(dungeon_id) : nullptr;
  if (dungeon == nullptr && special == nullptr) {
    out->WriteU8(kRaidStatusLocked);
    return;
  }
  const uint32_t energy_cost = dungeon != nullptr ? dungeon->energy_cost : special->energy_cost;
  const uint16_t max_times = dungeon != nullptr ? dungeon->max_times : special->max_times;
  const uint32_t reward_exp = dungeon != nullptr ? dungeon->reward_exp : special->reward_exp;
  const uint32_t reward_gold = dungeon != nullptr ? dungeon->reward_gold : special->reward_gold;
  // Sweeping only unlocks on a three-star clear, and only for dungeons the chain
  // has already opened.
  if (role->DungeonStars(dungeon_id) < 3) {
    out->WriteU8(kRaidStatusNotPerfect);
    return;
  }
  if (dungeon != nullptr && !DungeonUnlocked(role, *dungeon)) {
    out->WriteU8(kRaidStatusLocked);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  if (max_times != 0 && role->DungeonUsed(dungeon_id, today) >= max_times) {
    out->WriteU8(kRaidStatusNoTimes);
    return;
  }
  RegenerateEnergy(role, now);
  if (role->energy < energy_cost) {
    out->WriteU8(kRaidStatusNoEnergy);
    return;
  }
  role->energy = static_cast<uint16_t>(role->energy - energy_cost);
  role->ConsumeDungeonAttempt(dungeon_id, max_times, today);
  role->gold += reward_gold;
  role->AddExp(reward_exp, &ExpToNext);
  if (!role->gers.empty()) role->AddGerExp(role->gers.front().id, reward_exp, &ExpToNext);
  repository_->SaveRole(*role);
  PushAchievementChange(session,
                        {kTaskConditionLevel, kTaskConditionFightPower});

  out->WriteU8(kRaidStatusOk);
  out->WriteU8(1);  // one daily attempt was spent (leftTime/restTimes decrement)
  out->WriteU16(1);  // one reward block per sweep
  // p_reward: exp, coin, no spirit exp rows, no reputation, no item rows, no
  // ger rows, trailer. The third list count is required before the trailer.
  out->WriteU32(reward_exp);
  out->WriteU32(reward_gold);
  out->WriteU16(0);  // spirit exp rows
  out->WriteU32(0);  // reputation
  out->WriteU16(0);  // item rows
  out->WriteU16(0);  // ger rows
  out->WriteU32(0);  // trailer
  PushCurrency(session, /*pre_push=*/true);  // the sweep paid gold
  PushEnergy(session, /*pre_push=*/true);    // and cost energy
  std::printf("[world] raid role=%lld dungeon=%u energy=%u exp=%u gold=%u\n",
              static_cast<long long>(role->id), dungeon_id, energy_cost, reward_exp,
              reward_gold);
}

bool World::DojangFeatureOpen(const Role* role) const {
  // xml/dojangchapter's root `unlockchapterid` (1006) is the only machine-readable
  // gate in the table: it names the normal chapter that has to be fully cleared
  // before the first 道馆 opens. The per-row `lockdesc` strings describe a later,
  // per-chapter gate (第15/20/25/…章) that has no numeric column, so they stay a
  // display text for locked cards; the chapter chain is the dojang itself (see
  // OnDojangInfo).
  const uint32_t gate = catalog_->dojang_unlock_chapter();
  if (gate == 0) return true;
  const StageProto* chapter = catalog_->FindStage(gate);
  if (chapter == nullptr) return false;
  return ChapterCompleted(role, *catalog_, *chapter);
}

uint8_t World::DojangChapterState(const Role* role, uint32_t chapter_id) const {
  // The chain walks the table in row order: the first chapter needs the feature
  // gate, every later one needs its predecessor beaten. Beating a chapter never
  // closes the ones behind it, so the walk only ever opens forward.
  //
  // Chapters 11-16 are the second story block: their `lockdesc` says
  // 通关转生后普通副本第N章解锁, and this server has only one chapter set, so the
  // stand-in for "the post-转生 story" is the 转生 rank itself. Before the first
  // 转生 they stay locked even when chapter 10 has been beaten (M19.md §3).
  const uint32_t gate_rank = role == nullptr ? 0 : role->role_rank;
  bool open = DojangFeatureOpen(role);
  for (const DojangChapterProto& chapter : catalog_->dojang_chapters()) {
    const bool passed = role != nullptr && role->DojangCleared(chapter.id);
    const bool rank_ok = chapter.id < kDojangFirstTransmigrationChapter || gate_rank > 0;
    if (chapter.id == chapter_id) {
      if (passed) return kDojangStatePassed;
      return (open && rank_ok) ? kDojangStateOpen : kDojangStateLocked;
    }
    open = passed;
  }
  return 0;
}

BattleActor World::DojangBossActor(const DojangChapterProto& chapter, uint16_t level) const {
  const uint32_t type_id =
      chapter.boss_type_id != 0 ? chapter.boss_type_id : kDojangBossFallbackTypeId;
  BattleActor boss = MakeEnemy(*catalog_, type_id, level);
  boss.max_hp = std::max<uint32_t>(1, boss.max_hp / kDojangBossWeakening);
  boss.hp = boss.max_hp;
  boss.attack = std::max<uint32_t>(1, boss.attack / kDojangBossWeakening);
  return boss;
}

void World::OnRoleGetGuideState(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_role_get_guide_state carries no parameters
  // sc_role_get_guide_state @0x1e89a38 reads exactly one u16 (no status byte):
  // it lands in TK_TutorialManager+0x28 and initData() decides where to resume.
  const Role* role = RoleOf(session);
  out->WriteU16(role == nullptr ? 0 : role->guide_state);
}

void World::OnRoleLogGuideState(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)out;  // the client expects no reply for this command (see ShouldAnswer)
  Role* role = RoleOf(session);
  uint16_t state = 0;
  // cs_role_log_guide_state (0x2798) is {u16} (TK_TutorialManager::
  // cs_role_log_guide_state @0x1e857fc writes one UINT16). The value is opaque
  // to the server - the client sends 189 once the player skips the guide - so it
  // is stored verbatim and handed back by OnRoleGetGuideState on the next login.
  if (role == nullptr || !in->ReadU16(&state)) return;
  if (role->guide_state == state) return;
  role->guide_state = state;
  repository_->SaveRole(*role);
  std::printf("[world] guide state role=%lld = %u\n", static_cast<long long>(role->id),
              state);
}

void World::OnRoleSetGuideState(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint16_t state = 0;
  if (role == nullptr || !in->ReadU16(&state)) {
    out->WriteU8(0);
    return;
  }
  if (role->guide_state != state) {
    role->guide_state = state;
    repository_->SaveRole(*role);
    std::printf("[world] guide state role=%lld set to %u\n",
                static_cast<long long>(role->id), state);
  }
  out->WriteU8(1);  // 0x27AC: sc_role_set_guide_state only logs when != 1
}

std::vector<uint8_t> World::PvpListBody(const Role& role) {
  // TK_DataPVPManager::sc_pvp_get_list @0x1c764dc reads, in this order:
  //   u16 当前排名, u16 count,
  //   count x {u32 roleID, u8 isMale, u16 level, u8 title, string name,
  //            u128 fightPower (high 64 first), u16 rank, u32 head, u8 vip},
  //   u16 历史最高  (read even when count == 0).
  // The client clears TK_DataPVPManager+0x20 (its CCArray of TK_DataPVPRank)
  // before parsing, then appends one extra record built from local data when
  // the rank is 11 or above 15, so the list only ever needs the opponents.
  const uint16_t rank = role.pvp_rank;
  SerBuffer out;
  out.WriteU16(rank);

  // What used to be a purely fabricated ladder is now a real one: every other
  // persisted role (an account the server has seen, online or not) is a possible
  // opponent and takes the row with its own name, level and rank. The order is
  // "rows the client will let you click first, then the closest ranks", because
  // the panel shows exactly five and a rival it greys out is worth less than one
  // it does not. Rows whose id would collide with a fabricated one are dropped.
  std::vector<Repository::ArenaRival> rivals = repository_->LoadArenaRivals(role.id);
  // Online roles go first: in a database with several roles tied on the same
  // ladder place, sorting only by role id would always show the oldest five and
  // make newer accounts mutually invisible. Two live clients then always see
  // each other before offline rows and the fabricated ladder. Offline rows keep
  // the canFight/closest-rank/role-id order.
  std::unordered_set<int64_t> online;
  for (const auto& [session_id, session] : sessions_) {
    (void)session_id;
    if (session.LoggedIn()) online.insert(session.role_id);
  }
  std::stable_sort(rivals.begin(), rivals.end(),
                   [rank, &online](const Repository::ArenaRival& a,
                                   const Repository::ArenaRival& b) {
                     const bool a_online = online.count(a.role_id) != 0;
                     const bool b_online = online.count(b.role_id) != 0;
                     if (a_online != b_online) return a_online;
                     const bool a_ok = ArenaClientCanFight(rank, a.pvp_rank);
                     const bool b_ok = ArenaClientCanFight(rank, b.pvp_rank);
                     if (a_ok != b_ok) return a_ok;
                     const int a_gap = std::abs(static_cast<int>(a.pvp_rank) - rank);
                     const int b_gap = std::abs(static_cast<int>(b.pvp_rank) - rank);
                     if (a_gap != b_gap) return a_gap < b_gap;
                     return a.role_id < b.role_id;
                   });

  struct Row {
    uint32_t role_id = 0;
    uint8_t is_male = 1;
    uint16_t level = 1;
    std::string name;
    uint64_t power = 0;
    uint16_t rank = 0;
  };
  std::vector<Row> rows;
  for (const Repository::ArenaRival& rival : rivals) {
    if (rows.size() >= kArenaOpponentCount) break;
    if (rival.role_id <= 0 || rival.role_id > 0xFFFFFFFF) continue;
    const auto id = static_cast<uint32_t>(rival.role_id);
    if (id >= kArenaSyntheticIdBase) continue;
    Row row;
    row.role_id = id;
    // The role row has no sex/avatar column, so a real rival draws the client's
    // default trainer (head 0), exactly like the 公会 member rows.
    row.is_male = 1;
    row.level = rival.level;
    row.name = rival.name;
    row.power = ArenaTeamPowerOf(*catalog_, rival.gers);
    row.rank = rival.pvp_rank;
    rows.push_back(std::move(row));
  }

  // Fabricated rows fill the remaining slots. A rank a real rival already
  // advertises is skipped so the panel never shows two rows with one rank, and
  // so is a rank the client would refuse (only possible below rank 16).
  const uint64_t team_power = ArenaTeamPower(*catalog_, role.gers);
  for (size_t i = 0; i < kArenaNpcs.size() && rows.size() < kArenaOpponentCount; ++i) {
    const ArenaNpc& npc = kArenaNpcs[i];
    const uint16_t npc_rank = ArenaOpponentRank(rank, npc.rank_offset);
    bool taken = false;
    for (const Row& row : rows) taken = taken || row.rank == npc_rank;
    if (taken || !ArenaClientCanFight(rank, npc_rank)) continue;
    Row row;
    row.role_id = kArenaSyntheticIdBase + static_cast<uint32_t>(i);
    row.is_male = npc.is_male;
    row.level = static_cast<uint16_t>(role.level + npc.level_offset);
    row.name = npc.name;
    row.power = (team_power == 0 ? 1000 : team_power) * npc.power_percent / 100;
    row.rank = npc_rank;
    rows.push_back(std::move(row));
  }

  out.WriteU16(static_cast<uint16_t>(rows.size()));
  for (const Row& row : rows) {
    out.WriteU32(row.role_id);
    out.WriteU8(row.is_male);
    out.WriteU16(row.level == 0 ? 1 : row.level);
    out.WriteU8(0);  // title (称号): 0 = none
    out.WriteString(row.name);
    out.WriteU64(0);  // fightPower high 64 bits
    out.WriteU64(row.power);
    out.WriteU16(row.rank);
    out.WriteU32(0);  // head (avatar id): 0 keeps the client's default
    out.WriteU8(0);   // vip
  }
  out.WriteU16(role.pvp_best_rank);
  return out.raw();
}

void World::OnPvpGetList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_pvp_get_list carries no parameters
  const Role* role = RoleOf(session);
  if (role == nullptr) {
    // No role bound yet: the panel still needs a well-formed body.
    out->WriteU16(kArenaDefaultRank);
    out->WriteU16(0);
    out->WriteU16(kArenaDefaultRank);
    return;
  }
  // Append the body as bytes: WriteBytes() would prepend a u16 length and shift
  // every field by two.
  const std::vector<uint8_t> body = PvpListBody(*role);
  out->raw().insert(out->raw().end(), body.begin(), body.end());
}

void World::OnPvpFight(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint32_t target_id = 0;
  uint16_t target_rank = 0;
  // Body: {u32 targetRoleID, u16 targetRank}, both written by
  // TK_DataPVPManager::cs_pvp_fight @0x1c7617c. protocol.yaml's 6-field reply
  // guess matches nothing past the status byte, see kCmdPvpFight.
  if (role == nullptr || !in->ReadU32(&target_id) || !in->ReadU16(&target_rank)) {
    out->WriteU8(kPvpFightFailed);
    return;
  }
  if (target_id == static_cast<uint32_t>(role->id)) {
    out->WriteU8(5);  // 发起决斗失败，不能决斗自己
    return;
  }
  // Ladder ids are synthetic and start at kArenaSyntheticIdBase, so anything below
  // it is a real role of this database: that is the real-PvP path, where the
  // opponent fields its own front spirit and a win swaps the two ladder places.
  if (target_id < kArenaSyntheticIdBase) {
    if (FightRealRival(session, *role, target_id, target_rank, out)) return;
    out->WriteU8(kPvpFightFailed);
    return;
  }
  // The fabricated ladder hands out exactly these five ids.
  int npc_index = -1;
  for (size_t i = 0; i < kArenaNpcs.size(); ++i) {
    if (target_id == kArenaSyntheticIdBase + static_cast<uint32_t>(i)) {
      npc_index = static_cast<int>(i);
    }
  }
  if (npc_index < 0) {
    out->WriteU8(kPvpFightFailed);
    return;
  }
  const ArenaNpc& npc = kArenaNpcs[static_cast<size_t>(npc_index)];
  const uint16_t npc_rank = ArenaOpponentRank(role->pvp_rank, npc.rank_offset);
  // The client sends the rank its row displayed; a mismatch means the ladder
  // moved under it, which is exactly the status-2 text.
  if (target_rank != npc_rank) {
    out->WriteU8(kPvpFightRankChanged);
    return;
  }
  const Ger* fielded = FirstFieldedGer(*role);
  if (fielded == nullptr) {
    out->WriteU8(kPvpFightSilent);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  // A fight costs an attempt win or lose, and 0 left is refused silently (the
  // client already greys the button at 0).
  if (role->ArenaFightsUsed(today) >= kArenaDailyTimes) {
    out->WriteU8(kPvpFightSilent);
    return;
  }
  const Ger& ger = *fielded;
  const GerProto* proto = catalog_->FindGer(ger.type_id);
  if (proto == nullptr) {
    out->WriteU8(kPvpFightSilent);
    return;
  }
  const int npc_level_raw = static_cast<int>(ger.level) + static_cast<int>(npc.level_offset);
  const uint16_t npc_level = static_cast<uint16_t>(npc_level_raw <= 0 ? 1 : npc_level_raw);
  const BattleActor player = MakePlayerActor(
      *catalog_, *role, *proto, ger.level, ger.intelligence_lv);
  // A mirror duel: the opponent fields the same spirit at its own level. The
  // level hangs off the player's *spirit* (not the role) so the ladder stays
  // winnable while the role and its spirits level up at different speeds - the
  // arena panel's 等级 is the trainer's role level, which is only cosmetic.
  const BattleActor enemy = MakeEnemy(*catalog_, ger.type_id, npc_level);
  const uint64_t seed = (static_cast<uint64_t>(role->id) << 32) ^ (++next_ger_id_);
  const BattleTeam player_team = MakePlayerTeam(*catalog_, *role);
  const BattleTeam enemy_team = MakeEnemyTeam(enemy);
  const bool team_battle = UseTeamBattle(player_team, enemy_team);
  BattleResult result;
  if (team_battle) {
    result = ResolveTeamBattle(player_team, enemy_team, seed, 0, 0, &skill_catalog_);
  } else {
    result = ResolveBattle(player, enemy, seed, 0, 0);
  }

  role->ConsumeArenaFight(kArenaDailyTimes, today);
  // The result page's two reward icons are 竞技场奖章 and 徽章, not exp/金币: the
  // fight itself pays no exp. A loss still pays nothing (the client shows the
  // same two icons with 0/0 in that case).
  const uint32_t medal = result.win ? kArenaMedalPerLevel * npc_level : 0;
  const uint32_t badge = result.win ? kArenaBadgePerLevel * npc_level : 0;
  role->pvp_point += medal;
  role->badge += badge;
  // A win climbs to the beaten row's rank (every row is 1..5 places above), and
  // 历史最高 only improves. A loss leaves both alone.
  if (result.win && npc_rank < role->pvp_rank) {
    role->pvp_rank = npc_rank;
    if (role->pvp_rank < role->pvp_best_rank) role->pvp_best_rank = role->pvp_rank;
  }
  repository_->SaveRole(*role);
  // The reply carries no task state, and the four 2011 rows (在竞技场中挑战1位对手)
  // follow arena_daily.used, so an open 任务 panel needs the notify to repaint them.
  PushTaskChange(session, {kTaskConditionArenaFight}, /*boxes=*/false);
  PushAchievementChange(session, {kTaskConditionArenaRank});

  uint32_t damage_dealt = 0;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor == 0) damage_dealt += entry.damage;
  }
  damage_dealt = std::min<uint32_t>(damage_dealt, enemy.max_hp);
  if (damage_dealt == 0) damage_dealt = 1;

  SerBuffer replay;
  if (team_battle) {
    WriteTeamStructDatas(&replay, player_team, enemy_team, result);
  } else {
    WriteStructDatas(&replay, player, enemy, result, damage_dealt, enemy.max_hp,
                     result.win);
  }
  const std::string winner_name =
      result.win ? role->name : std::string(npc.name);
  const std::string loser_name =
      result.win ? std::string(npc.name) : role->name;
  const uint16_t winner_rank = result.win ? role->pvp_rank : npc_rank;
  StoreArenaReplay(repository_, role->id, winner_name, loser_name, winner_rank,
                   static_cast<uint32_t>(now), replay.raw());

  out->WriteU8(kPvpFightOk);
  // u16 flag: 0 makes sc_pvp_fight return without building the scene (the
  // 0x1c7633c `cbz` branch), 1 means "the fight packet follows".
  out->WriteU16(1);
  const auto replay_bytes = replay.data();
  out->raw().insert(out->raw().end(), replay_bytes.begin(), replay_bytes.end());
  out->WriteU16(role->pvp_rank);  // new rank (manager+0x18)
  out->WriteU32(medal);           // 竞技场奖章: TK_SceneGame::setReward(w1, w2)
  out->WriteU32(badge);           // 徽章 (both drawn on the result page)
  out->WriteU32(medal);           // TK_DataPVPManager+0x1c getRewardGold

  // The reply carries no currency and no attempt counter, so the top bar and the
  // panel's 剩余次数 line need their own frames: 0x277D carries the new 徽章
  // (the top bar shows it next to 金币), 0x2784 carries {u16 times, u32 next
  // refill time} (0 = daily reset, no countdown).
  PushCurrency(session);
  SerBuffer times;
  times.WriteU16(ArenaTimesLeft(*role, today));
  times.WriteU32(0);
  QueuePush(session->id, kScRoleUpdatePvpTimes, times.raw());

  std::printf("[world] arena fight role=%lld target=%u rank=%u->%u win=%d rounds=%u "
              "medal=%u badge=%u times_left=%u\n",
              static_cast<long long>(role->id), target_id, npc_rank, role->pvp_rank,
              result.win ? 1 : 0, result.rounds, medal, badge,
              ArenaTimesLeft(*role, today));
}

void World::OnPvpGetFirstEightReplays(SessionState* session, SerBuffer* in,
                                      SerBuffer* out) {
  (void)in;  // cs_pvp_get_first_eight_replays carries no parameters
  const Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU16(0);
    return;
  }
  // sc_pvp_get_first_eight_replays (0x2A37): TK_LyaerReportTop8::setData reads a
  // bare u16 count (no status byte) and installSingleData then reads
  //   string winner, string loser, u16 winnerRank, u16 unused, u64 uid, u32 time
  // per row. setData caps the client loop at 10; our feed is capped at 8.
  const std::vector<Repository::ArenaReplay> rows =
      repository_->LoadRecentArenaReplays();
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const Repository::ArenaReplay& row : rows) {
    out->WriteString(row.winner_name);
    out->WriteString(row.loser_name);
    out->WriteU16(row.winner_rank);
    out->WriteU16(0);  // +0x12 is copied but never read by the shipped client
    out->WriteU64(row.uid);
    out->WriteU32(row.created_at);
  }
}

void World::OnPvpEightReplay(SessionState* session, SerBuffer* in,
                             SerBuffer* out) {
  // cs_pvp_eight_replay (0x2A39) writes one u64 report uid. On success 0x2A3A is
  // u8 1 followed directly by the stored structDatas body (TK_PvpTable and
  // PM_ChampionshipFunctionDialog::sc_pvp_eight_replay hand the same buffer to
  // TK_NetStructFight::sc_fight_request); status 2 shows the client's message.
  const Role* role = RoleOf(session);
  uint64_t uid = 0;
  if (role == nullptr || !in->ReadU64(&uid)) {
    out->WriteU8(kPvpEightReplayFailed);
    return;
  }
  const std::optional<std::vector<uint8_t>> replay =
      repository_->LoadArenaReplay(uid);
  if (!replay.has_value() || replay->empty()) {
    out->WriteU8(kPvpEightReplayFailed);
    return;
  }
  out->WriteU8(kPvpEightReplayOk);
  out->raw().insert(out->raw().end(), replay->begin(), replay->end());
  std::printf("[world] arena replay role=%lld uid=%llu bytes=%zu\n",
              static_cast<long long>(role->id),
              static_cast<unsigned long long>(uid), replay->size());
}

void World::OnPvpGetFreeFightLevel(SessionState* session, SerBuffer* in,
                                   SerBuffer* out) {
  (void)session;
  (void)in;
  out->WriteU32(kFreeFightNeedLevel);
}

void World::OnPvpFreeFight(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_pvp_free_fight (0x2A3B) {u32 targetRoleID, u32 zoneOrZero} -> 0x2A3C
  // {u8 status, status==1 ? structDatas}. TK_DataPVPManager::sc_pvp_free_fight
  // starts TK_SceneGame::scene(fight, 0xf, opponentName) only for status 1.
  // Nothing is persisted and no arena attempt, rank, medal or badge changes.
  Role* role = RoleOf(session);
  uint32_t target_id = 0;
  uint32_t target_zone = 0;
  if (role == nullptr || !in->ReadU32(&target_id) || !in->ReadU32(&target_zone)) {
    out->WriteU8(0);
    return;
  }
  (void)target_zone;
  if (target_id == 0 || target_id == static_cast<uint32_t>(role->id)) {
    out->WriteU8(0);
    return;
  }
  const std::optional<Role> target = repository_->LoadRoleById(target_id);
  if (!target.has_value()) {
    out->WriteU8(0);
    return;
  }
  const BattleTeam player_team = MakePlayerTeam(*catalog_, *role);
  const BattleTeam enemy_team = MakeFreeFightEnemyTeam(*catalog_, *target);
  if (player_team.count == 0 || enemy_team.count == 0) {
    out->WriteU8(0);
    return;
  }
  const uint64_t seed = (static_cast<uint64_t>(role->id) << 32) ^ (++next_ger_id_);
  const BattleResult result =
      ResolveTeamBattle(player_team, enemy_team, seed, 0, 0, &skill_catalog_);
  out->WriteU8(1);
  WriteTeamStructDatas(out, player_team, enemy_team, result);
  std::printf("[world] pvp free fight role=%lld target=%u win=%d rounds=%u "
              "fighters=%zu\n",
              static_cast<long long>(role->id), target_id, result.win ? 1 : 0,
              result.rounds, player_team.count + enemy_team.count);
}

bool World::FightRealRival(SessionState* session, Role& role, uint32_t target_id,
                           uint16_t target_rank, SerBuffer* out) {
  // Same roster 0x2A32 builds the list from, so a miss can only mean the row went
  // stale (or the id was never a role at all).
  std::vector<Repository::ArenaRival> rivals = repository_->LoadArenaRivals(role.id);
  const Repository::ArenaRival* rival = nullptr;
  for (const Repository::ArenaRival& candidate : rivals) {
    if (candidate.role_id == static_cast<int64_t>(target_id)) rival = &candidate;
  }
  if (rival == nullptr) return false;
  // The client sends the rank its row displayed; a mismatch is the same
  // 「对方训练师的排位已经变化」 status the ladder rows answer with.
  if (target_rank != rival->pvp_rank) {
    out->WriteU8(kPvpFightRankChanged);
    return true;
  }
  const Ger* fielded = FirstFieldedGer(role);
  if (fielded == nullptr || rival->gers.empty()) {
    out->WriteU8(kPvpFightSilent);
    return true;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  if (role.ArenaFightsUsed(today) >= kArenaDailyTimes) {
    out->WriteU8(kPvpFightSilent);
    return true;
  }
  const Ger& ger = *fielded;
  const GerProto* proto = catalog_->FindGer(ger.type_id);
  if (proto == nullptr) {
    out->WriteU8(kPvpFightSilent);
    return true;
  }
  const BattleActor player = MakePlayerActor(
      *catalog_, role, *proto, ger.level, ger.intelligence_lv);
  // A real opponent fields its own front spirit at its own level - no fabricated
  // offset - which is the whole difference from the ladder's mirror duel.
  const auto [enemy_type, enemy_level_raw] = rival->gers.front();
  const uint16_t enemy_level = enemy_level_raw == 0 ? 1 : enemy_level_raw;
  const BattleActor enemy = MakeEnemy(*catalog_, enemy_type, enemy_level);
  const uint64_t seed = (static_cast<uint64_t>(role.id) << 32) ^ (++next_ger_id_);
  const BattleTeam player_team = MakePlayerTeam(*catalog_, role);
  const BattleTeam enemy_team = MakeRivalTeam(*catalog_, rival->gers);
  const bool team_battle = UseTeamBattle(player_team, enemy_team);
  BattleResult result;
  if (team_battle) {
    result = ResolveTeamBattle(player_team, enemy_team, seed, 0, 0, &skill_catalog_);
  } else {
    result = ResolveBattle(player, enemy, seed, 0, 0);
  }

  role.ConsumeArenaFight(kArenaDailyTimes, today);
  const uint32_t medal = result.win ? kArenaMedalPerLevel * enemy_level : 0;
  const uint32_t badge = result.win ? kArenaBadgePerLevel * enemy_level : 0;
  role.pvp_point += medal;
  role.badge += badge;

  // Taking a real role's place moves both rows: the winner climbs to the beaten
  // rank and the beaten role drops to the one the winner held, so the ladder keeps
  // a single order. It only runs upward - beating a role ranked below us changes
  // nothing on either side.
  if (result.win && rival->pvp_rank < role.pvp_rank) {
    const uint16_t mine_before = role.pvp_rank;
    role.pvp_rank = rival->pvp_rank;
    if (role.pvp_rank < role.pvp_best_rank) role.pvp_best_rank = role.pvp_rank;
    // The fallen role is usually offline and must not keep its old place, so the
    // swap is two columns on its row instead of a whole SaveRole (which would also
    // rewrite its items, mail and tasks from a copy loaded here).
    repository_->SetRolePvpRank(rival->role_id, mine_before, rival->pvp_best_rank);
    const auto online = roles_.find(rival->role_id);
    if (online != roles_.end() && online->second) online->second->pvp_rank = mine_before;
    // The other side is told through 0x2A32 itself: this protocol has no frame that
    // carries only 当前排名. The frame is queued, so an idle session receives it
    // with its next request.
    for (auto& [peer_id, peer] : sessions_) {
      if (peer.role_id != rival->role_id) continue;
      const Role* peer_role = RoleOf(&peer);
      if (peer_role == nullptr) continue;
      QueuePush(peer_id, kScPvpGetList, PvpListBody(*peer_role));
    }
    std::printf("[world] arena real pvp role=%lld beats rival=%lld rank %u<->%u\n",
                static_cast<long long>(role.id), static_cast<long long>(rival->role_id),
                mine_before, rival->pvp_rank);
  }
  repository_->SaveRole(role);
  PushTaskChange(session, {kTaskConditionArenaFight}, /*boxes=*/false);
  PushAchievementChange(session, {kTaskConditionArenaRank});

  uint32_t damage_dealt = 0;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor == 0) damage_dealt += entry.damage;
  }
  damage_dealt = std::min<uint32_t>(damage_dealt, enemy.max_hp);
  if (damage_dealt == 0) damage_dealt = 1;

  SerBuffer replay;
  if (team_battle) {
    WriteTeamStructDatas(&replay, player_team, enemy_team, result);
  } else {
    WriteStructDatas(&replay, player, enemy, result, damage_dealt, enemy.max_hp,
                     result.win);
  }
  const std::string winner_name = result.win ? role.name : rival->name;
  const std::string loser_name = result.win ? rival->name : role.name;
  const uint16_t winner_rank = result.win ? role.pvp_rank : rival->pvp_rank;
  StoreArenaReplay(repository_, role.id, winner_name, loser_name, winner_rank,
                   static_cast<uint32_t>(now), replay.raw());

  out->WriteU8(kPvpFightOk);
  out->WriteU16(1);  // 1 = the fight packet follows (0 aborts without a scene)
  const auto replay_bytes = replay.data();
  out->raw().insert(out->raw().end(), replay_bytes.begin(), replay_bytes.end());
  out->WriteU16(role.pvp_rank);  // new rank (manager+0x18)
  out->WriteU32(medal);           // 竞技场奖章
  out->WriteU32(badge);           // 徽章
  out->WriteU32(medal);           // TK_DataPVPManager+0x1c getRewardGold
  PushCurrency(session);
  SerBuffer times;
  times.WriteU16(ArenaTimesLeft(role, today));
  times.WriteU32(0);
  QueuePush(session->id, kScRoleUpdatePvpTimes, times.raw());
  std::printf("[world] arena real fight role=%lld rival=%lld enemy=%u/%u win=%d "
              "rank=%u medal=%u badge=%u\n",
              static_cast<long long>(role.id), static_cast<long long>(rival->role_id),
              enemy_type, enemy_level, result.win ? 1 : 0, role.pvp_rank, medal, badge);
  return true;
}

void World::OnDojangInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_battle_dojang_info carries no parameters
  // PM_DojangManager::sc_battle_dojang_info @0x1262bc8, in wire order:
  //   u32 剩余扫荡次数, u32 今日已买次数, u16 n + n x {u8 chapterId, u8 state},
  //   u32 今日可买次数 (see the kCmdDojangInfo comment for the offsets).
  // PM_LayerDojangMain::onServerMsgRecv @0x1465cc0 re-runs the panel's
  // onResetWnd when this frame arrives, so the states only have to be right in
  // this one reply - the cards are built from the template map before it lands.
  const Role* role = RoleOf(session);
  const uint32_t today = LocalDay(std::time(nullptr));
  // 剩余扫荡次数 = the day's base allowance plus what was bought, minus what was
  // swept. The client keeps the same number in PM_DojangManager+0x1c and only
  // trusts this frame (0x27F6) plus its own decrement on 0x27FA.
  const uint32_t bought = role == nullptr ? 0 : role->DojangBought(today);
  const uint32_t used = role == nullptr ? 0 : role->DojangSweepsUsed(today);
  const uint32_t allowance = kDojangSweepPerDay + bought;
  out->WriteU32(allowance > used ? allowance - used : 0);
  out->WriteU32(bought);  // 今日已买次数 (0 until cs_battle_dojang_buy lands)

  const std::vector<DojangChapterProto>& chapters = catalog_->dojang_chapters();
  out->WriteU16(static_cast<uint16_t>(chapters.size()));
  for (const DojangChapterProto& chapter : chapters) {
    out->WriteU8(static_cast<uint8_t>(chapter.id));
    out->WriteU8(DojangChapterState(role, chapter.id));
  }

  out->WriteU32(kDojangBuyPerDay > bought ? kDojangBuyPerDay - bought : 0);
  if (chapters.empty()) {
    std::printf("[world] dojang info: xml/dojangchapter missing, sent an empty table\n");
  }
}

void World::OnDojangFight(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t chapter_id = 0;
  // The body is one byte (see kCmdDojangFight). Reading it as an int, as
  // protocol.yaml suggests, is what made the device log show chapter 0.
  if (role == nullptr || !in->ReadU8(&chapter_id)) {
    out->WriteU8(kDojangFightRefused);
    return;
  }
  const DojangChapterProto* chapter = catalog_->FindDojangChapter(chapter_id);
  // Only the chapter the chain has opened can be fought: a passed one shows the
  // 扫荡 button instead (state 3), and a locked one has no controls at all.
  const Ger* fielded = role == nullptr ? nullptr : FirstFieldedGer(*role);
  if (chapter == nullptr || DojangChapterState(role, chapter_id) != kDojangStateOpen ||
      fielded == nullptr) {
    out->WriteU8(kDojangFightRefused);
    return;
  }
  const Ger& ger = *fielded;
  const GerProto* proto = catalog_->FindGer(ger.type_id);
  if (proto == nullptr) {
    out->WriteU8(kDojangFightRefused);
    return;
  }

  const BattleActor player = MakePlayerActor(
      *catalog_, *role, *proto, ger.level, ger.intelligence_lv);
  const BattleActor boss = DojangBossActor(*chapter, ger.level);
  const BattleTeam player_team = MakePlayerTeam(*catalog_, *role);
  const BattleTeam enemy_team = MakeEnemyTeam(boss);
  const bool team_battle = UseTeamBattle(player_team, enemy_team);
  const uint64_t seed = (static_cast<uint64_t>(role->id) << 32) ^ (++next_ger_id_);
  // The dojang tables carry no exp/coin columns, so the loot is the two items the
  // card already advertises (chapter 1: 大翼黑龙石碎片 + 炎系键石碎片).
  BattleResult result;
  if (team_battle) {
    result = ResolveTeamBattle(player_team, enemy_team, seed, 0, 0,
                               &skill_catalog_);
  } else {
    result = ResolveBattle(player, boss, seed, 0, 0);
  }
  std::vector<RewardEntry> loot;
  if (result.win) {
    if (chapter->reward_item1 != 0) {
      loot.push_back(RewardEntry{1, chapter->reward_item1, 1});
    }
    if (chapter->reward_item2 != 0) {
      loot.push_back(RewardEntry{1, chapter->reward_item2, 1});
    }
  }
  uint32_t damage_dealt = 0;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor == 0) damage_dealt += entry.damage;
  }
  // The last hit can overkill, and the scene puts this number on the boss unit's
  // HP, so keep it inside the pool the same way the world-boss frame does.
  damage_dealt = std::min<uint32_t>(damage_dealt, boss.max_hp);
  if (damage_dealt == 0) damage_dealt = 1;  // the settlement shows a real number
  const GrantedRewards granted = GrantRewards(role, loot);
  // The bag only refreshes on cs_item_bag (0x2969) and the client does not
  // resend that while a panel is open, so a grant must say what it added.
  PushItems(session, granted.items, granted.new_items);
  // A win is what opens the next chapter, so it has to survive a restart: the
  // state rides in dojang_clear (schema v13) and the SaveRole below also carries
  // the loot into the bag.
  const bool first_clear = result.win && role->RecordDojangClear(chapter_id);
  repository_->SaveRole(*role);

  out->WriteU8(kDojangFightOk);
  out->WriteU8(chapter_id);
  out->WriteU8(result.win ? kDojangStatePassed : kDojangStateOpen);
  // u16 flag + PM_RewardInfo (five u32, item rows, spirit rows): the same block
  // WriteRewardInfo emits for the mail and star-box rewards.
  out->WriteU16(1);
  std::vector<std::pair<uint32_t, uint32_t>> items;
  for (const RewardEntry* entry : granted.items) items.emplace_back(entry->value, entry->count);
  WriteRewardInfo(out, granted.coin, 0, 0, granted.gold, 0, items);
  // u16 flag + structDatas. The fighter list cannot be empty: TK_SceneGame::
  // loadArmy dereferences the first fighter and the old `u16 0` payload was a
  // SIGSEGV in loadArmy+468 (logcat, first device run of this slice).
  out->WriteU16(1);
  if (team_battle) {
    WriteTeamStructDatas(out, player_team, enemy_team, result);
  } else {
    WriteStructDatas(out, player, boss, result, damage_dealt, boss.max_hp,
                     result.win);
  }
  // No second (2v2) replay.
  out->WriteU16(0);
  std::printf("[world] dojang fight role=%lld chapter=%u boss=%u lv=%u win=%d "
              "first_clear=%d rounds=%u\n",
              static_cast<long long>(role->id), chapter_id, boss.type_id, boss.level,
              result.win ? 1 : 0, first_clear ? 1 : 0, result.rounds);
}

void World::OnDojangHarvest(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t chapter_id = 0;
  // cs_battle_dojang_harvest is a one byte body like the fight
  // (PM_DojangManager::cs_battle_dojang_harvest @0x12615e8 writes a UINT8), so
  // protocol.yaml's `int` would shift the field into the wrong byte.
  if (role == nullptr || !in->ReadU8(&chapter_id)) {
    out->WriteU8(kDojangHarvestRefused);
    return;
  }
  const DojangChapterProto* chapter = catalog_->FindDojangChapter(chapter_id);
  // A sweep repeats a chapter that is already passed: that is the card the
  // 扫荡 control belongs to (state 3, PM_NodeDojangUnit::onSweepClick). An open
  // but unpassed chapter has to be fought once, and a locked one is refused.
  if (chapter == nullptr || DojangChapterState(role, chapter_id) != kDojangStatePassed) {
    out->WriteU8(kDojangHarvestRefused);
    return;
  }
  const uint32_t today = LocalDay(std::time(nullptr));
  const uint32_t allowance = kDojangSweepPerDay + role->DojangBought(today);
  if (!role->ConsumeDojangSweep(allowance, today)) {
    out->WriteU8(kDojangHarvestRefused);
    return;
  }
  // Same loot as a fight win: the two fragments the card advertises. The dojang
  // tables have no exp/coin columns, so the five p_reward counters stay 0.
  std::vector<RewardEntry> loot;
  if (chapter->reward_item1 != 0) {
    loot.push_back(RewardEntry{1, chapter->reward_item1, 1});
  }
  if (chapter->reward_item2 != 0) {
    loot.push_back(RewardEntry{1, chapter->reward_item2, 1});
  }
  const GrantedRewards granted = GrantRewards(role, loot);
  // The bag only refreshes on cs_item_bag (0x2969) and the client does not
  // resend that while a panel is open, so a grant must say what it added.
  PushItems(session, granted.items, granted.new_items);
  // The sweep consumed a daily counter and paid items, so both have to land
  // before the reply: the 1 Hz autosave would otherwise lose a sweep if the
  // process is killed right after the popup appears.
  repository_->SaveRole(*role);

  out->WriteU8(kDojangHarvestOk);
  // The client decrements its own 剩余扫荡次数 as soon as it sees status 1; the
  // u16 after it is read into a stack slot and never used again (0x126173c), so
  // its value only has to be present. Then one TK_RewardData block.
  out->WriteU16(1);
  std::vector<std::pair<uint32_t, uint32_t>> items;
  for (const RewardEntry* entry : granted.items) items.emplace_back(entry->value, entry->count);
  WriteRewardInfo(out, granted.coin, 0, 0, granted.gold, 0, items);
  std::printf("[world] dojang harvest role=%lld chapter=%u sweeps=%u/%u items=%zu\n",
              static_cast<long long>(role->id), chapter_id, role->DojangSweepsUsed(today),
              allowance, granted.items.size());
}

void World::OnDojangBuy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint32_t count = 0;
  // cs_battle_dojang_buy is the only dojang request with a u32 body
  // (PM_DojangManager::cs_battle_dojang_buy @0x12617e8): the number of purchases
  // the confirm dialog asked for, not a price.
  if (role == nullptr || !in->ReadU32(&count)) {
    out->WriteU8(kDojangBuyRefused);
    return;
  }
  // The + button only exists on the panel, which only opens once the feature is
  // open (first dojang's unlockchapterid is cleared), so this is protocol misuse.
  if (!DojangFeatureOpen(role)) {
    out->WriteU8(kDojangBuyRefused);
    return;
  }
  const uint32_t today = LocalDay(std::time(nullptr));
  const uint32_t bought = role->DojangBought(today);
  const uint32_t can_buy = kDojangBuyPerDay > bought ? kDojangBuyPerDay - bought : 0;
  // PM_LayerBuyChance::onMultiBuyClick @0x13bbaf4 already refuses to send when
  // today's cap is reached; keep the same bound server side.
  if (count == 0 || count > can_buy) {
    out->WriteU8(kDojangBuyRefused);
    return;
  }
  // Price ladder from `xml/allbuy` row 1 (PM_BuyChanceManager::getCost
  // @0x11f0fac): costArray[bought + i], clamped to the last entry.
  const BuyChanceProto* chance = catalog_->FindBuyChance(kDojangBuyChanceId);
  if (chance == nullptr || chance->prices.empty() || chance->cost_type != kDiamondItemId) {
    std::printf("[world] dojang buy: xml/allbuy row %u missing or not diamond-priced\n",
                kDojangBuyChanceId);
    out->WriteU8(kDojangBuyRefused);
    return;
  }
  uint64_t cost = 0;
  for (uint32_t i = 0; i < count; ++i) cost += chance->PriceAt(bought + i);
  if (role->diamond < static_cast<int64_t>(cost)) {
    out->WriteU8(kDojangBuyNoDiamond);
    return;
  }
  role->diamond -= static_cast<int64_t>(cost);
  role->AddDailyCounter(today, kDailySpendDiamond, static_cast<uint32_t>(cost));
  const uint32_t now_bought = role->RecordDojangBuy(count, today);
  // The diamond spend and the counter have to land together: the reply is what
  // draws the new remaining count, and a SIGKILL right after it must not pay the
  // purchase back.
  repository_->SaveRole(*role);
  // 145 (消耗 N 钻) moved even though the reply draws only the sweep counts.
  PushTaskChange(session, {kTaskConditionSpendDiamond}, /*boxes=*/false);
  const uint32_t used = role->DojangSweepsUsed(today);
  const uint32_t allowance = kDojangSweepPerDay + now_bought;
  out->WriteU8(kDojangBuyOk);
  out->WriteU32(allowance > used ? allowance - used : 0);  // 剩余扫荡次数
  out->WriteU32(now_bought);                              // 今日已买次数
  out->WriteU32(kDojangBuyPerDay > now_bought ? kDojangBuyPerDay - now_bought : 0);
  PushCurrency(session);  // the diamonds just went down
  std::printf("[world] dojang buy role=%lld count=%u cost=%llu bought=%u sweeps=%u\n",
              static_cast<long long>(role->id), count, static_cast<unsigned long long>(cost),
              now_bought, allowance > used ? allowance - used : 0);
}

void World::OnBattleReplay(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // Test-only: rerun a stage with an explicit seed and return the log without
  // touching role state. Used to prove the battle engine is deterministic.
  Role* role = RoleOf(session);
  uint32_t dungeon_id = 0;
  uint64_t seed = 0;
  if (role == nullptr || !in->ReadU32(&dungeon_id) || !in->ReadU64(&seed)) {
    out->WriteU8(1);
    return;
  }
  const DungeonProto* dungeon = catalog_->FindDungeon(dungeon_id);
  const Ger* fielded = role == nullptr ? nullptr : FirstFieldedGer(*role);
  if (dungeon == nullptr || fielded == nullptr) {
    out->WriteU8(2);
    return;
  }
  const Ger& ger = *fielded;
  const GerProto* proto = catalog_->FindGer(ger.type_id);
  if (proto == nullptr) {
    out->WriteU8(3);
    return;
  }
  const BattleActor player = MakePlayerActor(
      *catalog_, *role, *proto, ger.level, ger.intelligence_lv);
  const BattleActor enemy = MakeEnemy(*catalog_, *dungeon);
  const BattleTeam player_team = MakePlayerTeam(*catalog_, *role);
  const BattleTeam enemy_team = MakeEnemyTeam(enemy);
  const bool team_battle = UseTeamBattle(player_team, enemy_team);
  BattleResult result;
  if (team_battle) {
    result = ResolveTeamBattle(player_team, enemy_team, seed, dungeon->reward_exp,
                               dungeon->reward_gold, &skill_catalog_);
  } else {
    result = ResolveBattle(player, enemy, seed, dungeon->reward_exp,
                           dungeon->reward_gold);
  }
  out->WriteU8(0);
  out->WriteU64(seed);
  out->WriteU8(result.win ? 1 : 0);
  out->WriteU16(static_cast<uint16_t>(result.log.size()));
  for (const BattleLogEntry& entry : result.log) {
    out->WriteU8(entry.round);
    out->WriteU8(entry.actor);
    out->WriteU32(entry.damage);
    out->WriteU32(entry.hp_left);
  }
}

void World::OnRoleBuyEnergy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  Role* role = RoleOf(session);
  uint8_t count = 0;
  // cs_role_buy_energy (0x2779) is {u8 count} (TK_RoleData::cs_role_buy_energy
  // @0x1e2fd8c writes the refill count). Reply 0x277A
  // (sc_role_buy_energy @0x1e2fefc): u8 status, then on non-zero a u8 flag; both
  // 1 means success and the payload continues with u16 energy, u16 buyTimes.
  // status 0 is "failed" and ends the parse, any other status shows a text.
  if (role == nullptr || !in->ReadU8(&count)) {
    out->WriteU8(0);
    return;
  }
  if (count == 7) {
    // Client cs_role_buy_energy parameter is its type enum; 7 is 研习次数.
    OnTalentStudyBuy(session, out);
    return;
  }
  if (count == 0) {
    out->WriteU8(0);
    return;
  }
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  // role_buyenergy prices each refill by how many were already bought today;
  // when the table runs out the refill is not for sale.
  uint32_t cost = 0;
  for (uint16_t i = 0; i < count; ++i) {
    const uint32_t price = catalog_->EnergyBuyPrice(
        static_cast<uint16_t>(role->energy_buy_times + i));
    if (price == 0) {
      out->WriteU8(0);
      return;
    }
    cost += price;
  }
  if (role->diamond < static_cast<int64_t>(cost)) {
    out->WriteU8(2);  // not enough diamonds: the client maps 2..18 to texts
    return;
  }
  role->diamond -= cost;
  // 145 counts the diamonds, 131 counts the refills (xml/task 40026/40040/...).
  role->AddDailyCounter(today, kDailySpendDiamond, cost);
  role->AddDailyCounter(today, kDailyBuyEnergy, count);
  role->energy_buy_times = static_cast<uint16_t>(role->energy_buy_times + count);
  const uint32_t energy =
      static_cast<uint32_t>(role->energy) + static_cast<uint32_t>(count) * kEnergyPerBuy;
  role->energy = static_cast<uint16_t>(std::min<uint32_t>(energy, 65535));
  repository_->SaveRole(*role);
  // 131 (购买 N 次体力) and 145 (消耗 N 钻) both moved; the reply only carries the
  // energy bar, so the 每日任务 rows follow through the notify.
  PushTaskChange(session, {kTaskConditionBuyEnergy, kTaskConditionSpendDiamond},
                 /*boxes=*/false);

  out->WriteU8(1);  // status: success
  out->WriteU8(1);  // flag: payload follows
  out->WriteU16(role->energy);
  out->WriteU16(role->energy_buy_times);
  PushCurrency(session);  // the diamonds just went down
  PushEnergy(session);    // and the bar grew, so its countdown restarts
  std::printf("[world] buy energy role=%lld count=%u cost=%u energy=%u times=%u\n",
              static_cast<long long>(role->id), count, cost, role->energy,
              role->energy_buy_times);
}

// B2 活动中心/日常: local stub handlers for the activity list/detail, 招财,
// 活动中心 daily energy and the remaining small login pushes. They intentionally
// model only what the shipped panels need to open and run the two daily loops;
// PLAN_B excludes the remote/网页运营活动 service behind TK_MoneyEevntManager.

void WriteTvCardInfo(SerBuffer* out, uint32_t coin, uint8_t turned_over = 0) {
  out->WriteU8(turned_over);
  WriteRewardInfo(out, coin, 0, 0, 0, 0, {});
}

void World::OnActivityGetList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // TK_MoneyEevntManager::getShowArray(true) iterates this fixed function-type
  // order (0x1f6 招财, 0x1f5 体力泉水, 0x202 更多体力, 0x1fe 月卡, 0x1fa tvcard,
  // 0x1fc 鞭炮, 0x1f9 等级赛, 0x1fd 抢购, 0x1ff VIP商店, 0x208 成长基金). The
  // wire id is the same number as xml/activatys' `type` (501, 502, ...), and
  // the two activityID->FunctionManager switches (getOpeNum/queryFunctionByType)
  // expect those ids rather than xml/activity's 0..26 rows.
  static constexpr uint32_t kOrder[10] = {
      0x1F6, 0x1F5, 0x202, 0x1FE, 0x1FA, 0x1FC, 0x1F9, 0x1FD, 0x1FF, 0x208};
  uint16_t count = 0;
  for (uint32_t type : kOrder) {
    if (catalog_->FindActivityItem(type) != nullptr) ++count;
  }
  out->WriteU16(count);
  unsigned frame_index = 1;
  for (uint32_t type : kOrder) {
    const ActivityItemProto* item = catalog_->FindActivityItem(type);
    if (item == nullptr) continue;
    out->WriteU32(type);
    char frame[32];
    std::snprintf(frame, sizeof(frame), "btn_event_%03u.png", frame_index++);
    // PM_(New)NodeConfigActivatyEntry::init reads the first string as a
    // btn_2.plist frame name and the second as the label text. The built-in
    // function entries ignore both, so keeping a valid frame + activatys name
    // is safe for the config path too.
    out->WriteString(frame);
    out->WriteString(item->name);
    out->WriteU16(1);  // activityType: 1 = 活动 (common tab)
    out->WriteU8(0);   // opeNum: getShowArray recomputes it per function type
    // isSpecial=1 keeps these rows in TK_MoneyEevntManager's event list (and
    // feeds getOpeNum) without PM_ActivatyMainLayer creating a second config
    // entry node for each built-in function type: the ten 招财/体力泉水/...
    // entries already come from getShowArray's fixed FunctionManager loop, and
    // duplicate isConfig rows would steal the initial selection and show the
    // generic TK_LayerEventDetail instead of TK_LayerEventChangeCoin.
    out->WriteU8(1);   // isSpecial: built-in function duplicates are inert
  }
  std::printf("[world] activity get_list rows=%u\n", static_cast<unsigned>(count));
}

void World::OnActivityInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  uint32_t activity_id = 0;
  if (!in->ReadU32(&activity_id)) activity_id = 0;
  // Shape read by TK_MoneyEevntManager::sc_activity_info: id, type, title,
  // unitCount(+units), start, stop, typeValueCount(+values), u8, u8. The main
  // party's own PM_(New)ActivatyMainLayer::sc_activity_info only consumes the
  // leading u32 then creates the config detail window, so the zero-unit form
  // satisfies both parsers.
  out->WriteU32(activity_id);
  out->WriteU8(0);
  out->WriteString("");
  out->WriteU16(0);  // units
  out->WriteU32(0);  // startTime
  out->WriteU32(0);  // stopTime
  out->WriteU16(0);  // type values
  out->WriteU8(0);
  out->WriteU8(0);
  std::printf("[world] activity info id=%u\n", activity_id);
}

void World::OnActivitySignEmperorInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // sc_activity_sign_emperor_info: isSign, signDay, isGetBox, isEmperor, name.
  out->WriteU8(0);
  out->WriteU8(0);
  out->WriteU8(0);
  out->WriteU8(0);
  out->WriteString("");
}

void World::OnIdolkingInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // sc_idolking_info: u32 activity status, u16 row count, rows x u32.
  out->WriteU32(0);
  out->WriteU16(0);
}

void World::OnStoneInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // PM_StoneWarData::sc_stone_info and PM_StoneWarInterface::sc_stone_info
  // share 0x2A96. StoneWar is not modelled yet, so answer the zero/default
  // state: closed, no protect/attack timers, empty chip list, unlock level 0.
  out->WriteU8(0);
  out->WriteU32(0);
  out->WriteU16(0);
  out->WriteU16(0);
  out->WriteU32(0);
  out->WriteU16(0);
  out->WriteU16(0);
  out->WriteU16(0);
  std::printf("[world] stone info role=%lld open=0 chips=0\n",
              session != nullptr ? static_cast<long long>(session->role_id) : 0LL);
}

void World::OnGerParkTime(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  uint8_t param = 0;
  if (!in->ReadU8(&param)) param = 0;
  out->WriteU8(param);
  if (param != 2) return;
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t start = LocalDayStart(now);
  const uint32_t end = LocalDayStart(now) + kTvCardWindowSeconds;
  out->WriteU32(start);
  out->WriteU32(end);
  out->WriteU16(1);  // unlockLevel
}

void World::OnQuestionnaireInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  uint32_t request = 0;
  (void)in->ReadU32(&request);
  // sc_questionnaire_info reads five u32; the fifth is the current id and 0
  // means no questionnaire is open (faq_open_level=120 makes this unreachable
  // in the current slice, but login still sends the request).
  for (int i = 0; i < 5; ++i) out->WriteU32(0);
}

void World::OnTvcardInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t end_time =
      static_cast<uint32_t>(now) + kTvCardWindowSeconds;
  out->WriteU32(kTvCardActivityId);
  out->WriteU32(end_time);
  out->WriteU16(kTvCardCount);
  for (uint16_t i = 0; i < kTvCardCount; ++i) {
    WriteTvCardInfo(out, kTvCardCoinRewards[i], 0);
  }
  // One cost row: the diamond price of flipping a card.
  out->WriteU16(1);
  WriteRewardInfo(out, 0, 0, 0, kTvCardCostDiamond, 0, {});
  std::printf("[world] tvcard info id=%u end=%u cards=%u\n", kTvCardActivityId, end_time,
              static_cast<unsigned>(kTvCardCount));
}

void World::OnTvcardSelect(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint8_t card_index = 0;
  if (!in->ReadU8(&card_index)) card_index = 0xFF;
  // sc_tvcard_select always reads status + u16 count; only status == 1 enters
  // the card-list + selected-card parse.
  if (card_index >= kTvCardCount) {
    out->WriteU8(2);  // failure: the client formats "%d" + 0x1312ef1
    out->WriteU16(0);
    return;
  }
  Role* role = RoleOf(session);
  uint32_t reward_coin = kTvCardCoinRewards[card_index];
  out->WriteU8(1);
  out->WriteU16(kTvCardCount);
  for (uint16_t i = 0; i < kTvCardCount; ++i) {
    WriteTvCardInfo(out, kTvCardCoinRewards[i], 0);
  }
  WriteTvCardInfo(out, reward_coin, 0);
  if (role != nullptr) {
    role->gold += reward_coin;
    repository_->SaveRole(*role);
    PushCurrency(session);
  }
  std::printf("[world] tvcard select role=%lld card=%u coin=%u\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              static_cast<unsigned>(card_index), reward_coin);
}

void World::OnRoleBuyCoinValue(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // sc_role_buy_coin_value: u32 BuyConinValue, u16 mutiBuyCoinTimes.
  out->WriteU32(kCoinRecoveryValue);
  out->WriteU16(kCoinMultiBuyTimes);
}

void World::OnRoleMultiBuyEnergy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint8_t type = 0;
  uint16_t count = 0;
  if (!in->ReadU8(&type) || !in->ReadU16(&count) || count == 0) {
    out->WriteU8(kMultiBuyRefused);
    out->WriteU8(type);
    return;
  }
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kMultiBuyRefused);
    out->WriteU8(type);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  if (type == 5) {
    // 招财 (TK_RoleData::goBuyCoin): type 5 lifts the persisted coin_buy_times
    // counter, charges the role_buyenergy coinbug ladder and pays 30000 金币
    // per purchase.
    const uint32_t limit = catalog_->CoinBuyMax(kCoinBuyVipLevel);
    if (limit == 0 || static_cast<uint32_t>(role->coin_buy_times) + count > limit) {
      out->WriteU8(kMultiBuyLimit);
      out->WriteU8(type);
      return;
    }
    uint64_t cost = 0;
    for (uint16_t i = 0; i < count; ++i) {
      const uint32_t price =
          catalog_->CoinBuyPrice(static_cast<uint32_t>(role->coin_buy_times) + i);
      if (price == 0) {
        out->WriteU8(kMultiBuyLimit);
        out->WriteU8(type);
        return;
      }
      cost += price;
    }
    if (role->diamond < static_cast<int64_t>(cost)) {
      out->WriteU8(kMultiBuyNoDiamond);
      out->WriteU8(type);
      return;
    }
    role->diamond -= static_cast<int64_t>(cost);
    role->gold += static_cast<int64_t>(count) * kCoinRecoveryValue;
    role->coin_buy_times = static_cast<uint16_t>(role->coin_buy_times + count);
    role->AddDailyCounter(today, kDailySpendDiamond, static_cast<uint32_t>(cost));
    role->AddDailyCounter(today, kDailyCoinBuy, count);
    repository_->SaveRole(*role);
    out->WriteU8(kMultiBuyOk);
    out->WriteU8(type);
    out->WriteU16(0);  // field1 (unused by the client for type 5)
    out->WriteU16(role->coin_buy_times);
    out->WriteU16(count);
    for (uint16_t i = 0; i < count; ++i) {
      out->WriteU32(kCoinRecoveryValue);
      out->WriteU16(1);  // crit multiplier x1
    }
    PushCurrency(session);
    PushTaskChange(session, {kTaskConditionCoinBuy, kTaskConditionSpendDiamond},
                   /*boxes=*/false);
    PushAchievementChange(session, {kTaskConditionCoinBuy});
    std::printf("[world] coin multi buy role=%lld count=%u cost=%llu times=%u gold=%lld\n",
                static_cast<long long>(role->id), count,
                static_cast<unsigned long long>(cost), role->coin_buy_times,
                static_cast<long long>(role->gold));
    return;
  }
  if (type == 1) {
    // Energy multi-buy (PM_NodeBuyEnergyCost::onMutilBuyClick) shares the 0x279C
    // frame; only its own fields matter and the client ignores the type-5 tail.
    uint64_t cost = 0;
    for (uint16_t i = 0; i < count; ++i) {
      const uint32_t price = catalog_->EnergyBuyPrice(
          static_cast<uint16_t>(role->energy_buy_times + i));
      if (price == 0) {
        out->WriteU8(kMultiBuyLimit);
        out->WriteU8(type);
        return;
      }
      cost += price;
    }
    if (role->diamond < static_cast<int64_t>(cost)) {
      out->WriteU8(kMultiBuyNoDiamond);
      out->WriteU8(type);
      return;
    }
    role->diamond -= static_cast<int64_t>(cost);
    role->AddDailyCounter(today, kDailySpendDiamond, static_cast<uint32_t>(cost));
    role->AddDailyCounter(today, kDailyBuyEnergy, count);
    role->energy_buy_times = static_cast<uint16_t>(role->energy_buy_times + count);
    const uint32_t energy =
        static_cast<uint32_t>(role->energy) + static_cast<uint32_t>(count) * kEnergyPerBuy;
    role->energy = static_cast<uint16_t>(std::min<uint32_t>(energy, 65535));
    repository_->SaveRole(*role);
    out->WriteU8(kMultiBuyOk);
    out->WriteU8(type);
    out->WriteU16(role->energy);
    out->WriteU16(role->coin_buy_times);
    out->WriteU16(count);
    for (uint16_t i = 0; i < count; ++i) {
      out->WriteU32(kEnergyPerBuy);
      out->WriteU16(1);
    }
    PushCurrency(session);
    PushEnergy(session);
    PushTaskChange(session, {kTaskConditionBuyEnergy, kTaskConditionSpendDiamond},
                   /*boxes=*/false);
    std::printf("[world] energy multi buy role=%lld count=%u cost=%llu energy=%u times=%u\n",
                static_cast<long long>(role->id), count,
                static_cast<unsigned long long>(cost), role->energy,
                role->energy_buy_times);
    return;
  }
  out->WriteU8(kMultiBuyRefused);
  out->WriteU8(type);
}

void World::OnRoleGetEnergy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint8_t index = 0;
  if (!in->ReadU8(&index)) index = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || index < 1 || index > 4) {
    out->WriteU8(kGetEnergyRefused);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  const uint32_t bit = 1u << (index - 1);
  const uint32_t mask = role->DailyCounterValue(today, kDailyEnergyClaimedMask);
  if ((mask & bit) != 0) {
    out->WriteU8(kGetEnergyClaimed);  // already eaten today
    return;
  }
  // AddDailyCounter is an additive delta, so pass just this slot's bit (it is
  // clear on the branch above) instead of the accumulated mask.
  role->AddDailyCounter(today, kDailyEnergyClaimedMask, bit);
  role->AddDailyCounter(today, kDailyEnergyGetCount, 1);
  const uint32_t energy = static_cast<uint32_t>(role->energy) + kEnergySlotEnergy;
  role->energy = static_cast<uint16_t>(std::min<uint32_t>(energy, 65535));
  repository_->SaveRole(*role);
  out->WriteU8(kGetEnergyOk);
  PushEnergy(session);
  PushTaskChange(session, {kTaskConditionActivityEnergy}, /*boxes=*/false);
  std::printf("[world] role get energy role=%lld slot=%u energy=%u mask=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(index), role->energy,
              mask | bit);
}

void World::OnActivityEnergy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  const uint32_t start = LocalDayStart(now);
  const uint32_t end = LocalDayEnd(now);
  const uint32_t mask =
      role == nullptr ? 0 : role->DailyCounterValue(today, kDailyEnergyClaimedMask);
  out->WriteU16(4);
  for (int i = 0; i < 4; ++i) {
    out->WriteU32(start);
    out->WriteU32(end);
    out->WriteU8(static_cast<uint8_t>(kEnergySlotEnergy));
    out->WriteU8((mask >> i & 1u) != 0 ? 2 : 0);
  }
}

void World::OnShopBuyNum(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_shop_buy_num (0x29CD) has no body and is sent once while the loading
  // scene runs, so this is the frame that teaches the client how many units of
  // every goods the role already bought. The client only keeps a per-goods
  // counter, so answering with the persisted rows is enough; goods that were
  // never bought are left out and stay at the client's default of 0.
  Role* role = RoleOf(session);
  std::vector<std::pair<const ShopGoodsProto*, uint32_t>> rows;
  if (role != nullptr) {
    for (const auto& [goods_id, bought] : role->shop_purchases) {
      if (bought == 0) continue;
      if (const ShopGoodsProto* goods = catalog_->FindShopGoods(goods_id)) {
        rows.emplace_back(goods, bought);
      }
    }
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
      return a.first->id < b.first->id;
    });
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const auto& [goods, bought] : rows) {
    out->WriteU16(static_cast<uint16_t>(goods->shop_id));
    out->WriteU16(static_cast<uint16_t>(goods->id));
    out->WriteU16(static_cast<uint16_t>(bought));
    // The client reads this slot and drops it (see world.hpp); send BuyNum so a
    // future parser still sees the table's limit.
    out->WriteU16(goods->limit < 0 ? 0xFFFF : static_cast<uint16_t>(goods->limit));
    out->WriteU8(0);  // refreshType (TK_ShopGoodsItem+0x34)
  }
}

void World::OnShopBuy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint16_t shop_id = 0;
  uint16_t goods_id = 0;
  uint16_t num = 0;
  Role* role = RoleOf(session);
  // cs_shop_buy (0x29D0) is {u16 shopId, u16 goodsId, u16 num}. The reply
  // 0x29D1 is a single status byte; the client then updates its local counter
  // with the values it cached when sending, which is why a partial purchase
  // must never answer 1.
  if (role == nullptr || !in->ReadU16(&shop_id) || !in->ReadU16(&goods_id) ||
      !in->ReadU16(&num)) {
    out->WriteU8(0);
    return;
  }
  const ShopProto* shop = catalog_->FindShop(shop_id);
  const ShopGoodsProto* goods = catalog_->FindShopGoods(goods_id);
  // 6666 (mystery) and 50000 (union coin) are synthesized by the client, not
  // <ShopItem> rows, so their goods carry the virtual shop_id assigned by the
  // catalog and FindShop is intentionally null for them.
  const bool virtual_shop = shop_id == kShopMysteryId || shop_id == kShopUnionCoinId;
  if ((!virtual_shop && shop == nullptr) || goods == nullptr ||
      goods->shop_id != shop_id || num == 0) {
    out->WriteU8(0);
    return;
  }
  // BuyNum is the per-role cap; -1 means unlimited. The client refuses to send
  // past the cap (TK_ShopManager::shopGoodsCanBuy @0x1e61b60), so this guard is
  // only for callers that bypass the UI.
  const uint32_t bought = role->ShopBought(goods_id);
  if (goods->limit >= 0 && bought + num > static_cast<uint32_t>(goods->limit)) {
    out->WriteU8(kShopBuyLimit);
    return;
  }
  // needVipLevel: -1/0 = no requirement. The role snapshot still writes vip 0
  // (TK_RoleData+0xd8 field 25), so every VIP shop stays closed for now.
  if (goods->need_vip > 0) {
    out->WriteU8(kShopBuyNoVip);
    return;
  }
  const int64_t cost = static_cast<int64_t>(goods->price) * static_cast<int64_t>(num);
  switch (goods->money_type) {
    case kCurrencyDiamond:
      if (role->diamond < cost) {
        out->WriteU8(kShopBuyNoDiamond);
        return;
      }
      break;
    case kCurrencyGold:
      if (role->gold < cost) {
        out->WriteU8(kShopBuyNoGold);
        return;
      }
      break;
    // 竞技场商店 (ShopId 20000) is the only table priced in 竞技场奖章, and
    // Role::pvp_point is the field TK_RoleData::getCurrency(11) reads, so this is
    // the arena shop's whole server side. xml/description/shopresult has no
    // dedicated "medal short" status (2..10 are 元宝/银两/声望/积分/其它货币/vip/
    // limit/奇遇/位置), so a short wallet answers 6 like every other unlisted
    // currency; that is the text the client shows for kShopBuyNoOtherCurrency.
    case kCurrencyPvpPoint:
      if (role->pvp_point < static_cast<uint64_t>(cost)) {
        out->WriteU8(kShopBuyNoOtherCurrency);
        return;
      }
      break;
    // 徽章 is `getReputation` (+0x80) and shopresult type 4 is 声望不足, which
    // is the badge wallet; 公会货币/奥义结晶/荣誉/飞行石/修行积分 share the
    // generic type 6 (其它货币不足). All five are now modelled on Role (v48).
    case kCurrencyBadge:
      if (role->badge < static_cast<uint64_t>(cost)) {
        out->WriteU8(kShopBuyNoReputation);
        return;
      }
      break;
    case kCurrencyUnionCoin:
      if (role->union_coin < static_cast<uint64_t>(cost)) {
        out->WriteU8(kShopBuyNoOtherCurrency);
        return;
      }
      break;
    case kCurrencyResolveCoin:
      if (role->resolve_coin < static_cast<uint64_t>(cost)) {
        out->WriteU8(kShopBuyNoOtherCurrency);
        return;
      }
      break;
    case kCurrencyHonor:
      if (role->honor < static_cast<uint64_t>(cost)) {
        out->WriteU8(kShopBuyNoOtherCurrency);
        return;
      }
      break;
    case kCurrencyFlyStone:
      if (role->fly_stone < static_cast<uint64_t>(cost)) {
        out->WriteU8(kShopBuyNoOtherCurrency);
        return;
      }
      break;
    case kCurrencyPracticeland:
      if (role->practiceland_point < static_cast<uint64_t>(cost)) {
        out->WriteU8(kShopBuyNoOtherCurrency);
        return;
      }
      break;
    // 4 积分/12 砸蛋积分/15 精灵印记/16 联盟金币 still have no Role field.
    default:
      std::printf("[world] shop buy refused: goods=%u money_type=%u not modelled\n",
                  static_cast<unsigned>(goods_id),
                  static_cast<unsigned>(goods->money_type));
      out->WriteU8(kShopBuyNoOtherCurrency);
      return;
  }

  // Rewards pay out per unit: BuyNumOnce is the amount of one purchase and the
  // client can ask for several at once (PM_LayerMultiBuy). The count is a u32 on
  // the wire and in pItemView, so a huge `num` must not wrap it into a cheap
  // stack -- price 0 goods (种子商店) would otherwise cost nothing. Build (and
  // validate) the list before charging anything so a refused purchase leaves no
  // trace in memory.
  std::vector<RewardEntry> scaled;
  scaled.reserve(goods->rewards.size());
  for (const RewardEntry& entry : goods->rewards) {
    const uint64_t total = static_cast<uint64_t>(entry.count) * num;
    if (total > UINT32_MAX) {
      out->WriteU8(0);
      return;
    }
    scaled.push_back(RewardEntry{entry.type, entry.value, static_cast<uint32_t>(total)});
  }

  switch (goods->money_type) {
    case kCurrencyDiamond:
      role->diamond -= static_cast<uint32_t>(cost);
      role->AddDailyCounter(LocalDay(static_cast<int64_t>(std::time(nullptr))),
                            kDailySpendDiamond, static_cast<uint32_t>(cost));
      break;
    case kCurrencyGold:
      role->gold -= cost;
      break;
    case kCurrencyPvpPoint:
      role->pvp_point -= static_cast<uint32_t>(cost);
      break;
    case kCurrencyBadge:
      role->badge -= static_cast<uint64_t>(cost);
      break;
    case kCurrencyUnionCoin:
      role->union_coin -= static_cast<uint32_t>(cost);
      break;
    case kCurrencyResolveCoin:
      role->resolve_coin -= static_cast<uint32_t>(cost);
      break;
    case kCurrencyHonor:
      role->honor -= static_cast<uint32_t>(cost);
      break;
    case kCurrencyFlyStone:
      role->fly_stone -= static_cast<uint32_t>(cost);
      break;
    case kCurrencyPracticeland:
      role->practiceland_point -= static_cast<uint32_t>(cost);
      break;
    default:
      break;  // unreachable: the switch above refused every other currency
  }
  const GrantedRewards granted = GrantRewards(role, scaled);
  // The bag only refreshes on cs_item_bag (0x2969) and the client does not
  // resend that while a panel is open, so a grant must say what it added.
  PushItems(session, granted.items, granted.new_items);
  for (const RewardEntry& entry : scaled) {
    if (entry.type != 0) continue;  // type 1 was handled by GrantRewards
    const GerProto* proto = catalog_->FindGer(entry.value);
    if (proto == nullptr) {
      std::printf("[world] shop goods=%u wants ger %u that is not in xml/general\n",
                  static_cast<unsigned>(goods_id), static_cast<unsigned>(entry.value));
      continue;
    }
    for (uint32_t i = 0; i < entry.count; ++i) {
      Ger ger;
      ger.type_id = proto->type_id;
      ger.star = proto->star;
      role->gers.push_back(ger);
    }
  }
  const uint32_t total = role->RecordShopPurchase(goods_id, num);
  repository_->SaveRole(*role);
  // Only a diamond purchase (MoneyType 1) feeds 145 (消耗 N 钻).
  if (goods->money_type == kCurrencyDiamond) {
    PushTaskChange(session, {kTaskConditionSpendDiamond}, /*boxes=*/false);
  }

  out->WriteU8(kShopBuyOk);
  PushCurrency(session);  // coin, diamond, badge or 竞技场奖章, whichever the goods cost
  PushWalletCurrency(session, goods->money_type);
  std::printf("[world] shop buy role=%lld shop=%u goods=%u num=%u cost=%lld "
              "money_type=%u bought=%u coin=%lld gold=%lld pvp_point=%u "
              "union=%u resolve=%u honor=%u fly=%u practice=%u items=%zu\n",
              static_cast<long long>(role->id), static_cast<unsigned>(shop_id),
              static_cast<unsigned>(goods_id), static_cast<unsigned>(num),
              static_cast<long long>(cost), static_cast<unsigned>(goods->money_type),
              static_cast<unsigned>(total), static_cast<long long>(role->gold),
              static_cast<long long>(role->diamond), role->pvp_point,
              role->union_coin, role->resolve_coin, role->honor, role->fly_stone,
              role->practiceland_point, granted.items.size());
}

namespace {

// Guild-limit shop offers (cs_shop_family_limit_info 0x29e2). The client table
// has no source for these rows: PM_UnionShopInfo is read straight off the wire
// and only the first reward row's name is shown after a successful buy
// (sc_shop_family_lilmit_buy @0x1f65c34). These four rows mirror the four
// union_shop.xml GoodsType tiers. `shop_id` also keys the persisted use counter.
struct FamilyLimitOffer {
  uint8_t shop_id = 0;
  uint8_t level_limit = 0;
  uint16_t buy_times_limit = 0;
  uint16_t cost_union_coin = 0;
  std::vector<RewardEntry> rewards;
};

const std::array<FamilyLimitOffer, 4>& FamilyLimitOffers() {
  static const std::array<FamilyLimitOffer, 4> kOffers = {{
      {1, 0, 1, 100, {{1, 20018, 1}}},
      {2, 0, 1, 200, {{1, 20022, 1}}},
      {3, 0, 1, 300, {{1, 20019, 1}}},
      {4, 0, 1, 500, {{1, 20043, 5}}},
  }};
  return kOffers;
}

// Writes one sc_shop_refresh 0x29e1 row (shopId, refreshSec, goods count, ids).
void WriteEncounterShopRow(const Catalog& catalog, uint32_t shop_id, uint32_t refresh_sec,
                           SerBuffer* out) {
  const std::vector<const ShopGoodsProto*> goods = catalog.ShopGoodsOfShop(shop_id);
  out->WriteU16(static_cast<uint16_t>(shop_id));
  out->WriteU32(refresh_sec);
  out->WriteU16(static_cast<uint16_t>(goods.size()));
  for (const ShopGoodsProto* row : goods) {
    out->WriteU16(static_cast<uint16_t>(row->id));
  }
}

// Returns the stored countdown, rolling an expired (or never-set) row forward to
// the next local midnight. Marks the role dirty when the stored value changes.
uint32_t EncounterRefreshAt(Role* role, uint32_t shop_id, int64_t now) {
  uint32_t& stored = role->shop_refresh_sec[shop_id];
  const uint32_t now_u = static_cast<uint32_t>(now);
  if (stored == 0 || stored <= now_u) {
    stored = static_cast<uint32_t>(LocalDayEnd(now));
    role->shop_refresh_dirty = true;
  }
  return stored;
}

}  // namespace

void World::OnShopEncounter(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU16(0);
    out->WriteU32(0);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  std::array<uint32_t, 2> shops = {kShopMysteryId, kShopUnionCoinId};
  out->WriteU16(static_cast<uint16_t>(shops.size()));
  for (uint32_t shop_id : shops) {
    const uint32_t refresh = EncounterRefreshAt(role, shop_id, now);
    WriteEncounterShopRow(*catalog_, shop_id, refresh, out);
  }
  // Trailing u32: the union coin threshold PM_UnionShop::onFreshClick compares
  // against getCurrency(6) before sending cs_shop_refresh(50000).
  out->WriteU32(kUnionShopRefreshCost);
  if (role->shop_refresh_dirty) repository_->SaveRole(*role);
  std::printf("[world] shop encounter role=%lld mystery_refresh=%u union_refresh=%u\n",
              static_cast<long long>(role->id), role->shop_refresh_sec[kShopMysteryId],
              role->shop_refresh_sec[kShopUnionCoinId]);
}

void World::OnShopRefresh(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint16_t shop_id = 0;
  if (!in->ReadU16(&shop_id)) {
    out->WriteU8(2);
    return;
  }
  Role* role = RoleOf(session);
  if (role == nullptr ||
      (shop_id != kShopMysteryId && shop_id != kShopUnionCoinId)) {
    out->WriteU8(2);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  if (shop_id == kShopUnionCoinId) {
    if (role->union_coin < kUnionShopRefreshCost) {
      out->WriteU8(2);
      return;
    }
    role->union_coin -= kUnionShopRefreshCost;
  } else {
    if (role->diamond < kMysteryShopRefreshCostDiamond) {
      out->WriteU8(2);
      return;
    }
    role->diamond -= kMysteryShopRefreshCostDiamond;
    role->AddDailyCounter(LocalDay(now), kDailySpendDiamond,
                          kMysteryShopRefreshCostDiamond);
  }
  const uint32_t refresh = static_cast<uint32_t>(now) + kShopRefreshCooldownSec;
  role->shop_refresh_sec[shop_id] = refresh;
  role->shop_refresh_dirty = true;
  // sc_shop_refresh @0x1f6488c: status 1 + u16 row count + one row. The client
  // reads a row's goodsCount and replaces the shop's goods list with those ids.
  out->WriteU8(1);
  out->WriteU16(1);
  WriteEncounterShopRow(*catalog_, shop_id, refresh, out);
  repository_->SaveRole(*role);
  if (shop_id == kShopUnionCoinId) {
    PushWalletCurrency(session, kCurrencyUnionCoin);
  } else {
    PushCurrency(session);
  }
  std::printf("[world] shop refresh role=%lld shop=%u refresh=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(shop_id), refresh);
}

void World::OnShopSeed(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  (void)session;
  struct SeedRow {
    uint16_t seed_type = 0;
    uint32_t price = 0;
    uint32_t goods_id = 0;
    uint32_t harvest = 0;
  };
  std::vector<SeedRow> rows;
  const ShopProto* shop = catalog_->FindShop(kShopSeedId);
  if (shop != nullptr) {
    for (uint32_t goods_id : shop->goods_ids) {
      const ShopGoodsProto* goods = catalog_->FindShopGoods(goods_id);
      if (goods == nullptr) continue;
      uint32_t seed_item = 0;
      uint32_t harvest = 0;
      for (const RewardEntry& entry : goods->rewards) {
        if (entry.type != 1) continue;
        seed_item = entry.value;
        harvest = entry.count;
        break;
      }
      const HomeSeedProto* seed = catalog_->FindHomeSeed(seed_item);
      rows.push_back(SeedRow{seed == nullptr ? static_cast<uint16_t>(0) : static_cast<uint16_t>(seed->type), goods->price,
                             goods->id, harvest});
    }
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const SeedRow& row : rows) {
    out->WriteU16(row.seed_type);
    out->WriteU32(row.price);
    out->WriteU32(row.goods_id);
    out->WriteU32(row.harvest);
  }
  std::printf("[world] shop seed rows=%zu\n", rows.size());
}

void World::OnShopSetPayType(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)out;
  uint32_t pay_type = 0;
  uint32_t channel = 0;
  uint16_t count = 0;
  if (!in->ReadU32(&pay_type) || !in->ReadU32(&channel) || !in->ReadU16(&count)) return;
  for (uint16_t i = 0; i < count; ++i) {
    uint32_t value = 0;
    if (!in->ReadU32(&value)) break;
  }
  std::printf("[world] shop set pay type pay=%u channel=%u count=%u\n",
              pay_type, channel, static_cast<unsigned>(count));
  // protocol.yaml lists no response fields; the client's request waits for
  // 0x29ed with an empty body.
}

void World::OnShopFamilyLimitInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  const Role* role = RoleOf(session);
  const auto& offers = FamilyLimitOffers();
  out->WriteU8(1);
  out->WriteU16(static_cast<uint16_t>(offers.size()));
  for (const FamilyLimitOffer& offer : offers) {
    uint16_t used = 0;
    if (role != nullptr) {
      const auto it = role->family_limit_uses.find(offer.shop_id);
      if (it != role->family_limit_uses.end()) used = it->second;
    }
    out->WriteU8(offer.shop_id);
    out->WriteU8(offer.level_limit);
    out->WriteU16(offer.buy_times_limit);
    out->WriteU16(used);
    out->WriteU16(offer.cost_union_coin);
    std::vector<std::pair<uint32_t, uint32_t>> items;
    for (const RewardEntry& entry : offer.rewards) {
      if (entry.type == 1) items.emplace_back(entry.value, entry.count);
    }
    // PM_UnionShopInfo::read reads the p_reward block via TK_RewardData::init,
    // which has exactly WriteRewardInfo's shape (5 u32 counters + item/ger rows).
    WriteRewardInfo(out, 0, 0, 0, 0, 0, items);
  }
}

void World::OnShopFamilyLimitBuy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint8_t requested = 0;
  if (!in->ReadU8(&requested)) {
    out->WriteU8(0);
    return;
  }
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kFamilyLimitNoRow);
    return;
  }
  const FamilyLimitOffer* offer = nullptr;
  for (const FamilyLimitOffer& row : FamilyLimitOffers()) {
    if (row.shop_id == requested) {
      offer = &row;
      break;
    }
  }
  if (offer == nullptr) {
    out->WriteU8(kFamilyLimitNoRow);
    return;
  }
  uint16_t& used = role->family_limit_uses[offer->shop_id];
  if (used >= offer->buy_times_limit) {
    out->WriteU8(kFamilyLimitUseLimit);
    return;
  }
  if (role->union_coin < offer->cost_union_coin) {
    out->WriteU8(kFamilyLimitNoUnionCoin);
    return;
  }
  role->union_coin -= offer->cost_union_coin;
  ++used;
  role->family_limit_uses_dirty = true;
  const GrantedRewards granted = GrantRewards(role, offer->rewards);
  PushItems(session, granted.items, granted.new_items);
  std::vector<size_t> new_ger_indices;
  for (const RewardEntry& entry : offer->rewards) {
    if (entry.type != 0) continue;
    const GerProto* proto = catalog_->FindGer(entry.value);
    if (proto == nullptr) continue;
    for (uint32_t i = 0; i < entry.count; ++i) {
      Ger ger;
      ger.type_id = proto->type_id;
      ger.star = proto->star;
      role->gers.push_back(ger);
      new_ger_indices.push_back(role->gers.size() - 1);
    }
  }
  repository_->SaveRole(*role);
  out->WriteU8(kFamilyLimitOk);
  PushGersNew(session, *role, new_ger_indices, /*pre_push=*/false);
  PushWalletCurrency(session, kCurrencyUnionCoin);
  std::printf("[world] shop family limit buy role=%lld shop=%u cost=%u used=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(offer->shop_id),
              static_cast<unsigned>(offer->cost_union_coin),
              static_cast<unsigned>(used));
}

void World::OnRoleNewLimitAll(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // sc_role_newLimit_all 0x2658: u16 count + count x {u16 activityId, u16 used,
  // u16 limit}. The table-backed per-activity click limits are not modelled, so
  // an empty list is the valid "no limits yet" answer.
  out->WriteU16(0);
}

void World::OnActivityGetPayExtInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // cs_activity_get_payExt_info 0x2EBC is answered by 0x2793 (a u32 payInfoId
  // read into TK_RoleData+0x160), not 0x2ebd. XML pay tiers are not modelled, so
  // 0 leaves the client at its default.
  out->WriteU32(0);
}

namespace {

// 扭蛋/宝箱商店 helper. The 3 cards are indexed by layer: 0 = 精灵 (box 24001),
// 1 = 精灵装备 (24002), 2 = 训练师装备 (24100; the client remaps 24003 to it in
// cs_box_shop). `xml/shop/box` has the diamond prices; the 24100 id is absent
// from the shipped table, so the panel's original 400/4000 ladder is the
// fallback.
int BoxLayerOf(uint32_t box_id) {
  if (box_id == 24003) box_id = kBoxTrainerEquipId;
  if (box_id == kBoxSpiritId) return 0;
  if (box_id == kBoxSpiritEquipId) return 1;
  if (box_id == kBoxTrainerEquipId) return 2;
  return -1;
}

uint32_t BoxIdOfLayer(int layer) {
  if (layer == 0) return kBoxSpiritId;
  if (layer == 1) return kBoxSpiritEquipId;
  return kBoxTrainerEquipId;
}

uint32_t BoxCurrencyOfLayer(int layer) {
  if (layer == 0) return kBoxSpiritItemId;
  if (layer == 1) return kBoxSpiritEquipItemId;
  return kBoxTrainerEquipItemId;
}

uint32_t BoxFreeKey(int layer, bool diamond) {
  if (layer == 0) return diamond ? kDailyBoxFreeSpiritDiamond : kDailyBoxFreeSpiritItem;
  if (layer == 1) return diamond ? kDailyBoxFreeEquipDiamond : kDailyBoxFreeEquipItem;
  return diamond ? kDailyBoxFreeTrainerDiamond : kDailyBoxFreeTrainerItem;
}

uint8_t BoxFreeMax(bool diamond) {
  return diamond ? kBoxFreeDiamondMax : kBoxFreeItemMax;
}

// One row of a 0x2ee4 / 0x2ef2 reply body (`sc_box_shop` / `sc_box_free_open`
// read u8 type + u32 value per row). Types 6 and 7 pack (id << 16 | count) and
// become an item / spirit RewardTempleteValue respectively; types 1..5 are the
// hard-coded currencies (金币/钻石/徽章/训练师经验/宠物经验) with a plain u32
// count. This server only emits 6 and 7, which is all the gacha pays.
struct BoxReward {
  uint8_t wire_type = 6;
  uint32_t wire_value = 0;
  bool spirit = false;
  uint32_t type_id = 0;
  uint8_t star = 0;
  uint32_t count = 1;
};

uint8_t BoxStarForDraw(std::mt19937_64& rng, int layer, bool premium) {
  struct Choice {
    uint8_t star;
    uint32_t weight;
  };
  std::array<Choice, 7> choices{};
  size_t n = 0;
  if (layer == 0) {
    if (premium) {
      choices[n++] = {4, 75};
      choices[n++] = {5, 25};
    } else {
      choices[n++] = {3, 70};
      choices[n++] = {4, 25};
      choices[n++] = {5, 5};
    }
  } else if (layer == 1) {
    if (premium) {
      choices[n++] = {4, 30};
      choices[n++] = {5, 40};
      choices[n++] = {6, 20};
      choices[n++] = {7, 10};
    } else {
      choices[n++] = {2, 25};
      choices[n++] = {3, 35};
      choices[n++] = {4, 25};
      choices[n++] = {5, 10};
      choices[n++] = {6, 5};
    }
  } else {
    if (premium) {
      choices[n++] = {5, 35};
      choices[n++] = {6, 35};
      choices[n++] = {7, 30};
    } else {
      choices[n++] = {4, 35};
      choices[n++] = {5, 35};
      choices[n++] = {6, 20};
      choices[n++] = {7, 10};
    }
  }
  uint32_t total = 0;
  for (size_t i = 0; i < n; ++i) total += choices[i].weight;
  uint32_t roll = static_cast<uint32_t>(rng() % total);
  for (size_t i = 0; i < n; ++i) {
    if (roll < choices[i].weight) return choices[i].star;
    roll -= choices[i].weight;
  }
  return choices[0].star;
}

BoxReward MakeBoxReward(const Catalog& catalog, int layer, bool premium,
                        std::mt19937_64& rng) {
  BoxReward reward;
  const uint8_t star = BoxStarForDraw(rng, layer, premium);
  if (layer == 0) {
    std::vector<uint32_t> pool;
    for (const auto& [id, proto] : catalog.gers()) {
      if (proto.is_light || proto.star != star || proto.type_id == 0 ||
          proto.type_id > 0xFFFF) {
        continue;
      }
      pool.push_back(id);
    }
    if (pool.empty()) {
      for (const auto& [id, proto] : catalog.gers()) {
        if (proto.is_light || proto.type_id == 0 || proto.type_id > 0xFFFF) continue;
        if (proto.star < 3 || proto.star > 5) continue;
        pool.push_back(id);
      }
    }
    if (pool.empty()) {
      // Defensive fallback: every shipped general table has 3-5 star rows, so
      // this only runs on a broken data directory. Pay a 精灵球 instead of an
      // invalid packed id the client would reject.
      reward.wire_type = 6;
      reward.type_id = kBoxSpiritItemId;
      reward.wire_value = (kBoxSpiritItemId << 16) | 1u;
      return reward;
    }
    std::sort(pool.begin(), pool.end());
    const uint32_t chosen = pool[rng() % pool.size()];
    reward.spirit = true;
    reward.type_id = chosen;
    reward.star = star;
    reward.wire_type = 7;
    reward.wire_value = (chosen << 16) | 1u;
    return reward;
  }
  // 精灵装备 = 武器/手套/圣衣/眼镜/战靴/手环 (xml/item Type 50..55);
  // 训练师装备 = Z钥石/Z纯晶 (Type 94/95). Filter by the rolled star, then relax
  // the star if a band has no row (the table's 1..7 star bands are complete for
  // these types, but a partial data dir should still pay something valid).
  std::vector<uint16_t> types;
  if (layer == 1) {
    types = {50, 51, 52, 53, 54, 55};
  } else {
    types = {94, 95};
  }
  std::vector<uint32_t> pool;
  for (bool exact : {true, false}) {
    for (uint16_t type : types) {
      for (uint32_t id : catalog.ItemsOfType(type)) {
        const ItemProto* item = catalog.FindItem(id);
        if (item == nullptr || item->id == 0 || item->id > 0xFFFF) continue;
        if (exact && item->star != star) continue;
        pool.push_back(id);
      }
    }
    if (!pool.empty()) break;
  }
  if (pool.empty()) {
    reward.wire_type = 6;
    reward.type_id = layer == 1 ? kBoxSpiritEquipItemId : kBoxTrainerEquipItemId;
    reward.wire_value = (reward.type_id << 16) | 1u;
    return reward;
  }
  std::sort(pool.begin(), pool.end());
  pool.erase(std::unique(pool.begin(), pool.end()), pool.end());
  const uint32_t chosen = pool[rng() % pool.size()];
  reward.spirit = false;
  reward.type_id = chosen;
  reward.star = star;
  reward.wire_type = 6;
  reward.wire_value = (chosen << 16) | 1u;
  return reward;
}

// ---- 礼盒开箱 (M27 slice 2) ------------------------------------------------
// Type 24 rows in xml/item are the shipped gift boxes (459 rows). This server
// recognizes the fixed 金币*1000 box (21510) plus the named star-banded family
// pools; any other Type 24 row pays 100*star 金币. The client only consumes
// the reply rows, so this deterministic model can be replaced later without
// changing the protocol.

BoxReward MakeCoinBoxReward(uint32_t amount) {
  BoxReward reward;
  reward.wire_type = 1;  // hard-coded by sc_box_item as 金币 (item 20007)
  reward.wire_value = amount;
  reward.type_id = kGoldItemId;
  reward.count = amount;
  return reward;
}

BoxReward MakeItemBoxReward(const Catalog& catalog, uint32_t item_id) {
  BoxReward reward;
  const ItemProto* item = catalog.FindItem(item_id);
  reward.wire_type = 6;
  reward.type_id = item_id;
  reward.star = item == nullptr ? 0 : item->star;
  reward.count = 1;
  reward.wire_value = (item_id << 16) | 1u;
  return reward;
}

BoxReward MakeSpiritBoxReward(const Catalog& catalog, uint32_t type_id) {
  BoxReward reward;
  const auto it = catalog.gers().find(type_id);
  reward.spirit = true;
  reward.wire_type = 7;
  reward.type_id = type_id;
  reward.star = it == catalog.gers().end() ? 0 : it->second.star;
  reward.count = 1;
  reward.wire_value = (type_id << 16) | 1u;
  return reward;
}

bool PickBoxItem(const Catalog& catalog, std::initializer_list<uint16_t> types,
                 uint8_t star, std::mt19937_64& rng, uint32_t* chosen) {
  std::vector<uint32_t> pool;
  for (bool exact : {true, false}) {
    for (uint16_t type : types) {
      for (uint32_t id : catalog.ItemsOfType(type)) {
        const ItemProto* item = catalog.FindItem(id);
        if (item == nullptr || item->id == 0 || item->id > 0xFFFF) continue;
        if (exact && star != 0 && item->star != star) continue;
        pool.push_back(id);
      }
    }
    if (!pool.empty()) break;
    pool.clear();
  }
  if (pool.empty()) return false;
  std::sort(pool.begin(), pool.end());
  pool.erase(std::unique(pool.begin(), pool.end()), pool.end());
  *chosen = pool[rng() % pool.size()];
  return true;
}

bool PickBoxSpirit(const Catalog& catalog, uint8_t star, std::mt19937_64& rng,
                   uint32_t* chosen) {
  std::vector<uint32_t> pool;
  for (bool exact : {true, false}) {
    for (const auto& [id, proto] : catalog.gers()) {
      if (proto.is_light || proto.type_id == 0 || proto.type_id > 0xFFFF) continue;
      if (exact && star != 0 && proto.star != star) continue;
      pool.push_back(id);
    }
    if (!pool.empty()) break;
    pool.clear();
  }
  if (pool.empty()) return false;
  std::sort(pool.begin(), pool.end());
  pool.erase(std::unique(pool.begin(), pool.end()), pool.end());
  *chosen = pool[rng() % pool.size()];
  return true;
}

BoxReward MakeBoxItemReward(const Catalog& catalog, const ItemProto& box,
                            std::mt19937_64& rng) {
  const uint32_t id = box.id;
  uint32_t chosen = 0;
  if (id == kBoxCoin1000Id) return MakeCoinBoxReward(kBoxCoin1000Amount);
  if (id >= 11 && id <= 17) {
    if (PickBoxItem(catalog, {50, 51, 52, 53, 54, 55}, box.star, rng, &chosen)) {
      return MakeItemBoxReward(catalog, chosen);
    }
  } else if (id >= 21 && id <= 26) {
    if (PickBoxSpirit(catalog, box.star, rng, &chosen)) {
      return MakeSpiritBoxReward(catalog, chosen);
    }
  } else if (id >= 70 && id <= 76) {
    if (PickBoxItem(catalog, {94, 95}, box.star, rng, &chosen)) {
      return MakeItemBoxReward(catalog, chosen);
    }
  } else if (id >= 134 && id <= 137) {
    if (PickBoxItem(catalog, {95}, box.star, rng, &chosen)) {
      return MakeItemBoxReward(catalog, chosen);
    }
  } else if (id >= 158 && id <= 161) {
    if (PickBoxItem(catalog, {94}, box.star, rng, &chosen)) {
      return MakeItemBoxReward(catalog, chosen);
    }
  }
  return MakeCoinBoxReward(100u * std::max<uint32_t>(box.star, 1));
}

// Merge equal reward rows (same wire type, item/spirit id and star) so a
// multi-open returns one u16-counted row per distinct reward, capped like
// WriteRewardValue for the packed types. `count` is the total number of
// rewards (for spirit rows too: ApplyBoxRewards spawns count Gers).
void AppendBoxReward(std::vector<BoxReward>* rewards, BoxReward row) {
  for (BoxReward& existing : *rewards) {
    if (existing.wire_type != row.wire_type || existing.type_id != row.type_id ||
        existing.spirit != row.spirit || existing.star != row.star) {
      continue;
    }
    existing.count += row.count;
    if (existing.wire_type >= 6) {
      existing.wire_value = (existing.type_id << 16) |
                            std::min<uint32_t>(existing.count, 0xFFFFu);
    } else {
      existing.wire_value = existing.count;
    }
    return;
  }
  if (row.wire_type >= 6) {
    row.wire_value = (row.type_id << 16) | std::min<uint32_t>(row.count, 0xFFFFu);
  } else {
    row.wire_value = row.count;
  }
  rewards->push_back(row);
}

void WriteBoxRewardRow(SerBuffer* out, const BoxReward& reward) {
  out->WriteU8(reward.wire_type);
  out->WriteU32(reward.wire_value);
}

// Applies a generated reward list to the role: spirits become Ger rows, items
// flow through GrantRewards so 金币/钻石/徽章 currencies and bag stacks follow
// the same path as every other reward. `item_entries` must outlive the returned
// GrantedRewards (it holds the pointers).
GrantedRewards ApplyBoxRewards(Role* role, const std::vector<BoxReward>& rewards,
                               std::vector<RewardEntry>* item_entries) {
  std::vector<size_t> new_ger_indices;
  for (const BoxReward& reward : rewards) {
    if (reward.spirit) {
      for (uint32_t i = 0; i < reward.count; ++i) {
        Ger ger;
        ger.type_id = reward.type_id;
        ger.star = reward.star;
        role->gers.push_back(ger);
        new_ger_indices.push_back(role->gers.size() - 1);
      }
    } else {
      item_entries->push_back(RewardEntry{1, reward.type_id, reward.count});
    }
  }
  GrantedRewards granted = GrantRewards(role, *item_entries);
  granted.new_ger_indices = std::move(new_ger_indices);
  return granted;
}

// ---- 旧版扭蛋 4 条 (M27 legacy) --------------------------------------------
// PM_LayerCardBoxShop's protocol: view/refresh return the pending offer rows and
// get/free_get pay exactly those rows. The offer is generated deterministically
// from (role, day, canonical box id, normalized mode slot, per-slot counter) and
// the counter lives in role_daily keys 17..25, so a view right after a refresh
// (or after a restart) reproduces the same rows. mode 3/4 are the old client's
// item ten-pull and share slot 0 with mode 0 because the client stores a 3/4
// reply in array slot 0.
struct BoxLegacySpec {
  bool diamond = false;
  uint32_t draws = 1;
  int slot = 0;
};

bool BoxLegacySpecOf(uint8_t mode, BoxLegacySpec* spec) {
  switch (mode) {
    case 0: *spec = BoxLegacySpec{false, 1, 0}; return true;
    case 1: *spec = BoxLegacySpec{true, 1, 1}; return true;
    case 2: *spec = BoxLegacySpec{true, 10, 2}; return true;
    case 3:
    case 4: *spec = BoxLegacySpec{false, 10, 0}; return true;
    default: return false;
  }
}

uint32_t BoxLegacyOfferKey(int layer, int slot) {
  return kDailyBoxOfferBase + static_cast<uint32_t>(layer * 3 + slot);
}

std::vector<BoxReward> MakeBoxLegacyOffer(const Catalog& catalog, const Role& role,
                                          uint32_t today, int layer, uint8_t mode,
                                          uint32_t counter) {
  BoxLegacySpec spec;
  BoxLegacySpecOf(mode, &spec);
  const uint64_t seed =
      (static_cast<uint64_t>(role.id) * 0x9e3779b97f4a7c15ULL) ^
      (static_cast<uint64_t>(today) << 32) ^
      (static_cast<uint64_t>(BoxIdOfLayer(layer)) << 8) ^
      (static_cast<uint64_t>(spec.slot) << 4) ^
      (static_cast<uint64_t>(counter) * 0x9e3779b97f4a7c15ULL);
  std::mt19937_64 rng(seed);
  std::vector<BoxReward> rewards;
  rewards.reserve(spec.draws);
  for (uint32_t i = 0; i < spec.draws; ++i) {
    rewards.push_back(MakeBoxReward(catalog, layer, spec.diamond, rng));
  }
  return rewards;
}

void WriteBoxLegacyRows(SerBuffer* out, const std::vector<BoxReward>& rewards) {
  out->WriteU16(static_cast<uint16_t>(rewards.size()));
  for (const BoxReward& reward : rewards) WriteBoxRewardRow(out, reward);
}

// ---- 概率公示 (B6, read-only) ---------------------------------------------
// The client's PM_RateManager asks for {class list, group rows, search}; it
// renders probability as `probability * 0.01` percent (10000 = 100%). The
// shipped assets carry no original probabilities, so these tables mirror the
// self-built gacha and box models above (M27_GACHA.md §4.2/4.4). Keeping the
// data pure keeps the protocol deterministic and leaves persistence untouched.
struct RateRow {
  uint32_t id = 0;
  std::string name;
  uint16_t probability = 0;
  uint32_t count = 0;
  uint8_t type = 0;
};

struct RateGroup {
  uint32_t id = 0;
  std::string name;
  std::vector<RateRow> rows;
};

struct RateClass {
  uint8_t id = 0;
  std::string name;
  std::vector<RateGroup> groups;
};

struct RateTier {
  uint8_t star = 0;
  uint32_t weight = 0;
};

std::vector<uint32_t> RateItemPool(const Catalog& catalog,
                                   std::initializer_list<uint16_t> types,
                                   uint8_t star) {
  std::vector<uint32_t> pool;
  for (bool exact : {true, false}) {
    for (uint16_t type : types) {
      for (uint32_t id : catalog.ItemsOfType(type)) {
        const ItemProto* item = catalog.FindItem(id);
        if (item == nullptr || item->id == 0 || item->id > 0xFFFF) continue;
        if (exact && star != 0 && item->star != star) continue;
        pool.push_back(id);
      }
    }
    if (!pool.empty()) break;
    pool.clear();
  }
  std::sort(pool.begin(), pool.end());
  pool.erase(std::unique(pool.begin(), pool.end()), pool.end());
  return pool;
}

std::vector<uint32_t> RateSpiritPool(const Catalog& catalog, uint8_t star) {
  std::vector<uint32_t> pool;
  for (bool exact : {true, false}) {
    for (const auto& [id, proto] : catalog.gers()) {
      if (proto.is_light || proto.type_id == 0 || proto.type_id > 0xFFFF) continue;
      if (exact && star != 0 && proto.star != star) continue;
      pool.push_back(id);
    }
    if (!pool.empty()) break;
    pool.clear();
  }
  std::sort(pool.begin(), pool.end());
  pool.erase(std::unique(pool.begin(), pool.end()), pool.end());
  return pool;
}

void AddUniformRateRows(RateGroup* group, const std::vector<uint32_t>& pool,
                        uint8_t type) {
  if (pool.empty()) return;
  const uint32_t base = 10000u / static_cast<uint32_t>(pool.size());
  const uint32_t remainder = 10000u % static_cast<uint32_t>(pool.size());
  for (size_t i = 0; i < pool.size(); ++i) {
    RateRow row;
    row.id = pool[i];
    row.probability = static_cast<uint16_t>(
        base + (static_cast<uint32_t>(i) < remainder ? 1u : 0u));
    row.type = type;
    group->rows.push_back(std::move(row));
  }
}

void AddGachaStarGroup(std::vector<RateGroup>* groups, const std::string& name,
                       const std::vector<RateTier>& tiers,
                       const std::string& star_suffix, uint8_t type) {
  RateGroup group;
  group.name = name;
  for (const RateTier& tier : tiers) {
    RateRow row;
    row.name = std::to_string(static_cast<unsigned>(tier.star)) + "星" + star_suffix;
    row.probability = static_cast<uint16_t>(tier.weight * 100u);
    row.type = type;
    group.rows.push_back(std::move(row));
  }
  groups->push_back(std::move(group));
}

std::vector<RateClass> BuildRateClasses(const Catalog& catalog) {
  std::vector<RateClass> classes;

  // 1. 扭蛋概率: exact star weights from BoxStarForDraw.
  RateClass gacha;
  gacha.id = 1;
  gacha.name = "扭蛋概率";
  AddGachaStarGroup(&gacha.groups, "精灵扭蛋（物品抽）",
                    {{3, 70}, {4, 25}, {5, 5}}, "精灵", 0);
  AddGachaStarGroup(&gacha.groups, "精灵扭蛋（钻石抽）",
                    {{4, 75}, {5, 25}}, "精灵", 0);
  AddGachaStarGroup(&gacha.groups, "精灵装备扭蛋（物品抽）",
                    {{2, 25}, {3, 35}, {4, 25}, {5, 10}, {6, 5}}, "装备", 1);
  AddGachaStarGroup(&gacha.groups, "精灵装备扭蛋（钻石抽）",
                    {{4, 30}, {5, 40}, {6, 20}, {7, 10}}, "装备", 1);
  AddGachaStarGroup(&gacha.groups, "训练师装备扭蛋（物品抽）",
                    {{4, 35}, {5, 35}, {6, 20}, {7, 10}}, "训练师装备", 1);
  AddGachaStarGroup(&gacha.groups, "训练师装备扭蛋（钻石抽）",
                    {{5, 35}, {6, 35}, {7, 30}}, "训练师装备", 1);
  classes.push_back(std::move(gacha));

  // 2. 装备礼盒 11..17: same-star Type 50..55 items, uniform inside the pool.
  RateClass equip;
  equip.id = 2;
  equip.name = "装备礼盒";
  for (uint32_t box_id = 11; box_id <= 17; ++box_id) {
    const ItemProto* box = catalog.FindItem(box_id);
    if (box == nullptr) continue;
    RateGroup group;
    group.id = box_id;
    AddUniformRateRows(&group, RateItemPool(catalog, {50, 51, 52, 53, 54, 55},
                                            box->star),
                       1);
    equip.groups.push_back(std::move(group));
  }
  classes.push_back(std::move(equip));

  // 3. 精灵蛋 21..26: one truthful aggregate row per box (the 7-star pool has
  // 729 entries, so listing every spirit would create a huge CCListView node).
  RateClass eggs;
  eggs.id = 3;
  eggs.name = "精灵蛋";
  for (uint32_t box_id = 21; box_id <= 26; ++box_id) {
    const ItemProto* box = catalog.FindItem(box_id);
    if (box == nullptr) continue;
    const std::vector<uint32_t> pool = RateSpiritPool(catalog, box->star);
    if (pool.empty()) continue;
    RateGroup group;
    group.id = box_id;
    RateRow row;
    row.name = std::to_string(static_cast<unsigned>(box->star)) + "星精灵（" +
               std::to_string(pool.size()) + "种等概率）";
    row.probability = 10000;
    group.rows.push_back(std::move(row));
    eggs.groups.push_back(std::move(group));
  }
  classes.push_back(std::move(eggs));

  // 4. 其他礼盒: trainer boxes 70..76, Z crystals 134..137, keystones 158..161
  // and the fixed coin box 21510, matching MakeBoxItemReward.
  RateClass others;
  others.id = 4;
  others.name = "其他礼盒";
  for (uint32_t box_id = 70; box_id <= 76; ++box_id) {
    const ItemProto* box = catalog.FindItem(box_id);
    if (box == nullptr) continue;
    RateGroup group;
    group.id = box_id;
    AddUniformRateRows(&group, RateItemPool(catalog, {94, 95}, box->star), 1);
    others.groups.push_back(std::move(group));
  }
  for (uint32_t box_id = 134; box_id <= 137; ++box_id) {
    const ItemProto* box = catalog.FindItem(box_id);
    if (box == nullptr) continue;
    RateGroup group;
    group.id = box_id;
    AddUniformRateRows(&group, RateItemPool(catalog, {95}, box->star), 1);
    others.groups.push_back(std::move(group));
  }
  for (uint32_t box_id = 158; box_id <= 161; ++box_id) {
    const ItemProto* box = catalog.FindItem(box_id);
    if (box == nullptr) continue;
    RateGroup group;
    group.id = box_id;
    AddUniformRateRows(&group, RateItemPool(catalog, {94}, box->star), 1);
    others.groups.push_back(std::move(group));
  }
  if (catalog.FindItem(kBoxCoin1000Id) != nullptr) {
    RateGroup group;
    group.id = kBoxCoin1000Id;
    RateRow row;
    row.name = "金币";
    row.probability = 10000;
    row.count = kBoxCoin1000Amount;
    row.type = 1;
    group.rows.push_back(std::move(row));
    others.groups.push_back(std::move(group));
  }
  classes.push_back(std::move(others));
  return classes;
}

std::string RateGroupTitle(const Catalog& catalog, const RateGroup& group) {
  if (group.id == 0) return group.name;
  const ItemProto* item = catalog.FindItem(group.id);
  return item == nullptr ? group.name : item->name;
}

std::string RateRowTitle(const Catalog& catalog, const RateRow& row) {
  if (row.id == 0) return row.name;
  if (row.type == 1) {
    const ItemProto* item = catalog.FindItem(row.id);
    return item == nullptr ? row.name : item->name;
  }
  const auto it = catalog.gers().find(row.id);
  return it == catalog.gers().end() ? row.name : it->second.name;
}

std::string LowerAscii(std::string text) {
  for (char& ch : text) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  return text;
}

void WriteRateGroup(SerBuffer* out, const RateGroup& group) {
  out->WriteU32(group.id);
  out->WriteString(group.name);
  out->WriteU16(static_cast<uint16_t>(group.rows.size()));
  for (const RateRow& row : group.rows) {
    out->WriteU32(row.id);
    out->WriteString(row.name);
    out->WriteU16(row.probability);
    out->WriteU32(row.count);
    out->WriteU8(row.type);
  }
}

}  // namespace

void World::OnBoxShopInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // sc_box_shop_info @0x1f61e60 reads u16 count and then each row as
  // {u16 id, u32 cost1, u32 cost10, u8 isOpenActivity, u32 discount,
  // u32 endtime}. The panel indexes the array by its tab (0/1/2), so the order
  // must be 精灵 -> 精灵装备 -> 训练师装备 even though the last id is 24100.
  out->WriteU16(3);
  for (int layer = 0; layer < 3; ++layer) {
    const uint32_t box_id = BoxIdOfLayer(layer);
    const ShopBoxProto* box = catalog_->FindShopBox(box_id);
    // 24100 is not in xml/shop/box; the shipped table's 24001..24004 all use
    // 400/4000, so that is the fallback.
    const uint32_t cost1 = box != nullptr && box->cost1 != 0 ? box->cost1 : 400;
    const uint32_t cost10 = box != nullptr && box->cost10 != 0 ? box->cost10 : 4000;
    out->WriteU16(static_cast<uint16_t>(box_id));
    out->WriteU32(cost1);
    out->WriteU32(cost10);
    out->WriteU8(1);   // isOpenActivity: all three cards are always shown
    out->WriteU32(0);  // discount
    out->WriteU32(0);  // endtime (0 = no countdown on the card)
  }
}

void World::OnBoxGetSpiritEquipCount(SessionState* session, SerBuffer* in,
                                     SerBuffer* out) {
  (void)session;
  (void)in;
  // sc_box_get_spirit_equip_count @0x1f62144 expects exactly three
  // TK_ShopBoxTemplete objects (it returns early when count != 3). The nine u32
  // are ordered:
  //   needCallTimes[0], needCallTimes[1],
  //   itemID[0], itemCount[0], itemID[1], itemCount[1],
  //   needCallTimes[2], itemID[2], itemCount[2].
  // needCallTimes is the per-draw currency cost (1 精灵球 / 装备神石 / 能量陀螺);
  // itemCount is the stack amount the button advertises (also 1). The actual
  // owned counts are read from the client's ItemManager.
  out->WriteU32(1);
  out->WriteU32(1);
  out->WriteU32(kBoxSpiritItemId);
  out->WriteU32(1);
  out->WriteU32(kBoxSpiritEquipItemId);
  out->WriteU32(1);
  out->WriteU32(1);
  out->WriteU32(kBoxTrainerEquipItemId);
  out->WriteU32(1);
}

void World::OnBoxFreeInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // sc_box_free_info @0x1f64e78 reads eight u8 straight into the manager:
  // gerTime1, gerTime2, itemTime1, itemTime2, trainerTime1, trainerTime2,
  // itemfreeTimeMax, buyfreeTimeMax. The client subtracts TimeN from the matching
  // Max to decide whether the free button or the purchase button is shown.
  Role* role = RoleOf(session);
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  const uint32_t keys[6] = {
      kDailyBoxFreeSpiritItem,    kDailyBoxFreeSpiritDiamond,
      kDailyBoxFreeEquipItem,     kDailyBoxFreeEquipDiamond,
      kDailyBoxFreeTrainerItem,   kDailyBoxFreeTrainerDiamond,
  };
  for (uint32_t key : keys) {
    const uint32_t used = role == nullptr ? 0 : role->DailyCounterValue(today, key);
    out->WriteU8(static_cast<uint8_t>(std::min<uint32_t>(used, 255)));
  }
  out->WriteU8(kBoxFreeItemMax);
  out->WriteU8(kBoxFreeDiamondMax);
}

void World::OnBoxFreeOpen(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint8_t free_id = 0;
  if (!in->ReadU8(&free_id)) {
    out->WriteU8(3);
    return;
  }
  int layer = -1;
  bool diamond = false;
  switch (free_id) {
    case 1: layer = 0; break;
    case 2: layer = 1; break;
    case 100: layer = 2; break;
    case 11: layer = 0; diamond = true; break;
    case 12: layer = 1; diamond = true; break;
    case 110: layer = 2; diamond = true; break;
    default: break;
  }
  Role* role = RoleOf(session);
  if (role == nullptr || layer < 0) {
    out->WriteU8(3);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  const uint32_t key = BoxFreeKey(layer, diamond);
  const uint32_t used = role->DailyCounterValue(today, key);
  if (used >= BoxFreeMax(diamond)) {
    // sc_box_free_open status 2 is the "免费次数已用完" branch: it shows text
    // 20000220 and immediately asks cs_box_free_info for the updated counts.
    out->WriteU8(2);
    return;
  }
  role->AddDailyCounter(today, key, 1);
  const uint64_t seed = (static_cast<uint64_t>(role->id) * 0x9e3779b97f4a7c15ULL) ^
                        (static_cast<uint64_t>(today) << 32) ^
                        (static_cast<uint64_t>(BoxIdOfLayer(layer)) << 8) ^
                        (diamond ? 1u : 0u) ^ used;
  std::mt19937_64 rng(seed);
  std::vector<BoxReward> rewards;
  rewards.push_back(MakeBoxReward(*catalog_, layer, diamond, rng));
  std::vector<RewardEntry> item_entries;
  const GrantedRewards granted = ApplyBoxRewards(role, rewards, &item_entries);
  repository_->SaveRole(*role);
  out->WriteU8(1);
  out->WriteU16(1);
  WriteBoxRewardRow(out, rewards.front());
  PushItems(session, granted.items, granted.new_items, /*pre_push=*/true);
  PushGersNew(session, *role, granted.new_ger_indices, /*pre_push=*/true);
  std::printf("[world] box free role=%lld id=%u layer=%d diamond=%d used=%u "
              "reward_type=%u reward=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(free_id), layer,
              diamond ? 1 : 0, used + 1, static_cast<unsigned>(rewards.front().wire_type),
              static_cast<unsigned>(rewards.front().type_id));
}

void World::OnBoxShop(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint32_t box_id = 0;
  uint8_t mode = 0;
  if (!in->ReadU32(&box_id) || !in->ReadU8(&mode)) {
    out->WriteU8(4);
    return;
  }
  const int layer = BoxLayerOf(box_id);
  const bool item_mode = mode == 0 || mode == 4;
  const bool diamond_mode = mode == 1 || mode == 2;
  if (layer < 0 || (!item_mode && !diamond_mode)) {
    out->WriteU8(4);
    return;
  }
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(4);
    return;
  }
  const uint32_t canonical_id = BoxIdOfLayer(layer);
  const ShopBoxProto* box = catalog_->FindShopBox(canonical_id);
  const uint32_t cost1 = box != nullptr && box->cost1 != 0 ? box->cost1 : 400;
  const uint32_t cost10 = box != nullptr && box->cost10 != 0 ? box->cost10 : 4000;
  const uint32_t draws = (mode == 2 || mode == 4) ? 10 : 1;
  const uint32_t currency_item = BoxCurrencyOfLayer(layer);
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  if (item_mode) {
    // needCallTimes is 1 currency item per pull, so a 10-pull (mode 4) costs 10.
    const uint32_t need = draws;
    if (!role->ConsumeItem(currency_item, need)) {
      out->WriteU8(5);
      return;
    }
  } else {
    const uint32_t cost = mode == 1 ? cost1 : cost10;
    if (role->diamond < static_cast<int64_t>(cost)) {
      out->WriteU8(3);
      return;
    }
    role->diamond -= cost;
    role->AddDailyCounter(today, kDailySpendDiamond, cost);
  }
  const uint64_t seed = (static_cast<uint64_t>(role->id) * 0x9e3779b97f4a7c15ULL) ^
                        (static_cast<uint64_t>(today) << 32) ^
                        (static_cast<uint64_t>(canonical_id) << 8) ^
                        (static_cast<uint64_t>(mode) << 4) ^
                        static_cast<uint64_t>(role->gers.size());
  std::mt19937_64 rng(seed);
  std::vector<BoxReward> rewards;
  rewards.reserve(draws);
  for (uint32_t i = 0; i < draws; ++i) {
    rewards.push_back(MakeBoxReward(*catalog_, layer, diamond_mode, rng));
  }
  std::vector<RewardEntry> item_entries;
  const GrantedRewards granted = ApplyBoxRewards(role, rewards, &item_entries);
  repository_->SaveRole(*role);
  out->WriteU8(1);
  out->WriteU16(static_cast<uint16_t>(draws));
  for (const BoxReward& reward : rewards) WriteBoxRewardRow(out, reward);
  if (item_mode) PushItemCounts(session, {currency_item}, /*pre_push=*/true);
  PushItems(session, granted.items, granted.new_items, /*pre_push=*/true);
  PushGersNew(session, *role, granted.new_ger_indices, /*pre_push=*/true);
  if (diamond_mode) {
    PushCurrency(session, /*pre_push=*/true);
    PushTaskChange(session, {kTaskConditionSpendDiamond}, /*boxes=*/false,
                   /*pre_push=*/true);
  }
  std::printf("[world] box shop role=%lld box=%u mode=%u draws=%u diamond=%lld "
              "reward_type0=%u reward0=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(canonical_id),
              static_cast<unsigned>(mode), draws,
              static_cast<long long>(role->diamond),
              static_cast<unsigned>(rewards.front().wire_type),
              static_cast<unsigned>(rewards.front().type_id));
}

void World::OnBoxShopView(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint32_t box_id = 0;
  uint8_t mode = 0;
  if (!in->ReadU32(&box_id) || !in->ReadU8(&mode)) {
    out->WriteU8(3);
    return;
  }
  const int layer = BoxLayerOf(box_id);
  BoxLegacySpec spec;
  Role* role = RoleOf(session);
  if (layer < 0 || !BoxLegacySpecOf(mode, &spec) || role == nullptr) {
    out->WriteU8(3);
    return;
  }
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  const uint32_t key = BoxLegacyOfferKey(layer, spec.slot);
  const uint32_t counter = role->DailyCounterValue(today, key);
  const std::vector<BoxReward> rewards =
      MakeBoxLegacyOffer(*catalog_, *role, today, layer, mode, counter);
  out->WriteU8(1);
  WriteBoxLegacyRows(out, rewards);
  std::printf("[world] box legacy view role=%lld box=%u mode=%u slot=%d "
              "counter=%u rows=%zu\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(BoxIdOfLayer(layer)),
              static_cast<unsigned>(mode), spec.slot, counter, rewards.size());
}

void World::OnBoxShopRefresh(SessionState* session, SerBuffer* in,
                             SerBuffer* out) {
  uint32_t box_id = 0;
  uint8_t mode = 0;
  if (!in->ReadU32(&box_id) || !in->ReadU8(&mode)) {
    out->WriteU8(3);
    return;
  }
  const int layer = BoxLayerOf(box_id);
  BoxLegacySpec spec;
  Role* role = RoleOf(session);
  if (layer < 0 || !BoxLegacySpecOf(mode, &spec) || role == nullptr) {
    out->WriteU8(3);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  const uint32_t key = BoxLegacyOfferKey(layer, spec.slot);
  const uint32_t counter = role->AddDailyCounter(today, key, 1);
  const std::vector<BoxReward> rewards =
      MakeBoxLegacyOffer(*catalog_, *role, today, layer, mode, counter);
  repository_->SaveRole(*role);
  out->WriteU8(1);
  WriteBoxLegacyRows(out, rewards);
  out->WriteU32(LocalDayEnd(now));
  std::printf("[world] box legacy refresh role=%lld box=%u mode=%u slot=%d "
              "counter=%u rows=%zu\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(BoxIdOfLayer(layer)),
              static_cast<unsigned>(mode), spec.slot, counter, rewards.size());
}

void World::OnBoxShopGet(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint32_t box_id = 0;
  uint8_t mode = 0;
  if (!in->ReadU32(&box_id) || !in->ReadU8(&mode)) {
    out->WriteU8(3);
    return;
  }
  const int layer = BoxLayerOf(box_id);
  BoxLegacySpec spec;
  Role* role = RoleOf(session);
  if (layer < 0 || !BoxLegacySpecOf(mode, &spec) || role == nullptr) {
    out->WriteU8(3);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  const uint32_t key = BoxLegacyOfferKey(layer, spec.slot);
  const uint32_t counter = role->DailyCounterValue(today, key);
  const std::vector<BoxReward> rewards =
      MakeBoxLegacyOffer(*catalog_, *role, today, layer, mode, counter);
  const uint32_t canonical_id = BoxIdOfLayer(layer);
  const uint32_t currency_item = BoxCurrencyOfLayer(layer);
  if (!spec.diamond) {
    if (!role->ConsumeItem(currency_item, spec.draws)) {
      out->WriteU8(3);
      return;
    }
  } else {
    const ShopBoxProto* box = catalog_->FindShopBox(canonical_id);
    const uint32_t cost1 = box != nullptr && box->cost1 != 0 ? box->cost1 : 400;
    const uint32_t cost10 = box != nullptr && box->cost10 != 0 ? box->cost10 : 4000;
    const uint32_t cost = spec.draws == 1 ? cost1 : cost10;
    if (role->diamond < static_cast<int64_t>(cost)) {
      out->WriteU8(3);
      return;
    }
    role->diamond -= cost;
    role->AddDailyCounter(today, kDailySpendDiamond, cost);
  }
  std::vector<RewardEntry> item_entries;
  const GrantedRewards granted = ApplyBoxRewards(role, rewards, &item_entries);
  role->AddDailyCounter(today, key, 1);
  repository_->SaveRole(*role);
  out->WriteU8(1);
  if (!spec.diamond) PushItemCounts(session, {currency_item}, /*pre_push=*/true);
  PushItems(session, granted.items, granted.new_items, /*pre_push=*/true);
  PushGersNew(session, *role, granted.new_ger_indices, /*pre_push=*/true);
  if (spec.diamond) {
    PushCurrency(session, /*pre_push=*/true);
    PushTaskChange(session, {kTaskConditionSpendDiamond}, /*boxes=*/false,
                   /*pre_push=*/true);
  }
  std::printf("[world] box legacy get role=%lld box=%u mode=%u slot=%d "
              "counter=%u rows=%zu diamond=%lld\n",
              static_cast<long long>(role->id), static_cast<unsigned>(canonical_id),
              static_cast<unsigned>(mode), spec.slot, counter, rewards.size(),
              static_cast<long long>(role->diamond));
}

void World::OnBoxFreeGet(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint8_t free_id = 0;
  if (!in->ReadU8(&free_id)) {
    out->WriteU8(3);
    return;
  }
  int layer = -1;
  switch (free_id) {
    case 1:
    case 11: layer = 0; break;
    case 2:
    case 12: layer = 1; break;
    case 100:
    case 110: layer = 2; break;
    default: break;
  }
  Role* role = RoleOf(session);
  if (layer < 0 || role == nullptr) {
    out->WriteU8(3);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  const uint32_t free_key = BoxFreeKey(layer, /*diamond=*/true);
  const uint32_t used = role->DailyCounterValue(today, free_key);
  if (used >= BoxFreeMax(/*diamond=*/true)) {
    out->WriteU8(2);
    return;
  }
  BoxLegacySpec spec;
  BoxLegacySpecOf(1, &spec);
  const uint32_t offer_key = BoxLegacyOfferKey(layer, spec.slot);
  const uint32_t counter = role->DailyCounterValue(today, offer_key);
  const std::vector<BoxReward> rewards =
      MakeBoxLegacyOffer(*catalog_, *role, today, layer, 1, counter);
  std::vector<RewardEntry> item_entries;
  const GrantedRewards granted = ApplyBoxRewards(role, rewards, &item_entries);
  role->AddDailyCounter(today, offer_key, 1);
  role->AddDailyCounter(today, free_key, 1);
  repository_->SaveRole(*role);
  out->WriteU8(1);
  PushItems(session, granted.items, granted.new_items, /*pre_push=*/true);
  PushGersNew(session, *role, granted.new_ger_indices, /*pre_push=*/true);
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0 ||
      granted.medal != 0) {
    PushCurrency(session, /*pre_push=*/true);
  }
  std::printf("[world] box legacy free role=%lld id=%u layer=%d used=%u "
              "offer_counter=%u rows=%zu\n",
              static_cast<long long>(role->id), static_cast<unsigned>(free_id), layer,
              used + 1, counter, rewards.size());
}

void World::OnBoxTicketInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // sc_box_ticket_info @0x1d08cac: two u16 costs in this order.
  out->WriteU16(kTicketCostOne);
  out->WriteU16(kTicketCostTen);
}

void World::OnBoxTicketShop(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint8_t mode = 0;
  if (!in->ReadU8(&mode)) {
    out->WriteU8(2);
    return;
  }
  const uint32_t draws = mode == 1 ? 1u : (mode == 2 ? 10u : 0u);
  if (draws == 0) {
    out->WriteU8(2);
    return;
  }
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(2);
    return;
  }
  const uint32_t cost = mode == 1 ? kTicketCostOne : kTicketCostTen;
  if (role->ticket < cost) {
    out->WriteU8(2);
    return;
  }
  const std::vector<uint32_t>& pool = catalog_->ticket_spirits();
  if (pool.empty()) {
    out->WriteU8(2);
    return;
  }
  const uint32_t before = role->ticket;
  role->ticket -= cost;
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  const uint64_t seed =
      (static_cast<uint64_t>(role->id) * 0x9e3779b97f4a7c15ULL) ^
      (static_cast<uint64_t>(today) << 32) ^
      (static_cast<uint64_t>(before) * 0x9e3779b97f4a7c15ULL) ^
      static_cast<uint64_t>(mode);
  std::mt19937_64 rng(seed);
  std::vector<uint32_t> drawn;
  drawn.reserve(draws);
  std::vector<size_t> new_ger_indices;
  for (uint32_t i = 0; i < draws; ++i) {
    const uint32_t type_id =
        pool[std::uniform_int_distribution<size_t>(0, pool.size() - 1)(rng)];
    drawn.push_back(type_id);
    Ger ger;
    ger.type_id = type_id;
    const GerProto* proto = catalog_->FindGer(type_id);
    ger.star = proto == nullptr || proto->star == 0 ? 1 : proto->star;
    role->gers.push_back(ger);
    new_ger_indices.push_back(role->gers.size() - 1);
  }
  repository_->SaveRole(*role);
  PushTicket(session, /*pre_push=*/true);
  PushGersNew(session, *role, new_ger_indices, /*pre_push=*/true);
  out->WriteU8(1);
  out->WriteU16(static_cast<uint16_t>(drawn.size()));
  for (uint32_t type_id : drawn) {
    // Type 7 is the spirit branch of sc_box_ticket_shop @0x1d08760; the packed
    // u32 is type_id << 16 | count and each draw is one spirit.
    out->WriteU8(7);
    out->WriteU32((type_id << 16) | 1u);
  }
  std::printf("[world] box ticket shop role=%lld mode=%u draws=%u ticket=%u->%u "
              "first=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(mode), draws,
              before, role->ticket, drawn.front());
}

void World::OpenBoxItems(SessionState* session, SerBuffer* out,
                         uint32_t item_id, uint32_t count) {
  Role* role = RoleOf(session);
  if (role == nullptr || item_id == 0 || item_id > 0xFFFF || count == 0 ||
      count > kBoxItemOpenMax) {
    out->WriteU8(kBoxItemRefused);
    return;
  }
  const ItemProto* box = catalog_->FindItem(item_id);
  if (box == nullptr || box->type != kBoxItemType) {
    out->WriteU8(kBoxItemRefused);
    return;
  }
  const ItemStack* stack = role->FindItem(item_id);
  if (stack == nullptr || stack->count < count) {
    out->WriteU8(kBoxItemRefused);
    return;
  }
  const uint32_t before = stack->count;
  if (!role->ConsumeItem(item_id, count)) {
    out->WriteU8(kBoxItemRefused);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  const uint64_t seed = (static_cast<uint64_t>(role->id) * 0x9e3779b97f4a7c15ULL) ^
                        (static_cast<uint64_t>(today) << 32) ^
                        (static_cast<uint64_t>(item_id) << 8) ^
                        static_cast<uint64_t>(before);
  std::mt19937_64 rng(seed);
  std::vector<BoxReward> rewards;
  rewards.reserve(count);
  for (uint32_t i = 0; i < count; ++i) {
    AppendBoxReward(&rewards, MakeBoxItemReward(*catalog_, *box, rng));
  }
  std::vector<RewardEntry> item_entries;
  const GrantedRewards granted = ApplyBoxRewards(role, rewards, &item_entries);
  repository_->SaveRole(*role);
  out->WriteU8(kBoxItemOk);
  out->WriteU16(static_cast<uint16_t>(rewards.size()));
  for (const BoxReward& reward : rewards) WriteBoxRewardRow(out, reward);
  out->WriteU16(static_cast<uint16_t>(item_id));
  // sc_box_item / sc_box_item_multi call ItemManager::removeItemByTypeID with
  // the trailing itemId themselves, so the consumed box stack must NOT also be
  // pushed as 0x297b/0x2976 (that would remove the same box twice).
  PushItems(session, granted.items, granted.new_items, /*pre_push=*/true);
  PushGersNew(session, *role, granted.new_ger_indices, /*pre_push=*/true);
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0 ||
      granted.medal != 0) {
    PushCurrency(session, /*pre_push=*/true);
  }
  std::printf("[world] box open role=%lld box=%u count=%u left=%u rows=%zu "
              "reward_type0=%u reward0=%u coin=%lld\n",
              static_cast<long long>(role->id), static_cast<unsigned>(item_id),
              static_cast<unsigned>(count), static_cast<unsigned>(before - count),
              rewards.size(), static_cast<unsigned>(rewards.front().wire_type),
              static_cast<unsigned>(rewards.front().type_id),
              static_cast<long long>(role->gold));
}

void World::OnBoxItem(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint16_t item_id = 0;
  if (!in->ReadU16(&item_id)) {
    out->WriteU8(kBoxItemRefused);
    return;
  }
  OpenBoxItems(session, out, item_id, 1);
}

void World::OnBoxItemMulti(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint16_t item_id = 0;
  uint32_t count = 0;
  if (!in->ReadU16(&item_id) || !in->ReadU32(&count)) {
    out->WriteU8(kBoxItemRefused);
    return;
  }
  OpenBoxItems(session, out, item_id, count);
}

void World::OnBoxShopBoxDtl(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // sc_box_shopboxdtl @0x12f48dc reads 3 cards x 3 u32 into
  // PM_CallShopTemple::setShopRefreshTime(value, mode). Each value is compared
  // with SocketClient::getServerTime by PM_NodeCardBoxItem::onResh/timeTime;
  // the next local midnight is the daily refresh boundary (M27 slice 2).
  const uint32_t refresh_at =
      LocalDayEnd(static_cast<int64_t>(std::time(nullptr)));
  for (int i = 0; i < 9; ++i) out->WriteU32(refresh_at);
}

void World::OnRateInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  const std::vector<RateClass> classes = BuildRateClasses(*catalog_);
  out->WriteU16(static_cast<uint16_t>(classes.size()));
  for (const RateClass& cls : classes) {
    out->WriteU8(cls.id);
    out->WriteString(cls.name);
  }
  std::printf("[world] rate info classes=%zu\n", classes.size());
}

void World::OnRateClass(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  uint8_t class_id = 0;
  if (!in->ReadU8(&class_id)) {
    out->WriteU8(0);
    out->WriteU16(0);
    return;
  }
  const std::vector<RateClass> classes = BuildRateClasses(*catalog_);
  const RateClass* selected = nullptr;
  for (const RateClass& cls : classes) {
    if (cls.id == class_id) {
      selected = &cls;
      break;
    }
  }
  out->WriteU8(class_id);
  if (selected == nullptr) {
    out->WriteU16(0);
    std::printf("[world] rate class id=%u groups=0 rows=0\n",
                static_cast<unsigned>(class_id));
    return;
  }
  out->WriteU16(static_cast<uint16_t>(selected->groups.size()));
  size_t rows = 0;
  for (const RateGroup& group : selected->groups) {
    WriteRateGroup(out, group);
    rows += group.rows.size();
  }
  std::printf("[world] rate class id=%u groups=%zu rows=%zu\n",
              static_cast<unsigned>(class_id), selected->groups.size(), rows);
}

void World::OnRateSearch(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  uint16_t id_count = 0;
  if (!in->ReadU16(&id_count)) {
    out->WriteU16(0);
    out->WriteString("");
    out->WriteU16(0);
    return;
  }
  std::vector<uint32_t> ids;
  ids.reserve(id_count);
  for (uint16_t i = 0; i < id_count; ++i) {
    uint32_t id = 0;
    if (!in->ReadU32(&id)) {
      out->WriteU16(0);
      out->WriteString("");
      out->WriteU16(0);
      return;
    }
    ids.push_back(id);
  }
  std::string keyword;
  if (!in->ReadString(&keyword)) {
    out->WriteU16(0);
    out->WriteString("");
    out->WriteU16(0);
    return;
  }
  const std::vector<RateClass> classes = BuildRateClasses(*catalog_);
  const std::string needle = LowerAscii(keyword);
  std::unordered_set<uint32_t> id_set(ids.begin(), ids.end());
  std::vector<const RateGroup*> matches;
  size_t rows = 0;
  for (const RateClass& cls : classes) {
    for (const RateGroup& group : cls.groups) {
      bool match = needle.empty();
      if (!match) {
        match = LowerAscii(RateGroupTitle(*catalog_, group)).find(needle) !=
                std::string::npos;
      }
      if (!match) {
        for (const RateRow& row : group.rows) {
          if (LowerAscii(RateRowTitle(*catalog_, row)).find(needle) !=
              std::string::npos) {
            match = true;
            break;
          }
        }
      }
      if (!match && group.id != 0 && id_set.count(group.id) != 0) match = true;
      if (!match) {
        for (const RateRow& row : group.rows) {
          if (row.id != 0 && id_set.count(row.id) != 0) {
            match = true;
            break;
          }
        }
      }
      if (!match) continue;
      matches.push_back(&group);
      rows += group.rows.size();
    }
  }
  out->WriteU16(id_count);
  for (uint32_t id : ids) out->WriteU32(id);
  out->WriteString(keyword);
  out->WriteU16(static_cast<uint16_t>(matches.size()));
  for (const RateGroup* group : matches) WriteRateGroup(out, *group);
  std::printf("[world] rate search ids=%zu keyword=\"%s\" groups=%zu rows=%zu\n",
              ids.size(), keyword.c_str(), matches.size(), rows);
}

void World::OnDSignInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_dSign_info (0x4206) has no body and 0x4207 has *no status byte*: the
  // first field is BirthDay (u32). A role-less socket still has to get the full
  // shape, because the parser reads every slot unconditionally; an empty month
  // list is the client's own "no data" case (findMonthData returns null and
  // onResetWnd bails out before building the calendar).
  Role* role = RoleOf(session);
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const LocalDate today = LocalNow(now);
  const uint32_t month_prefix = today.year * 100 + today.month;
  uint32_t sign_bitmap = 0;
  uint32_t month_days = 0;
  uint32_t streak = 0;
  if (role != nullptr) {
    for (uint32_t key : role->daily_sign_days) {
      if (key / 100 != month_prefix) continue;
      const uint32_t mday = key % 100;
      if (mday >= 1 && mday <= 31) sign_bitmap |= 1u << (mday - 1);
      ++month_days;
    }
    // 连续签到天数 for the 7-day box (cs_dSign_get_sevenReward 0x420C). A missed
    // day resets it, and the box pays once per completed 7-day cycle.
    streak = DailySignStreak(*role, now);
  }
  out->WriteU32(0);  // BirthDay (not modelled)
  out->WriteU32(streak);
  out->WriteU32(role == nullptr ? 0 : static_cast<uint32_t>(role->daily_sign_days.size()));
  // The monthly box's reward icons are drawn from this list (the client walks
  // its own serverMonthRewardArray while it lays out the box), so send the local
  // month's `<rewardmouth>` items even before the claim is available. A missing
  // row simply means "no icons", which the parser tolerates.
  const DailySignMonthProto* month_proto =
      catalog_->FindDailySignMonth(static_cast<uint8_t>(today.month));
  std::vector<RewardEntry> month_rewards;
  if (month_proto != nullptr) {
    for (uint32_t item_id : month_proto->item_ids) {
      if (item_id != 0) month_rewards.push_back(RewardEntry{1, item_id, 1});
    }
  }
  if (role == nullptr) {
    out->WriteU16(0);  // no month rows
  } else {
    out->WriteU16(1);
    out->WriteU32(FirstDayOfMonth(today.year, today.month));
    out->WriteU32(sign_bitmap);
    out->WriteU16(static_cast<uint16_t>(month_days));
    // +0x22 monthRewardClaimed, read by cs_dSign_get_monReward's own check.
    out->WriteU8(role->MonthRewardClaimed(month_prefix) ? 1 : 0);
  }
  out->WriteU8(role != nullptr && role->HasDailySign(today.day) ? 1 : 0);  // TodaySignedMon
  out->WriteU32(0);  // LastMonSignDate
  out->WriteU16(static_cast<uint16_t>(month_rewards.size()));
  for (const RewardEntry& entry : month_rewards) WriteRewardValue(out, entry);
  if (role == nullptr) {
    out->WriteU16(0);  // LeftDrawCount
    out->WriteU16(0);  // PoolLv
    out->WriteU16(0);  // PoolLvUpLeftTimes
    out->WriteU32(0);  // ChipNum
  } else {
    const uint32_t today = LocalDay(now);
    out->WriteU16(DSignPoolLeftToday(*role, today));
    out->WriteU16(role->dsign_pool_lv);
    out->WriteU16(DSignPoolLvUpLeft(*role, *catalog_));
    out->WriteU32(role->dsign_chips);
  }
}

void World::OnDSignSign(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_dSign_sign (0x4208) has no body. The day is the local mday, and the
  // rewards are xml/sign's row for that day (all rewardtype=1). One sign per
  // calendar day: a second request answers 2, which is the client's
  // 「已经签到过」 path (the only status it shows a message for).
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kDSignRefused);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const LocalDate today = LocalNow(now);
  const DailySignProto* sign = catalog_->FindDailySign(static_cast<uint8_t>(today.mday));
  if (sign == nullptr || sign->rewards.empty()) {
    out->WriteU8(kDSignRefused);
    return;
  }
  if (!role->RecordDailySign(today.day)) {
    std::printf("[world] dsign role=%lld day=%u already signed\n",
                static_cast<long long>(role->id), today.day);
    out->WriteU8(kDSignRefused);
    return;
  }
  const GrantedRewards granted = GrantRewards(role, sign->rewards);
  // The bag only refreshes on cs_item_bag (0x2969) and the panel does not
  // resend it while open, so each grant needs its own 0x2975 frame.
  PushItems(session, granted.items, granted.new_items);
  repository_->SaveRole(*role);

  out->WriteU8(kDSignOk);
  out->WriteU16(static_cast<uint16_t>(sign->rewards.size()));
  for (const RewardEntry& entry : sign->rewards) WriteRewardValue(out, entry);
  out->WriteU32(role->dsign_chips);  // ChipNum (slot-machine wallet)
  PushCurrency(session);
  std::printf("[world] dsign role=%lld day=%u rewards=%zu coin=%u diamond=%u badge=%u "
              "items=%zu streak-total=%zu\n",
              static_cast<long long>(role->id), today.day, sign->rewards.size(),
              granted.coin, granted.gold, granted.badge, granted.items.size(),
              role->daily_sign_days.size());
}

void World::OnDSignReSign(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_dSign_reSign (0x420A) is sent by PM_NewNodeDailyReward::commit
  // @0x1985e2c after the client checked the card's xml/sign `price` against the
  // wallet: {u32 monthStartTime, u16 day}. The month is startTime's local month
  // (PM_EveryMonthData+0x18), not an index, so a past month works the same way
  // as the current one. 0x420B status 2 = 钻石不足, 3 = 已经补签过.
  uint32_t start_time = 0;
  uint16_t day = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU32(&start_time) || !in->ReadU16(&day)) {
    out->WriteU8(kDSignRefused);
    return;
  }
  const std::time_t seconds = static_cast<std::time_t>(start_time);
  std::tm month_tm{};
#if defined(_WIN32)
  localtime_s(&month_tm, &seconds);
#else
  localtime_r(&seconds, &month_tm);
#endif
  if (day < 1 || day > 31) {
    out->WriteU8(kDSignRefused);
    return;
  }
  // Resolve the requested date through mktime so an impossible day (31 April)
  // is rejected instead of rolling into the next month.
  std::tm wanted = month_tm;
  wanted.tm_mday = static_cast<int>(day);
  wanted.tm_hour = 0;
  wanted.tm_min = 0;
  wanted.tm_sec = 0;
  wanted.tm_isdst = -1;
  std::tm resolved = wanted;
  if (std::mktime(&resolved) == static_cast<std::time_t>(-1) ||
      resolved.tm_mday != wanted.tm_mday || resolved.tm_mon != wanted.tm_mon ||
      resolved.tm_year != wanted.tm_year) {
    out->WriteU8(kDSignRefused);
    return;
  }
  const uint32_t year = static_cast<uint32_t>(wanted.tm_year + 1900);
  const uint32_t month = static_cast<uint32_t>(wanted.tm_mon + 1);
  const uint32_t key = year * 10000 + month * 100 + day;
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const LocalDate today = LocalNow(now);
  if (key > today.day) {  // 补签 only covers today and earlier
    out->WriteU8(kDSignRefused);
    return;
  }
  const DailySignProto* sign = catalog_->FindDailySign(static_cast<uint8_t>(day));
  if (sign == nullptr) {
    out->WriteU8(kDSignRefused);
    return;
  }
  if (role->HasDailySign(key)) {
    out->WriteU8(kDSignReSignAlready);
    return;
  }
  if (role->diamond < static_cast<int64_t>(sign->price)) {
    out->WriteU8(kDSignReSignNoDiamond);
    return;
  }
  role->diamond -= sign->price;
  role->AddDailyCounter(LocalDay(static_cast<int64_t>(std::time(nullptr))),
                        kDailySpendDiamond, sign->price);
  const GrantedRewards granted = GrantRewards(role, sign->rewards);
  role->RecordDailySign(key);
  PushItems(session, granted.items, granted.new_items);
  repository_->SaveRole(*role);
  // 补签 charges diamonds, so 145 (消耗 N 钻) moved.
  PushTaskChange(session, {kTaskConditionSpendDiamond}, /*boxes=*/false);

  out->WriteU8(kDSignOk);
  out->WriteU16(static_cast<uint16_t>(sign->rewards.size()));
  for (const RewardEntry& entry : sign->rewards) WriteRewardValue(out, entry);
  out->WriteU32(role->dsign_chips);  // ChipNum (slot-machine wallet)
  PushCurrency(session);
  std::printf("[world] dsign ressign role=%lld day=%u price=%u coin=%u diamond=%u "
              "badge=%u items=%zu total=%zu\n",
              static_cast<long long>(role->id), key, sign->price, granted.coin,
              granted.gold, granted.badge, granted.items.size(),
              role->daily_sign_days.size());
}

void World::OnDSignGetSevenReward(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_dSign_get_sevenReward (0x420C) is the 7-day box behind the panel's
  // 「7天」 icon (PM_NewDailyRewardMainLayer::onToGetReward @0x1244768). It has no
  // body and is answered by 0x420D, whose parser (@0x123f450) returns the moment
  // status != 1 - so a refusal must be a single byte and nothing else.
  Role* role = RoleOf(session);
  const std::vector<RewardEntry>& rewards = catalog_->daily_sign_seven();
  if (role == nullptr || rewards.empty()) {
    out->WriteU8(kDSignRefused);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t streak = DailySignStreak(*role, now);
  if (!role->ClaimSevenDay(streak)) {
    std::printf("[world] dsign seven role=%lld streak=%u claimed=%u refused\n",
                static_cast<long long>(role->id), streak, role->seven_claimed);
    out->WriteU8(kDSignRefused);
    return;
  }
  const GrantedRewards granted = GrantRewards(role, rewards);
  PushItems(session, granted.items, granted.new_items);
  repository_->SaveRole(*role);

  out->WriteU8(kDSignOk);
  out->WriteU16(static_cast<uint16_t>(rewards.size()));
  for (const RewardEntry& entry : rewards) WriteRewardValue(out, entry);
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0) PushCurrency(session);
  std::printf("[world] dsign seven role=%lld streak=%u cycle=%u rewards=%zu coin=%u "
              "diamond=%u badge=%u items=%zu\n",
              static_cast<long long>(role->id), streak, role->seven_claimed,
              rewards.size(), granted.coin, granted.gold, granted.badge,
              granted.items.size());
}

void World::OnDSignGetMonReward(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_dSign_get_monReward (0x420E) is the monthly box (onGetClick @0x1244890).
  // Empty body: the month is the local one. 0x420F (@0x123f9c4) reads a status
  // first - 2 已经领取, 3 没有该月信息, 4 签到天数不足最低奖励 - and only on 1 a
  // reward list, so the failures are a single byte too.
  Role* role = RoleOf(session);
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const LocalDate today = LocalNow(now);
  const uint32_t month_key = today.year * 100 + today.month;
  const DailySignMonthProto* month =
      catalog_->FindDailySignMonth(static_cast<uint8_t>(today.month));
  if (role == nullptr || month == nullptr) {
    out->WriteU8(kDSignMonNoMonth);
    return;
  }
  if (role->MonthRewardClaimed(month_key)) {
    out->WriteU8(kDSignMonAlreadyClaimed);
    return;
  }
  const uint32_t signed_days = MonthSignedDays(*role, month_key);
  if (signed_days < kDSignMonthMinDays) {
    std::printf("[world] dsign month role=%lld month=%u signed=%u need>=%u refused\n",
                static_cast<long long>(role->id), month_key, signed_days,
                kDSignMonthMinDays);
    out->WriteU8(kDSignMonNotEnoughDays);
    return;
  }
  // The table's three `itemid*` columns are the fragments the box pays and the
  // icons it draws; `gertypeid` is a `supergeneral` id (37350) with no `general`
  // row, so it stays out until the 转生/supergeneral tables are modelled.
  std::vector<RewardEntry> rewards;
  for (uint32_t item_id : month->item_ids) {
    if (item_id == 0) continue;
    rewards.push_back(RewardEntry{1, item_id, 1});
  }
  role->ClaimMonthReward(month_key);
  const GrantedRewards granted = GrantRewards(role, rewards);
  PushItems(session, granted.items, granted.new_items);
  repository_->SaveRole(*role);

  out->WriteU8(kDSignOk);
  out->WriteU16(static_cast<uint16_t>(rewards.size()));
  for (const RewardEntry& entry : rewards) WriteRewardValue(out, entry);
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0) PushCurrency(session);
  std::printf("[world] dsign month role=%lld month=%u signed=%u rewards=%zu coin=%u "
              "diamond=%u badge=%u items=%zu ger=%u(not modelled)\n",
              static_cast<long long>(role->id), month_key, signed_days,
              rewards.size(), granted.coin, granted.gold, granted.badge,
              granted.items.size(), month->ger_type_id);
}

void World::OnDSignMarkMon(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_dSign_mark_mon (0x4210) is sent by the panel's 喂养 button
  // (onFeedClick @0x12448bc) right after it opens the cooking layer; 0x4211
  // (@0x1240404) reads one status byte and shows a message only on 2. It is a
  // daily report, so one write per local day and 2 afterwards.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kDSignRefused);
    return;
  }
  const uint32_t day = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  if (!role->RecordDailyFeed(day)) {
    std::printf("[world] dsign feed role=%lld day=%u already fed\n",
                static_cast<long long>(role->id), day);
    out->WriteU8(kDSignRefused);
    return;
  }
  repository_->SaveRole(*role);
  out->WriteU8(kDSignOk);
  std::printf("[world] dsign feed role=%lld day=%u\n", static_cast<long long>(role->id),
              day);
}

void World::OnDSignDraw(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_dSign_draw (0x4212) has no body; its panel PM_LayerDailyRewardPool has no
  // create caller in the shipped client, so this is protocol-level coverage of
  // the frame shape: sc_dSign_draw 0x4213 = {u8 status, u8 rewardIndex,
  // u16 poolLv, u16 n, n x p_rewardValue, u16 LeftDrawCount, u16
  // PoolLvUpLeftTimes}. Every non-1 status is a bare byte (the manager parser
  // stops there and the layer pops itself).
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kDSignRefused);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  uint16_t left = DSignPoolLeftToday(*role, today);
  if (left == 0) {
    out->WriteU8(kDSignRefused);
    return;
  }
  const uint8_t max_level = DSignPoolMaxLevel(*catalog_);
  if (role->dsign_pool_lv == 0) role->dsign_pool_lv = 1;
  if (role->dsign_pool_lv > max_level) role->dsign_pool_lv = max_level;
  const DailyLotteryLevelProto* level =
      catalog_->FindDailyLotteryLevel(role->dsign_pool_lv);
  if (level == nullptr) {
    const std::vector<DailyLotteryLevelProto>& levels = catalog_->daily_lottery_levels();
    if (levels.empty() || levels.front().rewards.empty()) {
      out->WriteU8(kDSignRefused);
      return;
    }
    level = &levels.front();
  }
  if (level->rewards.empty()) {
    out->WriteU8(kDSignRefused);
    return;
  }
  const uint64_t seed =
      (static_cast<uint64_t>(role->id) * 0x9e3779b97f4a7c15ULL) ^
      (static_cast<uint64_t>(today) << 32) ^
      (static_cast<uint64_t>(role->dsign_pool_lv) << 16) ^
      (static_cast<uint64_t>(role->dsign_pool_draws) * 0x9e3779b97f4a7c15ULL);
  std::mt19937_64 rng(seed);
  const size_t index =
      std::uniform_int_distribution<size_t>(0, level->rewards.size() - 1)(rng);
  const RewardEntry chosen = level->rewards[index];
  const std::vector<RewardEntry> rewards{chosen};
  const GrantedRewards granted = GrantRewards(role, rewards);
  if (role->dsign_lottery_day != today) {
    role->dsign_lottery_day = today;
    role->dsign_pool_left = kDSignPoolDailyDraws;
  }
  role->dsign_pool_left = static_cast<uint16_t>(role->dsign_pool_left - 1);
  ++role->dsign_pool_draws;
  if (role->dsign_pool_draws >= kDSignPoolDrawsPerLevel) {
    if (role->dsign_pool_lv < max_level) {
      ++role->dsign_pool_lv;
      role->dsign_pool_draws = 0;
    } else {
      role->dsign_pool_draws = 0;
    }
  }
  role->dsign_lottery_dirty = true;
  repository_->SaveRole(*role);
  PushItems(session, granted.items, granted.new_items);
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0) PushCurrency(session);
  out->WriteU8(kDSignOk);
  out->WriteU8(static_cast<uint8_t>(index + 1));  // rewardIndex (1-based row)
  out->WriteU16(role->dsign_pool_lv);
  out->WriteU16(1);
  WriteRewardValue(out, chosen);
  out->WriteU16(role->dsign_pool_left);
  out->WriteU16(DSignPoolLvUpLeft(*role, *catalog_));
  std::printf("[world] dsign pool draw role=%lld lv=%u index=%zu reward=%u x%u "
              "left=%u up_left=%u\n",
              static_cast<long long>(role->id), role->dsign_pool_lv, index + 1,
              chosen.value, chosen.count, role->dsign_pool_left,
              DSignPoolLvUpLeft(*role, *catalog_));
}

void World::OnDSignLaohuji(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_dSign_laohuji (0x4214) = {u32 bet}; sc_dSign_laohuji (0x4215) =
  // {u8 status, u16 n=3, 3 x u8 reel symbols, u32 ratio_x100, u32 payout}.
  // The client manager computes ChipNum = ChipNum - bet + payout, so the
  // server wallet must apply exactly that net change.
  uint32_t bet = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU32(&bet)) {
    out->WriteU8(kDSignRefused);
    return;
  }
  if (bet == 0 || bet > catalog_->daily_lottery_max_bet() || role->dsign_chips < bet) {
    out->WriteU8(kDSignRefused);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint64_t seed =
      (static_cast<uint64_t>(role->id) * 0x9e3779b97f4a7c15ULL) ^
      static_cast<uint64_t>(now) ^
      (static_cast<uint64_t>(role->dsign_chips) << 32) ^ bet;
  std::mt19937_64 rng(seed);
  std::uniform_int_distribution<int> reel(1, 7);
  const uint8_t r1 = static_cast<uint8_t>(reel(rng));
  const uint8_t r2 = static_cast<uint8_t>(reel(rng));
  const uint8_t r3 = static_cast<uint8_t>(reel(rng));
  uint32_t payout = 0;
  if (r1 == r2 && r2 == r3) payout = bet * r1;
  const uint32_t ratio_x100 = payout == 0 ? 0 : payout * 100 / bet;
  role->dsign_chips = role->dsign_chips - bet + payout;
  role->dsign_lottery_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(kDSignOk);
  out->WriteU16(3);
  out->WriteU8(r1);
  out->WriteU8(r2);
  out->WriteU8(r3);
  out->WriteU32(ratio_x100);
  out->WriteU32(payout);
  std::printf("[world] dsign laohuji role=%lld bet=%u reels=%u/%u/%u payout=%u "
              "chips=%u\n",
              static_cast<long long>(role->id), bet, r1, r2, r3, payout,
              role->dsign_chips);
}

void World::OnDSignConvertChip(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_dSign_convert_chip (0x4216) = {u8 type, u32 amount}; 0x4217 is parsed by
  // two listeners: the manager reads {u8 status, u32 chipDelta}, while the
  // exchange layer reads {u8 status, u32 chipDelta, u8 reserved, u32
  // diamondDelta}. type 1 = diamonds -> chips at dtoc; type 2 = chips ->
  // diamonds at ctod. `amount` is the amount spent (diamonds for type 1, chips
  // for type 2); the chipDelta is signed two's complement for the manager's
  // `ChipNum += delta`.
  uint8_t type = 0;
  uint32_t amount = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU8(&type) || !in->ReadU32(&amount) || amount == 0 ||
      (type != 1 && type != 2)) {
    out->WriteU8(kDSignRefused);
    return;
  }
  uint32_t chip_delta = 0;
  uint32_t diamond_delta = 0;
  if (type == 1) {
    const uint32_t chip_gain = static_cast<uint32_t>(
        std::floor(static_cast<double>(amount) * catalog_->daily_lottery_diamond_to_chip()));
    if (chip_gain == 0 || role->diamond < static_cast<int64_t>(amount)) {
      out->WriteU8(kDSignRefused);
      return;
    }
    role->diamond -= amount;
    role->dsign_chips += chip_gain;
    chip_delta = chip_gain;
  } else {
    const uint32_t diamond_gain = static_cast<uint32_t>(
        std::floor(static_cast<double>(amount) * catalog_->daily_lottery_chip_to_diamond()));
    if (role->dsign_chips < amount || diamond_gain == 0) {
      out->WriteU8(kDSignRefused);
      return;
    }
    role->dsign_chips -= amount;
    role->diamond += diamond_gain;
    chip_delta = static_cast<uint32_t>(-static_cast<int32_t>(amount));
    diamond_delta = diamond_gain;
  }
  role->dsign_lottery_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(kDSignOk);
  out->WriteU32(chip_delta);
  out->WriteU8(type);  // reserved byte read by the exchange layer, unused
  out->WriteU32(diamond_delta);
  PushCurrency(session);  // diamonds moved in both directions
  std::printf("[world] dsign convert role=%lld type=%u amount=%u chipDelta=%d "
              "diamondDelta=%u chips=%u diamond=%lld\n",
              static_cast<long long>(role->id), type, amount,
              static_cast<int32_t>(chip_delta), diamond_delta, role->dsign_chips,
              static_cast<long long>(role->diamond));
}

void World::OnSignRewardInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_sign_reward_info (0x50DD) has no body; 0x50DE is sc_sign_reward_info
  // @0x133db64. The full shape is always written: status u8 (1 = valid), the
  // month list, the cumulative list, sumSignCount u8 and isGetSignReward u8.
  // A role-less socket gets status 2 so the parser stops before the lists.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kDSignRefused);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const LocalDate today = LocalNow(now);
  const uint32_t month_days = DaysInLocalMonth(today.year, today.month);
  EnsureLegacySignMonth(role, today.year * 100 + today.month);

  out->WriteU8(kDSignOk);
  out->WriteU16(static_cast<uint16_t>(month_days));
  for (uint32_t day = 1; day <= month_days; ++day) {
    const DailySignProto* proto = catalog_->FindDailySign(static_cast<uint8_t>(day));
    WriteLegacySignRow(out, static_cast<uint8_t>(day), proto,
                       role->legacy_sign_days >= day);
  }
  const std::vector<uint8_t> thresholds = LegacySignThresholds(month_days);
  out->WriteU16(static_cast<uint16_t>(thresholds.size()));
  for (uint8_t threshold : thresholds) {
    const DailySignProto* proto = catalog_->FindDailySign(threshold);
    WriteLegacySignRow(out, threshold, proto,
                       role->legacy_sign_sums.count(threshold) != 0);
  }
  out->WriteU8(static_cast<uint8_t>(std::min<uint32_t>(role->legacy_sign_days, 0xFFu)));
  out->WriteU8(role->legacy_sign_last_day == today.day ? 1 : 0);
  std::printf("[world] sign reward info role=%lld month=%u day=%u signed=%u "
              "sums=%zu totals=%u/%zu today=%u\n",
              static_cast<long long>(role->id), today.year * 100 + today.month,
              today.mday, role->legacy_sign_days, role->legacy_sign_sums.size(),
              static_cast<unsigned>(thresholds.size()), role->legacy_sign_sums.size(),
              role->legacy_sign_last_day == today.day ? 1 : 0);
}

void World::OnSignReward(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_sign_reward (0x50E0) is {u8 type, u8 signCount}: type 1 signs the next
  // month-list day (signCount == sumSignCount + 1), type 2 claims one cumulative
  // box (signCount is the threshold 5/10/15/20/25/30). 0x50E1 always starts with
  // {u8 status, u8 type, u8 signCount}; a refusal is status 2 with no rewards.
  uint8_t type = 0;
  uint8_t sign_count = 0;
  (void)in->ReadU8(&type);
  (void)in->ReadU8(&sign_count);
  auto refuse = [out, type, sign_count]() {
    out->WriteU8(kDSignRefused);
    out->WriteU8(type);
    out->WriteU8(sign_count);
  };
  Role* role = RoleOf(session);
  if (role == nullptr) {
    refuse();
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const LocalDate today = LocalNow(now);
  const uint32_t month_key = today.year * 100 + today.month;
  const uint32_t month_days = DaysInLocalMonth(today.year, today.month);
  EnsureLegacySignMonth(role, month_key);

  const DailySignProto* proto = catalog_->FindDailySign(sign_count);
  if (proto == nullptr || proto->rewards.empty()) {
    refuse();
    std::printf("[world] sign reward role=%lld type=%u sign=%u unknown\n",
                static_cast<long long>(role->id), type, sign_count);
    return;
  }
  if (type == 1) {
    if (role->legacy_sign_last_day == today.day) {
      refuse();
      std::printf("[world] sign reward role=%lld type=1 sign=%u already signed today\n",
                  static_cast<long long>(role->id), sign_count);
      return;
    }
    if (sign_count < 1 || sign_count > month_days ||
        sign_count != role->legacy_sign_days + 1) {
      refuse();
      std::printf("[world] sign reward role=%lld type=1 sign=%u out of order next=%u\n",
                  static_cast<long long>(role->id), sign_count,
                  role->legacy_sign_days + 1);
      return;
    }
    const uint8_t next_day = static_cast<uint8_t>(role->legacy_sign_days + 1);
    role->legacy_sign_days = next_day;
    role->legacy_sign_last_day = today.day;
    role->legacy_sign_dirty = true;
  } else if (type == 2) {
    const std::vector<uint8_t> thresholds = LegacySignThresholds(month_days);
    const bool valid_threshold =
        std::find(thresholds.begin(), thresholds.end(), sign_count) != thresholds.end();
    if (!valid_threshold || role->legacy_sign_sums.count(sign_count) != 0 ||
        role->legacy_sign_days < sign_count) {
      refuse();
      std::printf("[world] sign reward role=%lld type=2 sign=%u refused signed=%u "
                  "claimed=%zu\n",
                  static_cast<long long>(role->id), sign_count, role->legacy_sign_days,
                  role->legacy_sign_sums.count(sign_count));
      return;
    }
    role->legacy_sign_sums.insert(sign_count);
    role->legacy_sign_dirty = true;
  } else {
    refuse();
    return;
  }

  const GrantedRewards granted = GrantRewards(role, proto->rewards);
  PushItems(session, granted.items, granted.new_items);
  repository_->SaveRole(*role);

  out->WriteU8(kDSignOk);
  out->WriteU8(type);
  out->WriteU8(sign_count);
  out->WriteU16(static_cast<uint16_t>(proto->rewards.size()));
  for (const RewardEntry& entry : proto->rewards) WriteRewardValue(out, entry);
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0) PushCurrency(session);
  std::printf("[world] sign reward role=%lld type=%u sign=%u rewards=%zu coin=%u "
              "diamond=%u badge=%u items=%zu signed=%u sums=%zu\n",
              static_cast<long long>(role->id), type, sign_count, proto->rewards.size(),
              granted.coin, granted.gold, granted.badge, granted.items.size(),
              role->legacy_sign_days, role->legacy_sign_sums.size());
}

void World::OnTaskGetInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_task_get_info (0x4E87) is empty-bodied. The answer has to carry all six
  // sections whether or not there is anything in them: sc_task_get_info
  // @0x1bfb170 reads six u16 counts unconditionally, and a short frame leaves
  // the later lists empty instead of failing loudly.
  Role* role = RoleOf(session);
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  const uint32_t nanm_rank =
      role == nullptr ? 0u : NanmRankOfRole(role->id);
  std::vector<uint32_t> claimable_achievements;
  size_t wor_rows = 0;
  for (uint8_t type : kTaskTypes) {
    std::vector<const TaskProto*> rows;
    if (type == kTaskTypeWor) {
      // 膜拜钻石兽 lists only the one active task (TK_LayerUnionOrz::getTask
      // reads index 0 and expects either the current row or nothing). The other
      // 17 xml/task type-6 rows are reachable one per successful worship.
      if (role != nullptr && role->worship_task_id != 0) {
        const TaskProto* active = catalog_->FindTask(role->worship_task_id);
        if (active != nullptr && active->type == kTaskTypeWor &&
            !TaskProbeLite(type, active->id)) {
          rows.push_back(active);
        }
      }
    } else {
      for (uint32_t task_id : catalog_->TaskIdsOfType(type)) {
        const TaskProto* task = catalog_->FindTask(task_id);
        if (task == nullptr || TaskProbeLite(type, task_id)) continue;
        rows.push_back(task);
      }
    }
    if (type == kTaskTypeWor) wor_rows = rows.size();
    out->WriteU16(static_cast<uint16_t>(rows.size()));
    for (const TaskProto* task : rows) {
      const TaskState state =
          role == nullptr
              ? TaskState{}
              : EvaluateTask(*role, *catalog_, *task, today, nanm_rank);
      if (type == kTaskTypeAchievement && state.status == kTaskClaimable) {
        claimable_achievements.push_back(task->id);
      }
      out->WriteU32(task->id);
      out->WriteU8(ProbedStatus(task->id, state.status));
      out->WriteU32(state.value);
    }
  }
  std::printf("[world] task info role=%lld main=%zu daily=%zu achievement=%zu union=%zu "
              "wor=%zu/%zu positive=%zu\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              catalog_->TaskIdsOfType(1).size(), catalog_->TaskIdsOfType(2).size(),
              catalog_->TaskIdsOfType(3).size(), catalog_->TaskIdsOfType(4).size(),
              wor_rows, catalog_->TaskIdsOfType(6).size(),
              catalog_->TaskIdsOfType(7).size());
  // From here on the client owns the six lists, so a daily counter change can
  // push 0x4E8C (see PushTaskChange) instead of waiting for the next login.
  // The first snapshot also seeds the achievement dedupe set: rows already at
  // status 3 came through this reply, so a later push must not pop them again.
  if (session != nullptr) {
    session->task_info_sent = true;
    session->achievement_claimable.clear();
    session->achievement_claimable.insert(claimable_achievements.begin(),
                                          claimable_achievements.end());
  }
}

void World::OnTaskOperate(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_task_operate (0x4E89) body is {u8 op, u32 taskId} (PM_TaskSystemInterface::
  // cs_task_operate @0x1bf9a6c). The reply is {u8 type, u32 taskId, u8 status,
  // u16 count, count x p_rewardValue}; the status byte it carries is written
  // back into the client's copy of the task (PM_TaskSystemInterface::
  // sc_task_operate @0x1bfc134 -> setStatus), i.e. a successful claim answers 4
  // (已领取, the green label on device) plus the reward list. A refusal answers
  // the task's *current* status with count 0, which every parser tolerates (the
  // reward popup comes up empty or not at all, and nothing is granted twice).
  uint8_t op = 0;
  uint32_t task_id = 0;
  Role* role = RoleOf(session);
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  if (role == nullptr || !in->ReadU8(&op) || !in->ReadU32(&task_id)) {
    out->WriteU8(0);
    out->WriteU32(0);
    out->WriteU8(kTaskInProgress);
    out->WriteU16(0);
    return;
  }
  const TaskProto* task = catalog_->FindTask(task_id);
  if (task == nullptr) {
    std::printf("[world] task operate role=%lld op=%u task=%u unknown\n",
                static_cast<long long>(role->id), static_cast<unsigned>(op), task_id);
    out->WriteU8(0);
    out->WriteU32(task_id);
    out->WriteU8(kTaskInProgress);
    out->WriteU16(0);
    return;
  }
  const TaskState state =
      EvaluateTask(*role, *catalog_, *task, today, NanmRankOfRole(role->id));
  const bool is_wor = task->type == kTaskTypeWor;
  const bool active_wor = is_wor && role->worship_task_id == task->id;
  if (state.status != kTaskClaimable || (is_wor && !active_wor)) {
    std::printf("[world] task operate role=%lld op=%u task=%u refused status=%u%s\n",
                static_cast<long long>(role->id), static_cast<unsigned>(op), task_id,
                static_cast<unsigned>(state.status),
                is_wor && !active_wor ? " inactive-wor" : "");
    out->WriteU8(task->type);
    out->WriteU32(task->id);
    out->WriteU8(state.status);
    out->WriteU16(0);
    return;
  }
  std::vector<RewardEntry> payout = task->rewards;
  std::vector<uint64_t> removed_gers;
  std::vector<uint32_t> changed_items;
  uint32_t wor_diamond_reward = 0;
  uint16_t wor_condition = 0;
  if (is_wor) {
    wor_condition = task->conditions.empty() ? 0 : task->conditions.front().type;
    const TaskConditionProto& condition = task->conditions.front();
    if (wor_condition == kTaskConditionWorCollectGer) {
      ConsumeWorCollectGers(*role, *catalog_, static_cast<uint8_t>(condition.target),
                            condition.value, &removed_gers);
    } else if (wor_condition == kTaskConditionWorCollectEquip) {
      ConsumeWorCollectEquips(*role, *catalog_, static_cast<uint8_t>(condition.target),
                              condition.value, &changed_items);
    } else if (wor_condition == kTaskConditionWorFight) {
      // Condition 803's xml row has reward value "???" (dropped by the loader),
      // so the fight's promised diamond reward is synthesized here and shown in
      // the claim popup just like the fixed xml rows.
      wor_diamond_reward = role->worship_fight_reward;
      if (wor_diamond_reward != 0) {
        RewardEntry reward;
        reward.type = 1;
        reward.value = kDiamondItemId;
        reward.count = wor_diamond_reward;
        payout.push_back(reward);
      }
    }
  }
  role->RecordTaskClaim(task->id, kTaskClaimed, state.value, today,
                         /*daily=*/task->type == kTaskTypeDaily || is_wor);
  const GrantedRewards granted = GrantRewards(role, payout);
  Guild* guild = GuildOf(*role);
  if (is_wor) {
    role->worship_task_id = 0;
    role->worship_task_fought = 0;
    role->worship_fight_reward = 0;
    if (guild != nullptr && wor_condition == kTaskConditionWorFight &&
        wor_diamond_reward != 0) {
      ResetGuildWorshipDay(*guild, today);
      guild->worship_reward =
          guild->worship_reward > wor_diamond_reward
              ? guild->worship_reward - wor_diamond_reward
              : 0;
      repository_->SaveGuild(*guild);
    }
  }
  repository_->SaveRole(*role);
  if (task->type == kTaskTypeAchievement && session != nullptr) {
    session->achievement_claimable.erase(task->id);
  }
  // Same rule as the other payout paths: the bag only refreshes on
  // cs_item_bag, so a claim needs its own 0x2975 frame per new stack.
  for (uint64_t uid : removed_gers) PushGerRemoved(session, uid);
  if (!changed_items.empty()) PushItemCounts(session, changed_items);
  PushItems(session, granted.items, granted.new_items);
  if (is_wor) {
    PushWorTaskChange(session, task->id, TaskState{}, /*removed=*/true);
    if (guild != nullptr) PushGuildWorship(session, guild, /*personal=*/false);
  } else if (task->type == kTaskTypeDaily) {
    // A daily claim pays 活跃度 (20038), the only input of the 20 box rows
    // (condition 2222), so push those rows and let the box sprites follow the
    // new stack. The claimed row itself travels in the reply.
    PushTaskChange(session, {}, /*boxes=*/true);
  }

  out->WriteU8(task->type);
  out->WriteU32(task->id);
  out->WriteU8(kTaskClaimed);
  out->WriteU16(static_cast<uint16_t>(payout.size()));
  for (const RewardEntry& entry : payout) WriteRewardValue(out, entry);
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0 ||
      granted.medal != 0) {
    PushCurrency(session);
  }
  // 活跃度 boxes claim through this same command (M16 slice 2), so the log line
  // says which one a tap on a box produced; open/close/empty is the client's
  // painting of the status this reply carries.
  const bool is_box = task->id >= kTaskBoxFirstId && task->id <= kTaskBoxLastId;
  std::printf("[world] task operate role=%lld op=%u task=%u type=%u claim value=%u "
              "rewards=%zu coin=%u diamond=%u badge=%u medal=%u items=%zu%s%s\n",
              static_cast<long long>(role->id), static_cast<unsigned>(op), task->id,
              static_cast<unsigned>(task->type), state.value, payout.size(),
              granted.coin, granted.gold, granted.badge, granted.medal,
              granted.items.size(), is_box ? " box=1" : "",
              is_wor ? " wor=1" : "");
}

void World::OnMaintaskInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_maintask_info 0x4011 is empty-bodied (TK_SceneLoading::initDataOnFrame
  // sends it on every scene load). sc_maintask_info 0x4012
  // (PM_SevenGrowManager::sc_maintask_info @0x1ccb400) clears the manager's
  // array and inserts exactly one PM_ServerGrowTask {u32 taskID, u64 finish,
  // u8 state}; PM_LayerTaskMain / PM_LayerGrowMainTask read array[0]. state is
  // 0 = 进行中 (the card shows 前往 and finish/value) or 1 = 可领取 (领取).
  Role* role = RoleOf(session);
  const MainTaskProto* current =
      role == nullptr ? nullptr : FirstUnclaimedMainTask(*catalog_, *role);
  if (current == nullptr) {
    out->WriteU32(0);
    out->WriteU64(0);
    out->WriteU8(0);
    std::printf("[world] maintask info role=%lld none\n",
                role == nullptr ? 0LL : static_cast<long long>(role->id));
    return;
  }
  const MainTaskProgress progress = EvaluateMainTask(*role, *catalog_, *current);
  out->WriteU32(current->id);
  out->WriteU64(progress.finish);
  out->WriteU8(progress.done ? 1 : 0);
  std::printf("[world] maintask info role=%lld task=%u finish=%llu/%llu state=%u\n",
              static_cast<long long>(role->id), current->id,
              static_cast<unsigned long long>(progress.finish),
              static_cast<unsigned long long>(current->value),
              progress.done ? 1u : 0u);
}

void World::OnMaintaskDraw(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_maintask_draw 0x4013 {u32 taskID} (PM_LayerGrowMainTask::onGetClick).
  // sc_maintask_draw 0x4014 (PM_SevenGrowManager::sc_maintask_draw @0x1ccbbec)
  // reads u8 status and only status == 1 continues with {u16 n, n x
  // p_rewardValue}; 2..6 each just call TK_Message::showMessage. Codes:
  // 1 成功 / 2 任务不存在 / 3 已经领取 / 4 未完成 / 5 未开启 (the rows are a
  // sequence, so anything after the current row is not open yet).
  uint32_t task_id = 0;
  Role* role = RoleOf(session);
  if (in != nullptr) in->ReadU32(&task_id);
  const auto refuse = [&](uint8_t status, const char* why) {
    out->WriteU8(status);
    std::printf("[world] maintask draw role=%lld task=%u refused status=%u(%s)\n",
                role == nullptr ? 0LL : static_cast<long long>(role->id), task_id,
                static_cast<unsigned>(status), why);
  };
  if (role == nullptr) {
    refuse(5, "no-role");
    return;
  }
  const MainTaskProto* task = catalog_->FindMainTask(task_id);
  if (task == nullptr) {
    refuse(2, "unknown");
    return;
  }
  if (role->maintask_claims.count(task_id) != 0) {
    refuse(3, "already-claimed");
    return;
  }
  const MainTaskProto* current = FirstUnclaimedMainTask(*catalog_, *role);
  if (current == nullptr || current->id != task_id) {
    refuse(5, "not-open");
    return;
  }
  const MainTaskProgress progress = EvaluateMainTask(*role, *catalog_, *task);
  if (!progress.done) {
    refuse(4, "unfinished");
    return;
  }
  role->maintask_claims.insert(task_id);
  role->maintask_claims_dirty = true;
  const GrantedRewards granted = GrantRewards(role, task->rewards);
  PushItems(session, granted.items, granted.new_items);
  repository_->SaveRole(*role);
  out->WriteU8(1);
  out->WriteU16(static_cast<uint16_t>(task->rewards.size()));
  for (const RewardEntry& entry : task->rewards) WriteRewardValue(out, entry);
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0 ||
      granted.medal != 0) {
    PushCurrency(session);
  }
  // The next row travels behind the reply as 0x4012: the card's 0x4014 handler
  // plays the claim animation and refreshes from manager array[0], so without
  // this push it would redraw the row it just paid.
  const MainTaskProto* next = FirstUnclaimedMainTask(*catalog_, *role);
  SerBuffer frame;
  if (next != nullptr) {
    const MainTaskProgress next_progress = EvaluateMainTask(*role, *catalog_, *next);
    frame.WriteU32(next->id);
    frame.WriteU64(next_progress.finish);
    frame.WriteU8(next_progress.done ? 1 : 0);
  } else {
    frame.WriteU32(0);
    frame.WriteU64(0);
    frame.WriteU8(0);
  }
  QueueStatePush(session->id, kScMaintaskInfo, frame.raw(), /*pre_push=*/false);
  std::printf("[world] maintask draw role=%lld task=%u claim rewards=%zu coin=%u "
              "diamond=%u badge=%u items=%zu next=%u\n",
              static_cast<long long>(role->id), task_id, task->rewards.size(),
              granted.coin, granted.gold, granted.badge, granted.items.size(),
              next == nullptr ? 0u : next->id);
}

void World::OnGatherManualInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_gather_manual_info (0x2D59) is empty-bodied: PM_LayerPokedex::init
  // @0x1765b74 asks for it right after building its 346 cells from the client's
  // own xml/description/pokedex table. Its reply is the global collect list
  // (manager+0x78, getTotalCollecList) plus four claim flags
  // (manager+0x40..0x43), and the only reader of that list is the shared 图鉴宝箱:
  // PM_LayerPokedex::onResetWnd @0x1866a54 paints it from the **first** type-1 row
  // (type-2 in 闪光 mode) and onBox2 @0x1863e18 hands that row's taskID to
  // getChapterRewardByID @0x1c8eb2c as the box's reward id. So the list carries
  // exactly the two boxes that span all five tabs, and nothing else - the 83
  // xml/ger_handbook_task rows are 宝典's and would be mistaken for a box here.
  Role* role = RoleOf(session);
  const PokedexBox shared_normal = PokedexBoxOf(role, *catalog_, 0, /*light=*/false);
  const PokedexBox shared_light = PokedexBoxOf(role, *catalog_, 0, /*light=*/true);
  out->WriteU16(2);
  WriteCollectUnit(out, shared_normal);
  WriteCollectUnit(out, shared_light);
  // Four u8 flags. sc_gather_manual_info stores them as booleans at
  // manager+0x40..0x43 and no client code path we have disassembled reads them
  // back, so they stay 0; sending exactly four keeps the `cmp w19,#4` loop and
  // the box sprites in a defined state.
  out->WriteU16(kPokedexClaimFlags);
  for (uint8_t i = 0; i < kPokedexClaimFlags; ++i) out->WriteU8(0);
  if (session != nullptr) session->pokedex_info_sent = true;
  std::printf("[world] gather manual role=%lld boxes=%u(%u/%u,%u) %u(%u/%u,%u) flags=%u\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              shared_normal.id, shared_normal.finish, shared_normal.need,
              static_cast<unsigned>(shared_normal.state),
              shared_light.id, shared_light.finish, shared_light.need,
              static_cast<unsigned>(shared_light.state),
              static_cast<unsigned>(kPokedexClaimFlags));
}

void World::OnGatherManualInfoForTag(SessionState* session, SerBuffer* in,
                                     SerBuffer* out) {
  // cs_gather_manual_info_for_tag (0x2D54) body is one u8 tag, answered by
  // 0x2D55 with one tab's manual units and that tab's two boxes.
  // PM_LayerPokedex::init requests tags 1..5 at login and
  // sc_gather_manual_info_for_tag @0x1b8e09c returns before parsing on anything
  // above 5, so out-of-range stays an empty frame.
  uint8_t tag = 0;
  Role* role = RoleOf(session);
  if (!in->ReadU8(&tag) || tag == 0 || tag > kPokedexAreas) {
    out->WriteU8(tag);
    out->WriteU16(0);
    out->WriteU16(0);
    std::printf("[world] gather manual tag=%u out of range\n", static_cast<unsigned>(tag));
    return;
  }
  // The reply echoes the tag as its first byte: sc_gather_manual_info_for_tag
  // @0x1b8e09c reads a UINT8 tag before anything else and indexes the manager by
  // it (a mismatch sends the parse to the wrong slot).
  out->WriteU8(tag);
  const std::vector<uint16_t>& gers = catalog_->PokedexGersOfArea(tag);
  out->WriteU16(static_cast<uint16_t>(gers.size()));
  uint32_t owned = 0;
  for (uint16_t ger_id : gers) {
    const uint8_t forms = role == nullptr ? 0 : PokedexFormMask(*role, ger_id);
    out->WriteU32(ger_id);
    out->WriteU8(forms);
    out->WriteU8(tag);
    if (forms != 0) ++owned;
  }
  // The tab's collect list holds its own box (PM_LayerPokedex::checkOne
  // @0x1865ed0 only accepts a unit whose tag equals the tab) in both modes.
  const PokedexBox tab_normal = PokedexBoxOf(role, *catalog_, tag, /*light=*/false);
  const PokedexBox tab_light = PokedexBoxOf(role, *catalog_, tag, /*light=*/true);
  out->WriteU16(2);
  WriteCollectUnit(out, tab_normal);
  WriteCollectUnit(out, tab_light);
  std::printf("[world] gather manual tag=%u gers=%zu owned=%u box=%u(%u/%u,%u) light=%u(%u/%u,%u)\n",
              static_cast<unsigned>(tag), gers.size(), owned, tab_normal.id,
              tab_normal.finish, tab_normal.need, static_cast<unsigned>(tab_normal.state),
              tab_light.id, tab_light.finish, tab_light.need,
              static_cast<unsigned>(tab_light.state));
}

void World::OnGatherManualCollectDraw(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_gather_manual_collect_draw (0x2D5B) body is one u32: the `taskID` of the
  // box row the panel resolved (PM_LayerPokedex::onBox1 @0x1863ae4 takes it from
  // the current tab's list, onBox2 @0x1863e18 from the global one after showing
  // the reward preview). Our box ids *are* the xml/pokedex_reward reward ids, so
  // the request is looked up in that table.
  uint32_t box_id = 0;
  Role* role = RoleOf(session);
  if (!in->ReadU32(&box_id)) {
    out->WriteU8(kPokedexClaimUnknown);
    return;
  }
  // 1001-1006 are the normal boxes (1001 = all tabs, 1002-1006 = tab 1-5) and
  // 2001-2006 the same six for 闪光, so `area = id - base` for both families.
  uint8_t area = 0;
  bool light = false;
  if (box_id >= kPokedexBoxAreaBase && box_id <= kPokedexBoxAreaBase + kPokedexAreas) {
    area = static_cast<uint8_t>(box_id - kPokedexBoxAreaBase);
  } else if (box_id >= kPokedexBoxLightBase &&
             box_id <= kPokedexBoxLightBase + kPokedexAreas) {
    area = static_cast<uint8_t>(box_id - kPokedexBoxLightBase);
    light = true;
  } else {
    out->WriteU8(kPokedexClaimUnknown);
    std::printf("[world] pokedex claim role=%lld box=%u unknown\n",
                role == nullptr ? 0LL : static_cast<long long>(role->id), box_id);
    return;
  }
  const PokedexRewardProto* reward = catalog_->FindPokedexReward(box_id);
  const PokedexBox box = PokedexBoxOf(role, *catalog_, area, light);
  if (role == nullptr || reward == nullptr) {
    out->WriteU8(kPokedexClaimUnknown);
    std::printf("[world] pokedex claim role=%lld box=%u no reward row\n",
                role == nullptr ? 0LL : static_cast<long long>(role->id), box_id);
    return;
  }
  // Refusals carry the status byte only: sc_gather_manual_collect_draw
  // @0x1c8e99c reads the u8 and, for anything but 1, jumps straight to the
  // message, so extra bytes would be left unread.
  if (role->PokedexBoxClaimed(box.id)) {
    out->WriteU8(kPokedexClaimAlready);
    std::printf("[world] pokedex claim role=%lld box=%u already claimed\n",
                static_cast<long long>(role->id), box_id);
    return;
  }
  if (box.state != kPokedexBoxClaimable) {
    out->WriteU8(kPokedexClaimNotComplete);
    std::printf("[world] pokedex claim role=%lld box=%u not complete finish=%u need=%u\n",
                static_cast<long long>(role->id), box_id, box.finish, box.need);
    return;
  }
  const GrantedRewards granted = GrantRewards(role, reward->entries);
  // The bag only refreshes on cs_item_bag, so a claim needs its own 0x2975 per
  // new stack (the same rule as every other payout path).
  PushItems(session, granted.items, granted.new_items);
  role->ClaimPokedexBox(box.id);
  repository_->SaveRole(*role);
  // Success frame: status 1, then the p_rewardValue list the 获得 popup reads
  // (PM_LayerPokedex::onServerMsgRecv @0x18641f4 / PM_RewardView::
  // readRewardTemplateValue @0x1cc9a58, the same packing as sc_task_operate).
  out->WriteU8(kPokedexClaimOk);
  out->WriteU16(static_cast<uint16_t>(reward->entries.size()));
  for (const RewardEntry& entry : reward->entries) WriteRewardValue(out, entry);
  // A second open panel/session learns the new state from the push; the panel
  // that asked already set it from the reply.
  PushPokedexUpdate(session, {box.id});
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0 ||
      granted.medal != 0) {
    PushCurrency(session);
  }
  std::printf("[world] pokedex claim role=%lld box=%u area=%u light=%u ok "
              "rewards=%zu coin=%u diamond=%u badges=%u items=%zu\n",
              static_cast<long long>(role->id), box_id, static_cast<unsigned>(area),
              light ? 1u : 0u, reward->entries.size(), granted.coin, granted.gold,
              granted.badge, granted.items.size());
}

void World::PushPokedexUpdate(SessionState* session, const std::vector<uint32_t>& boxes) {
  // 0x2D57 sc_gather_manual_update @0x1c8e250: {u16 n, n x p_ger_manual_unit,
  // u16 m, m x p_collect_unit}. Both arrays are *incremental*: each row is merged
  // into the per-tab arrays by gerTypeID / taskID, so re-sending a row updates it
  // in place. It only walks manager+0x18+8*(tag-1) (the five GatherData slots),
  // never the global list (manager+0x78), which is why the shared 1001/2001 rows
  // cannot be pushed and are skipped here.
  if (session == nullptr || !session->pokedex_info_sent) return;
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  std::vector<PokedexBox> rows;
  for (uint32_t box_id : boxes) {
    uint8_t area = 0;
    bool light = false;
    if (box_id > kPokedexBoxAreaBase && box_id <= kPokedexBoxAreaBase + kPokedexAreas) {
      area = static_cast<uint8_t>(box_id - kPokedexBoxAreaBase);
    } else if (box_id > kPokedexBoxLightBase &&
               box_id <= kPokedexBoxLightBase + kPokedexAreas) {
      area = static_cast<uint8_t>(box_id - kPokedexBoxLightBase);
      light = true;
    } else {
      continue;  // a shared box (area 0) is not reachable through this frame
    }
    rows.push_back(PokedexBoxOf(role, *catalog_, area, light));
  }
  if (rows.empty()) return;
  SerBuffer frame;
  frame.WriteU16(0);  // no manual units: a claim changes no gerManual bitmask
  frame.WriteU16(static_cast<uint16_t>(rows.size()));
  for (const PokedexBox& row : rows) WriteCollectUnit(&frame, row);
  QueuePush(session->id, kScGatherManualUpdate, frame.raw());
}

// ---------------------------------------------------------------------------
// 宝典 (精灵图册), M20_GERBOOK.md
//
// The window is almost entirely client-side: PM_GerHandBookManager::initConfig
// @0x13cdf94 turns all 797 rows of xml/ger_handbook into PM_GerHandBookGerData
// objects and files them by `label_id`, so the eight tabs already know every
// cell they are going to draw. What the server answers is which of those rows the
// role owns (0x5AA3), how far the 83 collect tasks of xml/ger_handbook_task have
// come (0x5AA9), and what one of them pays (0x5AAB).
namespace {

// Tab byte of the window's buttons -> xml/ger_handbook `label_id`.
uint8_t GerBookLabelOfType(uint8_t type) {
  if (type >= 2 && type <= 7) return type;
  if (type == kGerBookTypePink) return 1;
  if (type == kGerBookTypeDark) return 8;
  return 0;
}

// The rows of one tab the role owns, in table order and one per spirit: a role
// may hold several copies of the same type id but the 图册 lists a form once.
std::vector<const HandbookRowProto*> OwnedHandbookRows(const Role& role,
                                                       const Catalog& catalog,
                                                       uint8_t label_id) {
  std::vector<const HandbookRowProto*> rows;
  std::for_each(role.gers.begin(), role.gers.end(),
                [&](const Ger& ger) {
                  const HandbookRowProto* row = catalog.FindHandbookBaseRow(
                      static_cast<uint16_t>(ger.type_id));
                  if (row == nullptr || row->label_id != label_id) return;
                  const bool seen = std::any_of(
                      rows.begin(), rows.end(),
                      [&](const HandbookRowProto* other) { return other->ger_id == row->ger_id; });
                  if (!seen) rows.push_back(row);
                });
  std::sort(rows.begin(), rows.end(),
            [](const HandbookRowProto* a, const HandbookRowProto* b) { return a->id < b->id; });
  return rows;
}

// Progress of one xml/ger_handbook_task row: how many distinct spirits of the
// role match its `task_type`. The task descriptions read 累计收集N只不同形态的精灵
// (type 0), ...N只X星不同形态 (1-6 = X = type+1 stars), 7星Mega (7), 7星粉色 (8),
// 闪光 (9) and 1/2/3 转 (10-12).
//
// 7, 8 and 10-12 need state this server does not model yet: 改造 (Mega/粉色) and
// 转生 both change a spirit in ways no column here records (M18_GROWTH.md), so
// those rows stay at 0 progress instead of counting the wrong spirits. That is
// also why a completed row is decided by `finish >= sum_max` and not by the type.
uint32_t HandbookTaskProgress(const Role& role, const Catalog& catalog,
                              const HandbookTaskProto& task) {
  std::unordered_set<uint32_t> counted;
  for (const Ger& ger : role.gers) {
    switch (task.type) {
      case 0:  // every form
        break;
      case 1:
      case 2:
      case 3:
      case 4:
      case 5:
      case 6:  // X star forms
        if (ger.star != task.type + 1) continue;
        break;
      case 9: {  // 闪光 forms
        const GerProto* proto = catalog.FindGer(ger.type_id);
        if (proto == nullptr || !proto->is_light) continue;
        break;
      }
      default:
        return 0;  // 7/8/10-12: nothing to count (see above)
    }
    counted.insert(ger.type_id);
  }
  (void)catalog;
  return static_cast<uint32_t>(counted.size());
}

// What one 宝典 task pays. xml/ger_handbook_task has no reward column, so this is
// the model recorded in M20_GERBOOK.md §2.3: 金币 and 钻石 scale with the amount
// the task asks for.
void GerBookTaskReward(const HandbookTaskProto& task, uint32_t* gold, uint32_t* diamond) {
  *gold = task.sum_max * kGerBookGoldPerUnit;
  *diamond = task.sum_max * kGerBookDiamondPerUnit;
}

// One row of the 跨服排行 (cs_gerBook_rank 0x5AA4) and of the 限时榜
// (cs_gerBook_timeLimitRank 0x5AB8). `rows` is every xml/ger_handbook row (base
// form, rank 0) the role owns over all eight tabs -- the same set the tabs'
// 已收集 N/M counts, so `rows.size()` is the number the panels rank by.
struct GerBookRankRow {
  int64_t role_id = 0;
  const Role* role = nullptr;
  std::vector<const HandbookRowProto*> rows;  // owned rows, by 图册 id

  [[nodiscard]] uint32_t score() const { return static_cast<uint32_t>(rows.size()); }
  [[nodiscard]] uint16_t showcase_ger() const { return rows.empty() ? 0 : rows.front()->ger_id; }
};

GerBookRankRow GerBookRankOf(const Role& role, const Catalog& catalog) {
  GerBookRankRow row;
  row.role_id = role.id;
  row.role = &role;
  std::unordered_set<uint16_t> seen;
  for (const Ger& ger : role.gers) {
    const HandbookRowProto* hb =
        catalog.FindHandbookBaseRow(static_cast<uint16_t>(ger.type_id));
    if (hb == nullptr || !seen.insert(hb->ger_id).second) continue;
    row.rows.push_back(hb);
  }
  std::sort(row.rows.begin(), row.rows.end(),
            [](const HandbookRowProto* a, const HandbookRowProto* b) { return a->id < b->id; });
  return row;
}

// Ranking order shared by both boards: score descending, role id ascending so
// equal scores keep one order across frames.
void SortGerBookRank(std::vector<GerBookRankRow>* ranked) {
  std::sort(ranked->begin(), ranked->end(),
            [](const GerBookRankRow& a, const GerBookRankRow& b) {
              if (a.score() != b.score()) return a.score() > b.score();
              return a.role_id < b.role_id;
            });
}

// The row shape sc_gerBook_rank @0x13ce554 reads twice: once into the manager's
// own-rank object (this+0x58) and once per list entry (PM_GerHandBookGerRank).
//   u16 rank, string name, u32 zone, u16 score,
//   u32 ger id, u16 form (0 = base), u32 obtain time, u16, u8
// setInfo1 @0x1b3b268 renders the zone as "[%d区]", the u16 as a plain number and
// the ger id/form/time as the row's card (an id it cannot find only hides the
// card, it does not dereference anything). The trailing u16/u8 are read but only
// used by the 限时 row (setinfo2), so a cross-server row sends them as 0.
void WriteGerBookRankRow(SerBuffer* out, uint16_t rank, const std::string& name,
                         uint32_t score, uint16_t ger_id) {
  out->WriteU16(rank);
  out->WriteString(name);
  out->WriteU32(kGerBookRankZone);
  out->WriteU16(static_cast<uint16_t>(std::min<uint32_t>(score, 0xFFFF)));
  out->WriteU32(ger_id);
  out->WriteU16(0);  // form step: 转生 forms are not modelled (M20_GERBOOK.md §4)
  out->WriteU32(0);  // obtain time: 宝典 stores none (M20_GERBOOK.md §4)
  out->WriteU16(0);
  out->WriteU8(0);
}

// The row shape sc_gerBook_timeLimitRank @0x13cf7a8 reads: the same head as the
// cross-server row, but the pair is "owned/total" and each row carries the
// spirits it collected:
//   u16 rank, string name, u32 zone, u16 owned, u16 total, u16 m,
//   m x { u8 nameType, u32 gerId, u16 form, u32 obtainTime, u16, u16, u16 }
// setinfo2 @0x1b3b460 draws every entry with PM_NodeHandBookIcon, whose
// init @0x16a79b4 takes (nameType, gerId, form, ownedIcon, totalIcon, showProgress);
// a gerId of 0 would fall back to the random-form sprite, so every entry is a real
// xml/ger_handbook row.
void WriteGerBookLimitRankRow(SerBuffer* out, uint16_t rank, const GerBookRankRow* row,
                              uint16_t total) {
  const size_t owned = row == nullptr ? 0 : row->rows.size();
  const auto owned16 = static_cast<uint16_t>(std::min<size_t>(owned, 0xFFFF));
  out->WriteU16(rank);
  out->WriteString(row == nullptr ? std::string() : row->role->name);
  out->WriteU32(kGerBookRankZone);
  out->WriteU16(owned16);
  out->WriteU16(total);
  out->WriteU16(owned16);  // icons below
  if (row == nullptr) return;
  for (const HandbookRowProto* hb : row->rows) {
    out->WriteU8(0);   // ger_name_type: the icon draws the spirit's own art
    out->WriteU32(hb->ger_id);
    out->WriteU16(hb->rank);
    out->WriteU32(0);  // obtain time: 宝典 stores none (M20_GERBOOK.md §4)
    out->WriteU16(0);  // +0x28: read but unused by setinfo2
    out->WriteU16(1);  // +0x2a: the icon's own "%d/%d" - this form is owned
    out->WriteU16(1);  // +0x2c
  }
}

// The row of `ranked` that belongs to `role`, or nullptr for a session without a
// role (both boards still have to answer with a self row).
const GerBookRankRow* SelfGerBookRankRow(const std::vector<GerBookRankRow>& ranked,
                                         const Role* role) {
  if (role == nullptr) return nullptr;
  for (const GerBookRankRow& row : ranked) {
    if (row.role_id == role->id) return &row;
  }
  return nullptr;
}

// One row of the two reward boards (sc_gerBook_rankReward @0x13cefd0 and
// sc_gerBook_limitRankReward @0x13cf9b0, both read `u16 n` then n x { u16 from,
// u16 to, p_reward_info2 }). PM_NodeGerHandBookRewardRank::onResetWnd @0x1b3c5ec
// renders the band as "No.%d~No.%d" and the reward with createRewardNode.
struct GerBookRewardBand {
  uint16_t from = 0;
  uint16_t to = 0;
  uint32_t gold = 0;
  uint32_t diamond = 0;
};

void WriteGerBookRewardBands(SerBuffer* out, std::span<const GerBookRewardBand> bands) {
  out->WriteU16(static_cast<uint16_t>(bands.size()));
  for (const GerBookRewardBand& band : bands) {
    out->WriteU16(band.from);
    out->WriteU16(band.to);
    // Counters come back as icons too: PM_RewardInfo::covertoRewardValueArray
    // turns each non-zero counter into an entry with a fallback item id, so the
    // cell draws 金币/钻石 without any item row.
    WriteRewardInfo(out, band.gold, 0, 0, band.diamond, 0, {});
  }
}

// 宝典已读行 key = (ger_id << 16) | rank. 0x5AA3 / 0x5AAE use the same key.
uint32_t HandbookRowKey(uint16_t ger_id, uint16_t rank) {
  return (static_cast<uint32_t>(ger_id) << 16) | rank;
}

// Tab types (the client's button bytes) that still own at least one unread
// handbook row. The vector is what sc_gerBook_info's tail and sc_gerbook_ger's
// tail both carry; manager+0x78 is replaced with it and isTipRed() scans it.
std::vector<uint8_t> GerBookRedTabTypes(const Role& role, const Catalog& catalog) {
  std::array<bool, 9> unread{};
  for (const Ger& ger : role.gers) {
    const HandbookRowProto* row =
        catalog.FindHandbookBaseRow(static_cast<uint16_t>(ger.type_id));
    if (row == nullptr || row->label_id < 1 || row->label_id > 8) continue;
    if (role.handbook_read.find(HandbookRowKey(row->ger_id, row->rank)) ==
        role.handbook_read.end()) {
      unread[row->label_id] = true;
    }
  }
  std::vector<uint8_t> types;
  for (unsigned tab_type : kGerBookTabTypes) {
    const uint8_t label = GerBookLabelOfType(static_cast<uint8_t>(tab_type));
    if (label != 0 && unread[label]) types.push_back(static_cast<uint8_t>(tab_type));
  }
  return types;
}

// Build one sc_gerBook_info (0x5AA3) body. OnGerBookInfo answers with it and
// PushGerBookAcquired reuses it to refresh a tab after a 0x5AAC unlock push.
void WriteGerBookInfoPayload(SerBuffer* out, const Role& role, const Catalog& catalog,
                             uint8_t type) {
  const uint8_t label = GerBookLabelOfType(type);
  out->WriteU8(type);  // echo
  if (label == 0) {
    out->WriteU16(0);  // rows
    out->WriteU8(0);   // firstEntry
    out->WriteU16(0);  // red tab list
    return;
  }
  const std::vector<const HandbookRowProto*> rows = OwnedHandbookRows(role, catalog, label);
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const HandbookRowProto* row : rows) {
    out->WriteU32(row->ger_id);
    out->WriteU16(row->rank);
    out->WriteU32(0);  // obtain time: 宝典 stores none (M20_GERBOOK.md §4)
    out->WriteU16(kGerBookSourceCreated);
    const bool unread = role.handbook_read.find(HandbookRowKey(row->ger_id, row->rank)) ==
                        role.handbook_read.end();
    out->WriteU8(unread ? 1 : 0);
  }
  out->WriteU8(0);  // getIsFirstEntry: the 首次 tip is not shown
  const std::vector<uint8_t> red = GerBookRedTabTypes(role, catalog);
  out->WriteU16(static_cast<uint16_t>(red.size()));
  for (uint8_t tab_type : red) out->WriteU8(tab_type);
}

// One row of sc_gerBook_ability (0x5AB4) / sc_gerBook_ability_lv_up (0x5AB5).
// The client reads ten bytes straight into PM_GerHandBookAbility.
void WriteGerBookAbilityRow(SerBuffer* out, uint8_t department, uint8_t level,
                            bool has_next, uint16_t count) {
  out->WriteU8(department);  // +0x19
  out->WriteU8(0);           // +0x18, unread by the client
  out->WriteU8(1);           // +0x1a, percent
  out->WriteU16(static_cast<uint16_t>(level * kGerBookFlashPercentPerLevel));
  out->WriteU8(level);       // +0x1e
  out->WriteU8(1);           // +0x1f, percent
  out->WriteU16(has_next
                    ? static_cast<uint16_t>((level + 1) * kGerBookFlashPercentPerLevel)
                    : 0);
  out->WriteU8(static_cast<uint8_t>(std::min<uint16_t>(count, 0xFF)));
}

// Snapshot used when a spirit is acquired: owned (ger_id, rank) rows plus the
// per-department 闪光能力 levels before the acquisition.
struct GerBookOwnedState {
  std::unordered_set<uint32_t> rows;
  std::array<uint16_t, 9> dept_counts{};
  std::array<uint8_t, 9> dept_levels{};
};

GerBookOwnedState CaptureGerBookOwnedState(const Role& role, const Catalog& catalog) {
  GerBookOwnedState state;
  for (const Ger& ger : role.gers) {
    const HandbookRowProto* row =
        catalog.FindHandbookBaseRow(static_cast<uint16_t>(ger.type_id));
    if (row == nullptr) continue;
    state.rows.insert(HandbookRowKey(row->ger_id, row->rank));
  }
  for (uint32_t key : state.rows) {
    const uint16_t ger_id = static_cast<uint16_t>(key >> 16);
    const GerProto* proto = catalog.FindGer(ger_id);
    if (proto == nullptr || proto->enchant_type == 0 || proto->enchant_type > 8) continue;
    ++state.dept_counts[proto->enchant_type];
  }
  for (uint8_t department = 1; department <= 8; ++department) {
    const auto& ladder = catalog.HandbookFlashRowsOf(department);
    if (ladder.empty()) continue;
    uint8_t level = 0;
    for (const HandbookFlashRowProto* row : ladder) {
      if (row->threshold > state.dept_counts[department]) break;
      level = row->level;
    }
    state.dept_levels[department] = level;
  }
  return state;
}

}  // namespace

void World::OnGerBookInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_gerBook_info @0x13d1a00 takes (u8 type, u8 always-1). The 1 means "always
  // answer"; sc_gerBook_info @0x13d191c reads the type back, then the row count,
  // and only parses at all when type > 1, so a request for the ordinary book
  // (type 1) would be dropped by the client itself.
  uint8_t type = 0;
  uint8_t always = 0;
  if (!in->ReadU8(&type) || !in->ReadU8(&always)) {
    type = 0;
  }
  if (session != nullptr) session->gerbook_tab = type;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(type);
    out->WriteU16(0);
    out->WriteU8(0);
    out->WriteU16(0);
    return;
  }
  WriteGerBookInfoPayload(out, *role, *catalog_, type);
  const uint8_t label = GerBookLabelOfType(type);
  const size_t row_count =
      label == 0 ? 0 : OwnedHandbookRows(*role, *catalog_, label).size();
  const std::vector<uint8_t> red = GerBookRedTabTypes(*role, *catalog_);
  std::printf("[world] gerbook info role=%lld type=%u label=%u rows=%zu red=%zu\n",
              static_cast<long long>(role->id), type, label, row_count, red.size());
}

void World::OnGerBookGer(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_gerBook_ger 0x5AAD carries {u32 gerId, u16 rank}; it is sent when an owned
  // row is opened. sc_gerbook_ger @0x13d1b84 skips 8/32/16 bits (the echoed
  // request header), then reads u16 n + n red-tab bytes into manager+0x78.
  uint32_t ger_id = 0;
  uint16_t rank = 0;
  if (!in->ReadU32(&ger_id) || !in->ReadU16(&rank)) {
    ger_id = 0;
    rank = 0;
  }
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(0);
    out->WriteU32(ger_id);
    out->WriteU16(rank);
    out->WriteU16(0);
    return;
  }
  const uint32_t key = HandbookRowKey(static_cast<uint16_t>(ger_id), rank);
  if (role->handbook_read.insert(key).second) {
    role->handbook_read_dirty = true;
    repository_->SaveRole(*role);
  }
  const std::vector<uint8_t> red = GerBookRedTabTypes(*role, *catalog_);
  out->WriteU8(0);
  out->WriteU32(ger_id);
  out->WriteU16(rank);
  out->WriteU16(static_cast<uint16_t>(red.size()));
  for (uint8_t tab_type : red) out->WriteU8(tab_type);
  std::printf("[world] gerbook ger role=%lld ger=%u rank=%u red=%zu\n",
              static_cast<long long>(role->id), ger_id, static_cast<unsigned>(rank),
              red.size());
}

void World::PushGerBookAcquired(int64_t role_id,
                                const std::unordered_set<uint32_t>& before_rows,
                                const std::array<uint8_t, 9>& before_levels,
                                const Role& role) {
  const GerBookOwnedState now = CaptureGerBookOwnedState(role, *catalog_);
  std::vector<uint32_t> new_rows;
  for (uint32_t key : now.rows) {
    if (before_rows.find(key) == before_rows.end()) new_rows.push_back(key);
  }
  std::sort(new_rows.begin(), new_rows.end());

  std::vector<uint8_t> unlock;
  if (!new_rows.empty()) {
    SerBuffer frame;
    frame.WriteU16(static_cast<uint16_t>(new_rows.size()));
    for (uint32_t key : new_rows) {
      frame.WriteU32(key >> 16);
      frame.WriteU16(static_cast<uint16_t>(key & 0xFFFFu));
      frame.WriteU32(0);  // obtain time: not stored
      frame.WriteU16(kGerBookSourceCreated);
      frame.WriteU8(1);   // red dot on the new row
    }
    unlock = frame.raw();
    std::printf("[world] gerbook unlock push role=%lld rows=%zu\n",
                static_cast<long long>(role_id), new_rows.size());
  }

  std::array<std::vector<uint8_t>, 9> lvups;
  for (uint8_t department = 1; department <= 8; ++department) {
    if (now.dept_levels[department] <= before_levels[department]) continue;
    const auto& ladder = catalog_->HandbookFlashRowsOf(department);
    const uint8_t level = now.dept_levels[department];
    const bool has_next = !ladder.empty() && level < ladder.back()->level;
    SerBuffer frame;
    WriteGerBookAbilityRow(&frame, department, level, has_next,
                           now.dept_counts[department]);
    lvups[department] = frame.raw();
    std::printf("[world] gerbook ability lvup push role=%lld dept=%u level=%u count=%u\n",
                static_cast<long long>(role_id), static_cast<unsigned>(department),
                static_cast<unsigned>(level),
                static_cast<unsigned>(now.dept_counts[department]));
  }

  for (auto& [session_id, peer] : sessions_) {
    if (peer.role_id != role_id) continue;
    if (!unlock.empty()) {
      QueuePush(session_id, kScGerBookUnlock, unlock);
      if (peer.gerbook_tab != 0) {
        SerBuffer info;
        WriteGerBookInfoPayload(&info, role, *catalog_, peer.gerbook_tab);
        QueuePush(session_id, kScGerBookInfo, info.raw());
      }
    }
    for (uint8_t department = 1; department <= 8; ++department) {
      if (!lvups[department].empty()) {
        QueuePush(session_id, kScGerBookAbilityLvUp, lvups[department]);
      }
    }
  }
}

void World::OnGerBookTask(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_gerBook_task has no body. sc_gerBook_task @0x13d1650 clears the manager's
  // task array and reads `u16 n` rows of
  //   u16 task id, u16 finish, u16 target, u8 claimed, p_reward_info2
  // (PM_GerHandBookGerTask @0x2a29120: +0x18/+0x1a/+0x1c/+0x1e/+0x20). The panel
  // then sorts them into 可领取 / 进行中 / 已领取 by `finish < target` and the
  // claimed byte (PM_LayerGerHandBookReward::onResetWnd @0x16a1d00).
  Role* role = RoleOf(session);
  const auto& tasks = catalog_->handbook_tasks();
  out->WriteU16(static_cast<uint16_t>(tasks.size()));
  for (const HandbookTaskProto& task : tasks) {
    const uint32_t finish =
        role == nullptr ? 0 : HandbookTaskProgress(*role, *catalog_, task);
    const bool claimed = role == nullptr || role->HandbookTaskClaimed(task.id);
    out->WriteU16(static_cast<uint16_t>(task.id));
    out->WriteU16(static_cast<uint16_t>(std::min<uint32_t>(finish, 0xFFFF)));
    out->WriteU16(static_cast<uint16_t>(std::min<uint32_t>(task.sum_max, 0xFFFF)));
    out->WriteU8(claimed ? 1 : 0);
    uint32_t gold = 0;
    uint32_t diamond = 0;
    GerBookTaskReward(task, &gold, &diamond);
    WriteRewardInfo(out, gold, 0, 0, diamond, 0, {});
  }
}

void World::OnGerBookCommitTask(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_gerBook_commitTask @0x13d1a50 carries the u16 task id the row's 领取 button
  // sends (PM_NodeGerHandBookRewardUnit::onCommit @0x16a5a00 reads GerTask+0x18).
  uint16_t task_id = 0;
  Role* role = RoleOf(session);
  if (!in->ReadU16(&task_id) || role == nullptr) {
    out->WriteU8(kGerBookClaimUnknown);
    return;
  }
  const HandbookTaskProto* task = nullptr;
  for (const HandbookTaskProto& row : catalog_->handbook_tasks()) {
    if (row.id == task_id) {
      task = &row;
      break;
    }
  }
  if (task == nullptr) {
    out->WriteU8(kGerBookClaimUnknown);
    std::printf("[world] gerbook claim role=%lld task=%u unknown\n",
                static_cast<long long>(role->id), task_id);
    return;
  }
  // Refusals carry the status byte only: sc_gerBook_commitTask reads the u8 and,
  // for 1/2, jumps straight to a message.
  if (role->HandbookTaskClaimed(task->id)) {
    out->WriteU8(kGerBookClaimNotComplete);
    std::printf("[world] gerbook claim role=%lld task=%u already claimed\n",
                static_cast<long long>(role->id), task_id);
    return;
  }
  const uint32_t finish = HandbookTaskProgress(*role, *catalog_, *task);
  if (finish < task->sum_max) {
    out->WriteU8(kGerBookClaimNotComplete);
    std::printf("[world] gerbook claim role=%lld task=%u not complete finish=%u need=%u\n",
                static_cast<long long>(role->id), task_id, finish, task->sum_max);
    return;
  }
  uint32_t gold = 0;
  uint32_t diamond = 0;
  GerBookTaskReward(*task, &gold, &diamond);
  std::vector<RewardEntry> entries;
  RewardEntry gold_entry;
  gold_entry.type = 1;
  gold_entry.value = kGoldItemId;
  gold_entry.count = gold;
  RewardEntry diamond_entry;
  diamond_entry.type = 1;
  diamond_entry.value = kDiamondItemId;
  diamond_entry.count = diamond;
  entries.push_back(gold_entry);
  entries.push_back(diamond_entry);
  const GrantedRewards granted = GrantRewards(role, entries);
  PushItems(session, granted.items, granted.new_items);
  role->ClaimHandbookTask(task->id);
  repository_->SaveRole(*role);
  // Success frame: status 0, the echoed task id, then the p_reward_info2 the 获得
  // popup builds (PM_RewardInfo::Read @0x1287800: five u32 counters, item list,
  // ger list).
  out->WriteU8(kGerBookClaimOk);
  out->WriteU16(static_cast<uint16_t>(task->id));
  WriteRewardInfo(out, gold, 0, 0, diamond, 0, {});
  if (granted.coin != 0 || granted.gold != 0) PushCurrency(session);
  std::printf("[world] gerbook claim role=%lld task=%u finish=%u ok gold=%u diamond=%u\n",
              static_cast<long long>(role->id), task_id, finish, gold, diamond);
}

void World::OnGerBookRank(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_gerBook_rank @0x13d1a30 takes one u8 page number; the reply is
  //   u8 page, one self row, u16 n, n list rows
  // (sc_gerBook_rank @0x13ce554). The first byte is where the client's page
  // counter comes from -- `getRankPage()` reads manager+0x144, which the parser
  // only writes on success -- and `getIsNextRankPageSuccess()` (manager+0x141) is
  // its only "more pages" signal: set when the page is non-empty *or* when it is
  // page 1, cleared for an empty page >= 2. PM_LayerGerHandBookRank::onServerMsgRecv
  // @0x16a4d48 then pops 最后一页了 and rewinds its own counter.
  uint8_t page = 1;
  if (!in->ReadU8(&page) || page == 0) page = 1;
  Role* role = RoleOf(session);

  // The ranking pools every role loaded in this process (roles_); an account that
  // is offline has no snapshot here, so it is not listed. Scores are per role, so
  // several copies of one spirit count once, exactly like the tabs' 已收集 N/M.
  std::vector<GerBookRankRow> ranked;
  ranked.reserve(roles_.size());
  for (const auto& [id, other] : roles_) {
    (void)id;
    ranked.push_back(GerBookRankOf(*other, *catalog_));
  }
  SortGerBookRank(&ranked);

  uint16_t self_rank = 0;
  const GerBookRankRow* self = SelfGerBookRankRow(ranked, role);
  if (self != nullptr) self_rank = static_cast<uint16_t>(self - ranked.data() + 1);

  // The self row is always present (rank 0 = 无排名 for a session without a role),
  // even on a page beyond the end: that is what keeps the panel's own cell drawn.
  out->WriteU8(page);
  WriteGerBookRankRow(out, self_rank, role == nullptr ? std::string() : role->name,
                      self == nullptr ? 0 : self->score(),
                      self == nullptr ? 0 : self->showcase_ger());

  const size_t begin = static_cast<size_t>(page - 1) * kGerBookRankPageSize;
  const size_t end = std::min(begin + kGerBookRankPageSize, ranked.size());
  const size_t count = begin < end ? end - begin : 0;
  out->WriteU16(static_cast<uint16_t>(count));
  for (size_t i = begin; i < begin + count; ++i) {
    const GerBookRankRow& row = ranked[i];
    WriteGerBookRankRow(out, static_cast<uint16_t>(i + 1), row.role->name, row.score(),
                        row.showcase_ger());
  }
  std::printf("[world] gerbook rank role=%lld page=%u rows=%zu/%zu self=%u score=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), page, count,
              ranked.size(), self_rank, self == nullptr ? 0 : self->score());
}

void World::OnGerBookTimeLimitInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_gerBook_timeLimitInfo 0x5AB6 has no body and is sent once while the window
  // is being built (PM_GerHandBookInterface::onEntryClicked and
  // TK_SceneLoading::initDataOnFrame). sc_gerBook_timeLimitInfo @0x13cf630 reads
  // exactly three fields: u32 start, u32 end (manager+0x14c/+0x150, compared with
  // the server clock by isOpenLimitRank @0x13d0e70) and the description string
  // (+0x158). Only a window that contains "now" makes the two 限时 sub-tabs
  // (限时榜 / 限时奖励) appear at all, so this server runs one always-open weekly
  // season instead of an event schedule.
  const LocalRange window = LocalWeekWindow(std::time(nullptr));
  out->WriteU32(window.start);
  out->WriteU32(window.end);
  out->WriteString(kGerBookLimitRankDes);
  Role* role = RoleOf(session);
  std::printf("[world] gerbook limit info role=%lld start=%u end=%u des=%s\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), window.start, window.end,
              kGerBookLimitRankDes);
}

void World::OnGerBookTimeLimitRank(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_gerBook_timeLimitRank 0x5AB8 takes one u8 page. sc_gerBook_timeLimitRank
  // @0x13cf7a8 reads the same shape as sc_gerBook_rank and then one extra pair of
  // u16 per row plus a list of the row's own spirits:
  //   u8 page,
  //   row: u16 rank, string name, u32 zone, u16 owned, u16 total,
  //        u16 m, m x { u8 nameType, u32 gerId, u16 form, u32 obtainTime,
  //                    u16, u16 ownedIcon, u16 totalIcon },
  //   u16 n, n x row
  // setinfo2 @0x1b3b460 renders zone as "[%d区]", the pair as "%d/%d", and every
  // list entry as a PM_NodeHandBookIcon (its init @0x16a79b4 takes
  // nameType, gerId, form, "%d/%d" counts, showProgress). The page/stop flag is
  // manager+0x160/+0x164 exactly like the cross-server board.
  uint8_t page = 1;
  if (!in->ReadU8(&page) || page == 0) page = 1;
  Role* role = RoleOf(session);

  // 限时 season model: the pool is the whole 图册 (798 rows across the eight
  // tabs), so "owned/total" is the same progress the tabs show, and the per-row
  // icon list is every row the role owns. There is no event-rotation table in
  // xml/ger_handbook, so this is the server's own season (M20_GERBOOK.md §3.6).
  const uint16_t total =
      static_cast<uint16_t>(std::min<size_t>(catalog_->handbook_rows().size(), 0xFFFF));
  std::vector<GerBookRankRow> ranked;
  ranked.reserve(roles_.size());
  for (const auto& [id, other] : roles_) {
    (void)id;
    ranked.push_back(GerBookRankOf(*other, *catalog_));
  }
  SortGerBookRank(&ranked);

  uint16_t self_rank = 0;
  const GerBookRankRow* self = SelfGerBookRankRow(ranked, role);
  if (self != nullptr) self_rank = static_cast<uint16_t>(self - ranked.data() + 1);

  out->WriteU8(page);
  WriteGerBookLimitRankRow(out, self_rank, self, total);

  const size_t begin = static_cast<size_t>(page - 1) * kGerBookRankPageSize;
  const size_t end = std::min(begin + kGerBookRankPageSize, ranked.size());
  const size_t count = begin < end ? end - begin : 0;
  out->WriteU16(static_cast<uint16_t>(count));
  for (size_t i = begin; i < begin + count; ++i) {
    WriteGerBookLimitRankRow(out, static_cast<uint16_t>(i + 1), &ranked[i], total);
  }
  std::printf("[world] gerbook limit rank role=%lld page=%u rows=%zu/%zu self=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), page, count,
              ranked.size(), self_rank);
}

void World::OnGerBookRankReward(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_gerBook_rankReward 0x5AAF is sent by the 总榜周奖励 tab. The frame is a
  // preview only - the cell has no claim button (PM_NodeGerHandBookRewardRank has
  // no click selector), so there is no claim command to implement. The bands are
  // this server's own season rewards (M20_GERBOOK.md §3.7), paid nowhere.
  constexpr GerBookRewardBand kBands[] = {
      {1, 1, 100000, 500},
      {2, 3, 60000, 300},
      {4, 10, 30000, 150},
      {11, 50, 10000, 50},
  };
  WriteGerBookRewardBands(out, kBands);
  Role* role = RoleOf(session);
  std::printf("[world] gerbook rank reward role=%lld bands=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), std::size(kBands));
}

void World::OnGerBookLimitRankReward(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_gerBook_limitRankReward 0x5ABC is the 限时奖励预览 tab: same frame shape as
  // the weekly board, a richer ladder because the 限时 season is the shorter one.
  constexpr GerBookRewardBand kBands[] = {
      {1, 1, 200000, 1000},
      {2, 5, 100000, 500},
      {6, 20, 50000, 200},
      {21, 100, 20000, 80},
  };
  WriteGerBookRewardBands(out, kBands);
  Role* role = RoleOf(session);
  std::printf("[world] gerbook limit reward role=%lld bands=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), std::size(kBands));
}

// Local (client) build type of one server build id, or 0 when the id is outside
// 1..8 -- the same rejection the client's own mapper does.
uint32_t HomeLocalBuildType(uint32_t server_type) {
  return server_type < 9 ? kHomeBuildLocalType[server_type] : 0;
}

uint8_t HomeBuildMaxLevel(const Catalog& catalog, uint32_t server_type) {
  const uint32_t local = HomeLocalBuildType(server_type);
  return local == 0 ? 0 : catalog.HomeBuildMaxLevel(local);
}

void WriteHomeBuildRow(SerBuffer* out, uint32_t server_type, uint8_t level, uint8_t max_level) {
  out->WriteU32(server_type);
  out->WriteU32(level);
  out->WriteU32(max_level);
}

namespace {

constexpr uint32_t kHomeCirrusReadySeconds = 1;
constexpr uint32_t kHomeBountyOwnerBase = 0x40000000u;

// sc_home_info @0x13f5378 tail is needDountyWinRate; the point wallet travels
// through 0x279f and role_info field 51 instead.
void WriteHomeInfoBodyLegacy(const Catalog& catalog, const Role* role, SerBuffer* out) {
  struct Row {
    uint32_t type = 0;
    uint8_t level = 0;
    uint8_t max_level = 0;
  };
  std::vector<Row> rows;
  for (uint32_t type = 1; type <= 8; ++type) {
    const uint8_t max_level = HomeBuildMaxLevel(catalog, type);
    if (max_level == 0) continue;
    rows.push_back({type, role == nullptr ? uint8_t{0} : role->homeland_builds[type],
                    max_level});
  }
  out->WriteU8(role == nullptr ? 1 : role->homeland_stage);
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const Row& row : rows) WriteHomeBuildRow(out, row.type, row.level, row.max_level);
  out->WriteU32(role == nullptr ? 0 : role->homeland_win_rate);
}

std::array<uint16_t, 3> HomeTaskTargets(const Catalog& catalog, const Role::HomeTask& task) {
  std::vector<uint16_t> pool;
  for (const HomeCirrusProto& proto : catalog.home_cirrus()) {
    for (uint16_t id : proto.ger_types) {
      if (id == 0 || catalog.FindGer(id) == nullptr) continue;
      if (std::find(pool.begin(), pool.end(), id) == pool.end()) pool.push_back(id);
    }
  }
  if (pool.empty()) pool.push_back(static_cast<uint16_t>(kStarterTypeId));
  std::array<uint16_t, 3> out{};
  const size_t offset = (static_cast<size_t>(task.template_id) + task.quality) % pool.size();
  for (size_t i = 0; i < out.size(); ++i) out[i] = pool[(offset + i) % pool.size()];
  return out;
}

void WriteHomeTaskRow(SerBuffer* out, const Catalog& catalog, const Role& role,
                      const Role::HomeTask& task) {
  const uint8_t target_num =
      task.target_num == 0 ? 3 : static_cast<uint8_t>(std::min<uint8_t>(task.target_num, 3));
  const std::array<uint16_t, 3> targets = HomeTaskTargets(catalog, task);
  out->WriteU32(task.template_id);
  out->WriteU8(task.quality);
  out->WriteU32(task.task_level);
  out->WriteU16(target_num);
  for (uint8_t i = 0; i < target_num; ++i) out->WriteU32(targets[i]);
  out->WriteU32(task.timeout);
  out->WriteU32(task.finish_time);
  out->WriteU32(task.point);
  // TK_RewardData::create: task rewards are represented by the home point
  // column (+0x3c), so the embedded p_reward block is empty.
  WriteRewardInfo(out, 0, 0, 0, 0, 0,
                  std::vector<std::pair<uint32_t, uint32_t>>{},
                  std::vector<std::pair<uint32_t, uint32_t>>{});
  out->WriteU8(task.state);
  out->WriteU32(task.assignee_id);
  uint16_t ger_count = 0;
  for (uint64_t uid : task.ger_uids) {
    if (uid != 0) ++ger_count;
  }
  out->WriteU16(ger_count);
  for (uint64_t uid : task.ger_uids) {
    if (uid != 0) out->WriteU64(uid);
  }
  // Per-target template columns: u16 count then count x u32/u8/u32. The server
  // always sends the three-entry target arrays so PM_LayerHomeTaskDetail::addPos
  // can index 0..2 safely.
  out->WriteU16(3);
  for (size_t i = 0; i < targets.size(); ++i) out->WriteU32(targets[i]);
  out->WriteU16(3);
  for (size_t i = 0; i < targets.size(); ++i) {
    out->WriteU8(static_cast<uint8_t>(1 + ((task.quality + i) % 5)));
  }
  out->WriteU16(3);
  for (size_t i = 0; i < targets.size(); ++i) {
    out->WriteU32(std::max<uint32_t>(1, task.task_level + static_cast<uint32_t>(i)));
  }
  out->WriteU32(task.owner_role_id);
  out->WriteU32(task.name_id);
  out->WriteU32(task.role_level);
  out->WriteString(task.kind == 0 ? role.name : std::string("冒险家"));
  out->WriteString("");
}

size_t WriteHomeTaskInfoPayload(const Catalog& catalog, const Role& role,
                              SerBuffer* out) {
  std::vector<const Role::HomeTask*> rows;
  for (const Role::HomeTask& task : role.home_tasks) {
    if (task.kind == 0) rows.push_back(&task);
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const Role::HomeTask* task : rows) WriteHomeTaskRow(out, catalog, role, *task);
  return rows.size();
}

uint32_t ActiveAcceptedBounties(const Role& role) {
  uint32_t count = 0;
  for (const Role::HomeTask& task : role.home_tasks) {
    if (task.kind != 1) continue;
    if (task.owner_role_id == static_cast<uint32_t>(role.id)) continue;
    if (task.assignee_id != static_cast<uint32_t>(role.id)) continue;
    if (task.state == 2 || task.state == 4) ++count;
  }
  return count;
}

void EnsureHomeTasks(Role* role) {
  if (role == nullptr || !role->home_tasks.empty()) return;
  const uint32_t owner_id = static_cast<uint32_t>(role->id);
  for (uint32_t i = 0; i < 7; ++i) {
    Role::HomeTask task;
    const uint32_t quality = i + 1;
    task.template_id = 101 + i;
    task.kind = 0;
    task.quality = static_cast<uint8_t>(quality);
    task.task_level = quality * 10;
    task.target_num = 3;
    task.point = kHomeTaskPointPerQuality * quality;
    task.name_id = 1 + (i % 7);
    task.state = 1;
    task.assignee_id = owner_id;
    task.owner_role_id = owner_id;
    task.role_level = quality * 10;
    task.finish_time = kHomeTaskDurationSeconds;
    role->home_tasks.push_back(task);
  }
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  for (uint32_t i = 0; i < 5; ++i) {
    Role::HomeTask task;
    const uint32_t quality = 1 + (i % 5);
    task.template_id = 201 + i;
    task.kind = 1;
    task.quality = static_cast<uint8_t>(quality);
    task.task_level = quality * 10;
    task.target_num = 3;
    task.point = kHomeTaskPointPerQuality * quality;
    task.name_id = 1 + ((i + 1) % 7);
    // Other players' posted bounties: state 3 makes them show up in the
    // bounty hall's 悬赏任务 tab where the accept button (onBountryStart) is
    // bound, with a fresh expiry window.
    task.state = 3;
    task.owner_role_id = kHomeBountyOwnerBase + i;
    task.assignee_id = task.owner_role_id;
    task.role_level = quality * 10;
    task.timeout = now + kHomeTaskDurationSeconds;
    task.finish_time = kHomeTaskDurationSeconds;
    role->home_tasks.push_back(task);
  }
  role->home_tasks_dirty = true;
  role->homeland_dirty = true;
}

bool AdvanceHomeTasks(Role* role, uint32_t now) {
  if (role == nullptr) return false;
  bool changed = false;
  for (Role::HomeTask& task : role->home_tasks) {
    if (task.timeout == 0 || now < task.timeout) continue;
    if (task.state == 2) {
      // Own task finished: pay its 家园点 and make it available again.
      role->homeland_point += task.point;
      role->homeland_dirty = true;
      task.state = 1;
      task.assignee_id = task.owner_role_id;
      task.timeout = 0;
      task.finish_time = kHomeTaskDurationSeconds;
      task.ger_uids = {0, 0, 0};
      changed = true;
    } else if (task.state == 3) {
      if (task.kind == 0) {
        // A posted own bounty expired without a taker.
        task.state = 1;
        task.assignee_id = task.owner_role_id;
        task.timeout = 0;
        task.finish_time = kHomeTaskDurationSeconds;
        task.ger_uids = {0, 0, 0};
      } else {
        // An unaccepted public bounty refreshes its expiry.
        task.timeout = now + kHomeTaskDurationSeconds;
      }
      changed = true;
    } else if (task.state == 4) {
      // An accepted bounty completed: pay the taker and reset the row.
      role->homeland_point += task.point;
      role->homeland_dirty = true;
      if (task.kind == 0) {
        task.state = 1;
        task.assignee_id = task.owner_role_id;
        task.timeout = 0;
      } else {
        task.state = 3;
        task.assignee_id = task.owner_role_id;
        task.timeout = now + kHomeTaskDurationSeconds;
      }
      task.finish_time = kHomeTaskDurationSeconds;
      task.ger_uids = {0, 0, 0};
      changed = true;
    }
  }
  if (changed) role->home_tasks_dirty = true;
  return changed;
}

Role::HomeTask* FindHomeTask(Role* role, uint32_t template_id) {
  if (role == nullptr) return nullptr;
  for (Role::HomeTask& task : role->home_tasks) {
    if (task.template_id == template_id) return &task;
  }
  return nullptr;
}

uint32_t HomeCirrusNeedTili(uint32_t pos) { return 1 + (pos - 1) / 2; }
uint32_t HomeCirrusNeedGold(uint32_t pos) { return 1000u * pos; }

uint32_t HomeCirrusFallbackType(const Catalog& catalog, const HomeCirrusProto& proto) {
  for (uint16_t id : proto.ger_types) {
    if (id != 0 && catalog.FindGer(id) != nullptr) return id;
  }
  return kStarterTypeId;
}

void HomeCirrusPresentation(const Catalog& catalog, const Role& role,
                            const HomeCirrusProto& proto, const Role::HomeCirrusState& state,
                            uint32_t* ger_type, uint32_t* ger_quality) {
  uint32_t type = HomeCirrusFallbackType(catalog, proto);
  uint32_t quality = 1;
  if (state.ger_id != 0) {
    if (const Ger* ger = role.FindGer(static_cast<int64_t>(state.ger_id))) {
      type = ger->type_id;
      if (const GerProto* ger_proto = catalog.FindGer(type)) {
        quality = ger_proto->star == 0 ? 1 : ger_proto->star;
      }
    }
  }
  *ger_type = type == 0 ? kStarterTypeId : type;
  *ger_quality = quality == 0 ? 1 : quality;
}

void WriteHomeCirrusRewardBlob(SerBuffer* out, const HomeCirrusProto& proto) {
  uint32_t coin = 0;
  uint32_t diamond = 0;
  uint32_t badge = 0;
  std::vector<std::pair<uint32_t, uint32_t>> items;
  std::vector<std::pair<uint32_t, uint32_t>> gers;
  for (const RewardEntry& reward : proto.rewards) {
    if (reward.type == 1) {
      if (reward.value == kGoldItemId) {
        coin += reward.count;
      } else if (reward.value == kDiamondItemId) {
        diamond += reward.count;
      } else if (reward.value == kBadgeItemId) {
        badge += reward.count;
      } else {
        items.emplace_back(reward.value, reward.count);
      }
    } else if (reward.type == 2) {
      gers.emplace_back(reward.value, reward.count);
    }
  }
  WriteRewardInfo(out, coin, 0, 0, diamond, badge, items, gers);
}

void WriteHomeCirrusRow(SerBuffer* out, const Catalog& catalog, const Role& role,
                        const HomeCirrusProto& proto) {
  const Role::HomeCirrusState& state = role.home_cirrus[proto.pos - 1];
  uint32_t ger_type = 0;
  uint32_t ger_quality = 0;
  HomeCirrusPresentation(catalog, role, proto, state, &ger_type, &ger_quality);
  out->WriteU32(proto.pos);
  out->WriteU32(proto.role_lv);
  out->WriteU32(proto.cirrus_lv);
  out->WriteU8(state.is_win);
  out->WriteU32(state.timestamp);
  out->WriteU64(state.ger_id);
  out->WriteU8(state.cost_type);
  WriteHomeCirrusRewardBlob(out, proto);
  out->WriteU32(HomeCirrusNeedTili(proto.pos));
  out->WriteU32(HomeCirrusNeedGold(proto.pos));
  out->WriteU32(ger_type);
  out->WriteU32(ger_quality);
}

}  // namespace

void World::OnHomeInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // sc_home_info @0x13f5378: u8 stage, u16 n, n x {u32 server build type,
  // u32 curLevel, u32 maxLevel}, u32 needDountyWinRate. The client maps the type
  // through getLocalBuildTypeByServerBuildType and patches its own
  // PM_ServerBuildLevelData array, so every id sent must be one the client knows
  // (1..8); an unknown id is read but never matched, and the row after it would
  // desync the buffer.
  Role* role = RoleOf(session);
  // The row count precedes the rows and is not known until every building has
  // been resolved, so collect first. (SerBuffer::WriteBytes is the length-prefixed
  // string writer, not a raw append.)
  WriteHomeInfoBodyLegacy(*catalog_, role, out);
  std::printf("[world] home info role=%lld stage=%u builds=%zu win_rate=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              role == nullptr ? 1 : role->homeland_stage, catalog_->home_cirrus().size(),
              role == nullptr ? 0 : role->homeland_win_rate);
}

void World::OnHomeBuild(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_home_build @0x13f4xxx sends one u32 server build type; sc_home_build
  // @0x13f6xxx answers u8 result and, only when it is 1, u16 n + n rows of the
  // same {type, curLevel, maxLevel} shape. Each row must be a known id for the
  // reason in OnHomeInfo, and the client only patches the buildings it is told
  // about, so answering with the changed one is enough.
  uint32_t server_type = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU32(&server_type)) {
    out->WriteU8(kHomeBuildNoGold);
    return;
  }
  const uint8_t max_level = HomeBuildMaxLevel(*catalog_, server_type);
  if (max_level == 0) {
    out->WriteU8(kHomeBuildMaxed);
    return;
  }
  const uint8_t level = role->homeland_builds[server_type];
  if (level >= max_level) {
    out->WriteU8(kHomeBuildMaxed);
    std::printf("[world] home build role=%lld type=%u maxed at %u\n",
                static_cast<long long>(role->id), server_type, level);
    return;
  }
  const int64_t cost = kHomeBuildGoldPerLevel * (level + 1);
  if (role->gold < cost) {
    out->WriteU8(kHomeBuildNoGold);
    std::printf("[world] home build role=%lld type=%u needs %lld gold, has %lld\n",
                static_cast<long long>(role->id), server_type,
                static_cast<long long>(cost), static_cast<long long>(role->gold));
    return;
  }
  role->gold -= cost;
  role->homeland_builds[server_type] = static_cast<uint8_t>(level + 1);
  role->homeland_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(kHomeBuildOk);
  out->WriteU16(1);
  WriteHomeBuildRow(out, server_type, role->homeland_builds[server_type], max_level);
  PushCurrency(session);
  std::printf("[world] home build role=%lld type=%u level=%u/%u cost=%lld gold=%lld\n",
              static_cast<long long>(role->id), server_type,
              role->homeland_builds[server_type], max_level,
              static_cast<long long>(cost), static_cast<long long>(role->gold));
}

void World::OnHomeGetFriend(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_home_get_friend 0x5149 = u32 roleID; sc_home_get_friend @0x13f5044 reads
  // u8 stage, u16 buildCount, buildCount x {u32 server build type, u32 curLevel,
  // u32 maxLevel}, then u32 friend level. PM_HomeLandManager uses the rows for
  // PM_HomeLandFriendInfo and then calls PM_HomeLandInterface::goFriendStead,
  // whose cs_homestead_get_friend_info (0x4eef) is the actual friend home frame.
  // The target may be offline, so resolve it through LoadRoleById like A12.
  uint32_t target_id = 0;
  if (!in->ReadU32(&target_id)) return;
  Role* self = RoleOf(session);
  std::optional<Role> storage;
  Role* target = (self != nullptr && target_id == static_cast<uint32_t>(self->id))
                     ? self
                     : ResolveHomeRole(static_cast<int64_t>(target_id), &storage);
  struct Row {
    uint32_t type = 0;
    uint32_t level = 0;
    uint32_t max_level = 0;
  };
  std::vector<Row> rows;
  if (target != nullptr) {
    for (uint32_t type = 1; type <= 8; ++type) {
      const uint8_t max_level = HomeBuildMaxLevel(*catalog_, type);
      if (max_level == 0) continue;
      rows.push_back({type, target->homeland_builds[type], max_level});
    }
  }
  out->WriteU8(target == nullptr ? 1 : target->homeland_stage);
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const Row& row : rows) {
    out->WriteU32(row.type);
    out->WriteU32(row.level);
    out->WriteU32(row.max_level);
  }
  out->WriteU32(target == nullptr ? 0 : target->level);
  std::printf("[world] home get friend role=%lld target=%u builds=%zu level=%u\n",
              static_cast<long long>(self == nullptr ? 0 : self->id), target_id,
              rows.size(), target == nullptr ? 0 : target->level);
}

void World::OnHomeUpStage(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kHomeUpStageFail);
    return;
  }
  const size_t max_stage = catalog_->home_states().size() + 1;
  const HomeStateProto* need = catalog_->FindHomeState(role->homeland_stage);
  if (role->homeland_stage == 0 || role->homeland_stage >= max_stage || need == nullptr) {
    out->WriteU8(kHomeUpStageFail);
    return;
  }
  bool ready = true;
  for (const HomeStateBuildNeed& build : need->builds) {
    if (build.build_type > 8 || role->homeland_builds[build.build_type] < build.level) {
      ready = false;
      break;
    }
  }
  if (ready) {
    for (const HomeStateItemNeed& item : need->items) {
      if (item.count == 0) continue;
      if (role->homeland_point < item.count && ItemTotal(*role, item.item_id) < item.count) {
        ready = false;
        break;
      }
    }
  }
  if (!ready) {
    out->WriteU8(kHomeUpStageFail);
    std::printf("[world] home up_stage refused role=%lld stage=%u\n",
                static_cast<long long>(role->id), role->homeland_stage);
    return;
  }
  bool points_changed = false;
  std::vector<uint32_t> consumed_items;
  for (const HomeStateItemNeed& item : need->items) {
    if (item.count == 0) continue;
    // PM_LayerHomeLandBook::onResetWnd compares the <item> row against
    // TK_RoleData::getHomelandPoint, while the table names item 20045. Accept
    // either wallet (points first), so both the decompiled client gate and the
    // XML row are honoured.
    if (role->homeland_point >= item.count) {
      role->homeland_point -= item.count;
      points_changed = true;
    } else if (role->ConsumeItem(item.item_id, item.count)) {
      consumed_items.push_back(item.item_id);
    }
  }
  role->homeland_stage = static_cast<uint8_t>(role->homeland_stage + 1);
  role->homeland_dirty = true;
  repository_->SaveRole(*role);
  if (points_changed) {
    SerBuffer point;
    point.WriteU32(role->homeland_point);
    QueueStatePush(session->id, kScRoleUpdateHomeland, point.raw(), true);
  }
  if (!consumed_items.empty()) {
    std::sort(consumed_items.begin(), consumed_items.end());
    consumed_items.erase(std::unique(consumed_items.begin(), consumed_items.end()),
                         consumed_items.end());
    PushItemCounts(session, consumed_items, true);
  }
  SerBuffer info;
  WriteHomeInfoBodyLegacy(*catalog_, role, &info);
  QueueStatePush(session->id, kScHomeInfo, info.raw(), true);
  out->WriteU8(kHomeUpStageOk);
  std::printf("[world] home up_stage role=%lld stage=%u builds_needed=%zu items_needed=%zu "
              "points=%u\n",
              static_cast<long long>(role->id), role->homeland_stage, need->builds.size(),
              need->items.size(), role->homeland_point);
}

void World::OnHomeTaskInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU16(0);
    return;
  }
  EnsureHomeTasks(role);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const uint32_t point_before = role->homeland_point;
  (void)AdvanceHomeTasks(role, now);
  if (role->homeland_point != point_before) {
    SerBuffer point;
    point.WriteU32(role->homeland_point);
    QueueStatePush(session->id, kScRoleUpdateHomeland, point.raw(), true);
  }
  if (role->home_tasks_dirty) repository_->SaveRole(*role);
  const size_t row_count = WriteHomeTaskInfoPayload(*catalog_, *role, out);
  std::printf("[world] home task_info role=%lld rows=%zu\n",
              static_cast<long long>(role->id), row_count);
}

void World::PushHomeTaskInfo(SessionState* session, const Role& role) {
  SerBuffer payload;
  (void)WriteHomeTaskInfoPayload(*catalog_, role, &payload);
  QueueStatePush(session->id, kScHomeTaskInfo, payload.raw(), true);
}

void World::OnHomeTaskOperate(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint8_t op = 0;
  uint32_t task_template_id = 0;
  uint16_t ger_count = 0;
  uint32_t role_arg = 0;
  // cs_home_task_operate writes u8 op, u32 template, u16 count, count x u64
  // (the selected spirit uids, written back-to-front), then u32 role/owner id.
  bool readable = in != nullptr && in->ReadU8(&op) && in->ReadU32(&task_template_id) &&
                  in->ReadU16(&ger_count);
  std::vector<uint64_t> gers;
  if (readable && ger_count > 3) readable = false;
  for (uint16_t i = 0; readable && i < ger_count; ++i) {
    uint64_t uid = 0;
    if (!in->ReadU64(&uid)) {
      readable = false;
      break;
    }
    gers.push_back(uid);
  }
  if (readable) readable = in->ReadU32(&role_arg);
  Role* role = RoleOf(session);
  if (!readable || role == nullptr) {
    out->WriteU8(kHomeTaskStatusFail);
    return;
  }
  EnsureHomeTasks(role);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const uint32_t point_before = role->homeland_point;
  const bool advanced = AdvanceHomeTasks(role, now);
  if (role->homeland_point != point_before) {
    SerBuffer point;
    point.WriteU32(role->homeland_point);
    QueueStatePush(session->id, kScRoleUpdateHomeland, point.raw(), true);
  }
  Role::HomeTask* task = FindHomeTask(role, task_template_id);
  if (task == nullptr) {
    if (advanced) repository_->SaveRole(*role);
    out->WriteU8(kHomeTaskStatusFail);
    return;
  }
  const auto finish = [&](uint8_t status) {
    if (role->home_tasks_dirty) repository_->SaveRole(*role);
    if (status == kHomeTaskStatusOk && task->kind == 0) {
      PushHomeTaskInfo(session, *role);
    }
    out->WriteU8(status);
  };
  if (op == kHomeTaskOpStart) {
    // Own tasks start from state 1; public bounties are posted in state 3 and
    // are accepted from the bounty hall (onBountryStart). Legacy saves may
    // still hold a bounty in state 1, so accept that too.
    const uint32_t expected_arg = task->kind == 0 ? task->assignee_id : task->owner_role_id;
    const bool startable =
        task->kind == 0 ? task->state == 1 : (task->state == 1 || task->state == 3);
    if (!startable || role_arg != expected_arg ||
        (task->kind == 1 && task->owner_role_id == static_cast<uint32_t>(role->id))) {
      finish(kHomeTaskStatusFail);
      return;
    }
    if (task->kind == 1 && ActiveAcceptedBounties(*role) >= kHomeTaskAcceptMax) {
      finish(kHomeTaskStatusAcceptMax);
      return;
    }
    for (uint64_t uid : gers) {
      if (uid != 0 && role->FindGer(static_cast<int64_t>(uid)) == nullptr) {
        finish(kHomeTaskStatusNoResource);
        return;
      }
    }
    // Own task started: state 2 (can stop). Accepted bounty: state 4 (shows
    // the owner name and settles on the timer).
    task->state = task->kind == 0 ? 2 : 4;
    task->assignee_id = static_cast<uint32_t>(role->id);
    task->timeout = now + kHomeTaskDurationSeconds;
    task->finish_time = kHomeTaskDurationSeconds;
    task->ger_uids = {0, 0, 0};
    for (size_t i = 0; i < gers.size() && i < task->ger_uids.size(); ++i) {
      task->ger_uids[i] = gers[i];
    }
    role->home_tasks_dirty = true;
    finish(kHomeTaskStatusOk);
    std::printf("[world] home task start role=%lld template=%u bounty=%u gers=%zu state=%u\n",
                static_cast<long long>(role->id), task->template_id,
                static_cast<unsigned>(task->kind), gers.size(),
                static_cast<unsigned>(task->state));
    return;
  }
  if (op == kHomeTaskOpCommit) {
    // op 2 is the client's 悬赏 action (onBountyClick -> "你确定要悬赏这个任务吗?"):
    // posting an own state-1 task to the bounty hall turns it into state 3.
    if (task->kind != 0 || task->state != 1 || role_arg != task->assignee_id) {
      finish(kHomeTaskStatusFail);
      return;
    }
    task->state = 3;
    task->assignee_id = static_cast<uint32_t>(role->id);
    task->timeout = now + kHomeTaskDurationSeconds;
    task->finish_time = kHomeTaskDurationSeconds;
    task->ger_uids = {0, 0, 0};
    role->home_tasks_dirty = true;
    finish(kHomeTaskStatusOk);
    std::printf("[world] home task post_bounty role=%lld template=%u timeout=%u\n",
                static_cast<long long>(role->id), task->template_id, task->timeout);
    return;
  }
  if (op == kHomeTaskOpStop) {
    const bool stoppable =
        task->state == 2 || (task->kind == 1 && task->state == 4);
    if (!stoppable || role_arg != task->assignee_id) {
      finish(kHomeTaskStatusFail);
      return;
    }
    if (task->kind == 0) {
      task->state = 1;
      task->assignee_id = task->owner_role_id;
      task->timeout = 0;
    } else {
      // Give an accepted public bounty back to the bounty hall.
      task->state = 3;
      task->assignee_id = task->owner_role_id;
      task->timeout = now + kHomeTaskDurationSeconds;
    }
    task->finish_time = kHomeTaskDurationSeconds;
    task->ger_uids = {0, 0, 0};
    role->home_tasks_dirty = true;
    finish(kHomeTaskStatusOk);
    std::printf("[world] home task stop role=%lld template=%u state=%u\n",
                static_cast<long long>(role->id), task->template_id,
                static_cast<unsigned>(task->state));
    return;
  }
  finish(kHomeTaskStatusFail);
}

void World::OnHomeBountyTaskInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU16(0);
    out->WriteU32(0);
    out->WriteU32(kHomeTaskAcceptMax);
    return;
  }
  EnsureHomeTasks(role);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const uint32_t point_before = role->homeland_point;
  (void)AdvanceHomeTasks(role, now);
  if (role->homeland_point != point_before) {
    SerBuffer point;
    point.WriteU32(role->homeland_point);
    QueueStatePush(session->id, kScRoleUpdateHomeland, point.raw(), true);
  }
  std::vector<const Role::HomeTask*> rows;
  for (const Role::HomeTask& task : role->home_tasks) {
    if (task.kind == 1) rows.push_back(&task);
  }
  const uint32_t accept_num = ActiveAcceptedBounties(*role);
  if (role->home_tasks_dirty) repository_->SaveRole(*role);
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const Role::HomeTask* task : rows) WriteHomeTaskRow(out, *catalog_, *role, *task);
  out->WriteU32(accept_num);
  out->WriteU32(kHomeTaskAcceptMax);
  std::printf("[world] home bounty_info role=%lld rows=%zu accept=%u/%u\n",
              static_cast<long long>(role->id), rows.size(), accept_num,
              kHomeTaskAcceptMax);
}

void World::OnHomeCirrusInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint32_t role_id = 0;
  if (in != nullptr) (void)in->ReadU32(&role_id);
  Role* self = RoleOf(session);
  std::optional<Role> storage;
  Role* target = self;
  uint32_t flag = 0;
  if (role_id != 0 && (self == nullptr || role_id != static_cast<uint32_t>(self->id))) {
    flag = 1;
    target = ResolveHomeRole(static_cast<int64_t>(role_id), &storage);
  }
  out->WriteU32(flag);
  if (target == nullptr) {
    out->WriteU16(0);
    std::printf("[world] home cirrus info role=0x%x flag=%u rows=0\n", role_id, flag);
    return;
  }
  std::vector<const HomeCirrusProto*> rows;
  for (const HomeCirrusProto& proto : catalog_->home_cirrus()) {
    if (proto.pos >= 1 && proto.pos <= 8) rows.push_back(&proto);
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const HomeCirrusProto* proto : rows) {
    WriteHomeCirrusRow(out, *catalog_, *target, *proto);
  }
  std::printf("[world] home cirrus info role=%lld target=%lld flag=%u rows=%zu\n",
              static_cast<long long>(self == nullptr ? 0 : self->id),
              static_cast<long long>(target->id), flag, rows.size());
}

void World::OnHomeCirrusFight(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint32_t cirrus_index = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || in == nullptr || !in->ReadU32(&cirrus_index)) {
    out->WriteU8(kHomeCirrusStatusFail);
    return;
  }
  const HomeCirrusProto* proto = catalog_->FindHomeCirrus(cirrus_index);
  if (proto == nullptr || cirrus_index < 1 || cirrus_index > 8) {
    out->WriteU8(kHomeCirrusStatusFail);
    return;
  }
  Role::HomeCirrusState& state = role->home_cirrus[cirrus_index - 1];
  // Mirrors PM_NodeHomeMoTengMission::onFunctionClick: isWin 0 starts the
  // fight, 1/2 leave only the production panel, and 3 can be re-fought only on
  // the final cirrus (pos 8).
  if (state.is_win == 1 || state.is_win == 2 ||
      (state.is_win == 3 && cirrus_index != 8)) {
    out->WriteU8(kHomeCirrusStatusFail);
    return;
  }
  state.is_win = 1;
  state.timestamp = 0;
  state.ger_id = 0;
  state.cost_type = 0;
  role->home_cirrus_dirty = true;
  repository_->SaveRole(*role);

  BattleActor player;
  if (const Ger* ger = FirstFieldedGer(*role); ger != nullptr) {
    if (const GerProto* ger_proto = catalog_->FindGer(ger->type_id)) {
      player = MakePlayerActor(*catalog_, *role, *ger_proto, ger->level,
                               ger->intelligence_lv);
    }
  }
  if (player.max_hp == 0) player = MakeEnemy(*catalog_, kStarterTypeId, 1);
  const uint32_t enemy_type = HomeCirrusFallbackType(*catalog_, *proto);
  BattleActor enemy = MakeEnemy(
      *catalog_, enemy_type,
      static_cast<uint16_t>(std::max<uint32_t>(1, std::min<uint32_t>(proto->cirrus_lv, 10))));
  if (enemy.max_hp == 0) enemy = MakeEnemy(*catalog_, kStarterTypeId, 1);
  const BattleTeam player_team = MakePlayerTeam(*catalog_, *role);
  const BattleTeam enemy_team = MakeEnemyTeam(enemy);
  const bool team_battle = UseTeamBattle(player_team, enemy_team);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const uint64_t seed = (static_cast<uint64_t>(role->id) << 32) ^
                        (static_cast<uint64_t>(now) << 8) ^ cirrus_index;
  BattleResult battle;
  if (team_battle) {
    battle = ResolveTeamBattle(player_team, enemy_team, seed, 0, 0,
                               &skill_catalog_);
  } else {
    battle = ResolveBattle(player, enemy, seed, 0, 0);
  }
  uint64_t damage = 0;
  for (const BattleLogEntry& entry : battle.log) {
    if (entry.actor == 0) damage += entry.damage;
  }
  if (damage == 0) damage = 1;
  const uint64_t enemy_hp = enemy.max_hp == 0 ? 1 : enemy.max_hp;
  out->WriteU8(kHomeCirrusStatusOk);
  out->WriteU16(0);
  if (team_battle) {
    battle.win = true;
    WriteTeamStructDatas(out, player_team, enemy_team, battle);
  } else {
    WriteStructDatas(out, player, enemy, battle, damage, enemy_hp, true);
  }
  std::printf("[world] home cirrus fight role=%lld index=%u enemy=%u damage=%llu\n",
              static_cast<long long>(role->id), cirrus_index, enemy_type,
              static_cast<unsigned long long>(damage));
}

void World::OnHomeCirrusOperate(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint32_t op = 0;
  uint32_t cirrus_index = 0;
  uint64_t ger_id = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || in == nullptr || !in->ReadU32(&op) || !in->ReadU32(&cirrus_index) ||
      !in->ReadU64(&ger_id)) {
    out->WriteU8(kHomeCirrusStatusFail);
    return;
  }
  const HomeCirrusProto* proto = catalog_->FindHomeCirrus(cirrus_index);
  if (proto == nullptr || cirrus_index < 1 || cirrus_index > 8) {
    out->WriteU8(kHomeCirrusStatusFail);
    return;
  }
  Role::HomeCirrusState& state = role->home_cirrus[cirrus_index - 1];
  if (op == kHomeCirrusOpTili || op == kHomeCirrusOpGold) {
    if (state.is_win != 1 || state.timestamp != 0) {
      out->WriteU8(kHomeCirrusStatusFail);
      return;
    }
    if (ger_id != 0 && role->FindGer(static_cast<int64_t>(ger_id)) == nullptr) {
      out->WriteU8(kHomeCirrusStatusFail);
      return;
    }
    const uint32_t need_tili = HomeCirrusNeedTili(cirrus_index);
    const uint32_t need_gold = HomeCirrusNeedGold(cirrus_index);
    if (op == kHomeCirrusOpTili) {
      if (role->energy < need_tili) {
        out->WriteU8(kHomeCirrusStatusNoResource);
        return;
      }
      role->energy = static_cast<uint16_t>(role->energy - need_tili);
    } else {
      // PM_LayerHomeMotengProduce::onResetWnd compares getGold/getGoldBoune
      // (the diamond wallet, TK_RoleData+0x88) against PM_HomeCirrusData
      // needGold, so the gold option spends diamonds, not 金币.
      if (role->diamond < static_cast<int64_t>(need_gold)) {
        out->WriteU8(kHomeCirrusStatusNoResource);
        return;
      }
      role->diamond -= need_gold;
    }
    state.cost_type = static_cast<uint8_t>(op);
    state.timestamp = static_cast<uint32_t>(std::time(nullptr)) + kHomeCirrusReadySeconds;
    state.ger_id = ger_id;
    state.is_win = 1;
    role->home_cirrus_dirty = true;
    repository_->SaveRole(*role);
    if (op == kHomeCirrusOpTili) {
      PushEnergy(session, true);
    } else {
      PushCurrency(session, true);
    }
    out->WriteU8(kHomeCirrusStatusOk);
    std::printf("[world] home cirrus produce role=%lld index=%u op=%u ger=%llu ready=%u\n",
                static_cast<long long>(role->id), cirrus_index, op,
                static_cast<unsigned long long>(ger_id), state.timestamp);
    return;
  }
  if (op == kHomeCirrusOpClaim) {
    if (state.is_win != 1 || state.timestamp == 0) {
      out->WriteU8(kHomeCirrusStatusFail);
      return;
    }
    const GerBookOwnedState book_before = CaptureGerBookOwnedState(*role, *catalog_);
    std::vector<RewardEntry> entries;
    std::vector<RewardEntry> ger_rewards;
    for (const RewardEntry& reward : proto->rewards) {
      if (reward.type == 1) {
        entries.push_back(reward);
      } else if (reward.type == 2) {
        ger_rewards.push_back(reward);
      }
    }
    const GrantedRewards granted = GrantRewards(role, entries);
    std::vector<size_t> new_ger_indices;
    for (const RewardEntry& reward : ger_rewards) {
      const GerProto* ger_proto = catalog_->FindAnyGer(reward.value);
      if (ger_proto == nullptr) continue;
      for (uint32_t i = 0; i < reward.count && role->gers.size() < 200; ++i) {
        Ger ger;
        ger.type_id = ger_proto->type_id;
        ger.star = ger_proto->star;
        role->gers.push_back(ger);
        new_ger_indices.push_back(role->gers.size() - 1);
      }
    }
    state.is_win = 3;
    state.timestamp = 0;
    state.ger_id = 0;
    state.cost_type = 0;
    role->home_cirrus_dirty = true;
    repository_->SaveRole(*role);
    PushItems(session, granted.items, granted.new_items, true);
    if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0 || granted.medal != 0) {
      PushCurrency(session, true);
    }
    PushGersNew(session, *role, new_ger_indices, true);
    if (!new_ger_indices.empty()) {
      PushGerBookAcquired(role->id, book_before.rows, book_before.dept_levels, *role);
    }
    out->WriteU8(kHomeCirrusStatusOk);
    std::printf("[world] home cirrus claim role=%lld index=%u items=%zu gers=%zu\n",
                static_cast<long long>(role->id), cirrus_index, granted.items.size(),
                new_ger_indices.size());
    return;
  }
  out->WriteU8(kHomeCirrusStatusFail);
}

void World::OnHomeExchange(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint32_t left = 0;
  uint32_t right = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || in == nullptr || !in->ReadU32(&left) || !in->ReadU32(&right) ||
      left > kHomeExchangeMaxUnits || right > kHomeExchangeMaxUnits ||
      (left == 0 && right == 0)) {
    out->WriteU8(kHomeExchangeFail);
    return;
  }
  const uint64_t total_units = static_cast<uint64_t>(left) + right;
  const uint64_t cost64 = total_units * kHomeExchangeUnitCost;
  if (cost64 > role->homeland_point) {
    out->WriteU8(kHomeExchangeFail);
    return;
  }
  std::vector<RewardEntry> entries{
      RewardEntry{1, 20045, static_cast<uint32_t>(total_units)}};
  const GrantedRewards granted = GrantRewards(role, entries);
  if (granted.items.empty()) {
    out->WriteU8(kHomeExchangeFail);
    return;
  }
  role->homeland_point -= static_cast<uint32_t>(cost64);
  role->homeland_dirty = true;
  repository_->SaveRole(*role);
  PushItems(session, granted.items, granted.new_items, true);
  SerBuffer point;
  point.WriteU32(role->homeland_point);
  QueueStatePush(session->id, kScRoleUpdateHomeland, point.raw(), true);
  out->WriteU8(kHomeExchangeOk);
  std::printf("[world] home exchange role=%lld left=%u right=%u item=%u point=%u\n",
              static_cast<long long>(role->id), left, right,
              static_cast<uint32_t>(total_units), role->homeland_point);
}

// One machine row of the 家园 planting frames. PM_HomeSteadMachine::read @0x13f8b90
// reads `u8 number` and then update @0x13f8bd8 reads, in this order:
//   u16 seedItemID, u32 endSecond, u32 harvest, u32 addEnergy,
//   u32 addEnergyStop, u8 productTimes, u32 startSecond
// so a row is 24 bytes and `number` must be one the client has a plot for.
void WriteHomeMachineRow(SerBuffer* out, uint8_t number, const Role::HomelandMachine& machine) {
  out->WriteU8(number);
  out->WriteU16(machine.seed_item);
  out->WriteU32(machine.end_sec);
  out->WriteU32(machine.harvest);
  out->WriteU32(machine.add_energy);
  out->WriteU32(machine.add_energy_stop);
  out->WriteU8(machine.product_times);
  out->WriteU32(machine.start_sec);
}

namespace {

// PM_HomeSteadMachine::isMature @0x13f9fac is `endSecond == 0 && seed != 0 &&
// harvest != 0`: while growing the wire carries the absolute endSecond, then
// 0 means "ready to collect". Normalize old/past rows on the way out so a
// scene reload still shows a plot that ripened while nobody was online.
Role::HomelandMachine HomesteadMachineForWire(const Role::HomelandMachine& machine,
                                               uint32_t now) {
  Role::HomelandMachine out = machine;
  if (out.seed_item != 0 && out.end_sec != 0 && out.end_sec <= now) out.end_sec = 0;
  return out;
}

}  // namespace

// Every plot the client can draw: a prefix of xml/homeland's Machine rows. The
// server stores how many plots the role unlocked (schema v37, default 1), and the
// client's setMaxUnlockNumber internally adds one and caps at 7, so sending the
// unlocked count - never one row more after plot 6 - is what keeps the 7th slot
// out of the panel.
std::vector<const HomeMachineProto*> HomeMachinesOf(const Catalog& catalog,
                                                    uint8_t unlocked_count) {
  std::vector<const HomeMachineProto*> unlocked;
  for (const HomeMachineProto& machine : catalog.home_machines()) {
    if (machine.number == 0 || machine.number > unlocked_count) continue;
    unlocked.push_back(&machine);
  }
  return unlocked;
}

void World::WriteHomeLogRow(const HomeLogEntry& entry, SerBuffer* out) {
  out->WriteString(entry.role_name);
  out->WriteU8(entry.type);
  out->WriteU8(entry.mark);
  out->WriteString(entry.target);
  out->WriteU8(entry.machine);
  out->WriteU32(entry.time);
}

// Appends one row to the owner's 家园日志 ring (PM_HomeSteadLog::read @0x13f99c4
// reads string roleName, u8 type, u8 mark, string target, u8 machineNumber,
// u32 triggerTime). `actor_name` is the role whose action produced the row, so a
// friend adding energy shows their own name in the home owner's log.
void World::PushHomeLog(Role* owner, std::string_view actor_name, uint8_t type,
                        std::string_view target, uint8_t machine, uint32_t now) {
  if (owner == nullptr) return;
  std::deque<HomeLogEntry>& ring = homeland_logs_[owner->id];
  HomeLogEntry entry;
  entry.role_name = std::string(actor_name);
  entry.type = type;
  entry.mark = 0;
  entry.target = std::string(target);
  entry.machine = machine;
  entry.time = now;
  ring.push_back(std::move(entry));
  while (ring.size() > kHomeLogMaxRows) ring.pop_front();
}

void World::WriteHomeInformation(const Role* role, SerBuffer* out) {
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  uint8_t energy_left = kHomeEnergyPerDay;
  if (role != nullptr) {
    const uint32_t used = role->DailyCounterValue(today, kDailyHomeEnergy);
    energy_left = static_cast<uint8_t>(used >= kHomeEnergyPerDay ? 0 : kHomeEnergyPerDay - used);
  }
  const Ger* guardian = nullptr;
  if (role != nullptr && role->homeland_monster_uid != 0) {
    guardian = role->FindGer(role->homeland_monster_uid);
  }
  out->WriteString(role == nullptr ? std::string_view("") : std::string_view(role->name));
  out->WriteU8(energy_left);
  out->WriteU8(role == nullptr ? 0 : role->homeland_mating_times);
  out->WriteU32(role == nullptr ? 0 : role->homeland_mating_cool_until);
  out->WriteU8(role == nullptr ? 0 : role->homeland_mating_add);
  out->WriteU16(guardian == nullptr ? 0 : static_cast<uint16_t>(guardian->type_id));
  out->WriteU64(guardian == nullptr ? 0 : static_cast<uint64_t>(guardian->id));
  out->WriteU16(guardian == nullptr ? 0 : guardian->star);
  out->WriteU16(guardian == nullptr ? 0 : guardian->level);
  out->WriteU32(0);  // lastRefreshMating
  out->WriteU32(0);  // monsterSkin
}

Role* World::ResolveHomeRole(int64_t role_id, std::optional<Role>* storage) {
  if (role_id == 0) return nullptr;
  const auto it = roles_.find(role_id);
  if (it != roles_.end()) return it->second.get();
  *storage = repository_->LoadRoleById(role_id);
  return storage->has_value() ? &storage->value() : nullptr;
}

void World::BroadcastHomesteadSync(uint16_t cmd, SerBuffer& payload) {
  for (const auto& [session_id, session] : sessions_) {
    if (session.role_id == 0) continue;
    QueuePush(session_id, cmd, payload.raw());
  }
}

void World::SettleHomesteadRipe(int64_t now) {
  const uint32_t now32 = static_cast<uint32_t>(now);
  std::vector<std::pair<TimedPushWriter, std::vector<uint8_t>>> outgoing;
  {
    std::lock_guard<std::mutex> guard(mutex_);
    for (auto& [role_id, role] : roles_) {
      std::vector<std::pair<uint8_t, Role::HomelandMachine>> ripened;
      for (auto& [number, machine] : role->homeland_machines) {
        if (!machine.planted() || machine.end_sec == 0 || machine.end_sec > now32) continue;
        machine.end_sec = 0;  // PM_HomeSteadMachine::isMature requires endSecond == 0
        ripened.emplace_back(number, machine);
      }
      if (ripened.empty()) continue;
      role->homeland_machines_dirty = true;
      repository_->SaveRole(*role);
      for (const auto& [number, machine] : ripened) {
        SerBuffer row;
        WriteHomeMachineRow(&row, number, machine);
        Frame frame;
        frame.cmd = kScHomesteadUpdateMachine;
        frame.payload = row.raw();
        const std::vector<uint8_t> encoded = EncodeResponseFrame(frame);
        for (const auto& [session_id, session] : sessions_) {
          if (session.role_id != role_id) continue;
          const auto writer_it = timed_pushes_.find(session_id);
          if (writer_it != timed_pushes_.end() && writer_it->second) {
            outgoing.emplace_back(writer_it->second, encoded);
          } else {
            QueuePush(session_id, kScHomesteadUpdateMachine, row.raw());
          }
        }
        std::printf("[world] homestead ripe role=%lld machine=%u seed=%u harvest=%u\n",
                    static_cast<long long>(role_id), number, machine.seed_item,
                    machine.harvest);
      }
    }
  }
  // Timed writers take the per-socket lock with try_to_lock and make sure the
  // frame cannot be split by a concurrent reply; they must be called without
  // mutex_ held (see PushKarosCollectionTick).
  for (auto& [writer, frame] : outgoing) (void)writer(frame);
}

void World::OnHomesteadInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // sc_homestead_get_info 0x4eee = PM_HomeSteadInformation::read @0x13f8f48
  // followed by PM_HomeSteadData::read's `u16 n ; n x machine row`. Only the
  // plots the role unlocked are listed (schema v37; default plot 1).
  Role* role = RoleOf(session);
  WriteHomeInformation(role, out);
  const auto unlocked =
      HomeMachinesOf(*catalog_, role == nullptr ? uint8_t{1} : role->homeland_unlocked);
  out->WriteU16(static_cast<uint16_t>(unlocked.size()));
  std::string log;
  const Role::HomelandMachine kEmpty;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  for (const HomeMachineProto* proto : unlocked) {
    const Role::HomelandMachine* machine = &kEmpty;
    if (role != nullptr) {
      const auto it = role->homeland_machines.find(proto->number);
      if (it != role->homeland_machines.end()) machine = &it->second;
    }
    const Role::HomelandMachine wire = HomesteadMachineForWire(*machine, now);
    WriteHomeMachineRow(out, proto->number, wire);
    log += " " + std::to_string(proto->number) + ":" +
           (machine->planted() ? std::to_string(machine->seed_item) : std::string("-"));
  }
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  const uint32_t used = role == nullptr ? 0 : role->DailyCounterValue(today, kDailyHomeEnergy);
  const uint8_t energy_left =
      static_cast<uint8_t>(used >= kHomeEnergyPerDay ? 0 : kHomeEnergyPerDay - used);
  std::printf("[world] homestead info role=%lld energy=%u/%u unlocked=%zu%s\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              static_cast<unsigned>(energy_left), kHomeEnergyPerDay, unlocked.size(),
              log.c_str());
}

void World::OnHomesteadSeeding(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homestead_seeding 0x4ef7 = `u8 machine number, u16 seed item id`; the reply
  // 0x4ef8 is a single machine row (updateMachineWithSerBuffer @0x16f7314 reads
  // exactly one, no count).
  uint8_t number = 0;
  uint16_t seed_item = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU8(&number) || !in->ReadU16(&seed_item)) return;
  const auto unlocked = HomeMachinesOf(*catalog_, role->homeland_unlocked);
  const bool known = std::any_of(unlocked.begin(), unlocked.end(),
                                 [number](const HomeMachineProto* m) {
                                   return m->number == number;
                                 });
  const HomeSeedProto* seed = catalog_->FindHomeSeed(seed_item);
  const ItemStack* stack = role->FindItem(seed_item);
  Role::HomelandMachine machine = role->homeland_machines[number];
  if (!known || seed == nullptr || stack == nullptr || stack->count == 0 ||
      machine.planted()) {
    // Nothing to say: the client keeps its plot and shows nothing. Re-send the
    // current row so its state cannot drift from the server's.
    const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
    WriteHomeMachineRow(out, number, HomesteadMachineForWire(machine, now));
    std::printf("[world] homestead seeding refused role=%lld machine=%u seed=%u "
                "known=%d inbag=%d planted=%d\n",
                static_cast<long long>(role->id), number, seed_item, known ? 1 : 0,
                stack == nullptr ? 0 : static_cast<int>(stack->count),
                machine.planted() ? 1 : 0);
    return;
  }
  const HomeProductProto* product = catalog_->HomeProductAt(role->level);
  role->ConsumeItem(seed_item, 1);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  machine.seed_item = seed_item;
  machine.start_sec = now;
  machine.end_sec = now + kHomeSeedRipeSeconds;
  machine.harvest = product == nullptr ? 0 : product->coin;
  machine.add_energy = 0;
  machine.add_energy_stop = 0;
  machine.product_times = 1;
  role->homeland_machines[number] = machine;
  role->homeland_machines_dirty = true;
  role->AddDailyCounter(LocalDay(static_cast<int64_t>(now)), kDailyHomePlant, 1);
  repository_->SaveRole(*role);
  PushTaskChange(session, {kTaskConditionHomePlant}, /*boxes=*/false);
  PushHomeLog(role, role->name, kHomeLogOther, std::to_string(seed_item), number, now);
  WriteHomeMachineRow(out, number, machine);
  std::printf("[world] homestead seeding role=%lld machine=%u seed=%u end=%u "
              "harvest=%u\n",
              static_cast<long long>(role->id), number, seed_item, machine.end_sec,
              machine.harvest);
}

void World::OnHomesteadHarvest(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homestead_harvest 0x4ef5 = `u8 machine number`; sc_homestead_harvest 0x4ef6
  // reads one machine row and then one PM_RewardView::readRewardTemplateValue
  // (@0x1bc9a58): u8 kind + u32 amount. The coin is the amount the plot paid, so
  // the client's reward widget sees a real value (kind 1 = 金币) instead of a
  // failed ReadUINT8. The plotted row is cleared and the payout goes through
  // GrantRewards so 金币/徽章 bookkeeping stays in one place.
  uint8_t number = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU8(&number)) return;
  Role::HomelandMachine machine;
  const auto found = role->homeland_machines.find(number);
  if (found != role->homeland_machines.end()) machine = found->second;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const bool unlocked = number >= 1 && number <= role->homeland_unlocked;
  if (!unlocked || !machine.planted() || machine.end_sec > now) {
    WriteHomeMachineRow(out, number, HomesteadMachineForWire(machine, now));
    const RewardEntry none{1, kGoldItemId, 0};
    WriteRewardValue(out, none);
    std::printf("[world] homestead harvest refused role=%lld machine=%u planted=%d "
                "left=%lld\n",
                static_cast<long long>(role->id), number, machine.planted() ? 1 : 0,
                machine.planted()
                    ? static_cast<long long>(machine.end_sec) - static_cast<long long>(now)
                    : 0LL);
    return;
  }
  const HomeProductProto* product = catalog_->HomeProductAt(role->level);
  // 加能量 is a percent bonus on the yield, which is exactly how the machine
  // information panel renders it ("%d%%", see kHomeEnergyPercent).
  const uint32_t coin = machine.harvest * (100 + machine.add_energy) / 100;
  const uint32_t reputation = product == nullptr ? 0 : product->reputation;
  std::vector<RewardEntry> entries;
  if (coin != 0) entries.push_back(RewardEntry{1, kGoldItemId, coin});
  if (reputation != 0) entries.push_back(RewardEntry{1, kBadgeItemId, reputation});
  const GrantedRewards granted = GrantRewards(role, entries);
  role->homeland_machines.erase(number);
  role->homeland_machines_dirty = true;
  repository_->SaveRole(*role);
  PushHomeLog(role, role->name, kHomeLogHarvest, std::string_view(), number, now);
  WriteHomeMachineRow(out, number, Role::HomelandMachine{});
  const RewardEntry shown{1, kGoldItemId, coin};
  WriteRewardValue(out, shown);
  PushItems(session, granted.items, granted.new_items);
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0 ||
      granted.medal != 0) {
    PushCurrency(session);
  }
  std::printf("[world] homestead harvest role=%lld machine=%u coin=%u badge=%u "
              "bonus=%u%% gold=%lld\n",
              static_cast<long long>(role->id), number, coin, reputation,
              machine.add_energy, static_cast<long long>(role->gold));
}

void World::OnHomesteadUproot(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homestead_uproot_seed 0x4ef3 = `u8 machine number`: drop whatever grows there
  // (the seed is not refunded, which is what 拔苗 means). The reply is again one row.
  uint8_t number = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU8(&number)) return;
  bool was_planted = false;
  if (number >= 1 && number <= role->homeland_unlocked) {
    const auto it = role->homeland_machines.find(number);
    if (it != role->homeland_machines.end() && it->second.planted()) {
      was_planted = true;
      role->homeland_machines.erase(it);
      role->homeland_machines_dirty = true;
      repository_->SaveRole(*role);
      PushHomeLog(role, role->name, kHomeLogOther, std::string_view(), number,
                  static_cast<uint32_t>(std::time(nullptr)));
    }
  }
  WriteHomeMachineRow(out, number, Role::HomelandMachine{});
  std::printf("[world] homestead uproot role=%lld machine=%u planted=%d\n",
              static_cast<long long>(role->id), number, was_planted ? 1 : 0);
}

namespace {
uint16_t DragonIslandPosX(uint32_t targ_id);
uint16_t DragonIslandPosY(uint32_t targ_id);
}  // namespace

// One island row of sc_carlos_relic_war_base_info. PM_Dragon_island::create
// @0x136934c calls update @0x13691b8, which reads, in this order,
//   u32 targID (+0x18), u32 islandState (+0x1c), u8 natureType (+0x20),
//   u64 maxHp (+0x28), u64 nowHp (+0x30), u16 posX (+0x38, /10),
//   u16 posY (+0x3a, /10)
// so a row is 29 bytes. The client divides both positions by 10, which is why the
// wire carries design pixels * 10.
void WriteDragonIslandRow(SerBuffer* out, uint32_t targ_id, uint32_t island_state,
                          uint8_t nature, uint64_t max_hp, uint64_t now_hp,
                          uint16_t pos_x, uint16_t pos_y) {
  out->WriteU32(targ_id);
  out->WriteU32(island_state);
  out->WriteU8(nature);
  out->WriteU64(max_hp);
  out->WriteU64(now_hp);
  out->WriteU16(pos_x);
  out->WriteU16(pos_y);
}

// The island part of sc_carlos_relic_attack 0x3a19: the same 25 bytes as
// PM_Dragon_island::updatePart @0x13692xx, i.e. a row without the leading targID.
// The attack frame carries the id on its own (ReadUINT32 -> getDragonIslandBy) and
// then calls updatePart, so writing the 29-byte row here leaves four bytes the
// parser reads as the island state.
void WriteDragonIslandPart(SerBuffer* out, uint32_t island_state, uint8_t nature,
                           uint64_t max_hp, uint64_t now_hp, uint16_t pos_x,
                           uint16_t pos_y) {
  out->WriteU32(island_state);
  out->WriteU8(nature);
  out->WriteU64(max_hp);
  out->WriteU64(now_hp);
  out->WriteU16(pos_x);
  out->WriteU16(pos_y);
}

// The island map key. `gui_main_dragon.ccbi` only owns five normal boss slots
// (`m_pBossAtt1..5`, `m_pBossHpPercent1..5`, ...) and PM_LayerDragonMain::init
// @0x148bf8c branches on key 6 for 大boss, then loops `for (i = 1; i != 6; ++i)`
// over the island map and indexes those arrays with i-1. So the wire carries
// slots 1..5 plus slot 6, and each slot's `natureType` is the template that
// slot renders: slot 1..5 -> natures 1..5, slot 6 -> nature 6 (大boss). The 20
// `xml/item/dragonmine` rows stay in the catalog; only slots 1..6 are active.
uint32_t DragonTargIdForNature(uint8_t nature) {
  if (nature >= 1 && nature <= kDragonActiveIslandRows) return nature;
  return 0;
}

uint8_t DragonNatureForTargId(uint32_t targ_id) {
  if (targ_id >= 1 && targ_id <= kDragonActiveIslandRows) {
    return static_cast<uint8_t>(targ_id);
  }
  return 0;
}

// One row of the 伤害榜 metadata list. PM_Dragon_Role::update @0x1366xxx reads
//   u32 roleID (+0x18), u32 serverID (+0x1c), u128 fightPower (+0x20),
//   u16 level (+0x30), u8 isMale (+0x32, stored as `byte != 0`), u8 title (+0x33),
//   u32 head (+0x34), u64 damageScore (+0x38)
// so a row is 40 bytes. The client keys it by `serverID * 10000000000 + roleID`,
// which is also how PM_NodeDragonRole looks a row up for one aircraft.
void WriteDragonRoleRow(SerBuffer* out, const Role& role, uint64_t damage_score) {
  out->WriteU32(static_cast<uint32_t>(role.id));
  out->WriteU32(kDragonZone);
  out->WriteU64(0);  // fightPower high 64 bits
  out->WriteU64(0);  // fightPower low 64 bits
  out->WriteU16(role.level == 0 ? 1 : role.level);
  out->WriteU8(1);  // isMale: no gender column here, 1 keeps the male icon
  out->WriteU8(0);  // title (称号): 0 = none
  out->WriteU32(0);  // head (avatar id): 0 = the client's default
  out->WriteU64(damage_score);
}

void World::OnDragonInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_carlos_relic_info 0x3a0f has no body. sc_carlos_relic_info @0x13699d0 reads:
  //   u16 canBattleTime      (+0x1b0)
  //   u32 buyNeedGold        (+0x1a8)
  //   u32 buyLeft            (+0x1ac)
  //   u8  status             (+0x1b4) -- getStatus has no caller in the whole
  //                                      library, so 0 is as good as anything
  //   u16 planeLevel         (+0x1b2)
  //   u8  rank               -- read ONCE here and handed to every reward row
  //   u16 n1, n1 x string    -- the box names
  //   u16 n2, n2 x u32       -- their gold prices
  //   u16 n3, n3 x u8        -- 1 = buyable, 0 = already opened (dimmed)
  //   u8  punishState        (+0x1d9)
  //   u32 punishTime         (+0x1dc)
  // The three lists are applied per index onto the same PM_DragonReward array, so
  // they must have the same length or the rows the client keeps stop matching.
  Role* role = RoleOf(session);
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  const Role::DragonState state =
      role == nullptr ? Role::DragonState{} : role->DragonToday(today);
  const uint16_t battles_left = state.battles_used >= kDragonBattlesPerDay
                                    ? 0
                                    : static_cast<uint16_t>(kDragonBattlesPerDay -
                                                            state.battles_used);
  const uint32_t buy_left = state.bought >= kDragonBuyMax
                                ? 0
                                : static_cast<uint32_t>(kDragonBuyMax - state.bought);

  out->WriteU16(battles_left);
  out->WriteU32(kDragonBuyGold);
  out->WriteU32(buy_left);
  out->WriteU8(0);  // status
  out->WriteU16(state.plane_level);
  out->WriteU8(kDragonBoxRank);

  const auto& boxes = catalog_->dragon_boxes();
  const size_t slots = std::min<size_t>(kDragonBoxSlots, boxes.size());
  out->WriteU16(static_cast<uint16_t>(slots));
  for (size_t i = 0; i < slots; ++i) out->WriteString(boxes[i].name);
  out->WriteU16(static_cast<uint16_t>(slots));
  for (size_t i = 0; i < slots; ++i) {
    out->WriteU32(i < std::size(kDragonBoxGold) ? kDragonBoxGold[i] : 0);
  }
  out->WriteU16(static_cast<uint16_t>(slots));
  for (size_t i = 0; i < slots; ++i) {
    out->WriteU8((state.box_opened & (1u << i)) == 0 ? 1 : 0);
  }
  out->WriteU8(0);  // punishState
  out->WriteU32(state.punish_until);

  std::printf("[world] dragon info role=%lld battles=%u/%u buy_left=%u plane=%u boxes=%zu "
              "opened=0x%02x\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), battles_left,
              kDragonBattlesPerDay, buy_left, state.plane_level, slots, state.box_opened);
}

void World::OnDragonWarBaseInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_carlos_relic_war_base_info 0x3a11 has no body. sc_carlos_relic_war_base_info
  // @0x136c970 reads:
  //   u8  status (1 = 战场已开战: the parser then sets isSign/isInWar, clears
  //              isInReady, and the 主城 entry icon switches to its "waring" art)
  //   u32 endTime        (+0x18c)
  //   u16 n, n x island row (PM_Dragon_island::create -> update)
  //   u16 n, n x aircraft row (PM_Carlos_Player::update @0x1410xxx)
  //   u16 n, n x ranking row (PM_Dragon_Role::update)
  //   u32 bigBossEndTimeLong (+0x188)
  //   u16 attack         (+0x1d2)
  //   u16 damage         (+0x1d4)
  // This server does not simulate aircraft: that list is empty. `gui_main_dragon.ccbi`
  // has five normal boss slots plus 大boss (key 6), so the map is sent as slots
  // 1..5 (natures 1..5) plus slot 6 (大boss, nature 6). PM_LayerDragonMain::init
  // loops the island map for i = 1..5 and keys its CCB arrays with i-1; a 0x3a12
  // entry for key 6 feeds its 大boss branch. Keys above 6 (the old 100 + nature
  // ids) index those five-slot arrays out of bounds; 20 templates are data only.
  Role* role = RoleOf(session);
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  const Role::DragonState state =
      role == nullptr ? Role::DragonState{} : role->DragonToday(today);
  const uint32_t end_time = DragonWarEnd(now);

  out->WriteU8(kDragonWarStatusRunning);
  out->WriteU32(end_time);

  out->WriteU16(kDragonActiveIslandRows);
  for (uint32_t targ_id = 1; targ_id <= kDragonActiveIslandRows; ++targ_id) {
    const uint8_t nature = static_cast<uint8_t>(targ_id);
    // The pool is shared and persisted (schema v32), so the map has to show the
    // damage somebody already did, not the table's full HP.
    const Repository::DragonIslandPool* pool = DragonIslandAt(targ_id);
    const uint64_t max_hp = pool == nullptr ? kDragonIslandMaxHp : pool->max_hp;
    const uint64_t now_hp = pool == nullptr ? kDragonIslandMaxHp : pool->now_hp;
    WriteDragonIslandRow(out, targ_id,
                         now_hp == 0 ? kDragonIslandStateDead : kDragonIslandStateActive,
                         nature, max_hp, now_hp,
                         static_cast<uint16_t>(DragonIslandPosX(targ_id) * 10),
                         static_cast<uint16_t>(DragonIslandPosY(targ_id) * 10));
  }

  // Aircraft (PM_Carlos_Player): one row for the caller, so PM_LayerDragonMain
  // creates a PM_NodeDragonAirCraft for us and the damage-ranking source
  // (PM_DragonManager+0xb0) is not empty. The row is the full update row
  // (roleID/serverID + fields through the u16 attribute count 0).
  if (role != nullptr) {
    out->WriteU16(1);
    WriteDragonPlaneRow(out, *role, static_cast<uint32_t>(now));
  } else {
    out->WriteU16(0);
  }

  // Damage ranking. PM_DragonDamageDatasouce::sortArray re-sorts the list itself, so
  // the order is the server's choice; sorting by damage keeps the log readable.
  std::vector<std::pair<const Role*, uint64_t>> ranked;
  ranked.reserve(roles_.size());
  for (const auto& [id, other] : roles_) {
    (void)id;
    ranked.emplace_back(other.get(), other->DragonToday(today).damage);
  }
  std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
    if (a.second != b.second) return a.second > b.second;
    return a.first->id < b.first->id;
  });
  out->WriteU16(static_cast<uint16_t>(ranked.size()));
  for (const auto& [row_role, damage] : ranked) WriteDragonRoleRow(out, *row_role, damage);

  // No separate 大boss phase: the same "rest of today" window. getBigBossEndTime
  // (+0x184) is the field PM_NodeSmallBossPoint::ticktime reads, and this frame
  // never sets it -- only getBigBossEndTimeLong is on the wire.
  out->WriteU32(end_time);
  out->WriteU16(state.attack);
  out->WriteU16(static_cast<uint16_t>(std::min<uint32_t>(state.damage, 0xFFFF)));

  // 0x3a12 only carries bigBossEndTimeLong (+0x188), but ticktime reads the short
  // field (+0x184), which only sc_carlos_relic_update 0x3a2f writes. Queue that
  // frame once with the 大boss row so a freshly opened panel already has the
  // deadline instead of waiting for the first attack.
  if (role != nullptr) {
    if (const Repository::DragonIslandPool* boss = DragonIslandAt(6)) {
      PushDragonUpdate(*session, *role, 6, boss, end_time);
    }
  }

  std::printf("[world] dragon war info role=%lld islands=%u roles=%zu end=%u attack=%u "
              "damage=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              static_cast<unsigned>(kDragonActiveIslandRows), ranked.size(), end_time,
              state.attack,
              static_cast<uint32_t>(std::min<uint32_t>(state.damage, 0xFFFF)));
}


void World::OnHomesteadAddEnergy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homestead_addenergy 0x4eff = `u32 ownerRoleID, u8 machineNumber`. The
  // actor's own daily quota (kHomeEnergyPerDay) is spent, while the bonus lands
  // on the owner's plot — which may be a friend's when visiting them. The reply
  // 0x4f00 is u32 ownerRoleID, u8 machineNumber, u8 actor energyTimes,
  // u32 addEnergy, u32 addEnergyStop, then the layer's reward list (`u16 n`).
  uint32_t owner = 0;
  uint8_t number = 0;
  Role* actor = RoleOf(session);
  if (actor == nullptr || !in->ReadU32(&owner) || !in->ReadU8(&number)) return;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const uint32_t today = LocalDay(static_cast<int64_t>(now));
  std::optional<Role> target_storage;
  Role* owner_role = owner == static_cast<uint32_t>(actor->id)
                         ? actor
                         : ResolveHomeRole(static_cast<int64_t>(owner), &target_storage);
  uint32_t used = actor->DailyCounterValue(today, kDailyHomeEnergy);
  Role::HomelandMachine machine;
  bool can_add = false;
  if (owner_role != nullptr) {
    const auto it = owner_role->homeland_machines.find(number);
    if (it != owner_role->homeland_machines.end()) machine = it->second;
    can_add = owner == static_cast<uint32_t>(owner_role->id) &&
              number >= 1 && number <= owner_role->homeland_unlocked &&
              owner_role->homeland_machines.count(number) != 0 && machine.planted() &&
              machine.end_sec > now && machine.add_energy_stop <= now &&
              used < kHomeEnergyPerDay;
  }
  if (can_add) {
    machine.add_energy += kHomeEnergyPercent;
    machine.add_energy_stop = now + kHomeEnergyCooldown;
    owner_role->homeland_machines[number] = machine;
    owner_role->homeland_machines_dirty = true;
    used = actor->AddDailyCounter(today, kDailyHomeEnergy, 1);
    repository_->SaveRole(*owner_role);
    if (owner_role != actor) repository_->SaveRole(*actor);
    PushHomeLog(owner_role, actor->name, kHomeLogOther, std::string_view(), number, now);
  }
  const uint8_t energy_left = static_cast<uint8_t>(
      used >= kHomeEnergyPerDay ? 0 : kHomeEnergyPerDay - used);
  out->WriteU32(owner);
  out->WriteU8(number);
  out->WriteU8(energy_left);
  out->WriteU32(machine.add_energy);
  out->WriteU32(machine.add_energy_stop);
  out->WriteU16(0);  // reward list for PM_LayerHomeLandMain::sc_homestead_addenergy
  std::printf("[world] homestead addenergy role=%lld owner=%u machine=%u applied=%d "
              "bonus=%u%% cooldown=%u energy=%u/%u\n",
              static_cast<long long>(actor->id), owner, number, can_add ? 1 : 0,
              machine.add_energy, machine.add_energy_stop, energy_left,
              kHomeEnergyPerDay);
}

void World::OnHomesteadGetLog(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_homestead_get_log 0x4f02 has no body
  // sc_homestead_get_log @0x13f1d20 reads `u16 n` and then n x
  // PM_HomeSteadLog::read @0x13f99c4. pushLogWithSerbuffer keeps at most 0x13 rows
  // and drops the oldest, so the ring is sent oldest-first.
  Role* role = RoleOf(session);
  const std::deque<HomeLogEntry> empty;
  const auto found = role == nullptr ? homeland_logs_.end() : homeland_logs_.find(role->id);
  const std::deque<HomeLogEntry>& ring = found == homeland_logs_.end() ? empty : found->second;
  out->WriteU16(static_cast<uint16_t>(ring.size()));
  for (const HomeLogEntry& entry : ring) WriteHomeLogRow(entry, out);
  std::printf("[world] homestead log role=%lld rows=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), ring.size());
}

void World::OnHomesteadUnlockMachine(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homestead_unlock_machine 0x4ef1 = `u8 machine number`; sc_homestead_unlock_machine
  // 0x4ef2 is one machine row with no status/error field (the client's handler only
  // calls addObject on the row, so failures answer the empty row plus the separate
  // 0x4eec toast). Plots unlock in order; the row inventory is XML Machine needLevel
  // + needDiamond.
  uint8_t number = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU8(&number)) return;
  const HomeMachineProto* proto = nullptr;
  for (const HomeMachineProto& machine : catalog_->home_machines()) {
    if (machine.number == number) {
      proto = &machine;
      break;
    }
  }
  uint8_t error = 0;
  if (proto == nullptr || number < 1 || number > kHomePlotCount) {
    error = kHomeErrInvalidPlot;
  } else if (number <= role->homeland_unlocked) {
    error = kHomeErrAlreadyUnlocked;
  } else if (number != role->homeland_unlocked + 1) {
    error = kHomeErrNotNextPlot;
  } else if (role->level < proto->need_level) {
    error = kHomeErrLevel;
  } else if (role->diamond < proto->need_diamond) {
    error = kHomeErrDiamond;
  }
  if (error != 0) {
    SerBuffer toast;
    toast.WriteU8(error);
    QueuePush(session->id, kScHomesteadError, toast.raw());
    WriteHomeMachineRow(out, number, Role::HomelandMachine{});
    std::printf("[world] homestead unlock refused role=%lld machine=%u error=%u\n",
                static_cast<long long>(role->id), number, error);
    return;
  }
  role->diamond -= proto->need_diamond;
  role->homeland_unlocked = number;
  role->homeland_dirty = true;
  repository_->SaveRole(*role);
  WriteHomeMachineRow(out, number, Role::HomelandMachine{});
  PushCurrency(session);
  std::printf("[world] homestead unlock role=%lld machine=%u level=%u/%u diamond=%u "
              "left=%lld\n",
              static_cast<long long>(role->id), number, proto->need_level,
              proto->need_diamond, static_cast<unsigned>(number),
              static_cast<long long>(role->diamond));
}

void World::OnHomesteadFriendInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homestead_get_friend_info 0x4eef = `u32 roleID`; sc_homestead_get_friend_info
  // 0x4ef0 is PM_HomeSteadFriendData::read: u32 roleID + PM_HomeSteadInformation
  // + PM_HomeSteadData's u16 machine count/rows. The scene is replaced by this one
  // frame, so reading an offline friend's full Role (via LoadRoleById) is required.
  uint32_t target_id = 0;
  Role* self = RoleOf(session);
  if (!in->ReadU32(&target_id)) return;
  std::optional<Role> storage;
  Role* target = (self != nullptr && target_id == static_cast<uint32_t>(self->id))
                     ? self
                     : ResolveHomeRole(static_cast<int64_t>(target_id), &storage);
  out->WriteU32(target_id);
  if (target == nullptr) {
    WriteHomeInformation(nullptr, out);
    out->WriteU16(0);
    SerBuffer toast;
    toast.WriteU8(kHomeErrUnknownRole);
    QueuePush(session->id, kScHomesteadError, toast.raw());
    return;
  }
  WriteHomeInformation(target, out);
  const auto unlocked = HomeMachinesOf(*catalog_, target->homeland_unlocked);
  out->WriteU16(static_cast<uint16_t>(unlocked.size()));
  const Role::HomelandMachine kEmpty;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  for (const HomeMachineProto* proto : unlocked) {
    const Role::HomelandMachine* machine = &kEmpty;
    const auto it = target->homeland_machines.find(proto->number);
    if (it != target->homeland_machines.end()) machine = &it->second;
    WriteHomeMachineRow(out, proto->number, HomesteadMachineForWire(*machine, now));
  }
  std::printf("[world] homestead friend info role=%lld target=%u unlocked=%u\n",
              static_cast<long long>(self == nullptr ? 0 : self->id), target_id,
              static_cast<unsigned>(target->homeland_unlocked));
}

void World::OnHomesteadFriendLog(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homestead_get_friend_log 0x4f04 = `u32 roleID`; 0x4f05 =
  // PM_LayerHomeLandMain::sc_homestead_get_friend_log (`u32 roleID, u16 n`,
  // n x PM_HomeSteadLog::read). The ring is volatile world state keyed by owner.
  uint32_t target_id = 0;
  if (!in->ReadU32(&target_id)) return;
  out->WriteU32(target_id);
  const auto found = homeland_logs_.find(static_cast<int64_t>(target_id));
  const size_t count = found == homeland_logs_.end() ? 0 : found->second.size();
  out->WriteU16(static_cast<uint16_t>(count));
  if (found != homeland_logs_.end()) {
    for (const HomeLogEntry& entry : found->second) WriteHomeLogRow(entry, out);
  }
  std::printf("[world] homestead friend log role=%lld target=%u rows=%zu\n",
              static_cast<long long>(RoleOf(session) == nullptr ? 0 : RoleOf(session)->id),
              target_id, count);
}

void World::OnHomesteadComposeList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  // cs_homestead_compose_list 0x4f0b (empty) -> 0x4f0c: u16 n + n x
  // PM_HomeSteadComposeData::read (u16 costTypeID, needNum, getNum, targetID).
  const auto& recipes = catalog_->ger_composes();
  out->WriteU16(static_cast<uint16_t>(recipes.size()));
  for (const GerComposeProto& recipe : recipes) {
    out->WriteU16(recipe.cost_type_id);
    out->WriteU16(recipe.need_num);
    out->WriteU16(recipe.get_num);
    out->WriteU16(recipe.target_id);
  }
  std::printf("[world] homestead compose list rows=%zu\n", recipes.size());
}

void World::OnHomesteadCompose(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homestead_compose 0x4f09 = `u16 costTypeID, u16 count` -> 0x4f0a `u8 status`
  // (0 = ok, 1 = 材料不足, 2 = 未知配方). Both PM_LayerHomelandCompose and
  // PM_NodeGerPieceUnit consume the same command; the reply is only the byte.
  uint16_t cost_type_id = 0;
  uint16_t count = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU16(&cost_type_id) || !in->ReadU16(&count)) return;
  uint8_t status = 0;
  const GerComposeProto* recipe = catalog_->FindGerCompose(cost_type_id);
  if (recipe == nullptr) {
    status = 2;
  } else if (count == 0) {
    status = 1;
  } else {
    const uint64_t need = static_cast<uint64_t>(recipe->need_num) * count;
    const uint64_t produced = static_cast<uint64_t>(recipe->get_num) * count;
    const ItemStack* stack = role->FindItem(cost_type_id);
    if (need > UINT32_MAX || produced > UINT32_MAX || stack == nullptr ||
        stack->count < need) {
      status = 1;
    } else if (recipe->target_is_ger && catalog_->FindGer(recipe->target_id) == nullptr) {
      status = 2;
    } else {
      role->ConsumeItem(cost_type_id, static_cast<uint32_t>(need));
      if (recipe->target_is_ger) {
        const GerProto* proto = catalog_->FindGer(recipe->target_id);
        std::vector<size_t> new_ger_indices;
        for (uint64_t i = 0; i < produced && role->gers.size() < 200; ++i) {
          Ger ger;
          ger.type_id = recipe->target_id;
          ger.star = proto->star;
          role->gers.push_back(ger);
          new_ger_indices.push_back(role->gers.size() - 1);
        }
        repository_->SaveRole(*role);
        PushItemCounts(session, {cost_type_id}, /*pre_push=*/true);
        PushGersNew(session, *role, new_ger_indices, /*pre_push=*/true);
      } else {
        std::vector<RewardEntry> entries;
        entries.push_back(RewardEntry{1, recipe->target_id,
                                      static_cast<uint32_t>(produced)});
        const GrantedRewards granted = GrantRewards(role, entries);
        repository_->SaveRole(*role);
        PushItemCounts(session, {cost_type_id}, /*pre_push=*/true);
        PushItems(session, granted.items, granted.new_items, /*pre_push=*/true);
        if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0 ||
            granted.medal != 0) {
          PushCurrency(session, /*pre_push=*/true);
        }
      }
      status = 0;
      std::printf("[world] homestead compose role=%lld cost=%u x%u -> %s %u\n",
                  static_cast<long long>(role->id), cost_type_id, count,
                  recipe->target_is_ger ? "ger" : "item", recipe->target_id);
    }
  }
  out->WriteU8(status);
  if (status != 0) {
    std::printf("[world] homestead compose refused role=%lld cost=%u x%u status=%u\n",
                static_cast<long long>(role->id), cost_type_id, count, status);
  }
}

void World::OnHomesteadChangeGer(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homestead_change_ger 0x4efa = `u64 gerUID`; 0x4efb = u64 uid. 0 removes the
  // guardian. Invalid uids leave the guard untouched and toast 0x4eec; the reply
  // still carries the current uid so the client's updateMonster path stays in sync.
  uint64_t ger_uid = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU64(&ger_uid)) return;
  uint64_t result = static_cast<uint64_t>(role->homeland_monster_uid);
  const Ger* chosen = ger_uid == 0 ? nullptr : role->FindGer(static_cast<int64_t>(ger_uid));
  if (ger_uid != 0 && chosen == nullptr) {
    SerBuffer toast;
    toast.WriteU8(kHomeErrBadGer);
    QueuePush(session->id, kScHomesteadError, toast.raw());
  } else {
    result = ger_uid;
    if (result != static_cast<uint64_t>(role->homeland_monster_uid)) {
      role->homeland_monster_uid = static_cast<int64_t>(ger_uid);
      role->homeland_dirty = true;
      repository_->SaveRole(*role);
      SerBuffer sync;
      sync.WriteU32(static_cast<uint32_t>(role->id));
      sync.WriteU32(chosen == nullptr ? 0 : chosen->type_id);
      sync.WriteU16(chosen == nullptr ? 0 : chosen->star);
      sync.WriteU32(0);  // skin
      BroadcastHomesteadSync(kScHomesteadSyncGer, sync);
    }
  }
  out->WriteU64(result);
  std::printf("[world] homestead change_ger role=%lld uid=%llu accepted=%d\n",
              static_cast<long long>(role->id), static_cast<unsigned long long>(ger_uid),
              ger_uid == 0 || chosen != nullptr ? 1 : 0);
}

void World::OnHomesteadMating(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homestead_mating 0x4efc = `u32 targetRoleID`; 0x4efd = PM_HomeLandInterface::
  // sc_homestead_mating: u8 self matingTimes, u16 reward count + rows, u32 target
  // roleID, u32 target matingCoolSecond, u8 target matingAdd (disassembly @0x12f0578:
  // ReadU8, skipRepeated, ReadU32, ReadU32, ReadU8). A successful mating sets the
  // target guardian's cooldown + add and increments the actor's matingTimes.
  uint32_t target_id = 0;
  Role* self = RoleOf(session);
  if (self == nullptr || !in->ReadU32(&target_id)) return;
  std::optional<Role> storage;
  Role* target = target_id == static_cast<uint32_t>(self->id)
                     ? self
                     : ResolveHomeRole(static_cast<int64_t>(target_id), &storage);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  uint8_t error = 0;
  const Ger* guardian = nullptr;
  if (target == nullptr) {
    error = kHomeErrUnknownRole;
  } else {
    if (target->homeland_monster_uid != 0) {
      guardian = target->FindGer(target->homeland_monster_uid);
    }
    if (guardian == nullptr) {
      error = kHomeErrNoGuardian;
    } else if (target->homeland_mating_cool_until >= now &&
               target->homeland_mating_cool_until != 0) {
      error = kHomeErrCooling;
    }
  }
  if (error != 0) {
    SerBuffer toast;
    toast.WriteU8(error);
    QueuePush(session->id, kScHomesteadError, toast.raw());
    out->WriteU8(self->homeland_mating_times);
    out->WriteU16(0);
    out->WriteU32(target_id);
    out->WriteU32(target == nullptr ? 0 : target->homeland_mating_cool_until);
    out->WriteU8(target == nullptr ? 0 : target->homeland_mating_add);
    std::printf("[world] homestead mating refused role=%lld target=%u error=%u\n",
                static_cast<long long>(self->id), target_id, error);
    return;
  }
  if (self->homeland_mating_times < 255) ++self->homeland_mating_times;
  self->homeland_dirty = true;
  target->homeland_mating_cool_until = now + kHomeMatingCooldown;
  target->homeland_mating_add = kHomeMatingAddPercent;
  target->homeland_dirty = true;
  repository_->SaveRole(*self);
  if (target != self) repository_->SaveRole(*target);
  SerBuffer sync;
  sync.WriteU32(target_id);
  sync.WriteU32(target->homeland_mating_cool_until);
  BroadcastHomesteadSync(kScHomesteadSyncMatingCool, sync);
  out->WriteU8(self->homeland_mating_times);
  out->WriteU16(0);
  out->WriteU32(target_id);
  out->WriteU32(target->homeland_mating_cool_until);
  out->WriteU8(target->homeland_mating_add);
  std::printf("[world] homestead mating role=%lld target=%u guardian=%u times=%u "
              "cool=%u add=%u\n",
              static_cast<long long>(self->id), target_id, guardian->type_id,
              self->homeland_mating_times, target->homeland_mating_cool_until,
              target->homeland_mating_add);
}

// HomeBoss local tuning (M53 slice 2). The client tables do not expose the
// server's boss HP, fight/buy allowance or reward rows; these values are the
// server's deterministic closed loop and are documented in M53_HOMEBOSS.md.
uint16_t HomeBossEnemyLevel(uint8_t stage) {
  return static_cast<uint16_t>(1 + stage / 3);
}

uint64_t HomeBossTotalHp(const Catalog& catalog, uint8_t stage) {
  return MakeEnemy(catalog, 2010, HomeBossEnemyLevel(stage)).max_hp;
}

struct HomeBossRewardSpec {
  uint32_t coin;
  uint32_t diamond;
  uint32_t badge;
  uint32_t item_count;
};

HomeBossRewardSpec HomeBossRewardForStage(uint8_t stage) {
  return HomeBossRewardSpec{200u + 100u * stage, 20u + 5u * stage,
                            10u + 5u * stage, 2u + stage};
}

uint16_t HomeBossBuyCostAt(uint32_t index) {
  // Three purchase slots, one per maxTimes; price ladder rises per slot.
  return static_cast<uint16_t>(50u + 30u * index);
}

bool EnsureHomeBossDay(Role& role, uint32_t today) {
  if (role.homeboss.day == today) return false;
  role.homeboss.day = today;
  role.homeboss.fight_used = 0;
  role.homeboss.buy_times = 0;
  role.homeboss_dirty = true;
  return true;
}

uint32_t HomeBossRemainingFights(const Role& role) {
  const uint32_t allowance =
      static_cast<uint32_t>(kHomeBossDailyFights) + role.homeboss.buy_times;
  return allowance > role.homeboss.fight_used
             ? allowance - role.homeboss.fight_used
             : 0;
}

void WriteHomeBossRewardInfo(SerBuffer* out, uint8_t stage) {
  const HomeBossRewardSpec reward = HomeBossRewardForStage(stage);
  out->WriteU32(reward.coin);
  out->WriteU32(0);  // role experience
  out->WriteU32(0);  // spirit experience
  out->WriteU32(reward.diamond);
  out->WriteU32(reward.badge);
  out->WriteU16(1);  // one item row
  out->WriteU16(32024);  // 源质晶簇
  out->WriteU16(0);      // level
  out->WriteU8(0);       // rank
  out->WriteU16(static_cast<uint16_t>(reward.item_count));
  out->WriteU16(0);  // spirit rows
}

void WriteHomeBossClosedRow(SerBuffer* out, uint8_t boss_type) {
  for (int i = 0; i < 3; ++i) out->WriteU32(0);  // activ/frome/own
  out->WriteU8(0);  // isRead
  out->WriteU8(0);  // rewardState
  for (int i = 0; i < 5; ++i) out->WriteU32(0);  // PM_RewardInfo scalars
  out->WriteU16(0);  // item rows
  out->WriteU16(0);  // spirit rows
  out->WriteU8(boss_type);
  out->WriteU8(kHomeBossClosedDungeonId);
  out->WriteU64(0);  // totalBlood
  out->WriteU64(0);  // nowBlood
  out->WriteString("");
}

void WriteHomeBossRow(SerBuffer* out, const Catalog& catalog, const Role& owner,
                      uint32_t now, bool friend_view) {
  const Role::HomeBossState& state = owner.homeboss;
  const uint64_t total = HomeBossTotalHp(catalog, state.stage);
  const uint64_t hp = state.hp == 0 || state.hp > total ? total : state.hp;
  const uint64_t now_blood = state.reward_state ? 0 : hp;
  out->WriteU32(static_cast<uint32_t>(now + 86400));  // active window deadline
  out->WriteU32(static_cast<uint32_t>(owner.id));     // home owner role
  out->WriteU32(friend_view ? static_cast<uint32_t>(owner.id) : 0);  // ownRole
  out->WriteU8(state.is_read);
  out->WriteU8(state.reward_state);
  WriteHomeBossRewardInfo(out, state.stage);
  out->WriteU8(static_cast<uint8_t>(state.stage / 5 + 1));  // bossType 1..3
  out->WriteU8(static_cast<uint8_t>(state.stage % 5 + 1));  // dungeonID 1..5
  out->WriteU64(total);
  out->WriteU64(now_blood);
  out->WriteString(owner.name);
}

void WriteHomeBossInfoPair(SerBuffer* out, const Catalog& catalog,
                           const Role* owner, uint32_t now, bool friend_view) {
  if (owner != nullptr) {
    WriteHomeBossRow(out, catalog, *owner, now, friend_view);
  } else {
    WriteHomeBossClosedRow(out, kHomeBossTypeRocket);
  }
  // Second PM_HomeBossData row is always the closed slot with a valid card
  // key (bossType 2 / dungeon 1) so PM_HomeBossImage never gets a null card.
  WriteHomeBossClosedRow(out, kHomeBossTypeFriend);
}

void World::OnHomeBossInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homeboss_info 0x3D55 = `u32 roleID` (own role id or 0 = own home,
  // otherwise the friend's home). 0x3D56 always carries two PM_HomeBossData
  // rows. Row 1 is the live boss of the selected home; row 2 is the closed
  // slot whose valid bossType/dungeonID keeps the client card non-null.
  uint32_t target = 0;
  (void)in->ReadU32(&target);
  Role* self = RoleOf(session);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  if (self == nullptr) {
    WriteHomeBossInfoPair(out, *catalog_, nullptr, now, false);
    return;
  }
  bool friend_view = target != 0 && target != static_cast<uint32_t>(self->id);
  Role* owner = self;
  std::optional<Role> storage;
  if (friend_view) {
    owner = ResolveHomeRole(target, &storage);
    if (owner == nullptr) {
      owner = self;
      friend_view = false;
    }
  } else if (EnsureHomeBossDay(*self, LocalDay(now))) {
    repository_->SaveRole(*self);
  }
  WriteHomeBossInfoPair(out, *catalog_, owner, now, friend_view);
  std::printf("[world] homeboss info role=%lld target=%u owner=%lld stage=%u "
              "hp=%llu reward=%u fight=%u buy=%u friend=%d\n",
              static_cast<long long>(self->id), target,
              owner == nullptr ? 0LL : static_cast<long long>(owner->id),
              owner == nullptr ? 0 : owner->homeboss.stage,
              static_cast<unsigned long long>(owner == nullptr ? 0 : owner->homeboss.hp),
              owner == nullptr ? 0 : owner->homeboss.reward_state,
              owner == nullptr ? 0 : HomeBossRemainingFights(*owner),
              owner == nullptr ? 0 : owner->homeboss.buy_times, friend_view ? 1 : 0);
}

void World::OnHomeBossSelf(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homeboss_self 0x3D5B is empty-bodied. 0x3D5C = u8 fightTimes,
  // u8 buyTimes, u16 maxTimes, then maxTimes x u16 buyCost.
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(0);
    out->WriteU8(0);
    out->WriteU16(0);
    return;
  }
  const uint32_t today = LocalDay(std::time(nullptr));
  if (EnsureHomeBossDay(*role, today)) repository_->SaveRole(*role);
  out->WriteU8(static_cast<uint8_t>(HomeBossRemainingFights(*role)));
  out->WriteU8(role->homeboss.buy_times);
  out->WriteU16(kHomeBossMaxBuyTimes);
  for (uint32_t i = 0; i < kHomeBossMaxBuyTimes; ++i) {
    out->WriteU16(HomeBossBuyCostAt(i));
  }
  std::printf("[world] homeboss self role=%lld fight=%u buy=%u max=%u\n",
              static_cast<long long>(role->id), HomeBossRemainingFights(*role),
              role->homeboss.buy_times, kHomeBossMaxBuyTimes);
}

void World::OnHomeBossAttack(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homeboss_attack 0x3D59 = u32 ownerRoleID + u8 bossNum (1 = active boss).
  // 0x3D5A layout from PM_HomeBossManager::sc_homeboss_attack:
  //   u8 status=1, u16 ignored, structDatas, u16 ignored,
  //   PM_HomeBossData updated row, u16 hasReward (+ PM_RewardInfo if >0).
  uint32_t owner_id = 0;
  uint8_t boss_num = 0;
  Role* role = RoleOf(session);
  if (!in->ReadU32(&owner_id) || !in->ReadU8(&boss_num) || role == nullptr ||
      (owner_id != 0 && owner_id != static_cast<uint32_t>(role->id)) ||
      boss_num != 1) {
    out->WriteU8(kHomeBossInvalid);
    return;
  }
  const uint32_t today = LocalDay(std::time(nullptr));
  EnsureHomeBossDay(*role, today);
  if (role->homeboss.reward_state != 0 || HomeBossRemainingFights(*role) == 0) {
    out->WriteU8(kHomeBossRefused);
    if (role->homeboss_dirty) repository_->SaveRole(*role);
    return;
  }
  const Ger* fielded = FirstFieldedGer(*role);
  const GerProto* proto = fielded == nullptr ? nullptr : catalog_->FindGer(fielded->type_id);
  if (proto == nullptr) {
    out->WriteU8(kHomeBossRefused);
    if (role->homeboss_dirty) repository_->SaveRole(*role);
    return;
  }
  const uint64_t now = static_cast<uint64_t>(std::time(nullptr));
  const uint32_t now_u32 = static_cast<uint32_t>(now);
  const uint8_t stage = role->homeboss.stage;
  const uint16_t enemy_level = HomeBossEnemyLevel(stage);
  const BattleActor player = MakePlayerActor(*catalog_, *role, *proto, fielded->level,
                                             fielded->intelligence_lv);
  const BattleActor boss = MakeEnemy(*catalog_, 2010, enemy_level);
  const BattleTeam player_team = MakePlayerTeam(*catalog_, *role);
  const BattleTeam enemy_team = MakeEnemyTeam(boss);
  const bool team_battle = UseTeamBattle(player_team, enemy_team);
  const uint64_t seed = (static_cast<uint64_t>(role->id) << 32) ^ (++next_ger_id_);
  BattleResult result;
  if (team_battle) {
    result = ResolveTeamBattle(player_team, enemy_team, seed, 0, 0, &skill_catalog_);
  } else {
    result = ResolveBattle(player, boss, seed, 0, 0);
  }
  uint64_t damage_dealt = 0;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor == 0) damage_dealt += entry.damage;
  }
  damage_dealt = std::min<uint64_t>(damage_dealt, boss.max_hp);
  if (damage_dealt == 0) damage_dealt = 1;
  const uint64_t total = HomeBossTotalHp(*catalog_, stage);
  const uint64_t hp_before =
      role->homeboss.hp == 0 || role->homeboss.hp > total ? total : role->homeboss.hp;
  const uint64_t hp_after = hp_before > damage_dealt ? hp_before - damage_dealt : 0;
  role->homeboss.is_read = 1;
  ++role->homeboss.fight_used;
  if (result.win || hp_after == 0) {
    role->homeboss.hp = total;
    role->homeboss.reward_state = 1;
  } else {
    role->homeboss.hp = hp_after;
  }
  role->homeboss_dirty = true;
  role->AddDailyCounter(today, kDailyHomeBossAttack, 1);
  repository_->SaveRole(*role);

  out->WriteU8(kHomeBossOk);
  out->WriteU16(0);
  if (team_battle) {
    WriteTeamStructDatas(out, player_team, enemy_team, result);
  } else {
    WriteStructDatas(out, player, boss, result, damage_dealt, boss.max_hp, result.win);
  }
  out->WriteU16(0);
  WriteHomeBossRow(out, *catalog_, *role, now_u32, false);
  out->WriteU16(0);  // no PM_RewardInfo in the attack reply
  PushTaskChange(session, {kTaskConditionHomeBossAttack}, /*boxes=*/false);
  std::printf("[world] homeboss attack role=%lld stage=%u lv=%u win=%d "
              "damage=%llu reward=%u fight_left=%u task=%u\n",
              static_cast<long long>(role->id), stage, enemy_level,
              result.win ? 1 : 0, static_cast<unsigned long long>(damage_dealt),
              role->homeboss.reward_state, HomeBossRemainingFights(*role),
              role->DailyCounterValue(today, kDailyHomeBossAttack));
}

void World::OnHomeBossBuyTimes(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homeboss_buy_times 0x3D5D = u8 buyCount. 0x3D5E success = {u8 1,
  // u8 newBuyTimes}; failure = {u8 2/3}. The client updates its fight counter
  // by (newBuyTimes - oldBuyTimes), so buy_times is the cumulative purchased
  // count capped by maxTimes.
  uint8_t count = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU8(&count) || count == 0) {
    out->WriteU8(kHomeBossInvalid);
    return;
  }
  const uint32_t today = LocalDay(std::time(nullptr));
  EnsureHomeBossDay(*role, today);
  const uint32_t old_buy = role->homeboss.buy_times;
  if (old_buy + count > kHomeBossMaxBuyTimes) {
    out->WriteU8(kHomeBossRefused);
    return;
  }
  uint32_t cost = 0;
  for (uint32_t i = 0; i < count; ++i) {
    cost += HomeBossBuyCostAt(old_buy + i);
  }
  if (role->diamond < cost) {
    out->WriteU8(kHomeBossRefused);
    return;
  }
  role->diamond -= cost;
  role->homeboss.buy_times = static_cast<uint8_t>(old_buy + count);
  role->homeboss_dirty = true;
  role->AddDailyCounter(today, kDailySpendDiamond, cost);
  repository_->SaveRole(*role);
  out->WriteU8(kHomeBossOk);
  out->WriteU8(role->homeboss.buy_times);
  PushCurrency(session);
  PushTaskChange(session, {kTaskConditionSpendDiamond}, /*boxes=*/false);
  std::printf("[world] homeboss buy role=%lld count=%u buy=%u cost=%u "
              "fight_left=%u diamond=%lld\n",
              static_cast<long long>(role->id), count, role->homeboss.buy_times,
              cost, HomeBossRemainingFights(*role),
              static_cast<long long>(role->diamond));
}

void World::OnHomeBossGetReward(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_homeboss_get_reward 0x3D5F is empty. 0x3D60 = u8 status (1 claimed,
  // 2 nothing to claim, 3 invalid). On success advance stage, persist and push
  // the refreshed two-row info so the box node is replaced by the next boss.
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kHomeBossInvalid);
    return;
  }
  const uint32_t today = LocalDay(std::time(nullptr));
  EnsureHomeBossDay(*role, today);
  if (role->homeboss.reward_state != 1) {
    out->WriteU8(kHomeBossRefused);
    if (role->homeboss_dirty) repository_->SaveRole(*role);
    return;
  }
  const uint8_t stage = role->homeboss.stage;
  const HomeBossRewardSpec reward = HomeBossRewardForStage(stage);
  std::vector<RewardEntry> entries;
  entries.push_back(RewardEntry{1, kGoldItemId, reward.coin});
  entries.push_back(RewardEntry{1, kDiamondItemId, reward.diamond});
  entries.push_back(RewardEntry{1, kBadgeItemId, reward.badge});
  entries.push_back(RewardEntry{1, 32024, reward.item_count});
  const GrantedRewards granted = GrantRewards(role, entries);
  if (stage + 1 >= kHomeBossStages) {
    role->homeboss.stage = 0;
  } else {
    role->homeboss.stage = static_cast<uint8_t>(stage + 1);
  }
  role->homeboss.hp = 0;
  role->homeboss.reward_state = 0;
  role->homeboss.is_read = 0;
  role->homeboss_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(kHomeBossOk);
  PushItems(session, granted.items, granted.new_items);
  PushCurrency(session);
  SerBuffer info;
  WriteHomeBossInfoPair(&info, *catalog_, role, static_cast<uint32_t>(std::time(nullptr)), false);
  QueuePush(session->id, kScHomeBossInfo, info.raw());
  std::printf("[world] homeboss get_reward role=%lld claim_stage=%u next_stage=%u "
              "coin=%u diamond=%u badge=%u item=32024x%u\n",
              static_cast<long long>(role->id), stage, role->homeboss.stage,
              reward.coin, reward.diamond, reward.badge, reward.item_count);
}

Repository::DragonIslandPool* World::DragonIslandAt(uint32_t targ_id) {
  if (!dragon_islands_loaded_) {
    dragon_islands_loaded_ = true;
    for (const Repository::DragonIslandPool& pool : repository_->LoadDragonIslands()) {
      dragon_islands_.emplace(pool.targ_id, pool);
    }
  }
  const uint8_t nature = DragonNatureForTargId(targ_id);
  if (nature == 0) return nullptr;
  // Validate against the canonical id, not the raw nature: an old database may
  // still hold the pre-slice-3 targID 106 row, which is no longer the 大boss key.
  bool known = false;
  for (const DragonIslandProto& island : catalog_->dragon_islands()) {
    if (DragonTargIdForNature(island.enchant) == targ_id) {
      known = true;
      break;
    }
  }
  if (!known) return nullptr;
  // The map only knows islands that somebody already hit; the rest answer with
  // the frame's full HP so the first attack on a fresh island still works.
  const auto found = dragon_islands_.find(targ_id);
  if (found != dragon_islands_.end()) return &found->second;
  Repository::DragonIslandPool fresh;
  fresh.targ_id = targ_id;
  fresh.max_hp = kDragonIslandMaxHp;
  fresh.now_hp = kDragonIslandMaxHp;
  return &dragon_islands_.emplace(targ_id, fresh).first->second;
}

uint32_t World::DragonWarEnd(int64_t now) {
  const uint32_t now_sec = static_cast<uint32_t>(now);
  if (dragon_war_end_ <= now_sec) {
    dragon_war_end_ = now_sec + kDragonWarWindowSeconds;
  }
  return dragon_war_end_;
}

namespace {

// 龙穴的飞机模板来自 xml/item/megaaircraft（PM_DragonManager::
// initAirCraftTemplete 读的也是它），飞机 id 用 Role::DragonState::plane_level。
uint16_t DragonAircraftIdFor(const Catalog& catalog, const Role& role) {
  const uint16_t level = role.dragon.plane_level == 0 ? 1 : role.dragon.plane_level;
  const MegaAircraftProto* craft = catalog.FindMegaAircraft(level);
  return craft == nullptr ? kDragonAircraftId : craft->id;
}

uint16_t DragonAircraftSpeedFor(const Catalog& catalog, const Role& role) {
  const uint16_t level = role.dragon.plane_level == 0 ? 1 : role.dragon.plane_level;
  const MegaAircraftProto* craft = catalog.FindMegaAircraft(level);
  if (craft != nullptr && craft->speed != 0) return craft->speed;
  return kDragonPlaneSpeed;
}

// Map coordinates (design pixels inside PM_LayerDragonMain's 640x1223 layer)
// for the five normal islands plus the 大boss slot 6. The server owns these
// because the client's `setPosition(getPosX(), getPosY())` puts each
// `PM_NodeSmallBossPoint` root at the row's posX/posY; sending (0,0) stacks all
// six nodes in the bottom-left corner and keeps their 前往 buttons off-screen
// (design (-18,-106) relative to the root). The layout keeps each island's
// buttons inside the open map area, away from the HUD panels.
uint16_t DragonIslandPosX(uint32_t targ_id) {
  switch (targ_id) {
    case 1: return 160;
    case 2: return 420;
    case 3: return 540;
    case 4: return 120;
    case 5: return 480;
    case 6: return 320;
    default: return 0;
  }
}

uint16_t DragonIslandPosY(uint32_t targ_id) {
  switch (targ_id) {
    case 1: return 700;
    case 2: return 850;
    case 3: return 860;
    case 4: return 520;
    case 5: return 600;
    case 6: return 1020;
    default: return 0;
  }
}

uint32_t DragonTravelSeconds(uint16_t from_x, uint16_t from_y, uint16_t to_x,
                             uint16_t to_y, uint16_t speed) {
  const double dx = static_cast<double>(to_x) - static_cast<double>(from_x);
  const double dy = static_cast<double>(to_y) - static_cast<double>(from_y);
  const double seconds = std::sqrt(dx * dx + dy * dy) /
                         static_cast<double>(speed == 0 ? kDragonPlaneSpeed : speed);
  const uint32_t rounded = static_cast<uint32_t>(std::ceil(seconds));
  return std::max(kDragonTravelMinSeconds, rounded);
}

}  // namespace

DragonPlaneState& World::DragonPlane(const Role& role) {
  auto it = dragon_planes_.find(role.id);
  if (it == dragon_planes_.end()) {
    it = dragon_planes_.emplace(role.id, DragonPlaneState{}).first;
  }
  return it->second;
}

bool World::DragonArriveIfDue(Role* role, uint32_t now) {
  if (role == nullptr) return false;
  const auto it = dragon_planes_.find(role->id);
  if (it == dragon_planes_.end()) return false;
  DragonPlaneState& plane = it->second;
  if (plane.target == 0 || plane.arrive_at == 0 || now < plane.arrive_at) return false;
  plane.x = DragonIslandPosX(plane.target);
  plane.y = DragonIslandPosY(plane.target);
  plane.arrive_at = 0;
  plane.start_sec = now;
  std::printf("[world] dragon plane arrive role=%lld island=%u at=(%u,%u)\n",
              static_cast<long long>(role->id), plane.target, plane.x, plane.y);
  return true;
}

// One full PM_Carlos_Player row (sc_carlos_relic_war_base_info aircraft list,
// sc_carlos_relic_war_update 0x3a13 and sc_carlos_relic_update 0x3a2f):
//   u32 roleID, u32 serverID, u16 startX/10, u16 startY/10, u16 endX/10,
//   u16 endY/10, u8 fly, u8 type, u8 targetID, u8 blood, u32 rebornSec,
//   string name, u32 startSec, u128 power, u16 level, u16 speed/10,
//   u16 n + n x {u32, u32}.
// A flight is start -> end over distance / speed counted from startSec; while
// idle start == end. The last u16 is the per-player attribute map count, read by
// PM_Carlos_Player::update/updatePart even when it is zero.
void World::WriteDragonPlaneRow(SerBuffer* out, Role& role, uint32_t now) {
  (void)DragonArriveIfDue(&role, now);
  const DragonPlaneState& plane = DragonPlane(role);
  const uint16_t end_x = plane.target == 0 ? plane.x : DragonIslandPosX(plane.target);
  const uint16_t end_y = plane.target == 0 ? plane.y : DragonIslandPosY(plane.target);
  const uint32_t start_sec = plane.target != 0 ? plane.start_sec : 0;
  const uint16_t speed = DragonAircraftSpeedFor(*catalog_, role);
  out->WriteU32(static_cast<uint32_t>(role.id));
  out->WriteU32(kDragonZone);
  out->WriteU16(static_cast<uint16_t>(plane.x * 10));
  out->WriteU16(static_cast<uint16_t>(plane.y * 10));
  out->WriteU16(static_cast<uint16_t>(end_x * 10));
  out->WriteU16(static_cast<uint16_t>(end_y * 10));
  out->WriteU8(static_cast<uint8_t>(DragonAircraftIdFor(*catalog_, role)));
  out->WriteU8(kDragonPlayerType);
  out->WriteU8(plane.target);
  out->WriteU8(kDragonPlaneBlood);
  out->WriteU32(0);  // rebornSec
  out->WriteString(role.name);
  out->WriteU32(start_sec);
  out->WriteU64(0);  // power, high half
  out->WriteU64(FightPowerOf(*catalog_, role));
  out->WriteU16(role.level);
  out->WriteU16(static_cast<uint16_t>(speed * 10));
  out->WriteU16(0);  // attribute map count
}

// 0x3a13 sc_carlos_relic_war_update: u16 n + n x {u32 roleID, u32 serverID,
// <PM_Carlos_Player::updatePart>}, then u16 attack and u16 damage. The aircraft
// row is always the caller's own plane, so the layer's upDatePlane() loop has the
// sprite it already knows about.
void World::PushDragonWarUpdate(SessionState* session, Role& role) {
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  SerBuffer body;
  body.WriteU16(1);  // aircraft: me
  WriteDragonPlaneRow(&body, role, now);
  body.WriteU16(role.dragon.attack);
  body.WriteU16(static_cast<uint16_t>(std::min<uint32_t>(role.dragon.damage, 0xFFFF)));
  QueuePush(session->id, kScDragonWarUpdate, body.raw());
}

// 0x3a2f sc_carlos_relic_update: u16 n + n x aircraft, u16 n + n x island
// (`u32 targID` + the 25-byte updatePart), u32 bigBossEndTime, u16 attack,
// u16 damage. The aircraft list carries the caller's own plane (a move / stop
// changes only that row); the island list has the one row an attack or a move
// touched, or zero rows for a stop. Sending it to every logged-in session is what
// makes the shared pool shared: 0x3a19 only answers the attacker and 0x3a13 only
// refreshes their own counters.
void World::PushDragonUpdate(const SessionState& session, Role& role, uint32_t targ_id,
                             const Repository::DragonIslandPool* island,
                             uint32_t big_boss_end) {
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const uint32_t today = LocalDay(static_cast<int64_t>(now));
  const Role::DragonState& state = role.DragonToday(today);
  SerBuffer body;
  body.WriteU16(1);  // aircraft: me, so the layer calls upDatePlane()
  WriteDragonPlaneRow(&body, role, now);
  if (island != nullptr) {
    const uint8_t nature = DragonNatureForTargId(targ_id);
    body.WriteU16(1);  // one island row
    body.WriteU32(targ_id);
    WriteDragonIslandPart(&body,
                          island->now_hp == 0 ? kDragonIslandStateDead
                                              : kDragonIslandStateActive,
                          nature, island->max_hp, island->now_hp,
                          static_cast<uint16_t>(DragonIslandPosX(targ_id) * 10),
                          static_cast<uint16_t>(DragonIslandPosY(targ_id) * 10));
  } else {
    body.WriteU16(0);  // stop changes only the aircraft row
  }
  body.WriteU32(big_boss_end);  // +0x184, read by ticktime / onResetWnd
  body.WriteU16(state.attack);
  body.WriteU16(static_cast<uint16_t>(std::min<uint32_t>(state.damage, 0xFFFF)));
  QueuePush(session.id, kScDragonUpdate, body.raw());
}

void World::BroadcastDragonIslandUpdate(uint32_t targ_id,
                                        const Repository::DragonIslandPool& island,
                                        uint32_t big_boss_end) {
  for (const auto& [session_id, other] : sessions_) {
    (void)session_id;
    if (other.role_id == 0) continue;
    const auto role_it = roles_.find(other.role_id);
    if (role_it == roles_.end()) continue;
    PushDragonUpdate(other, *role_it->second, targ_id, &island, big_boss_end);
  }
}

void World::OnDragonSign(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_sign 0x3a0d carries one u8: the island slot the player picked
  // on the 报名 page (PM_LayerUnionPlaneSign::goDragonSign @0x159xxxx sends
  // `selected + 1`, so it is 1-based). Only the five normal slots exist, so 1..5.
  uint8_t slot = 0;
  (void)in->ReadU8(&slot);
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kDragonSignAlready);
    return;
  }
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  Role::DragonState& state = role->DragonToday(today);
  const bool known = slot >= 1 && slot <= kDragonNormalIslandSlots;
  // sc_carlos_relic_sign reads a single status byte; 1 is the only one that runs
  // setIsSign(1) and pops 报名成功 (50000110). 2 (20000390) and 3 (50000119) print
  // their own text, which is what "已经报过名" and "没有这个岛" need.
  if (!known) {
    out->WriteU8(kDragonSignBadSlot);
    std::printf("[world] dragon sign role=%lld slot=%u rejected=bad_slot\n",
                static_cast<long long>(role->id), slot);
    return;
  }
  if (state.sign != 0) {
    out->WriteU8(kDragonSignAlready);
    std::printf("[world] dragon sign role=%lld slot=%u rejected=already\n",
                static_cast<long long>(role->id), slot);
    return;
  }
  state.sign = 1;
  role->AddDailyCounter(today, kDailyDragonRelicJoin, 1);
  role->dragon_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(kDragonSignOk);
  PushTaskChange(session, {kTaskConditionDragonRelicJoin}, /*boxes=*/false);
  std::printf("[world] dragon sign role=%lld slot=%u\n", static_cast<long long>(role->id),
              slot);
}

void World::OnDragonUnrequest(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_relic_unrequest 0x3a21 has no body
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(0);
    return;
  }
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  Role::DragonState& state = role->DragonToday(today);
  const bool was_signed = state.sign != 0;
  state.sign = 0;
  role->dragon_dirty = true;
  repository_->SaveRole(*role);
  // sc_carlos_relic_unrequest (0x3a22) reads one u8 and clears isSign for 0 and 1
  // alike; 1 is the "已取消" branch, 0 is the silent one.
  out->WriteU8(was_signed ? 1 : 0);
  std::printf("[world] dragon unrequest role=%lld was_signed=%d\n",
              static_cast<long long>(role->id), was_signed ? 1 : 0);
}

void World::OnDragonBuy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_relic_buy 0x3a1f has no body
  // sc_carlos_relic_buy @0x1368060 reads
  //   u8 status (0 = paid out, 1 = 20000408, anything else = 20000409)
  //   u16 (read and thrown away)
  //   u16 buyLeft   (+0x1ac, via setBuyLeft) -- the frame's own value wins
  //   u32 buyNeedGold (+0x1a8)
  // so the reply must echo the *new* ladder state whether or not it paid out, or
  // the panel's `剩余 N 次` line goes stale until the page is reopened.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kDragonBuyNoGold);
    out->WriteU16(0);
    out->WriteU16(0);
    out->WriteU32(kDragonBuyGold);
    return;
  }
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  Role::DragonState& state = role->DragonToday(today);
  uint8_t status = kDragonBuyOk;
  if (state.bought >= kDragonBuyMax) {
    status = kDragonBuyMaxed;
  } else if (role->gold < static_cast<int64_t>(kDragonBuyGold)) {
    status = kDragonBuyNoGold;
  } else {
    role->gold -= static_cast<int64_t>(kDragonBuyGold);
    ++state.bought;
    // One bought refill is one more challenge today: the panel's badge is
    // `kDragonBattlesPerDay - battles_used`, so the counter has to come back down
    // rather than a separate "bought battles" pool that nothing reads.
    if (state.battles_used > 0) --state.battles_used;
    role->dragon_dirty = true;
    repository_->SaveRole(*role);
    PushCurrency(session);
  }
  const uint32_t buy_left = state.bought >= kDragonBuyMax
                                ? 0
                                : static_cast<uint32_t>(kDragonBuyMax - state.bought);
  out->WriteU8(status);
  out->WriteU16(state.battles_used >= kDragonBattlesPerDay
                    ? 0
                    : static_cast<uint16_t>(kDragonBattlesPerDay - state.battles_used));
  out->WriteU16(static_cast<uint16_t>(buy_left));
  out->WriteU32(kDragonBuyGold);
  std::printf("[world] dragon buy role=%lld status=%u bought=%u/%u battles=%u/%u gold=%lld\n",
              static_cast<long long>(role->id), status, state.bought, kDragonBuyMax,
              state.battles_used, kDragonBattlesPerDay, static_cast<long long>(role->gold));
}

void World::OnDragonOpenBox(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_open_reward_box 0x3a1c carries one u8: the box row index
  // PM_LayerDragonReward::onRewardClick0..2 sends (0-based, 0..2).
  uint8_t index = 0;
  (void)in->ReadU8(&index);
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kDragonBoxBad);
    return;
  }
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  Role::DragonState& state = role->DragonToday(today);
  const auto& boxes = catalog_->dragon_boxes();
  const size_t slots = std::min<size_t>(kDragonBoxSlots, boxes.size());
  const uint8_t bit = index < 8 ? static_cast<uint8_t>(1u << index) : 0;
  const uint32_t price = index < std::size(kDragonBoxGold) ? kDragonBoxGold[index] : 0;
  // sc_carlos_relic_open_reward_box (0x3a1d, parsed by
  // PM_LayerDragonReward::onServerMsgRecv @0x1590408) reads
  //   u8 status (1 = the reward list follows)
  //   u16 n, n x <p_reward>
  // and does nothing at all for any other status, so a refusal only has to be
  // "not 1". The 徽章 row is written as item 20006: that id makes the client pop
  // its 获得详情 window (the `0x4e26` branch), which is the only feedback the box
  // gets on screen.
  if (index >= slots || bit == 0 || (state.box_opened & bit) != 0 ||
      role->gold < static_cast<int64_t>(price)) {
    out->WriteU8(kDragonBoxBad);
    std::printf("[world] dragon box role=%lld index=%u rejected (opened=0x%02x gold=%lld)\n",
                static_cast<long long>(role->id), index, state.box_opened,
                static_cast<long long>(role->gold));
    return;
  }
  const uint32_t quality = boxes[index].quality == 0 ? 1 : boxes[index].quality;
  const uint32_t coin = quality * kDragonBoxGoldPerQuality;
  const uint32_t diamond = quality * kDragonBoxDiamondPerQuality;
  const uint32_t badge = quality * kDragonBoxBadgePerQuality;
  role->gold -= static_cast<int64_t>(price);
  role->gold += static_cast<int64_t>(coin);
  role->diamond += static_cast<int64_t>(diamond);
  role->badge += static_cast<int64_t>(badge);
  state.box_opened = static_cast<uint8_t>(state.box_opened | bit);
  role->dragon_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(kDragonBoxOk);
  out->WriteU16(1);  // one p_reward block for the whole box
  WriteRewardInfo(out, coin, 0, 0, diamond, 0, {{kBadgeItemId, badge}});
  PushCurrency(session);
  std::printf("[world] dragon box role=%lld index=%u quality=%u coin=%u diamond=%u "
              "badge=%u opened=0x%02x\n",
              static_cast<long long>(role->id), index, quality, coin, diamond, badge,
              state.box_opened);
}

void World::OnDragonActive(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_active 0x3a1a carries one u32 targID; sc_carlos_relic_active
  // @0x136c020 reads `u8 status` and, only for 1, that u32 plus the same 25-byte
  // island part the attack reply uses. This server has no plane movement, so
  // "active" changes nothing: it just echoes the row the map already has, which
  // is what the client's onActivateClick -> cs -> fight flow expects.
  uint32_t targ_id = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU32(&targ_id)) {
    out->WriteU8(2);
    return;
  }
  Repository::DragonIslandPool* island = DragonIslandAt(targ_id);
  if (island == nullptr) {
    out->WriteU8(2);
    std::printf("[world] dragon active role=%lld target=%u rejected=no_island\n",
                static_cast<long long>(role->id), targ_id);
    return;
  }
  const uint8_t nature = DragonNatureForTargId(targ_id);
  out->WriteU8(1);
  out->WriteU32(targ_id);
  WriteDragonIslandPart(
      out, island->now_hp == 0 ? kDragonIslandStateDead : kDragonIslandStateActive,
      nature, island->max_hp, island->now_hp,
      static_cast<uint16_t>(DragonIslandPosX(targ_id) * 10),
      static_cast<uint16_t>(DragonIslandPosY(targ_id) * 10));
  std::printf("[world] dragon active role=%lld target=%u hp=%llu/%llu\n",
              static_cast<long long>(role->id), targ_id,
              static_cast<unsigned long long>(island->now_hp),
              static_cast<unsigned long long>(island->max_hp));
}

void World::OnDragonMove(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_mov 0x3a14 = one u32 targID from
  // PM_NodeSmallBossPoint/BigBossPoint::onGoClick. sc_carlos_relic_mov 0x3a15 is
  // read by PM_LayerDragonMain::onServerMsgRecv: status 2 shows 50000108
  // (不可前往) and any other value is silent, so a refusal has to be 2.
  uint32_t targ_id = 0;
  if (!in->ReadU32(&targ_id)) targ_id = 0;
  Role* role = RoleOf(session);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  uint8_t status = kDragonMoveRefused;
  uint32_t travel = 0;
  if (role != nullptr) {
    const uint32_t today = LocalDay(static_cast<int64_t>(now));
    Role::DragonState& state = role->DragonToday(today);
    Repository::DragonIslandPool* island = DragonIslandAt(targ_id);
    if (state.sign != 0 && island != nullptr) {
      (void)DragonArriveIfDue(role, now);
      DragonPlaneState& plane = DragonPlane(*role);
      const uint16_t end_x = DragonIslandPosX(targ_id);
      const uint16_t end_y = DragonIslandPosY(targ_id);
      travel = DragonTravelSeconds(plane.x, plane.y, end_x, end_y,
                                   DragonAircraftSpeedFor(*catalog_, *role));
      plane.target = static_cast<uint8_t>(targ_id);
      plane.start_sec = now;
      plane.arrive_at = now + travel;
      status = kDragonMoveOk;
      PushDragonUpdate(*session, *role, targ_id, island,
                       DragonWarEnd(static_cast<int64_t>(now)));
    }
  }
  out->WriteU8(status);
  std::printf("[world] dragon move role=%lld target=%u status=%u travel=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), targ_id, status,
              travel);
}

void World::OnDragonMoveStop(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_mov_stop 0x3a16 (empty) from
  // PM_NodeDragonAirCraft::onStopClick; sc_carlos_relic_mov_stop 0x3a17 is a stub
  // that reads nothing, so the reply is empty and the state change rides 0x3a2f.
  (void)in;
  (void)out;
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const auto it = dragon_planes_.find(role->id);
  if (it != dragon_planes_.end()) {
    DragonPlaneState& plane = it->second;
    if (plane.target != 0 && plane.arrive_at != 0) {
      // Stop where the client sprite currently is instead of snapping back to
      // the flight origin, so a stop matches what the player sees.
      const double end_x = DragonIslandPosX(plane.target);
      const double end_y = DragonIslandPosY(plane.target);
      const uint32_t total = plane.arrive_at > plane.start_sec
                                 ? plane.arrive_at - plane.start_sec
                                 : 0;
      const uint32_t elapsed = now > plane.start_sec ? now - plane.start_sec : 0;
      if (total == 0 || elapsed >= total) {
        plane.x = static_cast<uint16_t>(end_x);
        plane.y = static_cast<uint16_t>(end_y);
      } else {
        plane.x = static_cast<uint16_t>(
            static_cast<double>(plane.x) +
            (end_x - static_cast<double>(plane.x)) *
                (static_cast<double>(elapsed) / static_cast<double>(total)));
        plane.y = static_cast<uint16_t>(
            static_cast<double>(plane.y) +
            (end_y - static_cast<double>(plane.y)) *
                (static_cast<double>(elapsed) / static_cast<double>(total)));
      }
    }
    plane.target = 0;
    plane.arrive_at = 0;
    plane.start_sec = 0;
  }
  PushDragonUpdate(*session, *role, 0, nullptr,
                   DragonWarEnd(static_cast<int64_t>(now)));
  const DragonPlaneState& plane = DragonPlane(*role);
  std::printf("[world] dragon move stop role=%lld at=(%u,%u)\n",
              static_cast<long long>(role->id), plane.x, plane.y);
}

void World::OnDragonTalk(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_talk 0x2b writes one string through SerBuffer::Write, which
  // prepends a u16 byte length. sc_carlos_relic_talk 0x2e carries a single
  // PM_Carlos_Talk row: u32 roleID, string name, string text, u8 ext.
  std::string text;
  if (!in->ReadString(&text)) text.clear();
  if (text.size() > kDragonChatMaxBytes) text.resize(kDragonChatMaxBytes);
  Role* role = RoleOf(session);
  KarosChatLine line;
  if (role != nullptr) {
    line.role_id = static_cast<uint32_t>(role->id);
    line.name = role->name;
  }
  line.text = std::move(text);
  line.ext = 0;
  if (role != nullptr) {
    dragon_chat_.push_back(line);
    while (dragon_chat_.size() > kDragonChatMaxLines) dragon_chat_.pop_front();
  }
  auto write_line = [](SerBuffer* buf, const KarosChatLine& row) {
    buf->WriteU32(row.role_id);
    buf->WriteString(row.name);
    buf->WriteString(row.text);
    buf->WriteU8(row.ext);
  };
  write_line(out, line);
  if (role != nullptr && !line.text.empty()) {
    SerBuffer body;
    write_line(&body, line);
    for (const auto& [other_id, other] : sessions_) {
      if (other_id == session->id || !other.LoggedIn()) continue;
      QueuePush(other_id, kScDragonTalk, body.raw());
    }
  }
  std::printf("[world] dragon talk role=%lld len=%zu rows=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              line.text.size(), dragon_chat_.size());
}

void World::OnDragonGetTalk(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_relic_get_talk 0x2c has no body
  Role* role = RoleOf(session);
  out->WriteU16(static_cast<uint16_t>(dragon_chat_.size()));
  for (const KarosChatLine& line : dragon_chat_) {
    out->WriteU32(line.role_id);
    out->WriteString(line.name);
    out->WriteString(line.text);
    out->WriteU8(line.ext);
  }
  std::printf("[world] dragon get talk role=%lld rows=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              dragon_chat_.size());
}

namespace {

// PM_FamilyMember::create's power column and PM_FamilyInfo::update's guild total
// both read a u128, and the client prints it as the member's 战斗力. The role
// snapshot computes the same number as attack * 2 + maxHp of the front spirit
// (WriteGerSnapshot), so an offline member's stored snapshot and a live one agree.
uint64_t FightPowerOf(const Catalog& catalog, const Role& role) {
  const Ger* ger = FirstFieldedGer(role);
  if (ger == nullptr) return 0;
  const GerProto* proto = catalog.FindGer(ger->type_id);
  if (proto == nullptr) return 0;
  const BattleActor actor = MakePlayerActor(catalog, role, *proto, ger->level,
                                            ger->intelligence_lv);
  return actor.attack * 2 + actor.max_hp;
}

}  // namespace

void World::LoadGuildsIfNeeded() {
  if (guilds_loaded_) return;
  guilds_loaded_ = true;
  for (Guild& guild : repository_->LoadGuilds()) {
    for (const GuildMember& member : guild.members) {
      guild_of_role_[member.role_id] = guild.id;
    }
    std::printf("[world] guild id=%lld name=%s members=%zu\n", static_cast<long long>(guild.id),
                guild.name.c_str(), guild.members.size());
    guilds_.emplace(guild.id, std::move(guild));
  }
}

Guild* World::GuildById(int64_t guild_id) {
  LoadGuildsIfNeeded();
  const auto it = guilds_.find(guild_id);
  return it == guilds_.end() ? nullptr : &it->second;
}

Guild* World::GuildOf(const Role& role) {
  LoadGuildsIfNeeded();
  // The reverse index is the truth, not Role::guild_id: a role that left (or was
  // kicked) keeps a stale id until its next load, and the info frame must not lie.
  const auto it = guild_of_role_.find(role.id);
  if (it == guild_of_role_.end()) return nullptr;
  return GuildById(it->second);
}

Guild* World::GuildByName(const std::string& name) {
  LoadGuildsIfNeeded();
  for (auto& [id, guild] : guilds_) {
    (void)id;
    if (guild.name == name) return &guild;
  }
  return nullptr;
}

bool World::JoinGuild(Guild& guild, Role& role, uint8_t title) {
  GuildMember member;
  member.role_id = role.id;
  member.name = role.name;
  member.level = role.level;
  member.fight_power = FightPowerOf(*catalog_, role);
  member.title = title;
  member.join_time = static_cast<uint32_t>(std::time(nullptr));
  guild.members.push_back(member);
  if (!repository_->SaveGuildMember(member, guild.id)) {
    guild.members.pop_back();
    return false;
  }
  role.guild_id = guild.id;
  guild_of_role_[role.id] = guild.id;
  return true;
}

void World::WriteGuildMemberRow(const Guild& guild, const GuildMember& member, SerBuffer* out) {
  (void)guild;
  // PM_FamilyMember::create @0x1f8e424, field for field:
  //   u32 roleID, string name, u32 contribution, u32 leftContributionTime,
  //   u32 userGoldTime, u8 title, u8 isMale, u8 online, u16 roleLevel,
  //   u128 fightPower, u8 familyTitle, u32 joinTime, u32 weakContribution,
  //   u8 warShipTime, u32 headID, u32 offlineTime
  out->WriteU32(static_cast<uint32_t>(member.role_id));
  out->WriteString(member.name);
  out->WriteU32(member.contribution);  // +0x24
  out->WriteU32(0);                    // +0x28 leftContributionTime
  out->WriteU32(0);                    // +0x2c userGoldTime
  out->WriteU8(0);                     // +0x30 title (官职, none on this server)
  out->WriteU8(member.is_male ? 1 : 0);
  // `online` drives the green dot. A loaded role is "online" even after its
  // socket went away (roles_ keeps it), so ask the sessions instead.
  bool online = false;
  for (const auto& [session_id, session] : sessions_) {
    (void)session_id;
    if (session.role_id == member.role_id) online = true;
  }
  out->WriteU8(online ? 1 : 0);
  out->WriteU16(member.level);
  out->WriteU64(0);                              // fightPower high
  out->WriteU64(member.fight_power);             // fightPower low
  out->WriteU8(member.title);                    // +0x48 familyTitle (1 = 会长)
  out->WriteU32(member.join_time);               // +0x4c
  out->WriteU32(0);                              // +0x50 weakContribution
  out->WriteU8(0);                               // +0x60 warShipTime
  out->WriteU32(member.head_id);                 // +0x54
  out->WriteU32(0);                              // +0x58 offlineTime
}

void World::WriteFamilyInfo(const Guild* guild, SerBuffer* out) {
  // PM_FamilyInfo::update @0x1f9575c. The noUnion byte in front is the caller's:
  // sc_family_get_info reads it itself, while sc_family_create / sc_family_leacve
  // start straight at the familyID.
  if (guild == nullptr) {
    out->WriteU32(0);    // familyID
    out->WriteString("");  // name
    out->WriteU16(0);    // level
    out->WriteU32(0);    // createRoleID
    out->WriteString("");  // createRoleName
    out->WriteU32(0);    // ownerRoleID
    out->WriteString("");  // ownerRoleName
    out->WriteU16(0);    // curNum
    out->WriteU32(0);    // activePoints
    out->WriteString("");  // notice
    out->WriteU16(0);    // member count
    out->WriteU32(0);    // rank
    out->WriteU32(0);    // createTime
    out->WriteU32(0);    // familyScore
    out->WriteU32(0);    // worldRank
    out->WriteString("");  // slogan
    out->WriteU64(0);    // fightPower high
    out->WriteU64(0);    // fightPower low
    out->WriteU32(0);    // crossRank
    out->WriteString("");  // crossName
    return;
  }
  uint64_t power = 0;
  for (const GuildMember& member : guild->members) {
    // Refresh the caller's own row from the live role: level/power change every
    // fight, and the stored snapshot only moves when the member joins.
    const auto role_it = roles_.find(member.role_id);
    power += role_it == roles_.end() ? member.fight_power
                                     : FightPowerOf(*catalog_, *role_it->second);
  }
  out->WriteU32(static_cast<uint32_t>(guild->id));
  out->WriteString(guild->name);
  out->WriteU16(guild->level);
  out->WriteU32(static_cast<uint32_t>(guild->create_role_id));
  out->WriteString(guild->create_name);
  out->WriteU32(static_cast<uint32_t>(guild->owner_role_id));
  out->WriteString(guild->owner_name);
  out->WriteU16(static_cast<uint16_t>(guild->members.size()));
  out->WriteU32(guild->active_points);
  out->WriteString(guild->notice);
  out->WriteU16(static_cast<uint16_t>(guild->members.size()));
  for (const GuildMember& member : guild->members) {
    WriteGuildMemberRow(*guild, member, out);
  }
  out->WriteU32(0);  // +0x9c rank: this server keeps no guild ladder
  out->WriteU32(guild->create_time);
  out->WriteU32(guild->score);
  out->WriteU32(0);  // +0xa8 worldRank
  out->WriteString(guild->slogan);
  out->WriteU64(0);   // +0xb0 fightPower, high limb first
  out->WriteU64(power);
  out->WriteU32(0);  // +0xb8 crossRank
  out->WriteString("");  // +0x40 crossName
}

void World::WriteGuildSummaryRow(const Guild& guild, bool is_request, SerBuffer* out) {
  // PM_FamilySummary::create @0x1f9651c's SerBuffer branch:
  //   u32 familyID, string name, string ownerName, u16 curNum, u16 level,
  //   u32 rank, string notice, u8 isRequest, u32 ownerRoleID, u32 worldRank,
  //   string slogan, u128 fightPower, u32 score, u32 crossRank, u16 serverID
  uint64_t power = 0;
  for (const GuildMember& member : guild.members) {
    const auto role_it = roles_.find(member.role_id);
    power += role_it == roles_.end() ? member.fight_power
                                     : FightPowerOf(*catalog_, *role_it->second);
  }
  out->WriteU32(static_cast<uint32_t>(guild.id));
  out->WriteString(guild.name);
  out->WriteString(guild.owner_name);
  out->WriteU16(static_cast<uint16_t>(guild.members.size()));
  out->WriteU16(guild.level);
  out->WriteU32(0);  // +0x40 rank
  out->WriteString(guild.notice);
  out->WriteU8(is_request ? 1 : 0);
  out->WriteU32(static_cast<uint32_t>(guild.owner_role_id));
  out->WriteU32(0);  // +0x4c worldRank
  out->WriteString(guild.slogan);
  out->WriteU64(0);   // +0x50 fightPower, high limb first
  out->WriteU64(power);
  out->WriteU32(guild.score);
  out->WriteU32(0);  // +0x64 crossRank
  out->WriteU16(1);  // +0x68 serverID (one zone, like kDragonZone)
}

void World::OnFamilyInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // PM_FamilyInfo::update @0x1f9575c reads the whole family row even when the
  // first byte says "no union", so a short zero stub shifts every following
  // field. The first byte is the wire's `noUnion` flag: 1 makes
  // TK_UnionManager::sc_family_get_info call setIsHasUnion(0) and start the
  // create/list flow, 0 selects the in-guild branch (member power, worship
  // limits, worship info).
  Role* role = RoleOf(session);
  const Guild* guild = role == nullptr ? nullptr : GuildOf(*role);
  out->WriteU8(guild == nullptr ? 1 : 0);
  WriteFamilyInfo(guild, out);
  out->WriteU32(0);  // TK_UnionManager::m_lastRequestID (+0xdc)
  if (guild == nullptr) {
    std::printf("[world] family info: no union role=%lld\n",
                static_cast<long long>(role == nullptr ? 0 : role->id));
  } else {
    std::printf("[world] family info role=%lld guild=%lld name=%s members=%zu out=%zuB\n",
                static_cast<long long>(role->id), static_cast<long long>(guild->id),
                guild->name.c_str(), guild->members.size(), out->size());
  }
}

void World::OnFamilyRequestList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_family_request_list 0x340f has no body.
  // sc_family_request_list @0x1f90704 reads u8 status; only status 0 continues
  // with u16 count + count x PM_FamilyReuest. Applications auto-approve on this
  // server, so there is never a pending row: always answer 0/0.
  Role* role = RoleOf(session);
  out->WriteU8(0);
  out->WriteU16(0);
  std::printf("[world] family request_list role=%lld status=0 count=0\n",
              static_cast<long long>(role == nullptr ? 0 : role->id));
}

void World::OnFamilyGetMemberPower(SessionState* session, SerBuffer* in,
                                   SerBuffer* out) {
  (void)in;  // cs_family_get_member_power 0x3426 has no body.
  // sc_family_get_member_power @0x1f91668 reads u16 count + count x u8 code.
  // Codes 1..7 are 加人/审核申请, 踢人, 转让会长, 改职位, 公会战, 解散,
  // 改公告/宣言. The owner gets all seven; a title-2 vice owner gets 踢人 and
  // 改职位; a plain member (or a role with no guild) gets an empty list.
  Role* role = RoleOf(session);
  const Guild* guild = role == nullptr ? nullptr : GuildOf(*role);
  std::vector<uint8_t> codes;
  if (role != nullptr && guild != nullptr) {
    const GuildMember* self = nullptr;
    for (const GuildMember& member : guild->members) {
      if (member.role_id == role->id) {
        self = &member;
        break;
      }
    }
    const bool is_owner =
        guild->owner_role_id == role->id ||
        (self != nullptr && self->title == kGuildTitleOwner);
    if (is_owner) {
      codes = {1, 2, 3, 4, 5, 6, 7};
    } else if (self != nullptr && self->title == 2) {
      codes = {2, 4};
    }
  }
  out->WriteU16(static_cast<uint16_t>(codes.size()));
  for (uint8_t code : codes) out->WriteU8(code);
  std::printf("[world] family member_power role=%lld guild=%lld count=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              static_cast<long long>(guild == nullptr ? 0 : guild->id),
              codes.size());
}

void World::OnFamilyImpeachList(SessionState* session, SerBuffer* in,
                                SerBuffer* out) {
  (void)in;  // cs_family_impeach_list 0x344c has no body.
  // sc_family_impeach_list @0x1f928d4 reads u8 allowed; only allowed == 1
  // continues with u16 count + count x u32 roleID. No guild answers 0 alone;
  // with a guild the client (TK_NodeUnionMember::setMemberData) queries its own
  // roleID through queryCanImpeach to decide whether the 弹劾 button appears,
  // so the list carries every non-owner member's roleID.
  Role* role = RoleOf(session);
  const Guild* guild = role == nullptr ? nullptr : GuildOf(*role);
  if (guild == nullptr) {
    out->WriteU8(0);
    std::printf("[world] family impeach_list role=%lld no-guild allowed=0 rows=0\n",
                static_cast<long long>(role == nullptr ? 0 : role->id));
    return;
  }
  std::vector<uint32_t> role_ids;
  for (const GuildMember& member : guild->members) {
    if (member.role_id == guild->owner_role_id) continue;
    if (member.title == kGuildTitleOwner) continue;
    role_ids.push_back(static_cast<uint32_t>(member.role_id));
  }
  out->WriteU8(1);
  out->WriteU16(static_cast<uint16_t>(role_ids.size()));
  for (uint32_t role_id : role_ids) out->WriteU32(role_id);
  std::printf("[world] family impeach_list role=%lld guild=%lld allowed=1 rows=%zu\n",
              static_cast<long long>(role->id),
              static_cast<long long>(guild->id), role_ids.size());
}

void World::OnFamilyGetLogList(SessionState* session, SerBuffer* in,
                               SerBuffer* out) {
  (void)in;
  (void)out;
  // cs_family_get_log_list 0x3412 has no body and sc_family_get_log_list
  // @0x1f90964 is an empty reader (returns 1 without consuming a byte), so a
  // valid reply is the bare 0x3413 frame.
  Role* role = RoleOf(session);
  const Guild* guild = role == nullptr ? nullptr : GuildOf(*role);
  std::printf("[world] family get_log_list role=%lld guild=%lld rows=0\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              static_cast<long long>(guild == nullptr ? 0 : guild->id));
}

void World::OnFamilySearchByName(SessionState* session, SerBuffer* in,
                                 SerBuffer* out) {
  // cs_family_search_by_family_name 0x341b writes the C string raw (strlen +
  // SerBuffer::Write, no u16 length prefix). sc_family_search_by_family_name
  // @0x1f96e34 consumes u8 status; status 1 continues with u16 count + count x
  // PM_FamilySummary::create. A non-1 status selects an error text.
  std::string keyword;
  const auto raw = in->data();
  keyword.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
  while (!keyword.empty() && keyword.back() == '\0') keyword.pop_back();
  Role* role = RoleOf(session);
  LoadGuildsIfNeeded();
  if (keyword.empty()) {
    out->WriteU8(2);
    std::printf("[world] family search_by_name role=%lld empty=1\n",
                static_cast<long long>(role == nullptr ? 0 : role->id));
    return;
  }
  std::vector<const Guild*> rows;
  for (const auto& [id, guild] : guilds_) {
    (void)id;
    if (guild.name.find(keyword) != std::string::npos) rows.push_back(&guild);
  }
  std::sort(rows.begin(), rows.end(), [](const Guild* a, const Guild* b) {
    return a->id < b->id;
  });
  const size_t count = std::min<size_t>(rows.size(), 0xFFFFu);
  out->WriteU8(1);
  out->WriteU16(static_cast<uint16_t>(count));
  for (size_t i = 0; i < count; ++i) {
    WriteGuildSummaryRow(*rows[i], false, out);
  }
  std::printf("[world] family search_by_name role=%lld query=%s rows=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              keyword.c_str(), count);
}

void World::OnFamilyAgreeJoin(SessionState* session, SerBuffer* in,
                              SerBuffer* out) {
  // cs_family_agree_join 0x3401 = u32 roleID. sc_family_agree_join @0x1f95e10
  // reads u8 status; status 0 continues with u8 unused + PM_FamilyInfo::update.
  // Applications auto-approve, so this handler also lets the owner admit a
  // guild-less role directly (same member row/persistence path).
  uint32_t target_id = 0;
  (void)in->ReadU32(&target_id);
  Role* actor = RoleOf(session);
  Guild* guild = actor == nullptr ? nullptr : GuildOf(*actor);
  const bool is_owner =
      guild != nullptr && actor != nullptr && guild->owner_role_id == actor->id;
  uint8_t status = 0;
  Role* target = nullptr;
  if (guild == nullptr || actor == nullptr || !is_owner) {
    status = 1;
  } else if (target_id == 0 || target_id == actor->id) {
    status = 2;
  } else {
    const auto target_it = roles_.find(static_cast<int64_t>(target_id));
    if (target_it == roles_.end() || target_it->second == nullptr) {
      status = 2;
    } else {
      target = target_it->second.get();
      if (GuildOf(*target) != nullptr || guild->members.size() >= 50) {
        status = 2;
      } else if (!JoinGuild(*guild, *target, kGuildTitleMember)) {
        status = 3;
      } else {
        status = 0;
      }
    }
  }
  out->WriteU8(status);
  if (status == 0) {
    out->WriteU8(0);  // read and unused by sc_family_agree_join
    WriteFamilyInfo(guild, out);
  }
  std::printf("[world] family agree_join actor=%lld guild=%lld target=%u status=%u "
              "members=%zu\n",
              static_cast<long long>(actor == nullptr ? 0 : actor->id),
              static_cast<long long>(guild == nullptr ? 0 : guild->id), target_id,
              status, guild == nullptr ? 0 : guild->members.size());
}

void World::OnFamilyRefuseJoin(SessionState* session, SerBuffer* in,
                               SerBuffer* out) {
  // cs_family_refuse_join 0x3403 = u32 roleID. sc_family_refuse_join @0x1f90000
  // reads u8 status; status 0 continues with one unused u8 and removes the row.
  uint32_t target_id = 0;
  (void)in->ReadU32(&target_id);
  Role* actor = RoleOf(session);
  Guild* guild = actor == nullptr ? nullptr : GuildOf(*actor);
  const bool is_owner =
      guild != nullptr && actor != nullptr && guild->owner_role_id == actor->id;
  uint8_t status = 0;
  if (guild == nullptr || actor == nullptr || !is_owner) {
    status = 1;
  } else if (target_id == 0 || target_id == actor->id) {
    status = 2;
  } else {
    const auto target_it = roles_.find(static_cast<int64_t>(target_id));
    if (target_it == roles_.end() || target_it->second == nullptr ||
        GuildOf(*target_it->second) != nullptr) {
      status = 2;
    } else {
      status = 0;
    }
  }
  out->WriteU8(status);
  if (status == 0) out->WriteU8(0);  // read and unused by sc_family_refuse_join
  std::printf("[world] family refuse_join actor=%lld guild=%lld target=%u status=%u\n",
              static_cast<long long>(actor == nullptr ? 0 : actor->id),
              static_cast<long long>(guild == nullptr ? 0 : guild->id), target_id,
              status);
}

void World::OnFamilyCancelJoin(SessionState* session, SerBuffer* in,
                               SerBuffer* out) {
  // cs_family_cancel_join 0x33ff = u32 familyID. sc_family_cancel_join
  // @0x1f97278 reads u8 status, u8 flag, u32 familyID. status 0 + flag 1 marks
  // the matching search row as no longer requested (flag 0 would ask for the
  // request list again). The single-player server auto-approves applications,
  // so a guild-less role's cancel is acknowledged without changing state.
  uint32_t family_id = 0;
  (void)in->ReadU32(&family_id);
  Role* actor = RoleOf(session);
  Guild* guild = GuildById(family_id);
  uint8_t status = 0;
  uint8_t flag = 0;
  if (actor == nullptr || guild == nullptr) {
    status = 1;
    flag = 1;
  } else if (GuildOf(*actor) != nullptr) {
    status = 2;
    flag = 1;
  } else {
    status = 0;
    flag = 1;
  }
  out->WriteU8(status);
  out->WriteU8(flag);
  out->WriteU32(family_id);
  std::printf("[world] family cancel_join actor=%lld guild=%u status=%u flag=%u\n",
              static_cast<long long>(actor == nullptr ? 0 : actor->id), family_id,
              status, flag);
}

void World::OnFamilyInviteRequest(SessionState* session, SerBuffer* in,
                                  SerBuffer* out) {
  // cs_family_invite_request 0x3451 = u32 roleID. sc_family_invite_request
  // @0x1f93094 reads only u8 status (1..9 select client error texts; 0 is
  // silent). The chat-board invite has no invite storage in this model: accept
  // a guild-less loaded target as status 0 and reject invalid targets.
  uint32_t target_id = 0;
  (void)in->ReadU32(&target_id);
  Role* actor = RoleOf(session);
  const Guild* guild = actor == nullptr ? nullptr : GuildOf(*actor);
  uint8_t status = 0;
  if (guild == nullptr || actor == nullptr) {
    status = 1;
  } else if (target_id == 0 || target_id == actor->id) {
    status = 2;
  } else {
    const auto target_it = roles_.find(static_cast<int64_t>(target_id));
    if (target_it == roles_.end() || target_it->second == nullptr) {
      status = 3;
    } else if (GuildOf(*target_it->second) != nullptr) {
      status = 4;
    } else {
      status = 0;
    }
  }
  out->WriteU8(status);
  std::printf("[world] family invite_request actor=%lld guild=%lld target=%u "
              "status=%u\n",
              static_cast<long long>(actor == nullptr ? 0 : actor->id),
              static_cast<long long>(guild == nullptr ? 0 : guild->id), target_id,
              status);
}

void World::OnFamilyKick(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_family_kick 0x3407 = u32 roleID. sc_family_kick @0x1f961ec reads u8
  // status; status 0 continues with one unused u8 and a full PM_FamilyInfo row.
  // Permission code 2 (owner/vice) is required; the owner cannot be kicked.
  uint32_t target_id = 0;
  (void)in->ReadU32(&target_id);
  Role* actor = RoleOf(session);
  Guild* guild = actor == nullptr ? nullptr : GuildOf(*actor);
  const GuildMember* self = nullptr;
  if (guild != nullptr && actor != nullptr) {
    for (const GuildMember& member : guild->members) {
      if (member.role_id == actor->id) {
        self = &member;
        break;
      }
    }
  }
  const bool is_owner =
      guild != nullptr && actor != nullptr &&
      (guild->owner_role_id == actor->id ||
       (self != nullptr && self->title == kGuildTitleOwner));
  const bool can_kick =
      is_owner || (self != nullptr && self->title == kGuildTitleVice);

  uint8_t status = 0;
  if (guild == nullptr || actor == nullptr) {
    status = 1;
  } else if (!can_kick) {
    status = 2;
  } else if (target_id == 0 || target_id == actor->id ||
             static_cast<int64_t>(target_id) == guild->owner_role_id) {
    status = 3;
  } else {
    auto target_it = std::find_if(
        guild->members.begin(), guild->members.end(),
        [target_id](const GuildMember& member) {
          return member.role_id == static_cast<int64_t>(target_id);
        });
    if (target_it == guild->members.end() ||
        target_it->title == kGuildTitleOwner ||
        (!is_owner && target_it->title == kGuildTitleVice)) {
      status = 3;
    } else if (!repository_->DeleteGuildMember(target_it->role_id)) {
      status = 4;
    } else {
      const int64_t target_role_id = target_it->role_id;
      guild->members.erase(target_it);
      guild_of_role_.erase(target_role_id);
      const auto role_it = roles_.find(target_role_id);
      if (role_it != roles_.end()) role_it->second->guild_id = 0;
      status = 0;
    }
  }
  out->WriteU8(status);
  if (status == 0) {
    out->WriteU8(0);  // read and unused by sc_family_kick
    WriteFamilyInfo(guild, out);
  }
  std::printf("[world] family kick actor=%lld guild=%lld target=%u status=%u "
              "members=%zu\n",
              static_cast<long long>(actor == nullptr ? 0 : actor->id),
              static_cast<long long>(guild == nullptr ? 0 : guild->id), target_id,
              status, guild == nullptr ? 0 : guild->members.size());
}

void World::OnFamilyChangeMemberPower(SessionState* session, SerBuffer* in,
                                      SerBuffer* out) {
  // cs_family_change_member_power 0x341d = u32 roleID + u16 power.
  // sc_family_change_member_power @0x1f90f90 reads one u8 status; 1 is the
  // success code (anything else shows a client error text).
  //   power 1 = transfer owner, 2 = promote to vice, 3 = demote to member.
  // Permission code 4 covers titles; only the owner may transfer ownership.
  uint32_t target_id = 0;
  uint16_t power = 0;
  (void)in->ReadU32(&target_id);
  (void)in->ReadU16(&power);
  Role* actor = RoleOf(session);
  Guild* guild = actor == nullptr ? nullptr : GuildOf(*actor);
  GuildMember* self = nullptr;
  if (guild != nullptr && actor != nullptr) {
    for (GuildMember& member : guild->members) {
      if (member.role_id == actor->id) {
        self = &member;
        break;
      }
    }
  }
  const bool is_owner =
      guild != nullptr && actor != nullptr &&
      (guild->owner_role_id == actor->id ||
       (self != nullptr && self->title == kGuildTitleOwner));
  const bool can_change =
      is_owner ||
      (self != nullptr && self->title == kGuildTitleVice);

  uint8_t status = 0;
  if (guild == nullptr || actor == nullptr) {
    status = 2;
  } else if (power != 1 && power != 2 && power != kGuildTitleMemberRequest) {
    status = 4;
  } else if (power == 1 ? !is_owner : !can_change) {
    status = 2;
  } else if (target_id == 0 || target_id == actor->id) {
    status = 3;
  } else {
    auto target_it = std::find_if(
        guild->members.begin(), guild->members.end(),
        [target_id](const GuildMember& member) {
          return member.role_id == static_cast<int64_t>(target_id);
        });
    if (target_it == guild->members.end() ||
        target_it->title == kGuildTitleOwner) {
      status = 3;
    } else if (power == 1) {
      GuildMember& target = *target_it;
      GuildMember* old_owner = self;
      if (old_owner == nullptr) {
        auto owner_it = std::find_if(
            guild->members.begin(), guild->members.end(),
            [guild](const GuildMember& member) {
              return member.role_id == guild->owner_role_id;
            });
        if (owner_it != guild->members.end()) old_owner = &*owner_it;
      }
      if (old_owner == nullptr) {
        status = 3;
      } else {
        const int64_t old_owner_id = guild->owner_role_id;
        const std::string old_owner_name = guild->owner_name;
        const uint8_t old_target_title = target.title;
        const uint8_t old_owner_title = old_owner->title;
        target.title = kGuildTitleOwner;
        old_owner->title = kGuildTitleMember;
        guild->owner_role_id = target.role_id;
        guild->owner_name = target.name;
        const bool saved = repository_->SaveGuild(*guild) &&
                           repository_->SaveGuildMember(target, guild->id) &&
                           repository_->SaveGuildMember(*old_owner, guild->id);
        if (!saved) {
          target.title = old_target_title;
          old_owner->title = old_owner_title;
          guild->owner_role_id = old_owner_id;
          guild->owner_name = old_owner_name;
          status = 5;
        } else {
          status = 1;
        }
      }
    } else {
      const uint8_t new_title =
          power == 2 ? kGuildTitleVice : kGuildTitleMember;
      const uint8_t old_title = target_it->title;
      target_it->title = new_title;
      if (!repository_->SaveGuildMember(*target_it, guild->id)) {
        target_it->title = old_title;
        status = 5;
      } else {
        status = 1;
      }
    }
  }
  out->WriteU8(status);
  std::printf("[world] family change_member_power actor=%lld guild=%lld "
              "target=%u power=%u status=%u\n",
              static_cast<long long>(actor == nullptr ? 0 : actor->id),
              static_cast<long long>(guild == nullptr ? 0 : guild->id), target_id,
              power, status);
}

void World::OnFamilyOwnerImpeach(SessionState* session, SerBuffer* in,
                                 SerBuffer* out) {
  (void)in;  // cs_family_owner_impeach 0x3434 has no body.
  // sc_family_owner_impeach @0x1f91e90 treats status 1 as success and then sends
  // cs_family_get_member_power. A non-owner member impeaches the current owner;
  // on this single-player server the impeaching member becomes the new owner.
  Role* actor = RoleOf(session);
  Guild* guild = actor == nullptr ? nullptr : GuildOf(*actor);
  GuildMember* self = nullptr;
  if (guild != nullptr && actor != nullptr) {
    for (GuildMember& member : guild->members) {
      if (member.role_id == actor->id) {
        self = &member;
        break;
      }
    }
  }
  uint8_t status = 0;
  if (guild == nullptr || actor == nullptr || self == nullptr) {
    status = 0;
  } else if (guild->owner_role_id == actor->id ||
             self->title == kGuildTitleOwner) {
    status = 2;
  } else {
    auto owner_it = std::find_if(
        guild->members.begin(), guild->members.end(),
        [guild](const GuildMember& member) {
          return member.role_id == guild->owner_role_id ||
                 member.title == kGuildTitleOwner;
        });
    if (owner_it == guild->members.end()) {
      status = 2;
    } else {
      const int64_t old_owner_id = guild->owner_role_id;
      const std::string old_owner_name = guild->owner_name;
      const uint8_t old_owner_title = owner_it->title;
      const uint8_t self_title = self->title;
      owner_it->title = kGuildTitleMember;
      self->title = kGuildTitleOwner;
      guild->owner_role_id = actor->id;
      guild->owner_name = actor->name;
      const bool saved = repository_->SaveGuild(*guild) &&
                         repository_->SaveGuildMember(*self, guild->id) &&
                         repository_->SaveGuildMember(*owner_it, guild->id);
      if (!saved) {
        owner_it->title = old_owner_title;
        self->title = self_title;
        guild->owner_role_id = old_owner_id;
        guild->owner_name = old_owner_name;
        status = 0;
      } else {
        status = 1;
      }
    }
  }
  out->WriteU8(status);
  std::printf("[world] family owner_impeach actor=%lld guild=%lld status=%u\n",
              static_cast<long long>(actor == nullptr ? 0 : actor->id),
              static_cast<long long>(guild == nullptr ? 0 : guild->id), status);
}

void World::OnFamilyChangeNotice(SessionState* session, SerBuffer* in,
                                 SerBuffer* out) {
  // cs_family_change_notice 0x340d = string text. sc_family_change_notice
  // @0x1f905a0 reads u8 status; status 0 continues with one unused u8 and the
  // updated notice string. Permission code 7 belongs to the owner.
  std::string text;
  if (!in->ReadString(&text)) text.clear();
  Role* actor = RoleOf(session);
  Guild* guild = actor == nullptr ? nullptr : GuildOf(*actor);
  uint8_t status = 0;
  if (guild == nullptr || actor == nullptr) {
    status = 1;
  } else {
    const bool is_owner = guild->owner_role_id == actor->id;
    if (!is_owner) {
      status = 2;
    } else if (text.empty() || text.size() > kGuildTextMaxBytes) {
      status = 3;
    } else {
      const std::string old_notice = guild->notice;
      guild->notice = text;
      if (!repository_->SaveGuild(*guild)) {
        guild->notice = old_notice;
        status = 4;
      } else {
        status = 0;
      }
    }
  }
  out->WriteU8(status);
  if (status == 0) {
    out->WriteU8(0);  // read and unused by sc_family_change_notice
    out->WriteString(guild->notice);
  }
  std::printf("[world] family change_notice actor=%lld guild=%lld status=%u "
              "bytes=%zu\n",
              static_cast<long long>(actor == nullptr ? 0 : actor->id),
              static_cast<long long>(guild == nullptr ? 0 : guild->id), status,
              text.size());
}

void World::OnFamilyChangeSlogan(SessionState* session, SerBuffer* in,
                                 SerBuffer* out) {
  // cs_family_change_slogan 0x3438 = string text. sc_family_change_sloagn
  // @0x1f90420 mirrors change_notice: u8 status, then on 0 u8 + string slogan.
  std::string text;
  if (!in->ReadString(&text)) text.clear();
  Role* actor = RoleOf(session);
  Guild* guild = actor == nullptr ? nullptr : GuildOf(*actor);
  uint8_t status = 0;
  if (guild == nullptr || actor == nullptr) {
    status = 1;
  } else {
    const bool is_owner = guild->owner_role_id == actor->id;
    if (!is_owner) {
      status = 2;
    } else if (text.empty() || text.size() > kGuildTextMaxBytes) {
      status = 3;
    } else {
      const std::string old_slogan = guild->slogan;
      guild->slogan = text;
      if (!repository_->SaveGuild(*guild)) {
        guild->slogan = old_slogan;
        status = 4;
      } else {
        status = 0;
      }
    }
  }
  out->WriteU8(status);
  if (status == 0) {
    out->WriteU8(0);  // read and unused by sc_family_change_sloagn
    out->WriteString(guild->slogan);
  }
  std::printf("[world] family change_slogan actor=%lld guild=%lld status=%u "
              "bytes=%zu\n",
              static_cast<long long>(actor == nullptr ? 0 : actor->id),
              static_cast<long long>(guild == nullptr ? 0 : guild->id), status,
              text.size());
}

void World::OnFamilyCreateConsume(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_family_create_consume 0x3409 has no body.
  (void)session;
  // sc_family_create_consume @0x1f8fb6c stores two u32 at TK_UnionManager+0xe0/+0xe4,
  // which getNeedCoin/getNeedGold hand to TK_LayerUnionCreate (the button compares
  // 金币+钻石 against the second one before sending cs_family_create).
  out->WriteU32(kGuildCreateCoin);
  out->WriteU32(kGuildCreateDiamond);
  std::printf("[world] family create cost coin=%u diamond=%u\n", kGuildCreateCoin,
              kGuildCreateDiamond);
}

void World::OnFamilyGetList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_family_get_list 0x33f9 = `u8 type, u16 start, u16 count`.
  // sc_family_get_list @0x1f96d3c reads `u8 type`, `u8 isListEnd` (+0xd8) and
  // `u16 n`, then creates n PM_FamilySummary rows into the array the type selects.
  uint8_t type = 0;
  uint16_t start = 0;
  uint16_t count = 0;
  if (!in->ReadU8(&type)) type = 0;
  if (!in->ReadU16(&start)) start = 0;
  if (!in->ReadU16(&count)) count = 0;
  Role* role = RoleOf(session);
  LoadGuildsIfNeeded();
  // Table order = id order, which keeps paging stable. Only a role with no guild
  // is offered a list: TK_LayerCreateUnionList is the 创建/加入 page.
  std::vector<const Guild*> rows;
  if (role != nullptr && GuildOf(*role) == nullptr) {
    for (const auto& [id, guild] : guilds_) {
      (void)id;
      rows.push_back(&guild);
    }
    std::sort(rows.begin(), rows.end(), [](const Guild* a, const Guild* b) {
      return a->id < b->id;
    });
  }
  const size_t begin = std::min<size_t>(start, rows.size());
  const size_t limit = count == 0 ? kGuildListPageMax : count;
  const size_t end = std::min<size_t>(begin + limit, rows.size());
  out->WriteU8(type);                                   // echo
  out->WriteU8(end >= rows.size() ? 1 : 0);             // +0xd8 isListEnd
  out->WriteU16(static_cast<uint16_t>(end - begin));
  for (size_t i = begin; i < end; ++i) {
    WriteGuildSummaryRow(*rows[i], false, out);
  }
  std::printf("[world] family list type=%u start=%u count=%u rows=%zu/%zu\n", type, start,
              count, end - begin, rows.size());
}

void World::OnFamilyCreate(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_family_create 0x33fb = `string name, u8 payWithDiamond`
  // (TK_LayerUnionCreate::onCreateClick passes `true`, i.e. pay in 钻石: it only
  // ever compares the wallet against getNeedGold).
  std::string name;
  uint8_t pay_diamond = 0;
  if (!in->ReadString(&name)) name.clear();
  if (!in->ReadU8(&pay_diamond)) pay_diamond = 0;
  Role* role = RoleOf(session);
  // sc_family_create @0x1f95d18: u8 status, then PM_FamilyInfo::update's whole row
  // (no noUnion byte), then u32 requestID. Status 0 is the only one that sets
  // isHasUnion(1) and the seven permission flags at +0x100.
  uint8_t status = kFamilyCreateOk;
  Guild* guild = nullptr;
  if (role == nullptr) {
    status = kFamilyCreateBadName;
  } else if (GuildOf(*role) != nullptr) {
    status = kFamilyCreateAlready;
  } else if (name.empty() || name.size() > kGuildNameMax) {
    status = kFamilyCreateBadName;
  } else if (GuildByName(name) != nullptr) {
    status = kFamilyCreateNameTaken;
  } else {
    const int64_t cost =
        pay_diamond != 0 ? kGuildCreateDiamond : kGuildCreateCoin;
    const int64_t wallet = pay_diamond != 0 ? role->diamond : role->gold;
    if (wallet < cost) {
      status = kFamilyCreateNoMoney;
    } else {
      Guild fresh;
      fresh.name = name;
      fresh.level = 1;
      fresh.owner_role_id = role->id;
      fresh.owner_name = role->name;
      fresh.create_role_id = role->id;
      fresh.create_name = role->name;
      fresh.create_time = static_cast<uint32_t>(std::time(nullptr));
      if (!repository_->SaveGuild(fresh)) {
        status = kFamilyCreateBadName;
      } else {
        if (pay_diamond != 0) {
          role->diamond -= cost;
        } else {
          role->gold -= cost;
        }
        guild = &guilds_.emplace(fresh.id, std::move(fresh)).first->second;
        guild_of_role_[role->id] = guild->id;
        JoinGuild(*guild, *role, kGuildTitleOwner);
        repository_->SaveRole(*role);
        PushCurrency(session);
      }
    }
  }
  out->WriteU8(status);
  WriteFamilyInfo(guild, out);
  out->WriteU32(0);  // request id
  if (guild != nullptr) {
    std::printf("[world] family create role=%lld guild=%lld name=%s pay=%s\n",
                static_cast<long long>(role->id), static_cast<long long>(guild->id),
                guild->name.c_str(), pay_diamond != 0 ? "diamond" : "coin");
  } else {
    std::printf("[world] family create role=%lld rejected=%u name=%s\n",
                static_cast<long long>(role == nullptr ? 0 : role->id), status,
                name.c_str());
  }
}

void World::OnFamilyRequestJoin(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_family_request_join 0x33fd = `u32 familyID`.
  // sc_family_request_join @0x1f9709c reads `u8 status, u8 flag, u32 requestID,
  // u32 familyID`; status 0 + flag 1 only marks that list row as 已申请.
  uint32_t family_id = 0;
  if (!in->ReadU32(&family_id)) family_id = 0;
  Role* role = RoleOf(session);
  uint8_t status = kFamilyJoinOk;
  Guild* guild = GuildById(family_id);
  if (role == nullptr) {
    status = kFamilyJoinNoGuild;
  } else if (guild == nullptr) {
    status = kFamilyJoinNoGuild;
  } else if (GuildOf(*role) != nullptr) {
    status = kFamilyJoinAlready;
  } else if (guild->members.size() >= 50) {
    status = kFamilyJoinFull;
  } else {
    // This world is single-player: there is no other owner to approve the
    // application, so the server approves it itself and the role really is a
    // member by the time the next 0x3406 arrives.
    if (!JoinGuild(*guild, *role, kGuildTitleMember)) status = kFamilyJoinNoGuild;
  }
  out->WriteU8(status);
  out->WriteU8(1);  // the client marks the row; it does not open 我的申请
  out->WriteU32(0);
  out->WriteU32(family_id);
  std::printf("[world] family join role=%lld guild=%u status=%u members=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), family_id, status,
              guild == nullptr ? 0 : guild->members.size());
}

void World::OnFamilyLeave(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_family_leacve 0x340b has no body.
  // sc_family_leacve @0x1f9636c reads `u8 status`, then (status 0) one more u8 and
  // the whole PM_FamilyInfo::update row. Leaving as the owner disbands the guild:
  // there is nobody to hand it to on a single-player server, and a guild with no
  // members would sit in the list forever.
  Role* role = RoleOf(session);
  uint8_t status = kFamilyLeaveOk;
  Guild* guild = role == nullptr ? nullptr : GuildOf(*role);
  if (role == nullptr) {
    status = kFamilyLeaveNoGuild;
  } else if (guild == nullptr) {
    status = kFamilyLeaveNoGuild;
  } else if (guild->owner_role_id == role->id) {
    const int64_t guild_id = guild->id;
    for (const GuildMember& member : guild->members) {
      guild_of_role_.erase(member.role_id);
      const auto role_it = roles_.find(member.role_id);
      if (role_it != roles_.end()) role_it->second->guild_id = 0;
    }
    repository_->DeleteGuild(guild_id);
    guilds_.erase(guild_id);
    role->guild_id = 0;
  } else {
    role->guild_id = 0;
    guild_of_role_.erase(role->id);
    repository_->DeleteGuildMember(role->id);
    const auto member_it = std::find_if(
        guild->members.begin(), guild->members.end(),
        [role](const GuildMember& member) { return member.role_id == role->id; });
    if (member_it != guild->members.end()) guild->members.erase(member_it);
  }
  out->WriteU8(status);
  out->WriteU8(0);  // +0x08, read and unused by sc_family_leacve
  WriteFamilyInfo(role == nullptr ? nullptr : GuildOf(*role), out);
  std::printf("[world] family leave role=%lld status=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), status);
}

void World::OnFamilyMemberList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_family_get_member_list 0x3445 = `u32 roleID` (TK_NodeUnionRank's row).
  // sc_family_* is handled by TK_NodeUnionRank::onServerMsgRecv @0x1f12d64:
  //   u32 (read and dropped), u16 n, n x PM_FamilyMember::create
  // The panel sorts the array by power and level itself, so table order is fine.
  uint32_t role_id = 0;
  (void)in->ReadU32(&role_id);
  Role* role = RoleOf(session);
  const Guild* guild = role == nullptr ? nullptr : GuildOf(*role);
  out->WriteU32(role_id);
  if (guild == nullptr) {
    out->WriteU16(0);
  } else {
    out->WriteU16(static_cast<uint16_t>(guild->members.size()));
    for (const GuildMember& member : guild->members) {
      WriteGuildMemberRow(*guild, member, out);
    }
  }
  std::printf("[world] family member list role=%u rows=%zu\n", role_id,
              guild == nullptr ? 0 : guild->members.size());
}

void World::OnFamilyWorshipInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  Guild* guild = role == nullptr ? nullptr : GuildOf(*role);
  if (guild == nullptr) {
    out->WriteU8(0);
    out->WriteU8(0);
    out->WriteU32(0);
    std::printf("[world] family worship info role=%lld no-guild\n",
                static_cast<long long>(role == nullptr ? 0 : role->id));
    return;
  }
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  if (ResetGuildWorshipDay(*guild, today)) repository_->SaveGuild(*guild);
  const uint32_t personal =
      std::min<uint32_t>(role->DailyCounterValue(today, kDailyWorship), 0xFFu);
  const uint32_t guild_times = std::min<uint32_t>(guild->worship_times, 0xFFu);
  out->WriteU8(static_cast<uint8_t>(personal));
  out->WriteU8(static_cast<uint8_t>(guild_times));
  out->WriteU32(guild->worship_reward);
  std::printf("[world] family worship info role=%lld guild=%lld personal=%u "
              "guildTimes=%u pool=%u\n",
              static_cast<long long>(role->id), static_cast<long long>(guild->id),
              personal, guild_times, guild->worship_reward);
}

void World::OnFamilyWorshipLimit(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  const Guild* guild = role == nullptr ? nullptr : GuildOf(*role);
  if (guild == nullptr) {
    out->WriteU8(0);
    out->WriteU8(0);
    out->WriteU16(0);
  } else {
    out->WriteU8(kWorshipPersonalLimit);
    out->WriteU8(kWorshipGuildLimit);
    out->WriteU16(kWorshipRefreshCost);
  }
  std::printf("[world] family worship limit role=%lld guild=%lld hasGuild=%d\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              static_cast<long long>(guild == nullptr ? 0 : guild->id),
              guild == nullptr ? 0 : 1);
}

void World::OnFamilyWorship(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_family_worship 0x343a {u8 type}; sc_family_worship 0x343b
  // {u8 reqType, u8 result} and result 1 carries {u32 taskId}. type 1 spends one
  // of the personal/guild daily worships, assigns the next eligible type-6 task
  // and adds kWorshipRewardPerWorship to the guild pool. type 2 costs
  // kWorshipRefreshCost gold and assigns the next eligible task without
  // changing either worship counter. Result codes 2..6 mirror the text ids
  // TK_LayerUnionOrz::sc_family_worship selects (no guild / personal cap / guild
  // cap / no pool or not enough gold / no refresh row).
  uint8_t type = 0;
  if (!in->ReadU8(&type)) type = 0;
  Role* role = RoleOf(session);
  Guild* guild = role == nullptr ? nullptr : GuildOf(*role);
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  const auto reply = [&](uint8_t result, uint32_t task_id) {
    out->WriteU8(type);
    out->WriteU8(result);
    if (result == kWorshipResultOk) out->WriteU32(task_id);
  };
  if (role == nullptr || guild == nullptr) {
    reply(kWorshipResultNoGuild, 0);
    std::printf("[world] family worship role=%lld type=%u no-guild\n",
                static_cast<long long>(role == nullptr ? 0 : role->id),
                static_cast<unsigned>(type));
    return;
  }
  if (ResetGuildWorshipDay(*guild, today)) repository_->SaveGuild(*guild);
  if (type == 1) {
    const uint32_t personal = role->DailyCounterValue(today, kDailyWorship);
    if (personal >= kWorshipPersonalLimit) {
      reply(kWorshipResultPersonalLimit, 0);
      std::printf("[world] family worship role=%lld type=1 refused personal=%u\n",
                  static_cast<long long>(role->id), personal);
      return;
    }
    if (guild->worship_times >= kWorshipGuildLimit) {
      reply(kWorshipResultGuildLimit, 0);
      std::printf("[world] family worship role=%lld type=1 refused guildTimes=%u\n",
                  static_cast<long long>(role->id), guild->worship_times);
      return;
    }
    if (role->worship_task_id != 0) {
      reply(kWorshipResultNoReward, 0);
      std::printf("[world] family worship role=%lld type=1 active task=%u\n",
                  static_cast<long long>(role->id), role->worship_task_id);
      return;
    }
    uint32_t next_seq = role->worship_seq;
    const uint32_t task_id = PickWorTask(*role, *catalog_, today, &next_seq);
    if (task_id == 0) {
      reply(kWorshipResultNoReward, 0);
      std::printf("[world] family worship role=%lld type=1 no eligible task\n",
                  static_cast<long long>(role->id));
      return;
    }
    role->worship_seq = next_seq;
    role->worship_task_id = task_id;
    role->worship_task_fought = 0;
    role->worship_fight_reward = 0;
    role->AddDailyCounter(today, kDailyWorship, 1);
    guild->worship_times += 1;
    guild->worship_reward += kWorshipRewardPerWorship;
    repository_->SaveGuild(*guild);
    repository_->SaveRole(*role);
    reply(kWorshipResultOk, task_id);
    PushTaskChange(session, {kTaskConditionWorship}, /*boxes=*/false);
    PushWorTaskChange(session, task_id, EvaluateTask(*role, *catalog_,
                        *catalog_->FindTask(task_id), today), /*removed=*/false);
    PushGuildWorship(session, guild, /*personal=*/true);
    std::printf("[world] family worship role=%lld type=1 ok task=%u personal=%u "
                "guildTimes=%u pool=%u\n",
                static_cast<long long>(role->id), task_id, personal + 1,
                guild->worship_times, guild->worship_reward);
    return;
  }
  if (type == 2) {
    if (role->gold < static_cast<uint32_t>(kWorshipRefreshCost)) {
      reply(kWorshipResultNoReward, 0);
      std::printf("[world] family worship role=%lld type=2 gold=%lld cost=%u\n",
                  static_cast<long long>(role->id),
                  static_cast<long long>(role->gold),
                  static_cast<unsigned>(kWorshipRefreshCost));
      return;
    }
    const uint32_t previous_task = role->worship_task_id;
    uint32_t next_seq = role->worship_seq;
    const uint32_t task_id = PickWorTask(*role, *catalog_, today, &next_seq);
    if (task_id == 0 || task_id == previous_task) {
      reply(kWorshipResultRefreshEmpty, 0);
      std::printf("[world] family worship role=%lld type=2 no eligible task\n",
                  static_cast<long long>(role->id));
      return;
    }
    role->gold -= kWorshipRefreshCost;
    role->worship_seq = next_seq;
    role->worship_task_id = task_id;
    role->worship_task_fought = 0;
    role->worship_fight_reward = 0;
    repository_->SaveRole(*role);
    if (previous_task != 0) {
      PushWorTaskChange(session, previous_task, TaskState{}, /*removed=*/true,
                        /*pre_push=*/true);
    }
    reply(kWorshipResultOk, task_id);
    PushCurrency(session);
    PushWorTaskChange(session, task_id, EvaluateTask(*role, *catalog_,
                        *catalog_->FindTask(task_id), today), /*removed=*/false);
    std::printf("[world] family worship role=%lld type=2 ok task=%u from=%u "
                "gold=%lld\n",
                static_cast<long long>(role->id), task_id, previous_task,
                static_cast<long long>(role->gold));
    return;
  }
  reply(kWorshipResultNoReward, 0);
  std::printf("[world] family worship role=%lld unknown type=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(type));
}

void World::OnFamilyWorshipFight(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_family_worship_fight 0x343c has no body.
  Role* role = RoleOf(session);
  Guild* guild = role == nullptr ? nullptr : GuildOf(*role);
  const auto refuse = [&](uint8_t status, const char* why) {
    out->WriteU8(status);
    std::printf("[world] family worship fight role=%lld refused status=%u(%s)\n",
                static_cast<long long>(role == nullptr ? 0 : role->id),
                static_cast<unsigned>(status), why);
  };
  if (role == nullptr || guild == nullptr) {
    refuse(3, "no-guild");
    return;
  }
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  if (ResetGuildWorshipDay(*guild, today)) repository_->SaveGuild(*guild);
  if (role->worship_task_id == 0) {
    refuse(3, "no-task");
    return;
  }
  const TaskProto* task = catalog_->FindTask(role->worship_task_id);
  if (task == nullptr || task->type != kTaskTypeWor || task->conditions.empty() ||
      task->conditions.front().type != kTaskConditionWorFight) {
    refuse(3, "not-fight-task");
    return;
  }
  if (role->worship_task_fought != 0) {
    refuse(4, "already-fought");
    return;
  }
  const Ger* fielded = FirstFieldedGer(*role);
  if (fielded == nullptr) {
    refuse(4, "no-ger");
    return;
  }
  const Ger& ger = *fielded;
  const GerProto* player_proto = catalog_->FindAnyGer(ger.type_id);
  const GerProto* boss_proto = catalog_->FindAnyGer(kWorshipBossTypeId);
  if (player_proto == nullptr || boss_proto == nullptr) {
    refuse(4, "no-proto");
    return;
  }
  const BattleActor player = MakePlayerActor(
      *catalog_, *role, *player_proto, ger.level, ger.intelligence_lv);
  const BattleActor boss = MakeActor(*boss_proto, 1);
  const BattleTeam player_team = MakePlayerTeam(*catalog_, *role);
  const BattleTeam enemy_team = MakeEnemyTeam(boss);
  const bool team_battle = UseTeamBattle(player_team, enemy_team);
  const uint64_t seed =
      (static_cast<uint64_t>(role->id) << 32) ^ (++worship_fights_);
  BattleResult result;
  if (team_battle) {
    result = ResolveTeamBattle(player_team, enemy_team, seed, 0, 0,
                               &skill_catalog_);
  } else {
    result = ResolveBattle(player, boss, seed, 0, 0);
  }
  uint64_t damage_dealt = 0;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor == 0) damage_dealt += entry.damage;
  }
  damage_dealt = std::min<uint64_t>(damage_dealt, boss.max_hp);
  if (damage_dealt == 0) damage_dealt = 1;
  uint32_t reward = 0;
  if (guild->worship_reward != 0) {
    uint64_t share = damage_dealt / kWorshipDamagePerDiamond;
    if (share == 0) share = 1;
    reward = static_cast<uint32_t>(
        std::min<uint64_t>(share, guild->worship_reward));
    if (reward == 0) reward = 1;
  }
  role->worship_task_fought = 1;
  role->worship_fight_reward = reward;
  repository_->SaveRole(*role);

  out->WriteU8(1);
  out->WriteU16(0);  // ignored by sc_family_worship_fight
  if (team_battle) {
    WriteTeamStructDatas(out, player_team, enemy_team, result);
  } else {
    WriteStructDatas(out, player, boss, result, damage_dealt, boss.max_hp,
                     result.win);
  }
  out->WriteU32(reward);
  SerBuffer reward_frame;
  reward_frame.WriteU32(reward);
  QueueStatePush(session->id, kScFamilyWorshipRefreshFightReward, reward_frame.raw(),
                 /*pre_push=*/false);
  PushWorTaskChange(session, task->id,
                    EvaluateTask(*role, *catalog_, *task, today), /*removed=*/false);
  std::printf("[world] family worship fight role=%lld guild=%lld task=%u seed=%llu "
              "win=%d damage=%llu reward=%u pool=%u\n",
              static_cast<long long>(role->id), static_cast<long long>(guild->id),
              task->id, static_cast<unsigned long long>(seed), result.win ? 1 : 0,
              static_cast<unsigned long long>(damage_dealt), reward,
              guild->worship_reward);
}

namespace {

// 一行 PM_TalkMessage::read（`@0x1cf48c0`）的读序。字段按客户端 getter 的
// 偏移核对过，容易把“第二个 string”当成 familyName（它其实是 message）：
//   u8 channel              +0x18  getChannel
//   string roleName         +0x20  getRoleName
//   string message          +0x28  getMessage
//   u8 roleTitle            +0x30  getRoleTitle（setRoleIcon 用；0xFF = 无）
//   u64 timeStamp           +0x38  getTimeStamp
//   u32 roleID              +0x40  getRoleID
//   u8 familyTitle          +0x44  getFamilyTitle（0xFF = 无，跳过 m_pTitle）
//   string familyName       +0x48  getFamilyName/getLocation 读它
//   u32 head                +0x50  getHead
//   u8 isMail               +0x54  getIsMail
//   u8 vip                  +0x55  getVip
void WriteTalkMessageRow(const TalkMessage& message, SerBuffer* out) {
  out->WriteU8(message.channel);
  out->WriteString(message.role_name);
  out->WriteString(message.text);
  out->WriteU8(kTalkNoTitle);  // roleTitle
  out->WriteU64(message.timestamp);
  out->WriteU32(message.role_id);
  out->WriteU8(message.family_title);
  out->WriteString(message.family_name);
  out->WriteU32(message.head_id);
  out->WriteU8(message.is_mail);
  out->WriteU8(message.vip);
}

// 频道号只认 1/2（`sc_talk_recent_list` 的 `if (channel == 1) addWorldMessage
// else if (channel == 2) addGuildMessage`，其他值整段跳过）。
bool TalkChannelKnown(uint8_t channel) {
  return channel == kTalkChannelWorld || channel == kTalkChannelGuild;
}

}  // namespace

std::vector<uint8_t> World::TalkListBody(uint8_t channel) const {
  return TalkRowsBody(channel, talk_ring_[channel]);
}

std::vector<uint8_t> World::TalkRowsBody(uint8_t channel,
                                         const std::deque<TalkMessage>& rows) const {
  SerBuffer body;
  body.WriteU8(channel);
  body.WriteU16(static_cast<uint16_t>(rows.size()));
  for (const TalkMessage& message : rows) WriteTalkMessageRow(message, &body);
  return body.raw();
}

void World::PushTalkList(uint8_t channel) {
  // Called with mutex_ held (it is a handler-side queue), so this only *queues*.
  // The tick loop turns the outbox into actual writes outside the lock
  // (FlushTalkBroadcast), because a write can block on a full socket.
  if (!TalkChannelKnown(channel)) return;
  const auto& ring = talk_ring_[channel];
  if (ring.empty()) return;
  // 0x3141 is appended row by row on the client (`addWorldMessage`), so the
  // broadcast carries only the new line. Re-sending the whole ring would draw
  // every old line again in the original PM_LayerMsgPanel.
  talk_outbox_[channel].push_back(ring.back());
  talk_dirty_mask_ = static_cast<uint8_t>(talk_dirty_mask_ | (1u << channel));
}

void World::FlushTalkBroadcast() {
  std::vector<std::pair<uint64_t, TimedPushWriter>> targets;
  std::vector<std::vector<uint8_t>> bodies;
  {
    std::lock_guard<std::mutex> guard(mutex_);
    if (talk_dirty_mask_ == 0) return;
    // Both channels can have rows in the same tick; flushing only the last dirty
    // channel would drop the other one.
    for (uint8_t channel = kTalkChannelWorld; channel <= kTalkChannelGuild;
         ++channel) {
      const uint8_t bit = static_cast<uint8_t>(1u << channel);
      if ((talk_dirty_mask_ & bit) == 0) continue;
      talk_dirty_mask_ = static_cast<uint8_t>(talk_dirty_mask_ & ~bit);
      auto& outbox = talk_outbox_[channel];
      if (outbox.empty()) continue;
      std::printf("[world] talk broadcast channel=%u rows=%zu\n", channel,
                  outbox.size());
      bodies.push_back(TalkRowsBody(channel, outbox));
      outbox.clear();
    }
    if (bodies.empty()) return;
    for (auto& [session_id, session] : sessions_) {
      if (!session.LoggedIn()) continue;
      const auto writer_it = timed_pushes_.find(session_id);
      if (writer_it != timed_pushes_.end() && writer_it->second) {
        targets.emplace_back(session_id, writer_it->second);
        continue;
      }
      // Headless client without a timed writer: next request carries it.
      for (const auto& body : bodies) {
        QueuePush(session_id, kScTalkRecentList, body);
      }
    }
  }
  // A live connection gets the frame on its own clock (<100 ms), which is what
  // makes the second account see the line while sitting idle. The writer takes a
  // *whole encoded frame* (that is what AttachTimedPush's callback feeds to the
  // socket), not a bare payload.
  for (const auto& body : bodies) {
    Frame frame;
    frame.cmd = kScTalkRecentList;
    frame.payload = body;
    const std::vector<uint8_t> encoded = EncodeResponseFrame(frame);
    std::vector<uint64_t> missed;
    for (const auto& [session_id, writer] : targets) {
      if (!writer(encoded)) missed.push_back(session_id);
    }
    if (missed.empty()) continue;
    // The socket was busy with its own reply (write_timed never waits) or the peer
    // is gone. Re-queue the same new row(s) so the next request carries them; a
    // client that was offline in between refetches the ring through 0x3140.
    std::lock_guard<std::mutex> guard(mutex_);
    for (uint64_t session_id : missed) {
      if (sessions_.find(session_id) == sessions_.end()) continue;
      QueuePush(session_id, kScTalkRecentList, body);
    }
  }
}

SessionState* World::SessionForRole(int64_t role_id) {
  if (role_id == 0) return nullptr;
  for (auto& [session_id, session] : sessions_) {
    if (session.role_id == role_id) return &session;
  }
  return nullptr;
}

void World::WriteFriendRow(const Repository::ArenaRival& friend_role,
                           const Repository::FriendEnergy& state, SerBuffer* out) {
  // 22 fields in the exact order TK_FriendManager::parseFriend @0x1d722a8 reads
  // them. Defaults are what an offline role renders as: no avatar id, no 出生地,
  // no 今日收益, no 交配冷却.
  uint64_t power = 0;
  if (!friend_role.gers.empty()) {
    const GerProto* proto = catalog_->FindGer(friend_role.gers.front().first);
    if (proto != nullptr) {
      const BattleActor actor = MakeActor(*proto, friend_role.gers.front().second);
      power = actor.attack * 2 + actor.max_hp;
    }
  }
  out->WriteU32(static_cast<uint32_t>(friend_role.role_id));
  out->WriteU8(1);  // isMale：role 表没有性别列，好友行只要头像能画出来
  out->WriteU16(friend_role.level);
  out->WriteU8(0);  // title
  out->WriteString(friend_role.name);
  out->WriteU64(0);  // fightPower 高 64 位
  out->WriteU64(power);
  out->WriteU32(0);     // logoutTime
  out->WriteString("");  // location
  out->WriteU32(0);     // head
  out->WriteU32(0);     // matingCoolSecond
  out->WriteU32(0);     // monsterTID
  out->WriteU16(0);     // rank
  out->WriteU8(state.pending ? 1 : 0);   // canGiveEnergy
  out->WriteU8(state.sent ? 2 : 0);      // canSendEnergy: 2 = 今天送过了
  out->WriteU32(0);                      // sendTime
  out->WriteU32(0);                      // beginGold
  out->WriteU32(0);                      // endGold
  out->WriteU32(0);                      // beginBadge
  out->WriteU32(0);                      // endBadge
  out->WriteU16(0);                      // chapterID
  out->WriteU32(0);                      // monsterSkin
  out->WriteU16(0);                      // titleID
}

void World::WriteExploreFriendRow(const Repository::ArenaRival& friend_role,
                                  uint8_t can_add, SerBuffer* out) {
  // parseExploreFriend @0x1d7485c reads these 10 fields in order. The power
  // calculation matches WriteFriendRow so a searched role shows the same value
  // as its friend-list row.
  uint64_t power = 0;
  if (!friend_role.gers.empty()) {
    const GerProto* proto = catalog_->FindGer(friend_role.gers.front().first);
    if (proto != nullptr) {
      const BattleActor actor = MakeActor(*proto, friend_role.gers.front().second);
      power = actor.attack * 2 + actor.max_hp;
    }
  }
  out->WriteU32(static_cast<uint32_t>(friend_role.role_id));
  out->WriteU8(1);  // isMale: role 表没有性别列
  out->WriteU16(friend_role.level);
  out->WriteU8(0);  // title
  out->WriteString(friend_role.name);
  out->WriteU64(0);      // fightPower 高 64 位
  out->WriteU64(power);
  out->WriteU32(0);      // logoutTime
  out->WriteString("");  // location
  out->WriteU32(0);      // head
  out->WriteU8(can_add);
}

void World::OnFriendGetList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_friend_get_list 0x2db5 = `u8 type`. Two callers matter: TK_SceneLoading
  // asks for type 1 at every scene load, so the panel already has the data when
  // it opens, and PM_LayerFriend::init asks again on open.
  uint8_t type = 1;
  (void)in->ReadU8(&type);
  Role* role = RoleOf(session);
  out->WriteU8(type);
  if (role == nullptr || type != 1) {
    // type 2 is the 申请 list, which this server has no flow for: an empty list
    // keeps the tab quiet instead of printing rows the client cannot act on.
    out->WriteU16(0);
    out->WriteU8(0);
    out->WriteU8(kFriendEnergyDailyLimit);
    std::printf("[world] friend list type=%u role=0 rows=0\n", type);
    return;
  }
  const int64_t day = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  const auto states = repository_->LoadFriendEnergy(role->id, day);
  const std::vector<Repository::ArenaRival> roster =
      repository_->LoadArenaRivals(role->id);
  out->WriteU16(static_cast<uint16_t>(roster.size()));
  for (const Repository::ArenaRival& friend_role : roster) {
    const auto state_it = states.find(friend_role.role_id);
    WriteFriendRow(friend_role, state_it == states.end() ? Repository::FriendEnergy{}
                                                         : state_it->second,
                   out);
  }
  out->WriteU8(static_cast<uint8_t>(std::min<uint32_t>(
      role->DailyCounterValue(static_cast<uint32_t>(day), kDailyFriendClaim), 255)));
  out->WriteU8(kFriendEnergyDailyLimit);
  std::printf("[world] friend list type=%u role=%lld rows=%zu claimed=%u\n", type,
              static_cast<long long>(role->id), roster.size(),
              role->DailyCounterValue(static_cast<uint32_t>(day), kDailyFriendClaim));
}

void World::OnFriendGetAddList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_friend_get_add_list 0x2dba (empty body) -> 0x2dbb. The client's
  // TK_FriendManager::sc_friend_get_add_list @0x1d74d6c clears its add list
  // and calls parseExploreFriend @0x1d7485c, which reads `u16 n` followed by
  // n rows of {u32 roleID, u8 isMale, u16 level, u8 title, string name,
  // u128 fightPower, u32 logoutTime, string location, u32 head, u8 canAdd}.
  // Every other persisted role is already a friend in this model (see
  // OnFriendGetList), so there are no add candidates: send the count alone.
  (void)in;
  Role* role = RoleOf(session);
  out->WriteU16(0);
  std::printf("[world] friend add list role=%lld rows=0\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id));
}

void World::OnFriendExplore(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_friend_explore 0x2dc8 body: string (SerBuffer::Write = u16 length +
  // bytes) -> 0x2dc9 u16 n + n rows parseExploreFriend @0x1d7485c reads. Search
  // the persisted role names by substring; every other role is already a friend
  // in this model (OnFriendGetList), so canAdd is 0. Self is excluded by the
  // same LoadArenaRivals roster query.
  std::string query;
  const bool has_query = in->ReadString(&query);
  Role* role = RoleOf(session);
  std::vector<Repository::ArenaRival> matches;
  if (role != nullptr && has_query && !query.empty()) {
    const std::vector<Repository::ArenaRival> roster =
        repository_->LoadArenaRivals(role->id);
    for (const Repository::ArenaRival& row : roster) {
      if (row.name.find(query) != std::string::npos) matches.push_back(row);
    }
  }
  const size_t count = std::min<size_t>(matches.size(), 0xFFFFu);
  out->WriteU16(static_cast<uint16_t>(count));
  for (size_t i = 0; i < count; ++i) {
    WriteExploreFriendRow(matches[i], 0, out);
  }
  std::printf("[world] friend explore role=%lld query=%s rows=%zu\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              has_query ? query.c_str() : "", count);
}

void World::OnTitlebossDiscountTicketInfo(SessionState* session, SerBuffer* in,
                                          SerBuffer* out) {
  // cs_titleboss_discount_ticket_info 0x4895 body: u32 selector (all 11 client
  // callers pass 0) -> 0x4896. PM_ThemeBossManager::sc_titleboss_discount_ticket_info
  // @0x1d05310 reads a u32 scalar into manager+0x90, then two u16-counted lists
  // of {u64 ticketID, u32 dataID, u32 flag, u32 field3, u32 field4, u8 state}.
  // This server has no discount-ticket table or persisted tickets, so leave the
  // scalar at 0 and send both lists empty. Read-only, no pushes.
  uint32_t selector = 0;
  (void)in->ReadU32(&selector);
  Role* role = RoleOf(session);
  out->WriteU32(0);
  out->WriteU16(0);
  out->WriteU16(0);
  std::printf("[world] titleboss discount ticket info role=%lld selector=%u rows=0/0\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id),
              selector);
}

void World::OnPunchInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_punch_info 0x5cf9 (no body) -> 0x5cfa. PM_PunchManager::sc_punch_info
  // @0x1c94858 reads `u32 startTime, u32 endTime, u8 fightCount, u16 n1 +
  // {u64 roleID} rows, u16 n2 + {u32 monsterID, u8 p1, u8 p2, u8 visible}`.
  // No punch activity is modelled, so the event is closed and both arrays are
  // empty. Read-only, no pushes.
  Role* role = RoleOf(session);
  out->WriteU32(0);
  out->WriteU32(0);
  out->WriteU8(0);
  out->WriteU16(0);
  out->WriteU16(0);
  std::printf("[world] punch info role=%lld open=0 fights=0 ranks=0 icons=0\n",
              role == nullptr ? 0LL : static_cast<long long>(role->id));
}

void World::OnFriendSendEnergy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_friend_send_energy 0x2ddd = `u32 roleID`. Success is status 1 plus the
  // same id back (the client then paints "已送" on that row); 2 and 3 are the two
  // toasts it owns.
  uint32_t target = 0;
  (void)in->ReadU32(&target);
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kFriendSendNoRole);
    out->WriteU32(target);
    return;
  }
  const int64_t day = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  const uint32_t sent_today =
      role->DailyCounterValue(static_cast<uint32_t>(day), kDailyFriendSend);
  const auto states = repository_->LoadFriendEnergy(role->id, day);
  // "Is this role a friend" is the same question the list answers: the roster is
  // every other role row. No extra table lookup, and an id that is not in it is
  // exactly what status 3 is for.
  const std::vector<Repository::ArenaRival> roster =
      repository_->LoadArenaRivals(role->id);
  const bool known = std::any_of(roster.begin(), roster.end(),
                                 [target](const Repository::ArenaRival& row) {
                                   return row.role_id == static_cast<int64_t>(target);
                                 });
  uint8_t status = kFriendSendOk;
  const auto existing = states.find(static_cast<int64_t>(target));
  if (target == static_cast<uint32_t>(role->id)) {
    // The roster excludes me, so this has to be checked before `known`.
    status = kFriendSendRefused;
  } else if (!known) {
    status = kFriendSendNoRole;
  } else if ((existing != states.end() && existing->second.sent) ||
             sent_today >= kFriendEnergyDailyLimit) {
    status = kFriendSendRefused;
  } else {
    // The target may be offline: the pending flag goes into *his* owner row
    // without loading him (a claimable row is just an id pair).
    Repository::FriendEnergy mine =
        existing == states.end() ? Repository::FriendEnergy{} : existing->second;
    mine.sent = true;
    repository_->SetFriendEnergy(role->id, day, target, mine);
    const auto his_rows = repository_->LoadFriendEnergy(static_cast<int64_t>(target), day);
    const auto his_it = his_rows.find(role->id);
    Repository::FriendEnergy his =
        his_it == his_rows.end() ? Repository::FriendEnergy{} : his_it->second;
    his.pending = true;
    repository_->SetFriendEnergy(static_cast<int64_t>(target), day, role->id, his);
    role->AddDailyCounter(static_cast<uint32_t>(day), kDailyFriendSend, 1);
    repository_->SaveRole(*role);
    PushTaskChange(session, {kTaskConditionFriendSend}, /*boxes=*/false);
    // 0x2ddf tells the other side "somebody sent you energy" without a request of
    // its own; an offline target picks it up on the next list query.
    SessionState* online = SessionForRole(static_cast<int64_t>(target));
    if (online != nullptr) {
      SerBuffer push;
      push.WriteU32(static_cast<uint32_t>(role->id));
      QueuePush(online->id, kScFriendSendEnergyMe, push.raw());
    }
  }
  out->WriteU8(status);
  out->WriteU32(target);
  std::printf("[world] friend send role=%lld target=%u status=%u sentToday=%u\n",
              static_cast<long long>(role->id), target, status, sent_today);
}

std::vector<uint32_t> World::ClaimFriendEnergy(Role& role, int64_t day,
                                               const std::vector<uint32_t>& role_ids,
                                               bool all) {
  std::vector<uint32_t> claimed;
  auto states = repository_->LoadFriendEnergy(role.id, day);
  if (states.empty()) return claimed;
  uint32_t budget = role.DailyCounterValue(static_cast<uint32_t>(day), kDailyFriendClaim);
  RegenerateEnergy(&role, static_cast<int64_t>(std::time(nullptr)));
  for (const auto& [other_id, state] : states) {
    if (!state.pending) continue;
    if (!all && std::find(role_ids.begin(), role_ids.end(), other_id) == role_ids.end()) {
      continue;
    }
    if (budget >= kFriendEnergyDailyLimit) break;
    // No kEnergyCap clamp here: a gift may push the bar past the idle cap, the
    // same way cs_role_buy_energy does. The cap only governs regeneration.
    role.energy = static_cast<uint16_t>(role.energy + kFriendEnergyPerClaim);
    Repository::FriendEnergy mine = state;
    mine.pending = false;
    // Deliberately *not* setting `sent` here, even though the client's
    // sc_friend_give_energy also paints canSendEnergy = 2 on the claimed rows:
    // sending and claiming are independent gifts, and mirroring it would lock a
    // player out of sending back to whoever just sent them energy until tomorrow.
    repository_->SetFriendEnergy(role.id, day, other_id, mine);
    ++budget;
    claimed.push_back(static_cast<uint32_t>(other_id));
  }
  if (!claimed.empty()) {
    role.AddDailyCounter(static_cast<uint32_t>(day), kDailyFriendClaim,
                         static_cast<uint32_t>(claimed.size()));
    role.energy_updated_at = static_cast<int64_t>(std::time(nullptr));
    repository_->SaveRole(role);
  }
  return claimed;
}

void World::OnFriendGiveEnergy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_friend_give_energy 0x2de0 = `u16 n + n x u32 roleID`; the panel's 一键领取
  // (0x2de3) is answered with the same frame, which is why both land here.
  uint16_t count = 0;
  (void)in->ReadU16(&count);
  std::vector<uint32_t> wanted;
  for (uint16_t i = 0; i < count; ++i) {
    uint32_t role_id = 0;
    if (!in->ReadU32(&role_id)) break;
    wanted.push_back(role_id);
  }
  Role* role = RoleOf(session);
  std::vector<uint32_t> claimed;
  if (role != nullptr) {
    const int64_t day = LocalDay(static_cast<int64_t>(std::time(nullptr)));
    claimed = ClaimFriendEnergy(*role, day, wanted, false);
    out->WriteU8(kFriendGiveOk);
    out->WriteU16(static_cast<uint16_t>(claimed.size()));
    for (uint32_t role_id : claimed) out->WriteU32(role_id);
    out->WriteU8(static_cast<uint8_t>(std::min<uint32_t>(
        role->DailyCounterValue(static_cast<uint32_t>(day), kDailyFriendClaim), 255)));
    PushEnergy(session);
    std::printf("[world] friend give role=%lld want=%zu claimed=%zu energy=%u\n",
                static_cast<long long>(role->id), wanted.size(), claimed.size(),
                role->energy);
    return;
  }
  out->WriteU8(kFriendGiveOk);
  out->WriteU16(0);
  out->WriteU8(0);
}

void World::OnFriendSendAllEnergy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_friend_send_all_enargy 0x2de5 (empty body) -> 0x2de6 `u8 status, u16 n,
  // n x u32 roleID`. Status 1 = something went out, 0 = nothing left to send.
  (void)in;
  Role* role = RoleOf(session);
  std::vector<uint32_t> sent;
  if (role != nullptr) {
    const int64_t day = LocalDay(static_cast<int64_t>(std::time(nullptr)));
    const auto states = repository_->LoadFriendEnergy(role->id, day);
    const std::vector<Repository::ArenaRival> roster =
        repository_->LoadArenaRivals(role->id);
    uint32_t budget = role->DailyCounterValue(static_cast<uint32_t>(day), kDailyFriendSend);
    for (const Repository::ArenaRival& friend_role : roster) {
      if (budget >= kFriendEnergyDailyLimit) break;
      const auto state_it = states.find(friend_role.role_id);
      if (state_it != states.end() && state_it->second.sent) continue;
      Repository::FriendEnergy mine =
          state_it == states.end() ? Repository::FriendEnergy{} : state_it->second;
      mine.sent = true;
      repository_->SetFriendEnergy(role->id, day, friend_role.role_id, mine);
      const auto his_rows = repository_->LoadFriendEnergy(friend_role.role_id, day);
      Repository::FriendEnergy his =
          his_rows.count(role->id) == 0 ? Repository::FriendEnergy{} : his_rows.at(role->id);
      his.pending = true;
      repository_->SetFriendEnergy(friend_role.role_id, day, role->id, his);
      ++budget;
      sent.push_back(static_cast<uint32_t>(friend_role.role_id));
      SessionState* online = SessionForRole(friend_role.role_id);
      if (online != nullptr) {
        SerBuffer push;
        push.WriteU32(static_cast<uint32_t>(role->id));
        QueuePush(online->id, kScFriendSendEnergyMe, push.raw());
      }
    }
    if (!sent.empty()) {
      role->AddDailyCounter(static_cast<uint32_t>(day), kDailyFriendSend,
                            static_cast<uint32_t>(sent.size()));
      repository_->SaveRole(*role);
      PushTaskChange(session, {kTaskConditionFriendSend}, /*boxes=*/false);
    }
  }
  out->WriteU8(sent.empty() ? 0 : 1);
  out->WriteU16(static_cast<uint16_t>(sent.size()));
  for (uint32_t role_id : sent) out->WriteU32(role_id);
  std::printf("[world] friend send-all rows=%zu\n", sent.size());
}

void World::OnFriendGiveAllEnergy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  std::vector<uint32_t> claimed;
  if (role != nullptr) {
    const int64_t day = LocalDay(static_cast<int64_t>(std::time(nullptr)));
    claimed = ClaimFriendEnergy(*role, day, {}, true);
    PushEnergy(session);
  }
  out->WriteU8(kFriendGiveOk);
  out->WriteU16(static_cast<uint16_t>(claimed.size()));
  for (uint32_t role_id : claimed) out->WriteU32(role_id);
  const int64_t day = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  out->WriteU8(static_cast<uint8_t>(std::min<uint32_t>(
      role == nullptr ? 0 : role->DailyCounterValue(static_cast<uint32_t>(day),
                                                    kDailyFriendClaim),
      255)));
  std::printf("[world] friend give-all rows=%zu\n", claimed.size());
}

void World::OnTalkWorld(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_talk_world 0x3139 = `u8 channel, string text` (PM_TalkDataSource::
  // cs_talk_world @0x1cf40e0). Only the sender's own reply is status-only
  // (`sc_talk_world` @0x1cf41c4); the line itself travels as 0x3141 below.
  uint8_t channel = 0;
  std::string text;
  (void)in->ReadU8(&channel);
  if (!in->ReadString(&text)) text.clear();
  Role* role = RoleOf(session);
  uint8_t status = kTalkStatusOk;
  if (!TalkChannelKnown(channel)) {
    status = kTalkStatusBadChannel;
  } else if (text.empty()) {
    status = kTalkStatusEmpty;
  } else if (text.size() > kTalkTextMax) {
    status = kTalkStatusTooLong;
  } else if (channel == kTalkChannelGuild &&
             (role == nullptr || GuildOf(*role) == nullptr)) {
    status = kTalkStatusNoGuild;
  }
  if (status == kTalkStatusOk && role != nullptr) {
    TalkMessage message;
    message.channel = channel;
    message.role_name = role->name;
    message.role_id = static_cast<uint32_t>(role->id);
    message.head_id = 0;  // 本服没有头像 id（公会成员行同为零），客户端落默认头像
    message.timestamp = static_cast<uint64_t>(std::time(nullptr));
    message.text = text;
    message.location = 0;
    if (const Guild* guild = GuildOf(*role); guild != nullptr) {
      message.family_name = guild->name;
      // 客户端 PM_NodeMsgUnit 的 CCB 没有 m_pTitle，任何能查到模板的 id
      // 都会在 onResetWnd 里解引用空指针；先统一发“无称号”，把行本身跑通。
      message.family_title = kTalkNoTitle;
    }
    auto& ring = talk_ring_[channel];
    ring.push_back(std::move(message));
    while (ring.size() > kTalkRingSize) ring.pop_front();
    std::printf("[world] talk channel=%u role=%lld len=%zu ring=%zu\n", channel,
                static_cast<long long>(role->id), text.size(), ring.size());
  } else {
    std::printf("[world] talk rejected channel=%u status=%u len=%zu\n", channel,
                status, text.size());
  }
  out->WriteU8(status);
  if (status == kTalkStatusOk) PushTalkList(channel);
}

void World::OnTalkRecentList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_talk_recent_list 0x3140 = `u8 channel`; PM_TalkDataSource::onLoadingScene
  // asks for 1 and 2 at every scene load. Unknown channels are answered with an
  // empty list instead of a wrong one, so the panel just stays empty.
  (void)session;
  uint8_t channel = 0;
  (void)in->ReadU8(&channel);
  if (!TalkChannelKnown(channel)) {
    out->WriteU8(channel);
    out->WriteU16(0);
    std::printf("[world] talk history channel=%u unknown -> empty\n", channel);
    return;
  }
  out->WriteU8(channel);
  const auto& ring = talk_ring_[channel];
  out->WriteU16(static_cast<uint16_t>(ring.size()));
  for (const TalkMessage& message : ring) WriteTalkMessageRow(message, out);
  std::printf("[world] talk history channel=%u rows=%zu\n", channel, ring.size());
}

namespace {

// Remaining 飞机 challenges of today's row. A 购买 (cs_carlos_buy 0x39d5) adds one
// to the daily cap, which is why `bought` is part of the subtraction.
uint16_t KarosBattlesLeft(const Role::KarosState& state) {
  const uint32_t limit = kKarosBattlesPerDay + state.bought;
  return state.battles_used >= limit
             ? 0
             : static_cast<uint16_t>(limit - state.battles_used);
}

// One PM_Carlos_RankData row of sc_carlos_rank_list 0x3a02, field order from
// PM_Carlos_RankData::create @0x140ef58. `head`/`roleTitle`/`vip` stay 0 (the role
// table has no columns for them, same choice as the arena and friend rows) and the
// two win/loss counters stay 0 because this server does not track plane duels.
void WriteKarosRankRow(uint32_t role_id, const std::string& name, uint16_t level,
                       uint32_t score, uint32_t rank, SerBuffer* out) {
  out->WriteU32(role_id);
  out->WriteString(name);
  out->WriteU8(1);                 // isMale
  out->WriteU32(0);                // head
  out->WriteU8(0);                 // roleTitle
  out->WriteU16(level);
  out->WriteU64(score);
  out->WriteU32(0);                // winCount
  out->WriteU32(0);                // failCount
  out->WriteU32(0);                // equalCount
  out->WriteU32(rank);
  out->WriteU32(kKarosRankServerId);
  out->WriteU8(kKarosAircraftId);  // planeType: the 滑翔机 template, like every
                                   // row of 0x39e0/0x39ec (0 would crash the layer)
  out->WriteU8(0);                 // vip
}

}  // namespace

void World::OnKarosInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_info 0x39d7 has no body.
  // PM_KarosManager::sc_carlos_info @0x140ecf8:
  //   u16 canBattleTime (+0x240), u16 curBuyTimes, u16 buyLeft, u16 planeLevel
  //   (+0x1f8), u16 n + n x u32 **buy prices**, u32 winNeedRes (+0x1e4),
  //   u8 punishState (+0x212), u32 punishTime (+0x214).
  // The list is not a mine list (the mine map only arrives through 0x39e0): it
  // fills PM_KarosManager+0x100, which getNeedGold(idx) indexes with
  // getCurBuyTimes, so what the 买次数 button prints and charges is exactly this
  // ladder.
  Role* role = RoleOf(session);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  Role::KarosState state;
  if (role != nullptr) {
    state = role->KarosToday(LocalDay(static_cast<int64_t>(now)));
    // A mine whose ownSec ran out is no longer ours; drop it on read so the map
    // and the attack gate agree with the clock.
    if (state.mine != 0 && state.mine_until <= now) {
      state.mine = 0;
      state.mine_until = 0;
      role->karos.mine = 0;
      role->karos.mine_until = 0;
      role->karos_dirty = true;
    }
  }
  out->WriteU16(KarosBattlesLeft(state));
  out->WriteU16(state.bought);
  out->WriteU16(state.bought >= kKarosBuyMax
                    ? 0
                    : static_cast<uint16_t>(kKarosBuyMax - state.bought));
  out->WriteU16(state.plane_level);
  out->WriteU16(static_cast<uint16_t>(kKarosBuyPrices.size()));
  for (const uint32_t price : kKarosBuyPrices) out->WriteU32(price);
  out->WriteU32(kKarosWinNeedRes);  // 资源 target of the war HUD
  out->WriteU8(0);    // punishState
  out->WriteU32(0);   // punishTime
  std::printf("[world] karos info role=%lld battles=%u buy=%u/%u plane=%u mine=%u "
              "prices=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              KarosBattlesLeft(state), state.bought, kKarosBuyMax, state.plane_level,
              state.mine, kKarosBuyPrices.size());
  // The manager's special-plane map (0x140) and display type (+0x210) are only
  // filled by 0x3a33; the loading scene requests cs_carlos_info on every login,
  // so refreshing the state here is what makes an unlock survive a reconnect.
  if (role != nullptr) PushKarosPlaneState(session, *role, now);
}

void World::PushKarosPlaneState(SessionState* session, Role& role, uint32_t now) {
  Role::KarosState& state = role.karos;
  bool changed = false;
  for (auto it = state.plane_valid.begin(); it != state.plane_valid.end();) {
    const bool expired = it->second >= 0 && it->second <= static_cast<int64_t>(now);
    if (expired || catalog_->FindMegaAircraft(it->first) == nullptr) {
      it = state.plane_valid.erase(it);
      changed = true;
    } else {
      ++it;
    }
  }
  if (state.special_display_type != 0) {
    const auto it = state.plane_valid.find(state.special_display_type);
    if (it == state.plane_valid.end()) {
      state.special_display_type = 0;
      changed = true;
    }
  }
  if (changed) {
    role.karos_dirty = true;
    repository_->SaveRole(role);
  }
  SerBuffer body;
  body.WriteU16(static_cast<uint16_t>(state.plane_valid.size()));
  for (const auto& [plane_id, valid_time] : state.plane_valid) {
    body.WriteU8(static_cast<uint8_t>(plane_id));
    body.WriteU32(static_cast<uint32_t>(valid_time));
  }
  body.WriteU8(state.special_display_type);
  QueuePush(session->id, kScKarosPlaneState, body.raw());
}

void World::OnKarosPlaneSelect(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint8_t plane_id = 0;
  (void)in->ReadU8(&plane_id);
  Role* role = RoleOf(session);
  uint8_t status = kKarosPlaneSelectRejected;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  if (role != nullptr) {
    Role::KarosState& state =
        role->KarosToday(LocalDay(static_cast<int64_t>(now)));
    bool allowed = false;
    uint8_t special = 0;
    if (plane_id != 0 && catalog_->FindMegaAircraft(plane_id) != nullptr) {
      if (plane_id == state.plane_level) {
        allowed = true;
      } else {
        const auto it = state.plane_valid.find(plane_id);
        if (it != state.plane_valid.end() &&
            (it->second < 0 || it->second > static_cast<int64_t>(now))) {
          allowed = true;
          special = plane_id;
        }
      }
    }
    if (allowed) {
      state.special_display_type = special;
      role->karos_dirty = true;
      repository_->SaveRole(*role);
      status = kKarosPlaneSelectOk;
    }
  }
  out->WriteU8(status);
  if (role != nullptr && status == kKarosPlaneSelectOk) {
    PushKarosPlaneState(session, *role, now);
  }
  std::printf("[world] karos plane select role=%lld plane=%u status=%u special=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), plane_id,
              status, role == nullptr ? 0 : role->karos.special_display_type);
}

void World::OnKarosPlaneChange(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_plane_change_plane 0x3a31 carries a u64 item entity uid. The
  // client gets it from ItemManager::getItemEntityUID(itemID, 1), and this
  // server's bag uses itemID as the uid (see WriteItemBag).
  uint64_t item_uid = 0;
  (void)in->ReadU64(&item_uid);
  Role* role = RoleOf(session);
  uint8_t status = kKarosPlaneChangeNoItem;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  uint32_t item_id = item_uid <= 0xFFFFFFFFULL ? static_cast<uint32_t>(item_uid) : 0;
  uint16_t plane_id = 0;
  int64_t valid_time = 0;
  if (role != nullptr && item_id != 0) {
    Role::KarosState& state =
        role->KarosToday(LocalDay(static_cast<int64_t>(now)));
    const ItemStack* stack = role->FindItem(item_id);
    const MegaAircraftProto* craft = nullptr;
    const MegaAircraftCostProto* cost = nullptr;
    if (stack != nullptr && stack->count != 0) {
      for (const MegaAircraftProto& candidate : catalog_->mega_aircraft()) {
        if (candidate.id < 7) continue;  // 1..6 are the gold/diamond ladder
        for (const MegaAircraftCostProto& need : candidate.need) {
          // Gold/diamond upgrade rows also default limit to 0; only item keys
          // in the bag are unlock/rental keys.
          if (need.item_id == 20007 || need.item_id == 20008) continue;
          if (need.item_id == item_id) {
            craft = &candidate;
            cost = &need;
            break;
          }
        }
        if (craft != nullptr) break;
      }
    }
    if (stack == nullptr || stack->count == 0) {
      status = kKarosPlaneChangeNoItem;
    } else if (craft == nullptr || cost == nullptr) {
      status = kKarosPlaneChangeUnknownKey;
    } else if (stack->count < cost->num) {
      status = kKarosPlaneChangeNoItem;
    } else {
      auto it = state.plane_valid.find(craft->id);
      const int64_t old_valid = it == state.plane_valid.end() ? 0 : it->second;
      if (old_valid < 0) {
        status = kKarosPlaneChangeOwned;
      } else if (role->ConsumeItem(item_id, cost->num)) {
        // xml comment: limit 0 = 永久解锁, 1 = 暂时解锁 (the item descriptions
        // all say 租借时间7天), 2 = the season-reward/consumable keys whose
        // descriptions carry no expiry. Treat every non-1 key as permanent.
        if (cost->limit == 1) {
          const int64_t base = old_valid > static_cast<int64_t>(now)
                                   ? old_valid
                                   : static_cast<int64_t>(now);
          valid_time = base + kKarosPlaneRental7Days;
        } else {
          valid_time = kKarosPlanePermanent;
        }
        state.plane_valid[craft->id] = valid_time;
        plane_id = craft->id;
        status = kKarosPlaneChangeOk;
      } else {
        status = kKarosPlaneChangeNoItem;
      }
    }
  }
  out->WriteU8(status);
  if (role != nullptr && status == kKarosPlaneChangeOk) {
    role->karos_dirty = true;
    repository_->SaveRole(*role);
    PushItemCounts(session, {item_id});
    PushKarosPlaneState(session, *role, now);
  }
  std::printf("[world] karos plane change role=%lld uid=%llu item=%u plane=%u "
              "status=%u valid=%lld\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              static_cast<unsigned long long>(item_uid), item_id, plane_id, status,
              static_cast<long long>(valid_time));
}

namespace {

bool PlaneEquipItemAvailable(const Role& role, const Catalog& catalog, uint32_t item_id) {
  if (item_id == 0) return false;
  const ItemProto* proto = catalog.FindItem(item_id);
  if (proto == nullptr || proto->type != kPlaneEquipItemType) return false;
  const ItemStack* stack = role.FindItem(item_id);
  return stack != nullptr && stack->count != 0;
}

bool PlaneEquipItemUsed(const Role& role, uint32_t item_id) {
  for (const auto& [key, equipped] : role.karos.plane_equip) {
    (void)key;
    if (equipped == item_id) return true;
  }
  return false;
}

}  // namespace

void World::WritePlaneEquipInfo(const Role& role, SerBuffer* out) {
  // PM_NodePlaneEquipUnit::setData looks up the equipped item's plane icon in
  // xml/plane_equip_sign and passes the result straight to createSpriteFrame,
  // which strnlen's it without a null check. The table only has rows 6..55, so
  // reporting a slot row for template 1..5 lets the client equip there and die
  // on that null. Only templates with a sign row are equip-capable.
  std::vector<const MegaAircraftProto*> equip_crafts;
  for (const MegaAircraftProto& craft : catalog_->mega_aircraft()) {
    if (catalog_->FindPlaneEquipSign(craft.id) != nullptr) {
      equip_crafts.push_back(&craft);
    }
  }
  out->WriteU16(static_cast<uint16_t>(equip_crafts.size()));
  for (const MegaAircraftProto* craft_ptr : equip_crafts) {
    const MegaAircraftProto& craft = *craft_ptr;
    out->WriteU16(craft.id);
    out->WriteU16(kPlaneEquipSlots);
    for (uint8_t slot = 1; slot <= kPlaneEquipSlots; ++slot) {
      uint32_t item_id = 0;
      const auto it = role.karos.plane_equip.find({craft.id, slot});
      if (it != role.karos.plane_equip.end() &&
          PlaneEquipItemAvailable(role, *catalog_, it->second)) {
        item_id = it->second;
      }
      out->WriteU8(slot);
      out->WriteU8(kPlaneEquipSlotPresent);
      out->WriteU64(item_id);
    }
  }
}

void World::OnPlaneEquipInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU16(0);
    return;
  }
  // Drop rows whose bag stack vanished (consumed by another command). The slot
  // stays visible as empty because WritePlaneEquipInfo still emits all four.
  bool pruned = false;
  for (auto it = role->karos.plane_equip.begin(); it != role->karos.plane_equip.end();) {
    if (!PlaneEquipItemAvailable(*role, *catalog_, it->second) ||
        catalog_->FindMegaAircraft(it->first.first) == nullptr ||
        catalog_->FindPlaneEquipSign(it->first.first) == nullptr) {
      it = role->karos.plane_equip.erase(it);
      pruned = true;
    } else {
      ++it;
    }
  }
  if (pruned) {
    role->karos_dirty = true;
    repository_->SaveRole(*role);
  }
  WritePlaneEquipInfo(*role, out);
  std::printf("[world] plane equip info role=%lld rows=%zu\n",
              static_cast<long long>(role->id), role->karos.plane_equip.size());
}

void World::OnPlaneEquip(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint16_t plane_id = 0;
  uint16_t slot = 0;
  uint64_t item_uid = 0;
  uint16_t old_plane_id = 0;
  const bool parsed = in->ReadU16(&plane_id) && in->ReadU16(&slot) &&
                      in->ReadU64(&item_uid);
  const bool has_old_plane = in->ReadU16(&old_plane_id);
  (void)has_old_plane;
  Role* role = RoleOf(session);
  uint8_t status = kPlaneEquipRejected;
  uint32_t item_id = ResolvePlaneItemUid(item_uid);
  bool changed = false;
  if (parsed && role != nullptr && slot >= 1 && slot <= kPlaneEquipSlots &&
      catalog_->FindMegaAircraft(plane_id) != nullptr &&
      catalog_->FindPlaneEquipSign(plane_id) != nullptr && item_id != 0 &&
      PlaneEquipItemAvailable(*role, *catalog_, item_id)) {
    auto& equip = role->karos.plane_equip;
    const auto current = equip.find({plane_id, slot});
    const bool same_slot = current != equip.end() && current->second == item_id;
    if (same_slot) {
      status = kPlaneEquipOk;
    } else {
      for (auto it = equip.begin(); it != equip.end();) {
        if (it->second == item_id) {
          it = equip.erase(it);
        } else {
          ++it;
        }
      }
      equip[{plane_id, slot}] = item_id;
      role->karos_dirty = true;
      repository_->SaveRole(*role);
      status = kPlaneEquipOk;
      changed = true;
    }
  }
  out->WriteU8(status);
  if (status == kPlaneEquipOk) {
    out->WriteU16(plane_id);
    out->WriteU16(slot);
    out->WriteU64(item_id);
    if (changed && role != nullptr) {
      SerBuffer info;
      WritePlaneEquipInfo(*role, &info);
      QueuePrePush(session->id, kScPlaneEquipInfo, info.raw());
    }
  }
  std::printf("[world] plane equip role=%lld plane=%u slot=%u item=%u old_plane=%u "
              "status=%u changed=%d\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), plane_id, slot,
              item_id, old_plane_id, status, changed ? 1 : 0);
}

void World::OnPlaneDownEquip(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint16_t plane_id = 0;
  uint16_t slot = 0;
  const bool parsed = in->ReadU16(&plane_id) && in->ReadU16(&slot);
  Role* role = RoleOf(session);
  uint8_t status = kPlaneEquipRejected;
  uint64_t removed_uid = 0;
  if (parsed && role != nullptr && slot >= 1 && slot <= kPlaneEquipSlots &&
      catalog_->FindMegaAircraft(plane_id) != nullptr &&
      catalog_->FindPlaneEquipSign(plane_id) != nullptr) {
    auto& equip = role->karos.plane_equip;
    const auto it = equip.find({plane_id, slot});
    if (it == equip.end()) {
      status = kPlaneEquipOk;
    } else {
      removed_uid = it->second;
      equip.erase(it);
      role->karos_dirty = true;
      repository_->SaveRole(*role);
      status = kPlaneEquipOk;
    }
  }
  out->WriteU8(status);
  if (status == kPlaneEquipOk) {
    out->WriteU16(plane_id);
    out->WriteU16(slot);
    out->WriteU64(removed_uid);
    if (removed_uid != 0 && role != nullptr) {
      SerBuffer info;
      WritePlaneEquipInfo(*role, &info);
      QueuePrePush(session->id, kScPlaneEquipInfo, info.raw());
    }
  }
  std::printf("[world] plane down_equip role=%lld plane=%u slot=%u item=%llu status=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), plane_id, slot,
              static_cast<unsigned long long>(removed_uid), status);
}

void World::OnPlaneEquipComposeBatch(SessionState* session, SerBuffer* in,
                                     SerBuffer* out) {
  uint8_t mode = 0;
  uint64_t item_uid = 0;
  const bool parsed = in->ReadU8(&mode) && in->ReadU64(&item_uid);
  Role* role = RoleOf(session);
  uint32_t item_id = ResolvePlaneItemUid(item_uid);
  uint8_t status = kPlaneEquipComposeInvalid;
  uint32_t total_cost = 0;
  uint32_t total_groups = 0;

  struct ComposePlan {
    uint32_t source_id = 0;
    uint32_t target_id = 0;
    uint32_t groups = 0;
  };
  std::vector<ComposePlan> plans;

  if (parsed && role != nullptr && mode <= 1 && item_id != 0 &&
      PlaneEquipItemAvailable(*role, *catalog_, item_id) &&
      !PlaneEquipItemUsed(*role, item_id)) {
    const ItemProto* selected = catalog_->FindItem(item_id);
    const PlaneEquipCombineProto* selected_combine =
        catalog_->FindPlaneEquipCombine(item_id);
    if (selected != nullptr && selected->type == kPlaneEquipItemType &&
        selected_combine != nullptr &&
        catalog_->FindItem(item_id + 100) != nullptr) {
      if (mode == 0) {
        const ItemStack* stack = role->FindItem(item_id);
        const uint32_t count = stack == nullptr ? 0 : stack->count;
        if (count < 5) {
          status = kPlaneEquipComposeNotEnough;
        } else {
          plans.push_back(ComposePlan{item_id, item_id + 100, 1});
          status = kPlaneEquipOk;
        }
      } else {
        // mode 1: every Type-105 stack with the same Star/SubStar that has at
        // least one full set of five and is not currently equipped.
        for (const ItemStack& stack : role->items) {
          if (stack.count < 5 || PlaneEquipItemUsed(*role, stack.item_id)) continue;
          const ItemProto* proto = catalog_->FindItem(stack.item_id);
          const PlaneEquipCombineProto* combine =
              catalog_->FindPlaneEquipCombine(stack.item_id);
          if (proto == nullptr || proto->type != kPlaneEquipItemType ||
              combine == nullptr) {
            continue;
          }
          if (proto->star != selected->star || proto->sub_star != selected->sub_star) {
            continue;
          }
          if (catalog_->FindItem(stack.item_id + 100) == nullptr) continue;
          plans.push_back(
              ComposePlan{stack.item_id, stack.item_id + 100, stack.count / 5});
        }
        if (plans.empty()) {
          status = kPlaneEquipComposeNotEnough;
        } else {
          status = kPlaneEquipOk;
        }
      }
      if (status == kPlaneEquipOk) {
        uint64_t cost = 0;
        uint64_t groups = 0;
        for (const ComposePlan& plan : plans) {
          const PlaneEquipCombineProto* combine =
              catalog_->FindPlaneEquipCombine(plan.source_id);
          if (combine == nullptr) {
            status = kPlaneEquipComposeInvalid;
            break;
          }
          cost += static_cast<uint64_t>(combine->coin_use) * plan.groups;
          groups += plan.groups;
        }
        if (status == kPlaneEquipOk) {
          if (role->gold < 0 ||
              static_cast<uint64_t>(role->gold) < cost) {
            status = kPlaneEquipComposeNoGold;
          } else {
            total_cost = static_cast<uint32_t>(cost);
            total_groups = static_cast<uint32_t>(groups);
          }
        }
      }
    }
  }

  if (status == kPlaneEquipOk && role != nullptr) {
    std::vector<uint32_t> consumed_ids;
    std::map<uint32_t, uint32_t> produced;
    for (const ComposePlan& plan : plans) {
      role->ConsumeItem(plan.source_id, plan.groups * 5);
      consumed_ids.push_back(plan.source_id);
      produced[plan.target_id] += plan.groups;
    }
    role->gold -= static_cast<int64_t>(total_cost);
    std::vector<RewardEntry> rewards;
    for (const auto& [target_id, count] : produced) {
      RewardEntry entry;
      entry.type = 1;
      entry.value = target_id;
      entry.count = count;
      rewards.push_back(entry);
    }
    const GrantedRewards granted = GrantRewards(role, rewards);
    repository_->SaveRole(*role);
    PushCurrency(session, true);
    // Both the consumed source stacks and the produced Type-105 rows change;
    // 0x2976 can only overwrite one count and 0x297b only delete one uid, so
    // rebuild the whole bag before the reply (the panel's 0x5b0e handler reads
    // ItemManager arrays immediately on status 0).
    (void)consumed_ids;
    (void)granted;
    PushBagRefresh(session, /*pre_push=*/true);
  }

  out->WriteU8(status);
  std::printf("[world] plane compose role=%lld mode=%u item=%u groups=%u cost=%u "
              "status=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), mode, item_id,
              total_groups, total_cost, status);
}

void World::OnKarosSign(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_sign 0x39d1 has no body.
  // sc_carlos_sign is parsed twice: PM_KarosManager::sc_carlos_sign @0x140c0c8
  // reads `u8 status` + `u32 canBattleTime` (+0x240), and PM_LayerKarosSign's own
  // handler @0x1755xxx reads the u8 and toggles its two buttons. Status 0 is
  // 报名成功 (text 20000429); 5/6/7 are the only other statuses with real text.
  Role* role = RoleOf(session);
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  Role::KarosState state;
  uint8_t status = kKarosSignOk;
  if (role == nullptr) {
    status = kKarosSignNoBattle;
  } else {
    state = role->KarosToday(today);
    if (state.sign != 0) {
      status = kKarosSignAlready;
    } else if (KarosBattlesLeft(state) == 0) {
      status = kKarosSignNoBattle;
    } else {
      role->karos.sign = 1;
      role->karos_dirty = true;
      role->AddDailyCounter(today, kDailyKarosJoin, 1);
      state.sign = 1;
      repository_->SaveRole(*role);
    }
  }
  out->WriteU8(status);
  out->WriteU32(KarosBattlesLeft(state));
  if (status == kKarosSignOk) {
    PushTaskChange(session, {kTaskConditionKarosJoin}, /*boxes=*/false);
  }
  std::printf("[world] karos sign role=%lld status=%u battles=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), status,
              KarosBattlesLeft(state));
}

void World::OnKarosAttack(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_attack 0x39e8 = `u32 roleID, u32 serverID, u8 targetID`
  // (PM_NodeKarosAirCraft::onFightClick sends the enemy plane's roleID/serverID
  // and its targetID, i.e. the mine that plane sits on).
  uint32_t target_role = 0;
  uint32_t target_server = 0;
  uint8_t target_mine = 0;
  if (!in->ReadU32(&target_role)) target_role = 0;
  if (!in->ReadU32(&target_server)) target_server = 0;
  if (!in->ReadU8(&target_mine)) target_mine = 0;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kKarosAttackNotSigned);
    return;
  }
  const uint32_t now_sec = static_cast<uint32_t>(std::time(nullptr));
  const uint32_t today = LocalDay(static_cast<int64_t>(now_sec));
  Role::KarosState& state = role->KarosToday(today);
  const KarosMineProto* mine = catalog_->FindKarosMine(target_mine);
  // sc_carlos_attack's parser (PM_LayerKarosRab::onServerMsgRecv, case 0x39e9)
  // only reads the u16 + fight block for `(byte)(status - 1) < 2`; every other
  // status shows a message and leaves the buffer alone.
  if (state.sign == 0) {
    out->WriteU8(kKarosAttackNotSigned);
    std::printf("[world] karos attack role=%lld rejected=not_signed\n",
                static_cast<long long>(role->id));
    return;
  }
  if (KarosBattlesLeft(state) == 0) {
    out->WriteU8(kKarosAttackNoBattle);
    std::printf("[world] karos attack role=%lld rejected=no_battle\n",
                static_cast<long long>(role->id));
    return;
  }
  if (mine == nullptr) {
    out->WriteU8(kKarosAttackBadTarget);
    std::printf("[world] karos attack role=%lld rejected=bad_target mine=%u\n",
                static_cast<long long>(role->id), target_mine);
    return;
  }
  if (state.mine == target_mine) {
    // The client's own mine cannot be attacked; PM_NodeAirPlaneIcon greys the
    // node anyway, so this only protects a hand-crafted frame.
    out->WriteU8(kKarosAttackBadTarget);
    std::printf("[world] karos attack role=%lld rejected=own_mine mine=%u\n",
                static_cast<long long>(role->id), target_mine);
    return;
  }

  // The defender is this server's own NPC: xml/mineresource gives the mine a tier
  // (1..3) and there is no other role sitting on it. Its level is `tier * 2 + 1`
  // capped by the attacker's front spirit, the same "always beatable" rule the
  // 龙穴 islands use, so a fresh role can still take one mine.
  BattleActor player;
  if (const Ger* ger = FirstFieldedGer(*role); ger != nullptr) {
    if (const GerProto* proto = catalog_->FindGer(ger->type_id)) {
      player = MakePlayerActor(*catalog_, *role, *proto, ger->level,
                               ger->intelligence_lv);
    }
  }
  if (player.max_hp == 0) {
    player.name = role->name;
    player.level = role->level == 0 ? 1 : role->level;
    player.max_hp = 200 + 40u * player.level;
    player.hp = player.max_hp;
    player.attack = 40 + 8u * player.level;
    player.speed = player.attack;
    player.type_id = kKarosEnemyType;
  }
  const uint16_t enemy_level = static_cast<uint16_t>(std::min<uint32_t>(
      static_cast<uint32_t>(mine->size) * 2 + 1, player.level == 0 ? 1 : player.level));
  const BattleActor enemy = MakeEnemy(*catalog_, kKarosEnemyType, enemy_level);
  const BattleTeam player_team = MakePlayerTeam(*catalog_, *role);
  const BattleTeam enemy_team = MakeEnemyTeam(enemy);
  const bool team_battle = UseTeamBattle(player_team, enemy_team);
  const uint64_t seed = (static_cast<uint64_t>(role->id) << 32) ^ (++karos_fights_);
  BattleResult result;
  if (team_battle) {
    result = ResolveTeamBattle(player_team, enemy_team, seed, 0, 0,
                               &skill_catalog_);
  } else {
    result = ResolveBattle(player, enemy, seed, 0, 0);
  }
  uint32_t damage_dealt = 0;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor == 0) damage_dealt += entry.damage;
  }
  damage_dealt = std::min<uint32_t>(damage_dealt, enemy.max_hp);
  if (damage_dealt == 0) damage_dealt = 1;

  ++state.battles_used;
  ++state.attack;
  uint32_t reward_gold = 0;
  if (result.win) {
    state.damage += damage_dealt;
    state.mine = target_mine;
    state.mine_until = now_sec + kKarosMineOwnSeconds;
    reward_gold = damage_dealt / kKarosGoldPerDamage;
    role->gold += static_cast<int64_t>(reward_gold);
  }
  role->karos_dirty = true;
  repository_->SaveRole(*role);

  // Reply, in the order case 0x39e9 reads it: `u8 status` (1 win / 2 lose), `u16`
  // (read into a local and dropped; the client draws the background from its own
  // selected mine node), then the structDatas fight block.
  out->WriteU8(result.win ? kKarosAttackWin : kKarosAttackLose);
  out->WriteU16(target_mine);
  if (team_battle) {
    WriteTeamStructDatas(out, player_team, enemy_team, result);
  } else {
    WriteStructDatas(out, player, enemy, result, damage_dealt, enemy.max_hp,
                     result.win);
  }
  if (reward_gold != 0) PushCurrency(session);
  std::printf("[world] karos attack role=%lld target=%u/%u mine=%u tier=%u win=%d "
              "rounds=%u damage=%u gold=%u battles=%u/%u mineUntil=%u\n",
              static_cast<long long>(role->id), target_role, target_server, target_mine,
              mine->size, result.win ? 1 : 0, result.rounds, damage_dealt, reward_gold,
              state.battles_used, kKarosBattlesPerDay, state.mine_until);
}

void World::OnKarosUnrequest(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_unrequest 0x39ff has no body.
  // sc_carlos_unrequest 0x3a00 = one u8: 0 clears the sign-up and prints 20000430,
  // 1 clears it silently. Both take the setIsSign(0) branch in PM_KarosManager.
  Role* role = RoleOf(session);
  uint8_t status = kKarosUnrequestIdle;
  if (role != nullptr) {
    Role::KarosState& state =
        role->KarosToday(LocalDay(static_cast<int64_t>(std::time(nullptr))));
    if (state.sign != 0) {
      state.sign = 0;
      role->karos_dirty = true;
      repository_->SaveRole(*role);
      status = kKarosUnrequestOk;
    }
  }
  out->WriteU8(status);
  std::printf("[world] karos unrequest role=%lld status=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), status);
}

namespace {

uint16_t KarosAircraftSpeed(const Catalog& catalog, const Role& role);

// PM_Carlos_Player::update @0x140c860, one row of the 飞机 battlefield. Both 0x39e0
// (the other players) and 0x39e5 (my own plane) carry it, so the writer is shared:
//   u32 roleID, u32 serverID, u16 startX/10, u16 startY/10, u16 endX/10,
//   u16 endY/10, u8 fly, u8 type, u8 targetID, u8 blood, u32 rebornSec,
//   string name, u32 startSec, u128 power, u16 level, u16 speed/10,
//   u16 n + n x {u32 key, u32 value}.
// Positions are map units x10 (the reader divides by 10 as an unsigned value, so
// the layout must stay non-negative; see kKarosMineSpots in world.hpp).
void WriteCarlosPlayerPart(SerBuffer* out, const Catalog& catalog, const Role& role,
                          uint16_t start_x, uint16_t start_y, uint16_t end_x,
                          uint16_t end_y, uint8_t target_id, uint32_t start_sec) {
  out->WriteU16(static_cast<uint16_t>(start_x * 10));
  out->WriteU16(static_cast<uint16_t>(start_y * 10));
  out->WriteU16(static_cast<uint16_t>(end_x * 10));
  out->WriteU16(static_cast<uint16_t>(end_y * 10));
  // The aircraft template id, not a flight flag (see kKarosAircraftId).
  const MegaAircraftProto* craft =
      catalog.FindMegaAircraft(role.karos.plane_level);
  out->WriteU8(craft == nullptr ? kKarosAircraftId
                                : static_cast<uint8_t>(craft->id));
  out->WriteU8(kKarosPlayerTypeAttacker);
  out->WriteU8(target_id);
  out->WriteU8(kKarosPlaneBlood);
  out->WriteU32(0);  // rebornSec
  out->WriteString(role.name);
  out->WriteU32(start_sec);
  out->WriteU64(0);  // power, high half
  out->WriteU64(FightPowerOf(catalog, role));
  out->WriteU16(role.level);
  out->WriteU16(static_cast<uint16_t>(KarosAircraftSpeed(catalog, role) * 10));
  out->WriteU16(0);  // attribute table (the u8-keyed map is only ever cleared)
}

// The full row is the key pair plus the part above; sc_carlos_self 0x39e5 and the
// players list of sc_carlos_update 0x39ec differ only in that prefix.
void WriteCarlosPlayerRow(SerBuffer* out, const Catalog& catalog, const Role& role,
                          uint16_t start_x, uint16_t start_y, uint16_t end_x,
                          uint16_t end_y, uint8_t target_id, uint32_t start_sec) {
  out->WriteU32(static_cast<uint32_t>(role.id));
  out->WriteU32(1);  // serverID, the same zone id the rest of the server reports
  WriteCarlosPlayerPart(out, catalog, role, start_x, start_y, end_x, end_y, target_id,
                        start_sec);
}

// PM_Carlos_Mine::update @0x140dc28, 27 bytes: u8 targID, u8 owner, u8 attackerNum,
// u8 defenderNum, u32 gas, u32 nowGas, u32 aGas, u32 dGas, u32 ownSec,
// u16 posX/10, u16 posY/10. owner 1 = 已占领 and ownSec is the deadline that
// PM_NodeResoucePoint::whenTickOver counts down.
// PM_Carlos_Mine::updatePart @0x14108xxx: the same 26 bytes as the row below
// without its leading targID. `mine` marks the point as ours, `a_gas` is the
// attacker's collected resource (what the HUD's 资源 bar sums).
void WriteCarlosMinePart(SerBuffer* out, bool mine, uint32_t a_gas,
                         uint32_t own_sec) {
  out->WriteU8(mine ? kKarosOwnerMine : kKarosOwnerFree);
  out->WriteU8(mine ? 1 : 0);  // attackerNum: my plane sits on my own mine
  out->WriteU8(1);             // defenderNum: every mine keeps its NPC guard
  out->WriteU32(kKarosMineGas);
  out->WriteU32(0);  // nowGas
  out->WriteU32(a_gas);
  out->WriteU32(0);  // dGas
  out->WriteU32(mine ? own_sec : 0);
  out->WriteU16(0);  // posX, already known to the client
  out->WriteU16(0);  // posY
}

void WriteCarlosMineRow(SerBuffer* out, const KarosMineSpot& spot, bool mine,
                        uint32_t a_gas, uint32_t own_sec) {
  out->WriteU8(spot.targ_id);
  out->WriteU8(mine ? kKarosOwnerMine : kKarosOwnerFree);
  out->WriteU8(mine ? 1 : 0);  // attackerNum: my plane sits on my own mine
  out->WriteU8(1);             // defenderNum: every mine keeps its NPC guard
  out->WriteU32(kKarosMineGas);
  out->WriteU32(0);  // nowGas
  out->WriteU32(a_gas);
  out->WriteU32(0);  // dGas
  out->WriteU32(mine ? own_sec : 0);
  out->WriteU16(static_cast<uint16_t>(spot.x * 10));
  out->WriteU16(static_cast<uint16_t>(spot.y * 10));
}

// The mine map is a compile-time table (see kKarosMineSpots in world.hpp).
const KarosMineSpot* FindKarosSpot(uint8_t targ_id) {
  for (const KarosMineSpot& spot : kKarosMineSpots) {
    if (spot.targ_id == targ_id) return &spot;
  }
  return nullptr;
}

// The current aircraft template's speed, falling back to the 滑翔机 when the
// table is unavailable (e.g. a partial decode tree in a unit test).
uint16_t KarosAircraftSpeed(const Catalog& catalog, const Role& role) {
  if (const MegaAircraftProto* craft =
          catalog.FindMegaAircraft(role.karos.plane_level);
      craft != nullptr && craft->speed != 0) {
    return craft->speed;
  }
  return kKarosPlaneSpeed;
}

// Seconds of flight between two map points at the current aircraft's speed,
// floored so a hop between neighbouring mines still animates.
uint32_t KarosTravelSeconds(uint16_t from_x, uint16_t from_y, uint16_t to_x,
                            uint16_t to_y, uint16_t speed) {
  const double dx = static_cast<double>(to_x) - static_cast<double>(from_x);
  const double dy = static_cast<double>(to_y) - static_cast<double>(from_y);
  const double seconds = std::sqrt(dx * dx + dy * dy) /
                         static_cast<double>(speed == 0 ? kKarosPlaneSpeed : speed);
  const uint32_t rounded = static_cast<uint32_t>(std::ceil(seconds));
  return std::max(kKarosTravelMinSeconds, rounded);
}

// One resolved skill row of sc_carlos_self 0x39e5 / sc_carlos_use_plane_skill
// 0x3a09. Ownership is derived from the Type-105 unlock items in xml/item
// (23101..23415: level digit * 100 + family suffix); the highest unlocked
// level of each family wins, families are kept in suffix order and at most
// four slots are exposed because PM_LayerKarosMain creates four buttons.
struct KarosSkillRow {
  uint8_t pos = 0;
  uint16_t skill_id = 0;
  uint32_t use_time = 0;
  uint16_t cd = 0;
};

std::vector<KarosSkillRow> KarosSkillRows(const Catalog& catalog, Role& role,
                                          uint32_t now) {
  std::array<uint8_t, 16> best_level{};
  for (const ItemStack& item : role.items) {
    if (item.count == 0 || item.item_id < kKarosSkillItemMin ||
        item.item_id > kKarosSkillItemMax) {
      continue;
    }
    const uint32_t level = (item.item_id / 100) % 10;
    const uint32_t family = item.item_id % 100;
    if (level < 1 || level > 4 || family < 1 || family > 15) continue;
    if (level > best_level[family]) {
      best_level[family] = static_cast<uint8_t>(level);
    }
  }
  auto& cooldowns = role.karos.plane_skill_cd;
  std::vector<KarosSkillRow> rows;
  for (uint32_t family = 1; family <= 15; ++family) {
    if (best_level[family] == 0) continue;
    const uint16_t skill_id =
        static_cast<uint16_t>(best_level[family] * 1000 + family);
    const AirplaneSkillProto* skill = catalog.FindAirplaneSkill(skill_id);
    if (skill == nullptr) continue;
    if (rows.size() >= kKarosMaxSkillSlots) break;
    const uint8_t pos = static_cast<uint8_t>(rows.size() + 1);
    uint32_t use_time = 0;
    const auto it = cooldowns.find(skill_id);
    if (it != cooldowns.end()) {
      use_time = it->second;
      if (use_time <= now) {
        cooldowns.erase(it);
        role.karos_dirty = true;
        use_time = 0;
      }
    }
    rows.push_back(KarosSkillRow{pos, skill_id, use_time, skill->skill_cd});
  }
  return rows;
}

// Resource this role has collected from `targ_id`, in the same units as
// kKarosWinNeedRes: only the mine we stand on fills, at kKarosGasPerSecond.
uint32_t KarosCollected(const KarosPlaneState& plane, uint8_t targ_id,
                        uint32_t now) {
  if (plane.at_mine == 0 || plane.at_mine != targ_id || plane.arrived_at == 0) {
    return 0;
  }
  const uint32_t elapsed = now > plane.arrived_at ? now - plane.arrived_at : 0;
  return std::min(kKarosMineGas, elapsed * kKarosGasPerSecond);
}

// End of the current local quarter, matching OnKarosRankList's YYYY/Q header.
// 0x3a05 stores this into PM_KarosManager+0x20c for the season countdown.
uint32_t KarosSeasonEndUnix(std::time_t now_sec) {
  std::tm local{};
  localtime_r(&now_sec, &local);
  std::tm end = local;
  end.tm_mon = (local.tm_mon / 3 + 1) * 3;  // Jan..Mar -> April, etc.
  end.tm_mday = 1;
  end.tm_hour = 0;
  end.tm_min = 0;
  end.tm_sec = 0;
  end.tm_isdst = -1;
  std::time_t end_sec = std::mktime(&end);
  if (end_sec <= now_sec) end_sec = now_sec + 86400;
  return static_cast<uint32_t>(end_sec);
}

}  // namespace

KarosPlaneState& World::KarosPlane(const Role& role) {
  auto it = karos_planes_.find(role.id);
  if (it == karos_planes_.end()) {
    it = karos_planes_.emplace(role.id, KarosPlaneState{}).first;
  }
  return it->second;
}

void World::PushKarosSelf(SessionState* session) {
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  const KarosPlaneState& plane = KarosPlane(*role);
  const KarosMineSpot* spot = FindKarosSpot(plane.target);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const std::vector<KarosSkillRow> skills = KarosSkillRows(*catalog_, *role, now);
  if (role->karos_dirty) repository_->SaveRole(*role);
  // The flight is start -> end over distance / speed counted from startSec
  // (PM_NodeKarosAirCraft::ticktime), so a landed plane sends start == end and the
  // node's own tick fires cs_carlos_mine_detail at once.
  SerBuffer body;
  WriteCarlosPlayerRow(&body, *catalog_, *role, plane.x, plane.y,
                       spot == nullptr ? plane.x : spot->x,
                       spot == nullptr ? plane.y : spot->y, plane.target, now);
  body.WriteU16(static_cast<uint16_t>(skills.size()));
  for (const KarosSkillRow& skill : skills) {
    body.WriteU8(skill.pos);
    body.WriteU16(skill.skill_id);
    body.WriteU32(skill.use_time);
    body.WriteU16(skill.cd);
  }
  QueuePush(session->id, kScKarosSelf, body.raw());
}

// sc_carlos_update 0x39ec clears both of PM_KarosManager's row arrays
// (CCArray::removeAllObjects on +0x128 players and +0x130 mines) before it re-adds
// what the frame carries, so a partial body does not patch one row - it deletes the
// rest of the map's state. Every 0x39ec this server sends therefore repeats the
// whole board: my plane plus all five mines.
std::vector<uint8_t> World::KarosUpdateBody(Role& role, uint32_t now) {
  const KarosPlaneState& plane = KarosPlane(role);
  const KarosMineSpot* spot = FindKarosSpot(plane.target);
  Role::KarosState& state = role.KarosToday(LocalDay(static_cast<int64_t>(now)));
  SerBuffer body;
  body.WriteU16(1);  // players: me, so the layer calls upDatePlane()
  body.WriteU32(static_cast<uint32_t>(role.id));
  body.WriteU32(1);
  WriteCarlosPlayerPart(&body, *catalog_, role, plane.x, plane.y,
                        spot == nullptr ? plane.x : spot->x,
                        spot == nullptr ? plane.y : spot->y, plane.target, now);
  body.WriteU16(static_cast<uint16_t>(kKarosMineSpots.size()));
  for (const KarosMineSpot& mine : kKarosMineSpots) {
    const bool ours = state.mine != 0 && state.mine == mine.targ_id;
    const uint32_t gas = ours && plane.at_mine == mine.targ_id
                             ? KarosCollected(plane, mine.targ_id, now)
                             : 0;
    body.WriteU8(mine.targ_id);
    WriteCarlosMinePart(&body, ours, gas, ours ? state.mine_until : 0);
  }
  return body.raw();
}

void World::PushKarosUpdate(SessionState* session) {
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  QueuePush(session->id, kScKarosUpdate, KarosUpdateBody(*role, now));
}

void World::PushKarosCollectionTick() {
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  // Frames are built under mutex_ and written outside it: a write can block on a
  // full socket, and the tick loop must not hold the world lock while it does.
  std::vector<std::pair<TimedPushWriter, std::vector<uint8_t>>> outgoing;
  {
    std::lock_guard<std::mutex> guard(mutex_);
    for (auto& [session_id, session] : sessions_) {
      const auto writer_it = timed_pushes_.find(session_id);
      if (writer_it == timed_pushes_.end() || !writer_it->second) continue;
      Role* role = RoleOf(&session);
      if (role == nullptr) continue;
      // Do not create plane state here: a role that never entered the war map has
      // nothing to announce, and KarosPlane() would give it a session entry.
      const auto plane_it = karos_planes_.find(role->id);
      if (plane_it == karos_planes_.end()) continue;
      KarosPlaneState& plane = plane_it->second;
      // A hop the client never closed lands here. The only arrival signal the client
      // sends is PM_NodeKarosAirCraft::ticktime -> cs_carlos_mine_detail 0x39e2, and
      // that node stops ticking once the war layer is torn down (or the packet is
      // lost), which used to leave the plane circling a mine it had already reached.
      // The server knows when the hop was due, so it finishes it itself.
      if (plane.at_mine == 0 && plane.arrive_at != 0 && now >= plane.arrive_at) {
        (void)KarosArriveIfDue(role, now);
      }
      if (plane.at_mine == 0) continue;
      const uint8_t mine_id = plane.at_mine;
      Role::KarosState& state = role->KarosToday(LocalDay(static_cast<int64_t>(now)));
      // The 60 s window is what makes a capture real. Once it is over (or the day
      // rolled over, or an attack took the mine) the plane no longer holds it, so
      // the row goes back to free whether or not the client ever asks again.
      const bool expired = state.mine != mine_id || state.mine_until <= now;
      if (expired) {
        plane.at_mine = 0;
        plane.arrived_at = 0;
        if (state.mine == mine_id) {
          state.mine = 0;
          state.mine_until = 0;
          role->karos_dirty = true;
        }
      } else if (KarosCollected(plane, mine_id, now) >= kKarosMineGas) {
        continue;  // full: the rows stopped changing
      }
      const uint32_t gas = expired ? 0 : KarosCollected(plane, mine_id, now);
      // The tick runs every second, so only every tenth second (and each expiry) gets
      // a line - a line per second would bury everything else in the log.
      if (expired || gas % (kKarosGasPerSecond * 10) == 0) {
        std::printf("[world] karos collect push role=%lld mine=%u gas=%u expired=%d\n",
                    static_cast<long long>(role->id), mine_id, gas, expired ? 1 : 0);
      }
      outgoing.emplace_back(writer_it->second, KarosUpdateBody(*role, now));
    }
  }
  for (auto& [writer, payload] : outgoing) {
    Frame frame;
    frame.cmd = kScKarosUpdate;
    frame.payload = std::move(payload);
    // A dead socket makes the writer return false; it keeps returning false, and
    // CloseSession drops the entry when the IO thread notices the peer is gone.
    (void)writer(EncodeResponseFrame(frame));
  }
}

void World::OnKarosWarBaseInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_war_base_info 0x39df has no body.
  // This is the frame that opens the plane war: PM_KarosManager::sc_carlos_war_base_info
  // sets isInWar when status is 1 and schedules PM_KarosManager::toShowTip, which
  // creates PM_LayerKarosOpen 0.5 s later; that layer asks 0x39e4 and creates
  // PM_LayerKarosMain on 0x39e5. The client also sends 0x39df from
  // TK_SceneLoading::initDataOnFrame, so status must stay 0 unless the role is
  // actually signed up - otherwise every scene load would reopen the overlay.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(0);
    return;  // not logged in: an empty status byte is enough for the probe
  }
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  Role::KarosState& live = role->KarosToday(LocalDay(static_cast<int64_t>(now)));
  if (live.mine != 0 && live.mine_until <= now) {
    // An expired capture is no longer ours: clearing it here keeps the map's
    // owner byte and the attack gate in step with the clock.
    live.mine = 0;
    live.mine_until = 0;
    role->karos_dirty = true;
  }
  const Role::KarosState& state = live;
  const bool in_war = state.sign != 0;
  out->WriteU8(in_war ? 1 : 0);
  out->WriteU32(in_war ? now + kKarosWarSeconds : 0);
  out->WriteU16(static_cast<uint16_t>(kKarosAttackerPosX * 10));
  out->WriteU16(static_cast<uint16_t>(kKarosAttackerPosY * 10));
  out->WriteU16(static_cast<uint16_t>(kKarosDefenderPosX * 10));
  out->WriteU16(static_cast<uint16_t>(kKarosDefenderPosY * 10));
  const KarosPlaneState& plane = KarosPlane(*role);
  out->WriteU16(static_cast<uint16_t>(kKarosMineSpots.size()));
  for (const KarosMineSpot& spot : kKarosMineSpots) {
    const bool mine = state.mine != 0 && state.mine == spot.targ_id;
    WriteCarlosMineRow(out, spot, mine, KarosCollected(plane, spot.targ_id, now),
                       mine ? state.mine_until : 0);
  }
  // The players list is not "everyone else": PM_LayerKarosMain::init walks the
  // manager's player map (+0xa0, filled from here) and creates one
  // PM_NodeKarosAirCraft per row, then looks my own key up in that map to mark the
  // node as ours. Sending zero players therefore hides my plane from the map - the
  // mines still render (they are their own list) but nothing flies. So the war map
  // reports exactly one craft: mine, at the position it currently holds.
  out->WriteU16(1);
  const KarosMineSpot* heading = FindKarosSpot(plane.target);
  WriteCarlosPlayerRow(out, *catalog_, *role, plane.x, plane.y,
                       heading == nullptr ? plane.x : heading->x,
                       heading == nullptr ? plane.y : heading->y, plane.target, now);
  // No bomb: the war map is a one-plane session, and every mine's guard is an NPC
  // the attack command resolves server-side.
  out->WriteU16(0);
  std::printf("[world] karos war role=%lld inWar=%d end=%u mines=%zu mine=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), in_war ? 1 : 0,
              in_war ? now + kKarosWarSeconds : 0, kKarosMineSpots.size(), state.mine);
}

void World::OnKarosSelf(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_self 0x39e4 has no body.
  // sc_carlos_self @0x140b8ac: one PM_Carlos_Player row (the caller's plane) then
  // u16 n + n x PM_Carlos_BaseSkill (u8 pos, u16 id, u32 useTime, u16 cd). The
  // layer is created from this reply, so `getMyPlayer()` must stop being null
  // here - without the row the war layer would dereference it on entry.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU32(0);
    out->WriteU32(0);
    for (int i = 0; i < 4; ++i) out->WriteU16(0);
    for (int i = 0; i < 4; ++i) out->WriteU8(0);
    out->WriteU32(0);
    out->WriteString("");
    out->WriteU32(0);
    out->WriteU64(0);
    out->WriteU64(0);
    out->WriteU16(0);
    out->WriteU16(0);
    out->WriteU16(0);
    out->WriteU16(0);
    return;
  }
  KarosPlaneState& plane = KarosPlane(*role);
  const KarosMineSpot* spot = FindKarosSpot(plane.target);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  WriteCarlosPlayerRow(out, *catalog_, *role, plane.x, plane.y,
                       spot == nullptr ? plane.x : spot->x,
                       spot == nullptr ? plane.y : spot->y, plane.target, now);
  const std::vector<KarosSkillRow> skills = KarosSkillRows(*catalog_, *role, now);
  if (role->karos_dirty) repository_->SaveRole(*role);
  out->WriteU16(static_cast<uint16_t>(skills.size()));
  for (const KarosSkillRow& skill : skills) {
    out->WriteU8(skill.pos);
    out->WriteU16(skill.skill_id);
    out->WriteU32(skill.use_time);
    out->WriteU16(skill.cd);
  }
  std::printf("[world] karos self role=%lld name=%s level=%u plane=%u skills=%zu\n",
              static_cast<long long>(role->id), role->name.c_str(), role->level,
              role->karos.plane_level, skills.size());
}

void World::OnKarosPlaneUplevel(SessionState* session, SerBuffer* in,
                                SerBuffer* out) {
  (void)in;  // cs_carlos_plane_uplevel 0x39d3 has no body.
  // PM_LayerPlaneUpdate::onServerMsgRecv @0x01861958: 0x39d4 reads one u8;
  // status 0 plays the rank animation and advances its local planeLevel to
  // getNextID(), nonzero prints text 20000393 + status. The upgrade cost is the
  // current template's <updateneed> list; 20007 is 金币 and 20008 is 钻石.
  Role* role = RoleOf(session);
  uint8_t status = kKarosUplevelNoNext;
  uint16_t next_id = 0;
  if (role != nullptr) {
    const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
    Role::KarosState& state =
        role->KarosToday(LocalDay(static_cast<int64_t>(now)));
    const MegaAircraftProto* current =
        catalog_->FindMegaAircraft(state.plane_level);
    const MegaAircraftProto* next =
        current == nullptr ? nullptr : catalog_->FindMegaAircraft(current->next_id);
    if (current != nullptr && next != nullptr) {
      bool affordable = true;
      for (const MegaAircraftCostProto& cost : current->need) {
        if (cost.item_id == 20007) {
          if (role->gold < static_cast<int64_t>(cost.num)) affordable = false;
        } else if (cost.item_id == 20008) {
          if (role->diamond < static_cast<int64_t>(cost.num)) affordable = false;
        } else {
          const ItemStack* stack = role->FindItem(cost.item_id);
          if (stack == nullptr || stack->count < cost.num) affordable = false;
        }
      }
      if (!affordable) {
        status = kKarosUplevelNoRes;
      } else {
        for (const MegaAircraftCostProto& cost : current->need) {
          if (cost.item_id == 20007) {
            role->gold -= static_cast<int64_t>(cost.num);
          } else if (cost.item_id == 20008) {
            role->diamond -= static_cast<int64_t>(cost.num);
          } else {
            role->ConsumeItem(cost.item_id, cost.num);
          }
        }
        state.plane_level = next->id;
        next_id = next->id;
        role->karos_dirty = true;
        repository_->SaveRole(*role);
        status = kKarosUplevelOk;
        PushCurrency(session);
      }
    }
  }
  out->WriteU8(status);
  if (role != nullptr) {
    std::printf("[world] karos plane uplevel role=%lld status=%u plane=%u "
                "next=%u gold=%lld diamond=%lld\n",
                static_cast<long long>(role->id), status,
                role->karos.plane_level, next_id,
                static_cast<long long>(role->gold),
                static_cast<long long>(role->diamond));
  } else {
    std::printf("[world] karos plane uplevel role=0 status=%u\n", status);
  }
}

void World::OnKarosUsePlaneSkill(SessionState* session, SerBuffer* in,
                                 SerBuffer* out) {
  // cs_carlos_use_plane_skill 0x3a08 = u8 skillPos, u32 arg1, u32 arg2
  // (PM_NodePlaneSkillButton::ccTouchEnded emits the two u32 values swapped;
  // neither is needed for this server's cooldown model).
  // sc_carlos_use_plane_skill 0x3a09 @0x0140998c reads u8 status; only
  // status 0 is followed by u8 skillPos + u32 useTime, which updates the
  // manager's PM_Carlos_BaseSkill map. Nonzero selects its 20000605.. texts.
  uint8_t pos = 0;
  uint32_t arg1 = 0;
  uint32_t arg2 = 0;
  (void)in->ReadU8(&pos);
  (void)in->ReadU32(&arg1);
  (void)in->ReadU32(&arg2);
  Role* role = RoleOf(session);
  uint8_t status = kKarosSkillNotSigned;
  uint32_t use_time = 0;
  if (role != nullptr) {
    const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
    Role::KarosState& state =
        role->KarosToday(LocalDay(static_cast<int64_t>(now)));
    if (state.sign != 0) {
      const std::vector<KarosSkillRow> rows =
          KarosSkillRows(*catalog_, *role, now);
      if (role->karos_dirty) repository_->SaveRole(*role);
      const KarosSkillRow* row = nullptr;
      for (const KarosSkillRow& candidate : rows) {
        if (candidate.pos == pos) {
          row = &candidate;
          break;
        }
      }
      const AirplaneSkillProto* skill =
          row == nullptr ? nullptr : catalog_->FindAirplaneSkill(row->skill_id);
      if (row == nullptr || skill == nullptr) {
        status = kKarosSkillInvalid;
      } else if (skill->passive || skill->skill_cd == 0) {
        status = kKarosSkillPassive;
      } else if (row->use_time > now) {
        status = kKarosSkillCooldown;
      } else {
        use_time = now + skill->skill_cd;
        role->karos.plane_skill_cd[row->skill_id] = use_time;
        role->karos_dirty = true;
        repository_->SaveRole(*role);
        status = kKarosSkillOk;
      }
    }
  }
  out->WriteU8(status);
  if (status == kKarosSkillOk) {
    out->WriteU8(pos);
    out->WriteU32(use_time);
  }
  std::printf("[world] karos use plane skill role=%lld pos=%u args=%u/%u "
              "status=%u useTime=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), pos, arg1,
              arg2, status, use_time);
}

void World::OnKarosBuy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_buy 0x39d5 has no body.
  // sc_carlos_buy @0x140eb24 reads u8 status + u16 curBuyTimes + u16 buyLeft in
  // that order; status 0 also bumps canBattleTime (+0x240) by one, which is why a
  // purchase has to extend the daily cap as well as charge the ladder.
  Role* role = RoleOf(session);
  Role::KarosState empty;
  Role::KarosState& state =
      role == nullptr
          ? empty
          : role->KarosToday(LocalDay(static_cast<int64_t>(std::time(nullptr))));
  uint8_t status = kKarosBuyStatusOk;
  uint32_t price = 0;
  if (role == nullptr) {
    status = kKarosBuyNoDiamond;
  } else if (state.bought >= kKarosBuyMax) {
    status = kKarosBuyFull;
  } else {
    price = kKarosBuyPrices[std::min<size_t>(state.bought, kKarosBuyPrices.size() - 1)];
    if (role->diamond < static_cast<int64_t>(price)) {
      status = kKarosBuyNoDiamond;
    } else {
      role->diamond -= static_cast<int64_t>(price);
      ++state.bought;
      role->karos_dirty = true;
      repository_->SaveRole(*role);
      PushCurrency(session);
    }
  }
  out->WriteU8(status);
  out->WriteU16(state.bought);
  out->WriteU16(state.bought >= kKarosBuyMax
                    ? 0
                    : static_cast<uint16_t>(kKarosBuyMax - state.bought));
  std::printf("[world] karos buy role=%lld status=%u price=%u bought=%u/%u "
              "battles=%u diamond=%lld\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), status, price,
              state.bought, kKarosBuyMax,
              role == nullptr ? 0 : KarosBattlesLeft(role->karos),
              static_cast<long long>(role == nullptr ? 0 : role->diamond));
}

void World::OnKarosMove(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_mov 0x39e6 = one u8 mine id from PM_NodeResoucePoint::onGoClick (the
  // 「前往」 button). The reply sc_carlos_move 0x39e7 is one byte: 3 shows 20000604
  // (不可前往) and anything else is silent - the layer's own case only flips
  // setWillNeedShow(1) on my craft, so a refusal here is what tells the player.
  Role* role = RoleOf(session);
  uint8_t mine_id = 0;
  (void)in->ReadU8(&mine_id);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  Role::KarosState empty;
  Role::KarosState& state =
      role == nullptr
          ? empty
          : role->KarosToday(LocalDay(static_cast<int64_t>(now)));
  const KarosMineSpot* spot = FindKarosSpot(mine_id);
  uint8_t status = kKarosMoveRefused;
  if (role != nullptr && state.sign != 0 && spot != nullptr) {
    KarosPlaneState& plane = KarosPlane(*role);
    if (plane.at_mine != 0 && plane.at_mine != mine_id) {
      // Leaving a mine stops the collection; the capture expires on its own.
      plane.at_mine = 0;
      plane.arrived_at = 0;
    }
    plane.target = mine_id;
    plane.arrive_at =
        now + KarosTravelSeconds(plane.x, plane.y, spot->x, spot->y,
                                 KarosAircraftSpeed(*catalog_, *role));
    status = kKarosMoveOk;
    PushKarosSelf(session);
    PushKarosUpdate(session);
  }
  out->WriteU8(status);
  std::printf("[world] karos move role=%lld mine=%u status=%u travel=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), mine_id, status,
              status == kKarosMoveOk
                  ? karos_planes_[role->id].arrive_at - now
                  : 0);
}

void World::OnKarosMoveStop(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_mov_stop 0x39f1 (empty) from PM_NodeKarosAirCraft::onStopClick; the
  // client's sc_carlos_move_stop 0x39f2 is a stub that reads nothing, so the reply
  // is empty and the state change rides the usual pair of pushes.
  (void)in;
  (void)out;
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  KarosPlaneState& plane = KarosPlane(*role);
  plane.target = 0;
  plane.arrive_at = 0;
  plane.at_mine = 0;
  plane.arrived_at = 0;
  PushKarosSelf(session);
  PushKarosUpdate(session);
  std::printf("[world] karos move stop role=%lld at=(%u,%u)\n",
              static_cast<long long>(role->id), plane.x, plane.y);
}

bool World::KarosArriveIfDue(Role* role, uint32_t now) {
  if (role == nullptr) return false;
  KarosPlaneState& plane = KarosPlane(*role);
  const KarosMineSpot* spot = FindKarosSpot(plane.target);
  if (spot == nullptr || plane.arrive_at == 0 || now < plane.arrive_at) return false;
  // The flight is over: snap onto the mine, start collecting and re-arm the 60 s
  // capture. `mine_until` is the only part of this that is persisted.
  plane.x = spot->x;
  plane.y = spot->y;
  plane.at_mine = spot->targ_id;
  plane.arrived_at = now;
  plane.arrive_at = 0;
  Role::KarosState& state = role->KarosToday(LocalDay(static_cast<int64_t>(now)));
  state.mine = spot->targ_id;
  state.mine_until = now + kKarosMineOwnSeconds;
  role->karos_dirty = true;
  repository_->SaveRole(*role);
  std::printf("[world] karos arrive role=%lld mine=%u at=(%u,%u)\n",
              static_cast<long long>(role->id), spot->targ_id, spot->x, spot->y);
  return true;
}

void World::OnKarosMineDetail(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_mine_detail 0x39e2 = one u8 mine id. PM_NodeKarosAirCraft::ticktime
  // sends it when a flight animation ends (once per mine, gated by the mine's
  // lastLook byte), so this is the frame that finalises an arrival; the 抢夺 panel's
  // 0x39ea poll does the same through KarosArriveIfDue. The reply builds
  // PM_LayerKarosRab, so its body has to be the full row plus both player lists.
  uint8_t mine_id = 0;
  (void)in->ReadU8(&mine_id);
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  (void)KarosArriveIfDue(role, now);
  Role::KarosState& state = role->KarosToday(LocalDay(static_cast<int64_t>(now)));
  const KarosPlaneState& plane = KarosPlane(*role);
  const KarosMineSpot* spot = FindKarosSpot(mine_id);
  if (spot == nullptr) {
    // An id outside the five templates has no node to fill; the panel is not opened.
    std::printf("[world] karos mine detail role=%lld mine=%u unknown\n",
                static_cast<long long>(role->id), mine_id);
    return;
  }
  const bool mine = state.mine == mine_id;
  out->WriteU8(mine_id);
  WriteCarlosMinePart(out, mine, KarosCollected(plane, mine_id, now),
                      mine ? state.mine_until : 0);
  out->WriteU8(0);   // read by the client and never used
  // The two player lists drive the panel's 进攻/防守 columns; this server has no
  // second plane, so they stay empty and the panel shows the mine alone.
  out->WriteU16(0);
  out->WriteU16(0);
  std::printf("[world] karos mine detail role=%lld mine=%u mine=%d gas=%u\n",
              static_cast<long long>(role->id), mine_id, mine ? 1 : 0,
              KarosCollected(plane, mine_id, now));
}

void World::OnKarosOwnMine(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_ownMine 0x39ea = one u8 mine id, sent by PM_LayerKarosRab::onRabClick
  // as a *refresh poll* (it rate-limits itself to one per 3 s). The reply
  // PM_KarosManager::sc_carlos_ownMine @0x140bb10 reads nothing and returns 1, so the
  // frame is a poll: it re-arms the capture, and it also lands the plane if the
  // flight is due (the client's own arrival signal is cs_carlos_mine_detail 0x39e2,
  // which both this and the 抢夺 panel's poll share through KarosArriveIfDue).
  uint8_t mine_id = 0;
  (void)in->ReadU8(&mine_id);
  (void)out;
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  Role::KarosState& state = role->KarosToday(LocalDay(static_cast<int64_t>(now)));
  KarosPlaneState& plane = KarosPlane(*role);
  const bool arrived = KarosArriveIfDue(role, now);
  if (!arrived && plane.at_mine == mine_id && state.mine == mine_id) {
    // Still standing on it: keep the capture alive while the poll keeps coming.
    const uint32_t until = now + kKarosMineOwnSeconds;
    if (state.mine_until < until) {
      state.mine_until = until;
      role->karos_dirty = true;
      repository_->SaveRole(*role);
    }
  }
  PushKarosSelf(session);
  PushKarosUpdate(session);
  std::printf("[world] karos own mine role=%lld mine=%u arrived=%d at=(%u,%u) "
              "gas=%u\n",
              static_cast<long long>(role->id), mine_id, arrived ? 1 : 0, plane.x,
              plane.y, KarosCollected(plane, mine_id, now));
}

void World::OnKarosRankList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_rank_list 0x3a01 = one u8 season. The sign-up page's 排行榜 button
  // (PM_LayerKarosSign::onRankClick) asks for season 1; the panel's two tabs ask
  // for 1 (本赛季) and 2 (上赛季). Only the current season is tracked: `karos` keeps
  // one row per role, so season 2 answers status 1 with an empty board and the
  // caller's own zero row - the panel then shows its empty state instead of
  // stale numbers. The last row of every frame is always the caller.
  uint8_t season = kKarosRankSeasonNow;
  (void)in->ReadU8(&season);
  Role* role = RoleOf(session);
  // The two u32 after the season echo are the panel header's "YYYY年第N赛季" (the
  // CCB's own placeholder is 2015年第1赛季; the client formats the pair itself).
  // This server has no plane-season table, so the season is the local quarter and
  // the year is the local year - both are only cosmetic.
  const std::time_t now_sec = std::time(nullptr);
  std::tm local{};
  localtime_r(&now_sec, &local);
  const uint32_t season_year = static_cast<uint32_t>(local.tm_year + 1900);
  const uint32_t season_number = static_cast<uint32_t>(local.tm_mon / 3 + 1);
  std::vector<Repository::KarosRankRow> board;
  if (season == kKarosRankSeasonNow) board = repository_->LoadKarosRankBoard();
  size_t self_index = board.size();
  if (role != nullptr) {
    for (size_t i = 0; i < board.size(); ++i) {
      if (board[i].role_id == role->id) {
        self_index = i;
        break;
      }
    }
  }
  out->WriteU8(kKarosRankStatusOk);
  out->WriteU8(season);
  out->WriteU32(season_year);
  out->WriteU32(season_number);
  out->WriteU16(static_cast<uint16_t>(board.size()));
  for (size_t i = 0; i < board.size(); ++i) {
    WriteKarosRankRow(static_cast<uint32_t>(board[i].role_id), board[i].name,
                      board[i].level, board[i].damage,
                      static_cast<uint32_t>(i + 1), out);
  }
  const uint32_t self_rank = self_index < board.size()
                                 ? static_cast<uint32_t>(self_index + 1)
                                 : 0;
  // 上赛季 has no stored rows, so its self row must be zero too; echoing today's
  // damage there would show a score with rank 0 and look like a bug.
  uint32_t self_score = 0;
  if (role != nullptr && season == kKarosRankSeasonNow) {
    self_score = self_index < board.size() ? board[self_index].damage
                                           : role->karos.damage;
  }
  WriteKarosRankRow(static_cast<uint32_t>(role == nullptr ? 0 : role->id),
                    role == nullptr ? std::string() : role->name,
                    role == nullptr ? 1 : role->level, self_score, self_rank, out);
  std::printf("[world] karos rank role=%lld season=%u rows=%zu self_rank=%u "
              "self_score=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), season,
              board.size(), self_rank, self_score);
}

void World::OnKarosRoleDtl(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_role_dtl 0x39ed = {u32 roleID, u32 serverID} from
  // PM_NodeKarosAirCraft::onLookClick. sc_carlos_role_dtl 0x39ee is four
  // sections: fairies (PM_Carlos_Fairy 17B), replays (PM_Carlos_Replay_Dtl),
  // a u16 value, and a u16 list capped at 4 entries. This server has neither a
  // fairy roster nor a plane replay store yet; four empty counts are a complete
  // frame and PM_LayerKarosPlayerReport opens with its empty-state views.
  uint32_t role_id = 0;
  uint32_t server_id = 0;
  (void)in->ReadU32(&role_id);
  (void)in->ReadU32(&server_id);
  Role* role = RoleOf(session);
  out->WriteU16(0);  // fairies
  out->WriteU16(0);  // replay rows
  out->WriteU16(0);  // header value
  out->WriteU16(0);  // u16 list
  std::printf("[world] karos role dtl role=%lld target=%u server=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), role_id,
              server_id);
}

void World::OnKarosReplay(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_replay 0x39ef = {u64 replayUID}. sc_carlos_replay 0x39f0 reads a
  // u8 status: 2 shows text 30000041 and stops; any other value immediately
  // continues with a u16 + TK_NetStructFight::sc_fight_request and pushes a
  // battle scene, which this server has no stored plane battle for. Answer 2.
  uint64_t replay_uid = 0;
  (void)in->ReadU64(&replay_uid);
  Role* role = RoleOf(session);
  out->WriteU8(kKarosReplayUnavailable);
  std::printf("[world] karos replay role=%lld uid=%llu status=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              static_cast<unsigned long long>(replay_uid), kKarosReplayUnavailable);
}

void World::OnKarosTalk(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_talk 0x39f6 writes one string through SerBuffer::Write(buf,
  // strlen(buf)), which prepends a u16 byte length (not the command header).
  // sc_carlos_talk 0x39fb is a single PM_Carlos_Talk row:
  //   u32 roleID, string name, string text, u8 ext.
  std::string text;
  if (!in->ReadString(&text)) text.clear();
  if (text.size() > 200) text.resize(200);
  Role* role = RoleOf(session);
  KarosChatLine line;
  if (role != nullptr) {
    line.role_id = static_cast<uint32_t>(role->id);
    line.name = role->name;
  }
  line.text = std::move(text);
  line.ext = 0;
  if (role != nullptr) {
    karos_chat_.push_back(line);
    while (karos_chat_.size() > 50) karos_chat_.pop_front();
  }
  auto write_line = [](SerBuffer* buf, const KarosChatLine& row) {
    buf->WriteU32(row.role_id);
    buf->WriteString(row.name);
    buf->WriteString(row.text);
    buf->WriteU8(row.ext);
  };
  write_line(out, line);
  if (role != nullptr && !line.text.empty()) {
    SerBuffer body;
    write_line(&body, line);
    for (const auto& [other_id, other] : sessions_) {
      if (other_id == session->id || !other.LoggedIn()) continue;
      QueuePush(other_id, kScKarosTalk, body.raw());
    }
  }
  std::printf("[world] karos talk role=%lld len=%zu rows=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              line.text.size(), karos_chat_.size());
}

void World::OnKarosGetTalk(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_get_talk 0x39f7 has no body.
  Role* role = RoleOf(session);
  out->WriteU16(static_cast<uint16_t>(karos_chat_.size()));
  for (const KarosChatLine& line : karos_chat_) {
    out->WriteU32(line.role_id);
    out->WriteString(line.name);
    out->WriteString(line.text);
    out->WriteU8(line.ext);
  }
  std::printf("[world] karos get talk role=%lld rows=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              karos_chat_.size());
}

void World::OnKarosGetRank(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_get_rank 0x39f9 has no body.
  // The client's PM_KarosManager::sc_carlos_get_rank returns 1 without reading
  // the payload, but PM_LayerKarosChat also registers 0x39fa and builds its
  // report rows with PM_Carlos_Rank_Dtl::create:
  //   u32 roleID, u32 serverID, u16 level, u16 get, u16 score, u16 kill,
  //   string name, u8 type.
  Role* role = RoleOf(session);
  struct RankRow {
    uint32_t role_id = 0;
    uint32_t server_id = 1;
    uint16_t level = 1;
    uint16_t get = 0;
    uint16_t score = 0;
    uint16_t kill = 0;
    std::string name;
    uint8_t type = 0;
  };
  const std::vector<Repository::KarosRankRow> board =
      repository_->LoadKarosRankBoard();
  std::vector<RankRow> rows;
  rows.reserve(std::min<size_t>(board.size(), 20) + 1);
  bool self_seen = false;
  for (const Repository::KarosRankRow& entry : board) {
    if (rows.size() >= 20) break;
    RankRow row;
    row.role_id = static_cast<uint32_t>(entry.role_id);
    row.level = entry.level;
    row.score = static_cast<uint16_t>(std::min<uint32_t>(entry.damage, 0xFFFFU));
    row.name = entry.name;
    if (role != nullptr && entry.role_id == role->id) self_seen = true;
    rows.push_back(std::move(row));
  }
  if (role != nullptr && !self_seen) {
    RankRow row;
    row.role_id = static_cast<uint32_t>(role->id);
    row.level = role->level;
    row.score = static_cast<uint16_t>(
        std::min<uint32_t>(role->karos.damage, 0xFFFFU));
    row.name = role->name;
    rows.push_back(std::move(row));
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const RankRow& row : rows) {
    out->WriteU32(row.role_id);
    out->WriteU32(row.server_id);
    out->WriteU16(row.level);
    out->WriteU16(row.get);
    out->WriteU16(row.score);
    out->WriteU16(row.kill);
    out->WriteString(row.name);
    out->WriteU8(row.type);
  }
  std::printf("[world] karos get rank role=%lld rows=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              rows.size());
}

void World::OnKarosReborn(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_reborn 0x39fd has no body.
  // sc_carlos_reborn 0x39fe = u8 status; 1 clears myPlayer->rebornSec, every
  // other value shows text 20000417. A signed-in role is alive, so answer 1.
  Role* role = RoleOf(session);
  bool signed_in = false;
  if (role != nullptr) {
    const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
    Role::KarosState& state =
        role->KarosToday(LocalDay(static_cast<int64_t>(now)));
    signed_in = state.sign != 0;
  }
  const uint8_t status = signed_in ? kKarosRebornOk : kKarosRebornRejected;
  out->WriteU8(status);
  std::printf("[world] karos reborn role=%lld status=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), status);
}

void World::OnKarosSeasonInfo(SessionState* session, SerBuffer* in,
                              SerBuffer* out) {
  (void)in;  // cs_carlos_season_info 0x3a04 has no body.
  // sc_carlos_season_info 0x3a05 = u8 status + u32 endTime; status 1 stores
  // endTime in PM_KarosManager+0x20c. The quarter end matches 0x3a02's header.
  Role* role = RoleOf(session);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const uint32_t end_time =
      KarosSeasonEndUnix(static_cast<std::time_t>(now));
  out->WriteU8(1);
  out->WriteU32(end_time);
  std::printf("[world] karos season info role=%lld end=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), end_time);
}

void World::OnDragonSelf(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_relic_self 0x3a23 has no body.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    // Keep the reply shape even for an unknown role: PM_Carlos_Player::update
    // reads every field unconditionally.
    out->WriteU32(0);
    out->WriteU32(0);
    for (int i = 0; i < 4; ++i) out->WriteU16(0);
    for (int i = 0; i < 4; ++i) out->WriteU8(0);
    out->WriteU32(0);
    out->WriteString("");
    out->WriteU32(0);
    out->WriteU64(0);
    out->WriteU64(0);
    out->WriteU16(0);
    out->WriteU16(0);
    out->WriteU16(0);
    return;
  }
  // PM_LayerDragonMain::init indexes m_pBossHpPercent1..5 with key-1 and the
  // island map it walks is PM_DragonManager+0xf0, which is rebuilt only by
  // sc_carlos_relic_war_base_info 0x3a12 -- the 0x3a2f island list at +0x158 is
  // the *active* aircraft map and does not touch +0xf0. 0x3a12 therefore carries
  // the five normal slots 1..5 plus 大boss (key 6) so init's `for (i = 1; i != 6)`
  // loop finds every key it dereferences, and 0x3a24 then creates the panel
  // synchronously on the 机场页 path.
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t end_time = DragonWarEnd(now);
  Role::DragonState& state = role->DragonToday(LocalDay(now));
  // PM_LayerUnionPlaneSign::onStartMatchClick sends cs_carlos_relic_self right
  // after sc_carlos_relic_war_base_info status 1 set isSign/isInWar, so entering
  // the map already means "in war"; keep the persisted sign in step so the move
  // and attack gates (which check state.sign) do not refuse a client that thinks
  // it signed up. An explicit cs_carlos_relic_unrequest still clears it.
  if (state.sign == 0) {
    state.sign = 1;
    role->dragon_dirty = true;
    repository_->SaveRole(*role);
    std::printf("[world] dragon enter auto-sign role=%lld\n",
                static_cast<long long>(role->id));
  }
  SerBuffer snap;
  snap.WriteU8(kDragonWarStatusRunning);
  snap.WriteU32(end_time);
  snap.WriteU16(kDragonActiveIslandRows);
  for (uint32_t targ_id = 1; targ_id <= kDragonActiveIslandRows; ++targ_id) {
    const uint8_t nature = static_cast<uint8_t>(targ_id);
    const Repository::DragonIslandPool* island = DragonIslandAt(targ_id);
    WriteDragonIslandRow(&snap, targ_id,
                         island == nullptr || island->now_hp == 0
                             ? kDragonIslandStateDead
                             : kDragonIslandStateActive,
                         nature, island == nullptr ? kDragonIslandMaxHp : island->max_hp,
                         island == nullptr ? kDragonIslandMaxHp : island->now_hp,
                         static_cast<uint16_t>(DragonIslandPosX(targ_id) * 10),
                         static_cast<uint16_t>(DragonIslandPosY(targ_id) * 10));
  }
  snap.WriteU16(1);  // the caller's own aircraft row
  WriteDragonPlaneRow(&snap, *role, static_cast<uint32_t>(now));
  snap.WriteU16(0);  // damage ranking (the panel does not need it)
  snap.WriteU32(end_time);  // bigBossEndTimeLong
  snap.WriteU16(state.attack);
  snap.WriteU16(static_cast<uint16_t>(std::min<uint32_t>(state.damage, 0xFFFF)));
  QueuePrePush(session->id, kScDragonWarInfo, snap.raw());

  // sc_carlos_relic_self @0x1368490 feeds PM_Carlos_Player::update directly, so
  // the reply is the same full aircraft row the war frame uses.
  WriteDragonPlaneRow(out, *role, static_cast<uint32_t>(now));
  std::printf("[world] dragon self role=%lld islands=%u attack=%u damage=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(kDragonActiveIslandRows), state.attack, state.damage);
}

void World::OnDragonRoleDtl(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_role_dtl 0x3a25 = two u32 (roleID, serverID), sent by
  // PM_NodeDragonAirCraft::onLookClick after setLastLookPlayer. The manager's
  // sc_carlos_relic_role_dlt @0x1368ca0 is only a stub, but the layer handler
  // (PM_LayerDragonMain/PM_LayerDragonFight::onServerMsgRecv case 0x3a26) does
  // read the frame: u16 fairy count + PM_Carlos_Fairy rows, u8 enchant type,
  // u16 double-battle rank type. An empty reply left the count unset and crashed
  // PM_LayerDragonPlayerReport::setGerArrayAddReport. This server keeps no
  // dragon fairy roster, so the player report opens with no fairies and no
  // rank badge; the role header comes from lastLookPlayer the client set.
  uint32_t role_id = 0;
  uint32_t server_id = 0;
  (void)in->ReadU32(&role_id);
  (void)in->ReadU32(&server_id);
  Role* role = RoleOf(session);
  out->WriteU16(0);  // fairy rows (not persisted yet)
  out->WriteU8(0);   // enchant type: none
  out->WriteU16(0);  // double-battle rank type: none
  std::printf("[world] dragon role dtl role=%lld target=%u server=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), role_id,
              server_id);
}

void World::OnDragonIslandDetail(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_island_detail 0x3a29 = one u32 targID. The layer handler
  // (PM_LayerDragonMain::onServerMsgRecv case 0x3a2a) reads:
  //   u32 targID, <island updatePart 25B>, u16 player count, then that many
  //   {u32 roleID, u32 serverID, <PM_Carlos_Player::updatePart>} rows
  // and then opens PM_LayerDragonFight on the island. An empty stub left the
  // local targID unset -> getDragonIslandBy returned null -> updatePart crashed;
  // this server has no other players standing on the island, so the list is 0.
  uint32_t targ_id = 0;
  if (!in->ReadU32(&targ_id)) targ_id = 0;
  Role* role = RoleOf(session);
  (void)role;
  const uint8_t nature = DragonNatureForTargId(targ_id);
  const Repository::DragonIslandPool* island = DragonIslandAt(targ_id);
  const uint64_t max_hp = island == nullptr ? kDragonIslandMaxHp : island->max_hp;
  const uint64_t now_hp = island == nullptr ? kDragonIslandMaxHp : island->now_hp;
  const uint32_t state = island != nullptr && island->now_hp == 0
                             ? kDragonIslandStateDead
                             : kDragonIslandStateActive;
  out->WriteU32(targ_id);
  WriteDragonIslandPart(
      out, state, nature, max_hp, now_hp,
      static_cast<uint16_t>(DragonIslandPosX(targ_id) * 10),
      static_cast<uint16_t>(DragonIslandPosY(targ_id) * 10));
  out->WriteU16(0);  // players on the island (the fight layer lists opponents)
}

void World::OnDragonAttack(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_attack 0x3a18 carries one u32: the island's targID, i.e. the
  // map key the war frame handed out (slot 1..5, or 6 for 大boss).
  uint32_t targ_id = 0;
  if (!in->ReadU32(&targ_id)) targ_id = 0;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kDragonAttackNotSigned);
    return;
  }
  const int64_t now_sec = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now_sec);
  const uint32_t big_boss_end = DragonWarEnd(now_sec);
  Role::DragonState& state = role->DragonToday(today);
  // sc_carlos_relic_attack @0x136bea4 only takes the `(byte)(status - 1) < 2` branch
  // for 1 and 2; every other value shows a message and reads nothing, so a refusal
  // costs one byte.
  if (state.sign == 0) {
    out->WriteU8(kDragonAttackNotSigned);
    std::printf("[world] dragon attack role=%lld target=%u rejected=not_signed\n",
                static_cast<long long>(role->id), targ_id);
    return;
  }
  if (state.battles_used >= kDragonBattlesPerDay) {
    out->WriteU8(kDragonAttackNoBattle);
    std::printf("[world] dragon attack role=%lld target=%u rejected=no_battle\n",
                static_cast<long long>(role->id), targ_id);
    return;
  }
  Repository::DragonIslandPool* island = DragonIslandAt(targ_id);
  if (island == nullptr) {
    out->WriteU8(kDragonAttackNoIsland);
    std::printf("[world] dragon attack role=%lld target=%u rejected=no_island\n",
                static_cast<long long>(role->id), targ_id);
    return;
  }

  // The island is the enemy: xml/item/dragonmine names a 矿, not a general, so the
  // fight borrows the world boss's default type at the role's own level. A role
  // with no spirit still fights with the engine's table-less fallback, because the
  // frame cannot carry an empty fighter list (TK_SceneGame::loadArmy dereferences
  // the first one).
  BattleActor player;
  if (const Ger* ger = FirstFieldedGer(*role); ger != nullptr) {
    if (const GerProto* proto = catalog_->FindGer(ger->type_id)) {
      player = MakePlayerActor(*catalog_, *role, *proto, ger->level,
                               ger->intelligence_lv);
    }
  }
  if (player.max_hp == 0) {
    player.name = role->name;
    player.level = role->level == 0 ? 1 : role->level;
    player.max_hp = 200 + 40u * player.level;
    player.hp = player.max_hp;
    player.attack = 40 + 8u * player.level;
    player.speed = player.attack;
    player.type_id = kDragonEnemyType;
  }
  // Island strength is `1 + nature` (xml/item/dragonmine is listed in ascending
  // strength), capped by the level of the spirit that actually fights: otherwise a
  // level-1 spirit would face a level-20 island and could never dent the pool, and
  // the whole 报名 -> 打 -> 开箱 loop would be unreachable. The cap keeps every
  // island beatable by the spirit in front of it, which is how the arena ladder
  // treats its NPCs too.
  const uint16_t nature_raw = DragonNatureForTargId(targ_id);
  const uint16_t island_level = static_cast<uint16_t>(
      std::min<uint32_t>(1u + nature_raw, player.level == 0 ? 1 : player.level));
  const BattleActor enemy = MakeEnemy(*catalog_, kDragonEnemyType, island_level);
  const BattleTeam player_team = MakePlayerTeam(*catalog_, *role);
  const BattleTeam enemy_team = MakeEnemyTeam(enemy);
  const bool team_battle = UseTeamBattle(player_team, enemy_team);
  const uint64_t seed = (static_cast<uint64_t>(role->id) << 32) ^ (++dragon_fights_);
  BattleResult result;
  if (team_battle) {
    result = ResolveTeamBattle(player_team, enemy_team, seed, 0, 0,
                               &skill_catalog_);
  } else {
    result = ResolveBattle(player, enemy, seed, 0, 0);
  }

  uint32_t damage_dealt = 0;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor == 0) damage_dealt += entry.damage;
  }
  damage_dealt = std::min<uint32_t>(damage_dealt, enemy.max_hp);
  if (damage_dealt == 0) damage_dealt = 1;

  // The island bar is the shared pool: only a win moves it, and a role whose team
  // lost still spends the attempt (that is what `canBattleTime` counts).
  const uint64_t dealt = result.win ? std::min<uint64_t>(damage_dealt, island->now_hp) : 0;
  island->now_hp -= dealt;
  if (dealt != 0) repository_->SaveDragonIsland(*island);

  ++state.battles_used;
  ++state.attack;
  state.damage += static_cast<uint32_t>(dealt);
  const uint32_t reward_gold = static_cast<uint32_t>(dealt / kDragonGoldPerDamage);
  role->gold += static_cast<int64_t>(reward_gold);
  role->dragon_dirty = true;
  repository_->SaveRole(*role);

  // Reply, in the order sc_carlos_relic_attack reads it:
  //   u8 status (1 = win, 2 = lose)
  //   u16 (read into a local and discarded)
  //   <structDatas: u16 count + fighters + u32 actions + u8 win>
  //   u32 targID (getDragonIslandBy -> the island the row belongs to)
  //   <island part: u32 state, u8 nature, u64 maxHp, u64 nowHp, u16 posX, u16 posY>
  //   <p_reward: what the result page lists, stored in manager+0x1c8>
  //   u8 end flag (+0x1d0, 1 = the war is over)
  out->WriteU8(result.win ? kDragonAttackWin : kDragonAttackLose);
  out->WriteU16(0);
  if (team_battle) {
    WriteTeamStructDatas(out, player_team, enemy_team, result);
  } else {
    WriteStructDatas(out, player, enemy, result, damage_dealt, enemy.max_hp,
                     result.win);
  }
  out->WriteU32(targ_id);
  const uint8_t nature = DragonNatureForTargId(targ_id);
  WriteDragonIslandPart(
      out, island->now_hp == 0 ? kDragonIslandStateDead : kDragonIslandStateActive,
      static_cast<uint8_t>(nature), island->max_hp, island->now_hp,
      static_cast<uint16_t>(DragonIslandPosX(targ_id) * 10),
      static_cast<uint16_t>(DragonIslandPosY(targ_id) * 10));
  // 金币 goes in the `coin` field (20007), the same slot the world boss pays its
  // damage reward into; 钻石/徽章 stay 0 because one attack earns neither.
  WriteRewardInfo(out, reward_gold, 0, 0, 0, 0, {});
  out->WriteU8(0);  // end flag: the window is always open here

  if (reward_gold != 0) PushCurrency(session);
  PushDragonWarUpdate(session, *role);
  BroadcastDragonIslandUpdate(targ_id, *island, big_boss_end);
  std::printf("[world] dragon attack role=%lld target=%u win=%d rounds=%u damage=%llu "
              "island=%llu/%llu attack=%u total=%u gold=%u battles=%u/%u\n",
              static_cast<long long>(role->id), targ_id, result.win ? 1 : 0, result.rounds,
              static_cast<unsigned long long>(dealt),
              static_cast<unsigned long long>(island->now_hp),
              static_cast<unsigned long long>(island->max_hp), state.attack, state.damage,
              reward_gold, state.battles_used, kDragonBattlesPerDay);
}

void World::OnGerBookAbility(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_gerBook_ability 0x5AB2 -> sc_gerBook_ability 0x5AB4, the 闪光能力 page that
  // PM_LayerGerHandBookMain::onFlashAbilityClick @0x16a2a1c opens (it registers the
  // reply before creating the layer, so an empty frame gives an empty page).
  // The frame has no page/self row: `u16 n` then n rows of 11 bytes, which
  // sc_gerBook_ability @0x13cf3d4 reads straight into a PM_GerHandBookAbility:
  //   u8  -> +0x19  department id; getFlashAbilityData matches it against the
  //                 icon the player selected (1..8), so these must be the
  //                 xml/ger_handbook_flash department ids
  //   u8  -> +0x18  no read path in the client (not even setInfo @0x169fe50)
  //   u8  -> +0x1a  current value type: 1 = percent, 2 = flat count
  //   u16 -> +0x1c  current value
  //   u8  -> +0x1e  level; 0 renders the "未激活" placeholder
  //   u8  -> +0x1f  next level's value type
  //   u16 -> +0x20  next level's value; 0 means maxed (the client then formats
  //                 the progress with the current level's threshold twice)
  //   u8  -> +0x22  progress, printed as "%d/%d" against the next threshold
  Role* role = RoleOf(session);
  std::array<uint16_t, 9> owned{};
  if (role != nullptr) {
    // Same set the eight tabs and the ranking boards count: the (ger_id, 0)
    // handbook rows the role owns. A spirit's 系别 is general.enchantType.
    for (const HandbookRowProto* row : GerBookRankOf(*role, *catalog_).rows) {
      const GerProto* ger = catalog_->FindGer(row->ger_id);
      if (ger == nullptr || ger->enchant_type == 0 || ger->enchant_type > 8) continue;
      ++owned[ger->enchant_type];
    }
  }

  // The count has to come before the rows and is not known until every department
  // has been resolved, so collect first and write afterwards. SerBuffer::WriteBytes
  // is the length-prefixed string writer, not a raw append.
  struct FlashRow {
    uint8_t department = 0;
    uint8_t level = 0;
    bool has_next = false;
    uint16_t count = 0;
  };
  std::vector<FlashRow> rows;
  std::string log;
  for (uint8_t department = 1; department <= 8; ++department) {
    const auto& ladder = catalog_->HandbookFlashRowsOf(department);
    if (ladder.empty()) continue;
    FlashRow row;
    row.department = department;
    row.count = owned[department];
    for (const HandbookFlashRowProto* level : ladder) {
      if (level->threshold > row.count) break;
      row.level = level->level;
    }
    row.has_next = row.level < ladder.back()->level;
    log += " " + std::to_string(department) + ":" + std::to_string(row.level) + "/" +
           std::to_string(row.count);
    rows.push_back(row);
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const FlashRow& row : rows) {
    out->WriteU8(row.department);
    out->WriteU8(0);  // +0x18, unread by the client
    out->WriteU8(1);  // +0x1a, percent
    out->WriteU16(static_cast<uint16_t>(row.level * kGerBookFlashPercentPerLevel));
    out->WriteU8(row.level);
    out->WriteU8(1);  // +0x1f, percent
    out->WriteU16(row.has_next
                      ? static_cast<uint16_t>((row.level + 1) * kGerBookFlashPercentPerLevel)
                      : 0);
    out->WriteU8(static_cast<uint8_t>(std::min<uint16_t>(row.count, 0xFF)));
  }
  std::printf("[world] gerbook ability role=%lld depts=%zu%s\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), rows.size(),
              log.c_str());
}

void World::OnMailUnreadNum(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_mail_unread_num has no body: the client asks once while loading and the
  // counters it gets back feed the mail button's red dot.
  Role* role = RoleOf(session);
  out->WriteU16(kMailBoxCount);
  for (uint8_t box = 1; box <= kMailBoxCount; ++box) {
    const size_t count = role == nullptr ? 0 : role->MailCount(box);
    out->WriteU8(static_cast<uint8_t>(std::min<size_t>(count, 255)));
  }
}

void World::OnMailInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint8_t box = 0;
  uint64_t cursor = 0;
  Role* role = RoleOf(session);
  if (!in->ReadU8(&box) || box < 1 || box > kMailBoxCount) {
    out->WriteU8(0);  // status != 1 makes the client drop the rest of the frame
    return;
  }
  // The cursor is the id of the first mail the client already has; replying with
  // the whole box keeps the two sides in sync whatever the cursor says.
  (void)in->ReadU64(&cursor);
  out->WriteU8(1);  // status
  out->WriteU8(box);
  out->WriteU8(1);  // flag: a mail list follows
  std::vector<const Mail*> mails;
  if (role != nullptr) {
    for (const Mail& mail : role->mails) {
      if (mail.box == box) mails.push_back(&mail);
    }
  }
  // insert() re-sorts by id anyway; sending them in id order keeps the wire
  // order equal to what the list shows.
  std::sort(mails.begin(), mails.end(),
            [](const Mail* a, const Mail* b) { return a->id < b->id; });
  out->WriteU16(static_cast<uint16_t>(mails.size()));
  for (const Mail* mail : mails) WriteMailRecord(*mail, out);
  // The trailing unread block has the same shape as 0x2C9D and re-arms every
  // tab's red dot in one go.
  out->WriteU16(kMailBoxCount);
  for (uint8_t box_index = 1; box_index <= kMailBoxCount; ++box_index) {
    const size_t count = role == nullptr ? 0 : role->MailCount(box_index);
    out->WriteU8(static_cast<uint8_t>(std::min<size_t>(count, 255)));
  }
}

void World::OnMailDrawReward(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint64_t mail_id = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU64(&mail_id)) {
    out->WriteU8(kMailDrawMissing);
    return;
  }
  const Mail* mail = role->FindMail(static_cast<int64_t>(mail_id));
  if (mail == nullptr) {
    // Status 2 is the client's "该邮件不存在、或者已被领过了" text and also makes it
    // drop the row, so a stale list heals itself.
    out->WriteU8(kMailDrawMissing);
    return;
  }
  // Copy what is needed before the mail is erased: RemoveMail invalidates the
  // pointer, and the reward has to be paid from the very row that is dropped.
  const std::vector<ItemStack> items = mail->items;
  const std::vector<ItemStack> gers = mail->gers;
  const GerBookOwnedState book_before = CaptureGerBookOwnedState(*role, *catalog_);
  std::vector<RewardEntry> entries;
  entries.reserve(items.size() + gers.size());
  for (const ItemStack& stack : items) {
    entries.push_back(RewardEntry{1, stack.item_id, stack.count});
  }
  for (const ItemStack& stack : gers) {
    entries.push_back(RewardEntry{2, stack.item_id, stack.count});
  }
  const GrantedRewards granted = GrantRewards(role, entries);
  // The bag only refreshes on cs_item_bag (0x2969) and the client does not
  // resend that while a panel is open, so a grant must say what it added.
  PushItems(session, granted.items, granted.new_items);
  for (const ItemStack& stack : gers) {
    const GerProto* proto = catalog_->FindAnyGer(stack.item_id);
    if (proto == nullptr) {
      std::printf("[world] mail %llu wants ger %u that is not in xml/general or supergeneral\n",
                  static_cast<unsigned long long>(mail_id),
                  static_cast<unsigned>(stack.item_id));
      continue;
    }
    // Same cap the shop uses: the row is server-authored, but a corrupted reply
    // must not spin here either.
    for (uint32_t i = 0; i < stack.count && role->gers.size() < 200; ++i) {
      Ger ger;
      ger.type_id = proto->type_id;
      ger.star = proto->star;
      role->gers.push_back(ger);
    }
  }
  role->RemoveMail(static_cast<int64_t>(mail_id));
  // One transaction: the reward and the delete it was paid for land together.
  repository_->SaveRole(*role);
  if (!gers.empty()) {
    PushGerBookAcquired(role->id, book_before.rows, book_before.dept_levels, *role);
  }
  out->WriteU8(kMailDrawOk);
  PushCurrency(session);  // 20007/20008/20006/20041 attachments land on the role
  std::printf("[world] mail claim role=%lld mail=%llu items=%zu gers=%zu gold=%lld "
              "diamond=%lld badge=%llu medal=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned long long>(mail_id),
              granted.items.size(), gers.size(), static_cast<long long>(role->gold),
              static_cast<long long>(role->diamond),
              static_cast<unsigned long long>(role->badge), role->pvp_point);
}

void World::OnMailDrawAll(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // The 批量领取 button carries no body: it means "every mail that has something
  // to claim", across boxes, in one reply. The client turns the p_reward blocks
  // into a TK_LayerRewardMore popup and does not refresh its list afterwards.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU16(0);
    out->WriteU8(kMailDrawAllNothing);
    return;
  }
  std::vector<int64_t> claimed;
  std::vector<RewardEntry> entries;
  uint32_t coin = 0;
  uint32_t diamond = 0;
  std::vector<std::pair<uint32_t, uint32_t>> gers;
  for (const Mail& mail : role->mails) {
    if (mail.items.empty() && mail.gers.empty()) continue;
    for (const ItemStack& stack : mail.items) {
      // 20007/20008 are the gold and diamond currencies: they live on the role
      // and get their own two counters in the reply block.
      if (stack.item_id == kGoldItemId) coin += stack.count;
      else if (stack.item_id == kDiamondItemId) diamond += stack.count;
      entries.push_back(RewardEntry{1, stack.item_id, stack.count});
    }
    for (const ItemStack& stack : mail.gers) {
      entries.push_back(RewardEntry{2, stack.item_id, stack.count});
      gers.emplace_back(stack.item_id, stack.count);
    }
    claimed.push_back(mail.id);
  }
  if (claimed.empty()) {
    out->WriteU16(0);
    out->WriteU8(kMailDrawAllNothing);  // the client shows its "nothing" tip
    return;
  }
  // GrantRewards credits the non-currency items and the four currencies; coin and
  // diamond were accumulated above only for the reply, which needs them as
  // numbers rather than as bag stacks. 徽章 has a counter of its own in the block
  // (reputation, the 5th u32 of TK_RewardData::init), while 竞技场奖章 has none, so
  // it rides along as an item row and the popup draws its icon that way.
  const GrantedRewards granted = GrantRewards(role, entries);
  // The bag only refreshes on cs_item_bag (0x2969) and the client does not
  // resend that while a panel is open, so a grant must say what it added.
  PushItems(session, granted.items, granted.new_items);
  std::vector<std::pair<uint32_t, uint32_t>> items;
  items.reserve(granted.items.size() + 1);
  for (const RewardEntry* entry : granted.items) items.emplace_back(entry->value, entry->count);
  if (granted.medal != 0) items.emplace_back(kArenaMedalItemId, granted.medal);
  for (const auto& [ger_type, ger_count] : gers) {
    const GerProto* proto = catalog_->FindAnyGer(ger_type);
    if (proto == nullptr) continue;
    for (uint32_t i = 0; i < ger_count && role->gers.size() < 200; ++i) {
      Ger ger;
      ger.type_id = proto->type_id;
      ger.star = proto->star;
      role->gers.push_back(ger);
    }
  }
  for (int64_t mail_id : claimed) role->RemoveMail(mail_id);
  repository_->SaveRole(*role);
  out->WriteU16(1);  // one p_reward block for the whole batch
  WriteRewardInfo(out, coin, 0, 0, diamond, granted.badge, items, gers);
  out->WriteU8(kMailDrawOk);
  if (coin != 0 || diamond != 0 || granted.badge != 0 || granted.medal != 0) {
    PushCurrency(session);
  }
  std::printf("[world] mail claim all role=%lld mails=%zu coin=%u diamond=%u badge=%u "
              "medal=%u items=%zu gers=%zu\n",
              static_cast<long long>(role->id), claimed.size(), coin, diamond, granted.badge,
              granted.medal, items.size(), gers.size());
}

void World::OnMailDelete(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint64_t mail_id = 0;
  uint8_t box = 0;
  Role* role = RoleOf(session);
  // The body is {u64 mailId, u8 table}: the table byte is only the id's box, the
  // id is what identifies the mail.
  if (role == nullptr || !in->ReadU64(&mail_id) || !in->ReadU8(&box)) {
    out->WriteU8(kMailDeleteMissing);
    return;
  }
  if (!role->RemoveMail(static_cast<int64_t>(mail_id))) {
    out->WriteU8(kMailDeleteMissing);
    return;
  }
  repository_->SaveRole(*role);
  out->WriteU8(kMailDeleteOk);
  std::printf("[world] mail delete role=%lld mail=%llu box=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned long long>(mail_id),
              static_cast<unsigned>(box));
}

void World::OnMailGrant(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // Test-only (kCmdMailGrant): authoring a mail is not something the shipped
  // client can do for a system mailbox, so the slice test creates its own.
  uint8_t box = 0;
  uint16_t tid = 0;
  std::string content;
  uint16_t item_id = 0;
  uint32_t item_count = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU8(&box) || !in->ReadU16(&tid) ||
      !in->ReadString(&content) || !in->ReadU16(&item_id) || !in->ReadU32(&item_count) ||
      box < 1 || box > kMailBoxCount) {
    out->WriteU8(0);
    out->WriteU64(0);
    return;
  }
  // Optional tail for tests: u16 ger_id + u32 ger_count. Existing callers stop
  // after item_count, so the layout stays backward compatible.
  uint16_t ger_id = 0;
  uint32_t ger_count = 0;
  if (in->readable() >= 6) {
    (void)in->ReadU16(&ger_id);
    (void)in->ReadU32(&ger_count);
  }
  Mail mail;
  mail.box = box;
  mail.tid = tid;
  mail.content = content;
  mail.send_time = static_cast<uint32_t>(std::time(nullptr));
  if (item_id != 0 && item_count != 0) mail.items.push_back(ItemStack{item_id, item_count});
  if (ger_id != 0 && ger_count != 0) mail.gers.push_back(ItemStack{ger_id, ger_count});
  Mail* added = role->AddMail(std::move(mail));
  repository_->SaveRole(*role);  // assigns the row id the client will claim with
  out->WriteU8(1);
  out->WriteU64(static_cast<uint64_t>(added->id));
  std::printf("[world] mail grant role=%lld mail=%lld box=%u tid=%u item=%u x%u\n",
              static_cast<long long>(role->id), static_cast<long long>(added->id),
              static_cast<unsigned>(box), static_cast<unsigned>(tid),
              static_cast<unsigned>(item_id), static_cast<unsigned>(item_count));
}

void World::OnGatherGetList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_gather_get_list 0x2d51 / sc_gather_get_list 0x2d52. Loading asks kinds
  // 1..5. The client rebuilds each TK_DataShowPic array from one flat u32 list:
  // kind 1 encodes (shape * 10000000 + gerId), kinds 2/3 carry item ids, kind 4
  // carries role-skin ids, kind 5 carries head-frame ids.
  uint8_t kind = 0;
  if (in != nullptr) in->ReadU8(&kind);
  Role* role = RoleOf(session);
  std::vector<uint32_t> rows;
  if (role != nullptr) {
    std::unordered_set<uint32_t> seen;
    if (kind == 1) {
      for (const Ger& ger : role->gers) {
        if (ger.type_id == 0 || ger.type_id > 0xFFFF) continue;
        if (!seen.insert(ger.type_id).second) continue;
        const GerProto* proto = catalog_->FindGer(ger.type_id);
        // PM_MMOCampaignManager::getGerAnimationByGerIDByShape only knows
        // shapes 1..3; a larger byte falls into the fallback text id whose
        // entrance spine path is absent and crashes PM_AbsolvedEntranceWnd.
        const uint32_t shape = proto == nullptr
                                   ? 1u
                                   : std::min<uint32_t>(
                                         3u, std::max<uint32_t>(1u, proto->star));
        rows.push_back(shape * 10000000u + (ger.type_id & 0xFFFFu));
      }
    } else if (kind == 2 || kind == 3) {
      for (const ItemStack& item : role->items) {
        if (item.item_id == 0 || item.item_id > 0xFFFF) continue;
        if (catalog_->FindItem(item.item_id) == nullptr) continue;
        if (!seen.insert(item.item_id).second) continue;
        rows.push_back(item.item_id);
      }
    } else if (kind == 5) {
      for (uint32_t frame_id : catalog_->role_head_frames()) {
        if (frame_id == 0 || !seen.insert(frame_id).second) continue;
        rows.push_back(frame_id);
      }
    }
  }
  out->WriteU8(kind);
  const size_t count = std::min<size_t>(rows.size(), 0xFFFF);
  out->WriteU16(static_cast<uint16_t>(count));
  for (size_t i = 0; i < count; ++i) out->WriteU32(rows[i]);
}

void World::OnPkqBookBitFlag(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_pkqBook_bit_flag 0x608e asks for one PM_CommonDataManager flag. The
  // client's 0x608f parser is sc_pkqBook_set_bit_flag {u64 key, u8 value}, so
  // the reply echoes the key and the stored (default 0) flag.
  uint64_t key = 0;
  if (in != nullptr) in->ReadU64(&key);
  Role* role = RoleOf(session);
  uint8_t value = 0;
  if (role != nullptr) {
    const auto it = role->common_flags.find(key);
    if (it != role->common_flags.end()) value = it->second;
  }
  out->WriteU64(key);
  out->WriteU8(value);
}

void World::OnPkqBookSetBitFlag(SessionState* session, SerBuffer* in,
                               SerBuffer* out) {
  uint64_t key = 0;
  uint8_t value = 0;
  if (in != nullptr) {
    in->ReadU64(&key);
    in->ReadU8(&value);
  }
  Role* role = RoleOf(session);
  if (role != nullptr) {
    role->common_flags[key] = value;
    role->common_flags_dirty = true;
    repository_->SaveRole(*role);
  }
  out->WriteU64(key);
  out->WriteU8(value);
}

void World::OnMaintaskBitFlag(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_maintask_bit_flag 0x4015. 0x4016 (sc_maintask_bit_flag) reads
  // {u64 functionPart, u8 flag}; value 0 resets the tutorial to firstStepID.
  uint64_t key = 0;
  if (in != nullptr) in->ReadU64(&key);
  Role* role = RoleOf(session);
  uint8_t value = 0;
  if (role != nullptr) {
    const auto it = role->maintask_flags.find(key);
    if (it != role->maintask_flags.end()) value = it->second;
  }
  out->WriteU64(key);
  out->WriteU8(value);
}

void World::OnMaintaskSetBitFlag(SessionState* session, SerBuffer* in,
                                SerBuffer* out) {
  uint64_t key = 0;
  uint8_t value = 0;
  if (in != nullptr) {
    in->ReadU64(&key);
    in->ReadU8(&value);
  }
  Role* role = RoleOf(session);
  if (role != nullptr) {
    role->maintask_flags[key] = value;
    role->maintask_flags_dirty = true;
    repository_->SaveRole(*role);
  }
  out->WriteU64(key);
  out->WriteU8(value);
}

void World::OnRace2KnockoutFighter(SessionState* session, SerBuffer* in,
                                   SerBuffer* out) {
  // cs_race2_knockout_fighter 0x348b -> sc_race2_knockout_fighter 0x348c.
  // Five knockout rows per area (fight_type 31..34); the group layer filters
  // by fight_type % 10 == area. Each row carries two arena_fighter records and
  // the match metadata race2_fight_info::read parses.
  if (in != nullptr) {
    uint32_t param = 0;
    in->ReadU32(&param);  // stage/area selector; catalog supplies every area
  }
  Role* role = RoleOf(session);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  uint64_t base_power = role == nullptr ? 0 : FightPowerOf(*catalog_, *role);
  const uint16_t total = 20;
  out->WriteU16(total);
  for (uint32_t area = 1; area <= 4; ++area) {
    for (uint32_t idx = 0; idx < 5; ++idx) {
      out->WriteU16(2);  // arena_fighter count
      for (uint32_t side = 0; side < 2; ++side) {
        const bool mine = side == 0 && role != nullptr;
        const uint32_t other = 200000u + area * 100u + idx * 2u + side;
        const uint32_t role_id = mine ? static_cast<uint32_t>(role->id) : other;
        const std::string name = mine ? role->name
                                      : ("KingRival" + std::to_string(other));
        out->WriteU32(role_id);
        out->WriteString(name);
        out->WriteU8(side == 0 ? 1 : 0);
        out->WriteU8(0);
        out->WriteU32(1);  // head
        out->WriteU64(0);
        out->WriteU64(base_power + other);
        out->WriteU8(0);
        out->WriteU32(role == nullptr ? 1 : role->level);
        out->WriteU32(0);
        out->WriteU16(0);
        out->WriteU32(0);
      }
      out->WriteU32(now > idx * 60u ? now - idx * 60u : now);
      out->WriteU8((idx & 1u) == 0 ? 2 : 1);  // scoreA
      out->WriteU8((idx & 1u) == 0 ? 1 : 0);  // scoreB
      out->WriteU32(area * 100u + idx + 1u);  // fight_rec_id
      out->WriteU32(0);
      out->WriteU32(30u + area);  // fight_type: area = type % 10
      out->WriteU8(6);            // dicenumA
      out->WriteU8(6);            // dicenumB
    }
  }
}

void World::OnRace2OpenClose(SessionState* session, SerBuffer* in,
                             SerBuffer* out) {
  // cs_race2_openclose 0x3485 -> sc_race2_openclose 0x3486. The client calls
  // this when PM_LayerKingRaceGroup enters (1) and leaves (0); its handler
  // reads one byte and ignores it, so echo the requested flag.
  uint8_t open = 0;
  if (in != nullptr) in->ReadU8(&open);
  open = open == 0 ? 0 : 1;
  out->WriteU8(open);
  std::printf("[world] race2 openclose role=%lld open=%u\n",
              static_cast<long long>(
                  session == nullptr || RoleOf(session) == nullptr
                      ? 0
                      : RoleOf(session)->id),
              open);
}

void World::OnRace2Info(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_race2_info 0x3481 -> sc_race2_info 0x3482. Until a KingRace season is
  // scheduled, report the valid empty state: stage 0, no groups, no fighters,
  // no replay. sc_race2_info @0x176649c reads this exact sequence and leaves
  // all its arrays empty instead of iterating a bogus count.
  out->WriteU8(0);   // stage
  out->WriteU16(0);  // group id count
  out->WriteU8(0);   // signup flag
  out->WriteU8(0);   // stage flag
  out->WriteU16(0);  // fighter count
  out->WriteU32(0);  // last replay id
  std::printf("[world] race2 info role=%lld stage=0 groups=0 fighters=0\n",
              static_cast<long long>(
                  session == nullptr || RoleOf(session) == nullptr
                      ? 0
                      : RoleOf(session)->id));
}

void World::OnRace2GetFightRec(SessionState* session, SerBuffer* in,
                               SerBuffer* out) {
  // cs_race2_get_fight_rec 0x3496 {u32 recID} -> 0x3497 (empty body). The
  // client's sc_race2_get_fight_rec is a no-op, while PM_LayerKingRaceReplay
  // treats the 0x3497 header as a cue to reload the fight rows already cached
  // from sc_race2_knockout_fighter. Replying with the right command id is what
  // unblocks that reload.
  uint32_t rec_id = 0;
  if (in != nullptr) in->ReadU32(&rec_id);
  (void)out;
  std::printf("[world] race2 get_fight_rec role=%lld rec=%u\n",
              static_cast<long long>(
                  session == nullptr || RoleOf(session) == nullptr
                      ? 0
                      : RoleOf(session)->id),
              rec_id);
}

void World::OnTrumpetRecentList(SessionState* session, SerBuffer* in,
                                SerBuffer* out) {
  (void)session;
  // cs_trumpet_recent_list 0x38a8 -> sc_trumpet_recent_list 0x38ad (not +1).
  // The server keeps no horn history table; answer the requested channel with
  // an empty list (valid u8 kind + u16 count 0).
  uint8_t kind = 1;
  if (in != nullptr) in->ReadU8(&kind);
  out->WriteU8(kind);
  out->WriteU16(0);
}

void World::OnTrainerRearInfo(SessionState* session, SerBuffer* in,
                              SerBuffer* out) {
  // cs_trainerRear_info 0x41a3 body {u8 which} -> sc_trainerRear_info 0x41a4.
  // Request 1 asks the product (孵蛋) list; request 0 asks the brood (待孵化) list.
  // The client clears the matching array from the `clearWhich` byte.
  uint8_t which_req = 1;
  if (in != nullptr) in->ReadU8(&which_req);
  const bool products = which_req != 0;
  out->WriteU8(1);
  out->WriteU8(products ? 1 : 2);
  Role* role = RoleOf(session);
  if (products && role != nullptr && !role->gers.empty()) {
    out->WriteU16(1);
    out->WriteU8(1);  // sort index (local_e)
    out->WriteU8(1);  // local_d 1 = ProductData
    out->WriteU16(2);  // two parent slots
    for (size_t side = 0; side < 2; ++side) {
      const Ger& ger = role->gers[std::min(side, role->gers.size() - 1)];
      out->WriteU32(ger.type_id);
      out->WriteU8(ger.star);
    }
    const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
    out->WriteU32(now + 600u);
    out->WriteU32(600u);
  } else {
    out->WriteU16(0);
  }
}

void World::OnNanmBuff(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // 勇气鼓舞. The three buttons send {u8 tier} (see kCmdNanmBuff) and the reply is
  // {u8 (discarded by the client), u8 status}; success additionally pushes
  // sc_nanm_buff_sync (0x3088) with the new percent, which is what makes the
  // panel redraw 全体加攻+X% and play its animation without a reopen.
  Role* role = RoleOf(session);
  uint8_t tier = 0;
  if (role == nullptr || !in->ReadU8(&tier)) {
    out->WriteU8(0);
    out->WriteU8(kNanmBuffNoMoney);
    return;
  }
  if (tier < 1 || tier > kNanmBuffTiers.size()) {
    out->WriteU8(tier);
    out->WriteU8(kNanmBuffNoMoney);
    return;
  }
  const NanmBuffTier& spec = kNanmBuffTiers[tier - 1];
  // The panel shows one number, so a purchase only ever raises it: buying a
  // weaker tier after a stronger one would charge for nothing.
  if (spec.percent <= role->nanm_buff_percent) {
    out->WriteU8(tier);
    out->WriteU8(kNanmBuffLowerTier);
    std::printf("[world] nanm buff role=%lld tier=%u refused: already at %u%%\n",
                static_cast<long long>(role->id), static_cast<unsigned>(tier),
                role->nanm_buff_percent);
    return;
  }
  const bool affordable = spec.currency == kCurrencyDiamond
                              ? role->diamond >= static_cast<int64_t>(spec.price)
                              : role->gold >= static_cast<int64_t>(spec.price);
  if (!affordable) {
    out->WriteU8(tier);
    out->WriteU8(kNanmBuffNoMoney);
    std::printf("[world] nanm buff role=%lld tier=%u refused: price=%u currency=%u "
                "gold=%lld diamond=%lld\n",
                static_cast<long long>(role->id), static_cast<unsigned>(tier),
                static_cast<unsigned>(spec.price), static_cast<unsigned>(spec.currency),
                static_cast<long long>(role->gold),
                static_cast<long long>(role->diamond));
    return;
  }
  if (spec.currency == kCurrencyDiamond) {
    role->diamond -= static_cast<int64_t>(spec.price);
    role->AddDailyCounter(LocalDay(static_cast<int64_t>(std::time(nullptr))),
                          kDailySpendDiamond, spec.price);
  } else {
    role->gold -= static_cast<int64_t>(spec.price);
  }
  // The card also promises 徽章, and 徽章 is a currency the role already owns
  // (role.badge, currency 3), so the purchase pays it like any other reward list.
  role->badge += spec.badge;
  role->nanm_buff_percent = spec.percent;
  repository_->SaveRole(*role);
  // The diamond tiers feed 145 (消耗 N 钻); the gold tier does not.
  if (spec.currency == kCurrencyDiamond) {
    PushTaskChange(session, {kTaskConditionSpendDiamond}, /*boxes=*/false);
  }
  out->WriteU8(tier);
  out->WriteU8(kNanmBuffOk);
  SerBuffer sync;
  sync.WriteU16(role->nanm_buff_percent);
  QueuePush(session->id, kScNanmBuffSync, sync.raw());
  PushCurrency(session);
  std::printf("[world] nanm buff role=%lld tier=%u percent=%u price=%u currency=%u "
              "badge=+%u gold=%lld diamond=%lld badge_total=%llu\n",
              static_cast<long long>(role->id), static_cast<unsigned>(tier),
              role->nanm_buff_percent, static_cast<unsigned>(spec.price),
              static_cast<unsigned>(spec.currency), spec.badge,
              static_cast<long long>(role->gold), static_cast<long long>(role->diamond),
              static_cast<unsigned long long>(role->badge));
}

// --- 查看他人信息 (M35) -----------------------------------------------------
// Four request ids answer with request+1: cs_ger_view_other (0x28B3) and
// cs_team_view_other (0x34D7) both open TK_SceneTeamCompare via
// TK_DataTeamCompare::read (u32 roleID, string name, u16 level, u128 power,
// u16 n + n x GerData::copyData, u16 swapCount + swap rows), while
// cs_ger_view_other_dtl (0x28CA) opens PM_LayerRoleCompare via
// PM_RoleCompareDataMgr::Read (same header with a sex byte before the level,
// then gers, equips, formation swaps, lieutenants, 5 trainer scalars, crystal
// states and online attributes). cs_team_view_other_dtl (0x34D9) only clears
// the loading toast, so its reply is empty. `roleID` is the target role's row
// id; a missing row still gets a well-formed empty frame so the loading toast
// clears instead of hanging.
Role* World::ResolveViewRole(SessionState* session, uint32_t role_id,
                             std::optional<Role>* storage) {
  if (role_id == 0) return nullptr;
  Role* self = RoleOf(session);
  if (self != nullptr && role_id == static_cast<uint32_t>(self->id)) return self;
  return ResolveHomeRole(static_cast<int64_t>(role_id), storage);
}

void World::WriteTeamCompare(const Role* target, uint32_t requested_id,
                             SerBuffer* out) {
  const uint32_t role_id = target == nullptr
                               ? requested_id
                               : static_cast<uint32_t>(target->id);
  out->WriteU32(role_id);
  out->WriteString(target == nullptr ? std::string() : target->name);
  out->WriteU16(target == nullptr ? 0u : target->level);
  out->WriteU64(0);  // fight power high half
  const uint64_t power =
      target == nullptr || catalog_ == nullptr ? 0 : FightPowerOf(*catalog_, *target);
  out->WriteU64(power);
  // TK_DataTeamCompare::read fills eight fixed GerData slots and stops at the
  // count; sending more than eight would leave the extra records unread.
  const size_t count = target == nullptr
                           ? 0
                           : std::min<size_t>(target->gers.size(), 8);
  out->WriteU16(static_cast<uint16_t>(count));
  for (size_t i = 0; i < count; ++i) {
    WriteGerSnapshot(*target, target->gers[i], out);
  }
  out->WriteU16(0);  // formation swap list
}

void World::WriteRoleCompareDetail(const Role* target, uint32_t requested_id,
                                   SerBuffer* out) {
  const uint32_t role_id = target == nullptr
                               ? requested_id
                               : static_cast<uint32_t>(target->id);
  out->WriteU32(role_id);
  out->WriteString(target == nullptr ? std::string() : target->name);
  // The role row has no sex column (same convention as arena/guild rows): 1
  // selects the client's default male trainer and the default role skin.
  out->WriteU8(1);
  out->WriteU16(target == nullptr ? 0u : target->level);
  out->WriteU64(0);  // fight power high half
  const uint64_t power =
      target == nullptr || catalog_ == nullptr ? 0 : FightPowerOf(*catalog_, *target);
  out->WriteU64(power);
  const size_t count = target == nullptr
                           ? 0
                           : std::min<size_t>(target->gers.size(), 8);
  out->WriteU16(static_cast<uint16_t>(count));
  for (size_t i = 0; i < count; ++i) {
    WriteGerSnapshot(*target, target->gers[i], out);
  }
  out->WriteU16(0);  // trainer equipment rows
  out->WriteU16(0);  // formation swap rows
  out->WriteU16(0);  // lieutenants
  out->WriteU32(0);  // trainer+0x04 head/avatar id
  out->WriteU8(0);   // trainer+0x08
  out->WriteU32(0);  // trainer+0x0c
  out->WriteU32(0);  // trainer+0x10
  out->WriteU32(0);  // trainer+0x38 role skin id
  out->WriteU16(0);  // crystal/physics state rows
  out->WriteU16(0);  // online attribute rows
}

void World::OnGerViewOther(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint32_t target_id = 0;
  if (!in->ReadU32(&target_id)) return;
  std::optional<Role> storage;
  Role* target = ResolveViewRole(session, target_id, &storage);
  WriteTeamCompare(target, target_id, out);
  std::printf("[world] ger view other role=%lld target=%u found=%d gers=%zu\n",
              static_cast<long long>(session == nullptr ? 0 : session->role_id),
              target_id, target == nullptr ? 0 : 1,
              target == nullptr ? 0 : std::min<size_t>(target->gers.size(), 8));
}

void World::OnGerViewOtherDtl(SessionState* session, SerBuffer* in,
                              SerBuffer* out) {
  uint32_t target_id = 0;
  if (!in->ReadU32(&target_id)) return;
  std::optional<Role> storage;
  Role* target = ResolveViewRole(session, target_id, &storage);
  WriteRoleCompareDetail(target, target_id, out);
  std::printf("[world] ger view other dtl role=%lld target=%u found=%d gers=%zu\n",
              static_cast<long long>(session == nullptr ? 0 : session->role_id),
              target_id, target == nullptr ? 0 : 1,
              target == nullptr ? 0 : std::min<size_t>(target->gers.size(), 8));
}

void World::OnTeamViewOther(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint32_t target_id = 0;
  if (!in->ReadU32(&target_id)) return;
  std::optional<Role> storage;
  Role* target = ResolveViewRole(session, target_id, &storage);
  WriteTeamCompare(target, target_id, out);
  std::printf("[world] team view other role=%lld target=%u found=%d gers=%zu\n",
              static_cast<long long>(session == nullptr ? 0 : session->role_id),
              target_id, target == nullptr ? 0 : 1,
              target == nullptr ? 0 : std::min<size_t>(target->gers.size(), 8));
}

void World::OnTeamViewOtherDtl(SessionState* session, SerBuffer* in,
                               SerBuffer* out) {
  (void)session;
  (void)in;
  // TK_TeamData::sc_team_view_other_dtl only removes the loading message; no
  // field is read from the frame.
  (void)out;
}

void World::OnHeartbeat(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)session;
  (void)in;
  out->WriteU8(0);
  out->WriteU64(tick_);
}

}  // namespace pkq
