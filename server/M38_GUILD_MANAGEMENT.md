# M38 公会管理写命令（`TK_UnionManager` / `TK_LayerUnionManager` / `TK_LayerMemberManager`）

> 状态：**协议级 + 持久化断言 + arm64 原 UI 公告/口号写帧验收已完成**
> （2026-12-21）；**无新增协议映射、无 schema 变更**（`SCHEMA_VERSION` 仍 v51）。
> 五个 STUB 命令改为真实 handler：
> `cs_family_kick 0x3407 → 0x3408`、
> `cs_family_change_notice 0x340D → 0x340E`、
> `cs_family_change_member_power 0x341D → 0x341E`、
> `cs_family_owner_impeach 0x3434 → 0x3435`、
> `cs_family_change_slogan 0x3438 → 0x3439`；
> 五对均相邻 +1，`frame.hpp` / `protocol.yaml` / `--self-test` 无需改动。
> 断言基线：`vertical_slice` **403 ×2**（原 399 + 5 条 M38，同库重启服务后
> 两账号各跑一遍全绿）、`persistence_check` **252**（原 250 + phase 68 两条）、
> `stub_report --no-log` **240 implemented / 1016 stubs**（原 235 / 1021）；
> build / `--self-test` / ctest 1/1 全绿。

---

## 1. 目标与边界

**目标**：补齐公会大厅「管理」菜单与成员面板背后的五条写命令，使原客户端
能够执行公告/口号编辑、职位调整、弹劾会长、转让会长与踢人，不继续落到零值
STUB。

**不包含**：
- 不新增表/列，不改 `SCHEMA_VERSION`（仍 v51）；所有变更直接复用
  `guild` / `guild_member` 表与既有 `SaveGuild` / `SaveGuildMember` /
  `DeleteGuildMember`；
- 不改 `cs_family_request_join` 的自动通过语义；本切片不补审批/拒绝申请与公会
  日志（M39 已补齐）；
- 不改公会解散/退出语义；本切片不补公会改名、公会战、膜拜/贡献/仓库等命令
  （膜拜已由 M31 补齐，其余仍为 STUB，见 §7）。

---

## 2. 反编译依据与线序

反编译源码：`../reverse/code/readable/TK_UnionManager/` 下
`cs_family_kick.c` / `sc_family_kick.c`、`cs_family_change_notice.c` /
`sc_family_change_notice.c`、`cs_family_change_member_power.c` /
`sc_family_change_member_power.c`、`cs_family_owner_impeach.c` /
`sc_family_owner_impeach.c`、`cs_family_change_slogan.c` /
`sc_family_change_slogan.c`，以及 `TK_LayerUnionManager/`、
`TK_LayerUnionNoticeChange/`、`TK_LayerUnionChangeSlogan/` 的事件入口。

### 2.1 `cs_family_kick 0x3407 → 0x3408`

- 请求：`u32 roleID`。
- `sc_family_kick @0x1f961ec`：先读 `u8 status`；`status == 0` 才继续读一个
  unused `u8` + 完整 `PM_FamilyInfo` 行。
- 权限 code `2`（会长/副会）可踢人；不能踢自己、不能踢会长；副会不能踢副会；
  目标不在公会/目标为会长回拒绝。

### 2.2 `cs_family_change_notice 0x340D → 0x340E`

- 请求：`string text`（`SerBuffer` 为 `u16 len + bytes`）。
- `sc_family_change_notice @0x1f905a0`：`u8 status`；`status == 0` 时继续
  `u8` unused + `string notice`。
- 权限 code `7` 属于会长：仅会长可改；空串或超过 `kGuildTextMaxBytes = 200`
  字节拒绝；成功写 `guild.notice` 并回显新公告。

### 2.3 `cs_family_change_member_power 0x341D → 0x341E`

- 请求：`u32 roleID + u16 power`。
- `sc_family_change_member_power @0x1f90f90`：只读一个 `u8 status`；
  `1` 为成功，其他值客户端显示错误提示。
