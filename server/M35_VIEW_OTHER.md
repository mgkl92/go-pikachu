# M35 查看他人信息（角色对比面板，`TK_TeamData` / `PM_SpriteKingInterface`）

> 状态：**协议级 + 持久化断言已完成**（2026-12-20）；**无新增协议映射、无 schema 变更**
> （`SCHEMA_VERSION` 仍 v51）。四个 STUB 命令改为真实 handler：
> `cs_ger_view_other 0x28B3 → 0x28B4`、`cs_ger_view_other_dtl 0x28CA → 0x28CB`、
> `cs_team_view_other 0x34D7 → 0x34D8`、`cs_team_view_other_dtl 0x34D9 → 0x34DA`；
> 均相邻 +1，`frame.hpp` / `protocol.yaml` / `--self-test` 无需改动。
> arm64 原 UI（3v3/王者争霸/竞技场排行等入口打开角色对比面板）**尚未真机验收**，
> 列入 B7 待补。
> 断言基线：`vertical_slice` **395 ×2**（原 393 + 2，且同一 DB 重启服务后两账号各跑一遍
> 全绿）、`persistence_check` **248**（原 245 + phase 65 三条）、`stub_report --no-log`
> **229 implemented / 1027 stubs**（原 225 / 1031）；build / `--self-test` / ctest 1/1 全绿；
> schema **v51**。

---

## 1. 目标与边界

**目标**：角色对比面板所需的「查看他人队伍 / 查看他人角色详情」四个请求从零值桩变为
真实应答，复用在线的或已落库的任意角色公开数据：UI 名称、等级、总战力、最多 8 个
槽位精灵的完整 `GerData::copyData` 记录，以及 `PM_RoleCompareDataMgr::Read` 训练师
区块的完整骨架。

**不包含**：
- 新 schema/表；本模块纯读，不写任何角色状态；
- 训练师装备/阵型/伙伴/晶体/在线属性等尚无服务端模型的区块，如实按下发 0 行/零值，
  不伪造；
- 不修改 `PM_HomeLandInterface` / `PM_HomeBossManager`；
- 不批量补 B8 剩余协议桩（本轮登记后剩余 183 条）。

---

## 2. 反编译与客户端依据

- `TK_TeamData::cs_ger_view_other @0x1f7a420`：12 处调用（3v3 队友/排行/头像、
  `PM_NodeKingRaceGroup`、`PM_LayerCampainRank`、`PM_LayerDoubleMatch` 等），
  组帧 `[u8 flag][u16 0x28B3][u32 roleID][u16 serverID]`，发完置 `cmd+1`。
- `TK_TeamData::sc_ger_view_other @0x1f7a530`：`new TK_DataTeamCompare` →
  `TK_DataTeamCompare::read(buf, true)` → `TK_SceneTeamCompare::scene(obj, 0)`。
  `TK_DataTeamCompare::read @0x1d795ec` 读：`u32 roleID`、`string name`、
  `u16 level`、`u128 fightPower`（高 64 先写）、`u16 count` + `count × GerData`
  （最多 8 槽，槽位 `this+0x38 + i*8`）、`u16 swapCount` + 交换行
  （`{u64, u8}`，协议表只统计到 u16/u64/u8 相邻字段）。
- `TK_TeamData::sc_team_view_other 0x34D8` 与 `sc_ger_view_other` 同布局；
  `TK_TeamData::cs_team_view_other_dtl 0x34D9 → 0x34DA` 的接收器
  `TK_TeamData::sc_ger_view_other_dtl @0x1f7ce50` 是纯桩（只清 loading 提示），
  所以应答体为空。
- `PM_SpriteKingInterface::sc_ger_view_other_dtl @0x1ce4934` 对应
  `PM_RoleCompareDataMgr::Read @0x1cbd3c4`：`u32 roleID`、`string name`、
  `u8 sex`、`u16 level`、`u128 fightPower`、`u16 count` + `GerData` 行、
  `u16 equipCount` + `ItemData::ReadFromEquipSteam` 行、`u16 swapCount`、
  `u16 lieutenantCount`、训练师 5 个标量（`u32,u8,u32,u32,u32`，落在
  `TrainerEquipCompare+0x4/0x8/0xc/0x10/0x38`）、`u16 crystalCount`、
  `u16 onlineAttrCount`。`protocol.yaml` 的 25 个 `Read*` 是扫描片段的并集，
  并非完整消费顺序，因此服务端按完整 `Read` 路径输出，测试端按同一路径解析并
  断言恰好消费完。
- 两个请求在 `protocol.yaml` 里只列 `unsigned int,unsigned short`，真实客户端
  在 `u16 serverID` 之后还有 1 字节（flag/保留）；服务端只读取前 4 字节 `roleID`，
  忽略剩余请求尾，两种调用方式都兼容。
- `0x28CA` 在 `generated_handlers.cpp` 被 `PM_SpriteKingInterface` 与 `TK_TeamData`
  各注册一次；`World::HandleCommand` 的 `case` 先于生成分发器命中，所以两条链都走
  同一真实 handler。
- 角色性别/头像：`role` 表无性别列，客户端默认男训练师；详情里 `sex` 固定为 `1`，
  `head/title/vip` 相关字段为零/默认，与竞技场/好友真人行口径一致。

---

## 3. 服务端实现

- `include/pkq/world.hpp`：新增四个命令常量、四个 `On*` 声明，以及
  `ResolveViewRole` / `WriteTeamCompare` / `WriteRoleCompareDetail`。
