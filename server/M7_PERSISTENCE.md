# M7 · 持久化规格（唯一权威）

> 之前全仓只有 `HANDOFF_M5.md:117` 一句“M7 = 持久化”。本文把 M7 定死：
> 要做到什么、怎么算过、怎么验。**动手前先读这一份**，
> 进度与坑仍记在 `HANDOFF_NEXT.md`（§1/§5/§8）。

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
| `plane_equip` (v42) | role_id, plane_id, slot (1..4), item_id (Type-105 道具 id)；PK (role_id, plane_id, slot) | 0x5b05 装备/移动（同槽幂等、先清同道具其他槽）、0x5b07 卸下、0x5b0b 信息帧（清理失效行）修改后 `SaveRole`；仅模板 6..55（有 `plane_equip_sign` 行）可装 | 阶段 51c |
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
| `friend_energy` (v35) | owner_id, day, other_id, sent, pending | 0x2ddd 送体力（写自己 + 对方的行）/ 0x2de0 领取（只清 `pending`）；次数另记 `role_daily` key 6/7 | 阶段 44 |

验收脚本：`python3 tools/persistence_check.py`（phase 51d/53/54/55/56/57/58/59/60/61/62/63/64/65/66/67/68/69/70/71/72/73/74/75/76，266 条断言，末行
`ALL CHECKS PASSED`）。**任何 M7 改动都必须先让它和新断言一起绿。**

Type-105 背包拆行口径（v43，无 schema 变更）：`WriteItemBag` 对 Type-105 按份输出
`count=1` 行（0 号保留 legacy uid `== item_id`，其余 `PlaneCopyUid = 0x100000000 |
item_id<<16 | i`，上限 500 行），`ResolvePlaneItemUid` 在装备/合成时还原 itemID；
`PushItems`/`PushItemCounts` 遇 Type-105 降级为 `0x2984` 全量刷新，合成成功
`pre_push` 一次全量刷新、不再发 `0x2976`。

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

- `PRAGMA user_version` 记架构版本（`kSchemaVersion = 2`），高于本二进制的库拒开；
- v0 → v1：跑一遍幂等 DDL（建缺的表，旧库等于盖章）；
- v1 → v2：`ALTER TABLE role ADD COLUMN energy_updated_at INTEGER NOT NULL DEFAULT 0`；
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

## 迁移记录（最近，2026-12-21）

- **schema v48（109 商店补齐 0x29D6/0x29E0/0x29E2/0x29E4/0x29E7/0x29EC/0x2657/0x2EBC，
  2026-12-20）**：`role` 新增 `union_coin/resolve_coin/honor/fly_stone/practiceland_point`
  （五列条件 `ALTER TABLE`，旧库默认 0），新增 `shop_refresh(role_id,shop_id,refresh_sec)`
  与 `shop_limit_use(role_id,shop_id,use_times)`（`CREATE TABLE IF NOT EXISTS`）。
  `LoadShopPurchases/LoadShopState` 接入两个 SELECT 入口，`SaveRole` 同事务
  `SaveShopState`；`WriteRoleSnapshot` 字段 43/45/46/54/58 回填真实值。`persistence_check.py`
  `SCHEMA_VERSION=48`，phase 58 两条断言：注入钱包后登录快照/公会限购/50000 刷新扣费
  与推送/计数，SIGKILL 后全部保持；v38→v48 迁移测试额外 DROP 两表五列后断言重建
  且默认 0。完整运行末行 `ALL CHECKS PASSED`（225 条）。
- **schema v47（旧签到 113 0x50DD/0x50E0，2026-12-20）**：新增
  `legacy_sign(role_id, month, signed_days, last_day, PK(role_id, month))` 与
  `legacy_sign_sum(role_id, month, threshold, PK(role_id, month, threshold))`
  （v46→v47 幂等 `CREATE TABLE IF NOT EXISTS`）；`Role` 新增
  `legacy_sign_month/days/last_day/sums/dirty`，`SaveRole` 内 `SaveLegacySign`
  同事务 upsert，`LoadRoleByAccount`/`LoadRoleById` 走 `LoadLegacySign` 读最新
  month。`persistence_check.py` `SCHEMA_VERSION=47`，phase 57 断言：新角色
  0x50DD 月签行 28..31/累计档位 5..30、0x50E0(1,1) 发 day1 金币 50,000,000 并写
  `legacy_sign(month,1,today)`、重复/未达 5 天拒绝；停服把 `signed_days` 置 5，
  重启后 0x50E0(2,5) 发 day5 徽章 200,000 并写 `legacy_sign_sum(5)`，重复拒绝；
  SIGKILL 后行/档位/货币保持；v38→v47 迁移测试先 DROP 两表再断言重建且 0 行；
  完整运行 **223** 条断言末行 `ALL CHECKS PASSED`。
