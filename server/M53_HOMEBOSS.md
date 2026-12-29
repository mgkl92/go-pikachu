# M53 · 家园首领 HomeBoss（切片 1 只读快照 + 切片 2 主动循环）

状态：切片 1、切片 2 均已落地（2026-12-23）。当前 schema **v61**，新增
`role_homeboss` 表；日常条件 `601` 已接入 `role_daily` key 28。

## 1. 目标与边界

`PM_LayerHomeLandMain::onLoadingScene` 进入家园场景后会发 `cs_homeboss_info 0x3D55`；
客户端 `PM_HomeBossManager` 注册 `0x3D56 / 0x3D5A / 0x3D5C / 0x3D5E / 0x3D60`
（全部是请求 +1）。切片 1 先解除 `0x3D55` 的静默并回答合法关闭快照；切片 2 把
攻击、买次数、领奖、任务 `601` 和持久化闭环接通：

- `cs_homeboss_info 0x3D55 → 0x3D56`：固定两条 `PM_HomeBossData`；第一行是当前
  stage 的活首领/待领箱，第二行是关闭槽（`activTime=0`、合法卡片键 `bossType=2,
  dungeonID=1`），防止 `PM_HomeBossImage::getCard()` 空指针；
- `cs_homeboss_self 0x3D5B → 0x3D5C`：`u8 fightTimes, u8 buyTimes, u16 maxTimes,
  maxTimes × u16 buyCost`；
- `cs_homeboss_attack 0x3D59 → 0x3D5A`：请求 `u32 ownerRoleID + u8 bossNum`（客户
  端在 `ownerRoleID==0` 时填自己的 UID；`bossNum` 是 1/2 号 Boss 槽，不是
  `bossType`），成功返回 `u8 1 + u16 0 + structDatas 回放 + u16 0 +
  PM_HomeBossData 更新行 + u16 0`；扣一次战斗次数，写 `role_daily` key 28，
  击杀后 `reward_state=1`，并推 `0x4E8C`（条件 `601`）；
- `cs_homeboss_buy_times 0x3D5D → 0x3D5E`：请求 `u8 buyCount`，成功返回
  `u8 1 + u8 newBuyTimes`，失败返回 2/3（不足/越界统一拒绝）；按累计购买档位扣
  钻石；
- `cs_homeboss_get_reward 0x3D5F → 0x3D60`：无请求体；成功 `u8 1`，发奖并推进
  stage，随后推送钱包/道具帧与刷新后的 `0x3D56` 两行；无可领箱返回 2。

**边界**：`info` 对好友家园 (`target != 0 && target != self`) 仍只读快照；攻击/
买次数/领奖只允许操作自己家园（他人 `ownerRoleID` 返回 3）。官方配表没有给出
首领血量/奖励/购买阶梯，下面数值是服务端本地闭环参数，若后续有官方表证据再替换。
不改客户端侧 `PM_HomeLandInterface` / `PM_HomeBossManager`。

## 2. 反编译证据

- `PM_HomeBossManager::onServerMsgRecv` 注册 respond `0x3d56 / 0x3d5a / 0x3d5c /
  0x3d5e / 0x3d60`，分别对应 `sc_homeboss_info / attack / self / buy_times /
  get_reward`。
- `PM_HomeBossManager::sc_homeboss_info` 无条件创建两个 `PM_HomeBossData` 并
  `setBossNum(1/2)`，存入 `this+0x1a8/0x1b0`。
- `PM_HomeBossData::update @0x13eb93c` 线序：
  `u32 activTime, u32 fromeRole, u32 ownRole, u8 isRead, u8 rewardState,
  PM_RewardInfo(5×u32 + u16 item rows + u16 ger rows), u8 bossType, u8 dungeonID,
  u64 totalBlood, u64 nowBlood, string ownRoleName`。
- `PM_LayerHomeLandMain/sc_home_boss_info` 与 `PM_LayerHomeMainStruct/sc_home_boss_info`
  在 `activTime == 0` 时跳过 boss/email/box；`ownRole==0` 是自家园 Boss 节点条件，
  `nowBlood<=0 && rewardState==1` 建 `PM_NodeHomeBossBox`。`PM_NodeHomeBossBoss::onClick`
  用 `fromeRole == 当前 UID` 决定是否先播 `homeemail` 剧情；`requestFight` 把节点
  `+0x210`（目标家园 roleID，0 自家园时由 `cs_homeboss_attack` 换成自己的 UID）
  和 `+0x1e8`（Boss 槽号）发给 `0x3D59`。
