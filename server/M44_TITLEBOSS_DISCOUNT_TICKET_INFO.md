# M44 王者Boss折扣券信息（`0x4895` → `0x4896`）

> 状态：**协议级 + 持久化断言 + arm64 原 UI 验收已完成**（2026-12-21）；
> **无新增协议映射、无 schema 变更**（`SCHEMA_VERSION` 仍 v52）。
> 一条 STUB 改为真实 handler：
> `cs_titleboss_discount_ticket_info 0x4895 → 0x4896`（相邻 +1，`frame.hpp` / `protocol.yaml` /
> `--self-test` 无需改动）。
> 断言基线：`vertical_slice` **412 ×2**（原 411 + 1 条 M44，同库重启服务后
> 两账号各跑一遍全绿）、`persistence_check` **262**（原 261 + phase 74 一条）、
> `stub_report --no-log` **252 implemented / 1004 stubs**（原 251 / 1005）；
> build / `--self-test` / ctest 1/1 全绿。

---

## 1. 目标与边界

**目标**：补上 `PM_ThemeBossManager` 的只读折扣券信息请求
`cs_titleboss_discount_ticket_info 0x4895`，让原客户端的充值/礼包/商店支付等入口
收到合法应答，不再打到 0 字节 STUB。

**语义**：
- 请求体是一个 `u32 selector`；所有反编译调用入口均传 0；
- 回包按 `PM_ThemeBossManager::sc_titleboss_discount_ticket_info @0x1d05310`：
  `u32 scalar`，随后 `u16 n1 + n1 × 折扣券行`，再 `u16 n2 + n2 × 折扣券行`；
  每行 `{u64 ticketID, u32 configID, u32 usedFlag, u32 field3, u32 field4, u8 state}`；
- 本服没有折扣券持有/发放状态（无对应表或写命令），因此两组列表均为空，
  scalar 为 0，整帧 8 字节：`00 00 00 00 00 00 00 00`；
- 只读：不写库、不推送、无新增表/列/迁移。

**不包含**：
- `cs_titleboss_discount_ticket_active 0x4897`、`cancel 0x4899`、
  `read 0x489B` 等折扣券写命令仍是 STUB；
- 不生成/发放折扣券实例，不建模代金券钱包；
- 不批量实施 B8 剩余 1004 条协议桩。

---

## 2. 反编译依据与线序

- 请求 `PM_ThemeBossManager::cs_titleboss_discount_ticket_info @0x01d0522c`：
  `SerBuffer::WriteBegin` → `WriteUINT8(0)` → `WriteUINT16(0x4895)` →
  `WriteUINT32(param_1)` → `WriteEnd`，命令 `0x4895`，等待 `0x4896`。
  反编译调用者包括 `TK_RoleData::goCharge` / `goCharge2`、
  `PM_ChargeInterface::onEntryClicked`、`PM_NodePDDEntrance::onClick`、
  `PM_NodeDiscountTicket::onServerMsgRecv`、`PM_ShopPay::onServerMsgRecv` 等，
  全部传 `param_1=0`。
- 回包 `PM_ThemeBossManager::sc_titleboss_discount_ticket_info @0x01d05310`
  读取顺序：
  1. `u32 scalar`（客户端存到 manager+0x90）
  2. `u16 n1`，随后 n1 行：
     `u64 ticketID`（`getDiscountTicketInfo(u64)` 按它匹配）、
     `u32 configID`（`getDiscountTicketData(int)` 按它查
     `xml/voncher_description.xb` 配置）、
     `u32 usedFlag`（`getDiscountTicketNum` / `getDiscountTicketListByPrice`
     判别 `==0` 可用）、`u32 field3`、`u32 field4`、
     `u8 state`（`sc_titleboss_discount_ticket_read` 会置 2）
  3. `u16 n2`，随后 n2 行，行结构同上；
  4. 清除旧数组（manager+0xa0 / +0xa8）后重建，不读取尾部字节。
- 原 UI 进入充值页时会先发一次 `0x4895`，面板为每张充值卡调用
  `canUseDiscountTicket(price)` 并在卡片底部显示「可用代金券：0」。