- **schema v46（M27 传奇扭蛋 0x2EFE/0x2F00，2026-12-20）**：`role` 新增
  `ticket INTEGER NOT NULL DEFAULT 0`（v45→v46 幂等 `ALTER TABLE`；两条 SELECT
  追加 `ticket` 列，`SaveRole` 绑定 `?19`，id 变 `?20`）；`sc_role_info` 字段 53
  回填该值，`sc_role_update_ticket 0x27B3` 推送余额。`persistence_check.py`
  `SCHEMA_VERSION=46`，phase 56 断言：DB 置 3080 点券 → 0x2F00 回 280/2800、
  单抽/十连扣费且奖励行与 `showGer` 池一致、`ger` 增 11、DB `ticket=0` → SIGKILL
  后余额/价格/精灵保持且空钱包再抽 status 2；v38→v46 迁移额外 `DROP COLUMN ticket`
  再断言重加列默认 0；完整运行 **220** 条断言末行 `ALL CHECKS PASSED`。
- **schema v45（M15 新签到切片 4 老虎机/抽奖池/筹码，2026-12-20）**：
  新增 `dsign_lottery(role_id PRIMARY KEY, chips, pool_lv, pool_draws, draw_day,
  pool_left)`（v44→v45 `CREATE TABLE IF NOT EXISTS`）；`Role` 新增
  `dsign_chips` / `dsign_pool_lv` / `dsign_pool_draws` / `dsign_lottery_day` /
  `dsign_pool_left` / `dsign_lottery_dirty`，`SaveRole` 同事务 upsert，dirty
  清空；`0x4206 info` 的 `LeftDrawCount/PoolLv/PoolLvUpLeftTimes/ChipNum`
  改由该行驱动。`persistence_check.py` `SCHEMA_VERSION=45`，phase 55 断言：
  0x4212 抽一条 level-1 奖励并写 `dsign_lottery=(0,1,1,today,0)`、0x4216
  type 1 100 钻→10 筹码、0x4214 投注 5 按 `ChipNum-bet+payout`、0x4216
  type 2 2 筹码→18 钻，SIGKILL 后行/筹码/钻石/背包保持且再抽 status 2；
  v38→v45 迁移额外 DROP 并检查 `dsign_lottery` 表存在且 0 行；完整运行
  **218** 条断言末行 `ALL CHECKS PASSED`。
- **无 schema 变更（M27 legacy 旧版扭蛋 4 命令，2026-12-20）**：
  `cs_box_shop_view 0x2ef6` / `cs_box_shop_refresh 0x2ef8` / `cs_box_shop_get 0x2efa` /
  `cs_box_free_get 0x2efc` 的每层/模式 offer 计数复用现有 `role_daily` 表
  keys 17..25（`17 + layer*3 + slot`，slot 0 物品/mode 0/3/4、1 钻石单抽、2 钻石十连），
  免费次数复用 keys 9/11/13；不发新列/新表。`persistence_check.py`
  `SCHEMA_VERSION=44` 不变，phase 54 断言 preview/refresh/get/free_get 一致、
  写库 keys 17/21/11 = 2/1/1、SIGKILL 重启后 view2/背包/ger 保持且再次免费 status 2；
  完整运行 **213** 条断言末行 `ALL CHECKS PASSED`。
- **无 schema 变更（M23 切片 5，2026-12-20）**：龙穴飞行 0x3a14/0x3a16、聊天
  0x3a2b/0x3a2c 的飞机位置与聊天 ring 只放会话内存；`dragon.sign` 仍用 v31 已有列，
  但 0x3a12 进图时会在 `sign==0` 时自动置 1 并 `SaveRole`（显式 0x3a21 仍清 0）。
  `persistence_check.py` 的 `SCHEMA_VERSION=44` 不变，完整运行 **212** 条断言
  （含 phase 53 `maintask_claim` 与 v38→v44 迁移）末行 `ALL CHECKS PASSED`。
- **schema v44**：新增 `maintask_claim(role_id, task_id, PRIMARY KEY(role_id, task_id))`
  （v43→v44 `CREATE TABLE IF NOT EXISTS`；`LoadMaintaskClaims`/`SaveMaintaskClaims`
  读写，`SaveRole` 同事务只插 dirty 的已领 id，`ON CONFLICT DO NOTHING`）。
  `persistence_check.py` `SCHEMA_VERSION = 44`，phase 53 断言：`0x4011` 首行 1001 1/1、
  依次 `0x4013` 领 1001/1002/1003 各 3 条奖励、钱包 +5,500,000 coin 与 20072/20073
  各 +1650、DB `maintask_claim == [1001,1002,1003]`、`0x4012` 推到 1004 (1/2) →
  SIGKILL 重启后 `0x4011` 仍 1004 (1/2) 且重领 1001 status 3、背包/钱包不变；
  v38→v44 迁移断言额外检查 `maintask_claim` 表存在且 0 行（旧库先 `DROP TABLE`）。
