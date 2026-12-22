# M32 联系GM（110，PM_FeedBackInterface，schema v50）

## 1. 结论

110 功能号「联系GM」的 2 条 STUB 已改为真实协议级 + 持久化实现：

- `cs_role_suggest_open 0x2794`（空体）→ `sc_role_suggest_open 0x2795`
  `{u8 open}`，本服固定下发 `1`（联系GM 面板开启）；
- `cs_role_suggest 0x2796`（`{string title, string content}`，两个 u16 长度前缀
  字符串）→ `sc_role_suggest 0x2797` `{u8 status}`：`0` 受理、`1` 拒绝；
- `ResponseCommandFor` 默认 +1 已覆盖两对（`--self-test` 补 2 条显式映射断言）；
- 受理的反馈写入新表 `feedback`（schema v49 → v50），并按角色保留 600 秒节流；
- 无新推送。

## 2. 客户端依据（reverse/code/readable）

- `PM_FeedBackInterface::cs_role_suggest_open`（`01392820`）：`WriteUINT8(0)` +
  `WriteUINT16(0x2794)` 后等待 `0x2795`；`PM_FeedBackInterface` 构造
  （`013927a8`）注册 `0x2795` 与 `0x2797`。
- `PM_FeedBackInterface::sc_role_suggest_open`（`013929d8`）：只读 1 字节存入
  `this + 0x21`，`getIsOpen()` / `allowShow()` 直接返回该字节。
- `PM_LayerFeedBackMain::onCommitClicked`（`015ec9d8`）与
  `TK_LayerChatList::onSendClicked`（`01dcb868`）：
  - 发送前调 `canFeedBack()`：从 `CCUserDefault` 读 `FeedBackTime`，本地时间为 0
    或 `serverTime - FeedBackTime > 600` 才允许；
  - `chenkFeedBack` 要求标题和正文都非空；
  - `PM_FeedBackInterface::cs_role_suggest(a, b)`（`013928dc`）用
    `SerBuffer::Write` 连续写两个 u16 长度前缀字符串，回复命令字 `0x2797`；
  - 两个入口都先显示空内容消息框（`TK_Message::showMessage(..., "", 15.0)`），
    等待服务端应答。
- `PM_FeedBackInterface::sc_role_suggest`（`013929e8`）：读 `u8 status`；仅当
  `status == 0` 时把 `SocketClient::getServerTime()` 写入 `FeedBackTime`，所以
  服端返回 0 后客户端 600 秒内不会再发正常入口请求。
- `xml/functions` 第 110 行：`name="联系GM" level="1" vip="1"`；入口在角色信息
  二级菜单（`PM_LayerMainRoleInfo::onConnectGM` / `TK_LayerRoleDetail::onConnectGM`
  经 `PM_FunctionOperator::queryFunctionByType(0x6e)` 转 `PM_FeedBackInterface`），
  因此按 B7 规则需做一次 arm64 原 UI 验收。

## 3. 服务端规则（M32）

### 3.1 命令与编码

| 请求 | 请求体 | 应答 | 应答体 |
|---|---|---|---|
| `cs_role_suggest_open 0x2794` | 空 | `sc_role_suggest_open 0x2795` | `{u8 open}`（固定 `1`） |
| `cs_role_suggest 0x2796` | `{u16 titleLen, title, u16 contentLen, content}` | `sc_role_suggest 0x2797` | `{u8 status}`（0 成功 / 1 拒绝） |

`status` 码为服务端自建口径：0 受理；1 统一拒绝（无角色、请求体不足两个字符串、
标题/正文为空、600 秒冷却内、数据库写入失败）。

### 3.2 校验与节流

- 必须已绑定角色；`ReadString` 任一失败（空包、截断）或 `title.empty()` /
  `content.empty()` → `1`，不写库。
- 冷却：查 `feedback` 中该角色的 `MAX(created_at)`；若 `now - last < 600` 秒
  → `1`。与客户端 `canFeedBack()` 的 600 秒窗口一致，但服务端重启后仍然生效。
- 受理：以 `std::time(nullptr)` 写入 `feedback(role_id, title, content, created_at)`，
  回复 `0`；仅记录日志 `[world] feedback stored role=.. title=.. content=..`。
- 面板开关 `cs_role_suggest_open` 无状态，始终返回 `1`；客户端保存到
  `PM_FeedBackInterface+0x21` 后允许入口显示。

### 3.3 持久化（schema v50）

