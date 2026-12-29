# M7 · 持久化规格（唯一权威）

> 本文把 M7 定死：要做到什么、怎么算过、怎么验。**动手前先读这一份**。
> 现状、环境与维护规则见 `HANDOFF.md`；各模块的迁移/功能证据见对应 `M*.md`。

## 目标

1. 关服/重启/进程被杀，**玩家看到的状态不倒退**：等级、经验、金币、钻石、
   能量、最高关卡、精灵、背包、装备位置、世界BOSS 榜单与领奖标记。
2. 每条**改变状态**的请求在应答前落库，不依赖定时存档。
3. 下线期间**该长的东西照常长**（能量恢复、赛季倒计时）。
4. 赛季翻篇后「前回战报」仍能看上一届榜单。
5. 新加字段能安全升级旧库（迁移），不用删库重来。

非目标（留给后面的里程碑）：跨服/排行、交易审计、多角色、备份轮转。

## 现状盘点

| 表 | 关键列 | 谁写 | 谁验 |
|---|---|---|---|
| `account` | name / token | 登录、注册 | vertical_slice |
| `role` | level, exp, gold, diamond, energy, highest_stage | 各 handler + 1 Hz 自动存档 | persistence_check 阶段 2/5 |
| `ger` | type_id, star, level, exp | `SaveRole` 事务内 | vertical_slice / 阶段 5 |
| `ger`.**enormous_exp/enormous_level/enormous_skin** (v72) | `enormous_exp` u64、`enormous_level` u32、`enormous_skin` u8，默认 0 | M41 切片 30 `cs_alphaGer_up_enormous_exp 0x48C7` 成功后扣材料、写三列并 `SaveRole`，失败全量回滚；`LoadGers` 钳制负值，`SaveGers` 写三列；`WriteGerAlphaSnapshot`/`0x48B0` 输出真实值；v71→v72 用 `PRAGMA table_info(ger)` 条件 ADD COLUMN | 阶段 114 / v71→v72 fixture |
| `item` | item_id, count | `SaveRole` 事务内 | 阶段 5 |
| `battle_log` | stage_id, seed, win | `OnBattleChallenge` | vertical_slice（回放） |
| `world_boss` | role_id, name, damage, claimed | 打架、领奖 | 阶段 1–4 |
| `world_boss_season` | end_time, last_hitter_role_id, **boss_type / boss_level / max_hp / duration / reward_gold** | 开服、打架、翻篇 | 阶段 2–4、9 |
| `role`.**energy_updated_at** | unix 秒，0 = 从未记 | 登录、每次 tick、扣能量 | 阶段 6（迁移默认 0）/ 阶段 7（离线补）|
| `dojang_clear` (v13) | role_id, chapter_id | `OnDojangFight` 胜利 | 阶段 11 |
| `dojang_daily` (v14) | day (YYYYMMDD), sweeps_used, bought | `OnDojangHarvest` / `OnDojangBuy` | 阶段 12/13 |
| `role`.**guide_state** (v15) | 客户端自报的引导标记（189 = 跳过）| `OnRoleLogGuideState` / `OnRoleSetGuideState` | 阶段 14 |
| `role`.**pvp_rank / pvp_best_rank** (v16) | 竞技场当前排名 / 历史最高 | `OnPvpFight` + `SaveRole` | 阶段 15/16 |
| `role`.**pvp_day / pvp_used** (v17) | 竞技场每日次数（15/天，跨天归零）| `ConsumeArenaFight` + `SaveRole` | 阶段 16 |
| `role`.**badge / pvp_point** (v18) | 徽章 / 竞技场奖章 | `GrantRewards`、`OnPvpFight` | 阶段 16/17/18 |
| `role`.**nanm_buff_percent** (v19) | 勇气鼓舞百分比，赛季翻篇清零 | `OnNanmBuff`、`RollNanmSeasonIfDue` | 阶段 20 |
| `daily_sign` (v20) | role_id, day (本地 YYYYMMDD) | `OnDSignSign` + `SaveRole` | 阶段 21 |
| `dsign_progress` / `dsign_month` (v21) | 7 天箱计数器 + 已领月份 | `OnDSignGetSevenReward` / `OnDSignGetMonReward` / `OnDSignMarkMon` | 阶段 23–26 |
| `task` (v22) | role_id, task_id, status（4 = 已领取）, value | `OnTaskOperate`（只存已领的行；含 type 3 成就，114 复用该表不新增 schema）+ `SaveRole` | 阶段 27 / 64 |
| `dragon` (v31) | role_id, day, plane_level, battles_used, bought, box_opened, sign, attack, damage, punish_until | 0x3a0d 报名 / 0x3a21 取消 / 0x3a1f 买次数 / 0x3a18 打岛 / 0x3a1c 开箱 / 0x3a12 进图自动报名写 `sign=1` + `DragonToday` 的跨天重置，都走 `SaveRole` 同一事务 | 阶段 39–40 |
| `dragon_island` (v32) | targ_id, max_hp, now_hp（**全场共享**，没有 role_id） | 打一次岛就 upsert 那一行（`SaveDragonIsland`）；没有行 = 满血 | 阶段 40 |
| `karos` (v34, **v40**, **v41**) | role_id, day, battles_used, bought, sign, attack, damage, mine, mine_until, **plane_level**（镜像 `xml/item/megaaircraft` 模板 id，默认 1）, **special_display_type**（选中的展示飞机模板 id，默认 0） | 0x39d1 报名 / 0x39e8 打矿 / 0x39d5 买次数 / 0x39ff 取消 / 0x39d3 升级飞机（扣 `updateneed` 后推进 `plane_level`）/ 0x3a06 选展示飞机 / 0x3a31 解锁 `karos_plane` + `KarosToday` 跨天重置，都走 `SaveRole` | 阶段 43 / 51 / 51b |
| `karos_plane` (v41) | role_id, plane_id, valid_time（`-1` 永久 / unix 秒到期） | 0x3a31 解锁限时/永久飞机；`PushKarosPlaneState` 清理过期行并推 `0x3a33` | 阶段 51b |
| `plane_equip` (v42) | role_id, plane_id, slot (1..4), item_id (Type-105 道具 id)；PK (role_id, plane_id, slot) | 0x5b05 装备/移动（同槽幂等、先清同道具其他槽）、0x5b07 卸下、0x5b0b 信息帧（清理失效行）修改后 `SaveRole`；0x5b09 只读加载返回槽位 pos；仅模板 6..55（有 `plane_equip_sign` 行）可装 | 阶段 51c / 108 |
| `plane_skill_cd` (v43) | role_id, skill_id, use_time（unix 秒冷却截止）；PK (role_id, skill_id) | 0x3a08 成功写 `KarosState::plane_skill_cd[skill_id]` + `SaveRole`；`KarosSkillRows` 清理过期行并置 `karos_dirty`，`PushKarosSelf`/`OnKarosSelf` 落库；按 skill id 键，重连/解锁顺序变化不串冷却 | 阶段 51d |
| `maintask_claim` (v44) | role_id, task_id；PK (role_id, task_id) | 成长主线任务 0x4013 成功写 `Role::maintask_claims` + `maintask_claims_dirty`，`GrantRewards` 后 `SaveRole`；`LoadMaintaskClaims`/`SaveMaintaskClaims` 只存已领 id（当前行 = `xml/maintasks` 第一个未领行） | 阶段 53 |
| `dsign_lottery` (v45) | role_id, chips, pool_lv, pool_draws, draw_day, pool_left | 新签到切片 4：0x4212 抽奖池 / 0x4214 老虎机 / 0x4216 筹码兑换成功后置 `Role::dsign_lottery_dirty` 并走 `SaveRole` 同事务 upsert；`LoadRoleByAccount` 读回；`dsign_pool_lv` 默认 1、每抽 3 次升级 | 阶段 55 |
| `role`.**ticket** (v46) | 点券余额（u32，默认 0） | M27 传奇扭蛋 0x2EFE 扣 280/2800 后 `SaveRole`；`LoadRoleByAccount`/`LoadRoleById` 读回，`sc_role_info` 字段 53 与 `sc_role_update_ticket 0x27B3` 推送 | 阶段 56 |
| `legacy_sign` / `legacy_sign_sum` (v47) | 旧签到每角色每月 `month, signed_days, last_day`；已领累计档位 `threshold`（PK role_id/month[/threshold]） | 113 旧签到 `cs_sign_reward 0x50E0` type1/type2 成功后 `SaveRole` 同事务 upsert；`LoadLegacySign` 读最新 month 行及该月 thresholds | 阶段 57 |
| `shop_refresh` (v48) | role_id, shop_id, refresh_sec（6666/50000 刷新到期 unix 秒）；PK (role_id, shop_id) | 109 `cs_shop_refresh` 成功写 `Role::shop_refresh_sec` + dirty，`SaveShopState` 同事务 upsert；`LoadShopState` 读回；`cs_shop_encounter` 首次建立到期时间也标 dirty | 阶段 58 |
| `shop_limit_use` (v48) | role_id, shop_id (1..4 公会限购档), use_times；PK (role_id, shop_id) | 109 `cs_shop_family_lilmit_buy` 成功 incremented `Role::family_limit_uses`，`SaveShopState` upsert；`LoadShopState` 读回 | 阶段 58 |
| `role`.**union_coin/resolve_coin/honor/fly_stone/practiceland_point** (v48) | 五个商店专用货币字段，默认 0；`role_info` 字段 43/45/46/54/58 回填 | `cs_shop_buy` / `cs_shop_refresh` / `cs_shop_family_lilmit_buy` 扣费后 `SaveRole`；成功后分别 pre-push `0x2778/0x27D8/0x27CB/0x27B4/0x27C0` | 阶段 58 |
| `role`.**worship_task_id/worship_seq/worship_task_fought/worship_fight_reward** (v49) | 404 膜拜钻石兽的当前 type-6 任务、分配序号、已挑战标记与待领钻石奖励；默认 0 | `OnFamilyWorship`（type1/2 分配）、`OnFamilyWorshipFight`（记 fought/reward）、`OnTaskOperate`（领取清空并付奖）后 `SaveRole`；`LoadRoleBy*` 读回 | 阶段 61/76 |
| `guild`.**worship_day/worship_times/worship_reward** (v49) | 404 公会膜拜日 counters 与共享钻石奖池，默认 0；查询/操作时按 `LocalDay` 重置 | `OnFamilyWorship`（1 次膜拜 times+1/pool+5）、`OnTaskOperate` 64001（扣 pool）、`OnFamilyWorshipInfo` 跨天重置后 `SaveGuild`；`LoadGuilds` 读回 | 阶段 61 |
| `feedback` (v50) | id 自增 PK, role_id, title TEXT, content TEXT, created_at unix 秒；索引 `idx_feedback_role(role_id, created_at)` | 110 `cs_role_suggest` 受理后 `SaveFeedback` 插入；`LastFeedbackAt` 读该角色 `MAX(created_at)` 执行 600 秒节流（同一行也证明成功提交落在库中） | 阶段 62 |
| `homeland`.**homeland_point** / `home_task` / `home_cirrus` (v51) | `homeland_point` 家园点（`sc_role_info` 字段 51、0x279F 推送）；`home_task`(role_id,template_id,kind,quality,task_level,target_num,point,name_id,state,assignee_id,owner_role_id,role_level,timeout,finish_time,ger1..3)；`home_cirrus`(role_id,cirrus_index,is_win,timestamp,ger_id,cost_type) | 家园收尾 7 命令：0x5145 升阶扣点/20045；0x514D 开始/提交/停止任务写 home_task 与 homeland_point；0x5154/0x5156 魔藤战斗/生产/领奖写 home_cirrus；0x5159 兑换扣点发 20045；均 `SaveRole` 前落库并 pre-push `0x279F`/`0x5142`/道具帧 | 阶段 63 |
| `item_equip` (v52) | role_id, item_id, ger_id, pos；PK `(role_id,item_id)` + `UNIQUE(role_id,ger_id,pos)` | M41 装备升装 `0x2973`（覆盖同槽旧件/同件移动）与降装 `0x2971`（按 gerID+pos 删除），成功后 `Role::equips_dirty` + `SaveRole` 同事务全表重写并清理失效行；`ConsumeItem` 归零同步删行 | 阶段 71 |
| `role_formation` (v53) | role_id, pos（1..8，1-based）, ger_id（0 = 故意空槽）；PK `(role_id,pos)` | M46b-3 `cs_ger_standup 0x28A7` / `cs_ger_move_pos 0x28A9` / `cs_ger_unload 0x28ED` 成功后置 `Role::formation_dirty` 并 `SaveRole` 同事务 DELETE + INSERT 8 行；`LoadRoleBy*` 读回并 `NormalizeFormation` 清理失效/重复精灵，无行时按旧 MVP 前 6 只 fallback；v52→v53 迁移按 `ger.id` 顺序 seed 前 6 槽 | 阶段 77 |
| `ger`.**awake_skills/awake_resets** (v54) | TEXT：`awake_skills` 为 5 槽逗号分隔 skill id，`awake_resets` 为 `slot:id,id;...` 的待选重铸列表，默认空串（读回 0/空） | M46f 第二阶段 `cs_awake_ger 0x5079` / `cs_awake_recast_ger 0x507B` / `cs_awake_exchange_skill 0x507D` / `cs_awake_cancel_skill 0x5080` 成功后修改 `Ger` 并 `SaveRole`；`SaveGers` 写两列（消化同名精灵同时 DELETE 失踪行），`LoadGers` 解码，`sc_ger_info` awake 行按槽输出 active skill 与候选 id；v53→v54 条件 ADD COLUMN | 阶段 78 |
| `medal` / `medal_state` / `medal_task` (v55) | `medal(id,role_id,item_id,kind,slot,ger_id,attr_value,level)` + 索引 `idx_medal_role`；`medal_state(role_id,item_id)` 图鉴已见；`medal_task(role_id,task_id)` 已领任务 | M46g `cs_medal_get 0x4D5F` / `active 0x4D64` / `wear 0x4D68` / `trans 0x4D6A` / `up 0x4D6C` / `break 0x4D6E` / `destroy 0x4D70` 成功后修改 `Role` 并 `SaveRole`；`LoadMedals`/`SaveMedals` 按缺删增量写各行、回填自增 id，`LoadMedalStates`/`SaveMedalStates` 与 `LoadMedalTasks`/`SaveMedalTasks` 同步整表；迁移用 `CREATE TABLE IF NOT EXISTS` + `CREATE INDEX IF NOT EXISTS`（v54→v55 兼容回拨 fixture） | 阶段 79 |
| `medal_progress` (v86) | `role_id` PK, `battle_damage`（u64 累计玩家方战斗伤害，0 删行） | M46g 收口：`BattleResult::player_damage` 经 `World::RecordBattleDamage` 累加，`SaveMedalProgress` 在 `SaveRole` 同事务 upsert/删行，`LoadMedalProgress` 读回；`cs_medal_get_list 0x4D5D` 对 type 17/21 换算万/亿并 cap 到 need，`cs_medal_get 0x4D5F` 未达标回 1，`0x4D61` 仅显示进度变化时推送；v85→v86 幂等 `CREATE TABLE IF NOT EXISTS`（v54 旧库 fixture 一并重建） | 阶段 79 / v85→v86 fixture |
| `role_talent` / `role_talent_meta` (v56) | `role_talent(role_id, talent_id, now_active, cooldown_until)` PK `(role_id, talent_id)`；`role_talent_meta(role_id, study_buy_times)` | M46i `cs_talent_study 0x390C` / `cs_talent_undo 0x390E` / `cs_talent_cooldown 0x3910` / `cs_role_buy_energy 0x2779` type 7 成功后修改 `Role` 并 `SaveRole`；`LoadTalents` 读回（跳过 `now_active=0` 行），`SaveTalents` 按 `talents_dirty` 整表 DELETE+INSERT 并 upsert meta；迁移用 `CREATE TABLE IF NOT EXISTS`（v55→v56 兼容回拨 fixture） | 阶段 80 |
| `role_trainer` (v57) | `role_id` PK, `trainer_id` u32, `special_id` u16 (`0` = 未选，`1001..1004` = trid 1..4；读回非法值归 0) | M46i 训练师专精 `cs_trSpecial_info 0x3B61` → `{u16 special_id,u32 trainer_id,u32 0}`、`cs_trSpecial_select 0x3B63` 接受合法 1001..1004 后写 `Role::trainer_special_id`、`cs_trSpecial_clear 0x3B65` 清零，均置 `trainer_dirty` 并 `SaveRole`；`SaveTrainer` 有值 upsert、归零则 DELETE，`LoadTrainer` 读回；迁移为幂等 `CREATE TABLE IF NOT EXISTS`（v56→v57 兼容回拨 fixture） | 阶段 83 |
| `role_mirage_team` (v58) | `role_id`, `slot` (1..7 有效), `ger_id`；PK `(role_id,slot)` | M47 幻影队伍 `cs_mirage_standup 0x4DC1` / `cs_mirage_unload 0x4DC3` / `cs_mirage_move_pos 0x4DC5` 成功后改 `Role::mirage_team[8]`、置 `mirage_team_dirty` 并 `SaveRole`；`SaveMirageTeam` 整表 DELETE+INSERT 仅写己有幻影槽，`LoadMirageTeam` 清理越界/非己有/重复值；`cs_mirage_gerlist 0x4DBD` 只读；v57→v58 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 84 |
| `role_trainer_prof` (v59) | `role_id`, `kind` (0 职业修为 / 1 战斗技能), `type`, `level`；PK `(role_id,kind,type)` | M48 `cs_trainerprof_uplevel 0x40DC` / `cs_trainerProf_battle_unlock 0x4110` / `cs_trainerProf_battle_uplevel 0x410E` 成功后改 `Role::trainer_career_levels` / `trainer_skill_levels`、置 `trainer_prof_dirty` 并 `SaveRole`；`SaveTrainerProf` 整表 DELETE+INSERT，`LoadTrainerProf` 清理非法/重复行并标脏；`cs_trainerprof_info 0x40D9` / `battle_info 0x410B` 只读；M49a/M49b 用同一等级驱动 `MakePlayerActor` 战斗被动（M49a phase 85 验证快照与回放 actor 的攻/血数值；M49b type 3..6 为运行时派生，无新表/无 schema 改动）；v58→v59 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 85 |
| `arena_replay` (v60) | `uid` 自增 PK, `role_id`（发起者审计）, `winner_name`, `loser_name`, `winner_rank`, `created_at`, `replay` BLOB | M13 13.7 `OnPvpFight` / `FightRealRival` 在回 `0x2A35` 前把同一份 `structDatas`（1v1/6v6）经 `AppendArenaReplay` 插入并裁剪到最近 8 条；`cs_pvp_get_first_eight_replays 0x2A36` → `0x2A37` 读最近 8 行，`cs_pvp_eight_replay 0x2A39` → `0x2A3A` 按 uid 读回 BLOB（未知回 2）；两个命令只读，不写角色行；v59→v60 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 16 / v59→v60 fixture |
| `role_homeboss` (v61) | `role_id` PK, `day` (YYYYMMDD), `stage` (0..14), `hp`, `reward_state`, `is_read`, `fight_used`, `buy_times` | M53 切片 2 `OnHomeBossAttack` / `OnHomeBossBuyTimes` / `OnHomeBossGetReward` 后写 `Role::homeboss` + `homeboss_dirty`，`SaveRole` 同事务 upsert；`LoadHomeBoss` 读回；`role_daily` key 28 记每日首领挑战、key 2 记买次数消耗钻石；v60→v61 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 88 / v60→v61 fixture |
| `item_level` (v62) | `role_id`, `item_id`, `level`（默认 1 隐含不存行）；PK `(role_id,item_id)` | M41 切片 2/3/4 `cs_item_reinforce 0x297C` / `cs_item_max_reinforce 0x297E` / `cs_item_auto_max_reinforce_for_ger 0x29AB` 成功后 `Role::SetItemLevel` + `item_levels_dirty` 并 `SaveRole` 同事务 DELETE+INSERT；`LoadItemLevels` 清理非法/无物品/level≤1 行并标脏；`WriteItemRecord` 输出真实 level；M41 切片 15 `cs_stone_eat 0x2992` 成功后写入按 `stone_exp`/`stone_essence_exp` 重算的 level；v61→v62 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 90 / v61→v62 fixture |
| `item_enchant` (v63) | `role_id`, `item_id`, `enchant_type` (1..8), `enchant_level` (1..20)；PK `(role_id,item_id)` | M41 切片 5 `cs_item_enchant 0x299F` 成功后 `Role::SetItemEnchant` + `item_enchants_dirty` 并 `SaveRole` 同事务 DELETE+INSERT；`LoadItemEnchants` 清理非法/无物品行并标脏；`WriteItemRecord` / `WriteEquipRecord` / `sc_item_enchant` 输出 `ItemData+0x60/+0x61`；`ConsumeItem` 归零同步删行；v62→v63 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 91 / v62→v63 fixture |
| `item_up_star` (v64) | `role_id`, `item_id`, `up_star` (1..35)；PK `(role_id,item_id)` | M41 切片 6 `cs_item_up_star 0x5B0F` 成功后 `Role::SetItemUpStar` + `item_up_stars_dirty` 并 `SaveRole` 同事务 DELETE+INSERT；`LoadItemUpStars` 清理非法/无物品行并标脏；`WriteItemRecord`/`WriteEquipRecord` 输出 `ItemData+0x64`（无存储行时 SubStar=2 仍输出 999）；`ConsumeItem` 归零同步删行；v63→v64 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 92 / v63→v64 fixture |
| `item_rank` (v65) | `role_id`, `item_id`, `item_rank` (1..100；普通升品写 1..10、完美精炼 11..15、超凡/粉装 0..100)；PK `(role_id,item_id)` | M41 切片 7 `cs_item_up_rank 0x2981` 成功后 `Role::SetItemRank` + `item_ranks_dirty` 并 `SaveRole` 同事务 DELETE+INSERT；`LoadItemRanks` 清理非法/无物品行并标脏；`WriteItemRecord`/`WriteEquipRecord` 输出 `ItemData+0x2c`（无存储行为 0；SubStar=2 黑金装备经 `cs_item_up_rank_pink` 从 0 精炼到 30）；M41 切片 16 `cs_item_eat 0x2989` 成功后写入 0..9 宝物阶；M41 切片 17 `cs_item_down_rank 0x29A4` 成功后 rank 减 1（到 0 删除行）并返还 `star+10` 装备箱；`ConsumeItem`/膜拜装备消耗归零同步删行；v64→v65 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 93 / v64→v65 fixture |
| `item_legend` (v66) | `role_id`, `item_id`, `legend_level` (1..5)；PK `(role_id,item_id)` | M41 切片 10 `cs_legend_uprank 0x29B0` 成功后 `Role::SetItemLegendLevel` + `item_legends_dirty` 并 `SaveRole` 同事务 DELETE+INSERT；`LoadItemLegends` 清理非法/无物品行并标脏；`WriteItemRecord`/`WriteEquipRecord` 输出 `ItemData+0x62`；`ConsumeItem`/膜拜装备消耗归零与传奇锻造重键同步维护；v65→v66 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 96 / v65→v66 fixture |
| `item_exp` (v67) | `role_id`, `item_id`, `item_exp` (u32，默认 0 隐含不存行)；PK `(role_id,item_id)` | M41 切片 12 `cs_item_stone_uprank 0x29A8` 成功后 `Role::SetItemExp` + `item_exps_dirty`（经验相加并在 `item_level` 写重算 level）并 `SaveRole` 同事务 DELETE+INSERT；`LoadItemExps` 清理非法/无物品行并标脏；`WriteItemRecord`/`WriteEquipRecord` 输出 `ItemData+0x5c`；`ConsumeItem` 归零与神赐锻造重键同步维护；M41 切片 16 `cs_item_eat 0x2989` 成功后写入按 `treasure_exp` 阈值封顶的 exp；M41 切片 15 `cs_stone_eat 0x2992` 成功后写入累加并封顶的 exp（目标等级由 `item_level` 同步保存）；v66→v67 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 98 / v66→v67 fixture |
| `item_rank_over_tim` (v68) | `role_id`, `item_id`, `rank_over_tim` (u32 累计经验，默认 0 隐含不存行)；PK `(role_id,item_id)` | M41 切片 14 `cs_item_up_rank_pink 0x29B6` 成功后 `Role::SetItemRankOverTim` + `item_rank_over_tims_dirty` 并 `SaveRole` 同事务 DELETE+INSERT；`LoadItemRankOverTims` 清理非法/无物品行并标脏；`WriteItemRecord`/`WriteEquipRecord` 输出 `ItemData+0x4c`；`ConsumeItem`、膜拜装备消耗及神赐/传奇/符文传奇锻造重键同步维护；v67→v68 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 100 / v67→v68 fixture |
| `item_z_attr` (v70) | `role_id`, `item_id`, `slot` (1..4), `attr_type`, `attr_value`；PK `(role_id,item_id,slot)` | M41 切片 25 `cs_zequip_confirm_attr 0x29C5` 成功后 `Role::SetItemZAttr` + `item_z_attrs_dirty` 并 `SaveRole` 同事务 DELETE+INSERT；`LoadItemZAttrs` 清理非法/无主行并标脏；`WriteItemRecord`/`WriteEquipRecord` 对 Type-95 输出 4 槽（无覆盖槽走确定性默认）；升阶时旧 itemID 覆盖迁移到 `aim_id`；v69→v70 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 111 / v69→v70 fixture |
| `item_z_refine` (v70) | `role_id`, `item_id`, `slot` (1..4), `choices` TEXT（`idx:type:value;...`）；PK `(role_id,item_id)` | M41 切片 25 `cs_zequip_refine 0x29C4` 成功后 `Role::SetZPendingRefine` + `item_z_refines_dirty` 并 `SaveRole`；`cs_zequip_confirm_attr` choice 0 清除、choice 1..N 写 `item_z_attr` 并清除；`cs_zequip_refine_attr 0x29C2` 重放待确认候选；`LoadItemZRefines` 解析校验并清理无主行；v69→v70 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 111 / v69→v70 fixture |
| `item_formation_attr` (v71) | `role_id`, `item_id`, `slot` (1..7), `attr_type`, `attr_value`；PK `(role_id,item_id,slot)` | M41 切片 26 `cs_formationequip_confirm_attr 0x46BA` 成功后 `Role::SetItemFormationAttr` + `item_formation_attrs_dirty` 并 `SaveRole` 同事务 DELETE+INSERT；`LoadItemFormationAttrs` 清理非法/无主行并标脏；`WriteItemRecord`/`WriteEquipRecord` 对 Type-106 输出 Star 条属性（无覆盖槽走 `formation_poor` 池范围确定性默认）；v70→v71 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 112 / v70→v71 fixture |
| `item_formation_refine` (v71) | `role_id`, `item_id`, `slot` (1..7), `choices` TEXT（`idx:type:value;...`）；PK `(role_id,item_id)` | M41 切片 26 `cs_formationequip_refine 0x46B9` 成功后 `Role::SetFormationPendingRefine` + `item_formation_refines_dirty` 并 `SaveRole`；`cs_formationequip_confirm_attr` choice 0 清除、choice 1..N 写 `item_formation_attr` 并清除；`cs_formationequip_refine_attr 0x46B7` 重放待确认候选；`LoadItemFormationRefines` 解析校验并清理无主行；v70→v71 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 112 / v70→v71 fixture |
| `item_alpha_diamond` (v73) | `role_id`, `equip_item_id`, `slot` (`0x2d..0x2f`), `diamond_item_id`；PK `(role_id,equip_item_id,slot)` + `UNIQUE(role_id,diamond_item_id)` | M41 切片 32 `cs_alphaEquip_inlay_diamond 0x4913` 成功后 `Role::SetAlphaEquipDiamond` + `item_alpha_diamonds_dirty` 并 `SaveRole` 同事务 DELETE+INSERT 全表；`LoadItemAlphaDiamonds` 清理越界槽位、无主/自引用/重复芯片行并标脏；`Role::ConsumeItem` 归零同步清理；`WriteAlphaEquipData`/`0x4910` 输出真实芯片行并让已镶芯片继承装备 gerID/pos；v72→v73 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 116 / v72→v73 fixture |
| `item_alpha_rank` (v74) | `role_id`, `item_id`, `alpha_rank`；PK `(role_id,item_id)` | M41 切片 36 `cs_alphaEquip_alphaRankUp 0x4920` 成功后 `Role::SetItemAlphaRank` + `item_alpha_ranks_dirty` 并 `SaveRole` 同事务 DELETE+INSERT 全表（rank 0 删行）；`LoadItemAlphaRanks` 清理非法/无主行并标脏；`Role::ConsumeItem` 归零同步删行；`WriteAlphaEquipData`/`0x4910` 输出真实 rank 与派生属性；v73→v74 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 120 / v73→v74 fixture |
| `item_alpha_soul` (v75) | `role_id`, `item_id`, `alpha_soul_id`；PK `(role_id,item_id)` | M41 切片 38 `cs_alphaEquip_spirit 0x4925` 成功后 `Role::SetItemAlphaSoul` + `item_alpha_souls_dirty` 并 `SaveRole` 同事务 DELETE+INSERT 全表（soul 0 删行）；`LoadItemAlphaSouls` 清理非法/无主行并标脏；`Role::ConsumeItem` 归零同步删行；`WriteAlphaEquipData`/`0x4910` 输出真实精魄 ID 与属性行；v74→v75 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 122 / v74→v75 fixture |
| `ger_crystal` (v76) | `role_id`, `ger_id`, `crystal_type` (1..12), `crystal_rank` (1..7), `crystal_level`, `level_exp`, `rank_exp`；PK `(role_id,ger_id,crystal_type)` | M54 A2 切片 6 `cs_crystal_info/uplevel/uprank 0x533A/0x5335/0x5337` 成功后 `Role::SetGerCrystal` + `ger_crystals_dirty` 并 `SaveRole` 同事务 DELETE+INSERT 全表（默认 rank1/level1/exp0 无行，非法/无主精灵行加载时清理）；`LoadGerCrystals` 读回 `Role::ger_crystals`；v75→v76 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 128 / v75→v76 fixture |
| `item_soul_attr` (v77) | `role_id`, `item_id`, `slot` (1..6), `attr_type` (服务端属性 id), `attr_value`；PK `(role_id,item_id,slot)` | M54 A2 切片 7 `cs_soulEquip_extra_z_attr 0x60ED`；Type 115..118 灵源装备词条由 `Role::item_soul_attrs` 六槽数组持有，`WriteItemRecord`/`WriteEquipRecord` 输出，`SaveItemSoulAttrs` 在 `SaveRole` 事务内 DELETE+INSERT 全表，`LoadItemSoulAttrs` 清理非法/无主行并标脏，`ConsumeItem` 归零同步删行；v76→v77 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 129 / v76→v77 fixture |
| `role_brood` (v78) | `role_id`, `kind` (1 产蛋/2 孵蛋), `slot` (0..7), `parent1_type`, `parent1_quality`, `parent2_type`, `parent2_quality`, `egg_item_id`, `finish_at`, `duration`；PK `(role_id,kind,slot)` | M54 A2 切片 10 `cs_trainerRear_insert 0x41A6` 成功后 `Role::brood_machines` + `brood_machines_dirty` 并 `SaveRole` 同事务 DELETE+INSERT 占用席（空闲席不落行），`SaveBrood` 失败并入 OR 链回滚；`LoadBrood` 校验 kind/slot/quality 并清重复/非法行、按是否清理标脏；`0x41A3/0x41A4` 由状态快照回答；v77→v78 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 131 / v77→v78 fixture |
| `role_balance_trainer` (v79) | `role_id`, `ger_type`, `position_id` (1..6), `level` (0..100), `exp`；PK `(role_id,ger_type,position_id)` | M54 A2 切片 11 `cs_balancetrainer_levelup 0x54DA` 成功后 `Role::balance_trainer_parts` + `balance_trainer_parts_dirty` 并 `SaveRole` 同事务 DELETE+INSERT（level0/exp0 不落行），`SaveBalanceTrainer` 失败并入 OR 链回滚；`LoadBalanceTrainer` 校验 ger_type/position/level/exp 并清重复/非法行、按是否清理标脏；`0x54D8/0x54D9` 由 `Role::GetBalanceTrainerPart` 快照回答；v78→v79 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 132 / v78→v79 fixture |
| `role_pet_raise` (v80) | `role_id` PK, `end_time`, `adv_total`, `evolved_count` (已进化次数), `current_scene`, `current_pet` | M54 A2 切片 12 `cs_petRaise_get_pet 0x5723` / `free 0x5725` / `feed 0x5727` / `upgrade 0x572B` / `adventure 0x573A` / `adventure_award 0x573C` / `end_reward 0x5743` / `unlock_scene 0x5745` / `replace 0x5747` 后改 `Role::pet_raise_*` 并 `pet_raise_dirty=true`，`SavePetRaise` 在 `SaveRole` 同事务三表 DELETE+INSERT；`LoadPetRaise` 校验 satiety≤200、重复 uid、重复 `(scene_id,scene_slot)` 并补 `EnsurePetRaiseDefaults()`，按是否清理标脏；`0x571D/0x5722` 读回；v79→v80 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 133 / v79→v80 fixture |
| `role_pet_raise_scene` (v80) | `role_id`, `scene_id` (1..4), `unlocked`, `status`, `adv_status`, `adv_map`, `adv_pet`, `adv_end`, `adv_cost`, `adv_free`；PK `(role_id,scene_id)` | M54 A2 切片 12 场景四行（场地 1 默认解锁，状态默认 1）；冒险按 `map_id*3600` 秒写入 `adv_end/adv_cost/adv_map/adv_pet`（`adv_status` 1 空闲/2 冒险中），`unlock_scene 0x5745` 按 `pet_ger_unlock_ground` 进化门槛置 `unlocked=1`，`end_reward 0x5743` 清空场景精灵并重置场地；与 `role_pet_raise` 同事务保存 | 阶段 133 / v79→v80 fixture |
| `role_pet_raise_pet` (v80) | `role_id`, `pet_uid` (u16 递增), `ger_id`, `level` (1..100), `growth`, `satiety` (0..200), `satiety_end`, `feed_count`, `quality` (1..5), `obtained_at`, `attr1..attr5`, `scene_id`, `scene_slot`；PK `(role_id,pet_uid)` | M54 A2 切片 12 每场 4 槽、总计上限 80；`get_pet 0x5723` 从 32132/32133 蛋或空手领 1 只基础形态并递增 uid；`feed 0x5727` 写成长/等级/饱食度/喂养次数/五属性；`upgrade 0x572B` 换 `ger_id`/品质并加五属性；`free 0x5725` 删除；冒险与终局奖励读取/清空；与 `role_pet_raise` 同事务保存 | 阶段 133 / v79→v80 fixture |
| `role_team_tag_state` (v81) | `role_id` PK, `now_tag` (0..9), `max_tag` (0..10，可购买上限) | M54 A2 切片 13 `cs_ger_change_tag 0x28C6` 成功后写 `Role::team_tag_now`、`cs_ger_buy_tag 0x28C2` 成功后递增 `Role::team_tag_max`（扣 100 钻石，本地闭环常量）并置 `team_tags_dirty` + `SaveTeamTags`；`LoadTeamTags` 校验范围并标脏；`0x28AC sc_ger_pos_list` 尾部输出 `now_tag/max_tag` | 阶段 134 / v80→v81 fixture |
| `role_team_tag` (v81) | `role_id`, `tag` (0..9), `icon_id` (u8), `saved` (0/1), `formation_type`；PK `(role_id,tag)` | M54 A2 切片 13 `cs_ger_set_icon 0x28C0` 覆盖 tag→icon（`0x28AC` 尾部输出图标行）、`cs_ger_set_tag 0x28C4` 写整份快照并置 `saved=1`/`formation_type`；与 `role_team_tag_member/entry` 同事务 DELETE+INSERT | 阶段 134 / v80→v81 fixture |
| `role_team_tag_member` (v81) | `role_id`, `tag`, `kind` (0 主阵 / 1 副官), `pos` (主 1..8 / 副 1..128), `ger_uid`；PK `(role_id,tag,kind,pos)` | M54 A2 切片 13 `cs_ger_set_tag 0x28C4` 记录快照成员；`cs_ger_saved_tag 0x28CF` 回放成员列表（副官钻石计数输出 u16 0）；`cs_ger_change_tag 0x28C6` 依此重置并穿回编队装备 | 阶段 134 / v80→v81 fixture |
| `role_team_tag_entry` (v81) | `role_id`, `tag`, `kind`, `member_pos`, `entry_kind` (0 精灵道具 / 1 副官奖章或道具), `ord`, `entry_pos`, `entry_uid`；PK `(role_id,tag,kind,member_pos,entry_kind,ord)` | M54 A2 切片 13 `cs_ger_set_tag 0x28C4` 存每个成员的道具/奖章条目（uid 校验存在性），`saved_tag 0x28CF` 回放，`change_tag 0x28C6` 把道具 uid 作为 `EquipRecord` 穿回或把奖章 uid 设 `slot=clamp(pos-1,0,7)`；失败整份 `Role` 快照回滚 | 阶段 134 / v80→v81 fixture |
| `ger`.**skin_id** (v82) | 当前选中的皮肤 id（u32，默认 0 = 默认皮肤）；随 `LoadGers` 第 12 列读回 | M54 A2 切片 14 `cs_ger_skin_select 0x28F6` 成功后改 `Ger::skin_id` 并 `SaveRole`（`SaveGers` 写入第 12 列），`WriteGerSnapshot`/Alpha 同步镜头输出 `skinID`；`sc_ger_skin_select`/`cs_ger_skin_list` 只读派生 state 2；v81→v82 条件 ADD COLUMN（`PRAGMA table_info(ger)` 检查） | 阶段 135 / v81→v82 fixture |
| `role_ger_skin` (v82) | `role_id`, `skin_id` (u32)；PK `(role_id,skin_id)` | M54 A2 切片 14 `cs_item_use 0x2979` 使用 Type-19 皮肤物品后把 `skin_id` 加入 `Role::owned_ger_skins` + `ger_skins_dirty`，`SaveGerSkins` 在 `SaveRole` 同事务 DELETE+INSERT 全表；`LoadGerSkins` 校验范围/重复并标脏；`0x28BC cs_ger_skin_list` 的 0/1 状态由该集合与 `ger.skin_id` 派生；v81→v82 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 135 / v81→v82 fixture |
| `role_special_training_state` (v83) | `role_id` PK, `next_refresh`, `roll` | M54 A3 切片 15 精灵特训 `0x5bcd..0x5bd5`：`EnsureSpecialTrainingRoster` 以 `roll` 为 xorshift 种子滚 7 营地 ×6 教官槽并写 `next_refresh = now + 6h`，成功后 `special_training_dirty=true`，`SaveSpecialTraining` 在 `SaveRole` 同事务保存；`LoadSpecialTraining` 读回并补默认；v82→v83 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 136 / v82→v83 fixture |
| `role_special_training_camp` (v83) | `role_id`, `room_id`, `ultimate_available`；PK `(role_id,room_id)` | 每个特训营地一行（7 营地）；熟练度满 100 且营地有终极教官时 `0x5bce` 切单终极教官，击杀后置 `ultimate_available=0` 并落库 | 阶段 136 / v82→v83 fixture |
| `role_special_training_master` (v83) | `role_id`, `room_id`, `slot`, `instructor_id`, `monster_tid`, `quality`, `active`；PK `(role_id,room_id,slot)` | 每营地 6 个教官槽（7×6=42 行）；`refresh 0x5bcf` 重摇单营地、`fight 0x5bd1` 胜利把对应槽 `active=0` 隐藏；与 `role_special_training_camp/state` 同事务保存 | 阶段 136 / v82→v83 fixture |
| `role_special_training_buff` (v83) | `role_id`, `ger_id`, `room_id`, `instructor_id`, `stack`；PK `(role_id,ger_id,room_id,instructor_id)` | `study 0x5bd3` 学习累加层数、`retrieve 0x5bd5` 消耗钻石取回并清层；每精灵按 `(room_id,instructor_id)` 存 stack，随刷新/击杀保留 | 阶段 136 / v82→v83 fixture |
| `role_double_battle_state` (v84) | `role_id` PK, `signed_up`, `score`, `can_battle_time`, `max_time`, `next_buy_cost`, `season_time`, `rank_type`, `rank_level`, `rank_num`, `local_rank`, `last_rank`, `last_grade`, `last_grade_level`, `last_score`, `last_sign_time`, `day`, `record_seq` | M54 A3 切片 16 双打联赛 `0x52db` 签到后写分数/段位/次数/记录序号并置 `double_battle_dirty`，`0x52df` 买次数更新 can/max/next/金币，`0x52e1`/`0x52e3`/`0x52e7` 只读展示；`SaveDoubleBattle` 在 `SaveRole` 同事务保存，`LoadDoubleBattle` 读回并补默认；v83→v84 幂等 `CREATE TABLE IF NOT EXISTS` | 阶段 137 / v83→v84 fixture |
| `role_double_battle_lineup` (v84) | `role_id`, `pos` (0 起内部序号), `ger_id`；PK `(role_id,pos)` | `0x52d8 cs_doublematch_update_lineup` 按 pos 排序保存本人双打阵容（上限 6），`0x52d3` 空阵容/坏行按主阵与背包精灵回退补满；`0x52db` 用该阵容生成 2v2 镜像战斗 | 阶段 137 / v83→v84 fixture |
| `role_double_battle_record` (v84) | `role_id`, `record_id`, `timestamp`, `win`, `flag0`, `flag1`, `players_blob` BLOB, `fight_blob` BLOB；PK `(role_id,record_id)` | `0x52db` 每场写一条 `record_id=(roleID<<32)|seq`，`players_blob` 为 4×`PM_DoubleBattleRole` 行、`fight_blob` 为 `structDatas` replay；`0x52e7` 最新在前分页、`0x52e9` 回放，最多保留 20 条 | 阶段 137 / v83→v84 fixture |
| `role`.**daily_reward_claimed_day / daily_reward_generic_id / daily_reward_title_mask** (v69) | 上次 type2 领取的本地 YYYYMMDD、上次领取的 `reward_daily` 行号（0/1..90，30→31、90→31 循环）与 `reward_title` 0..9 领取位图；默认 0 | M41 切片 24 `cs_daily_draw 0x2AFD`（type 1 title / type 2 daily）成功后置字段 + `daily_reward_dirty` 并 `SaveRole`；`LoadRoleBy*` 读回；`cs_daily_get_list 0x2AF9` 只读推导下一条/已领；v68→v69 条件 ADD COLUMN（检查 `PRAGMA table_info(role)`，兼容 v36 回拨 fixture） | 阶段 110 |
| `friend_energy` (v35) | owner_id, day, other_id, sent, pending | 0x2ddd 送体力（写自己 + 对方的行）/ 0x2de0 领取（只清 `pending`）；次数另记 `role_daily` key 6/7 | 阶段 44 |

