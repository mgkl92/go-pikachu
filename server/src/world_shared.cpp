#include "world_internal.hpp"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "pkq/battle.hpp"
#include "pkq/battle_replay.hpp"
#include "pkq/fight_codec.hpp"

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
  const GerProto* proto = catalog.FindAnyGer(ger->type_id);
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
    const GerProto* proto = catalog.FindAnyGer(ger_id);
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


// Local calendar day as YYYYMMDD; the dungeon attempt counters are daily and
// the server has no timezone setting, so it follows the host clock.
uint32_t LocalDay(int64_t now) {
  const std::time_t seconds = static_cast<std::time_t>(now);
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &seconds);
#else
  localtime_r(&seconds, &local);
#endif
  return static_cast<uint32_t>((local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 +
                               local.tm_mday);
}

// A `structDatas` replay: the player and enemy fighter records (each carrying
// its damage in +0x40) followed by the real action stream reconstructed from
// TK_SceneGame's deterministic BattleResult.log and the trailing win byte
// (sc_fight+0x19, read by TK_SceneGame::delayOver).
//
// `enemy_damage_total` is the settlement damage the caller already reports (it
// may include the world-boss buff and pool clamp), `enemy_max_hp` is the HP bar
// maximum (the season pool for the world boss). Both units start at full HP;
// each logged hit is an attack animation on the attacker, a hurt animation on
// the defender and an HP delta on that defender, so the client's own
// changeBoold @0x1ef67e8 drives the bars and the result total instead of a
// synthetic number. The old empty action stream forced a phantom unit with 0 HP
// just to keep scene+0x5a0 non-zero; with real deltas the enemy node itself ends
// at `enemy_max_hp - enemy_damage_total`, so loadArmy's sum minus onMainOver's
// remaining HP is the same value without a second unit.
void WriteStructDatas(SerBuffer* out, const BattleActor& player, const BattleActor& enemy,
                      const BattleResult& result, uint64_t enemy_damage_total,
                      uint64_t enemy_max_hp, bool win) {
  constexpr uint8_t kPlayerSlot = 1;
  constexpr uint8_t kMonsterSlot = 0xFF;  // -1: wild/monster grid index 0
  const uint64_t enemy_start_hp = enemy_max_hp;
  const uint64_t enemy_target =
      std::min<uint64_t>(enemy_damage_total, enemy_start_hp);

  // Rebuild the enemy HP deltas from the log. A normal fight's sum already
  // matches enemy_target; the world-boss buff/pool clamp (and the legacy 1-damage
  // floor) scales the per-hit deltas proportionally so the final HP still
  // equals enemy_start_hp - enemy_target.
  std::vector<uint64_t> enemy_deltas;
  std::vector<uint64_t> enemy_raw;
  uint64_t natural_enemy_hp = enemy_start_hp;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor != 0) continue;
    const uint64_t applied = std::min<uint64_t>(entry.damage, natural_enemy_hp);
    natural_enemy_hp -= applied;
    enemy_raw.push_back(applied);
    enemy_deltas.push_back(applied);
  }
  const uint64_t natural_enemy_total = enemy_start_hp - natural_enemy_hp;
  if (natural_enemy_total != enemy_target && !enemy_deltas.empty()) {
    uint64_t weight_left = natural_enemy_total;
    uint64_t alloc_left = enemy_target;
    for (size_t i = 0; i < enemy_deltas.size(); ++i) {
      uint64_t delta = 0;
      if (i + 1 == enemy_deltas.size()) {
        delta = alloc_left;
      } else if (weight_left != 0) {
        delta = static_cast<uint64_t>(
            static_cast<__uint128_t>(enemy_raw[i]) * alloc_left / weight_left);
      }
      if (delta > alloc_left) delta = alloc_left;
      enemy_deltas[i] = delta;
      alloc_left -= delta;
      weight_left -= std::min<uint64_t>(weight_left, enemy_raw[i]);
    }
  } else if (natural_enemy_total == 0 && enemy_target != 0 && !enemy_deltas.empty()) {
    enemy_deltas.back() = enemy_target;
  }

  // The enemy's damage to the player is always the real HP loss from the log.
  uint64_t player_remaining = player.max_hp;
  std::vector<uint64_t> player_deltas;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor == 0) continue;
    const uint64_t applied = std::min<uint64_t>(entry.damage, player_remaining);
    player_remaining -= applied;
    player_deltas.push_back(applied);
  }
  uint64_t enemy_extra = 0;
  for (uint64_t delta : player_deltas) enemy_extra += delta;

  std::vector<FightActionWire> actions;
  const auto push_turn_marker = [&actions]() {
    FightActionWire action;
    action.action_id = 10;
    actions.push_back(action);
  };
  const auto push_attack = [&actions](int target) {
    FightActionWire action;
    action.action_id = 21;
    action.target = static_cast<int8_t>(target);
    actions.push_back(action);
  };
  const auto push_hurt = [&actions](int target, uint64_t damage, bool lethal) {
    FightActionWire action;
    action.action_id = 51;
    action.target = static_cast<int8_t>(target);
    action.has_flags = true;
    action.flags = static_cast<uint16_t>(lethal ? 0x0030 : 0x0020);
    action.hp_delta = -static_cast<int64_t>(damage);
    actions.push_back(action);
  };
  size_t player_hit = 0;
  size_t enemy_hit = 0;
  uint8_t last_round = 0;
  uint64_t enemy_hp_left = enemy_start_hp;
  uint64_t player_hp_left = player.max_hp;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.round != last_round) {
      last_round = entry.round;
      push_turn_marker();
    }
    if (entry.actor == 0) {
      const uint64_t delta =
          player_hit < enemy_deltas.size() ? enemy_deltas[player_hit++] : 0;
      push_attack(1);
      if (delta != 0) {
        const uint64_t applied = std::min(delta, enemy_hp_left);
        enemy_hp_left -= applied;
        push_hurt(-1, applied, enemy_hp_left == 0);
      }
    } else {
      const uint64_t delta =
          enemy_hit < player_deltas.size() ? player_deltas[enemy_hit++] : 0;
      push_attack(-1);
      if (delta != 0) {
        const uint64_t applied = std::min(delta, player_hp_left);
        player_hp_left -= applied;
        push_hurt(1, applied, player_hp_left == 0);
      }
    }
  }

  const uint64_t player_extra = enemy_target;
  FightActorWire player_wire;
  player_wire.uid = 1;
  player_wire.type_id = static_cast<uint16_t>(player.type_id);
  player_wire.slot = static_cast<int8_t>(kPlayerSlot);
  player_wire.hp = player.max_hp;
  player_wire.max_hp = player.max_hp;
  player_wire.attack = player.attack;
  player_wire.speed = player.speed;
  player_wire.pos1 = 1;
  player_wire.pos2 = 1;
  player_wire.camp = 0;
  player_wire.extra = player_extra;
  FightActorWire enemy_wire;
  enemy_wire.uid = 2;
  enemy_wire.type_id = static_cast<uint16_t>(enemy.type_id);
  enemy_wire.slot = static_cast<int8_t>(kMonsterSlot);
  enemy_wire.hp = enemy_start_hp;
  enemy_wire.max_hp = enemy_max_hp;
  enemy_wire.attack = enemy.attack;
  enemy_wire.speed = enemy.speed;
  enemy_wire.pos1 = 0xFFFF;
  enemy_wire.pos2 = 0xFFFF;
  enemy_wire.camp = 1;
  enemy_wire.extra = enemy_extra;
  const std::vector<FightActorWire> fighters = {player_wire, enemy_wire};
  FightFrameEncoder::WriteFightRequest(out, fighters, actions, win);
}