- `PM_HomeBossManager::sc_homeboss_self` 读 `u8 fightTimes, u8 buyTimes,
  u16 maxTimes`，再按 `maxTimes` 读 `u16` 购买价格阶梯到 `this+0x18`。
- `PM_HomeBossManager::sc_homeboss_attack @0x13ebfa4` 读 `u8 flag`；`flag==1` 时：
  `u16 + TK_NetStructFight::sc_fight_request + u16`，客户端本地 `fightTimes--`，
  按 `lastBossNum` 更新 `boss1/boss2` 并置 `isRead=1`，再读 `u16 hasReward`
  （>0 时读 `PM_RewardInfo`），最后 `pushScene(PM_LayerDoubleBattle)`。
  `flag==2/3` 只 toast。`PM_HomeBossManager::cs_homeboss_attack` 写
  `u32 roleID + u8 bossNum`，设 `lastBossNum`。
- `PM_HomeBossManager::sc_homeboss_buy_times @0x13ec58c`：`status==1` 后读
  `u8 newBuyTimes`，客户端把 `fightTimes` 增加 `new-old`；`cs_homeboss_buy_times`
  的 `u8` 是本次购买数量，`maxTimes==3` 时 `maxTimes-buyTimes` 是剩余可买次数。
- `PM_LayerHomeLandMain/sc_home_boss_attack` 在 `lastBossNum==1`、Boss 死亡时把
  本地 `rewardState` 设为 1 并显示宝箱；`PM_NodeHomeBossBox::toGetReward` 无参发
  `cs_homeboss_get_reward`；`PM_HomeBossManager::sc_homeboss_get_reward` 只读
  `u8 status`（1 成功，2/3 toast），无回包其它字段。
- `xml/description/homeemail`：`bosstype` 1..3、`dungeuons` 11..15 / 21..25 /
  31..35；`xml/task` 条件 `601` 行 40032/40046/40064（目标 1）。

## 3. 服务端实现

### 3.1 本地闭环参数（`src/world.cpp`）

| 项 | 值 | 说明 |
|---|---|---|
| 每日免费战斗次数 | `kHomeBossDailyFights = 3` | `fightTimes = 3 + buy_times - fight_used` |
| 最大购买次数 | `kHomeBossMaxBuyTimes = 3` | `buyTimes` 为累计已买数 |
| 购买阶梯 | `50 / 80 / 110` 钻石 | `HomeBossBuyCostAt(index) = 50 + 30*index` |
| 关卡 | `kHomeBossStages = 15` | stage 0..14 → `bossType = stage/5+1`、`dungeonID = stage%5+1` |
| 首领 | `MakeEnemy(catalog, 2010, 1 + stage/3)` | stage 0..2 lv1，3..5 lv2 … 12..14 lv5 |
| 奖励（stage） | `200+100*stage` 金币、`20+5*stage` 钻石、`10+5*stage` 徽章、`2+stage` 个 `32024` 源质晶簇 | 通过 `GrantRewards` 发放；`PM_RewardInfo` 同步按此显示 |
| 每日任务计数 | `role_daily` key 28 | 每次成功 `0x3D59` +1，对应条件 `601` |
| 领奖推进 | stage+1，stage 14 后回到 0 | 领奖清空 `reward_state/is_read` 并重置新 Boss 血量 |

### 3.2 协议与状态

- `include/pkq/world.hpp`：新增/统一常量
  `kCmdHomeBossInfo 0x3D55 / kScHomeBossInfo 0x3D56`、
  `kCmdHomeBossAttack 0x3D59 / kScHomeBossAttack 0x3D5A`、
  `kCmdHomeBossSelf 0x3D5B / kScHomeBossSelf 0x3D5C`、
  `kCmdHomeBossBuyTimes 0x3D5D / kScHomeBossBuyTimes 0x3D5E`、
  `kCmdHomeBossGetReward 0x3D5F / kScHomeBossGetReward 0x3D60`，
  `kHomeBossDailyFights/kHomeBossMaxBuyTimes/kHomeBossStages`，
  `kTaskConditionHomeBossAttack = 601`、`kDailyHomeBossAttack = 28`。
- `include/pkq/domain.hpp`：`Role::HomeBossState { day, stage, hp, reward_state,
  is_read, fight_used, buy_times }` + `homeboss_dirty`。
