# M31 膜拜钻石兽（404，TK_LayerUnionOrz / TK_UnionManager，schema v49）

> 状态：协议级 + 持久化断言已完成；2026-12-21 arm64 原 UI（占卜、任务卡、
> 刷新替换激活任务、挑战战斗、领取奖励）通过。当前总基线：`vertical_slice`
> **415 ×2**、`persistence_check` **264**（phase 61/76），schema **v52**。

## 1. 结论

404 功能号「膜拜钻石兽」（`xml/functions` `type="404" name="膜拜钻石兽" level="1"`，
注意不是 30 级门槛；只有 405/406/407 是 `level="30"`）已按协议级 + 持久化断言实现。

- 补全/新增 4 条成对命令（`ResponseCommandFor` 显式 4 条、`--self-test` 4 条映射）：
  - `cs_family_worship_info 0x343E -> 0x343F`：`{u8 personalTimes, u8 guildTimes, u32 pool}`；
  - `cs_family_worship_limit 0x3443 -> 0x3444`：`{u8 personalLimit, u8 guildLimit, u16 refreshCost}`；
  - `cs_family_worship 0x343A -> 0x343B`：请求 `{u8 type}`，应答
    `{u8 reqType, u8 result}`，`result == 1` 追加 `{u32 taskId}`；
  - `cs_family_worship_fight 0x343C -> 0x343D`：请求空体，`status 1/2` 应答
    `{u8 status, u16 ignored, sc_fight structDatas, u32 reward}`，`3/4` 仅单字节拒绝。
- 推送：
  - `0x3440 sc_family_worship_self` `{u8 personalTimes}`（仅当前角色）；
  - `0x3441 sc_family_worship_refresh_fight_reward` `{u32 fightReward}`；
  - `0x3442 sc_family_worship_family` `{u8 guildTimes, u32 pool}`；
  - `0x4E8C sc_task_notify_change`（每日 125 行或当前膜拜 type-6 行变化）。
- 膜拜行为复用既有 `cs_task_operate 0x4E89 -> 0x4E8A` 领取任务奖励；`cs_task_get_info`
  的 type-6 槽只下发**当前一个**激活任务（`TK_LayerUnionOrz::getTask` 读索引 0）。
- schema v48 → v49：`role` 新增 `worship_task_id / worship_seq /
  worship_task_fought / worship_fight_reward`；`guild` 新增 `worship_day /
  worship_times / worship_reward`（旧行默认 0，v36/v37/v38 迁移 fixture 均 DROP 这些列
  后验证可升级）。

## 2. 客户端依据（reverse/code/readable）

- `TK_LayerUnionOrz::onOrzClicked`（`01e5fd38`）：发 `WriteUINT8(0) ->
  WriteUINT16(0x343a) -> WriteUINT8(1)`，等待 `0x343b`。
- `TK_LayerUnionOrz::sc_family_worship`（`01e6168c`）：读 `u8 type, u8 result`；成功读
  `u32 taskId`。`TK_LayerUnionOrz::onServerMsgRecv` 分发 `0x3440/0x343b/0x343d/
  0x4e8a/0x4e8c/0x3442`，构造时注册 `0x3441`。
- `TK_LayerUnionOrz::cs_task_operate`：点领取发 `0x4e89 {u8 2, u32 taskId}`。
- `TK_LayerUnionOrz::sc_family_worship_fight`（`01e60e0c`）：读 `u8 status`；
  `status 1/2` 继续 `u16` + `TK_NetStructFight::sc_fight_request`（即
  `WriteStructDatas` 整块，末尾 `win`）+ `u32 reward`，随后 `TK_SceneGame::scene`
  并把低字节写入 `PM_TaskSystemInterface+0x22`（任务卡 `* N`）。
- `TK_UnionManager`：`sc_family_worship_info` 读 `u8 -> +0x114, u8 -> +0x118,
  u32 -> +0x120`；`sc_family_worship_limit` 读 `u8,u8,u16 -> 3 个上限/刷新价`；
  `TK_NodeUnionOrz::onInitializedWnd` 读 `getPWorshipLimit / getTWorshipLimit /
  getPWorshipTimes / getTWorshipTimes` 并按 `getStatus` 画任务。
- `TK_LayerUnionOrz::onRewardClicked / onChallengeClicked / onUpdateTaskClicked` 对应
  领取任务、挑战、刷新任务。

## 3. 服务端规则（M31）

### 3.1 常量与自建口径

xml 没有膜拜次数/奖池表，因此以下常量由服务端自建并集中放在
`include/pkq/world.hpp`：

