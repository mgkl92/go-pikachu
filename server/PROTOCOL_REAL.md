# 真实协议字段（反编译证据）

来源：`libgame_arm64.so`（`2f434197…`）的 `sc_*` 响应解析函数，Ghidra 12.1.4 反编译。
所有序列都是 **`SerBuffer::Read*` 调用顺序**，即服务端必须按此顺序写。

> 约定：`u8/u16/u32/u64` 均为大端；`str` = `[u16 长度][字节]`（`SerBuffer::ReadString`）。

## 总览

| cmd | 响应函数 | 字段序列（前缀） |
|---|---|---|
| `0x2711` | `TK_LayerFirstLogin::sc_account_login` | `u16 code`, `u8 flag1`, `u8 flag2`, `u8 flag3`… |
| `0x2775` | `TK_RoleData::sc_role_info` | `u32 uid`, `str name`, `u8 sex`, `str desc`, `u32`, `u16 level`, `u64`×3（经验/金币/徽章）, `u32`（钻石）, … 共 62 字段，见「追加四」 |
| `0x28a1` | `TK_GerManager::sc_ger_info` | `u16 a`, `u16 b`, `u16 count`, 每只 `u64 uid` + `GerData::copyData` **16 字段 / 78 字节** |
| `0x28b0` | `TK_GerManager::sc_ger_detail` | `u64 uid`, `u16` |
| `0x27d9` | `PM_AbsolvedInterface::sc_battle_progress` | `u16`, `u16`, `u16`, `u16`, `u16`×3, `u8`, `u8` |
| `0x27db` | `PM_ChapterInterface::sc_battle_info` | `u8`, `u16`, … |
| `0x27de` | `TK_NetStructFight::sc_battle_challenge` | `u8`, `u16`, … |
| `0x27eb` | `PM_ChapterInterface::sc_battle_reset_dungeon` | `u8`, `u16` |
| `0x2969` | `ItemManager::sc_item_bag` | `u16`, `u16`, 每项结构 |
| `0x2979` | `ItemManager::sc_item_use` | `u8`, `u64`, `u32` |
| `0x300d` | 未找到 `sc_version` 符号 | 版本可能内联在登录流程里 |

## 逐条细节

### 0x2711 `cs_account_login`

```
ReadUINT16 -> code          // code == 1 才继续解析
ReadUINT8  -> flag1
ReadUINT8  -> flag2
ReadUINT8  -> flag3
（分支中另有 ReadUINT8 ×2）
```
即：`u16 code`（1 = 成功），随后若干 `u8` 标志位。**注意首个字段是 u16，不是 u8。**

### 0x2775 `cs_role_info`

```
ReadUINT32 -> uid
ReadString -> name
ReadUINT8  -> sex
ReadString -> description
ReadUINT32 -> (未命名)
ReadUINT16 -> level
ReadUINT64 ×3
ReadUINT32 ×3
ReadUINT8
ReadUINT32
ReadUINT16 ×2
ReadUINT32
ReadUINT16
ReadUINT32
ReadUINT16 ×2
ReadUINT8 ×6
ReadUINT16 ×4
ReadUINT8
ReadUINT32
ReadUINT16
ReadUINT64 ×3
…
ReadString ×2   （末尾）
```
共约 100 个字段 —— 这是完整的角色快照（货币、体力、VIP、任务进度、设置等都在里面）。
MVP 只实现前缀部分，其余留空/占位。

### 0x28a1 `cs_ger_info`

```
ReadUINT16 -> a
ReadUINT16 -> b
if (b <= a) {
  ReadUINT16 -> count
  repeat count:
    ReadUINT64 -> gerUID
    GerData::create(buf, true)   // -> GerData::copyData
}
```
`GerData::copyData` 的 **16** 个字段（2026-11-12 逐条沿成功路径重发，见「追加十四」）：

```
u64, u16, u16, u16, u64, u64, u128, u64, u64,
u16 (觉醒行) , u16 (伤害率行),
u32, u32, u8, u8, u64,
u16 (命格行)
```
（`u128` 是 `ReadUINT128`，通常用于大整数/哈希。）

### 0x28b0 `cs_ger_detail`

```
ReadUINT64 -> uid
ReadUINT16 -> ?
```
后续同样走 `GerData::copyData`。

### 0x27d9 `cs_battle_progress`

```
u16, u16, u16, u16, u16, u16, u16, u8, u8
```

### 0x27db `cs_battle_info` / 0x27de `cs_battle_challenge`

两者前缀都是 `u8, u16`，之后由嵌套结构继续（`TK_NetStructFight` 的 `sc_fight_*` 家族）。

### 0x27eb `cs_battle_reset_dungeon`

```
u8, u16
```

### 0x2969 `cs_item_bag`

```
u16, u16   // 之后是逐项结构
```

### 0x2979 `cs_item_use`

```
u8, u64, u32
```

## 对 MVP 的影响

1. **登录响应首字段是 `u16`**（我原实现用了 `u8`），已修正。
2. **角色快照约 100 字段**，MVP 只覆盖前缀 6 个（uid/name/sex/desc/u32/level），其余用占位。
3. **精灵结构 31 字段**，MVP 只写 6 个（uid/type/star/level/exp/name）。
4. **战斗相关命令都委派给嵌套结构**，需要继续追 `TK_NetStructFight::sc_fight_*` 才能完整还原；MVP 的 `battle_challenge` 用 `u8, u16` 前缀 + 自定义负载。

## 待继续

- `TK_NetStructFight` 的 15 个 `sc_fight_*` 方法（战斗报文完整结构）
- `GerData::copyData` 31 字段的语义（需结合 `GerData` 的 setter 交叉推断）
- ~~`sc_role_info` 字段语义~~ **已完成**：真实帧只有 62 个字段，见「追加四」

