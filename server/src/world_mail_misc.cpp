#include "world_internal.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <string>
#include <unordered_set>
#include <vector>

namespace pkq {

void World::OnGerBookAbility(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_gerBook_ability 0x5AB2 -> sc_gerBook_ability 0x5AB4, the 闪光能力 page that
  // PM_LayerGerHandBookMain::onFlashAbilityClick @0x16a2a1c opens (it registers the
  // reply before creating the layer, so an empty frame gives an empty page).
  // The frame has no page/self row: `u16 n` then n rows of 11 bytes, which
  // sc_gerBook_ability @0x13cf3d4 reads straight into a PM_GerHandBookAbility:
  //   u8  -> +0x19  department id; getFlashAbilityData matches it against the
  //                 icon the player selected (1..8), so these must be the
  //                 xml/ger_handbook_flash department ids
  //   u8  -> +0x18  no read path in the client (not even setInfo @0x169fe50)
  //   u8  -> +0x1a  current value type: 1 = percent, 2 = flat count
  //   u16 -> +0x1c  current value
  //   u8  -> +0x1e  level; 0 renders the "未激活" placeholder
  //   u8  -> +0x1f  next level's value type
  //   u16 -> +0x20  next level's value; 0 means maxed (the client then formats
  //                 the progress with the current level's threshold twice)
  //   u8  -> +0x22  progress, printed as "%d/%d" against the next threshold
  Role* role = RoleOf(session);
  std::array<uint16_t, 9> owned{};
  if (role != nullptr) {
    // Same set the eight tabs and the ranking boards count: the (ger_id, 0)
    // handbook rows the role owns. A spirit's 系别 is enchantType on either
    // xml/general or xml/supergeneral (the monthly spirit 37350 is 超能系).
    for (const HandbookRowProto* row : GerBookRankOf(*role, *catalog_).rows) {
      const GerProto* ger = catalog_->FindAnyGer(row->ger_id);
      if (ger == nullptr || ger->enchant_type == 0 || ger->enchant_type > 8) continue;
      ++owned[ger->enchant_type];
    }
  }

  // The count has to come before the rows and is not known until every department
  // has been resolved, so collect first and write afterwards. SerBuffer::WriteBytes
  // is the length-prefixed string writer, not a raw append.
  struct FlashRow {
    uint8_t department = 0;
    uint8_t level = 0;
    bool has_next = false;
    uint16_t count = 0;
  };
  std::vector<FlashRow> rows;
  std::string log;
  for (uint8_t department = 1; department <= 8; ++department) {
    const auto& ladder = catalog_->HandbookFlashRowsOf(department);
    if (ladder.empty()) continue;
    FlashRow row;
    row.department = department;
    row.count = owned[department];
    for (const HandbookFlashRowProto* level : ladder) {
      if (level->threshold > row.count) break;
      row.level = level->level;
    }
    row.has_next = row.level < ladder.back()->level;
    log += " " + std::to_string(department) + ":" + std::to_string(row.level) + "/" +
           std::to_string(row.count);
    rows.push_back(row);
  }
  out->WriteU16(static_cast<uint16_t>(rows.size()));
  for (const FlashRow& row : rows) {
    out->WriteU8(row.department);
    out->WriteU8(0);  // +0x18, unread by the client
    out->WriteU8(1);  // +0x1a, percent
    out->WriteU16(static_cast<uint16_t>(row.level * kGerBookFlashPercentPerLevel));
    out->WriteU8(row.level);
    out->WriteU8(1);  // +0x1f, percent
    out->WriteU16(row.has_next
                      ? static_cast<uint16_t>((row.level + 1) * kGerBookFlashPercentPerLevel)
                      : 0);
    out->WriteU8(static_cast<uint8_t>(std::min<uint16_t>(row.count, 0xFF)));
  }
  std::printf("[world] gerbook ability role=%lld depts=%zu%s\n",
              static_cast<long long>(role == nullptr ? 0 : role->id), rows.size(),
              log.c_str());
}

void World::OnMailUnreadNum(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_mail_unread_num has no body: the client asks once while loading and the
  // counters it gets back feed the mail button's red dot.
  Role* role = RoleOf(session);
  out->WriteU16(kMailBoxCount);
  for (uint8_t box = 1; box <= kMailBoxCount; ++box) {
    const size_t count = role == nullptr ? 0 : role->MailCount(box);
    out->WriteU8(static_cast<uint8_t>(std::min<size_t>(count, 255)));
  }
}

void World::OnMailInfo(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint8_t box = 0;
  uint64_t cursor = 0;
  Role* role = RoleOf(session);
  if (!in->ReadU8(&box) || box < 1 || box > kMailBoxCount) {
    out->WriteU8(0);  // status != 1 makes the client drop the rest of the frame
    return;
  }
  // The cursor is the id of the first mail the client already has; replying with
  // the whole box keeps the two sides in sync whatever the cursor says.
  (void)in->ReadU64(&cursor);
  out->WriteU8(1);  // status
  out->WriteU8(box);
  out->WriteU8(1);  // flag: a mail list follows
  std::vector<const Mail*> mails;
  if (role != nullptr) {
    for (const Mail& mail : role->mails) {
      if (mail.box == box) mails.push_back(&mail);
    }
  }
  // insert() re-sorts by id anyway; sending them in id order keeps the wire
  // order equal to what the list shows.
  std::sort(mails.begin(), mails.end(),
            [](const Mail* a, const Mail* b) { return a->id < b->id; });
  out->WriteU16(static_cast<uint16_t>(mails.size()));
  for (const Mail* mail : mails) WriteMailRecord(*mail, out);
  // The trailing unread block has the same shape as 0x2C9D and re-arms every
  // tab's red dot in one go.
  out->WriteU16(kMailBoxCount);
  for (uint8_t box_index = 1; box_index <= kMailBoxCount; ++box_index) {
    const size_t count = role == nullptr ? 0 : role->MailCount(box_index);
    out->WriteU8(static_cast<uint8_t>(std::min<size_t>(count, 255)));
  }
}

void World::OnMailDrawReward(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint64_t mail_id = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU64(&mail_id)) {
    out->WriteU8(kMailDrawMissing);
    return;
  }
  const Mail* mail = role->FindMail(static_cast<int64_t>(mail_id));
  if (mail == nullptr) {
    // Status 2 is the client's "该邮件不存在、或者已被领过了" text and also makes it
    // drop the row, so a stale list heals itself.
    out->WriteU8(kMailDrawMissing);
    return;
  }
  // Copy what is needed before the mail is erased: RemoveMail invalidates the
  // pointer, and the reward has to be paid from the very row that is dropped.
  const std::vector<ItemStack> items = mail->items;
  const std::vector<ItemStack> gers = mail->gers;
  const GerBookOwnedState book_before = CaptureGerBookOwnedState(*role, *catalog_);
  std::vector<RewardEntry> entries;
  entries.reserve(items.size() + gers.size());
  for (const ItemStack& stack : items) {
    entries.push_back(RewardEntry{1, stack.item_id, stack.count});
  }
  for (const ItemStack& stack : gers) {
    entries.push_back(RewardEntry{2, stack.item_id, stack.count});
  }
  const GrantedRewards granted = GrantRewards(role, entries);
  // The bag only refreshes on cs_item_bag (0x2969) and the client does not
  // resend that while a panel is open, so a grant must say what it added.
  PushItems(session, granted.items, granted.new_items);
  for (const ItemStack& stack : gers) {
    const GerProto* proto = catalog_->FindAnyGer(stack.item_id);
    if (proto == nullptr) {
      std::printf("[world] mail %llu wants ger %u that is not in xml/general or supergeneral\n",
                  static_cast<unsigned long long>(mail_id),
                  static_cast<unsigned>(stack.item_id));
      continue;
    }
    // Same cap the shop uses: the row is server-authored, but a corrupted reply
    // must not spin here either.
    for (uint32_t i = 0; i < stack.count && role->gers.size() < 200; ++i) {
      Ger ger;
      ger.type_id = proto->type_id;
      ger.star = proto->star;
      role->gers.push_back(ger);
    }
  }
  role->RemoveMail(static_cast<int64_t>(mail_id));
  // One transaction: the reward and the delete it was paid for land together.
  repository_->SaveRole(*role);
  if (!gers.empty()) {
    PushGerBookAcquired(role->id, book_before.rows, book_before.dept_levels, *role);
  }
  out->WriteU8(kMailDrawOk);
  PushCurrency(session);  // 20007/20008/20006/20041 attachments land on the role
  std::printf("[world] mail claim role=%lld mail=%llu items=%zu gers=%zu gold=%lld "
              "diamond=%lld badge=%llu medal=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned long long>(mail_id),
              granted.items.size(), gers.size(), static_cast<long long>(role->gold),
              static_cast<long long>(role->diamond),
              static_cast<unsigned long long>(role->badge), role->pvp_point);
}

