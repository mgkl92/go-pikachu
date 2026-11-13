# M24 公会 / 飞机（TK_UnionManager + PM_KarosManager）

> 状态：**入口切片已落地**。服务端补了两帧客户端在加载/打开页面时就会要、但之前只有
> 零长度 stub 的协议：公会探测 `cs_family_get_info` 0x3405 → 0x3406，和飞机战场
> `cs_carlos_info` 0x39d7 → 0x39d8；同时补了龙穴面板入口
> `cs_carlos_relic_self` 0x3a23 → 0x3a24 的回复形状。
> **没有新增玩法**：没有 guild 表、没有飞机实体、没有战斗，只把「客户端要什么」按
> 真值（无公会 / 三次挑战）回答完整。
> 协议级断言：`tools/vertical_slice.py` 28p/28q（当前总计 **218 条 ×2**）、
> `tools/persistence_check.py` **166 条**。
> 代码：`ca77568`。
> 客户端入口结论：主城公会按钮从「等级:0 公会」变成「公会」；客户端加载完成后
> 自己发 `cs_family_create_consume` 0x3409 + `cs_family_get_list` 0x33f9。
> 公会飞机页 `PM_LayerUnionPlaneSign` 能渲染，`PM_KarosManager` 的挑战次数来自 0x39d8；
> **龙穴面板 `PM_LayerDragonMain` 仍崩在 `init` 的 CCB 成员上**，见 §4。

---

## 1. 目标与边界

**目标**：

1. 让主城公会入口不再因为 `cs_family_get_info` 的短 stub 而把 `PM_FamilyInfo`
   的字段读错位。
2. 让公会飞机页的飞机 tab 有一组可读的挑战阶梯（次数 / 购买 / 等级 / 惩罚）。
3. 顺带把龙穴面板的入口帧 0x3a24 补成 `PM_Carlos_Player::update` 能完整读的形状；
   面板创建点仍然是客户端债，不在本切片强行改。

**不做**：

- 不建 `guild` / `guild_member` 表，不做创建、加入、捐献、 worship、公会战。
- 不做飞机实体、移动、占矿、激光/技能。
- 不绕过客户端入口（不再用 Frida `goFunction(0x2c4)` 作为产品路径）。

---

## 2. 公会：0x3405 → 0x3406

客户端 `TK_UnionManager::sc_family_get_info @0x1f96f88` 的顺序：

```
u8  noUnion
if (noUnion == 1) setIsHasUnion(0);  // 无公会
else              setIsHasUnion(1);  // 有公会
PM_FamilyInfo::update(buf);          // 无论 noUnion 都读整行
u32 lastRequestID
if (noUnion == 1) { cs_family_create_consume(); cs_family_get_list(0,10,0); }
else              { cs_family_get_member_power(); cs_family_worship_limit(); cs_family_worship_info(); }
```

注意 `noUnion` 是**反的**：1 表示没有公会，客户端把它写进 `setIsHasUnion(0)`。
之前的 generated stub 只写 `u8 + u32 + u32`（9B），`PM_FamilyInfo::update` 会把后面
的 name/level/owner 全部读成 0 或越界值，字段整体错位。

`PM_FamilyInfo::update @0x1f9575c` 的完整行：

| 字段 | 类型 | 客户端 setter |
|---|---|---|
| familyID | u32 | `setFamilyID` (+0x84) |
| name | string | `setName` (+0x18) |
| level | u16 | `setLevel` (+0x88) |
| createRoleID | u32 | `setCreateRoleID` (+0x8c) |
| createRoleName | string | `setCreateRoleName` (+0x20) |
| ownerRoleID | u32 | `setOwnerRoleID` (+0x90) |
| ownerRoleName | string | `setOwnerRoleName` (+0x28) |
| curNum | u16 | `setCurNum` (+0x94) |
| activePoints | u32 | `setActivePoints` (+0x98) |
| notice | string | `setNotice` (+0x30) |
| member n + rows | u16 + n×`PM_FamilyMember::create` | `setMyFamilyInfo` |
| rank | u32 | `setRank` (+0x9c) |
| createTime | u32 | `setCreateTime` (+0xa0) |
| familyScore | u32 | `setFamilyScore` (+0xa4) |
| worldRank | u32 | `setWorldRank` (+0xa8) |
| slogan | string | `setSlogan` (+0x38) |
| fightPower | u128 | `setFightPower` (+0xb0) |
| crossRank | u32 | `setCrossRank` (+0xb8) |
| crossName | string | `setCrossName` (+0x40) |

