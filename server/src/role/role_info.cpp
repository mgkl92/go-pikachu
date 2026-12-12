#include "role/role.h"
#include "wire/codec.h"

namespace mgkl {

void WriteRoleSummary(
    const Role& role,
    Writer* out
) {
  out->Raw(role.uuid.bytes);
  out->Str(role.name);
  out->U16(role.level);
}

void WriteRoleInfo(
    const Role& role,
    uint64_t exp_next,
    Writer* out
) {
  WriteRoleSummary(role, out);
  out->U64(role.exp);
  out->U64(role.gold);
  out->U32(role.diamond);
  out->U16(role.energy);
  out->U8(role.vip_level);
  // Appended after the vip byte so the fields above keep their offsets.
  out->U64(exp_next);
  out->U64(role.reputation);
}

void WriteHomeInfo(
    const std::vector<Building>& buildings,
    Writer* out
) {
  out->U8(kBuildingStage);
  out->U16(static_cast<uint16_t>(buildings.size()));
  for (const Building& building : buildings) {
    out->U32(building.kind);
    out->U32(building.level);
    out->U32(kMaxBuildingLevel);
  }
  // 悬赏胜率需求: only the update panel shows it, and there is no bounty flow.
  out->U32(0);
}

}  // namespace mgkl