验收脚本：`python3 tools/persistence_check.py`（至 phase 140，**543 条断言**，含
v60→v61 `role_homeboss`、v61→v62 `item_level`、v62→v63 `item_enchant`、
v63→v64 `item_up_star`、v64→v65 `item_rank`、v65→v66 `item_legend`、
v66→v67 `item_exp`、v67→v68 `item_rank_over_tim`、v68→v69 `role.daily_reward_*`、v69→v70 `item_z_attr`/`item_z_refine`、v70→v71 `item_formation_attr`/`item_formation_refine`、v71→v72 `ger.enormous_*`、v72→v73 `item_alpha_diamond`、v73→v74 `item_alpha_rank`、v74→v75 `item_alpha_soul`、v75→v76 `ger_crystal`、v76→v77 `item_soul_attr`、v77→v78 `role_brood`、v78→v79 `role_balance_trainer`、v79→v80 `role_pet_raise*`、v80→v81 `role_team_tag*`、v81→v82 `ger.skin_id`/`role_ger_skin`、v82→v83 `role_special_training*`、v83→v84 `role_double_battle*` 迁移，M41 单次/一键/精灵一键/
装备附魔/粉色升星/装备升品/传奇锻造/完美精炼/传奇锻造进阶/神赐锻造/符文精炼升品/
符文传奇锻造/粉色装备升品与 SIGKILL；phase 96 断言
costtype 1/2/5 材料组扣除、legend 1..5 与 SIGKILL；phase 97 断言
transformpink/blackgold/pink_trainer 三表神赐锻造、rank 1..100 重键、材料扣除
与 SIGKILL；phase 98 断言 v66→v67 `item_exp` 迁移、rune rank+rank+1 公式、
exp 50+100=150 → level2、金币/材料扣除与 SIGKILL；phase 99 断言无 schema
改动的符文传奇锻造 5037→5063/5057→5061、rank/level/exp/equip 重键、32066/32067
×200 消耗与 SIGKILL；phase 100 断言 v67→v68 `item_rank_over_tim` 迁移、
super_equip 10837 rank1→2/exp35000、blackgold 13002 rank0→2/exp200、10837 封顶
rank100/exp20010000、装备记录与 SIGKILL；phase 101 断言无 schema 改动的符石吞噬
`cs_stone_eat 0x2992` 拒绝 5/8/3/4/3/2、5002→exp9/level2 与 rank1 5004→exp27/
level3、5031/5032/5033 封顶 level10/exp990 与满级回 6、essence 5048+5049→exp600/
level3、`item_level`/`item_exp` 与 SIGKILL；phase 102 断言无 schema 改动的宝物精炼
`cs_item_eat 0x2989` 拒绝 5/5/3/3/3/2/3/4/3/3/3，10102 吃 10308+10309→
exp20/rank1、Star5 10502 吃两份→exp20/rank0（exp5 表）、再吃预置 exp50 的
10312→exp80/rank1 并清掉材料 `item_exp` 行、装备行 10305 与 SIGKILL；phase 103 断言无 schema 改动的装备退化 `cs_item_down_rank 0x29A4` 拒绝 3/5/5/2，10201 rank2→1→0 落库/删除 `item_rank` 行并叠到 2 星装备箱 12×2，5005 rank5 保留与 SIGKILL；phase 104 断言无 schema 改动的一键换装 `cs_item_auto_up_equip 0x2990`
（phase 104 3 条：未知 ger/mode5 回 1、100 级精灵 1/2/4 与训练师 1/2 各成功一次且重复回 3、10857/5014/5013/17502/17501/15507/6010 落库、SIGKILL 后 `item_equip` 行与 v68 保留）；phase 105 断言无 schema 改动的装备兑换 `cs_item_x_get 0x29A2`
（phase 105 2 条：拒绝 2/3/4/5/6，两次键石 7010→7020/7040 各扣 500 钻石，mode 6/7/9 各四件 7 星换 10719/10725/10750，mode 8 四件 Type47..55+100 点券换 15813 且缺材料回 4，钻石 1000→0、点券 150→50，DB `item` 消耗/发放行与 `item_rank` 10715=5 保留，SIGKILL 后背包/货币/点券/rank5 拒绝与 v68 保留）；phase 106 断言无 schema 改动的技能宝石合成 `cs_diamond_combine 0x5462`
（phase 106 3 条：拒绝未知/末端宝石 2、count0 4、材料不足 3、金币不足 5 且不改背包金币，3×3101+10000 金币→3102 并落 `item` 行与 `role.gold` 15000，SIGKILL 后 3102/15000 金币保留、缺 3101 回 3 与 v68 保留）；phase 107 断言无 schema 改动的技能宝石批量合成 `cs_diamond_batch_combine 0x5471`
（phase 107 4 条：拒绝空/重复 4、未知/末级 2、零金币 5 不变，SQL 置金币 15000 后部分成功回 8 落库 3×3102 与 5000 金币，再置金币 55000 用 [3102] 合成 3201 扣 50000 落库，SIGKILL 后 3201/5000 金币保留、单枚 3201 回 3 与 v68 保留）；phase 108 断言无 schema 改动的飞机装备加载 `cs_plane_item_equip 0x5B09`
（phase 108 2 条：空账号回 0 行，装备 23201@(6,2) 与 23202@(7,4) 后 0x5B0A 回两条 EquipRecord 且 DB `plane_equip` 行匹配，SIGKILL 后保留、额外失效行 (8,1,999999) 被过滤且不写库、v68 保持）；phase 109 断言无 schema 改动的专属装备升级 `cs_exclue_equip_flag 0x27A0` / `cs_exclue_equip_levelup 0x2985`
（phase 109 5 条：拒绝 count0/错误 cost 1、未知目标 2、石头不足 3 且不写 `item_level`/`item_exp`；star4 两次成功 level2/exp10→level3/exp30、0x2984 预推、落库 `item`/`item_level`/`item_exp`；SIGKILL 后 level/exp/石头数/flag1 保留且缺料回 3；SQL 置 level100/exp113259 后回 4 不扣石头；再次 SIGKILL 后 level100/exp113259/flag1 保留、仍回 4、v68 保持）；phase 110 断言 v68→v69 日常奖励面板 `cs_daily_get_list 0x2AF9` / `cs_daily_draw 0x2AFD`
（phase 110 7 条：非法 type 0/3 回 2、title 领取 reward_title[0] badge100 且重复回 3；type2 day1 20001/20002×3+1000 badge 落库 `role` 三列 `(day,1,1)`；SIGKILL 后 title/day 已领保留且都回 3、schema v69；SQL 回拨 day 与 generic=1 后滚动到 day2，领取发精灵 5130+20012×2+300 钻石、推 0x28EA、DB `ger.type_id=5130`、重复回 3；SIGKILL 后 day2/精灵/钻石保留；generic=30→31 与 generic=90→31 回绕；schema v69）；phase 111 断言 v69→v70 Z 纯晶 `cs_zequip_refine_attr/refine/confirm_attr/advance`
（phase 111 7 条：初始四槽属性与非法 item/slot/count/pending 拒绝不扣 20134；单次精炼扣 5 颗、候选回放与确认写 `item_z_attr` 槽 1；十连候选落 `item_z_refine`；SIGKILL 后 0x29C2 回放十候选、确认 choice10 写槽 1 并清 pending、schema v70；第二次 SIGKILL 槽 1 保留且缺金币升阶回 3；补 10,000,000 金币后 17401×6→17501×1、精炼槽 1 覆盖迁移到 `item_z_attr` 新 itemID；最终 SIGKILL 后 17501/属性/金币保留、重放升阶回 1、schema v70）；phase 112 断言 v70→v71 阵型装备洗炼 `cs_formationequip_refine_attr/refine/confirm_attr`
（phase 118 2 条：无 schema 改动的 Alpha 神装 `cs_alphaEquip_diamond_reinforce_cost 0x4917`/`0x491a`，返回材料 21225 与五档 `diamond_quality` 星级 2/3/4/5/7 的 1..9 级确定性成本，不创建材料物品行，SIGKILL 后同样返回且 schema v73；此前 phase 117 3 条：无 schema 改动的 Alpha 神装 `cs_alphaEquip_up_equip 0x4915`/`0x4916`，拒绝未知精灵/物品、Type 131 芯片、错槽、非 8 星模板精灵与 mode 2 且不写 `item_equip`/`0x4910`，成功把神装 0x27/0x28、移动后的图腾 0x31 与 EX 迷你 0x41 写入既有 `item_equip` 并清掉被替换的旧武器，SIGKILL 后 `0x296D`/`0x4910` 与四行 DB 保留且 schema v73；此前 phase 116 3 条：schema v73 Alpha 神装镶嵌芯片 `cs_alphaEquip_inlay_diamond 0x4913`/`0x4914`，类型不匹配拒绝不改状态，40001 先槽 `0x2d` 再移到 `0x2e` 与 40003 槽 `0x2f` 各镶一枚写入 `item_alpha_diamond` 两行，`0x4910` 回显芯片，SIGKILL 后两行与表保留且 schema v73，回拨 v72 并删表启动自动重建空表且 `item` 四行保留；此前 phase 115 2 条：无 schema 改动的 Alpha 神装 `cs_alphaEquip_bagList 0x490D`/`0x4910` 返回 Type 125/126/131 三件物品与模板属性 `[(101,750),(103,25)]`/`[(102,7500),(104,35)]`/`[]`、空尾部与 DB `item` 持久化行，SIGKILL 后 0x4910 行与属性保留且 schema v72；此前 phase 114 4 条：schema v72 Alpha 精灵巨化经验 `cs_alphaGer_up_enormous_exp 0x48C7`，拒绝 1/2/4/5 不改 DB/背包、2×33115→exp1000/level2 落 `ger` 三列并余 1 颗、SIGKILL 后保留且最后 33115 使 exp1500/level2 并删 `item` 行、2024×33117 封顶 exp20232050/level150、满级回 3、再次 SIGKILL 保留、回拨 v71 `ger` fixture 无三列启动自动迁移 v72 且旧行读 0/0/0；此前 phase 113 5 条：无 schema 改动的 Alpha 精灵 `cs_alphaGer_bagList 0x48A9` / `cs_alphaGer_attr 0x48AD` / `cs_alphaGer_up_fight 0x48B1` / `cs_alphaGer_down_fight 0x48B3`，38010 bagList 只出 8 星与 101/102、拒绝路径不动 `role_formation`、上阵槽 2 落库、SIGKILL 保留与换槽 1 顶替、再 SIGKILL 下阵删行且二次下阵回 2、最终 SIGKILL 保留 38010 且 schema v71；此前 phase 112 6 条：Type-106 14201 两条确定性属性与非法 item/slot/count/pending 拒绝不扣 20325；单次精炼扣 5 颗、pending 冲突与确认写 `item_formation_attr` 槽 2；十连候选落 `item_formation_refine`；SIGKILL 后 0x46B7 回放十候选、确认 choice10 写槽 2 并清 pending、schema v71；第二次 SIGKILL 槽 2 保留且缺料回 4；回拨 v70 fixture 删两表后启动迁移到 v71 并重建 `item_formation_attr`/`item_formation_refine`），末行
`ALL CHECKS PASSED`）。
**任何 M7 改动都必须先让它和新断言一起绿。**

