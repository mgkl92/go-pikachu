# M19 转生（rebirth）：`0x27B7` 条件 / `0x27B5` 确认 / 道馆 11–16

> 状态：**批 1 已落地（2026-11-12）；A16 真机入口/UI 已验（2026-12-18）**。
> 角色转生（训练师 RANK）的查询、确认、落库、重启后仍在全部实现；道馆 11–16 的
> 开启条件从「链式解锁」改成「链式 + 已转生」。A16 从训练师页真实按钮点通
> `0x27B7→0x27B8` 与 `0x27B5→0x27B6`，道馆 11「烟墨道馆」显示「挑战」且重启保持
> （§3.3、`artifacts/a16_*.png`）。顺手修掉一个把**转生等级**当成**竞技场排名**
> 写进角色快照的真 bug（§2.0）。
>
> 这一节也是「别再猜」的例子：本条命令的布局全部来自 `reverse/code/readable/`，
> 只有真机读数用来回归。入口/可达性见 `NEXT_STEP.md`「2026-11-12 转生」；
> 路线图 `PLAN_B.md` 批 1；客户端表在 `reverse/work/decoded_xb/`。

---

## 1. 命令与帧（反编译为准）

### 1.1 `cs_role_can_transmigration` 0x27B7 → `sc_role_can_transmigration` 0x27B8

- 请求体：**空**（`TK_RoleData::cs_role_can_transmigration @0x1f3b070`）；
- 应答：**7 × u32**，`TK_RoleData::sc_role_can_transmigration @0x1f3b130` 按顺序写进
  `TK_RoleData` 的 7 个槽位（getter/setter 反推）：

| # | 偏移 | getter | 语义 |
|---|---|---|---|
| 1 | `+0x1a8` | `getCanRoleRank` | 1 = 「转生」按钮可点（成功转生后客户端把它写成 2） |
| 2 | `+0x1ac` | `getBattleNormal` | 已通关的普通页副本数 |
| 3 | `+0x1b0` | `getBattleHard` | 已通关的困难页副本数 |
| 4 | `+0x1b4` | `getRoleRankNeedLevel` | 当前档位的等级要求 |
| 5 | `+0x1b8` | `getRoleRankNeedGer` | 需要的 mega 精灵数 |
| 6 | `+0x1bc` | `getRoleRankNeedNormal` | 需要的普通副本数 |
| 7 | `+0x1c0` | `getRoleRankNeedHard` | 需要的困难副本数 |

`PM_LayerMainTrainerRank::onResetWnd @0x17d8ae4` 把它们画成三行 `(have/need)`：

```
(battleNormal/needNormal)   ← 普通副本
(level % 300 / needLevel)   ← 等级（显示用 level%300，判定用 level 原值）
(megaGerNum / needGer)      ← mega 精灵数（TK_GerManager::getMegaGerNum，客户端自己数）
```

每行按 `have < need` 显示叉或勾；最后把 `canRank` 抄进自己 `+0x208`，
**`onRankClicked @0x17d8884` 只有在 `+0x208 == 1` 时才发包**。

### 1.2 `cs_role_do_transmigration` 0x27B5 → `sc_role_do_transmigration` 0x27B6

- 请求体：**空**（`@0x1f3aec0`）；
- 应答：**一个 u32**，`sc_role_do_transmigration @0x1f3af80`：

```c
ReadUINT32(&status);
if (status == 1) {
  TK_RoleData+0x1a4 = 1;            // getRoleRank() = 1，转生等级
  TK_RoleData+0x1a8 = 2;            // canRank = 2（"已经转生过"）
  showMessage(...);                 // 成功提示
  if (getRoleRank() == 1) PM_AbsolvedInterface::cs_battle_progress();   // 重拉章节链
} else showMessage(...);
```

注意：客户端**只认 1**，而且**不会自己更新等级/属性**——它只是把 rank 置 1 并重拉
`cs_battle_progress`。所以服务端必须在应答之外把真正变了的数字落库，并让下一次快照带上。

