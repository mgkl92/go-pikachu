# M24 公会 / 飞机（TK_UnionManager + PM_KarosManager）

> 状态：**切片 1–7 与 B4 尾 1–3 已落地**（公会 7 条 + 飞机战场/升级/技能/选机/装配/聊天/排行等；最新切片见 §16）。
> 切片 1（`ca77568`）只补了「客户端要什么」的两帧真值；切片 2 建了 schema v33 的
> `guild` / `guild_member` 与 v34 的 `karos`，把公会做成「探测 → 报价 → 创建 → 列表 →
> 加入 → 成员页 → 退出/解散」的闭环（7 条 `cs_family_*`），把飞机做成
> 「报名 → 打矿 → 占矿 → 取消报名」的状态机（`cs_carlos_sign` 0x39d1 /
> `cs_carlos_attack` 0x39e8 / `cs_carlos_unrequest` 0x39ff）。
> 切片 3（§9）把真正的战场地图 `PM_LayerKarosMain` 做出来了：0x39df → 0x39e0
> 的 status 1 会自己弹 `PM_LayerKarosOpen`，那一层发 0x39e4、收 0x39e5 就建战场；
> 5 座矿点用 `xml/item/megamine.xml` 的 5 个模板（targID 只能 1..5，否则客户端
> 空指针），并且顺手修了「0x39d8 的 u32 列表其实是买价不是矿」这个语义错误。
> 切片 4（§10）让战场动起来：0x39e6 移动 + 0x39e2 矿详情 + 0x39f1 停 + 0x39ec 推送，
> 并且修掉两个会崩客户端的坑——`fly` 字节其实是飞机模板 id（发 0 崩在
> `PM_NodeKarosAirCraft::setTemplete`），0x39e0 的 players 表必须含自己那架。
> 协议级断言：`tools/vertical_slice.py` 与 `tools/persistence_check.py` 覆盖 §5/§9.5/
> §10.6/§11.6/§12.5/§13.4/§14.3/§15.3/§16（当前全量 **577 条 ×2**、**543 条**）。
> 真机：`artifacts/karos_war_20261113.png`（海图 + 5 座岛 + 资源 0/3000 + 倒计时），
> 本轮的矿采集环 + 归属角标见 §10.5。
> 客户端入口结论（切片 1，不变）：主城公会按钮从「等级:0 公会」变成「公会」；客户端
> 加载完成后自己发 `cs_family_create_consume` 0x3409 + `cs_family_get_list` 0x33f9；
> 公会飞机页 `PM_LayerUnionPlaneSign` 能渲染；**龙穴面板 `PM_LayerDragonMain`
> 已在 A15（2026-12-18）通过同一飞机页真实入口打开**，见 §4。
> 客户端入口结论：主城公会按钮从「等级:0 公会」变成「公会」；客户端加载完成后
> 自己发 `cs_family_create_consume` 0x3409 + `cs_family_get_list` 0x33f9。
> 公会飞机页 `PM_LayerUnionPlaneSign` 能渲染，`PM_KarosManager` 的挑战次数来自 0x39d8；
> 龙穴入口与修因见 §4 / `M23` §7。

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

## 4. 龙穴面板入口：0x3a23 → 0x3a24（A15 已真机通过）

`PM_LayerUnionPlaneSign::onServerMsgRecv @0x1983094` 在收到 0x3a24 时同步
`PM_LayerDragonMain::create()`。0x3a23 `cs_carlos_relic_self` 无 body，服务端回 68B：

```
u32 roleID, u32 serverID,
u16 startX/Y, u16 endX/Y,
u8 fly/type/target/blood,
u32 rebornSec, string name, u32 startSec,
u128 power, u16 level, u16 speed,
u16 skillN + rows, u32 tail, u32 tail
```

skillN=0，name=角色名，power=0，总长 68B。回复前服务端 pre-push 一条 0x3a12
（`QueuePrePush`，IO 线程先写，再 sleep 120ms 写 reply）：**6 个活跃槽**（193B =
1+4+2+6×29+2+2+4+2+2，targID/nature 1..5 普通 + 6 大 boss），覆盖
`PM_DragonManager+0xf0` 的岛屿 map，客户端 0x3a24 分支再同步建面板。

**历史误判与真正根因**（2026-11-13 记录「面板崩在 `PM_LayerDragonMain::init()+780`，
CCB 成员槽位 null/入口债」）：`init @0x158bf8c` 遍历岛屿 map 时用的是 node **key
= targID**（`+0x20`），非 6 时以 `(targID-1)` 索引 `this+0x348`（5 个 CCB 槽）和
`this+0x370`（5 个进度条），key==6 走大 boss 分支。旧帧把 targID 发成 `100 + nature`
（nature 6 发 6），`targID-1` 直接越界读对象，读到 null vtable 才 SIGSEGV。A15 把线缆
改为 `targID = nature = 1..6` 后，**机场页真实入口直接打开面板，无需客户端补丁**。
`xml/item/dragonmine` 的 20 行仍全部载入 catalog，`natureType` 只用来选模板/名字/图标；
规则页也明写「5 个小首领 + 1 个隐藏大首领」。

> 教训：不要一看到 CCBMemberVariable 空槽就断定「补丁缺赋值」；先核对 line
> 缆 key 有没有让 `(key-1)` 索引越界。`frida --fire 3a23` 仍不推荐作为入口验收，
> 真实入口是主城 → 时空要塞(0x2c4) → 巨龙遗迹 → `进入战场 (540,1958)`。
> 真机证据、DB/协议核对与截图见 `M23_DRAGON.md` §7。

---

## 5. 验收

### 5.1 协议级（`tools/vertical_slice.py`）

- **28p** `0x3405`：`noUnion == 1`、familyID/name/level/createRole/ownerRole/
  curNum/members/active/power/crossRank 全 0；整帧 `75/75` 读干净。
- **28q** `0x39d7`：`battles == 3`、`curBuy == 0`、`buyLeft == 3`、`plane == 1`、
  mines 空、`winNeed/punishState/punishTime == 0`；整帧 `19/19` 读干净。
- **28r** `0x3409`：报价 `(100000 金币, 300 钻石)`；`0x33fb` 创建成功后整帧 `150/150`：
  status 0、familyID > 0、owner/create = 自己、`curNum == 1`、成员 1 行
  （`familyTitle == 1`、`online == 1`、`power > 0`），`power` 与成员行一致。
- **28r'** `0x3405`：创建后再读，`noUnion == 0` + 同一行 + 尾部 u32 request id。
- **28r+** 创建用的是面板真正发的 `payWithDiamond = 1`，所以钱包里那 300 钻石必须
  真的少掉（`role_snapshot` 第 10 字段 `setGold`）：创建前后 `钻石 - 300`。
  真机读数同一条：`18382 → 18082`、金币 2,614,615 不动（`M24` §12）。
- **28s** `0x3445`：`u32` 回显 + 1 行成员（`PM_FamilyMember::create`）。
- **28t**：第二个账号 `0x33f9` 能看到这条公会（`PM_FamilySummary` 行，`serverID == 1`），
  `0x33fd` 加入返回 `status 0 / flag 1 / familyID`；随后两边 `0x3405` 都是 2 行成员，
  `familyTitle` 集合 `{0, 1}`。
- **28u**：成员 `0x340b` 退出后公会还在（`curNum == 1`）；房主 `0x340b` 解散后
  `familyID == 0`、探测回 `noUnion == 1`。
- **28v** `0x39d1`：第一次 `status 0 / 3 次`，第二次 `status 5`（已报名）且次数不变。
- **28v'** `0x39e8`：status ∈ {1, 2}，`u16` 回显矿 id，战斗块 3 个 fighter
  （槽位 `1/0xFF/0xFF`、阵营 `0/1/1`、`harm == 0`）、动作流 0、`win` 与 status 一致。
- **28v''** `0x39d7`：挑战次数变 2；赢了才有 `mines == [2]`。重复打自己的矿、
  以及未知矿 id（250）都回 `status 5`。
- **28w** `0x39ff`：取消报名回 1、再取消回 0，之后 `0x39e8` 回 `status 3`（未报名）。

- **28w** `0x39df`：status 1、endTime > 0、A/D 两点、5 座矿的 `targID/posX/posY`
  与 `kKarosMineSpots` 一致、`gas == 3000`、`owner == 0`、玩家表与炸弹表为空，
  整帧 159B 读干净。
- **28x** `0x39e4`：我方飞机的 16 个字段（roleID/serverID/起点/type 1/blood 100/
  name/level/power>0/speed 60）+ 空技能表，整帧 57B 读干净。
- **28y** `0x39d5`：有钻 → status 0、`curBuyTimes == 1`、`buyLeft == 2`、扣 100 钻、
  挑战 +1；没钻 → status 1 且计数不动。
- **28z** `0x39ea`：应答是**空包**（客户端的 parser 什么也不读）。
- **28v''** 改成用 `0x39e0` 的 `owner == 1` 判断矿归属（不再是 0x39d8 的列表）。

当前总计 **236 条 ×2**（同一 DB 两个账号），`persistence_check` **173 条**
（阶段 42 = 公会落库/重启/解散 3 条断言，阶段 43 = 飞机报名/战场/打矿/买次数/重启 3 条断言）。

### 5.2 真机

| 场景 | 结果 |
|---|---|
| 冷启动 | 服务端日志 `family info: no union` / `0x3405 out=75B`、`karos info: battles=3 buy=3 plane=1` / `0x39d7 out=19B` |
| 主城 | 公会按钮显示「公会」（不再是「等级:0 公会」） |
| 加载完成 | 客户端自己发 0x3409 `out=8B` + 0x33f9 `out=4B`；说明 `noUnion==1` 分支被走到 |
| 公会飞机页 | `frida_ui_text --nodes` 能看到 `PM_LayerUnionPlaneSign`、`PM_LayerDragonSign`、4×`PM_NodePlaneEquipSlot`、22×`PM_NodeAirPlaneIcon` |
| 龙穴面板 | 仍崩在 `PM_LayerDragonMain::init()+780`（§4） |
| **飞机战场** | `PM_LayerKarosMain` **能进能画**（§9.4）：5 座矿点、`00:27:48 后结束`、`资源 0/3000`；截图 `artifacts/karos_war_20261113.png` |
| 飞机买次数 | 面板显示 100/200/300 钻石阶梯（切片 2 显示的是矿 id「2 钻」），点买次数扣 100 钻、挑战 3→4 |