- **schema v43**：新增 `plane_skill_cd(role_id, skill_id, use_time, PRIMARY KEY(role_id,
  skill_id))`（v42→v43 `CREATE TABLE IF NOT EXISTS`；`LoadKaros`/`SaveKaros` 读写，
  `SaveKaros` 先按 role 清空再插入）。`KarosState` 新增 `std::map<uint16_t,uint32_t>
  plane_skill_cd`（按 skill id 键，避免 Type-105 解锁顺序变化串冷却）；`KarosSkillRows`
  读取时清理 `use_time <= now` 的过期项并置 `karos_dirty`，`PushKarosSelf`/`OnKarosSelf`
  与 `OnKarosUsePlaneSkill` 成功后 `SaveRole`。`persistence_check.py` `SCHEMA_VERSION = 43`，
  phase 51d 断言：0x3a08 使用技能 status 0/pos 1/useTime 落在 now..now+260、再次请求 status 4、
  `0x39e5` 技能行带 use_time、DB `plane_skill_cd == [(skill_id, use_time)]` → SIGKILL 重启后
  `0x39e4`/`0x39e5` 仍返回同一 use_time 且再次请求 status 4；v38→v43 迁移断言检查
  `role_flag`/`karos_plane`/`plane_equip`/`plane_skill_cd` 表、`karos.plane_level` /
  `special_display_type` 列默认值与 0 行。
- **schema v42**：新增 `plane_equip(role_id, plane_id, slot, item_id, PRIMARY KEY(role_id,
  plane_id, slot))`（v41→v42 `CREATE TABLE IF NOT EXISTS`；`LoadKaros`/`SaveKaros`
  读写）。`persistence_check.py` `SCHEMA_VERSION = 42`，phase 51c 断言：0x5b05 把 23201
  装到 `(6,2)` + 0x5b0d mode 0 把 23202×5 合成 23302，落库 `plane_equip == [(6,2,23201)]`
  与背包/金币/推送一致 → SIGKILL 重启后 0x5b0b 仍返回 `(6,2,23201)`、背包 5:1 与金币
  保持；v38→v42 迁移断言检查 `role_flag`/`karos_plane`/`plane_equip` 表与
  `karos.plane_level`/`special_display_type` 列且 `plane_equip` 0 行。
- **schema v41**：`karos` 新增 `special_display_type INTEGER NOT NULL DEFAULT 0`，
  新增 `karos_plane(role_id, plane_id, valid_time, PRIMARY KEY(role_id, plane_id))`
  （v40→v41 先 `PRAGMA table_info(karos)` 幂等检查后 `ALTER TABLE`，再
  `CREATE TABLE IF NOT EXISTS`；`LoadKaros`/`SaveKaros` 读写 `special_display_type` 与
  `karos_plane`）。`persistence_check.py` `SCHEMA_VERSION = 41`，phase 51b 断言：
  0x3a31 解锁 7 天 + 永久 → 0x3a06 选飞机后 DB `karos_plane == [(9,-1),(11,exp7p)]`、
  `special_display_type == 9` → SIGKILL 重启后 `0x39d7` 触发的 `0x3a33` 仍带 9/11 且
  再选 11 成功；v38→v41 迁移断言检查 `role_flag`/`karos_plane` 表与
  `karos.plane_level`/`special_display_type` 列。
- **schema v40**：`karos` 新增 `plane_level INTEGER NOT NULL DEFAULT 1`（v39→v40 先看
  `PRAGMA table_info(karos)` 再 `ALTER TABLE karos ADD COLUMN plane_level ...`，幂等；
  `LoadKaros` 读回并把 ≤0 归一化为 1，`SaveKaros` 的 INSERT/ON CONFLICT 追加 `?10`）。
  `persistence_check.py` `SCHEMA_VERSION = 40`，phase 51 断言：0x39d3 升级扣 5,000,000 金币 +
  1000 钻石后线缆/库中 `plane_level=2`，SIGKILL 重启后 `plane_level=2`、技能行 1001、
  背包 23101 与钱包保持；另起一份删除 `plane_level`、`user_version=38` 的旧库启动迁移到
  v40 后 `role_flag` 表存在、`karos.plane_level` 列存在且所有旧行默认 1、位图回答 0。
