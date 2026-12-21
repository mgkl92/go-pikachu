# M39 公会申请 / 搜索 / 日志 / 邀请（`TK_UnionManager` / `TK_LayerUnionMain` / `TK_LayerCreateUnionList`）

> 状态：**协议级 + 持久化断言 + arm64 原 UI 日志面板验收已完成**（2026-12-21）；
> **无新增协议映射、无 schema 变更**（`SCHEMA_VERSION` 仍 v51）。
> 六个 STUB 命令改为真实 handler：
> `cs_family_cancel_join 0x33FF → 0x3400`、
> `cs_family_agree_join 0x3401 → 0x3402`、
> `cs_family_refuse_join 0x3403 → 0x3404`、
> `cs_family_get_log_list 0x3412 → 0x3413`、
> `cs_family_search_by_family_name 0x341B → 0x341C`、
> `cs_family_invite_request 0x3451 → 0x3452`；
> 六对均相邻 +1，`frame.hpp` / `protocol.yaml` / `--self-test` 无需改动。
> 断言基线：`vertical_slice` **407 ×2**（原 403 + 4 条 M39，同库重启服务后
> 两账号各跑一遍全绿）、`persistence_check` **254**（原 252 + phase 69 两条）、
> `stub_report --no-log` **252 implemented / 1004 stubs**（原 246 / 1010）；
> build / `--self-test` / ctest 1/1 全绿。

---

## 1. 目标与边界

**目标**：补齐公会申请审批、取消申请、邀请、按名字搜索与公会日志入口，继续收口
`TK_UnionManager` 的剩余高调用者命令，使原 UI 的成员审核/搜索/日志入口不再落到
零值 STUB。

**不包含**：
- 不新增表/列，不改 `SCHEMA_VERSION`（仍 v51）；成员入会继续复用
  `guild_member` / `JoinGuild`；
- 改变 `cs_family_request_join` 的「单机自动通过」语义，因此不建立待审申请
  持久化队列；
- 不实现公会日志写入模型（`cs_family_get_log_list` 回空体即客户端空函数所需），
  不实现邀请消息/邮件投递，不实现公会贡献/能量/仓库/改名/公会战等仍为 STUB
  的命令。

---

## 2. 反编译依据与线序

反编译源码：`../reverse/code/readable/TK_UnionManager/` 下六对
`cs_family_*`/`sc_family_*`，以及 `TK_NodeUnionButton/onEntranceClicked.c`、
`TK_LayerCreateUnionList/onSearchClicked.c`、`TK_LayerUnionMain`、
`PM_LayerUnionLog`、`TK_LayerChatBoard/onToUnionClick.c`。

### 2.1 `cs_family_get_log_list 0x3412 → 0x3413`

- 请求空体。
- `sc_family_get_log_list @0x1f90964` 是空 reader（直接返回 1，不读任何字节），
  因此合法回包是 **0 字节 payload** 的 `0x3413`。
- 原 UI `TK_NodeUnionButton::onEntranceClicked` 的 `0x25b` 分支会发此命令；
  `PM_LayerUnionLog` 用它作为「公会动态」页面入口。

### 2.2 `cs_family_search_by_family_name 0x341B → 0x341C`

- 请求：C 字符串**原始字节**（`strlen` 后 `SerBuffer::Write`，没有 `u16` 长度前缀）。
- 响应 `sc_family_search_by_family_name @0x1f96e34`：`u8 status`；仅 `status == 1`
  继续读 `u16 count` + `count × PM_FamilySummary::create`。
- `PM_FamilySummary::create` 与公会列表行复用 `WriteGuildSummaryRow`：
  `u32 familyID, string name, string ownerName, u16 curNum, u16 level, u32 rank,
  string notice, u8 isRequest, u32 ownerRoleID, u32 worldRank, string slogan,
  u128 fightPower, u32 score, u32 crossRank, u16 serverID`。
- 本实现按公会名子串匹配、按 `id` 排序；空查询回 `status = 2`。

### 2.3 `cs_family_agree_join 0x3401 → 0x3402`