---

## 6. 复现

```bash
cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build
rm -f /tmp/pkq-m24.db* && ./build/pkq-server --port 12393 --db /tmp/pkq-m24.db &
python3 tools/vertical_slice.py 12393 m24a       # 236 条
python3 tools/vertical_slice.py 12393 m24b       # 236 条，同一 DB
python3 tools/persistence_check.py --db /tmp/pkq-m24-p.db   # 173 条

# 真机：冷启动后看日志
grep -E "family info|karos info|karos war|karos self" /tmp/pkq_srv.log
# 公会飞机页（只开页，不要发 0x3a23）：
~/pkq-venv/bin/python -u tools/frida_goto_plane.py      # goFunction(0x2c4)
# 进战场：报名 + 让客户端自己发 0x39df（status 1 → PM_LayerKarosOpen → 0x39e4）
~/pkq-venv/bin/python -u tools/frida_karos_send.py --cmd 0x39d1 --then 0x39df
# 或者已经在飞机页时只发 0x39e4，页面自己 create PM_LayerKarosMain
~/pkq-venv/bin/python -u tools/frida_karos_send.py --cmd 0x39e4
```

---

## 7. 下一刀

> 切片 2 已经把 §7 的第 1、2 条做掉了（公会落库 + `0x33fb/0x33f9/0x3445/0x3409/0x33fd/
> 0x340b`，飞机 `0x39d1/0x39e8/0x39ff`），见 §8。剩下的是「入口真的点到」与
> 玩法深度，不再是协议形状。

1. ~~真机验公会~~ **2026-11-15 已完成**（§12）：主城 `公会` → `创建公会` → 输入
   `pkqunion` → `创建`，服务端日志 `family create role=1 guild=1 name=pkqunion pay=diamond`、
   库 `guild` / `guild_member` 各一行、钻石 −300，客户端自己切到 `公会大厅`（成员 1/20）；
   冷启动 + 服务端重启后 `0x3405` 直接回 `noUnion=0`，点公会就是公会大厅。
   **卡点不是按钮**：是 SDK 红包原生浮层挡住弹窗中央，以及客户端敏感词表把
   `PKQTEST` 里的 `test` 判成敏感词（`20000094`）。细节与坐标见 §12。
2. ~~飞机入口~~ **2026-11-13 已完成**（§9）：0x39df → 0x39e0 让客户端自己开
   `PM_LayerKarosMain`，矿点可见（5 座，坐标与守卫精灵都对），`资源 0/3000` 与
   战场倒计时都读的是服务端的 `endTime`/`winNeedRes`。真机「进入战场」按钮点不动
   （那个页面是 `goFunction(0x2c4)` 直开的），可用路径见 §9.4。
3. ~~**飞机深度**~~ **已完成（§9–§11、§13）**：`cs_carlos_mov` 0x39e6、`cs_carlos_mine_detail`
   0x39e2、`0x39f1` 停/更新、`cs_carlos_use_plane_skill` 0x3a08、`cs_carlos_plane_uplevel`
   0x39d3 均已落地，资源条随矿产出增长；仍剩 `0x5c94 cs_carlos_use_plane_laser` 为 generated stub。
4. ~~**龙穴面板**~~ **已完成**：M23 A15 已通过真实入口打开（见 `M23_DRAGON.md` §7/§8）。

---

## 8. 切片 2：公会落库 + 飞机状态机（2026-11-13）

### 8.1 公会：schema v33 `guild` / `guild_member`

两张表，因为公会是**世界级**对象（和 `dragon_island` 一样），不属于任何一行 role：

```
guild(id, name UNIQUE, level, owner_role_id, owner_name, create_role_id,
      create_role_name, notice, slogan, active_points, score, create_time)
guild_member(role_id PRIMARY KEY, guild_id, name, level, fight_power, head_id,
             is_male, title, contribution, join_time)
INDEX idx_guild_member_guild(guild_id)
```

- `Role::guild_id` 只是缓存；`LoadRole` 从 `guild_member` 读一次，World 的
  `guild_of_role_` 才是真相（退出/解散后立刻改，不等下次登录）。
- `Repository::LoadGuilds()` 一次读两张表（成员按 `join_time, role_id` 顺序），
  `SaveGuild` / `SaveGuildMember` / `DeleteGuildMember` / `DeleteGuild` 是写侧。
  创建/加入/退出都不走 `SaveRole` 的事务（世界级表，和 `SaveDragonIsland` 同类）。

七个命令（全部 request+1，全部在 `World::HandleCommand` 里有真实现）：

| 命令 | 请求 | 应答（整帧形状） |
|---|---|---|
| `cs_family_get_info` 0x3405 | 空 | `u8 noUnion` + `PM_FamilyInfo::update` 行 + `u32 requestID` |
| `cs_family_create_consume` 0x3409 | 空 | `u32 needCoin(100000)` + `u32 needGold(300)` |
| `cs_family_create` 0x33fb | `string name` + `u8 payWithDiamond` | `u8 status` + 行 + `u32 requestID` |
| `cs_family_get_list` 0x33f9 | `u8 type, u16 start, u16 count` | `u8 type` + `u8 isListEnd` + `u16 n` + n×`PM_FamilySummary::create` |
| `cs_family_request_join` 0x33fd | `u32 familyID` | `u8 status, u8 flag, u32 requestID, u32 familyID` |
| `cs_family_leacve` 0x340b | 空 | `u8 status, u8 (未用)` + 行（解散后是空行） |
| `cs_family_get_member_list` 0x3445 | `u32 roleID` | `u32` 回显 + `u16 n` + n×`PM_FamilyMember::create` |

三种状态字节（都来自反编译的 `sc_family_*`）：

- `sc_family_create`：**只有 0 才会** `setIsHasUnion(1)` + 置 7 个权限位；1/2/3/4 分别是
  「已有公会 / 名字非法 / 重名 / 钱不够」，客户端仍会把后面的整行读完。
- `sc_family_request_join`：`status 0 + flag 1` 只是让客户端把列表那行标成「已申请」
  （`flag 0` 会变成去拉「我的申请」页），所以服务端选了 `flag 1`。
- `sc_family_leacve`：0 才读后面的家族行；1 = 没有公会。

**单机语义（必须写清楚）**：没有第二个在线会长可以「同意入会」，所以
`0x33fd` 直接把自己加进去（世界只有一个人），客户端只看到「已申请」的红点，
下次 `0x3405` 就是成员了。房主退出 = 解散（`DeleteGuild` 连成员一起删），
因为没人可以继承。

### 8.2 飞机：schema v34 `karos` + `0x39d1 / 0x39e8 / 0x39ff`

`karos(role_id PRIMARY KEY, day, battles_used, bought, sign, attack, damage, mine,
mine_until)`，`Role::KarosToday(day)` 做跨天重置（挑战次数/买次数，报名和矿位保留）。

- `cs_carlos_sign` 0x39d1（空）→ 0x39d2：`u8 status`（0 成功 / 5 已报名 / 6 没次数）
  + `u32 剩余挑战`。客户端有两个接收者（`PM_KarosManager::sc_carlos_sign` 读 u8+u32，
  `PM_LayerKarosSign` 只读 u8），所以两个字段都要有。
- `cs_carlos_attack` 0x39e8（`u32 roleID, u32 serverID, u8 targetID`，来自
  `PM_NodeKarosAirCraft::onFightClick`）→ 0x39e9：`u8 status`（1 赢 / 2 输，只有这两个值
  会往下读）+ `u16 矿 id`（客户端读进局部变量丢掉）+ `structDatas` 战斗块。
  防守方是服务端自造 NPC：矿的 `resourcesize`（xml/mineisland/mineresource）决定等级
  `tier*2+1`，再用攻击方前排精灵的等级封顶（和龙穴岛同一条「总能打动」规则）。
  赢：占矿（`mine/mine_until = now + 60`）+ 按伤害付金币；输：只扣次数。
- `cs_carlos_unrequest` 0x39ff（空）→ 0x3a00：`u8 status`（0 有提示、1 静默），
  两者都会 `setIsSign(0)`；取消后 `0x39e8` 回 `status 3`，这就是状态机被真写过的证据。
- `cs_carlos_info` 0x39d7 → 0x39d8 现在读真计数器：剩余次数、`bought/buyLeft`、
  飞机等级（1）、拥有的矿列表（`mine_until` 过期就清）。

**矿为什么不建共享表**：本客户端的飞机是 PvP 战场，矿的占有者是「另一个玩家」；
单机服没有第二个真人，建一张全服矿表只会多出一份没人读的状态。现在的矿位是
每角色一行（`karos.mine`），`0x39d7` 的矿列表就是它的投影；等 0x39e0/0x39e3 进场
（矿点可见）再决定要不要升级成共享表。

### 8.3 这一刀的边界（没做的）

- 没做 `cs_family_request_list` 0x340f / `cs_family_agree_join` 0x3401 /
  `cs_family_kick` 0x3407 / 捐献 / 崇拜 / 公会战：单机服没有第二个申请人，
  申请列表永远是空的。
- 没做 `cs_carlos_war_base_info` 0x39df、`cs_carlos_self` 0x39e4、`cs_carlos_mov` 0x39e6、
  `cs_carlos_ownMine` 0x39ea、`cs_carlos_buy` 0x39d5：飞机战场的矿点渲染与移动。
- 没做公会等级/经验（`xml/union/union_level_exp` 只有一行 level 1）、活跃度、
  公会排行（`rank/worldRank` 恒 0）。
- 真机没有验：见 §7 第 1、2 条（公会创建页与飞机战场都要走原面板）。

---

## 9. 切片 3：飞机战场（2026-11-13，无 schema 变更）

切片 2 的矿是「角色自己的一格」，切片 3 把**真正的战场地图**做出来了：
`PM_LayerKarosMain` 第一次在真机上渲染（截图 `artifacts/karos_war_20261113.png`）。

### 9.1 三帧决定能不能开图