void World::OnMailDrawAll(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // The 批量领取 button carries no body: it means "every mail that has something
  // to claim", across boxes, in one reply. The client turns the p_reward blocks
  // into a TK_LayerRewardMore popup and does not refresh its list afterwards.
  Role* role = RoleOf(session);
  if (role == nullptr) {
    out->WriteU16(0);
    out->WriteU8(kMailDrawAllNothing);
    return;
  }
  std::vector<int64_t> claimed;
  std::vector<RewardEntry> entries;
  uint32_t coin = 0;
  uint32_t diamond = 0;
  std::vector<std::pair<uint32_t, uint32_t>> gers;
  for (const Mail& mail : role->mails) {
    if (mail.items.empty() && mail.gers.empty()) continue;
    for (const ItemStack& stack : mail.items) {
      // 20007/20008 are the gold and diamond currencies: they live on the role
      // and get their own two counters in the reply block.
      if (stack.item_id == kGoldItemId) coin += stack.count;
      else if (stack.item_id == kDiamondItemId) diamond += stack.count;
      entries.push_back(RewardEntry{1, stack.item_id, stack.count});
    }
    for (const ItemStack& stack : mail.gers) {
      entries.push_back(RewardEntry{2, stack.item_id, stack.count});
      gers.emplace_back(stack.item_id, stack.count);
    }
    claimed.push_back(mail.id);
  }
  if (claimed.empty()) {
    out->WriteU16(0);
    out->WriteU8(kMailDrawAllNothing);  // the client shows its "nothing" tip
    return;
  }
  // GrantRewards credits the non-currency items and the four currencies; coin and
  // diamond were accumulated above only for the reply, which needs them as
  // numbers rather than as bag stacks. 徽章 has a counter of its own in the block
  // (reputation, the 5th u32 of TK_RewardData::init), while 竞技场奖章 has none, so
  // it rides along as an item row and the popup draws its icon that way.
  const GrantedRewards granted = GrantRewards(role, entries);
  // The bag only refreshes on cs_item_bag (0x2969) and the client does not
  // resend that while a panel is open, so a grant must say what it added.
  PushItems(session, granted.items, granted.new_items);
  std::vector<std::pair<uint32_t, uint32_t>> items;
  items.reserve(granted.items.size() + 1);
  for (const RewardEntry* entry : granted.items) items.emplace_back(entry->value, entry->count);
  if (granted.medal != 0) items.emplace_back(kArenaMedalItemId, granted.medal);
  for (const auto& [ger_type, ger_count] : gers) {
    const GerProto* proto = catalog_->FindAnyGer(ger_type);
    if (proto == nullptr) continue;
    for (uint32_t i = 0; i < ger_count && role->gers.size() < 200; ++i) {
      Ger ger;
      ger.type_id = proto->type_id;
      ger.star = proto->star;
      role->gers.push_back(ger);
    }
  }
  for (int64_t mail_id : claimed) role->RemoveMail(mail_id);
  repository_->SaveRole(*role);
  out->WriteU16(1);  // one p_reward block for the whole batch
  WriteRewardInfo(out, coin, 0, 0, diamond, granted.badge, items, gers);
  out->WriteU8(kMailDrawOk);
  if (coin != 0 || diamond != 0 || granted.badge != 0 || granted.medal != 0) {
    PushCurrency(session);
  }
  std::printf("[world] mail claim all role=%lld mails=%zu coin=%u diamond=%u badge=%u "
              "medal=%u items=%zu gers=%zu\n",
              static_cast<long long>(role->id), claimed.size(), coin, diamond, granted.badge,
              granted.medal, items.size(), gers.size());
}