> M41 切片 27 仅完成 `0x2987 cs_item_compound` / `0x298D cs_item_use_info`
> 反编译/配表/入口取证并冻结：无 schema 迁移、无状态写入、无新增持久化 phase。
> M41 切片 28 的 Alpha 精灵四协议同样无 schema 迁移（复用 `role_formation`），
> 新增 phase 113 五条，schema 仍 v71、断言共 427 条。切片 29 的
> `0x48B5 cs_alphaGer_level_up` 仅做取证冻结，无 schema 迁移、无状态写入、
> 无新增持久化 phase；切片 30 的 `0x48C7` 巨化经验新增 phase 114 四条，schema
> 升至 v72 给 `ger` 表新增 `enormous_exp/enormous_level/enormous_skin`，断言共 431 条，
> 覆盖失败回滚、SIGKILL 与 v71→v72 迁移。切片 31 的 `0x490D` Alpha 神装背包列表
> 无 schema 迁移、只读不写库，新增 phase 115 两条（物品/属性落库与 SIGKILL 保留），
> 断言共 433 条。切片 32 的 `0x4913` Alpha 神装镶嵌芯片将 schema 升至 v73，新增
> 幂等 `item_alpha_diamond` 表，新增 phase 116 三条（拒绝不改状态、镶嵌/移槽落库与
> SIGKILL 保留、v72→v73 迁移重建空表），断言共 436 条。切片 33 的 `0x4915`
> Alpha 神装上装无 schema 迁移（复用既有 `item_equip`），新增 phase 117 三条
> （拒绝路径不写库、四行装备落库与替换清旧、SIGKILL 保留），断言共 439 条。切片
> 34 的 `0x4917` Alpha 神装芯片强化消耗同样无 schema 迁移、只读不写库，新增 phase
> 118 两条（cost 阶梯与 SIGKILL 稳定、无材料行），断言共 441 条。切片 35 的
> `0x491B` Alpha 神装芯片强化无 schema 迁移，复用 `item_level`/`item` 与
> `item_alpha_diamond`，新增 phase 119 三条（1→5 落库与材料帧、SIGKILL 后 5→10
> 及二档芯片 20 消耗、二次 SIGKILL 保留满级与 50 材料），断言共 444 条。
> M41 切片 36 的 `0x491E/0x4920` Alpha 神装精炼阶位将 schema 升至 v74，
> 新增幂等 `item_alpha_rank` 表，新增 phase 120 四条（缺料/溢出拒绝、升 0→2 落库、
> SIGKILL 后 roll 失败扣料保 rank 与卷轴提升升 4、v73→v74 迁移重建空表、
> 持久化 rank20 满阶查询与拒绝），断言共 448 条。
> M41 切片 37 的 `0x4922` Alpha 神装卸下无 schema 迁移（复用既有
> `item_equip`），新增 phase 121 五条（拒绝不改库、上装四行落库、卸剑与 SIGKILL
> 保留、mode 2 不改状态、卸完仅余基线行且五件物品仍在 `item`），断言共 453 条。
> M41 切片 38 的 `0x4925 cs_alphaEquip_spirit` 将 schema 升至 v75，新增幂等
> `item_alpha_soul` 表，新增 phase 122 六条（拒绝路径不写行且材料保留、
> 42001/42002 消耗写入精魄并由 `0x4910` 回显、SIGKILL 保留、reload 后用 42004
> 覆盖剑精魄并消费材料、再次 SIGKILL 保留、v74 删表回拨启动自动迁移重建空表
> 且 `item` 行不变），断言共 459 条。
> M54 A2 切片 1 的 `0x28F8 cs_ger_second_up_rank` 无 schema 迁移，复用
> `role.gold` 与 `ger` 行删除（`SaveRole` 同事务写金币并删 2/4 只材料），新增
> phase 123 五条（金币不足拒绝、13 条非法目标/材料/数量拒绝且不删行、7010
> q20→21 扣 3000 万与两只材料并推 `0x28be`、20701 q25→26 选 `spconst=7001`
> 扣 4800 万与四只材料、SIGKILL 后双星/1.22 亿金币/删行保留与空料重放仍拒绝），
> 断言共 464 条；schema 仍 v75。
> M54 A2 切片 2 的 `0x28FC cs_ger_second_transmigration` 无 schema 迁移，复用
> `item`/`ger` 行且不改 `role.gold`，新增 phase 124 四条（拒绝 q23/q29 缺料/
> super 形态/star5 q24/未知/空/截断请求且不扣料不推送；7010 q24→25 经
> `rankgod1=30007` 消耗 20046×400/20047×200/20048×20/20049×50 并推 `0x297b`
> 删四栈且金币不变；20711 q29→30 经 `ranksaint1=40008` 消耗 1200/600/60/150
> 余 20047×10 并推 `0x2976`+`0x297b`；SIGKILL 后双星/余料/删栈/schema v75
> 保留且重放两目标均回 2），断言共 **468 条**；schema 仍 v75。
> M54 A2 切片 3 的 `0x28FA cs_ger_batch_uprank` 无 schema 迁移，复用
> `role.gold`、`ger` 行删除与 `item` 20071 星之砂栈，新增 phase 125 六条
> （13 类非法目标/材料/数量与 4 类空/截断拒绝且不扣不删；5010 q5→q8 扣
> 611248 金币+600 星之砂并删 3 只材料且 v75 落库；缺金币 7010 q6→8 与缺砂
> A q8→9 拒绝；SIGKILL 保留；补足后 7010 q6→q8 余 700 砂、闪光目标 27010
> q5→q6 扣 700 砂至 4718767 金币并落库；再次 SIGKILL 保留且重放删料回 2），
> 断言共 **474 条**；schema 仍 v75。
> M54 A2 切片 4 的 `0x35E9 cs_pinkger_up_rank` 无 schema 迁移，复用
> `role.gold`、`ger` 行删除与 `item` 32106 栈，新增 phase 126 六条（非闪光/
> 错型/自身/重复/601 级/缺材料与四类畸形包拒绝且不扣不删；37010 q3→q4 扣
> 25000000 金币+1800×32106 与一只 37010 本体并落库 v75；SIGKILL 后 q4/
> 5000000 金币/删体与 200×32106 保留且缺金缺料重放拒绝；32106 仅 100 时
> q4 拒绝不扣不删；分支树 37230 q6→q7 接受 37230 q2+37250 q5 两本体并扣
> 40000000 金币+3200×32106；最终 SIGKILL 保留 q4/q7、20000000 金币与
> 1800×32106，重放删料回 2），断言共 480 条；schema 仍 v75。
> M54 A2 切片 5 的 `0x47e7 cs_ger2_exchange` 无 schema 迁移，复用 `role`/`ger`
> 行且不改金币，新增 phase 127 四条（12 类非法源/目标/主阵/家园怪物/家园环绕物
> 与 3 类畸形包均回 2 且不扣金不写库；37350→37010 原地换型保留 star/level/exp、
> 推 `0x28EA` 刷新帧并落库；37230 q6→37230 基础目标与 37250 q7 分支目标成功，
> 37230 q6 缺分支品质拒绝；SIGKILL 后换型后类型与金币保留、重放原源均回 2），
> 断言共 **484 条**；schema 仍 v75。
> M54 A2 切片 6 的 `0x533A cs_crystal_info/0x5335 cs_crystal_uplevel/0x5337 cs_crystal_uprank`
> 将 schema 升至 v76，新增幂等 `ger_crystal` 表，新增 phase 128 六条（解锁前缀门与
> 物理/非物理第 5 槽 type 6/12；非法/越界/缺料请求拒绝不改状态；type 2 部分 levelExp
> 与 rankExp 分别落库；type 1 升级/升阶至 rank 7 保留 levelExp 并扣金币/晶簇 32024；
> SIGKILL 后 rank7 与部分经验保留、重放拒绝），断言共 **490 条**；schema v76。
> M54 A2 切片 7 的 `0x60ED cs_soulEquip_extra_z_attr` 将 schema 升至 v77，新增幂等
> `item_soul_attr` 表，新增 phase 129 四条（Type 115..118 装备在背包/装备记录输出词条；
> 111/112 槽聚合词条排除背包/121 槽；未知/非法/畸形请求无推送无 DB 改；SIGKILL 保留；
> 回拨 v76 删表启动自动重建空表且物品/装备保留），断言共 **494 条**；schema v77。
> M54 A2 切片 8 的 `0x35FD cs_pinkger_branch_up_rank` 无 schema 改动（仍 v77），
> 新增 phase 130 六条：非法分支/食物/畸形请求不扣不删；37230 q6→37250 q7 新 uid
> 保留等级/经验/觉醒并扣 40,000,000 金币、3200×32106 和两只食物，预推
> `0x28EA`/`0x28AC`/`0x2984`，`SaveRoleReplacingGer` 在同一事务内迁移主阵槽、
> 幻影/奖章/水晶引用并清旧装备；SIGKILL 保留新 uid 与主阵/晶体/空装备；自分支
> 37230 q6→37230 q7 再分配新 uid；金币不足 20,000,000 拒绝不扣；再次 SIGKILL
> 保留两分支结果且重放已删旧目标/食物拒绝，断言共 **500 条**；schema v77。
> M54 A2 切片 9 完成 `Proto_soulEquip` 链 7 条协议取证冻结（只有
> `xml/soulequip_book` 白名单表，无词条数值/概率/产物/次数表，成本 12601/12602/
> 12603 硬编码在客户端），无 schema 迁移、无状态写入、无新增持久化 phase，仍
> schema v77 / 500 条断言。
> M54 A2 切片 10 的 `0x41A1/0x41A3/0x41A6/0x41A8/0x41AA cs_trainerRear_*`
> 将 schema 升至 v78，新增幂等 `role_brood` 表，新增 phase 131 十一条：v78 建表且
> 职业 2 开 3 空席；产蛋 2010+2010 消耗双亲并写 14400 秒行；非法/未完成拒绝不
> 保存；加速 5 钻/分与 240 分钟封顶；成熟发 31001..31003 并清席；孵化 31021 写
> 50400 秒行、加速孵化、SIGKILL 保留；再加速 840 分钟成熟产出资质 0 星 7 精灵
> 并清表；再次 SIGKILL 重放拒绝；回拨 v77 删表迁移重建空表且保留精灵/蛋/钻石，
> 断言共 **511 条**；schema v78。
> M54 A2 切片 11 的 `0x54D8/0x54DA cs_balancetrainer_*` 将 schema 升至 v79，新增
> 幂等 `role_balance_trainer` 表，新增 phase 132 七条：info 57 模板 × 5 部位与
> 品质 0 level1 7★ importance70 材料 70 只种子；importance71/level2/quality7/
> 非阶 cap 空突破拒绝不消费；9 只材料→level1 exp10 落行并删 9 行；SIGKILL 保留；
> 61 只→level5 exp0 且 RewardInfo 显示 33110、删 61 行；空材料突破扣 33110 →
> level6 exp0 并删行；SIGKILL 保留且重放旧 uid/非 cap 突破拒绝；回拨 v78 删表
> 迁移重建空表并回 level0；断言共 **518 条**；schema v79。
> M54 A2 切片 12 的 `0x571D..0x5747 cs_petRaise_*` 15 条将 schema 升至 v80，新增
> 幂等 `role_pet_raise` / `role_pet_raise_scene` / `role_pet_raise_pet` 三表，新增
> phase 133 三条：info 初始 state1；空手领 uid1→产蛋 32132 领 uid2、喂养 2 次
> 32129（satiety 50/feed_count 2/level 5/growth 1000）后 `replace` uid2 并对场景 1
> 发 `0x573A` 冒险，DB 三表逐字段核对（场地 4 行、两宠、adv_status 2/adv_end/成本
> 3600）；SIGKILL 后 `0x571D` 场景块含两宠属性/喂养/冒险完全一致，SQL 置
> `evolved_count=4` 后 `0x5745` 解锁场景 2 回 0、重放仍回 0，再次 SIGKILL 场景 2
> 解锁与两宠/冒险保留、DB meta `(4,1,2)` 且场地行 `(1,1,1),(2,1,1),(3,0,1),(4,0,1)`；
> 回拨 v79 删三表迁移重建空表、info 回 `state1/scene0/evolved0` 且角色保留；断言共
> **521 条**；schema v80。
> M54 A2 切片 13 的 `0x28C0..0x28CF cs_ger_*` 5 条将 schema 升至 v81，新增幂等
> `role_team_tag_state`/`role_team_tag`/`role_team_tag_member`/`role_team_tag_entry`
> 四表，新增 phase 134 三条：新号走买 tag（扣 100 钻）→ set_icon → set_tag 快照
> （主 2 副官 1、道具/奖章条目、formation_type），DB 核对四表行与
> `PRAGMA user_version=81`；SIGKILL 重载后 `saved_tag`/`change_tag` 回放一致，
> 再 SIGKILL 保留标记；回拨 v80 删四表迁移重建空表并重置 `now/max/icon`；断言共
> **524 条**；schema v81。
> M54 A2 切片 14 的 `0x28BC/0x28F6/0x28D1` 精灵皮肤将 schema 升至 v82，在
> `ger` 增加 `skin_id` 并新增幂等 `role_ger_skin` 表，新增 phase 135 三条：
> 新号领 37010/47010/38090 与 1051/1052/1381 三个 Type-19 皮肤物品，三次
> `cs_item_use` 各推 `0x28D1` 并扣掉物品，选 37010=1051、47010=1051、
> 38090=1381，DB 核对 `role_ger_skin` 三行、`ger.skin_id` 与空 `item`；SIGKILL
> 重载 ownership/选择一致，再选 0→1052 并再次 SIGKILL 保留三组状态且物品仍空；
> 回拨 v81 删 `role_ger_skin` + `ALTER TABLE ger DROP COLUMN skin_id` 启动迁移
> 重建表/列并把三只皮肤重置为 0、重选未拥有回 2；断言共 **527 条**；
> schema v82。
> M54 A3 切片 15 的 `0x5BCD/0x5BCF/0x5BD1/0x5BD3/0x5BD5` 精灵特训将 schema
> 升至 v83，新增幂等 `role_special_training_state` / `role_special_training_camp`
> / `role_special_training_master` / `role_special_training_buff` 四表，新增
> phase 136 五条：新号刷新/两次学习/取回/战斗后直查四表（state next_refresh/roll、
> 7 营地、42 教官、11 号营地 slot 行、buff 行、20323=4、1930 钻、user_version=83）；
> SIGKILL 重载恢复定时器/阵容/buff/背包且已击败教官仍拒绝；SQL 置 42 号营地
> 熟练 100 后切单终极教官 10007/3 奖励/10 级，击杀写 `ultimate_available=0`
> 并发 3×20323、buff 落库；第二次 SIGKILL 保留终极教官已击败状态；回拨 v82
> 删四表启动迁移重建空表且新阵容/背包/uid 保留；断言共 **532 条**；schema v83。
> M54 A3 切片 16 的 `0x502A/0x52D3/0x52D8/0x52DB/0x52E1/0x52E7/0x52E9` 双打联赛
> 将 schema 升至 v84，新增幂等 `role_double_battle_state` /
> `role_double_battle_lineup` / `role_double_battle_record` 三表，新增 phase 137
> 三条：新号 2v2 两次 sign 后直查三表（state score=60/can=3/max=5/next=10000/
> rank 1-0/seq=2，lineup 两行，record 两条含 players_blob/fight_blob 与
> `user_version=84`）；SIGKILL 重载保留分数/次数/阵容/战报且 replay 可用，
> times_buy 扣 10000 金币并升 can/max/next 为 4/6/15000；回拨 v83 删三表启动迁移
> 重建空表并重置周期/战报、保留角色；断言共 **535 条**；schema v84。
> M54 A3 切片 17 完成 `PM_MapHallsManager` 道馆系统 9 条取证冻结（依赖联盟大赛
> 馆主/首席/学徒跨角色状态与未配置的挑战/每日收益，无状态写入），无代码/schema
> 改动、无新增持久化 phase，仍 **schema v84 / 535 条断言**。
> M54 A3 切片 18 完成 `PM_3v3MatchInterface` 三条展示查询取证冻结（`0x34bd` 赛季/
> 队伍状态、`0x34c6` 纯排行、`0x34c9` 他人战报流；服务端无赛季/排名/队伍/战报
> 配置与存储，`role_info` teamPk 字段与 `0x27b0/0x27b1/0x27b2` 亦未实现），无代码/
> schema 改动、无新增持久化 phase，仍 **schema v84 / 535 条断言**。
> M54 A3 切片 19 完成极限挑战 `PM_ExtremeFightManager` 7 条与无尽之塔
> `PM_EndlessTowerManager` 10 条取证冻结（极限挑战缺赛季/次数价格/镜像/排行发奖
> 规则且依赖跨玩家组队，无尽之塔无任何本地配表并由服务器下发全服累计/排行/商店），
> 无代码/schema 改动、无新增持久化 phase，仍 **schema v84 / 535 条断言**。
> M54 A3 切片 20 完成王者争霸（华丽大赛）`PM_LayerKingRaceInterface` 余量 7 条取证
> 冻结（原 UI `createEntryDialog` 返回 0，缺赛程/赛区/晋级榜/竞猜赔率/邮件奖励配置且
> 与 `xml/race` 规则矛盾，无本地赛季/报名/竞猜/对阵/发奖状态），无代码/schema 改动、
> 无新增持久化 phase，仍 **schema v84 / 535 条断言**。
> M54 A3 切片 21 的 `0x3BC7/0x3BCA/0x3BCC/0x3BCE/0x3BD3` 赏金/史诗副本将 schema
> 升至 v85，新增幂等 `role_bounty_state(role_id,cycle_end,unlocked_tier)` /
> `role_bounty_tier(role_id,tier,remaining,bought)` / `role_bounty_unit(role_id,chapter_id,opened,passed,rewarded)`
> 三表 + v84→v85 迁移，新增 phase 138 三条：新号 self_info 回三层 10/0、100 条
> 价格阶梯、30 个 boss 血条与 1001 已开启；买 2 次扣 20 金、打 1001 并领奖发
> 800000 金 + 80×20035 + 40×20044，再连打 1002..1010 解锁第 2 层并开启 2001 后
> 直查三表（state cycle_end/unlocked=2、tier (1,2,2)/(2,10,0)/(3,10,0)、11 行
> unit 状态）与 `user_version=85`；SIGKILL 重载保留金币/背包/次数/通关/领奖并
> 拒绝重复领奖，买 1 次第 2 层扣 10 金；回拨 v84 删三表启动迁移重建空表并重置
> 周期/解锁/未开启 boss、保留角色与金币；断言共 **538 条**；schema v85。
> M54 A3 切片 22 完成 `PM_DimensionSpaceManager` 次元空间 10 条取证冻结（入口
> type 851/20 级但 `createEntryDialog` 返回 0，无任何本地 XML 配表、仅中文规则，
> 缺难度/怪物/能量强化/奖励池/扫荡/刷新/排行榜数据且 Role 无次元空间状态），
> 无代码/schema 改动、无新增持久化 phase，仍 **schema v85 / 538 条断言**。
> M54 A3 切片 23 完成 `PM_AdvBossMananger` 挑战 Boss 7 条取证冻结（入口 type
> 304/15 级可达，协议线序与规则可读但无任何 Boss/伤害/碎片奖励/VIP 购买配置
> 表，Role 无血量/次数/刷新/领奖状态），无代码/schema 改动、无新增持久化 phase，
> 仍 **schema v85 / 538 条断言**。
> M54 A3 切片 24 完成 `PM_CampaignManager` 冒险/战役 14 条取证冻结（客户端
> 战斗相关 UI 为空实现、关键写命令无调用点，配表缺 Boss/章节 coin exp 与
> 挂机/quick/elixir/raid/rank 数值，Role 无战役状态），无代码/schema 改动、
> 无新增持久化 phase，仍 **schema v85 / 538 条断言**。
> M54 A3 切片 26 完成 `Proto_maze` 究极之洞（迷宫）10 条取证冻结（入口为
> `guandu_map` keyPoint 870 与 `taskFunctionJump(0x366)`，`xml/maze` 仅 210 张
> 15×25 静态地形/摆件模板与文案资源，缺层数/怪物/Boss/宝箱/商店/生存计分/
> 周榜奖励数值，Role 无迷宫状态），无代码/schema 改动、无新增持久化 phase，
> 仍 **schema v85 / 538 条断言**。
> M54 A3 切片 25 完成 `Proto_campDefense` 保卫营地 9 条取证冻结（入口挂在
> 未实现的友谊竞赛面板，缺 Boss 属性/阶段时钟/技能触发数值/奖励与营地币
> 经济，9 条状态全部服务器驱动且依赖营地成员共享 Boss），无代码/schema 改动、
> 无新增持久化 phase，仍 **schema v85 / 538 条断言**。
> M54 A3 切片 27 完成 `PM_TwinsManager` 双子副本 14 条取证冻结（入口 type
> 709/60 级可达，规则为 10 人跨服 2 阶段 4+2 首领与伤害排名宝箱，但三个
> 配置初始化钩子均为 `return 1` 空实现、无 `xml/twins*` 配表、战场/矿点/
> 玩家/榜单全部服务端下发且 Role 无状态），无代码/schema 改动、无新增持久化
> phase，仍 **schema v85 / 538 条断言**。
> M54 A3 切片 28 完成 `PM_FarmerBattleManager` 农场大作战 14 条取证冻结
> （仅 7 主题 UI 与 3 档充值 buff 表，双阵营 3 区操作/体力/贡献榜/战报/
> 领奖/充值到账均无配表与 Role 状态），无代码/schema 改动、无新增持久化
> phase，仍 **schema v85 / 538 条断言**。
> M54 A3 切片 29 完成 `PM_CrossFogManager` 迷雾探索 14 条取证冻结
> （仅 `xml/crossfog` 4 张静态速度/场景/成就/排行奖励表，活动时钟、
> 票数与钻石价、落物/障碍生成、积分随机与排行/称号状态均无配表与 Role
> 状态），无代码/schema 改动、无新增持久化 phase，仍 **schema v85 /
> 538 条断言**。
> M54 A3 切片 30 完成 `PM_EatKingManager` 干饭王 10 条取证冻结
> （仅 `xml/foodie_resource` 3 主题静态资源、`foodie_task` 6 条任务文案与
> 次数、`foodie_language` 74 条气泡文案，活动时钟/VIP 免费次数/购买价格/
> 食物分数与加倍中毒概率/任务进度/全服排行与奖励邮件均无配表与 Role
> 状态），无代码/schema 改动、无新增持久化 phase，仍 **schema v85 /
> 538 条断言**。
> M54 A3 切片 31 完成 `PM_FishingMatchManager` 钓鱼大赛 5 条取证冻结
> （`xml/fishingmatch` 仅 8 条 preview 与 11 档无奖励内容的排名展示区间，
> `xml/fishing` 为静态鱼竿/鱼篓/渔场，规则 828 仅周末 10:00-12:00 与按完成
> 用时排行/邮件发奖文字，缺场次/目标鱼排期、咬钩概率、排名奖励与邮件发奖
> 状态且普通钓鱼 9 条也全是 stub），无代码/schema 改动、无新增持久化
> phase，仍 **schema v85 / 538 条断言**。
> M54 A3 切片 32 完成 `PM_FriendshipCompetitionManager` 友谊比拼 21 条取证冻结
> （`xml/friendship_competition` 仅 7 行任务文案/次数/友谊值，规则 840/865 与
> 邮件 1193/1194/1195/1219/1220 仅文字，缺活动时钟、10 人团/CD、每日任务奖励、
> Boss 数值、两列里程碑奖励档位与发奖状态且营地 17 条也全是 stub），无代码/
> schema 改动、无新增持久化 phase，仍 **schema v85 / 538 条断言**。
> M54 A3 切片 33 完成 `PM_GodSpBreakUpManager` 神兽突破/放生 7 条取证冻结
> （仅 `alphager_breakMenuConfig` 10 行页签图、`alphager_breakskill` 1 行技能
> 描述与邮件 1225/1226 文案，缺突破等级/属性/消耗/技能解锁/主分榜与每日
> 奖励档位配表，排行领奖依赖跨玩家全服数据且 `ger` 无 breakLevel/突破属性列），
> 无代码/schema 改动、无新增持久化 phase，仍 **schema v85 / 538 条断言**。
> M54 A3 切片 34 完成 `PM_GoldenMinerManager` 技巧大师赛（黄金矿工）14 条 + 3 推送
> + 充值回调 `0x29ed` 取证冻结（仅 `technic_match` 1 行单局参数、
> `technic_match_game` 4 行静态 ccbi、`technic_match_recharge` 7 行充值档位，
> 缺活动时钟/匹配对手/每日次数兑换/成就任务/局后与排行奖励/充值到账/邮件发奖
> 状态，入口 `0x62ee` stub 空列表且 `time` 全 0），无代码/schema 改动、无新增
> 持久化 phase，仍 **schema v85 / 538 条断言**。
> M54 A3 切片 35 完成 `PM_PracticelandManager` 修行之地 8 条 + 推送 `0x56bc`
> 取证冻结（仅 `practiceland` 15 行关卡名/战力、`practiceland_event` 9 行事件名/
> 图标、`allbuy` id5/6 价格与 `shop 61000` 9 行积分商品，缺棋盘布局/事件效果/
> 积分与奖励/怪物阵容/次数与步数状态，入口 type 829/0x33d 55 级可达但
> `challenge_level` stub 回 0 阻断进图），无代码/schema 改动、无新增持久化 phase，
> 仍 **schema v85 / 538 条断言**。
> M54 A3 切片 36 完成 `PM_PuzzleManager` 宝可梦消消乐 11 条请求取证冻结
> （仅 `xml/elimination/chapter` 20 行关卡名/等级/图片与 `block` 14 行方块
> 展示/音效，缺盘面生成/权重/积分与奖励/守卫阵容/次数与能量价格/排行奖励，
> 入口 type 844/0x34c 65 级可达但 info state=0 阻断进图、info+5/rank+2 非连续
> 应答未登记），无代码/schema 改动、无新增持久化 phase，仍 **schema v85 /
> 538 条断言**。
> M54 A3 切片 37 完成 `PM_ThemeBossManager` 主题BOSS/王者Boss 14 条请求取证
> 冻结（仅 `themeboss_activity` 9 行展示资源、`themeboss_boss` 1 行骨架路径、
> `themeboss_donate` 14 行捐献分值、`themeboss_equip` 308 行白名单、
> `themeboss_qte` 7 行 QTE 分值、`voncher_description` 28 行代金券文案/价格，
> 缺活动开放/进度目标与 BOSS 血量/QTE 次数/阶段与排行奖励/历史与首杀/全服
> 排行/代金券钱包与核销，入口依赖 commonconfig 100 级或 VIP3 且 info endTime=0
> 阻断主界面，13 条保留 generated stub、`discount_ticket_info` 沿用 M44 空券
> 列表），无代码/schema 改动、无新增持久化 phase，仍 **schema v85 /
> 538 条断言**。
> M54 A3 切片 38 完成 `PM_ZoomMapManager` 世界地图/异兽入侵 9 条请求取证
> 冻结（仅 `guandu_map` 38 路点/104 条边与 `evilorg_bossType` 7 行 Boss 立绘，
> 缺活动时钟/Boss 刷新点与数值/战斗与奖励/雷达/排行与奖励/地图位置持久化，
> 5 组 +2 非连续应答 `0x5e27→0x5e29` 等未登记，入口 `PM_NodeBigZoomMapEntrance`
> 与 `taskFunctionJump(0x356)` 可达但 `time` 全 0、`role_big_map_key` 恒 0、
> `info` 空列表阻断异兽玩法，9 条保留 generated stub），无代码/schema 改动、
> 无新增持久化 phase，仍 **schema v85 / 538 条断言**。
> M46g 收口（`0x4D61` 真实进度）将 schema 升至 v86，新增幂等
> `medal_progress(role_id,battle_damage)` 表 + v85→v86 迁移；phase 79 增加
> `123456789` 累计伤害落库、SIGKILL 后 type 17/21 进度 `888`/`1` 与 reload
> 断言、v85 回拨删表后重建进度归零、v54 旧库一并重建 `medal_progress`；
> phase 81 在领 type 17/21 任务前先注入真实伤害。断言共 **539 条**；schema v86；`stub_report` 401-855（新口径仅统计 protocol 命令，测试钩子 0xF005 不计入）。