---

## 2. 服务端模型

### 2.0 先修的真 bug：快照第 55 个字段是**转生等级**，不是竞技场排名

`PROTOCOL_REAL.md`「追加四」把 `sc_role_info` 的第 55 个字段记成
`setRoleRank (+0xa0) 当前排名`，我们一直往里写 `role.pvp_rank`。实测（frida 读
`TK_RoleData::getInstance()+0x1a4`）：

```
{role_rank: 1996, can_rank: 0, battle_normal: 0, ...}
```

1996 就是角色的 `pvp_rank`——也就是说客户端以为这个角色已经转生过 ~2000 次。
后果有两个：

1. `PM_LayerFormationMain::init @0x1636a10` 只在 `getRoleRank() == 0` 时才
   `cs_role_can_transmigration`，rank 非 0 → **转生面板的条件永远不请求、永远是 0**；
2. 训练师 RANK 面板的等级行按 `level % 300` 显示，rank 语义被污染后这条线没有意义。

`setRoleRank/setRoleRank` 的真实偏移是 `+0x1a4`（`getRoleRank`/`setRoleRank` 两个
getter/setter 都落在那里），而竞技场面板的「当前排名」读的是 `0x2A32` 帧头
（`TK_DataPVPManager+0x18`），**根本不走快照**。所以：

- 快照第 55 字段 ← 新增的 `role.role_rank`（schema **v26**）；
- `role.pvp_rank` 只留在 `0x2A32` 里；
- `persistence_check` 阶段 15 改成断言"改库里的 pvp_rank 只影响 0x2A32，不再漏进第 55 槽"。

### 2.1 条件

官方要求表不在任何 decoded 文件里（`xml/role_level_limit` 只有功能解锁等级），
所以这一层是**我们自己定的、写明的模型**（`include/pkq/world.hpp`）：

| 常量 | 值 | 依据 |
|---|---|---|
| `kRoleRankNeedLevel` | `kRoleBaseMaxLevel` = 300 | 第一世等级上限（B5：客户端 `xml/role_level_exp` 600 级、`PM_LayerFormationTrainerEquip` 在 level>=301 隐藏转生入口、`PM_LayerMainTrainerRank` 用 `level % 300` 显示，300 即第一世"练满"）|
| `kRoleRankNeedNormal` | 1 | 至少清一个普通页副本（演示与真机都可达成） |
| `kRoleRankNeedGer` | 0 | mega 精灵还没建模；客户端判 `0 < megaGerNum`，因此 0 恒显示勾 |
| `kRoleRankNeedHard` | 0 | 没有困难页门槛 |

`catalog_->dungeons()` 按 `StageProto.page` 分页统计已通关数：
`ClearedDungeonsOnPage(catalog, role, 1|2)`（`world.cpp`）。

### 2.2 确认

`World::OnRoleDoTransmigration`：同样三条条件 + `role_rank == 0` 才通过；
通过则执行 B5 真实规则：`role_rank += 1`、`level = 1`、`exp = 0`、`SaveRole`
（先落库再回包）、回 `u32 1`；否则回 `u32 2`（客户端只弹提示）。

> **B5 起不再是只涨 `role_rank`**：转生后等级归 1、经验清零、等级上限 +300
> （rank 0 上限 300，rank 1 上限 600，600 是客户端 `xml/role_level_exp` 表的硬顶）。
> 等级上限由 `Role::LevelCap()` / `RoleLevelCapForRank(role_rank)` 计算：基础
> `kRoleBaseMaxLevel = 300` + 每次转生 `kRoleRankLevelBonus = 300`，夹到
> `kRoleLevelTableMax = 600`；`Role::AddExp` 用该上限封顶（精灵 `AddGerExp` 仍用
> `kMaxLevel = 50`，互不影响）。`cs_version`（0x300D→0x300E）的 `u16 等级上限`
> 在登录前报 300、已登录则按当前角色 `LevelCap()` 报 600（rank 1）。