- `power` 语义：`1` 转让会长、`2` 升副会、`3` 降为普通成员（客户端降职时
  发送 title `3`，服务端归一化为内部 title `0`）。
- 转会仅会长可做；副会可升降普通成员（权限 code `4`）；不能改自己、不能把
  会长作为目标；转让会长同时改写 `guild.owner_role_id` / `owner_name` 和双方
  `guild_member.title`。

### 2.4 `cs_family_owner_impeach 0x3434 → 0x3435`

- 请求空体。
- `sc_family_owner_impeach @0x1f91e90`：只读 `u8 status`，`1` 为成功；
  客户端成功后自动发 `cs_family_get_member_power` 刷新权限位图。
- 只有非会长公会成员可以弹劾当前会长；单机/单会长模型下，弹劾成功后发起
  弹劾的成员成为新会长，原会长降为普通成员，并同步改写 `guild.owner_role_id`
  / `owner_name` 与双方 `guild_member.title`。

### 2.5 `cs_family_change_slogan 0x3438 → 0x3439`

- 请求：`string text`。
- `sc_family_change_slogan @0x1f90420`：与公告同构，`u8 status`；`status == 0`
  时 `u8` unused + `string slogan`。
- 仅会长可改；空串或超过 200 字节拒绝；成功写 `guild.slogan` 并回显新口号。

---

## 3. 服务端实现

- `include/pkq/world.hpp`：
  - 新增五对命令常量：`kCmdFamilyKick/kScFamilyKick = 0x3407/0x3408`、
    `kCmdFamilyChangeNotice/kScFamilyChangeNotice = 0x340D/0x340E`、
    `kCmdFamilyChangeMemberPower/kScFamilyChangeMemberPower = 0x341D/0x341E`、
    `kCmdFamilyOwnerImpeach/kScFamilyOwnerImpeach = 0x3434/0x3435`、
    `kCmdFamilyChangeSlogan/kScFamilyChangeSlogan = 0x3438/0x3439`；
  - 新增 `kGuildTitleVice = 2`、`kGuildTitleMemberRequest = 3`、
    `kGuildTextMaxBytes = 200`；
  - 新增五个 `OnFamily*` handler 声明。
- `src/world.cpp`：
  - `HandleCommand` 在 `kCmdFamilyImpeachList` 后新增五个 case；
  - 五个 handler 放在 `OnFamilyImpeachList` 与 `OnFamilyCreateConsume` 之间，
    复用 `RoleOf(session)`、`GuildOf(*role)`、`GuildMember.title`、
    `guild.owner_role_id` 与既有 Repository 方法；
  - **失败回滚**：内存中的 `guild->notice/slogan/owner_role_id/owner_name`、
    `GuildMember.title` 与成员列表仅在落库成功后提交；`SaveGuild` /
    `SaveGuildMember` / `DeleteGuildMember` 失败时恢复原值并回错误码；
  - `kick` 成功后从 `guild->members`、`guild_of_role_` 移除目标，并把目标
    `role->guild_id` 置 0；回复 `0` + unused `u8` + 剩余 `PM_FamilyInfo`；
  - 日志：
    `[world] family kick ...`、`[world] family change_member_power ...`、
    `[world] family owner_impeach ...`、`[world] family change_notice ...`、
    `[world] family change_slogan ...`；
  - 不改任何推送协议，不新增 schema/迁移。

---

## 4. 持久化

**无 schema 变更（仍 v51）**：直接复用 `guild` 与 `guild_member` 表。
`persistence_check.py` 新增 phase 68（两条断言）：
1. 复用 phase 67 的公会，会长改公告/口号；普通成员改公告被拒；会长把成员升副会
   （权限位图 `[2,4]`）再降为成员（空权限）；普通成员尝试转让会长被拒；成员
   弹劾会长成功（新会长权限 `[1..7]`），新会长把会长身份转回原会长；第三账号
   入会后由会长踢出；
