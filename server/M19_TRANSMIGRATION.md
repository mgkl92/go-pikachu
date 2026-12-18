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
| `kRoleRankNeedLevel` | `kMaxLevel` = 50 | `cs_version` 报的等级上限，也就是"练满" |
| `kRoleRankNeedNormal` | 1 | 至少清一个普通页副本（演示与真机都可达成） |
| `kRoleRankNeedGer` | 0 | mega 精灵还没建模；客户端判 `0 < megaGerNum`，因此 0 恒显示勾 |
| `kRoleRankNeedHard` | 0 | 没有困难页门槛 |

`catalog_->dungeons()` 按 `StageProto.page` 分页统计已通关数：
`ClearedDungeonsOnPage(catalog, role, 1|2)`（`world.cpp`）。

### 2.2 确认

`World::OnRoleDoTransmigration`：同样三条条件 + `role_rank == 0` 才通过；
通过则 `role_rank += 1`、`SaveRole`、回 `u32 1`；否则回 `u32 2`（客户端只弹提示）。

> 这一刀**不重置等级、不改等级上限**。真实游戏里转生会把等级打回 1 并加高上限，
> 但"等级上限"在我们这儿由 `cs_version` 的 `u32 maxLevel` 决定，要动就得同时改
> `kMaxLevel` 与角色经验的换算，属于单独一刀；见 §5。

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

### 3.1 协议级（`vertical_slice`，3 条）

```
[PASS] cs_role_can_transmigration answers the seven condition slots
       — can=0 normal=0 hard=0 need=(50,0,1,0)
[PASS] cs_role_do_transmigration refuses a role below the level cap — status=2
[PASS] a refused 转生 leaves the rank at 0 and the dojang chain gated
       — rank=0 chapter11=(11, 1)
```

### 3.2 落库/重启（`persistence_check` 阶段 34，3 条）

```
[PASS] a capped role with one clear may transmigrate — slots=[1, 10, 0, 50, 0, 1, 0]
       rank=0 chapter11=(11, 1)
[PASS] cs_role_do_transmigration raises the rank and opens 道馆 11
       — status=1 rank=1 chapter11=(11, 2) canAgain=0
[PASS] the 转生 rank survives a restart and keeps 道馆 11 open
       — db=1 wire=1 chapter11=(11, 2)
```

（阶段 34 先 stop/改库/start 把等级写到 50、往 `dungeon_clear` 播一个副本、把
`dojang_clear` 播到第 10 章——这样第 11 章"锁"的唯一原因就是没转生。）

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

---

## 4. 复现

```bash
# 协议级
cd ~/pi-cwd/20261023/pkq/server
rm -f /tmp/vs.db && ./build/pkq-server --port 12384 --http-ports 12480 \
  --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
python3 tools/vertical_slice.py 12384 m19     # 171 条
pkill -f "port 12384"
rm -f /tmp/pkq-check.db && python3 tools/persistence_check.py --db /tmp/pkq-check.db  # 141 条

# 真机：把角色推到条件满足（等级上限 + 一个副本 + 道馆链到第 10 章），再冷启动
sqlite3 data/pkq.db "
  update role set level = 50, role_rank = 0 where id = 1;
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

1. **转生的游戏性后果**：现在只涨 `role_rank`。真实规则大概率是"等级归 1 + 等级上限
   +300 + 拿到第二段章节链"。要接就得同时动 `cs_version` 的 `maxLevel`
   （客户端用它画等级上限）、`kMaxLevel`（`domain.cpp` 的角色/精灵升级封顶）和
   章节表，属于单独一刀。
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
