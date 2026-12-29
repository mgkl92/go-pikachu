# M23 龙穴（PM_DragonManager，`xml/item/dragonmine` + `dragonBox`）

> 状态：**批 4 的第三个自建模块，切片 1–5（A15 真机入口/渲染 + 切片 5 飞行/聊天）都已落地**。
> 切片 4（2026-12-18 A15）：`targID` 改为客户端岛屿 map 的 6 个活跃槽（1..5 普通 +
> 6 大 boss），0x3a11/0x3a23 快照改发 6 行；从 `时空要塞 → 巨龙遗迹 → 进入战场`
> 原入口打开面板，无 SIGSEGV（`artifacts/a15_dragon_panel*.png`）。
> 切片 5（2026-12-20）：飞行 `cs_carlos_relic_mov` 0x3a14 → 0x3a15、
> `cs_carlos_relic_mov_stop` 0x3a16 → 0x3a17、聊天 `cs_carlos_relic_talk` 0x3a2b → 0x3a2e、
> `cs_carlos_relic_get_talk` 0x3a2c → 0x3a2d，0x3a12/0x3a13/0x3a2f 复用 `PM_Carlos_Player`
> 行的位置/目标/起始秒；岛屿坐标由服务端给定（×10 上线），战场结束时间改为滚动 2400 秒窗口，
> 进图自动报名；修复 0x3a25 / 0x3a29 空回包导致的原客户端 SIGSEGV。schema 仍 **v44**
> （飞机位置与聊天只放会话内存），详见 §8。
> 切片 1（查询）：`cs_carlos_relic_info` 0x3a0f → 0x3a10、
> `cs_carlos_relic_war_base_info` 0x3a11 → 0x3a12；
> 切片 2（写）：报名 0x3a0d → 0x3a0e、打岛 0x3a18 → 0x3a19、开箱 0x3a1c → 0x3a1d、
> 买次数 0x3a1f → 0x3a20、取消报名 0x3a21 → 0x3a22。
> 切片 3（收尾）：激活岛屿 0x3a1a → 0x3a1b、角色详情 0x3a25 → 0x3a26、
> 岛屿详情 0x3a29 → 0x3a2a、攻击后的共享岛广播 0x3a2f，以及 **大 boss 行**：
> nature 6 改用 `targID 6`，0x3a11 后补一条 0x3a2f 把 `bigBossEndTime` +0x184
> 初始化成当天结束时间。
> schema **v31**（`dragon`）+ **v32**（`dragon_island`）。
> 协议级断言：`tools/vertical_slice.py` 28f–28o + 28g''/28j'（28p/28q 见 M24，
> 当前全量 **577 条 ×2**）、`tools/persistence_check.py` phase 39 + 40 + 53（当前全量 **543 条**）。
> 客户端面板：`tools/modules/dragon.json`（`frida_module_host.py --module dragon`，
> 11 个按钮），读回探针：`tools/frida_dragon_state.py`。
> **切片 1 的目标之一是验证「第三个模块不用改宿主」**：宿主只加了一项能力
> （`decode` 支持 `u64`，见 §5.4），面板本身是纯 JSON。

---

## 1. 目标与边界

**目标**：主城里那扇「龙穴」门打开时客户端要的两帧——报名页（挑战次数 / 购买阶梯 /
三个宝箱）和战场页（岛屿列表 / 伤害榜 / 我的攻打与伤害）——都由服务端回答，
并且刷新/重启后数字不倒退。

**做**：

- `cs_carlos_relic_info` 0x3a0f：挑战次数、买次数价格与剩余、飞机等级、三个宝箱行
  （名字 / 金币价 / 是否还能开）、惩罚字段；
- `cs_carlos_relic_war_base_info` 0x3a11：开战状态、战场结束时间、6 个活跃岛屿槽
  （1..5 普通 + 6 大 boss；`xml/item/dragonmine` 的 20 行是模板）、空的飞机列表、伤害榜、
  `attack`/`damage`。

**切片 2（写）做**：

- 报名 `cs_carlos_relic_sign` 0x3a0d（`u8` 岛号）→ 0x3a0e：写 `sign`；
- 取消报名 `cs_carlos_relic_unrequest` 0x3a21 → 0x3a22：清 `sign`；
- 买次数 `cs_carlos_relic_buy` 0x3a1f → 0x3a20：扣 20000 金币、`bought +1`、
  当日挑战次数 +1；
- 打岛 `cs_carlos_relic_attack` 0x3a18（`u32 targID`）→ 0x3a19：一次确定性战斗，
  赢才让**共享**岛屿血池下降，`attack +1`、`damage += 实际伤害`，按伤害付金币；
- 开箱 `cs_carlos_relic_open_reward_box` 0x3a1c（`u8` 箱号）→ 0x3a1d：扣金币、
  置 `box_opened` 位、按 `dragonBox.quality` 付金币/钻石/徽章；
- 打完之后补一条 0x3a13 `sc_carlos_relic_war_update` 推送，刷战场页的
  `攻打/伤害` 两个数字。

**不做（本切片）**：飞行 `mov/mov_stop` 0x3a14/0x3a16、激活 0x3a1a、
个人战况 0x3a23、飞机升级 0x3a25、岛屿详情 0x3a29、聊天 0x3a2b/0x3a2c、
大 boss（targID 6）。这些命令的回包布局在 `PM_DragonManager::onServerMsgRecv`
的 switch 里都能读到（`sc_carlos_relic_*`），属于后续切片。

---

## 2. 反编译结论

### 2.1 谁发这两条命令

```bash
python3 tools/proto_extract.py --code ../reverse/code --cmd 0x3a0f
# 14863 -> expects 14864 (+1)，空体
# callers: PM_LayerHome::onDragonClick, PM_FlyMain::onDragonClick,
#          PM_LayerUnionPlaneSign::onDragonClick, TK_SceneLoading::initDataOnFrame
```

四家调用方：三个「龙穴」入口（主城 / 飞行 / 公会飞机页）+ **每次场景加载**
（`TK_SceneLoading::initDataOnFrame`）。后者很关键——这意味着**客户端一进游戏就会
发这两条命令**，不需要真的找到龙穴按钮，所以本模块的帧一定被真机解析过（§5.3）。

`PM_LayerHome::onDragonClick` 先按功能 id **0x2c0** 查
`PM_FunctionConfigure::queryActivatRestrictItemByType` 的等级门槛，够级才连发
0x3a0f + 0x3a11；两条命令都**没有请求体**。

> 本客户端（`fix27/28`）的主城场景树里**没有**龙穴节点（§5.3 实测），龙穴长在
> 飞行/世界那套界面上，所以「点进面板看渲染」这条路本轮走不通，见 §4.1。

### 2.2 `sc_carlos_relic_info` 0x3a10（报名页）

`PM_DragonManager::sc_carlos_relic_info @0x13699d0`（796 字节）读序：