| 常量 | 值 | 含义 |
|---|---:|---|
| `kWorshipPersonalLimit` | 3 | 每日个人膜拜次数上限 |
| `kWorshipGuildLimit` | 10 | 每日公会累计膜拜上限 |
| `kWorshipRefreshCost` | 1000 | type 2 刷新消耗的金币（`role.gold`） |
| `kWorshipRewardPerWorship` | 5 | 每次成功膜拜向公会奖池注入的钻石数 |
| `kWorshipDamagePerDiamond` | 100 | 挑战伤害折算系数 |
| `kWorshipBossTypeId` | 7020 | 钻石兽（`xml/general` 帝牙卢卡，7 星） |

### 3.2 膜拜（`cs_family_worship`）

- 必须有公会；否则 `result=2`。角色无公会时 `info/limit` 也返回全 0。
- `type=1`：检查个人上限 3（`result=3`）、公会上限 10（`result=4`）、当前已有激活
  膜拜任务（`result=5`）；按 `xml/task` type 6 表顺序从 `role.worship_seq` 起选择
  第一个**今日未领取且当前满足条件**的任务；成功则写 `worship_task_id`、推进
  `worship_seq`、`role_daily` key 26 +1、`guild.worship_times +1`、
  `guild.worship_reward += 5`，回 `result=1 + taskId`，并推 `0x4E8C`（125 行 +
  激活任务行）、`0x3440`、`0x3441`、`0x3442`。
- `type=2`：消耗 1000 金币，按同一选择器取下一个满足条件且今日未领的任务；
  当前可有激活任务（原 UI 的「刷新」按钮只画在任务卡上），有则先 pre-push
  `0x4E8C` 移除旧行、替换为新任务并清空 fought/reward，不改个人/公会次数与
  奖池。金币不足 `result=5`；没有其它可刷新任务（含只选回当前任务）`result=6`。
- `result` 文本映射：1 成功 / 2 未入公会 / 3 个人次数上限 / 4 公会次数上限 /
  5 无可领取任务（type1）或金币不足（type2） / 6 无法刷新。
- 每日跨天：`OnFamilyWorshipInfo/Limit/...` 首次读时按本地 `LocalDay` 重置
  `guild.worship_day/worship_times/worship_reward` 并 `SaveGuild`；个人 key 26 由
  `role_daily` 跨天自然归零。

### 3.3 膜拜任务（`xml/task` type 6，17 行）

- `61001..61008`（条件 `800` 膜拜赠礼）：激活后立刻可领，奖励来自 xml（金币/徽章）。
- `62001..62004`（条件 `801` 收集精灵）：要求 `target` 星 0 阶精灵 `value` 只；进度
  实时统计 `role.gers`，领取时从 `role.gers` 消耗并推 `0x28BE`；奖励 5/7 星精灵蛋
  （`24`/`26`）走背包。
- `63001..63004`（条件 `802` 收集装备）：要求 `target` 星 0 阶、`Type 50..55` 精灵
  装备 `value` 件；进度统计背包，领取时扣减/清除堆叠并推 `0x2976`/`0x297B`；奖励
  5/7 星装备箱（`15`/`17`）。
- `64001`（条件 `803` 以武会友）：激活后显示 `* 奖励` 与挑战按钮；挑战成功/失败
  都记 `worship_task_fought=1`，之后可领取。
- 领取走 `cs_task_operate 0x4E89`：type 6 任务今日领取后 `task` 表写
  `status=4, day=today`，当日 `EvaluateTask` 视为已领；`PickWorTask` 跳过当日已领
  任务。`EvaluateTask` 对 type 6 同样按日重置（和每日任务一致）。
- 每日任务 `40023/40037/40051/40069` 的条件 `125`（膜拜一次精灵王）读
  `role_daily(key=26)`。

### 3.4 挑战钻石兽（`cs_family_worship_fight`）

- 无公会/无激活任务/任务不是 `64001`（条件 803）→ `status=3`；已挑战过或没有精灵
  → `status=4`。
- 用首发精灵（`role.gers.front()`）对 `kWorshipBossTypeId=7020` 运行
  `ResolveBattle`，写完整 `WriteStructDatas` 回放、`u16 0` 与 `u32 reward`。
- 奖励：`share = max(1, damage_dealt / 100)`，`reward = min(share,
  guild.worship_reward)`；`damage_dealt` 为玩家日志伤害总和（至少 1），并发奖前先
  `SaveRole` 保存 `worship_task_fought / worship_fight_reward`。
- **奖励不在战斗时发放**：`64001` 的 xml 奖励 `value="???"` 被加载器丢弃，因此战斗
  只把 `worship_fight_reward` 记在 role 上并推 `0x3441`；点领取时
  `cs_task_operate` 合成一条 `钻石 × reward` 奖励行，成功后扣减
  `guild.worship_reward`、清空 `worship_task_*`、`SaveGuild + SaveRole`，并推
  `0x4E8C`（移除任务）、`0x3442`（新奖池）、`0x3441`（奖励清零）。