---

## 3. 服务端实现

- `include/pkq/world.hpp`：
  - 新增 `kCmdTitlebossDiscountTicketInfo = 0x4895`、
    `kScTitlebossDiscountTicketInfo = 0x4896`；
  - 新增 `OnTitlebossDiscountTicketInfo` 声明。
- `src/world.cpp`：
  - `HandleCommand` 新增
    `case kCmdTitlebossDiscountTicketInfo: OnTitlebossDiscountTicketInfo(session, in, out); break;`；
  - `World::OnTitlebossDiscountTicketInfo`：读取 `u32 selector`，写
    `WriteU32(0)` + `WriteU16(0)` + `WriteU16(0)`；日志
    `[world] titleboss discount ticket info role=<id> selector=<n> rows=0/0`；
  - 无推送、无写库、无迁移改动。

---

## 4. 持久化

**无 schema 变更（仍 v52）**：该帧只读且不写库。`tools/persistence_check.py`
新增 phase 74 一条：
- 新账号 `account + "tb44"` 在 SIGKILL 前请求 `0x4895`，确认
  scalar=0、两列表为空且整帧完整消费；
- SIGKILL 重启后重新登录同一账号，回包一致且角色快照不变；
- 总计 **262** 条断言末行 `ALL CHECKS PASSED`，`user_version=52`。

---

## 5. 测试

- `tools/vertical_slice.py`：
  - 新增 `CMD_TITLEBOSS_DISCOUNT_TICKET_INFO = 0x4895` /
    `SC_TITLEBOSS_DISCOUNT_TICKET_INFO = 0x4896`；
  - 新增 `read_discount_ticket_row` 与 `titleboss_discount_ticket_info`：
    请求 `struct.pack(">I", selector)`，解析 `u32 scalar + u16 n1 + rows +
    u16 n2 + rows` 并校验无尾随字节；
  - 好友送体力切片新增 30a3 断言：`selector=0` 时 scalar=0、两组列表为空、
    完整消费；
  - 同库重启服务后 `vs1` / `vs2`（`m44aa1` / `m44bb2`）均 **412 PASS**。
- `tools/persistence_check.py`：**262 PASS**（phase 74 一条，SIGKILL 前后回包
  与角色快照一致）；`SCHEMA_VERSION=52` 不变。
- `python3 tools/stub_report.py --no-log`：
  **252 implemented / 1004 stubs**（本轮 +1 implemented / −1 stubs）。

---

## 6. arm64 原 UI 验收

- 2026-12-21 使用 AVD `pkq` + `build/libgame_fix28.so` + `/tmp/pkq_b7.db` 副本
  `/tmp/pkq_m44_ui.db`（原库未改）启动 v52 测试服务（12381），
  `bash tools/m5_launch.sh` 冷启动 `M5 PASS (error get=0)`。
- 原主城顶部充值入口 `PM_ChargeEntry (965,466)` 点击后打开充值面板：
  - 实收 `0x4895 in=4B -> 0x4896 out=8B`（日志两次
    `[world] titleboss discount ticket info role=1 selector=0 rows=0/0`，
    客户端初始化与 `onEntryClicked` 各发一次）；
  - 充值面板 8 张商品卡全部正常渲染，每张卡底部显示「可用代金券：0」，
    无 SIGSEGV；
  - 截图 `artifacts/m44_titleboss_discount_tickets_20261221.png`。
- 验收后停止测试库服务并恢复原 12381 服务与 `/tmp/pkq_b7.db`（启动日志
  `[db] schema at version 52 (was 52)`）。

---

## 7. 遗留 / 待办

- 折扣券激活/取消/已读（`0x4897` / `0x4899` / `0x489B`）仍为 STUB；
  当前不发放任何折扣券，充值面板的优惠券区恒为 0；
- 若以后建模折扣券，需要新增持久化表/发放路径，并把本帧的两组列表按角色实例
  填回，同时补 `active/cancel/read` 写帧与原 UI 断言；
- B8 剩余 1004 条协议桩只登记、不批量实施。
