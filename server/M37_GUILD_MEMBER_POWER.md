# M37 公会成员权限与弹劾列表基础帧（`TK_UnionManager`）

> 状态：**协议级 + 持久化断言 + arm64 原 UI 成员面板验收已完成**（2026-12-21）；
> **无新增协议映射、无 schema 变更**（`SCHEMA_VERSION` 仍 v51）。
> 三个 STUB 命令改为只读 handler：
> `cs_family_get_member_power 0x3426 → 0x3427`、
> `cs_family_impeach_list 0x344C → 0x344D`、
> `cs_family_request_list 0x340F → 0x3410`；
> 三对均相邻 +1，`frame.hpp` / `protocol.yaml` / `--self-test` 无需改动。
> 断言基线：`vertical_slice` **399 ×2**（原 396 + 3 条 M37，同库重启服务后
> 两账号各跑一遍全绿）、`persistence_check` **250**（原 249 + phase 67 一条）、
> `stub_report --no-log` **235 implemented / 1021 stubs**（原 232 / 1024）；
> build / `--self-test` / ctest 1/1 全绿。

---

## 1. 目标与边界

**目标**：补齐公会大厅 `成员` 页签（`TK_NodeUnionButton` type `0x25a`）进入
`TK_LayerMemberManager` / `TK_LayerUnionMemberList` 所需的三条只读命令，使原面板
能拿到当前角色的权限位图、弹劾列表与申请列表状态，避免 `0x3426 / 0x344C / 0x340F`
继续落到零值 STUB。

**不包含**：
- 本切片不实现权限修改、踢人、转让会长、弹劾提交、撤回/审批申请等写命令
  （`cs_family_change_member_power` / `cs_family_kick` / `cs_family_owner_impeach` /
  `cs_family_invite_request` / `cs_family_refuse_join` 当时仍是 STUB；
  M38/M39 已补齐其中大部分，剩余见 §7）；
- 不新增表/列，不写库，三个 handler 全部只读；
- 不改变现有单机「申请自动通过 / 会长退出即解散」语义。

---

## 2. 反编译依据与线序

反编译源码：`../reverse/code/readable/TK_UnionManager/` 下
`cs_family_get_member_power.c`、`sc_family_get_member_power.c`、
`cs_family_impeach_list.c`、`sc_family_impeach_list.c`、
`cs_family_request_list.c`、`sc_family_request_list.c`、`queryCanImpeach.c`；
以及 `TK_NodeUnionButton/onEntranceClicked.c`、`onServerMsgRecv.c`、
`TK_NodeUnionMember/setMemberData.c`、`TK_LayerMemberManager/onResetWnd.c`。

### 2.1 `cs_family_get_member_power 0x3426 → 0x3427`

- 请求空体。
- `sc_family_get_member_power @0x1f91668` 读 `u16 count`，随后 `count × u8 code`。
- 客户端把 code 写入 `TK_UnionManager+0x100..0x106` 七个权限开关：
  - `1` 加人 / 审核申请；
  - `2` 踢人；
  - `3` 转让会长；
  - `4` 改职位；
  - `5` 公会战；
  - `6` 解散；
  - `7` 改公告 / 宣言。
- 客户端收到 code `1` 时会在 `sc_family_get_member_power` 内自动发
  `cs_family_request_list`（`0x340F`），所以必须同步实现第 2.3 条，否则会再次
  落入 STUB。

### 2.2 `cs_family_impeach_list 0x344C → 0x344D`

- 请求空体。
- `sc_family_impeach_list @0x1f928d4` 先读 `u8 allowed`；只有 `allowed == 1`
  才继续读 `u16 count` + `count × u32 roleID`。
- 客户端 `TK_UnionManager::queryCanImpeach(roleID)` 线性查找刚收到的
  `roleID` 数组：
  - `TK_NodeUnionMember::setMemberData` 在会长行上用当前角色自己的 `roleID`
    查询，命中才显示弹劾按钮；
  - `TK_NodeUnionButton::onEntranceClicked` 的 `0x25a` 分支先发
    `cs_family_impeach_list`，`onServerMsgRecv` 收到 `0x344D` 且
    `allowed == 1` 时调用 `TK_LayerUnionCommand::goLayerType(1)` 打开
    `TK_LayerMemberManager`（成员面板），即原 UI 成员页入口依赖此回包。

### 2.3 `cs_family_request_list 0x340F → 0x3410`

- 请求空体。
- `sc_family_request_list @0x1f90704` 先读 `u8 status`；只有 `status == 0`
  才继续读 `u16 count` + `count × PM_FamilyReuest` 行。
- 当前服务端 `cs_family_request_join` 自动通过，没有待审核申请，因此固定回
  `u8 0 + u16 0`（3 字节完整合法帧）。

---

## 3. 服务端实现

- `include/pkq/world.hpp`：
  - 公会命令常量区新增三对命令：
    `kCmdFamilyRequestList/kScFamilyRequestList = 0x340F/0x3410`、
    `kCmdFamilyGetMemberPower/kScFamilyGetMemberPower = 0x3426/0x3427`、
    `kCmdFamilyImpeachList/kScFamilyImpeachList = 0x344C/0x344D`；
  - 新增 `OnFamilyRequestList` / `OnFamilyGetMemberPower` /
    `OnFamilyImpeachList` 声明。