### 2.2.1 客户端即时同步（0x277B / 0x277C + cs_version）

服务端转生成功时在 `0x27B6` 回包之前 pre-push 两帧，客户端 `TK_RoleData` 的
`onServerMsgRecv` 立即更新缓存，不必等重登：

- `0x277C sc_role_update_exp @0x1f31c98`：`{u64 exp}` → `setEXP` (+0x70)，转生后发 0。
- `0x277B sc_role_update_level @0x1f3423c`：`{u16 level}` → `setLevel` (+0x68)，
  转生后发 1；顺手触发升级/功能刷新通知。
- `0x27B6 sc_role_do_transmigration` 的 status=1 分支还会把 `RoleRank`
  (+0x1a4) 设为 1、`canRank` (+0x1a8) 设为 2，并让 `PM_LayerMainTrainerRank`
  按 `getRoleRank()!=0` 调 `goFunction(0x12d)` 回到主城。
- 客户端里三个 300/600 阈值证据：`PM_LayerFormationTrainerEquip::onResetWnd`
  只在 `level < 301` 显示转生入口；`PM_LayerMainTrainerRank::onResetWnd` 等级行按
  `level % 300` 画（300 显示 `300/300`）；`TK_LayerRoleDetail::onResetWnd` /
  `PM_NodeGerRankUpNewPanel` 在 `level < 601` 分支显示经验（表到 600 级）。
- 同步到的原 UI：主城 HUD `等级 1 / 0%`、`PM_LayerRoleInfoHeader` 个人信息
  `等级:1 / 经验:0/10`、`PM_LayerFormationMain` 队伍槽位回到 20/40/60 级锁定态、
  道馆第 11「烟墨道馆」可挑战（转生门槛 `role_rank > 0`）。

### 2.3 道馆 11–16

`xml/dojangchapter` 的 16 行里，11–16 的 `lockdesc` 是
**「通关转生后普通副本第N章解锁」**（1–10 只是「通关普通副本第N章」）。
表里没有可编程的门槛列，客户端也只是把服务端给的 `state` 画出来
（`PM_DojangManager::getChapterState` 就是读服务端下发的 map），所以这道门槛
**完全在服务端**：

```
chapter.id >= 11  →  还需要 role.role_rank > 0      （kDojangFirstTransmigrationChapter）
其它不变：unlockchapterid=1006 → 链式解锁（前一个 passed）
```

我们只有一套章节（没有"转生后"的第二套），所以用"已转生"代表"进入第二段剧情"，
这一条写在 `M19`（本文）与 `DojangChapterState` 的注释里。

---

## 3. 验收

### 3.1 协议级（`vertical_slice`，B5 后共 5 条相关）

```
[PASS] cs_version reports the 300 rank-0 role level cap — result=1 maxLevel=300
[PASS] cs_role_can_transmigration answers the seven condition slots
       — can=0 normal=0 hard=0 need=(300,0,1,0)
[PASS] cs_role_do_transmigration refuses a role below the level cap — status=2
[PASS] a refused 转生 leaves level 1/rank 0 and the dojang chain gated
       — level=1 exp=0 rank=0 chapter11=(11, 1)
[PASS] cs_version after login still reports the 300 rank-0 cap — result=1 maxLevel=300
```

（B5 改动：`cs_version` 断言补 `maxLevel==300`；`needLevel` 由 50 改 300；
拒绝后断言 level/exp/rank 与道馆门槛；新增登录后 `cs_version` 仍报 300。
`vertical_slice` 总断言 **303 → 304**。）

### 3.2 落库/重启（`persistence_check` 阶段 34 + 阶段 52，共 8 条）

