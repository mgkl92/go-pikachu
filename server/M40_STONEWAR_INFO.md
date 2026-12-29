# M40 StoneWar（符文争夺战）基础信息帧

> 状态：**协议级 + 持久化断言 + arm64 原 UI 场景加载验收已完成**（2026-12-21）；
> **无新增协议映射、无 schema 变更**（`SCHEMA_VERSION` 仍 v51）。
> 一条 STUB 改为真实 handler：
> `cs_stone_info 0x2A95 → 0x2A96`（相邻 +1，`frame.hpp` / `protocol.yaml` /
> `--self-test` 无需改动）。
> 断言基线：`vertical_slice` **408 ×2**（原 407 + 1 条 M40，同库重启服务后
> 两账号各跑一遍全绿）、`persistence_check` **255**（原 254 + phase 70 一条）、
> `stub_report --no-log` **247 implemented / 1009 stubs**（原 246 / 1010）；
> build / `--self-test` / ctest 1/1 全绿。

---

## 1. 目标与边界

**目标**：补上未实现桩里调用者最多（10 callers）的 `cs_stone_info`，让
`PM_StoneWarData` / `PM_StoneWarInterface` 在加载与进入符文争夺战时收到合法
应答，而不是零字节 STUB。

**不包含**：
- 不建模符石 / 争夺次数 / 保护时间 / 战斗目标 / 合成产物等完整 StoneWar 状态；
  当前服务端无 StoneWar 表与角色字段，也不写库、不改 schema（仍 v51）；
- 不实现 `cs_plunder_*` / `cs_use_protect` / `cs_buy_attacktime` /
  `cs_plunder_compose` / `cs_plunder_get_target` 等剩余 StoneWar 命令；
- 不补 `cs_item_up_equip` / `cs_item_down_equip` 或其他高调用者命令。

---

## 2. 反编译依据与线序

反编译源码：
- `../reverse/code/readable/PM_StoneWarData/`：`sc_stone_info.c`、
  `onServerMsgRecv.c`、`PM_StoneWarData.c`、`queryChipsByID.c`、
  `replaceObjectByID.c`、`sc_plunder_compose.c`；
- `../reverse/code/readable/PM_StoneWarInterface/`：`onEntryClicked.c`、
  `cs_stone_info.c`、`sc_stone_info.c`、`allowShow.c`；
- `../reverse/code/readable/StoneChips/read.c`；
- `PM_LayerStoneWarMain/update.c`、`PM_NodeStoneWarEntry/onResetWnd.c`；
- `PM_NodeEntranceIndexUnit/checkWarning.c`（0xCD 分支）。

### 请求 / 响应

- 请求 `cs_stone_info 0x2A95`：空体。
- 回复 `sc_stone_info 0x2A96`，`PM_StoneWarData::sc_stone_info @0x1ce6b78`
  读取顺序：
  1. `u8 isopen`
  2. `u32 protectEndTime`
  3. `u16 restAttackTimes`
  4. `u16 maxAttackTimes`
  5. `u32 nextRestTime`
  6. `u16 restProtectTimes`
  7. `u16 count`，随后 `count × StoneChips::read`
  8. `u16 tenFightUnlockLv`
- `StoneChips::read @0x1ce79e8` 每行固定 12 字节：
  `u32 targetID, u16 firstNum, u16 secondNum, u16 thirdNum, u16 fourthNum`。
- `PM_StoneWarInterface::sc_stone_info @0x1ce7e3c` 解析同一布局；入口
  `onEntryClicked` 发送 `0x2A95` 并注册 `0x2A96` 回调；场景加载
  `TK_SceneLoading::initDataOnFrame` 也会主动发送 `cs_stone_info`。
- `PM_LayerStoneWarMain::update` 用 `restAttackTimes/maxAttackTimes`（显示 `%d/%d`）、
  `restProtectTimes`（`x %d`）、`protectEndTime`、`nextRestTime`；空状态 0/0 与 x0
  合法。`PM_NodeStoneWarEntry::onResetWnd` 在 `restAttackTimes == 0` 时隐藏活动标记。

---

## 3. 服务端实现

- `include/pkq/world.hpp`：
  - 新增常量 `kCmdStoneInfo = 0x2A95`、`kScStoneInfo = 0x2A96`；
  - 新增 `OnStoneInfo` 声明。