> M54 A4 新增 phase 139（新号闭环 + SIGKILL 恢复，无 schema 改动）：fresh DB
> 新账号 login → 免费箱抽精灵/装备 → 上阵 → 经验果 → 副本 30001/30002 → 星箱 →
> 商店购买 → 精灵/训练师装备 → 强化 → 再战；SIGKILL 后断言 currencies、精灵
> level/exp、编队、`item_equip`/`item_level`、副本 restTimes=28、星箱 bitmask、
> schema v86 与表行数全部保留。全套断言共 **541 条**；schema 仍 v86。
>
> M54 A4 追加 phase 140（near-current 迁移 v84→v86，无 schema 改动）：复用
> phase 139 的新号经济状态，仅删除 v85 `role_bounty_*` 三表与 v86
> `medal_progress` 并回拨 `PRAGMA user_version=84`；重启后断言四表重建、
> `medal_progress` 归零（迁移前 1242），且 `role`/`item`/`ger`/`item_equip`/
> `item_level`/`role_formation`/`dungeon_clear`/`dungeon_attempt` 行与角色
> 协议快照（货币、背包、精灵、编队、副本次数/星箱）全部保留。全套断言共
> **543 条**；schema 仍 v86。

Type-105 背包拆行口径（v43，无 schema 变更）：`WriteItemBag` 对 Type-105 按份输出
`count=1` 行（0 号保留 legacy uid `== item_id`，其余 `PlaneCopyUid = 0x100000000 |
item_id<<16 | i`，上限 500 行），`ResolvePlaneItemUid` 在装备/合成时还原 itemID；
`PushItems`/`PushItemCounts` 遇 Type-105 降级为 `0x2984` 全量刷新，合成成功
`pre_push` 一次全量刷新、不再发 `0x2976`。加载时 `0x5B09 cs_plane_item_equip` 以
`0x5B0A`（与 `sc_item_equip` 同布局）返回 `plane_equip` 中有效行的 EquipRecord，
`pos=slot`、`ger_id=0`，供客户端恢复 `ItemData+0x48`；planeID 由 `0x5B0C` 设置。

