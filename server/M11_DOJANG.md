# M11 —— 道馆（`cs_battle_dojang_*`）

> 入口是 `HANDOFF.md`。本文件是道馆模块的规格与验收表；状态与证据以
> `HANDOFF.md`、`ARM64_CHECKLIST.md` 与本文为准。

## 1. 目标与判据

判据按 `HANDOFF.md` §1 的用户方向：**面板能开、卡片能点、流程能走、不崩**，
不追求数值完美。

| 切片 | 内容 | 判据 | 状态 |
|---|---|---|---|
| 11.1 | `cs_battle_dojang_info`（0x27F5）真实布局 + 章节状态 | 面板 `剩余扫荡次数:3`、已通关章的卡出现 `挑战`/`扫荡`、未解锁的卡显示自己的 `lockdesc` | **已落地并真机验** |
| 11.2 | `cs_battle_dojang_fight`（0x27F7）开战 + 结算 + 解锁下一章 | 点 `挑战` → 胜利页 + `获得奖励` 两个碎片 → `确定` 回面板该卡变 `扫荡`，重开面板下一章变 `挑战` | **已落地并真机验** |
| 11.3 | `cs_battle_dojang_harvest`（0x27F9）扫荡 | `剩余扫荡次数` 递减并落库，奖励进背包 | **已落地并真机验** |
| 11.4 | `cs_battle_dojang_buy`（0x27FB）买次数 | `+` 号买次数，钻石/金币扣款 | **已落地并真机验** |

## 2. 客户端证据（`libgame_fix28.so`，地址相对 `reverse/work/libgame_arm64.so`）

### 2.1 入口与打开顺序

```
试炼 (798,2119) → 试炼窟「道馆」卡 (540,750)
  PM_DojangInterface::onEntryClicked @0x1260e70
    1. functions.xml type 813 的 level 门槛（角色等级不足 → 只弹提示）
    2. createFunctionDialog()  → new PM_LayerDojangMain + init()
         init @0x1466144 只按 PM_DojangManager+0x58（template map，16 章）建卡片，
         此时章节状态表还是空的
    3. getInstance()->cs_battle_dojang_info()   ← 面板建完才发请求
```

面板**不是**建完就死：`PM_LayerDojangMain::onServerMsgRecv @0x1465cc0`
在收到 `0x27F6` 时调用自己的 `onResetWnd @0x1465ad4`，重新给每张卡
`PM_NodeDojangUnit::onResetWnd @0x1992584`。所以「`onResetWnd` 只跑一次、
信息必须同一帧到达」这个旧结论**是错的**（它只对 `0x27FA`/`0x27FC` 成立，
那两帧只刷 `剩余扫荡次数` 那一行）。

### 2.2 `sc_battle_dojang_info`（0x27F6）的线上布局

`PM_DojangManager::sc_battle_dojang_info @0x1262bc8`：

| 顺序 | 类型 | 落点 | 含义 |
|---|---|---|---|
| 1 | `u32` | `+0x1c` | 剩余扫荡次数（面板 `剩余扫荡次数:%d`，`snprintf` 在 0x1465b70）|
| 2 | `u32` | `+0x24` | 今日已买次数 |
| 3 | `u16 n` | 栈 | 章节状态条数 |
| 4 | `n×{u8 chapterId, u8 state}` | `std::map<int,int>`（`+0x78`）| `getChapterState` 查它 |
| 5 | `u32` | `+0x20` | 今日可买次数 |

**没有第五块**：旧文档写的「`u32 → +0x2c`，仅当 openLayer 非 0 时后面还有一块」
是把客户端自己的 `setOpenLayer(+0x2c)` 当成回包字段了 —— `0x1262d54` 读的是
**客户端成员**，非 0 时由 handler 自己 `PM_LayerDojangMain::create()` 并
`replaceMainSceneSubLayer`（另一条入口用的分支）。回包到 `u32 可买次数` 就结束，
`protocol.yaml` 的 `[U32,U32,U16,U8,U8,U32]` 也正好是这六个。

### 2.3 章节状态（`PM_NodeDojangUnit::onResetWnd @0x1992584`）

`getChapterState(chapterId)` 查不到会**插入 0**（`PM_DojangManager::getChapterState
@0x1262754`），而 `onResetWnd` 只对 1/2/3 分支，0 走 default：