- 若玩家战斗中失败，仍按实际伤害发奖（至少 1 钻，奖池足够时），任务同样完成。

### 3.5 持久化（schema v49）

- `role`：`worship_task_id / worship_seq / worship_task_fought /
  worship_fight_reward`。
- `guild`：`worship_day / worship_times / worship_reward`。
- `Repository::SaveRole` / `LoadRoleBy*` 与 `SaveGuild`（INSERT/UPDATE 两条路径）均读写
  这些列；v48→v49 用 `PRAGMA table_info` 条件 `ALTER TABLE` 加列。
- `Pending` 无进程内临时状态：膜拜任务、计数、奖池、挑战标记、承诺奖励全部落库，
  重启/SIGKILL 后继续。

## 4. 测试与验收

- `cmake --build build -j8`、`./build/pkq-server --self-test`、`ctest --test-dir build
  --output-on-failure` 全绿。
- `python3 tools/vertical_slice.py <port> <account>`：新增 **11 条** 404 断言（fresh
  role `account+"w404"`，完整走完 17 个 type-6 任务：先 3 次膜拜 + 个人上限，
  refresh 61004..61008，801 精灵 4/5 只、802 装备 4/5 件消耗，64001 挑战/二次挑战
  拒绝/领奖扣池，最后 refresh 无任务；另一个 fresh role `account+"w404r"` 在
  61001 激活时实发 type2，验证扣 1000 金币换成 61002、次数不变、推 0x4e8c 与
  钱包），当前总基线 **415 PASS ×2**。
- `python3 tools/persistence_check.py --port 12387 --db <tmp>`：`SCHEMA_VERSION=49`，
  phase 61 三条（首次膜拜状态跨 SIGKILL；种子 64001 挑战/承诺奖励/领取扣池跨
  SIGKILL；guild 膜拜日回滚重置 0/0/0 跨 SIGKILL），phase 76 一条（激活 61001 经
  type2 扣 1000 金币换 61002 后跨 SIGKILL 保持 task/seq/guild 行）；当前总基线
  **264 PASS**；v36/v37/v38 迁移 fixture 均 DROP 新增 7 列后验证升到 v49。
- arm64 原 UI（2026-12-21 通过）：公会 → 钻石神殿打开 `TK_LayerUnionOrz`
  （`TK_NodeUnionOrz` 按钮位于公会大厅顶部 `(853,388)`），任务卡显示当前任务、
  目标、奖励与进度；点「刷新」发 `0x343a in=1B -> 0x343b out=6B`（
  `[world] family worship role=1 type=2 ok task=64001 from=61001 gold=98235974`），
  pre-push 0x4e8c removal + 0x277d/0x277f/0x27c3 + 0x4e8c new row 后卡片换成
  「以武会友」；点「开始挑战」收发 `0x343c in=0B -> 0x343d out=238B`
  （`family worship fight role=1 guild=1 task=64001 seed=4294967297 win=0
  damage=487 reward=4 pool=10000`），战斗界面点击跳过/确定后重开面板显示
  `奖励 *4、1/1` 与「领取奖励」；点领取收发 `0x4e89 in=5B -> 0x4e8a out=13B`
  （`task operate ... task=64001 type=6 ... diamond=4 ... wor=1`），真机 DB
  role `gold=98235974`（刷新扣 1000）、`diamond 20000->20004`、
  `worship_task_id=0, worship_seq=17`，guild `worship_reward 10000->9996`，
  `task(1,64001)=status 4 day=20261221`；截图
  `artifacts/b7_20261221/m31_worship_task_refresh_20261221.jpg` /
  `m31_worship_fight_20261221.jpg` /
  `m31_worship_claim_ready_20261221.jpg` /
  `m31_worship_claimed_20261221.jpg`。

## 5. 备注

- 旧 `HANDOFF_NEXT.md` 曾把 404 写成“公会 30 级门槛”，这是误记：`xml/functions`
  里 404 的 `level` 是 1，30 级的是 405/406/407；本轮文档已改为按实测配置描述。
- `cs_family_worship_fight` 的 `reward` 同时被客户端 `PM_TaskSystemInterface::
  setRewardNum` 作为任务卡数字读取；服务端保证 `worship_fight_reward` 与实际领取
  一致，不重复发奖。
- 2026-12-21 原 UI 验收暴露的真实 bug：客户端「刷新」按钮只在激活任务卡上，旧
  handler 却在 `worship_task_id != 0` 时一律回 result 6，导致真机永远无法刷新。
  现在 type2 可替换激活任务（金币不足/无可换任务仍拒绝），并先 pre-push 旧行
  移除帧再回包、后推新行，避免客户端 `PM_TaskSystemInterface` 残留旧任务。