## 差距（按优先级）

### P0-1 状态变更必须落库 —— **已完成**

审计过的 mutating handler（`grep -n "role->" src/world.cpp` 逐条看）：

| handler | 改什么 | 现在 |
|---|---|---|
| `OnBattleChallenge` | 能量、经验、金币、最高关卡、battle_log | 应答前 `SaveRole` |
| `OnBattleResetDungeon` | 最高关卡 | 应答前 `SaveRole` |
| `OnItemUse` | 背包、精灵经验（**原来漏存**）| 应答前 `SaveRole` |
| `OnNanmGetReward` | 金币、`claimed` | 应答前 `SaveRole` / `SaveNanmEntry` |
| `OnRoleSelectGer` | 新建精灵 | 立即 `SaveRole` |
| `EnsureStarterInventory` | 补阵型宝石 | 立即 `SaveRole` |
| `OnNanmFight` | 榜单、最后一击 | `SaveNanmEntry` + `SaveNanmSeason` |
| tick | 能量恢复、自动存档 | 每 20 tick 全量 `SaveRole` |

判据（阶段 8，已绿）：喝完经验果 + 打一关 → **`SIGKILL`**（不是 SIGTERM，
否则证明不了不是退出钩子救的）→ 重启 → 背包 −1、能量 −6、经验不变。