```
cs_carlos_war_base_info 0x39df (空)
  -> 0x39e0  u8 status, u32 endTime, 4 x u16/10 (A.x, A.y, D.x, D.y),
             u16 n + n x PM_Carlos_Mine (27B),
             u16 n + n x PM_Carlos_Player,
             u16 n + n x PM_Carlos_Bomb
cs_carlos_self 0x39e4 (空)
  -> 0x39e5  PM_Carlos_Player 行 + u16 n + n x PM_Carlos_BaseSkill (11B)
cs_carlos_buy 0x39d5 (空)
  -> 0x39d6  u8 status, u16 curBuyTimes, u16 buyLeft
cs_carlos_ownMine 0x39ea (u8 矿 id)
  -> 0x39eb  空（客户端的 parser 直接 return 1）
```

关键的一条：**0x39e0 的 status 1 就是「进战场」**。
`PM_KarosManager::sc_carlos_war_base_info @0x14134e0` 在 status 1 时置
`isInWar(+0x20a)`/`isInReady(+0x208)`，并在 0.5 s 后调 `toShowTip`，
`toShowTip` 创建 `PM_LayerKarosOpen`；那一层再发 0x39e4，收到 0x39e5 就
`PM_LayerKarosMain::create()`。所以服务端只要在**已报名**的时候回 status 1，
剩下的开图全部由客户端自己的代码完成，不需要任何注入。

反面也成立：`TK_SceneLoading::initDataOnFrame` **每次场景加载都会发 0x39df**，
所以 status 必须与 `karos.sign` 绑定，否则每次切场景都会再盖一层「进战场」。

### 9.2 矿点只能用 1..5，坐标必须非负（两个都是反编译逼出来的）

- `PM_KarosManager::getMineTempleteBy(u8)` 查的是 `xml/item/megamine.xml`，那张表
  **只有 5 行**（Id 1..5：轰天龟甲兽 / 菲尼克斯 / 幽晶黑炎龙 / 阿努比斯 / 海坊主）。
  查不到返回 0，而 `PM_NodeResoucePoint::setData` 直接
  `PM_MineTemplete::getIslandResource(0)` → 空指针。**发 6..127 会崩客户端**。
  切片 2 用 `xml/mineisland/mineresource`（63 行）当矿表是错的：那张表属于
  `PM_MineIslandManager`（矿岛玩法），和飞机无关。
- `PM_Carlos_Mine::update` 解坐标是 **无符号除 10**
  （反汇编 `umull w0, w2(=0xcccccccd), ...` + `lsr #35`，再 `strh`），
  `PM_LayerKarosMain::init` 又 `(float)(int)(short)posX` 去摆节点。
  ±260 的设计坐标没法往返：负值会变成 6400+。所以服务端自己定了一组**非负**坐标
  （`kKarosMineSpots`，地图单位 ×10）：

  | 矿 | targID | 坐标 |
  |---|---|---|
  | 海洋之眼 | 1 | (120, 380) |
  | 菲尼克斯 | 2 | (260, 460) |
  | 幽晶黑炎龙 | 3 | (400, 360) |
  | 阿努比斯 | 4 | (180, 220) |
  | 海坊主 | 5 | (360, 160) |

  A 点（我方出发点）(120, 520)、D 点 (460, 120) 是 0x39e0 里那 4 个 u16/10，
  客户端拿它们当 `CCPoint` 摆攻击/防守两个小旗子。

### 9.3 顺手修的一个语义错误：0x39d8 的 u32 列表不是矿

`PM_KarosManager::sc_carlos_info @0x140ecf8` 读的是
`u16 剩余次数, u16 curBuyTimes, u16 buyLeft, u16 planeLevel, u16 n + n x u32 **买价**,
u32 winNeedRes, u8 punishState, u32 punishTime`。那个 n×u32 填的是
`PM_KarosManager+0x100`，`getNeedGold(idx)` 就是 `*(u32*)(+0x100 + idx*4)`——
`PM_LayerKarosSign::onAddClick` 用它跟`钻石`比价。切片 2 把它当「我占的矿列表」发，
于是买次数面板显示的价格是「2 钻石」（矿 id）。现在发的是 100/200/300 的**钻石阶梯**，
`cs_carlos_buy` 就按同一张表扣钱，并把每日挑战上限 +1。

`winNeedRes` 是战场顶部「资源：x/y」的分母，切片 2 发 0 所以真机上一直显示 `0/0`；
现在发 `kKarosWinNeedRes = 3000`（= 一座矿的资源量），真机读数是 `0/3000`。

### 9.4 真机证据（2026-11-13 17:0x）

```
[world] karos war role=1 inWar=1 end=1794562424 mines=5 mine=0
[net] session 1 cmd=0x39df in=0B -> out=159B
[world] karos self role=1 name=vsh11106 level=50
[net] session 1 cmd=0x39e4 in=0B -> out=62B
[world] karos buy ... （面板上 100/200/300 钻石）
```

`frida_ui_text --nodes` 读回的 `PM_LayerKarosMain`：

- 5 个 `PM_NodeResoucePoint`（每座矿一个，各自带自己的守卫精灵贴图）
- `00:27:48 后结束`（= endTime 倒计时，来自 0x39e0 的 u32）
- `我方资源点：0 资源：0/3000` / `敌方资源点：0 资源：0/3000`
- `倒计时：03:21:46` + `立即复活 20`（复活层，客户端自带）
- 点矿出「前往」按钮（`cs_carlos_mov` 0x39e6，未实现），点矿同时会发
  `cs_carlos_mine_detail`（矿详情，未实现）

**入口结论**：真机上「进入战场」按钮点不动（`PM_LayerUnionPlaneSign` 是
`goFunction(0x2c4)` 直开的，不是点进来的），可用的两条真实路径是
(a) 冷启动后已报名 → `TK_SceneLoading` 发的 0x39df 直接把 status 1 送出去 →
`PM_LayerKarosOpen` 自己弹；(b) 打开飞机页后再发一次 0x39e4，
`PM_LayerUnionPlaneSign::onServerMsgRecv` 自己 `PM_LayerKarosMain::create()`。
两个都不是注入画面，都是客户端自己的分支。

### 9.5 断言

- `tools/vertical_slice.py` 新增 28w（0x39e0 整帧 159B：status/end/A/D + 5 座矿的
  targID 与坐标 + 空玩家表 + 空炸弹表）、28x（0x39e5 整帧：我方飞机的 16 个字段 +
  空技能表）、28y（0x39d6 买次数：扣 100 钻、`curBuyTimes+1`、挑战 +1）、
  28z（0x39eb 空包）；28v' 改成用 0x39e0 的 `owner` 判断矿归属。
  **232 → 236 条 ×2**。
- `tools/persistence_check.py` 阶段 43 扩成三条：报名 + 战场整帧 + 打矿、
  买次数/占矿 ack、重启后 counters 仍在（含 `curBuy`）。**172 → 173 条**。
- 新工具：`tools/frida_goto_plane.py`（`PM_FunctionManager::goFunction(0x2c4)` 打开
  飞机页）、`tools/frida_karos_send.py`（在客户端里发任意 karos 帧，
  用 `PM_FunctionManager`/`SocketRequest` 的既有管线）。

### 9.6 这一刀还没做（切片 4 已补掉前两条）

- `cs_carlos_mov` 0x39e6（u8 矿 id，移动）与 `cs_carlos_ownMine` 的推送
  `0x39f1 sc_carlos_update`：没有移动就没有「到达」，矿的 `nowGas/aGas` 一直是 0。
- `cs_carlos_mine_detail`（点矿出来的矿详情面板）、`cs_carlos_use_plane_skill` 0x3a08、
  `cs_carlos_plane_uplevel` 0x39d3（升级飞机）、`cs_carlos_role_dtl`。
- 真人对手：0x39e0 的 players 表恒空，所以战场里只有自己一架飞机。

---

## 10. 切片 4：让战场动起来（2026-11-13，无 schema 变更）

切片 3 的战场是张静态图：5 座矿、倒计时、`资源 0/3000` 都在，但飞机不动、矿也不产。
这一刀把「点矿 → 飞过去 → 占矿 → 资源条涨」跑通，代价是挖出两个**会崩客户端**的坑。

### 10.1 两帧一次移动

```
cs_carlos_mov 0x39e6        u8 矿 id        -> 0x39e7  u8 status（3 = 不可前往）
cs_carlos_mov_stop 0x39f1   空              -> 0x39f2  空（客户端 parser 是 stub）
cs_carlos_mine_detail 0x39e2 u8 矿 id       -> 0x39e3  u8 targID + 矿 updatePart(26B)
                                                        + u8（读后不用）
                                                        + u16 n + n x 玩家（攻）
                                                        + u16 n + n x 玩家（守）
推送 0x39e5 sc_carlos_self   我方飞机整行 + 空技能表
推送 0x39ec sc_carlos_update u16 n + n x {u32 roleID, u32 serverID, 玩家 updatePart},
                             u16 n + n x {u8 targID, 矿 updatePart}
```

- **飞行是客户端自己算的**：`PM_NodeKarosAirCraft::ticktime` 用
  `getServerTime() - startSec` 跟 `距离 / speed` 比，把 start→end 插值成
  `CCMoveTo`。所以服务端只需要把「从哪飞到哪 + startSec」写进玩家行，
  再用 0x39ec 触发 `upDatePlane()` 重算，画面就动了。
- **到达信号是 0x39e2，不是 0x39ea**：动画结束时 `ticktime` 发的是
  `cs_carlos_mine_detail`（每座矿只发一次，靠矿的 `lastLook` 字节门控），
  发完还会 `PM_LayerKarosRab::create()` 建「抢夺」面板。
  `cs_carlos_ownMine 0x39ea` 只是那个面板 3 s 一次的刷新轮询。
  两者都进 `World::KarosArriveIfDue()`，所以哪条先到都能落地（幂等）。
- 「资源」不是客户端算的：矿行的 `aGas` 就是顶部 `资源：x/3000` 的分子，
  服务端按 `kKarosGasPerSecond = 50`（60 s 采满一矿）随时间累加。

### 10.2 坑一：`fly` 字节是飞机模板 id，不是「飞行中」

`PM_Carlos_Player::updatePart` 把 `u8 fly` 写进 +0x90，而 +0x90 就是
`getFly()`；`PM_NodeKarosAirCraft::setData` 拿它去
`PM_KarosManager::getAirCraftTempleteByID(fly)` 查 `xml/item/megaaircraft.xml`
（Id 1 滑翔机 speed 60、2 直升机 78、3 巡洋舰 96……）。切片 3 把 `fly` 当
0/1 的布尔发，于是模板查出来是 0，紧接着
`PM_NodeKarosAirCraft::setTemplete` 解引用空模板 —— 真机堆栈：

