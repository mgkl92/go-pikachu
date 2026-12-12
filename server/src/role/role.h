// A role belongs to one account and one zone. Its display name is not unique
// and is never used for lookup; every reference goes through role.uuid.
#ifndef MGKL_PKQGO_ROLE_ROLE_H_
#define MGKL_PKQGO_ROLE_ROLE_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "store/database.h"
#include "store/uuid.h"

namespace mgkl {

class Writer;

struct Role {
  Uuid uuid{};
  Uuid account_uuid{};
  uint32_t zone_id = 0;
  std::string name;
  uint16_t level = 1;
  uint64_t exp = 0;
  uint64_t gold = 0;
  uint32_t diamond = 0;
  // 徽章: the arena medal the shipped client reads as setReputation.
  uint64_t reputation = 0;
  uint16_t energy = 120;
  uint8_t vip_level = 0;
};

class RoleStore {
 public:
  explicit RoleStore(
      Database* db
  ) : db_(db) {}

  std::optional<Role> LoadByAccountZone(
      const Uuid& account_uuid,
      uint32_t zone_id
  );
  std::optional<Role> LoadByUuid(
      const Uuid& role_uuid
  );
  std::optional<Role> Create(
      const Uuid& account_uuid,
      uint32_t zone_id,
      std::string_view name
  );
  bool Save(
      const Role& role
  );

 private:
  Database* db_;
};

std::string TrimRoleName(
    std::string_view name
);
bool IsValidRoleName(
    std::string_view name
);

void WriteRoleSummary(
    const Role& role,
    Writer* out
);
// `exp_next` is the curve's exp-to-next for the role's level; it is 0 when no
// curve is configured, and the client then draws an empty bar.
void WriteRoleInfo(
    const Role& role,
    uint64_t exp_next,
    Writer* out
);

}  // namespace mgkl

#endif  // MGKL_PKQGO_ROLE_ROLE_H_