---

## 追加一：`GerData::copyData` 的字段（精灵结构）——**已被追加十四取代**

> **2026-11-12 更正**：下面这张表是从反编译文本里**线性扫** `Read*` 得到的，把失败路径
> 里重复的读也算进去了（`u128` 出现两次就是症状），所以列了 31 个字段 / 151 字节。
> 真实布局是 **16 个字段 / 空列表 78 字节**（含 uid 86），见「追加十四」。新区间
> `u16 u16` 之后全部错位 65 字节——只有一只精灵时看不出来，第二只就会解析成垃圾。

反编译 703 行，按 **GerData 内存偏移**排序（偏移单调 = 序列化顺序的最佳代理）：

| # | 偏移 | 类型 | 读取 | setter（推断语义） |
|---|---|---|---|---|
| 1 | `0x138` | `long` | `ReadUINT64` | `setGerID`（精灵唯一 ID） |
| 2 | `0x140` | `ushort` | `ReadUINT16` | `setGerTypeID`（模板 ID，对应 `general.gertypeid`） |
| 3 | `0x142` | `ushort` | `ReadUINT16` | `setGerQuallity`（品质/星级） |
| 4 | — | `ushort` | `ReadUINT16` | `setGerLevel`（等级） |
| 5 | `0x148` | `long` | `ReadUINT64` | `setGerAttack`（攻击） |
| 6 | `0x150` | `long` | `ReadUINT64` | （未命名，疑为防御/生命） |
| 7 | `0x158` | `uint128` | `ReadUINT128` | `setGerFightPower`（战力，128 位） |
| 8 | `0x168` | `long` | `ReadUINT64` | `setGerHpMax`（生命上限） |
| 9 | `0x170` | `long` | `ReadUINT64` | `setGerExp`（经验，64 位） |
| 10 | `0x180` | `uint` | `ReadUINT32` | `setGerProMean` |
| 11 | `0x1a4` | `uint` | `ReadUINT32` | — |
| 12 | `0x1b0` | `uint*` | `ReadUINT32` | 集合/映射（`getAwakeMap`） |
| 13 | `0x1b8` | — | `ReadUINT16` | `setGerIntelligenceLv`（智力等级） |
| 14 | `0x1c8` | — | `ReadUINT64` | `setGerIntelligenceExp`（智力经验） |
| 15+ | — | `u8/u16/u32` 混合 | 余 17 个 | `setType`/`setGeneralRate`/`setUniqueRate`/`setSkinID`/`setSpeed`/`setArtifactLevel` 等 |

> 说明：`uint128` 字段（战力）是 16 字节，序列化时按 `ReadUINT128` 读，客户端用 `uint128_t` 存。

## 追加二：战斗报文（`TK_NetStructFight`）

| 方法 | 行数 | 字段序列 |
|---|---|---|
| `sc_battle_challenge` | 111 | `u8`, `u16` → 之后交给 `structDatas` |
| `structDatas`（战斗主体） | 459 | `u16`, `u64`, `u16`, `u8`, `u64`, `u64`, `u64`, `u64`, `u16`, `u16`, `u8`, `u8`, `u8`, `u32`, `u64`, `u32`, `u8`×13 |
| `sc_fight_reward`（结算奖励） | 115 | `u16`, `u32`, `u32`, `u16`, `u8`, `u32`, `u8`, `u32`, `u16`, `u16`, `u16`, `u8`, `u16`, `u16`, `u16`, `u16`, `u16`, `u32` |
| `sc_fight_sore`（评分） | 12 | `u8` |
| `sc_explore_challenge_state` | 21 | `u8` |
| `sc_explore_challenge_encounter` | 90 | `u8`, `u16` |
| `sc_fight_request` | 33 | 无读取（这是**发送侧**构造函数，不是解析器） |

### 解读

- `structDatas` 的 `u16 + u64 + u16 + u8 + u64×4 + u16×2 + u8×3 + u32 + u64 + u32 + u8×13` 结构，
  前段像"回合数/时间戳/双方 UID/血量"，后段 `u8×13` 像"逐单位状态标记"。
- `sc_fight_reward` 的 18 个字段是**结算奖励**：经验、金币、道具 id/数量、升级标记等。
- 战斗是**服务端一次性下发整场录像**，客户端按 `structDatas` 回放 —— 与我们在 `FRAME_FORMAT.md`
  推断的"服务端权威 + 可重放"一致。

## 仍未还原

1. `structDatas` 里各字段的确切语义（需要交叉 `sc_fight_*` 的 setter，工作量约 1–2 小时）
2. ~~`sc_role_info` 剩余字段~~ **已完成**：62 字段全解，见「追加四」
3. `sc_item_bag` 的逐项结构（`u16, u16` 之后的元素布局）

---

## 追加三：`structDatas` 完整结构（战斗单位列表）

反编译 459 行，结构为 **`u16 数量` + 逐单位记录**：

```
u16 count                       // 战斗单位数（==1 时客户端打印 "only one fighter"）
repeat count:
  u64   0x00  fighter UID
  u16   0x08  type id（对应 general.gertypeid）
  u8    0x0c  level / camp
  u64   0x10  HP（代码里与 0 比较判断存活）
  u64   0x18  max HP
  u64   0x20  攻击
  u64   0x28  速度
  u16 → i32  0x30  位置/队伍
  u16 → i32  0x34  位置
  u8    0x38  状态
  u8    0x3a  状态
  u8    0x3b  状态
  u32   0x48  标记（值为 1 时归一化为 0）
  u64   0x40  附加数值
  u32   0x4c  标记副本
  u8 × 13     buff/技能状态位（部分写入 __ptr+0x19 / __ptr+0x10）
```

