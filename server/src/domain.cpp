#include "pkq/domain.hpp"

#include <algorithm>
#include <utility>

#include "pkq/catalog.hpp"

namespace pkq {

Ger* Role::FindGer(int64_t ger_id) {
  const auto it = std::find_if(gers.begin(), gers.end(),
                               [ger_id](const Ger& ger) { return ger.id == ger_id; });
  return it == gers.end() ? nullptr : &*it;
}

const Ger* Role::FindGer(int64_t ger_id) const {
  const auto it = std::find_if(gers.begin(), gers.end(),
                               [ger_id](const Ger& ger) { return ger.id == ger_id; });
  return it == gers.end() ? nullptr : &*it;
}

size_t Role::FormationSlotLimit() const {
  // xml/description/formation.xml: postion index 1..8 level 0/1/20/40/60/80/
  // 240/301. TK_TeamData::getLimitGerByLevel stops at the first row whose
  // requirement is above the role level.
  static constexpr uint16_t kUnlockLevel[kFormationSlots] = {0, 1, 20, 40, 60,
                                                             80, 240, 301};
  size_t unlocked = 0;
  for (size_t i = 0; i < kFormationSlots; ++i) {
    if (level < kUnlockLevel[i]) break;
    unlocked = i + 1;
  }
  return unlocked == 0 ? 1 : unlocked;
}

int64_t Role::FormationGerAt(uint8_t pos) const {
  if (pos < 1 || pos > kFormationSlots) return 0;
  return formation[pos - 1];
}

void Role::SetFormationSlot(uint8_t pos, int64_t ger_id) {
  if (pos < 1 || pos > kFormationSlots) return;
  bool changed = false;
  for (size_t i = 0; i < kFormationSlots; ++i) {
    if (i != static_cast<size_t>(pos - 1) && formation[i] == ger_id &&
        ger_id != 0) {
      formation[i] = 0;
      changed = true;
    }
  }
  if (formation[pos - 1] != ger_id) {
    formation[pos - 1] = ger_id;
    changed = true;
  }
  if (changed) formation_dirty = true;
}

bool Role::NormalizeFormation() {
  bool changed = false;
  std::vector<int64_t> seen;
  seen.reserve(kFormationSlots);
  for (int64_t& id : formation) {
    if (id == 0) continue;
    const bool duplicate =
        std::find(seen.begin(), seen.end(), id) != seen.end();
    if (FindGer(id) == nullptr || duplicate) {
      id = 0;
      changed = true;
    } else {
      seen.push_back(id);
    }
  }
  if (changed) formation_dirty = true;
  return changed;
}

ItemStack* Role::FindItem(uint32_t item_id) {
  const auto it = std::find_if(items.begin(), items.end(),
                               [item_id](const ItemStack& s) { return s.item_id == item_id; });
  return it == items.end() ? nullptr : &*it;
}

const ItemStack* Role::FindItem(uint32_t item_id) const {
  const auto it = std::find_if(items.begin(), items.end(),
                               [item_id](const ItemStack& s) { return s.item_id == item_id; });
  return it == items.end() ? nullptr : &*it;
}

bool Role::AddItem(uint32_t item_id, uint32_t count) {
  if (count == 0) return false;
  if (ItemStack* stack = FindItem(item_id)) {
    stack->count += count;
    return true;
  }
  items.push_back(ItemStack{item_id, count});
  return true;
}

bool Role::ConsumeItem(uint32_t item_id, uint32_t count) {
  ItemStack* stack = FindItem(item_id);
  if (stack == nullptr || stack->count < count) return false;
  stack->count -= count;
  if (stack->count == 0) {
    items.erase(std::remove_if(items.begin(), items.end(),
                               [item_id](const ItemStack& s) { return s.item_id == item_id; }),
                items.end());
    if (equips.erase(item_id) != 0) equips_dirty = true;
    if (item_levels.erase(item_id) != 0) item_levels_dirty = true;
    if (item_enchants.erase(item_id) != 0) item_enchants_dirty = true;
    if (item_up_stars.erase(item_id) != 0) item_up_stars_dirty = true;
    if (item_ranks.erase(item_id) != 0) item_ranks_dirty = true;
    if (item_legends.erase(item_id) != 0) item_legends_dirty = true;
    if (item_exps.erase(item_id) != 0) item_exps_dirty = true;
    if (item_rank_over_tims.erase(item_id) != 0) {
      item_rank_over_tims_dirty = true;
    }
    if (item_formation_attrs.erase(item_id) != 0) {
      item_formation_attrs_dirty = true;
    }
    if (item_formation_refines.erase(item_id) != 0) {
      item_formation_refines_dirty = true;
    }
    if (item_alpha_ranks.erase(item_id) != 0) {
      item_alpha_ranks_dirty = true;
    }
    if (item_alpha_souls.erase(item_id) != 0) {
      item_alpha_souls_dirty = true;
    }
    if (item_soul_attrs.erase(item_id) != 0) {
      item_soul_attrs_dirty = true;
    }
    bool alpha_diamonds_changed =
        item_alpha_diamonds.erase(item_id) != 0;
    for (auto it = item_alpha_diamonds.begin();
         it != item_alpha_diamonds.end();) {
      for (uint32_t& id : it->second.diamond_ids) {
        if (id == item_id) {
          id = 0;
          alpha_diamonds_changed = true;
        }
      }
      bool any = false;
      for (uint32_t id : it->second.diamond_ids) {
        if (id != 0) {
          any = true;
          break;
        }
      }
      if (!any) {
        it = item_alpha_diamonds.erase(it);
      } else {
        ++it;
      }
    }
    if (alpha_diamonds_changed) item_alpha_diamonds_dirty = true;
  }
  return true;
}

uint32_t Role::LevelCap() const {
  return RoleLevelCapForRank(role_rank);
}

void Role::AddExp(uint32_t amount, ExpCurve exp_to_next) {
  exp += amount;
  const uint32_t cap = LevelCap();
  while (level < cap && exp >= exp_to_next(level)) {
    exp -= exp_to_next(level);
    ++level;
  }
}

bool Role::AddGerExp(int64_t ger_id, uint32_t amount, ExpCurve exp_to_next) {
  Ger* ger = FindGer(ger_id);
  if (ger == nullptr) return false;
  ger->exp += amount;
  while (ger->level < kMaxLevel && ger->exp >= exp_to_next(ger->level)) {
    ger->exp -= exp_to_next(ger->level);
    ++ger->level;
  }
  return true;
}

uint8_t Role::DungeonStars(uint32_t dungeon_id) const {
  const auto it = dungeon_clears.find(dungeon_id);
  return it == dungeon_clears.end() ? 0 : it->second.stars;
}

bool Role::DojangCleared(uint32_t chapter_id) const {
  return dojang_clears.find(chapter_id) != dojang_clears.end();
}

bool Role::RecordDojangClear(uint32_t chapter_id) {
  if (!dojang_clears.insert(chapter_id).second) return false;
  dojang_clears_dirty = true;
  return true;
}

uint32_t Role::DojangSweepsUsed(uint32_t day) const {
  return dojang_daily.day == day ? dojang_daily.sweeps_used : 0;
}

uint32_t Role::DojangBought(uint32_t day) const {
  return dojang_daily.day == day ? dojang_daily.bought : 0;
}

bool Role::ConsumeDojangSweep(uint32_t allowance, uint32_t day) {
  if (dojang_daily.day != day) dojang_daily = DojangDaily{day, 0, 0};
  if (dojang_daily.sweeps_used >= allowance) return false;
  ++dojang_daily.sweeps_used;
  dojang_daily_dirty = true;
  return true;
}

uint32_t Role::RecordDojangBuy(uint32_t count, uint32_t day) {
  if (dojang_daily.day != day) dojang_daily = DojangDaily{day, 0, 0};
  dojang_daily.bought += count;
  dojang_daily_dirty = true;
  return dojang_daily.bought;
}

uint16_t Role::ArenaFightsUsed(uint32_t day) const {
  return arena_daily.day == day ? arena_daily.used : 0;
}

bool Role::ConsumeArenaFight(uint16_t allowance, uint32_t day) {
  if (arena_daily.day != day) arena_daily = ArenaDaily{day, 0};
  if (arena_daily.used >= allowance) return false;
  ++arena_daily.used;
  arena_daily_dirty = true;
  return true;
}

uint16_t Role::ChapterRewardState(uint32_t chapter_id) const {
  const auto it = chapter_rewards.find(chapter_id);
  return it == chapter_rewards.end() ? 0 : it->second;
}

bool Role::ClaimChapterReward(uint32_t chapter_id, uint16_t bit) {
  uint16_t& claimed = chapter_rewards[chapter_id];
  if ((claimed & bit) != 0) return false;
  claimed = static_cast<uint16_t>(claimed | bit);
  chapter_rewards_dirty = true;
  return true;
}

bool Role::BossRewardClaimed(uint32_t chapter_id) const {
  return boss_claimed.find(chapter_id) != boss_claimed.end();
}

bool Role::PokedexBoxClaimed(uint32_t box_id) const {
  return pokedex_boxes_claimed.find(box_id) != pokedex_boxes_claimed.end();
}

bool Role::ClaimPokedexBox(uint32_t box_id) {
  if (!pokedex_boxes_claimed.insert(box_id).second) return false;
  pokedex_boxes_dirty = true;
  return true;
}

bool Role::HandbookTaskClaimed(uint32_t task_id) const {
  return handbook_claims.find(task_id) != handbook_claims.end();
}

bool Role::ClaimHandbookTask(uint32_t task_id) {
  if (!handbook_claims.insert(task_id).second) return false;
  handbook_claims_dirty = true;
  return true;
}

bool Role::ClaimBossReward(uint32_t chapter_id) {
  if (!boss_claimed.insert(chapter_id).second) return false;
  chapter_rewards.try_emplace(chapter_id, 0);  // make sure the row is written
  chapter_rewards_dirty = true;
  return true;
}

uint16_t Role::DungeonUsed(uint32_t dungeon_id, uint32_t day) const {
  const auto it = dungeon_attempts.find(dungeon_id);
  if (it == dungeon_attempts.end() || it->second.day != day) return 0;
  return it->second.used;
}

uint16_t Role::DungeonResetTimes(uint32_t dungeon_id, uint32_t day) const {
  const auto it = dungeon_attempts.find(dungeon_id);
  if (it == dungeon_attempts.end() || it->second.day != day) return 0;
  return it->second.reset_times;
}

bool Role::ConsumeDungeonAttempt(uint32_t dungeon_id, uint16_t max_times, uint32_t day) {
  DungeonAttempt& attempt = dungeon_attempts[dungeon_id];
  if (attempt.day != day) attempt = DungeonAttempt{day, 0, 0};
  if (max_times != 0 && attempt.used >= max_times) return false;
  ++attempt.used;
  dungeon_attempts_dirty = true;
  return true;
}

void Role::ResetDungeonAttempt(uint32_t dungeon_id, uint32_t day) {
  DungeonAttempt& attempt = dungeon_attempts[dungeon_id];
  if (attempt.day != day) attempt = DungeonAttempt{day, 0, 0};
  attempt.used = 0;
  ++attempt.reset_times;
  dungeon_attempts_dirty = true;
}

bool Role::RecordDungeonClear(uint32_t dungeon_id, uint8_t stars, uint8_t rounds) {
  if (stars == 0) return false;
  DungeonClear& clear = dungeon_clears[dungeon_id];
  if (stars <= clear.stars) return false;
  clear.stars = stars;
  clear.best_rounds = rounds;
  dungeon_clears_dirty = true;
  return true;
}

uint32_t Role::ShopBought(uint32_t goods_id) const {
  const auto it = shop_purchases.find(goods_id);
  return it == shop_purchases.end() ? 0 : it->second;
}

uint32_t Role::RecordShopPurchase(uint32_t goods_id, uint32_t count) {
  uint32_t& bought = shop_purchases[goods_id];
  bought += count;
  shop_purchases_dirty = true;
  return bought;
}

size_t Role::MailCount(uint8_t box) const {
  size_t count = 0;
  for (const Mail& mail : mails) {
    if (mail.box == box) ++count;
  }
  return count;
}

Mail* Role::FindMail(int64_t mail_id) {
  for (Mail& mail : mails) {
    if (mail.id == mail_id) return &mail;
  }
  return nullptr;
}

Mail* Role::AddMail(Mail mail) {
  mails.push_back(std::move(mail));
  mails_dirty = true;
  return &mails.back();
}

bool Role::RemoveMail(int64_t mail_id) {
  for (auto it = mails.begin(); it != mails.end(); ++it) {
    if (it->id != mail_id) continue;
    // A mail that was never saved has no row to delete; keeping 0 out of the
    // list stops SaveMails from issuing a DELETE that matches nothing.
    if (it->id != 0) mails_removed.push_back(it->id);
    mails.erase(it);
    mails_dirty = true;
    return true;
  }
  return false;
}

Role::DragonState& Role::DragonToday(uint32_t day) {
  if (dragon.day != day) {
    // A new local day reopens the challenge count, the buy ladder and the three
    // boxes; the plane level and the war record carry over.
    dragon.day = day;
    dragon.battles_used = 0;
    dragon.bought = 0;
    dragon.box_opened = 0;
    dragon_dirty = true;
  }
  return dragon;
}

Role::KarosState& Role::KarosToday(uint32_t day) {
  if (karos.day != day) {
    // A new local day reopens the three challenges and the buy ladder. The
    // sign-up and the occupied mine carry over, like the 龙穴 row does.
    karos.day = day;
    karos.battles_used = 0;
    karos.bought = 0;
    karos_dirty = true;
  }
  return karos;
}

}  // namespace pkq