```
u16 canBattleTime        -> manager+0x1b0   getCanBattleTime
u32 buyNeedGold          -> +0x1a8          getBuyNeedGold
u32 buyLeft              -> +0x1ac          getBuyLeft
u8  status               -> +0x1b4          getStatus  ← 全库没有调用者
u16 planeLevel           -> +0x1b2          getPlaneLevel
u8  rank                 <- 只读一次，然后对**每一行** setRank(rank)
u16 n1 ; n1 x string     -> 每行一个 PM_DragonReward 的 name（+0x18 std::string）
u16 n2 ; n2 x u32        -> 按**下标**写回同一批行 的 cost（+0x20）
u16 n3 ; n3 x u8         -> 按**下标**写回同一批行 的 isOpen（+0x28）
u8  punishState          -> +0x1d9          getPunishState
u32 punishTime           -> +0x1dc          getPunishTime
```

三个要点：

1. **三段并行数组**，不是「一行写完再下一行」：名字先整段发完，价格再整段，可否
   购买再整段；客户端 `CCArray::objectAtIndex(i)` 按下标贴回同一批行。三段的 `n`
   必须一致，否则第 `n` 行之后的字段会和下一段错位。
2. **`rank` 只有一个字节**（`setColorByStar` 的星级），因为是**在读名字之前**读的；
   所以三行宝箱的颜色是同一个值（本服发 5 = 龙灵宝箱自己的 quality）。
3. `PM_LayerDragonReward::setData @0x1591838` 只画 `i < 3`，第四行永远不显示，
   所以服务端只发三行（表里有五个：龙灵/龙魂/龙髓/龙鳞/龙骨）。

宝箱的**价格**不在表里：`PM_LayerDragonReward::onRewardClick0 @0x1591xxx` 拿
`TK_RoleData::getGold() + getGoldBoune()` 和 `getCost()` 比，够就发
`cs_carlos_relic_open_reward_box(index)`——所以 cost 是**金币**，数值由服务端定。

### 2.3 `sc_carlos_relic_war_base_info` 0x3a12（战场页）

`PM_DragonManager::sc_carlos_relic_war_base_info @0x136c970`（1236 字节）读序：

```
u8  status      == 1 时：setIsSign(1)、setIsInReady(0)、setIsInWar(1) + 弹一次提示
u32 endTime     -> +0x18c        getEndTime
u16 n ; n x PM_Dragon_island      (create @0x136934c -> update @0x13691b8)
u16 n ; n x PM_Carlos_Player      (create @0x14134a0 -> update @0x1410xxx)
u16 n ; n x PM_Dragon_Role        (create @0x1369934  -> update @0x1366xxx)
u32 bigBossEndTimeLong -> +0x188  getBigBossEndTimeLong（本帧里没有 +0x184）
u16 attack      -> +0x1d2        getAttack   （主城入口图标/岛屿面板的百分比分母）
u16 damage      -> +0x1d4        getDamage
```

三个列表各自先清空再填（`sc_carlos_relic_war_base_info` 里三段 `_M_erase`），
所以它们是**全量**语义，不是增量。

**岛屿行 29 字节**（`PM_Dragon_island::update @0x13691b8`）：

```
u32 targID       +0x18   getTargID   （客户端岛屿 map 的 key，强转 signed char）
u32 islandState  +0x1c   getIslandState
u8  natureType   +0x20   getNatureType
u64 maxHp        +0x28   getMaxHp
u64 nowHp        +0x30   getNowHp
u16 posX         +0x38   setPosX(posX / 10)
u16 posY         +0x3a   setPosY(posY / 10)
```

- `islandState`：`PM_NodeSmallBossPoint::onResetWnd @0x1c168xx` 的映射是
  **1 = 可攻打**（播 `show`）、2 = 刚倒下（播 `dead`，要看 lastState）、3 = 复活等待
  （用 `getBigBossEndTime` 倒计时）、5 = 蛋、6 = 存活并带血条。本服发 1。
- `targID` 是客户端岛屿 map 的 key（`std::_Rb_tree<signed_char,...>`），也是
  `PM_LayerDragonMain::init` 的槽位索引：非大 boss 行用 `(targID-1)` 索引
  `this+0x348`（5 个 CCB 占位）与 `this+0x370`（5 个进度条），`targID == 6` 走
  **大 boss 分支**。所以线缆只能发 **1..5 普通 + 6 大 boss**；发 101..120/106
  会让 `(targID-1)` 越界读 handler 字段，这正是旧面板 `init()+780` 崩的根因。
- `natureType` 是模板选择键，**1..20** 对应 `dragonmine` 20 行（catalog 丢掉 1001..1004
  的 NPC 行）；它只经 `getDragonIslandTempleteByNatureType` 取名字/图标/背景。
  当前槽取 `targID == natureType`（1..5 普通 + 6 大 boss），`/targID` 与 audio/模板
  解耦后仍可按槽配置任意 1..20 模板。
- `maxHp`/`nowHp` 是 `u64`，客户端画 `nowHp*100/maxHp` 百分比。

**伤害榜行 40 字节**（`PM_Dragon_Role::update @0x1366xxx`）：

```
u32 roleID +0x18   u32 serverID +0x1c   u128 fightPower +0x20
u16 level +0x30    u8 isMale +0x32 (存成 byte != 0)   u8 title +0x33
u32 head +0x34     u64 damageScore +0x38
```

客户端用 `serverID * 10000000000 + roleID` 做 key（`PM_DragonManager::getDragonRoleBy`），
`PM_NodeDragonRole::setData` 拿它去补头像/等级/称号；`PM_LayerDragonDamage` 的列表
其实来自**飞机**列表（manager+0xb0），所以本服发 0 架飞机时伤害榜是空表，
`PM_Dragon_Role` 那批只是「角色元数据」，本轮带自己一行。

**飞机行**（`PM_Carlos_Player::update @0x1410xxx`，本轮发 0 行）：

```
u32 roleID, u32 serverID, u16 startPosX/10, u16 startPosY/10,
u16 endPosX/10, u16 endPosY/10, u8 fly, u8 type, u8 targetID, u8 blood,
u32 rebornSec, string name, u32 startSec, u128 power, u16 level,
u16 speed(/10), u16 n ; n x {u32 skillID, u32 skillValue}
```

发 0 行是安全的：`PM_DragonManager` 的构造函数自己 new 了一个「我的飞机」
（manager+0x140，只有 `sc_carlos_relic_self` 0x3a24 会改它），
`PM_NodeSmallBossPoint::setData` 里那句 `getMyPlayer()->getTargetID()` 不会空指针。

### 2.4 表

| 表 | 行数 | 用到的列 | 谁解析 |
|---|---|---|---|
| `xml/item/dragonmine` | 24（20 可用） | `enchant`（系别，1..20）、`mine_name` | `PM_DragonManager::initDragonIslandTempLete @0x136af00` |
| `xml/item/dragonBox` | 5 | `Id` / `Name` / `Time` / `quality` | `initDragonBoxTemplete @0x136b460` |
| `xml/item/dragonaircraft` | 38 | 飞机升级链（`nextid` + `updateneed`） | `initAirCraftTemplete @0x136a784` |