单个单位 0x60 字节。前 14 个字段是核心属性，后 14 个（u32 + 13×u8）是状态位图。

## 追加四：`sc_role_info` 全字段（62 个，权威顺序 + setter 偏移）

**这一节在 2026-11 被重写**。旧版（按函数地址线性扫 `Read*` 调用得到）把顺序搞错了：
`sc_role_info @0x1e38450` 的每个字段都是「读 → 成功则跳到函数尾部的 store 块 → store 完再
跳回下一条读」，线性扫描看到的是失败路径里的重复读，于是把金币推到第 7 位之后的某个位置，
最后拼出「93 字段」。用户侧可观察的后果就是顶栏金币/体力一直显示 0（等级在第 6 位、漂移之前，
所以看着是对的）。

正确的做法是**沿成功边遍历**（`cbnz w0,T` 走 T，`cbz w0,T` 走 fall-through），再把每个 store
块的期望函数指针（`adrp/ldr` 取的 GOT 项）按 `.rela.dyn` 的相对重定位 addend 对到
`dynsym` 上，得到 setter 名与目标偏移。结果：**62 个字段，读完即返回**。

| # | 类型 | setter | 偏移 | 语义 |
|---|---|---|---|---|
| 1 | u32 | `setUID` | +0x5c | 角色 UID |
| 2 | str | `setName` | — | 昵称 |
| 3 | u8 | `setSex` | +0x60 | 性别 |
| 4 | str | `setDescription` | — | 签名 |
| 5 | u32 | `setClan` | +0x64 | 公会 ID |
| 6 | u16 | `setLevel` | +0x68 | 等级 |
| 7 | u64 | `setEXP` | +0x70 | 经验 |
| 8 | u64 | `setCoin` | +0x78 | **金币**（`getCurrency` case 2） |
| 9 | u64 | `setReputation` | +0x80 | **徽章**（`getCurrency` case 3） |
| 10 | u32 | `setGold` | +0x88 | **钻石**（`getCurrency` case 1） |
| 11 | u32 | `setGoldBoune` | +0x8c | 钻石奖励 |
| 12 | u32 | `setGoldUsed` | +0x90 | 已消费钻石（`getCurrency` case 4 积分） |
| 13 | u8 | `setVipLevel` | +0xbc | VIP 等级（`sc_role_update_viplevel` 同源） |
| 14 | u32 | `setGoldPay` | +0xc0 | 付费额度 |
| 15 | u16 | `setEnergy` | +0xc4 | **体力**（`sc_role_update_energy` 第一个字段） |
| 16 | u16 | `setEnergyBuyTimes` | +0xc6 | 体力购买次数 |
| 17 | u32 | `setNextEnergyTime` | +0xdc | 下一点体力的**绝对**时间戳 |
| 18 | u16 | `setDiscoveryTimes` | +0xe0 | 探索次数 |
| 19 | u32 | `setNextDscvTime` | +0xe4 | 下次探索恢复 |
| 20 | u16 | `setPVPTimes` | +0xf0 | PVP 次数 |
| 21 | u16 | `setPlunderTimes` | +0xf2 | 掠夺次数 |
| 22 | u8 | `setRandomPVPTime` | +0xf4 | 随机 PVP 次数 |
| 23 | u8 | `setSinglePVPTime` | +0xf5 | 单挑次数 |
| 24 | u8 | `setTitle` | +0x107 | 称号 |
| 25 | u8 | `setEnCounterFreeNum` | +0x10c | 免费挑战次数 |
| 26 | u8 | — | +0x114 | 未命名 |
| 27 | u8 | — | +0x115 | 未命名 |
| 28 | u16 | `setDiscoveryBuyTimes` | +0xc8 | 探索购买次数 |
| 29 | u16 | `setPvpBuyTimes` | +0xca | PVP 购买次数 |
| 30 | u16 | `setPlunderBuyTimes` | +0xcc | 掠夺购买次数 |
| 31 | u16 | `setCoinBuyTimes` | +0xce | 金币购买次数 |
| 32 | u8 | `setWeiboCount` | +0x144 | 微博分享次数 |
| 33 | u32 | `setNextPvpcvTime` | +0xe8 | PVP 恢复时间 |
| 34 | u32 | `setNextPlundercvTime` | +0xec | 掠夺恢复时间 |
| 35 | u16 | `setChallengeGodTimes` | +0xf6 | 挑战神次数 |
| 36 | u16 | `setChallengePayTimes` | +0xf8 | 付费挑战次数 |
| 37 | u32 | — | — | 读了就丢 |
| 38 | u32 | `setHead` | +0x158 | 头像 ID |
| 39 | u32 | `setPayInfoId` | +0x160 | 付费档位 |
| 40 | u8 | （bool） | +0x15c | `setPveHasFailed` |
| 41 | u8 | — | 功能 207 对象 +0x30 | 不落 `TK_RoleData` |
| 42 | u32 | — | 功能 207 对象 +0x3c | 同上 |
| 43 | u32 | `setUnionCoin` | +0x94 | **公会货币**（`getCurrency` case 6） |
| 44 | u16 | `setTalentstudyBuyTimes` | +0x166 | 天赋研习购买 |
| 45 | u32 | `setResolveCoin` | +0x98 | **奥义结晶**（`getCurrency` case 9） |
| 46 | u32 | `setHonor` | +0x9c | 荣誉 |
| 47 | u32 | `setPvpPoint` | +0xa0 | PVP 积分 |
| 48 | u16 | `setTeamPkTimes` | +0x16e | 团队 PK 次数 |
| 49 | u16 | `setTeamPkBuyTimes` | +0x170 | 团队 PK 购买 |
| 50 | u32 | `setNextTeamPkTime` | +0x174 | 团队 PK 恢复 |
| 51 | u32 | `setHomelandPoint` | +0xb8 | 家园点数 |
| 52 | u16 | `setFirstGerID` | +0x1d8 | 首发精灵 |
| 53 | u32 | `setTicket` | +0x19c | 券 |
| 54 | u32 | `setFlyStone` | +0x1a0 | 飞行石 |
| 55 | u32 | `setRoleRank` | +0x1a4 | 角色排名 |
| 56 | u32 | `setsGoldTotalPaid` | +0x1c4 | 累计充值 |
| 57 | u8 | `setsvipLevel` | +0x1c8 | SVIP 等级 |
| 58 | u32 | `setPracticelandScore` | +0xa4 | 修炼场积分 |
| 59 | u32 | `setPetCoin` | +0xa8 | 宠物币 |
| 60 | u32 | `setTowerCoin` | +0xac | 爬塔币（**不是关卡进度**，旧注释错了） |
| 61 | u32 | `setLeagueCoin` | +0xb0 | 联赛币 |
| 62 | u32 | `setCandyCoin` | +0xb4 | 砸蛋积分 |