- **schema v39**：新增 `role_flag(role_id, kind, flag_key, flag_value, PRIMARY KEY(role_id,kind,flag_key))`
  （v38→v39 `CREATE TABLE IF NOT EXISTS`；kind 1 `PM_CommonDataManager` 宝典/通用位图，kind 2
  `TK_TutorialManager` 主线教程位图；`LoadRoleFlags` 在 `LoadHandbookReads` 后载入，`SaveRoleFlags`
  并入 `SaveRole` 事务并清 dirty）。`persistence_check.py` `SCHEMA_VERSION = 39`，phase 50 断言
  key (kind,key) 查询/设置、SIGKILL 后 `role_flag` 与快照保持、未知 key 0，以及一份去掉
  `role_flag` 的 v38 旧库启动迁移到 v39 后表存在且位图回答 0。
- **schema v38**：`role` 新增 `coin_buy_times INTEGER NOT NULL DEFAULT 0`
  （v37→v38 单条 `ALTER TABLE`；`role` 两条 SELECT 尾部追加列、`SaveRole` 绑定
  `?18`；v1 旧库顺序迁移到 38）。`persistence_check.py` `SCHEMA_VERSION = 38`，
  phase 49 断言：招财 1 次 + 活动中心领 slot1 → SIGKILL → 重启后
  `coin_buy_times=1`（快照字段 31 一致）、金币/体力、`role_daily` key 14/15/16、
  再领 slot2 成功/slot1 返回 3；另起一份 v37 库（去掉该列、`user_version=37`）
  启动后 `user_version=38`、`coin_buy_times=0`、role 行保留。

- **无 schema 变更（M29 分解炉 115，2026-12-20）**：五条 `ItemManager` 分解命令
  `0x2994/0x2997/0x2999/0x299B/0x299D` 的 pending 分解状态只保存在进程内
  `World::pending_decomposes_`（重启即失效，旧 decomposeID 返回 2），输入消耗与
  徽章/奥义结晶钱包/背包奖励都走 `Role` 原有 `SaveRole`，不发新表/新列，schema 仍
  v48。`persistence_check.py` phase 59 断言：seed 钻石 5000 + 材料 → `0x2994` 后
  DB role `(5000, badge, resolve_coin)`、背包 11001=1/20132=800、材料与药剂消耗；
  `0x2999` 消耗最后药剂并替换奖励（再发返回 5）；`0x2997` 扣 30 钻石（4970）替换
  奖励且 DB 一致；SIGKILL 重启后钱包/背包/库保持、pending ID 与 by_money 返回 2，
  `user_version=48`；完整运行 **229** 条断言末行 `ALL CHECKS PASSED`。

- **无 schema 变更（M30 合成炉 103，2026-12-20）**：`cs_combine_do 0x3391`、
  `cs_combine_info 0x3397`、`cs_combine_mega_info 0x3399`、`cs_combine_do_mega 0x339C`、
  `cs_combine_decompose_birds 0x339E`、`cs_combine_evolution 0x33A0`、
  `cs_ger_mirror_info 0x28EF`、`cs_ger_mirror_convert 0x28F1`、`cs_ger_mirror_commit 0x28F3`
  全部复用现有 `Role`（钱包/背包/精灵）与 `SaveRole`；合成镜像 pending 同分解炉只存
  进程内 `World::pending_mirrors_`（重启失效），故 schema 仍 v48。
  `Repository::SaveGers` 的 UPDATE 补写可变 `type_id`（mega / mirror commit 原地改
  type_id，SIGKILL 后必须保持）。`persistence_check.py` phase 60（3 条断言）：SQL 注入
  金币 60M/钻石 5000、7030×3/16401×3/22056×100、4×47150（等级 1/100/200/300）及
  5020、7090；验证 kind9 → 38060、birds 38060 → 22058、kind7 → 16501、mega 5020→7190、
  mirror convert/commit 扣 2000 钻石后 SQL 行与钱包；SIGKILL 重启后钱包/背包/精灵保持，
  mirror pending 失效（info 归零、commit 返回 3），`user_version=48`；完整运行 **232**
  条断言末行 `ALL CHECKS PASSED`。

- **schema v49（M31 膜拜钻石兽 404，2026-12-20）**：`role` 新增 `worship_task_id /
  worship_seq / worship_task_fought / worship_fight_reward`，`guild` 新增
  `worship_day / worship_times / worship_reward`（共 7 列，旧行默认 0）；v48→v49 迁移
  按 `PRAGMA table_info` 条件 `ALTER TABLE`，`SaveRole/LoadRoleBy*` 与
  `SaveGuild/LoadGuilds`（INSERT 与 UPDATE 两条路径都写入）读写这些列。
  `persistence_check.py` `SCHEMA_VERSION=49`，phase 61 三条断言：SQL 清空公会/膜拜
  `role_daily`/今日 type6 任务并注金币 100000/钻石 700 → 建会后 info/limit，
  `0x343A type1` 派 61001、`role_daily(26)=1`、奖池 +5，SIGKILL 后 role
  `(worship_task_id=61001, seq=1, fought=0, reward=0)`、钻石、guild `(day, times=1,
  reward=5)` 与 `task_claims(61001,3)` 保持；注入 `worship_task_id=64001` →
  `0x343C` 挑战记 fought/reward，SIGKILL 后又 `0x343C` 返回 4，`0x4E89` 领取按
  `worship_fight_reward` 发钻石并扣池，role 膜拜列清零、guild pool 减少、今日行移除；
  guild `worship_day=0, times=9, reward=77` + 删除 `role_daily(26)` → `info` 跨天
  重置为 `(0,0,0)` 且 guild 行 `(new_day,0,0)` SIGKILL 后保持。v36/v37/v38 迁移
  fixture 均 DROP 这 7 列后验证升到 v49 且默认 0。完整运行 **235** 条断言末行
  `ALL CHECKS PASSED`，`user_version=49`。

