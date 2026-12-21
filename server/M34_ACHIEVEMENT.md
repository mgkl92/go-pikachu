# M34 成就（xml/task type 3，PM_TaskSystemInterface）

> 状态：**协议级 + 持久化断言已完成**（2026-12-20）；**无新增协议、无 schema 变更**
> （`SCHEMA_VERSION` 仍 v51）。`114 成就` 复用 `cs_task_get_info 0x4E87` /
> `cs_task_operate 0x4E89` 与已有 `task` 表；本轮补齐 205 条成就条件的服务端判定，
> 并增加 `0x4E8C sc_task_notify_change` 的 **type 3** 推送（同一成就只弹一次）。
> arm64 原 UI（任务面板成就页签 / 成就完成弹窗）**尚未真机验收**，列入 B7 待补。
> 断言基线：`vertical_slice` **393 ×2**（原 390 + 3 条 114）、`persistence_check`
> **245**（原 241 + phase 31 的午间排名断言 + phase 64 三条）、build / `--self-test` /
> ctest 1/1 全绿；schema **v51**。

---

## 1. 目标与边界

**目标**：`114 成就`（`xml/task` type 3，共 205 条）在现有任务面板里如实显示进度、
可领取与已领取；条件满足时通过现有 0x4E8C 即时刷新，领取走现有 0x4E89 并落库。

**不新增协议**：客户端没有独立成就命令；`PM_AchievementInterface`（功能号 0x72）的
独立窗口在当前客户端无绑定，真正的成就页签在 101 任务面板（`PM_LayerTaskMain`）与
`PM_LayerAchievementWnd`，数据管理者 `PM_TaskSystemInterface`，协议就是任务六段协议。
本模块**不改 `frame.hpp` / `protocol.yaml` / `--self-test` 映射**。

**不包含**：
- 批量补全剩余协议桩的 B8（只登记、不实施）；
- `PM_HomeLandInterface`（`cs_homestead_*`）与 `PM_HomeBossManager`；
- 服务端未建模的玩法（装备精炼、小伙伴、精灵单独转生、充值 VIP）——这些条件行
  诚实返回 `(status=2, value=0)`，不伪造达标。

---

## 2. 反编译与客户端依据

- 入口：`PM_AchievementInterface::createFunctionDialog` 创建 `PM_LayerAchievementWnd`，
  `allowShow()` 返回 1；`PM_AchievementInterface::onServerMsgRecv` 为空实现。
- `PM_LayerAchievementWnd::init` 调 `PM_TaskSystemInterface::getAchievementCompleteCount`
  （统计 status == 3 的行）并从 `getAchievementArray` 取行（manager+0x68），行数据是
  `PM_TaskServerData`，按 `PM_TaskServerData::getStatus` 过滤。
- `PM_TaskSystemInterface::getTaskServerDataByIndex` 的 type 映射与 M16 一致：
  1 main(+0xa0)、2 daily(+0xd8)、3 achievement(+0x68)、4 union(+0x110)、6 wor(+0x180)、
  7 positive(+0x1b8)。
- `PM_LayerTaskMain::tableCellAtIndex` 对 type 3 创建 `PM_LayerAchievementItem`。
- `PM_TaskSystemInterface::sc_task_notify_change` 解析
  `{u8 type (ignored), u16 n, n × {u32 taskId, u8 status, u32 value}, u16 removed,
  removed × u32 taskId}`（`PM_TaskServerData::read`）后调 `updateTask` 更新对应列表；
  `PM_LayerTaskMain::sc_task_notify_change` 同步刷新 cell 与盒子状态。
- **弹窗语义**：`PM_TaskSystemInterface::updateTask` 收到 type 3 的 status == 3 行会
  排入 `PM_GlobelAchievementMsgQueue` / 成就完成弹窗，代码里没有“旧状态检查”，所以
  同一条 status 3 重复推送会重复弹窗。服务端因此按连接去重（见 §3.3）。

---

## 3. 服务端规则

### 3.1 条件判定（`EvaluateTask`）

`xml/task` type 3 的 205 行条件分布：