一条**反向**结论：`0x27CB`（`sc_role_base_config`，`{u8 体力上限, u8 探索上限}`）
虽然被 `TK_RoleData::C2 @0x1e37a4c` `registerResponseObject` 过，但客户端
**不会 dispatch 它**——frida 实测：推 0x2782 时 `sc_role_update_energy` 命中，
推 0x27CB 时 `sc_role_base_config @0x1e346f4` 不命中（本地
`SocketClient::testResponse` 注入也一样）。所以顶栏 `体力：%hd/%d` 的分母
（`TK_RoleData+0x100`）永远是 `TK_RoleData` 构造时那块未初始化内存，每次启动
不同（真机见过 41728 / 52528 / 53104）。服务端无解，只能用客户端补丁
（`patch_client_loading.py --m10` 在 `TK_RoleData::C2` 里写 120，真机已验
`120/120`）。

三个推论：

- **货币挨着经验**（7/8/9/10），不在帧尾。`TK_RoleData::getCurrency @0x1e2f7c8`
  的跳转表（`0x23fea60`）与这里一一对应，两处独立证据一致。
- `TK_RoleData+0xac` 是 `setTowerCoin`，不是「关卡进度」；`highest_stage` 只在
  `sc_account_login`（`WriteRoleSummary`）里下发。
- `nextEnergyTime` 是**绝对时间戳**：`TK_LayerRoleDetail::tick @0x1d40d04` 做
  `max(0, value - SocketClient::getServerTime())` 再拆成 mm:ss。体力满时发 0。

推送通道（`TK_RoleData::onServerMsgRecv @0x1e3bbd8` 的二分派发表）：

| cmd | handler | 包体 |
|---|---|---|
| 0x2776 | `sc_role_info` | 同本表 62 字段 |
| 0x2777 | `sc_role_update_list` | 列表 |
| 0x2778 | `sc_role_update_unioncoin` | 公会货币 |
| 0x277A | `sc_role_buy_energy` | 买体力应答 |
| 0x277B | `sc_role_update_level` | 等级 |
| 0x277D | `sc_role_update_coin` | `{u64 金币, u64 徽章}` |
| 0x277E | `sc_role_update_reputation` | `{u64 徽章}` |
| 0x277F | `sc_role_update_gold` | `{u32 钻石}` |
| 0x2780 | `sc_role_update_goldbonus` | 钻石奖励 |
| 0x2782 | `sc_role_update_energy` | `{u16 体力, u32 下一点绝对时间}` |
| 0x2784/85/87/8a/8b | pvp/plunder/singlepvp/encounter/weibo | 次数 |
| 0x27a2/0x27a5 | towercoin / leagueCoin | 塔币 / 联赛币 |
| 0x27b3 | `sc_role_update_ticket` | 券 |
| 0x27c0/0x27c3/0x27cb | practiceland / pvppoint / honor | 各自代币 |

## 追加十四：`GerData` 的 16 字段（权威，2026-11-12 重写）

旧版（上面「追加一」）是线性扫描的产物。正确做法同「追加四」：`GerData::copyData
@0x1fae0a8` 的每条 `Read*` 都是「读 → 成功则跳到函数尾部的 store 块 → store 完再跳回
下一条读」，所以只有沿成功边遍历到的 16 条才是线上的字段：

```
u64  gerID                    （sc_ger_info 自己读；copyData(buf,true) 跳过）
u16  gerTypeID     +0x140
u16  gerQuallity   +0x142
u16  gerLevel      +0x130
u64  gerAttack     +0x148
u64  gerHpMax      +0x150
u128 gerFightPower +0x158     （SerBuffer::ReadUINT128 先高 64 位）
u64  gerExp        +0x168
u64  gerProMean    +0x170
u16  觉醒行数  n  (+ n × {u8 slot, u32, u8, u16 m, m × u32})
u16  伤害率行数 n (+ n × {u8 type, u32 generalRate, u32 uniqueRate})
u32  skinID        +0x1a4
u32  speed         +0x180
u8   artifactLevel +0x184
u8   intelligenceLv +0x1a8
u64  intelligenceExp +0x1b0
u16  命格行数 n    (+ n × TK_ZItemAttribute::Read = {u8, u8, u32})
```

