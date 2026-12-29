#include "world_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

namespace pkq {

namespace {
uint16_t DragonIslandPosX(uint32_t targ_id);
uint16_t DragonIslandPosY(uint32_t targ_id);
}  // namespace

// One island row of sc_carlos_relic_war_base_info. PM_Dragon_island::create
// @0x136934c calls update @0x13691b8, which reads, in this order,
//   u32 targID (+0x18), u32 islandState (+0x1c), u8 natureType (+0x20),
//   u64 maxHp (+0x28), u64 nowHp (+0x30), u16 posX (+0x38, /10),
//   u16 posY (+0x3a, /10)
// so a row is 29 bytes. The client divides both positions by 10, which is why the
// wire carries design pixels * 10.
void WriteDragonIslandRow(SerBuffer* out, uint32_t targ_id, uint32_t island_state,
                          uint8_t nature, uint64_t max_hp, uint64_t now_hp,
                          uint16_t pos_x, uint16_t pos_y) {
  out->WriteU32(targ_id);
  out->WriteU32(island_state);
  out->WriteU8(nature);
  out->WriteU64(max_hp);
  out->WriteU64(now_hp);
  out->WriteU16(pos_x);
  out->WriteU16(pos_y);
}

// The island part of sc_carlos_relic_attack 0x3a19: the same 25 bytes as
// PM_Dragon_island::updatePart @0x13692xx, i.e. a row without the leading targID.
// The attack frame carries the id on its own (ReadUINT32 -> getDragonIslandBy) and
// then calls updatePart, so writing the 29-byte row here leaves four bytes the
// parser reads as the island state.
void WriteDragonIslandPart(SerBuffer* out, uint32_t island_state, uint8_t nature,
                           uint64_t max_hp, uint64_t now_hp, uint16_t pos_x,
                           uint16_t pos_y) {
  out->WriteU32(island_state);
  out->WriteU8(nature);
  out->WriteU64(max_hp);
  out->WriteU64(now_hp);
  out->WriteU16(pos_x);
  out->WriteU16(pos_y);
}

// The island map key. `gui_main_dragon.ccbi` only owns five normal boss slots
// (`m_pBossAtt1..5`, `m_pBossHpPercent1..5`, ...) and PM_LayerDragonMain::init
// @0x148bf8c branches on key 6 for 大boss, then loops `for (i = 1; i != 6; ++i)`
// over the island map and indexes those arrays with i-1. So the wire carries
// slots 1..5 plus slot 6, and each slot's `natureType` is the template that
// slot renders: slot 1..5 -> natures 1..5, slot 6 -> nature 6 (大boss). The 20
// `xml/item/dragonmine` rows stay in the catalog; only slots 1..6 are active.
uint32_t DragonTargIdForNature(uint8_t nature) {
  if (nature >= 1 && nature <= kDragonActiveIslandRows) return nature;
  return 0;
}

uint8_t DragonNatureForTargId(uint32_t targ_id) {
  if (targ_id >= 1 && targ_id <= kDragonActiveIslandRows) {
    return static_cast<uint8_t>(targ_id);
  }
  return 0;
}

// One row of the 伤害榜 metadata list. PM_Dragon_Role::update @0x1366xxx reads
//   u32 roleID (+0x18), u32 serverID (+0x1c), u128 fightPower (+0x20),
//   u16 level (+0x30), u8 isMale (+0x32, stored as `byte != 0`), u8 title (+0x33),
//   u32 head (+0x34), u64 damageScore (+0x38)
// so a row is 40 bytes. The client keys it by `serverID * 10000000000 + roleID`,
// which is also how PM_NodeDragonRole looks a row up for one aircraft.
void WriteDragonRoleRow(SerBuffer* out, const Role& role, uint64_t damage_score) {
  out->WriteU32(static_cast<uint32_t>(role.id));
  out->WriteU32(kDragonZone);
  out->WriteU64(0);  // fightPower high 64 bits
  out->WriteU64(0);  // fightPower low 64 bits
  out->WriteU16(role.level == 0 ? 1 : role.level);
  out->WriteU8(1);  // isMale: no gender column here, 1 keeps the male icon
  out->WriteU8(0);  // title (称号): 0 = none
  out->WriteU32(0);  // head (avatar id): 0 = the client's default
  out->WriteU64(damage_score);
}

void World::OnDragonInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_carlos_relic_info 0x3a0f has no body. sc_carlos_relic_info @0x13699d0 reads:
  //   u16 canBattleTime      (+0x1b0)
  //   u32 buyNeedGold        (+0x1a8)
  //   u32 buyLeft            (+0x1ac)
  //   u8  status             (+0x1b4) -- getStatus has no caller in the whole
  //                                      library, so 0 is as good as anything
  //   u16 planeLevel         (+0x1b2)
  //   u8  rank               -- read ONCE here and handed to every reward row
  //   u16 n1, n1 x string    -- the box names
  //   u16 n2, n2 x u32       -- their gold prices
  //   u16 n3, n3 x u8        -- 1 = buyable, 0 = already opened (dimmed)
  //   u8  punishState        (+0x1d9)
  //   u32 punishTime         (+0x1dc)
  // The three lists are applied per index onto the same PM_DragonReward array, so
  // they must have the same length or the rows the client keeps stop matching.
  Role* role = RoleOf(session);
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  const Role::DragonState state =
      role == nullptr ? Role::DragonState{} : role->DragonToday(today);
  const uint16_t battles_left = state.battles_used >= kDragonBattlesPerDay
                                    ? 0
                                    : static_cast<uint16_t>(kDragonBattlesPerDay -
                                                            state.battles_used);
  const uint32_t buy_left = state.bought >= kDragonBuyMax
                                ? 0
                                : static_cast<uint32_t>(kDragonBuyMax - state.bought);

  out->WriteU16(battles_left);
  out->WriteU32(kDragonBuyGold);
  out->WriteU32(buy_left);
  out->WriteU8(0);  // status
  out->WriteU16(state.plane_level);
  out->WriteU8(kDragonBoxRank);

  const auto& boxes = catalog_->dragon_boxes();
  const size_t slots = std::min<size_t>(kDragonBoxSlots, boxes.size());
  out->WriteU16(static_cast<uint16_t>(slots));
  for (size_t i = 0; i < slots; ++i) out->WriteString(boxes[i].name);
  out->WriteU16(static_cast<uint16_t>(slots));
  for (size_t i = 0; i < slots; ++i) {
    out->WriteU32(i < std::size(kDragonBoxGold) ? kDragonBoxGold[i] : 0);
  }
  out->WriteU16(static_cast<uint16_t>(slots));
  for (size_t i = 0; i < slots; ++i) {
    out->WriteU8((state.box_opened & (1u << i)) == 0 ? 1 : 0);
  }
  out->WriteU8(0);  // punishState
  out->WriteU32(state.punish_until);

  std::printf("[world] dragon info role=%lld battles=%u/%u buy_left=%u plane=%u boxes=%zu "
              "opened=0x%02x\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), battles_left,
              kDragonBattlesPerDay, buy_left, state.plane_level, slots, state.box_opened);
}

void World::OnDragonWarBaseInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_carlos_relic_war_base_info 0x3a11 has no body. sc_carlos_relic_war_base_info
  // @0x136c970 reads:
  //   u8  status (1 = 战场已开战: the parser then sets isSign/isInWar, clears
  //              isInReady, and the 主城 entry icon switches to its "waring" art)
  //   u32 endTime        (+0x18c)
  //   u16 n, n x island row (PM_Dragon_island::create -> update)
  //   u16 n, n x aircraft row (PM_Carlos_Player::update @0x1410xxx)
  //   u16 n, n x ranking row (PM_Dragon_Role::update)
  //   u32 bigBossEndTimeLong (+0x188)
  //   u16 attack         (+0x1d2)
  //   u16 damage         (+0x1d4)
  // This server does not simulate aircraft: that list is empty. `gui_main_dragon.ccbi`
  // has five normal boss slots plus 大boss (key 6), so the map is sent as slots
  // 1..5 (natures 1..5) plus slot 6 (大boss, nature 6). PM_LayerDragonMain::init
  // loops the island map for i = 1..5 and keys its CCB arrays with i-1; a 0x3a12
  // entry for key 6 feeds its 大boss branch. Keys above 6 (the old 100 + nature
  // ids) index those five-slot arrays out of bounds; 20 templates are data only.
  Role* role = RoleOf(session);
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now);
  const Role::DragonState state =
      role == nullptr ? Role::DragonState{} : role->DragonToday(today);
  const uint32_t end_time = DragonWarEnd(now);

  out->WriteU8(kDragonWarStatusRunning);
  out->WriteU32(end_time);

  out->WriteU16(kDragonActiveIslandRows);
  for (uint32_t targ_id = 1; targ_id <= kDragonActiveIslandRows; ++targ_id) {
    const uint8_t nature = static_cast<uint8_t>(targ_id);
    // The pool is shared and persisted (schema v32), so the map has to show the
    // damage somebody already did, not the table's full HP.
    const Repository::DragonIslandPool* pool = DragonIslandAt(targ_id);
    const uint64_t max_hp = pool == nullptr ? kDragonIslandMaxHp : pool->max_hp;
    const uint64_t now_hp = pool == nullptr ? kDragonIslandMaxHp : pool->now_hp;
    WriteDragonIslandRow(out, targ_id,
                         now_hp == 0 ? kDragonIslandStateDead : kDragonIslandStateActive,
                         nature, max_hp, now_hp,
                         static_cast<uint16_t>(DragonIslandPosX(targ_id) * 10),
                         static_cast<uint16_t>(DragonIslandPosY(targ_id) * 10));
  }

  // Aircraft (PM_Carlos_Player): one row for the caller, so PM_LayerDragonMain
  // creates a PM_NodeDragonAirCraft for us and the damage-ranking source
  // (PM_DragonManager+0xb0) is not empty. The row is the full update row
  // (roleID/serverID + fields through the u16 attribute count 0).
  if (role != nullptr) {
    out->WriteU16(1);
    WriteDragonPlaneRow(out, *role, static_cast<uint32_t>(now));
  } else {
    out->WriteU16(0);
  }

  // Damage ranking. PM_DragonDamageDatasouce::sortArray re-sorts the list itself, so
  // the order is the server's choice; sorting by damage keeps the log readable.
  std::vector<std::pair<const Role*, uint64_t>> ranked;
  ranked.reserve(roles_.size());
  for (const auto& [id, other] : roles_) {
    (void)id;
    ranked.emplace_back(other.get(), other->DragonToday(today).damage);
  }
  std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
    if (a.second != b.second) return a.second > b.second;
    return a.first->id < b.first->id;
  });
  out->WriteU16(static_cast<uint16_t>(ranked.size()));
  for (const auto& [row_role, damage] : ranked) WriteDragonRoleRow(out, *row_role, damage);

  // No separate 大boss phase: the same "rest of today" window. getBigBossEndTime
  // (+0x184) is the field PM_NodeSmallBossPoint::ticktime reads, and this frame
  // never sets it -- only getBigBossEndTimeLong is on the wire.
  out->WriteU32(end_time);
  out->WriteU16(state.attack);
  out->WriteU16(static_cast<uint16_t>(std::min<uint32_t>(state.damage, 0xFFFF)));

  // 0x3a12 only carries bigBossEndTimeLong (+0x188), but ticktime reads the short
  // field (+0x184), which only sc_carlos_relic_update 0x3a2f writes. Queue that
  // frame once with the 大boss row so a freshly opened panel already has the
  // deadline instead of waiting for the first attack.
  if (role != nullptr) {
    if (const Repository::DragonIslandPool* boss = DragonIslandAt(6)) {
      PushDragonUpdate(*session, *role, 6, boss, end_time);
    }
  }

  std::printf("[world] dragon war info role=%lld islands=%u roles=%zu end=%u attack=%u "
              "damage=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              static_cast<unsigned>(kDragonActiveIslandRows), ranked.size(), end_time,
              state.attack,
              static_cast<uint32_t>(std::min<uint32_t>(state.damage, 0xFFFF)));
}


