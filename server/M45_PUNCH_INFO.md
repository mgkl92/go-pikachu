# M45 拳动信息（`0x5CF9` → `0x5CFA`）

> 状态：**协议级 + 持久化断言 + arm64 原 UI 验收已完成**（2026-12-21）；
> **无新增协议映射、无 schema 变更**（`SCHEMA_VERSION` 仍 v52）。
> 一条 STUB 改为真实 handler：
> `cs_punch_info 0x5CF9 → 0x5CFA`（相邻 +1，`frame.hpp` / `protocol.yaml` /
> `--self-test` 无需改动）。
> 断言基线：`vertical_slice` **413 ×2**（原 412 + 1 条 M45，同库重启服务后
> 两账号各跑一遍全绿）、`persistence_check` **263**（原 262 + phase 75 一条）、
> `stub_report --no-log` **253 implemented / 1003 stubs**（原 252 / 1004）；
> build / `--self-test` / ctest 1/1 全绿。

---

## 1. 目标与边界

**目标**：补上 `PM_PunchManager` 的只读拳动活动信息请求
`cs_punch_info 0x5CF9`，让登录加载与主城重置时客户端主动发出的活动探测收到
`PM_PunchManager::sc_punch_info` 能完整消费的真实帧，不再落到旧桩的 28 字节
扁平零值帧。

**语义**：
- 请求体为空（`cs_punch_info` 只写命令号 `0x5CF9`，等待 `0x5CFA`）；
- 回包按 `PM_PunchManager::sc_punch_info @0x01c94858`：
  `u32 startTime`、`u32 endTime`、`u8 fightCount`、`u16 n1 + n1 × {u64 roleID}`、
  `u16 n2 + n2 × {u32 monsterID, u8 p1, u8 p2, u8 visible}`；
- 本服没有拳动活动周期/排行/怪物图标数据，活动保持关闭：
  `startTime=0`、`endTime=0`、`fightCount=0`，两组列表均为空；整帧 13 字节
  `00 00 00 00 00 00 00 00 00 00 00 00 00`；
- `PM_PunchManager::isOpen` 要求 `startTime <= serverTime <= endTime`，故
  `0/0` 使入口保持关闭，不要求发后续排行/购买/出拳帧；
- 只读：不写库、不推送、无新增表/列/迁移。

**不包含**：
- `cs_punch_punch 0x5D03`、`cs_punch_rank 0x5CFB`、
  `cs_punch_rankReward 0x5CFE`、`cs_punch_buyCount 0x5D01` 等写/榜单命令仍是 STUB；
- 不建模拳动活动开启时间、伤害榜、怪物图标配置或剩余次数；
- 不批量实施 B8 剩余 1003 条协议桩。

---

## 2. 反编译依据与线序

- 请求 `PM_PunchManager::cs_punch_info @0x01c9479c`：
  `SerBuffer::WriteBegin` → `WriteUINT8(0)` → `WriteUINT16(0x5CF9)` →
  `WriteEnd`，等待 `0x5CFA`。调用者包括 `TK_SceneLoading::initDataOnFrame`
  （每次进入场景加载）、`PM_LayerHome::onResetWnd`（主城重置）、
  `PM_NodePunchEntrance::init/onClick` 与 `PM_LayerZoomBigMap::dealDynamicEvent`。
- 回包 `PM_PunchManager::sc_punch_info @0x01c94858` 读取顺序：
  1. `u32 startTime` → manager+0x18
  2. `u32 endTime` → manager+0x1c
  3. `u8 fightCount` → manager+0x21（`showFightCount` 显示为 `%d`）
  4. 清空 manager+0x30 数组，读 `u16 n1`；每行 `u64 roleID` → 行+0x18，
     并写入序号
  5. 清空 manager+0x48 数组，读 `u16 n2`；每行
     `u32 monsterID`（`NSGameHelper::setMonsterIconCircleByTid` 取低 16 位）、
     `u8 p1`、`u8 p2`、`u8 visible`（`PM_NodePunchEntrance::onResetWnd` 仅
     `visible != 0` 时显示对应图标）
  6. 不读取尾部字节。