| state | 显示 | 说明 |
|---|---|---|
| 1 | `m_pNodeLocked(+0x1e0)`；`m_pTTFLockDesc(+0x220)` 写成这行的 `lockdesc` | 未解锁 |
| 2 | `m_pNodeUnPassed(+0x1e8)` + `m_pNodeReward(+0x208)` + 精灵卡/馆长 spine | 可挑战 |
| 3 | `m_pNodePassed(+0x1f0)` + 同上 | 已通关 |
| 0 | 只有精灵卡 + spine | 任何按钮都不显示（旧 stub 的现场）|

成员名来自 `onAssignCCBMemberVariable @0x19917c4` 的 strcmp →
`str` 偏移表（`m_pNodeTrainer+0x1d0`、`m_pNodeGer+0x1d8`、`m_pNodeLocked+0x1e0`、
`m_pNodeUnPassed+0x1e8`、`m_pNodePassed+0x1f0`、`m_pNodeItem1/2+0x1f8/0x200`、
`m_pNodeReward+0x208`、`m_pGerCard+0x210`、`m_pSpriteBG+0x218`、
`m_pTTFLockDesc+0x220`、`m_pTTFName+0x228`、`cellsize+0x1c8`）。
点击回调是 CCB 的 control selector `onChallengeClick` / `onSweepClick`
（`onResolveCCBCCControlSelector @0x19921f0`）。

⇒ **只有 state 2/3 让卡片可点**；`挑战` → `cs_battle_dojang_fight`（章节 id），
`扫荡` → `cs_battle_dojang_harvest`（`剩余扫荡次数` 为 0 时只弹 `21200001` 文本，
不发包）。

### 2.4 请求体是 `u8`，不是 `int`

`protocol.yaml` 把这三个写成了 `['int']`，但客户端是：

| 命令 | 实际 payload | 证据 |
|---|---|---|
| `cs_battle_dojang_fight` 0x27F7 | `u8 chapterId` | `@0x1261508` 里 `WriteUINT8` ×2（cmd 后的字段）|
| `cs_battle_dojang_harvest` 0x27F9 | `u8 chapterId` | `@0x12615e8` 同样是 `WriteUINT8` |
| `cs_battle_dojang_buy` 0x27FB | `u32` | `@0x12617e8` 是 `WriteUINT32` |

真机日志确认过：点 `挑战` 收到 `cmd=0x27f7 in=1B`（1 字节），并**不是** 4 字节。

### 2.5 `sc_battle_dojang_fight`（0x27F8）实测布局

`PM_DojangManager::sc_battle_dojang_fight @0x126289c`，线上顺序：

| 顺序 | 类型 | 落点 |
|---|---|---|
| 1 | `u8` | status（**只有 1 继续**，其余直接 return，无文案）|
| 2 | `u8` | chapterId（回显 + 状态表的 key）|
| 3 | `u8` | state（这张卡的新状态：赢 = 3，输 = 2）|
| 4 | `u16` | 1 = 后面跟一个 `PM_RewardInfo`（5×u32 + 道具表 + 精灵表）|
| 5 | `u16` | 1 = 后面跟 `structDatas`（`sc_fight_request`：`u16 战数` + 战数×`p_fighter` + `u32 动作数` + `u8 胜负`）|
| 6 | `u16` | 0 = 没有第二场（非 0 走 `PM_LayerDoubleBattle`，2v2）|

`PM_RewardInfo::Read @0x11e9adc` **没有前导 u16**（直接 5×u32），所以第 4 项那个
`u16 1` 是独立的开关，别和 `p_reward` 的首字段混在一起。

**`p_fighter` 不能为空**：`TK_SceneGame::loadArmy @0x1e432c4` 会
`ldr x0,[scene,#0x4360]`（= `sc_fight*`）→ `ldr x21,[x0]` → `ldrh w19,[x21,#8]`，
`sc_fight+0` 就是战数数组；空列表时 `x21` 是 0，`loadArmy+468` SIGSEGV。
第一次真机点 `挑战` 就是这么崩的（`adbd` 回桌面，logcat:
`TK_SceneGame::loadArmy()+468` ← `init(sc_fight*,bool)+800` ←
`PM_DojangManager::sc_battle_dojang_fight+508`）。同一个坑对
`cs_battle_challenge` 的结算包体也成立（那份一直是 `u16 0`，只是因为副本界面在
本客户端不可达才没暴露），本轮**一并修了**：副本结算现在也发 3 个单位，
`tools/vertical_slice.py` 的 `challenge()` 按新布局解析（断言可验、真机仍不可验）。修法见 `world.cpp` 的 `WriteStructDatas`：3 个单位
（玩家 slot 1、敌方 slot 0xFF、同 slot 的 0 血幻影——幻影是为了让结算页
「造成伤害」= 怪物 hp 之和 − 该格 hp 而不被减回去，与世界BOSS 同一套）。