Repository::DragonIslandPool* World::DragonIslandAt(uint32_t targ_id) {
  if (!dragon_islands_loaded_) {
    dragon_islands_loaded_ = true;
    for (const Repository::DragonIslandPool& pool : repository_->LoadDragonIslands()) {
      dragon_islands_.emplace(pool.targ_id, pool);
    }
  }
  const uint8_t nature = DragonNatureForTargId(targ_id);
  if (nature == 0) return nullptr;
  // Validate against the canonical id, not the raw nature: an old database may
  // still hold the pre-slice-3 targID 106 row, which is no longer the 大boss key.
  bool known = false;
  for (const DragonIslandProto& island : catalog_->dragon_islands()) {
    if (DragonTargIdForNature(island.enchant) == targ_id) {
      known = true;
      break;
    }
  }
  if (!known) return nullptr;
  // The map only knows islands that somebody already hit; the rest answer with
  // the frame's full HP so the first attack on a fresh island still works.
  const auto found = dragon_islands_.find(targ_id);
  if (found != dragon_islands_.end()) return &found->second;
  Repository::DragonIslandPool fresh;
  fresh.targ_id = targ_id;
  fresh.max_hp = kDragonIslandMaxHp;
  fresh.now_hp = kDragonIslandMaxHp;
  return &dragon_islands_.emplace(targ_id, fresh).first->second;
}

uint32_t World::DragonWarEnd(int64_t now) {
  const uint32_t now_sec = static_cast<uint32_t>(now);
  if (dragon_war_end_ <= now_sec) {
    dragon_war_end_ = now_sec + kDragonWarWindowSeconds;
  }
  return dragon_war_end_;
}

namespace {

// 龙穴的飞机模板来自 xml/item/megaaircraft（PM_DragonManager::
// initAirCraftTemplete 读的也是它），飞机 id 用 Role::DragonState::plane_level。
uint16_t DragonAircraftIdFor(const Catalog& catalog, const Role& role) {
  const uint16_t level = role.dragon.plane_level == 0 ? 1 : role.dragon.plane_level;
  const MegaAircraftProto* craft = catalog.FindMegaAircraft(level);
  return craft == nullptr ? kDragonAircraftId : craft->id;
}

uint16_t DragonAircraftSpeedFor(const Catalog& catalog, const Role& role) {
  const uint16_t level = role.dragon.plane_level == 0 ? 1 : role.dragon.plane_level;
  const MegaAircraftProto* craft = catalog.FindMegaAircraft(level);
  if (craft != nullptr && craft->speed != 0) return craft->speed;
  return kDragonPlaneSpeed;
}

// Map coordinates (design pixels inside PM_LayerDragonMain's 640x1223 layer)
// for the five normal islands plus the 大boss slot 6. The server owns these
// because the client's `setPosition(getPosX(), getPosY())` puts each
// `PM_NodeSmallBossPoint` root at the row's posX/posY; sending (0,0) stacks all
// six nodes in the bottom-left corner and keeps their 前往 buttons off-screen
// (design (-18,-106) relative to the root). The layout keeps each island's
// buttons inside the open map area, away from the HUD panels.
uint16_t DragonIslandPosX(uint32_t targ_id) {
  switch (targ_id) {
    case 1: return 160;
    case 2: return 420;
    case 3: return 540;
    case 4: return 120;
    case 5: return 480;
    case 6: return 320;
    default: return 0;
  }
}

uint16_t DragonIslandPosY(uint32_t targ_id) {
  switch (targ_id) {
    case 1: return 700;
    case 2: return 850;
    case 3: return 860;
    case 4: return 520;
    case 5: return 600;
    case 6: return 1020;
    default: return 0;
  }
}

uint32_t DragonTravelSeconds(uint16_t from_x, uint16_t from_y, uint16_t to_x,
                             uint16_t to_y, uint16_t speed) {
  const double dx = static_cast<double>(to_x) - static_cast<double>(from_x);
  const double dy = static_cast<double>(to_y) - static_cast<double>(from_y);
  const double seconds = std::sqrt(dx * dx + dy * dy) /
                         static_cast<double>(speed == 0 ? kDragonPlaneSpeed : speed);
  const uint32_t rounded = static_cast<uint32_t>(std::ceil(seconds));
  return std::max(kDragonTravelMinSeconds, rounded);
}

}  // namespace

DragonPlaneState& World::DragonPlane(const Role& role) {
  auto it = dragon_planes_.find(role.id);
  if (it == dragon_planes_.end()) {
    it = dragon_planes_.emplace(role.id, DragonPlaneState{}).first;
  }
  return it->second;
}

bool World::DragonArriveIfDue(Role* role, uint32_t now) {
  if (role == nullptr) return false;
  const auto it = dragon_planes_.find(role->id);
  if (it == dragon_planes_.end()) return false;
  DragonPlaneState& plane = it->second;
  if (plane.target == 0 || plane.arrive_at == 0 || now < plane.arrive_at) return false;
  plane.x = DragonIslandPosX(plane.target);
  plane.y = DragonIslandPosY(plane.target);
  plane.arrive_at = 0;
  plane.start_sec = now;
  std::printf("[world] dragon plane arrive role=%lld island=%u at=(%u,%u)\n",
              static_cast<long long>(role->id), plane.target, plane.x, plane.y);
  return true;
}

// One full PM_Carlos_Player row (sc_carlos_relic_war_base_info aircraft list,
// sc_carlos_relic_war_update 0x3a13 and sc_carlos_relic_update 0x3a2f):
//   u32 roleID, u32 serverID, u16 startX/10, u16 startY/10, u16 endX/10,
//   u16 endY/10, u8 fly, u8 type, u8 targetID, u8 blood, u32 rebornSec,
//   string name, u32 startSec, u128 power, u16 level, u16 speed/10,
//   u16 n + n x {u32, u32}.
// A flight is start -> end over distance / speed counted from startSec; while
// idle start == end. The last u16 is the per-player attribute map count, read by
// PM_Carlos_Player::update/updatePart even when it is zero.
void World::WriteDragonPlaneRow(SerBuffer* out, Role& role, uint32_t now) {
  (void)DragonArriveIfDue(&role, now);
  const DragonPlaneState& plane = DragonPlane(role);
  const uint16_t end_x = plane.target == 0 ? plane.x : DragonIslandPosX(plane.target);
  const uint16_t end_y = plane.target == 0 ? plane.y : DragonIslandPosY(plane.target);
  const uint32_t start_sec = plane.target != 0 ? plane.start_sec : 0;
  const uint16_t speed = DragonAircraftSpeedFor(*catalog_, role);
  out->WriteU32(static_cast<uint32_t>(role.id));
  out->WriteU32(kDragonZone);
  out->WriteU16(static_cast<uint16_t>(plane.x * 10));
  out->WriteU16(static_cast<uint16_t>(plane.y * 10));
  out->WriteU16(static_cast<uint16_t>(end_x * 10));
  out->WriteU16(static_cast<uint16_t>(end_y * 10));
  out->WriteU8(static_cast<uint8_t>(DragonAircraftIdFor(*catalog_, role)));
  out->WriteU8(kDragonPlayerType);
  out->WriteU8(plane.target);
  out->WriteU8(kDragonPlaneBlood);
  out->WriteU32(0);  // rebornSec
  out->WriteString(role.name);
  out->WriteU32(start_sec);
  out->WriteU64(0);  // power, high half
  out->WriteU64(FightPowerOf(*catalog_, role));
  out->WriteU16(role.level);
  out->WriteU16(static_cast<uint16_t>(speed * 10));
  out->WriteU16(0);  // attribute map count
}

// 0x3a13 sc_carlos_relic_war_update: u16 n + n x {u32 roleID, u32 serverID,
// <PM_Carlos_Player::updatePart>}, then u16 attack and u16 damage. The aircraft
// row is always the caller's own plane, so the layer's upDatePlane() loop has the
// sprite it already knows about.
void World::PushDragonWarUpdate(SessionState* session, Role& role) {
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  SerBuffer body;
  body.WriteU16(1);  // aircraft: me
  WriteDragonPlaneRow(&body, role, now);
  body.WriteU16(role.dragon.attack);
  body.WriteU16(static_cast<uint16_t>(std::min<uint32_t>(role.dragon.damage, 0xFFFF)));
  QueuePush(session->id, kScDragonWarUpdate, body.raw());
}

// 0x3a2f sc_carlos_relic_update: u16 n + n x aircraft, u16 n + n x island
// (`u32 targID` + the 25-byte updatePart), u32 bigBossEndTime, u16 attack,
// u16 damage. The aircraft list carries the caller's own plane (a move / stop
// changes only that row); the island list has the one row an attack or a move
// touched, or zero rows for a stop. Sending it to every logged-in session is what
// makes the shared pool shared: 0x3a19 only answers the attacker and 0x3a13 only
// refreshes their own counters.
void World::PushDragonUpdate(const SessionState& session, Role& role, uint32_t targ_id,
                             const Repository::DragonIslandPool* island,
                             uint32_t big_boss_end) {
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const uint32_t today = LocalDay(static_cast<int64_t>(now));
  const Role::DragonState& state = role.DragonToday(today);
  SerBuffer body;
  body.WriteU16(1);  // aircraft: me, so the layer calls upDatePlane()
  WriteDragonPlaneRow(&body, role, now);
  if (island != nullptr) {
    const uint8_t nature = DragonNatureForTargId(targ_id);
    body.WriteU16(1);  // one island row
    body.WriteU32(targ_id);
    WriteDragonIslandPart(&body,
                          island->now_hp == 0 ? kDragonIslandStateDead
                                              : kDragonIslandStateActive,
                          nature, island->max_hp, island->now_hp,
                          static_cast<uint16_t>(DragonIslandPosX(targ_id) * 10),
                          static_cast<uint16_t>(DragonIslandPosY(targ_id) * 10));
  } else {
    body.WriteU16(0);  // stop changes only the aircraft row
  }
  body.WriteU32(big_boss_end);  // +0x184, read by ticktime / onResetWnd
  body.WriteU16(state.attack);
  body.WriteU16(static_cast<uint16_t>(std::min<uint32_t>(state.damage, 0xFFFF)));
  QueuePush(session.id, kScDragonUpdate, body.raw());
}

void World::BroadcastDragonIslandUpdate(uint32_t targ_id,
                                        const Repository::DragonIslandPool& island,
                                        uint32_t big_boss_end) {
  for (const auto& [session_id, other] : sessions_) {
    (void)session_id;
    if (other.role_id == 0) continue;
    const auto role_it = roles_.find(other.role_id);
    if (role_it == roles_.end()) continue;
    PushDragonUpdate(other, *role_it->second, targ_id, &island, big_boss_end);
  }
}

void World::OnDragonSign(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_sign 0x3a0d carries one u8: the island slot the player picked
  // on the 报名 page (PM_LayerUnionPlaneSign::goDragonSign @0x159xxxx sends
  // `selected + 1`, so it is 1-based). Only the five normal slots exist, so 1..5.
  uint8_t slot = 0;
  (void)in->ReadU8(&slot);
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kDragonSignAlready);
    return;
  }
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  Role::DragonState& state = role->DragonToday(today);
  const bool known = slot >= 1 && slot <= kDragonNormalIslandSlots;
  // sc_carlos_relic_sign reads a single status byte; 1 is the only one that runs
  // setIsSign(1) and pops 报名成功 (50000110). 2 (20000390) and 3 (50000119) print
  // their own text, which is what "已经报过名" and "没有这个岛" need.
  if (!known) {
    out->WriteU8(kDragonSignBadSlot);
    std::printf("[world] dragon sign role=%lld slot=%u rejected=bad_slot\n",
                static_cast<long long>(role->id), slot);
    return;
  }
  if (state.sign != 0) {
    out->WriteU8(kDragonSignAlready);
    std::printf("[world] dragon sign role=%lld slot=%u rejected=already\n",
                static_cast<long long>(role->id), slot);
    return;
  }
  state.sign = 1;
  role->AddDailyCounter(today, kDailyDragonRelicJoin, 1);
  role->dragon_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(kDragonSignOk);
  PushTaskChange(session, {kTaskConditionDragonRelicJoin}, /*boxes=*/false);
  std::printf("[world] dragon sign role=%lld slot=%u\n", static_cast<long long>(role->id),
              slot);
}