`dragonBox` 的 `Time`（300/600 秒）是宝箱自己的存在时长，`quality` 是星级；
**价格列不存在**，所以金币价是本服取值（§3）。

### 2.5 五条写命令（切片 2）

请求体都是 `SerBuffer::WriteBegin / WriteUINT8(0) / WriteUINT16(cmd) / …`，所以
`cs_` 的载荷就是表里那一列参数，回包一律 `cmd + 1`：

| 命令 | 请求 | 解析方 | 回包 |
|---|---|---|---|
| `cs_carlos_relic_sign` 0x3a0d | `u8` 岛号（`goDragonSign` 传 `selected + 1`，即 1 基的 `nature`） | `sc_carlos_relic_sign @0x1367c08` | `u8 status`，**1 = 报名成功**（文本 50000110 + `setIsSign(1)`）；2 = 20000390；3 = 50000119；其余只弹提示 |
| `cs_carlos_relic_unrequest` 0x3a21 | 空 | `onServerMsgRecv` 内联（无独立函数） | `u8 status`，0/1 都清 `isSign` |
| `cs_carlos_relic_buy` 0x3a1f | 空 | `sc_carlos_relic_buy @0x1368060` | `u8 status`（**0 = 扣款成功**，客户端 `canBattleTime +1`；1 = 20000408；其余 20000409）、`u16`（读进局部丢掉）、`u16 buyLeft`（+0x1ac）、`u32 buyNeedGold`（+0x1a8） |
| `cs_carlos_relic_attack` 0x3a18 | `u32 targID` | `sc_carlos_relic_attack @0x136bea4` | `u8 status`（1 赢 / 2 输，**只有 `(byte)(status-1) < 2` 才继续解析**）、`u16`（丢弃）、`structDatas`、`u32 targID`、**岛屿 `updatePart`（25B，没有 targID）**、`p_reward`、`u8` 结束标志 |
| `cs_carlos_relic_open_reward_box` 0x3a1c | `u8` 箱号（0 基，0..2） | `PM_LayerDragonReward::onServerMsgRecv @0x1590408` | `u8 status`（1 = 后面有奖励）、`u16 n`、`n × p_reward` |

三个坑：

1. **岛屿行有两种长度**。战场帧的 `PM_Dragon_island::update` 是 29 字节（以 `u32 targID`
   开头），攻击帧用的 `updatePart @0x13692xx` 是 **25 字节（没有 targID）**——攻击帧自己
   先读一个 `u32` 去 `getDragonIslandBy`。发成 29 字节不会报错，只会让后面的
   `p_reward` 整体错位 4 字节（实测 `islandState` 直接读成 targID 120）。
2. **`sc_carlos_relic_buy` 的第一个 `u16` 读完就丢**：它不是 `buyLeft`，但游标必须前进，
   所以回包里必须有这 2 个字节。本服把「买完之后当天还剩几次挑战」放在这里（没读者，
   但比 0 更像个真帧）。
3. **`0x3a1d` 不属于 `PM_DragonManager`**：它在 `PM_LayerDragonReward` 上注册，
   面板没打开时这条推送根本没人接（`tools/frida_module_host.py` 因此**在真机上截不到它**，
   见 §5.3）。`p_reward` 里的 `20006`（徽章）会被它特判成一个
   `TK_MessageTitleWithDetail`（「获得 徽章 x N」），这是宝箱唯一的上屏反馈。

---

## 3. 服务端模型

- 表 `dragon(role_id PRIMARY KEY, day, plane_level, battles_used, bought, box_opened,
  sign, attack, damage, punish_until)`（schema v31）。
  - `battles_used` / `bought` / `box_opened` 是**当日**计数，行里带 `day`（本地
    YYYYMMDD）；`Role::DragonToday(day)` 发现 `day` 变了就把这三个清零并标脏
    （和 `dojang_daily` / `arena_daily` 一个路子，靠 1 Hz 自动存档落库）。
  - `plane_level` / `sign` / `attack` / `damage` / `punish_until` 跨天保留。
  - `box_opened` 是位图，bit i = 第 i 个宝箱行今天已经开过（`isOpen` 取反）。
- 取值（全部是**本服阶梯**，表里没有）：
  | 常量 | 值 | 依据 |
  |---|---|---|
  | `kDragonBattlesPerDay` | 3 | 主城入口图标把 `canBattleTime` 渲染成 `N/1`，所以是小数 |
  | `kDragonBuyMax` | 3 | `buyLeft` 与 `getBuyNeedGold` 一起给 `+` 按钮用 |
  | `kDragonBuyGold` | 20000 | `onAddClick` 比的是金币 |
  | `kDragonBoxGold` | 50000 / 20000 / 10000 | 按 `dragonBox` 前三行的顺序 |
  | `kDragonBoxRank` | 5 | 单一星级字节，取最好的那一行 |
  | `kDragonIslandMaxHp` | 100000 | 客户端只画百分比 |
  | 战场窗口 | 今天 00:00 → 次日 00:00 | `PM_LayerDragonMain::init` 比较 `endTime - now < 2401s` 决定收尾动画；永远开着才有面板可看 |
- 表 `dragon_island(targ_id PRIMARY KEY, max_hp, now_hp)`（schema v32）。
  **岛屿血池是全场共享的**（一张战场地图所有人看同一个血条），所以它不在 `dragon`
  行里，也不进 `SaveRole` 的事务：打一次岛就单独 upsert 那一行
  （`Repository::SaveDragonIsland`），`World::DragonIslandAt` 第一次被问到时
  整表读进内存，之后只增不改表里的值。没有行 = 满血（`kDragonIslandMaxHp`），
  所以新岛不需要初始化作业。
- 写操作怎么算：
  - **报名**（0x3a0d）：`sign = 1`。岛号必须命中 `xml/item/dragonmine` 的
    `enchant` 1..20，否则回 status 3；重复报名回 status 2。报名不收费。
  - **打岛**（0x3a18）：门槛是 `sign != 0` 且 `battles_used < 3`，否则回
    status 3 / 4（客户端只弹提示，不解析后续）。战斗是确定性的
    （`ResolveBattle`，种子 `(role_id << 32) ^ 计数器`），玩家单位是队伍里第一只精灵，
    敌方用 `kDragonEnemyType`（5020，世界 BOSS 的默认类型——`dragonmine` 只给矿名，
    没有 general id），**等级 = min(1 + nature, 出战精灵等级)**：不封顶的话 1 级精灵面
    对 20 级岛永远打不动，`报名 → 打 → 开箱` 这条链就断了。
    **只有赢才让血池下降**（`now_hp -= 实际伤害`，夹到 0），输了一样扣一次挑战；
    `attack +1`、`damage += 实际伤害`（u16 封顶），按 `伤害 / kDragonGoldPerDamage`
    发金币（和世界 BOSS 的费率同形）。
  - **开箱**（0x3a1c）：箱号必须 < 3、`box_opened` 该位为 0、金币够价；否则回 0
    （客户端只 `removeAllObjects`，不弹任何东西）。成功则扣价、置位，按
    `dragonBox.quality` 付 `金币 = quality*1000`、`钻石 = quality*10`、
    `徽章 = quality*100`（徽章走 **item 20006**，见 §2.5 的坑 3）。
  - **买次数**（0x3a1f）：`bought < 3` 且金币 ≥ 20000，否则 status 1 / 2；
    成功扣 20000、`bought +1`，并把 `battles_used` 减 1（回补一次当日挑战，
    因为面板的徽章就是 `3 - battles_used`，不是另一个没人读的池子）。
  - **取消报名**（0x3a21）：`sign = 0`；回包的 status 0/1 客户端都当「已取消」，
    本服回「之前是否报过名」。