空列表时**78 字节**（含 uid 86）。旧实现写 151 字节：前 54 字节的偏移恰好相同
（所以等级/星级/攻击/生命/经验一直看着对），尾巴多 65 字节，**第二只精灵就会从第一只
的中段开始解析**。修好后真机两只精灵的 uid/type/star/level/intelLv/intelExp 全部与库
一致（`M18_GROWTH.md` §4.3）。

`artifactLevel` 必须 ≥ 1：0 会让布阵页拿 -1 去索引宝物表。

## 追加十五：`0x2900` / `0x2901` 资质（aptitude）

```
0x2900 cs_ger_up_intelligence
  u64 gerUID, u64 materialGerUID, u32 itemId

0x2901 sc_ger_up_intelligence   (TK_GerManager @0x1fa3070)
  u8  status       0 = 成功（和 0x28b7/0x28b9 的 1 = 成功相反）
  status == 0 时：u64 gerUID, u8 intelligenceLv, u64 intelligenceExp
```

模型与真机读数见 `M18_GROWTH.md` §4.2；`0x2903` 的行是
`{u8 slotIndex, u8 serverAttrId, u32 value}`，`serverAttrId` 走
`serverAttrToClientAttr`（攻击 = 2、生命 = 3）。

## 追加十六：`0x28be sc_ger_del`（删精灵帧）

```
u16 count, count × u64 gerUID     // TK_GerManager::sc_ger_del @0x1fad514
                                  // → removeGerByUID 每一条
```

`0x28B9`（升星）不需要它——`sc_ger_up_rank` 自己会 `removeGerByUID(material)`；
`0x2901` 需要，因为它只带 level/exp，祭品得单独通知（`PM_NodeGerIntelligence::
onServerMsgRecv` 用 `getGerDataByUID(副宠) == null` 来清空副宠格子）。

---

## 追加六：`GerData` 完整字段偏移表（getter/setter 反推）

反编译 36 个 getter + 29 个 setter，取它们访问的 `this + 0xNN` 偏移：

| 偏移 | 类型 | 字段 | 备注 |
|---|---|---|---|
| `0x018` | u64 | `onlineAttribute` | 在线属性快照 |
| `0x028` | map | `awakeMap` | 觉醒映射 |
| `0x060` | u16 | `templateStar` / `templateIsMirage` | 同偏移，模板信息 |
| `0x0b8` | map | `resetAwakeMap` | 重置觉醒 |
| `0x0e8` | map | `demageRateMap` | 伤害率映射 |
| `0x130` | u16 | `gerLevel` / `gerShowLevel` | 等级 |
| `0x138` | u64 | `gerID` | 唯一 ID |
| `0x140` | u16 | `gerTypeID` | 模板 ID |
| `0x142` | u16 | `gerQuallity` | 品质 |
| `0x148` | u64 | `gerAttack` | 攻击 |
| `0x150` | u64 | **`gerHpMax`** | 生命上限（不是防御） |
| `0x158` | u128 | `gerFightPower` | 战力 |
| `0x168` | u64 | `gerExp` | 经验 |
| `0x170` | u64 | `gerProMean` | 属性均值 |
| `0x180` | u32 | `speed` | 速度 |
| `0x186` | u16 | `breakLevel` | 突破等级 |
| `0x188` | u64 | `gerAttackOld` | 旧攻击 |
| `0x198` | u64 | `gerProMeanOld` | 旧属性均值 |
| `0x1a4` | u32 | `skinID` | 皮肤 |
| `0x1b0` | u64 | `gerIntelligenceExp` | 智力经验 |
| `0x1b8` | u64 | `gerEnormousExp` | 巨化经验 |
| `0x1c0` | u32 | `gerEnormousLevel` | 巨化等级 |

未定位偏移（写入嵌套容器）：`setArtifactLevel`、`setGerEnormousSkin`、`setGerHpMaxOld`、`setGerIntelligenceLv`、`setGerLieuPos`、`setGerPos`、`setGerRankMatchPos`、`setIsHomelandGer`、`setIsNew`、`setIsPhysics`、`setIsToChange`、`setReadyForSold`。

## 追加七：`sc_item_bag` / `sc_item_new` / `ItemData::ReadFromItemSteam`

```
sc_item_bag:   u16 a, u16 b        // b <= a 才继续；b == 1 表示清空背包后重发
sc_item_new:   u16 count
               每项: u64 itemUID, 然后 ReadFromItemSteam(param_2 = true，跳过重复的 UID)
```

`ItemData::ReadFromItemSteam` 的 18 字段（第 1 个在 `param_2=true` 时跳过）：

| # | 类型 | setter | 语义 |
|---|---|---|---|
| 1 | u64 | `setItemUID` | 物品唯一 ID（`sc_item_new` 里已单独读过） |
| 2 | u16 | `setItemID` | 物品模板 ID（对应 `xml/item/item` 的 Id） |
| 3 | u16 | `setItemLevel` | 物品等级 |
| 4 | u8 | `setItemRank` | 品阶 |
| 5 | u32 | `setItemNumber` | 数量 |
| 6 | u32 | `setItemRankOverTim` | 升阶时间戳 |
| 7 | u32 | — | 未命名 |
| 8-10 | u8 ×3 | — | 未命名 |
| 11 | u16 | `setItemUpStar` | 升星 |
| 12-14 | u16 ×3 | — | 未命名 |
| 15 | u64 | — | 未命名 |
| 16-17 | u16 ×2 | — | 未命名 |
| 18 | u64 | — | 未命名 |

**单个物品记录 = 1 + 17 = 18 个字段，约 43 字节。**

---

## 追加八：`GerData` 剩余 12 个偏移（补齐）