void World::OnDragonUnrequest(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_relic_unrequest 0x3a21 has no body
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(0);
    return;
  }
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  Role::DragonState& state = role->DragonToday(today);
  const bool was_signed = state.sign != 0;
  state.sign = 0;
  role->dragon_dirty = true;
  repository_->SaveRole(*role);
  // sc_carlos_relic_unrequest (0x3a22) reads one u8 and clears isSign for 0 and 1
  // alike; 1 is the "已取消" branch, 0 is the silent one.
  out->WriteU8(was_signed ? 1 : 0);
  std::printf("[world] dragon unrequest role=%lld was_signed=%d\n",
              static_cast<long long>(role->id), was_signed ? 1 : 0);
}

void World::OnDragonBuy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_relic_buy 0x3a1f has no body
  // sc_carlos_relic_buy @0x1368060 reads
  //   u8 status (0 = paid out, 1 = 20000408, anything else = 20000409)
  //   u16 (read and thrown away)
  //   u16 buyLeft   (+0x1ac, via setBuyLeft) -- the frame's own value wins
  //   u32 buyNeedGold (+0x1a8)
  // so the reply must echo the *new* ladder state whether or not it paid out, or
  // the panel's `剩余 N 次` line goes stale until the page is reopened.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kDragonBuyNoGold);
    out->WriteU16(0);
    out->WriteU16(0);
    out->WriteU32(kDragonBuyGold);
    return;
  }
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  Role::DragonState& state = role->DragonToday(today);
  uint8_t status = kDragonBuyOk;
  if (state.bought >= kDragonBuyMax) {
    status = kDragonBuyMaxed;
  } else if (role->gold < static_cast<int64_t>(kDragonBuyGold)) {
    status = kDragonBuyNoGold;
  } else {
    role->gold -= static_cast<int64_t>(kDragonBuyGold);
    ++state.bought;
    // One bought refill is one more challenge today: the panel's badge is
    // `kDragonBattlesPerDay - battles_used`, so the counter has to come back down
    // rather than a separate "bought battles" pool that nothing reads.
    if (state.battles_used > 0) --state.battles_used;
    role->dragon_dirty = true;
    repository_->SaveRole(*role);
    PushCurrency(session);
  }
  const uint32_t buy_left = state.bought >= kDragonBuyMax
                                ? 0
                                : static_cast<uint32_t>(kDragonBuyMax - state.bought);
  out->WriteU8(status);
  out->WriteU16(state.battles_used >= kDragonBattlesPerDay
                    ? 0
                    : static_cast<uint16_t>(kDragonBattlesPerDay - state.battles_used));
  out->WriteU16(static_cast<uint16_t>(buy_left));
  out->WriteU32(kDragonBuyGold);
  std::printf("[world] dragon buy role=%lld status=%u bought=%u/%u battles=%u/%u gold=%lld\n",
              static_cast<long long>(role->id), status, state.bought, kDragonBuyMax,
              state.battles_used, kDragonBattlesPerDay, static_cast<long long>(role->gold));
}

void World::OnDragonOpenBox(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_open_reward_box 0x3a1c carries one u8: the box row index
  // PM_LayerDragonReward::onRewardClick0..2 sends (0-based, 0..2).
  uint8_t index = 0;
  (void)in->ReadU8(&index);
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kDragonBoxBad);
    return;
  }
  const uint32_t today = LocalDay(static_cast<int64_t>(std::time(nullptr)));
  Role::DragonState& state = role->DragonToday(today);
  const auto& boxes = catalog_->dragon_boxes();
  const size_t slots = std::min<size_t>(kDragonBoxSlots, boxes.size());
  const uint8_t bit = index < 8 ? static_cast<uint8_t>(1u << index) : 0;
  const uint32_t price = index < std::size(kDragonBoxGold) ? kDragonBoxGold[index] : 0;
  // sc_carlos_relic_open_reward_box (0x3a1d, parsed by
  // PM_LayerDragonReward::onServerMsgRecv @0x1590408) reads
  //   u8 status (1 = the reward list follows)
  //   u16 n, n x <p_reward>
  // and does nothing at all for any other status, so a refusal only has to be
  // "not 1". The 徽章 row is written as item 20006: that id makes the client pop
  // its 获得详情 window (the `0x4e26` branch), which is the only feedback the box
  // gets on screen.
  if (index >= slots || bit == 0 || (state.box_opened & bit) != 0 ||
      role->gold < static_cast<int64_t>(price)) {
    out->WriteU8(kDragonBoxBad);
    std::printf("[world] dragon box role=%lld index=%u rejected (opened=0x%02x gold=%lld)\n",
                static_cast<long long>(role->id), index, state.box_opened,
                static_cast<long long>(role->gold));
    return;
  }
  const uint32_t quality = boxes[index].quality == 0 ? 1 : boxes[index].quality;
  const uint32_t coin = quality * kDragonBoxGoldPerQuality;
  const uint32_t diamond = quality * kDragonBoxDiamondPerQuality;
  const uint32_t badge = quality * kDragonBoxBadgePerQuality;
  role->gold -= static_cast<int64_t>(price);
  role->gold += static_cast<int64_t>(coin);
  role->diamond += static_cast<int64_t>(diamond);
  role->badge += static_cast<int64_t>(badge);
  state.box_opened = static_cast<uint8_t>(state.box_opened | bit);
  role->dragon_dirty = true;
  repository_->SaveRole(*role);
  out->WriteU8(kDragonBoxOk);
  out->WriteU16(1);  // one p_reward block for the whole box
  WriteRewardInfo(out, coin, 0, 0, diamond, 0, {{kBadgeItemId, badge}});
  PushCurrency(session);
  std::printf("[world] dragon box role=%lld index=%u quality=%u coin=%u diamond=%u "
              "badge=%u opened=0x%02x\n",
              static_cast<long long>(role->id), index, quality, coin, diamond, badge,
              state.box_opened);
}

void World::OnDragonActive(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_active 0x3a1a carries one u32 targID; sc_carlos_relic_active
  // @0x136c020 reads `u8 status` and, only for 1, that u32 plus the same 25-byte
  // island part the attack reply uses. This server has no plane movement, so
  // "active" changes nothing: it just echoes the row the map already has, which
  // is what the client's onActivateClick -> cs -> fight flow expects.
  uint32_t targ_id = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU32(&targ_id)) {
    out->WriteU8(2);
    return;
  }
  Repository::DragonIslandPool* island = DragonIslandAt(targ_id);
  if (island == nullptr) {
    out->WriteU8(2);
    std::printf("[world] dragon active role=%lld target=%u rejected=no_island\n",
                static_cast<long long>(role->id), targ_id);
    return;
  }
  const uint8_t nature = DragonNatureForTargId(targ_id);
  out->WriteU8(1);
  out->WriteU32(targ_id);
  WriteDragonIslandPart(
      out, island->now_hp == 0 ? kDragonIslandStateDead : kDragonIslandStateActive,
      nature, island->max_hp, island->now_hp,
      static_cast<uint16_t>(DragonIslandPosX(targ_id) * 10),
      static_cast<uint16_t>(DragonIslandPosY(targ_id) * 10));
  std::printf("[world] dragon active role=%lld target=%u hp=%llu/%llu\n",
              static_cast<long long>(role->id), targ_id,
              static_cast<unsigned long long>(island->now_hp),
              static_cast<unsigned long long>(island->max_hp));
}

void World::OnDragonMove(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_mov 0x3a14 = one u32 targID from
  // PM_NodeSmallBossPoint/BigBossPoint::onGoClick. sc_carlos_relic_mov 0x3a15 is
  // read by PM_LayerDragonMain::onServerMsgRecv: status 2 shows 50000108
  // (不可前往) and any other value is silent, so a refusal has to be 2.
  uint32_t targ_id = 0;
  if (!in->ReadU32(&targ_id)) targ_id = 0;
  Role* role = RoleOf(session);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  uint8_t status = kDragonMoveRefused;
  uint32_t travel = 0;
  if (role != nullptr) {
    const uint32_t today = LocalDay(static_cast<int64_t>(now));
    Role::DragonState& state = role->DragonToday(today);
    Repository::DragonIslandPool* island = DragonIslandAt(targ_id);
    if (state.sign != 0 && island != nullptr) {
      (void)DragonArriveIfDue(role, now);
      DragonPlaneState& plane = DragonPlane(*role);
      const uint16_t end_x = DragonIslandPosX(targ_id);
      const uint16_t end_y = DragonIslandPosY(targ_id);
      travel = DragonTravelSeconds(plane.x, plane.y, end_x, end_y,
                                   DragonAircraftSpeedFor(*catalog_, *role));
      plane.target = static_cast<uint8_t>(targ_id);
      plane.start_sec = now;
      plane.arrive_at = now + travel;
      status = kDragonMoveOk;
      PushDragonUpdate(*session, *role, targ_id, island,
                       DragonWarEnd(static_cast<int64_t>(now)));
    }
  }
  out->WriteU8(status);
  std::printf("[world] dragon move role=%lld target=%u status=%u travel=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), targ_id, status,
              travel);
}

void World::OnDragonMoveStop(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_mov_stop 0x3a16 (empty) from
  // PM_NodeDragonAirCraft::onStopClick; sc_carlos_relic_mov_stop 0x3a17 is a stub
  // that reads nothing, so the reply is empty and the state change rides 0x3a2f.
  (void)in;
  (void)out;
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const auto it = dragon_planes_.find(role->id);
  if (it != dragon_planes_.end()) {
    DragonPlaneState& plane = it->second;
    if (plane.target != 0 && plane.arrive_at != 0) {
      // Stop where the client sprite currently is instead of snapping back to
      // the flight origin, so a stop matches what the player sees.
      const double end_x = DragonIslandPosX(plane.target);
      const double end_y = DragonIslandPosY(plane.target);
      const uint32_t total = plane.arrive_at > plane.start_sec
                                 ? plane.arrive_at - plane.start_sec
                                 : 0;
      const uint32_t elapsed = now > plane.start_sec ? now - plane.start_sec : 0;
      if (total == 0 || elapsed >= total) {
        plane.x = static_cast<uint16_t>(end_x);
        plane.y = static_cast<uint16_t>(end_y);
      } else {
        plane.x = static_cast<uint16_t>(
            static_cast<double>(plane.x) +
            (end_x - static_cast<double>(plane.x)) *
                (static_cast<double>(elapsed) / static_cast<double>(total)));
        plane.y = static_cast<uint16_t>(
            static_cast<double>(plane.y) +
            (end_y - static_cast<double>(plane.y)) *
                (static_cast<double>(elapsed) / static_cast<double>(total)));
      }
    }
    plane.target = 0;
    plane.arrive_at = 0;
    plane.start_sec = 0;
  }
  PushDragonUpdate(*session, *role, 0, nullptr,
                   DragonWarEnd(static_cast<int64_t>(now)));
  const DragonPlaneState& plane = DragonPlane(*role);
  std::printf("[world] dragon move stop role=%lld at=(%u,%u)\n",
              static_cast<long long>(role->id), plane.x, plane.y);
}