```
[PASS] a level-300 role with one clear may transmigrate — slots=[1, 10, 0, 300, 0, 1, 0]
       rank=0 level=300 chapter11=(11, 1)
[PASS] cs_role_do_transmigration raises the rank and opens 道馆 11
       — status=1 rank=1 chapter11=(11, 2) canAgain=0
[PASS] 转生 resets level to 1 and exp to 0 and pushes 0x277B/0x277C live
       — level=1 exp=0 push_level=1 push_exp=0
[PASS] cs_version reports the +300 level cap after 转生 (300 -> 600)
       — result=1 maxLevel=600
[PASS] the 转生 reset/cap survives a restart and keeps 道馆 11 open
       — db=(1, 1, 0) wire=(1,1,0) cap=600 chapter11=(11, 2)
[PASS] a rank-0 role levels to 300 through a real sweep and stops there
       — status=1/1 level=300/300 exp=11/23
[PASS] after 转生 the role levels past 300 to 600 and stops at the table ceiling
       — status=1/1 level=600/600 exp=11/23
[PASS] the level-600 cap state survives a SIGKILL with cs_version 600
       — db=(1, 600, 23) wire=(1,600,23) cap=600
```

（阶段 34 先 stop/改库/start 把等级写到 300、exp=123、往 `dungeon_clear` 播一个副本、
把 `dojang_clear` 播到第 10 章；阶段 52 用真实 `0x27E6` 扫荡经验验证 rank0 300 封顶、
转生后 599→600 以及 600 表顶，并在 SIGKILL 后复查 DB/wire/`cs_version`。）

### 3.3 真机（2026-11-12 15:2x–15:4x，`data/pkq.db` 播等级 50 + 一个副本 + 道馆 1–10 已通关）

读数方式：frida 读 `TK_RoleData+0x1a4..+0x1c0`（GL 线程，见 `CLIENT_HARNESS.md` §11.1）
和 `PM_DojangManager+0x80` 的 `std::map<int,int>`（章节 → state）。

| 时刻 | 客户端 | 服务端 |
|---|---|---|
| 修 bug 后首次登录 | `role_rank = 0`（修前是 **1996** = pvp_rank） | — |
| 队伍页 init（rank==0 才会问） | 收到 7 个槽位：`can=1 / normal=27 / hard=0 / need=(50,0,1,0)` | `role can_transmigration role=1 rank=0 level=50/50 normal=27/1 hard=0 can=1` |
| 调 `cs_role_do_transmigration()`（按钮打的就是它） | `role_rank` 0→**1**、`can_rank` 0→**2** | `role do_transmigration role=1 rank 0 -> 1` |
| 再拉一次 `0x27F5` | 道馆 state：1–10 = **3**（已通关）、**11 = 2（可挑战）**、12–16 = 1 | — |

（第 11 章在转生前是 1；`persistence_check` 阶段 34 对同一对状态做了 A/B 断言，
所以这里只做"转生后 = 2"的确认。）

**A16（2026-12-18）真机补验原按钮/原面板**：
- 入口：主城底栏 `队伍(94,2119)` → `PM_LayerFormationMain` → 点左上训练师头像
  `PM_NodeFormationRoleIcon(81,272)`（`onIconClick` 选 index 0，`this+0x1d8=1`）→
  `PM_LayerFormationTrainerEquip` → 点 `转生` 图标 `(287,1167)`。
- `0x27B7→0x27B8`：`PM_LayerFormationTrainerEquip::onRevive` 发
  `cs_role_can_transmigration`，日志 `cmd=0x27b7 in=0B -> out=28B`；`onServerMsgRecv`
  收 `0x27b8` 建 `PM_LayerMainTrainerRank`「训练师转生」面板，三行条件全部打勾：
  `角色等级达到50级 (50/50)`、`拥有0个3转精灵 (0/0)`、`通关普通副本第100章 (27/1)`，
  底部黄色「转生」按钮可点（`+0x208 = canRank = 1`）。