- 结果码：两帧查询没有状态码，`status` 固定 1（开战中），`punishState` 0、
  `bigBossEndTimeLong` = `endTime`（本帧不写 +0x184）。
- 存档：`dragon` 走 `SaveRole` 的同一个事务（`dragon_dirty`），`dragon_island`
  单独落库；`LoadDragon` / `LoadDragonIslands` 分别在登录和第一次用到时读回。
- 打完之后补一条 **0x3a13 `sc_carlos_relic_war_update`**
  （`u16 n + n × {u32 roleID, u32 serverID, <飞机 updatePart>}`、`u16 attack`、
  `u16 damage`）。本服飞机表恒 0 行，所以这条推送只用来刷战场页底下那两个数字——
  不推的话面板会一直显示 0x3a11 快照里的旧值。

---

## 4. 残余与已知取舍

1. ~~入口/渲染~~ **A15（2026-12-18）已解决**：真实入口是 `时空要塞 → 巨龙遗迹
   : 飞机页（PM_LayerUnionPlaneSign；init 默认 state=2 → onDragonClick）→ 进入战场`。
   点击发 0x3a23，服务端先 pre-push 0x3a12（6 槽）再回 0x3a24，机场页分支同步
   `PM_LayerDragonMain::create()`，面板不再崩。旧结论「tombstone 是 CCB 成员没赋值」
   是误判：真正根因是旧线缆把 `targID` 发成 `100+nature`（或 106），`init` 用
   `targID-1` 索引 5 槽数组越界；改成 1..6 后原入口直接可用。仍不建议脱离入口
   `frida PM_LayerDragonMain::create`（它依赖 0x3a23 前 0x3a12 对 manager 的填充）。
2. ~~**没有飞机、没有飞行**~~ **切片 5 已实现**：`mov` 0x3a14、`mov_stop` 0x3a16、
   `self` 0x3a23、`role_dtl` 0x3a25 与 `talk`/`get_talk` 均可走；飞机位置/目标/
   起始秒进入 `PM_Carlos_Player` 行，`sc_carlos_relic_war_update` 带自己的飞机行。
   切片 3 的 `active` 0x3a1a → 0x3a1b 仍只回显当前岛行（`u8 status=1, u32 targID,
   updatePart`），不产生移动/开战状态。
3. **大 boss 只到帧/倒计时层**：nature 6 现在发 `targID 6`（客户端的
   `PM_LayerDragonMain::init` 按 `natureType == 6` 建大 boss 点，
   `PM_NodeSmallBossPoint::onActivateClick` 按 `targID == 6` 跳过「已经激活」检查），
   0x3a11 后补一条 0x3a2f 把 `bigBossEndTime` +0x184 写成滚动 2400 秒窗口的 `endTime`，攻击广播
   也带同一个值；客户端 `ticktime` 因此会显示倒计时。**没有**单独的 `PM_NodeBigBossPoint`
   实体、单独血量/伤害表或大 boss 阶段切换：它和普通岛共用 100000 血池和同一套
   攻击公式（`level = min(7, 出战精灵等级)`）。
4. **岛屿只降不升**：血池打到 0 就停在 `islandState == 2`，没有复活/赛季重置；
   想重来只能 `delete from dragon_island`。
5. **岛屿强度是拍的**：`level = min(1 + nature, 出战精灵等级)`、`max_hp = 100000`、
   玩家侧只取队伍第一只精灵、没有飞机加成。表里没有任何一条给得出真值。
6. **`status` 字节没有读者**：`getStatus`（+0x1b4）在全库 88,395 个函数里没有调用者，
   发 0 只是为了不撒谎。
7. ~~**`posX`/`posY` 发 0**~~ **切片 5 已给坐标**：6 个岛位置由 `DragonIslandPosX/Y`
   统一给出（×10 上线），大 boss 点也有坐标 (320,1020)；飞机位置由服务端移动状态插值。
8. **奖励是拍的**：伤害 → 金币（10 点 1 金币）、宝箱 → 金币/钻石/徽章都按 `quality`
   乘系数；`dragonBox` 只有 `quality` 和 `Time`，没有奖励列。
9. **0x3a2f 的第二个监听者没单独验**：`vertical_slice` 和真机都只验了攻击者自己
   那一份（攻击者也在 `sessions_` 里）；遍历所有会话的代码是直的，但没有开两个
   并发客户端去抓第二个 socket。

---

## 5. 验收

### 5.1 协议级查询（`tools/vertical_slice.py` 28f/28g，**218 条 ×2**）

- **28f** `0x3a0f` → `0x3a10`：`canBattleTime == 3`、`buyNeedGold == 20000`、
  `buyLeft == 3`、`status == 0`、`planeLevel == 1`、`rank == 5`；
  三段列表长度都是 3，名字 == `xml/item/dragonBox` 前三行的 `Name`
  （龙灵宝箱 / 龙魂宝箱 / 龙髓宝箱），价格 == 50000/20000/10000，`isOpen` 全 1；
  `punishState == 0`、`punishTime == 0`；**整帧被读干净**（`pos == len`）。
- **28g** `0x3a11` → `0x3a12`：`status == 1`、`now < endTime <= now + 25h`、
  **6 行**（`nature == 1..6`、`targID == nature`，普通槽 1..5 + 大 boss 6）、
  `state == 1`、`maxHp == nowHp == 100000`、坐标 0；飞机 0 行；
  `bigBossEndTimeLong == endTime`；`attack == damage == 0`。
- **28g'** 伤害榜里有本角色（`serverID == 1`、`level >= 1`、`damage == 0`），
  且每行 `serverID == 1`。
- 面板的「伤害排名」列表实际读 `PM_DragonManager+0xb0` 的**飞机**表（`onResetWnd`
  @0x15846fc），本服飞机 0 行所以空表；有内容的角色元数据行在上一条 0x3a12 里。

> 28g 里「每座岛满血」这一条对 **slot 5**（`DRAGON_TEST_ISLAND=5`）豁免：那正是 28i
> 要打的岛，而血池是共享的，同一个库上再跑一遍时它已经有伤了。

