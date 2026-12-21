# M36 王者争霸基础帧（`PM_LayerKingRaceInterface` / `PM_LayerKingRaceReplay`）

> 状态：**协议级 + 持久化断言已完成**（2026-12-21）；**无新增协议映射、无 schema 变更**
> （`SCHEMA_VERSION` 仍 v51）。三个 STUB 命令改为真实 handler：
> `cs_race2_info 0x3481 → sc_race2_info 0x3482`（空赛季 11 字节）、
> `cs_race2_openclose 0x3485 → sc_race2_openclose 0x3486`（回显 open 标志）、
> `cs_race2_get_fight_rec 0x3496 → sc_race2_get_fight_rec 0x3497`（空体）；
> 三对均相邻 +1，`frame.hpp` / `protocol.yaml` / `--self-test` 无需改动。
> **arm64 原 UI 入口当前不可达**：`PM_LayerKingRaceInterface::createEntryDialog`
> 是返回 0 的纯桩，赛场菜单无 KingRace 项（此前已记录于 `HANDOFF_NEXT.md`），
> 因此本轮无法从原 UI 点开王者争霸面板；不能宣称原 UI 闭环。
> 断言基线：`vertical_slice` **396 ×2**（原 395 + 1 条 M36，同一 DB 重启服务后
> 两账号各跑一遍全绿）、`persistence_check` **249**（原 248 + phase 66 一条）、
> `stub_report --no-log` **238 implemented / 1018 stubs**（原 235 / 1021）；
> build / `--self-test` / ctest 1/1 全绿；schema **v51**。

---

## 1. 目标与边界

**目标**：王者争霸（`PM_LayerKingRaceInterface`）的基础请求不再落到零值 STUB，
避免客户端进入/离开面板、刷新赛季信息、点回放时收到错命令或错布局；补齐
`PM_LayerKingRaceReplay` 重载战报列表依赖的 `0x3497` 回包。

**不包含**：
- 不建模赛季/分组/报名/竞猜/决赛/淘汰赛数据，仍由既有 `cs_race2_knockout_fighter`
  提供 20 行淘汰赛演示行；`0x3481` 在无赛季时如实返回空赛季；
- 不实现 `cs_race2_sign/cancel_sign/fight/get_gamble/do_gamble/final_info/arena_fighter`
  等其余 KingRace 命令，本次不批量覆盖；
- 不改 `PM_LayerKingRaceInterface::createEntryDialog` 的客户端入口桩；
- 不新增 schema/表，全部为只读或无状态 ack。

---

## 2. 反编译与客户端依据

- `PM_LayerKingRaceInterface::cs_race2_openclose @0x1765c48`：调用点包括
  `PM_LayerKingRaceGroup::init` / 析构、`PM_LayerKingRaceKnockOut` 析构、
  `TK_SceneMain` / `PM_LayerWorld` 等 onServerMsgRecv；组帧 `u16 0x3485 + u8 flag`，
  发完期望 `0x3486`。
- `PM_LayerKingRaceInterface::sc_race2_openclose @0x1766750`：只读 1 字节丢弃。
  服务端读取请求 `u8 flag`，归一化为 0/1 后回 `0x3486 + u8`。
- `PM_LayerKingRaceInterface::cs_race2_info @0x17659a8`：9 个调用点
  （`onLoadingScene`、`onEntryClicked`、`PM_LayerKingRaceSignUp::onInfoClick` 等），
  空包 `0x3481`，期望 `0x3482`。
- `PM_LayerKingRaceInterface::sc_race2_info @0x176649c` 读取序列：
  `u8 stage`、`u16 groupCount` + `groupCount×u32 groupZones`、
  `u8 signupFlag`、`u8 stageFlag`、`u16 fighterCount` + `fighterCount×arena_fighter`、
  `u32 lastReplayID`。`protocol.yaml` 的字段列表是扫描并集，实际布局按反编译顺序。
  服务端空赛季回 11 字节：`u8 0 + u16 0 + u8 0 + u8 0 + u16 0 + u32 0`，
  客户端得到空分组/空选手/上次回放 0 且完整消费帧。
- `PM_LayerKingRaceInterface::cs_race2_get_fight_rec @0x17668c8`：11 个调用点
  （`PM_KingRaceReplay`、`PM_NodeKingRaceGamble/Group/Replay/Final` 等），组帧
  `u8 0 + u16 0x3496 + u32 recID`，发完直接设 wait 命令 `0x3497`。