### P0-2 新列要能升级旧库 —— **已完成**

`Repository::Open` 现在走 `Migrate()`：

- `PRAGMA user_version` 记架构版本（当前 `kSchemaVersion = 86`，见
  `src/repository.cpp`），高于本二进制的库拒开；
- v0 → v1：跑一遍幂等 DDL（建缺的表，旧库等于盖章）；P0-2 最初验收只有
  v1 → v2（`ALTER TABLE role ADD COLUMN energy_updated_at ...`）；此后每次新表/新列
  都沿用同一 `Migrate()` 链递增到 v86，逐版本证据见上方表格与 `M*.md`；
- `journal_mode=WAL` 在文件里、`foreign_keys=ON` 是**每连接**设置，两者每次打开都执行。

判据（已写进 `persistence_check` 阶段 6）：脚本用 v1 DDL 现场造一个旧库
（`老角色 / 7级 / 1234金币 / 55能量 / 最高关卡3`）→ 新二进制启动 →
`user_version == 2`、整行原样、`energy_updated_at = 0`、登录后金币仍是 1234。

规矩：以后每次加列/加表 = `kSchemaVersion`+1 + `Migrate()` 加一步 +
阶段 6 式断言 + 本文件表格加一行，**同一个提交**。

### P0-3 离线能量恢复 —— **已完成**