- 请求：`u32 roleID`。
- `sc_family_agree_join @0x1f95e10`：`u8 status`；仅 `status == 0` 继续读一个
  unused `u8` + 完整 `PM_FamilyInfo::update` 行。
- 仅公会会长可操作；目标角色需当前无公会且公会人数 `< 50`，成功走
  `JoinGuild(guild, role, kGuildTitleMember)` 写 `guild_member` 并通知客户端。
- 本服申请自动通过，因此 `agree_join` 也作为会长直接拉无公会角色入会的真实路径。

### 2.4 `cs_family_refuse_join 0x3403 → 0x3404`

- 请求：`u32 roleID`。
- `sc_family_refuse_join @0x1f90000`：`u8 status`；仅 `status == 0` 继续读一个
  unused `u8` 并让客户端移除待审行。
- 仅公会会长可操作；目标需存在、不是自己且当前无公会才能回 `status = 0`。

### 2.5 `cs_family_cancel_join 0x33FF → 0x3400`

- 请求：`u32 familyID`。
- `sc_family_cancel_join @0x1f97278`：固定读 `u8 status, u8 flag, u32 familyID`。
  `status == 0 && flag == 1` 时客户端把匹配搜索行的「已申请」标记清掉；
  `flag == 0` 会再触发一次 `cs_family_request_list`。
- 本服无待审申请队列：无公会角色取消已存在公会的申请时回
  `status = 0, flag = 1, familyID`；公会不存在回 `status = 1`；已在公会内回
  `status = 2`；始终回显 `familyID`。

### 2.6 `cs_family_invite_request 0x3451 → 0x3452`

- 请求：`u32 roleID`。
- `sc_family_invite_request @0x1f93094`：只读 `u8 status`；`1..9` 会按编号显示
  客户端错误文本，`0` 为静默成功。
- 本实现要求操作者在公会内、目标在线加载且无公会；成功回 `0`。当前单机模型没有
  独立邀请列表/邮件入口，因此不持久化邀请记录。

---

## 3. 服务端实现

- `include/pkq/world.hpp`：
  - 新增六对命令常量：
    `kCmdFamilyCancelJoin/kScFamilyCancelJoin = 0x33FF/0x3400`、
    `kCmdFamilyAgreeJoin/kScFamilyAgreeJoin = 0x3401/0x3402`、
    `kCmdFamilyRefuseJoin/kScFamilyRefuseJoin = 0x3403/0x3404`、
    `kCmdFamilyGetLogList/kScFamilyGetLogList = 0x3412/0x3413`、
    `kCmdFamilySearchByName/kScFamilySearchByName = 0x341B/0x341C`、
    `kCmdFamilyInviteRequest/kScFamilyInviteRequest = 0x3451/0x3452`；
  - 新增六个 `OnFamily*` handler 声明。
- `src/world.cpp`：
  - `HandleCommand` 在 `kCmdFamilyChangeSlogan` 后新增六个 case；
  - handler 放在 `OnFamilyImpeachList` 与 `OnFamilyKick` 之间：
    - `OnFamilyGetLogList`：记日志并保持 `out` 为空；
    - `OnFamilySearchByName`：从 `in->data()` 读取原始字节、去尾部 NUL、
      按 `guild.name.find(keyword)` 过滤并用 `WriteGuildSummaryRow` 写结果；
    - `OnFamilyAgreeJoin`：校验会长/目标/人数后调用 `JoinGuild`，成功回
      `0 + unused u8 + WriteFamilyInfo`；
    - `OnFamilyRefuseJoin`：校验会长与目标状态，成功回 `0 + u8`；
    - `OnFamilyCancelJoin`：校验公会在馆与角色是否已有公会，固定回 3 字段；
    - `OnFamilyInviteRequest`：校验操作者在公会、目标存在且无公会，回单字节
      `status`；
  - 日志前缀统一为 `[world] family get_log_list/search_by_name/agree_join/
    refuse_join/cancel_join/invite_request ...`；
  - 复用既有 `guild` / `guild_member` 表与 `JoinGuild`，不改 schema/迁移，
    不新增推送。

---

## 4. 持久化

