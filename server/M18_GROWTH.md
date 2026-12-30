# M18 精灵成长（资质/升级/进化/转生）

> 状态：**批 0 收尾完成**（2026-11-12）。`0x2902` 资质预览（现在带行）+ 升级
> `0x28B6` / 升星 `0x28B8` / **资质 `0x2900`** 三条确认命令全部落地，
> 含成功与拒绝路径、落库、重启后仍在、真机读数。
> 三件事同时收口：**「进化」tab 的确认命令就是 `0x28B8`**（反编译 + 真机双重确认，
> 见 §4.2.0）；**资质数值模型**用客户端自己的
> `xml/ger_intelligence/ger_intelligence_level` 表 + `0x2903` 行（§4.2）；
> **精灵记录布局从 151 字节修成 78 字节**（§4.3，多精灵以前会错位）。
> 2026-12-24 补：M50 已把资质 `attr_addition` 接入所有玩家侧 actor、
> `cs_ger_info` 快照与战力/战力排行（§4.2.6）。
> M54 A2 切片 1/2/3 已落地精灵二转升星 `0x28F8 → 0x28F9`（§4.4）、二转换体
> `0x28FC → 0x28FD`（§4.5）与批量升星 `0x28FA → 0x28FB`（§4.6），
> 转生/神格/其余阶位链仍属待办。路线图 `PLAN_B.md`；入口可达性 `NEXT_STEP.md`
> 「2026-11-12 精灵成长面板前置确认」。

---

## 1. 入口与可达性（真机实测）

| 子面板 | 入口 | 状态 |
|---|---|---|
| 属性 / 升级 / 进化 / 资质 | 底栏 `队伍 (94,2119)` → 四个 tab `(94/245/397/543,1300)` | **可见可点**；升级/进化/资质 的确认按钮要材料才会发包 |
| 觉醒 / 晶体 | 节点树里有 label `(700/850,1300)` | 本轮真机**已画出来**（等级上去后可见），但仍无协议，先不做 |
| 详情 | 左上图标（精灵详情层） | 会发 `0x2902`；**修好前必崩**，现在已不崩 |
| 出售 / 升星 | 未找到 | 可能在详情页/背包，待 0x2902 修好后进详情再确认 |
| 副宠 / 布阵 | `(854,1120)` / 右上 | 可见 |

---

## 2. `cs_ger_intelligence_up_preview` 0x2902 → 0x2903

### 请求

`TK_GerManager::cs_ger_intelligence_up_preview @0x1ea34d4`：

```
u64 gerUID        // 精灵的 uid（不是 type id），getGerDataByUID 的键
```

### 应答

`sc_ger_intelligence_up_preview @0x1ea35a4`：

```
u64 gerUID        // 必须回显！解析器第一件事就是 getGerDataByUID(uid)，
                  // 然后 `ldr x0,[x0,#0x120]` 没有任何空判断
u16 count
count × TK_ZItemAttribute::Read @0x1c91684
        { u8 serverAttrType, u8 serverAttrId, u32 value }
```

- `serverAttrType` 原样存到 `TK_ZItemAttribute+0x18`；
- `serverAttrId` 经 `PM_DataHelper::serverAttrToClientAttr @0x1252184` 映射后存 `+0x19`；
- `value` 存 `+0x1c`；
- 列表写进该精灵 `GerData+0x120` 的 CCArray（先 `removeAllObjects`）。

**为什么以前必崩**：零值桩回 10 字节全 0，第一个 u64 是 0 → `getGerDataByUID(0)`
返回 null → `[null+0x120]` 触发 `SIGSEGV fault 0x120`
（`TK_GerManager::sc_ger_intelligence_up_preview+68`，见 logcat）。

---

## 3. 服务端模型（切片 0.1）

`World::OnGerIntelligencePreview`：

- 读 `u64 ger_uid`，**原样回显**（不管有没有这只精灵，回显是崩溃防线）；
- 回 `u16 0`：资质模型还没做，先清空客户端的属性列表，页面能开、不显示预览行；
- 日志带 `owned=1/0`，方便以后核对 uid 是否属于该角色。

**为什么先发 0 行**：`count = 0` 时解析器直接跳过循环，不会碰任何属性结构；
等资质的数值模型（哪些属性、按什么比例）确定后再填，避免先画错数字。

---

## 4. 验收

- `vertical_slice` 步骤 24：用 `cs_ger_info` 拿到的精灵 uid 调 `0x2902`，
  断言 `echo == uid`、`rows == 0`、帧完整消费（**161 条**断言，原 160 + 1）。
- 真机（2026-11-12 09:4x，客户端冷启动后停在精灵详情层）：
  `tools/frida_ui_text.py` 找到入口后，用一段 frida 直接调
  `TK_GerManager::cs_ger_intelligence_up_preview(1)`：
  - 客户端 `call returned 1`；
  - `getGerDataByUID(1)+0x120` 的属性数组 `rows=0`；
  - 进程存活（pid 不变），服务端日志
    `[world] ger intelligence preview role=1 uid=1 owned=1 rows=0`。
- 结论：**0x2902 的帧布局正确、详情页不再崩**；属性预览内容还是空。

---

## 4.1 升级 / 升星确认命令（批 0 第二刀）

三条命令的布局全部从反编译读出，**没有再往库里播材料去抓包**——这正是
`reverse/CODE_MAP.md` 那条流水线的用处。

### `cs_ger_eat` 0x28B6 → `sc_ger_eat` 0x28B7（升级）

```
请求  u64 gerUID, u32 berryItemId, u32 count
应答  u8  status（1 = 成功，其他值客户端只弹一句提示）, u64 gerUID
```

调用点 `TK_LayerBerryItemUse::addNum @0x1dbeec8` 传的是「精灵节点 +0x200 的 uid /
+0x22c 的果实 itemId / 用数量」。

服务端：校验精灵归属 → `role->ConsumeItem(itemId, count)` → 每个果实
`kGerExpPerBerry = 100` 经验 → 按 `GerExpForLevel(level) = 100 + 50*level` 逐级扣减、
封顶 `kGerMaxLevel = 100` → `SaveRole`。

> **这条曲线是服务端自己定的**：`xml/general` 只有基础数值，没有升级经验表，
> 真正的表还没定位。客户端只是渲染我们报的 level/exp，所以先按一条**写明的**规则跑；
> 找到真表后只改 `GerExpForLevel` 一个函数。

### `cs_ger_up_rank` 0x28B8 → `sc_ger_up_rank` 0x28B9（升星）

```
请求  u64 gerUID, u64 materialGerUID（0 = 还没选材料）
应答  u8  status, u64 gerUID, u64 materialGerUID
```

`sc_ger_up_rank @0x1fad5b0` 在 status == 1 时先 `removeGerByUID(材料)`，再
`getGerDataByUID(精灵)` 并把它的属性数组清空、重新发 `cs_ger_detail` —— 所以**应答必须
把两个 uid 都带上**，否则面板还会显示旧的星级。

服务端：材料必须同 `type_id`、同 `star`、且不是自己；满足就删材料、`star += 1`、存档。

### 顺手修的一个真 bug：`SaveGers` 只增改不删

`Repository::SaveGers` 原来只做 INSERT/UPDATE，**从 `role->gers` 拿掉一只精灵后，
它在库里的行还在**——于是被吃掉的升星材料会在下次登录时被 `LoadGers` 复活（等于
无限升星）。现在 `SaveGers` 以内存为权威，对账删掉该角色不再拥有的行。
以后接「出售」「进化」时不会再踩一次。

### 验收

`vertical_slice` 三条（步骤 25/26）：

```
[PASS] cs_ger_eat spends one berry and moves the spirit's exp — status=1 exp=372->72 level=6->7
[PASS] cs_ger_eat rejects a stack the role does not own       — status=2
[PASS] cs_ger_up_rank rejects a missing material and echoes both uids — status=2 uid=1 material=0
```

`persistence_check` 阶段 32 三条（成功路径需要一只重复精灵，所以先 stop/改库/start）：

```
[PASS] cs_ger_eat pays exp to the spirit and reports success — status=1 exp=152->252
[PASS] cs_ger_up_rank consumes the duplicate and raises the survivor's star — star=5->6
[PASS] the material is gone from the database and the growth survived restart — left=1 dup=0
```

---

## 4.2 资质（aptitude）：`0x2900` / `0x2901` / `0x2903` 与「进化」的归属

这一节把批 0 剩下的两件事一起做完：**「进化」tab 的确认命令到底是什么**，以及
**资质的数值模型**。两条都不需要再抓包——客户端自己的表 + 反编译已经把规则写全了。

### 4.2.0 「进化」tab = `PM_NodeGerRankUpNewPanel`，确认命令 = `0x28B8`

上一轮把「进化」判成「材料不足就不发包」是对的，但**结论下早了**：它并不是另一条
未实现的命令。链条是

```
tab「进化」(397,1300)
  → PM_LayerFormationMain::onEvoClick      @0x163806c   *(this+0x1d8) = 7;
                                                        resetMenuSelect(menu, 3)
  → PM_LayerFormationMain::RefreshCurrentLayer @0x1636680 case 7:
        PM_NodeGerRankUpNewPanel::create(gerUID, cardNode, delegate)
  → PM_NodeGerRankUpNewPanel::onCommit      @0x1b4e804
        材料数组 (this+0x288) 为空 → 直接 return（这就是「点不出包」）
        否则 → TK_GerManager::cs_ger_up_rank(uid, 材料[0])
```

真机复核（2026-11-12 14:5x，点 `(397,1300)` 后按场景树打类名）：

```
PM_NodeGerRankUpNewPanel tap=(540,745)
  20PM_NodeGerRankUpInfo tap=(540,745)
      "妙蛙种子 +5" ... "妙蛙种子 +5"
```

也就是说 `CLIENT_HARNESS.md` §11 里被「排除」的 `PM_NodeGerRankUpNewPanel` 正是这个
tab 的面板：排除理由（「是升星面板」）本身没错，但**这个客户端里「进化」和「升星」是
同一个面板**——`sc_ger_up_rank` 的动画名就是 `evolution`
（`PM_NodeGerRankUpNewPanel::sc_ger_up_rank @0x1b4fd08`：品质 9/0x13/0x18/0x1d 时播
`"evolution"`，否则 `"once"`/`"all"`）。`0x28B8` 已在上一刀实现，所以**进化不需要新
命令**；缺的只是「手里没有可吃的同型精灵」这一个前提。

### 4.2.1 表：`xml/ger_intelligence/ger_intelligence_level` + `_item`

客户端 `PM_GerIntelligenceManager::initConfig @0x1b3f...` / `initItemConfig` 读两张表
（TSV，前三行是表头/中文名/INT|STRING 类型）：

| 列 | 含义 |
|---|---|
| `level` | 1..85（本版本 85 行，无空洞） |
| `exp` | **累计**阈值，不是每级差（`onResetWnd` 的进度条算 `(exp-level.exp)/(next.exp-level.exp)`） |
| `desc` | 等级描述：`普通I`…`究极神兽50星`（面板直接显示） |
| `attr_addition` | 万分比加成，`100 = +1%`（面板显示 `×0.01` = 百分比） |

`ger_intelligence_item` 只有两行：`20327 → 5000`、`20328 → 10000`（同样是万分比，
即 ×1.5 / ×2.0 的**经验放大倍率**）。

服务端把这两张表读进 `Catalog`（`GerIntelligenceLevelProto` /
`intelligence_item_exp_`，`[catalog] 85 资质 levels (1..85), 2 资质 exp items`）。

### 4.2.2 `cs_ger_up_intelligence` 0x2900 → `0x2901`

```
请求  u64 gerUID, u64 materialGerUID, u32 itemId
      调用点 PM_NodeGerIntelligence::goIntelligenceUp @0x1b41f4c
      （0x2b8 = 目标精灵卡；0x2c8 = 副宠/祭品精灵；0x2d0 = 经验道具的 uid → itemId）
应答  u8  status  —— **0 = 成功**（和 0x28b7/0x28b9 的 1 = 成功相反！）
      成功时：u64 gerUID, u8 intelligenceLv, u64 intelligenceExp
```

规则全部来自面板自己（`PM_NodeGerIntelligence::onResetWnd @0x1b40d2c` +
`PM_DataHelper::canIntelligenceUp @0x13504a4`）：

1. 代价是**十个 `0x4f66` = 20326**（面板印 `"%d/10"`，不足变灰）；
2. **副宠精灵当柴烧**，燃料 = 它自己的资质经验；
3. 经验道具是**倍率**：`gain = 副宠.exp × (exp_addition/10000 + 1)`；
4. 新经验 = 目标原经验 + gain，等级按累计阈值查表（封顶 85）。

服务端实现（`World::OnGerUpIntelligence`）逐条照抄，status 取值：

| status | 含义 |
|---|---|
| 0 | 成功（唯一会被客户端当成成功的值，且会播 `shengji` 动画 / 播 `completed`） |
| 1 | 目标精灵不属于该角色 |
| 2 | 没有副宠（`materialGerUID == 0`，或与目标同一只） |
| 3 | 已经到表里最后一级 |
| 4 | 第三格不是资质经验道具 |
| 5 | 20326 不足 10 个 |
| 6 | 经验道具不在背包 |

成功后服务端做三件客户端看不见但必须做的事：

- `ger.intelligence_exp += gain`，`intelligence_lv` 按表重算 → **落库（schema v25）**；
- `0x2976 sc_item_update` 推 20326 / 经验道具的新数量
  （`ItemManager::sc_item_update @0x1da3a30` 按 uid 找 `ItemData` 再写 number）；
- **`0x28be sc_ger_del` 推被吃掉的精灵**（`{u16 n, n×u64 uid}`，
  `TK_GerManager::sc_ger_del @0x1fad514` → `removeGerByUID`）。
  没有这帧，客户端本地还留着那只祭品——`PM_NodeGerIntelligence::onServerMsgRecv`
  正是靠「`getGerDataByUID(副宠)` 返回 null」来清空副宠格子。
  `0x28B9` 不需要额外帧，因为它自己会 `removeGerByUID(material)`。

**一个已知的观感问题**：push 队列是在应答之后才发的，而 `0x2901` 的处理器在收到帧的
那一刻就重画了面板，所以「星之石」的计数在**原地**仍是旧值（12/10），切一下 tab
（重画）才变 2/10。这是 push 机制的通用时序，不是这帧的问题；真机已按
`ItemManager::getItemEntityCount(20326) == 2` 核对过。

### 4.2.3 `0x2903` 的行：这一级给了多少属性

`TK_ZItemAttribute::Read @0x1d91684` = `{u8 slotIndex, u8 serverAttrId, u32 value}`，
其中 `serverAttrId` 会过 `PM_DataHelper::serverAttrToClientAttr`（30 对表，只覆盖
**2..29 / 61 / 62**；不在表里的原样返回），结果存 `+0x19`，`PM_NodeGerIntelligenceDetail`
拿它去 `ItemManager::getItemAttributeCommon` 查 `xml/description/itematrribute.xml`
的名字与图标。

**踩过一次的坑**：直接发「客户端 id」1/2 时，2 命中映射表的键 → 变成 1，
于是两行都印「攻击: 」。必须发**服务端 id**：

```
攻击 = server 2  → client 1
生命 = server 3  → client 2
```

行的值是这一级给的**加成量**（不是总值）：`round(base × attr_addition / 10000)`，
`base` 用 `ScaleStat(proto.attack|hp, level)`。等级 1 的 `attr_addition` 是 0，
所以新精灵的详情页仍是 0 行（页面不空、不崩）。

### 4.2.4 真机读数（2026-11-12 14:2x–15:0x）

播进 `data/pkq.db`：目标精灵 `uid=1` 资质 `19 / 15000`，另加一只 `intelligence_exp=500`
的副宠、12 个 20326、2 个 20328，然后 `bash tools/m5_launch.sh` 冷启动。

| 动作 | 客户端读数 | 服务端日志 |
|---|---|---|
| 队伍 → `资质` tab | `精英IV`、`属性加成：18.00%`、进度 `1240/1540`、`星之石 12/10`、副宠门槛 `不低于稀有IV`（= 19-5） | — |
| 点左上「详情」 | 详情层标题 `资质属性加成统计`，两行 `攻击: 70` / `生命: 262` | `ger intelligence preview role=1 uid=1 owned=1 level=19 rows=2 attack+70 hp+262` |
| `cs_ger_up_intelligence(1, 50, 20328)` | `准神I`、`属性加成：20.00%`、进度 `60/1740` | `ger up_intelligence ... status=0 level=21 exp=17000 +1000`（20 → 21；500×2.0 = 1000） |
| 同一刻的本地状态 | 精灵数 2 → 1（祭品被删）；`getItemEntityCount(20326)=2`、`(20328)=1`；切 tab 后 `星之石 2/10` | — |

（另有一次 19 → 20 的同流程，读数 `精英V` / `19.00%` / `700/1640`。）

### 4.2.5 协议级断言

`vertical_slice`（步骤 24 / 24b / 24c，4 条）：

```
[PASS] cs_ger_intelligence_up_preview echoes the spirit uid
[PASS] a fresh spirit starts at 资质 level 1 / 0 exp and previews no rows
[PASS] the preview echoes an unknown uid instead of dereferencing a null
[PASS] cs_ger_up_intelligence rejects a missing sacrificed spirit      — status=2
[PASS] cs_ger_up_intelligence refuses to sacrifice the spirit itself   — status=2
```

`persistence_check` 阶段 33（5 条，含落库 / 重启 / 两帧 push）：

```
[PASS] cs_ger_up_intelligence sacrifices a spirit and raises the 资质 level — level=4 exp=1000
[PASS] the upgrade pushes sc_ger_del for the sacrifice and sc_item_update for the cost
[PASS] the preview lists the 攻击/生命 bonus of the new 资质 level      — rows=[(0,2,10),(0,3,39)]
[PASS] the sacrifice, the ten 资质道具 and the exp item are gone and the level persisted
[PASS] the 资质 level survives a restart
```

### 4.2.6 M50 · 资质加成的战斗面

- 入口：`MakePlayerActor(catalog, role, proto, level, intelligence_lv)`
  （`battle.hpp` / `battle.cpp`）。先 `MakeActor(proto, level)` 得到等级缩放后的
  基础攻击/生命，再按 `intelligence_lv` 查
  `xml/ger_intelligence/ger_intelligence_level` 的 `attr_addition`（万分比），
  用 `floor(base * attr_addition / 10000)` 叠加到 `attack`、`max_hp` 和 `hp`，
  饱和到 uint32。`speed` 保持 `MakeActor` 的攻击派生基准值，与训练师攻击加成
  一致；`intelligence_lv=0`、缺表或 `attr_addition=0` 完全 no-op。
- 叠加顺序：**资质加成 → 训练师职业 type 1/2 百分比/固定值**。因此
  `cs_ger_info` 快照、`FightPowerOf`（`attack*2+max_hp`）和每个玩家侧战斗 actor
  都使用同一个最终攻击/生命。所有 `MakePlayerActor` 调用点（`MakePlayerTeam`
  6v6/免费挑战镜像敌方、各 1v1/回放/副本/道场/世界 Boss/PvP/家园/膜拜/飞机矿/
  龙穴等、`WriteGerSnapshot`、`FightPowerOf`）显式传入 `Ger::intelligence_lv`。
- 敌方无 `Role`/`Ger` 状态的 `MakeEnemy`、`MakeRivalTeam` 与好友快照不读资质，
  保持原数值；无资质表/等级 1 角色与原输出逐字节一致且不改变 RNG。
- 验证：`--self-test` 用临时 `ger_intelligence_level` fixture 断言等级 1/2/3 和
  未知等级的 `floor(base*attr/10000)`、速度不变、与 type 1/2 百分比/固定值的
  叠加结果；`vertical_slice.py` 断言新精灵 level 1 的快照/战力仍一致；
  `persistence_check.py` phase 33 断言升级到资质 4（+3%）后 `cs_ger_info`
  attack/HP 恰增预览行给出的加成、`fightPower` 更新、速度不变，SIGKILL 后保留；
  phase 85 在真实副本回放 actor 与 `cs_ger_info` 上验证资质 + 训练师技能叠加。

---

## 4.3 修掉一个真 bug：精灵记录是 78 字节，不是 151

`GerData::copyData @0x1fae0a8` 的 16 个顶层字段（`PROTOCOL_REAL.md` 那张「31 字段」表
是**线性扫描**的产物，把失败路径里重复的 `Read*` 也数了进去——和当年「`sc_role_info`
93 字段」是同一个错）：

```
u64 gerID（调用方读）,
u16 gerTypeID(+0x140), u16 gerQuallity(+0x142), u16 gerLevel,
u64 gerAttack(+0x148), u64 gerHpMax(+0x150), u128 gerFightPower(+0x158),
u64 gerExp(+0x168), u64 gerProMean(+0x170),
u16 觉醒行数 (+ n×{u8,u32,u8,u16 m, m×u32}),
u16 伤害率行数 (+ n×{u8,u32,u32}),
u32 skinID(+0x1a4), u32 speed(+0x180), u8 artifactLevel(+0x184),
u8 intelligenceLv(+0x1a8), u64 intelligenceExp(+0x1b0),
u16 命格行数 (+ n×TK_ZItemAttribute::Read)
```

空列表时**78 字节（含 uid 86）**。旧实现写 151 字节：前 54 字节的偏移恰好一样
（所以等级/星级/攻击/生命/经验一直是对的），但尾巴多出 65 字节——**库里有多只精灵时，
第二只的记录从第一只的中段开始解析**。这个 bug 一直没暴露，是因为所有测试角色和真机
账号都只有一只精灵（本轮把第二只播进库才顺手验证）。

真机验证（`/tmp/ger_dump.py` 直接读 `TK_GerManager+0x168` 的 `std::map`）：

```
{'count': 2, 'gers': [
  {'uid': 0x1,  'type': 5020, 'qual': 5, 'level': 7, 'intel_lv': 19, 'intel_exp': 15000},
  {'uid': 0x31, 'type': 5020, 'qual': 5, 'level': 7, 'intel_lv': 3,  'intel_exp': 500}]}
```

两只全对（旧布局下第二只会是垃圾）。同一帧也把 `intelligenceLv/Exp` 带进
`GerData+0x1a8/+0x1b0`，这正是资质面板能显示「精英IV / 1240/1540」的原因。

---

## 4.4 二转升星 `cs_ger_second_up_rank` 0x28F8 → 0x28F9（M54 A2 切片 1）

- 请求：`TK_GerManager::cs_ger_second_up_rank` 写
  `{u64 gerUID, u16 foodCount, foodCount × u64 foodUID}`（不是 protocol.yaml
  简写的单个 scalar）。应答：`sc_ger_second_up_rank 0x28F9` 成功
  `{u8 status=1, u64 gerUID}`，失败仅 `{u8 status=2}`，无尾随字段。
- 配表：`xml/ger_rank_second` 是 `<types><type id="7001|7002|7003">`，每族
  8 个 `<item quility="..." coin="..." gerconstnum="..."/>`。品质 20..23 落
  索引 0..3、25..28 落 4..7；**q24 没有成本行**，客户端改走
  `cs_ger_second_transmigration` 换体（0x28FC，见 §4.5）。模板的
  `general.spconst` 选 7001/7002/7003 族；Catalog 现保存三族成本表与
  `GerProto::spconst`。
- 成功条件：目标是本人 `general` 主表模板（`sub_star=0`）且 `star` 在
  20..23/25..28；`role.gold >= coin`；`foodCount == gerconstnum`；每只材料券
  有意义地校验为非 0、非目标、互不重复、不在主阵 `role.formation`，模板为同
  `gestar`、非闪光（`islight=0`）、`sub_star=0` 的普通精灵，且材料自身品质
  (`star`) 必须为 0。闪光目标本身合法，只限制本体材料必须非闪光。
- 状态变更：扣 `role.gold -= coin`，目标 `star += 1`，删材料 `role.gers` 行，
  成功 `SaveRole` 同事务写回；保存失败恢复 `gold` 与 `gers` 快照。成功推
  `PushCurrency`、逐只 `PushGerRemoved`（`0x28BE`）与战力任务变更。
- 校验：`vertical_slice.py` 步骤 26b（4 条拒绝回包）、`persistence_check.py`
  phase 123 五条（金币不足、13 条非法目标/材料/数量拒绝、7010 q20→21
  spconst7003 扣 30,000,000+2 体、20701 q25→26 spconst7001 扣
  48,000,000+4 体、SIGKILL 后保留与空料重放拒绝）；schema 仍 v75，无新表。
- 已由后续切片完成：`0x35E9 cs_pinkger_up_rank`（§4.7）、`0x47E7 cs_ger2_exchange`
  （§4.8）与 `0x35FD cs_pinkger_branch_up_rank`（§4.11）；仍待办：
  `superger_rank` 神格/转生链。

---

## 4.5 二转换体 `cs_ger_second_transmigration` 0x28FC → 0x28FD（M54 A2 切片 2）

- 请求：`TK_GerManager::cs_ger_second_transmigration` 写 `{u64 gerUID}`；应答
  `sc_ger_second_transmigration 0x28FD` 仅 `{u8 status}`（1 成功，2 失败），无
  尾随字段。
- 配表：`general.rankgod1` / `general.ranksaint1` 指向 `xml/ger_rank_god` 的
  `<ger id="...">` 行（如 30007 配 `20046=400/20047=200/20048=20/20049=50`，
  40008 配 `1200/600/60/150`）。Catalog 现解析 40 条 `<ger>` 行到
  `ger_rank_god_costs_`，`GerProto` 保存 `rank_god1`/`rank_saint1`。
- 成功条件：目标是本人主表普通模板（`sub_star=0`），当前 `star == 24` 取
  `rankgod1`、`star == 29` 取 `ranksaint1`；对应行存在且 `items` 非空；把同类
  材料合并后背包 `FindItem` 数量全部足够。`star == 24` 升到 25，`star == 29`
  升到 30（满阶）。
- 状态变更：扣掉 `ger_rank_god` 列出的材料（不改金币），目标 `star += 1`，
  整份 `Role` 快照用于保存失败回滚；`SaveRole` 成功后 `PushItemCounts` 推剩余
  数量/删除通知（`0x2976`/`0x297b`）并推战力任务变更。
- 校验：`vertical_slice.py` 步骤 26c（4 条拒绝回包）、`persistence_check.py`
  phase 124 四条（7 条非法目标/缺料/截断拒绝、7010 q24→25 与 20711 q29→30
  消耗与推送、余 20047×10、SIGKILL 后保留、重放双目标回 2）；schema 仍 v75，
  无新表。
- 已由后续切片完成：`0x35E9 cs_pinkger_up_rank`（§4.7）、`0x47E7 cs_ger2_exchange`
  （§4.8）、`0x35FD cs_pinkger_branch_up_rank`（§4.11）；仍待办：
  `superger_rank` 神格链与 `ger_rank` 普通升阶链的剩余命令。

---

## 4.6 批量升星 `cs_ger_batch_uprank` 0x28FA → 0x28FB（M54 A2 切片 3）

- 请求：`TK_GerManager::cs_ger_batch_uprank` 写 `{u64 gerUID, u16 materialCount,
  materialCount × u64 materialUID}`（`PM_NodeGerRankUpNewPanel::onCommit` 从已选
  材料列表逐只写 `GerData::getGerID`）。应答 `sc_ger_batch_uprank 0x28FB` 成功为
  `{u8 status=1, u64 gerUID}`，失败仅 `{u8 status=2}`，无尾随字段。
- 配表：Catalog 解析 `xml/ger_rank`（157 条 `<rank star="..." quality="..."
  coin="..." itemcost="..."/>`；`ger_rank_light` 与它相同，不另载）到
  `ger_rank_costs_`，按 `(star, quality)` 查行。`coin` 从 `role.gold` 扣，
  `itemcost` 为跨每个品质步消耗的 20071 星之砂数量；`star` 是模板 `gestar`
  （1..7），`quality` 是目标品质（0..30）。
- 成功条件：目标为本人主表普通模板（`sub_star=0`）且当前品质 `< 20`、不是特殊
  门槛 9/19；`new_quality = old_quality + materialCount` 不超过 `old/10*10+9`
  （单次不能跨十位段上限）；每只材料非 0、非目标、互不重复、不在 `role.formation`，
  模板同 `gestar`、非闪光（`is_light=0`）、非神格/幻影且 `sub_star=0`，材料自身
  `star==0` 且 `level<=1`（`type_id 2..9` 经验卡拒收）；目标材料列表不能为空且
  `materialCount<=64`。逐品质步查 `xml/ger_rank` 行，累计 `coin` 与 `itemcost`；
  金币与 `FindItem(20071).count` 必须足够。目标自身是闪光模板时合法。
- 状态变更：`role.gold -= coin_cost`，`role.ConsumeItem(20071, item_cost)`，目标
  `star = new_quality`，从 `role.gers` 删所有材料行，已保存快照回滚保存失败。
  `SaveRole` 成功推 `PushCurrency`、`PushItemCounts({20071})`、逐只
  `PushGerRemoved`（`0x28BE`）与 `PushAchievementChange(kTaskConditionFightPower)`。
- 校验：`vertical_slice.py` 步骤 26d（4 条拒绝回包）、`persistence_check.py`
  phase 125 六条（13 类非法目标/材料/数量与 4 类空/截断拒绝、5010 q5→q8 扣
  611,248 金币 + 600 星之砂并删 3 只材料落 v75、缺金币 B 与缺砂 A 拒绝、SIGKILL
  保留、补足后 7010 q6→q8 余 700 砂与闪光目标 27010 q5→q6 扣 700 砂至
  4,718,767 金币、再次 SIGKILL 保留与重放删料回 2）；schema 仍 v75，无新表。
- 已由后续切片完成：`0x35E9 cs_pinkger_up_rank`（§4.7）、`0x47E7 cs_ger2_exchange`
  （§4.8）、`0x35FD cs_pinkger_branch_up_rank`（§4.11）；仍待办：
  `superger_rank` 神格链与 `ger_rank` 普通升阶链的剩余命令。

---

---

## 4.7 闪光升阶 `cs_pinkger_up_rank` 0x35E9 → 0x35EA（M54 A2 切片 4）

- 请求：`TK_GerManager::cs_pinkger_up_rank` 写 `{u64 gerUID, u16 foodCount,
  foodCount × u64 foodUID}`；应答 `sc_pinkger_up_rank 0x35EA` 成功
  `{u8 status=1, u64 gerUID}`，失败仅 `{u8 status=2}`，无尾随字段。
- 配表：Catalog 解析 `xml/superger_rank` 的 270 条非空
  `<gerrank gerid="..." rank="...">` 行（每只闪光精灵 rank 0..15，rank 15 空行
  跳过）到 `GerSuperRankCostProto{rewards}`，按 `(gerid<<8)|rank` 查询：
  `rewardtype=1` 且 `rewardvalue=20007` 计入金币、其它 `rewardvalue` 计入所需
  道具栈（如 32106）；`rewardtype=2` 计入所需同树闪光本体数量，其
  `rank` 属性是本体最低品质阈值。另解析 TSV
  `xml/ger_evolution/evolution_more`（`id gerTypeID1 gerTypeID2 rank`）的两行
  `37230→37230 rank6` 与 `37230→37250 rank6` 到分支树表，供
  `IsSuperGerRankBranchType`/`IsSuperGerRankTreeFood` 判定同树与目标品质上限。
  `xml/supergeneral` 的 `super_star` 决定 `sub_star`（1 基础 / 2 进化 / 0 八星）。
- 成功条件：目标是本人 `FindAnyGer` 的 `sub_star != 0` 闪光精灵且当前 `star`
  在 `superger_rank` 有行；`foodCount <= 64` 且等于全部 `rewardtype=2` 的数量
  之和；金币与所有 `rewardtype=1` 道具栈数量足够；食物非 0、非目标、不重复、
  不在 `role.formation`、非幻影、`level < 601`；按顺序对应 `rewardtype=2` 槽位，
  每只 `food->star >= reward.rank`；非分支树目标须 `food->type_id ==
  target->type_id`，分支树目标按 `evolution_more` 同树规则（含反向）允许
  `37230`/`37250` 等归属。目标自身是闪光模板合法。
- 状态变更：扣 `role.gold`、消耗 `rewardtype=1` 道具栈、目标 `star += 1`、从
  `role.gers` 删所有食物行；保存前整份 `Role` 快照回滚 `SaveRole` 失败。成功推
  `PushCurrency`、`PushItemCounts(consumed_item_ids)`、逐只 `PushGerRemoved`
  与 `PushAchievementChange(kTaskConditionFightPower)`。
- 校验：`vertical_slice.py` 步骤 26e（6 条非法/畸形请求回 `{u8 2}`）、
  `persistence_check.py` phase 126 六条（拒绝非闪光/错型/自身/重复/601 级/
  缺材料与四类畸形包；37010 q3→q4 扣 25,000,000 金币 + 1800×32106 + 一只
  37010 本体并落 v75；SIGKILL 保留与缺金缺料重放拒绝；32106 不足拒绝不扣；
  分支树 37230 q6→q7 接受 37230 q2 + 37250 q5 两本体；最终 SIGKILL 保留）；
  schema 仍 v75，无新表。
- 已由后续切片完成：`0x47E7 cs_ger2_exchange`（§4.8）、水晶链（§4.9）、灵源装备额外属性
  `0x60ED cs_soulEquip_extra_z_attr`（§4.10）与闪光分支升阶
  `0x35FD cs_pinkger_branch_up_rank`（§4.11）；仍待办：`ger_rank` 普通升阶链与
  `Proto_soulEquip` 融合/洗练/重铸/萃取链的剩余命令。

---

## 4.8 小百变怪换体 `cs_ger2_exchange` 0x47E7 → 0x47E8（M54 A2 切片 5）

- 协议：`TK_GerManager::cs_ger2_exchange` 写 `{u64 gerUID, u32 targetType}`；
  应答 `sc_ger2_exchange 0x47E8` 仅 `{u8 status}`（1 成功，2 失败），无尾随字段。
  `PM_LayerGerExchangeMain` 选源取 `37350`（小百变怪），成功后本地清空选择刷新。
- 配表与规则：`Catalog::IsSuperGerExchangeTarget(type_id, quality)` 只接受
  `xml/supergeneral` 中 `super_star == 1` 且非 `37350` 的目标。基础目标
  （`super_ger_rank_bases_` 缺失或自映射）恒可换；分支目标（如
  `37230`→`37250`）要求源当前品质大于 `evolution_more` 阈值（`37230`/`37250`
  的最小品质为 6，源需 `quality > 6`，即 q7 起可换分支高阶）。
- 成功条件：源存在于本人主表 `role.gers` 且 `type_id == 37350`；目标 id 非 0、
  不超过 `0xFFFF`、非自身 `37350` 且 `IsSuperGerExchangeTarget` 通过；源不在
  `role.formation`、不是 `homeland.monster_uid`、也未被任何
  `home_cirrus[*].ger_id` 引用。
- 状态变更：原地替换 `GerRole::type_id`，保留 `star/level/exp/skin_id` 等全部养成
  数据，不扣金币/材料；保存前取整份 `Role` 快照，`SaveRole` 失败回滚；成功后
  `PushGersNew(session, *role, {index})` 发 `0x28EA` 单行刷新并回 `{u8 1}`。
- 失败路径只回 `{u8 2}`，不改状态不写库：未知源 uid、非 37350 源、目标 0/
  超 0xFFFF、未知或 `super_star != 1` 目标、`37350` 目标、源品质不足的分支目标、
  主阵/家园/环绕物占用、截断或空包。
- 校验：`vertical_slice.py` 步骤 26f（8 条拒绝回包）；`persistence_check.py`
  phase 127 四条（12 条非法源/目标/占用与 3 条畸形包拒绝；基础/分支成功换型、
  `0x28EA` 推送、SIGKILL 保留与重放拒绝）。schema 仍 v75，无新表。

---

## 4.9 水晶链 `cs_crystal_info/uplevel/uprank` 0x533A/0x5335/0x5337 → 0x533B/0x5336/0x5338（M54 A2 切片 6）

- 协议：三条请求分别 `{u64 gerUID}`（info）、`{u8 type, u64 amount, u64 gerUID}`
  （uplevel/uprank），应答分别为 `0x533B`、`0x5336`、`0x5338`；info 成功
  `{u8 1, u64 gerUID, u8 physicsFlag, u16 count, count×{u8 type,u8 rank,u16 level,
  u64 levelExp,u64 rankExp}}`，uplevel/uprank 成功
  `{u8 1, u8 selectedType, u64 gerUID, state row}`，失败均仅 `{u8 2}`。
  真实客户端回复 id 为 info 0x533A→0x533B、uplevel 0x5335→0x5336、uprank
  0x5337→0x5338；`frame.hpp ResponseCommandFor` 已显式登记。
- 配表：Catalog 解析 `xml/crystal` 12 类型×7 rank（84 行）到 `GerCrystalProto`：
  `lmax`、`roleLevle`、`gerRank`/`pinkrank`、`gerAwake`、`ExpSum`、`RankCost`；
  解析 `xml/general`/`supergeneral`/`mirgeneral` 的 `IsPhy` 到 `GerProto.is_physics`。
  第 5 槽按物理/非物理分别使用 type 6/12，info 的 `physicsFlag` 对应回 2/1。
- 解锁门：模板 `star > 6` 且角色 `level >= 200`；info 逐槽按 `xml/crystal`
  rank1 行校验 `roleLevle`、`gerRank`（普通形态）或 `pinkrank`（闪光形态）、
  `gerAwake`（ger 觉醒技能数），返回解锁前缀；非解锁/非活跃槽的 uplevel/uprank
  一律拒绝。
- 经验与成本：level 经验公式复用 `PM_CrystalManager::getCurrentRankPerLevelUpExp`：
  `d = level*20/maxLevel + 5`，`floor((d*d*(ExpSum/maxLevel)/250)/1000)*1000`；
  uplevel 每 1 金币买 1 点 levelExp，跨级直至本 rank 的 `lmax` 且封顶后 exp0；
  uprank 每 1 个物品 `32024` 源质晶簇买 1 点 rankExp，按当前 rank 的 `RankCost`
  跨 rank 直至 rank 7，保留 level/levelExp。
- 状态与持久化：schema v76 新增 `ger_crystal(role_id, ger_id, crystal_type,
  crystal_rank, crystal_level, level_exp, rank_exp)` 表（默认 rank1/level1/exp0
  无行），写前整份 `Role` 快照、`SaveRole` 失败完整回滚；成功 `uplevel` 推货币
  `0x277D/0x277F`，`uprank` 推 `PushItemCounts` 道具计数帧。
- 校验：`vertical_slice.py` 步骤 26g（锁定初始精灵/未知 uid/零值/截断/空包共
  18 条拒绝回 status2）；`persistence_check.py` phase 128 六条（解锁前缀与
  物理/非物理槽、非法/不足请求不落库、部分 levelExp/rankExp 持久化、升阶至
  rank 7 保留 levelExp、SIGKILL 后保留与重放拒绝）。

---

## 4.10 灵源装备额外属性 `cs_soulEquip_extra_z_attr` 0x60ED → 0x60EE（M54 A2 切片 7）

- 协议：`TK_GerManager::cs_soulEquip_extra_z_attr` 写 `{u64 targetID, u8 src}`；
  应答 `sc_soulEquip_extra_z_attr 0x60EE` 为
  `{u8 src, u64 targetID, u16 count, count×{u8 slot, u8 serverAttr, u32 value}}`。
  `TK_ZItemAttribute::Read` 先读 slot 再读 serverAttr（客户端 `serverAttrToClientAttr`
  转成显示属性）和 u32 值；`src == 1` 用阵型/养成消耗的 `getGerExtraAttr` 表，
  `src == 2` 用世界排行匹配的 `getWorldRankGerExtraAttr` 表。
- 配表：`xml/soulequip_book` 为 76 行 `id/type/bookid` TSV，Type 115/116/117/118
  （灵源火炮/腰带/戒指/项链）各允许 19 本 Type-119 词条书；Catalog 保留
  `soul_equip_books_` / `soul_equip_books_by_type_` 并暴露 `IsSoulEquipItemType`。
- 状态与聚合：`Role::item_soul_attrs` 每件 Type 115..118 物品存 1..6 槽
  `SoulEquipAttr{slot,type,value}`（服务端属性 id）；`WriteItemRecord` /
  `WriteEquipRecord` 把非空词条按 `{slot,type,value}` 写入属性数组。
  `EffectiveSoulEquipExtraAttrs` 只遍历训练师 `1000` 的 111..114 槽装备，
  取其中灵源装备词条按属性 id 求和（饱和到 u32），输出 `slot=0`、按属性升序。
  背包/其它位置/非灵源装备不计入；没有已装词条时 `count=0`。
- 请求校验：`src=1` 接受训练师 `1000` 或本人精灵 uid；`src=2` 接受任意目标并
  回同一聚合；`src` 非 1/2 或未知 uid 回显 `{src,targetID,count=0}`。截断/空包
  降级为 `{0,0,0}`。处理器只读，不改角色/推送/写库。
- 持久化：schema v77 新增 `item_soul_attr(role_id,item_id,slot,attr_type,
  attr_value)`，PK `(role_id,item_id,slot)`，`SaveItemSoulAttrs` 在 `SaveRole`
  事务内全表重写，`LoadItemSoulAttrs` 读回并清理非法/无主行，`ConsumeItem` 归零
  时清词条；v76→v77 幂等建表。
- 校验：`vertical_slice.py` 步骤 26h（7 条请求：本人精灵/训练师/未知 uid/src2/
  非法 src/空包/截断，校验回显和零行）；`persistence_check.py` phase 129 四条
  （schema v77 建表与背包/装备词条输出；111/112 已装词条聚合排除背包/121 槽、
  未知/非法/畸形无状态推送和 DB 改动；SIGKILL 保留聚合与词条；v76 回拨迁移
  重建空表且物品/装备保留）。

---

## 4.11 闪光分支升阶 `cs_pinkger_branch_up_rank` 0x35FD → 0x35FE（M54 A2 切片 8）

- 协议：`TK_GerManager::cs_pinkger_branch_up_rank` 写
  `{u64 gerUID, u16 branchTypeID, u16 foodCount, foodCount×u64 foodUID}`，
  期望应答 `sc_pinkger_branch_up_rank 0x35FE`；成功为
  `{u8 status=1, u64 oldUID, u64 newUID}`，失败仅 `{u8 status=2}`。
  客户端在成功分支上对第二个 u64 查队伍位置并清装备、对第一个 u64 清副官。
- 配表与分支规则：`Catalog::IsSuperGerRankBranchUpTarget(source_type, quality,
  branch_type)` 直接在 `evolution_more` 的外层键 `gerTypeID1` 中查
  `gerTypeID2` 并比较其 `rank == target->star`；`evolution_more` 两行为
  `37230→37230 rank6`（自分支）与 `37230→37250 rank6`，正好对应
  `PM_NodeGerRankUpInfo::refresh` 按当前品质枚举分支卡片的列表。`branch` 目标
  主表须存在且 `sub_star != 0`。目标在 `homeland.monster_uid` 或
  `home_cirrus[*].ger_id` 时拒绝（主阵允许，因为替换后保留槽位）。
- 成本与食物：沿用 `xml/superger_rank` 目标 `(type, star)` 行，`rewardtype 1` 的
  金币 `20007` 与道具栈数量合计，`rewardtype 2` 总数等于 `foodCount`；食物须
  非 0/非目标/不重复/不在主阵、非幻影、`level < 601`、逐槽 `food->star >=
  reward.rank`，并按 `IsSuperGerRankBranchType/IsSuperGerRankTreeFood` 双向判定
  同树。目标与食物校验失败、金币/道具不足、畸形或截断包均只回 `{u8 2}` 且不改
  状态。
- 状态变更：扣金币、消耗道具栈、删旧目标与全部食物，复制旧目标的等级/经验/
  资质/觉醒/巨化等字段生成新 uid 的 `type_id=branchTypeID`、`star=old+1` 精灵。
  `Repository::SaveRoleReplacingGer` 在 `SaveRole` 同一事务内于 `SaveGers` 分配新
  rowid 后，把 `role.formation`、`role.mirage_team`、`role.medals` 与
  `role.ger_crystals` 中旧 uid 全部迁到新 uid，并删除旧目标装备记录
  （`role.equips`，equips_dirty）；保存失败前整份 `Role` 快照回滚。
- 推送与持久化：成功 pre-push 新精灵 `0x28EA`、队伍 `0x28AC`（清装备时再
  `0x2984`），回包后推货币 `0x277D/0x277F`、消耗道具数 `0x2976`/`0x297b`、旧目标
  与食物逐只 `0x28BE` 及战力任务；无 schema 改动（仍 v77）。
- 校验：`vertical_slice.py` 步骤 26i（9 条非法/畸形拒绝）；`persistence_check.py`
  phase 130 六条（11 类非法目标/分支/食物与 5 类畸形包拒绝不改状态；37230 q6→
  37250 q7 新 uid 扣 40,000,000 金币+3200×32106+两本体、保留 level37/exp12345、
  主阵槽位与晶体迁移、装备清除并落库；SIGKILL 保留与重放拒绝；自分支 37230
  q6→37230 q7 再分配新 uid；金币不足 20,000,000 拒绝不扣；再次 SIGKILL 保留两
  结果）。

---

## 4.12 灵源装备融合/洗练/重铸/萃取链冻结（M54 A2 切片 9）

- 入口：`PM_LayerEquipmentTrain::onChangeType` 在训练师装备页（`this[0x250]==4`）
  tab 8/9/10/11 分别进入 `enterSoulEquipFuse/Reforge/Refine/Extract`，统一创建
  `PM_NodeEquipmentTrainFuse(mode)`，`setData` 首次发 `0x60e5 cs_soulEquip_item`。
- 协议（均来自 `Proto_soulEquip` 逐函数反编译）：
  - `0x60e1 cs_soulEquip_fuse(u64 mainUID,u64 materialUID)` → `0x60e2
    {u8 status, ItemData ReadFromEquipSteam}`（`sc_soulEquip_fuse`）；
  - `0x60e3 cs_soulEquip_fuse_commit(u64 itemUID)` → `0x60e4 {u8 status,u64
    newUID}`；
  - `0x60e5 cs_soulEquip_item(u64 itemUID)` → `0x60e6 {u64 itemUID,u16,u16}`；
  - `0x60e7 cs_soulEquip_reforge(u64 itemUID,u16 bookItemID,u8 slot)` → `0x60e8
    {u8 status}`；
  - `0x60e9 cs_soulEquip_refine(u64 itemUID)` → `0x60ea {u8 status,u16 count,
    count×{u8 slot,u8 serverAttr,u32 value}}`；
  - `0x60eb cs_soulEquip_extract(u64 itemUID,u8 slot)` → `0x60ec {u8 status,
    PM_RewardInfo}`；
  - `0x60ef cs_soulEquip_refine_commit(u64 itemUID)` → `0x60f0 {u8 status}`。
- 配表与成本取证：`Proto_soulEquip` 构造时唯一加载的表是
  `xml/soulequip_book.xb`（table 0x55，76 行 `id/type/bookid`，Type 115..118 各
  允许 19 本 Type-119 词条书）；`listMaterialReforge` 仅按此表白名单过滤 Type-119
  书。`PM_NodeEquipmentTrainFuse::init(int)` 硬编码：mode 9 reforge 成本 12601
  （物品名“词条锁”，描述“暂时不用，别卖！！！”）+ 1 本同类型词条书，mode 10
  refine 成本 12603（赋灵砂），mode 11 extract 成本 12602（萃取之刃），mode 8
  fuse 材料为同 Type 115..118 的非本体灵源装备；`showCost` 固定显示 `count/1`。
- 配表缺口：v9.7.1 396 张解码 xml 没有任何词条数值表/随机池/权重/次数表/萃取
  产物表；`xml/item/item` 的 Type 115..118 仅 4 件（7124..7127，带两条基础属性），
  Type 119 词条书 38 本（12501..12538，Star 5/6/7 分组）均无 `<Attribute>` 子项，
  12601..12603 为 Type 19 消耗品。`0x60e6` 返回的两个 u16 仅被 UI 用于显示差值
  （疑似可重铸/已重铸次数，但无配表与持久化语义），`0x60ea` 词条列表、`0x60ec`
  奖励行与 `0x60e2` 融合结果均无服务端可确定的数值规则；`PM_DataHelper::
  serverAttrToClientAttr` 只是属性 id 映射表，不含数值。
- 结论：客户端入口可达但核心数值/概率/产物/次数与成本服务端表全部缺失，无法形成
  真实闭环，7 条均冻结移入 `M54_CLOSURE_SCOPE.md` §6，不写空 handler；无代码、
  schema 改动，`vertical_slice` 547 / `persistence_check` 500 / `stub_report`
  353/903 不变。

---

## 4.13 饲育产蛋/孵化（M54 A2 切片 10）

- 入口与客户端事实：`PM_LayerBroodMain` 在 `PM_LayerHome`/`PM_TrainerProfManager`
  职业页（职业 2 饲育）进入，按 `PM_TrainerProfManager::getTrainerProfLevelByType(2)`
  显示产蛋/孵蛋席；`PM_BroodManager` 持有 `produceState +0x18`、`broodState +0x1c`、
  `productMachines +0x20`、`broodMachines +0x28`。`onServerMsgRecv` 处理 `0x41A2
  sc_trainerRear_brief`、`0x41A4 sc_trainerRear_info`、`0x41A7 sc_trainerRear_insert`、
  `0x41A9 sc_trainerRear_mature`、`0x41AB sc_trainerRear_accelerate`；节点
  `PM_NodeBroodProduct`/`PM_NodeBroodBrood` 保存 `machine[0x18]` 席号、`machine[0x20]`
  完成时间、`0x238` 行指针、`0x244` 点击锁与 `0x248` 奖励数组，成熟回包成功时播
  `"Default Timeline"` + `CCDelayTime(2.6)` + `showReward`。加速成本由
  `PM_NodeBrood*::confirmSpeedUp` 在客户端比较 `TK_RoleData::getGold() +
  getGoldBoune()`（钻石钱包 `+0x88/+0x8c`）与 `minutes*5` 后发
  `cs_trainerRear_accelerate(kind, machineId, minutes)`。
- 线序（全部 big-endian）：
  - `cs_trainerRear_brief 0x41A1` 空请求 → `0x41A2 sc_trainerRear_brief`：
    `{u8 produceState, u8 broodState}`；状态 = `min(1 + 已完成席数, 255)`，无完成席
    为 1，有完成席为 2（`doneCount = state - 1`）。
  - `cs_trainerRear_info 0x41A3 {u8 which}`（1 产蛋/2 孵蛋）→ `0x41A4`：
    `{u8 1, u8 which, u16 count, count×row}`；`row` = `{u8 sortIdx(0..count-1),
    u8 kind(1 产蛋/2 孵蛋), u16 entryCount, entries, u32 finish_at, u32 duration}`；
    产蛋 entries 固定 2 项 `{u32 parentTypeID, u8 quality}`（quality 取 `ger.star`），
    孵蛋 entries 固定 1 项 `{u32 eggItemID, u8 1}`；空席 entries 为 0 且后两 u32 为 0。
  - `cs_trainerRear_insert 0x41A6 {u8 slot, u8 kind, u16 count, count×u64 uid}`：
    产蛋 `kind=1` 需 `count=2`、两只均为本人精灵且 `parent1 != parent2`；孵蛋
    `kind=2` 需 `count=1`、uid 为蛋 itemID。成功 → `0x41A7 {u8 1, u8 slot, u8 kind,
    rowBody}`，产蛋随后逐只 `0x28BE` 删亲本、孵蛋 `PushItemCounts` 扣蛋；失败 →
    `{u8 status, u8 slot, u8 kind}`（status 2 非法/3 未完成/4 无资源/5 保存失败）。
  - `cs_trainerRear_mature 0x41A8 {u8 kind, u8 slot}` → `0x41A9 {u8 status, u8 kind,
    u8 slot, u16 rewardCount, rewardCount×{u8 rewardKind, u32 value}}`；成功
    `rewardKind=6`（道具，`value = eggItemID<<16 | 1`）用于产蛋、`rewardKind=7`
    （精灵，`value = typeID<<16 | 1`）用于孵蛋；未完成 status=3，非法 status=2。
  - `cs_trainerRear_accelerate 0x41AA {u8 kind, u8 slot, u16 minutes}` → `0x41AB
    {u8 status, u8 kind, u8 slot, u32 finish_at}`；成功扣钻石 `minutes*5` 并
    `PushCurrency`，完成席 status=3、钻石不足 status=4、非法 status=2；`minutes=0`
    原样回显不动钱包。
- 配表：`xml/item/trainer_career` 饲育职业（careertype 2，lvmax 5）决定席位数：
  lv0/1/2/3/4/5 → 0/2/3/4/6/8（`BroodSeatCapacity`）；`xml/item/egg_cultivate` 共 42
  行：21 条 `<product star1 star2 time itemid>` 决定父母星级组合的时长（`time` 240..840
  分钟、30 分钟步进，如 2+2=240、7+7=840）与产蛋随机池（逗号分隔 itemid 列表），
  21 条 `<egg itemid time img>` 决定各蛋 31001..31021 的孵化时长与图标；蛋物品
  Type 19、Stack 999999、SubStar 0。`Catalog::FindBroodProduct(starA, starB)` 对
  星级对称查表，`FindBroodEgg(itemID)` 查孵化时长。
- 状态与校验：`Role::brood_machines`（`BroodMachine{kind, slot, parent1_type,
  parent1_quality, parent2_type, parent2_quality, egg_item_id, finish_at, duration}`）
  保存每席配方快照与完成 Unix 秒/总时长（分钟×60），`finish_at > 0` 为占用；空闲席
  无数据库行。产蛋亲本校验 `BroodParentEligible` 排除主阵/幻影/家园环绕物/家园怪物、
  闪光 `sub_star!=0`、经验卡 Type 2..9、蛋与非法模板及 `ger.star != 0`（仅资质 0
  可作亲本）；孵蛋校验目标蛋在 `egg_cultivate` 有 `<egg>` 行、物品 Type 19 且背包
  有 1 个。产蛋成熟按 `FindBroodProduct` 的 itemid 池用
  `CombineNextSeed(role, ++next_combine_serial_)` + `std::mt19937_64` 滚出 1 枚蛋并发
  `PushItems`（新栈 `0x2975`/已有 `0x2976`）；孵蛋成熟查 `xml/general` 中对应星级
  池（star 2..7 的普通精灵，排除 Type 2..9 经验卡）生成 `ger.star=0`、level 1、
  exp 0 的新精灵，`role->gers.size() >= 200` 回 4，成功推 `PushGersNew`（`0x28EA`）。
  所有写操作前对整份 `Role` 拍快照，`SaveRole` 失败回滚并回 status 5；成功推
  `PushGerRemoved` ×2 / `PushItemCounts` / `PushCurrency` 与任务/战力刷新。
- 持久化：schema v78 新增幂等 `role_brood(role_id, kind, slot, parent1_type,
  parent1_quality, parent2_type, parent2_quality, egg_item_id, finish_at, duration,
  PRIMARY KEY(role_id, kind, slot))`；v77→v78 `CREATE TABLE IF NOT EXISTS`。
  `LoadBrood` 校验 kind∈{1,2}/slot<8/quality 范围并丢弃重复行，按是否清理标
  `brood_machines_dirty`；`SaveBrood` 在 `SaveRole` 同一事务内 DELETE 全表 +
  INSERT 占用席（跳过空闲席），失败并入 OR 链触发整事务回滚。`frame.hpp` 显式登记
  0x41A1→0x41A2、0x41A3→0x41A4、0x41A6→0x41A7、0x41A8→0x41A9、0x41AA→0x41AB；
  `main.cpp` self-test 覆盖五组映射。
- 验证：`vertical_slice.py` 新增 1 条（新角色无席时 brief/info 空与 insert/mature/
  accelerate 拒绝且不消费，并更新 B3 段落为真实空清单；共 548 PASS）；
  `persistence_check.py` 新增 phase 131 十一条（schema v78 建表、职业 2 开 3 席、
  产蛋 2010+2010 消耗双亲并写 14400 秒行、非法/未完成拒绝不保存、加速 5 钻/分与
  240 分钟封顶、成熟发 31001..31003 蛋并清席、孵化 31021 写 50400 秒行、加速孵化
  与分析、SIGKILL 保留、再加速 840 分钟成熟产出资质 0 星 7 精灵并清表、再次
  SIGKILL 重放拒绝、回拨 v77 删表迁移重建空表且保留精灵/蛋/钻石；共 511 PASS）。

## 4.14 协调训练师（M54 A2 切片 11）

- 客户端入口：功能 836（协调训练师，80 级开启）→ `PM_LayerBalanceTrainerMain`，
  `PM_BalanceTrainerManager` 注册应答 `0x54d9` / `0x54db`。
  `0x54d8 cs_balancetrainer_info` 空请求，回 `0x54d9 sc_balancetrainer_info`：
  `{u16 count, count × PM_BT_BalanceGer}`，`PM_BT_BalanceGer::Read` 为
  `{u32 gerTypeID, u32 tableID, u16 bodyCount, bodyCount × PM_BT_BodyPart}`；
  `PM_BT_BodyPart::Read` 为
  `{u32 positionID, u32 level, u32 level_max, u32 exp, u32 next_level_exp,
  PM_RewardInfo, u8 attrType, u64 attrValue}`，`PM_RewardInfo` 为
  5×`u32`（coin/role_exp/ger_exp/gold/reputation）+ `u16` 道具行
  `{u16 typeID,u16 level,u8 rank,u16 num}` + `u16` 精灵行 3×u16。
- 配表：解析 `xml/profession_coordination/` 的 4 张 TSV 表（`position_to_ger`
  57 个可训练精灵，每个 5 个部位，部位 id 为 1..6 中的 5 个；`position_level`
  6 个部位 × 0..100 级，level0 需 80 经验、level_max 阶梯 5/10/15…/100，
  attr_type 37..42（力量/智力/耐力/精神/感知/灵巧），attr_value 0..511；
  `ger_exp` 按 `(gerimportance, 品质)` 给经验：importance 70 品质 0 = 10、
  importance 71 品质 0 = 80 等；`item_exp` 对应 6 颗突破石 33109..33114，
  按部位顺序各 10 经验）。`xml/general` 与 `xml/supergeneral` 补
  `GerProto.importance`（`gerimportance`）；`serverAttrToClientAttr` 对
  ≥30 的属性 id 透传，因此 37..42 可直接下发。
- `0x54da cs_balancetrainer_levelup` 请求
  `{u32 gerTypeID, u32 positionID, u16 materialCount, materialCount × u64
  materialUID}`：非空材料把符合条件（7★ importance≤70 非闪光/神格/幻影、
  品质 0、`level≤1`、不在主阵/幻影队、不重复）的精灵按 `ger_exp` 累加经验，
  沿用客户端 `getNewLevelByAddExp` 的逐级扣除与 block cap 截断；空材料仅在
  `level == level_max`（且 <100）时为突破，消耗对应 33109..33114 石头 1 颗并
  进入下一 `position_level` 块（exp 归 0）。应答 `0x54db` 失败仅
  `{u32 status}`（2 通用失败，3 已满级），成功
  `{u32 1, u32 gerTypeID, u32 positionID, PM_BT_BalanceGer}`；材料精灵逐只发
  `0x28be` 删除推送，突破消耗发道具数量/删除推送，整份 `Role` 快照回滚。
- 持久化：schema v79 新增幂等
  `role_balance_trainer(role_id, ger_type, position_id, level, exp,
  PRIMARY KEY(role_id, ger_type, position_id))`，v78→v79 迁移；默认
  level0/exp0 不落行，`LoadBalanceTrainer` 校验范围并清理非法/重复行，
  `SaveBalanceTrainer` 在 `SaveRole` 同事务 DELETE+INSERT。
- 验证：`vertical_slice.py` 新增 1 条（info 57 模板 × 5 部位、7130 table_id 1
  pos2..6 映射 38..42；畸形/未知目标/缺失部位/未到阶 cap 空请求/未知 uid/
  品质 7 材料/重复 uid 全部拒绝且不消费，共 549 PASS）；`persistence_check.py`
  新增 phase 132 七条（种子品质 0 7★ importance70 精灵 70 只与 33110 突破石，
  拒绝 importance71/level2/quality7/非 cap 空请求，9 只→level1 exp10，
  SIGKILL 保留，61 只→level5 exp0 且 RewardInfo 显示 33110，空材料突破→
  level6 exp0 并扣 33110，SIGKILL 保留且重放旧 uid/非 cap 突破拒绝，回拨
  v78 删表迁移重建空表并回 level0；共 518 PASS）。

## 4.15 精灵养成（M54 A2 切片 12）

- 客户端入口：功能 921（精灵养成）→ `PM_LayerRaiseBegin` / `PM_LayerRaiseIncubate`
  / `PM_LayerRaiseEnd` / `PM_NodeRaise*`，`PM_RaiseManager` 注册 15 组非连续应答：
  `0x571D→0x5722`、`0x5723→0x5724`、`0x5725→0x5726`、`0x5727→0x5728`、
  `0x5729→0x572A`、`0x572B→0x572C`、`0x572D→0x572E`、`0x572F→0x5732`、
  `0x5733→0x5736`、`0x5737→0x5739`、`0x573A→0x573B`、`0x573C→0x573D`、
  `0x5743→0x5744`、`0x5745→0x5746`、`0x5747→0x5748`；旧客户端在 `+0x16C`
  累计在途请求计数，服务端必须对每个被接受的请求回包。
- 配表：解析 `xml/pet/` 的 9 张 TSV（UTF-8 BOM，`utf-8-sig`；含尾行替换字符，
  数值字段用 `leading_u32` 容错）：`pet_ger` 51 行（22 个基础形态 `%10==1`）、
  `pet_ger_exp` 2..100 级累计成长（100 级 1021535）、`pet_ger_map` 3 张冒险
  地图（1 青郁草原/2 堡箭冰原/3 凰滔火山）、`pet_ger_eat` 11 种果实（32118..32127
  五项属性 +1-3/+3-5、32128/32129 经验 12/25）、`pet_ger_effect` 1 成长获得%
  /2 饱食度消除时间-%/3..7 属性果实掉落（3→32124 智力、4→32123 力量、
  5→32125 敏捷、6→32127 速度、7→32126 体质）、`pet_ger_uprank` 29 条进化边与
  3 条中文条件、`pet_ger_unlock_ground` 4 场地（风默认；林/火/山需 4/8/12 次进化）、
  `pet_ger_raise_reward` 10 档场景积分奖励、`pet_ger_rank_reward` 5 档排名奖励。
  Catalog 新增 `PetRaise*Proto` 与 `FindPetRaiseGer/Uprank/Effect/Eat/Ground`、
  `PetRaiseLevelExp`/`PetRaiseLevelForGrowth`/`PetRaiseRewardForScore` 等查询。
- 状态模型与持久化：schema v80 新增三张幂等表 `role_pet_raise(role_id, end_time,
  adv_total, evolved_count, current_scene, current_pet)`、
  `role_pet_raise_scene(role_id, scene_id, unlocked, status, adv_status, adv_map,
  adv_pet, adv_end, adv_cost, adv_free)`、
  `role_pet_raise_pet(role_id, pet_uid, ger_id, level, growth, satiety,
  satiety_end, feed_count, quality, obtained_at, attr1..attr5, scene_id,
  scene_slot)`；`LoadPetRaise` 校验 satiety≤200/重复 uid/重复 (scene,slot) 并回填
  默认 4 场地（场地 1 默认解锁，status/adv_status/adv_free 默认 1），
  `SavePetRaise` 仅在 dirty 时在 `SaveRole` 同事务内三表 DELETE+INSERT，失败并入
  OR 链整事务回滚；v79→v80 迁移兼容回拨 fixture。
- 协议与行为（15 条）：
  - `0x571D cs_petRaise_info` → `0x5722`：回 `{u8 state, u16 scene_count, blocks,
    u32 end_time, u16 evolved, u8 current_scene, u16 current_pet, u16 current_ger,
    u8 current_quality}`；state 1 无场地/2 有场地/3 场景达成终局面板；
    `PetRaiseWritePetBlock` = `u16 uid,u16 ger_id,u16 level,5×(u8 key,u64 value),
    u16 satiety,u32 growth,u8 status,u32 satiety_end,u32 feed_count,u8 quality`，
    `PetRaiseWriteSceneBlock` = `u8 scene_id,u8 status,u16 count,pet blocks,
    u32 score,u8 adv_status,u16 adv_map,u16 adv_pet,u32 adv_end,u16 adv_cost,
    u8 adv_free`（仅 state>1 输出场地块）。
  - `0x5723 cs_petRaise_get_pet`（`{u8 scene,u64 item_uid}`）：`item_uid=0`
    仅限未拥有精灵时领 1 只随机基础形态（quality1）；否则扣背包 32132（quality
    1..4）或 32133（quality 3..5）得随机池新精灵，uid 由 `PetRaiseNextUid` 递增，
    单场 4 只、总上限 80；成功回 `{0, u16 uid, u16 ger_id, u8 quality}`，失败
    仅 `{u8 status}`。
  - `0x5725 cs_petRaise_free`（`{u8,u16}`）：放生自己场地内的精灵并回 `{u8 0}`。
  - `0x5727 cs_petRaise_feed`（`{u64 item_uid,u32 count,u8 scene,u16 pet_uid}`）：
    校验果实 32118..32129 与数量，按 `pet_ger_eat.FullValue` 累加饱食度/喂养次数；
    经验果按 `full_value*(exp_only?20:10)` 加成长（32129 每次 500），effect 1 按
    `(100+min(100,level))%` 放大成长、effect 2 按同百分比缩短饱食度间隔（基础
    3600s，下限 60s）；属性果从中文 `Desc` 解析 `lohi` 并 roll `low..hi` 加到
    1..5 属性；成长按 `pet_ger_exp` 反推等级（上限 100），饱食度封顶 200，
    `satiety_end = now + interval` 仅当饱食度≥100；回 `{u16 uid, u16 gainCount,
    gainCount×(u8 key,u64 value), u16 satiety,u32 satiety_end,u32 feed_count}`
    （只有实际增加的非零属性进入 gain 列表，可为空）。
  - `0x5729 cs_petRaise_upgrade_info`（`{u8 scene,u16 uid}`）→ `0x572A`：
    `{u16 uid, 3×(u16 count,u8 index...)}` 输出筛选后的可进化任务索引；
    中文条件解析覆盖精灵等级/训练师等级/时间/喂养次数/天赋点/同时拥有精灵/
    上阵数量/饱食度区间/冒险时间/属性及属性差值；`0x572B cs_petRaise_upgrade`
    仅当三项条件全满足且存在上行进化边时进化：五属性各加 `5*min(5,quality+1)`、
    quality+1、ger_id 换成目标、`evolved_count+1`，回 `{u8 status,u16 uid,u16
    ger,[5×(u8 key,u64 bonus)],[5×(u8 key,u64 value)],u32 feed_count}`；无上行边
    时 `PM_NodeRaiseEvolve` 本身拒绝点击。
  - `0x572D cs_petRaise_all_pet` → `0x572E`（`u16 count + u16 ger_ids`）；
    `0x572F cs_petRaise_pet_master`（`{u16 map}`）→ `0x5732`（`u16 count +
    {u16 rank,u32 score,string name}`）；`0x5733 cs_petRaise_my_pet` → `0x5736`
    （`u16 count + {u16 ger,u32 obtained_at,u16 level,u32 growth,u8 flag,u32
    value,u16 item_count}`，value 由 effect 3..7 映射属性果实 id）；
    `0x5737 cs_petRaise_rank`（`{u8 type}`）→ `0x5739`（`u8 type,u16 count,
    rank rows + self row`）。
  - `0x573A cs_petRaise_adventure`（`{u16 map,u8 scene,u16 uid}`）→ `0x573B`：
    放置 1 只精灵冒险，时长 `map_id * 3600` 秒、成本 `min(0xFFFF, duration)`，
    回 `{u8 status [,u8 scene,u32 end,u16 cost,u8 free]}`；`0x573C
    cs_petRaise_adventure_award`（`{u8 scene}`）→ `0x573D`：到期按 map_id 发
    `coin=map_id*1000`、蛋（`min(100,20*map_id)%`，map≥3 用 32133）、effect 果实
    `1+level/10`、成长 `+map_id*1000`，并累加 `adv_total += map_id*3600`；
    `0x5743 cs_petRaise_end_reward`（`{u8 scene}`）→ `0x5744`：场景积分
    `Σ growth/10` 查 `pet_ger_raise_reward` 发奖并清空该场全部精灵、重置场地行；
    `0x5745 cs_petRaise_unlock_scene`（`{u8 scene}`）→ `0x5746`：按
    `pet_ger_unlock_ground` 检查已进化次数（4/8/12）后解锁，只只回单字节 `{u8 status}`
    （0 已解锁/成功，1 失败；客户端 `PM_RaiseManager` 统一按在途计数收包，不读取
    负载字段，该单字节为服务端状态约定）。
  - `0x5747 cs_petRaise_replace`（`{u16 uid}`）→ `0x5748`：切换当前展示/出战精灵，
    回 `{u8 status}`；`0x573F/0x5741/0x5742` 为服务端推送 id（饱食度/精灵更新/
    场地状态）。
  - 所有变更 handler 在整份 `Role` 快照下修改，成功 pre-push 道具/货币/背包帧
    （`PushItems`/`PushItemCounts`/`PushCurrency`）并 `SaveRole`（同事务
    `SavePetRaise`），失败回滚快照；日志前缀 `[world] pet raise ...`。
- 验证：`vertical_slice.py` 新增 1 条（新号 `pr40` 依次走 info/get_pet/free/feed/
  upgrade_info/upgrade/all_pet/my_pet/pet_master/rank/adventure/unlock/end_reward
  与 replace，实名断言各帧字段、错误状态与背包消耗，共 **550 PASS**）；
  `persistence_check.py` 新增 phase 133 三条（种子两宠物+喂养 2 次+场景 1 冒险写
  三表并核对行字段、SIGKILL 保留喂养/属性/冒险状态；SQL 改 evolved_count=4 后
  0x5745 解锁场景 2 幂等、再次 SIGKILL 保留且重放旧持久字段一致；回拨 v79 删除
  三表迁移重建空表并重置 info，共 **521 PASS**）；`stub_report --no-log` 当前
  **374 implemented / 882 stubs**。

## 4.16 队伍标签/图标（M54 A2 切片 13）

- 客户端入口：`PM_NewTeamManager::onServerMsgRecv` 处理五组通用 `request+1` 应答：
  `0x28c0 cs_ger_set_icon → 0x28c1`、`0x28c2 cs_ger_buy_tag → 0x28c3`、
  `0x28c4 cs_ger_set_tag → 0x28c5`、`0x28c6 cs_ger_change_tag → 0x28c7`、
  `0x28cf cs_ger_saved_tag → 0x28d0`；`PM_NodeNewTeamChooseIcon` 的
  `onOKClicked` 在 `chosenTagIndex < getMaxTag()` 时发 `buy`，否则保存当前编队后
  发 `set_tag`；`sc_ger_pos_list` 读完后会立刻用当前 tag 发 `cs_ger_saved_tag`。
- 线序（`reverse/code/readable/PM_NewTeamManager/*.c` 与 ELF 反汇编确认，
  `protocol.yaml` 对 `0x28c4` 的单字节描述有误）：
  - `0x28c0 cs_ger_set_icon`：请求 `{u16 n, n×{u8 tag,u8 icon}}`；应答为空
    （客户端 `sc_ger_set_icon` 读完 8 字节即返回 1，不改其它状态），覆盖服务端
    tag→icon 映射；拒绝 `n>40`、tag≥10、重复 tag、尾随字节。
  - `0x28c2 cs_ger_buy_tag`：请求 `{u8 tag}`；应答 `{u8 status}`（1 成功 /
    2 钻石不足 / 3 非法）。只接受 `tag == team_tag_max` 且 `<10`，扣 100 钻石
    （本地闭环常量 `kTeamTagBuyDiamondCost = 100`，本机无成本/阶梯配表，沿用
    `M53_HOMEBOSS` 先例并在 `world.hpp` 注明），成功后递增 `team_tag_max`，
    记 `kDailySpendDiamond` 并 pre-push 货币 `0x277F/0x277D` 与消费任务帧。
  - `0x28c4 cs_ger_set_tag`：**上传整份编队快照**，请求
    `{u8 tag, u16 mainN, mainN×{u8 pos,u64 gerUID,u16 itemCount,
    itemCount×{u8 pos,u64 itemUID}}, u16 lieuN, 同形, u8 formationType}`；
    应答 `{u8 status}`（1 成功 / 2 失败）。校验 tag<10、精灵归属与主阵 pos
    1..8 / 副官 pos 1..128 唯一、条目 uid 属于背包道具或奖章、尾随字节。
  - `0x28c6 cs_ger_change_tag`：请求 `{u8 tag}`；应答 `{u8 status} + 上阵行 +
    副官行 + u8 formation_type`（客户端直接复用 `sc_ger_pos_list_readList` 与
    `sc_ger_lieu_pos_list_readList` 解析同一缓冲）。要求 tag<10、tag<max 且该
    tag 已保存；成功后重置 `formation`（保留 `kTrainerEquipGerId` 训练师装备）、
    清空全部 medal 的 `ger_id/slot`，把快照里的 item uid 作为
    `EquipRecord{item_id, ger_id, pos}` 穿回、奖章 uid 找到对应奖章并设
    `slot = clamp(pos-1,0,7)`；失败回滚整份 `Role` 快照。
  - `0x28cf cs_ger_saved_tag`：请求 `{u8 tag}`；应答 `{u16 mainN, mainN×{u8 pos,
    u64 gerUID,u16 itemCount, itemCount×{u8 pos,u64 itemUID}, u16 diamondCount,
    diamondCount×{u8 pos,u64 itemUID}}, u16 lieuN, 同形（客户端只读 u16 0 的
    副官钻石计数）, u8 formationType}`；未保存/空快照回 `u16 0`。
  - `WriteGerPosListPayload` 尾部追加 `u8 now_tag,u8 max_tag,u16 iconCount +
    {u8 tag,u8 icon}×n`，与客户端 `sc_ger_pos_list` 尾部读取顺序一致。
- 状态与持久化（schema v81）：`domain.hpp` 新增 `kTeamTagSlotCount = 10`、
  `TeamTagItem/TeamTagMember/TeamTagSnapshot`，`Role` 增
  `team_tag_snapshots[10]`、`team_tag_icons[10]`、`team_tag_now/team_tag_max`、
  `team_tags_dirty`；`repository.cpp` 升 `kSchemaVersion = 81`，v80→v81 迁移建
  四张幂等表 `role_team_tag_state(role_id,now_tag,max_tag)`、
  `role_team_tag(role_id,tag,icon_id,saved,formation_type)`、
  `role_team_tag_member(role_id,tag,kind,pos,ger_uid)`、
  `role_team_tag_entry(role_id,tag,kind,member_pos,entry_kind,ord,entry_pos,entry_uid)`；
  `LoadTeamTags` 校验范围/重复并置 `team_tags_dirty = !clean`，
  `SaveTeamTags` 在 `SaveRole` 同事务 DELETE+INSERT 四表，失败并入 OR 链回滚。
- 验证：`vertical_slice.py` 新增 1 条 5 步（畸形/未解锁/钻石不足不落状态；买
  tag 扣 100 钻并推 `0x277F/0x277D`、图标表覆盖与重复拒绝；`set_tag` 存快照后
  `saved_tag` 回放主/副官/道具/奖章与阵型、坏道具不破坏 tag0；`change_tag`
  换上阵与装备并回显、切回恢复、锁定/尾随拒绝；买满 10 槽后归零再买回 2，
  共 **555 PASS**）；`persistence_check.py` 新增 phase 134 三条（会话行为并
  直查 SQLite 四表行与 `PRAGMA user_version=81`；SIGKILL 重载并 `change_tag`
  回放后二次 SIGKILL 保留；回拨 v80 删四表迁移重建空表并重置状态，共
  **524 PASS**）；`stub_report --no-log` 当前 **379 implemented / 877 stubs**。

---

## 4.17 精灵皮肤（M54 A2 切片 14）

- `PM_GerSkinManager` 皮肤列表/选择与 `cs_item_use` Type-19 解锁闭环（无独立
  `0x2900 cs_ger_skin_unlock` 入口：callers=0 且与已实现的
  `cs_ger_up_intelligence` 冲突，见 §6）。
- 请求/应答：
  - `0x28bc cs_ger_skin_list`：请求 `{u64 gerUID}`；应答 `0x28bd {u64 gerUID,
    u16 skinCount, skinCount×u32 skinID, u16 stateCount, stateCount×u32 state}`
    （0 未拥有 / 1 已拥有 / 2 当前选择；客户端 `sc_ger_skin_list` 还会对已选
    skin 强置 2）。未知 gerUID/畸形包回显 `{u64 0, u16 0, u16 0}`。
  - `0x28f6 cs_ger_skin_select`：请求 `{u64 gerUID, u32 skinID}`；应答 `0x28f7`
    失败仅 `{u8 2}`、成功 `{u8 1, u64 gerUID, u32 skinID}`；`skinID=0` 表示
    使用默认皮肤。目标需为本人精灵、已解锁（`role_ger_skin`）且
    `SuperGer_Skin_2.ger_id` 与精灵类型或其 `gertype_remap` functionid 834
    暗金形态匹配（如 37010/47010 共用 1051..1054）。
  - 解锁：`cs_item_use 0x2979` 支持真实客户端 `{u64 uid, u32 count}` 12 字节
    布局（兼容旧 16 字节经验药布局）。Type-19 皮肤物品（`xml/item/item` 的
    id 1001..1381 且在 `SuperGer_Skin_2` 表内）要求 count=1、未拥有、持有
    Stack=1 物品；成功消耗 1 个、写入 `role_ger_skin`、同事务保存、push
    `0x28d1 sc_ger_skin_unlock {u32 skinID}` 并回 `{u8 1, u64 uid, u32 count}`；
    重复使用/数量不为 1 回 `{u8 2}` 且不消耗。
- 配表：`xml/SuperGer_Skin` 42 行（`catalog` 记录 39 个有 owner 的皮肤 id）与
  `xml/SuperGer_Skin_2` 39 行 `skinid → ger_id`（末行含 UTF-8 替换符，按行首
  数字抽取）；`xml/gertype_remap` functionid 834 提供 34 条暗金↔基础类型映射。
  `Catalog::FindGerSkinOwner` / `GerSkinIdsForType` / `IsGerSkinForType` 提供
  查询（列表排序输出）。
- 状态与持久化（schema v82）：`Ger::skin_id`（u32，默认 0）写入
  `WriteGerSnapshot` 与 Alpha 同步镜头；`Role` 增
  `owned_ger_skins`/`ger_skins_dirty`；`repository.cpp` 升 `kSchemaVersion = 82`，
  v81→v82 条件 `ALTER TABLE ger ADD COLUMN skin_id INTEGER NOT NULL DEFAULT 0`
  （`PRAGMA table_info(ger)` 检查）并 `CREATE TABLE IF NOT EXISTS role_ger_skin(
  role_id, skin_id, PRIMARY KEY(role_id,skin_id))`；`LoadGerSkins` 校验范围/重复，
  `SaveGerSkins` 在 `SaveRole` 同事务 DELETE+INSERT，失败并入 OR 链回滚。
- 验证：`vertical_slice.py` 新增 1 条 3 步（列表按类型/暗金 remap 过滤与未拥有
  state、畸形/未知/未解锁/跨类型选择拒绝；Type-19 物品单次使用消耗、push
  0x28d1、重复使用不扣；选择 1051/1052、默认 0、暗金 47010 选 1051、38090 选
  1381 与 `sc_ger_info`/Alpha 快照 skin_id 回显，共 **558 PASS**）；
  `persistence_check.py` 新增 phase 135 三条（直查 `role_ger_skin`/`ger.skin_id`/
  `item` 与 v82；SIGKILL 后 ownership/选择保留并再选 0→1052；回拨 v81 删表并
  DROP COLUMN `ger.skin_id` 启动迁移重建、所有 skin_id 归 0 且重新选择未拥有回 2，
  共 **527 PASS**）；`stub_report --no-log` 当前 **381 implemented / 875 stubs**。

## 4.18 精灵特训（M54 A3 切片 15）

- `PM_SpecialTrainingManager` 五条主流程命令与线序（应答均为 `请求+1`，`frame.hpp`
  显式登记，`main.cpp` self-test 覆盖）：
  - `0x5bcd cs_special_training_info → 0x5bce sc_special_training_info`：
    请求 `{u64 gerUID}`；应答 `{u64 gerUID, u16 roomCount, roomCount×{u8 roomId,
    u16 masterCount, masterCount×{u32 instructorId, u32 monsterTid, u8 quality,
    u16 rewardCount + WriteRewardValue…, u16 costCount + WriteRewardValue…,
    u8 active}, u16 buffCount, buffCount×{u32 instructorId, u32 stack},
    u32 proficiency, u32 threshold, u8 level}, u32 retrieveCost, u32 refreshCost,
    u32 nextRefresh}`。未知/畸形 ger 回空列表骨架。
  - `0x5bcf cs_special_training_refresh → 0x5bd0 sc_special_training_refresh`：
    请求 `{u8 roomId, u64 gerUID, u32 token}`，`token` 须等于当前
    `special_training_next_refresh`；扣 50 钻石重摇单个营地（其余营地不动）。
  - `0x5bd1 cs_special_training_fight → 0x5bd2 sc_special_training_fight`：
    请求 `{u8 roomId, u32 instructorId, u64 gerUID, u32 token}`；用本人精灵
    `MakePlayerActor` 对 5020 确定性 1v1 `ResolveBattle`，应答
    `{u16 1, WriteStructDatas(...), u16 rewardCount + WriteRewardValue…}`（首条
    胜利；失败 `{u16 1, …, u16 0}`），胜利把该教官置 `active=0` 并给
    `1×20323`（终极教官给 3×20323）。
  - `0x5bd3 cs_special_training_study → 0x5bd4 sc_special_training_study`：
    请求 `{u8 roomId, u32 instructorId, u64 gerUID}`；消耗 1×20323
    （特训学习器）加 10 熟练/层，校验前置营地 `31→11`、`32→12`、`42→41`
    与满级（100 熟练 / 10 级）。
  - `0x5bd5 cs_special_training_retrieve → 0x5bd6 sc_special_training_retrieve`：
    请求 `{u8 roomId, u32 instructorId, u64 gerUID, u16 count}`；按 20 钻石/层
    取回已学 buff 并清对应层。
- 状态码：1 成功 / 0 非法参数或过期 token / 2 钻石不足 / 4 道具不足 /
  5 满级或前置营地等级未达。
- 配表：`xml/sPractice` 7 营地（11 初级攻击、12 初级防御、21 装备精通、
  31 高级攻击、32 高级防御、41 符文精通、42 远古符文），`xml/sPractice/instructor`
  46 教官池（1101-1103/1201-1203/2101-2111/3101-3105/3201-3205/4101-4104/
  4201-4208 与 `10001..10007` 终极教官占位），`Catalog::special_training_rooms()`
  / `FindSpecialTrainingRoom` / `IsSpecialTrainingInstructor`。
- 资格：精灵 importance ≥ 73（粉/闪光 73、暗金 74），来自函数类型 847 文本与
  `getGerImportance()` 0x49/0x4a 比较；不合资格回 status 0。
- 状态与持久化（schema v83）：`Role` 增 `special_training_camps`（营地×6 教官槽 +
  `ultimate_available`）、`special_training_buffs`（ger→room→instructor→stack）、
  `special_training_next_refresh/roll/dirty/buffs_dirty`；`repository.cpp` 升
  `kSchemaVersion = 83`，v82→v83 `CREATE TABLE IF NOT EXISTS
  role_special_training_state(role_id,next_refresh,roll)` /
  `role_special_training_camp(role_id,room_id,ultimate_available)` /
  `role_special_training_master(role_id,room_id,slot,instructor_id,monster_tid,
  quality,active)` / `role_special_training_buff(role_id,ger_id,room_id,
  instructor_id,stack)`；`LoadSpecialTraining`/`SaveSpecialTraining` 同事务
  DELETE+INSERT，变更前整份 `Role` 快照回滚。
- 本地闭环常量（无配表证据）：刷新 50 钻、取回 20 钻/层、6 小时刷新周期、
  每级 10 熟练、满级 10 级 / 100 熟练、战斗卡面 5020 品质 0、学习消耗
  1×20323、战斗奖励 1（终极 3）×20323。
- 推送：所有状态变更前 pre-push `0x5bce sc_special_training_info` 以重建面板，
  再按命令推货币（`0x277f`/`0x277d`）/道具数量（`0x2976`）/新道具
  （`0x2975`）。
- 验证：`vertical_slice.py` 新增 1 条 7 步（info 7 营地/教官池/成本/不合格与畸形；
  refresh 50 钻单营地重摇与坏 token；study 消耗 20323 + 双推送；前置门槛
  status 5 不扣料、11 号营地升级解锁 31；retrieve 40 钻 2 层；fight 确定性胜利 +
  structDatas + 1×20323 + 教官隐藏 + 重放/过期/不合格拒绝；付费刷新恢复阵容且
  buff 保留、钻石轨迹收在 860，共 **566 PASS**）；`persistence_check.py` 新增
  phase 136 五步（直查四表与 v83、SIGKILL 保留、SQL 置满熟练切终极教官
  10007/3 奖励、击杀落 `ultimate_available=0`、再次 SIGKILL 保留、回拨 v82 删表
  迁移重建空表，共 **532 PASS**）；`stub_report --no-log` 当前
  **386 implemented / 870 stubs**。

## 4.19 双打联赛（M54 A3 切片 16）

- `PM_DoubleBattleManager` + `TK_GroupData` 十组请求/应答均为 `请求+1`
  （`frame.hpp` 显式登记，`main.cpp` self-test 覆盖），另有 sign 成功后的推送
  `0x52ec sc_doublematch_fight`：
  - `0x502a cs_generalteam_info → 0x502b sc_generalteam_info`：请求空；单机无组队，
    回 solo 队伍 `{u8 2, u8 teamType=1, u64 teamID=roleID, u32 leaderID,
    u16 0(u32 列表), u16 1, member×{u32 roleID, string name, u8 sex, u32 head,
    u8 title, u16 level, u128 fightPower, u32 position=1}}`。
  - `0x52d3 cs_doublematch_lineup → 0x52d4 sc_doublematch_lineup`：空请求；回
    `{u8 1, u16 1, member×{u32 roleID, string name, u8 sex, u8 title, u32 head,
    u32 skin, u16 level, u32 title2, u16 gerCount, gerCount×{u32 pos, u32 unused,
    WriteGerSnapshot, u16 equips, WriteEquipRecord×n}}}`。
  - `0x52d8 cs_doublematch_update_lineup → 0x52d9`：请求 `{u16 n, n×{u64 gerUID,
    u32 pos}}`（pos 1..6 或 101..106，cap 6）；按 pos 排序存本人队伍，回同 0x52d4
    载荷；状态 1 成功/2 计数非法/3 非法精灵或槽位/4 保存失败。
  - `0x52db cs_doublematch_sign → 0x52dc sc_doublematch_sign`：空请求；校验
    `can_battle_time` 与 lineup，用阵容生成确定性镜像 AI（敌方 attack/HP 减半）
    `ResolveTeamBattle`，胜 +30 / 负 -10 分，查 `xml/doublebattle` 7 段位表推导
    `rank_type/rank_level`，扣一次次数并写 `role_double_battle_record`（4×
    `PM_DoubleBattleRole` 行 + `structDatas` replay）；成功后回 `{u8 1}` 并
    post-push `0x52ec {u16 4, 4 role rows, u8 flag0, u8 flag1, structDatas,
    u32 timestamp}`；状态 1 成功/3 已报名/5 次数耗尽/7 无阵容/8 保存失败。
  - `0x52dd cs_doublematch_cancel → 0x52de`：空请求；幂等清报名回 `{u8 1}`。
  - `0x52df cs_doublematch_times_buy → 0x52e0`：空请求；金币买次数
    `{u8 status[, u16 canBattleTime, u32 nextBuyCost]}`，起步 10000、每次 +5000、
    `can/max +1`、上限 20；1 成功/2 金币不足/3 达上限或保存失败；成功 pre-push
    `0x277d` 金币。
  - `0x52e1 cs_doublematch_roleinfo → 0x52e2`：空请求；`{u8 1, u8 rankType,
    u16 rankLevel, u32 score, u32 canBattleTime, u32 nextBuyCost, u32 seasonTime,
    u32 rankNum, u32 maxTime, u32 localRank, u32 lastRank, u8 lastGrade,
    u16 lastGradeLevel, u32 lastScore}`。
  - `0x52e3 cs_doublematch_rankinfo → 0x52e4`：请求 `{u8 listType, u32 page,
    u32 count}`；`{u8 1, u8 listType, u32 page, u16 n, role rows, u32 total}`；
    listType 1..3 回本人当前行，listType 4（上赛季）首次赛季滚动前为空；非法
    type 回 `{u8 0, u32 0}`。
  - `0x52e7 cs_doublematch_record_list → 0x52e8`：请求 `{u32 cursor, u8 listType,
    u32 count}`；`{u8 1, u16 n, n×{u64 recordID, players_blob, u32 timestamp},
    u32 nextCursor, u8 listType, u32 total}`，最新在前分页；非法回
    `{u8 0, u32 0, u8 0, u32 0}`。
  - `0x52e9 cs_doublematch_replay → 0x52ea`：请求 `{u64 recordID}`；成功
    `{u8 1, structDatas, u8 flag0, u8 flag1}`、未知/畸形仅 `{u8 3}`。
- `PM_DoubleBattleRole::create` 行序：`{u32 roleID, string name, u8 sex, u8 title,
  u32 head, u16 level, u32 serverID, u8 rankType, u16 rankLevel, u32 score,
  u32 rankNum, u32 scoreChange, u8 vip}`；玩家行取本人，其余三行固定合成
  `Ally` / `RivalA` / `RivalB`（roleID `0x80000001..3`）。
- 配表：`xml/doublebattle` 的 `<rank type name …><level num score/>…<rewards>
  <reward rewardtype rewardvalue rewardnum/></rewards>` 7 段位（类型 1 英勇青铜
  0/100/200/300/400/500，其余每 5 级 600/1100/…）；`Catalog::double_battle_ranks()`
  / `FindDoubleBattleRank` / `ResolveDoubleBattleRank(score,&type,&level)`，解析
  `<rank>` 块到 `DoubleBattleRankProto{type, name, levels, rewards}`。
- 状态与持久化（schema v84）：`Role::double_battle`（`signed_up`, `score`,
  `can_battle_time`, `max_time`, `next_buy_cost`, `season_time`, `rank_type`,
  `rank_level`, `rank_num`, `local_rank`, `last_rank`, `last_grade`,
  `last_grade_level`, `last_score`, `last_sign_time`, `day`, `record_seq`,
  `lineup`, `records`）+ `double_battle_dirty`；`repository.cpp` 升
  `kSchemaVersion = 84`，v83→v84 `CREATE TABLE IF NOT EXISTS
  role_double_battle_state(role_id PK, …)` /
  `role_double_battle_lineup(role_id, pos, ger_id)` PK `(role_id, pos)` /
  `role_double_battle_record(role_id, record_id, timestamp, win, flag0, flag1,
  players_blob BLOB, fight_blob BLOB)` PK `(role_id, record_id)`；
  `LoadDoubleBattle`/`SaveDoubleBattle` 同事务，记录按 `record_seq` 裁剪 20 条；
  全部变更整份 `Role` 快照回滚。
- 本地闭环常量（无配表证据）：每日 5 次、购买上限 20、首次 10000 金币、每次
  +5000、胜 +30 / 负 -10、赛季 7 天、记录上限 20、阵容上限 6、空阵容按主阵/背包
  补满；AI 战力按玩家镜像减半。
- 验证：`vertical_slice.py` 新增 6 步（solo 队伍/初始周期/阵容排序与非法拒绝；
  五次 sign 全胜 + `0x52ec` 4 角色行与 4 战斗机 + 分数 150/段位 1-1 + 次数耗尽
  status 5；rankinfo 各类型；record_list 分页/最新在前与 replay 成功/未知/畸形；
  cancel + times_buy 10000/15000 与金币不足；补金币后 13 次购买到 max 20 /
  next 85000 / 上限 status 3 与金币收口，共 **572 PASS**）；
  `persistence_check.py` 新增 phase 137 三条（直查三表与 `user_version=84`；
  SIGKILL 保留分数 60/次数 3/阵容/战报且 replay 可用、times_buy 扣 10000 金币；
  回拨 v83 删三表启动迁移重建空表并重置周期/战报，共 **535 PASS**）；
  `stub_report --no-log` 当前 **396 implemented / 860 stubs**。

## 4.20 道馆系统冻结（M54 A3 切片 17）

- `PM_MapHallsManager` 九条协议均来自同一套“联盟大赛道馆”玩法，切片 17 完成
  0x5eec/0x5eed 与 0x5ef4/0x5ef5 的请求/应答/入口取证，并连同同 owner 其余 7 条
  一起按 M54 规则冻结（无代码/handler/schema 改动，保留 generated stub）：
  - `0x5eec cs_halls_badge`（空请求）→ `0x5eed sc_halls_badge`：`onServerMsgRecv`
    清空 `std::map<Halls_ID,u8>` 后读 `u16 count`，再逐条读 `count×u8` 以 1..count
    为 key 插入；`PM_NodeBadgeDisplay::onResetWnd` 按 key 1..8 显示徽章，
    `PM_LayerLeagueContestSign::onResetWnd` 用 `map::at(hallID)` 判断报名/道馆状态。
    客户端入口为 `PM_NodeBigZoomMapEntrance::onClick` /
    `PM_LayerBigZoomMapEntranceIntroduction::onClick` / `PM_FunctionManager::
    taskFunctionJump`(0x356) 进大地图时发；唯一生产这些徽章位的是
    `sc_halls_challenge 0x5ef3`（`{u8 badgeFlag,u8 hallID}` → `map[hallID]=flag`），
    因此单独实现本读接口没有可成立的持断状态源。
  - `0x5ef4 cs_halls_apprentice(u8 hallID)` → `0x5ef5 sc_halls_apprentice`：
    `sc_halls_apprentice` 读 `u8 status`；`status < 2` 时读
    `TK_NetStructFight::sc_fight_request` + `PM_RewardInfo::create`，`status==1`
    再读 `u8 hallID` 并把 `myJob` 设为 `{hallID,jobType=2}`，2..8 只弹通用消息。
    入口 `PM_LayerHallsMain::commitApprentice` 由 `onApprenticeClick` 弹窗确认后
    发，但主面板 `PM_LayerHallsMain` 只能由 `sc_halls_main_info 0x5eef` 创建
    （`PM_NodeHallsEntrance::onEnterClick` 同时发 `0x5efb` + `0x5eee`，并受
    `PM_LeagueContestManager+0x18 < 0xc` 限制），且面板 init 必须拿到
    `PM_HallsMainInfo` 的馆主/首席弟子 `p_evilIrrupt_fight_player` 行。
  - `protocol.md` 把 `0x5ef5` 简写为 `u8,u8`，与实际可变长（status + 战斗/奖励 +
    条件 `u8 hallID`）不符；status 2..8 的客户端分支仅调用
    `TK_Message::showMessage`，没有可区分的服务端错误码语义。
- 同 owner 其余 7 条同属该跨角色玩法、且互相依赖：
  `0x5eee→0x5eef sc_halls_main_info`（回 `u8 hallID,u8 challengeCount` + 馆主/首席
  两份完整玩家快照）、`0x5ef0→0x5ef1 sc_halls_fight_data_view`（`TK_DataTeamCompare`
  对比馆主/首席队伍）、`0x5ef2→0x5ef3 sc_halls_challenge`（挑战馆主/大师姐，
  `status<2` 带战斗+奖励+`u8 badgeFlag,u8 hallID`）、`0x5ef6→0x5ef7 sc_halls_job`
  （`u8 hallsID,u8 jobType`）、`0x5ef8 cs_halls_fight_data_view_dtl → 0x28cb`
  （共享他人队伍详情）、`0x5ef9→0x5efa sc_halls_rank_list`（两段玩家行列表：
  学生榜 + 自己）、`0x5efb→0x5efc sc_halls_reward_preview`（两段
  `PM_RewardInfo`：挑战奖励 + 每日奖励）。
- 配表取证：解码 XML 中唯一道馆表 `xml/halls` 仅 12 行/8 个 `<hall ID=1..8>`，
  字段为 `mapId/name/nameres/hallres/hallname/badge/badgeres/efcccb/bgpath` 展示
  资源；`xml/function_rule` 规则 859 只有说明文本（8 馆、挑战馆主得徽章、拜师打
  强化大师姐、馆主按 99%..70% 弱化、每日 20:00 馆主/学徒收益），没有结构化数值。
  `xml/dojangchapter`/`dojang_rank_reward` 属于已落地的 M11 `0x27f5..0x27fb` 章节
  道馆，与本 owner 无关。缺：馆主/首席/学徒的玩家快照与轮换来源（由
  `PM_LeagueContestManager` 联盟大赛决出，但该 owner 全部仍是 generated stub）、
  挑战与每日收益奖励表、大师姐强化队伍/战力、每日收益邮件 1210/1211 金额。
- 冻结结论：协议线序与客户端入口可确认，但 0x5eec 的徽章状态、0x5ef4 的战斗/
  奖励/拜师状态均无配置与跨角色状态来源，且依赖未实现的联盟大赛赛季；无法形成
  真实可验收闭环，9 条全部不写空 handler，保留 generated stub 并登记
  `M54_CLOSURE_SCOPE.md` §6。无代码/schema 改动，`vertical_slice` 572 /
  `persistence_check` 535 / `stub_report --no-log` 396/860 不变。

## 4.21 3V3 积分赛展示查询冻结（M54 A3 切片 18）

- 入口与可达性：`xml/functions` 与 `xml/courtmoudle` 的 3V3 入口为 function/court
  type 206、`unlocklv=45`（`vip="1"`）；`PM_FunctionManager` 创建
  `PM_3v3MatchInterface`，其 `onLoadingScene`、`PM_NodeEntranceIndexUnit::
  onResetWnd`、`PM_RefreshManager::function3v3` 与 `createFunctionDialog` 都先发
  `0x34db cs_team_new_status` 与 `0x34bd cs_team_pk_info`；面板页签 1/2/3 分别由
  `PM_3v3MatchMain::onPage2Clicked/onPage3Clicked/onPage4Clicked` 以 10 秒节流发
  `0x34c6 cs_team_rank` / `0x34cc cs_team_self_record` / `0x34c9 cs_team_record`。
  ctor 加载 `xml/3v3Match` 并注册 0x34be/34c0/34c2/34c4/34c7/34ca/34cd/34d0/
  34d1/34d2/34d4/34d6/34dc 回调。
- 协议（按 `SerBuffer` 读取顺序而非 `protocol.md` 的扁平列表）：
  - `0x34bd cs_team_pk_info` 空请求，客户端请求对象把应答 id 设为 **0x34c0**
    （`request+3`）；另有服务器主动推送 `0x34be sc_team_pk_open`。`0x34c0
    sc_team_pk_close` 把本地 `open` 置 0，随后读 `u128 selfFightPower, u32
    selfScore, u32 selfRank, u32 nextTimestamp, u16 memberCount, memberCount×
    PM_3v3MatchMember`。`0x34be sc_team_pk_open` 置 `open=1`，读 `u128
    selfFightPower, u32 selfRank, u32 selfScore, u8 refreshSelf, u8
    refreshOther, u16 myCount+members, u16 enemyCount+members, u32 colosTime`。
    `protocol.yaml/md` 对 0x34be 的字段列表多出重复 u32/u8，对 0x34c0 等漏掉
    count 后的成员行，实现时必须以反编译 reader 为准。
  - 成员行 `PM_3v3MatchMember::read` 为 `u32 roleID, u128 fightPower, u8 sex,
    u8 title, u32 head, u16 level, string name, u8 vip`（纯玩家资料，不含精灵/队伍
    数据）；`PM_3v3MatchMember2` 只多读 `u8 isDead`。
  - `0x34c6 cs_team_rank` → `0x34c7 sc_team_rank`：读取 `u32 selfRank, u16
    count, count×PM_3v3RankMember`，行序 `u32 roleID, u128 fightPower, u8 sex,
    u8 title, u32 head, u16 level, string name, u32 score, u32 rank, u8 vip`；
    客户端读完后 `reverseObjects`。请求仅在页签 2 且距上次 >10 秒时发出。
  - `0x34c9 cs_team_record` → `0x34ca sc_team_record`：读取 `u16 count,
    count×PM_1v3Record`，行序 `u8 isWin, u32 time, string winName, string
    godName, u16 idCount, idCount×u64`。这是页签 4 的“他人战报”流
    （`showPageOtherRecord`），与页签 3 的自己战报 `0x34cc cs_team_self_record →
    0x34cd PM_3v3Record` 分离；行尾 u64 列表就是回放 id，点击回放走
    `PM_3v3ReportUnit::cs_team_fight_replay 0x34d3`（自己战报走 0x34d5）。
- 配表取证：`xml/3v3Match` 仅 3 个 Pileum、11 个 Background、3 个 Order
  图片资源，`PM_3v3MatchConfig` 只按 rank 键取角标/背景；`xml/function_rule`
  functionType 206 仅是一段中文规则（45 级开放、开放 2 天休息 1 天、初始 15 次
  每小时回 1、可用钻石购买次数、KOF 制且胜者残血保留、胜方获金币经验、每击败
  1 个对手得 1 积分、赛季结束按积分排名邮件发徽章、战前可拖拽顺序），没有可
  机读的赛季起始时间、匹配/队伍规则、积分与金币经验公式、段位/排名奖励表、
  购买次数价格表。`xml/email_system` tid 1071 只有标题/正文模板（`@(0)@` 排名、
  `@(1)@` 积分占位），不含奖励内容表；`xml/role_vip_config` 只有 `pvpteampkmax`
  各 VIP 的购买上限（0/3/5/7/…/35），无单次价格/数量；`xml/union/union_technology`
  108000.. 仅描述“增加3V3积分赛的金币产出”，无当前可解析数值。`xml/commonconfig`
  与其余 396 张表中没有任何 3v3 赛季/排行/战报/奖励表。
- 服务端现状缺口：`world.cpp` 写 `role_info` 字段 48/49/50（`setTeamPkTimes`/
  `setTeamPkBuyTimes`/`setNextTeamPkTime`）恒为 0；`0x27b1
  cs_role_teampktimes_info → 0x27b2 sc_role_teampktimes_info` 仍是 generated
  stub（应答布局 `u8 timesOnce, u16 limit, u16 count, count×u16 costs`），
  `0x27b0 sc_role_update_teamPkTimes` 没有推送源；`cs_role_buy_energy` 服务端
  只特判 type 7，其余按体力购买次数继续走 `role_buyenergy` 价格表，客户端
  3V3 用的 type 8 会被误当体力次数；`PM_3v3MatchInterface` 的 8 条请求
  (`0x34c1/0x34c3/0x34c6/0x34c9/0x34cc/0x34cf/0x34db` 与 `PM_3v3ReportUnit`
  的 `0x34d3/0x34d5`) 全部是 generated stub；Role/repository/catalog 无任何
  3v3 赛季、积分、排名、队伍、战报或回放存储。
- 冻结结论：`0x34bd/0x34c6/0x34c9` 是跨玩家 3v3 赛季状态、总排行榜与他人战报
  回放流的纯展示查询；单机单账号且缺赛季/奖励/匹配/战报配置与任何写接口时，
  只能返回空表或编造数据，无法形成真实可验收闭环。三条按规则冻结并移入
  `M54_CLOSURE_SCOPE.md` §6，不写空 handler、保留 generated stub；同 owner
  其余写接口（刷新/战斗/调序/自己战报/回放等）仍留在 A3b-core 待整体设计，本次
  不改动。无代码/schema 改动（仍 v84），`vertical_slice` 572 /
  `persistence_check` 535 / `stub_report --no-log` 396/860 不变。

## 4.22 极限挑战与无尽之塔冻结（M54 A3 切片 19）

### 极限挑战 `PM_ExtremeFightManager`（7 条）

- 入口与可达性：`xml/functions` 与 `xml/courtmoudle` 中 `type=838`
  （`unlocklv=95`，`xml/functions` 名称“极限挑战”、court 名称“极限试炼”）；
  `PM_LayerProvingMain::onFunctionClick` 对 `0x346`（838）调用
  `PM_ExtremeFightManager::getInstance + cs_extremeFight_info`，
  `PM_LayerProvingMain::onServerMsgRecv` 引用了 `PM_ExtremeFightManager` 与
  `PM_LayerExtremeFightMain::create`；主面板 `onServerMsgRecv` 注册 0x57e8 并在
  `status==2` 时提示并关闭；邀请面板 `PM_LayerExtremeFightInvite` 注册 0x57ea
  （刷新列表）与 0x57ec（关闭）。因此入口代码可达，但受 95 级与双人队伍状态约束。
- 配表已有：`xml/exchapter` 50 关（1..50），每关 12 个 `{monster_id,monster_rank}`
  与 5 个 `{reward,rewardnum}` 奖励槽（金币 20007 500000..5400000，另有
  14/15/23/24/140/143 等道具）及 `npc_speak`；`xml/exchapterreward` 含
  `rankreward1` 11 档（1..999999 名，金币 1000万..300万 + 20147/20148 + 称号
  148/145/149/146/53/59/54/60/55/63）与 `rankreward2` 8 档（金币 300万..100万 +
  15/55/59/60/63 等），由 `initConfig` 装载两表与 `xml/exchapter.xb`（table 0x24）。
- 协议与线序：全部 7 条均仍是 generated stub，且客户端请求→应答存在多处非连续：
  `0x57e5 cs_extremeFight_info → 0x57e8 sc_extremeFight_info`（+3；另有
  `0x57f4 → cs_extremeFight_info` 触发刷新与 `cs_extremeFight_info` 的加载/按钮
  调用点）；`0x57e9 cs_extremeFight_mirrorList → 0x57ea`；
  `0x57eb cs_extremeFight_chooseMirror(u32) → 0x57ec`（空体）；
  `0x57ed cs_extremeFight_buyCount → 0x57ee`；`0x57ef cs_extremeFight_fight →
  0x57f0`（SC 战斗请求包，非普通应答）；`0x57f1 cs_extremeFight_rank(u8) →
  0x57f3`（+2）；`0x57f5 cs_extremeFight_refreshMirror → 0x57f6`。
  - `0x57e8` 按 `sc_extremeFight_info` 读取：`u32 currentStage`（0xffffffff 表示
    无当前关，`refreshEnemy` 据此切显示）、`u16 buyCostGold`（`confirmBuyCount`
    用 `gold+goldBoune` 与该值比较）、`u8 challengeCount`、`u8 assistCount`、
    `u8 status`（==2 时主界面提示关闭）、`u32 nextRefresh`、`u16 selfGerCount +
    rows{u32 gerTypeID,u16 quality,u32 level}`、`u32 teammateRoleID`（0 表示无
    队友）、`string teammateName`、`u32 teammateHead`、`u128 teammatePower`、
    `u16 teammateLevel`、`u16 teammateGerCount + 同形精灵行`、`u8 flag`、
    `u32 timestamp`；`refreshMyself`/`refreshFriend` 用这些精灵行渲染 8 个
    `TK_NodeGer`，`refreshEnemy` 按 `currentStage` 从 `exchapter` 行取怪物。
  - `0x57ea` = `u16 count` + `count×{u32 roleID,string name,u32 head,u128 power,
    u16 level,u16 gerCount,gerCount×{u32 gerTypeID,u16 quality,u32 level},u8 flag}`。
  - `0x57ee` = `u8 status`；仅 `status==0` 追加 `u8 newChallengeCount,
    u16 nextCostGold`，客户端只回写 `+0x1e/+0x1c`；状态 1/2 仅通用提示。
  - `0x57f0` = `u8 status`；`status==0` 追加 `TK_NetStructFight::sc_fight_request`
    与 `PM_RewardInfo`，客户端以 `fight_type=0x1b` 打开
    `PM_LayerDoubleBattle::scene` 并再次请求 info；状态 1..7 仅提示。
  - `0x57f3` = `u8 rankType`（选 0/1 两个榜）+ 自己行 + `u16 count + count×行`，
    行字段为 `u16 rank,u32 roleID,string name,u32 head,u8 sex,u8 title,u16 level,
    u8 vip,u16,u32,u32`（`sc_extremeFight_rank` 逐字段读入 `PM_ExtremeFightRank`）。
  - `0x57f6` = `u8 status`（0/1 均只提示）+ `u32 timestamp`。
- 规则缺口：`xml/function_rule` functionType=838 仅中文说明（两人一组、每周一
  10:00 刷新与发排名奖励、与双排相同的队长布阵规则、每日挑战/助战次数次日
  10:00 刷新、可钻石购买且次数保留到副本重置、双方各自独立关卡进度、挑战者
  扣 1 挑战且队友扣 1 助战、通关奖励+随机助战奖励与每日助战上限、至少 10 关 /
  10 次助战才上榜且每 10 分钟整理排行、无队友可邀镜像且镜像不布阵不计助战、
  非极限模式组队只能打镜像）。没有任何可机读数值：赛季 epoch/周期、每日重置
  时间、初始挑战/助战次数、购买次数上限与价格阶梯（客户端仅在 0x57ee 回传
  `nextCostGold`，初始值无来源）、镜像刷新费用与候选池/随机规则、关卡通关的
  挑战/助战次数扣除与失败消耗、助战奖励随机池/每日上限、排行榜排序与积分/
  进度公式、双榜结算与邮件发奖/领取状态、`exchapterreward` 的发放时机均缺。
- 状态缺口：全 7 条 handler 为 generated stub，`frame.hpp` 未登记这些非连续
  映射；Role/repository/catalog 无极限挑战关卡进度、挑战/助战/购买次数、镜像
  列表、队伍/助战关系、排行或奖励领取表；`PM_LayerExtremeFightMain` 依赖
  `TK_GroupData::getTeamType`（组队系统）与双排布阵，均无本地状态；单账号无法
  产生跨玩家组队/镜像与双榜排行。
- 冻结结论：入口代码可达且有两张配置表，但完整闭环依赖跨玩家组队/镜像/双榜
  排行，且赛季周期、次数成本、镜像刷新、助战奖励与排行发奖均无配表或状态来源；
  不写空 handler，7 条保留 generated stub 并登记延期。

### 无尽之塔 `PM_EndlessTowerManager`（10 条）

- 入口与可达性：`xml/functions`/`xml/courtmoudle` 没有 `type=849` 条目；仅
  `xml/function_rule` functionType=849 描述“不定时全民闯塔活动”。实际入口由
  `PM_NodeActivityEntryAll::onResetWnd/onServerMsgRecv` 在
  `PM_EndlessTowerManager::isOpen()` 为真时创建 `PM_NodeEndlessTowerEntrance`；
  `isOpen` 用 `serverTime` 比较管理器 `+0x18/+0x20`（来自 `sc_rushTower_time
  0x5c32` 的首尾 u32），`canBreak` 比较 `+0x18/+0x1c`。`onClick` 在开启时发
  `0x5c33 cs_rushTower_worldProgress`，收到 `0x5c35` 后 `showFunction` 创建
  `PM_LayerEndlessTowerWorld`；未开启时提示并重发 `0x5c31 cs_rushTower_time`。
  因此入口完全由服务器下发时段控制，目前服务端 stub 返回全 0 时不可开。
- 配表缺口：`PM_EndlessTowerManager::initConfig` 仅 `return 1`，构造函数也不
  加载任何表；全部 decoded xml 中无塔/层/奖励/商店/增益表（仅规则 849 中文
  说明：两阶段闯塔/展示、全服累计层数奖励、个人层数排名邮件奖励、每层掉勇气
  勋章、展示期商店兑换、随机攻击/生命/奥义百分比加成累计、概率跳层、每日
  刷新次数、失败扣次数、钻石买次数）。规则没有关卡怪物/层数上限、掉落与累计
  奖励表、商店条目/价格/限购、增益类型与百分比/概率、跳层概率、次数上限与
  购买价格、活动起止与结算时间。
- 协议与线序（全部 10 条仍为 generated stub 且 6 条非连续）：
  `0x5c31 cs_rushTower_time → 0x5c32 sc_rushTower_time`（3×u32 时段）；
  `0x5c33 → 0x5c35 sc_rushTower_worldProgress`（+2；读 `u32 total/u32?`、
  `u16 count+rows{u32,u32,PM_RewardInfo}`，客户端按层显示全服奖励）；
  `0x5c36 cs_rushTower_rank(u8) → 0x5c38 sc_rushTower_rank`（+2）；
  `0x5c39 cs_rushTower_rankReward → 0x5c3a`（`u16 count +
  rows{u32,u32,PM_RewardInfo}`）；`0x5c3b cs_rushTower_info → 0x5c3d
  sc_rushTower_info`（+2；`u32 current/u16 count+rows{u16 type,u32 value}+
  u32+u16`）；`0x5c3e cs_rushTower_towerPlayer(u32) → 0x5c3f`（+1，玩家层数
  行）；`0x5c40 cs_rushTower_fight → 0x5c41 sc_rushTower_fight`（客户端
  `sc_rushTower_fight` 是 4 字节空函数）；`0x5c42 cs_rushTower_buyFightCount →
  0x5c43`（`u8 status`，0 时追加 `u16 newCount`）；`0x5c44 cs_rushTower_shop →
  0x5c45`（`u16 count + PM_Anniversary4_ShopItem::Read` 行）；
  `0x5c46 cs_rushTower_shopBuy(u32,u32) → 0x5c47`（`u32 status, u32 itemID,
  u32 newStock?`，成功更新对应商品库存）。`rank`/`towerPlayer`/`shopBuy` 还带
  全局 `+0x88` 进行中请求计数防重。
- 状态缺口：Role/repository/catalog 无塔层数/最高层、挑战次数、购买次数、
  勇气勋章/商店库存、增益累计、排行/全服累计或领奖状态；`onServerMsgRecv` 也
  未解析战斗结果（`sc_rushTower_fight` 空体）。全服累计与世界排行属跨服/全服
  展示，单账号无法产生真实数据。
- 冻结结论：活动完全由服务器驱动的全服排行/累计活动，无任何本地配表，且缺
  所有关卡/掉落/商店/增益/次数/结算数值；不写空 handler，10 条保留 generated
  stub 并登记延期。

两条 owner 共 17 条按切片 19 冻结，无代码/schema 改动（仍 v84），
`vertical_slice` 572 / `persistence_check` 535 / `stub_report --no-log`
396/860 不变。

## 4.23 王者争霸（华丽大赛）余量冻结（M54 A3 切片 20）

- 入口与既有状态：`PM_LayerKingRaceInterface::getFunctionType()` 返回 `0xd0`
  （208），对应 `xml/functions` 与 `xml/courtmoudle` 的 208“华丽大赛”
  `level=45`；但客户端 `PM_LayerKingRaceInterface::createEntryDialog @0x1764778`
  恒返回 0，主城赛场菜单无入口（M36 已记录）。M36 已落地 4 组协议/持久化断言：
  `0x3481 cs_race2_info → 0x3482`（空赛季 11 字节）、`0x3485 cs_race2_openclose
  → 0x3486`、`0x348b cs_race2_knockout_fighter → 0x348c`（20 行演示淘汰赛
  对阵）、`0x3496 cs_race2_get_fight_rec → 0x3497`（空应答）。
- 本次余量 7 条全部仍是 generated stub：`0x3483 cs_race2_sign(u8) → 0x3484`、
  `0x3487 cs_race2_arena_fighter → 0x3488`、`0x3489 cs_race2_fight(u32,u8) →
  0x348a`、`0x348d cs_race2_get_gamble → 0x348e`、`0x348f
  cs_race2_do_gamble(u32,u32,u32) → 0x3490`、`0x3491 cs_race2_final_info →
  0x3492`、`0x3498 cs_race2_cancel_sign → 0x3499`（`protocol.md` 漏 0x3499 行，
  `protocol.yaml` 记 `ReadUINT8`）。
- 客户端入口/线序取证：
  - `sign` 仅由 `PM_LayerKingRaceSignUp::onCommitClick` 在选中赛区（4 个赛区之一）
    后发出；`sc_race2_sign` 读 `u8 status`（1 提示并重发 `cs_race2_info`，2/3
    提示）。`cancel_sign` 仅由 `onCancelClick` 确认框发出，确认框用
    `PM_LayerKingRaceInterface::getNowPriceForCancelSign` 读字段 `+0xb0`；
    `sc_race2_cancel_sign` 读 `u8 status`（1 提示并重发 info，2/3/4 仅提示）。
    注意：`sc_race2_info 0x3482` 尾部 u32 读入 `+0xb0`，实为**取消报名价格**，
    不是 lastReplayID；lastReplayID 是 `+0xb4`，仅由 `cs_race2_get_fight_rec`
    客户端本地写入。空赛季下两者均为 0，M36 既有 11 字节断言不受影响。
  - `0x3487` 空请求，`sc_race2_arena_fighter` 读 `u16 count +
    count×arena_fighter`；`arena_fighter::read` 为 `u32 roleID,string name,
    u8,u8,u32,u128,u8,u32,u32,u16,u32`。`cs_race2_arena_fighter` 被
    `PM_LayerCourtMain/TK_SceneMain/PM_LayerWorld/TK_LayerEventEmperor/
    TK_Layerkingrule/PM_LayerKingRaceKnockOut(New)` 的服务器消息回调以及
    `PM_LayerKingRaceInterface::onLoadingScene` 多处在阶段切换/挑战后重发，用于
    刷新 0x3488 的 `this+0x48` 选手列表。
  - `0x3489 cs_race2_fight(roleID, u8 flag)` 由 `PM_NodeKingRaceKnockOut/
    RoleInfo::onChallengeClick` 发出；`sc_race2_fight 0x348a` 由淘汰赛面板
    `onServerMsgRecv` 解析为 `u8 status`，`status==1` 时再读
    `u8 myDice, u8 enemyDice, u16 count`，`count!=0` 时读
    `TK_NetStructFight::sc_fight_request`，把 fight_type 设为 0x15、按
    `arena_fighter::setdice` 写入骰子并打开 `PM_KingRaceBattle::scene`，随后重发
    `cs_race2_arena_fighter`；status 2..7 只弹提示。
  - `0x348d` 空请求；`sc_race2_get_gamble` 读 `u16 count +
    count×gamble_info{u32,u32,u32,u32,u8}`，随后固定读 8 组 `{u32,u32}`
    （中间还读一个 u16 但未使用）。`0x348f` 请求 `{u32 param1, u32 targetRoleID,
    u32 amount}`（`PM_NodeKingRaceGamble::onCommitClick` 取节点字段 + 目标选手
    roleID），应答 `sc_race2_do_gamble` 仅 `u8 status`（1..7 全部只弹提示）。
  - `0x3491` 空请求，`sc_race2_final_info` 读 `u16 count +
    count×arena_fighter`，第一个 fighter 的 roleID 被写入 `kingID` (`+0xe8`)；
    `PM_LayerKingRaceFinalResult::init` 打开 `gui_kingrace_winner.ccbi` 后请求。
- 配表与规则缺口：可用资料只有 `xml/race` 帮助文案与 `xml/function_rule`
  functionType=208 文案，且互相矛盾：`xml/race` 写 33 级、6 阶段（报名/淘汰/
  小组/八强/半决赛/决赛）、小组 3 轮、八强后五局三胜、决赛与季军同日、押注
  18:00 截止；`function_rule` 208 写 45 级、7 阶段（增加主城赛场/荣耀殿堂）、
  小组 12:00-18:00 4 组×4 人共 6 轮取前 2、单场押注上限 100W/200W/400W/800W、
  押中返 2 倍本金、按冠军/亚军/季军/第4/5-8/9-16/参与奖邮件发奖。decoded xml
  中没有任何可机读的赛程时间表/阶段 epoch、赛区分组与种子、晋级榜 4 席 NPC/
  对手阵容、各区战力前 4 名单、单场战斗骰子/结算规则、取消报名价格公式、
  竞猜赔率/注额档位/结算与返还、邮件奖励物品与数量、荣耀殿堂/称号状态；仅有
  `xml/race` 文案与 `xml/functions`/`courtmoudle` 入口配置，`king_box`/
  `king_buff` 属其他系统。
- 状态缺口：Role/repository/catalog 无赛季阶段、赛区报名、淘汰赛晋级榜、
  小组/淘汰对阵与竞猜下注、骰子战报、荣耀殿堂、邮件发奖状态；除 M36 的 20 行
  硬编码演示淘汰赛外无任何选手/阶段数据来源。7 条全部保留 generated stub。
- 冻结结论：原 UI 入口 `createEntryDialog` 返回 0，余量 7 条均为跨服周赛的
  报名/对阵/竞猜/决赛操作且无赛程、奖励、赔率或玩家池配置；不写空 handler，
  登记延期。无代码/schema 改动（仍 v84），`vertical_slice` 572 /
  `persistence_check` 535 / `stub_report --no-log` 396/860 不变。

## 4.24 赏金/史诗副本（M54 A3 切片 21）

- 落地 5 条真实协议（`PM_BountyManager`，5 stubs / 16 callers；入口
  `xml/functions` + `courtmoudle` type 837“史诗副本”30 级，同组 714/811/812
  分别映射 type 1/3/2）：
  - `0x3BC7 cs_bounty_self_info → 0x3BC8`（无参）：回 `u16 3` + 三层
    `{u8 remaining,u8 bought,u8 type}`、`u16 30` + 每 boss
    `{u16 chapterID,u8 opened,u8 passed,u8 rewarded}`、`u16 100` + 100 条
    `u16` 购买价格阶梯、`u32 fresh_time`、`u16 30` + 每 boss
    `{u16 chapterID,u64 nowBlood,u64 totalBlood}`。
  - `0x3BCA cs_bounty_changllenge → 0x3BCB`（请求按客户端
    `cs_bounty_changllenge.c` 读 `{u16 chapterID,u8 type}`，`protocol.yaml`
    只记了 `short`）：校验 boss/层/解锁/已开启/未通关/次数后，以章节 boss
    副本（`boss_dungeon_id`，缺省取章节最后一个副本）复用标准战斗管线
    （`MakePlayerActor`/`MakeEnemy`/`MakePlayerTeam`/`MakeEnemyTeam` +
    `ResolveTeamBattle`/`ResolveBattle` + `WriteTeamStructDatas`/
    `WriteStructDatas` + `InsertBattle`）；成功扣 1 次、标记 passed、按同层
    文件顺序开启下一 boss，通关第 10 个时解锁下一层并开启其首个 boss；
    回 `{u8 status,u16 chapterID,structDatas,u16 chapterID,u64 nowBlood,
    u64 totalBlood}`。
  - `0x3BCC cs_bounty_buy_times → 0x3BCD`（请求 `{u8 type,u8 count}`）：
    按 `BountyPriceForIndex(bought+i)` 累计扣金币，上限 `kBountyPriceCount=100`
    且每层购买数不可越界，推 `PushCurrency`；回
    `{u8 status,u8 type,u32 remaining,u32 bought}`。
  - `0x3BCE cs_bounty_buy_get_reward → 0x3BCF`（请求按客户端读
    `{u16 rewardID,u8 type}`）：匹配 boss 的 `reward_id`/`id`，要求 passed
    且未 rewarded；`GrantRewards` 发放 `bountyrreward` 行（如 1001 =
    coin 800000 + 80×20035 + 40×20044），推 `PushItems`/`PushCurrency`；
    回 `{u8 status,u16 1,PM_RewardInfo}`（`protocol.yaml` 只描述了前两字段）。
  - `0x3BD3 cs_bounty_get_unlock → 0x3BD4`（无参）：回 `{u8 unlockedTier}`。
- 配表：`Catalog` 扫描 `xml/bounty/bounty_dungeon` 的三层 30 个
  `<boss id boss_name boss_ico1 description rewardid normal open empty/>`
  （`tier = dun_id`、`order` 为层内 0 基序号、`next_id` 按文件顺序串联）与
  `xml/bounty/bountyrreward` 的 30 组 `rewardid` 奖励行（全部
  `rewardtype=1`）；boss `id`/`rewardid` 同时作为章节 `chapterID` 与
  `rewardID`，章节及 boss 副本复用现有 `xml/chapter` 解析结果。
- 状态与持久化：新增 `Role::bounty`（`cycle_end`、`unlocked_tier=1`、
  3 层 `{remaining=10,bought=0}`、`map<chapter_id,{opened,passed,rewarded}>`）
  与 `bounty_dirty`；schema **v85** 新增 `role_bounty_state`、
  `role_bounty_tier`、`role_bounty_unit` 三表与 v84→v85 幂等迁移；
  `LoadBounty`/`SaveBounty` 接入角色加载与保存事务，所有写操作先做整份
  `Role` 快照回滚，再同事务 `SaveRole`。
- 两处无本地配表数值按最小闭环常量固定并在 `world.hpp` 注释登记：
  周期 `kBountyCycleSeconds=3*24*3600`（首次请求从 `now` 起算，过期后重置
  三层与 boss 并只开启各已解锁层首个 boss）；100 级购买价格阶梯
  `BountyPriceForIndex(i)=min(50,10+(i/10)*5)`；boss 血量展示
  `kBountyBossHp=1000`，通关后 `nowBlood=0` 否则 `1000`（与 type 837 规则
  “不会保留关卡血量”一致）；`xml/allbuy` 无 bounty 行，无法从本地配表读取
  价格。
- 验证：`frame.hpp` 显式登记 5 组 cmd→resp，`main.cpp` self-test 覆盖；
  `vertical_slice.py` 新增 3 条（信息/购买/通关/领奖/解锁与推送形状），
  `persistence_check.py` 新增 Phase 138 三条（直查三表、SIGKILL 后保留、
  回拨 v84 删三表迁移重建并保留角色）；全量 `vertical_slice` **575 PASS**、
  `persistence_check` **538 PASS**、`stub_report --no-log` **401 implemented /
  855 stubs**（-5 桩）、schema v85。
- 注意：本项与既有“悬赏任务”大厅逻辑（`onBountryStart` / `home
  bounty_info` / `post_bounty` / `0x4eec`）是两套不同系统，勿混淆。

## 4.25 次元空间冻结（M54 A3 切片 22）

- 范围：`PM_DimensionSpaceManager` 10 条（`0x5d5d/0x5d5f/0x5d61/0x5d63/0x5d65/
  0x5d68/0x5d6a/0x5d6d/0x5d6f/0x5d71`，18 个静态调用点），入口
  `xml/functions` + `courtmoudle` type 851“次元空间”20 级，`allowShow=1`、
  `getFunctionType()=0x353`，但 `createEntryDialog @0x135855c` 恒返回 0
  （与王者争霸相同的原 UI 入口阻塞）。
- 客户端协议/状态取证：
  - `0x5d5d cs_DimensionSpace_info → 0x5d5e`：无参；`sc_DimensionSpace_info`
    读 `u8 state,u32 startTime,u32 endTime,u8 selectStar,u8 firstEnter`；
    `state==2` 且 serverTime 在 `[start,end]` 内时客户端立即发
    `0x5d61 cs_DimensionSpace_maininfo`。info 由
    `PM_DimensionSpaceInterface::onEntryClicked`、
    `TK_SceneLoading::initDataOnFrame`、`PM_RefreshManager::functionDimensionSpace`
    发出。
  - `0x5d5f cs_DimensionSpace_select(u8) → 0x5d60`：`sc_select` 仅读 1 字节
    并丢弃，无客户端状态更新；由 `PM_LayerDimensionSpaceSelect::onButtonClick1`
    选择难度/星级时发出，且是唯一不经 `checkTime` 限制的写请求。
  - `0x5d61 cs_DimensionSpace_maininfo → 0x5d62`：`sc_mianinfo` 读
    `u16 dungeonID, u32 monsterID, u16 monsterQuality, u16 rewardDungeonID,
    PM_RewardInfo dungeonReward, u8 selectStar, u32 dimensionPower,
    u32 atkPercent, u32 hpPercent, u8 fightCount, u16 powerGainCount +
    powerGainCount×u8, u16 lastDungeonID`；客户端 `onResetWnd` 用这些字段渲染
    怪物卡/层数/能量/攻血百分比/战斗次数/奖励。
  - `0x5d63 cs_DimensionSpace_fight(u8,u8) → 0x5d64`：`sc_fight` 首字节
    `status`（1 提示 20000135）；0 时再读 `u8 flag`、`TK_NetStructFight::
    sc_fight_request`（客户端设 `fight_type=0x1b`）、`PM_RewardInfo`、
    `u16`；`flag==2` 打开 `TK_SceneGame` 战斗，`fight_result` 写入
    `+0x54`（1/2），否则只把奖励数组存入 `+0x70`；失败/胜利后按标志弹
    21200177。由 `onControlButton1`（lastDungeonID）、`onControlButton2`
    （fightCount/skipFight）与 `sendMsg` 发出。
  - `0x5d65 cs_DimensionSpace_attr_cfg → 0x5d67`：无参；`sc_attr_cfg` 读
    `u16 count + count×{u8,u8,u8}` 三元组列表（写入 `+0x78` 向量）；
    `PM_LayerDimensionSpacePowerUp::ccTouchEnded` 以 `row[0]`（属性类型）、
    `row[1]`（是否消耗/倍率标记）和计算出的能量值调用 add_attr。
  - `0x5d68 cs_DimensionSpace_add_attr(u8,u8,u32) → 0x5d69`：
    `sc_add_attr` 读 `u8 status`；status==0 再读
    `u32 atkPercent,u32 hpPercent,u32 dimensionPower`（对应 +0x44/+0x48/
    +0x40），status==1 弹 21000188。由 `PM_LayerDimensionSpacePowerUp::
    ccTouchEnded` 发出，是能量强化属性入口。
  - `0x5d6a cs_DimensionSpace_reward → 0x5d6c`：`sc_reward` 读
    `u8 rewardPos, u8 rewardDrawCount, u16 count + count×PM_DimensionSpaceReward
    {u8 entryId, PM_RewardInfo reward, u8,u8}, u8 curProcess, u8 maxProcess`，
    随后按 `DimensionSpaceRewardCmp` 排序；`+0x58` 为客户端提示标志，
    `checkNewRewardDrawTimes` 置 1 后下一次 reward 触发 21200180 提示。
    由 `checkNewRewardDrawTimes`、`PM_LayerDimensionSpaceMain::onButtonClick3`、
    `PM_LayerDimensionSpaceSelect::onButtonClick2` 发出。
  - `0x5d6d cs_DimensionSpace_refresh_reward → 0x5d6e`：无参；`sc_refresh_reward`
    仅读 `u8 status`（1 弹 50000061）；由 `PM_LayerDimensionSpaceReward::
    sendMsg` 刷新奖励池时发出。
  - `0x5d6f cs_DimensionSpace_roll → 0x5d70`：无参；`sc_roll` 读 `u8 status`
    （1 弹 50000011）；status==0 再读 `PM_RewardInfo`（滚动的奖励）、
    `u8 rewardPos`、`u8 rollNum`。由 `PM_LayerDimensionSpaceReward::goRoll`
    拨骰子抽取时发出。
  - `0x5d71 cs_DimensionSpace_rank(u8) → 0x5d73`：`sc_rank` 读 `u8` 请求分类
    回显 + `u16 count + count×PM_DimensionSpaceRankRoleInfo
    {u8 rank, u16 roleID, string name, u32,u32,u8,u16,u16, PM_RewardInfo}`；
    由 `PM_LayerDimensionSpaceRank::init/onButtonClick1` 打开排行榜时发出。
- 配表缺口：全目录没有次元空间 XML 加载（无 `initTemplete`/tinyxml 调用；
  `find` 也无 dimension/space 命名配表），唯一配置是 `xml/function_rule`
  functionType=851 的中文规则：开放时段 10:00~22:00、4 个难度（每个含简单/
  普通/困难，当日选定不可改）、每日 3 次免费探索（失败扣 1 次）、失败支援
  60 点次元能量、每层奖励 10/20/30 能量、消耗能量强化自身、每胜 30 次获得
  一次拨骰奖励（奖励保留至全部获得才刷新、可消耗材料刷新）、历史 20 层以上
  可扫荡（上限 90 层）、骰子次数最多存 10 次。缺少可机读的难度/关卡/怪物
  配置、每层奖励池与概率/星级稀有度、能量强化列表（属性类型/代价/ATK/HP
  系数）、扫荡条件与结果、刷新材料与费用、排行榜分区/奖励、每日重置时刻与
  赛季时间。
- 状态缺口：Role/repository/catalog 无 state/start/end/selectStar/firstEnter、
  dungeonID/monsterID/monsterQuality/rewardDungeonID、explore/win 计数、
  次元能量、强化等级、历史最高层、扫荡、骰子奖励池/次数、rewardDrawCount、
  排行榜或跨玩家排行数据；客户端 18 个调用点依赖这些字段。单账号无法在不
  编造整张活动经济表/怪物表/跨服排行的前提下形成真实闭环，不写空 handler，
  10 条全部保留 generated stub。
- 冻结结论：登记本切片延期（`M54_CLOSURE_SCOPE.md` §6）。无代码/schema
  改动（仍 v85），`vertical_slice` 575 / `persistence_check` 538 /
  `stub_report --no-log` 401/855 不变。

## 4.26 挑战 Boss 冻结（M54 A3 切片 23）

- 范围：`PM_AdvBossMananger` 7 条（`0x3f49 cs_exboss_get_info → 0x3f4a`、
  `0x3f4e cs_exboss_hit → 0x3f4f`、`0x3f50 cs_exboss_buy_times → 0x3f51`、
  `0x3f52 cs_exboss_get_reward → 0x3f53`、`0x3f55 cs_exboss_refresh →
  0x3f56`、`0x3f57 cs_exboss_buy_cost → 0x3f58`、`0x3f59 cs_exboss_onekey →
  0x3f5a`，另推 `0x3f54 {u16 haveTimes}`），入口 `xml/functions` +
  `xml/courtmoudle` type 304“挑战”15 级（`0x130`、`obj_entrance_tap.ccbi`），
  由 `PM_AdventureEntry::onEntryClicked` / `createFunctionDialog`、
  `PM_LayerProvingMain::onFunctionClick`、`PM_RefreshManager::functionAdventure`、
  `PM_FunctionManager::taskFunctionJump`、`TK_SceneLoading::initDataOnFrame`、
  `PM_NodeEntranceIndexUnit::onResetWnd` 进入（`checkWarning` 消费
  `getTimesDtl` 红点）。
- 客户端协议/状态取证：
  - 请求均无参。`sc_exboss_get_info` 读
    `PM_ExBossDtl {u16 bossID,u16 bossLevel,u8 isGetReward,u64 bossMaxHp,
    u64 bossHp, PM_RewardInfo}` + `u16 hitCount + hitCount×PM_ExBossHarm
    {u16 hit,u64 harm}` + `PM_ExBoss_TimesDtl {u16 haveTimes,u16 canBuyTimes,
    u32 nextRefSec,u8 usedFreeRef}` + `u16 nowHit,u16 maxHit,u64 oneHit`；
    `cs_exboss_get_info` 先发 `cs_exboss_buy_cost`。
  - `sc_exboss_buy_cost` 线序是
    `{u16 buyTimesCost,u16 refreshCost,u16 timeRecoverySeconds,
    u16 freeRefreshCost}`（第 3 个读入 `+0x46`、第 4 个读入 `+0x44`，
    与 `protocol.yaml` 字段名顺序不同）。
  - `sc_exboss_hit` 仅读 `u8 status`；客户端在 `onAttackClick` 发 hit 后从
    `arrayHit` 取队首播放 `oneHitShow`：`hit&0x8000` 暴击、
    `(hit>>10)&0x1f` 连击数、`harm` 扣本地 Boss HP、`oneHit` 用于飘字/展示，
    移除队首并本地扣 `haveTimes`；`0x3f54` 推送覆盖 `haveTimes`。
  - `sc_exboss_buy_times` 读 `u8 status`，status==1 后接完整
    `PM_ExBoss_TimesDtl`。
  - `sc_exboss_get_reward` 读 `u8 status,u16 rewardCount +
    rewardCount×PM_RewardInfo`，随后 `u16 infoCount + infoCount×完整
    sc_exboss_get_info` 体（`protocol.yaml` 浅层只列出 `UINT8,UINT16,
    UINT16`）。
  - `sc_exboss_refresh` 读 `u8 status`，status==1 后 `u16 count +
    count×完整 sc_exboss_get_info` 体。
  - `sc_exboss_onekey` 对应 `0x3f5a` 仅 `u8 status`，但管理器/界面都未注册
    `0x3f5a`（`onServerMsgRecv` 无分支、ctor register 列表无此项）；客户端
    在 VIP≥9 且 `haveTimes>0` 时本地循环 `oneHitShow` 直到 Boss 死亡/次数耗尽/
    数组为空，再发 `cs_exboss_onekey`。
- 规则/客户端硬编码：`xml/function_rule` functionType=304 给出免费 30 次/天、
  每 10 分钟恢复 1 次、每日 24 点重置次数与 Boss（满血 1 级）、击杀 Boss
  领宝箱后刷下一级/最高级后循环下一只、VIP 可买次数、VIP9 一键挑战、手动刷新
  重置等级与血量且每日首次免费、奖励为精灵对应键石碎片/Mega 石碎片/精灵碎片。
  客户端默认最大次数 40（`PM_LayerAdvBossMain` ctor），随后从本地化 JSON
  `21000112` 按 `(vip + svip%100)` 覆盖；`onAddClick` 以 `haveTimes < 0x28`
  为上限并比较 `getGold+getGoldBoune >= getBuyTimesCost`；`onBuyClick` 硬编码
  刷新门槛 `gold+goldBoune >= 200`；`onOneKeyResearchClick` 要求 VIP≥9。
  `xml/vip_content` 只有“每日可购买 3..6 次挑战”及 VIP9 一键挑战描述，且
  `21000112` 本地化 JSON 未包含在 `reverse/work/decoded_xb`。
- 配表缺口：`PM_AdvBossMananger` ctor 只注册响应对象，无 `initTemplete`/XML
  加载；`PM_LayerAdvBossMain` 亦无 XML 读取；全 `decoded_xb/xml` 无
  exboss/advboss/tap boss 配表，`functions`/`courtmoudle` 仅入口展示字段。
  缺失全部可机读战斗/经济数据：Boss 轮换池与顺序、Boss ID/等级/最大等级、
  血量与回血/重置曲线、每次攻击的 hit/harm/oneHit 片段生成规则及暴击/连击
  分布、Boss→键石/Mega 石/精灵碎片的物品映射与数量（`xml/item/item` 只有
  16001..16024 等通用钥石碎片，`ger_handbook_source` 仅“来自【挑战】”文本
  来源 7/31，无精灵→碎片映射）、VIP 购买次数上限与价格/恢复/免费刷新随 VIP
  变化表、一键挑战的服务端结算规则。
- 状态缺口：Role/repository/catalog 无 bossID/bossLevel/isGetReward/maxHp/hp/
  reward、hit 片段数组/nowHit/maxHit/oneHit、haveTimes/canBuyTimes/nextRefSec/
  usedFreeRef、免费刷新次数/买次数成本/恢复秒、每日 24 点重置与跨天恢复、
  宝箱/奖励领取状态。协议里 7 条全是 `cs_exboss_*`，所有字段由服务端下发，
  客户端没有可推导的本地业务常量；在不编造 Boss 表/伤害序列/碎片奖励与 VIP
  经济的前提下无法形成真实扣费与发奖闭环。7 条全部保留 generated stub，
  不写空 handler。
- 冻结结论：登记本切片延期（`M54_CLOSURE_SCOPE.md` §6）。无代码/schema
  改动（仍 v85），`vertical_slice` 575 / `persistence_check` 538 /
  `stub_report --no-log` 401/855 不变。

## 4.27 冒险/战役冻结（M54 A3 切片 24）

- 范围：`PM_CampaignManager` 14 条（`0x3fad info → 0x3fae`、
  `0x3faf challenge → 0x3fb0`、`0x3fb1 raid → 0x3fb2`、`0x3fb3
  offline_reward → 0x3fb4`、`0x3fb6 use_elixir → 0x3fb7`、`0x3fb8
  buy_quick → 0x3fb9`、`0x3fba get_pass_reward → 0x3fbb`、`0x3fbc
  chapter_info → 0x3fbd`、`0x3fbe set_reward_chapter → 0x3fbf`、`0x3fc1
  start_reward → 0x3fc2`、`0x3fc4 challenge_boss → 0x3fc5`、`0x3fc6
  rank → 0x3fc8`、`0x400e package_full`、`0x400f package_ok`，另推
  `0x3fb5 sc_xbattle_tri`）。入口 `xml/functions` type 303“冒险”1 级，
  `PM_CampaignInterface::getFunctionType=0x12f`、`allowShow=1`、
  `onLoadingScene` 发 `0x3fad` 与 `0x3fb3`；`PM_FunctionManager::init` 注册
  `0x12f`。同一 `PM_LayerCampaign` 也被 `TK_LayerFirstLogin`/
  `TK_SceneRoleCreate` 用 `createSlectGer` 进入新手选宠（chapter 10000，
  4 个固定 starter id `0x140a/0x1400/0x139c/0x13ec`，走既有
  `cs_role_select_ger 0x27c6` 与服务端 starter 逻辑）。
- 客户端可达/不可达：
  - `info` 调用点 `PM_CampaignInterface::onLoadingScene`、
    `PM_LayerCampaign::toRequireFresh`；`offline_reward` 由
    `onLoadingScene` 发出；`chapter_info` 只由 manager 内部在收到 `info`/
    `get_pass_reward`/`set_reward_chapter` 后自动发；`challenge_boss`/
    `start_reward` 由 `PM_LayerCampaign::onChangellengeBoss`（能量>0 时）；
    `rank` 由 `PM_LayerCampaign::onCampaignRankClicked` 与
    `PM_LayerAbsolvedIland::onCampaignRankClicked`；`use_elixir` 仅
    `PM_CampaignManager` 自身定义。
  - 普通战斗链 `cs_xbattle_challenge/raid/use_elixir/buy_quick/
    get_pass_reward/set_reward_chapter/package_full/package_ok` 在 readable
    里均无外部调用点；`PM_LayerCampaign` 的 `onFastClick`、`onGetTaskReward`、
    `toFight`、`toGetReward`、`bettack`、`resetMap`、`initTask`、`onMapClick`
    等是 4 字节空实现/直接 return。`start_reward` 的应答 `0x3fc2` 未在
    `PM_CampaignManager::onServerMsgRecv` 注册；`package_full`/`package_ok`
    把应答 cmd 设为与请求相同（`0x400e`/`0x400f`）且同样无 handler。
- 线序（客户端实际读法）：
  - `sc_info`=`{u16 chapterID, u32 buyQuickCount, u32 quickFightSec,
    u8 buyQuickToday, u32 coin, u32 exp, u16 raidTimes}`，随后客户端自动发
    `cs_chapter_info(chapterID)`。
  - `sc_challenge`=`{u8 status}`，status∈{1,3} 算成功，其中 status=1 再读
    `{u16 rewardCount, rewardCount×PM_RewardInfo, u16 dungeonID}`；status=4
    显示错误消息。客户端按 `dungeonID` 把对应 `<ger type=1>` 标记已过并
    passTimes+1（≤times）。
  - `sc_raid`=`{u8 status}`，status=1 再读 `u16 count + count×
    PM_CampaignRaidData {u8 result, u16 rewardCount+PM_RewardInfo×n,
    u16 dungeonID}`，并把请求第二个 short 累加到 raidTimes；status 3/5/其它
    显示消息。请求 `cs_raid(u16,u16)` 第一参数用途无调用点可证。
  - `sc_offline_reward`=`{u32 offlineSec, u16 rewardCount+rewardCount×
    PM_RewardInfo, u16 triCount}`；客户端把每个 RewardInfo 的 roleExp 通过
    `TK_RoleData::onOffLineExp` 更新，保存 offlineSec/triCount。
  - `sc_tri`（push `0x3fb5`）=`{u16 eventID, u16 rewardCount+
    rewardCount×PM_RewardInfo}`，时间戳由客户端取服务器当前时间；事件队列
    最多保留 20 条（满 20 删除队首）。
  - `sc_use_elixir` 仅 `{u8 status}`；请求 `{u64 itemUID, i8 hours/count}`，
    客户端读物品模板 `Desc`（`ItemTemplete+0x68`）里第一段连续数字，乘
    `60` 再乘 signed char 参数作为本地 offlineSec 显示，收包后强制
    offlineSec=0。
  - `sc_buy_quick`=`{u8 status[, u32 ignored, u32 triCountLow16, u16
    rewardCount+PM_RewardInfo×n]}`；status∈{2,3,4} 为错误，其它成功。
    客户端用接收前 `buyQuickCount` 计算 `offlineSec = min(buyQuickCount,
    120)*60 + 10800`，然后 `buyQuickCount++`、`quickFightToday++`、
    `quickFightSec = max(serverNow, quickFightSec)+300`；请求本身无参数，
    无价格/货币字段。
  - `sc_get_pass_reward` success status=1 读 `{u16 rewardCount+
    PM_RewardInfo×n, u16 nextChapterID}`；客户端把 isGetReword 置 3、把
    chapterID/prossChapterID 改为 nextChapter 并重发 chapter_info。
  - `sc_chapter_info`=`{u8 status, u16 gerCount, gerCount×{u16
    dungeonID,u8 passTimes}, u32 coin, u32 exp}`；status=3 表示查看的是旧/
    非当前章节（client 在 current != progress 时强制 3），status 值还用于结束
    判定。
  - `sc_set_reward_chapter` 仅 `{u8 status}`，收包后立即重发 chapter_info；
    请求 short 由客户端先写入本地 chapterID。
  - `sc_challenge_boss` 仅 `{u8 status}`（1 表示把 isGetReword 0/1→2；2/3/4/6
    各自弹消息），请求无参也没有 Boss ID 或奖励数据；`sc_start_reward`
    应答为空且客户端未注册。
  - `sc_rank`=`PM_CampaignRankData self + u16 count + count×
    PM_CampaignRankData + u32 firstSkinID`。`PM_CampaignRankData::Read`
    线序为 `{u32 rank, string name, u32, u8, u8, u128, u32, u16, u8, u8,
    u16, u8, u8, u16}`（对应 +0x18/string+0x48/+0x1c/+0x38/+0x39/
    +0x28/+0x3c/+0x42/+0x21/+0x20/+0x40/+0x44/+0x45/+0x46）。
- 配表/证据缺口：
  - `campaign_area`：5 area，共 346 chapter 引用（60/66/69/71/80）；
    `campaign_chapter`：347 chapter（10000 + 10001..10346）、347 task、
    3934 `<ger>`、1812 `<reward>`。除 10000 的 starter 奖励
    `{rewardtype 2, 5130×1}` 外全部为 rewardtype 1（钻石/金币/道具）；
    `campaign_event` 16 条（4 条 type1→20001×1、8 条 type2→24×1、4 条
    type3→5130×1）；`campaign_reward_icon` 仅 4 个 icon；`campaign_conversation`
    为剧情文本。`initTemp` 解析器虽有 `bossid/bossrank/bossreward/coin/exp`
    分支，但 `campaign_chapter` 0 条出现（全部为 0/缺省），因此 Boss/章节
    `coin/exp` 数据不存在。
  - 战斗门槛/怪物属性只能映射 `gertype` 到 `xml/general`（如 5130 皮卡丘
    5★、22025 皮宝宝 2★）和 `gerrank` 0/10/30，但无关卡强度/等级/技能配置，
    也没有 `cs_xbattle_challenge` 的奖励来源（task reward 是章节级
    `get_pass_reward` 用，非单个 ger 奖励）。
  - 挂机系统整块数值缺失：offline coin/exp 速率与上限、离线累计起点、
    `triCount` 上限与事件间隔/概率/权重、`sc_tri` 触发条件、挂机奖励领取
    额度；`quick` 无购买成本/货币/每日上限/价格，客户端只硬编码 300s 冷却和
    `min(count,120)*60+10800` 展示时长；elixir 仅 20080..20084 五件物品
    Desc 文本含 30/60/120/180/360 分钟收益，无服务端时长/收益配表；`raid`
    无次数/成本/扫荡规则；`rank` 无赛季/榜单/首名皮肤奖励/发奖状态。
  - 服务端 Role/repository/catalog 无 campaign 状态（chapterID/pross、
    isGetReword/isAllEnd、ger passTimes/isGet、buyQuick 计数/冷却、offlineSec/
    triCount/raidTimes、coin/exp、boss 状态、rank 数据），且关键写命令在
    当前客户端无调用点；不写空 handler，14 条全部保留 generated stub。
- 冻结结论：登记本切片延期（`M54_CLOSURE_SCOPE.md` §6）。无代码/schema
  改动（仍 v85），`vertical_slice` 575 / `persistence_check` 538 /
  `stub_report --no-log` 401/855 不变。

## 4.28 保卫营地冻结（M54 A3 切片 25）

- 范围：`Proto_campDefense` 9 条（`0x6271 info → 0x6277`（非连续应答）、
  `0x6278 up_fighter → 0x6279`、`0x627a down_fighter → 0x627b`、`0x627c
  set_pos → 0x627d`、`0x6280 buff → 0x6281`、`0x6282 fight → 0x6283`、
  `0x6285 report → 0x6286`、`0x6287 bossTrigger → 0x6289`、`0x628a buyPL →
  0x628b`），另有 3 个 server push/update 应答 `0x627e update_fighter`、
  `0x627f update_monster`、`0x6281 update_buff`（0x6281 同时是 buff 请求
  应答）。
- 入口/依赖：
  - 不在 `xml/functions` / `xml/courtmoudle` 注册，`function_rule` 879 只有
    规则文本；真实入口是 `PM_LayerFriendshipCompetition` 面板按钮
    `onCampDefenseClick` -> `PM_LayerCampDefenseMain::create()`。
  - `PM_LayerFriendshipCompetition` 由 `PM_NodeFriendshipCompetitionEntrance::
    onServerMsgRecv` 在收到 `0x58b0 sc_friendshipCompetition_info` 且
    `PM_FriendshipCompetitionManager::isOpen()`（服务器时间落入 `0x58b0`
    下发的 `[+0x4c,+0x50]`）后创建；进入/刷新时 `onResetWnd` 无条件发
    `cs_campDefense_info`，面板还依赖 `0x58b0`/`0x58d0`/`0x58e5` 等
    FriendshipCompetition 状态与 `PM_FriendshipCampManager::getCampCoin()`
    （营地币由 `0x58b0` 末尾 u32 推送）。本服务端
    `PM_FriendshipCompetitionManager`（协议表 43 条）与
    `PM_FriendshipCampManager`（36 条）无真实状态/结算，均为 generated stub，
    `0x58b0` 不会返回，活动窗口/营地/成员/营地币无法建立。
  - 9 条客户端调用点：`info` 由 `PM_LayerFriendshipCompetition::onResetWnd`；
    `up_fighter`/`down_fighter`/`set_pos` 由候选/上阵精灵点击与拖拽；
    `buff`/`report` 由按钮；`fight` 由 `onAttackMonster`（仅 state=3 且体力
    ≥ (本地攻击次数+1)*`campDefenseFighterCost` 时对 Boss 槽位发
    `cs_campDefense_fight(short slot)`）；`bossTrigger` 由 layer tick 在
    state=3、距上次 5s 且 `Proto+0x50 < serverTime` 时轮询，以及阶段结束后
    每 10s 在 state∉{0,4} 时补拉；`buyPL(count)` 由购买疲劳值弹窗
    （参数为 `campDefenseBuyAdd`）。
- 线序（`Proto_campDefense` 客户端实际读取）：
  - 0x6277 info：`u8 state(1 派遣/2 准备/3 战斗/4 胜利/5 失败)、u32、
    u32 stageEndTime、u32、u16 stamina、u32 heartPos、u32×3 heartCondition
    {系别,星级,品阶}、u64 defense、u16 fighterCount + fighters×{u64 gerUID,
    u16 typeID,u16 a,u16 b,u16 c,u32 d,u32 e,u8 slot(1..24),u8 dead,
    u16 effectCount + effectCount×{u16 kind,u16 n,n×u32 ids}}、
    u16 monsterCount + monsters×{u16 monsterID,u16 skin,u16 slot(1..6),
    u64 hp,u64 maxHp,u32}、u16 buffCount + buffs×{u32 id,u16 a,u16 n +
    n×u32 values}、u32 triggerReadyTime`。
  - 0x6279/0x627b：`{u8 status,u64 gerUID}`（status 2/3/4 对应错误提示，
    仅 1 成功；layer 只消费 status）。
  - 0x627d：`{u8 status,u64,u8,u64,u8}`（layer 仅消费 status 2/3/4）。
  - 0x627e/0x627f：`{u8 flag[,u16 count + rows]}`，flag=0 时 manager 增量
    合并、Proto 不更新；flag=1 时 Proto 全量替换（两种消费者并存，线序与
    合并语义需同时满足）；fighter 行同 0x6277 的 fighter 结构，monster 行同
    0x6277 monster 结构。
  - 0x6281：`{u8 flag[,u16 count + buff rows]}`，flag=0 增量合并、flag=1
    全量替换；buff 行同 0x6277 buff 结构。
  - 0x6282 fight 请求 `u16 bossSlot`；应答 0x6283 `{u8 status,u16,u64}`
    （Proto 存 +0x54/+0x7a/+0x80，layer 不直接驱动动画，状态靠下一次
    0x6277/push 刷新）。
  - 0x6286 report：`u16 rowCount + rows×{u8 type,string name?,u16 pos,
    u16 skillId,u64 value,u32 timestamp}`；type 1/2/3 分别显示击杀/伤害/技能
    战报（type3 用 skillId 查 `campdefense_skill` 的 skillname/skilldesc，
    u64 为数值、u32 为时间戳）。
  - 0x6289 bossTrigger：`u16 rowCount + rows×{u16 slot,u16 skillId,
    u64,u32 castTime,u16 targetCount,targetCount×u8 targetSlot}`；layer 只播
    `castTime>进入时间` 的技能弹道/命中特效。
  - 0x628b buyPL：请求 `u16 count`；应答 `{u8 status[,u16 newStamina]}`，
    status=1 刷新体力文本，status=2 显示 21200242。
- 配表：
  - `xml/campdefense/` 6 表：`campdefense_buff`（11 行：8 系 + 阵心/同心阵/
    终极文本）、`campdefense_classadd`（3..8 连线加成 6 行）、
    `campdefense_classcounter`（8×8 系克制倍率）、`campdefense_effect`
    （8 行仅 CCB/图标路径）、`campdefense_monster`（10 个 Boss 1001..1010
    + 2 个分身 1200/1201，只有 class/name/spine/skin/desc，无 HP/攻击/防御/
    等级）、`campdefense_skill`（10 Boss 技能 1001..1010 + 2 分身技能，
    只有名称/描述/特效/动画，无伤害/概率/内置 CD）。`commonconfig` 有
    `campDefenseMaxFighter=4/FighterRow=3/FighterColumn=8/FighterGroup=3/
    FighterCost=2/BuyDefault=100/BuyCost=100/BuyAdd=1` 与特效路径。
  - `function_rule` 879 只有中文规则（每日固定时间入侵、三阶段、每人最多
    4 只、队长布阵、3..8 连线/纵向/克制加成、阵心/同心阵/终极、体力上限
    100/每 60s+1/每次攻击-2/营地币补充、Boss 每 20% 血无敌撤退）；但无
    入侵时间表/阶段切换秒数、Boss 属性/血量/分身与变身触发数值（描述中的
    5%/10%/25%/15%/30%/5min/10min 等均为非结构化文本）、技能伤害与概率、
    每轮 20% 阈值后的重置规则、击杀/失败奖励物品与数量（`email_system`
    tid 1227/1228 只有文案占位符）、营地币扣费/上限与经济来源、队长权限
    与跨成员布阵/共享 Boss 状态。
- 缺口/冻结结论：
  - 客户端 `Proto_campDefense` 全为服务器驱动内存态，Role/repository/
    catalog 无任何保卫营地状态；Boss 血量/伤害/阶段/战报/技能触发/体力/
    布阵位/营地币/奖励均需由服务端完整模拟并与营地成员共享（同一营地多人
    共同打 Boss、队长布阵与成员派遣）。当前没有可独立自洽的单人闭环，写入
    任何 handler 都需编造 Boss 数值、阶段时钟、共享营地状态与奖励表。
  - 9 条全部保留 generated stub，不写空 handler；登记
    `M54_CLOSURE_SCOPE.md` §6。无代码/schema 改动（仍 v85），
    `vertical_slice` 575 / `persistence_check` 538 /
    `stub_report --no-log` 401/855 不变。

## 4.29 究极之洞（迷宫）冻结（M54 A3 切片 26）

- 范围：`Proto_maze` 10 组请求/应答（`0x61a9 info → 0x61aa`、`0x61ab floor →
  0x61ac`、`0x61ad giveup → 0x61ae`、`0x61b1 move → 0x61b2`、`0x61b3
  activate → 0x61b4`、`0x61b9 battle → 0x61ba`、`0x61bb buy → 0x61bc`、
  `0x61bd bag → 0x61be`、`0x61c1 rank → 0x61c2`、`0x61c4 rank_reward →
  0x61c5`）与 7 个服务端推送 `0x61b5 monster`、`0x61b6 reward`、`0x61b7
  shop`、`0x61b8 delete`、`0x61bf dialog_info`、`0x61c0 notice_info`、
  `0x61c3 step_update`；10 条请求均保留 generated stub。
- 入口/可达性：
  - 真实入口是本地 `xml/guandu_map` 的 keyPoint `moveId=100000 究极之洞
    buildingType=870`，由 `岔路口1(90000) → 尼比市(50000) → 常磐市(20000) →
    真新镇(10000)` 路网可达；`PM_LayerZoomBigMap::actionStop_callFunc` 点击
    `buildingType=0x366(870)` 时 `setIfAutoJump(true)` 并 `cs_maze_info(1)`，
    `PM_FunctionManager::taskFunctionJump(0x366)` 也直接 `cs_maze_info(1)`。
    ZoomMap 层由 `taskFunctionJump(0x356)` 发 `cs_role_big_map_key 0x27a3`，
    服务端 `0x27a4`（现 generated stub 回 `u32 0`）后
    `PM_ZoomMapManager::sc_role_big_map_key` 创建 `PM_LayerZoomBigMap` 并加载
    `guandu_map`。
  - `PM_LayerMazeDoor` 的 challenge/survive 按钮发 `cs_maze_info(1/2)`、
    `confirmEnter` 发 `cs_maze_floor`、`onRuleClick` 打开
    `PM_LayerFunctionRule::create(0x366)`；规则文本在 `xml/function_rule`
    `functionType=870`（1 次/日或 1 张挑战券开启、随机 2–5 层、每层宝箱/怪物、
    末层 Boss、放弃关闭且主城保留进度、生存模式无限且每周排行、体力 0 结束
    后须离开地图才结算）。
  - `xml/functions:53` / `xml/courtmoudle:28` 的 type **819「迷宫/新世界」**
    不是本玩法：`PM_FunctionManager::init` 把 `0x333(819)` 交给
    `PM_MMOCampaignInterface`（`createEntryDialog` 返回 0）；maze 在
    `functions`/`courtmoudle` 无注册项，只能通过 `guandu_map` buildingType
    870 与 `taskFunctionJump(0x366)` 进入。
- 客户端交互/调用点：
  - `info` 来自 ZoomBigMap 点击 870、Door challenge/survive、taskFunctionJump；
    `floor` 来自 Door `confirmEnter`（需 `0x61ac` 返回 `+0x1c>0` 才播动画进图）；
    `giveup` 来自地图放弃弹窗；`move` 来自 `movePlayerByAngle` 方向拖动
    （目标格必须 `isInsideBorder` 且无阻挡实体才发）；`activate`/`battle`
    均来自 `PM_MazeManager::activateEvent`（活动期间 `+0x94` busy 计数阻塞）；
    `buy` 来自 `PM_NodeMazeShopItem::confirmBuy`（客户端先按本地金币+绑钻与
    `cost*discount/100*count` 预检）；`rank`/`rank_reward` 由 Door
    `onRankClick` 以参数 2 连发；`bag` 无调用点（callers=[]，地图
    `onBagClick` 为空实现）。
  - `Proto_maze` 的 `+0x98 ifAutoJump` 决定 `sc_maze_info` 是否自动
    `displayMazeDoor`；`sc_maze_floor` 的 status=0 进地图（autoJump 或 0x7d5
    事件）、1 弹 `80350013`、2 弹消息；生存模式 `+0x88/+0x8c` 任一归零即
    `judgeOver` 结束。
- 线序（按客户端实际读取；请求端因函数参数顺序均先写 mode）：
  - 请求：`0x61a9 [u32 mode(1 挑战/2 生存)]`、`0x61ab [u32 mode]`、
    `0x61ad [u32 mode]`、`0x61b1 [u32 mode,u32 entityUID,u32 targetCell]`、
    `0x61b3 [u32 mode,u32 entityUID,u32 eventID,u16 paramCount,
    paramCount×u32]`（type 9 对话把选项 id 作为唯一参数）、`0x61b9
    [u32 mode,u32 entityUID,u32 eventParam]`、`0x61bb [u32 mode,
    u32 entityUID,u32 goodsID,u32 count]`、`0x61bd [u32 mode]`、`0x61c1
    [u32 mode=2]`、`0x61c4 [u32 mode=2]`。
  - `0x61aa sc_info {u32 mode,u32(+0x1c),u32(+0x20),u32(+0x24)}`，驱动 Door
    模式/进度文本与 `+0x24` 次数文本。
  - `0x61ac sc_floor {u32 mode,u32 status,u32 floorID,u32(+0x20),u32 mapID,
    u16 entityCount, entity×{u32 uid,u32 cell,u32 typeID,u16 eventCount,
    event×{u32 eventID,u32 eventType,u16 paramCount,paramCount×u32}},
    u32(+0x88),u32(+0x8c),u32(+0x24)}`；cell=`row*100+col`，客户端同时置
    `+0x1c=floorID`；event 参数写入 `+0x24/+0x28/+0x2c`。
  - `0x61ae sc_giveup {u32 mode,u32 status}`，status=0 清 `+0x1c/+0x20`，
    地图层收到后 `onCloseClick`。
  - `0x61b2 sc_move {u32 mode,u32 status,u32 entityUID,u32 targetCell}`，
    status!=0 时按 UID 找实体（玩家则 `moveDone`，其它实体 `moveEntityTo`）。
  - `0x61b4 sc_activate {u32 mode,u32 result,u32 entityUID,u32 eventID}`；
    result 10..995 映射本地化 `80450016+result` 并 showMessage，随后
    `setEventAttach(entityUID,eventID)`。
  - `0x61b5 sc_monster {u32 mode,u32 monsterID,u32 param,PM_RewardInfo}` →
    存 `+0x4c/+0x50/+0x58` 并重算 `+0x60`，触发 instant 0x3e9。
  - `0x61b6 sc_reward {u32 mode,PM_RewardInfo}` → 重算 `+0x60`，instant
    0x3ea。
  - `0x61b7 sc_shop {u32 mode,u16 goodsCount, goods×{u32 goodsID,
    PM_RewardInfo,u32 cost,u32 buyLimit,u32 alreadyBuy,u8 discount}}` →
    instant 0x3ec。
  - `0x61b8 sc_delete {u32 mode,u16 count,count×u32 entityUID}` → instant
    0x3ed。
  - `0x61ba sc_battle {u32 mode,u32 result,u16 fightCount,
    fightCount×PM_FightInfo,PM_RewardInfo}`；result<2 触发 instant 0x7d2，
    ==2 showMessage。
  - `0x61bc sc_buy {u32 status}`；0/2/3/4 showMessage，1 由
    `PM_NodeMazeShopItem::onServerMsgRecv` 把本次 count 加到 alreadyBuy 并
    刷新商店。
  - `0x61be sc_bag {u32 action,u16 count,count×ItemData::ReadFromItemSteam}`；
    action 0 清空并置 `+0x78=1`、1 追加、2 按 UID 删除、3 删除后插入。
  - `0x61bf sc_dialog_info {u32 mode,PM_MazeDialogInfo{u32 headType,
    u32 panelType,string title,u16 itemCount,item×{u32,u32,string,u16 n,
    n×u32}}}` → instant 0x3ee。
  - `0x61c0 sc_notice_info {u32 mode,u32,u32,string message}` →
    showMessage。
  - `0x61c2 sc_rank {u32 mode,u16 count,row×{u32 rank,u32,u32,string name,
    u32×5}}`；`PM_LayerMazeDoor` 收到 0x61c2 后打开 `PM_LayerMazeRanK`。
  - `0x61c3 sc_step_update {u32 mode,u32(+0x8c),u32(+0x88)}`。
  - `0x61c5 sc_rank_reward {u32 mode,u16 count,row×{u16 startRank,
    u16 endRank,PM_RewardInfo}}`，客户端 `reverseObjects` 倒序展示。
  - 实体/事件语义：`PM_MazeEntity::read` 为 entity 先插 eventType=100 点击
    占位，发现 5/6 事件时保留否则删除；`calcEvents` 用事件 `+0x30` 掩码；
    `activateEvent` 对 1..4/7..10 发 `cs_maze_activate`（type 9 先由
    `PM_LayerMazeConversation` 选按钮并把选项 id 作为参数）；5/6 由
    `confirmFloor` 经 instant 1000 发 activate；0x65/0x66 校验队伍精灵类型/
    背包物品并置 `+0x31` 检验位；0x7d1 发 `cs_maze_battle`；0x7d2/0x7d3/
    0x7d5 触发 `loadMapConfig(mapID)` 并把 battle result 实体
    `PM_MazeEntity::copy` 进玩家实体；其余 instant：0x3e9 monster、0x3ea
    reward、0x3ec shop、0x3ed delete、0x3ee dialog。
- 配表：
  - `xml/maze/` 6 张 TSV（均 3 行表头）：
    `maze_mapInfo` 210 行（`mapId 1..210`，全部 `countX=15/countY=25`，
    `themeId` 1..7 各 30 行，末行 themeId 带 1 个尾随乱码字节）；
    `maze_theme` 7 行只有 `effect_1..3` 的 `ccbfiles/efc_mmo_weather_NN.ccbi`
    （末行带 1 个垃圾字节）；
    `maze_resource` 136 行（resID 段 11..37 / 100..141 / 401..407 / 501..502 /
    601..607 / 611..617 / 701..704 / 801 / 901..903 / 1001 / 1011..1045，
    只有 sprite/spine/effect1/effect2/deadAnimation 资源路径）；
    `maze_eventdes` 20 条有效行（`type1 1..5 × type2 1..2`，另 1 行垃圾
    `�`），只有 `des1/des2` 文本模板（`%s`/`%d%%` 占位，宝剑/孙涛涛与
    怪物属性 −N%、商店售价 −N% 等）；
    `maze_landform` 与 `maze_landform_survival` 各 210 行 × 375 格（列名
    `row*100+col`，末尾 1 行 1 列垃圾），每格 packed `object*1000+terrain`
    （terrain 低 3 位共 23 种，挑战 object 49 种/生存 43 种含 0）。
    `PM_MazeManager::loadMapConfig(mapID)` 按 mapID 取行：低 `%1000` 生成
    地形实体、高 `(v/1000)%1000`（>10 且 <1000000）生成物件实体，坐标
    `row=cell/100,col=cell%100`，分别挂 `+0x20`/`+0x50` 实体表；
    `maze_eventdes` 经 `getDesPool(type1,type2,column)` 供实体/特殊层取文案。
  - 这些表只提供 210 张 15×25 静态地形+摆件蓝图池与事件文案/资源路径；
    缺失：挑战券/每日次数配置（仅 `xml/item/item` 36001 挑战券名称描述）、
    2..5 层随机规则与末层 Boss 规则、每层选择哪张 mapID、怪物/宝箱/商店/
    对话/Boss 的生成数量与权重、怪物与 Boss 属性/等级/技能、宝箱与通关奖励
    表、商店货架/价格/限购/折扣（由 `0x61b7` 服务端下发）、背包内容/容量、
    `0x61bf` 对话内容与选项效果、`0x61c0` 公告、生存模式体力/步数/计分公式
    与 `0x61c3` 字段语义、每周排行赛季与奖励表（`p_maze_rank`/`p_maze_reward`
    只是 `0x61c2/0x61c5` 的线序 DTO，`email_system` tid 1222 仅排行奖励邮件
    文案）。
- 缺口/冻结结论：
  - Role/repository/catalog 无任何迷宫进度/次数/背包/排行状态，服务端 10
    条 `cs_maze_*` 全是 generated stub。虽然入口 keyPoint 870 与 `0x27a4`
    局部可触发，但完整玩法依赖服务端生成层数、每层地图 ID、实体事件链、
    怪物/Boss 数值与掉落、商店库存价格、生存计步与周榜发奖；本地缺少全部
    数值/生成规则，写 handler 必须编造地图生成、事件布置、战斗与排行经济。
  - 10 条全部保留 generated stub，不写空 handler；登记
    `M54_CLOSURE_SCOPE.md` §6。无代码/schema 改动（仍 v85），
    `vertical_slice` 575 / `persistence_check` 538 /
    `stub_report --no-log` 401/855 不变。

## 4.30 双子副本冻结（M54 A3 切片 27）

- 范围：`PM_TwinsManager` 14 组请求/应答（`0x3c29 info → 0x3c2a`、`0x3c2b
  sign → 0x3c2c`、`0x3c2d buy → 0x3c2e`、`0x3c38 unrequest → 0x3c39`、
  `0x3c3a war_base_info → 0x3c3b`、`0x3c3c self → 0x3c3d`、`0x3c3e mov →
  0x3c3f`、`0x3c40 attack → 0x3c41`、`0x3c45 role_dtl → 0x3c46`、`0x3c49
  mov_stop → 0x3c4a`、`0x3c4e talk → 0x3c53`、`0x3c4f get_talk → 0x3c50`、
  `0x3c51 get_rank → 0x3c52`、`0x3c56 open_reward_box → 0x3c57`），另有本站
  推送 `0x3c2f`、`0x3c44 sc_twins_update`、`0x3c54 endwar`；14 条请求均保留
  generated stub。`0x3c4a` 已注册但 `PM_TwinsManager::onServerMsgRecv` 无
  对应 case；`0x3c53`/`0x3c57` 由聊天/宝箱层消费。
- 入口/可达性：
  - `xml/functions:121` 与 `xml/functions` restrict 表均为 type **709
    「双子」level 60 vip 1**（`activateccbi=ccbfiles/gui_guide_twins`），
    `xml/courtmoudle:66` 为 type 709 `sprite=obj_entrance_twins.ccbi`、
    `unlocklv=60`；`xml/function_rule` 709 有完整中文规则（10 人跨服副本、
    1 人单排或 2~5 人组队、队长报名、每日 1 次免费 + 钻石购买 1 次且跨天
    清零、2 阶段 4+2 首领、同专精 100%/异专精 50% 伤害、低血量免疫与
    双子换位、40 分钟限时、5 档按伤害排名发宝箱）。
  - 真实客户端入口：`PM_FlyMain::onTwinsClick`、
    `PM_LayerUnionPlaneSign::onTwinsClick` 与
    `PM_FunctionManager::taskFunctionJump(0x2c5)`；先查
    `PM_FunctionConfigure::queryActivatRestrictItemByType(0x2c5)` 的 60 级门槛，
    通过后发 `cs_twins_info`；未进准备态（`+0x20b==0`）继续发
    `cs_twins_war_base_info`，已进准备态则由 `PM_ReadyTwinsLayer::create()`
    以 tag 7 打开；`PM_MatchManager::toShowReadyLayer` case 3 也创建
    ReadyTwinsLayer。`PM_FlyInterface::getFunctionType()=0x2c4` 是飞机容器，
    不是双子。
  - `xml/guandu_map` 的 `moveId=320000 双子岛` 只是海路地图标签
    （浅红港口↔双子岛↔红莲港口，moveType 1），无 buildingType 709/
    taskFunctionJump 指向，玩法入口仍是函数面板。
- 客户端交互/调用点：
  - `PM_LayerUnionPlaneSign::onStartMatchClick` 在 `iVar5==4`（双子）分支依次
    发 `goTwinsSign`（`cs_twins_sign(+0x474+1)`）、`cs_twins_unrequest`、
    `cs_twins_self`；`PM_LayerTwinsSign::onJoinClick` 发 unrequest；
    `PM_LayerTwinsSign::onAddClick`/`onJoinClick` 经
    `PM_TwinsManager::goBuy` 发 `cs_twins_buy`。
  - 场景内：`PM_NodeTwinsSmallBoss::onGoClick` 发 `cs_twins_mov(u8)`；
    `PM_NodeTwinsAIrCraft::onStopClick` 发 `cs_twins_mov_stop`；
    `PM_NodeTwinsAIrCraft::onLookClick` 发 `cs_twins_role_dtl(roleID,
    serverID)`；`PM_LayerTwinsFight::onRabClick/onFightClick` 发
    `cs_twins_attack(u8)`；`PM_LayerTwinsChat::onCommitClicked` 发
    `cs_twins_talk(raw string)`；`TK_SceneLoading::initDataOnFrame` 发
    `cs_twins_get_talk`；`PM_LayerTwinsMain::onDamageClicked` 发
    `cs_twins_get_rank`；`PM_LayerTwinsReward::onRewardClick0` 固定发
    `cs_twins_open_reward_box(1)`，`goBuyReward` 发 `(this[0x228])`。
- 线序（按客户端 `PM_TwinsManager` 读法；请求参数来自各 `cs_twins_*`）：
  - 请求：`0x3c2b sign [u8]`、`0x3c3e mov [u8]`、`0x3c40 attack [u8]`、
    `0x3c45 role_dtl [u32 roleID,u32 serverID]`、`0x3c56 open_reward_box
    [u8]`；`0x3c4e talk` 为**裸字符串**（`strlen + Write`，无 u16 长度前缀，
    而 generated handler 按 `ReadString` 读 u16 长度，线序与协议表冲突）；
    其余 `info/buy/unrequest/war_base_info/self/mov_stop/get_talk/get_rank`
    为空请求。
  - `0x3c2a sc_twins_info {u16 (+0x214),u16 buyTime,u16 buyLeft,u16,u16 count,
    count×u32, u8,u8, u16 boxCount, box×{u8 id,u8 status,u8 level},
    u16 rankCount, PM_Twins_Rank_Del×n(u32 roleID,u32 serverID,u16 level,
    string name,u64 score,u8 type),u8,u32}`。
  - `0x3c2c sc_twins_sign {u8 status,u32,u32,u32}`；status 0 把 u32 写到
    `+0x214`，1..0x16 用文本 id 弹 `TK_Message`；`0x3c2e sc_twins_buy
    {u8 status,u16 buyTime,u16 buyLeft}`，status 0 更新 `+0x214/+0x20c/+0x210`，
    否则弹 `20000408/20000409`。
  - `0x3c3b sc_twins_war_base_info {u8 state,u8,u32,u16 posX×10,
    u16 posY×10, u16 homeCount, PM_Twins_Home×n(u8 homeID,u16 posX,u16 posY),
    u16 mineCount, PM_Twins_Mine×n(u8 mineID,u8 attr,u8 state,u8, u16 display,
    u16 posX,u16 posY,u32 startSec,u64 nowBlood,u64 maxBlood,u16×3,u8),
    u16 playerCount, PM_Twins_Player×n(u32 roleID,u16 serverID,u8×4,
    u32 startSec,u128,u64 score,u16 posX,u16 posY,string name,u32 level,
    u16 speed)}`，并清空重建 Home/Mine/Player 三张 `_Rb_tree` 与地面列表。
  - `0x3c3d sc_twins_self {PM_Twins_Player_S(u32 roleID,u16 serverID,
    u8 blood,u8 mineID,u32 startSec,u32 posX,u64 score?),u16}`（`sc_twins_self`
    读一个 `PM_Twins_Player_S` 后把 roleID/serverID 写 `+0xb4/+0xb0`，再读
    u16 到 `+0x238`）。
  - `0x3c3f sc_twins_mov {u8 status}`（`PM_LayerTwinsMain` 把结果写回玩家
    飞机节点，status 2 弹 `50000108`）；`0x3c41 sc_twins_attack {u8 status,
    u16, sc_fight body, u16 rewardCount, TK_RewardData×n}`（status 1/2 走
    战斗场景与结算，3..8 弹提示）。
  - `0x3c44 sc_twins_update {u16 playerStateCount, PM_Twins_Player_S×n,
    u16 mineStateCount, PM_Twins_Mine_s×n(u8 mineID,u8 state,u8 attr,u8,
    u32 startSec,u64 nowBlood,u64 maxBlood,u16 posX,u16 posY,u16×3?)}`
    （按 role/server 与 mineID 增量更新状态）。
  - `0x3c46 sc_twins_role_dtl {u16 fairyCount, PM_Carlos_Fairy×n(u32 typeID,
    u32 nowHp,u32 maxHp,u8 rank,u32 skin), u16, 战报/阵容尾部}`；
    `0x3c50 sc_twins_get_talk {u16 count, count×PM_Twins_Talk(u32 roleID,
    string name,string data)}`；`0x3c53 sc_twins_talk {PM_Twins_Talk}`；
    `0x3c52 sc_twins_rank {u16 count, count×PM_Twins_Rank_Del}`（不经过
    Manager，`PM_LayerTwinsMain` 收到后开 `PM_LayerTwinsDamage`）。
  - `0x3c57 sc_twins_open_reward_box {u8 status[,u16 rewardCount,
    TK_RewardData×n]}`；status 1 才读奖励列表并打开
    `TK_LayerRewardMore`、把当前宝箱 `PM_Twins_Box_info` 标为已开，
    否则仅弹错误文案；`0x3c54` 无 payload，清提示、延时 2 秒
    `PM_LayerTwinsFight::toEnd` 结束战场。
  - DTO 语义：玩家/矿点/家园坐标均为 `u16/10`；矿点带 `state/attr/
    nowBlood/maxBlood/startSec/moveTarget/display`；`PM_Twins_Player_S`
    是 10 人同步最小状态（roleID、serverID、blood、mineID、pos、score），
    `PM_Twins_Player` 另含 name/level/speed/attr/fly；全部字段由服务端下行，
    客户端不推导任何战斗/经济数值。
- 配表/配置缺口：
  - `PM_TwinsManager` 构造函数调用 `initAirCraftTemplete()`、
    `initDragonIslandTempLete()`、`initDragonBoxTemplete()` 三个配置加载
    钩子，三者反编译均为 **8 字节 `return 1` 空函数**，即客户端/数据层零配置
    表加载；服务端可读目录也无 `xml/twins*`/`*dragon*` 目录，非 `.bin`
    xml 全文搜索“双子”仅命中 `functions`/`courtmoudle`/`function_rule`/
    `email_system`（邮件文案 tid 1118–1120）与地图标签 `guandu_map`。
  - 规则文本中的 10 人匹配、2 阶段 4+2 首领刷新与换位、专精 100%/50%
    伤害倍率、75%/50%/25% 血量免疫阈值、40 分钟战场时钟、5 档按伤害排名
    发宝箱、每日 1 次免费 + 1 次钻石购买价格/跨天清零，以及飞机/飞行器
    属性、矿点血量/产出、家园位置、伤害榜与奖励、聊天/挂机处罚，全部没有
    机读配表；`xml/functions` 只给等级 60。
  - 线序中 `0x3c53 sc_twins_talk` 无长度前缀与 `0x3c57` 奖励尾包也缺少
    官方字段表；`sc_twins_info` 的 `u16×5/u8×2/u8+u32` 只有客户端消费位点
    没有语义名；`0x3c44` 两段计数的第二段类型只能从 `PM_Twins_Mine_s`
    反推。
- 缺口/冻结结论：
  - 核心循环是 **10 人跨服岛屿战场**：服务端必须生成/同步 10 名玩家与
    其飞机（`PM_Twins_Player`）、家园/矿点（`PM_Twins_Home/Mine`）、
    2 阶段 4+2 首领（`PM_Twins_Mine` 血量/状态/换位）、战斗与 40 分钟时钟、
    5 档伤害排名宝箱与每日次数/钻石购买、跨服聊天的全部状态；单角色
    Role/repository/catalog 无任何双子战场、次数、宝箱、排名、聊天状态，
    现有 14 条服务端 generated stub 只会回零值包，无法自洽。
  - 14 条全部保留 generated stub，不写空 handler；登记
    `M54_CLOSURE_SCOPE.md` §6。无代码/schema 改动（仍 v85），
    `vertical_slice` 575 / `persistence_check` 538 /
    `stub_report --no-log` 401/855 不变。

## 4.31 农场大作战（阵营战）冻结（M54 A3 切片 28）

- 范围：`PM_FarmerBattleManager` 14 组请求/应答（`0x4a39 time → 0x4a3a`、
  `0x4a3b systemBuff_time → 0x4a3c`、`0x4a3d read → 0x4a3e`、
  `0x4a3f energy → 0x4a40`、`0x4a41 info → 0x4a42`、
  `0x4a43 choose_camp → 0x4a44`、`0x4a45 area_info → 0x4a46`、
  `0x4a47 area_do → 0x4a48`、`0x4a49 report → 0x4a4b`、
  `0x4a4c rank → 0x4a4e`、`0x4a4f steal → 0x4a50`、
  `0x4a51 buy_energy → 0x4a52`、`0x4a55 bag → 0x4a56`、
  `0x4a57 reward → 0x4a59`），另有推送 `0x4a54 sc_farmerBattle_buff` 与
  `0x4a5a`（充值 buff 成功）；14 条请求均保留 generated stub。线序里
  `0x4a49→0x4a4b`、`0x4a4c→0x4a4e`、`0x4a57→0x4a59` 三组应答不连续，但
  `frame.hpp::ResponseCommandFor` 未登记、generated 分派仍按 `request+1`
  回包（`0x4a4a/0x4a4d/0x4a58`），`0x4a54/0x4a5a` 也未登记推送。
- 入口/可达性：
  - 客户端没有 `xml/functions`/`courtmoudle` 入口 type；玩法挂在**大冒险**
    (`PM_LayerAdventureV2BeInvited`) 与**主界面活动小游戏**两个入口：
    `TK_SceneLoading::initDataOnFrame` 启动即发 `0x4a39 time` 与
    `0x4a3b systemBuff_time` 写入活动窗口；`PM_LayerAdventureV2BeInvited::
    onButtonClick1` 在 `preBegin < now < end` 时发 `energy+info`，收到
    `0x4a42` 且 `+0x300` 标记后进入 `PM_LayerFarmerBattleSign`/
    `PM_LayerFarmerBattleMain`；`onCloseClick` 活动期内发 `0x4a3d read`。
  - 另一入口走 `PM_LayerHome` 的小游戏浮窗：`PM_LayerPopMiniGameUnit`
    case 2 创建 `PM_FarmerBattleEntrance`，数据来自
    `PM_CrossFogManager::cs_planeExplore_mini_game_show 0x62ee`；`onClick`
    校验角色等级 ≥ 120（`0x78`）且 `serverTime` 落在 `gameBeginTime < now <
    gameEndTime`，通过后同样发 `energy+info` 再按 `0x4a42` 的 camp 分派
    `PM_LayerFarmerBattleSign`（未选阵营）或 `Main`。当前服务端 `0x62ee`
    generated stub 只回空列表、`0x4a3a` 回全 0 窗口，两处入口都不会打开。
  - `xml/functions`/`courtmoudle` 无对应条目；`xml/function_rule` 885
    「信使大战」与 `xml/email_system` tid 1235–1280 的 7 套主题邮件
    （信使/吐槽/可乐/新春/粽子/月饼/暖冬大作战）是同一玩法换皮规则，
    但 885 未挂任何入口函数。
- 客户端交互/调用点：
  - 选阵营：`PM_LayerFarmerBattleSign::onJoinRedClick` 发 `choose_camp(1)`、
    `onJoinBlueClick` 发 `choose_camp(2)`。
  - 主界面：`Main::tickFresh` 定时发 `energy`；`onMyBagClick` 发 `bag`；
    `onBuyEnergyClick`/`commit` 发 `buy_energy`；`OtherHouse::onStealClick`
    发无参的 `steal`（目标由服务端选定，请求不携带目标玩家）。
  - 操作区：`NodeFarmerBattleArea::onClick` 先发 `area_info(areaID)`，同时
    发 `report`；`PM_LayerFarmerBattleManual::commitOperate` 发
    `area_do(areaID, operation)`（请求为 `u8 areaID,u8 operation`），
    服务端回包 `status=1` 才更新 `canDoNum/alreadyDoNum/leftEnergy/
    mySun/otherSun`，2/3/4 仅弹错误文案。
  - 排行榜：`PM_LayerFarmerBattleDonate` 的今日/历史 × 区域 1..4 发
    `rank(type)`，`type = tab*10 + area`（tab 1=今日、2=历史，故 11..14 /
    21..24）；`Manual::onDonateClick` 固定发 `rank(11)`。
  - 领奖：`PM_LayerFarmerBattleReward` 的胜/负 × 区域 1..4 发
    `reward(type)`，`type = winLose*10 + area`（1=胜、2=负，故 11..14 /
    21..24）；`0x4a59` 回 `rewardType + count + 奖励行`，清空
    `+0x98` 数组后重建。
  - 充值加成：`PM_LayerFarmerBattleBuffHouseNewItem::onButtonClick1` 读
    `farmbattle_buff` 行的 `area`/`charge_num`，调
    `TK_ShopManager::cs_shop_set_pay_type(0, 0x67, charge_num, [area])`
    （`0x29ec`）；`onServerMsgRecv` 等 `0x29ed {u32 status, u32 charge}`，
    status==1 调 `payPrice(charge)`，再等 `0x4a5a {u32 charge}` 弹
    `PM_LayerFarmerBattleBuffHousePaySuccess`。
- 线序（按 `PM_FarmerBattleManager` 各 `sc_farmerBattle_*` 读法）：
  - 请求：`0x4a43 choose_camp [u8]`、`0x4a45 area_info [u8]`、
    `0x4a47 area_do [u8 area,u8 op]`、`0x4a4c rank [u8]`、
    `0x4a57 reward [u8]`；其余 `time/systemBuff_time/read/energy/info/
    report/steal/buy_energy/bag` 空请求。
  - `0x4a3a {u8 gameID,u32 preBegin,u32 begin,u32 end,u8 flag}`；
    `0x4a3c {u8 areaID,u16 buffTypeID,u32 preBegin,u32 begin,u32 end,u8 flag}`
    （存到单个 `p_farmerBattle_system_buff`）。
  - `0x4a42 {u8 camp,u16 leftEnergy,u16 maxEnergy,u32 mySun,u32 myPlayerNum,
    u32 otherSun,u32 otherPlayerNum,u32 energyCost,u16 buffCount,
    buffCount×{u8 areaID,u16 buffTypeID,u32 endTime},u8 sysAreaID,
    u16 sysBuffTypeID,u32 sysPreBegin,u32 sysBegin,u32 sysEnd}`；
    `0x4a54` 推送同形 buff 列表，按 areaID 覆盖/新建玩家 buff。
  - `0x4a40 {u16 leftEnergy}`；`0x4a44 {u8 camp}`；
    `0x4a46 {u8 areaID,u32 canDoNum,u32 alreadyDoNum}`；
    `0x4a48 {u8 status[,u8 areaID,u32 canDoNum,u32 alreadyDoNum,
    u16 leftEnergy,u32 ?,u16 ?,u32 mySun,u32 otherSun]}`。
  - `0x4a4b {u16 count, row×{u32 roleID?,u16 kind,u16 strCount,
    strCount×string}}`（战报动态）；`0x4a4e` 排行
    `{u8 rankType,u16 count, row×{u16 rank,string name,u32 score1,
    u32 score2,u8,u8,u16,u32}, selfRow{同 8 字段}}`。
  - `0x4a50 {u8 status[,u8,u16 leftEnergy]}`；
    `0x4a52 {u8 status[,u32 energyCost,u16 leftEnergy]}`；
    `0x4a56 {u32 myArea1,u32 myArea2,u32 myArea3,u32 otherArea1,
    u32 otherArea2,u32 otherArea3}`；
    `0x4a59 {u8 rewardType,u16 count, row×{u16 id,u16 flag,
    PM_RewardInfo}}`。
  - `0x4a5a {u32 charge}` 与 `0x29ed {u32 status,u32 charge}`（见充值链路）。
- 配表/配置缺口：
  - 客户端全量本地表只有 `xml/farmbattle/` 三张：`farmbattle_resource`
    7 行（ID 21..27，主题 7 套的 UI ccbi/图标/区域文案）、
    `farmbattle_charge` 3 行（`6/30/50` 元 → 体力 `20/105/180`、
    buff 时长 `5/20/30` 分钟）、`farmbattle_buff` 87 行（7 主题 ×
    3 区 × 3 档付费档 + 免费档，其中主题 22 多一组免费 buff 1013；
    `charge_num` 6/30/50、`duration` 300/1200/1800、`rate` 1、
    `energy` 20/105/180；末行 theme 字段带一个尾随垃圾字节）。
    `initConfig` 只加载
    `farmbattle_resource`，`initBuffConfig` 只加载 `farmbattle_buff`。
  - 规则文本（`function_rule` 885）说明了“选阵营 → 缴费/制热/供暖三区
    操作、每 2 分钟回 1 体力、每日 0 点刷新、末 3 天回体翻倍、前区能量流入
    后区、按供暖区总量判胜负、按区贡献排名发邮件奖励、充值选区的倍率加成与
    系统定时加成、前十称号”，但**没有**体力上限/初始值/单次操作消耗/每区
    产出与递增、`area_do` 的 status 2..4 条件、`myNum/otherNum/sun` 归属、
    实时排行/战报条目、`rank(type)` 的 4 个区与今日/历史口径、`reward(type)`
    的 8 组奖励内容、胜负发奖与结算时间、充值到账与系统 buff 时间表等任何
    机读数值；`xml/activity*` 无对应活动行，`xml/functions`/`courtmoudle`
    无入口。
  - 服务端能自动得到的只有 `farmbattle_charge`/`farmbattle_buff` 的付费
    商品参数（客户端自己读取），玩法侧所有状态（活动窗口、阵营人数与
    sun/area 计数、玩家体力与 buff、贡献榜、战报、领奖状态、充值到账）
    全部由 `sc_farmerBattle_*` 下发；`Role`/`repository`/`catalog` 无任何
    农场阵营状态。
- 缺口/冻结结论：
  - 这是**双阵营全服竞争活动**：要求所有玩家共享 `my/other` 双方 3 区
    计数、太阳值与玩家数，按区/今日/历史维护贡献榜与战报，按活动结算发
    胜负/排名/参与邮件与称号，并提供付费 buff 的选区/到账（`0x29ec/0x29ed`
    与 `0x4a5a`）。现有服务端 `0x62ee` 小游戏列表为空、`0x29ec` 只打日志
    不回 `0x29ed`、`0x4a3a` 活动窗口全 0、14 条 farmer 命令均为
    generated stub；在不编造全部数值、全服共享状态和充值回调的前提下无法
    形成自洽闭环。
  - 14 条全部保留 generated stub，不写空 handler；登记
    `M54_CLOSURE_SCOPE.md` §6。无代码/schema 改动（仍 v85），
    `vertical_slice` 575 / `persistence_check` 538 /
    `stub_report --no-log` 401/855 不变。

## 4.32 迷雾探索冻结（M54 A3 切片 29）

- 结论：`PM_CrossFogManager` 14 条 `cs_planeExplore_*` 命令仅做协议/入口/配表取证后
  冻结，全部保留 generated stub，不写空 handler；无代码/schema 改动（仍 v85），
  `vertical_slice` 575 / `persistence_check` 538 / `stub_report --no-log` 401/855
  不变，登记 `M54_CLOSURE_SCOPE.md` §6。
- 14 组请求/应答（全部与请求连续 `+1`，`frame.hpp` 无需额外登记）：
  - `0x62d4 cs_planeExplore_is_open → 0x62d5`：应答 `u8 stage`（0 关闭/1 进行中/
    2 结算展示），客户端同时置 `open = stage != 0`。
  - `0x62d6 cs_planeExplore_info → 0x62d7`：`u32 endTime,u8 sceneId,u64 maxScore,
    u16 rankNum,u8 tickets,u8 canBoughtNum,u16 costNum`；无活动 stage/时钟来源。
  - `0x62d8 cs_planeExplore_buy_ticket → 0x62d9`：应答 `u8 status,u16 rankNum`；
    `status=0` 本地 `tickets+1` 并提示 `21000073`，否则提示 `20000280`。
  - `0x62da cs_planeExplore_achieve_list → 0x62db`：`u16 count`，每行
    `u8,u8,u8,u32,PM_RewardInfo`，尾部 `u16,u64×4`；客户端按 `getAchievementRewardStatus`
    （type 1..5 对应 `u16`/`u64` 进度阈值）排序，`rewarditemid1..4` 来自
    `fog_achievement_reward`。
  - `0x62dd cs_planeExplore_achieve_reward → 0x62de`：请求 `u8`；应答先 `u8 status`，
    `status=0` 再读 `u8 + u8,u8,u8,u32,PM_RewardInfo`（协议 dump 仅列 4×u8+u32，
    漏掉结构体），非 0 提示 `80510001`。
  - `0x62e0 cs_planeExplore_rank_list → 0x62e1`：`u16 count`，每行
    `string name,u32,u32,u8,u16,u16`；只够填排行名次/角色展示，不含全服状态来源。
  - `0x62e3 cs_planeExplore_start → 0x62e4`：请求 `u8 mode`（1 训练场/2 迷雾探索）；
    应答 `u8 status`，`status=0` 再 `u16 outerCount` + 每层 `u16 innerCount` +
    `innerCount×u16` 的嵌套落物表，并置本地 `curGameLv=1`。
  - `0x62e6 cs_planeExplore_upload → 0x62e7`：请求 `u8,u16`，用于碰撞/清除/关闭时
    上报道具进度；客户端 `PM_LayerCrossFogMain` 虽注册 `0x62e7` 但不处理。
  - `0x62e8 cs_planeExplore_finish → 0x62e9`：请求 `u32 score`；应答 `u8 status`，
    `status=0` 再 `PM_RewardInfo + u32 serverResultIntegral`；`PM_LayerCrossFogMain`
    另注册 `0x62e9` 并无条件本地置 game over、重拉 info、打开
    `PM_LayerCrossFogGameOver`（显示本地 `+0x36c` 分数）。
  - `0x62ea cs_planeExplore_next → 0x62eb`：请求 `u32 score`；应答又是同形嵌套落物表
    `u16/u16/u16...` 加 `u8 gameLv`。
  - `0x62ec cs_planeExplore_preview_reward → 0x62ed`：`u16 count + count×u16 itemID`。
  - `0x62ee cs_planeExplore_mini_game_show → 0x62ef`：`u16 count`，每行
    `u8 gameType,u32 begin,u32 end`；同一列表也供农场大作战/干饭王/黄金矿工/幸运点
    等小游戏入口使用。
  - `0x62f2 cs_planeExplore_rank_preview → 0x62f3`：`u16 count`，每行
    `u16 rankStart,u16 rankEnd,PM_RewardInfo`（协议 dump 只列 3×u16）。
  - `0x62f5 cs_planeExplore_use_item → 0x62f6`：请求 `u16 itemID`；`0x62f6` 由
    `PM_LayerCrossFogMain` 单独注册并仅调用 `refreshSkillCostFunc`。
  - push：`0x62f1 sc_planeExplore_mini_game_status`（`u8 gameType,u8 status`，0 移除
    列表项/1 重拉 `0x62ee`）；`0x62df` 置 `pushRedShow=1`（实现中未见写入者）。
- 入口与玩法链路：
  - `TK_SceneLoading::initDataOnFrame` 启动时注册 `0x62d5..0x62f3` 并发送
    `is_open + mini_game_show`；`PM_LayerPopMiniGameUnit::onResetWnd` case 1
    → `PM_CrossFogEntrance::create`，`onClickGoFunc` 调 `onClick`（`is_open+info`），
    收到 `0x62d7` 后由 `PM_CrossFogEntrance::onServerMsgRecv` 检查
    `getIsFunctionOpen`（规则 884 §7：等级 >80 或 VIP >3）才打开
    `PM_LayerCrossFogMenu`。关闭菜单 `onCloseClicked` 调
    `PM_FunctionManager::goFunction(0x12d=301)` 返回主页（`xml/functions` type 301
    是「主页」level 1，不是入口）。
  - `PM_LayerCrossFogMenu` 显示 `rankNum/maxScore/tickets`，剩余时间 `(endTime+2)-now`
    走完且 `stage=1` 时重拉 `is_open+info`；页签切换拉 `rank_list/preview_reward`，
    `onAchivmentClick` 拉 `achieve_list`，`onRewardClicked` 打开
    `PM_LayerCrossFogRankReward`（`rankRewardData` 为空时拉 `rank_preview`）。
  - `PM_NodeCrossFogExplore` 选模式并 `confirmInGame` 发 `start(curGameType)`、
    `confirmBuy` 发 `buy_ticket`、选飞机走 `PM_KarosManager::cs_carlos_plane_select`
    (`0x3a06→0x3a07`)；`PM_LayerCrossFogMain` 在本地 tick 生成/移动落物、碰撞后发
    `upload/next/use_item/finish`，`PM_LayerCrossFogMain::createOneRowFallItem` 直接
    消费 `sc_planeExplore_start/next` 下发的两层落物表，`refreshLevelData` 用
    `fog_exploration` 的 `speed/scene_speed`（表 `0xaa`）与 `fog_exploration_main`
    的 `Invincible_time/Invincible_point`（表 `0xa9`），`PM_CrossFogFallItem` 按
    落物 type 2/3/4 取 2×1/1×2/1×1 并区分积分/双倍/材料三类。
- `xml/crossfog` 仅有 4 张静态表（TSV 带 BOM、3 行表头、末行带垃圾字节）：
  - `fog_exploration` 50 关：`time=30,speed=3,scene_speed 0.5→0.1`；
  - `fog_exploration_main` 5 关：scene ccbi、`itemId1/itemId2` 实际存
    `pic_fog_exploration.plist/...png` 图标路径、`Invincible_time=8`,
    `Invincible_point=100`、`integral5..10=10/10/15/20/25/30`；
  - `fog_achievement_reward` 32 行：scene 1/2 × type 1 积分阈值 200..3000（7 档）
    / type 2 探索次数 3/5/8/10/15/20/25/30/50（9 档），每行 4 组
    `rewarditemid/rewarditemcount`；
  - `fog_rank_reward` 7 档（1、2–5、6–10、11–20、21–50、51–100、101–200），每档
    4 组道具奖励；无称号 ID 表。
  - `initConfig` 只加载表 `0xa8`（排行奖励）、`0xa9`（主配置）、`0xaa`（关卡）、
    `0xa7`（成就任务 `type/id/num/name/scene/rewarditemidN/rewarditemcountN`）；
    `xml/item` 21641–21646 是技能消耗道具：光能宝石(清 20 障碍)/翡翠之心(清 50)、
    蕴能磁石(吸 4 排)/聚能磁髓(吸全屏)、祝福之羽(复活 10 秒)/祝福之心(复活 30 秒)，
    21647+ 为 80 碎片合成；规则 884 写极光炮清 20/40，与道具描述 50 冲突。
- 规则 `xml/function_rule` 884 仅中文长文（9 条）：训练场无限次仅金币/不计排行，
  迷雾探索每日 1 次免费、钻石买次数、计排行；飞机左右移动碰障碍立即结束，结算后
  发奖；多关速度递增、进度给 8 秒无敌；3 种障碍/3 类奖励（积分加成、积分翻倍、
  道具材料）；结束后 10 分钟展示再发排行奖励与 7 档称号（幽冥冒险王/幽冥船长/
  幽冥探险家/迷雾宗师/迷雾大师/迷雾玩家/迷雾行者）；等级 >80 或 VIP >3 可参加。
- 服务端现状与冻结原因：
  - `generated_handlers.cpp` 14 条均 generated stub（`17805–17818` 注册）：
    `is_open/buy_ticket/finish/upload/use_item` 不写任何应答字节，
    `achieve_list/achieve_reward/info/mini_game_show/preview_reward/rank_list/
    rank_preview/start` 仅写固定 0 占位，其中 `mini_game_show` 回空列表、
    `is_open` 无 stage、`info` 全 0；因此启动既不展示小游戏入口，也无法打开活动。
  - Catalog/Role/repository 无任何 crossfog 解析或表/列；缺活动开启/结束与展示窗口、
    每日免费票/购买次数/钻石价格、训练场与探索次数/重置、落物与障碍生成表、积分
    系数/随机区间、技能冷却/消耗校验、成就进度与领奖去重、全服排行/结算发奖/称号
    与角色状态；核心玩法是客户端实时飞行碰撞，服务端需生成并校验逐行落物与结算。
  - 14 条保留 generated stub，不写空 handler；冻结登记 `M54_CLOSURE_SCOPE.md` §6。

## 4.33 干饭王冻结（M54 A3 切片 30）

- 结论：`PM_EatKingManager` 10 条 `cs_foodie_*` 命令仅做协议/入口/配表/客户端状态机取证后
  冻结，全部保留 generated stub，不写空 handler；无代码/schema 改动（仍 v85），
  `vertical_slice` 575 / `persistence_check` 538 / `stub_report --no-log` 401/855
  不变，登记 `M54_CLOSURE_SCOPE.md` §6。
- 10 组请求/应答（无推送命令；`0x4b0b→0x4b0d`、`0x4b12→0x4b14`、
  `0x4b15→0x4b17` 三组应答不连续，`frame.hpp::ResponseCommandFor` 未登记、
  generated 分派仍按 `request+1` 回包 `0x4b0c/0x4b13/0x4b16`）：
  - `0x4b01 cs_foodie_time`（空参）`→ 0x4b02`：`{u32 beginTime,u32 endTime,
    u8 gameID}`；`gameID` 对应 `xml/foodie_resource` 的 31/32/33 三套主题，
    `begin/end` 供入口判定活动窗口；客户端另按本地时间 6..17 点切昼夜。
  - `0x4b03 cs_foodie_info`（空参）`→ 0x4b04`：`{u32 gameEndTime,
    u32 currentScore,u16 leftTimes,u32 countCost,u32 maxScore,u8 roleState,
    u32 roleStateEndTime}`；`roleState=1` 为中毒反向操作并带结束时间，
    `maxScore` 用于角色分数等级底色（`maxScore/5` 分段）。
  - `0x4b05 cs_foodie_start`（空参）`→ 0x4b06`：`{u8 status[,u32 gameEndTime]}`；
    `status=1` 成功并置结束时间、本地清零本局分数并 `leftTimes-1`，2/3 弹提示。
  - `0x4b07 cs_foodie_eat`（空参）`→ 0x4b08`：`{u8 status[,u16 scoreDelta,
    u8 multiplier,u32 currentScore,u8 roleState,u32 roleStateEndTime]}`；
    `scoreDelta` 为负播放扣分、`multiplier>1` 播放加倍/加分特效，
    `roleState/roleStateEndTime` 更新中毒状态。
  - `0x4b09 cs_foodie_end`（空参）`→ 0x4b0a`：`{u8 status[,u32 score,
    u32 result]}`；`status=1` 后两字段供 `PM_LayerEatKingResult` 显示总分与
    0 失败/非 0 胜利动画。
  - `0x4b0b cs_foodie_task`（空参）`→ 0x4b0d`（+2）：`{u16 count,
    count×{u16 taskID,u32 progress,u8 state}}`；`state` 0 未完成/1 可领/2 已领，
    客户端按 `indexCompare` 排序并刷新任务页。
  - `0x4b0e cs_foodie_commit_task`（请求 `u16 taskID`）`→ 0x4b0f`：
    `{u8 status[,u16 taskID,u16 leftTimes]}`；`protocol.yaml` 记了 3 个 u16，
    反编译实际是 `taskID` 加匹配/未匹配分支各读一次 `leftTimes`（成功分支
    `{status,taskID,leftTimes}`），`status=1` 置任务状态 2 并回写剩余次数。
  - `0x4b10 cs_foodie_buy_count`（空参）`→ 0x4b11`：`{u8 status[,u32 countCost,
    u16 leftTimes]}`；`status=1` 更新下次购买花费与剩余次数，2/3 弹提示。
  - `0x4b12 cs_foodie_rank`（空参）`→ 0x4b14`（+2）：`{u16 count,
    count×{u16 rank,string name,u32 serverID,u32 headID,u8 sex,u8 title,
    u16 level,u32 score}, self{同 8 字段}}`；`count` 后先列表再追加自己一行，
    为全服积分排行展示。
  - `0x4b15 cs_foodie_reward`（空参）`→ 0x4b17`（+2）：`{u16 count,
    count×{u16 id,u16 flag,PM_RewardInfo}}`；为排行奖励预览/列表，`protocol.yaml`
    只列到 `u16,u16,u16`，漏掉 `PM_RewardInfo`。
- 入口/可达性：`TK_SceneLoading::initDataOnFrame` 启动即 `RegisterProto` 并发送
  `0x4b01 cs_foodie_time`；主界面小游戏浮窗 `PM_LayerPopMiniGameUnit::onResetWnd`
  case 3 创建 `PM_EatKingEntrance`（小游戏列表来自 `0x62ee`
  `cs_planeExplore_mini_game_show` 的 gameType=3），`onClickGoFunc` case 3 调
  `PM_EatKingEntrance::onClick`：要求等级 ≥120（`0x78`）且 `serverTime` 落在
  `0x4b02` 的 `beginTime < now < endTime`，通过后发 `0x4b0b cs_foodie_task` 与
  `0x4b03 cs_foodie_info`，收到 `0x4b04` 后由 `PM_EatKingEntrance::onServerMsgRecv`
  创建 `PM_LayerEatKingMain`。`xml/functions`/`xml/courtmoudle` 无该玩法入口条目；
  当前服务端 `0x62ee` generated stub 回空列表、`0x4b02` 回全 0 窗口，入口不可达。
- 客户端状态机：`PM_LayerEatKingMain` 进入时把 `gameEndTime` 与 `serverTime` 比较，
  已过期且非 0 直接发 `cs_foodie_end`，未过期置游戏中；`onStartClick` 发
  `cs_foodie_start`；角色移动与食物刷新在客户端本地进行，吃到食物即删本地食物并发
  `cs_foodie_eat`，仅消费服务端回包的分差/加倍/总分/中毒状态；`tickTime` 倒计时归零
  或 `onEndClick` 发 `cs_foodie_end`，收到 `0x4b0a` 显示结果页；`onBuyEnergyClick`
  仅显示服务端下发的 `countCost` 并确认后发 `cs_foodie_buy_count`；任务页/排行页/
  奖励页分别由按钮打开并各自发送 `cs_foodie_task`/`cs_foodie_rank`/`cs_foodie_reward`。
- 本地配表（全部位于 `xml/foodie_*`，TSV 3 行表头、非 BOM、末行带尾垃圾字节）：
  - `foodie_resource` 3 行（ID 31/32/33）：仅 `entrance/map_resource/ui_resource/
    building1..3/result_resource/food_resource1..5/role/enemy/enemy_hit_effect1/0/
    be_hit_delay` 展示资源（三套地图/食物/角色 spine, delay 150/150/224）；
  - `foodie_task` 6 行（ID 1001/1011/1021/1031/1041/1051）：仅 `ID/des/rewardnum`
    三列（充值一次 +2 次、消耗 20000 钻石/排位赛/3V3/修行之地/跨服竞技场各 +1）；
    `initTaskConfig` 还读 `maxValue` 列但表中不存在，恒为 0；
  - `foodie_language` 74 行（ID 1..74）：人物/建筑/AI 三类气泡文案与 `showCD`
    7 秒、`disappearCD` 2..3 秒，纯文本资源。
  - `xml/function_rule` 886 只有中文规则：每日免费次数随 VIP 变化（仅列
    VIP1=3、VIP2=4、VIP5=5、VIP10=6、VIP15=8，缺 VIP0 与中间档）、每日最多买 5 次、
    可通过活动任务获得次数；每局 5 分钟，吃食物随机加分或扣分且可能加倍、扣分不
    加倍，可能中毒后反向操作；单局总分上限 500（超过即失败），胜利有效分计入排行、
    失败记 0 分；排行分数 ≥60000 才可按排名领奖，活动结束后邮件发奖。
  - `xml/email_system` tid 1241 仅有「最强干饭王排名奖励」邮件文案占位，无奖励内容；
    `xml/item` 无干饭王购买/奖励/称号配表；`role_vip_config` 只有通用 VIP 次数，
    不含本玩法每日免费次数映射。
- 服务端现状与冻结原因：
  - `generated_handlers.cpp` 10 条均 generated stub（`17868–17877` 注册）：
    `cs_foodie_time` 回 `{0,0,0}`（无活动窗口/gameID）、`info` 7 字段全 0、
    `start` 回 `{u8 0}`、`eat/end/task/buy_count/reward` 只回固定 0 占位、
    `commit_task` 回 `{u8 0,u16×3}`、`rank` 回空列表加全 0 自己行；所有请求
    状态码均为失败/空数据，客户端无法开始或结算。
  - `Catalog`/`Role`/`repository` 无任何干饭王解析或表/列，`frame.hpp` 未登记
    三组非连续应答；缺活动开启/结束时间与游戏主题选择、VIP 每日免费次数完整表、
    购买次数货币/价格公式、每局 300 秒与上限 500 的失败规则、食物正负分随机区间/
    加倍概率/中毒概率与持续时长、本局与历史最高分持久化、任务进度来源（充值/消费
    钻石/排位/3V3/修行之地/跨服竞技场）与领取去重、全服排行/60000 门槛/赛季结算
    与排行奖励/称号/邮件发奖状态。
  - 10 条属于**全服排行 + 多系统任务进度 + 活动赛季结算**玩法，且关键数值与排行
    奖表全部缺失；不写空 handler，保留 generated stub，冻结登记
    `M54_CLOSURE_SCOPE.md` §6。

---

## 4.34 钓鱼大赛冻结（M54 A3 切片 31）

- 结论：`PM_FishingMatchManager` 5 条 `cs_fishingCompetition_*` 命令仅做协议/入口/
  配表/客户端状态机取证后冻结，全部保留 generated stub，不写空 handler；无代码/
  schema 改动（仍 v85），`vertical_slice` 575 / `persistence_check` 538 /
  `stub_report --no-log` 401/855 不变，登记 `M54_CLOSURE_SCOPE.md` §6。
- 5 组请求/应答 + 1 条推送（`0x565b→0x565d`、`0x565f→0x5661` 两组应答
  不连续，`frame.hpp::ResponseCommandFor` 均未登记，generated 分派按 `request+1`
  会回 `0x565c/0x5660`；中间 `0x565e` 是推送而非应答）：
  - `0x5655 cs_fishingCompetition_info`（空参）`→ 0x5656`：
    `{u8 state,u32 timestampStart,u32 timestampBite,u32 timestampTimeout,
    u8 rodLevel,u8 rodSkinId,u32 targetId,u8 targetNum,u8 targetTotalNum,
    u8 matchState,u32 matchTimestamp,u16 rank}`。`state` 0 空闲/1 垂钓中；
    `timestampStart/Bite/Timeout` 用于 `countdownTick`，客户端另以
    `timestampStart + fishing.xml 鱼竿 time1` 本地算 `timestampEnd`；
    `rodLevel/rodSkinId` 决定主界面 spine 动画与后续 `rod_open` 时长
    （第二项 >= 鱼竿 `maxlevel` 时会覆盖第一项）；`targetId` 为
    `fishingmatch.xml` 的 33060..33067 特殊鱼类，`targetNum/targetTotalNum`
    为目标进度，`matchState` 驱动主界面/排行页分派与结束提示（主界面收到
    `matchState==3` 弹提示关闭；`PM_FunctionManager` 在 `matchState!=2` 时发
    `rank`，`==2` 时开 `PM_LayerFishingMatchMain`）；`matchTimestamp` 供主界面/
    排行页倒计时（负数钳 0，>1 天显示天时分秒）；`rank` 0 表示未上榜。
  - `0x5657 cs_fishingCompetition_rod_open`（空参）`→ 0x5658`：
    `{u8 status[,u32 timestampStart,u32 timestampBite,u32 timestampTimeout]}`；
    `status=0` 成功，置连杆状态=1、写入三段时刻并按鱼竿配置 `time1` 计算
    结束时刻；非 0 弹错误码。
  - `0x5659 cs_fishingCompetition_rod_close`（请求 `{u32 timestamp}`，0 时客户端
    填 `serverTime`）`→ 0x565a`：`{u8 status[,u32 itemID,u16 count,u8 targetNum]}`；
    `status=0` 成功时更新 `targetNum`/`missionCompleted`、把 `itemID/count`
    存入 `tmpFishDataArray` 供 `triggerAction(0xd)` 播起竿动画，并把 `state`
    清 0；非 0 播 `triggerAction(0xf)`、弹提示并立刻重发 `info`。
  - `0x565b cs_fishingCompetition_rank`（空参）`→ 0x565d`（+2）：
    `self{u16 rank,u32 uid,string name,u32 headID,u8 vip,u8 vipFlag,
    u16 level,u8 sex,u8 targetNum,u16 elapsed,u32 serverID} + u16 count +
    count×{同 11 字段}`；`sc_rank` 先清 `playerDataArray`，写入自己行后再按
    `count` 追加榜单行，`sc_rank` 依 `uid==getUID && serverID==getNowServerID`
    标自己；`elapsed` 为完成用时（秒，HMS 展示），`targetNum` 与当前
    `targetTotalNum` 拼进度；`protocol.yaml` 只列到 `count` 后一行，漏循环语义。
  - `0x565f cs_fishingCompetition_reward`（空参）`→ 0x5661`（+2）：
    `{u16 count,count×{u16 id,u16 flag,PM_RewardInfo}}`；客户端以 `id` 匹配
    `fishingmatch.xml` 奖励段的 `startRank` 并用 `RewardInfo` 填充该档奖励
    列表，`protocol.yaml` 只列 `u16,u16,u16`，漏 `PM_RewardInfo`。
  - 推送 `0x565e sc_fishingCompetition_finishTarget`：`{u16 rank}`；写
    `PM_FishingMatchManager::rank` 同时置 `missionCompleted=1`，任务页收到即
    关闭，主界面在无提示队列时弹完成提示。
- 入口/可达性：`xml/functions` type 828「钓鱼大赛」level=90/vip=1，
  `xml/courtmoudle` court type 828 unlocklv=90；`TK_SceneLoading::initDataOnFrame`
  启动即注册并发 `0x5655 info`，`PM_LayerCourtMain::onFunctionClick`、
  `PM_LayerProvingMain::onFunctionClick`、`PM_FunctionManager::taskFunctionJump`
  的 `0x33c` 分支也会发 `0x5655`；`PM_LayerCourtMain`/`PM_LayerProvingMain`/
  `PM_FunctionManager` 的 `onServerMsgRecv` 持有 `0x5656` 回调，再按 matchState
  进入主界面或排行页。当前服务端 `0x5656` generated stub 12 字段全 0
  （`matchState=0`），入口流程会转向 `0x565b rank`，但回包 id 错为 `0x565c`，
  排行/主界面均拿不到有效数据；`0x565e` 推送也未登记。
- 客户端状态机：`PM_LayerFishingMatchMain` 依据 `state` 切换空闲/垂钓按钮，
  任务进度读 `targetNum/targetTotalNum`；点击开始需无阻塞标志并发 `rod_open`，
  成功后 `triggerAction(0xb)` 抛竿；`countdownTick` 用 `serverTime` 比较
  `timestampBite/timestampTimeout/timestampEnd`，在咬钩(0xc)/等待(0xe)/结束
  自动调 `manualEnd` 时切换 spine 动作并重发 `info`；手动收竿发 `rod_close`
  并带 `serverTime`，成功后按 `tmpFishDataArray` 末项 Type 92 物品播
  `fish_%d` 动画（否则 `pullrod_box`），再读 `targetNum`/`missionCompleted`
  刷新；完成目标后仍可继续钓；任务/图鉴/排行/奖励页分别打开
  `PM_LayerFishingMatchTask`/`PM_LayerFishingMatchPreview`/
  `PM_LayerFishingMatchRank`/`PM_LayerFishingMatchReward`，排行页领奖按钮发
  `0x565f reward`。
- 本地配表：`xml/fishingmatch` 27 行（末行截断 `</reward>` 且带尾垃圾字节）：
  `fishpool` 8 条 preview（33060..33067 全部 `istarget="0"`）、`rewards` 11 档
  排名区间（1/2/3/4-10/11-20/21-50/51-100/101-200/201-500/501-1000/
  1001-999999），每档只有 `startRank/endRank/Rankicon/strings`，没有任何
  奖励道具 id/数量；`xml/fishing` 221 行（尾垃圾字节）含 10 级钓鱼等级、
  8 根鱼竿 lv0..7（`maxlevel="6"` 与 lv7 配置并存，`time1` 25..120 秒 /
  `time2` 360..1200 秒，升级奖励金币或 33101/33102 鱼竿物品）、30 档鱼篓、
  3 个渔场（各 24 条 preview 与隐藏目标标记）；`xml/item/item` 中
  33060..33067 为 Type=92「钓鱼大赛中的特殊鱼类」并有 `xml/develop` 67 条
  `<fish>` 喂食属性，33101/33102 为 Type=19 鱼竿物品，`itemsource` 对这些
  鱼仅列 Type 305 来源。规则 `xml/function_rule` 828 只给中文流程：周末
  10:00-12:00 开启、开赛时为所有选手派发目标鱼种与数量、按完成目标用时
  排名、只有完成者可上榜领奖、鱼竿等级生效、比赛中鱼直接获得且完成后仍可
  继续钓、结束后统计排名并通过邮件发奖；822/521 补充普通钓鱼与果实喂食。
  `xml/email_system` tid 1183「钓鱼大赛个人奖励」与 1184「钓鱼大赛参与奖」
  仅有带排名占位的文本，无奖励附件/领取状态。
- 服务端现状与冻结原因：`generated_handlers.cpp` 5 条全为 generated stub
  （`4576–4662`，注册 `17934–17938`）：`info` 12 字段全 0、`rod_open` 写
  `{u8 0,u32 0,u32 0,u32 0}` 伪成功、`rod_close` 写
  `{u8 0,u32 0,u16 0,u8 0}` 伪成功、`rank` 写全 0 自己行加空榜、`reward`
  写 3 个 u16 0；同链普通钓鱼 `PM_FishManager` 9 条（`0x5529/0x552b/0x552d/
  0x5531/0x5533/0x5535/0x5537/0x5539/0x553b`，`4443–4575` 注册
  `17925–17933`）也全是只回 0/空占位的 generated stub，Catalog/Role/
  repository 无钓鱼鱼竿等级、鱼篓、鱼类背包或比赛状态，故比赛 `rodLevel` 与
  收竿产物也无来源。缺周末场次与目标鱼/数量排期、鱼种咬钩/成功概率与
  权重、`time1/time2` 在比赛中的服务端校验、全服完成用时排行、11 档排名
  奖励道具与数量、邮件发奖与领取去重、跨局/赛季持久化；5 条属于全服
  计时排行 + 活动赛季结算 + 邮件发奖玩法，且关键奖励与目标配表缺失，
  保留 generated stub，冻结登记 `M54_CLOSURE_SCOPE.md` §6。

---

## 4.35 友谊比拼冻结（M54 A3 切片 32）

- 结论：`PM_FriendshipCompetitionManager` 21 条 `cs_friendshipCompetition_*` 命令
  仅做协议/入口/配表/客户端状态机取证后冻结，全部保留 generated stub，不写空
  handler；无代码/schema 改动（仍 v85），`vertical_slice` 575 /
  `persistence_check` 538 / `stub_report --no-log` 401/855 不变，登记
  `M54_CLOSURE_SCOPE.md` §6。
- 21 组请求/应答 + 2 条推送（5 组应答不连续：`0x58ad→0x58b0` +3、
  `0x58b5→0x58b7` +2、`0x58c4→0x58c6` +2、`0x58c7→0x58c9` +2、
  `0x58ce→0x58d0` +2；`frame.hpp::ResponseCommandFor` 均未登记，generated 按
  `request+1` 会回错 5 个 cmd）：
  - 团/任务/奖励：`0x58ad info`（空参）`→0x58b0` 回
    `{u32 teamId,u32 leaderUid,u16 memberCount,memberCount×(u32 uid,string name,
    u32 headID,u8 sex,u32 serverID,u32 dailyPoints,u32 totalPoints,u128 fightPower,
    u16 level,u32 skinID,u8 成员状态,u8 序号,u8 营地等级,u16 营地帐篷ID,u8 尾标记),
    u32 personalDaily,u32 personalTotal,u32 teamTotal,u16 taskCount,taskCount×
    {u16 taskId,u32 progress,u8 committed},u32 startTime,u32 endTime,u32 campCoin,
    u8×4}`（无本人成员时服务端仍写 3 个 u32 跳过值；`campCoin` 写入
    `PM_FriendshipCampManager::setCampCoin`）；`0x58b1 create`（空参）`→0x58b2`
    回 `u8 status`（0 成功重拉 `info`，1..4 弹错误）；`0x58c1 commit_task` 请求
    `{u16 taskId}` `→0x58c2` 回 `u8 status`（0 重拉 `info`，1/2 提示）；
    `0x58c4 reward` 请求 `{u8 tab=1..4}` `→0x58c6` 回
    `{u8 tab,u16 count,count×{u32 id,u32 state,PM_RewardInfo}}`（客户端按 1..4
    清对应页签数组并重建奖励节点）。
  - 组队/好友/消息：`0x58b5 all_team` 请求 `{u8 page}` `→0x58b7` 回
    `{u8 type,u16 count,count×{u32 teamId,u32 field1,string name,u32 teamPoints,
    u8 memberCount}}`；`0x58b8 search` 请求 `{u32 teamId}` `→0x58b9` 回
    `{u16 count,count×{同队伍行}}`；`0x58ba join` 请求 `{u32 teamId}` `→0x58bb`
    回 `u8 status`（0 成功并减待处理计数，1..6/其他错误）；`0x58bc invite` 请求
    `{u32 uid}` `→0x58bd` 回 `u8 status`；`0x58be answer` 请求 `{u16 msgId,
    u8 accept}` `→0x58bf` 回 `{u8 status,u16 msgId}`（0 成功重拉 `info` 并移除
    该消息）；`0x58dd kick_info` 请求 `{u32 uid}` `→0x58de` 回
    `{u32 uid[,u8 flag,u32 value,u8 day,u8 count1,u8 count2]}`（写入成员
    `+0x58/+0x60/+0x64/+0x65/+0x66`）；`0x58df kick` 请求 `{u32 uid}`
    `→0x58e0` 回 `{u8 status,u32 uid}`（0 成功，1..4 错误）。
  - 里程碑/悬赏奖励：`0x58c7 bountyTask_info`（空参）`→0x58c9` 回
    `{u32 personalValue,u32 teamValue,u16 personalCount,count×{u16 id,
    u32 threshold,PM_RewardInfo,u8 state},u16 teamCount,count×{同上},
    u32 limitStart,u32 limitEnd}`（两组条目阈值分别对比个人/团队友谊值，
    `limitStart/End` 供 `isOpenLimit`/`countdownLimit`）；
    `0x58ca bountyTask_commit` 请求 `{u8 group(1/2),u16 taskId}` `→0x58cb` 回
    `{u8 status[,u8 group,u16 taskId,PM_RewardInfo]}`（成功层读 `group/taskId`
    并弹奖励：protocol.yaml 漏 `PM_RewardInfo`）。
  - Boss/时空秘境：`0x58cc boss_red`（空参）`→0x58cd` 回 `{u8 redDot}`；
    `0x58ce boss_info`（空参）`→0x58d0` 回 `{u8 status,u16 rate,
    u32 monsterTypeID,u16 monsterRank,u64 curHp,u64 maxHp,u8 boxStatus,
    u8 leftFightCount,u16 activeCount,activeCount×{u32 uid,u8 active},
    PM_RewardInfo reward,u32 consumeRepeatFlag,u16 personalRate,u16 maxRate}`；
    `0x58d1 boss_open`（空参）`→0x58d2` 回 `u8 status`（0 置 Boss
    `status=2`，1/2 弹提示）；`0x58d3 boss_active`（空参）`→0x58d4` 回
    `{u8 status[,u32 uid,u8 active,u16 rate,u8 boxStatus]}`（更新成员激活表、
    `rate` 与箱子状态）；`0x58d5 boss_fight`（空参）`→0x58d6` 回
    `{u8 status[,sc_fight_request 结构,PM_RewardInfo]}`（status=0 进
    `TK_SceneGame` 并带奖励列表）；`0x58d7 boss_box`（空参）`→0x58d8` 回
    `{u8 status[,PM_RewardInfo]}`（status=0 展示宝箱奖励）；
    `0x58d9 boss_give` 请求 `{u32 uid}` `→0x58da` 回
    `{u8 status[,u8 leftFightCount]}`；`0x58db boss_view_other` 请求 `{u32 uid}`
    `→0x58dc` 回 `{TK_DataTeamCompare,u32,u8}`（`PM_LayerFriendShipBossMain::
    displayCompare` 消费，打开 `PM_LayerSecretPlacePlayerInfo`）。
  - 推送：`0x58b4 sc_msg` 回 `{u16 count,count×{u16 id,u8 type,string text,
    u32 time}}`（重置消息数组并置未读位）；`0x58c0 sc_notice` 回
    `{u8 type,u8 param}`（`type==1` 弹提示并重发 `info`）；客户端主界面另监听
    未建模 `0x58c3`（弹提示并 `taskFunctionJump(0x12d)`）。
- 入口/可达性：`xml/activity` 第 19 行 `activity_id=18`「友谊比拼」
  （`node_id=1`）；`PM_NodeActivityEntryAll::onResetWnd` 取配置类型 `0x12` 创建
  `PM_NodeFriendshipCompetitionEntrance`，`PM_LayerHome::onResetWnd` 也按
  `getPM_ActivityCfgByID(0x12)` 创建入口；`TK_SceneLoading::initDataOnFrame`
  启动即发 `0x58ad info`，入口 `onClick` 再发 `0x58c7 bountyTask_info`、
  `0x58cc boss_red`、`0x58ad info` 并注册 `0x58b0`；入口/主界面可见性由
  `isOpen()` 用 `info` 下发的 `startTime/endTime` 与 `serverTime` 判定。当前
  `0x58b0` stub 全 0 / 结构错位导致窗口为 0，`isOpen()` 恒 false，入口隐藏，
  且 `0x58ad/0x58b5/0x58c4/0x58c7/0x58ce` 五组应答 id 均错位。
- 客户端状态机：`PM_LayerFriendshipCompetition::onResetWnd` 在
  `teamId==0` 时显示建团/搜索入口，有团时按 `info` 成员/任务/个人与团队友谊值/
  倒计时渲染，任务进度合计读取 `friendship_competition.xml` 的 `task_value`；
  `PM_NodeFriendshipCompetitionEntrance` 红点为消息/未提交任务/`boss_red` 组合；
  建团 `PM_NodeFriendshipCompetitionHead::confirmCreate` 发 `create`，
  `PM_NodeFriendshipCompetitionTask::onCommitClick` 在进度达标且未提交时发
  `commit_task`，`PM_LayerFriendshipCompetitionSearch` 发 `all_team/search/join`，
  `PM_NodeFriendshipCompetitionFriend` 发 `invite`，
  `PM_NodeFriendshipCompetitionMsg` 确认/忽略发 `answer`，
  `PM_LayerFriendshipCompetitionKick` 发 `kick_info/kick`，
  `PM_LayerFriendshipCompetitionReward` 四页签发 `reward`，
  `PM_LayerFriendshipCompetitionLimit` 两列里程碑发 `bountyTask_info/commit`，
  `PM_LayerFriendShipBossMain` 发 `boss_open/active/fight/box/give/view_other`，
  `PM_LayerSecretPlacePlayerInfo` 再接 `boss_give`；营地入口走相邻
  `PM_FriendshipCampManager`（17 条同样全为 generated stub，不在本切片）。
- 本地配表：`xml/friendship_competition` 仅 7 行任务（3 行表头、尾部坏字节）：
  task 1001..1061 / type 100..106，覆盖每日登录、挑战修行之地、开启大冒险、
  钓鱼、时空要塞副本、充值、捕捉精灵，列只有描述文案/次数 `1`/友谊值
  1–5/图标，无任务奖励、每日奖励阈值、队伍人数上限、6 小时 CD、赛季时长或
  结算表；`xml/secretplace_boss` 10 行 boss 1..10（名/图标/资源/描述）无
  HP/技能/掉落/次数/奖励表，规则 840（友谊比拼 9 条：不定期开放、必须成团
  才开任务、每日 0 点重置、每日达标邮件奖励、好友/世界邀请、离队/被踢 6h
  CD 且扣团队友谊值保留个人、个人/团队友谊值越高赛季奖励越高、最后一天
  不可踢人）与 865（时空秘境：全队共享伤害进度、每人消耗轮回印记激活阵眼
  每人 +30% 最高 300%、队长开启法阵、每人每日 2 次可赠送队友、活动结束
  重置且未领宝箱消失、Boss 免控且第 11 回合秒杀）只有中文说明；
  `xml/email_system` tid 1193/1194/1195/1219/1220 仅每日/个人/团队/个人营地/
  团队营地奖励邮件文案，无附件/领奖状态；`xml/medal/medal_handbook_list`
  6 行引用个人/团队奖励称号 43004/43008，`xml/item/item` 仅有 21211 营地币
  Type 19 与 43004/43008 勋章 Type 143；`xml/camp/*` 7 张表属相邻营地面板
  静态配置，不含赛季奖励或 Boss 数值。
- 服务端现状与冻结原因：`generated_handlers.cpp` 21 条全为 generated stub
  （`4965–5253`，注册 `17963–17983`），`info` 写 31 个标量 0（缺真实成员/
  任务循环与团队状态）、`create/commit_task/kick/boss_view_other` 不写应答体、
  `boss_box/boss_fight` 只写 status=0 缺 `PM_RewardInfo` 与战斗结构、
  `boss_info` 写 14 个标量 0 与客户端 8 字段+激活名单+`PM_RewardInfo`+3 尾字段
  结构不符、其余回全 0 空表/伪成功；`protocol.yaml` 漏 `PM_RewardInfo`、
  两列悬赏循环、队伍/成员/任务循环语义，`frame.hpp` 未登记 5 组非连续应答，
  `0x58b4/0x58c0/0x58c3` 推送未建模；Catalog/Role/repository/world.cpp 无任何
  友谊比拼状态。该玩法是 10 人跨账号团队 + 全服排行 + 每日多系统任务 + 两列
  里程碑奖励 + 共享 Boss/时空秘境 + 营地币 + 赛季邮件发奖，缺活动时钟/队伍
  CD/任务奖励/Boss 数值/奖励档位与附件/发奖去重，且相邻营地 17 条、保卫营地
  9 条也全是 stub，无法构造单玩家闭环；21 条保留 generated stub，冻结登记
  `M54_CLOSURE_SCOPE.md` §6。

---

## 4.36 神兽突破/放生冻结（M54 A3 切片 33）

- 结论：`PM_GodSpBreakUpManager` 7 条（`0x48b7 cs_alphaGer_breakInfo → 0x48b8`、
  `0x48b9 cs_alphaGer_break → 0x48ba`、`0x48bb cs_alphaGer_breakRankTop → 0x48bc`、
  `0x48bd cs_alphaGer_breakRank → 0x48be`、`0x48bf cs_alphaGer_breakRank_rewardPreview → 0x48c1`、
  `0x48c2 cs_alphaGer_breakRank_reward → 0x48c3`、
  `0x48c4 cs_alphaGer_breakRank_dailyRewardPreview → 0x48c6`）取证完成，判定冻结：
  入口可达（主城放生榜 + 精灵装备突破按钮），但缺突破等级/消耗/属性/技能解锁/
  排行奖励/每日奖励的机读数值配表，且排行榜/领奖依赖全服其他玩家数据与发奖状态，
  无法形成单玩家闭环；7 条保留 generated stub，登记 `M54_CLOSURE_SCOPE.md` §6。
- 响应路由与线序：`PM_GodSpBreakUpManager::onServerMsgRecv @0x13d9248` 在
  `TK_Message::removeALLMessage()` 后按 cmd 分派 7 个 `sc_*`；`RegisterProto`
  仅注册这 7 个应答，无推送。`frame.hpp::ResponseCommandFor` 缺 2 组非连续映射
  （`0x48bf→0x48c1` +2、`0x48c4→0x48c6` +2），其余 5 组为 request+1。
  `protocol.yaml` 仅记标量读序，漏掉全部嵌套循环与条件负载：
  - `breakInfo` 请求 `{u64 gerUID}` 回 `{u64 gerUID,u16 breakLevel,
    u16 attrCount,attrCount×{u16 serverAttr,u64 value},
    u32 consumeItemTypeID,u16 consumeItemNum,u8 consumeGerNum,
    u32 breakSkillID}`（`sc_alphaGer_breakInfo @0x13d8880`；`breakLevel` 经
    `GerData::setBreakLevel` 写 `GerData+0x186`，`serverAttr` 走
    `serverAlphaAttrToClientAttr` 转客户端属性，属性表存 `+0x30`，`+0x38` 为
    与上次快照 `+0x40` 的差值，末尾复制新值到 `+0x40`；`consumeGerTypeID`
    不在协议中，按目标精灵 `getGerTypeID` 填 `+0x24`）。
  - `break` 请求 `{u64 gerUID,u16 materialCount,materialCount×u64 materialUID}`
    回 `{u8 status}`（`cs_alphaGer_break @0x13d6bd8` 写数组；
    `sc_alphaGer_break @0x13d6d4c` 只读 status，1 时 `TK_Message::showMessage`，
    `PM_LayerGodSpBreakUp::onServerMsgRecv` 清空选材、显示关闭并播 `break`
    动画）。`protocol.yaml` 漏材料数组。
  - `breakRankTop` 请求 `{u16 gerTypeID}` 回 `{u16 selectGerTypeID,u16 count,
    count×rankRow}`；`breakRank` 请求 `{u16 gerTypeID}` 回
    `{u16 selectGerTypeID,u16 myCount,myCount×rankRow,u16 rankCount,
    rankCount×rankRow}`（`sc_alphaGer_breakRank @0x13d8e5c` 分别填首个/第二个
    列表为 `+0x70`/`+0x68`，Top 为 `+0x60`）；`rankRow` 由
    `p_alphaGer_breakRank::creat @0x13d5fa8` 读 `{u16 rank,u16 gerTypeID,
    u16 value,string playerName,u32 serverID}`，客户端按 `rank` 升序排序；
    节点显示 `rank` 图标、`gerTypeID` 精灵卡、`value` 数值、`playerName`、
    `S.<serverID>` 与全榜 `S.<serverID>-<serverName>`。
  - `breakRank_rewardPreview` 请求 `{u16 gerTypeID}` 回 `{u16 selectGerTypeID,
    u16 count,count×{u16 startRank,PM_RewardInfo reward,u8 taskStatus}}`
    （`sc_alphaGer_breakRank_rewardPreview`；`taskStatus` 1 优先排序）；
    `PM_RewardInfo::Read` = `{u32 coin,u32 roleExp,u32 gerExp,u32 gold,
    u32 reputation,u16 itemCount,itemCount×{u16 itemTypeID,u16 itemLevel,
    u8 itemRank,u16 itemNum},u16 gerCount,gerCount×{u16 gerQuality,
    u16 gerLevel,u16 gerTypeID}}`。
  - `breakRank_reward` 请求 `{u16 gerTypeID,u16 startRank}` 回
    `{u8 status[,u16 gerTypeID,u16 startRank,PM_RewardInfo reward]}`（仅
    status=1 读后续；客户端按 `startRank` 将奖励行 `taskStatus` 置 2，并把
    `PM_RewardInfo` 各非零字段拼成 `TK_MessageTitleWithDetail` 弹窗）。
  - `breakRank_dailyRewardPreview` 请求 `{u16 gerTypeID}` 回
    `{u16 selectGerTypeID,u16 count,count×{u32 startRank,u32 endRank,
    PM_RewardInfo reward}}`（`sc_alphaGer_breakRank_dailyRewardPreview`）。
- 入口/可达性：`TK_SceneLoading::initDataOnFrame` 创建 `PM_GodSpBreakUpManager`
  并 `RegisterProto`；主城 CCB 选择器 `PM_LayerHome::onBreakUpRankListClick`
  发 `cs_alphaGer_breakRankTop(0)`，`PM_LayerHome` 注册 `0x48bc`，回包后创建
  `PM_LayerBreakUpRank` 并替换主场景子层；`PM_LayerFormationGerEquip::
  onBreakUpClick` 发 `cs_alphaGer_breakInfo(gerUID)` 并置 `+0x611=1`，收到
  `0x48b8` 即创建 `PM_LayerGodSpBreakUp`；`PM_LayerBreakUpRank` 页签数据来自
  `alphager_breakMenuConfig` 10 行（默认 `gerTypeID=0`），页签/行点击发
  `breakRankTop/breakRank`，奖励页发 `rewardPreview`，每日奖励页发
  `dailyRewardPreview`，`PM_BreakUpRankReward::onGetClick` 发
  `breakRank_reward(gerTypeID,startRank)`。
- 客户端状态机：`PM_LayerGodSpBreakUp::onResetWnd` 用 `breakInfo` 的
  `breakLevel/属性/消耗/技能` 渲染，`findConsumeGerArray` 过滤所选同类型、
  `breakLevel==0`、`getGerStar()>7`、非目标自身、`checkInBothTeam` 为假、
  非经验卡、非家园、`level<601`、`PM_ComposeMgr::isInMirror` 为假并按品质
  等级排序；`onBreakUpClick` 校验 `consumeGerNum` 与背包
  `consumeItemTypeID/Num`，确认回调 `FUN_016b2ae8` 发
  `cs_alphaGer_break(gerUID, selectedArray)`；`PM_LayerBreakUpRank::onResetWnd`
  用 Top/My/Rank 三个数组渲染，奖励/每日奖励面板分别按 `startRank`/区间和
  `taskStatus` 渲染 `PM_RewardInfo`。
- 本地配表：只找到 `xml/alpha_ger_equip/alphager_breakMenuConfig` 10 行
  （gerTypeID 0、38010..38090 → 页签图，3 行表头+尾坏字节）与
  `xml/alphager_breakskill` 1 行（id=1, skillID=1001 神威，仅图标与中文描述
  “攻击突破等级更低的宠物时造成额外伤害，被突破等级较低的宠物攻击时将会
  减免伤害”，3 行表头+尾坏字节）；`xml/email_system` tid 1225/1226 仅有
  主榜/分榜「突破排行榜奖励」`@(0)@` 名次文案；`xml/item/item` 20004..20008
  为奖励弹窗展示的宠物经验/训练师经验/徽章/金币/钻石图标。没有任何机读表
  定义突破等级上限、每级 `extraAttrs` 与 `breakLevel` 增长、消耗道具类型与
  数量、同类型材料数量、技能解锁映射、主榜/分榜排名区间奖励、每日奖励区间
  与 `PM_RewardInfo`、活动/每日/赛季结算时钟、领奖与邮件发奖去重。
- 服务端现状与冻结原因：`generated_handlers.cpp` 5772–5869 全为 generated
  stub（注册 18021–18027），`breakInfo` 写 9 个标量 0（缺真实属性循环与
  消耗/技能）、`break` 回 status=0 伪成功、`breakRankTop/breakRank` 回空表、
  三个 reward 接口回全 0/无奖励；`Catalog`/`Role`/`repository`/`world.cpp`
  无突破等级/额外属性/消耗/排行/领奖状态（schema v85 的 `ger` 无
  `break_level`/突破属性列，`WriteGerAlphaData` 将 `breakLevel`/extra attrs
  硬编码 0）。玩法核心是跨玩家全服排行榜（按精灵类型主榜/分榜）+ 排行与每日
  奖励发放，而突破自身也缺全部数值配表；单玩家无法构造真实排行、奖励档位、
  发奖扣费闭环，故 7 条全部保留 generated stub，无代码/schema 改动（仍 v85），
  `vertical_slice` 575 / `persistence_check` 538 / `stub_report` 401/855
  不变。

---

## 4.37 技巧大师赛（黄金矿工）冻结（M54 A3 切片 34）

- 结论：`PM_GoldenMinerManager` 14 条请求（`0x4b65 cs_goldenminer_time→0x4b66`、
  `0x4b67 cs_goldenminer_info→0x4b68`、
  `0x4b69 cs_goldenminer_exchange→0x4b6a`、
  `0x4b6b cs_goldenminer_startmatch→0x4b6c`、
  `0x4b6f cs_goldenminer_cancelmatch→0x4b70`、
  `0x4b72 cs_goldenminer_gameinfo→0x4b73`、
  `0x4b75 cs_goldenminer_catch→0x4b76`、
  `0x4b78 cs_goldenminer_task→0x4b7a`、
  `0x4b7b cs_goldenminer_commit_task→0x4b7c`、
  `0x4b7d cs_goldenminer_rank→0x4b7f`、
  `0x4b80 cs_goldenminer_reward→0x4b82`、
  `0x4b83 cs_goldenminer_gaming→0x4b85`、
  `0x4b86 cs_goldenMiner_pay_reward→0x4b87`、
  `0x4b88 cs_goldenMiner_quit`（无应答体，客户端按同号注册空
  `sc_goldenMiner_quit`））加 3 条推送（`0x4b6d matchsuccess`、
  `0x4b74 gamescore`、`0x4b77 gameend`）以及充值回调 `0x29ed` 取证完成，
  判定冻结：入口依赖主界面小游戏列表 `0x62ee cs_planeExplore_mini_game_show`
  的 gameType=4 行（`PM_LayerPopMiniGameUnit::onResetWnd/onClickGoFunc`），
  当前 `0x62ee` stub 返回空列表导致入口不显示，且 `sc_time` 全 0 使
  `isShowTime()` 恒假；玩法本体是 120 秒双人匹配实时抓取道具对战 + 每日最高
  积分累加全服排行 + 排名/局后/任务/充值奖励与邮件，依赖跨玩家匹配与对手快照、
  全服排行和发奖状态，且 `xml/technic_match` 仅 3 张只含单局参数/静态 UI/
  充值档位的表，缺活动时钟、匹配与对手生成、每日次数/兑换、成就任务、局后与
  排行奖励档位、充值到账、邮件与发奖去重，单玩家无法闭环；14 条保留 generated
  stub，登记 `M54_CLOSURE_SCOPE.md` §6。
- 响应路由与线序：`PM_GoldenMinerManager::registerMsg` 在
  `TK_SceneLoading::initDataOnFrame` 注册 17 个入站 cmd 并启动即发
  `cs_goldenminer_time`/`cs_goldenminer_gaming`；`onServerMsgRecv @0x13df220`
  按 cmd 分派 17 个 `sc_*`（`PM_LayerGoldenMinerAchievement`/
  `PM_LayerGoldenMinerGame` 也各自注册同 cmd 处理 task/catch/gameinfo）。
  `frame.hpp::ResponseCommandFor` 缺 4 组 +2 非连续映射
  （`0x4b78→0x4b7a`、`0x4b7d→0x4b7f`、`0x4b80→0x4b82`、`0x4b83→0x4b85`）与
  `0x4b88 quit` 的同号应答，3 条推送及 `0x29ed` 未建模；`protocol.yaml`
  3936–4057 仅记 14 条请求的裸字段，漏掉全部嵌套循环、条件负载与
  `PM_RewardInfo`：
  - `time` 回 `{u32 startTime,u32 endTime,u32 showEndTime,u8 gameId}`（写入
    +0x40/+0x44/+0x48/+0x4c；`isShowTime` 判
    `startTime<=serverTime<=showEndTime`，主界面倒计时按
    `endTime`/`showEndTime` 切换活动期与展示期）。
  - `info` 回 `{u32 todayBestScore,u8 rate,u16 count}`；`exchange` 请求
    `{u8 type,u8 count}`（入场券 type=1/碎片 type=2，客户端均传 count=1）回
    `{u8 status[,u16 count]}`（status=1 更新 +0x1e）。
  - `startmatch` 请求空回 `{u8 status}`（1/4 进入匹配，2→文案 80710003，
    3→40000042，5→80810006）；`cancelmatch` 回 `{u8 status}`（1 复首页）；
    `gaming` 回 `{u16 count,count×{u16 cmdType,u8 state}}`，客户端逐行若
    `cmdType==1 && state==1` 立即补发 `cancelmatch`。
  - 推送 `matchsuccess` 回 `{u32 todayBestScore,u8 rate,
    PM_GoldenMinerOther}`，`PM_GoldenMinerOther::Read` = `{u32 todayBestScore,
    u8 rate,string name,u32 head,u8 isMale,u8 title,u16 level,u16 specialId,
    u32 trainerID,u32 equipSkin}`；客户端 `showMatchSuccess` 后 2 秒由
    `FUN_016c84a0` 发 `gameinfo`。
  - `gameinfo` 回 `{u32 gameEndTime,string name,u16 rowCount,
    rowCount×{u8 line,u16 boxCount,boxCount×{u32 boxId,u16 boxTypeId}},
    u32 otherEndScore}`（`boxType` 由 `boxTypeId` 匹配 `itemId1..6` 派生 1..6，
    `line` 写入 `boxLine-1`，末尾 `otherEndScore` 非 0 时客户端标记 Android
    机器人并作为模拟对手均分；空表也会创建 `PM_LayerGoldenMinerGame`）。
  - `catch` 请求 `{u8 line,u32 boxId}`（客户端写 `boxLine+1`）回
    `{u8,u8,u32 boxId,u16 effectType,u16 addScore,u32 buffValue}`；客户端
    Game 层 `sc_goldenminer_catch` 按 `effectType` 累分/计数/施加
    `speed_up/down`、`flow_up/down` 或特殊 buff，`protocol.yaml` 未记效果语义。
  - 推送 `gamescore` 为 `{u32 otherScore}`（仅非 Android 对手时写入
    `PM_GoldenMinerOther::showScore`）；`task` 回 `{u16 count,count×{u16 taskId,
    u8 taskType,u16 taskArg,u32 curValue,u32 maxValue,u8 state,
    PM_RewardInfo reward}}`；`commit_task` 请求 `{u16 taskId}` 回
    `{u8 status[,u16,PM_RewardInfo]}`（status=1 才读奖励）。
  - `rank` 回 `{u16 count,count×rankRow[,rankRow self]}`（count=0 时仍读 1 行
    自己），`rankRow={u16 rank,string playerName,u32 serverId,u32 head,
    u8 isMale,u8 title,u16 level,u32 value}`；`reward` 回
    `{u16 count,count×{u16 start,u16 end,PM_RewardInfo}}`；`pay_reward` 回
    `{u16 count,count×{u16 price×10,u16 skip,PM_RewardInfo}}`
    （`PM_GoldenMinerRecharge::Read` 把首 u16 除 10 后作为价格）。
  - 推送 `gameend` 为 `{u8 result,u32 gameScore,PM_RewardInfo reward}`
    （result 0/1/2 分别负/胜/平），客户端弹
    `PM_LayerGoldenMinerGameEndReward` 并在确认（`param_2==0x20`）时发
    `cs_goldenminer_info`、清空对手并关闭；`quit 0x4b88` 无应答体，Game 关闭
    确认的 `FUN_016bf80c` 发 `cs_goldenMiner_quit`+`cs_goldenminer_info` 后
    清对手、关闭并投 `GoldenMinerRestart` 事件。
  - 充值推送 `0x29ed` 由 `TK_ShopManager::cs_shop_set_pay_type`（`0x29ec`，
    参数 `0x69`、`recharge`）触发，负载 `{u32 status,u32 param}`；
    `PM_LayerGoldenMinerRecharge::onServerMsgRecv` 在 status=1 时用选中行
    `technic_match_recharge` 的 `recharge/payid` 调 `TK_SDKManager::setSpPay`，
    无服务端到账/发奖路径。
  - `PM_RewardInfo::Read` = `{u32 coin,u32 roleExp,u32 gerExp,u32 gold,
    u32 reputation,u16 itemCount,itemCount×{u16 itemTypeID,u16 itemLevel,
    u8 itemRank,u16 itemNum},u16 gerCount,gerCount×{u16 gerQuality,
    u16 gerLevel,u16 gerTypeID}}`。
- 入口可达性：`TK_SceneLoading::initDataOnFrame` 创建
  `PM_GoldenMinerManager`（加载 `xml/technic_match/technic_match.xb` 0xb0 /
  `technic_match_game.xb` 0xb1 / `technic_match_recharge.xb` 0xb2）、
  `registerMsg` 并发送 `cs_time/cs_gaming`；主界面小游戏
  `PM_LayerPopMiniGameUnit` 读取 `PM_CrossFogManager` 的 `0x62ee` 列表，
  gameId=4 时创建 `PM_LayerGoldenMinerEntrance`，点击
  `PM_FunctionManager::taskFunctionJump(0x37a)` 校验 `isShowTime()` 与
  `level>=100 || vip>=3`（否则提示 40000042/80710005）后发
  `cs_goldenminer_info`+`cs_goldenMiner_pay_reward`，`0x4b68` 到达时
  `PM_LayerGoldenMinerEntrance::onServerMsgRecv` 创建
  `PM_LayerGoldenMinerMain`；当前 `0x62ee` stub 返回 count=0、`time` 全 0，
  入口不可见且直跳被 `isShowTime` 拦截。
- 客户端状态机：`PM_LayerGoldenMinerMain` 用 `info` 的今日最高分/倍率/次数与
  `time` 的活动/展示时钟渲染；`onMatchClicked`→`startmatch` 切匹配态，
  `onCancelClicked`/`onCloseClick`→`cancelmatch`；匹配成功推送后 2 秒拉
  `gameinfo`，创建 `PM_LayerGoldenMinerGame`，用 `gameEndTime` 倒计时、按
  `line`/`boxCount`/`boxId`/`boxTypeId` 布置箱子数组、按 `other` 渲染对手；
  每帧在 state=1 时跑 `updateRobot`（仅整块 Android 对手按
  `robot_time_min/max` 与 `point/probability` 配模拟分数）、`updateItems`
  （箱子横移/碰撞，抓取时发 `cs_goldenminer_catch`）、`updateEffect`
  （buff 过期、结束切 state=2 并刷对手分）；`PM_LayerGoldenMinerReward`
  分排行/奖励两页读 `rank`/`reward`，奖励行按 `start-end` 区间显示
  `PM_RewardInfo`；`PM_LayerGoldenMinerAchievement` 用 task 行渲染 4 类任务
  （type 1 用 `itemId5/itemId6` 配置匹配 taskArg、type 2 的 taskArg
  0x65..0x69 映射文案、type 3/4 特殊文案）并在 state=1 时可提交；
  `PM_LayerGoldenMinerExchange` 读背包 21659/21660 数量与
  `exchange`/`exchange_chip` 配值发 exchange；`PM_LayerGoldenMinerRecharge`
  用 `technic_match_recharge` 7 行渲染档位并监听 `0x29ed`。
- 本地配表：`xml/technic_match/technic_match` 1 行 34 列（`time=120`、
  `player_speed=350`、`item_speed1..4=50/60/70/80`、`angle=30`、`speed=40`、
  `min=96`、`max=300`、`double=10`、`speed_up/down=5000` 与时间 20、
  `flow_up/down=3000` 与时间 20、`boom=192`、`garbage_point=1`、
  `robot_time_min/max=2/5`、`point="0,1,10,15,20,25,30,50"`、
  `probability="500,1500,2000,3000,1800,600,400,200"`、`exchange=1`、
  `exchange_chip=40`、`itemId1..6=1001,1002,1003,1021,1011,1031`），仅单局
  物理/概率与兑换消耗参数；`technic_match_game` 4 行（id 41..44，仅 main/
  scene/itemId1..6/rod 的 ccbi 路径）；`technic_match_recharge` 7 行（id 1..7，
  `payid=21110..21116`、`recharge=6/30/50/100/200/500/1000`、赠送钻石
  60/300/500/1000/2000/5000/10000、赠送入场券 2/10/18/40/98/258/588 与档位图）。
  `xml/function_rule` type 890 只有中文规则（120 秒对局、积分定胜负、胜/平计
  每日最高分、每天仅记 1 次最高分并累加进全服排行、每日 1 次免费、
  21659/21660 兑换次数、每局固定发放入场券碎片、活动结束清次数保留券/碎片、
  3 积分道具/特殊道具/残渣/炸弹与 5 种 20 秒 buff、参与次数里程碑特殊奖励、
  结束后 1 天展示期）；`xml/functions` 无 890 入口行；`xml/item/item`
  21659 入场券 / 21660 入场券碎片（均 Type=19），`item/itemsource` 只有通用
  Type=305；`xml/email_system` tid 1244/1245/1266 仅排行结算/对局结算/充值
  奖励文案。全库无成就任务表、局后结算奖励表、排行档位奖励表、充值奖励表和
  活动时钟/次数/匹配/邮件发奖状态。
- 服务端现状与冻结原因：`generated_handlers.cpp` 5870–6022 共 14 条全为
  generated stub（注册 18028–18041）：`time` 回 `{0,0,0,0}`、`info` 回全 0、
  `exchange` 回 status=0、`startmatch` 回 status=0、`cancelmatch` 回 status=0、
  `gaming` 回 `{0,0,0}`、`gameinfo` 回 0/空串/0 行、`catch` 回 6 个 0、
  `task/rank/reward/pay_reward` 回空列表、`commit_task` 回 status=0、
  `quit` 无体；无任何 0x4b6d/0x4b74/0x4b77 推送与 `0x29ed` 支付回调；
  `frame.hpp`/`world.cpp`/`catalog.*`/`main.cpp`/`vertical_slice.py`/
  `persistence_check.py` 未接入，Catalog/Role/repository 无技巧大师赛状态。
  玩法核心是跨玩家匹配 + 实时对局 + 每日最高分累加全服排行 + 排行/局后/
  任务/充值奖励，缺全部奖励与状态配表且单玩家无法构造真实对手/排行/发奖，
  故 14 条全部保留 generated stub，无代码/schema 改动（仍 v85），
  `vertical_slice` 575 / `persistence_check` 538 / `stub_report` 401/855
  不变。

---

## 4.38 修行之地冻结（M54 A3 切片 35）

- 结论：`PM_PracticelandManager` 8 条请求（`0x56b9 cs_practiceland_info→0x56ba`、
  `0x56bd cs_practiceland_buy→0x56be`、
  `0x56bf cs_practiceland_challenge_level→0x56c0`、
  `0x56c2 cs_practiceland_mapinfo→0x56c3`、
  `0x56c4 cs_practiceland_step_buy→0x56c5`、
  `0x56c6 cs_practiceland_move→0x56c7`、
  `0x56c8 cs_practiceland_fight→0x56c9`、
  `0x56ca cs_practiceland_exit→0x56cb`）加推送
  `0x56bc sc_role_update_practice_score` 取证完成，判定冻结：入口
  `xml/functions` type 829（0x33d，55 级、VIP1）可达，但玩法核心是单角色
  4×4 棋盘事件修行 + 积分商店，客户端完全依赖服务端下发 map/slot/reward 与
  战斗结构；配表只有 `xml/practiceland` 15 行关卡名/战力与
  `xml/practiceland_event` 9 行事件名/图标，没有任何棋盘点位/连线、事件效果、
  积分/奖励、怪物阵容、次数/步数/重置状态可机读数值；服务端 8 条全为
  generated stub 且 `challenge_level` 恒回 status=0，无法从主界面进入地图，
  单玩家无法按真实数值闭环；8 条保留 generated stub 并登记
  `M54_CLOSURE_SCOPE.md` §6。
- 响应路由与线序：`PM_PracticelandManager::RegisterProto` 注册 9 个入站 cmd
  （`0x56ba/0x56bc/0x56be/0x56c0/0x56c3/0x56c5/0x56c7/0x56c9/0x56cb`），
  `onServerMsgRecv` 按 cmd 分派；`PM_PracticelandInterface` 另在入口点击 /
  `0x56ba` 后临时注册 `0x56ba/0x56c3`。8 组请求/应答全部是 request+1，
  `frame.hpp::ResponseCommandFor` 无需新增非连续映射；`protocol.yaml`
  6746–6814 只记顶层裸字段，漏掉 mapinfo/move 的嵌套循环、`PM_RewardView`、
  `PM_RewardInfo`、条件尾随 `sc_fight_request` 与 `0x56bc` 推送：
  - `info 0x56ba` 回 `{u32 gameState,u32 fightTimes,u32 alreadyBuyTimes,
    u32 canBuyTimes,u32 currentLevel,u32 challengeState}`（严格按
    `sc_practiceland_info` 读取顺序 +0x18/+0x1c/+0x24/+0x20/+0x28/+0x2c）。
  - `buy 0x56be` 请求 `u32 param`，回 `{u32 status[,u32 fightTimes,
    u32 alreadyBuyTimes,u32 canBuyTimes]}`（status==1 才读 3 个计数；客户端买
    次数弹窗 `PM_LayerBuyChance` 用配表 id=5）。
  - `challenge_level 0x56c0` 请求 `u32 level`，回 `{u32 status[,u32 fightTimes]}`；
    status==1 时写入新 `fightTimes` 并把 `challengeState` 设为刚请求的 level
    （cs 先存 manager+0x38），status==2 弹文案 21000152；
    `PM_LayerPracticelandMain::onServerMsgRecv` 收到 `0x56c0` status=1 后发
    `mapinfo 0x56c2`。
  - `mapinfo 0x56c3` 回 `PM_PracticelandMap::Read` = `{u32 score,u32 scoreMulti,
    u32 currentSlot,u32 step,u32 alreadyBuyStep,u32 canBuyStep,
    u16 rewardCount,rewardCount×PM_RewardView,u16 slotCount,
    slotCount×PM_PracticelandSlot}`。
  - `PM_RewardView::readRewardTemplateValue` = `{u8 kind,u32 value}`：kind 1..5
    分别内置固定币种 20007 金币 / 20008 钻石 / 20006 徽章 / 20005 训练师经验 /
    20004 宠物经验，`value` 为数量；kind 6 道具、kind 7 精灵，
    `value=(typeID<<16)|count`。
  - `PM_PracticelandSlot::Read` = `{u32 id,u32 state,u32 eventType,
    u16 monsterCount,monsterCount×u32 monsterTypeID,u16 rewardCount,
    rewardCount×PM_RewardView}`；state 0/1/2 分别为雾格/可交互事件/已清理，
    eventType 0..8 对应 `practiceland_event`。
  - `step_buy 0x56c5` 请求 `u32 param`，回 `{u32 status[,u32 step,
    u32 alreadyBuyStep,u32 canBuyStep]}`（status==1 才读 3 个计数；客户端弹窗
    用配表 id=6）。
  - `move 0x56c7` 请求 `{u32 slotId,u32 flag}`（事件确认 `makerSureMove` 传
    flag，地图直选传 0），回 `{u32 result,u32 currentSlot,u32 step,u32 score,
    u16 slotCount,slotCount×PM_PracticelandSlot,u16 fightFlag
    [,sc_fight_request]}`；`sc_practiceland_move` 只接受 result 1 或 6，
    result==1 且带战斗时把 `showFightReward=1`；`fightFlag==1` 时读
    `TK_NetStructFight::sc_fight_request` 并将战斗场景类型 `+0x1c` 置 0x1b
    （复用 M46 战斗结构）；result 1/6 之外整帧忽略。
  - `fight 0x56c9` 请求空，回 `{u32 status,u32 field,u16 rewardFlag
    [,PM_RewardInfo],u16 fightFlag[,sc_fight_request]}`；status==1 才读后续
    （`field` 被读入但未使用），rewardFlag==1 读 `PM_RewardInfo::create`，
    fightFlag==1 读 `sc_fight_request` 并 push `TK_SceneGame`（战斗类型
    0x1b）；`cs_practiceland_fight` 静态 callers=0（全 readable 仅定义，无 UI
    调用点）。
  - `exit 0x56cb` 请求空、无应答体；`sc_practiceland_exit` 只把 manager
    `challengeState(+0x2c)` 清 0；`PM_LayerPracticelandMap::onServerMsgRecv`
    收到 `0x56cb` 创建 `PM_LayerPracticelandExit`。结算界面完全由客户端读 map
    状态计算：`score/scoreMulti/step` 显示，旧积分=
    `role.practiceland_score - scoreMulti*score - step*10`、本次所得=
    `scoreMulti*score + step*10`，`rewardView` 逐项显示；因此服务端必须在
    `0x56cb` 前先推新 `practiceland_score`（`0x56bc` 或现有 `0x27c0`）并刷新
    mapinfo，协议本身没有结算字段。
  - 推送 `0x56bc` = `{u32 practiceScore}`，`sc_role_update_practice_score` 写
    `TK_RoleData::setPracticelandScore(+0xa4)`；现有 wallet push `0x27c0` 也写
    同一字段（服务端 `kScRoleUpdatePracticeland=0x27c0`）。
- 入口/可达性：`xml/functions:129` type=829「修行之地」level=55 vip=1
  activateccbi=`gui_guide_trainplace`；`xml/courtmoudle:24` type=829
  sprite=`obj_entrance_trainplace.ccbi` unlocklv=55；`xml/function_rule:120`
  type=829 10 条中文规则；`PM_FunctionManager::init` 注册
  `PM_PracticelandInterface` 于 0x33d，`allowShow()=1`、
  `createEntryDialog()=0`，`onEntryClicked` 注册 `0x56ba` 并立即发
  `cs_practiceland_info`；`TK_SceneLoading::initDataOnFrame` 在启动时创建
  manager/RegisterProto 并预发 `cs_practiceland_info`。
  `PM_PracticelandInterface::createFunctionDialog` 按 `challengeState` 分流：
  0→`PM_LayerPracticelandMain`，非 0→`PM_LayerPracticelandMap`；
  `onServerMsgRecv` 收 `0x56ba` 后若 `challengeState!=0` 则注册 `0x56c3` 并补发
  `cs_practiceland_mapinfo`，否则 `replaceMainSceneSubLayer`。当前 `info` stub
  全 0 → `challengeState=0`、`fightTimes=0`、`currentLevel=0`，主界面不生成
  可用关卡（`getMaxLevel()` 读 manager+0x4c，不在 info 6 个字段里），
  `challenge_level` stub 恒 status=0 不回写 `fightTimes`，故连地图入口都无法从
  真实 UI 进入；即便直发也为空状态。
- 客户端状态机：主界面 `PM_LayerPracticelandMain::onResetWnd` 用
  `getCurrentLevel/getMaxLevel` + `practiceland` 战力显示 current-4..current+1
  范围（下一关战力不高于队伍战力时扩到 current+2）的关卡单元；
  `PM_NodePracticelandLevelUnit::onButtonClick1` 对 level>current+1 弹
  21000145、对 `fightTimes==0` 走 `this+0x300` 回调、对
  level==current+1 直接发 `challenge_level(level)`、对更低关弹 21000138 确认后
  由 `onConfirmChallenge` 发；`PM_LayerPracticelandMain::onButtonClick3` 打开
  `PM_LayerBuyChance(id=5)`，确认发 `cs_practiceland_buy`；`onButtonClick1`
  打开 `PM_LayerPracticelandShop`，`onButtonClick2` 打开
  `PM_LayerFunctionRule(0x33d)`。地图 `PM_LayerPracticelandMap::init` 遍历
  `getNode(1)` 的格子子节点按槽位 id 建 `PM_NodePracticelandSlot`，遍历
  `getNode(2)` 的连线节点把 `tag/100` 与 `tag%100` 作为两端构建相邻图
  `std::map<int,vector<int>>`（布局/连线来自客户端 CCBI，不在服务端配表）；
  `onSelectSlot` 只允许当前格相邻且 state/step 合法目标，`moveToSlot` 做 BFS
  路径动画并逐格消费步数，`onMoveEnd` 对 state==1 弹
  `PM_NodePracticelandEvent`、对 state==2 自动发 `cs_practiceland_move(...,0)`；
  事件节点按 eventType 显示 `practiceland_event` 名称/图标/怪物图标和战力，
  确认按钮 `makerSureMove` 发 `cs_practiceland_move(slotId,flag)`；`tick` 每 5 秒
  刷新当前格提示 `2111000x`。地图 `onButtonClick3` 打开
  `PM_LayerBuyChance(id=6)` 发 `cs_practiceland_step_buy`，`onButtonClick1`
  打开 61000 商店，`onButtonClick2` 打开规则，`onButtonClick4` 切换 rewardView
  页签，`onButtonClick5` 二次确认后 `cs_practiceland_exit`。结算
  `PM_LayerPracticelandExit::init` 用 `gui_train_over.ccbi`，当前格 eventType==2
  （BOSS）播 "win" 否则 "lose"；`onResetWnd` 按上述公式显示分数和
  `rewardView`；关闭按钮回到 0x33d 界面。`PM_LayerPracticelandShop` 用
  `gui_shop_trainplace.ccbi` 和通用商城控件加载 `shop 61000`，监听 `0x29ea` /
  `0x56bc`（刷新修行积分 Label）/ `0x29d1`。
- 本地配表：`xml/practiceland`（3 行表头 TSV，15 行 id 1..15 `name/power`，
  power 依次 50000,300000,1000000,5000000,10000000,100000000,1000000000,
  10000000000,30000000000,100000000000,300000000000,1000000000000,
  3000000000000,6000000000000,10000000000000）；`xml/practiceland_event`
  （9 行 id 0..8：禁地守卫/战斗/BOSS/宝箱/小宝箱/生命药水/修行积分/积分加倍/
  随机奖励，仅 name/icon）；`xml/allbuy` id=5 costType=20008
  costArray=`500,1000`（次数）、id=6 costType=20008
  costArray=`100,100,200,200,400,400,400,400,800,800,800,800,800,800,800,
  800,1600,1600,1600,1600,1600,1600,1600,1600,1600,1600`（步数，26 档）；
  costType 20008 = `item/item` 20008 钻石；`xml/shop/shop` ShopId=61000
  修行商店列出 60001,60070,60002,60003,60004,60005,60006,60071,60072；
  `xml/shop/goods` 这 9 行全部 MoneyType=14（修行积分）、GoodsType=0，
  Price/BuyNum 依次 200/5、200/20、500/3、650/3、100/20、2000/2、3000/2、
  13000/3、15000/3（金币*1M、洗炼石、5星精灵蛋、5星装备箱、传奇材料盒、
  4星速度装备礼盒、特性礼盒、高级特性礼盒、集成芯片）；
  `xml/description/currency` Type=14=修行积分（icon `pic_trainscore.png`）；
  `xml/item/item` 20132 Type=19 修行积分 Stack=999999（Desc 可兑换奖励），
  `item/itemsource` 20132；`decompose_book` 158 处 20132 奖励（69 处
  `rewardtype=1 itemtid=20132 num=800`、89 处 `rewardtype=1 itemtid=20132
  num=15000`）只是既有产出/兑换展示；`xml/dictionary/pokemen_des`
  有「完成1次修行之地」文本。没有事件效果/宝箱随机池与数量、积分增减/加倍
  倍率、步数/次数奖励、棋盘网格/相邻边/初始槽位状态、守卫/BOSS 战斗阵容、
  每日重置与购买上限等表。
- 服务端现状与冻结原因：`generated_handlers.cpp` 9724–9831 共 8 条全为
  generated stub（注册 18318–18325）：`buy/step_buy` 回 4 个 0（status=0）、
  `challenge_level` 回 2 个 0、`exit` 无体、`fight` 回 `2×u32+2×u16` 全 0、
  `info` 回 6 个 0、`mapinfo` 回 `6×u32+2×u16` 全 0（空 reward/slot）、
  `move` 回 `4×u32+2×u16` 全 0（result=0 客户端不认，且空 slot/无战斗）；无
  `0x56bc` 推送、无 map/slot 状态、无 `sc_fight_request`。Role 仅有
  `practiceland_point`（schema 已含，field 58，push `0x27c0`），`OnShopBuy` 对
  `kCurrencyPracticeland(14)` 已支持扣费/回推钱包，`catalog` 可读 61000 商城
  配置，但整个玩法状态机、棋盘生成、事件结算、战斗接入和次数/步数购买全部
  缺失；核心数值/棋盘/战斗配表缺失且 `challenge_level` stub 阻断进图，单玩家
  无法用真实数据闭环，故 8 条全部保留 generated stub，无代码/schema 改动
  （仍 v85），`vertical_slice` 575 / `persistence_check` 538 / `stub_report`
  401/855 不变。

## 4.39 宝可梦消消乐冻结（M54 A3 切片 36）

- 结论：`PM_PuzzleManager` 11 条请求（`0x59d9 cs_puzzle_info→0x59de`、
  `0x59df cs_puzzle_fight_dungeon→0x59e0`、
  `0x59e1 cs_puzzle_enter_dungeon→0x59e2`、
  `0x59e3 cs_puzzle_buy_count→0x59e4`、
  `0x59e5 cs_puzzle_buy_step→0x59e6`、
  `0x59e7 cs_puzzle_cube_move→0x59e8`、
  `0x59e9 cs_puzzle_cube_fight→0x59ea`、
  `0x59eb cs_puzzle_check→0x59ec sc_puzzle_update`、
  `0x59ed cs_puzzle_rank→0x59ef`、
  `0x59f0 cs_puzzle_stop_game→0x59f1`、
  `0x59f4 cs_puzzle_cube_reward→0x59f5`）取证完成，判定冻结：入口
  `xml/functions:133` type 844（0x34c，65 级、VIP1）激活
  `ccbfiles/gui_guide_elimination`，`xml/courtmoudle:26` 主城入口
  `obj_entrance_elimination.ccbi` unlocklv=65，`xml/function_rule:226` 为
  14 条中文规则。`TK_SceneLoading::initDataOnFrame` 启动即建 manager 并发
  `cs_puzzle_info`；`PM_FunctionManager::taskFunctionJump` 的 0x34c 分支与
  `PM_LayerProvingMain::onFunctionClick` 置 `autoJump(+0x3cd)=1` 后发
  `cs_puzzle_info`，收到 `sc_puzzle_info` 时 `showFunction` 才按
  `state`（1=地图、2=关卡内）创建 `PM_LayerPuzzleMap` /
  `PM_LayerPuzzleDungeon`。玩法是服务端权威的 7 列三消棋盘（移动/点击战斗/
  自动下落/合成/特殊消除/积分与奖励结算）+ 20 关守卫战解锁 + 每关排行；
  本地配表只有 `xml/elimination/chapter` 与 `xml/elimination/block` 两张
  展示表，没有任何棋盘生成/方块权重/消除积分/奖励/守卫阵容/次数与钻石价格/
  排行奖励数值，服务端 11 条全为 generated stub 且 `info` 回 state=0 使入口
  不创建任何界面，单玩家无法用真实数值闭环；11 条保留 generated stub 并登记
  `M54_CLOSURE_SCOPE.md` §6。
- 响应路由与线序：`PM_PuzzleManager` 构造时注册 11 个应答 cmd
  （`0x59de/0x59e0/0x59e2/0x59e4/0x59e6/0x59e8/0x59ea/0x59ec/0x59ef/
  0x59f1/0x59f5`），`onServerMsgRecv` 统一先跳 3 字节再按 u16 cmd 分派；
  `0x59d9→0x59de`（+5）与 `0x59ed→0x59ef`（+2）两组非连续应答未在
  `frame.hpp::ResponseCommandFor` 登记，默认 +1 会回错 cmd；其余 9 组为
  request+1。`protocol.yaml` 6863–6958 只记录平面字段且漏掉所有嵌套循环、
  `readDungeon`、`sc_puzzle_update`、`PM_RewardInfo` 与条件尾随
  `sc_fight_request`，`cs_puzzle_check` 与 `cs_puzzle_cube_reward` 的
  response_fields 为空，`cs_puzzle_fight_dungeon` 也为空：
  - `info 0x59de`：`{u8 state,u16 dungeonCount,dungeonCount×{u16 chapterId,
    u32 field1,u32 field2,u8 rankIcon},u8 freeCount,u16 buyCountCost,
    u8 canBuyCount,readDungeon}`；`readDungeon` =
    `{u16 chapterId,u32 score,u8 energy,u16 energyBuyCost,u8 canBuyEnergy,
    u16 blockCount,blockCount×{u8 x,u8 y,u16 blockId},u16 scoreCount,
    scoreCount×{u16 blockId,u16 count}}`（写入 manager +0x56/+0x58/+0x5c/
    +0x5e/+0x60；方块行写入 7 列 `PM_PuzzleBlock*` 网格，score 行写入
    `PM_PuzzleScore` 计数表；客户端章节卡显示 dungeon 行的两个 u32 与
    rankIcon）。
  - `fight_dungeon 0x59e0`：请求 `u16 chapterId`，回 `{u8 status[, }
    sc_fight_request [,胜利时 1×{u16 chapterId,u32 field1,u32 field2,
    u8 rankIcon}]]`；status≠0 弹错误文案（1/2/其他分支），status=0 读
    `TK_NetStructFight::sc_fight_request` 并把战斗场景类型 `+0x1c` 置 0x1a，
    战斗结果 `+0x19 != 0` 时再读一条关卡进度、加入 manager 关卡数组与
    chapterId 列表、更新 +0x56 并刷新地图。
  - `enter_dungeon 0x59e2`：请求 `u16 chapterId`，回 `{u8 status
    [,readDungeon]}`；status=0 时 manager 置 `state(+0x18)=2` 并读
    `readDungeon`，地图层 `showFunction` 切到关卡层；非 0 弹文案（1/2/其他）。
  - `buy_count 0x59e4`：请求空，回 `{u8 status[,u8 freeCount,
    u16 buyCountCost,u8 canBuyCount]}`；status=0 更新 manager +0x50/+0x52/
    +0x54，status=1 弹文案，status=2 调 `showCharge`（钻石不足跳充值）。
  - `buy_step 0x59e6`：请求空，回 `{u8 status[,u8 energy,
    u16 energyBuyCost,u8 canBuyEnergy]}`；status=0 更新 +0x5c/+0x5e/+0x60，
    关卡层收到 0x59e6 时 status 0 弹提示并刷新信息、status 2 调
    `showCharge`、其余弹文案。
  - `cube_move 0x59e8`：请求 4×signed char（x1,y1,x2,y2，按 UINT8 写线），
    回 `{u8 status[,u8 x1,u8 y1,u8 x2,u8 y2]}`；status=0 调
    `swapBlocks` 交换两格（客户端随后自动发 `cs_puzzle_check`），非 0 弹文案。
  - `cube_fight 0x59ea`：请求 2×signed char（x,y），回 `{u8 status
    [,u8,u8,sc_fight_request]}`；status=0 跳过 2 个 u8 后读
    `sc_fight_request` 推战斗场景（类型 0x1a），战斗结果 `+0x19 != 0` 时置
    `+0x22a=1`、pending+2、能量 -1；非 0 弹文案。
  - `check 0x59ec sc_puzzle_update`：请求空，回
    `{u16 delCount,delCount×{u8 x,u8 y,u16 blockId},u16 mergeCount,
    mergeCount×{u8 x,u8 y,u16 blockId},u16 addCount,addCount×{u8 x,u8 y,
    u16 blockId},u16 specialCount,specialCount×{u8 specialType,u8 x,u8 y,
    u16 blockId},u32 score,PM_RewardInfo}`；客户端依次应用 DEL/MERGE/ADD/
    SPECIAL 动画与网格更新，`score` 写 +0x58，尾部 `PM_RewardInfo` 只解析不用
    （`create` 返回值被丢弃）；关卡层收到 0x59ec 递减 pending 并在归零时
    `specialBlocks`。`PM_PuzzleBlock` 槽位为 `{x,y,blockId,specialType,
    offsetY,node*}`。
  - `rank 0x59ef`：请求 `u16 chapterId`，回 `{u16（客户端丢弃）,u16 count,
    count×{u16 rank,u32 field1,string playerName,u32 headOrIcon,u8 sex,
    u32 score,u32 serverId,u8 vip,u8 vipFlag,u16 level}}`（客户端按
    `PM_PuzzleRank` 对象读取后显示 rank/name/icon/sex/vip/level/serverId/
    score；排行层 5 个页签）。
  - `stop_game 0x59f1`：请求空，回 `{u8 status[,u16 scoreCount,
    scoreCount×{u16 blockId,u16 count},u32 score,PM_RewardInfo reward1,
    PM_RewardInfo reward2,u8 newRecordFlag]}`；status=0 才读后续，客户端把
    score 写 +0x58、两份奖励转 reward 数组 +0xa0/+0xa8、`newRecordFlag`
    1 显示 `obj_elimination_newrecord_all`、2 显示
    `obj_elimination_newrecord_self`，然后弹 `gui_elimination_over` 与
    `gui_elimination_reward`；status≠0 弹文案。
  - `cube_reward 0x59f5`：请求空，回单个 `PM_RewardInfo`；客户端转成
    reward 数组并弹 `gui_elimination_view_reward`。
  - `PM_RewardInfo` 复用既有线序：`{u32 coin,u32 roleExp,u32 gerExp,
    u32 gold,u32 reputation,u16 itemCount,itemCount×{u16 itemTypeID,
    u16 itemLevel,u8 itemRank,u16 itemNum},u16 gerCount,gerCount×{u16
    gerQuality,u16 gerLevel,u16 gerTypeID}}`。
- 客户端状态机：`PM_PuzzleManager::initConfig` 只加载
  `xml/elimination/chapter.xb`（table 0x29）与 `block.xb`（0x2a）；
  `getDungeonState` 按 `chapter_openLevel` 与角色等级计算关卡显示态
  （负值=等级不足并显示 `-state` 级要求，0=需击败守卫，正值=已通关可进图）。
  `PM_LayerPuzzleMap`（`gui_main_elimination.ccbi`）用滚动表格列出全部
  chapterId、显示当前 `freeCount(+0x50)`，`onResetWnd` 用
  `getDungeonState` 算滚动位置；`PM_NodePuzzleDungeonUnit::onEnterClick`
  对负值弹等级文案、对 0 发 `cs_puzzle_fight_dungeon(chapterId)`、对正值
  在 `freeCount !=0` 时发 `cs_puzzle_enter_dungeon(chapterId)`，否则若
  `canBuyCount(+0x54)!=0` 弹 `gui_elimination_buychance` 并确认
  `cs_puzzle_buy_count`，否则弹文案；`onBuyClick` 同一购买弹窗（显示
  +0x52 价格与 +0x54 可买次数）确认 `buy_count`；`onRuleClick` 打开
  `PM_LayerFunctionRule(0x34c)`；`onCloseClick` 回 0x2d3。
  `PM_LayerPuzzleDungeon`（`gui_chapter_elimination.ccbi`）把棋盘按容器尺寸
  7 等分，维护 pending 计数 +0x550 与网格；`mergeBlocks/addBlocks/dropBlocks`
  按 `sc_puzzle_update` 的 DEL/MERGE/ADD/SPECIAL 数组播放删除、合并、下落、
  特殊方块动画；`init` 结束后 `check()`：若 `getCanDeleteCount(true)>0` 或
  初始标记 +0x229 则 pending++ 发 `cs_puzzle_check`，否则若能量为 0 走
  `showBuy`。`PM_NodePuzzleBlock::moveDone` 校验相邻交换且先本地换位检查能否
  形成 3 连（`getCanDeleteCount(false)`），不能则回弹并弹提示，能则发
  `cs_puzzle_cube_move(x1,y1,x2,y2)` 后立刻发 `cs_puzzle_check`；能量为 0 时
  回退并 `showBuy`。`onBattleClick` 只允许 blockId>=100（非宝箱）且能量>0，
  pending++ 后发 `cs_puzzle_cube_fight(x,y)`；`onEnter` 在战斗返回且
  +0x22a 置位时清标记、pending-- 并 `specialBlocks`。`showInfo` 显示
  `chapter.zone_name`、关卡号、score(+0x58)、能量(+0x5c)；`showBuy` 在
  `canBuyEnergy(+0x60)!=0` 时弹 `gui_elimination_buyenergy`（确认
  `cs_puzzle_buy_step`，结束按钮 `confirmEnd` 发 `cs_puzzle_stop_game`），
  否则直接 `confirmEnd`。`onRankClick` 发 `cs_puzzle_rank(chapterId)` 打开
  `gui_elimination_chapter_rank`；`onRewardClick` 发 `cs_puzzle_cube_reward`
  打开 `gui_elimination_view_reward`；`sc_puzzle_stop_game` 后
  `openStopBox` 播放开箱动画再 `showGameReward` 打开
  `gui_elimination_reward`，`jump` 置 `autoJump=1` 并发 `cs_puzzle_info`
  跳过地图；`sc_puzzle_info` 的 `state=1/2` 分别重建地图或关卡层。
  `PM_PuzzleManager::calcScore` 按 `PM_PuzzleScore` 累计值汇总，
  `sc_puzzle_stop_game` 用该表填 6 档分数（0/100/200/300/400/500 分组）。
- 本地配表：`xml/elimination/chapter`（3 行表头 TSV，20 行 chapter_id 1..20，
  列 `chapter_id zone_name chapter_name chapter_openLevel chapter_img
  chapter_imgLocked chapter_guardImg chapter_guardImgLocked`；openLevel
  65,75,...,255；仅地区/关卡名、banner 图与 `car_ger/car_ger_*.png` 守卫
  形象路径）；`xml/elimination/block`（3 行表头 TSV，14 行：
  `block_id=1` 宝箱，`101..108` 八种 1 级方块，`201/301/401/501/601` 为
  2..6 级通用方块；列 `block_id block_name block_img block_bottom
  block_sound block_effect`，仅图片/底框/音效编号/特效编号，没有分值、
  奖励、权重或章节可用方块限制）。`xml/function_rule:226` 的 844 规则给出
  每日 1 次免费+钻石购买次数、20 关先击败守卫、守卫战无消耗无收益、
  顺序解锁、默认 30 能量每移动 -1、能量耗尽可钻石买 1 次、3+同类型横竖
  消除合成更高级、点击消除单个方块、越靠后关卡方块类型越少、消除得分
  高级更高、清盘与积分换奖励入背包、非最低级 5+ 触发大型特殊消除、宝箱
  落底自动消除且不可战斗。全库没有棋盘生成/初始盘面/方块掉率/积分公式/
  每级与每关奖励/守卫队伍/免费与购买次数和价格/能量购买档位/排行与重置
  数值表；`item/item` 20107..20130 是精灵喂食方块（Type 19），43024
  「消除达人」只是道具文案，与本玩法奖励无关。
- 服务端现状与冻结原因：`generated_handlers.cpp` 9914–10054 共 11 条全为
  generated stub（dispatcher 注册 18331–18341）：
  `buy_count/buy_step` 写 `{u8 0,u8 0,u16 0,u8 0}`（status=0 但无状态）；
  `check` 无体（客户端收不到 0x59ec）；`cube_fight` 只写 status=0（缺跳过
  2 字节与 `sc_fight_request`）；`cube_move` 写 5 个 0（无棋盘校验）；
  `cube_reward` 无体（缺 `PM_RewardInfo`）；`enter_dungeon` 只写 status=0
  （缺 `readDungeon`）；`fight_dungeon` 无体（缺 status/sc_fight_request）；
  `info` 写 9 个标量 0（缺循环/`readDungeon`，且 state=0 使 `showFunction`
  不创建 map/dungeon）；`rank` 写扁平 12 字段（缺列表数据）；`stop_game` 写
  `{u8 0,u16 0,u16 0,u16 0,u32 0,u8 0}`（缺两段 `PM_RewardInfo` 与真实
  score/scoreCount）。`Role`/`Catalog`/`repository/world.cpp`/schema v85 无
  任何 puzzle 字段/棋盘/次数/能量/关卡进度/排行状态，`frame.hpp`/`main.cpp`/
  `vertical_slice`/`persistence_check` 零命中；玩法由服务端生成盘面并校验
  移动/消除/合成/特殊块、持有能量与每日次数、守卫战与关卡解锁、积分换
  奖励及每关全服排行，关键配表与全部状态缺失且连 `info`/`enter`/`check`
  应答都不成帧，单玩家无法用真实数据闭环；11 条保留 generated stub，无代码/
  schema 改动（仍 v85），`vertical_slice` 575 / `persistence_check` 538 /
  `stub_report` 401/855 不变。

## 4.40 主题BOSS（王者Boss）冻结（M54 A3 切片 37）

- 结论：`PM_ThemeBossManager` 14 条请求（`0x4845 info→0x4846`、
  `0x484f welcome→0x4850`、`0x4849 donate→0x484a`、`0x484b qte→0x484c`、
  `0x484d reward→0x484e`、`0x4851 process_reward_info→0x4852`、
  `0x4853 world_rank→0x4854`、`0x4855 log→0x4856`、
  `0x4857 rank_reward_info→0x4858`、`0x4859 show_history→0x485a`、
  `0x4895 discount_ticket_info→0x4896`、
  `0x4897 discount_ticket_active→0x4898`、
  `0x4899 discount_ticket_cancel→0x489a`、
  `0x489b discount_ticket_read→0x489c`）取证完成，判定冻结：14 组应答全部
  request+1，`frame.hpp::ResponseCommandFor` 默认 +1 可用，无缺口；但玩法依赖
  活动时钟/BOSS 进度与血量、阶段与排行奖励、历史与首杀记录、全服排行以及
  代金券钱包/充值核销，本地配表只有展示资源、捐献白名单与基础分值，服务端
  13 条为 generated stub（仅 `0x4895` 由 M44 空券列表实现），无法在不编造
  经济/排行/奖励数据的前提下形成单玩家真实闭环，移入 `M54_CLOSURE_SCOPE.md`
  §6。
- 响应路由与推送：`PM_ThemeBossManager` 注册 16 个 cmd
  （`0x4846/0x4848/0x484a/0x484c/0x484e/0x4850/0x4852/0x4854/0x4856/
  0x4858/0x485a/0x485c/0x4896/0x4898/0x489a/0x489c`），
  `onServerMsgRecv` 先跳 3 字节再按 u16 cmd 分派。除 14 个请求应答外，还有
  两个服务端推送：`0x4848 sc_titleboss_world`（无请求，刷新进度与捐献档位）
  与 `0x485c sc_titleboss_first_role_info`（无请求，弹首杀/首次参与角色展示）；
  `0x485a` 既是 `show_history` 应答，也被 `PM_LayerMainRoleInfo` 与
  `TK_LayerChatBoard` 单独注册监听。`protocol.yaml` 7966–8092 的 14 条只记录
  扁平字段：`info` 漏掉 `u16` 后的 `count×{u8,u32,u32}` 行、`process_reward_info`
  漏掉 `u16` 行循环与 `PM_RewardInfo`、`world_rank` 的 29 个字段把自身上榜行/
  列表行拼成扁平且未表达 `u16 count` 循环、`rank_reward_info` 漏
  `PM_RewardInfo`、`show_history` 漏属性循环、`log` 漏行循环、
  `discount_ticket_info` 漏两段 `u16` 行循环；两条推送未登记在 protocol。
- 线序（反编译 `sc_*`）：
  - `info 0x4846`：`{u32 endTime,u32 field1,u32 progressPercent×100,u32 donateScore,
    u32 qteScore,u32 qteRemain,u32 qteMax,u32 field2,u16 donateTypeCount,
    donateTypeCount×{u8 typeId,u32 current,u32 target}}`。`+0x18 endTime` 用于
    倒计时与 `getIsOpen`（`endTime > serverTime`），`+0x20` 是 0–10000 的进度
    百分比（`updateInfo` 除 100 显示两位小数），`+0x24` 为当前捐献积分，
    `+0x28/+0x2c/+0x30` 为 QTE 积分/剩余次数/最大次数；`u8 typeId` 对应
    `themeboss_donate.id` 1..14，`current/target` 显示该档位进度条。
  - `welcome 0x4850`：`{u32 homeEffectState,u32 activityId}`。前者 0/1/2/3
    驱动主城主题特效 `Default Timeline/open/loop/close`，后者选择
    `themeboss_activity` 1..9 的入口/主界面/主城 ccb。客户端在
    `TK_SceneLoading::initDataOnFrame` 与 `PM_LayerHome::onEnter` 启动即发。
  - `donate 0x484a`：`{u32 status}`，成功时追加 `u32 totalDonateScore`；
    失败 status=2 弹提示。成功时客户端把 `getDonateState(lastDonateId)` 的
    `current += lastCount`，但 `lastCount` 只存在客户端内存，服务端必须自行
    校验并扣除真实装备/精灵；所有分支都会自动再发 `cs_titleboss_log`。
  - `qte 0x484c`：`{u32 status}`，成功时追加 `u32 pointGain`；客户端成功后
    `qteRemain-1`、`qteScore+=pointGain`，随后也自动发 `cs_titleboss_log`。
  - `reward 0x484e`：仅 `{u32 status}`；status=1 把客户端最近请求
    `(type,index)` 对应的 `process_reward` 状态置 2（已领取），status=2/3
    分别弹对应提示。
  - `process_reward_info 0x4852`：`{u32 type,u16 count,count×{u32 id,
    u32 value,u32 state,PM_RewardInfo reward}}`；type=1 存 `+0x78`、type=2 存
    `+0x80`，`id` 为行主键，`value` 在 type=1 按百分比显示、type=2 按整数
    显示，`state` 0/1/2 驱动未达成/可领取/已领取按钮。
  - `world_rank 0x4854`：`{u32 field,u16 selfRank,String selfName,u32 field,
    u16 selfServerId,u32 selfScore,u16 field,u32 field,u8 field,u8 field,
    u16 count,count×{u16 rank,String name,u32 field,u16 serverId,u32 score,
    u16 field,u32 field,u8 field,u8 field}}`；客户端把自身行存 `+0x60`，列表
    存 `+0xb8` 并用 `+0x13e count` 建表，列表行按名次显示名字/区服/积分。
  - `log 0x4856`：`{u16 count,count×{u8 type,String actor,u16 itemCount,
    itemCount×u32 itemId}}`；type=1/0 分别套本地化模板 `80400091/80400090`
    显示在滚动公告里。
  - `rank_reward_info 0x4858`：`{u16 count,count×{u32 rankStart,u32 rankEnd,
    PM_RewardInfo reward}}`；按 `rankStart<=rank<=rankEnd` 取对应奖励数组，
    同类档位寻址在 `getRankRewardByRank`。
  - `show_history 0x485a`：`{u32 uid,u16 count,count×{u32 field1,u32 bossId,
    u32 score,u16 attrCount,attrCount×{u8 attrType(serverAttrToClientAttr),
    u64 value,u64 value2},u32 startTime,u32 endTime}}`；`PM_LayerThemeBossInfo`
    按滚动选中的记录取 `bossId` 读取活动 ccb，最多展示 6 个属性（`ItemManager`
    属性名/格式化），并显示积分与起止时间；`uid` 回显用于角色信息/聊天层
    判断是否打开自己/对方历史。
  - `first_role_info 0x485c`：`{u16 count,count×{String name,u32 field,
    u16 field,u32 field,u16 serverId,u32 field,u8 titleMapId,u8 sexFlag,
    u32 levelOrPower}}`；客户端每天首次收到非空列表时弹
    `PM_LayerThemeBossRoleInfo`（`ccbfiles/gui_themeboss_show.ccbi`），展示
    第一条记录的头衔、角色卡与名次/名字，并用本地 UserDefault
    `ThemeBossRole` 记录当日已弹。
  - `world 0x4848`（推送）：`{u32 progressPercent×100,u16 count,count×{u8 id,
    u32 current,u32 target}}`；只覆盖进度百分比和捐献档位，不改 endTime/
    积分/次数。
  - `discount_ticket_info 0x4896`：`{u32 selectorEcho,u16 activeCount,
    activeCount×{u64 ticketId,u32 configId,u32 field,u32 field,u32 field,
    u8 state},u16 usedCount,usedCount×同结构}`；`configId` 映射
    `voncher_description.id`，`state` 1/2 在继续支付与已读态间切换。
  - `discount_ticket_active 0x4898`：`{u64 ticketId,u32 status}`；status=1
    把该券放入 active 并从 used 移除，status=2/3/4 弹不同失败提示。
  - `discount_ticket_cancel 0x489a`：`{u32 status}`；status=1 把 active
    全部退回 used，status=2 弹提示。
  - `discount_ticket_read 0x489c`：`{u64 ticketId,u32 status}`；status=1 把
    对应券信息 `state` 置 2。
  - `PM_RewardInfo::Read`：`{u32 coin,u32 roleExp,u32 gerExp,u32 gold,
    u32 reputation,u16 itemCount,itemCount×{u16 itemTypeID,u16 itemLevel,
    u8 itemRank,u16 itemNum},u16 gerCount,gerCount×{u16 gerQuality,
    u16 gerLevel,u16 gerTypeID}}`。
- 入口与客户端状态机：`PM_LayerHome::onResetWnd:1316` 无条件创建
  `PM_NodeThemeBossEntry`，无有效 `activityId(+0xb0)` 时用 commonconfig
  `themeboss_default_entry=ccbfiles/obj_entrance_themeboss0` 拼主城入口 ccb；
  点击时先校验 `themeBoss_open_level=100`，等级不足再校验
  `themeBoss_open_vip=3`，两者都不满足才弹 50000153，否则注册 `0x4846` 并发
  `cs_titleboss_info` +
  `cs_titleboss_rank_reward_info`，等 `info` 返回且 `endTime>serverTime`
  才 `PM_LayerMainthemeBoss::create()`。`xml/function_rule:413` type=873
  （0x369）只是主界面按钮 5 打开的帮助文案（每日精灵出击得分、捐献装备/精灵
  得分相加、进度满后仍累计排名、奖励含代金券/限定称号/材料、自动过滤已强化/
  精炼装备与高资质已强化精灵）；`xml/functions` 无 873 行、`xml/activity`
  无本玩法行，`xml/courtmoudle:18` type=201「世界BOSS」是另一套 `world_boss*`，
  与本 owner 无关。主界面按钮：1 开关公告滚动条，2 按 tag=1/2 打开 QTE 或
  捐献弹层，3 发 `cs_titleboss_process_reward_info(1)` 并打开
  `PM_LayerThemeBossRankReward`，4 加载 `ccbfiles/obj_themeboss_jiangli.ccbi`，
  5 打开 0x369 规则。`titles` 36001–36010 的 needtype=36 仅按凤凰的怒火
  积分排名 10000/500/500/200/100/50/10/3/1 描述 10 档限定称号，无奖励包配置。
- 捐献/QTE/领奖/排行客户端行为：捐献弹层按选中 `themeboss_donate` 行显示
  `point×count`，type=1 用 `getCanDonateItemNum(star,pink)` 统计装备（`themeboss_equip`
  白名单 itemid、模板星级与 pink 匹配、itemRank=0、未使用、品质<2，累加
  ItemData 数量），type=2 用 `TK_GerManager::getGerNumByStar(star,pink)` 统计
  精灵；`onConfirm` 发 `cs_titleboss_donate(donateId,count)`，`onMultiBuyClick`
  打开同表 14 行列表只改选中 id。QTE 弹层显示 `(qteRemain/qteMax)` 与
  `qteScore`，点击后启动箭头动画，结束时把命中位置换算为百分比经
  `getQTEIdByPercent` 按
  `themeboss_qte.percentage` 累积阈值（14/28/42/58/72/86/100）取行 id 发
  `cs_titleboss_qte(id)`。奖励/排行面板 tab1/tab2 分别请求 type1/2 的进度奖励
  并点击发 `cs_titleboss_reward(type,rowId)`，tab3 发
  `cs_titleboss_world_rank(1,1000)`；列表显示自身排名+区服+积分，并可用
  `rank_reward_info` 按名次查档位奖励预览。历史/角色信息由
  `PM_LayerMainRoleInfo`/`TK_LayerChatBoard` 发 `cs_titleboss_show_history(uid)`
  并由 `0x485a` 打开 `PM_LayerThemeBossInfo`（`gui_themeboss_story.ccbi`）；
  每日首杀/首次参与展示 `PM_LayerThemeBossRoleInfo`。
- 本地配表（`reverse/work/decoded_xb/xml`，均带 3 行表头 TSV，尾部有 `\ufffd`
  垃圾字节）：`themeboss/themeboss_activity` 9 行（id 1..9：凤凰的怒火、萌牛闹
  新年、黑暗の降临、海盗章鱼桶、谜拟丘、冰雪の守护、虎啸迎新春、乘龙破浪、
  烈兔闹新年；列 `id name ccb boss ccb2 ccb3 ccb4`，全是展示 ccb/plist 路径）；
  `themeboss/themeboss_boss` 1 行（`id=1, spine_ger/37030_4/37030_4.skel`）；
  `themeboss/themeboss_donate` 14 行（列 `id photo type star typeid pink title
  point red green BLUE`：type1 装备 7 行 star2..7+pink 的 typeid1..7、point
  1/2/4/10/20/40/80；type2 精灵 7 行 star2..7+pink typeid11..17、point
  1/1/2/4/10/20/40；red/green/BLUE 仅 UI 颜色）；`themeboss/themeboss_equip`
  308 行（`itemid typeid`，typeid1..7 分别 12/18/34/40/46/55/103 行，itemid
  分布在 7111..10924，仅装备捐献白名单）；`themeboss/themeboss_qte` 7 行
  （`id percentage point`：14/16、14/24、14/32、16/40、14/32、14/24、14/16）；
  `voncher_description` 28 行（`id name item des price1 price2 sort`：id1..7
  为 6/30/50/100/200/500/1000 元直充券 37001..37007，price1=面额 price2=0；
  id8..28 为 30..1000 元满减券 37008..37028，price1/price2 为原价/折后价，
  仅文案、道具 ID 与价格档，无获取途径/有效期/账户绑定）。缺口：活动开放
  时间与服务器选中的 themeBoss 活动 ID、BOSS 血量/进度目标与进度换算、QTE
  每日次数上限/重置规则、type1/type2 阶段奖励阈值与奖励内容、排行档位与奖励
  内容、历史记录生成/属性快照/首杀名单、全服排行数据、捐献日志模板/落库、
  代金券发放/钱包/状态流转与充值支付核销联动。
- 服务端现状与冻结原因：`generated_handlers.cpp` 11642–11872 共 14 条，除
  `cs_titleboss_discount_ticket_info 0x4895` 由 `World::OnTitlebossDiscountTicketInfo`（M44）返回 `{u32 0,u16 0,u16 0}` 空券
  列表外，其余 13 条全为 generated stub（dispatcher 注册 18450–18463）：
  `info` 写 8×u32+u16+u8+u32+u32（12 个标量全 0，缺档位行且 endTime=0 使
  `getIsOpen` 失败阻断主界面）；`welcome` 写 2×u32 0（无活动入口/主城特效）；
  `donate/qte` 写 `{u32 0,u32 0}`；`reward` 写 `{u32 0}`；
  `process_reward_info` 写 `{u32 0,u16 0,u32 0,u32 0,u32 0}`（缺 `PM_RewardInfo`）；
  `world_rank` 写 29 个扁平 0/空串（把两条记录块也展开，缺正确嵌套）；
  `log` 写 `{u16 0,u8 0,String "",u16 0,u32 0}`；`rank_reward_info` 写
  `{u16 0,u32 0,u32 0}`（缺 `PM_RewardInfo`）；`show_history` 写 11 个标量 0
  （缺属性/记录行）；`discount_ticket_active/cancel/read` 分别写
  `{u64 0,u32 0}/{u32 0}/{u64 0,u32 0}`。`Role`/`Catalog`/`repository` 与
  schema v85 无 themeboss/代金券字段或表，`world.hpp` 仅有 M44 的
  `kCmdTitlebossDiscountTicketInfo`，`frame.hpp`/`main.cpp`/`vertical_slice`
  只有 30a3 空券断言、`persistence_check` 无本玩法 phase；玩法由服务端维护
  活动时钟/进度/BOSS 血量、捐献扣除与积分、QTE 次数与得分、阶段/排行奖励、
  全服排行、历史/首杀与代金券钱包及支付核销，关键配表和全部状态缺失且多条
  应答不成帧，单玩家无法用真实数据闭环；13 条保留 generated stub，无代码/
  schema 改动（仍 v85），`vertical_slice` 575 / `persistence_check` 538 /
  `stub_report` 401-855 不变。

## 4.41 世界地图/异兽入侵冻结（M54 A3 切片 38）

- 结论：`PM_ZoomMapManager` 9 条请求（`0x5e25 cs_evilIrrupt_time→0x5e26`、
  `0x5e27 cs_evilIrrupt_info→0x5e29`、`0x5e2a cs_evilIrrupt_boss_info→0x5e2c`、
  `0x5e2d cs_evilIrrupt_refresh_info→0x5e2f`、`0x5e30 cs_evilIrrupt_fight→0x5e31`、
  `0x5e32 cs_evilIrrupt_evilEye→0x5e33`、`0x5e34 cs_evilIrrupt_rank→0x5e36`、
  `0x5e37 cs_evilIrrupt_rankReward→0x5e39`、
  `0x27a3 cs_role_big_map_key→0x27a4`）取证完成，判定冻结。其中 5 组应答为
  非连续 `+2`（`info`、`boss_info`、`refresh_info`、`rank`、`rankReward`），
  `frame.hpp::ResponseCommandFor` 未登记；玩法依赖活动时钟、全服/多人共享
  Boss（HP/击杀数/伤害/最后一击/参与玩家）、Boss 刷新点与数值、雷达扫描、
  排行与奖励、地图当前位置持久化，而本地配表只有静态路网与 7 行 Boss 立绘；
  服务端 9 条全为 generated stub 且多条不成帧，无法在不编造 Boss/活动/排行
  数据的前提下形成单玩家真实闭环，移入 `M54_CLOSURE_SCOPE.md` §6。
- 入口与客户端状态机：
  - `PM_LayerHome::onResetWnd:1311` 无条件创建 `PM_NodeBigZoomMapEntrance`
    放入主界面抽屉（`init` 按 `PM_CitySelectManager::getCityL()` 拼
    `ccbfiles/obj_entrance_map_guandu%s.ccbi`），无等级/VIP 门控；点击后置
    `isEnteringBigMap=1`，连发 `cs_evilIrrupt_time`、`cs_evilIrrupt_info`、
    `halls_job`、`halls_badge`、`spriteShop_shop`、`cs_role_big_map_key(0,true)`
    与 `leagueContest_season_rank`。`0x27a4` 回包时若 `isCreateMapLayer` 为真则
    `removeALLMessage` 并 `PM_LayerZoomBigMap::create()`。
  - `PM_LayerHome::onResetWnd:922` 还控制主界面 `+0x458` 活动入口：若
    `endTime < serverTime` 则发 `cs_evilIrrupt_time`；若
    `startTime <= serverTime` 则创建 `PM_NodeBigZoomMapEntranceIntroduction`
    （`ccbfiles/obj_activity_evilorg.ccbi`），其点击发送同一组请求（不含
    league rank）。`PM_FunctionManager::taskFunctionJump(0x356)` 硬编码分支也
    走同一进入流程（`PM_LayerHallsMain::onCloseClick`、
    `PM_LayerParkMain::onCloseClick` 会回到大地图）。`xml/functions` 与
    `xml/activity` 均无 854/0x356 行；`function_rule` 879「保卫营地」属于
    `Proto_campDefense`（切片 25），`PM_LayerZoomBigMap::onRuleClicked` 打开
    `PM_LayerFunctionRule(0x2c2)`（706 觉醒规则文本），均不能作为本玩法规则。
  - 地图层 `init` 载入 `gui_main_map_guandu.ccbi`、`obj_map_guandu_head.ccbi`、
    `obj_map_evilorg_head.ccbi`，用 `PM_ZoomMapManager` 从 `guandu_map.xml`
    建立的 38 路点/104 条边寻路；初始点取
    `sc_role_big_map_key` 回包 u32，若路点不存在则回退 `350000`（真新港口）。
    `onResetWnd`/`tickTime` 按 `[startTime,endTime]` 与 `serverTime` 切换活动
    UI，并显示 `myHonorValue`、`myBossKillNum`、`evilEyeAbility`、
    `lastActivityType` 与 `finalBossKillerArray` 首位玩家/区服。
  - 地图行走至路点或建筑点（`actionStop_callFunc`/`checkEvent`）发
    `cs_role_big_map_key(moveId,false)`；按 `guandu_map` 的 `buildingType`
    （如 859 道馆、870 究极之洞、877 宝可梦塔、851 次元空间、860 精灵殿堂）
    调用 `taskFunctionJump` 进入其它系统。事件类型 3 为 Boss：`dealDynamicEvent`
    发 `cs_evilIrrupt_boss_info(eventId)`（`+0x301` 防重复）并打开
    `PM_LayerBossDetail`（展示 `evilorg_bossType` 立绘/名称、战力、HP 百分比、
    冷却时间与参战玩家列表）；`onFightClick` 发 `cs_evilIrrupt_fight(bossId)`。
    `onBossDisplayClick` 发 `cs_evilIrrupt_refresh_info` 打开
    `PM_LayerBossDisplay`；`onRaderClick` 发 `cs_evilIrrupt_evilEye`；
    `onRankClick` 连发 `cs_evilIrrupt_rank(1)` + `cs_evilIrrupt_rankReward`；
    `onCloseClick` 发 `cs_role_big_map_key(currentPoint,false)` 后
    `goFunction(0x12d)` 回主城。`PM_LayerMapRanK` 三个页签分别显示最后一击
    榜/自身排名、自身奖励、全成员奖励，翻页发 `cs_evilIrrupt_rank(page)`。
- 响应路由与推送：`PM_ZoomMapManager` 构造时注册 12 个应答
  （`0x5e26/0x5e29/0x5e2c/0x5e2f/0x5e31/0x5e33/0x5e36/0x5e39/0x5e3b/
  0x27a4/0x5e3a/0x5e3c`），`onServerMsgRecv` 跳 3 字节后按 u16 分派；其中
  `0x5e2c/0x5e2f/0x5e33/0x5e39/0x5e3b` 另在 `PM_LayerZoomBigMap` 注册，
  `0x5e31` 另在 `PM_LayerBossDetail` 注册，`0x5e36` 另在
  `PM_LayerMapRanK` 注册。9 条请求应答中仅 `time`（+1）、`fight`（+1）、
  `evilEye`（+1）、`role_big_map_key`（+1）连续；`info 0x5e27→0x5e29`、
  `boss_info 0x5e2a→0x5e2c`、`refresh_info 0x5e2d→0x5e2f`、
  `rank 0x5e34→0x5e36`、`rankReward 0x5e37→0x5e39` 均缺
  `ResponseCommandFor` 映射，当前会错误回落为 `+1`。`protocol.yaml`
  8998–9074 仅列 9 条请求的扁平字段，漏掉多段行循环、`u128` 真实宽度
  （生成器只写 u32）、`PM_RewardInfo` 与 `sc_fight_request`。另有 3 个推送/
  刷新命令：`0x5e3a`、`0x5e3c` 无 body，两层收到后仅重发
  `cs_evilIrrupt_time`+`cs_evilIrrupt_info`（客户端另有未注册的
  `sc_evilIrrupt_start/sc_evilIrrupt_end` 死代码，无法确认对应关系）；
  `0x5e3b` `sc_evilIrrupt_boss_update` 由 manager 与 layer 同时消费。
- 线序（反编译 `sc_*`；`p_evilIrrupt_fight_player` 行统一为
  `{String roleName,u32 serverId,u16 level,u32 headId,u8 isMale,u8 vip,
  u8 svip,u8 title,u128 fightPower,u32 skinId}`）：
  - `time 0x5e26`：`{u32 startTime,u32 endTime}`。
  - `role_big_map_key 0x27a4`：`{u32 currentMoveId}`（客户端存入
    `getCurrentMoveID`，地图层据此定位；服务端需按角色持久化）。
  - `info 0x5e29`：`{u32 myHonorValue,u16 myBossKillNum,u16 bossCount,
    bossCount×{u32 bossId,u32 bossTypeId,u32 pointId,u16 hpPercent},
    u8 evilEyeAbility,u8 lastActivityType,u16 killerCount,
    killerCount×p_evilIrrupt_fight_player}`；Boss 行同时生成动态事件
    type=3/eventID=bossId/moveID=pointId，`killerCount` 为最后一击玩家列表。
  - `boss_info 0x5e2c`：`{u8 status[,u32 bossId,u32 bossTypeId,u64 bossPower,
    u16 hpPercent,u32 fightCDTime,u16 fighterCount,
    fighterCount×p_evilIrrupt_fight_player]}`；非 0 status 弹提示。
  - `refresh_info 0x5e2f`：`{u16 count,count×{u32 bossTypeId,u16 killNum,
    u16 fighterCount,fighterCount×p_evilIrrupt_fight_player}}`；供
    `PM_LayerBossDisplay` 显示最多 6 个 Boss 的击杀数与首位参与玩家。
  - `fight 0x5e31`：`{u8 status}`；status=0 时追加完整 `TK_NetStructFight::
    sc_fight_request`（`TK_NetStructFight::sc_fight_request`）、
    `PM_RewardInfo`、`u32` 与（当 `evilEyeAbility==0` 时）`u8`，客户端直接
    以该战斗结构和奖励数组 push `TK_SceneGame`；status=1/2/3 仅弹对应提示。
  - `evilEye 0x5e33`：`{u8 status[,u32 pointId]}`；status=0 时若
    `pointId % 100 == 0` 打开 `PM_LayerRader`，否则弹
    `efc_evilorg_radar_warning.ccbi` 3 秒并提示；status=1/2 弹提示。
  - `rank 0x5e36`：`{u8 totalPage,u16 killerCount,killerCount×
    p_evilIrrupt_fight_player,p_evilIrrupt_rank self,u16 rankCount,
    rankCount×p_evilIrrupt_rank}`，其中 `p_evilIrrupt_rank={u16 rank,
    String roleName,u32 serverId,u16 level,u64 honorValue,u32 headId,
    u8 isMale,u8 vip,u8 svip,u8 title}`；`self` 存 `+0x58`，列表存 `+0x60`，
    `totalPage` 存 `+0x90` 供翻页。
  - `rankReward 0x5e39`：`{u16 tierCount,tierCount×{u16 startRank,
    u16 endRank,PM_RewardInfo reward},PM_RewardInfo allMemberReward,
    u16 myStartRank,u16 myEndRank,PM_RewardInfo myReward}`；档位列表存
    `+0x70`，全成员奖励存 `+0x78`，自身档位/奖励存 `+0x68`。
  - `boss_update 0x5e3b`（推送）：`{u16 deleteCount,deleteCount×{u32 bossId,
    u32 bossTypeId,u32 pointId,u16 hpPercent},u16 updateCount,
    updateCount×同结构,u16 myBossKillNum,u32 myHonorValue}`；manager 按
    bossId 增删总览/动态事件，layer 增删地图节点并刷新数值。
  - `PM_RewardInfo`：`{u32 coin,u32 roleExp,u32 gerExp,u32 gold,
    u32 reputation,u16 itemCount,itemCount×{u16 itemTypeID,u16 itemLevel,
    u8 itemRank,u16 itemNum},u16 gerCount,gerCount×{u16 gerQuality,
    u16 gerLevel,u16 gerTypeID}}`。
- 本地配表（`reverse/work/decoded_xb/xml`，均带 3 行表头/尾部 `\ufffd`
  垃圾字节）：`guandu_map` 38 个 `<keyPoint>`、104 条 `<Move>` 边，只含
  `moveId/moveName/moveType/buildingType` 与目标 `moveId/moveName/
  startPoint/endPoint/moveType/moveValue` 寻路信息；`buildingType` 分布为
  普通 1（25 点）、道馆 859（8 点）、岔路口 90000、究极之洞 870、宝可梦塔
  877、次元空间 851、精灵殿堂 860 各 1 点。`evilorg/evilorg_bossType` 7 行
  （type 1..7，仅 `name/flag/img` 贴图名与根 `Resource="pic_evilorg_boss.plist"`）。
  `commonconfig`/`functions`/`courtmoudle`/`activity` 无本玩法数值项；
  `function_rule` 879 属保卫营地。缺口：活动开放时间与周期、Boss 刷新
  时间/路线点/类型与同时存在数量、Boss 战力/最大血量/血量百分比/战斗 CD 与
  技能、`cs_evilIrrupt_fight` 的战斗生成与伤害/冷却/体力/胜负判定、荣誉值
  与击杀数计算、最后一击与 BOSS 展示记录、雷达扫描次数/消耗/命中规则与
  `evilEyeAbility` 获取、排行分页大小与全服/跨服玩家数据、`rankReward` 三套
  `PM_RewardInfo` 内容、海量地图点/建筑跳转与角色地图位置持久化。
- 服务端现状与冻结原因：`generated_handlers.cpp` 12970–13143 共 9 条均为
  generated stub（dispatcher 18555–18563 注册），`world.cpp` 零命中：
  `time` 写 `{u32 0,u32 0}`（活动时间恒 0，`onResetWnd`/`tickTime` 判定已
  结束，阻止入口/主界面）；`role_big_map_key` 写 `{u32 0}`（无持久化，
  客户端回退 350000）；`info` 写 19 个标量（缺 Boss/最后一击行，honor=0、
  killNum=0）；`boss_info` 写 `u8 status=0` + 16 个标量（缺玩家行且把
  `u128` 写为 u32）；`refresh_info` 写 u16 count=0 + 12 个标量（无展示行）；
  `fight` 写 `{u8 0,u32 0,u8 0}`（status=0 还缺整个 `sc_fight_request` +
  `PM_RewardInfo` + u32/u8，客户端会按成功战斗解析截断帧）；`evilEye` 写
  `{u8 0,u32 0}`（point 0 会被当作有效路点）；`rank` 写 33 个扁平标量
  （缺两段玩家/排名行与 u128）；`rankReward` 只写 5 个 u16（缺三套
  `PM_RewardInfo` 与两段档位行）。`Role`/`Catalog`/`repository` 与 schema
  v85 无地图位置、Boss、活动、击杀、荣誉、雷达、排行或奖励状态/表；
  `world.hpp`/`frame.hpp`/`main.cpp`/`vertical_slice`/`persistence_check`
  零命中本玩法；9 条保留 generated stub，不写空 handler，无代码/schema 改动
  （仍 v85），`vertical_slice` 575 / `persistence_check` 538 /
  `stub_report` 401-855 不变。

## 4.42 M46c-17：修养生息与 K.O 决斗强化（37141/37139/47138/47139）

按 `xml/skill/skill` 五列 TSV 与 `M46_BATTLE_SKILL_RESEARCH.md` §8.34 补齐
决斗系三个未覆盖语义，全部为纯引擎规则（无协议、无 schema）：

- **37141 / 47139 修养生息**：`BattleActor::rest_recovery_mode` 在开场被动中
  置 1（37141）或 2（47139）。非决斗状态下，敌方普攻在 `basic_attack` 命中前
  以 50% 掷骰直接免伤；敌方必杀通过 `SkillCastModifiers::is_ultimate` 在
  `src/skill_engine.cpp` 的 damage primitive 内 50% 掷骰跳过（不拦 DoT/链接/
  非必杀技能）。47139 的“无法免疫神伤害”按伤害来源 `caster.is_divine` 判定，
  神宠来源的普攻/必杀不触发免伤；37141 对所有来源生效。
- **37139 K.O**：37139 决斗内每次 `perform_hit` 独立 1% 秒杀目标。
- **47138 K.O**：沿用 47138 的 `ko_hits` 累积，`FlameExecuteChanceBp` 达到
  `100 + ((count-1)/10)*100` 基点，命中后重置；同时每次出手 5% 无视无敌，
  但仅对**非神宠**目标生效（`!def.is_divine`），与 38074 仅对神宠的方向相反。

自测（`src/main.cpp` M46c-17）覆盖：37141/47139 对普攻与必杀各降约一半命中
（基准 30 次 → 15 次）、非必杀技能不受影响、47139 神宠来源必杀不免伤、决斗内
不触发修养生息、37139 决斗 1% 秒杀、47138 非神宠破无敌且神宠无效、47138
`ko_hits=990` 第 991 次必杀并重置。未改 schema，`--self-test` 全通过。

## 4.43 M46c-18：skill5 残留 7 条（1001/1002/1007/1009/1010/17348/27348）

逐条核对 `xml/skill/skill` 与既有执行器后补齐缺口（无协议、无 schema）：

- **1001 愈战愈勇**：第 2 回合起回合开始给持有者叠永久
  `buff_id=1001`，`stacks` 上限取主行 `times=4`，单层
  `damage_dealt_percent = percent_bp/100 = 10`；`StatsResolver` 按层数乘算，
  实测倍率 100/110/120/130/140。
- **17348 凛冬 / 27348 凛冬强化**：必杀后（`was_ultimate`）叠层增益，上限 3
  层，单层增伤 30% / 50%，由 `StatsResolver` 统一乘层数。
- **1002/1007/1009/1010**：既有实现已覆盖（1002 复活一次、1007/1009
  aura 固定攻击加成、1010 光环生命），本轮只补自测断言，避免后续回归。

自测（`src/main.cpp` M46c-18）逐条锁定：1001 八个回合倍率
`{100,110,120,130,140,140,140,140}`、1002 满血复活仅一次、1007/1009
128 seed 均值、1010 HP 与 17348/27348 必杀后叠层增伤。未改 schema，
`--self-test` 全通过；`vertical_slice` 575 / `persistence_check` 538 /
`stub_report` 401-855 保持不变。

## 4.44 M46g 收口：0x4D61 奖章任务真实进度与 schema v86

`xml/medal/medal_handbook_list` 的 26 条任务里，type 17 条件文本为“累计造成
N 万伤害”、type 21 为“累计造成 N 亿伤害”（43001 888 万、43005 8888 万、
43009 888 亿、43013 8888 亿、43017 15000 亿）。本轮把这两类任务接入真实
战斗累计，其余 21 条任务在服务端尚无对应系统累计点，继续按冻结规则登记：

- **战斗累计**：`BattleResult::player_damage` 在 `ResolveBattle` /
  `ResolveTeamBattle` 结算时累加 `actor == 0` 的全部 HP 伤害日志；所有
  world 战斗入口（特训、双打、赏金、副本、世界 Boss、竞技场、免费 PvP、
  真实 PvP、道馆、家园魔藤/家园 Boss、公会膜拜、飞机矿、龙穴）在结算后调用
  `World::RecordBattleDamage(session, result.player_damage)`；回放重算不累计。
- **持久化（schema v86）**：`Role::medal_battle_damage` + `medal_progress_dirty`，
  新增幂等表 `medal_progress(role_id PK, battle_damage INTEGER)`；`SaveRole`
  同事务 upsert/删零行，`LoadMedalProgress` 读回，v85→v86 迁移用
  `CREATE TABLE IF NOT EXISTS`（v85 回拨 fixture 与 v54 旧库 fixture 均验证）。
- **真实进度**：`cs_medal_get_list 0x4D5D` 对 type 17/21 输出
  `min(need, raw/10000)` 或 `min(need, raw/100000000)`，其余类型保持合成
  `need`；`cs_medal_get 0x4D5F` 对 type 17/21 未达 `need` 返回 status 1，
  不再允许未达标任务领奖。
- **0x4D61 推送**：仅当该 type 首个任务行的显示进度变化时推送
  `{u16 count, count×{u8 type, u32 progress, u16 listCount=0}}`（客户端
  `sc_medal_task_progress` 按 type 更新首个匹配任务）；测试钩子
  `0xF005`（`{u64 damage} -> {u8 status}`）走同一 `RecordBattleDamage` 路径，
  避免循环里构造大额伤害。
- 客户端新证据：`PM_LayerMedalReward/onResetWnd` 会对
  `need <= progress && claimed != 1` 的任务自动发 `cs_medal_get`，因此绝不能对
  未达标任务推部分进度；type 17/21 现在只在真实达标时推满。

验证：`vertical_slice.py` 576 PASS（新增 0x4D61 真实进度/拆档/0x4D61 推送
断言并把奖章任务初始进度改为 0）、`persistence_check.py` 539 PASS（phase 79
增加 `medal_progress` 持久化、v85→v86 迁移与 v54 旧库 fixture，phase 81 补
伤害后领奖）；`stub_report` 401-855（新口径仅统计 protocol 命令，测试钩子 0xF005 不计入 implemented；无客户端协议变化）。


## 4.45 M46j：mirror/shadow 奖章穿戴约束

客户端反编译证据（`PM_MedalManager`、`PM_LayerMedalChooseShadow*`、
`PM_NodeMedalChooseDetail`、`PM_LayerFormationGerEquip`）：

- 奖章种类 `p_medal_info+0x36`（`kind`）对应图鉴 `type-1`：0 普通、1 alpha、
  2 暗影。`refreshMedalInfo` 对普通精灵按 `getIsHaveFreeMedal(star==8)` 选
  kind0（star!=8）或 kind1（star==8）；`refreshMirMedalInfo` 对幻影精灵调用
  `getIsHaveFreeMedalMir(param=1, ...)`，只承认空闲的 **kind1** alpha 奖章；
  `PM_LayerTeamShadowMedal/onResetWnd` 与 `PM_TeamShadowManager::
  isHaveFreeMedalByGerUId` 调用 `getIsHaveFreeMedalMir(2, ...)`，只承认空闲的
  **kind2** 暗影奖章。
- 暗影详情页 `PM_LayerMedalChooseShadowDetail::onWearClick/onDownClick` 固定发
  `cs_medal_wear(..., pos=0..7, mirror=1)`；普通详情页 `onDownClick` 固定
  `pos=7, mirror=0`；幻影formation分支 `PM_NodeMedalChooseDetail::onWearClick`
  扫描 0..7 槽并循环发 `mirror=0`。`TeamShadow` 面板的`gerId` 来自
  `PM_TeamShadowManager::getTeamMemberByIndex`，即 `role.mirage_team` 槽位 1..7。
- 状态码语义不变：`status 2`（80890005“该徽章不能穿戴在该位置”）覆盖种类/范围
  不匹配。

服务端 `World::OnMedalWear` 落地：

- `mirror != 0`：仅接受 `medal.kind == 2` 且目标精灵在 `role.mirage_team`
  (槽 1..7) 中，否则 `status 2`；
- `mirror == 0` 且目标为 mirage 精灵（`GerProto::is_mirage`）：仅接受
  `kind == 1`；
- `mirror == 0` 且普通精灵：沿用 star 门槛（`kind0` 需 star!=8、`kind1` 需
  star==8），`kind2` 直接 `status 2`。卸下路径保持原有归属校验，不受 mirror
  约束影响。
- 无 schema 变化（仍 v86）。测试：`vertical_slice.py` 新增 1 条 shadow kind2
  在普通精灵 mirror=0/1 均返回 2（576→**577 PASS**）；`persistence_check.py`
  phase 81 改为 mirage 只收 alpha kind1（mirror=0）、shadow kind2 需先
  `cs_mirage_standup 0x4DC1` 入幻影队伍再 mirror=1 穿戴、未入队/普通精灵
  mirror=1 均拒绝，断言数保持 539 PASS。


## 4.46 M46k：护甲/法抗减伤与组合 3 实际生效

`BattleStats::armor` / `magic_resist` 此前只被 `StatsResolver::Resolve` 汇总
并在自测里断言数值，实际伤害路径未消费（`DamageFromRoll` 只扣
`defender_max_hp/40` 与穿透），导致灵能阵 3「龟从甲意」全体护甲 +1000 无效果、
`awakeSkill`/天赋/奖章技能提供的护甲、法抗加值同样只显示不生效。

- `StatsResolver::ApplyDamage` 新增 `uint8_t damage_type = 0` 参数；
  在 `ignore_mitigation=false` 且 `damage_taken_percent` 结算后，按
  `SkillDef::damage_type` 扣除防御方 flat 减伤：`5..8` 物理扣 `stats.armor`，
  `1..4` 法术扣 `stats.magic_resist`，`0` 特殊伤害不扣；扣除后保底 1 点。
  `ignore_mitigation=true`（无视无敌/秒杀等）保持整段穿透。
- 调用点传入真实 `damage_type`：`CastSkill` 直接伤害与闪避代伤、`basic_attack`
  直接伤害与闪避代伤、决斗 `perform_hit`（伤害类型来自 `ResolveAttackDamageType` /
  `skill.damage_type`）；DoT/链接/反射/标记等默认 0 不受影响。
- 组合验证：`ApplyMedalCombinations` 组合 3 现在通过同一 `ApplyDamage` 把
  +1000 护甲转成实际物理减伤（1000 攻击打 1500 物理伤害 hp_loss=500），
  组合 1 破甲仍只作用基础 `max_hp/40` 减免，1/2/4/5/6/7 行为既有自测锁定。
- 自测新增：typed 物理/法术/特殊/无视减免/保底 1；`CastSkill` 12011（法术
  type 3，1000 伤害）对 200 法抗目标输出 800；组合 3 打 2500 物理伤害
  扣 1000 护甲剩 1500。无协议/schema 改动（仍 v86）。


## 4.47 M46l：神之领域 9 变体与全神贯注闪避光环

`xml/skill/skill` 中名称为「神之领域」的被动共 9 条：
38017/38026/38036/38047/38057/38066/38076/38086/38096（分别属于究极奈克洛兹玛、
阿尔宙斯、合众酋雷姆、魔神胡帕、多巴龙兽、浴火凤凰、炼炎.德赛德、威装.索罗亚克、
无极汰那），描述一致为“不会受到神宠以外其他宠物造成的大部分技能效果”。此前服务端
只在开场调度识别 `38017`，其余 8 个变体没有置 `divine_domain`，跨系战斗会被非神宠
控制/减益/标记命中。

- `battle.cpp` 开场被动调度把 9 个 id 全部置 `actor.divine_domain = true`；
  既有 `DivineDomainBlocksSkillEffect(target, source)` 判定不变
  （`target.divine_domain && !source.is_divine`），覆盖控制、属性减益、太阳/月亮
  标记、诅咒、吸能等已接入路径。
- 5008/5016/6008/6015「全神贯注」为 `SkillFamily::kAura`、时机 `OnEnter`、
  `stat_mask=Dodge`、`flat_value=200/100/300/200`，描述“进入战斗，全体精灵增加
  N 闪避（神宠无效）”。此前 StatBuff 原语只处理攻击/生命/伤害，Dodge 字段被
  忽略。`skill_engine.cpp` 在永久 StatBuff 分支补 `kSkillStatMask_Dodge`：
  对非 `is_divine` 目标累加 `dodge_bp`（上限 10000），神宠目标保持不变。
- 自测新增：9 个神之领域 id 元数据/20 回合种子基线均不被非神宠控制命中
  （英雄行动 30 次）；4 条闪避光环元数据（家族/数值/Dodge mask）与 CastSkill
  团队加成（含 `is_divine` 跳过、已有 dodge 累加）。无协议/schema 改动。


## 4.48 M46m：A3a 残留冻结登记（诅咒主动技能重定向 / 幻影奖章面板）

- **38075 诅咒主动技能重定向**：skill 文本为“被诅咒的单位只会攻击自己的队友，
  持续 2 回合（无队友时不生效）”。引擎已实现完整动作替换：拥有 `is_curse`
  且己方有存活队友时，跳过主动技能/决斗，随机对一名己方队友 `basic_attack`
  （`defender_team` 指向己方），2 回合自然到期；无存活队友时按文本回退正常
  行动（M46m 补种子断言 3503）。客户端只回放服务端战斗日志，不提供主动技能
  目标重定向规则；若把必杀/AOE 也改打队友，会反向影响治疗/增益目标选择，
  且无官方线序/回放证据，故主动技能重定向按冻结规则登记 M54 §6。
- **0x4DBD 幻影奖章面板**：`cs_mirage_gerlist 0x4DBD` 已在 M47 实现
  （`OnMirageGerList`，schema v58 `role_mirage_team`）；成员块 `extraCount`
  内层在客户端 `sc_miriage_gerlist`/`sc_mirage_standup` 中只创建零初始化占位
  对象、无任何 `SerBuffer::Read`，`PM_LayerTeamShadowMedal` 只读这些未上线字段，
  因此服务端恒发 `extra=0` 即完整语义，不需要也不新增独立幻影奖章协议/关联，
  在 M54 §6 登记说明。
- **升级/分解/销毁成本**：客户端无 `cs_medal_up/break/destroy` 调用点
  （M46 §8.32 取证），成本与等级上限保留既有实现并登记 M54 §6 为未经官方
  抓包验证项，不写新猜测分支。
- 无协议/schema 改动，`vertical_slice` 577 / `persistence_check` 539 不变。


## 4.49 M54 A4：新号闭环与 arm64 原客户端回归

- **协议+持久化闭环（phase 139）**：`persistence_check.py` 在 fresh DB 上用新账号
  跑通 login → `cs_box_free_open` 免费精灵/装备 → `cs_ger_standup` 上阵 → 经验果 →
  `cs_challenge` 副本 30001/30002 → `cs_battle_star_reward` 星箱 → `cs_shop_buy`
  （金币 10032→9532）→ 精灵装备 `item_up_equip` → 训练师装备 121 →
  `cs_item_reinforce`（金币 9532→9519，level 2）→ 再战 30001。SIGKILL 重启后断言
  currencies、2 只精灵的 level/exp、编队行、`item_equip` 行、`item_level`、副本
  restTimes=28、星箱 bitmask、`PRAGMA user_version=86`、`ger`/`item_equip` 表行数
  全部一致；全套 `persistence_check` 543 PASS。
- **arm64 原客户端回归**：fresh DB 先用协议登录建角色（`armfresh`，role 1），
  再用 `build/libgame_fix28.so` + `tools/m5_launch.sh` 冷启动，日志确认
  `M5 PASS (error get=0)` 且进入 `PM_LayerHome`。跳过首启引导后：
  免费扭蛋 5 连触发 `0x2ef1`（`world box free role=1 id=1 layer=0 diamond=0
  used=1 reward_type=7 reward=3023`），打开第 1 章副本详情并挑战 30001，
  服务端结算 `win=1 stars=3 exp=12 gold=12 rounds=2 hp=985/986`，客户端
  `PM_LayerAllResult` 显示「胜利 / 3星 / 妙蛙种子 288 (100%) / 训练师经验 12 /
  金币 12」，确认后副本页星数 3/6、金币 12、能量 119/120。
- 日志统计：548 requests、226 distinct cmds、113 个 stub 命中（活动/排行/
  展示等既有桩，新号闭环链路无 stub 命中），100 个 implemented handler 命中；
  schema 保持 v86，未改代码。
- **近版本迁移 fixture（phase 140）**：复用 phase 139 的新号经济状态，仅
  删除 v85 `role_bounty_*` 三表与 v86 `medal_progress` 并把 `user_version`
  回拨到 84，重启后验证连续迁移到 86、四张表重建、`medal_progress` 归零
  （迁移前 1242），同时 `role`/`item`/`ger`/`item_equip`/`item_level`/
  `role_formation`/`dungeon_clear`/`dungeon_attempt` 行和协议快照全部保留。
- **A4 覆盖审计**：背包/装备、邮件、商店、抽卡、任务、分解、合成、出售、
  奖励回流、SIGKILL/重启、旧库迁移均已在 `vertical_slice.py` 与
  `persistence_check.py` 有既有断言；审计矩阵见 `M54_CLOSURE_SCOPE.md` §4，
  本次只补近版本连续迁移组合缺口，不重复堆同类断言。
- 工具约束：`m5_launch.sh` 强制 loading 跳过 `cs_account_login`，fresh DB 需先
  通过协议登录建立首个角色，否则 `EnsureRoleBound` 无角色可绑（测试路径限制，
  非生产登录问题）。证据截图/日志存 `/tmp`，不提交。

---

## 4.50 冠军排位赛冻结（M54 A3 切片 39）

- 结论：`PM_WorldRankMatchManager` 18 条（17 个命令号）全为 generated stub，
  属于全区全服跨服赛事「冠军排位赛」（`xml/functions` type 832，120 级 VIP1；
  `xml/courtmoudle` type 832 unlocklv 120），单服单玩家无法形成跨服匹配、三队
  对战、积分升降级与排行榜闭环；按 M54 口径取证冻结并移入 §6，不写空 handler。
- 入口/客户端链路：`PM_WorldRankMatchInterface::getFunctionType = 0x340`，
  `createEntryDialog` 返回 0、`createFunctionDialog` 创建 `PM_LayerWorldRankMatchMain`；
  `onEntryClicked` 与 `TK_SceneLoading::initDataOnFrame:422` 发
  `cs_largefight_ger_pos_list 0x4651`、`cs_largefight_item_equip 0x465a`、
  `cs_largefight_rank_info 0x4665`；布阵/装备/排行/战报/对比面板分别触发阵型
  调整、装备与钻石槽、刷新、购买次数、排行榜、战报、角色/精灵详情和
  `cs_largefight_fight 0x466b`。
- 线序/命令：请求与应答逐条为 `0x4651→0x4652`、`0x4653→0x4654`、
  `0x4655→0x4656`、`0x4657→0x4658`、`0x465a→0x465b`、`0x465c→0x465d`、
  `0x465e→0x465f`、`0x4660→0x4661`、`0x4663→0x4664`、`0x4665→0x4666`、
  `0x4667→0x4668`、`0x4669→0x466a`、`0x466b→0x466c`、`0x466d→0x466e`、
  `0x466f→0x4670`、`0x4674→0x4675`、`0x4676→0x4677`、`0x4679→0x467a`；
  其中 `0x465a` 同时在 `ItemManager` 与 `PM_WorldRankMatchManager` 注册（
  `generated_handlers.cpp:17628/18543`）；响应分发另复用
  `0x48b0 sc_alphaGer_update`、`0x48b2 sc_alphaGer_up_fight`、
  `0x48b4 sc_alphaGer_down_fight` 与 `0x5b12 sc_largefight_item2_ger_down_equip`。
  `cs_largefight_rank_list` 源码写 `{u32 1,u32 startRank,u32 count}`，
  `protocol.yaml` 列 4 参数（第 4 个 bool）与实际不符。
- 配表：构造函数只加载 `xml/worldrankmatch_reward.xb`（table 9，30 行，
  `id/ranklevel 1..30` 与 `start/end/neednum`、排行/每日奖励各 5 项）；
  `function_rule` type 832 仅中文规则，明确 3 队、同队不重复精灵、跨队装备不
  可复用、跨服三场两胜、每日 10 次挑战/2 次免费刷新/可购买、胜 +20/负 -12、
  晋级/降级/前 200 最强王者/每日 2 点结算/赛季称号与奖励；缺赛季周期与
  分组、对手生成与机器人/三队阵容、刷新与购买价格/上限、晋级赛扣分与
  降级初始分、每日结算/领奖/称号回收数据。
- 状态缺口：服务端 `Role`/repository/schema v86 无冠军赛 3 队编成、独立
  装备槽或赛季/次数/积分/排行/战报/回放/领奖表；`include/pkq/world.hpp` 的 mode 2 注释与
  `World::OnAlphaEquipUpEquip` / `World::OnAlphaEquipDownEquip` 已注明
  largefight mode 2 独立装备槽未建模并拒绝，`World::WriteAlphaEquipData` 的
  world-rank 队伍精灵/位置字段恒 0；`vertical_slice` 与
  `persistence_check` 零命中。18 条保留 generated stub，无代码/schema 改动，
  基线维持 `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。

## 4.51 符文争夺战冻结（M54 A3 切片 40）

- 结论：`PM_StoneWarData` / `PM_LayerStoneWarFight` / `TK_RoleData` 的符文争夺战
  （符石争夺）剩余 8 条请求全为 generated stub（`cs_stone_info 0x2a95` 已由 M40
  返回 19 字节默认帧），当前只覆盖入口空态；完整玩法依赖跨玩家碎片（符石）持有
  状态、踩点/掠夺战斗、免战保护与次数恢复，单服单玩家无真实闭环。按 M54 口径
  取证冻结并移入 §6，不写空 handler。
- 入口/客户端链路：`xml/functions` type 205「符文争夺战」level 60 VIP1、
  `xml/courtmoudle` type 205「符文争夺」unlocklv 60；
  `PM_StoneWarInterface::getFunctionType = 0xcd`（205），`onEntryClicked` 发
  `cs_stone_info 0x2a95`，`TK_SceneLoading::initDataOnFrame` 同时发
  `cs_stone_info 0x2a95` 与 `TK_RoleData::cs_plunder_protecttime 0x2ac5`；
  主面板 `PM_LayerStoneWarMain` 通过 `PM_ComposeManager` 读取 82 条
  `xml/item/compose`（Type 41 符文/Type 39 碎片）并展示 `StoneChips`；
  选择目标/槽位后 `PM_LayerStoneWarMain::sc_plunder_get_target` 创建
  `PM_LayerStoneWarFight`（`init(int targetItemID, int chipSlot, CCArray*)`，
  chipSlot 0..4 来自 `OnChip1..4Clicked`），面板刷新/单次战斗/十连战斗/
  合成/免战/购买次数分别触发下条命令。
- 线序/命令（除已实现的 `0x2a95` 外）：
  - `0x2ab6 cs_plunder_compose {u32 composeID}` → `0x2ab7` `{u8 status, 1 时
    u16 count + count×StoneChips}`；`0x2ac7 cs_plunder_multi_compose {u32
    composeID,u8 times}` → `0x2ac8` 同 `0x2ab7` 形状，客户端按 `replaceObjectByID`
    合并碎片。
  - `0x2ab8 cs_plunder_get_target {u32 targetItemID,u32 chipSlot}` → `0x2ab9`
    `{u8 status, 1 时 u16 count + count×FightTarget}`；`FightTarget::read` 为
    `u32 roleID,u8 isMale,u16 level,String roleName,u8 title,u32 head,
    u128 fightPower,u16 probabilityType,u8 robot`。
  - `0x2abb cs_plunder_fight {u32 roleID,u16 targetItemID,u8 chipSlot}` →
    `0x2abc` `{u32 seq,u8 result}`；result=1 时读完整
    `TK_NetStructFight::sc_fight_request` + `u16 composeID` + 3×`u16` +
    `u8 materialSlot` 并 `pushScene(TK_SceneGame)`；result=2 时读
    `u16 count + count×sc_fight_request` + 4×`u16` + `u8` 并弹购买次数提示；
    3..9 为错误文案 50000018..50000023/50000031。
  - `0x2ac2 cs_plunder_fight_ten {u32 roleID,u16 targetItemID,u8 chipSlot}` →
    `0x2ac3` `{u32 seq,u8 result}`；result=1 时读 `u16 count + count×u8` +
    `u16 composeID` + `u32` + `u16` + `u8 materialSlot` 并打开
    `PM_LayerStoneWarFightSweep`；result=2 时为购买次数提示。
  - `0x2abd cs_use_protect {}` → `0x2abe {u8 status}`（status=1 后客户端重发
    `cs_stone_info`）；`0x2abf cs_buy_attacktime {}` → `0x2ac0 {u8 status}`
    （status=1 后重发 `cs_stone_info`）。
  - `0x2ac5 cs_plunder_protecttime {}`（`TK_RoleData`，加载场景必发）→
    `0x2ac6`；`sc_plunder_projecttime` 读 `{u8 startHour,u8 endHour}`，供
    `PM_LayerStoneWarFight::timeTick` 计算开放倒计时。`PM_StoneWarData` 另注册
    `0x2ac1 {u16 restAttackTimes,u32 nextRestTime}` 推送（未找到发送请求）。
- 配表/数值缺口：`PM_StoneWarData` 构造只注册 7 个应答回调，不加载
  StoneWar 专用配表；可复用资源仅 `xml/functions`/`courtmoudle` 入口、
  `xml/item/item`（GenerateItemId 5001..5098：Type 39 碎片、Type 41/80–88
  符文、20030 免战契约，描述 3 小时休战）、`xml/item/compose` 82 行
  （材料 1..4 与产物；`PM_LayerStoneInformation::onConfirmClicked` 只允许
  Type 80–88 符文发起掠夺）、`role_vip_config`
  `plunderrecovery=4` 与各 VIP `plunderbuymax`、`role_level_limit`
  `roleplunder=255`（与 functions 60 级不一致，疑似旧限制）。缺初始/防守方
  碎片分布与掠夺掉落概率、目标池筛选与列表刷新规则、攻击/被攻击次数上限与
  恢复周期、购买次数金币/钻石成本与上限、十连解锁等级与扫荡概率/奖励、
  免战次数/道具消耗与保护到期计算、开放时段配置、跨玩家碎片转移与战报状态。
- 服务端状态缺口：schema v86 无 StoneWar 表/角色字段（chips、攻击/保护次数、
  下次恢复时间、保护到期、十连解锁、目标池/对手碎片、掠夺战报与奖励均未建模）；
  `World::OnStoneInfo` 仍固定输出全零 19 字节默认帧；
  `vertical_slice`/`persistence_check` 仅 M40/M70 的默认 info 断言，其余零命中。
  8 条保留 generated stub 并移入延期；无代码/schema 改动，基线维持
  `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。

---

## 4.52 无尽深渊冻结（M54 A3 切片 41）

- 结论：type 203「无尽深渊」（客户端内部类 `TK_LayerHuaRong` / `TK_NodeHuaRong`，
  辅助 `TK_LayerHuarongReward`、`PM_NodeHuaRongBuff`、`TK_NodeHuarongCard`）的 12 个已登记请求命令
  （18 条 generated stub 记录）与 1 个未登记的 `0x2c73` 扫荡请求全部未实现。
  入口与协议线序基本可还原，但核心关卡表缺敌人阵容/等级与数值、关卡行到
  「4 难度 × 最高 300 关」的映射缺失、通关奖励与扫荡物品奖励内容为空，且排行
  依赖跨玩家榜单与每日/赛季结算；按 M54 口径取证冻结并移入 §6，不写空 handler。
- 入口/客户端链路：`xml/functions:78` type 203「无尽深渊」level 20 vip 1；
  `xml/courtmoudle:21` unlocklv 20、`obj_entrance_huarong2.ccbi`；
  `PM_AbssyInterface::getFunctionType = 0xcb`、`allowShow = 1`，
  `onEntryClicked` 先校验 functions needLevel 再注册应答 `0x2c26/0x2c29/0x2c27`
  并发 `cs_hron_info 0x2c25`；`createEntryDialog` 建 `PM_NodeAbssyEntry`
  （`onResetWnd` 按 `challengeTimes != 0 && beginTime == 0` 显示活动入口），
  `createFunctionDialog` 建 `TK_LayerHuaRong`（`init` 另检查 `xml/functions`
  type 203 的 20 级，`role_level_limit:16` 的 `rolehuarong=25` 与之不一致，
  客户端入口实际走 functions 等级）。启动/主城刷新点
  `TK_SceneLoading::initDataOnFrame:107-115`、`PM_NodeEntranceIndexUnit::onResetWnd:342-344`、
  `PM_RefreshManager::functionAbyss` 发 `0x2c25/0x2c60/0x2c6f`。面板内选难度
  `cs_hron_select 0x2c6d`、进关 `cs_hron_fight 0x2c43`、鼓舞面板
  `cs_hron_buy 0x2c39`、结算/通关奖励 `0x2c6a/0x2c71/0x2c73`、排行
  `0x2c2f/0x2c31/0x2c57`。`TK_NodeHuaRong::init` 打开即发
  `cs_hron_reward_view 0x2c71 {u8 star,u16 rounded}`。
- 序列/命令（12 个已登记请求号全部命中 generated stub；另 0x2c73 未登记）：
  - `0x2c25 cs_hron_info {}`（`TK_EventManager`，`TK_LayerHuaRong` 另注册
    `cs_huarong_info`）→ 开放时 `0x2c26 sc_hron_info_wait` =
    `{u8 challengeTimes,u16 bestScore,u8 star,u8 isSelected,u32 maxBuff}`
    （9 字节，读后 `beginTime=0`）；未开放时 `0x2c27 sc_hron_info_stop` =
    `{u32 beginTime}`（客户端倒计时到下次开放）。
  - `0x2c28 cs_hron_info_on {}`（`TK_EventManager` 与 `TK_LayerHuaRong` 双注册）
    → `0x2c29 sc_hron_info_on` = `{u16 curDungeonNum,u16 attackAdd,u16 hpAdd,
    u32 morale,u16 dungeonID1,u16 dungeonID2,u16 dungeonID3,u16 havePassReward,
    u8 challengeTimes,u8 lastFightResult,u16 bestRank,u32 maxBuff}`（26 字节）；
    失败分支 `0x2c2a sc_hron_info_on_fail {u8 reason 1..3}`（`TK_LayerHuaRong`
    注册，弹通用错误文案；未出现在 `protocol.yaml` 与 stub 表）。
  - `0x2c2f cs_hron_last_rank_list {u8 tab}` → `0x2c30` =
    `{u8 lastStar,u16 count,count×{String name,u16 score,u32 roleID}}`；
    `0x2c31 cs_hron_cur_rank_list {u8 tab}` → `0x2c32` 同形（首字节
    `curStar`）。两应答均由 `TK_EventManager` 写入列表，`TK_NodeHuaRong`/
    `TK_LayerHuaRong` 收到后打开 `gui_huarong_rank.ccbi` 排行层。
  - `0x2c39 cs_hron_buy {u8 buffType 1..6,u16 moraleCost}`（`PM_NodeHuaRongBuff`
    把拖动累计的勇气消耗值作为第二参数，`TK_NodeHuaRong` 的同名空 cmd 帮助桩
    只弹提示不发送）→ `0x2c3a`：先 `u8 status`，仅 status=1 再跟
    `{u8 unused,u32 morale,u16 attackAdd,u16 hpAdd}`；2..6 为错误文案。
  - `0x2c43 cs_hron_fight {u8 slot 1..3}`（`TK_NodeHuaRong` 与 `TK_EventManager`
    双注册；UI 三个关卡按钮/自动战斗选择对应 `dungeonID1/2/3`）→ `0x2c44` 先
    `u8 result`；result=1 时 `u16（未用） + TK_NetStructFight::sc_fight_request
    + sc_fight_reward`，由 `FUN_01ec6ab8` 读取并把 `sc_fight_reward` 首字段
    覆盖为当前 `huarong_dungeon.addMorale`、设 `sc_fight+0x1c=6` 后决定
    `TK_SceneGame::scene` 或自动战斗弹窗；result=2..7 仅弹错误文案；无
    `sc_fight_sore`。
  - `0x2c57 cs_hron_rank {}` → `0x2c58 {u16 bestScore,u16 rank}`；另有无请求
    推送 `0x2c4d sc_hron_stop {u16 bestScore,u16 rank}`，`TK_NodeHuaRong`
    按同形刷新并置标志。
  - `0x2c60 cs_hron_open_time {}` → `0x2c61 {u32 beginTime,u8 star,u8 isSelected}`
    （6 字节）；`0x2c6f cs_hron_pass {}` → `0x2c70 {u8 vipNeed,u16 levelNeed}`
    （自动战斗 VIP/等级门槛，客户端两者满足其一即可解锁）。
  - `0x2c6a cs_hron_succ_reward {}` → `0x2c6b`：`protocol.yaml` 只登记 `u8`，
    实际 `TK_EventManager::sc_hron_succ_reward` 读 `u8 status`（0 清待领标记）；
    `TK_LayerHuarongReward::onServerMsgRecv` 在 status=0 后还继续读完整
    `TK_RewardData` 并弹奖励图标。请求本身无领取档位/索引参数（
    `setHRClickIndex` 仅在本地保存，未发送）。
  - `0x2c6d cs_hron_select {u8 difficulty 1..4}` → `0x2c6e {u8 status}`；
    status=1 置 `isSelected`，其余无文案。`protocol.yaml` 记 `0x2c6e`
    无字段而实际消费 u8，且 `TK_LayerHuaRong` 也注册该应答。
  - `0x2c71 cs_hron_reward_view {u8 star,u16 roundedLevel}`（`protocol.yaml`
    误记无请求参数、应答 `u8,u16,u16`）→ `0x2c72`：先 `u8 status`，仅
    status=1 时再 `u16（未用） + TK_RewardData`；`TK_NodeHuaRong::init` 与
    `TK_LayerHuarongReward::cs_hron_reward_view` 发 `u8 star` 和
    `(curDungeonNum/10+1)*10`，`TK_LayerHuarongReward::init` 发 `(curDungeonNum/10)*10`。
  - `0x2c73 cs_hron_sweep {}`：由 `TK_NodeHuaRong::onSweepClick` 内联写包
    （无命名 `cs_` 函数，未进 `protocol.yaml`/stub_report，服务端当前无注册）
    → `0x2c74`：先 `u8 status`；status=1 时
    `{u16 A,u16 morale,u16 count,count×TK_RewardData}`，客户端置
    `curDungeonNum=A-1`、置 `morale`、合并礼物并打开 `TK_LayerSweep`，随后
    再发 `0x2c71`；status=2/4 与 3/5 分别为两组错误文案；`protocol.jsonl`
    把 0x2c74 误判为 `<EXTERNAL>::sprintf` 空载荷。
  - 推送 `0x2c76 sc_hron_update_histroy {skip u8,u16 bestRank}`（无发送请求，
    `TK_EventManager` 更新 bestRank）；`0x2c4d` 同上无请求。stub_report 统计
    18 条记录中 `TK_EventManager` 11 条、`TK_LayerHuaRong` 3 条、
    `TK_LayerHuarongReward` 1 条、`TK_NodeHuaRong` 2 条、
    `PM_NodeHuaRongBuff` 1 条（两个 null cmd 帮助桩），去重后 12 个命令号；
    `0x2c73`、`0x2c2a`、`0x2c6e`、`0x2c74` 均未在 stub_report 中登记。
- 配表/数值缺口：
  - `xml/function_rule:44`（type 705）只有规则文本：每天 8:00–24:00 开放、4 个
    难度各含简单/普通/困难三关、每日 3 次挑战、每天自选难度后不可改、每 10 关
    发闯关奖励、勇气值 +10/+15/+20（失败 +60）、消耗勇气获得全体精灵生命/攻击
    鼓舞、最高通关 20 关解锁扫荡、每 10 关一区间且扫荡至前一区间第一关、
    扫荡勇气与物品按困难标准。无结构化开放时间、每日重置时刻、赛季/榜单结算。
  - `xml/huarong_dungeon` 共 192 行（ID 1..192）：`Name` 只有大道 64 行
    （`addMorale=10`）、小道 64 行（15）、险道 64 行（20），每 48 行为一个
    难度块（16 大道 + 16 小道 + 16 险道）×4 块；`dungeon_icon` 41 种取值
    全部能命中 `xml/general` 的 `gertypeid`，`boss_postion` 为 6 位占位掩码；
    **其余全部字段 `Number/activeneedpass/costenergy/maxtimes/coin/exprole/
    expgeneral/dropitem1/dropitem2` 在 192 行全为 0**。表只有图标、占位掩码、
    勇气值，没有敌人 ID/等级/技能/星级/阵容，也没有每关金币/经验/掉落。
  - 规模矛盾：规则、`huarong_pass_reward`（31 个阈值，10..300 每 10 一档，
    200 重复）、以及 `xml/titles` 6001..6025「深渊冒险家」（`needtype=6`，
    困难历史最高 30/50/.../290/300 共 25 档）都按最高 300 关设计，但
    `huarong_dungeon` 的 4×3×16 只提供 16 行/路径；缺 `(难度,curDungeonNum)
    → dungeonID1/2/3` 的映射或循环规则，且行内 `Number=0` 无任何关卡序号。
  - `huarong_pass_reward` 只有 `levelreward` 阈值，无奖励物品/数量/货币字段；
    `huarong_star_reward` 只有 4 个 `star`（1..4）各 rank 1..10 的 `gold`
    （10..500），只够做排行榜金币奖励，不含闯关/扫荡/成就物品奖励。
    `cs_hron_reward_view`、`cs_hron_succ_reward`、`0x2c74` 都要回完整
    `TK_RewardData`（coin/roleExp/gerExp/gold/reputation + item/ger 列表），
    服务端无任何表可推出这些字段；`TK_LayerHuarongReward::init` 还依赖
    `huarong_pass_reward` 的下一档提示，但具体领奖档位不由请求携带。
  - 勇气/鼓舞：`maxBuff` 由服务端在 `0x2c26/0x2c29` 下发但无配表；
    客户端 `PM_NodeHuaRongBuff::updateProgress` 仅硬编码 UI 试算（type 1/4 每
    10 勇气 +10% 攻击/生命，2/5 每 20 +25%，3/6 每 30 +45%），`cs_hron_buy`
    传 `{u8 type,u16 cost}` 由服务端校验；无鼓舞上限、初始值、次数/重置与
    服务端公式表。每日 3 次挑战来自规则文本，`challengeTimes` 扣减/恢复时刻
    无配置；`vipNeed/levelNeed`（自动战斗门槛）无表可查。
  - 跨玩家排行：`0x2c30/0x2c32` 需 10 名玩家 name/score/roleID，`0x2c58` 需
    bestScore+rank，`huarong_star_reward` 按 `star` 1..4 × rank 1..10 发金币；
    需按难度分开的当前榜/上期榜、同分排序、每日/赛季重置与结算发奖，单服
    单玩家无真实数据源；称号 25 档 `needtype=6` 也需困难最高关进度驱动。
- 服务端状态/schema 缺口：schema v86 无任何无尽深渊表/角色字段（每日难度与
  isSelected、curDungeonNum、各难度 bestScore/bestRank、morale/attackAdd/hpAdd/
  maxBuff、challengeTimes、lastFightResult、待领闯关奖励与已领档位、扫荡记录、
  当前/上期排行快照、战斗记录均未建模）；`include/pkq/world.hpp` /
  `src/repository.cpp` / `src/world.cpp` 无 hron 处理器，`stub_report` 的 12 条
  命令全部落在 generated stub（`src/generated_handlers.cpp:14012-14146、
  15259-15305、15752-15762`，注册 `18624-18634、18720-18723、18756`），且
  `0x2c73` 无 Register；`cs_hron_info` 桩不回包、`cs_hron_select` 桩不回
  `0x2c6e` 状态、`cs_hron_fight` 桩回 result=0 被客户端忽略。`vertical_slice`
  与 `persistence_check` 对 `hron/huarong` 零命中。13 个请求（含未登记 0x2c73）
  保留现状不写空 handler，登记入 §6 延期；无代码/schema 改动，基线维持
  `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。

---

## 4.53 暗影竞技场冻结（M54 A3 切片 42）

- 结论：功能名取 `xml/function_rule:788-795` 规则 10001 文本「暗影竞技场」；
  当前 `xml/functions` 与 `xml/courtmoudle` **没有任何入口配置**，客户端内部类
  `PM_ShadowPvpManager` / `PM_ShadowPvpMain` 与协议前缀 `cs_mirageRank_*` 仅
  内部命名，不作为公开名依据。12 个已登记请求命令全部未实现，按 M54 口径
  取证冻结并移入 §6，不写空 handler；无代码/schema 改动。
- 入口/客户端链路：`PM_ShadowPvpManager` 构造把 `state(this+0x18)` 置 2，
  `getIsFunctionOpen()` 返回 `state != 2`，即默认关闭；`initConfig` 直接 `return 1`
  不加载任何配表；`RegisterProto` 一次注册 12 个应答号
  `0x4dcc/0x4dce/0x4dd1/0x4dd3/0x4dd5/0x4dd7/0x4dda/0x4ddc/0x4dde/0x4de1/0x4de3/0x4de6`
  （`PM_ShadowPvpMain` 构造亦注册 `0x4dcc`），由 `TK_SceneLoading::initDataOnFrame`
  与单例构造触发；`PM_ShadowPvpMain::create` 在功能关闭时销毁自己并仅发
  `cs_mirageRank_info`，`tick` 用 `this+0x24` 的到期时间在
  `nextTime + 2 <= serverTime` 时重发 `cs_mirageRank_info`；主界面
  `gui_shadow_main_pvprp.ccbi` 按钮触发 `refresh/topRank/record/shop/task`
  等请求，规则按钮打开 `PM_LayerFunctionRule::create(0x2711)`（10001）。
  全仓未找到 `PM_ShadowPvpMain::create` 的外部调用点，`xml/functions` 819 新世界
  /204 竞技场/724 赛场/815 道馆竞技/817 跨服竞技/832 冠军排位赛均无暗影入口，
  `courtmoudle` type 724 赛场列表亦无暗影；`taskFunctionJump(0x385)` 打开的是
  `PM_LayerShadowTransMain`（幻影转化，规则 899/901/902），不是本玩法。
- 请求/应答（`protocol.yaml:7502-7601`，12 条均 1:1 请求+应答，应答号为
  请求号+1 但并非严格连续）：`0x4dcb cs_mirageRank_info`（请求空；应答
  `0x4dcc` 读 `{u8 state,u8,u32,u16,u32}`，再 `u16 count` 与
  `count×{u32 roleID,u8,u16 level,u32,u8,String roleName,u128,u16,u32,u32,u8}`，
  尾部 `u16,u16`）；`0x4dcd cs_mirageRank_topRank`（空请求；`0x4dce` 读
  `u16 count + count×同上 item`，无状态字节）；`0x4dd0 cs_mirageRank_buyTimes`
  （请求 `u8`；`0x4dd1` 读 `u8 status`，status=0 再读 `u8` 写 `this+0x19`
  并弹文案）；`0x4dd2 cs_mirageRank_refresh`（空请求；`0x4dd3` 读 `u8 status`，
  status=0 时读 `u16 count + count×item` 后弹文案，status=1 仅弹文案）；
  `0x4dd4 cs_mirageRank_fight`（请求 `u32`；`0x4dd5` 读 `u8 status`，
  status=0 时依次读完整 `TK_NetStructFight::sc_fight_request` + `u32`（写
  `this+0x1c`）+ `u32`（低 16 位写 `this+0x20`）+ `TK_NetStructFight::sc_fight_reward`，
  构造 `p_result_ranking` 并进入 `TK_SceneGame::setResult/setReward`，
  status 1..4 仅弹文案；`protocol.yaml` 只记 `u8,u32,u32`，与真实帧不符）；
  `0x4dd6 cs_mirageRank_task`（空请求；`0x4dd7` 读 `u16 count +
  count×{u16 id,u8 textType,u8 timeType,u32 args,u32 needNum,u32 alreadyNum,
  u8 state,PM_RewardInfo::Read}`，`protocol.yaml` 漏掉 `PM_RewardInfo` 负载）；
  `0x4dd9 cs_mirageRank_drawTask`（客户端 `cs_mirageRank_drawTask(ushort)` 实际
  只写命令号不写参数，`protocol.yaml` 记 `u16` 请求有误；`0x4dda` 读
  `u8 status`，0/1 弹文案）；`0x4ddb cs_mirageRank_reddot`（空请求；`0x4ddc`
  `sc_mirageRank_reddot` 空实现，无字段）；`0x4ddd cs_mirageRank_shop`
  （空请求；`0x4dde` 空实现，无字段）；`0x4de0 cs_mirageRank_buy`
  （请求 `u16,u16`；`0x4de1` 空实现，无字段）；`0x4de2 cs_mirageRank_record`
  （空请求；`0x4de3` 读 `u16 count + count×{u32 roleID/String roleName,
  u8 isattack,u8 iswin,u16 score}`）；`0x4de5 cs_mirageRank_showRank`
  （空请求；`0x4de6` 空实现，无字段）。客户端 `p_mirageRank` 模型字段为
  roleID/roleName/serverID/level/vip/fightPower/head/title/male/rank/score，
  `p_mirageRank_record` 为 roleName/isattack/iswin/score/time，`p_mirageRank_task`
  为 id/textType/timeType/args/needNum/alreadyNum/state/rewardList。
- 配表/数值缺口：规则 10001（`function_rule:788-795`）仅文本：新世界竞技场只能
  上阵幻影精灵；按积分排名，胜加积分、败扣积分、被挑战也会得失积分，分差越大
  积分变化越大；每次挑战得暗影水晶（胜更多），用于竞技商店兑换；前 1000 名有
  每日 20:00 排名奖励，发奖前 10 分钟停止挑战并进入结算；排行榜上限 5000；
  14 天一个周期，最后一天 20 点结算后停止挑战，22 点关闭重置，24 点开新一期并
  清空所有玩家数据及暗影水晶；奖章组合提供技能加成。当前 `xml/mirage/` 只有
  `mirage_expend` 4 行（gGerRank 1..4 → 22057/22058，needCount 2/2/10/10），
  由 `PM_GerChangeManager` 作为幻影转化消耗加载，与本玩法无关；`item/item:13453`
  有 30020「暗影水晶」Type 19 文本。缺排名奖励表、任务列表与 `PM_RewardInfo`
  内容、竞技商店商品/价格/货币、挑战与刷新次数/恢复/购买成本、积分增减公式、
  初始分与匹配刷新池、每日 20 点与 14 天赛季时钟、奖励领取状态及跨玩家防守阵容。
- 服务端/冻结结论：schema v86 无任何 shadow/mirageRank 表或角色字段，
  `src/repository.cpp` 仅已有与本玩法无关的 `role_mirage_team` 幻影队伍表；
  12 条命令全部落在 `src/generated_handlers.cpp:10879-11046`（注册
  `18399-18410`）为 generated stub，`cs_mirageRank_info` 固定全零、`record/
  topRank/task` 固定空列表、`fight` 桩形状错误，`vertical_slice`/
  `persistence_check` 对 `mirageRank/ShadowPvp` 零命中。缺入口配置、核心数值配表
  与跨玩家排名/防守/赛季状态，单服单玩家无法形成“进入→刷新对手→战斗→积分→
  领奖/商店”的真实闭环；12 条保留现状并移入 §6，不写空 handler。基线维持
  `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。

---

## 4.54 跨服公会战与公会副本冻结（M54 A3 切片 43）

- 结论：当前 `xml/functions:16` type 405「跨服公会战」（规则 405 文本称
  「最强公会赛」）与 `xml/functions:22` type 408「公会副本」对应的 17 个已登记
  请求命令（`TK_UnionWarDataManager` 10 条 + `TK_UnionChapterData` 7 条）全部
  未实现。两组入口配置与协议线序基本可还原，但前者依赖 ≥20 人公会、跨服匹配
  与整套赛季/战斗/排行状态，后者要求公会≥2 级（服务端公会等级恒为 1 且无升级
  链路）且缺 Boss 血量/阵容/奖励/次数与共享副本状态；按 M54 口径取证冻结并
  移入 §6，不写空 handler；无代码/schema 改动。
- 入口/客户端链路：两项均不在 `xml/courtmoudle`（该表仅 `courtmoudle:48`
  type 406 公会商店），而是挂在公会主面板 `TK_LayerUnionMain::init`
  （`gui_main_union.ccbi`）内的 `TK_NodeUnionWarEntry` /
  `TK_NodeUnionChapterEntry` 子节点；`PM_UnionFunctionInterface` 对应
  `getFunctionType = 0x193`（403 公会），节点分别按 `queryFunctionItemByType(0x195)`
  = 405 与 `0x198` = 408 检查 30 级门槛。`TK_NodeUnionChapterEntry::onEntranceClicked`
  还要求 `PM_FamilyInfo::hasUnion` 且 `getLevel() >= 2`，否则提示；当前服务端
  `Guild.level` 只有默认 1、`world.cpp` 没有任何提升公会等级的写入路径，因此
  公会副本入口在现有服务端数据下直接不可进入。跨服公会战节点在
  `TK_NodeUnionWarEntry::onEntranceClicked` 先发 `cs_family_fight_info` 与
  `cs_familyfight_get_fighter`，由 `TK_NodeUnionWarEntry::onServerMsgRecv` 按
  `preBeginTime/preEndTime/randomEndTime/battleTime/resultTime` 五段时间进入
  报名/等待/开战/结算/结果界面，并在 `isSign` 时发 `cs_family_fight_result`；
  规则 405 要求成员数 ≥20、会长/副会长报名、挑选 20 人参赛、跨服随机匹配。
- 请求/应答——公会副本（`protocol.yaml:11690-11751`，7 条）：
  - `0x35a0 cs_familyfight_instance_open_state`（空请求）→ `0x35a1`：
    `u16 count + count×{u32 chapterID,u32 status}` + `u32 attackTimes` +
    `u32 buyPrice` + `u32 buyPriceTimes` + `u32 buyLeftTimes` +
    `u32 currentChapterID` + `u8 haveReward`。
  - `0x35a3 cs_familyfight_instance_boss_info`（空请求）→ `0x35a4`：
    `u32 chapterID` + `u16 count + count×{u32 bossIndex,u64 maxHP,u64 curHP}`
    （`protocol.yaml` 只记 `u32,u16`，缺 Boss 血量行）。
  - `0x35a6 cs_familyfight_attack_boss {u32 bossIndex}` → `0x35a7 {u8 status}`
    （1 扣次数，2..6 对应 50000092..95 等提示）。
  - `0x35a8 cs_familyfight_select_instance {u32 chapterID}` → `0x35a9 {u8 status}`
    （1 更新当前副本并提示 50000096，2..4 提示 50000097..99）。
  - `0x35aa cs_familyfight_instance_reward_info`（空请求）→ `0x35ab`：
    `u8 state` + `u16 count + count×{String name,u32 index,TK_RewardData,u8 isopen}`
    + `TK_RewardData extraReward` + `u16 count2 +
    count2×{u32 roleID,String roleName,u32 killNum,u64 damage}`
    （`protocol.yaml` 只记 `u8,u16,u16`，形状严重不符）。
  - `0x35ac cs_familyfight_instance_get_reward`：客户端函数接收两个 u32 但
    实际只写入了第二个（`onExrewardClick` 传 `(0,1000)`，`onOpenClick` 传
    `(chapterID,index)`，线上请求实际是单个 `u32` 奖励下标，
    `protocol.yaml` 记两个 `unsigned int` 有误）→ `0x35ad {u8 status}`，
    status=1 时再附 `family_instance_reward{String,u32,TK_RewardData,u8}`；
    2..6 为错误提示。（`protocol.yaml` 只记 `u8`，缺成功奖励体。）
  - `0x35af cs_familyfight_bug_attack_time {u8 count}`（函数名沿用客户端
    “bug” 拼写，语义为购买攻打次数）→ `0x35b0 {u8 status}`，status=1 时
    再读 `u32 attackTimes`；2..4 为提示。
- 请求/应答——跨服公会战（`protocol.yaml:12084-12175`，10 条）：
  - `0x3585 cs_family_fight_info`（空请求）→ `0x3586`：`u8 status`；
    status=1 后依次 `u16`（未消费的占位字段）、`u8 state`、`u8 isSign`、
    `u16 signNeedNum`、`u16 period`、`u32 preBeginTime`、`u32 preEndTime`、
    `u32 randomEndTime`、`u32 battleTime`、`u32 resultTime`、
    `u32 scoreCount`、`u16 getStars`、`u16 attackTimes`、
    `u16 attackTimesUsed`、`u16 defendTimes`、`u16 defendTimesUsed`、
    `u32 nowRank`（写入 u16）、`u16 winScore`、`u16 eqScore`、
    `u16 loseScore`；status 2/3/4 为 20000164/65/66 提示。
  - `0x3587 cs_family_fight_sign`：客户端实际请求为 `u16 count +
    count×u32 roleID` 参赛名单（`protocol.yaml` 记空请求有误）→ `0x3588 {u8 status}`
    （1 置 isSign，其余清空本地选择，status<4 另有文案）。
  - `0x358c cs_family_fighter_info`（空请求）→ `0x358d`：`u8 status`；
    status=1 后左右两侧各一组 `u16 count + count×{u32 familyID,u32 serverID,
    String familyName,u32 star,u32 worldRank,u16 fighterCount +
    fighterCount×{u32 roleID,String roleName,u8 familyTitle,u8 isJoinWar,
    u8 attackTimes,u8 defineTimes,u8 roleStar,u32 head,u8 title,u8 isMale,
    u16 level,u128 fighterPower}}`；`protocol.yaml` 扁平列表只覆盖每侧
    1 个 union + 1 个 fighter，未体现两层循环；status 2..5 为
    20000167..170 提示。
  - `0x358e cs_family_fight_attack {u32 serverID,u32 familyID,u32 roleID}`
    → `0x358f`：客户端 `TK_LayerUnionFightDetail::onServerMsgRecv` 读
    `u8 status`，status=1 后继续读 `u64`、`u8` 与完整
    `TK_NetStructFight::sc_fight_request` 并进入 `TK_SceneGame`
    （`protocol.yaml` 只记 `u8`，缺战斗体；管理器自身的 `sc_family_fight_attack`
    只消费 status 后弹提示/忽略）。
  - `0x3590 cs_family_fight_result`（空请求）→ `0x3591`：`u8 status`；
    status=1 后 `u16 count + count×{u8 fightResult,u16 winStar,u16 emStar,
    u32 nowRank,u32 oldRank,u32 enemyServerID,String enemyName}`；
    status=6 为 20000171，其余状态为 20000172 起文案。
  - `0x3593 cs_family_get_fight_record_list`（空请求）→ `0x3594`：读
    `u8 status`，status=1 后 `u16 count + count×record`；`record` 为
    `{u8 winStar,u8 result,String,String,String,u64 recordUID,u32 attackRoleID,
    u32 defenderRoleID}`（`protocol.yaml` 只记 `u8`，缺列表）。
  - `0x3597 cs_family_fight_replay {u64 recordUID}`（`protocol.yaml` 记
    `unsigned long` 未区分位宽）→ `0x3598`：直接是完整
    `TK_NetStructFight::sc_fight_request` 回放帧并进入 `TK_SceneGame`
    （`protocol.yaml` 记空响应有误）。
  - `0x3599 cs_familyfighte_get_fighter_history {u32 roleID}`（空响应字段）：
    客户端把期待应答号仍设为 `0x3599`（与请求同号），而管理器实际注册
    `0x359a`，由 `TK_LayerUnionWarMain::onServerMsgRecv` 消费
    `u16 count + count×record`；管理器 `sc_familyfighte_get_fighter_history`
    为空实现。该响应当前未进 `protocol.yaml` 应答侧。
  - `0x35b2 cs_familyfight_get_fighter`（空请求）→ `0x35b3`：
    `u16 count + count×u32 roleID` 已选参战名单（`protocol.yaml` 只记
    `u16,u32` 单项）。
  - `0x35b4 cs_familyfight_select_fighter`：客户端实际请求为 `u16 count +
    count×u32 roleID`（`protocol.yaml` 记空请求有误）→ `0x35b5 {u8 status}`
    （1..3 提示）。
  - 另有未登记推送/应答：`0x359a` 历史战绩列表（`u16 count + count×record`）、
    `0x359c {u8 isSign}`，以及 `0x359b` 战况更新
    `{u32 roleID,u32 targetRoleID,u8 flag,u16 starDelta}`（第二 u32 匹配
    当前战斗目标时，`TK_LayerUnionFightDetail` 还会续读一条 `record`；
    `TK_UnionWarDataManager::sc_familyfight_update_star_info` 同时更新参战者
    roleStar 与 defineTimes）。
- 配表/数值缺口：`xml/union/union_dungeon` 仅 40 个副本 × 8 个 boss 行 =
  320 行、101 个不重复 boss id，字段只有 `id/boss_name/boss_ico1/description`
  （描述为“哈哈哈N”“啦啦啦N”占位），无 Boss 血量/等级/阵容/技能与本关奖励；
  `TK_UnionChapterConfig::init` 只加载这一张表，`TK_UnionChapterData` 构造只
  注册 7 个应答、不加载任何奖励/次数/价格表；`xml/union/union_level_exp` 有
  1..8 级经验阈值但服务端没有公会经验/升级实现（`Guild.level` 恒 1），
  `xml/union/unionwar_report_richbox` 只是战报富文本 id 映射，被
  `TK_UnionWarDataManager::initReord` 加载；规则 405 仅文本（每 2 天一轮、
  开服第 3 天 12:00-24:00 报名、次日 8:00-24:00 战斗、公会 ≥20 人、会长/副
  会长选 20 名参战者、初始 1000 分、按夺星差计分），规则 408 仅文本（会长/
  副会长指定目标跨天生效、副本顺序解锁、8 个精英关卡、每人每日固定攻打次数
  可钻石购买、通关后享副本宝藏、新成员也可领当日奖励）。缺公会副本 Boss HP/
  数值/奖励内容/宝藏奖励、每日次数与购买价格/上限/重置、目标选择与副本状态
  机，以及跨服公会战的匹配/五段时间配置/参战 20 人与资格/积分与星级结算/
  跨服对手阵容/战报回放/排行与奖励表。
- 服务端/冻结结论：schema v86 有 `guild`/`guild_member` 与 `role.union_coin`
  （以及公会创建/加入/踢人/膜拜等基础命令），但没有公会等级成长、公会副本
  共享状态（当前/已选副本、Boss 血量/伤害榜/每日领取）或公会战赛季/匹配/
  参战名单/战报，也没有 `union_dungeon` 之外的相关配表加载。17 条命令全部落在
  `src/generated_handlers.cpp:16907-16987`（公会副本 7 条，注册
  `18836-18842`）与 `17384-17544`（跨服公会战 10 条，注册 `18878-18887`），
  均为 generated stub；其中 `instance_get_reward` 桩按 2 个 u32 读请求与真实
  单 u32 线序不符，`boss_info`/`reward_info`/`attack`/`replay`/`fight_record_
  list`/`fighter_info` 均缺核心列表或战斗体。`vertical_slice`/
  `persistence_check` 对 `familyfight/unionchapter/unionwar` 零命中。
  公会副本受客户端公会 ≥2 级门槛（服务端恒 1 级）与缺失配表/共享状态阻断，
  跨服公会战受 ≥20 人公会与跨服匹配/赛季状态阻断，均无法在单服单玩家形成
  真实闭环；17 条保留现状并移入 §6，不写空 handler。基线维持
  `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。

---

## 4.55 异星战场冻结（M54 A3 切片 44）

- 结论：当前 `xml/functions:81` type 207「异星战场」（`courtmoudle:8`
  入口节点 `obj_entrance_worldking.ccbi`，规则 207 文本）对应客户端
  `PM_WorldKingInterface`（`getFunctionType = 0xcf = 207`，内部模型/界面类
  `PM_WorldKing*`/`PM_LayerWorldKing*`）的 19 个已登记请求命令全部未实现。
  该玩法依赖多玩家/跨战区战榜（随机初始排名、挑战换位、失败掉末位、血量继承、
  15 秒保护、连胜/击败/战场三榜、连胜竞猜及每 7 天一轮的赛季结算），且缺
  战榜/阵容快照/次数与重置成本/竞猜/赛季时钟等核心配表与服务端状态；按 M54
  口径取证冻结并移入 §6，不写空 handler；无代码/schema 改动。
- 入口/客户端链路：`xml/functions:81` type 207 名称「异星战场」，门槛
  50 级 / VIP6，图标 `btn_index1_06.png`，引导
  `ccbfiles/gui_guide_worldking`；`courtmoudle:8` type 207 同名，解锁 50 级；
  `xml/function_rule` 207 仅规则文本。`PM_WorldKingInterface` 构造时
  `direction(+0x60)=2`，`allowShow() = 1`，`createEntryDialog()` 创建
  `PM_NodeWorldWarEntry`，`createFunctionDialog()` 需通过
  `queryFunctionItemByType(0xcf)` 与角色等级 ≥ 功能配置 50 级检查；
  `onEntryClicked` 只检查 `PM_WorldKingConfigure::getLimitLevel`
  （来自 `xml/worldekill.xml`，值为 40 级，与 functions 的 50 级不一致），
  通过后设 direction=2 并发 `cs_alien_info`；VIP6 门槛在报名界
  `PM_LayerWorldKingJoin::onSignClicked` 通过
  `PM_WorldKingSignInfo::getNeedVipLevel/getNeedLevel` 检查。
  `PM_WorldKingConfigure` 只加载 `xml/worldekill`：根节点 level=40/vip=6/Rule，
  20 条 Title 按 kill 10..1000 给名称与 kill_reward/stop_reward（50000..600000，
  每档递增），无活动时间/战榜/次数/竞猜表。`xml/reward` 有 1 个
  `<reward function_type="207" reward_type="2">` 块，含「战场榜/击败榜/连胜榜」
  3 个 mark 共 48 条 rankreward；报名/主界面奖励按钮走
  `PM_LayerRankReward::create(0xcf)`；`description/email_content` 有 1103/1104
  防守结算邮件，`email_system` 有 1059..1064/1087 排名/押注/至尊杯通知邮件。
  `king_box` 由 `PM_SpriteKingInterface` 加载，`king_buff`/`kingsever_help_content`/
  `kingup_help_content` 属于其他 King 系列玩法，本模块未加载。
- 请求/应答——已登记 19 条命令（`protocol.yaml` 中归属
  `PM_WorldKingInterface`；另有 7 个 `cs_alien_finals_*` 包装方法 cmd 为空，
  实际转发 `PM_LastAlienWarDataManager`，其线上请求为
  `0x354f/0x3552/0x3554/0x3556/0x3558/0x355a/0x355c`，留给该 owner 单独取证）：
  - `0x3521 cs_alien_info`：客户端实际不写参数（`WorldKingDirection` 只存本地
    `this+0x60`；`protocol.yaml` 记请求参数但 generated 桩也未读）→ `0x3522`：
    `u8 isOpen/currentStatus` + `u32 endTimestamp` + `u8 groupID` +
    `u8 isSign` + `u8 leftTimes` + `readFightersOnly`（`u16 count +
    count×fighter`）+ `u32 resetTimestamp` + `u16 resetNeedGold` +
    `u8 totalTimes` + `u8 price` + `u16 groupNum`；`fighter` 为
    `{u32 roleID,u128 fightPower,u8 isMale,u8 title,u32 head,u16 level,
    String roleName,u32 rank,u16 serverID,u8 hpPercent,u32 canBeAtkTime,
    u16 killContinuousNum,u8 vip}`。`tick` 用 `endTimestamp` 显示倒计时，
    `sc_alien_info` 清消息后按 ignoreCount 或直接 `goMainLayer`
    （direction==0 时不进主界面）。
  - `0x3524 cs_alien_first_five {u16}` → `0x3525`：`u16 count +
    count×fighter`（`PM_WorldKingTopFive`；`protocol.yaml` 应答记空有误）。
  - `0x3527 cs_alien_kill_num_rank {u8,u8}` → `0x3528`：`u16 count +
    count×Fighter2`；Fighter2 为 `{u32 roleID,u128 fightPower,u8 isMale,
    u8 title,u32 head,u16 level,String roleName,u32 rank,u16 serverID,
    u16 killCount,u8 vip}`（`protocol.yaml` 应答记空；generated 桩连两个
    signed char 请求参数都未读取）。
  - `0x352a cs_alien_kill_continuous_rank {u8,u8}` → `0x352b`：
    `u16 count + count×Fighter3`；Fighter3 为 `{u32 roleID,u128 fightPower,
    u8 isMale,u8 title,u32 head,u16 level,String roleName,u32 rank,
    u16 serverID,u16 muiltKillCount,u8 isInContinuous,u8 vip}`。
  - `0x352d cs_alien_guess_info`（空请求）→ `0x352e`：
    `u32 guessCoin` + `u8 guessType` + `u32 oddNum` + `u32 evenNum` +
    `u16 count + count×u32`（`protocol.yaml` 应答记空有误）。
  - `0x352f cs_alien_guess {u32 roleID,u8}` → `0x3530 {u8 status}`
    （0 成功并更新竞猜币/选项/奇偶计数，1..5 错误提示；generated 桩漏读
    第二个 u8 参数）。
  - `0x3531 cs_alien_reset`（空请求）→ `0x3532`：`u8 status`；
    status==0 时续读 `u32 resetTimestamp` + `readFightersOnly`（`u16 count +
    count×fighter`）并刷新阵容，1..3 为错误提示（`protocol.yaml` 只记
    `u8,u32`，漏掉阵容列表；generated 桩同样漏掉）。
  - `0x3533 cs_alien_fight {u32 roleID,u16}` → `0x3534`：`u8 status`；
    status==1 时再读 `u16`（非 0 时读完整 `TK_NetStructFight::sc_fight_request`
    + `u16 newRank` + `u32` + `readFightersOnly` + `u16` + `u16`，随后按新排名
    提示并进入 `TK_SceneGame`）；其他状态 2..17 映射错误文案。`protocol.yaml`
    只记 `u8,u16,u16,u32,u16,u16`，漏战斗体与阵容列表。
  - `0x3535 cs_alien_sign`（空请求）→ `0x3536 {u8 status}`（0 成功置
    isSign=1，1..4 错误提示）。
  - `0x3537 cs_alien_self_record {u8,u8}` → `0x3538`：`u16 count +
    count×{u8 atkOrDef,u8 isWin,String enemyName,u16 newRank,u64 replayUID,
    u32 timestamp}`（`protocol.yaml` 应答记空；generated 桩未读请求参数）。
  - `0x3539 cs_alien_record {u8,u8}` → `0x353a`：`u16 count +
    count×Record2Data`；Record2Data 为 `{u8 type,u8 winIsAtk,String atkName,
    String defName,u16 muiltKillCount,u16 killCount,u64 replayUID,
    u32 timestamp}` 后接 `readRewardsOnly`：两个奖励列表，各
    `u16 count + count×{u16 id,u32 count}`（`protocol.yaml` 记空，漏字符串与
    奖励列表）。
  - `0x353e cs_alien_self_fight_replay {u64}` → `0x353f`：完整
    `TK_NetStructFight::sc_fight_request` 回放帧（记录页以 type=10 打开
    `TK_SceneGame`）；`0x3540 cs_alien_fight_replay {u64}` → `0x3541`：
    同样完整回放帧（type=9）；`protocol.yaml` 均记空响应有误。
  - `0x3543 cs_alien_leave`（空请求）：客户端发送后无响应号（退出主/报名
    界面时发送），generated 桩无输出。
  - `0x3545 cs_alien_view_other {u32 roleID}` → `0x3546`：连续两次
    `TK_DataTeamCompare::read(false)` + 两次 `readPosList`；每次 team compare
    为 `{u32 roleID,String roleName,u16 level,u128 fightPower,u16 count +
    count×GerData::copyData}`，每次 posList 为 `u16 count +
    count×{u64 gerUID,u8 pos}`。`protocol.yaml` 只记扁平字段，完全未体现
    两组阵容/列表。
  - `0x3547 cs_alien_view_other_dtl {u32}`：`cs_alien_view_other_dtl` 设置
    应答号 0，未找到客户端登记的消费应答；generated 桩只读 u32 无输出。
  - `0x3548 cs_alien_buy_times {u8}` → `0x3549`：`u8 status`；status==0 时
    续读 `u8 leftTimes` 并刷新，1..3 错误提示。generated 桩漏读请求 u8，
    且无论状态固定写 `u8,u8`。
  - `0x354a cs_alien_active`（空请求）→ `0x354b {u8 status}`：更新
    currentStatus/isOpen/toCloseFlag；status==1 时清空
    `PM_LastAlienWarDataManager`，status==3 置其状态 1。
  - `0x355f cs_alien_self_rank`（空请求）→ `0x3560`：`u8 isSign` +
    `u32 continuousRank` + `u32 killNumRank`。
  - 未登记推送/应答（客户端已注册但不在 `protocol.yaml` 请求表）：
    `0x3523` 报名信息 `{u8 needVipLevel,u16 needLevel,u8 isSign,
    u32 signEndTimestamp}`；`0x353d` 次数刷新 `{u8 leftTimes,
    u32 restoreTimes}`；`0x3542` 新战榜列表（`readFightersOnly`：
    `u16 count + count×fighter`）；`0x3544` 新个人战报红点（空负载，客户端
    newSelfRecord 自增）。
- 配表/数值缺口：规则 207 仅文本：报名需 50 级 + VIP6；每 7 天开启一次，
  第 6 天各战区战场排名/连胜榜/胜利榜前 3 名进入至尊杯大决赛（规则 702）；
  入场随机战榜排名并保存当前队伍阵容；战胜高排名顶替其排名、战败方掉到末位；
  胜方剩余血量继承到下一场、获金币奖励、双方 15 秒保护；入场后不可改阵容，
  除非战术重置（回满血量并同步最新阵容）；连胜记录；结束后按击败排名发钻石、
  连胜排名发金币、战榜排名发徽章邮件；连胜竞猜 23:50 截止。已有配表仅上述
  `xml/worldekill`（level/vip/rule + 20 档 kill 称号奖励）与 `xml/reward`
  type 207 单个 reward_type=2（3 榜 48 条排名奖励）及邮件文本。缺赛季开启/
  关闭时钟与周期配置、战区/分组与初始随机排名池、战榜容量与分页/刷新规则、
  阵容快照与血量继承/保护时间状态、战术重置消耗与时间戳、挑战/购买/恢复次数
  与价格上限、连胜与击败榜统计口径、猜币押注选项/赔率/限额/结算、至尊杯
  资格同步与竞猜配置，以及榜单数据与跨玩家防守阵容来源。
- 服务端/冻结结论：schema v86 无 worldking/alien 任何表、角色字段或活动
  状态，`world.cpp`/`repository.cpp` 无该玩法入口与持久化；19 条命令全部落在
  `src/generated_handlers.cpp:12299-12503`（注册 `18503-18521`）为 generated
  stub：`cs_alien_info` 桩无任何应答字段，`fight/reset/view_other` 桩线序与
  真实客户端不符，`buy_times/guess/kill_*rank/record/self_record` 桩漏读
  signed char 参数。`vertical_slice` / `persistence_check` 对
  `alien/worldking` 零命中。该玩法必须多玩家上榜/挑战/防守、15 秒保护与
  每周赛季重置，并依赖跨战区排名和至尊杯/竞猜，单服单玩家无法形成真实闭环；
  19 条保留现状并移入 §6，不写空 handler。基线维持
  `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。

---

## 4.56 华丽大赛旧实现 `PM_PerfectRaceInterface` 取证冻结（M54 A3 切片 45）

- 结论：当前配置 `xml/functions:82` / `xml/courtmoudle:7` type 208「华丽大赛」
  （45 级）对应的现役入口类是 `PM_LayerKingRaceInterface`（`getFunctionType()=0xd0`，
  协议前缀 `cs_race2_*`），已在 M54 A3 切片 20 冻结余量 7 条（`M18_GROWTH.md`
  §4.23），M36 另保留 `0x3481/0x3485/0x348b/0x3496` 四组基础帧。本轮取证对象
  `PM_PerfectRaceInterface` 是同一玩法更早的一套并行实现（协议前缀 `cs_race_*`），
  在现役客户端中**从未实例化、不可达**：`PM_FunctionManager::init` 对 type 0xd0
  只 `operator_new(0xf0)` + `PM_FunctionOperator::insertFunction(..., 0xd0,
  PM_LayerKingRaceInterface)`，全仓反编译代码没有任何 `PM_PerfectRaceInterface`
  构造调用点；`PM_LayerCourtMain::OnPerfectRaceClick`、
  `PM_RefreshManager::functionPerfectRace`、`TK_Layerkingrule::regestRaceInfo`、
  `PM_LayerCourtMain::regestRaceInfo` 都只按 0xd0 查询/动态转换
  `PM_LayerKingRaceInterface` 并注册 `0x3482`。旧实现的 `createEntryDialog` /
  `createFunctionDialog` / `createApplyDialog` / 各分组与战绩/竞猜层
  （`PM_LayerPerfectRace*`、`PM_PerfectRaceEntrance`、`PM_LayerGroup*`、
  `PM_LayerFinalHistoryRecord`、`PM_LayerFinalRecordLive`、`PM_LayerRaceGuess`、
  `PM_LayerSelfRaceRecord`）虽仍按 `PM_PerfectRaceInterface::typeinfo` 取数据源，
  但只能由这套未实例化接口的 create 方法打开，同样不可达。

- 旧协议面（`protocol.yaml:6465` 起，12 条已登记 + 2 条 `cmd: null`）：
  - `0x3464 cs_race_info`（空）→ `0x3465 sc_race_info`：`u8 step`（1=报名
    面板，其它=主面板）、`u32 timestamp`、`u16 count + count×PM_RacePos{u32
    roleId,String roleName,u8 isMale,u8 title,u32 head,u8 pos}`、`String
    kingName`、`u32`、`u8`、`u8 autoSign`；旧 `sc_race_info` 同时置 `+0x48`
    ready 标志。
  - `0x3460 cs_race_fight_list {u8 index}` → `0x3461`：`u8 index(1..8)` +
    `u16 count + count×PM_RaceFighter{u32 roleId,String name,u128 fightPower,
    u16 level,u8 isMale,u8 title,u32 head,u8 vip}`。
  - `0x345c cs_race_history {u8,u8,u16,u16}` → `0x345d`：
    `u8 step,u8 group` + `u16 count + count×PM_RaceRecord`（`String
    atkName,String defName,u16 n+n×u64 replayUID,u32,u32,u128,u128,u8×6,
    u32,u32,u16 m+m×u8`）；`0x3469 cs_race_pos_history {u8 pos}` → `0x346a`
    为带 pos 的 `PM_RaceRecordWithPos`；`0x3473 cs_race_self_record`（空）→
    `0x3474` `u16 count + count×PM_RaceRecord`。
  - `0x3462 cs_race_sign`（空）→ `0x3463 {u8 status}`（0 成功置 `+0x2a`
    isSign，其它错误文案）；`0x346d cs_race_is_open`（空）→ `0x346e
    {u8 isOpen}`。
  - `0x3475 cs_race_guess_info`（空）→ `0x3476`：`u32,u32,u16 count +
    count×u32`（`protocol.yaml` 漏尾部列表）；`0x3477 cs_race_guess` 客户端
    实际按 `{u32 param_2,u32 param_1}` 发送 → `0x3478 {u8 status}`（0..5
    文案）。
  - `0x345e cs_race_replay {u64}` → `0x345f`；`0x3466 cs_race_enter` /
    `0x3467 cs_race_leave` 无真实配对响应；`cs_race_auto_sign` /
    `cs_race_auto_unsign` 的 `cmd` 为 null 且客户端函数体为空，`sc_race_auto_*`
    只消费 `u8 status` 改 `+0x3d autoSign`。
- 配表与状态缺口：现役与旧实现共用 `xml/race` 帮助文案、`function_rule` 208
  规则（两者互相矛盾，见 §4.23）与 `reward` function_type=208 七档排名/参与
  奖励及 `email_system` 1051-1058/1137/1142-1149 文案；缺任何机读赛程/赛区/
  分组/淘汰榜/竞猜赔率/取消价格/邮件物品数量配置，schema v86 无赛季、报名、
  对阵、竞猜、战报或领奖状态。
- 冻结结论：旧 `PM_PerfectRaceInterface` 为现役客户端不可达的历史并行实现，
  12 条已登记 `cs_race_*`（外加 2 条 null cmd）全部保留 generated stub，
  不写空 handler、不做无意义接线；与切片 20 的 `PM_LayerKingRaceInterface`
  余量冻结合并登记到 §6。无代码/schema 改动；基线维持 `vertical_slice` 577 /
  `persistence_check` 543 / `stub_report --no-log` 401 implemented + 855
  stubs（仍 v86）。

---

## 4.57 3V3 积分赛余量冻结（M54 A3 切片 46）

- 入口与可达性：`xml/functions:80` / `xml/courtmoudle:6` 的 type 206
  「3v3」/「3V3」入口为 45 级（vip 1）；客户端入口类
  `PM_3v3MatchInterface`（`getFunctionType()=0xce`、`allowShow()=1`）由
  `PM_FunctionManager` 创建。切片 18 已冻结三条展示查询
  (`0x34bd→0x34c0`/push `0x34be`、`0x34c6→0x34c7`、`0x34c9→0x34ca`)；本轮
  余量 7 条均在当前 UI 中有真实触发点：
  - `0x34c1 cs_team_refresh{u8 type}` ← `PM_3v3MatchMain::selfRefresh`
    (type=1 己方) / `otherRefresh` (type=2 对方)，由免费/付费刷新按钮调用；
    付费按钮仅客户端检查 `getGold()+getGoldBoune()>1` 后即发送；
  - `0x34c3 cs_team_fight`（空请求）← `PM_3v3MatchMain::onFightClicked` 在
    `TK_RoleData::getTeamPkTimes()!=0` 时发送，否则 `toShowBuy`→
    `goBuyEnergy` 发 `cs_role_buy_energy(type=8)`；客户端等 `0x34c4` 战果，
    另有失败推送 `0x34d2`（status 1..4）；
  - `0x34cc cs_team_self_record`（空）← 页签 3 `onPage3Clicked`（10 秒节流）
    → `0x34cd`；
  - `0x34cf cs_team_move{u8 from,u8 to}` ← `ccTouchEnded`→`moveOver`
    （1-based 顺位）→ `0x34d0`；
  - `0x34d3 cs_team_fight_replay` / `0x34d5 cs_team_self_fight_replay` ←
    `PM_3v3ReportUnit::onReplayClicked`（他人战报指针 `+0x220` 走前者，自己
    战报 `+0x218` 走后者），请求实际线序 `u16 idCount + idCount×u64`；
  - `0x34db cs_team_new_status`（空）← `PM_3v3MatchInterface::onLoadingScene`、
    `PM_NodeEntranceIndexUnit::onResetWnd`、`PM_RefreshManager::function3v3`
    与入口/面板刷新，期望 `0x34dc`。
  客户端 `PM_3v3MatchInterface` 构造时注册应答 0x34be/34c0/34c2/34c4/34c7/
  34ca/34cd/34d0/34d1/34d2/34d4/34d6/34dc；`PM_3v3MatchMain` 也注册
  0x34dc/34be/34c0/34c2/34c4/34c7/34ca/34cd/34d0/3b67/277a。
- 应答线序（按反编译 SerBuffer reader，不采用 protocol.yaml）：
  - `0x34c2 sc_team_refresh`：`u8 listType`(1=己方/2=对方), `u8 status`
    (0 成功，1/2 只弹通用文案), `u16 count + count×PM_3v3MatchMember{u32
    roleID,u128 fightPower,u8 sex,u8 title,u32 head,u16 level,string name,
    u8 vip}`；仅 status=0 且 count>0 时替换接口 `+0x30`(type1)/`+0x38`
    (type2) 队列并在 MatchData 刷新剩余次数减 1。`protocol.yaml` 只记
    `u8,u8,u16` 漏掉成员行。
  - `0x34c4 sc_team_fight_result`：`PM_3v3GainResult` =
    `u8 isWin,u32 addCoin,u32 addExp,u32 addScore,u32 oldRank,u32 newRank,
    u8 refreshSelf,u8 refreshOther`；随后依次
    `u16 + n×PM_3v3MatchMember2`（=PM_3v3MatchMember + `u8 isDead`）、
    第二份 `u16 + n×PM_3v3MatchMember2`、
    `u16 + n×TK_NetStructFight::sc_fight_request`（客户端置 `sc_fight+0x1c=0xb`）、
    `u16 + n×PM_3v3MatchMember`（己方 `+0x30`）、
    `u16 + n×PM_3v3MatchMember`（对方 `+0x38`）；更新 MatchData
    `selfRank=newRank`、`selfScore+=addScore`、两个刷新计数，并
    `PM_GroupPvpFightScene::scene(fights,GainResult,第一份Member2,第二份Member2)`；
    结算层 `PM_Layer3v3MatchResult` 消费 isWin/oldRank/newRank/addExp/addCoin/
    addScore。`protocol.yaml` 对 0x34c3 的 response_fields 为空。
  - `0x34cd sc_team_self_record`：`u16 count + count×PM_3v3Record`，
    `PM_3v3Record` read 顺序 `u32 time,u8 isWin,u32 addExp,u32 addCoin,
    u32 addScore,u16 selfNameCount+strings,u16 otherNameCount+strings,
    u16 replayCount+replayCount×u64`；存入接口 `+0x48`，回放 id 列表是
    `0x34d5` 的请求参数。
  - `0x34d4 sc_team_fight_replay` / `0x34d6 sc_team_self_fight_replay`：
    `u8 status`（1 成功，2 文案）；status=1 时依次
    `u16 + n×sc_fight_request`（`sc_fight+0x1c=0xb`）、
    `u16 + n×PM_3v3MatchMember2`、`u16 + n×PM_3v3MatchMember2`，再
    `PM_GroupPvpFightScene::scene(fights,nullptr,第一份Member2,第二份Member2)`。
    `protocol.yaml` 的响应仅折叠为 `u8,u16,u16,u16`，请求类型误记为
    `std::vector<unsigned long,...>`（实际 `u16 count + count×u64`）。
  - `0x34dc`（cs_team_new_status 应答）：`u8 status` 写入接口 `+0x58`
    开局/关闭标志；`0x34d0` 为 `u8 status`（0 时 `PM_3v3MatchMain::sc_team_move`
    才交换己方 `+0x30` 队列中 `+0x31c/+0x318` 选中的两个 1-based 位置，1/2
    弹文案）；`0x34d1 sc_team_pk_not_open` 读 `u16` 到接口 `+0x5a`（构造初值
    1，未发现 3v3 类内消费者）；`0x34d2 sc_team_fight_error` 读 `u8` 1..4
    弹文案。
- 配表取证（含对切片 18 的补充/更正）：
  - `xml/3v3Match` 仍仅 3 个 Pileum、11 个 Background、3 个 Order 图片资源；
  - `xml/function_rule` type 206 只有中文规则文本（45 级、开放 2 天休 1
    天、初始 15 次每小时回 1 且可钻石购买、KOF 残血继承、胜方金币经验、每
    击败 1 人 +1 积分、赛季末按排名邮件发徽章、战前可拖拽出战顺序），没有
    可机读的赛季 epoch/开放窗口、匹配池/3 人组队与 KOF 阵容规则、积分→排名、
    金币经验公式、刷新/购买价格与次数、每日/赛季结算状态；
  - `xml/reward` **确有** `function_type="206" reward_type="1"
    main_title="排名奖励"` 共 16 档 rankreward（第1..9名、10～20、21～40、
    41～70、71～100、101～150、151～200、201～10000），每档 4 个物品
    `20006/20039/20147/20148`（第1名 100000/12/50/50，末档 2500/1/2/2）；
    但无赛季发奖触发、积分排名口径、每胜金币/经验/积分表、购买价格/一次
    购买次数与邮件附件映射；
  - `xml/role_vip_config` 只有 `pvpteampkmax`（VIP0..35 = 0/3/5/…/35）
    购买上限；`xml/email_system` tid 1071 仅标题「3V3积分赛排名奖励」与
    `@(0)@` 排名、`@(1)@` 积分占位文案；
  - `xml/union/union_technology` 有 101 行（108000..108100，level 0..100）
    「掠夺能手」`<Addbuff Type="8" Value="0" Next="150">` 数值阶梯
    （0→150→…→15000，步长 150）与材料 20006（30000..324000），描述
    「增加3V3积分赛的金币产出」；服务端尚无 type 8 加成解析或 3v3 金币公式，
    切片 18 记为“仅文字描述”需以本处更正；
  - `xml/commonconfig` 与其余表无 3v3 赛季/匹配/排行/战报状态表。
- 服务端现状缺口：schema v86 无 3v3 赛季、积分、排名、队伍、战报、回放、
  刷新/购买次数或待发排名奖励表/列；`World::WriteRoleInfo` 的 `role_info`
  字段 48/49/50（setTeamPkTimes/setTeamPkBuyTimes/setNextTeamPkTime）恒 0；
  `0x27b1 cs_role_teampktimes_info` 仍是 generated stub，`0x27b0
  sc_role_update_teamPkTimes` 无推送源；`cs_role_buy_energy` 仅特判 type 7，
  3v3 的 type 8 会落入体力购买并走 `role_buyenergy` 价格表。余量 7 条 handler
  全部为 generated stub（`src/generated_handlers.cpp:487-588` 中除切片 18 的
  3 条外，注册 `17632-17641`）；`vertical_slice.py` / `persistence_check.py`
  仅覆盖无关的 `TK_TeamData` 0x34d7/0x34d9 查看他人队伍，对 3v3 零命中。
- 冻结结论：余量 7 条均绑定跨玩家 3v3 积分赛的赛季时钟、3 人/KOF 匹配与
  阵容、战报/回放和付费刷新/购买；在单机单账号、无赛季与匹配/战报存储且缺
  以上配表的情况下，只能返回空表或伪造战斗/排名，无法形成真实可验收闭环。
  7 条保留 generated stub、不写空 handler，与切片 18 的 3 条展示查询合并
  登记到 `M54_CLOSURE_SCOPE.md` §6 延期；无代码/schema 改动，基线维持
  `vertical_slice` 577 / `persistence_check` 543 / `stub_report --no-log`
  401 implemented + 855 stubs（仍 v86）。


---

## 4.58 领域大师赛（道馆竞技）冻结（M54 A3 切片 47）

- 入口与可达性：当前配置 `xml/courtmoudle:11` type **815**「道馆竞技」
  （sprite `obj_entrance_8rankspvp.ccbi`，`unlocklv="80"`）与
  `xml/function_rule:92` functionType **815**「领域大师赛」；`xml/functions`
  无 815 行。客户端 `PM_LayerCourtMain::OnPVP8RanksClick` 查询 0x32f，
  `PM_NodeEntranceIndexUnit::checkWarning` 也按 0x32f 取
  `PM_PVP8RanksManager`；`PM_FunctionManager::init.c:329-334` 为 0x32f 实例化
  匿名接口（vtable/typeinfo 为 `PM_PVP8RanksInterface`，`getFunctionType=0x32f`）。
  `PM_PVP8RanksInterface::onEntryClicked` 进入面板时发 `cs_dojangrank_info`
  与 `cs_dojangrank_replay_list`。须与 type **813** 道馆（`PM_DojangInterface`
  / `PM_DojangManager`、`xml/functions:68`、`dojangchapter.xml`、服务端
  `dojang_clear/dojang_daily`）、type **817** 跨服竞技场
  （`PM_WorldPVP8RanksInterface` / `PM_WorldPVP8RanksManager`，
  `xml/courtmoudle:12`）以及切片 17 的 `PM_MapHallsManager` 联盟大赛道馆
  区分，三者/四者协议与配表互不通用。
- 本轮 owner `PM_PVP8RanksManager` 共 10 条已登记命令（均已注册 generated
  stub，`src/generated_handlers.cpp:9027-9155`，注册 `18263-18272`），9 条在
  现役 UI 有真实触发点，1 条死协议：
  - `0x413d cs_dojangrank_info → 0x413e sc_dojangrank_info`（空请求）：
    `PM_PVP8RanksInterface::onEntryClicked`、`TK_SceneLoading::initDataOnFrame`、
    `TK_SceneMain::onDiffentDay`、`sc_dojangrank_fight` 成功/刷新路径调用。
    应答 `u32 fightTimes (mgr+0x18), u32 buyCost (+0x1c),
    u32 alreadyBuyTimes (+0x2c), u32 canBuyTimes (+0x28)`，与 protocol.yaml
    的 4×UINT32 一致。
  - `0x413f cs_dojangrank_rank(rankType:u32) → 0x4140`：`PM_LayerPVP8RanksMain::init`
    发 `rank(1)`，`onSelectRank` 按领域页签发对应 1..8；`sc_dojangrank_fight`
    失败刷新也发 `rank(+0x24)`。应答 `u32 rankType(currentIndex +0x24),
    p_dojangrank_rank self, u16 count + count×p_dojangrank_rank`（客户端循环
    最多读 15 行，管理器 list 固定 15×0x40；`protocol.yaml` 仅记
    `UINT32,UINT16` 漏掉 self 与成员行；服务端须把 count 限制在 15 以内）。
  - `0x4141 cs_dojangrank_buy(count:u32) → 0x4142`：`PM_LayerPVP8RanksMain::
    onConfirmBuy` 经 `PM_LayerBuyChance` 发购买数量。应答 `u32 status`；仅
    status==1 追加 `u32 buyCost, u32 alreadyBuyTimes, u32 canBuyTimes`，
    客户端以 manager+0x9e0（上次请求数量）累加 fightTimes 并弹 21000073；
    status==2 只弹 10000127、无后续字段。protocol.yaml 写成固定 4×UINT32，
    会误读 status!=1 帧。
  - `0x4144 cs_dojangrank_save_pos(u32,u32) → 0x4145`：客户端静态 callers=0
    （全仓仅方法自身定义），无 UI 入口；请求写 2×u32，而应答 reader
    `sc_dojangrank_save_pos` 读取并丢弃 3×u32，请求/应答列数也不自洽，属死协议。
  - `0x4146 cs_dojangrank_select_ger_type(rankType:u32,selectKey:u32) → 0x4147`：
    `PM_LayerPVP8RanksSelectGer::onConfirmSelect`（type 0x32f 分支）发送；
    选宠列表 `onResetWnd` 按 `GerTemplete::getEnchantType()==rankType`（1..8）
    过滤本人精灵，条目 key=`(gerTypeID或skinID)<<8 | 品质`，`setCurrentType`
    记录条目 +0x1c8 后提交。应答 `u32 rankType(忽略), u32 selectKey,
    u32 status`；status==1 才写 manager +0x20/+0x68 并遍历 rank 列表把本人
    行的 +0x38 改为 selectKey。
  - `0x4148 cs_dojangrank_fight(rankType:u32, targetRoleID:u32, targetRank:u32)
    → 0x4149`：`PM_NodePVP8RanksUnit::onChallengeClick` 发送当前领域页签、
    目标行 roleID（行 +0）、目标行 rank（行 +0x34）；按钮可按性由
    `TK_DataPVPManager::canFight(selfRank,targetRank)` 决定（自排名 ≤6 可挑
    前 6 除自己；7..15 只能挑比自己高 1..5 名；>15 只能挑 rank>10），规则
    硬编码在客户端且 `onBattleConfigClick` 只是 query 功能 type 306「队形」，
    与 `save_pos` 无关。应答 `u8 flag`：flag==1 依次为 `p_dojangrank_rank self,
    u16 count + count×p_dojangrank_rank`（cap 15）、`u16`（被丢弃）、
    `TK_NetStructFight::sc_fight_request`（`+0x1c` 由客户端改为 2/0x1c）、
    `PM_RewardInfo`，随后客户端推战斗场景并立即发 info+replay_list；
    flag==2 弹 21200007+领域文案 `1100001<rankType>`；flag==3 弹 21200006 并
    重发 `cs_dojangrank_rank(currentIndex)`；无其他分支。protocol.yaml 仅记
    `UINT8,UINT16,UINT16`，完全漏掉战斗与奖励帧。
  - `0x414a cs_dojangrank_replay_list() → 0x414b`：入口与主面板战报按钮
    `onEnterReport` 调用。应答 `u16 count + count×p_pvp8ranks_replay_info`，
    客户端最多读 30 条、按 +0x20 timestamp 降序（replaycompare），但排序
    终点用 header count（若 count>30 会越界）；每条 = `p_pvp_replay_info`
    `{string attackerName, string defenderName, u16 attackerRank, u16
    defenderRank, u64 replayUID, u32 timestamp}` + `u32 rankType(1..8)` +
    `u32 result(0/1/2)`；UI 以 firstName==自己判断攻守并取 301..307 战报文案，
    result==1 才带名次参数（攻方用 +0x10，守方用 +0x12）。protocol.yaml 仅记
    `UINT16`。
  - `0x414c cs_dojangrank_replay_detail(replayUID:u64) → 0x414d`：
    `PM_NodePVP8RanksReplayUnit::onReportClick` 与 `TK_SceneGame::rePlay`
    发送。应答 `u8 status`；status==2 仅弹通用文案；否则（其余值）读 `u16`
    （丢弃）再读 `sc_fight_request`，客户端按 manager+0x43c 已选回放下标取
    本地 replayList 的双方名/时间推 `TK_SceneGame`（下标越界或 >30 则丢弃）。
    protocol.yaml 仅记 `UINT8,UINT16`。
  - `0x414f cs_dojangrank_view_other(targetRoleID:u32,rankType:u32) → 0x4150`：
    `PM_NodePVP8RanksUnit::onClickRoleClick` 发送。应答为
    `TK_DataTeamCompare::read(true)` 流（玩家信息+阵容/精灵行），客户端推
    `TK_SceneTeamCompare(scene,2)`；protocol.yaml 只折叠成一行扁平字段，不能
    按它实现。
  - `0x4151 cs_dojangrank_self_rank() → 0x4152`：`PM_LayerPVP8RanksMain::
    onRewardClick` 与 `PM_LayerWorldPVP8RanksMain::init` 调用。应答 `u16
    count + count×u32 rank`（按领域 1..8 顺序，客户端最多读 8 个、存
    +0xa3c..，`getSelfRankByRankType` 越界返回 0）；protocol.yaml 仅记 1 项。
  - 行结构 `p_dojangrank_rank`（0x40）：`u32 roleID, u128 fightPower, u8 sex,
    u8 title, u32 head, u16 level, string name, u8 vip, u32 rank, u32
    selectGerType`；`sc_dojangrank_rank` 读入 self 与列表并同步
    manager+0x20=+0x68（保存领域展示精灵 key），`sc_dojangrank_fight` 复用同
    结构。`getSelfRank` 取 self.rank，0 时按未上榜返回 1001（0x3e9）。
- 配表取证：
  - `xml/function_rule:91-92` type 815 仅中文规则：8 领域各一榜，只能挑战排名
    高于自己的玩家；8 领域对应 8 属性且领域内出战精灵属性须匹配；每次挑战
    耗 1 次、8 领域共享次数；每天 10 次免费、VIP2+ 可钻石买 30 次；胜负均给
    对应属性徽章（胜多败少）；每天 22:00 按各领域排名结算并邮件发奖；多领域
    上榜收多份。无任何机读的日重置/22:00 时区 epoch、战斗次数恢复、购买价格/
    次数上限、挑战名次范围、胜负徽章数值、邮件物品清单。
  - `xml/dojang_rank_reward`（`PM_PVP8RanksManager::initTemplate` 加载）有 8
    条 `<index type="1".."8">`，每领域给 `ico1=ui_profession_huizhang_0x.png`
    与 `ico2/ico3` 指向 `20007 金币`/`20008 钻石` 图标；另有 148 条 `<reward
    rank1 rank2 value1 value2 value3>` 覆盖 1..1000 名（第 1 名
    1000/200/200，第 981..1000 名 50/53/53）。XML **没有**把 `value1..3`
    绑定到物品 ID（尤其 ico1 只是徽章图标，不是物品 id），也没有结算触发/
    发放方式/领取记录；`getRewardCount` 支持 5 个 slot 但 XML 只有 3 个值。
  - `xml/item/item` 中有 8 个领域徽章物品两组：Type 19 `32058..32065`
    （飞翼/超能/岩石/格斗/水滴/烈焰/森林/雷电徽章）与 Type 90
    `32068..32075`（灰/蓝/桔/彩虹/粉红/金黄/深红/绿色徽章，图标复用
    32058..32065），描述均为「通过参与X领域大师赛获得，据说持有此徽章能提升
    训练师各项能力」，但 `effect=""`、无属性/使用效果，且无配表说明哪一组
    对应胜/负/排名奖励或每次数量，无法据表实现徽章发放与属性加成。
  - `xml/email_system:202` tid 1154「领域大赛奖励」为本地 8 领域名次占位
    邮件；1155..1162 为跨服竞技场 8 领域邮件（type 817）；`description/
    email_content` tid 301..307 是战报文案（覆盖上升/下降/不变），无 22:00
    或每日结算标题/附件配置。
  - `xml/role_vip_config` 无 815 购买次数/价格列（仅有普通 PVP 的
    `pvpteampkmax` 等），`xml/commonconfig` 与其他表无领域大师赛赛程/排行/
    回放/徽章数值配置。`xml/dojangchapter` 属 type 813 道馆（`PM_DojangManager`），
    与 815 无关。
- 服务端现状缺口：schema v86 无领域大师赛/道馆竞技任何表或 role 列；Role
  仅有普通竞技场 `pvp_rank/pvp_best_rank/pvp_day/pvp_used/pvp_point`（
  repository.cpp:473-502），`dojang_clear/dojang_daily`（repository.cpp:434-450）
  属 `PM_DojangManager` type 813 道馆副本，不可挪用。9 条有 UI 入口的命令
  均依赖跨玩家 8 领域排行榜、共享每日次数与购买扣钻、挑战名次校验与换位、
  战斗结果/回放存储、每日 22:00 邮件结算和多领域个人名次；单服单账号无其他
  玩家数据、无回放/结算和奖励绑定配表，只能返回空榜或编造战报/名次。10 条
  handler 全为 generated stub，`vertical_slice.py` / `persistence_check.py`
  零命中；`protocol.yaml` 多条响应字段缺失/失真（buy 条件帧、fight 的 3 种
  分支、replay_list/detail、view_other、self_rank），后续实现必须以本轮反编译
  线序为准。
- 冻结结论：`PM_PVP8RanksManager` 10 条全部保留 generated stub，不写空
  handler、不接线；连同 `0x4144` 死协议一并登记 `M54_CLOSURE_SCOPE.md` §6
  延期。无代码/schema 改动，基线维持 `vertical_slice` 577 /
  `persistence_check` 543 / `stub_report --no-log` 401 implemented + 855
  stubs（仍 v86）。下一候选为独立 owner `PM_WorldPVP8RanksManager`（type 817
  跨服竞技场，11 条 0x4165..0x417b，含 `world_eight_pvpranks_reward` 8 领域
  奖励/奖金池/月末排行与赛季时钟，需另行取证）。

## 4.59 跨服竞技场冻结（M54 A3 切片 48）

- 入口与可达性：当前配置 `xml/courtmoudle:12` type **817**「跨服竞技场」
  （sprite `obj_entrance_arena.ccbi`，`unlocklv="80"`）与
  `xml/function_rule:96` functionType **817**；`xml/functions` 无 817 行。
  `PM_FunctionManager::init.c:340` 为 0x331 实例化匿名接口
  `PM_WorldPVP8RanksInterface` / `PM_WorldPVP8RanksManager`；
  `PM_LayerCourtMain::OnWorldPVP8RanksClick` 查询 0x331，
  `PM_NodeEntranceIndexUnit::onDetailClicked` 分支 0x331，
  `checkWarning`/`onResetWnd` 用 `getActiveCount()` 控制红点/倒计时文案
  （`getActiveCount` 仅在 openState==2 时按 enterFlag 低 8 位累加各领域
  fightTimes），`TK_SceneLoading::initDataOnFrame` 预取 info。
  `PM_WorldPVP8RanksInterface::createEntryDialog` 返回 0，
  `createFunctionDialog` 创建 `PM_LayerWorldPVP8RanksMain`；`onEntryClicked`
  先发 `cs_dojangrank_world_info`，随即同步读取 `getOpenState()`（应答异步
  到达前仍为旧值；openState==0 分支按客户端硬编码 `tm_year == 0x75`（2017）
  且 season==1 弹 30001009，否则弹 30001015；openState==1 进入主面板，
  其余值 `replaceMainSceneSubLayer`）。须与 type 813 道馆、type 815 领域
  大师赛（`PM_PVP8RanksManager`）及切片 17 `PM_MapHallsManager` 区分，
  协议/配表互不通用。
- 本轮 owner `PM_WorldPVP8RanksManager` 共 11 条已登记命令（全部为 generated
  stub，`src/generated_handlers.cpp:12504-12663`，注册 `18522-18532`），
  客户端协议与 `protocol.yaml` 多处不一致，以下线序以反编译为准：
  - `0x4165 cs_dojangrank_world_info → 0x4166`（空请求）：入口
    `onEntryClicked`、`TK_SceneLoading::initDataOnFrame`、主面板 `SetTimeLabel`
    调用。应答 8 段：`u16 count + count×u32 fightTimes`（最多存 8 领域，
    mgr+0x330）、`u32 buyCost`（+0x390）、`u16 count + count×u32
    alreadyBuyTimes`（+0x370）、`u16 count + count×u32 canBuyTimes`
    （+0x350）、`u32 openState`（+0x39c）、`u32 nextOpenTime`（+0x3a4）、
    `u32 enterFlag`（位图 +0x3a0，`getTakePartIn` 取当前领域位）、`u32 season`
    （+0x3a8）。注意 alreadyBuyTimes 排在 canBuyTimes 前，且三次计数数组
    均按 `u16 count + count×u32`，不能按 protocol.yaml 简化。
  - `0x4167 cs_dojangrank_world_rank(currentIndex:u32, startRank:u32,
    pageSize:u32, rankMode:u32, reset:u32) → 0x4168`：主面板 `onResetWnd`
    按 tab 发 `(index,1,50,1,1)`（tab2 本区榜）、`(index,1,50,0,1)`（tab3
    跨服榜）、`(index,1,50,2,1)`（tab4 上期榜）；`scrollViewDidScroll` 分页
    复用同一命令。应答 `u32 currentIndex`、`p_dr_world_rank self`、`u16 count +
    count×p_dr_world_rank`；reset 标志（mgr+0x3d0）为 1 时先清空本地列表再
    追加，按 `worldSortCampare` 以行 rank（+0x34）排序。`p_dr_world_rank`
    （0x58）线序：`u32 roleID, u128 fightPower, u8 sex, u8 title, u32 head,
    u16 level, string name, u8 vip, u32 rank, u32 selectGerType, u32×3,
    u16 gerCount + gerCount×dr_ger_info`（客户端读入栈临时不落行，但线序
    必须完整消费）、尾部 `u32×4`。`protocol.yaml` 只记扁平 u32/u16，缺 self
    与行结构。
  - `0x4169 cs_dojangrank_world_buy(currentIndex:u32, count:u32) → 0x416a`：
    主面板 `onConfirmBuy` 发送，请求前写 mgr+0x398 并把数量暂存 +0x3cc。
    应答 `u32 status`；status==1 追加 `u32 index, u32 buyCost, u32
    alreadyBuyTimes, u32 canBuyTimes`，客户端把暂存 count 累加到
    fightTimes[index-1] 并弹 21000073；status==2 只弹 10000127、无后续字段。
    protocol.yaml 固定 5×u32，会误读 status!=1 帧。
  - `0x416c cs_dojangrank_world_refresh_enemy(index:u32, mode:u32) → 0x416d`：
    主面板 init/onReset（mode=0）与战斗刷新路径调用，发送时写 mgr+0x398
    并清 +0x434。应答 `u16 count + count×p_dr_world_rank`（敌人列表
    mgr+0x18）、`u32 refreshCost`（+0x3ac）、`p_dr_world_rank self`（+0x60）、
    `u32 status`（status==2 弹 50000061）。
  - `0x416e cs_dojangrank_world_select_ger_type(index:u32, selectKey:u32)
    → 0x416f`：`PM_LayerPVP8RanksSelectGer::onConfirmSelect` 的 type 0x331
    分支发送；选宠列表按领域过滤本人精灵并生成 selectKey。应答
    `u32 ignored, u32 selectKey, u32 status`；客户端丢弃第 1/3 项，把
    selectKey 写入 mgr+0x98（self.selectGerType）、若当前查看他人 roleID
    等于本人则同步 +0x108，并把 rank 列表所有本人行的 +0x38 改为 selectKey；
    无 status 提示分支。
  - `0x4170 cs_dojangrank_world_fight(index:u32, targetRoleID:u32,
    targetRank:u32) → 0x4171`：`PM_LayerWorldPVP8RanksDetail::onControlButton1`
    发送（本地面板先检查 `getFightTimes()!=0`，否则弹 10000138）；发送后
    在本地 enemy 列表匹配 targetRoleID/rank 快照到 mgr+0x3f0..0x420。应答
    `u8 flag`：flag==1 依次 `p_dr_world_rank self`、`u16 count + count×
    p_dr_world_rank`、`u16`（丢弃）、`TK_NetStructFight::sc_fight_request`
    （客户端把 +0x1c 改为 0x1d）、`PM_RewardInfo`，随后压入战斗场景，以
    sc_fight_request 结果字节设置 fightSuccess（非 0 时清 refreshCost），并
    把 fightTimes[index-1] 减 1；flag==2 弹 21200007+`1100001<index>`；
    flag==3 弹 21200006 并重发 refresh_enemy(index,0)；flag==5 弹 10000138；
    2/3/5 均无后续字段。protocol.yaml 完全漏掉战斗与奖励帧。
  - `0x4172 cs_dojangrank_world_replay_list(index:u32) → 0x4173`：
    `PM_LayerWorldPVP8RanksReport::init/onButtonClick1/onButtonClick2` 调用。
    应答 `u16 count + count×p_dr_dojang_replay_info`；客户端置 replayType=1
    并按 `worldReportCampare`（+0xb8 字段）排序。行结构 = 两个
    `p_dr_world_rank`（各 0x58）+ `u64 replayUID`（+0xb0）+ `u32 timestamp`
    （+0xb8）+ `u32 rankType`（+0xbc）+ `u32 result`（+0xc0）。
  - `0x4174 cs_dojangrank_world_replay_detail(replayUID:u64, replayType:u32)
    → 0x4175`：`PM_NodeWorldPVP8RanksReportUnit::onControlButton1` 与
    `TK_SceneGame::rePlay` 调用；请求第二项为 mgr+0x3c0 的 replayType
    （1=普通战报 / 2=top 战报）。应答 `u8 status`；status==2 仅弹通用文案；
    否则读 `u16`（丢弃）+ `sc_fight_request`，客户端按 replayUID 在缓存
    列表定位下标（mgr+0x430，越界或 >=31 则丢弃）并设置 +0x1c=7 后推
    `TK_SceneGame`。
  - `0x4177 cs_dojangrank_world_ger_view_other(roleID:u32, index:u32,
    rankMode:u32) → 0x4178`：`PM_NodeWorldPVP8RanksCard/Unit::onButtonClick1`
    发送；线序实际为 roleID、currentIndex、mgr+0x434（rankMode）。应答
    `p_dr_world_rank other`（+0xd0）+ `u16 count + count×dr_ger_info`
    （最多存 8 个，+0x128 起每项 0x10）。主面板收到后创建
    `PM_LayerWorldPVP8RanksDetail` 并按 `getEnemyFight()` 决定
    `setData(false/true)` 后清 enemyFight。
  - `0x4179 cs_dojangrank_world_self_rank() → 0x417a`：空请求。应答
    `u16 count + count×u32`（按领域顺序的本人排名，客户端先清 mgr+0xb8
    向量再读入）。
  - `0x417b cs_dojangrank_world_top_replay_list(index:u32) → 0x417c`：
    战报面板切换 top 页签调用（`PM_LayerWorldPVP8RanksReport::init/
    onButtonClick1/onButtonClick2`）。应答与 replay_list 同构，客户端置
    replayType=2。注意应答号是 **0x417c**（`RegisterProto`/`onServerMsgRecv`
    均注册 0x417c），不是 0x417b。
- 配表取证：
  - `xml/world_eight_pvpranks_reward`（`initTemplate` 加载）：根节点
    `reward_last_rank="100"`；8 条 `<rewardicon type=1..8>`（`icon1` 为
    8 领域徽章图标 `ui_profession_huizhang_07/04/01/05/02/03/06/08.png`，
    `icon2=ico_gold_0.png`、`icon3=""`，`airport=obj_megawar_aircraft11..18.ccbi`，
    `reward_itemid=20093..20100` 限时钥匙、`champion_reward_itemid=
    20085..20092` 永久钥匙）；85 条 `<accumulate rank1 rank2 value1 value2
    value3>` 覆盖 1..15000（每天累计奖金池，第 1 名 300000/30000/0，
    末档 30000/8000/0）；200 条 `<rewardpool rank1 rank2 precent>` 排名
    1..200（领域大师赛排名在奖金池里的万分占比，第 1 名 175=1.75%，第 200
    名 20）；85 条 `<reward>` 覆盖 1..15000（月末发的排行奖励，仅 value1
    非 0，第 1 名 20000，末档 4100）；注释掉的旧 rewardpool/reward 首行不参与
    解析。客户端 `getMinItemRewardRank()=100`，`getTopNItemReward(domain,
    slot)` 映射 slot1=champion 永久钥匙、slot<=100=reward 限时钥匙；
    `getRewardIcon` 提供 3 图/领域、`getRewardAirport` 提供 8 机型预览。
  - `xml/function_rule:96` type 817 仅中文规则：每月末按各区【领域大师赛】
    各领域前 20 名自动报名跨服竞技场对应领域；8 个领域相互独立（含奖励）；
    排名与奖金池挂钩（越靠前奖金池越高）；赛季结束时统计各区参赛玩家奖金池
    总数，把总奖励发给此时本区领域大师赛前 100 名；参赛者获得个人奖励；
    各领域第 1 名专属飞机、前 100 名该飞机 7 日使用权。无机读的赛季/月历
    epoch、开放/结算时刻、奖金池计算公式、发奖邮件附件物品与数量配置。
  - `xml/item/item`：20085..20092 为 Type 19 永久钥匙（泡泡神/阿波罗/
    K.OG/乌拉诺斯/逐风者/莫尼莫斯/遗迹/乌鲁鲁，描述“解锁飞行器”，只有对应
    属性训练师可用），20093..20100 为对应“(限时)”钥匙（描述“租借时间7天”），
    均 `effect=""`、`ComposeItemID=0`、`Stack=999999`；没有物品到飞机模板、
    租期到期或解锁效果的服务端字段/表映射，`airport` 仅为客户端 CCBI 预览。
  - `xml/email_system`：tid 1155..1162 为 8 领域【跨服竞技场排名奖励】、
    1163..1170 为 8 领域【跨服竞技场奖金池奖励/本区奖励】文案，仅含排名
    占位 `@(0)@`，无附件物品/数量字段；`role_vip_config` 无 817 列，
    `commonconfig` 无赛程/开放时间配置，客户端仅硬编码 2017+season1 提示分支。
- 服务端现状缺口：schema v86 无跨服竞技场/8 领域排名、次数、购买、奖金池、
  战报或赛季表/role 列；`world.cpp` 无 0x4165..0x417c 处理；`Role` 仅有普通
  竞技场 `pvp_rank/pvp_best_rank/pvp_day/pvp_used/pvp_point`，现有
  `dojang_clear/dojang_daily` 属 type 813 道馆，均不可挪用。11 条 handler
  全为 generated stub（`generated_handlers.cpp:12504-12663`，注册
  `18522-18532`）；`protocol.yaml:8701-8800` 对 info 8 段、rank 的 self+行、
  buy 条件帧、refresh_enemy、fight 多分支、replay_list/top_replay_list 行、
  replay_detail、ger_view_other、self_rank 多处缺失或失真，后续实现须以
  本轮反编译线序为准；`vertical_slice.py` / `persistence_check.py` 对这些
  命令零命中。
- 冻结结论：11 条均依赖跨服/跨玩家 8 领域排行榜与报名资格、共享次数与钻石
  购买、挑战换位、战斗结果/战报回放存储、月末奖金池累计与跨区结算发奖、
  8 领域个人名次及限时/永久飞机钥匙发放；单服单账号且无赛程/奖池公式/
  邮件附件/物品效果映射，只能返回空榜或伪造战报/结算，无法形成真实可验收
  闭环。11 条全部保留 generated stub、不写空 handler，登记
  `M54_CLOSURE_SCOPE.md` §6 延期；无代码/schema 改动，基线维持
  `vertical_slice` 577 / `persistence_check` 543 / `stub_report --no-log`
  401 implemented + 855 stubs（仍 v86）。下一候选为 `PM_LastAlienWarDataManager`
  （7 条，0x354f..0x355c）。

---

## 4.60 至尊杯（异星战场决赛）冻结（M54 A3 切片 49）

- 入口与可达性：`xml/functions:81` type **207**「异星战场」（50 级 / VIP6，
  `xml/courtmoudle:8` 同名入口 `unlocklv=50`）与 `xml/function_rule` 规则
  **207**（`function_rule:16`）、规则 **702**「至尊杯」（`function_rule:11`）
  共同描述异星战场每 7 天一轮、第 6 天诞生至尊杯决赛；`xml/functions` 与
  `xml/courtmoudle` 无 702 独立入口，决赛层挂在 207 客户端内的
  `PM_LayerWorldKingMain`。`PM_FunctionManager::init.c:292-294` 为 0xcf
  实例化 `PM_WorldKingInterface`，其构造在 `this+0x70` 创建并持有
  `PM_LastAlienWarDataManager`，同时为 7 个决赛应答
  `0x3550/0x3553/0x3555/0x3557/0x3559/0x355b/0x355d` 注册
  `PM_WorldKingInterface::onMsgDeliver`（0x3550 records / 0x3553 list /
  0x3555 guess / 0x3557 fight_replay / 0x3559 info / 0x355b stake_list /
  0x355d self_info）。`PM_LastAlienWar` 构造额外注册
  `0x3550/0x3553/0x3557/0x3559/0x355b`，`PM_LayerLastAlienGuess` 构造注册
  `0x3555`，`PM_LayerWorldKingMain::init` 在 `addLastWarLayer` 失败时注册
  `0x3559`。`PM_LayerWorldKingMain::addLastWarLayer` 读取
  `getCurrentStatus/getCurrentRound`，在 `(status>1 || (round==0 &&
  status==1))` 且 `PM_WorldKingInfo::getisOpen()==3` 时创建
  `PM_LastAlienWar`（`gui_main_playoff.ccbi`）；`PM_LastAlienWar::addTitle/
  setReplayBtn` 按 status 0..5 与 round 0/1 切换小组赛/淘汰赛与回放按钮；
  `onGroupClicked` 按分组发 `cs_alien_finals_list`/`cs_alien_finals_records`，
  `onRecordClicked` 发 `cs_alien_finals_records`，
  `onGuessClicked` 先试 `showGuessWnd`（查 map key=2 的列表）否则发
  `cs_alien_finals_stake_list`，`PM_LastAlienRecordDelegate::onRecrodRequest`
  发 `cs_alien_finals_fight_replay`。与切片 44 的 19 条异星战场资格赛命令
  共用 `PM_WorldKingInterface`/207 入口，但决赛状态与协议独立。
- 本轮 owner `PM_LastAlienWarDataManager` 共 7 条已登记命令（全部为
  generated stub，`src/generated_handlers.cpp:6933-7012`，注册
  `18114-18120`）；`protocol.yaml` 在 `PM_LastAlienWarDataManager`
  （4728-4788）与 `PM_WorldKingInterface`（8503-8562，`cmd:null`）两处重复
  登记同一批字段。反编译线序（`p_alien_finals_round_record`/
  `p_alien_finals_record`/`PM_RaceFighter::read`）如下，`protocol.yaml`
  只记录了列表头部、缺少行体：
  - `0x354f cs_alien_finals_records(type:u8, group:u8) → 0x3550
    sc_alien_finals_records`：调用点 `PM_LastAlienWar::onRecordClicked`、
    `onGroupClicked`。应答 `{u8 type, u8 group, u16 count,
    count×p_alien_finals_round_record}`；每条 round record =
    `{u8 round, u16 count, count×p_alien_finals_record}`，record =
    `{String atkName, u32 atkRoleID, String defName, u32 defRoleID,
    u8 isAtkWin, u64 replayUID}`。round==0 时读 1 个 u16（空数组标记）；
    round!=0 时先插入一条仅含 round 的占位 record，再读 u16 count；count==0
    时提示 40000063。客户端按 key=`type*10+group` 写入 `this+0x70` map（重复
    key 替换旧数组），`PM_LastAlienWar::onServerMsgRecv` 仅当回包 type/group
    匹配请求挂起值 `+0x3b0/+0x3b4` 才 `setRecordDataSource` 并打开战报层。
  - `0x3552 cs_alien_finals_list(type:u8, group:u8) → 0x3553
    sc_alien_finals_list`：调用点 `onGroupClicked`（发 `(1, group)`）、
    `sc_alien_finals_info` 预取。应答 `{u8 type, u8 group, u16 count,
    count×PM_RaceFighter}`；`PM_RaceFighter::read` =
    `{u32 roleID, String roleName, u128 fightPower, u16 roleLevel,
    u8 isMale, u8 title, u32 head, u8 vip}`（getter
    `getRoleId/getRoleName/getFightPower/getRoleLevel/getIsMale/getTitle/
    getHead/getVip` 确认），与 `PM_PerfectRaceInterface::sc_race_fight_list`
    复用同一 reader。key=`type*10+group`（group==0 时客户端取 `type` 单值），
    写入 `this+0x40` map；`onServerMsgRecv` 匹配挂起值 `+0x3a8/+0x3ac` 后
    `setPlayerDataSource(key)` 并打开 `PM_LayerGroupInfo`，标题文本 40000060。
  - `0x3554 cs_alien_finals_guess(roleID:u32, rank:u8) → 0x3555
    sc_alien_finals_guess`：唯一请求点 `PM_LayerLastAlienGuess::onBetClick`
    （要求已选玩家 1..8、押注档 1..3，roleID 取自选中 `PM_RaceFighter::
    getRoleId`，rank 取自 `this+0x244`）。应答仅 `{u8 status}`；客户端
    `PM_LastAlienWarDataManager::sc_alien_finals_guess` 读 status==0 时立即
    续发 `cs_alien_finals_self_info`；`PM_LayerLastAlienGuess::onMsgDeliver`
    也注册并消费 0x3555（读 UINT8 后清消息并取文本 `showMessage`，该 556B
    函数在 readable 中被 8B non-virtual thunk 覆盖，文本号映射未完全还原，
    不臆测分支）。
  - `0x3556 cs_alien_finals_fight_replay(replayUID:u64) → 0x3557
    sc_alien_finals_fight_replay`：调用点
    `PM_LastAlienRecordDelegate::onRecrodRequest`（战报条目回放）与
    `PM_LastAlienWar::setReplayBtn` 链路。应答无状态头，整帧即
    `TK_NetStructFight::sc_fight_request`；客户端写入战斗结构 `+0x20`
    回放代理、`+0x1c=7`、`+0x30=1`，`TK_SceneGame::scene` 推入战斗场景。
    `protocol.yaml` 的 `response_fields: []` 明显失真。
  - `0x3558 cs_alien_finals_info() → 0x3559 sc_alien_finals_info`：调用点
    `PM_LayerWorldKingMain::init/onMsgDeliver`、`PM_LastAlienWar` 刷新。应答
    `{u8 currentStatus(manager+0x30), u8 currentRound(+0x34),
    u32 currentRoundEndTime(+0x38)}`；客户端读后若 status>0 则发
    `cs_alien_finals_self_info`，并为旧 status+1..新 status-1 以及新轮次补发
    `cs_alien_finals_list(type, 0)` 预取（round==0 分支的反编译调用参数有
    丢失）；`PM_LayerWorldKingMain::onMsgDeliver` 收到 0x3559 后调
    `addLastWarLayer`。
  - `0x355a cs_alien_finals_stake_list() → 0x355b sc_alien_finals_stake_list`：
    调用点 `PM_LastAlienWar::onGuessClicked`（首次打开竞猜无缓存时）与
    `onServerMsgRecv`（0x355b 后 `showGuessWnd`）。应答
    `{u16 count(客户端最多消费 3), count×u32 coin}`，写入 manager
    `+0xb0/+0xb4/+0xb8` 三档押注额；`protocol.yaml` 只记
    `ReadUINT16,ReadUINT32` 漏掉循环。
  - `0x355c cs_alien_finals_self_info() → 0x355d sc_alien_finals_self_info`：
    由 `sc_alien_finals_info`、`sc_alien_finals_guess(status==0)` 及入口触发。
    应答 `{u32 selfGuessRoleID(+0x28), u8 selfGuessRank(+0x24, 须<4),
    u8 selfGroupID(+0x20, 须<9)}`；manager 构造时三者初值均为 0xffffffff。
    `showGuessWnd` 只有在 map key=2 列表存在且 `selfGuessRoleID!=0`、
    `selfGuessRank+1<4` 且 coin 列表非空时才打开竞猜层，并用
    `setGuessInfo(selfGuessRoleID, coin[selfGuessRank])` 锁定已选项。
- 配表/数值缺口：`xml/worldekill` 仅根节点 `level=40 vip=6 Rule` 与 20 档
  `<Title kill=10..1000 name kill_reward stop_reward>`（与 `functions` 207
  的 50 级门槛冲突）；`xml/reward` 有 207 `reward_type=2` 战场三榜 48 档
  （切片 44 已记）和 702 `reward_type=1`「排名奖励」4 档
  （第1名 21008×50+20007×200000+32142×5，第2名 21008×20+32142×4，
  第3～4名 21008×10+32142×3，第5～8名 21008×5+32142×2）；`xml/item/item`
  中 21008=天神礼盒(Type24)、20007=金币(Type19)、32142=时光魂石碎片
  (Type19)、20006=徽章、193=能源礼盒；`xml/email_system` 1080..1083 为
  至尊杯小组赛第一/四强/亚军/冠军奖励文案，1084 普天同庆、1085 冠军押注
  正确（2 倍徽章）、1086 押注错误（返还一半本金）、1087 战无不胜、
  1088 至尊天下，均只有 `@(0)@` 等占位、无附件物品/数量映射。
  `PM_WorldKingConfigure` 只加载 `worldekill`；`PM_LastAlienWarDataManager::
  read` 直接 `return 1`，无决赛专用配置/模板加载。缺：207 三榜（战场/连胜/
  胜利）前 3 名到 8 组至尊杯资格的映射与战区/分组规则、小组赛与淘汰赛的
  轮次/时长/开赛时刻/复活或对阵表、竞猜三档押注额与赔率/限额/税务、
  战报与回放存储、奖励邮件（1080..1088）与 702 排名档/物品的对应关系、
  `worldcup` 只是足球世界杯国家表（无关）。缺表使决赛无法在本地复算赛程、
  生成对手/小组、结算竞猜或发奖。
- 服务端/冻结结论：schema v86 无至尊杯/异星战场决赛任何表、角色列或状态
  （现有 `pvp_rank` 等为普通竞技场，`dojang_clear/dojang_daily` 属 type 813），
  `world.cpp`/`repository.cpp` 无 `0x354f..0x355d` 处理，协议层的 7 个
  handler 全部是 generated stub（`cs_alien_finals_guess` 未读 signed char
  参数，`cs_alien_finals_info` 固定写 `u8,u8,u32`，`list/records` 只写
  `u8,u8,u16` 缺行体，`stake_list` 只写 `u16,u32` 缺循环，`self_info`
  固定写 `u32,u8,u8`，`fight_replay` 仅打印 u64 无回放帧）；
  `vertical_slice`/`persistence_check` 对 7 个命令零命中。至尊杯依赖跨战区
  8 组小组赛/淘汰赛、跨玩家战报/竞猜/结算与异星战场每周三榜资格，单服单
  账号只能返回空列表或伪造战报/资格。7 条全部保留 generated stub、不写空
  handler，登记 `M54_CLOSURE_SCOPE.md` §6 延期；无代码/schema 改动，基线
  维持 `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。下一候选为
  `PM_LeagueContestManager`（13 条）。

---

## 4.61 联盟大赛冻结（M54 A3 切片 50）

- 入口与可达性：`xml/function_rule:310` functionType **857**「联盟大赛：排位赛」
  与 `:324` functionType **858**「联盟争霸战」是仅有的规则来源；`xml/functions`
  与 `xml/courtmoudle` 都没有 857/858 行。客户端入口是大地图动态事件 ID
  **0x358（856）**：`PM_LayerZoomBigMap::addClientEvent.c:123` 写入 eventID
  0x358，`dealDynamicEvent.c:101-103` 命中后调
  `PM_LeagueContestManager::tryShowFunction`；`addAllClientEventNode` 创建
  `PM_NodeLeagueContestEntrance`（`ccbfiles/obj_league_competition_entrance.ccbi`），
  其 `init` 发 `cs_leagueContest_info`，`onClick` 在 `+0x1dc<1 且 +0x1d8==0`
  时置位并调 `tryShowFunction`，否则沿父节点找 `PM_LayerZoomBigMap` 调
  `gotoTargetMoveID(+0x1dc)`；`onResetWnd` 按 `manager+0x18 < 0xc` 播放
  `"normal"` 否则 `"battle"`。`PM_LayerLeagueContestSign::onHallClick` 设
  `preFunctionId=0x358` 与 `ifAutoJump=1` 后发 `cs_leagueContest_hall`；
  `tryShowFunction` 先置 `+0x8c`，再按 `!isStageOver()` 且 stage!=2 时
  stage!=1 → `showFunction` / stage==1 → `cs_hall`，否则发 `cs_info`。
  `showFunction`（stage==1→`showHall`，stage==2→`PM_LayerLeagueContestSign`，
  其余→`PM_LayerLeagueContestPrepare`）与 `showHall` 均清理 tag 0x86/0x70
  弹层并挂到逻辑窗口 tag 0x65。`initConfig` 直接 `return 1`（无任何配表
  加载），构造只硬编码 `+0x3a=200`；`isOpen()` 恒返回 1；`isStageOver()` 用
  `+0x1c <= SocketClient::getServerTime()`。
- owner 归属与跨功能复用：`PM_LeagueContestManager` 单例构造注册全部 13 个
  应答 `0x5e8a/0x5e8d/0x5e8f/0x5e91/0x5e93/0x5e95/0x5e97/0x5e99/0x5e9b/
  0x5e9e/0x5ea2/0x5ea4/0x5ea6` 到 `onServerMsgRecv`。其中 `0x5ea3
  cs_exchange_info` / `0x5ea5 cs_exchange` 的状态存在本 manager 的
  `+0x95 isChangeOpen` 与 `+0x98 changeList`，但消费界面是冠军排位赛赛季
  `PM_LayerChampionPVPSeason`（`ccbfiles/obj_championPVP_season.ccbi`）与
  `PM_NodeChampionPVPSeasonChangeUnit`：二者也注册 `0x5ea4/0x5ea6`，
  `onChangeClick` 校验 `remain!=0` 且材料足够后发 `exchange(id,1)`，
  `onServerMsgRecv` 用 0x5ea6 的奖励尾段弹提示。`sc_*` 行体统一复用
  `PM_LeagueContestPlayer`（0x58 字节对象，无名字 getter 可还原，按读取偏移
  记录）：`{u16 rank(+0x18), String name(+0x20), u32 serverID(+0x28),
  u32 +0x2c, u8 sex(+0x30), u16 level(+0x32), u32 roleUID(+0x34),
  u128 fightPower(+0x38), u32 +0x48, u32 +0x4c}`；`+0x50` 是客户端自标
  （final 里 `+0x34 == RoleData::getUID()` 时置 1，rank 行固定置 1），不上线。
- 13 条请求/应答线序（全部为 generated stub，`src/generated_handlers.cpp:
  7268-7488`，注册 `18141-18153`；请求号与应答号不完全 `+1`）：
  - `0x5e89 cs_leagueContest_info() → 0x5e8a sc_info`：应答
    `{u8 stage_raw, u32 stageEnd(+0x1c), u32 +0x20, u32 +0x24,
    u8 prepPhase(+0x48), u8 scorePhase(+0x28)}`。stage_raw 解码：`raw<=0x8c`
    时 `stage=raw, sub=0`；`raw>0x8c` 时按 `(int8)raw+0x75` 拆成
    `stage=(((int8)raw+0x75)&1)+0x29` 与 `sub=((int8)raw+0x75)>>1`；
    `+0x94 = stage 或 sub 相对上次变化`。客户端分支：stage==1 大厅 / ==2
    报名 / 其余准备层；prepare/score 用 `+0x48` 的 0 或 >5 / 1..5 切按钮，
    `+0x28` 为 0/1 切积分按钮；`+0x20/+0x24` 是两个倒计时界；stage==11/12
    分别准备/开打排位，20..29/30..39/40..49 为馆长/天王/冠军争霸阶段，
    21/22、31/32、41/42 对应 master/tianwang/champion 图与 `%10` 的 1/2。
  - `0x5e8b cs_leagueContest_hall() → 0x5e8d sc_hall`（应答跳号，`0x5e8c`
    未注册）：应答 `{u16 count, count×player}` 写入 `+0x50`，按 rank 降序
    插入；`PM_LayerLeagueContestHall` 固定渲染 5 席（1 冠军 + 4 天王），
    用 `TK_ServerList::getServerListByID(+0x28)` 拼区服名、`u128 +0x38`
    战力；收到后 `+0x88--`，若 autoJump 则清 `+0x8c` 并 `showHall`。
  - `0x5e8e cs_leagueContest_score() → 0x5e8f sc_score`：应答
    `{u32 score(+0x2c), u32 cdEnd(+0x30), u16 +0x34, u16 +0x36,
    u16 +0x38, u16 count(客户端固定取 4), count×player}` 写入 `+0x58`；
    `PM_LayerLeagueContestScore` 显示 4 个对手节点、`+0x36/+0x38` 文本，
    `+0x38>=101` 时按 `value/10` 取
    `ui_league_competition_rankbattle_morescore_%d.png`；`+0x34` 是清 CD
    钻石数，`+0x30` 是下次可战时间（`onFightClick` 要求 serverTime > +0x30）。
  - `0x5e90 cs_leagueContest_score_fight(roleUID:u32) → 0x5e91
    sc_score_fight`：应答 `{u8 status, if 0: u32 scoreDelta(+0x2c 累加),
    u32 +0x30, u16 +0x36, u16 +0x38, TK_NetStructFight::sc_fight_request}`；
    status 0 时积分层把战斗结构 `+0x1c=0x1a` 推入 `TK_SceneGame::scene`，
    status 1..5 各弹提示；收到后 `+0x88--`。
  - `0x5e92 cs_leagueContest_score_refresh() → 0x5e93 sc_score_refresh`：
    应答 `{u8 status; status==0: u16 count+count×player}` 重建 `+0x58`，
    其他 status 弹提示。
  - `0x5e94 cs_leagueContest_score_clear() → 0x5e95 sc_score_clear`：
    请求侧要求 `+0x88==0` 否则直接返回，发送前 `+0x88++`；应答
    `{u8 status; status==0: u32 +0x30, u16 +0x34}`，否则弹提示；收到后
    `+0x88--`。
  - `0x5e96 cs_leagueContest_score_rank() → 0x5e97 sc_score_rank`：**无状态
    头**，直接 `player selfRow + u16 count + count×player`，selfRow 写入
    `+0x80`（客户端预置 self 标记 1），列表写 `+0x60`；积分层收到后开
    `PM_LayerLeagueContestRank`。
  - `0x5e98 cs_leagueContest_score_reward() → 0x5e99 sc_score_reward`：
    应答 `{u16 count, count×{u16 rankBegin(+0x18), u16 rankEnd(+0x1a),
    PM_RewardInfo}}` 写入 `+0x68`；`PM_LayerLeagueContestRank` 收到后开
    `PM_LayerLeagueContestReward`。
  - `0x5e9a cs_leagueContest_final() → 0x5e9b sc_final`：应答
    `{u8 stage_raw, u32 stageEnd(+0x1c), (u16 + 4×u8)×3 写 +0x3c/+0x40/
    +0x44, u16 count, count×player}`，玩家表写 `+0x70` 并设置 self 标记；
    `PM_LayerLeagueContestFinal` 渲染 13 条玩家（1 冠军+4 天王+8 馆长）、
    4 字节状态数组和阶段图，`onReplayClick` 发 replay 请求。
  - `0x5e9d cs_leagueContest_fight_record(u8 index) → 0x5e9e
    sc_fight_record`：manager 自己的 `sc_leagueContest_fight_record` 是 4
    字节空函数；真正解析在 `PM_LayerLeagueContestFinal::onServerMsgRecv`
    独立注册的 0x5e9e：`{u8 status; status!=0: TK_NetStructFight::
    sc_fight_request + String + String}`，读到后置 `+0x1c=7`、回放代理
    `+0x20=this/+0x28=onReplayCallBack` 并推战斗场景；回放结束回调重发
    `+0x500` 保存的 index。`protocol.yaml` 把它记成 `response_fields: []`。
  - `0x5e9f cs_leagueContest_season_rank() → 0x5ea2 sc_season_rank`（跳过
    0x5ea0/0x5ea1）：应答 `{u16 groupCount, groupCount×{u8 tier(+0x18),
    u16 playerCount, playerCount×player}}` 写入 `+0x78`，组内
    `sortPlayerArray`、组间 `sortSeasonArray` 排序；由
    `TK_SceneLoading::initDataOnFrame` 与 `PM_NodeBigZoomMapEntrance::onClick`
    预取。
  - `0x5ea3 cs_leagueContest_exchange_info() → 0x5ea4
    sc_exchange_info`：应答 `{u8 status(==0→isChangeOpen=true), u16 count,
    count×{u16 id(+0x18), u16 limit(+0x1c), u16 remain(+0x1a),
    String name(+0x20), PM_RewardInfo cost(+0x28),
    PM_RewardInfo reward(+0x30)}}` 写入 `+0x98`；`PM_NodeChampionPVPSeason
    ChangeUnit` 显示 `remain/limit` 并在材料足够时发 `exchange(id,1)`。
  - `0x5ea5 cs_leagueContest_exchange(id:u16, count:u16) → 0x5ea6
    sc_exchange`：manager 解 `{u8 status; status==0: u16 id, u16 count}` 并
    把对应行 `+0x1a` 减去 count；冠军赛季 UI 把同一应答继续解为
    `{u8 status; status==0: skip u16 id, skip u16 count, PM_RewardInfo
    reward}` 用于展示所得物品。`onServerMsgRecv` 反编译中 `0x5ea4` 分支
    无 `break` 直接落入 `0x5ea6` 解析，是客户端解析风险点，不应据此假设
    0x5ea4 响应后还跟 exchange 段。
- `protocol.yaml` 失真：5088-5200 把 13 条都记录成单行扁平字段列表，缺
  `sc_info` 的 status/阶段语义、`sc_hall/final/score` 的 count 循环行体、
  `sc_score_fight/sc_fight_record` 内嵌的 `sc_fight_request` 与尾部字符串、
  `sc_score_reward` 的 `PM_RewardInfo`、`sc_season_rank` 的两层循环、
  `sc_exchange_info` 的两个 `PM_RewardInfo`、`sc_exchange` 的奖励尾段，且
  `cs_fight_record` 的 `response_fields: []` 与真实 0x5e9e 帧矛盾；应答号
  `0x5e8d/0x5ea2` 的跳号也不体现在 yaml。
- 配表/数值缺口：857/858 只有 `function_rule` 长文本，没有
  `functions/courtmoudle` 专属行，也没有联盟大赛专用 XML 表；
  `PM_LeagueContestManager::initConfig` 返回 1，构造只写死 `+0x3a=200`。
  `xml/halls` 只有 8 条道馆展示行（ID/mapId/name/nameres/hallres/badge/...），
  已被切片 17 `PM_MapHallsManager` 冻结依赖；`xml/email_system` 仅
  1210 馆主每日、1211 馆员每日、1212 天王每日、1213 冠军每日、1214
  排位赛排名奖、1215 排位赛参与奖、1240 赛季排名奖文案（`@(0)@` 等
  占位，无附件物品/数量）。`xml/item/item` 有 20430 联盟金币(Type19)、
  20006 徽章、9231/9235..9241「联盟.*之心」头像框 8 件(Type19)，
  32068..32075 的 Type90 徽章描述属领域大师赛而非本赛；`xml/reward`
  仅有 function_type 208/207/206/405/702/703/726/730，没有 857/858
  的排位排名/参与/赛季排名/争霸赛奖励档。缺失数值：两周赛季与各阶段
  起止时刻/持续时长（仅有规则文本：排位 20:00 开 50 分钟、争霸战 10
  分钟、每阶段 3 分钟准备、冠军挑战每次 1 分钟）、stage 编码全表
  （客户端用 1/2/11/12/20..49 及 raw>0x8c 压缩子轮次）、初始 1000 分、
  4 个同分随机对手的匹配区间、胜 +100/败 0、3/6/10 连胜 ×1.5/×2/×3、
  1 分钟 CD 与钻石清 CD 价格、1000 名榜单与参与奖/赛季排名奖物品表、
  榜首 8 人晋级规则与争霸战 1 冠军+4 天王+8 馆长自动战斗胜负/换位/
  馆长候选逻辑、8 道馆占位与每日收益倍率（冠军 2 倍全馆、天王 1.5 倍
  全馆、馆长 2 倍本馆+1 倍全馆）及邮件结算、8 徽章激活映射、exchange
  商品清单/成本/奖励/限购/赛季开关、战报回放存储。`PM_LeagueContestManager`
  的跨服 2 周周期、1000 人积分榜、跨角色馆主/天王/冠军占位与每日收益
  依赖单服单账号无法成立。
- 服务端/冻结结论：schema v86 无联盟大赛/冠军赛季兑换任何表或角色列
  （`halls` 只作为切片 17 冻结项，`dojang_clear/dojang_daily` 属 type 813），
  `world.cpp`/`repository.cpp` 无 `0x5e89..0x5ea6` 处理，
  `vertical_slice.py`/`persistence_check.py` 零命中；13 个 handler 全部为
  generated stub。跨服排位赛+争霸战/跨角色 8 道馆占位/赛季兑换无法在本地
  形成真实状态、扣费、战斗与发奖闭环，13 条全部保留 generated stub、不写
  空 handler，登记 `M54_CLOSURE_SCOPE.md` §6 延期；无代码/schema 改动，基线
  维持 `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。下一候选为
  `PM_AlubsManager`（28 条）。

## 4.62 阿努比斯之门冻结（M54 A3 切片 51）

- 入口与定位：`xml/functions:23` type **726**「阿努比斯之门」（等级 30、VIP 1，
  `openlable/closelable=name_union_triple.png`）是公会主面板内的入口，不是独立
  场景系统；`TK_LayerUnionMain::init` 同时创建 `TK_NodeUnionWarEntry` /
  `TK_NodeUnionTechnology` / `PM_UnionShopEntrance` / `TK_NodeUnionChapterEntry` /
  `PM_NodeAblusEntry`，`PM_NodeAblusEntry` 继承 `TK_LayerWindow` 并加载
  `ccbfiles/obj_function_entrance.ccbi`，`TK_LayerUnionMain::updateUioninfo`
  以 `PM_FamilyInfo::getIsHasUnion` 与 `PM_FunctionOperator::queryFunctionByType`
  控制显示。`xml/function_rule:80` functionType 726（richText=1）给出完整规则：
  跨服三方公会战、每 2 天开启 1 轮、5 阶段（报名/匹配/等待/开战/结算）、首日
  0:00~24:00 报名、次日 20:30~21:00 开战、会长/副会长可报名且报名期内成员变化
  以截止时刻锁定、按公会等级/人数上限解锁不同数量浮空母舰、每舰 4 架飞机
  （1 驾驶舱 + 3 停泊位）、会长/副会长须手动编排阵型否则不能进场、三方争夺
  7 个传送门资源点、玩家脱离母舰驾驶自有飞机驯化资源精灵、率先达到 10000 资源
  获胜或 30 分钟内资源多者胜、精灵 3 状态（无人/即将被驯化/已被驯化）、1 个月
  1 赛季、公会内按击杀数排名、赛季中按公会表现给全服公会排名、每轮按贡献度
  结算奖励且未参战成员有基础荣誉/公会币。客户端内部类/协议前缀/美术资源名
  分别用 `PM_AlubsManager` / `familycross` / `union_triple`、`triple_*`，公开名
  按当前配置 726 记作「阿努比斯之门」。
- 配表与缺口：
  - `xml/reward:555-857` function_type **726** / reward_type **2**，含 3 个
    `<mark>`「全体奖励」「会长奖励」「副会长奖励」，每 mark 14 档排名共 42 档。
    全体奖励发 `20425 极光星尘` / `90 传奇材料盒` / `55 五星精华符文盒` /
    `20044 进阶石`（第 1 名 50/80/10/285，第 2 名 40/70/9/265，第 3 名
    32/60/8/245，第 4~10 名 25/50/7/225，后续 11~20/21~50/51~100/101~200/
    201~500/501~1000/1001~2000/2001~5000/5001~10000/10000 名以后递减至
    1/10/1/25）；会长奖励发 20425/`20007 金币`/`20006 徽章`/`21071 键石碎片礼盒`
    （第 1 名 300/80000000/10000/100，第 2 名 240/70000000/9000/90，逐档递减
    至 15/5000000/1000/20）；副会长奖励同四物品（第 1 名 250/64000000/8000/80，
    第 2 名 200/56000000/7200/70，逐档递减至 12/4000000/800/10）。缺发奖触发、
    贡献度/击杀数排名算法、单轮与赛季奖励边界及邮件附件绑定。
  - `xml/email_system:162-174` tid 1130..1136 仅为文案占位：1130..1132 单轮战报
    （荣誉/公会币/公会积分，含两种参数顺序），1133 赛季结算公会奖励、1134 会长
    职位奖励、1135 副会长职位奖励、1136 公会成员贡献度排名奖励；无发送时机与
    附件表。
  - `xml/item/ablusboat` 仅 1 条模板 `Id=1 滑翔机`（Desc 战场/副本通用交通工具、
    Icon `obj_union_triple_carrier_unit_lv1.ccbi`、speed=60、nextid=2、
    maxmember=4；`<updateneed>` 需 20007×5000000 + 20008×1000），无 lv2 模板、
    无公会等级/人数上限→母舰数量解锁表与编队规则参数。
  - `xml/item/alubsiland` 只有美术资源表：根节点 7 种起始/外观资源
    （`resource=pic_dragon.plist`、`start_our/top/right`、`state_normal/ouring/
    oured/toping/toped/righting/righted`），7 个 `<mine Id=1..7>` 各带
    `resource`/`relive_our/top/right` 与 4 个 `<land Id=1..4>`（四系
    `pic_dragon_island_*.png`、`car_ger/*.pvr.ccz`、`fight_bg`）；
    `initMineTempLete` 还读根 `born0..2` 与 mine `sborn0..2` 出生点字符串，但当前
    XML 无这些属性。缺传送门/母舰/资源点坐标与半径、资源价值、驯化/占领/复活
    秒数、10000 资源与 30 分钟机读表。
  - `xml/airplane_skill/airplane_skill` 60 条技能（1001..1015 / 2001..2015 /
    3001..3015 / 4001..4015 四阶，客户端 `PM_KarosManager::initPlaneSkillXml` 读
    `xml/airplane_skill/airplane_skill.xml`）仅有 id/name/icon/desc/passive/
    bufftype/skillcx/skillcd，是 Karos/Galactica/Conquest/Alubs 共用飞机技能
    定义；无伤害/射程/目标筛选/飞机装配与技能栏映射、炸弹/光束/激光数值表。
    `xml/courtmoudle`、`activity` 等无 726 行；`initBoatTemplete`/`initMineTempLete`
    只加载上述 `ablusboat`/`alubsiland` 两表。
- 协议 owner 与入口分发：`protocol.yaml` 中 owner `PM_AlubsManager` 共 28 条
  请求；客户端 `PM_AlubsManager` 构造注册应答分发 `onServerMsgRecv`。入口/界面
  消费者可重叠：`PM_NodeAblusEntry::onServerMsgRecv` 处理 0x3e3c/0x3e64，
  `PM_LayerAblusSign` 处理 0x3e1e/0x3e3c/0x3e61/0x3e66，`PM_LayerAblusRankList`
  处理 0x3e61/0x3e66，`PM_LayerAblusRes` 处理 0x3e44/0x3e4a/0x3e4c/0x3e4d/
  0x3e5c/0x3e5d/0x3e5f/0x3e69/0x3e6e/0x3e77/0x3e78，`PM_LayerAblusIland`
  处理 0x3e48/0x3e4a/0x3e4b/0x3e4c/0x3e59/0x3e5c/0x3e5d/0x3e69/0x3e6e/0x3e75/
  0x3e77/0x3e78，`PM_LayerAlubsGameMain` 处理 0x3e4b/0x3e69/0x3e6e/0x3e72，
  `PM_LayerAblusCarrierIner` 处理 0x3e6e/0x3e72/0x3e4b，`PM_LayerAlubsChat`
  处理 0x3e69/0x3e6d，即 owner 不是唯一消费者，实时战场层与 manager 并行解析
  同一批推送。UI 链：`PM_LayerAblusSign::init` 载
  `ccbfiles/gui_union_triple.ccbi` 并用 `getTimeSignEnd`/`SocketClient::
  getServerTime`，`onFamilyRankClicked` 发 `cs_familycross_familyrank(currentID)`；
  `PM_LayerAlubsOpen` 载 `gui_union_triple_cartoon_in.ccbi`；
  `PM_LayerAlubsGameMain::tikctime` 将 `getTimeFightEnd() -
  SocketClient::getServerTime()` 格式化为 `%02d:%02d:%02d`，`goInIland` 发
  `cs_familycross_city_dtl`；`PM_NodeAlubsPlayer::onFightClick` 发
  `cs_familycross_attack`。
- 28 条请求/应答与线序（全部为 generated stub，`src/generated_handlers.cpp:
  1021-1377`，dispatcher 注册 `17673-17700`；请求号与应答号均不连续）：
  - `0x3e1d cs_familycross_info() → 0x3e1e`：`{u8 status, u16 flag; if flag>0:
    u8×3 phase(+0x358..+0x35a，0x359==2 归一为0), u32×4 时间(+0x330/+0x334/
    +0x33c/+0x344), u16 familyCount, familyCount×{u16 familyID, String
    familyName} 存 +0x208}`；status=1 清状态，2/3... 弹 21000020/21 等。
  - `0x3e1f cs_familycross_sign() → 0x3e20`：`u8 result`；result=1 置
    +0x359=1 并弹 20000201，2..6 弹 21000020/23/24/25 等。
  - `0x3e23 cs_familycross_display() → 0x3e24`：请求写 `u16 count(+0x374) +
    count×{driverID,C1,C2,C3}`，应答 `u8 result`（1 清消息，2..6 弹提示）。
  - `0x3e25 cs_familycross_displayinfo() → 0x3e26`：应答 `{u16 count,
    count×{u32 driverID,u32 C1,u32 C2,u32 C3,u8 type,u8 cardID}}`，重写 4 个
    `PM_AlubsCar`（`+0x1a8..+0x1f0`，cardID 1..4）。
  - `0x3e28 cs_familycross_player_fly() → 0x3e29`：应答 `{u16 count,
    count×{u32 roleID,u8 fly}}`，按成员表重建 +0x18 玩家列表。
  - `0x3e3b cs_familycross_war_info() → 0x3e3c`：大包，起始读 u32 时间字段
    （+0x33c 非 0 更新、+0x338 时长、+0x340=和、+0x354），随后
    `PM_AlubsBoatData`/`PM_AlubsRes`/`PM_Alubs_Head_des`/`PM_Alubs_Rank_Dtl`
    与家族列表等；`protocol.yaml` 将其压成超长平铺列表，具体嵌套以
    `sc_familycross_war_info`(5176B) 为准。
  - `0x3e3d cs_familycross_self_info() → 0x3e3e`：应答先给
    `PM_AlubsPlayerAireData(SerBuffer)` 全量并替换 +0x2c8，再给 `u16
    skillCount + skillCount×PM_Carlos_BaseSkill(SerBuffer)`，清 +0x2f0..+0x310
    技能树并置 +0x2d0=1，必要时跳 `PM_LayerAlubsOpen`/`cs_familycross_city_dtl`。
  - `0x3e3f cs_familycross_drive_car(signed char,signed char) → 0x3e40`：
    `u8 outcome`（2/3/4/6 对应提示 21000030/34/32/20000604）；
    `0x3e41 cs_familycross_move(signed char,signed char) → 0x3e42`：`u8 outcome`；
    `0x3e43 cs_familycross_attack(signed char,signed char,int,int) → 0x3e44`：
    应答由 `PM_LayerAblusRes` 读 `u8 outcome`，manager 侧仅清消息。
  - `0x3e45 cs_familycross_city_dtl(signed char) → 0x3e46`：`{u8 cityID,
    u32 posX/10, u32 posY/10, u16 boatCount, boatCount×{u8 boatNumber,u8
    boatType}, u16 playerCount, playerCount×PM_AlubsPlayerAireData(0xc0),
    u16 resCount, resCount×PM_AlubsRes(SerBuffer) 全量, u16 bornCount,
    bornCount×{u8 ?,u8 ownerType,u32 x/10,u32 y/10}}`。
  - `0x3e47 cs_familycross_site_dtl(signed char,signed char) → 0x3e48`：
    `{u8 resID,u8 ignored,u32 posX/10,u32 posY/10,u16 playerCount,
    playerCount×PM_AlubsPlayerAireData, u8 ownerType,u32 ownSec}`，对
    `PM_AlubsIland::getResByID(resID)` 重写位置/3 组归属玩家数组/归属状态。
  - `0x3e49 cs_familycross_fly_dtl(int,int) → 0x3e4a`：`PM_AlubsPlayerAireData`
    全量（0xc0），manager 侧 no-op，由 `PM_LayerAblusRes` 解析并更新玩家节点。
  - `0x3e4f cs_familycross_be_driver(signed char,signed char) → 0x3e50`：`u8`；
    `0x3e52 cs_familycross_drive_car_stop(signed char) → 0x3e53`：`u8`；
    `0x3e54 cs_familycross_mov_stop(signed char,signed char) → 0x3e55`：`u8`；
    `0x3e56 cs_familycross_mov_back(signed char,signed char) → 0x3e57`：`u8`；
    `0x3e58 cs_familycross_reborn() → 0x3e59`：`u8`；这些 568B/456B/412B 解析器
    对 2/3/4/6 映射提示文案。
  - `0x3e5b cs_familycross_replay(long) → 0x3e5c`：manager 侧 no-op，
    `PM_LayerAblusRes` 读 `u8 result`（2 进入回放层）；
    `0x3e5e cs_familycross_own_site(signed char,signed char) → 0x3e5f`：
    manager 读 `u8` 后丢弃，层侧读取归属点结果。
  - `0x3e60 cs_familycross_season_rank(int,short) → 0x3e61`：`{u8 status==1,
    u32 currentID, u16, u8, u16 rowCount, rowCount×PM_AlubsFamilyRank,
    u16 count2, count2×PM_AlubsFamilyRank}`，其中
    `PM_AlubsFamilyRank={u32 familyID,String familyName,u16 serverID,
    String masterName,u32 score,u32 rank}`；用 +0x280..+0x2ac 的 10 个缓存槽
    确定当前家族位置并写历史排行。
  - `0x3e63 cs_familycross_seasoninfo() → 0x3e64`：`{u8 status, u32
    currentSeasonID, u16 slotCount, slotCount×u32 seasonID}`；season 变化时清 8 个
    历史排行列表缓存，写 +0x35c/+0x360/+0x364 与 +0x280..+0x2ac。
  - `0x3e65 cs_familycross_familyrank(int) → 0x3e66`：`{u8 status==1, u16 count,
    count×PM_AlubsMemeberRank{u32 roleID,String roleName,u32 killNum,u32
    resource,u16 rank}}`；写入成员排行并标本人行。
  - `0x3e6c cs_familycross_battle_get_rank() → 0x3e6d`：应答 `u16 count +
    count×PM_Alubs_Rank_Dtl`；由 `PM_LayerAlubsChat` 解析并刷新战报列表
    （manager 侧 no-op）。
  - `0x3e6f cs_familycross_be_driver2(signed char,signed char) → 0x3e70`：
    `u8 result`（1 成功，2..5 弹 21000080..83）；`0x3e71
    cs_familycross_self_car() → 0x3e72`：`{u8 ?, u16 boatCount,
    boatCount×{u8 boatNum,u8 boatType,u32 posX/10,u32 posY/10,u8 ilandID,
    u32 startSec,u32 driverRoleID,u16 memberCount×u32 roleID,u32 driver2},
    u16 playerCount, playerCount×PM_AlubsPlayerAireData}`。
  - `0x3e73 cs_familycross_use_plane_skill(unsigned char,unsigned int,unsigned
    int) → 0x3e74`：`{u8 status; if status==0: u8 skillPos, u32 useTime}`，更新
    +0x2f0 技能树的 `PM_Carlos_BaseSkill::setUseTime`，非 0 弹 20000606/07 等；
    `0x3e79 cs_familycross_use_plane_laser()（客户端期望应答 0x3e7a）`：请求为
    `u16 targetCount + targetCount×{u32 serverID,u32 roleID}`（400B，调用者
    `PM_NodeLightPole::checkTargetCurrentPos` / `PM_NodeLightPoleModel::
    checkTargetCurrentPos`），但客户端 manager 未注册 0x3e7a 且无处理函数。
- 独立推送（无对应 cs_ 命令，见客户端 `onServerMsgRecv` 注册与层消费）：
  `0x3e4b sc_familycross_map_uptate`：`{u16 boatCount, boatCount×{u8 boatNum,
  u8 boatType,u32 posX/10,u32 posY/10,u8 ilandID,u32 startSec,u32 driverRoleID,
  u16 memberCount×u32 roleID,u32 driver2}, u16 resCount, resCount×{u8 ilandID,
  u8 resID,u8 ownerType}}`，清空 boat/island CCArray 后按家族类型映射重填
  （`PM_AlubsManager` +0x320 映射表）；`0x3e4c sc_familycross_city_update`：
  `{u16 playerCount, playerCount×PM_AlubsPlayerAireData, u16 resCount,
  resCount×PM_AlubsRes}`；`0x3e4d sc_familycross_site_update`：`u16 count +
  count×PM_AlubsRes`；`0x3e5d sc_familycross_attack_update`：`u16 count +
  count×PM_AlubsPlayerAireData`；`0x3e69`：`{u16 count, count×{u32 familyID,
  匹配 3 个己方 Head_des 后 u16 serverID,u16 memberCount,u32 total}}`，更新
  +0x218 的三个 `PM_Alubs_Head_des`；`0x3e75
  sc_familycross_transport_effect`：由 `PM_LayerAblusIland` 解析
  `{u32 roleID,u32 ignored,u8 familyType,u8 effectType(1 flash/2 dispace/
  3 random_delivery)}`，`PM_AlubsManager` 侧函数为 4B no-op 且 switch 未列
  0x3e75；`0x3e76 sc_familycross_bomb_invalid`：`{u16 count,
  count×{u32 serverID,u32 roleID,u8 skillPos}}`（manager 丢弃）；`0x3e77
  sc_familycross_bomb_new`：`PM_Carlos_Bomb` 全量（startSec+0x34、endSec+0x38
  相等时由 `PM_LayerAblusRes` 播 `PM_NodeFlyBulletModel`）；`0x3e78` 光柱/激光
  效果：`{u32 roleID,u32 serverID,u32 x,u32 y,u8 mode}`，`PM_LayerAblusRes`
  在 mode==2 时生成 `PM_NodeLightPoleModel`，`PM_LayerAblusIland` 在 mode==1
  时生成 `PM_NodeLightPole`；`0x3e6e` 战场结算推送（manager 置 +0x2d0=0/
  +0x398=1，`PM_LayerAblusRes`/`PM_LayerAblusIland` 读 `u16 count +
  count×PM_Alubs_Rank_Dtl` 并延迟 2 秒切结算层），无 cs_ 请求号。
- 客户端数据模型：`PM_AlubsPlayerAireData`(0xc0，ctor 012c5030) 含 RB-tree
  技能/属性表并引用 `PM_KarosManager` 技能模板；`PM_AlubsRes` 三归属玩家
  数组 + `ownerType(+0x3d)` + `ownSec(+0x40)`；`PM_AlubsBoatData` 位置/岛屿/
  驾驶员/成员/startSec；`PM_AlubsIland` 三族玩家表/船表/资源表；
  `PM_AlubsManager` 四辆 `PM_AlubsCar`(+0x1a8..+0x1f0)、三族 `PM_AlubsFamily`
  (+0x1f0/+0x1f8/+0x200)、船/岛 CCArray(+0x260/+0x268)、10 个赛季缓存槽
  (+0x280..+0x2ac)、三 Head_des(+0x218)、阶段/时间(+0x358..+0x35a,
  +0x330..+0x344)、场景标志 +0x2d0。
- 服务端/冻结结论：schema v86 无阿努比斯之门/跨服三方公会战任何表或角色列
  （现有 `guild`/`guild_member` 只服务本服公会），`src/world.cpp` 无
  0x3e1d..0x3e79 处理，`vertical_slice.py`/`persistence_check.py` 零命中，28 个
  handler 全部为 generated stub。功能依赖报名/匹配/5 阶段时钟、跨服 3 公会
  编队与实时移动/攻击/技能/炸弹/光束同步、7 资源点占领与 10000 分或 30 分钟
  结算、跨服赛季公会榜与贡献排名发奖，单服单账号无法形成真实状态、扣费与
  结算闭环，28 条全部保留 generated stub、不写空 handler，登记
  `M54_CLOSURE_SCOPE.md` §6 延期；无代码/schema 改动，基线维持
  `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。下一候选为
  `TK_GroupData`（12 条）。

## 4.63 组队系统冻结（M54 A3 切片 52）

- `TK_GroupData` 在 `protocol.yaml:10249-10358` 共 12 条 owner 请求，但其中
  `0x502A cs_generalteam_info → 0x502B`、`0x52D3 cs_doublematch_lineup →
  0x52D4`、`0x52D8 cs_doublematch_update_lineup → 0x52D9` 已在切片 16 由
  `World::OnGeneralTeamInfo` / `OnDoubleMatchLineup` /
  `OnDoubleMatchUpdateLineup` 落地（`World::HandleCommand` 路由、`frame.hpp` 映射与 `main.cpp` self-test；`vertical_slice` 28z 与
  `persistence_check` phase 137 覆盖的是 solo 队）。因此 `generated_handlers.cpp`
  的 12 个 `Handle_TK_GroupData__*` 中，仍有 9 条落到 generated stub
  （`14862-15040`，dispatcher `18691-18702`）：
  - `0x5015 cs_generalteam_create → 0x5016 sc_generalteam_create`
  - `0x5017 cs_generalteam_invite → 0x5018 sc_generalteam_invite`
  - `0x501A cs_generalteam_invite_response → 0x501B sc_generalteam_invite_response`
  - `0x501F cs_generalteam_leaveteam → 0x5020 sc_generalteam_leaveteam`
  - `0x5021 cs_generalteam_disbandteam → 0x5022 sc_generalteam_disbandteam`
  - `0x5023 cs_generalteam_kick → 0x5024 sc_generalteam_kick`
  - `0x5025 cs_generalteam_change_authority → 0x5026 sc_generalteam_change_authority`
  - `0x5027 cs_generalteam_talk → 0x5028 sc_generalteam_talk`
  - `0x502C cs_generalteam_change_teamtype → 0x502D sc_generalteam_change_teamtype`
  - 另有 `TK_GroupData::onServerMsgRecv` 注册而 `protocol.yaml` 未作为请求行的
    三条独立推送：`0x5019 sc_generalteam_invite_request`、
    `0x501D sc_update_generalteam_info`、`0x5029 sc_update_generalteam_talk`。
    `protocol.yaml:11077` 的 `cs_generalteam_role_logout` owner 是 `TK_RoleData`
    且 `cmd: null`，不属本 owner 请求。
- 入口：组队界面不是 `xml/functions` 的普通功能项，而是 `PM_FunctionManager::init`
  硬编码插入的功能 type `0x74`（`init.c:170-172`，`PM_GroupInterface::getFunctionType`
  返回 `0x74`、`allowShow` 恒 1、`createEntryDialog` 创建
  `PM_NodeGroupEntrance` 并 `setType(0x74)`，资源
  `ccbfiles/gui_team_entrance.ccbi`）；`PM_GroupInterface::onEntryClicked` 先发
  `cs_generalteam_info 0x502A`，`sc_generalteam_info` 回包后由
  `PM_FunctionManager` 以 tag `0x7a` 打开 `PM_LayerGroupMain`
  （`ccbfiles/gui_main_team.ccbi`）。邀请列表层 `PM_LayerGroupInvite`
  使用 `ccbfiles/gui_team_addlist.ccbi`、好友行 `ccbfiles/obj_role_unit3.ccbi`
  （`PM_NodeFriendInvite`），邀请条目使用 `ccbfiles/obj_team_invite.ccbi`
  （`PM_NodeInvitedGroupUnit`）；聊天栏 `TK_LayerChatBoard::onToTeamClick`
  也可从玩家/聊天对象发起组队。
- 配表与入口门槛：`xml/functions:123` type 715「双排」65 级
  （`courtmoudle:9`、restrict `functions:147`）与 `functions:132` type 838
  「极限挑战」95 级（`courtmoudle:31`）；`function_rule:66`（718 双排布阵）
  说明通过组队系统选择队友、默认创建者为队长、可移交队长、队长/队员布阵权限；
  `function_rule:166`（838 极限挑战）说明必须邀请好友并在组队界面进入
  【极限挑战模式】、两人一组且队长改阵。组队系统的真实状态门槛在
  `PM_LayerGroupMain`：`OnDoubleClick`/`OnExtremeClick` 只有在
  `ownUID == teamLeaderID` 且 `TK_GroupData` 成员数 `== 2` 时才分别发送
  `cs_generalteam_change_teamtype(1,2)` / `(1,3)`，否则弹提示返回；
  `OnExitDoubleClick`/`OnExitExtremeClick` 只允许 `2→1` / `3→1` 退出。
  除 715/838 的规则与双打/极挑自身配表外，没有组队权限、成员上限、邀请有效期、
  组队聊天或活跃类型专属配表。
- 线序与客户端语义（均由 `reverse/code/readable/TK_GroupData/**` 反编译得到，
  不采用 `protocol.yaml` 的 response_fields 推断）：
  - `0x5015 cs_generalteam_create`：请求 `{u32 targetRoleID, u8 param=1}`，
    调用点 `PM_NodeFriendInvite::onAddClicked` / `TK_LayerChatBoard::onToTeamClick`
    在自身成员数 `< 2` 时传入好友或聊天对象 roleID；应答 `{u8 status}`。
    `sc_generalteam_create` 在 status 1 时创建待响应 `TK_InvitedInfo`
    （infoType 2、requestID 自增、activityName=invitedName）并弹文本
    `60000027`，status 2/3/4 分别弹 `60000028/60000029/60000029`；
    `PM_LayerGroupInvite::onServerMsgRecv` 也独立消费 0x5016（status 1 时把
    选中好友的 localTime 设为服务器时间并刷新列表）。
  - `0x5017 cs_generalteam_invite`：请求 `{u32 targetRoleID}`，调用点同上但自身
    成员数 `>= 2` 时发送；应答 `{u8 status}`。`sc_generalteam_invite` 对
    status 1/2/3/4/5 分别弹 `60000030/31/32/34/35`，status 6 成功时添加
    infoType 2 的待响应条目并弹 `60000036`。
  - `0x5019 sc_generalteam_invite_request`（推送）：布局为
    `TK_GroupMember + u8 teamType + u8 teamStatus + u64 teamID + u64 endTime`
    （`sc_generalteam_invite_request.c` 先 `TK_GroupMember::read` 再依次读
    `u8,u8,u64,u64`），写入被邀请人的待处理列表；`PM_NodeInvitedGroupUnit`
    的 `obj_team_invite.ccbi` 展示并由同意/拒绝按钮回包。
  - `0x501A cs_generalteam_invite_response`：请求
    `{u8 action(1 同意/2 拒绝), u64 teamID, u32 inviterRoleID, u8 teamType,
    u8 teamStatus}`（`PM_NodeInvitedGroupUnit::OnAgreeClick` /
    `OnFruseClick` 从 `TK_InvitedInfo` 取 teamID/member.roleID/teamType/
    teamStatus）；应答 `{u8 status, u64, u32, TK_GroupMember}`（反编译先读
    `u8,u64,u32`，随后无条件 `TK_GroupMember::read`，`protocol.yaml` 漏记该行）。
    status 1 添加 infoType 3，2 添加 infoType 4，4/5/6 弹文本
    `60000040/60000039/60000043`，status 3/7 仅无文本分支。
  - `0x501F cs_generalteam_leaveteam`：空请求（`PM_LayerGroupMain::OnLeaveClick`）
    → `{u8 status, u32 roleID}`。status 1 按 roleID 在本地成员表生成
    infoType 5 并带离开者 name；若 roleID == 自身 UID 则清空
    teamID/leader/type/flags/members 并重建自己的 solo `TK_GroupMember`；
    status 2/3 弹文本 `60000042/60000041`。
  - `0x5021 cs_generalteam_disbandteam`：空请求
    （`PM_LayerGroupMain::OnFreeClick`）→ `{u8 status}`。`sc_generalteam_disbandteam`
    置 `this+0x38=1`，status 1/2/3 仅弹对应提示；没有成员级清理/持久化。
  - `0x5023 cs_generalteam_kick`：请求 `{u32 targetRoleID}`
    （`PM_LayerGroupMain::OnTickClick` 取当前选中成员 roleID）→
    `{u8 status, u32 operatorRoleID, u32 targetRoleID}`（`sc_generalteam_kick`
    依次读 `u8,u32,u32`）。status 1 时：自身 UID == `operatorRoleID` 添加
    infoType 6（`unActivityName`=targetRoleID 对应成员名、`activityName`=自身名）；
    自身 UID == `targetRoleID` 添加 infoType 7 并把本地成员表重置为自己的 solo
    成员；status 2..6 弹错误提示。
  - `0x5025 cs_generalteam_change_authority`：请求
    `{u8 action, u32 targetRoleID}`；`PM_LayerGroupMain::onChangeClick` 传
    action 3（选中的成员），`OnRiseClick` 按选中成员是否在
    `TK_GroupData+0x48` 权限/管理员 u32 列表（来自 `sc_generalteam_info` 的
    flag 列表）内分别传 action 5 或 4；应答
    `{u8 status, u8 action, u32 operatorRoleID, u32 targetRoleID}`。status 1 时
    action 4/5 且自身是 target 添加 infoType 0xb/0xc；action 3 按自身与
    operator/target 关系添加 infoType 0xd/0xe；status 2..8 弹错误提示。
  - `0x5027 cs_generalteam_talk`：请求 `{String}`（`OnSendClick` 先 trim 并过
    敏感词检查）→ `{u8 status}`；status 1 成功，2..5 弹提示。
    `0x5029 sc_update_generalteam_talk`（推送）布局为
    `TK_GroupMember + String`，写入 infoType 0x11（member.roleName +
    聊天文本），说明组队聊天必须广播给其他成员。
  - `0x502C cs_generalteam_change_teamtype`：请求 `{u8 oldType, u8 newType}`
    （四个调用点只在队长且成员数==2 时发送 1↔2 或 1↔3）→
    `{u8 status[, u8 teamType]}`。`sc_generalteam_change_teamtype` 先读 status，
    仅 status 1 继续读新 teamType 并按 1→2/3、2/3→1 生成 infoType
    0x12/0x13/0x14/0x15，最后 `setTeamType`；status 2..7 弹错误提示。
  - `0x501D sc_update_generalteam_info`（推送）：`{u8 status[, u8 teamType,
    u64 teamID, u32 leaderID, u16 flagCount + u32 ids, u16 memberCount +
    TK_GroupMember rows]}`。status 1 清空并重建完整成员表；status 2/3 弹文本
    `60000037/60000038` 并生成对应 infoType 0x14/0x15/0x12/0x13 的提示，
    其他 status 直接结束。`TK_GroupMember::read` 行体仍为
    `{u32 roleID, String name, u8 sex, u32 head, u8 title, u16 level,
    u128 fightPower, u32 position}`（切片 16 已按此输出 solo 行）。
- 服务端/冻结结论：schema v86 共 93 张业务表（末张 `medal_progress`），没有任何
  组队/成员/邀请/权限/聊天表或角色列；`src/world.cpp` 只实现 0x502A/0x52D3/
  0x52D8，未实现 9 条请求中的任何一条；`vertical_slice.py` 与
  `persistence_check.py` 仅覆盖切片 16 的 solo `generalteam_info` / lineup，
  对 9 条零断言。9 条全部依赖两名真实在线角色：邀请需要目标收到 `0x5019` 推送
  并回 `0x501A`，成员/权限/踢人/离队依赖共享成员表与 `operatorRoleID/
  targetRoleID`，聊天需要服务端向成员广播 `0x5029`，切模式被客户端硬门槛
  `成员数==2` 拦截；单服单账号无法形成真实邀请、双成员、权限转移或聊天接收方，
  也不能为 solo 队伪造 type 2/3 而破坏切片 16 的 solo 语义。因此 9 条保留
  generated stub、不写空 handler，登记 `M54_CLOSURE_SCOPE.md` §6 延期；无代码/
  schema 改动，基线维持 `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。下一候选为
  `PM_MMOCampaignManager`（5 条）。

## 4.64 新世界/迷宫（`PM_MMOCampaignManager`）冻结（M54 A3 切片 53）

- `PM_MMOCampaignManager` 在 `protocol.yaml:5358-5399` 共 5 条 owner 请求：
  `0x4331 cs_mbattle_info → 0x4332 sc_mbattle_info`、
  `0x4335 cs_mbattle_move → 0x4336 sc_mbattle_move`、
  `0x4337 cs_mbattle_do → 0x4338 sc_mbattle_do`、
  `0x4339 cs_mbattle_chapter → 0x433a sc_mbattle_chapter` 与
  `0x4340 cs_mbattle_back2city`。客户端管理器构造时注册的应答/推送 id 是
  `0x4332/0x4336/0x4338/0x433a/0x433d/0x433e/0x433f`；其中 `0x433d`、
  `0x433e`、`0x433f` 是独立推送，`protocol.yaml` 未收录，
  `src/world.cpp` 无任何真实实现。`generated_handlers.cpp:7731-7787` 的 5 个
  `Handle_PM_MMOCampaignManager__*` 全为 generated stub（dispatcher
  `18171-18175`）。由于生成的帧按“响应 cmd = 请求 cmd + 1”（`main.cpp:9`），
  `cs_mbattle_back2city 0x4340` 实际会被回成 `0x4341`，而客户端明确等待
  `0x4332`，帧 id 即不匹配；其余 4 条的应答字段也与反编译线序不符（见下）。
- 入口：`PM_FunctionManager::init` 在 `init.c:61-68` 以硬编码 type `0x333`
  （十进制 819）插入 `PM_MMOCampaignInterface`；该接口
  `getFunctionType()==0x333`、`allowShow()==1`、`createEntryDialog()==0`，
  `createFunctionDialog()` 返回 `PM_LayerMMoBigMap`（`init` 载入
  `ccbfiles/gui_main_mmo.ccbi`，`PM_LayerMMoBigMap::initMap` 按章节 CCB
  `ccbfiles/<temp.ccbi>` 建图），`PM_MMOCampaignInterface::onLoadingScene`
  发送 `cs_mbattle_info`。配表：`xml/functions:3` 页「建筑」第 53 行 type 819
  「新世界」level 80 vip=1 activateccbi `ccbfiles/gui_guide_maze`；
  `xml/courtmoudle:28` type 819「迷宫」unlocklv 80 sprite
  `obj_entrance_maze.ccbi`；`xml/function_rule` 无 819 规则，也没有
  MMO 专属的解锁/消耗/掉落表。`xml/campaign/*` 属
  `PM_CampaignManager`（xbattle），`xml/maze/*` 属 `PM_MazeManager`，都
  不是本 owner 的配表；本 owner 运行时读取的是
  `xml/rpgmap/rpgmaps.xml`、`map_event.xml`、`rpg_conversation.xml`、
  `rpgicon.xml`、`rpgtrainer.xml`、`rpg_shield.xml` 六份文件
  （`PM_MMOCampaignManager` 的 `initAreas`/`initConversation`/`initRewardIcon`/
  `initShield` 及 `getEventByID` 懒加载 `initEventMap`）。
- 配表盘点（`reverse/work/decoded_xb/xml/rpgmap/`）：
  - `rpgmaps`：1 个 `mapid=1001 area=常磐森林`，101 个章节，id 区间
    `1001-1024`、`2001-2028`、`3001-3020`、`4001-4024`、`10000-10004`，
    每章 `name`+`ccbi`（`obj_mmo_dungeon_*`）。
  - `map_event`：2053 条顶层唯一事件（id `10001..54110`，类型
    `1` 传送 228 / `2` 奖励 331 / `3` 宝箱 615 / `4` NPC 442 / `5` 战斗 437），
    共同字段 `id/eventtype/posx/posy`；1085 条带
    `nextchapterid/nextposx/nextposy/conversion`，1620 条带 `icon/ccb/spine`，
    442 条带 `action/name`；2048 条顶层 `<reward>`（`rewardtype` 1 为 2032 条、
    2 为 16 条），1107 条事件无奖励；437 条有非空 `nextevents/event`，874 条有
    `closeevents/event` 且全为 `iswinclose=1/isloseclose=0`；坐标是像素值
    `posx 60..1260, posy 180..1380`（并非全部 120 的倍数，客户端下发后用
    `/120` 截断转格子）。**`map_event` 没有 chapter 字段**，配表本身不含
    “某章节激活哪些事件/开局状态/刷新或清零规则”。
  - `rpg_conversation`：22 个对话 id（`condition=1` 选项分支 / `2` 顺序剧情），
    58 个 `<plot>`、17 个 `<bt>`（12 个带 `eventid`，1 个带 `conversationid`），
    8 个 `<reward>`；`rpgicon`：170 个道具/奖励图标；`rpgtrainer`：437 条
    训练师 spine，eventid 与 437 条 type 5 战斗事件一一对应；
    `rpg_shield`：5 个章节 `10000..10004`，命中时
    `ifShowTownPortalButton` 返回 false 隐藏回城按钮。
  - 解码目录里另有 `rpg_dungeon`（1 条）、`map_reouse`（8 条）、
    `map_10001`（chapterid=10001，11×11 区域+3 事件）与 `map_10002`
    （chapterid=10003/10004，3/0 事件）；这些文件在 `reverse/code/readable`
    无任何调用点，且只覆盖极少数章节，按遗留/未使用数据处理。
- 线序与客户端语义（均由 `reverse/code/readable/PM_MMOCampaignManager/**`、
  `PM_LayerMMoBigMap/**`、`PM_MMO_Mov/**`、`PM_MMO_Pos/**`、
  `PM_MMOCampaignInterface/**` 反编译核实，不采用 `protocol.yaml` 的
  `response_fields`）：
  - `0x4331 cs_mbattle_info`：空请求 → `0x4332 sc_mbattle_info`：
    `{u16 chapterID}` + 一份移动快照
    `PM_MMO_Mov={u16 sx,u16 sy,u16 posCount,posCount×(u16 x,u16 y),u16 ex,
    u16 ey,u32 startSec,u16 macroSec,u8 state}`。客户端存入 `+0x200`
    （当前章节，`getProssChapterID`）并把移动快照复制到当前/确认两份
    `PM_MMO_Mov`。`protocol.yaml` 对 `0x4332` 只记了 `ReadUINT16`。
    （注：可读树里 `PM_MMO_Mov/update.c` 的 `update(SerBuffer*)` 正文被同名
    `update(PM_MMO_Mov*)` 覆盖，字段顺序由 `cs_mbattle_move` 写端、
    `update(PM_MMO_Mov*)` 逐字段复制顺序和 `PM_MMO_Pos::create` 的
    `u16 x,u16 y` 共同确定。）
  - `0x4335 cs_mbattle_move`：请求**不是空**，而是同一份移动快照
    `{u16 sx,u16 sy,u16 posCount,posCount×(u16 x,u16 y),u16 ex,u16 ey,
    u32 startSec,u16 macroSec,u8 state}`（`protocol.yaml` 误记
    `request_params: []`）；应答 `0x4336 sc_mbattle_move={u8 status}`。
    status 1 把客户端预测快照 `+0x18` 提交到确认快照 `+0x20`；status != 1
    用 `+0x20` 回滚 `+0x18`，`PM_LayerMMoBigMap` 同时清掉待处理目标并
    `initMove`。客户端 `onClickPoint` 先在本地按 `PM_MMOChapter::getArea`
    网格 A* 生成路径再上报，服务端只拿 status 应答，路径合法性校验规则在
    客户端不可见。
  - `0x4337 cs_mbattle_do`：请求 `{u32 eventID}` → `0x4338 sc_mbattle_do`：
    先 `u8 status`；status 1/2 且事件类型为 5（战斗）时后面还带
    `{u8, u16 rewardCount, rewardCount×PM_RewardInfo,
    u16 flag, [flag>0] TK_NetStructFight::sc_fight_request}`，客户端把战斗
    类型置为 `0x1e`（30）并据此推战斗场景（`protocol.yaml` 只记了
    `ReadUINT8`）。`PM_RewardInfo` 行固定为
    `{u32 coin,u32 roleExp,u32 gerExp,u32 gold,u32 reputation,
    u16 itemCount×TK_ItemView,u16 gerCount×TK_GerView}`。status 1 非战斗：
    `PM_MMOCampaignManager` 对事件类型 1（传送）用本地
    `event.nextChapterID` 立即发 `cs_mbattle_chapter`，`PM_LayerMMoBigMap`
    在有事件模块时调用模块 `+0x390`（`whenDoThing`），无模块且类型 1 时
    记录 `nextPosX/nextPosY` 等待章节切换；status 2 仅类型 5 进战斗；
    status 3 删除 `doModuleID` 对应模块并
    `PM_MMOChapter::setEvent(x/120,y/120,eventID,0)` 移除事件；status > 3
    按文本 id `0x15ef55c + status` 取错误文案并清空 `doModuleID`。
  - `0x4339 cs_mbattle_chapter`：请求 `{u16 chapterID}` →
    `0x433a sc_mbattle_chapter`：
    `{u16 chapterID, u16 groupCount, groupCount×{u16 posX,u16 posY,
    u16 count, count×u32 eventID}, u16 rewardGroupCount,
    rewardGroupCount×{u32 eventID, u16 rewardCount,
    rewardCount×RewardTempleteValue}}`（`protocol.yaml` 把它压成 9 个标量
    `Read*`，generated stub 也只回 9 个 0）。客户端收到后清空该章节事件/奖励
    表，再按 `posX/120,posY/120` 写入事件并把奖励列表替换为服务器行；
    `RewardTempleteValue` 读法是 `u8 kind`：kind 1..5 对应固定 valueID
    `0x4e27/0x4e28/0x4e26/0x4e25/0x4e24` 再读 `u32 number`；kind 6/7 为
    `type=1/2` 再读一个 `u32`（高 16 位 valueID、低 16 位 number；XML 的
    `rewardtype=1/2` 行对应 kind 6/7）；未知 kind 只打印
    `unkown reward type:%d`。`PM_LayerMMoBigMap` 收到 `0x433a` 还会重置
    目标/路径并在有保存的传送落点时重设移动起点终点、重载 `initMap`。
  - `0x4340 cs_mbattle_back2city`：实际请求**为空**（`cs_mbattle_back2city.c`
    只写 cmd 0x4340，不写 int；`protocol.yaml` 的 `request_params: ['int']`
    来自函数签名误判），但客户端把传入的章节号写进本地 `doModuleID` 并
    **期望应答 cmd 为 `0x4332`（`sc_mbattle_info` 同形：chapterID+移动快照）**，
    不是 `0x4341`，且 `protocol.yaml` 的 `response_fields: []` 也不符。调用点
    `PM_LayerMMoBigMap::onTownPortalConfirmed` 从 `this+0x250` 控件取章节号，
    非正时退回常量 `0x2715`（10005，`rpgmaps` 中不存在该 chapterid）。
  - 推送 `0x433d`（客户端注册，`protocol.yaml` 未收录）：布局同
    `0x433a` 的 `chapterID+事件分组+奖励分组`；`PM_MMOCampaignManager`
    不先清空旧表，只把新事件 `setEvent(...,1)` 并替换奖励；`PM_LayerMMoBigMap`
    另存原缓冲并延迟 0.1s 执行 `toUpdae`：对当前章节逐事件 `addModule` 新模块。
  - 推送 `0x433e`（无载荷）：`PM_MMOCampaignManager` 立即重发
    `cs_mbattle_info`；`PM_LayerMMoBigMap` 清空待处理目标并挂 loading/禁止触摸层。
  - 推送 `0x433f`：载荷 `{u32 nextRefSec}`；管理器把
    `startRecordTime` 设为 `SocketClient::getServerTime()`、本地宏时间基准设为
    `getNowMs()`、`nextRefSec` 存入 `+0x208`，随后自动发
    `cs_mbattle_chapter(getProssChapterID())`。`getNextRefSec` 在客户端除
    getter 本身外无其他调用点。
- 客户端事件/地图流程（用于判断闭包边界）：`PM_LayerMMoBigMap::initMap` 依据
  章节 CCB 节点位置 `/120` 建可走格（`PM_MMOChapter::setArea`），并从服务器
  `0x433a/0x433d` 填充的事件表按类型创建模块：类型 1→`PM_NodeMMOModuleTranse`、
  2→`Reward`、3（奖励数==1）→`Reward` 否则 `Box`、4→`Npc`、5→无模块；
  `createModule` 对 type5 返回 0，战斗只能靠 `0x4338` 下发 `sc_fight_request`。
  NPC 对话读取本地 `rpg_conversation`（`PM_NodeMMOModuleNpc::whenClick` 发
  `cs_mbattle_do` 并本地打开 plot，`conversationOver` 在 `nextevents` 中找
  type5 再 `toDoModuleID`）；宝箱/奖励的 `whenDoThing` 只用本地事件奖励做
  表现并从章节表移除事件，自身不改背包；传送点 `whenClick` 发
  `cs_mbattle_do`，回包 status1 后由管理器按本地
  `PM_MMOEvent::nextChapterID` 请求下一章。事件奖励类型 1/2、`nextevents`/
  `closeevents`（winclose/lose）的真正结算与发奖都在服务端，客户端只表现。
- 服务端/冻结结论：schema 仍为 v86，共 93 张业务表 `CREATE TABLE IF NOT EXISTS`
  （末张 `medal_progress`），没有 MMO 章节/位置/移动快照/事件状态/奖励/冷却
  表或角色列；`src/`、`include/`、`tools/` 检索 `rpgmap/rpgmaps/map_event/
  rpg_conversation/rpgicon/rpgtrainer/rpg_shield` 均无服务端解析代码；
  `src/world.cpp` 未路由这 5 条，5 条均落 generated stub；`vertical_slice.py`、
  `persistence_check.py` 对 `0x4331/0x4335/0x4337/0x4339/0x4340` 及
  `0x433d/0x433e/0x433f` 零断言。缺口集中在：`map_event` 无章节归属且
  `map_10001/10002` 仅遗留片段，缺少“type 819 打开哪一章、初始出生点/初始
  激活事件、传送点与章节解锁/回城目标（含 0x2715 默认值）、事件一次性/刷新
  周期/nextRefSec 语义、战斗 type30 敌方编成与胜负结算、奖励 type1/2 到背包
  的映射与推送、移动路径与时间戳（startSec/macroSec/state）校验、整段状态
  持久化”全部规则；客户端网格来自 CCB 节点而无法从 rpgmap XML 复现。
  5 条构成 `info → chapter → move/do → chapter → back2city` 不可拆的单一
  地图循环，单服单账号也无法在缺少上述任一规则时形成可验收的真实玩法，
  故全部保留 generated stub、不写空 handler，登记
  `M54_CLOSURE_SCOPE.md` §6 延期；无代码/schema 改动，基线维持
  `vertical_slice` 577 / `persistence_check` 543 / `stub_report --no-log`
  401 implemented + 855 stubs（仍 v86）。下一候选为 `PM_MatchManager`
  （2 条）。

## 4.65 卡洛斯/巨龙遗迹/卡拉狄加/双子匹配准备室（`PM_MatchManager`）冻结（M54 A3 切片 54）

- 结论：取证冻结，不实现、不写空 handler。`PM_MatchManager` 只负责四种跨服
  玩法的匹配准备室成员列表/准备/退出，2 条请求（`0x5211`、`0x5213`）都以
  服务端推送 `0x520a sc_match_room_init` 建立房间且 `roomID != 0` 为前提；单服
  单账号没有匹配服/房间成员状态可下发 `0x520a`，因此两条请求没有可成立的单人
  闭环，保留 generated stub 并登记 `M54_CLOSURE_SCOPE.md` §6 延期。
- owner 与生成桩：`protocol.yaml:5655-5669` 收录两行：
  - `cs_match_room_exit` cmd `0x5213`，`request_params: ['int']`，
    `response_fields: ['ReadUINT32','ReadUINT16','ReadUINT32']`；
  - `cs_match_room_ready` cmd `0x5211`，`request_params: ['int']`，
    `response_fields: ['ReadUINT32','ReadUINT32']`。
  两者在 `src/generated_handlers.cpp:8207` / `:8220` 是生成的空桩，分发注册在
  `:18204` / `:18205`；`src/world.cpp` 未路由 `0x5211/0x5213`，也没有任何
  服务端代码推送 `0x520a/0x520b/0x520e/0x5214`。`stub_report` 中该 owner
  共 2 条桩；同组四模式的其它状态为：`PM_KarosManager` 22 已实现 / 1 桩
  （`0x5c94 cs_carlos_use_plane_laser`），`PM_DragonManager` 15 已实现 / 0 桩，
  `PM_GalacticaManager` 18 桩，`PM_TwinsManager` 14 桩（切片 27 已冻结）。
- 入口与客户端链路（配置名 + type + 内部类）：
  - 四模式配置在 `xml/functions:118-121` 同页「new」：type `703`「卡洛斯」
    lv40、type `704`「巨龙遗迹」lv40、type `707`「卡拉狄加」lv50、type `709`
    「双子」lv60，对应 `<restrict>` 在 `xml/functions:142-145`；规则文本为
    `xml/function_rule` functionType `703`（10V10 跨服战场，1 人单排或 2~5 人
    组队，每日 1 次免费 + 钻石购 3 次）、`704`（5 人跨服副本，1 人单排或
    2~5 人组队，每日 1 次免费 + 购 3 次）、`707`（10V10 跨服战场，1 人单排或
    2~5 人组队）、`709`（10 人跨服副本，1 人单排或 2~5 人组队，每日 1 次免费
    + 购 1 次，购买次数跨天清零）。规则明确要求跨服匹配；`PM_MatchManager`
    本身没有独立入口 function type，`PM_FunctionManager::init` 不直接构造它。
  - 客户端 `PM_MatchManager` 构造时向 `SocketClient` 注册响应对象
    `0x520a/0x520b/0x520e/0x5214`（`PM_MatchManager/PM_MatchManager.c`），
    `onServerMsgRecv` 分派到 `sc_match_room_init/sc_match_room_ready/
    sc_match_room_exit/sc_match_room_close`；四组 `XxxMatchArray`/`RoomID`/
    `RoomEndTime` 存取器分别对应四模式，管理器另有 `+0x58` 保存最近一次
    房间类型。`getInstance` 的调用者只有 `sc_match_room_init` 与三个 Ready
    Layer（`PM_ReadyDragonLayer`、`PM_ReadyKarosAndGalaticaLayer`、
    `PM_ReadyTwinsLayer`）。
  - 主城与公会入口 `PM_FlyMain::onKarosClick/onDragonClick/onGalacticaClick/
    onTwinsClick`、`PM_LayerUnionPlaneSign::on*Click` 先发对应 `cs_carlos_info`
    等查询；随后读该模式 `isInReady`：为 0 时走对应 `war_base_info`（现有单人
    战斗/查询路径），为 1 时才在根节点 tag `0x65` 下挂
    `PM_ReadyKarosAndGalaticaLayer::create(0/2)` / `PM_ReadyDragonLayer::create()`
    / `PM_ReadyTwinsLayer::create()`（tag 7）。四个模式的 `setIsInReady` 唯一
    置 1 调用点是 `PM_MatchManager::sc_match_room_init`；退出时只有
    `PM_MatchManager::sc_match_room_exit`（Dragon/Galactica/Twins；Karos 的
    `setIsInReady` 甚至只有 init 调用者）。即没有 `0x520a` 推送时
    `isInReady` 永远为 0，准备室 UI 不会打开。
  - 三个 Ready Layer 的 `OnReadyClick`/`OnCancelClick` 从
    `PM_MatchManager::getXxxRoomID` 取 `roomID` 调 `cs_match_room_ready`/
    `cs_match_room_exit`；两个发送函数都有 `if (param_1 != 0)` 守卫，房间号
    默认为 0 时不会发包。Ready Layer 自己也注册 `0x520a/0x520b/0x520e`（以及
    各模式旧的进入成功应答 `0x3a12` Karos / `0x39e0` 或 `0x3c9f` Galactica /
    `0x3c3b` Twins）；`0x520a` 类型匹配时关闭等待层，`0x520b/0x520e` 独立
    消费更新准备/退出显示（非 owner 独立消费者先例同切片 50–52）。
- 反编译线序（不采用 `protocol.yaml` 的错误 cmd/字段）：
  - 请求 `0x5211 cs_match_room_ready`：`{u8 0, u16 0x5211, u32 roomID}`
    （`cs_match_room_ready.c`，仅在 roomID 非 0 时发）；客户端把请求对象的
    期望应答号写为 `0x520b`，**不是** `+1` 的 `0x5212`。实际应答
    `0x520b sc_match_room_ready` 体为 `{u32 packedType (>>28), u32 roleID}`：
    高 4 位 0/1/2/3 分别对应 Karos/Dragon/Galactica/Twins；管理器在对应
    `CCArray` 中按 roleID 找到成员并 `setStatus(1)`（其余成员不变），Ready
    Layer 另据 type 与 self 匹配刷新按钮。`protocol.yaml` 只记了两个 u32、
    未记应答 cmd 与 packed 高 4 位，生成的 `0x5212` 客户端并未注册任何处理器。
  - 请求 `0x5213 cs_match_room_exit`：`{u8 0, u16 0x5213, u32 roomID}`
    （同样 roomID 非 0 才发）；客户端期望应答 `0x520e`，**不是** `0x5213+1`
    的 `0x5214`。实际应答 `0x520e sc_match_room_exit` 体为
    `{u32 packedType (>>28), u16 count, count×u32 roleID}`，protocol.yaml 的
    三个标量字段也未体现 `u16 count + 循环 roleID`。管理器先按 type 把该模式
    roomID 清零，再把 `count` 个 roleID 命中的成员 `setStatus(2)`，随后用
    `TK_RoleData::getUID` 判断当前玩家是否在退出列表中：在列表中（自己退出）
    则弹提示并把该模式 `isSign/isInWar/isInReady` 全清 0；不在列表中（队友
    退出）则弹提示并置 `isSign=1, isInWar=0, isInReady=0`。`judgeRoleIDInExitList`
    是纯线性查找。生成桩按 protocol.yaml 写 `u32+u16+u32` 并回到
    `0x5214`，而客户端把 `0x5214` 解释为推送 `sc_match_room_close`（见下），
    长度/语义均冲突。
  - 服务端推送 `0x520a sc_match_room_init`（protocol.yaml 未收录）：体为
    `{u32 packedRoomID (高4位 type=0..3，低28位 roomID), u16 count,
    count×{u32 roleID, u32 headID, u8 campID, u8 status, u8 sex, u8 title,
    u32 level}, u32 roomEndTime}`（成员 16 字节）。管理器将 type 存入 `+0x58`，
    把完整 packed 值设为对应模式 roomID、清空旧成员数组并逐行建
    `PM_MatchGroupMemberData`，设 `roomEndTime`，把对应模式管理器置
    `isInReady=1, isSign=1, isInWar=0`，显示文本 id `0x7c6/0x7c7/0x7c8/0x7c9`
    并在主节点存在时调用 `toShowReadyLayer` 挂出准备室。该推送是两条请求
    可达的唯一前置。
  - 服务端推送 `0x5214 sc_match_room_close`（protocol.yaml 未收录）：体为
    `{u32 packedType (>>29)}`，只把对应模式 roomID 清 0，不改
    isSign/isInWar/isInReady。由 `PM_MatchManager` 构造时注册，Ready Layer
    不直接处理它。
- 配表/数值缺口：除 `xml/functions` 四行级别/vip/入口资源与
  `xml/function_rule` 703/704/707/709 规则文本外，没有任何匹配准备室配表：
  缺 roomID 生成/打包规则（仅客户端观察高 4 位 type）、房间结束时间
  `roomEndTime` 的计算与超时踢出、匹配服/跨服池与分组算法、队伍人数与阵营
  campID 分配、成员 status 0/1/2 的状态机与全员准备后的开战条件、`0x520a`
  重发/重连恢复、退出广播/房主转移/空房关闭、匹配失败重排与每日免费/购买次数
  （规则文本有次数但无 703/704/707 的列表/扣除证据）、四模式具体战斗编成与
  结算（707 卡拉狄加、709 双子整体尚未实现）。这些缺失正是准备室无法在单服
  单账号下由服务器生成可信成员列表/状态转换的根因。
- 服务端/schema 缺口：schema 仍为 v86，共 93 张业务表 `CREATE TABLE IF NOT EXISTS`
  （末张 `medal_progress`）；已有 `dragon`（`repository.cpp:692`）、
  `dragon_island`（`:712`）、`karos`（`:764`）、`karos_plane`（`:897`）只保存
  Karos/Dragon 单机日常次数、飞机、岛屿/矿点等，`domain.hpp:919/952` 只有
  `DragonState`/`KarosState`，没有 Galactica/Twins 状态；无任何房间/匹配队列/
  成员/准备状态表或角色列，`roomID/roomEndTime/members/isInReady` 均未落库。
  `world.hpp:2364` 也注明当前服务端按“一个始终开放窗口”的单机方式运行，
  `world.cpp` 没有 0x5211/0x5213 路由与 0x520a/0x520b/0x520e/0x5214 推送；
  `tools/vertical_slice.py`、`tools/persistence_check.py` 对这四个推送和两条
  请求均为零断言。
- 冻结理由与边界：四模式共用的匹配准备室由服务端匹配结果推送 `0x520a` 驱动，
  只有在跨服匹配/组队形成 5–10 人房间后才有意义；现有 Karos（22 条实现）与
  Dragon（15 条实现）单机路径直接查/打 `war_base_info` 与 `sc_fight_request`，
  从不推送 `0x520a`，若为本切片伪造单人房间会改变既有已验证入口/窗口语义；
  Galactica（18 桩）与 Twins（14 桩，切片 27 冻结）本体协议未实现，更无法
  完成房间→开战→结算闭环。两条请求彼此不构成独立可验收流程，单独写 handler
  只会返回无法被客户端房间状态消费的数据，属于空 handler。故 2 条保留
  generated stub，登记 §6 延期；无代码/schema 改动，基线维持
  `vertical_slice` 577 / `persistence_check` 543 / `stub_report --no-log`
  401 implemented + 855 stubs（仍 v86）。下一候选为 `PM_GuideFightManager`
  （1 条）。

## 4.66 登录页演示战/新手引导（`PM_GuideFightManager`）冻结（M54 A3 切片 55）

- 结论：取证冻结，不实现、不写空 handler。该 owner 只有 1 条协议请求
  `0x2722 cs_account_demo`，其唯一发送者 `TK_LayerFirstLogin::toShowDemo` 仅由
  `TK_LayerFirstLogin::AnimationCompletedCallback` 调用，而后者在当前客户端
  构建中没有调用者/回调注册路径；即使假定动画回调能触发，应答 `0x2723
  sc_account_demo` 必须是完整的 `sc_fight_request` 回放（`structDatas`：u16 战斗者数 +
  战斗者记录 + u32 动作数 + 动作记录 + u8 win），而当前配表没有任何演示战
  编成/动作脚本，服务端无从生成官方数据；1 条保留 generated stub 并登记
  `M54_CLOSURE_SCOPE.md` §6 延期。
- owner 与生成桩：`protocol.yaml:4062-4066` 收录 `cs_account_demo`
  （`owner: PM_GuideFightManager`、`cmd: 0x2722`、
  `request_params: ['unsigned char','unsigned char','unsigned short']`、
  `response_fields: []`）；`reverse/code/protocol.md:68-69` 记录期望应答
  `0x2723`，但该行不写 payload，`protocol.jsonl` 的 `sc_account_demo`
  处理器 payload 也为空。`src/generated_handlers.cpp:6024` 的
  `Handle_PM_GuideFightManager__cs_account_demo` 只读 u8/u8/u16 后返回
  `true`、不写 `out`，分发注册在 `:18042`；`src/world.cpp` 没有 `0x2722`
  路由，也没有 `0x2723` 推送。因 `ShouldAnswer` 默认放行，走 generated stub
  时 transport 会按请求 +1 发出**空体 `0x2723`**；`PM_GuideFightManager`
  构造时把 `0x2723` 注册到 `onServerMsgRecv`，客户端会直接把它交给
  `sc_account_demo`。`stub_report` 中该 owner 共 1 条桩。
- 入口与客户端链路：
  - 无独立 `xml/functions` 类型，`PM_FunctionManager::init` 不构造
    `PM_GuideFightManager`；它是登录页与角色创建/剧情引导共用的客户端单例。
    构造函数 `PM_GuideFightManager::PM_GuideFightManager @0x013eaaec` 解析
    `xml/description/trspecail.xml`（28 行专精文本/图标）、
    `xml/description/trspecail_character.xml`（4 组 trid × 3 张角色卡）和
    `xml/ger_choice.xml`（4 个初始精灵选项），并向 `SocketClient` 注册
    响应对象 `0x2723` → `onServerMsgRecv`。
  - `PM_GuideFightManager::cs_account_demo @0x013ea048` 的唯一调用者是
    `TK_LayerFirstLogin::toShowDemo @0x01dfe1b0`：先把 `param_1` 存入
    `+0xa4`、弹 20 秒 loading 提示，再写请求
    `{u8 0, u16 0x2722, u8 param_1, u8 param_2, u16 param_3}` 并把期望
    应答设为 `0x2723`。`toShowDemo` 先把 `currentGuideIndex` 置 `1`，再以
    固定实参 `(1, 0, 0)` 调用 `cs_account_demo`。全代码库中
    `toShowDemo` 的唯一调用者是
    `TK_LayerFirstLogin::AnimationCompletedCallback @0x01e08208`；该回调
    先通过虚槽 `+0x1a8` 显示文本 id `0x7c6`，再
    `CCCallFunc::create(this, toShowDemo)` + `runAction`。
  - `AnimationCompletedCallback` 在 `reverse/code/index.jsonl` 中
    `callers: []`。`TK_LayerFirstLogin::init @0x01e0a0c4` 新建 CCBReader 读取
    `ccbfiles/gui_login_first.ccbi` 后只保存根节点并 addChild，从未调用
    `CCBReader::getAnimationManager` 或
    `CCBAnimationManager::setAnimationCompletedCallback`；`onEnter` 只注册
    `loadingProgress` 观察者；`onExit @0x01e0a370` 在 `+0x200` 非空时调用
    `setAnimationCompletedCallback(*(this+0x200), nullptr)`，但构造函数把
    `+0x200` 清零，反汇编实际 `onAssignCCBMemberVariable @0x01dfd6c4`
    （1896 B，索引里 callees 只有 `strcmp`/`__dynamic_cast`/
    `__android_log_print`）仅按成员名保存节点指针，没有写入 `+0x200`，也没有
    设置动画完成回调。因此当前构建不存在发出 `0x2722` 的路径（死登录页残留），
    `0x2723` 也不会实际进入 `sc_account_demo`。
  - 若仅按回调语义假设它能触发：`PM_GuideFightManager::onServerMsgRecv
    @0x013eafec` 跳过头 3 字节并读 u16，等于 `0x2723` 时调用
    `sc_account_demo`。`PM_GuideFightManager::sc_account_demo @0x013eaf0c`
    清空消息框，构造 `TK_NetStructFight` 并调用
    `TK_NetStructFight::sc_fight_request @0x01e9bcb4` → `structDatas
    @0x01e9b334`，即缓冲体第一字节就是完整 `sc_fight_request` 回放
    （`u16 fighterCount` + 每战斗者 62 字节记录 + `u32 actionCount` +
    变长动作记录 + `u8 win`），没有 status/包裹字节；随后它**覆写**
    `sc_fight+0x1c = 0x17`，读取 `getCurrentGuideIndex()`（`toShowDemo` 已置
    1），以 `PM_LayerDoubleBattle::scene(fight,0,0,nullptr,0,nullptr,1)`
    替换当前场景。
  - `PM_LayerDoubleBattle::init @0x0156b6e8` 在
    `*(sc_fight+0x1c)==0x17` 时加载
    `ccbfiles/obj_tutorial_skip_create.ccbi` 跳过按钮（`+0x4258=2`、隐藏
    `+0x4230`），否则走 VIP/等级对应的普通战斗 UI；`param_7` 存入
    `+0x428c`。`onSkipClicked @0x01567498` 按 `+0x428c` 分流：
    `1 → TK_SceneRoleCreate::scene`，`2 → PM_LayerSelectMonster::scene`。
    `delayOver @0x01569c78` 对 `0x17` 只切回登录 BGM（配置索引 0）、清理
    贴图缓存并安排 2 秒后的 `whenDelayOver` 置位，不创建任何结算/奖励面板，
    也不发协议。即这是角色创建前的脚本演示战，不是带奖励结算的账号玩法。
  - 该管理器的其余客户端职责同样不提供演示战数据：
    `TK_ActionManager::playKillTheAnimation` 对动作 id `0xc9`/`0xcb` 设置
    静态 `m_bIsGuide=1` 并调用 `playPlot`/`playVideo`（`playPlot` 置状态 1、
    存剧情 id `+0x28` 并创建 `PM_LayerStoryPlayer` 指向自己；`playVideo` 置
    状态 2、视频索引 `+0x9c` 并调用 `NSGameHelper::playGuideVideo`）；
    `NSGameHelper::GotoCreateRole` / `JniDataExchangeHelp::GotoCreateRole`
    检查 `m_bIsGuide` 并走 `goReStart`；`goReStart` 在状态 1 且剧情 id
    `79999` 时清缓存并切 `PM_LayerSelectMonster::scene`，否则恢复
    `TK_ActionManager`。角色创建界面（`PM_LayerSelectMonster::init`、
    `PM_NodeRoleCreateNature::init`、`TK_SceneRoleCreate::displayTrDetail`）
    也只读取专精文本/角色卡和 `ger_choice` 选项。
- 配表/数值缺口：当前构建没有任何演示战配表或脚本。`trspecail` 是 28 行
  训练师专精描述/图标（24 条主动/被动技能文本仍为 `%%d%%` 占位符），
  `trspecail_character` 是 12 张专精说明卡，`ger_choice` 只有 4 个
  `typeid/megaid/nameico/des` 初始精灵选项；`xml/doublebattle` 是 7 段位
  PvP 排行奖励表（青铜/白银等），与登录演示战无关。没有任何表给出演示战
  双方精灵/等级/属性、技能或动作脚本、背景图、胜负结果或 `0x17` 与请求
  三个字段的映射；`sc_account_demo` 本身只读取 `currentGuideIndex`，请求的
  `param_1` 仅被保存到 `+0xa4`，其余字段不参与响应构造。服务端在登录前也
  没有账号角色可用于生成合法双方战斗者，任何 `sc_fight_request` 回放都只能
  凭空编造。
- 服务端/schema 缺口：schema 仍为 v86，共 93 张业务表
  `CREATE TABLE IF NOT EXISTS`；现有 `role.guide_state`（u16）只服务
  `0x2798/0x27A9/0x27AB` 的新手引导进度透传，与 `cs_account_demo` 无关；
  没有演示战表、引导战斗状态或登录前会话数据。`world.cpp` 未路由
  `0x2722`、未推送 `0x2723`；`tools/vertical_slice.py` 与
  `tools/persistence_check.py` 对 `0x2722/0x2723` 均为零断言。当前空体
  generated 应答不仅无意义，还会让 `structDatas` 在首个
  `SerBuffer::ReadUINT16` 失败后按未初始化的战斗者计数继续分配/追加链表，
  不能作为“安全空 handler”。
- 冻结理由与边界：唯一发送点位于已断开的登录页 CCB 动画完成回调，当前
  客户端构建没有任何注册/赋值路径；即使补触发，应答也必须是完整且无官方
  配表依据的 `sc_fight_request` 演示战回放，且它只是一次进入
  `PM_LayerDoubleBattle` 的本地演示而非带状态/奖励的独立协议闭环。按规则
  1 条保留 generated stub、登记 §6，不写空 handler；无代码/schema 改动，
  基线维持 `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。下一候选为
  `PM_LayerDungeonUnit`（1 条）。

## 4.67 冒险（`xml/functions` type 303「冒险」，内部类 `PM_LayerDungeonUnit`）冻结（M54 A3 切片 56）

- 结论：取证冻结，不实现、不写空 handler。该 owner 只有 1 条协议请求
  `0x27e0 cs_battle_perfect_reward`，期望应答 `0x27e1 sc_battlt_perfect_reward`
  （客户端符号拼写如此）只读一个 `u8 status`。发送函数
  `PM_LayerDungeonUnit::cs_battle_perfect_reward @0x0159a7b8` 在
  `reverse/code/index.jsonl` 中 `callers=[]`，全库反编译代码无调用点，也不在
  `PM_LayerDungeonUnit::onResolveCCBCCMenuItemSelector`（只解析
  `onCloseClick/onBuyEnergeClick/onChargeClick/onBossBoxClick/onPreChapterClick/
  onNextChapterClick/onPlotSkipClick`）或 `onResolveCCBCCControlSelector`（空实现）
  中；`onGetRewardClicked` 只发 `cs_battle_star_reward`，`requestBattle`/`toFight`/
  `sc_battle_challenge` 也不发 `0x27e0`，当前构建不存在发送路径。1 条保留
  generated stub 并登记 `M54_CLOSURE_SCOPE.md` §6 延期。
- owner 与生成桩：`protocol.yaml:4827-4831` 收录
  `cs_battle_perfect_reward`（owner `PM_LayerDungeonUnit`、`cmd: 0x27e0`、
  `request_params: []`、`response_fields: []`），把请求和应答字段都记成空；
  按客户端反编译，请求实际写 `{u8 0,u16 0x27e0,u16 chapterId}`（`chapterId` 取
  data source `PM_ChapterInterface::getChapterId` 的 `+0x2c`，与
  `reverse/code/protocol.md:165-166`、`protocol.jsonl:154-155` 的 u16 → u8 一致）。
  `src/generated_handlers.cpp:7013-7019` 的
  `Handle_PM_LayerDungeonUnit__cs_battle_perfect_reward` 不读参数、不写 `out`，
  直接返回 `true`，分发注册在 `:18121`；`src/world.cpp` 没有 `0x27E0` 路由、
  也没有 `0x27E1` 推送。因 `ShouldAnswer` 默认放行，走 generated stub 时
  transport 会发出**空体 `0x27E1`**，而客户端 `sc_battlt_perfect_reward`
  直接盲读 `u8 status`；只是当前客户端不能发出该请求，空响应不会实际触达。
- 入口与客户端链路：
  - `xml/functions:90` 只有 type 303「冒险」`level=1`，`xml/courtmoudle` 无 303
    入口，`xml/function_rule` 无 type 303 规则；`PM_FunctionManager::init` 把
    type 303 注册为 `PM_AbsolvedInterface`，其 `createFunctionDialog` 构造
    `PM_LayerAbsolvedIland`（现代章节岛界面），而非旧的 `PM_LayerDungeonUnit`。
    章节节点 `PM_NodeAbsolvedIland::goAction` 经
    `PM_ChapterInterface::onEntryClicked` 发 `0x27db cs_battle_info`，
    `sc_battle_info` 后调用 `PM_ChapterInterface::enterChapter`，再经虚槽
    `createFunctionDialog` 构造 `PM_LayerDungeonUnit`；即类本身可由章节点击
    进入，但完美奖励命令仍无任何 UI/selector 触发点。
  - `PM_LayerDungeonUnit::cs_battle_perfect_reward @0x0159a7b8` 先要求
    `this+0x1c0` 可 `__dynamic_cast` 到 `PM_ChapterInterface`，随后注册响应对象
    `0x27e1` 并写 `{u8 0,u16 0x27e0,u16 chapterId}`。
    `sc_battlt_perfect_reward @0x0159d864`（`onServerMsgRecv.c:259 case 0x27e1`）
    先注销 `0x27e1` 再读 `u8 status`：status 1 调用空的 `showReward`、对
    `PM_BattleInfo::setPerfect(1)`（写 `+0x20`）并调用 `this+0x210` 虚槽
    `+0x428`；status 2/3 仅按文本 id `10000175/10000176` 弹提示，最后
    `goMessageShow`。
  - `PM_LayerDungeonUnit::showReward @0x0159a904` 只有 4 字节 `return;`；
    `PM_BattleInfo::setPerfect @0x015978c4` 写 `+0x20=1`，而
    `PM_BattleInfo::getPerfect @0x01cc9684` 的 `callers=[]`、全库无读取者。
    同时 `PM_BattleInfo::updateInfo @0x01cca0f8` 已从 `0x27dc sc_battle_info`
    应答读取 `u8 perfect` 写入 `+0x20`；服务端 `World::OnBattleInfo`
    也已经按 `ChapterPerfect` 下发该标志。该请求/应答
    只是重复设置同一标志，既无奖励展示也无新状态。
- 配表/数值缺口：`xml/chapter` 现有 `chapter_<id>` 副本参数
  （`ID/Number/Name/costenergy/maxtimes/coin/exprole/expgeneral/dropitem1/
  dropitem2/boss_postion/addMorale/dungeon_icon/dungeon_level`）、
  `chapterlist`、`chapterreward`、`chapter_special`、`adventurelist`、
  `boss_reward`（按 `chapterID/dungeonID` 的 boss 宝箱奖励）与 `dungeon_box`；
  在 `reverse/work/decoded_xb/xml/chapter`、`functions`、`function_rule`、
  `courtmoudle` 中检索 `perfect` 零命中。没有完美奖励条件（无死亡/回合/通关
  约束）、奖励物品与数量、发奖次数或状态 2/3 的触发配置；客户端 `showReward`
  本身为空，官方配表也不存在任何可结算数值，服务端即使按 `ChapterPerfect`
  回 `status=1` 也只是重复 `0x27dc` 已给出的字节。
- 服务端/schema 缺口：schema 仍 v86（`src/repository.cpp:75`，共 93 张业务表
  `CREATE TABLE IF NOT EXISTS`）；既有 `dungeon_clear(role_id,dungeon_id,stars,
  best_rounds,updated_at)` 与 `dungeon_attempt(...)` 只记录副本通关星数/挑战次数，
  `Role::dungeon_clears`/`dungeon_attempts` 与 `ChapterPerfect()`
  仅用于 `0x27db` 的 perfect 标志，没有完美奖励领取状态。
  `src/world.cpp` 无 `0x27E0` 处理与 `0x27E1` 推送，`tools/vertical_slice.py`、
  `tools/persistence_check.py` 对两命令零断言；无可信单人单服奖励闭环，新增
  handler 只能伪造或回显状态，不能产生任何持久化/奖励效果。
- 冻结理由与边界：发送函数在全代码库零调用且不在任何 CCB selector；客户端
  消费端 `showReward` 为空、`getPerfect` 零读取，且 `0x27dc` 已经携带同一
  perfect 标志；配表没有 perfect 奖励条件、物品、数量或领取表，服务端/客户端
  均无奖励闭环；`protocol.yaml` 把请求与应答都误记为空并导致空体 `0x27E1`
  应答。按规则 1 条保留 generated stub、登记 §6，不写空 handler；无代码/schema
  改动，基线维持 `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。下一候选为
  `PM_DojangManager`（4 条）。

## 4.68 冒险 Boss 奖励信息（`xml/functions` type 303「冒险」，内部类 `PM_AbsolvedInterface`）冻结（M54 A3 切片 57）

- 结论：取证冻结，不实现、不写空 handler。该 owner 其余协议
  （`0x27d9/0x27db/0x27de/0x27fe/0x2801/0x2803` 等）均已落地，仅剩
  `0x27f3 cs_battle_get_boss_reward_info`（期望 `0x27f4`）1 条 stub。切片 56
  末尾记录的下一候选 `PM_DojangManager` 4 条经复核已由 M11 全部落地（schema
  v13/v14 `dojang_clear`/`dojang_daily`、`world.cpp` 四个 handler、
  `vertical_slice.py` 6c-6f、`persistence_check.py` phase 10-13、真机验），
  当前没有剩余 stub，不计入 A3b 桩，故切片 57 转为冻结本条。
- 入口与可达性：`xml/functions:90` 只有 type 303「冒险」`level=1`，
  `xml/courtmoudle` 无 303 入口、`xml/function_rule` 无 303 规则；
  `PM_FunctionManager::init` 把 type 303 注册为 `PM_AbsolvedInterface`，其
  `createFunctionDialog` 构造 `PM_LayerAbsolvedIland`（章节岛界面）。发送函数
  `PM_AbsolvedInterface::cs_battle_get_boss_reward_info @0x012886d8` 在
  `reverse/code/index.jsonl` 中 `callers=[]`，全库反编译代码只有定义、没有
  调用点；Boss 宝箱实际路径 `PM_NodeAbsolvedIland::onBossBoxClick` →
  `onBossBoxCommit` 及 `PM_LayerDungeonUnit::onBossBoxClick` →
  `onBossBoxConmmit` 都调用 `cs_battle_obtain_boss_reward`（`0x27f1`），
  从不发送 `0x27f3`；`PM_NodeAbsolvedIland::initBossBoxReward` 直接读本地
  `xml/chapter/boss_reward.xml`，也不需要该查询。
- 线序与客户端消费：请求写
  `{u8 0,u16 0x27f3,u8 param1,u16 param2,u16 param3}` 并把期望应答 cmd 设为
  `0x27f4`。`PM_NodeAbsolvedIland::PM_NodeAbsolvedIland @0x01a2e674` 注册
  `0x27f4` 响应对象，`PM_NodeAbsolvedIland::onServerMsgRecv @0x01a2d284`
  的 `local_8c == 0x27f4` 分支读 `u8 status`、跳过 `u8`、读 `u16 chapterId`：
  仅 status 为 4/5/6 且 `chapterId == this+0x268` 时写 `this+0x288` 并切换
  宝箱按钮节点显示，其他值直接跳过；
  `PM_AbsolvedInterface::onServerMsgRecv` 并没有 `0x27f4` case。
  `protocol.yaml:444-449` 把 `cs_battle_get_boss_reward_info` 的
  `request_params` 记为 u8/u16/u16、`response_fields: []`，未收录 `0x27f4`
  布局；`src/generated_handlers.cpp:644-656` 读三参数后直接返回 `true`、
  不写 `out`，注册在 `:17646`。`ShouldAnswer` 默认放行且
  `ResponseCommandFor(0x27f3)` 走默认 `+1`，generated stub 会发出空体
  `0x27f4`，而客户端该分支对三字段是盲读，若触达会使用未初始化栈值；只是
  当前客户端无任何发送路径，空响应不会实际发出。
- 配表与既有服务端状态：`xml/chapter/boss_reward` 含 190 个 `<bossreward>`
  （190 个 `<dungeon>`、765 条 `<reward>`，覆盖 chapterID 1001..3090），
  客户端 `PM_NodeAbsolvedIland/PM_LayerDungeonUnit::initBossBoxReward` 与
  服务端 `Catalog`（`src/catalog.cpp:2061` 起）都解析为
  `StageProto::boss_rewards` / `boss_dungeon_id`，没有独立的 Boss 奖励信息表。
  服务端 `OnBattleProgress 0x27d9→0x27da` 已按
  `BossRewardClaimed(chapter)` + `DungeonStars(boss_dungeon_id)` 下发每章
  Boss 宝箱状态 4/5/6，客户端 `PM_AbsolvedInterface::sc_battle_progress` 交给
  `PM_ChapterInterface::setBossBoxState`，`PM_NodeAbsolvedIland::setObject`
  也直接读该状态；领取链路 `OnBattleObtainBossReward 0x27f1→0x27f2` 已从同一
  `boss_rewards` 发奖并写 `chapter_reward.boss_claimed`（schema v7）。因此
  `0x27f3` 查询的状态没有独立数据源，也没有新的奖励或状态可产生。
- 服务端/schema 缺口：schema 仍 v86（`src/repository.cpp:75`，93 张业务表
  `CREATE TABLE IF NOT EXISTS`）；`src/world.cpp` 有 `0x27D9/0x27DB/0x27F1`
  等路由，但没有 `0x27F3` 路由、没有 `0x27F4` 推送；
  `tools/vertical_slice.py`/`tools/persistence_check.py` 对两命令零断言。
  发送函数 `callers=[]` 且全库零调用，客户端消费端仅做状态覆盖而状态已由
  `0x27da` 下发，现有 `chapter_reward.boss_claimed` 与 `boss_reward` 配表已
  支撑真实领取闭环；保留 generated stub、登记 §6，不写空 handler。无代码/
  schema 改动，基线维持 `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。下一候选为
  `PM_ConquestManager`（19 条）。

## 4.69 征服之岛（`xml/functions` type 728「征服之岛」，内部类 `PM_ConquestManager`）冻结（M54 A3 切片 58）

- 结论：取证冻结，不实现、不写空 handler。该 owner 共 19 条请求
  （`0x53fd..0x542e`）全为 generated stub，无任何 handler/schema/测试接线。规则
  与协议对应 10V10 跨服战场：1 人单排或 2～5 人队长报名、每场 30 分钟、双方
  各守 BOSS、7 据点 6 属性、击杀/血量/据点胜负、赛后荣誉邮件与荣誉商店；依赖
  跨服匹配、双阵营 10 人房间与战场会话、双方 BOSS/据点/玩家的实时同步，单服
  单账号无可信状态来源，19 条均登记 §6 延期。
- 入口与可达性：
  - `xml/functions:124` type 728「征服之岛」`level=70 vip=1`（`functions:148`
    restricts 同步 70 级），`xml/courtmoudle:67` 入口
    `obj_entrance_conquest.ccbi` unlocklv=70，`xml/function_rule:82` 规则文本
    为 10V10 跨服战场 / 单排或 2～5 人队长报名 / 每天 1 次免费 + 钻石购买 3 次
    / 30 分钟 / 双方 BOSS / 7 据点 6 属性 / 3 据点状态 / 30 秒复活 / 邮件荣誉与
    荣誉商店。
  - `PM_FunctionManager::taskFunctionJump.c:1171` 对 `param_1 == 0x2d8`(728)
    调 `PM_LayerUnionPlaneSign::onConquestClick @0x0197c350`；该函数检查
    restrict 等级与 `getHasShow()` 后发送 `0x5401 cs_conquerisland_info` +
    `0x5406 cs_conquerisland_war_base_info`。`PM_FlyMain::onConquestClick`
    同样发送两条；`TK_SceneLoading::initDataOnFrame` 进场景时还发
    `0x5424 cs_conquerisland_get_talk`。`PM_LayerUnionPlaneSign::onStartMatchClick`
    已报名状态下发 `0x541e self`，`PM_LayerConquestOpen` 收 `0x541f` 后创建
    `PM_LayerConquestMain`。
  - 发送点（`reverse/code/readable/PM_ConquestManager/cs_*.c` 头注释与
    `protocol.jsonl`）：`sign/unrequest/self`←onStartMatchClick 等、`buy`←goBuy、
    `info/war_base_info`←onConquestClick+FlyMain+SceneLoading、`role_dtl`←
    NodeConquestAirCraft onLookClick、`centre_dtl`←NodeConquestAirCraft
    ticktime/upDatePlane+LayerConquestMain goInRes+NodeConquestBoss onEnterClick、
    `move`←NodeConquestBoss/BossTeam onGoClick、`stop/attack`←NodeConquestAirCraft
    onStopClick/onFightClick、`centre_occupy`←LayerConquestRes onRabClick、
    `reborn`←LayerConquestMain onRebornClick、`replay`←TK_SceneGame rePlay+
    NodeMegawarReport onCheckClick、`get_rank`←LayerConquestChat onReportClick、
    `talk`←LayerConquestChat onCommitClicked、`use_plane_skill`←
    NodePlaneSkillButton ccTouchEnded、`use_plane_laser`←NodeLightPole/Model
    checkTargetCurrentPos。19 条都有客户端发送点，但全部位于战场/聊天/据点 UI，
    进入前必须由跨服匹配与 `0x5407 war_base_info` 建立战场，单机无输入源。
- 线序与客户端消费：
  - `PM_ConquestManager::onServerMsgRecv @0x01327974` 分发
    0x53fe/0x5400/0x5402/0x5404/0x5405/0x5407/0x5409/0x540b/0x540d/0x540f/
    0x5411/0x5413/0x5415/0x5417/0x5418/0x541f/0x5421/0x5425/0x5426/0x5427/
    0x5429/0x542b/0x542c；另有 `PM_LayerConquestMain::onServerMsgRecv`
    （0x5409/0x540b/0x540f/0x5417/0x5418/0x5426/0x542a/0x542c/0x542d）、
    `PM_LayerConquestRes::onServerMsgRecv`（0x5409/0x5411/0x5413/0x5417/
    0x5418/0x5426/0x542c/0x542d）、`PM_LayerConquestChat::onServerMsgRecv`
    （0x5418/0x5421/0x5426/0x5427）、`PM_LayerConquestSign::onServerMsgRecv`
    （0x53fe/0x5400/0x5404/0x5405/0x5407）、`PM_LayerConquestOpen::onServerMsgRecv`
    （0x541f）。
  - 核心结构：`PM_ConquestPlayer::create @0x01326410` 读大块变长玩家状态
    （serverID/roleID/String name/roleLevel/fly/u128 fightPower 等前缀 + 技能表
    Rb_tree），被 war_base_info/self/update_war 复用；`PM_ConquestCenter::create
    @0x01323530` 读 `{u8 centerID,owner,attackNum,defenderNum,buffID,u16 hp*10?,
    u16 hpAdd*10?,u32 ownSec}`；`PM_ConquestBoss::create @0x01323a40` 读
    `{u8 bossID,u16×6 百分比/加成(含 *10 血量),u64 hpMax,u64 hp,u16 level,
    u8 type}`；`sc_conquerisland_war_base_info @0x01326a74` 先读 `u8 status`，
    status==1 时清空三容器并读 `u32 timeEnd + u16×4(速率/10)`，再依次读
    `u16 count×Center / u16 count×Player / u16 count×Boss / u16 count×Bomb`；
    `sc_conquerisland_self @0x01326f54` 直接 `PM_ConquestPlayer::create` +
    `u16 count×PM_Carlos_BaseSkill` 并设 `myType`；`sc_conquerisland_info
    @0x01321308` 为 `u16×5（含 times/leftBuyTime/count）+ count×u32 + u32
    winNeedGas + u8 + u32`；`sc_conquerisland_sign @0x01320de8` 为
    `{u8 status,u32 times}`，`sc_conquerisland_buy @0x0132103c` 为
    `{u8 status,u16,u16 leftBuyTime}`；`sc_conquerisland_update_war
    @0x0132776c` 为三段 `u16 count` 玩家/据点/BOSS 增量；
    `sc_conquerisland_get_talk/sc_talk` 与 rank 列表分别复用
    `PM_Carlos_Talk::create` / `PM_ConquestFightRank::create`（`{u32 serverID,
    u32 roleID,String name,u16 roleLevel,u16 killNum,u16 centreNum,
    u64 bossDamage}`）。`PM_ConquestManager::initXml @0x01325498` 解析
    `xml/item/conquerisland` 的 7 个 `<mine>` 模板。
  - `protocol.yaml:1659-1830` 收录 19 条 cs 请求，但多处与客户端线序不符：
    `attack` 记 `int,int,signed char` 实际写 u32,u32,u8；
    `move/centre_dtl/centre_occupy` 记 `signed char` 实际写 u8（generated
    handler 因此不读入参）；`use_plane_laser` 记空请求/空应答，实际写
    `u16 count + count×(u32,u32)` 且期望 `0x542f`；`info` 记 5×u16+2×u32+u8+u32
    漏掉中间 `count×u32`；`self` 只记 `u16` 实际是完整 Player+技能数组；
    `war_base_info` 只记 10 个标量漏 4 段 count 数组；`use_plane_skill` 两个
    u32 的协议顺序与函数参数相反。另 `0x5423 cs_conquerisland_talk` 客户端期望
    `0x5427 sc_conquerisland_talk`（非 +1，且中间 0x5424/0x5425/0x5426 另有
    命令），但 `include/pkq/frame.hpp` 的 `ResponseCommandFor` 未映射，
    generated stub 会按默认 `+1` 发 `0x5424`。`src/generated_handlers.cpp:2555-2770`
    的 19 个 stub 仅 printf 并写零响应（`attack/move/centre_*` 还因 signed char
    未解析不读入参），`ShouldAnswer` 默认放行，客户端对上述变量长结构盲读会得到
    零计数/错位数据。未在 protocol.yaml 单列的推送/应答还有
    `0x5405 time_update(u16)`、`0x5418 update_war`、`0x5426`、
    `0x542a transport_effect(u32,u32,u8)`、`0x542b bomb_invalid(u16,u32,u32,u8)`、
    `0x542c bomb_new`、`0x542d`（四 u32+u8）。
- 配表/数值缺口：`xml/item/conquerisland` 只有 `<mines>` 顶层美术/血条资源属性
  （res*4/start/boss_* 贴图与名称等）及 7 条 `<mine>` 条目（`Id/islandResource/
  gerResource/resourceBg/mine_name`，斗狼迷窟/疾风屿/光之隐泉/暴炎峡湾/龟谷遗迹/
  复活节岛），没有任何坐标、半径、属性数值、守军或 BOSS 编成；规则 728 的 6 种
  据点属性（伤害×2、速度+30%、BOSS HP+25%、暴击 25%、受伤-50%、中心复活点）
  只有文本、无 buff id/数值/作用范围表；`xml/reward` 无 `function_type=728`
  任何排名/场次奖励（仅 703 卡洛斯有 8 档排名奖励），`xml/email_system:177-184`
  只有 1138-1141 四段胜/负/平/挂机文案（`@(0)@` 荣誉点数由服务端填），
  `xml/item/item:8611` 有 20040 荣誉（荣誉商店货币），`xml/growtask:1624-1639`
  有 4 个 `funtype=708` 征服之岛对 BOSS 伤害任务（10K/100K/300K/1M）也无服务端
  进度来源；缺跨服匹配池/赛季/每日次数与购买价格/队列与开战时间/双方阵营与
  复活点/据点与 BOSS 数值/飞机平衡/战场回放与荣誉结算公式/荣誉商店清单等全部
  配表。
- 服务端/schema 缺口：schema 仍 v86（`src/repository.cpp:75`，93 张业务表
  `CREATE TABLE IF NOT EXISTS`，末张 `medal_progress`）；没有 conquest 表、
  角色列或内存结构，`src/world.cpp` 无 `0x53FD..0x542E` 任何路由/推送，
  `include/pkq/world.hpp` 无相关常量；`tools/vertical_slice.py` 与
  `tools/persistence_check.py` 零命中；`stub_report --no-log` 中该 owner 19 条
  全部为 stub（总基线 1256 命令 / 401 implemented / 855 stubs）。跨服 10V10
  需要匹配服、两个 10 人阵营、共享据点/双方 BOSS 血量与 30 分钟计时、实时
  移动/攻击/占领/技能同步与赛后邮件，单服单账号无法构造可信对手/队友或权威
  战场状态；写空 handler 也只能返回伪造数据。
- 冻结理由与边界：19 条请求全部依赖跨服匹配与多人战场会话，无任何官方配表
  给出匹配/据点/BOSS/奖励数值，也无单机单人闭环入口（`onConquestClick` 可查
  信息，但战场状态由跨服推送 `0x5418/0x542a..0x542d` 驱动）。按 A 口径不实现
  跨服玩法，19 条保留 generated stub 并登记 §6；无代码/schema 改动，基线维持
  `vertical_slice` 577 / `persistence_check` 543 / `stub_report --no-log`
  401 implemented + 855 stubs（仍 v86）。下一候选为 `PM_GalacticaManager`
  （18 条）。

## 4.70 卡拉狄加（`xml/functions` type 707「卡拉狄加」，内部类 `PM_GalacticaManager`）冻结（M54 A3 切片 59）

- 结论：取证冻结，不实现、不写空 handler。该 owner 共 18 条请求
  （`0x3c8d..0x3cc5`）全为 generated stub，无任何 handler/schema/测试接线。规则
  与协议对应 10V10 跨服战场：1 人单排或 2～5 人队长报名、每天 1 次免费 +
  钻石购买 3 次、每场 30 分钟、2 个复活点 + 7 艘资源舰（1 母舰/2 巡洋舰/4 驱逐舰）、
  登舰送资源回己方复活点得分（母舰 300/巡洋舰 180/驱逐舰 60）、击杀 1 分、先到
  500 分或时间到分高者胜、30 秒复活、赛后邮件荣誉与荣誉商店；依赖跨服匹配、
  双阵营 10 人会话、资源舰归属/停机坪/人数驱动移动与实时战斗同步，单服单账号
  无可信状态来源，18 条均登记 §6 延期。
- 入口与可达性：
  - `xml/functions:120` type 707「卡拉狄加」`level=50 vip=1`（`functions:144`
    restrict 同步 50 级），`xml/courtmoudle:65` 入口 `obj_entrance_galatica.ccbi`
    unlocklv=50，`xml/function_rule:48` 规则文本为 10V10 跨服战场 / 1 人单排或
    2～5 人队长报名 / 每日 1 次免费 + 购买 3 次 / 30 分钟 / 2 复活点 + 7 资源舰
    （1 母舰 2 巡洋舰 4 驱逐舰）/ 资源舰向登舰人数多的一方移动 / 停机坪满则留
    公共降落点 / 送达得分 300/180/60 + 击杀 1 分 / 500 分或时间到分高者胜 /
    死亡回己方复活点 30 秒复活 / 购买累计次数下月清零 / 永久飞机改造槽位。
  - `PM_FunctionManager::taskFunctionJump.c:1201` 对 `param_1 == 0x2c3`(707) 调
    `PM_LayerUnionPlaneSign::onGalaticClick @0x0197c69c`；该函数校验 restrict
    等级后发 `0x3c8d cs_galatica_info`，若 `!getIsInReady()` 再发
    `0x3c9e cs_galatica_war_base_info`，若已进入准备室则挂
    `PM_ReadyKarosAndGalaticaLayer::create(2)`（切片 54 匹配准备室，客户端由
    `0x520a sc_match_room_init` 驱动，服务端亦未实现）。
    `PM_FlyMain::onGalacticaClick @0x013a2704` 同样发 info/war_base_info（ready
    时同样开准备室）；`PM_LayerHome::onGalacticaClick @0x016e6ba4`、
    `TK_SceneLoading::initDataOnFrame` 与 `PM_LayerGalacticaMain::onEnter @0x0167073c`
    也发 info/war_base_info，`TK_SceneLoading` 另发 `0x3cb3 get_talk`，
    `PM_LayerGalaticaChat::goLayer` 也发 war_base_info。`PM_LayerGalacticaOpen::init`
    播放 `ccbfiles/gui_galactica_cartoon_in.ccbi`，`onOver` 发 `0x3ca0 self`，
    `onServerMsgRecv` 收 `0x3ca1` 后创建 `PM_LayerGalacticaMain` 并挂到场景 tag
    `0x65`。`PM_LayerUnionPlaneSign::onStartMatchClick` 发
    `0x3c8f sign`/`0x3cbb unrequest`/`0x3ca0 self`，`goBuy` 发 `0x3c91 buy`。
  - 其余发送点均在战场/聊天 UI：`mov←PM_NodeGalacticaResouce::onGoClick`、
    `mov_in←PM_NodeGalacticaResouce::onEnterClick`、`attack←PM_NodeGalactiaAirCraft::onFightClick`、
    `dtl←PM_NodeGalactiaAirCraft::onLookClick`、`mov_stop←PM_NodeGalactiaAirCraft::onStopClick`、
    `replay←TK_SceneGame::rePlay/PM_NodeMegawarReport::onCheckClick`、
    `reborn←PM_LayerGalacticaMain::onRebornClick`、
    `talk←PM_LayerGalaticaChat::onCommitClicked`、
    `get_talk/TK_SceneLoading`、`get_rank←PM_LayerGalaticaChat::onReportClick`、
    `use_plane_skill←PM_NodePlaneSkillButton::ccTouchEnded`、
    `use_plane_laser←PM_NodeLightPole::checkTargetCurrentPos`。这些 UI 只在收到
    `0x3c9f war_base_info`/`0x3ca1 self` 建立战场后存在，单服单账号无输入源。
- 线序与客户端消费：
  - `PM_GalacticaManager::PM_GalacticaManager @0x013c14c0` 注册响应对象
    0x3c8e/0x3c90/0x3c92/0x3c93/0x3c9c/0x3c9f/0x3ca1/0x3ca3/0x3ca5/0x3ca6/
    0x3ca8/0x3caa/0x3cac/0x3cae/0x3cb4/0x3cb6/0x3cb7/0x3cb8/0x3cba/0x3cbc/0x3cbe/
    0x3cc0/0x3cc2/0x3cc3 到同一个 `onServerMsgRecv @0x013c2e1c`，并调用
    `initEndPointTemplete @0x013c1028` 读取 `xml/item/galacticamine.xml`。
    `PM_LayerGalacticaMain::onServerMsgRecv @0x0166d2e8` 另分派
    0x3c9f/0x3ca3/0x3ca6/0x3ca8/0x3caa/0x3cac/0x3cb8/0x3cc1/0x3cc3/0x3cc4；
    `PM_LayerGalaticaChat::onServerMsgRecv @0x015202a0` 分派
    0x3c9c/0x3c9f/0x3cb6/0x3cb7/0x3cb8；`PM_LayerGalacticaSign::onServerMsgRecv
    @0x016722cc` 分派 0x3c90/0x3c92/0x3c93/0x3c9f/0x3cbc 与准备室推送
    0x520a/0x520e/0x5214；`PM_LayerGalacticaOpen::onServerMsgRecv @0x01670a58`
    只处理 0x3ca1。
  - 核心结构：`sc_galatiac_info @0x013bd1ec`（符号拼写如此）读
    `u16×4 + u16 count×u32 + u32 + u8 + u32` 并写 `+0x198..+0x1cc`；
    `sc_galatica_sign @0x013bd4b8` 读 `u8 status` 并设/清 `isSign`；
    `sc_galatica_buy @0x013bd9fc` 读 `u8 status`（status 0 再读 `u16×2` 并
    `times+1`）；`sc_galatica_times_update @0x013bdb78` 读 `u16` 写 `times`；
    `sc_galatica_self @0x013c2c48` 读 `PM_Galactica_Player_s::create` 后读
    `u16 count×PM_Carlos_BaseSkill` 并设 `selfServerID/selfRoleID`；
    `sc_galatica_war_base_info @0x013c2754` 先读 `u8 status`，status==1 时清空
    Res/Player/Home 容器并读 `u32 + u16×4(速率/10)`，再依次读
    `u16 count×PM_GalacticaRes / u16 count×PM_Galactica_Player /
    u16 count×PM_Galactica_Home / u32×2 / u16 count×PM_Carlos_Bomb`；
    `PM_GalacticaRes::create @0x013bc124`（含 id/moveTarget/maxNum/pos/血量/
    value/startSec/增速/防守者列表/占点时间）、`PM_Galactica_Home::create
    @0x013bc704`（homeID/type/u16 length×u8 mineIDs/pos）、
    `PM_Galactica_Mine_s::create`、`PM_Galactica_Player::create` 与
    `PM_Galactica_Rank_Dtl::create @0x013bce6c`（u32 roleID,u32 serverID,
    u16 level,u16 score,u16 kill,String name,u8 type）；
    `sc_galatica_update @0x013c1a24` 读 `u16 count×Player_s + u16 count×Mine_s`；
    `sc_galatica_attack @0x013bef60`/`sc_galatica_replay @0x013bf30c` 在 status 1/2
    时读 `u16` 后直接读完整 `TK_NetStructFight::sc_fight_request` 回放并切入
    `TK_SceneGame`（`sc_galatica_attack`、`replay` 的 `TK_NetStructFight` 调用在
    callees 中明确可见）；`sc_galatica_dtl @0x013bf21c` 与
    `sc_galatica_get_rank @0x013bf7cc` 本身是 8 字节空实现，实际由
    `PM_LayerGalacticaMain`（读 u16 段 Fairy/Replay_Dtl 列表）与
    `PM_LayerGalaticaChat`（读 u16 count×Rank_Dtl）解析
    0x3caa/0x3cb6；`sc_galatica_end_war @0x013bf7d4` 清空
    isSign/isInWar/isInReady/newFlag 等标志；`sc_galactica_bomb_new` 复用
    `PM_Carlos_Bomb::create`，`sc_galatica_reborn/mov/mov_in/unrequest` 均只读
    `u8 status`。
  - `protocol.yaml:3504-3665` 收录 18 条 cs 请求，但存在关键错记：
    `cs_galatica_info` 记 `response_fields: []`，而客户端 `sc_galatiac_info`
    盲读 5 个 u16+变长 u32 列表+u32+u8+u32；`self` 只记 `u16`，实际是
    `PM_Galactica_Player_s` 完整块 + `u16 count×PM_Carlos_BaseSkill`；
    `dtl/get_rank` 记空应答，实际由层读 `u16 count×Fairy/Replay_Dtl` 与
    `u16 count×Rank_Dtl`；`attack/replay` 记 `u8,u16`，漏掉其后的完整
    `sc_fight_request`；`war_base_info` 12 个标量字段虽对上计数，但漏掉三段
    变长记录；`mov/mov_in/attack` 记 `signed char`/`int`，客户端写入实为
    u8/u32,u32,u8（generated 对 signed char 不读入参）；`use_plane_laser`
    记空请求/空应答，实写 `u16 count+count×(u32,u32)` 且期望 `0x3cc6`，但
    manager 未注册 0x3cc6 且 `sc_galactica_use_plane_laser` 为空函数；
    `0x3cb2 talk` 客户端期望 `0x3cb7`（非 +1，跨过 0x3cb3/0x3cb4/0x3cb5/
    0x3cb6），`ResponseCommandFor` 未映射，generated stub 按默认 +1 会发
    `0x3cb3`（与 `cs_galatica_get_talk` 同号）。`generated_handlers.cpp:5255-5442`
    的 18 个 stub 仅 printf/写零，`info`/`dtl`/`get_rank` 不写 `out`（空体
    应答盲读），`war_base_info` 写零 status 使客户端走清空分支；
    未在 protocol.yaml 单列的推送还有 `0x3c9c {u32,u32}`、
    `0x3ca6 {u16 count×{u8 homeID,u16 length+length×u8 mineIDs}}`、
    `0x3cb8 end_war(空)`、`0x3cc1 transport_effect {u32,u32,u8}`、
    `0x3cc2 bomb_invalid {u16,u32,u32,u8}`、`0x3cc3 bomb_new`、
    `0x3cc4 {u32×4,u8}`。
- 配表/数值缺口：`xml/item/galacticamine` 只有 `<galacticamines>` 下 14 个
  `<galacticamine>` 终点模板（我方/敌方各 7，仅 Name/Resource/posx/posy）和
  3 个 `<galacticship>` 资源舰类型（大/中/小，Resource + speed 40/60/80），
  没有每场 7 艘资源舰实例、得分/携带资源量/停机坪容量/航线/移动速度公式/
  守军/BOSS/复活点/30 分钟计时/500 分结算配表；`xml/reward` 无
  `function_type=707` 奖励（仅 703 卡洛斯有 8 档排名奖励），
  `xml/email_system:134-137` 只有 1105-1108 四段胜/平/负/挂机战报文案
  （`@(0)@` 荣誉值由服务端填），`xml/item/item:8611` 有 20040 荣誉
  （荣誉商店货币），`xml/task:1413-1417` 与 `:1509-1513` 两个任务
  （id 40053/40071）以 `condition type="901"` 记「成功参与卡拉狄加1次」，
  `changePage="707"`，奖励 20038×10 + 20040×1000；`world.hpp:2589-2590` 注释
  明确 901/903/950 在 Galactica/Twins/DoubleBattle 命令族存在前保持 0，当前
  无 sign 实现，条件 901 无进度来源。除上述外无匹配池/赛季/每日次数与价格/
  资源舰血量与得分/停机坪容量/复活点/荣誉公式/荣誉商店清单等配表。
- 服务端/schema 缺口：schema 仍 v86（`src/repository.cpp:75`，93 张业务表
  `CREATE TABLE IF NOT EXISTS`，末张 `medal_progress`）；没有 galactica 表、
  角色列或内存结构，`src/world.cpp` 无 `0x3C8D..0x3CC6` 任何路由/推送，
  `include/pkq/world.hpp` 仅注释提及；`tools/vertical_slice.py` 与
  `tools/persistence_check.py` 零命中；`stub_report --no-log` 中该 owner 18 条
  全部为 stub（总基线 1256 命令 / 401 implemented / 855 stubs），对应
  `generated_handlers.cpp:5255-5442`、注册表 `:17984-18001`。跨服 10V10 需要
  匹配服（准备室 `0x520a/0x520e/0x5214` 在切片 54 已冻结）、两个 10 人阵营、
  共享资源舰实例/归属/登舰人数/停机坪/移动与战斗同步、30 分钟计时、500 分
  结算、30 秒复活与赛后荣誉邮件，单服单账号无法构造可信对手/队友或权威战场
  状态；写空 handler 只能返回伪造数据。
- 冻结理由与边界：18 条请求全部依赖跨服匹配与多人战场会话，无任何官方配表
  给出匹配池/赛季/资源舰/复活点/奖励数值，也无单机单人闭环入口（`onGalaticClick`
  可查 info 与 war_base_info，但准备室由 `0x520a` 推送驱动，战场由 `0x3c9f/
  0x3ca6/0x3cc1..0x3cc4` 推送驱动）。`PM_GalacticaManager` 复用的
  `PM_Carlos_Bomb/BaseSkill/Talk/Fairy/Replay_Dtl` 是跨玩法共享线结构，不是
  已实现的单机 `PM_KarosManager` 卡洛斯状态，不能拿卡洛斯状态冒充 10V10。
  按 A 口径不实现跨服玩法，18 条保留 generated stub 并登记 §6；无代码/schema
  改动，基线维持 `vertical_slice` 577 / `persistence_check` 543 /
  `stub_report --no-log` 401 implemented + 855 stubs（仍 v86）。A3b 跨服/登记项
  剩余 owner 清零，A 口径内无下一候选 owner。

## 4.50 M46c-19：37133/47135 决斗后恢复（无 schema/协议）

`xml/skill/skill:984` 的 `37133 斗士毅力` 和 `:1270` 的 `47135 斗士精神`
要求必杀决斗结束后若螳螂存活则恢复决斗前状态；客户端只有
`efc_skill_ger_37130_xiuyang` / `efc_skill_ger_47130_xiuyang` 表现资源。
服务端在 `run_duel` 复用 `pre_duel_hp`/`pre_duel_anger` 快照：携带 37133 或
47135 且死亡结算后仍存活时恢复 HP/怒气（38074 原路径保持）。主动必杀槽
`37132/47134` 现在也直接进入决斗并清空怒气；自测覆盖 37133/47135 存活恢复、
无被动对照、致命不恢复和主动必杀 37132 + 被动 37133 的真实槽位组合。
`vertical_slice` 577 PASS、`persistence_check` 543 PASS，schema 仍 v86。

---

## 5. 缺口（下一刀）

1. ~~资质的数值模型~~ **已完成**（§4.2）。
2. ~~`提升资质` 的确认命令~~ **已完成**（`0x2900`, §4.2.2）。
3. ~~升级 / 进化 的确认命令~~ **已完成**：升级 `0x28B6`、进化 = 升星 `0x28B8`
   （§4.2.0）。
4. ~~**资质加成的战斗面**~~ **已完成（M50，§4.2.6）**：玩家侧 `MakePlayerActor`
   已按资质 `attr_addition` 乘算 attack/HP，并贯通快照、战力与全部战斗入口。
5. **出售 / 升星入口**：这个界面没有，等详情页能开后再找；找不到就按 PLAN_B 降级。
6. ~~`sc_ger_detail` 0x28B1 的帧还没对上~~ **2026-12-17 已修**：真实布局
   `u64 uid` + 16 个 `readValue(idx)` 属性值 + `u16` 行数 + 4 个尾部 u32 属性
   （`TK_GerManager::sc_ger_detail @0x1faf8c0` / `readValue @0x1fa3c8c`）。
   0..9 这十个属性是 `u16`（0x0b/0x0c/7/8/9/10/0x0d/0x0e/0x0f/0x10），
   3/4/5/6/0x1b/100 是 `u32`（共 44 字节），空行数 2 字节，尾部
   0x22/0x23/0x31/0x32 四个 `u32`（16 字节），总计 70 字节。`xml/general` 每个
   `<general>` 的嵌套 `<Atrributes>` 现在都收进 `GerProto::attributes`，按 type
   下发给客户端（`100` 是成长值、客户端除 1000 后丢弃，服务端占位 0）。
   同时 `GerData::copyData` 的 `speed(+0x180)` 字段改用 table 的 type 27（不再恒 0）。
   `vertical_slice` 的第 5 步改成读真实帧（校验 12=100 / 15=15 / 27=38、70/70 字节
   消费），第 12 步（升级药）改从 `cs_ger_info` 读升级前后等级/经验。
7. **转生/阶位链**：二转升星、二转换体、批量升星、闪光升阶、小百变怪换体、水晶链、
   灵源装备额外属性与闪光分支升阶已落地（§4.4–§4.11）；`Proto_soulEquip` 融合/
   洗练/重铸/萃取链已按 §4.12 取证冻结并移入 §6 延期（缺少数值/概率/产物/次数
   配表与成本服务端表，不写空 handler）。

---

## 6. 复现

```bash
# 协议级（批 0 全部命令：0x2902 / 0x28B6 / 0x28B8 / 0x2900）
cd ~/pi-cwd/20261023/pkq/server
rm -f /tmp/vs.db && ./build/pkq-server --port 12384 --http-ports 12480 \
  --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
python3 tools/vertical_slice.py 12384 m18      # 168 条
pkill -f "port 12384"
rm -f /tmp/pkq-check.db && python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 138 条

# 真机：播资质数据 → 冷启动 → 队伍(94,2119) → 资质 tab(543,1300)
sqlite3 data/pkq.db "
  update ger set intelligence_lv=19, intelligence_exp=15000 where id=1;
  insert into ger(role_id,type_id,star,level,exp,intelligence_lv,intelligence_exp)
    values(1,5020,5,7,62,3,500);
  update item set count=12 where role_id=1 and item_id=20326;
  insert into item(role_id,item_id,count) values(1,20328,2)
    on conflict(role_id,item_id) do update set count=2;"
bash tools/m5_launch.sh          # 约 3 分钟
```

读客户端侧真值时的偏移（**Ghidra vaddr 减 0x100000 才是 frida 偏移**）：

- `TK_GerManager` 的 `std::map` 在 `+0x168`（color@+0、parent@+8、left@+0x10、
  right@+0x18、count@+0x20），节点里 key@+0x20 / `GerData*`@+0x28；
- `GerData`：uid `+0x138`、typeID `+0x140`、qual `+0x142`、level `+0x130`、
  intelLv `+0x1a8`、intelExp `+0x1b0`；
- 发真实的 `0x2900`（必须在 GL 线程里调，见 `CLIENT_HARNESS.md` §9）：
  `TK_GerManager::getInstance 0x1fa4df0` /
  `TK_GerManager::cs_ger_up_intelligence 0x1fa31d0`（`this, u64 uid, u64 祭品, u32 itemId`）。