现状（改前）：tick 每 6 分钟给**在线**角色 +1（`kTicksPerEnergy`），下线/重启期间
不恢复，“关掉服务器睡一晚”等于什么都没发生。

现在：`World::RegenerateEnergy(role, now)` 一个函数，在线 tick、登录、扣能量前
三处共用：

- `gained = (now - energy_updated_at) / 360`，`energy = min(120, energy + gained)`，
  `energy_updated_at += gained * 360`（余数留着，不丢时间）；
- 满能量时把时钟钉在 `now`，之后扣能量重新起算，不补“满着的那段时间”；
- `energy_updated_at == 0`（v2 迁移出来的老行）只把时钟起在 `now`，不倒贴；
- tick 里不再是“每 7200 tick +1”的特例，而是每 tick 做一次除法（角色数很少，
  代价可忽略）；`kTicksPerEnergy` 已删除，换成 `kEnergyRegenSeconds = 360`。

判据（阶段 7，已绿）：服务端停着的时候把 `energy=10 / energy_updated_at=-3h`
写进库 → 启动登录 → `energy=40`（30 点按 360s 补齐）；再把时钟拨到 −100h →
`energy=120`（封顶）。

### P1-1 「前回战报」—— **已定性：不是赛季留档，不需要历史表**

原本的假设（两个页签 = 当前赛季 / 上一赛季）被反编译否掉：