- `0x27B5→0x27B6`：点面板「转生」(540,1737) → 日志
  `[world] role do_transmigration role=1 rank 0 -> 1`、
  `cmd=0x27b5 in=0B -> out=4B`、`0x27d9 cs_battle_progress -> out=124B`
  （后者只在 `sc_role_do_transmigration` 读到 status=1 后，把 `+0x1a4=1/+0x1a8=2`
  并走 `getRoleRank()==1` 分支时才发）；客户端回主城，DB `role.role_rank=1`。
- 道馆 11：主城 `试炼(798,2119)` → 试炼窟 `道馆` 卡 `(540,750)` →
  `PM_LayerDojangMain`（`0x27f5 -> 0x27f6 out=46B`）。上滑后：第 9 湛蓝/第 10 满金
  显示「扫荡」，第 11 **烟墨道馆**显示蓝色「挑战」，第 12 绿岭及之后显示锁与
  `通关转生后普通副本第30章解锁`（`artifacts/a16_dojang_ch11.png`）。
- 重启保持：重启 12381 服务 + 冷启动客户端（`M5 PASS (error get=0)`）后，
  `data/pkq.db role_rank=1`，`frida` 读客户端 `TK_RoleData+0x1a4 = 1`；再次进道馆
  `0x27f5 -> out=46B`，烟墨道馆仍是「挑战」、绿岭仍锁（`artifacts/a16_dojang_ch11_after_restart.png`）。
  此时 `PM_LayerFormationMain::init` 因 rank!=0 不再自动发 `0x27b7`（重启后日志无 0x27b7）。
- 证据：`artifacts/a16_trainer_equip.png`、`a16_trainer_rank_panel.png`、
  `a16_dojang_ch11.png`、`a16_dojang_ch11_after_restart.png`。

**B5（2026-12-19）真机复验转生真实规则 + 原 UI 同步**：
- 播种：备份 `data/pkq.db` → `/tmp/pkq_b5_before.db` 后把 role 1 改为
  `level=300, exp=123, role_rank=0`（`dojang_clear` 1–10、`dungeon_clear` 30001 3★ 已具备），
  重启 12381 新服务端；冷启动 `M5 PASS (error get=0)`，主城顶栏显示 `等级 300 / 99%`
  （`artifacts/b5_role_panel_before_20261219.png`）。
- 原入口：主城 `队伍(94,2119)` → 训练师头像 `(81,272)` → `转生(287,1167)` →
  `PM_LayerMainTrainerRank` 面板显示 `角色等级达到300级 (300/300)`、
  `拥有0个3转精灵 (0/0)`、`通关普通副本第100章 (27/1)` 三行全勾
  （`artifacts/b5_trainer_rank_before_20261219.png`）；点 `转生(540,1737)` →
  `[world] role do_transmigration role=1 rank 0 -> 1 level 300 -> 1 cap=600`，
  日志 `cmd=0x27b5 in=0B -> out=4B`，随后 `pre-push cmd=0x277c out=8B`、
  `pre-push cmd=0x277b out=2B`。
- 客户端即时同步（无需重登）：回主城后顶栏立即变 `等级 1 / 0%`
  （`artifacts/b5_after_transmigration_20261219.png`）；`个人信息 (100,300)` 显示
  `等级:1 / 经验:0/10`（`artifacts/b5_role_info_after_20261219.png`）；`队伍`
  精灵成长面板的 20/40/60 级队伍槽回到「XX级开启」锁定态
  （`artifacts/b5_growth_panel_after_20261219.png`）。
- 道馆：`试炼(798,2119) → 道馆(540,750)` 上滑，第 11 烟墨道馆仍显示「挑战」，
  第 12 绿岭显示「通关转生后普通副本第30章解锁」
  （`artifacts/b5_dojang_ch11_20261219.png`）。
- 重启：服务端重启 + 客户端冷启动后仍为 rank1/level1/exp0，`cs_version maxLevel=600`，
  主城顶栏仍 `等级 1 / 0%`（`artifacts/b5_role_panel_after_restart_20261219.png`），无 SIGSEGV；坐标已补 `tools/coords.json`（`main_city.team/proving`、
  `formation_main`、`trainer_equip_panel`、`trainer_rank_panel`、`proving_panel`、
  `dojang_panel`、`flow_b5_transmigration`、`flow_b5_dojang`）。