```
F libc  : Fatal signal 11 (SIGSEGV), code 1 (SEGV_MAPERR), fault addr 0x28
F DEBUG :   #00 PM_NodeKarosAirCraft::setTemplete+568
F DEBUG :   #01 PM_NodeKarosAirCraft::setData+312
F DEBUG :   #02 PM_LayerKarosMain::init+1140
```

「在飞」这个概念根本不在这一帧里：客户端只比 `start != end` 与 `startSec`。
现在恒发 `kKarosAircraftId = 1`（滑翔机，正是飞机页显示的「使用中」）。

### 10.3 坑二：0x39e0 的 players 表必须包含自己

`PM_LayerKarosMain::init` 遍历 `PM_KarosManager+0xa0`（= 0x39e0 的 players）
为**每个**玩家建一个 `PM_NodeKarosAirCraft`，然后才用
`getMyPlayer()` 的 `roleID + serverID*1e10` 去 `getCraftByID` 把那架标成「我方」。
切片 3 发的是空表（当时注释还写着「没有第二个玩家」），于是矿画得出来、飞机画不出来：
0x39ec 里的 `upDatePlane()` 找不到节点，静默什么都不做。现在固定发 1 行——自己。

### 10.4 移动的时序（服务端）

`KarosPlaneState` 是**会话态**（不进 db）：`karos` 表只存 `sign / battles_used /
mine / mine_until`，位置每次进战场都从 A 点重生（0x39e0 也这么发）。

| 事件 | 服务端动作 |
|---|---|
| 0x39e6 收到 | 未报名 → status 3；否则 `target = 矿`、`arrive_at = now + ceil(距离/60)`（最少 2 s），回 status 0 + 推 0x39e5/0x39ec |
| 0x39e2 / 0x39ea 且已到点 | 飞机坐标贴到矿上、`at_mine` 置位、`aGas` 从此刻开始涨、`mine/mine_until = now+60` 落库 + 推 0x39e5/0x39ec |
| 0x39ea 且仍站着 | 只续 60 s 的占矿期（不重复落地） |
| 0x39f1 | 清 target/at_mine，飞机留在原地 |

`kKarosMineOwnSeconds = 60` 与打矿胜利共用同一列，所以「站着采集」和「打赢守军」
在客户端看来是同一种归属。

### 10.5 真机证据（2026-11-13 本轮）

`PM_LayerKarosMain` 重新渲染（HUD 倒计时 `00:28:37 后结束`、`资源 0/3000`、5 座矿），
发 0x39e6 到矿 3 之后等落地再发 0x39ea，第三座岛（阿努比斯）立刻出现：

- 青色**环形采集进度**（`PM_NodeResoucePoint` 用 `aGas/gas` 画）
- 右下角归属角标 `×01`（attackerNum）

``` 
[world] karos move role=1 mine=3 status=0 travel=6
[world] karos own mine role=1 mine=3 arrived=1 at=(400,360) gas=0
```

**未完成（已被 §11 补掉）**：本轮服务器修好 `fly` / players 表之后，模拟器上的客户端启动
变得不稳定（红包广告拦在 loading 场景前、连续两次 ANR），「我方飞机精灵出现在图上并真的
飞过去」这条**没有在本轮真机复现**，只有反编译 + 协议级断言支撑。

### 10.6 断言

- `vertical_slice.py`：28z（0x39e6 → status 0 + 0x39e5/0x39ec 两帧内容，含
  start/end 与 `fly == 1` 模板 id）、28z'（0x39e2 整帧 33B + 落地后 0x39ec 只剩矿行
  且 `owner` 是 1、占矿期 > 0）、28z''（0x39ea 轮询续期 + `aGas` 按 50/s 涨、
  `0x39f1` 停在原地）。**236 → 240 条 ×2**。
- `persistence_check.py` 阶段 43 加一条「飞过去 + 落地占矿」，并在重启断言里补
  「`karos.mine` 落库、但飞机本身从 A 点重生」。**173 → 174 条**。
- 新工具：`tools/frida_karos_war.py`（清 `PM_KarosManager+0x13c` 这个「提示已弹过」
  标志再调 `toShowTip`，让战场在第二次探测时也能开——客户端那个提层每次进程只弹一次，
  容器没打开时也会把标志置上，于是第二次就再也进不去）。

---

## 11. 切片 5：资源条真的会涨 + 客户端不吭声也能落地（2026-11-14，无 schema 变更）

切片 4 收尾的两张欠账都在这一刀补掉：真机「我方飞机精灵出现在图上并飞过去」，
以及「占矿之后顶上 `资源：x/3000` 一直停在 0」。前者只是复现，后者是真 bug。

### 11.1 欠账一：飞机精灵与飞行（真机已复现）

`m5_launch.sh` → `frida_goto_plane.py`（goFunction 0x2c4）→
`frida_karos_send.py --cmd 0x39d1 --then 0x39df` 之后，`PM_LayerKarosOpen` 自己弹、
自己发 0x39e4，`PM_LayerKarosMain` 落图；`frida_ui_text.py --nodes` 能读到
`PM_NodeKarosAirCraft tap=(398,1560)`。发一次 `--cmd 0x39e6 --body 03`，连拍里
飞机从 A 点出发、落到第三座岛（阿努比斯）的青色环里，岛下方出现
`58秒后将被我方驯化` 倒计时条（`ownSec`）。真机截图：
`artifacts/karos_plane_fly_20261114.png`（飞行中，带绿色虚线航迹）、
`artifacts/karos_hud_gas_20261114.png`（占矿后 `资源：650/3000`，飞机停在环里）。

### 11.2 欠账二：资源条不动 —— 客户端根本不轮询

`PM_LayerKarosMain::tikctime` 每一帧把 `PM_Carlos_Mine::getAGas()` 求和写进顶部
`资源：x/y`，矿对象就在 `PM_KarosManager+0xd0` 那个 `std::map<s8, PM_Carlos_Mine*>`
里（`getMineBy @0x14094c8` 走的就是它），而能让它变值的只有帧。飞机停在矿上之后，
客户端**一条命令都不发**：

- `cs_carlos_ownMine` 0x39ea 是 `PM_LayerKarosRab::onRabClick` 的点击，不是定时器
  （§10.1 写成「那个面板 3 s 一次的刷新轮询」是错的）；
- 心跳 0x271d 是 10 s 一次，而且 `QueuePush` 只在下一个请求回来时才冲刷。

所以服务端必须自己按秒推 0x39ec —— 这是本仓库第一个**真正异步**的推送（不再是
「挂在回包后面」）。

### 11.3 0x39ec 必须发整张盘（反编译逼出来的）

`PM_KarosManager::sc_carlos_update @0x14126b0` 开头就是
`CCArray::removeAllObjects(this+0x128)`（players）和 `(+0x130)`（mines），然后才把帧里
的行重新 `addObject`。切片 4 只发「我踩着的那座矿」，等于每次更新都把另外四座从
manager 的数组里摘掉；现在 0x39ec 统一走 `World::KarosUpdateBody()`：**我 + 五座矿**
（`KarosCollected` 只给真正踩着的那座记 aGas）。

### 11.4 客户端不吭声也能落地

`KarosArriveIfDue()` 原来只有 `cs_carlos_mine_detail` 0x39e2（客户端飞行动画结束时
`PM_NodeKarosAirCraft::ticktime` 发的）和 0x39ea 两个入口。战场 `endTime`（30 分钟）
一过，客户端的 tick 就停了：飞机画面上已经停在矿上，服务端却永远等不到落地，
`at_mine` 一直是 0。现在 `PushKarosCollectionTick()` 每秒钟自己调一次
`KarosArriveIfDue(role, now)`，到点就落地、开始采集，跟客户端发不发帧无关。

### 11.5 实现（三个文件，都是加法）

| 位置 | 内容 |
|---|---|
| `include/pkq/world.hpp` | `TimedPushWriter`（`bool(const std::vector<uint8_t>&)`）、`AttachTimedPush()`、`PushKarosCollectionTick()`、`KarosUpdateBody()`、`timed_pushes_`、`last_karos_push_` |
| `src/world.cpp` | tick 循环里按 **wall clock**（不是 tick 取模：模拟器满载时这台上循环跑不到 20 TPS）每秒调一次 `PushKarosCollectionTick()`；帧在 `mutex_` 里组、在锁外写 |
| `src/main.cpp` | 每条连接一把 `write_lock`（reply / pre-push / push / timed push 全走它，否则一帧会被两个 recv 线程拆开）；`WriteTimed()` 用 `MSG_DONTWAIT`，对端不读就**丢这一帧**，绝不把世界 tick 卡死 |

采集过期（`mine_until` 到点）也在同一个 tick 里处理：清 `at_mine` / `state.mine`，
再推一帧 owner 归零的整盘，客户端那条资源条和矿上的环自己回落。

### 11.6 断言与真机读数

- `tools/vertical_slice.py` **240 → 242 ×2**：28z 改成「整张盘」（五座矿、目标矿还没归属）、
  28z'''（不发请求、隔 2.5 s 收一次推送，`aGas` 必须涨）、
  28z''''（飞过去但**不发** 0x39e2，服务端自己落地 —— `move=0 ticks=2 owner=1`）。
- `tools/persistence_check.py` **174 → 175**：阶段 43 加「采集中的矿会被重新播报，
  `aGas` 持续涨」。
- 真机（`m5_launch.sh` → `frida_goto_plane.py` → `frida_karos_war.py` →
  `frida_karos_send.py --cmd 0x39e6 --body 01`）：

```
[world] karos move role=1 mine=1 status=0 travel=3
[world] karos arrive role=1 mine=1 at=(120,380)
[world] karos collect push role=1 mine=1 gas=500 expired=0      （每秒一条）
[world] karos collect push role=1 mine=1 gas=2950 expired=0
[world] karos collect push role=1 mine=1 gas=0 expired=1          （60 s 到点，归属清掉）
```

  同时段截图：`资源：0/3000` → `资源：650/3000` → `0/3000`；
  新工具 `tools/frida_karos_mines.py` 直接读 manager（不靠像素）：
  `{'targID': 1, 'owner': 1, 'attackerNum': 1, 'aGas': 500, 'ownSec': ...}`。