### 2.6 另外两帧的布局（11.3/11.4 用）

- `sc_battle_dojang_fight`（0x27F8，`@0x126289c`）：`u8 status`（1 = 开战），
  然后 `u8 chapterId`、`u8 state`（写进状态表），再是若干 `u16` 开关 + 对应块
  （`PM_RewardInfo::create` / `TK_NetStructFight::sc_fight_request`），
  和 `cs_battle_challenge` 的 status 1 同构。`PM_NodeDojangUnit::onServerMsgRecv
  @0x19924e8` 收到 0x27F8 会重画自己那张卡。
- `sc_battle_dojang_harvest`（0x27FA，`@0x12616c8`）：`u8 status`，status==1 时
  先把 `+0x1c` 减 1，然后 `ReadUINT16` 读进 `sp+0x36`（**此后再也不读**，是共用
  奖励帧留下的计数，值无所谓），再 `TK_RewardData::create` 读**一个** `p_reward`
  块（`TK_RewardData::init @0x1e2c97c`：5×`u32` + `u16` 道具行 + `u16` 精灵行），
  转成 `TK_LayerRewardMore` 弹出。status != 1 直接 return（无文案），也不会减
  计数。**请求体**同样是 1 字节：`cs_battle_dojang_harvest @0x12615e8` 是
  `WriteUINT8(chapterId)`。
- `sc_battle_dojang_buy`（0x27FC，`@0x12618b4`）：`u8 status`；status==1 时
  `u32→+0x1c`（剩余扫荡次数）、`u32→+0x24`（今日已买）、`u32→+0x20`（今日可买），
  再弹文案 `21000073`；status==2 弹 `10000127`（钻石不足）；其余 status 直接
  return，无文案。**请求体是唯一的 `u32`**，而且它是**买几次**、不是价格：
  `PM_LayerDojangMain::onConfirmBuy @0x14658b8` 把 `PM_LayerBuyChance` 回调的
  参数原样转给 `cs_battle_dojang_buy`。
- 价格不在 `PM_DojangManager` 里（`setBuyCost` 是死代码）：`onBuyChance
  @0x1465bdc` 打开 `PM_LayerBuyChance` 时传的 id 是 **1**，价格由
  `PM_BuyChanceManager` 从 `xml/allbuy` 的 `<Buy id="1" costType="20008"
  costArray="200,400,600"/>` 读——`getCost @0x11f0fac` 用**今日已买次数**做下标，
  数组用完就取最后一项。20008 = 钻石（`xml/item/item`），所以三次的价格是
  200 / 400 / 600 钻石。对话框里「今日还可购买 N 次」的 N 就是 info 的
  `今日可买次数`。

## 3. 配置表（`xml/dojangchapter`）

16 行，客户端 `PM_DojangManager::initTemplate @0x1261fcc` 逐字段读：

```
<chapters unlockchapterid="1006" res1="pic_museum_1.plist" res2="pic_museum_2.plist">
  <chapter id="1" reward1="7804" reward2="7230" spine="..." animation="stand"
           gerImage="..." lockdesc="通关普通副本第15章解锁" name="枯叶道馆" bgimg="..." />
```

- `reward1/reward2` 是 **`xml/item/item` 的 id**（7804 = 大翼黑龙石碎片、
  7230 = 炎系键石碎片），不是 reward 表的 id。
- `unlockchapterid = 1006`（普通第6章）= **功能门槛**，也是唯一机器可读的门槛。
- 每行的 `lockdesc`（第15/20/25/30/40/55/70/80/90/100 章、11–16 是转生后）
  只是**锁住时显示的文案**，没有对应的数值列。

## 4. 服务端模型（11.1–11.4 已实现）

`Catalog` 读 `xml/dojangchapter` → `DojangChapterProto{id, name, lock_desc,
reward_item1, reward_item2}` + `dojang_unlock_chapter()`。

`World::OnDojangInfo`（`world.cpp`）：