void World::OnMailDelete(SessionState* session, SerBuffer* in, SerBuffer* out) {
  uint64_t mail_id = 0;
  uint8_t box = 0;
  Role* role = RoleOf(session);
  // The body is {u64 mailId, u8 table}: the table byte is only the id's box, the
  // id is what identifies the mail.
  if (role == nullptr || !in->ReadU64(&mail_id) || !in->ReadU8(&box)) {
    out->WriteU8(kMailDeleteMissing);
    return;
  }
  if (!role->RemoveMail(static_cast<int64_t>(mail_id))) {
    out->WriteU8(kMailDeleteMissing);
    return;
  }
  repository_->SaveRole(*role);
  out->WriteU8(kMailDeleteOk);
  std::printf("[world] mail delete role=%lld mail=%llu box=%u\n",
              static_cast<long long>(role->id), static_cast<unsigned long long>(mail_id),
              static_cast<unsigned>(box));
}

void World::OnMailGrant(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // Test-only (kCmdMailGrant): authoring a mail is not something the shipped
  // client can do for a system mailbox, so the slice test creates its own.
  uint8_t box = 0;
  uint16_t tid = 0;
  std::string content;
  uint16_t item_id = 0;
  uint32_t item_count = 0;
  Role* role = RoleOf(session);
  if (role == nullptr || !in->ReadU8(&box) || !in->ReadU16(&tid) ||
      !in->ReadString(&content) || !in->ReadU16(&item_id) || !in->ReadU32(&item_count) ||
      box < 1 || box > kMailBoxCount) {
    out->WriteU8(0);
    out->WriteU64(0);
    return;
  }
  // Optional tail for tests: u16 ger_id + u32 ger_count. Existing callers stop
  // after item_count, so the layout stays backward compatible.
  uint16_t ger_id = 0;
  uint32_t ger_count = 0;
  if (in->readable() >= 6) {
    (void)in->ReadU16(&ger_id);
    (void)in->ReadU32(&ger_count);
  }
  Mail mail;
  mail.box = box;
  mail.tid = tid;
  mail.content = content;
  mail.send_time = static_cast<uint32_t>(std::time(nullptr));
  if (item_id != 0 && item_count != 0) mail.items.push_back(ItemStack{item_id, item_count});
  if (ger_id != 0 && ger_count != 0) mail.gers.push_back(ItemStack{ger_id, ger_count});
  Mail* added = role->AddMail(std::move(mail));
  repository_->SaveRole(*role);  // assigns the row id the client will claim with
  out->WriteU8(1);
  out->WriteU64(static_cast<uint64_t>(added->id));
  std::printf("[world] mail grant role=%lld mail=%lld box=%u tid=%u item=%u x%u\n",
              static_cast<long long>(role->id), static_cast<long long>(added->id),
              static_cast<unsigned>(box), static_cast<unsigned>(tid),
              static_cast<unsigned>(item_id), static_cast<unsigned>(item_count));
}

