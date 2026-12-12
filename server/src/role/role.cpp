#include "role/role.h"

#include <SQLiteCpp/SQLiteCpp.h>

#include <cctype>
#include <ctime>
#include <mutex>

namespace mgkl {
namespace {

std::optional<Role> ReadRole(
    SQLite::Statement* query
) {
  const std::optional<Uuid> uuid = ColumnUuid(query->getColumn(0));
  const std::optional<Uuid> account_uuid = ColumnUuid(query->getColumn(1));
  if (!uuid.has_value() || !account_uuid.has_value()) return std::nullopt;

  Role role;
  role.uuid = *uuid;
  role.account_uuid = *account_uuid;
  role.zone_id = static_cast<uint32_t>(query->getColumn(2).getInt64());
  role.name = query->getColumn(3).getString();
  role.level = static_cast<uint16_t>(query->getColumn(4).getInt64());
  role.exp = static_cast<uint64_t>(query->getColumn(5).getInt64());
  role.gold = static_cast<uint64_t>(query->getColumn(6).getInt64());
  role.diamond = static_cast<uint32_t>(query->getColumn(7).getInt64());
  role.energy = static_cast<uint16_t>(query->getColumn(8).getInt64());
  role.vip_level = static_cast<uint8_t>(query->getColumn(9).getInt64());
  role.reputation = static_cast<uint64_t>(query->getColumn(10).getInt64());
  return role;
}

constexpr const char* kRoleColumns =
    "uuid, account_uuid, zone_id, name, level, exp, gold, diamond, energy, vip_level, "
    "reputation";

}  // namespace

std::string TrimRoleName(
    std::string_view name
) {
  size_t begin = 0;
  size_t end = name.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(name[begin])) != 0) ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(name[end - 1])) != 0) --end;
  return std::string(name.substr(begin, end - begin));
}

bool IsValidRoleName(
    std::string_view name
) {
  if (name.empty() || name.size() > 32) return false;
  for (const char c : name) {
    const unsigned char value = static_cast<unsigned char>(c);
    if (value < 0x20 || value == 0x7F) return false;
  }
  return true;
}

std::optional<Role> RoleStore::LoadByAccountZone(
    const Uuid& account_uuid,
    uint32_t zone_id
) {
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Statement query(
        db_->db(),
        std::string("SELECT ") + kRoleColumns + " FROM role WHERE account_uuid = ? AND zone_id = ?"
    );
    BindUuid(&query, 1, account_uuid);
    query.bind(2, zone_id);
    if (!query.executeStep()) return std::nullopt;
    return ReadRole(&query);
  } catch (const SQLite::Exception&) {
    return std::nullopt;
  }
}

std::optional<Role> RoleStore::LoadByUuid(
    const Uuid& role_uuid
) {
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Statement query(
        db_->db(), std::string("SELECT ") + kRoleColumns + " FROM role WHERE uuid = ?"
    );
    BindUuid(&query, 1, role_uuid);
    if (!query.executeStep()) return std::nullopt;
    return ReadRole(&query);
  } catch (const SQLite::Exception&) {
    return std::nullopt;
  }
}

std::optional<Role> RoleStore::Create(
    const Uuid& account_uuid,
    uint32_t zone_id,
    std::string_view name
) {
  const std::optional<Uuid> role_uuid = Uuid::Generate();
  if (!role_uuid.has_value()) return std::nullopt;
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Statement insert(
        db_->db(),
        "INSERT INTO role(uuid, account_uuid, zone_id, name, created_at) VALUES (?, ?, ?, ?, ?)"
    );
    BindUuid(&insert, 1, *role_uuid);
    BindUuid(&insert, 2, account_uuid);
    insert.bind(3, zone_id);
    insert.bind(4, std::string(name));
    insert.bind(5, static_cast<int64_t>(std::time(nullptr)));
    insert.exec();

    // The town ships built: one level 1 row per building the renderer draws.
    for (const uint16_t kind : kBuildingKinds) {
      SQLite::Statement building(db_->db(), "INSERT INTO role_building VALUES (?, ?, 1)");
      BindUuid(&building, 1, *role_uuid);
      building.bind(2, static_cast<int>(kind));
      building.exec();
    }

    Role role;
    role.uuid = *role_uuid;
    role.account_uuid = account_uuid;
    role.zone_id = zone_id;
    role.name = std::string(name);
    return role;
  } catch (const SQLite::Exception&) {
    return std::nullopt;
  }
}

bool RoleStore::Save(
    const Role& role
) {
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Statement update(
        db_->db(),
        "UPDATE role SET name = ?, level = ?, exp = ?, gold = ?, diamond = ?, energy = ?, "
        "vip_level = ?, reputation = ? WHERE uuid = ?"
    );
    update.bind(1, role.name);
    update.bind(2, role.level);
    update.bind(3, static_cast<int64_t>(role.exp));
    update.bind(4, static_cast<int64_t>(role.gold));
    update.bind(5, role.diamond);
    update.bind(6, role.energy);
    update.bind(7, role.vip_level);
    update.bind(8, static_cast<int64_t>(role.reputation));
    BindUuid(&update, 9, role.uuid);
    update.exec();
    return true;
  } catch (const SQLite::Exception&) {
    return false;
  }
}

std::vector<Building> RoleStore::LoadBuildings(
    const Uuid& role_uuid
) {
  try {
    std::lock_guard<std::mutex> lock(db_->mutex());
    SQLite::Statement query(
        db_->db(), "SELECT kind, level FROM role_building WHERE role_uuid = ? ORDER BY kind"
    );
    BindUuid(&query, 1, role_uuid);
    std::vector<Building> buildings;
    while (query.executeStep()) {
      Building building;
      building.kind = static_cast<uint16_t>(query.getColumn(0).getInt());
      building.level = static_cast<uint16_t>(query.getColumn(1).getInt());
      buildings.push_back(building);
    }
    return buildings;
  } catch (const SQLite::Exception&) {
    return {};
  }
}

}  // namespace mgkl