服务端本切片发：`noUnion=1`，其余全 0 / 空串，member n=0，最后再补一个 u32
（`TK_UnionManager+0xdc` 的 request id）。总长 **75B**，客户端 `sc_family_get_info`
读到的字节数与 `update` 完全对齐。

> 真机上主城公会按钮的文字从「等级:0 公会」变成「公会」，说明 `PM_FamilyInfo::getLevel`
> 不再读到脏值；点击后服务端日志出现 0x3409 + 0x33f9，正是 `noUnion==1` 分支。
> 创建/加入的实际页面仍需要 guild 表和 `cs_family_create` 等实现，属于 M24 的下一刀。

---

## 3. 飞机：0x39d7 → 0x39d8

客户端 `PM_KarosManager::sc_carlos_info @0x140ecf8` 读：

| 顺序 | 类型 | 客户端字段 |
|---|---|---|
| 1 | u16 | `canBattleTime` (+0x240) |
| 2 | u16 | `curBuyTimes` |
| 3 | u16 | `buyLeft` |
| 4 | u16 | `planeLevel` (+0x1f8) |
| 5 | u16 n + n×u32 | 已占矿列表（`+0x100` vector） |
| 6 | u32 | `winNeedRes` (+0x1e4) |
| 7 | u8 | `punishState` (+0x212) |
| 8 | u32 | `punishTime` (+0x214) |

服务端本切片发 `3 / 0 / 3 / 1 / 0 / 0 / 0 / 0`，总长 **19B**。

> 这组数字是**占位阶梯**：本服没有飞机实体，`cs_carlos_sign` / `cs_carlos_attack`
> 仍未实现，所以页面能读到次数但还不能真正开战。等 M25 做飞机状态机时再把
> `canBattleTime` / `buyLeft` 接到真实计数上。
`PM_KarosManager::getCanBattleTime()` 读的就是这个字段；机场页默认停在龙穴报名页，
本次没有单独切到飞机 tab 读数字，协议层由 28q 验证。

> 飞机页本身已经能渲染：`PM_LayerUnionPlaneSign` 下能看到 `PM_LayerDragonSign`
>（龙穴报名页）、4 个 `PM_NodePlaneEquipSlot` 和 22 个 `PM_NodeAirPlaneIcon`。
> 本切片只补数据，不新增飞机实体。

---

## 4. 龙穴面板入口：0x3a23 → 0x3a24（已补，但仍崩）

`PM_LayerUnionPlaneSign::onServerMsgRecv @0x1983094` 在收到 0x3a24 时同步
`PM_LayerDragonMain::create()`。之前的服务端对它回 44B 的 generated stub，
`PM_Carlos_Player::update` 读到的字段是错的；本切片按协议写全：

```
u32 roleID, u32 serverID,
u16 startX/Y, u16 endX/Y,
u8 fly/type/target/blood,
u32 rebornSec, string name, u32 startSec,
u128 power, u16 level, u16 speed,
u16 skillN + rows, u32 tail, u32 tail
```

本服 skillN=0，name=角色名，power=0，总长 **68B**。

为了处理 `PM_LayerDragonMain::init` 只索引 5 个 boss 槽（`nature-1`）的问题，
0x3a23 还会在 0x3a24 **之前**预推一条 5 岛的 0x3a12（`QueuePrePush`，IO 线程先写
pre-push，再等 120ms 写 reply）：

- 0x3a11 仍然回 20 岛（战场页要全量）；
- 0x3a23 的 pre-push 0x3a12 会 `removeAllObjects` 重建 `PM_DragonManager+0xf0`，
  只留 nature 1..5；
- 0x3a24 之后面板再创建。

