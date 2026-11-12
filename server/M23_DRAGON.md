# M23 龙穴（PM_DragonManager 0x3a0f / 0x3a11，`xml/item/dragonmine` + `dragonBox`）

> 状态：**批 4 的第三个自建模块，切片 1（`cs_carlos_relic_info` 0x3a0f →
> 0x3a10、`cs_carlos_relic_war_base_info` 0x3a11 → 0x3a12）已落地**，
> schema **v31**（`dragon` 表）。
> 协议级断言：`tools/vertical_slice.py` 28f/28g（三条）、
> `tools/persistence_check.py` phase 39（三条）。
> 客户端面板：`tools/modules/dragon.json`（`frida_module_host.py --module dragon`），
> 读回探针：`tools/frida_dragon_state.py`。
> **本轮的目标之一是验证「第三个模块不用改宿主」**：宿主只加了一项能力
> （`decode` 支持 `u64`，见 §5.2），面板本身是纯 JSON。

---

## 1. 目标与边界

**目标**：主城里那扇「龙穴」门打开时客户端要的两帧——报名页（挑战次数 / 购买阶梯 /
三个宝箱）和战场页（岛屿列表 / 伤害榜 / 我的攻打与伤害）——都由服务端回答，
并且刷新/重启后数字不倒退。

**做**：

- `cs_carlos_relic_info` 0x3a0f：挑战次数、买次数价格与剩余、飞机等级、三个宝箱行
  （名字 / 金币价 / 是否还能开）、惩罚字段；
- `cs_carlos_relic_war_base_info` 0x3a11：开战状态、战场结束时间、20 座岛屿
  （血量池）、空的飞机列表、伤害榜、`attack`/`damage`。

**不做（本切片）**：报名 `cs_carlos_relic_sign` 0x3a0d、买次数 `cs_carlos_relic_buy`
0x3a1f、打岛 `cs_carlos_relic_attack` 0x3a18、开箱
`cs_carlos_relic_open_reward_box` 0x3a1c、飞行 `mov/mov_stop` 0x3a14/0x3a16、
激活 0x3a1a、个人战况 0x3a23、岛屿详情 0x3a29、聊天 0x3a2b/0x3a2c。这些命令的
回包布局在 `PM_DragonManager::onServerMsgRecv` 的 switch 里都能读到（`sc_carlos_relic_*`），
属于下一个切片。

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
- `natureType` **只能是 1..20**：`PM_LayerDragonMain::init @0x15895xx` 对非大 boss
  岛屿用 `this + (nature-1)*8 + 0x348` 取自己的槽位，还要按 `nature + 61000` 找 CCB
  占位节点（表里只有 61001..61020）。发 0 会索引 -1，发表里的 1001..1004
  （小智/小霞/武藏/小次郎，`enchant` 就是 1001..1004）会索引到 232+，**越界写**。
  所以 catalog 只收 `enchant` 1..20 的 20 行，四个 NPC 行直接丢掉。
- `targID == 6` 是**大 boss 分支**（走 `CCPoint` + 服务端 posX/posY），所以岛上
  targID 从 100 起（`100 + nature`），既避开 6 又保证 signed char 唯一。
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
- 结果码：本切片两帧都是**查询**，没有状态码。`status` 固定 1（开战中），
  `punishState` 0、`bigBossEndTimeLong` = `endTime`（本帧不写 +0x184）。
- 存档走 `SaveRole` 的同一个事务（`dragon_dirty`），`LoadDragon` 在登录时读回。

---

## 4. 残余与已知取舍

1. **没有真机渲染**：这个客户端的主城场景树里没有龙穴节点（`tools/frida_ui_text.py`
   里搜不到「龙穴」），入口在飞行/世界那套 UI 上；本轮只做到「真机解析 + frida 读回
   管理器的字段」（§5.3）。要看渲染得先找到飞行页入口。
2. **没有飞机、没有开战**：`cs_carlos_relic_sign` 0x3a0d / `attack` 0x3a18 /
   `buy` 0x3a1f / `open_reward_box` 0x3a1c 都没做，所以 `sign`/`attack`/`damage`/
   `box_opened` 目前只能由库里的行驱动（`persistence_check` phase 39 就是种行验证）。
3. **岛屿血量是平的**：20 座岛都满血 100000，没人能打（没有 attack 命令），
   所以 `islandState` 恒 1。
4. **`status` 字节没有读者**：`getStatus`（+0x1b4）在全库 88,395 个函数里没有调用者，
   发 0 只是为了不撒谎。
5. **`posX`/`posY` 发 0**：非大 boss 岛屿的位置来自客户端自己的模板（`+0x348` 那些
   节点），服务端坐标只在大 boss（targID 6）分支里用得上，本服不发大 boss。
6. **宝箱只能看不能开**：三行 `isOpen` 由 `box_opened` 位图驱动，位图只能由库里改。

---

## 5. 验收

### 5.1 协议级（`tools/vertical_slice.py` 28f/28g，194 条 ×2）

