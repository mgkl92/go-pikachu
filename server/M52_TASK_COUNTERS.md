# M52 日常任务条件 3009 / 600

> 状态：**协议级 + 持久化断言已完成**；**无新增协议映射、无 schema 变更**
> （`SCHEMA_VERSION` 仍 v60）。复用既有 `role_daily`（schema v24）与 `0x4E8C` 通知帧。
> 后续：`601` 已由 M53 落地，`900`/`902` 已由 M16 切片 9 落地（`role_daily` key 28/29/30）；
> 仍为桩的日常条件见 `M16_TASK.md` §4。
> 断言基线：`vertical_slice` **448**（原 445 + 3 条）、`persistence_check` **319**
> （原 317 + phase 87 两条）、`stub_report --no-log` 仍 **292 implemented / 964 stubs**；
> build / `--self-test` / ctest 1/1 全绿。

---

## 1. 目标与边界

把 `xml/task` 中两条已有服务端动作支撑的日常条件接上，不新建玩法：

| 条件 type | 含义 | 任务行 | 服务端计数器 |
|---|---|---|---|
| `3009` | 向 N 位好友赠送体力（`value` 5/10/15/20） | 40024/40038/40056/40076 | `role_daily` key 6（既有 `kDailyFriendSend`） |
| `600` | 在家园进行 1 次种植 | 40031/40045/40063 | `role_daily` key 27（新增 `kDailyHomePlant`） |

不做：`601` 家园首领（`cs_homeboss_info 0x3D55` 仍静默，服务端无首领状态）；
`115` 符文争夺战（只有 `cs_stone_info` 基础信息，无挑战流程）；`140` 充值（未定
`xml/shop/pay` 本地口径）；`900`–`950`（卡洛斯/卡拉狄加/巨龙遗迹/双子/排位需逐一
核对“成功参与”的触发点，不在本切片猜测）。

## 2. 证据

- `xml/task` 40024/40038/40056/40076 的 `<condition type="3009" ... value="5/10/15/20"/>`
  描述为“向 N 位好友赠送体力”，与 `TK_FriendManager` 的每日赠体力上限
  `kFriendEnergyDailyLimit`（20）及 `role_daily` key 6 的“今天送出几个好友”完全同义。
- `xml/task` 40031/40045/40063 的 `<condition type="600" ... value="1"/>` 描述为
  “在家园进行1次种植”，`cs_homestead_seeding 0x4EF7` 的成功分支即播种一次；
  失败/重复播种（未知地块、无种子、已种植）不计数。
- `role_daily` 已在 schema v24 落库并随 `SaveRole` 持久化，新增 key 27 不需要迁移。
- 任务推送沿用 `PushTaskChange`：只向已发送过 `cs_task_get_info` 的会话推 `0x4E8C`
  `type=2` 行，与 `131`/`145` 等既有计数器一致。

## 3. 服务端实现

- `include/pkq/world.hpp`：新增 `kTaskConditionFriendSend = 3009`、
  `kTaskConditionHomePlant = 600`、`kDailyHomePlant = 27`。
- `src/world.cpp`：
  - `EvaluateTask` 新增两个 case：分别读 `role.DailyCounterValue(today, kDailyFriendSend)`
    与 `kDailyHomePlant`，进度按 `condition.value` 封顶，达标 `kTaskClaimable(3)`；
  - `OnFriendSendEnergy` 单送成功、`OnFriendSendAllEnergy` 批量成功（`sent` 非空）后
    `PushTaskChange(session, {kTaskConditionFriendSend}, false)`；
  - `OnHomesteadSeeding` 成功分支 `AddDailyCounter(LocalDay(now), kDailyHomePlant, 1)`
    后 `PushTaskChange(session, {kTaskConditionHomePlant}, false)`；
  - 失败/被拒路径不新增计数，也不发通知。

## 4. 验证

- `tools/vertical_slice.py`：28d 播种后断言 `0x4E8C` 与 `task_info` 中 40031/40045/40063
  均为 `(3,1)`；30b 单送后 40024/40038/40056/40076 为 `(2,1)`；30d 一键送后按新计数
  推进并由通知与 `task_info` 交叉核对。
- `tools/persistence_check.py` phase 87：fresh role 播种 + 送体力，检查 `role_daily`
  行恰为 `{6:1, 27:1}`，`task_info` 状态符合预期；SIGKILL 重启后任务状态与两行计数
  仍在。
- `git diff --check` 与 `./build/pkq-server --self-test` 通过。