| 偏移 | 类型 | 字段 |
|---|---|---|
| `0x132` | u8 | `isNew` |
| `0x178` | u8 | `readyForSold` |
| `0x179` | u8 | `isHomelandGer` |
| `0x17a` | u16 | `gerPos`（返回指针 → Vec2 起点） |
| `0x17b` | u8 | `isToChange` |
| `0x17c` | u8 | `isPhysics` |
| `0x184` | u8 | `artifactLevel` |
| `0x1a0` | u8 | `gerLieuPos` |
| `0x1a1` | u8 | `gerRankMatchPos` |
| `0x1a8` | u8 | `gerIntelligenceLv` |
| `0x1c4` | u16 | `gerEnormousSkin` |
| — | — | `gerHpMaxOld` 的 setter 是空实现（编译期被优化掉） |

`GerData` 至此 **33 个字段全部定位**。

## 追加九：更正 —— `structDatas` 尾部不是 13 个固定字段

之前按平铺的 `Read*` 序列推测"后 14 个是状态位图"，**错了**。实际是**位压缩的 action 列表**：

```
u16 fighterCount
  per fighter: 14 字段（见追加三）
u32 actionCount
  per action:
    u8 + u8            → u16 actionID（CONCAT11），查 TK_ActionData::getActionByID
    u8  flags1:
        bit0 (0x01) 有额外 u16 payload → +0x30
        bit1 (0x02) 有 1 字节 → +0x19
        bits2-6 (0x1f) 有符号数值 → *ptr（bit7 为符号）
    u8  flags2:
        bits0-2 (0x07) → bVar13
        bits3-5 (0x38) → uVar14
        bit6 (0x40) 选择 payload 形态：
             0 = 无
             1 = 1 字节 → +0x10
             2 = 长度前缀字节数组（长度 ≤ 255）→ +0x10 起
```

所以战斗报文 = **单位列表 + 位压缩动作列表**，动作字段是变长的。这解释了为什么平铺统计出 13 个 u8 —— 那是同一个分支里被重复读取的位域。

## 追加十：`sc_role_info` 的 55 个 vtable 槽位（= 声明顺序）

编译期按声明顺序分配 vtable 槽位，因此按槽位排序即为字段声明顺序：

```
0x048 setUID            0x1e8 setPlunderBuyTimes   0x3b8 setEnCounterFreeNum
0x058 setSex            0x1f8 setCoinBuyTimes      0x408 setisPvpPushopen
0x068 setClan           0x268 setDiscoveryTimes     0x418 setisPushNightMute
0x078 setLevel          0x278 setNextDscvTime      0x588 setWeiboCount
0x088 setEXP            0x288 setNextPvpcvTime     0x5c8 setHead
0x098 setCoin           0x298 setNextPlundercvTime 0x5d8 setPveHasFailed
0x0a8 setReputation     0x2a8 setPVPTimes          0x5e8 setPayInfoId
0x0b8 setGold           0x2b8 setPlunderTimes      0x608 setTalentstudyBuyTimes
0x0d8 setGoldUsed       0x2c8 setRandomPVPTime     0x648 setTeamPkTimes
0x0e8 setUnionCoin      0x2d8 setSinglePVPTime     0x658 setTeamPkBuyTimes
0x0f8 setResolveCoin    0x2e8 setChallengeGodTimes 0x668 setNextTeamPkTime
0x108 setHonor          0x2f8 setChallengePayTimes 0x6a8 setTicket
0x118 setPvpPoint       0x398 setTitle             0x6b8 setFlyStone
0x128 setPracticelandScore 0x…                      0x6c0 setCandyCoin
0x138 setPetCoin                                    0x6c8 setRoleRank
0x148 setTowerCoin                                  0x748 setsGoldTotalPaid
0x158 setLeagueCoin                                 0x758 setsvipLevel
0x178 setHomelandPoint                              0x7b8 setFirstGerID
0x188 setVipLevel
0x198 setGoldPay
0x1a8 setEnergy
0x1b8 setEnergyBuyTimes
0x1c8 setDiscoveryBuyTimes
0x1d8 setPvpBuyTimes
```

**注意**：`setName` / `setDescription` / `setNextEnergyTime` 不走 vtable（直接字段写），所以不在上表里，但它们在**报文中确实存在**（读序列里有 `ReadString` 和对应的 `ReadUINT16`）。

之前标为"未命名"的 5 个字段，实际是 setter 用了小写前缀：
`setisPvpPushopen`、`setisPushNightMute`、`setsGoldTotalPaid`、`setsvipLevel`、`setCandyCoin`。

## 结论：字段顺序以"读序列"为准，不以 vtable 为准

vtable 槽位给出**名字**和**声明顺序**，但服务端的**写入顺序**由业务代码决定（按"身份 → 货币 → 次数/时间 → 头衔/开关"分组），二者不一致。序列化必须以读序列为准。

---

## 追加十一：`sc_*` 响应字段批量提取（递归追委托）

第一版 `ScDump` 只统计**直接** `SerBuffer::Read*` 调用，结果 1,773 个 `sc_*` 里绝大多数是空（它们只是转发）。

改进版**递归追委托调用**（深度 ≤ 3）：
1. 先取函数自身的直接 Read 序列
2. 为空则解析反编译文本里的 `Class::method(` 调用，逐个递归
3. 按调用顺序拼接字段

结果：**1,773 个 `sc_*` 中 1,486 个拿到字段（83.9%）**。

回填 `protocol.yaml` 后的覆盖率：

| 项 | 数量 | 占比 |
|---|---|---|
| 总命令 | 1,354 | 100% |
| 有命令号 | 1,294 | 95.6% |
| 有响应字段 | 1,114 | 82.3% |
| **两者都有**（可生成完整桩） | **1,077** | **79.5%** |