- `剩余扫荡次数` = `kDojangSweepPerDay`（3，试炼窟卡片的 `剩余次数: N/3` 是同一
  个计数器）**+ 今日已买 − 今日已用**，`今日已买` = `dojang_daily.bought`、
  `今日可买` = `kDojangBuyPerDay`（3）− 已买。两个计数按 `day`（本地
  `YYYYMMDD`，和 `dungeon_attempt` 同一套）落库（`dojang_daily`，schema v14）；
  `day` 不是今天时读出来就是 0，所以跨天自动回满，不需要定时任务。买次数
  （11.4）随后已落地，`bought` 由 `OnDojangBuy` 写入，`+` 号不再恒为 0
  （见下文 11.4 与 §4）。
- 章节状态：`3` = 已通关（`dojang_clear` 表，schema v13）；`2` = 可挑战；
  `1` = 未解锁。
- 门槛：第一座道馆要 `xml/dojangchapter` 的 `unlockchapterid`（1006）**整章通关**
  （`World::DojangFeatureOpen` → `ChapterCompleted`）；之后第 N 章要第 N-1 章通关
  （链式，`World::DojangChapterState`）。
- 战斗（11.2）：只用 `state == 2` 的章节；敌人在 `xml/dojangchapter` 里没有数值列，
  只有馆长的图（`gerImage`），所以用 `Catalog::FindGerByCardImage` 把图反查成
  `general` 行（第 1 章 `car_ger_17183` = 大翼黑龙 7200，第 2 章 17133 = 暴走皮神
  7130），按玩家出战精灵的等级出场、攻防各留 1/8（`kDojangBossWeakening`，
  参照 `xml/function_rule` 里道馆馆长"弱化 99%…70%"的说法）。赢了掉这一章的
  `reward1`/`reward2` 各 1 个；exp/coin 表里没有，先给 0。
- 扫荡（11.3）：`World::OnDojangHarvest` 只接受 `state == 3` 的章节（`扫荡` 按钮
  本来就在已通关的卡上），status 1 时先扣一次额度（`Role::ConsumeDojangSweep`，
  额度 = 3 + 今日已买）再发同一章的 `reward1`/`reward2` 各 1 个，并立即
  `SaveRole`（计数和背包同一个事务）。额度用完 / 章节没通关都回 status 2。
- 买次数（11.4）：`World::OnDojangBuy` 先验功能已开、`1 ≤ count ≤ 今日可买`，
  再按 `xml/allbuy` 第 1 行的价格表累加 `costArray[今日已买 + i]`（末项封顶），
  钻石不够回 status 2；成功时扣钻石、`Role::RecordDojangBuy` 加计数并
  `SaveRole`，回「剩余扫荡次数 = 3 + 已买 − 已用」「今日已买」「今日可买」。
  额度不足/参数不对回 status 0（客户端不画任何东西；真客户端自己会先拦，
  只有钻石不足会走到 2）。
- 每行 `lockdesc` 与这个门槛是两套说法（文案写「第20章」，实际是「打完第 1 座道
  馆」）。11.2 落地后要么把文案改成真实链条，要么把门槛改成 `lockdesc` 的章节数
  —— 到那时再定，先按机器可读的 `unlockchapterid` 走。

### 验收