void World::OnGatherGetList(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_gather_get_list 0x2d51 / sc_gather_get_list 0x2d52. Loading asks kinds
  // 1..5. The client rebuilds each TK_DataShowPic array from one flat u32 list:
  // kind 1 encodes (shape * 10000000 + gerId), kinds 2/3 carry item ids, kind 4
  // carries role-skin ids, kind 5 carries head-frame ids.
  uint8_t kind = 0;
  if (in != nullptr) in->ReadU8(&kind);
  Role* role = RoleOf(session);
  std::vector<uint32_t> rows;
  if (role != nullptr) {
    std::unordered_set<uint32_t> seen;
    if (kind == 1) {
      for (const Ger& ger : role->gers) {
        if (ger.type_id == 0 || ger.type_id > 0xFFFF) continue;
        if (!seen.insert(ger.type_id).second) continue;
        const GerProto* proto = catalog_->FindAnyGer(ger.type_id);
        // PM_MMOCampaignManager::getGerAnimationByGerIDByShape only knows
        // shapes 1..3; a larger byte falls into the fallback text id whose
        // entrance spine path is absent and crashes PM_AbsolvedEntranceWnd.
        const uint32_t shape = proto == nullptr
                                   ? 1u
                                   : std::min<uint32_t>(
                                         3u, std::max<uint32_t>(1u, proto->star));
        rows.push_back(shape * 10000000u + (ger.type_id & 0xFFFFu));
      }
    } else if (kind == 2 || kind == 3) {
      for (const ItemStack& item : role->items) {
        if (item.item_id == 0 || item.item_id > 0xFFFF) continue;
        if (catalog_->FindItem(item.item_id) == nullptr) continue;
        if (!seen.insert(item.item_id).second) continue;
        rows.push_back(item.item_id);
      }
    } else if (kind == 5) {
      for (uint32_t frame_id : catalog_->role_head_frames()) {
        if (frame_id == 0 || !seen.insert(frame_id).second) continue;
        rows.push_back(frame_id);
      }
    }
  }
  out->WriteU8(kind);
  const size_t count = std::min<size_t>(rows.size(), 0xFFFF);
  out->WriteU16(static_cast<uint16_t>(count));
  for (size_t i = 0; i < count; ++i) out->WriteU32(rows[i]);
}

