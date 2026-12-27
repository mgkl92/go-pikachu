#!/usr/bin/env python3
"""Acceptance check for M7: world-boss state survives a restart.

What the check owns:
  1. start the server on a throwaway db, log a fresh account in, hit the boss once
     and claim the reward (gold grows by kNanmRewardGold);
  2. stop the server, start it again on the same db;
  3. log the same account back in and require:
       - gold is exactly what phase 1 left (the role row was saved),
       - the leaderboard still reports the same accumulated damage (0x3084),
       - 0x307D still lists the role (report is not empty),
       - a second claim answers status 1 with zero icons and no gold change
         (the claim flag is persisted instead of living in a process-local set),
       - the season end time did not move (it used to be rebuilt as now + an hour
         on every start);
  4. a second account fights last, then another restart: the report must still
     put that account on the 最后一击 row instead of falling back to the caller;
  5. a restart with PKQ_NANM_RESET=1 rolls the season: the board is empty and the
     next end time is a fresh hour,
  6. a v1 database (built here with the pre-migration DDL) upgrades in place:
     user_version climbs to the binary's version, the role row survives and a
     login still reads the stored gold,
  7. energy regenerates from role.energy_updated_at while the server is down:
     a three hour rewind pays 30 points (360s each) and a long rewind is capped,
  8. 道馆 chapter states follow the database: with chapter 1006's dungeons
     inserted into dungeon_clear (the `unlockchapterid` gate of
     xml/dojangchapter) chapter 1 must report state 2 while 2..16 stay locked,
  9. 道馆 fight: beating chapter 1 pays the two items the card advertises, flips
     the chapter to state 3, opens chapter 2, refuses a re-fight and survives a
     restart;
  10. 道馆 sweep: it refuses an unpassed chapter, spends one of the three daily
     sweeps per success (paying the same two fragments), keeps 剩余扫荡次数 and
     the bag across a SIGKILL, and reopens the allowance when the stored
     dojang_daily row belongs to an older day;
  11. 道馆 buy: the 200/400/600 diamond ladder from xml/allbuy row 1 charges for
     the requested count, raises 剩余扫荡次数 and lowers 今日可买, answers status 2
     when the wallet is short, refuses a count past the daily cap, and keeps both
     counters across a SIGKILL and an older-day rollover;
  12. tutorial state: 0x2798 stores the client's marker, 0x27A9 hands it back
     after a SIGKILL, and 0x27AB overwrites it (the guide used to restart from
     step 1 on every cold start);
  13. arena rank: a fresh role starts at 2000 with a five-row ladder from
     cs_pvp_get_list (0x2A31), and a pvp_rank/pvp_best_rank written straight
     into the role row comes back in the snapshot and in the list;
  14. arena fight: cs_pvp_fight (0x2A34) spends one of the 15 daily attempts
     (pvp_day/pvp_used, schema v17), a win climbs to the beaten row's rank and
     pays the 竞技场奖章/徽章 the result page draws (schema v18), and all of it
     survives a SIGKILL;
  15. arena shop: 竞技场商店 (ShopId 20000 of xml/shop/shop, every row priced in
     MoneyType 11) is bought through the same cs_shop_buy (0x29D0) as the 金币
     shops, charging Role::pvp_point and paying the goods' item, and both the
     balance and the per-goods counter survive a SIGKILL;
  16. 竞技场每日结算 (phase 18): a role whose arena day is stale and whose counter
     is non-zero gets its 80 钻石 / 20 竞技场奖章 / 20 徽章 as a mail, the claim
     pays the three currencies and drops the mail, a SIGKILL neither re-mails the
     day nor loses the payout, and a stale day without a fight earns nothing;
  17. 世界首领赛季结算 (phase 19): when a season expires the chest of a role that
     never clicked 领奖 is mailed before the board is cleared (the settlement
     reaches an offline role through Repository::InsertMail), and a chest that
     was already claimed is not mailed again;
  18. 勇气鼓舞 (phase 20): cs_nanm_buff (0x3075) charges the tier's currency and
     stores the percent on the role (schema v19); because a restart resets the
     fight seed, the same seed is fought with 0% and with 50% and the damage has
     to be exactly 1.5x, the percent comes back through sc_nanm_open's +0x4c
     after a SIGKILL, and a new season clears it again;
  19. 新签到 slice 1-2 (phases 21/22): the month bitmap, the day payout and the
     补签 charge all survive a SIGKILL;
  20. 新签到 slice 3 (phases 23-26): a seeded 7-day streak pays
     xml/sign's `<senvenreward>` once per cycle (and keeps refusing a second claim
     after a SIGKILL), the monthly box pays its `<rewardmouth>` fragments once per
     month (same restart check), 喂养 (0x4210) records one day, and a month with
     fewer than two signed days answers 4 (签到天数不足最低奖励).
  21. 任务 (phase 27): 战无不胜1 (20085, condition 104 = 通关第1章, which phase 3
     clears) is 可领取 after a login, claiming it pays xml/task's reward and
     writes a `task` row (schema v22), and after a SIGKILL the claim is still
     refused with status 4 (已领取) and nothing is paid twice.
  22. 任务宝箱 (phase 28): the 活跃度 boxes read `xml/item` 20038 straight out of
     the bag, so a seeded stack opens the level band's rows (schema v23), a box
     claim pays its xml/task row and survives a SIGKILL, and once the stored
     claim day is yesterday the same box is 可领取 again (type 2 = 每日任务 resets,
     type 3 = 成就 does not).
  23. 日常计数器 (phase 29): 131 (购买体力) and 145 (消耗钻石) read the role_daily
     rows of schema v24, so one refill makes the four 131 rows 可领取 and moves the
     145 progress by exactly its price; both survive a SIGKILL and both read 0
     again once the stored day is not today.
  24. 公会 (phase 42, schema v33): cs_family_create (0x33fb) charges the
     100,000 金币 ladder, writes `guild` + `guild_member`, and a fresh process reads
     them back into the cs_family_get_info probe (noUnion 0 with the member array).
     The owner's cs_family_leacve (0x340b) disbands and drops both rows.
  25. 飞机 (phase 43, schema v34): cs_carlos_sign (0x39d1) records the 报名 and
     cs_carlos_attack (0x39e8) spends one of the three challenges and takes the
     mine on a win; the `karos` row keeps both across a SIGKILL, and
     cs_carlos_unrequest (0x39ff) clears the sign-up so the attack gate refuses
     again.
  26. 扭蛋/宝箱商店 (phase 47, schema unchanged): the six daily free-pull
     counters live in the existing role_daily keys 8..13, so a free 精灵 item
     pull, a free diamond spirit pull and the two equipment free pulls all
     survive a SIGKILL; the spirits they pay are persisted in `ger`, and a paid
     训练师装备 item pull consumes its 能量陀螺 and keeps the rewarded equipment
     stack across the restart.
  27. 礼盒开箱 (phase 48, schema unchanged): cs_box_item (0x2EE1) and
     cs_box_item_multi (0x2EED) consume Type 24 boxes from role.items and grant
     金币 / equipment / spirit rewards through the existing role, item and ger
     rows; cs_box_shopboxdtl (0x2EF4) reports nine daily refresh timestamps.
     The consumed boxes and all three reward kinds survive a SIGKILL.
  28. 旧版扭蛋 4 命令 (phase 54, schema unchanged): cs_box_shop_view (0x2EF6) /
     cs_box_shop_refresh (0x2EF8) / cs_box_shop_get (0x2EFA) / cs_box_free_get
     (0x2EFC) share deterministic offer counters in the existing role_daily keys
     17..25; the paid item pull and the free diamond-equip pull pay the exact
     view/refresh preview, the counters (17/21/11) land in role_daily, and the
     offer, bag and generator rows survive a SIGKILL with the schema intact
     (v44 at the time, now asserted against SCHEMA_VERSION).
  29. 新签到 slice 4 (phase 55, schema v47): cs_dSign_draw (0x4212) pays one
     xml/sign_lottery row and advances the pool, cs_dSign_laohuji (0x4214) and
     cs_dSign_convert_chip (0x4216) move the chip wallet; the dsign_lottery row
     (chips/pool_lv/pool_draws/draw_day/pool_left), the granted item stack and
     the wallet survive a SIGKILL.
  30. 传奇扭蛋 (phase 56, schema v47): cs_box_ticket_info (0x2f00) advertises
     280/2800 点券; a seeded role.ticket wallet pays a 1-draw and a 10-draw
     cs_box_ticket_shop (0x2efe), both pays push 0x27b3 + 0x28ea, the drawn
     spirit ids land in `ger`, and the wallet/rows survive a SIGKILL.
  32. 109 商店补齐 (phase 58, schema v48): encounter/refresh/family-limit
      wallets (公会货币/奥义结晶/荣誉/飞行石/修行积分) and the shop_refresh /
      shop_limit_use tables survive a SIGKILL, and a v38 database migrates to
      v48 with the five role columns and both tables.
  33. 联系GM (phase 62, schema v50): cs_role_suggest_open (0x2794) answers
     open=1 and cs_role_suggest (0x2796) stores title/content in `feedback`
     with a 600s per-role throttle; the row, open flag and cooldown survive a
     SIGKILL and a backdated row allows the next report.
  34. 家园收尾 (phase 63, schema v51): cs_home_task_info/bounty (home_task
     seeds 7 own + 5 bounty rows), cs_home_task_operate start/commit/stop,
     cs_home_cirrus_fight/operate (home_cirrus state) and cs_home_exchange
     (home 家园点 wallet + item 20045) survive SIGKILL, and a v50 database
     migrates to v51 with the homeland_point column and both new tables.
  31. 旧签到 (phase 57, schema v47): cs_sign_reward_info (0x50dd) returns the
     current month's day list and 5/10/15/20/25/30 cumulative boxes;
     cs_sign_reward (0x50e0) type 1 signs day 1 once, type 2 claims threshold 5
     after the stored signed-day count is seeded to 5, and the legacy_sign /
     legacy_sign_sum rows survive a SIGKILL.
  35. M46g 奖章 (phase 79, schema v55): cs_medal_info/handbook/get_list/get,
     active/wear/trans/up/break/destroy over the three tables medal /
     medal_state / medal_task; SIGKILL keeps the worn alpha level-2 medal,
     seen 43009 and claims 1..3, and a v54 fixture migrates in place.
  36. M46i 天赋树 (phase 80, schema v56): cs_talent_get_info (0x3909),
     cs_talnet_study (0x390c), cs_talent_undo (0x390e) and cs_talent_cooldown
     (0x3910) over role_talent / role_talent_meta; locks, level-30 rest point
     formula, cost items 20035/20147, rank-up gate, cooldown speedup, type-7
     study-time purchase and role_info field 44 survive SIGKILL, and a v55
     fixture migrates idempotently.
  37. M46i 训练师专精 (phase 83, schema v57): cs_trSpecial_info (0x3b61),
     cs_trSpecial_select (0x3b63) and cs_trSpecial_clear (0x3b65) over
     role_trainer; invalid ids are refused, 1001..1004 round-trip, selection
     survives SIGKILL, clear deletes the row, and a v56 fixture migrates.
  38. M47 幻影队伍 (phase 84, schema v58): cs_mirage_gerlist (0x4dbd),
     cs_mirage_standup (0x4dc1), cs_mirage_unload (0x4dc3) and
     cs_mirage_move_pos (0x4dc5) over role_mirage_team; only owned
     xml/mirgeneral gers can stand up, slots 1..7 swap/unload, the last
     member is protected, the team survives SIGKILL, and a v57 fixture
     migrates.
  39. M48 训练师职业与战斗技能 / M49a 战斗被动 (phase 85, schema v59):
     cs_trainerprof_info/uplevel (0x40d9/0x40dc),
     cs_trainerProf_battle_info/unlock/uplevel (0x410b/0x4110/0x410e) over
     role_trainer_prof; xml/item/trainer_career task gates and item costs,
     xml/item/battle_trainer costs, xml/item/battle_trainer_attr career caps,
     shortages consume nothing, levels survive SIGKILL, career-3 type 1/2
     skills raise cs_ger_info snapshot and dungeon replay actor attack/HP,
     and a v58 fixture migrates idempotently.
  40. PVP 前八战报/回放 (phase 16, schema v60): cs_pvp_fight also stores its
     structDatas in arena_replay; cs_pvp_get_first_eight_replays (0x2A36 ->
     0x2A37) lists winner/loser/rank/uid/time and cs_pvp_eight_replay (0x2A39 ->
     0x2A3A) replays the same body after a SIGKILL; unknown uids answer 2 and a
     v59 fixture gains the arena_replay table.
  41. M51 背包/精灵出售 (phase 86, schema v60): cs_item_sell (0x296F ->
     0x2970) consumes whole xml/saleitem stacks at item Cost and answers
     {status, u16 rows [kind=1, itemID, count], u32 totalGold};
     cs_ger_sell (0x28AE -> 0x28AF) sells getSalePrice types 2..9 (shop goods
     12001..12008, 500 金币), groups rows by type, pushes 0x28BE deletions and
     0x277D 金币; both walk and persist the role gold/item/ger rows across
     SIGKILL.
  42. M52 日常任务条件 3009/600 (phase 87, schema unchanged): a successful
     cs_homestead_seeding bumps role_daily key 27 (condition 600 rows
     40031/40045/40063), cs_friend_send_energy bumps key 6 (condition 3009 rows
     40024/40038/40056/40076), and both task states and daily rows survive a
     SIGKILL.
  43. M53 HomeBoss 主动循环 (phase 88, schema v61): cs_homeboss_attack
     (0x3D59 -> 0x3D5A) spends one of the three daily fights, writes
     role_homeboss + role_daily key 28 and opens daily condition 601
     (40032/40046/40064); cs_homeboss_get_reward (0x3D5F -> 0x3D60) pays
     200 金币/20 钻石/10 徽章/2 源质晶簇 and advances stage 0->1;
     cs_homeboss_buy_times (0x3D5D -> 0x3D5E) charges the 50/80/110 diamond
     ladder. All state survives SIGKILL and a v60 fixture migrates to v61
     with the role_homeboss table.
  44. M16 daily conditions 900/902 (phase 89, schema unchanged): successful
     cs_carlos_sign and cs_carlos_relic_sign bump role_daily 29/30, push task
     notify rows for 40052/40070 and 40054/40072, and survive SIGKILL.
  45. M41 equipment reinforcement (phase 90, schema v62): cs_item_reinforce
     (0x297C -> 0x297D) charges 13 gold for a star-1 Type-1 weapon, 30 badge
     for a Type-61 gem and 52 badge for trainer gear (gerID=1000), refuses a
     capped item with 3 and a missing item with 4, elevates ItemData level in
     the bag to 2, persists rows in item_level, survives SIGKILL, and a v61
     fixture migrates with the item_level table; cs_item_max_reinforce
     (0x297E -> 0x297F) upgrades levels 2->5 for 158 gold;
     cs_item_auto_max_reinforce_for_ger (0x29AB -> 0x29AD, mode 2) equips
     trainer gear 15201 and spends the remaining affordable 114 badge step
     (level 2->3) while reporting one-increment rows; all state survives a
     second SIGKILL.
  46. M41 equipment enchant (phase 91, schema v63): cs_item_enchant
     (0x299F -> 0x29A0) refuses a missing item (2), invalid type (3),
     non-enchantable trainer gear (6), a level cap on the same type (4) and
     missing stone currency (5); a Type-1 weapon enchanted with water stone
     7010 reaches level 2 (level 1 + 2 each cost 10m/20m gold and 10k/20k
     badge plus one stone), a different type overwrites and resets to level 1
     with its own stone, the reply carries the full ItemData enchant fields,
     rows live in item_enchant, survive SIGKILL, and a v62 fixture migrates.
  47. M41 pink equipment up-star (phase 92, schema v64): cs_item_up_star
     (0x5B0F -> 0x5B10) refuses missing/non-pink items with status 4, raises
     10801 from 0 to 1 and 2 consuming 135/165 极光星尘 (20425), returns
     {0, itemUID, upStar}, updates ItemData+0x64 in the bag, persists rows in
     item_up_star, refuses an exhausted dust stack and a seeded level-35 item
     without charging, survives SIGKILL, and a v63 fixture migrates.

Usage: python3 tools/persistence_check.py [--port 12387] [--db /tmp/pkq-persist.db]
"""
import argparse
import math
import os
import signal
import sqlite3
import socket
import struct
import subprocess
import sys
import time

from vertical_slice import (Client, CMD_BATTLE_CHALLENGE, CMD_BATTLE_DUNGEON_RAIDS,
                            CMD_GER_INFO,
                            CMD_BATTLE_PROGRESS,
                            CMD_ROLE_BUY_ENERGY, CMD_SHOP_BUY_NUM,
                            CMD_BATTLE_ELITE, CMD_BATTLE_INFO, CMD_BATTLE_OBTAIN_BOSS_REWARD,
                            CMD_BATTLE_RESET_DUNGEON, CMD_BATTLE_STAR_REWARD, CMD_ITEM_BAG,
                            CMD_LOGIN, CMD_NANM_FIGHT,
                            CMD_NANM_GET_REWARD, CMD_NANM_LAST_INFO, CMD_NANM_LAST_INFO_WIN,
                            CMD_NANM_OPEN, CMD_ITEM_USE, CMD_VERSION, EXP_POTION, Reader,
                            read_fight_actions,
                            bag_items, bag_levels, battle_progress,
                            item_auto_max_reinforce_for_ger,
                            item_max_reinforce, item_reinforce,
                            bag_enchants, item_enchant,
                            bag_up_stars, item_up_star,
                            bag_ranks, item_up_rank, item_make_legend,
                            item_pft_up_rank,
                            item_legend_uprank, bag_legends,
                            item_god_forge, bag_item_exps,
                            item_stone_uprank, item_stone_legend,
                            item_stone_eat, item_eat, item_down_rank,
                            item_auto_up_equip, item_x_get, diamond_combine,
                            diamond_batch_combine,
                            bag_rank_over_tims, item_up_rank_pink,
                            item_equip_rank_over_tims,
                            login_summary, read_gold,
                            ger_adds, item_pushes,
                            role_snapshot, shop_buy, currency_pushes,
                            read_fight_frame,
                            shop_buy_num,
                            shop_encounter, shop_refresh,
                            shop_family_limit_info, shop_family_limit_buy,
                            wallet_pushes, SHOP_UNION_COIN_ID,
                            SHOP_UNION_REFRESH_COST,
                            item_decompose, item_decompose_again,
                            item_decompose_again_cost,
                            item_decompose_by_money,
                            item_decompose_by_money_cost,
                            decompose_bag_rewards,
                            DECOMPOSE_POTION, DECOMPOSE_RESOLVE,
                            DECOMPOSE_DIAMOND_COST,
                            combine_do, combine_do_mega,
                            combine_decompose_birds, combine_evolution,
                            combine_pushes, ger_mirror_info,
                            ger_mirror_convert, ger_mirror_commit,
                            COMBINE_NIRVANA_BASE, COMBINE_NIRVANA_TARGET,
                            COMBINE_NIRVANA_STONE, COMBINE_NIRVANA_COMPLETE,
                            CHAPTER_ID, CHAPTER_2_ID, DUNGEON_1,
                            DUNGEON_2, DUNGEON_3, HARD_DUNGEON_1, ISLAND_DUNGEON_1,
                            SHOP_GOODS_WEAPON, SHOP_WEAPON_ID,
                            SHOP_ARENA_ID, SHOP_ARENA_GOODS,
                            MAIL_BOX, MAIL_ITEM, MAIL_ITEM_COUNT, MAIL_TEXT, MAIL_TID,
                            mail_delete, mail_draw, mail_grant, mail_info,
                            dojang_buy, dojang_fight, dojang_harvest, dojang_info,
                            guide_state, log_guide_state, set_guide_state,
                            nanm_buff, nanm_buff_percent,
                            pvp_get_list, pvp_fight, pvp_replays,
                            pvp_eight_replay, pvppoint_push,
                            dsign_info, dsign_sign, dsign_resign,
                            dsign_seven, dsign_mon, dsign_feed,
                            dsign_draw, dsign_laohuji, dsign_convert,
                            sign_lottery, sign_lottery_wire_row,
                            sign_day_price, sign_day_rewards, sign_month_items,
                            sign_seven_rewards,
                            legacy_sign_info, legacy_sign,
                            CMD_FRIEND_GET_ADD_LIST, SC_FRIEND_GET_ADD_LIST,
                            CMD_FRIEND_EXPLORE, SC_FRIEND_EXPLORE, friend_explore,
                            CMD_TITLEBOSS_DISCOUNT_TICKET_INFO,
                            SC_TITLEBOSS_DISCOUNT_TICKET_INFO,
                            titleboss_discount_ticket_info,
                            CMD_PUNCH_INFO, SC_PUNCH_INFO, punch_info,
                            friend_add_list,
                            CMD_FRIEND_GET_LIST, CMD_FRIEND_SEND_ENERGY,
                            CMD_FRIEND_GIVE_ENERGY, read_friend_row, login_summary,
                            FRIEND_SEND_OK, FRIEND_GIVE_OK, FRIEND_ENERGY_PER_CLAIM,
                            CMD_TASK_GET_INFO, CMD_TASK_OPERATE, CMD_TASK_NOTIFY_CHANGE,
                            TASK_WIRE_ORDER,
                            task_info, task_operate, task_table, task_wire_rewards,
                            task_notify_rows,
                            CMD_GATHER_MANUAL_INFO, CMD_GATHER_MANUAL_INFO_FOR_TAG,
                            CMD_GATHER_MANUAL_COLLECT_DRAW,
                            POKEDEX_BOX_ALL_NORMAL, POKEDEX_BOX_ALL_LIGHT,
                            POKEDEX_BOX_AREA_BASE, POKEDEX_BOX_LIGHT_BASE,
                            POKEDEX_CLAIM_OK, POKEDEX_CLAIM_ALREADY,
                            POKEDEX_CLAIM_NOT_COMPLETE, POKEDEX_CLAIM_UNKNOWN,
                            pokedex_reward_table, pokedex_table,
                            CMD_GER_BOOK_INFO, CMD_GER_BOOK_TASK,
                            CMD_GER_BOOK_COMMIT_TASK, CMD_GER_BOOK_GER,
                            GER_BOOK_CLAIM_OK,
                            GER_BOOK_CLAIM_NOT_COMPLETE, GER_BOOK_CLAIM_UNKNOWN,
                            GER_BOOK_GOLD_PER_UNIT, GER_BOOK_DIAMOND_PER_UNIT,
                            GER_BOOK_SOURCE_CREATED, GER_BOOK_TAB_TYPES,
                            ger_book_tasks, ger_book_table,
                            CMD_HOMESTEAD_ADD_ENERGY, CMD_HOMESTEAD_GET_LOG,
                            HOME_ENERGY_PER_DAY, HOME_ENERGY_PERCENT,
                            HOME_LOG_HARVEST,
                            CMD_DRAGON_INFO, CMD_DRAGON_WAR_INFO,
                            CMD_DRAGON_SIGN, CMD_DRAGON_ATTACK, CMD_DRAGON_OPEN_BOX,
                            CMD_DRAGON_BUY, CMD_DRAGON_UNREQUEST,
                            DRAGON_SIGN_OK, DRAGON_ATTACK_WIN, DRAGON_ATTACK_LOSE,
                            DRAGON_BOX_OK, DRAGON_BOX_BAD, BADGE_ITEM_ID,
                            DRAGON_GOLD_PER_DAMAGE, DRAGON_BOX_GOLD_PER_QUALITY,
                            DRAGON_BOX_DIAMOND_PER_QUALITY, DRAGON_BOX_BADGE_PER_QUALITY,
                            dragon_boxes, DRAGON_BATTLES_PER_DAY, DRAGON_BUY_MAX,
                            DRAGON_BUY_GOLD, DRAGON_BOX_GOLD, DRAGON_BOX_RANK,
                            DRAGON_BOX_SLOTS, DRAGON_ISLAND_MAX_HP,
                            DRAGON_ISLAND_STATE_ACTIVE,
                            DRAGON_ACTIVE_ISLAND_ROWS, DRAGON_TEST_ISLAND,
                            DRAGON_ZONE,
                            CMD_FAMILY_INFO, CMD_FAMILY_CREATE,
                            CMD_FAMILY_CREATE_CONSUME, CMD_FAMILY_LEAVE,
                            CMD_FAMILY_REQUEST_JOIN, FAMILY_JOIN_OK,
                            family_request_list, family_member_power,
                            family_impeach_list,
                            family_kick, family_change_member_power,
                            family_owner_impeach, family_change_notice,
                            family_change_slogan,
                            family_get_log_list, family_search_by_name,
                            family_agree_join, family_refuse_join,
                            family_cancel_join, family_invite_request,
                            CMD_FAMILY_GET_LOG_LIST, SC_FAMILY_GET_LOG_LIST,
                            CMD_FAMILY_SEARCH_BY_NAME, SC_FAMILY_SEARCH_BY_NAME,
                            CMD_FAMILY_AGREE_JOIN, SC_FAMILY_AGREE_JOIN,
                            CMD_FAMILY_REFUSE_JOIN, SC_FAMILY_REFUSE_JOIN,
                            CMD_FAMILY_CANCEL_JOIN, SC_FAMILY_CANCEL_JOIN,
                            CMD_FAMILY_INVITE_REQUEST, SC_FAMILY_INVITE_REQUEST,
                            FAMILY_TITLE_VICE, FAMILY_TITLE_MEMBER_REQUEST,
                            FAMILY_CHANGE_POWER_OK, FAMILY_IMPEACH_OK,
                            stone_info, CMD_STONE_INFO, SC_STONE_INFO,
                            item_equips, item_up_equip, item_down_equip,
                            CMD_ITEM_UP_EQUIP, SC_ITEM_UP_EQUIP,
                            CMD_ITEM_DOWN_EQUIP, SC_ITEM_DOWN_EQUIP,
                            FORMATION_GEM, FORMATION_GEM_POS,
                            family_worship, family_worship_fight,
                            family_worship_info, family_worship_limit,
                            role_suggest_open, role_suggest,
                            CMD_ROLE_SUGGEST_OPEN, CMD_ROLE_SUGGEST,
                            SC_ROLE_SUGGEST_OPEN, SC_ROLE_SUGGEST,
                            role_snapshot, read_ger_record,
                            CMD_GER_VIEW_OTHER, CMD_GER_VIEW_OTHER_DTL,
                            CMD_TEAM_VIEW_OTHER, CMD_TEAM_VIEW_OTHER_DTL,
                            CMD_RACE2_KNOCKOUT, CMD_RACE2_OPENCLOSE,
                            CMD_RACE2_INFO, CMD_RACE2_GET_FIGHT_REC,
                            race2_knockout, race2_openclose, race2_info,
                            race2_get_fight_rec,
                            FAMILY_CREATE_OK, FAMILY_CREATE_COIN,
                            FAMILY_CREATE_DIAMOND, FAMILY_LEAVE_OK,
                            FAMILY_TITLE_OWNER,
                            CMD_KAROS_INFO, CMD_KAROS_SIGN, CMD_KAROS_ATTACK,
                            CMD_KAROS_UNREQUEST, KAROS_SIGN_OK, KAROS_SIGN_ALREADY,
                            KAROS_ATTACK_WIN, KAROS_ATTACK_LOSE,
                            KAROS_ATTACK_NOT_SIGNED, KAROS_UNREQUEST_OK,
                            KAROS_BATTLES_PER_DAY, KAROS_BUY_MAX, KAROS_TEST_MINE,
                            CMD_KAROS_WAR_BASE_INFO, CMD_KAROS_SELF, CMD_KAROS_BUY,
                            CMD_KAROS_OWN_MINE, KAROS_BUY_PRICES, KAROS_BUY_OK,
                            KAROS_MINE_SPOTS, KAROS_MINE_GAS, KAROS_OWNER_MINE,
                            KAROS_WIN_NEED_RES, KAROS_PLANE_LEVEL,
                            CMD_KAROS_PLANE_UPLEVEL, CMD_KAROS_USE_PLANE_SKILL,
                            KAROS_UPLEVEL_OK, KAROS_UPLEVEL_NO_RES,
                            KAROS_SKILL_OK, KAROS_SKILL_COOLDOWN,
                            KAROS_SKILL_ITEM_HIDE_LV1,
                            KAROS_UPGRADE_1_GOLD, KAROS_UPGRADE_1_DIAMOND,
                            KAROS_AIRCRAFT_ID_2, KAROS_AIRCRAFT_SPEED_2,
                            CMD_KAROS_PLANE_SELECT, CMD_KAROS_PLANE_CHANGE,
                            SC_KAROS_PLANE_STATE, KAROS_PLANE_SELECT_OK,
                            KAROS_PLANE_CHANGE_OK, KAROS_PLANE_PERMANENT_U32,
                            KAROS_KEY_PLANE11_7D, KAROS_KEY_PLANE9_PERM,
                            KAROS_RENTAL_7D, read_karos_plane_state,
                            CMD_PLANE_EQUIP, CMD_PLANE_EQUIP_INFO, CMD_PLANE_DOWN_EQUIP,
                            CMD_PLANE_EQUIP_COMPOSE, SC_PLANE_EQUIP_INFO,
                            CMD_PLANE_ITEM_EQUIP, SC_PLANE_ITEM_EQUIP,
                            PLANE_EQUIP_OK, PLANE_EQUIP_COMPOSE_INVALID,
                            PLANE_ITEM_A, PLANE_ITEM_B, PLANE_TARGET_A,
                            PLANE_COMBINE_COST,
                            read_plane_equip_info, read_plane_item_equip,
                            CMD_EXCLUE_EQUIP_FLAG, SC_EXCLUE_EQUIP_FLAG,
                            CMD_EXCLUE_EQUIP_LEVELUP,
                            SC_EXCLUE_EQUIP_LEVELUP,
                            EXCLUE_EQUIP_OK, EXCLUE_EQUIP_INVALID,
                            EXCLUE_EQUIP_NO_ITEM, EXCLUE_EQUIP_NO_COST,
                            EXCLUE_EQUIP_MAX_LEVEL,
                            EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM,
                            CMD_DAILY_GET_LIST, SC_DAILY_GET_LIST,
                            CMD_DAILY_DRAW, SC_DAILY_DRAW,
                            DAILY_TYPE_TITLE, DAILY_TYPE_DAILY,
                            DAILY_DRAW_OK, DAILY_DRAW_INVALID,
                            DAILY_DRAW_ALREADY,
                            DAILY_TITLE_BADGE, DAILY_DAY1_COUNT,
                            DAILY_DAY1_BADGE,
                            read_daily_reward_list, daily_draw,
                            exclue_equip_flag, exclue_equip_levelup,
                            skip_item_tail,
                            bag_z_attrs, zequip_refine_attr, zequip_refine,
                            zequip_confirm_attr, zequip_advance,
                            Z_EQUIP_BASE_ITEM, Z_EQUIP_AIM_ITEM,
                            Z_EQUIP_REFINE_ITEM, Z_EQUIP_ADVANCE_GOLD,
                            Z_EQUIP_ATTR_TYPES, Z_EQUIP_ATTR_SLOTS,
                            Z_EQUIP_REFINE_OK, Z_EQUIP_REFINE_INVALID,
                            Z_EQUIP_REFINE_BAD_SLOT,
                            Z_EQUIP_REFINE_NO_MATERIAL,
                            Z_EQUIP_CONFIRM_OK, Z_EQUIP_CONFIRM_INVALID,
                            Z_EQUIP_ADVANCE_OK, Z_EQUIP_ADVANCE_INVALID,
                            Z_EQUIP_ADVANCE_NO_MATERIAL,
                            Z_EQUIP_ADVANCE_NO_GOLD,
                            formationequip_refine_attr,
                            formationequip_refine,
                            formationequip_confirm_attr,
                            FORMATION_EQUIP_OK,
                            FORMATION_EQUIP_INVALID,
                            FORMATION_EQUIP_BAD_SLOT,
                            FORMATION_EQUIP_NO_MATERIAL,
                            FORMATION_EQUIP_CONFIRM_OK,
                            FORMATION_EQUIP_CONFIRM_INVALID,
                            FORMATION_EQUIP_ITEM_A,
                            FORMATION_EQUIP_REFINE_ITEM,
                            FORMATION_EQUIP_ATTR_SLOTS,
                            FORMATION_EQUIP_SLOT1_TYPES,
                            FORMATION_EQUIP_SLOT2_TYPES,
                            ger_pos_entries,
                            alpha_ger_bag_list, alpha_ger_attr,
                            alpha_ger_up_fight, alpha_ger_down_fight,
                            alpha_ger_up_enormous_exp,
                            alpha_equip_bag_list,
                            alpha_equip_inlay_diamond,
                            alpha_equip_up_equip,
                            alpha_equip_down_equip,
                            alpha_equip_diamond_reinforce_cost,
                            alpha_equip_reinforce_diamond,
                            alpha_equip_alpha_rank,
                            alpha_equip_alpha_rank_up,
                            alpha_equip_rank_roll,
                            alpha_equip_spirit,
                            alpha_equip_spirit_roll,
                            alpha_soul_candidates,
                            alpha_soul_expected_attrs,
                            ALPHA_EQUIP_SPIRIT_OK,
                            ALPHA_EQUIP_SPIRIT_INVALID,
                            ALPHA_EQUIP_SPIRIT_NO_MATERIAL,
                            ALPHA_SOUL_MATERIAL_MAX,
                            ALPHA_EQUIP_ALPHA_RANK_UP_OK,
                            ALPHA_EQUIP_ALPHA_RANK_UP_FAILED,
                            ALPHA_EQUIP_ALPHA_RANK_UP_INVALID,
                            ALPHA_EQUIP_ALPHA_RANK_UP_NO_MATERIAL,
                            ALPHA_EQUIP_ALPHA_RANK_MATERIAL,
                            ALPHA_EQUIP_ALPHA_RANK_SCROLL,
                            ALPHA_EQUIP_REINFORCE_OK,
                            ALPHA_EQUIP_REINFORCE_INVALID,
                            ALPHA_EQUIP_REINFORCE_LEVEL_CAP,
                            ALPHA_EQUIP_REINFORCE_NO_MATERIAL,
                            ALPHA_EQUIP_REINFORCE_FAILED,
                            item_counts, item_deletes, drain_pushes,
                            ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL,
                            ALPHA_EQUIP_DIAMOND_QUALITY_STARS,
                            ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
                            ALPHA_EQUIP_SWORD_2, ALPHA_EQUIP_CHIP,
                            ALPHA_EQUIP_SWORD_CHIP,
                            ALPHA_EQUIP_SHIELD_CHIP,
                            ALPHA_EQUIP_TOTEM, ALPHA_EQUIP_MINI,
                            ALPHA_EQUIP_SWORD_ATTRS,
                            ALPHA_EQUIP_SHIELD_ATTRS,
                            ALPHA_EQUIP_INLAY_OK,
                            ALPHA_EQUIP_INLAY_BAD_DIAMOND,
                            ALPHA_EQUIP_UP_OK,
                            ALPHA_EQUIP_UP_INVALID,
                            ALPHA_EQUIP_UP_NO_ITEM,
                            ALPHA_EQUIP_UP_BAD_TYPE,
                            ALPHA_EQUIP_UP_BAD_SLOT,
                            ALPHA_EQUIP_UP_FAILED,
                            ALPHA_EQUIP_DOWN_OK,
                            ALPHA_EQUIP_DOWN_INVALID,
                            ALPHA_EQUIP_DOWN_NO_ITEM,
                            ALPHA_EQUIP_DOWN_FAILED,
                            ALPHA_GER_TYPE, ALPHA_GER_ATTR_ATTACK,
                            ALPHA_GER_ATTR_HP, SC_ALPHA_GER_UPDATE,
                            ALPHA_GER_ENORMOUS_MATERIAL_500,
                            ALPHA_GER_ENORMOUS_MATERIAL_10000,
                            ALPHA_GER_ENORMOUS_WRONG_MATERIAL,
                            ALPHA_GER_ENORMOUS_MAX_LEVEL,
                            ALPHA_GER_ENORMOUS_MAX_EXP,
                            read_karos_self,
                            KAROS_PLANE_SPEED, KAROS_PLANE_BLOOD,
                            KAROS_PLAYER_TYPE_ATTACKER, KAROS_ATTACKER_POS,
                            KAROS_DEFENDER_POS,
                            CMD_KAROS_MOVE, CMD_KAROS_MOVE_STOP,
                            KAROS_MOVE_OK, KAROS_MOVE_MINE, KAROS_MOVE_REFUSED,
                            KAROS_TRAVEL_WAIT, KAROS_COLLECT_WAIT,
                            KAROS_GAS_PER_SECOND, KAROS_AIRCRAFT_ID, CMD_KAROS_MINE_DETAIL,
                            CMD_KAROS_RANK, KAROS_RANK_SEASON_NOW,
                            read_karos_rank_row,
                            read_carlos_player_row,
                            read_karos_update, SC_KAROS_SELF, SC_KAROS_UPDATE,
                            read_family_row, read_karos_info, read_fight_block,
                            read_karos_war_info, read_carlos_player_row,
                            CMD_TALK_WORLD, CMD_TALK_LIST, TALK_CHANNEL_WORLD,
                            read_talk_row,
                            CMD_BOX_SHOP, CMD_BOX_SHOP_INFO, CMD_BOX_GET_COUNT,
                            CMD_BOX_FREE_INFO, CMD_BOX_FREE_OPEN,
                            CMD_BOX_ITEM, CMD_BOX_ITEM_MULTI, CMD_BOX_SHOPBOXDETAIL,
                            BOX_SPIRIT, BOX_SPIRIT_EQUIP, BOX_TRAINER_EQUIP,
                            BOX_ITEM_SPIRIT, BOX_ITEM_SPIRIT_EQUIP,
                            BOX_ITEM_TRAINER_EQUIP, BOX_COIN_1000,
                            BOX_EQUIP_STAR1, BOX_SPIRIT_EGG_7,
                            box_shop_info, box_get_count, box_free_info,
                            box_free_open, box_shop, box_item, box_item_multi,
                            box_shopboxdetail, box_shop_view, box_shop_refresh,
                            box_shop_get, box_free_get, local_day_end,
                            box_item_meta, box_general_meta,
                            CMD_BOX_TICKET_INFO, CMD_BOX_TICKET_SHOP,
                            SC_ROLE_UPDATE_TICKET, TICKET_COST_ONE,
                            TICKET_COST_TEN, box_ticket_info, box_ticket_shop,
                            CMD_ACTIVITY_GET_LIST, CMD_ACTIVITY_ENERGY,
                            CMD_ROLE_GET_ENERGY, CMD_ROLE_MULTI_BUY_ENERGY,
                            activity_list, activity_energy, role_get_energy,
                            role_multi_buy_energy,
                            pkq_book_bit_flag, pkq_book_set_bit_flag,
                            maintask_bit_flag, maintask_set_bit_flag,
                            CMD_MAINTASK_INFO, CMD_MAINTASK_DRAW,
                            SC_MAINTASK_INFO,
                            home_task_info, home_bounty_info, read_home_task_row,
                            home_task_operate, home_cirrus_info,
                            home_cirrus_fight, home_cirrus_operate,
                            home_exchange, SC_HOME_TASK_INFO,
                            SC_ROLE_UPDATE_HOMELAND)

REWARD = 5000
# xml/chapter/chapter_1006: every dungeon of the chapter that xml/dojangchapter's
# root `unlockchapterid` names. Phase 10 inserts these as three-star clears.
CHAPTER_6_DUNGEONS = (30051, 30052, 30053, 30054, 30055, 30056, 30057, 30058)
# Must track kSchemaVersion in src/repository.cpp: phase 6 asserts that a v1
# database ends up stamped with exactly this.
SCHEMA_VERSION = 77


def wait_for_port(port: int, timeout: float = 10.0) -> bool:
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=0.5):
                return True
        except OSError:
            time.sleep(0.1)
    return False


class Server:
    def __init__(self, binary: str, port: int, db: str):
        self.binary = binary
        self.port = port
        self.db = db
        self.proc: subprocess.Popen | None = None

    def start(self, env: dict[str, str] | None = None) -> None:
        if self.proc is not None and self.proc.poll() is None:
            self.stop()
        full_env = dict(os.environ)
        full_env.update(env or {})
        self.proc = subprocess.Popen(
            [self.binary, "--port", str(self.port), "--http-ports", str(self.port + 100),
             "--advertise-ip", "127.0.0.1", "--db", self.db],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=full_env)
        if not wait_for_port(self.port) or self.proc.poll() is not None:
            raise RuntimeError(f"server did not listen on {self.port}")

    def kill(self) -> None:
        """SIGKILL: no shutdown hooks, no autosave, only what the handler wrote."""
        if self.proc is None:
            return
        self.proc.kill()
        self.proc.wait(timeout=10)
        self.proc = None

    def stop(self) -> None:
        if self.proc is None:
            return
        self.proc.send_signal(signal.SIGTERM)
        try:
            self.proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait(timeout=10)
        self.proc = None


CMD_GER_INFO = 0x28A1
CMD_GER_EAT = 0x28B6
CMD_GER_UP_RANK = 0x28B8
CMD_GER_SECOND_UP_RANK = 0x28F8
SC_GER_SECOND_UP_RANK = 0x28F9
CMD_GER_SECOND_TRANSMIGRATION = 0x28FC
SC_GER_SECOND_TRANSMIGRATION = 0x28FD
CMD_GER_BATCH_UPRANK = 0x28FA
SC_GER_BATCH_UPRANK = 0x28FB
CMD_GER_PINKGER_UP_RANK = 0x35E9
SC_GER_PINKGER_UP_RANK = 0x35EA
CMD_GER2_EXCHANGE = 0x47E7
SC_GER2_EXCHANGE = 0x47E8
CMD_GER_CRYSTAL_INFO = 0x533A
SC_GER_CRYSTAL_INFO = 0x533B
CMD_GER_CRYSTAL_UPLEVEL = 0x5335
SC_GER_CRYSTAL_UPLEVEL = 0x5336
CMD_GER_CRYSTAL_UPRANK = 0x5337
SC_GER_CRYSTAL_UPRANK = 0x5338
CMD_SOUL_EQUIP_EXTRA_Z_ATTR = 0x60ED
SC_SOUL_EQUIP_EXTRA_Z_ATTR = 0x60EE
# 资质: upgrade 0x2900 -> 0x2901, preview 0x2902 -> 0x2903.
CMD_ROLE_CAN_TRANSMIGRATION = 0x27B7
CMD_ROLE_DO_TRANSMIGRATION = 0x27B5
SC_ROLE_UPDATE_LEVEL = 0x277B
SC_ROLE_UPDATE_EXP = 0x277C


def exp_to_next(level: int) -> int:
    """Mirror ExpToNext in src/catalog.cpp (llround(16 * L^1.85))."""
    return int(math.floor(16.0 * (float(level) ** 1.85) + 0.5))
CMD_GER_UP_INTELLIGENCE = 0x2900
CMD_GER_INTELLIGENCE_PREVIEW = 0x2902
# 家园 (schema v29): cs_home_info 0x5141 -> 0x5142, cs_home_build 0x5143 -> 0x5144.
CMD_HOME_INFO = 0x5141
CMD_HOME_BUILD = 0x5143
# 家园种植 (schema v30): 0x4eed info, 0x4ef7 seed, 0x4ef5 harvest, 0x4ef3 uproot.
CMD_HOMESTEAD_INFO = 0x4EED
CMD_HOMESTEAD_SEEDING = 0x4EF7
CMD_HOMESTEAD_HARVEST = 0x4EF5
CMD_HOMESTEAD_UNLOCK_MACHINE = 0x4EF1
CMD_HOMESTEAD_FRIEND_INFO = 0x4EEF
CMD_HOMESTEAD_CHANGE_GER = 0x4EFA
CMD_HOMESTEAD_MATING = 0x4EFC
CMD_HOMESTEAD_COMPOSE = 0x4F09
CMD_HOMESTEAD_COMPOSE_LIST = 0x4F0B
SC_HOMESTEAD_ERROR = 0x4EEC
SC_HOMESTEAD_UPDATE_MACHINE = 0x4EF9
HOME_SEED_ITEM = 30005
HOME_ERR_NOT_NEXT = 2
GER_INTELLIGENCE_ITEM = 20326      # 资质道具, ten per upgrade
GER_INTELLIGENCE_EXP_ITEM = 20328  # 资质经验道具, exp_addition 10000 (= x2.0)


def ger_records(client: "Client") -> list[dict]:
    """All spirit records from cs_ger_info (the 78-byte copyData layout)."""
    r = Reader(client.call(CMD_GER_INFO).payload)
    r.u16(); r.u16()
    records = [read_ger_record(r) for _ in range(r.u16())]
    assert r.pos == len(r.data)
    return records


def ger_row(client: "Client") -> tuple[int, int, int, int]:
    """(uid, level, exp, star) of the role's first spirit from cs_ger_info.

    GerData::copyData order: u64 uid, u16 typeID, u16 star, u16 level, u64 attack,
    u64 hp, u128 fightPower, u64 exp, u64 proMean, awake rows, damage rows,
    u32 skinID, u32 speed, u8 artifactLevel, u8 intelligenceLv,
    u64 intelligenceExp, destiny rows.  See read_ger_record in vertical_slice.py.
    """
    r = Reader(client.call(CMD_GER_INFO).payload)
    r.u16(); r.u16()
    count = r.u16()
    if count == 0:
        return 0, 0, 0, 0
    uid = r.u64()
    r.u16()                      # typeID
    star = r.u16()
    level = r.u16()
    r.u64(); r.u64(); r.u128()   # attack, hp, fightPower
    exp = r.u64()
    return uid, level, exp, star


def login(port: int, account: str) -> Client:
    client = Client(port)
    client.call(CMD_VERSION)
    raw = account.encode()
    client.call(CMD_LOGIN, struct.pack(">H", len(raw)) + raw)
    return client


def damage_of(client: Client) -> int:
    client.pushes.clear()
    client.call(CMD_NANM_OPEN)
    client.call(CMD_BATTLE_PROGRESS)  # flush the pushes cs_nanm_open queued
    sync = next((p for p in client.pushes if p.cmd == 0x3084), None)
    return Reader(sync.payload).u64() if sync is not None else 0


def season_end(client: Client) -> int:
    """Read the season end time out of the sc_nanm_open (0x3072) reply."""
    reply = Reader(client.call(CMD_NANM_OPEN).payload)
    reply.u8()   # state
    reply.u32()  # boss ger type
    reply.u64()  # boss max hp
    reply.u16()  # boss level
    reply.u8(); reply.u16(); reply.u8()
    return reply.u32()


def karos_rank_board(client: Client, season: int = KAROS_RANK_SEASON_NOW) -> dict:
    """sc_carlos_rank_list 0x3a02: status, season, two unused u32, n rows, self."""
    r = Reader(client.call(CMD_KAROS_RANK, bytes([season])).payload)
    status, seen_season = r.u8(), r.u8()
    year, season_no = r.u32(), r.u32()
    rows = [read_karos_rank_row(r) for _ in range(r.u16())]
    self_row = read_karos_rank_row(r)
    return {"status": status, "season": seen_season, "year": year,
            "season_no": season_no, "rows": rows, "self": self_row, "reader": r}


def bag_items(client: Client) -> list[tuple[int, int]]:
    r = Reader(client.call(CMD_ITEM_BAG).payload)
    r.u16(); r.u16()
    totals: dict[int, int] = {}
    order: list[int] = []
    for _ in range(r.u16()):
        r.u64()
        item_id = r.u16(); r.u16(); r.u8(); count = r.u32()
        r.u32(); r.u32(); r.u8(); r.u8(); r.u8(); r.u16()
        skip_item_tail(r)
        if item_id not in totals:
            order.append(item_id)
            totals[item_id] = 0
        totals[item_id] += count
    return [(item_id, totals[item_id]) for item_id in order]


def read_collect_unit(r: Reader) -> tuple[int, int, int, int, int]:
    """One p_collect_unit: u32 taskID, u32 finish, u8 state, u8 type, u8 tag."""
    return (r.u32(), r.u32(), r.u8(), r.u8(), r.u8())


def gerbook_task_rows(r: Reader) -> list[tuple[int, int, int, int]]:
    """The (task id, finish, target, claimed) rows of sc_gerBook_task 0x5AA9.

    Each row is followed by the task's p_reward_info2 (five u32 counters, an item
    list of 7-byte rows and a ger list of 3 x u16), which the claim phases read
    themselves; this helper is only for the list-level assertions.
    """
    rows = []
    for _ in range(r.u16()):
        task_id, finish, target = r.u16(), r.u16(), r.u16()
        claimed = r.u8()
        for _ in range(5):
            r.u32()
        for _ in range(r.u16()):
            r.u16(); r.u16(); r.u8(); r.u16()
        for _ in range(r.u16()):
            r.u16(); r.u16(); r.u16()
        rows.append((task_id, finish, target, claimed))
    return rows


def gerbook_info_tab(client, tab: int):
    """cs_gerBook_info for one tab -> (rows, red_tabs).

    Row layout is {u32 gerID, u16 rank, u32 obtainTime, u16 source, u8 red}.
    """
    r = Reader(client.call(CMD_GER_BOOK_INFO, struct.pack(">BB", tab, 1)).payload)
    echo = r.u8()
    rows = [(r.u32(), r.u16(), r.u32(), r.u16(), r.u8())
            for _ in range(r.u16())]
    r.u8()  # firstEntry
    red_tabs = [r.u8() for _ in range(r.u16())]
    assert r.pos == len(r.data), "sc_gerBook_info trailing bytes"
    assert echo == tab, f"sc_gerBook_info echo {echo} != {tab}"
    return rows, red_tabs

def pokedex_tab_boxes(r: Reader) -> list[tuple[int, int, int, int, int]]:
    """Consume a 0x2D55 body after its tag echo and return the tab's box rows.

    sc_gather_manual_info_for_tag @0x1b8e09c reads `u8 tag`, `u16 n` manual units
    (u32 gerTypeID, u8 gerManual, u8 tag) and then `u16 m` collect units; only the
    collect list is returned because the boxes are what carries state.
    """
    for _ in range(r.u16()):
        r.u32(); r.u8(); r.u8()
    return [read_collect_unit(r) for _ in range(r.u16())]


# The v1 layout: exactly what the server created before schema versioning
# existed (no energy_updated_at, no user_version stamp). Phase 6 builds a
# database in this shape and expects the binary to upgrade it in place.
LEGACY_SCHEMA = """
CREATE TABLE account(id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL UNIQUE,
  token TEXT NOT NULL, created_at INTEGER NOT NULL DEFAULT (strftime('%s','now')));
CREATE TABLE role(id INTEGER PRIMARY KEY AUTOINCREMENT, account_id INTEGER NOT NULL,
  name TEXT NOT NULL, level INTEGER NOT NULL DEFAULT 1, exp INTEGER NOT NULL DEFAULT 0,
  gold INTEGER NOT NULL DEFAULT 0, diamond INTEGER NOT NULL DEFAULT 0,
  energy INTEGER NOT NULL DEFAULT 120, highest_stage INTEGER NOT NULL DEFAULT 0);
CREATE TABLE ger(id INTEGER PRIMARY KEY AUTOINCREMENT, role_id INTEGER NOT NULL,
  type_id INTEGER NOT NULL, star INTEGER NOT NULL DEFAULT 0,
  level INTEGER NOT NULL DEFAULT 1, exp INTEGER NOT NULL DEFAULT 0);
CREATE TABLE item(id INTEGER PRIMARY KEY AUTOINCREMENT, role_id INTEGER NOT NULL,
  item_id INTEGER NOT NULL, count INTEGER NOT NULL DEFAULT 0, UNIQUE(role_id, item_id));
CREATE TABLE battle_log(id INTEGER PRIMARY KEY AUTOINCREMENT, role_id INTEGER NOT NULL,
  stage_id INTEGER NOT NULL, seed INTEGER NOT NULL, win INTEGER NOT NULL,
  created_at INTEGER NOT NULL DEFAULT (strftime('%s','now')));
CREATE TABLE world_boss(role_id INTEGER PRIMARY KEY, name TEXT NOT NULL,
  damage INTEGER NOT NULL DEFAULT 0, claimed INTEGER NOT NULL DEFAULT 0);
CREATE TABLE world_boss_season(id INTEGER PRIMARY KEY CHECK(id = 1),
  end_time INTEGER NOT NULL, last_hitter_role_id INTEGER NOT NULL DEFAULT 0);
"""


def report_rows(client: Client) -> list[tuple[str, int]]:
    last = client.call(CMD_NANM_LAST_INFO)
    if last.cmd != CMD_NANM_LAST_INFO_WIN:
        return []
    r = Reader(last.payload)
    r.u16(); r.u32(); r.u64()
    rows = [(r.string(), r.u64()) for _ in range(r.u16())]
    return rows


def dungeon_clear_row(db: str, account: str, dungeon_id: int) -> tuple[int, int] | None:
    """The persisted star rating, read straight out of the database."""
    con = sqlite3.connect(db)
    try:
        return con.execute(
            "SELECT d.stars, d.best_rounds FROM dungeon_clear d "
            "JOIN role r ON r.id = d.role_id WHERE r.name = ? AND d.dungeon_id = ?",
            (account, dungeon_id)).fetchone()
    finally:
        con.close()


def elite_rank(client: "Client", dungeon_id: int) -> int | None:
    """rank of one special dungeon from cs_battle_elite (0x27FE -> 0x2800)."""
    r = Reader(client.call(CMD_BATTLE_ELITE).payload)
    for _ in range(r.u16()):
        r.u16()  # chapterID
        entry_id = r.u16()
        rank = r.u8()
        for _ in range(5):
            r.u32()
        for _ in range(r.u16()):
            r.u16(); r.u16(); r.u8(); r.u16()
        r.u16()  # ger list
        if entry_id == dungeon_id:
            return rank
    return None


def battle_info_rest(client: "Client", chapter_id: int, dungeon_id: int) -> int | None:
    """restTimes of one dungeon from cs_battle_info (PM_BattleInfo.updateInfo)."""
    r = Reader(client.call(CMD_BATTLE_INFO, struct.pack(">BH", 1, chapter_id)).payload)
    r.u8(); r.u16(); r.u8()
    found = None
    for _ in range(r.u16()):
        entry_id = r.u16()
        rest = r.u16()
        r.u8(); r.u16()
        if entry_id == dungeon_id:
            found = rest
    return found


def battle_info_star_rewarded(client: "Client", chapter_id: int) -> int:
    """starRewarded bitmask from cs_battle_info (last u16 after totalDungeon)."""
    r = Reader(client.call(CMD_BATTLE_INFO, struct.pack(">BH", 1, chapter_id)).payload)
    r.u8(); r.u16(); r.u8()
    for _ in range(r.u16()):
        r.u16(); r.u16(); r.u8(); r.u16()
    r.u16()  # totalDungeon
    return r.u16()


def claim(client: Client) -> tuple[int, int, int]:
    r = Reader(client.call(CMD_NANM_GET_REWARD).payload)
    status, icons = r.u8(), r.u16()
    return status, icons, read_gold(client)


def step(name: str, ok: bool, detail: str = "") -> bool:
    print(f"  [{'PASS' if ok else 'FAIL'}] {name}{(' — ' + detail) if detail else ''}")
    return ok


# Port 12381 is the demo server the phone talks to; its database carries the
# curated state. This script creates and deletes roles, so it must never run there.
LIVE_PORT = 12381


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=12387)
    parser.add_argument("--db", default="/tmp/pkq-persist.db")
    parser.add_argument("--binary",
                        default=os.path.join(os.path.dirname(os.path.dirname(
                            os.path.abspath(__file__))), "build", "pkq-server"))
    parser.add_argument("--account", default=None)
    args = parser.parse_args()
    if int(args.port) == LIVE_PORT:
        parser.error(f"refusing to run against port {LIVE_PORT} (the phone's server)")

    # A leftover -wal/-shm from an earlier aborted run refers to a database file
    # this script is about to delete; sqlite then refuses to open the fresh one.
    for suffix in ("", "-wal", "-shm"):
        if os.path.exists(args.db + suffix):
            os.remove(args.db + suffix)
    account = args.account or f"persist{int(time.time()) % 100000}"
    server = Server(args.binary, args.port, args.db)
    failures = 0
    try:
        print(f"phase 1: fight + claim as {account}")
        server.start()
        client = login(args.port, account)
        client.call(CMD_NANM_FIGHT)
        damage_1 = damage_of(client)
        end_1 = season_end(client)
        gold_before = read_gold(client)
        status_1, icons_1, gold_after = claim(client)
        rows_1 = report_rows(client)
        client.close()
        # The damage is the battle engine's output, so the check only pins that
        # it is non-zero and that every frame reports the same value.
        failures += not step("cs_nanm_fight recorded damage", damage_1 > 0,
                             f"damage={damage_1}")
        failures += not step("first claim pays the reward",
                             status_1 == 1 and icons_1 == 1 and gold_after - gold_before == REWARD,
                             f"status={status_1} icons={icons_1} "
                             f"gold {gold_before} -> {gold_after}")
        failures += not step("report lists the fighter",
                             len(rows_1) == 1 and rows_1[0][1] == damage_1, f"rows={rows_1}")

        server.stop()
        print("phase 2: restart on the same db")
        server.start()
        client = login(args.port, account)
        gold_restored = read_gold(client)
        damage_2 = damage_of(client)
        end_2 = season_end(client)
        rows_2 = report_rows(client)
        status_2, icons_2, gold_2 = claim(client)
        client.close()
        failures += not step("role gold survived the restart", gold_restored == gold_after,
                             f"gold {gold_after} -> {gold_restored}")
        failures += not step("leaderboard survived the restart", damage_2 == damage_1,
                             f"damage {damage_1} -> {damage_2}")
        failures += not step("report still lists the fighter", rows_2 == rows_1,
                             f"rows={rows_2}")
        failures += not step("second claim is refused after the restart",
                             status_2 == 1 and icons_2 == 0 and gold_2 == gold_restored,
                             f"status={status_2} icons={icons_2} "
                             f"gold {gold_restored} -> {gold_2}")
        failures += not step("season end time survived the restart", end_2 == end_1,
                             f"end {end_1} -> {end_2}")

        print("phase 3: a second role takes 最后一击, then a restart")
        rival = account + "_b"
        client = login(args.port, account)
        client.call(CMD_NANM_FIGHT)      # the owner fights again, damage grows
        rival_client = login(args.port, rival)
        rival_client.call(CMD_NANM_FIGHT)  # ... and then the rival fights last
        rival_client.close()
        rows_before = report_rows(client)
        # Fights now pay damage/10 gold (kNanmGoldPerDamage), so the rollover
        # check below has to compare against the balance after this fight.
        gold_3 = read_gold(client)
        client.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        rows_after = report_rows(client)
        end_3 = season_end(client)
        client.close()
        failures += not step("最后一击 is the role that fought last",
                             len(rows_before) == 2 and rows_before[0][0] == rival,
                             f"rows={rows_before}")
        failures += not step("最后一击 survived the restart", rows_after == rows_before,
                             f"rows {rows_before} -> {rows_after}")
        failures += not step("third restart kept the season end time", end_3 == end_1,
                             f"end {end_1} -> {end_3}")

        print("phase 4: PKQ_NANM_RESET=1 rolls the season")
        server.stop()
        server.start({"PKQ_NANM_RESET": "1"})
        client = login(args.port, account)
        rows_reset = report_rows(client)
        end_4 = season_end(client)
        gold_reset = read_gold(client)
        client.close()
        failures += not step("rollover clears the board", rows_reset == [], f"rows={rows_reset}")
        # A rollover rebuilds the deadline from the wall clock, so comparing it
        # with now is what proves the season really restarted.
        failures += not step("rollover starts a new hour",
                             abs(end_4 - (time.time() + 3600)) <= 10,
                             f"end {end_1} -> {end_4} now={int(time.time())}")
        failures += not step("rollover keeps gold", gold_reset == gold_3,
                             f"gold {gold_3} -> {gold_reset}")

        print("phase 5: bag, energy and dungeon progress survive a restart")
        server.stop()
        server.start()
        client = login(args.port, account)
        before = role_snapshot(client)
        bag_before = bag_items(client)
        # highest_stage lives in the login reply (WriteRoleSummary), not in the
        # 62-field role snapshot: that frame ends at setCandyCoin.
        stage_before = login_summary(client, account)["highest_stage"]
        # Chapter 1001 has two dungeons. Clearing both costs one energy each,
        # 30001 unlocks 30002 (its activeneedpass) and the chapter completion is
        # what moves highest_stage, so two fights move every field M7 has to keep.
        codes = []
        for dungeon_id in (DUNGEON_1, DUNGEON_2):
            codes.append(Reader(client.call(
                CMD_BATTLE_CHALLENGE,
                struct.pack(">BH", 1, dungeon_id)).payload).u8())
        after_fight = role_snapshot(client)
        stage_after = login_summary(client, account)["highest_stage"]
        bag_after_fight = bag_items(client)
        # The ratings land in dungeon_clear and in the perfect list of the next
        # sc_battle_progress.
        clears = [dungeon_clear_row(args.db, account, dungeon_id)
                  for dungeon_id in (DUNGEON_1, DUNGEON_2)]
        progress_after_fight = battle_progress(client)
        # Claim chapter 1001's star box (reward 10101: 10000 金币, 100 徽章,
        # 100 钻石, 3 装备神石). The claimed bit has to survive the restart and
        # a second claim must stay refused. The two fights already paid their own
        # coin, so the claim delta is measured from right before it.
        coin_before_claim = role_snapshot(client)["coin"]
        diamond_before_claim = role_snapshot(client)["gold"]
        badge_before_claim = role_snapshot(client)["badge"]
        box = Reader(client.call(CMD_BATTLE_STAR_REWARD,
                                 struct.pack(">HH", CHAPTER_ID, 1)).payload)
        box_status = box.u8()
        box_state = box.u16()
        box_rows = box.u16()
        box_coin = box.u32()
        box.u32()  # role exp
        box.u32()  # ger exp
        box_gold = box.u32()
        box_badge = box.u32()  # 徽章 (currency 3): the box pays 20006 next to 20007/20008
        box_items = [(box.u16(), box.u16(), box.u8(), box.u16()) for _ in range(box.u16())]
        box_gers = box.u16()
        bag_after_claim = bag_items(client)
        coin_after_claim = role_snapshot(client)["coin"]
        diamond_after_claim = role_snapshot(client)["gold"]
        badge_after_claim = role_snapshot(client)["badge"]
        progress_after_claim = battle_progress(client)
        # The chapter's boss box (30002) is separate: it pays 500000 coin and
        # eight stacks once, and its state moves from 4 (claimable) to 5
        # (claimed) in sc_battle_progress.
        coin_before_boss = role_snapshot(client)["coin"]
        bag_before_boss = dict(bag_items(client))
        boss = Reader(client.call(CMD_BATTLE_OBTAIN_BOSS_REWARD,
                                  struct.pack(">BHH", 1, CHAPTER_ID, DUNGEON_2)).payload)
        boss_status, boss_flag = boss.u8(), boss.u8()
        boss.u16(); boss.u16()
        boss_rows = boss.u16()
        boss_coin, boss_role_exp, boss_ger_exp, boss_gold, boss_reputation = (
            boss.u32(), boss.u32(), boss.u32(), boss.u32(), boss.u32())
        boss_items = [(boss.u16(), boss.u16(), boss.u8(), boss.u16())
                      for _ in range(boss.u16())]
        boss_gers = boss.u16()
        boss_frame_bytes = len(boss.data)
        bag_after_boss = bag_items(client)
        coin_after_boss = role_snapshot(client)["coin"]
        progress_after_boss = battle_progress(client)
        client.close()
        failures += not step(
            "the star box paid 10101 and marked chapter 1 claimed",
            box_status == 1 and box_state == 1 and box_rows == 1
            and box_coin == 10000 and box_gold == 100
            and box_badge == 100
            and box_items == [(20002, 0, 0, 3)] and box_gers == 0
            and coin_after_claim == coin_before_claim + 10000
            and diamond_after_claim == diamond_before_claim + 100
            and badge_after_claim == badge_before_claim + 100
            and dict(bag_after_claim).get(20006) is None
            and progress_after_claim[2] == [(CHAPTER_ID, 6, 1, 4)],
            f"status={box_status} coin={box_coin} gold={box_gold} badge={box_badge} "
            f"items={box_items} role coin={coin_after_claim} "
            f"diamond={diamond_after_claim} badge={badge_after_claim} "
            f"rewards={progress_after_claim[2]}")
        failures += not step(
            "two cleared dungeons cost 2 energy and complete chapter 1",
            codes == [1, 1] and after_fight["energy"] == before["energy"] - 2
            and stage_after == stage_before + 1,
            f"status={codes} energy {before['energy']} -> {after_fight['energy']} "
            f"stage {stage_before} -> {stage_after}")
        failures += not step(
            "the clears earned 1-3 stars each and they were saved",
            all(clear is not None and 1 <= clear[0] <= 3 and clear[1] >= 1
                for clear in clears),
            f"dungeon_clear={clears}")
        failures += not step(
            "both dungeons are in the perfect list",
            progress_after_fight[1] == [DUNGEON_1, DUNGEON_2],
            f"perfect={progress_after_fight[1]} clears={clears}")
        failures += not step(
            "the boss box paid 500000 coin and eight stacks",
            boss_status == 1 and boss_flag == 1 and boss_rows == 1
            and boss_coin == 500000 and boss_role_exp == 0 and boss_ger_exp == 0
            and boss_gold == 0 and boss_reputation == 0
            and boss_items == [
                (10313, 0, 0, 1), (10314, 0, 0, 1), (10315, 0, 0, 1),
                (10316, 0, 0, 1), (10317, 0, 0, 1), (10318, 0, 0, 1),
                (20072, 0, 0, 60), (20073, 0, 0, 60)]
            and boss_gers == 0 and boss.pos == boss_frame_bytes
            and coin_after_boss == coin_before_boss + 500000
            and dict(bag_after_boss).get(20072) == dict(bag_before_boss).get(20072, 0) + 60
            and dict(bag_after_boss).get(10313) == dict(bag_before_boss).get(10313, 0) + 1
            and progress_after_boss[2] == [(CHAPTER_ID, 6, 1, 5)],
            f"status={boss_status}/{boss_flag} rows={boss_rows} coin={boss_coin} "
            f"items={boss_items} gers={boss_gers} pos={boss.pos}/{boss_frame_bytes} "
            f"coin {coin_before_boss} -> {coin_after_boss} "
            f"rewards={progress_after_boss[2]}")
        server.stop()
        server.start()
        client = login(args.port, account)
        stored = role_snapshot(client)
        bag_stored = bag_items(client)
        progress_stored = battle_progress(client)
        rewarded_stored = battle_info_star_rewarded(client, CHAPTER_ID)
        clears_stored = [dungeon_clear_row(args.db, account, dungeon_id)
                         for dungeon_id in (DUNGEON_1, DUNGEON_2)]
        # Claiming again must be refused after the restart; do it while the
        # session is still open.
        again = Reader(client.call(CMD_BATTLE_STAR_REWARD,
                                   struct.pack(">HH", CHAPTER_ID, 1)).payload).u8()
        again_boss = Reader(client.call(CMD_BATTLE_OBTAIN_BOSS_REWARD,
                                        struct.pack(">BHH", 1, CHAPTER_ID,
                                                    DUNGEON_2)).payload).u8()
        coin_after_restart = role_snapshot(client)["coin"]
        stage_stored = login_summary(client, account)["highest_stage"]
        client.close()
        failures += not step("stars survived the restart",
                             clears_stored == clears
                             and progress_stored[1] == progress_after_fight[1]
                             and progress_stored[2] == progress_after_boss[2],
                             f"dungeon_clear {clears} -> {clears_stored} "
                             f"perfect {progress_after_fight[1]} -> {progress_stored[1]} "
                             f"rewards {progress_after_boss[2]} -> {progress_stored[2]}")
        failures += not step(
            "chapter 2 frontier survived the restart",
            progress_stored[0] == [(1, DUNGEON_3, CHAPTER_2_ID, 0),
                                   (2, HARD_DUNGEON_1, 2001, 0),
                                   (4, ISLAND_DUNGEON_1, 3001, 0)]
            and progress_stored[3] == 0,
            f"rows={progress_stored[0]} hint={progress_stored[3]}")
        failures += not step("energy survived the restart",
                             stored["energy"] == after_fight["energy"],
                             f"energy {after_fight['energy']} -> {stored['energy']}")
        failures += not step("highest stage survived the restart",
                             stage_stored == stage_after,
                             f"stage {stage_after} -> {stage_stored}")
        failures += not step("bag survived the restart",
                             dict(bag_stored) == dict(bag_after_boss),
                             f"items {bag_after_boss} -> {bag_stored}")
        failures += not step(
            "the claimed boxes survived the restart",
            stored["coin"] == coin_after_boss
            and stored["gold"] == diamond_after_claim
            and rewarded_stored == 1,
            f"coin {coin_after_boss} -> {stored['coin']} "
            f"diamond {diamond_after_claim} -> {stored['gold']} "
            f"battle_info starRewarded={rewarded_stored}")
        failures += not step("a claimed box cannot be claimed again after a restart",
                             again == 2 and coin_after_restart == coin_after_boss,
                             f"status={again} coin {coin_after_boss} -> {coin_after_restart}")
        failures += not step("a claimed boss box cannot be claimed again after a restart",
                             again_boss == 2 and coin_after_restart == coin_after_boss,
                             f"status={again_boss} coin {coin_after_boss} -> "
                             f"{coin_after_restart}")

        print("phase 5b: daily attempts are capped, resettable and daily")
        con = sqlite3.connect(args.db)
        role_id = con.execute("SELECT id FROM role WHERE name=?", (account,)).fetchone()[0]
        used = con.execute(
            "SELECT used FROM dungeon_attempt WHERE role_id=? AND dungeon_id=?",
            (role_id, DUNGEON_1)).fetchone()
        con.execute("UPDATE dungeon_attempt SET used=30 WHERE role_id=? AND dungeon_id=?",
                    (role_id, DUNGEON_1))
        con.commit()
        con.close()
        failures += not step("the two clears were counted in dungeon_attempt",
                             used is not None and used[0] == 1, f"used={used}")
        server.stop()
        server.start()
        client = login(args.port, account)
        code = Reader(client.call(CMD_BATTLE_CHALLENGE,
                                  struct.pack(">BH", 1, DUNGEON_1)).payload).u8()
        rest = battle_info_rest(client, CHAPTER_ID, DUNGEON_1)
        failures += not step("a used-up dungeon refuses the challenge",
                             code == 2 and rest == 0, f"status={code} rest={rest}")
        gold_before_reset = read_gold(client)
        r = Reader(client.call(CMD_BATTLE_RESET_DUNGEON,
                               struct.pack(">BH", 1, DUNGEON_1)).payload)
        reset_status, reset_echo = r.u8(), r.u16()
        rest_after = battle_info_rest(client, CHAPTER_ID, DUNGEON_1)
        failures += not step(
            "the reset refills the day for 1000 coin",
            reset_status == 1 and reset_echo == DUNGEON_1 and rest_after == 30
            and read_gold(client) == gold_before_reset - 1000,
            f"status={reset_status} echo={reset_echo} rest={rest_after} "
            f"coin {gold_before_reset} -> {read_gold(client)}")
        client.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        rest_restart = battle_info_rest(client, CHAPTER_ID, DUNGEON_1)
        client.close()
        failures += not step("the reset survived the restart", rest_restart == 30,
                             f"rest={rest_restart}")
        con = sqlite3.connect(args.db)
        con.execute("UPDATE dungeon_attempt SET day=20000101 WHERE role_id=?", (role_id,))
        con.commit()
        con.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        rest_new_day = battle_info_rest(client, CHAPTER_ID, DUNGEON_1)
        client.close()
        failures += not step("a new day refills the attempts", rest_new_day == 30,
                             f"rest={rest_new_day}")
        client = login(args.port, account)
        failures += not step("the special dungeon list is served before the fight",
                             elite_rank(client, 11001) == 0,
                             f"rank={elite_rank(client, 11001)}")
        code = Reader(client.call(CMD_BATTLE_CHALLENGE,
                                  struct.pack(">BH", 1, 11001)).payload).u8()
        rank = elite_rank(client, 11001)
        failures += not step("an elite clear records its rank",
                             code == 1 and rank is not None and rank >= 1,
                             f"status={code} rank={rank}")
        client.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        rank_restart = elite_rank(client, 11001)
        client.close()
        failures += not step("the elite rank survived the restart", rank_restart == rank,
                             f"rank={rank_restart} want={rank}")

        print("phase 6: a v1 database migrates in place")
        legacy_path = args.db + ".legacy"
        if os.path.exists(legacy_path):
            os.remove(legacy_path)
        con = sqlite3.connect(legacy_path)
        con.executescript(LEGACY_SCHEMA)
        con.execute("INSERT INTO account(name, token) VALUES('legacyacc', 'tok')")
        con.execute("INSERT INTO role(account_id, name, level, gold, energy, highest_stage) "
                    "VALUES(1, '老角色', 7, 1234, 55, 3)")
        con.commit()
        con.close()
        server.stop()
        server.db = legacy_path
        server.start()
        # Read the row straight after the migration and before any login: the
        # first login starts the energy clock (RegenerateEnergy stamps
        # energy_updated_at when the column is 0), and the 1 Hz autosave then
        # persists it, so a post-login read races the tick.
        con = sqlite3.connect(legacy_path)
        version = con.execute("PRAGMA user_version").fetchone()[0]
        row = con.execute("SELECT name, level, gold, energy, highest_stage, "
                          "energy_updated_at FROM role").fetchone()
        con.close()
        client = login(args.port, "legacyacc")
        legacy_gold = read_gold(client)
        client.close()
        server.stop()
        os.remove(legacy_path)
        server.db = args.db
        failures += not step("legacy database lands on the current schema version",
                             version == SCHEMA_VERSION, f"user_version={version}")
        failures += not step("migration keeps the role row",
                             row == ("老角色", 7, 1234, 55, 3, 0), f"row={row}")
        failures += not step("login after migration reads the stored gold",
                             legacy_gold == 1234, f"gold={legacy_gold}")

        print("phase 7: offline energy regenerates from the wall clock")
        # The server is down here: the whole point is that the clock column
        # answers for the time the process did not run.
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET energy=10, "
                    "energy_updated_at=strftime('%s','now')-10800")  # 3h earlier
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        snapshot_three_hours = role_snapshot(client)
        three_hours = snapshot_three_hours["energy"]
        # 40/120 energy means the next point is due 360s after the last one the
        # role was credited for, so the countdown the top bar shows must be a
        # real timestamp in the future (0 would freeze the label at 00:00).
        next_energy = snapshot_three_hours["next_energy_time"]
        client.close()
        failures += not step("three offline hours refill 30 energy (360s each)",
                             three_hours == 40, f"energy={three_hours} want=40")
        failures += not step("the countdown points at the next 360s interval",
                             next_energy == 0 or next_energy > int(time.time()),
                             f"nextEnergyTime={next_energy} now={int(time.time())}")
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET energy=5, "
                    "energy_updated_at=strftime('%s','now')-100*3600")  # way back
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        capped = role_snapshot(client)["energy"]
        client.close()
        failures += not step("regeneration caps at the energy cap",
                             capped == 120, f"energy={capped} want=120")

        print("phase 8: a request's effect outlives SIGKILL")
        client = login(args.port, account)
        before = role_snapshot(client)
        stage_before = login_summary(client, account)["highest_stage"]
        bag_before = bag_items(client)
        clear_before = dungeon_clear_row(args.db, account, DUNGEON_1)
        # Two different handlers, both of which used to lean on the autosave:
        # cs_item_use (bag + spirit exp) and cs_battle_challenge (energy + stage).
        used = Reader(client.call(CMD_ITEM_USE,
                                  struct.pack(">IIQ", EXP_POTION, 1, 0)).payload).u8()
        # Phase 5 already completed chapter 1, so re-clearing DUNGEON_1 only pays
        # out again: energy and exp move, the stage number and stars do not.
        fight_code = Reader(client.call(CMD_BATTLE_CHALLENGE,
                                        struct.pack(">BH", 1, DUNGEON_1)).payload).u8()
        after = role_snapshot(client)
        stage_after = login_summary(client, account)["highest_stage"]
        bag_after = bag_items(client)
        clear_after = dungeon_clear_row(args.db, account, DUNGEON_1)
        # The energy refill is the third handler that must save inline: the bar,
        # the diamonds and the times counter all move in one request.
        buy_before = role_snapshot(client)
        r = Reader(client.call(CMD_ROLE_BUY_ENERGY, struct.pack(">B", 1)).payload)
        buy_status, buy_flag, buy_energy, buy_times = r.u8(), r.u8(), r.u16(), r.u16()
        buy_after = role_snapshot(client)
        # The shop counter is the fourth handler that must save inline: the
        # client asks for it with cs_shop_buy_num while loading, so a restart
        # that lost the row would hand out the BuyNum-1 goods a second time.
        shop_buy_before = role_snapshot(client)
        shop_status = shop_buy(client, SHOP_WEAPON_ID, SHOP_GOODS_WEAPON)
        shop_after = role_snapshot(client)
        # The mailbox is the fifth inline save. The row id has to survive too:
        # the client claims with the id it was handed, so a renumber would leave
        # a mail nobody can ever collect.
        mail_id = mail_grant(client, MAIL_BOX, MAIL_TID, MAIL_TEXT, MAIL_ITEM, MAIL_ITEM_COUNT)
        bag_mail_before = dict(bag_items(client))
        server.kill()
        server.start()
        client = login(args.port, account)
        stored = role_snapshot(client)
        stage_stored = login_summary(client, account)["highest_stage"]
        bag_stored = bag_items(client)
        shop_rows = shop_buy_num(client)
        shop_repeat = shop_buy(client, SHOP_WEAPON_ID, SHOP_GOODS_WEAPON)
        shop_stored = role_snapshot(client)
        mail_stored = mail_info(client, MAIL_BOX)
        mail_claim = mail_draw(client, mail_id)
        bag_mail_after = dict(bag_items(client))
        # cs_mail_delete is the other way a row disappears; it has to be as
        # durable as the claim, otherwise the mail reappears on the next login.
        deleted_id = mail_grant(client, MAIL_BOX, MAIL_TID, "delete me", 0, 0)
        delete_status = mail_delete(client, deleted_id)
        client.close()
        failures += not step("the potion was consumed and the stage was cleared",
                             used == 0 and fight_code == 1
                             and after["energy"] == before["energy"] - 1
                             and stage_after >= stage_before,
                             f"used={used} fight={fight_code} "
                             f"energy {before['energy']} -> {after['energy']} "
                             f"stage {stage_before} -> {stage_after}")
        failures += not step("SIGKILL keeps the bag (cs_item_use saved)",
                             bag_stored != bag_before
                             and dict(bag_stored).get(EXP_POTION, 0) ==
                             dict(bag_before).get(EXP_POTION, 0) - 1,
                             f"items {bag_before} -> {bag_stored}")
        # The refill above moves the bar again, so compare against its own
        # snapshot rather than the post-fight one.
        failures += not step("SIGKILL keeps energy and stage (cs_battle_challenge saved)",
                             stored["energy"] == buy_after["energy"]
                             and stage_stored == stage_after
                             and stored["exp"] == after["exp"],
                             f"energy {after['energy']}->{buy_after['energy']}->{stored['energy']} "
                             f"stage {stage_after}->{stage_stored} "
                             f"exp {after['exp']}->{stored['exp']}")
        failures += not step("a replay keeps the best star rating",
                             clear_after == clear_before,
                             f"dungeon_clear {clear_before} -> {clear_after}")
        failures += not step(
            "SIGKILL keeps the energy refill (cs_role_buy_energy saved)",
            buy_status == 1 and buy_flag == 1 and buy_times == 1
            and buy_energy == buy_before["energy"] + 120
            and buy_after["gold"] == buy_before["gold"] - 50
            and stored["energy"] == buy_after["energy"]
            and stored["gold"] == buy_after["gold"],
            f"status={buy_status} times={buy_times} "
            f"energy {buy_before['energy']}->{buy_after['energy']}->{stored['energy']} "
            f"diamond {buy_before['gold']}->{buy_after['gold']}->{stored['gold']}")
        failures += not step(
            "SIGKILL keeps the shop counter (cs_shop_buy saved)",
            shop_status == 1
            and shop_after["coin"] == shop_buy_before["coin"] - 500
            and stored["coin"] == shop_after["coin"]
            and shop_rows == [(SHOP_WEAPON_ID, SHOP_GOODS_WEAPON, 1, 1, 0)]
            and shop_repeat == 8
            and shop_stored["coin"] == shop_after["coin"],
            f"status={shop_status} rows={shop_rows} repeat={shop_repeat} "
            f"coin {shop_buy_before['coin']}->{shop_after['coin']}->{stored['coin']}")
        failures += not step(
            "SIGKILL keeps the mail (cs_mail_grant saved)",
            [m["id"] for m in mail_stored["mails"]] == [mail_id]
            and [m["content"] for m in mail_stored["mails"]] == [MAIL_TEXT],
            f"id={mail_id} mails={mail_stored['mails']}")
        failures += not step(
            "the stored mail still pays its reward map",
            mail_claim == 1
            and bag_mail_after.get(MAIL_ITEM, 0)
            == bag_mail_before.get(MAIL_ITEM, 0) + MAIL_ITEM_COUNT,
            f"status={mail_claim} item {bag_mail_before.get(MAIL_ITEM, 0)} -> "
            f"{bag_mail_after.get(MAIL_ITEM, 0)}")
        # The delete has to be as durable as the reward: a restart that brought
        # the mail back would hand out the same item a second time.
        server.kill()
        server.start()
        client = login(args.port, account)
        mail_gone = mail_info(client, MAIL_BOX)["mails"]
        client.close()
        failures += not step("a claimed mail stays deleted after a restart",
                             mail_gone == [], f"mails={mail_gone}")
        failures += not step(
            "SIGKILL keeps a manually deleted mail deleted",
            delete_status == 1 and deleted_id not in [m["id"] for m in mail_gone],
            f"status={delete_status} id={deleted_id} mails={mail_gone}")

        print("phase 9: the season parameters come from the database")
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE world_boss_season SET max_hp=2000000, boss_level=20, "
                    "reward_gold=7000")
        con.commit()
        con.close()
        server.start()
        edited = account + "_c"
        client = login(args.port, edited)
        panel = Reader(client.call(CMD_NANM_OPEN).payload)
        panel.u8()
        boss_type = panel.u32()
        max_hp = panel.u64()
        boss_level = panel.u16()
        client.call(CMD_NANM_FIGHT)
        gold_before = read_gold(client)
        status, icons, gold_after = claim(client)
        client.close()
        failures += not step("the panel reads max_hp / level from the season row",
                             max_hp == 2000000 and boss_level == 20 and boss_type == 5020,
                             f"type={boss_type} maxHp={max_hp} level={boss_level}")
        failures += not step("the claim pays the configured reward",
                             status == 1 and icons == 1 and gold_after - gold_before == 7000,
                             f"status={status} icons={icons} "
                             f"gold {gold_before} -> {gold_after}")

        print("phase 10: the 道馆 unlock follows the cleared chapter")
        # PM_LayerDojangMain builds a card per xml/dojangchapter row and only a
        # state of 2 or 3 makes it clickable (PM_NodeDojangUnit::onResetWnd
        # @0x1992584), so a missing/empty state map is what used to swallow every
        # click. The gate is the table's own `unlockchapterid` (= 1006, 普通第6章):
        # every dungeon of that chapter has to be cleared. Seeding those rows is
        # the same "edit the database, re-read the panel" move phase 9 makes for
        # the season parameters.
        client = login(args.port, account)
        locked_before = dojang_info(client)[2]
        failures += not step("a role that has not cleared 第6章 sees 16 locked chapters",
                             all(state == 1 for _, state in locked_before),
                             f"chapters={locked_before}")
        client.close()
        server.stop()
        con = sqlite3.connect(args.db)
        role_id = con.execute("SELECT id FROM role WHERE name = ?", (account,)).fetchone()
        failures += not step("the account under test owns a role row",
                             role_id is not None, f"account={account}")
        for dungeon_id in CHAPTER_6_DUNGEONS:
            con.execute("INSERT OR REPLACE INTO dungeon_clear"
                        "(role_id, dungeon_id, stars, best_rounds) VALUES (?, ?, 3, 1)",
                        (role_id[0], dungeon_id))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        sweep_left, bought, chapters, can_buy, trailing = dojang_info(client)
        client.close()
        failures += not step(
            "clearing 第6章 opens 道馆 chapter 1 (state 2) and nothing else",
            sweep_left == 3 and bought == 0 and can_buy == 3 and trailing == 0
            and chapters[0] == (1, 2) and [c for c, _ in chapters] == list(range(1, 17))
            and all(state == 1 for _, state in chapters[1:]),
            f"sweep={sweep_left} bought={bought} canBuy={can_buy} "
            f"chapters={chapters} trailing={trailing}")

        print("phase 11: 道馆 fight pays the chapter's items and opens the next one")
        # PM_DojangManager::sc_battle_dojang_fight @0x126289c: status, chapter,
        # state, then a reward block and a fighter block. The fighter list cannot
        # be empty (TK_SceneGame::loadArmy dereferences it), which is why this
        # reply carries three units even though no action stream is played.
        client = login(args.port, account)
        bag_before = dict(bag_items(client))
        fight = dojang_fight(client, 1)
        client.close()
        fighters = fight.get("fighters", [])
        failures += not step(
            "cs_battle_dojang_fight settles chapter 1 (state 3, two items)",
            fight["status"] == 1 and fight["chapter"] == 1 and fight["state"] == 3
            and fight["has_reward"] == 1
            and [(row[0], row[3]) for row in fight["items"]] == [(7804, 1), (7230, 1)]
            and fight["reward"] == [0, 0, 0, 0, 0] and fight["gers"] == [],
            f"status={fight.get('status')} chapter={fight.get('chapter')} "
            f"state={fight.get('state')} items={fight.get('items')} "
            f"reward={fight.get('reward')}")
        failures += not step(
            "the settlement carries a non-empty fighter list (loadArmy crash guard)",
            fight["has_fight"] == 1 and len(fighters) == 2
            and len(fight["actions"]) >= 4
            and fight["win"] == 1 and fight["has_double"] == 0 and fight["trailing"] == 0
            and [(unit["slot"], unit["camp"]) for unit in fighters]
            == [(1, 0), (0xFF, 1)],
            f"has_fight={fight.get('has_fight')} units={len(fighters)} "
            f"slots={[(u['slot'], u['camp']) for u in fighters]} "
            f"actions={fight.get('actions')} win={fight.get('win')} "
            f"double={fight.get('has_double')} trailing={fight.get('trailing')}")
        client = login(args.port, account)
        bag_after = dict(bag_items(client))
        repeat = dojang_fight(client, 1)
        chapters_after = dojang_info(client)[2]
        client.close()
        failures += not step(
            "the win paid the two fragments into the bag",
            bag_after.get(7804, 0) == bag_before.get(7804, 0) + 1
            and bag_after.get(7230, 0) == bag_before.get(7230, 0) + 1,
            f"7804 {bag_before.get(7804, 0)} -> {bag_after.get(7804, 0)}, "
            f"7230 {bag_before.get(7230, 0)} -> {bag_after.get(7230, 0)}")
        failures += not step("a passed chapter refuses a re-fight",
                             repeat["status"] == 2, f"status={repeat['status']}")
        failures += not step(
            "beating chapter 1 opens chapter 2 (1 = passed, 2 = open)",
            chapters_after[0] == (1, 3) and chapters_after[1] == (2, 2)
            and all(state == 1 for _, state in chapters_after[2:]),
            f"chapters={chapters_after[:3]}")
        server.kill()
        server.start()
        client = login(args.port, account)
        chapters_restart = dojang_info(client)[2]
        bag_restart = dict(bag_items(client))
        client.close()
        failures += not step(
            "the dojang progress survives a SIGKILL",
            chapters_restart[:2] == [(1, 3), (2, 2)]
            and bag_restart.get(7804, 0) == bag_after.get(7804, 0)
            and bag_restart.get(7230, 0) == bag_after.get(7230, 0),
            f"chapters={chapters_restart[:2]} bag7804={bag_restart.get(7804, 0)}")

        print("phase 12: 道馆 sweep spends the daily counter and pays the loot")
        # PM_DojangManager::sc_battle_dojang_harvest @0x12616c8: status 1 makes the
        # client decrement its own 剩余扫荡次数, then it reads a u16 it never uses
        # and one TK_RewardData block. A sweep only repeats a passed chapter (the
        # 扫荡 control lives on the state-3 card), so chapter 2 (state 2) must be
        # refused and cost nothing.
        client = login(args.port, account)
        bag_before_sweep = dict(bag_items(client))
        refused_sweep = dojang_harvest(client, 2)
        first_sweep = dojang_harvest(client, 1)
        sweep_left, sweep_bought, _, sweep_can_buy, sweep_trailing = dojang_info(client)
        client.close()
        failures += not step(
            "a sweep of an unpassed chapter is refused (status 2, no loot)",
            refused_sweep["status"] == 2, f"status={refused_sweep['status']}")
        failures += not step(
            "a sweep pays the chapter's two fragments and spends one sweep",
            first_sweep["status"] == 1 and first_sweep["flag"] == 1
            and first_sweep["reward"] == [0, 0, 0, 0, 0]
            and [(row[0], row[3]) for row in first_sweep["items"]] == [(7804, 1), (7230, 1)]
            and first_sweep["gers"] == [] and first_sweep["trailing"] == 0
            and sweep_left == 2 and sweep_bought == 0 and sweep_can_buy == 3
            and sweep_trailing == 0,
            f"status={first_sweep.get('status')} flag={first_sweep.get('flag')} "
            f"items={first_sweep.get('items')} reward={first_sweep.get('reward')} "
            f"gers={first_sweep.get('gers')} trailing={first_sweep.get('trailing')} "
            f"sweep={sweep_left} bought={sweep_bought} canBuy={sweep_can_buy}")
        client = login(args.port, account)
        bag_after_sweep = dict(bag_items(client))
        client.close()
        failures += not step(
            "the sweep paid the fragments into the bag",
            bag_after_sweep.get(7804, 0) == bag_before_sweep.get(7804, 0) + 1
            and bag_after_sweep.get(7230, 0) == bag_before_sweep.get(7230, 0) + 1,
            f"7804 {bag_before_sweep.get(7804, 0)} -> {bag_after_sweep.get(7804, 0)}, "
            f"7230 {bag_before_sweep.get(7230, 0)} -> {bag_after_sweep.get(7230, 0)}")
        client = login(args.port, account)
        dojang_harvest(client, 1)
        dojang_harvest(client, 1)
        empty_sweep = dojang_harvest(client, 1)
        sweep_left, _, _, _, _ = dojang_info(client)
        client.close()
        failures += not step(
            "the fourth sweep of the day is refused and the counter stays at 0",
            empty_sweep["status"] == 2 and sweep_left == 0,
            f"status={empty_sweep['status']} sweep={sweep_left}")
        server.kill()
        server.start()
        client = login(args.port, account)
        sweep_restart = dojang_info(client)[0]
        bag_restart = dict(bag_items(client))
        client.close()
        failures += not step(
            "the used sweeps and the swept loot survive a SIGKILL",
            sweep_restart == 0
            and bag_restart.get(7804, 0) == bag_before_sweep.get(7804, 0) + 3
            and bag_restart.get(7230, 0) == bag_before_sweep.get(7230, 0) + 3,
            f"sweep={sweep_restart} bag7804={bag_restart.get(7804, 0)} "
            f"bag7230={bag_restart.get(7230, 0)}")
        # A new calendar day is a row whose `day` no longer matches today; the
        # counters read as zero without any explicit reset job (same rule as
        # dungeon_attempt). This is the "edit the database, re-read the panel"
        # move the earlier phases use for season parameters and chapter clears.
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE dojang_daily SET day = 20000101 WHERE role_id = ?", (role_id[0],))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        sweep_next_day = dojang_info(client)[0]
        client.close()
        failures += not step(
            "a dojang_daily row from an older day reopens all three sweeps",
            sweep_next_day == 3, f"sweep={sweep_next_day}")
        print("phase 13: 道馆 buy charges the allbuy ladder and raises the cap")
        # cs_battle_dojang_buy (0x27FB) carries the **number of purchases**; the
        # price comes from xml/allbuy row 1 (costType 20008 = 钻石, costArray
        # 200/400/600) indexed by today's purchases, exactly what
        # PM_BuyChanceManager::getCost @0x11f0fac feeds the dialog.
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET diamond = 10000 WHERE id = ?", (role_id[0],))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        diamond_before = role_snapshot(client)["gold"]
        first_buy = dojang_buy(client, 1)
        left, bought, chapters, can_buy, trailing = dojang_info(client)
        client.close()
        failures += not step(
            "one purchase costs 200 钻石 and raises 剩余扫荡次数 3 -> 4",
            first_buy["status"] == 1 and first_buy["sweep_left"] == 4
            and first_buy["bought"] == 1 and first_buy["can_buy"] == 2
            and first_buy["trailing"] == 0 and left == 4 and bought == 1
            and can_buy == 2 and trailing == 0,
            f"status={first_buy.get('status')} reply={first_buy} "
            f"info=({left},{bought},{can_buy},{trailing})")
        client = login(args.port, account)
        diamond_after = role_snapshot(client)["gold"]
        client.close()
        failures += not step(
            "the purchase charged role.diamond (10000 - 200)",
            diamond_after == diamond_before - 200,
            f"diamond {diamond_before} -> {diamond_after} want -200")
        # A wallet that cannot pay answers status 2 (the client's 钻石不足 text)
        # and touches neither counter nor diamond.
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET diamond = 100 WHERE id = ?", (role_id[0],))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        poor_buy = dojang_buy(client, 1)
        left, bought, chapters, can_buy, _ = dojang_info(client)
        diamond_poor = role_snapshot(client)["gold"]
        client.close()
        failures += not step(
            "a purchase without enough 钻石 answers status 2 and pays nothing",
            poor_buy["status"] == 2 and (left, bought, can_buy) == (4, 1, 2)
            and diamond_poor == 100,
            f"status={poor_buy['status']} info=({left},{bought},{can_buy}) "
            f"diamond={diamond_poor}")
        # Back to a funded wallet: buying the remaining two costs 400 + 600.
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET diamond = 10000 WHERE id = ?", (role_id[0],))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        big_buy = dojang_buy(client, 2)
        left, bought, chapters, can_buy, _ = dojang_info(client)
        diamond_full = role_snapshot(client)["gold"]
        over_buy = dojang_buy(client, 1)
        diamond_over = role_snapshot(client)["gold"]
        client.close()
        failures += not step(
            "two purchases cost 400 + 600 and leave 剩余 6 / 可买 0",
            big_buy["status"] == 1 and big_buy["sweep_left"] == 6
            and big_buy["bought"] == 3 and big_buy["can_buy"] == 0
            and (left, bought, can_buy) == (6, 3, 0) and diamond_full == 9000,
            f"status={big_buy.get('status')} reply={big_buy} "
            f"info=({left},{bought},{can_buy}) diamond={diamond_full}")
        failures += not step(
            "a purchase past the daily cap is refused silently",
            over_buy["status"] == 0 and diamond_over == diamond_full,
            f"status={over_buy['status']} diamond {diamond_full} -> {diamond_over}")
        server.kill()
        server.start()
        client = login(args.port, account)
        left, bought, chapters, can_buy, _ = dojang_info(client)
        client.close()
        failures += not step(
            "the bought attempts and the diamond spend survive a SIGKILL",
            (left, bought, can_buy) == (6, 3, 0),
            f"info=({left},{bought},{can_buy})")
        # dojang_daily carries the day, so an older row reopens both the sweeps
        # and the three purchases (same rule phase 12 uses for sweeps).
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE dojang_daily SET day = 20000101 WHERE role_id = ?", (role_id[0],))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        left, bought, chapters, can_buy, _ = dojang_info(client)
        client.close()
        failures += not step(
            "an older dojang_daily row also reopens the three purchases",
            (left, bought, can_buy) == (3, 0, 3), f"info=({left},{bought},{can_buy})")

        print("phase 14: tutorial state round-trips and survives a restart")
        # cs_role_get_guide_state (0x27A9) is answered with one u16, and
        # cs_role_log_guide_state (0x2798) is fire-and-forget: the client reports
        # its own marker (189 after 跳过引导) and expects that value back on the
        # next login. Before this the server always said 0 and the tutorial
        # replayed from step 1 on every cold start.
        client = login(args.port, account)
        guide_before = guide_state(client)
        log_guide_state(client, 189)
        guide_logged = guide_state(client)
        client.close()
        failures += not step(
            "the guide marker the client logs (189) comes back on login",
            guide_before == 0 and guide_logged == 189,
            f"before={guide_before} after={guide_logged}")
        server.kill()
        server.start()
        client = login(args.port, account)
        guide_restart = guide_state(client)
        set_status = set_guide_state(client, 42)
        guide_set = guide_state(client)
        client.close()
        failures += not step(
            "the guide marker survives a SIGKILL and 0x27AB overwrites it",
            guide_restart == 189 and set_status == 1 and guide_set == 42,
            f"restart={guide_restart} setStatus={set_status} afterSet={guide_set}")
        server.stop()
        server.start()
        client = login(args.port, account)
        guide_final = guide_state(client)
        client.close()
        failures += not step(
            "the overwritten guide marker is persisted too",
            guide_final == 42, f"guide={guide_final}")

        def syn_ranks(rows):
            """The fabricated ladder rows only, in wire order.

            0x2A32 now lists real roles first (PLAN_B batch 5), so the five rows
            are a mix: a real row carries its own stored rank, a synthetic one
            (id >= 900001) sits on the ladder under the main role's rank.
            """
            return [row["rank"] for row in rows if row["role_id"] >= 900001]

        print("phase 15: arena rank round-trips and survives a restart")
        # cs_pvp_get_list (0x2A31) heads its frame with 当前排名 and tails it with
        # 历史最高 (both u16), and that is the only place the arena panel gets the
        # number from (TK_DataPVPManager+0x18). Both live in the role row
        # (schema v16), so writing the database and restarting must show up in the
        # list -- and must NOT leak into the snapshot's field 55, which is
        # TK_RoleData::setRoleRank (+0x1a4) = the 转生 rank.
        client = login(args.port, account)
        before_snap = role_snapshot(client)
        before_rank, before_rows, before_best, _ = pvp_get_list(client)
        client.close()
        failures += not step(
            "a fresh role starts at rank 2000 with a five-row ladder",
            before_snap["role_rank"] == 0 and before_rank == 2000
            and before_best == 2000 and len(before_rows) == 5
            and syn_ranks(before_rows) == [1999 - i for i in range(len(syn_ranks(before_rows)))],
            f"role_rank={before_snap['role_rank']} rank={before_rank} "
            f"best={before_best} rows={[row['rank'] for row in before_rows]}")
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET pvp_rank = 1234, pvp_best_rank = 1200 WHERE id = ?",
                    (role_id[0],))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        after_snap = role_snapshot(client)
        after_rank, after_rows, after_best, _ = pvp_get_list(client)
        client.close()
        failures += not step(
            "the stored arena rank reaches 0x2A32 and leaves the 转生 slot alone",
            after_snap["role_rank"] == 0 and after_rank == 1234
            and after_best == 1200
            and syn_ranks(after_rows) == [1233 - i for i in range(len(syn_ranks(after_rows)))],
            f"role_rank={after_snap['role_rank']} rank={after_rank} "
            f"best={after_best} rows={[row['rank'] for row in after_rows]}")

        print("phase 16: arena attempts and rank survive a restart")
        # cs_pvp_fight (0x2A34) spends one of the 15 daily attempts (role row
        # pvp_day/pvp_used, schema v17) and a win climbs to the beaten row's rank.
        client = login(args.port, account)
        before_fight = role_snapshot(client)
        target = [row for row in after_rows if row["role_id"] >= 900001][-1]
        arena = pvp_fight(client, target["role_id"], target["rank"])
        after_fight = role_snapshot(client)
        expected_rank = target["rank"] if arena["win"] == 1 else 1234
        wire_rank = pvp_get_list(client)[0]   # the panel's 当前排名 is the list head
        arena_reports, arena_reports_done = pvp_replays(client)
        arena_report = arena_reports[0] if arena_reports else None
        arena_replay = (pvp_eight_replay(client, arena_report["uid"])
                        if arena_report else {"status": 0, "fighters": [],
                                             "actions": None, "win": -1,
                                             "trailing": -1})
        client.close()
        failures += not step(
            "cs_pvp_fight spends an attempt, moves the rank and pays 奖章/徽章",
            before_fight["pvp_times"] == 15 and arena["status"] == 1
            and arena["trailing"] == 0 and len(arena["fighters"]) == 2
            and len(arena["actions"]) >= 4
            and after_fight["pvp_times"] == 14
            and wire_rank == expected_rank
            and after_fight["pvp_point"] == before_fight["pvp_point"] + arena["medal"]
            and after_fight["badge"] == before_fight["badge"] + arena["badge"],
            f"status={arena['status']} win={arena['win']} fighters={len(arena['fighters'])}"
            f" trailing={arena['trailing']} times={after_fight['pvp_times']} "
            f"rank=1234->{wire_rank} want={expected_rank} "
            f"medal={arena['medal']} badge={arena['badge']}")
        want_winner = account if arena["win"] == 1 else target["name"]
        want_loser = target["name"] if arena["win"] == 1 else account
        want_winner_rank = (arena["new_rank"] if arena["win"] == 1
                            else target["rank"])
        failures += not step(
            "cs_pvp_fight stores a 0x2A37 report and 0x2A39 replays its body",
            arena_reports_done and len(arena_reports) >= 1
            and arena_report is not None
            and arena_report["winner"] == want_winner
            and arena_report["loser"] == want_loser
            and arena_report["winner_rank"] == want_winner_rank
            and arena_report["unused"] == 0
            and arena_report["uid"] > 0 and arena_report["time"] > 0
            and arena_replay["status"] == 1
            and arena_replay["trailing"] == 0
            and arena_replay["fighters"] == arena["fighters"]
            and arena_replay["actions"] == arena["actions"]
            and arena_replay["win"] == arena["win"],
            f"done={arena_reports_done} reports={arena_reports} "
            f"want={(want_winner, want_loser, want_winner_rank)} "
            f"replay=({arena_replay['status']},{arena_replay['win']},"
            f"{len(arena_replay['fighters'])},{len(arena_replay['actions'] or [])},"
            f"trailing={arena_replay['trailing']})")
        server.kill()
        server.start()
        client = login(args.port, account)
        restart_snap = role_snapshot(client)
        restart_rank, restart_rows, restart_best, _ = pvp_get_list(client)
        restart_reports, restart_reports_done = pvp_replays(client)
        restart_report_uid = (arena_report["uid"] if arena_report else 0)
        restart_replay = pvp_eight_replay(client, restart_report_uid)
        client.close()
        failures += not step(
            "the spent attempt, the new rank and both currencies survive a SIGKILL",
            restart_snap["pvp_times"] == 14 and restart_rank == expected_rank
            and restart_best == 1200
            and restart_snap["pvp_point"] == after_fight["pvp_point"]
            and restart_snap["badge"] == after_fight["badge"]
            and syn_ranks(restart_rows)
            == [expected_rank - 1 - i for i in range(len(syn_ranks(restart_rows)))],
            f"times={restart_snap['pvp_times']} rank={restart_rank} "
            f"best={restart_best} medal={restart_snap['pvp_point']} "
            f"badge={restart_snap['badge']} rows={[row['rank'] for row in restart_rows]}")
        failures += not step(
            "the arena report list and 0x2A39 replay survive a SIGKILL",
            restart_reports_done and restart_reports == arena_reports
            and restart_replay["status"] == 1
            and restart_replay["trailing"] == 0
            and restart_replay["fighters"] == arena["fighters"]
            and restart_replay["actions"] == arena["actions"]
            and restart_replay["win"] == arena["win"],
            f"done={restart_reports_done} reports={restart_reports} "
            f"first={arena_reports[:1]} "
            f"replay=({restart_replay['status']},{restart_replay['win']},"
            f"{len(restart_replay['fighters'])},trailing={restart_replay['trailing']})")

        print("phase 17: the arena shop spends and keeps 竞技场奖章")
        # 竞技场商店 = ShopId 20000: all 30 goods are priced in MoneyType 11
        # (竞技场奖章), which is Role::pvp_point / TK_RoleData+0xa0, and the panel's
        # 购买 button goes through the same cs_shop_buy (0x29D0) the 金币 shops use.
        # The wallet is seeded straight into the role row so the check does not
        # depend on a duel's dice.
        goods_id, goods_price, goods_item = SHOP_ARENA_GOODS[0]
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET pvp_point = 100 WHERE id = ?", (role_id[0],))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        shop_before = role_snapshot(client)
        bag_before_shop = dict(bag_items(client))
        client.pushes.clear()
        shop_status = shop_buy(client, SHOP_ARENA_ID, goods_id, 2)
        shop_push = pvppoint_push(client)
        shop_after = role_snapshot(client)
        bag_after_shop = dict(bag_items(client))
        shop_rows = shop_buy_num(client)
        client.close()
        failures += not step(
            "cs_shop_buy charges 竞技场奖章 and pays the arena goods' item",
            shop_status == 1 and shop_before["pvp_point"] == 100
            and shop_push == shop_after["pvp_point"] == 100 - goods_price * 2
            and bag_after_shop.get(goods_item, 0)
            == bag_before_shop.get(goods_item, 0) + 2
            and any(row[0] == SHOP_ARENA_ID and row[1] == goods_id and row[2] == 2
                    for row in shop_rows),
            f"status={shop_status} pvp_point {shop_before['pvp_point']} -> "
            f"{shop_after['pvp_point']} (push={shop_push}) goods={goods_id} "
            f"price={goods_price} bag {bag_before_shop.get(goods_item, 0)} -> "
            f"{bag_after_shop.get(goods_item, 0)} rows={shop_rows}")
        server.kill()
        server.start()
        client = login(args.port, account)
        shop_restart = role_snapshot(client)
        bag_restart = dict(bag_items(client))
        rows_restart = shop_buy_num(client)
        client.close()
        failures += not step(
            "the medal balance and the purchase counter survive a SIGKILL",
            shop_restart["pvp_point"] == shop_after["pvp_point"]
            and bag_restart.get(goods_item, 0) == bag_after_shop.get(goods_item, 0)
            and any(row[0] == SHOP_ARENA_ID and row[1] == goods_id and row[2] == 2
                    for row in rows_restart),
            f"pvp_point={shop_restart['pvp_point']} "
            f"bag={bag_restart.get(goods_item, 0)} rows={rows_restart}")

        print("phase 18: 竞技场每日结算 leaves its reward in the mailbox")
        # The arena panel advertises 「今日奖励 80 钻石 / 20 / 20」 behind a
        # 「距离下次领奖」 countdown, but the client has no claim command for it
        # (M13_ARENA.md §6.3), so World::SettleRoleMailbox settles the last day the
        # role fought on into box 1. arena_daily (role.pvp_day/pvp_used, schema v17)
        # carries that date, which makes the settlement idempotent: the row is
        # stamped with today and `used = 0`, i.e. "today's allowance, untouched".
        yesterday = int(time.strftime("%Y%m%d", time.localtime(time.time() - 86400)))
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET pvp_day = ?, pvp_used = 5 WHERE id = ?",
                    (yesterday, role_id[0]))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        settle_snap = role_snapshot(client)
        settle_box = mail_info(client, MAIL_BOX)
        settle_mail = next((m for m in settle_box["mails"] if 20008 in
                            [item_id for item_id, _ in m["items"]]), None)
        client.close()
        failures += not step(
            "a stale arena day is mailed as 80 钻石 / 20 奖章 / 20 徽章",
            settle_mail is not None
            and settle_mail["items"] == [(20008, 80), (20041, 20), (20006, 20)]
            and "竞技场每日结算" in settle_mail["content"]
            and settle_mail["tid"] == 0 and settle_mail["time"] > 0
            and settle_snap["pvp_times"] == 15,
            f"mail={settle_mail} times={settle_snap['pvp_times']}")
        client = login(args.port, account)
        settle_before = role_snapshot(client)
        settle_claim = mail_draw(client, settle_mail["id"]) if settle_mail else 0
        settle_after = role_snapshot(client)
        settle_left = mail_info(client, MAIL_BOX)["mails"]
        client.close()
        failures += not step(
            "claiming it pays the three currencies and drops the mail",
            settle_claim == 1 and settle_left == []
            and settle_after["gold"] == settle_before["gold"] + 80
            and settle_after["badge"] == settle_before["badge"] + 20
            and settle_after["pvp_point"] == settle_before["pvp_point"] + 20,
            f"status={settle_claim} diamond {settle_before['gold']} -> "
            f"{settle_after['gold']} badge {settle_before['badge']} -> "
            f"{settle_after['badge']} medal {settle_before['pvp_point']} -> "
            f"{settle_after['pvp_point']} left={settle_left}")
        server.kill()
        server.start()
        client = login(args.port, account)
        settle_restart = role_snapshot(client)
        settle_box_restart = mail_info(client, MAIL_BOX)["mails"]
        client.close()
        failures += not step(
            "the settled day is not mailed twice and survives a SIGKILL",
            settle_box_restart == []
            and settle_restart["gold"] == settle_after["gold"]
            and settle_restart["badge"] == settle_after["badge"]
            and settle_restart["pvp_point"] == settle_after["pvp_point"],
            f"box={settle_box_restart} diamond={settle_restart['gold']} "
            f"badge={settle_restart['badge']} medal={settle_restart['pvp_point']}")
        # A day the role never fought on earns nothing: the date is stale but the
        # counter is zero, so no mail may be produced.
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET pvp_day = ?, pvp_used = 0 WHERE id = ?",
                    (yesterday, role_id[0]))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        idle_box = mail_info(client, MAIL_BOX)["mails"]
        client.close()
        failures += not step(
            "a day without a single arena fight is not settled",
            idle_box == [], f"box={idle_box}")

        print("phase 19: an unclaimed world-boss chest leaves as mail")
        # RollNanmSeasonIfDue used to delete the board and with it the reward of
        # every role that never clicked 领奖 (0x30A4). It now mails the season
        # reward first (World::SettleNanmSeasonBoard), addressed by role id, so a
        # role that is offline when the season ends still gets paid.
        client = login(args.port, account)
        client.call(CMD_NANM_FIGHT)  # a board row with damage > 0 and claimed = 0
        season_damage = damage_of(client)
        gold_before_season = read_gold(client)
        client.close()
        server.kill()
        con = sqlite3.connect(args.db)
        # The season reward is whatever the row configures (phase 9 set 7000), so
        # the expectation has to come from the database, not from the constant.
        season_reward = con.execute(
            "SELECT reward_gold FROM world_boss_season WHERE id = 1").fetchone()[0]
        con.execute("UPDATE world_boss_season SET end_time = ? WHERE id = 1",
                    (int(time.time()) - 60,))
        con.commit()
        con.close()
        server.start()  # LoadNanmState rolls the expired season
        client = login(args.port, account)
        season_box = mail_info(client, MAIL_BOX)
        season_mail = next(
            (m for m in season_box["mails"] if m["items"] == [(20007, season_reward)]), None)
        board_after_roll = damage_of(client)
        season_claim = mail_draw(client, season_mail["id"]) if season_mail else 0
        gold_after_season = read_gold(client)
        season_left = mail_info(client, MAIL_BOX)["mails"]
        client.close()
        failures += not step(
            "the expired season mails the unclaimed chest and clears the board",
            season_damage > 0 and season_mail is not None and board_after_roll == 0
            and "世界首领赛季结束" in season_mail["content"]
            and season_claim == 1 and season_left == []
            and gold_after_season == gold_before_season + season_reward,
            f"damage={season_damage} reward={season_reward} mail={season_mail} "
            f"board={board_after_roll} status={season_claim} "
            f"gold {gold_before_season} -> {gold_after_season}")
        # A chest that was already opened must not be paid twice.
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("INSERT OR REPLACE INTO world_boss(role_id,name,damage,claimed) "
                    "VALUES(?,?,?,1)", (role_id[0], account, 4321))
        con.execute("UPDATE world_boss_season SET end_time = ? WHERE id = 1",
                    (int(time.time()) - 60,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        claimed_box = mail_info(client, MAIL_BOX)["mails"]
        claimed_gold = read_gold(client)
        client.close()
        failures += not step(
            "a chest that was already claimed is not mailed again",
            claimed_box == [] and claimed_gold == gold_after_season,
            f"box={claimed_box} gold {gold_after_season} -> {claimed_gold}")

        print("phase 20: 勇气鼓舞 raises the damage and dies with the season")
        # cs_nanm_buff (0x3075) stores its percent on the role row (schema v19) and
        # OnNanmFight multiplies the engine's damage with it. The world-boss fight
        # seed is (role_id << 32) ^ (++nanm_fights_) and nanm_fights_ restarts at 0
        # with the process, so the first fight after a restart replays the *same*
        # battle: 0% and 50% can be compared exactly instead of statistically.
        # The leaderboard is cumulative and persisted, so every measurement below
        # is the delta across the fight.
        def one_fight(buff: int) -> tuple[int, int]:
            """Set the stored percent, restart, fight once, return (delta, open %)."""
            server.kill()
            con = sqlite3.connect(args.db)
            con.execute("UPDATE role SET nanm_buff_percent = ? WHERE id = ?",
                        (buff, role_id[0]))
            con.commit()
            con.close()
            server.start()
            client = login(args.port, account)
            opened = nanm_buff_percent(client)
            before = damage_of(client)
            client.call(CMD_NANM_FIGHT)
            dealt = damage_of(client) - before
            client.close()
            return dealt, opened

        damage_off, buff_open_off = one_fight(0)
        damage_on, buff_open_on = one_fight(30)
        failures += not step(
            "the stored 鼓舞 percent reaches the panel and multiplies the damage",
            buff_open_off == 0 and buff_open_on == 30 and damage_off > 0
            and damage_on == damage_off * 130 // 100,
            f"open {buff_open_off} -> {buff_open_on} damage {damage_off} -> "
            f"{damage_on} want={damage_off * 130 // 100}")
        # The purchase path itself: a tier is charged once and the percent it sets
        # is what the next login reads back.
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET nanm_buff_percent = 0 WHERE id = ?", (role_id[0],))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        buff_snap_before = role_snapshot(client)
        buff_status = nanm_buff(client, 2)
        buff_snap_after = role_snapshot(client)
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        buff_after_restart = nanm_buff_percent(client)
        client.close()
        con = sqlite3.connect(args.db)
        buff_row = con.execute("SELECT nanm_buff_percent FROM role WHERE id = ?",
                               (role_id[0],)).fetchone()[0]
        con.close()
        failures += not step(
            "cs_nanm_buff charges the tier and survives a SIGKILL",
            buff_status == 1 and buff_after_restart == 5 and buff_row == 5
            and buff_snap_after["gold"] == buff_snap_before["gold"] - 98
            and buff_snap_after["badge"] == buff_snap_before["badge"] + 1000,
            f"status={buff_status} open={buff_after_restart} row={buff_row} "
            f"diamond {buff_snap_before['gold']} -> {buff_snap_after['gold']} "
            f"badge {buff_snap_before['badge']} -> {buff_snap_after['badge']}")
        # A new season owns a new boss, so the buff does not carry over.
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE world_boss_season SET end_time = ? WHERE id = 1",
                    (int(time.time()) - 60,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        buff_after_season = nanm_buff_percent(client)
        client.close()
        con = sqlite3.connect(args.db)
        buff_row_after = con.execute("SELECT nanm_buff_percent FROM role WHERE id = ?",
                                     (role_id[0],)).fetchone()[0]
        con.close()
        failures += not step(
            "a new season clears the 鼓舞 buff",
            buff_after_season == 0 and buff_row_after == 0,
            f"open={buff_after_season} row={buff_row_after}")
        # A rollover that happens while the server is *running* (the 1 Hz tick)
        # has to write the new deadline back: it used to leave the expired
        # end_time in the row, so the next startup rolled the season a second
        # time and silently dropped the fresh board and the buff again.
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE world_boss_season SET end_time = ? WHERE id = 1",
                    (int(time.time()) + 2,))
        con.commit()
        con.close()
        server.start()
        time.sleep(5)  # let the tick (1 Hz) notice the deadline
        con = sqlite3.connect(args.db)
        tick_end = con.execute(
            "SELECT end_time FROM world_boss_season WHERE id = 1").fetchone()[0]
        con.close()
        failures += not step(
            "a tick rollover writes the new deadline back to the row",
            tick_end > int(time.time()) + 3000,
            f"end_time={tick_end} now={int(time.time())}")

        print("phase 21: 新签到 (cs_dSign_info / cs_dSign_sign) survives a SIGKILL")
        # The panel reads the current month's bitmap from the role, and the sign
        # flag is one row per local YYYYMMDD (schema v20). The rewards come from
        # xml/sign's row for the day, and signing twice must answer 2 both before
        # and after a restart.
        local_now = time.localtime()
        today_mday = local_now.tm_mday
        today_key = int(time.strftime("%Y%m%d"))
        client = login(args.port, account)
        sign_info_before = dsign_info(client)
        sign_snap_before = role_snapshot(client)
        sign_result = dsign_sign(client)
        sign_snap_after = role_snapshot(client)
        sign_again_before = dsign_sign(client)
        client.close()
        con = sqlite3.connect(args.db)
        sign_rows = con.execute(
            "SELECT COUNT(*) FROM daily_sign WHERE role_id=(SELECT id FROM role WHERE name=?1) "
            "AND day=?2", (account, today_key)).fetchone()[0]
        sign_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        want_sign = sign_day_rewards(today_mday)
        want_bitmap = 1 << (today_mday - 1)
        sign_month_before = sign_info_before["months"][0] if sign_info_before["months"] else None
        failures += not step(
            "cs_dSign_info starts with an empty current month",
            sign_info_before["consumed"] and sign_month_before is not None
            and sign_month_before["bitmap"] == 0 and sign_info_before["history_total"] == 0
            and sign_info_before["today_signed"] == 0,
            f"info={sign_info_before}")
        failures += not step(
            "cs_dSign_sign pays today's xml/sign row and writes one daily_sign row",
            sign_result["status"] == 1 and sign_result["trailing"] == 0
            and [(kind, value) for kind, value, _ in sign_result["rewards"]] == want_sign
            and sign_rows == 1 and sign_version == SCHEMA_VERSION
            and sign_snap_after["coin"] >= sign_snap_before["coin"]
            and sign_snap_after["gold"] >= sign_snap_before["gold"],
            f"status={sign_result['status']} rewards={sign_result['rewards']} "
            f"want={want_sign} rows={sign_rows} version={sign_version}")
        failures += not step(
            "a second cs_dSign_sign the same day answers 2",
            sign_again_before["status"] == 2, f"status={sign_again_before['status']}")

        server.kill()
        server.start()
        client = login(args.port, account)
        sign_info_restart = dsign_info(client)
        sign_snap_restart = role_snapshot(client)
        sign_again_restart = dsign_sign(client)
        client.close()
        sign_month_restart = (sign_info_restart["months"][0]
                              if sign_info_restart["months"] else None)
        failures += not step(
            "the signed day, bitmap and total survived a SIGKILL",
            sign_info_restart["consumed"] and sign_info_restart["today_signed"] == 1
            and sign_info_restart["history_total"] == 1
            and sign_month_restart is not None
            and sign_month_restart["bitmap"] == want_bitmap
            and sign_month_restart["signed_days"] == 1
            and sign_snap_restart["gold"] == sign_snap_after["gold"]
            and sign_snap_restart["coin"] == sign_snap_after["coin"],
            f"today={sign_info_restart['today_signed']} "
            f"total={sign_info_restart['history_total']} "
            f"bitmap={hex(sign_month_restart['bitmap']) if sign_month_restart else None} "
            f"want={hex(want_bitmap)} diamond {sign_snap_after['gold']} -> "
            f"{sign_snap_restart['gold']}")
        failures += not step(
            "the persisted day keeps the second sign refused after the restart",
            sign_again_restart["status"] == 2,
            f"status={sign_again_restart['status']}")

        print("phase 22: 补签 (cs_dSign_reSign 0x420A) charge, reward and SIGKILL")
        # The dialog sends the month card's start time + day and the client already
        # compared the wallet with xml/sign's `price`; the server must charge that
        # same price, pay the row once and answer 2 / 3 for "钻石不足" /
        # "已经补签过". Yesterday may fall in the previous month, which is fine:
        # daily_sign is keyed by the full local date.
        yday_tm = time.localtime(time.time() - 86400)
        yday = yday_tm.tm_mday
        ystart = int(time.mktime((yday_tm.tm_year, yday_tm.tm_mon, 1, 0, 0, 0, 0, 0, -1)))
        ykey = yday_tm.tm_year * 10000 + yday_tm.tm_mon * 100 + yday
        con = sqlite3.connect(args.db)
        resign_role_id = con.execute("SELECT id FROM role WHERE name=?1",
                                     (account,)).fetchone()[0]
        con.close()
        # A short wallet: status 2 and the day must stay unwritten.
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET diamond=0 WHERE id=?1", (resign_role_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        broke_before = role_snapshot(client)
        resign_broke = dsign_resign(client, ystart, yday)
        client.close()
        con = sqlite3.connect(args.db)
        resign_rows_broke = con.execute(
            "SELECT COUNT(*) FROM daily_sign WHERE role_id=?1 AND day=?2",
            (resign_role_id, ykey)).fetchone()[0]
        con.close()
        failures += not step(
            "a 补签 without enough 钻石 answers 2 and does not write the day",
            broke_before["gold"] == 0 and resign_broke["status"] == 2
            and resign_rows_broke == 0,
            f"diamond={broke_before['gold']} status={resign_broke['status']} "
            f"rows={resign_rows_broke}")
        # A funded wallet: status 1, the day's row paid and one daily_sign row.
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET diamond=100000 WHERE id=?1", (resign_role_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        resign_before = role_snapshot(client)
        resign_ok = dsign_resign(client, ystart, yday)
        resign_after = role_snapshot(client)
        client.close()
        want_resign = sign_day_rewards(yday)
        resign_price = sign_day_price(yday)
        resign_diamond = sum(value for kind, value, _ in resign_ok["rewards"] if kind == 2)
        con = sqlite3.connect(args.db)
        resign_rows = con.execute(
            "SELECT COUNT(*) FROM daily_sign WHERE role_id=?1 AND day=?2",
            (resign_role_id, ykey)).fetchone()[0]
        con.close()
        failures += not step(
            "a funded 补签 charges the price, pays the row and writes daily_sign",
            resign_ok["status"] == 1 and resign_ok["trailing"] == 0
            and [(kind, value) for kind, value, _ in resign_ok["rewards"]] == want_resign
            and resign_price > 0 and resign_rows == 1
            and resign_after["gold"] == resign_before["gold"] - resign_price + resign_diamond,
            f"status={resign_ok['status']} rewards={resign_ok['rewards']} "
            f"want={want_resign} price={resign_price} diamond "
            f"{resign_before['gold']} -> {resign_after['gold']} rows={resign_rows}")
        # SIGKILL: the total and the refusal both survive.
        server.kill()
        server.start()
        client = login(args.port, account)
        resign_info_restart = dsign_info(client)
        resign_again = dsign_resign(client, ystart, yday)
        resign_snap_restart = role_snapshot(client)
        client.close()
        failures += not step(
            "the 补签 day and its charge survive a SIGKILL",
            resign_info_restart["history_total"] == 2
            and resign_again["status"] == 3
            and resign_snap_restart["gold"] == resign_after["gold"],
            f"total={resign_info_restart['history_total']} "
            f"status={resign_again['status']} diamond "
            f"{resign_after['gold']} -> {resign_snap_restart['gold']}")

        print("phase 23: 新签到 7 天箱 (0x420C) pays once per cycle and survives a SIGKILL")
        # The 7-day box wants seven consecutive signed days, which would cost real
        # 钻 through 补签, so the five missing days are seeded straight into
        # daily_sign (the same rows cs_dSign_reSign would write) and the server
        # recomputes SevenConDays on login.
        role_id = resign_role_id
        con = sqlite3.connect(args.db)
        for back in range(2, 7):
            seeded = time.localtime(time.time() - back * 86400)
            con.execute("INSERT OR IGNORE INTO daily_sign(role_id,day) VALUES(?1,?2)",
                        (role_id, seeded.tm_year * 10000 + seeded.tm_mon * 100 + seeded.tm_mday))
        con.commit()
        con.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        seven_info = dsign_info(client)
        seven_before = role_snapshot(client)
        seven_bag_before = dict(bag_items(client))
        want_seven = sign_seven_rewards()
        want_seven_items = [value for kind, value in want_seven if kind == 6]
        want_seven_delta = {}
        for item_id in want_seven_items:
            want_seven_delta[item_id] = want_seven_delta.get(item_id, 0) + 1
        seven_result = dsign_seven(client)
        seven_after = role_snapshot(client)
        seven_bag_after = dict(bag_items(client))
        seven_again = dsign_seven(client)
        seven_snap_before_restart = role_snapshot(client)
        client.close()
        con = sqlite3.connect(args.db)
        seven_progress = con.execute(
            "SELECT seven_claimed,seven_streak FROM dsign_progress WHERE role_id=?1",
            (role_id,)).fetchone()
        con.close()
        failures += not step(
            "a seven-day streak pays xml/sign's <senvenreward> and records the cycle",
            seven_info["seven_days"] >= 7
            and seven_result["status"] == 1 and seven_result["trailing"] == 0
            and [(kind, value) for kind, value, _ in seven_result["rewards"]] == want_seven
            and seven_progress == (1, seven_info["seven_days"])
            and seven_after["coin"] == seven_before["coin"]
            and seven_after["gold"] == seven_before["gold"],
            f"streak={seven_info['seven_days']} status={seven_result['status']} "
            f"rewards={seven_result['rewards']} want={want_seven} "
            f"dsign_progress={seven_progress}")
        failures += not step(
            "the seven-day box puts its items in the bag",
            all(seven_bag_after.get(item, 0) == seven_bag_before.get(item, 0) + count
                for item, count in want_seven_delta.items()),
            f"items={want_seven_items} bag={seven_bag_before} -> {seven_bag_after}")
        failures += not step(
            "a second 7-day claim in the same streak answers 2",
            seven_again["status"] == 2 and seven_again["rewards"] == [],
            f"status={seven_again['status']}")
        server.kill()
        server.start()
        client = login(args.port, account)
        seven_again_restart = dsign_seven(client)
        seven_snap_restart = role_snapshot(client)
        client.close()
        failures += not step(
            "the paid 7-day cycle survives a SIGKILL",
            seven_again_restart["status"] == 2
            and seven_snap_restart["gold"] == seven_snap_before_restart["gold"],
            f"status={seven_again_restart['status']} diamond "
            f"{seven_snap_before_restart['gold']} -> {seven_snap_restart['gold']}")

        print("phase 24: 新签到 月奖 (0x420E) pays once per month and survives a SIGKILL")
        # The seeded week also satisfies the monthly box's lowest tier (2 days).
        client = login(args.port, account)
        month_info_before = dsign_info(client)
        month_row_before = (month_info_before["months"][0]
                            if month_info_before["months"] else None)
        want_month = [(6, item_id) for item_id in sign_month_items(local_now.tm_mon)]
        # xml/sign can name the same fragment twice in one month (11 月 is
        # 4931/4931), and the server pays one per column.
        want_month_delta = {}
        for item_id in sign_month_items(local_now.tm_mon):
            want_month_delta[item_id] = want_month_delta.get(item_id, 0) + 1
        month_bag_before = dict(bag_items(client))
        month_result = dsign_mon(client)
        month_bag_after = dict(bag_items(client))
        month_repeat = dsign_mon(client)
        month_info_after = dsign_info(client)
        month_row_after = (month_info_after["months"][0]
                           if month_info_after["months"] else None)
        client.close()
        con = sqlite3.connect(args.db)
        month_row = con.execute(
            "SELECT claimed FROM dsign_month WHERE role_id=?1 AND month=?2",
            (role_id, local_now.tm_year * 100 + local_now.tm_mon)).fetchone()
        con.close()
        failures += not step(
            "the monthly box pays the month's fragments and marks the month claimed",
            month_row_before is not None and month_row_before["signed_days"] >= 2
            and month_row_before["claimed"] == 0
            and month_result["status"] == 1 and month_result["trailing"] == 0
            and [(kind, value) for kind, value, _ in month_result["rewards"]] == want_month
            and month_row is not None and month_row[0] == 1
            and month_row_after is not None and month_row_after["claimed"] == 1
            and all(month_bag_after.get(item_id, 0) == month_bag_before.get(item_id, 0) + count
                    for item_id, count in want_month_delta.items()),
            f"signed_days={month_row_before and month_row_before['signed_days']} "
            f"status={month_result['status']} rewards={month_result['rewards']} "
            f"want={want_month} row={month_row} claimed="
            f"{month_row_after and month_row_after['claimed']} "
            f"bag={month_bag_before} -> {month_bag_after}")
        failures += not step(
            "a second monthly claim answers 2 (已经领取)",
            month_repeat["status"] == 2 and month_repeat["rewards"] == [],
            f"status={month_repeat['status']}")
        server.kill()
        server.start()
        client = login(args.port, account)
        month_again_restart = dsign_mon(client)
        month_info_restart = dsign_info(client)
        month_row_restart = (month_info_restart["months"][0]
                             if month_info_restart["months"] else None)
        client.close()
        failures += not step(
            "the claimed month survives a SIGKILL",
            month_again_restart["status"] == 2
            and month_row_restart is not None and month_row_restart["claimed"] == 1,
            f"status={month_again_restart['status']} claimed="
            f"{month_row_restart and month_row_restart['claimed']}")

        print("phase 25: 新签到 喂养 (0x4210) records one day and survives a SIGKILL")
        client = login(args.port, account)
        feed_first = dsign_feed(client)
        feed_repeat = dsign_feed(client)
        client.close()
        con = sqlite3.connect(args.db)
        feed_row = con.execute("SELECT feed_day FROM dsign_progress WHERE role_id=?1",
                               (role_id,)).fetchone()
        con.close()
        today_key = int(time.strftime("%Y%m%d"))
        failures += not step(
            "cs_dSign_mark_mon records today once and answers 2 afterwards",
            feed_first["status"] == 1 and feed_first["trailing"] == 0
            and feed_repeat["status"] == 2 and feed_repeat["trailing"] == 0
            and feed_row is not None and feed_row[0] == today_key,
            f"first={feed_first['status']} repeat={feed_repeat['status']} "
            f"feed_day={feed_row and feed_row[0]} want={today_key}")
        server.kill()
        server.start()
        client = login(args.port, account)
        feed_restart = dsign_feed(client)
        client.close()
        failures += not step(
            "the 喂养 day survives a SIGKILL",
            feed_restart["status"] == 2, f"status={feed_restart['status']}")

        print("phase 26: 月奖 refuses a month below the lowest tier (status 4)")
        # Drop this month's sign rows and the claim flag: the box must answer 4
        # (签到天数不足最低奖励) without paying anything or writing a claim row.
        con = sqlite3.connect(args.db)
        con.execute("DELETE FROM daily_sign WHERE role_id=?1 AND day/100=?2",
                    (role_id, local_now.tm_year * 100 + local_now.tm_mon))
        con.execute("DELETE FROM dsign_month WHERE role_id=?1", (role_id,))
        con.commit()
        con.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        month_info_empty = dsign_info(client)
        month_row_empty = (month_info_empty["months"][0]
                           if month_info_empty["months"] else None)
        bag_before_short = dict(bag_items(client))
        month_short = dsign_mon(client)
        bag_after_short = dict(bag_items(client))
        client.close()
        con = sqlite3.connect(args.db)
        month_rows_short = con.execute(
            "SELECT COUNT(*) FROM dsign_month WHERE role_id=?1", (role_id,)).fetchone()[0]
        con.close()
        failures += not step(
            "a month below the lowest tier answers 4 and pays nothing",
            month_row_empty is not None and month_row_empty["signed_days"] == 0
            and month_short["status"] == 4 and month_short["trailing"] == 0
            and month_short["rewards"] == [] and month_rows_short == 0
            and bag_after_short == bag_before_short,
            f"signed_days={month_row_empty and month_row_empty['signed_days']} "
            f"status={month_short['status']} rows={month_rows_short} "
            f"bag={bag_before_short} -> {bag_after_short}")

        print("phase 27: 任务 (0x4E87/0x4E89) pays one claim and survives a SIGKILL")
        # Phase 3 cleared both dungeons of chapter 1001, which is exactly task
        # 20085's condition (104 = 通关整章, target 1001), so this role always has
        # one claimable task whose payout is in xml/task.
        tasks = task_table()
        client = login(args.port, account)
        info_before, info_consumed = task_info(client)
        counts_before = [len(section) for section in info_before]
        want_counts = [sum(1 for row in tasks.values() if row["type"] == kind)
                       for kind in TASK_WIRE_ORDER]
        # 404 膜拜钻石兽 (type 6) only sends the active task, so a role with no
        # active worship task has an empty wor section.
        want_counts[4] = 0
        rows_before = {task_id: (status, value)
                       for section in info_before
                       for task_id, status, value in section}
        want_diamond = sum(count for item_id, count in tasks[20085]["rewards"]
                           if item_id == 20008)
        diamond_before = role_snapshot(client)["gold"]
        claim_result = task_operate(client, 2, 20085)
        diamond_after = role_snapshot(client)["gold"]
        client.close()
        con = sqlite3.connect(args.db)
        task_row = con.execute("SELECT status,value FROM task WHERE role_id=?1 AND task_id=20085",
                               (role_id,)).fetchone()
        con.close()
        failures += not step(
            "cs_task_get_info reports the six xml/task lists and 20085 as 可领取 (3)",
            info_consumed and counts_before == want_counts
            and rows_before.get(20085) == (3, 1) and rows_before.get(20086) == (2, 0),
            f"counts={counts_before} want={want_counts} "
            f"20085={rows_before.get(20085)} 20086={rows_before.get(20086)}")
        failures += not step(
            "cs_task_operate pays 20085 once and stores the claim as a task row",
            claim_result["type"] == tasks[20085]["type"]
            and claim_result["task_id"] == 20085
            and claim_result["status"] == 4 and claim_result["trailing"] == 0
            and [(kind, value) for kind, value, _ in claim_result["rewards"]]
            == task_wire_rewards(tasks[20085]["rewards"])
            and diamond_after == diamond_before + want_diamond
            and task_row is not None and task_row[0] == 4 and task_row[1] == 1,
            f"type={claim_result['type']} status={claim_result['status']} "
            f"rewards={claim_result['rewards']} diamond {diamond_before} -> {diamond_after} "
            f"row={task_row}")
        server.kill()
        server.start()
        client = login(args.port, account)
        repeat_restart = task_operate(client, 2, 20085)
        info_restart, info_restart_consumed = task_info(client)
        diamond_restart = role_snapshot(client)["gold"]
        client.close()
        rows_restart = {task_id: (status, value)
                        for section in info_restart
                        for task_id, status, value in section}
        failures += not step(
            "the paid task survives a SIGKILL and is not paid twice",
            info_restart_consumed
            and rows_restart.get(20085) == (4, 1)
            and repeat_restart["status"] == 4 and repeat_restart["rewards"] == []
            and repeat_restart["trailing"] == 0
            and diamond_restart == diamond_after,
            f"info={rows_restart.get(20085)} status={repeat_restart['status']} "
            f"rewards={repeat_restart['rewards']} diamond={diamond_after} -> {diamond_restart}")

        print("phase 28: 任务宝箱 (活跃度 boxes) and the daily-task reset")
        # The boxes of the 任务 page need 活跃度, which is nothing but a bag stack of
        # `xml/item` 20038 (`<Item Id="20038" Type="19" Name="活跃度">`, paid by the
        # daily tasks). The level of this role puts it in the first band, so rows
        # 70001..70005 answer it; seeding the stack is the same "edit the database,
        # re-read the panel" move phases 9/10 use, and it is the only way to reach
        # them without the 19 daily condition families the server does not track.
        activity = 90  # 70001 (40) and 70002 (80) open, 70003 (120) stays shut
        con = sqlite3.connect(args.db)
        con.execute("INSERT INTO item(role_id,item_id,count) VALUES(?1,20038,?2) "
                    "ON CONFLICT(role_id,item_id) DO UPDATE SET count=?2", (role_id, activity))
        con.commit()
        con.close()
        server.kill()
        server.start()
        tasks = task_table()
        client = login(args.port, account)
        boxes_before = {task_id: (status, value) for section in task_info(client)[0]
                        for task_id, status, value in section}
        wallet_before = role_snapshot(client)
        bag_before_box = dict(bag_items(client))
        box_claim = task_operate(client, 2, 70001)
        wallet_after = role_snapshot(client)
        bag_after_box = dict(bag_items(client))
        client.close()
        con = sqlite3.connect(args.db)
        box_row = con.execute("SELECT status,value,day FROM task WHERE role_id=?1 "
                              "AND task_id=70001", (role_id,)).fetchone()
        con.close()
        want_gold = sum(count for item_id, count in tasks[70001]["rewards"] if item_id == 20007)
        want_diamond = sum(count for item_id, count in tasks[70001]["rewards"]
                           if item_id == 20008)
        want_items = {item_id: count for item_id, count in tasks[70001]["rewards"]
                      if item_id not in (20006, 20007, 20008, 20041)}
        want_box_rows = {box: (3, tasks[box]["condition"][1]) for box in (70001, 70002)
                         if activity >= tasks[box]["condition"][1]}
        failures += not step(
            "a seeded 活跃度 stack opens the band's boxes and one claim pays its row",
            all(boxes_before.get(box) == state for box, state in want_box_rows.items())
            and boxes_before.get(70003) == (2, min(activity, tasks[70003]["condition"][1]))
            and box_claim["type"] == tasks[70001]["type"]
            and box_claim["task_id"] == 70001 and box_claim["status"] == 4
            and box_claim["trailing"] == 0
            and [(kind, value) for kind, value, _ in box_claim["rewards"]]
            == task_wire_rewards(tasks[70001]["rewards"])
            and wallet_after["coin"] == wallet_before["coin"] + want_gold
            and wallet_after["gold"] == wallet_before["gold"] + want_diamond
            and all(bag_after_box.get(item, 0) == bag_before_box.get(item, 0) + count
                    for item, count in want_items.items())
            and box_row is not None and box_row[0] == 4
            and box_row[1] == tasks[70001]["condition"][1]
            and box_row[2] > 0,
            f"boxes={ {box: boxes_before.get(box) for box in (70001, 70002, 70003)} } "
            f"want={want_box_rows} claim=({box_claim['status']},{box_claim['rewards']}) "
            f"coin {wallet_before['coin']}->{wallet_after['coin']} "
            f"diamond {wallet_before['gold']}->{wallet_after['gold']} row={box_row}")
        server.kill()
        server.start()
        client = login(args.port, account)
        repeat_box = task_operate(client, 2, 70001)
        boxes_restart = {task_id: (status, value) for section in task_info(client)[0]
                         for task_id, status, value in section}
        wallet_restart = role_snapshot(client)
        client.close()
        failures += not step(
            "the paid box survives a SIGKILL and stays closed",
            boxes_restart.get(70001) == (4, tasks[70001]["condition"][1])
            and repeat_box["status"] == 4 and repeat_box["rewards"] == []
            and repeat_box["trailing"] == 0
            and wallet_restart["gold"] == wallet_after["gold"]
            and wallet_restart["coin"] == wallet_after["coin"],
            f"70001={boxes_restart.get(70001)} status={repeat_box['status']} "
            f"rewards={repeat_box['rewards']} coin={wallet_restart['coin']}")
        # schema v23: a daily row (xml/task type 2) whose stored claim day is not
        # today reads as unclaimed again, while the permanent claim of phase 27
        # (20085, type 3) does not. Rewinding only day 70001 keeps both in one
        # reply, which is what makes the "type 2 resets, type 3 does not" claim
        # checkable without a second account.
        con = sqlite3.connect(args.db)
        con.execute("UPDATE task SET day = 20000101 WHERE role_id=?1 AND task_id=70001",
                    (role_id,))
        con.commit()
        con.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        boxes_next_day = {task_id: (status, value) for section in task_info(client)[0]
                          for task_id, status, value in section}
        reclaim = task_operate(client, 2, 70001)
        wallet_reclaim = role_snapshot(client)
        third_claim = task_operate(client, 2, 70001)
        client.close()
        con = sqlite3.connect(args.db)
        reclaimed_row = con.execute("SELECT status,value,day FROM task WHERE role_id=?1 "
                                    "AND task_id=70001", (role_id,)).fetchone()
        con.close()
        failures += not step(
            "a daily claim from an older day is claimable again (schema v23)",
            boxes_next_day.get(70001) == (3, tasks[70001]["condition"][1])
            and boxes_next_day.get(20085) == (4, 1)
            and reclaim["status"] == 4 and reclaim["rewards"] != []
            and wallet_reclaim["gold"] == wallet_after["gold"] + want_diamond
            and wallet_reclaim["coin"] == wallet_after["coin"] + want_gold
            # The reclaim has to re-stamp the day, otherwise the row stays
            # "paid on an older day" (i.e. claimable) forever and pays the task
            # on every later day without a second guard.
            and reclaimed_row is not None and reclaimed_row[0] == 4
            and reclaimed_row[2] == int(time.strftime("%Y%m%d"))
            and third_claim["status"] == 4 and third_claim["rewards"] == [],
            f"70001={boxes_next_day.get(70001)} 20085={boxes_next_day.get(20085)} "
            f"status={reclaim['status']} rewards={reclaim['rewards']} "
            f"coin={wallet_reclaim['coin']} diamond={wallet_reclaim['gold']} "
            f"row={reclaimed_row} third={third_claim['status']}/{third_claim['rewards']}")

        print("phase 29: 日常计数器 (购买体力 131 / 消耗钻石 145) and the day rollover")
        client = login(args.port, account)
        info_before_ctr, _ = task_info(client)
        rows_before_ctr = {task_id: (status, value) for section in info_before_ctr
                           for task_id, status, value in section}
        tasks_all = task_table()
        buy_rows = sorted(tid for tid, row in tasks_all.items() if row["condition"][0] == 131)
        spend_rows = sorted(tid for tid, row in tasks_all.items()
                            if row["condition"][0] == 145)
        spend_target = tasks_all[spend_rows[0]]["condition"][1]

        def counter_values() -> dict[int, int]:
            """The role's role_daily rows as {key: value} (empty when stale)."""
            con = sqlite3.connect(args.db)
            rows = con.execute("SELECT day,key,value FROM role_daily WHERE role_id=?1",
                               (role_id,)).fetchall()
            con.close()
            if not rows or any(day != int(time.strftime("%Y%m%d")) for day, _, _ in rows):
                return {}
            return {key: value for _, key, value in rows}

        counters_pre = counter_values()
        diamond_pre = role_snapshot(client)["gold"]
        buy_status = Reader(client.call(CMD_ROLE_BUY_ENERGY,
                                        struct.pack(">B", 1)).payload).u8()
        charged = diamond_pre - role_snapshot(client)["gold"]
        info_after_ctr, _ = task_info(client)
        rows_after_ctr = {task_id: (status, value) for section in info_after_ctr
                          for task_id, status, value in section}
        client.close()
        counters_post = counter_values()
        # Only the two keys this phase moves: 3/4 (world-boss windows) are written
        # by the nanm fights of the earlier phases whenever the suite happens to
        # run inside 12:30-13:30 / 20:00-21:00, and phase 30 owns those.
        want_counters = {1: counters_pre.get(1, 0) + 1,
                         2: counters_pre.get(2, 0) + charged}
        want_state = lambda target, value: ((3 if value >= target else 2),
                                           min(value, target))
        failures += not step(
            "a refill feeds role_daily and the 131/145 rows read it back",
            buy_status == 1 and charged > 0
            and all(counters_post.get(key) == value for key, value in want_counters.items())
            and all(rows_after_ctr.get(tid)
                    == want_state(1, counters_post.get(1, 0)) for tid in buy_rows)
            and all(rows_after_ctr.get(tid)
                    == want_state(spend_target, counters_post.get(2, 0))
                    for tid in spend_rows)
            and all(rows_before_ctr.get(tid) == rows_before_ctr.get(buy_rows[0])
                    for tid in buy_rows),
            f"buy_status={buy_status} charged={charged} pre={counters_pre} "
            f"post={counters_post} want={want_counters} "
            f"131 post={[rows_after_ctr.get(t) for t in buy_rows]} "
            f"145 post={[rows_after_ctr.get(t) for t in spend_rows]}")
        server.kill()
        server.start()
        client = login(args.port, account)
        info_restart_ctr, _ = task_info(client)
        rows_restart_ctr = {task_id: (status, value) for section in info_restart_ctr
                            for task_id, status, value in section}
        client.close()
        failures += not step(
            "the counters survive a SIGKILL",
            all(rows_restart_ctr.get(tid) == (3, 1) for tid in buy_rows)
            and all(rows_restart_ctr.get(tid) == rows_after_ctr.get(tid) for tid in spend_rows),
            f"131={[rows_restart_ctr.get(t) for t in buy_rows]} "
            f"145={[rows_restart_ctr.get(t) for t in spend_rows]}")
        # A counter from an older day must read as zero (this is what reopens the
        # daily task cards every morning); nothing has to rewrite the rows, the
        # accessor compares the stored day against today.
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role_daily SET day = 20000101 WHERE role_id=?1", (role_id,))
        con.commit()
        con.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        info_stale_ctr, _ = task_info(client)
        rows_stale_ctr = {task_id: (status, value) for section in info_stale_ctr
                          for task_id, status, value in section}
        refused_buy_row = task_operate(client, 2, buy_rows[0])
        client.close()
        failures += not step(
            "a counter from an older day reads as zero again",
            all(rows_stale_ctr.get(tid) == (2, 0) for tid in buy_rows + spend_rows)
            and refused_buy_row["status"] == 2 and refused_buy_row["rewards"] == [],
            f"131={[rows_stale_ctr.get(t) for t in buy_rows]} "
            f"145={[rows_stale_ctr.get(t) for t in spend_rows]} "
            f"claim={refused_buy_row['status']}")

        print("phase 30: 世界首领时段 (3004 12:30-13:30 / 3003 20:00-21:00) with a pinned clock")
        # The two windows are judged at fight time against the local clock, and
        # PKQ_DAILY_CLOCK=HH:MM pins only the time of day, so every branch below is
        # reachable at any hour (the calendar day still comes from the host).
        task_window = task_table()
        noon_rows = sorted(tid for tid, row in task_window.items()
                           if row["condition"][0] == 3004)
        night_rows = sorted(tid for tid, row in task_window.items()
                            if row["condition"][0] == 3003)

        def window_rows(client) -> dict[int, tuple[int, int]]:
            info, _ = task_info(client)
            return {tid: (status, value) for section in info
                    for tid, status, value in section}

        def day_counters() -> dict[int, int]:
            """role_daily as {key: value}, dropping rows from an older day."""
            con = sqlite3.connect(args.db)
            rows = con.execute("SELECT day,key,value FROM role_daily WHERE role_id=?1",
                               (role_id,)).fetchall()
            con.close()
            today = int(time.strftime("%Y%m%d"))
            return {key: value for day, key, value in rows if day == today}

        # 09:00 sits outside both windows, so a challenge must not move keys 3/4.
        # Phases 1-29 fight the boss at the host's real clock, so during a live
        # 12:30/20:00 window they can already have written 3/4; drop those two
        # counters (131/145 belong to phase 29) to start from a known zero. Phase
        # 29 left counters 1/2 on a 2000-01-01 row, i.e. stale, which is also what
        # proves a stale row cannot open a window task. The server is stopped
        # before the delete so the shutdown save cannot write the old rows back.
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("DELETE FROM role_daily WHERE role_id=?1 AND key IN (3,4)", (role_id,))
        con.commit()
        con.close()
        server.start({"PKQ_DAILY_CLOCK": "09:00"})
        client = login(args.port, account)
        client.call(CMD_NANM_FIGHT)
        rows_off = window_rows(client)
        counters_off = day_counters()
        client.close()
        failures += not step(
            "a challenge outside both windows leaves 3003/3004 unclaimed",
            len(noon_rows) == 4 and len(night_rows) == 4
            and all(rows_off.get(tid) == (2, 0) for tid in noon_rows + night_rows)
            and 3 not in counters_off and 4 not in counters_off,
            f"3004={[rows_off.get(t) for t in noon_rows]} "
            f"3003={[rows_off.get(t) for t in night_rows]} counters={counters_off}")

        # 12:45 is inside 3004 only: one challenge makes the four 12:30 rows
        # claimable and must leave the 20:00 family alone.
        server.stop()
        server.start({"PKQ_DAILY_CLOCK": "12:45"})
        client = login(args.port, account)
        client.call(CMD_NANM_FIGHT)
        rows_noon = window_rows(client)
        counters_noon = day_counters()
        client.close()
        failures += not step(
            "a 12:45 challenge opens the 3004 rows and only them",
            all(rows_noon.get(tid) == (3, 1) for tid in noon_rows)
            and all(rows_noon.get(tid) == (2, 0) for tid in night_rows)
            and counters_noon == {3: 1},
            f"3004={[rows_noon.get(t) for t in noon_rows]} "
            f"3003={[rows_noon.get(t) for t in night_rows]} counters={counters_noon}")

        # The counter is a normal role_daily row, so it has to survive a SIGKILL
        # and pay through the ordinary claim path (活跃度 + 500000 金币). The
        # restart drops the probe: at 09:xx the stored counter is what keeps the
        # rows claimable, not the clock.
        server.kill()
        server.start()
        client = login(args.port, account)
        rows_kept = window_rows(client)
        wallet_before_nanm = role_snapshot(client)
        bag_before_nanm = dict(bag_items(client))
        noon_claim = task_operate(client, 2, noon_rows[0])
        wallet_after_nanm = role_snapshot(client)
        bag_after_nanm = dict(bag_items(client))
        client.close()
        noon_row = task_window[noon_rows[0]]
        want_noon_activity = sum(count for item_id, count in noon_row["rewards"]
                                 if item_id == 20038)
        want_noon_gold = sum(count for item_id, count in noon_row["rewards"]
                             if item_id == 20007)
        failures += not step(
            "the noon counter survives a SIGKILL and pays its row",
            all(rows_kept.get(tid) == (3, 1) for tid in noon_rows)
            and all(rows_kept.get(tid) == (2, 0) for tid in night_rows)
            and noon_claim["type"] == noon_row["type"]
            and noon_claim["task_id"] == noon_rows[0]
            and noon_claim["status"] == 4 and noon_claim["trailing"] == 0
            and [(kind, value) for kind, value, _ in noon_claim["rewards"]]
            == task_wire_rewards(noon_row["rewards"])
            and wallet_after_nanm["coin"] == wallet_before_nanm["coin"] + want_noon_gold
            and bag_after_nanm.get(20038, 0)
            == bag_before_nanm.get(20038, 0) + want_noon_activity,
            f"3004={[rows_kept.get(t) for t in noon_rows]} "
            f"3003={[rows_kept.get(t) for t in night_rows]} "
            f"claim={noon_claim['status']} rewards={noon_claim['rewards']} "
            f"coin {wallet_before_nanm['coin']}->{wallet_after_nanm['coin']} "
            f"activity {bag_before_nanm.get(20038)}->{bag_after_nanm.get(20038)}")

        # 20:30 opens 3003 on top of the 3004 counter, and the already-paid noon
        # row stays paid (type 2 claims are per day, not per counter).
        server.stop()
        server.start({"PKQ_DAILY_CLOCK": "20:30"})
        client = login(args.port, account)
        client.call(CMD_NANM_FIGHT)
        rows_night = window_rows(client)
        counters_night = day_counters()
        night_claim = task_operate(client, 2, night_rows[0])
        client.close()
        night_row = task_window[night_rows[0]]
        want_night_activity = sum(count for item_id, count in night_row["rewards"]
                                  if item_id == 20038)
        failures += not step(
            "a 20:30 challenge opens the 3003 rows and pays one",
            all(rows_night.get(tid) == (3, 1) for tid in night_rows)
            and rows_night.get(noon_rows[0]) == (4, 1)
            and all(rows_night.get(tid) == (3, 1) for tid in noon_rows[1:])
            and counters_night == {3: 1, 4: 1}
            and night_claim["status"] == 4
            and [(kind, value) for kind, value, _ in night_claim["rewards"]]
            == task_wire_rewards(night_row["rewards"])
            and want_night_activity == 20,
            f"3003={[rows_night.get(t) for t in night_rows]} "
            f"3004={[rows_night.get(t) for t in noon_rows]} counters={counters_night} "
            f"claim={night_claim['status']} rewards={night_claim['rewards']}")

        # 13:30 and 21:00 are the exclusive ends of the two windows: a challenge
        # right on the boundary must not move either counter.
        server.stop()
        server.start({"PKQ_DAILY_CLOCK": "13:30"})
        client = login(args.port, account)
        client.call(CMD_NANM_FIGHT)
        counters_edge = day_counters()
        client.close()
        server.stop()
        server.start({"PKQ_DAILY_CLOCK": "21:00"})
        client = login(args.port, account)
        client.call(CMD_NANM_FIGHT)
        counters_edge = day_counters()
        client.close()
        failures += not step(
            "13:30 and 21:00 are outside their windows (half-open)",
            counters_edge == {3: 1, 4: 1},
            f"counters={counters_edge}")

        # Ageing the counter row reopens the unclaimed window rows, exactly like
        # the other daily families: the stored day is the only reset trigger.
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role_daily SET day = 20000101 WHERE role_id=?1", (role_id,))
        con.commit()
        con.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        rows_window_stale = window_rows(client)
        refused_night = task_operate(client, 2, night_rows[1])
        client.close()
        failures += not step(
            "yesterday's window counters read as zero again",
            all(rows_window_stale.get(tid) == (2, 0)
                for tid in noon_rows[1:] + night_rows[1:])
            and rows_window_stale.get(noon_rows[0]) == (4, 1)
            and rows_window_stale.get(night_rows[0]) == (4, 1)
            and refused_night["status"] == 2 and refused_night["rewards"] == [],
            f"3004={[rows_window_stale.get(t) for t in noon_rows]} "
            f"3003={[rows_window_stale.get(t) for t in night_rows]} "
            f"claim={refused_night['status']}")

        print("phase 31: sc_task_notify_change (0x4E8C) follows the daily counters")
        # The client caches the six lists in PM_TaskSystemInterface, so before this
        # frame a counter change only showed up after a client restart. The push
        # is gated on the session having asked for the list once (the real client
        # does that right after login), so every check below reads 0x4E87 and then
        # inspects the frames it flushed.
        def notify_frames(client) -> list[tuple[int, dict[int, tuple[int, int]], list[int], bool]]:
            """0x4E8C frames as (type, {taskId: (status, value)}, removed, consumed)."""
            frames = []
            for push in client.pushes:
                if push.cmd != CMD_TASK_NOTIFY_CHANGE:
                    continue
                r = Reader(push.payload)
                kind = r.u8()
                rows = {r.u32(): (r.u8(), r.u32()) for _ in range(r.u16())}
                removed = [r.u32() for _ in range(r.u16())]
                frames.append((kind, rows, removed, r.pos == len(r.data)))
            return frames

        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("DELETE FROM role_daily WHERE role_id=?1 AND key IN (3,4)", (role_id,))
        con.commit()
        con.close()
        server.start({"PKQ_DAILY_CLOCK": "12:45"})
        client = login(args.port, account)
        task_info(client)  # what the real client sends at login: enables the push
        client.pushes.clear()
        client.call(CMD_NANM_FIGHT)
        info_notify_noon, _ = task_info(client)
        rows_notify_noon = {tid: (status, value) for section in info_notify_noon
                            for tid, status, value in section}
        frames_noon = notify_frames(client)
        # 2203 (午间世界首领伤害前 N, xml/task 20172..20178) becomes claimable on
        # the same fight; it is the only type-3 family pushed here, because the
        # night counter (2202) is still 0. PM_TaskSystemInterface::updateTask
        # pops 成就完成 for every status-3 row in a type-3 frame.
        noon_rank_rows = sorted(tid for tid, row in task_window.items()
                                if row["type"] == 3 and row["condition"][0] == 2203)
        night_rank_rows = sorted(tid for tid, row in task_window.items()
                                 if row["type"] == 3 and row["condition"][0] == 2202)
        want_noon_rank = {tid: rows_notify_noon.get(tid) for tid in noon_rank_rows
                          if rows_notify_noon.get(tid, (0,))[0] == 3}
        client.close()
        failures += not step(
            "a 12:45 fight pushes the four 3004 rows",
            len(frames_noon) == 2
            and frames_noon[0][0] == 2
            and frames_noon[0][1] == {tid: rows_notify_noon.get(tid) for tid in noon_rows}
            and frames_noon[0][2] == [] and frames_noon[0][3],
            f"frames={frames_noon} "
            f"want={ {tid: rows_notify_noon.get(tid) for tid in noon_rows} }")
        failures += not step(
            "the same fight announces the noon ranking achievements once",
            len(frames_noon) == 2 and frames_noon[1][0] == 3
            and frames_noon[1][1] == want_noon_rank and len(want_noon_rank) > 0
            and frames_noon[1][2] == [] and frames_noon[1][3]
            and all(rows_notify_noon.get(tid, (0,))[0] != 3
                    for tid in night_rank_rows),
            f"frame={frames_noon[1] if len(frames_noon) > 1 else None} "
            f"want={want_noon_rank} night={[rows_notify_noon.get(t) for t in night_rank_rows]}")

        # A refill moves 131 (purchases) and 145 (diamonds), so one 0x4E8C must
        # carry both families, exactly as a fresh 0x4E88 would report them.
        client = login(args.port, account)
        task_info(client)
        client.pushes.clear()
        notify_buy = Reader(client.call(CMD_ROLE_BUY_ENERGY, struct.pack(">B", 1)).payload).u8()
        info_notify_buy, _ = task_info(client)
        rows_notify_buy = {tid: (status, value) for section in info_notify_buy
                           for tid, status, value in section}
        frames_buy = notify_frames(client)
        client.close()
        failures += not step(
            "a refill pushes the 131/145 rows",
            notify_buy == 1 and len(frames_buy) == 1
            and frames_buy[0][0] == 2
            and frames_buy[0][1] == {tid: rows_notify_buy.get(tid)
                                     for tid in buy_rows + spend_rows}
            and frames_buy[0][2] == [] and frames_buy[0][3],
            f"buy={notify_buy} frames={frames_buy} "
            f"want={ {tid: rows_notify_buy.get(tid) for tid in buy_rows + spend_rows} }")

        # A claim pays 活跃度 (20038), the only input of the 20 box rows, so the
        # push has to carry their fresh statuses (3 = open, 2 = closed).
        claimable_noon = next((tid for tid in noon_rows
                               if rows_notify_buy.get(tid, (0,))[0] == 3), None)
        client = login(args.port, account)
        task_info(client)
        client.pushes.clear()
        notify_claim = (task_operate(client, 2, claimable_noon)
                        if claimable_noon is not None else None)
        info_notify_claim, _ = task_info(client)
        rows_notify_claim = {tid: (status, value) for section in info_notify_claim
                             for tid, status, value in section}
        frames_claim = notify_frames(client)
        client.close()
        box_rows = sorted(tid for tid in task_window if 70001 <= tid <= 70020)
        failures += not step(
            "a claim pushes the 活跃度 box rows",
            claimable_noon is not None and notify_claim["status"] == 4
            and len(frames_claim) == 1 and frames_claim[0][0] == 2
            and frames_claim[0][1] == {tid: rows_notify_claim.get(tid) for tid in box_rows}
            and frames_claim[0][2] == [] and frames_claim[0][3]
            and any(rows_notify_claim.get(tid, (0,))[0] == 3 for tid in box_rows),
            f"claimable={claimable_noon} "
            f"status={None if notify_claim is None else notify_claim['status']} "
            f"frames={frames_claim} boxes={len(box_rows)}")

        # The gate: a socket that has not asked for the six lists gets no frame.
        # This is what makes the push safe before the client's task manager exists.
        client = login(args.port, account)
        client.pushes.clear()
        client.call(CMD_NANM_FIGHT)
        info_ungated, _ = task_info(client)  # the first 0x4E87 on this socket
        rows_ungated = {tid: (status, value) for section in info_ungated
                        for tid, status, value in section}
        frames_ungated = notify_frames(client)
        client.close()
        failures += not step(
            "the push is gated on the client having asked for the list",
            frames_ungated == []
            and any(rows_ungated.get(tid, (0,))[0] == 3 for tid in noon_rows),
            f"frames={frames_ungated} 3004={[rows_ungated.get(t) for t in noon_rows]}")

        # phase 32: 批 0 成长确认命令.  cs_ger_eat (0x28B6) spends a berry and
        # moves level/exp; cs_ger_up_rank (0x28B8) eats a duplicate spirit and
        # raises the survivor's star.  Both must survive a restart, and the
        # duplicate has to disappear from the database, which is the part the
        # client relies on (its reply makes it call removeGerByUID).
        client = login(args.port, account)
        ger_uid, ger_level, ger_exp, ger_star = ger_row(client)
        eat = Reader(client.call(CMD_GER_EAT,
                                 struct.pack(">QII", ger_uid, 32128, 1)).payload)
        eat_status = eat.u8(); eat_uid = eat.u64()
        _u, level_after_eat, exp_after_eat, _s = ger_row(client)
        client.close()
        failures += not step(
            "cs_ger_eat pays exp to the spirit and reports success",
            eat_status == 1 and eat_uid == ger_uid
            and (exp_after_eat != ger_exp or level_after_eat > ger_level),
            f"status={eat_status} exp={ger_exp}->{exp_after_eat} "
            f"level={ger_level}->{level_after_eat}")

        # Seed one duplicate of the same type/star so the success path is
        # reachable; the running world has the role cached, so this needs the
        # same stop/edit/start cycle the older phases use.
        server.stop()
        con = sqlite3.connect(args.db)
        role_id = con.execute("SELECT id FROM role WHERE name = ?",
                              (account,)).fetchone()[0]
        con.execute("INSERT INTO ger(role_id, type_id, star, level, exp) "
                    "SELECT role_id, type_id, star, level, 0 FROM ger "
                    "WHERE id = ?", (ger_uid,))
        dup_uid = con.execute("SELECT MAX(id) FROM ger WHERE role_id = ?",
                              (role_id,)).fetchone()[0]
        con.commit()
        con.close()
        server.start()

        client = login(args.port, account)
        up = Reader(client.call(CMD_GER_UP_RANK,
                                struct.pack(">QQ", ger_uid, dup_uid)).payload)
        up_status = up.u8(); up_uid = up.u64(); up_material = up.u64()
        _u, level_after, exp_after, star_after = ger_row(client)
        client.close()
        failures += not step(
            "cs_ger_up_rank consumes the duplicate and raises the survivor's star",
            up_status == 1 and up_uid == ger_uid and up_material == dup_uid
            and star_after == ger_star + 1,
            f"status={up_status} uid={up_uid} material={up_material} "
            f"star={ger_star}->{star_after}")

        con = sqlite3.connect(args.db)
        left = con.execute("SELECT COUNT(*) FROM ger WHERE role_id = ?",
                           (role_id,)).fetchone()[0]
        dup_gone = con.execute("SELECT COUNT(*) FROM ger WHERE id = ?",
                               (dup_uid,)).fetchone()[0]
        persisted = con.execute("SELECT level, exp, star FROM ger WHERE id = ?",
                                (ger_uid,)).fetchone()
        con.close()
        failures += not step(
            "the material is gone from the database and the growth survived restart",
            dup_gone == 0 and left == 1
            and persisted == (level_after, exp_after, star_after),
            f"left={left} dup={dup_gone} db={persisted} "
            f"wire={(level_after, exp_after, star_after)}")
        # phase 33: 资质 ( aptitude). The panel's own rules give the model: ten
        # 资质道具 (20326) + a sacrificed spirit + an exp item, where the
        # sacrificed spirit's 资质 exp becomes fuel scaled by the item's
        # exp_addition (20328 = 10000 -> x2.0). The result has to land in the DB
        # (both new ger columns) and still be there after a restart.
        server.stop()
        con = sqlite3.connect(args.db)
        role_id = con.execute("SELECT id FROM role WHERE name = ?",
                              (account,)).fetchone()[0]
        # Seed the sacrifice with 500 资质 exp so the fuel is a round number:
        # 500 * 2.0 = 1000, which is level 4 (thresholds 100/260/480/760/1100).
        con.execute("INSERT INTO ger(role_id, type_id, star, level, exp, "
                    "intelligence_lv, intelligence_exp) "
                    "SELECT role_id, type_id, star, level, 0, 3, 500 FROM ger "
                    "WHERE id = ?", (ger_uid,))
        sacrifice = con.execute("SELECT MAX(id) FROM ger WHERE role_id = ?",
                                (role_id,)).fetchone()[0]
        for item_id, count in ((GER_INTELLIGENCE_ITEM, 12),
                               (GER_INTELLIGENCE_EXP_ITEM, 2)):
            row = con.execute("SELECT count FROM item WHERE role_id = ? AND item_id = ?",
                              (role_id, item_id)).fetchone()
            if row is None:
                con.execute("INSERT INTO item(role_id, item_id, count) VALUES(?,?,?)",
                            (role_id, item_id, count))
            else:
                con.execute("UPDATE item SET count = ? WHERE role_id = ? AND item_id = ?",
                            (row[0] + count, role_id, item_id))
        con.commit()
        con.close()
        server.start()

        client = login(args.port, account)
        client.pushes.clear()
        intel_before = next(rec for rec in ger_records(client)
                            if rec["ger_id"] == ger_uid)
        up = Reader(client.call(CMD_GER_UP_INTELLIGENCE,
                                struct.pack(">QQI", ger_uid, sacrifice,
                                            GER_INTELLIGENCE_EXP_ITEM)).payload)
        intel_status = up.u8()
        intel_uid = up.u64() if intel_status == 0 else 0
        intel_level = up.u8() if intel_status == 0 else 0
        intel_exp = up.u64() if intel_status == 0 else 0
        complete = up.pos == len(up.data)
        # Pushes are queued behind the reply, so they only arrive with the next
        # command on the same socket (the same pattern the nanm/task steps use).
        client.call(CMD_GER_INFO)
        intel_after = next(rec for rec in ger_records(client)
                           if rec["ger_id"] == ger_uid)
        # The reply only carries the new level/exp, so the sacrifice has to be
        # announced separately (0x28be sc_ger_del) and the two spent stacks get
        # an incremental 0x2976 sc_item_update. Both reach the open panel.
        ger_del = next((p for p in client.pushes if p.cmd == 0x28BE), None)
        item_update = next((p for p in client.pushes if p.cmd == 0x2976), None)
        del_frame = Reader(ger_del.payload) if ger_del is not None else None
        del_rows = ([del_frame.u64() for _ in range(del_frame.u16())]
                    if del_frame is not None else [])
        upd_frame = Reader(item_update.payload) if item_update is not None else None
        upd_rows = ([(upd_frame.u64(), upd_frame.u32()) for _ in range(upd_frame.u16())]
                    if upd_frame is not None else [])
        client.close()
        failures += not step(
            "cs_ger_up_intelligence sacrifices a spirit and raises the 资质 level",
            intel_status == 0 and intel_uid == ger_uid and intel_level == 4
            and intel_exp == 1000 and complete,
            f"status={intel_status} uid={intel_uid} level={intel_level} "
            f"exp={intel_exp} complete={complete}")

        failures += not step(
            "the upgrade pushes sc_ger_del for the sacrifice and sc_item_update for the cost",
            del_rows == [sacrifice]
            and sorted(upd_rows) == sorted([(GER_INTELLIGENCE_ITEM, 2),
                                            (GER_INTELLIGENCE_EXP_ITEM, 1)]),
            f"del={del_rows} update={upd_rows}")

        # The rows 0x2903 hands the 详情 page are the bonus that level grants:
        # attr_addition of level 4 is 300 (万分比 = +3%), applied to 攻击 and 生命.
        # The ids are the *server* ids 2/3 -- the client maps them through
        # PM_DataHelper::serverAttrToClientAttr to 1 (攻击) and 2 (生命).
        client = login(args.port, account)
        preview = Reader(client.call(CMD_GER_INTELLIGENCE_PREVIEW,
                                     struct.pack(">Q", ger_uid)).payload)
        echo = preview.u64()
        rows = [(preview.u8(), preview.u8(), preview.u32())
                for _ in range(preview.u16())]
        client.close()
        failures += not step(
            "the preview lists the 攻击/生命 bonus of the new 资质 level",
            echo == ger_uid and [row[1] for row in rows] == [2, 3]
            and all(row[2] > 0 for row in rows) and preview.pos == len(preview.data),
            f"echo={echo} rows={rows}")
        failures += not step(
            "aptitude attr_addition boosts cs_ger_info attack/HP/fightPower "
            "by the preview's bonus and leaves speed unchanged",
            intel_after["intelligence_lv"] == 4
            and rows[0][2] > 0 and rows[1][2] > 0
            and intel_after["attack"] == intel_before["attack"] + rows[0][2]
            and intel_after["hp"] == intel_before["hp"] + rows[1][2]
            and intel_after["fight_power"]
            == intel_after["attack"] * 2 + intel_after["hp"]
            and intel_after["speed"] == intel_before["speed"],
            f"before={intel_before['attack']}/{intel_before['hp']} "
            f"after={intel_after['attack']}/{intel_after['hp']} "
            f"bonus={rows} fight={intel_after['fight_power']} "
            f"speed={intel_before['speed']}->{intel_after['speed']}")

        con = sqlite3.connect(args.db)
        sacrifice_gone = con.execute("SELECT COUNT(*) FROM ger WHERE id = ?",
                                     (sacrifice,)).fetchone()[0]
        persisted = con.execute("SELECT intelligence_lv, intelligence_exp FROM ger "
                                "WHERE id = ?", (ger_uid,)).fetchone()
        items_left = dict(con.execute(
            "SELECT item_id, count FROM item WHERE role_id = ? AND item_id IN (?,?)",
            (role_id, GER_INTELLIGENCE_ITEM, GER_INTELLIGENCE_EXP_ITEM)).fetchall())
        con.close()
        failures += not step(
            "the sacrifice, the ten 资质道具 and the exp item are gone and the level persisted",
            sacrifice_gone == 0 and persisted == (4, 1000)
            and items_left.get(GER_INTELLIGENCE_ITEM) == 2
            and items_left.get(GER_INTELLIGENCE_EXP_ITEM) == 1,
            f"sacrifice={sacrifice_gone} db={persisted} items={items_left}")

        # A restart must not resurrect the sacrifice nor reset the level.
        server.stop()
        server.start()
        client = login(args.port, account)
        again = Reader(client.call(CMD_GER_INTELLIGENCE_PREVIEW,
                                   struct.pack(">Q", ger_uid)).payload)
        again_echo = again.u64()
        again_rows = again.u16()
        intel_reloaded = next(rec for rec in ger_records(client)
                              if rec["ger_id"] == ger_uid)
        client.close()
        failures += not step(
            "the 资质 level survives a restart",
            again_echo == ger_uid and again_rows == 2, f"echo={again_echo} rows={again_rows}")
        failures += not step(
            "the aptitude attack/HP/fightPower bonus survives SIGKILL",
            intel_reloaded["intelligence_lv"] == intel_after["intelligence_lv"]
            and intel_reloaded["attack"] == intel_after["attack"]
            and intel_reloaded["hp"] == intel_after["hp"]
            and intel_reloaded["fight_power"] == intel_after["fight_power"],
            f"after={intel_after['attack']}/{intel_after['hp']}/"
            f"{intel_after['fight_power']} reloaded="
            f"{intel_reloaded['attack']}/{intel_reloaded['hp']}/"
            f"{intel_reloaded['fight_power']}")
        # phase 34: 转生 (M19). The 训练师RANK panel needs level >= the cap and one
        # cleared normal dungeon; the reward is rank 1, which is what role_info
        # field 55 (setRoleRank, TK_RoleData+0x1a4) has to carry afterwards and
        # what opens 道馆 11-16 (their lockdesc says 通关转生后普通副本第N章).
        server.stop()
        con = sqlite3.connect(args.db)
        role_id = con.execute("SELECT id FROM role WHERE name = ?",
                              (account,)).fetchone()[0]
        con.execute("UPDATE role SET level = 300, exp = 123 WHERE id = ?", (role_id,))
        con.execute("INSERT OR REPLACE INTO dungeon_clear"
                    "(role_id, dungeon_id, stars, best_rounds) VALUES (?, ?, 3, 1)",
                    (role_id, DUNGEON_1))
        # The dojang chain has to be satisfied up to chapter 10, otherwise 11 is
        # locked for the chain reason and the rank gate cannot be observed.
        for chapter_id in range(1, 11):
            con.execute("INSERT OR REPLACE INTO dojang_clear(role_id, chapter_id) "
                        "VALUES (?, ?)", (role_id, chapter_id))
        con.execute("UPDATE role SET role_rank = 0 WHERE id = ?", (role_id,))
        con.commit()
        con.close()
        server.start()

        client = login(args.port, account)
        can = Reader(client.call(CMD_ROLE_CAN_TRANSMIGRATION).payload)
        slots = [can.u32() for _ in range(7)]
        before = dojang_info(client)[2]
        snap = role_snapshot(client)
        client.close()
        failures += not step(
            "a level-300 role with one clear may transmigrate",
            slots[0] == 1 and slots[1] >= 1 and slots[3] == 300 and slots[5] == 1
            and snap["role_rank"] == 0 and snap["level"] == 300
            and before[10] == (11, 1),
            f"slots={slots} rank={snap['role_rank']} level={snap['level']} "
            f"chapter11={before[10]}")

        client = login(args.port, account)
        client.pushes.clear()
        status = Reader(client.call(CMD_ROLE_DO_TRANSMIGRATION).payload).u32()
        after = dojang_info(client)[2]
        snap_after = role_snapshot(client)
        rank_after = snap_after["role_rank"]
        again = Reader(client.call(CMD_ROLE_CAN_TRANSMIGRATION).payload).u32()
        # The two 0x277B/0x277C pre-pushes are what let an already-open role
        # panel/main HUD refetch without a relog; buf them before the 0x27B6
        # reply and parse their widths.
        level_push = next((p for p in client.pushes
                           if p.cmd == SC_ROLE_UPDATE_LEVEL), None)
        exp_push = next((p for p in client.pushes
                         if p.cmd == SC_ROLE_UPDATE_EXP), None)
        pushed_level = (Reader(level_push.payload).u16()
                        if level_push is not None else None)
        pushed_exp = (Reader(exp_push.payload).u64()
                      if exp_push is not None else None)
        client.close()
        failures += not step(
            "cs_role_do_transmigration raises the rank and opens 道馆 11",
            status == 1 and rank_after == 1 and after[10] == (11, 2) and again == 0,
            f"status={status} rank={rank_after} chapter11={after[10]} canAgain={again}")
        failures += not step(
            "转生 resets level to 1 and exp to 0 and pushes 0x277B/0x277C live",
            snap_after["level"] == 1 and snap_after["exp"] == 0
            and pushed_level == 1 and pushed_exp == 0,
            f"level={snap_after['level']} exp={snap_after['exp']} "
            f"push_level={pushed_level} push_exp={pushed_exp}")

        client = login(args.port, account)
        v = Reader(client.call(CMD_VERSION).payload)
        cap_result, cap_after = v.u8(), v.u16()
        client.close()
        failures += not step(
            "cs_version reports the +300 level cap after 转生 (300 -> 600)",
            cap_result != 0 and cap_after == 600,
            f"result={cap_result} maxLevel={cap_after}")

        con = sqlite3.connect(args.db)
        stored = con.execute(
            "SELECT role_rank, level, exp FROM role WHERE id = ?",
            (role_id,)).fetchone()
        con.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        persisted_snap = role_snapshot(client)
        persisted_rank = persisted_snap["role_rank"]
        persisted_dojang = dojang_info(client)[2]
        pv = Reader(client.call(CMD_VERSION).payload)
        pv.u8()
        persisted_cap = pv.u16()
        client.close()
        failures += not step(
            "the 转生 reset/cap survives a restart and keeps 道馆 11 open",
            stored == (1, 1, 0) and persisted_rank == 1
            and persisted_snap["level"] == 1 and persisted_snap["exp"] == 0
            and persisted_cap == 600 and persisted_dojang[10] == (11, 2),
            f"db={stored} wire=({persisted_rank},{persisted_snap['level']},"
            f"{persisted_snap['exp']}) cap={persisted_cap} "
            f"chapter11={persisted_dojang[10]}")
        # phase 35: 图鉴宝箱 (M17 slice 2). A box needs every 形态 of its scope
        # (PokedexBoxNeed: 22 spirits for tab 2, 104 for the shared one), so the
        # success path needs seeded spirits and the same stop/edit/start cycle as
        # the growth phases. The reply is `u8 status` plus, on 1, the box's
        # xml/pokedex_reward rows; the panel that asked learns the new state from
        # the 0x2D57 push, and the claim has to survive a restart.
        _pd_rows, pd_areas = pokedex_table()
        pd_boxes = pokedex_reward_table()
        box_id = POKEDEX_BOX_AREA_BASE + 2
        server.stop()
        con = sqlite3.connect(args.db)
        role_id = con.execute("SELECT id FROM role WHERE name = ?",
                              (account,)).fetchone()[0]
        owned = {row[0] for row in con.execute(
            "SELECT type_id FROM ger WHERE role_id = ?", (role_id,))}
        seeded = 0
        for ger_id in sorted(pd_areas[2]):
            if ger_id in owned:
                continue
            con.execute("INSERT INTO ger(role_id, type_id, star, level, exp) "
                        "VALUES (?, ?, 5, 1, 0)", (role_id, ger_id))
            seeded += 1
        con.commit()
        con.close()
        server.start()

        client = login(args.port, account)
        client.pushes.clear()
        tab2 = Reader(client.call(CMD_GATHER_MANUAL_INFO_FOR_TAG,
                                  struct.pack(">B", 2)).payload)
        tab2.u8()  # echoed tag
        tab2_boxes = pokedex_tab_boxes(tab2)
        client.close()
        failures += not step(
            "seeding every spirit of tab 2 makes its box claimable",
            seeded > 0
            and (box_id, len(pd_areas[2]), 1, 1, 2) in tab2_boxes,
            f"seeded={seeded} boxes={tab2_boxes}")

        client = login(args.port, account)
        client.call(CMD_GATHER_MANUAL_INFO)  # the push is gated on this frame
        item_before = dict(bag_items(client))
        client.pushes.clear()
        box_reply = Reader(client.call(CMD_GATHER_MANUAL_COLLECT_DRAW,
                                   struct.pack(">I", box_id)).payload)
        claim_status = box_reply.u8()
        claim_rows = []
        if claim_status == 1:
            # Same packing as the 签到/任务 reward rows: kind >= 6 packs the item
            # id into the high 16 bits and the count into the low 16.
            claim_rows = []
            for _ in range(box_reply.u16()):
                kind = box_reply.u8()
                packed = box_reply.u32()
                claim_rows.append((kind, packed >> 16) if kind >= 6
                                 else (kind, packed))
        claim_done = box_reply.pos == len(box_reply.data)
        # Pushes ride behind the next reply on the same socket.
        again = Reader(client.call(CMD_GATHER_MANUAL_COLLECT_DRAW,
                                   struct.pack(">I", box_id)).payload)
        again_status = again.u8()
        again_done = again.pos == len(again.data)
        item_after = dict(bag_items(client))
        update = next((p for p in client.pushes if p.cmd == 0x2D57), None)
        update_rows = []
        if update is not None:
            frame = Reader(update.payload)
            frame.u16()  # manual units: a claim changes no gerManual bitmask
            update_rows = [(frame.u32(), frame.u32(), frame.u8(), frame.u8(), frame.u8())
                           for _ in range(frame.u16())]
        client.close()
        want_rows = task_wire_rewards(pd_boxes[box_id])
        paid = all(item_after.get(item_id, 0) > item_before.get(item_id, 0)
                   for item_id, _count in pd_boxes[box_id]
                   if item_id not in (20007, 20008, 20006))
        failures += not step(
            "0x2D5B pays the box's xml/pokedex_reward rows and pushes its new state",
            claim_status == POKEDEX_CLAIM_OK and claim_done and claim_rows == want_rows
            and again_status == POKEDEX_CLAIM_ALREADY and again_done
            and update_rows == [(box_id, len(pd_areas[2]), 2, 1, 2)]
            and paid,
            f"status={claim_status} rows={claim_rows} want={want_rows} "
            f"again={again_status} push={update_rows} items={item_before}/{item_after}")

        con = sqlite3.connect(args.db)
        stored_box = con.execute("SELECT COUNT(*) FROM pokedex_claim "
                                 "WHERE role_id = ? AND box_id = ?",
                                 (role_id, box_id)).fetchone()[0]
        con.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        persisted = Reader(client.call(CMD_GATHER_MANUAL_INFO_FOR_TAG,
                                       struct.pack(">B", 2)).payload)
        persisted.u8()  # echoed tag
        persisted_rows = pokedex_tab_boxes(persisted)
        shared = Reader(client.call(CMD_GATHER_MANUAL_INFO).payload)
        shared_rows = [read_collect_unit(shared) for _ in range(shared.u16())]
        client.close()
        failures += not step(
            "the claimed 图鉴宝箱 survives a restart and stays out of the shared box",
            stored_box == 1
            and (box_id, len(pd_areas[2]), 2, 1, 2) in persisted_rows
            and shared_rows[0][0] == POKEDEX_BOX_ALL_NORMAL
            and shared_rows[0][2] == 0,  # the shared box needs all five tabs
            f"db={stored_box} tab2={persisted_rows} shared={shared_rows}")
        # phase 36: 宝典 collect tasks (M20 slice 1). xml/ger_handbook_task is
        # claimable when the role owns `sum_max` different spirits matching the
        # row's type, and 1901 (type 0 = any form) asks for 50. The curated role
        # owns fewer, so the same stop/seed/start cycle as phase 35 tops it up;
        # 0x5AAB answers `u8 0` + the task id + p_reward_info2, and the claim has
        # to survive a restart.
        book_task_id = 1901  # 累计收集50只不同形态的精灵
        book_task = next(row for row in ger_book_tasks() if row[0] == book_task_id)
        book_target = book_task[2]
        server.stop()
        con = sqlite3.connect(args.db)
        owned = {row[0] for row in con.execute(
            "SELECT type_id FROM ger WHERE role_id = ?", (role_id,))}
        seeded_book = 0
        for ger_id in sorted(pd_areas[1] | pd_areas[2] | pd_areas[3] | pd_areas[4] | pd_areas[5]):
            if len(owned) >= book_target:
                break
            if ger_id in owned:
                continue
            con.execute("INSERT INTO ger(role_id, type_id, star, level, exp) "
                        "VALUES (?, ?, 5, 1, 0)", (role_id, ger_id))
            owned.add(ger_id)
            seeded_book += 1
        con.commit()
        con.close()
        server.start()

        client = login(args.port, account)
        before_book = Reader(client.call(CMD_GER_BOOK_TASK).payload)
        book_rows_before = gerbook_task_rows(before_book)
        complete_before = [row for row in book_rows_before if row[0] == book_task_id]
        wallet_before = role_snapshot(client)
        client.close()
        failures += not step(
            "seeding %d spirits completes 宝典 task %d" % (book_target, book_task_id),
            seeded_book > 0 and len(book_rows_before) == len(ger_book_tasks())
            and complete_before == [(book_task_id, book_target, book_target, 0)],
            f"seeded={seeded_book} row={complete_before}")

        client = login(args.port, account)
        client.pushes.clear()
        claim_reply = Reader(client.call(CMD_GER_BOOK_COMMIT_TASK,
                                         struct.pack(">H", book_task_id)).payload)
        book_status = claim_reply.u8()
        book_echo = claim_reply.u16() if book_status == GER_BOOK_CLAIM_OK else 0
        book_counters = [claim_reply.u32() for _ in range(5)]
        # The reward block also carries the (empty) item and ger lists.
        book_items = claim_reply.u16()
        for _ in range(book_items):
            claim_reply.u16(); claim_reply.u16(); claim_reply.u8(); claim_reply.u16()
        book_gers = claim_reply.u16()
        for _ in range(book_gers):
            claim_reply.u16(); claim_reply.u16(); claim_reply.u16()
        book_done = claim_reply.pos == len(claim_reply.data)
        wallet_after = role_snapshot(client)
        again = Reader(client.call(CMD_GER_BOOK_COMMIT_TASK,
                                   struct.pack(">H", book_task_id)).payload)
        again_status = again.u8()
        again_done = again.pos == len(again.data)
        client.close()
        want_gold = book_target * GER_BOOK_GOLD_PER_UNIT
        want_diamond = book_target * GER_BOOK_DIAMOND_PER_UNIT
        failures += not step(
            "0x5AAB pays a completed 宝典 task once and refuses it afterwards",
            book_status == GER_BOOK_CLAIM_OK and book_echo == book_task_id
            and book_counters == [want_gold, 0, 0, want_diamond, 0]
            and book_items == 0 and book_gers == 0 and book_done
            and wallet_after["coin"] == wallet_before["coin"] + want_gold
            and wallet_after["gold"] == wallet_before["gold"] + want_diamond
            and again_status == GER_BOOK_CLAIM_NOT_COMPLETE and again_done,
            f"status={book_status} echo={book_echo} counters={book_counters} "
            f"again={again_status} wallet={wallet_before['coin']}/"
            f"{wallet_before['gold']} -> {wallet_after['coin']}/{wallet_after['gold']}")

        con = sqlite3.connect(args.db)
        stored_book = con.execute("SELECT COUNT(*) FROM handbook_claim "
                                  "WHERE role_id = ? AND task_id = ?",
                                  (role_id, book_task_id)).fetchone()[0]
        con.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        persisted_book = gerbook_task_rows(Reader(client.call(CMD_GER_BOOK_TASK).payload))
        client.close()
        failures += not step(
            "the claimed 宝典 task survives a restart",
            stored_book == 1
            and [row for row in persisted_book if row[0] == book_task_id]
            == [(book_task_id, book_target, book_target, 1)],
            f"db={stored_book} "
            f"row={[row for row in persisted_book if row[0] == book_task_id]}")

        # 0x5AAD / 0x5AAE: opening a 宝典 row marks it read in handbook_read, so
        # its red byte in 0x5AA3 drops to 0 and the result survives a restart.
        client = login(args.port, account)
        marked_tab = 0
        marked_ger = 0
        marked_rank = -1
        for tab in GER_BOOK_TAB_TYPES:
            rows, red_tabs = gerbook_info_tab(client, tab)
            unread = next((row for row in rows if row[4] == 1), None)
            if unread is not None:
                marked_tab = tab
                marked_ger, marked_rank = unread[0], unread[1]
                break
        read_reply = Reader(client.call(
            CMD_GER_BOOK_GER, struct.pack(">IH", marked_ger,
                                         max(marked_rank, 0))).payload)
        read_status = read_reply.u8()
        read_echo_ger = read_reply.u32()
        read_echo_rank = read_reply.u16()
        read_red = [read_reply.u8() for _ in range(read_reply.u16())]
        read_done = read_reply.pos == len(read_reply.data)
        rows_after_mark, red_after_mark = gerbook_info_tab(client, marked_tab) \
            if marked_tab else ([], [])
        marked_row_after = next(
            (row for row in rows_after_mark
             if row[0] == marked_ger and row[1] == max(marked_rank, 0)), None)
        client.close()
        con = sqlite3.connect(args.db)
        stored_read = con.execute(
            "SELECT COUNT(*) FROM handbook_read WHERE role_id = ? AND ger_id = ? "
            "AND rank = ?", (role_id, marked_ger, max(marked_rank, 0))).fetchone()[0]
        con.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        rows_persisted, _red_persisted = gerbook_info_tab(client, marked_tab) \
            if marked_tab else ([], [])
        persisted_row = next(
            (row for row in rows_persisted
             if row[0] == marked_ger and row[1] == max(marked_rank, 0)), None)
        client.close()
        failures += not step(
            "0x5AAD marks a 宝典 row read and the red dot stays cleared after restart",
            marked_tab != 0 and marked_ger != 0
            and read_done and read_status == 0 and read_echo_ger == marked_ger
            and read_echo_rank == max(marked_rank, 0)
            and marked_row_after is not None and marked_row_after[4] == 0
            and stored_read == 1
            and persisted_row is not None and persisted_row[4] == 0,
            f"tab={marked_tab} ger={marked_ger}/{marked_rank} "
            f"read={read_status}/{read_echo_ger}/{read_echo_rank}/{read_red}/{read_done} "
            f"after={marked_row_after} db={stored_read} persisted={persisted_row}")
        # phase 37: 家园 (schema v29, batch 4's first self-built module). Two
        # things need proving: that homeland/homeland_build are read back into
        # sc_home_info (load path), and that cs_home_build writes them (write path)
        # and the result survives a restart.
        #
        # The seed is done with the server stopped so the values are guaranteed to
        # come from the DB rather than from a role still in memory, and the gold is
        # raised in the same transaction so the build's price is deterministic.
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET gold = 200000, diamond = 10000, level = 120 "
                    "WHERE name = ?", (account,))
        con.execute("INSERT INTO homeland(role_id, stage, win_rate) VALUES(?1, 3, 42) "
                    "ON CONFLICT(role_id) DO UPDATE SET stage=3, win_rate=42",
                    (role_id,))
        for build_type, level in ((1, 2), (4, 7)):
            con.execute("INSERT INTO homeland_build(role_id, build_type, level) "
                        "VALUES(?1, ?2, ?3) ON CONFLICT(role_id, build_type) "
                        "DO UPDATE SET level=?3", (role_id, build_type, level))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)

        def home_info_now() -> tuple[int, dict, int]:
            # sc_home_info @0x13f5378: u8 stage, u16 n, n x {u32 type, u32 level,
            # u32 maxLevel}, u32 needDountyWinRate -- three u32 per row, so the
            # decode has to read all three even though only the level is asserted.
            r = Reader(client.call(CMD_HOME_INFO).payload)
            stage = r.u8()
            rows = {}
            for _ in range(r.u16()):
                build_type = r.u32()
                rows[build_type] = r.u32()
                r.u32()
            return stage, rows, r.u32()

        stage_now, levels_now, rate_now = home_info_now()
        failures += not step(
            "sc_home_info reads stage, 悬赏胜率 and every building back from the db",
            stage_now == 3 and rate_now == 42
            and levels_now == {1: 2, 2: 0, 3: 0, 4: 7, 5: 0, 6: 0, 7: 0, 8: 0},
            f"stage={stage_now} rate={rate_now} levels={levels_now}")

        r = Reader(client.call(CMD_HOME_BUILD, struct.pack(">I", 4)).payload)
        build_result = r.u8()
        built = {}
        if build_result == 1:
            built = {r.u32(): r.u32() for _ in range(r.u16())}
        failures += not step(
            "cs_home_build upgrades a seeded building and charges its gold",
            build_result == 1 and built == {4: 8},
            f"result={build_result} rows={built}")

        con = sqlite3.connect(args.db)
        stored_level = con.execute("SELECT level FROM homeland_build "
                                   "WHERE role_id = ? AND build_type = 4",
                                   (role_id,)).fetchone()
        con.close()
        client.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        _, levels_after, _ = home_info_now()
        failures += not step(
            "a 家园 building level survives a restart",
            stored_level == (8,) and levels_after.get(4) == 8,
            f"db={stored_level} frame={levels_after.get(4)}")

        # v37 家园收尾: unlocked plots / guardian / mating bookkeeping live on the
        # homeland row; the wire unlock is sequential and persists.
        def machine_from(r: "Reader") -> dict:
            return {"number": r.u8(), "seed": r.u16(), "end": r.u32(),
                    "harvest": r.u32(), "addEnergy": r.u32(),
                    "addEnergyStop": r.u32(), "productTimes": r.u8(),
                    "start": r.u32()}

        def home_state(target: "Client") -> tuple[dict, list[dict], bool]:
            r = Reader(target.call(CMD_HOMESTEAD_INFO).payload)
            info = {"name": r.string(), "energy": r.u8(), "matingTimes": r.u8(),
                    "matingCool": r.u32(), "matingAdd": r.u8(),
                    "monsterType": r.u16(), "monsterUID": r.u64(),
                    "monsterQuality": r.u16(), "monsterLevel": r.u16(),
                    "refresh": r.u32(), "skin": r.u32()}
            machines = [machine_from(r) for _ in range(r.u16())]
            return info, machines, r.pos == len(r.data)

        def pop_homestead_toast(target: "Client") -> list[int]:
            target.call(CMD_VERSION)
            toasts = []
            keep = []
            for frame in target.pushes:
                if frame.cmd == SC_HOMESTEAD_ERROR:
                    toasts.append(Reader(frame.payload).u8())
                else:
                    keep.append(frame)
            target.pushes = keep
            return toasts

        info0, machines0, done0 = home_state(client)
        r = Reader(client.call(CMD_HOMESTEAD_UNLOCK_MACHINE, bytes([2])).payload)
        row2 = machine_from(r)
        unlock2_done = r.pos == len(r.data)
        r = Reader(client.call(CMD_HOMESTEAD_UNLOCK_MACHINE, bytes([4])).payload)
        row4 = machine_from(r)
        unlock4_done = r.pos == len(r.data)
        out_of_order = pop_homestead_toast(client)
        unlock_rows = {2: row2, 4: row4}
        unlock_results = {2: unlock2_done and row2["number"] == 2,
                          4: unlock4_done and row4["number"] == 4}
        for plot in (3, 4, 5, 6):
            r = Reader(client.call(CMD_HOMESTEAD_UNLOCK_MACHINE, bytes([plot])).payload)
            row = machine_from(r)
            unlock_rows[plot] = row
            unlock_results[plot] = r.pos == len(r.data) and row["number"] == plot
        info1, machines1, done1 = home_state(client)
        con = sqlite3.connect(args.db)
        unlocked_db = con.execute(
            "SELECT diamond, unlocked FROM role r JOIN homeland h ON h.role_id = r.id "
            "WHERE r.id = ?", (role_id,)).fetchone()
        con.close()
        failures += not step(
            "cs_homestead_unlock_machine unlocks in order and persists unlocked/diamond",
            done0 and [m["number"] for m in machines0] == [1]
            and unlock_results[2] and out_of_order == [HOME_ERR_NOT_NEXT]
            and all(unlock_results[plot] for plot in (3, 4, 5, 6))
            and done1 and [m["number"] for m in machines1] == [1, 2, 3, 4, 5, 6]
            and info1["monsterUID"] == 0 and info1["matingTimes"] == 0
            and unlocked_db == (5400, 6),
            f"rows0={[m['number'] for m in machines0]} rows={unlock_rows} "
            f"ok={unlock_results} toast={out_of_order} "
            f"rows1={[m['number'] for m in machines1]} db={unlocked_db}")
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        _, machines2, done2 = home_state(client)
        client.close()
        failures += not step(
            "all six unlocked plots come back without a seventh row after a SIGKILL",
            done2 and [m["number"] for m in machines2] == [1, 2, 3, 4, 5, 6],
            f"rows={[m['number'] for m in machines2]}")

        # A v36 database has the homeland row without the five v37 columns; the
        # migration must add them with their defaults and keep the existing row.
        server.stop()
        v36_path = args.db + ".v36"
        if os.path.exists(v36_path):
            os.remove(v36_path)
        src = sqlite3.connect(args.db)
        dst = sqlite3.connect(v36_path)
        src.backup(dst)
        src.close()
        for column in ("unlocked", "monster_uid", "mating_times",
                       "mating_cool_until", "mating_add"):
            dst.execute(f"ALTER TABLE homeland DROP COLUMN {column}")
        dst.execute("ALTER TABLE role DROP COLUMN coin_buy_times")
        dst.execute("ALTER TABLE role DROP COLUMN ticket")
        for column in ("worship_task_id", "worship_seq",
                       "worship_task_fought", "worship_fight_reward"):
            dst.execute(f"ALTER TABLE role DROP COLUMN {column}")
        for column in ("worship_day", "worship_times", "worship_reward"):
            dst.execute(f"ALTER TABLE guild DROP COLUMN {column}")
        dst.execute("DROP TABLE feedback")
        dst.execute("DROP TABLE home_task")
        dst.execute("DROP TABLE home_cirrus")
        dst.execute("DROP TABLE item_equip")
        dst.execute("ALTER TABLE homeland DROP COLUMN homeland_point")
        dst.execute("PRAGMA user_version = 36")
        dst.commit()
        dst.close()
        server.db = v36_path
        server.start()
        server.stop()
        con = sqlite3.connect(v36_path)
        version = con.execute("PRAGMA user_version").fetchone()[0]
        columns = {row[1] for row in con.execute("PRAGMA table_info(homeland)")}
        migrated_row = con.execute(
            "SELECT stage, win_rate, unlocked, monster_uid, mating_times, "
            "mating_cool_until, mating_add FROM homeland WHERE role_id = ?",
            (role_id,)).fetchone()
        con.close()
        os.remove(v36_path)
        server.db = args.db
        failures += not step(
            "a v36 database migrates to the current schema and keeps the homeland row",
            version == SCHEMA_VERSION
            and {"unlocked", "monster_uid", "mating_times",
                 "mating_cool_until", "mating_add"} <= columns
            and migrated_row == (3, 42, 1, 0, 0, 0, 0),
            f"version={version} columns={sorted(columns)} row={migrated_row}")

        # phase 38: 家园种植 (schema v30). The plot is seeded through the wire, then
        # the ripe time is moved into the past with SQL so the harvest can be proved
        # without waiting kHomeSeedRipeSeconds, and finally the empty plot and the
        # coins are proved to survive a restart.
        client.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET gold = 5000 WHERE name = ?", (account,))
        con.execute("INSERT INTO item(role_id, item_id, count) VALUES(?1, ?2, 2) "
                    "ON CONFLICT(role_id, item_id) DO UPDATE SET count = 2",
                    (role_id, HOME_SEED_ITEM))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)

        def machine_row(cmd: int, payload: bytes, reward: bool = False) -> dict:
            r = Reader(client.call(cmd, payload).payload)
            row = {"number": r.u8(), "seed": r.u16(), "end": r.u32(),
                   "harvest": r.u32(), "addEnergy": r.u32(),
                   "addEnergyStop": r.u32(), "productTimes": r.u8(),
                   "start": r.u32()}
            if reward:
                row["reward"] = {"type": r.u8(), "amount": r.u32()}
            row["done"] = r.pos == len(r.data)
            return row

        seeded = machine_row(CMD_HOMESTEAD_SEEDING,
                             struct.pack(">BH", 2, HOME_SEED_ITEM))
        con = sqlite3.connect(args.db)
        stored_seed = con.execute("SELECT seed_item, end_sec, harvest FROM "
                                  "homeland_machine WHERE role_id = ? AND number = 2",
                                  (role_id,)).fetchone()
        con.execute("UPDATE homeland_machine SET end_sec = 0 "
                    "WHERE role_id = ? AND number = 2", (role_id,))
        con.commit()
        con.close()
        failures += not step(
            "cs_homestead_seeding writes the plot to homeland_machine",
            seeded["done"] and seeded["number"] == 2
            and seeded["seed"] == HOME_SEED_ITEM and seeded["harvest"] > 0
            and stored_seed is not None and stored_seed[0] == HOME_SEED_ITEM
            and stored_seed[1] == seeded["end"]
            and stored_seed[2] == seeded["harvest"],
            f"frame={seeded} db={stored_seed}")

        client.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        before_harvest = role_snapshot(client)
        harvested = machine_row(CMD_HOMESTEAD_HARVEST, struct.pack(">B", 2), reward=True)
        after_harvest = role_snapshot(client)
        con = sqlite3.connect(args.db)
        left_rows = con.execute("SELECT COUNT(*) FROM homeland_machine WHERE "
                                "role_id = ?", (role_id,)).fetchone()[0]
        con.close()
        client.close()
        failures += not step(
            "a ripe plot from the db pays its harvest and empties itself",
            harvested["done"] and harvested["number"] == 2
            and harvested["seed"] == 0 and harvested["harvest"] == 0
            and harvested["reward"] == {"type": 1, "amount": stored_seed[2]}
            and left_rows == 0
            and after_harvest["coin"] == before_harvest["coin"] + stored_seed[2],
            f"frame={harvested} db_rows={left_rows} "
            f"coin {before_harvest['coin']} -> {after_harvest['coin']} "
            f"expected +{stored_seed[2]}")

        server.stop()
        server.start()
        client = login(args.port, account)
        r = Reader(client.call(CMD_HOMESTEAD_INFO).payload)
        r.string(); r.u8(); r.u8(); r.u32(); r.u8(); r.u16(); r.u64()
        r.u16(); r.u16(); r.u32(); r.u32()
        plots = {}
        for _ in range(r.u16()):
            number = r.u8()
            plots[number] = {"seed": r.u16(), "end": r.u32(), "harvest": r.u32(),
                             "addEnergy": r.u32(), "addEnergyStop": r.u32(),
                             "productTimes": r.u8(), "start": r.u32()}
        again = role_snapshot(client)
        client.close()
        failures += not step(
            "the harvested plot stays empty and the coins stay paid after a restart",
            sorted(plots) == [1, 2, 3, 4, 5, 6]
            and all(row["seed"] == 0 and row["end"] == 0
                    for row in plots.values())
            and again["coin"] == after_harvest["coin"],
            f"plots={plots} coin={again['coin']}")
        # phase 39: 龙穴 (schema v31). Both frames are read-only, so the seed is
        # written with the server stopped: every number in the frames then has to
        # come from the dragon row, and a restart has to leave it alone. The day
        # stamp is today on purpose -- a stale one legitimately resets the daily
        # counters (DragonToday), which is a different assertion.
        client.close()
        server.stop()
        dragon_today = int(time.strftime("%Y%m%d", time.localtime()))
        dragon_seed = {
            "day": dragon_today,
            "plane_level": 7,
            "battles_used": 2,
            "bought": 1,
            "box_opened": 0b101,   # boxes 1 and 3 already opened
            "sign": 1,
            "attack": 9,
            "damage": 1234,
            "punish_until": int(time.time()) + 3600,
        }
        con = sqlite3.connect(args.db)
        con.execute("INSERT INTO dragon(role_id,day,plane_level,battles_used,bought,"
                    "box_opened,sign,attack,damage,punish_until) "
                    "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10) "
                    "ON CONFLICT(role_id) DO UPDATE SET day=?2,plane_level=?3,"
                    "battles_used=?4,bought=?5,box_opened=?6,sign=?7,attack=?8,"
                    "damage=?9,punish_until=?10",
                    (role_id, dragon_seed["day"], dragon_seed["plane_level"],
                     dragon_seed["battles_used"], dragon_seed["bought"],
                     dragon_seed["box_opened"], dragon_seed["sign"],
                     dragon_seed["attack"], dragon_seed["damage"],
                     dragon_seed["punish_until"]))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)

        def dragon_info_now() -> dict:
            # sc_carlos_relic_info @0x13699d0, same order as the vertical slice.
            r = Reader(client.call(CMD_DRAGON_INFO).payload)
            info = {"battles": r.u16(), "buyGold": r.u32(), "buyLeft": r.u32(),
                    "status": r.u8(), "plane": r.u16(), "rank": r.u8()}
            info["names"] = [r.string() for _ in range(r.u16())]
            info["costs"] = [r.u32() for _ in range(r.u16())]
            info["buyable"] = [r.u8() for _ in range(r.u16())]
            info["punishState"] = r.u8()
            info["punishTime"] = r.u32()
            info["done"] = r.pos == len(r.data)
            return info

        def dragon_war_now() -> dict:
            # sc_carlos_relic_war_base_info @0x136c970, islands then ranking rows.
            r = Reader(client.call(CMD_DRAGON_WAR_INFO).payload)
            war = {"status": r.u8(), "end": r.u32()}
            war["islands"] = [{"targID": r.u32(), "state": r.u32(), "nature": r.u8(),
                               "maxHp": r.u64(), "nowHp": r.u64(),
                               "posX": r.u16(), "posY": r.u16()}
                              for _ in range(r.u16())]
            war["crafts"] = []
            for _ in range(r.u16()):
                row = {"roleID": r.u32(), "serverID": r.u32(),
                       "startX": r.u16(), "startY": r.u16(),
                       "endX": r.u16(), "endY": r.u16(),
                       "fly": r.u8(), "type": r.u8(), "target": r.u8(),
                       "blood": r.u8(), "rebornSec": r.u32(), "name": r.string(),
                       "startSec": r.u32(), "power": r.u128(), "level": r.u16(),
                       "speed": r.u16()}
                row["skills"] = [(r.u32(), r.u32()) for _ in range(r.u16())]
                war["crafts"].append(row)
            war["roles"] = [{"roleID": r.u32(), "serverID": r.u32(),
                             "power": r.u128(), "level": r.u16(), "isMale": r.u8(),
                             "title": r.u8(), "head": r.u32(), "damage": r.u64()}
                            for _ in range(r.u16())]
            war["bigBossEnd"] = r.u32()
            war["attack"] = r.u16()
            war["damage"] = r.u16()
            war["done"] = r.pos == len(r.data)
            return war

        info_now = dragon_info_now()
        war_now = dragon_war_now()
        mine = next((row for row in war_now["roles"] if row["roleID"] == role_id), None)
        box_table = dragon_boxes()[:DRAGON_BOX_SLOTS]
        failures += not step(
            "sc_carlos_relic_info reads the challenge ladder and the opened boxes back "
            "from the db",
            info_now["done"] and info_now["battles"] == DRAGON_BATTLES_PER_DAY
            - dragon_seed["battles_used"]
            and info_now["buyGold"] == DRAGON_BUY_GOLD
            and info_now["buyLeft"] == DRAGON_BUY_MAX - dragon_seed["bought"]
            and info_now["plane"] == dragon_seed["plane_level"]
            and info_now["rank"] == DRAGON_BOX_RANK
            and info_now["names"] == [name for _, name, _ in box_table]
            and info_now["costs"] == list(DRAGON_BOX_GOLD)
            and info_now["buyable"] == [0, 1, 0]
            and info_now["punishTime"] == dragon_seed["punish_until"],
            f"info={info_now}")

        failures += not step(
            "sc_carlos_relic_war_base_info reads attack, damage and the ranking from the db",
            war_now["done"] and war_now["status"] == 1
            and war_now["attack"] == dragon_seed["attack"]
            and war_now["damage"] == dragon_seed["damage"]
            and len(war_now["crafts"]) == 1
            and war_now["crafts"][0]["roleID"] == role_id
            and war_now["crafts"][0]["serverID"] == DRAGON_ZONE
            and war_now["crafts"][0]["fly"] == dragon_seed["plane_level"]
            and war_now["crafts"][0]["speed"] == 2160
            and war_now["crafts"][0]["startX"] == 3000
            and war_now["crafts"][0]["startY"] == 4200
            and war_now["crafts"][0]["endX"] == 3000
            and war_now["crafts"][0]["endY"] == 4200
            and war_now["crafts"][0]["target"] == 0
            and war_now["crafts"][0]["blood"] == 100
            and war_now["crafts"][0]["skills"] == []
            and mine is not None and mine["serverID"] == DRAGON_ZONE
            and mine["damage"] == dragon_seed["damage"]
            and len(war_now["islands"]) == DRAGON_ACTIVE_ISLAND_ROWS
            and [i["nature"] for i in war_now["islands"]]
            == list(range(1, DRAGON_ACTIVE_ISLAND_ROWS + 1))
            and all(i["targID"] == i["nature"]
                    and i["state"] == DRAGON_ISLAND_STATE_ACTIVE
                    and i["maxHp"] == DRAGON_ISLAND_MAX_HP
                    and i["nowHp"] == DRAGON_ISLAND_MAX_HP
                    for i in war_now["islands"]),
            f"war={ {k: v for k, v in war_now.items() if k != 'islands'} } "
            f"mine={mine} islands={len(war_now['islands'])}")

        con = sqlite3.connect(args.db)
        stored_dragon = con.execute(
            "SELECT day,plane_level,battles_used,bought,box_opened,sign,attack,damage,"
            "punish_until FROM dragon WHERE role_id = ?", (role_id,)).fetchone()
        con.close()
        client.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        info_again = dragon_info_now()
        war_again = dragon_war_now()
        client.close()
        mine_again = next((row for row in war_again["roles"] if row["roleID"] == role_id),
                          None)
        failures += not step(
            "the 龙穴 row survives a restart unchanged and still drives both frames",
            stored_dragon == (dragon_seed["day"], dragon_seed["plane_level"],
                              dragon_seed["battles_used"], dragon_seed["bought"],
                              dragon_seed["box_opened"], dragon_seed["sign"],
                              dragon_seed["attack"], dragon_seed["damage"],
                              dragon_seed["punish_until"])
            and info_again["battles"] == info_now["battles"]
            and info_again["buyable"] == info_now["buyable"]
            and war_again["damage"] == dragon_seed["damage"]
            and mine_again is not None and mine_again["damage"] == dragon_seed["damage"],
            f"db={stored_dragon} info={info_again} damage={war_again['damage']}")
        # phase 40: 龙穴 write commands (schema v32). The island pool is shared, so
        # it is seeded outside the role row: one normal slot still standing at 99000
        # and the slot below it already at 0. Both have to survive a restart, and an
        # attack has to move the dented one through the handler (SaveDragonIsland)
        # instead of through the seed -- that is the only path the write commands take.
        client.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("INSERT INTO dragon_island(targ_id,max_hp,now_hp) VALUES(?1,?2,?3) "
                    "ON CONFLICT(targ_id) DO UPDATE SET max_hp=?2,now_hp=?3",
                    (DRAGON_TEST_ISLAND, DRAGON_ISLAND_MAX_HP, 99000))
        con.execute("INSERT INTO dragon_island(targ_id,max_hp,now_hp) VALUES(?1,?2,0) "
                    "ON CONFLICT(targ_id) DO UPDATE SET max_hp=?2,now_hp=0",
                    (DRAGON_TEST_ISLAND - 1, DRAGON_ISLAND_MAX_HP))
        # The box check needs gold and the six earlier phases leave the role as poor
        # as the dungeons make it, so the pool is topped up here rather than guessed.
        con.execute("UPDATE role SET gold = gold + 200000 WHERE id = ?", (role_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)

        seeded = dragon_war_now()
        seeded_islands = {i["nature"]: i for i in seeded["islands"]}
        dead_slot = DRAGON_TEST_ISLAND - 1
        failures += not step(
            "a restart reads the shared island pools back, including the dead one",
            seeded["done"] and len(seeded_islands) == DRAGON_ACTIVE_ISLAND_ROWS
            and seeded_islands[DRAGON_TEST_ISLAND]["nowHp"] == 99000
            and seeded_islands[DRAGON_TEST_ISLAND]["state"] == DRAGON_ISLAND_STATE_ACTIVE
            and seeded_islands[dead_slot]["nowHp"] == 0
            and seeded_islands[dead_slot]["state"] == 2
            and all(seeded_islands[n]["nowHp"] == DRAGON_ISLAND_MAX_HP
                    for n in range(1, DRAGON_ACTIVE_ISLAND_ROWS + 1)
                    if n not in (DRAGON_TEST_ISLAND, dead_slot)),
            f"hit={seeded_islands.get(DRAGON_TEST_ISLAND)} "
            f"dead={seeded_islands.get(dead_slot)}")

        # 0x3a18 on the dented island. The role still holds the sign bit from
        # phase 40's seed and one unused challenge (battles_used = 2).
        r = Reader(client.call(CMD_DRAGON_ATTACK,
                              struct.pack(">I", DRAGON_TEST_ISLAND)).payload)
        attack = {"status": r.u8()}
        r.u16()
        for _ in range(r.u16()):
            r.u64(); r.u16(); r.u8()
            r.u64(); r.u64(); r.u64(); r.u64()
            r.u16(); r.u16(); r.u8(); r.u8(); r.u8(); r.u32(); r.u64()
        attack["actions"] = read_fight_actions(r)
        attack["win"] = r.u8()
        attack["targ"] = r.u32()
        attack["island"] = {"state": r.u32(), "nature": r.u8(), "maxHp": r.u64(),
                            "nowHp": r.u64(), "posX": r.u16(), "posY": r.u16()}
        attack["coin"] = r.u32()
        r.u32(); r.u32(); r.u32(); r.u32()
        for _ in range(r.u16()):
            r.u16(); r.u16(); r.u8(); r.u16()
        for _ in range(r.u16()):
            r.u16(); r.u16(); r.u16()
        attack["end"] = r.u8()
        attack["done"] = r.pos == len(r.data)
        dealt = 99000 - attack["island"]["nowHp"]
        failures += not step(
            "cs_carlos_relic_attack spends a challenge and dents the shared pool",
            attack["done"] and attack["status"] in (DRAGON_ATTACK_WIN, DRAGON_ATTACK_LOSE)
            and attack["targ"] == DRAGON_TEST_ISLAND
            and attack["island"]["nature"] == DRAGON_TEST_ISLAND
            and 0 <= dealt <= 99000
            and attack["coin"] == dealt // DRAGON_GOLD_PER_DAMAGE
            and attack["end"] == 0,
            f"attack={attack} dealt={dealt}")

        con = sqlite3.connect(args.db)
        pool_row = con.execute(
            "SELECT max_hp,now_hp FROM dragon_island WHERE targ_id = ?",
            (DRAGON_TEST_ISLAND,)).fetchone()
        counter_row = con.execute(
            "SELECT battles_used,attack,damage FROM dragon WHERE role_id = ?",
            (role_id,)).fetchone()
        con.close()
        failures += not step(
            "the attack wrote the island pool and the war counters straight to the db",
            pool_row is not None
            and pool_row[0] == DRAGON_ISLAND_MAX_HP
            and pool_row[1] == attack["island"]["nowHp"]
            and counter_row is not None and counter_row[0] == 3
            and counter_row[1] == dragon_seed["attack"] + 1
            and counter_row[2] == dragon_seed["damage"] + dealt,
            f"pool={pool_row} counters={counter_row}")

        # 0x3a1c on box 1. Phase 40 seeded box_opened = 0b101, i.e. rows 0 and 2 are
        # already gone and row 1 is the only one left; the payout has to land in the
        # db as the new bit.
        box_index = 1
        quality = box_table[box_index][2]
        r = Reader(client.call(CMD_DRAGON_OPEN_BOX,
                              struct.pack(">B", box_index)).payload)
        box = {"status": r.u8(), "blocks": []}
        if box["status"] == DRAGON_BOX_OK:
            for _ in range(r.u16()):
                block = {"coin": r.u32()}
                r.u32(); r.u32()
                block["diamond"] = r.u32(); r.u32()
                block["items"] = [(r.u16(), r.u16(), r.u8(), r.u16())
                                  for _ in range(r.u16())]
                block["gers"] = [(r.u16(), r.u16(), r.u16()) for _ in range(r.u16())]
                box["blocks"].append(block)
        box_again = Reader(client.call(CMD_DRAGON_OPEN_BOX,
                                       struct.pack(">B", box_index)).payload).u8()
        failures += not step(
            "cs_carlos_relic_open_reward_box pays once and refuses the second time",
            box["status"] == DRAGON_BOX_OK and len(box["blocks"]) == 1
            and box["blocks"][0]["coin"] == quality * DRAGON_BOX_GOLD_PER_QUALITY
            and box["blocks"][0]["diamond"] == quality * DRAGON_BOX_DIAMOND_PER_QUALITY
            and box["blocks"][0]["items"]
            == [(BADGE_ITEM_ID, 0, 0, quality * DRAGON_BOX_BADGE_PER_QUALITY)]
            and box_again == DRAGON_BOX_BAD,
            f"box={box} again={box_again} quality={quality}")

        client.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        final_war = dragon_war_now()
        final_island = next((i for i in final_war["islands"]
                             if i["targID"] == DRAGON_TEST_ISLAND), None)
        final_info = dragon_info_now()
        con = sqlite3.connect(args.db)
        box_bits = con.execute("SELECT box_opened,bought,sign FROM dragon WHERE role_id = ?",
                               (role_id,)).fetchone()
        con.close()
        failures += not step(
            "the attack, the opened box and the counters all survive the restart",
            final_island is not None
            and final_island["nowHp"] == attack["island"]["nowHp"]
            and final_war["attack"] == dragon_seed["attack"] + 1
            and final_war["damage"] == dragon_seed["damage"] + dealt
            and final_info["buyable"] == [0, 0, 0]
            and box_bits == (0b111, dragon_seed["bought"], 1),
            f"island={final_island} war={ {k: v for k, v in final_war.items() if k != 'islands'} } "
            f"info={final_info} db={box_bits}")

        # 0x3a21 clears the sign-up the phase-40 seed set, and 0x3a1f still sells a
        # refill on top of the spent challenge.
        unreq = Reader(client.call(CMD_DRAGON_UNREQUEST).payload).u8()
        con = sqlite3.connect(args.db)
        sign_after = con.execute("SELECT sign FROM dragon WHERE role_id = ?",
                                 (role_id,)).fetchone()
        con.close()
        client.close()
        failures += not step(
            "cs_carlos_relic_unrequest clears the sign bit in the db",
            unreq == 1 and sign_after == (0,), f"unrequest={unreq} db={sign_after}")
        # phase 41: 家园加能量 (0x4eff) + 家园日志 (0x4f02). The plot is planted
        # through the wire, one add-energy raises its yield bonus, and then the ripe
        # time is moved into the past with SQL so the harvest pays the bonus without
        # waiting 120 s. 加能量 is a percent, not a timer: the machine panel renders
        # getAddEnergy as "%d%%" and the harvest scales by it here.
        client.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("INSERT INTO item(role_id, item_id, count) VALUES(?1, ?2, 2) "
                    "ON CONFLICT(role_id, item_id) DO UPDATE SET count = 2",
                    (role_id, HOME_SEED_ITEM))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)

        def machine_row(cmd: int, payload: bytes, reward: bool = False) -> dict:
            r = Reader(client.call(cmd, payload).payload)
            row = {"number": r.u8(), "seed": r.u16(), "end": r.u32(),
                   "harvest": r.u32(), "addEnergy": r.u32(),
                   "addEnergyStop": r.u32(), "productTimes": r.u8(),
                   "start": r.u32()}
            if reward:
                row["reward"] = {"type": r.u8(), "amount": r.u32()}
            row["done"] = r.pos == len(r.data)
            return row

        def homestead_energy() -> int:
            r = Reader(client.call(CMD_HOMESTEAD_INFO).payload)
            r.string()
            return r.u8()

        seeded = machine_row(CMD_HOMESTEAD_SEEDING, struct.pack(">BH", 3, HOME_SEED_ITEM))
        rr = Reader(client.call(CMD_HOMESTEAD_ADD_ENERGY,
                                struct.pack(">IB", role_id, 3)).payload)
        added = {"role": rr.u32(), "number": rr.u8(), "energy": rr.u8(),
                 "addEnergy": rr.u32(), "addEnergyStop": rr.u32()}
        added["rewards"] = rr.u16()
        for _ in range(added["rewards"]):
            rr.u8(); rr.u32()
        added["done"] = rr.pos == len(rr.data)
        failures += not step(
            "cs_homestead_addenergy turns one energy into a harvest bonus",
            seeded["done"] and seeded["seed"] == HOME_SEED_ITEM
            and added["done"] and added["role"] == role_id and added["number"] == 3
            and added["addEnergy"] == HOME_ENERGY_PERCENT
            and added["addEnergyStop"] > int(time.time())
            and added["energy"] == HOME_ENERGY_PER_DAY - 1
            and added["rewards"] == 0,
            f"seeded={seeded} add={added}")

        con = sqlite3.connect(args.db)
        stored = con.execute("SELECT end_sec,harvest,add_energy,add_energy_stop FROM "
                             "homeland_machine WHERE role_id = ? AND number = 3",
                             (role_id,)).fetchone()
        con.execute("UPDATE homeland_machine SET end_sec = 0 "
                    "WHERE role_id = ? AND number = 3", (role_id,))
        con.commit()
        con.close()
        failures += not step(
            "the bonus and its cooldown are in homeland_machine",
            stored is not None and stored[1] > 0
            and stored[2] == HOME_ENERGY_PERCENT
            and stored[3] == added["addEnergyStop"],
            f"db={stored} add={added}")

        client.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        before = role_snapshot(client)
        harvested = machine_row(CMD_HOMESTEAD_HARVEST, struct.pack(">B", 3), reward=True)
        after = role_snapshot(client)
        expected = stored[1] * (100 + HOME_ENERGY_PERCENT) // 100
        failures += not step(
            "a ripe plot pays its bonus-scaled harvest and empties itself",
            harvested["done"] and harvested["number"] == 3
            and harvested["seed"] == 0 and harvested["harvest"] == 0
            and harvested["reward"] == {"type": 1, "amount": expected}
            and after["coin"] == before["coin"] + expected,
            f"frame={harvested} coin {before['coin']} -> {after['coin']} "
            f"expected +{expected} (base {stored[1]})")

        r = Reader(client.call(CMD_HOMESTEAD_GET_LOG).payload)
        log_rows = []
        for _ in range(r.u16()):
            log_rows.append({"role": r.string(), "type": r.u8(), "mark": r.u8(),
                             "target": r.string(), "machine": r.u8(),
                             "time": r.u32()})
        log_done = r.pos == len(r.data)
        client.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        energy_again = homestead_energy()
        r = Reader(client.call(CMD_HOMESTEAD_GET_LOG).payload)
        after_restart_rows = r.u16()
        client.close()
        failures += not step(
            "the log lists the harvest, does not survive a restart, and energyTimes is",
            # The ring lives in memory on purpose (see kHomeLogMaxRows in world.hpp), so
            # the plant and the add-energy that happened before the restart above are
            # already gone and only the harvest is left. The daily energy counter, in
            # contrast, is a role counter and comes back spent.
            log_done and [row["type"] for row in log_rows] == [HOME_LOG_HARVEST]
            and log_rows[0]["machine"] == 3 and log_rows[0]["target"] == ""
            and log_rows[0]["role"] == account
            and after_restart_rows == 0
            and energy_again == HOME_ENERGY_PER_DAY - 1,
            f"rows={log_rows} after_restart={after_restart_rows} "
            f"energy={energy_again}")

        # phase 41a: natural ripening. PM_HomeSteadMachine::isMature is
        # `endSecond == 0 && seed != 0 && harvest != 0`; a seeded row stores the
        # absolute end_sec while growing. Rewind that absolute end_sec into the
        # past while the server is off (not to 0: the tick has to do the
        # transition), then require the 0x4ef9 timed push, the DB end_sec = 0 and
        # a harvestable wire row. The plot is emptied again so later phases see
        # the same six unlocked empty plots.
        client.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("INSERT INTO item(role_id, item_id, count) VALUES(?1, ?2, 1) "
                    "ON CONFLICT(role_id, item_id) DO UPDATE SET count = 1",
                    (role_id, HOME_SEED_ITEM))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        seeded6 = machine_row(CMD_HOMESTEAD_SEEDING, struct.pack(">BH", 6, HOME_SEED_ITEM))
        client.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE homeland_machine SET end_sec = strftime('%s','now') - 1 "
                    "WHERE role_id = ? AND number = 6", (role_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        client.call(CMD_VERSION)
        ripe_frame = next((p for p in client.pushes
                           if p.cmd == SC_HOMESTEAD_UPDATE_MACHINE), None)
        if ripe_frame is None:
            ripe_frame = client.read_push(SC_HOMESTEAD_UPDATE_MACHINE, timeout=3.0)
        ripe_row = None
        if ripe_frame is not None:
            rr = Reader(ripe_frame.payload)
            ripe_row = {"number": rr.u8(), "seed": rr.u16(), "end": rr.u32(),
                        "harvest": rr.u32(), "addEnergy": rr.u32(),
                        "addEnergyStop": rr.u32(), "productTimes": rr.u8(),
                        "start": rr.u32()}
            ripe_row["done"] = rr.pos == len(rr.data)
        con = sqlite3.connect(args.db)
        ripe_db_end = con.execute(
            "SELECT end_sec FROM homeland_machine WHERE role_id = ? AND number = 6",
            (role_id,)).fetchone()
        con.close()
        failures += not step(
            "a past end_sec ripens via the 0x4ef9 timed push and clears endSecond",
            seeded6["done"] and seeded6["seed"] == HOME_SEED_ITEM
            and seeded6["end"] > 0
            and ripe_row is not None and ripe_row["done"]
            and ripe_row["number"] == 6 and ripe_row["seed"] == HOME_SEED_ITEM
            and ripe_row["end"] == 0 and ripe_row["harvest"] > 0
            and ripe_row["start"] == seeded6["start"]
            and ripe_db_end == (0,),
            f"seeded={seeded6} push={ripe_row} db={ripe_db_end}")
        _, machines_ripe, ripe_info_done = home_state(client)
        plot6 = next((m for m in machines_ripe if m["number"] == 6), None)
        harvested6 = machine_row(CMD_HOMESTEAD_HARVEST, struct.pack(">B", 6), reward=True)
        failures += not step(
            "a naturally ripened plot is reported ready and pays its harvest",
            ripe_info_done and plot6 is not None and plot6["end"] == 0
            and plot6["seed"] == HOME_SEED_ITEM
            and plot6["harvest"] == seeded6["harvest"]
            and harvested6["done"] and harvested6["number"] == 6
            and harvested6["seed"] == 0
            and harvested6["reward"] == {"type": 1, "amount": seeded6["harvest"]},
            f"info={plot6} harvest={harvested6} seeded={seeded6}")

        # phase 41b: 家园收尾 (schema v37). Guardian, mating cooldown/times and the
        # compose product are role-row writes, so they have to survive a SIGKILL.
        # The mate role is created fresh and has its guardian placed through the
        # wire before main mates with it; the item stacks are seeded offline so the
        # compose charges are deterministic.
        client.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("INSERT INTO item(role_id, item_id, count) VALUES(?1, 4501, 40) "
                    "ON CONFLICT(role_id, item_id) DO UPDATE SET count = 40", (role_id,))
        con.execute("INSERT INTO item(role_id, item_id, count) VALUES(?1, 7210, 80) "
                    "ON CONFLICT(role_id, item_id) DO UPDATE SET count = 80", (role_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)

        main_ger_uid, main_ger_level, _, main_ger_star = ger_row(client)
        con = sqlite3.connect(args.db)
        made_before = con.execute(
            "SELECT COUNT(*) FROM ger WHERE role_id = ? AND type_id = 5010",
            (role_id,)).fetchone()[0]
        con.close()
        r = Reader(client.call(CMD_HOMESTEAD_CHANGE_GER,
                               struct.pack(">Q", main_ger_uid)).payload)
        change_echo = r.u64()
        change_done = r.pos == len(r.data)

        r = Reader(client.call(CMD_HOMESTEAD_COMPOSE_LIST).payload)
        recipes = [(r.u16(), r.u16(), r.u16(), r.u16()) for _ in range(r.u16())]
        list_done = r.pos == len(r.data)
        bag_start = dict(bag_items(client))
        r = Reader(client.call(CMD_HOMESTEAD_COMPOSE,
                               struct.pack(">HH", 7210, 1)).payload)
        mega_status, mega_done = r.u8(), r.pos == len(r.data)
        r = Reader(client.call(CMD_HOMESTEAD_COMPOSE,
                               struct.pack(">HH", 4501, 1)).payload)
        ger_status, ger_done = r.u8(), r.pos == len(r.data)
        bag_after_compose = dict(bag_items(client))

        mate_account = account + "mt"
        mate = login(args.port, mate_account)
        mate_uid = login_summary(mate, mate_account)["uid"]
        mate_ger_uid, _, _, _ = ger_row(mate)
        r = Reader(mate.call(CMD_HOMESTEAD_CHANGE_GER,
                             struct.pack(">Q", mate_ger_uid)).payload)
        mate_echo = r.u64()
        mate_change_done = r.pos == len(r.data)
        mate.close()

        r = Reader(client.call(CMD_HOMESTEAD_MATING,
                               struct.pack(">I", mate_uid)).payload)
        mating_times = r.u8()
        mating_count = r.u16()
        for _ in range(mating_count):
            r.u8(); r.u32()
        mating_target = r.u32()
        mating_cool = r.u32()
        mating_add = r.u8()
        mating_done = r.pos == len(r.data)

        con = sqlite3.connect(args.db)
        main_db = con.execute(
            "SELECT monster_uid, mating_times, mating_cool_until, mating_add "
            "FROM homeland WHERE role_id = ?", (role_id,)).fetchone()
        mate_db = con.execute(
            "SELECT monster_uid, mating_times, mating_cool_until, mating_add "
            "FROM homeland WHERE role_id = ?", (mate_uid,)).fetchone()
        made_gers = con.execute(
            "SELECT COUNT(*) FROM ger WHERE role_id = ? AND type_id = 5010",
            (role_id,)).fetchone()[0]
        con.close()
        failures += not step(
            "guardian + compose + mating write the homeland row and ger/item tables",
            change_done and change_echo == main_ger_uid
            and list_done and len(recipes) == 64
            and mega_status == 0 and mega_done and ger_status == 0 and ger_done
            and bag_after_compose.get(7210, 0) == 0
            and bag_after_compose.get(4501, 0) == 0
            and bag_after_compose.get(7010, 0) == bag_start.get(7010, 0) + 1
            and mate_change_done and mate_echo == mate_ger_uid
            and mating_done and mating_times == 1 and mating_count == 0
            and mating_target == mate_uid and mating_cool > int(time.time())
            and mating_add == 10
            and main_db == (main_ger_uid, 1, 0, 0)
            and mate_db == (mate_ger_uid, 0, mating_cool, 10)
            and made_gers == made_before + 1,
            f"change={change_echo}/{main_ger_uid} recipes={len(recipes)} "
            f"compose={mega_status}/{ger_status} "
            f"bag={bag_start.get(7010, 0)}->{bag_after_compose.get(7010, 0)} "
            f"mate_change={mate_echo} mating={mating_times}/{mating_target}/"
            f"{mating_cool}/{mating_add}/{mating_done} main_db={main_db} "
            f"mate_db={mate_db} made={made_before}->{made_gers}")

        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        main_info, _, main_info_done = home_state(client)
        r = Reader(client.call(CMD_HOMESTEAD_FRIEND_INFO,
                               struct.pack(">I", mate_uid)).payload)
        seen_mate = r.u32()
        mate_info = {"name": r.string(), "energy": r.u8(), "matingTimes": r.u8(),
                     "matingCool": r.u32(), "matingAdd": r.u8(),
                     "monsterType": r.u16(), "monsterUID": r.u64(),
                     "monsterQuality": r.u16(), "monsterLevel": r.u16(),
                     "refresh": r.u32(), "skin": r.u32()}
        mate_rows = [machine_from(r) for _ in range(r.u16())]
        mate_info_done = r.pos == len(r.data)
        bag_restart = dict(bag_items(client))
        con = sqlite3.connect(args.db)
        main_db_after = con.execute(
            "SELECT monster_uid, mating_times, mating_cool_until, mating_add "
            "FROM homeland WHERE role_id = ?", (role_id,)).fetchone()
        mate_db_after = con.execute(
            "SELECT monster_uid, mating_times, mating_cool_until, mating_add "
            "FROM homeland WHERE role_id = ?", (mate_uid,)).fetchone()
        con.close()
        failures += not step(
            "guardian, mating cooldown and composed loot survive a SIGKILL",
            main_info_done and main_info["monsterUID"] == main_ger_uid
            and main_info["monsterType"] != 0 and main_info["matingTimes"] == 1
            and seen_mate == mate_uid and mate_info_done
            and mate_info["monsterUID"] == mate_ger_uid
            and mate_info["monsterType"] != 0
            and mate_info["matingTimes"] == 0
            and mate_info["matingCool"] == mating_cool
            and mate_info["matingAdd"] == 10
            and [row["number"] for row in mate_rows] == [1]
            and bag_restart.get(7210, 0) == 0
            and bag_restart.get(4501, 0) == 0
            and bag_restart.get(7010, 0) == bag_after_compose.get(7010, 0)
            and main_db_after == main_db and mate_db_after == mate_db,
            f"main={main_info} main_db={main_db_after} seen={seen_mate} "
            f"mate={mate_info} rows={mate_rows} "
            f"bag4561={bag_restart.get(4501, 0)}/7210={bag_restart.get(7210, 0)}/"
            f"7010={bag_restart.get(7010, 0)} mate_db={mate_db_after}")
        client.close()

        # phase 42: 公会 (schema v33). A guild is world state (guild + guild_member),
        # not a role row, so this proves three things: the create writes both tables,
        # a fresh process reads them back into cs_family_get_info (the loading probe
        # now answers noUnion 0 with the member array), and the owner's leave really
        # deletes the rows instead of leaving an orphan guild behind.
        client.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET gold = 1000000 WHERE name = ?", (account,))
        guild_name = "公会" + account[-6:]
        con.execute("DELETE FROM guild_member WHERE guild_id IN "
                    "(SELECT id FROM guild WHERE name = ?)", (guild_name,))
        con.execute("DELETE FROM guild WHERE name = ?", (guild_name,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        role_id = role_snapshot(client)["uid"]
        cost = Reader(client.call(CMD_FAMILY_CREATE_CONSUME).payload)
        need_coin, need_gold = cost.u32(), cost.u32()
        coin_before = role_snapshot(client)["coin"]
        raw_name = guild_name.encode()
        created = Reader(client.call(
            CMD_FAMILY_CREATE,
            struct.pack(">H", len(raw_name)) + raw_name + bytes([0])).payload)
        create_status = created.u8()
        guild = read_family_row(created)
        created.u32()  # request id
        coin_after = role_snapshot(client)["coin"]
        failures += not step(
            "cs_family_create charges the ladder and returns the new guild",
            need_coin == FAMILY_CREATE_COIN and need_gold == FAMILY_CREATE_DIAMOND
            and create_status == FAMILY_CREATE_OK and guild["name"] == guild_name
            and guild["ownerRole"] == role_id and guild["curNum"] == 1
            and len(guild["members"]) == 1
            and guild["members"][0]["familyTitle"] == FAMILY_TITLE_OWNER
            and coin_after == coin_before - FAMILY_CREATE_COIN
            and created.pos == len(created.data),
            f"cost=({need_coin},{need_gold}) status={create_status} "
            f"coin {coin_before} -> {coin_after} "
            f"members={guild['members']}")

        con = sqlite3.connect(args.db)
        stored_guild = con.execute("SELECT id, owner_role_id FROM guild WHERE name = ?",
                                   (guild_name,)).fetchone()
        stored_member = con.execute(
            "SELECT guild_id, name, title FROM guild_member WHERE role_id = ?",
            (role_id,)).fetchone()
        con.close()
        failures += not step(
            "the guild and its owner row are in the database",
            stored_guild is not None and stored_member is not None
            and stored_guild[0] == guild["familyID"] and stored_guild[1] == role_id
            and stored_member[0] == guild["familyID"] and stored_member[1] == account
            and stored_member[2] == FAMILY_TITLE_OWNER,
            f"guild={stored_guild} member={stored_member}")

        client.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        fam = Reader(client.call(CMD_FAMILY_INFO).payload)
        no_union = fam.u8()
        restored = read_family_row(fam)
        fam.u32()  # the request id TK_UnionManager+0xdc
        failures += not step(
            "the guild survives a SIGKILL and the probe takes the in-guild branch",
            no_union == 0 and restored["familyID"] == guild["familyID"]
            and restored["name"] == guild_name and restored["curNum"] == 1
            and [m["roleID"] for m in restored["members"]] == [role_id]
            and fam.pos == len(fam.data),
            f"noUnion={no_union} guild={ {k: v for k, v in restored.items() if k != 'members'} } "
            f"consumed={fam.pos}/{len(fam.data)}")
        left = Reader(client.call(CMD_FAMILY_LEAVE).payload)
        leave_status = left.u8()
        left.u8()
        left_row = read_family_row(left)
        probe = Reader(client.call(CMD_FAMILY_INFO).payload).u8()
        client.close()
        con = sqlite3.connect(args.db)
        guilds_left = con.execute("SELECT COUNT(*) FROM guild WHERE name = ?",
                                  (guild_name,)).fetchone()[0]
        members_left = con.execute("SELECT COUNT(*) FROM guild_member WHERE role_id = ?",
                                   (role_id,)).fetchone()[0]
        con.close()
        failures += not step(
            "the owner's leave disbands the guild and drops both rows",
            leave_status == FAMILY_LEAVE_OK and left_row["familyID"] == 0
            and probe == 1 and guilds_left == 0 and members_left == 0
            and left.pos == len(left.data),
            f"status={leave_status} probe={probe} guilds={guilds_left} "
            f"members={members_left}")

        # phase 43: 飞机 (schema v34). cs_carlos_sign records the 报名, an attack
        # spends one of the three daily challenges and takes the mine when the
        # deterministic fight is won, and all of it lives in the `karos` row, so a
        # SIGKILL must not hand the challenges back. The battlefield itself is
        # proven here too: 0x39e0 only reports status 1 while the role is signed,
        # the mine map is the five templates of xml/item/megamine.xml, and the
        # 0x39e5 row is what PM_LayerKarosOpen needs before it creates the layer.
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("DELETE FROM karos WHERE role_id = ?", (role_id,))
        # The buy ladder is paid in 钻石 and the account's bank is whatever the
        # earlier phases left, so pin it to make the price assertion deterministic.
        con.execute("UPDATE role SET diamond = 10000 WHERE name = ?", (account,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        sign = Reader(client.call(CMD_KAROS_SIGN).payload)
        sign_status, sign_battles = sign.u8(), sign.u32()
        war = read_karos_war_info(Reader(client.call(CMD_KAROS_WAR_BASE_INFO).payload))
        self_reply = Reader(client.call(CMD_KAROS_SELF).payload)
        plane = read_carlos_player_row(self_reply)
        plane_skills = self_reply.u16()
        attack = Reader(client.call(CMD_KAROS_ATTACK,
                                    struct.pack(">IIB", 0, 1, KAROS_TEST_MINE)).payload)
        attack_status = attack.u8()
        attack.u16()  # the mine id, read and dropped by the client
        read_fight_block(attack)
        attack_done = attack.pos == len(attack.data)
        info = read_karos_info(Reader(client.call(CMD_KAROS_INFO).payload))
        war_after = read_karos_war_info(
            Reader(client.call(CMD_KAROS_WAR_BASE_INFO).payload))
        owned = [m["targID"] for m in war_after["mines"] if m["owner"] == KAROS_OWNER_MINE]
        captured = owned == [KAROS_TEST_MINE]
        failures += not step(
            "the sign-up opens the war map and one attack moves the counters",
            sign_status == KAROS_SIGN_OK and sign_battles == KAROS_BATTLES_PER_DAY
            and war["status"] == 1 and war["end"] > 0
            and war["aPos"] == KAROS_ATTACKER_POS and war["dPos"] == KAROS_DEFENDER_POS
            and [(m["targID"], m["posX"], m["posY"]) for m in war["mines"]]
            == KAROS_MINE_SPOTS
            and all(m["gas"] == KAROS_MINE_GAS for m in war["mines"])
            # The players list carries my own craft: PM_LayerKarosMain::init makes
            # one node per row and marks mine as ours, so it cannot be empty.
            and len(war["players"]) == 1
            and war["players"][0]["roleID"] == role_id
            and (war["players"][0]["startX"], war["players"][0]["startY"])
            == KAROS_ATTACKER_POS
            and war["bombs"] == 0
            and plane["roleID"] == role_id and plane["serverID"] == 1
            and plane["type"] == KAROS_PLAYER_TYPE_ATTACKER
            and plane["blood"] == KAROS_PLANE_BLOOD
            and plane["speed"] == KAROS_PLANE_SPEED
            and (plane["startX"], plane["startY"]) == KAROS_ATTACKER_POS
            and plane["name"] == account and plane["attrs"] == []
            and plane_skills == 0 and self_reply.pos == len(self_reply.data)
            and attack_status in (KAROS_ATTACK_WIN, KAROS_ATTACK_LOSE)
            and attack_done and info["battles"] == KAROS_BATTLES_PER_DAY - 1
            and info["buyLeft"] == KAROS_BUY_MAX
            and info["prices"] == KAROS_BUY_PRICES
            and info["winNeed"] == KAROS_WIN_NEED_RES
            and (captured if attack_status == KAROS_ATTACK_WIN else owned == []),
            f"sign={sign_status}/{sign_battles} attack={attack_status} "
            f"plane={plane} war={ {k: v for k, v in war.items() if k != 'mines'} } "
            f"mines={len(war['mines'])} owned={owned} info={info}")

        buy = Reader(client.call(CMD_KAROS_BUY).payload)
        buy_status, buy_times, buy_left = buy.u8(), buy.u16(), buy.u16()
        info_bought = read_karos_info(Reader(client.call(CMD_KAROS_INFO).payload))
        ack = client.call(CMD_KAROS_OWN_MINE, struct.pack(">B", KAROS_TEST_MINE))
        failures += not step(
            "cs_carlos_buy charges the ladder and cs_carlos_ownMine is a bare ack",
            buy_status == KAROS_BUY_OK and buy_times == 1
            and buy_left == KAROS_BUY_MAX - 1
            and buy.pos == len(buy.data)
            and info_bought["battles"] == info["battles"] + 1
            and len(ack.payload) == 0,
            f"buy={buy_status}/{buy_times}/{buy_left} "
            f"battles {info['battles']} -> {info_bought['battles']} ack={ack.payload!r}")

        # 飞过去采一矿: the position is session state, but the capture it ends in is
        # a `karos` column, so this is the part a SIGKILL has to preserve.
        client.call(CMD_VERSION)  # drain the ack step's pushes
        client.pushes.clear()
        move = Reader(client.call(CMD_KAROS_MOVE,
                                  struct.pack(">B", KAROS_MOVE_MINE)).payload).u8()
        client.call(CMD_VERSION)
        move_self = next((p for p in client.pushes if p.cmd == SC_KAROS_SELF), None)
        moving = None
        if move_self is not None:
            moving = read_carlos_player_row(Reader(move_self.payload))
        target_spot = [s_ for s_ in KAROS_MINE_SPOTS if s_[0] == KAROS_MOVE_MINE][0]
        time.sleep(KAROS_TRAVEL_WAIT)
        client.pushes.clear()
        arrival_ack = client.call(CMD_KAROS_OWN_MINE,
                                  struct.pack(">B", KAROS_MOVE_MINE))
        client.call(CMD_VERSION)
        landed_self = next((p for p in client.pushes if p.cmd == SC_KAROS_SELF), None)
        landed = None
        if landed_self is not None:
            landed = read_carlos_player_row(Reader(landed_self.payload))
        landed_update = next((p for p in client.pushes if p.cmd == SC_KAROS_UPDATE), None)
        landed_mines = read_karos_update(landed_update.payload)["mines"] \
            if landed_update is not None else []
        time.sleep(KAROS_COLLECT_WAIT)
        war_mined = read_karos_war_info(
            Reader(client.call(CMD_KAROS_WAR_BASE_INFO).payload))
        mined = next((m for m in war_mined["mines"]
                      if m["targID"] == KAROS_MOVE_MINE), None)
        failures += not step(
            "cs_carlos_mov flies the plane and the arrival poll takes the mine",
            move == KAROS_MOVE_OK and moving is not None
            and moving["fly"] == KAROS_AIRCRAFT_ID
            and (moving["startX"], moving["startY"]) == KAROS_ATTACKER_POS
            and (moving["endX"], moving["endY"]) == (target_spot[1], target_spot[2])
            and len(arrival_ack.payload) == 0
            and landed is not None and landed["fly"] == KAROS_AIRCRAFT_ID
            and (landed["startX"], landed["startY"]) == (target_spot[1], target_spot[2])
            and [m["targID"] for m in landed_mines] == [s_[0] for s_ in KAROS_MINE_SPOTS]
            and [m["targID"] for m in landed_mines
                 if m["owner"] == KAROS_OWNER_MINE] == [KAROS_MOVE_MINE]
            and mined is not None and mined["owner"] == KAROS_OWNER_MINE
            and mined["aGas"] >= KAROS_GAS_PER_SECOND * KAROS_COLLECT_WAIT
            and mined["ownSec"] > 0,
            f"move={move} moving={moving} landed={landed} "
            f"mines={landed_mines} mined={mined}")

        # The war map's 资源 bar is summed client-side from the mine rows the
        # manager already holds, and a parked plane sends nothing: the server has to
        # re-announce the board on its own clock, otherwise the bar never moves. The
        # window has to outlast one wall-clock second plus a slow tick loop.
        def idle_updates(wait: float) -> list:
            time.sleep(wait)
            client.pushes.clear()
            client.call(CMD_VERSION)
            return [read_karos_update(frame.payload) for frame in client.pushes
                    if frame.cmd == SC_KAROS_UPDATE]

        idle_a = idle_updates(2.5)
        idle_b = idle_updates(2.5)
        idle_mine_a = next((m for frame in idle_a[-1:] for m in frame["mines"]
                            if m["targID"] == KAROS_MOVE_MINE), None)
        idle_mine_b = next((m for frame in idle_b[-1:] for m in frame["mines"]
                            if m["targID"] == KAROS_MOVE_MINE), None)
        failures += not step(
            "a collecting mine is re-announced without a request and keeps filling",
            bool(idle_a) and bool(idle_b)
            and idle_mine_a is not None and idle_mine_b is not None
            and idle_mine_a["owner"] == KAROS_OWNER_MINE
            and idle_mine_b["owner"] == KAROS_OWNER_MINE
            and idle_mine_b["aGas"] > idle_mine_a["aGas"],
            f"ticks={len(idle_a)}/{len(idle_b)} "
            f"mine {idle_mine_a} -> {idle_mine_b}")

        con = sqlite3.connect(args.db)
        stored_karos = con.execute(
            "SELECT battles_used, sign, mine, mine_until FROM karos WHERE role_id = ?",
            (role_id,)).fetchone()
        con.close()
        client.close()
        server.stop()
        server.start()
        client = login(args.port, account)
        info_after = read_karos_info(Reader(client.call(CMD_KAROS_INFO).payload))
        respawned = read_carlos_player_row(Reader(client.call(CMD_KAROS_SELF).payload))
        war_respawned = read_karos_war_info(
            Reader(client.call(CMD_KAROS_WAR_BASE_INFO).payload))
        kept = [m["targID"] for m in war_respawned["mines"]
                if m["owner"] == KAROS_OWNER_MINE]
        resign = Reader(client.call(CMD_KAROS_SIGN).payload).u8()
        unrequest = Reader(client.call(CMD_KAROS_UNREQUEST).payload).u8()
        unsigned_attack = Reader(client.call(
            CMD_KAROS_ATTACK,
            struct.pack(">IIB", 0, 1, KAROS_TEST_MINE)).payload).u8()
        sign_again = Reader(client.call(CMD_KAROS_SIGN).payload).u8()
        client.close()
        failures += not step(
            "the plane record survives a SIGKILL and clears on cs_carlos_unrequest",
            stored_karos is not None and stored_karos[0] == 1
            and stored_karos[1] == 1
            and stored_karos[2] == KAROS_MOVE_MINE
            and stored_karos[3] > int(time.time())
            # The plane itself is session state: a new session spawns at A and
            # reports the capture through the mine row, not through the craft.
            and (respawned["startX"], respawned["startY"]) == KAROS_ATTACKER_POS
            and respawned["targetID"] == 0
            and respawned["fly"] == KAROS_AIRCRAFT_ID
            and kept == [KAROS_MOVE_MINE]
            and info_after["battles"] == info_bought["battles"]
            and info_after["curBuy"] == 1
            and resign == KAROS_SIGN_ALREADY
            and unrequest == KAROS_UNREQUEST_OK
            and unsigned_attack == KAROS_ATTACK_NOT_SIGNED
            and sign_again == KAROS_SIGN_OK,
            f"db={stored_karos} info={info_after} respawned={respawned} "
            f"kept={kept} resign={resign} "
            f"unrequest={unrequest} attack={unsigned_attack} sign={sign_again}")

        print("phase 33: real arena PvP swaps two roles' ladder places and keeps them")
        # PLAN_B batch 5, slice 1: 0x2A32 lists every persisted role, and 0x2A34
        # against one of them fights *its* front spirit and moves both ladder
        # places (the winner takes the beaten rank, the beaten role drops to the
        # winner's old one). The second role is seeded through the database so the
        # check does not depend on a duel's dice: its spirit is far higher level, so
        # the exchange is a certainty, and the two ranks start 100 apart so a swap
        # is visible on both rows.
        client = login(args.port, account)
        rival_account = account + "_rival"
        rival = login(args.port, rival_account)
        rival_snap = role_snapshot(rival)
        rival_id = rival_snap["uid"]
        client.close()
        rival.close()
        server.kill()
        con = sqlite3.connect(args.db)
        main_id = con.execute("SELECT id FROM role WHERE name = ?", (account,)).fetchone()[0]
        con.execute("UPDATE role SET pvp_rank = 1900, pvp_best_rank = 1900 WHERE id = ?",
                    (main_id,))
        con.execute("UPDATE role SET pvp_rank = 2000, pvp_best_rank = 2000 WHERE id = ?",
                    (rival_id,))
        con.execute("UPDATE ger SET level = 40 WHERE role_id = ?", (rival_id,))
        con.execute("UPDATE ger SET level = 1 WHERE role_id = ?", (main_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        rival = login(args.port, rival_account)
        main_rank, main_rows, _, _ = pvp_get_list(client)
        rival_rank, rival_rows, _, _ = pvp_get_list(rival)
        listed = next((row for row in rival_rows if row["role_id"] == main_id), None)
        failures += not step(
            "a seeded role shows up on the other side's 0x2A32 with its own rank",
            main_rank == 1900 and rival_rank == 2000
            and listed is not None and listed["rank"] == 1900
            and listed["name"] == role_snapshot(client)["name"],
            f"main={main_rank} rival={rival_rank} listed={listed} "
            f"rows={[(r['role_id'], r['rank']) for r in rival_rows]}")
        duel = pvp_fight(rival, main_id, listed["rank"] if listed else 0)
        main_after = pvp_get_list(client)[0]
        rival_after = pvp_get_list(rival)[0]
        client.close()
        rival.close()
        failures += not step(
            "beating a real role swaps both ladder places and pays the duel",
            duel["status"] == 1 and duel["win"] == 1
            and duel["new_rank"] == 1900 and duel["medal"] > 0 and duel["badge"] > 0
            and rival_after == 1900 and main_after == 2000,
            f"status={duel['status']} win={duel['win']} new_rank={duel['new_rank']} "
            f"medal={duel['medal']} rank main 1900->{main_after} rival 2000->{rival_after}")
        server.kill()
        server.start()
        client = login(args.port, account)
        rival = login(args.port, rival_account)
        kept_main = pvp_get_list(client)[0]
        kept_rival = pvp_get_list(rival)[0]
        client.close()
        rival.close()
        failures += not step(
            "the exchanged places survive a SIGKILL on both roles",
            kept_main == 2000 and kept_rival == 1900,
            f"main={kept_main} rival={kept_rival}")

        # phase 44: 好友送体力 (schema v35). A friend is every other role row, and
        # the two flags behind 0x2db6 live in friend_energy keyed by day, so a
        # SIGKILL must not let the same player send twice or lose a pending gift.
        # The PvP phase above closes its client, so this one logs in again.
        client = login(args.port, account)
        friend_account = account + "fr"
        friend_client = login(args.port, friend_account)
        friend_role = login_summary(friend_client, friend_account)["uid"]
        friend_client.close()
        friend_send = Reader(client.call(CMD_FRIEND_SEND_ENERGY,
                                         struct.pack(">I", friend_role)).payload)
        friend_send_status = friend_send.u8()
        friend_send.u32()
        friend_listing = Reader(client.call(CMD_FRIEND_GET_LIST, bytes([1])).payload)
        friend_listing.u8()
        friend_rows = [read_friend_row(friend_listing) for _ in range(friend_listing.u16())]
        friend_listing.u8()
        friend_listing.u8()
        friend_sent_row = next((r for r in friend_rows if r["roleID"] == friend_role), None)
        server.kill()
        server.start()
        client = login(args.port, account)
        friend_after = Reader(client.call(CMD_FRIEND_GET_LIST, bytes([1])).payload)
        friend_after.u8()
        friend_after_rows = [read_friend_row(friend_after) for _ in range(friend_after.u16())]
        friend_after.u8()
        friend_after.u8()
        friend_kept = next((r for r in friend_after_rows if r["roleID"] == friend_role), None)
        failures += not step(
            "the 已送 flag survives a SIGKILL on the sender",
            friend_send_status == FRIEND_SEND_OK
            and friend_sent_row is not None and friend_sent_row["canSendEnergy"] == 2
            and friend_kept is not None and friend_kept["canSendEnergy"] == 2,
            f"send={friend_send_status} "
            f"before={friend_sent_row is not None and friend_sent_row['canSendEnergy']} "
            f"after={friend_kept is not None and friend_kept['canSendEnergy']}")

        friend_client = login(args.port, friend_account)
        friend_pending = Reader(friend_client.call(CMD_FRIEND_GET_LIST, bytes([1])).payload)
        friend_pending.u8()
        friend_pending_rows = [read_friend_row(friend_pending)
                               for _ in range(friend_pending.u16())]
        friend_pending.u8()
        friend_pending.u8()
        friend_pending_row = next((r for r in friend_pending_rows if r["roleID"] == role_id),
                                  None)
        friend_energy_before = role_snapshot(friend_client)["energy"]
        friend_claim = Reader(friend_client.call(
            CMD_FRIEND_GIVE_ENERGY,
            struct.pack(">H", 1) + struct.pack(">I", role_id)).payload)
        friend_claim_status, friend_claim_count = friend_claim.u8(), friend_claim.u16()
        friend_claimed = [friend_claim.u32() for _ in range(friend_claim_count)]
        friend_claim.u8()
        friend_energy_after = role_snapshot(friend_client)["energy"]
        server.kill()
        server.start()
        friend_client = login(args.port, friend_account)
        friend_again = Reader(friend_client.call(CMD_FRIEND_GET_LIST, bytes([1])).payload)
        friend_again.u8()
        friend_again_rows = [read_friend_row(friend_again)
                             for _ in range(friend_again.u16())]
        friend_again.u8()
        friend_again.u8()
        friend_again_row = next((r for r in friend_again_rows if r["roleID"] == role_id), None)
        friend_client.close()
        failures += not step(
            "a pending gift is claimable once and stays claimed across a restart",
            friend_pending_row is not None and friend_pending_row["canGiveEnergy"] == 1
            and friend_claim_status == FRIEND_GIVE_OK and friend_claimed == [role_id]
            and friend_energy_after == friend_energy_before + FRIEND_ENERGY_PER_CLAIM
            and friend_again_row is not None and friend_again_row["canGiveEnergy"] == 0,
            f"pending={friend_pending_row is not None and friend_pending_row['canGiveEnergy']} "
            f"claim={friend_claim_status}/{friend_claimed} "
            f"energy={friend_energy_before}->{friend_energy_after} "
            f"after={friend_again_row is not None and friend_again_row['canGiveEnergy']}")
        client.close()

        # phase 45: 世界聊天 (batch 5 slice 2 + L2). The ring is memory-only, so a
        # SIGKILL must wipe it: the next line a restarted process accepts has to be
        # the only row in 0x3141. vertical_slice 29b covers the other half of the
        # delta contract (a broadcast carries n=1 while 0x3140 still returns the
        # whole ring).
        client = login(args.port, account)
        talk_text = f"persist {int(time.time()) % 100000}".encode()
        talk_status = Reader(client.call(
            CMD_TALK_WORLD,
            bytes([TALK_CHANNEL_WORLD]) + struct.pack(">H", len(talk_text))
            + talk_text).payload).u8()
        before = Reader(client.call(CMD_TALK_LIST,
                                    bytes([TALK_CHANNEL_WORLD])).payload)
        before.u8()
        before_rows = [read_talk_row(before) for _ in range(before.u16())]
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        empty = Reader(client.call(CMD_TALK_LIST,
                                   bytes([TALK_CHANNEL_WORLD])).payload)
        empty_channel, empty_count = empty.u8(), empty.u16()
        after_text = f"after {int(time.time()) % 100000}".encode()
        after_status = Reader(client.call(
            CMD_TALK_WORLD,
            bytes([TALK_CHANNEL_WORLD]) + struct.pack(">H", len(after_text))
            + after_text).payload).u8()
        after = Reader(client.call(CMD_TALK_LIST,
                                   bytes([TALK_CHANNEL_WORLD])).payload)
        after.u8()
        after_rows = [read_talk_row(after) for _ in range(after.u16())]
        failures += not step(
            "world chat is memory-only: a SIGKILL wipes the ring and the next line is alone",
            talk_status == 0 and before_rows
            and before_rows[-1]["text"] == talk_text.decode()
            and empty_channel == TALK_CHANNEL_WORLD and empty_count == 0
            and after_status == 0 and len(after_rows) == 1
            and after_rows[0]["text"] == after_text.decode(),
            f"send={talk_status} before={[r['text'] for r in before_rows]} "
            f"after_restart={empty_count} next={after_status}/"
            f"{[r['text'] for r in after_rows]}")
        client.close()

        # phase 46: 飞机赛季排行榜 (0x3a01 -> 0x3a02). The board is built from the
        # `karos` rows (score = cumulative plane damage), so a SIGKILL must leave
        # the same role at the same rank with the same score - the ranking is a DB
        # read, not session memory. Phase 32 left this role signed up with damage
        # from its attack, which is what the board has to keep.
        client = login(args.port, account)
        rank_before = karos_rank_board(client)
        server.kill()
        server.start()
        client = login(args.port, account)
        rank_after = karos_rank_board(client)
        client.close()
        self_before, self_after = rank_before["self"], rank_after["self"]
        failures += not step(
            "the plane season board keeps its rank and score across a SIGKILL",
            rank_before["status"] == 1 and rank_after["status"] == 1
            and rank_before["year"] == rank_after["year"] >= 2020
            and rank_before["season_no"] == rank_after["season_no"]
            and 1 <= rank_after["season_no"] <= 4
            and self_before["role_id"] == role_id and self_before["rank"] > 0
            and self_before["score"] > 0
            and self_after["rank"] == self_before["rank"]
            and self_after["score"] == self_before["score"]
            and rank_before["reader"].pos == len(rank_before["reader"].data)
            and rank_after["reader"].pos == len(rank_after["reader"].data),
            f"before={self_before} after={self_after} "
            f"rows={[(r['role_id'], r['rank'], r['score']) for r in rank_after['rows']]}")

        # phase 47: 扭蛋/宝箱商店 (TK_ShopManager: 0x2EE7/0x2EEB/0x2EEF/0x2EF1/
        # 0x2EE3). No new table: the free counters ride on role_daily keys 8..13
        # (schema v24) and the drawn spirits/items go through the existing ger /
        # item rows. One SIGKILL has to keep the counters, both new spirits and
        # the equipped currency/reward bag deltas.
        client = login(args.port, account)
        box_cards = box_shop_info(client)
        box_counts = box_get_count(client)
        gers_before_box = login_summary(client, account)["gers"]
        free_start = box_free_info(client)
        spirit_status, spirit_rewards = box_free_open(client, 1)       # 精灵 item
        diamond_status, diamond_rewards = box_free_open(client, 11)    # 精灵 diamond
        equip_status, equip_rewards = box_free_open(client, 2)         # 精灵装备 item
        trainer_status, trainer_rewards = box_free_open(client, 100)   # 训练师装备 item
        free_after = box_free_info(client)
        mail_id = mail_grant(client, MAIL_BOX, MAIL_TID, "box persist",
                             BOX_ITEM_TRAINER_EQUIP, 2)
        mail_draw(client, mail_id)
        bag_before_paid = dict(bag_items(client))
        paid_status, paid_rewards = box_shop(client, BOX_TRAINER_EQUIP, 0)
        bag_after_paid = dict(bag_items(client))
        paid_item = paid_rewards[0][1] if paid_rewards else 0
        # Spend the second 能量陀螺 too: the stack hits zero and is erased from
        # role.items, which used to leave its last row in the item table.
        paid2_status, paid2_rewards = box_shop(client, BOX_TRAINER_EQUIP, 0)
        bag_after_paid2 = dict(bag_items(client))
        paid2_item = paid2_rewards[0][1] if paid2_rewards else 0
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        free_kept = box_free_info(client)
        gers_kept = login_summary(client, account)["gers"]
        bag_kept = dict(bag_items(client))
        client.close()
        failures += not step(
            "扭蛋 free counters, drawn spirits and paid item rewards survive a SIGKILL",
            box_cards == [(BOX_SPIRIT, 400, 4000, 1, 0, 0),
                          (BOX_SPIRIT_EQUIP, 400, 4000, 1, 0, 0),
                          (BOX_TRAINER_EQUIP, 400, 4000, 1, 0, 0)]
            and box_counts == [1, 1, BOX_ITEM_SPIRIT, 1, BOX_ITEM_SPIRIT_EQUIP, 1,
                               1, BOX_ITEM_TRAINER_EQUIP, 1]
            and free_start == [0, 0, 0, 0, 0, 0, 5, 1]
            and spirit_status == 1 and len(spirit_rewards) == 1
            and spirit_rewards[0][0] == 7
            and diamond_status == 1 and len(diamond_rewards) == 1
            and diamond_rewards[0][0] == 7
            and equip_status == 1 and len(equip_rewards) == 1
            and equip_rewards[0][0] == 6
            and trainer_status == 1 and len(trainer_rewards) == 1
            and trainer_rewards[0][0] == 6
            and free_after == [1, 1, 1, 0, 1, 0, 5, 1]
            and paid_status == 1 and len(paid_rewards) == 1 and paid_rewards[0][0] == 6
            and bag_after_paid.get(BOX_ITEM_TRAINER_EQUIP, 0)
            == bag_before_paid.get(BOX_ITEM_TRAINER_EQUIP, 0) - 1
            and bag_after_paid.get(paid_item, 0)
            == bag_before_paid.get(paid_item, 0) + 1
            and paid2_status == 1 and len(paid2_rewards) == 1 and paid2_rewards[0][0] == 6
            and bag_after_paid2.get(BOX_ITEM_TRAINER_EQUIP, 0) == 0
            and bag_after_paid2.get(paid2_item, 0)
            == bag_after_paid.get(paid2_item, 0) + 1
            and free_kept == free_after
            and gers_kept == gers_before_box + 2
            and bag_kept.get(BOX_ITEM_TRAINER_EQUIP, 0) == 0
            and bag_kept.get(paid_item, 0) == bag_after_paid2.get(paid_item, 0)
            and bag_kept.get(paid2_item, 0) == bag_after_paid2.get(paid2_item, 0),
            f"cards={box_cards} counts={box_counts} free={free_start}->{free_after}->{free_kept} "
            f"pull={spirit_status}/{spirit_rewards} {diamond_status}/{diamond_rewards} "
            f"{equip_status}/{equip_rewards} {trainer_status}/{trainer_rewards} "
            f"paid={paid_status}/{paid_rewards} {paid2_status}/{paid2_rewards} "
            f"gers={gers_before_box}->{gers_kept} "
            f"bag paid={bag_before_paid.get(BOX_ITEM_TRAINER_EQUIP, 0)}->"
            f"{bag_after_paid.get(BOX_ITEM_TRAINER_EQUIP, 0)}->"
            f"{bag_after_paid2.get(BOX_ITEM_TRAINER_EQUIP, 0)} kept="
            f"{bag_kept.get(BOX_ITEM_TRAINER_EQUIP, 0)} "
            f"item={paid_item}:{bag_before_paid.get(paid_item, 0)}->"
            f"{bag_after_paid2.get(paid_item, 0)} kept={bag_kept.get(paid_item, 0)} "
            f"item2={paid2_item}:{bag_after_paid2.get(paid2_item, 0)} "
            f"kept={bag_kept.get(paid2_item, 0)}")

        # phase 48: 礼盒开箱 (0x2EE1/0x2EED) and cs_box_shopboxdtl (0x2EF4).
        client = login(args.port, account)
        day_end = local_day_end()
        dtl = box_shopboxdetail(client)
        coin_box_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "box coin",
                                   BOX_COIN_1000, 3)
        mail_draw(client, coin_box_mail)
        equip_box_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "box equip",
                                    BOX_EQUIP_STAR1, 1)
        mail_draw(client, equip_box_mail)
        egg_box_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "box spirit egg",
                                  BOX_SPIRIT_EGG_7, 2)
        mail_draw(client, egg_box_mail)
        bag_before_boxes = dict(bag_items(client))
        coin_before_boxes = role_snapshot(client)["coin"]
        gers_before_boxes = login_summary(client, account)["gers"]
        single_status, single_rewards, single_box = box_item(client, BOX_COIN_1000)
        multi_status, multi_rewards, multi_box = box_item_multi(client, BOX_COIN_1000, 2)
        equip_status, equip_rewards, equip_box = box_item(client, BOX_EQUIP_STAR1)
        egg_status, egg_rewards, egg_box = box_item_multi(client, BOX_SPIRIT_EGG_7, 2)
        bag_after_boxes = dict(bag_items(client))
        coin_after_boxes = role_snapshot(client)["coin"]
        item_meta = box_item_meta()
        general_meta = box_general_meta()
        equip_item = equip_rewards[0][1] if len(equip_rewards) == 1 else 0
        equip_count = sum(count for _, _, count in equip_rewards)
        egg_count = sum(count for _, _, count in egg_rewards)
        client.close()
        failures += not step(
            "box opening pays coin/equipment/spirit pools and shopboxdtl carries daily refresh times",
            len(dtl) == 9 and all(abs(v - day_end) <= 2 for v in dtl)
            and single_status == 1 and single_rewards == [(1, 0, 1000)]
            and single_box == BOX_COIN_1000
            and multi_status == 1 and multi_rewards == [(1, 0, 2000)]
            and multi_box == BOX_COIN_1000
            and coin_after_boxes == coin_before_boxes + 3000
            and equip_status == 1 and equip_box == BOX_EQUIP_STAR1
            and equip_count == 1 and item_meta.get(equip_item) is not None
            and item_meta[equip_item][0] in range(50, 56)
            and item_meta[equip_item][1] == 1
            and bag_after_boxes.get(equip_item, 0)
            == bag_before_boxes.get(equip_item, 0) + 1
            and egg_status == 1 and egg_box == BOX_SPIRIT_EGG_7
            and egg_count == 2
            and all(wire_type == 7
                    and general_meta.get(type_id, (0, 1))[1] == 0
                    and general_meta.get(type_id, (0, 0))[0] == 7
                    for wire_type, type_id, _ in egg_rewards)
            and bag_after_boxes.get(BOX_COIN_1000, 0) == 0
            and bag_after_boxes.get(BOX_EQUIP_STAR1, 0) == 0
            and bag_after_boxes.get(BOX_SPIRIT_EGG_7, 0) == 0,
            f"dtl={dtl} day_end={day_end} single={single_status}/{single_rewards}/{single_box} "
            f"multi={multi_status}/{multi_rewards}/{multi_box} "
            f"equip={equip_status}/{equip_rewards}/{equip_box} "
            f"egg={egg_status}/{egg_rewards}/{egg_box} "
            f"coin={coin_before_boxes}->{coin_after_boxes} "
            f"bag={bag_before_boxes}->{bag_after_boxes}")
        server.kill()
        server.start()
        client = login(args.port, account)
        bag_kept_boxes = dict(bag_items(client))
        coin_kept_boxes = role_snapshot(client)["coin"]
        gers_kept_boxes = login_summary(client, account)["gers"]
        client.close()
        failures += not step(
            "opened boxes stay consumed and their rewards survive a SIGKILL",
            bag_kept_boxes.get(BOX_COIN_1000, 0) == 0
            and bag_kept_boxes.get(BOX_EQUIP_STAR1, 0) == 0
            and bag_kept_boxes.get(BOX_SPIRIT_EGG_7, 0) == 0
            and coin_kept_boxes == coin_after_boxes
            and bag_kept_boxes.get(equip_item, 0) == bag_after_boxes.get(equip_item, 0)
            and gers_kept_boxes == gers_before_boxes + 2,
            f"boxes={bag_kept_boxes.get(BOX_COIN_1000, 0)}/"
            f"{bag_kept_boxes.get(BOX_EQUIP_STAR1, 0)}/"
            f"{bag_kept_boxes.get(BOX_SPIRIT_EGG_7, 0)} "
            f"coin={coin_after_boxes}->{coin_kept_boxes} "
            f"equip={equip_item}:{bag_after_boxes.get(equip_item, 0)}->"
            f"{bag_kept_boxes.get(equip_item, 0)} "
            f"gers={gers_before_boxes}->{gers_kept_boxes}")

        # phase 49: 活动中心/日常 (B2, schema v38). 招财 lifts coin_buy_times
        # (role column, snapshot field 31) and claim 1 marks slot 0 of the
        # 0x2EA8 energy list (role_daily keys 14/15/16); both survive SIGKILL.
        client = login(args.port, account)
        topup = mail_grant(client, MAIL_BOX, MAIL_TID, "b2 persist", 20008, 500)
        mail_draw(client, topup)
        alist = activity_list(client)
        pre = role_snapshot(client)
        coin1 = role_multi_buy_energy(client, 5, 1)
        after_coin = role_snapshot(client)
        energy1 = role_get_energy(client, 1)
        after_energy = role_snapshot(client)
        slots1 = activity_energy(client)
        tasks1, _ = task_info(client)
        rows1 = {tid: (st, val) for section in tasks1 for tid, st, val in section}
        client.close()
        failures += not step(
            "招财/活动中心领体力 move the v38 columns and daily slots before a SIGKILL",
            len(alist) == 10 and alist[0][0] == 0x1F6
            and coin1["status"] == 1 and coin1["type"] == 5
            and coin1["coin_buy_times"] == 1
            and after_coin["coin_buy_times"] == 1
            and after_coin["coin"] == pre["coin"] + 30000
            and after_coin["gold"] == pre["gold"] - 1
            and energy1 == 1
            and after_energy["energy"] == min(65535, after_coin["energy"] + 60)
            and slots1[0][3] == 2 and slots1[1][3] == 0
            and rows1.get(40025) == (3, 1) and rows1.get(40022) == (2, 1),
            f"coins={coin1} slot0={slots1[0]} energy={after_energy['energy']} "
            f"2012={rows1.get(40022)} 130={rows1.get(40025)}")
        server.kill()
        server.start()
        client = login(args.port, account)
        restored = role_snapshot(client)
        slots2 = activity_energy(client)
        energy2 = role_get_energy(client, 2)
        restored2 = role_snapshot(client)
        again = role_get_energy(client, 1)
        client.close()
        day = int(time.strftime("%Y%m%d"))
        con = sqlite3.connect(args.db)
        rid = con.execute("SELECT id FROM role WHERE name = ?", (account,)).fetchone()[0]
        db_coin = con.execute("SELECT coin_buy_times FROM role WHERE id = ?",
                              (rid,)).fetchone()[0]
        daily = dict(con.execute(
            "SELECT key, value FROM role_daily WHERE role_id = ? AND day = ? "
            "AND key IN (14, 15, 16)", (rid, day)).fetchall())
        con.close()
        failures += not step(
            "coin_buy_times and the claimed energy slot survive a SIGKILL",
            restored["coin_buy_times"] == 1 and db_coin == 1
            and restored["coin"] == after_energy["coin"]
            and restored["gold"] == after_energy["gold"]
            and slots2[0][3] == 2 and slots2[1][3] == 0
            and energy2 == 1 and again == 3
            and restored2["energy"] == min(65535, restored["energy"] + 60)
            and daily.get(14) == 1 and daily.get(15) == 2 and daily.get(16) == 3,
            f"wire={restored['coin_buy_times']} db={db_coin} slots={slots2} "
            f"again={again} energy={restored['energy']}->{restored2['energy']} "
            f"daily={daily}")

        # A v37 database has no coin_buy_times column; v37 -> v38 must add it
        # with the default 0 and keep the role row intact.
        server.stop()
        v37_path = args.db + ".v37"
        if os.path.exists(v37_path):
            os.remove(v37_path)
        src = sqlite3.connect(args.db)
        dst = sqlite3.connect(v37_path)
        src.backup(dst)
        src.close()
        dst.execute("ALTER TABLE role DROP COLUMN coin_buy_times")
        dst.execute("ALTER TABLE role DROP COLUMN ticket")
        for column in ("worship_task_id", "worship_seq",
                       "worship_task_fought", "worship_fight_reward"):
            dst.execute(f"ALTER TABLE role DROP COLUMN {column}")
        for column in ("worship_day", "worship_times", "worship_reward"):
            dst.execute(f"ALTER TABLE guild DROP COLUMN {column}")
        dst.execute("DROP TABLE feedback")
        dst.execute("DROP TABLE home_task")
        dst.execute("DROP TABLE home_cirrus")
        dst.execute("DROP TABLE item_equip")
        dst.execute("ALTER TABLE homeland DROP COLUMN homeland_point")
        dst.execute("PRAGMA user_version = 37")
        dst.commit()
        dst.close()
        server.db = v37_path
        server.start()
        server.stop()
        con = sqlite3.connect(v37_path)
        version37 = con.execute("PRAGMA user_version").fetchone()[0]
        columns37 = {row[1] for row in con.execute("PRAGMA table_info(role)")}
        migrated37 = con.execute(
            "SELECT name, coin_buy_times FROM role WHERE name = ?",
            (account,)).fetchone()
        con.close()
        os.remove(v37_path)
        server.db = args.db
        failures += not step(
            "a v37 database migrates to v39 and adds coin_buy_times defaulting to 0",
            version37 == SCHEMA_VERSION and "coin_buy_times" in columns37
            and migrated37 == (account, 0),
            f"version={version37} columns={sorted(columns37)} row={migrated37}")

        # phase 50: B3 flag maps (schema v39). cs_pkqBook_set_bit_flag 0x6090
        # and cs_maintask_set_bit_flag 0x4017 persist into role_flag under kind
        # 1/2 and the query commands 0x608e/0x4015 hand them back; both survive
        # SIGKILL. A v38 database has no role_flag table and migrates on start.
        server.start()
        client = login(args.port, account)
        pre_pkq = pkq_book_bit_flag(client, 2)
        pre_main = maintask_bit_flag(client, 7)
        set_pkq = pkq_book_set_bit_flag(client, 2, 1)
        set_main = maintask_set_bit_flag(client, 7, 1)
        post_pkq = pkq_book_bit_flag(client, 2)
        post_main = maintask_bit_flag(client, 7)
        unset_pkq = pkq_book_bit_flag(client, 99)
        client.close()
        failures += not step(
            "B3 pkqBook/maintask set_bit_flag store and query flags before SIGKILL",
            pre_pkq == (2, 0) and set_pkq == (2, 1) and post_pkq == (2, 1)
            and pre_main == (7, 0) and set_main == (7, 1) and post_main == (7, 1)
            and unset_pkq == (99, 0),
            f"pkq={pre_pkq}->{set_pkq}->{post_pkq} main={pre_main}->{set_main}"
            f"->{post_main} unset={unset_pkq}")
        server.kill()
        server.start()
        client = login(args.port, account)
        restored_pkq = pkq_book_bit_flag(client, 2)
        restored_main = maintask_bit_flag(client, 7)
        client.close()
        con = sqlite3.connect(args.db)
        rid = con.execute("SELECT id FROM role WHERE name = ?", (account,)).fetchone()[0]
        flag_rows = sorted(con.execute(
            "SELECT kind, flag_key, flag_value FROM role_flag WHERE role_id = ?",
            (rid,)).fetchall())
        con.close()
        failures += not step(
            "B3 role_flag rows survive a SIGKILL and query back with their values",
            restored_pkq == (2, 1) and restored_main == (7, 1)
            and flag_rows == [(1, 2, 1), (2, 7, 1)],
            f"pkq={restored_pkq} main={restored_main} rows={flag_rows}")

        # phase 51: B4 飞机升阶/技能 (schema v40). 0x39d3 -> 0x39d4 charges the
        # current template's updateneed and persists `karos.plane_level`; the
        # 0x39e5 skill rows are rebuilt from the Type-105 bag items. Both survive
        # SIGKILL, and the upgrade charge is taken only once.
        client = login(args.port, account)
        sign_b4 = Reader(client.call(CMD_KAROS_SIGN).payload).u8()
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, "B4 persist skill",
                                     KAROS_SKILL_ITEM_HIDE_LV1, 1))
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, "B4 persist gold",
                                     20007, KAROS_UPGRADE_1_GOLD))
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, "B4 persist diamond",
                                     20008, KAROS_UPGRADE_1_DIAMOND))
        b4_role_id = role_snapshot(client)["uid"]
        wallet_b4_before = role_snapshot(client)
        upgrade_b4 = Reader(client.call(CMD_KAROS_PLANE_UPLEVEL).payload).u8()
        wallet_b4_after = role_snapshot(client)
        info_b4 = read_karos_info(Reader(client.call(CMD_KAROS_INFO).payload))
        b4_self = Reader(client.call(CMD_KAROS_SELF).payload)
        b4_plane, b4_skills = read_karos_self(b4_self)
        failures += not step(
            "B4 0x39d3/0x39d4 charges the aircraft ladder and 0x39e5 carries the "
            "unlocked skill row",
            sign_b4 in (KAROS_SIGN_OK, KAROS_SIGN_ALREADY)
            and upgrade_b4 == KAROS_UPLEVEL_OK
            and info_b4["plane"] == KAROS_AIRCRAFT_ID_2
            and b4_plane["fly"] == KAROS_AIRCRAFT_ID_2
            and b4_plane["speed"] == KAROS_AIRCRAFT_SPEED_2
            and len(b4_skills) == 1
            and (b4_skills[0]["pos"], b4_skills[0]["skill_id"],
                 b4_skills[0]["cd"]) == (1, 1001, 240)
            and wallet_b4_after["coin"]
            == wallet_b4_before["coin"] - KAROS_UPGRADE_1_GOLD
            and wallet_b4_after["gold"]
            == wallet_b4_before["gold"] - KAROS_UPGRADE_1_DIAMOND
            and b4_self.pos == len(b4_self.data),
            f"sign={sign_b4} up={upgrade_b4} info={info_b4} plane={b4_plane} "
            f"skills={b4_skills} wallet={wallet_b4_before}->{wallet_b4_after}")
        client.close()
        con = sqlite3.connect(args.db)
        stored_b4 = con.execute(
            "SELECT plane_level FROM karos WHERE role_id = ?", (b4_role_id,)).fetchone()
        con.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        info_b4_kept = read_karos_info(Reader(client.call(CMD_KAROS_INFO).payload))
        self_b4_kept = Reader(client.call(CMD_KAROS_SELF).payload)
        plane_b4_kept, skills_b4_kept = read_karos_self(self_b4_kept)
        wallet_b4_kept = role_snapshot(client)
        bag_b4_kept = dict(bag_items(client))
        client.close()
        failures += not step(
            "the plane level and skill unlock survive a SIGKILL",
            stored_b4 is not None and stored_b4[0] == KAROS_AIRCRAFT_ID_2
            and info_b4_kept["plane"] == KAROS_AIRCRAFT_ID_2
            and plane_b4_kept["fly"] == KAROS_AIRCRAFT_ID_2
            and plane_b4_kept["speed"] == KAROS_AIRCRAFT_SPEED_2
            and len(skills_b4_kept) == 1
            and skills_b4_kept[0]["skill_id"] == 1001
            and bag_b4_kept.get(KAROS_SKILL_ITEM_HIDE_LV1, 0) == 1
            and wallet_b4_kept["coin"] == wallet_b4_after["coin"]
            and wallet_b4_kept["gold"] == wallet_b4_after["gold"],
            f"stored={stored_b4} info={info_b4_kept} plane={plane_b4_kept} "
            f"skills={skills_b4_kept} bag={bag_b4_kept.get(KAROS_SKILL_ITEM_HIDE_LV1)} "
            f"wallet={wallet_b4_kept}")

        # phase 51b: B4 tail 特殊飞机解锁与展示 (schema v41). 0x3a31 spends a
        # key item from xml/item/megaaircraft updateneed, fills `karos_plane`
        # (limit 1 = 7d rental, limit 0/2 = -1 permanent) and 0x3a06 writes
        # `karos.special_display_type`; 0x3a07/0x3a32 answer and 0x3a33 pushes
        # the manager map. All of it has to come back after a SIGKILL.
        client = login(args.port, account)
        now_tail_p = int(time.time())
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, "B4t persist 7d",
                                     KAROS_KEY_PLANE11_7D, 1))
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, "B4t persist perm",
                                     KAROS_KEY_PLANE9_PERM, 1))
        client.pushes.clear()
        chg7p = Reader(client.call(
            CMD_KAROS_PLANE_CHANGE,
            struct.pack(">Q", KAROS_KEY_PLANE11_7D)).payload).u8()
        chgpermp = Reader(client.call(
            CMD_KAROS_PLANE_CHANGE,
            struct.pack(">Q", KAROS_KEY_PLANE9_PERM)).payload).u8()
        info_unlocked = read_karos_info(Reader(
            client.call(CMD_KAROS_INFO).payload))
        client.call(CMD_VERSION)
        states_unlock = [read_karos_plane_state(Reader(p.payload))
                         for p in client.pushes if p.cmd == SC_KAROS_PLANE_STATE]
        state_unlock = states_unlock[-1] if states_unlock else None
        entries_unlock = dict(state_unlock["entries"]) if state_unlock else {}
        sel9p = Reader(client.call(CMD_KAROS_PLANE_SELECT,
                                   struct.pack(">B", 9)).payload).u8()
        client.pushes.clear()
        client.call(CMD_KAROS_INFO)
        client.call(CMD_VERSION)
        states_sel = [read_karos_plane_state(Reader(p.payload))
                      for p in client.pushes if p.cmd == SC_KAROS_PLANE_STATE]
        state_selp = states_sel[-1] if states_sel else None
        bag_tail_p = dict(bag_items(client))
        client.close()
        exp7p = entries_unlock.get(11, 0)
        con = sqlite3.connect(args.db)
        stored_planes = con.execute(
            "SELECT plane_id, valid_time FROM karos_plane WHERE role_id = ? "
            "ORDER BY plane_id", (b4_role_id,)).fetchall()
        stored_special = con.execute(
            "SELECT special_display_type FROM karos WHERE role_id = ?",
            (b4_role_id,)).fetchone()
        con.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        client.pushes.clear()
        info_tail_kept = read_karos_info(Reader(
            client.call(CMD_KAROS_INFO).payload))
        client.call(CMD_VERSION)
        states_kept = [read_karos_plane_state(Reader(p.payload))
                       for p in client.pushes if p.cmd == SC_KAROS_PLANE_STATE]
        state_kept = states_kept[-1] if states_kept else None
        sel11p = Reader(client.call(CMD_KAROS_PLANE_SELECT,
                                    struct.pack(">B", 11)).payload).u8()
        client.pushes.clear()
        client.call(CMD_KAROS_INFO)
        client.call(CMD_VERSION)
        states_after_sel = [read_karos_plane_state(Reader(p.payload))
                            for p in client.pushes if p.cmd == SC_KAROS_PLANE_STATE]
        state_after_sel = states_after_sel[-1] if states_after_sel else None
        client.close()
        failures += not step(
            "B4 tail 特殊飞机 unlock/display survives a SIGKILL (schema v41)",
            chg7p == KAROS_PLANE_CHANGE_OK
            and chgpermp == KAROS_PLANE_CHANGE_OK
            and state_unlock is not None and state_unlock["special"] == 0
            and entries_unlock.keys() == {9, 11}
            and entries_unlock[9] == KAROS_PLANE_PERMANENT_U32
            and now_tail_p + KAROS_RENTAL_7D - 5 <= exp7p
            <= now_tail_p + KAROS_RENTAL_7D + 5
            and sel9p == KAROS_PLANE_SELECT_OK
            and state_selp is not None and state_selp["special"] == 9
            and bag_tail_p.get(KAROS_KEY_PLANE11_7D, 0) == 0
            and bag_tail_p.get(KAROS_KEY_PLANE9_PERM, 0) == 0
            and stored_planes == [(9, -1), (11, exp7p)]
            and stored_special == (9,)
            and info_tail_kept["plane"] == KAROS_AIRCRAFT_ID_2
            and state_kept is not None and state_kept["special"] == 9
            and dict(state_kept["entries"]) == {
                9: KAROS_PLANE_PERMANENT_U32, 11: exp7p}
            and sel11p == KAROS_PLANE_SELECT_OK
            and state_after_sel is not None
            and state_after_sel["special"] == 11
            and dict(state_after_sel["entries"]) == {
                9: KAROS_PLANE_PERMANENT_U32, 11: exp7p},
            f"chg={chg7p}/{chgpermp} unlock={state_unlock} "
            f"sel9={sel9p} sel={state_selp} exp7={exp7p} "
            f"db_planes={stored_planes} db_special={stored_special} "
            f"kept_info={info_tail_kept} kept={state_kept} "
            f"sel11={sel11p} after_sel={state_after_sel} "
            f"bag={bag_tail_p.get(KAROS_KEY_PLANE11_7D)}:"
            f"{bag_tail_p.get(KAROS_KEY_PLANE9_PERM)}")

        # phase 51c: 飞机装配/改装 (schema v42). 0x5b05 writes plane_equip,
        # 0x5b0d composes five copies into the next-level item for the combine
        # table's gold cost, and 0x5b0c rebuilds the four slots per template.
        # Both the equipped row and the composed bag/gold change must survive a
        # SIGKILL.
        client = login(args.port, account)
        wallet_plane_p_before = role_snapshot(client)
        bag_plane_p_before = dict(bag_items(client))
        mail_draw(client, mail_grant(client, MAIL_BOX, MAIL_TID, "plane persist",
                                     PLANE_ITEM_A, 10))
        comp_plane_p = Reader(client.call(
            CMD_PLANE_EQUIP_COMPOSE,
            struct.pack(">BQ", 0, PLANE_ITEM_A)).payload).u8()
        eq_plane_p = Reader(client.call(
            CMD_PLANE_EQUIP,
            struct.pack(">HHQH", 6, 2, PLANE_ITEM_A, 0)).payload).u8()
        info_plane_p = read_plane_equip_info(
            Reader(client.call(CMD_PLANE_EQUIP_INFO).payload))
        bag_plane_p = dict(bag_items(client))
        wallet_plane_p = role_snapshot(client)
        client.close()
        con = sqlite3.connect(args.db)
        stored_equip = con.execute(
            "SELECT plane_id, slot, item_id FROM plane_equip WHERE role_id = ? "
            "ORDER BY plane_id, slot", (b4_role_id,)).fetchall()
        stored_comp_item = con.execute(
            "SELECT count FROM item WHERE role_id = ? AND item_id = ?",
            (b4_role_id, PLANE_TARGET_A)).fetchone()
        con.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        info_plane_p_kept = read_plane_equip_info(
            Reader(client.call(CMD_PLANE_EQUIP_INFO).payload))
        bag_plane_p_kept = dict(bag_items(client))
        wallet_plane_p_kept = role_snapshot(client)
        client.close()
        failures += not step(
            "B4 tail 2 plane equip/compose survives a SIGKILL (schema v42)",
            comp_plane_p == PLANE_EQUIP_OK and eq_plane_p == PLANE_EQUIP_OK
            and info_plane_p.get(6, [])[1] == (2, 1, PLANE_ITEM_A)
            and stored_equip == [(6, 2, PLANE_ITEM_A)]
            and stored_comp_item == (1,)
            and bag_plane_p.get(PLANE_ITEM_A, 0) == 5
            and bag_plane_p.get(PLANE_TARGET_A, 0) == 1
            and wallet_plane_p["coin"]
            == wallet_plane_p_before["coin"] - PLANE_COMBINE_COST
            and info_plane_p_kept.get(6, [])[1] == (2, 1, PLANE_ITEM_A)
            and bag_plane_p_kept.get(PLANE_ITEM_A, 0) == 5
            and bag_plane_p_kept.get(PLANE_TARGET_A, 0) == 1
            and wallet_plane_p_kept["coin"] == wallet_plane_p["coin"],
            f"comp={comp_plane_p} eq={eq_plane_p} db={stored_equip}/"
            f"{stored_comp_item} bag_after={bag_plane_p.get(PLANE_ITEM_A)}:"
            f"{bag_plane_p.get(PLANE_TARGET_A)} "
            f"coin={wallet_plane_p_before['coin']}->{wallet_plane_p['coin']} "
            f"kept={info_plane_p_kept.get(6, [])} "
            f"bag_kept={bag_plane_p_kept.get(PLANE_ITEM_A)}:"
            f"{bag_plane_p_kept.get(PLANE_TARGET_A)} "
            f"coin_kept={wallet_plane_p_kept['coin']}")

        # phase 51d: 飞机技能冷却 (schema v43). 0x3a08 writes plane_skill_cd;
        # a second request is refused with status 4, the stored unix second comes
        # back from sc_carlos_self 0x39e5 after SIGKILL, and the cooldown still
        # refuses the slot after reconnect.
        client = login(args.port, account)
        now_cd_p = int(time.time())
        use_cd_p = Reader(client.call(
            CMD_KAROS_USE_PLANE_SKILL,
            struct.pack(">BII", 1, 0, 0)).payload)
        use_cd_status = use_cd_p.u8()
        use_cd_pos = use_cd_time = 0
        if use_cd_status == KAROS_SKILL_OK:
            use_cd_pos, use_cd_time = use_cd_p.u8(), use_cd_p.u32()
        again_cd_p = Reader(client.call(
            CMD_KAROS_USE_PLANE_SKILL,
            struct.pack(">BII", 1, 0, 0)).payload).u8()
        self_cd_p = Reader(client.call(CMD_KAROS_SELF).payload)
        plane_cd_p, skills_cd_p = read_karos_self(self_cd_p)
        client.close()
        con = sqlite3.connect(args.db)
        stored_cd = con.execute(
            "SELECT skill_id, use_time FROM plane_skill_cd WHERE role_id = ? "
            "ORDER BY skill_id", (b4_role_id,)).fetchall()
        con.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        self_cd_kept_r = Reader(client.call(CMD_KAROS_SELF).payload)
        plane_cd_kept, skills_cd_kept = read_karos_self(self_cd_kept_r)
        again_cd_kept = Reader(client.call(
            CMD_KAROS_USE_PLANE_SKILL,
            struct.pack(">BII", 1, 0, 0)).payload).u8()
        client.close()
        failures += not step(
            "B4 0x3a08 plane skill cooldown persists across SIGKILL (schema v43)",
            use_cd_status == KAROS_SKILL_OK and use_cd_pos == 1
            and now_cd_p < use_cd_time <= now_cd_p + 260
            and again_cd_p == KAROS_SKILL_COOLDOWN
            and self_cd_p.pos == len(self_cd_p.data)
            and len(skills_cd_p) >= 1
            and skills_cd_p[0]["use_time"] == use_cd_time
            and stored_cd == [(skills_cd_p[0]["skill_id"], use_cd_time)]
            and self_cd_kept_r.pos == len(self_cd_kept_r.data)
            and len(skills_cd_kept) == len(skills_cd_p)
            and skills_cd_kept[0]["skill_id"] == skills_cd_p[0]["skill_id"]
            and skills_cd_kept[0]["use_time"] == use_cd_time
            and again_cd_kept == KAROS_SKILL_COOLDOWN,
            f"use={use_cd_status}/{use_cd_pos}/{use_cd_time} now={now_cd_p} "
            f"again={again_cd_p} skills={skills_cd_p} stored={stored_cd} "
            f"kept={skills_cd_kept} again_kept={again_cd_kept}")

        # phase 52: B5 等级上限 +300 的真实数值路径. Role::AddExp has to stop at
        # 300 for rank 0, resume leveling past 300 after 转生, and stop at the
        # client's 600-row exp table ceiling; every transition goes through a
        # real cs_battle_dungeon_raids exp reward and must survive SIGKILL.
        server.stop()
        con = sqlite3.connect(args.db)
        role_id = con.execute("SELECT id FROM role WHERE name = ?",
                              (account,)).fetchone()[0]
        for dungeon_id in (DUNGEON_1, DUNGEON_2):
            con.execute("INSERT OR REPLACE INTO dungeon_clear"
                        "(role_id, dungeon_id, stars, best_rounds) VALUES (?, ?, 3, 1)",
                        (role_id, dungeon_id))
        con.execute("DELETE FROM dungeon_attempt WHERE role_id = ?", (role_id,))
        con.execute("UPDATE role SET level = 299, exp = ?, role_rank = 0, energy = 120 "
                    "WHERE id = ?", (exp_to_next(299) - 1, role_id))
        con.commit()
        con.close()
        server.start()

        client = login(args.port, account)
        hit_base = Reader(client.call(CMD_BATTLE_DUNGEON_RAIDS,
                                      struct.pack(">H", DUNGEON_1)).payload).u8()
        base_snap = role_snapshot(client)
        capped = Reader(client.call(CMD_BATTLE_DUNGEON_RAIDS,
                                    struct.pack(">H", DUNGEON_1)).payload).u8()
        base_capped_snap = role_snapshot(client)
        client.close()
        failures += not step(
            "a rank-0 role levels to 300 through a real sweep and stops there",
            hit_base == 1 and base_snap["level"] == 300
            and capped == 1 and base_capped_snap["level"] == 300
            and base_capped_snap["exp"] > base_snap["exp"],
            f"status={hit_base}/{capped} level={base_snap['level']}/"
            f"{base_capped_snap['level']} exp={base_snap['exp']}/"
            f"{base_capped_snap['exp']}")

        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("DELETE FROM dungeon_attempt WHERE role_id = ?", (role_id,))
        con.execute("UPDATE role SET level = 599, exp = ?, role_rank = 1, energy = 120 "
                    "WHERE id = ?", (exp_to_next(599) - 1, role_id))
        con.commit()
        con.close()
        server.start()

        client = login(args.port, account)
        ok599 = Reader(client.call(CMD_BATTLE_DUNGEON_RAIDS,
                                   struct.pack(">H", DUNGEON_1)).payload).u8()
        snap_600 = role_snapshot(client)
        ok600 = Reader(client.call(CMD_BATTLE_DUNGEON_RAIDS,
                                   struct.pack(">H", DUNGEON_1)).payload).u8()
        snap_cap = role_snapshot(client)
        client.close()
        failures += not step(
            "after 转生 the role levels past 300 to 600 and stops at the table ceiling",
            ok599 == 1 and snap_600["level"] == 600
            and ok600 == 1 and snap_cap["level"] == 600
            and snap_cap["exp"] > snap_600["exp"],
            f"status={ok599}/{ok600} level={snap_600['level']}/"
            f"{snap_cap['level']} exp={snap_600['exp']}/{snap_cap['exp']}")

        con = sqlite3.connect(args.db)
        stored_cap = con.execute(
            "SELECT role_rank, level, exp FROM role WHERE id = ?",
            (role_id,)).fetchone()
        con.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        kept_cap_snap = role_snapshot(client)
        kept_v = Reader(client.call(CMD_VERSION).payload)
        kept_v.u8()
        kept_cap = kept_v.u16()
        client.close()
        failures += not step(
            "the level-600 cap state survives a SIGKILL with cs_version 600",
            stored_cap == (1, 600, snap_cap["exp"])
            and kept_cap_snap["level"] == 600
            and kept_cap_snap["exp"] == snap_cap["exp"]
            and kept_cap_snap["role_rank"] == 1 and kept_cap == 600,
            f"db={stored_cap} wire=({kept_cap_snap['role_rank']},"
            f"{kept_cap_snap['level']},{kept_cap_snap['exp']}) cap={kept_cap}")

        # phase 53: 成长主线任务 (M16 slice 6, schema v44). 0x4013 pays the first
        # finished xml/maintasks rows into coin and item stacks and writes one
        # maintask_claim row per paid id; the claim rows and the next current
        # row (1004 at 1/2 because the MVP fields one spirit) survive SIGKILL.
        client = login(args.port, account)
        snap_mt_before = role_snapshot(client)
        bag_mt_before = dict(bag_items(client))
        info_mt = Reader(client.call(CMD_MAINTASK_INFO).payload)
        mt0 = (info_mt.u32(), info_mt.u64(), info_mt.u8())
        paid_mt = []
        for want_id in (1001, 1002, 1003):
            reply_mt = Reader(client.call(
                CMD_MAINTASK_DRAW, struct.pack(">I", want_id)).payload)
            status_mt = reply_mt.u8()
            reward_n = reply_mt.u16() if status_mt == 1 else 0
            paid_mt.append((want_id, status_mt, reward_n))
            if status_mt == 1:
                for _ in range(reward_n):
                    reply_mt.u8()
                    reply_mt.u32()
                client.read_push(SC_MAINTASK_INFO, timeout=1.0)
        info_mt_after = Reader(client.call(CMD_MAINTASK_INFO).payload)
        mt_after = (info_mt_after.u32(), info_mt_after.u64(), info_mt_after.u8())
        bag_mt_after = dict(bag_items(client))
        snap_mt_after = role_snapshot(client)
        client.close()
        con = sqlite3.connect(args.db)
        stored_claims = [row[0] for row in con.execute(
            "SELECT task_id FROM maintask_claim WHERE role_id = ? ORDER BY task_id",
            (role_id,))]
        con.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        info_mt_kept = Reader(client.call(CMD_MAINTASK_INFO).payload)
        mt_kept = (info_mt_kept.u32(), info_mt_kept.u64(), info_mt_kept.u8())
        again_mt_kept = Reader(client.call(
            CMD_MAINTASK_DRAW, struct.pack(">I", 1001)).payload).u8()
        bag_mt_kept = dict(bag_items(client))
        snap_mt_kept = role_snapshot(client)
        client.close()
        failures += not step(
            "M16 slice 6 0x4013 成长主线任务 claims survive SIGKILL (schema v44)",
            mt0 == (1001, 1, 1)
            and paid_mt == [(1001, 1, 3), (1002, 1, 3), (1003, 1, 3)]
            and mt_after == (1004, 1, 0)
            and stored_claims == [1001, 1002, 1003]
            and snap_mt_after["coin"] == snap_mt_before["coin"] + 5500000
            and bag_mt_after.get(20072, 0) == bag_mt_before.get(20072, 0) + 1650
            and bag_mt_after.get(20073, 0) == bag_mt_before.get(20073, 0) + 1650
            and mt_kept == (1004, 1, 0)
            and again_mt_kept == 3
            and bag_mt_kept.get(20072) == bag_mt_after.get(20072)
            and bag_mt_kept.get(20073) == bag_mt_after.get(20073)
            and snap_mt_kept["coin"] == snap_mt_after["coin"],
            f"t0={mt0} paid={paid_mt} after={mt_after} stored={stored_claims} "
            f"coin={snap_mt_before['coin']}->{snap_mt_after['coin']} "
            f"bag72={bag_mt_before.get(20072)}->{bag_mt_after.get(20072)} "
            f"kept={mt_kept} again={again_mt_kept} "
            f"coin_kept={snap_mt_kept['coin']} "
            f"bag_kept={bag_mt_kept.get(20072)}/{bag_mt_kept.get(20073)}")

        # phase 54: 旧版扭蛋 4 命令 (M27 legacy, schema 不变). role_daily keys
        # 17..25 hold the per-slot offer counters; view/refresh/get/free_get must
        # agree on the deterministic offer and survive SIGKILL.
        client = login(args.port, account)
        legacy_ball_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "legacy balls",
                                      BOX_ITEM_SPIRIT, 2)
        mail_draw(client, legacy_ball_mail)
        legacy_view0_status, legacy_view0 = box_shop_view(client, BOX_SPIRIT, 0)
        legacy_refresh_status, legacy_refresh, legacy_refresh_time = box_shop_refresh(
            client, BOX_SPIRIT, 0)
        legacy_view1_status, legacy_view1 = box_shop_view(client, BOX_SPIRIT, 0)
        bag_before_get = dict(bag_items(client))
        client.pushes.clear()
        legacy_get_status = box_shop_get(client, BOX_SPIRIT, 0)
        legacy_get_gers = ger_adds(client)
        bag_after_get = dict(bag_items(client))
        legacy_view2_status, legacy_view2 = box_shop_view(client, BOX_SPIRIT, 0)
        legacy_free_preview_status, legacy_free_preview = box_shop_view(
            client, BOX_SPIRIT_EQUIP, 1)
        bag_before_free = dict(bag_items(client))
        client.pushes.clear()
        legacy_free_status = box_free_get(client, 2)
        legacy_free_pushes = item_pushes(client)
        bag_after_free = dict(bag_items(client))
        legacy_free_again = box_free_get(client, 2)
        free_info_after = box_free_info(client)
        gers_after_legacy = login_summary(client, account)["gers"]
        client.close()
        today = int(time.strftime("%Y%m%d"))
        con = sqlite3.connect(args.db)
        daily_rows = dict(con.execute(
            "SELECT key, value FROM role_daily WHERE role_id = ? AND day = ?",
            (role_id, today)).fetchall())
        con.close()
        failures += not step(
            "M27 legacy box view/refresh/get/free_get agree on offers and write "
            "role_daily keys 17/21/11 (schema v47)",
            legacy_view0_status == 1 and legacy_view0
            and legacy_refresh_status == 1 and legacy_view1_status == 1
            and legacy_view1 == legacy_refresh
            and abs(legacy_refresh_time - local_day_end()) <= 2
            and legacy_get_status == 1
            and [g["type_id"] for g in legacy_get_gers]
            == [row[1] for row in legacy_view1]
            and bag_after_get.get(BOX_ITEM_SPIRIT, 0)
            == bag_before_get.get(BOX_ITEM_SPIRIT, 0) - 1
            and legacy_view2_status == 1
            and legacy_free_preview_status == 1 and len(legacy_free_preview) == 1
            and legacy_free_status == 1
            and bag_after_free.get(legacy_free_preview[0][1], 0)
            == bag_before_free.get(legacy_free_preview[0][1], 0) + 1
            and any(item_id == legacy_free_preview[0][1]
                    for _, _, item_id, _ in legacy_free_pushes)
            and legacy_free_again == 2 and free_info_after[3] == 1
            and daily_rows.get(17) == 2 and daily_rows.get(21) == 1
            and daily_rows.get(11) == 1,
            f"view0={legacy_view0_status}/{legacy_view0} "
            f"refresh={legacy_refresh_status}/{legacy_refresh}/{legacy_refresh_time} "
            f"view1={legacy_view1_status}/{legacy_view1} "
            f"get={legacy_get_status}/{[g['type_id'] for g in legacy_get_gers]} "
            f"balls={bag_before_get.get(BOX_ITEM_SPIRIT, 0)}->"
            f"{bag_after_get.get(BOX_ITEM_SPIRIT, 0)} view2={legacy_view2_status} "
            f"free_preview={legacy_free_preview_status}/{legacy_free_preview} "
            f"free={legacy_free_status} again={legacy_free_again} "
            f"bag_free={bag_before_free.get(legacy_free_preview[0][1] if legacy_free_preview else 0, 0)}"
            f"->{bag_after_free.get(legacy_free_preview[0][1] if legacy_free_preview else 0, 0)} "
            f"pushes={legacy_free_pushes} daily={{17:{daily_rows.get(17)},"
            f"21:{daily_rows.get(21)},11:{daily_rows.get(11)}}}")
        server.kill()
        server.start()
        client = login(args.port, account)
        legacy_view2_kept_status, legacy_view2_kept = box_shop_view(
            client, BOX_SPIRIT, 0)
        legacy_free_kept = box_free_get(client, 2)
        bag_kept_legacy = dict(bag_items(client))
        gers_kept_legacy = login_summary(client, account)["gers"]
        client.close()
        con = sqlite3.connect(args.db)
        version_legacy = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "M27 legacy box offer counter, bag and gers survive a SIGKILL "
            "(schema v47)",
            legacy_view2_kept_status == 1 and legacy_view2_kept == legacy_view2
            and legacy_free_kept == 2
            and bag_kept_legacy.get(BOX_ITEM_SPIRIT, 0)
            == bag_after_get.get(BOX_ITEM_SPIRIT, 0)
            and bag_kept_legacy.get(legacy_free_preview[0][1], 0)
            == bag_after_free.get(legacy_free_preview[0][1], 0)
            and gers_kept_legacy == gers_after_legacy
            and version_legacy == SCHEMA_VERSION,
            f"view2={legacy_view2_kept_status}/{legacy_view2_kept} "
            f"expect={legacy_view2} free_again={legacy_free_kept} "
            f"balls={bag_kept_legacy.get(BOX_ITEM_SPIRIT, 0)}/"
            f"{bag_after_get.get(BOX_ITEM_SPIRIT, 0)} "
            f"free_item={bag_kept_legacy.get(legacy_free_preview[0][1], 0) if legacy_free_preview else 0}/"
            f"{bag_after_free.get(legacy_free_preview[0][1], 0) if legacy_free_preview else 0} "
            f"gers={gers_kept_legacy}/{gers_after_legacy} version={version_legacy}")

        # phase 55: 新签到 slice 4 (schema v47). 0x4212 pool draw pays one
        # xml/sign_lottery row and spends today's single draw, 0x4214 slot
        # machine and 0x4216 chip exchange move the chip wallet; the
        # dsign_lottery row, bag and wallet survive a SIGKILL.
        client = login(args.port, account)
        lottery = sign_lottery()
        lottery_mail = mail_grant(client, MAIL_BOX, MAIL_TID, "lottery seed",
                                  20008, 100)
        mail_draw(client, lottery_mail)
        lottery_info0 = dsign_info(client)
        lottery_snap0 = role_snapshot(client)
        lottery_bag0 = dict(bag_items(client))
        client.pushes.clear()
        lottery_draw = dsign_draw(client)
        lottery_draw_pushes = list(client.pushes)
        lottery_info1 = dsign_info(client)
        lottery_snap1 = role_snapshot(client)
        lottery_bag1 = dict(bag_items(client))
        level1 = lottery["levels"].get(1, [])
        lottery_pick = (level1[lottery_draw["reward_index"] - 1]
                        if lottery_draw["status"] == 1
                        and 1 <= lottery_draw.get("reward_index", 0) <= len(level1)
                        else None)
        lottery_wire = (sign_lottery_wire_row(*lottery_pick)
                        if lottery_pick else None)
        lottery_bag_ok = False
        if lottery_pick is not None:
            item_id, count = lottery_pick
            if item_id == 20007:
                lottery_bag_ok = lottery_snap1["coin"] == lottery_snap0["coin"] + count
            elif item_id == 20006:
                lottery_bag_ok = lottery_snap1["badge"] == lottery_snap0["badge"] + count
            elif item_id == 20008:
                lottery_bag_ok = lottery_snap1["gold"] == lottery_snap0["gold"] + count
            else:
                lottery_bag_ok = (lottery_bag1.get(item_id, 0)
                                  == lottery_bag0.get(item_id, 0) + count)
        today = int(time.strftime("%Y%m%d"))
        con = sqlite3.connect(args.db)
        lottery_row1 = con.execute(
            "SELECT chips,pool_lv,pool_draws,draw_day,pool_left "
            "FROM dsign_lottery WHERE role_id = ?", (role_id,)).fetchone()
        con.close()
        failures += not step(
            "M15 slice 4 0x4212 pays one xml/sign_lottery row and writes "
            "dsign_lottery after the daily pool draw (schema v47)",
            lottery_info0["left_draw"] == 1 and lottery_info0["pool_lv"] == 1
            and lottery_info0["pool_lv_up_left"] == 3
            and lottery_info0["chips"] == 0
            and lottery_draw["status"] == 1 and lottery_draw["trailing"] == 0
            and lottery_draw["pool_lv"] == 1
            and lottery_draw["rewards"] == [lottery_wire]
            and lottery_draw["left_draw"] == 0
            and lottery_draw["pool_lv_up_left"] == 2
            and lottery_bag_ok
            and lottery_info1["left_draw"] == 0
            and lottery_info1["pool_lv"] == 1
            and lottery_info1["pool_lv_up_left"] == 2
            and lottery_row1 == (0, 1, 1, today, 0),
            f"info0={ {k: lottery_info0[k] for k in ('left_draw','pool_lv','pool_lv_up_left','chips')} } "
            f"draw={lottery_draw} pick={lottery_pick} bag_ok={lottery_bag_ok} "
            f"info1={ {k: lottery_info1[k] for k in ('left_draw','pool_lv','pool_lv_up_left','chips')} } "
            f"row={lottery_row1} today={today} "
            f"pushes={[hex(p.cmd) for p in lottery_draw_pushes]}")
        client.pushes.clear()
        lottery_buy = dsign_convert(client, 1, 100)
        lottery_info2 = dsign_info(client)
        lottery_snap2 = role_snapshot(client)
        failures += not step(
            "M15 slice 4 0x4216 type 1 turns 100 diamonds into 10 chips",
            lottery_buy["status"] == 1 and lottery_buy["trailing"] == 0
            and lottery_buy["chip_delta"] == math.floor(100 * lottery["dtoc"])
            and lottery_buy["reserved"] == 1
            and lottery_buy["diamond_delta"] == 0
            and lottery_info2["chips"] == lottery_buy["chip_delta"]
            and lottery_snap2["gold"] == lottery_snap1["gold"] - 100,
            f"buy={lottery_buy} chips={lottery_info2['chips']} "
            f"diamond={lottery_snap1['gold']}->{lottery_snap2['gold']}")
        lottery_slot = dsign_laohuji(client, 5)
        lottery_info3 = dsign_info(client)
        lottery_reels = lottery_slot["reels"]
        lottery_want_payout = (
            5 * lottery_reels[0]
            if len(lottery_reels) == 3 and len(set(lottery_reels)) == 1 else 0)
        lottery_want_ratio = (lottery_want_payout * 100 // 5
                              if lottery_want_payout else 0)
        failures += not step(
            "M15 slice 4 0x4214 slot machine applies ChipNum - bet + payout",
            lottery_slot["status"] == 1 and lottery_slot["trailing"] == 0
            and len(lottery_reels) == 3
            and all(1 <= value <= 7 for value in lottery_reels)
            and lottery_slot["payout"] == lottery_want_payout
            and lottery_slot["ratio"] == lottery_want_ratio
            and lottery_info3["chips"]
            == lottery_info2["chips"] - 5 + lottery_want_payout,
            f"slot={lottery_slot} chips={lottery_info2['chips']}->"
            f"{lottery_info3['chips']}")
        lottery_sell = dsign_convert(client, 2, 2)
        lottery_info4 = dsign_info(client)
        lottery_snap4 = role_snapshot(client)
        lottery_bag4 = dict(bag_items(client))
        failures += not step(
            "M15 slice 4 0x4216 type 2 turns 2 chips into 18 diamonds",
            lottery_sell["status"] == 1 and lottery_sell["trailing"] == 0
            and lottery_sell["chip_delta"] == -2
            and lottery_sell["reserved"] == 2
            and lottery_sell["diamond_delta"]
            == math.floor(2 * lottery["ctod"])
            and lottery_snap4["gold"]
            == lottery_snap2["gold"] + lottery_sell["diamond_delta"]
            and lottery_info4["chips"] == lottery_info3["chips"] - 2,
            f"sell={lottery_sell} diamond={lottery_snap2['gold']}->"
            f"{lottery_snap4['gold']} chips={lottery_info3['chips']}->"
            f"{lottery_info4['chips']}")
        server.kill()
        server.start()
        client = login(args.port, account)
        lottery_info_kept = dsign_info(client)
        lottery_draw_kept = dsign_draw(client)
        lottery_snap_kept = role_snapshot(client)
        lottery_bag_kept = dict(bag_items(client))
        client.close()
        con = sqlite3.connect(args.db)
        lottery_row2 = con.execute(
            "SELECT chips,pool_lv,pool_draws,draw_day,pool_left "
            "FROM dsign_lottery WHERE role_id = ?", (role_id,)).fetchone()
        lottery_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "M15 slice 4 dsign_lottery, chips and wallet survive a SIGKILL "
            "(schema v47)",
            lottery_info_kept["left_draw"] == 0
            and lottery_info_kept["pool_lv"] == 1
            and lottery_info_kept["pool_lv_up_left"] == 2
            and lottery_info_kept["chips"] == lottery_info4["chips"]
            and lottery_draw_kept["status"] == 2
            and lottery_draw_kept["trailing"] == 0
            and lottery_row2 == (lottery_info4["chips"], 1, 1, today, 0)
            and lottery_snap_kept["gold"] == lottery_snap4["gold"]
            and lottery_bag_kept == lottery_bag4
            and lottery_version == SCHEMA_VERSION,
            f"kept={ {k: lottery_info_kept[k] for k in ('left_draw','pool_lv','pool_lv_up_left','chips')} } "
            f"draw={lottery_draw_kept} row={lottery_row2} "
            f"want={ (lottery_info4['chips'], 1, 1, today, 0) } "
            f"diamond={lottery_snap_kept['gold']}/{lottery_snap4['gold']} "
            f"version={lottery_version}")

        # phase 56: 传奇扭蛋 (M27 slice 8, schema v46). Seed the new
        # role.ticket column while the server is stopped, then verify the price
        # frame, both draw modes, the spirit rows / 0x27b3 push, refusals and
        # SIGKILL persistence.
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET ticket = ? WHERE id = ?",
                    (TICKET_COST_ONE + TICKET_COST_TEN, role_id))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        con = sqlite3.connect(args.db)
        ticket_ger_before = con.execute(
            "SELECT COUNT(*) FROM ger WHERE role_id = ?", (role_id,)).fetchone()[0]
        ticket_seeded = con.execute(
            "SELECT ticket FROM role WHERE id = ?", (role_id,)).fetchone()[0]
        con.close()
        ticket_snap_seeded = role_snapshot(client)
        ticket_prices = box_ticket_info(client)
        client.pushes.clear()
        ticket_bad = box_ticket_shop(client, 9)
        ticket_bad_pushes = list(client.pushes)
        client.pushes.clear()
        ticket_one = box_ticket_shop(client, 1)
        ticket_one_push = next(
            (p for p in client.pushes if p.cmd == SC_ROLE_UPDATE_TICKET), None)
        ticket_one_ticket = (Reader(ticket_one_push.payload).u32()
                             if ticket_one_push is not None else None)
        client.pushes.clear()
        ticket_ten = box_ticket_shop(client, 2)
        ticket_ten_push = next(
            (p for p in client.pushes if p.cmd == SC_ROLE_UPDATE_TICKET), None)
        ticket_ten_ticket = (Reader(ticket_ten_push.payload).u32()
                             if ticket_ten_push is not None else None)
        client.pushes.clear()
        ticket_empty = box_ticket_shop(client, 1)
        ticket_empty_pushes = list(client.pushes)
        ticket_snap_spent = role_snapshot(client)
        con = sqlite3.connect(args.db)
        ticket_ger_after = con.execute(
            "SELECT COUNT(*) FROM ger WHERE role_id = ?", (role_id,)).fetchone()[0]
        ticket_latest = [row[0] for row in con.execute(
            "SELECT type_id FROM ger WHERE role_id = ? ORDER BY id DESC LIMIT 11",
            (role_id,)).fetchall()][::-1]
        ticket_stored = con.execute(
            "SELECT ticket FROM role WHERE id = ?", (role_id,)).fetchone()[0]
        ticket_columns = {row[1] for row in con.execute("PRAGMA table_info(role)")}
        con.close()
        meta_general = box_general_meta()
        one_rows = ticket_one[1]
        ten_rows = ticket_ten[1]
        want_types = [row[1] for row in one_rows + ten_rows]
        failures += not step(
            "M27 slice 8 0x2f00/0x2efe: 传奇扭蛋 charges 280/2800 点券, grants "
            "spirits and pushes 0x27b3 (schema v47)",
            ticket_seeded == TICKET_COST_ONE + TICKET_COST_TEN
            and ticket_snap_seeded["ticket"] == ticket_seeded
            and ticket_prices == (TICKET_COST_ONE, TICKET_COST_TEN)
            and ticket_bad == (2, []) and ticket_bad_pushes == []
            and ticket_one[0] == 1 and len(one_rows) == 1
            and all(row[0] == 7 and row[2] == 1
                    and row[1] in meta_general for row in one_rows)
            and ticket_one_ticket == TICKET_COST_ONE + TICKET_COST_TEN - TICKET_COST_ONE
            and ticket_ten[0] == 1 and len(ten_rows) == 10
            and all(row[0] == 7 and row[2] == 1
                    and row[1] in meta_general for row in ten_rows)
            and ticket_ten_ticket == 0
            and ticket_empty == (2, []) and ticket_empty_pushes == []
            and ticket_snap_spent["ticket"] == 0
            and ticket_ger_after == ticket_ger_before + 11
            and ticket_latest == want_types
            and ticket_stored == 0
            and "ticket" in ticket_columns,
            f"seeded={ticket_seeded}/{ticket_snap_seeded.get('ticket')} "
            f"prices={ticket_prices} bad={ticket_bad}/{ticket_bad_pushes} "
            f"one={ticket_one}/{ticket_one_ticket} ten_count={len(ten_rows)}/"
            f"ten_push={ticket_ten_ticket} empty={ticket_empty}/{ticket_empty_pushes} "
            f"ticket={ticket_snap_spent.get('ticket')} stored={ticket_stored} "
            f"gers={ticket_ger_before}->{ticket_ger_after} "
            f"latest={ticket_latest} want={want_types}")
        server.kill()
        server.start()
        client = login(args.port, account)
        ticket_snap_kept = role_snapshot(client)
        ticket_prices_kept = box_ticket_info(client)
        client.pushes.clear()
        ticket_kept_denied = box_ticket_shop(client, 1)
        ticket_kept_pushes = list(client.pushes)
        client.close()
        con = sqlite3.connect(args.db)
        ticket_kept_gers = con.execute(
            "SELECT COUNT(*) FROM ger WHERE role_id = ?", (role_id,)).fetchone()[0]
        ticket_kept_ticket = con.execute(
            "SELECT ticket FROM role WHERE id = ?", (role_id,)).fetchone()[0]
        ticket_kept_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "M27 slice 8 ticket wallet, spirits and price frame survive a SIGKILL "
            "(schema v47)",
            ticket_snap_kept["ticket"] == 0
            and ticket_prices_kept == (TICKET_COST_ONE, TICKET_COST_TEN)
            and ticket_kept_denied == (2, []) and ticket_kept_pushes == []
            and ticket_kept_gers == ticket_ger_after
            and ticket_kept_ticket == 0
            and ticket_kept_version == SCHEMA_VERSION,
            f"ticket={ticket_snap_kept.get('ticket')} prices={ticket_prices_kept} "
            f"denied={ticket_kept_denied}/{ticket_kept_pushes} "
            f"gers={ticket_kept_gers}/{ticket_ger_after} "
            f"stored={ticket_kept_ticket} version={ticket_kept_version}")

        # phase 57: 旧签到 (113, PM_DailyRewardDataManager, schema v47).
        # A fresh role signs day 1 through cs_sign_reward (0x50e0 type 1); the
        # cumulative box needs five signed days, so the stored counter is seeded
        # to 5 between two runs before cs_sign_reward type 2 claims threshold 5.
        client = login(args.port, account)
        legacy_info0 = legacy_sign_info(client)
        legacy_snap0 = role_snapshot(client)
        legacy_bag0 = dict(bag_items(client))
        client.pushes.clear()
        legacy_day1 = legacy_sign(client, 1, 1)
        legacy_snap1 = role_snapshot(client)
        legacy_bag1 = dict(bag_items(client))
        legacy_info1 = legacy_sign_info(client)
        legacy_repeat = legacy_sign(client, 1, 1)
        legacy_sum_early = legacy_sign(client, 2, 5)
        today = int(time.strftime("%Y%m%d"))
        month_key = int(time.strftime("%Y%m"))
        con = sqlite3.connect(args.db)
        legacy_row1 = con.execute(
            "SELECT month,signed_days,last_day FROM legacy_sign WHERE role_id = ?",
            (role_id,)).fetchone()
        legacy_sum_rows1 = con.execute(
            "SELECT COUNT(*) FROM legacy_sign_sum WHERE role_id = ?",
            (role_id,)).fetchone()[0]
        con.close()
        month_days = len(legacy_info0.get("month", []))
        legacy_day1_ok = (legacy_day1["status"] == 1
                          and legacy_day1["type"] == 1
                          and legacy_day1["sign"] == 1
                          and [(k, v) for k, v, _ in legacy_day1["rewards"]]
                          == sign_day_rewards(1)
                          and legacy_day1["consumed"])
        legacy_coin_delta = sum(value for kind, value, _ in legacy_day1["rewards"]
                                if kind == 1)
        failures += not step(
            "旧签到 0x50dd/0x50e0 day 1 pays xml/sign day 1, writes legacy_sign "
            "and refuses a repeat or an unearned cumulative box (schema v47)",
            legacy_info0["status"] == 1
            and 28 <= month_days <= 31
            and [row["sign"] for row in legacy_info0["month"]]
            == list(range(1, month_days + 1))
            and [row["sign"] for row in legacy_info0["sums"]]
            == list(range(5, month_days + 1, 5))
            and legacy_info0["signed"] == 0 and legacy_info0["today"] == 0
            and legacy_day1_ok
            and legacy_snap1["coin"] == legacy_snap0["coin"] + legacy_coin_delta
            and legacy_info1["signed"] == 1 and legacy_info1["today"] == 1
            and legacy_info1["month"][0]["is_get"] == 1
            and legacy_repeat["status"] == 2 and legacy_repeat["type"] == 1
            and legacy_repeat["sign"] == 1
            and legacy_sum_early["status"] == 2
            and legacy_sum_early["type"] == 2
            and legacy_sum_early["sign"] == 5
            and legacy_row1 == (month_key, 1, today)
            and legacy_sum_rows1 == 0,
            f"days={month_days} info0=({legacy_info0.get('status')},"
            f"{legacy_info0.get('signed')},{legacy_info0.get('today')}) "
            f"day1={legacy_day1}/{legacy_day1_ok} repeat={legacy_repeat} "
            f"sum_early={legacy_sum_early} row1={legacy_row1} "
            f"want={(month_key, 1, today)} sum_rows={legacy_sum_rows1} "
            f"coin={legacy_snap0['coin']}->{legacy_snap1['coin']} "
            f"d={legacy_coin_delta}")
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE legacy_sign SET signed_days = 5 WHERE role_id = ?",
                    (role_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        legacy_info2 = legacy_sign_info(client)
        legacy_snap2 = role_snapshot(client)
        client.pushes.clear()
        legacy_sum5 = legacy_sign(client, 2, 5)
        legacy_snap3 = role_snapshot(client)
        legacy_info3 = legacy_sign_info(client)
        legacy_sum5_again = legacy_sign(client, 2, 5)
        con = sqlite3.connect(args.db)
        legacy_row3 = con.execute(
            "SELECT month,signed_days,last_day FROM legacy_sign WHERE role_id = ?",
            (role_id,)).fetchone()
        legacy_sums3 = [row[0] for row in con.execute(
            "SELECT threshold FROM legacy_sign_sum WHERE role_id = ? ORDER BY threshold",
            (role_id,)).fetchall()]
        legacy_version3 = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "旧签到 0x50e0 type 2 claims cumulative box 5 after signed_days=5 "
            "(schema v47)",
            legacy_info2["signed"] == 5 and legacy_info2["today"] == 1
            and all(row["is_get"] == 1 for row in legacy_info2["month"][:5])
            and all(row["is_get"] == 0 for row in legacy_info2["month"][5:])
            and all(row["is_get"] == 0 for row in legacy_info2["sums"])
            and legacy_sum5["status"] == 1 and legacy_sum5["type"] == 2
            and legacy_sum5["sign"] == 5
            and [(k, v) for k, v, _ in legacy_sum5["rewards"]]
            == sign_day_rewards(5)
            and legacy_snap3["badge"] == legacy_snap2["badge"] + sum(
                value for kind, value, _ in legacy_sum5["rewards"] if kind == 3)
            and legacy_info3["signed"] == 5 and legacy_info3["today"] == 1
            and legacy_info3["sums"][0]["is_get"] == 1
            and legacy_sum5_again["status"] == 2
            and legacy_sum5_again["type"] == 2
            and legacy_sum5_again["sign"] == 5
            and legacy_row3 == (month_key, 5, today)
            and legacy_sums3 == [5]
            and legacy_version3 == SCHEMA_VERSION,
            f"info2=({legacy_info2.get('signed')},{legacy_info2.get('today')}) "
            f"sum5={legacy_sum5} again={legacy_sum5_again} row3={legacy_row3} "
            f"sums={legacy_sums3} version={legacy_version3} "
            f"badge={legacy_snap2['badge']}->{legacy_snap3['badge']} "
            f"info3=({legacy_info3.get('signed')},{legacy_info3.get('today')},"
            f"{[row['is_get'] for row in legacy_info3.get('sums', [])]})")
        server.kill()
        server.start()
        client = login(args.port, account)
        legacy_info_kept = legacy_sign_info(client)
        legacy_snap_kept = role_snapshot(client)
        client.close()
        con = sqlite3.connect(args.db)
        legacy_row_kept = con.execute(
            "SELECT month,signed_days,last_day FROM legacy_sign WHERE role_id = ?",
            (role_id,)).fetchone()
        legacy_sums_kept = [row[0] for row in con.execute(
            "SELECT threshold FROM legacy_sign_sum WHERE role_id = ? ORDER BY threshold",
            (role_id,)).fetchall()]
        legacy_version_kept = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "旧签到 signed day, cumulative box claim and badge survive a SIGKILL "
            "(schema v47)",
            legacy_info_kept["signed"] == 5 and legacy_info_kept["today"] == 1
            and legacy_info_kept["month"][0]["is_get"] == 1
            and legacy_info_kept["sums"][0]["is_get"] == 1
            and legacy_row_kept == (month_key, 5, today)
            and legacy_sums_kept == [5]
            and legacy_snap_kept["badge"] == legacy_snap3["badge"]
            and legacy_snap_kept["coin"] == legacy_snap3["coin"]
            and legacy_version_kept == SCHEMA_VERSION,
            f"info=({legacy_info_kept.get('signed')},"
            f"{legacy_info_kept.get('today')}) row={legacy_row_kept} "
            f"sums={legacy_sums_kept} version={legacy_version_kept} "
            f"badge={legacy_snap_kept['badge']}/{legacy_snap3['badge']}")

        # phase 58: 109 商店补齐 (TK_ShopManager encounter/refresh/seed/pay-type/
        # family-limit, schema v48). Seed the five shop-only wallets while the
        # server is stopped, then exercise the family-limit rows, the union
        # refresh and the encounter timers, and require all of it across a
        # SIGKILL.
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute(
            "UPDATE role SET union_coin = ?, resolve_coin = ?, honor = ?, "
            "fly_stone = ?, practiceland_point = ? WHERE id = ?",
            (500, 7, 8, 9, 10, role_id))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        shop_snap_seed = role_snapshot(client)
        family0_status, family0_rows = shop_family_limit_info(client)
        bag_before_family = dict(bag_items(client))
        client.pushes.clear()
        family_buy1 = shop_family_limit_buy(client, 1)
        wallet_after_buy1 = wallet_pushes(client)
        snap_after_buy1 = role_snapshot(client)
        bag_after_buy1 = dict(bag_items(client))
        family_buy1_again = shop_family_limit_buy(client, 1)
        client.pushes.clear()
        family_buy2 = shop_family_limit_buy(client, 2)
        wallet_after_buy2 = wallet_pushes(client)
        snap_after_buy2 = role_snapshot(client)
        bag_after_buy2 = dict(bag_items(client))
        client.pushes.clear()
        union_refresh_status, union_refresh_rows = shop_refresh(
            client, SHOP_UNION_COIN_ID)
        wallet_after_refresh = wallet_pushes(client)
        snap_after_refresh = role_snapshot(client)
        family_buy3 = shop_family_limit_buy(client, 3)
        _, family_rows_after = shop_family_limit_info(client)
        enc_after, enc_threshold = shop_encounter(client)
        now_shop = int(time.time())
        con = sqlite3.connect(args.db)
        stored_wallets = con.execute(
            "SELECT union_coin,resolve_coin,honor,fly_stone,practiceland_point "
            "FROM role WHERE id = ?", (role_id,)).fetchone()
        limit_rows = con.execute(
            "SELECT shop_id,use_times FROM shop_limit_use WHERE role_id = ? "
            "ORDER BY shop_id", (role_id,)).fetchall()
        refresh_row = con.execute(
            "SELECT refresh_sec FROM shop_refresh WHERE role_id = ? AND shop_id = ?",
            (role_id, SHOP_UNION_COIN_ID)).fetchone()
        con.close()
        failures += not step(
            "109 商店 cs_shop_family_limit_info/lilmit_buy + cs_shop_refresh "
            "charge 公会货币 and persist the 5 wallets (schema v48)",
            shop_snap_seed["union_coin"] == 500
            and shop_snap_seed["resolve_coin"] == 7
            and shop_snap_seed["honor"] == 8
            and shop_snap_seed["fly_stone"] == 9
            and shop_snap_seed["practiceland_point"] == 10
            and family0_status == 1 and len(family0_rows) == 4
            and [row["use_times"] for row in family0_rows] == [0, 0, 0, 0]
            and family_buy1 == 1
            and bag_after_buy1.get(20018, 0)
            == bag_before_family.get(20018, 0) + 1
            and snap_after_buy1["union_coin"] == 400
            and wallet_after_buy1.get(0x2778) == 400
            and family_buy1_again == 2
            and family_buy2 == 1
            and bag_after_buy2.get(20022, 0)
            == bag_after_buy1.get(20022, 0) + 1
            and snap_after_buy2["union_coin"] == 200
            and wallet_after_buy2.get(0x2778) == 200
            and union_refresh_status == 1 and len(union_refresh_rows) == 1
            and union_refresh_rows[0][0] == SHOP_UNION_COIN_ID
            and len(union_refresh_rows[0][2]) == 725
            and now_shop + 6 * 3600 - 60
            <= union_refresh_rows[0][1] <= now_shop + 6 * 3600 + 60
            and snap_after_refresh["union_coin"] == 150
            and wallet_after_refresh.get(0x2778) == 150
            and family_buy3 == 3
            and [row["use_times"] for row in family_rows_after] == [1, 1, 0, 0]
            and enc_after[1][0] == SHOP_UNION_COIN_ID
            and enc_after[1][1] == union_refresh_rows[0][1]
            and len(enc_after[1][2]) == 725
            and enc_threshold == SHOP_UNION_REFRESH_COST
            and stored_wallets == (150, 7, 8, 9, 10)
            and limit_rows == [(1, 1), (2, 1)]
            and refresh_row == (union_refresh_rows[0][1],),
            f"seed={ {k: shop_snap_seed.get(k) for k in ('union_coin','resolve_coin','honor','fly_stone','practiceland_point')} } "
            f"family0={family0_status}/{[(r['shop_id'], r['use_times']) for r in family0_rows]} "
            f"buy1={family_buy1}/{snap_after_buy1.get('union_coin')}/{wallet_after_buy1} "
            f"repeat={family_buy1_again} buy2={family_buy2}/"
            f"{snap_after_buy2.get('union_coin')}/{wallet_after_buy2} "
            f"refresh={union_refresh_status}/{union_refresh_rows[:1]} "
            f"wallet={snap_after_refresh.get('union_coin')}/{wallet_after_refresh} "
            f"buy3={family_buy3} used={[r['use_times'] for r in family_rows_after]} "
            f"enc={enc_after[1][:2] if len(enc_after) > 1 else enc_after} "
            f"threshold={enc_threshold} stored={stored_wallets} "
            f"limit_rows={limit_rows} refresh_row={refresh_row}")
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        shop_snap_kept = role_snapshot(client)
        family_kept_status, family_kept_rows = shop_family_limit_info(client)
        family_buy1_kept = shop_family_limit_buy(client, 1)
        enc_kept, _ = shop_encounter(client)
        bag_kept = dict(bag_items(client))
        client.close()
        con = sqlite3.connect(args.db)
        kept_wallets = con.execute(
            "SELECT union_coin,resolve_coin,honor,fly_stone,practiceland_point "
            "FROM role WHERE id = ?", (role_id,)).fetchone()
        kept_limits = con.execute(
            "SELECT shop_id,use_times FROM shop_limit_use WHERE role_id = ? "
            "ORDER BY shop_id", (role_id,)).fetchall()
        kept_refresh = con.execute(
            "SELECT refresh_sec FROM shop_refresh WHERE role_id = ? AND shop_id = ?",
            (role_id, SHOP_UNION_COIN_ID)).fetchone()
        kept_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "109 商店 wallet pushes, family-limit counters and refresh timers "
            "survive a SIGKILL (schema v48)",
            family_kept_status == 1 and len(family_kept_rows) == 4
            and [row["use_times"] for row in family_kept_rows] == [1, 1, 0, 0]
            and family_buy1_kept == 2
            and shop_snap_kept["union_coin"] == 150
            and shop_snap_kept["resolve_coin"] == 7
            and shop_snap_kept["honor"] == 8
            and shop_snap_kept["fly_stone"] == 9
            and shop_snap_kept["practiceland_point"] == 10
            and enc_kept[1][1] == union_refresh_rows[0][1]
            and bag_kept.get(20018, 0) == bag_after_buy1.get(20018, 0)
            and bag_kept.get(20022, 0) == bag_after_buy2.get(20022, 0)
            and kept_wallets == (150, 7, 8, 9, 10)
            and kept_limits == [(1, 1), (2, 1)]
            and kept_refresh == (union_refresh_rows[0][1],)
            and kept_version == SCHEMA_VERSION,
            f"family={family_kept_status}/"
            f"{[r['use_times'] for r in family_kept_rows]} "
            f"buy={family_buy1_kept} snap="
            f"{ {k: shop_snap_kept.get(k) for k in ('union_coin','resolve_coin','honor','fly_stone','practiceland_point')} } "
            f"enc={enc_kept[1][:2] if len(enc_kept) > 1 else enc_kept} "
            f"wallets={kept_wallets} limits={kept_limits} "
            f"refresh={kept_refresh} version={kept_version}")

        server.stop()
        v38_path = args.db + ".v38"
        if os.path.exists(v38_path):
            os.remove(v38_path)
        src = sqlite3.connect(args.db)
        dst = sqlite3.connect(v38_path)
        src.backup(dst)
        src.close()
        dst.execute("DROP TABLE role_flag")
        dst.execute("DROP TABLE karos_plane")
        dst.execute("DROP TABLE plane_equip")
        dst.execute("DROP TABLE plane_skill_cd")
        dst.execute("DROP TABLE maintask_claim")
        dst.execute("DROP TABLE dsign_lottery")
        dst.execute("DROP TABLE legacy_sign")
        dst.execute("DROP TABLE legacy_sign_sum")
        dst.execute("DROP TABLE shop_refresh")
        dst.execute("DROP TABLE shop_limit_use")
        dst.execute("DROP TABLE feedback")
        dst.execute("DROP TABLE home_task")
        dst.execute("DROP TABLE home_cirrus")
        dst.execute("DROP TABLE item_equip")
        dst.execute("ALTER TABLE homeland DROP COLUMN homeland_point")
        dst.execute("ALTER TABLE karos DROP COLUMN plane_level")
        dst.execute("ALTER TABLE karos DROP COLUMN special_display_type")
        dst.execute("ALTER TABLE role DROP COLUMN ticket")
        dst.execute("ALTER TABLE role DROP COLUMN union_coin")
        dst.execute("ALTER TABLE role DROP COLUMN resolve_coin")
        dst.execute("ALTER TABLE role DROP COLUMN honor")
        dst.execute("ALTER TABLE role DROP COLUMN fly_stone")
        dst.execute("ALTER TABLE role DROP COLUMN practiceland_point")
        for column in ("worship_task_id", "worship_seq",
                       "worship_task_fought", "worship_fight_reward"):
            dst.execute(f"ALTER TABLE role DROP COLUMN {column}")
        for column in ("worship_day", "worship_times", "worship_reward"):
            dst.execute(f"ALTER TABLE guild DROP COLUMN {column}")
        dst.execute("PRAGMA user_version = 38")
        dst.commit()
        dst.close()
        server.db = v38_path
        server.start()
        client = login(args.port, account)
        migrated_pkq = pkq_book_bit_flag(client, 2)
        migrated_main = maintask_bit_flag(client, 7)
        migrated_snap = role_snapshot(client)
        migrated_ticket = migrated_snap["ticket"]
        client.close()
        server.stop()
        con = sqlite3.connect(v38_path)
        version38 = con.execute("PRAGMA user_version").fetchone()[0]
        tables38 = {row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type = 'table'")}
        karos_columns38 = {row[1] for row in con.execute("PRAGMA table_info(karos)")}
        role_columns38 = {row[1] for row in con.execute("PRAGMA table_info(role)")}
        guild_columns38 = {row[1] for row in con.execute("PRAGMA table_info(guild)")}
        karos_planes38 = [row[0] for row in con.execute("SELECT plane_level FROM karos")]
        karos_specials38 = [row[0] for row in con.execute(
            "SELECT special_display_type FROM karos")]
        karos_plane_rows38 = con.execute(
            "SELECT COUNT(*) FROM karos_plane").fetchone()[0]
        plane_equip_rows38 = con.execute(
            "SELECT COUNT(*) FROM plane_equip").fetchone()[0]
        plane_skill_cd_rows38 = con.execute(
            "SELECT COUNT(*) FROM plane_skill_cd").fetchone()[0]
        maintask_claim_rows38 = con.execute(
            "SELECT COUNT(*) FROM maintask_claim").fetchone()[0]
        lottery_rows38 = con.execute(
            "SELECT COUNT(*) FROM dsign_lottery").fetchone()[0]
        legacy_sign_rows38 = con.execute(
            "SELECT COUNT(*) FROM legacy_sign").fetchone()[0]
        legacy_sum_rows38 = con.execute(
            "SELECT COUNT(*) FROM legacy_sign_sum").fetchone()[0]
        shop_refresh_rows38 = con.execute(
            "SELECT COUNT(*) FROM shop_refresh").fetchone()[0]
        shop_limit_rows38 = con.execute(
            "SELECT COUNT(*) FROM shop_limit_use").fetchone()[0]
        feedback_rows38 = con.execute(
            "SELECT COUNT(*) FROM feedback").fetchone()[0]
        con.close()
        os.remove(v38_path)
        server.db = args.db
        failures += not step(
            "a v38 database migrates to v52, creates "
            "role_flag/karos_plane/plane_equip/plane_skill_cd/maintask_claim/"
            "dsign_lottery/legacy_sign/legacy_sign_sum/shop_refresh/shop_limit_use/"
            "feedback/item_equip and adds karos plane_level/special_display_type + "
            "role ticket, the five shop wallets and the seven worship columns",
            version38 == SCHEMA_VERSION and "role_flag" in tables38
            and "karos_plane" in tables38
            and "plane_equip" in tables38
            and "plane_skill_cd" in tables38
            and "maintask_claim" in tables38
            and maintask_claim_rows38 == 0
            and "dsign_lottery" in tables38
            and lottery_rows38 == 0
            and "legacy_sign" in tables38
            and "legacy_sign_sum" in tables38
            and legacy_sign_rows38 == 0
            and legacy_sum_rows38 == 0
            and "plane_level" in karos_columns38
            and "special_display_type" in karos_columns38
            and all(level == 1 for level in karos_planes38)
            and all(special == 0 for special in karos_specials38)
            and "ticket" in role_columns38 and migrated_ticket == 0
            and all(col in role_columns38 for col in (
                "union_coin", "resolve_coin", "honor", "fly_stone",
                "practiceland_point"))
            and all(migrated_snap.get(col) == 0 for col in (
                "union_coin", "resolve_coin", "honor", "fly_stone",
                "practiceland_point"))
            and all(col in role_columns38 for col in (
                "worship_task_id", "worship_seq",
                "worship_task_fought", "worship_fight_reward"))
            and all(col in guild_columns38 for col in (
                "worship_day", "worship_times", "worship_reward"))
            and migrated_snap.get("gold") is not None
            and "shop_refresh" in tables38 and shop_refresh_rows38 == 0
            and "shop_limit_use" in tables38 and shop_limit_rows38 == 0
            and "feedback" in tables38 and feedback_rows38 == 0
            and "item_equip" in tables38
            and karos_plane_rows38 == 0
            and plane_equip_rows38 == 0
            and plane_skill_cd_rows38 == 0
            and migrated_pkq == (2, 0) and migrated_main == (7, 0),
            f"version={version38} has_role_flag={'role_flag' in tables38} "
            f"has_plane_table={'karos_plane' in tables38} "
            f"has_plane_equip={'plane_equip' in tables38} "
            f"has_plane_skill_cd={'plane_skill_cd' in tables38} "
            f"has_maintask_claim={'maintask_claim' in tables38} "
            f"maintask_claim_rows={maintask_claim_rows38} "
            f"has_lottery={'dsign_lottery' in tables38} "
            f"lottery_rows={lottery_rows38} "
            f"legacy_sign={'legacy_sign' in tables38}/"
            f"{legacy_sign_rows38} legacy_sum={'legacy_sign_sum' in tables38}/"
            f"{legacy_sum_rows38} "
            f"plane_col={'plane_level' in karos_columns38} "
            f"special_col={'special_display_type' in karos_columns38} "
            f"ticket_col={'ticket' in role_columns38} ticket={migrated_ticket} "
            f"wallets={ {k: migrated_snap.get(k) for k in ('union_coin','resolve_coin','honor','fly_stone','practiceland_point')} } "
            f"shop_refresh={shop_refresh_rows38} shop_limit={shop_limit_rows38} "
            f"feedback={'feedback' in tables38}/{feedback_rows38} "
            f"planes={karos_planes38} specials={karos_specials38} "
            f"plane_rows={karos_plane_rows38} equip_rows={plane_equip_rows38} "
            f"skill_cd_rows={plane_skill_cd_rows38} "
            f"pkq={migrated_pkq} main={migrated_main}")

        # phase 59: 115 分解炉 (ItemManager decompose commands). The pending
        # roll state is process-local, so only the bag/wallet changes are
        # persisted; seed the materials and require the payout, reroll and
        # 30-钻石 by-money path to survive a SIGKILL while the pending id dies.
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute(
            "UPDATE role SET diamond = ?, badge = 0, resolve_coin = 0 "
            "WHERE id = ?", (5000, role_id))
        dec_ids = (20035, 20036, 20037, 20101, 20102, 20103, 20104,
                   21176, 21177, 21178, 21179, 32106, 34100,
                   10101, 5047, 11001, 20132)
        con.execute(
            f"DELETE FROM item WHERE role_id = ? AND item_id IN "
            f"({','.join('?' * len(dec_ids))})", (role_id, *dec_ids))
        con.executemany(
            "INSERT INTO item(role_id, item_id, count) VALUES(?, ?, ?)",
            [(role_id, DECOMPOSE_POTION, 1), (role_id, 10101, 1),
             (role_id, 5047, 1), (role_id, 11001, 2)])
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        dec_snap0 = role_snapshot(client)
        dec_bag0 = dict(bag_items(client))
        cost_again_status, cost_again_rows = item_decompose_again_cost(client)
        cost_money_status, cost_money_value = item_decompose_by_money_cost(client)
        dec_status1, dec_id1, dec_rows1 = item_decompose(
            client, [(2, 10101), (3, 5047), (5, 11001)])
        dec_snap1 = role_snapshot(client)
        dec_bag1 = dict(bag_items(client))
        dec_badge1 = sum(c for k, _, c in dec_rows1 if k == 3)
        dec_resolve1 = sum(c for k, i, c in dec_rows1
                           if k == 6 and i == DECOMPOSE_RESOLVE)
        dec_items1 = decompose_bag_rewards(dec_rows1)
        con = sqlite3.connect(args.db)
        dec_db_role1 = con.execute(
            "SELECT diamond,badge,resolve_coin FROM role WHERE id = ?",
            (role_id,)).fetchone()
        dec_db_items1 = dict(con.execute(
            "SELECT item_id,count FROM item WHERE role_id = ? AND item_id IN "
            "(10101,5047,11001,20036,20132)", (role_id,)).fetchall())
        con.close()
        failures += not step(
            "115 分解炉 cs_item_decompose consumes 精灵装备/符文/特性书, pays "
            "徽章+奥义结晶+修行积分 and persists the bag/wallet (schema v48)",
            cost_again_status == 1
            and cost_again_rows == [(6, DECOMPOSE_POTION, 1)]
            and cost_money_status == 1
            and cost_money_value == DECOMPOSE_DIAMOND_COST
            and dec_status1 == 1 and dec_id1 != 0 and bool(dec_rows1)
            and dec_snap0["gold"] == 5000 and dec_snap0["badge"] == 0
            and dec_snap0["resolve_coin"] == 0
            and dec_bag0.get(DECOMPOSE_POTION, 0) == 1
            and dec_bag0.get(10101, 0) == 1
            and dec_bag0.get(5047, 0) == 1
            and dec_bag0.get(11001, 0) == 2
            and dec_badge1 > 0 and dec_resolve1 > 0
            and dec_items1.get(20132) == 800
            and dec_snap1["gold"] == 5000
            and dec_snap1["badge"] == dec_badge1
            and dec_snap1["resolve_coin"] == dec_resolve1
            and dec_bag1.get(DECOMPOSE_POTION, 0) == 1
            and dec_bag1.get(10101, 0) == 0
            and dec_bag1.get(5047, 0) == 0
            and dec_bag1.get(11001, 0) == 1
            and all(dec_bag1.get(i, 0) == dec_bag0.get(i, 0) + c
                    for i, c in dec_items1.items())
            and dec_db_role1 == (5000, dec_badge1, dec_resolve1)
            and dec_db_items1.get(11001) == 1
            and dec_db_items1.get(20036) == 1
            and dec_db_items1.get(20132) == 800
            and 10101 not in dec_db_items1 and 5047 not in dec_db_items1,
            f"costs=({cost_again_status},{cost_again_rows})/"
            f"({cost_money_status},{cost_money_value}) "
            f"dec1={dec_status1}/{dec_id1} rows={dec_rows1} "
            f"snap0={dec_snap0['gold']}/{dec_snap0['badge']}/"
            f"{dec_snap0['resolve_coin']} snap1={dec_snap1['gold']}/"
            f"{dec_snap1['badge']}/{dec_snap1['resolve_coin']} "
            f"bag1={ {i: dec_bag1.get(i, 0) for i in (20036,10101,5047,11001,20132)} } "
            f"db_role={dec_db_role1} db_items={dec_db_items1}")
        dec_status2, dec_id2, dec_rows2 = item_decompose_again(client, dec_id1)
        dec_snap2 = role_snapshot(client)
        dec_bag2 = dict(bag_items(client))
        dec_badge2 = sum(c for k, _, c in dec_rows2 if k == 3)
        dec_resolve2 = sum(c for k, i, c in dec_rows2
                           if k == 6 and i == DECOMPOSE_RESOLVE)
        dec_items2 = decompose_bag_rewards(dec_rows2)
        dec_replaced2 = set(dec_items1) | set(dec_items2)
        dec_again_empty_status, _, _ = item_decompose_again(client, dec_id2)
        dec_snap2b = role_snapshot(client)
        dec_bag2b = dict(bag_items(client))
        con = sqlite3.connect(args.db)
        dec_db_role2 = con.execute(
            "SELECT diamond,badge,resolve_coin FROM role WHERE id = ?",
            (role_id,)).fetchone()
        dec_db_potion2 = con.execute(
            "SELECT COUNT(*) FROM item WHERE role_id = ? AND item_id = ?",
            (role_id, DECOMPOSE_POTION)).fetchone()[0]
        con.close()
        failures += not step(
            "115 cs_item_decompose_again spends the last 还原药剂 replacing the "
            "reward set, then answers status 5 without it",
            dec_status2 == 1 and dec_id2 != 0 and dec_id2 != dec_id1
            and bool(dec_rows2)
            and dec_snap2["badge"] == dec_snap1["badge"] - dec_badge1 + dec_badge2
            and dec_snap2["resolve_coin"]
            == dec_snap1["resolve_coin"] - dec_resolve1 + dec_resolve2
            and dec_bag2.get(DECOMPOSE_POTION, 0) == 0
            and all(dec_bag2.get(i, 0)
                    == dec_bag1.get(i, 0) - dec_items1.get(i, 0)
                    + dec_items2.get(i, 0) for i in dec_replaced2)
            and dec_again_empty_status == 5
            and dec_snap2b == dec_snap2 and dec_bag2b == dec_bag2
            and dec_db_role2 == (5000, dec_snap2["badge"],
                                 dec_snap2["resolve_coin"])
            and dec_db_potion2 == 0,
            f"again={dec_status2}/{dec_id2} rows={dec_rows2} "
            f"snap2={dec_snap2['badge']}/{dec_snap2['resolve_coin']} "
            f"bag2={ {i: dec_bag2.get(i, 0) for i in (20036,10101,5047,11001,20132)} } "
            f"no_potion={dec_again_empty_status} "
            f"unchanged={dec_snap2b == dec_snap2 and dec_bag2b == dec_bag2} "
            f"db_role={dec_db_role2} db_potion={dec_db_potion2}")
        dec_money_status, dec_money_rows = item_decompose_by_money(client)
        dec_snap3 = role_snapshot(client)
        dec_bag3 = dict(bag_items(client))
        dec_badge3 = sum(c for k, _, c in dec_money_rows if k == 3)
        dec_resolve3 = sum(c for k, i, c in dec_money_rows
                           if k == 6 and i == DECOMPOSE_RESOLVE)
        dec_items3 = decompose_bag_rewards(dec_money_rows)
        dec_replaced3 = set(dec_items2) | set(dec_items3)
        con = sqlite3.connect(args.db)
        dec_db_role3 = con.execute(
            "SELECT diamond,badge,resolve_coin FROM role WHERE id = ?",
            (role_id,)).fetchone()
        dec_db_items3 = dict(con.execute(
            "SELECT item_id,count FROM item WHERE role_id = ? AND item_id IN "
            "(10101,5047,11001,20036,20132)", (role_id,)).fetchall())
        dec_version3 = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "115 cs_item_decompose_by_money charges 30 钻石 without a potion, "
            "replaces the rewards and persists the 5-column/48 schema role",
            dec_money_status == 1 and bool(dec_money_rows)
            and dec_snap3["gold"] == 5000 - DECOMPOSE_DIAMOND_COST
            and dec_snap3["badge"]
            == dec_snap2["badge"] - dec_badge2 + dec_badge3
            and dec_snap3["resolve_coin"]
            == dec_snap2["resolve_coin"] - dec_resolve2 + dec_resolve3
            and dec_bag3.get(DECOMPOSE_POTION, 0) == 0
            and all(dec_bag3.get(i, 0)
                    == dec_bag2.get(i, 0) - dec_items2.get(i, 0)
                    + dec_items3.get(i, 0) for i in dec_replaced3)
            and dec_bag3.get(11001, 0) == 1
            and dec_bag3.get(20132, 0) == 800
            and dec_db_role3 == (dec_snap3["gold"], dec_snap3["badge"],
                                 dec_snap3["resolve_coin"])
            and dec_db_items3.get(11001) == 1
            and dec_db_items3.get(20132) == 800
            and DECOMPOSE_POTION not in dec_db_items3
            and 10101 not in dec_db_items3 and 5047 not in dec_db_items3
            and dec_version3 == SCHEMA_VERSION,
            f"money={dec_money_status} rows={dec_money_rows} "
            f"snap3={dec_snap3['gold']}/{dec_snap3['badge']}/"
            f"{dec_snap3['resolve_coin']} "
            f"bag3={ {i: dec_bag3.get(i, 0) for i in (20036,10101,5047,11001,20132)} } "
            f"db_role={dec_db_role3} db_items={dec_db_items3} "
            f"version={dec_version3}")
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        dec_snap_kept = role_snapshot(client)
        dec_bag_kept = dict(bag_items(client))
        kept_cost_again = item_decompose_again_cost(client)
        kept_cost_money = item_decompose_by_money_cost(client)
        kept_stale_again, _, kept_stale_rows = item_decompose_again(client, dec_id2)
        kept_stale_money, kept_stale_money_rows = item_decompose_by_money(client)
        dec_snap_final = role_snapshot(client)
        con = sqlite3.connect(args.db)
        dec_db_role_final = con.execute(
            "SELECT diamond,badge,resolve_coin FROM role WHERE id = ?",
            (role_id,)).fetchone()
        dec_db_items_final = dict(con.execute(
            "SELECT item_id,count FROM item WHERE role_id = ? AND item_id IN "
            "(10101,5047,11001,20036,20132)", (role_id,)).fetchall())
        dec_version_final = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        client.close()
        failures += not step(
            "115 decompose bag/wallet changes survive SIGKILL while the "
            "process-local pending roll and its id expire",
            dec_snap_kept["gold"] == dec_snap3["gold"]
            and dec_snap_kept["badge"] == dec_snap3["badge"]
            and dec_snap_kept["resolve_coin"] == dec_snap3["resolve_coin"]
            and dec_bag_kept == dec_bag3
            and kept_cost_again == (1, [(6, DECOMPOSE_POTION, 1)])
            and kept_cost_money == (1, DECOMPOSE_DIAMOND_COST)
            and kept_stale_again == 2 and kept_stale_rows == []
            and kept_stale_money == 2 and kept_stale_money_rows == []
            and dec_snap_final == dec_snap_kept
            and dec_db_role_final == (dec_snap3["gold"], dec_snap3["badge"],
                                      dec_snap3["resolve_coin"])
            and dec_db_items_final.get(11001) == 1
            and dec_db_items_final.get(20132) == 800
            and DECOMPOSE_POTION not in dec_db_items_final
            and dec_version_final == SCHEMA_VERSION,
            f"kept={dec_snap_kept['gold']}/{dec_snap_kept['badge']}/"
            f"{dec_snap_kept['resolve_coin']} bag_same={dec_bag_kept == dec_bag3} "
            f"costs={kept_cost_again}/{kept_cost_money} "
            f"stale={kept_stale_again}/{kept_stale_rows}/{kept_stale_money}/"
            f"{kept_stale_money_rows} final_same={dec_snap_final == dec_snap_kept} "
            f"db_role={dec_db_role_final} db_items={dec_db_items_final} "
            f"version={dec_version_final}")

        # phase 60: 103 合成炉 (PM_ComposeInterface / PM_ComposeMgr). The
        # tables it writes are the existing role/item/ger rows, so check that
        # kind 9 (levels seeded in SQL), kind 7, mega and mirror all survive a
        # SIGKILL while the process-local mirror pending state expires.
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute(
            "UPDATE role SET gold = 60000000, diamond = 5000 WHERE id = ?",
            (role_id,))
        seed_items = (7030, 16401, 16501, 22056, 22058)
        con.execute(
            f"DELETE FROM item WHERE role_id = ? AND item_id IN "
            f"({','.join('?' * len(seed_items))})", (role_id, *seed_items))
        con.executemany(
            "INSERT INTO item(role_id, item_id, count) VALUES(?, ?, ?)",
            [(role_id, 7030, 3), (role_id, 16401, 3),
             (role_id, COMBINE_NIRVANA_STONE, 100)])
        con.execute(
            "DELETE FROM ger WHERE role_id = ? AND type_id IN (?, ?, ?, ?)",
            (role_id, COMBINE_NIRVANA_BASE, COMBINE_NIRVANA_TARGET, 5020, 7090))
        nirvana_uids = []
        for level in (1, 100, 200, 300):
            cur = con.execute(
                "INSERT INTO ger(role_id,type_id,star,level,exp,"
                "intelligence_lv,intelligence_exp) VALUES(?,?,?,?,0,1,0)",
                (role_id, COMBINE_NIRVANA_BASE, 7, level))
            nirvana_uids.append(cur.lastrowid)
        cur = con.execute(
            "INSERT INTO ger(role_id,type_id,star,level,exp,"
            "intelligence_lv,intelligence_exp) VALUES(?,?,?,?,0,1,0)",
            (role_id, 5020, 5, 1))
        mega_uid = cur.lastrowid
        cur = con.execute(
            "INSERT INTO ger(role_id,type_id,star,level,exp,"
            "intelligence_lv,intelligence_exp) VALUES(?,?,?,?,0,1,0)",
            (role_id, 5020, 20, 1))
        mirror5_uid = cur.lastrowid
        cur = con.execute(
            "INSERT INTO ger(role_id,type_id,star,level,exp,"
            "intelligence_lv,intelligence_exp) VALUES(?,?,?,?,0,1,0)",
            (role_id, 7090, 20, 1))
        mirror_uid = cur.lastrowid
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        cb_snap0 = role_snapshot(client)
        cb_bag0 = dict(bag_items(client))
        cb_nirvana = combine_do(client, 9, 0, 0, nirvana_uids)
        cb_nirvana_pushes, _ = combine_pushes(client)
        cb_snap1 = role_snapshot(client)
        cb_bag1 = dict(bag_items(client))
        con = sqlite3.connect(args.db)
        cb_target_row = con.execute(
            "SELECT id,star,level FROM ger WHERE role_id = ? AND type_id = ?",
            (role_id, COMBINE_NIRVANA_TARGET)).fetchone()
        cb_left_47150 = con.execute(
            "SELECT COUNT(*) FROM ger WHERE role_id = ? AND type_id = ?",
            (role_id, COMBINE_NIRVANA_BASE)).fetchone()[0]
        cb_db_stone1 = con.execute(
            "SELECT count FROM item WHERE role_id = ? AND item_id = ?",
            (role_id, COMBINE_NIRVANA_STONE)).fetchone()
        con.close()
        cb_target_uid = cb_target_row[0] if cb_target_row else 0
        failures += not step(
            "103 合成炉 kind 9 consumes four 47150 (levels 1/100/200/300) + "
            "100 凤凰精血石 and pushes a 38060",
            cb_nirvana == 0 and cb_left_47150 == 0
            and cb_target_row is not None and cb_target_row[1] == 8
            and cb_target_row[2] == 1
            and cb_bag0.get(COMBINE_NIRVANA_STONE, 0) == 100
            and cb_bag1.get(COMBINE_NIRVANA_STONE, 0) == 0
            and cb_db_stone1 is None
            and cb_nirvana_pushes == [(COMBINE_NIRVANA_TARGET, 1, 8)]
            and cb_snap1["coin"] == cb_snap0["coin"]
            and cb_snap1["gold"] == cb_snap0["gold"]
            and cb_snap0["coin"] == 60000000 and cb_snap0["gold"] == 5000,
            f"status={cb_nirvana} pushes={cb_nirvana_pushes} "
            f"target={cb_target_row} left47150={cb_left_47150} "
            f"stone={cb_bag0.get(COMBINE_NIRVANA_STONE)}->"
            f"{cb_bag1.get(COMBINE_NIRVANA_STONE)} "
            f"wallet={cb_snap0['coin']}/{cb_snap0['gold']}->"
            f"{cb_snap1['coin']}/{cb_snap1['gold']}")
        cb_bird = combine_decompose_birds(
            client, COMBINE_NIRVANA_TARGET, [cb_target_uid])
        cb_evol = combine_evolution(client)
        cb_bag2 = dict(bag_items(client))
        cb_kind7 = combine_do(client, 7, 0, 0, [16401, 16401, 16401])
        _, cb_kind7_equips = combine_pushes(client)
        cb_snap2 = role_snapshot(client)
        cb_bag3 = dict(bag_items(client))
        cb_mega = combine_do_mega(client, 7190, mega_uid)
        combine_pushes(client)
        cb_mirror5_code, cb_mirror5_type = ger_mirror_convert(
            client, mirror5_uid)
        cb_mirror5_commit = ger_mirror_commit(client, 1)
        combine_pushes(client)
        cb_snap_m5 = role_snapshot(client)
        con = sqlite3.connect(args.db)
        cb_db_mirror5 = con.execute(
            "SELECT type_id,star FROM ger WHERE role_id = ? AND id = ?",
            (role_id, mirror5_uid)).fetchone()
        con.close()
        failures += not step(
            "103 mirror 2转 gerQuallity 20 uses the 5-star template tier "
            "(5010..5150, 500 钻石) and persists star=20",
            cb_mirror5_code == 1 and cb_mirror5_type is not None
            and 5010 <= cb_mirror5_type <= 5150 and cb_mirror5_type != 5020
            and cb_mirror5_commit == 1
            and cb_snap_m5["coin"] == cb_snap2["coin"]
            and cb_snap_m5["gold"] == cb_snap2["gold"] - 500
            and cb_db_mirror5 == (cb_mirror5_type, 20),
            f"mirror5={cb_mirror5_code}/{cb_mirror5_type}/{cb_mirror5_commit} "
            f"snap={cb_snap2['gold']}->{cb_snap_m5['gold']} "
            f"db={cb_db_mirror5}")
        cb_mirror_code, cb_mirror_type = ger_mirror_convert(client, mirror_uid)
        cb_mirror_info_mid = ger_mirror_info(client)
        cb_mirror_commit = ger_mirror_commit(client, 1)
        combine_pushes(client)
        cb_snap3 = role_snapshot(client)
        cb_mirror_stage, cb_mirror_stage_type = ger_mirror_convert(
            client, mirror_uid)
        cb_mirror_info_stage = ger_mirror_info(client)
        con = sqlite3.connect(args.db)
        cb_db_ger = dict(con.execute(
            "SELECT id,type_id FROM ger WHERE role_id = ? AND id IN (?, ?)",
            (role_id, mega_uid, mirror_uid)).fetchall())
        cb_db_ger_star = dict(con.execute(
            "SELECT id,star FROM ger WHERE role_id = ? AND id IN (?, ?)",
            (role_id, mirror5_uid, mirror_uid)).fetchall())
        cb_db_items = dict(con.execute(
            "SELECT item_id,count FROM item WHERE role_id = ? AND item_id IN "
            "(16401,16501,22056,22058)", (role_id,)).fetchall())
        con.close()
        failures += not step(
            "103 birds decompose 38060 -> 22058, kind 7 16401 -> 16501, mega "
            "5020 -> 7190 and mirror commit charges 2000 钻石 and persist in SQL",
            cb_bird == (1, 1) and cb_evol == []
            and cb_bag2.get(COMBINE_NIRVANA_COMPLETE, 0)
            == cb_bag1.get(COMBINE_NIRVANA_COMPLETE, 0) + 1
            and cb_kind7 == 0 and cb_kind7_equips == [(16501, 1, 0, 5)]
            and cb_bag3.get(16401, 0) == 0
            and cb_bag3.get(16501, 0) == cb_bag2.get(16501, 0) + 1
            and cb_snap2["coin"] == 50000000
            and cb_mega == 0 and cb_db_ger.get(mega_uid) == 7190
            and cb_mirror_code == 1 and cb_mirror_type is not None
            and 7010 <= cb_mirror_type <= 7200 and cb_mirror_type != 7090
            and cb_mirror_info_mid
            == (mirror_uid, cb_mirror_type, [500, 1000, 2000])
            and cb_mirror_commit == 1
            and cb_snap3["gold"] == cb_snap2["gold"] - 2500
            and cb_db_ger.get(mirror_uid) == cb_mirror_type
            and cb_db_ger_star.get(mirror5_uid) == 20
            and cb_db_ger_star.get(mirror_uid) == 20
            and cb_mirror_stage == 1 and cb_mirror_stage_type is not None
            and cb_mirror_info_stage
            == (mirror_uid, cb_mirror_stage_type, [500, 1000, 2000])
            and cb_db_items.get(16501) == 1
            and 16401 not in cb_db_items
            and COMBINE_NIRVANA_STONE not in cb_db_items
            and cb_db_items.get(COMBINE_NIRVANA_COMPLETE) == 1,
            f"bird={cb_bird} evol={cb_evol} kind7={cb_kind7}/{cb_kind7_equips} "
            f"mega={cb_mega} mirror={cb_mirror_code}/{cb_mirror_type}/"
            f"{cb_mirror_commit}/{cb_mirror_stage}/{cb_mirror_stage_type} "
            f"snap={cb_snap2['coin']}/{cb_snap2['gold']}->{cb_snap3['gold']} "
            f"db_ger={cb_db_ger} stars={cb_db_ger_star} db_items={cb_db_items} "
            f"info_mid={cb_mirror_info_mid} info_stage={cb_mirror_info_stage}")
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        cb_snap_kept = role_snapshot(client)
        cb_bag_kept = dict(bag_items(client))
        cb_info_kept = ger_mirror_info(client)
        cb_commit_kept = ger_mirror_commit(client, 1)
        cb_evol_kept = combine_evolution(client)
        con = sqlite3.connect(args.db)
        cb_db_role_kept = con.execute(
            "SELECT gold,diamond FROM role WHERE id = ?", (role_id,)).fetchone()
        cb_db_ger_kept = dict(con.execute(
            "SELECT id,type_id FROM ger WHERE role_id = ? AND id IN (?, ?)",
            (role_id, mega_uid, mirror_uid)).fetchall())
        cb_db_ger_star_kept = dict(con.execute(
            "SELECT id,star FROM ger WHERE role_id = ? AND id IN (?, ?)",
            (role_id, mirror5_uid, mirror_uid)).fetchall())
        cb_db_items_kept = dict(con.execute(
            "SELECT item_id,count FROM item WHERE role_id = ? AND item_id IN "
            "(16401,16501,22056,22058)", (role_id,)).fetchall())
        con.close()
        client.close()
        failures += not step(
            "103 combine bag/ger/mirror changes survive SIGKILL while the "
            "process-local mirror pending expires",
            cb_snap_kept["coin"] == 50000000
            and cb_snap_kept["gold"] == 2500
            and cb_bag_kept == cb_bag3
            and cb_db_role_kept == (50000000, 2500)
            and cb_db_ger_kept.get(mega_uid) == 7190
            and cb_db_ger_kept.get(mirror_uid) == cb_mirror_type
            and cb_db_ger_star_kept.get(mirror5_uid) == 20
            and cb_db_ger_star_kept.get(mirror_uid) == 20
            and cb_db_items_kept.get(16501) == 1
            and 16401 not in cb_db_items_kept
            and COMBINE_NIRVANA_STONE not in cb_db_items_kept
            and cb_db_items_kept.get(COMBINE_NIRVANA_COMPLETE) == 1
            and cb_info_kept == (0, 0, [500, 1000, 2000])
            and cb_commit_kept == 3
            and cb_evol_kept == [],
            f"snap={cb_snap_kept['coin']}/{cb_snap_kept['gold']} "
            f"bag_same={cb_bag_kept == cb_bag3} db_role={cb_db_role_kept} "
            f"db_ger={cb_db_ger_kept} items={cb_db_items_kept} "
            f"info={cb_info_kept} commit={cb_commit_kept} evol={cb_evol_kept}")

        # phase 61: 404 膜拜钻石兽 (schema v49). The role row carries the one
        # active type-6 task, its sequence, fought flag and promised reward; the
        # guild row carries the daily worship counters and shared pool. A first
        # worship survives SIGKILL, a seeded 64001 fight marks fought and stores
        # its reward across another SIGKILL, claim pays it and drains the pool,
        # and rolling the guild day back resets 0/0/0 through the info query.
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("DELETE FROM guild_member")
        con.execute("DELETE FROM guild")
        con.execute("DELETE FROM role_daily WHERE role_id = ?", (role_id,))
        con.execute(
            "DELETE FROM task WHERE role_id = ? AND task_id BETWEEN 61001 AND 64001",
            (role_id,))
        con.execute(
            "UPDATE role SET gold = 100000, diamond = 1000, worship_task_id = 0,"
            " worship_seq = 0, worship_task_fought = 0, worship_fight_reward = 0"
            " WHERE id = ?", (role_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        info_noguild = family_worship_info(client)
        limit_noguild = family_worship_limit(client)
        gname = ("膜拜" + account[:6]).encode()
        cbody = struct.pack(">H", len(gname)) + gname + bytes([1])
        created = Reader(client.call(CMD_FAMILY_CREATE, cbody).payload)
        create_status = created.u8()
        guild = read_family_row(created)
        created.u32()
        guild_id = guild["familyID"]
        w1 = family_worship(client, 1)
        info_w1 = family_worship_info(client)
        rows_w1, rows_w1_ok = task_info(client)
        rows_w1 = rows_w1[4]
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        info_kept = family_worship_info(client)
        rows_kept, _ = task_info(client)
        rows_kept = rows_kept[4]
        con = sqlite3.connect(args.db)
        role_kept = con.execute(
            "SELECT worship_task_id,worship_seq,worship_task_fought,"
            "worship_fight_reward, gold, diamond FROM role WHERE id = ?",
            (role_id,)).fetchone()
        guild_kept = con.execute(
            "SELECT worship_day,worship_times,worship_reward FROM guild WHERE id = ?",
            (guild_id,)).fetchone()
        con.close()
        failures += not step(
            "404 worship day/active task/personal+ guild counters survive SIGKILL",
            create_status == FAMILY_CREATE_OK and guild_id > 0
            and info_noguild == (0, 0, 0, True)
            and limit_noguild == (0, 0, 0, True)
            and w1 == {"type": 1, "result": 1, "task_id": 61001,
                       "consumed": True}
            and info_w1 == (1, 1, 5, True)
            and rows_w1 == [(61001, 3, 1)] and rows_w1_ok
            and info_kept == (1, 1, 5, True)
            and rows_kept == [(61001, 3, 1)]
            and role_kept[:4] == (61001, 1, 0, 0)
            and role_kept[4:] == (100000, 700)
            and guild_kept[0] > 0 and guild_kept[1:] == (1, 5),
            f"create={create_status} guild={guild_id} w1={w1} info={info_w1} "
            f"rows={rows_w1} kept={info_kept}/{rows_kept} role={role_kept} "
            f"guild={guild_kept}")

        # Seed the last type-6 task (64001, condition 803) on the same guild so
        # the persistent fought flag, promised reward and pool deduction are
        # exercised without walking 16 earlier rows in SQL.
        client.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute(
            "UPDATE role SET worship_task_id = 64001, worship_task_fought = 0,"
            " worship_fight_reward = 0 WHERE id = ?", (role_id,))
        con.execute("DELETE FROM task WHERE role_id = ? AND task_id = 64001",
                    (role_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        fight = family_worship_fight(client)
        reward = fight.get("reward", 0)
        rows_after_fight, _ = task_info(client)
        rows_after_fight = rows_after_fight[4]
        second_fight = family_worship_fight(client)
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        rows_kept_fight, _ = task_info(client)
        rows_kept_fight = rows_kept_fight[4]
        second_kept_fight = family_worship_fight(client)
        con = sqlite3.connect(args.db)
        role_fight = con.execute(
            "SELECT worship_task_id,worship_task_fought,worship_fight_reward"
            " FROM role WHERE id = ?", (role_id,)).fetchone()
        con.close()
        before_claim402 = role_snapshot(client)
        claim402 = task_operate(client, 2, 64001)
        after_claim402 = role_snapshot(client)
        info_claim = family_worship_info(client)
        rows_claim, _ = task_info(client)
        rows_claim = rows_claim[4]
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        info_claim_kept = family_worship_info(client)
        rows_claim_kept, _ = task_info(client)
        rows_claim_kept = rows_claim_kept[4]
        con = sqlite3.connect(args.db)
        role_claim = con.execute(
            "SELECT worship_task_id,worship_task_fought,worship_fight_reward,"
            "diamond FROM role WHERE id = ?", (role_id,)).fetchone()
        guild_claim = con.execute(
            "SELECT worship_times,worship_reward FROM guild WHERE id = ?",
            (guild_id,)).fetchone()
        task_claim = con.execute(
            "SELECT status FROM task WHERE role_id = ? AND task_id = 64001",
            (role_id,)).fetchone()
        version49 = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "404 64001 fight/fought/reward/pool survive SIGKILL and claim pays "
            "the diamond reward before draining the pool",
            fight["status"] == 1 and 1 <= reward <= 5
            and rows_after_fight == [(64001, 3, 1)]
            and second_fight == {"status": 4, "consumed": True}
            and rows_kept_fight == [(64001, 3, 1)]
            and second_kept_fight == {"status": 4, "consumed": True}
            and role_fight == (64001, 1, reward)
            and claim402["type"] == 6 and claim402["task_id"] == 64001
            and claim402["status"] == 4
            and [(k, v) for k, v, _ in claim402["rewards"]] == [(2, reward)]
            and after_claim402["gold"] == before_claim402["gold"] + reward
            and info_claim == (1, 1, 5 - reward, True)
            and rows_claim == []
            and info_claim_kept == (1, 1, 5 - reward, True)
            and rows_claim_kept == []
            and role_claim == (0, 0, 0, after_claim402["gold"])
            and guild_claim == (1, 5 - reward)
            and task_claim == (4,)
            and version49 == SCHEMA_VERSION,
            f"fight={fight.get('status')}/{reward} rows={rows_after_fight} "
            f"second={second_fight}/{second_kept_fight} role_fight={role_fight} "
            f"claim={claim402} diamond={before_claim402['gold']}->"
            f"{after_claim402['gold']} info={info_claim}->{info_claim_kept} "
            f"rows={rows_claim}/{rows_claim_kept} role={role_claim} "
            f"guild={guild_claim} task={task_claim} version={version49}")

        # Roll the guild worship day back and clear the personal counter: the
        # info query resets the guild 0/0/0 and persists it across another kill.
        client.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute(
            "UPDATE guild SET worship_day = 0, worship_times = 9,"
            " worship_reward = 77 WHERE id = ?", (guild_id,))
        con.execute("DELETE FROM role_daily WHERE role_id = ? AND key = 26",
                    (role_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        info_reset = family_worship_info(client)
        con = sqlite3.connect(args.db)
        guild_reset = con.execute(
            "SELECT worship_day,worship_times,worship_reward FROM guild WHERE id = ?",
            (guild_id,)).fetchone()
        con.close()
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        info_reset_kept = family_worship_info(client)
        client.close()
        failures += not step(
            "404 worship day rollover resets personal/guild/pool to 0 and the "
            "reset guild row survives SIGKILL",
            info_reset == (0, 0, 0, True)
            and guild_reset[0] > 0 and guild_reset[1:] == (0, 0)
            and info_reset_kept == (0, 0, 0, True),
            f"info={info_reset} guild={guild_reset} kept={info_reset_kept}")

        # phase 62: 110 联系GM (PM_FeedBackInterface, schema v50). The feedback
        # table is the persisted inbox and the per-role throttle reads its latest
        # timestamp; the open flag is constant 1. First submission is stored, the
        # 600s window blocks a repeat across two SIGKILLs, and backdating the row
        # lets the next report through while both rows survive another restart.
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("DELETE FROM feedback WHERE role_id = ?", (role_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        gm_open = role_suggest_open(client)
        gm_title1 = "联系GM反馈"
        gm_content1 = "110 persistence first report"
        gm_first = role_suggest(client, gm_title1.encode(), gm_content1.encode())
        gm_now = int(time.time())
        con = sqlite3.connect(args.db)
        gm_row1 = con.execute(
            "SELECT role_id,title,content,created_at FROM feedback "
            "WHERE role_id = ? ORDER BY id", (role_id,)).fetchall()
        con.close()
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        gm_open_kept = role_suggest_open(client)
        con = sqlite3.connect(args.db)
        gm_row1_kept = con.execute(
            "SELECT role_id,title,content,created_at FROM feedback "
            "WHERE role_id = ? ORDER BY id", (role_id,)).fetchall()
        con.close()
        failures += not step(
            "110 cs_role_suggest_open returns 1 and cs_role_suggest stores the "
            "feedback row with status 0 across a SIGKILL (schema v50)",
            gm_open == (1, True) and gm_open_kept == (1, True)
            and gm_first == (0, True)
            and len(gm_row1) == 1
            and gm_row1[0][:3] == (role_id, gm_title1, gm_content1)
            and abs(gm_now - gm_row1[0][3]) <= 10
            and gm_row1_kept == gm_row1,
            f"open={gm_open}/{gm_open_kept} first={gm_first} "
            f"row={gm_row1} kept={gm_row1_kept} now={gm_now}")

        gm_repeat1 = role_suggest(client, b"repeat one", b"blocked by cooldown")
        con = sqlite3.connect(args.db)
        gm_count2 = con.execute(
            "SELECT COUNT(*) FROM feedback WHERE role_id = ?",
            (role_id,)).fetchone()[0]
        con.close()
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        gm_repeat2 = role_suggest(client, b"repeat two", b"still blocked")
        con = sqlite3.connect(args.db)
        gm_count3 = con.execute(
            "SELECT COUNT(*) FROM feedback WHERE role_id = ?",
            (role_id,)).fetchone()[0]
        con.close()
        failures += not step(
            "110 the persisted 600s feedback cooldown refuses repeats across "
            "a second SIGKILL",
            gm_repeat1 == (1, True) and gm_repeat2 == (1, True)
            and gm_count2 == 1 and gm_count3 == 1,
            f"repeat1={gm_repeat1} repeat2={gm_repeat2} "
            f"counts={gm_count2}/{gm_count3}")

        client.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute(
            "UPDATE feedback SET created_at = created_at - 601 WHERE role_id = ?",
            (role_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        gm_title2 = "第二次反馈"
        gm_content2 = "110 persistence second report"
        gm_second = role_suggest(client, gm_title2.encode(), gm_content2.encode())
        gm_third = role_suggest(client, b"repeat three", b"new cooldown")
        con = sqlite3.connect(args.db)
        gm_rows = con.execute(
            "SELECT title,content FROM feedback WHERE role_id = ? ORDER BY id",
            (role_id,)).fetchall()
        gm_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        con = sqlite3.connect(args.db)
        gm_rows_kept = con.execute(
            "SELECT title,content FROM feedback WHERE role_id = ? ORDER BY id",
            (role_id,)).fetchall()
        gm_version_kept = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        client.close()
        failures += not step(
            "110 a backdated feedback row lets the next report through and both "
            "rows survive SIGKILL (schema v50)",
            gm_second == (0, True) and gm_third == (1, True)
            and gm_rows == [(gm_title1, gm_content1),
                            (gm_title2, gm_content2)]
            and gm_rows_kept == gm_rows
            and gm_version == SCHEMA_VERSION
            and gm_version_kept == SCHEMA_VERSION,
            f"second={gm_second} third={gm_third} rows={gm_rows} "
            f"kept={gm_rows_kept} version={gm_version}/{gm_version_kept}")

        # phase 63: 家园收尾 (M33, schema v51). A fresh role seeds 7 own tasks
        # (state 1) and 5 bounties (state 3, external owner). Start/stop 101,
        # post own 102 as 悬赏 (state 3), start own 103 for timer settlement,
        # accept bounties 201/202, stop 201, fight/produce cirrus index 1, and
        # confirm exchange stays refused while 家园点 is still 0. Rewinding the
        # 103/202 timeouts in SQLite and restarting forces AdvanceHomeTasks to
        # settle them, pushing 0x279f and resetting the rows; a 25-unit exchange
        # then spends 2500 point and grants 20045. Every mutation has to survive
        # SIGKILL through cs_role_info (field 51), both task info commands and
        # cs_home_cirrus_info; claiming after the restart must still be allowed
        # and survive a second kill.
        home_account = account + "h33p"
        client = login(args.port, home_account)
        home_bag0 = dict(bag_items(client))
        home_own0, home_own_ok0 = home_task_info(client)
        home_bounty0, h_acc0, h_max0, home_bounty_ok0 = home_bounty_info(client)
        home_snap0 = role_snapshot(client)
        home_role_id = home_own0[0]["role_id"] if home_own0 else 0
        home_ger_uid = ger_row(client)[0]
        client.pushes.clear()
        home_own_start = home_task_operate(
            client, 1, 101, home_role_id, [home_ger_uid] * 3)
        home_own_push = next((p for p in client.pushes
                              if p.cmd == SC_HOME_TASK_INFO), None)
        client.pushes.clear()
        home_own_push_rows = []
        home_own_push_ok = False
        if home_own_push is not None:
            own_pr = Reader(home_own_push.payload)
            home_own_push_rows = [read_home_task_row(own_pr)
                                  for _ in range(own_pr.u16())]
            home_own_push_ok = own_pr.pos == len(own_pr.data)
        home_own_stop = home_task_operate(client, 3, 101, home_role_id, [])
        home_stop_push = next((p for p in client.pushes
                               if p.cmd == SC_HOME_TASK_INFO), None)
        client.pushes.clear()
        home_stop_push_rows = []
        home_stop_push_ok = False
        if home_stop_push is not None:
            stop_pr = Reader(home_stop_push.payload)
            home_stop_push_rows = [read_home_task_row(stop_pr)
                                   for _ in range(stop_pr.u16())]
            home_stop_push_ok = stop_pr.pos == len(stop_pr.data)
        home_own_103_start = home_task_operate(
            client, 1, 103, home_role_id, [home_ger_uid] * 3)
        client.pushes.clear()
        home_post_bounty = home_task_operate(client, 2, 102, home_role_id, [])
        home_post_push = next((p for p in client.pushes
                               if p.cmd == SC_HOME_TASK_INFO), None)
        client.pushes.clear()
        home_post_push_rows = []
        home_post_push_ok = False
        if home_post_push is not None:
            post_pr = Reader(home_post_push.payload)
            home_post_push_rows = [read_home_task_row(post_pr)
                                   for _ in range(post_pr.u16())]
            home_post_push_ok = post_pr.pos == len(post_pr.data)
        home_b1_start = home_task_operate(
            client, 1, 201, home_bounty0[0]["owner_role_id"], [home_ger_uid] * 3)
        home_b2_start = home_task_operate(
            client, 1, 202, home_bounty0[1]["owner_role_id"], [home_ger_uid] * 3)
        home_b1_stop = home_task_operate(client, 3, 201, home_role_id, [])
        home_fight, _, home_fight_ok = home_cirrus_fight(client, 1)
        home_produce = home_cirrus_operate(client, 1, 1, home_ger_uid)
        home_ex_before = home_exchange(client, 10, 15)
        home_own_mid, home_own_ok_mid = home_task_info(client)
        home_bounty_mid, h_acc_mid, h_max_mid, home_bounty_ok_mid = home_bounty_info(client)
        _, home_cirrus_mid, home_cirrus_ok_mid = home_cirrus_info(client, 0)
        home_row_mid = home_cirrus_mid[0] if home_cirrus_mid else {}
        home_snap_mid = role_snapshot(client)
        home_bag_mid = dict(bag_items(client))
        con = sqlite3.connect(args.db)
        db_home_point = con.execute(
            "SELECT homeland_point FROM homeland WHERE role_id = ?",
            (home_role_id,)).fetchone()
        db_home_tasks = con.execute(
            "SELECT COUNT(*) FROM home_task WHERE role_id = ?",
            (home_role_id,)).fetchone()[0]
        db_home_cirrus = con.execute(
            "SELECT COUNT(*) FROM home_cirrus WHERE role_id = ?",
            (home_role_id,)).fetchone()[0]
        db_home_row = con.execute(
            "SELECT is_win,timestamp,ger_id,cost_type FROM home_cirrus "
            "WHERE role_id = ? AND cirrus_index = 1",
            (home_role_id,)).fetchone()
        con.close()
        client.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute(
            "UPDATE home_task SET timeout = 1 WHERE role_id = ? AND "
            "template_id IN (103, 202)", (home_role_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, home_account)
        home_snap_kept0 = role_snapshot(client)
        client.pushes.clear()
        home_own_kept, home_own_ok_kept = home_task_info(client)
        home_own_settle_pushes = [Reader(p.payload).u32() for p in client.pushes
                                  if p.cmd == SC_ROLE_UPDATE_HOMELAND]
        client.pushes.clear()
        home_bounty_kept, h_acc_kept, h_max_kept, home_bounty_ok_kept = \
            home_bounty_info(client)
        home_bounty_settle_pushes = [Reader(p.payload).u32()
                                     for p in client.pushes
                                     if p.cmd == SC_ROLE_UPDATE_HOMELAND]
        home_point = (home_snap0["homeland_point"]
                      + home_own0[2]["point"] + home_bounty0[1]["point"])
        home_snap_settled = role_snapshot(client)
        client.pushes.clear()
        home_ex = home_exchange(client, 10, 15)
        home_ex_pushes = [Reader(p.payload).u32() for p in client.pushes
                          if p.cmd == SC_ROLE_UPDATE_HOMELAND]
        home_snap_after_ex = role_snapshot(client)
        home_bag_kept = dict(bag_items(client))
        _, home_cirrus_kept, home_cirrus_ok_kept = home_cirrus_info(client, 0)
        home_row_kept = home_cirrus_kept[0] if home_cirrus_kept else {}
        con = sqlite3.connect(args.db)
        db_home_point2 = con.execute(
            "SELECT homeland_point FROM homeland WHERE role_id = ?",
            (home_role_id,)).fetchone()
        db_own103 = con.execute(
            "SELECT state,assignee_id,owner_role_id,timeout,ger1,ger2,ger3 "
            "FROM home_task WHERE role_id = ? AND template_id = 103",
            (home_role_id,)).fetchone()
        db_bounty202 = con.execute(
            "SELECT state,assignee_id,owner_role_id,timeout FROM home_task "
            "WHERE role_id = ? AND template_id = 202",
            (home_role_id,)).fetchone()
        con.close()
        failures += not step(
            "家园 tasks/bounties, 家园点 and cirrus production survive "
            "SIGKILL (schema v51)",
            home_own_ok0 and home_bounty_ok0 and home_snap0["homeland_point"] == 0
            and [r["template_id"] for r in home_own0] == list(range(101, 108))
            and [r["template_id"] for r in home_bounty0] == list(range(201, 206))
            and all(r["state"] == 1 for r in home_own0)
            and all(r["state"] == 3 and r["timeout"] > 0
                    and r["role_id"] == r["owner_role_id"] for r in home_bounty0)
            and h_acc0 == 0 and h_max0 == 3
            and home_own_start == 1 and home_own_stop == 1
            and home_post_bounty == 1 and home_own_103_start == 1
            and home_b1_start == 1 and home_b2_start == 1 and home_b1_stop == 1
            and home_own_push_ok and len(home_own_push_rows) == 7
            and home_own_push_rows[0]["state"] == 2
            and home_own_push_rows[0]["ger_uids"] == [home_ger_uid] * 3
            and home_stop_push_ok and len(home_stop_push_rows) == 7
            and home_stop_push_rows[0]["state"] == 1
            and home_stop_push_rows[0]["timeout"] == 0
            and home_stop_push_rows[0]["ger_uids"] == []
            and home_post_push_ok and len(home_post_push_rows) == 7
            and home_post_push_rows[1]["state"] == 3
            and home_post_push_rows[1]["timeout"] > 0
            and home_post_push_rows[1]["ger_uids"] == []
            and home_fight == 1 and home_fight_ok
            and home_produce == 1 and home_ex_before == 2
            and home_own_ok_mid and home_bounty_ok_mid and home_cirrus_ok_mid
            and [r["state"] for r in home_own_mid]
            == [1, 3, 2, 1, 1, 1, 1]
            and home_own_mid[1]["role_id"] == home_role_id
            and home_own_mid[1]["timeout"] > 0
            and home_own_mid[2]["ger_uids"] == [home_ger_uid] * 3
            and [r["state"] for r in home_bounty_mid] == [3, 4, 3, 3, 3]
            and h_acc_mid == 1 and h_max_mid == 3
            and home_row_mid.get("is_win") == 1
            and home_row_mid.get("timestamp", 0) > 0
            and home_row_mid.get("ger_id") == home_ger_uid
            and home_row_mid.get("cost_type") == 1
            and home_snap_mid["homeland_point"] == home_snap0["homeland_point"]
            and home_bag_mid.get(20045, 0) == home_bag0.get(20045, 0)
            and db_home_point == (home_snap0["homeland_point"],)
            and db_home_tasks == 12 and db_home_cirrus == 8
            and db_home_row == (1, home_row_mid.get("timestamp"),
                                home_ger_uid, 1),
            f"own={home_own_start}/{home_own_stop}/{home_own_103_start} "
            f"post={home_post_bounty} "
            f"own_states={[r['state'] for r in home_own_mid]} "
            f"bounty={home_b1_start}/{home_b2_start}/{home_b1_stop} "
            f"states={[r['state'] for r in home_bounty_mid]} acc={h_acc_mid} "
            f"fight={home_fight}/{home_fight_ok} produce={home_produce} "
            f"ex_before={home_ex_before} "
            f"point={home_snap_mid['homeland_point']} "
            f"want={home_snap0['homeland_point']} db_point={db_home_point} "
            f"tasks={db_home_tasks} cirrus={db_home_cirrus} db_row={db_home_row} "
            f"row={home_row_mid.get('is_win')}/{home_row_mid.get('timestamp')}/"
            f"{home_row_mid.get('ger_id')}/{home_row_mid.get('cost_type')} "
            f"bag45={home_bag0.get(20045, 0)}->{home_bag_mid.get(20045, 0)}")

        failures += not step(
            "家园 timer settlement pushes 0x279f, resets own 103 / bounty 202 "
            "and funds a 25-unit exchange after SIGKILL",
            home_snap_kept0["homeland_point"] == home_snap0["homeland_point"]
            and home_snap_kept0["energy"] == home_snap_mid["energy"]
            and home_own_ok_kept
            and [r["state"] for r in home_own_kept]
            == [1, 3, 1, 1, 1, 1, 1]
            and home_own_kept[1]["timeout"] == home_own_mid[1]["timeout"]
            and home_own_kept[1]["ger_uids"] == []
            and home_own_kept[2]["timeout"] == 0
            and home_own_kept[2]["role_id"]
            == home_own_kept[2]["owner_role_id"]
            and home_own_kept[2]["ger_uids"] == []
            and home_own_settle_pushes == [home_point]
            and home_bounty_ok_kept and h_acc_kept == 0 and h_max_kept == 3
            and [r["state"] for r in home_bounty_kept] == [3, 3, 3, 3, 3]
            and home_bounty_kept[1]["timeout"] > 1
            and home_bounty_kept[1]["role_id"]
            == home_bounty_kept[1]["owner_role_id"]
            and home_bounty_kept[1]["ger_uids"] == []
            and home_bounty_settle_pushes == []
            and home_snap_settled["homeland_point"] == home_point
            and home_ex == 1 and home_ex_pushes == [home_point - 2500]
            and home_snap_after_ex["homeland_point"] == home_point - 2500
            and home_bag_kept.get(20045, 0) == home_bag0.get(20045, 0) + 25
            and db_home_point2 == (home_point - 2500,)
            and db_own103 == (1, home_role_id, home_role_id, 0, 0, 0, 0)
            and db_bounty202 is not None
            and db_bounty202[0] == 3
            and db_bounty202[1] == db_bounty202[2]
            and db_bounty202[3] > 1
            and home_cirrus_ok_kept
            and home_row_kept.get("is_win") == 1
            and home_row_kept.get("timestamp") == home_row_mid.get("timestamp")
            and home_row_kept.get("ger_id") == home_ger_uid
            and home_row_kept.get("cost_type") == 1,
            f"kept0={home_snap_kept0['homeland_point']} "
            f"own={[r['state'] for r in home_own_kept]} "
            f"own_pushes={home_own_settle_pushes} "
            f"bounty={[r['state'] for r in home_bounty_kept]} "
            f"bounty_pushes={home_bounty_settle_pushes} "
            f"point={home_snap_settled['homeland_point']} want={home_point} "
            f"ex={home_ex} ex_pushes={home_ex_pushes} "
            f"point_after_ex={home_snap_after_ex['homeland_point']} "
            f"db_point={db_home_point2} db_103={db_own103} "
            f"db_202={db_bounty202} "
            f"bag45={home_bag0.get(20045, 0)}->"
            f"{home_bag_kept.get(20045, 0)} "
            f"row={home_row_kept.get('is_win')}/{home_row_kept.get('timestamp')}/"
            f"{home_row_kept.get('ger_id')}/{home_row_kept.get('cost_type')}")

        home_claim = home_cirrus_operate(client, 3, 1, home_ger_uid)
        _, home_cirrus_claim, home_cirrus_ok_claim = home_cirrus_info(client, 0)
        home_claim_row = home_cirrus_claim[0] if home_cirrus_claim else {}
        client.close()
        server.kill()
        server.start()
        client = login(args.port, home_account)
        _, home_cirrus_final, home_cirrus_ok_final = home_cirrus_info(client, 0)
        home_final_row = home_cirrus_final[0] if home_cirrus_final else {}
        client.close()
        failures += not step(
            "家园 cirrus claim after a restart sets isWin 3 and survives a "
            "second SIGKILL",
            home_claim == 1 and home_cirrus_ok_claim
            and home_claim_row.get("is_win") == 3
            and home_claim_row.get("timestamp") == 0
            and home_claim_row.get("ger_id") == 0
            and home_cirrus_ok_final
            and home_final_row.get("is_win") == 3
            and home_final_row.get("timestamp") == 0
            and home_final_row.get("ger_id") == 0,
            f"claim={home_claim} claim_row={home_claim_row} "
            f"final={home_final_row}")

        print("phase 64: 成就 (xml/task type 3) evaluation and claim survive a SIGKILL")
        # 114 成就 reuses 0x4E87/0x4E89 and the existing `task` table (no schema
        # change). A fresh role starts with arena best rank 2000, which already
        # satisfies 2002 -> 20059 (名次达到 2000); 20060 (1500) stays in
        # progress, and the unmodelled 2201/409/2207/2224 rows report (2, 0).
        ach_tasks = task_table()
        ach_account = account + "ach114p"
        client = login(args.port, ach_account)
        client.pushes.clear()
        ach_info, ach_consumed = task_info(client)
        ach_rows = {tid: (status, value) for section in ach_info
                    for tid, status, value in section}
        formula_row = ach_rows.get(20031)
        ach_untouched = [tid for tid in (20044, 20056, 20049, 20180)
                         if ach_rows.get(tid) == (2, 0)]
        unmodelled_ok = len(ach_untouched) == 4
        failures += not step(
            "a fresh role reports 20059 claimable and honest achievement progress",
            ach_consumed and ach_rows.get(20059) == (3, 2000)
            and ach_rows.get(20060) == (2, 0)
            and ach_rows.get(20040) == (2, 1)
            and formula_row is not None and formula_row[0] == 2
            and 0 < formula_row[1] < 5000
            and unmodelled_ok
            and len(ach_info[2]) == sum(1 for row in ach_tasks.values()
                                        if row["type"] == 3),
            f"consumed={ach_consumed} len={len(ach_info[2])} "
            f"20059={ach_rows.get(20059)} 20060={ach_rows.get(20060)} "
            f"20040={ach_rows.get(20040)} 20031={formula_row} "
            f"unmodelled={ach_untouched}")

        claim_ach = task_operate(client, 2, 20059)
        repeat_ach = task_operate(client, 2, 20059)
        client.close()
        con = sqlite3.connect(args.db)
        ach_role_id = con.execute(
            "SELECT id FROM role WHERE name = ?", (ach_account,)).fetchone()
        ach_db = None
        if ach_role_id is not None:
            ach_db = con.execute(
                "SELECT status,value FROM task WHERE role_id=?1 AND task_id=20059",
                (ach_role_id[0],)).fetchone()
        con.close()
        failures += not step(
            "cs_task_operate pays 20059 once and writes the existing task row",
            claim_ach["type"] == ach_tasks[20059]["type"]
            and claim_ach["task_id"] == 20059
            and claim_ach["status"] == 4 and claim_ach["trailing"] == 0
            and [(kind, value) for kind, value, _ in claim_ach["rewards"]]
            == task_wire_rewards(ach_tasks[20059]["rewards"])
            and repeat_ach["status"] == 4 and repeat_ach["rewards"] == []
            and repeat_ach["trailing"] == 0
            and ach_db == (4, 2000),
            f"claim={claim_ach} repeat={repeat_ach} db={ach_db}")

        server.kill()
        server.start()
        client = login(args.port, ach_account)
        client.pushes.clear()
        ach_repeat_restart = task_operate(client, 2, 20059)
        ach_info_restart, ach_restart_ok = task_info(client)
        client.close()
        ach_rows_restart = {tid: (status, value)
                            for section in ach_info_restart
                            for tid, status, value in section}
        failures += not step(
            "the achievement claim survives a SIGKILL and is not paid twice",
            ach_restart_ok and ach_rows_restart.get(20059) == (4, 2000)
            and ach_repeat_restart["status"] == 4
            and ach_repeat_restart["rewards"] == []
            and ach_repeat_restart["trailing"] == 0,
            f"info={ach_rows_restart.get(20059)} "
            f"repeat={ach_repeat_restart}")

        print("phase 65: 查看他人信息 loads an offline target after SIGKILL")
        # 0x28B3/0x34D7/0x28CA/0x34D9 read another role's public team and role
        # compare panels. The target logs in once, is closed, and the server is
        # SIGKILLed; the viewer then has to ResolveHomeRole it back from
        # SQLite and answer the same records plus zero-filled unmodelled
        # sections and an empty frame for a missing role.
        view_target_account = account + "vo35t"
        view_account = account + "vo35v"
        view_target = login(args.port, view_target_account)
        view_target_snap = role_snapshot(view_target)
        view_target_id = view_target_snap["uid"]
        view_target.close()
        server.kill()
        server.start()
        viewer = login(args.port, view_account)
        viewer.pushes.clear()

        def read_team_view(cmd: int, role_id: int) -> dict:
            payload = (struct.pack(">IHB", role_id, 0, 0)
                       if cmd == CMD_GER_VIEW_OTHER else struct.pack(">I", role_id))
            response = viewer.call(cmd, payload)
            r = Reader(response.payload)
            out = {"cmd": response.cmd, "role_id": r.u32(), "name": r.string(),
                   "level": r.u16(), "power": r.u128(), "count": r.u16()}
            out["gers"] = [read_ger_record(r) for _ in range(out["count"])]
            swaps = r.u16()
            out["swaps"] = [(r.u64(), r.u8()) for _ in range(swaps)]
            out["consumed"] = r.pos == len(r.data)
            return out

        def read_compare_detail(role_id: int) -> dict:
            response = viewer.call(CMD_GER_VIEW_OTHER_DTL,
                                   struct.pack(">IHB", role_id, 0, 0))
            r = Reader(response.payload)
            out = {"cmd": response.cmd, "role_id": r.u32(), "name": r.string(),
                   "sex": r.u8(), "level": r.u16(), "power": r.u128()}
            out["gers"] = [read_ger_record(r) for _ in range(r.u16())]
            out["equips"] = r.u16()
            out["swaps"] = r.u16()
            out["lieutenants"] = r.u16()
            out["scalars"] = (r.u32(), r.u8(), r.u32(), r.u32(), r.u32())
            out["crystal_rows"] = r.u16()
            out["online_rows"] = r.u16()
            out["consumed"] = r.pos == len(r.data)
            return out

        vo_ger = read_team_view(CMD_GER_VIEW_OTHER, view_target_id)
        vo_team = read_team_view(CMD_TEAM_VIEW_OTHER, view_target_id)
        vo_dtl = read_compare_detail(view_target_id)
        vo_team_dtl = viewer.call(CMD_TEAM_VIEW_OTHER_DTL,
                                  struct.pack(">I", view_target_id))
        view_missing = 0x7FFFFFF1
        vo_missing = read_team_view(CMD_GER_VIEW_OTHER, view_missing)
        vo_missing_team = read_team_view(CMD_TEAM_VIEW_OTHER, view_missing)
        vo_missing_dtl = read_compare_detail(view_missing)
        viewer.close()
        failures += not step(
            "0x28B3/0x34D7 load the SIGKILLed target's role and starter from "
            "SQLite and 0x34D9 answers an empty body",
            vo_ger["cmd"] == 0x28B4 and vo_team["cmd"] == 0x34D8
            and vo_ger["role_id"] == view_target_id
            and vo_ger["name"] == view_target_snap["name"]
            and vo_ger["level"] == view_target_snap["level"]
            and vo_ger["count"] == 1 and vo_ger["swaps"] == []
            and vo_ger["consumed"]
            and vo_ger["gers"][0]["ger_id"] > 0
            and vo_ger["gers"][0]["type_id"] > 0
            and vo_ger["power"] == vo_ger["gers"][0]["fight_power"]
            and vo_team["role_id"] == vo_ger["role_id"]
            and vo_team["name"] == vo_ger["name"]
            and vo_team["level"] == vo_ger["level"]
            and vo_team["power"] == vo_ger["power"]
            and vo_team["gers"] == vo_ger["gers"]
            and vo_team["swaps"] == [] and vo_team["consumed"]
            and vo_team_dtl.cmd == 0x34DA and vo_team_dtl.payload == b"",
            f"target={view_target_id} name={vo_ger['name']} "
            f"want={view_target_snap['name']} lv={vo_ger['level']} "
            f"gers={vo_ger['count']} power={vo_ger['power']} "
            f"team={vo_team} team_dtl={vo_team_dtl.cmd}/{len(vo_team_dtl.payload)}")
        failures += not step(
            "0x28CA role compare detail survives the restart with the target "
            "ger rows and zero-filled unmodelled sections",
            vo_dtl["cmd"] == 0x28CB and vo_dtl["role_id"] == view_target_id
            and vo_dtl["name"] == vo_ger["name"] and vo_dtl["sex"] == 1
            and vo_dtl["level"] == vo_ger["level"]
            and vo_dtl["power"] == vo_ger["power"]
            and vo_dtl["gers"] == vo_ger["gers"]
            and vo_dtl["equips"] == 0 and vo_dtl["swaps"] == 0
            and vo_dtl["lieutenants"] == 0
            and vo_dtl["scalars"] == (0, 0, 0, 0, 0)
            and vo_dtl["crystal_rows"] == 0 and vo_dtl["online_rows"] == 0
            and vo_dtl["consumed"],
            f"detail={vo_dtl}")
        failures += not step(
            "both team commands and the role compare detail answer a "
            "well-formed empty frame for a missing role",
            vo_missing["cmd"] == 0x28B4
            and vo_missing_team["cmd"] == 0x34D8
            and vo_missing["role_id"] == view_missing
            and vo_missing_team["role_id"] == view_missing
            and vo_missing["name"] == "" and vo_missing_team["name"] == ""
            and vo_missing["level"] == 0 and vo_missing_team["level"] == 0
            and vo_missing["power"] == 0 and vo_missing_team["power"] == 0
            and vo_missing["count"] == 0 and vo_missing_team["count"] == 0
            and vo_missing["swaps"] == [] and vo_missing_team["swaps"] == []
            and vo_missing["consumed"] and vo_missing_team["consumed"]
            and vo_missing_dtl["cmd"] == 0x28CB
            and vo_missing_dtl["role_id"] == view_missing
            and vo_missing_dtl["name"] == "" and vo_missing_dtl["sex"] == 1
            and vo_missing_dtl["level"] == 0 and vo_missing_dtl["power"] == 0
            and vo_missing_dtl["gers"] == []
            and vo_missing_dtl["equips"] == 0 and vo_missing_dtl["swaps"] == 0
            and vo_missing_dtl["lieutenants"] == 0
            and vo_missing_dtl["scalars"] == (0, 0, 0, 0, 0)
            and vo_missing_dtl["crystal_rows"] == 0
            and vo_missing_dtl["online_rows"] == 0
            and vo_missing_dtl["consumed"],
            f"ger={vo_missing} team={vo_missing_team} dtl={vo_missing_dtl}")

        print("phase 66: 王者争霸基础帧 answer after SIGKILL")
        # M36 adds the three +1 packets PM_LayerKingRaceInterface and the
        # replay panel need: 0x3485 openclose, 0x3481 season info and 0x3496
        # fight-replay reload. They are read-only, so after a SIGKILL the same
        # account must still get the echoed open flag, the exact 11-byte empty
        # season and an empty 0x3497, and the deterministic knockout roster
        # from 0x348b must keep its 20 rows.
        race_account = account + "r2m36"
        race_client = login(args.port, race_account)
        race_client.pushes.clear()
        race_snap_before = role_snapshot(race_client)
        race_ko_before = race2_knockout(race_client, 3)
        race_oc_before = (race2_openclose(race_client, 1),
                          race2_openclose(race_client, 0))
        race_info_before = race2_info(race_client)
        race_rec_before = race2_get_fight_rec(race_client, 0x01020304)
        race_client.close()

        server.kill()
        server.start()
        race_client = login(args.port, race_account)
        race_client.pushes.clear()
        race_snap_after = role_snapshot(race_client)
        race_ko_after = race2_knockout(race_client, 3)
        race_oc_after = (race2_openclose(race_client, 1),
                         race2_openclose(race_client, 0))
        race_info_after = race2_info(race_client)
        race_rec_after = race2_get_fight_rec(race_client, 0x01020304)
        race_client.close()

        def race_rows_key(block: dict) -> list:
            return [(row["rec_id"], row["fight_type"],
                     [(f["role_id"], f["name"], f["level"]) for f in row["fighters"]])
                    for row in block["rows"]]

        race_state_same = (race_snap_before == race_snap_after
                           and race_ko_before["count"] == 20
                           and race_ko_after["count"] == 20
                           and race_ko_before["consumed"]
                           and race_ko_after["consumed"]
                           and race_rows_key(race_ko_after)
                           == race_rows_key(race_ko_before))
        race_info_empty = (
            race_info_after["cmd"] == 0x3482
            and race_info_after["size"] == 11
            and race_info_after["stage"] == 0
            and race_info_after["groups"] == 0
            and race_info_after["signup"] == 0
            and race_info_after["stage_flag"] == 0
            and race_info_after["fighters"] == 0
            and race_info_after["last_replay"] == 0
            and race_info_after["consumed"])
        failures += not step(
            "0x3485/0x3481/0x3496 keep answering after SIGKILL without "
            "touching the role or losing the 0x348b roster",
            race_state_same
            and race_oc_after == ((0x3486, b"\x01"), (0x3486, b"\x00"))
            and race_oc_before == race_oc_after
            and race_info_before == race_info_after
            and race_info_empty
            and race_rec_after == (0x3497, b"")
            and race_rec_before == race_rec_after,
            f"oc={race_oc_before}/{race_oc_after} "
            f"info={race_info_before}/{race_info_after} "
            f"rec={race_rec_before}/{race_rec_after} "
            f"ko={race_ko_before['count']}/{race_ko_after['count']} "
            f"snap_same={race_snap_before == race_snap_after} "
            f"rows_same={race_rows_key(race_ko_after) == race_rows_key(race_ko_before)}")

        print("phase 67: 公会成员权限/弹劾列表/申请列表 survive SIGKILL")
        # M37 adds three read-only TK_UnionManager commands (no schema change):
        # 0x3426 member power, 0x344c impeach list and 0x340f request list. A
        # fresh owner and member create/join a guild, then a SIGKILL must keep
        # the same responses for both re-logged accounts.
        guild37_owner_account = account + "g37o"
        guild37_member_account = account + "g37m"
        owner37 = login(args.port, guild37_owner_account)
        member37 = login(args.port, guild37_member_account)
        owner37_role = role_snapshot(owner37)["uid"]
        member37_role = role_snapshot(member37)["uid"]
        owner37.close()
        member37.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET gold = 1000000 WHERE id IN (?, ?)",
                    (owner37_role, member37_role))
        con.commit()
        con.close()
        server.start()
        owner37 = login(args.port, guild37_owner_account)
        member37 = login(args.port, guild37_member_account)
        guild37_name = "公会" + guild37_owner_account[-5:]
        guild37_raw = guild37_name.encode()
        guild37_created = Reader(owner37.call(
            CMD_FAMILY_CREATE,
            struct.pack(">H", len(guild37_raw)) + guild37_raw + bytes([0])).payload)
        guild37_status = guild37_created.u8()
        guild37_row = read_family_row(guild37_created)
        guild37_created.u32()
        guild37_id = guild37_row["familyID"]
        owner37_power0 = family_member_power(owner37)
        owner37_req0 = family_request_list(owner37)
        owner37_imp0 = family_impeach_list(owner37)
        guild37_joined = Reader(member37.call(
            CMD_FAMILY_REQUEST_JOIN, struct.pack(">I", guild37_id)).payload)
        guild37_join_status = guild37_joined.u8()
        guild37_join_flag = guild37_joined.u8()
        guild37_join_req = guild37_joined.u32()
        guild37_join_family = guild37_joined.u32()
        guild37_join_consumed = guild37_joined.pos == len(guild37_joined.data)
        member37_power0 = family_member_power(member37)
        owner37_req1 = family_request_list(owner37)
        member37_req1 = family_request_list(member37)
        owner37_imp1 = family_impeach_list(owner37)
        member37_imp1 = family_impeach_list(member37)
        owner37_hosted = family_member_power(owner37)
        owner37.close()
        member37.close()

        server.kill()
        server.start()
        owner37 = login(args.port, guild37_owner_account)
        member37 = login(args.port, guild37_member_account)
        owner37_power_kept = family_member_power(owner37)
        owner37_req_kept = family_request_list(owner37)
        owner37_imp_kept = family_impeach_list(owner37)
        member37_power_kept = family_member_power(member37)
        member37_req_kept = family_request_list(member37)
        member37_imp_kept = family_impeach_list(member37)
        owner37.close()
        member37.close()
        failures += not step(
            "M37 member power, impeachment list and request list match after SIGKILL",
            guild37_status == FAMILY_CREATE_OK and guild37_id > 0
            and guild37_join_status == FAMILY_JOIN_OK
            and guild37_join_flag == 1 and guild37_join_req == 0
            and guild37_join_family == guild37_id and guild37_join_consumed
            and owner37_power0 == ([1, 2, 3, 4, 5, 6, 7], True)
            and owner37_req0 == (0, 0, True)
            and owner37_imp0 == (1, [], True)
            and member37_power0 == ([], True)
            and owner37_req1 == (0, 0, True)
            and member37_req1 == (0, 0, True)
            and owner37_imp1 == (1, [member37_role], True)
            and member37_imp1 == (1, [member37_role], True)
            and owner37_hosted == ([1, 2, 3, 4, 5, 6, 7], True)
            and owner37_power_kept == owner37_power0
            and owner37_req_kept == owner37_req1
            and owner37_imp_kept == owner37_imp1
            and member37_power_kept == member37_power0
            and member37_req_kept == member37_req1
            and member37_imp_kept == member37_imp1,
            f"create={guild37_status}/{guild37_id} join={guild37_join_status}/"
            f"{guild37_join_flag}/{guild37_join_family}/{guild37_join_consumed} "
            f"owner_power={owner37_power0}->{owner37_power_kept} "
            f"member_power={member37_power0}->{member37_power_kept} "
            f"owner_req={owner37_req0}/{owner37_req1}->{owner37_req_kept} "
            f"member_req={member37_req1}->{member37_req_kept} "
            f"owner_imp={owner37_imp0}/{owner37_imp1}->{owner37_imp_kept} "
            f"member_imp={member37_imp1}->{member37_imp_kept}")

        print("phase 68: 公会管理写命令 (notice/slogan/title/kick/impeach) survive SIGKILL")
        # M38 adds five guild write handlers (no schema change): notice/slogan
        # edits, member title promotion/demotion/transfer, owner impeach and
        # kick. Reuse the phase 67 guild: mutate it through every command, then
        # SIGKILL and re-read both the wire frames and SQLite rows.
        owner38 = login(args.port, guild37_owner_account)
        member38 = login(args.port, guild37_member_account)
        owner38_role = role_snapshot(owner38)["uid"]
        member38_role = role_snapshot(member38)["uid"]
        notice38 = "notice38"
        slogan38 = "slogan38"
        n38_status, n38_value, n38_ok = family_change_notice(owner38, notice38)
        s38_status, s38_value, s38_ok = family_change_slogan(owner38, slogan38)
        denied38_notice, denied38_value, denied38_ok = family_change_notice(
            member38, "denied38")
        promote38, promote38_ok = family_change_member_power(
            owner38, member38_role, FAMILY_TITLE_VICE)
        vice38_power = family_member_power(member38)
        demote38, demote38_ok = family_change_member_power(
            owner38, member38_role, FAMILY_TITLE_MEMBER_REQUEST)
        member38_power = family_member_power(member38)
        member38_transfer, member38_transfer_ok = family_change_member_power(
            member38, owner38_role, FAMILY_TITLE_OWNER)
        impeach38, impeach38_ok = family_owner_impeach(member38)
        impeached38 = Reader(member38.call(CMD_FAMILY_INFO).payload)
        impeached38.u8()
        impeached38_family = read_family_row(impeached38)
        old38_power = family_member_power(owner38)
        new38_power = family_member_power(member38)
        transfer38_back, transfer38_back_ok = family_change_member_power(
            member38, owner38_role, FAMILY_TITLE_OWNER)
        restored38 = Reader(owner38.call(CMD_FAMILY_INFO).payload)
        restored38.u8()
        restored38_family = read_family_row(restored38)
        kick38_account = account + "g38k"
        kick38 = login(args.port, kick38_account)
        kick38_role = role_snapshot(kick38)["uid"]
        kick38.call(CMD_FAMILY_LEAVE)
        kick38_join = Reader(kick38.call(
            CMD_FAMILY_REQUEST_JOIN, struct.pack(">I", guild37_id)).payload)
        kick38_join_status = kick38_join.u8()
        kick38_status, kick38_row, kick38_ok = family_kick(owner38, kick38_role)
        kick38_power = family_member_power(kick38)
        kick38_no_union = Reader(kick38.call(CMD_FAMILY_INFO).payload).u8()
        owner38.close()
        member38.close()
        kick38.close()
        failures += not step(
            "M38 guild notice/slogan/title/transfer/impeach/kick apply before SIGKILL",
            n38_status == 0 and n38_value == notice38 and n38_ok
            and s38_status == 0 and s38_value == slogan38 and s38_ok
            and denied38_notice != 0 and denied38_value == "" and denied38_ok
            and promote38 == FAMILY_CHANGE_POWER_OK and promote38_ok
            and vice38_power == ([2, 4], True)
            and demote38 == FAMILY_CHANGE_POWER_OK and demote38_ok
            and member38_power == ([], True)
            and member38_transfer != FAMILY_CHANGE_POWER_OK
            and member38_transfer_ok
            and impeach38 == FAMILY_IMPEACH_OK and impeach38_ok
            and impeached38_family["ownerRole"] == member38_role
            and any(m["roleID"] == member38_role
                    and m["familyTitle"] == FAMILY_TITLE_OWNER
                    for m in impeached38_family["members"])
            and old38_power == ([], True)
            and new38_power == ([1, 2, 3, 4, 5, 6, 7], True)
            and transfer38_back == FAMILY_CHANGE_POWER_OK and transfer38_back_ok
            and restored38_family["ownerRole"] == owner38_role
            and restored38_family["notice"] == notice38
            and restored38_family["slogan"] == slogan38
            and kick38_join_status == FAMILY_JOIN_OK
            and kick38_status == 0 and kick38_ok and kick38_row is not None
            and kick38_row["curNum"] == 2
            and sorted(m["roleID"] for m in kick38_row["members"])
            == sorted([owner38_role, member38_role])
            and kick38_power == ([], True) and kick38_no_union == 1,
            f"notice={n38_status}/{n38_value!r}/{n38_ok} "
            f"slogan={s38_status}/{s38_value!r}/{s38_ok} "
            f"denied={denied38_notice}/{denied38_value!r}/{denied38_ok} "
            f"title={promote38}/{vice38_power}/{demote38}/{member38_power} "
            f"member_transfer={member38_transfer}/{member38_transfer_ok} "
            f"impeach={impeach38}/{impeach38_ok} "
            f"impeached_owner={impeached38_family['ownerRole']} "
            f"powers={old38_power}/{new38_power} transfer_back="
            f"{transfer38_back}/{transfer38_back_ok} "
            f"restored={restored38_family['ownerRole']}/"
            f"{restored38_family['notice']!r}/{restored38_family['slogan']!r} "
            f"kick={kick38_join_status}/{kick38_status}/{kick38_ok} "
            f"row={None if kick38_row is None else kick38_row['curNum']} "
            f"kicked_power={kick38_power} kicked_no_union={kick38_no_union}")

        server.kill()
        server.start()
        owner38 = login(args.port, guild37_owner_account)
        member38 = login(args.port, guild37_member_account)
        kick38 = login(args.port, kick38_account)
        kept38 = Reader(owner38.call(CMD_FAMILY_INFO).payload)
        kept38.u8()
        kept38_family = read_family_row(kept38)
        kept38_owner_power = family_member_power(owner38)
        kept38_member_power = family_member_power(member38)
        kept38_kick_power = family_member_power(kick38)
        kept38_kick_no_union = Reader(kick38.call(CMD_FAMILY_INFO).payload).u8()
        owner38.close()
        member38.close()
        kick38.close()
        con = sqlite3.connect(args.db)
        db38_guild = con.execute(
            "SELECT owner_role_id,notice,slogan FROM guild WHERE id = ?",
            (guild37_id,)).fetchone()
        db38_members = sorted(con.execute(
            "SELECT role_id,title FROM guild_member WHERE guild_id = ?",
            (guild37_id,)).fetchall())
        con.close()
        failures += not step(
            "M38 guild edits, owner transfer and kick survive SIGKILL",
            kept38_family["ownerRole"] == owner38_role
            and kept38_family["ownerName"] == guild37_owner_account
            and kept38_family["notice"] == notice38
            and kept38_family["slogan"] == slogan38
            and kept38_family["curNum"] == 2
            and sorted(m["roleID"] for m in kept38_family["members"])
            == sorted([owner38_role, member38_role])
            and kept38_owner_power == ([1, 2, 3, 4, 5, 6, 7], True)
            and kept38_member_power == ([], True)
            and kept38_kick_power == ([], True)
            and kept38_kick_no_union == 1
            and db38_guild == (owner38_role, notice38, slogan38)
            and db38_members == [(owner38_role, FAMILY_TITLE_OWNER),
                                 (member38_role, 0)],
            f"owner={kept38_family['ownerRole']}/{kept38_family['ownerName']} "
            f"notice={kept38_family['notice']!r} slogan={kept38_family['slogan']!r} "
            f"cur={kept38_family['curNum']} "
            f"members={[m['roleID'] for m in kept38_family['members']]} "
            f"powers={kept38_owner_power}/{kept38_member_power}/"
            f"{kept38_kick_power} kick_no_union={kept38_kick_no_union} "
            f"db_guild={db38_guild} db_members={db38_members}")

        print("phase 69: 公会申请/搜索/日志/邀请 (M39) survive SIGKILL")
        # M39 adds six guild application/search/log helpers (no schema change).
        # Reuse the M38 guild and a fresh guild-less applicant, then verify the
        # admitted member row and search reply after SIGKILL.
        owner39 = login(args.port, guild37_owner_account)
        member39 = login(args.port, guild37_member_account)
        applicant39_account = account + "g39p"
        applicant39 = login(args.port, applicant39_account)
        owner39_role = role_snapshot(owner39)["uid"]
        member39_role = role_snapshot(member39)["uid"]
        applicant39_role = role_snapshot(applicant39)["uid"]
        applicant39.call(CMD_FAMILY_LEAVE)
        log39 = family_get_log_list(owner39)
        search39_status, search39_rows, search39_ok = family_search_by_name(
            applicant39, guild37_name)
        search39_row = next((row for row in search39_rows
                             if row["familyID"] == guild37_id), None)
        miss39_status, miss39_rows, miss39_ok = family_search_by_name(
            applicant39, "no-such-guild-39")
        invite39_status, invite39_ok = family_invite_request(
            owner39, applicant39_role)
        invite39_self, invite39_self_ok = family_invite_request(
            owner39, owner39_role)
        cancel39_status, cancel39_flag, cancel39_fid, cancel39_ok = (
            family_cancel_join(applicant39, guild37_id))
        refuse39_status, refuse39_extra, refuse39_ok = family_refuse_join(
            owner39, applicant39_role)
        member_agree39, member_agree39_row, member_agree39_ok = (
            family_agree_join(member39, applicant39_role))
        agree39_status, agree39_row, agree39_ok = family_agree_join(
            owner39, applicant39_role)
        app39_home = Reader(applicant39.call(CMD_FAMILY_INFO).payload)
        app39_no_union = app39_home.u8()
        app39_family = read_family_row(app39_home)
        app39_home.u32()
        owner39.close()
        member39.close()
        applicant39.close()
        failures += not step(
            "M39 search/log/invite/refuse/cancel/agree apply before SIGKILL",
            log39 and search39_status == 1 and search39_ok
            and search39_row is not None and search39_row["name"] == guild37_name
            and search39_row["curNum"] == 2 and search39_row["ownerRole"] == owner39_role
            and search39_row["notice"] == "notice38"
            and search39_row["slogan"] == "slogan38"
            and miss39_status == 1 and miss39_rows == [] and miss39_ok
            and invite39_status == 0 and invite39_ok
            and invite39_self != 0 and invite39_self_ok
            and cancel39_status == 0 and cancel39_flag == 1
            and cancel39_fid == guild37_id and cancel39_ok
            and refuse39_status == 0 and refuse39_extra == 0 and refuse39_ok
            and member_agree39 != 0 and member_agree39_row is None
            and member_agree39_ok
            and agree39_status == 0 and agree39_ok and agree39_row is not None
            and agree39_row["curNum"] == 3
            and {m["roleID"]: m["familyTitle"] for m in agree39_row["members"]}
            == {owner39_role: FAMILY_TITLE_OWNER,
                member39_role: 0, applicant39_role: 0}
            and app39_no_union == 0 and app39_family["familyID"] == guild37_id
            and app39_family["curNum"] == 3,
            f"log={log39} search={search39_status}/{search39_row}/"
            f"{miss39_status}/{miss39_rows}/{search39_ok}/{miss39_ok} "
            f"invite={invite39_status}/{invite39_self}/{invite39_ok}/"
            f"{invite39_self_ok} cancel={cancel39_status}/{cancel39_flag}/"
            f"{cancel39_fid}/{cancel39_ok} refuse={refuse39_status}/"
            f"{refuse39_extra}/{refuse39_ok} member_agree={member_agree39}/"
            f"{member_agree39_row}/{member_agree39_ok} agree={agree39_status}/"
            f"{agree39_ok}/"
            f"{None if agree39_row is None else agree39_row['curNum']} "
            f"app={app39_no_union}/{app39_family['familyID']}/"
            f"{app39_family['curNum']}")

        server.kill()
        server.start()
        owner39 = login(args.port, guild37_owner_account)
        member39 = login(args.port, guild37_member_account)
        applicant39 = login(args.port, applicant39_account)
        kept39 = Reader(owner39.call(CMD_FAMILY_INFO).payload)
        kept39.u8()
        kept39_family = read_family_row(kept39)
        kept39_log = family_get_log_list(owner39)
        kept39_search_status, kept39_rows, kept39_search_ok = (
            family_search_by_name(applicant39, guild37_name))
        kept39_app = Reader(applicant39.call(CMD_FAMILY_INFO).payload)
        kept39_no_union = kept39_app.u8()
        kept39_app_family = read_family_row(kept39_app)
        kept39_app.u32()
        owner39.close()
        member39.close()
        applicant39.close()
        con = sqlite3.connect(args.db)
        db39_members = sorted(con.execute(
            "SELECT role_id,title FROM guild_member WHERE guild_id = ?",
            (guild37_id,)).fetchall())
        con.close()
        failures += not step(
            "M39 admitted guild member and search reply survive SIGKILL",
            kept39_family["curNum"] == 3
            and sorted(m["roleID"] for m in kept39_family["members"])
            == sorted([owner39_role, member39_role, applicant39_role])
            and kept39_log and kept39_search_status == 1 and kept39_search_ok
            and any(row["familyID"] == guild37_id and row["curNum"] == 3
                    for row in kept39_rows)
            and kept39_no_union == 0
            and kept39_app_family["familyID"] == guild37_id
            and kept39_app_family["curNum"] == 3
            and db39_members == [(owner39_role, FAMILY_TITLE_OWNER),
                                 (member39_role, 0),
                                 (applicant39_role, 0)],
            f"cur={kept39_family['curNum']} members="
            f"{[m['roleID'] for m in kept39_family['members']]} log={kept39_log} "
            f"search={kept39_search_status}/{kept39_rows}/{kept39_search_ok} "
            f"app={kept39_no_union}/{kept39_app_family['familyID']}/"
            f"{kept39_app_family['curNum']} db={db39_members}")

        print("phase 70: StoneWar 基础信息帧 (M40) answer before and after SIGKILL")
        # M40 adds cs_stone_info (0x2A95 -> 0x2A96), a read-only default frame
        # shared by PM_StoneWarData and PM_StoneWarInterface. The frame must be
        # byte-identical and fully consumed after a SIGKILL without changing
        # the role row.
        stone_account = account + "s40"
        stone_client = login(args.port, stone_account)
        stone_client.pushes.clear()
        stone_snap_before = role_snapshot(stone_client)
        stone_before, stone_before_ok = stone_info(stone_client)
        stone_client.close()

        server.kill()
        server.start()
        stone_client = login(args.port, stone_account)
        stone_client.pushes.clear()
        stone_snap_after = role_snapshot(stone_client)
        stone_after, stone_after_ok = stone_info(stone_client)
        stone_client.close()
        stone_expected = {
            "isopen": 0,
            "protect_end": 0,
            "rest_attack": 0,
            "max_attack": 0,
            "next_rest": 0,
            "rest_protect": 0,
            "chips": [],
            "ten_unlock": 0,
        }
        failures += not step(
            "M40 cs_stone_info returns the same full default frame after SIGKILL",
            stone_before == stone_expected and stone_after == stone_expected
            and stone_before_ok and stone_after_ok
            and stone_snap_before == stone_snap_after,
            f"before={stone_before}/{stone_before_ok} "
            f"after={stone_after}/{stone_after_ok} "
            f"snap_same={stone_snap_before == stone_snap_after}")

        print("phase 71: ItemManager 装备升/降装 (M41) survives SIGKILL")
        equip41_account = account + "e41"
        equip41 = login(args.port, equip41_account)
        equip41_ger, _, _, _ = ger_row(equip41)
        equip41_initial = item_equips(equip41)
        down41_status, down41_ger, down41_pos, down41_ok = item_down_equip(
            equip41, equip41_ger, FORMATION_GEM_POS)
        equip41_after_down = item_equips(equip41)
        equip41.close()
        failures += not step(
            "M41 down_equip clears the formation gem slot before SIGKILL",
            len(equip41_initial) == 1
            and equip41_initial[0]["item_id"] == FORMATION_GEM
            and equip41_initial[0]["ger_id"] == equip41_ger
            and equip41_initial[0]["pos"] == FORMATION_GEM_POS
            and down41_status == 1 and down41_ger == equip41_ger
            and down41_pos == FORMATION_GEM_POS and down41_ok
            and equip41_after_down == [],
            f"initial={equip41_initial} down={down41_status}/{down41_ger}/"
            f"{down41_pos}/{down41_ok} after={equip41_after_down}")

        server.kill()
        server.start()
        equip41 = login(args.port, equip41_account)
        equip41_kept_down = item_equips(equip41)
        equip41_bag = dict(bag_items(equip41))
        up41_status, up41_ger, up41_pos, up41_item, up41_ok = item_up_equip(
            equip41, equip41_ger, FORMATION_GEM_POS, FORMATION_GEM, equip41_ger)
        equip41_after_up = item_equips(equip41)
        equip41.close()
        con = sqlite3.connect(args.db)
        equip41_role_id, equip41_db_after_up = con.execute(
            "SELECT r.id, (SELECT COUNT(*) FROM item_equip e WHERE e.role_id = r.id) "
            "FROM role r WHERE r.name = ?", (equip41_account,)).fetchone()
        con.close()
        failures += not step(
            "M41 unequipped gem stays down across SIGKILL and up_equip persists it",
            equip41_kept_down == []
            and equip41_bag.get(FORMATION_GEM, 0) > 0
            and up41_status == 1 and up41_ger == equip41_ger
            and up41_pos == FORMATION_GEM_POS and up41_item == FORMATION_GEM
            and up41_ok
            and len(equip41_after_up) == 1
            and equip41_after_up[0]["item_id"] == FORMATION_GEM
            and equip41_after_up[0]["ger_id"] == equip41_ger
            and equip41_after_up[0]["pos"] == FORMATION_GEM_POS
            and equip41_db_after_up == 1,
            f"kept_down={equip41_kept_down} bag={equip41_bag.get(FORMATION_GEM)} "
            f"up={up41_status}/{up41_ger}/{up41_pos}/{up41_item}/{up41_ok} "
            f"after_up={equip41_after_up} db_rows={equip41_db_after_up} "
            f"role={equip41_role_id}")

        server.kill()
        server.start()
        equip41 = login(args.port, equip41_account)
        equip41_final = item_equips(equip41)
        equip41.close()
        con = sqlite3.connect(args.db)
        equip41_db_final = con.execute(
            "SELECT role_id,item_id,ger_id,pos FROM item_equip WHERE role_id = ?",
            (equip41_role_id,)).fetchall()
        con.close()
        failures += not step(
            "M41 equipped gem and item_equip row survive a second SIGKILL",
            len(equip41_final) == 1
            and equip41_final[0]["item_id"] == FORMATION_GEM
            and equip41_final[0]["ger_id"] == equip41_ger
            and equip41_final[0]["pos"] == FORMATION_GEM_POS
            and equip41_db_final ==
            [(equip41_role_id, FORMATION_GEM, equip41_ger, FORMATION_GEM_POS)],
            f"final={equip41_final} db={equip41_db_final}")

        # v50 -> v52: a copy with the new home tables/column and item_equip
        # removed and user_version rewound to 50 must migrate back to 52 without
        # touching the existing homeland rows; the new column defaults to 0.
        server.stop()
        v50_path = args.db + ".v50"
        if os.path.exists(v50_path):
            os.remove(v50_path)
        src = sqlite3.connect(args.db)
        dst = sqlite3.connect(v50_path)
        src.backup(dst)
        src.close()
        dst.execute("DROP TABLE home_task")
        dst.execute("DROP TABLE home_cirrus")
        dst.execute("DROP TABLE item_equip")
        dst.execute("ALTER TABLE homeland DROP COLUMN homeland_point")
        old_homeland = dst.execute(
            "SELECT role_id,stage,win_rate FROM homeland ORDER BY role_id").fetchall()
        dst.execute("PRAGMA user_version = 50")
        dst.commit()
        dst.close()
        server.db = v50_path
        server.start()
        server.stop()
        con = sqlite3.connect(v50_path)
        version50 = con.execute("PRAGMA user_version").fetchone()[0]
        tables50 = {row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type = 'table'")}
        columns50 = {row[1] for row in con.execute("PRAGMA table_info(homeland)")}
        new_homeland = con.execute(
            "SELECT role_id,stage,win_rate FROM homeland ORDER BY role_id").fetchall()
        points50 = [row[0] for row in con.execute("SELECT homeland_point FROM homeland")]
        con.close()
        os.remove(v50_path)
        server.db = args.db
        failures += not step(
            "a v50 database migrates to v52 with the homeland_point column "
            "and home_task/home_cirrus/item_equip tables",
            version50 == SCHEMA_VERSION
            and {"home_task", "home_cirrus", "item_equip"} <= tables50
            and "homeland_point" in columns50
            and new_homeland == old_homeland
            and len(points50) == len(old_homeland)
            and all(point == 0 for point in points50),
            f"version={version50} "
            f"tables={sorted(tables50 & {'home_task','home_cirrus','item_equip'})} "
            f"columns={sorted(columns50)} homeland_changed="
            f"{new_homeland != old_homeland} points={set(points50)}")

        # v51 -> v52: item_equip did not exist before M41. Dropping it and
        # rewinding user_version to 51 must recreate the table and seed the
        # formation gem onto each role's first spirit (the old implicit MVP
        # behavior), without disturbing existing roles/items.
        server.stop()
        v51_path = args.db + ".v51"
        if os.path.exists(v51_path):
            os.remove(v51_path)
        src = sqlite3.connect(args.db)
        dst = sqlite3.connect(v51_path)
        src.backup(dst)
        src.close()
        dst.execute("DROP TABLE item_equip")
        legacy_gems = dst.execute(
            "SELECT i.role_id, i.item_id, "
            "(SELECT g.id FROM ger g WHERE g.role_id=i.role_id ORDER BY g.id LIMIT 1), "
            "33 FROM item i WHERE i.item_id=3503 AND i.count>0 AND EXISTS "
            "(SELECT 1 FROM ger g WHERE g.role_id=i.role_id) ORDER BY i.role_id"
        ).fetchall()
        roles_before = dst.execute(
            "SELECT id,name,level,gold,diamond FROM role ORDER BY id").fetchall()
        dst.execute("PRAGMA user_version = 51")
        dst.commit()
        dst.close()
        server.db = v51_path
        server.start()
        server.stop()
        con = sqlite3.connect(v51_path)
        version51 = con.execute("PRAGMA user_version").fetchone()[0]
        tables51 = {row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type = 'table'")}
        seeded_gems = con.execute(
            "SELECT role_id,item_id,ger_id,pos FROM item_equip "
            "ORDER BY role_id,item_id").fetchall()
        roles_after = con.execute(
            "SELECT id,name,level,gold,diamond FROM role ORDER BY id").fetchall()
        con.close()
        os.remove(v51_path)
        server.db = args.db
        failures += not step(
            "a v51 database migrates to v52 with item_equip seeded for legacy "
            "formation gems",
            version51 == SCHEMA_VERSION
            and "item_equip" in tables51
            and seeded_gems == legacy_gems
            and len(seeded_gems) >= 1
            and roles_after == roles_before,
            f"version={version51} has_table={'item_equip' in tables51} "
            f"seeded={seeded_gems} expected={legacy_gems} "
            f"roles_kept={roles_after == roles_before}")

        print("phase 72: 好友推荐列表帧 (M42) answer before and after SIGKILL")
        # M42 turns cs_friend_get_add_list (0x2dba) from an unread stub into
        # the 2-byte parseExploreFriend empty-list frame. It is read-only, so
        # the same bytes must come back after SIGKILL and the role snapshot
        # must not move.
        add42_account = account + "fa42"
        server.start()
        add42 = login(args.port, add42_account)
        add42.pushes.clear()
        add42_snap_before = role_snapshot(add42)
        add42_count_before, add42_rows_before, add42_ok_before = friend_add_list(add42)
        add42.close()

        server.kill()
        server.start()
        add42 = login(args.port, add42_account)
        add42.pushes.clear()
        add42_snap_after = role_snapshot(add42)
        add42_count_after, add42_rows_after, add42_ok_after = friend_add_list(add42)
        add42.close()
        failures += not step(
            "M42 cs_friend_get_add_list returns the same empty list after SIGKILL",
            add42_count_before == 0 and add42_rows_before == [] and add42_ok_before
            and add42_count_after == 0 and add42_rows_after == [] and add42_ok_after
            and add42_snap_before == add42_snap_after,
            f"before={add42_count_before}/{add42_rows_before}/{add42_ok_before} "
            f"after={add42_count_after}/{add42_rows_after}/{add42_ok_after} "
            f"snap_same={add42_snap_before == add42_snap_after}")

        print("phase 73: 好友搜索帧 (M43) before and after SIGKILL")
        # M43 turns cs_friend_explore (0x2dc8) into a read-only name search over
        # persisted roles. Reuse the M42 role as the target, then verify the
        # matching row and a miss stay stable across a SIGKILL without moving
        # the searcher's role snapshot.
        target43_account = add42_account
        target43 = login(args.port, target43_account)
        target43_snap = role_snapshot(target43)
        target43.close()
        exp43_account = account + "fe43"
        exp43 = login(args.port, exp43_account)
        exp43.pushes.clear()
        exp43_snap_before = role_snapshot(exp43)
        exp43_count_before, exp43_rows_before, exp43_ok_before = friend_explore(
            exp43, target43_account)
        miss43_count_before, miss43_rows_before, miss43_ok_before = friend_explore(
            exp43, target43_account + "_no_such_name")
        exp43.close()

        server.kill()
        server.start()
        exp43 = login(args.port, exp43_account)
        exp43.pushes.clear()
        exp43_snap_after = role_snapshot(exp43)
        exp43_count_after, exp43_rows_after, exp43_ok_after = friend_explore(
            exp43, target43_account)
        miss43_count_after, miss43_rows_after, miss43_ok_after = friend_explore(
            exp43, target43_account + "_no_such_name")
        exp43.close()
        exp43_row = exp43_rows_before[0] if len(exp43_rows_before) == 1 else None
        failures += not step(
            "M43 cs_friend_explore returns the matching role before and after SIGKILL",
            exp43_count_before == 1 and exp43_ok_before
            and exp43_row is not None
            and exp43_row["roleID"] == target43_snap["uid"]
            and exp43_row["name"] == target43_account
            and exp43_row["level"] == target43_snap["level"]
            and exp43_row["canAdd"] == 0
            and exp43_count_after == 1 and exp43_ok_after
            and exp43_rows_after == exp43_rows_before
            and miss43_count_before == 0 and miss43_rows_before == []
            and miss43_ok_before and miss43_count_after == 0
            and miss43_rows_after == [] and miss43_ok_after
            and exp43_snap_before == exp43_snap_after,
            f"before={exp43_count_before}/{exp43_rows_before}/{exp43_ok_before} "
            f"after={exp43_count_after}/{exp43_rows_after}/{exp43_ok_after} "
            f"miss={miss43_count_before}/{miss43_rows_before}/{miss43_ok_before}/"
            f"{miss43_count_after}/{miss43_rows_after}/{miss43_ok_after} "
            f"snap_same={exp43_snap_before == exp43_snap_after}")

        print("phase 74: 王者Boss折扣券信息帧 (M44) before and after SIGKILL")
        # M44 turns cs_titleboss_discount_ticket_info (0x4895) into a read-only
        # empty-list frame. Check the same 8-byte reply after a SIGKILL and
        # that the caller's role snapshot is untouched.
        ticket44_account = account + "tb44"
        server.start()
        ticket44 = login(args.port, ticket44_account)
        ticket44.pushes.clear()
        ticket44_snap_before = role_snapshot(ticket44)
        scalar44_before, active44_before, used44_before, ticket44_ok_before = (
            titleboss_discount_ticket_info(ticket44, 0))
        ticket44.close()

        server.kill()
        server.start()
        ticket44 = login(args.port, ticket44_account)
        ticket44.pushes.clear()
        ticket44_snap_after = role_snapshot(ticket44)
        scalar44_after, active44_after, used44_after, ticket44_ok_after = (
            titleboss_discount_ticket_info(ticket44, 0))
        ticket44.close()
        failures += not step(
            "M44 cs_titleboss_discount_ticket_info returns the same empty frame after SIGKILL",
            scalar44_before == 0 and active44_before == [] and used44_before == []
            and ticket44_ok_before
            and scalar44_after == 0 and active44_after == [] and used44_after == []
            and ticket44_ok_after
            and ticket44_snap_before == ticket44_snap_after,
            f"before={scalar44_before}/{active44_before}/{used44_before}/"
            f"{ticket44_ok_before} after={scalar44_after}/{active44_after}/"
            f"{used44_after}/{ticket44_ok_after} "
            f"snap_same={ticket44_snap_before == ticket44_snap_after}")

        print("phase 75: 拳动信息帧 (M45) before and after SIGKILL")
        # M45 turns cs_punch_info (0x5CF9) into a read-only closed-event frame.
        # Check the same 13-byte reply after a SIGKILL and that the caller's
        # role snapshot is untouched.
        punch45_account = account + "pn45"
        server.start()
        punch45 = login(args.port, punch45_account)
        punch45.pushes.clear()
        punch45_snap_before = role_snapshot(punch45)
        punch45_before = punch_info(punch45)
        punch45.close()

        server.kill()
        server.start()
        punch45 = login(args.port, punch45_account)
        punch45.pushes.clear()
        punch45_snap_after = role_snapshot(punch45)
        punch45_after = punch_info(punch45)
        punch45.close()
        failures += not step(
            "M45 cs_punch_info returns the same closed-event frame after SIGKILL",
            punch45_before == (0, 0, 0, [], [], True)
            and punch45_after == punch45_before
            and punch45_snap_before == punch45_snap_after,
            f"before={punch45_before} after={punch45_after} "
            f"snap_same={punch45_snap_before == punch45_snap_after}")

        print("phase 76: 404 active-task refresh survives SIGKILL")
        # A type-2 refresh while a task is active must charge 1000 金币 and
        # replace that task with the next eligible row; the new active task and
        # sequence survive SIGKILL while the guild counters stay unchanged.
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("DELETE FROM guild_member")
        con.execute("DELETE FROM guild")
        con.execute("DELETE FROM role_daily WHERE role_id = ?", (role_id,))
        con.execute(
            "DELETE FROM task WHERE role_id = ? AND task_id BETWEEN 61001 AND 64001",
            (role_id,))
        con.execute(
            "UPDATE role SET gold = 100000, diamond = 1000, worship_task_id = 0,"
            " worship_seq = 0, worship_task_fought = 0, worship_fight_reward = 0"
            " WHERE id = ?", (role_id,))
        con.commit()
        con.close()
        server.start()
        client = login(args.port, account)
        gname = ("膜拜R" + account[:5]).encode()
        cbody = struct.pack(">H", len(gname)) + gname + bytes([1])
        created = Reader(client.call(CMD_FAMILY_CREATE, cbody).payload)
        create_status = created.u8()
        guild = read_family_row(created)
        created.u32()
        guild_id = guild["familyID"]
        w1 = family_worship(client, 1)
        before = role_snapshot(client)
        w2 = family_worship(client, 2)
        after = role_snapshot(client)
        rows, rows_ok = task_info(client)
        rows = rows[4]
        info = family_worship_info(client)
        client.close()
        server.kill()
        server.start()
        client = login(args.port, account)
        info_kept = family_worship_info(client)
        rows_kept, _ = task_info(client)
        rows_kept = rows_kept[4]
        con = sqlite3.connect(args.db)
        role_kept = con.execute(
            "SELECT worship_task_id,worship_seq,worship_task_fought,"
            "worship_fight_reward,gold FROM role WHERE id = ?",
            (role_id,)).fetchone()
        guild_kept = con.execute(
            "SELECT worship_times,worship_reward FROM guild WHERE id = ?",
            (guild_id,)).fetchone()
        con.close()
        client.close()
        failures += not step(
            "404 active-task refresh costs 1000 金币, replaces 61001 with 61002 "
            "and survives SIGKILL",
            create_status == FAMILY_CREATE_OK and guild_id > 0
            and w1 == {"type": 1, "result": 1, "task_id": 61001,
                       "consumed": True}
            and w2 == {"type": 2, "result": 1, "task_id": 61002,
                       "consumed": True}
            and after["coin"] == before["coin"] - 1000
            and after["gold"] == before["gold"]
            and rows == [(61002, 3, 1)] and rows_ok
            and info == (1, 1, 5, True)
            and info_kept == (1, 1, 5, True)
            and rows_kept == [(61002, 3, 1)]
            and role_kept == (61002, 2, 0, 0, 99000)
            and guild_kept == (1, 5),
            f"create={create_status} guild={guild_id} w1={w1} w2={w2} "
            f"coin={before['coin']}->{after['coin']} "
            f"rows={rows}/{rows_kept} info={info}/{info_kept} "
            f"role={role_kept} guild={guild_kept}")

        print("phase 77: M46b-3 真实布阵槽位 + 6v6 world 入口 (schema v53)")
        # 77a. v52 -> v53: role_formation table is recreated and seeded from
        # the old MVP roster order (first six spirits per role).
        server.stop()
        v52_path = args.db + ".v52"
        for suffix in ("", "-wal", "-shm"):
            if os.path.exists(v52_path + suffix):
                os.remove(v52_path + suffix)
        src = sqlite3.connect(args.db)
        dst = sqlite3.connect(v52_path)
        src.backup(dst)
        src.close()
        expected_form = dst.execute(
            "SELECT g.role_id, "
            "(SELECT COUNT(*) FROM ger g2 WHERE g2.role_id=g.role_id AND g2.id<=g.id), "
            "g.id FROM ger g WHERE "
            "(SELECT COUNT(*) FROM ger g2 WHERE g2.role_id=g.role_id AND g2.id<=g.id) <= 6 "
            "ORDER BY g.role_id, 2").fetchall()
        dst.execute("DROP TABLE role_formation")
        dst.execute("PRAGMA user_version = 52")
        dst.commit()
        dst.close()
        server.db = v52_path
        server.start()
        server.stop()
        con = sqlite3.connect(v52_path)
        version52 = con.execute("PRAGMA user_version").fetchone()[0]
        tables53 = {row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type = 'table'")}
        seeded_form = con.execute(
            "SELECT role_id,pos,ger_id FROM role_formation ORDER BY role_id,pos"
        ).fetchall()
        con.close()
        os.remove(v52_path)
        server.db = args.db
        failures += not step(
            "a v52 database migrates to v53 with role_formation seeded from "
            "roster order",
            version52 == SCHEMA_VERSION and "role_formation" in tables53
            and seeded_form == expected_form and len(seeded_form) >= 1,
            f"version={version52} table={'role_formation' in tables53} "
            f"seeded={len(seeded_form)} expected={len(expected_form)} "
            f"equal={seeded_form == expected_form}")

        # 77b. Fresh role at level 80 owns six spirits. cs_ger_standup places
        # them in slots 1..6, cs_ger_move_pos swaps 1/6, cs_ger_unload empties 6
        # and the locked slot 7 stays refused; all of it survives a SIGKILL.
        form_account = account + "f46"
        server.start(env={"PKQ_TEAM_BATTLE": "1"})
        seed_client = login(args.port, form_account)
        seed_client.close()
        server.stop()
        con = sqlite3.connect(args.db)
        form_role_id = con.execute(
            "SELECT r.id FROM role r JOIN account a ON a.id=r.account_id "
            "WHERE a.name=?", (form_account,)).fetchone()[0]
        starter_row = con.execute(
            "SELECT id,type_id,star FROM ger WHERE role_id=? ORDER BY id LIMIT 1",
            (form_role_id,)).fetchone()
        con.execute(
            "UPDATE role SET level=80, gold=100000, diamond=1000, energy=120, "
            "worship_task_id=64001, worship_task_fought=0, worship_seq=0, "
            "worship_fight_reward=0 WHERE id=?", (form_role_id,))
        for _ in range(5):
            con.execute(
                "INSERT INTO ger(role_id,type_id,star,level,exp,intelligence_lv,"
                "intelligence_exp) VALUES(?1,?2,?3,15,0,1,0)",
                (form_role_id, starter_row[1], starter_row[2]))
        for dungeon_id in CHAPTER_6_DUNGEONS:
            con.execute(
                "INSERT OR REPLACE INTO dungeon_clear(role_id,dungeon_id,stars,"
                "best_rounds) VALUES(?1,?2,3,1)",
                (form_role_id, dungeon_id))
        con.commit()
        form_gers = [row[0] for row in con.execute(
            "SELECT id FROM ger WHERE role_id=? ORDER BY id",
            (form_role_id,)).fetchall()]
        con.close()
        server.start(env={"PKQ_TEAM_BATTLE": "1"})
        fclient = login(args.port, form_account)

        def formation_rows(cli):
            rr = Reader(cli.call(0x28AB).payload)
            rows = []
            for _ in range(rr.u16()):
                uid = rr.u64()
                pos = rr.u8()
                for _ in range(rr.u16()):
                    rr.u64()
                rr.u16()
                rows.append((pos, uid))
            rr.u8(); rr.u8()
            for _ in range(rr.u16()):
                rr.u8(); rr.u8()
            return rows, rr.pos == len(rr.data)

        placements = []
        for pos, uid in enumerate(form_gers[:6], start=1):
            rr = Reader(fclient.call(0x28A7, struct.pack(">BQ", pos, uid)).payload)
            status = rr.u8()
            if status == 1:
                placements.append((status, rr.u8(), rr.u64(),
                                   rr.pos == len(rr.data)))
            else:
                placements.append((status,))
        placed_rows, placed_done = formation_rows(fclient)
        swap1 = Reader(fclient.call(0x28A9, bytes([1, 6])).payload)
        swap1_t = (swap1.u8(), swap1.u8(), swap1.u8())
        swapped_rows, swapped_done = formation_rows(fclient)
        swap2 = Reader(fclient.call(0x28A9, bytes([1, 6])).payload)
        swap2_t = (swap2.u8(), swap2.u8(), swap2.u8())
        locked_move = Reader(fclient.call(0x28A9, bytes([1, 7])).payload)
        locked_move_t = (locked_move.u8(), locked_move.u8(), locked_move.u8())
        locked_stand = Reader(fclient.call(
            0x28A7, struct.pack(">BQ", 7, form_gers[0])).payload).u8()
        unloaded = Reader(fclient.call(0x28ED, bytes([6])).payload)
        unload_t = (unloaded.u8(), unloaded.u8(), unloaded.pos == len(unloaded.data))
        unload_rows, unload_done = formation_rows(fclient)
        stood = Reader(fclient.call(
            0x28A7, struct.pack(">BQ", 6, form_gers[5])).payload)
        stood_t = (stood.u8(), stood.u8(), stood.u64(),
                   stood.pos == len(stood.data))
        restored_rows, restored_done = formation_rows(fclient)
        fclient.close()
        server.kill()
        # M46b-4: team battle is now the default; no PKQ_TEAM_BATTLE env.
        server.start()
        fclient = login(args.port, form_account)
        kept_rows, kept_done = formation_rows(fclient)
        con = sqlite3.connect(args.db)
        db_form = con.execute(
            "SELECT pos,ger_id FROM role_formation WHERE role_id=? ORDER BY pos",
            (form_role_id,)).fetchall()
        con.close()
        want_rows = [(pos, uid) for pos, uid in enumerate(form_gers[:6], start=1)]
        failures += not step(
            "formation standup/move/unload drive 1..8 slots, reject locked 7 and "
            "survive SIGKILL (schema v53)",
            all(p == (1, pos, uid, True)
                for p, pos, uid in zip(placements, range(1, 7), form_gers[:6]))
            and len(placements) == 6 and placed_done and placed_rows == want_rows
            and swap1_t == (1, 1, 6) and swapped_done
            and swapped_rows[0] == (1, form_gers[5])
            and swapped_rows[-1] == (6, form_gers[0])
            and swap2_t == (1, 1, 6) and swapped_rows != []
            and locked_move_t == (2, 1, 7) and locked_stand == 2
            and unload_t == (1, 6, True) and unload_done
            and unload_rows == want_rows[:5]
            and stood_t == (1, 6, form_gers[5], True) and restored_done
            and restored_rows == want_rows and kept_done and kept_rows == want_rows
            and len(db_form) == 8
            and db_form[:6] == want_rows
            and db_form[6:] == [(7, 0), (8, 0)],
            f"placements={placements} placed={placed_rows} swap={swap1_t}/"
            f"{swapped_rows} locked={locked_move_t}/{locked_stand} unload="
            f"{unload_t}/{unload_rows} stand={stood_t}/{restored_rows} kept="
            f"{kept_rows} db={db_form}")

        def fighter_summary(block):
            return ([f["slot"] for f in block["fighters"] if f["camp"] == 0],
                    len(block["fighters"]))

        # 77c. Every world entry that used to call ResolveBattle now routes
        # through ResolveTeamBattle by default when the player formation holds
        # six spirits (PKQ_TEAM_BATTLE is enabled unless explicitly 0).
        outcomes = {}

        # Dungeon challenge.
        rr = Reader(fclient.call(
            CMD_BATTLE_CHALLENGE, struct.pack(">BH", 1, DUNGEON_1)).payload)
        d_status = rr.u8()
        rr.u16()
        d_block = read_fight_block(rr)
        outcomes["dungeon"] = (d_status == 1, fighter_summary(d_block))

        # World boss.
        rr = Reader(fclient.call(CMD_NANM_FIGHT).payload)
        n_result = rr.u8()
        rr.u16()
        n_block = read_fight_block(rr)
        rr.u32(); rr.u32(); rr.u32()  # boss-alive flag + shown gold/badge
        outcomes["nanm"] = (n_result == 1 and rr.pos == len(rr.data),
                            fighter_summary(n_block))

        # Dojang (chapter 1006 cleared in the seed above opens chapter 1).
        djang = dojang_fight(fclient, 1)
        outcomes["dojang"] = (
            djang.get("status") == 1 and djang.get("trailing", -1) == 0,
            ([f["slot"] for f in djang.get("fighters", []) if f["camp"] == 0],
             len(djang.get("fighters", []))))

        # Arena (the first ladder row; real rival or NPC both carry one+ enemy).
        pvp_rank_now, pvp_rows, _, pvp_list_done = pvp_get_list(fclient)
        pvp_target = pvp_rows[0] if pvp_rows else None
        pvp_result = pvp_fight(fclient, pvp_target["role_id"], pvp_target["rank"]) \
            if pvp_target is not None else {"status": 0, "fighters": []}
        outcomes["pvp"] = (
            pvp_result.get("status") == 1 and pvp_list_done,
            ([f["slot"] for f in pvp_result.get("fighters", []) if f["camp"] == 0],
             len(pvp_result.get("fighters", []))))

        # Battle replay (test-only endpoint; custom compact log format).
        def replay_once(seed):
            rr = Reader(fclient.call(
                0xF003, struct.pack(">IQ", DUNGEON_1, seed)).payload)
            status = rr.u8()
            got_seed = rr.u64()
            win = rr.u8()
            entries = [(rr.u8(), rr.u8(), rr.u32(), rr.u32())
                       for _ in range(rr.u16())]
            return (status, got_seed, win, entries, rr.pos == len(rr.data))
        replay_a = replay_once(4242)
        replay_b = replay_once(4242)
        replay_ok = (replay_a == replay_b and replay_a[0] == 0
                     and replay_a[1] == 4242 and replay_a[4]
                     and len(replay_a[3]) > 0)

        # Home cirrus fight.
        cirrus_status, cirrus_block, cirrus_done = home_cirrus_fight(fclient, 1)
        outcomes["cirrus"] = (
            cirrus_status == 1 and cirrus_done and cirrus_block is not None,
            fighter_summary(cirrus_block) if cirrus_block else ([], 0))

        # Family worship fight: create a guild and assign the worship task.
        gname = ("布阵" + account[:5]).encode()
        created = Reader(fclient.call(
            CMD_FAMILY_CREATE,
            struct.pack(">H", len(gname)) + gname + bytes([1])).payload)
        guild_status = created.u8()
        worship = family_worship_fight(fclient)
        outcomes["worship"] = (
            guild_status == FAMILY_CREATE_OK
            and worship.get("status") == 1 and worship.get("consumed", False),
            fighter_summary(worship["fight"]) if "fight" in worship else ([], 0))

        # Karos mine attack.
        karos_sign = Reader(fclient.call(CMD_KAROS_SIGN).payload)
        karos_sign_t = (karos_sign.u8(), karos_sign.u32())
        rr = Reader(fclient.call(
            CMD_KAROS_ATTACK, struct.pack(">IIB", 0, 1, KAROS_TEST_MINE)).payload)
        k_status = rr.u8()
        rr.u16()
        k_block = read_fight_block(rr)
        outcomes["karos"] = (
            karos_sign_t[0] == KAROS_SIGN_OK
            and k_status in (KAROS_ATTACK_WIN, KAROS_ATTACK_LOSE)
            and rr.pos == len(rr.data),
            fighter_summary(k_block))

        # Dragon island attack.
        dragon_sign = Reader(fclient.call(
            CMD_DRAGON_SIGN, struct.pack(">B", DRAGON_TEST_ISLAND)).payload).u8()
        rr = Reader(fclient.call(
            CMD_DRAGON_ATTACK, struct.pack(">I", DRAGON_TEST_ISLAND)).payload)
        dr_status = rr.u8()
        rr.u16()
        dr_block = read_fight_block(rr)
        outcomes["dragon"] = (
            dragon_sign == DRAGON_SIGN_OK
            and dr_status in (DRAGON_ATTACK_WIN, DRAGON_ATTACK_LOSE),
            fighter_summary(dr_block))
        fclient.close()

        six_slots = list(range(1, 7))
        outcomes_ok = replay_ok
        outcome_detail = [f"replay={replay_ok}"]
        for name in ("dungeon", "nanm", "dojang", "pvp", "cirrus",
                     "worship", "karos", "dragon"):
            ok_flag, summary = outcomes[name]
            outcome_detail.append(f"{name}={ok_flag}:{summary}")
            outcomes_ok = (outcomes_ok and ok_flag
                           and summary[0] == six_slots and summary[1] >= 7)
        failures += not step(
            "default team battle routes dungeon/nanm/dojang/pvp/replay/cirrus/"
            "worship/karos/dragon through the 6-member formation",
            outcomes_ok, " ".join(outcome_detail))

        # 77d. PKQ_TEAM_BATTLE=0 is the explicit opt-out back to the legacy
        # 2-fighter writer for the same six-spirit formation.
        fclient.close()
        server.kill()
        server.start(env={"PKQ_TEAM_BATTLE": "0"})
        optout = login(args.port, form_account)
        rr = Reader(optout.call(
            CMD_BATTLE_CHALLENGE, struct.pack(">BH", 1, DUNGEON_1)).payload)
        optout_status = rr.u8()
        rr.u16()
        optout_block = read_fight_block(rr)
        optout.close()
        failures += not step(
            "PKQ_TEAM_BATTLE=0 opts back into the 2-fighter battle writer",
            optout_status == 1 and len(optout_block["fighters"]) == 2 and
            [f["slot"] for f in optout_block["fighters"]] == [1, 255],
            f"status={optout_status} fighters={len(optout_block['fighters'])} "
            f"slots={[f['slot'] for f in optout_block['fighters']]}")

        print("phase 78: M46f 觉醒槽/消耗/重铸/换技能 (schema v54) survive SIGKILL")
        # M46f phase 2: cs_awake_ger (0x5079), cs_awake_recast_ger (0x507B),
        # cs_awake_exchange_skill (0x507D) and cs_awake_cancel_skill (0x5080).
        # A fresh starter (5020, star5, regular class) unlocks slot 1 (rank 0)
        # but not slot 2 (rank 10); activation needs one same-type non-fielded
        # duplicate plus 20M 金币 and 200 觉醒石. Recast slot 1 with count 2
        # costs 3x2 觉醒石 from ResetAwakeConsume level 1.
        awake_acct = account + "aw78"
        awake_probe = login(args.port, awake_acct)
        awake_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        awake_role = con.execute(
            "SELECT r.id FROM role r JOIN account a ON a.id=r.account_id "
            "WHERE a.name=?", (awake_acct,)).fetchone()[0]
        awake_uid, awake_type, awake_star = con.execute(
            "SELECT id,type_id,star FROM ger WHERE role_id=? ORDER BY id LIMIT 1",
            (awake_role,)).fetchone()
        dup_cur = con.execute(
            "INSERT INTO ger(role_id,type_id,star,level,exp) VALUES(?,?,?,?,0)",
            (awake_role, awake_type, awake_star, 1))
        dup_uid = dup_cur.lastrowid
        con.execute("UPDATE role SET gold=100000000 WHERE id=?", (awake_role,))
        con.execute("DELETE FROM item WHERE role_id=? AND item_id=20043", (awake_role,))
        con.execute("INSERT INTO item(role_id,item_id,count) VALUES(?,20043,2000)",
                    (awake_role,))
        con.commit()
        con.close()
        server.start(env={"PKQ_TEAM_BATTLE": "1"})
        awake = login(args.port, awake_acct)

        def awake_gers(cli: "Client") -> dict:
            rr = Reader(cli.call(CMD_GER_INFO).payload)
            rr.u16(); rr.u16()
            out = {}
            for _ in range(rr.u16()):
                uid = rr.u64(); type_id = rr.u16(); star = rr.u16(); rr.u16()
                rr.u64(); rr.u64(); rr.u128(); rr.u64(); rr.u64()
                rows = []
                for _ in range(rr.u16()):
                    slot = rr.u8(); skill = rr.u32(); active = rr.u8()
                    ids = tuple(rr.u32() for _ in range(rr.u16()))
                    rows.append((slot, skill, active, ids))
                for _ in range(rr.u16()):
                    rr.u8(); rr.u32(); rr.u32()
                rr.u32(); rr.u32(); rr.u8(); rr.u8(); rr.u64()
                for _ in range(rr.u16()):
                    rr.u8(); rr.u8(); rr.u32()
                out[uid] = {"type_id": type_id, "star": star, "awake": rows}
            assert rr.pos == len(rr.data), (rr.pos, len(rr.data))
            return out

        def bag_count(cli: "Client", item_id: int) -> int:
            return dict(bag_items(cli)).get(item_id, 0)

        before78 = awake_gers(awake)
        before78_coin = role_snapshot(awake)["coin"]
        act_r = Reader(awake.call(
            0x5079, struct.pack(">QB", awake_uid, 1)).payload)
        act_status = act_r.u8(); active_skill = act_r.u32()
        act_uid = act_r.u64(); act_slot = act_r.u8()
        act_done = act_r.pos == len(act_r.data)
        after_act = awake_gers(awake)
        after_act_coin = role_snapshot(awake)["coin"]
        after_act_stones = bag_count(awake, 20043)
        slot2_r = Reader(awake.call(
            0x5079, struct.pack(">QB", awake_uid, 2)).payload)
        slot2_status = slot2_r.u8()
        unlock_again = Reader(awake.call(
            0x5079, struct.pack(">QB", awake_uid, 1)).payload).u8()
        missing_ger = Reader(awake.call(
            0x5079, struct.pack(">QB", 999999999, 1)).payload).u8()
        failures += not step(
            "cs_awake_ger unlocks slot 1, pays 20M/200 觉醒石 and consumes one "
            "same-type duplicate (slot 2 star-gated)",
            len(before78) == 2 and awake_uid in before78
            and before78[awake_uid]["awake"] == []
            and before78[dup_uid]["awake"] == []
            and act_status == 1 and active_skill > 0
            and act_uid == awake_uid and act_slot == 1 and act_done
            and after_act[awake_uid]["awake"]
            == [(1, active_skill, 0, ())]
            and dup_uid not in after_act and len(after_act) == 1
            and after_act_coin == before78_coin - 20000000
            and after_act_stones == 1800
            and slot2_status == 4 and unlock_again == 3 and missing_ger == 2,
            f"status={act_status} skill={active_skill} uid={act_uid}/{act_slot}/"
            f"{act_done} coin={before78_coin}->{after_act_coin} "
            f"stones={after_act_stones} slot2={slot2_status} again={unlock_again} "
            f"missing={missing_ger} awake={after_act.get(awake_uid)} "
            f"gers={list(after_act)} dup={dup_uid}")

        recast_r = Reader(awake.call(
            0x507B, struct.pack(">QBB", awake_uid, 1, 2)).payload)
        recast_status = recast_r.u8()
        recast_n = recast_r.u16()
        recast_ids = tuple(recast_r.u32() for _ in range(recast_n))
        recast_uid = recast_r.u64(); recast_slot = recast_r.u8()
        recast_done = recast_r.pos == len(recast_r.data)
        after_recast = awake_gers(awake)
        recast_coin = role_snapshot(awake)["coin"]
        recast_stones = bag_count(awake, 20043)
        bad_recast = Reader(awake.call(
            0x507B, struct.pack(">QBB", awake_uid, 1, 0)).payload).u8()
        failures += not step(
            "cs_awake_recast_ger keeps the active skill, charges 3x2 觉醒石 and "
            "stores two distinct pending candidates",
            recast_status == 1 and recast_n == 2 and len(recast_ids) == 2
            and len(set(recast_ids)) == 2 and all(x > 0 for x in recast_ids)
            and recast_uid == awake_uid and recast_slot == 1 and recast_done
            and after_recast[awake_uid]["awake"]
            == [(1, active_skill, 0, recast_ids)]
            and recast_coin == after_act_coin
            and recast_stones == after_act_stones - 6 and bad_recast == 4,
            f"status={recast_status} n={recast_n} ids={recast_ids} "
            f"uid={recast_uid}/{recast_slot}/{recast_done} "
            f"awake={after_recast.get(awake_uid)} coin={recast_coin} "
            f"stones={recast_stones} bad={bad_recast}")

        awake.close()
        server.kill()
        server.start(env={"PKQ_TEAM_BATTLE": "1"})
        awake = login(args.port, awake_acct)
        kept78 = awake_gers(awake)
        con = sqlite3.connect(args.db)
        db_awake = con.execute(
            "SELECT awake_skills,awake_resets FROM ger WHERE id=?",
            (awake_uid,)).fetchone()
        con.close()
        failures += not step(
            "active awake skill and pending recast candidates survive SIGKILL "
            "in ger.awake_skills / ger.awake_resets",
            kept78[awake_uid]["awake"] == [(1, active_skill, 0, recast_ids)]
            and db_awake is not None and db_awake[0].startswith(
                f"{active_skill},") and db_awake[1].startswith("1:"),
            f"awake={kept78.get(awake_uid)} db={db_awake}")

        bad_exchange_r = Reader(awake.call(
            0x507D, struct.pack(">QBI", awake_uid, 1, 999999)).payload)
        bad_exchange = bad_exchange_r.u8()
        bad_exchange_kept = awake_gers(awake)[awake_uid]["awake"]
        chosen = recast_ids[0] if recast_ids[0] != active_skill else recast_ids[1]
        ex_r = Reader(awake.call(
            0x507D, struct.pack(">QBI", awake_uid, 1, chosen)).payload)
        ex_status = ex_r.u8(); ex_uid = ex_r.u64(); ex_slot = ex_r.u8()
        ex_skill = ex_r.u32(); ex_done = ex_r.pos == len(ex_r.data)
        after_ex = awake_gers(awake)
        failures += not step(
            "cs_awake_exchange_skill rejects a non-candidate and applies a "
            "pending choice, clearing the slot's candidate list",
            bad_exchange == 4
            and bad_exchange_kept == [(1, active_skill, 0, recast_ids)]
            and ex_status == 1 and ex_uid == awake_uid and ex_slot == 1
            and ex_skill == chosen and ex_done
            and after_ex[awake_uid]["awake"] == [(1, chosen, 0, ())]
            and bag_count(awake, 20043) == recast_stones,
            f"bad={bad_exchange}/{bad_exchange_kept} status={ex_status} "
            f"uid={ex_uid}/{ex_slot} skill={ex_skill}/{chosen}/{ex_done} "
            f"awake={after_ex.get(awake_uid)}")

        cancel_missing = Reader(awake.call(
            0x5080, struct.pack(">QB", awake_uid, 1)).payload).u8()
        recast2_r = Reader(awake.call(
            0x507B, struct.pack(">QBB", awake_uid, 1, 1)).payload)
        recast2_status = recast2_r.u8(); recast2_n = recast2_r.u16()
        recast2_id = recast2_r.u32() if recast2_n else 0
        recast2_r.u64(); recast2_r.u8()
        cancel_r = Reader(awake.call(
            0x5080, struct.pack(">QB", awake_uid, 1)).payload)
        cancel_status = cancel_r.u8(); cancel_uid = cancel_r.u64()
        cancel_slot = cancel_r.u8()
        cancel_done = cancel_r.pos == len(cancel_r.data)
        after_cancel = awake_gers(awake)
        failures += not step(
            "cs_awake_cancel_skill drops pending picks without changing the "
            "active skill and survives the next restart",
            cancel_missing == 3 and recast2_status == 1 and recast2_n == 1
            and recast2_id > 0 and cancel_status == 1
            and cancel_uid == awake_uid and cancel_slot == 1 and cancel_done
            and after_cancel[awake_uid]["awake"] == [(1, chosen, 0, ())]
            and bag_count(awake, 20043) == recast_stones - 3,
            f"missing={cancel_missing} recast={recast2_status}/{recast2_id} "
            f"cancel={cancel_status}/{cancel_uid}/{cancel_slot}/{cancel_done} "
            f"awake={after_cancel.get(awake_uid)} "
            f"stones={bag_count(awake, 20043)}/{recast_stones - 3}")
        awake.close()
        server.kill()
        server.start(env={"PKQ_TEAM_BATTLE": "1"})
        awake = login(args.port, awake_acct)
        final78 = awake_gers(awake)
        con = sqlite3.connect(args.db)
        final_db = con.execute(
            "SELECT awake_skills,awake_resets FROM ger WHERE id=?",
            (awake_uid,)).fetchone()
        con.close()
        awake.close()
        failures += not step(
            "post-cancel awake state and empty awake_resets survive SIGKILL",
            final78[awake_uid]["awake"] == [(1, chosen, 0, ())]
            and final_db is not None and final_db[0].startswith(f"{chosen},")
            and final_db[1] == "",
            f"awake={final78.get(awake_uid)} db={final_db}")

        print("phase 79: M46g 奖章协议/三表持久化 (schema v55) survive SIGKILL")
        medal_acct = account + "md79"
        medal = login(args.port, medal_acct)

        def medal_handbook(cli: "Client") -> tuple[int, list[tuple[int, int]]]:
            rr = Reader(cli.call(0x4D5B).payload)
            show = rr.u8()
            rows = [(rr.u32(), rr.u8()) for _ in range(rr.u16())]
            assert rr.pos == len(rr.data)
            return show, rows

        def medal_infos(cli: "Client") -> list[dict]:
            rr = Reader(cli.call(0x4D59).payload)
            rows = []
            for _ in range(rr.u16()):
                row = {"uid": rr.u64(), "ger": rr.u64(), "slot": rr.u8(),
                       "item": rr.u32(), "quality": rr.u16(), "lvl": rr.u16(),
                       "sub": rr.u16(), "kind": rr.u8()}
                row["attrs"] = [(rr.u8(), rr.u64()) for _ in range(rr.u16())]
                row["skills"] = [rr.u32() for _ in range(rr.u16())]
                row["norm"] = [(rr.u8(), rr.u64()) for _ in range(rr.u16())]
                row["alpha"] = [(rr.u16(), rr.u64()) for _ in range(rr.u16())]
                rows.append(row)
            assert rr.pos == len(rr.data)
            return rows

        def medal_tasks(cli: "Client") -> list[dict]:
            rr = Reader(cli.call(0x4D5D).payload)
            rows = []
            for _ in range(rr.u16()):
                # p_medal_task: need (+0x20) <= progress (+0x24) gates claim;
                # sc_medal_task_progress updates +0x24 by task type.
                row = {"id": rr.u32(), "type": rr.u8(), "need": rr.u32(),
                       "prog": rr.u32(), "claimed": rr.u8(),
                       "reward": rr.u32(), "extra": rr.u8()}
                row["list"] = [rr.u64() for _ in range(rr.u16())]
                rows.append(row)
            assert rr.pos == len(rr.data)
            return rows

        medal_show0, medal_book0 = medal_handbook(medal)
        medal_tasks0 = medal_tasks(medal)
        medal_ger_r = Reader(medal.call(0x28A1).payload)
        medal_ger_r.u16(); medal_ger_r.u16()
        medal_ger_count0 = medal_ger_r.u16()
        medal_ger_uid = medal_ger_r.u64()
        failures += not step(
            "cs_medal_info starts empty while handbook has 30 rows and "
            "cs_medal_get_list has 26 typed task rows",
            medal_infos(medal) == [] and medal_show0 == 1
            and len(medal_book0) == 30
            and all(item == 43001 + i and seen == 0
                    for i, (item, seen) in enumerate(medal_book0))
            and len(medal_tasks0) == 26
            and medal_tasks0[0]["id"] == 1 and medal_tasks0[0]["reward"] == 43001
            and medal_tasks0[0]["type"] == 17
            and medal_tasks0[0]["need"] == 888 and medal_tasks0[0]["prog"] == 888
            and medal_tasks0[0]["list"] == []
            and medal_tasks0[9]["id"] == 10 and medal_tasks0[9]["type"] == 4
            and medal_tasks0[9]["need"] == 20
            and medal_tasks0[9]["list"] == [21517]
            and medal_tasks0[13]["list"] == [21514]
            and medal_tasks0[17]["list"] == [21518]
            and medal_ger_count0 >= 1,
            f"handbook={len(medal_book0)}/{medal_show0} "
            f"tasks={len(medal_tasks0)} first={medal_tasks0[0] if medal_tasks0 else None} "
            f"ger={medal_ger_count0}/{medal_ger_uid}")

        medal_seen_reply = medal.call(0x4D64, struct.pack(">I", 43009))
        _, medal_book1 = medal_handbook(medal)
        medal_seen_map = dict(medal_book1)
        medal_get1 = Reader(medal.call(0x4D5F, struct.pack(">I", 1)).payload)
        medal_get1_status = medal_get1.u8(); medal_get1_task = medal_get1.u32()
        medal_get1_done = medal_get1.pos == len(medal_get1.data)
        medal_get1_again = Reader(
            medal.call(0x4D5F, struct.pack(">I", 1)).payload).u8()
        medal_a = medal_infos(medal)
        medal_get2 = Reader(medal.call(0x4D5F, struct.pack(">I", 2)).payload).u8()
        medal_b_uid = medal_infos(medal)[1]["uid"]
        medal_get3 = Reader(medal.call(0x4D5F, struct.pack(">I", 3)).payload).u8()
        medal_all_items = [row["item"] for row in medal_infos(medal)]
        medal_c_uid = medal_infos(medal)[2]["uid"]
        failures += not step(
            "cs_medal_get pays unique tasks 1..3, rejects a repeat with status 2 "
            "and cs_medal_active records seen item 43009",
            medal_seen_reply.cmd == 0x4D65 and medal_seen_reply.payload == b""
            and medal_seen_map.get(43009) == 1
            and sum(medal_seen_map.values()) == 1
            and medal_get1_status == 0 and medal_get1_task == 1
            and medal_get1_done and medal_get1_again == 2
            and [row["item"] for row in medal_a] == [43001]
            and medal_all_items == [43001, 43002, 43003]
            and medal_get2 == 0 and medal_get3 == 0
            and medal_b_uid > 0 and medal_c_uid > 0,
            f"seen={medal_seen_map.get(43009)}/sum({sum(medal_seen_map.values())}) "
            f"get1={medal_get1_status}/{medal_get1_task}/{medal_get1_done}/"
            f"{medal_get1_again} items={[r['item'] for r in medal_a]}/"
            f"{medal_all_items} get2={medal_get2} get3={medal_get3}")

        medal_a_uid = medal_a[0]["uid"]
        medal_wear_r = Reader(medal.call(
            0x4D68, struct.pack(">QQBBB", medal_a_uid, medal_ger_uid, 7, 1, 0)).payload)
        medal_wear = tuple(medal_wear_r.u8() if i == 0 else
                           medal_wear_r.u64() if i in (1, 2) else medal_wear_r.u8()
                           for i in range(6))
        medal_wear_done = medal_wear_r.pos == len(medal_wear_r.data)
        medal_tr_r = Reader(medal.call(
            0x4D6A, struct.pack(">QB", medal_a_uid, 1)).payload)
        medal_tr = (medal_tr_r.u8(), medal_tr_r.u64(), medal_tr_r.u8())
        medal_tr_done = medal_tr_r.pos == len(medal_tr_r.data)
        medal_bp_mail = mail_grant(medal, MAIL_BOX, MAIL_TID, "medal blueprint",
                                   44001, 1)
        medal_bp_draw = mail_draw(medal, medal_bp_mail)
        medal_bp_before = dict(bag_items(medal)).get(44001, 0)
        medal_up_reply = medal.call(0x4D6C, struct.pack(">QB", medal_a_uid, 1))
        medal_bp_after = dict(bag_items(medal)).get(44001, 0)
        medal_a_after_up = next(row for row in medal_infos(medal)
                                if row["uid"] == medal_a_uid)
        medal_break_reply = medal.call(0x4D6E, struct.pack(">Q", medal_b_uid))
        medal_bp_refund = dict(bag_items(medal)).get(44002, 0)
        medal_destroy_reply = medal.call(0x4D70, struct.pack(">Q", medal_c_uid))
        medal_final = medal_infos(medal)
        medal_tasks1 = medal_tasks(medal)
        failures += not step(
            "cs_medal_wear/trans/up mutate medal 1 (worn slot 7, alpha kind, "
            "level 2) while break/destroy delete medals 2/3 with/without refund",
            medal_wear == (0, medal_a_uid, medal_ger_uid, 7, 1, 0)
            and medal_wear_done and medal_tr == (0, medal_a_uid, 1)
            and medal_tr_done and medal_bp_draw == 1 and medal_bp_before == 1
            and medal_up_reply.cmd == 0x4D6D and medal_up_reply.payload == b""
            and medal_bp_after == 0
            and medal_a_after_up["kind"] == 1
            and medal_a_after_up["lvl"] == 2
            and medal_a_after_up["ger"] == medal_ger_uid
            and medal_a_after_up["slot"] == 7
            and 100 <= medal_a_after_up["attrs"][0][1] <= 120
            and medal_break_reply.cmd == 0x4D6F
            and medal_break_reply.payload == b""
            and medal_bp_refund == 1
            and medal_destroy_reply.cmd == 0x4D71
            and medal_destroy_reply.payload == b""
            and len(medal_final) == 1
            and medal_final[0]["uid"] == medal_a_uid
            and [t["claimed"] for t in medal_tasks1[:3]] == [1, 1, 1]
            and sum(t["claimed"] for t in medal_tasks1) == 3,
            f"wear={medal_wear}/{medal_wear_done} tr={medal_tr}/{medal_tr_done} "
            f"bp={medal_bp_draw}/{medal_bp_before}/{medal_bp_after}/{medal_bp_refund} "
            f"up={medal_up_reply.payload} after={medal_a_after_up} "
            f"final={medal_final} claimed={[t['claimed'] for t in medal_tasks1[:3]]}")
        medal.close()

        server.kill()
        con = sqlite3.connect(args.db)
        medal_role = con.execute(
            "SELECT r.id FROM role r JOIN account a ON a.id=r.account_id "
            "WHERE a.name=?", (medal_acct,)).fetchone()[0]
        medal_db_rows = con.execute(
            "SELECT item_id,kind,slot,ger_id,level,attr_value FROM medal "
            "WHERE role_id=? ORDER BY id", (medal_role,)).fetchall()
        medal_state_rows = con.execute(
            "SELECT item_id FROM medal_state WHERE role_id=? ORDER BY item_id",
            (medal_role,)).fetchall()
        medal_task_rows = con.execute(
            "SELECT task_id FROM medal_task WHERE role_id=? ORDER BY task_id",
            (medal_role,)).fetchall()
        con.close()
        failures += not step(
            "schema v55 writes one medal row, medal_state 43009 and three "
            "medal_task claim rows before SIGKILL",
            medal_db_rows and len(medal_db_rows) == 1
            and medal_db_rows[0][0] == 43001 and medal_db_rows[0][1] == 1
            and medal_db_rows[0][2] == 7
            and medal_db_rows[0][3] == medal_ger_uid
            and medal_db_rows[0][4] == 2
            and 100 <= medal_db_rows[0][5] <= 120
            and medal_state_rows == [(43009,)]
            and medal_task_rows == [(1,), (2,), (3,)],
            f"medal={medal_db_rows} state={medal_state_rows} "
            f"tasks={medal_task_rows}")

        server.start(env={"PKQ_TEAM_BATTLE": "1"})
        medal2 = login(args.port, medal_acct)
        medal2_infos = medal_infos(medal2)
        medal2_show, medal2_book = medal_handbook(medal2)
        medal2_seen = dict(medal2_book)
        medal2_tasks = medal_tasks(medal2)
        medal2_claim_again = Reader(
            medal2.call(0x4D5F, struct.pack(">I", 1)).payload).u8()
        medal2.close()
        failures += not step(
            "medal instance, alpha transform, level, seen state and task claims "
            "all survive SIGKILL and reload through the medal protocol",
            len(medal2_infos) == 1
            and medal2_infos[0]["uid"] == medal_a_uid
            and medal2_infos[0]["item"] == 43001
            and medal2_infos[0]["kind"] == 1
            and medal2_infos[0]["lvl"] == 2
            and medal2_infos[0]["ger"] == medal_ger_uid
            and medal2_infos[0]["slot"] == 7
            and 100 <= medal2_infos[0]["attrs"][0][1] <= 120
            and medal2_show == 1 and medal2_seen.get(43009) == 1
            and sum(medal2_seen.values()) == 1
            and [t["claimed"] for t in medal2_tasks[:3]] == [1, 1, 1]
            and sum(t["claimed"] for t in medal2_tasks) == 3
            and medal2_claim_again == 2,
            f"infos={medal2_infos} seen={medal2_seen.get(43009)}/"
            f"{sum(medal2_seen.values())} "
            f"claimed={[t['claimed'] for t in medal2_tasks[:3]]} "
            f"again={medal2_claim_again}")

        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE medal")
        con.execute("DROP TABLE medal_state")
        con.execute("DROP TABLE medal_task")
        con.execute("PRAGMA user_version=54")
        con.commit()
        con.close()
        server.start()
        legacy79 = login(args.port, account + "md79legacy")
        legacy_info = medal_infos(legacy79)
        legacy_show, legacy_book = medal_handbook(legacy79)
        legacy_tasks = medal_tasks(legacy79)
        legacy79.close()
        con = sqlite3.connect(args.db)
        legacy_version = con.execute("PRAGMA user_version").fetchone()[0]
        legacy_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND name IN "
            "('medal','medal_state','medal_task') ORDER BY name").fetchall()]
        legacy_cols = [row[1] for row in con.execute(
            "PRAGMA table_info(medal)").fetchall()]
        legacy_index = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='index' AND "
            "name='idx_medal_role'").fetchall()]
        con.close()
        failures += not step(
            "a v54 database migrates idempotently to v55 with the three medal "
            "tables and idx_medal_role",
            legacy_version == SCHEMA_VERSION
            and legacy_tables == ["medal", "medal_state", "medal_task"]
            and legacy_cols == ["id", "role_id", "item_id", "kind", "slot",
                                "ger_id", "attr_value", "level"]
            and legacy_index == ["idx_medal_role"]
            and legacy_info == [] and legacy_show == 1
            and len(legacy_book) == 30 and len(legacy_tasks) == 26,
            f"version={legacy_version} tables={legacy_tables} "
            f"cols={legacy_cols} index={legacy_index} info={len(legacy_info)} "
            f"book={len(legacy_book)} tasks={len(legacy_tasks)}")

        print("phase 80: M46i 天赋树协议/两表持久化 (schema v56) survive SIGKILL")
        talent_acct = account + "tal80"

        def talent_info(cli: "Client") -> tuple[list[tuple[int, int]], int, int]:
            rr = Reader(cli.call(0x3909).payload)
            rows = [(rr.u32(), rr.u32()) for _ in range(rr.u16())]
            rest = rr.u16()
            unlock = rr.u32()
            assert rr.pos == len(rr.data)
            return rows, rest, unlock

        def talent_study(cli: "Client", talent_id: int):
            rr = Reader(cli.call(0x390C, struct.pack(">I", talent_id)).payload)
            out = (rr.u8(), rr.u32(), rr.u32(), rr.u32(), rr.u16())
            assert rr.pos == len(rr.data)
            return out

        def talent_undo(cli: "Client", talent_id: int) -> int:
            return Reader(cli.call(0x390E, struct.pack(">I", talent_id)).payload).u8()

        def talent_cd(cli: "Client", talent_id: int) -> int:
            return Reader(cli.call(0x3910, struct.pack(">I", talent_id)).payload).u8()

        talent = login(args.port, talent_acct)
        t_rows0, t_rest0, t_unlock0 = talent_info(talent)
        t_low_code = talent_study(talent, 12000)[0]
        failures += not step(
            "cs_talent_get_info starts empty at unlock level 30 and study is "
            "refused below level 30",
            t_rows0 == [] and t_rest0 == 0 and t_unlock0 == 30
            and t_low_code == 2,
            f"rows={t_rows0} rest={t_rest0} unlock={t_unlock0} code={t_low_code}")
        talent.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET level=150 WHERE name=?", (talent_acct,))
        con.commit()
        con.close()
        server.start()
        talent = login(args.port, talent_acct)
        t_rows1, t_rest1, t_unlock1 = talent_info(talent)
        t_lock_code, t_lock_point, _, _, _ = talent_study(talent, 11000)
        failures += not step(
            "level 150 gives (150-29)*20=2420 rest points and the 12000->11000 "
            "lock refuses study with code 5",
            t_rows1 == [] and t_rest1 == 2420 and t_unlock1 == 30
            and t_lock_code == 5 and t_lock_point == 0,
            f"rows={t_rows1} rest={t_rest1} unlock={t_unlock1} "
            f"lock={t_lock_code}/{t_lock_point}")

        mail_draw(talent, mail_grant(talent, MAIL_BOX, MAIL_TID, "talent fruit",
                                     20035, 100000))
        mail_draw(talent, mail_grant(talent, MAIL_BOX, MAIL_TID, "talent diamond",
                                     20008, 1000))
        t_bag_before = dict(bag_items(talent)).get(20035, 0)
        first = talent_study(talent, 12000)
        t_bag_first = dict(bag_items(talent)).get(20035, 0)
        failures += not step(
            "first study 12000->12001 costs one 20035 and pushes rest points",
            first[0] == 1 and first[1] == 12001 and first[4] == 10
            and t_bag_first == t_bag_before - 1,
            f"first={first} fruit={t_bag_before}->{t_bag_first}")
        loop_ok = True
        loop_bad = None
        for point_id in range(12002, 12201):
            code, ret_point, _, _, _ = talent_study(talent, 12000)
            if code != 1 or ret_point != point_id:
                loop_ok = False
                loop_bad = (point_id, code, ret_point)
                break
        t_rows200, t_rest200, _ = talent_info(talent)
        failures += not step(
            "studying rank-0 points 12002..12200 reaches the 200-point frontier",
            loop_ok and len(t_rows200) == 200
            and t_rows200[-1][0] == 12200 and t_rows200[-1][1] == 0,
            f"ok={loop_ok} bad={loop_bad} rows={len(t_rows200)} "
            f"last={t_rows200[-1] if t_rows200 else None} rest={t_rest200}")
        rank_blocked = talent_study(talent, 12000)
        t_rows_blocked, t_rest_blocked, _ = talent_info(talent)
        failures += not step(
            "rank-up 12201 needs costtype3 item 20147 x60 and is refused while absent",
            rank_blocked[0] == 6 and rank_blocked[1] == 12201
            and len(t_rows_blocked) == 200 and t_rest_blocked == t_rest200,
            f"reply={rank_blocked} rows={len(t_rows_blocked)} rest={t_rest_blocked}")
        mail_draw(talent, mail_grant(talent, MAIL_BOX, MAIL_TID, "talent rank item 2",
                                     20147, 60))
        rank_ok = talent_study(talent, 12000)
        t_rank_20147 = dict(bag_items(talent)).get(20147, 0)
        t_rows201, t_rest201, _ = talent_info(talent)
        failures += not step(
            "mailing 60x20147 unlocks rank 1 point 12201 and consumes the stack",
            rank_ok[0] == 1 and rank_ok[1] == 12201 and t_rank_20147 == 0
            and len(t_rows201) == 201 and t_rows201[-1][0] == 12201
            and t_rest201 == t_rest200 - 1,
            f"reply={rank_ok} item={t_rank_20147} rows={len(t_rows201)} "
            f"rest={t_rest200}->{t_rest201}")
        undo_ok = talent_undo(talent, 12000)
        t_rows_undo, t_rest_undo, _ = talent_info(talent)
        undo_missing = talent_undo(talent, 99999)
        failures += not step(
            "cs_talent_undo drops the frontier point and refunds its rest point",
            undo_ok == 1 and len(t_rows_undo) == 200
            and t_rows_undo[-1][0] == 12200 and t_rest_undo == t_rest201 + 1
            and undo_missing == 2,
            f"undo={undo_ok} rows={len(t_rows_undo)} "
            f"last={t_rows_undo[-1] if t_rows_undo else None} "
            f"rest={t_rest_undo} missing={undo_missing}")

        talent.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute(
            "UPDATE role_talent SET cooldown_until=? WHERE talent_id=12000",
            (int(time.time()) + 600,))
        con.commit()
        con.close()
        server.start()
        talent = login(args.port, talent_acct)
        t_rows_cd, t_rest_cd, _ = talent_info(talent)
        cd_block = talent_study(talent, 12000)
        t_need_gold = cd_block[3]
        t_diamond_before = role_snapshot(talent)["gold"]
        cd_ok = talent_cd(talent, 12000)
        t_diamond_after = role_snapshot(talent)["gold"]
        cd_again = talent_cd(talent, 12000)
        t_rows_after_cd, _, _ = talent_info(talent)
        failures += not step(
            "active cooldown blocks study (code 4 with needGold) and "
            "cs_talent_cooldown spends diamonds then clears it",
            len(t_rows_cd) == 200 and t_rows_cd[-1][1] > int(time.time())
            and cd_block[0] == 4 and t_need_gold > 0 and cd_ok == 1
            and cd_again == 2
            and 1 <= t_diamond_before - t_diamond_after <= t_need_gold
            and t_rows_after_cd[-1][1] == 0,
            f"rows={len(t_rows_cd)} last_cd={t_rows_cd[-1] if t_rows_cd else None} "
            f"block={cd_block} cd={cd_ok}/{cd_again} "
            f"diamond={t_diamond_before}->{t_diamond_after}")
        t_diamond_before_buy = role_snapshot(talent)["gold"]
        buy_reply = Reader(talent.call(0x2779, struct.pack(">B", 7)).payload)
        buy_status, buy_type = buy_reply.u8(), buy_reply.u8()
        buy_field1, buy_times = buy_reply.u16(), buy_reply.u16()
        buy_done = buy_reply.pos == len(buy_reply.data)
        buy_diamond_after = role_snapshot(talent)["gold"]
        buy_snap = role_snapshot(talent)
        failures += not step(
            "cs_role_buy_energy type 7 buys a study time and updates role_info "
            "field 44",
            buy_status == 1 and buy_type == 7 and buy_field1 == 0
            and buy_times == 2 and buy_done
            and t_diamond_before_buy - buy_diamond_after == 50
            and buy_snap["talent_study_buy_times"] == 2,
            f"reply=({buy_status},{buy_type},{buy_field1},{buy_times},{buy_done}) "
            f"diamond={t_diamond_before_buy}->{buy_diamond_after} "
            f"field44={buy_snap['talent_study_buy_times']}")
        t_before_restart_rest = talent_info(talent)[1]
        t_before_restart_diamond = buy_diamond_after
        talent.close()
        server.kill()
        server.start()
        talent2 = login(args.port, talent_acct)
        t_rows2, t_rest2, _ = talent_info(talent2)
        t_snap2 = role_snapshot(talent2)
        con = sqlite3.connect(args.db)
        t_db_rows = con.execute(
            "SELECT talent_id,now_active,cooldown_until FROM role_talent "
            "WHERE role_id=(SELECT id FROM role WHERE name=?)",
            (talent_acct,)).fetchall()
        t_db_meta = con.execute(
            "SELECT study_buy_times FROM role_talent_meta "
            "WHERE role_id=(SELECT id FROM role WHERE name=?)",
            (talent_acct,)).fetchall()
        con.close()
        talent2.close()
        failures += not step(
            "talent frontier, cleared cooldown, type-7 buy times and wallet "
            "survive SIGKILL",
            len(t_rows2) == 200 and t_rows2[-1][0] == 12200
            and t_rest2 == t_before_restart_rest
            and t_snap2["talent_study_buy_times"] == 2
            and t_snap2["gold"] == t_before_restart_diamond
            and t_db_rows == [(12000, 200, 0)]
            and t_db_meta == [(2,)],
            f"rows={len(t_rows2)} last={t_rows2[-1] if t_rows2 else None} "
            f"rest={t_rest2}/{t_before_restart_rest} "
            f"field44={t_snap2['talent_study_buy_times']} "
            f"gold={t_snap2['gold']}/{t_before_restart_diamond} "
            f"db={t_db_rows}/{t_db_meta}")

        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE role_talent")
        con.execute("DROP TABLE role_talent_meta")
        con.execute("PRAGMA user_version=55")
        con.commit()
        con.close()
        server.start()
        talent_legacy = login(args.port, account + "tal80legacy")
        t_legacy_info = talent_info(talent_legacy)
        talent_legacy.close()
        con = sqlite3.connect(args.db)
        t_legacy_version = con.execute("PRAGMA user_version").fetchone()[0]
        t_legacy_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND name IN "
            "('role_talent','role_talent_meta') ORDER BY name").fetchall()]
        t_legacy_cols = [row[1] for row in con.execute(
            "PRAGMA table_info(role_talent)").fetchall()]
        t_legacy_meta_cols = [row[1] for row in con.execute(
            "PRAGMA table_info(role_talent_meta)").fetchall()]
        con.close()
        failures += not step(
            "a v55 database migrates idempotently to v56 with role_talent and "
            "role_talent_meta",
            t_legacy_version == SCHEMA_VERSION
            and t_legacy_tables == ["role_talent", "role_talent_meta"]
            and t_legacy_cols == ["role_id", "talent_id", "now_active",
                                  "cooldown_until"]
            and t_legacy_meta_cols == ["role_id", "study_buy_times"]
            and t_legacy_info[0] == [] and t_legacy_info[1] == 0
            and t_legacy_info[2] == 30,
            f"version={t_legacy_version} tables={t_legacy_tables} "
            f"cols={t_legacy_cols} meta={t_legacy_meta_cols} "
            f"info={t_legacy_info}")

        print("phase 81: M46g 复核 — 槽位 0..7、mirage 免星级、mirage 多槽与只按已穿戴奖章判定")
        md81_acct = account + "md81"
        md81 = login(args.port, md81_acct)
        md81_ger_r = Reader(md81.call(0x28A1).payload)
        md81_ger_r.u16(); md81_ger_r.u16()
        md81_ger_count = md81_ger_r.u16()
        md81_ger_uid = md81_ger_r.u64()
        md81_get1 = Reader(md81.call(0x4D5F, struct.pack(">I", 1)).payload).u8()
        md81_get2 = Reader(md81.call(0x4D5F, struct.pack(">I", 2)).payload).u8()
        md81_info0 = medal_infos(md81)
        md81_uids = {row["item"]: row["uid"] for row in md81_info0}
        md81_uid1 = md81_uids.get(43001, 0)
        md81_uid2 = md81_uids.get(43002, 0)
        md81.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE ger SET star=8 WHERE id=?", (md81_ger_uid,))
        md81_role_id = con.execute(
            "SELECT r.id FROM role r JOIN account a ON a.id=r.account_id "
            "WHERE a.name=?", (md81_acct,)).fetchone()[0]
        md81_cur = con.execute(
            "INSERT INTO ger(role_id,type_id,star,level,exp) VALUES(?1,50000,2,1,0)",
            (md81_role_id,))
        md81_mirage_uid = md81_cur.lastrowid
        con.commit()
        con.close()
        server.start()
        md81 = login(args.port, md81_acct)
        md81_alpha_trans = Reader(md81.call(
            0x4D6A, struct.pack(">QB", md81_uid1, 1)).payload).u8()
        md81_alpha_wear = Reader(md81.call(
            0x4D68, struct.pack(">QQBBB", md81_uid1, md81_ger_uid, 7, 1, 0)).payload).u8()
        md81_after = {row["item"]: row for row in medal_infos(md81)}
        md81_normal_star8 = Reader(md81.call(
            0x4D68, struct.pack(">QQBBB", md81_uid2, md81_ger_uid, 7, 1, 0)).payload).u8()
        md81_bad_get = Reader(md81.call(
            0x4D5F, struct.pack(">I", 999)).payload).u8()

        # Mirage (type 50000) bypasses the normal/alpha star gate, supports the
        # shadow detail path (mirror=1, pos=0..7), and keeps the slot/subtype
        # checks. Claim tasks 3/5/7/9 to cover normal, alpha and shadow kinds.
        md81_claims = {}
        for tid in (3, 4, 5, 7, 9):
            rr = Reader(md81.call(0x4D5F, struct.pack(">I", tid)).payload)
            md81_claims[tid] = (rr.u8(), rr.u32())
        md81_uids = {row["item"]: row["uid"] for row in medal_infos(md81)}
        md81_mirage_pos0 = Reader(md81.call(
            0x4D68, struct.pack(">QQBBB", md81_uids[43002], md81_mirage_uid,
                                0, 1, 1)).payload).u8()
        md81_mirage_alpha = Reader(md81.call(
            0x4D6A, struct.pack(">QB", md81_uids[43003], 1)).payload).u8()
        md81_mirage_alpha_wear = Reader(md81.call(
            0x4D68, struct.pack(">QQBBB", md81_uids[43003], md81_mirage_uid,
                                1, 1, 0)).payload).u8()
        md81_mirage_normal = Reader(md81.call(
            0x4D68, struct.pack(">QQBBB", md81_uids[43005], md81_mirage_uid,
                                2, 1, 0)).payload).u8()
        md81_mirage_slot_conflict = Reader(md81.call(
            0x4D68, struct.pack(">QQBBB", md81_uids[43004], md81_mirage_uid,
                                2, 1, 0)).payload).u8()
        md81_mirage_subtype = Reader(md81.call(
            0x4D68, struct.pack(">QQBBB", md81_uids[43007], md81_mirage_uid,
                                4, 1, 0)).payload).u8()
        md81_mirage_pos8 = Reader(md81.call(
            0x4D68, struct.pack(">QQBBB", md81_uids[43007], md81_mirage_uid,
                                8, 1, 0)).payload).u8()
        md81_mirage_shadow_trans = Reader(md81.call(
            0x4D6A, struct.pack(">QB", md81_uids[43004], 2)).payload).u8()
        md81_mirage_shadow_wear = Reader(md81.call(
            0x4D68, struct.pack(">QQBBB", md81_uids[43004], md81_mirage_uid,
                                4, 1, 1)).payload).u8()
        md81_mirage_unwear = Reader(md81.call(
            0x4D68, struct.pack(">QQBBB", md81_uids[43004], md81_mirage_uid,
                                4, 0, 1)).payload).u8()
        md81_mirage_rows = medal_infos(md81)
        md81_mirage_by_item = {row["item"]: row for row in md81_mirage_rows}
        md81.close()
        failures += not step(
            "normal pos 7 alpha wears on star 8, normal is refused with status "
            "2, an unknown task id returns 1 and mirage type 50000 accepts "
            "pos 0 / alpha / shadow mirror=1",
            md81_ger_count >= 1 and md81_get1 == 0 and md81_get2 == 0
            and md81_uid1 > 0 and md81_uid2 > 0
            and md81_alpha_trans == 0 and md81_alpha_wear == 0
            and md81_after.get(43001, {}).get("kind") == 1
            and md81_after.get(43001, {}).get("slot") == 7
            and md81_after.get(43001, {}).get("ger") == md81_ger_uid
            and md81_normal_star8 == 2 and md81_bad_get == 1
            and md81_mirage_uid > 0
            and md81_claims == {3: (0, 3), 4: (0, 4), 5: (0, 5),
                                7: (0, 7), 9: (0, 9)}
            and md81_mirage_pos0 == 0
            and md81_mirage_alpha == 0 and md81_mirage_alpha_wear == 0
            and md81_mirage_normal == 0
            and md81_mirage_slot_conflict == 1 and md81_mirage_subtype == 2
            and md81_mirage_pos8 == 2
            and md81_mirage_shadow_trans == 0 and md81_mirage_shadow_wear == 0
            and md81_mirage_unwear == 0
            and md81_mirage_by_item.get(43002, {}).get("ger") == md81_mirage_uid
            and md81_mirage_by_item.get(43002, {}).get("slot") == 0
            and md81_mirage_by_item.get(43003, {}).get("kind") == 1
            and md81_mirage_by_item.get(43003, {}).get("slot") == 1
            and md81_mirage_by_item.get(43005, {}).get("slot") == 2
            and md81_mirage_by_item.get(43004, {}).get("kind") == 2
            and md81_mirage_by_item.get(43004, {}).get("ger") == 0
            and md81_mirage_by_item.get(43004, {}).get("slot") == 0,
            f"normal={md81_alpha_trans}/{md81_alpha_wear}/"
            f"{md81_normal_star8}/{md81_bad_get} after={md81_after.get(43001)} "
            f"mirage={md81_mirage_uid} claims={md81_claims} "
            f"pos0={md81_mirage_pos0} alpha={md81_mirage_alpha}/"
            f"{md81_mirage_alpha_wear} normal={md81_mirage_normal} "
            f"slot/subtype/pos8={md81_mirage_slot_conflict}/"
            f"{md81_mirage_subtype}/{md81_mirage_pos8} "
            f"shadow={md81_mirage_shadow_trans}/{md81_mirage_shadow_wear}/"
            f"{md81_mirage_unwear} rows={md81_mirage_by_item}")

        print("phase 82: M46f mega 第 5 槽觉醒/重铸消耗")
        m82_acct = account + "aw82mega"
        m82 = login(args.port, m82_acct)
        m82.close()
        server.kill()
        con = sqlite3.connect(args.db)
        m82_role = con.execute(
            "SELECT r.id FROM role r JOIN account a ON a.id=r.account_id "
            "WHERE a.name=?", (m82_acct,)).fetchone()[0]
        m82_target = con.execute(
            "INSERT INTO ger(role_id,type_id,star,level,exp) VALUES(?1,7130,20,1,0)",
            (m82_role,)).lastrowid
        for _ in range(9):
            con.execute(
                "INSERT INTO ger(role_id,type_id,star,level,exp) "
                "VALUES(?1,7130,7,1,0)", (m82_role,))
        con.execute("UPDATE role SET gold=400000000 WHERE id=?", (m82_role,))
        for item_id, count in ((20043, 10000), (7805, 5), (7270, 5)):
            con.execute(
                "INSERT INTO item(role_id,item_id,count) VALUES(?,?,?) "
                "ON CONFLICT(role_id,item_id) DO UPDATE SET count=excluded.count",
                (m82_role, item_id, count))
        con.commit()
        con.close()
        server.start()

        def m82_awake(cli: "Client") -> dict:
            rr = Reader(cli.call(CMD_GER_INFO).payload)
            rr.u16(); rr.u16()
            out = {}
            for _ in range(rr.u16()):
                uid = rr.u64(); type_id = rr.u16(); star = rr.u16(); rr.u16()
                rr.u64(); rr.u64(); rr.u128(); rr.u64(); rr.u64()
                rows = []
                for _ in range(rr.u16()):
                    slot = rr.u8(); skill = rr.u32(); active = rr.u8()
                    ids = tuple(rr.u32() for _ in range(rr.u16()))
                    rows.append((slot, skill, active, ids))
                for _ in range(rr.u16()):
                    rr.u8(); rr.u32(); rr.u32()
                rr.u32(); rr.u32(); rr.u8(); rr.u8(); rr.u64()
                for _ in range(rr.u16()):
                    rr.u8(); rr.u8(); rr.u32()
                out[uid] = {"type_id": type_id, "star": star, "awake": rows}
            assert rr.pos == len(rr.data)
            return out

        m82 = login(args.port, m82_acct)
        m82_act = []
        for slot in range(1, 6):
            rr = Reader(m82.call(0x5079, struct.pack(">QB", m82_target, slot)).payload)
            status = rr.u8()
            skill = rr.u32() if status == 1 else 0
            uid = rr.u64() if status == 1 else 0
            out_slot = rr.u8() if status == 1 else 0
            m82_act.append((status, skill, uid, out_slot,
                            rr.pos == len(rr.data)))
        m82_after = m82_awake(m82)
        m82_rows = m82_after[m82_target]["awake"]
        m82_coin = role_snapshot(m82)["coin"]
        m82_bag0 = dict(bag_items(m82))
        m82_recast = Reader(m82.call(
            0x507B, struct.pack(">QBB", m82_target, 5, 1)).payload)
        m82_recast_status = m82_recast.u8()
        m82_recast_n = m82_recast.u16()
        m82_recast_ids = tuple(m82_recast.u32() for _ in range(m82_recast_n))
        m82_recast_uid = m82_recast.u64()
        m82_recast_slot = m82_recast.u8()
        m82_recast_done = m82_recast.pos == len(m82_recast.data)
        m82_bag1 = dict(bag_items(m82))
        m82_recast_after = m82_awake(m82)[m82_target]["awake"]
        m82_bad = Reader(m82.call(
            0x507B, struct.pack(">QBB", m82_target, 5, 0)).payload).u8()
        m82_coin2 = role_snapshot(m82)["coin"]
        m82.close()
        server.kill()
        server.start()
        m82 = login(args.port, m82_acct)
        m82_kept = m82_awake(m82)[m82_target]["awake"]
        m82.close()
        failures += not step(
            "mega 7130 unlocks five awake slots via class-1 costs and slot-5 "
            "recast charges 30x20043 + 1x7805 + 1x7270",
            len(m82_act) == 5
            and all(a[0] == 1 and a[1] > 0 and a[2] == m82_target
                    and a[3] == i + 1 and a[4]
                    for i, a in enumerate(m82_act))
            and len(m82_rows) == 5
            and all(row[0] == i + 1 and row[1] > 0 and row[2] == 0
                    and row[3] == () for i, row in enumerate(m82_rows))
            and m82_coin == 100000000
            and m82_bag0.get(20043) == 4100
            and m82_bag0.get(7805) == 5 and m82_bag0.get(7270) == 5
            and m82_recast_status == 1 and m82_recast_n == 1
            and len(m82_recast_ids) == 1 and m82_recast_ids[0] > 0
            and m82_recast_uid == m82_target and m82_recast_slot == 5
            and m82_recast_done and m82_bad == 4
            and m82_bag1.get(20043) == 4070
            and m82_bag1.get(7805) == 4 and m82_bag1.get(7270) == 4
            and m82_coin2 == 100000000
            and m82_recast_after[4] == (5, m82_rows[4][1], 0,
                                        m82_recast_ids)
            and m82_kept == m82_recast_after,
            f"act={m82_act} rows={m82_rows} coin={m82_coin} "
            f"bag0=({m82_bag0.get(20043)},{m82_bag0.get(7805)},"
            f"{m82_bag0.get(7270)}) recast={m82_recast_status}/"
            f"{m82_recast_n}/{m82_recast_ids}/{m82_recast_uid}/"
            f"{m82_recast_slot}/{m82_recast_done}/{m82_bad} "
            f"bag1=({m82_bag1.get(20043)},{m82_bag1.get(7805)},"
            f"{m82_bag1.get(7270)}) coin2={m82_coin2} "
            f"after={m82_recast_after} kept={m82_kept}")

        print("phase 83: M46i 训练师专精协议 (0x3B61/63/65) 与 role_trainer 持久化 (schema v57)")
        m83_acct = account + "tr83"
        m83 = login(args.port, m83_acct)

        def m83_info(cli: "Client") -> tuple[int, int, int]:
            rr = Reader(cli.call(0x3B61).payload)
            out = (rr.u16(), rr.u32(), rr.u32())
            assert rr.pos == len(rr.data)
            return out

        def m83_select(cli: "Client", spec: int) -> int:
            rr = Reader(cli.call(0x3B63, struct.pack(">H", spec)).payload)
            code = rr.u8()
            assert rr.pos == len(rr.data)
            return code

        def m83_clear(cli: "Client") -> int:
            rr = Reader(cli.call(0x3B65).payload)
            code = rr.u8()
            assert rr.pos == len(rr.data)
            return code

        def m83_select_starter(cli: "Client", type_id: int) -> int:
            rr = Reader(cli.call(0x27C6, struct.pack(">H", type_id)).payload)
            code = rr.u8()
            assert rr.pos == len(rr.data)
            return code

        def m83_starter_types(cli: "Client") -> list[int]:
            rr = Reader(cli.call(CMD_GER_INFO).payload)
            rr.u16(); rr.u16()
            out = [read_ger_record(rr)["type_id"] for _ in range(rr.u16())]
            assert rr.pos == len(rr.data)
            return out

        m83_starter0 = m83_starter_types(m83)
        m83_info0 = m83_info(m83)
        m83_bad_low = m83_select(m83, 1000)
        m83_bad_high = m83_select(m83, 1005)
        m83_info_bad = m83_info(m83)
        m83_sel1 = m83_select(m83, 1001)
        m83_starter_fallback = (m83_select_starter(m83, 0),
                                m83_starter_types(m83))
        m83_info1 = m83_info(m83)
        m83.close()
        server.kill()
        con = sqlite3.connect(args.db)
        m83_row1 = con.execute(
            "SELECT trainer_id,special_id FROM role_trainer "
            "WHERE role_id=(SELECT id FROM role WHERE name=?)",
            (m83_acct,)).fetchall()
        con.close()
        server.start()
        m83 = login(args.port, m83_acct)
        m83_info_kept = m83_info(m83)
        m83_starter_kept = m83_starter_types(m83)
        m83_sel2 = m83_select(m83, 1002)
        m83_info2 = m83_info(m83)
        m83_clear_ok = m83_clear(m83)
        m83_info_cleared = m83_info(m83)
        m83.close()
        failures += not step(
            "cs_trSpecial_info/select/clear round-trip and 1001+select persists "
            "through SIGKILL while invalid ids are refused",
            m83_info0 == (0, 0, 0) and m83_bad_low == 0 and m83_bad_high == 0
            and m83_info_bad == (0, 0, 0) and m83_sel1 == 1
            and m83_info1 == (1001, 0, 0) and m83_row1 == [(0, 1001)]
            and m83_info_kept == (1001, 0, 0) and m83_sel2 == 1
            and m83_info2 == (1002, 0, 0) and m83_clear_ok == 1
            and m83_info_cleared == (0, 0, 0),
            f"info0={m83_info0} bad={m83_bad_low}/{m83_bad_high}/"
            f"{m83_info_bad} sel1={m83_sel1}/{m83_info1} row1={m83_row1} "
            f"kept={m83_info_kept} sel2={m83_sel2}/{m83_info2} "
            f"clear={m83_clear_ok}/{m83_info_cleared}")
        failures += not step(
            "cs_role_select_ger fallback uses the specialization starter 5100 "
            "and the choice persists through SIGKILL",
            m83_starter0 == [5020]
            and m83_starter_fallback == (1, [5100])
            and m83_starter_kept == [5100],
            f"starter0={m83_starter0} fallback={m83_starter_fallback} "
            f"kept={m83_starter_kept}")

        server.kill()
        con = sqlite3.connect(args.db)
        m83_row_gone = con.execute(
            "SELECT trainer_id,special_id FROM role_trainer "
            "WHERE role_id=(SELECT id FROM role WHERE name=?)",
            (m83_acct,)).fetchall()
        con.close()
        server.start()
        m83 = login(args.port, m83_acct)
        m83_info_after_clear = m83_info(m83)
        m83.close()
        failures += not step(
            "cleared trainer specialization deletes the role_trainer row and "
            "stays cleared after SIGKILL",
            m83_row_gone == [] and m83_info_after_clear == (0, 0, 0),
            f"row={m83_row_gone} info={m83_info_after_clear}")

        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE role_trainer")
        con.execute("PRAGMA user_version=56")
        con.commit()
        con.close()
        server.start()
        m83_legacy = login(args.port, account + "tr83legacy")
        m83_legacy_info = m83_info(m83_legacy)
        m83_legacy.close()
        con = sqlite3.connect(args.db)
        m83_version = con.execute("PRAGMA user_version").fetchone()[0]
        m83_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND "
            "name='role_trainer'").fetchall()]
        m83_cols = [row[1] for row in con.execute(
            "PRAGMA table_info(role_trainer)").fetchall()]
        con.close()
        failures += not step(
            "a v56 database migrates idempotently to v57 with role_trainer",
            m83_version == SCHEMA_VERSION and m83_tables == ["role_trainer"]
            and m83_cols == ["role_id", "trainer_id", "special_id"]
            and m83_legacy_info == (0, 0, 0),
            f"version={m83_version} tables={m83_tables} cols={m83_cols} "
            f"info={m83_legacy_info}")

        print("phase 84: M47 幻影队伍协议 (0x4DBD/4DC1/4DC3/4DC5) 与 role_mirage_team 持久化 (schema v58)")
        m84_acct = account + "shadow84"
        m84 = login(args.port, m84_acct)
        m84_starter_r = Reader(m84.call(0x28A1).payload)
        m84_starter_r.u16(); m84_starter_r.u16()
        m84_starter_count = m84_starter_r.u16()
        m84_starter_uid = m84_starter_r.u64()
        m84.close()
        server.kill()
        con = sqlite3.connect(args.db)
        m84_role_id = con.execute(
            "SELECT r.id FROM role r JOIN account a ON a.id=r.account_id "
            "WHERE a.name=?", (m84_acct,)).fetchone()[0]
        m84_cur1 = con.execute(
            "INSERT INTO ger(role_id,type_id,star,level,exp) VALUES(?1,50000,2,1,0)",
            (m84_role_id,))
        m84_uid1 = m84_cur1.lastrowid
        m84_cur2 = con.execute(
            "INSERT INTO ger(role_id,type_id,star,level,exp) VALUES(?1,50010,2,1,0)",
            (m84_role_id,))
        m84_uid2 = m84_cur2.lastrowid
        con.commit()
        con.close()
        server.start()
        m84 = login(args.port, m84_acct)

        def m84_list(cli: "Client") -> list[tuple[int, int, int]]:
            rr = Reader(cli.call(0x4DBD).payload)
            rows = []
            for _ in range(rr.u16()):
                uid = rr.u64(); slot = rr.u8(); extra = rr.u16()
                assert extra == 0
                rows.append((uid, slot, extra))
            assert rr.pos == len(rr.data)
            return rows

        def m84_standup(cli: "Client", slot: int, uid: int):
            rr = Reader(cli.call(0x4DC1, struct.pack(">BQ", slot, uid)).payload)
            status = rr.u8()
            out = (status,)
            if status == 0:
                out = (status, rr.u64(), rr.u8(), rr.u16())
            assert rr.pos == len(rr.data)
            return out

        def m84_unload(cli: "Client", slot: int):
            rr = Reader(cli.call(0x4DC3, struct.pack(">B", slot)).payload)
            status = rr.u8()
            out = (status,)
            if status == 0:
                out = (status, rr.u8())
            assert rr.pos == len(rr.data)
            return out

        def m84_move(cli: "Client", src: int, dst: int):
            rr = Reader(cli.call(0x4DC5, struct.pack(">BB", src, dst)).payload)
            status = rr.u8()
            out = (status,)
            if status == 0:
                out = (status, rr.u8(), rr.u8())
            assert rr.pos == len(rr.data)
            return out

        m84_list0 = m84_list(m84)
        m84_bad_slots = (m84_standup(m84, 0, m84_uid1),
                         m84_standup(m84, 8, m84_uid1))
        m84_bad_uid = (m84_standup(m84, 1, 999999),
                       m84_standup(m84, 1, m84_starter_uid))
        m84_unload_empty = (m84_unload(m84, 1),
                            m84_unload(m84, 0),
                            m84_unload(m84, 8))
        m84_move_empty = (m84_move(m84, 1, 2),
                          m84_move(m84, 0, 1),
                          m84_move(m84, 1, 8))
        failures += not step(
            "cs_mirage_gerlist empty and standup/unload/move reject bad slots, "
            "non-owned or non-mirage spirits on a seeded role",
            m84_starter_count >= 1 and m84_list0 == []
            and m84_bad_slots == ((1,), (1,))
            and m84_bad_uid == ((2,), (2,))
            and m84_unload_empty == ((2,), (1,), (1,))
            and m84_move_empty == ((2,), (1,), (1,)),
            f"list0={m84_list0} slots={m84_bad_slots} uid={m84_bad_uid} "
            f"unload={m84_unload_empty} move={m84_move_empty}")

        m84_add1 = m84_standup(m84, 3, m84_uid1)
        m84_duplicate = m84_standup(m84, 4, m84_uid1)
        m84_occupied = m84_standup(m84, 3, m84_uid2)
        m84_add2 = m84_standup(m84, 1, m84_uid2)
        m84_list1 = m84_list(m84)
        m84_move_to_empty = m84_move(m84, 3, 2)
        m84_list2 = m84_list(m84)
        m84_move_swap = m84_move(m84, 1, 2)
        m84_list3 = m84_list(m84)
        m84_move_bad_src = m84_move(m84, 5, 1)
        m84_unload1 = m84_unload(m84, 1)
        m84_list4 = m84_list(m84)
        m84_unload_last = m84_unload(m84, 2)
        m84_list5 = m84_list(m84)
        m84.close()
        server.kill()
        con = sqlite3.connect(args.db)
        m84_rows_saved = con.execute(
            "SELECT slot,ger_id FROM role_mirage_team WHERE role_id=? "
            "ORDER BY slot", (m84_role_id,)).fetchall()
        con.close()
        server.start()
        m84 = login(args.port, m84_acct)
        m84_list_kept = m84_list(m84)
        failures += not step(
            "mirage standup/list/swap/unload round-trip, last member refused, "
            "and the surviving slot persists through SIGKILL",
            m84_add1 == (0, m84_uid1, 3, 0)
            and m84_duplicate == (1,)
            and m84_occupied == (3,)
            and m84_add2 == (0, m84_uid2, 1, 0)
            and m84_list1 == [(m84_uid2, 1, 0), (m84_uid1, 3, 0)]
            and m84_move_to_empty == (0, 3, 2)
            and m84_list2 == [(m84_uid2, 1, 0), (m84_uid1, 2, 0)]
            and m84_move_swap == (0, 1, 2)
            and m84_list3 == [(m84_uid1, 1, 0), (m84_uid2, 2, 0)]
            and m84_move_bad_src == (2,)
            and m84_unload1 == (0, 1)
            and m84_list4 == [(m84_uid2, 2, 0)]
            and m84_unload_last == (3,)
            and m84_list5 == [(m84_uid2, 2, 0)]
            and m84_rows_saved == [(2, m84_uid2)]
            and m84_list_kept == [(m84_uid2, 2, 0)],
            f"uids=({m84_uid1},{m84_uid2},starter={m84_starter_uid}) "
            f"add1={m84_add1} dup={m84_duplicate} occ={m84_occupied} "
            f"add2={m84_add2} lists={m84_list1}/{m84_list2}/{m84_list3}/"
            f"{m84_list4}/{m84_list5} move={m84_move_to_empty}/"
            f"{m84_move_swap}/{m84_move_bad_src} unload={m84_unload1}/"
            f"{m84_unload_last} saved={m84_rows_saved} kept={m84_list_kept}")

        m84_unload_last_kept = m84_unload(m84, 2)
        m84_list_after_refusal = m84_list(m84)
        m84.close()
        failures += not step(
            "last mirage team member remains protected after restart",
            m84_unload_last_kept == (3,)
            and m84_list_after_refusal == [(m84_uid2, 2, 0)],
            f"uid2={m84_uid2} unload={m84_unload_last_kept} list={m84_list_after_refusal}")

        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE role_mirage_team")
        con.execute("PRAGMA user_version=57")
        con.commit()
        con.close()
        server.start()
        m84_legacy = login(args.port, account + "shadow84legacy")
        m84_legacy_list = m84_list(m84_legacy)
        m84_legacy.close()
        con = sqlite3.connect(args.db)
        m84_version = con.execute("PRAGMA user_version").fetchone()[0]
        m84_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND "
            "name='role_mirage_team'").fetchall()]
        m84_cols = [row[1] for row in con.execute(
            "PRAGMA table_info(role_mirage_team)").fetchall()]
        con.close()
        failures += not step(
            "a v57 database migrates idempotently to v58 with role_mirage_team",
            m84_version == SCHEMA_VERSION
            and m84_tables == ["role_mirage_team"]
            and m84_cols == ["role_id", "slot", "ger_id"]
            and m84_legacy_list == [],
            f"version={m84_version} tables={m84_tables} cols={m84_cols} "
            f"list={m84_legacy_list}")

        print("phase 85: M48 训练师职业修为与战斗技能协议 (0x40D9/0x40DC/0x410B/0x410E/0x4110) / M49a 战斗被动 与 role_trainer_prof 持久化 (schema v59)")
        m85_acct = account + "prof85"
        m85 = login(args.port, m85_acct)
        m85.close()
        server.kill()
        con = sqlite3.connect(args.db)
        m85_role_id = con.execute(
            "SELECT r.id FROM role r JOIN account a ON a.id=r.account_id "
            "WHERE a.name=?", (m85_acct,)).fetchone()[0]
        # Starter type 20019 at level 100 exceeds the career-1 1e8 power gate.
        m85_starter = con.execute(
            "SELECT id FROM ger WHERE role_id=? ORDER BY id LIMIT 1",
            (m85_role_id,)).fetchone()
        # M50: seed aptitude level 4 (attr_addition 300 = +3%) so the snapshot
        # and dungeon replay both prove the aptitude bonus stacks with career-3
        # trainer skills.
        con.execute(
            "UPDATE ger SET type_id=20019,star=7,level=100,intelligence_lv=4 "
            "WHERE id=?", (m85_starter[0],))
        # Career-2 level 1 wants 100 owned spirits of each star 2..5.
        m85_owned = []
        for m85_star, m85_type in ((2, 12127), (3, 13047),
                                   (4, 24170), (5, 25100)):
            for _ in range(100):
                m85_owned.append((m85_role_id, m85_type, m85_star))
        con.executemany(
            "INSERT INTO ger(role_id,type_id,star,level,exp) "
            "VALUES(?,?,?,1,0)", m85_owned)
        # Career-1 level 1 type-3 compares the page-1 frontier chapterId with
        # num2=1031 ("通过普通副本30章"): clearing chapters 1001..1030 makes the
        # frontier chapter 1031 without requiring chapter 1031 itself cleared.
        # Type-4 wants active talent 42000 > 0.
        con.executemany(
            "INSERT OR REPLACE INTO dungeon_clear(role_id,dungeon_id,stars) "
            "VALUES(?,?,3)",
            [(m85_role_id, m85_dungeon) for m85_dungeon in range(30001, 30301)])
        con.execute(
            "INSERT OR REPLACE INTO role_talent(role_id,talent_id,now_active,"
            "cooldown_until) VALUES(?,42000,1,0)", (m85_role_id,))
        con.execute("UPDATE role SET level=100 WHERE id=?", (m85_role_id,))
        # Level-1/2/3 career upgrades consume 50000/90000/140000 of each
        # 32058..32065; skill upgrades consume 20035 magic fruit.
        for m85_item in [20035] + list(range(32058, 32066)):
            m85_count = 50 if m85_item == 20035 else 200000
            con.execute(
                "INSERT INTO item(role_id,item_id,count) VALUES(?,?,?) "
                "ON CONFLICT(role_id,item_id) DO UPDATE SET count=excluded.count",
                (m85_role_id, m85_item, m85_count))
        con.commit()
        con.close()
        server.start()
        m85 = login(args.port, m85_acct)

        def m85_info(cli: "Client") -> list[tuple[int, int]]:
            rr = Reader(cli.call(0x40D9).payload)
            out = [(rr.u8(), rr.u8()) for _ in range(rr.u16())]
            assert rr.pos == len(rr.data)
            return out

        def m85_starter_record(cli: "Client") -> dict:
            rr = Reader(cli.call(CMD_GER_INFO).payload)
            rr.u16()
            rr.u16()
            for _ in range(rr.u16()):
                rec = read_ger_record(rr)
                if rec["ger_id"] == m85_starter[0]:
                    return rec
            raise AssertionError("starter missing from cs_ger_info")

        m85_base_record = m85_starter_record(m85)
        m85_preview_reply = Reader(m85.call(
            CMD_GER_INTELLIGENCE_PREVIEW,
            struct.pack(">Q", m85_starter[0])).payload)
        m85_preview_reply.u64()
        m85_preview_rows = [(m85_preview_reply.u8(), m85_preview_reply.u8(),
                             m85_preview_reply.u32())
                            for _ in range(m85_preview_reply.u16())]
        assert m85_preview_reply.pos == len(m85_preview_reply.data)
        m85_intel_attack_bonus = next(
            (value for _slot, attr, value in m85_preview_rows if attr == 2), 0)
        m85_intel_hp_bonus = next(
            (value for _slot, attr, value in m85_preview_rows if attr == 3), 0)
        m85_raw_attack = m85_base_record["attack"] - m85_intel_attack_bonus
        m85_raw_hp = m85_base_record["hp"] - m85_intel_hp_bonus

        def m85_uplevel(cli: "Client", career: int):
            rr = Reader(cli.call(0x40DC, struct.pack(">B", career)).payload)
            status = rr.u8()
            out = (status,)
            if status == 1:
                out = (status, rr.u8(), rr.u8())
            assert rr.pos == len(rr.data)
            return out

        def m85_battle_info(cli: "Client") -> list[tuple[int, int]]:
            rr = Reader(cli.call(0x410B).payload)
            out = [(rr.u8(), rr.u16()) for _ in range(rr.u16())]
            assert rr.pos == len(rr.data)
            return out

        def m85_unlock(cli: "Client", skill: int):
            rr = Reader(cli.call(0x4110, struct.pack(">B", skill)).payload)
            status = rr.u8()
            out = (status,)
            if status == 1:
                out = (status, rr.u8())
            assert rr.pos == len(rr.data)
            return out

        def m85_skill_up(cli: "Client", skill: int):
            rr = Reader(cli.call(0x410E, struct.pack(">B", skill)).payload)
            status = rr.u8()
            out = (status,)
            if status == 1:
                out = (status, rr.u8())
            assert rr.pos == len(rr.data)
            return out

        m85_info0 = m85_info(m85)
        m85_battle0 = m85_battle_info(m85)
        m85_gate = (m85_unlock(m85, 1), m85_unlock(m85, 2))
        m85_career1_1 = m85_uplevel(m85, 1)
        m85_unlock1 = m85_unlock(m85, 1)
        m85_unlock1_dup = m85_unlock(m85, 1)
        m85_unlock2 = m85_unlock(m85, 2)
        m85_unlock3_gate = m85_unlock(m85, 3)
        m85_battle1 = m85_battle_info(m85)
        m85_career1_2 = m85_uplevel(m85, 1)
        m85_career1_3 = m85_uplevel(m85, 1)
        m85_career2_1 = m85_uplevel(m85, 2)
        m85_career2_2 = m85_uplevel(m85, 2)
        m85_career2_short = m85_uplevel(m85, 2)
        m85_career1_short = m85_uplevel(m85, 1)
        m85_unlock3 = m85_unlock(m85, 3)
        m85_unlock4 = m85_unlock(m85, 4)
        m85_unlock5_gate = m85_unlock(m85, 5)
        m85_unlock6_gate = m85_unlock(m85, 6)
        m85_battle2 = m85_battle_info(m85)
        m85_skill1_2 = m85_skill_up(m85, 1)
        m85_skill2_2 = m85_skill_up(m85, 2)
        # M49a: career 3 gives battle_trainer_attr rows type 1/2 trainerlv=3:
        # attack value1=800 value2=2 plus break/pen 2, HP value1=8000 value2=2
        # plus armor/resist 2. At skill levels 2 the front spirit gains
        # floor(base*104/100)+1600 attack and floor(baseHp*104/100)+16000 HP.
        m85_boosted_record = m85_starter_record(m85)
        m85_expected_attack = m85_base_record["attack"] * 104 // 100 + 1600
        m85_expected_hp = m85_base_record["hp"] * 104 // 100 + 16000
        m85_fight_reply = Reader(m85.call(
            CMD_BATTLE_CHALLENGE, struct.pack(">BH", 1, DUNGEON_1)).payload)
        m85_fight_status = m85_fight_reply.u8()
        m85_fight_dungeon = m85_fight_reply.u16()
        m85_fight_block = read_fight_block(m85_fight_reply)
        m85_fight_front = next(
            (unit for unit in m85_fight_block["fighters"] if unit["camp"] == 0),
            None)
        m85_skill1_short = m85_skill_up(m85, 1)
        m85_skill3_short = m85_skill_up(m85, 3)
        m85_skill_bad = m85_skill_up(m85, 0)
        m85_skill_locked = m85_skill_up(m85, 5)
        m85_battle3 = m85_battle_info(m85)
        m85_info1 = m85_info(m85)
        m85.close()
        server.kill()
        con = sqlite3.connect(args.db)
        m85_saved = con.execute(
            "SELECT kind,type,level FROM role_trainer_prof WHERE role_id=? "
            "ORDER BY kind,type", (m85_role_id,)).fetchall()
        m85_item_saved = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? AND "
            "(item_id=20035 OR item_id BETWEEN 32058 AND 32065) ORDER BY item_id",
            (m85_role_id,)).fetchall()
        con.close()
        failures += not step(
            "trainerprof career/skill handlers enforce career gates, task "
            "conditions and costs, report max/shortage without consuming, "
            "and persist role_trainer_prof plus consumed items",
            m85_info0 == [] and m85_battle0 == []
            and m85_gate == ((4,), (4,))
            and m85_career1_1 == (1, 1, 1)
            and m85_unlock1 == (1, 1) and m85_unlock1_dup == (4,)
            and m85_unlock2 == (1, 2) and m85_unlock3_gate == (4,)
            and m85_battle1 == [(1, 1), (2, 1)]
            and m85_career1_2 == (1, 2, 1)
            and m85_career1_3 == (1, 3, 1)
            and m85_career2_1 == (1, 1, 2)
            and m85_career2_2 == (1, 2, 2)
            and m85_career2_short == (5,)
            and m85_career1_short == (5,)
            and m85_unlock3 == (1, 3) and m85_unlock4 == (1, 4)
            and m85_unlock5_gate == (4,) and m85_unlock6_gate == (4,)
            and m85_battle2 == [(1, 1), (2, 1), (3, 1), (4, 1)]
            and m85_skill1_2 == (1, 1) and m85_skill2_2 == (1, 2)
            and m85_skill1_short == (4,) and m85_skill3_short == (4,)
            and m85_skill_bad == (2,) and m85_skill_locked == (2,)
            and m85_battle3 == [(1, 2), (2, 2), (3, 1), (4, 1)]
            and m85_info1 == [(1, 3), (2, 2)]
            and m85_saved == [(0, 1, 3), (0, 2, 2),
                              (1, 1, 2), (1, 2, 2), (1, 3, 1), (1, 4, 1)]
            and m85_item_saved == [(20035, 16)] +
                [(m85_item, 10000) for m85_item in range(32058, 32066)],
            f"info0={m85_info0}/{m85_battle0} gate={m85_gate} "
            f"c1={m85_career1_1}/{m85_career1_2}/{m85_career1_3} "
            f"c2={m85_career2_1}/{m85_career2_2}/{m85_career2_short} "
            f"c1short={m85_career1_short} "
            f"unlock={m85_unlock1}/{m85_unlock1_dup}/{m85_unlock2}/"
            f"{m85_unlock3_gate}/{m85_unlock3}/{m85_unlock4}/"
            f"{m85_unlock5_gate}/{m85_unlock6_gate} "
            f"battle={m85_battle1}/{m85_battle2}/{m85_battle3} "
            f"skill={m85_skill1_2}/{m85_skill2_2}/{m85_skill1_short}/"
            f"{m85_skill3_short}/{m85_skill_bad}/{m85_skill_locked} "
            f"info1={m85_info1} saved={m85_saved} "
            f"items={m85_item_saved}")
        failures += not step(
            "M50 aptitude attr_addition (+3%) boosts the live spirit snapshot "
            "before career-3 trainer skills and survives into the battle replay",
            m85_intel_attack_bonus > 0 and m85_intel_hp_bonus > 0
            and m85_raw_attack > 0 and m85_raw_hp > 0
            and m85_raw_attack + m85_raw_attack * 300 // 10000
            == m85_base_record["attack"]
            and m85_raw_hp + m85_raw_hp * 300 // 10000
            == m85_base_record["hp"]
            and m85_boosted_record["intelligence_lv"] == 4,
            f"preview={m85_preview_rows} base={m85_base_record['attack']}/"
            f"{m85_base_record['hp']} raw={m85_raw_attack}/{m85_raw_hp}")
        failures += not step(
            "career-3 battle skills boost spirit snapshots and battle replay "
            "actors (attack x1.04+1600, HP x1.04+16000) and armor/pen apply",
            m85_fight_status == 1 and m85_fight_dungeon == DUNGEON_1
            and m85_boosted_record["attack"] == m85_expected_attack
            and m85_boosted_record["hp"] == m85_expected_hp
            and m85_fight_front is not None
            and m85_fight_front["attack"] == m85_expected_attack
            and m85_fight_front["hp"] == m85_expected_hp
            and m85_fight_front["maxHp"] == m85_expected_hp,
            f"base={m85_base_record['attack']}/{m85_base_record['hp']} "
            f"snapshot={m85_boosted_record['attack']}/{m85_boosted_record['hp']} "
            f"want={m85_expected_attack}/{m85_expected_hp} "
            f"status={m85_fight_status} dungeon={m85_fight_dungeon} "
            f"front={m85_fight_front}")

        server.start()
        m85 = login(args.port, m85_acct)
        m85_info_reloaded = m85_info(m85)
        m85_battle_reloaded = m85_battle_info(m85)
        m85_c2_still_short = m85_uplevel(m85, 2)
        m85_skill_still_short = m85_skill_up(m85, 3)
        m85.close()
        failures += not step(
            "trainerprof career/skill levels and item counts survive SIGKILL",
            m85_info_reloaded == [(1, 3), (2, 2)]
            and m85_battle_reloaded == [(1, 2), (2, 2), (3, 1), (4, 1)]
            and m85_c2_still_short == (5,)
            and m85_skill_still_short == (4,),
            f"info={m85_info_reloaded} battle={m85_battle_reloaded} "
            f"career2={m85_c2_still_short} skill3={m85_skill_still_short}")

        # Battle skill cap comes from battle_trainer_attr lvmax for the current
        # battle-career level: type 1 is 100 at career level 3.
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute(
            "UPDATE role_trainer_prof SET level=100 WHERE role_id=? AND "
            "kind=1 AND type=1", (m85_role_id,))
        con.commit()
        con.close()
        server.start()
        m85 = login(args.port, m85_acct)
        m85_skill_max = m85_skill_up(m85, 1)
        m85.close()
        failures += not step(
            "battle skill uplevel refuses level 100 at career level 3 (cap 100)",
            m85_skill_max == (3,), f"uplevel={m85_skill_max}")

        # Career max is xml/item/trainer_career lvmax (5).
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute(
            "UPDATE role_trainer_prof SET level=5 WHERE role_id=? AND "
            "kind=0 AND type=1", (m85_role_id,))
        con.commit()
        con.close()
        server.start()
        m85 = login(args.port, m85_acct)
        m85_career_max = m85_uplevel(m85, 1)
        m85_info_max = m85_info(m85)
        m85.close()
        failures += not step(
            "trainer career uplevel refuses level 5 (lvmax 5)",
            m85_career_max == (3,) and m85_info_max == [(1, 5), (2, 2)],
            f"uplevel={m85_career_max} info={m85_info_max}")

        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE role_trainer_prof")
        con.execute("PRAGMA user_version=58")
        con.commit()
        con.close()
        server.start()
        m85_legacy = login(args.port, account + "prof85legacy")
        m85_legacy_info = m85_info(m85_legacy)
        m85_legacy_battle = m85_battle_info(m85_legacy)
        m85_legacy.close()
        con = sqlite3.connect(args.db)
        m85_version = con.execute("PRAGMA user_version").fetchone()[0]
        m85_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND "
            "name='role_trainer_prof'").fetchall()]
        m85_cols = [row[1] for row in con.execute(
            "PRAGMA table_info(role_trainer_prof)").fetchall()]
        con.close()
        failures += not step(
            "a v58 database migrates idempotently to v59 with role_trainer_prof",
            m85_version == SCHEMA_VERSION
            and m85_tables == ["role_trainer_prof"]
            and m85_cols == ["role_id", "kind", "type", "level"]
            and m85_legacy_info == [] and m85_legacy_battle == [],
            f"version={m85_version} tables={m85_tables} cols={m85_cols} "
            f"info={m85_legacy_info} battle={m85_legacy_battle}")

        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE arena_replay")
        con.execute("PRAGMA user_version=59")
        con.commit()
        con.close()
        server.start()
        m86_legacy = login(args.port, account + "pvp86legacy")
        m86_reports, m86_reports_done = pvp_replays(m86_legacy)
        m86_unknown = pvp_eight_replay(m86_legacy, 1)
        m86_legacy.close()
        con = sqlite3.connect(args.db)
        m86_version = con.execute("PRAGMA user_version").fetchone()[0]
        m86_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND "
            "name='arena_replay'").fetchall()]
        m86_cols = [row[1] for row in con.execute(
            "PRAGMA table_info(arena_replay)").fetchall()]
        con.close()
        failures += not step(
            "a v59 database migrates idempotently to v60 with arena_replay",
            m86_version == SCHEMA_VERSION
            and m86_tables == ["arena_replay"]
            and m86_cols == ["uid", "role_id", "winner_name", "loser_name",
                             "winner_rank", "created_at", "replay"]
            and m86_reports_done and m86_reports == []
            and m86_unknown["status"] == 2
            and m86_unknown["trailing"] == 0,
            f"version={m86_version} tables={m86_tables} cols={m86_cols} "
            f"reports={m86_reports}/{m86_reports_done} unknown={m86_unknown}")

        print("phase 86: M51 背包/精灵出售 (0x296F/0x28AE) 与金币/物品/精灵持久化 (schema v60)")
        sale86_acct = account + "sale86"
        sale86_probe = login(args.port, sale86_acct)
        sale86_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        sale86_role_id = con.execute(
            "SELECT r.id FROM role r JOIN account a ON a.id=r.account_id "
            "WHERE a.name=?", (sale86_acct,)).fetchone()[0]
        con.execute("UPDATE role SET gold=1000 WHERE id=?", (sale86_role_id,))
        con.executemany(
            "INSERT INTO item(role_id,item_id,count) VALUES(?,?,?)",
            [(sale86_role_id, 33107, 5), (sale86_role_id, 33108, 2),
             (sale86_role_id, 10101, 1)])
        con.executemany(
            "INSERT INTO ger(role_id,type_id,star,level,exp) VALUES(?,?,1,1,0)",
            [(sale86_role_id, 2), (sale86_role_id, 2),
             (sale86_role_id, 9)])
        con.commit()
        con.close()
        server.start()
        sale86 = login(args.port, sale86_acct)
        sale86.call(CMD_VERSION)
        sale86.pushes.clear()

        def sale86_item(cli: "Client", uids: list[int]):
            payload = struct.pack(">H", len(uids))
            payload += b"".join(struct.pack(">Q", uid) for uid in uids)
            rr = Reader(cli.call(0x296F, payload).payload)
            status = rr.u8()
            rows = []
            total = None
            if status == 1:
                rows = [(rr.u8(), rr.u16(), rr.u32())
                        for _ in range(rr.u16())]
                total = rr.u32()
            assert rr.pos == len(rr.data)
            return status, rows, total

        def sale86_ger(cli: "Client", uids: list[int]):
            payload = struct.pack(">H", len(uids))
            payload += b"".join(struct.pack(">Q", uid) for uid in uids)
            rr = Reader(cli.call(0x28AE, payload).payload)
            status = rr.u8()
            rows = []
            if status == 1:
                rows = [(rr.u8(), rr.u16(), rr.u32())
                        for _ in range(rr.u16())]
            assert rr.pos == len(rr.data)
            return status, rows

        sale86_bag0 = dict(bag_items(sale86))
        sale86_gers0 = ger_records(sale86)
        sale86_coin0 = role_snapshot(sale86)["coin"]
        sale86_type2 = [rec["ger_id"] for rec in sale86_gers0
                        if rec["type_id"] == 2]
        sale86_type9 = [rec["ger_id"] for rec in sale86_gers0
                        if rec["type_id"] == 9]
        sale86.call(CMD_VERSION)
        sale86.pushes.clear()
        sale86_sold_item = sale86_item(sale86, [33107])
        sale86_push1 = currency_pushes(sale86)
        sale86.pushes.clear()
        sale86_coin1 = role_snapshot(sale86)["coin"]
        sale86_pushes_after_item = list(sale86.pushes)
        sale86_sold_ger = sale86_ger(sale86, [sale86_type2[0]])
        sale86_push2 = currency_pushes(sale86)
        sale86_ger_del = [p for p in sale86.pushes if p.cmd == 0x28BE]
        sale86.pushes.clear()
        sale86_coin2 = role_snapshot(sale86)["coin"]
        sale86_bag1 = dict(bag_items(sale86))
        sale86_gers1 = ger_records(sale86)
        sale86.close()
        sale86_ok = (
            sale86_coin0 == 1000
            and sale86_bag0 == {3503: 1, 32128: 5, 33107: 5, 33108: 2,
                                10101: 1}
            and sorted(rec["type_id"] for rec in sale86_gers0)
                == [2, 2, 9, 5020]
            and sale86_sold_item == (1, [(1, 33107, 5)], 500)
            and sale86_push1[0] == 1500 and sale86_coin1 == 1500
            and sale86_sold_ger == (1, [(2, 2, 1)])
            and sale86_push2[0] == 2000 and sale86_coin2 == 2000
            and len(sale86_ger_del) == 1
            and sale86_pushes_after_item == []
            and sale86_bag1 == {3503: 1, 32128: 5, 33108: 2, 10101: 1}
            and sorted(rec["type_id"] for rec in sale86_gers1)
                == [2, 9, 5020])
        failures += not step(
            "M51 item/ger sell charges full stacks for 金币 and survives SIGKILL",
            sale86_ok,
            f"coin={sale86_coin0}->{sale86_coin1}->{sale86_coin2} "
            f"bag={sale86_bag0}->{sale86_bag1} "
            f"ger={[r['type_id'] for r in sale86_gers0]}->"
            f"{[r['type_id'] for r in sale86_gers1]} "
            f"item={sale86_sold_item} ger_sale={sale86_sold_ger} "
            f"push1={sale86_push1} push2={sale86_push2}")
        con = sqlite3.connect(args.db)
        sale86_db_gold = con.execute(
            "SELECT gold FROM role WHERE id=?", (sale86_role_id,)).fetchone()[0]
        sale86_db_items = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? ORDER BY item_id",
            (sale86_role_id,)).fetchall()
        sale86_db_gers = con.execute(
            "SELECT type_id,COUNT(*) FROM ger WHERE role_id=? "
            "GROUP BY type_id ORDER BY type_id",
            (sale86_role_id,)).fetchall()
        con.close()
        server.start()
        sale86_reload = login(args.port, sale86_acct)
        sale86_reload_coin = role_snapshot(sale86_reload)["coin"]
        sale86_reload_bag = dict(bag_items(sale86_reload))
        sale86_reload_gers = sorted(
            rec["type_id"] for rec in ger_records(sale86_reload))
        sale86_reload.close()
        failures += not step(
            "M51 sale result is in the role/item/ger tables and reloads cleanly",
            sale86_db_gold == 2000
            and sale86_db_items == [(3503, 1), (10101, 1), (32128, 5),
                                    (33108, 2)]
            and sale86_db_gers == [(2, 1), (9, 1), (5020, 1)]
            and sale86_reload_coin == 2000
            and sale86_reload_bag == {3503: 1, 32128: 5, 33108: 2, 10101: 1}
            and sale86_reload_gers == [2, 9, 5020],
            f"db_gold={sale86_db_gold} db_items={sale86_db_items} "
            f"db_gers={sale86_db_gers} reload_coin={sale86_reload_coin} "
            f"reload_bag={sale86_reload_bag} "
            f"reload_gers={sale86_reload_gers}")

        print("phase 87: M52 任务日常条件 3009/600 与 role_daily 持久化")
        task87_acct = account + "task87"
        task87_probe = login(args.port, task87_acct)
        task87_probe.close()
        con = sqlite3.connect(args.db)
        task87_role_id = con.execute(
            "SELECT r.id FROM role r JOIN account a ON a.id=r.account_id "
            "WHERE a.name=?", (task87_acct,)).fetchone()[0]
        task87_target_id = con.execute(
            "SELECT id FROM role WHERE id!=? ORDER BY id LIMIT 1",
            (task87_role_id,)).fetchone()[0]
        con.execute(
            "INSERT INTO item(role_id,item_id,count) VALUES(?,?,?) "
            "ON CONFLICT(role_id,item_id) DO UPDATE SET count=count+excluded.count",
            (task87_role_id, 30005, 1))
        con.commit()
        con.close()
        server.start()
        task87 = login(args.port, task87_acct)

        def task87_states(cli: "Client") -> dict[int, tuple[int, int]]:
            r = Reader(cli.call(0x4E87).payload)
            rows = {}
            for _ in range(6):
                for _ in range(r.u16()):
                    task_id, status, value = r.u32(), r.u8(), r.u32()
                    rows[task_id] = (status, value)
            assert r.pos == len(r.data)
            return rows

        seed_r = Reader(task87.call(0x4EF7,
                                    struct.pack(">BH", 1, 30005)).payload)
        seed_num, seed_item = seed_r.u8(), seed_r.u16()
        seed_r.u32(); seed_r.u32(); seed_r.u32(); seed_r.u32()
        seed_r.u8(); seed_r.u32()
        seed_done = seed_r.pos == len(seed_r.data)
        send_status = Reader(task87.call(
            0x2DDD, struct.pack(">I", task87_target_id)).payload).u8()
        task87_rows = task87_states(task87)
        task87_home = {tid: task87_rows.get(tid)
                       for tid in (40031, 40045, 40063)}
        task87_friend = {tid: task87_rows.get(tid)
                         for tid in (40024, 40038, 40056, 40076)}
        task87.close()
        con = sqlite3.connect(args.db)
        task87_daily = dict(con.execute(
            "SELECT key,value FROM role_daily WHERE role_id=?",
            (task87_role_id,)).fetchall())
        con.close()
        failures += not step(
            "homestead planting and friend energy write role_daily 27/6 and open 600/3009",
            seed_done and seed_num == 1 and seed_item == 30005
            and send_status == 1
            and all(state == (3, 1) for state in task87_home.values())
            and all(state == (2, 1) for state in task87_friend.values())
            and task87_daily == {6: 1, 27: 1},
            f"seed={seed_num}/{seed_item}/{seed_done} send={send_status} "
            f"600={task87_home} 3009={task87_friend} daily={task87_daily}")

        server.kill()
        server.start()
        task87_reload = login(args.port, task87_acct)
        task87_reload_rows = task87_states(task87_reload)
        task87_reload.close()
        con = sqlite3.connect(args.db)
        task87_reload_daily = dict(con.execute(
            "SELECT key,value FROM role_daily WHERE role_id=?",
            (task87_role_id,)).fetchall())
        con.close()
        failures += not step(
            "600/3009 daily task state survives SIGKILL",
            all(task87_reload_rows.get(tid) == (3, 1)
                for tid in (40031, 40045, 40063))
            and all(task87_reload_rows.get(tid) == (2, 1)
                    for tid in (40024, 40038, 40056, 40076))
            and task87_reload_daily == {6: 1, 27: 1},
            f"600={ {tid: task87_reload_rows.get(tid) for tid in (40031, 40045, 40063)} } "
            f"3009={ {tid: task87_reload_rows.get(tid) for tid in (40024, 40038, 40056, 40076)} } "
            f"daily={task87_reload_daily}")

        print("phase 88: M53 HomeBoss 主动循环 (0x3D59/0x3D5D/0x3D5F, schema v61)")
        task88_mig_acct = account + "hb88mig"
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE role_homeboss")
        con.execute("PRAGMA user_version=60")
        con.commit()
        con.close()
        server.start()
        hb88_mig = login(args.port, task88_mig_acct)
        hb88_mig.close()
        con = sqlite3.connect(args.db)
        hb88_mig_version = con.execute("PRAGMA user_version").fetchone()[0]
        hb88_mig_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND "
            "name='role_homeboss'").fetchall()]
        hb88_mig_cols = [row[1] for row in con.execute(
            "PRAGMA table_info(role_homeboss)").fetchall()]
        con.close()
        failures += not step(
            "a v60 database migrates idempotently to v61 with role_homeboss",
            hb88_mig_version == SCHEMA_VERSION
            and hb88_mig_tables == ["role_homeboss"]
            and hb88_mig_cols == ["role_id", "day", "stage", "hp",
                                  "reward_state", "is_read", "fight_used",
                                  "buy_times"],
            f"version={hb88_mig_version} tables={hb88_mig_tables} "
            f"cols={hb88_mig_cols}")

        task88_acct = account + "hb88"

        def hb88_reward(r: "Reader"):
            scalars = [r.u32() for _ in range(5)]
            items = [(r.u16(), r.u16(), r.u8(), r.u16())
                     for _ in range(r.u16())]
            gers = [(r.u16(), r.u16(), r.u16()) for _ in range(r.u16())]
            return scalars, items, gers

        def hb88_row(r: "Reader") -> dict:
            return {
                "activ": r.u32(), "frome": r.u32(), "own": r.u32(),
                "is_read": r.u8(), "reward_state": r.u8(),
                "reward": hb88_reward(r),
                "boss_type": r.u8(), "dungeon": r.u8(),
                "total_blood": r.u64(), "now_blood": r.u64(),
                "own_name": r.string(),
            }

        def hb88_self(cli: "Client"):
            reply = cli.call(0x3D5B)
            rr = Reader(reply.payload)
            fight, buy, maxt = rr.u8(), rr.u8(), rr.u16()
            costs = [rr.u16() for _ in range(maxt)]
            return reply.cmd, (fight, buy, maxt, costs), rr.pos == len(rr.data)

        def hb88_info(cli: "Client"):
            reply = cli.call(0x3D55, struct.pack(">I", 0))
            rr = Reader(reply.payload)
            rows = [hb88_row(rr) for _ in range(2)]
            return reply.cmd, rows, rr.pos == len(rr.data)

        def hb88_attack(cli: "Client", owner: int) -> dict:
            reply = cli.call(0x3D59, struct.pack(">IB", owner, 1))
            rr = Reader(reply.payload)
            out = {"cmd": reply.cmd, "status": rr.u8()}
            if out["status"] == 1:
                out["pad1"] = rr.u16()
                out["fight"] = read_fight_frame(rr)
                out["pad2"] = rr.u16()
                out["row"] = hb88_row(rr)
                out["reward_flag"] = rr.u16()
            out["done"] = rr.pos == len(rr.data)
            return out

        def hb88_states(cli: "Client") -> dict[int, tuple[int, int]]:
            r = Reader(cli.call(0x4E87).payload)
            rows = {}
            for _ in range(6):
                for _ in range(r.u16()):
                    task_id, status, value = r.u32(), r.u8(), r.u32()
                    rows[task_id] = (status, value)
            assert r.pos == len(r.data)
            return rows

        def hb88_flush(cli: "Client") -> None:
            cli.call(CMD_VERSION)
            cli.pushes.clear()

        def hb88_db(task_role_id: int):
            con = sqlite3.connect(args.db)
            row = con.execute(
                "SELECT day,stage,hp,reward_state,is_read,fight_used,buy_times "
                "FROM role_homeboss WHERE role_id=?", (task_role_id,)).fetchone()
            daily = dict(con.execute(
                "SELECT key,value FROM role_daily WHERE role_id=?",
                (task_role_id,)).fetchall())
            con.close()
            return row, daily

        hb88_probe = login(args.port, task88_acct)
        hb88_uid = role_snapshot(hb88_probe)["uid"]
        hb88_probe.close()
        hb88 = login(args.port, task88_acct)
        hb88_self0 = hb88_self(hb88)
        hb88_info0 = hb88_info(hb88)
        hb88_row0, hb88_row1 = hb88_info0[1]
        hb88_fresh_ok = (
            hb88_self0 == (0x3D5C, (3, 0, 3, [50, 80, 110]), True)
            and hb88_info0[0] == 0x3D56 and hb88_info0[2]
            and hb88_row0["activ"] > 0 and hb88_row0["frome"] == hb88_uid
            and hb88_row0["own"] == 0 and hb88_row0["is_read"] == 0
            and hb88_row0["reward_state"] == 0
            and hb88_row0["reward"] == ([200, 0, 0, 20, 10],
                                        [(32024, 0, 0, 2)], [])
            and hb88_row0["boss_type"] == 1 and hb88_row0["dungeon"] == 1
            and hb88_row0["total_blood"] == 239
            and hb88_row0["now_blood"] == 239
            and hb88_row0["own_name"] == task88_acct
            and hb88_row1["activ"] == 0 and hb88_row1["boss_type"] == 2
            and hb88_row1["dungeon"] == 1 and hb88_row1["total_blood"] == 0
            and hb88_row1["now_blood"] == 0 and hb88_row1["own_name"] == "")
        hb88_states(hb88)
        hb88_clear = hb88_attack(hb88, hb88_uid)
        hb88_attack_task = hb88_states(hb88)
        hb88_attack_daily = hb88_db(hb88_uid)[1]
        hb88_self1 = hb88_self(hb88)
        hb88_info1 = hb88_info(hb88)
        hb88_db_attack = hb88_db(hb88_uid)[0]
        failures += not step(
            "M53 attack spends one fight, sets reward_state/is_read, writes "
            "role_homeboss + daily 28 and opens task 601",
            hb88_fresh_ok and hb88_clear["status"] == 1
            and hb88_clear["done"] and hb88_clear["fight"]["win"] == 1
            and len(hb88_clear["fight"]["fighters"]) == 2
            and hb88_clear["row"]["reward_state"] == 1
            and hb88_clear["row"]["is_read"] == 1
            and hb88_clear["row"]["now_blood"] == 0
            and hb88_attack_task.get(40032) == (3, 1)
            and hb88_attack_task.get(40046) == (3, 1)
            and hb88_attack_task.get(40064) == (3, 1)
            and hb88_attack_daily == {28: 1}
            and hb88_self1 == (0x3D5C, (2, 0, 3, [50, 80, 110]), True)
            and hb88_info1[1][0]["reward_state"] == 1
            and hb88_info1[1][0]["now_blood"] == 0
            and hb88_db_attack is not None
            and hb88_db_attack[1:7] == (0, 239, 1, 1, 1, 0),
            f"fresh={hb88_fresh_ok} attack={(hb88_clear['status'], hb88_clear.get('row'))} "
            f"task601={ {tid: hb88_attack_task.get(tid) for tid in (40032, 40046, 40064)} } "
            f"daily={hb88_attack_daily} self1={hb88_self1} db={hb88_db_attack}")

        hb88.close()
        server.kill()
        server.start()
        hb88_reload = login(args.port, task88_acct)
        hb88_reload_self = hb88_self(hb88_reload)
        hb88_reload_info = hb88_info(hb88_reload)
        hb88_reload_task = hb88_states(hb88_reload)
        hb88_reload_db = hb88_db(hb88_uid)
        hb88_refuse = hb88_attack(hb88_reload, hb88_uid)
        failures += not step(
            "M53 attacked box, fight count and task 601 survive SIGKILL",
            hb88_reload_self == (0x3D5C, (2, 0, 3, [50, 80, 110]), True)
            and hb88_reload_info[1][0]["reward_state"] == 1
            and hb88_reload_info[1][0]["now_blood"] == 0
            and hb88_reload_info[1][0]["is_read"] == 1
            and hb88_reload_task.get(40032) == (3, 1)
            and hb88_reload_db[0] is not None
            and hb88_reload_db[0][1:7] == (0, 239, 1, 1, 1, 0)
            and hb88_reload_db[1] == {28: 1}
            and hb88_refuse["status"] == 2 and hb88_refuse["done"],
            f"self={hb88_reload_self} info={hb88_reload_info[1][0]} "
            f"task601={hb88_reload_task.get(40032)} db={hb88_reload_db} "
            f"refuse={(hb88_refuse['status'], hb88_refuse['done'])}")

        hb88_snap0 = role_snapshot(hb88_reload)
        hb88_bag0 = dict(bag_items(hb88_reload))
        hb88_flush(hb88_reload)
        hb88_claim = Reader(hb88_reload.call(0x3D5F).payload).u8()
        hb88_snap1 = role_snapshot(hb88_reload)
        hb88_bag1 = dict(bag_items(hb88_reload))
        hb88_info2 = hb88_info(hb88_reload)
        hb88_flush(hb88_reload)
        mail_draw(hb88_reload, mail_grant(hb88_reload, MAIL_BOX, MAIL_TID,
                                          "hb88 diamond", 20008, 200))
        hb88_flush(hb88_reload)
        hb88_snap_buy0 = role_snapshot(hb88_reload)
        hb88_buy_reply = Reader(hb88_reload.call(
            0x3D5D, struct.pack(">B", 1)).payload)
        hb88_buy_status, hb88_buy_new = hb88_buy_reply.u8(), hb88_buy_reply.u8()
        hb88_buy_done = hb88_buy_reply.pos == len(hb88_buy_reply.data)
        hb88_snap_buy1 = role_snapshot(hb88_reload)
        hb88_self_buy = hb88_self(hb88_reload)
        hb88_buy_task = hb88_states(hb88_reload)
        hb88_db_buy = hb88_db(hb88_uid)
        hb88_reload.close()
        failures += not step(
            "M53 claim advances stage and pays 200/20/10/2; buy_times charges "
            "50 diamonds and raises fights",
            hb88_claim == 1
            and hb88_snap1["coin"] == hb88_snap0["coin"] + 200
            and hb88_snap1["badge"] == hb88_snap0["badge"] + 10
            and hb88_snap1["gold"] == hb88_snap0["gold"] + 20
            and hb88_bag1.get(32024, 0) == hb88_bag0.get(32024, 0) + 2
            and hb88_info2[1][0]["boss_type"] == 1
            and hb88_info2[1][0]["dungeon"] == 2
            and hb88_info2[1][0]["reward_state"] == 0
            and hb88_info2[1][0]["now_blood"] == hb88_info2[1][0]["total_blood"]
            and hb88_buy_status == 1 and hb88_buy_new == 1 and hb88_buy_done
            and hb88_snap_buy1["gold"] == hb88_snap_buy0["gold"] - 50
            and hb88_self_buy == (0x3D5C, (3, 1, 3, [50, 80, 110]), True)
            and all(hb88_buy_task.get(tid) == (2, 50)
                    for tid in (40012, 40013, 40014, 40015))
            and hb88_db_buy[0] is not None
            and hb88_db_buy[0][1:7] == (1, 0, 0, 0, 1, 1)
            and hb88_db_buy[1] == {2: 50, 28: 1},
            f"claim={hb88_claim} coin={hb88_snap0['coin']}->{hb88_snap1['coin']} "
            f"badge={hb88_snap0['badge']}->{hb88_snap1['badge']} "
            f"diamond={hb88_snap0['gold']}->{hb88_snap1['gold']} "
            f"bag={hb88_bag0.get(32024, 0)}->{hb88_bag1.get(32024, 0)} "
            f"stage={hb88_info2[1][0]} buy={(hb88_buy_status, hb88_buy_new, hb88_self_buy)} "
            f"buy_gold={hb88_snap_buy0['gold']}->{hb88_snap_buy1['gold']} "
            f"db={hb88_db_buy}")

        server.kill()
        server.start()
        hb88_final = login(args.port, task88_acct)
        hb88_final_self = hb88_self(hb88_final)
        hb88_final_info = hb88_info(hb88_final)
        hb88_final_task = hb88_states(hb88_final)
        hb88_final_snap = role_snapshot(hb88_final)
        hb88_final_bag = dict(bag_items(hb88_final))
        hb88_final_db = hb88_db(hb88_uid)
        hb88_final.close()
        failures += not step(
            "M53 stage 1 boss, buy count, wallets, bag and daily rows survive "
            "the second SIGKILL",
            hb88_final_self[1] == (3, 1, 3, [50, 80, 110])
            and hb88_final_info[1][0]["dungeon"] == 2
            and hb88_final_info[1][0]["reward_state"] == 0
            and hb88_final_task.get(40032) == (3, 1)
            and hb88_final_snap["coin"] == hb88_snap1["coin"]
            and hb88_final_snap["gold"] == hb88_snap_buy1["gold"]
            and hb88_final_snap["badge"] == hb88_snap1["badge"]
            and hb88_final_bag.get(32024, 0) == hb88_bag1.get(32024, 0)
            and hb88_final_db[0] is not None
            and hb88_final_db[0][1:7] == (1, 0, 0, 0, 1, 1)
            and hb88_final_db[1] == {2: 50, 28: 1},
            f"self={hb88_final_self} info={hb88_final_info[1][0]} "
            f"task601={hb88_final_task.get(40032)} "
            f"snap={hb88_final_snap['coin']}/{hb88_final_snap['badge']}/"
            f"{hb88_final_snap['gold']} bag32024={hb88_final_bag.get(32024, 0)} "
            f"db={hb88_final_db}")

        print("phase 89: M16 daily conditions 900/902 on Karos/Dragon sign-up (role_daily, schema unchanged)")
        task89_acct = account + "task89"

        def task89_rows(cli: "Client") -> dict[int, tuple[int, int]]:
            info, consumed = task_info(cli)
            assert consumed
            return {tid: (status, value) for section in info
                    for tid, status, value in section}

        task89 = login(args.port, task89_acct)
        task89_before = task89_rows(task89)
        task89.pushes.clear()
        task89_karos_reply = Reader(task89.call(CMD_KAROS_SIGN).payload)
        task89_karos_status = task89_karos_reply.u8()
        task89_karos_battles = task89_karos_reply.u32()
        task89_karos_done = task89_karos_reply.pos == len(task89_karos_reply.data)
        task89_karos_notify = task_notify_rows(task89)
        task89.pushes.clear()
        task89_dragon_status = Reader(task89.call(
            CMD_DRAGON_SIGN,
            struct.pack(">B", DRAGON_TEST_ISLAND)).payload).u8()
        task89_dragon_notify = task_notify_rows(task89)
        task89_after = task89_rows(task89)
        task89_karos_again = Reader(task89.call(CMD_KAROS_SIGN).payload).u8()
        task89_again = task89_rows(task89)
        task89.close()
        con = sqlite3.connect(args.db)
        task89_role_id = con.execute(
            "SELECT r.id FROM role r JOIN account a ON a.id=r.account_id "
            "WHERE a.name=?", (task89_acct,)).fetchone()[0]
        task89_daily = dict(con.execute(
            "SELECT key,value FROM role_daily WHERE role_id=?",
            (task89_role_id,)).fetchall())
        con.close()
        want89_before = {tid: (2, 0) for tid in (40052, 40070, 40054, 40072)}
        want89_after = {tid: (3, 1) for tid in (40052, 40070, 40054, 40072)}
        failures += not step(
            "Karos/Dragon sign-up bumps role_daily 29/30, pushes and opens 900/902",
            all(task89_before.get(tid) == state
                for tid, state in want89_before.items())
            and task89_karos_status == KAROS_SIGN_OK
            and task89_karos_battles == KAROS_BATTLES_PER_DAY
            and task89_karos_done
            and set(task89_karos_notify) == {40052, 40070}
            and all(task89_karos_notify.get(tid) == (3, 1)
                    for tid in (40052, 40070))
            and task89_dragon_status == DRAGON_SIGN_OK
            and set(task89_dragon_notify) == {40054, 40072}
            and all(task89_dragon_notify.get(tid) == (3, 1)
                    for tid in (40054, 40072))
            and all(task89_after.get(tid) == state
                    for tid, state in want89_after.items())
            and task89_karos_again == KAROS_SIGN_ALREADY
            and all(task89_again.get(tid) == state
                    for tid, state in want89_after.items())
            and task89_daily == {29: 1, 30: 1},
            f"before={ {tid: task89_before.get(tid) for tid in want89_after} } "
            f"karos=({task89_karos_status},{task89_karos_battles},"
            f"{task89_karos_done},{task89_karos_notify}) "
            f"dragon=({task89_dragon_status},{task89_dragon_notify}) "
            f"after={ {tid: task89_after.get(tid) for tid in want89_after} } "
            f"again=({task89_karos_again},{ {tid: task89_again.get(tid) for tid in want89_after} }) "
            f"daily={task89_daily}")

        server.kill()
        server.start()
        task89_reload = login(args.port, task89_acct)
        task89_reload_rows = task89_rows(task89_reload)
        task89_reload.close()
        con = sqlite3.connect(args.db)
        task89_reload_daily = dict(con.execute(
            "SELECT key,value FROM role_daily WHERE role_id=?",
            (task89_role_id,)).fetchall())
        task89_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "daily conditions 900/902 and role_daily 29/30 survive SIGKILL",
            all(task89_reload_rows.get(tid) == state
                for tid, state in want89_after.items())
            and task89_reload_daily == {29: 1, 30: 1}
            and task89_version == SCHEMA_VERSION,
            f"rows={ {tid: task89_reload_rows.get(tid) for tid in want89_after} } "
            f"daily={task89_reload_daily} version={task89_version}")

        print("phase 90: M41 装备强化 cs_item_reinforce (0x297C) / item_level (schema v62)")
        rein90_acct = account + "rein90"
        rein90_probe = login(args.port, rein90_acct)
        rein90_uid = role_snapshot(rein90_probe)["uid"]
        rein90_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET level=2 WHERE id=?", (rein90_uid,))
        con.execute("DROP TABLE item_level")
        con.execute("PRAGMA user_version=61")
        con.commit()
        con.close()
        server.start()
        rein90 = login(args.port, rein90_acct)
        con = sqlite3.connect(args.db)
        rein90_version = con.execute("PRAGMA user_version").fetchone()[0]
        rein90_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND "
            "name='item_level'").fetchall()]
        rein90_cols = [row[1] for row in con.execute(
            "PRAGMA table_info(item_level)").fetchall()]
        con.close()
        for mail_item, mail_count, title in (
                (20007, 1000, "rein90 gold"),
                (20006, 200, "rein90 badge"),
                (10101, 1, "rein90 weapon"),
                (10419, 1, "rein90 gem"),
                (15201, 1, "rein90 trainer")):
            mail_draw(rein90, mail_grant(rein90, MAIL_BOX, MAIL_TID,
                                         title, mail_item, mail_count))
        rein90.pushes.clear()
        rein90_snap0 = role_snapshot(rein90)
        rein90_bag0 = bag_levels(rein90)
        rein90_missing = item_reinforce(rein90, 999999, 0)
        rein90_std = item_reinforce(rein90, 10101, 0)
        rein90_gem = item_reinforce(rein90, 10419, 0)
        rein90_trainer = item_reinforce(rein90, 15201, 1000)
        rein90_cap = item_reinforce(rein90, 10101, 0)
        rein90_snap1 = role_snapshot(rein90)
        rein90_bag1 = bag_levels(rein90)
        con = sqlite3.connect(args.db)
        rein90_rows = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (rein90_uid,)).fetchall()
        con.close()
        failures += not step(
            "a v61 database migrates to v62 and cs_item_reinforce charges "
            "13 gold / 30 badge / 52 badge for normal, gem and trainer gear",
            rein90_version == SCHEMA_VERSION
            and rein90_tables == ["item_level"]
            and rein90_cols == ["role_id", "item_id", "level"]
            and rein90_bag0.get(10101) == 1
            and rein90_bag0.get(10419) == 1
            and rein90_bag0.get(15201) == 1
            and rein90_missing[:1] == (4,) and rein90_missing[3]
            and rein90_std[:1] == (1,) and rein90_std[1:3] == (10101, 2)
            and rein90_std[3]
            and rein90_gem[:1] == (1,) and rein90_gem[1:3] == (10419, 2)
            and rein90_gem[3]
            and rein90_trainer[:1] == (1,) and rein90_trainer[1:3] == (15201, 2)
            and rein90_trainer[3]
            and rein90_cap[:1] == (3,) and rein90_cap[3]
            and rein90_snap1["coin"] == rein90_snap0["coin"] - 13
            and rein90_snap1["badge"] == rein90_snap0["badge"] - 82
            and rein90_bag1.get(10101) == 2
            and rein90_bag1.get(10419) == 2
            and rein90_bag1.get(15201) == 2
            and rein90_rows == [(10101, 2), (10419, 2), (15201, 2)],
            f"mig={(rein90_version, rein90_tables, rein90_cols)} "
            f"bag0={(rein90_bag0.get(10101), rein90_bag0.get(10419), rein90_bag0.get(15201))} "
            f"missing={rein90_missing} std={rein90_std} gem={rein90_gem} "
            f"trainer={rein90_trainer} cap={rein90_cap} "
            f"coin={rein90_snap0['coin']}->{rein90_snap1['coin']} "
            f"badge={rein90_snap0['badge']}->{rein90_snap1['badge']} "
            f"bag1={(rein90_bag1.get(10101), rein90_bag1.get(10419), rein90_bag1.get(15201))} "
            f"rows={rein90_rows}")
        rein90.close()

        server.kill()
        server.start()
        rein90_reload = login(args.port, rein90_acct)
        rein90_reload_snap = role_snapshot(rein90_reload)
        rein90_reload_bag = bag_levels(rein90_reload)
        rein90_reload.close()
        con = sqlite3.connect(args.db)
        rein90_reload_rows = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (rein90_uid,)).fetchall()
        rein90_reload_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "reinforced item levels and wallet changes survive SIGKILL",
            rein90_reload_snap["coin"] == rein90_snap1["coin"]
            and rein90_reload_snap["badge"] == rein90_snap1["badge"]
            and rein90_reload_bag.get(10101) == 2
            and rein90_reload_bag.get(10419) == 2
            and rein90_reload_bag.get(15201) == 2
            and rein90_reload_rows == [(10101, 2), (10419, 2), (15201, 2)]
            and rein90_reload_version == SCHEMA_VERSION,
            f"coin={rein90_reload_snap['coin']} badge={rein90_reload_snap['badge']} "
            f"bag={(rein90_reload_bag.get(10101), rein90_reload_bag.get(10419), rein90_reload_bag.get(15201))} "
            f"rows={rein90_reload_rows} version={rein90_reload_version}")

        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET level=5 WHERE id=?", (rein90_uid,))
        con.commit()
        con.close()
        server.start()
        rein90_max = login(args.port, rein90_acct)
        rein90_max_snap0 = role_snapshot(rein90_max)
        rein90_max_missing = item_max_reinforce(rein90_max, 999999, 0)
        rein90_max_res = item_max_reinforce(rein90_max, 10101, 0)
        rein90_max_snap1 = role_snapshot(rein90_max)
        rein90_max_bag = bag_levels(rein90_max)
        rein90_max_cap = item_max_reinforce(rein90_max, 10101, 0)
        rein90_max_snap2 = role_snapshot(rein90_max)
        rein90_auto_up = item_up_equip(rein90_max, 1000, 111, 15201, 0)
        rein90_auto_snap0 = role_snapshot(rein90_max)
        rein90_auto_ger, rein90_auto_status, rein90_auto_rows, rein90_auto_ok = \
            item_auto_max_reinforce_for_ger(rein90_max, 1000, 2)
        rein90_auto_snap1 = role_snapshot(rein90_max)
        rein90_auto_bag = bag_levels(rein90_max)
        rein90_auto_equips = item_equips(rein90_max)
        rein90_max.close()
        con = sqlite3.connect(args.db)
        rein90_max_rows = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (rein90_uid,)).fetchall()
        con.close()
        failures += not step(
            "M41 cs_item_max_reinforce upgrades 10101 from 2 to 5 "
            "(levels 3/4/5, cost 158 gold)",
            rein90_max_missing[:1] == (4,) and rein90_max_missing[3]
            and rein90_max_res[:1] == (1,) and rein90_max_res[1] == 10101
            and rein90_max_res[2] == [3, 4, 5] and rein90_max_res[3]
            and rein90_max_snap1["coin"] == rein90_max_snap0["coin"] - 158
            and rein90_max_bag.get(10101) == 5
            and rein90_max_cap[:1] == (3,) and rein90_max_cap[3]
            and rein90_max_snap2["coin"] == rein90_max_snap1["coin"]
            and rein90_auto_snap0["coin"] == rein90_max_snap1["coin"]
            and rein90_auto_snap0["badge"] == rein90_max_snap1["badge"],
            f"missing={rein90_max_missing} res={rein90_max_res} "
            f"coin={rein90_max_snap0['coin']}->{rein90_max_snap1['coin']} "
            f"bag10101={rein90_max_bag.get(10101)} cap={rein90_max_cap} "
            f"coin_again={rein90_max_snap2['coin']} "
            f"pre_auto={rein90_auto_snap0}")

        failures += not step(
            "M41 cs_item_auto_max_reinforce_for_ger mode 2 spends the "
            "affordable trainer step (15201 level 2->3 for 114 badge)",
            rein90_auto_up[:1] == (1,) and rein90_auto_up[4]
            and rein90_auto_ger == 1000 and rein90_auto_status == 1
            and rein90_auto_ok
            and rein90_auto_rows == [{"uid": 15201, "type_id": 15201,
                                      "result": 1, "increments": [1]}]
            and rein90_auto_snap0["badge"] - rein90_auto_snap1["badge"] == 114
            and rein90_auto_snap1["coin"] == rein90_auto_snap0["coin"]
            and rein90_auto_bag.get(15201) == 3
            and rein90_max_rows == [(10101, 5), (10419, 2), (15201, 3)]
            and any(e["item_id"] == 15201 and e["ger_id"] == 1000
                    and e["pos"] == 111 for e in rein90_auto_equips),
            f"up={rein90_auto_up} ger={rein90_auto_ger} status={rein90_auto_status} "
            f"rows={rein90_auto_rows} ok={rein90_auto_ok} "
            f"badge={rein90_auto_snap0['badge']}->{rein90_auto_snap1['badge']} "
            f"coin={rein90_auto_snap1['coin']} bag15201={rein90_auto_bag.get(15201)} "
            f"rows_db={rein90_max_rows} equips={rein90_auto_equips}")

        server.kill()
        server.start()
        rein90_max_reload = login(args.port, rein90_acct)
        rein90_max_reload_snap = role_snapshot(rein90_max_reload)
        rein90_max_reload_bag = bag_levels(rein90_max_reload)
        rein90_max_reload_equips = item_equips(rein90_max_reload)
        rein90_max_reload.close()
        con = sqlite3.connect(args.db)
        rein90_max_reload_rows = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (rein90_uid,)).fetchall()
        con.close()
        failures += not step(
            "max level 5, auto trainer level 3 and 829 gold/4 badge survive SIGKILL",
            rein90_max_reload_snap["coin"] == rein90_max_snap1["coin"]
            and rein90_max_reload_snap["badge"] == rein90_auto_snap1["badge"]
            and rein90_max_reload_bag.get(10101) == 5
            and rein90_max_reload_bag.get(10419) == 2
            and rein90_max_reload_bag.get(15201) == 3
            and rein90_max_reload_rows == [(10101, 5), (10419, 2), (15201, 3)]
            and any(e["item_id"] == 15201 and e["ger_id"] == 1000
                    and e["pos"] == 111 for e in rein90_max_reload_equips),
            f"coin={rein90_max_reload_snap['coin']} "
            f"badge={rein90_max_reload_snap['badge']} "
            f"bag={(rein90_max_reload_bag.get(10101), rein90_max_reload_bag.get(10419), rein90_max_reload_bag.get(15201))} "
            f"rows={rein90_max_reload_rows} equips={rein90_max_reload_equips}")

        print("phase 91: M41 装备附魔 cs_item_enchant (0x299F) / item_enchant (schema v63)")
        enc91_acct = account + "ench91"
        enc91_probe = login(args.port, enc91_acct)
        enc91_uid = role_snapshot(enc91_probe)["uid"]
        enc91_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET level=150 WHERE id=?", (enc91_uid,))
        con.execute("DROP TABLE item_enchant")
        con.execute("PRAGMA user_version=62")
        con.commit()
        con.close()
        server.start()
        enc91 = login(args.port, enc91_acct)
        con = sqlite3.connect(args.db)
        enc91_version = con.execute("PRAGMA user_version").fetchone()[0]
        enc91_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND "
            "name='item_enchant'").fetchall()]
        enc91_cols = [row[1] for row in con.execute(
            "PRAGMA table_info(item_enchant)").fetchall()]
        con.close()
        for enc91_item, enc91_count, enc91_title in (
                (20007, 60000000, "enc91 gold"),
                (20006, 60000, "enc91 badge"),
                (10101, 1, "enc91 weapon"),
                (10103, 1, "enc91 clothes"),
                (10304, 1, "enc91 wing"),
                (15201, 1, "enc91 trainer"),
                (7010, 3, "enc91 water stone"),
                (7070, 1, "enc91 electric stone"),
                (7030, 1, "enc91 fire stone")):
            mail_draw(enc91, mail_grant(enc91, MAIL_BOX, MAIL_TID,
                                        enc91_title, enc91_item, enc91_count))
        enc91_snap0 = role_snapshot(enc91)
        enc91_bag0 = dict(bag_items(enc91))
        enc91_ench0 = bag_enchants(enc91)
        enc91_missing = item_enchant(enc91, 1, 0, 999999)
        enc91_bad_type = item_enchant(enc91, 99, 0, 10101)
        enc91_unsupported = item_enchant(enc91, 1, 0, 15201)
        enc91_lv1 = item_enchant(enc91, 1, 0, 10101)
        enc91_snap1 = role_snapshot(enc91)
        enc91_bag1 = dict(bag_items(enc91))
        enc91_ench1 = bag_enchants(enc91)
        failures += not step(
            "a v62 database migrates to v63; cs_item_enchant refuses missing/"
            "type/unsupported items and enchants 10101 to water level 1",
            enc91_version == SCHEMA_VERSION
            and enc91_tables == ["item_enchant"]
            and enc91_cols == ["role_id", "item_id", "enchant_type",
                               "enchant_level"]
            and enc91_missing == {"status": 2, "ok": True}
            and enc91_bad_type == {"status": 3, "ok": True}
            and enc91_unsupported == {"status": 6, "ok": True}
            and enc91_lv1 == {"status": 1, "uid": 10101, "item_id": 10101,
                              "level": 1, "rank": 0, "ger_id": 0, "pos": 0,
                              "rank_over_tim": 0, "exp": 0,
                              "enchant_type": 1, "enchant_level": 1,
                              "ok": True}
            and enc91_bag0.get(10101) == 1
            and enc91_bag1.get(10101) == 1
            and enc91_bag0.get(7010) == 3 and enc91_bag1.get(7010) == 2
            and enc91_bag0.get(7070) == 1 and enc91_bag1.get(7070) == 1
            and enc91_ench0.get(10101) == (0, 0)
            and enc91_ench1.get(10101) == (1, 1)
            and enc91_snap0["coin"] - enc91_snap1["coin"] == 10000000
            and enc91_snap0["badge"] - enc91_snap1["badge"] == 10000,
            f"mig={(enc91_version, enc91_tables, enc91_cols)} "
            f"missing={enc91_missing} bad={enc91_bad_type} "
            f"unsupported={enc91_unsupported} lv1={enc91_lv1} "
            f"gold={enc91_snap0['coin']}->{enc91_snap1['coin']} "
            f"badge={enc91_snap0['badge']}->{enc91_snap1['badge']} "
            f"stones={enc91_bag0.get(7010)}->{enc91_bag1.get(7010)}/"
            f"{enc91_bag0.get(7070)}->{enc91_bag1.get(7070)} "
            f"ench={enc91_ench0.get(10101)}->{enc91_ench1.get(10101)}")

        enc91_lv2 = item_enchant(enc91, 1, 0, 10101)
        enc91_snap2 = role_snapshot(enc91)
        enc91_bag2 = dict(bag_items(enc91))
        enc91_ench2 = bag_enchants(enc91)
        enc91_overwrite = item_enchant(enc91, 4, 0, 10101)
        enc91_snap3 = role_snapshot(enc91)
        enc91_bag3 = dict(bag_items(enc91))
        enc91_ench3 = bag_enchants(enc91)
        enc91_no_stone = item_enchant(enc91, 8, 0, 10103)
        enc91_snap4 = role_snapshot(enc91)
        enc91_bag4 = dict(bag_items(enc91))
        enc91_ench4 = bag_enchants(enc91)
        con = sqlite3.connect(args.db)
        enc91_rows = con.execute(
            "SELECT item_id,enchant_type,enchant_level FROM item_enchant "
            "WHERE role_id=? ORDER BY item_id", (enc91_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_enchant upgrades water to level 2, overwrites with "
            "electric at level 1, and refuses missing stone without charge",
            enc91_lv2 == {"status": 1, "uid": 10101, "item_id": 10101,
                          "level": 1, "rank": 0, "ger_id": 0, "pos": 0,
                          "rank_over_tim": 0, "exp": 0,
                          "enchant_type": 1, "enchant_level": 2,
                          "ok": True}
            and enc91_ench2.get(10101) == (1, 2)
            and enc91_bag2.get(7010) == 1
            and enc91_snap1["coin"] - enc91_snap2["coin"] == 20000000
            and enc91_snap1["badge"] - enc91_snap2["badge"] == 20000
            and enc91_overwrite == {"status": 1, "uid": 10101,
                                    "item_id": 10101, "level": 1, "rank": 0,
                                    "ger_id": 0, "pos": 0,
                                    "rank_over_tim": 0, "exp": 0,
                                    "enchant_type": 4, "enchant_level": 1,
                                    "ok": True}
            and enc91_ench3.get(10101) == (4, 1)
            and enc91_bag3.get(7010) == 1
            and enc91_bag3.get(7070, 0) == 0
            and enc91_snap2["coin"] - enc91_snap3["coin"] == 10000000
            and enc91_snap2["badge"] - enc91_snap3["badge"] == 10000
            and enc91_no_stone == {"status": 5, "ok": True}
            and enc91_snap4["coin"] == enc91_snap3["coin"]
            and enc91_snap4["badge"] == enc91_snap3["badge"]
            and enc91_bag4 == enc91_bag3
            and enc91_ench4.get(10101) == (4, 1)
            and enc91_ench4.get(10103) == (0, 0)
            and enc91_rows == [(10101, 4, 1)],
            f"lv2={enc91_lv2} overwrite={enc91_overwrite} "
            f"no_stone={enc91_no_stone} "
            f"gold={enc91_snap1['coin']}->{enc91_snap2['coin']}->"
            f"{enc91_snap3['coin']}->{enc91_snap4['coin']} "
            f"badge={enc91_snap1['badge']}->{enc91_snap2['badge']}->"
            f"{enc91_snap3['badge']}->{enc91_snap4['badge']} "
            f"stones7010={enc91_bag1.get(7010)}->{enc91_bag2.get(7010)}->"
            f"{enc91_bag3.get(7010)} stones7070={enc91_bag2.get(7070)}->"
            f"{enc91_bag3.get(7070)} "
            f"ench={enc91_ench1.get(10101)}->{enc91_ench2.get(10101)}->"
            f"{enc91_ench3.get(10101)} no_stone_ench="
            f"{enc91_ench4.get(10103)} rows={enc91_rows}")
        enc91.close()

        server.kill()
        server.start()
        enc91_reload = login(args.port, enc91_acct)
        enc91_reload_snap = role_snapshot(enc91_reload)
        enc91_reload_bag = dict(bag_items(enc91_reload))
        enc91_reload_ench = bag_enchants(enc91_reload)
        enc91_reload.close()
        con = sqlite3.connect(args.db)
        enc91_reload_rows = con.execute(
            "SELECT item_id,enchant_type,enchant_level FROM item_enchant "
            "WHERE role_id=? ORDER BY item_id", (enc91_uid,)).fetchall()
        enc91_reload_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "enchant type/level, wallet and stone counts survive SIGKILL",
            enc91_reload_snap["coin"] == enc91_snap4["coin"]
            and enc91_reload_snap["badge"] == enc91_snap4["badge"]
            and enc91_reload_bag.get(7010) == 1
            and enc91_reload_bag.get(7070, 0) == 0
            and enc91_reload_bag.get(7030) == 1
            and enc91_reload_ench.get(10101) == (4, 1)
            and enc91_reload_ench.get(10103) == (0, 0)
            and enc91_reload_rows == [(10101, 4, 1)]
            and enc91_reload_version == SCHEMA_VERSION,
            f"gold={enc91_reload_snap['coin']} badge={enc91_reload_snap['badge']} "
            f"bag7010={enc91_reload_bag.get(7010)} "
            f"bag7070={enc91_reload_bag.get(7070)} "
            f"bag7030={enc91_reload_bag.get(7030)} "
            f"ench={enc91_reload_ench.get(10101)}/"
            f"{enc91_reload_ench.get(10103)} rows={enc91_reload_rows} "
            f"version={enc91_reload_version}")

        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE item_enchant SET enchant_type=1,enchant_level=20 "
                    "WHERE role_id=? AND item_id=10101", (enc91_uid,))
        con.commit()
        con.close()
        server.start()
        enc91_cap = login(args.port, enc91_acct)
        enc91_cap_same = item_enchant(enc91_cap, 1, 0, 10101)
        enc91_cap_bag0 = dict(bag_items(enc91_cap))
        enc91_cap_switch = item_enchant(enc91_cap, 2, 0, 10101)
        enc91_cap_snap = role_snapshot(enc91_cap)
        enc91_cap_bag1 = dict(bag_items(enc91_cap))
        enc91_cap_ench1 = bag_enchants(enc91_cap)
        enc91_cap_close = enc91_cap
        failures += not step(
            "level-20 enchant refuses the same type with 4 but a different "
            "type overwrites it to level 1 with the selected stone",
            enc91_cap_same == {"status": 4, "ok": True}
            and enc91_cap_bag0.get(7010) == 1
            and enc91_cap_switch == {"status": 1, "uid": 10101,
                                     "item_id": 10101, "level": 1, "rank": 0,
                                     "ger_id": 0, "pos": 0,
                                     "rank_over_tim": 0, "exp": 0,
                                     "enchant_type": 2, "enchant_level": 1,
                                     "ok": True}
            and enc91_cap_ench1.get(10101) == (2, 1)
            and enc91_cap_bag1.get(7010) == 1
            and enc91_cap_bag1.get(7030, 0) == 0
            and enc91_reload_snap["coin"] - enc91_cap_snap["coin"] == 10000000
            and enc91_reload_snap["badge"] - enc91_cap_snap["badge"] == 10000,
            f"same={enc91_cap_same} switch={enc91_cap_switch} "
            f"gold={enc91_reload_snap['coin']}->{enc91_cap_snap['coin']} "
            f"badge={enc91_reload_snap['badge']}->{enc91_cap_snap['badge']} "
            f"stone7010={enc91_cap_bag0.get(7010)}->{enc91_cap_bag1.get(7010)} "
            f"stone7030={enc91_cap_bag0.get(7030)}->{enc91_cap_bag1.get(7030)} "
            f"ench={enc91_cap_ench1.get(10101)}")
        enc91_cap_close.close()

        server.kill()
        server.start()
        enc91_final = login(args.port, enc91_acct)
        enc91_final_bag = bag_enchants(enc91_final)
        enc91_final_snap = role_snapshot(enc91_final)
        enc91_final.close()
        con = sqlite3.connect(args.db)
        enc91_final_rows = con.execute(
            "SELECT item_id,enchant_type,enchant_level FROM item_enchant "
            "WHERE role_id=? ORDER BY item_id", (enc91_uid,)).fetchall()
        con.close()
        failures += not step(
            "the overwritten level-1 fire enchant survives a final SIGKILL",
            enc91_final_bag.get(10101) == (2, 1)
            and enc91_final_snap["coin"] == enc91_cap_snap["coin"]
            and enc91_final_snap["badge"] == enc91_cap_snap["badge"]
            and enc91_final_rows == [(10101, 2, 1)],
            f"ench={enc91_final_bag.get(10101)} "
            f"gold={enc91_final_snap['coin']} badge={enc91_final_snap['badge']} "
            f"rows={enc91_final_rows}")

        print("phase 92: M41 粉色装备升星 cs_item_up_star (0x5B0F) / item_up_star (schema v64)")
        up92_acct = account + "upstar92"
        up92_probe = login(args.port, up92_acct)
        up92_uid = role_snapshot(up92_probe)["uid"]
        up92_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE item_up_star")
        con.execute("PRAGMA user_version=63")
        con.commit()
        con.close()
        server.start()
        up92 = login(args.port, up92_acct)
        con = sqlite3.connect(args.db)
        up92_version = con.execute("PRAGMA user_version").fetchone()[0]
        up92_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND "
            "name='item_up_star'").fetchall()]
        up92_cols = [row[1] for row in con.execute(
            "PRAGMA table_info(item_up_star)").fetchall()]
        con.close()
        for up92_item, up92_count, up92_title in (
                (10801, 1, "up92 blade"),
                (10101, 1, "up92 plain weapon"),
                (20425, 300, "up92 dust")):
            mail_draw(up92, mail_grant(up92, MAIL_BOX, MAIL_TID,
                                       up92_title, up92_item, up92_count))
        up92_snap0 = role_snapshot(up92)
        up92_bag0 = dict(bag_items(up92))
        up92_up0 = bag_up_stars(up92)
        up92_missing = item_up_star(up92, 999999)
        up92_not_pink = item_up_star(up92, 10101)
        up92_first = item_up_star(up92, 10801)
        up92_snap1 = role_snapshot(up92)
        up92_bag1 = dict(bag_items(up92))
        up92_up1 = bag_up_stars(up92)
        con = sqlite3.connect(args.db)
        up92_rows1 = con.execute(
            "SELECT item_id,up_star FROM item_up_star WHERE role_id=? "
            "ORDER BY item_id", (up92_uid,)).fetchall()
        con.close()
        failures += not step(
            "a v63 database migrates to v64; cs_item_up_star refuses missing/"
            "non-pink items and raises 10801 to level 1 for 135 dust",
            up92_version == SCHEMA_VERSION
            and up92_tables == ["item_up_star"]
            and up92_cols == ["role_id", "item_id", "up_star"]
            and up92_missing == (4, None, None, True)
            and up92_not_pink == (4, None, None, True)
            and up92_first == (0, 10801, 1, True)
            and up92_bag0.get(10801) == 1
            and up92_bag0.get(20425) == 300
            and up92_bag1.get(20425) == 165
            and up92_up0.get(10801) == 0
            and up92_up1.get(10801) == 1
            and up92_rows1 == [(10801, 1)]
            and up92_snap0["coin"] == up92_snap1["coin"]
            and up92_snap0["badge"] == up92_snap1["badge"],
            f"mig={(up92_version, up92_tables, up92_cols)} "
            f"missing={up92_missing} not_pink={up92_not_pink} "
            f"first={up92_first} dust={up92_bag0.get(20425)}->"
            f"{up92_bag1.get(20425)} up={up92_up0.get(10801)}->"
            f"{up92_up1.get(10801)} rows={up92_rows1}")

        up92_second = item_up_star(up92, 10801)
        up92_snap2 = role_snapshot(up92)
        up92_bag2 = dict(bag_items(up92))
        up92_up2 = bag_up_stars(up92)
        up92_empty = item_up_star(up92, 10801)
        up92_snap3 = role_snapshot(up92)
        up92_bag3 = dict(bag_items(up92))
        up92_up3 = bag_up_stars(up92)
        con = sqlite3.connect(args.db)
        up92_rows2 = con.execute(
            "SELECT item_id,up_star FROM item_up_star WHERE role_id=? "
            "ORDER BY item_id", (up92_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_up_star raises 10801 to level 2 for 165 dust and "
            "refuses an exhausted dust stack without changing level 2",
            up92_second == (0, 10801, 2, True)
            and up92_bag2.get(20425, 0) == 0
            and up92_up2.get(10801) == 2
            and up92_empty == (4, None, None, True)
            and up92_bag3.get(20425, 0) == 0
            and up92_up3.get(10801) == 2
            and up92_rows2 == [(10801, 2)]
            and up92_snap1["coin"] == up92_snap2["coin"]
            and up92_snap2["coin"] == up92_snap3["coin"]
            and up92_snap1["badge"] == up92_snap2["badge"]
            and up92_snap3["badge"] == up92_snap2["badge"],
            f"second={up92_second} dust={up92_bag1.get(20425)}->"
            f"{up92_bag2.get(20425, 0)}->{up92_bag3.get(20425, 0)} "
            f"up={up92_up1.get(10801)}->{up92_up2.get(10801)}->"
            f"{up92_up3.get(10801)} rows={up92_rows2} "
            f"empty={up92_empty}")

        up92.close()
        server.kill()
        server.start()
        up92_reload = login(args.port, up92_acct)
        up92_reload_bag = dict(bag_items(up92_reload))
        up92_reload_up = bag_up_stars(up92_reload)
        up92_reload_snap = role_snapshot(up92_reload)
        up92_topup = mail_grant(up92_reload, MAIL_BOX, MAIL_TID,
                                "up92 max dust", 20425, 100)
        mail_draw(up92_reload, up92_topup)
        up92_reload.close()
        con = sqlite3.connect(args.db)
        up92_reload_rows = con.execute(
            "SELECT item_id,up_star FROM item_up_star WHERE role_id=? "
            "ORDER BY item_id", (up92_uid,)).fetchall()
        up92_reload_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "up-star level 2 and the consumed dust survive SIGKILL",
            up92_reload_up.get(10801) == 2
            and up92_reload_bag.get(20425, 0) == 0
            and up92_reload_rows == [(10801, 2)]
            and up92_reload_snap["coin"] == up92_snap3["coin"]
            and up92_reload_snap["badge"] == up92_snap3["badge"]
            and up92_reload_version == SCHEMA_VERSION,
            f"up={up92_reload_up.get(10801)} "
            f"dust={up92_reload_bag.get(20425, 0)} rows={up92_reload_rows} "
            f"coin={up92_reload_snap['coin']} badge={up92_reload_snap['badge']} "
            f"version={up92_reload_version}")

        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE item_up_star SET up_star=35 WHERE role_id=? AND "
                    "item_id=10801", (up92_uid,))
        con.commit()
        con.close()
        server.start()
        up92_cap = login(args.port, up92_acct)
        up92_cap_bag0 = dict(bag_items(up92_cap))
        up92_cap_res = item_up_star(up92_cap, 10801)
        up92_cap_bag1 = dict(bag_items(up92_cap))
        up92_cap_up = bag_up_stars(up92_cap)
        up92_cap.close()
        server.kill()
        server.start()
        up92_final = login(args.port, up92_acct)
        up92_final_up = bag_up_stars(up92_final)
        up92_final_bag = dict(bag_items(up92_final))
        up92_final.close()
        con = sqlite3.connect(args.db)
        up92_final_rows = con.execute(
            "SELECT item_id,up_star FROM item_up_star WHERE role_id=? "
            "ORDER BY item_id", (up92_uid,)).fetchall()
        con.close()
        failures += not step(
            "level-35 up-star refuses with 4 and keeps its dust and row "
            "across a final SIGKILL",
            up92_cap_bag0.get(20425) == 100
            and up92_cap_res == (4, None, None, True)
            and up92_cap_bag1.get(20425) == 100
            and up92_cap_up.get(10801) == 35
            and up92_final_up.get(10801) == 35
            and up92_final_bag.get(20425) == 100
            and up92_final_rows == [(10801, 35)],
            f"cap_res={up92_cap_res} dust={up92_cap_bag0.get(20425)}->"
            f"{up92_cap_bag1.get(20425)} up={up92_cap_up.get(10801)}/"
            f"{up92_final_up.get(10801)} "
            f"final_dust={up92_final_bag.get(20425)} rows={up92_final_rows}")

        print("phase 93: M41 装备升品 cs_item_up_rank (0x2981) / item_rank (schema v65)")
        up93_acct = account + "uprank93"
        up93_probe = login(args.port, up93_acct)
        up93_uid = role_snapshot(up93_probe)["uid"]
        up93_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE item_rank")
        con.execute("PRAGMA user_version=64")
        con.commit()
        con.close()
        server.start()
        up93 = login(args.port, up93_acct)
        con = sqlite3.connect(args.db)
        up93_version = con.execute("PRAGMA user_version").fetchone()[0]
        up93_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND "
            "name='item_rank'").fetchall()]
        up93_cols = [row[1] for row in con.execute(
            "PRAGMA table_info(item_rank)").fetchall()]
        con.close()
        for up93_item, up93_count, up93_title in (
                (20007, 1000000, "up93 gold"),
                (20006, 100000, "up93 badge"),
                (10401, 1, "up93 blade"),
                (10407, 1, "up93 claw"),
                (10413, 1, "up93 scythe"),
                (6007, 2, "up93 trainer stone"),
                (10201, 1, "up93 max target"),
                (10207, 1, "up93 max material"),
                (10204, 1, "up93 gold target"),
                (10210, 1, "up93 gold material"),
                (6002, 2, "up93 badge trainer"),
                (10301, 1, "up93 perfect target"),
                (10307, 1, "up93 perfect material"),
                (20425, 1, "up93 dust")):
            mail_draw(up93, mail_grant(up93, MAIL_BOX, MAIL_TID,
                                       up93_title, up93_item, up93_count))
        up93_snap0 = role_snapshot(up93)
        up93_missing = item_up_rank(up93, 999999, 10407)
        up93_no_material = item_up_rank(up93, 10401, 999998)
        up93_mismatch = item_up_rank(up93, 10401, 10204)
        up93_not_equip = item_up_rank(up93, 20425, 10401)
        up93_trainer = item_up_rank(up93, 6007, 6007)
        up93_snap1 = role_snapshot(up93)
        up93_first = item_up_rank(up93, 10407, 10413)
        up93_snap2 = role_snapshot(up93)
        up93_bag1 = dict(bag_items(up93))
        up93_ranks1 = bag_ranks(up93)
        con = sqlite3.connect(args.db)
        up93_rows1 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (up93_uid,)).fetchall()
        con.close()
        failures += not step(
            "a v64 database migrates to v65; cs_item_up_rank refuses 3/4/5/7 "
            "and upgrades trainer 6007 and normal 10407 to rank 1",
            up93_version == SCHEMA_VERSION
            and up93_tables == ["item_rank"]
            and up93_cols == ["role_id", "item_id", "item_rank"]
            and up93_missing == {"status": 3, "ok": True}
            and up93_no_material == {"status": 4, "ok": True}
            and up93_mismatch == {"status": 5, "ok": True}
            and up93_not_equip == {"status": 7, "ok": True}
            and up93_trainer == {"status": 1, "uid": 6007, "cost_uid": 0,
                                 "level": 1, "rank": 1, "ok": True}
            and up93_snap1["badge"] == up93_snap0["badge"] - 1322
            and up93_snap1["coin"] == up93_snap0["coin"]
            and up93_first == {"status": 1, "uid": 10407,
                               "cost_uid": 10413, "level": 1, "rank": 1,
                               "ok": True}
            and up93_snap2["coin"] == up93_snap0["coin"] - 4054
            and up93_snap2["badge"] == up93_snap1["badge"]
            and up93_bag1.get(6007) == 1
            and up93_bag1.get(10407) == 1
            and up93_bag1.get(10413, 0) == 0
            and up93_ranks1.get(6007) == 1
            and up93_ranks1.get(10407) == 1
            and up93_rows1 == [(6007, 1), (10407, 1)],
            f"mig={(up93_version, up93_tables, up93_cols)} "
            f"refuse=({up93_missing},{up93_no_material},{up93_mismatch},"
            f"{up93_not_equip}) trainer={up93_trainer} "
            f"badge={up93_snap0['badge']}->{up93_snap1['badge']} "
            f"first={up93_first} coin={up93_snap1['coin']}->{up93_snap2['coin']} "
            f"bag=({up93_bag1.get(6007)},{up93_bag1.get(10407)},"
            f"{up93_bag1.get(10413, 0)}) "
            f"ranks=({up93_ranks1.get(6007)},{up93_ranks1.get(10407)}) "
            f"rows={up93_rows1}")

        up93_second = item_up_rank(up93, 10401, 10407)
        up93_snap3 = role_snapshot(up93)
        up93_bag2 = dict(bag_items(up93))
        up93_ranks2 = bag_ranks(up93)
        con = sqlite3.connect(args.db)
        up93_rows2 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (up93_uid,)).fetchall()
        con.close()
        failures += not step(
            "a rank-1 material 10407 raises 10401 to rank 2 for 12164 金币 "
            "and its item_rank row disappears",
            up93_second == {"status": 1, "uid": 10401, "cost_uid": 10407,
                            "level": 1, "rank": 2, "ok": True}
            and up93_snap3["coin"] == up93_snap0["coin"] - 16218
            and up93_snap3["badge"] == up93_snap2["badge"]
            and up93_bag2.get(10401) == 1
            and up93_bag2.get(10407, 0) == 0
            and up93_ranks2.get(10401) == 2
            and up93_ranks2.get(10407, 0) == 0
            and up93_rows2 == [(6007, 1), (10401, 2)],
            f"second={up93_second} coin={up93_snap2['coin']}->"
            f"{up93_snap3['coin']} bag=({up93_bag2.get(10401)},"
            f"{up93_bag2.get(10407, 0)}) ranks=({up93_ranks2.get(10401)},"
            f"{up93_ranks2.get(10407, 0)}) rows={up93_rows2}")

        up93.close()
        server.kill()
        server.start()
        up93_reload = login(args.port, up93_acct)
        up93_reload_bag = dict(bag_items(up93_reload))
        up93_reload_ranks = bag_ranks(up93_reload)
        up93_reload_snap = role_snapshot(up93_reload)
        up93_reload.close()
        con = sqlite3.connect(args.db)
        up93_reload_rows = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (up93_uid,)).fetchall()
        con.close()
        failures += not step(
            "rank 1 trainer 6007 and rank 2 weapon 10401 survive SIGKILL",
            up93_reload_ranks.get(6007) == 1
            and up93_reload_ranks.get(10401) == 2
            and up93_reload_bag.get(6007) == 1
            and up93_reload_bag.get(10401) == 1
            and up93_reload_bag.get(10407, 0) == 0
            and up93_reload_bag.get(10413, 0) == 0
            and up93_reload_snap["coin"] == up93_snap3["coin"]
            and up93_reload_snap["badge"] == up93_snap3["badge"]
            and up93_reload_rows == [(6007, 1), (10401, 2)],
            f"ranks=({up93_reload_ranks.get(6007)},"
            f"{up93_reload_ranks.get(10401)}) "
            f"bag=({up93_reload_bag.get(6007)},{up93_reload_bag.get(10401)},"
            f"{up93_reload_bag.get(10407, 0)},{up93_reload_bag.get(10413, 0)}) "
            f"coin={up93_reload_snap['coin']} badge={up93_reload_snap['badge']} "
            f"rows={up93_reload_rows}")

        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                    "VALUES(?,?,10)", (up93_uid, 10201))
        con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                    "VALUES(?,?,11)", (up93_uid, 10307))
        con.execute("UPDATE role SET gold=0,badge=0 WHERE id=?", (up93_uid,))
        con.commit()
        con.close()
        server.start()
        up93_cap = login(args.port, up93_acct)
        up93_max = item_up_rank(up93_cap, 10201, 10207)
        up93_no_gold = item_up_rank(up93_cap, 10204, 10210)
        up93_no_badge = item_up_rank(up93_cap, 6002, 6002)
        up93_perfect = item_up_rank(up93_cap, 10301, 10307)
        up93_cap_snap = role_snapshot(up93_cap)
        up93_cap_bag = dict(bag_items(up93_cap))
        up93_cap_ranks = bag_ranks(up93_cap)
        up93_cap.close()
        con = sqlite3.connect(args.db)
        up93_cap_rows = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (up93_uid,)).fetchall()
        con.close()
        failures += not step(
            "rank 10 target/perfect material/gold/badge refusals answer 2/10/6/9 "
            "without consuming anything",
            up93_max == {"status": 2, "ok": True}
            and up93_no_gold == {"status": 6, "ok": True}
            and up93_no_badge == {"status": 9, "ok": True}
            and up93_perfect == {"status": 10, "ok": True}
            and up93_cap_snap["coin"] == 0
            and up93_cap_snap["badge"] == 0
            and up93_cap_bag.get(10207) == 1
            and up93_cap_bag.get(10210) == 1
            and up93_cap_bag.get(6002) == 2
            and up93_cap_bag.get(10301) == 1
            and up93_cap_bag.get(10307) == 1
            and up93_cap_ranks.get(10201) == 10
            and up93_cap_ranks.get(10307) == 11
            and up93_cap_ranks.get(6002, 0) == 0
            and up93_cap_rows == [(6007, 1), (10201, 10), (10307, 11),
                                  (10401, 2)],
            f"res=({up93_max},{up93_no_gold},{up93_no_badge},{up93_perfect}) "
            f"coin={up93_cap_snap['coin']} badge={up93_cap_snap['badge']} "
            f"bag=({up93_cap_bag.get(10207)},{up93_cap_bag.get(10210)},"
            f"{up93_cap_bag.get(6002)},{up93_cap_bag.get(10301)},"
            f"{up93_cap_bag.get(10307)}) "
            f"ranks=({up93_cap_ranks.get(10201)},{up93_cap_ranks.get(10307)},"
            f"{up93_cap_ranks.get(6002, 0)}) rows={up93_cap_rows}")

        server.kill()
        server.start()
        up93_final = login(args.port, up93_acct)
        up93_final_ranks = bag_ranks(up93_final)
        up93_final_bag = dict(bag_items(up93_final))
        up93_final_snap = role_snapshot(up93_final)
        up93_final.close()
        con = sqlite3.connect(args.db)
        up93_final_rows = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (up93_uid,)).fetchall()
        up93_final_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "refused up-rank keeps every rank row and zero wallet across SIGKILL",
            up93_final_ranks.get(6007) == 1
            and up93_final_ranks.get(10201) == 10
            and up93_final_ranks.get(10307) == 11
            and up93_final_ranks.get(10401) == 2
            and up93_final_bag.get(10207) == 1
            and up93_final_bag.get(10210) == 1
            and up93_final_bag.get(6002) == 2
            and up93_final_bag.get(10307) == 1
            and up93_final_snap["coin"] == 0
            and up93_final_snap["badge"] == 0
            and up93_final_rows == [(6007, 1), (10201, 10), (10307, 11),
                                    (10401, 2)]
            and up93_final_version == SCHEMA_VERSION,
            f"ranks=({up93_final_ranks.get(6007)},"
            f"{up93_final_ranks.get(10201)},{up93_final_ranks.get(10307)},"
            f"{up93_final_ranks.get(10401)}) "
            f"bag=({up93_final_bag.get(10207)},{up93_final_bag.get(10210)},"
            f"{up93_final_bag.get(6002)},{up93_final_bag.get(10307)}) "
            f"coin={up93_final_snap['coin']} badge={up93_final_snap['badge']} "
            f"rows={up93_final_rows} version={up93_final_version}")

        print("phase 94: M41 传奇装备锻造 cs_item_make_legend (0x29AE) / 10719->10769")
        up94_acct = account + "legend94"
        up94_probe = login(args.port, up94_acct)
        up94_uid = role_snapshot(up94_probe)["uid"]
        for up94_item, up94_count, up94_title in (
                (10719, 1, "up94 precursor"),
                (10770, 1, "up94 already"),
                (10101, 1, "up94 not main"),
                (32027, 200, "up94 mat 32027"),
                (32028, 200, "up94 mat 32028"),
                (32029, 200, "up94 mat 32029")):
            mail_draw(up94_probe, mail_grant(up94_probe, MAIL_BOX, MAIL_TID,
                                             up94_title, up94_item, up94_count))
        up94_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                    "VALUES(?,?,10)", (up94_uid, 10719))
        con.execute("INSERT INTO item_equip(role_id,item_id,ger_id,pos) "
                    "VALUES(?,?,1000,1)", (up94_uid, 10719))
        con.commit()
        con.close()
        server.start()
        up94 = login(args.port, up94_acct)
        up94_missing = item_make_legend(up94, 999999)
        up94_bad = item_make_legend(up94, 10101)
        up94_already = item_make_legend(up94, 10770)
        up94_short = item_make_legend(up94, 10719, 1000)
        up94_bag0 = dict(bag_items(up94))
        up94_ranks0 = bag_ranks(up94)
        up94_equips0 = item_equips(up94)
        con = sqlite3.connect(args.db)
        up94_rows0 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (up94_uid,)).fetchall()
        up94_equip_rows0 = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "ORDER BY item_id", (up94_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_make_legend refuses 2/4/5/6 without consuming materials "
            "or moving the seeded rank/equip rows",
            up94_missing == {"status": 2, "ok": True}
            and up94_bad == {"status": 4, "ok": True}
            and up94_already == {"status": 5, "ok": True}
            and up94_short == {"status": 6, "ok": True}
            and up94_bag0.get(10719) == 1
            and up94_bag0.get(10770) == 1
            and up94_bag0.get(10101) == 1
            and all(up94_bag0.get(mid) == 200
                    for mid in (32027, 32028, 32029))
            and up94_bag0.get(32030, 0) == 0
            and up94_ranks0.get(10719) == 10
            and any(row["item_id"] == 10719 and row["ger_id"] == 1000
                    and row["pos"] == 1 for row in up94_equips0)
            and up94_rows0 == [(10719, 10)]
            and (10719, 1000, 1) in up94_equip_rows0
            and not any(row[0] == 10719 and row[1] != 1000
                        for row in up94_equip_rows0),
            f"refuse=({up94_missing},{up94_bad},{up94_already},{up94_short}) "
            f"bag=({up94_bag0.get(10719)},{up94_bag0.get(10770)},"
            f"{up94_bag0.get(10101)},{up94_bag0.get(32027)},"
            f"{up94_bag0.get(32028)},{up94_bag0.get(32029)},"
            f"{up94_bag0.get(32030, 0)}) ranks={up94_ranks0} "
            f"equips={up94_equips0} rows={up94_rows0}/{up94_equip_rows0}")

        mail_draw(up94, mail_grant(up94, MAIL_BOX, MAIL_TID,
                                   "up94 mat 32030", 32030, 200))
        up94_snap0 = role_snapshot(up94)
        up94_res = item_make_legend(up94, 10719, 1000)
        up94_snap1 = role_snapshot(up94)
        up94_bag1 = dict(bag_items(up94))
        up94_ranks1 = bag_ranks(up94)
        up94_equips1 = item_equips(up94)
        con = sqlite3.connect(args.db)
        up94_rows1 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (up94_uid,)).fetchall()
        up94_equip_rows1 = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "ORDER BY item_id", (up94_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_make_legend consumes 4x200 materials, turns 10719 into "
            "10769 and rekeys both the rank and equip rows",
            up94_res == {"status": 1, "uid": 10719, "item_id": 10769,
                         "ok": True}
            and up94_snap1["coin"] == up94_snap0["coin"]
            and up94_bag1.get(10719, 0) == 0
            and up94_bag1.get(10769) == 1
            and up94_bag1.get(10770) == 1
            and up94_bag1.get(10101) == 1
            and all(up94_bag1.get(mid, 0) == 0
                    for mid in (32027, 32028, 32029, 32030))
            and up94_ranks1.get(10769) == 10
            and up94_ranks1.get(10719, 0) == 0
            and any(row["item_id"] == 10769 and row["ger_id"] == 1000
                    and row["pos"] == 1 for row in up94_equips1)
            and not any(row["item_id"] == 10719 for row in up94_equips1)
            and up94_rows1 == [(10769, 10)]
            and (10769, 1000, 1) in up94_equip_rows1
            and not any(row[0] == 10719 for row in up94_equip_rows1),
            f"res={up94_res} coin={up94_snap0['coin']}->{up94_snap1['coin']} "
            f"bag=({up94_bag1.get(10719, 0)},{up94_bag1.get(10769)},"
            f"{up94_bag1.get(10770)},{up94_bag1.get(10101)},"
            f"{[up94_bag1.get(mid, 0) for mid in (32027, 32028, 32029, 32030)]}) "
            f"ranks={up94_ranks1} equips={up94_equips1} "
            f"rows={up94_rows1}/{up94_equip_rows1}")

        up94.close()
        server.kill()
        server.start()
        up94_reload = login(args.port, up94_acct)
        up94_reload_bag = dict(bag_items(up94_reload))
        up94_reload_ranks = bag_ranks(up94_reload)
        up94_reload_equips = item_equips(up94_reload)
        up94_reload_snap = role_snapshot(up94_reload)
        up94_again = item_make_legend(up94_reload, 10769)
        up94_reload.close()
        con = sqlite3.connect(args.db)
        up94_reload_rows = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (up94_uid,)).fetchall()
        up94_reload_equip_rows = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "ORDER BY item_id", (up94_uid,)).fetchall()
        up94_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "legendary 10769, rank 10 and its item_rank/item_equip rows "
            "survive SIGKILL while a second forge answers 5",
            up94_reload_bag.get(10719, 0) == 0
            and up94_reload_bag.get(10769) == 1
            and all(up94_reload_bag.get(mid, 0) == 0
                    for mid in (32027, 32028, 32029, 32030))
            and up94_reload_ranks.get(10769) == 10
            and any(row["item_id"] == 10769 and row["ger_id"] == 1000
                    and row["pos"] == 1 for row in up94_reload_equips)
            and up94_reload_snap["coin"] == up94_snap1["coin"]
            and up94_again == {"status": 5, "ok": True}
            and up94_reload_rows == [(10769, 10)]
            and (10769, 1000, 1) in up94_reload_equip_rows
            and not any(row[0] == 10719 for row in up94_reload_equip_rows)
            and up94_reload_version == SCHEMA_VERSION,
            f"bag=({up94_reload_bag.get(10719, 0)},"
            f"{up94_reload_bag.get(10769)}) "
            f"mats={[up94_reload_bag.get(mid, 0) for mid in (32027, 32028, 32029, 32030)]} "
            f"ranks={up94_reload_ranks} equips={up94_reload_equips} "
            f"coin={up94_reload_snap['coin']} again={up94_again} "
            f"rows={up94_reload_rows}/{up94_reload_equip_rows} "
            f"version={up94_reload_version}")

        print("phase 95: M41 完美精炼 cs_item_pft_uprank (0x29A6) / rank_item_perfect")
        up95_acct = account + "pft95"
        up95_probe = login(args.port, up95_acct)
        up95_uid = role_snapshot(up95_probe)["uid"]
        for up95_item, up95_count, up95_title in (
                (10769, 1, "up95 legend main"),
                (10770, 1, "up95 success main"),
                (10719, 3, "up95 ranked material"),
                (10720, 1, "up95 low material"),
                (10780, 1, "up95 max main"),
                (10101, 1, "up95 not in perfect"),
                (20007, 5000000, "up95 coin")):
            mail_draw(up95_probe, mail_grant(up95_probe, MAIL_BOX, MAIL_TID,
                                             up95_title, up95_item, up95_count))
        up95_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        for up95_seed_id, up95_seed_rank in (
                (10769, 10), (10770, 10), (10719, 1), (10780, 15)):
            con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                        "VALUES(?,?,?)",
                        (up95_uid, up95_seed_id, up95_seed_rank))
        con.commit()
        con.close()
        server.start()
        up95 = login(args.port, up95_acct)
        up95_missing = item_pft_up_rank(up95, 999999, [])
        up95_cannot = item_pft_up_rank(up95, 10101, [])
        up95_low = item_pft_up_rank(up95, 10720, [])
        up95_no_material = item_pft_up_rank(up95, 10769, [999998])
        up95_ranked_material = item_pft_up_rank(up95, 10769, [10719])
        up95_max = item_pft_up_rank(up95, 10780, [])
        up95_short = item_pft_up_rank(up95, 10770, [10720])
        up95_bag0 = dict(bag_items(up95))
        up95_ranks0 = bag_ranks(up95)
        up95_snap0 = role_snapshot(up95)
        con = sqlite3.connect(args.db)
        up95_rows0 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (up95_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_pft_uprank refuses 2/8/7/3/4/5/6 without consuming items "
            "or moving the seeded rank rows",
            up95_missing == {"status": 2, "ok": True}
            and up95_cannot == {"status": 8, "ok": True}
            and up95_low == {"status": 7, "ok": True}
            and up95_no_material == {"status": 3, "ok": True}
            and up95_ranked_material == {"status": 4, "ok": True}
            and up95_max == {"status": 5, "ok": True}
            and up95_short == {"status": 6, "ok": True}
            and up95_bag0.get(10719) == 3
            and up95_bag0.get(10720) == 1
            and up95_bag0.get(10770) == 1
            and up95_bag0.get(20044, 0) == 0
            and up95_ranks0.get(10769) == 10
            and up95_ranks0.get(10770) == 10
            and up95_ranks0.get(10719) == 1
            and up95_ranks0.get(10780) == 15
            and up95_snap0["coin"] == 5000000
            and up95_rows0 == [(10719, 1), (10769, 10), (10770, 10),
                               (10780, 15)],
            f"refuse=({up95_missing},{up95_cannot},{up95_low},"
            f"{up95_no_material},{up95_ranked_material},{up95_max},"
            f"{up95_short}) bag=({up95_bag0.get(10719)},"
            f"{up95_bag0.get(10720)},{up95_bag0.get(10770)},"
            f"{up95_bag0.get(20044, 0)}) ranks={up95_ranks0} "
            f"coin={up95_snap0['coin']} rows={up95_rows0}")

        mail_draw(up95, mail_grant(up95, MAIL_BOX, MAIL_TID,
                                   "up95 rankstone", 20044, 500))
        up95_res = item_pft_up_rank(up95, 10770, [10720])
        up95_bag1 = dict(bag_items(up95))
        up95_ranks1 = bag_ranks(up95)
        up95_snap1 = role_snapshot(up95)
        con = sqlite3.connect(args.db)
        up95_rows1 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (up95_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_pft_uprank spends 5m coin, 500 进阶石 and 10720 to raise "
            "10770 from rank 10 to 11",
            up95_res == {"status": 1, "rank": 11, "uid": 10770,
                         "materials": [10720], "ok": True}
            and up95_snap1["coin"] == 0
            and up95_bag1.get(10770) == 1
            and up95_bag1.get(10720, 0) == 0
            and up95_bag1.get(20044, 0) == 0
            and up95_bag1.get(10719) == 3
            and up95_ranks1.get(10770) == 11
            and up95_ranks1.get(10769) == 10
            and up95_ranks1.get(10719) == 1
            and up95_ranks1.get(10780) == 15
            and up95_rows1 == [(10719, 1), (10769, 10), (10770, 11),
                               (10780, 15)],
            f"res={up95_res} coin={up95_snap1['coin']} bag="
            f"({up95_bag1.get(10770)},{up95_bag1.get(10720, 0)},"
            f"{up95_bag1.get(20044, 0)},{up95_bag1.get(10719)}) "
            f"ranks={up95_ranks1} rows={up95_rows1}")

        up95.close()
        server.kill()
        server.start()
        up95_reload = login(args.port, up95_acct)
        up95_reload_bag = dict(bag_items(up95_reload))
        up95_reload_ranks = bag_ranks(up95_reload)
        up95_reload_snap = role_snapshot(up95_reload)
        up95_next = item_pft_up_rank(up95_reload, 10770, [])
        up95_reload.close()
        con = sqlite3.connect(args.db)
        up95_reload_rows = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (up95_uid,)).fetchall()
        up95_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "rank 11 10770, consumed items and empty coin survive SIGKILL with "
            "current schema; the next empty stage answers 6",
            up95_reload_bag.get(10770) == 1
            and up95_reload_bag.get(10720, 0) == 0
            and up95_reload_bag.get(20044, 0) == 0
            and up95_reload_bag.get(10719) == 3
            and up95_reload_ranks.get(10770) == 11
            and up95_reload_ranks.get(10769) == 10
            and up95_reload_snap["coin"] == 0
            and up95_next == {"status": 6, "ok": True}
            and up95_reload_rows == [(10719, 1), (10769, 10), (10770, 11),
                                     (10780, 15)]
            and up95_reload_version == SCHEMA_VERSION,
            f"bag=({up95_reload_bag.get(10770)},"
            f"{up95_reload_bag.get(10720, 0)},"
            f"{up95_reload_bag.get(20044, 0)},{up95_reload_bag.get(10719)}) "
            f"ranks={up95_reload_ranks} coin={up95_reload_snap['coin']} "
            f"next={up95_next} rows={up95_reload_rows} "
            f"version={up95_reload_version}")

        print("phase 96: M41 传奇锻造进阶 cs_legend_uprank (0x29B0) / item_legend (schema v66)")
        leg96_acct = account + "leg96"
        leg96_probe = login(args.port, leg96_acct)
        leg96_uid = role_snapshot(leg96_probe)["uid"]
        for leg96_item, leg96_count, leg96_title in (
                (10769, 1, "leg96 cost1 main"),
                (10770, 1, "leg96 low rank"),
                (10775, 1, "leg96 cost2 main"),
                (10781, 1, "leg96 cost5 main"),
                (10780, 1, "leg96 max legend"),
                (10719, 1, "leg96 precursor")):
            mail_draw(leg96_probe, mail_grant(leg96_probe, MAIL_BOX, MAIL_TID,
                                              leg96_title, leg96_item,
                                              leg96_count))
        leg96_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE item_legend")
        con.execute("PRAGMA user_version=65")
        for leg96_seed_id, leg96_seed_rank in (
                (10769, 11), (10770, 10), (10775, 11), (10781, 11),
                (10780, 15)):
            con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                        "VALUES(?,?,?)",
                        (leg96_uid, leg96_seed_id, leg96_seed_rank))
        con.execute("INSERT INTO item_equip(role_id,item_id,ger_id,pos) "
                    "VALUES(?,?,?,?)", (leg96_uid, 10769, 1000, 1))
        con.commit()
        con.close()
        server.start()
        leg96 = login(args.port, leg96_acct)
        con = sqlite3.connect(args.db)
        leg96_version = con.execute("PRAGMA user_version").fetchone()[0]
        leg96_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND "
            "name='item_legend'").fetchall()]
        leg96_cols = [row[1] for row in con.execute(
            "PRAGMA table_info(item_legend)").fetchall()]
        con.execute("INSERT INTO item_legend(role_id,item_id,legend_level) "
                    "VALUES(?,?,?)", (leg96_uid, 10780, 5))
        con.commit()
        con.close()
        server.kill()
        server.start()
        leg96 = login(args.port, leg96_acct)
        leg96_missing = item_legend_uprank(leg96, 999999)
        leg96_cannot = item_legend_uprank(leg96, 10719)
        leg96_need = item_legend_uprank(leg96, 10770)
        leg96_max = item_legend_uprank(leg96, 10780)
        leg96_short = item_legend_uprank(leg96, 10769)
        leg96_bag0 = dict(bag_items(leg96))
        leg96_legends0 = bag_legends(leg96)
        con = sqlite3.connect(args.db)
        leg96_rows0 = con.execute(
            "SELECT item_id,legend_level FROM item_legend WHERE role_id=? "
            "ORDER BY item_id", (leg96_uid,)).fetchall()
        con.close()
        failures += not step(
            "a v65 database migrates to v66; cs_legend_uprank refuses "
            "2/3/5/4/6 and consumes nothing",
            leg96_version == SCHEMA_VERSION
            and leg96_tables == ["item_legend"]
            and leg96_cols == ["role_id", "item_id", "legend_level"]
            and leg96_missing == {"status": 2, "ok": True}
            and leg96_cannot == {"status": 3, "ok": True}
            and leg96_need == {"status": 5, "ok": True}
            and leg96_max == {"status": 4, "ok": True}
            and leg96_short == {"status": 6, "ok": True}
            and leg96_bag0.get(10769) == 1
            and leg96_bag0.get(10770) == 1
            and leg96_bag0.get(10775) == 1
            and leg96_bag0.get(10781) == 1
            and leg96_bag0.get(10719) == 1
            and leg96_bag0.get(32027, 0) == 0
            and leg96_legends0.get(10780) == 5
            and leg96_legends0.get(10769, 0) == 0
            and leg96_rows0 == [(10780, 5)],
            f"version={leg96_version} tables={leg96_tables} "
            f"cols={leg96_cols} refuse=({leg96_missing},{leg96_cannot},"
            f"{leg96_need},{leg96_max},{leg96_short}) "
            f"bag=({leg96_bag0.get(10769)},{leg96_bag0.get(10770)},"
            f"{leg96_bag0.get(10775)},{leg96_bag0.get(10781)},"
            f"{leg96_bag0.get(10719)},{leg96_bag0.get(32027, 0)}) "
            f"legends={leg96_legends0} rows={leg96_rows0}")

        for leg96_item, leg96_count, leg96_title in (
                (32027, 200, "leg96 p1"), (32028, 200, "leg96 p2"),
                (32029, 200, "leg96 p3"), (32030, 200, "leg96 p4"),
                (32035, 1000, "leg96 tail1")):
            mail_draw(leg96, mail_grant(leg96, MAIL_BOX, MAIL_TID, leg96_title,
                                        leg96_item, leg96_count))
        leg96_cost1 = item_legend_uprank(leg96, 10769)
        leg96_bag1 = dict(bag_items(leg96))
        for leg96_item, leg96_count, leg96_title in (
                (32031, 200, "leg96 m1"), (32032, 200, "leg96 m2"),
                (32033, 200, "leg96 m3"), (32034, 200, "leg96 m4"),
                (32035, 2000, "leg96 tail2"),
                (32096, 200, "leg96 t1"), (32097, 200, "leg96 t2"),
                (32098, 200, "leg96 t3"), (32099, 200, "leg96 t4")):
            mail_draw(leg96, mail_grant(leg96, MAIL_BOX, MAIL_TID, leg96_title,
                                        leg96_item, leg96_count))
        leg96_cost2 = item_legend_uprank(leg96, 10775)
        leg96_cost5 = item_legend_uprank(leg96, 10781)
        leg96_bag2 = dict(bag_items(leg96))
        leg96_legends2 = bag_legends(leg96)
        con = sqlite3.connect(args.db)
        leg96_rows2 = con.execute(
            "SELECT item_id,legend_level FROM item_legend WHERE role_id=? "
            "ORDER BY item_id", (leg96_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_legend_uprank consumes the costtype 1/2/5 material sets and "
            "raises 10769/10775/10781 to legend level 1",
            leg96_cost1 == {"status": 1, "uid": 10769, "level": 1, "ok": True}
            and leg96_cost2 == {"status": 1, "uid": 10775, "level": 1, "ok": True}
            and leg96_cost5 == {"status": 1, "uid": 10781, "level": 1, "ok": True}
            and all(leg96_bag1.get(mid, 0) == 0
                    for mid in (32027, 32028, 32029, 32030, 32035))
            and all(leg96_bag2.get(mid, 0) == 0
                    for mid in (32031, 32032, 32033, 32034, 32035,
                                32096, 32097, 32098, 32099))
            and leg96_legends2.get(10769) == 1
            and leg96_legends2.get(10775) == 1
            and leg96_legends2.get(10781) == 1
            and leg96_legends2.get(10780) == 5
            and leg96_rows2 == [(10769, 1), (10775, 1), (10780, 5),
                                (10781, 1)],
            f"cost=({leg96_cost1},{leg96_cost2},{leg96_cost5}) bag1="
            f"{[leg96_bag1.get(mid, 0) for mid in (32027, 32028, 32029, 32030, 32035)]} "
            f"bag2={[leg96_bag2.get(mid, 0) for mid in (32031, 32032, 32033, 32034, 32035, 32096, 32097, 32098, 32099)]} "
            f"legends={leg96_legends2} rows={leg96_rows2}")

        leg96.close()
        server.kill()
        server.start()
        leg96_reload = login(args.port, leg96_acct)
        leg96_reload_bag = dict(bag_items(leg96_reload))
        leg96_reload_legends = bag_legends(leg96_reload)
        leg96_reload_ranks = bag_ranks(leg96_reload)
        leg96_reload_equips = item_equips(leg96_reload)
        leg96_next = item_legend_uprank(leg96_reload, 10769)
        leg96_reload.close()
        con = sqlite3.connect(args.db)
        leg96_reload_rows = con.execute(
            "SELECT item_id,legend_level FROM item_legend WHERE role_id=? "
            "ORDER BY item_id", (leg96_uid,)).fetchall()
        leg96_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "legend levels, ranks, equip legend field and consumed materials "
            "survive SIGKILL; the next stage needs rank 12 and answers 5",
            leg96_reload_bag.get(10769) == 1
            and leg96_reload_bag.get(10775) == 1
            and leg96_reload_bag.get(10781) == 1
            and leg96_reload_bag.get(32035, 0) == 0
            and leg96_reload_legends.get(10769) == 1
            and leg96_reload_legends.get(10775) == 1
            and leg96_reload_legends.get(10781) == 1
            and leg96_reload_legends.get(10780) == 5
            and leg96_reload_ranks.get(10769) == 11
            and leg96_reload_ranks.get(10780) == 15
            and any(row["item_id"] == 10769 and row["ger_id"] == 1000
                    and row["pos"] == 1 and row["legend_level"] == 1
                    for row in leg96_reload_equips)
            and leg96_next == {"status": 5, "ok": True}
            and leg96_reload_rows == [(10769, 1), (10775, 1), (10780, 5),
                                      (10781, 1)]
            and leg96_reload_version == SCHEMA_VERSION,
            f"bag=({leg96_reload_bag.get(10769)},"
            f"{leg96_reload_bag.get(10775)},{leg96_reload_bag.get(10781)},"
            f"{leg96_reload_bag.get(32035, 0)}) legends={leg96_reload_legends} "
            f"ranks={leg96_reload_ranks} equips={leg96_reload_equips} "
            f"next={leg96_next} rows={leg96_reload_rows} "
            f"version={leg96_reload_version}")

        print("phase 97: M41 神赐锻造 cs_item_god_forge (0x29B8) / transformpink+blackgold+pink_trainer")
        gf97_acct = account + "gf97"
        gf97_probe = login(args.port, gf97_acct)
        gf97_uid = role_snapshot(gf97_probe)["uid"]
        for gf97_item, gf97_count, gf97_title in (
                (10769, 1, "gf97 god main"),
                (10770, 1, "gf97 low legend"),
                (10837, 1, "gf97 unique main"),
                (15813, 1, "gf97 trainer main")):
            mail_draw(gf97_probe, mail_grant(gf97_probe, MAIL_BOX, MAIL_TID,
                                             gf97_title, gf97_item,
                                             gf97_count))
        gf97_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        for gf97_seed_id, gf97_seed_rank in (
                (10769, 15), (10770, 15), (10837, 100), (15813, 10)):
            con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                        "VALUES(?,?,?)",
                        (gf97_uid, gf97_seed_id, gf97_seed_rank))
        con.execute("INSERT INTO item_legend(role_id,item_id,legend_level) "
                    "VALUES(?,?,5)", (gf97_uid, 10769))
        con.execute("INSERT INTO item_equip(role_id,item_id,ger_id,pos) "
                    "VALUES(?,?,1000,1)", (gf97_uid, 10769))
        con.commit()
        con.close()
        server.start()
        gf97 = login(args.port, gf97_acct)
        gf97_missing = item_god_forge(gf97, 999999)
        gf97_not_god = item_god_forge(gf97, 10101)
        gf97_legend = item_god_forge(gf97, 10770)
        gf97_unique_short = item_god_forge(gf97, 10837)
        gf97_trainer_short = item_god_forge(gf97, 15813)
        gf97_god_short = item_god_forge(gf97, 10769, 1000)
        gf97_bag0 = dict(bag_items(gf97))
        gf97_ranks0 = bag_ranks(gf97)
        failures += not step(
            "cs_item_god_forge refuses 2/3/4/5 across the three forge tables "
            "without consuming anything",
            gf97_missing == {"status": 2, "ok": True}
            and gf97_not_god == {"status": 2, "ok": True}
            and gf97_legend == {"status": 4, "ok": True}
            and gf97_unique_short == {"status": 5, "ok": True}
            and gf97_trainer_short == {"status": 5, "ok": True}
            and gf97_god_short == {"status": 5, "ok": True}
            and gf97_bag0.get(10769) == 1
            and gf97_bag0.get(10770) == 1
            and gf97_bag0.get(10837) == 1
            and gf97_bag0.get(15813) == 1
            and gf97_bag0.get(32100, 0) == 0
            and gf97_ranks0.get(10837) == 100,
            f"refuse=({gf97_missing},{gf97_not_god},{gf97_legend},"
            f"{gf97_unique_short},{gf97_trainer_short},{gf97_god_short}) "
            f"bag=({gf97_bag0.get(10769)},{gf97_bag0.get(10770)},"
            f"{gf97_bag0.get(10837)},{gf97_bag0.get(15813)},"
            f"{gf97_bag0.get(32100, 0)}) ranks={gf97_ranks0}")

        for gf97_item, gf97_count, gf97_title in (
                (32100, 1, "gf97 god mat"), (32159, 5, "gf97 unique mat"),
                (32150, 2, "gf97 trainer mat")):
            mail_draw(gf97, mail_grant(gf97, MAIL_BOX, MAIL_TID, gf97_title,
                                       gf97_item, gf97_count))
        gf97_god = item_god_forge(gf97, 10769, 1000)
        gf97_unique = item_god_forge(gf97, 10837)
        gf97_trainer = item_god_forge(gf97, 15813)
        gf97_bag1 = dict(bag_items(gf97))
        gf97_ranks1 = bag_ranks(gf97)
        gf97_legends1 = bag_legends(gf97)
        gf97_equips1 = item_equips(gf97)
        con = sqlite3.connect(args.db)
        gf97_rank_rows = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (gf97_uid,)).fetchall()
        gf97_legend_rows = con.execute(
            "SELECT item_id,legend_level FROM item_legend WHERE role_id=? "
            "ORDER BY item_id", (gf97_uid,)).fetchall()
        gf97_equip_rows = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "ORDER BY item_id", (gf97_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_god_forge transforms 10769->10801, 10837->13001 and "
            "15813->16813, consuming 32100/32159x5/32150x2 and rekeying state",
            gf97_god == {"status": 1, "uid": 10769, "item_id": 10801,
                         "ok": True}
            and gf97_unique == {"status": 1, "uid": 10837, "item_id": 13001,
                                "ok": True}
            and gf97_trainer == {"status": 1, "uid": 15813,
                                 "item_id": 16813, "ok": True}
            and gf97_bag1.get(10769, 0) == 0
            and gf97_bag1.get(10801) == 1
            and gf97_bag1.get(10837, 0) == 0
            and gf97_bag1.get(13001) == 1
            and gf97_bag1.get(15813, 0) == 0
            and gf97_bag1.get(16813) == 1
            and all(gf97_bag1.get(mid, 0) == 0
                    for mid in (32100, 32159, 32150))
            and gf97_ranks1.get(10801) == 15
            and gf97_ranks1.get(13001) == 100
            and gf97_ranks1.get(16813) == 10
            and gf97_ranks1.get(10769, 0) == 0
            and gf97_legends1.get(10801) == 5
            and any(row["item_id"] == 10801 and row["ger_id"] == 1000
                    and row["pos"] == 1 for row in gf97_equips1)
            and not any(row["item_id"] == 10769 for row in gf97_equips1)
            and gf97_rank_rows == [(10770, 15), (10801, 15), (13001, 100),
                                   (16813, 10)]
            and gf97_legend_rows == [(10801, 5)]
            and (10801, 1000, 1) in gf97_equip_rows
            and not any(row[0] == 10769 for row in gf97_equip_rows),
            f"ok=({gf97_god},{gf97_unique},{gf97_trainer}) "
            f"bag=({gf97_bag1.get(10769, 0)},{gf97_bag1.get(10801)},"
            f"{gf97_bag1.get(10837, 0)},{gf97_bag1.get(13001)},"
            f"{gf97_bag1.get(15813, 0)},{gf97_bag1.get(16813)},"
            f"{[gf97_bag1.get(mid, 0) for mid in (32100, 32159, 32150)]}) "
            f"ranks={gf97_ranks1} legends={gf97_legends1} "
            f"equips={gf97_equips1} rows={gf97_rank_rows}/"
            f"{gf97_legend_rows}/{gf97_equip_rows}")

        gf97.close()
        server.kill()
        server.start()
        gf97_reload = login(args.port, gf97_acct)
        gf97_reload_bag = dict(bag_items(gf97_reload))
        gf97_reload_ranks = bag_ranks(gf97_reload)
        gf97_reload_legends = bag_legends(gf97_reload)
        gf97_reload_equips = item_equips(gf97_reload)
        gf97_again = item_god_forge(gf97_reload, 10769)
        gf97_reload.close()
        con = sqlite3.connect(args.db)
        gf97_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "god-forged 10801/13001/16813, their ranks/legend/equip row and "
            "consumed materials survive SIGKILL",
            gf97_reload_bag.get(10769, 0) == 0
            and gf97_reload_bag.get(10801) == 1
            and gf97_reload_bag.get(13001) == 1
            and gf97_reload_bag.get(16813) == 1
            and all(gf97_reload_bag.get(mid, 0) == 0
                    for mid in (32100, 32159, 32150))
            and gf97_reload_ranks.get(10801) == 15
            and gf97_reload_ranks.get(13001) == 100
            and gf97_reload_ranks.get(16813) == 10
            and gf97_reload_legends.get(10801) == 5
            and any(row["item_id"] == 10801 and row["ger_id"] == 1000
                    and row["pos"] == 1 for row in gf97_reload_equips)
            and gf97_again == {"status": 2, "ok": True}
            and gf97_reload_version == SCHEMA_VERSION,
            f"bag=({gf97_reload_bag.get(10769, 0)},"
            f"{gf97_reload_bag.get(10801)},{gf97_reload_bag.get(13001)},"
            f"{gf97_reload_bag.get(16813)}) ranks={gf97_reload_ranks} "
            f"legends={gf97_reload_legends} equips={gf97_reload_equips} "
            f"again={gf97_again} version={gf97_reload_version}")

        print("phase 98: M41 符文精炼升品 cs_item_stone_uprank (0x29A8) / item_exp (schema v67)")
        sr98_acct = account + "sr98"
        sr98_probe = login(args.port, sr98_acct)
        sr98_uid = role_snapshot(sr98_probe)["uid"]
        for sr98_item, sr98_count, sr98_title in (
                (5018, 1, "sr98 main"), (5019, 1, "sr98 mat"),
                (5017, 1, "sr98 max main"),
                (5020, 1, "sr98 other type"),
                (5035, 1, "sr98 other star"),
                (10719, 1, "sr98 non rune")):
            mail_draw(sr98_probe, mail_grant(sr98_probe, MAIL_BOX, MAIL_TID,
                                             sr98_title, sr98_item,
                                             sr98_count))
        sr98_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE item_exp")
        con.execute("PRAGMA user_version=66")
        con.commit()
        con.close()
        server.start()
        sr98 = login(args.port, sr98_acct)
        con = sqlite3.connect(args.db)
        sr98_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        sr98_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND "
            "name='item_exp'").fetchall()]
        con.close()
        failures += not step(
            "a v66 database migrates to schema v67 and adds item_exp",
            sr98_version == SCHEMA_VERSION and sr98_tables == ["item_exp"],
            f"version={sr98_version} tables={sr98_tables}")

        sr98.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET gold=? WHERE id=?", (1000, sr98_uid))
        for sr98_seed_id, sr98_seed_rank in (
                (5018, 1), (5019, 2), (5017, 10)):
            con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                        "VALUES(?,?,?)", (sr98_uid, sr98_seed_id,
                                          sr98_seed_rank))
        for sr98_seed_id, sr98_seed_exp in ((5018, 50), (5019, 100)):
            con.execute("INSERT INTO item_exp(role_id,item_id,item_exp) "
                        "VALUES(?,?,?)", (sr98_uid, sr98_seed_id,
                                          sr98_seed_exp))
        con.commit()
        con.close()
        server.start()
        sr98 = login(args.port, sr98_acct)
        sr98_missing = item_stone_uprank(sr98, 999999, 5019)
        sr98_not_rune = item_stone_uprank(sr98, 10719, 5019)
        sr98_max = item_stone_uprank(sr98, 5017, 5019)
        sr98_no_cost = item_stone_uprank(sr98, 5018, 999999)
        sr98_bad_type = item_stone_uprank(sr98, 5018, 5020)
        sr98_bad_star = item_stone_uprank(sr98, 5018, 5035)
        sr98_short = item_stone_uprank(sr98, 5018, 5019)
        sr98_snap0 = role_snapshot(sr98)
        sr98_bag0 = dict(bag_items(sr98))
        sr98_levels0 = bag_levels(sr98)
        sr98_ranks0 = bag_ranks(sr98)
        sr98_exps0 = bag_item_exps(sr98)
        failures += not step(
            "cs_item_stone_uprank refuses 2/3/4/5/6/6/7 without consuming "
            "anything or losing seeded rank/exp rows",
            sr98_missing == {"status": 2, "ok": True}
            and sr98_not_rune == {"status": 3, "ok": True}
            and sr98_max == {"status": 4, "ok": True}
            and sr98_no_cost == {"status": 5, "ok": True}
            and sr98_bad_type == {"status": 6, "ok": True}
            and sr98_bad_star == {"status": 6, "ok": True}
            and sr98_short == {"status": 7, "ok": True}
            and sr98_snap0["coin"] == 1000
            and sr98_bag0.get(5018) == 1
            and sr98_bag0.get(5019) == 1
            and sr98_bag0.get(5017) == 1
            and sr98_ranks0.get(5018) == 1
            and sr98_ranks0.get(5019) == 2
            and sr98_ranks0.get(5017) == 10
            and sr98_levels0.get(5018) == 1
            and sr98_exps0.get(5018) == 50
            and sr98_exps0.get(5019) == 100,
            f"refuse=({sr98_missing},{sr98_not_rune},{sr98_max},"
            f"{sr98_no_cost},{sr98_bad_type},{sr98_bad_star},{sr98_short}) "
            f"coin={sr98_snap0['coin']} bag=({sr98_bag0.get(5018)},"
            f"{sr98_bag0.get(5019)},{sr98_bag0.get(5017)}) "
            f"ranks={sr98_ranks0} levels={sr98_levels0} exps={sr98_exps0}")

        sr98.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET gold=? WHERE id=?",
                    (1000000000, sr98_uid))
        con.commit()
        con.close()
        server.start()
        sr98 = login(args.port, sr98_acct)
        sr98_ok = item_stone_uprank(sr98, 5018, 5019)
        sr98_snap1 = role_snapshot(sr98)
        sr98_bag1 = dict(bag_items(sr98))
        sr98_levels1 = bag_levels(sr98)
        sr98_ranks1 = bag_ranks(sr98)
        sr98_exps1 = bag_item_exps(sr98)
        con = sqlite3.connect(args.db)
        sr98_rank_rows = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (sr98_uid,)).fetchall()
        sr98_level_rows = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (sr98_uid,)).fetchall()
        sr98_exp_rows = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (sr98_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_stone_uprank fuses rank-1 5018 + rank-2 5019 into rank 4 "
            "with exp 50+100=150 -> level 2 for 73,600,000 coin",
            sr98_ok["status"] == 1 and sr98_ok["item_id"] == 5018
            and sr98_ok["level"] == 2 and sr98_ok["rank"] == 4
            and sr98_ok["count"] == 1 and sr98_ok["exp"] == 150
            and sr98_ok["uid"] == 5018 and sr98_ok["cost_uid"] == 5019
            and sr98_ok["ok"]
            and sr98_snap1["coin"] == 926400000
            and sr98_bag1.get(5019, 0) == 0
            and sr98_bag1.get(5018) == 1
            and sr98_bag1.get(5017) == 1
            and sr98_levels1.get(5018) == 2
            and sr98_ranks1.get(5018) == 4
            and sr98_exps1.get(5018) == 150
            and sr98_exp_rows == [(5018, 150)]
            and (5018, 4) in sr98_rank_rows
            and not any(row[0] == 5019 for row in sr98_rank_rows)
            and (5018, 2) in sr98_level_rows
            and not any(row[0] == 5019 for row in sr98_level_rows),
            f"res={sr98_ok} coin={sr98_snap1['coin']} "
            f"bag=({sr98_bag1.get(5018)},{sr98_bag1.get(5019, 0)},"
            f"{sr98_bag1.get(5017)}) levels={sr98_levels1} "
            f"ranks={sr98_ranks1} exps={sr98_exps1} "
            f"rows={sr98_rank_rows}/{sr98_level_rows}/{sr98_exp_rows}")

        sr98.close()
        server.kill()
        server.start()
        sr98_reload = login(args.port, sr98_acct)
        sr98_reload_bag = dict(bag_items(sr98_reload))
        sr98_reload_levels = bag_levels(sr98_reload)
        sr98_reload_ranks = bag_ranks(sr98_reload)
        sr98_reload_exps = bag_item_exps(sr98_reload)
        sr98_reload_snap = role_snapshot(sr98_reload)
        sr98_reload_next = item_stone_uprank(sr98_reload, 5018, 5019)
        sr98_reload_max = item_stone_uprank(sr98_reload, 5017, 5019)
        sr98_reload.close()
        con = sqlite3.connect(args.db)
        sr98_reload_rank_rows = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (sr98_uid,)).fetchall()
        sr98_reload_level_rows = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (sr98_uid,)).fetchall()
        sr98_reload_exp_rows = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (sr98_uid,)).fetchall()
        sr98_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "rank 4 / exp 150 / level 2 on 5018 and the 926400000 coin survive "
            "SIGKILL while consumed 5019 answers 5 and rank-10 5017 answers 4",
            sr98_reload_bag.get(5019, 0) == 0
            and sr98_reload_bag.get(5018) == 1
            and sr98_reload_levels.get(5018) == 2
            and sr98_reload_ranks.get(5018) == 4
            and sr98_reload_exps.get(5018) == 150
            and sr98_reload_snap["coin"] == 926400000
            and sr98_reload_next == {"status": 5, "ok": True}
            and sr98_reload_max == {"status": 4, "ok": True}
            and sr98_reload_exp_rows == [(5018, 150)]
            and (5018, 4) in sr98_reload_rank_rows
            and (5018, 2) in sr98_reload_level_rows
            and sr98_reload_version == SCHEMA_VERSION,
            f"bag=({sr98_reload_bag.get(5018)},"
            f"{sr98_reload_bag.get(5019, 0)}) "
            f"levels={sr98_reload_levels} ranks={sr98_reload_ranks} "
            f"exps={sr98_reload_exps} coin={sr98_reload_snap['coin']} "
            f"next={sr98_reload_next} max={sr98_reload_max} "
            f"rows={sr98_reload_rank_rows}/{sr98_reload_level_rows}/"
            f"{sr98_reload_exp_rows} version={sr98_reload_version}")

        print("phase 99: M41 符文传奇锻造 cs_item_stone_legend (0x29B2) / 5037->5063 & 5057->5061")
        sl99_acct = account + "sl99"
        sl99_probe = login(args.port, sl99_acct)
        sl99_uid = role_snapshot(sl99_probe)["uid"]
        for sl99_item, sl99_count, sl99_title in (
                (5037, 1, "sl99 rune"),
                (5057, 1, "sl99 essence"),
                (5038, 1, "sl99 low rune"),
                (5064, 1, "sl99 god rune"),
                (10101, 1, "sl99 non rune")):
            mail_draw(sl99_probe, mail_grant(sl99_probe, MAIL_BOX, MAIL_TID,
                                             sl99_title, sl99_item,
                                             sl99_count))
        sl99_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        for sl99_item, sl99_rank in ((5037, 10), (5057, 10)):
            con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                        "VALUES(?,?,?)", (sl99_uid, sl99_item, sl99_rank))
        for sl99_item, sl99_level, sl99_exp in (
                (5037, 5, 1920), (5057, 6, 3840)):
            con.execute("INSERT INTO item_level(role_id,item_id,level) "
                        "VALUES(?,?,?)", (sl99_uid, sl99_item, sl99_level))
            con.execute("INSERT INTO item_exp(role_id,item_id,item_exp) "
                        "VALUES(?,?,?)", (sl99_uid, sl99_item, sl99_exp))
        con.execute("INSERT INTO item_equip(role_id,item_id,ger_id,pos) "
                    "VALUES(?,?,1000,1)", (sl99_uid, 5037))
        con.commit()
        con.close()
        server.start()
        sl99 = login(args.port, sl99_acct)
        sl99_missing = item_stone_legend(sl99, 999999)
        sl99_bad = item_stone_legend(sl99, 10101)
        sl99_low = item_stone_legend(sl99, 5038)
        sl99_already = item_stone_legend(sl99, 5064)
        sl99_short = item_stone_legend(sl99, 5037, 1000)
        sl99_bag0 = dict(bag_items(sl99))
        sl99_ranks0 = bag_ranks(sl99)
        sl99_levels0 = bag_levels(sl99)
        sl99_exps0 = bag_item_exps(sl99)
        sl99_equips0 = item_equips(sl99)
        failures += not step(
            "cs_item_stone_legend refuses 2/4/4/5/6 without consuming "
            "or losing seeded rank/level/exp/equip rows",
            sl99_missing == {"status": 2, "ok": True}
            and sl99_bad == {"status": 4, "ok": True}
            and sl99_low == {"status": 4, "ok": True}
            and sl99_already == {"status": 5, "ok": True}
            and sl99_short == {"status": 6, "ok": True}
            and sl99_bag0.get(5037) == 1
            and sl99_bag0.get(5057) == 1
            and sl99_bag0.get(5038) == 1
            and sl99_bag0.get(5064) == 1
            and sl99_bag0.get(10101) == 1
            and sl99_bag0.get(32066, 0) == 0
            and sl99_bag0.get(32067, 0) == 0
            and sl99_ranks0.get(5037) == 10
            and sl99_ranks0.get(5057) == 10
            and sl99_levels0.get(5037) == 5
            and sl99_levels0.get(5057) == 6
            and sl99_exps0.get(5037) == 1920
            and sl99_exps0.get(5057) == 3840
            and any(row["item_id"] == 5037 and row["ger_id"] == 1000
                    and row["pos"] == 1 for row in sl99_equips0),
            f"refuse=({sl99_missing},{sl99_bad},{sl99_low},{sl99_already},"
            f"{sl99_short}) "
            f"bag={ {k: sl99_bag0.get(k, 0) for k in (5037, 5057, 5038, 5064, 10101, 32066, 32067)} } "
            f"ranks={sl99_ranks0} levels={sl99_levels0} "
            f"exps={sl99_exps0} equips={sl99_equips0}")

        mail_draw(sl99, mail_grant(sl99, MAIL_BOX, MAIL_TID,
                                   "sl99 normal mat", 32066, 200))
        mail_draw(sl99, mail_grant(sl99, MAIL_BOX, MAIL_TID,
                                   "sl99 essence mat", 32067, 200))
        sl99_normal = item_stone_legend(sl99, 5037, 1000)
        sl99_ess = item_stone_legend(sl99, 5057)
        sl99_bag1 = dict(bag_items(sl99))
        sl99_ranks1 = bag_ranks(sl99)
        sl99_levels1 = bag_levels(sl99)
        sl99_exps1 = bag_item_exps(sl99)
        sl99_equips1 = item_equips(sl99)
        con = sqlite3.connect(args.db)
        sl99_rank_rows = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (sl99_uid,)).fetchall()
        sl99_level_rows = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (sl99_uid,)).fetchall()
        sl99_exp_rows = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (sl99_uid,)).fetchall()
        sl99_equip_rows = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "ORDER BY item_id", (sl99_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_stone_legend transforms 5037->5063 and 5057->5061 "
            "consuming 32066/32067 x200 and rekeying rank/level/exp/equip",
            sl99_normal == {"status": 1, "new_uid": 5063,
                            "old_uid": 5037, "pos": 1, "ger_id": 1000,
                            "ok": True}
            and sl99_ess == {"status": 1, "new_uid": 5061,
                             "old_uid": 5057, "pos": 0, "ger_id": 0,
                             "ok": True}
            and sl99_bag1.get(5037, 0) == 0
            and sl99_bag1.get(5057, 0) == 0
            and sl99_bag1.get(5063) == 1
            and sl99_bag1.get(5061) == 1
            and sl99_bag1.get(32066, 0) == 0
            and sl99_bag1.get(32067, 0) == 0
            and sl99_bag1.get(5064) == 1
            and sl99_ranks1.get(5063) == 10
            and sl99_ranks1.get(5061) == 10
            and sl99_ranks1.get(5037, 0) == 0
            and sl99_ranks1.get(5057, 0) == 0
            and sl99_levels1.get(5063) == 5
            and sl99_levels1.get(5061) == 6
            and sl99_exps1.get(5063) == 1920
            and sl99_exps1.get(5061) == 3840
            and any(row["item_id"] == 5063 and row["ger_id"] == 1000
                    and row["pos"] == 1 for row in sl99_equips1)
            and not any(row["item_id"] == 5037 for row in sl99_equips1)
            and sl99_rank_rows == [(5061, 10), (5063, 10)]
            and sl99_level_rows == [(5061, 6), (5063, 5)]
            and sl99_exp_rows == [(5061, 3840), (5063, 1920)]
            and any(row == (5063, 1000, 1) for row in sl99_equip_rows)
            and not any(row[0] == 5037 for row in sl99_equip_rows),
            f"res=({sl99_normal},{sl99_ess}) "
            f"bag={ {k: sl99_bag1.get(k, 0) for k in (5037, 5057, 5061, 5063, 5064, 32066, 32067)} } "
            f"ranks={sl99_ranks1} levels={sl99_levels1} exps={sl99_exps1} "
            f"equips={sl99_equips1} rows={sl99_rank_rows}/"
            f"{sl99_level_rows}/{sl99_exp_rows}/{sl99_equip_rows}")

        sl99.close()
        server.kill()
        server.start()
        sl99_reload = login(args.port, sl99_acct)
        sl99_reload_bag = dict(bag_items(sl99_reload))
        sl99_reload_ranks = bag_ranks(sl99_reload)
        sl99_reload_levels = bag_levels(sl99_reload)
        sl99_reload_exps = bag_item_exps(sl99_reload)
        sl99_reload_equips = item_equips(sl99_reload)
        sl99_again = item_stone_legend(sl99_reload, 5063)
        sl99_ess_again = item_stone_legend(sl99_reload, 5061)
        sl99_reload.close()
        con = sqlite3.connect(args.db)
        sl99_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "god 5063/5061, rekeyed rank/level/exp, equip row and consumed "
            "materials survive SIGKILL; both answer 5 already legendary",
            sl99_reload_bag.get(5037, 0) == 0
            and sl99_reload_bag.get(5057, 0) == 0
            and sl99_reload_bag.get(5063) == 1
            and sl99_reload_bag.get(5061) == 1
            and sl99_reload_bag.get(32066, 0) == 0
            and sl99_reload_bag.get(32067, 0) == 0
            and sl99_reload_ranks.get(5063) == 10
            and sl99_reload_ranks.get(5061) == 10
            and sl99_reload_levels.get(5063) == 5
            and sl99_reload_levels.get(5061) == 6
            and sl99_reload_exps.get(5063) == 1920
            and sl99_reload_exps.get(5061) == 3840
            and any(row["item_id"] == 5063 and row["ger_id"] == 1000
                    and row["pos"] == 1 for row in sl99_reload_equips)
            and sl99_again == {"status": 5, "ok": True}
            and sl99_ess_again == {"status": 5, "ok": True}
            and sl99_reload_version == SCHEMA_VERSION,
            f"bag={ {k: sl99_reload_bag.get(k, 0) for k in (5061, 5063, 32066, 32067)} } "
            f"ranks={sl99_reload_ranks} levels={sl99_reload_levels} "
            f"exps={sl99_reload_exps} equips={sl99_reload_equips} "
            f"again=({sl99_again},{sl99_ess_again}) "
            f"version={sl99_reload_version}")

        print("phase 100: M41 粉色装备升品 cs_item_up_rank_pink (0x29B6) / item_rank_over_tim (schema v68)")
        urp100_acct = account + "urp100"
        urp100_probe = login(args.port, urp100_acct)
        urp100_uid = role_snapshot(urp100_probe)["uid"]
        for urp100_item, urp100_count, urp100_title in (
                (10837, 1, "urp100 super"),
                (13002, 1, "urp100 blackgold"),
                (20101, 1, "urp100 exp 100"),
                (20102, 30, "urp100 exp 500"),
                (20104, 2, "urp100 exp 10000"),
                (21217, 1, "urp100 max exp"),
                (32159, 2, "urp100 blackgold mat"),
                (21176, 1, "urp100 stone mat"),
                (10101, 1, "urp100 non pink")):
            mail_draw(urp100_probe, mail_grant(urp100_probe, MAIL_BOX,
                                               MAIL_TID, urp100_title,
                                               urp100_item, urp100_count))
        urp100_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE item_rank_over_tim")
        con.execute("PRAGMA user_version=67")
        con.commit()
        con.close()
        server.start()
        urp100_migrate = login(args.port, urp100_acct)
        con = sqlite3.connect(args.db)
        urp100_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        urp100_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND "
            "name='item_rank_over_tim'").fetchall()]
        con.close()
        failures += not step(
            "a v67 database migrates to schema v68 and adds item_rank_over_tim",
            urp100_version == SCHEMA_VERSION
            and urp100_tables == ["item_rank_over_tim"],
            f"version={urp100_version} tables={urp100_tables}")

        urp100_migrate.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                    "VALUES(?,?,1)", (urp100_uid, 10837))
        con.execute("INSERT INTO item_rank_over_tim(role_id,item_id,"
                    "rank_over_tim) VALUES(?,?,15000)",
                    (urp100_uid, 10837))
        con.execute("INSERT INTO item_equip(role_id,item_id,ger_id,pos) "
                    "VALUES(?,?,1000,1)", (urp100_uid, 10837))
        con.commit()
        con.close()
        server.start()
        urp100 = login(args.port, urp100_acct)
        urp100_missing = item_up_rank_pink(urp100, 999999, 20101, 1)
        urp100_nonpink = item_up_rank_pink(urp100, 10101, 20101, 1)
        urp100_wrong = item_up_rank_pink(urp100, 10837, 21176, 1)
        urp100_short = item_up_rank_pink(urp100, 10837, 20102, 31)
        urp100_zero = item_up_rank_pink(urp100, 10837, 20102, 0)
        urp100_bag0 = dict(bag_items(urp100))
        urp100_ranks0 = bag_ranks(urp100)
        urp100_rots0 = bag_rank_over_tims(urp100)
        urp100_equips_rots0 = item_equip_rank_over_tims(urp100)
        con = sqlite3.connect(args.db)
        urp100_rank_rows0 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (urp100_uid,)).fetchall()
        urp100_rot_rows0 = con.execute(
            "SELECT item_id,rank_over_tim FROM item_rank_over_tim "
            "WHERE role_id=? ORDER BY item_id", (urp100_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_up_rank_pink refuses 2/2/5/4/4 without consuming or "
            "losing the seeded rank/rankOverTim/equip row",
            urp100_missing == {"status": 2, "ok": True}
            and urp100_nonpink == {"status": 2, "ok": True}
            and urp100_wrong == {"status": 5, "ok": True}
            and urp100_short == {"status": 4, "ok": True}
            and urp100_zero == {"status": 4, "ok": True}
            and urp100_bag0.get(10837) == 1
            and urp100_bag0.get(13002) == 1
            and urp100_bag0.get(10101) == 1
            and urp100_bag0.get(20101) == 1
            and urp100_bag0.get(20102) == 30
            and urp100_bag0.get(20104) == 2
            and urp100_bag0.get(21217) == 1
            and urp100_bag0.get(32159) == 2
            and urp100_bag0.get(21176) == 1
            and urp100_ranks0.get(10837) == 1
            and urp100_rots0.get(10837) == 15000
            and urp100_equips_rots0.get(10837) == 15000
            and urp100_rank_rows0 == [(10837, 1)]
            and urp100_rot_rows0 == [(10837, 15000)],
            f"refuse=({urp100_missing},{urp100_nonpink},{urp100_wrong},"
            f"{urp100_short},{urp100_zero}) "
            f"bag={ {k: urp100_bag0.get(k, 0) for k in (10837, 13002, 10101, 20101, 20102, 20104, 21217, 32159, 21176)} } "
            f"ranks={urp100_ranks0} rots={urp100_rots0} "
            f"equip_rots={urp100_equips_rots0} "
            f"rows={urp100_rank_rows0}/{urp100_rot_rows0}")

        urp100_two = item_up_rank_pink(urp100, 10837, 20104, 2)
        urp100_bag1 = dict(bag_items(urp100))
        urp100_ranks1 = bag_ranks(urp100)
        urp100_rots1 = bag_rank_over_tims(urp100)
        urp100_equips_rots1 = item_equip_rank_over_tims(urp100)
        con = sqlite3.connect(args.db)
        urp100_rank_rows1 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (urp100_uid,)).fetchall()
        urp100_rot_rows1 = con.execute(
            "SELECT item_id,rank_over_tim FROM item_rank_over_tim "
            "WHERE role_id=? ORDER BY item_id", (urp100_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_up_rank_pink adds 20104x2 to seeded exp 15000, raises "
            "10837 rank 1->2 / exp 35000 and emits it in bag/equip/DB",
            urp100_two == {"status": 1, "uid": 10837, "rank": 2,
                           "rank_over_tim": 35000, "ok": True}
            and urp100_bag1.get(10837) == 1
            and urp100_bag1.get(20104, 0) == 0
            and urp100_bag1.get(20102) == 30
            and urp100_ranks1.get(10837) == 2
            and urp100_rots1.get(10837) == 35000
            and urp100_equips_rots1.get(10837) == 35000
            and urp100_rank_rows1 == [(10837, 2)]
            and urp100_rot_rows1 == [(10837, 35000)],
            f"res={urp100_two} "
            f"bag={ {k: urp100_bag1.get(k, 0) for k in (10837, 20102, 20104)} } "
            f"ranks={urp100_ranks1} rots={urp100_rots1} "
            f"equip_rots={urp100_equips_rots1} "
            f"rows={urp100_rank_rows1}/{urp100_rot_rows1}")

        urp100_bg = item_up_rank_pink(urp100, 13002, 32159, 2)
        urp100_max = item_up_rank_pink(urp100, 10837, 21217, 1)
        urp100_max_refuse = item_up_rank_pink(urp100, 10837, 20102, 1)
        urp100_bag2 = dict(bag_items(urp100))
        urp100_ranks2 = bag_ranks(urp100)
        urp100_rots2 = bag_rank_over_tims(urp100)
        con = sqlite3.connect(args.db)
        urp100_rank_rows2 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (urp100_uid,)).fetchall()
        urp100_rot_rows2 = con.execute(
            "SELECT item_id,rank_over_tim FROM item_rank_over_tim "
            "WHERE role_id=? ORDER BY item_id", (urp100_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_up_rank_pink raises blackgold 13002 0->2 / exp 200, "
            "clamps 10837 at rank 100 / 20010000 and rejects with 3",
            urp100_bg == {"status": 1, "uid": 13002, "rank": 2,
                          "rank_over_tim": 200, "ok": True}
            and urp100_max == {"status": 1, "uid": 10837, "rank": 100,
                               "rank_over_tim": 20010000, "ok": True}
            and urp100_max_refuse == {"status": 3, "ok": True}
            and urp100_bag2.get(10837) == 1
            and urp100_bag2.get(13002) == 1
            and urp100_bag2.get(32159, 0) == 0
            and urp100_bag2.get(21217, 0) == 0
            and urp100_bag2.get(20102) == 30
            and urp100_ranks2.get(10837) == 100
            and urp100_ranks2.get(13002) == 2
            and urp100_rots2.get(10837) == 20010000
            and urp100_rots2.get(13002) == 200
            and (10837, 100) in urp100_rank_rows2
            and (13002, 2) in urp100_rank_rows2
            and (10837, 20010000) in urp100_rot_rows2
            and (13002, 200) in urp100_rot_rows2,
            f"bg={urp100_bg} max={urp100_max} refuse={urp100_max_refuse} "
            f"bag={ {k: urp100_bag2.get(k, 0) for k in (10837, 13002, 32159, 21217, 20102)} } "
            f"ranks={urp100_ranks2} rots={urp100_rots2} "
            f"rows={urp100_rank_rows2}/{urp100_rot_rows2}")

        urp100.close()
        server.kill()
        server.start()
        urp100_reload = login(args.port, urp100_acct)
        urp100_reload_bag = dict(bag_items(urp100_reload))
        urp100_reload_ranks = bag_ranks(urp100_reload)
        urp100_reload_rots = bag_rank_over_tims(urp100_reload)
        urp100_reload_equips_rots = item_equip_rank_over_tims(urp100_reload)
        urp100_reload_refuse = item_up_rank_pink(urp100_reload, 10837,
                                                 20102, 1)
        urp100_reload.close()
        con = sqlite3.connect(args.db)
        urp100_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "pink rank 10837/13002, rankOverTim 20010000/200, equip record "
            "and remaining 20102x30 survive SIGKILL; rank-100 still answers 3",
            urp100_reload_bag.get(10837) == 1
            and urp100_reload_bag.get(13002) == 1
            and urp100_reload_bag.get(20102) == 30
            and urp100_reload_bag.get(20104, 0) == 0
            and urp100_reload_bag.get(21217, 0) == 0
            and urp100_reload_bag.get(32159, 0) == 0
            and urp100_reload_ranks.get(10837) == 100
            and urp100_reload_ranks.get(13002) == 2
            and urp100_reload_rots.get(10837) == 20010000
            and urp100_reload_rots.get(13002) == 200
            and urp100_reload_equips_rots.get(10837) == 20010000
            and urp100_reload_refuse == {"status": 3, "ok": True}
            and urp100_reload_version == SCHEMA_VERSION,
            f"bag={ {k: urp100_reload_bag.get(k, 0) for k in (10837, 13002, 20102, 20104, 21217, 32159)} } "
            f"ranks={urp100_reload_ranks} rots={urp100_reload_rots} "
            f"equip_rots={urp100_reload_equips_rots} "
            f"refuse={urp100_reload_refuse} "
            f"version={urp100_reload_version}")

        print("phase 101: M41 符石吞噬 cs_stone_eat (0x2992)")
        se101_acct = account + "se101"
        se101 = login(args.port, se101_acct)
        se101_uid = role_snapshot(se101)["uid"]
        for se101_item, se101_count, se101_title in (
                (5001, 1, "se101 target"),
                (5002, 1, "se101 normal mat"),
                (5003, 1, "se101 equipped mat"),
                (5004, 1, "se101 rank mat"),
                (5030, 1, "se101 card star3"),
                (5031, 1, "se101 card star4"),
                (5032, 1, "se101 card star5"),
                (5033, 1, "se101 card star6"),
                (5016, 1, "se101 full mat"),
                (5029, 1, "se101 exp card target"),
                (5048, 1, "se101 essence target"),
                (5049, 1, "se101 essence mat")):
            mail_draw(se101, mail_grant(se101, MAIL_BOX, MAIL_TID,
                                        se101_title, se101_item,
                                        se101_count))
        se101.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                    "VALUES(?,?,1)", (se101_uid, 5004))
        con.commit()
        con.close()
        server.start()
        se101 = login(args.port, se101_acct)
        se101_ger, _, _, _ = ger_row(se101)
        se101_equip = item_up_equip(se101, se101_ger, 60, 5003)
        se101_missing = item_stone_eat(se101, 999999, [5002])
        se101_expcard = item_stone_eat(se101, 5029, [5002])
        se101_zero = item_stone_eat(se101, 5001, [])
        se101_missing_mat = item_stone_eat(se101, 5001, [5998])
        se101_self = item_stone_eat(se101, 5001, [5001])
        se101_equipped_mat = item_stone_eat(se101, 5001, [5003])
        se101_bag0 = dict(bag_items(se101))
        se101_levels0 = bag_levels(se101)
        se101_exps0 = bag_item_exps(se101)
        con = sqlite3.connect(args.db)
        se101_level_rows0 = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (se101_uid,)).fetchall()
        se101_exp_rows0 = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (se101_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_stone_eat refuses 5/8/3/4/3/2 without consuming or changing "
            "target exp/level or DB rows",
            se101_equip == (1, se101_ger, 60, 5003, True)
            and se101_missing == {"status": 5, "ok": True}
            and se101_expcard == {"status": 8, "ok": True}
            and se101_zero == {"status": 3, "ok": True}
            and se101_missing_mat == {"status": 4, "ok": True}
            and se101_self == {"status": 3, "ok": True}
            and se101_equipped_mat == {"status": 2, "ok": True}
            and se101_bag0.get(5001) == 1
            and se101_bag0.get(5002) == 1
            and se101_bag0.get(5003) == 1
            and se101_bag0.get(5004) == 1
            and se101_bag0.get(5030) == 1
            and se101_bag0.get(5031) == 1
            and se101_bag0.get(5032) == 1
            and se101_bag0.get(5033) == 1
            and se101_bag0.get(5016) == 1
            and se101_levels0.get(5001) == 1
            and se101_exps0.get(5001, 0) == 0
            and se101_level_rows0 == []
            and se101_exp_rows0 == [],
            f"equip={se101_equip} refuse=({se101_missing},{se101_expcard},"
            f"{se101_zero},{se101_missing_mat},{se101_self},"
            f"{se101_equipped_mat}) "
            f"bag={ {k: se101_bag0.get(k, 0) for k in (5001,5002,5003,5004,5030,5031,5032,5033,5016)} } "
            f"level={se101_levels0.get(5001)} exp={se101_exps0.get(5001)} "
            f"db={se101_level_rows0}/{se101_exp_rows0}")

        se101_eat1 = item_stone_eat(se101, 5001, [5002])
        se101_bag1 = dict(bag_items(se101))
        se101_levels1 = bag_levels(se101)
        se101_exps1 = bag_item_exps(se101)
        con = sqlite3.connect(args.db)
        se101_level_rows1 = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (se101_uid,)).fetchall()
        se101_exp_rows1 = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (se101_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_stone_eat eats normal 5002 into 5001 for 9 exp -> level 2 "
            "and persists item_level/item_exp rows",
            se101_eat1 == {"status": 1, "uid": 5001, "item_id": 5001,
                           "level": 2, "rank": 0, "count": 1, "exp": 9,
                           "new_exp": 9, "new_level": 2, "ok": True}
            and se101_bag1.get(5001) == 1
            and se101_bag1.get(5002, 0) == 0
            and se101_bag1.get(5003) == 1
            and se101_levels1.get(5001) == 2
            and se101_exps1.get(5001) == 9
            and se101_level_rows1 == [(5001, 2)]
            and se101_exp_rows1 == [(5001, 9)],
            f"eat={se101_eat1} "
            f"bag={ {k: se101_bag1.get(k, 0) for k in (5001,5002,5003)} } "
            f"level={se101_levels1.get(5001)} exp={se101_exps1.get(5001)} "
            f"rows={se101_level_rows1}/{se101_exp_rows1}")

        se101_eat2 = item_stone_eat(se101, 5001, [5004])
        se101_levels2 = bag_levels(se101)
        se101_exps2 = bag_item_exps(se101)
        con = sqlite3.connect(args.db)
        se101_level_rows2 = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (se101_uid,)).fetchall()
        se101_exp_rows2 = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (se101_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_stone_eat uses seeded material rank 1: 5004 adds "
            "9*(1+1)=18 exp -> 5001 exp 27 / level 3",
            se101_eat2 == {"status": 1, "uid": 5001, "item_id": 5001,
                           "level": 3, "rank": 0, "count": 1, "exp": 27,
                           "new_exp": 27, "new_level": 3, "ok": True}
            and dict(bag_items(se101)).get(5004, 0) == 0
            and se101_levels2.get(5001) == 3
            and se101_exps2.get(5001) == 27
            and se101_level_rows2 == [(5001, 3)]
            and se101_exp_rows2 == [(5001, 27)],
            f"eat={se101_eat2} "
            f"bag5004={dict(bag_items(se101)).get(5004, 0)} "
            f"level={se101_levels2.get(5001)} exp={se101_exps2.get(5001)} "
            f"rows={se101_level_rows2}/{se101_exp_rows2}")

        se101_eat3 = item_stone_eat(se101, 5001, [5031])
        se101_eat4 = item_stone_eat(se101, 5001, [5032])
        se101_eat5 = item_stone_eat(se101, 5001, [5033])
        se101_full = item_stone_eat(se101, 5001, [5016])
        se101_ess = item_stone_eat(se101, 5048, [5049])
        se101_bag3 = dict(bag_items(se101))
        se101_levels3 = bag_levels(se101)
        se101_exps3 = bag_item_exps(se101)
        con = sqlite3.connect(args.db)
        se101_level_rows3 = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (se101_uid,)).fetchall()
        se101_exp_rows3 = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (se101_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_stone_eat scales Type40 cards, clamps 5001 at level 10 / "
            "exp 990, rejects full with 6 and resolves essence 5048->level 3",
            se101_eat3 == {"status": 1, "uid": 5001, "item_id": 5001,
                           "level": 6, "rank": 0, "count": 1, "exp": 327,
                           "new_exp": 327, "new_level": 6, "ok": True}
            and se101_eat4 == {"status": 1, "uid": 5001, "item_id": 5001,
                               "level": 9, "rank": 0, "count": 1, "exp": 927,
                               "new_exp": 927, "new_level": 9, "ok": True}
            and se101_eat5 == {"status": 1, "uid": 5001, "item_id": 5001,
                               "level": 10, "rank": 0, "count": 1, "exp": 990,
                               "new_exp": 990, "new_level": 10, "ok": True}
            and se101_full == {"status": 6, "ok": True}
            and se101_ess == {"status": 1, "uid": 5048, "item_id": 5048,
                              "level": 3, "rank": 0, "count": 1, "exp": 600,
                              "new_exp": 600, "new_level": 3, "ok": True}
            and se101_bag3.get(5001) == 1
            and se101_bag3.get(5031, 0) == 0
            and se101_bag3.get(5032, 0) == 0
            and se101_bag3.get(5033, 0) == 0
            and se101_bag3.get(5016) == 1
            and se101_bag3.get(5048) == 1
            and se101_bag3.get(5049, 0) == 0
            and se101_levels3.get(5001) == 10
            and se101_exps3.get(5001) == 990
            and se101_levels3.get(5048) == 3
            and se101_exps3.get(5048) == 600
            and (5001, 10) in se101_level_rows3
            and (5048, 3) in se101_level_rows3
            and (5001, 990) in se101_exp_rows3
            and (5048, 600) in se101_exp_rows3,
            f"eat=({se101_eat3},{se101_eat4},{se101_eat5}) full={se101_full} "
            f"ess={se101_ess} "
            f"bag={ {k: se101_bag3.get(k, 0) for k in (5001,5031,5032,5033,5016,5048,5049)} } "
            f"levels={se101_levels3} exps={se101_exps3} "
            f"rows={se101_level_rows3}/{se101_exp_rows3}")

        se101.close()
        server.kill()
        server.start()
        se101_reload = login(args.port, se101_acct)
        se101_reload_bag = dict(bag_items(se101_reload))
        se101_reload_levels = bag_levels(se101_reload)
        se101_reload_exps = bag_item_exps(se101_reload)
        se101_reload_full = item_stone_eat(se101_reload, 5001, [5016])
        se101_reload_equips = item_equips(se101_reload)
        se101_reload.close()
        con = sqlite3.connect(args.db)
        se101_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        se101_reload_level_rows = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (se101_uid,)).fetchall()
        se101_reload_exp_rows = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (se101_uid,)).fetchall()
        con.close()
        failures += not step(
            "stone eat 5001/5048 level+exp rows, remaining 5016, equipped "
            "material 5003 and schema v68 survive SIGKILL; full still answers 6",
            se101_reload_bag.get(5001) == 1
            and se101_reload_bag.get(5016) == 1
            and se101_reload_bag.get(5048) == 1
            and se101_reload_bag.get(5002, 0) == 0
            and se101_reload_bag.get(5004, 0) == 0
            and se101_reload_bag.get(5031, 0) == 0
            and se101_reload_bag.get(5049, 0) == 0
            and se101_reload_levels.get(5001) == 10
            and se101_reload_levels.get(5048) == 3
            and se101_reload_exps.get(5001) == 990
            and se101_reload_exps.get(5048) == 600
            and (5001, 10) in se101_reload_level_rows
            and (5048, 3) in se101_reload_level_rows
            and (5001, 990) in se101_reload_exp_rows
            and (5048, 600) in se101_reload_exp_rows
            and any(row["item_id"] == 5003 and row["ger_id"] == se101_ger
                    and row["pos"] == 60 for row in se101_reload_equips)
            and se101_reload_full == {"status": 6, "ok": True}
            and se101_reload_version == SCHEMA_VERSION,
            f"bag={ {k: se101_reload_bag.get(k, 0) for k in (5001,5016,5048,5002,5004,5031,5049)} } "
            f"levels={se101_reload_levels} exps={se101_reload_exps} "
            f"full={se101_reload_full} "
            f"equips={se101_reload_equips} rows={se101_reload_level_rows}/"
            f"{se101_reload_exp_rows} version={se101_reload_version}")

        print("phase 102: M41 宝物精炼 cs_item_eat (0x2989)")
        ie102_acct = account + "ie102"
        ie102_probe = login(args.port, ie102_acct)
        ie102_uid = role_snapshot(ie102_probe)["uid"]
        for ie102_item, ie102_title in (
                (10102, "ie102 normal target"),
                (10302, "ie102 seeded rank mat"),
                (10303, "ie102 full target"),
                (10305, "ie102 equipped mat"),
                (10306, "ie102 star5 mat a"),
                (10308, "ie102 normal mat a"),
                (10309, "ie102 normal mat b"),
                (10310, "ie102 star5 mat b"),
                (10311, "ie102 star5 mat c"),
                (10312, "ie102 seeded exp mat"),
                (10502, "ie102 star5 target"),
                (10503, "ie102 star5 reject mat"),
                (5034, "ie102 nonrankable mat"),
                (5005, "ie102 rune mat")):
            mail_draw(ie102_probe, mail_grant(ie102_probe, MAIL_BOX,
                                              MAIL_TID, ie102_title,
                                              ie102_item, 1))
        ie102_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                    "VALUES(?,?,1)", (ie102_uid, 10302))
        con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                    "VALUES(?,?,9)", (ie102_uid, 10303))
        con.execute("INSERT INTO item_exp(role_id,item_id,item_exp) "
                    "VALUES(?,?,50)", (ie102_uid, 10312))
        con.commit()
        con.close()
        server.start()
        ie102 = login(args.port, ie102_acct)
        ie102_ger, _, _, _ = ger_row(ie102)
        ie102_equip = item_up_equip(ie102, ie102_ger, 62, 10305)
        ie102_missing_target = item_eat(ie102, 999999, [10308])
        ie102_missing_mat = item_eat(ie102, 10102, [999998])
        ie102_zero = item_eat(ie102, 10102, [])
        ie102_self = item_eat(ie102, 10102, [10102])
        ie102_dup = item_eat(ie102, 10102, [10308, 10308])
        ie102_equipped_mat = item_eat(ie102, 10102, [10305])
        ie102_rank_mat = item_eat(ie102, 10102, [10302])
        ie102_full = item_eat(ie102, 10303, [10308])
        ie102_star5_mat = item_eat(ie102, 10102, [10503])
        ie102_nonrank = item_eat(ie102, 10102, [5034])
        ie102_rune = item_eat(ie102, 10102, [5005])
        ie102_bag0 = dict(bag_items(ie102))
        ie102_ranks0 = bag_ranks(ie102)
        ie102_exps0 = bag_item_exps(ie102)
        con = sqlite3.connect(args.db)
        ie102_rank_rows0 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (ie102_uid,)).fetchall()
        ie102_exp_rows0 = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (ie102_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_eat refuses 5/5/3/3/3/2/3/4/3/3/3 without consuming or "
            "changing target rank/exp or seeded DB rows",
            ie102_equip == (1, ie102_ger, 62, 10305, True)
            and ie102_missing_target == {"status": 5, "ok": True}
            and ie102_missing_mat == {"status": 5, "ok": True}
            and ie102_zero == {"status": 3, "ok": True}
            and ie102_self == {"status": 3, "ok": True}
            and ie102_dup == {"status": 3, "ok": True}
            and ie102_equipped_mat == {"status": 2, "ok": True}
            and ie102_rank_mat == {"status": 3, "ok": True}
            and ie102_full == {"status": 4, "ok": True}
            and ie102_star5_mat == {"status": 3, "ok": True}
            and ie102_nonrank == {"status": 3, "ok": True}
            and ie102_rune == {"status": 3, "ok": True}
            and all(ie102_bag0.get(k) == 1 for k in (
                10102, 10302, 10303, 10305, 10306, 10308, 10309,
                10310, 10311, 10312, 10502, 10503, 5034, 5005))
            and ie102_ranks0.get(10102, 0) == 0
            and ie102_exps0.get(10102, 0) == 0
            and ie102_rank_rows0 == [(10302, 1), (10303, 9)]
            and ie102_exp_rows0 == [(10312, 50)],
            f"equip={ie102_equip} refuse=({ie102_missing_target},"
            f"{ie102_missing_mat},{ie102_zero},{ie102_self},{ie102_dup},"
            f"{ie102_equipped_mat},{ie102_rank_mat},{ie102_full},"
            f"{ie102_star5_mat},{ie102_nonrank},{ie102_rune}) "
            f"bag={ {k: ie102_bag0.get(k, 0) for k in (10102,10302,10303,10305,10308,10309,10502,5034,5005)} } "
            f"rank={ie102_ranks0.get(10102)} exp={ie102_exps0.get(10102)} "
            f"rows={ie102_rank_rows0}/{ie102_exp_rows0}")

        ie102_eat1 = item_eat(ie102, 10102, [10308, 10309])
        ie102_bag1 = dict(bag_items(ie102))
        ie102_ranks1 = bag_ranks(ie102)
        ie102_exps1 = bag_item_exps(ie102)
        con = sqlite3.connect(args.db)
        ie102_rank_rows1 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (ie102_uid,)).fetchall()
        ie102_exp_rows1 = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (ie102_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_eat eats 10308+10309 into 10102 for exp 20 -> rank 1 "
            "and persists item_rank/item_exp rows",
            ie102_eat1 == {"status": 1, "uid": 10102, "rank": 1,
                           "exp": 20, "ok": True}
            and ie102_bag1.get(10102) == 1
            and ie102_bag1.get(10308, 0) == 0
            and ie102_bag1.get(10309, 0) == 0
            and ie102_ranks1.get(10102) == 1
            and ie102_exps1.get(10102) == 20
            and ie102_rank_rows1 == [(10102, 1), (10302, 1),
                                     (10303, 9)]
            and ie102_exp_rows1 == [(10102, 20), (10312, 50)],
            f"eat={ie102_eat1} "
            f"bag={ {k: ie102_bag1.get(k, 0) for k in (10102,10308,10309)} } "
            f"rank={ie102_ranks1.get(10102)} exp={ie102_exps1.get(10102)} "
            f"rows={ie102_rank_rows1}/{ie102_exp_rows1}")

        ie102_eat2 = item_eat(ie102, 10502, [10306, 10310])
        ie102_ranks2 = bag_ranks(ie102)
        ie102_exps2 = bag_item_exps(ie102)
        con = sqlite3.connect(args.db)
        ie102_rank_rows2 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (ie102_uid,)).fetchall()
        ie102_exp_rows2 = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (ie102_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_eat uses the star-5 exp5 table: 10502 reaches exp 20 "
            "but stays rank 0 and only writes the item_exp row",
            ie102_eat2 == {"status": 1, "uid": 10502, "rank": 0,
                           "exp": 20, "ok": True}
            and dict(bag_items(ie102)).get(10306, 0) == 0
            and dict(bag_items(ie102)).get(10310, 0) == 0
            and ie102_ranks2.get(10502, 0) == 0
            and ie102_exps2.get(10502) == 20
            and ie102_rank_rows2 == [(10102, 1), (10302, 1),
                                     (10303, 9)]
            and ie102_exp_rows2 == [(10102, 20), (10312, 50),
                                    (10502, 20)],
            f"eat={ie102_eat2} rank={ie102_ranks2.get(10502)} "
            f"exp={ie102_exps2.get(10502)} "
            f"rows={ie102_rank_rows2}/{ie102_exp_rows2}")

        ie102_eat3 = item_eat(ie102, 10502, [10312])
        ie102_bag3 = dict(bag_items(ie102))
        ie102_ranks3 = bag_ranks(ie102)
        ie102_exps3 = bag_item_exps(ie102)
        con = sqlite3.connect(args.db)
        ie102_rank_rows3 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (ie102_uid,)).fetchall()
        ie102_exp_rows3 = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (ie102_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_eat carries seeded material exp 50 as 60 gain: 10502 "
            "moves to exp 80 / rank 1 and deletes the 10312 item_exp row",
            ie102_eat3 == {"status": 1, "uid": 10502, "rank": 1,
                           "exp": 80, "ok": True}
            and ie102_bag3.get(10312, 0) == 0
            and ie102_ranks3.get(10502) == 1
            and ie102_exps3.get(10502) == 80
            and ie102_rank_rows3 == [(10102, 1), (10302, 1),
                                     (10303, 9), (10502, 1)]
            and ie102_exp_rows3 == [(10102, 20), (10502, 80)],
            f"eat={ie102_eat3} bag10312={ie102_bag3.get(10312, 0)} "
            f"rank={ie102_ranks3.get(10502)} exp={ie102_exps3.get(10502)} "
            f"rows={ie102_rank_rows3}/{ie102_exp_rows3}")

        ie102.close()
        server.kill()
        server.start()
        ie102_reload = login(args.port, ie102_acct)
        ie102_reload_bag = dict(bag_items(ie102_reload))
        ie102_reload_ranks = bag_ranks(ie102_reload)
        ie102_reload_exps = bag_item_exps(ie102_reload)
        ie102_reload_full = item_eat(ie102_reload, 10303, [10308])
        ie102_reload_equips = item_equips(ie102_reload)
        ie102_reload.close()
        con = sqlite3.connect(args.db)
        ie102_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        ie102_reload_rank_rows = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (ie102_uid,)).fetchall()
        ie102_reload_exp_rows = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (ie102_uid,)).fetchall()
        con.close()
        failures += not step(
            "item eat 10102/10502 rank+exp rows, equipped 10305, seeded full "
            "10303 and schema v68 survive SIGKILL; full still answers 4",
            ie102_reload_bag.get(10102) == 1
            and ie102_reload_bag.get(10502) == 1
            and ie102_reload_bag.get(10302) == 1
            and ie102_reload_bag.get(10303) == 1
            and ie102_reload_bag.get(10305) == 1
            and ie102_reload_bag.get(5034) == 1
            and ie102_reload_bag.get(5005) == 1
            and ie102_reload_bag.get(10311) == 1
            and ie102_reload_bag.get(10503) == 1
            and all(ie102_reload_bag.get(k, 0) == 0 for k in (
                10306, 10308, 10309, 10310, 10312))
            and ie102_reload_ranks.get(10102) == 1
            and ie102_reload_ranks.get(10502) == 1
            and ie102_reload_ranks.get(10302) == 1
            and ie102_reload_ranks.get(10303) == 9
            and ie102_reload_exps.get(10102) == 20
            and ie102_reload_exps.get(10502) == 80
            and ie102_reload_rank_rows == [(10102, 1), (10302, 1),
                                           (10303, 9), (10502, 1)]
            and ie102_reload_exp_rows == [(10102, 20), (10502, 80)]
            and any(row["item_id"] == 10305 and row["ger_id"] == ie102_ger
                    and row["pos"] == 62 for row in ie102_reload_equips)
            and ie102_reload_full == {"status": 4, "ok": True}
            and ie102_reload_version == SCHEMA_VERSION,
            f"bag={ {k: ie102_reload_bag.get(k, 0) for k in (10102,10502,10302,10303,10305,5034,5005,10306,10308,10309,10310,10311,10312,10503)} } "
            f"ranks={ie102_reload_ranks} exps={ie102_reload_exps} "
            f"rows={ie102_reload_rank_rows}/{ie102_reload_exp_rows} "
            f"full={ie102_reload_full} equips={ie102_reload_equips} "
            f"version={ie102_reload_version}")

        print("phase 103: M41 装备退化 cs_item_down_rank (0x29A4)")
        dr103_acct = account + "dr103"
        dr103_probe = login(args.port, dr103_acct)
        dr103_uid = role_snapshot(dr103_probe)["uid"]
        for dr103_item, dr103_title in (
                (10201, "dr103 rank2 target"),
                (10207, "dr103 rank0 item"),
                (5034, "dr103 non-equip"),
                (5005, "dr103 rune")):
            mail_draw(dr103_probe, mail_grant(dr103_probe, MAIL_BOX,
                                              MAIL_TID, dr103_title,
                                              dr103_item, 1))
        dr103_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                    "VALUES(?,?,2)", (dr103_uid, 10201))
        con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                    "VALUES(?,?,5)", (dr103_uid, 5005))
        con.commit()
        con.close()
        server.start()
        dr103 = login(args.port, dr103_acct)
        dr103_missing = item_down_rank(dr103, 999999)
        dr103_bad = item_down_rank(dr103, 5034)
        dr103_rune = item_down_rank(dr103, 5005)
        dr103_zero = item_down_rank(dr103, 10207)
        dr103_bag0 = dict(bag_items(dr103))
        dr103_ranks0 = bag_ranks(dr103)
        con = sqlite3.connect(args.db)
        dr103_rank_rows0 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (dr103_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_down_rank refuses missing 3, non-equip/rune 5 and rank0 "
            "2 without changing bag or seeded rank rows",
            dr103_missing == {"status": 3, "ok": True}
            and dr103_bad == {"status": 5, "ok": True}
            and dr103_rune == {"status": 5, "ok": True}
            and dr103_zero == {"status": 2, "ok": True}
            and all(dr103_bag0.get(k) == 1 for k in (10201, 10207, 5034, 5005))
            and dr103_bag0.get(12, 0) == 0
            and dr103_ranks0.get(10201) == 2
            and dr103_ranks0.get(5005) == 5
            and dr103_rank_rows0 == [(5005, 5), (10201, 2)],
            f"refuse=({dr103_missing},{dr103_bad},{dr103_rune},{dr103_zero}) "
            f"bag={ {k: dr103_bag0.get(k, 0) for k in (10201,10207,5034,5005,12)} } "
            f"ranks={dr103_ranks0} rows={dr103_rank_rows0}")

        dr103_down1 = item_down_rank(dr103, 10201)
        dr103_bag1 = dict(bag_items(dr103))
        dr103_ranks1 = bag_ranks(dr103)
        con = sqlite3.connect(args.db)
        dr103_rank_rows1 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (dr103_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_down_rank lowers 10201 rank 2 -> 1, grants box 12 and "
            "persists the updated item_rank row",
            dr103_down1 == {"status": 1, "rewards": [(12, 1)], "uid": 10201,
                            "rank": 1, "ok": True}
            and dr103_bag1.get(10201) == 1
            and dr103_bag1.get(12) == 1
            and dr103_ranks1.get(10201) == 1
            and dr103_ranks1.get(5005) == 5
            and dr103_rank_rows1 == [(5005, 5), (10201, 1)],
            f"down={dr103_down1} "
            f"bag={ {k: dr103_bag1.get(k, 0) for k in (10201,12)} } "
            f"ranks={dr103_ranks1} rows={dr103_rank_rows1}")

        dr103_down2 = item_down_rank(dr103, 10201)
        dr103_zero2 = item_down_rank(dr103, 10201)
        dr103_bag2 = dict(bag_items(dr103))
        dr103_ranks2 = bag_ranks(dr103)
        con = sqlite3.connect(args.db)
        dr103_rank_rows2 = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (dr103_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_down_rank removes the 10201 row at rank 0, stacks box "
            "12 to 2 and refuses a third attempt with 2",
            dr103_down2 == {"status": 1, "rewards": [(12, 1)], "uid": 10201,
                            "rank": 0, "ok": True}
            and dr103_zero2 == {"status": 2, "ok": True}
            and dr103_bag2.get(10201) == 1
            and dr103_bag2.get(12) == 2
            and dr103_ranks2.get(10201, 0) == 0
            and dr103_ranks2.get(5005) == 5
            and dr103_rank_rows2 == [(5005, 5)],
            f"down2={dr103_down2} zero2={dr103_zero2} "
            f"bag={ {k: dr103_bag2.get(k, 0) for k in (10201,12)} } "
            f"ranks={dr103_ranks2} rows={dr103_rank_rows2}")

        dr103.close()
        server.kill()
        server.start()
        dr103_reload = login(args.port, dr103_acct)
        dr103_reload_bag = dict(bag_items(dr103_reload))
        dr103_reload_ranks = bag_ranks(dr103_reload)
        dr103_reload_rune = item_down_rank(dr103_reload, 5005)
        dr103_reload_zero = item_down_rank(dr103_reload, 10201)
        dr103_reload.close()
        con = sqlite3.connect(args.db)
        dr103_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        dr103_reload_rows = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (dr103_uid,)).fetchall()
        con.close()
        failures += not step(
            "down_rank box 12x2, cleared 10201 rank, untouched 5005 rank 5 "
            "and schema v68 survive SIGKILL; rune still answers 5",
            dr103_reload_bag.get(10201) == 1
            and dr103_reload_bag.get(10207) == 1
            and dr103_reload_bag.get(5034) == 1
            and dr103_reload_bag.get(5005) == 1
            and dr103_reload_bag.get(12) == 2
            and dr103_reload_ranks.get(10201, 0) == 0
            and dr103_reload_ranks.get(5005) == 5
            and dr103_reload_rows == [(5005, 5)]
            and dr103_reload_rune == {"status": 5, "ok": True}
            and dr103_reload_zero == {"status": 2, "ok": True}
            and dr103_reload_version == SCHEMA_VERSION,
            f"bag={ {k: dr103_reload_bag.get(k, 0) for k in (10201,10207,5034,5005,12)} } "
            f"ranks={dr103_reload_ranks} rows={dr103_reload_rows} "
            f"rune={dr103_reload_rune} zero={dr103_reload_zero} "
            f"version={dr103_reload_version}")

        print("phase 104: M41 一键换装 cs_item_auto_up_equip (0x2990)")
        ae104_acct = account + "ae104"
        ae104_probe = login(args.port, ae104_acct)
        ae104_uid = role_snapshot(ae104_probe)["uid"]
        ae104_ger, _, _, _ = ger_row(ae104_probe)
        for ae104_item, ae104_title in (
                (10849, "ae104 shield star2"),
                (10853, "ae104 shield star3"),
                (10857, "ae104 shield star4"),
                (5009, "ae104 rune star4"),
                (5013, "ae104 rune star5 red"),
                (5010, "ae104 rune2 star4"),
                (5014, "ae104 rune2 star5 blue"),
                (17401, "ae104 Z star4 red"),
                (17501, "ae104 Z star5 red"),
                (17402, "ae104 Z star4 blue"),
                (17502, "ae104 Z star5 blue"),
                (15307, "ae104 trainer star2"),
                (15407, "ae104 trainer star3"),
                (15507, "ae104 trainer star4"),
                (6004, "ae104 trainer gem star1"),
                (6010, "ae104 trainer gem star2")):
            mail_draw(ae104_probe, mail_grant(
                ae104_probe, MAIL_BOX, MAIL_TID, ae104_title,
                ae104_item, 1))
        ae104_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET level=100 WHERE id=?", (ae104_uid,))
        con.commit()
        con.close()
        server.start()
        ae104 = login(args.port, ae104_acct)
        ae104_invalid = item_auto_up_equip(ae104, 999999, 1)
        ae104_mode5 = item_auto_up_equip(ae104, ae104_ger, 5)
        ae104_mode1 = item_auto_up_equip(ae104, ae104_ger, 1)
        ae104_mode1_again = item_auto_up_equip(ae104, ae104_ger, 1)
        ae104_equips1 = item_equips(ae104)
        ae104_mode2 = item_auto_up_equip(ae104, ae104_ger, 2)
        ae104_mode2_again = item_auto_up_equip(ae104, ae104_ger, 2)
        ae104_equips2 = item_equips(ae104)
        ae104_mode4 = item_auto_up_equip(ae104, ae104_ger, 4)
        ae104_mode4_again = item_auto_up_equip(ae104, ae104_ger, 4)
        ae104_equips3 = item_equips(ae104)
        ae104_trainer1 = item_auto_up_equip(ae104, 1000, 1)
        ae104_trainer1_again = item_auto_up_equip(ae104, 1000, 1)
        ae104_equips4 = item_equips(ae104)
        ae104_trainer2 = item_auto_up_equip(ae104, 1000, 2)
        ae104_trainer2_again = item_auto_up_equip(ae104, 1000, 2)
        ae104_equips5 = item_equips(ae104)
        ae104_bag = dict(bag_items(ae104))
        con = sqlite3.connect(args.db)
        ae104_rows1 = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "ORDER BY item_id", (ae104_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_item_auto_up_equip validates ger/page and fails 2/3 on "
            "level-100 slot pages",
            ae104_invalid == (1, True) and ae104_mode5 == (1, True)
            and ae104_mode1 == (0, True)
            and ae104_mode1_again == (3, True)
            and ae104_mode2 == (0, True)
            and ae104_mode2_again == (3, True)
            and ae104_mode4 == (0, True)
            and ae104_mode4_again == (3, True)
            and ae104_trainer1 == (0, True)
            and ae104_trainer1_again == (3, True)
            and ae104_trainer2 == (0, True)
            and ae104_trainer2_again == (3, True),
            f"invalid={ae104_invalid} mode5={ae104_mode5} "
            f"m1=({ae104_mode1},{ae104_mode1_again}) "
            f"m2=({ae104_mode2},{ae104_mode2_again}) "
            f"m4=({ae104_mode4},{ae104_mode4_again}) "
            f"t1=({ae104_trainer1},{ae104_trainer1_again}) "
            f"t2=({ae104_trainer2},{ae104_trainer2_again})")

        def ae104_at(rows: list[dict], item_id: int) -> tuple[int, int] | None:
            for row in rows:
                if row["item_id"] == item_id:
                    return row["ger_id"], row["pos"]
            return None

        failures += not step(
            "cs_item_auto_up_equip picks 10857 slot35, 5014/5013 slots "
            "11/12, 17502/17501 slots 20/21, 15507 slot121 and 6010 slot131",
            ae104_at(ae104_equips1, 10857) == (ae104_ger, 35)
            and all(ae104_at(ae104_equips1, item) is None
                    for item in (10849, 10853))
            and ae104_at(ae104_equips2, 5014) == (ae104_ger, 11)
            and ae104_at(ae104_equips2, 5013) == (ae104_ger, 12)
            and all(ae104_at(ae104_equips2, item) is None
                    for item in (5009, 5010))
            and ae104_at(ae104_equips3, 17502) == (ae104_ger, 20)
            and ae104_at(ae104_equips3, 17501) == (ae104_ger, 21)
            and all(ae104_at(ae104_equips3, item) is None
                    for item in (17401, 17402))
            and ae104_at(ae104_equips4, 15507) == (1000, 121)
            and all(ae104_at(ae104_equips4, item) is None
                    for item in (15307, 15407))
            and ae104_at(ae104_equips5, 6010) == (1000, 131)
            and ae104_at(ae104_equips5, 6004) is None
            and (5014, ae104_ger, 11) in ae104_rows1
            and (5013, ae104_ger, 12) in ae104_rows1
            and (10857, ae104_ger, 35) in ae104_rows1
            and (17502, ae104_ger, 20) in ae104_rows1
            and (17501, ae104_ger, 21) in ae104_rows1
            and (15507, 1000, 121) in ae104_rows1
            and (6010, 1000, 131) in ae104_rows1
            and all(ae104_bag.get(item) == 1 for item in (
                10849, 10853, 10857, 5009, 5013, 5010, 5014, 17401,
                17501, 17402, 17502, 15307, 15407, 15507, 6004, 6010)),
            f"e1={ae104_equips1} e2={ae104_equips2} e3={ae104_equips3} "
            f"e4={ae104_equips4} e5={ae104_equips5} rows={ae104_rows1}")

        ae104.close()
        server.kill()
        server.start()
        ae104_reload = login(args.port, ae104_acct)
        ae104_reload_equips = item_equips(ae104_reload)
        ae104_reload_mode1 = item_auto_up_equip(ae104_reload, ae104_ger, 1)
        ae104_reload_mode2 = item_auto_up_equip(ae104_reload, ae104_ger, 2)
        ae104_reload_trainer = item_auto_up_equip(ae104_reload, 1000, 1)
        ae104_reload.close()
        con = sqlite3.connect(args.db)
        ae104_reload_rows = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "ORDER BY item_id", (ae104_uid,)).fetchall()
        ae104_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "auto-equipped slots survive SIGKILL, keep answering 3 and "
            "remain schema v68",
            ae104_at(ae104_reload_equips, 10857) == (ae104_ger, 35)
            and ae104_at(ae104_reload_equips, 5014) == (ae104_ger, 11)
            and ae104_at(ae104_reload_equips, 5013) == (ae104_ger, 12)
            and ae104_at(ae104_reload_equips, 17502) == (ae104_ger, 20)
            and ae104_at(ae104_reload_equips, 17501) == (ae104_ger, 21)
            and ae104_at(ae104_reload_equips, 15507) == (1000, 121)
            and ae104_at(ae104_reload_equips, 6010) == (1000, 131)
            and ae104_reload_mode1 == (3, True)
            and ae104_reload_mode2 == (3, True)
            and ae104_reload_trainer == (3, True)
            and (5014, ae104_ger, 11) in ae104_reload_rows
            and (5013, ae104_ger, 12) in ae104_reload_rows
            and (10857, ae104_ger, 35) in ae104_reload_rows
            and (17502, ae104_ger, 20) in ae104_reload_rows
            and (17501, ae104_ger, 21) in ae104_reload_rows
            and (15507, 1000, 121) in ae104_reload_rows
            and (6010, 1000, 131) in ae104_reload_rows
            and ae104_reload_version == SCHEMA_VERSION,
            f"equips={ae104_reload_equips} rows={ae104_reload_rows} "
            f"again=({ae104_reload_mode1},{ae104_reload_mode2},"
            f"{ae104_reload_trainer}) version={ae104_reload_version}")

        print("phase 105: M41 装备兑换 cs_item_x_get (0x29A2)")
        xg105_acct = account + "xg105"
        xg105_probe = login(args.port, xg105_acct)
        xg105_uid = role_snapshot(xg105_probe)["uid"]
        xg105_setup = (
            (7010, 2, "xg105 key stone 7010"),
            (10701, 1, "xg105 apollo cost 1"),
            (10703, 1, "xg105 apollo cost 2"),
            (10704, 1, "xg105 apollo cost 3"),
            (10705, 1, "xg105 apollo cost 4"),
            (10702, 1, "xg105 genesis cost 1"),
            (10707, 1, "xg105 genesis cost 2"),
            (10708, 1, "xg105 genesis cost 3"),
            (10710, 1, "xg105 genesis cost 4"),
            (10711, 1, "xg105 kryss cost 1"),
            (10712, 1, "xg105 kryss cost 2"),
            (10713, 1, "xg105 kryss cost 3"),
            (10714, 1, "xg105 kryss cost 4"),
            (10715, 1, "xg105 ranked cost 1"),
            (10716, 1, "xg105 ranked cost 2"),
            (10717, 1, "xg105 ranked cost 3"),
            (10718, 1, "xg105 ranked cost 4"),
            (15801, 1, "xg105 trainer cost 1"),
            (15802, 1, "xg105 trainer cost 2"),
            (15803, 1, "xg105 trainer cost 3"),
            (15804, 1, "xg105 trainer cost 4"),
            (15805, 1, "xg105 trainer extra 1"),
            (15806, 1, "xg105 trainer extra 2"),
            (15807, 1, "xg105 trainer extra 3"),
            (5005, 1, "xg105 rune wrong type"))
        for xg105_item, xg105_count, xg105_title in xg105_setup:
            mail_draw(xg105_probe, mail_grant(
                xg105_probe, MAIL_BOX, MAIL_TID, xg105_title,
                xg105_item, xg105_count))
        xg105_probe.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET diamond=1000, ticket=150 WHERE id=?",
                    (xg105_uid,))
        con.execute("INSERT INTO item_rank(role_id,item_id,item_rank) "
                    "VALUES(?,?,5)", (xg105_uid, 10715))
        con.commit()
        con.close()
        server.start()
        xg105 = login(args.port, xg105_acct)
        xg105_bad_target = item_x_get(xg105, 9999, [])
        xg105_missing = item_x_get(
            xg105, 10719, [999998, 10701, 10703, 10704])
        xg105_short = item_x_get(xg105, 10719, [10701, 10703])
        xg105_type = item_x_get(
            xg105, 10719, [10701, 10703, 10704, 5005])
        xg105_ranked = item_x_get(
            xg105, 10719, [10715, 10716, 10717, 10718])
        xg105_bag0 = dict(bag_items(xg105))
        xg105_snap0 = role_snapshot(xg105)
        xg105_m5a = item_x_get(xg105, 7020, [(7010 << 32) | 1])
        xg105_m5b = item_x_get(xg105, 7040, [(7010 << 32) | 1])
        xg105_m6 = item_x_get(
            xg105, 10719, [10701, 10703, 10704, 10705])
        xg105_m7 = item_x_get(
            xg105, 10725, [10702, 10707, 10708, 10710])
        xg105_m9 = item_x_get(
            xg105, 10750, [10711, 10712, 10713, 10714])
        xg105_m8 = item_x_get(
            xg105, 15813, [15801, 15802, 15803, 15804])
        xg105_bag1 = dict(bag_items(xg105))
        xg105_snap1 = role_snapshot(xg105)
        xg105_m8_short = item_x_get(
            xg105, 15814, [15813, 15805, 15806, 15807])
        xg105_bag2 = dict(bag_items(xg105))
        con = sqlite3.connect(args.db)
        xg105_rows = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "ORDER BY item_id", (xg105_uid,)).fetchall()
        xg105_rank_rows = con.execute(
            "SELECT item_id,item_rank FROM item_rank WHERE role_id=? "
            "ORDER BY item_id", (xg105_uid,)).fetchall()
        con.close()
        xg105_cost_ids = (7010, 10701, 10703, 10704, 10705, 10702, 10707,
                          10708, 10710, 10711, 10712, 10713, 10714,
                          15801, 15802, 15803, 15804)
        xg105_rows_map = dict(xg105_rows)
        failures += not step(
            "cs_item_x_get refuses 2/3/4/5/6 on rank-5 cost and clears two "
            "key stones, four suit sets and one trainer set with ticket",
            xg105_bad_target == (2, True)
            and xg105_missing == (3, True)
            and xg105_short == (4, True)
            and xg105_type == (5, True)
            and xg105_ranked == (6, True)
            and all(xg105_bag0.get(k) == v
                    for k, v in ((10701, 1), (10703, 1), (10704, 1),
                                 (10705, 1), (5005, 1), (10715, 1),
                                 (7010, 2)))
            and xg105_snap0["gold"] == 1000
            and xg105_snap0["ticket"] == 150
            and xg105_m5a == (1, True) and xg105_m5b == (1, True)
            and xg105_m6 == (1, True) and xg105_m7 == (1, True)
            and xg105_m9 == (1, True) and xg105_m8 == (1, True)
            and xg105_snap1["gold"] == 0
            and xg105_snap1["ticket"] == 50
            and xg105_m8_short == (4, True)
            and xg105_bag2.get(15813) == 1
            and xg105_bag2.get(15805) == 1
            and all(xg105_bag1.get(k, 0) == 0
                    for k in xg105_cost_ids)
            and xg105_bag1.get(7020) == 1
            and xg105_bag1.get(7040) == 1
            and xg105_bag1.get(10719) == 1
            and xg105_bag1.get(10725) == 1
            and xg105_bag1.get(10750) == 1
            and xg105_bag1.get(15813) == 1
            and xg105_bag1.get(15814, 0) == 0
            and xg105_bag1.get(5005) == 1
            and xg105_bag1.get(10715) == 1
            and xg105_rows_map.get(7020) == 1
            and xg105_rows_map.get(10719) == 1
            and xg105_rows_map.get(10725) == 1
            and xg105_rows_map.get(10750) == 1
            and xg105_rows_map.get(15813) == 1
            and xg105_rows_map.get(5005) == 1
            and all(xg105_rows_map.get(k, 0) == 0
                    for k in xg105_cost_ids)
            and xg105_rank_rows == [(10715, 5)],
            f"refuse=({xg105_bad_target},{xg105_missing},{xg105_short},"
            f"{xg105_type},{xg105_ranked}) snap0={xg105_snap0} "
            f"snap1={xg105_snap1} m8short={xg105_m8_short} "
            f"bag1={ {k: xg105_bag1.get(k, 0) for k in xg105_cost_ids} } "
            f"targets={ {k: xg105_bag1.get(k, 0) for k in (7020,7040,10719,10725,10750,15813,15814)} } "
            f"rows={xg105_rows} rank_rows={xg105_rank_rows}")

        xg105.close()
        server.kill()
        server.start()
        xg105_reload = login(args.port, xg105_acct)
        xg105_reload_bag = dict(bag_items(xg105_reload))
        xg105_reload_snap = role_snapshot(xg105_reload)
        xg105_reload_ranked = item_x_get(
            xg105_reload, 10719, [10715, 10716, 10717, 10718])
        xg105_reload_m8 = item_x_get(
            xg105_reload, 15814, [15813, 15805, 15806, 15807])
        xg105_reload.close()
        con = sqlite3.connect(args.db)
        xg105_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "x_get targets, currencies, consumed costs and rank-5 refusal "
            "survive SIGKILL on schema v68",
            all(xg105_reload_bag.get(k, 0) == 0
                for k in xg105_cost_ids)
            and xg105_reload_bag.get(7020) == 1
            and xg105_reload_bag.get(7040) == 1
            and xg105_reload_bag.get(10719) == 1
            and xg105_reload_bag.get(10725) == 1
            and xg105_reload_bag.get(10750) == 1
            and xg105_reload_bag.get(15813) == 1
            and xg105_reload_bag.get(15814, 0) == 0
            and xg105_reload_bag.get(5005) == 1
            and xg105_reload_bag.get(10715) == 1
            and xg105_reload_bag.get(15805) == 1
            and xg105_reload_snap["gold"] == 0
            and xg105_reload_snap["ticket"] == 50
            and xg105_reload_ranked == (6, True)
            and xg105_reload_m8 == (4, True)
            and xg105_reload_version == SCHEMA_VERSION,
            f"bag={ {k: xg105_reload_bag.get(k, 0) for k in (7020,7040,10719,10725,10750,15813,15814,5005,10715)} } "
            f"snap={xg105_reload_snap} ranked={xg105_reload_ranked} "
            f"m8={xg105_reload_m8} version={xg105_reload_version}")

        print("phase 106: M41 技能宝石合成 cs_diamond_combine (0x5462)")
        dc106_acct = account + "dc106"
        dc106_probe = login(args.port, dc106_acct)
        dc106_uid = role_snapshot(dc106_probe)["uid"]
        mail_draw(dc106_probe, mail_grant(
            dc106_probe, MAIL_BOX, MAIL_TID, "dc106 gem a", 3101, 2))
        dc106_probe.close()
        dc106 = login(args.port, dc106_acct)
        dc106_bag0 = dict(bag_items(dc106))
        dc106_snap0 = role_snapshot(dc106)
        dc106_unknown = diamond_combine(dc106, 9999, 1)
        dc106_final = diamond_combine(dc106, 3701, 1)
        dc106_zero = diamond_combine(dc106, 3101, 0)
        dc106_short = diamond_combine(dc106, 3101, 1)
        dc106_bag1 = dict(bag_items(dc106))
        dc106_snap1 = role_snapshot(dc106)
        mail_draw(dc106, mail_grant(
            dc106, MAIL_BOX, MAIL_TID, "dc106 gem b", 3101, 1))
        dc106_gold = diamond_combine(dc106, 3101, 1)
        dc106_bag2 = dict(bag_items(dc106))
        dc106_snap2 = role_snapshot(dc106)
        failures += not step(
            "cs_diamond_combine refuses unknown/final 2, count 0 as 4, short "
            "material as 3 and 金币 < 10000 as 5 without mutating",
            dc106_unknown == (2, True) and dc106_final == (2, True)
            and dc106_zero == (4, True) and dc106_short == (3, True)
            and dc106_gold == (5, True)
            and dc106_bag1.get(3101, 0) == dc106_bag0.get(3101, 0) == 2
            and dc106_bag1.get(3102, 0) == dc106_bag0.get(3102, 0)
            and dc106_bag2.get(3101, 0) == dc106_bag1.get(3101, 0) + 1 == 3
            and dc106_bag2.get(3102, 0) == dc106_bag1.get(3102, 0)
            and dc106_snap1["coin"] == dc106_snap0["coin"]
            and dc106_snap2["coin"] == dc106_snap1["coin"],
            f"status=({dc106_unknown},{dc106_final},{dc106_zero},"
            f"{dc106_short},{dc106_gold}) "
            f"bag0={dc106_bag0.get(3101, 0)} bag1={dc106_bag1.get(3101, 0)} "
            f"bag2={dc106_bag2.get(3101, 0)} "
            f"coin={dc106_snap0['coin']}->{dc106_snap1['coin']}->"
            f"{dc106_snap2['coin']}")
        dc106.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET gold=25000 WHERE id=?", (dc106_uid,))
        con.commit()
        con.close()
        server.start()
        dc106 = login(args.port, dc106_acct)
        dc106_ok = diamond_combine(dc106, 3101, 1)
        dc106_bag3 = dict(bag_items(dc106))
        dc106_snap3 = role_snapshot(dc106)
        con = sqlite3.connect(args.db)
        dc106_rows = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "ORDER BY item_id", (dc106_uid,)).fetchall()
        dc106_db_gold = con.execute(
            "SELECT gold FROM role WHERE id=?", (dc106_uid,)).fetchone()[0]
        con.close()
        failures += not step(
            "cs_diamond_combine consumes 3x3101 + 10000 金币 for one 3102 and "
            "persists both item and 金币 rows",
            dc106_ok == (1, True)
            and dc106_snap3["coin"] == 15000
            and dc106_bag3.get(3101, 0) == 0
            and dc106_bag3.get(3102, 0) == 1
            and 3101 not in dict(dc106_rows)
            and dict(dc106_rows).get(3102) == 1
            and dc106_db_gold == 15000,
            f"status={dc106_ok} snap={dc106_snap3} "
            f"bag={ {k: dc106_bag3.get(k, 0) for k in (3101,3102)} } "
            f"rows={dc106_rows} db_gold={dc106_db_gold}")
        dc106.close()
        server.kill()
        server.start()
        dc106_reload = login(args.port, dc106_acct)
        dc106_reload_bag = dict(bag_items(dc106_reload))
        dc106_reload_snap = role_snapshot(dc106_reload)
        dc106_reload_gold = diamond_combine(dc106_reload, 3101, 1)
        dc106_reload_bag_after = dict(bag_items(dc106_reload))
        con = sqlite3.connect(args.db)
        dc106_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "combined 3102 and 15000 金币 survive SIGKILL on schema v68 and "
            "reject a new combine without 3101",
            dc106_reload_bag.get(3101, 0) == 0
            and dc106_reload_bag.get(3102, 0) == 1
            and dc106_reload_snap["coin"] == 15000
            and dc106_reload_gold == (3, True)
            and dc106_reload_bag_after == dc106_reload_bag
            and dc106_reload_version == SCHEMA_VERSION,
            f"bag={dc106_reload_bag} snap={dc106_reload_snap} "
            f"again={dc106_reload_gold} "
            f"version={dc106_reload_version}")
        dc106_reload.close()

        print("phase 107: M41 技能宝石批量合成 cs_diamond_batch_combine (0x5471)")
        db107_acct = account + "db107"
        db107_probe = login(args.port, db107_acct)
        db107_uid = role_snapshot(db107_probe)["uid"]
        mail_draw(db107_probe, mail_grant(
            db107_probe, MAIL_BOX, MAIL_TID, "db107 gem 3101", 3101, 3))
        mail_draw(db107_probe, mail_grant(
            db107_probe, MAIL_BOX, MAIL_TID, "db107 gem 3102", 3102, 2))
        db107_probe.close()
        db107 = login(args.port, db107_acct)
        db107_bag0 = dict(bag_items(db107))
        db107_snap0 = role_snapshot(db107)
        db107_empty = diamond_batch_combine(db107, [])
        db107_unknown = diamond_batch_combine(db107, [9999])
        db107_final = diamond_batch_combine(db107, [3701])
        db107_dup = diamond_batch_combine(db107, [3101, 3101])
        db107_nogold = diamond_batch_combine(db107, [3101, 3102])
        db107_bag1 = dict(bag_items(db107))
        db107_snap1 = role_snapshot(db107)
        failures += not step(
            "cs_diamond_batch_combine refuses empty/duplicate 4, unknown/final "
            "2 and zero 金币 5 without mutating",
            db107_empty == (4, True) and db107_unknown == (2, True)
            and db107_final == (2, True) and db107_dup == (4, True)
            and db107_nogold == (5, True)
            and db107_bag1.get(3101, 0) == db107_bag0.get(3101, 0) == 3
            and db107_bag1.get(3102, 0) == db107_bag0.get(3102, 0) == 2
            and db107_bag1.get(3201, 0) == db107_bag0.get(3201, 0)
            and db107_snap1["coin"] == db107_snap0["coin"],
            f"status=({db107_empty},{db107_unknown},{db107_final},"
            f"{db107_dup},{db107_nogold}) "
            f"bag1={ {k: db107_bag1.get(k, 0) for k in (3101,3102,3201)} } "
            f"coin={db107_snap0['coin']}->{db107_snap1['coin']}")
        db107.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET gold=15000 WHERE id=?", (db107_uid,))
        con.commit()
        con.close()
        server.start()
        db107 = login(args.port, db107_acct)
        db107_partial = diamond_batch_combine(db107, [3101, 3102])
        db107_bag2 = dict(bag_items(db107))
        db107_snap2 = role_snapshot(db107)
        con = sqlite3.connect(args.db)
        db107_rows2 = dict(con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "ORDER BY item_id", (db107_uid,)).fetchall())
        db107_db_gold2 = con.execute(
            "SELECT gold FROM role WHERE id=?", (db107_uid,)).fetchone()[0]
        con.close()
        failures += not step(
            "cs_diamond_batch_combine partial 8 consumes 3x3101 for 10000 "
            "金币 and persists 3x3102 + 5000 金币",
            db107_partial == (8, True)
            and db107_bag2.get(3101, 0) == 0
            and db107_bag2.get(3102, 0) == 3
            and db107_bag2.get(3201, 0) == 0
            and db107_snap2["coin"] == 5000
            and db107_rows2.get(3101, 0) == 0
            and db107_rows2.get(3102) == 3
            and db107_rows2.get(3201, 0) == 0
            and db107_db_gold2 == 5000,
            f"status={db107_partial} "
            f"bag={ {k: db107_bag2.get(k, 0) for k in (3101,3102,3201)} } "
            f"rows={db107_rows2} coin={db107_snap2['coin']} "
            f"db_gold={db107_db_gold2}")
        db107.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET gold=55000 WHERE id=?", (db107_uid,))
        con.commit()
        con.close()
        server.start()
        db107 = login(args.port, db107_acct)
        db107_full = diamond_batch_combine(db107, [3102])
        db107_bag3 = dict(bag_items(db107))
        db107_snap3 = role_snapshot(db107)
        con = sqlite3.connect(args.db)
        db107_rows3 = dict(con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "ORDER BY item_id", (db107_uid,)).fetchall())
        db107_db_gold3 = con.execute(
            "SELECT gold FROM role WHERE id=?", (db107_uid,)).fetchone()[0]
        con.close()
        failures += not step(
            "cs_diamond_batch_combine second pass consumes 3x3102 for 50000 "
            "金币 and persists 3201 + 5000 金币",
            db107_full == (1, True)
            and db107_bag3.get(3101, 0) == 0
            and db107_bag3.get(3102, 0) == 0
            and db107_bag3.get(3201, 0) == 1
            and db107_snap3["coin"] == 5000
            and db107_rows3.get(3102, 0) == 0
            and db107_rows3.get(3201) == 1
            and db107_db_gold3 == 5000,
            f"status={db107_full} "
            f"bag={ {k: db107_bag3.get(k, 0) for k in (3101,3102,3201)} } "
            f"rows={db107_rows3} coin={db107_snap3['coin']} "
            f"db_gold={db107_db_gold3}")
        db107.close()
        server.kill()
        server.start()
        db107_reload = login(args.port, db107_acct)
        db107_reload_bag = dict(bag_items(db107_reload))
        db107_reload_snap = role_snapshot(db107_reload)
        db107_reload_again = diamond_batch_combine(db107_reload, [3201])
        db107_reload_bag_after = dict(bag_items(db107_reload))
        con = sqlite3.connect(args.db)
        db107_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "batch-combined 3201 and 5000 金币 survive SIGKILL on schema v68 "
            "and a lone 3201 answers 3",
            db107_reload_bag.get(3101, 0) == 0
            and db107_reload_bag.get(3102, 0) == 0
            and db107_reload_bag.get(3201, 0) == 1
            and db107_reload_snap["coin"] == 5000
            and db107_reload_again == (3, True)
            and db107_reload_bag_after == db107_reload_bag
            and db107_reload_version == SCHEMA_VERSION,
            f"bag={db107_reload_bag} snap={db107_reload_snap} "
            f"again={db107_reload_again} version={db107_reload_version}")
        db107_reload.close()

        print("phase 108: M41 飞机装备加载 cs_plane_item_equip (0x5b09)")
        pe108_acct = account + "pe108"
        pe108_probe = login(args.port, pe108_acct)
        pe108_uid = role_snapshot(pe108_probe)["uid"]
        mail_draw(pe108_probe, mail_grant(
            pe108_probe, MAIL_BOX, MAIL_TID, "pe108 plane A", PLANE_ITEM_A, 1))
        mail_draw(pe108_probe, mail_grant(
            pe108_probe, MAIL_BOX, MAIL_TID, "pe108 plane B", PLANE_ITEM_B, 1))
        pe108_probe.close()
        pe108 = login(args.port, pe108_acct)
        pe108_r0 = Reader(pe108.call(CMD_PLANE_ITEM_EQUIP).payload)
        pe108_rows0 = read_plane_item_equip(pe108_r0)
        pe108_tail0 = pe108_r0.pos == len(pe108_r0.data)
        pe108_eq_a = Reader(pe108.call(
            CMD_PLANE_EQUIP,
            struct.pack(">HHQH", 6, 2, PLANE_ITEM_A, 0)).payload).u8()
        pe108_eq_b = Reader(pe108.call(
            CMD_PLANE_EQUIP,
            struct.pack(">HHQH", 7, 4, PLANE_ITEM_B, 0)).payload).u8()
        pe108_r1 = Reader(pe108.call(CMD_PLANE_ITEM_EQUIP).payload)
        pe108_rows1 = read_plane_item_equip(pe108_r1)
        pe108_tail1 = pe108_r1.pos == len(pe108_r1.data)
        con = sqlite3.connect(args.db)
        pe108_db = con.execute(
            "SELECT plane_id,slot,item_id FROM plane_equip WHERE role_id=? "
            "ORDER BY plane_id,slot", (pe108_uid,)).fetchall()
        con.close()
        pe108.close()
        failures += not step(
            "cs_plane_item_equip answers 0x5b0a EquipRecord rows for two "
            "plane-equipped items and persists both plane_equip rows",
            pe108_rows0 == [] and pe108_tail0
            and pe108_eq_a == PLANE_EQUIP_OK and pe108_eq_b == PLANE_EQUIP_OK
            and pe108_tail1 and len(pe108_rows1) == 2
            and [(row["uid"], row["item_id"], row["ger_id"], row["pos"])
                 for row in pe108_rows1]
            == [(PLANE_ITEM_A, PLANE_ITEM_A, 0, 2),
                (PLANE_ITEM_B, PLANE_ITEM_B, 0, 4)]
            and pe108_db == [(6, 2, PLANE_ITEM_A), (7, 4, PLANE_ITEM_B)],
            f"rows0={pe108_rows0}/{pe108_tail0} eq=({pe108_eq_a},{pe108_eq_b}) "
            f"rows1={[(r['uid'], r['item_id'], r['ger_id'], r['pos']) for r in pe108_rows1]}"
            f"/{pe108_tail1} db={pe108_db}")

        server.kill()
        con = sqlite3.connect(args.db)
        con.execute(
            "INSERT OR REPLACE INTO plane_equip(role_id,plane_id,slot,item_id) "
            "VALUES(?,?,?,?)", (pe108_uid, 8, 1, 999999))
        con.commit()
        con.close()
        server.start()
        pe108 = login(args.port, pe108_acct)
        pe108_r2 = Reader(pe108.call(CMD_PLANE_ITEM_EQUIP).payload)
        pe108_rows2 = read_plane_item_equip(pe108_r2)
        pe108_tail2 = pe108_r2.pos == len(pe108_r2.data)
        con = sqlite3.connect(args.db)
        pe108_db2 = con.execute(
            "SELECT plane_id,slot,item_id FROM plane_equip WHERE role_id=? "
            "ORDER BY plane_id,slot", (pe108_uid,)).fetchall()
        pe108_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        pe108.close()
        failures += not step(
            "plane item equip rows survive SIGKILL on schema v68 and a stale "
            "missing-item row is filtered without being written",
            pe108_tail2 and len(pe108_rows2) == 2
            and [(row["uid"], row["item_id"], row["pos"]) for row in pe108_rows2]
            == [(PLANE_ITEM_A, PLANE_ITEM_A, 2),
                (PLANE_ITEM_B, PLANE_ITEM_B, 4)]
            and pe108_db2 == [(6, 2, PLANE_ITEM_A), (7, 4, PLANE_ITEM_B),
                              (8, 1, 999999)]
            and pe108_version == SCHEMA_VERSION,
            f"rows2={[(r['uid'], r['item_id'], r['pos']) for r in pe108_rows2]}"
            f"/{pe108_tail2} db={pe108_db2} version={pe108_version}")

        print("phase 109: M41 专属装备升级 cs_exclue_equip_levelup (0x2985)")
        ex109_acct = account + "ex109"
        ex109_probe = login(args.port, ex109_acct)
        ex109_uid = role_snapshot(ex109_probe)["uid"]
        mail_draw(ex109_probe, mail_grant(
            ex109_probe, MAIL_BOX, MAIL_TID, "ex109 star4",
            EXCLUE_EQUIP_STAR4_ITEM, 1))
        mail_draw(ex109_probe, mail_grant(
            ex109_probe, MAIL_BOX, MAIL_TID, "ex109 stone",
            EXCLUE_EQUIP_COST_ITEM, 5))
        ex109_probe.close()
        ex109 = login(args.port, ex109_acct)
        ex109_flag0 = exclue_equip_flag(ex109)
        ex109_bag0 = dict(bag_items(ex109))
        ex109_bad_count = exclue_equip_levelup(
            ex109, EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM, 0)
        ex109_bad_cost = exclue_equip_levelup(
            ex109, EXCLUE_EQUIP_STAR4_ITEM, 20007, 1)
        ex109_bad_target = exclue_equip_levelup(
            ex109, 9999, EXCLUE_EQUIP_COST_ITEM, 1)
        ex109_short = exclue_equip_levelup(
            ex109, EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM, 6)
        ex109_flag_ref = exclue_equip_flag(ex109)
        ex109_bag1 = dict(bag_items(ex109))
        con = sqlite3.connect(args.db)
        ex109_lv_rows0 = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (ex109_uid,)).fetchall()
        ex109_exp_rows0 = con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (ex109_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_exclue_equip_levelup refuses count 0/wrong cost 1, unknown "
            "target 2 and short stone 3 without mutating or persisting rows",
            ex109_flag0 == (0, True) and ex109_flag_ref == (0, True)
            and ex109_bad_count == (EXCLUE_EQUIP_INVALID, True)
            and ex109_bad_cost == (EXCLUE_EQUIP_INVALID, True)
            and ex109_bad_target == (EXCLUE_EQUIP_NO_ITEM, True)
            and ex109_short == (EXCLUE_EQUIP_NO_COST, True)
            and ex109_bag1.get(EXCLUE_EQUIP_STAR4_ITEM)
            == ex109_bag0.get(EXCLUE_EQUIP_STAR4_ITEM) == 1
            and ex109_bag1.get(EXCLUE_EQUIP_COST_ITEM)
            == ex109_bag0.get(EXCLUE_EQUIP_COST_ITEM) == 5
            and ex109_lv_rows0 == [] and ex109_exp_rows0 == [],
            f"flag=({ex109_flag0},{ex109_flag_ref}) status=("
            f"{ex109_bad_count},{ex109_bad_cost},{ex109_bad_target},"
            f"{ex109_short}) bag1="
            f"{ {k: ex109_bag1.get(k, 0) for k in (EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM)} } "
            f"lv={ex109_lv_rows0} exp={ex109_exp_rows0}")

        ex109.pushes.clear()
        ex109_lv1 = exclue_equip_levelup(
            ex109, EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM, 1)
        ex109_frames1 = list(ex109.pushes)
        ex109_flag1 = exclue_equip_flag(ex109)
        ex109_levels1 = bag_levels(ex109)
        ex109_exps1 = bag_item_exps(ex109)
        ex109_lv2 = exclue_equip_levelup(
            ex109, EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM, 2)
        ex109_bag2 = dict(bag_items(ex109))
        ex109_levels2 = bag_levels(ex109)
        ex109_exps2 = bag_item_exps(ex109)
        con = sqlite3.connect(args.db)
        ex109_item_rows = dict(con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "ORDER BY item_id", (ex109_uid,)).fetchall())
        ex109_lv_rows = dict(con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (ex109_uid,)).fetchall())
        ex109_exp_rows = dict(con.execute(
            "SELECT item_id,item_exp FROM item_exp WHERE role_id=? "
            "ORDER BY item_id", (ex109_uid,)).fetchall())
        con.close()
        failures += not step(
            "cs_exclue_equip_levelup consumes stones for star4 level2/exp10 then "
            "level3/exp30, pre-pushes 0x2984, flips flag and persists rows",
            ex109_lv1 == (EXCLUE_EQUIP_OK, True)
            and ex109_lv2 == (EXCLUE_EQUIP_OK, True)
            and 0x2984 in {f.cmd for f in ex109_frames1}
            and ex109_flag1 == (1, True)
            and ex109_levels1.get(EXCLUE_EQUIP_STAR4_ITEM) == 2
            and ex109_exps1.get(EXCLUE_EQUIP_STAR4_ITEM) == 10
            and ex109_levels2.get(EXCLUE_EQUIP_STAR4_ITEM) == 3
            and ex109_exps2.get(EXCLUE_EQUIP_STAR4_ITEM) == 30
            and ex109_bag2.get(EXCLUE_EQUIP_STAR4_ITEM) == 1
            and ex109_bag2.get(EXCLUE_EQUIP_COST_ITEM) == 2
            and ex109_item_rows.get(EXCLUE_EQUIP_STAR4_ITEM) == 1
            and ex109_item_rows.get(EXCLUE_EQUIP_COST_ITEM) == 2
            and ex109_lv_rows.get(EXCLUE_EQUIP_STAR4_ITEM) == 3
            and ex109_exp_rows.get(EXCLUE_EQUIP_STAR4_ITEM) == 30,
            f"status=({ex109_lv1},{ex109_lv2}) frames="
            f"{[hex(f.cmd) for f in ex109_frames1]} flag={ex109_flag1} "
            f"lv1={ex109_levels1.get(EXCLUE_EQUIP_STAR4_ITEM)}/"
            f"exp{ex109_exps1.get(EXCLUE_EQUIP_STAR4_ITEM)} "
            f"lv2={ex109_levels2.get(EXCLUE_EQUIP_STAR4_ITEM)}/"
            f"exp{ex109_exps2.get(EXCLUE_EQUIP_STAR4_ITEM)} "
            f"bag={ {k: ex109_bag2.get(k, 0) for k in (EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM)} } "
            f"rows={ex109_item_rows} lv={ex109_lv_rows} exp={ex109_exp_rows}")
        ex109.close()
        server.kill()
        server.start()
        ex109_reload = login(args.port, ex109_acct)
        ex109_reload_flag = exclue_equip_flag(ex109_reload)
        ex109_reload_levels = bag_levels(ex109_reload)
        ex109_reload_exps = bag_item_exps(ex109_reload)
        ex109_reload_bag = dict(bag_items(ex109_reload))
        ex109_reload_short = exclue_equip_levelup(
            ex109_reload, EXCLUE_EQUIP_STAR4_ITEM,
            EXCLUE_EQUIP_COST_ITEM, 3)
        con = sqlite3.connect(args.db)
        ex109_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "star4 level3/exp30, 2 stones and flag 1 survive SIGKILL on schema "
            "v68 and a 3-stone request answers 3",
            ex109_reload_flag == (1, True)
            and ex109_reload_levels.get(EXCLUE_EQUIP_STAR4_ITEM) == 3
            and ex109_reload_exps.get(EXCLUE_EQUIP_STAR4_ITEM) == 30
            and ex109_reload_bag.get(EXCLUE_EQUIP_COST_ITEM) == 2
            and ex109_reload_short == (EXCLUE_EQUIP_NO_COST, True)
            and ex109_reload_version == SCHEMA_VERSION,
            f"flag={ex109_reload_flag} "
            f"level={ex109_reload_levels.get(EXCLUE_EQUIP_STAR4_ITEM)} "
            f"exp={ex109_reload_exps.get(EXCLUE_EQUIP_STAR4_ITEM)} "
            f"stones={ex109_reload_bag.get(EXCLUE_EQUIP_COST_ITEM)} "
            f"short={ex109_reload_short} version={ex109_reload_version}")
        ex109_reload.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE item_level SET level=100 WHERE role_id=? AND item_id=?",
                    (ex109_uid, EXCLUE_EQUIP_STAR4_ITEM))
        con.execute("UPDATE item_exp SET item_exp=113259 WHERE role_id=? AND item_id=?",
                    (ex109_uid, EXCLUE_EQUIP_STAR4_ITEM))
        con.execute("UPDATE item SET count=10 WHERE role_id=? AND item_id=?",
                    (ex109_uid, EXCLUE_EQUIP_COST_ITEM))
        con.commit()
        con.close()
        server.start()
        ex109_max = login(args.port, ex109_acct)
        ex109_max_lv = exclue_equip_levelup(
            ex109_max, EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM, 1)
        ex109_max_bag = dict(bag_items(ex109_max))
        ex109_max_levels = bag_levels(ex109_max)
        ex109_max_exps = bag_item_exps(ex109_max)
        failures += not step(
            "cs_exclue_equip_levelup answers 4 at star4 level 100 and keeps "
            "cap exp 113259 plus 10 stones",
            ex109_max_lv == (EXCLUE_EQUIP_MAX_LEVEL, True)
            and ex109_max_levels.get(EXCLUE_EQUIP_STAR4_ITEM) == 100
            and ex109_max_exps.get(EXCLUE_EQUIP_STAR4_ITEM) == 113259
            and ex109_max_bag.get(EXCLUE_EQUIP_COST_ITEM) == 10,
            f"status={ex109_max_lv} "
            f"level={ex109_max_levels.get(EXCLUE_EQUIP_STAR4_ITEM)} "
            f"exp={ex109_max_exps.get(EXCLUE_EQUIP_STAR4_ITEM)} "
            f"stones={ex109_max_bag.get(EXCLUE_EQUIP_COST_ITEM)}")
        ex109_max.close()
        server.kill()
        server.start()
        ex109_final = login(args.port, ex109_acct)
        ex109_final_flag = exclue_equip_flag(ex109_final)
        ex109_final_lv = exclue_equip_levelup(
            ex109_final, EXCLUE_EQUIP_STAR4_ITEM, EXCLUE_EQUIP_COST_ITEM, 1)
        ex109_final_levels = bag_levels(ex109_final)
        ex109_final_exps = bag_item_exps(ex109_final)
        con = sqlite3.connect(args.db)
        ex109_final_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "star4 level100/exp113259 and flag 1 survive a second SIGKILL and "
            "still refuse with status 4 on schema v68",
            ex109_final_flag == (1, True)
            and ex109_final_lv == (EXCLUE_EQUIP_MAX_LEVEL, True)
            and ex109_final_levels.get(EXCLUE_EQUIP_STAR4_ITEM) == 100
            and ex109_final_exps.get(EXCLUE_EQUIP_STAR4_ITEM) == 113259
            and ex109_final_version == SCHEMA_VERSION,
            f"flag={ex109_final_flag} status={ex109_final_lv} "
            f"level={ex109_final_levels.get(EXCLUE_EQUIP_STAR4_ITEM)} "
            f"exp={ex109_final_exps.get(EXCLUE_EQUIP_STAR4_ITEM)} "
            f"version={ex109_final_version}")
        ex109_final.close()

        print("phase 110: M41 日常奖励面板 cs_daily_get_list/cs_daily_draw "
              "(0x2AF9/0x2AFD)")
        da110_acct = account + "da110"
        da110 = login(args.port, da110_acct)
        da110_uid = role_snapshot(da110)["uid"]
        da110_snap0 = role_snapshot(da110)
        da110_list0, da110_list0_tail = read_daily_reward_list(da110)
        da110_bad0 = daily_draw(da110, 0)
        da110_bad3 = daily_draw(da110, 3)
        da110_title = daily_draw(da110, DAILY_TYPE_TITLE)
        da110_snap1 = role_snapshot(da110)
        da110_list1, da110_list1_tail = read_daily_reward_list(da110)
        da110_title2 = daily_draw(da110, DAILY_TYPE_TITLE)
        da110_snap2 = role_snapshot(da110)
        failures += not step(
            "cs_daily_get_list lists title/day1, daily_draw refuses invalid "
            "types 2, pays reward_title row 0 (100 badge) once and refuses 3",
            da110_list0 == [(DAILY_TYPE_TITLE, 0, 0),
                            (DAILY_TYPE_DAILY, 1, 0)]
            and da110_list0_tail
            and da110_bad0 == (DAILY_DRAW_INVALID, None, True)
            and da110_bad3 == (DAILY_DRAW_INVALID, None, True)
            and da110_title == (DAILY_DRAW_OK, (DAILY_TYPE_TITLE, 0, 1), True)
            and da110_snap1["badge"] == da110_snap0["badge"] + DAILY_TITLE_BADGE
            and da110_list1 == [(DAILY_TYPE_TITLE, 0, 1),
                                (DAILY_TYPE_DAILY, 1, 0)]
            and da110_list1_tail
            and da110_title2 == (DAILY_DRAW_ALREADY, None, True)
            and da110_snap2["badge"] == da110_snap1["badge"],
            f"list0={da110_list0}/{da110_list0_tail} invalid="
            f"({da110_bad0},{da110_bad3}) title={da110_title} "
            f"badge={da110_snap0['badge']}->{da110_snap1['badge']}->"
            f"{da110_snap2['badge']} list1={da110_list1}/{da110_list1_tail} "
            f"again={da110_title2}")

        da110_bag0 = dict(bag_items(da110))
        da110_day1 = daily_draw(da110, DAILY_TYPE_DAILY)
        da110_bag1 = dict(bag_items(da110))
        da110_snap3 = role_snapshot(da110)
        da110_list2, da110_list2_tail = read_daily_reward_list(da110)
        da110_day1_again = daily_draw(da110, DAILY_TYPE_DAILY)
        da110_bag2 = dict(bag_items(da110))
        con = sqlite3.connect(args.db)
        da110_role1 = con.execute(
            "SELECT daily_reward_claimed_day,daily_reward_generic_id,"
            "daily_reward_title_mask FROM role WHERE id=?",
            (da110_uid,)).fetchone()
        con.close()
        failures += not step(
            "cs_daily_draw type 2 pays day 1 (20001/20002 x3 + 1000 badge), "
            "stores day/generic/title mask and refuses a same-day second draw",
            da110_day1 == (DAILY_DRAW_OK, (DAILY_TYPE_DAILY, 1, 1), True)
            and da110_bag1.get(20001, 0)
            == da110_bag0.get(20001, 0) + DAILY_DAY1_COUNT
            and da110_bag1.get(20002, 0)
            == da110_bag0.get(20002, 0) + DAILY_DAY1_COUNT
            and da110_snap3["badge"] == da110_snap2["badge"] + DAILY_DAY1_BADGE
            and da110_list2 == [(DAILY_TYPE_TITLE, 0, 1),
                                (DAILY_TYPE_DAILY, 1, 1)]
            and da110_list2_tail
            and da110_day1_again == (DAILY_DRAW_ALREADY, None, True)
            and da110_bag2.get(20001, 0) == da110_bag1.get(20001, 0)
            and da110_bag2.get(20002, 0) == da110_bag1.get(20002, 0)
            and da110_role1 is not None and da110_role1[0] != 0
            and da110_role1[1] == 1 and da110_role1[2] == 1,
            f"day1={da110_day1} bag0="
            f"{(da110_bag0.get(20001), da110_bag0.get(20002))} bag1="
            f"{(da110_bag1.get(20001), da110_bag1.get(20002))} bag2="
            f"{(da110_bag2.get(20001), da110_bag2.get(20002))} "
            f"badge={da110_snap2['badge']}->{da110_snap3['badge']} "
            f"list2={da110_list2}/{da110_list2_tail} again={da110_day1_again} "
            f"role={da110_role1}")
        da110.close()
        server.kill()
        server.start()
        da110_reload = login(args.port, da110_acct)
        da110_reload_list, da110_reload_tail = read_daily_reward_list(da110_reload)
        da110_reload_title = daily_draw(da110_reload, DAILY_TYPE_TITLE)
        da110_reload_day = daily_draw(da110_reload, DAILY_TYPE_DAILY)
        da110_reload_snap = role_snapshot(da110_reload)
        da110_reload_bag = dict(bag_items(da110_reload))
        con = sqlite3.connect(args.db)
        da110_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "claimed title/day reward survive SIGKILL on schema v69 and both "
            "types answer 3 again",
            da110_reload_list == [(DAILY_TYPE_TITLE, 0, 1),
                                  (DAILY_TYPE_DAILY, 1, 1)]
            and da110_reload_tail
            and da110_reload_title == (DAILY_DRAW_ALREADY, None, True)
            and da110_reload_day == (DAILY_DRAW_ALREADY, None, True)
            and da110_reload_snap["badge"] == da110_snap3["badge"]
            and da110_reload_bag.get(20001, 0) == da110_bag2.get(20001, 0)
            and da110_reload_bag.get(20002, 0) == da110_bag2.get(20002, 0)
            and da110_version == SCHEMA_VERSION,
            f"list={da110_reload_list}/{da110_reload_tail} "
            f"title={da110_reload_title} day={da110_reload_day} "
            f"badge={da110_reload_snap['badge']}/{da110_snap3['badge']} "
            f"bag={(da110_reload_bag.get(20001), da110_reload_bag.get(20002))}"
            f" version={da110_version}")
        da110_reload.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET daily_reward_claimed_day=1,"
                    "daily_reward_generic_id=1 WHERE id=?", (da110_uid,))
        con.commit()
        con.close()
        server.start()
        da110_day2 = login(args.port, da110_acct)
        da110_day2_list0, da110_day2_tail0 = read_daily_reward_list(da110_day2)
        da110_day2_snap0 = role_snapshot(da110_day2)
        da110_day2_gers0 = login_summary(da110_day2, da110_acct)["gers"]
        da110_day2_bag0 = dict(bag_items(da110_day2))
        da110_day2.pushes.clear()
        da110_day2_draw = daily_draw(da110_day2, DAILY_TYPE_DAILY)
        da110_day2_frames = [f.cmd for f in da110_day2.pushes]
        da110_day2_snap1 = role_snapshot(da110_day2)
        da110_day2_gers1 = login_summary(da110_day2, da110_acct)["gers"]
        da110_day2_bag1 = dict(bag_items(da110_day2))
        da110_day2_list1, da110_day2_tail1 = read_daily_reward_list(da110_day2)
        da110_day2_again = daily_draw(da110_day2, DAILY_TYPE_DAILY)
        con = sqlite3.connect(args.db)
        da110_day2_role = con.execute(
            "SELECT daily_reward_claimed_day,daily_reward_generic_id,"
            "daily_reward_title_mask FROM role WHERE id=?",
            (da110_uid,)).fetchone()
        da110_day2_gers = con.execute(
            "SELECT COUNT(*) FROM ger WHERE role_id=? AND type_id=5130",
            (da110_uid,)).fetchone()[0]
        con.close()
        failures += not step(
            "a stale stored day rolls to day 2 (value 2), type 2 pays spirit "
            "5130 + 20012 x2 + 300 diamonds, pre-pushes 0x28ea and persists",
            da110_day2_list0 == [(DAILY_TYPE_TITLE, 0, 1),
                                 (DAILY_TYPE_DAILY, 2, 0)]
            and da110_day2_tail0
            and da110_day2_draw == (DAILY_DRAW_OK, (DAILY_TYPE_DAILY, 2, 1), True)
            and 0x28EA in da110_day2_frames
            and da110_day2_gers1 == da110_day2_gers0 + 1
            and da110_day2_snap1["gold"] == da110_day2_snap0["gold"] + 300
            and da110_day2_bag1.get(20012, 0)
            == da110_day2_bag0.get(20012, 0) + 2
            and da110_day2_list1 == [(DAILY_TYPE_TITLE, 0, 1),
                                     (DAILY_TYPE_DAILY, 2, 1)]
            and da110_day2_tail1
            and da110_day2_again == (DAILY_DRAW_ALREADY, None, True)
            and da110_day2_role is not None and da110_day2_role[0] != 1
            and da110_day2_role[1] == 2 and da110_day2_role[2] == 1
            and da110_day2_gers == 1,
            f"list0={da110_day2_list0}/{da110_day2_tail0} "
            f"draw={da110_day2_draw} frames="
            f"{[hex(c) for c in da110_day2_frames]} "
            f"gers={da110_day2_gers0}->{da110_day2_gers1} "
            f"gold={da110_day2_snap0['gold']}->{da110_day2_snap1['gold']} "
            f"bag={(da110_day2_bag0.get(20012), da110_day2_bag1.get(20012))} "
            f"list1={da110_day2_list1}/{da110_day2_tail1} "
            f"again={da110_day2_again} role={da110_day2_role} "
            f"db_gers={da110_day2_gers}")
        da110_day2.close()
        server.kill()
        server.start()
        da110_day2_reload = login(args.port, da110_acct)
        da110_day2_reload_list, da110_day2_reload_tail = read_daily_reward_list(
            da110_day2_reload)
        da110_day2_reload_again = daily_draw(
            da110_day2_reload, DAILY_TYPE_DAILY)
        da110_day2_reload_snap = role_snapshot(da110_day2_reload)
        da110_day2_reload_gers = login_summary(
            da110_day2_reload, da110_acct)["gers"]
        failures += not step(
            "day 2 claim, spirit 5130, 20012 x2 and 300 diamonds survive "
            "SIGKILL and the next draw answers 3",
            da110_day2_reload_list == [(DAILY_TYPE_TITLE, 0, 1),
                                       (DAILY_TYPE_DAILY, 2, 1)]
            and da110_day2_reload_tail
            and da110_day2_reload_again == (DAILY_DRAW_ALREADY, None, True)
            and da110_day2_reload_gers == da110_day2_gers1
            and da110_day2_reload_snap["gold"] == da110_day2_snap1["gold"],
            f"list={da110_day2_reload_list}/{da110_day2_reload_tail} "
            f"again={da110_day2_reload_again} "
            f"gers={da110_day2_reload_gers}/{da110_day2_gers1} "
            f"gold={da110_day2_reload_snap['gold']}/"
            f"{da110_day2_snap1['gold']}")
        da110_day2_reload.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET daily_reward_claimed_day=1,"
                    "daily_reward_generic_id=30 WHERE id=?", (da110_uid,))
        con.commit()
        con.close()
        server.start()
        da110_wrap30 = login(args.port, da110_acct)
        da110_wrap30_list, da110_wrap30_tail = read_daily_reward_list(da110_wrap30)
        failures += not step(
            "daily reward sequence leaves day 30 for the repeating loop at 31",
            da110_wrap30_list == [(DAILY_TYPE_TITLE, 0, 1),
                                  (DAILY_TYPE_DAILY, 31, 0)]
            and da110_wrap30_tail,
            f"list={da110_wrap30_list}/{da110_wrap30_tail}")
        da110_wrap30.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET daily_reward_claimed_day=1,"
                    "daily_reward_generic_id=90 WHERE id=?", (da110_uid,))
        con.commit()
        con.close()
        server.start()
        da110_wrap90 = login(args.port, da110_acct)
        da110_wrap90_list, da110_wrap90_tail = read_daily_reward_list(da110_wrap90)
        con = sqlite3.connect(args.db)
        da110_final_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "daily reward sequence wraps day 90 back to 31 and stays on schema "
            "v69",
            da110_wrap90_list == [(DAILY_TYPE_TITLE, 0, 1),
                                  (DAILY_TYPE_DAILY, 31, 0)]
            and da110_wrap90_tail
            and da110_final_version == SCHEMA_VERSION,
            f"list={da110_wrap90_list}/{da110_wrap90_tail} "
            f"version={da110_final_version}")
        da110_wrap90.close()

        print("phase 111: M41 Z 纯晶 cs_zequip_refine_attr/refine/"
              "confirm_attr/advance (0x29C0/0x29C2/0x29C4/0x29C5)")
        ze111_acct = account + "ze111"
        ze111 = login(args.port, ze111_acct)
        ze111_uid = role_snapshot(ze111)["uid"]
        mail_draw(ze111, mail_grant(ze111, MAIL_BOX, MAIL_TID,
                                   "ze111 crystals", Z_EQUIP_BASE_ITEM, 6))
        mail_draw(ze111, mail_grant(ze111, MAIL_BOX, MAIL_TID,
                                   "ze111 stones", Z_EQUIP_REFINE_ITEM, 60))
        ze111_attrs0 = bag_z_attrs(ze111).get(Z_EQUIP_BASE_ITEM, [])
        ze111_q0 = zequip_refine_attr(ze111, Z_EQUIP_BASE_ITEM)
        ze111_bad_target = zequip_refine_attr(ze111, 9999)
        ze111_bad_slot = zequip_refine(ze111, Z_EQUIP_BASE_ITEM, 0, 1)
        ze111_bad_count = zequip_refine(ze111, Z_EQUIP_BASE_ITEM, 1, 3)
        ze111_bad_confirm = zequip_confirm_attr(ze111, Z_EQUIP_BASE_ITEM, 1)
        ze111_bag0 = dict(bag_items(ze111))
        failures += not step(
            "Z crystal 17401 has four deterministic attrs, 0x29c2/0x29c4 "
            "reject bad item/slot/count and 0x29c5 rejects a missing pending "
            "roll without spending 20134",
            len(ze111_attrs0) == Z_EQUIP_ATTR_SLOTS
            and [row[0] for row in ze111_attrs0] == [1, 2, 3, 4]
            and all(row[1] in Z_EQUIP_ATTR_TYPES and row[2] > 0
                    for row in ze111_attrs0)
            and ze111_q0 == (Z_EQUIP_REFINE_OK,
                             (Z_EQUIP_BASE_ITEM, [], 0), True)
            and ze111_bad_target == (Z_EQUIP_REFINE_INVALID, None, True)
            and ze111_bad_slot == (Z_EQUIP_REFINE_BAD_SLOT, None, True)
            and ze111_bad_count == (Z_EQUIP_REFINE_BAD_SLOT, None, True)
            and ze111_bad_confirm == (Z_EQUIP_CONFIRM_INVALID, True)
            and ze111_bag0.get(Z_EQUIP_BASE_ITEM) == 6
            and ze111_bag0.get(Z_EQUIP_REFINE_ITEM) == 60,
            f"attrs0={ze111_attrs0} query0={ze111_q0} bad=("
            f"{ze111_bad_target},{ze111_bad_slot},{ze111_bad_count},"
            f"{ze111_bad_confirm}) bag="
            f"{(ze111_bag0.get(Z_EQUIP_BASE_ITEM), ze111_bag0.get(Z_EQUIP_REFINE_ITEM))}")

        ze111.pushes.clear()
        ze111_ref1 = zequip_refine(ze111, Z_EQUIP_BASE_ITEM, 1, 1)
        ze111_ref1_frames = [f.cmd for f in ze111.pushes]
        ze111_bag1 = dict(bag_items(ze111))
        ze111_pending1 = zequip_refine_attr(ze111, Z_EQUIP_BASE_ITEM)
        ze111_confirm1 = zequip_confirm_attr(ze111, Z_EQUIP_BASE_ITEM, 1)
        ze111_attrs1 = bag_z_attrs(ze111).get(Z_EQUIP_BASE_ITEM, [])
        ze111_q1 = zequip_refine_attr(ze111, Z_EQUIP_BASE_ITEM)
        ze111_cand1 = ze111_ref1[1][1][0] if ze111_ref1[1] is not None else None
        failures += not step(
            "cs_zequip_refine count 1 costs 5 x 20134, 0x29c2 replays the "
            "candidate and confirm choice 1 writes slot 1 (pre-push 0x2984)",
            ze111_ref1[0] == Z_EQUIP_REFINE_OK and ze111_ref1[2]
            and ze111_ref1[1] is not None
            and ze111_ref1[1][0] == Z_EQUIP_BASE_ITEM
            and len(ze111_ref1[1][1]) == 1 and ze111_ref1[1][2] == 1
            and ze111_ref1[1][1][0][0] == 1
            and ze111_ref1[1][1][0][1] in Z_EQUIP_ATTR_TYPES
            and ze111_ref1[1][1][0][2] > 0
            and 0x2976 in ze111_ref1_frames
            and ze111_bag1.get(Z_EQUIP_REFINE_ITEM) == 55
            and ze111_pending1 == ze111_ref1
            and ze111_confirm1 == (Z_EQUIP_CONFIRM_OK, True)
            and ze111_cand1 is not None and len(ze111_attrs1) == 4
            and ze111_attrs1[0] == (1, ze111_cand1[1], ze111_cand1[2])
            and ze111_attrs1[1:] == ze111_attrs0[1:]
            and ze111_q1 == (Z_EQUIP_REFINE_OK,
                             (Z_EQUIP_BASE_ITEM, [], 0), True),
            f"ref1={ze111_ref1} frames={[hex(c) for c in ze111_ref1_frames]} "
            f"stones={ze111_bag1.get(Z_EQUIP_REFINE_ITEM)} "
            f"pending={ze111_pending1} confirm1={ze111_confirm1} "
            f"attrs1={ze111_attrs1} query1={ze111_q1}")

        ze111_ref10 = zequip_refine(ze111, Z_EQUIP_BASE_ITEM, 1, 10)
        ze111_bag2 = dict(bag_items(ze111))
        ze111_cand10 = (ze111_ref10[1][1][9]
                        if ze111_ref10[1] is not None else None)
        failures += not step(
            "cs_zequip_refine count 10 rolls ten candidates for 50 x 20134",
            ze111_ref10[0] == Z_EQUIP_REFINE_OK and ze111_ref10[2]
            and ze111_ref10[1] is not None
            and ze111_ref10[1][0] == Z_EQUIP_BASE_ITEM
            and len(ze111_ref10[1][1]) == 10
            and [row[0] for row in ze111_ref10[1][1]] == list(range(1, 11))
            and ze111_ref10[1][2] == 1
            and ze111_bag2.get(Z_EQUIP_REFINE_ITEM) == 5,
            f"ref10={ze111_ref10} "
            f"stones={ze111_bag2.get(Z_EQUIP_REFINE_ITEM)}")
        ze111.close()
        server.kill()
        server.start()
        ze111_reload = login(args.port, ze111_acct)
        ze111_pending_reload = zequip_refine_attr(
            ze111_reload, Z_EQUIP_BASE_ITEM)
        ze111_confirm10 = zequip_confirm_attr(
            ze111_reload, Z_EQUIP_BASE_ITEM, 10)
        ze111_attrs_reload = bag_z_attrs(ze111_reload).get(
            Z_EQUIP_BASE_ITEM, [])
        ze111_q_reload = zequip_refine_attr(ze111_reload, Z_EQUIP_BASE_ITEM)
        con = sqlite3.connect(args.db)
        ze111_attr_rows = con.execute(
            "SELECT item_id,slot,attr_type,attr_value FROM item_z_attr "
            "WHERE role_id=? ORDER BY item_id,slot", (ze111_uid,)).fetchall()
        ze111_refine_rows = con.execute(
            "SELECT COUNT(*) FROM item_z_refine WHERE role_id=?",
            (ze111_uid,)).fetchone()[0]
        ze111_version1 = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "pending 10-candidate roll survives SIGKILL through item_z_refine, "
            "confirm choice 10 stores one item_z_attr row and clears pending",
            ze111_pending_reload == ze111_ref10
            and ze111_confirm10 == (Z_EQUIP_CONFIRM_OK, True)
            and ze111_cand10 is not None
            and ze111_cand10[0] == 10
            and len(ze111_attrs_reload) == 4
            and ze111_attrs_reload[0] == (1, ze111_cand10[1],
                                           ze111_cand10[2])
            and ze111_q_reload == (Z_EQUIP_REFINE_OK,
                                   (Z_EQUIP_BASE_ITEM, [], 0), True)
            and ze111_attr_rows
            == [(Z_EQUIP_BASE_ITEM, 1, ze111_cand10[1],
                 ze111_cand10[2])]
            and ze111_refine_rows == 0
            and ze111_version1 == SCHEMA_VERSION,
            f"pending={ze111_pending_reload} confirm10={ze111_confirm10} "
            f"attrs={ze111_attrs_reload} query={ze111_q_reload} "
            f"attr_rows={ze111_attr_rows} refine_rows={ze111_refine_rows} "
            f"version={ze111_version1}")
        ze111_reload.close()
        server.kill()
        server.start()
        ze111_attr = login(args.port, ze111_acct)
        ze111_attrs_survive = bag_z_attrs(ze111_attr).get(
            Z_EQUIP_BASE_ITEM, [])
        ze111_q_survive = zequip_refine_attr(ze111_attr, Z_EQUIP_BASE_ITEM)
        ze111_adv_no_gold = zequip_advance(
            ze111_attr, Z_EQUIP_BASE_ITEM,
            [Z_EQUIP_BASE_ITEM] * 5)
        ze111_bag_nogold = dict(bag_items(ze111_attr))
        failures += not step(
            "refined slot 1 survives a second SIGKILL and advance refuses "
            "missing 10,000,000 coin with status 3",
            len(ze111_attrs_survive) == 4
            and ze111_cand10 is not None
            and ze111_attrs_survive[0] == (1, ze111_cand10[1],
                                            ze111_cand10[2])
            and ze111_q_survive == (Z_EQUIP_REFINE_OK,
                                    (Z_EQUIP_BASE_ITEM, [], 0), True)
            and ze111_adv_no_gold == (Z_EQUIP_ADVANCE_NO_GOLD, True)
            and ze111_bag_nogold.get(Z_EQUIP_BASE_ITEM) == 6
            and ze111_bag_nogold.get(Z_EQUIP_AIM_ITEM, 0) == 0,
            f"attrs={ze111_attrs_survive} query={ze111_q_survive} "
            f"adv_no_gold={ze111_adv_no_gold} bag="
            f"{(ze111_bag_nogold.get(Z_EQUIP_BASE_ITEM), ze111_bag_nogold.get(Z_EQUIP_AIM_ITEM, 0))}")

        mail_draw(ze111_attr, mail_grant(
            ze111_attr, MAIL_BOX, MAIL_TID, "ze111 gold", 20007,
            Z_EQUIP_ADVANCE_GOLD))
        ze111_coin_pre = role_snapshot(ze111_attr)["coin"]
        ze111_attr.pushes.clear()
        ze111_adv_ok = zequip_advance(
            ze111_attr, Z_EQUIP_BASE_ITEM, [Z_EQUIP_BASE_ITEM] * 5)
        ze111_adv_frames = [f.cmd for f in ze111_attr.pushes]
        ze111_bag_after = dict(bag_items(ze111_attr))
        ze111_attrs_aim = bag_z_attrs(ze111_attr).get(
            Z_EQUIP_AIM_ITEM, [])
        ze111_coin_after = role_snapshot(ze111_attr)["coin"]
        con = sqlite3.connect(args.db)
        ze111_attr_rows2 = con.execute(
            "SELECT item_id,slot,attr_type,attr_value FROM item_z_attr "
            "WHERE role_id=? ORDER BY item_id,slot", (ze111_uid,)).fetchall()
        ze111_refine_rows2 = con.execute(
            "SELECT COUNT(*) FROM item_z_refine WHERE role_id=?",
            (ze111_uid,)).fetchone()[0]
        con.close()
        failures += not step(
            "cs_zequip_advance consumes 1 target + 5 copies and 10,000,000 "
            "coin for one 17501, carries the refined slot 1 override and "
            "updates item_z_attr",
            ze111_adv_ok == (Z_EQUIP_ADVANCE_OK, True)
            and 0x2984 in ze111_adv_frames
            and ze111_bag_after.get(Z_EQUIP_BASE_ITEM, 0) == 0
            and ze111_bag_after.get(Z_EQUIP_AIM_ITEM) == 1
            and ze111_coin_after == ze111_coin_pre - Z_EQUIP_ADVANCE_GOLD
            and ze111_cand10 is not None
            and len(ze111_attrs_aim) == 4
            and ze111_attrs_aim[0] == (1, ze111_cand10[1],
                                        ze111_cand10[2])
            and all(row[1] in Z_EQUIP_ATTR_TYPES and row[2] > 0
                    for row in ze111_attrs_aim)
            and ze111_attr_rows2
            == [(Z_EQUIP_AIM_ITEM, 1, ze111_cand10[1],
                 ze111_cand10[2])]
            and ze111_refine_rows2 == 0,
            f"adv={ze111_adv_ok} frames="
            f"{[hex(c) for c in ze111_adv_frames]} bag="
            f"{(ze111_bag_after.get(Z_EQUIP_BASE_ITEM, 0), ze111_bag_after.get(Z_EQUIP_AIM_ITEM, 0))} "
            f"coin={ze111_coin_pre}->{ze111_coin_after} "
            f"attrs={ze111_attrs_aim} rows={ze111_attr_rows2} "
            f"refine_rows={ze111_refine_rows2}")
        ze111_attr.close()
        server.kill()
        server.start()
        ze111_final = login(args.port, ze111_acct)
        ze111_final_bag = dict(bag_items(ze111_final))
        ze111_final_attrs = bag_z_attrs(ze111_final).get(
            Z_EQUIP_AIM_ITEM, [])
        ze111_final_query = zequip_refine_attr(ze111_final, Z_EQUIP_AIM_ITEM)
        ze111_final_snap = role_snapshot(ze111_final)
        ze111_final_bad = zequip_advance(
            ze111_final, Z_EQUIP_BASE_ITEM, [Z_EQUIP_BASE_ITEM] * 5)
        con = sqlite3.connect(args.db)
        ze111_final_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "advanced 17501 and its refined attr survive SIGKILL on schema "
            "v70 while replaying advance on the consumed 17401 answers 1",
            ze111_final_bag.get(Z_EQUIP_BASE_ITEM, 0) == 0
            and ze111_final_bag.get(Z_EQUIP_AIM_ITEM) == 1
            and ze111_cand10 is not None
            and ze111_final_attrs[0] == (1, ze111_cand10[1],
                                          ze111_cand10[2])
            and ze111_final_query == (Z_EQUIP_REFINE_OK,
                                      (Z_EQUIP_AIM_ITEM, [], 0), True)
            and ze111_final_snap["coin"] == ze111_coin_after
            and ze111_final_bad == (Z_EQUIP_ADVANCE_INVALID, True)
            and ze111_final_version == SCHEMA_VERSION,
            f"bag={(ze111_final_bag.get(Z_EQUIP_BASE_ITEM, 0), ze111_final_bag.get(Z_EQUIP_AIM_ITEM, 0))} "
            f"attrs={ze111_final_attrs} query={ze111_final_query} "
            f"coin={ze111_final_snap['coin']}/{ze111_coin_after} "
            f"bad={ze111_final_bad} version={ze111_final_version}")
        ze111_final.close()

        print("phase 112: M41 阵型装备洗炼 cs_formationequip_refine_attr/"
              "cs_formationequip_refine/cs_formationequip_confirm_attr "
              "(0x46B7/0x46B9/0x46BA, schema v71)")
        fe112_acct = account + "fe112"
        fe112 = login(args.port, fe112_acct)
        fe112_uid = role_snapshot(fe112)["uid"]
        mail_draw(fe112, mail_grant(fe112, MAIL_BOX, MAIL_TID,
                                   "fe112 gem", FORMATION_EQUIP_ITEM_A, 1))
        mail_draw(fe112, mail_grant(fe112, MAIL_BOX, MAIL_TID,
                                   "fe112 stones", FORMATION_EQUIP_REFINE_ITEM,
                                   60))
        fe112_attrs0 = bag_z_attrs(fe112).get(FORMATION_EQUIP_ITEM_A, [])
        fe112_query0 = formationequip_refine_attr(
            fe112, FORMATION_EQUIP_ITEM_A)
        fe112_bad_target = formationequip_refine_attr(fe112, 9999)
        fe112_bad_slot = formationequip_refine(
            fe112, FORMATION_EQUIP_ITEM_A, 0, 1)
        fe112_bad_count = formationequip_refine(
            fe112, FORMATION_EQUIP_ITEM_A, 1, 3)
        fe112_bad_confirm = formationequip_confirm_attr(
            fe112, FORMATION_EQUIP_ITEM_A, 1)
        fe112_bag0 = dict(bag_items(fe112))
        failures += not step(
            "formation gem 14201 has two deterministic pool attrs and "
            "0x46b7/0x46b9/0x46ba reject bad item/slot/count/pending without "
            "spending 20325",
            len(fe112_attrs0) == FORMATION_EQUIP_ATTR_SLOTS
            and [row[0] for row in fe112_attrs0] == [1, 2]
            and fe112_attrs0[0][1] in FORMATION_EQUIP_SLOT1_TYPES
            and fe112_attrs0[1][1] in FORMATION_EQUIP_SLOT2_TYPES
            and all(row[2] > 0 for row in fe112_attrs0)
            and fe112_query0 == (FORMATION_EQUIP_OK,
                                 (FORMATION_EQUIP_ITEM_A, [], 0), True)
            and fe112_bad_target == (FORMATION_EQUIP_INVALID, None, True)
            and fe112_bad_slot == (FORMATION_EQUIP_BAD_SLOT, None, True)
            and fe112_bad_count == (FORMATION_EQUIP_BAD_SLOT, None, True)
            and fe112_bad_confirm == (FORMATION_EQUIP_CONFIRM_INVALID, True)
            and fe112_bag0.get(FORMATION_EQUIP_ITEM_A) == 1
            and fe112_bag0.get(FORMATION_EQUIP_REFINE_ITEM) == 60,
            f"attrs0={fe112_attrs0} query0={fe112_query0} bad=("
            f"{fe112_bad_target},{fe112_bad_slot},{fe112_bad_count},"
            f"{fe112_bad_confirm}) bag="
            f"{(fe112_bag0.get(FORMATION_EQUIP_ITEM_A), fe112_bag0.get(FORMATION_EQUIP_REFINE_ITEM))}")

        fe112_ref1 = formationequip_refine(
            fe112, FORMATION_EQUIP_ITEM_A, 2, 1)
        fe112_bag1 = dict(bag_items(fe112))
        fe112_pending1 = formationequip_refine_attr(
            fe112, FORMATION_EQUIP_ITEM_A)
        fe112_conflict1 = formationequip_refine(
            fe112, FORMATION_EQUIP_ITEM_A, 1, 1)
        fe112_confirm1 = formationequip_confirm_attr(
            fe112, FORMATION_EQUIP_ITEM_A, 1)
        fe112_attrs1 = bag_z_attrs(fe112).get(FORMATION_EQUIP_ITEM_A, [])
        fe112_q1 = formationequip_refine_attr(fe112, FORMATION_EQUIP_ITEM_A)
        fe112_cand1 = (fe112_ref1[1][1][0]
                       if fe112_ref1[1] is not None else None)
        failures += not step(
            "cs_formationequip_refine count 1 costs 5 x 20325, conflicts with "
            "a pending roll and confirm choice 1 writes slot 2",
            fe112_ref1[0] == FORMATION_EQUIP_OK and fe112_ref1[2]
            and fe112_ref1[1] is not None
            and fe112_ref1[1][0] == FORMATION_EQUIP_ITEM_A
            and len(fe112_ref1[1][1]) == 1 and fe112_ref1[1][2] == 2
            and fe112_ref1[1][1][0][0] == 1
            and fe112_ref1[1][1][0][1] in FORMATION_EQUIP_SLOT2_TYPES
            and fe112_ref1[1][1][0][2] > 0
            and fe112_bag1.get(FORMATION_EQUIP_REFINE_ITEM) == 55
            and fe112_pending1 == fe112_ref1
            and fe112_conflict1 == (FORMATION_EQUIP_BAD_SLOT, None, True)
            and fe112_confirm1 == (FORMATION_EQUIP_CONFIRM_OK, True)
            and fe112_cand1 is not None
            and len(fe112_attrs1) == FORMATION_EQUIP_ATTR_SLOTS
            and fe112_attrs1[0] == fe112_attrs0[0]
            and fe112_attrs1[1] == (2, fe112_cand1[1], fe112_cand1[2])
            and fe112_q1 == (FORMATION_EQUIP_OK,
                             (FORMATION_EQUIP_ITEM_A, [], 0), True),
            f"ref1={fe112_ref1} stones="
            f"{fe112_bag1.get(FORMATION_EQUIP_REFINE_ITEM)} "
            f"pending1={fe112_pending1} conflict={fe112_conflict1} "
            f"confirm1={fe112_confirm1} attrs1={fe112_attrs1} query1={fe112_q1}")

        fe112_ref10 = formationequip_refine(
            fe112, FORMATION_EQUIP_ITEM_A, 2, 10)
        fe112_bag2 = dict(bag_items(fe112))
        fe112_cand10 = (fe112_ref10[1][1][9]
                        if fe112_ref10[1] is not None else None)
        failures += not step(
            "cs_formationequip_refine count 10 rolls ten candidates for "
            "50 x 20325",
            fe112_ref10[0] == FORMATION_EQUIP_OK and fe112_ref10[2]
            and fe112_ref10[1] is not None
            and fe112_ref10[1][0] == FORMATION_EQUIP_ITEM_A
            and len(fe112_ref10[1][1]) == 10
            and [row[0] for row in fe112_ref10[1][1]] == list(range(1, 11))
            and all(row[1] in FORMATION_EQUIP_SLOT2_TYPES and row[2] > 0
                    for row in fe112_ref10[1][1])
            and fe112_ref10[1][2] == 2
            and fe112_bag2.get(FORMATION_EQUIP_REFINE_ITEM) == 5,
            f"ref10={fe112_ref10} "
            f"stones={fe112_bag2.get(FORMATION_EQUIP_REFINE_ITEM)}")
        fe112.close()
        server.kill()
        server.start()
        fe112_reload = login(args.port, fe112_acct)
        fe112_pending_reload = formationequip_refine_attr(
            fe112_reload, FORMATION_EQUIP_ITEM_A)
        fe112_confirm10 = formationequip_confirm_attr(
            fe112_reload, FORMATION_EQUIP_ITEM_A, 10)
        fe112_attrs_reload = bag_z_attrs(fe112_reload).get(
            FORMATION_EQUIP_ITEM_A, [])
        fe112_q_reload = formationequip_refine_attr(
            fe112_reload, FORMATION_EQUIP_ITEM_A)
        con = sqlite3.connect(args.db)
        fe112_attr_rows = con.execute(
            "SELECT item_id,slot,attr_type,attr_value "
            "FROM item_formation_attr WHERE role_id=? "
            "ORDER BY item_id,slot", (fe112_uid,)).fetchall()
        fe112_refine_rows = con.execute(
            "SELECT COUNT(*) FROM item_formation_refine WHERE role_id=?",
            (fe112_uid,)).fetchone()[0]
        fe112_version1 = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "pending 10-candidate formation roll survives SIGKILL through "
            "item_formation_refine, confirm choice 10 stores one "
            "item_formation_attr row and clears pending on v71",
            fe112_pending_reload == fe112_ref10
            and fe112_confirm10 == (FORMATION_EQUIP_CONFIRM_OK, True)
            and fe112_cand10 is not None and fe112_cand10[0] == 10
            and len(fe112_attrs_reload) == FORMATION_EQUIP_ATTR_SLOTS
            and fe112_attrs_reload[1] == (2, fe112_cand10[1],
                                          fe112_cand10[2])
            and fe112_q_reload == (FORMATION_EQUIP_OK,
                                   (FORMATION_EQUIP_ITEM_A, [], 0), True)
            and fe112_attr_rows == [(FORMATION_EQUIP_ITEM_A, 2,
                                     fe112_cand10[1], fe112_cand10[2])]
            and fe112_refine_rows == 0
            and fe112_version1 == SCHEMA_VERSION,
            f"pending={fe112_pending_reload} confirm10={fe112_confirm10} "
            f"attrs={fe112_attrs_reload} query={fe112_q_reload} "
            f"rows={fe112_attr_rows} refine_rows={fe112_refine_rows} "
            f"version={fe112_version1}")
        fe112_reload.close()
        server.kill()
        server.start()
        fe112_final = login(args.port, fe112_acct)
        fe112_attrs_survive = bag_z_attrs(fe112_final).get(
            FORMATION_EQUIP_ITEM_A, [])
        fe112_q_survive = formationequip_refine_attr(
            fe112_final, FORMATION_EQUIP_ITEM_A)
        fe112_short = formationequip_refine(
            fe112_final, FORMATION_EQUIP_ITEM_A, 2, 10)
        con = sqlite3.connect(args.db)
        fe112_final_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "refined slot 2 survives a second SIGKILL on schema v71 and a "
            "short 20325 stack answers refine status 4",
            len(fe112_attrs_survive) == FORMATION_EQUIP_ATTR_SLOTS
            and fe112_cand10 is not None
            and fe112_attrs_survive[1] == (2, fe112_cand10[1],
                                           fe112_cand10[2])
            and fe112_q_survive == (FORMATION_EQUIP_OK,
                                    (FORMATION_EQUIP_ITEM_A, [], 0), True)
            and fe112_short == (FORMATION_EQUIP_NO_MATERIAL, None, True)
            and fe112_final_version == SCHEMA_VERSION,
            f"attrs={fe112_attrs_survive} query={fe112_q_survive} "
            f"short={fe112_short} version={fe112_final_version}")
        fe112_final.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE item_formation_attr")
        con.execute("DROP TABLE item_formation_refine")
        con.execute("PRAGMA user_version=70")
        con.commit()
        con.close()
        server.start()
        fe112_migrate = login(args.port, fe112_acct)
        con = sqlite3.connect(args.db)
        fe112_mig_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        fe112_mig_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' AND "
            "name IN ('item_formation_attr','item_formation_refine') "
            "ORDER BY name").fetchall()]
        con.close()
        failures += not step(
            "a v70 database migrates to schema v71 and creates "
            "item_formation_attr plus item_formation_refine",
            fe112_mig_version == SCHEMA_VERSION
            and fe112_mig_tables == ["item_formation_attr",
                                     "item_formation_refine"],
            f"version={fe112_mig_version} tables={fe112_mig_tables}")
        fe112_migrate.close()

        print("phase 113: M41 Alpha 精灵 bagList/attr/up_fight/down_fight "
              "(0x48A9/0x48AD/0x48B1/0x48B3, schema v71)")
        ag113_acct = account + "ag113"
        ag113 = login(args.port, ag113_acct)
        ag113_uid = role_snapshot(ag113)["uid"]
        ag113_records0 = ger_records(ag113)
        ag113_starter = ag113_records0[0]["ger_id"] if ag113_records0 else 0
        ag113_bag0, ag113_bag0_done = alpha_ger_bag_list(ag113)
        ag113_draw = mail_draw(ag113, mail_grant(
            ag113, MAIL_BOX, MAIL_TID, "ag113 alpha ger", 0, 0,
            ALPHA_GER_TYPE, 1))
        ag113_records = ger_records(ag113)
        ag113_alpha = next(
            (g for g in ag113_records if g["type_id"] == ALPHA_GER_TYPE), None)
        ag113_ger_uid = ag113_alpha["ger_id"] if ag113_alpha else 0
        ag113_bag, ag113_bag_done = alpha_ger_bag_list(ag113)
        ag113_attr = alpha_ger_attr(ag113, ag113_ger_uid, 1)
        ag113_rows0, ag113_rows0_done = ger_pos_entries(ag113)
        ag113_bad_up = alpha_ger_up_fight(ag113, 9999, 2, 1)
        ag113_non_alpha = alpha_ger_up_fight(
            ag113, ag113_starter, 2, 1)
        ag113_locked = alpha_ger_up_fight(ag113, ag113_ger_uid, 3, 1)
        ag113_mode2 = alpha_ger_up_fight(ag113, ag113_ger_uid, 2, 2)
        ag113_down_idle = alpha_ger_down_fight(
            ag113, ag113_ger_uid, 1)
        ag113_attr_rows = (
            [(ALPHA_GER_ATTR_ATTACK, ag113_alpha["attack"]),
             (ALPHA_GER_ATTR_HP, ag113_alpha["hp"])]
            if ag113_alpha else [])
        con = sqlite3.connect(args.db)
        ag113_db0 = con.execute(
            "SELECT pos,ger_id FROM role_formation WHERE role_id=? "
            "AND ger_id<>0 ORDER BY pos", (ag113_uid,)).fetchall()
        con.close()
        failures += not step(
            "alpha 38010 bagList emits copyAlphaData rows and 101/102 attrs "
            "while normal starter is filtered, and bad up/down requests are "
            "refused without changing formation",
            ag113_draw == 1 and ag113_bag0 == [] and ag113_bag0_done
            and ag113_alpha is not None and ag113_alpha["star"] == 8
            and ag113_ger_uid != 0 and ag113_bag_done
            and len(ag113_bag) == 1
            and ag113_bag[0]["ger_id"] == ag113_ger_uid
            and ag113_bag[0]["type_id"] == ALPHA_GER_TYPE
            and ag113_bag[0]["quality"] == 8
            and ag113_bag[0]["online_attrs"] == ag113_attr_rows
            and ag113_bag[0]["fight_power"]
            == ag113_alpha["attack"] * 2 + ag113_alpha["hp"]
            and ag113_attr == (ag113_ger_uid, 1, ag113_attr_rows, True)
            and ag113_bad_up == (1, 9999, 2, 1, True)
            and ag113_non_alpha == (1, ag113_starter, 2, 1, True)
            and ag113_locked == (2, ag113_ger_uid, 3, 1, True)
            and ag113_mode2 == (1, ag113_ger_uid, 2, 2, True)
            and ag113_down_idle == (2, ag113_ger_uid, 1, True)
            and ag113_rows0_done
            and [(r["uid"], r["pos"]) for r in ag113_rows0]
            == [(ag113_starter, 1)]
            and ag113_db0 == [(1, ag113_starter)],
            f"draw={ag113_draw} bag0={ag113_bag0} alpha={ag113_alpha} "
            f"bag={ag113_bag} attr={ag113_attr}/{ag113_attr_rows} "
            f"reject=({ag113_bad_up},{ag113_non_alpha},{ag113_locked},"
            f"{ag113_mode2},{ag113_down_idle}) rows0={ag113_rows0} "
            f"db0={ag113_db0}")

        ag113_up2 = alpha_ger_up_fight(ag113, ag113_ger_uid, 2, 1)
        ag113_rows1, ag113_rows1_done = ger_pos_entries(ag113)
        con = sqlite3.connect(args.db)
        ag113_db1 = con.execute(
            "SELECT pos,ger_id FROM role_formation WHERE role_id=? "
            "AND ger_id<>0 ORDER BY pos", (ag113_uid,)).fetchall()
        con.close()
        failures += not step(
            "cs_alphaGer_up_fight 0x48B1 fields 38010 at slot 2 and persists "
            "both slot 1 starter and slot 2 alpha in role_formation",
            ag113_up2 == (0, ag113_ger_uid, 2, 1, True)
            and ag113_rows1_done
            and {r["uid"]: r["pos"] for r in ag113_rows1}
            == {ag113_starter: 1, ag113_ger_uid: 2}
            and ag113_db1 == [(1, ag113_starter), (2, ag113_ger_uid)],
            f"up2={ag113_up2} rows1={ag113_rows1} db1={ag113_db1}")
        ag113.close()
        server.kill()
        server.start()
        ag113_reload = login(args.port, ag113_acct)
        ag113_bag_reload, ag113_bag_reload_done = alpha_ger_bag_list(
            ag113_reload)
        ag113_attr_reload = alpha_ger_attr(
            ag113_reload, ag113_ger_uid, 1)
        ag113_rows_reload, ag113_rows_reload_done = ger_pos_entries(
            ag113_reload)
        ag113_move1 = alpha_ger_up_fight(
            ag113_reload, ag113_ger_uid, 1, 1)
        ag113_rows2, ag113_rows2_done = ger_pos_entries(ag113_reload)
        con = sqlite3.connect(args.db)
        ag113_db2 = con.execute(
            "SELECT pos,ger_id FROM role_formation WHERE role_id=? "
            "AND ger_id<>0 ORDER BY pos", (ag113_uid,)).fetchall()
        con.close()
        failures += not step(
            "after SIGKILL the same 38010 uid/attrs/ slot 2 survive, and "
            "alpha up_fight at slot 1 replaces the starter and moves the row",
            ag113_bag_reload_done and len(ag113_bag_reload) == 1
            and ag113_bag_reload[0]["ger_id"] == ag113_ger_uid
            and ag113_bag_reload[0]["online_attrs"] == ag113_attr_rows
            and ag113_attr_reload
            == (ag113_ger_uid, 1, ag113_attr_rows, True)
            and ag113_rows_reload_done
            and [(r["uid"], r["pos"]) for r in ag113_rows_reload]
            == [(ag113_starter, 1), (ag113_ger_uid, 2)]
            and ag113_move1 == (0, ag113_ger_uid, 1, 1, True)
            and ag113_rows2_done
            and [(r["uid"], r["pos"]) for r in ag113_rows2]
            == [(ag113_ger_uid, 1)]
            and ag113_db2 == [(1, ag113_ger_uid)],
            f"bag={ag113_bag_reload} attr={ag113_attr_reload} "
            f"rows={ag113_rows_reload} move1={ag113_move1} rows2={ag113_rows2} "
            f"db2={ag113_db2}")
        ag113_reload.close()
        server.kill()
        server.start()
        ag113_down_login = login(args.port, ag113_acct)
        ag113_down = alpha_ger_down_fight(
            ag113_down_login, ag113_ger_uid, 1)
        ag113_rows3, ag113_rows3_done = ger_pos_entries(ag113_down_login)
        ag113_down_again = alpha_ger_down_fight(
            ag113_down_login, ag113_ger_uid, 1)
        con = sqlite3.connect(args.db)
        ag113_db3 = con.execute(
            "SELECT pos,ger_id FROM role_formation WHERE role_id=? "
            "AND ger_id<>0 ORDER BY pos", (ag113_uid,)).fetchall()
        con.close()
        failures += not step(
            "after another SIGKILL cs_alphaGer_down_fight 0x48B3 clears slot "
            "1, deletes the formation row and refuses a second unload with 2",
            ag113_down == (0, ag113_ger_uid, 1, True)
            and ag113_rows3_done and ag113_rows3 == []
            and ag113_down_again == (2, ag113_ger_uid, 1, True)
            and ag113_db3 == [],
            f"down={ag113_down} rows3={ag113_rows3} again={ag113_down_again} "
            f"db3={ag113_db3}")
        ag113_down_login.close()
        server.kill()
        server.start()
        ag113_final = login(args.port, ag113_acct)
        ag113_final_bag, ag113_final_bag_done = alpha_ger_bag_list(ag113_final)
        ag113_final_attr = alpha_ger_attr(
            ag113_final, ag113_ger_uid, 1)
        ag113_final_down = alpha_ger_down_fight(
            ag113_final, ag113_ger_uid, 1)
        con = sqlite3.connect(args.db)
        ag113_final_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "final SIGKILL keeps 38010 bagList/attr intact, unload remains "
            "refused with 2 and schema stays v71",
            ag113_final_bag_done and len(ag113_final_bag) == 1
            and ag113_final_bag[0]["ger_id"] == ag113_ger_uid
            and ag113_final_bag[0]["online_attrs"] == ag113_attr_rows
            and ag113_final_attr
            == (ag113_ger_uid, 1, ag113_attr_rows, True)
            and ag113_final_down == (2, ag113_ger_uid, 1, True)
            and ag113_final_version == SCHEMA_VERSION,
            f"bag={ag113_final_bag} attr={ag113_final_attr} "
            f"down={ag113_final_down} version={ag113_final_version}")
        ag113_final.close()

        print("phase 114: M41 Alpha 巨化经验 (0x48C7/0x48C8/0x48B0, schema v72)")
        ax114_acct = account + "agx114"
        ax114 = login(args.port, ax114_acct)
        ax114_uid_role = role_snapshot(ax114)["uid"]
        ax114_records0 = ger_records(ax114)
        ax114_starter = (ax114_records0[0]["ger_id"]
                         if ax114_records0 else 0)
        ax114_draw = mail_draw(ax114, mail_grant(
            ax114, MAIL_BOX, MAIL_TID, "ax114 alpha", 0, 0,
            ALPHA_GER_TYPE, 1))
        ax114_alpha = next(
            (g for g in ger_records(ax114)
             if g["type_id"] == ALPHA_GER_TYPE), None)
        ax114_ger_uid = ax114_alpha["ger_id"] if ax114_alpha else 0
        ax114_m1 = mail_draw(ax114, mail_grant(
            ax114, MAIL_BOX, MAIL_TID, "ax114 low material",
            ALPHA_GER_ENORMOUS_MATERIAL_500, 3))
        ax114_bag0 = dict(bag_items(ax114))
        ax114_unknown = alpha_ger_up_enormous_exp(
            ax114, 9999, ALPHA_GER_ENORMOUS_MATERIAL_500, 1)
        ax114_non_alpha = alpha_ger_up_enormous_exp(
            ax114, ax114_starter, ALPHA_GER_ENORMOUS_MATERIAL_500, 1)
        ax114_nocfg = alpha_ger_up_enormous_exp(
            ax114, ax114_ger_uid, 9999, 1)
        ax114_wrong = alpha_ger_up_enormous_exp(
            ax114, ax114_ger_uid, ALPHA_GER_ENORMOUS_WRONG_MATERIAL, 1)
        ax114_short = alpha_ger_up_enormous_exp(
            ax114, ax114_ger_uid, ALPHA_GER_ENORMOUS_MATERIAL_500, 99)
        ax114_zero = alpha_ger_up_enormous_exp(
            ax114, ax114_ger_uid, ALPHA_GER_ENORMOUS_MATERIAL_500, 0)
        ax114_bag_rej = dict(bag_items(ax114))
        con = sqlite3.connect(args.db)
        ax114_db0 = con.execute(
            "SELECT enormous_exp,enormous_level,enormous_skin FROM ger "
            "WHERE id=?", (ax114_ger_uid,)).fetchone()
        ax114_item0 = con.execute(
            "SELECT count FROM item WHERE role_id=? AND item_id=?",
            (ax114_uid_role, ALPHA_GER_ENORMOUS_MATERIAL_500)).fetchone()
        con.close()
        ax114_s1 = alpha_ger_up_enormous_exp(
            ax114, ax114_ger_uid, ALPHA_GER_ENORMOUS_MATERIAL_500, 2)
        ax114_s1_frames = [f.cmd for f in ax114.pushes]
        ax114_bag1 = dict(bag_items(ax114))
        ax114_bag_list1, ax114_bag_list1_done = alpha_ger_bag_list(ax114)
        ax114_row1 = ax114_bag_list1[0] if ax114_bag_list1 else {}
        con = sqlite3.connect(args.db)
        ax114_db1 = con.execute(
            "SELECT enormous_exp,enormous_level,enormous_skin FROM ger "
            "WHERE id=?", (ax114_ger_uid,)).fetchone()
        ax114_item1 = con.execute(
            "SELECT count FROM item WHERE role_id=? AND item_id=?",
            (ax114_uid_role, ALPHA_GER_ENORMOUS_MATERIAL_500)).fetchone()
        ax114_version1 = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        ax114_upd1 = ax114_s1[2] or {}
        failures += not step(
            "cs_alphaGer_up_enormous_exp 0x48C7 refuses 1/1/2/4/5/5 without "
            "state change, then 2x33115 yields exp 1000/level 2 in the 0x48B0 "
            "push, bag and schema v72 ger columns",
            ax114_draw == 1 and ax114_alpha is not None and ax114_m1 == 1
            and ax114_unknown == (9999, 1, None, True)
            and ax114_non_alpha == (ax114_starter, 1, None, True)
            and ax114_nocfg == (ax114_ger_uid, 2, None, True)
            and ax114_wrong == (ax114_ger_uid, 4, None, True)
            and ax114_short == (ax114_ger_uid, 5, None, True)
            and ax114_zero == (ax114_ger_uid, 5, None, True)
            and ax114_bag0.get(ALPHA_GER_ENORMOUS_MATERIAL_500) == 3
            and ax114_bag_rej == ax114_bag0
            and ax114_db0 == (0, 0, 0)
            and ax114_item0 == (3,)
            and ax114_s1[0] == ax114_ger_uid and ax114_s1[1] == 0
            and ax114_s1[3] and ax114_upd1.get("enormous_exp") == 1000
            and ax114_upd1.get("enormous_level") == 2
            and SC_ALPHA_GER_UPDATE in ax114_s1_frames
            and 0x2976 in ax114_s1_frames
            and ax114_bag1.get(ALPHA_GER_ENORMOUS_MATERIAL_500) == 1
            and ax114_bag_list1_done and len(ax114_bag_list1) == 1
            and ax114_row1.get("enormous_exp") == 1000
            and ax114_row1.get("enormous_level") == 2
            and ax114_db1 == (1000, 2, 0)
            and ax114_item1 == (1,)
            and ax114_version1 == SCHEMA_VERSION,
            f"draw={ax114_draw} rej=({ax114_unknown},{ax114_non_alpha},"
            f"{ax114_nocfg},{ax114_wrong},{ax114_short},{ax114_zero}) "
            f"bag0={ax114_bag0} db0={ax114_db0}/{ax114_item0} "
            f"s1={ax114_s1} upd1={ax114_upd1} "
            f"frames={[hex(c) for c in ax114_s1_frames]} "
            f"bag1={ax114_bag1} row1={ax114_row1} db1={ax114_db1}/"
            f"{ax114_item1} version={ax114_version1}")
        ax114.close()
        server.kill()
        server.start()
        ax114_reload = login(args.port, ax114_acct)
        ax114_reload_bag, ax114_reload_bag_done = alpha_ger_bag_list(
            ax114_reload)
        ax114_reload_row = (ax114_reload_bag[0]
                            if ax114_reload_bag else {})
        ax114_reload_items = dict(bag_items(ax114_reload))
        ax114_s2 = alpha_ger_up_enormous_exp(
            ax114_reload, ax114_ger_uid, ALPHA_GER_ENORMOUS_MATERIAL_500, 1)
        ax114_s2_frames = [f.cmd for f in ax114_reload.pushes]
        ax114_bag2 = dict(bag_items(ax114_reload))
        ax114_m2 = mail_draw(ax114_reload, mail_grant(
            ax114_reload, MAIL_BOX, MAIL_TID, "ax114 high material",
            ALPHA_GER_ENORMOUS_MATERIAL_10000, 2024))
        ax114_s3 = alpha_ger_up_enormous_exp(
            ax114_reload, ax114_ger_uid,
            ALPHA_GER_ENORMOUS_MATERIAL_10000, 2024)
        ax114_bag3 = dict(bag_items(ax114_reload))
        ax114_max = alpha_ger_up_enormous_exp(
            ax114_reload, ax114_ger_uid,
            ALPHA_GER_ENORMOUS_MATERIAL_10000, 1)
        con = sqlite3.connect(args.db)
        ax114_db3 = con.execute(
            "SELECT enormous_exp,enormous_level,enormous_skin FROM ger "
            "WHERE id=?", (ax114_ger_uid,)).fetchone()
        ax114_item2 = con.execute(
            "SELECT count FROM item WHERE role_id=? AND item_id=?",
            (ax114_uid_role,
             ALPHA_GER_ENORMOUS_MATERIAL_500)).fetchone()
        ax114_item3 = con.execute(
            "SELECT count FROM item WHERE role_id=? AND item_id=?",
            (ax114_uid_role,
             ALPHA_GER_ENORMOUS_MATERIAL_10000)).fetchone()
        con.close()
        ax114_upd2 = ax114_s2[2] or {}
        failures += not step(
            "after SIGKILL exp 1000/level 2 survives, the last 33115 makes "
            "exp 1500/level 2 and deletes the item row, then 2024x33117 caps "
            "at exp 20232050/level 150 and further upgrades answer 3",
            ax114_reload_bag_done and len(ax114_reload_bag) == 1
            and ax114_reload_row.get("enormous_exp") == 1000
            and ax114_reload_row.get("enormous_level") == 2
            and ax114_reload_items.get(
                ALPHA_GER_ENORMOUS_MATERIAL_500) == 1
            and ax114_s2[0] == ax114_ger_uid and ax114_s2[1] == 0
            and ax114_s2[3] and ax114_upd2.get("enormous_exp") == 1500
            and ax114_upd2.get("enormous_level") == 2
            and SC_ALPHA_GER_UPDATE in ax114_s2_frames
            and 0x297B in ax114_s2_frames
            and ALPHA_GER_ENORMOUS_MATERIAL_500 not in ax114_bag2
            and ax114_m2 == 1
            and ax114_s3[0] == ax114_ger_uid and ax114_s3[1] == 0
            and ax114_s3[3]
            and ALPHA_GER_ENORMOUS_MATERIAL_10000 not in ax114_bag3
            and ax114_max == (ax114_ger_uid, 3, None, True)
            and ax114_db3 == (ALPHA_GER_ENORMOUS_MAX_EXP,
                              ALPHA_GER_ENORMOUS_MAX_LEVEL, 0)
            and ax114_item2 is None and ax114_item3 is None,
            f"reload_bag={ax114_reload_bag} reload_items="
            f"{ax114_reload_items} s2={ax114_s2} upd2={ax114_upd2} "
            f"frames2={[hex(c) for c in ax114_s2_frames]} bag2={ax114_bag2} "
            f"m2={ax114_m2} s3={ax114_s3} bag3={ax114_bag3} max={ax114_max} "
            f"db3={ax114_db3} items=({ax114_item2},{ax114_item3})")
        ax114_reload.close()
        server.kill()
        server.start()
        ax114_final = login(args.port, ax114_acct)
        ax114_final_bag, ax114_final_bag_done = alpha_ger_bag_list(
            ax114_final)
        ax114_final_row = (ax114_final_bag[0]
                           if ax114_final_bag else {})
        ax114_final_max = alpha_ger_up_enormous_exp(
            ax114_final, ax114_ger_uid,
            ALPHA_GER_ENORMOUS_MATERIAL_10000, 1)
        con = sqlite3.connect(args.db)
        ax114_final_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "after another SIGKILL max level 150 and exp 20232050 survive "
            "with schema v72 and any replay still answers status 3",
            ax114_final_bag_done and len(ax114_final_bag) == 1
            and ax114_final_row.get("enormous_exp")
            == ALPHA_GER_ENORMOUS_MAX_EXP
            and ax114_final_row.get("enormous_level")
            == ALPHA_GER_ENORMOUS_MAX_LEVEL
            and ax114_final_max == (ax114_ger_uid, 3, None, True)
            and ax114_final_version == SCHEMA_VERSION,
            f"bag={ax114_final_bag} max={ax114_final_max} "
            f"version={ax114_final_version}")
        ax114_final.close()
        server.kill()
        con = sqlite3.connect(args.db)
        cols = [row[1] for row in con.execute("PRAGMA table_info(ger)")]
        legacy = [c for c in cols if c not in (
            "enormous_exp", "enormous_level", "enormous_skin")]
        col_sql = ", ".join(legacy)
        con.execute("ALTER TABLE ger RENAME TO ger_v72_old")
        con.execute(
            "CREATE TABLE ger("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "role_id INTEGER NOT NULL REFERENCES role(id),"
            "type_id INTEGER NOT NULL,"
            "star INTEGER NOT NULL DEFAULT 0,"
            "level INTEGER NOT NULL DEFAULT 1,"
            "exp INTEGER NOT NULL DEFAULT 0,"
            "intelligence_lv INTEGER NOT NULL DEFAULT 1,"
            "intelligence_exp INTEGER NOT NULL DEFAULT 0,"
            "awake_skills TEXT NOT NULL DEFAULT '',"
            "awake_resets TEXT NOT NULL DEFAULT '')")
        con.execute(
            f"INSERT INTO ger({col_sql}) SELECT {col_sql} FROM ger_v72_old")
        con.execute("DROP TABLE ger_v72_old")
        con.execute("CREATE INDEX IF NOT EXISTS idx_ger_role ON ger(role_id)")
        con.execute("PRAGMA user_version=71")
        con.commit()
        con.close()
        server.start()
        ax114_mig = login(args.port, ax114_acct)
        ax114_mig_bag, ax114_mig_bag_done = alpha_ger_bag_list(ax114_mig)
        ax114_mig_row = ax114_mig_bag[0] if ax114_mig_bag else {}
        con = sqlite3.connect(args.db)
        ax114_mig_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        ax114_mig_cols = [row[1] for row in
                          con.execute("PRAGMA table_info(ger)")]
        con.close()
        failures += not step(
            "a v71 ger table without enormous columns migrates to schema v72 "
            "with all three columns and loads the legacy row at 0/0/0",
            ax114_mig_version == SCHEMA_VERSION
            and all(name in ax114_mig_cols for name in (
                "enormous_exp", "enormous_level", "enormous_skin"))
            and ax114_mig_bag_done and len(ax114_mig_bag) == 1
            and ax114_mig_row.get("ger_id") == ax114_ger_uid
            and ax114_mig_row.get("enormous_exp") == 0
            and ax114_mig_row.get("enormous_level") == 0
            and ax114_mig_row.get("enormous_skin") == 0,
            f"version={ax114_mig_version} cols={ax114_mig_cols} "
            f"bag={ax114_mig_bag}")
        ax114_mig.close()

        print("phase 115: M41 Alpha 神装 bagList (0x490D/0x4910, schema v72)")
        ae115_acct = account + "ae115"
        ae115_uid_role = 0
        ae115 = login(args.port, ae115_acct)
        ae115_uid_role = role_snapshot(ae115)["uid"]
        ae115_rows0, ae115_rows0_done = alpha_equip_bag_list(ae115)
        ae115_draws = [
            mail_draw(ae115, mail_grant(
                ae115, MAIL_BOX, MAIL_TID, "ae115 sword",
                ALPHA_EQUIP_SWORD, 1)),
            mail_draw(ae115, mail_grant(
                ae115, MAIL_BOX, MAIL_TID, "ae115 shield",
                ALPHA_EQUIP_SHIELD, 1)),
            mail_draw(ae115, mail_grant(
                ae115, MAIL_BOX, MAIL_TID, "ae115 chip",
                ALPHA_EQUIP_CHIP, 1)),
        ]
        ae115_rows, ae115_rows_done = alpha_equip_bag_list(ae115)
        ae115_by_id = {row["item_id"]: row for row in ae115_rows}
        ae115_sword = ae115_by_id.get(ALPHA_EQUIP_SWORD, {})
        ae115_shield = ae115_by_id.get(ALPHA_EQUIP_SHIELD, {})
        ae115_chip = ae115_by_id.get(ALPHA_EQUIP_CHIP, {})
        con = sqlite3.connect(args.db)
        ae115_db = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id IN (?,?,?) ORDER BY item_id",
            (ae115_uid_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_CHIP)).fetchall()
        con.close()
        failures += not step(
            "cs_alphaEquip_bagList 0x490D answers 0x4910 with the three "
            "Type 125/126/131 items, their item-template attributes, empty "
            "tail state and persisted item rows",
            ae115_rows0 == [] and ae115_rows0_done
            and ae115_draws == [1, 1, 1]
            and ae115_rows_done and len(ae115_rows) == 3
            and set(ae115_by_id) == {ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
                                     ALPHA_EQUIP_CHIP}
            and ae115_sword.get("item_uid") == ALPHA_EQUIP_SWORD
            and ae115_sword.get("level") == 1
            and ae115_sword.get("exp") == 0
            and ae115_sword.get("rank") == 0
            and ae115_sword.get("attrs") == ALPHA_EQUIP_SWORD_ATTRS
            and ae115_shield.get("attrs") == ALPHA_EQUIP_SHIELD_ATTRS
            and ae115_chip.get("attrs") == []
            and all(row.get("ger_id") == 0 and row.get("pos") == 0
                    and row.get("diamonds") == []
                    and row.get("alpha_rank") == 0
                    and row.get("alpha_rank_attrs") == []
                    and row.get("alpha_soul_id") == 0
                    and row.get("soul_attrs") == []
                    and row.get("mini_nature") == 0
                    and row.get("mini_level") == 0
                    and row.get("mini_exp") == 0
                    for row in (ae115_sword, ae115_shield, ae115_chip))
            and ae115_db == [(ALPHA_EQUIP_SWORD, 1),
                             (ALPHA_EQUIP_SHIELD, 1),
                             (ALPHA_EQUIP_CHIP, 1)],
            f"rows0={ae115_rows0}/{ae115_rows0_done} "
            f"draws={ae115_draws} rows={ae115_rows}/{ae115_rows_done} "
            f"db={ae115_db}")
        ae115.close()
        server.kill()
        server.start()
        ae115_reload = login(args.port, ae115_acct)
        ae115_reload_rows, ae115_reload_done = alpha_equip_bag_list(
            ae115_reload)
        ae115_reload_by_id = {row["item_id"]: row
                              for row in ae115_reload_rows}
        con = sqlite3.connect(args.db)
        ae115_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "after SIGKILL 0x4910 still returns all three Alpha equipment "
            "rows with the same attributes and schema stays v72",
            ae115_reload_done and len(ae115_reload_rows) == 3
            and ae115_reload_by_id.get(
                ALPHA_EQUIP_SWORD, {}).get("attrs")
            == ALPHA_EQUIP_SWORD_ATTRS
            and ae115_reload_by_id.get(
                ALPHA_EQUIP_SHIELD, {}).get("attrs")
            == ALPHA_EQUIP_SHIELD_ATTRS
            and ae115_reload_by_id.get(
                ALPHA_EQUIP_CHIP, {}).get("attrs") == []
            and ae115_reload_version == SCHEMA_VERSION,
            f"rows={ae115_reload_rows} version={ae115_reload_version}")
        ae115_reload.close()

        print("phase 116: M41 Alpha 神装 inlay diamond (0x4913/0x4914, schema v73)")
        ai116_acct = account + "ae116"
        ai116 = login(args.port, ai116_acct)
        ai116_role = role_snapshot(ai116)["uid"]
        ai116_rows0, ai116_rows0_done = alpha_equip_bag_list(ai116)
        ai116_draws = [
            mail_draw(ai116, mail_grant(
                ai116, MAIL_BOX, MAIL_TID, "ai116 sword",
                ALPHA_EQUIP_SWORD, 1)),
            mail_draw(ai116, mail_grant(
                ai116, MAIL_BOX, MAIL_TID, "ai116 shield",
                ALPHA_EQUIP_SHIELD, 1)),
            mail_draw(ai116, mail_grant(
                ai116, MAIL_BOX, MAIL_TID, "ai116 chip a",
                ALPHA_EQUIP_CHIP, 1)),
            mail_draw(ai116, mail_grant(
                ai116, MAIL_BOX, MAIL_TID, "ai116 chip c",
                ALPHA_EQUIP_SHIELD_CHIP, 1)),
        ]
        ai116_bad = alpha_equip_inlay_diamond(
            ai116, ALPHA_EQUIP_SHIELD, 0x2D, ALPHA_EQUIP_CHIP)
        ai116_bad_rows, ai116_bad_rows_done = alpha_equip_bag_list(ai116)
        ai116_inlay_a = alpha_equip_inlay_diamond(
            ai116, ALPHA_EQUIP_SWORD, 0x2D, ALPHA_EQUIP_CHIP)
        ai116_move = alpha_equip_inlay_diamond(
            ai116, ALPHA_EQUIP_SWORD, 0x2E, ALPHA_EQUIP_CHIP)
        ai116_inlay_c = alpha_equip_inlay_diamond(
            ai116, ALPHA_EQUIP_SHIELD, 0x2F, ALPHA_EQUIP_SHIELD_CHIP)
        ai116_rows, ai116_rows_done = alpha_equip_bag_list(ai116)
        ai116_by_id = {row["item_id"]: row for row in ai116_rows}
        con = sqlite3.connect(args.db)
        ai116_db = con.execute(
            "SELECT equip_item_id,slot,diamond_item_id FROM item_alpha_diamond "
            "WHERE role_id=? ORDER BY equip_item_id,slot",
            (ai116_role,)).fetchall()
        ai116_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' "
            "AND name='item_alpha_diamond'")]
        ai116_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "cs_alphaEquip_inlay_diamond 0x4913 stores sword/shield chips in "
            "item_alpha_diamond, refuses mismatched chip types without "
            "changing state, and reports diamonds in 0x4910",
            ai116_rows0 == [] and ai116_rows0_done
            and ai116_draws == [1, 1, 1, 1]
            and ai116_bad == (ALPHA_EQUIP_INLAY_BAD_DIAMOND,
                              ALPHA_EQUIP_SHIELD, 0x2D,
                              ALPHA_EQUIP_CHIP, 0, 0, True)
            and ai116_bad_rows_done
            and all(row.get("diamonds") == [] for row in ai116_bad_rows)
            and ai116_inlay_a == (ALPHA_EQUIP_INLAY_OK,
                                  ALPHA_EQUIP_SWORD, 0x2D,
                                  ALPHA_EQUIP_CHIP, 0, 0, True)
            and ai116_move == (ALPHA_EQUIP_INLAY_OK,
                               ALPHA_EQUIP_SWORD, 0x2E,
                               ALPHA_EQUIP_CHIP, 0,
                               ALPHA_EQUIP_SWORD, True)
            and ai116_inlay_c == (ALPHA_EQUIP_INLAY_OK,
                                  ALPHA_EQUIP_SHIELD, 0x2F,
                                  ALPHA_EQUIP_SHIELD_CHIP, 0, 0, True)
            and ai116_rows_done
            and ai116_by_id.get(ALPHA_EQUIP_SWORD, {}).get("diamonds")
            == [(0x2E, ALPHA_EQUIP_CHIP)]
            and ai116_by_id.get(ALPHA_EQUIP_SHIELD, {}).get("diamonds")
            == [(0x2F, ALPHA_EQUIP_SHIELD_CHIP)]
            and ai116_by_id.get(ALPHA_EQUIP_CHIP, {}).get("diamonds") == []
            and ai116_by_id.get(
                ALPHA_EQUIP_SHIELD_CHIP, {}).get("diamonds") == []
            and ai116_db == [(ALPHA_EQUIP_SWORD, 0x2E, ALPHA_EQUIP_CHIP),
                             (ALPHA_EQUIP_SHIELD, 0x2F,
                              ALPHA_EQUIP_SHIELD_CHIP)]
            and ai116_tables == ["item_alpha_diamond"]
            and ai116_version == SCHEMA_VERSION,
            f"rows0={ai116_rows0}/{ai116_rows0_done} draws={ai116_draws} "
            f"bad={ai116_bad} inlay=({ai116_inlay_a},{ai116_move},"
            f"{ai116_inlay_c}) rows={ai116_rows} db={ai116_db} "
            f"tables={ai116_tables} version={ai116_version}")
        ai116.close()
        server.kill()
        server.start()
        ai116_reload = login(args.port, ai116_acct)
        ai116_reload_rows, ai116_reload_done = alpha_equip_bag_list(
            ai116_reload)
        ai116_reload_by_id = {row["item_id"]: row
                              for row in ai116_reload_rows}
        con = sqlite3.connect(args.db)
        ai116_reload_db = con.execute(
            "SELECT equip_item_id,slot,diamond_item_id FROM item_alpha_diamond "
            "WHERE role_id=? ORDER BY equip_item_id,slot",
            (ai116_role,)).fetchall()
        ai116_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "after SIGKILL 0x4910 still reports both inlaid chips and the "
            "item_alpha_diamond rows survive with schema v73",
            ai116_reload_done
            and ai116_reload_by_id.get(ALPHA_EQUIP_SWORD, {}).get("diamonds")
            == [(0x2E, ALPHA_EQUIP_CHIP)]
            and ai116_reload_by_id.get(
                ALPHA_EQUIP_SHIELD, {}).get("diamonds")
            == [(0x2F, ALPHA_EQUIP_SHIELD_CHIP)]
            and ai116_reload_db == ai116_db
            and ai116_reload_version == SCHEMA_VERSION,
            f"rows={ai116_reload_rows} db={ai116_reload_db} "
            f"version={ai116_reload_version}")
        ai116_reload.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE item_alpha_diamond")
        con.execute("PRAGMA user_version=72")
        con.commit()
        con.close()
        server.start()
        ai116_mig = login(args.port, ai116_acct)
        ai116_mig_rows, ai116_mig_rows_done = alpha_equip_bag_list(ai116_mig)
        ai116_mig_by_id = {row["item_id"]: row
                           for row in ai116_mig_rows}
        con = sqlite3.connect(args.db)
        ai116_mig_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' "
            "AND name='item_alpha_diamond'")]
        ai116_mig_count = con.execute(
            "SELECT COUNT(*) FROM item_alpha_diamond").fetchone()[0]
        ai116_mig_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        ai116_mig_items = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id IN (?,?,?,?) ORDER BY item_id",
            (ai116_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_CHIP, ALPHA_EQUIP_SHIELD_CHIP)).fetchall()
        con.close()
        failures += not step(
            "a v72 database without item_alpha_diamond migrates to schema v73 "
            "with an empty diamond table while keeping item rows",
            ai116_mig_version == SCHEMA_VERSION
            and ai116_mig_tables == ["item_alpha_diamond"]
            and ai116_mig_count == 0
            and ai116_mig_items == [(ALPHA_EQUIP_SWORD, 1),
                                    (ALPHA_EQUIP_SHIELD, 1),
                                    (ALPHA_EQUIP_CHIP, 1),
                                    (ALPHA_EQUIP_SHIELD_CHIP, 1)]
            and ai116_mig_rows_done
            and len(ai116_mig_rows) == 4
            and all(row.get("diamonds") == []
                    for row in ai116_mig_by_id.values()),
            f"version={ai116_mig_version} tables={ai116_mig_tables} "
            f"count={ai116_mig_count} items={ai116_mig_items} "
            f"rows={ai116_mig_rows}")
        ai116_mig.close()

        print("phase 117: M41 Alpha 神装 up_equip (0x4915/0x4916, schema v73)")
        ae117_acct = account + "ae117"
        ae117 = login(args.port, ae117_acct)
        ae117_role = role_snapshot(ae117)["uid"]
        ae117_records0 = ger_records(ae117)
        ae117_starter = (ae117_records0[0]["ger_id"]
                         if ae117_records0 else 0)
        ae117_starter_star = (ae117_records0[0]["star"]
                              if ae117_records0 else 0)
        ae117_equips0 = item_equips(ae117)
        ae117_base_map = {row["uid"]: (row["ger_id"], row["pos"])
                          for row in ae117_equips0}
        ae117_draw_ger = mail_draw(ae117, mail_grant(
            ae117, MAIL_BOX, MAIL_TID, "ae117 alpha ger", 0, 0,
            ALPHA_GER_TYPE, 1))
        ae117_records = ger_records(ae117)
        ae117_alpha = next(
            (g for g in ae117_records if g["type_id"] == ALPHA_GER_TYPE),
            None)
        ae117_ger = ae117_alpha["ger_id"] if ae117_alpha else 0
        ae117_draws = [
            mail_draw(ae117, mail_grant(
                ae117, MAIL_BOX, MAIL_TID, "ae117 sword",
                ALPHA_EQUIP_SWORD, 1)),
            mail_draw(ae117, mail_grant(
                ae117, MAIL_BOX, MAIL_TID, "ae117 shield",
                ALPHA_EQUIP_SHIELD, 1)),
            mail_draw(ae117, mail_grant(
                ae117, MAIL_BOX, MAIL_TID, "ae117 sword2",
                ALPHA_EQUIP_SWORD_2, 1)),
            mail_draw(ae117, mail_grant(
                ae117, MAIL_BOX, MAIL_TID, "ae117 totem",
                ALPHA_EQUIP_TOTEM, 1)),
            mail_draw(ae117, mail_grant(
                ae117, MAIL_BOX, MAIL_TID, "ae117 mini",
                ALPHA_EQUIP_MINI, 1)),
            mail_draw(ae117, mail_grant(
                ae117, MAIL_BOX, MAIL_TID, "ae117 chip",
                ALPHA_EQUIP_CHIP, 1)),
        ]
        ae117_bad_ger = alpha_equip_up_equip(
            ae117, 9999, 0x27, ALPHA_EQUIP_SWORD, 1)
        ae117_bad_item = alpha_equip_up_equip(
            ae117, ae117_ger, 0x27, 9999, 1)
        ae117_bad_type = alpha_equip_up_equip(
            ae117, ae117_ger, 0x27, ALPHA_EQUIP_CHIP, 1)
        ae117_bad_slot = alpha_equip_up_equip(
            ae117, ae117_ger, 0x28, ALPHA_EQUIP_SWORD, 1)
        ae117_bad_star = alpha_equip_up_equip(
            ae117, ae117_starter, 0x27, ALPHA_EQUIP_SWORD, 1)
        ae117_mode2 = alpha_equip_up_equip(
            ae117, ae117_ger, 0x27, ALPHA_EQUIP_SWORD, 2)
        ae117_refused_equips = item_equips(ae117)
        ae117_refused_rows, ae117_refused_done = alpha_equip_bag_list(ae117)
        con = sqlite3.connect(args.db)
        ae117_refused_db = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "AND item_id IN (?,?,?,?,?,?) ORDER BY item_id",
            (ae117_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_SWORD_2, ALPHA_EQUIP_TOTEM, ALPHA_EQUIP_MINI,
             ALPHA_EQUIP_CHIP)).fetchall()
        con.close()
        failures += not step(
            "cs_alphaEquip_up_equip 0x4915 refuses unknown spirit/item, "
            "unsupported Type 131, wrong slot, non-8-star spirit and mode 2 "
            "without changing item_equip or the alpha bag",
            ae117_draw_ger == 1 and ae117_alpha is not None
            and ae117_alpha["star"] == 8 and ae117_ger != 0
            and ae117_starter_star < 8 and ae117_draws == [1, 1, 1, 1, 1, 1]
            and ae117_bad_ger == (ALPHA_EQUIP_UP_INVALID, 9999, 0x27,
                                  ALPHA_EQUIP_SWORD, 1, True)
            and ae117_bad_item == (ALPHA_EQUIP_UP_NO_ITEM, ae117_ger, 0x27,
                                   9999, 1, True)
            and ae117_bad_type == (ALPHA_EQUIP_UP_BAD_TYPE, ae117_ger, 0x27,
                                   ALPHA_EQUIP_CHIP, 1, True)
            and ae117_bad_slot == (ALPHA_EQUIP_UP_BAD_SLOT, ae117_ger, 0x28,
                                   ALPHA_EQUIP_SWORD, 1, True)
            and ae117_bad_star == (ALPHA_EQUIP_UP_BAD_SLOT, ae117_starter,
                                   0x27, ALPHA_EQUIP_SWORD, 1, True)
            and ae117_mode2 == (ALPHA_EQUIP_UP_FAILED, ae117_ger, 0x27,
                                ALPHA_EQUIP_SWORD, 2, True)
            and ae117_refused_equips == ae117_equips0
            and ae117_refused_done
            and all(row.get("ger_id") == 0 and row.get("pos") == 0
                    for row in ae117_refused_rows)
            and ae117_refused_db == [],
            f"draw=({ae117_draw_ger},{ae117_alpha},{ae117_starter_star}) "
            f"draws={ae117_draws} bad=({ae117_bad_ger},{ae117_bad_item},"
            f"{ae117_bad_type},{ae117_bad_slot},{ae117_bad_star},"
            f"{ae117_mode2}) refused_equips={ae117_refused_equips} "
            f"refused_rows={ae117_refused_rows} db={ae117_refused_db}")
        ae117_sword = alpha_equip_up_equip(
            ae117, ae117_ger, 0x27, ALPHA_EQUIP_SWORD, 1)
        ae117_shield = alpha_equip_up_equip(
            ae117, ae117_ger, 0x28, ALPHA_EQUIP_SHIELD, 1)
        ae117_totem = alpha_equip_up_equip(
            ae117, ae117_ger, 0x30, ALPHA_EQUIP_TOTEM, 1)
        ae117_totem_move = alpha_equip_up_equip(
            ae117, ae117_ger, 0x31, ALPHA_EQUIP_TOTEM, 1)
        ae117_mini = alpha_equip_up_equip(
            ae117, ae117_ger, 0x41, ALPHA_EQUIP_MINI, 1)
        ae117_replace = alpha_equip_up_equip(
            ae117, ae117_ger, 0x27, ALPHA_EQUIP_SWORD_2, 1)
        ae117_equips = item_equips(ae117)
        ae117_equip_map = {row["uid"]: (row["ger_id"], row["pos"])
                           for row in ae117_equips}
        ae117_test_ids = {ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
                          ALPHA_EQUIP_SWORD_2, ALPHA_EQUIP_TOTEM,
                          ALPHA_EQUIP_MINI}
        ae117_test_map = {
            uid: slot for uid, slot in ae117_equip_map.items()
            if uid in ae117_test_ids}
        ae117_rows, ae117_rows_done = alpha_equip_bag_list(ae117)
        ae117_by_id = {row["item_id"]: row for row in ae117_rows}
        con = sqlite3.connect(args.db)
        ae117_db = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "AND item_id IN (?,?,?,?,?,?) ORDER BY item_id",
            (ae117_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_SWORD_2, ALPHA_EQUIP_TOTEM, ALPHA_EQUIP_MINI,
             ALPHA_EQUIP_CHIP)).fetchall()
        ae117_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        ae117_expected_db = [
            (ALPHA_EQUIP_MINI, ae117_ger, 0x41),
            (ALPHA_EQUIP_TOTEM, ae117_ger, 0x31),
            (ALPHA_EQUIP_SHIELD, ae117_ger, 0x28),
            (ALPHA_EQUIP_SWORD_2, ae117_ger, 0x27),
        ]
        failures += not step(
            "cs_alphaEquip_up_equip 0x4915 stores gear 0x27/0x28, moved "
            "AncientMyth totem 0x31 and EX mini 0x41 on item_equip, replaces "
            "the old sword in slot 0x27 and reports gear in 0x4910",
            ae117_sword == (ALPHA_EQUIP_UP_OK, ae117_ger, 0x27,
                            ALPHA_EQUIP_SWORD, 1, True)
            and ae117_shield == (ALPHA_EQUIP_UP_OK, ae117_ger, 0x28,
                                 ALPHA_EQUIP_SHIELD, 1, True)
            and ae117_totem == (ALPHA_EQUIP_UP_OK, ae117_ger, 0x30,
                                ALPHA_EQUIP_TOTEM, 1, True)
            and ae117_totem_move == (ALPHA_EQUIP_UP_OK, ae117_ger, 0x31,
                                     ALPHA_EQUIP_TOTEM, 1, True)
            and ae117_mini == (ALPHA_EQUIP_UP_OK, ae117_ger, 0x41,
                               ALPHA_EQUIP_MINI, 1, True)
            and ae117_replace == (ALPHA_EQUIP_UP_OK, ae117_ger, 0x27,
                                  ALPHA_EQUIP_SWORD_2, 1, True)
            and all(ae117_equip_map.get(uid) == slot
                    for uid, slot in ae117_base_map.items())
            and ae117_test_map == {
                ALPHA_EQUIP_MINI: (ae117_ger, 0x41),
                ALPHA_EQUIP_TOTEM: (ae117_ger, 0x31),
                ALPHA_EQUIP_SHIELD: (ae117_ger, 0x28),
                ALPHA_EQUIP_SWORD_2: (ae117_ger, 0x27)}
            and ae117_rows_done
            and ae117_by_id.get(ALPHA_EQUIP_SWORD, {}).get("ger_id") == 0
            and ae117_by_id.get(ALPHA_EQUIP_SWORD_2, {}).get("ger_id")
            == ae117_ger
            and ae117_by_id.get(ALPHA_EQUIP_SWORD_2, {}).get("pos") == 0x27
            and ae117_by_id.get(ALPHA_EQUIP_SHIELD, {}).get("pos") == 0x28
            and ae117_by_id.get(ALPHA_EQUIP_CHIP, {}).get("ger_id") == 0
            and ae117_db == ae117_expected_db
            and ae117_version == SCHEMA_VERSION,
            f"ok=({ae117_sword},{ae117_shield},{ae117_totem},"
            f"{ae117_totem_move},{ae117_mini},{ae117_replace}) "
            f"equips={ae117_equips} test_map={ae117_test_map} "
            f"rows={ae117_rows} db={ae117_db} version={ae117_version}")
        ae117.close()
        server.kill()
        server.start()
        ae117_reload = login(args.port, ae117_acct)
        ae117_reload_equips = item_equips(ae117_reload)
        ae117_reload_map = {
            row["uid"]: (row["ger_id"], row["pos"])
            for row in ae117_reload_equips}
        ae117_reload_test_map = {
            uid: slot for uid, slot in ae117_reload_map.items()
            if uid in ae117_test_ids}
        ae117_reload_rows, ae117_reload_done = alpha_equip_bag_list(
            ae117_reload)
        ae117_reload_by_id = {row["item_id"]: row
                              for row in ae117_reload_rows}
        con = sqlite3.connect(args.db)
        ae117_reload_db = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "AND item_id IN (?,?,?,?,?,?) ORDER BY item_id",
            (ae117_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_SWORD_2, ALPHA_EQUIP_TOTEM, ALPHA_EQUIP_MINI,
             ALPHA_EQUIP_CHIP)).fetchall()
        ae117_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "after SIGKILL 0x296d and 0x4910 still report the four Alpha "
            "gear/totem/mini equips and item_equip rows survive with schema "
            "v73",
            ae117_reload_done
            and all(ae117_reload_map.get(uid) == slot
                    for uid, slot in ae117_base_map.items())
            and ae117_reload_test_map == ae117_test_map
            and ae117_reload_by_id.get(ALPHA_EQUIP_SWORD_2, {}).get("ger_id")
            == ae117_ger
            and ae117_reload_by_id.get(ALPHA_EQUIP_SHIELD, {}).get("pos")
            == 0x28
            and ae117_reload_db == ae117_expected_db
            and ae117_reload_version == SCHEMA_VERSION,
            f"equips={ae117_reload_equips} rows={ae117_reload_rows} "
            f"db={ae117_reload_db} version={ae117_reload_version}")
        ae117_reload.close()

        print("phase 118: M41 Alpha 神装 diamond reinforce cost "
              "(0x4917/0x491a, schema v73)")
        ae118_acct = account + "ae118"
        ae118 = login(args.port, ae118_acct)
        ae118_role = role_snapshot(ae118)["uid"]
        ae118_expected_groups = [
            (star, [(level, quality * 10 * level)
                    for level in range(1, 10)])
            for quality, star in enumerate(
                ALPHA_EQUIP_DIAMOND_QUALITY_STARS, start=1)
        ]
        ae118_cost1 = alpha_equip_diamond_reinforce_cost(ae118)
        ae118_rows0, ae118_rows0_done = alpha_equip_bag_list(ae118)
        con = sqlite3.connect(args.db)
        ae118_material_db = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id=?",
            (ae118_role,
             ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL)).fetchall()
        ae118_version1 = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "cs_alphaEquip_diamond_reinforce_cost 0x4917 answers 0x491a with "
            "material 21225, five diamond_quality star groups and levels 1..9 "
            "quality_id*10*level costs without creating items or changing "
            "schema v73",
            ae118_cost1 == (ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL,
                            ae118_expected_groups, True)
            and ae118_rows0 == [] and ae118_rows0_done
            and ae118_material_db == []
            and ae118_version1 == SCHEMA_VERSION,
            f"cost={ae118_cost1} rows={ae118_rows0}/{ae118_rows0_done} "
            f"db={ae118_material_db} version={ae118_version1}")
        ae118.close()
        server.kill()
        server.start()
        ae118_reload = login(args.port, ae118_acct)
        ae118_reload_cost = alpha_equip_diamond_reinforce_cost(ae118_reload)
        ae118_reload_rows, ae118_reload_done = alpha_equip_bag_list(
            ae118_reload)
        con = sqlite3.connect(args.db)
        ae118_reload_material_db = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id=?",
            (ae118_role,
             ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL)).fetchall()
        ae118_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "after SIGKILL 0x4917 still answers 0x491a with the same cost "
            "ladder, no material item row exists and schema stays v73",
            ae118_reload_cost == ae118_cost1
            and ae118_reload_rows == [] and ae118_reload_done
            and ae118_reload_material_db == []
            and ae118_reload_version == SCHEMA_VERSION,
            f"cost={ae118_reload_cost} rows={ae118_reload_rows}/"
            f"{ae118_reload_done} db={ae118_reload_material_db} "
            f"version={ae118_reload_version}")
        ae118_reload.close()

        print("phase 119: M41 Alpha 神装 diamond reinforce "
              "(0x491b/0x491c, schema v73)")
        ae119_acct = account + "ae119"
        ae119 = login(args.port, ae119_acct)
        ae119_role = role_snapshot(ae119)["uid"]
        ae119_rows0, ae119_rows0_done = alpha_equip_bag_list(ae119)
        ae119_draws = [
            mail_draw(ae119, mail_grant(
                ae119, MAIL_BOX, MAIL_TID, "ae119 chip",
                ALPHA_EQUIP_CHIP, 1)),
            mail_draw(ae119, mail_grant(
                ae119, MAIL_BOX, MAIL_TID, "ae119 sword",
                ALPHA_EQUIP_SWORD, 1)),
        ]
        drain_pushes(ae119)
        ae119_no_material = alpha_equip_reinforce_diamond(
            ae119, ALPHA_EQUIP_CHIP)
        drain_pushes(ae119)
        ae119_draws.append(mail_draw(ae119, mail_grant(
            ae119, MAIL_BOX, MAIL_TID, "ae119 mat100",
            ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL, 100)))
        ae119_levels1 = []
        ae119_frames1 = []
        for _ in range(4):
            drain_pushes(ae119)
            ae119_levels1.append(alpha_equip_reinforce_diamond(
                ae119, ALPHA_EQUIP_CHIP))
            ae119_frames1.append((item_counts(ae119), item_deletes(ae119)))
        drain_pushes(ae119)
        ae119_short = alpha_equip_reinforce_diamond(
            ae119, ALPHA_EQUIP_CHIP)
        drain_pushes(ae119)
        ae119_rows1, ae119_rows1_done = alpha_equip_bag_list(ae119)
        ae119_by1 = {row["item_id"]: row for row in ae119_rows1}
        con = sqlite3.connect(args.db)
        ae119_items1 = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id IN (?,?,?) ORDER BY item_id",
            (ae119_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_CHIP,
             ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL)).fetchall()
        ae119_levels_db1 = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (ae119_role,)).fetchall()
        ae119_version1 = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "cs_alphaEquip_reinforce_diamond 0x491b refuses a missing "
            "material (3), reinforces 41001 1->5 charging 10/20/30/40 of "
            "21225 (0x2976 updates then 0x297b removal), then refuses the "
            "empty stack and saves item_level 5 plus both item rows",
            ae119_rows0 == [] and ae119_rows0_done
            and ae119_draws == [1, 1, 1]
            and ae119_no_material == (
                ALPHA_EQUIP_REINFORCE_NO_MATERIAL, ALPHA_EQUIP_CHIP,
                None, [], [], True)
            and [r[0] for r in ae119_levels1] == [0, 0, 0, 0]
            and [r[2] for r in ae119_levels1] == [2, 3, 4, 5]
            and all(r[3] == [] and r[4] == [] and r[5]
                    for r in ae119_levels1)
            and ae119_frames1 == [
                ({ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL:
                  (0x2976, remaining)}, [])
                for remaining in (90, 70, 40)] + [({}, [21225])]
            and ae119_short == (
                ALPHA_EQUIP_REINFORCE_NO_MATERIAL, ALPHA_EQUIP_CHIP,
                None, [], [], True)
            and ae119_rows1_done
            and ae119_by1.get(ALPHA_EQUIP_CHIP, {}).get("level") == 5
            and ae119_by1.get(ALPHA_EQUIP_SWORD, {}).get("level") == 1
            and ae119_items1 == [
                (ALPHA_EQUIP_SWORD, 1), (ALPHA_EQUIP_CHIP, 1)]
            and ae119_levels_db1 == [(ALPHA_EQUIP_CHIP, 5)]
            and ae119_version1 == SCHEMA_VERSION,
            f"rows0={ae119_rows0}/{ae119_rows0_done} "
            f"draws={ae119_draws} no_material={ae119_no_material} "
            f"levels={ae119_levels1} frames={ae119_frames1} "
            f"short={ae119_short} rows={ae119_rows1}/{ae119_rows1_done} "
            f"items={ae119_items1} db_levels={ae119_levels_db1} "
            f"version={ae119_version1}")
        ae119.close()
        server.kill()
        server.start()
        ae119_reload = login(args.port, ae119_acct)
        ae119_reload_rows, ae119_reload_done = alpha_equip_bag_list(
            ae119_reload)
        ae119_reload_by = {row["item_id"]: row
                           for row in ae119_reload_rows}
        ae119_draws2 = [
            mail_draw(ae119_reload, mail_grant(
                ae119_reload, MAIL_BOX, MAIL_TID, "ae119 mat420",
                ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL, 420)),
            mail_draw(ae119_reload, mail_grant(
                ae119_reload, MAIL_BOX, MAIL_TID, "ae119 star3 chip",
                ALPHA_EQUIP_SWORD_CHIP, 1)),
        ]
        ae119_levels2 = []
        ae119_frames2 = []
        for _ in range(5):
            drain_pushes(ae119_reload)
            ae119_levels2.append(alpha_equip_reinforce_diamond(
                ae119_reload, ALPHA_EQUIP_CHIP))
            ae119_frames2.append((item_counts(ae119_reload),
                                  item_deletes(ae119_reload)))
        drain_pushes(ae119_reload)
        ae119_star3 = alpha_equip_reinforce_diamond(
            ae119_reload, ALPHA_EQUIP_SWORD_CHIP)
        ae119_star3_upd = item_counts(ae119_reload)
        ae119_star3_del = item_deletes(ae119_reload)
        drain_pushes(ae119_reload)
        ae119_cap = alpha_equip_reinforce_diamond(
            ae119_reload, ALPHA_EQUIP_CHIP)
        ae119_cap_upd = item_counts(ae119_reload)
        ae119_cap_del = item_deletes(ae119_reload)
        ae119_bag2 = dict(bag_items(ae119_reload))
        ae119_rows2, ae119_rows2_done = alpha_equip_bag_list(ae119_reload)
        ae119_by2 = {row["item_id"]: row for row in ae119_rows2}
        con = sqlite3.connect(args.db)
        ae119_items2 = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id IN (?,?,?,?) ORDER BY item_id",
            (ae119_role, ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL,
             ALPHA_EQUIP_SWORD, ALPHA_EQUIP_CHIP,
             ALPHA_EQUIP_SWORD_CHIP)).fetchall()
        ae119_levels_db2 = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (ae119_role,)).fetchall()
        ae119_version2 = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "after SIGKILL 0x4910 still shows 41001 at level 5, the next "
            "five reinforcements charge 50/60/70/80/90 (420->70), star-3 "
            "41007 charges 20 (70->50), the level-10 cap answers 2 with no "
            "consumption, and item/item_level/schema v73 persist",
            ae119_reload_done
            and ae119_reload_by.get(ALPHA_EQUIP_CHIP, {}).get("level") == 5
            and ae119_reload_by.get(ALPHA_EQUIP_SWORD, {}).get("level") == 1
            and ae119_draws2 == [1, 1]
            and [r[0] for r in ae119_levels2] == [0, 0, 0, 0, 0]
            and [r[2] for r in ae119_levels2] == [6, 7, 8, 9, 10]
            and ae119_frames2 == [
                ({ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL:
                  (0x2976, remaining)}, [])
                for remaining in (370, 310, 240, 160, 70)]
            and ae119_star3 == (
                ALPHA_EQUIP_REINFORCE_OK, ALPHA_EQUIP_SWORD_CHIP,
                2, [], [], True)
            and ae119_star3_upd == {
                ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL: (0x2976, 50)}
            and ae119_star3_del == []
            and ae119_cap == (
                ALPHA_EQUIP_REINFORCE_LEVEL_CAP, ALPHA_EQUIP_CHIP,
                None, [], [], True)
            and ae119_cap_upd == {} and ae119_cap_del == []
            and ae119_bag2.get(ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL) == 50
            and ae119_rows2_done
            and ae119_by2.get(ALPHA_EQUIP_CHIP, {}).get("level") == 10
            and ae119_by2.get(ALPHA_EQUIP_SWORD_CHIP, {}).get(
                "level") == 2
            and ae119_by2.get(ALPHA_EQUIP_SWORD, {}).get("level") == 1
            and ae119_items2 == [
                (ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL, 50),
                (ALPHA_EQUIP_SWORD, 1), (ALPHA_EQUIP_CHIP, 1),
                (ALPHA_EQUIP_SWORD_CHIP, 1)]
            and ae119_levels_db2 == [
                (ALPHA_EQUIP_CHIP, 10),
                (ALPHA_EQUIP_SWORD_CHIP, 2)]
            and ae119_version2 == SCHEMA_VERSION,
            f"reload={ae119_reload_rows}/{ae119_reload_done} "
            f"draws2={ae119_draws2} levels={ae119_levels2} "
            f"frames={ae119_frames2} star3={ae119_star3}/"
            f"{ae119_star3_upd}/{ae119_star3_del} cap={ae119_cap}/"
            f"{ae119_cap_upd}/{ae119_cap_del} bag={ae119_bag2} "
            f"rows={ae119_rows2}/{ae119_rows2_done} items={ae119_items2} "
            f"db_levels={ae119_levels_db2} version={ae119_version2}")
        ae119_reload.close()
        server.kill()
        server.start()
        ae119_final = login(args.port, ae119_acct)
        ae119_final_rows, ae119_final_done = alpha_equip_bag_list(
            ae119_final)
        ae119_final_by = {row["item_id"]: row
                          for row in ae119_final_rows}
        ae119_final_bag = dict(bag_items(ae119_final))
        ae119_final_cap = alpha_equip_reinforce_diamond(
            ae119_final, ALPHA_EQUIP_CHIP)
        drain_pushes(ae119_final)
        con = sqlite3.connect(args.db)
        ae119_final_levels = con.execute(
            "SELECT item_id,level FROM item_level WHERE role_id=? "
            "ORDER BY item_id", (ae119_role,)).fetchall()
        ae119_final_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "after a second SIGKILL 0x4910/DB still report 41001 level 10, "
            "41007 level 2, sword level 1 and 50 material, and a repeat "
            "reinforce stays at the level cap with schema v73",
            ae119_final_done
            and ae119_final_by.get(ALPHA_EQUIP_CHIP, {}).get("level") == 10
            and ae119_final_by.get(ALPHA_EQUIP_SWORD_CHIP, {}).get(
                "level") == 2
            and ae119_final_by.get(ALPHA_EQUIP_SWORD, {}).get("level") == 1
            and ae119_final_bag.get(
                ALPHA_EQUIP_DIAMOND_REINFORCE_MATERIAL) == 50
            and ae119_final_cap == (
                ALPHA_EQUIP_REINFORCE_LEVEL_CAP, ALPHA_EQUIP_CHIP,
                None, [], [], True)
            and ae119_final_levels == [
                (ALPHA_EQUIP_CHIP, 10),
                (ALPHA_EQUIP_SWORD_CHIP, 2)]
            and ae119_final_version == SCHEMA_VERSION,
            f"rows={ae119_final_rows}/{ae119_final_done} "
            f"bag={ae119_final_bag} cap={ae119_final_cap} "
            f"db_levels={ae119_final_levels} "
            f"version={ae119_final_version}")
        ae119_final.close()

        print("phase 120: M41 Alpha 神装 alphaRank (0x491e/0x491f, "
              "0x4920/0x4921, schema v74)")
        ae120_acct = account + "ae120"
        ae120 = login(args.port, ae120_acct)
        ae120_role = role_snapshot(ae120)["uid"]
        ae120_rows0, ae120_rows0_done = alpha_equip_bag_list(ae120)
        ae120_draws = [
            mail_draw(ae120, mail_grant(
                ae120, MAIL_BOX, MAIL_TID, "ae120 sword",
                ALPHA_EQUIP_SWORD, 1)),
            mail_draw(ae120, mail_grant(
                ae120, MAIL_BOX, MAIL_TID, "ae120 shield",
                ALPHA_EQUIP_SHIELD, 1)),
            mail_draw(ae120, mail_grant(
                ae120, MAIL_BOX, MAIL_TID, "ae120 chip",
                ALPHA_EQUIP_CHIP, 1)),
            mail_draw(ae120, mail_grant(
                ae120, MAIL_BOX, MAIL_TID, "ae120 scroll",
                ALPHA_EQUIP_ALPHA_RANK_SCROLL, 2)),
        ]
        drain_pushes(ae120)
        ae120_query0 = alpha_equip_alpha_rank(ae120, ALPHA_EQUIP_SWORD)
        ae120_no_material = alpha_equip_alpha_rank_up(
            ae120, ALPHA_EQUIP_SWORD, [])
        ae120_overflow = alpha_equip_alpha_rank_up(
            ae120, ALPHA_EQUIP_SWORD,
            [(ALPHA_EQUIP_ALPHA_RANK_SCROLL, 1)])
        drain_pushes(ae120)
        ae120_draws.append(mail_draw(ae120, mail_grant(
            ae120, MAIL_BOX, MAIL_TID, "ae120 mat1000",
            ALPHA_EQUIP_ALPHA_RANK_MATERIAL, 1000)))
        drain_pushes(ae120)
        ae120_r1 = alpha_equip_alpha_rank_up(ae120, ALPHA_EQUIP_SWORD, [])
        ae120_r1_upd = item_counts(ae120)
        ae120_r1_del = item_deletes(ae120)
        drain_pushes(ae120)
        ae120_r2 = alpha_equip_alpha_rank_up(ae120, ALPHA_EQUIP_SWORD, [])
        ae120_r2_upd = item_counts(ae120)
        ae120_r2_del = item_deletes(ae120)
        drain_pushes(ae120)
        ae120_query2 = alpha_equip_alpha_rank(ae120, ALPHA_EQUIP_SWORD)
        ae120_rows1, ae120_rows1_done = alpha_equip_bag_list(ae120)
        ae120_by1 = {row["item_id"]: row for row in ae120_rows1}
        con = sqlite3.connect(args.db)
        ae120_ranks_db1 = con.execute(
            "SELECT item_id,alpha_rank FROM item_alpha_rank WHERE role_id=? "
            "ORDER BY item_id", (ae120_role,)).fetchall()
        ae120_items_db1 = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id IN (?,?,?) ORDER BY item_id",
            (ae120_role, ALPHA_EQUIP_ALPHA_RANK_MATERIAL,
             ALPHA_EQUIP_ALPHA_RANK_SCROLL,
             ALPHA_EQUIP_SWORD)).fetchall()
        ae120_tables1 = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' "
            "AND name='item_alpha_rank'")]
        ae120_version1 = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "cs_alphaEquip_alphaRank 0x491e/0x491f and rank-up 0x4920/0x4921 "
            "reject missing material and rate overflow, raise sword 0->2 with "
            "10/20 of 32185, persist item_alpha_rank=2 and schema v74",
            ae120_rows0 == [] and ae120_rows0_done
            and ae120_draws[0:4] == [1, 1, 1, 1]
            and ae120_query0 == (
                ALPHA_EQUIP_SWORD, [(101, 75), (103, 2)],
                ALPHA_EQUIP_ALPHA_RANK_MATERIAL, 10, True)
            and ae120_no_material == (
                ALPHA_EQUIP_ALPHA_RANK_UP_NO_MATERIAL, ALPHA_EQUIP_SWORD,
                None, [], True)
            and ae120_overflow == (
                ALPHA_EQUIP_ALPHA_RANK_UP_INVALID, ALPHA_EQUIP_SWORD,
                None, [], True)
            and ae120_r1 == (
                ALPHA_EQUIP_ALPHA_RANK_UP_OK, ALPHA_EQUIP_SWORD, 1,
                [(101, 75), (103, 2)], True)
            and ae120_r1_upd == {
                ALPHA_EQUIP_ALPHA_RANK_MATERIAL: (0x2976, 990)}
            and ae120_r1_del == []
            and ae120_r2 == (
                ALPHA_EQUIP_ALPHA_RANK_UP_OK, ALPHA_EQUIP_SWORD, 2,
                [(101, 150), (103, 5)], True)
            and ae120_r2_upd == {
                ALPHA_EQUIP_ALPHA_RANK_MATERIAL: (0x2976, 970)}
            and ae120_r2_del == []
            and ae120_query2 == (
                ALPHA_EQUIP_SWORD, [(101, 225), (103, 7)],
                ALPHA_EQUIP_ALPHA_RANK_MATERIAL, 30, True)
            and ae120_rows1_done
            and ae120_by1.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_rank") == 2
            and ae120_by1.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_rank_attrs") == [(101, 150), (103, 5)]
            and ae120_ranks_db1 == [(ALPHA_EQUIP_SWORD, 2)]
            and ae120_items_db1 == [
                (ALPHA_EQUIP_ALPHA_RANK_MATERIAL, 970),
                (ALPHA_EQUIP_SWORD, 1),
                (ALPHA_EQUIP_ALPHA_RANK_SCROLL, 2)]
            and ae120_tables1 == ["item_alpha_rank"]
            and ae120_version1 == SCHEMA_VERSION,
            f"rows0={ae120_rows0}/{ae120_rows0_done} "
            f"draws={ae120_draws} query0={ae120_query0} "
            f"reject=({ae120_no_material},{ae120_overflow}) "
            f"r1={ae120_r1}/{ae120_r1_upd}/{ae120_r1_del} "
            f"r2={ae120_r2}/{ae120_r2_upd}/{ae120_r2_del} "
            f"query2={ae120_query2} rows={ae120_rows1}/"
            f"{ae120_rows1_done} db_ranks={ae120_ranks_db1} "
            f"db_items={ae120_items_db1} tables={ae120_tables1} "
            f"version={ae120_version1}")
        ae120.close()
        server.kill()
        server.start()
        ae120_reload = login(args.port, ae120_acct)
        ae120_reload_rows, ae120_reload_done = alpha_equip_bag_list(
            ae120_reload)
        ae120_reload_by = {row["item_id"]: row
                           for row in ae120_reload_rows}
        ae120_dfail = next(
            d for d in range(1, 10000)
            if alpha_equip_rank_roll(ae120_role, ALPHA_EQUIP_SWORD,
                                     2, 970 + d) >= 9900)
        ae120_draws2 = [
            mail_draw(ae120_reload, mail_grant(
                ae120_reload, MAIL_BOX, MAIL_TID, "ae120 dfail",
                ALPHA_EQUIP_ALPHA_RANK_MATERIAL, ae120_dfail)),
        ]
        drain_pushes(ae120_reload)
        ae120_before_fail = 970 + ae120_dfail
        ae120_fail = alpha_equip_alpha_rank_up(
            ae120_reload, ALPHA_EQUIP_SWORD, [])
        ae120_fail_upd = item_counts(ae120_reload)
        ae120_fail_del = item_deletes(ae120_reload)
        drain_pushes(ae120_reload)
        ae120_after_fail = ae120_before_fail - 30
        ae120_query_fail = alpha_equip_alpha_rank(
            ae120_reload, ALPHA_EQUIP_SWORD)
        ae120_dok = next(
            d for d in range(0, 10000)
            if alpha_equip_rank_roll(ae120_role, ALPHA_EQUIP_SWORD,
                                     2, ae120_after_fail + d) < 9900)
        if ae120_dok:
            ae120_draws2.append(mail_draw(ae120_reload, mail_grant(
                ae120_reload, MAIL_BOX, MAIL_TID, "ae120 dok",
                ALPHA_EQUIP_ALPHA_RANK_MATERIAL, ae120_dok)))
            drain_pushes(ae120_reload)
        ae120_before_r3 = ae120_after_fail + ae120_dok
        ae120_r3 = alpha_equip_alpha_rank_up(
            ae120_reload, ALPHA_EQUIP_SWORD, [])
        ae120_r3_upd = item_counts(ae120_reload)
        ae120_r3_del = item_deletes(ae120_reload)
        drain_pushes(ae120_reload)
        ae120_after_r3 = ae120_before_r3 - 30
        ae120_dscroll = next(
            d for d in range(0, 10000)
            if alpha_equip_rank_roll(ae120_role, ALPHA_EQUIP_SWORD,
                                     3, ae120_after_r3 + d) < 9900)
        if ae120_dscroll:
            ae120_draws2.append(mail_draw(ae120_reload, mail_grant(
                ae120_reload, MAIL_BOX, MAIL_TID, "ae120 dscroll",
                ALPHA_EQUIP_ALPHA_RANK_MATERIAL, ae120_dscroll)))
            drain_pushes(ae120_reload)
        ae120_before_r4 = ae120_after_r3 + ae120_dscroll
        ae120_r4 = alpha_equip_alpha_rank_up(
            ae120_reload, ALPHA_EQUIP_SWORD,
            [(ALPHA_EQUIP_ALPHA_RANK_SCROLL, 1)])
        ae120_r4_upd = item_counts(ae120_reload)
        ae120_r4_del = item_deletes(ae120_reload)
        drain_pushes(ae120_reload)
        ae120_after_r4 = ae120_before_r4 - 40
        ae120_rows2, ae120_rows2_done = alpha_equip_bag_list(ae120_reload)
        ae120_by2 = {row["item_id"]: row for row in ae120_rows2}
        con = sqlite3.connect(args.db)
        ae120_ranks_db2 = con.execute(
            "SELECT item_id,alpha_rank FROM item_alpha_rank WHERE role_id=? "
            "ORDER BY item_id", (ae120_role,)).fetchall()
        ae120_items_db2 = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id IN (?,?,?) ORDER BY item_id",
            (ae120_role, ALPHA_EQUIP_ALPHA_RANK_MATERIAL,
             ALPHA_EQUIP_ALPHA_RANK_SCROLL,
             ALPHA_EQUIP_SWORD)).fetchall()
        con.close()
        failures += not step(
            "after SIGKILL sword stays rank 2, a failed 99% roll answers 2 "
            "and still consumes 30 of 32185 (rank stays 2), the next roll "
            "raises it to 3, selecting scroll 41050 raises it to 4 (rate "
            "9900), consumes one scroll and persists rank 4 plus counts",
            ae120_reload_done
            and ae120_reload_by.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_rank") == 2
            and ae120_reload_by.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_rank_attrs") == [(101, 150), (103, 5)]
            and ae120_draws2[0] == 1
            and ae120_fail == (
                ALPHA_EQUIP_ALPHA_RANK_UP_FAILED, ALPHA_EQUIP_SWORD,
                None, [], True)
            and ae120_fail_upd == {
                ALPHA_EQUIP_ALPHA_RANK_MATERIAL:
                    (0x2976, ae120_after_fail)}
            and ae120_fail_del == []
            and ae120_query_fail == (
                ALPHA_EQUIP_SWORD, [(101, 225), (103, 7)],
                ALPHA_EQUIP_ALPHA_RANK_MATERIAL, 30, True)
            and ae120_r3 == (
                ALPHA_EQUIP_ALPHA_RANK_UP_OK, ALPHA_EQUIP_SWORD, 3,
                [(101, 225), (103, 7)], True)
            and ae120_r3_upd == {
                ALPHA_EQUIP_ALPHA_RANK_MATERIAL:
                    (0x2976, ae120_after_r3)}
            and ae120_r3_del == []
            and ae120_r4 == (
                ALPHA_EQUIP_ALPHA_RANK_UP_OK, ALPHA_EQUIP_SWORD, 4,
                [(101, 300), (103, 10)], True)
            and ae120_r4_upd == {
                ALPHA_EQUIP_ALPHA_RANK_MATERIAL:
                    (0x2976, ae120_after_r4),
                ALPHA_EQUIP_ALPHA_RANK_SCROLL: (0x2976, 1)}
            and ae120_r4_del == []
            and ae120_rows2_done
            and ae120_by2.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_rank") == 4
            and ae120_by2.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_rank_attrs") == [(101, 300), (103, 10)]
            and ae120_ranks_db2 == [(ALPHA_EQUIP_SWORD, 4)]
            and ae120_items_db2 == [
                (ALPHA_EQUIP_ALPHA_RANK_MATERIAL, ae120_after_r4),
                (ALPHA_EQUIP_SWORD, 1),
                (ALPHA_EQUIP_ALPHA_RANK_SCROLL, 1)],
            f"reload={ae120_reload_rows}/{ae120_reload_done} "
            f"dfail={ae120_dfail} fail={ae120_fail}/{ae120_fail_upd}/"
            f"{ae120_fail_del} query_fail={ae120_query_fail} "
            f"dok={ae120_dok} r3={ae120_r3}/{ae120_r3_upd}/"
            f"{ae120_r3_del} dscroll={ae120_dscroll} r4={ae120_r4}/"
            f"{ae120_r4_upd}/{ae120_r4_del} rows={ae120_rows2}/"
            f"{ae120_rows2_done} db_ranks={ae120_ranks_db2} "
            f"db_items={ae120_items_db2}")
        ae120_reload.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE item_alpha_rank")
        con.execute("PRAGMA user_version=73")
        con.commit()
        con.close()
        server.start()
        ae120_mig = login(args.port, ae120_acct)
        ae120_mig_rows, ae120_mig_rows_done = alpha_equip_bag_list(ae120_mig)
        ae120_mig_by = {row["item_id"]: row for row in ae120_mig_rows}
        ae120_mig_query = alpha_equip_alpha_rank(ae120_mig, ALPHA_EQUIP_SWORD)
        con = sqlite3.connect(args.db)
        ae120_mig_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' "
            "AND name='item_alpha_rank'")]
        ae120_mig_count = con.execute(
            "SELECT COUNT(*) FROM item_alpha_rank").fetchone()[0]
        ae120_mig_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        ae120_mig_items = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id IN (?,?,?,?) ORDER BY item_id",
            (ae120_role, ALPHA_EQUIP_ALPHA_RANK_MATERIAL,
             ALPHA_EQUIP_ALPHA_RANK_SCROLL, ALPHA_EQUIP_SWORD,
             ALPHA_EQUIP_SHIELD)).fetchall()
        con.close()
        failures += not step(
            "a v73 database without item_alpha_rank migrates to schema v74 "
            "with an empty rank table, keeps all item rows and answers rank "
            "query from rank 0",
            ae120_mig_version == SCHEMA_VERSION
            and ae120_mig_tables == ["item_alpha_rank"]
            and ae120_mig_count == 0
            and ae120_mig_items == [
                (ALPHA_EQUIP_ALPHA_RANK_MATERIAL, ae120_after_r4),
                (ALPHA_EQUIP_SWORD, 1),
                (ALPHA_EQUIP_SHIELD, 1),
                (ALPHA_EQUIP_ALPHA_RANK_SCROLL, 1)]
            and ae120_mig_rows_done
            and ae120_mig_by.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_rank") == 0
            and ae120_mig_by.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_rank_attrs") == []
            and ae120_mig_query == (
                ALPHA_EQUIP_SWORD, [(101, 75), (103, 2)],
                ALPHA_EQUIP_ALPHA_RANK_MATERIAL, 10, True),
            f"version={ae120_mig_version} tables={ae120_mig_tables} "
            f"count={ae120_mig_count} items={ae120_mig_items} "
            f"rows={ae120_mig_rows}/{ae120_mig_rows_done} "
            f"query={ae120_mig_query}")
        ae120_mig.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute(
            "INSERT INTO item_alpha_rank(role_id,item_id,alpha_rank) "
            "VALUES(?,?,20)", (ae120_role, ALPHA_EQUIP_SWORD))
        con.commit()
        con.close()
        server.start()
        ae120_cap = login(args.port, ae120_acct)
        ae120_cap_query = alpha_equip_alpha_rank(ae120_cap, ALPHA_EQUIP_SWORD)
        ae120_cap_rows, ae120_cap_rows_done = alpha_equip_bag_list(ae120_cap)
        ae120_cap_by = {row["item_id"]: row for row in ae120_cap_rows}
        drain_pushes(ae120_cap)
        ae120_cap_up = alpha_equip_alpha_rank_up(
            ae120_cap, ALPHA_EQUIP_SWORD, [])
        ae120_cap_upd = item_counts(ae120_cap)
        ae120_cap_del = item_deletes(ae120_cap)
        drain_pushes(ae120_cap)
        con = sqlite3.connect(args.db)
        ae120_cap_db = con.execute(
            "SELECT item_id,alpha_rank FROM item_alpha_rank WHERE role_id=?",
            (ae120_role,)).fetchall()
        ae120_cap_material = con.execute(
            "SELECT count FROM item WHERE role_id=? AND item_id=?",
            (ae120_role, ALPHA_EQUIP_ALPHA_RANK_MATERIAL)).fetchall()
        con.close()
        failures += not step(
            "a persisted rank-20 sword reports no next attrs and zero cost "
            "in 0x491f, shows rank 20 with doubled template attrs in 0x4910, "
            "and rank-up 0x4920 answers invalid without consuming material",
            ae120_cap_query == (
                ALPHA_EQUIP_SWORD, [], ALPHA_EQUIP_ALPHA_RANK_MATERIAL, 0,
                True)
            and ae120_cap_rows_done
            and ae120_cap_by.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_rank") == 20
            and ae120_cap_by.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_rank_attrs") == [(101, 1500), (103, 50)]
            and ae120_cap_up == (
                ALPHA_EQUIP_ALPHA_RANK_UP_INVALID, ALPHA_EQUIP_SWORD,
                None, [], True)
            and ae120_cap_upd == {} and ae120_cap_del == []
            and ae120_cap_db == [(ALPHA_EQUIP_SWORD, 20)]
            and ae120_cap_material == [(ae120_after_r4,)]
            and ae120_draws2[0] == 1,
            f"query={ae120_cap_query} rows={ae120_cap_rows}/"
            f"{ae120_cap_rows_done} up={ae120_cap_up}/{ae120_cap_upd}/"
            f"{ae120_cap_del} db={ae120_cap_db} "
            f"material={ae120_cap_material}")
        ae120_cap.close()

        print("phase 121: M41 Alpha 神装 down_equip_pos "
              "(0x4922/0x4923, schema v74)")
        ae121_acct = account + "ae121"
        ae121 = login(args.port, ae121_acct)
        ae121_role = role_snapshot(ae121)["uid"]
        ae121_records0 = ger_records(ae121)
        ae121_starter = (ae121_records0[0]["ger_id"]
                         if ae121_records0 else 0)
        ae121_starter_star = (ae121_records0[0]["star"]
                              if ae121_records0 else 0)
        ae121_rows0, ae121_rows0_done = alpha_equip_bag_list(ae121)
        ae121_equips_base = item_equips(ae121)
        ae121_base_map = {row["uid"]: (row["ger_id"], row["pos"])
                          for row in ae121_equips_base}
        ae121_draw_ger = mail_draw(ae121, mail_grant(
            ae121, MAIL_BOX, MAIL_TID, "ae121 alpha ger", 0, 0,
            ALPHA_GER_TYPE, 1))
        ae121_records = ger_records(ae121)
        ae121_alpha = next(
            (g for g in ae121_records if g["type_id"] == ALPHA_GER_TYPE),
            None)
        ae121_ger = ae121_alpha["ger_id"] if ae121_alpha else 0
        ae121_draws = [
            mail_draw(ae121, mail_grant(
                ae121, MAIL_BOX, MAIL_TID, "ae121 sword",
                ALPHA_EQUIP_SWORD, 1)),
            mail_draw(ae121, mail_grant(
                ae121, MAIL_BOX, MAIL_TID, "ae121 shield",
                ALPHA_EQUIP_SHIELD, 1)),
            mail_draw(ae121, mail_grant(
                ae121, MAIL_BOX, MAIL_TID, "ae121 totem",
                ALPHA_EQUIP_TOTEM, 1)),
            mail_draw(ae121, mail_grant(
                ae121, MAIL_BOX, MAIL_TID, "ae121 mini",
                ALPHA_EQUIP_MINI, 1)),
            mail_draw(ae121, mail_grant(
                ae121, MAIL_BOX, MAIL_TID, "ae121 chip",
                ALPHA_EQUIP_CHIP, 1)),
        ]
        drain_pushes(ae121)
        ae121_bad_ger = alpha_equip_down_equip(ae121, 9999, 0x27, 1)
        ae121_bad_star = alpha_equip_down_equip(
            ae121, ae121_starter, 0x27, 1)
        ae121_bad_mode0 = alpha_equip_down_equip(
            ae121, ae121_ger, 0x27, 0)
        ae121_bad_mode2 = alpha_equip_down_equip(
            ae121, ae121_ger, 0x27, 2)
        ae121_no_item = alpha_equip_down_equip(
            ae121, ae121_ger, 0x27, 1)
        ae121_refused_equips = item_equips(ae121)
        con = sqlite3.connect(args.db)
        ae121_refused_db = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "AND item_id IN (?,?,?,?,?) ORDER BY item_id",
            (ae121_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_TOTEM, ALPHA_EQUIP_MINI,
             ALPHA_EQUIP_CHIP)).fetchall()
        con.close()
        failures += not step(
            "cs_alphaEquip_down_equip_pos 0x4922 refuses unknown spirit, "
            "non-8-star spirit, mode 0/2 and an unequipped slot without "
            "touching item_equip, and answers a single status byte on failure",
            ae121_rows0 == [] and ae121_rows0_done
            and ae121_draw_ger == 1 and ae121_alpha is not None
            and ae121_alpha["star"] == 8 and ae121_ger != 0
            and ae121_starter_star < 8 and ae121_draws == [1, 1, 1, 1, 1]
            and ae121_bad_ger == (
                ALPHA_EQUIP_DOWN_INVALID, None, None, None, None, True)
            and ae121_bad_star == (
                ALPHA_EQUIP_DOWN_INVALID, None, None, None, None, True)
            and ae121_bad_mode0 == (
                ALPHA_EQUIP_DOWN_FAILED, None, None, None, None, True)
            and ae121_bad_mode2 == (
                ALPHA_EQUIP_DOWN_FAILED, None, None, None, None, True)
            and ae121_no_item == (
                ALPHA_EQUIP_DOWN_NO_ITEM, None, None, None, None, True)
            and {row["uid"]: (row["ger_id"], row["pos"])
                 for row in ae121_refused_equips} == ae121_base_map
            and ae121_refused_db == [],
            f"ger=({ae121_draw_ger},{ae121_alpha},{ae121_starter_star}) "
            f"draws={ae121_draws} bad=({ae121_bad_ger},{ae121_bad_star},"
            f"{ae121_bad_mode0},{ae121_bad_mode2},{ae121_no_item}) "
            f"equips={ae121_refused_equips} db={ae121_refused_db}")
        ae121_up_sword = alpha_equip_up_equip(
            ae121, ae121_ger, 0x27, ALPHA_EQUIP_SWORD, 1)
        ae121_up_shield = alpha_equip_up_equip(
            ae121, ae121_ger, 0x28, ALPHA_EQUIP_SHIELD, 1)
        ae121_up_totem = alpha_equip_up_equip(
            ae121, ae121_ger, 0x30, ALPHA_EQUIP_TOTEM, 1)
        ae121_up_totem_move = alpha_equip_up_equip(
            ae121, ae121_ger, 0x31, ALPHA_EQUIP_TOTEM, 1)
        ae121_up_mini = alpha_equip_up_equip(
            ae121, ae121_ger, 0x41, ALPHA_EQUIP_MINI, 1)
        ae121_up_equips = item_equips(ae121)
        ae121_up_rows, ae121_up_rows_done = alpha_equip_bag_list(ae121)
        ae121_up_by = {row["item_id"]: row for row in ae121_up_rows}
        con = sqlite3.connect(args.db)
        ae121_db_equips1 = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "AND item_id IN (?,?,?,?,?) ORDER BY item_id",
            (ae121_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_TOTEM, ALPHA_EQUIP_MINI,
             ALPHA_EQUIP_CHIP)).fetchall()
        ae121_version1 = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "0x4915 equips sword/shield/totem/mini on the 8-star spirit, "
            "0x4910 reports the sword/shield ger/pos, item_equip stores all "
            "four rows and schema stays v74",
            ae121_up_sword == (ALPHA_EQUIP_UP_OK, ae121_ger, 0x27,
                               ALPHA_EQUIP_SWORD, 1, True)
            and ae121_up_shield == (ALPHA_EQUIP_UP_OK, ae121_ger, 0x28,
                                    ALPHA_EQUIP_SHIELD, 1, True)
            and ae121_up_totem == (ALPHA_EQUIP_UP_OK, ae121_ger, 0x30,
                                   ALPHA_EQUIP_TOTEM, 1, True)
            and ae121_up_totem_move == (
                ALPHA_EQUIP_UP_OK, ae121_ger, 0x31,
                ALPHA_EQUIP_TOTEM, 1, True)
            and ae121_up_mini == (ALPHA_EQUIP_UP_OK, ae121_ger, 0x41,
                                  ALPHA_EQUIP_MINI, 1, True)
            and ae121_up_rows_done
            and ae121_up_by.get(ALPHA_EQUIP_SWORD, {}).get("ger_id")
            == ae121_ger
            and ae121_up_by.get(ALPHA_EQUIP_SWORD, {}).get("pos") == 0x27
            and ae121_up_by.get(ALPHA_EQUIP_SHIELD, {}).get("pos") == 0x28
            and ae121_up_by.get(ALPHA_EQUIP_CHIP, {}).get("ger_id") == 0
            and ae121_db_equips1 == [
                (ALPHA_EQUIP_MINI, ae121_ger, 0x41),
                (ALPHA_EQUIP_TOTEM, ae121_ger, 0x31),
                (ALPHA_EQUIP_SWORD, ae121_ger, 0x27),
                (ALPHA_EQUIP_SHIELD, ae121_ger, 0x28)]
            and ae121_version1 == SCHEMA_VERSION,
            f"up=({ae121_up_sword},{ae121_up_shield},{ae121_up_totem},"
            f"{ae121_up_totem_move},{ae121_up_mini}) "
            f"rows={ae121_up_rows}/{ae121_up_rows_done} "
            f"db={ae121_db_equips1} version={ae121_version1}")
        ae121_down_sword = alpha_equip_down_equip(
            ae121, ae121_ger, 0x27, 1)
        ae121_after_sword_equips = item_equips(ae121)
        ae121_after_sword_map = {
            row["uid"]: (row["ger_id"], row["pos"])
            for row in ae121_after_sword_equips}
        ae121_again_sword = alpha_equip_down_equip(
            ae121, ae121_ger, 0x27, 1)
        ae121_mode2 = alpha_equip_down_equip(
            ae121, ae121_ger, 0x28, 2)
        ae121_after_mode2_equips = item_equips(ae121)
        ae121_after_sword_rows, ae121_after_sword_done = (
            alpha_equip_bag_list(ae121))
        ae121_after_sword_by = {
            row["item_id"]: row for row in ae121_after_sword_rows}
        con = sqlite3.connect(args.db)
        ae121_db_after_sword = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "AND item_id IN (?,?,?,?,?) ORDER BY item_id",
            (ae121_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_TOTEM, ALPHA_EQUIP_MINI,
             ALPHA_EQUIP_CHIP)).fetchall()
        con.close()
        failures += not step(
            "0x4922 clears sword from slot 0x27 and answers 0x4923 with the "
            "echoed ger/item/pos/mode, a repeat answers 2, mode 2 on shield "
            "answers 3 without state change, and item_equip drops only sword",
            ae121_down_sword == (
                ALPHA_EQUIP_DOWN_OK, ae121_ger, ALPHA_EQUIP_SWORD,
                0x27, 1, True)
            and ALPHA_EQUIP_SWORD not in ae121_after_sword_map
            and ae121_after_sword_map.get(ALPHA_EQUIP_SHIELD)
            == (ae121_ger, 0x28)
            and ae121_after_sword_map.get(ALPHA_EQUIP_TOTEM)
            == (ae121_ger, 0x31)
            and ae121_after_sword_map.get(ALPHA_EQUIP_MINI)
            == (ae121_ger, 0x41)
            and all(ae121_after_sword_map.get(uid) == slot
                    for uid, slot in ae121_base_map.items())
            and ae121_again_sword == (
                ALPHA_EQUIP_DOWN_NO_ITEM, None, None, None, None, True)
            and ae121_mode2 == (
                ALPHA_EQUIP_DOWN_FAILED, None, None, None, None, True)
            and {row["uid"]: (row["ger_id"], row["pos"])
                 for row in ae121_after_mode2_equips}
            == ae121_after_sword_map
            and ae121_after_sword_done
            and ae121_after_sword_by.get(ALPHA_EQUIP_SWORD, {}).get(
                "ger_id") == 0
            and ae121_after_sword_by.get(ALPHA_EQUIP_SWORD, {}).get(
                "pos") == 0
            and ae121_after_sword_by.get(ALPHA_EQUIP_SHIELD, {}).get(
                "pos") == 0x28
            and ae121_db_after_sword == [
                (ALPHA_EQUIP_MINI, ae121_ger, 0x41),
                (ALPHA_EQUIP_TOTEM, ae121_ger, 0x31),
                (ALPHA_EQUIP_SHIELD, ae121_ger, 0x28)],
            f"down={ae121_down_sword} "
            f"after={ae121_after_sword_equips} again={ae121_again_sword} "
            f"mode2={ae121_mode2} mode2_equips={ae121_after_mode2_equips} "
            f"rows={ae121_after_sword_rows}/{ae121_after_sword_done} "
            f"db={ae121_db_after_sword}")
        ae121.close()
        server.kill()
        server.start()
        ae121_reload = login(args.port, ae121_acct)
        ae121_reload_equips = item_equips(ae121_reload)
        ae121_reload_map = {
            row["uid"]: (row["ger_id"], row["pos"])
            for row in ae121_reload_equips}
        ae121_reload_rows, ae121_reload_done = alpha_equip_bag_list(
            ae121_reload)
        ae121_reload_by = {row["item_id"]: row
                           for row in ae121_reload_rows}
        con = sqlite3.connect(args.db)
        ae121_reload_db = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "AND item_id IN (?,?,?,?,?) ORDER BY item_id",
            (ae121_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_TOTEM, ALPHA_EQUIP_MINI,
             ALPHA_EQUIP_CHIP)).fetchall()
        con.close()
        failures += not step(
            "after SIGKILL the cleared sword stays unequipped while "
            "shield/totem/mini stay equipped and item_equip/schema v74 hold",
            ae121_reload_done
            and ae121_reload_map == ae121_after_sword_map
            and ae121_reload_by.get(ALPHA_EQUIP_SWORD, {}).get(
                "ger_id") == 0
            and ae121_reload_by.get(ALPHA_EQUIP_SHIELD, {}).get(
                "pos") == 0x28
            and ae121_reload_map.get(ALPHA_EQUIP_TOTEM)
            == (ae121_ger, 0x31)
            and ae121_reload_map.get(ALPHA_EQUIP_MINI)
            == (ae121_ger, 0x41)
            and ae121_reload_db == ae121_db_after_sword,
            f"equips={ae121_reload_equips} rows={ae121_reload_rows}/"
            f"{ae121_reload_done} db={ae121_reload_db}")
        ae121_down_shield = alpha_equip_down_equip(
            ae121_reload, ae121_ger, 0x28, 1)
        ae121_down_totem = alpha_equip_down_equip(
            ae121_reload, ae121_ger, 0x31, 1)
        ae121_down_mini = alpha_equip_down_equip(
            ae121_reload, ae121_ger, 0x41, 1)
        ae121_down_again = alpha_equip_down_equip(
            ae121_reload, ae121_ger, 0x27, 1)
        ae121_final_equips = item_equips(ae121_reload)
        ae121_final_map = {
            row["uid"]: (row["ger_id"], row["pos"])
            for row in ae121_final_equips}
        ae121_final_rows, ae121_final_done = alpha_equip_bag_list(
            ae121_reload)
        ae121_final_by = {row["item_id"]: row
                          for row in ae121_final_rows}
        con = sqlite3.connect(args.db)
        ae121_final_db = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "AND item_id IN (?,?,?,?,?) ORDER BY item_id",
            (ae121_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_TOTEM, ALPHA_EQUIP_MINI,
             ALPHA_EQUIP_CHIP)).fetchall()
        ae121_final_items = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id IN (?,?,?,?,?) ORDER BY item_id",
            (ae121_role, ALPHA_EQUIP_MINI, ALPHA_EQUIP_TOTEM,
             ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_CHIP)).fetchall()
        ae121_final_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "0x4922 clears shield/totem/mini, repeat sword answers 2, all "
            "five alpha items remain in the bag with ger_id 0/pos 0, "
            "item_equip keeps only baseline rows, and schema remains v74",
            ae121_down_shield == (
                ALPHA_EQUIP_DOWN_OK, ae121_ger, ALPHA_EQUIP_SHIELD,
                0x28, 1, True)
            and ae121_down_totem == (
                ALPHA_EQUIP_DOWN_OK, ae121_ger, ALPHA_EQUIP_TOTEM,
                0x31, 1, True)
            and ae121_down_mini == (
                ALPHA_EQUIP_DOWN_OK, ae121_ger, ALPHA_EQUIP_MINI,
                0x41, 1, True)
            and ae121_down_again == (
                ALPHA_EQUIP_DOWN_NO_ITEM, None, None, None, None, True)
            and ae121_final_map == ae121_base_map
            and ae121_final_done
            and all(ae121_final_by.get(item_id, {}).get("ger_id") == 0
                    for item_id in (ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
                                    ALPHA_EQUIP_CHIP))
            and all(ae121_final_by.get(item_id, {}).get("pos") == 0
                    for item_id in (ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
                                    ALPHA_EQUIP_CHIP))
            and ae121_final_by.get(ALPHA_EQUIP_SWORD, {}).get("attrs")
            == ALPHA_EQUIP_SWORD_ATTRS
            and ae121_final_db == []
            and ae121_final_items == [
                (ALPHA_EQUIP_MINI, 1), (ALPHA_EQUIP_TOTEM, 1),
                (ALPHA_EQUIP_SWORD, 1), (ALPHA_EQUIP_SHIELD, 1),
                (ALPHA_EQUIP_CHIP, 1)]
            and ae121_final_version == SCHEMA_VERSION,
            f"downs=({ae121_down_shield},{ae121_down_totem},"
            f"{ae121_down_mini},{ae121_down_again}) "
            f"equips={ae121_final_equips}/"
            f"{ae121_final_map == ae121_base_map} "
            f"rows={ae121_final_rows}/{ae121_final_done} "
            f"db={ae121_final_db} items={ae121_final_items} "
            f"version={ae121_final_version}")
        ae121_reload.close()

        print("phase 122: M41 Alpha 神装洗灵 (0x4925/0x4926, schema v75)")
        ae122_acct = account + "ae122"
        ae122 = login(args.port, ae122_acct)
        ae122_role = role_snapshot(ae122)["uid"]
        ae122_rows0, ae122_rows0_done = alpha_equip_bag_list(ae122)
        ae122_draws = [
            mail_draw(ae122, mail_grant(
                ae122, MAIL_BOX, MAIL_TID, "ae122 sword",
                ALPHA_EQUIP_SWORD, 1)),
            mail_draw(ae122, mail_grant(
                ae122, MAIL_BOX, MAIL_TID, "ae122 shield",
                ALPHA_EQUIP_SHIELD, 1)),
            mail_draw(ae122, mail_grant(
                ae122, MAIL_BOX, MAIL_TID, "ae122 chip",
                ALPHA_EQUIP_CHIP, 1)),
        ]
        drain_pushes(ae122)
        ae122_bad_item = alpha_equip_spirit(ae122, 9999, 42001)
        ae122_bad_equip = alpha_equip_spirit(ae122, 42001, 42001)
        ae122_bad_chip = alpha_equip_spirit(
            ae122, ALPHA_EQUIP_CHIP, 42001)
        ae122_bad_material = alpha_equip_spirit(
            ae122, ALPHA_EQUIP_SWORD, ALPHA_SOUL_MATERIAL_MAX + 1)
        ae122_bad_material_type = alpha_equip_spirit(
            ae122, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD)
        ae122_no_material = alpha_equip_spirit(
            ae122, ALPHA_EQUIP_SWORD, 42001)
        ae122_refused_rows, ae122_refused_done = alpha_equip_bag_list(
            ae122)
        ae122_refused_by = {row["item_id"]: row
                            for row in ae122_refused_rows}
        con = sqlite3.connect(args.db)
        ae122_refused_db = con.execute(
            "SELECT item_id,alpha_soul_id FROM item_alpha_soul "
            "WHERE role_id=? ORDER BY item_id", (ae122_role,)).fetchall()
        ae122_refused_items = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id IN (42001,42002,42004,42005) ORDER BY item_id",
            (ae122_role,)).fetchall()
        con.close()
        failures += not step(
            "cs_alphaEquip_spirit 0x4925/0x4926 rejects bad equipment/"
            "material and missing stacks without writing item_alpha_soul "
            "or changing the bag",
            ae122_rows0 == [] and ae122_rows0_done
            and ae122_draws == [1, 1, 1]
            and ae122_bad_item == (
                ALPHA_EQUIP_SPIRIT_INVALID, None, None, [], True)
            and ae122_bad_equip == (
                ALPHA_EQUIP_SPIRIT_INVALID, None, None, [], True)
            and ae122_bad_chip == (
                ALPHA_EQUIP_SPIRIT_INVALID, None, None, [], True)
            and ae122_bad_material == (
                ALPHA_EQUIP_SPIRIT_INVALID, None, None, [], True)
            and ae122_bad_material_type == (
                ALPHA_EQUIP_SPIRIT_INVALID, None, None, [], True)
            and ae122_no_material == (
                ALPHA_EQUIP_SPIRIT_NO_MATERIAL, None, None, [], True)
            and ae122_refused_done
            and len(ae122_refused_rows) == 3
            and all(row["alpha_soul_id"] == 0
                    and row["soul_attrs"] == []
                    for row in ae122_refused_rows)
            and ae122_refused_by.get(ALPHA_EQUIP_SWORD, {}).get(
                "attrs") == ALPHA_EQUIP_SWORD_ATTRS
            and ae122_refused_by.get(ALPHA_EQUIP_SHIELD, {}).get(
                "attrs") == ALPHA_EQUIP_SHIELD_ATTRS
            and ae122_refused_db == []
            and ae122_refused_items == [],
            f"rows0={ae122_rows0}/{ae122_rows0_done} draws={ae122_draws} "
            f"reject=({ae122_bad_item},{ae122_bad_equip},{ae122_bad_chip},"
            f"{ae122_bad_material},{ae122_bad_material_type},"
            f"{ae122_no_material}) refused={ae122_refused_rows}/"
            f"{ae122_refused_done} db={ae122_refused_db} "
            f"items={ae122_refused_items}")

        ae122_mat_draws = [
            mail_draw(ae122, mail_grant(
                ae122, MAIL_BOX, MAIL_TID, "ae122 mat 42001", 42001, 1)),
            mail_draw(ae122, mail_grant(
                ae122, MAIL_BOX, MAIL_TID, "ae122 mat 42002", 42002, 1)),
            mail_draw(ae122, mail_grant(
                ae122, MAIL_BOX, MAIL_TID, "ae122 mat 42004", 42004, 1)),
            mail_draw(ae122, mail_grant(
                ae122, MAIL_BOX, MAIL_TID, "ae122 mat 42005", 42005, 1)),
        ]
        drain_pushes(ae122)
        ae122_c1 = alpha_soul_candidates(42001)
        ae122_r1 = alpha_equip_spirit(
            ae122, ALPHA_EQUIP_SWORD, 42001)
        ae122_r1_upd = item_counts(ae122)
        ae122_r1_del = item_deletes(ae122)
        drain_pushes(ae122)
        ae122_s1 = ae122_c1[alpha_equip_spirit_roll(
            ae122_role, ALPHA_EQUIP_SWORD, 0, 1) % len(ae122_c1)]
        ae122_c2 = alpha_soul_candidates(42002)
        ae122_r2 = alpha_equip_spirit(
            ae122, ALPHA_EQUIP_SHIELD, 42002)
        ae122_r2_upd = item_counts(ae122)
        ae122_r2_del = item_deletes(ae122)
        drain_pushes(ae122)
        ae122_s2 = ae122_c2[alpha_equip_spirit_roll(
            ae122_role, ALPHA_EQUIP_SHIELD, 0, 1) % len(ae122_c2)]
        ae122_rows1, ae122_rows1_done = alpha_equip_bag_list(ae122)
        ae122_by1 = {row["item_id"]: row for row in ae122_rows1}
        con = sqlite3.connect(args.db)
        ae122_db1 = con.execute(
            "SELECT item_id,alpha_soul_id FROM item_alpha_soul "
            "WHERE role_id=? ORDER BY item_id", (ae122_role,)).fetchall()
        ae122_tables1 = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' "
            "AND name='item_alpha_soul'")]
        ae122_items1 = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id IN (?,?,?,?,?,?,?) ORDER BY item_id",
            (ae122_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_CHIP, 42001, 42002, 42004, 42005)).fetchall()
        ae122_version1 = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "0x4925 consumes one 42001/42002, rolls derived soul attrs, "
            "persists item_alpha_soul rows for sword/shield, shows them in "
            "0x4910 and stamps schema v75",
            ae122_mat_draws == [1, 1, 1, 1]
            and ae122_r1 == (
                ALPHA_EQUIP_SPIRIT_OK, ALPHA_EQUIP_SWORD, ae122_s1,
                alpha_soul_expected_attrs(ae122_s1), True)
            and ae122_r1_upd == {} and ae122_r1_del == [42001]
            and ae122_r2 == (
                ALPHA_EQUIP_SPIRIT_OK, ALPHA_EQUIP_SHIELD, ae122_s2,
                alpha_soul_expected_attrs(ae122_s2), True)
            and ae122_r2_upd == {} and ae122_r2_del == [42002]
            and ae122_rows1_done
            and ae122_by1.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_soul_id") == ae122_s1
            and ae122_by1.get(ALPHA_EQUIP_SWORD, {}).get(
                "soul_attrs") == alpha_soul_expected_attrs(ae122_s1)
            and ae122_by1.get(ALPHA_EQUIP_SHIELD, {}).get(
                "alpha_soul_id") == ae122_s2
            and ae122_by1.get(ALPHA_EQUIP_SHIELD, {}).get(
                "soul_attrs") == alpha_soul_expected_attrs(ae122_s2)
            and ae122_by1.get(ALPHA_EQUIP_CHIP, {}).get(
                "alpha_soul_id") == 0
            and ae122_by1.get(ALPHA_EQUIP_CHIP, {}).get(
                "soul_attrs") == []
            and ae122_db1 == [
                (ALPHA_EQUIP_SWORD, ae122_s1),
                (ALPHA_EQUIP_SHIELD, ae122_s2)]
            and ae122_tables1 == ["item_alpha_soul"]
            and ae122_items1 == [
                (ALPHA_EQUIP_SWORD, 1), (ALPHA_EQUIP_SHIELD, 1),
                (ALPHA_EQUIP_CHIP, 1), (42004, 1), (42005, 1)]
            and ae122_version1 == SCHEMA_VERSION,
            f"mat_draws={ae122_mat_draws} r1={ae122_r1}/"
            f"{ae122_r1_upd}/{ae122_r1_del} r2={ae122_r2}/"
            f"{ae122_r2_upd}/{ae122_r2_del} rows={ae122_rows1}/"
            f"{ae122_rows1_done} db={ae122_db1} "
            f"tables={ae122_tables1} items={ae122_items1} "
            f"version={ae122_version1}")
        ae122.close()
        server.kill()
        server.start()
        ae122_reload = login(args.port, ae122_acct)
        ae122_reload_rows, ae122_reload_done = alpha_equip_bag_list(
            ae122_reload)
        ae122_reload_by = {row["item_id"]: row
                           for row in ae122_reload_rows}
        con = sqlite3.connect(args.db)
        ae122_reload_db = con.execute(
            "SELECT item_id,alpha_soul_id FROM item_alpha_soul "
            "WHERE role_id=? ORDER BY item_id", (ae122_role,)).fetchall()
        con.close()
        failures += not step(
            "after SIGKILL sword/shield keep their rolled soul ids and "
            "derived attr rows while chip stays unsouled",
            ae122_reload_done
            and ae122_reload_by.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_soul_id") == ae122_s1
            and ae122_reload_by.get(ALPHA_EQUIP_SWORD, {}).get(
                "soul_attrs") == alpha_soul_expected_attrs(ae122_s1)
            and ae122_reload_by.get(ALPHA_EQUIP_SHIELD, {}).get(
                "alpha_soul_id") == ae122_s2
            and ae122_reload_by.get(ALPHA_EQUIP_CHIP, {}).get(
                "alpha_soul_id") == 0
            and ae122_reload_db == ae122_db1,
            f"rows={ae122_reload_rows}/{ae122_reload_done} "
            f"db={ae122_reload_db}")
        ae122_c3 = alpha_soul_candidates(42004)
        ae122_r3 = alpha_equip_spirit(
            ae122_reload, ALPHA_EQUIP_SWORD, 42004)
        ae122_r3_upd = item_counts(ae122_reload)
        ae122_r3_del = item_deletes(ae122_reload)
        drain_pushes(ae122_reload)
        ae122_s3 = ae122_c3[alpha_equip_spirit_roll(
            ae122_role, ALPHA_EQUIP_SWORD, ae122_s1, 1) % len(ae122_c3)]
        ae122_rows2, ae122_rows2_done = alpha_equip_bag_list(
            ae122_reload)
        ae122_by2 = {row["item_id"]: row for row in ae122_rows2}
        con = sqlite3.connect(args.db)
        ae122_db2 = con.execute(
            "SELECT item_id,alpha_soul_id FROM item_alpha_soul "
            "WHERE role_id=? ORDER BY item_id", (ae122_role,)).fetchall()
        ae122_items2 = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id IN (?,?,?,?,?) ORDER BY item_id",
            (ae122_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_CHIP, 42004, 42005)).fetchall()
        ae122_version2 = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "0x4925 on the reloaded sword replaces its soul with a 42004 "
            "soul, consumes the stack and persists the replacement row",
            ae122_r3 == (
                ALPHA_EQUIP_SPIRIT_OK, ALPHA_EQUIP_SWORD, ae122_s3,
                alpha_soul_expected_attrs(ae122_s3), True)
            and ae122_r3_upd == {} and ae122_r3_del == [42004]
            and ae122_rows2_done
            and ae122_by2.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_soul_id") == ae122_s3
            and ae122_by2.get(ALPHA_EQUIP_SWORD, {}).get(
                "soul_attrs") == alpha_soul_expected_attrs(ae122_s3)
            and ae122_by2.get(ALPHA_EQUIP_SHIELD, {}).get(
                "alpha_soul_id") == ae122_s2
            and ae122_db2 == [
                (ALPHA_EQUIP_SWORD, ae122_s3),
                (ALPHA_EQUIP_SHIELD, ae122_s2)]
            and ae122_items2 == [
                (ALPHA_EQUIP_SWORD, 1), (ALPHA_EQUIP_SHIELD, 1),
                (ALPHA_EQUIP_CHIP, 1), (42005, 1)]
            and ae122_version2 == SCHEMA_VERSION,
            f"r3={ae122_r3}/{ae122_r3_upd}/{ae122_r3_del} "
            f"rows={ae122_rows2}/{ae122_rows2_done} "
            f"db={ae122_db2} items={ae122_items2} "
            f"version={ae122_version2}")
        ae122_reload.close()
        server.kill()
        server.start()
        ae122_reload2 = login(args.port, ae122_acct)
        ae122_rows3, ae122_rows3_done = alpha_equip_bag_list(ae122_reload2)
        ae122_by3 = {row["item_id"]: row for row in ae122_rows3}
        con = sqlite3.connect(args.db)
        ae122_db3 = con.execute(
            "SELECT item_id,alpha_soul_id FROM item_alpha_soul "
            "WHERE role_id=? ORDER BY item_id", (ae122_role,)).fetchall()
        con.close()
        failures += not step(
            "after SIGKILL the replacement soul survives on sword while "
            "shield keeps its own row",
            ae122_rows3_done
            and ae122_by3.get(ALPHA_EQUIP_SWORD, {}).get(
                "alpha_soul_id") == ae122_s3
            and ae122_by3.get(ALPHA_EQUIP_SHIELD, {}).get(
                "alpha_soul_id") == ae122_s2
            and ae122_db3 == ae122_db2,
            f"rows={ae122_rows3}/{ae122_rows3_done} db={ae122_db3}")
        ae122_reload2.close()
        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE item_alpha_soul")
        con.execute("PRAGMA user_version=74")
        con.commit()
        con.close()
        server.start()
        ae122_mig = login(args.port, ae122_acct)
        ae122_mig_rows, ae122_mig_done = alpha_equip_bag_list(ae122_mig)
        ae122_mig_by = {row["item_id"]: row for row in ae122_mig_rows}
        con = sqlite3.connect(args.db)
        ae122_mig_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' "
            "AND name='item_alpha_soul'")]
        ae122_mig_count = con.execute(
            "SELECT COUNT(*) FROM item_alpha_soul").fetchone()[0]
        ae122_mig_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        ae122_mig_items = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id IN (?,?,?,?) ORDER BY item_id",
            (ae122_role, ALPHA_EQUIP_SWORD, ALPHA_EQUIP_SHIELD,
             ALPHA_EQUIP_CHIP, 42005)).fetchall()
        con.close()
        failures += not step(
            "a v74 database without item_alpha_soul migrates to schema v75 "
            "with an empty soul table, keeps all item rows and shows no "
            "soul in 0x4910",
            ae122_mig_version == SCHEMA_VERSION
            and ae122_mig_tables == ["item_alpha_soul"]
            and ae122_mig_count == 0
            and ae122_mig_items == [
                (ALPHA_EQUIP_SWORD, 1), (ALPHA_EQUIP_SHIELD, 1),
                (ALPHA_EQUIP_CHIP, 1), (42005, 1)]
            and ae122_mig_done
            and all(row.get("alpha_soul_id") == 0
                    and row.get("soul_attrs") == []
                    for row in ae122_mig_rows)
            and ae122_mig_by.get(ALPHA_EQUIP_SWORD, {}).get("attrs")
            == ALPHA_EQUIP_SWORD_ATTRS
            and ae122_mig_by.get(ALPHA_EQUIP_SHIELD, {}).get("attrs")
            == ALPHA_EQUIP_SHIELD_ATTRS,
            f"version={ae122_mig_version} tables={ae122_mig_tables} "
            f"count={ae122_mig_count} items={ae122_mig_items} "
            f"rows={ae122_mig_rows}/{ae122_mig_done}")
        ae122_mig.close()

        print("phase 123: M18 精灵二转升星 (0x28F8/0x28F9, schema v75)")
        ae123_acct = account + "gr123"
        ae123 = login(args.port, ae123_acct)
        ae123_role = role_snapshot(ae123)["uid"]
        con = sqlite3.connect(args.db)
        ae123_target_a = con.execute(
            "SELECT id FROM ger WHERE role_id=? ORDER BY id LIMIT 1",
            (ae123_role,)).fetchone()[0]
        con.close()
        ae123.close()
        server.stop()
        # Seed quality-20/24/25/28 targets, eligible quality-0 bodies and
        # rejection fodder straight into the DB; phase 123 then checks both
        # the live and post-restart persistence of the handler's writes.
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET gold=? WHERE id=?",
                    (20_000_000, ae123_role))
        con.execute(
            "UPDATE ger SET type_id=?, star=?, level=1, exp=0 WHERE id=?",
            (7010, 20, ae123_target_a))

        def ae123_add(ger_type: int, star: int) -> int:
            cur = con.execute(
                "INSERT INTO ger(role_id,type_id,star,level,exp) "
                "VALUES(?,?,?,1,0)", (ae123_role, ger_type, star))
            return cur.lastrowid

        ae123_target_b = ae123_add(20701, 25)   # spconst=7001
        ae123_target_c = ae123_add(7020, 24)    # transmigration segment
        ae123_target_d = ae123_add(7011, 20)    # spconst=0, no cost row
        ae123_target_low = ae123_add(5020, 5)
        ae123_food_high = ae123_add(7011, 5)
        ae123_food_light = ae123_add(27010, 0)
        ae123_food_star6 = ae123_add(6010, 0)
        ae123_foods = [ae123_add(7011, 0) for _ in range(12)]
        con.commit()
        con.close()
        server.start()
        ae123 = login(args.port, ae123_acct)

        def ae123_send(cli: "Client", target: int, foods: list[int]):
            payload = (struct.pack(">QH", target, len(foods)) +
                       b"".join(struct.pack(">Q", uid) for uid in foods))
            reply = cli.call(CMD_GER_SECOND_UP_RANK, payload)
            r = Reader(reply.payload)
            status = r.u8()
            uid = r.u64() if status == 1 else None
            return reply.cmd, status, uid, r.pos == len(r.data)

        def ae123_deletes(cli: "Client") -> list[int]:
            cli.call(CMD_VERSION)
            out: list[int] = []
            for push in cli.pushes:
                if push.cmd != 0x28BE:
                    continue
                r = Reader(push.payload)
                out.extend(r.u64() for _ in range(r.u16()))
                assert r.pos == len(r.data), "0x28be trailing bytes"
            cli.pushes.clear()
            return out

        drain_pushes(ae123)
        ae123_short = ae123_send(
            ae123, ae123_target_a, ae123_foods[:2])
        ae123_short_gold = read_gold(ae123)
        ae123_short_recs = {rec["ger_id"]: rec
                            for rec in ger_records(ae123)}
        ae123_short_del = ae123_deletes(ae123)
        failures += not step(
            "cs_ger_second_up_rank rejects a valid 7010 quality-20 request "
            "when 20M gold cannot pay the 30M cost and leaves state untouched",
            ae123_short == (
                SC_GER_SECOND_UP_RANK, 2, None, True)
            and ae123_short_gold == 20_000_000
            and ae123_short_recs.get(ae123_target_a, {}).get("star") == 20
            and all(uid in ae123_short_recs for uid in ae123_foods[:2])
            and ae123_short_del == [],
            f"reply={ae123_short} gold={ae123_short_gold} "
            f"del={ae123_short_del}")
        ae123.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET gold=? WHERE id=?",
                    (200_000_000, ae123_role))
        con.commit()
        con.close()
        server.start()
        ae123 = login(args.port, ae123_acct)
        drain_pushes(ae123)

        ae123_f0, ae123_f1 = ae123_foods[0], ae123_foods[1]
        reject_cases = [
            (9999, [ae123_f0, ae123_f1]),
            (ae123_target_low, [ae123_f0, ae123_f1]),
            (ae123_target_c, [ae123_f0, ae123_f1]),
            (ae123_target_d, [ae123_f0, ae123_f1]),
            (ae123_target_a, []),
            (ae123_target_a, [ae123_f0]),
            (ae123_target_a, ae123_foods[:3]),
            (ae123_target_a, [ae123_f0, ae123_food_high]),
            (ae123_target_a, [ae123_f0, ae123_food_light]),
            (ae123_target_a, [ae123_f0, ae123_food_star6]),
            (ae123_target_a, [ae123_f0, ae123_f0]),
            (ae123_target_a, [ae123_f0, ae123_target_a]),
            (ae123_target_a, [ae123_f0, 9999]),
        ]
        ae123_rejects = [ae123_send(ae123, target, foods)
                         for target, foods in reject_cases]
        ae123_reject_del = ae123_deletes(ae123)
        ae123_reject_recs = {rec["ger_id"]: rec
                             for rec in ger_records(ae123)}
        ae123_reject_gold = read_gold(ae123)
        failures += not step(
            "0x28f8 rejects unknown/low/q24/spconst-0 targets, empty/short/"
            "long food lists, quality/light/wrong-star/duplicate/self/missing "
            "food with status 2 and no delete or gold change",
            ae123_rejects == [
                (SC_GER_SECOND_UP_RANK, 2, None, True)
                for _ in reject_cases]
            and ae123_reject_del == []
            and ae123_reject_gold == 200_000_000
            and ae123_reject_recs.get(ae123_target_a, {}).get("star") == 20
            and ae123_reject_recs.get(ae123_target_b, {}).get("star") == 25
            and ae123_reject_recs.get(ae123_target_c, {}).get("star") == 24
            and ae123_reject_recs.get(ae123_target_d, {}).get("star") == 20
            and ae123_reject_recs.get(ae123_target_low, {}).get("star") == 5
            and all(uid in ae123_reject_recs for uid in ae123_foods),
            f"rejects={len(ae123_rejects)} del={ae123_reject_del} "
            f"gold={ae123_reject_gold}")

        ae123.pushes.clear()
        ae123_ok_a = ae123_send(ae123, ae123_target_a, ae123_foods[:2])
        ae123_del_a = ae123_deletes(ae123)
        ae123_gold_a = read_gold(ae123)
        ae123_recs_a = {rec["ger_id"]: rec for rec in ger_records(ae123)}
        con = sqlite3.connect(args.db)
        ae123_db_a = con.execute(
            "SELECT id,star FROM ger WHERE role_id=? AND id IN (?,?,?,?,?) "
            "ORDER BY id",
            (ae123_role, ae123_target_a, ae123_f0, ae123_f1,
             ae123_food_high, ae123_food_light)).fetchall()
        ae123_gold_db_a = con.execute(
            "SELECT gold FROM role WHERE id=?", (ae123_role,)).fetchone()[0]
        ae123_db_count_a = con.execute(
            "SELECT COUNT(*) FROM ger WHERE role_id=?",
            (ae123_role,)).fetchone()[0]
        con.close()
        failures += not step(
            "0x28f8 merges 7010 q20->21 with two 7011 bodies and 30M gold, "
            "pushes both 0x28be deletions + currency, and persists star/gold/"
            "row deletion under schema v75",
            ae123_ok_a == (SC_GER_SECOND_UP_RANK, 1, ae123_target_a, True)
            and ae123_del_a == [ae123_f0, ae123_f1]
            and ae123_gold_a == 170_000_000
            and ae123_recs_a.get(ae123_target_a, {}).get("star") == 21
            and ae123_f0 not in ae123_recs_a
            and ae123_f1 not in ae123_recs_a
            and ae123_recs_a.get(ae123_target_b, {}).get("star") == 25
            and ae123_recs_a.get(ae123_target_c, {}).get("star") == 24
            and ae123_recs_a.get(ae123_target_d, {}).get("star") == 20
            and ae123_db_a == [
                (ae123_target_a, 21), (ae123_food_high, 5),
                (ae123_food_light, 0)]
            and ae123_gold_db_a == 170_000_000
            and ae123_db_count_a == 18,
            f"reply={ae123_ok_a} del={ae123_del_a} gold={ae123_gold_a} "
            f"db={ae123_db_a}/{ae123_gold_db_a}/{ae123_db_count_a}")

        ae123_b_foods = ae123_foods[2:6]
        ae123.pushes.clear()
        ae123_ok_b = ae123_send(ae123, ae123_target_b, ae123_b_foods)
        ae123_del_b = ae123_deletes(ae123)
        ae123_gold_b = read_gold(ae123)
        ae123_recs_b = {rec["ger_id"]: rec for rec in ger_records(ae123)}
        con = sqlite3.connect(args.db)
        ae123_db_b = con.execute(
            "SELECT id,star FROM ger WHERE role_id=? AND id IN (?,?,?) "
            "ORDER BY id",
            (ae123_role, ae123_target_a, ae123_target_b,
             ae123_b_foods[0])).fetchall()
        ae123_gold_db_b = con.execute(
            "SELECT gold FROM role WHERE id=?", (ae123_role,)).fetchone()[0]
        ae123_db_count_b = con.execute(
            "SELECT COUNT(*) FROM ger WHERE role_id=?",
            (ae123_role,)).fetchone()[0]
        ae123_version_b = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "a second 20701 q25->26 request selects spconst=7001, consumes "
            "four bodies and 48M gold, and leaves 122M + 14 ger rows",
            ae123_ok_b == (SC_GER_SECOND_UP_RANK, 1, ae123_target_b, True)
            and ae123_del_b == ae123_b_foods
            and ae123_gold_b == 122_000_000
            and ae123_recs_b.get(ae123_target_a, {}).get("star") == 21
            and ae123_recs_b.get(ae123_target_b, {}).get("star") == 26
            and all(uid not in ae123_recs_b for uid in ae123_b_foods)
            and ae123_db_b == [
                (ae123_target_a, 21), (ae123_target_b, 26)]
            and ae123_gold_db_b == 122_000_000
            and ae123_db_count_b == 14
            and ae123_version_b == SCHEMA_VERSION,
            f"reply={ae123_ok_b} del={ae123_del_b} gold={ae123_gold_b} "
            f"db={ae123_db_b}/{ae123_gold_db_b}/{ae123_db_count_b} "
            f"version={ae123_version_b}")

        ae123.close()
        server.kill()
        server.start()
        ae123 = login(args.port, ae123_acct)
        ae123_reload_gold = read_gold(ae123)
        ae123_reload_recs = {rec["ger_id"]: rec
                             for rec in ger_records(ae123)}
        drain_pushes(ae123)
        ae123_replay = ae123_send(ae123, ae123_target_b, [])
        ae123_replay_del = ae123_deletes(ae123)
        ae123_reload_gold2 = read_gold(ae123)
        failures += not step(
            "after SIGKILL both planted stars, 122M gold and all deleted "
            "food rows survive; an empty-body replay still rejects without "
            "spending or deleting",
            ae123_reload_gold == 122_000_000
            and ae123_reload_recs.get(ae123_target_a, {}).get("star") == 21
            and ae123_reload_recs.get(ae123_target_b, {}).get("star") == 26
            and ae123_reload_recs.get(ae123_target_c, {}).get("star") == 24
            and ae123_reload_recs.get(ae123_target_d, {}).get("star") == 20
            and all(uid not in ae123_reload_recs
                    for uid in ae123_foods[:6])
            and all(uid in ae123_reload_recs
                    for uid in ae123_foods[6:])
            and ae123_replay == (
                SC_GER_SECOND_UP_RANK, 2, None, True)
            and ae123_replay_del == []
            and ae123_reload_gold2 == 122_000_000,
            f"gold={ae123_reload_gold}/{ae123_reload_gold2} "
            f"replay={ae123_replay} del={ae123_replay_del}")
        ae123.close()

        print("phase 124: M18 精灵二转换体 (0x28FC/0x28FD, schema v75)")
        ae124_acct = account + "gr124"
        ae124 = login(args.port, ae124_acct)
        ae124_role = role_snapshot(ae124)["uid"]
        con = sqlite3.connect(args.db)
        ae124_target_a = con.execute(
            "SELECT id FROM ger WHERE role_id=? ORDER BY id LIMIT 1",
            (ae124_role,)).fetchone()[0]
        con.close()
        ae124.close()
        server.stop()
        # Seed one q24 target (rankgod1=30007) with its exact 400/200/20/50
        # 二转换体 materials, one q29 target (ranksaint1=40008, left without
        # materials for the reject path), and low-quality / super-form /
        # star-5 quality-24 rejection fodder.
        con = sqlite3.connect(args.db)
        con.execute(
            "UPDATE ger SET type_id=?, star=?, level=1, exp=0 WHERE id=?",
            (7010, 24, ae124_target_a))

        def ae124_add(ger_type: int, star: int) -> int:
            cur = con.execute(
                "INSERT INTO ger(role_id,type_id,star,level,exp) "
                "VALUES(?,?,?,1,0)", (ae124_role, ger_type, star))
            return cur.lastrowid

        ae124_target_b = ae124_add(20711, 29)   # ranksaint1=40008
        ae124_target_c = ae124_add(7010, 23)    # not a transmigration gate
        ae124_target_d = ae124_add(37010, 24)   # supergeneral sub_star=1
        ae124_target_e = ae124_add(5020, 24)    # star5, rankgod1=0
        for item_id, count in ((20046, 400), (20047, 200),
                               (20048, 20), (20049, 50)):
            con.execute(
                "INSERT INTO item(role_id,item_id,count) VALUES(?,?,?) "
                "ON CONFLICT(role_id,item_id) DO UPDATE SET count=excluded.count",
                (ae124_role, item_id, count))
        ae124_gold0 = con.execute(
            "SELECT gold FROM role WHERE id=?", (ae124_role,)).fetchone()[0]
        con.commit()
        con.close()
        server.start()
        ae124 = login(args.port, ae124_acct)

        def ae124_send(cli: "Client", target: int):
            reply = cli.call(CMD_GER_SECOND_TRANSMIGRATION,
                             struct.pack(">Q", target))
            r = Reader(reply.payload)
            status = r.u8()
            return reply.cmd, status, r.pos == len(r.data)

        reject_cases = [
            struct.pack(">Q", ae124_target_c),
            struct.pack(">Q", ae124_target_d),
            struct.pack(">Q", ae124_target_e),
            struct.pack(">Q", ae124_target_b),  # q29 with no materials yet
            struct.pack(">Q", 9999),
            b"",
            struct.pack(">I", 0),
        ]
        ae124_rejects = []
        for payload in reject_cases:
            reply = ae124.call(CMD_GER_SECOND_TRANSMIGRATION, payload)
            r = Reader(reply.payload)
            ae124_rejects.append((reply.cmd, r.u8(), r.pos == len(r.data)))
        ae124_reject_upd = item_counts(ae124)
        ae124_reject_del = item_deletes(ae124)
        drain_pushes(ae124)
        con = sqlite3.connect(args.db)
        ae124_reject_items = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? AND "
            "item_id IN (20046,20047,20048,20049) ORDER BY item_id",
            (ae124_role,)).fetchall()
        ae124_reject_stars = dict(con.execute(
            "SELECT id,star FROM ger WHERE role_id=? AND id IN (?,?,?,?,?)",
            (ae124_role, ae124_target_a, ae124_target_b, ae124_target_c,
             ae124_target_d, ae124_target_e)).fetchall())
        con.close()
        failures += not step(
            "0x28fc rejects q23/q29-without-materials/super-form/star5-q24 "
            "and unknown/empty/truncated requests with status 2, no item "
            "push or consumption",
            ae124_rejects == [(SC_GER_SECOND_TRANSMIGRATION, 2, True)]
            * len(reject_cases)
            and ae124_reject_upd == {}
            and ae124_reject_del == []
            and ae124_reject_items == [(20046, 400), (20047, 200),
                                        (20048, 20), (20049, 50)]
            and ae124_reject_stars == {
                ae124_target_a: 24, ae124_target_b: 29,
                ae124_target_c: 23, ae124_target_d: 24,
                ae124_target_e: 24},
            f"rejects={len(ae124_rejects)} upd={ae124_reject_upd} "
            f"del={ae124_reject_del} items={ae124_reject_items} "
            f"stars={ae124_reject_stars}")

        ae124_ok_a = ae124_send(ae124, ae124_target_a)
        ae124_upd_a = item_counts(ae124)
        ae124_del_a = item_deletes(ae124)
        drain_pushes(ae124)
        con = sqlite3.connect(args.db)
        ae124_db_items_a = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? AND "
            "item_id IN (20046,20047,20048,20049) ORDER BY item_id",
            (ae124_role,)).fetchall()
        ae124_db_stars_a = dict(con.execute(
            "SELECT id,star FROM ger WHERE role_id=? AND id IN (?,?,?,?,?)",
            (ae124_role, ae124_target_a, ae124_target_b, ae124_target_c,
             ae124_target_d, ae124_target_e)).fetchall())
        ae124_db_gold_a = con.execute(
            "SELECT gold FROM role WHERE id=?", (ae124_role,)).fetchone()[0]
        con.close()
        failures += not step(
            "0x28fc breaks 7010 q24->25 through rankgod1=30007, consumes/deletes "
            "20046 x400 / 20047 x200 / 20048 x20 / 20049 x50, pushes 0x297b "
            "for all four and leaves gold/other stars untouched",
            ae124_ok_a == (SC_GER_SECOND_TRANSMIGRATION, 1, True)
            and ae124_upd_a == {}
            and ae124_del_a == [20046, 20047, 20048, 20049]
            and ae124_db_items_a == []
            and ae124_db_stars_a == {
                ae124_target_a: 25, ae124_target_b: 29,
                ae124_target_c: 23, ae124_target_d: 24,
                ae124_target_e: 24}
            and ae124_db_gold_a == ae124_gold0,
            f"ok={ae124_ok_a} upd={ae124_upd_a} del={ae124_del_a} "
            f"items={ae124_db_items_a} stars={ae124_db_stars_a} "
            f"gold={ae124_db_gold_a}/{ae124_gold0}")

        ae124.close()
        server.stop()
        con = sqlite3.connect(args.db)
        # Leave one extra 命之晶 (20047) so the q29 breakthrough exercises both
        # the 0x2976 remaining-count update and the three 0x297b deletions.
        for item_id, count in ((20046, 1200), (20047, 610),
                               (20048, 60), (20049, 150)):
            con.execute(
                "INSERT INTO item(role_id,item_id,count) VALUES(?,?,?) "
                "ON CONFLICT(role_id,item_id) DO UPDATE SET count=excluded.count",
                (ae124_role, item_id, count))
        con.commit()
        con.close()
        server.start()
        ae124 = login(args.port, ae124_acct)
        drain_pushes(ae124)

        ae124_ok_b = ae124_send(ae124, ae124_target_b)
        ae124_upd_b = item_counts(ae124)
        ae124_del_b = item_deletes(ae124)
        drain_pushes(ae124)
        con = sqlite3.connect(args.db)
        ae124_db_items_b = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? AND "
            "item_id IN (20046,20047,20048,20049) ORDER BY item_id",
            (ae124_role,)).fetchall()
        ae124_db_stars_b = dict(con.execute(
            "SELECT id,star FROM ger WHERE role_id=? AND id IN (?,?,?,?,?)",
            (ae124_role, ae124_target_a, ae124_target_b, ae124_target_c,
             ae124_target_d, ae124_target_e)).fetchall())
        ae124_db_gold_b = con.execute(
            "SELECT gold FROM role WHERE id=?", (ae124_role,)).fetchone()[0]
        ae124_version_b = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "0x28fc breaks 20711 q29->30 through ranksaint1=40008 with "
            "1200/600/60/150 materials, pushes 0x2976 for 10 leftover 20047 "
            "plus 0x297b for 20046/20048/20049, and keeps schema v75",
            ae124_ok_b == (SC_GER_SECOND_TRANSMIGRATION, 1, True)
            and ae124_upd_b == {20047: (0x2976, 10)}
            and ae124_del_b == [20046, 20048, 20049]
            and ae124_db_items_b == [(20047, 10)]
            and ae124_db_stars_b == {
                ae124_target_a: 25, ae124_target_b: 30,
                ae124_target_c: 23, ae124_target_d: 24,
                ae124_target_e: 24}
            and ae124_db_gold_b == ae124_gold0
            and ae124_version_b == SCHEMA_VERSION,
            f"ok={ae124_ok_b} upd={ae124_upd_b} del={ae124_del_b} "
            f"items={ae124_db_items_b} stars={ae124_db_stars_b} "
            f"gold={ae124_db_gold_b}/{ae124_gold0} version={ae124_version_b}")

        ae124.close()
        server.kill()
        server.start()
        ae124 = login(args.port, ae124_acct)
        ae124_reload_stars = {rec["ger_id"]: rec["star"]
                              for rec in ger_records(ae124)}
        drain_pushes(ae124)
        ae124_replay_a = ae124_send(ae124, ae124_target_a)
        ae124_replay_b = ae124_send(ae124, ae124_target_b)
        ae124_replay_upd = item_counts(ae124)
        ae124_replay_del = item_deletes(ae124)
        drain_pushes(ae124)
        con = sqlite3.connect(args.db)
        ae124_reload_items = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? AND "
            "item_id IN (20046,20047,20048,20049) ORDER BY item_id",
            (ae124_role,)).fetchall()
        ae124_reload_stars = dict(con.execute(
            "SELECT id,star FROM ger WHERE role_id=? AND id IN (?,?,?,?,?)",
            (ae124_role, ae124_target_a, ae124_target_b, ae124_target_c,
             ae124_target_d, ae124_target_e)).fetchall())
        ae124_reload_gold = con.execute(
            "SELECT gold FROM role WHERE id=?", (ae124_role,)).fetchone()[0]
        ae124_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "after SIGKILL q24/q29 breakthroughs (25/30), the 10 leftover "
            "20047, deleted stacks and schema v75 survive; replaying 0x28fc "
            "on either now-maximised target returns 2 without spending",
            ae124_reload_stars.get(ae124_target_a) == 25
            and ae124_reload_stars.get(ae124_target_b) == 30
            and ae124_reload_stars.get(ae124_target_c) == 23
            and ae124_reload_stars.get(ae124_target_d) == 24
            and ae124_reload_stars.get(ae124_target_e) == 24
            and {rec["ger_id"]: rec["star"] for rec in ger_records(ae124)}
            == ae124_reload_stars
            and ae124_replay_a == (SC_GER_SECOND_TRANSMIGRATION, 2, True)
            and ae124_replay_b == (SC_GER_SECOND_TRANSMIGRATION, 2, True)
            and ae124_replay_upd == {}
            and ae124_replay_del == []
            and ae124_reload_items == [(20047, 10)]
            and ae124_reload_gold == ae124_gold0
            and ae124_reload_version == SCHEMA_VERSION,
            f"stars={ae124_reload_stars} replay={ae124_replay_a}/"
            f"{ae124_replay_b} upd={ae124_replay_upd} "
            f"del={ae124_replay_del} items={ae124_reload_items} "
            f"gold={ae124_reload_gold}/{ae124_gold0} "
            f"version={ae124_reload_version}")
        ae124.close()

        # Phase 125: 普通批量升星 cs_ger_batch_uprank (0x28fa -> 0x28fb). A batch
        # of same-gestar quality-0/level<=1 bodies raises the target's quality one
        # step per body, charging xml/ger_rank coin and 20071 星之砂 (itemcost) for
        # every step crossed. Quality 9/19 special steps and super/light bodies are
        # rejected; a light target is legal. Schema is unchanged at v75.
        print("\nPhase 125: batch spirit rank-up (0x28FA -> 0x28FB, schema v75)")
        ae125_acct = "ae125_" + str(args.port)
        ae125 = login(args.port, ae125_acct)
        role_id = role_snapshot(ae125)["uid"]
        ae125.close()

        server.stop()
        con = sqlite3.connect(args.db)
        target_a = con.execute(
            "SELECT id FROM ger WHERE role_id=? ORDER BY id LIMIT 1",
            (role_id,)).fetchone()[0]
        con.execute("UPDATE role SET gold=? WHERE id=?", (1_000_000, role_id))
        con.execute(
            "UPDATE ger SET type_id=?, star=?, level=1, exp=0 WHERE id=?",
            (5010, 5, target_a))
        con.execute(
            "INSERT INTO item(role_id, item_id, count) VALUES(?,?,?) "
            "ON CONFLICT(role_id, item_id) DO UPDATE SET count=excluded.count",
            (role_id, 20071, 600))

        def ae125_add(ger_type, star, level=1):
            cur = con.execute(
                "INSERT INTO ger(role_id, type_id, star, level, exp) VALUES(?,?,?,?,0)",
                (role_id, ger_type, star, level))
            return cur.lastrowid

        target_b = ae125_add(7010, 6)
        target_c = ae125_add(27010, 5)
        target_d = ae125_add(5020, 8)
        target_e = ae125_add(5020, 9)
        target_f = ae125_add(37010, 5)
        f0 = ae125_add(5020, 0)
        f1 = ae125_add(5020, 0)
        f2 = ae125_add(5020, 0)
        f_hi = ae125_add(5020, 0, level=2)
        f_q5 = ae125_add(5020, 5)
        f_light = ae125_add(25020, 0)
        f_star6 = ae125_add(6010, 0)
        b1 = ae125_add(7011, 0)
        b2 = ae125_add(7011, 0)
        c1 = ae125_add(7011, 0)
        a9 = ae125_add(5020, 0)
        con.commit()
        con.close()

        server.start()
        ae125 = login(args.port, ae125_acct)
        drain_pushes(ae125)

        def ae125_send(cli, target, foods):
            payload = struct.pack(">QH", target, len(foods)) + b"".join(
                struct.pack(">Q", uid) for uid in foods)
            reply = cli.call(CMD_GER_BATCH_UPRANK, payload)
            r = Reader(reply.payload)
            status = r.u8()
            uid = r.u64() if status == 1 else None
            return reply.cmd, status, uid, r.pos == len(r.data)

        def ae125_deletes(cli):
            cli.call(CMD_VERSION)
            out = []
            for push in cli.pushes:
                if push.cmd != 0x28BE:
                    continue
                r = Reader(push.payload)
                for _ in range(r.u16()):
                    out.append(r.u64())
                assert r.pos == len(r.data)
            return out

        def ae125_stars():
            return {g["ger_id"]: g["star"] for g in ger_records(ae125)}

        # 1. Reject branches: crossing the q9 cap, special q9/q19, super target,
        # empty list, level>1/quality>0/light/wrong-gestar/duplicate/self/missing
        # food, and the malformed count/length tails. No frame or state may change.
        bad_cases = [
            (target_d, [f0, f1, f2]),
            (target_e, [f0]),
            (target_f, [f0]),
            (target_a, []),
            (target_a, [f0, f_hi]),
            (target_a, [f0, f_q5]),
            (target_a, [f0, f_light]),
            (target_a, [f0, f_star6]),
            (target_a, [f0, f0]),
            (target_a, [f0, target_a]),
            (target_a, [f0, 9999]),
        ]
        ae125_rejects = [ae125_send(ae125, t, foods) for t, foods in bad_cases]
        ae125_raw_rejects = []
        for payload in (
            b"",
            struct.pack(">Q", target_a),
            struct.pack(">QH", target_a, 1),
            struct.pack(">QH", target_a, 65),
        ):
            reply = ae125.call(CMD_GER_BATCH_UPRANK, payload)
            r = Reader(reply.payload)
            ae125_raw_rejects.append(
                (reply.cmd, r.u8(), r.pos == len(r.data)))
        ae125_rej_upd = item_counts(ae125)
        ae125_rej_del_item = item_deletes(ae125)
        ae125_rej_del_ger = ae125_deletes(ae125)
        ae125_rej_gold = read_gold(ae125)
        ae125_rej_stars = ae125_stars()
        ae125_rej_foods = [g["ger_id"] for g in ger_records(ae125)]
        drain_pushes(ae125)
        ae125_ok_rejects = (
            ae125_rejects == [(SC_GER_BATCH_UPRANK, 2, None, True)] * len(bad_cases)
            and ae125_raw_rejects == [(SC_GER_BATCH_UPRANK, 2, True)] * 4
            and ae125_rej_upd == {}
            and ae125_rej_del_item == []
            and ae125_rej_del_ger == []
            and ae125_rej_gold == 1_000_000
            and ae125_rej_stars[target_a] == 5
            and ae125_rej_stars[target_b] == 6
            and ae125_rej_stars[target_c] == 5
            and ae125_rej_stars[target_d] == 8
            and ae125_rej_stars[target_e] == 9
            and ae125_rej_stars[target_f] == 5
            and all(uid in ae125_rej_foods
                    for uid in (f0, f1, f2, f_hi, f_q5, f_light, f_star6, b1, b2))
        )
        failures += not step(
            "0x28fa/0x28fb rejects malformed and illegal batches without spending",
            ae125_ok_rejects,
            f"cases={ae125_rejects[:3]} raw={ae125_raw_rejects} "
            f"upd={ae125_rej_upd} del={ae125_rej_del_item}/{ae125_rej_del_ger} "
            f"gold={ae125_rej_gold} stars={ae125_rej_stars}")

        # 2. Success: target 5010 q5 + three 5020 q0 bodies -> q8. Cost is the
        # star-5 q6+q7+q8 rows: 176380+203749+231119 = 611248 coin and
        # 175+200+225 = 600 sand (the exact seeded stack, so 0x297b deletes it).
        ae125_ok_a = ae125_send(ae125, target_a, [f0, f1, f2])
        ae125_upd_a = item_counts(ae125)
        ae125_del_item_a = item_deletes(ae125)
        ae125_del_ger_a = ae125_deletes(ae125)
        ae125_gold_a = read_gold(ae125)
        ae125_recs_a = {g["ger_id"]: g["star"] for g in ger_records(ae125)}
        drain_pushes(ae125)
        con = sqlite3.connect(args.db)
        ae125_db_stars_a = dict(con.execute(
            "SELECT id, star FROM ger WHERE role_id=?", (role_id,)).fetchall())
        ae125_db_gold_a = con.execute(
            "SELECT gold FROM role WHERE id=?", (role_id,)).fetchone()[0]
        ae125_db_items_a = con.execute(
            "SELECT count FROM item WHERE role_id=? AND item_id=20071",
            (role_id,)).fetchall()
        ae125_db_version_a = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        ae125_ok_a = (
            ae125_ok_a == (SC_GER_BATCH_UPRANK, 1, target_a, True)
            and ae125_upd_a == {}
            and ae125_del_item_a == [20071]
            and ae125_del_ger_a == [f0, f1, f2]
            and ae125_gold_a == 388_752
            and ae125_recs_a[target_a] == 8
            and all(uid not in ae125_recs_a for uid in (f0, f1, f2))
            and all(uid in ae125_recs_a
                    for uid in (f_hi, f_q5, f_light, f_star6, b1, b2, c1, a9))
            and ae125_db_stars_a[target_a] == 8
            and all(uid not in ae125_db_stars_a for uid in (f0, f1, f2))
            and ae125_db_gold_a == 388_752
            and ae125_db_items_a == []
            and ae125_db_version_a == SCHEMA_VERSION
        )
        failures += not step(
            "0x28fa success q5->q8 consumes 611248 gold + 600 sand and 3 bodies, "
            "persists v75",
            ae125_ok_a,
            f"reply={ae125_ok_a} upd={ae125_upd_a} del={ae125_del_item_a}/"
            f"{ae125_del_ger_a} gold={ae125_gold_a} stars={ae125_recs_a} "
            f"db={ae125_db_stars_a} gold_db={ae125_db_gold_a} "
            f"items_db={ae125_db_items_a} v={ae125_db_version_a}")

        # 3. Resource gates after spending: B needs 10871723 coin (only 388752
        # left); A q8->q9 needs 258488 coin (available) + 250 sand (stack is gone).
        ae125_rej_b = ae125_send(ae125, target_b, [b1, b2])
        ae125_rej_a9 = ae125_send(ae125, target_a, [a9])
        ae125_gate_upd = item_counts(ae125)
        ae125_gate_del_item = item_deletes(ae125)
        ae125_gate_del_ger = ae125_deletes(ae125)
        ae125_gate_gold = read_gold(ae125)
        ae125_gate_stars = ae125_stars()
        ae125_gate_foods = [g["ger_id"] for g in ger_records(ae125)]
        drain_pushes(ae125)
        ae125_ok_gates = (
            ae125_rej_b == (SC_GER_BATCH_UPRANK, 2, None, True)
            and ae125_rej_a9 == (SC_GER_BATCH_UPRANK, 2, None, True)
            and ae125_gate_upd == {}
            and ae125_gate_del_item == []
            and ae125_gate_del_ger == []
            and ae125_gate_gold == 388_752
            and ae125_gate_stars[target_a] == 8
            and ae125_gate_stars[target_b] == 6
            and all(uid in ae125_gate_foods for uid in (b1, b2, a9))
        )
        failures += not step(
            "0x28fa rejects insufficient gold (target B) and sand (target A q9) "
            "with no spend or deletion",
            ae125_ok_gates,
            f"b={ae125_rej_b} a9={ae125_rej_a9} upd={ae125_gate_upd} "
            f"del={ae125_gate_del_item}/{ae125_gate_del_ger} "
            f"gold={ae125_gate_gold} stars={ae125_gate_stars}")

        # 4. SIGKILL reload keeps the q8 target, spent gold, removed bodies, gone
        # sand stack and v75 stamp.
        ae125.close()
        server.kill()
        server.start()
        ae125 = login(args.port, ae125_acct)
        ae125_reload_gold = read_gold(ae125)
        ae125_reload_recs = {g["ger_id"]: g["star"] for g in ger_records(ae125)}
        drain_pushes(ae125)
        con = sqlite3.connect(args.db)
        ae125_reload_db_stars = dict(con.execute(
            "SELECT id, star FROM ger WHERE role_id=?", (role_id,)).fetchall())
        ae125_reload_db_gold = con.execute(
            "SELECT gold FROM role WHERE id=?", (role_id,)).fetchone()[0]
        ae125_reload_db_items = con.execute(
            "SELECT count FROM item WHERE role_id=? AND item_id=20071",
            (role_id,)).fetchall()
        ae125_reload_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        ae125_ok_reload = (
            ae125_reload_gold == 388_752
            and ae125_reload_recs[target_a] == 8
            and all(uid not in ae125_reload_recs for uid in (f0, f1, f2))
            and ae125_reload_db_stars[target_a] == 8
            and all(uid not in ae125_reload_db_stars for uid in (f0, f1, f2))
            and ae125_reload_db_gold == 388_752
            and ae125_reload_db_items == []
            and ae125_reload_version == SCHEMA_VERSION
        )
        failures += not step(
            "SIGKILL reload retains batch q8 target, 388752 gold, deleted bodies "
            "and absent sand at v75",
            ae125_ok_reload,
            f"gold={ae125_reload_gold} stars={ae125_reload_recs} "
            f"db={ae125_reload_db_stars} gold_db={ae125_reload_db_gold} "
            f"items={ae125_reload_db_items} v={ae125_reload_version}")

        # 5. Top up gold to 20M and a 2400 sand stack: B (7010 q6 + two 7011 ->
        # q8) costs 10871723 coin / 1700 sand leaving 700 sand; then light target
        # C (27010 q5 + one 7011 -> q6) costs 4409510 coin / 700 sand, deleting
        # the stack. Gold ends 20000000-10871723-4409510 = 4718767.
        ae125.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET gold=? WHERE id=?", (20_000_000, role_id))
        con.execute(
            "INSERT INTO item(role_id, item_id, count) VALUES(?,?,?) "
            "ON CONFLICT(role_id, item_id) DO UPDATE SET count=excluded.count",
            (role_id, 20071, 2400))
        con.commit()
        con.close()
        server.start()
        ae125 = login(args.port, ae125_acct)
        drain_pushes(ae125)
        ae125_ok_b = ae125_send(ae125, target_b, [b1, b2])
        ae125_upd_b = item_counts(ae125)
        ae125_del_item_b = item_deletes(ae125)
        ae125_del_ger_b = ae125_deletes(ae125)
        ae125_gold_b = read_gold(ae125)
        drain_pushes(ae125)
        ae125_ok_c = ae125_send(ae125, target_c, [c1])
        ae125_upd_c = item_counts(ae125)
        ae125_del_item_c = item_deletes(ae125)
        ae125_del_ger_c = ae125_deletes(ae125)
        ae125_gold_c = read_gold(ae125)
        ae125_recs_c = {g["ger_id"]: g["star"] for g in ger_records(ae125)}
        drain_pushes(ae125)
        con = sqlite3.connect(args.db)
        ae125_db_stars_c = dict(con.execute(
            "SELECT id, star FROM ger WHERE role_id=?", (role_id,)).fetchall())
        ae125_db_gold_c = con.execute(
            "SELECT gold FROM role WHERE id=?", (role_id,)).fetchone()[0]
        ae125_db_items_c = con.execute(
            "SELECT count FROM item WHERE role_id=? AND item_id=20071",
            (role_id,)).fetchall()
        ae125_db_version_c = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        ae125_ok_bc = (
            ae125_ok_b == (SC_GER_BATCH_UPRANK, 1, target_b, True)
            and ae125_upd_b == {20071: (0x2976, 700)}
            and ae125_del_item_b == []
            and ae125_del_ger_b == [b1, b2]
            and ae125_gold_b == 9_128_277
            and ae125_ok_c == (SC_GER_BATCH_UPRANK, 1, target_c, True)
            and ae125_upd_c == {}
            and ae125_del_item_c == [20071]
            and ae125_del_ger_c == [c1]
            and ae125_gold_c == 4_718_767
            and ae125_recs_c[target_a] == 8
            and ae125_recs_c[target_b] == 8
            and ae125_recs_c[target_c] == 6
            and ae125_recs_c[target_d] == 8
            and ae125_recs_c[target_e] == 9
            and ae125_recs_c[target_f] == 5
            and all(uid not in ae125_recs_c for uid in (b1, b2, c1))
            and ae125_db_stars_c[target_b] == 8
            and ae125_db_stars_c[target_c] == 6
            and ae125_db_gold_c == 4_718_767
            and ae125_db_items_c == []
            and ae125_db_version_c == SCHEMA_VERSION
        )
        failures += not step(
            "0x28fa succeeds for B q6->q8 (1700 sand leaves 700 then light target "
            "C q5->q6 consumes 700) to 4718767 gold at v75",
            ae125_ok_bc,
            f"b={ae125_ok_b} upd={ae125_upd_b} del={ae125_del_item_b}/"
            f"{ae125_del_ger_b} gold={ae125_gold_b}; c={ae125_ok_c} "
            f"upd={ae125_upd_c} del={ae125_del_item_c}/{ae125_del_ger_c} "
            f"gold={ae125_gold_c} stars={ae125_recs_c} db={ae125_db_stars_c} "
            f"gold_db={ae125_db_gold_c} items={ae125_db_items_c} "
            f"v={ae125_db_version_c}")

        # 6. Final SIGKILL reload keeps B q8/C q6, 4718767 gold, gone sand, v75;
        # replaying B with its deleted bodies or C with the consumed body rejects
        # with status 2 and no spend/push.
        ae125.close()
        server.kill()
        server.start()
        ae125 = login(args.port, ae125_acct)
        ae125_final_recs = {g["ger_id"]: g["star"] for g in ger_records(ae125)}
        drain_pushes(ae125)
        ae125_replay_b = ae125_send(ae125, target_b, [b1, b2])
        ae125_replay_c = ae125_send(ae125, target_c, [c1])
        ae125_replay_upd = item_counts(ae125)
        ae125_replay_del_item = item_deletes(ae125)
        ae125_replay_del_ger = ae125_deletes(ae125)
        ae125_final_gold = read_gold(ae125)
        drain_pushes(ae125)
        con = sqlite3.connect(args.db)
        ae125_final_db_stars = dict(con.execute(
            "SELECT id, star FROM ger WHERE role_id=?", (role_id,)).fetchall())
        ae125_final_db_gold = con.execute(
            "SELECT gold FROM role WHERE id=?", (role_id,)).fetchone()[0]
        ae125_final_db_items = con.execute(
            "SELECT count FROM item WHERE role_id=? AND item_id=20071",
            (role_id,)).fetchall()
        ae125_final_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        ae125_ok_final = (
            ae125_replay_b == (SC_GER_BATCH_UPRANK, 2, None, True)
            and ae125_replay_c == (SC_GER_BATCH_UPRANK, 2, None, True)
            and ae125_replay_upd == {}
            and ae125_replay_del_item == []
            and ae125_replay_del_ger == []
            and ae125_final_gold == 4_718_767
            and ae125_final_recs[target_b] == 8
            and ae125_final_recs[target_c] == 6
            and ae125_final_db_stars[target_b] == 8
            and ae125_final_db_stars[target_c] == 6
            and ae125_final_db_gold == 4_718_767
            and ae125_final_db_items == []
            and ae125_final_version == SCHEMA_VERSION
        )
        failures += not step(
            "SIGKILL reload retains B q8/C q6 at 4718767 gold and replays reject "
            "on deleted food with no spend",
            ae125_ok_final,
            f"replay_b={ae125_replay_b} replay_c={ae125_replay_c} "
            f"upd={ae125_replay_upd} del={ae125_replay_del_item}/"
            f"{ae125_replay_del_ger} gold={ae125_final_gold} "
            f"stars={ae125_final_recs} db={ae125_final_db_stars} "
            f"gold_db={ae125_final_db_gold} items={ae125_final_db_items} "
            f"v={ae125_final_version}")
        ae125.close()

        # Phase 126: 闪光升阶 cs_pinkger_up_rank (0x35e9 -> 0x35ea). A
        # supergeneral target consumes the xml/superger_rank row selected by
        # (type, quality): coin 20007, item stacks and matching super-spirit
        # food under the evolution_more branch-tree rule. Rejects and malformed
        # payloads spend nothing; success and SIGKILL replay persist at v75.
        print("\nPhase 126: super spirit rank-up (0x35E9 -> 0x35EA, schema v75)")
        ae126_acct = "ae126_" + str(args.port)
        ae126 = login(args.port, ae126_acct)
        role_id = role_snapshot(ae126)["uid"]
        ae126.close()

        server.stop()
        con = sqlite3.connect(args.db)
        starter_uid = con.execute(
            "SELECT id FROM ger WHERE role_id=? ORDER BY id LIMIT 1",
            (role_id,)).fetchone()[0]
        con.execute("UPDATE role SET gold=? WHERE id=?",
                    (30_000_000, role_id))

        def ae126_add(ger_type, star, level=1):
            cur = con.execute(
                "INSERT INTO ger(role_id, type_id, star, level, exp) "
                "VALUES(?,?,?,?,0)",
                (role_id, ger_type, star, level))
            return cur.lastrowid

        target_a = ae126_add(37010, 3)
        target_b = ae126_add(37010, 6)
        target_c = ae126_add(37230, 6)
        f_a = ae126_add(37010, 0)
        f_b1 = ae126_add(37010, 0)
        f_b2 = ae126_add(37010, 0)
        f_wrong = ae126_add(37030, 0)
        f_high = ae126_add(37010, 0, 601)
        f_tree_a = ae126_add(37230, 2)
        f_tree_b = ae126_add(37250, 5)
        f_tree_wrong = ae126_add(37010, 0)
        dummy = ae126_add(38010, 0)
        con.execute(
            "INSERT INTO item(role_id, item_id, count) VALUES(?,?,?) "
            "ON CONFLICT(role_id, item_id) DO UPDATE SET count=excluded.count",
            (role_id, 32106, 2000))
        con.commit()
        con.close()

        server.start()
        ae126 = login(args.port, ae126_acct)
        drain_pushes(ae126)

        def ae126_send(cli, target, foods):
            payload = struct.pack(">QH", target, len(foods)) + b"".join(
                struct.pack(">Q", uid) for uid in foods)
            reply = cli.call(CMD_GER_PINKGER_UP_RANK, payload)
            r = Reader(reply.payload)
            status = r.u8()
            uid = r.u64() if status == 1 else None
            return reply.cmd, status, uid, r.pos == len(r.data)

        def ae126_deletes(cli):
            cli.call(CMD_VERSION)
            out = []
            for push in cli.pushes:
                if push.cmd != 0x28BE:
                    continue
                r = Reader(push.payload)
                for _ in range(r.u16()):
                    out.append(r.u64())
                assert r.pos == len(r.data)
            return out

        def ae126_stars(cli):
            return {g["ger_id"]: g["star"] for g in ger_records(cli)}

        bad_cases = [
            (target_a, []),
            (target_a, [f_wrong]),
            (target_a, [f_high]),
            (target_a, [target_a]),
            (target_a, [9999]),
            (target_b, [f_b1, f_b1]),
            (target_c, [f_tree_a, f_tree_wrong]),
            (9999, []),
            (starter_uid, []),
            (dummy, []),
        ]
        ae126_rejects = [ae126_send(ae126, t, foods)
                         for t, foods in bad_cases]
        ae126_raw_rejects = []
        for payload in (
            b"",
            struct.pack(">Q", target_a),
            struct.pack(">QH", target_a, 1),
            struct.pack(">QH", target_a, 65),
        ):
            reply = ae126.call(CMD_GER_PINKGER_UP_RANK, payload)
            r = Reader(reply.payload)
            ae126_raw_rejects.append(
                (reply.cmd, r.u8(), r.pos == len(r.data)))
        ae126_rej_upd = item_counts(ae126)
        ae126_rej_del_item = item_deletes(ae126)
        ae126_rej_del_ger = ae126_deletes(ae126)
        ae126_rej_gold = read_gold(ae126)
        ae126_rej_stars = ae126_stars(ae126)
        ae126_rej_ids = [g["ger_id"] for g in ger_records(ae126)]
        drain_pushes(ae126)
        ae126_rej_ok = (
            ae126_rejects == [(SC_GER_PINKGER_UP_RANK, 2, None, True)] * len(bad_cases)
            and ae126_raw_rejects == [(SC_GER_PINKGER_UP_RANK, 2, True)] * 4
            and ae126_rej_upd == {}
            and ae126_rej_del_item == []
            and ae126_rej_del_ger == []
            and ae126_rej_gold == 30_000_000
            and ae126_rej_stars[target_a] == 3
            and ae126_rej_stars[target_b] == 6
            and ae126_rej_stars[target_c] == 6
            and all(uid in ae126_rej_ids
                    for uid in (f_a, f_b1, f_b2, f_wrong, f_high,
                                f_tree_a, f_tree_b, f_tree_wrong))
        )
        failures += not step(
            "0x35e9/0x35ea rejects non-super targets, wrong/self/duplicate/"
            "level-601 food, missing items and malformed payloads without spend",
            ae126_rej_ok,
            f"cases={ae126_rejects[:3]} raw={ae126_raw_rejects} "
            f"upd={ae126_rej_upd} del={ae126_rej_del_item}/"
            f"{ae126_rej_del_ger} gold={ae126_rej_gold} "
            f"stars={ae126_rej_stars}")

        ae126_ok_a = ae126_send(ae126, target_a, [f_a])
        ae126_upd_a = item_counts(ae126)
        ae126_del_item_a = item_deletes(ae126)
        ae126_del_ger_a = ae126_deletes(ae126)
        ae126_gold_a = read_gold(ae126)
        ae126_recs_a = ae126_stars(ae126)
        drain_pushes(ae126)
        con = sqlite3.connect(args.db)
        ae126_db_stars_a = dict(con.execute(
            "SELECT id, star FROM ger WHERE role_id=?", (role_id,)).fetchall())
        ae126_db_gold_a = con.execute(
            "SELECT gold FROM role WHERE id=?", (role_id,)).fetchone()[0]
        ae126_db_item_a = con.execute(
            "SELECT count FROM item WHERE role_id=? AND item_id=32106",
            (role_id,)).fetchone()[0]
        ae126_db_version_a = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        ae126_a_ok = (
            ae126_ok_a == (SC_GER_PINKGER_UP_RANK, 1, target_a, True)
            and ae126_upd_a == {32106: (0x2976, 200)}
            and ae126_del_item_a == []
            and ae126_del_ger_a == [f_a]
            and ae126_gold_a == 5_000_000
            and ae126_recs_a[target_a] == 4
            and f_a not in ae126_recs_a
            and ae126_db_stars_a[target_a] == 4
            and f_a not in ae126_db_stars_a
            and ae126_db_gold_a == 5_000_000
            and ae126_db_item_a == 200
            and ae126_db_version_a == SCHEMA_VERSION
        )
        failures += not step(
            "0x35ea success q3->q4 consumes 25000000 gold, 1800x32106 and one "
            "37010 body, persisting v75",
            ae126_a_ok,
            f"reply={ae126_ok_a} upd={ae126_upd_a} "
            f"del={ae126_del_item_a}/{ae126_del_ger_a} "
            f"gold={ae126_gold_a} stars={ae126_recs_a} "
            f"db={ae126_db_stars_a} gold_db={ae126_db_gold_a} "
            f"item32106={ae126_db_item_a} v={ae126_db_version_a}")

        ae126.close()
        server.kill()
        server.start()
        ae126 = login(args.port, ae126_acct)
        ae126_reload_gold_a = read_gold(ae126)
        ae126_reload_stars_a = ae126_stars(ae126)
        ae126_gold_gate = ae126_send(ae126, target_a, [f_b1])
        ae126_gold_gate_upd = item_counts(ae126)
        ae126_gold_gate_del_item = item_deletes(ae126)
        ae126_gold_gate_del_ger = ae126_deletes(ae126)
        ae126_gold_gate_gold = read_gold(ae126)
        ae126_gold_gate_stars = ae126_stars(ae126)
        ae126_gold_gate_ids = [g["ger_id"] for g in ger_records(ae126)]
        drain_pushes(ae126)
        ae126_reload_ok = (
            ae126_reload_gold_a == 5_000_000
            and ae126_reload_stars_a[target_a] == 4
            and f_a not in ae126_reload_stars_a
            and ae126_gold_gate == (SC_GER_PINKGER_UP_RANK, 2, None, True)
            and ae126_gold_gate_upd == {}
            and ae126_gold_gate_del_item == []
            and ae126_gold_gate_del_ger == []
            and ae126_gold_gate_gold == 5_000_000
            and ae126_gold_gate_stars[target_a] == 4
            and f_b1 in ae126_gold_gate_ids
        )
        failures += not step(
            "SIGKILL reload retains q4, 5000000 gold and removed 37010 body; "
            "a replay step lacking gold/32106 rejects without spend",
            ae126_reload_ok,
            f"gold={ae126_reload_gold_a} stars={ae126_reload_stars_a} "
            f"gate={ae126_gold_gate} upd={ae126_gold_gate_upd} "
            f"del={ae126_gold_gate_del_item}/{ae126_gold_gate_del_ger} "
            f"gate_gold={ae126_gold_gate_gold} "
            f"gate_stars={ae126_gold_gate_stars}")

        # Top up gold and shrink 32106 to 100 so the target-A q4 step
        # (30M + 2200 dust) fails on the item gate even with enough coin.
        ae126.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET gold=? WHERE id=?",
                    (60_000_000, role_id))
        con.execute("UPDATE item SET count=100 WHERE role_id=? AND item_id=32106",
                    (role_id,))
        con.commit()
        con.close()
        server.start()
        ae126 = login(args.port, ae126_acct)
        drain_pushes(ae126)

        ae126_no_item = ae126_send(ae126, target_a, [f_b1])
        ae126_no_item_upd = item_counts(ae126)
        ae126_no_item_del_item = item_deletes(ae126)
        ae126_no_item_del_ger = ae126_deletes(ae126)
        ae126_no_item_gold = read_gold(ae126)
        ae126_no_item_stars = ae126_stars(ae126)
        ae126_no_item_ids = [g["ger_id"] for g in ger_records(ae126)]
        drain_pushes(ae126)
        ae126_item_gate = (
            ae126_no_item == (SC_GER_PINKGER_UP_RANK, 2, None, True)
            and ae126_no_item_upd == {}
            and ae126_no_item_del_item == []
            and ae126_no_item_del_ger == []
            and ae126_no_item_gold == 60_000_000
            and ae126_no_item_stars[target_a] == 4
            and f_b1 in ae126_no_item_ids
        )
        failures += not step(
            "0x35e9 rejects the q4->q5 step when 32106 is short even though "
            "gold is sufficient, without spending or deleting food",
            ae126_item_gate,
            f"reply={ae126_no_item} upd={ae126_no_item_upd} "
            f"del={ae126_no_item_del_item}/{ae126_no_item_del_ger} "
            f"gold={ae126_no_item_gold} stars={ae126_no_item_stars}")

        # Restore 32106 to 5000 and run the evolution_more branch tree: target
        # 37230 q6 accepts both a 37230 q2 and a 37250 q5 body as food.
        ae126.close()
        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE item SET count=5000 WHERE role_id=? AND item_id=32106",
                    (role_id,))
        con.commit()
        con.close()
        server.start()
        ae126 = login(args.port, ae126_acct)
        drain_pushes(ae126)

        ae126_ok_c = ae126_send(ae126, target_c, [f_tree_a, f_tree_b])
        ae126_upd_c = item_counts(ae126)
        ae126_del_item_c = item_deletes(ae126)
        ae126_del_ger_c = ae126_deletes(ae126)
        ae126_gold_c = read_gold(ae126)
        ae126_recs_c = ae126_stars(ae126)
        drain_pushes(ae126)
        con = sqlite3.connect(args.db)
        ae126_db_stars_c = dict(con.execute(
            "SELECT id, star FROM ger WHERE role_id=?", (role_id,)).fetchall())
        ae126_db_gold_c = con.execute(
            "SELECT gold FROM role WHERE id=?", (role_id,)).fetchone()[0]
        ae126_db_item_c = con.execute(
            "SELECT count FROM item WHERE role_id=? AND item_id=32106",
            (role_id,)).fetchone()[0]
        ae126_db_version_c = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        ae126_c_ok = (
            ae126_ok_c == (SC_GER_PINKGER_UP_RANK, 1, target_c, True)
            and ae126_upd_c == {32106: (0x2976, 1800)}
            and ae126_del_item_c == []
            and ae126_del_ger_c == [f_tree_a, f_tree_b]
            and ae126_gold_c == 20_000_000
            and ae126_recs_c[target_c] == 7
            and ae126_recs_c[target_a] == 4
            and f_tree_a not in ae126_recs_c
            and f_tree_b not in ae126_recs_c
            and ae126_db_stars_c[target_c] == 7
            and ae126_db_stars_c[target_a] == 4
            and f_tree_a not in ae126_db_stars_c
            and f_tree_b not in ae126_db_stars_c
            and ae126_db_gold_c == 20_000_000
            and ae126_db_item_c == 1800
            and ae126_db_version_c == SCHEMA_VERSION
        )
        failures += not step(
            "0x35ea branch-tree food accepts 37230 q2 + 37250 q5 for target "
            "37230 q6->q7, consuming 40000000 gold, 3200x32106 and both bodies",
            ae126_c_ok,
            f"reply={ae126_ok_c} upd={ae126_upd_c} "
            f"del={ae126_del_item_c}/{ae126_del_ger_c} "
            f"gold={ae126_gold_c} stars={ae126_recs_c} "
            f"db={ae126_db_stars_c} gold_db={ae126_db_gold_c} "
            f"item32106={ae126_db_item_c} v={ae126_db_version_c}")

        ae126.close()
        server.kill()
        server.start()
        ae126 = login(args.port, ae126_acct)
        ae126_final_recs = ae126_stars(ae126)
        drain_pushes(ae126)
        ae126_replay_a = ae126_send(ae126, target_a, [f_a])
        ae126_replay_c = ae126_send(ae126, target_c, [f_tree_a, f_tree_b])
        ae126_replay_upd = item_counts(ae126)
        ae126_replay_del_item = item_deletes(ae126)
        ae126_replay_del_ger = ae126_deletes(ae126)
        ae126_final_gold = read_gold(ae126)
        drain_pushes(ae126)
        con = sqlite3.connect(args.db)
        ae126_final_db_stars = dict(con.execute(
            "SELECT id, star FROM ger WHERE role_id=?", (role_id,)).fetchall())
        ae126_final_db_gold = con.execute(
            "SELECT gold FROM role WHERE id=?", (role_id,)).fetchone()[0]
        ae126_final_db_item = con.execute(
            "SELECT count FROM item WHERE role_id=? AND item_id=32106",
            (role_id,)).fetchone()[0]
        ae126_final_version = con.execute("PRAGMA user_version").fetchone()[0]
        con.close()
        ae126_final_ok = (
            ae126_replay_a == (SC_GER_PINKGER_UP_RANK, 2, None, True)
            and ae126_replay_c == (SC_GER_PINKGER_UP_RANK, 2, None, True)
            and ae126_replay_upd == {}
            and ae126_replay_del_item == []
            and ae126_replay_del_ger == []
            and ae126_final_gold == 20_000_000
            and ae126_final_recs[target_a] == 4
            and ae126_final_recs[target_c] == 7
            and ae126_final_db_stars[target_a] == 4
            and ae126_final_db_stars[target_c] == 7
            and ae126_final_db_gold == 20_000_000
            and ae126_final_db_item == 1800
            and ae126_final_version == SCHEMA_VERSION
        )
        failures += not step(
            "SIGKILL reload retains q4/q7, 20000000 gold and 1800x32106; "
            "replays with deleted food reject without spend",
            ae126_final_ok,
            f"replay_a={ae126_replay_a} replay_c={ae126_replay_c} "
            f"upd={ae126_replay_upd} del={ae126_replay_del_item}/"
            f"{ae126_replay_del_ger} gold={ae126_final_gold} "
            f"stars={ae126_final_recs} db={ae126_final_db_stars} "
            f"gold_db={ae126_final_db_gold} item32106={ae126_final_db_item} "
            f"v={ae126_final_version}")
        ae126.close()

        # Phase 127: 小百变怪换体 cs_ger2_exchange (0x47e7 -> 0x47e8). A
        # 37350 spirit converts its type in place to a supergeneral
        # sub_star=1 candidate from getSRGerListByRank(current quality); the
        # branch target 37250 requires quality > 6 from evolution_more, while
        # the base 37230 is always allowed. Formation/home guard/home cirrus
        # sources are rejected, and the conversion persists across SIGKILL.
        print("\nPhase 127: 小百变怪换体 (0x47E7 -> 0x47E8, schema v75)")
        ae127_acct = "ae127_" + str(args.port)
        ae127 = login(args.port, ae127_acct)
        role_id = role_snapshot(ae127)["uid"]
        ae127.close()

        server.stop()
        con = sqlite3.connect(args.db)
        starter_uid = con.execute(
            "SELECT id FROM ger WHERE role_id=? ORDER BY id LIMIT 1",
            (role_id,)).fetchone()[0]

        def ae127_add(ger_type, star, level=1, exp=0):
            cur = con.execute(
                "INSERT INTO ger(role_id, type_id, star, level, exp) "
                "VALUES(?,?,?,?,?)",
                (role_id, ger_type, star, level, exp))
            return cur.lastrowid

        src_base = ae127_add(37350, 5, 23, 12345)
        src_branch_locked = ae127_add(37350, 6, 17, 777)
        src_branch_ok = ae127_add(37350, 7, 19, 222)
        src_team = ae127_add(37350, 3)
        src_home = ae127_add(37350, 4)
        src_cirrus = ae127_add(37350, 4)
        con.execute(
            "INSERT INTO role_formation(role_id, pos, ger_id) VALUES(?,?,?) "
            "ON CONFLICT(role_id,pos) DO UPDATE SET ger_id=excluded.ger_id",
            (role_id, 2, src_team))
        con.execute(
            "INSERT INTO homeland(role_id, monster_uid) VALUES(?,?) "
            "ON CONFLICT(role_id) DO UPDATE SET monster_uid=excluded.monster_uid",
            (role_id, src_home))
        con.execute(
            "INSERT OR REPLACE INTO home_cirrus(role_id, cirrus_index, is_win, "
            "timestamp, ger_id, cost_type) VALUES(?,1,0,0,?,0)",
            (role_id, src_cirrus))
        con.execute("UPDATE role SET gold=12345 WHERE id=?", (role_id,))
        con.commit()
        con.close()

        server.start()
        ae127 = login(args.port, ae127_acct)
        drain_pushes(ae127)

        def ae127_send(cli, source, target):
            reply = cli.call(CMD_GER2_EXCHANGE,
                             struct.pack(">QI", source, target))
            r = Reader(reply.payload)
            status = r.u8()
            return reply.cmd, status, r.pos == len(r.data)

        def ae127_states(cli):
            return {g["ger_id"]: (g["type_id"], g["star"], g["level"],
                                  g["exp"])
                    for g in ger_records(cli)}

        bad_cases = [
            (starter_uid, 37010),         # source is not 37350
            (9999, 37010),                # unknown source uid
            (src_base, 0),                # zero target type
            (src_base, 9999),             # unknown target type
            (src_base, 5020),             # normal general row
            (src_base, 38010),            # supergeneral super_star=0
            (src_base, 47010),            # supergeneral super_star=2
            (src_base, 37350),            # 37350 is excluded from the list
            (src_branch_locked, 37250),   # branch target needs quality > 6
            (src_team, 37010),            # in role_formation
            (src_home, 37010),            # homeland guard
            (src_cirrus, 37010),          # assigned to home_cirrus
        ]
        ae127_rejects = [ae127_send(ae127, source, target)
                         for source, target in bad_cases]
        ae127_raw_rejects = []
        for payload in (
            b"",
            struct.pack(">Q", src_base),
            struct.pack(">QI", src_base, 0x00010000),
        ):
            reply = ae127.call(CMD_GER2_EXCHANGE, payload)
            r = Reader(reply.payload)
            ae127_raw_rejects.append(
                (reply.cmd, r.u8(), r.pos == len(r.data)))
        ae127_rej_adds = ger_adds(ae127)
        drain_pushes(ae127)
        ae127_rej_states = ae127_states(ae127)
        ae127_rej_gold = read_gold(ae127)
        drain_pushes(ae127)
        con = sqlite3.connect(args.db)
        ae127_rej_db = dict(con.execute(
            "SELECT id, type_id FROM ger WHERE role_id=?",
            (role_id,)).fetchall())
        con.close()
        ae127_rej_ok = (
            ae127_rejects == [(SC_GER2_EXCHANGE, 2, True)] * len(bad_cases)
            and ae127_raw_rejects == [(SC_GER2_EXCHANGE, 2, True)] * 3
            and ae127_rej_adds == []
            and ae127_rej_gold == 12345
            and ae127_rej_states[starter_uid][0] == 5020
            and ae127_rej_states[src_base] == (37350, 5, 23, 12345)
            and ae127_rej_states[src_branch_locked] == (37350, 6, 17, 777)
            and ae127_rej_states[src_branch_ok] == (37350, 7, 19, 222)
            and ae127_rej_states[src_team][0] == 37350
            and ae127_rej_states[src_home][0] == 37350
            and ae127_rej_states[src_cirrus][0] == 37350
            and all(ae127_rej_db.get(uid) == 37350
                    for uid in (src_base, src_branch_locked, src_branch_ok,
                                src_team, src_home, src_cirrus))
        )
        failures += not step(
            "0x47e7/0x47e8 rejects non-37350/unknown sources, invalid targets, "
            "quality-gated branch 37250, team/home/cirrus and malformed payloads",
            ae127_rej_ok,
            f"rejects={ae127_rejects} raw={ae127_raw_rejects} "
            f"adds={ae127_rej_adds} gold={ae127_rej_gold} "
            f"states={ {k: ae127_rej_states[k] for k in (src_base, src_branch_locked, src_branch_ok)} } "
            f"db={ae127_rej_db}")

        ae127_ok_base = ae127_send(ae127, src_base, 37010)
        ae127_base_adds = ger_adds(ae127)
        drain_pushes(ae127)
        ae127_base_states = ae127_states(ae127)
        ae127_base_gold = read_gold(ae127)
        drain_pushes(ae127)
        con = sqlite3.connect(args.db)
        ae127_base_db = con.execute(
            "SELECT type_id, star, level, exp FROM ger WHERE id=?",
            (src_base,)).fetchone()
        con.close()
        ae127_base_ok = (
            ae127_ok_base == (SC_GER2_EXCHANGE, 1, True)
            and [(g["ger_id"], g["type_id"], g["star"], g["level"], g["exp"])
                 for g in ae127_base_adds]
            == [(src_base, 37010, 5, 23, 12345)]
            and ae127_base_states[src_base] == (37010, 5, 23, 12345)
            and ae127_base_gold == 12345
            and ae127_base_db == (37010, 5, 23, 12345)
        )
        failures += not step(
            "0x47e8 converts 37350 q5->37010 in place, keeps star/level/exp, "
            "pushes sc_ger_new_list and leaves gold untouched",
            ae127_base_ok,
            f"reply={ae127_ok_base} adds={ae127_base_adds} "
            f"state={ae127_base_states.get(src_base)} "
            f"gold={ae127_base_gold} db={ae127_base_db}")

        ae127_ok_tree = ae127_send(ae127, src_branch_locked, 37230)
        ae127_tree_adds = ger_adds(ae127)
        drain_pushes(ae127)
        ae127_ok_branch = ae127_send(ae127, src_branch_ok, 37250)
        ae127_branch_adds = ger_adds(ae127)
        drain_pushes(ae127)
        ae127_final_states = ae127_states(ae127)
        ae127_final_gold = read_gold(ae127)
        drain_pushes(ae127)
        con = sqlite3.connect(args.db)
        ae127_final_db = dict(con.execute(
            "SELECT id, type_id FROM ger WHERE role_id=?",
            (role_id,)).fetchall())
        ae127_final_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        ae127_tree_ok = (
            ae127_ok_tree == (SC_GER2_EXCHANGE, 1, True)
            and [(g["ger_id"], g["type_id"], g["star"])
                 for g in ae127_tree_adds]
            == [(src_branch_locked, 37230, 6)]
            and ae127_ok_branch == (SC_GER2_EXCHANGE, 1, True)
            and [(g["ger_id"], g["type_id"], g["star"])
                 for g in ae127_branch_adds]
            == [(src_branch_ok, 37250, 7)]
            and ae127_final_states[src_branch_locked] == (37230, 6, 17, 777)
            and ae127_final_states[src_branch_ok] == (37250, 7, 19, 222)
            and ae127_final_gold == 12345
            and ae127_final_db.get(src_branch_locked) == 37230
            and ae127_final_db.get(src_branch_ok) == 37250
            and ae127_final_version == SCHEMA_VERSION
        )
        failures += not step(
            "0x47e8 allows base 37230 at q6 and branch 37250 at q7, pushing "
            "each sc_ger_new_list update and persisting both at v75",
            ae127_tree_ok,
            f"tree={ae127_ok_tree}/{ae127_tree_adds} "
            f"branch={ae127_ok_branch}/{ae127_branch_adds} "
            f"states={ {k: ae127_final_states[k] for k in (src_branch_locked, src_branch_ok)} } "
            f"db={ae127_final_db.get(src_branch_locked)}/"
            f"{ae127_final_db.get(src_branch_ok)} gold={ae127_final_gold} "
            f"v={ae127_final_version}")

        ae127.close()
        server.kill()
        server.start()
        ae127 = login(args.port, ae127_acct)
        ae127_reload_states = ae127_states(ae127)
        ae127_reload_adds = ger_adds(ae127)
        drain_pushes(ae127)
        ae127_replay_base = ae127_send(ae127, src_base, 37010)
        ae127_replay_branch = ae127_send(ae127, src_branch_ok, 37250)
        ae127_replay_tree = ae127_send(ae127, src_branch_locked, 37250)
        ae127_replay_adds = ger_adds(ae127)
        drain_pushes(ae127)
        ae127_reload_gold = read_gold(ae127)
        ae127_reload_states_after = ae127_states(ae127)
        drain_pushes(ae127)
        con = sqlite3.connect(args.db)
        ae127_reload_db = dict(con.execute(
            "SELECT id, type_id FROM ger WHERE role_id=?",
            (role_id,)).fetchall())
        ae127_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        ae127_reload_ok = (
            ae127_reload_adds == []
            and ae127_reload_states[src_base] == (37010, 5, 23, 12345)
            and ae127_reload_states[src_branch_locked] == (37230, 6, 17, 777)
            and ae127_reload_states[src_branch_ok] == (37250, 7, 19, 222)
            and ae127_reload_states[starter_uid][0] == 5020
            and ae127_reload_states[src_team][0] == 37350
            and ae127_reload_states[src_home][0] == 37350
            and ae127_reload_states[src_cirrus][0] == 37350
            and ae127_replay_base == (SC_GER2_EXCHANGE, 2, True)
            and ae127_replay_branch == (SC_GER2_EXCHANGE, 2, True)
            and ae127_replay_tree == (SC_GER2_EXCHANGE, 2, True)
            and ae127_replay_adds == []
            and ae127_reload_gold == 12345
            and ae127_reload_states_after[src_base] == (37010, 5, 23, 12345)
            and ae127_reload_states_after[src_branch_locked] == (37230, 6, 17, 777)
            and ae127_reload_states_after[src_branch_ok] == (37250, 7, 19, 222)
            and ae127_reload_db.get(src_base) == 37010
            and ae127_reload_db.get(src_branch_locked) == 37230
            and ae127_reload_db.get(src_branch_ok) == 37250
            and ae127_reload_db.get(src_team) == 37350
            and ae127_reload_db.get(src_home) == 37350
            and ae127_reload_db.get(src_cirrus) == 37350
            and ae127_reload_version == SCHEMA_VERSION
        )
        failures += not step(
            "SIGKILL reload retains converted 37010/37230/37250 types and "
            "replays reject non-37350 sources without pushes or changes",
            ae127_reload_ok,
            f"reload={ae127_reload_states} adds={ae127_reload_adds} "
            f"replays={ae127_replay_base}/{ae127_replay_branch}/"
            f"{ae127_replay_tree} replay_adds={ae127_replay_adds} "
            f"gold={ae127_reload_gold} after={ae127_reload_states_after} "
            f"db={ae127_reload_db} v={ae127_reload_version}")
        ae127.close()

        print("\nPhase 128: 水晶 (0x533A/0x5335/0x5337 -> 0x533B/0x5336/0x5338, schema v76)")
        ae128_acct = "ae128_" + str(args.port)
        ae128 = login(args.port, ae128_acct)
        role_id = role_snapshot(ae128)["uid"]
        ae128.close()

        server.stop()
        con = sqlite3.connect(args.db)
        con.execute("UPDATE role SET level=200, gold=10000000 WHERE id=?",
                    (role_id,))
        con.execute(
            "UPDATE ger SET level=1, exp=0, star=1, awake_skills='' "
            "WHERE role_id=? AND type_id=5020", (role_id,))

        def ae128_add_ger(ger_type, star, awake):
            cur = con.execute(
                "INSERT INTO ger(role_id, type_id, star, level, exp, "
                "awake_skills) VALUES(?,?,?,?,?,?)",
                (role_id, ger_type, star, 1, 0, awake))
            return cur.lastrowid

        ae128_high = ae128_add_ger(7020, 20, "3101,3301,3102,3302,3103")
        ae128_locked = ae128_add_ger(7030, 1, "")
        ae128_phys = ae128_add_ger(7010, 20, "3101,3301,3102,3302,3103")
        con.execute(
            "INSERT INTO item(role_id,item_id,count) VALUES(?1,32024,50000) "
            "ON CONFLICT(role_id,item_id) DO UPDATE SET count=50000",
            (role_id,))
        con.commit()
        con.close()

        server.start()
        ae128 = login(args.port, ae128_acct)
        drain_pushes(ae128)

        def ae128_info(cli, uid):
            reply = cli.call(CMD_GER_CRYSTAL_INFO, struct.pack(">Q", uid))
            r = Reader(reply.payload)
            status = r.u8()
            if status != 1:
                return (reply.cmd, status, None, None, [], r.pos == len(r.data))
            uid_echo = r.u64()
            physics = r.u8()
            count = r.u16()
            rows = [(r.u8(), r.u8(), r.u16(), r.u64(), r.u64())
                    for _ in range(count)]
            return (reply.cmd, status, uid_echo, physics, rows,
                    r.pos == len(r.data))

        def ae128_op(cli, cmd, ctype, amount, uid):
            reply = cli.call(cmd, struct.pack(">BQQ", ctype, amount, uid))
            r = Reader(reply.payload)
            status = r.u8()
            if status != 1:
                return (reply.cmd, status, None, None, None,
                        r.pos == len(r.data))
            selected = r.u8()
            uid_echo = r.u64()
            row = (r.u8(), r.u8(), r.u16(), r.u64(), r.u64())
            return (reply.cmd, status, selected, uid_echo, row,
                    r.pos == len(r.data))

        ae128_defaults = [(t, 1, 1, 0, 0)
                          for t in (1, 2, 3, 4, 5, 12, 7, 8, 9, 10, 11)]
        ae128_info_high = ae128_info(ae128, ae128_high)
        ae128_info_locked = ae128_info(ae128, ae128_locked)
        ae128_info_phys = ae128_info(ae128, ae128_phys)
        drain_pushes(ae128)
        ae128_info_ok = (
            ae128_info_high
            == (SC_GER_CRYSTAL_INFO, 1, ae128_high, 1, ae128_defaults, True)
            and ae128_info_locked
            == (SC_GER_CRYSTAL_INFO, 1, ae128_locked, 1,
                [(1, 1, 1, 0, 0)], True)
            and ae128_info_phys
            == (SC_GER_CRYSTAL_INFO, 1, ae128_phys, 2,
                [(t, 1, 1, 0, 0)
                 for t in (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11)], True)
        )
        failures += not step(
            "0x533b reports the unlocked prefix from star/awake/role-level "
            "gates, 11 slots with type 6/12 physics slot and all-zero state",
            ae128_info_ok,
            f"high={ae128_info_high} locked={ae128_info_locked} "
            f"phys={ae128_info_phys}")

        ae128_bad = [
            ae128_op(ae128, CMD_GER_CRYSTAL_UPLEVEL, 6, 12000, ae128_high),
            ae128_op(ae128, CMD_GER_CRYSTAL_UPLEVEL, 2, 14000, ae128_locked),
            ae128_op(ae128, CMD_GER_CRYSTAL_UPLEVEL, 1, 0, ae128_high),
            ae128_op(ae128, CMD_GER_CRYSTAL_UPLEVEL, 1, 10000001, ae128_high),
            ae128_op(ae128, CMD_GER_CRYSTAL_UPRANK, 1, 50001, ae128_high),
            ae128_op(ae128, CMD_GER_CRYSTAL_UPRANK, 1, 0, ae128_high),
            ae128_op(ae128, CMD_GER_CRYSTAL_UPRANK, 2, 100, ae128_locked),
            ae128_info(ae128, 9999),
            ae128_op(ae128, CMD_GER_CRYSTAL_UPLEVEL, 1, 12000, 9999),
        ]
        drain_pushes(ae128)
        ae128_bad_gold = read_gold(ae128)
        drain_pushes(ae128)
        ae128_bad_update = item_counts(ae128)
        ae128_bad_delete = item_deletes(ae128)
        drain_pushes(ae128)
        con = sqlite3.connect(args.db)
        ae128_bad_db = con.execute(
            "SELECT COUNT(*) FROM ger_crystal WHERE role_id=?",
            (role_id,)).fetchone()[0]
        con.close()
        ae128_bad_ok = (
            ae128_bad[:7] == [(SC_GER_CRYSTAL_UPLEVEL, 2, None, None, None,
                               True)] * 4
            + [(SC_GER_CRYSTAL_UPRANK, 2, None, None, None, True)] * 3
            and ae128_bad[7] == (SC_GER_CRYSTAL_INFO, 2, None, None, [], True)
            and ae128_bad[8] == (SC_GER_CRYSTAL_UPLEVEL, 2, None, None, None,
                                 True)
            and ae128_bad_gold == 10000000
            and ae128_bad_update == {}
            and ae128_bad_delete == []
            and ae128_bad_db == 0
        )
        failures += not step(
            "crystal uplevel/uprank reject inactive/locked slots, zero or "
            "over-budget amounts, missing gold/material and unknown uids "
            "without state or push changes",
            ae128_bad_ok,
            f"bad={ae128_bad} gold={ae128_bad_gold} "
            f"upd={ae128_bad_update} del={ae128_bad_delete} db={ae128_bad_db}")

        ae128_partial_level = ae128_op(
            ae128, CMD_GER_CRYSTAL_UPLEVEL, 2, 5000, ae128_high)
        ae128_partial_level_upd = item_counts(ae128)
        ae128_partial_level_del = item_deletes(ae128)
        drain_pushes(ae128)
        ae128_partial_level_gold = read_gold(ae128)
        drain_pushes(ae128)
        con = sqlite3.connect(args.db)
        ae128_partial_level_db = con.execute(
            "SELECT crystal_type,crystal_rank,crystal_level,level_exp,rank_exp "
            "FROM ger_crystal WHERE role_id=? AND ger_id=? AND crystal_type=2",
            (role_id, ae128_high)).fetchone()
        con.close()
        ae128_partial_level_ok = (
            ae128_partial_level
            == (SC_GER_CRYSTAL_UPLEVEL, 1, 2, ae128_high,
                (2, 1, 1, 5000, 0), True)
            and ae128_partial_level_upd == {}
            and ae128_partial_level_del == []
            and ae128_partial_level_gold == 9995000
            and ae128_partial_level_db == (2, 1, 1, 5000, 0)
        )
        failures += not step(
            "0x5336 buys 5000 level exp for type 2 with gold, keeps level 1, "
            "persists the partial exp row and pushes the gold change",
            ae128_partial_level_ok,
            f"reply={ae128_partial_level} upd={ae128_partial_level_upd} "
            f"del={ae128_partial_level_del} gold={ae128_partial_level_gold} "
            f"db={ae128_partial_level_db}")

        ae128_partial_rank = ae128_op(
            ae128, CMD_GER_CRYSTAL_UPRANK, 2, 50, ae128_high)
        ae128_partial_rank_upd = item_counts(ae128)
        ae128_partial_rank_del = item_deletes(ae128)
        drain_pushes(ae128)
        ae128_partial_rank_gold = read_gold(ae128)
        drain_pushes(ae128)
        con = sqlite3.connect(args.db)
        ae128_partial_rank_db = con.execute(
            "SELECT crystal_type,crystal_rank,crystal_level,level_exp,rank_exp "
            "FROM ger_crystal WHERE role_id=? AND ger_id=? AND crystal_type=2",
            (role_id, ae128_high)).fetchone()
        con.close()
        ae128_partial_rank_ok = (
            ae128_partial_rank
            == (SC_GER_CRYSTAL_UPRANK, 1, 2, ae128_high,
                (2, 1, 1, 5000, 50), True)
            and ae128_partial_rank_upd == {32024: (0x2976, 49950)}
            and ae128_partial_rank_del == []
            and ae128_partial_rank_gold == 9995000
            and ae128_partial_rank_db == (2, 1, 1, 5000, 50)
        )
        failures += not step(
            "0x5338 spends 50 of item 32024 for type 2 rank exp, keeps rank 1 "
            "and level exp, persists partial rank exp and pushes the stack",
            ae128_partial_rank_ok,
            f"reply={ae128_partial_rank} upd={ae128_partial_rank_upd} "
            f"del={ae128_partial_rank_del} gold={ae128_partial_rank_gold} "
            f"db={ae128_partial_rank_db}")

        ae128_seq = [
            ae128_op(ae128, CMD_GER_CRYSTAL_UPLEVEL, 1, 12000, ae128_high),
            ae128_op(ae128, CMD_GER_CRYSTAL_UPLEVEL, 1, 10000, ae128_high),
            ae128_op(ae128, CMD_GER_CRYSTAL_UPRANK, 1, 100, ae128_high),
            ae128_op(ae128, CMD_GER_CRYSTAL_UPRANK, 1, 300, ae128_high),
            ae128_op(ae128, CMD_GER_CRYSTAL_UPRANK, 1, 30500, ae128_high),
        ]
        ae128_seq_upd = item_counts(ae128)
        ae128_seq_del = item_deletes(ae128)
        drain_pushes(ae128)
        ae128_seq_gold = read_gold(ae128)
        drain_pushes(ae128)
        con = sqlite3.connect(args.db)
        ae128_seq_db = con.execute(
            "SELECT crystal_type,crystal_rank,crystal_level,level_exp,rank_exp "
            "FROM ger_crystal WHERE role_id=? AND ger_id=? AND crystal_type=1",
            (role_id, ae128_high)).fetchone()
        con.close()
        ae128_seq_ok = (
            ae128_seq == [
                (SC_GER_CRYSTAL_UPLEVEL, 1, 1, ae128_high,
                 (1, 1, 2, 0, 0), True),
                (SC_GER_CRYSTAL_UPLEVEL, 1, 1, ae128_high,
                 (1, 1, 2, 10000, 0), True),
                (SC_GER_CRYSTAL_UPRANK, 1, 1, ae128_high,
                 (1, 2, 2, 10000, 0), True),
                (SC_GER_CRYSTAL_UPRANK, 1, 1, ae128_high,
                 (1, 3, 2, 10000, 0), True),
                (SC_GER_CRYSTAL_UPRANK, 1, 1, ae128_high,
                 (1, 7, 2, 10000, 0), True),
            ]
            and ae128_seq_upd == {32024: (0x2976, 19050)}
            and ae128_seq_del == []
            and ae128_seq_gold == 9973000
            and ae128_seq_db == (1, 7, 2, 10000, 0)
        )
        failures += not step(
            "0x5336/0x5338 level type 1 to 2 with partial exp then spend "
            "100+300+30500 item 32024 to reach rank 7 while preserving level "
            "exp, persisting rank 7 and pushing item/gold totals",
            ae128_seq_ok,
            f"seq={ae128_seq} upd={ae128_seq_upd} del={ae128_seq_del} "
            f"gold={ae128_seq_gold} db={ae128_seq_db}")

        ae128.close()
        server.kill()
        server.start()
        ae128 = login(args.port, ae128_acct)
        ae128_reload_info = ae128_info(ae128, ae128_high)
        drain_pushes(ae128)
        ae128_reload_replay_rank = ae128_op(
            ae128, CMD_GER_CRYSTAL_UPRANK, 1, 100, ae128_high)
        ae128_reload_replay_level = ae128_op(
            ae128, CMD_GER_CRYSTAL_UPLEVEL, 1, 10000001, ae128_high)
        drain_pushes(ae128)
        ae128_reload_gold = read_gold(ae128)
        drain_pushes(ae128)
        ae128_reload_upd = item_counts(ae128)
        ae128_reload_del = item_deletes(ae128)
        drain_pushes(ae128)
        con = sqlite3.connect(args.db)
        ae128_reload_db = con.execute(
            "SELECT ger_id,crystal_type,crystal_rank,crystal_level,level_exp,"
            "rank_exp FROM ger_crystal WHERE role_id=? ORDER BY ger_id,"
            "crystal_type", (role_id,)).fetchall()
        ae128_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        ae128_reload_expected = [
            (ae128_high, 1, 7, 2, 10000, 0),
            (ae128_high, 2, 1, 1, 5000, 50),
        ]
        ae128_reload_ok = (
            ae128_reload_info
            == (SC_GER_CRYSTAL_INFO, 1, ae128_high, 1,
                [(1, 7, 2, 10000, 0), (2, 1, 1, 5000, 50)]
                + [(t, 1, 1, 0, 0)
                   for t in (3, 4, 5, 12, 7, 8, 9, 10, 11)], True)
            and ae128_reload_replay_rank
            == (SC_GER_CRYSTAL_UPRANK, 2, None, None, None, True)
            and ae128_reload_replay_level
            == (SC_GER_CRYSTAL_UPLEVEL, 2, None, None, None, True)
            and ae128_reload_gold == 9973000
            and ae128_reload_upd == {}
            and ae128_reload_del == []
            and ae128_reload_db == ae128_reload_expected
            and ae128_reload_version == SCHEMA_VERSION
        )
        failures += not step(
            "SIGKILL reload retains partial level/rank exp and rank-7 type 1 "
            "state, and replays at capped rank or over budget reject without "
            "gold/item/state changes",
            ae128_reload_ok,
            f"info={ae128_reload_info} replays={ae128_reload_replay_rank}/"
            f"{ae128_reload_replay_level} gold={ae128_reload_gold} "
            f"upd={ae128_reload_upd} del={ae128_reload_del} "
            f"db={ae128_reload_db} v={ae128_reload_version}")
        ae128.close()

        print("\nPhase 129: 灵源装备额外属性 (0x60ED -> 0x60EE, schema v77)")
        ae129_acct = "ae129_" + str(args.port)
        ae129 = login(args.port, ae129_acct)
        ae129_role = role_snapshot(ae129)["uid"]
        ae129.close()
        server.stop()

        con = sqlite3.connect(args.db)
        ae129_version0 = con.execute(
            "PRAGMA user_version").fetchone()[0]
        ae129_tables0 = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' "
            "AND name='item_soul_attr'")]
        ae129_starter = con.execute(
            "SELECT id FROM ger WHERE role_id=? ORDER BY id LIMIT 1",
            (ae129_role,)).fetchone()[0]
        for item_id in (7124, 7125, 7126, 7127):
            con.execute(
                "INSERT INTO item(role_id,item_id,count) VALUES(?,?,1) "
                "ON CONFLICT(role_id,item_id) DO UPDATE SET count=1",
                (ae129_role, item_id))
        ae129_seed_attrs = [
            (7124, 1, 2, 100), (7124, 2, 63, 50),
            (7124, 3, 2, 25), (7124, 6, 3, 500),
            (7125, 1, 2, 200), (7125, 2, 64, 30),
            (7125, 5, 3, 100),
            (7126, 1, 2, 999),
            (7127, 1, 2, 777),
        ]
        con.executemany(
            "INSERT INTO item_soul_attr(role_id,item_id,slot,"
            "attr_type,attr_value) VALUES(?,?,?,?,?)",
            [(ae129_role, item_id, slot, attr_type, value)
             for item_id, slot, attr_type, value in ae129_seed_attrs])
        con.executemany(
            "INSERT INTO item_equip(role_id,item_id,ger_id,pos) "
            "VALUES(?,?,1000,?)",
            [(ae129_role, 7124, 111), (ae129_role, 7125, 112),
             (ae129_role, 7127, 121)])
        con.commit()
        con.close()

        server.start()
        ae129 = login(args.port, ae129_acct)
        drain_pushes(ae129)

        def ae129_bag_attrs(cli):
            reply = cli.call(CMD_ITEM_BAG)
            r = Reader(reply.payload)
            r.u16(); r.u16()
            out = {}
            for _ in range(r.u16()):
                r.u64()
                item_id = r.u16(); r.u16(); r.u8(); r.u32()
                r.u32(); r.u32(); r.u8(); r.u8(); r.u8(); r.u16()
                attrs = [(r.u8(), r.u8(), r.u32())
                         for _ in range(r.u16())]
                for _ in range(r.u16()):
                    r.u16(); r.u64()
                r.u16(); r.u16(); r.u64()
                out.setdefault(item_id, []).extend(attrs)
            assert r.pos == len(r.data), "sc_item_bag trailing bytes"
            return out

        def ae129_equip_attrs(cli):
            reply = cli.call(0x296C)
            assert reply.cmd == 0x296D, hex(reply.cmd)
            r = Reader(reply.payload)
            out = {}
            for _ in range(r.u16()):
                r.u64()
                item_id = r.u16(); r.u16(); r.u8()
                ger_id = r.u64(); pos = r.u8()
                r.u32(); r.u32(); r.u8(); r.u8(); r.u8(); r.u16()
                attrs = [(r.u8(), r.u8(), r.u32())
                         for _ in range(r.u16())]
                r.u16(); r.u16(); r.u64()
                out[item_id] = (ger_id, pos, attrs)
            assert r.pos == len(r.data), "sc_item_equip trailing bytes"
            return out

        def ae129_extra(cli, target, src):
            reply = cli.call(CMD_SOUL_EQUIP_EXTRA_Z_ATTR,
                             struct.pack(">QB", target, src))
            assert reply.cmd == SC_SOUL_EQUIP_EXTRA_Z_ATTR, hex(reply.cmd)
            r = Reader(reply.payload)
            src_echo = r.u8()
            target_echo = r.u64()
            rows = [(r.u8(), r.u8(), r.u32())
                    for _ in range(r.u16())]
            return (reply.cmd, src_echo, target_echo, rows,
                    r.pos == len(r.data))

        ae129_want_attrs = {
            7124: [(1, 2, 100), (2, 63, 50), (3, 2, 25),
                   (6, 3, 500)],
            7125: [(1, 2, 200), (2, 64, 30), (5, 3, 100)],
            7126: [(1, 2, 999)],
            7127: [(1, 2, 777)],
        }
        ae129_bag = ae129_bag_attrs(ae129)
        ae129_equips = ae129_equip_attrs(ae129)
        failures += not step(
            "schema v77 creates item_soul_attr and Type 115..118 item/equip "
            "records carry their six-slot word rows",
            ae129_version0 == SCHEMA_VERSION
            and ae129_tables0 == ["item_soul_attr"]
            and all(ae129_bag.get(item_id) == attrs
                    for item_id, attrs in ae129_want_attrs.items())
            and all(ae129_equips.get(item_id) == expected
                    for item_id, expected in {
                        7124: (1000, 111, ae129_want_attrs[7124]),
                        7125: (1000, 112, ae129_want_attrs[7125]),
                        7127: (1000, 121, ae129_want_attrs[7127]),
                    }.items())
            and 7126 not in ae129_equips,
            f"version={ae129_version0} tables={ae129_tables0} "
            f"bag={ {k: ae129_bag.get(k) for k in ae129_want_attrs} } "
            f"equips={ae129_equips}")

        ae129_want_extra = [
            (0, 2, 325), (0, 3, 600), (0, 63, 50), (0, 64, 30)
        ]
        ae129_ger_extra = ae129_extra(
            ae129, ae129_starter, 1)
        ae129_trainer_extra = ae129_extra(ae129, 1000, 1)
        ae129_world_extra = ae129_extra(ae129, ae129_starter, 2)
        ae129_gold0 = read_gold(ae129)
        ae129_bad_extra = [
            ae129_extra(ae129, 9999, 1),
            ae129_extra(ae129, ae129_starter, 3),
        ]
        ae129_malformed = []
        for payload in (b"", struct.pack(">Q", ae129_starter)):
            reply = ae129.call(CMD_SOUL_EQUIP_EXTRA_Z_ATTR, payload)
            r = Reader(reply.payload)
            ae129_malformed.append((
                reply.cmd, r.u8(), r.u64(), r.u16(),
                r.pos == len(r.data)))
        drain_pushes(ae129)
        ae129_push_counts = item_counts(ae129)
        ae129_push_deletes = item_deletes(ae129)
        ae129_gold1 = read_gold(ae129)
        con = sqlite3.connect(args.db)
        ae129_db1 = con.execute(
            "SELECT item_id,slot,attr_type,attr_value FROM item_soul_attr "
            "WHERE role_id=? ORDER BY item_id,slot", (ae129_role,)).fetchall()
        con.close()
        failures += not step(
            "0x60EE sums the equipped 111/112 soul-equip words by server attr "
            "(2=325, 3=600, 63=50, 64=30), excludes bag/121 items and echoes "
            "unknown/invalid/malformed requests without push or DB changes",
            ae129_ger_extra
            == (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 1, ae129_starter,
                ae129_want_extra, True)
            and ae129_trainer_extra
            == (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 1, 1000,
                ae129_want_extra, True)
            and ae129_world_extra
            == (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 2, ae129_starter,
                ae129_want_extra, True)
            and ae129_bad_extra == [
                (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 1, 9999, [], True),
                (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 3, ae129_starter, [], True),
            ]
            and ae129_malformed == [
                (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 0, 0, 0, True),
                (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 0, 0, 0, True),
            ]
            and ae129_gold0 == ae129_gold1
            and ae129_push_counts == {}
            and ae129_push_deletes == []
            and ae129_db1 == sorted(
                (item_id, slot, attr_type, value)
                for item_id, slot, attr_type, value in ae129_seed_attrs),
            f"ger={ae129_ger_extra} trainer={ae129_trainer_extra} "
            f"world={ae129_world_extra} bad={ae129_bad_extra} "
            f"malformed={ae129_malformed} gold={ae129_gold0}->{ae129_gold1} "
            f"counts={ae129_push_counts} dels={ae129_push_deletes} "
            f"db={ae129_db1}")

        ae129.close()
        server.kill()
        server.start()
        ae129_reload = login(args.port, ae129_acct)
        drain_pushes(ae129_reload)
        ae129_reload_extra = ae129_extra(
            ae129_reload, ae129_starter, 1)
        ae129_reload_trainer = ae129_extra(ae129_reload, 1000, 1)
        ae129_reload_world = ae129_extra(
            ae129_reload, ae129_starter, 2)
        ae129_reload_bag = ae129_bag_attrs(ae129_reload)
        ae129_reload_equips = ae129_equip_attrs(ae129_reload)
        drain_pushes(ae129_reload)
        con = sqlite3.connect(args.db)
        ae129_reload_db = con.execute(
            "SELECT item_id,slot,attr_type,attr_value FROM item_soul_attr "
            "WHERE role_id=? ORDER BY item_id,slot", (ae129_role,)).fetchall()
        ae129_reload_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "SIGKILL reload keeps the 0x60EE aggregate, bag/equip word rows "
            "and item_soul_attr rows on schema v77",
            ae129_reload_extra
            == (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 1, ae129_starter,
                ae129_want_extra, True)
            and ae129_reload_trainer
            == (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 1, 1000,
                ae129_want_extra, True)
            and ae129_reload_world
            == (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 2, ae129_starter,
                ae129_want_extra, True)
            and all(ae129_reload_bag.get(item_id) == attrs
                    for item_id, attrs in ae129_want_attrs.items())
            and ae129_reload_equips == ae129_equips
            and ae129_reload_db == ae129_db1
            and ae129_reload_version == SCHEMA_VERSION,
            f"ger={ae129_reload_extra} trainer={ae129_reload_trainer} "
            f"world={ae129_reload_world} equips={ae129_reload_equips} "
            f"db={ae129_reload_db} v={ae129_reload_version}")
        ae129_reload.close()

        server.kill()
        con = sqlite3.connect(args.db)
        con.execute("DROP TABLE item_soul_attr")
        con.execute("PRAGMA user_version=76")
        con.commit()
        con.close()
        server.start()
        ae129_mig = login(args.port, ae129_acct)
        drain_pushes(ae129_mig)
        ae129_mig_extra = ae129_extra(ae129_mig, ae129_starter, 1)
        ae129_mig_bag = ae129_bag_attrs(ae129_mig)
        drain_pushes(ae129_mig)
        con = sqlite3.connect(args.db)
        ae129_mig_tables = [row[0] for row in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' "
            "AND name='item_soul_attr'")]
        ae129_mig_count = con.execute(
            "SELECT COUNT(*) FROM item_soul_attr").fetchone()[0]
        ae129_mig_items = con.execute(
            "SELECT item_id,count FROM item WHERE role_id=? "
            "AND item_id IN (7124,7125,7126,7127) ORDER BY item_id",
            (ae129_role,)).fetchall()
        ae129_mig_equips = con.execute(
            "SELECT item_id,ger_id,pos FROM item_equip WHERE role_id=? "
            "AND item_id IN (7124,7125,7126,7127) ORDER BY item_id",
            (ae129_role,)).fetchall()
        ae129_mig_version = con.execute(
            "PRAGMA user_version").fetchone()[0]
        con.close()
        failures += not step(
            "a v76 database without item_soul_attr migrates to schema v77 "
            "with an empty soul table while keeping items/equips and showing "
            "zero extra attrs",
            ae129_mig_version == SCHEMA_VERSION
            and ae129_mig_tables == ["item_soul_attr"]
            and ae129_mig_count == 0
            and ae129_mig_items == [(7124, 1), (7125, 1), (7126, 1),
                                    (7127, 1)]
            and ae129_mig_equips == [(7124, 1000, 111),
                                     (7125, 1000, 112),
                                     (7127, 1000, 121)]
            and ae129_mig_extra
            == (SC_SOUL_EQUIP_EXTRA_Z_ATTR, 1, ae129_starter, [], True)
            and all(ae129_mig_bag.get(item_id) == []
                    for item_id in (7124, 7125, 7126, 7127)),
            f"version={ae129_mig_version} tables={ae129_mig_tables} "
            f"count={ae129_mig_count} items={ae129_mig_items} "
            f"equips={ae129_mig_equips} extra={ae129_mig_extra} "
            f"bag={ {k: ae129_mig_bag.get(k) for k in ae129_want_attrs} }")
        ae129_mig.close()

    finally:
        server.stop()

    print(f"\n{'ALL CHECKS PASSED' if failures == 0 else str(failures) + ' CHECK(S) FAILED'}")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