匹配规则：`cs_xxx` → `sc_xxx`，优先**同一 owner 类**（如 `Proto_maze::cs_maze_buy` → `Proto_maze::sc_maze_buy`），否则取任意同名后缀。

## 追加八：`0x2975 sc_item_new`（增量道具帧）

**别用 `0x2984`/`0x296A` 刷背包**：`ItemManager::sc_item_bag @0x1db0094` 在 `b == 1` 时先
`CCArray::removeAllObjects` + `_M_erase` 把**所有** `ItemData` 删掉重建
（还会 `updateResolveCoin` + `sortItemDataArray`），任何正开着面板、手里握着 `ItemData*`
的 UI 都会拿到野指针。它只适合 loading 场景（`TK_SceneLoading::initData` 注册 `0x2984`）。

**增量帧是 `0x2975`**：`ItemManager::onServerMsgRecv @0x1db01c0` 里唯一落在
`0x2974 < cmd < 0x2976` 分支的命令号，处理前先把 `ItemManager+0x58` 置 1（= 让新解析出来的
`ItemData` `setIsNew(true)`，也就是背包红点），然后调 `sc_item_new @0x1daa6f8`：

```
u16 count
count × {
  u64 uid                              // getItemDataByUID 先查
  ItemData::ReadFromItemSteam(b=1)     // 38 字节，字段见 WriteItemRecord
}
```

- uid 命中 → 复用那个 `ItemData`，只按新 record 覆盖（`setItemNumber` 就是数量）；
  uid 未命中 → `operator_new(0xa8)` 新建、插进 `+0x478` 的 map 和 `+0x170` 的数组
  （`sendTheDataToArray` 再按 `getItemType` 分流）。
- 所以「发奖」只要发**被改动的那几个 stack**（MVP 里 `uid == itemID`），不需要整包刷新。
- 服务端入口是 `World::PushItems`（`kScItemNew` = 0x2975），`GrantRewards` 的**七个**调用点
  （星级箱 / 章节 boss 箱 / 道馆打 / 道馆扫荡 / 商店 / 邮件领取 / 批量领取）都会跟一帧。
  没它也照样能玩，只是**买完/领完东西背包要重登才看得到**（真机验过：9 件只显示 6 件）。
- 回包顺序：`[net] cmd=0x29d0 -> out=1B` 之后紧跟 `push cmd=0x2975 out=48B`
  （2 + 8 + 38 = 一个 stack），再是 `0x277d/0x277f/0x27c3` 三帧货币。

## 追加十二：`0x4206/0x4208` 新签到（`xml/sign`）

两帧都从 `PM_NewDailyRewardDataManager` 的解析函数逐字节解出，已用真机面板验证
（规格与验收见 `M15_DSIGN.md`）。**`sc_dSign_info` 没有 status 字节**，第一字段就是
`u32 BirthDay`。

```
cs_dSign_info (0x4206, 空) -> 0x4207 sc_dSign_info @0x123e258
  u32 BirthDay              +0x18
  u32 SevenConDays          +0x1c
  u32 HistroySignTotal      +0x20
  u16 monthCount
  monthCount × {
      u32 startTime         // 当月任意一天（发当月 1 日 00:00 本地时间）
      u32 signBitmap        // bit(n-1) = 当月第 n 天已签
      u16 signedDays        // 当月已签天数
      u8  monthRewardClaimed
  }
  u8  TodaySignedMon        +0x24（1 = 今天已签）
  u32 LastMonSignDate       +0x28
  u16 monthRewardCount
  monthRewardCount × p_rewardValue   -> +0x48
  u16 LeftDrawCount         +0x62
  u16 PoolLv                +0x64
  u16 PoolLvUpLeftTimes     +0x66
  u32 ChipNum               +0x6c

cs_dSign_sign (0x4208, 空) -> 0x4209 sc_dSign_sign @0x123e5e4
  u8  status                // 只认 1；其它显示 0x2379c30「已经签到过」
  u16 rewardCount
  rewardCount × p_rewardValue
  u32 ChipNum               // >0 再弹「获得游戏币*%d」
```

`findMonthData @0x1241b34` 只按 `localtime(startTime).tm_year/tm_mon` 匹配当前月；
日卡片的奖励内容由客户端自己从 `xml/sign` 画（`initDailyXml @0x12408d0`）。

`p_rewardValue` = `PM_RewardView::readRewardTemplateValue @0x1bc9a58`（**不是**
`p_reward` 块）：`u8 type` + 一个 `u32`。

| wire type | 后续 | 落到 `RewardTempleteValue` |
|---|---|---|
| 1 | `u32` 数额 | type 1（道具），id 固定 **20007 金币** |
| 2 | `u32` | type 1，id 固定 **20008 钻石** |
| 3 | `u32` | type 1，id 固定 **20006 徽章** |
| 4 | `u32` | type 1，id 固定 20005 |
| 5 | `u32` | type 1，id 固定 20004 |
| 6 | `u32` = `id<<16 \| count` | type 1（**道具**），id = 高 16 位 |
| 7 | `u32` = `id<<16 \| count` | type 2（**精灵**），id = 精灵 type id |

**6 与 7 的区别是「道具 / 精灵」**，不是「exp / 道具」（旧版这里写错，真机抓到过：
把道具按 7 发，`0x420D` 的奖励弹窗是一格空白，只有 `获得 *1` 没有名字/图标；
改发 6 后立刻变成 `获得 百变怪碎片*1`）。判据：`sc_dSign_get_sevenReward @0x123f450`
和 `sc_dSign_get_monReward @0x123f9c4` 建图标时按内层 type 分支——1 走
`ItemManager::getItemTempleteByID`、2 走 `TK_GerManager::getGerRealNameWithType`。

