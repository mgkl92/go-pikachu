# M43 好友搜索（`0x2DC8` → `0x2DC9`）

> 状态：**协议级 + 持久化断言 + arm64 原 UI 验收已完成**（2026-12-21）；
> **无新增协议映射、无 schema 变更**（`SCHEMA_VERSION` 仍 v52）。
> 一条 STUB 改为真实 handler：
> `cs_friend_explore 0x2DC8 → 0x2DC9`（相邻 +1，`frame.hpp` / `protocol.yaml` /
> `--self-test` 无需改动）。
> 断言基线：`vertical_slice` **411 ×2**（原 410 + 1 条 M43，同库重启服务后
> 两账号各跑一遍全绿）、`persistence_check` **261**（原 260 + phase 73 一条）、
> `stub_report --no-log` **251 implemented / 1005 stubs**（原 250 / 1006）；
> build / `--self-test` / ctest 1/1 全绿。

---

## 1. 目标与边界

**目标**：补上 `TK_FriendManager` 的只读好友搜索请求
`cs_friend_explore 0x2DC8`，让原客户端 `PM_LayerFriend` 的「添加好友」页搜索框
以及 `TK_LayerFriend` / `TK_LayerFriendAdd` / `PM_LayerGroupInvite` 的搜索入口
收到合法应答，不再打到 0 字节 STUB。

**语义**：
- 请求体是一个 `string`，客户端 `SerBuffer::Write` 编码为 `u16 length + bytes`；
- 在持久化角色中按 `name` 做字节子串匹配（与 `cs_family_search_by_family_name`
  的口径一致），排除自己；
- 回包沿用 `parseExploreFriend` 的行格式（与 M42 `0x2DBB` 完全相同）；
- 本服好友模型是「其它每个持久化 role 都已经是好友」，因此搜索命中的行带
  `canAdd=0`；不写库，无新增表/列/迁移。

**不包含**：
- `cs_friend_add 0x2DBC`、`cs_friend_delete 0x2DD2` 仍是 STUB；
- 不建模好友申请/同意/可添加候选池；
- 不批量实施 B8 剩余 1005 条协议桩。

---

## 2. 反编译依据与线序

- 请求 `TK_FriendManager::cs_friend_explore @0x01d72cf0`：把传入的 `std::string`
  用 `SerBuffer::Write(buf, len)` 写入请求体（`u16 length + bytes`），命令
  `0x2dc8`，等待 `0x2dc9`。
- 回复 `TK_FriendManager::sc_friend_explore @0x01d74da0`：调用
  `parseExploreFriend(this, *(CCArray**)(this+0x38), buf, true)` 清空并重填
  列表；若解析后数组为空，客户端显示文本 `40000037`（查无结果）。
- `TK_FriendManager::parseExploreFriend @0x01d7485c` 读取顺序：
  1. `u16 n`（列表长度）
  2. 每行：`u32 roleID`、`u8 isMale`、`u16 level`、`u8 title`、
     `string name`、`u128 fightPower`、`u32 logoutTime`、`string location`、
     `u32 head`、`u8 canAdd`
  3. 结束后按 `sortArray` 排序，不再读取尾部字节。
- 客户端四个调用入口：`PM_LayerFriend::onSearchClicked`、
  `TK_LayerFriend::onSearchClicked`、`TK_LayerFriendAdd::onSearchClicked`、
  `PM_LayerGroupInvite::OnSearchClick`。原 `PM_LayerFriend` 的「添加好友」页
  使用同一 `TK_FriendManager+0x38` 数组与 `PM_AddFriendDataSource` 渲染结果。

---

## 3. 服务端实现

- `include/pkq/world.hpp`：
  - 新增 `kCmdFriendExplore = 0x2DC8`、`kScFriendExplore = 0x2DC9`；
  - 新增 `OnFriendExplore` 与 `WriteExploreFriendRow` 声明；更新好友切片注释
    （add/delete 仍留空）。
