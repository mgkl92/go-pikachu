#include "world_internal.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

namespace pkq {

namespace {

// xml/item/trainer_career 饲育 (career type 2): level 1 unlocks 2 seats, then
// 3/4/6/8 at levels 2..5. Level 0 (career locked) has no seat at all.
uint8_t BroodSeatCapacity(uint8_t career_level) {
  static constexpr uint8_t kSeats[] = {0, 2, 3, 4, 6, 8};
  if (career_level == 0) return 0;
  if (career_level >= 5) return 8;
  return kSeats[career_level];
}

BroodMachine* FindBroodMachine(Role* role, uint8_t kind, uint8_t slot) {
  if (role == nullptr) return nullptr;
  for (BroodMachine& machine : role->brood_machines) {
    if (machine.occupied() && machine.kind == kind && machine.slot == slot) {
      return &machine;
    }
  }
  return nullptr;
}

const BroodMachine* FindBroodMachine(const Role& role, uint8_t kind,
                                     uint8_t slot) {
  for (const BroodMachine& machine : role.brood_machines) {
    if (machine.occupied() && machine.kind == kind && machine.slot == slot) {
      return &machine;
    }
  }
  return nullptr;
}

bool BroodGerBusy(const Role& role, uint64_t uid) {
  if (uid == 0 || uid > 0x7FFFFFFFFFFFFFFFULL) return true;
  const int64_t id = static_cast<int64_t>(uid);
  if (role.homeland_monster_uid == id) return true;
  if (std::find(role.formation.begin(), role.formation.end(), id) !=
      role.formation.end()) {
    return true;
  }
  if (std::find(role.mirage_team.begin(), role.mirage_team.end(), id) !=
      role.mirage_team.end()) {
    return true;
  }
  for (const Role::HomeCirrusState& state : role.home_cirrus) {
    if (state.ger_id == uid) return true;
  }
  return false;
}

bool BroodParentEligible(const Catalog& catalog, const Role& role,
                         uint64_t uid, const Ger** out_ger,
                         const GerProto** out_proto) {
  if (BroodGerBusy(role, uid)) return false;
  const Ger* ger = nullptr;
  for (const Ger& row : role.gers) {
    if (static_cast<uint64_t>(row.id) == uid) {
      ger = &row;
      break;
    }
  }
  if (ger == nullptr) return false;
  const GerProto* proto = catalog.FindAnyGer(ger->type_id);
  if (proto == nullptr || proto->is_light || proto->is_divine ||
      proto->is_mirage || proto->sub_star != 0 ||
      (ger->type_id >= 2 && ger->type_id <= 9) || ger->star != 0) {
    return false;
  }
  if (ger->type_id == 0 || ger->type_id > 0xFFFF) return false;
  *out_ger = ger;
  *out_proto = proto;
  return true;
}

void WriteBroodMachineBody(const BroodMachine* machine, SerBuffer* out) {
  if (machine == nullptr || !machine->occupied()) {
    out->WriteU16(0);
    out->WriteU32(0);
    out->WriteU32(0);
    return;
  }
  if (machine->kind == 1) {
    out->WriteU16(2);
    out->WriteU32(machine->parent1_type);
    out->WriteU8(machine->parent1_quality);
    out->WriteU32(machine->parent2_type);
    out->WriteU8(machine->parent2_quality);
  } else {
    out->WriteU16(1);
    out->WriteU32(machine->egg_item_id);
    out->WriteU8(1);  // per-entry count byte (client skips it)
  }
  out->WriteU32(static_cast<uint32_t>(machine->finish_at));
  out->WriteU32(machine->duration);
}

std::vector<uint16_t> BroodHatchPool(const Catalog& catalog, uint8_t star) {
  std::vector<uint16_t> pool;
  for (const auto& [id, proto] : catalog.gers()) {
    if (id == 0 || id > 0xFFFF) continue;
    if (id >= 2 && id <= 9) continue;  // experience cards are not spirits
    if (proto.is_light || proto.is_divine || proto.is_mirage ||
        proto.sub_star != 0) {
      continue;
    }
    if (star != 0 && proto.star != star) continue;
    if (proto.star < 2 || proto.star > 7) continue;
    pool.push_back(static_cast<uint16_t>(id));
  }
  std::sort(pool.begin(), pool.end());
  return pool;
}

// 协调训练师 response helpers. PM_BT_BodyPart::Read reads five u32s
// (position, level, level_max, exp, next_level_exp), then PM_RewardInfo, then
// u8 attrType + u64 attrValue. PM_BT_BalanceGer::Read prefixes the body-part
// list with {u32 gerTypeID, u32 tableID, u16 bodyCount}.
void WriteBalanceTrainerCost(const Catalog& catalog, uint8_t position_id,
                             const BalanceTrainerLevelProto& row,
                             uint32_t level, SerBuffer* out) {
  // PM_RewardInfo::Read: five u32 currency/reward fields, then item rows and
  // spirit rows. Only the breakthrough stage carries an item cost: one stone
  // 33109..33114 for that body part.
  out->WriteU32(0);
  out->WriteU32(0);
  out->WriteU32(0);
  out->WriteU32(0);
  out->WriteU32(0);
  const uint32_t item_id =
      (level == row.level_max && level < 100)
          ? catalog.BalanceBreakthroughItem(position_id)
          : 0;
  if (item_id != 0) {
    out->WriteU16(1);
    out->WriteU16(static_cast<uint16_t>(item_id));
    out->WriteU16(0);  // item level
    out->WriteU8(0);   // item rank
    out->WriteU16(static_cast<uint16_t>(kBalanceTrainerBreakthroughItemCount));
  } else {
    out->WriteU16(0);
  }
  out->WriteU16(0);  // spirit rewards
}

void WriteBalanceTrainerBodyPart(const Catalog& catalog,
                                 const BalanceTrainerPartProto& part,
                                 const BalanceTrainerPartState& state,
                                 SerBuffer* out) {
  const BalanceTrainerLevelProto* row =
      catalog.FindBalanceTrainerLevel(part.position_id, state.level);
  const BalanceTrainerLevelProto empty;
  const BalanceTrainerLevelProto& level_row = row == nullptr ? empty : *row;
  out->WriteU32(part.position_id);
  out->WriteU32(state.level);
  out->WriteU32(level_row.level_max);
  out->WriteU32(state.exp);
  out->WriteU32(level_row.level_exp);
  WriteBalanceTrainerCost(catalog, part.position_id, level_row, state.level, out);
  out->WriteU8(static_cast<uint8_t>(level_row.attr_type & 0xFF));
  out->WriteU64(level_row.attr_value);
}

void WriteBalanceTrainerRecord(const Catalog& catalog,
                               const BalanceTrainerGerProto& ger,
                               const Role* role, SerBuffer* out) {
  out->WriteU32(ger.ger_id);
  out->WriteU32(ger.id);
  out->WriteU16(static_cast<uint16_t>(ger.parts.size()));
  for (const BalanceTrainerPartProto& part : ger.parts) {
    const BalanceTrainerPartState state =
        role == nullptr
            ? BalanceTrainerPartState{}
            : role->GetBalanceTrainerPart(ger.ger_id, part.position_id);
    WriteBalanceTrainerBodyPart(catalog, part, state, out);
  }
}


// ---- 精灵养成 (PM_RaiseManager, M54 A2 切片 12) response helpers -----------
// The client tables under xml/pet (pet_ger, pet_ger_exp, pet_ger_map,
// pet_ger_eat, pet_ger_uprank, pet_ger_effect, pet_ger_unlock_ground,
// pet_ger_raise_reward, pet_ger_rank_reward) drive every panel. The server only
// owns the per-role state: owned pets (4 scene slots each, 80 cap), scene
// status / adventure, current pet and the evolution counter.

std::vector<uint32_t> PetRaiseParseInts(const std::string& text) {
  std::vector<uint32_t> values;
  uint64_t current = 0;
  bool in_number = false;
  for (unsigned char c : text) {
    if (c >= '0' && c <= '9') {
      if (!in_number) {
        current = 0;
        in_number = true;
      }
      current = std::min<uint64_t>(999999999ULL, current * 10 + (c - '0'));
    } else if (in_number) {
      values.push_back(static_cast<uint32_t>(current));
      current = 0;
      in_number = false;
    }
  }
  if (in_number) values.push_back(static_cast<uint32_t>(current));
  return values;
}

uint32_t PetRaiseExtraFruitItemId(uint32_t effect_type) {
  switch (effect_type) {
    case 3: return 32124;  // 智力
    case 4: return 32123;  // 力量
    case 5: return 32125;  // 敏捷
    case 6: return 32127;  // 速度
    case 7: return 32126;  // 体质
    default: return 0;
  }
}

uint16_t PetRaiseNextUid(const Role& role) {
  uint32_t highest = 0;
  for (const PetRaisePetState& pet : role.pet_raise_pets) {
    highest = std::max<uint32_t>(highest, pet.uid);
  }
  if (highest < 0xFFFF) return static_cast<uint16_t>(highest + 1);
  for (uint32_t candidate = 1; candidate <= 0xFFFF; ++candidate) {
    if (role.FindPetRaisePet(static_cast<uint16_t>(candidate)) == nullptr) {
      return static_cast<uint16_t>(candidate);
    }
  }
  return 0;
}

void PetRaiseNormalizePet(const Catalog& catalog, PetRaisePetState* pet) {
  if (pet == nullptr) return;
  const uint16_t max_level = catalog.PetRaiseMaxLevel();
  uint16_t level = catalog.PetRaiseLevelForGrowth(pet->growth);
  if (max_level != 0 && level > max_level) level = max_level;
  if (level == 0) level = 1;
  pet->level = level;
  pet->satiety = std::min<uint16_t>(pet->satiety, 200);
}

uint32_t PetRaiseSceneScore(const Role& role, uint8_t scene_id) {
  uint64_t score = 0;
  for (const PetRaisePetState& pet : role.pet_raise_pets) {
    if (pet.scene_id != scene_id) continue;
    score += pet.growth / 10;
  }
  return static_cast<uint32_t>(std::min<uint64_t>(score, 0xFFFFFFFFULL));
}

size_t PetRaiseScenePetCount(const Role& role, uint8_t scene_id) {
  size_t count = 0;
  for (const PetRaisePetState& pet : role.pet_raise_pets) {
    if (pet.scene_id == scene_id) ++count;
  }
  return count;
}

uint8_t PetRaiseFreeSlot(const Role& role, uint8_t scene_id) {
  bool used[kPetRaiseScenePets] = {false, false, false, false};
  for (const PetRaisePetState& pet : role.pet_raise_pets) {
    if (pet.scene_id == scene_id && pet.scene_slot < kPetRaiseScenePets) {
      used[pet.scene_slot] = true;
    }
  }
  for (uint8_t slot = 0; slot < kPetRaiseScenePets; ++slot) {
    if (!used[slot]) return slot;
  }
  return static_cast<uint8_t>(kPetRaiseScenePets);
}

bool PetRaiseSceneAllFinal(const Catalog& catalog, const Role& role,
                           uint8_t scene_id) {
  size_t count = 0;
  for (const PetRaisePetState& pet : role.pet_raise_pets) {
    if (pet.scene_id != scene_id) continue;
    ++count;
    if (catalog.FindPetRaiseUprank(pet.ger_id) != nullptr) return false;
  }
  return count == kPetRaiseScenePets;
}

void PetRaiseRecomputeSceneStatus(const Catalog& catalog, Role* role,
                                  uint8_t scene_id) {
  if (role == nullptr || scene_id < 1 || scene_id > kPetRaiseSceneCount) {
    return;
  }
  PetRaiseSceneState& scene = role->pet_raise_scenes[scene_id - 1];
  if (!scene.unlocked) return;
  if (PetRaiseSceneAllFinal(catalog, *role, scene_id)) {
    scene.status = 3;
  } else if (scene.status == 3) {
    scene.status = 1;
  }
}

void PetRaiseLocalTime(int64_t now, int* hour, int* minute) {
  const std::time_t tt = static_cast<std::time_t>(now);
  std::tm tm_value{};
  localtime_r(&tt, &tm_value);
  *hour = tm_value.tm_hour;
  *minute = tm_value.tm_min;
}

// Evaluates one `pet_ger_uprank.task%d` string against the current role/pet.
// The table only ships Chinese prose (e.g. 精灵等级大于20级,
// 时间在8:00-12:00, 喂养次数超过100次, 力量与敏捷属性差值小于5), so each known
// phrase is matched explicitly; unknown prose stays unmet rather than guessed.
bool PetRaiseTaskMet(const Role& role, const PetRaisePetState& pet,
                     const std::string& task, int64_t now) {
  const std::vector<uint32_t> nums = PetRaiseParseInts(task);
  const uint32_t need = nums.empty() ? 0u : nums[0];
  if (task.find("精灵等级大于") != std::string::npos) {
    return pet.level > need;
  }
  if (task.find("训练师等级大于") != std::string::npos) {
    return role.level > need;
  }
  if (task.find("时间在") != std::string::npos) {
    if (nums.size() < 4) return false;
    const int start = static_cast<int>(nums[0] * 60 + nums[1]);
    const int end = static_cast<int>(nums[2] * 60 + nums[3]);
    int hour = 0;
    int minute = 0;
    PetRaiseLocalTime(now, &hour, &minute);
    const int current = hour * 60 + minute;
    if (start <= end) return current >= start && current <= end;
    return current >= start || current <= end;
  }
  if (task.find("喂养次数超过") != std::string::npos) {
    return pet.feed_count > need;
  }
  if (task.find("消耗天赋点大于") != std::string::npos) {
    return TalentSpentPoints(role) > need;
  }
  if (task.find("同时拥有小精灵") != std::string::npos) {
    return role.pet_raise_pets.size() >= need;
  }
  if (task.find("上阵精灵数量等于") != std::string::npos) {
    size_t formation = 0;
    for (int64_t uid : role.formation) {
      if (uid != 0) ++formation;
    }
    return formation == need;
  }
  if (task.find("精灵饱食度在") != std::string::npos) {
    if (nums.size() < 2) return false;
    return pet.satiety >= nums[0] && pet.satiety <= nums[1];
  }
  if (task.find("冒险时间超过") != std::string::npos) {
    return role.pet_raise_adv_total > need * 3600u;
  }
  if (task.find("属性差值小于") != std::string::npos) {
    const size_t pos = task.find("属性差值小于");
    const std::string prefix = task.substr(0, pos);
    const char* names[5] = {"力量", "智慧", "敏捷", "体质", "速度"};
    std::vector<int> found;
    for (size_t i = 0; i < prefix.size() && found.size() < 2;) {
      int hit = -1;
      size_t hit_len = 0;
      for (int k = 0; k < 5; ++k) {
        const size_t len = std::strlen(names[k]);
        if (prefix.compare(i, len, names[k]) == 0) {
          hit = k;
          hit_len = len;
          break;
        }
      }
      if (hit >= 0) {
        found.push_back(hit);
        i += hit_len;
      } else {
        ++i;
      }
    }
    if (found.size() < 2) return false;
    const uint64_t a = pet.attrs[found[0]];
    const uint64_t b = pet.attrs[found[1]];
    const uint64_t diff = a > b ? a - b : b - a;
    return diff < need;
  }
  if (task.find("属性大于") != std::string::npos) {
    const char* names[5] = {"力量", "智慧", "敏捷", "体质", "速度"};
    for (int k = 0; k < 5; ++k) {
      const std::string phrase = std::string(names[k]) + "属性大于";
      if (task.find(phrase) != std::string::npos) {
        return pet.attrs[k] > need;
      }
    }
    return false;
  }
  return false;
}

struct PetRaiseUpgradeEval {
  uint8_t status = 4;
  size_t total = 0;
  std::array<bool, 3> present{false, false, false};
  std::array<bool, 3> met{false, false, false};
};

PetRaiseUpgradeEval EvaluatePetRaiseUpgrade(const Catalog& catalog,
                                            const Role& role,
                                            const PetRaisePetState& pet,
                                            int64_t now) {
  PetRaiseUpgradeEval eval;
  const PetRaiseUprankProto* row = catalog.FindPetRaiseUprank(pet.ger_id);
  if (row == nullptr) {
    eval.status = 4;
    return eval;
  }
  size_t met_count = 0;
  for (size_t i = 0; i < row->tasks.size() && i < 3; ++i) {
    if (row->tasks[i].empty()) continue;
    eval.present[i] = true;
    ++eval.total;
    if (PetRaiseTaskMet(role, pet, row->tasks[i], now)) {
      eval.met[i] = true;
      ++met_count;
    }
  }
  if (eval.total == 0) {
    eval.status = 4;
  } else if (met_count == eval.total) {
    eval.status = 3;
  } else {
    eval.status = 1;
  }
  return eval;
}

void PetRaiseWriteAttrs(const PetRaisePetState& pet, SerBuffer* out) {
  out->WriteU16(5);
  for (size_t i = 0; i < pet.attrs.size(); ++i) {
    out->WriteU8(static_cast<uint8_t>(i + 1));
    out->WriteU64(pet.attrs[i]);
  }
}

void PetRaiseWritePetBlock(const Catalog& catalog, const Role& role,
                           const PetRaisePetState& pet, int64_t now,
                           SerBuffer* out) {
  const PetRaiseUpgradeEval eval =
      EvaluatePetRaiseUpgrade(catalog, role, pet, now);
  out->WriteU16(pet.uid);
  out->WriteU16(pet.ger_id);
  out->WriteU16(pet.level);
  PetRaiseWriteAttrs(pet, out);
  out->WriteU16(pet.satiety);
  out->WriteU32(pet.growth);
  out->WriteU8(eval.status);
  out->WriteU32(pet.satiety_end);
  out->WriteU32(pet.feed_count);
  out->WriteU8(pet.quality);
}

void PetRaiseWriteSceneBlock(const Catalog& catalog, const Role& role,
                             uint8_t scene_id, int64_t now,
                             SerBuffer* out) {
  const PetRaiseSceneState& scene = role.pet_raise_scenes[scene_id - 1];
  out->WriteU8(scene_id);
  out->WriteU8(scene.status);
  std::vector<const PetRaisePetState*> pets;
  for (const PetRaisePetState& pet : role.pet_raise_pets) {
    if (pet.scene_id == scene_id) pets.push_back(&pet);
  }
  std::sort(pets.begin(), pets.end(),
            [](const PetRaisePetState* a, const PetRaisePetState* b) {
              if (a->scene_slot != b->scene_slot) {
                return a->scene_slot < b->scene_slot;
              }
              return a->uid < b->uid;
            });
  out->WriteU16(static_cast<uint16_t>(pets.size()));
  for (const PetRaisePetState* pet : pets) {
    PetRaiseWritePetBlock(catalog, role, *pet, now, out);
  }
  out->WriteU32(PetRaiseSceneScore(role, scene_id));
  out->WriteU8(scene.adv_status);
  out->WriteU16(scene.adv_map);
  out->WriteU16(scene.adv_pet_uid);
  out->WriteU32(scene.adv_end);
  out->WriteU16(scene.adv_cost);
  out->WriteU8(scene.adv_free);
}

void PetRaiseWriteRewardInfo(SerBuffer* out, const GrantedRewards& granted) {
  std::vector<std::pair<uint32_t, uint32_t>> items;
  for (const RewardEntry* entry : granted.items) {
    items.emplace_back(entry->value, entry->count);
  }
  WriteRewardInfo(out, granted.coin, 0, 0, granted.gold, granted.badge, items);
}

const PetRaisePetState* PetRaisePickPet(const Role& role, uint16_t uid) {
  if (const PetRaisePetState* pet = role.FindPetRaisePet(uid)) return pet;
  for (const PetRaisePetState& pet : role.pet_raise_pets) {
    if (pet.scene_id >= 1 && pet.scene_id <= kPetRaiseSceneCount) return &pet;
  }
  return nullptr;
}

}  // namespace

void World::OnTrainerRearBrief(SessionState* session, SerBuffer* in,
                               SerBuffer* out) {
  (void)in;
  // cs_trainerRear_brief 0x41a1 -> sc_trainerRear_brief 0x41a2. The client
  // stores both bytes into PM_BroodManager +0x18/+0x1c; getProductDoneCount /
  // getBroodDoneCount return state - 1, so state 1 + ready count drives the
  // red dot and mature button. An occupied seat is ready once finish_at <= now.
  uint32_t product_done = 0;
  uint32_t brood_done = 0;
  Role* role = RoleOf(session);
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  if (role != nullptr) {
    for (const BroodMachine& machine : role->brood_machines) {
      if (!machine.occupied() || machine.finish_at > now) continue;
      if (machine.kind == 1) {
        ++product_done;
      } else if (machine.kind == 2) {
        ++brood_done;
      }
    }
  }
  out->WriteU8(static_cast<uint8_t>(
      1u + std::min<uint32_t>(product_done, 254u)));
  out->WriteU8(static_cast<uint8_t>(
      1u + std::min<uint32_t>(brood_done, 254u)));
}

void World::OnTrainerRearInfo(SessionState* session, SerBuffer* in,
                              SerBuffer* out) {
  // cs_trainerRear_info 0x41a3 body {u8 which} -> sc_trainerRear_info 0x41a4.
  // Request 1 asks the product (产蛋) list; every other value asks the brood
  // (孵化) list (the client's own scene-load call uses 0). The client clears the
  // matching array from the clearWhich byte, then reads count rows starting
  // with {u8 sortIndex, u8 kind}; an idle seat has entry count 0, expiry 0 and
  // duration 0. Capacity comes from the 饲育 career level.
  uint8_t which_req = 1;
  if (in != nullptr) in->ReadU8(&which_req);
  const uint8_t kind = which_req == 1 ? 1 : 2;
  Role* role = RoleOf(session);
  const uint8_t capacity = role == nullptr
                               ? 0
                               : BroodSeatCapacity(role->TrainerCareerLevel(2));
  out->WriteU8(1);
  out->WriteU8(kind);
  out->WriteU16(capacity);
  for (uint8_t slot = 0; slot < capacity; ++slot) {
    out->WriteU8(slot);
    out->WriteU8(kind);
    const BroodMachine* machine =
        role == nullptr ? nullptr : FindBroodMachine(*role, kind, slot);
    WriteBroodMachineBody(machine, out);
  }
}

void World::OnTrainerRearInsert(SessionState* session, SerBuffer* in,
                                SerBuffer* out) {
  // cs_trainerRear_insert 0x41a6 has two client overloads sharing one wire
  // shape: {u8 slot, u8 kind, u16 count, count x u64}. kind 1 (product) carries
  // two parent spirit uids; kind 2 (brood) carries one egg item id. Reply
  // 0x41a7 is {u8 status, u8 slot, u8 kind, <same body as an info row>}. On
  // failure the manager only reads status while the node still reads slot/kind.
  uint8_t slot = 0;
  uint8_t kind = 0;
  uint16_t count = 0;
  auto write_fail = [&](uint8_t status) {
    out->WriteU8(status);
    out->WriteU8(slot);
    out->WriteU8(kind);
  };
  if (in == nullptr || !in->ReadU8(&slot) || !in->ReadU8(&kind) ||
      !in->ReadU16(&count)) {
    write_fail(kBroodFailed);
    return;
  }
  if (count == 0 || count > 8) {
    write_fail(kBroodFailed);
    return;
  }
  std::vector<uint64_t> params;
  params.reserve(count);
  for (uint16_t i = 0; i < count; ++i) {
    uint64_t value = 0;
    if (!in->ReadU64(&value)) {
      write_fail(kBroodFailed);
      return;
    }
    params.push_back(value);
  }
  Role* role = RoleOf(session);
  if (role == nullptr || catalog_ == nullptr || repository_ == nullptr) {
    write_fail(kBroodFailed);
    return;
  }
  const uint8_t capacity = BroodSeatCapacity(role->TrainerCareerLevel(2));
  if ((kind != 1 && kind != 2) || slot >= capacity ||
      FindBroodMachine(role, kind, slot) != nullptr) {
    write_fail(kBroodFailed);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  if (kind == 1) {
    if (count != 2 || params[0] == 0 || params[1] == 0 ||
        params[0] == params[1]) {
      write_fail(kBroodFailed);
      return;
    }
    const Ger* g1 = nullptr;
    const Ger* g2 = nullptr;
    const GerProto* p1 = nullptr;
    const GerProto* p2 = nullptr;
    if (!BroodParentEligible(*catalog_, *role, params[0], &g1, &p1) ||
        !BroodParentEligible(*catalog_, *role, params[1], &g2, &p2)) {
      write_fail(kBroodFailed);
      return;
    }
    const BroodProductProto* product =
        catalog_->FindBroodProduct(p1->star, p2->star);
    if (product == nullptr || product->item_count == 0 ||
        product->time_minutes == 0 ||
        product->time_minutes > 0xFFFFFFFFu / 60u) {
      write_fail(kBroodFailed);
      return;
    }
    BroodMachine machine;
    machine.kind = 1;
    machine.slot = slot;
    machine.parent1_type = g1->type_id;
    machine.parent1_quality = g1->star;
    machine.parent2_type = g2->type_id;
    machine.parent2_quality = g2->star;
    machine.finish_at = now + static_cast<int64_t>(product->time_minutes) * 60;
    machine.duration = product->time_minutes * 60u;
    const Role old_role = *role;
    const uint64_t uid1 = params[0];
    const uint64_t uid2 = params[1];
    role->gers.erase(
        std::remove_if(role->gers.begin(), role->gers.end(),
                       [uid1, uid2](const Ger& ger) {
                         return static_cast<uint64_t>(ger.id) == uid1 ||
                                static_cast<uint64_t>(ger.id) == uid2;
                       }),
        role->gers.end());
    role->brood_machines.push_back(machine);
    role->brood_machines_dirty = true;
    if (!repository_->SaveRole(*role)) {
      *role = old_role;
      write_fail(kBroodSaveFailed);
      return;
    }
    out->WriteU8(kBroodOk);
    out->WriteU8(slot);
    out->WriteU8(1);
    WriteBroodMachineBody(&machine, out);
    PushGerRemoved(session, uid1);
    PushGerRemoved(session, uid2);
    std::printf("[world] brood insert product role=%lld slot=%u "
                "parents=%u/%u duration=%u\n",
                static_cast<long long>(role->id), static_cast<unsigned>(slot),
                static_cast<unsigned>(machine.parent1_type),
                static_cast<unsigned>(machine.parent2_type),
                machine.duration);
    return;
  }
  if (count != 1 || params[0] == 0 || params[0] > 0xFFFF) {
    write_fail(kBroodFailed);
    return;
  }
  const uint32_t egg_item_id = static_cast<uint32_t>(params[0]);
  const BroodEggProto* egg = catalog_->FindBroodEgg(egg_item_id);
  const ItemProto* item_proto = catalog_->FindItem(egg_item_id);
  if (egg == nullptr || item_proto == nullptr || item_proto->type != 19 ||
      egg->time_minutes == 0 ||
      egg->time_minutes > 0xFFFFFFFFu / 60u) {
    write_fail(kBroodFailed);
    return;
  }
  const ItemStack* stack = role->FindItem(egg_item_id);
  if (stack == nullptr || stack->count == 0) {
    write_fail(kBroodNoResource);
    return;
  }
  BroodMachine machine;
  machine.kind = 2;
  machine.slot = slot;
  machine.egg_item_id = egg_item_id;
  machine.finish_at = now + static_cast<int64_t>(egg->time_minutes) * 60;
  machine.duration = egg->time_minutes * 60u;
  const Role old_role = *role;
  if (!role->ConsumeItem(egg_item_id, 1)) {
    *role = old_role;
    write_fail(kBroodNoResource);
    return;
  }
  role->brood_machines.push_back(machine);
  role->brood_machines_dirty = true;
  if (!repository_->SaveRole(*role)) {
    *role = old_role;
    write_fail(kBroodSaveFailed);
    return;
  }
  out->WriteU8(kBroodOk);
  out->WriteU8(slot);
  out->WriteU8(2);
  WriteBroodMachineBody(&machine, out);
  PushItemCounts(session, {egg_item_id});
  std::printf("[world] brood insert egg role=%lld slot=%u egg=%u duration=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(slot),
              static_cast<unsigned>(egg_item_id), machine.duration);
}

void World::OnTrainerRearMature(SessionState* session, SerBuffer* in,
                                SerBuffer* out) {
  // cs_trainerRear_mature 0x41a8 {u8 kind, u8 slot} -> 0x41a9. Product pays one
  // egg from the recipe's itemid list; brood hatches one quality-0 spirit whose
  // gestar equals the egg item's Star. Success also appends the reward rows the
  // node reads after status/kind/slot: {u16 count, count x {u8 type, u32 value}}
  // where type 6 is an item and 7 is a spirit (value = (id << 16) | number).
  uint8_t kind = 0;
  uint8_t slot = 0;
  auto write_fail = [&](uint8_t status) {
    out->WriteU8(status);
    out->WriteU8(kind);
    out->WriteU8(slot);
  };
  if (in == nullptr || !in->ReadU8(&kind) || !in->ReadU8(&slot)) {
    write_fail(kBroodFailed);
    return;
  }
  Role* role = RoleOf(session);
  if (role == nullptr || catalog_ == nullptr || repository_ == nullptr ||
      (kind != 1 && kind != 2)) {
    write_fail(kBroodFailed);
    return;
  }
  BroodMachine* machine = FindBroodMachine(role, kind, slot);
  if (machine == nullptr) {
    write_fail(kBroodFailed);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  if (machine->finish_at > now) {
    write_fail(kBroodNotReady);
    return;
  }
  if (kind == 1) {
    const GerProto* p1 = catalog_->FindAnyGer(machine->parent1_type);
    const GerProto* p2 = catalog_->FindAnyGer(machine->parent2_type);
    const BroodProductProto* product =
        p1 == nullptr || p2 == nullptr
            ? nullptr
            : catalog_->FindBroodProduct(p1->star, p2->star);
    if (product == nullptr || product->item_count == 0) {
      write_fail(kBroodFailed);
      return;
    }
    std::vector<uint16_t> choices;
    for (uint8_t i = 0; i < product->item_count; ++i) {
      if (product->item_ids[i] != 0) choices.push_back(product->item_ids[i]);
    }
    if (choices.empty()) {
      write_fail(kBroodFailed);
      return;
    }
    std::mt19937_64 rng(
        CombineNextSeed(role, ++next_combine_serial_));
    const uint32_t egg_item =
        choices[static_cast<size_t>(CombinePick(rng, choices.size()))];
    const Role old_role = *role;
    const bool egg_created = role->FindItem(egg_item) == nullptr;
    if (!role->AddItem(egg_item, 1)) {
      *role = old_role;
      write_fail(kBroodNoResource);
      return;
    }
    role->brood_machines.erase(
        std::remove_if(role->brood_machines.begin(), role->brood_machines.end(),
                       [kind, slot](const BroodMachine& row) {
                         return row.kind == kind && row.slot == slot;
                       }),
        role->brood_machines.end());
    role->brood_machines_dirty = true;
    if (!repository_->SaveRole(*role)) {
      *role = old_role;
      write_fail(kBroodSaveFailed);
      return;
    }
    out->WriteU8(kBroodOk);
    out->WriteU8(1);
    out->WriteU8(slot);
    out->WriteU16(1);
    out->WriteU8(6);
    out->WriteU32((egg_item << 16) | 1u);
    RewardEntry reward_entry;
    reward_entry.type = 1;
    reward_entry.value = egg_item;
    reward_entry.count = 1;
    std::vector<const RewardEntry*> reward_entries{&reward_entry};
    std::vector<uint32_t> new_items;
    if (egg_created) new_items.push_back(egg_item);
    PushItems(session, reward_entries, new_items);
    std::printf("[world] brood mature product role=%lld slot=%u egg=%u\n",
                static_cast<long long>(role->id), static_cast<unsigned>(slot),
                static_cast<unsigned>(egg_item));
    return;
  }
  const ItemProto* egg_proto = catalog_->FindItem(machine->egg_item_id);
  const std::vector<uint16_t> pool =
      BroodHatchPool(*catalog_, egg_proto == nullptr ? 0 : egg_proto->star);
  if (pool.empty()) {
    write_fail(kBroodFailed);
    return;
  }
  if (role->gers.size() >= 200) {
    write_fail(kBroodNoResource);
    return;
  }
  std::mt19937_64 rng(
      CombineNextSeed(role, ++next_combine_serial_));
  const uint16_t hatched_type =
      pool[static_cast<size_t>(CombinePick(rng, pool.size()))];
  const Role old_role = *role;
  Ger ger;
  ger.type_id = hatched_type;
  ger.star = 0;  // hatched spirits are quality-0 breeding/up-rank materials
  role->gers.push_back(ger);
  const size_t new_index = role->gers.size() - 1;
  role->brood_machines.erase(
      std::remove_if(role->brood_machines.begin(), role->brood_machines.end(),
                     [kind, slot](const BroodMachine& row) {
                       return row.kind == kind && row.slot == slot;
                     }),
      role->brood_machines.end());
  role->brood_machines_dirty = true;
  if (!repository_->SaveRole(*role)) {
    *role = old_role;
    write_fail(kBroodSaveFailed);
    return;
  }
  out->WriteU8(kBroodOk);
  out->WriteU8(2);
  out->WriteU8(slot);
  out->WriteU16(1);
  out->WriteU8(7);
  out->WriteU32((static_cast<uint32_t>(hatched_type) << 16) | 1u);
  PushGersNew(session, *role, {new_index});
  std::printf("[world] brood mature egg role=%lld slot=%u type=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned>(slot),
              static_cast<unsigned>(hatched_type));
}

void World::OnTrainerRearAccelerate(SessionState* session, SerBuffer* in,
                                    SerBuffer* out) {
  // cs_trainerRear_accelerate 0x41aa {u8 kind, u8 slot, u16 minutes} -> 0x41ab
  // {u8 status, u8 kind, u8 slot, u32 newFinish}. The client charges 5 diamonds
  // per minute (TK_RoleData::getGold + getGoldBoune = diamond wallet), so the
  // server deducts minutes * 5 from role.diamond. A finished or empty machine
  // cannot be accelerated; minutes == 0 is accepted as a no-op.
  uint8_t kind = 0;
  uint8_t slot = 0;
  uint16_t minutes = 0;
  auto write_fail = [&](uint8_t status) {
    out->WriteU8(status);
    out->WriteU8(kind);
    out->WriteU8(slot);
  };
  if (in == nullptr || !in->ReadU8(&kind) || !in->ReadU8(&slot) ||
      !in->ReadU16(&minutes)) {
    write_fail(kBroodFailed);
    return;
  }
  Role* role = RoleOf(session);
  if (role == nullptr || catalog_ == nullptr || repository_ == nullptr ||
      (kind != 1 && kind != 2)) {
    write_fail(kBroodFailed);
    return;
  }
  BroodMachine* machine = FindBroodMachine(role, kind, slot);
  if (machine == nullptr) {
    write_fail(kBroodFailed);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  if (machine->finish_at <= now) {
    write_fail(kBroodNotReady);
    return;
  }
  if (minutes == 0) {
    out->WriteU8(kBroodOk);
    out->WriteU8(kind);
    out->WriteU8(slot);
    out->WriteU32(static_cast<uint32_t>(machine->finish_at));
    return;
  }
  const uint64_t cost =
      static_cast<uint64_t>(minutes) * kBroodAccelerateDiamondPerMinute;
  if (role->diamond < static_cast<int64_t>(cost)) {
    write_fail(kBroodNoResource);
    return;
  }
  const Role old_role = *role;
  role->diamond -= static_cast<int64_t>(cost);
  int64_t new_finish =
      machine->finish_at - static_cast<int64_t>(minutes) * 60;
  if (new_finish < now) new_finish = now;
  machine->finish_at = new_finish;
  role->brood_machines_dirty = true;
  if (!repository_->SaveRole(*role)) {
    *role = old_role;
    write_fail(kBroodSaveFailed);
    return;
  }
  out->WriteU8(kBroodOk);
  out->WriteU8(kind);
  out->WriteU8(slot);
  out->WriteU32(static_cast<uint32_t>(new_finish));
  PushCurrency(session);
  std::printf("[world] brood accelerate role=%lld kind=%u slot=%u minutes=%u "
              "cost=%llu finish=%lld\n",
              static_cast<long long>(role->id), static_cast<unsigned>(kind),
              static_cast<unsigned>(slot), static_cast<unsigned>(minutes),
              static_cast<unsigned long long>(cost),
              static_cast<long long>(new_finish));
}

void World::OnBalanceTrainerInfo(SessionState* session, SerBuffer* in,
                                 SerBuffer* out) {
  // cs_balancetrainer_info 0x54d8 (empty) -> sc_balancetrainer_info 0x54d9.
  // The client's manager stores the whole array at +0x80; its datasource
  // renders all rows from xml/profession_coordination/position_to_ger and
  // marks unowned or non-max-shape spirits as locked, so the list always holds
  // all 57 coordinator templates (function_rule 836 #2).
  (void)in;
  if (catalog_ == nullptr) {
    out->WriteU16(0);
    return;
  }
  Role* role = RoleOf(session);
  const auto& gers = catalog_->balance_trainer_gers();
  out->WriteU16(static_cast<uint16_t>(gers.size()));
  for (const BalanceTrainerGerProto& ger : gers) {
    WriteBalanceTrainerRecord(*catalog_, ger, role, out);
  }
}

void World::OnBalanceTrainerLevelup(SessionState* session, SerBuffer* in,
                                    SerBuffer* out) {
  // cs_balancetrainer_levelup 0x54da:
  //   {u32 gerTypeID, u32 positionID, u16 materialCount, count x u64 materialUID}
  // Non-empty materials feed eligible 7-star quality-0 level<=1 spirits
  // (importance <= 70) into the selected body part; an empty list is the
  // breakthrough action at level == level_max and consumes one 33109..33114
  // stone for that position. Reply 0x54db is {u32 status} on failure, or
  // {u32 1, u32 gerTypeID, u32 positionID, PM_BT_BalanceGer record}.
  uint32_t ger_type = 0;
  uint32_t position = 0;
  uint16_t count = 0;
  auto fail = [&](uint32_t status) { out->WriteU32(status); };
  if (in == nullptr || !in->ReadU32(&ger_type) || !in->ReadU32(&position) ||
      !in->ReadU16(&count) || count > 200) {
    fail(kBalanceTrainerFailed);
    return;
  }
  std::vector<uint64_t> material_uids;
  material_uids.reserve(count);
  for (uint16_t i = 0; i < count; ++i) {
    uint64_t uid = 0;
    if (!in->ReadU64(&uid)) {
      fail(kBalanceTrainerFailed);
      return;
    }
    material_uids.push_back(uid);
  }
  Role* role = RoleOf(session);
  const BalanceTrainerGerProto* ger_proto =
      catalog_ == nullptr || ger_type > 0xFFFF
          ? nullptr
          : catalog_->FindBalanceTrainerGer(ger_type);
  const BalanceTrainerPartProto* part_proto = nullptr;
  if (ger_proto != nullptr && position >= 1 && position <= 6) {
    for (const BalanceTrainerPartProto& part : ger_proto->parts) {
      if (part.position_id == position) {
        part_proto = &part;
        break;
      }
    }
  }
  if (role == nullptr || repository_ == nullptr || ger_proto == nullptr ||
      part_proto == nullptr) {
    fail(kBalanceTrainerFailed);
    return;
  }
  const BalanceTrainerPartState state = role->GetBalanceTrainerPart(
      static_cast<uint16_t>(ger_type), static_cast<uint8_t>(position));
  const BalanceTrainerLevelProto* row = catalog_->FindBalanceTrainerLevel(
      static_cast<uint8_t>(position), state.level);
  if (state.level >= 100 || row == nullptr) {
    fail(state.level >= 100 ? kBalanceTrainerMaxLevel : kBalanceTrainerFailed);
    return;
  }
  const uint32_t item_id = catalog_->BalanceBreakthroughItem(
      static_cast<uint8_t>(position));

  if (count == 0) {
    // Breakthrough: only available at the rank cap, requires the matching
    // stone. It advances the body part to the next position_level row with a
    // fresh exp bar (rank +1 / 魅力值 +1 according to function_rule 836 #7).
    if (row->level_max != state.level || item_id == 0) {
      fail(kBalanceTrainerFailed);
      return;
    }
    const ItemStack* stone = role->FindItem(item_id);
    if (stone == nullptr ||
        stone->count < kBalanceTrainerBreakthroughItemCount) {
      fail(kBalanceTrainerFailed);
      return;
    }
    const Role old_role = *role;
    if (!role->ConsumeItem(item_id, kBalanceTrainerBreakthroughItemCount)) {
      *role = old_role;
      fail(kBalanceTrainerFailed);
      return;
    }
    const uint32_t new_level = state.level + 1;
    role->SetBalanceTrainerPart(static_cast<uint16_t>(ger_type),
                                static_cast<uint8_t>(position), new_level, 0);
    if (!repository_->SaveRole(*role)) {
      *role = old_role;
      fail(kBalanceTrainerFailed);
      return;
    }
    PushItemCounts(session, {item_id});
    out->WriteU32(kBalanceTrainerOk);
    out->WriteU32(ger_type);
    out->WriteU32(position);
    WriteBalanceTrainerRecord(*catalog_, *ger_proto, role, out);
    std::printf("[world] balance trainer breakthrough role=%lld ger=%u pos=%u "
                "level=%u item=%u status=1\n",
                static_cast<long long>(role->id), ger_type, position,
                new_level, item_id);
    return;
  }

  if (state.level >= row->level_max) {
    fail(kBalanceTrainerFailed);
    return;
  }
  uint64_t add_exp = 0;
  std::unordered_set<uint64_t> seen;
  for (uint64_t uid : material_uids) {
    if (uid == 0 || !seen.insert(uid).second) {
      fail(kBalanceTrainerFailed);
      return;
    }
    if (std::find(role->formation.begin(), role->formation.end(),
                  static_cast<int64_t>(uid)) != role->formation.end() ||
        std::find(role->mirage_team.begin(), role->mirage_team.end(),
                  static_cast<int64_t>(uid)) != role->mirage_team.end()) {
      fail(kBalanceTrainerFailed);
      return;
    }
    const Ger* material = FindGerById(role, uid);
    const GerProto* material_proto =
        material == nullptr ? nullptr : catalog_->FindAnyGer(material->type_id);
    if (material == nullptr || material_proto == nullptr ||
        material_proto->star != 7 || material_proto->sub_star >= 2 ||
        material_proto->importance > 70 || material_proto->is_light ||
        material_proto->is_divine || material_proto->is_mirage ||
        material->star != 0 || material->level > 1) {
      fail(kBalanceTrainerFailed);
      return;
    }
    const uint32_t exp =
        catalog_->BalanceMaterialExp(material_proto->importance, material->star);
    if (exp == 0) {
      fail(kBalanceTrainerFailed);
      return;
    }
    add_exp += exp;
  }
  if (add_exp == 0) {
    fail(kBalanceTrainerFailed);
    return;
  }

  // Mirror PM_BalanceTrainerManager::getNewLevelByAddExp: subtract each
  // level's level_exp while the current block cap allows it. When a level-up
  // crosses the last block the client clamps with the original row's
  // level_exp; the exact clamp is kept here so preview and state agree.
  uint32_t new_level = state.level;
  uint64_t total = static_cast<uint64_t>(state.exp) + add_exp;
  uint32_t threshold = row->level_exp;
  uint32_t new_exp = state.exp;
  if (threshold <= total) {
    if (new_level < row->level_max) {
      bool stopped_early = false;
      do {
        total -= threshold;
        ++new_level;
        const BalanceTrainerLevelProto* next =
            catalog_->FindBalanceTrainerLevel(static_cast<uint8_t>(position),
                                              new_level);
        if (next == nullptr) {
          --new_level;
          total += threshold;
          stopped_early = true;
          break;
        }
        threshold = next->level_exp;
        if (total < threshold) {
          stopped_early = true;
          break;
        }
      } while (new_level < row->level_max);
      new_exp = stopped_early ? static_cast<uint32_t>(total) : row->level_exp;
    } else {
      new_exp = threshold;
    }
  } else {
    new_exp = static_cast<uint32_t>(total);
  }
  if (new_level > 100) {
    new_level = 100;
    new_exp = 0;
  }

  const Role old_role = *role;
  role->SetBalanceTrainerPart(static_cast<uint16_t>(ger_type),
                              static_cast<uint8_t>(position), new_level,
                              new_exp);
  role->gers.erase(
      std::remove_if(role->gers.begin(), role->gers.end(),
                     [&material_uids](const Ger& ger) {
                       return std::find(material_uids.begin(),
                                        material_uids.end(),
                                        static_cast<uint64_t>(ger.id)) !=
                              material_uids.end();
                     }),
      role->gers.end());
  if (!repository_->SaveRole(*role)) {
    *role = old_role;
    fail(kBalanceTrainerFailed);
    return;
  }
  for (uint64_t uid : material_uids) PushGerRemoved(session, uid);
  out->WriteU32(kBalanceTrainerOk);
  out->WriteU32(ger_type);
  out->WriteU32(position);
  WriteBalanceTrainerRecord(*catalog_, *ger_proto, role, out);
  std::printf("[world] balance trainer levelup role=%lld ger=%u pos=%u "
              "materials=%zu add_exp=%llu level=%u exp=%u status=1\n",
              static_cast<long long>(role->id), ger_type, position,
              material_uids.size(),
              static_cast<unsigned long long>(add_exp), new_level, new_exp);
}


void World::OnPetRaiseInfo(SessionState* session, SerBuffer* in,
                           SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr || catalog_ == nullptr) {
    out->WriteU8(1);
    out->WriteU16(0);
    out->WriteU32(0);
    out->WriteU16(0);
    out->WriteU8(1);
    out->WriteU16(0);
    out->WriteU16(0);
    out->WriteU8(0);
    return;
  }
  role->EnsurePetRaiseDefaults();
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  bool any_end = false;
  uint8_t end_scene = 0;
  for (uint8_t scene_id = 1; scene_id <= kPetRaiseSceneCount; ++scene_id) {
    const PetRaiseSceneState& scene = role->pet_raise_scenes[scene_id - 1];
    if (scene.unlocked && scene.status == 3) {
      any_end = true;
      end_scene = scene_id;
      break;
    }
  }
  uint8_t state = 1;
  const PetRaisePetState* current =
      role->FindPetRaisePet(role->pet_raise_current_pet);
  const bool in_main =
      role->pet_raise_current_scene >= 1 &&
      role->pet_raise_current_scene <= kPetRaiseSceneCount &&
      role->pet_raise_scenes[role->pet_raise_current_scene - 1].unlocked &&
      current != nullptr &&
      current->scene_id == role->pet_raise_current_scene;
  if (any_end) {
    state = 3;
    if (!in_main || current == nullptr || current->scene_id != end_scene) {
      const PetRaisePetState* chosen = nullptr;
      for (const PetRaisePetState& pet : role->pet_raise_pets) {
        if (pet.scene_id != end_scene) continue;
        if (chosen == nullptr || pet.scene_slot < chosen->scene_slot) {
          chosen = &pet;
        }
      }
      role->pet_raise_current_scene = end_scene;
      role->pet_raise_current_pet = chosen == nullptr ? 0 : chosen->uid;
    }
  } else if (in_main) {
    state = 2;
  }
  out->WriteU8(state);
  uint16_t scene_count = 0;
  if (state > 1) {
    for (uint8_t scene_id = 1; scene_id <= kPetRaiseSceneCount; ++scene_id) {
      if (role->pet_raise_scenes[scene_id - 1].unlocked) ++scene_count;
    }
  }
  out->WriteU16(scene_count);
  if (state > 1 && scene_count != 0) {
    for (uint8_t scene_id = 1; scene_id <= kPetRaiseSceneCount; ++scene_id) {
      if (role->pet_raise_scenes[scene_id - 1].unlocked) {
        PetRaiseWriteSceneBlock(*catalog_, *role, scene_id, now, out);
      }
    }
  }
  out->WriteU32(role->pet_raise_end_time);
  out->WriteU16(role->pet_raise_evolved_count);
  out->WriteU8(role->pet_raise_current_scene >= 1 &&
                       role->pet_raise_current_scene <= kPetRaiseSceneCount
                   ? role->pet_raise_current_scene
                   : 1);
  out->WriteU16(role->pet_raise_current_pet);
  const PetRaisePetState* cur =
      role->FindPetRaisePet(role->pet_raise_current_pet);
  out->WriteU16(cur == nullptr ? 0 : cur->ger_id);
  out->WriteU8(cur == nullptr ? 0 : cur->quality);
}

void World::OnPetRaiseGetPet(SessionState* session, SerBuffer* in,
                             SerBuffer* out) {
  uint8_t scene_id = 0;
  uint64_t item_uid = 0;
  Role* role = RoleOf(session);
  const auto fail = [&](uint8_t code) { out->WriteU8(code); };
  if (role == nullptr || catalog_ == nullptr || !in->ReadU8(&scene_id) ||
      !in->ReadU64(&item_uid)) {
    fail(1);
    return;
  }
  role->EnsurePetRaiseDefaults();
  if (scene_id < 1 || scene_id > kPetRaiseSceneCount ||
      !role->pet_raise_scenes[scene_id - 1].unlocked) {
    fail(1);
    return;
  }
  if (PetRaiseScenePetCount(*role, scene_id) >= kPetRaiseScenePets) {
    fail(1);
    return;
  }
  const uint8_t slot = PetRaiseFreeSlot(*role, scene_id);
  if (slot >= kPetRaiseScenePets) {
    fail(1);
    return;
  }
  if (role->pet_raise_pets.size() >= kPetRaiseMaxPets) {
    fail(1);
    return;
  }
  uint32_t item_id = 0;
  if (item_uid == 0) {
    if (!role->pet_raise_pets.empty()) {
      fail(1);
      return;
    }
  } else {
    if (item_uid > 0xFFFFFFFFULL) {
      fail(1);
      return;
    }
    item_id = static_cast<uint32_t>(item_uid);
    if (item_id != 32132 && item_id != 32133) {
      fail(1);
      return;
    }
    const ItemStack* stack = role->FindItem(item_id);
    if (stack == nullptr || stack->count < 1) {
      fail(2);
      return;
    }
  }
  const std::vector<uint16_t>& base_gers = catalog_->pet_raise_base_gers();
  if (base_gers.empty()) {
    fail(1);
    return;
  }
  const uint16_t uid = PetRaiseNextUid(*role);
  if (uid == 0) {
    fail(1);
    return;
  }
  const Role old_role = *role;
  if (item_id != 0 && !role->ConsumeItem(item_id, 1)) {
    fail(2);
    return;
  }
  std::mt19937_64 rng(CombineNextSeed(role, ++next_combine_serial_));
  const uint16_t ger_id =
      base_gers[static_cast<size_t>(CombinePick(rng, base_gers.size()))];
  uint8_t quality = 1;
  if (item_id == 32132) {
    quality = static_cast<uint8_t>(1 + CombinePick(rng, 4));
  } else if (item_id == 32133) {
    quality = static_cast<uint8_t>(3 + CombinePick(rng, 3));
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  PetRaisePetState pet;
  pet.uid = uid;
  pet.ger_id = ger_id;
  pet.level = 1;
  pet.growth = 0;
  pet.satiety = 0;
  pet.satiety_end = 0;
  pet.feed_count = 0;
  pet.quality = quality;
  pet.obtained_at = static_cast<uint32_t>(
      std::min<int64_t>(now, 0xFFFFFFFFLL));
  pet.attrs.fill(0);
  pet.scene_id = scene_id;
  pet.scene_slot = slot;
  role->pet_raise_pets.push_back(pet);
  role->pet_raise_current_pet = uid;
  role->pet_raise_dirty = true;
  if (repository_ == nullptr || !repository_->SaveRole(*role)) {
    *role = old_role;
    fail(1);
    return;
  }
  if (item_id != 0) PushItemCounts(session, {item_id});
  out->WriteU8(0);
  out->WriteU16(uid);
  out->WriteU16(ger_id);
  out->WriteU8(quality);
  std::printf("[world] pet raise get role=%lld scene=%u uid=%u ger=%u "
              "quality=%u item=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(scene_id), static_cast<unsigned>(uid),
              static_cast<unsigned>(ger_id), static_cast<unsigned>(quality),
              item_id);
}

void World::OnPetRaiseFree(SessionState* session, SerBuffer* in,
                           SerBuffer* out) {
  uint8_t scene_id = 0;
  uint16_t pet_uid = 0;
  Role* role = RoleOf(session);
  const auto fail = [&](uint8_t code) { out->WriteU8(code); };
  if (role == nullptr || catalog_ == nullptr || !in->ReadU8(&scene_id) ||
      !in->ReadU16(&pet_uid)) {
    fail(1);
    return;
  }
  role->EnsurePetRaiseDefaults();
  PetRaisePetState* pet = role->FindPetRaisePet(pet_uid);
  if (pet == nullptr || pet->scene_id != scene_id || scene_id < 1 ||
      scene_id > kPetRaiseSceneCount ||
      !role->pet_raise_scenes[scene_id - 1].unlocked) {
    fail(1);
    return;
  }
  const Role old_role = *role;
  role->pet_raise_pets.erase(
      std::remove_if(role->pet_raise_pets.begin(), role->pet_raise_pets.end(),
                     [&](const PetRaisePetState& row) {
                       return row.uid == pet_uid;
                     }),
      role->pet_raise_pets.end());
  if (role->pet_raise_current_pet == pet_uid) {
    role->pet_raise_current_pet = 0;
    const PetRaisePetState* replacement = nullptr;
    for (const PetRaisePetState& row : role->pet_raise_pets) {
      if (row.scene_id != scene_id) continue;
      if (replacement == nullptr || row.scene_slot < replacement->scene_slot) {
        replacement = &row;
      }
    }
    if (replacement != nullptr) {
      role->pet_raise_current_pet = replacement->uid;
      role->pet_raise_current_scene = scene_id;
    } else if (role->pet_raise_current_scene == scene_id) {
      role->pet_raise_current_scene = 0;
    }
  }
  PetRaiseSceneState& scene = role->pet_raise_scenes[scene_id - 1];
  if (scene.adv_pet_uid == pet_uid) {
    scene.adv_status = 1;
    scene.adv_map = 0;
    scene.adv_pet_uid = 0;
    scene.adv_end = 0;
    scene.adv_cost = 0;
  }
  PetRaiseRecomputeSceneStatus(*catalog_, role, scene_id);
  role->pet_raise_dirty = true;
  if (repository_ == nullptr || !repository_->SaveRole(*role)) {
    *role = old_role;
    fail(1);
    return;
  }
  out->WriteU8(0);
  std::printf("[world] pet raise free role=%lld scene=%u pet=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(scene_id),
              static_cast<unsigned>(pet_uid));
}

void World::OnPetRaiseFeed(SessionState* session, SerBuffer* in,
                           SerBuffer* out) {
  uint64_t item_uid = 0;
  uint32_t use_count = 0;
  uint8_t scene_id = 0;
  uint16_t pet_uid = 0;
  Role* role = RoleOf(session);
  const auto write_state = [&](const PetRaisePetState* pet,
                               const std::vector<std::pair<uint8_t, uint64_t>>&
                                   gains) {
    out->WriteU16(pet == nullptr ? 0 : pet->uid);
    out->WriteU16(static_cast<uint16_t>(gains.size()));
    for (const auto& [key, value] : gains) {
      out->WriteU8(key);
      out->WriteU64(value);
    }
    out->WriteU16(pet == nullptr ? 0 : pet->satiety);
    out->WriteU32(pet == nullptr ? 0 : pet->satiety_end);
    out->WriteU32(pet == nullptr ? 0 : pet->feed_count);
  };
  if (role == nullptr || catalog_ == nullptr || !in->ReadU64(&item_uid) ||
      !in->ReadU32(&use_count) || !in->ReadU8(&scene_id) ||
      !in->ReadU16(&pet_uid)) {
    write_state(nullptr, {});
    return;
  }
  role->EnsurePetRaiseDefaults();
  PetRaisePetState* target = role->FindPetRaisePet(pet_uid);
  if (target == nullptr) {
    write_state(PetRaisePickPet(*role, pet_uid), {});
    return;
  }
  if (scene_id < 1 || scene_id > kPetRaiseSceneCount ||
      !role->pet_raise_scenes[scene_id - 1].unlocked ||
      target->scene_id != scene_id) {
    write_state(target, {});
    return;
  }
  if (use_count == 0) use_count = 1;
  if (use_count > 100 || item_uid == 0 || item_uid > 0xFFFFFFFFULL) {
    write_state(target, {});
    return;
  }
  const uint32_t item_id = static_cast<uint32_t>(item_uid);
  const PetRaiseEatProto* eat = catalog_->FindPetRaiseEat(item_id);
  if (eat == nullptr) {
    write_state(target, {});
    return;
  }
  const ItemStack* stack = role->FindItem(item_id);
  if (stack == nullptr || stack->count < use_count) {
    write_state(target, {});
    return;
  }
  const Role old_role = *role;
  if (!role->ConsumeItem(item_id, use_count)) {
    write_state(target, {});
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  std::mt19937_64 rng(CombineNextSeed(role, ++next_combine_serial_));
  const PetRaiseEffectProto* effect =
      catalog_->FindPetRaiseEffect(target->ger_id);
  std::vector<std::pair<uint8_t, uint64_t>> gains;
  std::array<uint64_t, 5> before = target->attrs;
  const std::vector<uint32_t> eat_nums = PetRaiseParseInts(eat->desc);
  const bool exp_only =
      eat->desc.find("经验") != std::string::npos &&
      eat->desc.find("力量") == std::string::npos &&
      eat->desc.find("智力") == std::string::npos &&
      eat->desc.find("敏捷") == std::string::npos &&
      eat->desc.find("体质") == std::string::npos &&
      eat->desc.find("速度") == std::string::npos;
  int attr_index = -1;
  for (int k = 0; k < 5 && attr_index < 0; ++k) {
    const char* names[5] = {"力量", "智力", "敏捷", "体质", "速度"};
    if (eat->desc.find(names[k]) != std::string::npos) attr_index = k;
  }
  uint32_t growth_gain = eat->full_value * (exp_only ? 20u : 10u);
  if (effect != nullptr && effect->effect_type == 1) {
    growth_gain =
        growth_gain * (100u + std::min<uint32_t>(100u, target->level)) / 100u;
  }
  uint32_t interval = kPetRaiseSatietyFullSeconds;
  if (effect != nullptr && effect->effect_type == 2) {
    interval = interval *
               (100u - std::min<uint32_t>(100u, target->level)) / 100u;
    interval = std::max<uint32_t>(60u, interval);
  }
  for (uint32_t i = 0; i < use_count; ++i) {
    target->satiety = static_cast<uint16_t>(
        std::min<uint32_t>(200u, target->satiety + eat->full_value));
    target->feed_count = std::min<uint32_t>(0xFFFFFFFFu, target->feed_count + 1);
    if (target->satiety >= 100) {
      target->satiety_end = static_cast<uint32_t>(
          std::min<int64_t>(0xFFFFFFFFLL, now + interval));
    } else {
      target->satiety_end = 0;
    }
    if (attr_index >= 0) {
      uint32_t low = 1;
      uint32_t high = 1;
      if (eat_nums.size() >= 2 && eat_nums[1] >= eat_nums[0] &&
          eat_nums[0] >= 1) {
        low = eat_nums[0];
        high = eat_nums[1];
      }
      const uint32_t delta =
          low + static_cast<uint32_t>(CombinePick(rng, high - low + 1));
      const uint64_t current = target->attrs[attr_index];
      target->attrs[attr_index] =
          current > UINT64_MAX - delta ? UINT64_MAX : current + delta;
    }
    target->growth = static_cast<uint32_t>(std::min<uint64_t>(
        0xFFFFFFFFULL, static_cast<uint64_t>(target->growth) + growth_gain));
    PetRaiseNormalizePet(*catalog_, target);
  }
  for (size_t i = 0; i < before.size(); ++i) {
    if (target->attrs[i] > before[i]) {
      gains.emplace_back(static_cast<uint8_t>(i + 1), target->attrs[i] - before[i]);
    } else {
      gains.emplace_back(static_cast<uint8_t>(i + 1), 0);
    }
  }
  // Send the gain map in index order only for attributes that actually moved;
  // PM_NodePetInfo::refreshAttrs shows "+N" only for positive entries.
  gains.erase(std::remove_if(gains.begin(), gains.end(),
                             [](const auto& entry) {
                               return entry.second == 0;
                             }),
              gains.end());
  role->pet_raise_dirty = true;
  if (repository_ == nullptr || !repository_->SaveRole(*role)) {
    *role = old_role;
    write_state(PetRaisePickPet(*role, pet_uid), {});
    return;
  }
  PushItemCounts(session, {item_id});
  write_state(target, gains);
  std::printf("[world] pet raise feed role=%lld pet=%u item=%u x%u "
              "satiety=%u growth=%u level=%u uses=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(target->uid), item_id,
              static_cast<unsigned>(use_count),
              static_cast<unsigned>(target->satiety), target->growth,
              static_cast<unsigned>(target->level),
              static_cast<unsigned>(target->feed_count));
}

void World::OnPetRaiseUpgradeInfo(SessionState* session, SerBuffer* in,
                                  SerBuffer* out) {
  uint8_t scene_id = 0;
  uint16_t pet_uid = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || catalog_ == nullptr || !in->ReadU8(&scene_id) ||
      !in->ReadU16(&pet_uid)) {
    out->WriteU16(0);
    return;
  }
  (void)scene_id;
  role->EnsurePetRaiseDefaults();
  const PetRaisePetState* pet = role->FindPetRaisePet(pet_uid);
  if (pet == nullptr) pet = PetRaisePickPet(*role, pet_uid);
  if (pet == nullptr) {
    out->WriteU16(0);
    return;
  }
  out->WriteU16(pet->uid);
  const PetRaiseUprankProto* row = catalog_->FindPetRaiseUprank(pet->ger_id);
  if (row == nullptr) return;
  bool any_text = false;
  for (const std::string& task : row->tasks) {
    if (!task.empty()) any_text = true;
  }
  if (!any_text) return;
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const PetRaiseUpgradeEval eval =
      EvaluatePetRaiseUpgrade(*catalog_, *role, *pet, now);
  std::vector<uint8_t> unmet;
  std::vector<uint8_t> met;
  for (size_t i = 0; i < 3; ++i) {
    if (!eval.present[i]) continue;
    if (eval.met[i]) {
      met.push_back(static_cast<uint8_t>(i + 1));
    } else {
      unmet.push_back(static_cast<uint8_t>(i + 1));
    }
  }
  out->WriteU16(static_cast<uint16_t>(unmet.size()));
  for (uint8_t index : unmet) out->WriteU8(index);
  out->WriteU16(static_cast<uint16_t>(met.size()));
  for (uint8_t index : met) out->WriteU8(index);
  out->WriteU16(static_cast<uint16_t>(met.size()));
  for (uint8_t index : met) out->WriteU8(index);
}

void World::OnPetRaiseUpgrade(SessionState* session, SerBuffer* in,
                              SerBuffer* out) {
  uint8_t scene_id = 0;
  uint16_t pet_uid = 0;
  Role* role = RoleOf(session);
  const auto fail = [&](uint8_t code) { out->WriteU8(code); };
  if (role == nullptr || catalog_ == nullptr || !in->ReadU8(&scene_id) ||
      !in->ReadU16(&pet_uid)) {
    fail(1);
    return;
  }
  role->EnsurePetRaiseDefaults();
  PetRaisePetState* pet = role->FindPetRaisePet(pet_uid);
  if (pet == nullptr || scene_id < 1 || scene_id > kPetRaiseSceneCount ||
      !role->pet_raise_scenes[scene_id - 1].unlocked ||
      pet->scene_id != scene_id) {
    fail(1);
    return;
  }
  const PetRaiseUprankProto* row = catalog_->FindPetRaiseUprank(pet->ger_id);
  if (row == nullptr) {
    fail(2);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const PetRaiseUpgradeEval eval =
      EvaluatePetRaiseUpgrade(*catalog_, *role, *pet, now);
  if (eval.status != 3) {
    fail(1);
    return;
  }
  const Role old_role = *role;
  const uint64_t bonus =
      5u * static_cast<uint64_t>(std::min<uint32_t>(5u, pet->quality + 1u));
  pet->ger_id = row->new_ger_id;
  pet->quality = static_cast<uint8_t>(std::min<uint32_t>(5u, pet->quality + 1u));
  for (uint64_t& attr : pet->attrs) {
    attr = attr > UINT64_MAX - bonus ? UINT64_MAX : attr + bonus;
  }
  if (eval.total == 0) {
    // no-op (kept for clarity; status 3 implies tasks existed)
  }
  role->pet_raise_evolved_count = static_cast<uint16_t>(
      std::min<uint32_t>(0xFFFFu, role->pet_raise_evolved_count + 1u));
  PetRaiseRecomputeSceneStatus(*catalog_, role, scene_id);
  role->pet_raise_dirty = true;
  if (repository_ == nullptr || !repository_->SaveRole(*role)) {
    *role = old_role;
    fail(1);
    return;
  }
  out->WriteU8(0);
  out->WriteU16(pet->uid);
  out->WriteU16(pet->ger_id);
  out->WriteU16(5);
  for (size_t i = 0; i < 5; ++i) {
    out->WriteU8(static_cast<uint8_t>(i + 1));
    out->WriteU64(bonus);
  }
  out->WriteU16(5);
  for (size_t i = 0; i < 5; ++i) {
    out->WriteU8(static_cast<uint8_t>(i + 1));
    out->WriteU64(pet->attrs[i]);
  }
  out->WriteU32(pet->feed_count);
  std::printf("[world] pet raise upgrade role=%lld scene=%u pet=%u ger=%u "
              "quality=%u evolved=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(scene_id), static_cast<unsigned>(pet->uid),
              static_cast<unsigned>(pet->ger_id),
              static_cast<unsigned>(pet->quality),
              static_cast<unsigned>(role->pet_raise_evolved_count));
}

void World::OnPetRaiseAllPet(SessionState* session, SerBuffer* in,
                             SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  std::vector<uint16_t> ger_ids;
  if (role != nullptr) {
    role->EnsurePetRaiseDefaults();
    for (const PetRaisePetState& pet : role->pet_raise_pets) {
      if (std::find(ger_ids.begin(), ger_ids.end(), pet.ger_id) ==
          ger_ids.end()) {
        ger_ids.push_back(pet.ger_id);
      }
    }
    std::sort(ger_ids.begin(), ger_ids.end());
  }
  out->WriteU16(static_cast<uint16_t>(
      std::min<size_t>(65535, ger_ids.size())));
  for (uint16_t ger_id : ger_ids) out->WriteU16(ger_id);
}

void World::OnPetRaisePetMaster(SessionState* session, SerBuffer* in,
                                SerBuffer* out) {
  uint16_t param = 0;
  (void)in->ReadU16(&param);
  Role* role = RoleOf(session);
  struct Row {
    uint16_t rank = 0;
    uint32_t score = 0;
    std::string name;
  };
  std::vector<Row> rows;
  if (role != nullptr && catalog_ != nullptr) {
    role->EnsurePetRaiseDefaults();
    std::vector<const PetRaisePetState*> pets;
    for (const PetRaisePetState& pet : role->pet_raise_pets) {
      pets.push_back(&pet);
    }
    std::sort(pets.begin(), pets.end(),
              [](const PetRaisePetState* a, const PetRaisePetState* b) {
                const uint32_t sa = a->growth / 10;
                const uint32_t sb = b->growth / 10;
                if (sa != sb) return sa > sb;
                return a->uid < b->uid;
              });
    for (size_t i = 0; i < pets.size() && i < 50; ++i) {
      Row row;
      row.rank = static_cast<uint16_t>(i + 1);
      row.score = pets[i]->growth / 10;
      const PetRaiseGerProto* proto =
          catalog_->FindPetRaiseGer(pets[i]->ger_id);
      row.name = proto == nullptr ? "小精灵" : proto->name;
      rows.push_back(std::move(row));
    }
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const Row& row : rows) {
    out->WriteU16(row.rank);
    out->WriteU32(row.score);
    out->WriteString(row.name);
  }
}

void World::OnPetRaiseMyPet(SessionState* session, SerBuffer* in,
                            SerBuffer* out) {
  (void)in;
  Role* role = RoleOf(session);
  if (role == nullptr || catalog_ == nullptr) {
    out->WriteU16(0);
    return;
  }
  role->EnsurePetRaiseDefaults();
  const size_t count = std::min<size_t>(65535, role->pet_raise_pets.size());
  out->WriteU16(static_cast<uint16_t>(count));
  for (size_t i = 0; i < count; ++i) {
    const PetRaisePetState& pet = role->pet_raise_pets[i];
    const PetRaiseEffectProto* effect =
        catalog_->FindPetRaiseEffect(pet.ger_id);
    const uint32_t effect_type = effect == nullptr ? 0 : effect->effect_type;
    const bool percent = effect_type == 1 || effect_type == 2;
    const uint8_t flag = percent ? 1 : 0;
    const uint32_t value =
        percent ? static_cast<uint32_t>(std::min<uint32_t>(
                      0xFFFFFFFFu, static_cast<uint32_t>(pet.level) * 100u))
                : PetRaiseExtraFruitItemId(effect_type);
    const uint16_t item_count =
        percent ? 0 : static_cast<uint16_t>(1 + pet.level / 10);
    out->WriteU16(pet.ger_id);
    out->WriteU32(pet.obtained_at);
    out->WriteU16(pet.level);
    out->WriteU32(pet.growth);
    out->WriteU8(flag);
    out->WriteU32(value);
    out->WriteU16(item_count);
  }
}

void World::OnPetRaiseRank(SessionState* session, SerBuffer* in,
                           SerBuffer* out) {
  uint8_t rank_type = 0;
  (void)in->ReadU8(&rank_type);
  Role* role = RoleOf(session);
  uint32_t score = 0;
  if (role != nullptr) {
    role->EnsurePetRaiseDefaults();
    for (uint8_t scene_id = 1; scene_id <= kPetRaiseSceneCount; ++scene_id) {
      score = std::max(score, PetRaiseSceneScore(*role, scene_id));
    }
    for (const PetRaisePetState& pet : role->pet_raise_pets) {
      score = std::max(score, pet.growth / 10);
    }
  }
  out->WriteU8(rank_type);
  // The client reads `count + 1` rows and treats the last as the self row
  // (overwriting its server id and name with TK_ServerList/TK_RoleData).
  out->WriteU16(0);
  out->WriteU16(1);
  out->WriteU32(0);
  out->WriteString("");
  out->WriteU16(static_cast<uint16_t>(std::min<uint32_t>(0xFFFFu, score)));
  out->WriteU32(score);
}

void World::OnPetRaiseAdventure(SessionState* session, SerBuffer* in,
                                SerBuffer* out) {
  uint16_t map_id = 0;
  uint8_t scene_id = 0;
  uint16_t pet_uid = 0;
  Role* role = RoleOf(session);
  const auto fail = [&](uint8_t code) { out->WriteU8(code); };
  if (role == nullptr || catalog_ == nullptr || !in->ReadU16(&map_id) ||
      !in->ReadU8(&scene_id) || !in->ReadU16(&pet_uid)) {
    fail(1);
    return;
  }
  role->EnsurePetRaiseDefaults();
  if (scene_id < 1 || scene_id > kPetRaiseSceneCount ||
      !role->pet_raise_scenes[scene_id - 1].unlocked) {
    fail(1);
    return;
  }
  PetRaiseSceneState& scene = role->pet_raise_scenes[scene_id - 1];
  if (scene.adv_status != 1) {
    fail(1);
    return;
  }
  const PetRaisePetState* pet = role->FindPetRaisePet(pet_uid);
  if (pet == nullptr || pet->scene_id != scene_id) {
    fail(1);
    return;
  }
  const PetRaiseMapProto* map = nullptr;
  for (const PetRaiseMapProto& row : catalog_->pet_raise_maps()) {
    if (row.map_id == map_id) {
      map = &row;
      break;
    }
  }
  if (map == nullptr || role->level < map->unlock_lv) {
    fail(1);
    return;
  }
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t duration =
      static_cast<uint32_t>(map_id) * kPetRaiseAdventureSeconds;
  const Role old_role = *role;
  scene.adv_status = 2;
  scene.adv_map = map_id;
  scene.adv_pet_uid = pet_uid;
  scene.adv_end = static_cast<uint32_t>(
      std::min<int64_t>(0xFFFFFFFFLL, now + duration));
  scene.adv_cost = static_cast<uint16_t>(
      std::min<uint32_t>(0xFFFFu, duration));
  role->pet_raise_dirty = true;
  if (repository_ == nullptr || !repository_->SaveRole(*role)) {
    *role = old_role;
    fail(1);
    return;
  }
  out->WriteU8(0);
  out->WriteU8(scene_id);
  out->WriteU32(scene.adv_end);
  out->WriteU16(scene.adv_cost);
  out->WriteU8(scene.adv_free);
}

void World::OnPetRaiseAdventureAward(SessionState* session, SerBuffer* in,
                                     SerBuffer* out) {
  uint8_t scene_id = 0;
  Role* role = RoleOf(session);
  const auto fail = [&](uint8_t code) { out->WriteU8(code); };
  if (role == nullptr || catalog_ == nullptr || !in->ReadU8(&scene_id)) {
    fail(1);
    return;
  }
  role->EnsurePetRaiseDefaults();
  if (scene_id < 1 || scene_id > kPetRaiseSceneCount ||
      !role->pet_raise_scenes[scene_id - 1].unlocked) {
    fail(1);
    return;
  }
  PetRaiseSceneState& scene = role->pet_raise_scenes[scene_id - 1];
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  if (scene.adv_status != 2 || scene.adv_end > now) {
    fail(1);
    return;
  }
  PetRaisePetState* pet = role->FindPetRaisePet(scene.adv_pet_uid);
  if (pet == nullptr) {
    scene.adv_status = 1;
    scene.adv_map = 0;
    scene.adv_pet_uid = 0;
    scene.adv_end = 0;
    scene.adv_cost = 0;
    role->pet_raise_dirty = true;
    if (repository_ != nullptr) repository_->SaveRole(*role);
    fail(1);
    return;
  }
  const uint16_t map_id = scene.adv_map;
  const Role old_role = *role;
  std::vector<RewardEntry> rewards;
  rewards.push_back(RewardEntry{1, kGoldItemId, map_id * 1000u});
  std::mt19937_64 rng(CombineNextSeed(role, ++next_combine_serial_));
  const uint32_t egg_chance = std::min<uint32_t>(100u, 20u * map_id);
  if (CombinePick(rng, 100) < egg_chance) {
    rewards.push_back(RewardEntry{1, map_id >= 3 ? 32133u : 32132u, 1});
  }
  if (const PetRaiseEffectProto* effect =
          catalog_->FindPetRaiseEffect(pet->ger_id)) {
    const uint32_t fruit = PetRaiseExtraFruitItemId(effect->effect_type);
    if (fruit != 0) {
      const uint32_t count = static_cast<uint32_t>(1 + pet->level / 10);
      rewards.push_back(RewardEntry{1, fruit, count});
    }
  }
  const uint32_t growth_gain = static_cast<uint32_t>(map_id) * 1000u;
  pet->growth = static_cast<uint32_t>(
      std::min<uint64_t>(0xFFFFFFFFULL,
                         static_cast<uint64_t>(pet->growth) + growth_gain));
  PetRaiseNormalizePet(*catalog_, pet);
  role->pet_raise_adv_total = static_cast<uint32_t>(
      std::min<uint64_t>(0xFFFFFFFFULL,
                         static_cast<uint64_t>(role->pet_raise_adv_total) +
                             static_cast<uint64_t>(map_id) *
                                 kPetRaiseAdventureSeconds));
  scene.adv_status = 1;
  scene.adv_map = 0;
  scene.adv_pet_uid = 0;
  scene.adv_end = 0;
  scene.adv_cost = 0;
  role->pet_raise_dirty = true;
  const GrantedRewards granted = GrantRewards(role, rewards);
  if (repository_ == nullptr || !repository_->SaveRole(*role)) {
    *role = old_role;
    fail(1);
    return;
  }
  out->WriteU8(0);
  out->WriteU8(scene_id);
  PetRaiseWriteRewardInfo(out, granted);
  PushItems(session, granted.items, granted.new_items);
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0 ||
      granted.medal != 0) {
    PushCurrency(session);
  }
  std::printf("[world] pet raise adventure award role=%lld scene=%u pet=%u "
              "map=%u growth=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(scene_id),
              static_cast<unsigned>(pet->uid),
              static_cast<unsigned>(map_id), pet->growth);
}

void World::OnPetRaiseEndReward(SessionState* session, SerBuffer* in,
                                SerBuffer* out) {
  uint8_t scene_id = 0;
  Role* role = RoleOf(session);
  const auto fail = [&](uint8_t code) { out->WriteU8(code); };
  if (role == nullptr || catalog_ == nullptr || !in->ReadU8(&scene_id)) {
    fail(1);
    return;
  }
  role->EnsurePetRaiseDefaults();
  if (scene_id < 1 || scene_id > kPetRaiseSceneCount ||
      !role->pet_raise_scenes[scene_id - 1].unlocked ||
      role->pet_raise_scenes[scene_id - 1].status != 3) {
    fail(1);
    return;
  }
  const Role old_role = *role;
  const uint32_t score = PetRaiseSceneScore(*role, scene_id);
  std::vector<RewardEntry> rewards;
  if (const PetRaiseRewardProto* tier =
          catalog_->PetRaiseRewardForScore(score)) {
    rewards = tier->entries;
  }
  const GrantedRewards granted = GrantRewards(role, rewards);
  const bool current_in_scene =
      role->pet_raise_current_pet != 0 &&
      role->pet_raise_current_scene == scene_id;
  role->pet_raise_pets.erase(
      std::remove_if(role->pet_raise_pets.begin(), role->pet_raise_pets.end(),
                     [&](const PetRaisePetState& pet) {
                       return pet.scene_id == scene_id;
                     }),
      role->pet_raise_pets.end());
  PetRaiseSceneState& scene = role->pet_raise_scenes[scene_id - 1];
  scene.status = 1;
  scene.adv_status = 1;
  scene.adv_map = 0;
  scene.adv_pet_uid = 0;
  scene.adv_end = 0;
  scene.adv_cost = 0;
  if (current_in_scene ||
      role->FindPetRaisePet(role->pet_raise_current_pet) == nullptr) {
    role->pet_raise_current_pet = 0;
    role->pet_raise_current_scene = 0;
  }
  role->pet_raise_dirty = true;
  if (repository_ == nullptr || !repository_->SaveRole(*role)) {
    *role = old_role;
    fail(1);
    return;
  }
  out->WriteU8(0);
  out->WriteU8(scene_id);
  PetRaiseWriteRewardInfo(out, granted);
  PushItems(session, granted.items, granted.new_items);
  if (granted.coin != 0 || granted.gold != 0 || granted.badge != 0 ||
      granted.medal != 0) {
    PushCurrency(session);
  }
  std::printf("[world] pet raise end reward role=%lld scene=%u score=%u "
              "items=%zu coin=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(scene_id), score, granted.items.size(),
              granted.coin);
}

void World::OnPetRaiseUnlockScene(SessionState* session, SerBuffer* in,
                                  SerBuffer* out) {
  uint8_t scene_id = 0;
  Role* role = RoleOf(session);
  const auto fail = [&](uint8_t code) { out->WriteU8(code); };
  if (role == nullptr || catalog_ == nullptr || !in->ReadU8(&scene_id)) {
    fail(1);
    return;
  }
  role->EnsurePetRaiseDefaults();
  if (scene_id < 1 || scene_id > kPetRaiseSceneCount) {
    fail(1);
    return;
  }
  PetRaiseSceneState& scene = role->pet_raise_scenes[scene_id - 1];
  if (scene.unlocked) {
    out->WriteU8(0);
    return;
  }
  const PetRaiseGroundProto* ground = catalog_->FindPetRaiseGround(scene_id);
  const uint32_t need = ground == nullptr ? 0u : ground->condition_value;
  if (role->pet_raise_evolved_count < need) {
    fail(1);
    return;
  }
  const Role old_role = *role;
  scene.unlocked = 1;
  scene.status = 1;
  scene.adv_status = 1;
  scene.adv_free = 1;
  role->pet_raise_dirty = true;
  if (repository_ == nullptr || !repository_->SaveRole(*role)) {
    *role = old_role;
    fail(1);
    return;
  }
  out->WriteU8(0);
  std::printf("[world] pet raise unlock scene role=%lld scene=%u need=%u "
              "evolved=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(scene_id), need,
              static_cast<unsigned>(role->pet_raise_evolved_count));
}

void World::OnPetRaiseReplace(SessionState* session, SerBuffer* in,
                              SerBuffer* out) {
  uint16_t pet_uid = 0;
  Role* role = RoleOf(session);
  const auto fail = [&](uint8_t code) { out->WriteU8(code); };
  if (role == nullptr || catalog_ == nullptr || !in->ReadU16(&pet_uid)) {
    fail(1);
    return;
  }
  role->EnsurePetRaiseDefaults();
  PetRaisePetState* pet = role->FindPetRaisePet(pet_uid);
  if (pet == nullptr && pet_uid == 0) {
    pet = const_cast<PetRaisePetState*>(
        PetRaisePickPet(*role, role->pet_raise_current_pet));
  }
  if (pet == nullptr && pet_uid == 0) {
    pet = const_cast<PetRaisePetState*>(PetRaisePickPet(*role, 0));
  }
  if (pet == nullptr || pet->scene_id < 1 ||
      pet->scene_id > kPetRaiseSceneCount ||
      !role->pet_raise_scenes[pet->scene_id - 1].unlocked) {
    fail(1);
    return;
  }
  const Role old_role = *role;
  role->pet_raise_current_scene = pet->scene_id;
  role->pet_raise_current_pet = pet->uid;
  role->pet_raise_dirty = true;
  if (repository_ == nullptr || !repository_->SaveRole(*role)) {
    *role = old_role;
    fail(1);
    return;
  }
  out->WriteU8(0);
  std::printf("[world] pet raise replace role=%lld pet=%u scene=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(pet->uid),
              static_cast<unsigned>(pet->scene_id));
}

}  // namespace pkq