// M46b-3: build the player roster from the real formation slots. Slot numbers
// come from cs_ger_standup / cs_ger_move_pos / cs_ger_unload (1..8) and are
// kept as the wire slot; M46 caps a battle team at six members, so positions
// beyond the sixth occupied slot stay client-side until the cap is raised.
// M46g: attach worn medal skills and the formations satisfied by the medals
// worn on this spirit. Empty when the role owns no medals, so seeded battles
// keep their exact legacy actor state.
void AttachMedalLoadout(const Catalog& catalog, const Role& role, const Ger& ger,
                        BattleActor* actor) {
  if (role.medals.empty()) return;
  std::unordered_set<uint32_t> worn;
  for (const Medal& medal : role.medals) {
    if (medal.ger_id != ger.id) continue;
    const MedalHandbookProto* row = catalog.FindMedalHandbookByItem(
        medal.item_id, static_cast<uint8_t>(medal.kind + 1));
    if (row == nullptr) continue;
    worn.insert(medal.item_id);
    if (row->medal_skill_id != 0 &&
        std::find(actor->medal_skill_ids.begin(), actor->medal_skill_ids.end(),
                  row->medal_skill_id) == actor->medal_skill_ids.end()) {
      actor->medal_skill_ids.push_back(row->medal_skill_id);
    }
  }
  if (worn.empty()) return;
  for (const MedalCombinationProto& combo : catalog.medal_combinations()) {
    bool active = !combo.medal_skill_ids.empty();
    for (uint16_t required : combo.medal_skill_ids) {
      if (worn.find(required) == worn.end()) {
        active = false;
        break;
      }
    }
    if (active) actor->medal_combination_ids.push_back(combo.id);
  }
}