- `src/repository.cpp`：`kSchemaVersion = 61`，幂等 `CREATE TABLE IF NOT EXISTS
  role_homeboss(role_id PK, day, stage, hp, reward_state, is_read, fight_used,
  buy_times)`，`LoadHomeBoss` / `SaveHomeBoss` 接入 `LoadRoleBy*` 与 `SaveRole`
  同事务；`SaveRole` 清 `homeboss_dirty`。
- `src/world.cpp`：
  - `OnHomeBossInfo`：响应 `0x3D56` 两行；自家园/指定自己 roleID 返回当前
    stage 活首领（`activTime = now+86400`，`fromeRole = owner.id`，`ownRole = 0`，
    `ownRoleName = owner.name`），好友只读时 `ownRole = friend roleID`；第二行
    关闭槽。
  - `OnHomeBossSelf`：每日首次访问按 `LocalDay` 重置 `fight_used/buy_times` 并
    落库；返回剩余战斗、累计已买、`maxTimes=3` 与价格阶梯。
  - `OnHomeBossAttack`：校验 owner/槽位/未领箱/次数；构造真实 1v1/6v6 回放
    （`WriteStructDatas`/`WriteTeamStructDatas`），按胜负推进血量与
    `reward_state`；写每日计数 28、`SaveRole`、回 `0x3D5A` 并推 `0x4E8C`。
  - `OnHomeBossBuyTimes`：按累计 `buy_times` 计算总价，扣钻石、写
    `kDailySpendDiamond`（条件 `145`）、`SaveRole`，成功回 `u8 1 + newBuyTimes`，
    不足/越界回 2。
  - `OnHomeBossGetReward`：只接受 `reward_state==1`；`GrantRewards` 发
    金币/钻石/徽章/32024，推进 stage 并清状态、`SaveRole`，回 `u8 1` 后推
    `0x2975/0x2976`、`0x277D/0x277F/0x27C3` 与刷新后的 `0x3D56`。
- `EvaluateTask`：新增 `kTaskConditionHomeBossAttack`，读取 key 28 并封顶到目标值。
- `protocol.yaml`：更新 `cs_homeboss_attack` 的 `ReadStructDatas / ReadHomeBossRow`
  响应元数据、`cs_homeboss_buy_times` 请求类型与 `cs_homeboss_get_reward` 推送说明；
  `cs_homeboss_info` 保持两条完整 `PM_HomeBossData` 字段序列。

## 4. 验证

- `cmake --build build -j`、`./build/pkq-server --self-test`、`ctest --test-dir build
  --output-on-failure`：通过。
- `python3 tools/skill_coverage.py --no-aux --self-check`：`SELF-CHECK PASSED`，
  `classification_coverage: 1483/1483`。
- `python3 tools/vertical_slice.py 12392 slice_m53s2`：**452 PASS / 0 FAIL**
  （M53 主动循环 4 条：fresh self/info、attack+601、claim+stage 推进、buy_times
  阶梯与上限拒绝；原切片 1 的 1 条已并入 fresh 断言，整体较上一轮 +3）。
- `python3 tools/persistence_check.py --port 12393 --db /tmp/pkq_m53_persist.db`：
  **324 PASS / 0 FAIL**（phase 88 现 5 条：v60→v61 迁移；fresh+attack 落库；
  SIGKILL 后状态/任务/拒再打；claim+buy 落库；第二次 SIGKILL 后全部保持）。
- `python3 tools/stub_report.py --no-log`：**297 implemented / 959 stubs**
  （新增实现 `0x3D59 / 0x3D5D / 0x3D5F`）。
- `git diff --check` 通过。

## 5. 剩余与后续

1. 官方配表若出现家园首领血量/次数/购买阶梯/奖励表，替换 §3.1 的本地闭环参数
   （当前所有数值集中在 `HomeBoss*` helper，不影响线格式）。
2. 好友家园攻击/领奖（跨角色写 `role_homeboss`）暂不做；当前 `0x3D55` 好友信息
   已可只读，攻击仅允许自有家园。
3. 日常条件 `601` 已完成；`900`/`902` 已在 M16 切片 9 接入。`xml/task` 仍缺口径的
   剩余条件（充值 `140`、符文 `115`、卡拉狄加/双子 `901`/`903` 已冻结、排位 `950`
   双打联赛已实现但缺日常计数）见 `M16_TASK.md` §4。