- `PM_PunchManager::onServerMsgRecv` 收到 `0x5CFA` 后调用 `sc_punch_info`；
  若请求带 `PM_NodePunchEntrance` 标记且 `isOpen()` 为假，走
  `TK_Message::showMessage` 关闭入口；活动关闭时 `PM_LayerHome::onResetWnd`
  也只发 `0x5CF9` 而不创建入口。旧桩先写 10 个扁平零值字段（28 字节），
  客户端只消费前 13 字节，剩余字段被忽略；本切片按真实嵌套列表输出 13 字节。

---

## 3. 服务端实现

- `include/pkq/world.hpp`：
  - 新增 `kCmdPunchInfo = 0x5CF9`、`kScPunchInfo = 0x5CFA`；
  - 新增 `OnPunchInfo` 声明。
- `src/world.cpp`：
  - `HandleCommand` 新增
    `case kCmdPunchInfo: OnPunchInfo(session, in, out); break;`；
  - `World::OnPunchInfo`：无请求体读取，写
    `WriteU32(0)`（start）、`WriteU32(0)`（end）、`WriteU8(0)`（fightCount）、
    `WriteU16(0)`（n1）、`WriteU16(0)`（n2）；日志
    `[world] punch info role=<id> open=0 fights=0 ranks=0 icons=0`；
  - 无推送、无写库、无迁移改动。

---

## 4. 持久化

**无 schema 变更（仍 v52）**：该帧只读且不写库。`tools/persistence_check.py`
新增 phase 75 一条：
- 新账号 `account + "pn45"` 在 SIGKILL 前请求 `0x5CF9`，解析
  `startTime/endTime/fightCount/n1/n2` 并确认 13 字节完整消费；
- SIGKILL 重启后重新登录同一账号，回包仍为
  `(0, 0, 0, [], [], True)`，且角色快照不变；
- 总计 **263** 条断言末行 `ALL CHECKS PASSED`，`user_version=52`。

---

## 5. 测试

- `tools/vertical_slice.py`：
  - 新增 `CMD_PUNCH_INFO = 0x5CF9` / `SC_PUNCH_INFO = 0x5CFA`；
  - 新增 `punch_info(client)`：空请求，断言响应命令 `0x5CFA`，按
    `u32 startTime + u32 endTime + u8 fightCount + u16 n1 + 行 + u16 n2 + 行`
    解析并校验无尾随字节；
  - 好友送体力切片新增 `30a4` 断言：`start=0/end=0/fights=0`、两组列表为空、
    完整消费；
  - 同库重启服务后 `m45aa1` / `m45bb2` 均 **413 PASS**。
- `tools/persistence_check.py`：**263 PASS**（phase 75 一条，SIGKILL 前后回包
  与角色快照一致）；`SCHEMA_VERSION=52` 不变。
- `python3 tools/stub_report.py --no-log`：
  **253 implemented / 1003 stubs**（本轮 +1 implemented / −1 stubs）。

---

## 6. arm64 原 UI 验收

- 2026-12-21 使用 AVD `pkq` + `build/libgame_fix28.so` + `/tmp/pkq_b7.db` 副本
  `/tmp/pkq_m45_ui.db`（原库未改）启动 v52 测试服务（12381），
  `bash tools/m5_launch.sh` 冷启动 `M5 PASS (error get=0)`。
- 冷启动到主城期间客户端共 3 次主动发送 `0x5CF9`，均实收
  `0x5cf9 in=0B -> out=13B`（日志 3 次
  `[world] punch info role=1 open=0 fights=0 ranks=0 icons=0`）；
- 主城正常渲染，活动入口按关闭态隐藏，无 SIGSEGV、`error get=0`；
  截图 `artifacts/m45_punch_info_20261221.png`。
- 验收后停止测试库服务并恢复原 12381 服务与 `/tmp/pkq_b7.db`（启动日志
  `[db] schema at version 52 (was 52)`）。

---

## 7. 遗留 / 待办

- 拳动写/榜单命令 `0x5CFB` / `0x5CFE` / `0x5D01` / `0x5D03` 仍为 STUB；
  活动开启、排行奖励、购买次数与出拳结算均未建模；
- 若以后建模拳动活动，需要持久化活动周期/次数/排行并实现上述命令及对应推送，
  同时补原 UI 入口断言；
- B8 剩余 1003 条协议桩只登记、不批量实施。