| 条件 type | 条数 | 含义 / xml 任务样例 | 服务端状态 |
|---|---:|---|---|
| `104` | 100 | 通关整章（20085..20184） | 已实现（`ChapterCompleted`，M16） |
| `300` | 30 | 等级达到（20001..20030） | 已实现（`role.level`，M16） |
| `2224` | 15 | VIP 等级达到 N | 桩：无充值/VIP 模型，返回 `(2,0)` |
| `2001` | 9 | 战斗力达到 5000..10 亿（20031..20039） | **本轮实现**：`FightPowerOf`（首发精灵 `attack*2+hp`，与 `sc_role_info` / 竞技场行同口径），`value = min(power, target)` |
| `2002` | 9 | 竞技场名次达到 2000..1（20059..20067） | **本轮实现**：读 `role.pvp_best_rank`；`best <= target` 时 status 3、value = target，否则 `(2,0)` |
| `2202` | 7 | 晚间世界首领伤害前 100..1（20165..20171） | **本轮实现**：今日 `role_daily(key=4)` 至少 1 次且 `NanmRankOfRole <= target` |
| `2203` | 7 | 午间世界首领伤害前 100..1（20172..20178） | **本轮实现**：今日 `role_daily(key=3)` 至少 1 次且 `NanmRankOfRole <= target` |
| `2012` | 9 | 招财 N 次（20068..20076） | 已实现（`kDailyCoinBuy`，B2；本轮补 type-3 推送） |
| `2201` | 5 | 同时上阵 N 个小伙伴 | 桩：无小伙伴模型，`(2,0)` |
| `2005` | 4 | 同时出战 3/4/5/6 只精灵（20040..20043） | **本轮实现（诚实取部分）**：战斗只出首发一只，有精灵时进度 1，无精灵 0；目标 3..6，因此保持进行中 |
| `2207` | 3 | 精灵 1 转 | 桩：无单精灵转生模型，`(2,0)` |
| `2208` | 3 | 精灵 2 转 | 桩，`(2,0)` |
| `409` | 3 | 完美精炼 N 星装备（20056..20058） | 桩：无装备精炼模型，`(2,0)` |
| `2225` | 1 | 精灵 3 转 | 桩，`(2,0)` |

`NanmRankOfRole(role_id)`：`nanm_ranks_` 中累计伤害严格大于自己的角色数 + 1；没有
世界首领伤害记录时返回 0（避免没打过的角色凭空拿排名 1）。并列伤害同名次。

### 3.2 状态机与领取

沿用 M16 状态机：`1` 可接受 / `2` 进行中 / `3` 可提交可领取 / `4` 已完成已领取。
- `cs_task_get_info` 六段下发包含 205 条成就；已领（`task.task_id` 有行且 status 非 0）
  保持 `(4, 领取时 value)`，成就类型不跨天重置。
- `cs_task_operate` 仅当计算结果为 3 时发奖、写 `task` 行 `status=4, value=当前进度`
  并先 `SaveRole`；重复领取回当前状态 4、`count=0`、不发奖。
- 奖励完全按 `xml/task` 的 `<reward>` 行，经既有 `GrantRewards` / `WriteRewardValue`
  回包并推道具/货币帧。

### 3.3 `0x4E8C` type-3 推送与去重

`World::PushAchievementChange(session, {condition types})`：
- 仍受 `session->task_info_sent` 门控（未请求过 `0x4E87` 不发，和日常推送同规则）。
- 按传入条件类型筛选 type 3 行，重算状态；仅当 `status == 3` 且该 taskId 不在
  `SessionState::achievement_claimable` 时加入新行，并置入集合。
- 状态不再是 3（或已领取）时从集合移除，允许以后再次进入可领取时播报。
- `OnTaskGetInfo` 重建集合：把本次应答里已为 status 3 的成就加入集合，因此首次
  `0x4E87` 的“已可领取”行不会在后续事件里重复弹窗。
- 帧布局与日常完全相同，只把 type 字节写 3，`removed` 恒 0。