void World::OnPkqBookBitFlag(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_pkqBook_bit_flag 0x608e asks for one PM_CommonDataManager flag. The
  // client's 0x608f parser is sc_pkqBook_set_bit_flag {u64 key, u8 value}, so
  // the reply echoes the key and the stored (default 0) flag.
  uint64_t key = 0;
  if (in != nullptr) in->ReadU64(&key);
  Role* role = RoleOf(session);
  uint8_t value = 0;
  if (role != nullptr) {
    const auto it = role->common_flags.find(key);
    if (it != role->common_flags.end()) value = it->second;
  }
  out->WriteU64(key);
  out->WriteU8(value);
}

void World::OnPkqBookSetBitFlag(SessionState* session, SerBuffer* in,
                               SerBuffer* out) {
  uint64_t key = 0;
  uint8_t value = 0;
  if (in != nullptr) {
    in->ReadU64(&key);
    in->ReadU8(&value);
  }
  Role* role = RoleOf(session);
  if (role != nullptr) {
    role->common_flags[key] = value;
    role->common_flags_dirty = true;
    repository_->SaveRole(*role);
  }
  out->WriteU64(key);
  out->WriteU8(value);
}

void World::OnMaintaskBitFlag(SessionState* session, SerBuffer* in, SerBuffer* out) {
  // cs_maintask_bit_flag 0x4015. 0x4016 (sc_maintask_bit_flag) reads
  // {u64 functionPart, u8 flag}; value 0 resets the tutorial to firstStepID.
  uint64_t key = 0;
  if (in != nullptr) in->ReadU64(&key);
  Role* role = RoleOf(session);
  uint8_t value = 0;
  if (role != nullptr) {
    const auto it = role->maintask_flags.find(key);
    if (it != role->maintask_flags.end()) value = it->second;
  }
  out->WriteU64(key);
  out->WriteU8(value);
}

void World::OnMaintaskSetBitFlag(SessionState* session, SerBuffer* in,
                                SerBuffer* out) {
  uint64_t key = 0;
  uint8_t value = 0;
  if (in != nullptr) {
    in->ReadU64(&key);
    in->ReadU8(&value);
  }
  Role* role = RoleOf(session);
  if (role != nullptr) {
    role->maintask_flags[key] = value;
    role->maintask_flags_dirty = true;
    repository_->SaveRole(*role);
  }
  out->WriteU64(key);
  out->WriteU8(value);
}