void World::OnDragonTalk(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_talk 0x2b writes one string through SerBuffer::Write, which
  // prepends a u16 byte length. sc_carlos_relic_talk 0x2e carries a single
  // PM_Carlos_Talk row: u32 roleID, string name, string text, u8 ext.
  std::string text;
  if (!in->ReadString(&text)) text.clear();
  if (text.size() > kDragonChatMaxBytes) text.resize(kDragonChatMaxBytes);
  Role* role = RoleOf(session);
  KarosChatLine line;
  if (role != nullptr) {
    line.role_id = static_cast<uint32_t>(role->id);
    line.name = role->name;
  }
  line.text = std::move(text);
  line.ext = 0;
  if (role != nullptr) {
    dragon_chat_.push_back(line);
    while (dragon_chat_.size() > kDragonChatMaxLines) dragon_chat_.pop_front();
  }
  auto write_line = [](SerBuffer* buf, const KarosChatLine& row) {
    buf->WriteU32(row.role_id);
    buf->WriteString(row.name);
    buf->WriteString(row.text);
    buf->WriteU8(row.ext);
  };
  write_line(out, line);
  if (role != nullptr && !line.text.empty()) {
    SerBuffer body;
    write_line(&body, line);
    for (const auto& [other_id, other] : sessions_) {
      if (other_id == session->id || !other.LoggedIn()) continue;
      QueuePush(other_id, kScDragonTalk, body.raw());
    }
  }
  std::printf("[world] dragon talk role=%lld len=%zu rows=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              line.text.size(), dragon_chat_.size());
}

void World::OnDragonGetTalk(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_relic_get_talk 0x2c has no body
  Role* role = RoleOf(session);
  out->WriteU16(static_cast<uint16_t>(dragon_chat_.size()));
  for (const KarosChatLine& line : dragon_chat_) {
    out->WriteU32(line.role_id);
    out->WriteString(line.name);
    out->WriteString(line.text);
    out->WriteU8(line.ext);
  }
  std::printf("[world] dragon get talk role=%lld rows=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              dragon_chat_.size());
}

namespace {

uint16_t KarosAircraftSpeed(const Catalog& catalog, const Role& role);

// PM_Carlos_Player::update @0x140c860, one row of the 飞机 battlefield. Both 0x39e0
// (the other players) and 0x39e5 (my own plane) carry it, so the writer is shared:
//   u32 roleID, u32 serverID, u16 startX/10, u16 startY/10, u16 endX/10,
//   u16 endY/10, u8 fly, u8 type, u8 targetID, u8 blood, u32 rebornSec,
//   string name, u32 startSec, u128 power, u16 level, u16 speed/10,
//   u16 n + n x {u32 key, u32 value}.
// Positions are map units x10 (the reader divides by 10 as an unsigned value, so
// the layout must stay non-negative; see kKarosMineSpots in world.hpp).
void WriteCarlosPlayerPart(SerBuffer* out, const Catalog& catalog, const Role& role,
                          uint16_t start_x, uint16_t start_y, uint16_t end_x,
                          uint16_t end_y, uint8_t target_id, uint32_t start_sec) {
  out->WriteU16(static_cast<uint16_t>(start_x * 10));
  out->WriteU16(static_cast<uint16_t>(start_y * 10));
  out->WriteU16(static_cast<uint16_t>(end_x * 10));
  out->WriteU16(static_cast<uint16_t>(end_y * 10));
  // The aircraft template id, not a flight flag (see kKarosAircraftId).
  const MegaAircraftProto* craft =
      catalog.FindMegaAircraft(role.karos.plane_level);
  out->WriteU8(craft == nullptr ? kKarosAircraftId
                                : static_cast<uint8_t>(craft->id));
  out->WriteU8(kKarosPlayerTypeAttacker);
  out->WriteU8(target_id);
  out->WriteU8(kKarosPlaneBlood);
  out->WriteU32(0);  // rebornSec
  out->WriteString(role.name);
  out->WriteU32(start_sec);
  out->WriteU64(0);  // power, high half
  out->WriteU64(FightPowerOf(catalog, role));
  out->WriteU16(role.level);
  out->WriteU16(static_cast<uint16_t>(KarosAircraftSpeed(catalog, role) * 10));
  out->WriteU16(0);  // attribute table (the u8-keyed map is only ever cleared)
}

// The full row is the key pair plus the part above; sc_carlos_self 0x39e5 and the
// players list of sc_carlos_update 0x39ec differ only in that prefix.
void WriteCarlosPlayerRow(SerBuffer* out, const Catalog& catalog, const Role& role,
                          uint16_t start_x, uint16_t start_y, uint16_t end_x,
                          uint16_t end_y, uint8_t target_id, uint32_t start_sec) {
  out->WriteU32(static_cast<uint32_t>(role.id));
  out->WriteU32(1);  // serverID, the same zone id the rest of the server reports
  WriteCarlosPlayerPart(out, catalog, role, start_x, start_y, end_x, end_y, target_id,
                        start_sec);
}

// PM_Carlos_Mine::update @0x140dc28, 27 bytes: u8 targID, u8 owner, u8 attackerNum,
// u8 defenderNum, u32 gas, u32 nowGas, u32 aGas, u32 dGas, u32 ownSec,
// u16 posX/10, u16 posY/10. owner 1 = 已占领 and ownSec is the deadline that
// PM_NodeResoucePoint::whenTickOver counts down.
// PM_Carlos_Mine::updatePart @0x14108xxx: the same 26 bytes as the row below
// without its leading targID. `mine` marks the point as ours, `a_gas` is the
// attacker's collected resource (what the HUD's 资源 bar sums).
void WriteCarlosMinePart(SerBuffer* out, bool mine, uint32_t a_gas,
                         uint32_t own_sec) {
  out->WriteU8(mine ? kKarosOwnerMine : kKarosOwnerFree);
  out->WriteU8(mine ? 1 : 0);  // attackerNum: my plane sits on my own mine
  out->WriteU8(1);             // defenderNum: every mine keeps its NPC guard
  out->WriteU32(kKarosMineGas);
  out->WriteU32(0);  // nowGas
  out->WriteU32(a_gas);
  out->WriteU32(0);  // dGas
  out->WriteU32(mine ? own_sec : 0);
  out->WriteU16(0);  // posX, already known to the client
  out->WriteU16(0);  // posY
}

void WriteCarlosMineRow(SerBuffer* out, const KarosMineSpot& spot, bool mine,
                        uint32_t a_gas, uint32_t own_sec) {
  out->WriteU8(spot.targ_id);
  out->WriteU8(mine ? kKarosOwnerMine : kKarosOwnerFree);
  out->WriteU8(mine ? 1 : 0);  // attackerNum: my plane sits on my own mine
  out->WriteU8(1);             // defenderNum: every mine keeps its NPC guard
  out->WriteU32(kKarosMineGas);
  out->WriteU32(0);  // nowGas
  out->WriteU32(a_gas);
  out->WriteU32(0);  // dGas
  out->WriteU32(mine ? own_sec : 0);
  out->WriteU16(static_cast<uint16_t>(spot.x * 10));
  out->WriteU16(static_cast<uint16_t>(spot.y * 10));
}

// The mine map is a compile-time table (see kKarosMineSpots in world.hpp).
const KarosMineSpot* FindKarosSpot(uint8_t targ_id) {
  for (const KarosMineSpot& spot : kKarosMineSpots) {
    if (spot.targ_id == targ_id) return &spot;
  }
  return nullptr;
}

// The current aircraft template's speed, falling back to the 滑翔机 when the
// table is unavailable (e.g. a partial decode tree in a unit test).
uint16_t KarosAircraftSpeed(const Catalog& catalog, const Role& role) {
  if (const MegaAircraftProto* craft =
          catalog.FindMegaAircraft(role.karos.plane_level);
      craft != nullptr && craft->speed != 0) {
    return craft->speed;
  }
  return kKarosPlaneSpeed;
}

// Seconds of flight between two map points at the current aircraft's speed,
// floored so a hop between neighbouring mines still animates.
uint32_t KarosTravelSeconds(uint16_t from_x, uint16_t from_y, uint16_t to_x,
                            uint16_t to_y, uint16_t speed) {
  const double dx = static_cast<double>(to_x) - static_cast<double>(from_x);
  const double dy = static_cast<double>(to_y) - static_cast<double>(from_y);
  const double seconds = std::sqrt(dx * dx + dy * dy) /
                         static_cast<double>(speed == 0 ? kKarosPlaneSpeed : speed);
  const uint32_t rounded = static_cast<uint32_t>(std::ceil(seconds));
  return std::max(kKarosTravelMinSeconds, rounded);
}

// One resolved skill row of sc_carlos_self 0x39e5 / sc_carlos_use_plane_skill
// 0x3a09. Ownership is derived from the Type-105 unlock items in xml/item
// (23101..23415: level digit * 100 + family suffix); the highest unlocked
// level of each family wins, families are kept in suffix order and at most
// four slots are exposed because PM_LayerKarosMain creates four buttons.
struct KarosSkillRow {
  uint8_t pos = 0;
  uint16_t skill_id = 0;
  uint32_t use_time = 0;
  uint16_t cd = 0;
};

std::vector<KarosSkillRow> KarosSkillRows(const Catalog& catalog, Role& role,
                                          uint32_t now) {
  std::array<uint8_t, 16> best_level{};
  for (const ItemStack& item : role.items) {
    if (item.count == 0 || item.item_id < kKarosSkillItemMin ||
        item.item_id > kKarosSkillItemMax) {
      continue;
    }
    const uint32_t level = (item.item_id / 100) % 10;
    const uint32_t family = item.item_id % 100;
    if (level < 1 || level > 4 || family < 1 || family > 15) continue;
    if (level > best_level[family]) {
      best_level[family] = static_cast<uint8_t>(level);
    }
  }
  auto& cooldowns = role.karos.plane_skill_cd;
  std::vector<KarosSkillRow> rows;
  for (uint32_t family = 1; family <= 15; ++family) {
    if (best_level[family] == 0) continue;
    const uint16_t skill_id =
        static_cast<uint16_t>(best_level[family] * 1000 + family);
    const AirplaneSkillProto* skill = catalog.FindAirplaneSkill(skill_id);
    if (skill == nullptr) continue;
    if (rows.size() >= kKarosMaxSkillSlots) break;
    const uint8_t pos = static_cast<uint8_t>(rows.size() + 1);
    uint32_t use_time = 0;
    const auto it = cooldowns.find(skill_id);
    if (it != cooldowns.end()) {
      use_time = it->second;
      if (use_time <= now) {
        cooldowns.erase(it);
        role.karos_dirty = true;
        use_time = 0;
      }
    }
    rows.push_back(KarosSkillRow{pos, skill_id, use_time, skill->skill_cd});
  }
  return rows;
}

// Resource this role has collected from `targ_id`, in the same units as
// kKarosWinNeedRes: only the mine we stand on fills, at kKarosGasPerSecond.
uint32_t KarosCollected(const KarosPlaneState& plane, uint8_t targ_id,
                        uint32_t now) {
  if (plane.at_mine == 0 || plane.at_mine != targ_id || plane.arrived_at == 0) {
    return 0;
  }
  const uint32_t elapsed = now > plane.arrived_at ? now - plane.arrived_at : 0;
  return std::min(kKarosMineGas, elapsed * kKarosGasPerSecond);
}

// End of the current local quarter, matching OnKarosRankList's YYYY/Q header.
// 0x3a05 stores this into PM_KarosManager+0x20c for the season countdown.
uint32_t KarosSeasonEndUnix(std::time_t now_sec) {
  std::tm local{};
  localtime_r(&now_sec, &local);
  std::tm end = local;
  end.tm_mon = (local.tm_mon / 3 + 1) * 3;  // Jan..Mar -> April, etc.
  end.tm_mday = 1;
  end.tm_hour = 0;
  end.tm_min = 0;
  end.tm_sec = 0;
  end.tm_isdst = -1;
  std::time_t end_sec = std::mktime(&end);
  if (end_sec <= now_sec) end_sec = now_sec + 86400;
  return static_cast<uint32_t>(end_sec);
}

}  // namespace

KarosPlaneState& World::KarosPlane(const Role& role) {
  auto it = karos_planes_.find(role.id);
  if (it == karos_planes_.end()) {
    it = karos_planes_.emplace(role.id, KarosPlaneState{}).first;
  }
  return it->second;
}

void World::PushKarosSelf(SessionState* session) {
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  const KarosPlaneState& plane = KarosPlane(*role);
  const KarosMineSpot* spot = FindKarosSpot(plane.target);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const std::vector<KarosSkillRow> skills = KarosSkillRows(*catalog_, *role, now);
  if (role->karos_dirty) repository_->SaveRole(*role);
  // The flight is start -> end over distance / speed counted from startSec
  // (PM_NodeKarosAirCraft::ticktime), so a landed plane sends start == end and the
  // node's own tick fires cs_carlos_mine_detail at once.
  SerBuffer body;
  WriteCarlosPlayerRow(&body, *catalog_, *role, plane.x, plane.y,
                       spot == nullptr ? plane.x : spot->x,
                       spot == nullptr ? plane.y : spot->y, plane.target, now);
  body.WriteU16(static_cast<uint16_t>(skills.size()));
  for (const KarosSkillRow& skill : skills) {
    body.WriteU8(skill.pos);
    body.WriteU16(skill.skill_id);
    body.WriteU32(skill.use_time);
    body.WriteU16(skill.cd);
  }
  QueuePush(session->id, kScKarosSelf, body.raw());
}

// sc_carlos_update 0x39ec clears both of PM_KarosManager's row arrays
// (CCArray::removeAllObjects on +0x128 players and +0x130 mines) before it re-adds
// what the frame carries, so a partial body does not patch one row - it deletes the
// rest of the map's state. Every 0x39ec this server sends therefore repeats the
// whole board: my plane plus all five mines.
std::vector<uint8_t> World::KarosUpdateBody(Role& role, uint32_t now) {
  const KarosPlaneState& plane = KarosPlane(role);
  const KarosMineSpot* spot = FindKarosSpot(plane.target);
  Role::KarosState& state = role.KarosToday(LocalDay(static_cast<int64_t>(now)));
  SerBuffer body;
  body.WriteU16(1);  // players: me, so the layer calls upDatePlane()
  body.WriteU32(static_cast<uint32_t>(role.id));
  body.WriteU32(1);
  WriteCarlosPlayerPart(&body, *catalog_, role, plane.x, plane.y,
                        spot == nullptr ? plane.x : spot->x,
                        spot == nullptr ? plane.y : spot->y, plane.target, now);
  body.WriteU16(static_cast<uint16_t>(kKarosMineSpots.size()));
  for (const KarosMineSpot& mine : kKarosMineSpots) {
    const bool ours = state.mine != 0 && state.mine == mine.targ_id;
    const uint32_t gas = ours && plane.at_mine == mine.targ_id
                             ? KarosCollected(plane, mine.targ_id, now)
                             : 0;
    body.WriteU8(mine.targ_id);
    WriteCarlosMinePart(&body, ours, gas, ours ? state.mine_until : 0);
  }
  return body.raw();
}

void World::PushKarosUpdate(SessionState* session) {
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  QueuePush(session->id, kScKarosUpdate, KarosUpdateBody(*role, now));
}

void World::PushKarosCollectionTick() {
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  // Frames are built under mutex_ and written outside it: a write can block on a
  // full socket, and the tick loop must not hold the world lock while it does.
  std::vector<std::pair<TimedPushWriter, std::vector<uint8_t>>> outgoing;
  {
    std::lock_guard<std::mutex> guard(mutex_);
    for (auto& [session_id, session] : sessions_) {
      const auto writer_it = timed_pushes_.find(session_id);
      if (writer_it == timed_pushes_.end() || !writer_it->second) continue;
      Role* role = RoleOf(&session);
      if (role == nullptr) continue;
      // Do not create plane state here: a role that never entered the war map has
      // nothing to announce, and KarosPlane() would give it a session entry.
      const auto plane_it = karos_planes_.find(role->id);
      if (plane_it == karos_planes_.end()) continue;
      KarosPlaneState& plane = plane_it->second;
      // A hop the client never closed lands here. The only arrival signal the client
      // sends is PM_NodeKarosAirCraft::ticktime -> cs_carlos_mine_detail 0x39e2, and
      // that node stops ticking once the war layer is torn down (or the packet is
      // lost), which used to leave the plane circling a mine it had already reached.
      // The server knows when the hop was due, so it finishes it itself.
      if (plane.at_mine == 0 && plane.arrive_at != 0 && now >= plane.arrive_at) {
        (void)KarosArriveIfDue(role, now);
      }
      if (plane.at_mine == 0) continue;
      const uint8_t mine_id = plane.at_mine;
      Role::KarosState& state = role->KarosToday(LocalDay(static_cast<int64_t>(now)));
      // The 60 s window is what makes a capture real. Once it is over (or the day
      // rolled over, or an attack took the mine) the plane no longer holds it, so
      // the row goes back to free whether or not the client ever asks again.
      const bool expired = state.mine != mine_id || state.mine_until <= now;
      if (expired) {
        plane.at_mine = 0;
        plane.arrived_at = 0;
        if (state.mine == mine_id) {
          state.mine = 0;
          state.mine_until = 0;
          role->karos_dirty = true;
        }
      } else if (KarosCollected(plane, mine_id, now) >= kKarosMineGas) {
        continue;  // full: the rows stopped changing
      }
      const uint32_t gas = expired ? 0 : KarosCollected(plane, mine_id, now);
      // The tick runs every second, so only every tenth second (and each expiry) gets
      // a line - a line per second would bury everything else in the log.
      if (expired || gas % (kKarosGasPerSecond * 10) == 0) {
        std::printf("[world] karos collect push role=%lld mine=%u gas=%u expired=%d\n",
                    static_cast<long long>(role->id), mine_id, gas, expired ? 1 : 0);
      }
      outgoing.emplace_back(writer_it->second, KarosUpdateBody(*role, now));
    }
  }
  for (auto& [writer, payload] : outgoing) {
    Frame frame;
    frame.cmd = kScKarosUpdate;
    frame.payload = std::move(payload);
    // A dead socket makes the writer return false; it keeps returning false, and
    // CloseSession drops the entry when the IO thread notices the peer is gone.
    (void)writer(EncodeResponseFrame(frame));
  }
}

void World::OnKarosWarBaseInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_war_base_info 0x39df has no body.
  // This is the frame that opens the plane war: PM_KarosManager::sc_carlos_war_base_info
  // sets isInWar when status is 1 and schedules PM_KarosManager::toShowTip, which
  // creates PM_LayerKarosOpen 0.5 s later; that layer asks 0x39e4 and creates
  // PM_LayerKarosMain on 0x39e5. The client also sends 0x39df from
  // TK_SceneLoading::initDataOnFrame, so status must stay 0 unless the role is
  // actually signed up - otherwise every scene load would reopen the overlay.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(0);
    return;  // not logged in: an empty status byte is enough for the probe
  }
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  Role::KarosState& live = role->KarosToday(LocalDay(static_cast<int64_t>(now)));
  if (live.mine != 0 && live.mine_until <= now) {
    // An expired capture is no longer ours: clearing it here keeps the map's
    // owner byte and the attack gate in step with the clock.
    live.mine = 0;
    live.mine_until = 0;
    role->karos_dirty = true;
  }
  const Role::KarosState& state = live;
  const bool in_war = state.sign != 0;
  out->WriteU8(in_war ? 1 : 0);
  out->WriteU32(in_war ? now + kKarosWarSeconds : 0);
  out->WriteU16(static_cast<uint16_t>(kKarosAttackerPosX * 10));
  out->WriteU16(static_cast<uint16_t>(kKarosAttackerPosY * 10));
  out->WriteU16(static_cast<uint16_t>(kKarosDefenderPosX * 10));
  out->WriteU16(static_cast<uint16_t>(kKarosDefenderPosY * 10));
  const KarosPlaneState& plane = KarosPlane(*role);
  out->WriteU16(static_cast<uint16_t>(kKarosMineSpots.size()));
  for (const KarosMineSpot& spot : kKarosMineSpots) {
    const bool mine = state.mine != 0 && state.mine == spot.targ_id;
    WriteCarlosMineRow(out, spot, mine, KarosCollected(plane, spot.targ_id, now),
                       mine ? state.mine_until : 0);
  }
  // The players list is not "everyone else": PM_LayerKarosMain::init walks the
  // manager's player map (+0xa0, filled from here) and creates one
  // PM_NodeKarosAirCraft per row, then looks my own key up in that map to mark the
  // node as ours. Sending zero players therefore hides my plane from the map - the
  // mines still render (they are their own list) but nothing flies. So the war map
  // reports exactly one craft: mine, at the position it currently holds.
  out->WriteU16(1);
  const KarosMineSpot* heading = FindKarosSpot(plane.target);
  WriteCarlosPlayerRow(out, *catalog_, *role, plane.x, plane.y,
                       heading == nullptr ? plane.x : heading->x,
                       heading == nullptr ? plane.y : heading->y, plane.target, now);
  // No bomb: the war map is a one-plane session, and every mine's guard is an NPC
  // the attack command resolves server-side.
  out->WriteU16(0);
  std::printf("[world] karos war role=%lld inWar=%d end=%u mines=%zu mine=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), in_war ? 1 : 0,
              in_war ? now + kKarosWarSeconds : 0, kKarosMineSpots.size(), state.mine);
}