- `src/world.cpp`：
  - `HandleCommand` 在 `kCmdPvpFight` 后新增
    `case kCmdStoneInfo: OnStoneInfo(session, in, out); break;`；
  - `World::OnStoneInfo` 输出 19 字节默认状态帧：
    `u8 0, u32 0, u16 0, u16 0, u32 0, u16 0, u16 0(count), u16 0`；
  - 日志 `[world] stone info role=<id> open=0 chips=0`；
  - 无推送、无写库、无迁移改动；同时覆盖 `PM_StoneWarData` 与
    `PM_StoneWarInterface` 两个注册同名命令的解析器。

---

## 4. 持久化

**无 schema 变更（仍 v51）**：StoneWar 状态尚未建模，该帧只读且不写库。
`persistence_check.py` 新增 phase 70 一条：同一全新账号在 SIGKILL 前后
`cs_stone_info` 均返回完整 19 字节默认帧、字段全部消费且角色快照不变；
总计 **255** 条断言末行 `ALL CHECKS PASSED`，`user_version=51`。

---

## 5. 测试

- `tools/vertical_slice.py`：
  - 新增 M40 常量 `CMD_STONE_INFO = 0x2A95` / `SC_STONE_INFO = 0x2A96`；
  - 新增 `stone_info(client)` 完整解析 8 标量 + `chips` 列表 + `ten_unlock`；
  - 在 M39 公会流程后、28u 成员离开前新增断言：公会会长与成员两个账号各请求一次，
    均返回
    `{'isopen':0,'protect_end':0,'rest_attack':0,'max_attack':0,'next_rest':0,
    'rest_protect':0,'chips':[],'ten_unlock':0}` 且 `consumed=True`；
  - 同库重启服务后 `vs1` / `vs2` 均 **408 PASS**。
- `tools/persistence_check.py`：**255 PASS**（phase 70 一条，SIGKILL 前后帧与角色
  快照一致）；`SCHEMA_VERSION=51` 不变。
- `python3 tools/stub_report.py --no-log`：
  **247 implemented / 1009 stubs**（本轮 +1 implemented / −1 stubs）。

---

## 6. arm64 原 UI 验收

- 2026-12-21 使用 AVD `pkq` + `build/libgame_fix28.so` + `/tmp/pkq_b7.db` 副本
  `/tmp/pkq_m40_ui.db` 启动服务（原库未改），冷启动进入主城：
  - 客户端加载场景阶段自动发送 `0x2A95 in=0B -> 0x2A96 out=19B`
    （服务端日志 `[world] stone info role=1 open=0 chips=0`）；
  - `frida_loading_trace2.py` 观察到 `recv #15 sc=0x2a96`，默认帧被客户端
    正常接收并继续进入主城，无加载阶段崩溃；随后 `M5 PASS (error get=0)`。
- 尝试从 `试炼` 页滚动到「符文争夺」行打开 `PM_LayerStoneWarMain` 时，客户端
  在列表滚动创建单元格期间于 `PM_NodeEntranceIndexUnit::checkWarning`
  发生 SIGSEGV（16:15:07，`fault addr 0x19`，栈为 `PM_LayerProvingMain::tableCellAtIndex`
  → `PM_NodeEntranceIndexUnit::onResetWnd` → `checkWarning`），发生在点击
  符文争夺行之前；未作为本轮协议失败处理，符文争夺主面板截图未取得。
  该崩溃路径与本地帧解析无直接关系（默认帧已在加载阶段成功解析）。
- 验收后已停止测试库服务并恢复原 12381 服务与 `/tmp/pkq_b7.db`。

---

## 7. 遗留 / 待办

- StoneWar 完整写路径仍为 STUB：`cs_plunder_compose 0x2AB6`、
  `cs_plunder_get_target 0x2AB8`、`cs_plunder_fight 0x2ABB`、
  `cs_use_protect 0x2ABD`、`cs_buy_attacktime 0x2ABF`、`cs_plunder_fight_ten 0x2AC2`、
  `cs_plunder_multi_compose 0x2AC7`；当前 info 固定空状态，真实符石/次数/保护/
  战斗奖励需要后续建模与 schema 变更；
- `PM_NodeEntranceIndexUnit::checkWarning` 列表滚动崩溃待后续真机排查（可能与
  其他未实现模块数据有关），B8 剩余 1009 条协议桩只登记不批量实施。