// M46i: attach one active roletalent point per tree. A point row already
// carries the cumulative effect for its level (11001 +1, 11002 +2, ...), so only
// the frontier row selected by `now_active` contributes; summing all earlier
// rows would double-count the tree.
void AttachTalentLoadout(const Catalog& catalog, const Role& role,
                         BattleActor* actor) {
  actor->trainer_special_id = role.trainer_special_id;
  if (role.talents.empty()) return;
  for (const auto& [talent_id, state] : role.talents) {
    if (state.now_active == 0) continue;
    const TalentProto* talent = catalog.FindTalent(talent_id);
    if (talent == nullptr || talent->point_ids.empty()) continue;
    const size_t frontier =
        std::min<size_t>(state.now_active, talent->point_ids.size());
    actor->talent_point_ids.push_back(talent->point_ids[frontier - 1]);
  }
}

BattleTeam MakePlayerTeam(const Catalog& catalog, const Role& role) {
  BattleTeam team;
  team.camp = 0;
  for (size_t slot = 0; slot < Role::kFormationSlots; ++slot) {
    if (team.count >= kMaxBattleTeamSize) break;
    const int64_t ger_id = role.formation[slot];
    if (ger_id == 0) continue;
    const Ger* ger = role.FindGer(ger_id);
    if (ger == nullptr) continue;
    const GerProto* proto = catalog.FindGer(ger->type_id);
    if (proto == nullptr) continue;
    BattleActor actor = MakePlayerActor(catalog, role, *proto, ger->level,
                                        ger->intelligence_lv);
    actor.uid = 0;
    actor.camp = 0;
    actor.slot = static_cast<int8_t>(slot + 1);
    AttachMedalLoadout(catalog, role, *ger, &actor);
    AttachTalentLoadout(catalog, role, &actor);
    team.Add(actor);
  }
  // Keep a legacy roster-only role (or one whose fielded spirit was consumed)
  // fighting with its first spirit instead of sending an empty team.
  if (team.count == 0 && !role.gers.empty()) {
    const Ger& ger = role.gers.front();
    if (const GerProto* proto = catalog.FindGer(ger.type_id)) {
      BattleActor actor = MakePlayerActor(catalog, role, *proto, ger.level,
                                          ger.intelligence_lv);
      actor.uid = 0;
      actor.camp = 0;
      actor.slot = 1;
      AttachMedalLoadout(catalog, role, ger, &actor);
      AttachTalentLoadout(catalog, role, &actor);
      team.Add(actor);
    }
  }
  return team;
}

// Build the opponent's full team for a friendly duel (free fight). The edge
// role is another persisted role whose formation and loadouts are attached by
// MakePlayerTeam; mirror it onto camp 1 while preserving the formation slot's
// front/back magnitude so talent passives keep working for the defender.
BattleTeam MakeFreeFightEnemyTeam(const Catalog& catalog, const Role& role) {
  const BattleTeam source = MakePlayerTeam(catalog, role);
  BattleTeam team;
  team.camp = 1;
  for (size_t i = 0; i < source.count; ++i) {
    BattleActor actor = source.members[i];
    actor.uid = 0;
    actor.camp = 1;
    const int magnitude = actor.slot < 0 ? -static_cast<int>(actor.slot)
                                         : static_cast<int>(actor.slot);
    actor.slot = static_cast<int8_t>(-std::max(1, magnitude));
    team.Add(actor);
  }
  return team;
}

BattleTeam MakeRivalTeam(const Catalog& catalog,
                         const std::vector<std::pair<uint32_t, uint16_t>>& gers) {
  BattleTeam team;
  team.camp = 1;
  for (const auto& [type_id, level] : gers) {
    if (team.count >= kMaxBattleTeamSize) break;
    BattleActor actor = MakeEnemy(catalog, type_id, level == 0 ? 1 : level);
    actor.uid = 0;
    actor.slot = 0;
    actor.camp = 1;
    team.Add(actor);
  }
  return team;
}

BattleTeam MakeEnemyTeam(const BattleActor& enemy) {
  BattleTeam team;
  team.camp = 1;
  BattleActor actor = enemy;
  actor.uid = 0;
  actor.slot = 0;
  actor.camp = 1;
  team.Add(actor);
  return team;
}

// Use the 6v6 replay writer only when the fight actually has more than the
// legacy two units; a single player + single enemy keeps byte-identical 1v1
// output (and every existing slice assertion).  Enabled by default after the
// M46b-4 device regression; set PKQ_TEAM_BATTLE=0 to opt back into the legacy
// 1v1 writer for an otherwise multi-unit fight.
bool TeamBattleEnabled() {
  const char* raw = std::getenv("PKQ_TEAM_BATTLE");
  return raw == nullptr || raw[0] == '\0' || std::string(raw) != "0";
}