- `src/world.cpp`：
  - `World::ResolveViewRole(session, role_id, storage)`：`role_id == 0` 返回空；若
    请求自己且在线返回 `RoleOf(session)`；否则复用 `ResolveHomeRole(role_id, storage)`
    从 SQLite `LoadRoleById` 读取离线角色（不要求目标在线）。
  - `World::WriteTeamCompare(target, requested_id, out)`：写
    `roleID, name, level, u128 fightPower, u16 count(≤8), count×WriteGerSnapshot,
    u16 swaps=0`。战力用既有 `FightPowerOf`（首发精灵 `attack*2+hp`，与
    `sc_role_info` / 竞技场行同口径）；目标不存在时保留请求的 `roleID` 并写空串、
    0 级、0 战力、0 精灵、0 交换，客户端能正常清掉 loading。
  - `World::WriteRoleCompareDetail(target, requested_id, out)`：同一头部后插入
    `u8 sex=1`，再写 8 槽精灵、`equips=0`、`swaps=0`、`lieutenants=0`、训练师五标量
    全 0、`crystalRows=0`、`onlineAttrRows=0`。未建模区块以数量 0 明确表达，客户端
    `PM_RoleCompareDataMgr::Read` 会跳过这些循环并完整消费帧。
  - `OnGerViewOther` / `OnGerViewOtherDtl` / `OnTeamViewOther` / `OnTeamViewOtherDtl`：
    读取请求 `u32 roleID`，`0x34D9` 不读请求、不回包体；其余输出上述帧并打
    `[world] ... view other` 日志。
- 顺带修复（为恢复同库两账号 `vertical_slice` 验证）：
  `World::PvpListBody` 排序把**当前在线角色**放在最前（其后仍按
  `ArenaClientCanFight` / 名次距离 / role id）。否则同库多角色并列 2000 时，前 5 行
  永远是最早创建的离线角色，新登录的两个真实账号互相看不见。该改动仍保持原
  「可点优先」规则，已由同库 `vs1→vs2`（中间重启服务）全绿验证。

---

## 4. 持久化

**无 schema 变更**（仍 v51）：四个命令是只读查询，服务器不写角色/任务/背包。
`persistence_check` 新增 phase 65（三条）验证离线加载路径：目标账号登录一次并关闭
→ SIGKILL 服务 → 重启后另一个账号通过 `0x28B3/0x34D7/0x28CA` 读回该目标的名称、
等级、战力、首发精灵完整记录（证明 `ResolveHomeRole` 从 SQLite 加载而非依赖内存），
`0x34D9` 空体；未知 roleID 返回结构完整的空帧；详情未建模区块全 0 且帧完整消费。

---

## 5. 测试

- `tools/vertical_slice.py` 新增 2 条（fresh role `account+"vo"` 作为观察者，目标为
  当前主角色，另测自身与不存在的 id）：
  1. `0x28B3`/`0x34D7` 返回目标的 roleID/name/level/战力/最多 8 条精灵记录/空交换行；
     `0x34D9` 应答号 `0x34DA` 且 payload 为空；观察者查看自己返回自身精灵；不存在的
     目标返回空串、0 级、0 战力、0 条记录且帧完整；
  2. `0x28CA` 返回 `0x28CB`，含 `sex=1`、目标名称/等级/战力/精灵，装备/阵型/伙伴/
     训练师五标量/晶体/在线属性全 0，帧完整消费；不存在的目标同样返回空骨架。
- `tools/persistence_check.py`：`SCHEMA_VERSION=51` 不变；phase 65 三条（SIGKILL
  后离线读取、详情区块、空目标），完整运行 **248 PASS**。
- 同库验证：`vertical_slice` 对同一 DB 先跑 `vs1`，重启服务后再跑 `vs2`，
  **395 PASS ×2 / 0 FAIL**（原 `HANDOFF.md` 同库要求恢复；另两个 fresh DB 单跑也全绿）。
- `python3 tools/stub_report.py --no-log`：implemented 229 / stubs 1027（本轮 +4）。

---

## 6. 代码位置

- `include/pkq/world.hpp`：四个命令常量、`On*`、`ResolveViewRole`、
  `WriteTeamCompare`、`WriteRoleCompareDetail`。
- `src/world.cpp`：`HandleCommand` 四个 `case`、查看他人实现、`PvpListBody`
  在线优先排序、`OnGerViewOther`/`OnGerViewOtherDtl`/`OnTeamViewOther`/
  `OnTeamViewOtherDtl`。
- `tools/vertical_slice.py`：常量与末尾 2 条查看他人断言。
- `tools/persistence_check.py`：phase 65 三条断言与 `read_ger_record` 导入。

---

## 7. 遗留 / 待办

- **B7**：arm64 原 UI 验收——从客户端真实入口（3v3 队友/排行、王者争霸分组、
  竞技场排行/好友等）打开角色对比面板，确认 `TK_SceneTeamCompare` 与
  `PM_LayerRoleCompare` 渲染名称/等级/战力/8 槽精灵、未建模训练师区块空态不崩、
  点返回不 SIGSEGV，并保留截图/日志。
- `0x28CA` 的训练师装备、阵型、伙伴、晶体、在线属性区块目前维持零行；若后续实现
  对应系统，再扩展 `WriteRoleCompareDetail` 并补断言。
- B8 剩余协议桩（1027 stubs）只登记、继续按 `stub_report` 高调用者选择下一片，不批量实现。