- `0x307D`（`TK_EventManager::sc_nanm_last_info_win @0x1c69cd0`）把解析结果写进
  `TK_EventData::getEventLastReport()` 返回的 **`TK_EventLastReport`**；
- `TK_EventLastReport` 全文只有**一份**数据：`setBossLevel/setBossMaxHp/
  setGerTypeID/setInterValSec` + `getHuaInfoList()` + `getLuckyRoleList()`，
  没有任何“赛季 id”或第二套列表；
- `TK_NodeHuLaoPreReport::onResetWnd @0x1dbeb40` 里所有行、幸运奖、
  Boss 三件套都从这一个对象取；`create(int,bool)` 的 int 落在 `+0x2f0`，
  只用来选“哪个活动的事件模板”（`0` = 胡老/试炼、`2` = nanm），不是页签；
- `cs_nanm_last_info`(0x307B) 那 4 字节是客户端数据对象 `+0x68`，全客户端
  **没有一处写它**，恒为 0。

结论：`前回战报` = **上一场战斗的战报**（`last_info` 的字面意思），
`当前战报` 显示的是当前赛季的 Boss 状态（Boss 卡 + 「（Boss重生中）」+「战斗还未开始」，
数据来自 `0x3072` 与 reborn/stop 系列）。所以：

- 不需要 `world_boss_history`，客户端也**没有地方**显示“上一赛季”；
- 我们现在的 `0x307D` 发的是赛季聚合榜（最后一击 + 贡献榜），填的就是
  `前回战报` 那一页——语义上是“最近一次战报”的合理近似；
- 赛季翻篇后 `前回战报` 变空是**符合**客户端能力的（阶段 4 已断言）；
- 真要更贴合，需要按“每一场战斗”记录伤害（`battle_log` 加一列或新表），
  属于内容增强，不属于持久化。

### P1-2 世界BOSS 赛季参数进表 —— **已完成**

`world_boss_season` 在 schema v3 多了 `boss_type / boss_level / max_hp /
duration / reward_gold` 五列；`World` 把它们读进 `nanm_boss_type_` /
`nanm_boss_level_` / `nanm_max_hp_` / `nanm_duration_` / `nanm_reward_gold_`，
面板（0x3072）、战报（0x307D）、伤害封顶、翻篇时长、领奖金额全部读这几个成员。
`world.hpp` 的 `kNanm*` 只剩“新赛季默认值”一个用途。

判据（阶段 9，已绿）：库里改成 `max_hp=2000000, boss_level=20, reward_gold=7000`
→ 重启后面板 `maxHp=2000000 / level=20`，领奖 `+7000`。

### P2 存档健壮性 —— **基本完成**

- `PRAGMA journal_mode=WAL` 每次打开都设（在文件里，但设一次不亏）；
  `foreign_keys=ON` 是**每连接**设置，必须每次打开都设。
- 启动 `PRAGMA quick_check`（`Repository::CheckIntegrity`），只打日志不阻断：
  单机服不该因为一页坏数据就起不来，但必须留在日志里。
- 退出时（SIGTERM）把 `roles_` 全量存一遍 —— 早已在 `World::Stop()` 里，
  现在确认过（`Stop()` 在 join tick 线程后加锁遍历 `roles_`）。
- 断线重连：`EnsureRoleBound` 会把没有 `cs_account_login` 的会话绑到第一个角色，
  行为明确，保持。

判据：`persistence_check` 阶段 2–5（SIGTERM 重启）+ 阶段 8（SIGKILL）已绿。

## 验收矩阵（M7 完成 = 全绿）

| # | 场景 | 期望 |
|---|---|---|
| 1 | 打一场 + 领奖 → 重启 | 金币、榜单、战报、领奖标记不变，赛季结束时间不变 |
| 2 | 换角色打最后一下 → 重启 | 「最后一击」仍是那个角色 |
| 3 | 打一关 → 重启 | 能量 −6、最高关卡 +1、背包不变 |
| 4 | 请求后立刻 `kill -9` → 重启 | 该请求的效果在（**已绿**，阶段 8）|
| 5 | 旧库 → 新二进制 | 数据不丢，新列有默认值，`user_version` 升级（P0-2） |
| 6 | 时间往前拨 3 小时 → 重启 | 能量按 360s/点补齐（P0-3） |
| 7 | 强制翻篇 → 看两个页签 | 当前为空、前回有上一届（P1-1） |
| 8 | 改库里的 `max_hp` → 重启 | 面板 HP/百分比跟着变（P1-2） |

**M7 完成**：1–6、8 有断言（`persistence_check` 阶段 1–9，28 条）；7 定性为
“客户端没有第二套榜单”，不需要实现；P2 的 quick_check 与退出全量存档已落地。

## 纪律

- 任何新表/新列，**同一提交里**必须有：迁移步骤 + 断言 + 文档表格的一行。
- 断言只认“重启后仍成立”的事实，不认内存状态。
- 不再用“删库重来”当迁移方案。

## 迁移记录

> 2026-12-22 文档整理：v13..v52 的逐版本迁移流水已移除，避免与各模块文档和
> `ARM64_CHECKLIST.md` 重复；当前表结构、断言阶段与版本对应见上方表格。
> 需要旧迁移流水原文时从 git 历史取回。