- **schema v50（M32 联系GM 110，2026-12-20）**：新增 `feedback` 表
  （`id INTEGER PRIMARY KEY AUTOINCREMENT, role_id, title TEXT, content TEXT,
  created_at INTEGER`）与 `idx_feedback_role(role_id, created_at)` 索引；v49→v50
  迁移 `CREATE TABLE IF NOT EXISTS` + `CREATE INDEX IF NOT EXISTS`。
  `Repository::SaveFeedback` 插入受理的反馈，`LastFeedbackAt` 读取该角色最近一次
  `created_at` 供 600 秒服务端节流。`persistence_check.py` `SCHEMA_VERSION=50`，
  phase 62 三条断言：`cs_role_suggest_open 0x2794` 回 `(1, True)`、`cs_role_suggest
  0x2796` 成功回 `(0, True)` 并把中文标题/正文写入 `feedback`（时间戳匹配当前 unix
  秒），SIGKILL 后 open 仍为 1、行内容与时间戳不变；600 秒内再次提交返回 `(1, True)`，
  再 SIGKILL 后仍拒绝且仍只有 1 行；SQL 把 `created_at` 回拨 601 秒后第二次提交回
  `(0, True)`，表内按顺序两行，紧接的第三次提交因新行冷却回 `(1, True)`，再 SIGKILL
  后两行保持、`user_version=50`。v36/v37/v38 迁移 fixture 均 `DROP TABLE feedback`
  后启动，v38 断言迁移后 `feedback` 表存在且 0 行。完整运行 **238** 条断言末行
  `ALL CHECKS PASSED`，`user_version=50`。
- **schema v51（M33 家园收尾，2026-12-20）**：7 条 `PM_HomeLandManager` 命令
  `0x5145/0x514B/0x514D/0x5150/0x5154/0x5156/0x5159` 全部真实实现，均相邻 +1，
  `frame.hpp` 无需改；`homeland` 新增 `homeland_point INTEGER NOT NULL DEFAULT 0`
  并新建 `home_task(role_id,template_id,kind,quality,task_level,target_num,point,
  name_id,state,assignee_id,owner_role_id,role_level,timeout,finish_time,
  ger1,ger2,ger3, PRIMARY KEY(role_id,template_id))` 与
  `home_cirrus(role_id,cirrus_index,is_win,timestamp,ger_id,cost_type,
  PRIMARY KEY(role_id,cirrus_index))`。`Load/SaveHomeTasks`、`Load/SaveHomeCirrus`
  并入 `SaveRole` 事务；任务种子 7 自己 + 5 悬赏懒生成，提交悬赏加家园点，
  魔藤 `isWin=1` 生产 / `3` 领取、兑换 100 点→20045，状态都在应答前落库。
  `persistence_check.py` `SCHEMA_VERSION=51`，phase 63 三条：新角色种子与提交/兑换/
  任务/魔藤生产跨 SIGKILL（DB `homeland_point=197500`、`home_task=12`、
  `home_cirrus=8`、row1 `(1,ts,ger,1)`），重启后领魔藤再 SIGKILL 保持 `isWin=3`；
  另建去掉新表/列的 v50 fixture 迁移回 v51，旧 `homeland` 行不变、新列默认 0、
  两表存在；v36/v37/v38 fixture 同步 DROP 新表/列。完整运行 **241** 条断言末行
  `ALL CHECKS PASSED`，`user_version=51`。

- **无 schema 变更（M34 成就 114，2026-12-20，仍 v51）**：`xml/task` type 3 共 205 条
  成就复用 `cs_task_get_info`/`cs_task_operate` 与既有 `task` 表，不新增表/列；
  `vertical_slice` **393 ×2**（+3 条 114）。`persistence_check` phase 31 增 1 条
  pinned 12:45 世界首领战斗后的 type-3 午间排名成就 `0x4E8C` 断言（仅 status 3 行、
  晚间 2202 行为 0）；新增 phase 64 三条（全新角色 20059 领取写 `task` 行
  `(4,2000)`、重复领取 status 4 空奖励、SIGKILL 重启后保持且不重复发奖），总计
  **245** 条断言末行 `ALL CHECKS PASSED`，`user_version=51`。规格
  `M34_ACHIEVEMENT.md`。