触发点（状态变化先 `SaveRole`，再推）：
- `OnBattleChallenge`：条件 `{300, 104, 2001}`（等级 / 章节 / 战力）。
- `OnBattleDungeonRaids`：`{300, 2001}`。
- `OnItemUse`（经验药）、`OnGerEat`、`OnGerUpRank`、`OnGerUpIntelligence`：`{2001}`。
- `OnPvpFight` / `FightRealRival`：`{2002}`。
- `OnRoleMultiBuyEnergy` type 5 招财：`{2012}`。
- `OnNanmFight` 末尾：`{2203, 2202}`（含窗口计数与排名变化）。
- 任务领取 `OnTaskOperate` 清掉对应成就的集合条目（不推送新帧）。

---

## 4. 持久化

**无 schema 变更**：成就领取继续写既有 `task(role_id, task_id, status, value)` 表，
`RecordTaskClaim` + `SaveRole` 事务内落库；重启后 `cs_task_get_info` 读回 status 4。
`persistence_check` phase 64 用全新角色验证 20059 领取后写 `task` 行、重复领取被拒、
SIGKILL 重启后仍为 `(4,2000)` 且不重复发奖。

`persistence_check` phase 31 额外验证：pinned 12:45 世界首领战斗后，除原 daily 3004
帧外还会推送 type-3 午间排名成就帧（仅 `status==3` 的行，且晚间 2202 行仍为 0）。

---

## 5. 测试

- `tools/vertical_slice.py` 新增 3 条（fresh role `account+"ach114"`）：
  1. 205 条成就经 `0x4E87` 下发；20031 战力按 `FightPowerOf`（实测 1512/5000）、
     20059 `(3,2000)`、20060 `(2,0)`、20040 `(2,1)`，未建模条件 20044/20056/20049/
     20180 均 `(2,0)`，14 条午/晚排名行为 `(2,0)`，首次查询不推 0x4E8C；
  2. 清完第 1 章后收到一次 type-3 `0x4E8C`，行恰为 `{20085:(3,1)}`，`removed=[]`、
     帧完整消费；再打一场同一成就不会重复推送；
  3. 领取 20059 回 type 3 / status 4 / xml 奖励，重复领取回 status 4 + 空奖励，
     任务列表保持 `20059=(4,2000)` 与 `20085=(3,1)`。
- `tools/persistence_check.py`：phase 31 增 1 条午间排名成就推送断言；新增 phase 64
  三条（20059 领取 + DB 行、重复拒绝、SIGKILL 后保持）；总数 **245**，
  `SCHEMA_VERSION=51` 不变。
- 回归需保持：`vertical_slice` **393 ×2**、`persistence_check` **245**、build /
  `--self-test` / ctest 1/1；`tools/stub_report.py --no-log` 仍为 231 implemented /
  1025 stubs（114 不走新命令，复用现有任务命令）。

---

## 6. 代码位置

- `include/pkq/world.hpp`：`kTaskTypeAchievement`、条件常量 409/2001/2002/2005/2201/
  2202/2203/2207/2208/2224/2225、`PushAchievementChange`、`NanmRankOfRole`。
- `include/pkq/domain.hpp`：`SessionState::achievement_claimable`。
- `src/world.cpp`：`EvaluateTask` 新条件、`PushAchievementChange`、`NanmRankOfRole`、
  `OnTaskGetInfo` / `OnTaskOperate` 集合维护与推送钩子。
- `tools/vertical_slice.py` / `tools/persistence_check.py`：上述断言。

---

## 7. 遗留 / 待办

- **B7**：arm64 原 UI 验收——任务面板成就页签的行/进度、2002/2001 等可领取状态、
  清章后成就完成弹窗只弹一次、重启后已领取状态保持。客户端原面板与 114 独立窗口
  入口仍需真机确认。
- 未建模条件（409 装备完美精炼、2201 小伙伴、2207/2208/2225 精灵转生、2224 VIP）
  保持诚实 0；若后续实现对应玩法再接入 `EvaluateTask`。
- B8 剩余协议桩覆盖只登记、不实施。