- `PM_LayerKingRaceInterface::sc_race2_get_fight_rec @0x17669bc` 是空函数，
  `PM_LayerKingRaceReplay` 的 `onServerMsgRecv` 按 `0x3497` 头触发重载
  （`PM_LayerKingRaceReplay::loadData` 从 `PM_LayerKingRaceInterface` 的四个
  `CCArray` 取数据，`0x348C` 淘汰赛行已由既有 handler 提供），因此应答 `0x3497`
  且 **body 为空**。
- `PM_LayerKingRaceInterface::createEntryDialog @0x1764778` 返回 0，原 UI 无
  KingRace 入口；保留记录，等待后续入口恢复后再做 arm64 验收。

---

## 3. 服务端实现

- `include/pkq/world.hpp`：新增
  `kCmdRace2Info/kScRace2Info = 0x3481/0x3482`、
  `kCmdRace2OpenClose/kScRace2OpenClose = 0x3485/0x3486`、
  `kCmdRace2GetFightRec/kScRace2GetFightRec = 0x3496/0x3497`，以及
  `OnRace2OpenClose` / `OnRace2Info` / `OnRace2GetFightRec` 声明。
- `src/world.cpp`：
  - `HandleCommand` 在 `kCmdRace2KnockoutFighter` 后加三个 `case`；
  - `OnRace2OpenClose`：读请求 `u8`，`0 → 0`、非 0 → `1`，回 `0x3486 + u8`，
    打日志 `[world] race2 openclose role=... open=...`；
  - `OnRace2Info`：不读请求，写上述 11 字节空赛季帧，打日志 `race2 info`；
  - `OnRace2GetFightRec`：读请求 `u32 recID`，回 `0x3497` 空体，打日志
    `race2 get_fight_rec`；
  - 三个 handler 均只读/无状态，不写库、不推送。
- 响应映射全部相邻 +1，现有 `ResponseCommandFor` / `protocol.yaml` 已覆盖，
  无需改 `frame.hpp`、`protocol.yaml` 或 `--self-test`。

---

## 4. 持久化

**无 schema 变更**（仍 v51）：M36 不写角色、背包或赛季状态。
`persistence_check` 新增 phase 66：同一账号在 SIGKILL 重启前后验证
`0x3485→0x3486` 回显 `1/0`、`0x3481→0x3482` 固定 11 字节空赛季且完整消费、
`0x3496→0x3497` 空体，以及既有 `0x348b` 淘汰赛 20 行在 SIGKILL 后保持
（除时间戳外 rec_id/fight_type/选手行一致），角色快照前后不变。

---

## 5. 测试

- `tools/vertical_slice.py`：新增 1 条 M36 断言（在主账号末尾、`viewer` 之前）：
  `0x3485` 发 1/0/2 分别回 `0x3486` + `01/00/01`；`0x3481` 回 `0x3482` 且 payload
  恰 11 字节、stage/groups/signup/stage_flag/fighters/last_replay 全 0 且
  `consumed=True`；`0x3496` 发 `0x01020304` 回 `0x3497` 空体。
- `tools/persistence_check.py`：`SCHEMA_VERSION=51` 不变；phase 66 一条（跨 SIGKILL
  的 ack + 空赛季 + 20 行淘汰赛名单）；完整运行 **249 PASS / ALL CHECKS PASSED**。
- 同库验证：`vertical_slice` 对 `/tmp/pkq_m36.db` 先跑 `vs1`、SIGTERM 重启服务后
  再跑 `vs2`，**396 PASS ×2 / 0 FAIL**；新库 `persistence_check` **249 PASS**。
- `python3 tools/stub_report.py --no-log`：implemented **238** / stubs **1018**（+3）。

---

## 6. 代码位置

- `include/pkq/world.hpp`：三个命令常量对、三个 `On*` 声明。
- `src/world.cpp`：`HandleCommand` 三个 `case`、`OnRace2OpenClose`/`OnRace2Info`/
  `OnRace2GetFightRec`（位于 `OnRace2KnockoutFighter` 之后）。
- `tools/vertical_slice.py`：常量、`race2_openclose`/`race2_info`/
  `race2_get_fight_rec` helper、末尾 1 条断言。
- `tools/persistence_check.py`：导入 M36 helper/常量、phase 66 一条断言。

---

## 7. 遗留 / 待办

- **arm64 原 UI 不可达**：`PM_LayerKingRaceInterface::createEntryDialog` 返回 0，
  赛场菜单无 KingRace 项；后续若恢复入口，再从 `PM_LayerKingRaceGroup/Replay`
  面板做原 UI 验收并保留截图/日志。
- 其余 KingRace 命令（报名、取消、战斗、竞猜、决赛、arena_fighter 刷新等）仍是
  高调用者 STUB，按 `stub_report` 后续分片；本轮不批量覆盖。
- B8 剩余协议桩（1018 stubs）只登记，继续按调用者选择下一片。