- **无 schema 变更（M35 查看他人信息，2026-12-20，仍 v51）**：`0x28B3→0x28B4`、
  `0x28CA→0x28CB`、`0x34D7→0x34D8`、`0x34D9→0x34DA` 均为只读查询，不新增表/列；
  `ResolveHomeRole` 在目标离线时从 SQLite 读回角色与精灵。`persistence_check` 新增
  phase 65 三条：目标登录后关闭并 SIGKILL 服务，重启后观察者读回目标名称/等级/
  战力/首发精灵记录（`0x28B3`/`0x34D7`）、`0x34D9` 空体、`0x28CA` 详情完整骨架与
  未建模区块全 0、未知 roleID 的结构完整空帧；总计 **248** 条断言末行
  `ALL CHECKS PASSED`，`user_version=51`。规格 `M35_VIEW_OTHER.md`。


- **无 schema 变更（M36 王者争霸基础帧，2026-12-21，仍 v51）**：`0x3481→0x3482`、
  `0x3485→0x3486`、`0x3496→0x3497` 三个基础帧均为只读或无状态 ack，不新增表/列；
  空赛季帧固定 11 字节，`0x3497` 为空体，既有 `0x348C` 淘汰赛 20 行仍由原 handler
  提供。`persistence_check` 新增 phase 66 一条：同一账号在 SIGKILL 前后验证
  openclose 回显 `1/0`、空赛季 11 字节且完整消费、get_fight_rec 空体，以及淘汰赛
  20 行的 rec_id/fight_type/选手行保持、角色快照不变；总计 **249** 条断言末行
  `ALL CHECKS PASSED`，`user_version=51`。规格 `M36_KINGRACE_BASIC.md`。

- **无 schema 变更（M37 公会成员权限与弹劾列表，2026-12-21，仍 v51）**：
  `0x3426→0x3427`、`0x344C→0x344D`、`0x340F→0x3410` 三个基础帧均为只读，
  不新增表/列，不写角色/公会/背包。`persistence_check` 新增 phase 67 一条：
  两账号建会/入会后验证会长权限 `[1..7]`、普通成员空权限、申请列表固定 `0/0`、
  弹劾列表 `allowed=1` 且只含非会长 roleID，并在 SIGKILL 重启重新登录后确认三项
  回包完全一致；总计 **250** 条断言末行 `ALL CHECKS PASSED`，`user_version=51`。
  规格 `M37_GUILD_MEMBER_POWER.md`。

- **无 schema 变更（M38 公会管理写命令，2026-12-21，仍 v51）**：
  `0x3407→0x3408`（kick）、`0x340D→0x340E`（change_notice）、
  `0x341D→0x341E`（change_member_power 1 转让 / 2 副会 / 3 降成员）、
  `0x3434→0x3435`（owner_impeach）、`0x3438→0x3439`（change_slogan）
  五个 STUB 改为真实 handler，全部复用既有 `guild` / `guild_member` 表，
  无新增表/列，无迁移 fixture 改动。`SaveGuild`/`SaveGuildMember`/
  `DeleteGuildMember` 失败时恢复内存状态；kick 同时清理 `guild_of_role_` 与
  目标 `role->guild_id`。`persistence_check.py` 新增 phase 68 两条：公告/口号、
  升副会权限 `[2,4]`、降职空权限、成员转让拒绝、成员弹劾后新会长权限 `[1..7]`、
  身份转回、第三账号入会/被踢，以及 SIGKILL 重启后 `0x3405` 公会行、
  `0x3426` 权限位图、SQLite `guild(owner_role_id,notice,slogan)` 与
  `guild_member(role_id,title)` 保持一致；总计 **252** 条断言末行
  `ALL CHECKS PASSED`，`user_version=51`。规格 `M38_GUILD_MANAGEMENT.md`。

- **无 schema 变更（M39 公会申请/搜索/日志/邀请，2026-12-21，仍 v51）**：
  `0x33FF→0x3400`（cancel_join）、`0x3401→0x3402`（agree_join）、
  `0x3403→0x3404`（refuse_join）、`0x3412→0x3413`（get_log_list）、
  `0x341B→0x341C`（search_by_family_name）、`0x3451→0x3452`（invite_request）
  六个 STUB 改为真实 handler。仅 `agree_join` 复用 `JoinGuild` 写入既有
  `guild_member` 表，其余不写库；无新增表/列，无迁移 fixture 改动。
  `persistence_check.py` 新增 phase 69 两条：日志空体、按原始公会名搜索、
  邀请/取消/拒绝/成员同意拒绝、会长 `agree_join` 新成员入会与三人公会行，
  并在 SIGKILL 重启重新登录后验证搜索仍返回 `curNum=3` 的同一公会、目标账号
  `0x3405` 公会行、SQLite `guild_member(role_id,title)` 三行一致；总计 **254**
  条断言末行 `ALL CHECKS PASSED`，`user_version=51`。规格 `M39_GUILD_APPLY_SEARCH_LOG.md`。