2. SIGKILL 后重启服务并重新登录三账号，重读 `0x3405` 公会行、`0x3426` 权限位图
   与 SQLite `guild.owner_role_id/notice/slogan` 及 `guild_member(role_id,title)`，
   与 kill 前一致。

---

## 5. 测试

- `tools/vertical_slice.py`：新增 5 条断言（公会流程内）：
  1. 会长改公告/口号成功且 `0x3405` 回显新值；普通成员改公告被拒；
  2. 升副会后副会权限位图 `[2,4]`，降职后空权限；普通成员尝试转让会长被拒；
  3. 成员弹劾会长后 `owner_role_id` 变为成员、旧会长降为普通成员、新会长权限
     位图 `[1..7]`，新会长再转让回原会长；
  4. 第三账号入会后被会长踢出，`0x3408` 回剩余 2 人公会行，被踢角色查询无公会
     且权限为空；会长踢自己被拒。
  - 同库重启服务后 `vs1` / `vs2` 均 **403 PASS**。
- `tools/persistence_check.py`：**252 PASS**，phase 68 两条；`SCHEMA_VERSION=51`
  不变。
- `python3 tools/stub_report.py --no-log`：
  **240 implemented / 1016 stubs**（本轮 +5 implemented / −5 stubs）。

---

## 6. arm64 原 UI 验收（AVD `pkq` + `build/libgame_fix28.so` + 测试库副本）

- 2026-12-21 在 AVD `pkq` 用 `build/libgame_fix28.so` 和 `/tmp/pkq_b7.db` 的
  测试库副本 `/tmp/pkq_m38_ui.db`（原库未改）启动服务，
  `bash tools/m5_launch.sh` 冷启动 `M5 PASS (error get=0)`。
- 主城点 `公会 (888,1722)` 打开 `TK_LayerUnionMain`，服务端实收
  `0x3405 in=0B -> 0x3406 out=228B`。
- 点底部公告面板的 `修改`（菜单项中心 `(191,2051)`）打开原面板
  `TK_LayerUnionNoticeChange`，输入公告后点 `确定`：
  服务端实收 `0x340D in=10B -> 0x340E out=12B`
  （`family change_notice actor=1 guild=1 status=0 bytes=8`），数据库副本
  `guild.notice = 'no***e38'`，主面板左下公告刷新；截图
  `artifacts/m38_guild_notice_20261221.png`（输入框/客户端对 8 字节串做掩码
  显示）。
- 点左侧 `管理`（`(87,673)`）打开 `TK_LayerUnionManager`，看到
  `公会改名 / 公会口号 / 成员审核 / 退出公会`；点 `公会口号` 打开
  `TK_LayerUnionChangeSlogan` 并点 `确定`：
  服务端实收 `0x3438 in=32B -> 0x3439 out=34B`
  （`family change_slogan actor=1 guild=1 status=0 bytes=30`），回包成功；
  本次 UI 输入焦点未替换默认口号，DB 仍保存默认 30 字节口号，协议链路本身已
  实收验证，口号改值持久化由 phase 68 覆盖。
- 未通过原 UI 逐项点击：踢人/升副会/降职/转让/弹劾按钮与成员面板操作仍由
  `vertical_slice` 与 `persistence_check` 覆盖。
- 验收后已停止测试库服务并恢复原 12381 服务（原库 `/tmp/pkq_b7.db`）。

---

## 7. 遗留 / 待办

- 公会其余写/读命令仍为 STUB：贡献/能量/仓库/钱包、公会改名、公会战/科技等
  （审批/拒绝申请与公会日志已由 M39 补齐，膜拜已由 M31 补齐）；
- 原 UI 只直接点击验收了公告与口号写帧；踢人/职位/弹劾按钮的 UI 交互未逐项
  点验，待 B7 或后续切片补；
- B8 剩余 1016 条协议桩只登记，不批量实现。
