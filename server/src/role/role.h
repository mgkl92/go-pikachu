// A role belongs to one account and one zone. Its display name is not unique
// and is never used for lookup; every reference goes through role.uuid.
#ifndef MGKL_PKQGO_ROLE_ROLE_H_
#define MGKL_PKQGO_ROLE_ROLE_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "store/database.h"
#include "store/uuid.h"

namespace mgkl {

class Writer;

// The homeland buildings our town draws, keyed by the shipped server build
// type: 1 任务大厅, 2 种植园, 3 魔藤. Every one of them has 20 levels in
// `buildings_up_level` (buildings_up_level > build_level), so the cap is shared.
inline constexpr uint16_t kMaxBuildingLevel = 20;
inline constexpr uint16_t kBuildingKinds[] = {1, 2, 3};
inline constexpr uint8_t kBuildingStage = 1;

struct Building {
  uint16_t kind = 0;
  uint16_t level = 0;
};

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
  // One row per kind; a role created before the table existed has none, and the
  // caller then treats the missing rows as unbuilt.
  std::vector<Building> LoadBuildings(
      const Uuid& role_uuid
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
// The shipped sc_home_info layout: [u8 stage][u16 n]{[u32 kind][u32 level]
// [u32 max]}[u32 win_rate]. No result code: the client reads it field by field.
void WriteHomeInfo(
    const std::vector<Building>& buildings,
    Writer* out
);

}  // namespace mgkl

#endif  // MGKL_PKQGO_ROLE_ROLE_H_