- **28f** `0x3a0f` → `0x3a10`：`canBattleTime == 3`、`buyNeedGold == 20000`、
  `buyLeft == 3`、`status == 0`、`planeLevel == 1`、`rank == 5`；
  三段列表长度都是 3，名字 == `xml/item/dragonBox` 前三行的 `Name`
  （龙灵宝箱 / 龙魂宝箱 / 龙髓宝箱），价格 == 50000/20000/10000，`isOpen` 全 1；
  `punishState == 0`、`punishTime == 0`；**整帧被读干净**（`pos == len`）。
- **28g** `0x3a11` → `0x3a12`：`status == 1`、`now < endTime <= now + 25h`、
  20 座岛 `nature == 1..20`、`targID == 100 + nature`（永不为 6）、`state == 1`、
  `maxHp == nowHp == 100000`、坐标 0；飞机 0 行；`bigBossEndTimeLong == endTime`；
  `attack == damage == 0`。
- **28g'** 伤害榜里有本角色（`serverID == 1`、`level >= 1`、`damage == 0`），
  且每行 `serverID == 1`。

### 5.2 持久化 / 重启（`tools/persistence_check.py` phase 39，156 条）

服务停着的时候用 SQL 种一行 `dragon`（`day = 今天`、`plane_level = 7`、
`battles_used = 2`、`bought = 1`、`box_opened = 0b101`、`attack = 9`、`damage = 1234`、
`punish_until = now + 1h`），然后：

1. 起服登录，`0x3a10` 回 `battles 1`（3-2）、`buyLeft 2`（3-1）、`plane 7`、
   `buyable [0,1,0]`（位图 101）、`punishTime` == 种的值；
2. `0x3a12` 回 `attack 9`、`damage 1234`，本角色在榜上 `damage == 1234`，
   20 座岛的 `nature == 1..20`、`targID == 100 + nature`、满血；
3. 库里那行**一个字节都没被改写**（`day` 是今天，所以 `DragonToday` 不重置），
   重启后再读两帧仍是同一组数字。

### 5.3 真机（2026-11-13 07:2x，`data/pkq.db` 迁到 v31，客户端 `fix28`）

| 动作 | 结果 |
|---|---|
| 冷启动进主城 | 服务端日志 `dragon info role=1 battles=3/3 buy_left=3 plane=1 boxes=3 opened=0x00` 与 `dragon war info role=1 islands=20 roles=1 end=1794585600 attack=0 damage=0`（`TK_SceneLoading::initDataOnFrame` 自己发的，不需要点按钮） |
| `tools/frida_dragon_state.py` | 重新发两条命令后读 `PM_DragonManager`：`boxes=3`、`rows island=20 role=1 craft=0`、`canBattleTime=3 planeLevel=1 buyNeedGold=20000 buyLeft=3`、`isSign=1 isInWar=1 endTime=1794585600 bigBossLong=1794585600`、`attack=0 damage=0 punishState=0 punishTime=0` |
| `frida_module_host.py --module dragon --press info --expect dragon_info` | `dragon_info 82B … canBattleTime=3 buyNeedGold=20000 buyLeft=3 status=0 planeLevel=1 boxRank=5 names=3 box=龙灵宝箱 … costs=3 gold=50000 gold=20000 gold=10000 opens=3 buyable=1 buyable=1 buyable=1 punishState=0 punishTime=0` |
| `--press war --expect dragon_war` | `dragon_war 639B status=1 endTime=1794585600 islands=20 targID=101 state=1 nature=1 maxHp=100000 nowHp=100000 … targID=120 nature=20 … crafts=0 roles=1 roleID=1 serverID=1 level=50 isMale=1 damage=0 bigBossEndTimeLong=1794585600 attack=0 damage=0`（**639 = 1+4+2+20×29+2+2+1×40+4+2+2**，`pos == len`） |
| `--remove` | `removed 3`，面板自净，pid 不变 |
| 主城找龙穴入口 | **没有**：`frida_ui_text.py` 的 78 行场景树里搜不到「龙穴」/`PM_LayerDragon*`，入口不在这套主城 UI 上（§4.1） |

### 5.4 第三个模块「不用改宿主」

`frida_module_host.py` 本轮只改了一处**能力**：`decode` 之前没有 `u64`，遇到 `u64`
字段会当 0 且不前进游标，于是 `dragon.json` 的第一座岛之后整帧错位（第一版实测
`maxHp=0` 且后续 `targID` 变成 100000/0/…）。加上 `u64`（两个 u32 拼，JS 数字在
2^53 内精确）后同一帧一字不差。除这一项之外加模块仍然只是加一个 JSON。

---

## 6. 复现

```bash
cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build
rm -f /tmp/pkq-dragon.db && ./build/pkq-server --port 12392 --db /tmp/pkq-dragon.db &
python3 tools/vertical_slice.py 12392 drg1         # 194 条，需连跑两遍全绿
python3 tools/persistence_check.py --db /tmp/pkq-dragon2.db   # 156 条，含 phase 39

# 真机（客户端在跑，服务端 12381 已是 HEAD 的二进制）
export PATH="$HOME/android-sdk/platform-tools:$PATH"
~/pkq-venv/bin/python -u tools/frida_dragon_state.py
~/pkq-venv/bin/python -u tools/frida_module_host.py --module dragon --press info \
    --expect dragon_info
~/pkq-venv/bin/python -u tools/frida_module_host.py --module dragon --press war \
    --expect dragon_war
~/pkq-venv/bin/python -u tools/frida_module_host.py --remove
```