| 位置 | 断言 |
|---|---|
| `tools/vertical_slice.py`（步骤 6c）| 新角色：`剩余扫荡次数=3`、`已买=0`、`可买=3`、16 行章节 id 1..16、**全部 state 1**、回包尾部 0 字节 |
| `tools/persistence_check.py`（阶段 10）| 先把 `chapter_1006` 的 8 个副本写进 `dungeon_clear`（改库即改面板），重启后 1 号卡 `state=2`，2–16 仍为 1 |
| 真机（2026-11-09，11.1）| `剩余扫荡次数:3`（旧为 0）；试炼窟卡片 `剩余次数: 3/3` + 红点；枯叶道馆显示馆长/精灵卡/两个奖励图标 + `挑战`；其余 15 张显示各自 `lockdesc`；点 `挑战` 服务端收到 `0x27F7 in=1B`（章节 id = 1，u8）|
| `tools/persistence_check.py`（阶段 11）| 打完第 1 章：`status=1 / state=3`、奖励块恰好是 `7804×1 + 7230×1`、三个战斗单位 slot `1/0xFF/0xFF`、`actions=0`、`win=1`、尾部 0 字节；碎片进背包；再打一次回 2；info 变 `(1,3)/(2,2)`；SIGKILL 后仍然是 `(1,3)/(2,2)` |
| 真机（2026-11-09，11.2）| `挑战` → 战斗场景 → **胜利** 页 + `获得奖励: 暴走皮神石碎片 雷系键石碎片`（第 2 章的 7805/7270）→ `确定` → 回面板该卡变 `扫荡`；返回再进道馆，第 3 章（红莲）变 `挑战` |
| `tools/vertical_slice.py`（步骤 6e）| 新角色扫荡未通关的第 1 章：`status=2`，`剩余扫荡次数` 仍是 3 |
| `tools/persistence_check.py`（阶段 12）| 未通关的第 2 章回 2；扫第 1 章回 `status=1`、夹带 `7804×1 + 7230×1`、尾部 0 字节、`剩余扫荡次数 3→2`、背包 +1/+1；再扫两次后第四次回 2 且计数停在 0；SIGKILL 后计数 0、背包 +3/+3 都在；把 `dojang_daily.day` 改成旧日期重启，计数回 3 |
| 真机（2026-11-09，11.3）| 试炼窟卡片 `剩余次数: 3/3` → 道馆面板 `剩余扫荡次数: 3`；点枯叶道馆 `扫荡` → 服务端 `0x27f9 in=1B`（章节 1）+ `dojang harvest ... sweeps=1/3 items=2` → 面板头部当场变 `2` + 弹窗「恭喜主人获得 / 大翼黑龙石碎片*1 / 炎系键石碎片*1」；`data/pkq.db`：`dojang_daily=(role 1, day 20261109, used 1, bought 0)`、背包 `7804/7230` 各 1→2、`user_version=14`；返回再进道馆（重新发 0x27f5）仍是 `2` |
| `tools/vertical_slice.py`（步骤 6f）| 新角色（功能未开）买次数：`status=0`，`剩余/已买` 不变，钻石不变 |
| `tools/persistence_check.py`（阶段 13）| 钻石设为 10000：买 1 次回 `status=1` + `4/1/2`、钻石 10000→9800、面板 `(4,1,2)`；钻石压到 100 再买回 status 2 且计数与钻石不动；补回 10000 买 2 次 = 400+600 → `6/3/0`、钻石 9000；第 4 次回 status 0 且不再扣款；SIGKILL 后仍 `(6,3,0)`；`dojang_daily.day` 改成旧日期后回 `(3,0,3)` |
| 真机（2026-11-09，11.4）| 面板 `剩余扫荡次数: 2` → 点 `+` 弹「请选择购买次数」：`1` 次、`消耗 钻石 200`、`今日还可购买 3 次` → `购买` → 面板变 `3`、顶栏钻石 `10000→9800`，服务端 `0x27fb in=4B -> out=13B` + `dojang buy ... cost=200 bought=1 sweeps=3` + `0x277d/0x277f` 推送；再点 `+` 对话框变 `400` + `今日还可购买 2 次` → `购买` → `剩余 4`、钻石 `9400`、库 `dojang_daily.bought=2` |

`tools/seed_chapter_progress.py` 是把「已通关到某章」写进 `dungeon_clear` 的夹具
（真机验收用 `--through 1006`），写入的行和 `cs_battle_challenge` 写的是同一张表，
所以不需要回滚。

## 5. 缺口（按顺序）

1. ~~转生后的 11–16 章~~ **已由 M19 解决**：`chapter.id >= 11` 用
   `role.role_rank > 0` 判定（`kDojangFirstTransmigrationChapter`），未转生仍 state 1，
   转生后按 `unlockchapterid` 链继续解锁；见 `M19_TRANSMIGRATION.md` §2.3。
2. `dojang_buy` 的价格全部来自 `xml/allbuy` 第 1 行（200/400/600 钻石），
   服务端已经按表走；如果以后要调价改表即可，**不要**在 `world.cpp` 里写死。
3. 打完一场后**只有被挑战那张卡会刷新**：
   `PM_NodeDojangUnit::onServerMsgRecv` 只重画自己，其余卡要等下一次
   `cs_battle_dojang_info`（即重开面板）——服务端状态是对的，这是客户端行为，
   别误判成解锁没生效。
4. 「造成伤害排名」那行仍是 `0（0%）`：和世界BOSS 一样，要真数字得编动作流。
