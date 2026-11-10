# M14 —— 世界BOSS 勇气鼓舞（`cs_nanm_buff` 0x3075）

> 入口是 `HANDOFF.md`。世界BOSS 面板本身的规格在 `HANDOFF_M6.md` 与
> `HANDOFF_NEXT.md` §5.1；本文件只写**勇气鼓舞**这一块，状态写回
> `HANDOFF_NEXT.md` §1/§5/§8。

## 1. 目标与判据

面板左下那张卡写着「全体加攻 +0% / 未鼓舞」，点它弹「勇气鼓舞」对话框，里面
三张卡各买一档。判据：**买完面板变成「已鼓舞 / 全体加攻+X%」，挑战伤害真的涨，
重启后还在，赛季翻篇清掉。**

| 切片 | 内容 | 判据 | 状态 |
|---|---|---|---|
| 14.1 | `cs_nanm_buff` 0x3075 → 0x3076 + `sc_nanm_buff_sync` 0x3088 + `role.nanm_buff_percent`（schema v19）| 买卡扣钱、`徽章` 到账、面板 `全体加攻+X%` + `已鼓舞`、伤害按百分比放大、重启/翻篇行为正确 | **已落地并真机验** |

## 2. 客户端证据（`libgame_fix28.so`）

### 2.1 三个命令/帧

| 命令 | 方向 | 布局 | 证据 |
|---|---|---|---|
| `cs_nanm_buff` | C→S | 0x3075，`{u8 tier}`（1/2/3）| `TK_EventManager::cs_nanm_buff @0x1c69a3c`：`WriteBegin` → `WriteUINT8(0)` → `WriteUINT16(0x3075)` → `WriteUINT8(tier)` → `WriteEnd`，登记期望 0x3076。三个按钮 `TK_NodeNanMan::onBufferOne/Two/ThreeClick @0x1de36f8/0x1de37e4/0x1de38d0` 分别写 1/2/3（并把 tier 记到节点 +0x35c）|
| `sc_nanm_buff` | S→C | 0x3076，`{u8 tier, u8 status}` | `TK_NodeNanMan::sc_nanm_buff @0x1de6358`：读两个 u8（第 1 个是 tier，第 2 个是 status）→ `TK_Message::removeALLMessage()` → 按 status 分支 |
| `sc_nanm_buff_sync` | S→C | 0x3088，`{u16 percent}` | `TK_EventManager::sc_nanm_buff_sync @0x1c6a3e8`：`ReadUINT16` → `data+0x4c`；`TK_NodeNanMan::sc_nanm_buff_sync @0x1de6a0c` 用格式串 `"+%d%%"`（@0x23da0a8）重画 label 并播动画 |

**status 语义（关键）**：`1 = 成功`。`TK_EventManager::sc_nanm_buff @0x1c69b0c`
只有在**第二个字节 == 1** 时才把 `data+0x4a` 置 1（面板据此把 `未鼓舞` 换成
`已鼓舞`）；`TK_NodeNanMan::sc_nanm_buff` 的 status==1 分支（0x1de66d4）还会
把挂起的对话框节点 `+0x2f8` 清掉——即**对话框由应答自己关掉**。2/3 是两个
「不能鼓舞」文案。0 走默认分支：面板只重画、不置位，于是出现「+1% 但仍写未鼓舞、
对话框也不关」的假成功（本轮踩过一次，别再试）。

### 2.2 `sc_nanm_open`（0x3072）里的两个槽

```
u8  +0x32 (phase)   u32 +0x34 (boss ger)   u64 +0x40 (max hp)   u16 +0x48 (level)
u8  +0x4a  <- 已鼓舞标志（1 = 已鼓舞，0 = 未鼓舞）
u16 +0x4c  <- 全体加攻百分比
u8  +0x4e   u32 +0x6c (倒计时)   u8 +0x70 (sub state)
```

两个槽都必须由服务端回填：`+0x4c` 给百分比，`+0x4a` 给「已鼓舞」标志。只发
百分比会让冷启动后的面板显示「+5% / 未鼓舞」。

### 2.3 三张卡的数值（真机 label dump）

`tools/frida_ui_text.py --depth 14` 读出来的 CCB 文本（数值只存在于 CCB 资源里，
`.so` 里没有，也没有对应 xml 表）：

| 卡 | 效果 | 价格 | 奖励 |
|---|---|---|---|
| 1 | 全体攻击 **+1%** | 金币 **3000** | 徽章 100 |
| 2 | 全体攻击 **+5%** | 钻石 **98** | 徽章 1000 |
| 3 | 全体攻击 **+30%** | 钻石 **980** | 徽章 10000 |

对话框标题下的说明是「主人，每次活动可以进行一次“勇气鼓舞”哟。」，所以服务端
只允许**向上买**（新档百分比 ≤ 当前 → status 2，不扣钱）；面板只有一个数字。

## 3. 服务端模型

- 表：`role.nanm_buff_percent`（schema **v19**，`INTEGER NOT NULL DEFAULT 0`）。
  它是**赛季内**的加成，`World::RollNanmSeasonIfDue` 翻篇时调
  `Repository::ResetNanmBuffs()`（一条 `UPDATE role SET nanm_buff_percent = 0`）
  并清掉内存里已加载角色的副本。