void World::OnKarosSelf(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_self 0x39e4 has no body.
  // sc_carlos_self @0x140b8ac: one PM_Carlos_Player row (the caller's plane) then
  // u16 n + n x PM_Carlos_BaseSkill (u8 pos, u16 id, u32 useTime, u16 cd). The
  // layer is created from this reply, so `getMyPlayer()` must stop being null
  // here - without the row the war layer would dereference it on entry.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU32(0);
    out->WriteU32(0);
    for (int i = 0; i < 4; ++i) out->WriteU16(0);
    for (int i = 0; i < 4; ++i) out->WriteU8(0);
    out->WriteU32(0);
    out->WriteString("");
    out->WriteU32(0);
    out->WriteU64(0);
    out->WriteU64(0);
    out->WriteU16(0);
    out->WriteU16(0);
    out->WriteU16(0);
    out->WriteU16(0);
    return;
  }
  KarosPlaneState& plane = KarosPlane(*role);
  const KarosMineSpot* spot = FindKarosSpot(plane.target);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  WriteCarlosPlayerRow(out, *catalog_, *role, plane.x, plane.y,
                       spot == nullptr ? plane.x : spot->x,
                       spot == nullptr ? plane.y : spot->y, plane.target, now);
  const std::vector<KarosSkillRow> skills = KarosSkillRows(*catalog_, *role, now);
  if (role->karos_dirty) repository_->SaveRole(*role);
  out->WriteU16(static_cast<uint16_t>(skills.size()));
  for (const KarosSkillRow& skill : skills) {
    out->WriteU8(skill.pos);
    out->WriteU16(skill.skill_id);
    out->WriteU32(skill.use_time);
    out->WriteU16(skill.cd);
  }
  std::printf("[world] karos self role=%lld name=%s level=%u plane=%u skills=%zu\n",
              static_cast<long long>(role->id), role->name.c_str(), role->level,
              role->karos.plane_level, skills.size());
}

void World::OnKarosPlaneUplevel(SessionState* session, SerBuffer* in,
                                SerBuffer* out) {
  (void)in;  // cs_carlos_plane_uplevel 0x39d3 has no body.
  // PM_LayerPlaneUpdate::onServerMsgRecv @0x01861958: 0x39d4 reads one u8;
  // status 0 plays the rank animation and advances its local planeLevel to
  // getNextID(), nonzero prints text 20000393 + status. The upgrade cost is the
  // current template's <updateneed> list; 20007 is 金币 and 20008 is 钻石.
  Role* role = RoleOf(session);
  uint8_t status = kKarosUplevelNoNext;
  uint16_t next_id = 0;
  if (role != nullptr) {
    const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
    Role::KarosState& state =
        role->KarosToday(LocalDay(static_cast<int64_t>(now)));
    const MegaAircraftProto* current =
        catalog_->FindMegaAircraft(state.plane_level);
    const MegaAircraftProto* next =
        current == nullptr ? nullptr : catalog_->FindMegaAircraft(current->next_id);
    if (current != nullptr && next != nullptr) {
      bool affordable = true;
      for (const MegaAircraftCostProto& cost : current->need) {
        if (cost.item_id == 20007) {
          if (role->gold < static_cast<int64_t>(cost.num)) affordable = false;
        } else if (cost.item_id == 20008) {
          if (role->diamond < static_cast<int64_t>(cost.num)) affordable = false;
        } else {
          const ItemStack* stack = role->FindItem(cost.item_id);
          if (stack == nullptr || stack->count < cost.num) affordable = false;
        }
      }
      if (!affordable) {
        status = kKarosUplevelNoRes;
      } else {
        for (const MegaAircraftCostProto& cost : current->need) {
          if (cost.item_id == 20007) {
            role->gold -= static_cast<int64_t>(cost.num);
          } else if (cost.item_id == 20008) {
            role->diamond -= static_cast<int64_t>(cost.num);
          } else {
            role->ConsumeItem(cost.item_id, cost.num);
          }
        }
        state.plane_level = next->id;
        next_id = next->id;
        role->karos_dirty = true;
        repository_->SaveRole(*role);
        status = kKarosUplevelOk;
        PushCurrency(session);
      }
    }
  }
  out->WriteU8(status);
  if (role != nullptr) {
    std::printf("[world] karos plane uplevel role=%lld status=%u plane=%u "
                "next=%u gold=%lld diamond=%lld\n",
                static_cast<long long>(role->id), status,
                role->karos.plane_level, next_id,
                static_cast<long long>(role->gold),
                static_cast<long long>(role->diamond));
  } else {
    std::printf("[world] karos plane uplevel role=0 status=%u\n", status);
  }
}

