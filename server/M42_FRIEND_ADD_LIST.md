# M42 好友添加列表（`0x2DBA` → `0x2DBB`）

> 状态：**协议级 + 持久化断言 + arm64 原 UI 验收已完成**（2026-12-21）；
> **无新增协议映射、无 schema 变更**（`SCHEMA_VERSION` 仍 v52）。
> 一条 STUB 改为真实 handler：
> `cs_friend_get_add_list 0x2DBA → 0x2DBB`（相邻 +1，`frame.hpp` / `protocol.yaml` /
> `--self-test` 无需改动）。
> 断言基线：`vertical_slice` **410 ×2**（原 409 + 1 条 M42，同库重启服务后
> 两账号各跑一遍全绿）、`persistence_check` **260**（原 259 + phase 72 一条）、
> `stub_report --no-log` **250 implemented / 1006 stubs**（原 249 / 1007）；
> build / `--self-test` / ctest 1/1 全绿。

---

## 1. 目标与边界

**目标**：补上 `TK_FriendManager` 的只读推荐/添加好友列表请求
`cs_friend_get_add_list 0x2DBA`，让原客户端 `PM_LayerFriend` 的「添加好友」
标签页（以及 `TK_LayerFriendAdd` 等入口）收到合法应答，不再打到 0 字节 STUB。

**不包含**：
- 不做好友申请/同意/删除流：`cs_friend_add 0x2DBC`、`cs_friend_delete 0x2DD2`
  仍是 STUB（搜索 `cs_friend_explore 0x2DC8` 已由 M43 补齐）；
- 不建模“可添加候选池”：本服好友模型是「其它每个持久化 role 都已经是好友」
  （见 `vertical_slice` 好友送体力切片与 `M7_PERSISTENCE.md` 好友表模型），所以推荐列表诚实为空；
- 不批量实施 B8 剩余 1006 条协议桩。

---

## 2. 反编译依据与线序

- 请求 `TK_FriendManager::cs_friend_get_add_list @0x01d72c30`：空体，期望回复
  `0x2dbb`。
- 回复处理 `TK_FriendManager::sc_friend_get_add_list @0x01d74d6c`：先清空
  `TK_Message` 消息，再调用 `parseExploreFriend(this, add_array, buffer, true)`
  清空并重填列表。
- `TK_FriendManager::parseExploreFriend @0x01d7485c` 读取顺序：
  1. `u16 n`（列表长度）
  2. 每行：`u32 roleID`、`u8 isMale`、`u16 level`、`u8 title`、
     `string name`、`u128 fightPower`、`u32 logoutTime`、`string location`、
     `u32 head`、`u8 canAdd`
  3. 结束后按 `sortArray` 排序，不再读取尾部字节。
- `PM_LayerFriend::onServerMsgRecv @0x01655e1c` 同时注册 `0x2dbb`，收到后
  调用 `updateUI` / 刷新表格；`PM_LayerFriend::onAddListClicked @0x01655598`
  会切到列表页 1 并发送 `cs_friend_get_add_list`；`TK_LayerFriendAdd::init
  @0x01e115a4` 也会在创建时直接发送该命令。

当前服务端好友列表 `OnFriendGetList` 已把每个其它 role 都作为好友返回，因此
`cs_friend_get_add_list` 没有待添加候选；最小合法帧为 `u16 0`（2 字节）。

---

## 3. 服务端实现

- `include/pkq/world.hpp`：
  - 新增 `kCmdFriendGetAddList = 0x2DBA`、`kScFriendGetAddList = 0x2DBB`；
  - 新增 `OnFriendGetAddList` 声明；更新好友切片注释。
- `src/world.cpp`：
  - `HandleCommand` 在好友命令区新增
    `case kCmdFriendGetAddList: OnFriendGetAddList(session, in, out); break;`；
  - `World::OnFriendGetAddList` 忽略（空）请求体，输出 `u16 0`；
    日志 `[world] friend add list role=<id> rows=0`；
  - 无推送、无写库、无迁移改动。

---

## 4. 持久化

**无 schema 变更（仍 v52）**：该帧只读且不写库。`tools/persistence_check.py`
新增 phase 72 一条：同一全新账号在 SIGKILL 前后 `cs_friend_get_add_list`
均返回 `u16 0` 且完整消费，角色快照不变；总计 **260** 条断言末行
`ALL CHECKS PASSED`，`user_version=52`。

---

## 5. 测试

- `tools/vertical_slice.py`：
  - 新增 `CMD_FRIEND_GET_ADD_LIST = 0x2DBA` / `SC_FRIEND_GET_ADD_LIST = 0x2DBB`；
  - 新增 `friend_add_list(client)`，按 `parseExploreFriend` 完整解析 `u16 n` 与
    n 行（含 `u128 fightPower`、字符串、`u8 canAdd`）并断言无尾随字节；
  - 好友送体力切片中新增 30a1 断言：`count == 0`、`rows == []`、完整消费；
  - 同库重启服务后 `vs1` / `vs2` 均 **410 PASS**。
- `tools/persistence_check.py`：**260 PASS**（phase 72 一条，SIGKILL 前后帧与角色
  快照一致）；`SCHEMA_VERSION=52` 不变。
- `python3 tools/stub_report.py --no-log`：
  **250 implemented / 1006 stubs**（本轮 +1 implemented / −1 stubs）。

---

## 6. arm64 原 UI 验收

- 2026-12-21 使用 AVD `pkq` + `build/libgame_fix28.so` + `/tmp/pkq_b7.db` 副本
  `/tmp/pkq_m42_ui.db`（原库未改）启动 v52 测试服务（12381），
  `bash tools/m5_launch.sh` 冷启动 `M5 PASS (error get=0)`。
- 原 `PM_LayerFriend` 入口：`frida_open_friend.py` 默认以 `PM_LayerFriend::create(1)`
  打开（`updateTableMenu` 在 `this[0x290] != 0` 时会隐藏四个标签页），验收改用
  `create(0)` 的临时副本打开同一原层，四个原标签页（好友/添加好友/领体力/绝交）
  均显示。点击「添加好友」标签 `(336,461)`：
  - 服务端实收 `0x2dba in=0B -> 0x2dbb out=2B`；
  - 服务端日志 `[world] friend add list role=1 rows=0`；
  - 原面板切到「添加好友」标签且列表区域为空，无 SIGSEGV；
  - 截图 `artifacts/m42_friend_add_list_20261221.png`。
- 验收后停止测试库服务并恢复原 12381 服务与 `/tmp/pkq_b7.db`（启动日志
  `[db] schema at version 52 (was 52)`）。

---

## 7. 遗留 / 待办

- 好友申请/删除（`0x2DBC` / `0x2DD2`）仍为 STUB（搜索 `0x2DC8` 已由 M43 补齐）；
- 若以后建模“可添加候选池”，需把该帧改为非空 `parseExploreFriend` 行并补
  UI 验收；当前服务端好友模型下为空列表。
- B8 剩余 1006 条协议桩只登记不批量实施。