- HUD 那个数字本身也读下来了（`tools/frida_karos_hud.py`：发一次 0x39e6，然后每秒把
  `CCLabelTTF` 里含 `资源` / `x/3000` 的文本打出来；红包广告正好盖在 HUD 上，而且这台
  模拟器一次 `adb exec-out screencap` 要 40 s，像素根本卡不到）。这段时间客户端
  **一条帧都没发**：

```
t+0.2s ('0', '3000')      ← 还在飞
t+3.7s ('50', '3000')     ← 落地，第一条 0x39ec
t+4.6s ('100', '3000')
t+5.8s ('200', '3000')
...
t+13.1s ('550', '3000')
t+14.1s ('600', '3000')
```

  敌方那条始终是 `0/3000`，矿上的青色采集环同步在长；60 s 到点后回到 `0/3000`。

### 11.7 这轮踩到的两个环境坑

1. **空库会让客户端黑屏卡在 loading**：`data/pkq.db` 的 `role` 表 0 行时，
   `TK_SceneLoading` 的 idx 只能到 17（要 18），因为 `cs_item_bag` 在没有角色时走
   1 字节错误分支、0x2984 那条推送发不出去（`EnsureRoleBound` 找不到角色可绑）。
   补一个有角色的库之后 `m5_launch.sh` 立刻 `M5 PASS`。判据：`frida_ui_text.py`
   只看到 `TK_SceneLoading`，服务端日志里 `cs_role_info` 回 1 字节。
2. **战场只有 30 分钟**（`kKarosWarSeconds`）。窗口一过 `PM_LayerKarosMain` 的 tick 停了，
   客户端不会再有 0x39e2 / HUD 也不再重画，`toShowTip` 重开图层也拿不到新的 endTime
   （得先发 0x39df）。验飞行/采集最好在开图后 5 分钟内做完，否则冷启动重来。
3. `adb wait-for-device` 挂住 = 模拟器自己死了（本轮遇到一次）；
   `emulator -avd pkq -writable-system -no-snapshot -no-boot-anim -gpu swiftshader_indirect &`
   重启后 frida-server / `adb reverse` 要由 `m5_launch.sh` 重新装（它会自己判断）。


---

## 12. 切片 6：公会创建在原面板里真机闭环（2026-11-15，无代码变更）

§7 第 1 条留下来的唯一欠账是「创建页能开、输入框能输、提交没点通」。这一刀把它做完了：
**服务端一行代码没改**，问题全在真机那一侧。判据（`PLAN_B` §2 的 L2）是

> 主城 `公会` → `创建公会` → 输入名字 → `创建` → 服务端日志 + 库 + 客户端自己切进
> `公会大厅`；冷启动后还在。

### 12.1 两个卡点（都不是服务端）

1. **SDK 的红包浮层压在弹窗中央**。渠道 SDK 会往 `android.R.id.content` 上加一个原生
   `FrameLayout`（1080×2340 上 `[351,814]-[729,1539]`），里面只有一个可点视图
   `立即领取`。它盖住的正好是创建弹窗的名字框 `(540,1190)` 和 `创建` 按钮
   `(540,1406)`，所以点下去以为是「按钮没接」，其实点到了浮层。
   更坑的是点 `立即领取` 会拉起 `GameSliderBarActivityV2`（用户中心 webview）：
   用它的 `qg_btn_sliderbar_v2_close`（`(540,1069)`）关回来之后，客户端 socket 重连了
   但**不会再发 `cs_account_login`**，于是所有点击都不发包（`HANDOFF.md` §5 记录的坑）。
   现在有工具：`tools/frida_hide_sdk_popup.py`（对内容层那颗子视图
   `setVisibility(GONE)`，只在 UI 线程上做，不碰 cocos 节点）。

2. **名字被客户端敏感词表拦掉**。用 `PKQTEST` 试的时候 `onCreateClick` 进了
   `20000094`＝「名字含有敏感字符」分支，`cs_family_create` 一次都没发出去。
   词表是 `xml/dirtyword_new.xb`（AES 流，解出来 **292,393** 行），`test` 就在里面。
   换成 `pkqunion` 一次过。判据不必猜：真机 hook `FUN_0232a5e4`（text id 取文本的
   唯一入口）就能看到 `onCreateClick` 依次问 `PKQTEST` → `20000094`。
   **注意**：这不是服务端能修的，别为此改 `kFamilyCreateBadName`。

顺带排除了「按钮没接 CCB」这个假设：`assets/ccbfiles/gui_union_creat.ccbi` 的字符串表里
只有 `onCreateClick` / `onCloseClick` / `m_pUnionName` / `m_pNeedGold`，按钮选择器就是
`onCreateClick`（`@0x1e53f84`，`this` 是 `TK_LayerUnionCreate`，`param_1` 忽略），
往下走 `TK_UnionManager::cs_family_create @0x1f8fbac`。

### 12.2 坐标（1080×2340，本轮实测）

| 位置 | 坐标 | 备注 |
|---|---|---|
| 主城 `公会` 图标 | `(888,1722)` | **`(888,1746)` 点不到**，判定带在 1700–1740 之间；`(905,1747)` 也无效 |
| 加入公会页 `创建公会` | `(123,395)` | `TK_LayerCreateUnionList` 左上角 |
| 创建页 名字输入框 | `(540,1190)` | 点开是原生的 `CCEditBox` 输入弹窗 |
| 创建页 `创建` | `(470,1400)` | 右半被「光环助手」浮标盖住，只能点左半 |
| 关闭 SDK 用户中心 | `(540,1069)` | `qg_btn_sliderbar_v2_close`，`uiautomator dump` 能查到 |

`frida_ui_text.py --nodes` 在这些面板里给的 tap 会整体偏（`公会` 它算成
`(889,1599)`，实际在 1722），**找坐标用截图 + `uiautomator dump`，不要信它的 y**。

### 12.3 真机读数

```
[world] family create role=1 guild=1 name=pkqunion pay=diamond
[net] session 48 cmd=0x33fb in=11B -> out=164B
```

- 库：`guild = (1, pkqunion, level 1, owner_role 1, owner_name vsh11106)`、
  `guild_member = (role 1, guild 1, vsh11106, title 1)`。
- 钱包：钻石 `18382 → 18082`（−300），金币 `2,614,615` 不动 —— 面板发的就是
  `payWithDiamond = true`，`/tmp/pkq_srv.log` 里 `pay=diamond` 与库对得上。
- 客户端：`sc_family_create` 的 status 0 分支会删掉等待框 → 建 `TK_LayerUnionCommand`
  → 然后自己发 `cs_family_worship_limit` 0x3443 / `cs_family_worship_info` 0x343e。
  日志里这两条出现，就是 status 0 被判过的证据（不需要截图也能断言）。
- 截图：`artifacts/guild_create_20261115.png` = `公会大厅` 全景（公告宣言、
  公会名 `pkqunion`、`成员：1/20`、`等级 0/72800`、本区/世界排名 `--`）。

### 12.4 持久化（冷启动 + 服务端重启）

`pkill -f "pkq-server --port 12381"` 再 `bash tools/m5_launch.sh`（约 2 分钟）之后，
**客户端加载时就自己发 0x3405**，服务端回：

```
[world] family info role=1 guild=1 name=pkqunion members=1 out=164B
```

再点主城 `公会` 直接进 `公会大厅`（不再是 `加入公会` 列表页），底部还是 `pkqunion` /
`成员：1/20`。这就是「`LoadGuilds` 从 `guild`/`guild_member` 读回来、`noUnion=0` 分支
活了」的直接证据。

### 12.5 断言

`vertical_slice` 加 **28r+**：创建前后各读一次 `cs_role_info` 的钻石（第 10 字段
`setGold`），断言 `after == before - 300` —— 面板发的是钻石支付，而以前的断言只看
回包行，钱包扣没扣没人管。**246 ×2**（真机这一刀本身没有服务端改动，`persistence_check`
仍是 178，阶段 42/43 已经覆盖创建 → 落库 → SIGKILL → 解散）。

### 12.6 这一刀之后仍未做（都不阻塞 L2）

- 捐献 / 申请审批 / 踢人 / 公会战：单机服没有第二个人，申请列表恒空（§8.3 不变）。
- 公会等级经验：`xml/union/union_level_exp` 只有 level 1 一行，所以 `等级 0/72800`
  永远不动；`公会科技` / `阿努比斯之门` / `最强公会赛` / `公会副本` / `公会商店`
  五个入口点击后都只有 stub 或空回包。
- 成员页：点左侧 `成员` 时客户端发的是 `cs_family_impeach_list` 0x344c（弹劾申请），
  没做；`0x3445` 本身已有真实现（28s）。

---

## 13. 切片 7：飞机升级与技能（B4，2026-12-19，schema v40）

§9.6 / §7 留下的最后两条是 `0x39d3 cs_carlos_plane_uplevel` 和
`0x3a08 cs_carlos_use_plane_skill`。这一刀把升级扣费、Type105 技能行和原面板交互一起落地。

### 13.1 协议定案

- **`0x39d3 → 0x39d4`**：请求空；`sc_carlos_plane_uplevel @0x140b460` 读 `ReadUINT8`，
  0 = 成功（`PM_LayerPlaneUpdate::onServerMsgRecv` 在成功时 `setPlaneLevel(getNextID())`），
  1 = 无下一级，2 = 材料不足。升级成本 = 当前 `xml/item/megaaircraft` 模板的
  `<updateneed>`：`20007` → `role->gold`、`20008` → `role->diamond`、其它 typeid → 背包；
  成功后 `karos.plane_level = nextid`。`Id1` 滑翔机 → `Id2` 直升机需 5,000,000 金币 +
  1,000 钻石，`speed` 60→78。
- **`0x3a08 → 0x3a09`**：`cs_carlos_use_plane_skill @0x1409894` 发 `u8 pos, u32 arg1,
  u32 arg2`；`sc_carlos_use_plane_skill @0x140998c` 读 `u8 status`，status 0 才继续读
  `u8 pos + u32 useTime`，`PM_NodePlaneSkillButton` 据此起 `tickTime` 进度圈/倒计时；
  拒绝只发 1B：1 未报名 / 2 无效槽 / 3 被动 / 4 冷却中。成功写
  `KarosPlaneState::skill_use_time[pos] = now + cd`；CD 是会话状态（重连清零，单机取舍）。