void World::OnKarosUsePlaneSkill(SessionState* session, SerBuffer* in,
                                 SerBuffer* out) {
  // cs_carlos_use_plane_skill 0x3a08 = u8 skillPos, u32 arg1, u32 arg2
  // (PM_NodePlaneSkillButton::ccTouchEnded emits the two u32 values swapped;
  // neither is needed for this server's cooldown model).
  // sc_carlos_use_plane_skill 0x3a09 @0x0140998c reads u8 status; only
  // status 0 is followed by u8 skillPos + u32 useTime, which updates the
  // manager's PM_Carlos_BaseSkill map. Nonzero selects its 20000605.. texts.
  uint8_t pos = 0;
  uint32_t arg1 = 0;
  uint32_t arg2 = 0;
  (void)in->ReadU8(&pos);
  (void)in->ReadU32(&arg1);
  (void)in->ReadU32(&arg2);
  Role* role = RoleOf(session);
  uint8_t status = kKarosSkillNotSigned;
  uint32_t use_time = 0;
  if (role != nullptr) {
    const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
    Role::KarosState& state =
        role->KarosToday(LocalDay(static_cast<int64_t>(now)));
    if (state.sign != 0) {
      const std::vector<KarosSkillRow> rows =
          KarosSkillRows(*catalog_, *role, now);
      if (role->karos_dirty) repository_->SaveRole(*role);
      const KarosSkillRow* row = nullptr;
      for (const KarosSkillRow& candidate : rows) {
        if (candidate.pos == pos) {
          row = &candidate;
          break;
        }
      }
      const AirplaneSkillProto* skill =
          row == nullptr ? nullptr : catalog_->FindAirplaneSkill(row->skill_id);
      if (row == nullptr || skill == nullptr) {
        status = kKarosSkillInvalid;
      } else if (skill->passive || skill->skill_cd == 0) {
        status = kKarosSkillPassive;
      } else if (row->use_time > now) {
        status = kKarosSkillCooldown;
      } else {
        use_time = now + skill->skill_cd;
        role->karos.plane_skill_cd[row->skill_id] = use_time;
        role->karos_dirty = true;
        repository_->SaveRole(*role);
        status = kKarosSkillOk;
      }
    }
  }
  out->WriteU8(status);
  if (status == kKarosSkillOk) {
    out->WriteU8(pos);
    out->WriteU32(use_time);
  }
  std::printf("[world] karos use plane skill role=%lld pos=%u args=%u/%u "
              "status=%u useTime=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), pos, arg1,
              arg2, status, use_time);
}

void World::OnKarosBuy(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_buy 0x39d5 has no body.
  // sc_carlos_buy @0x140eb24 reads u8 status + u16 curBuyTimes + u16 buyLeft in
  // that order; status 0 also bumps canBattleTime (+0x240) by one, which is why a
  // purchase has to extend the daily cap as well as charge the ladder.
  Role* role = RoleOf(session);
  Role::KarosState empty;
  Role::KarosState& state =
      role == nullptr
          ? empty
          : role->KarosToday(LocalDay(static_cast<int64_t>(std::time(nullptr))));
  uint8_t status = kKarosBuyStatusOk;
  uint32_t price = 0;
  if (role == nullptr) {
    status = kKarosBuyNoDiamond;
  } else if (state.bought >= kKarosBuyMax) {
    status = kKarosBuyFull;
  } else {
    price = kKarosBuyPrices[std::min<size_t>(state.bought, kKarosBuyPrices.size() - 1)];
    if (role->diamond < static_cast<int64_t>(price)) {
      status = kKarosBuyNoDiamond;
    } else {
      role->diamond -= static_cast<int64_t>(price);
      ++state.bought;
      role->karos_dirty = true;
      repository_->SaveRole(*role);
      PushCurrency(session);
    }
  }
  out->WriteU8(status);
  out->WriteU16(state.bought);
  out->WriteU16(state.bought >= kKarosBuyMax
                    ? 0
                    : static_cast<uint16_t>(kKarosBuyMax - state.bought));
  std::printf("[world] karos buy role=%lld status=%u price=%u bought=%u/%u "
              "battles=%u diamond=%lld\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), status, price,
              state.bought, kKarosBuyMax,
              role == nullptr ? 0 : KarosBattlesLeft(role->karos),
              static_cast<long long>(role == nullptr ? 0 : role->diamond));
}

void World::OnKarosMove(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_mov 0x39e6 = one u8 mine id from PM_NodeResoucePoint::onGoClick (the
  // 「前往」 button). The reply sc_carlos_move 0x39e7 is one byte: 3 shows 20000604
  // (不可前往) and anything else is silent - the layer's own case only flips
  // setWillNeedShow(1) on my craft, so a refusal here is what tells the player.
  Role* role = RoleOf(session);
  uint8_t mine_id = 0;
  (void)in->ReadU8(&mine_id);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  Role::KarosState empty;
  Role::KarosState& state =
      role == nullptr
          ? empty
          : role->KarosToday(LocalDay(static_cast<int64_t>(now)));
  const KarosMineSpot* spot = FindKarosSpot(mine_id);
  uint8_t status = kKarosMoveRefused;
  if (role != nullptr && state.sign != 0 && spot != nullptr) {
    KarosPlaneState& plane = KarosPlane(*role);
    if (plane.at_mine != 0 && plane.at_mine != mine_id) {
      // Leaving a mine stops the collection; the capture expires on its own.
      plane.at_mine = 0;
      plane.arrived_at = 0;
    }
    plane.target = mine_id;
    plane.arrive_at =
        now + KarosTravelSeconds(plane.x, plane.y, spot->x, spot->y,
                                 KarosAircraftSpeed(*catalog_, *role));
    status = kKarosMoveOk;
    PushKarosSelf(session);
    PushKarosUpdate(session);
  }
  out->WriteU8(status);
  std::printf("[world] karos move role=%lld mine=%u status=%u travel=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), mine_id, status,
              status == kKarosMoveOk
                  ? karos_planes_[role->id].arrive_at - now
                  : 0);
}

void World::OnKarosMoveStop(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_mov_stop 0x39f1 (empty) from PM_NodeKarosAirCraft::onStopClick; the
  // client's sc_carlos_move_stop 0x39f2 is a stub that reads nothing, so the reply
  // is empty and the state change rides the usual pair of pushes.
  (void)in;
  (void)out;
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  KarosPlaneState& plane = KarosPlane(*role);
  plane.target = 0;
  plane.arrive_at = 0;
  plane.at_mine = 0;
  plane.arrived_at = 0;
  PushKarosSelf(session);
  PushKarosUpdate(session);
  std::printf("[world] karos move stop role=%lld at=(%u,%u)\n",
              static_cast<long long>(role->id), plane.x, plane.y);
}

bool World::KarosArriveIfDue(Role* role, uint32_t now) {
  if (role == nullptr) return false;
  KarosPlaneState& plane = KarosPlane(*role);
  const KarosMineSpot* spot = FindKarosSpot(plane.target);
  if (spot == nullptr || plane.arrive_at == 0 || now < plane.arrive_at) return false;
  // The flight is over: snap onto the mine, start collecting and re-arm the 60 s
  // capture. `mine_until` is the only part of this that is persisted.
  plane.x = spot->x;
  plane.y = spot->y;
  plane.at_mine = spot->targ_id;
  plane.arrived_at = now;
  plane.arrive_at = 0;
  Role::KarosState& state = role->KarosToday(LocalDay(static_cast<int64_t>(now)));
  state.mine = spot->targ_id;
  state.mine_until = now + kKarosMineOwnSeconds;
  role->karos_dirty = true;
  repository_->SaveRole(*role);
  std::printf("[world] karos arrive role=%lld mine=%u at=(%u,%u)\n",
              static_cast<long long>(role->id), spot->targ_id, spot->x, spot->y);
  return true;
}

void World::OnKarosMineDetail(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_mine_detail 0x39e2 = one u8 mine id. PM_NodeKarosAirCraft::ticktime
  // sends it when a flight animation ends (once per mine, gated by the mine's
  // lastLook byte), so this is the frame that finalises an arrival; the 抢夺 panel's
  // 0x39ea poll does the same through KarosArriveIfDue. The reply builds
  // PM_LayerKarosRab, so its body has to be the full row plus both player lists.
  uint8_t mine_id = 0;
  (void)in->ReadU8(&mine_id);
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  (void)KarosArriveIfDue(role, now);
  Role::KarosState& state = role->KarosToday(LocalDay(static_cast<int64_t>(now)));
  const KarosPlaneState& plane = KarosPlane(*role);
  const KarosMineSpot* spot = FindKarosSpot(mine_id);
  if (spot == nullptr) {
    // An id outside the five templates has no node to fill; the panel is not opened.
    std::printf("[world] karos mine detail role=%lld mine=%u unknown\n",
                static_cast<long long>(role->id), mine_id);
    return;
  }
  const bool mine = state.mine == mine_id;
  out->WriteU8(mine_id);
  WriteCarlosMinePart(out, mine, KarosCollected(plane, mine_id, now),
                      mine ? state.mine_until : 0);
  out->WriteU8(0);   // read by the client and never used
  // The two player lists drive the panel's 进攻/防守 columns; this server has no
  // second plane, so they stay empty and the panel shows the mine alone.
  out->WriteU16(0);
  out->WriteU16(0);
  std::printf("[world] karos mine detail role=%lld mine=%u mine=%d gas=%u\n",
              static_cast<long long>(role->id), mine_id, mine ? 1 : 0,
              KarosCollected(plane, mine_id, now));
}

void World::OnKarosOwnMine(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_ownMine 0x39ea = one u8 mine id, sent by PM_LayerKarosRab::onRabClick
  // as a *refresh poll* (it rate-limits itself to one per 3 s). The reply
  // PM_KarosManager::sc_carlos_ownMine @0x140bb10 reads nothing and returns 1, so the
  // frame is a poll: it re-arms the capture, and it also lands the plane if the
  // flight is due (the client's own arrival signal is cs_carlos_mine_detail 0x39e2,
  // which both this and the 抢夺 panel's poll share through KarosArriveIfDue).
  uint8_t mine_id = 0;
  (void)in->ReadU8(&mine_id);
  (void)out;
  Role* role = RoleOf(session);
  if (role == nullptr) return;
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  Role::KarosState& state = role->KarosToday(LocalDay(static_cast<int64_t>(now)));
  KarosPlaneState& plane = KarosPlane(*role);
  const bool arrived = KarosArriveIfDue(role, now);
  if (!arrived && plane.at_mine == mine_id && state.mine == mine_id) {
    // Still standing on it: keep the capture alive while the poll keeps coming.
    const uint32_t until = now + kKarosMineOwnSeconds;
    if (state.mine_until < until) {
      state.mine_until = until;
      role->karos_dirty = true;
      repository_->SaveRole(*role);
    }
  }
  PushKarosSelf(session);
  PushKarosUpdate(session);
  std::printf("[world] karos own mine role=%lld mine=%u arrived=%d at=(%u,%u) "
              "gas=%u\n",
              static_cast<long long>(role->id), mine_id, arrived ? 1 : 0, plane.x,
              plane.y, KarosCollected(plane, mine_id, now));
}

void World::OnKarosRankList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_rank_list 0x3a01 = one u8 season. The sign-up page's 排行榜 button
  // (PM_LayerKarosSign::onRankClick) asks for season 1; the panel's two tabs ask
  // for 1 (本赛季) and 2 (上赛季). Only the current season is tracked: `karos` keeps
  // one row per role, so season 2 answers status 1 with an empty board and the
  // caller's own zero row - the panel then shows its empty state instead of
  // stale numbers. The last row of every frame is always the caller.
  uint8_t season = kKarosRankSeasonNow;
  (void)in->ReadU8(&season);
  Role* role = RoleOf(session);
  // The two u32 after the season echo are the panel header's "YYYY年第N赛季" (the
  // CCB's own placeholder is 2015年第1赛季; the client formats the pair itself).
  // This server has no plane-season table, so the season is the local quarter and
  // the year is the local year - both are only cosmetic.
  const std::time_t now_sec = std::time(nullptr);
  std::tm local{};
  localtime_r(&now_sec, &local);
  const uint32_t season_year = static_cast<uint32_t>(local.tm_year + 1900);
  const uint32_t season_number = static_cast<uint32_t>(local.tm_mon / 3 + 1);
  std::vector<Repository::KarosRankRow> board;
  if (season == kKarosRankSeasonNow) board = repository_->LoadKarosRankBoard();
  size_t self_index = board.size();
  if (role != nullptr) {
    for (size_t i = 0; i < board.size(); ++i) {
      if (board[i].role_id == role->id) {
        self_index = i;
        break;
      }
    }
  }
  out->WriteU8(kKarosRankStatusOk);
  out->WriteU8(season);
  out->WriteU32(season_year);
  out->WriteU32(season_number);
  out->WriteU16(static_cast<uint16_t>(board.size()));
  for (size_t i = 0; i < board.size(); ++i) {
    WriteKarosRankRow(static_cast<uint32_t>(board[i].role_id), board[i].name,
                      board[i].level, board[i].damage,
                      static_cast<uint32_t>(i + 1), out);
  }
  const uint32_t self_rank = self_index < board.size()
                                 ? static_cast<uint32_t>(self_index + 1)
                                 : 0;
  // 上赛季 has no stored rows, so its self row must be zero too; echoing today's
  // damage there would show a score with rank 0 and look like a bug.
  uint32_t self_score = 0;
  if (role != nullptr && season == kKarosRankSeasonNow) {
    self_score = self_index < board.size() ? board[self_index].damage
                                           : role->karos.damage;
  }
  WriteKarosRankRow(static_cast<uint32_t>(role == nullptr ? 0 : role->id),
                    role == nullptr ? std::string() : role->name,
                    role == nullptr ? 1 : role->level, self_score, self_rank, out);
  std::printf("[world] karos rank role=%lld season=%u rows=%zu self_rank=%u "
              "self_score=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), season,
              board.size(), self_rank, self_score);
}

