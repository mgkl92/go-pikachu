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

}  // namespace mgkl