bool UseTeamBattle(const BattleTeam& player, const BattleTeam& enemy) {
  return TeamBattleEnabled() && player.count + enemy.count > 2;
}

void WriteTeamStructDatas(SerBuffer* out, const BattleTeam& player,
                          const BattleTeam& enemy, const BattleResult& result) {
  const TeamReplayFrame frame = BuildTeamReplay(player, enemy, result);
  WriteTeamReplay(out, frame);
}



// Remaining 飞机 challenges of today's row. A 购买 (cs_carlos_buy 0x39d5) adds one
// to the daily cap, which is why `bought` is part of the subtraction.
uint16_t KarosBattlesLeft(const Role::KarosState& state) {
  const uint32_t limit = kKarosBattlesPerDay + state.bought;
  return state.battles_used >= limit
             ? 0
             : static_cast<uint16_t>(limit - state.battles_used);
}

// One PM_Carlos_RankData row of sc_carlos_rank_list 0x3a02, field order from
// PM_Carlos_RankData::create @0x140ef58. `head`/`roleTitle`/`vip` stay 0 (the role
// table has no columns for them, same choice as the arena and friend rows) and the
// two win/loss counters stay 0 because this server does not track plane duels.
void WriteKarosRankRow(uint32_t role_id, const std::string& name, uint16_t level,
                       uint32_t score, uint32_t rank, SerBuffer* out) {
  out->WriteU32(role_id);
  out->WriteString(name);
  out->WriteU8(1);                 // isMale
  out->WriteU32(0);                // head
  out->WriteU8(0);                 // roleTitle
  out->WriteU16(level);
  out->WriteU64(score);
  out->WriteU32(0);                // winCount
  out->WriteU32(0);                // failCount
  out->WriteU32(0);                // equalCount
  out->WriteU32(rank);
  out->WriteU32(kKarosRankServerId);
  out->WriteU8(kKarosAircraftId);  // planeType: the 滑翔机 template, like every
                                   // row of 0x39e0/0x39ec (0 would crash the layer)
  out->WriteU8(0);                 // vip
}

// One p_rewardValue as PM_RewardView::readRewardTemplateValue @0x1bc9a58 reads
// it. The wire type is *not* the table's rewardtype: 1 = 金币 (id pinned to
// 20007), 2 = 钻石/20008, 3 = 徽章/20006, 4 = 20005 and 5 = 20004, each followed
// by a u32 amount. Types 6 and 7 take one packed u32 (`id << 16 | count`) and
// differ only in the inner RewardTempleteValue type the parser stores:
//   6 -> item (`getItemTempleteByID`), 7 -> spirit
// (`TK_GerManager::getGerRealNameWithType`). Both 0x420D and 0x420F branch on
// that inner type while they build the reward icons, so an item sent as 7 shows
// an empty spirit icon (verified on device: the 7-day popup came up with an
// empty grid before this fix). The daily-sign table's rows are all rewardtype=1
// with an `xml/item` id, so the mapping has to happen here.
void WriteRewardValue(SerBuffer* out, const RewardEntry& entry) {
  // `rewardtype=2` is a spirit in the tables that use that convention; the
  // wire side distinguishes it from an item by type 7 instead of 6.
  if (entry.type == 2) {
    const uint32_t count = std::min<uint32_t>(entry.count, 0xFFFFu);
    out->WriteU8(7);
    out->WriteU32((entry.value << 16) | count);
    return;
  }
  uint8_t kind = 6;  // 道具, packed
  if (entry.value == kGoldItemId) {
    kind = 1;
  } else if (entry.value == kDiamondItemId) {
    kind = 2;
  } else if (entry.value == kBadgeItemId) {
    kind = 3;
  }
  out->WriteU8(kind);
  if (kind >= 6) {
    const uint32_t count = std::min<uint32_t>(entry.count, 0xFFFFu);
    out->WriteU32((entry.value << 16) | count);
  } else {
    out->WriteU32(entry.count);
  }
}

// Total units of one `xml/item` id in the bag. Role keeps at most one stack per
// id (AddItem/ConsumeItem fold on item_id), but summing is cheap and immune to a
// future split.
uint32_t ItemTotal(const Role& role, uint32_t item_id) {
  uint32_t total = 0;
  for (const ItemStack& stack : role.items) {
    if (stack.item_id == item_id) total += stack.count;
  }
  return total;
}

}  // namespace pkq
