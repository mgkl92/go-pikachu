#include "world_internal.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pkq {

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
  RecordBattleDamage(session, battle.player_damage);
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
  RecordBattleDamage(session, result.player_damage);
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

}  // namespace pkq