- **无 schema 变更（M40 StoneWar 基础信息帧，2026-12-21，仍 v51）**：
  `cs_stone_info 0x2A95→0x2A96` 改为只读默认帧 handler：`u8 isopen=0`、
  `u32 protectEndTime=0`、`u16 restAttackTimes=0`、`u16 maxAttackTimes=0`、
  `u32 nextRestTime=0`、`u16 restProtectTimes=0`、`u16 count=0`、
  `u16 tenFightUnlockLv=0`（共 19 字节），不写库、无新增表/列/迁移。
  `persistence_check.py` 新增 phase 70 一条：同一账号在 SIGKILL 前后
  `cs_stone_info` 均返回完整 19 字节默认帧且角色快照不变；总计 **255**
  条断言末行 `ALL CHECKS PASSED`，`user_version=51`。规格 `M40_STONEWAR_INFO.md`。

- **schema v52（M41 装备升/降装，2026-12-21）**：`item_equip(role_id, item_id, ger_id, pos)`，
  PK `(role_id,item_id)`、`UNIQUE(role_id,ger_id,pos)`；MVP 背包 uid==item_id 模型下
  一件物品一行装备记录（`ger_id=1000` 为训练师伪精灵，精灵位 `1..65`、训练师位
  `0x6f..0x72 / 0x79..0x7e / 0x83..0x8e`）。v51→v52 迁移把既有拥有 3503 且有精灵的
  角色补种 `(role_id, 3503, 第一只精灵 id, 33)`，保持旧阵型宝石装备状态；
  `LoadEquips`/`SaveEquips` 并入 `SaveRole` 事务（保存前剪掉物品或精灵已不存在的行），
  `PushBagRefresh` 在 `0x296D` 后补推全量装备。`persistence_check.py`
  `SCHEMA_VERSION=52`，phase 71 五条（总数 255 净 +4）：down 清槽后 SIGKILL 并重启仍为空、
  up 恢复 `3503@33` 落库、第二次 SIGKILL 后保持、既有 v50 fixture 迁移扩展验证到 v52 新表、
  新增 v51 fixture 迁移到 v52 验证补种；
  总计 **259** 条断言末行 `ALL CHECKS PASSED`，`user_version=52`。规格
  `M41_ITEM_EQUIP.md`。

- **无 schema 变更（M42 好友添加列表，2026-12-21，仍 v52）**：
  `cs_friend_get_add_list 0x2DBA→0x2DBB` 改为只读真实 handler，按
  `TK_FriendManager::parseExploreFriend` 输出 `u16 n`（当前 `0`）及行结构定义，
  本服其它角色都已视作好友故返回空列表；不写库、无新增表/列/迁移。
  `persistence_check.py` 新增 phase 72 一条：同一账号 SIGKILL 前后均返回
  `u16 0` 且完整消费、角色快照不变；总计 **260** 条断言末行
  `ALL CHECKS PASSED`，`user_version=52`。规格 `M42_FRIEND_ADD_LIST.md`。

- **无 schema 变更（M43 好友搜索，2026-12-21，仍 v52）**：
  `cs_friend_explore 0x2DC8→0x2DC9` 改为只读真实 handler，按 `parseExploreFriend`
  输出 `u16 n + n 行`，按名字子串搜索其它持久化 role 并排除自己，`canAdd=0`；
  不写库、无新增表/列/迁移。`persistence_check.py` 新增 phase 73 一条：复用
  M42 目标账号，SIGKILL 前后命中 1 行、未命中 `u16 0`、搜索账号角色快照不变；
  总计 **261** 条断言末行 `ALL CHECKS PASSED`，`user_version=52`。规格
  `M43_FRIEND_EXPLORE.md`。

- **无 schema 变更（M44 王者Boss折扣券信息，2026-12-21，仍 v52）**：
  `cs_titleboss_discount_ticket_info 0x4895→0x4896` 改为只读真实 handler，读
  `u32 selector`，回 `u32 scalar=0 + u16 n1=0 + u16 n2=0`（8 字节空帧）；本服无
  折扣券持有模型，不写库、无新增表/列/迁移。`persistence_check.py` 新增 phase 74
  一条：新账号 SIGKILL 前后回包均为同一 8 字节空帧且完整消费、角色快照不变；
  总计 **262** 条断言末行 `ALL CHECKS PASSED`，`user_version=52`。规格
  `M44_TITLEBOSS_DISCOUNT_TICKET_INFO.md`。