---

## 4. 复现

```bash
# 协议级
cd ~/pi-cwd/20261023/pkq/server
rm -f /tmp/vs.db && ./build/pkq-server --port 12384 --http-ports 12480 \
  --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
python3 tools/vertical_slice.py 12384 m19     # 304 条（B5）
pkill -f "port 12384"
rm -f /tmp/pkq-check.db && python3 tools/persistence_check.py --port 12387 \
  --db /tmp/pkq-check.db                      # 207 条（B5）

# 真机：把角色推到条件满足（第一世上限 300 + 一个副本 + 道馆链到第 10 章），再冷启动
sqlite3 data/pkq.db "
  update role set level = 300, exp = 123, role_rank = 0 where id = 1;
  insert or replace into dungeon_clear(role_id,dungeon_id,stars,best_rounds)
    values(1, 30001, 3, 1);
  insert or replace into dojang_clear(role_id, chapter_id)
    select 1, value from (with recursive n(value) as
      (select 1 union all select value+1 from n where value < 10) select value from n);"
bash tools/m5_launch.sh        # 约 3 分钟

# 读客户端真值（Ghidra vaddr - 0x100000 才是 frida 偏移）
#   TK_RoleData::getInstance 0x1f38014
#   +0x1a4 roleRank / +0x1a8 canRank / +0x1ac battleNormal / +0x1b0 battleHard
#   +0x1b4 needLevel / +0x1b8 needGer / +0x1bc needNormal / +0x1c0 needHard
```

面板路径：`队伍 (94,2119)` → 训练师页 → 「转生」按钮 → `PM_LayerMainTrainerRank`
（条件面板，`create` 由 `PM_LayerFormationTrainerEquip::onServerMsgRecv` 在收到
`0x27b8` 时调用）→ 面板里的「转生」→ `0x27b5`。

---

## 5. 缺口（下一刀）

1. **第二世之后 / 章节链残留**：B5 已落地"等级归 1 + 经验清零 + 上限 +300
   （300→600）+ `0x277C/0x277B` 即时推送 + 动态 `cs_version maxLevel`"，但当前
   `canRank` 仍只允许 `role_rank == 0 → 1`（第二转生未开放）；客户端经验表到
   600 级硬顶，`role_level_exp` 也没有 600 之后的行；"第二段章节链"没有独立章节表，
   仍用 `role_rank > 0` 作为道馆 11–16 的门槛占位。
2. **`getMegaGerNum`**（mega 精灵）没建模，所以 `needGer` 恒 0；等 mega 系统落地后
   把 `kRoleRankNeedGer` 调成真实值，服务端的 `canRank` 也要跟着数。
3. **困难页章节**：`battleHard` 要真实数据就得让困难页（`chapterlist2`）的副本可挑战。
   现在是能统计、但演示里为 0。
4. **训练师页的「复活」按钮**（`PM_LayerFormationTrainerEquip::onRevive`）也是同一条
   `0x27B7`——转生面板的两个入口共用一套条件，不用再单独实现。
5. **训练师页的入口还没钉死**：`PM_LayerFormationMain::onTrainerEquipClick` 用
   `resetMenuSelect(*(this+0x290), 1)`，也就是第一排 tab（label `属性/专精/天赋/皮肤`）
   的第 1 个；但真机点 `(111,1300)` 出来的是 `PM_LayerFormationGerEquip`（6 个
   `PM_NodeFormationEquip` 槽），而且 `PM_LayerMainTrainerRank` 没有出现在场景树里。
   下一刀先用 `tools/frida_ui_text.py --nodes` 把两排 tab 的 hit 区域和
   `resetMenuSelect` 索引对齐，再补一次"点按钮"的真机截图。
