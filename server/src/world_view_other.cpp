#include "world_internal.hpp"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <string>

namespace pkq {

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

}  // namespace pkq
