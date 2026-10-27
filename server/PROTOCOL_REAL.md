# 真实协议字段（反编译证据）

来源：`libgame_arm64.so`（`2f434197…`）的 `sc_*` 响应解析函数，Ghidra 12.1.4 反编译。
所有序列都是 **`SerBuffer::Read*` 调用顺序**，即服务端必须按此顺序写。

> 约定：`u8/u16/u32/u64` 均为大端；`str` = `[u16 长度][字节]`（`SerBuffer::ReadString`）。

## 总览

| cmd | 响应函数 | 字段序列（前缀） |
|---|---|---|
| `0x2711` | `TK_LayerFirstLogin::sc_account_login` | `u16 code`, `u8 flag1`, `u8 flag2`, `u8 flag3`… |
| `0x2775` | `TK_RoleData::sc_role_info` | `u32 uid`, `str name`, `u8 sex`, `str desc`, `u32`, `u16 level`, `u64`×3, `u32`×3, `u8`, … |
| `0x28a1` | `TK_GerManager::sc_ger_info` | `u16 a`, `u16 b`, `u16 count`, 每只 `u64 uid` + `GerData::copyData` 31 字段 |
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
`GerData::copyData` 的 31 个字段：

```
u64, u16, u16, u16, u64, u64, u128, u64, u16, u16, u64, u64, u128, u64, u64,
u16, u8, u32, u8, u16, u32, u16, u8, u32, u32, u32, u32, u8, u8, u64, u16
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
- `sc_role_info` 100 字段的语义（同上，工作量最大）

---

## 追加一：`GerData::copyData` 的 31 字段（精灵结构）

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
2. `sc_role_info` 剩余 ~90 字段（最大一块）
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

## 追加四：`sc_role_info` 全字段（62 个，含 setter 语义）

反编译 678 行，读序列去重后 **62 个字段**（原 93 次读取，重复来自 if/else 双分支）：

| # | 类型 | setter | 语义 |
|---|---|---|---|
| 1 | u32 | `setUID` | 角色 UID |
| 2 | str | `setName` | 昵称 |
| 3 | u8 | `setSex` | 性别 |
| 4 | str | `setDescription` | 签名 |
| 5 | u32 | — | 未命名 |
| 6 | u16 | `setLevel` | 等级 |
| 7 | u64 | `setCoin` | 金币 |
| 8 | u64 | `setGold` | 钻石 |
| 9 | u32 | `setGoldUsed` | 已消费钻石 |
| 10 | u8 | `setGoldPay` | 付费标记 |
| 11 | u16 | `setEnergyBuyTimes` | 体力购买次数 |
| 12 | u32 | `setDiscoveryTimes` | 探索次数 |
| 13 | u32 | `setPVPTimes` | PVP 次数 |
| 14 | u16 | `setRandomPVPTime` | 随机 PVP 次数 |
| 15 | u8 | `setTitle` | 称号 |
| 16-17 | u8 ×2 | — | 未命名 |
| 18 | u8 | `setDiscoveryBuyTimes` | 探索购买次数 |
| 19 | u16 | `setPlunderBuyTimes` | 掠夺购买次数 |
| 20 | u16 | `setWeiboCount` | 微博分享次数 |
| 21 | u32 | `setClan` | 公会 ID |
| 22 | **u16** | `setEXP` | 经验（注意是 u16） |
| 23 | u64 | `setReputation` | 声望 |
| 24 | u32 | `setGoldBoune` | 钻石奖励 |
| 25 | u32 | `setVipLevel` | VIP 等级 |
| 26 | **u32** | `setEnergy` | 体力（u32） |
| 27 | u16 | `setNextEnergyTime` | 下次体力恢复时间 |
| 28 | u16 | `setNextDscvTime` | 下次探索恢复 |
| 29 | u16 | `setPlunderTimes` | 掠夺次数 |
| 30 | u8 | `setSinglePVPTime` | 单挑次数 |
| 31 | u8 | `setEnCounterFreeNum` | 免费挑战次数 |
| 32-33 | u8 ×2 | — | 未命名 |
| 34 | u16 | `setPvpBuyTimes` | PVP 购买次数 |
| 35 | u16 | `setCoinBuyTimes` | 金币购买次数 |
| 36 | u8 | `setNextPvpcvTime` | PVP 恢复时间 |
| 37 | u32 | `setNextPlundercvTime` | 掠夺恢复时间 |
| 38 | u16 | `setChallengeGodTimes` | 挑战神次数 |
| 39 | u16 | `setChallengePayTimes` | 付费挑战次数 |
| 40 | u32 | `setHead` | 头像 ID |
| 41 | u32 | `setPayInfoId` | 付费档位 |
| 42 | u8 | `setPveHasFailed` | PVE 失败标记 |
| 43 | u8 | `setUnionCoin` | 公会币（u8？） |
| 44 | u16 | `setTalentstudyBuyTimes` | 天赋研习购买 |
| 45 | u32 | `setResolveCoin` | 分解币 |
| 46 | u32 | `setHonor` | 荣誉 |
| 47 | u32 | `setPvpPoint` | PVP 积分 |
| 48 | u16 | `setTeamPkTimes` | 团队 PK 次数 |
| 49 | u16 | `setTeamPkBuyTimes` | 团队 PK 购买 |
| 50 | u32 | `setNextTeamPkTime` | 团队 PK 恢复 |
| 51 | u32 | `setHomelandPoint` | 家园点数 |
| 52 | u16 | `setFirstGerID` | 首发精灵 |
| 53 | u32 | `setTicket` | 券 |
| 54 | u32 | `setFlyStone` | 飞行石 |
| 55 | u32 | `setRoleRank` | 角色排名 |
| 56 | u32 | — | 未命名 |
| 57 | u8 | — | 未命名 |
| 58 | u32 | `setPracticelandScore` | 修炼场积分 |
| 59 | u32 | `setTowerCoin` | 爬塔币 |
| 60 | u32 | `setPetCoin` | 宠物币 |
| 61 | u32 | `setLeagueCoin` | 联赛币 |
| 62 | u32 | — | 未命名（MVP 用作关卡进度） |

> 这解释了为什么 `cs_role_info` 的响应这么大：一次下发**完整角色快照**（货币、体力、各类次数与恢复时间、VIP、排名、各种玩法代币）。

## 追加五：`GerData` 31 字段的读取类型序列（权威顺序）

```
u64, u16, u16, u16, u64, u64, u128, u64, u16, u16, u64, u64, u128, u64, u64,
u16, u8, u32, u8, u16, u32, u16, u8, u32, u32, u32, u32, u8, u8, u64, u16
```

前 14 个已确定语义（见「追加一」），第 15–31 个对应 `setType`/`setGeneralRate`/`setUniqueRate`/`setSkinID`/`setSpeed`/`setArtifactLevel`/`setGerIntelligenceLv`/`setGerIntelligenceExp` 等，但**顺序与类型的精确配对未定**。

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