### 5.1b 协议级写命令（`vertical_slice.py` 28g''/28h–28o/28j'）

| 步 | 断言 |
|---|---|
| 28h | 0x3a0d 岛 5 → status 1；再报一次 → 2；报 99 → 3 |
| 28i | 0x3a18 targID 5 → status ∈ {1,2}、`flag == 0`、3 个单位（slot 1/255/255、camp 0/1/1、`harm` 全 0）、`actions == 0`、`win == (status == 1)`、回显 targID 5、岛屿段 `nature == 5`、`maxHp == 100000`、`0 <= nowHp < maxHp`、`diamond/items/gers == 0`、`end == 0`、**整帧读干净** |
| 28i' | 回包的 `coin == (打掉的血 / 10)`，且「打掉的血」= 28g 快照里的 `nowHp` 减去回包里的 `nowHp` |
| 28g'' | 0x3a11 后必须收到一条 0x3a2f：`crafts == 0`、只有 1 座岛、`targID == 6`、`nature == 6`、满血、`bigBossEnd == endTime`、`attack/damage == 0` |
| 28j | 攻击后必须收到 0x3a13：`crafts == 0`、`attack == 1`、`damage == 打掉的血` |
| 28j' | 攻击后还必须广播 0x3a2f：`crafts == 0`、1 座岛的 `targID/nature/maxHp/nowHp` 与回包一致、坐标 0、`bigBossEnd == endTime`、`attack/damage` 与本角色一致 |
| 28j'' | 0x3a1a 岛 5 → `status 1`、`targID 5`、`state/nature/maxHp/nowHp` 与战争页一致、坐标 0；未知 id 0xDEAD → `status 2` 且没有尾巴 |
| 28j''' | 0x3a25 → 0x3a26、0x3a29 → 0x3a2a 都是空帧（客户端两个 parser 都 return 1，不读字段） |
| 28k | 再读 0x3a11：slot 5 的 `nowHp` 等于攻击回包里的值、`attack/damage` 与榜上行一致 |
| 28l | 0x3a1f → status 0、`battles == 3`（补回）、`buyLeft == 2`、`buyNeedGold == 20000`；再买一次 `buyLeft == 1` |
| 28m | 0x3a1c 箱 0 → status 1、一个 `p_reward`，金币 `quality*1000`、钻石 `quality*10`、item 只有 `(20006, quality*100)`；同一箱再开 → 0；箱 9 → 0 |
| 28n | 重读 0x3a0f：`battles == 3`、`buyLeft == 1`、`buyable == [0,1,1]` |
| 28o | 0x3a21 → 1，再发 → 0；此后再打岛 → status 3（报名门槛生效）；重新报名 → 1，打 targID 999（不在 1..6） → status 5（岛不存在） |

### 5.2 持久化 / 重启（`tools/persistence_check.py` phase 39 + 40，**166 条**）

服务停着的时候用 SQL 种一行 `dragon`（`day = 今天`、`plane_level = 7`、
`battles_used = 2`、`bought = 1`、`box_opened = 0b101`、`attack = 9`、`damage = 1234`、
`punish_until = now + 1h`），然后：

1. 起服登录，`0x3a10` 回 `battles 1`（3-2）、`buyLeft 2`（3-1）、`plane 7`、
   `buyable [0,1,0]`（位图 101）、`punishTime` == 种的值；
2. `0x3a12` 回 `attack 9`、`damage 1234`，本角色在榜上 `damage == 1234`，
   6 个槽的 `nature == 1..6`、`targID == nature`、满血；
3. 库里那行**一个字节都没被改写**（`day` 是今天，所以 `DragonToday` 不重置），
   重启后再读两帧仍是同一组数字。

**phase 40（写命令 + 共享血池，schema v32）**：服务停着时种 `dragon_island`
两行——slot 5 `now_hp = 99000`、slot 4 `now_hp = 0`——再给角色补 20 万金币，
然后：

1. 起服读 0x3a11：slot 5 99000/state 1、slot 4 0/**state 2**、其余 4 槽满血；
2. 0x3a18 打 slot 5：`status ∈ {1,2}`、回包岛屿段 `nature == 5`、
   `coin == 打掉的血 / 10`；
3. **库里的 `dragon_island.now_hp`（targ_id=5）就等于回包里的 `nowHp`**（这条才证明
   是 handler 写的，不是种进去的），`dragon` 行的 `battles_used == 3`、`attack == 10`、
   `damage == 1234 + 打掉的血`；
4. 0x3a1c 开第 1 个箱（phase 39 种的位图 `0b101` 只开过 0 和 2）→ status 1、
   金币/钻石/徽章对得上、同一箱再开 → 0；
5. 重启：血池那一行、`attack/damage`、`box_opened == 0b111` 全部不变；
6. 0x3a21 → 1，库里 `sign` 变 0。

> **历史记录（2026-11-13，旧 targID `100+nature`，已被 A15 的 1..6 取代；当前真机见 §7）**
### 5.3 真机（2026-11-13 07:2x / 08:0x，`data/pkq.db` 迁到 v31→v32，客户端 `fix28`）

| 动作 | 结果 |
|---|---|
| 冷启动进主城 | 服务端日志 `dragon info role=1 battles=3/3 buy_left=3 plane=1 boxes=3 opened=0x00` 与 `dragon war info role=1 islands=20 roles=1 end=1794585600 attack=0 damage=0`（`TK_SceneLoading::initDataOnFrame` 自己发的，不需要点按钮） |
| `tools/frida_dragon_state.py` | 重新发两条命令后读 `PM_DragonManager`：`boxes=3`、`rows island=20 role=1 craft=0`、`canBattleTime=3 planeLevel=1 buyNeedGold=20000 buyLeft=3`、`isSign=1 isInWar=1 endTime=1794585600 bigBossLong=1794585600`、`attack=0 damage=0 punishState=0 punishTime=0` |
| `frida_module_host.py --module dragon --press info --expect dragon_info` | `dragon_info 82B … canBattleTime=3 buyNeedGold=20000 buyLeft=3 status=0 planeLevel=1 boxRank=5 names=3 box=龙灵宝箱 … costs=3 gold=50000 gold=20000 gold=10000 opens=3 buyable=1 buyable=1 buyable=1 punishState=0 punishTime=0` |
| `--press war --expect dragon_war` | `dragon_war 639B status=1 endTime=1794585600 islands=20 targID=101 state=1 nature=1 maxHp=100000 nowHp=100000 … targID=120 nature=20 … crafts=0 roles=1 roleID=1 serverID=1 level=50 isMale=1 damage=0 bigBossEndTimeLong=1794585600 attack=0 damage=0`（**639 = 1+4+2+20×29+2+2+1×40+4+2+2**，`pos == len`） |
| `--remove` | `removed 3`，面板自净，pid 不变 |
| 主城找龙穴入口 | **没有**：`frida_ui_text.py` 的 78 行场景树里搜不到「龙穴」/`PM_LayerDragon*`，入口不在这套主城 UI 上（§4.1） |

切片 2 的真机（08:0x，重启后 `[db] schema at version 32 (was 31)`、`M5 PASS`）：

| 按钮 | 截到的回包 | 服务端日志 | 库 |
|---|---|---|---|
| `[ sign ]` | `dragon_sign 1B 01 status=1` | `dragon sign role=1 slot=20` | `sign=1` |
| `[ hit20 ]` | `dragon_attack 250B … status=1 flag=0 fighters=3 uid=1 type=5020 slot=1 hp=1459 maxHp=1459 attack=389 …` | `dragon attack role=1 target=120 win=1 rounds=8 damage=1459 island=98541/100000 attack=1 total=1459 gold=145 battles=1/3` | `dragon_island 120 = 98541`，`dragon.damage=1459` |
| `[ war ]` | `dragon_war 639B … targID=120 nature=20 nowHp=98541 … attack=1 damage=1459`（岛血池真的降了） | — | — |
| `[ box1 ]` | **截不到**（见下） | `dragon box role=1 index=1 quality=4 coin=4000 diamond=40 badge=400 opened=0x03` | `box_opened=0x03` |
| `[ buy ]` | `dragon_buy 9B 00 00 02 00 02 00 00 4e 20 status=0 battles=2 buyLeft=2 buyNeedGold=20000` | `dragon buy role=1 status=0 bought=1/3 battles=1/3 gold=42673905` | `bought=1` |
| `[ unreq ]` | **截不到**（见下），但**客户端自己弹了绿字** | `dragon unrequest role=1 was_signed=1` | `sign=0` |

两条「截不到」的原因不同，都值得记：

- **0x3a1d** 的解析方是 `PM_LayerDragonReward::onServerMsgRecv @0x1590408`，它挂在
  **奖励面板自己**注册的 response object 上；面板没打开时这条推送没有任何接收者，
  所以 hook 永远不触发。宝箱只能靠服务端日志 + `dragon.box_opened` 验。
- **0x3a22** 是 `PM_DragonManager::onServerMsgRecv @0x136ce44` 内联处理的，
  而它的第二个参数**不是 `SerBuffer*`**（是 `*(SerBuffer **)(param_2 + 0x18)`），
  宿主的 `peekBytes(this.context.x1)` 拿到的是消息对象、读到 0 字节。
  **但这条帧确实被客户端消费了**：截图里主城飘出 `您离开了巨龙遗迹的队列！`——
  这是客户端自己的文案，也顺手告诉我们这个玩法在客户端里叫「巨龙遗迹」。
  模块的 `[ unreq ]` 因此改成 fire-and-forget（`--press unreq`，不带 `--expect`）。

切片 3 的真机（2026-11-13 11:4x，重启到新二进制，客户端 pid 6536；同一个
`data/pkq.db`，岛 120 上一轮已掉到 97082）：

| 按钮 | 截到的回包 | 服务端日志 |
|---|---|---|
| `[ roledtl ]` | `dragon_role_dtl 0B`（0x3a25 → 0x3a26，空帧） | — |
| `[ detail20 ]` | `dragon_island_detail 0B`（0x3a29 → 0x3a2a，空帧） | — |
| `[ active20 ]` | `dragon_active 30B 01 00000078 00000001 14 00000000000186a0 00000000000186a0 … status=1 targID=120 state=1 nature=20 maxHp=100000 nowHp=97082 posX=0 posY=0` | `dragon active role=1 target=120 hp=97082/100000` |
| `[ hit20 ]`（第一次） | `dragon_update 41B … targID=120 nowHp=95623 … attack=3 damage=4377` + `dragon_attack 250B … islandNowHp=95623` | `dragon attack role=1 target=120 win=1 damage=1459 island=95623/100000 attack=3 total=4377 battles=2/3`；`push cmd=0x3a2f out=41B` |
| `[ hit20 ]`（第二次，带 0x3a13 的 reply 定义后） | `dragon_update 41B … nowHp=94164 attack=4 damage=5836` + `dragon_war_update 6B 00 00 00 04 16 cc crafts=0 attack=4 damage=5836` + `dragon_attack 250B … islandNowHp=94164`；`--expect dragon_attack,dragon_war_update,dragon_update` → **PASS** | `push cmd=0x3a13 out=6B`、`push cmd=0x3a2f out=41B`、`battles=3/3` |

两帧都在**真实 `PM_DragonManager`** 里被 `decode` 干净读完（`pos == len`），所以
切片 3 不需要再找面板入口就能验收协议；面板渲染仍按 §4.1 挂着。

大 boss（2026-11-13 12:2x，同一客户端 pid 7199，重启到带大 boss 行的二进制）：

| 动作 | 截到的回包 |
|---|---|
| `--press war --expect dragon_war,dragon_update` | `dragon_war` 的岛表里 nature 6 的 `targID` 已是 **6**（其余 101..105、107..120）；紧跟一条 `dragon_update 41B … targID=6 nature=6 maxHp=100000 nowHp=100000 bigBossEnd=1794585600 attack=4 damage=5836` |
| `--press buy,hit20 --expect dragon_buy,dragon_attack,dragon_war_update,dragon_update` | `dragon_buy status=0 battles=1 buyLeft=1`；`dragon_update … targID=120 nowHp=92705 bigBossEnd=1794585600 attack=5 damage=7295`；`dragon_war_update` 同值；`dragon_attack … islandNowHp=92705` → **PASS** |
| `--press buy` 后再 `--fire 3a18:3a19:00000006 --expect dragon_attack,dragon_update,dragon_war_update` | `dragon_attack … targID=6 nature=6 islandNowHp=98541`；`dragon_update … targID=6 nature=6 nowHp=98541 bigBossEnd=1794585600 attack=6 damage=8754`；`dragon_war_update` 同值 → **PASS**（大 boss 行真的能打，客户端 parser 也吃得下 nature 6） |

大 boss 的 `bigBossEnd` 从 0 变成当天 `endTime`，客户端 `ticktime` 的倒计时字段
（+0x184）第一次被真正喂到；但 `PM_NodeBigBossPoint` 独立实体/大 boss 阶段仍未做，
见 §4.3。

### 5.4 第三个模块「不用改宿主」

`frida_module_host.py` 切片 1 只改了一处**能力**：`decode` 之前没有 `u64`，遇到 `u64`
字段会当 0 且不前进游标，于是 `dragon.json` 的第一座岛之后整帧错位（第一版实测
`maxHp=0` 且后续 `targID` 变成 100000/0/…）。加上 `u64`（两个 u32 拼，JS 数字在
2^53 内精确）后同一帧一字不差。除这一项之外加模块仍然只是加一个 JSON。
切片 3 又证明了一次：新增的 0x3a1b / 0x3a26 / 0x3a2a / 0x3a13 / 0x3a2f 五条回复
全部只写进 `dragon.json`（`126c020` / `1268ca0` / `1269020` / `12684c4` / `126c1c8`），
宿主一行没改，真机直接 `--expect` PASS。

---

## 6. 复现

```bash
cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build
rm -f /tmp/pkq-dragon.db && ./build/pkq-server --port 12392 --db /tmp/pkq-dragon.db &
python3 tools/vertical_slice.py 12392 drg1         # 当前 287 条，换账号再跑一遍也全绿
python3 tools/persistence_check.py --db /tmp/pkq-dragon2.db   # 当前 192 条，含 phase 39/40

# 真机（客户端在跑，服务端 12381 已是 HEAD 的二进制）
export PATH="$HOME/android-sdk/platform-tools:$PATH"
~/pkq-venv/bin/python -u tools/frida_dragon_state.py
for step in "info dragon_info" "war dragon_war" "sign dragon_sign" \
            "active5 dragon_active" "detail5 dragon_island_detail" \
            "roledtl dragon_role_dtl" "hit5 dragon_attack" \
            "box1 dragon_box" "buy dragon_buy"; do
  set -- $step
  ~/pkq-venv/bin/python -u tools/frida_module_host.py --module dragon \
      --press $1 --expect $2
done
# 一次攻击的三帧：回包 0x3a19 + 自己的 0x3a13 + 广播 0x3a2f
~/pkq-venv/bin/python -u tools/frida_module_host.py --module dragon \
    --press hit5 --expect dragon_attack,dragon_war_update,dragon_update
~/pkq-venv/bin/python -u tools/frida_module_host.py --module dragon --press unreq
~/pkq-venv/bin/python -u tools/frida_module_host.py --remove
# 一行看结果：
sqlite3 data/pkq.db "select * from dragon; select * from dragon_island;"
```

> 真机上这些命令会改 `data/pkq.db`（报名状态、岛血池、宝箱位图、金币）。
> 想复位：`delete from dragon_island; update dragon set sign=0, battles_used=0,
> bought=0, box_opened=0, attack=0, damage=0;`（或用 `persistence_check` 那套临时库）。


---

## 7. A15 真机入口 / 渲染（2026-12-18，schema 未变）

**根因与修复**：`PM_LayerDragonMain::init @0x158bf8c` 遍历 `PM_DragonManager+0xf0`
的岛屿 map，读取 node 的 **key = targID**（`+0x20`），非 6 时用 `(targID-1)` 索引
`this+0x348`（5 个 CCB 占位）和 `this+0x370`（5 个 `CCProgressTimer`）；旧线缆发
`targID = 100 + nature`（nature 6 发 6），`targID-1` 直接把 `this` 索引到对象外，
于是 `PM_LayerDragonMain::init()+780` 取到 null vtable 崩溃。改成 6 个活跃槽
`targID = nature = 1..6`（5 普通 + 1 大 boss）后原入口直接渲染；`xml/item/dragonmine`
的 20 行全部仍由 catalog 载入，`natureType` 负责选模板/名称/图标（规则面板原文：
「巨龙遗迹的战场分布 5 个小首领和一个隐藏大首领」）。

**真实入口（1080×2340，无 frida 注入面板/回包）**：

1. 冷启动 `M5 PASS (error get=0)`；`frida_goto_plane.py --type 0x2c4` 进入
   `PM_LayerUnionPlaneSign`（默认 state=2 = 巨龙遗迹），截图
   `artifacts/a15_dragon_plane_entry.png`：`当前难度：战力>0`、`剩余次数：3`、
   `进入战场 (540,1958)`、规则说明。
2. 点 `进入战场` → 服务端 `[net] cmd=0x3a23 -> out=68B` + `pre-push cmd=0x3a12 out=193B`
   （6 槽：193 = 1+4+2+6×29+2+2+4+2+2）；客户端 `PM_LayerUnionPlaneSign::onServerMsgRecv`
   同步 `PM_LayerDragonMain::create()`，屏幕打开主面板，无 SIGSEGV。
3. `frida_ui_text.py --nodes` 可见 `PM_LayerDragonMain`、6 个
   `PM_NodeSmallBossPoint`、`龙灵宝箱`、`伤害排名`、5 个普通首领（疯狂的轰天龟甲兽 /
   疯狂的幽晶黑炎龙 / 疯狂的棘齿霸王 / 疯狂的超级皮神 / 狂暴的快龙）、各自 `100%` 与
   血量条、`12077秒后激活首领`（大 boss 倒计时）、以及 `造成的伤害 : +50%` /
   `受到的伤害 : -50%` buff 文案节点；`frida_dragon_state.py` 读回
   `boxes=3 rows island=6 role=1 craft=0 canBattleTime=3 planeLevel=1
   buyNeedGold=20000 buyLeft=3 isSign=1 isInWar=1 attack=0 damage=0`。
4. 顶部 `伤害排名 (988,434)` 打开原 `PM_LayerDragonDamage`（标题 `队伍伤害排名`，
   表头 `名字/区服/等级/伤害`，截图 `artifacts/a15_dragon_rank.png`）；本服 0 架飞机，
   其数据源 `PM_DragonManager+0xb0` 为空，所以表格空行符合当前模型。
5. 返回箭头回飞机页后再次点 `进入战场`，第二遍 0x3a23 仍正常开面板
   （`artifacts/a15_dragon_panel_reopen.png`）；全程 `logcat` 无 `signal 11/SIGSEGV`。
6. 规则说明页（`PM_LayerFunctionRule`，`artifacts/a15_dragon_rules.png`）写明：
   5 个小首领 + 1 个隐藏大首领、每激活法阵点提高伤害/降低受伤、3 个宝箱与伤害排名
   挂钩；宝箱名/价格由 0x3a10（82B）与 `xml/item/dragonBox` 一致。
7. DB 核对：`data/pkq.db` `dragon(role_id=1, day=20261218, plane_level=1,
   battles_used=0, bought=0, box_opened=0, sign=0, attack=0, damage=0)`、
   `dragon_island` 空 → 0x3a12 的 6 行全是 `maxHp=nowHp=100000`，与画面 5 个 `100%`
   和满血条一致。

**A15 断言/验收**：`cmake --build build -j8`、`./build/pkq-server --self-test`、
`ctest --test-dir build --output-on-failure`（1/1）、干净库 `vertical_slice` **287 ×2**、
`persistence_check` **192**，全部 `ALL CHECKS PASSED`。


---

## 8. 切片 5：飞行 / 暂停 / 聊天 + 原 UI 验收（2026-12-20，schema 仍 v44）

**命令与回包**（`PM_Carlos_Player` 的字段布局复用卡洛斯那套 `WriteCarlosPlayerPart`，
龙穴只换成自己的 6 座岛/飞机模板；飞机位置与聊天都是**会话内存**，不落库）：

| 命令 | 请求 | 回包 | 语义 |
|---|---|---|---|
| `cs_carlos_relic_mov` 0x3a14 | `u32 targID` | 0x3a15 `u8 status` | `0` 成功、`2` 不可前往（客户端弹 50000108）；成功时 `travel = max(2, ceil(hypot / speed))`，并广播 0x3a2f |
| `cs_carlos_relic_mov_stop` 0x3a16 | 空 | 0x3a17 空 | 把飞机落到当前插值坐标、清 target/start_sec，广播一帧 0x3a2f（无岛屿行） |
| `cs_carlos_relic_talk` 0x3a2b | `u16 len + bytes`（`SerBuffer::Write` 串） | 0x3a2e 单行 `u32 roleID, string name, string text, u8 ext` | 存内存 ring 50 行，回显给发言者并推给其它在线会话 |
| `cs_carlos_relic_get_talk` 0x3a2c | 空 | 0x3a2d `u16 n + n × 上表行` | 整环历史 |

`ResponseCommandFor` 显式补了四条映射：`0x3a14→0x3a15`、`0x3a16→0x3a17`、
`0x3a2b→0x3a2e`（不是请求+1）、`0x3a2c→0x3a2d`；`--self-test` 四条断言覆盖。

**0x3a12 / 0x3a13 / 0x3a2f 的战场状态**：

- 飞机行是 `u32 roleID, u32 serverID(=1), <PM_Carlos_Player>`：两坐标（起点/终点）都是
  设计坐标 ×10，`targetID` 0 = 停泊，`startSec` 0 = 未起飞；自己的行总在 0x3a2f 的
  飞机列表里（`upDatePlane` 才会刷自己的坐标/按钮）。
- 岛屿位置由 `DragonIslandPosX/Y` 统一给出并在所有调用点 ×10：
  1=(160,700)、2=(420,850)、3=(540,860)、4=(120,520)、5=(480,600)、
  6 大 boss=(320,1020)；出生点 (300,420)。客户端 `PM_Dragon_island::update` 除以 10，
  地图不再用默认 0,0。
- `DragonArriveIfDue` 在每次读 0x3a11/0x3a12/0x3a13/0x3a2f 时惰性结算到达，
  把飞机坐标落到目标岛屿；`travel` 最小 2 秒，速度取 `xml/item/megaaircraft`
  的 `megaaircraft` 模板（缺省 60）。
- **战场窗口是滚动 2400 秒**（`World::DragonWarEnd`，`endTime = now + 2400`），
  不再钉到当天午夜：客户端 `PM_NodeSmallBossPoint::onGoClick` 和
  `PM_LayerDragonTimeCount::timeTick` 都用 `endTime - serverTime < 0x961` 判断
  可飞/激活窗口，钉午夜会让大半天都点不动。0x3a12/0x3a2f 的 `bigBossEndTime`
  沿用同一个滚动值，窗口过期后下一次读取刷新。
- **进图自动报名**：`PM_LayerUnionPlaneSign::onStartMatchClick` 看到
  0x3a12 `status == 1` 就认为在战场里并立刻发 `cs_carlos_relic_self`，因此
  `OnDragonWarBaseInfo`（0x3a12）在 `state.sign == 0` 时写入 `sign = 1` 并
  `SaveRole`；显式取消 0x3a21 仍会清掉。否则客户端自认已报名、服务端移动门
  却因 `sign == 0` 拒绝。
- **空回包崩溃修复**：`cs_carlos_relic_island_detail` 0x3a29 必须回
  `u32 targID + 25B WriteDragonIslandPart + u16 0` 玩家行（31B），空回包会在
  `PM_Dragon_island::updatePart+28` 解空指针；`cs_carlos_relic_role_dtl` 0x3a25
  必须回 `u16 0` 精灵行 + `u8 0` 附魔类型 + `u16 0` 双排位类型（共 5B 加头），
  空回包会在 `PM_LayerDragonPlayerReport::setGerArrayAddReport+816` 空指针 SIGSEGV。

**协议 / 持久化断言**：

- `tools/vertical_slice.py`：28j'' 重写为解析角色详情四元组 + 岛屿详情 31B，
  新增 move/arrive/广播/窗口/坐标/聊天断言，当前全量 **317 条 ×2**（两个 fresh DB）。
- `tools/persistence_check.py`：phase 39/40 继续覆盖 3000/4200 岛屿与 phase 53
  `maintask_claim`，本轮 `SCHEMA_VERSION=44` 不变，全量 **212**（`ALL CHECKS PASSED`）。
- `src/main.cpp --self-test` 四条 `ResponseCommandFor` 映射；`ctest` 1/1。

**arm64 原 UI 验收（新二进制，无 Frida 伪造/删节点，`data/pkq.db` 为 role1）**：

1. `frida_goto_plane.py --type 0x2c4` → 龙穴 tab，点 `进入战场 (540,1958)`：日志
   `dragon war info role=1 islands=6 roles=1 end=1797740598`（rolling），
   `dragon enter auto-sign role=1`、`dragon self role=1 islands=6 attack=0 damage=0`、
   `pre-push cmd=0x3a12 out=253B`，无 SIGSEGV。
2. 双击岛屿按钮（例：岛5 `(810,1195)`）→ `dragon move role=1 target=5 status=0 travel=5`、
   `cmd=0x3a14 in=4B -> out=1B`、`push cmd=0x3a2f out=101B`；飞机沿绿色虚线飞到岛5，
   到达发 `cmd=0x3a29 in=4B -> out=31B`，原客户端打开岛屿战斗层（快龙
   100000/100000，`挑战` 按钮），无崩溃；返回箭头 `(990,250)` 回到地图。
3. 飞行中点飞机精灵 → 弹出原 `查看 / 暂停` 菜单；点 `暂停` 按钮
   → `cmd=0x3a16 in=0B -> out=0B`、`[world] dragon move stop role=1 at=(382,808)`，
   飞机停在当前位置，`暂停` 隐藏，之后 1.2 秒位置不再变，不触发到达/战斗层。
4. 聊天：点 `(1045,1899)` 打开 `PM_LayerDragonChat`，点输入框 `(321,2085)`，
   `adb shell input text hello` + `input keyevent 66` 提交 CCEditBox，点
   `发送 (931,2093)` → `[world] dragon talk role=1 len=5 rows=1`、
   `cmd=0x3a2b in=7B -> out=22B`，聊天列表显示消息行；`(990,250)` 返回地图。
5. 全程 `adb logcat` 无 `Fatal signal`/`SIGSEGV`。

截图：`artifacts/m23_dragon_map_20261220.png`、`m23_dragon_island_detail_20261220.png`、
`m23_dragon_stop_popup_20261220.png`、`m23_dragon_stopped_20261220.png`、
`m23_dragon_chat_sent_20261220.png`；坐标已写入 `tools/coords.json`
（`dragon_map`、`dragon_chat`；飞机/岛屿随镜头滚动，固定坐标只记初始地图按钮）。

**验收后设备库恢复**：停 12381、删 `data/pkq.db-wal/-shm`，从
`/tmp/pkq_p2_pre_ui.db`（md5 `b8987fbb482fe3db16c6db3c5a2f4202`）恢复并重启；schema
仍 v44；`build/libgame_fix28.so` md5 未变。