- `World::OnNanmBuff`（`src/world.cpp`）：
  1. 读 `{u8 tier}`；越界 → status 3；
  2. `spec.percent <= role->nanm_buff_percent` → status 2（不扣钱）；
  3. 货币不够（`kCurrencyGold` 看 `role.gold`，`kCurrencyDiamond` 看
     `role.diamond`）→ status 3（不扣钱）；
  4. 扣钱、`role.badge += spec.badge`、写百分比、`SaveRole`；
  5. 回 `{u8 tier, u8 1}`，紧跟一帧 `0x3088 {u16 percent}`，再 `PushCurrency`
     （0x277D 带新徽章、0x277F 带新钻石、0x27C3 带奖章）。
- `World::OnNanmFight`：`total = total * (100 + role->nanm_buff_percent) / 100`
  （在 `min(total, pool)` 封顶之前），所以结算页 `造成伤害`、榜单和金币一起涨。
- `World::OnNanmOpen`：`+0x4a = percent != 0`、`+0x4c = percent`。
- 数值表：`kNanmBuffTiers`（`world.hpp`），每行 `{percent, currency, price, badge}`，
  与 §2.3 三张卡一一对应。

**顺带修的坑**：`RollNanmSeasonIfDue` 以前只在启动路径（`LoadNanmState`）把新
`end_time` 写回 `world_boss_season`，tick（1 Hz）翻篇时不写 → 库里留着已过期的
`end_time`，**下一次启动会再翻一次**，把刚开的新赛季榜单和刚买的鼓舞一起清掉
（本轮真机就撞上了：14:20 tick 翻篇 → 重启后 `nanm_buff_percent` 又变 0）。
现在 `RollNanmSeasonIfDue` 自己调 `SaveNanmSeason()`，`persistence_check` 阶段 20
最后一条把它钉住（把 `end_time` 改成 now+2，等 5 秒，库里必须是 now+3600）。

## 4. 验收

| 位置 | 断言 |
|---|---|
| `tools/vertical_slice.py` 步骤 19b（4 条）| tier 1：status 1、金币 -3000、徽章 +100、`0x3088` = 1、`sc_nanm_open` 的 `+0x4c` 0→1 且 `+0x4a` 0→1；再买 tier 1：status 2 且三个货币都不动；tier 2：status 1、钻石 -98、徽章 +1000、`+0x4c` = 5；tier 3（钱不够）：status 3 且不扣钱 |
| `tools/persistence_check.py` 阶段 20（3 条）| 世界BOSS 战斗种子是 `(role_id << 32) ^ (++nanm_fights_)`，进程重启后 `nanm_fights_` 从 0 开始 → **同种子**可比：0% 与 30% 各打一场，伤害必须恰好 `×1.30`（484 → 629）；`cs_nanm_buff` 买 tier 2 后 SIGKILL，`+0x4c` 与库里的 `nanm_buff_percent` 都是 5、钻石 -98、徽章 +1000；赛季翻篇后两者都回 0 |
| **真机**（2026-11-10，12381，schema v19）| 试炼窟 → 世界BOSS → 点左下 `未鼓舞` 卡（`(110,1570)`）→ 对话框三张卡（`(228,1388)/(540,1388)/(852,1388)`，注意中间那张被「光珠助手」浮标盖住一半，要点偏左的 `(430,1250)`）→ 点第 1 张：服务端 `nanm buff role=1 tier=1 percent=1 price=3000 currency=2 badge=+100 gold=9298 diamond=9480 badge_total=820`，面板 `全体加攻 +1%`；再点第 2 张：`tier=2 percent=5 price=98 currency=1 badge=+1000 gold=9298 diamond=9382 badge_total=1820`，**对话框自己关掉**、卡片变 `已鼓舞 / 全体加攻 +5%`；点 `挑战`（`(540,1760)`）→ 结算 `造成伤害 1.09千`（= 1042 × 105/100）、金币 `109`（= 伤害/10）；冷启动后再进面板仍是 `已鼓舞 / +5%`，库 `role.gold 9407 / diamond 9382 / badge 1820 / nanm_buff_percent 5`、`world_boss (1,vsh11106,1094,0)` |
| **真机（赛季生命周期）** | 赛季在 tick 里翻篇（日志 `world-boss season settlement mailed 1 of 1 participants` + `board reset`）→ 未领的宝箱变成邮件（`mail=10`，`金币*5000`，正文「世界首领赛季结束：第 1 名，累计伤害 1094…」）→ 领取后顶栏金币 `7.19千 → 14.40千`（库 9407 → 14407）；同一时刻鼓舞被清掉：冷启动进面板是 `未鼓舞 / 全体加攻 +0%`、新赛季 `0/20.34千`、`距离战斗阶段还剩 00:52:20`，库 `nanm_buff_percent=0`、`world_boss` 空、`world_boss_season.end_time` 是**未来**时间（tick 翻篇已写回）|

## 5. 缺口

1. **`onAddBuffClick` 的对话框只在本轮验过打开路径**（点左下卡片）；`onYuanJunAddBuffClick`
   （援军加 buff）没碰，面板上那个节点是否可点未确认。
2. **面板说明写「每次活动可以进行一次」**，服务端按「只能向上买」实现（1% → 5% →
   30%）；如果原版语义是「一次买完就不能再买」，把 `OnNanmBuff` 的 `percent <=`
   判断换成「已买过就拒绝」即可，只差一行。
3. **百分比只影响伤害**：说明里还写了「所有参与本活动的玩家都能获得鼓舞加成」，
   单机服里「全体」就是自己；如果以后做多角色同榜，需要改成赛季级共享百分比。
4. **`徽章` 奖励没有走邮件**：直接进 `role.badge` + `0x277D` 推送（`20006` 已经是
   货币，见 `M10_MAIL.md` §7）。