- **技能行来源**：`xml/item/item` Type 105 的 60 个道具 `23101..23415`（`月石隐形仪.Lv1`
  … `空间牢笼.Lv4`）无客户端使用 handler，服务端按背包推导：`level=(id/100)%10`、
  `family=id%100`（1..15），同族取最高级、按 family 升序、最多 4 槽，
  `skill_id = level*1000 + family`。`xml/airplane_skill/airplane_skill` 60 行取
  `skill_cd/passive`；`0x39e5` 行 9B `{u8 pos, u16 skill_id, u32 use_time, u16 cd}` 与
  `PM_Carlos_BaseSkill::update` 对齐。
- **联动**：`0x39e5/0x39e0` 的 `fly` 写模板 id（不能 0，否则 `setTemplete` 空指针），
  `speed` 写 `KarosAircraftSpeed(...) * 10`；`OnKarosMove` 用当前 speed 算飞行时间。
  `OnKarosInfo.plane` = `plane_level`。

### 13.2 catalog 与 schema v40

- `catalog.hpp/.cpp`：`AirplaneSkillProto` / `MegaAircraftCostProto` / `MegaAircraftProto`；
  `airplane_skills()` / `FindAirplaneSkill()` / `mega_aircraft()` / `FindMegaAircraft()`；
  `xml/airplane_skill/airplane_skill` 用 `ParseXmlRows(text,"skill")`，`xml/item/megaaircraft`
  先按 `<aircraft ...> ... </aircraft>` 切块再解析嵌套 `<updateneed><item .../>`。
  启动日志 `[catalog] 60 飞机 skills, 55 飞机 templates`。
- `domain.hpp`：`Role::KarosState::plane_level`（默认 1）。
- `repository.cpp`：`kSchemaVersion = 40`，v39→v40 用 `PRAGMA table_info(karos)` 幂等检查后
  `ALTER TABLE karos ADD COLUMN plane_level INTEGER NOT NULL DEFAULT 1`；
  `LoadKaros` 归一化 ≤0→1，`SaveKaros` 写 `?10`。

### 13.3 服务端实现

`world.hpp/world.cpp` 新增 `0x39D3/0x39D4`、`0x3A08/0x3A09`、`KarosAircraftSpeed`、
`KarosTravelSeconds(..., speed)`、`KarosSkillRow` / `KarosSkillRows`、
`OnKarosPlaneUplevel`、`OnKarosUsePlaneSkill`；`WriteCarlosPlayerPart` 写 `craft->id` 与
`speed*10`；`OnKarosInfo` 写 `plane_level`；`OnKarosSelf` 写真实技能 count + 行；
`HandleCommand` 加两个 case。成功/拒绝回包形状按 §13.1。

### 13.4 断言

- `tools/vertical_slice.py` B4 三组：`0x3a08` 成功（返回 `u8 0 + u8 pos + u32 useTime`）、
  冷却 4、被动 3、无效 2（后三者断言只 1B）、`0x39e5` 回显 `use_time`；`0x39d3` 扣
  5,000,000 金币 + 1,000 钻石并切到 `plane=2 / fly=2 / speed=78`；新账号贫穷拒绝 status 2。
  总计 **303 ×2**（两个 fresh DB）。
- `tools/persistence_check.py` `SCHEMA_VERSION=40`，phase 51 在 SIGKILL 前后断言
  `plane_level=2`、技能行 1001、背包 23101 与钱包不变；另测删掉 `plane_level` 的 v38 库
  迁移到 v40（`role_flag` 创建、`plane_level` 列默认 1）。总计 **202**。
- build / `--self-test` / ctest 1/1 全绿。

### 13.5 真机证据（2026-12-19，arm64 AVD 1080×2340）

- 备份 `data/pkq.db` → `/tmp/pkq_b4_before.db`；升级前手塞 `23101/23102/23106` 各 1；
  重启 12381（pid 53887，日志 `/tmp/pkq_srv.log`，schema 40）；冷启动 `M5 PASS
  (error get=0)`。
- 升级：`frida_goto_plane.py --wait 5` 开原 `PM_LayerUnionPlaneSign` → 仓库/升级面板，
  点 `升级 (540,1915)` → `[world] karos plane uplevel role=1 status=0 plane=2 next=2
  gold=48236974 diamond=12780`、`cmd=0x39d3 in=0B -> out=1B`；面板变直升机，截图
  `artifacts/b4_plane_upgrade_before_20261219.png` / `b4_plane_upgraded_20261219.png`。
- 技能：`frida_karos_send.py --cmd 0x39df` → `inWar=1`、`--cmd 0x39e4` 收 `0x39e5 out=89B`
  （`plane=2 skills=3`），`PM_LayerKarosMain` 画出三个 `PM_NodePlaneSkillButton`
  （1001/1002/1006，`等级:1`）。真实按钮中心约 `(999,1450/1590/1730)`；点第二槽
  `(999,1560)` → `cs_carlos_use_plane_skill` → `[world] karos use plane skill role=1 pos=2
  args=0/0 status=0 useTime=1797662677`、`cmd=0x3a08 in=9B -> out=6B`，按钮灰化显示 240s
  倒计时/进度圈；截图 `artifacts/b4_skill_used_20261219.png`。Frida probe 仅观测
  `ccTouchBegan/itemForTouch/ccTouchEnded/cs_carlos_use_plane_skill`，无伪造回包。
- DB 终态：schema v40；role1 `gold=48236974/diamond=12780/energy=180/coin_buy_times=2`；
  `karos.plane_level=2`；道具 23101/23102/23106 各 1；`libgame_fix28.so` md5 未变
  （`91bfbc53519fe128f5caaf21659719cc`）。

### 13.6 未做（B4 尾已补三项相邻命令，见 §14；装配/改装见 §15）

`airport_nature` 表数值全 0，已解析但未参与属性计算；`plane_equip_sign` 仅用于
槽位图标与客户端保护；技能冷却原为会话状态，已在 §16 改为 `plane_skill_cd`
持久化（v43）。

---

## 14. B4 尾：选飞机 / 解锁 / 特殊飞机状态（2026-12-19，schema v41）

### 14.1 反编译帧形状与字段

- `cs_carlos_plane_select 0x3a06` 请求 `{u8 planeID}` → `sc_carlos_plane_select 0x3a07
  {u8 status}`（0 = 生效/客户端静默，1 = 拒绝 toast）；`ResponseCommandFor` 显式
  `0x3A06→0x3A07`。
- `cs_carlos_plane_change_plane 0x3a31` 请求 `{u64 itemUID}`（客户端取背包第 1 行 UID）→
  `sc_carlos_plane_change_plane 0x3a32 {u8 status}`：1 成功（解锁动画后接着发 `0x3a06`），
  2 无该道具，3 未知钥匙，4 已拥有。`xml/item/megaaircraft` 中钥匙行：`limit==1` 是
  限时（叠加 7 天），`limit==0`（含 `20054/20085` 等）与 `limit==2`（`21040/21041/
  20055`）均按永久（`valid_time=-1`）。`20007/20008` 为金币/钻石升级行，匹配钥匙时
  跳过；模板 `id < 7` 不参与钥匙匹配。
- `0x3a33` server→client：`{u16 n, n×{u8 planeID, u32 validTime}, u8 specialDisplayType}`；
  `validTime=-1` 永久；空表 3B、1 条 8B。`PM_KarosManager` `+0x140` 存 `std::map<signed
  char,int>`（id→validTime），`+0x210` 存特殊展示飞机；`PM_LayerUnionPlaneSign::
  onActiviteClick` 用 `limit` 分流「永久期限」/「7日体验」，`onLimitActiviteClick`
  发 `0x3a31`。

### 14.2 schema v41 与服务端

- `KarosState` 新增 `std::map<uint16_t,int64_t> plane_valid` 与
  `uint8_t special_display_type`；`world.hpp` 新增 `kCmdKarosPlaneSelect 0x3A06` /
  `kSc 0x3A07` / `kCmdKarosPlaneChange 0x3A31` / `kSc 0x3A32` / `kScKarosPlaneState
  0x3A33` 与状态/期限常量，以及 `OnKarosPlaneSelect` / `OnKarosPlaneChange` /
  `PushKarosPlaneState`。
- `repository.cpp` schema **v41**：`karos` 加 `special_display_type INTEGER NOT NULL
  DEFAULT 0`；新增 `karos_plane(role_id, plane_id, valid_time, PRIMARY KEY(role_id,
  plane_id))`；v40→v41 幂等迁移；`LoadKaros`/`SaveKaros` 读取/写入两处。
- `OnKarosPlaneSelect` 校验 `plane_id` 为当前 `plane_level` 或已解锁未过期项目后写
  `special_display_type` 并回 `0x3a07`；`OnKarosPlaneChange` 找背包道具 key（跳过
  20007/20008 与 id<7）→ 重复检查 → 限时叠加 7 天或永久 `-1` → 扣道具、`SaveRole`、
  回 `0x3a32` + `PushKarosPlaneState`；`PushKarosPlaneState` 清理过期/无模板行并推送
  `0x3a33`，`OnKarosInfo` 末尾刷新。
- `protocol.yaml` `cs_carlos_plane_select` / `cs_carlos_plane_change_plane` 的
  `response_fields` 改 `['ReadUINT8']`。

### 14.3 断言与真机验收

- 断言：`vertical_slice` 新增 B4 尾 7 项 tail_checks（7 天/永久/已拥有/未知钥匙/选飞机/
  状态推送/重连后仍解锁），总计 **309 ×2**（两个 fresh DB）；`persistence_check`
  `SCHEMA_VERSION=41` + phase 51b + v38→v41 迁移，总计 **208**；build / `--self-test` /
  ctest 1/1 全绿。
- 真机（arm64 AVD 1080×2340，原 `PM_LayerUnionPlaneSign`，无 Frida 伪造回包/删节点）：
  临时 seed `role.level=40`、`karos.plane_level=6`、钥匙 `20085/20093/21040/20054` 各 1；
  `frida_goto_plane.py --wait 4` 打开面板 → 点顶页签 `(326,369)` 切飞机页 → 左列上滚 →
  点 id 11 图标 `(94,1931)` 发 `0x3a06 in=1B -> out=1B`、`moveSelect plane=11`；
  点 `7日体验 (906,1830)` 发 `0x3a31 in=8B -> out=1B`，日志
  `karos plane change role=1 uid=20093 item=20093 plane=11 status=1 valid=1798292237`
  + 自动 `0x3a06` + `push cmd=0x3a33 out=8B`；点 `永久期限 (906,1687)` 发 `0x3a31`，
  日志 `uid=20085 item=20085 plane=11 status=1 valid=-1`，面板显示驾驶中。
  截图 `artifacts/b4tail_sel11_ui_20261219.png`、`b4tail_scrolled_target_20261219.png`、
  `b4tail_7d_unlock_20261219.png`、`b4tail_perm_unlock_20261219.png`。