**无 schema 变更（仍 v51）**：除 `agree_join` 复用 `JoinGuild` 写既有
`guild_member` 外，其余五条不写库。`persistence_check.py` 新增 phase 69
（两条断言）：
1. 复用 phase 67/68 的公会与账号，新建无公会账号验证：
   `get_log_list` 空体；按公会名搜索返回本会行（`curNum`/notice/slogan/owner 正确）；
   未知名字搜索回 `status=1/count=0`；邀请无公会角色成功、邀请自己失败；取消申请
   回 `0/1/familyID`；拒绝无公会角色成功、拒绝成员失败；普通成员调用 `agree_join`
   被拒；会长 `agree_join` 成功并回 3 人公会行与目标角色信息。
2. SIGKILL 后重启并重新登录，验证公会行 `curNum=3` 与三名成员 roleID 保持、
   搜索仍返回 `curNum=3` 的同一公会、目标账号 `0x3405` 仍读到该公会、SQLite
   `guild_member` 三行 `(role_id,title)` 与回包一致。

---

## 5. 测试

- `tools/vertical_slice.py`：新增 4 条断言（公会流程内，M39 申请/日志/搜索验证后
  让测试账号退出恢复原两人公会状态，保证后续 28u 离开断言不变）：
  1. `cs_family_get_log_list` 回空体；新无公会账号用原始公会名搜索命中目标公会
     且 notice/slogan/curNum 正确，未知名字搜索回 `1/[]`；
  2. 邀请无公会角色/邀请自己/邀请已入会成员状态区分；取消申请回 `0/1/familyID`，
     不存在公会返回非 0；拒绝无公会角色回 `0 + unused u8`，拒绝成员失败；普通
     成员调用 `agree_join` 被拒且目标仍无公会；
  3. 会长 `agree_join` 成功，公会行 `curNum=3` 且目标为新成员（title 0），目标
     自己的 `0x3405` 也读到该公会；
  4. 目标成员退出后公会回到 2 人，后续 28u 离开断言继续通过。
  - 同库重启服务后 `vs1` / `vs2` 均 **407 PASS**。
- `tools/persistence_check.py`：**254 PASS**，phase 69 两条；
  `SCHEMA_VERSION=51` 不变。
- `python3 tools/stub_report.py --no-log`：
  **252 implemented / 1004 stubs**（本轮 +6 implemented / −6 stubs）。

---

## 6. arm64 原 UI 验收（AVD `pkq` + `build/libgame_fix28.so` + 测试库副本）

- 2026-12-21 在 AVD `pkq` 用 `build/libgame_fix28.so` 和 `/tmp/pkq_b7.db` 的
  副本 `/tmp/pkq_m39_ui.db`（原库未改）启动服务，`bash tools/m5_launch.sh`
  冷启动 `M5 PASS (error get=0)`。
- 主城点 `公会 (888,1722)` 打开 `TK_LayerUnionMain`；点左侧 `动态`
  `(87,460)` 打开 `TK_LayerUnionCommand` / `PM_LayerUnionLog`，服务端实收：
  - `0x3412 in=0B -> 0x3413 out=0B`
    （`[world] family get_log_list role=1 guild=1 rows=0`）；
  - 原面板正常渲染返回按钮与列表，无 SIGSEGV；截图
    `artifacts/m39_guild_log_20261221.png`。
- 验收后已停止测试库服务并恢复原 12381 服务（原库 `/tmp/pkq_b7.db`）。
- 未通过原 UI 逐项验证：搜索/邀请/同意/拒绝/取消申请需要无公会账号或待审申请行，
  当前在会账号入口不可达；由 `vertical_slice` 与 `persistence_check` 覆盖。

---

## 7. 遗留 / 待办

- 公会剩余命令仍为 STUB：公会贡献/能量/仓库/改名/公会战/科技等，按
  `stub_report` 后续分片推进；
- 申请自动通过语义下没有待审申请持久化队列；`refuse_join` 与 `cancel_join`
  在真实待审场景只做了状态校验与 ack，后续如改审批流需同步补申请表；
- `cs_family_invite_request` 当前只回成功状态，无邀请邮件/消息模型；
- B8 剩余 1004 条协议桩只登记，不批量实现。