void World::OnKarosRoleDtl(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_role_dtl 0x39ed = {u32 roleID, u32 serverID} from
  // PM_NodeKarosAirCraft::onLookClick. sc_carlos_role_dtl 0x39ee is four
  // sections: fairies (PM_Carlos_Fairy 17B), replays (PM_Carlos_Replay_Dtl),
  // a u16 value, and a u16 list capped at 4 entries. This server has neither a
  // fairy roster nor a plane replay store yet; four empty counts are a complete
  // frame and PM_LayerKarosPlayerReport opens with its empty-state views.
  uint32_t role_id = 0;
  uint32_t server_id = 0;
  (void)in->ReadU32(&role_id);
  (void)in->ReadU32(&server_id);
  Role* role = RoleOf(session);
  out->WriteU16(0);  // fairies
  out->WriteU16(0);  // replay rows
  out->WriteU16(0);  // header value
  out->WriteU16(0);  // u16 list
  std::printf("[world] karos role dtl role=%lld target=%u server=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), role_id,
              server_id);
}

void World::OnKarosReplay(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_replay 0x39ef = {u64 replayUID}. sc_carlos_replay 0x39f0 reads a
  // u8 status: 2 shows text 30000041 and stops; any other value immediately
  // continues with a u16 + TK_NetStructFight::sc_fight_request and pushes a
  // battle scene, which this server has no stored plane battle for. Answer 2.
  uint64_t replay_uid = 0;
  (void)in->ReadU64(&replay_uid);
  Role* role = RoleOf(session);
  out->WriteU8(kKarosReplayUnavailable);
  std::printf("[world] karos replay role=%lld uid=%llu status=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              static_cast<unsigned long long>(replay_uid), kKarosReplayUnavailable);
}

void World::OnKarosTalk(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_talk 0x39f6 writes one string through SerBuffer::Write(buf,
  // strlen(buf)), which prepends a u16 byte length (not the command header).
  // sc_carlos_talk 0x39fb is a single PM_Carlos_Talk row:
  //   u32 roleID, string name, string text, u8 ext.
  std::string text;
  if (!in->ReadString(&text)) text.clear();
  if (text.size() > 200) text.resize(200);
  Role* role = RoleOf(session);
  KarosChatLine line;
  if (role != nullptr) {
    line.role_id = static_cast<uint32_t>(role->id);
    line.name = role->name;
  }
  line.text = std::move(text);
  line.ext = 0;
  if (role != nullptr) {
    karos_chat_.push_back(line);
    while (karos_chat_.size() > 50) karos_chat_.pop_front();
  }
  auto write_line = [](SerBuffer* buf, const KarosChatLine& row) {
    buf->WriteU32(row.role_id);
    buf->WriteString(row.name);
    buf->WriteString(row.text);
    buf->WriteU8(row.ext);
  };
  write_line(out, line);
  if (role != nullptr && !line.text.empty()) {
    SerBuffer body;
    write_line(&body, line);
    for (const auto& [other_id, other] : sessions_) {
      if (other_id == session->id || !other.LoggedIn()) continue;
      QueuePush(other_id, kScKarosTalk, body.raw());
    }
  }
  std::printf("[world] karos talk role=%lld len=%zu rows=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              line.text.size(), karos_chat_.size());
}

void World::OnKarosGetTalk(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_get_talk 0x39f7 has no body.
  Role* role = RoleOf(session);
  out->WriteU16(static_cast<uint16_t>(karos_chat_.size()));
  for (const KarosChatLine& line : karos_chat_) {
    out->WriteU32(line.role_id);
    out->WriteString(line.name);
    out->WriteString(line.text);
    out->WriteU8(line.ext);
  }
  std::printf("[world] karos get talk role=%lld rows=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              karos_chat_.size());
}

void World::OnKarosGetRank(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_get_rank 0x39f9 has no body.
  // The client's PM_KarosManager::sc_carlos_get_rank returns 1 without reading
  // the payload, but PM_LayerKarosChat also registers 0x39fa and builds its
  // report rows with PM_Carlos_Rank_Dtl::create:
  //   u32 roleID, u32 serverID, u16 level, u16 get, u16 score, u16 kill,
  //   string name, u8 type.
  Role* role = RoleOf(session);
  struct RankRow {
    uint32_t role_id = 0;
    uint32_t server_id = 1;
    uint16_t level = 1;
    uint16_t get = 0;
    uint16_t score = 0;
    uint16_t kill = 0;
    std::string name;
    uint8_t type = 0;
  };
  const std::vector<Repository::KarosRankRow> board =
      repository_->LoadKarosRankBoard();
  std::vector<RankRow> rows;
  rows.reserve(std::min<size_t>(board.size(), 20) + 1);
  bool self_seen = false;
  for (const Repository::KarosRankRow& entry : board) {
    if (rows.size() >= 20) break;
    RankRow row;
    row.role_id = static_cast<uint32_t>(entry.role_id);
    row.level = entry.level;
    row.score = static_cast<uint16_t>(std::min<uint32_t>(entry.damage, 0xFFFFU));
    row.name = entry.name;
    if (role != nullptr && entry.role_id == role->id) self_seen = true;
    rows.push_back(std::move(row));
  }
  if (role != nullptr && !self_seen) {
    RankRow row;
    row.role_id = static_cast<uint32_t>(role->id);
    row.level = role->level;
    row.score = static_cast<uint16_t>(
        std::min<uint32_t>(role->karos.damage, 0xFFFFU));
    row.name = role->name;
    rows.push_back(std::move(row));
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const RankRow& row : rows) {
    out->WriteU32(row.role_id);
    out->WriteU32(row.server_id);
    out->WriteU16(row.level);
    out->WriteU16(row.get);
    out->WriteU16(row.score);
    out->WriteU16(row.kill);
    out->WriteString(row.name);
    out->WriteU8(row.type);
  }
  std::printf("[world] karos get rank role=%lld rows=%zu\n",
              static_cast<long long>(role == nullptr ? 0 : role->id),
              rows.size());
}

void World::OnKarosReborn(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_reborn 0x39fd has no body.
  // sc_carlos_reborn 0x39fe = u8 status; 1 clears myPlayer->rebornSec, every
  // other value shows text 20000417. A signed-in role is alive, so answer 1.
  Role* role = RoleOf(session);
  bool signed_in = false;
  if (role != nullptr) {
    const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
    Role::KarosState& state =
        role->KarosToday(LocalDay(static_cast<int64_t>(now)));
    signed_in = state.sign != 0;
  }
  const uint8_t status = signed_in ? kKarosRebornOk : kKarosRebornRejected;
  out->WriteU8(status);
  std::printf("[world] karos reborn role=%lld status=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), status);
}

void World::OnKarosSeasonInfo(SessionState* session, SerBuffer* in,
                              SerBuffer* out) {
  (void)in;  // cs_carlos_season_info 0x3a04 has no body.
  // sc_carlos_season_info 0x3a05 = u8 status + u32 endTime; status 1 stores
  // endTime in PM_KarosManager+0x20c. The quarter end matches 0x3a02's header.
  Role* role = RoleOf(session);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  const uint32_t end_time =
      KarosSeasonEndUnix(static_cast<std::time_t>(now));
  out->WriteU8(1);
  out->WriteU32(end_time);
  std::printf("[world] karos season info role=%lld end=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), end_time);
}

void World::OnDragonSelf(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;  // cs_carlos_relic_self 0x3a23 has no body.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    // Keep the reply shape even for an unknown role: PM_Carlos_Player::update
    // reads every field unconditionally.
    out->WriteU32(0);
    out->WriteU32(0);
    for (int i = 0; i < 4; ++i) out->WriteU16(0);
    for (int i = 0; i < 4; ++i) out->WriteU8(0);
    out->WriteU32(0);
    out->WriteString("");
    out->WriteU32(0);
    out->WriteU64(0);
    out->WriteU64(0);
    out->WriteU16(0);
    out->WriteU16(0);
    out->WriteU16(0);
    return;
  }
  // PM_LayerDragonMain::init indexes m_pBossHpPercent1..5 with key-1 and the
  // island map it walks is PM_DragonManager+0xf0, which is rebuilt only by
  // sc_carlos_relic_war_base_info 0x3a12 -- the 0x3a2f island list at +0x158 is
  // the *active* aircraft map and does not touch +0xf0. 0x3a12 therefore carries
  // the five normal slots 1..5 plus 大boss (key 6) so init's `for (i = 1; i != 6)`
  // loop finds every key it dereferences, and 0x3a24 then creates the panel
  // synchronously on the 机场页 path.
  const int64_t now = static_cast<int64_t>(std::time(nullptr));
  const uint32_t end_time = DragonWarEnd(now);
  Role::DragonState& state = role->DragonToday(LocalDay(now));
  // PM_LayerUnionPlaneSign::onStartMatchClick sends cs_carlos_relic_self right
  // after sc_carlos_relic_war_base_info status 1 set isSign/isInWar, so entering
  // the map already means "in war"; keep the persisted sign in step so the move
  // and attack gates (which check state.sign) do not refuse a client that thinks
  // it signed up. An explicit cs_carlos_relic_unrequest still clears it.
  if (state.sign == 0) {
    state.sign = 1;
    role->dragon_dirty = true;
    repository_->SaveRole(*role);
    std::printf("[world] dragon enter auto-sign role=%lld\n",
                static_cast<long long>(role->id));
  }
  SerBuffer snap;
  snap.WriteU8(kDragonWarStatusRunning);
  snap.WriteU32(end_time);
  snap.WriteU16(kDragonActiveIslandRows);
  for (uint32_t targ_id = 1; targ_id <= kDragonActiveIslandRows; ++targ_id) {
    const uint8_t nature = static_cast<uint8_t>(targ_id);
    const Repository::DragonIslandPool* island = DragonIslandAt(targ_id);
    WriteDragonIslandRow(&snap, targ_id,
                         island == nullptr || island->now_hp == 0
                             ? kDragonIslandStateDead
                             : kDragonIslandStateActive,
                         nature, island == nullptr ? kDragonIslandMaxHp : island->max_hp,
                         island == nullptr ? kDragonIslandMaxHp : island->now_hp,
                         static_cast<uint16_t>(DragonIslandPosX(targ_id) * 10),
                         static_cast<uint16_t>(DragonIslandPosY(targ_id) * 10));
  }
  snap.WriteU16(1);  // the caller's own aircraft row
  WriteDragonPlaneRow(&snap, *role, static_cast<uint32_t>(now));
  snap.WriteU16(0);  // damage ranking (the panel does not need it)
  snap.WriteU32(end_time);  // bigBossEndTimeLong
  snap.WriteU16(state.attack);
  snap.WriteU16(static_cast<uint16_t>(std::min<uint32_t>(state.damage, 0xFFFF)));
  QueuePrePush(session->id, kScDragonWarInfo, snap.raw());

  // sc_carlos_relic_self @0x1368490 feeds PM_Carlos_Player::update directly, so
  // the reply is the same full aircraft row the war frame uses.
  WriteDragonPlaneRow(out, *role, static_cast<uint32_t>(now));
  std::printf("[world] dragon self role=%lld islands=%u attack=%u damage=%u\n",
              static_cast<long long>(role->id),
              static_cast<unsigned>(kDragonActiveIslandRows), state.attack, state.damage);
}

void World::OnDragonRoleDtl(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_role_dtl 0x3a25 = two u32 (roleID, serverID), sent by
  // PM_NodeDragonAirCraft::onLookClick after setLastLookPlayer. The manager's
  // sc_carlos_relic_role_dlt @0x1368ca0 is only a stub, but the layer handler
  // (PM_LayerDragonMain/PM_LayerDragonFight::onServerMsgRecv case 0x3a26) does
  // read the frame: u16 fairy count + PM_Carlos_Fairy rows, u8 enchant type,
  // u16 double-battle rank type. An empty reply left the count unset and crashed
  // PM_LayerDragonPlayerReport::setGerArrayAddReport. This server keeps no
  // dragon fairy roster, so the player report opens with no fairies and no
  // rank badge; the role header comes from lastLookPlayer the client set.
  uint32_t role_id = 0;
  uint32_t server_id = 0;
  (void)in->ReadU32(&role_id);
  (void)in->ReadU32(&server_id);
  Role* role = RoleOf(session);
  out->WriteU16(0);  // fairy rows (not persisted yet)
  out->WriteU8(0);   // enchant type: none
  out->WriteU16(0);  // double-battle rank type: none
  std::printf("[world] dragon role dtl role=%lld target=%u server=%u\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), role_id,
              server_id);
}

void World::OnDragonIslandDetail(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_island_detail 0x3a29 = one u32 targID. The layer handler
  // (PM_LayerDragonMain::onServerMsgRecv case 0x3a2a) reads:
  //   u32 targID, <island updatePart 25B>, u16 player count, then that many
  //   {u32 roleID, u32 serverID, <PM_Carlos_Player::updatePart>} rows
  // and then opens PM_LayerDragonFight on the island. An empty stub left the
  // local targID unset -> getDragonIslandBy returned null -> updatePart crashed;
  // this server has no other players standing on the island, so the list is 0.
  uint32_t targ_id = 0;
  if (!in->ReadU32(&targ_id)) targ_id = 0;
  Role* role = RoleOf(session);
  (void)role;
  const uint8_t nature = DragonNatureForTargId(targ_id);
  const Repository::DragonIslandPool* island = DragonIslandAt(targ_id);
  const uint64_t max_hp = island == nullptr ? kDragonIslandMaxHp : island->max_hp;
  const uint64_t now_hp = island == nullptr ? kDragonIslandMaxHp : island->now_hp;
  const uint32_t state = island != nullptr && island->now_hp == 0
                             ? kDragonIslandStateDead
                             : kDragonIslandStateActive;
  out->WriteU32(targ_id);
  WriteDragonIslandPart(
      out, state, nature, max_hp, now_hp,
      static_cast<uint16_t>(DragonIslandPosX(targ_id) * 10),
      static_cast<uint16_t>(DragonIslandPosY(targ_id) * 10));
  out->WriteU16(0);  // players on the island (the fight layer lists opponents)
}

void World::OnDragonAttack(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_carlos_relic_attack 0x3a18 carries one u32: the island's targID, i.e. the
  // map key the war frame handed out (slot 1..5, or 6 for 大boss).
  uint32_t targ_id = 0;
  if (!in->ReadU32(&targ_id)) targ_id = 0;
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU8(kDragonAttackNotSigned);
    return;
  }
  const int64_t now_sec = static_cast<int64_t>(std::time(nullptr));
  const uint32_t today = LocalDay(now_sec);
  const uint32_t big_boss_end = DragonWarEnd(now_sec);
  Role::DragonState& state = role->DragonToday(today);
  // sc_carlos_relic_attack @0x136bea4 only takes the `(byte)(status - 1) < 2` branch
  // for 1 and 2; every other value shows a message and reads nothing, so a refusal
  // costs one byte.
  if (state.sign == 0) {
    out->WriteU8(kDragonAttackNotSigned);
    std::printf("[world] dragon attack role=%lld target=%u rejected=not_signed\n",
                static_cast<long long>(role->id), targ_id);
    return;
  }
  if (state.battles_used >= kDragonBattlesPerDay) {
    out->WriteU8(kDragonAttackNoBattle);
    std::printf("[world] dragon attack role=%lld target=%u rejected=no_battle\n",
                static_cast<long long>(role->id), targ_id);
    return;
  }
  Repository::DragonIslandPool* island = DragonIslandAt(targ_id);
  if (island == nullptr) {
    out->WriteU8(kDragonAttackNoIsland);
    std::printf("[world] dragon attack role=%lld target=%u rejected=no_island\n",
                static_cast<long long>(role->id), targ_id);
    return;
  }

  // The island is the enemy: xml/item/dragonmine names a 矿, not a general, so the
  // fight borrows the world boss's default type at the role's own level. A role
  // with no spirit still fights with the engine's table-less fallback, because the
  // frame cannot carry an empty fighter list (TK_SceneGame::loadArmy dereferences
  // the first one).
  BattleActor player;
  if (const Ger* ger = FirstFieldedGer(*role); ger != nullptr) {
    if (const GerProto* proto = catalog_->FindGer(ger->type_id)) {
      player = MakePlayerActor(*catalog_, *role, *proto, ger->level,
                               ger->intelligence_lv);
    }
  }
  if (player.max_hp == 0) {
    player.name = role->name;
    player.level = role->level == 0 ? 1 : role->level;
    player.max_hp = 200 + 40u * player.level;
    player.hp = player.max_hp;
    player.attack = 40 + 8u * player.level;
    player.speed = player.attack;
    player.type_id = kDragonEnemyType;
  }
  // Island strength is `1 + nature` (xml/item/dragonmine is listed in ascending
  // strength), capped by the level of the spirit that actually fights: otherwise a
  // level-1 spirit would face a level-20 island and could never dent the pool, and
  // the whole 报名 -> 打 -> 开箱 loop would be unreachable. The cap keeps every
  // island beatable by the spirit in front of it, which is how the arena ladder
  // treats its NPCs too.
  const uint16_t nature_raw = DragonNatureForTargId(targ_id);
  const uint16_t island_level = static_cast<uint16_t>(
      std::min<uint32_t>(1u + nature_raw, player.level == 0 ? 1 : player.level));
  const BattleActor enemy = MakeEnemy(*catalog_, kDragonEnemyType, island_level);
  const BattleTeam player_team = MakePlayerTeam(*catalog_, *role);
  const BattleTeam enemy_team = MakeEnemyTeam(enemy);
  const bool team_battle = UseTeamBattle(player_team, enemy_team);
  const uint64_t seed = (static_cast<uint64_t>(role->id) << 32) ^ (++dragon_fights_);
  BattleResult result;
  if (team_battle) {
    result = ResolveTeamBattle(player_team, enemy_team, seed, 0, 0,
                               &skill_catalog_);
  } else {
    result = ResolveBattle(player, enemy, seed, 0, 0);
  }
  RecordBattleDamage(session, result.player_damage);

  uint32_t damage_dealt = 0;
  for (const BattleLogEntry& entry : result.log) {
    if (entry.actor == 0) damage_dealt += entry.damage;
  }
  damage_dealt = std::min<uint32_t>(damage_dealt, enemy.max_hp);
  if (damage_dealt == 0) damage_dealt = 1;

  // The island bar is the shared pool: only a win moves it, and a role whose team
  // lost still spends the attempt (that is what `canBattleTime` counts).
  const uint64_t dealt = result.win ? std::min<uint64_t>(damage_dealt, island->now_hp) : 0;
  island->now_hp -= dealt;
  if (dealt != 0) repository_->SaveDragonIsland(*island);

  ++state.battles_used;
  ++state.attack;
  state.damage += static_cast<uint32_t>(dealt);
  const uint32_t reward_gold = static_cast<uint32_t>(dealt / kDragonGoldPerDamage);
  role->gold += static_cast<int64_t>(reward_gold);
  role->dragon_dirty = true;
  repository_->SaveRole(*role);

  // Reply, in the order sc_carlos_relic_attack reads it:
  //   u8 status (1 = win, 2 = lose)
  //   u16 (read into a local and discarded)
  //   <structDatas: u16 count + fighters + u32 actions + u8 win>
  //   u32 targID (getDragonIslandBy -> the island the row belongs to)
  //   <island part: u32 state, u8 nature, u64 maxHp, u64 nowHp, u16 posX, u16 posY>
  //   <p_reward: what the result page lists, stored in manager+0x1c8>
  //   u8 end flag (+0x1d0, 1 = the war is over)
  out->WriteU8(result.win ? kDragonAttackWin : kDragonAttackLose);
  out->WriteU16(0);
  if (team_battle) {
    WriteTeamStructDatas(out, player_team, enemy_team, result);
  } else {
    WriteStructDatas(out, player, enemy, result, damage_dealt, enemy.max_hp,
                     result.win);
  }
  out->WriteU32(targ_id);
  const uint8_t nature = DragonNatureForTargId(targ_id);
  WriteDragonIslandPart(
      out, island->now_hp == 0 ? kDragonIslandStateDead : kDragonIslandStateActive,
      static_cast<uint8_t>(nature), island->max_hp, island->now_hp,
      static_cast<uint16_t>(DragonIslandPosX(targ_id) * 10),
      static_cast<uint16_t>(DragonIslandPosY(targ_id) * 10));
  // 金币 goes in the `coin` field (20007), the same slot the world boss pays its
  // damage reward into; 钻石/徽章 stay 0 because one attack earns neither.
  WriteRewardInfo(out, reward_gold, 0, 0, 0, 0, {});
  out->WriteU8(0);  // end flag: the window is always open here

  if (reward_gold != 0) PushCurrency(session);
  PushDragonWarUpdate(session, *role);
  BroadcastDragonIslandUpdate(targ_id, *island, big_boss_end);
  std::printf("[world] dragon attack role=%lld target=%u win=%d rounds=%u damage=%llu "
              "island=%llu/%llu attack=%u total=%u gold=%u battles=%u/%u\n",
              static_cast<long long>(role->id), targ_id, result.win ? 1 : 0, result.rounds,
              static_cast<unsigned long long>(dealt),
              static_cast<unsigned long long>(island->now_hp),
              static_cast<unsigned long long>(island->max_hp), state.attack, state.damage,
              reward_gold, state.battles_used, kDragonBattlesPerDay);
}

}  // namespace pkq