- `src/world.cpp`：
  - `HandleCommand` 新增
    `case kCmdFriendExplore: OnFriendExplore(session, in, out); break;`；
  - `World::OnFriendExplore`：`ReadString(&query)`，用
    `Repository::LoadArenaRivals(role->id)` 取除自己以外的持久化角色并按
    `row.name.find(query)` 子串过滤；空查询/无角色/无命中回 `u16 0`；
  - `World::WriteExploreFriendRow`：按 `parseExploreFriend` 写 10 个字段，
    `fightPower` 与好友列表行同口径（首发精灵 `attack*2+max_hp`，高 64 位 0），
    `canAdd=0`；日志
    `[world] friend explore role=<id> query=<text> rows=<n>`；
  - 无推送、无写库、无迁移改动。

---

## 4. 持久化

**无 schema 变更（仍 v52）**：该帧只读且不写库。`tools/persistence_check.py`
新增 phase 73 一条：
- 复用 M42 创建的目标账号 `add42_account`，新搜索账号 `exp43_account`；
- SIGKILL 前搜索目标名字返回 1 行（`roleID`/`name`/`level` 匹配目标，
  `canAdd=0`），搜索不存在名字返回 `u16 0`；
- SIGKILL 重启后同样回包、搜索账号角色快照不变；
- 总计 **261** 条断言末行 `ALL CHECKS PASSED`，`user_version=52`。

---

## 5. 测试

- `tools/vertical_slice.py`：
  - 新增 `CMD_FRIEND_EXPLORE = 0x2DC8` / `SC_FRIEND_EXPLORE = 0x2DC9`；
  - 抽出 `read_explore_friend_row`，新增 `friend_explore(client, query)`：
    请求按 `u16 len + bytes` 发送，解析 `u16 n` 与 n 行并断言无尾随字节；
  - 好友送体力切片新增 30a2 断言：搜索 `helper_account` 返回唯一匹配行，
    `fightPower == 好友列表行 fightPower`，`canAdd == 0`，且无结果查询返回空、
    搜索自己名字的结果中不包含自己；
  - 同库重启服务后 `vs1` / `vs2` 均 **411 PASS**。
- `tools/persistence_check.py`：**261 PASS**（phase 73 一条，SIGKILL 前后
  命中行与 miss 行一致、搜索账号快照不变）；`SCHEMA_VERSION=52` 不变。
- `python3 tools/stub_report.py --no-log`：
  **251 implemented / 1005 stubs**（本轮 +1 implemented / −1 stubs）。

---

## 6. arm64 原 UI 验收

- 2026-12-21 使用 AVD `pkq` + `build/libgame_fix28.so` + `/tmp/pkq_b7.db` 副本
  `/tmp/pkq_m43_ui.db`（原库未改）启动 v52 测试服务（12381），
  `bash tools/m5_launch.sh` 冷启动 `M5 PASS (error get=0)`。
- 原 `PM_LayerFriend` 入口：临时副本以 `create(0)` 打开四个标签页（好友/添加好友/
  领体力/绝交），点「添加好友」`(336,461)` 切页；点底部搜索框（`frida_ui_text`
  报告「点击输入名字」位置 `(403,1970)` 附近），输入 `vsi2742`：
  - 原生 `CCEditBox` 会弹出顶部输入框和软键盘；需提交输入（Enter）后再隐藏
    重新出现的 SDK 红包浮层，最后点「搜索」`(937,1970)`；
  - 服务端实收 `0x2dc8 in=9B -> 0x2dc9 out=46B`（`u16 len=7` + 7 字节）；
  - 日志 `[world] friend explore role=1 query=vsi2742 rows=1`；
  - 原「添加好友」列表显示 `vsi2742 / 在线 / 等级:3 / 战斗力:1.99千 / 邀请`
    一行，无 SIGSEGV；
  - 截图 `artifacts/m43_friend_explore_20261221.png`。
- 验收后停止测试库服务并恢复原 12381 服务与 `/tmp/pkq_b7.db`（启动日志
  `[db] schema at version 52 (was 52)`）。

---

## 7. 遗留 / 待办

- 好友添加/删除（`0x2DBC` / `0x2DD2`）仍为 STUB，搜索结果的「邀请/添加」
  按钮未继续点击；
- `canAdd` 当前固定 0（本服其它 role 都已是好友）；若以后引入好友申请/候选池，
  需把搜索命中行改成按关系计算 `canAdd` 并补对应 UI/持久化断言；
- B8 剩余 1005 条协议桩只登记不批量实施。
