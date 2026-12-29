#include "world_internal.hpp"

#include <algorithm>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "pkq/battle.hpp"

namespace pkq {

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
void WriteRewardInfo(SerBuffer* out, uint32_t coin, uint32_t role_exp,
                     uint32_t ger_exp, uint32_t gold, uint32_t reputation,
                     const std::vector<std::pair<uint32_t, uint32_t>>& items,
                     const std::vector<std::pair<uint32_t, uint32_t>>& gers) {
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
            [](const HandbookRowProto* a, const HandbookRowProto* b) {
              return a->id < b->id;
            });
  return row;
}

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

GerBookOwnedState CaptureGerBookOwnedState(const Role& role,
                                           const Catalog& catalog) {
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


Ger* FindGerById(Role* role, uint64_t uid) {
  if (role == nullptr) return nullptr;
  for (Ger& ger : role->gers) {
    if (static_cast<uint64_t>(ger.id) == uid) return &ger;
  }
  return nullptr;
}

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

uint32_t TalentSpentPoints(const Role& role) {
  uint32_t spent = 0;
  for (const auto& [talent_id, state] : role.talents) {
    (void)talent_id;
    spent += state.now_active;
  }
  return spent;
}

}  // namespace pkq