- **无 schema 变更（M45 拳动信息，2026-12-21，仍 v52）**：
  `cs_punch_info 0x5CF9→0x5CFA` 改为只读真实 handler，无请求体，回
  `u32 startTime=0 + u32 endTime=0 + u8 fightCount=0 + u16 n1=0 + u16 n2=0`
  （13 字节关闭态帧）；本服无拳动活动模型，不写库、无新增表/列/迁移。
  `persistence_check.py` 新增 phase 75 一条：新账号 `account + "pn45"` 在
  SIGKILL 前后均返回同一 13 字节帧且完整消费、角色快照不变；总计 **263**
  条断言末行 `ALL CHECKS PASSED`，`user_version=52`。规格 `M45_PUNCH_INFO.md`。

- **无 schema 变更（B7 原 UI 修正：RandomCombine 零金币成本，2026-12-21，仍 v52）**：
  `PlanRandomCombine` 改用 `Catalog::HasRandomCombineCost` 判断成本存在性，
  放行 `xml/item/RandomCombine` 的 `Item` star1..4 合法 0 成本；`vertical_slice`
  增 1 条 category-2 3 星零金币随机合成回归，当前 **414 ×2**；
  `persistence_check` 仍 **263** 条断言全绿，schema **v52**；规格 `M30_COMBINE.md`。

- **无 schema 变更（B7 原 UI 验收：109 商店补齐，2026-12-21，仍 v52）**：
  本次仅原 UI 验证，不改代码/表/断言；真机刷新写回
  `shop_refresh(1,6666)=1797883392`、`shop_refresh(1,50000)=1797883348`，
  `role.union_coin` 1000→950、`role.diamond` 20000→19950；`persistence_check`
  仍 **263** 条断言全绿，schema **v52**；规格 `M28_SHOP_FULL.md`。

- **无 schema 变更（B7 原 UI 修正：404 刷新替换激活任务，2026-12-21，仍 v52）**：
  `OnFamilyWorship` type2 允许 `worship_task_id != 0`，扣 1000 金币后按同 selector
  选下一条任务并 pre-push 旧行移除；`vertical_slice` 新增 fresh role
  `account+"w404r"` 断言，当前 **415 ×2**；`persistence_check` 新增 phase 76 一条
  （61001→61002、DB `(61002,2,0,0,99000)`/guild `(1,5)` 经 SIGKILL 保持），
  总计 **264** 条断言末行 `ALL CHECKS PASSED`，schema **v52**；规格 `M31_WORSHIP.md`。

- **无 schema 变更（M33 家园任务状态机收口 + M30 合成协议修复，2026-12-22，仍 v52）**：
  - M33 `OnHomeTaskOperate` 改为真实状态机：op1 自己 `state1→2` / 公共悬赏
    `state1/3→4`（上限 3、满回 6）；op2 自己 `state1→3` 上架悬赏不发点；
    op3 自己 `state2→1` 或悬赏 `state4→3`；`AdvanceHomeTasks` 到期按状态发
    `homeland_point`/重置并 pre-push `0x279F`，kind0 成功 pre-push `0x514C`；
    `EnsureHomeTasks` 种子公共悬赏 `state3` 并标 `homeland_dirty`。
  - `persistence_check.py` phase 63 重写为 3 条（任务状态机 + 计时结算 + 魔藤领奖
    两次 SIGKILL + v50→v51 迁移），总计 **266** 条断言；`vertical_slice.py`
    新增 72 专场/任务状态机/0x28AC/奖励行等覆盖，当前 **418 ×2**；
    build / `--self-test` / ctest 1/1 全绿；schema 仍 **v52**。规格
    `M33_HOME_TASK_CIRRUS.md` / `M30_COMBINE.md`。

- **无 schema 变更（B7 原 UI 结论：110 联系GM 入口不可达，2026-12-22，仍 v52）**：
  仅 UI 验收记录，无代码/表/断言变更；角色信息原面板无可见入口（CCB 有
  `onConnectGM`/`new_btn_gm01.png`，但 Frida 测得按钮上层 CCNode `visible=0`，
  坐标区被 ThemeBoss 菜单占据，点击仅发 `0x4859`），新聊天无 GM tab，
  日志 `0x2794/0x2796` 与 `feedback` 写入为 0；协议/持久化仍由 M32 既有断言
  覆盖（当前 418 ×2 / 266，schema v52），截图
  `artifacts/b7_20261221/m32_feedback_*_20261222.jpg`；规格 `M32_FEEDBACK.md`。