### `cs_dSign_reSign` 0x420A -> `sc_dSign_reSign` 0x420B（补签）

请求由 `PM_NewNodeDailyReward::commit @0x1985e2c` 在客户端自检钻石之后发出：

```
u32 monthStartTime   // PM_EveryMonthData+0x18（当月任意一天，只用来定位年/月）
u16 day              // 卡片 +0x23c，1..31
```

应答 `sc_dSign_reSign @0x123ed1c`：

```
u8  status   // 1 成功；2 = 钻石不足（0x2370c28）；3 = 已经补签过（0x2379c58）
u16 n
n × p_rewardValue      // 与 0x4209 同款
u32 chips    // 同“获得游戏币”槽，补签写 0
```

服务端用 `localtime(monthStartTime)` 取年/月，再拼 `year*10000+month*100+day`；
只接受 `<= 今天` 的日期。价格就是 `xml/sign` 该天的 `price`（钻石）。

## 追加十三：`0x420C/0x420E/0x4210` 新签到切片 3（7 天箱 / 月奖 / 喂养）

三个请求都是空体（`WriteBegin/WriteUINT8(0)/WriteUINT16(cmd)/WriteEnd`），
由 `PM_NewDailyRewardDataManager::onServerMsgRecv @0x1240620` 按 `cmd-0x4206` 分派。

```
cs_dSign_get_sevenReward 0x420C  @0x123f390（面板 onToGetReward @0x1244768）
  -> 0x420D sc_dSign_get_sevenReward @0x123f450
     u8  status            // 只认 1；其它立刻 return（连 count 都不读）
     u16 n                 // 仅 status==1
     n × p_rewardValue     // 没有 chips 尾巴
  客户端拿这组奖励直接 TK_MessageList::showMessageDetail；7 天进度条的分母写死 7
  （changeBoxStatus @0x124ad24: SevenConDays*100/7），>6 才把按钮变成「领取」。

cs_dSign_get_monReward 0x420E    @0x123f904（面板 onGetClick @0x1244890）
  -> 0x420F sc_dSign_get_monReward @0x123f9c4
     u8  status   // 1 成功；2 已经领取(0x2379c68)；3 没有该月信息(0x2379c78)；
                  // 4 签到天数不足最低奖励(0x2379c90)。同样没有 chips。
     u16 n + n × p_rewardValue   // 仅 status==1
  月奖图标画的是**服务端** sc_dSign_info 里 `monthRewardCount × p_rewardValue`
  （manager+0x48 serverMonthRewardArray），客户端自己的 `xml/sign <rewardmouth>`
  只贡献 `itemid`(=奖励框的 id) 与 `gertypeid`（画精灵大头贴）。

cs_dSign_mark_mon 0x4210         @0x1240344（面板 onFeedClick @0x12448bc）
  -> 0x4211 sc_dSign_mark_mon @0x1240404
     u8  status   // 只有 2 会弹文案（0x2379c30「已经签到过」，和 0x4209 同一句）
```

`<rewardmouth mouth="1" itemid="4935" itemid1="4907" itemid2="4907" gertypeid="37350"/>`
只有 12 行（每月一行），**没有数量、没有档位**；`gertypeid` 是 `supergeneral`
的 id（37350 在 `xml/supergeneral` 里，`xml/general` 没有），服务端由
`FindAnyGer` 解析并在 0x420F 以 type 7 发一只精灵（`ger` 表落库）。

### 面板 CCB 成员表（`gui_reward_daily_new.ccbi`）

`onAssignCCBMemberVariable @0x1242e80` 逐条 strcmp 后落到这些偏移（改 UI 时按这张表找）：

```
+0x1e0 m_pChouJiangMenuImage   +0x1e8 m_pChouJiangCoin    +0x1f0 m_pChouJiangRedPoint
+0x1f8 m_pFlashNode            +0x200 m_pBackFlashNode    +0x220 m_pContainer
+0x228 m_pDate                 +0x230 m_pLeftMenu         +0x238 m_pRightMenu
+0x240 m_pProgressBarBack1     +0x248 m_pProgressBarBack1 +0x250 m_pProgressBarFront1
+0x258 m_pMenuSevenDay         +0x260 m_pMenuItemSevenDay +0x268 m_pGoldNum
+0x270 m_pMonthReward1         +0x278 m_pMonthReward2     +0x280 m_pMonthReward
+0x288 m_pMonthRewardNum       +0x290 m_pMonthGer_Egg     +0x298 m_pMonthProgressBarBack1
+0x2a0 m_pMonthProgressBarFront1 +0x2a8 m_pMonthCheckDay  +0x2b0 m_pMonthGer
+0x2b8 m_pMonthGerNode         +0x2c0 m_pFeedNode         +0x2c8 m_pFeedMenuItem
+0x2d0 m_pGetNode              +0x2d8 m_pGetMenuItem      +0x2e0 m_pGetWarning
+0x2e8 m_pFeedWarning          +0x2f0 m_pGoldParNode      +0x2f8 m_pGoldParTexure
+0x308 m_pChipsParNode         +0x310 m_pChipsParTexure
```

**这个 CCB 里 `m_pMenuItemSevenDay`(773,1445) 和 `m_pFeedMenuItem`(952,1792)
被别的节点盖住/压在下面**，手指点不到：前者落在 抽奖 图标旁边且没有可点区域，
后者与月奖的 `m_pGetMenuItem` 几乎重叠（点下去一律发 0x420E）。
所以 0x420C / 0x4210 的真机验收用 `tools/frida_dsign_box.py` 直接调那两个
`cs_*` 函数（等价于点按钮），面板上的奖励文案/进度仍是客户端真解析出来的。