- 验收后停服清 `-wal/-shm` 并从 `/tmp/pkq_b4tail_before.db` 恢复设备库，重启后迁移到
  schema v41；终态 role 1 `level=1/exp=0/role_rank=1/gold=48236974/diamond=12780/
  energy=180/coin_buy_times=2`、`karos.plane_level=2/special_display_type=0`、
  `karos_plane` 空、无临时钥匙；`build/libgame_fix28.so` md5 未变
  `91bfbc53519fe128f5caaf21659719cc`。


---

## 15. B4 尾 2：飞机装配 / 改装（2026-12-19，schema v42）

### 15.1 反编译帧形状与字段

- `cs_plane_equip 0x5b05`：请求 `{u16 planeID, u16 slot, u64 itemUID, u16 oldPlaneID}`
  （scanner 原先只认出前三个类型；客户端 `PM_NodePlaneEquipSlot`/`onControlButton3`
  实际发 `u16 oldPlaneID`，`protocol.yaml` 已补 `['unsigned int','unsigned int',
  'unsigned long','unsigned short']`）。`sc_plane_equip 0x5b06`：`u8 status`，成功
  status=0 追加 `{u16 planeID, u16 slot, u64 itemUID}`（13B）。
- `cs_plane_down_equip 0x5b07`：`{u16 planeID, u16 slot}` → `sc_plane_down_equip 0x5b08`
  `{u8 status}` + 成功时 `{u16 planeID,u16 slot,u64 itemUID}`（13B）。
- `cs_plane_equip_info 0x5b0b`：空请求 → `sc_plane_equip_info 0x5b0c`
  `{u16 n, n×{u16 planeID, u16 slots, slots×{u8 slot,u8 state,u64 itemUID}}}`；本服
  每模板固定 4 槽、`state=1`，未装备 uid=0；只下发有 `plane_equip_sign` 行的模板
  6..55（50×44+2=2202B）。
- `cs_plane_equip_compose_batch 0x5b0d`：`{u8 mode, u64 itemUID}` →
  `sc_plane_equip_compose_batch 0x5b0e {u8 status}`：0 成功 / 2 金币不足 / 3 非法 /
  4 数量不足。mode 0 将选中道具 5 份合成为 `itemID+100`；mode 1 按选中项 `Star/SubStar`
  分组所有未装备且 `count>=5` 的 Type-105 栈，每组 `count/5` 组。
- `cs_plane_item_equip 0x5b09`：空请求 → `sc_plane_item_equip 0x5b0a`，与 `sc_item_equip`
  同布局（`u16 count + count×EquipRecord`）。`TK_SceneLoading::initDataOnFrame` 在
  `cs_item_equip` 后调用以避免漏掉飞机装备槽位；`ItemManager::onServerMsgRecv` 的
  `0x5b0a` 直接走 `sc_item_equip`，故服务端从 `plane_equip` 过滤有效行，输出
  `uid/itemID=item_id`、`pos=slot`、`ger_id=0`（planeID 由 `0x5b0c` 写入）。实现在
  M41 切片 22（`M41_ITEM_EQUIP.md` §27），无 schema 改动。
- 客户端入口：`PM_NodePlaneEquipSlot::onButtonClick1` 打开
  `PM_LayerPlaneEquipList`；`PM_LayerUnionPlaneSign::refreshPlaneEquip` 按
  `currentPlaneID`（`special_display_type` 或 `plane_level`）读 4 槽；`0x5b0c` 在加载时
  `TK_SceneLoading::initDataOnFrame` 与 `cs_plane_equip_info` 触发。
- **真机发现的客户端崩溃**：`PM_NodePlaneEquipUnit::setData` 对有装备的槽位用
  `ItemData::getItemPlaneID()` 查 `plane_equip_sign` 的 `plane_icon`，并直接把可能为
  NULL 的字符串传给 `NSGameHelper::createSpriteFrame`（`strnlen` 空指针 SIGSEGV）。
  表行只有 6..55，故服务端不得对 1..5 模板下发槽位或接受装备；`WritePlaneEquipInfo`、
  `OnPlaneEquip`、`OnPlaneDownEquip`、`OnPlaneEquipInfo` 均加 `FindPlaneEquipSign`
  守卫，`vertical_slice` 断言 plane 2 拒绝且 info 不含 1..5。

### 15.2 schema v42 与服务端

- `catalog`：新增 `AirportNatureProto`（id + 12 对 attrtype/attrvalue）、
  `PlaneEquipSignProto`、`PlaneEquipCombineProto`（`item_id, coin_use`）与容器/查找器；
  `ParseTsv` 解析三表（`airport_nature` 55 行、`plane_equip_sign` 50 行 6..55、
  `plane_equip_combine` 24 行：231xx→100000、232xx→500000、233xx→1000000；combine 末
  字节 U+FFFD 用 `strtoul` 数字前缀截断）。`ItemProto` 补 `sub_star`（mode 1 分组）。
- `KarosState` 新增 `std::map<std::pair<uint16_t,uint8_t>, uint32_t> plane_equip`
  （槽 1..4，值 Type-105 道具 id，MVP uid=itemID）。
- `repository.cpp` schema **v42**：`CREATE TABLE IF NOT EXISTS plane_equip(role_id,
  plane_id, slot, item_id, PRIMARY KEY(role_id, plane_id, slot))`；v41→v42 幂等迁移；
  `LoadKaros`/`SaveKaros` 读写（`SaveKaros` 先清空 role 行再写）。
- `world.cpp`：`OnPlaneEquipInfo` 清理已不在背包/无模板/无 sign 行的行后回 `0x5b0c`；
  `OnPlaneEquip` 校验槽 1..4、sign 行、道具 Type105、同一槽幂等、先移除该道具其他槽，
  `SaveRole`，成功回 `0x5b06` 并在前 `pre-push 0x5b0c`；`OnPlaneDownEquip` 空槽也成功、
  有改动时 `SaveRole` + `pre-push 0x5b0c`；`OnPlaneEquipComposeBatch` 按 combine 表扣
  `coin_use×groups`，`ConsumeItem` + `GrantRewards`（type=1）+ `SaveRole` +
  `pre-push` `0x297b/0x2975/0x2976` 与钱包推送。`ResponseCommandFor` 显式映射
  `0x5B05→0x5B06`、`0x5B07→0x5B08`、`0x5B0B→0x5B0C`、`0x5B0D→0x5B0E`，
  `--self-test` 加 4 条断言。

### 15.3 断言与真机验收

- `vertical_slice` B4 tail 2：`read_plane_equip_info` 覆盖 50 模板×4 槽初始形状、
  equip/move/同槽幂等/坏槽/坏道具/plane 2 拒绝、已装备不可合成、down、mode 0 单合、
  mode 1 双组合成、重复合成 status 4、重连保留、贫穷账号 status 2；总计 **310 ×2**。
- `persistence_check` `SCHEMA_VERSION=42`：phase 51c（equip 23201 到 (6,2) + 合成 23301，
  校验 `plane_equip`/背包/金币与推送，SIGKILL 重启后保持）+ v38→v42 迁移断言
  （`plane_equip` 表存在且 0 行），总计 **209**。
- arm64 真机（AVD 1080×2340，无 Frida 伪造回包/删节点）：备份设备库后临时 seed
  `karos.plane_level=6` 与 23201×5/23202×5/23203×1；`m5_launch.sh` 冷启动
  `M5 PASS (error get=0)` → `frida_goto_plane.py` 打开原 `PM_LayerUnionPlaneSign`（时光机
  面板绘 4 槽）→ 点左上槽 `(190,1610)` 开原 `PM_LayerPlaneEquipList` → 点卡 `(480,400)`
  选 23201 → 点装备 `(962,2006)` 收 `0x5b05 in=14B -> out=13B` + `pre-push 0x5b0c`，
  槽位绘制道具图标（`artifacts/b4tail2_equipped_20261219.png`）→ 再开槽点卸下
  `(962,2006)` 收 `0x5b07 in=4B -> out=13B`，槽位回空 → 选 23202 点单合 `(523,2149)` 收
  `0x5b0d in=9B -> out=1B`，日志 `plane compose role=1 mode=0 item=23202 groups=1
  cost=500000 status=0`，DB 23202 消失、23302=1、金币 -500,000。截图
  `artifacts/b4tail2_slots_20261219.png`、`b4tail2_equip_list_20261219.png`、
  `b4tail2_compose_after_20261219.png` 等。MVP 把同 itemID 堆成单个 ItemData，原 UI
  “闲置数量/最大消耗”按 ItemData 行数算（1/0），故“批量合成”按钮不发包；mode 1 由
  `vertical_slice` / `persistence_check` 协议断言覆盖（后续 §16 已按份拆行修复）。
- 验收后停 12381、删 `-wal/-shm`，从 `/tmp/pkq_planetest_before.db` 恢复并重启迁移到
  v42；终态 role1 `level=1 exp=0 role_rank=1 gold=48236974 diamond=12780 energy=180
  coin_buy_times=2`、`karos.plane_level=2 special_display_type=0`、`plane_equip` 0 行、
  无临时 Type105 道具；`build/libgame_fix28.so` md5 未变。


---

## 16. B4 尾 3：技能冷却持久化 / 战场剩余命令 / Type-105 拆行（2026-12-20，schema v43）

### 16.1 技能冷却跨重连（schema v43）

- `KarosState` 新增 `std::map<uint16_t,uint32_t> plane_skill_cd`（key 是 `skill_id`，
  不是槽位 `pos`：Type-105 解锁顺序/最高等级变化时不会把冷却串到别的技能）。
  `KarosPlaneState::skill_use_time` 删除。
- `KarosSkillRows` 读取时清理 `use_time <= now` 的过期项并置 `karos_dirty`；
  `PushKarosSelf` / `OnKarosSelf` 写真实技能行并在 dirty 时 `SaveRole`；
  `OnKarosUsePlaneSkill` 成功后写 `plane_skill_cd[row->skill_id] = use_time`、
  `karos_dirty = true`、立即 `SaveRole`，冷却判断改用 `row->use_time > now`。