- `src/world.cpp`：
  - `HandleCommand` 在 `kCmdFamilyInfo` 后新增三个 case；
  - 三个 handler 放在 `OnFamilyInfo` 与 `OnFamilyCreateConsume` 之间，复用
    `RoleOf(session)`、`GuildOf(*role)` 与 `GuildMember`；
  - **权限映射**：
    - 无角色或无公会：`count = 0`；
    - 会长（`member.title == kGuildTitleOwner` 或
      `guild.owner_role_id == role.id`）：`[1,2,3,4,5,6,7]`；
    - 副会（`member.title == 2`）：`[2,4]`（当前建会/入会流程不会产生
      title 2，handler 预留该分支）；
    - 普通成员（title 0）：空列表；
  - **impeach 语义**：
    - 无公会：只回 `u8 allowed = 0`（1 字节）；
    - 有公会：`u8 allowed = 1` + `u16 count` + 所有非会长的
      `guild.members` 的 `roleID`（跳过 `owner_role_id` 与
      `title == kGuildTitleOwner`）；
  - **申请列表**：固定 `u8 status = 0` + `u16 count = 0`；
  - 日志：`[world] family request_list ...`、`[world] family member_power ...`、
    `[world] family impeach_list ...`；
  - 全部只读，不调用 `SaveRole` / `SaveGuild`，不推送。

---

## 4. 持久化

**无 schema 变更（仍 v51）**：三个 handler 不写角色、公会或背包。
`persistence_check.py` 新增 phase 67（一条断言）：全新会长账号与成员账号经
SQL 给足金币后建会 / 入会，验证会长权限 `[1..7]`、请求列表 `(0,0)`、
申请/弹劾列表，再 SIGKILL 服务并重启，两账号重新登录后的
`member_power` / `request_list` / `impeach_list` 结果与重启前完全一致。

---

## 5. 测试

- `tools/vertical_slice.py`：新增 3 条断言（公会创建 / 加入 / 解散流程内）：
  1. 会长创建公会后：`0x3426→0x3427` 返回 `[1,2,3,4,5,6,7]` 且整帧消费，
     `0x340F→0x3410` 回 `status=0/count=0`，`0x344C→0x344D` 回
     `allowed=1` + 空列表；
  2. 第二账号加入后：普通成员 `member_power` 为空列表，会长与成员调用
     `impeach_list` 均回 `allowed=1` 且列表为 `[guest_role]`；
  3. 解散公会后：`member_power` 空列表，`impeach_list` 仅回 `allowed=0`，
     `request_list` 仍回合法 `0/0`。
  - 同库重启服务后 `vs1` / `vs2` 均 **399 PASS**。
- `tools/persistence_check.py`：**250 PASS**，phase 67 一条；
  `SCHEMA_VERSION=51` 不变。
- `python3 tools/stub_report.py --no-log`：
  **235 implemented / 1021 stubs**（本轮 +3 implemented / −3 stubs）。

---

## 6. arm64 原 UI 验收（AVD `pkq` + `build/libgame_fix28.so` + 测试库副本）

- 2026-12-21 在 AVD `pkq`（arm64，无 houdini）用 `build/libgame_fix28.so` 和
  `/tmp/pkq_b7.db` 的测试库副本 `/tmp/pkq_m37_ui.db`（原库未改）启动服务，
  `bash tools/m5_launch.sh` 冷启动 `M5 PASS (error get=0)`。
- 主城点 `公会 (888,1722)` 打开 `TK_LayerUnionCommand` / `TK_LayerUnionMain`；
  服务端日志实收：
  - `0x3405 in=0B -> 0x3406 out=228B`（公会信息）；
  - `0x3426 in=0B -> 0x3427 out=9B`（`member_power role=1 guild=1 count=7`）；
  - `0x340F in=0B -> 0x3410 out=3B`（`request_list status=0 count=0`）。
- 点公会大厅左侧 `成员` 按钮（`TK_NodeUnionButton` type `0x25a`）：
  - 服务端实收 `0x344C in=0B -> 0x344D out=7B`
    （`family impeach_list role=1 guild=1 allowed=1 rows=1`）；
  - 客户端打开原面板 `TK_LayerMemberManager` + `TK_LayerUnionMemberList`，
    实际渲染两名成员行：`vsh11106`（会长，在线）/ `guest_3`（成员，离线，
    管理按钮），无 SIGSEGV；
  - 会长行未显示弹劾按钮符合 `queryCanImpeach(self roleID=1)` 返回 false 的
    设计（弹劾列表只含非会长 roleID）；切换到成员账号确认弹劾按钮本轮未做。
- 证据截图：`artifacts/m37_guild_members_20261221.png`。
- 验收后已停止测试库服务并恢复原 12381 服务（`/tmp/pkq_b7.db`）。

---

## 7. 遗留 / 待办

- 公会剩余 STUB 集中在贡献/能量/仓库/钱包与公会战（膜拜、权限修改、踢人、
  公告/口号、审批/拒绝、日志/搜索/邀请等已由 M31/M38/M39 补齐），按
  `stub_report` 后续分片推进；
- 当前服务端没有副会（title 2）创建路径，副会权限分支仅协议预留；
- 原 UI 只验证了会长账号打开成员面板与两行渲染；成员账号视角的弹劾按钮显示
  与点击提交（写命令）未在本轮验收；
- B8 剩余 1021 条协议桩只登记，不批量实现。