- 新表：
  ```sql
  CREATE TABLE feedback(
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    role_id INTEGER NOT NULL,
    title TEXT NOT NULL,
    content TEXT NOT NULL,
    created_at INTEGER NOT NULL);
  CREATE INDEX idx_feedback_role ON feedback(role_id, created_at);
  ```
- `kSchemaVersion` v49 → v50；v38 及更早迁移 fixture 均 `DROP TABLE feedback`
  后重启，验证迁移重新建表且旧角色/公会/商店数据保持。
- `Repository::SaveFeedback` 插入行；`Repository::LastFeedbackAt` 读
  `MAX(created_at)`（无行返回 `std::nullopt`）。无进程内临时状态。

## 4. 测试与验收

- `cmake --build build -j8`、`./build/pkq-server --self-test`、`ctest --test-dir
  build --output-on-failure` 全绿。
- `tools/vertical_slice.py` 新增 3 条 110 断言（fresh role `account+"gm110"`）：
  `cs_role_suggest_open` 回 `(1, consumed)`；空包、空标题、空正文、截断第二串均
  回单字节 `1`；合法 UTF-8 标题/正文回单字节 `0`；600 秒内再次提交回 `1`；
  总计 **381 PASS ×2**。
- `tools/persistence_check.py`：`SCHEMA_VERSION=50`，phase 62 新增 3 条断言：
  1. 提交成功写入 `feedback` 行（role/title/content/created_at），SIGKILL 后角色、
     open=1、行内容保持；
  2. 冷却内重复提交回 1、库中仍 1 行；再 SIGKILL 后仍回 1、仍 1 行；
  3. SQL 将 `created_at` 回拨 601 秒 → 第二次报告回 0，库中两行按顺序保存；
     再 SIGKILL 后两行仍在，版本为 50。
  总计 **238 PASS**。
- v36/v37/v38 迁移 fixture 改为额外 `DROP TABLE feedback`；v38 断言迁移后
  `feedback` 表存在且为空。
- arm64 原 UI（2026-12-22 结论：**原 UI 入口不可达**）：
  - 角色信息面板可正常从主城头像打开、个人资料/设置 tab 切换与关闭都正常；
    面板内无可见「联系GM」入口。CCB `gui_main_role_information.ccbi` 确实包含
    `onConnectGM` / `new_btn_gm01.png`，Frida 找到 `CCMenuItemImage`（回调
    `fn=0x16d18a8`、pos (20,-10)、sz 70x75、enabled=1、world tap=(915,1025)），
    但其上层 `CCMenu` 的父 `CCNode` `visible=0`（地址随重开变化），且该隐藏节点
    不属任何面板可见字段切换；同位置可见的 ThemeBoss 菜单（`fn=0x16d2104`，
    tap=(904,995)）与 GM 菜单重叠，点击 `(915,1025)`/`(915,1052)` 等命中
    ThemeBoss，只发 `cs_titleboss_show_history 0x4859`，从未发 `0x2794/0x2796`。
  - 新聊天 `PM_LayerRoomChatMain`（`gui_main_new_chat.ccbi`）仅有 世界频道/
    本服频道/系统消息/公会 等 tab 与两个「禁言」label，无 GM/反馈 tab；旧
    `TK_LayerChatList` 仍挂在场景屏外 `(1552,771)`，未提供可达 GM 入口。
  - 日志 `0x2794/0x2795/0x2796/0x2797` 与 `feedback` 写入计数均为 0；本项不做
    服务端开关绕过/自造面板验收。协议与持久化已由 `vertical_slice`（3 条 110
    断言）与 `persistence_check` phase 62 覆盖，基线当前 **418 ×2 / 266**，schema
    仍 v52。
  - 截图：`artifacts/b7_20261221/m32_feedback_role_info_no_entry_20261222.jpg`
    （角色信息无入口）与 `artifacts/b7_20261221/m32_feedback_chat_tabs_no_gm_20261222.jpg`
    （聊天面板无 GM tab）。
  - 结论：**110 原 UI 不可达**，不以坐标误触 ThemeBoss 记为通过；不宣称已验。

## 5. 备注

- 反馈内容不参与任何后续业务，只作为 GM 收件箱留存在 SQLite；无删除/查询协议，
  需要时直接查 `feedback` 表。
- `protocol.yaml` 原有条目已经正确描述两条命令的两个字符串入参和 `ReadUINT8`
  应答，本轮无需改帧映射表（相邻 +1）。