- `repository.cpp` schema **v43**：新建 `plane_skill_cd(role_id, skill_id, use_time,
  PRIMARY KEY(role_id, skill_id))`（v42→v43 幂等）；`LoadKaros`/`SaveKaros` 读写
  （保存先按 role 清空再插入）。`M7_PERSISTENCE.md` 已补表行与迁移段。
- 断言：`persistence_check` `SCHEMA_VERSION=43` + phase 51d（0x3a08 成功 → 再次请求
  status 4 → `0x39e5` use_time 与 DB `plane_skill_cd` 一致 → SIGKILL 重启后 `0x39e5`
  保持、再次请求仍 status 4）+ v38→v43 迁移，总计 **210**。
- arm64 真机：装备/背包有 `23202×5` 时点技能按钮 `(994,1640)` 发
  `0x3a08 in=9B -> out=6B`（`pos=2 status=0 useTime=...`）、`(994,1786)` 发
  `pos=1 status=0 useTime=...`，DB 落 `plane_skill_cd`（1001/2002）；停 12381 重启服务端
  + `m5_launch.sh` 冷启动后，`0x39e4 -> 0x39e5 out=89B` 读回冷却，冷却期内点技能按钮
  客户端不再发 `0x3a08`，到期后再点 `(994,1786)` 发 `status=0 useTime=1797698010`
  并更新 DB。

### 16.2 B4 尾 3 七个命令

| 命令 | 请求 | 应答 | 服务端行为 |
|---|---|---|---|
| `0x39ED cs_carlos_role_dtl` | `u32 roleID, u32 serverID` | `0x39EE` 4×`u16 0`（8B） | 当前只发空成员/技能计数，原 `PM_LayerKarosPlayerReport` 可打开并显示 `vsh11106[1区-1]` |
| `0x39EF cs_carlos_replay` | `u64 uid` | `0x39F0 u8 status` | 回 `2`（不可用）；调用方只在 `TK_SceneGame::rePlay`，战场层无入口 |
| `0x39F6 cs_carlos_talk` | `string`（`SerBuffer::Write` 的 u16 长度前缀） | `0x39FB` `PM_Carlos_Talk{u32 roleID,string name,string text,u8 ext}` | 以 `in->ReadString` 解出文本，入内存 ring（50 行），回显并广播其它已登录会话；`ResponseCommandFor` 显式 `0x39F6→0x39FB` |
| `0x39F7 cs_carlos_get_talk` | 空 | `0x39F8 u16 n + n×PM_Carlos_Talk` | 返回当前 ring；登录加载链与聊天面板读取 |
| `0x39F9 cs_carlos_get_rank` | 空 | `0x39FA u16 n + n×PM_Carlos_Rank_Dtl{u32 roleID,u32 serverID,u16 level,u16 get,u16 score,u16 kill,string name,u8 type}` | 当前角色排行（最多 20 行 + 自己一行，`serverID=1`、`score=min(damage,0xFFFF)`、`get/kill/type=0`） |
| `0x39FD cs_carlos_reborn` | 空 | `0x39FE u8 status` | 已报名返回 `1`，否则 `0`（`kKarosRebornOk/Rejected`） |
| `0x3A04 cs_carlos_season_info` | 空 | `0x3A05 u8 status(1) + u32 endTime` | 本季末（本地季度起点次日 0 点，`KarosSeasonEndUnix`） |

- `frame.hpp` `ResponseCommandFor` 新增 7 个 case（含非相邻 `0x39F6→0x39FB`），
  `--self-test` 新增 7 条映射断言。
- `vertical_slice.py` 新增 B4 tail 3 断言段：read_karos_talk_row/read_karos_rank_dtl_row、
  `0x39f6` 回显 `{"role_id":..., "name":..., "text":"tail3 hello","ext":0}`、`0x39f7`
  行数 +1 且末行相同、`0x3a04` endTime 落在 now+1..now+370 天、`0x39f9` 含自己且
  serverID=1、`0x39ed` 8 个零字节、`0x39ef` `b"\x02"`、`0x39fd` `b"\x01"`；
  两个 fresh DB 各 **311** `ALL CHECKS PASSED`。
- 真机踩坑：客户端 `PM_KarosManager::cs_carlos_talk` 用 `SerBuffer::Write(buf,strlen)`
  写字符串，即请求体是 `u16 长度 + 文本`，不是裸字节；首版按裸字节解析导致行里混入
  `0x00 0x07` 而不显示。改为 `in->ReadString` 后 UI 正常显示
  `vsh11106：*ai*3hi`（`t/l` 被客户端 `TK_DirtyWordsCheck::replaceDirtys` 替成 `*`）。

### 16.3 Type-105 背包拆行 + 全量刷新

- 根因：`PM_LayerPlaneEquipList::onResetWnd` 按背包 CCArray 中同 itemID 行数计算
  `闲置数量/最大消耗`；MVP 原先把同 itemID 堆成单个 ItemData（number=5），面板显示
  1/0 且“批量合成”按钮禁用（mode 1 协议断言能过但原 UI 点不到）。
- 修法：`WriteItemBag` 对 Type-105 每份输出一行 `count=1`（0 号保留 legacy uid
  `==item_id`，其余 `PlaneCopyUid = 0x100000000 | item_id<<16 | i`，上限 500 行）；
  `ResolvePlaneItemUid` 在装备/合成/卸下还原 itemID；`PushItems`/`PushItemCounts` 遇
  Type-105 降级为 `PushBagRefresh`（`0x2984 sc_item_bag` 全量刷新），合成成功
  `PushBagRefresh(..., pre_push=true)` 只发一帧 `0x2984`、不再发 `0x2976`；
  `OnPlaneEquip`/`OnPlaneEquipComposeBatch` 用 `ResolvePlaneItemUid`。
- 断言：`vertical_slice` B4 tail 2 新增 `split_rows`（5 份 → 5 行 count=1、uid 唯一、
  首行 uid==itemID）与 `comp0_refresh`（合成只 1 帧 `0x2984`、新背包含目标且无
  `0x2976`）；所有旧断言仍绿。

### 16.4 arm64 原 UI 验收（2026-12-20，AVD 1080×2340）

- 备份 `/tmp/pkq_b4tail3_before.db`；临时 seed `karos.plane_level=6`、`role.level=40`、
  `item 23202×5`，12381 迁移到 v43，冷启动 `m5_launch.sh` → `M5 PASS (error get=0)`。
- **Type-105 拆行/批量合成**：`frida_goto_plane.py --wait 4` 打开原
  `PM_LayerUnionPlaneSign`，点槽 `(190,1610)` 开 `PM_LayerPlaneEquipList`：显示
  `能量防御盾.Lv2`、`闲置数量：5`、`已装备数量：0`、`单次消耗：500.00千`、`最大消耗：500.00千`，
  “合成/批量合成”均可点（`artifacts/b4tail3_type105_split_20261219.png`）。点批量合成
  `(962,2149)` → `plane compose role=1 mode=1 item=23202 groups=1 cost=500000 status=0`、
  `0x5b0d in=9B -> out=1B`，只收一帧 `pre-push cmd=0x2984 out=1754B`（无 `0x2976`）；
  DB `23302=1`、金币 `47736974`，面板刷新为 `能量防御盾.Lv3`
  （`artifacts/b4tail3_type105_batch_after_20261219.png`）。
- **战场/聊天/战绩/详情**：顶页签 `(354,362)` 切卡洛斯，`PM_LayerKarosSign` 显示
  `剩余次数:3` 与 `本赛季结束倒计时`（`artifacts/b4tail3_karos_sign_20261220.png`）；
  点进入战场 `(540,1950)` 打开 `PM_LayerKarosMain`（5 矿点 + 飞机 + 倒计时 + 技能按钮，
  `0x39e4 -> 0x39e5 out=89B` 载入 3 条技能）。点聊天按钮 `(1045,1899)` 打开
  `PM_LayerKarosChat`（`团队聊天/战绩`、输入框、发送），点输入框 `(440,2093)` →
  `adb shell input text tail3hi` → `adb shell input keyevent 66` 提交关闭原生 EditText →
  点发送 `(931,2093)`：日志 `karos talk role=1 len=7 rows=1`、`0x39f6 in=9B -> out=24B`，
  原聊天行刷新出 `vsh11106：*ai*3hi`
  （`artifacts/b4tail3_karos_chat_sent_20261220.png`）。点战绩页签 `(295,352)` →
  `0x39f9 in=0B -> out=29B`、`karos get rank role=1 rows=1`，表格显示
  `vsh11106 / [1区-1] / 40 / 0 / 0 / 1143`
  （`artifacts/b4tail3_karos_rank_20261220.png`）。回战场点飞机中心 `(202,1331)` 展开菜单，
  再点左侧查看按钮 `(88,1330)` → `0x39ed in=8B -> out=8B`、`karos role dtl role=1
  target=1 server=1`，原 `PM_LayerKarosPlayerReport` 显示 `vsh11106[1区-1] /
  载具详情 / 载具成员 / 载具技能`（`artifacts/b4tail3_karos_player_report_20261220.png`）。
- **未在原 UI 触发的两条**：`0x39ef cs_carlos_replay` 只有 `TK_SceneGame::rePlay` 调用，
  战场层没有入口（协议断言覆盖）；`0x39fd cs_carlos_reborn` 的“立即复活”按钮在
  `rebornSec != 0` 时显示，本服玩家常活（`WriteCarlosPlayerPart` 写 `rebornSec=0`），
  原 UI 入口在本轮状态不可达（协议断言覆盖，未用 Frida 伪造/删节点）。
- 实测坐标写入 `tools/coords.json`（`karos_sign_panel`、`karos_war_panel`、
  `karos_chat_panel`、`karos_player_report`、`plane_equip_panel`）；
  `build/libgame_fix28.so` md5 仍 `91bfbc53519fe128f5caaf21659719cc`。
- 验收后停 12381、删 `-wal/-shm`，从 `/tmp/pkq_b4tail3_before.db` 恢复并重启迁移到
  v43；终态 role1 `level=1/exp=0/role_rank=1/gold=48236974/diamond=12780/energy=180`、
  `karos.plane_level=2/special_display_type=0`、`plane_equip`/`plane_skill_cd` 0 行、
  Type-105 仅 23101/23102/23106 各 1。