**结果：面板仍然崩。**（pre-push 已发出；即使客户端先解析它，`+0xf0` 只剩 1..5，崩点仍在槽位。） 真机 tombstone：

```
#00 PM_LayerDragonMain::init()+780
#01 PM_LayerDragonMain::create()+36
#02 PM_LayerUnionPlaneSign::onServerMsgRecv()+616
```

`init` 在 `this + (nature-1)*8 + 0x348` 取槽位对象后读 `vtable+0x120`；即使只有
nature 1..5，这些槽位仍是 null。也就是说 **不是岛数量的问题**，而是
`gui_main_dragon.ccbi` 的 CCB 成员（`m_pBoss...`）在「机场页直接 create」这条路径上
没有被 `onAssignCCBMemberVariable` 赋上。正常入口要么是 `PM_LayerDragonOpen`
的开场动画层，要么是公会页准备好状态；脱离入口单独 create 仍会崩。

> 结论：0x3a24 的**服务端帧**已经补对了，面板渲染仍是**客户端入口债**。
> 不要再用 `--fire 3a23` 去验证面板；它只会复现 tombstone。M23 §4.3 的结论不变。

---

## 5. 验收

### 5.1 协议级（`tools/vertical_slice.py`）

- **28p** `0x3405`：`noUnion == 1`、familyID/name/level/createRole/ownerRole/
  curNum/members/active/power/crossRank 全 0；整帧 `75/75` 读干净。
- **28q** `0x39d7`：`battles == 3`、`curBuy == 0`、`buyLeft == 3`、`plane == 1`、
  mines 空、`winNeed/punishState/punishTime == 0`；整帧 `19/19` 读干净。

当前总计 **218 条 ×2**（同一 DB 两个账号），`persistence_check` **166 条**。

### 5.2 真机

| 场景 | 结果 |
|---|---|
| 冷启动 | 服务端日志 `family info: no union` / `0x3405 out=75B`、`karos info: battles=3 buy=3 plane=1` / `0x39d7 out=19B` |
| 主城 | 公会按钮显示「公会」（不再是「等级:0 公会」） |
| 加载完成 | 客户端自己发 0x3409 `out=8B` + 0x33f9 `out=4B`；说明 `noUnion==1` 分支被走到 |
| 公会飞机页 | `frida_ui_text --nodes` 能看到 `PM_LayerUnionPlaneSign`、`PM_LayerDragonSign`、4×`PM_NodePlaneEquipSlot`、22×`PM_NodeAirPlaneIcon` |
| 龙穴面板 | 仍崩在 `PM_LayerDragonMain::init()+780`（§4） |

---

## 6. 复现

```bash
cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build
rm -f /tmp/pkq-m24.db* && ./build/pkq-server --port 12393 --db /tmp/pkq-m24.db &
python3 tools/vertical_slice.py 12393 m24a       # 218 条
python3 tools/vertical_slice.py 12393 m24b       # 218 条，同一 DB
python3 tools/persistence_check.py --db /tmp/pkq-m24-p.db   # 166 条

# 真机：冷启动后看日志
grep -E "family info|karos info" /tmp/pkq_srv.log
# 公会飞机页（只开页，不要发 0x3a23）：
~/pkq-venv/bin/python -u tools/frida_goto_dragon.py   # 或现有 goFunction(0x2c4) 脚本
```

---

## 7. 下一刀

1. **公会最小闭环**：schema v33 `guild` / `guild_member`，实现 `cs_family_create` 0x33fb、
   `cs_family_get_list` 0x33f9、`cs_family_get_member_list` 0x3445、`cs_family_create_consume`
   0x3409。目标：主城公会入口能创建/加入，成员页能显示自己。
2. **飞机实体**：`cs_carlos_sign` 0x39db、`cs_carlos_mov` 0x39e6、`cs_carlos_attack` 0x39e8
   的最小状态机；先只做「报名 → 占一个矿 → 回包」，不做战斗。
3. **龙穴面板**：要渲染只能走 `PM_LayerDragonOpen` 开场层或补齐 CCB 成员赋值；
   服务端 0x3a24/0x3a12 已经就绪，不需要再改帧。