void World::OnRace2KnockoutFighter(SessionState* session, SerBuffer* in,
                                   SerBuffer* out) {
  // cs_race2_knockout_fighter 0x348b -> sc_race2_knockout_fighter 0x348c.
  // Five knockout rows per area (fight_type 31..34); the group layer filters
  // by fight_type % 10 == area. Each row carries two arena_fighter records and
  // the match metadata race2_fight_info::read parses.
  if (in != nullptr) {
    uint32_t param = 0;
    in->ReadU32(&param);  // stage/area selector; catalog supplies every area
  }
  Role* role = RoleOf(session);
  const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
  uint64_t base_power = role == nullptr ? 0 : FightPowerOf(*catalog_, *role);
  const uint16_t total = 20;
  out->WriteU16(total);
  for (uint32_t area = 1; area <= 4; ++area) {
    for (uint32_t idx = 0; idx < 5; ++idx) {
      out->WriteU16(2);  // arena_fighter count
      for (uint32_t side = 0; side < 2; ++side) {
        const bool mine = side == 0 && role != nullptr;
        const uint32_t other = 200000u + area * 100u + idx * 2u + side;
        const uint32_t role_id = mine ? static_cast<uint32_t>(role->id) : other;
        const std::string name = mine ? role->name
                                      : ("KingRival" + std::to_string(other));
        out->WriteU32(role_id);
        out->WriteString(name);
        out->WriteU8(side == 0 ? 1 : 0);
        out->WriteU8(0);
        out->WriteU32(1);  // head
        out->WriteU64(0);
        out->WriteU64(base_power + other);
        out->WriteU8(0);
        out->WriteU32(role == nullptr ? 1 : role->level);
        out->WriteU32(0);
        out->WriteU16(0);
        out->WriteU32(0);
      }
      out->WriteU32(now > idx * 60u ? now - idx * 60u : now);
      out->WriteU8((idx & 1u) == 0 ? 2 : 1);  // scoreA
      out->WriteU8((idx & 1u) == 0 ? 1 : 0);  // scoreB
      out->WriteU32(area * 100u + idx + 1u);  // fight_rec_id
      out->WriteU32(0);
      out->WriteU32(30u + area);  // fight_type: area = type % 10
      out->WriteU8(6);            // dicenumA
      out->WriteU8(6);            // dicenumB
    }
  }
}

void World::OnRace2OpenClose(SessionState* session, SerBuffer* in,
                             SerBuffer* out) {
  // cs_race2_openclose 0x3485 -> sc_race2_openclose 0x3486. The client calls
  // this when PM_LayerKingRaceGroup enters (1) and leaves (0); its handler
  // reads one byte and ignores it, so echo the requested flag.
  uint8_t open = 0;
  if (in != nullptr) in->ReadU8(&open);
  open = open == 0 ? 0 : 1;
  out->WriteU8(open);
  std::printf("[world] race2 openclose role=%lld open=%u\n",
              static_cast<long long>(
                  session == nullptr || RoleOf(session) == nullptr
                      ? 0
                      : RoleOf(session)->id),
              open);
}

void World::OnRace2Info(SessionState* session, SerBuffer* in, SerBuffer* out) {
  (void)in;
  // cs_race2_info 0x3481 -> sc_race2_info 0x3482. Until a KingRace season is
  // scheduled, report the valid empty state: stage 0, no groups, no fighters,
  // no replay. sc_race2_info @0x176649c reads this exact sequence and leaves
  // all its arrays empty instead of iterating a bogus count.
  out->WriteU8(0);   // stage
  out->WriteU16(0);  // group id count
  out->WriteU8(0);   // signup flag
  out->WriteU8(0);   // stage flag
  out->WriteU16(0);  // fighter count
  out->WriteU32(0);  // last replay id
  std::printf("[world] race2 info role=%lld stage=0 groups=0 fighters=0\n",
              static_cast<long long>(
                  session == nullptr || RoleOf(session) == nullptr
                      ? 0
                      : RoleOf(session)->id));
}

void World::OnRace2GetFightRec(SessionState* session, SerBuffer* in,
                               SerBuffer* out) {
  // cs_race2_get_fight_rec 0x3496 {u32 recID} -> 0x3497 (empty body). The
  // client's sc_race2_get_fight_rec is a no-op, while PM_LayerKingRaceReplay
  // treats the 0x3497 header as a cue to reload the fight rows already cached
  // from sc_race2_knockout_fighter. Replying with the right command id is what
  // unblocks that reload.
  uint32_t rec_id = 0;
  if (in != nullptr) in->ReadU32(&rec_id);
  (void)out;
  std::printf("[world] race2 get_fight_rec role=%lld rec=%u\n",
              static_cast<long long>(
                  session == nullptr || RoleOf(session) == nullptr
                      ? 0
                      : RoleOf(session)->id),
              rec_id);
}

void World::OnTrumpetRecentList(SessionState* session, SerBuffer* in,
                                SerBuffer* out) {
  (void)session;
  // cs_trumpet_recent_list 0x38a8 -> sc_trumpet_recent_list 0x38ad (not +1).
  // The server keeps no horn history table; answer the requested channel with
  // an empty list (valid u8 kind + u16 count 0).
  uint8_t kind = 1;
  if (in != nullptr) in->ReadU8(&kind);
  out->WriteU8(kind);
  out->WriteU16(0);
}

}  // namespace pkq
