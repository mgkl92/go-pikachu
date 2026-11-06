// Domain model for the MVP vertical slice: account, role, spirits, items.
#ifndef PKQ_DOMAIN_HPP_
#define PKQ_DOMAIN_HPP_

#include <cstdint>
#include <string>
#include <vector>

namespace pkq {

// A spirit owned by a role. `type_id` indexes the client's `general` table.
struct Ger {
  int64_t id = 0;
  uint32_t type_id = 0;
  uint8_t star = 0;
  uint16_t level = 1;
  uint32_t exp = 0;
};

struct ItemStack {
  uint32_t item_id = 0;
  uint32_t count = 0;
};

struct Account {
  int64_t id = 0;
  std::string name;
  std::string token;
};

// `exp_to_next` is injected by the caller so the curve stays configurable.
using ExpCurve = uint32_t (*)(uint32_t level);

struct Role {
  int64_t id = 0;
  int64_t account_id = 0;
  std::string name;
  uint16_t level = 1;
  uint32_t exp = 0;
  int64_t gold = 0;
  int64_t diamond = 0;
  uint16_t energy = 120;
  // Unix seconds the current energy interval started from (schema v2). The
  // offline regeneration divides the elapsed time by kEnergyRegenSeconds and
  // keeps the remainder here; 0 means "clock never ran" (legacy rows).
  int64_t energy_updated_at = 0;
  uint32_t highest_stage = 0;
  std::vector<Ger> gers;
  std::vector<ItemStack> items;

  [[nodiscard]] Ger* FindGer(int64_t ger_id);
  [[nodiscard]] const Ger* FindGer(int64_t ger_id) const;
  [[nodiscard]] ItemStack* FindItem(uint32_t item_id);
  [[nodiscard]] const ItemStack* FindItem(uint32_t item_id) const;
  bool AddItem(uint32_t item_id, uint32_t count);
  bool ConsumeItem(uint32_t item_id, uint32_t count);
  // Adds role exp, rolling levels over while the curve allows it.
  void AddExp(uint32_t amount, ExpCurve exp_to_next);
  // Adds exp to one spirit, rolling its level over.
  bool AddGerExp(int64_t ger_id, uint32_t amount, ExpCurve exp_to_next);
};

struct SessionState {
  uint64_t id = 0;
  std::string peer;
  int64_t account_id = 0;
  int64_t role_id = 0;
  // Name sent by cs_rolename_check: the role-create flow picks the name before
  // it asks for cs_account_create, which itself carries no name.
  std::string pending_role_name;
  [[nodiscard]] bool LoggedIn() const { return role_id != 0; }
};

}  // namespace pkq

#endif  // PKQ_DOMAIN_HPP_
