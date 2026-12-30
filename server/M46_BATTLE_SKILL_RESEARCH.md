# M46a 战斗与技能反编译摸底 / 技能语义覆盖

> 状态：**调研 + 覆盖工具完成；本轮不改服务端战斗行为**（2026-10-24）。
> 基线：`cmake --build build -j`、`./build/pkq-server --self-test`、
> `ctest --test-dir build --output-on-failure` 全绿；`SCHEMA_VERSION` 仍 v52，
> 无协议映射变更、无 DB 迁移、无新入口。
>
> 交付：
> - 新增 `server/tools/skill_coverage.py`：对客户端技能表逐条输出主/副效果族、
>   标签、结构化参数和显式 `unknown` 待查清单；`--self-check` 内置 20 个效果族的
>   可执行断言样例。
> - 基线技能表 **1,483/1,483** 条已全部分类（`unknown` = 0），
>   数量口径见 §3.1。
> - 战斗帧/多精灵动作流协议、技能表与动作/效果/buff 配置结构见 §2、§3、§4。
> - 统一 `BattleActor` / `BattleTeam` / `StatsResolver` 设计草案见 §5。
> - 多精灵动作流的 readable 函数/地址证据与后续真机验证方法见 §6。

---

## 1. 范围与结论

**本轮范围**：反编译确认原客户端 6v6 战斗帧和动作流；盘点技能表及
action/effect/buff/trigger 配置；产出全部技能的语义分类工具；给出统一战斗模型
设计草案。**不实现**觉醒、装备、日常系统，不批量实现协议桩，不一次性实现全部
技能，也不在本轮改动现有 1v1 战斗逻辑。

**关键结论**：

1. `sc_battle_challenge @0x01e9bfa4` 的 status=1 回包按顺序消费：
   `sc_fight_request`（战斗回放）→ `sc_fight_reward`（奖励）→
   `sc_fight_sore`（星级字节），随后 push `TK_SceneGame::scene`。
2. `TK_NetStructFight::structDatas @0x01e9b334` 的 `u16` 首字段是
   **fighter_count**，不是旧注释里的“mode 0/1”；多精灵就是
   `u16 count + count × p_fighter(62B wire) + u32 actionCount +
   actionCount × 变长 p_action + u8 win`。
3. 客户端用 `p_fighter+0x0c` 的 **有符号 slot** 把单位放进场景：
   正数 `1..10` 是玩家站位数组，负数 `-1..-10`（wire `0xFF..0xF6`）是敌方站位数组；
   `typeID == 0` 是训练师/角色展示记录，不是普通精灵。`p_fighter+0x40` 是伤害统计，
   `+0x48` 是精灵效果 id（当前服务端必须发 0，否则 `TK_NodeShow::init` 会崩）。
4. 动作是顺序回放：`p_action+0x00` 选本次动作所属/作用的场景节点，
   `+0x20` 是对该节点的有符号 HP 变化，`+0x30` 是动作 flags，`+0x10` 是
   多目标字节表，`nextActionID` 会被 `p_actionComplete @0x01e9b148` 自动展开成链。
   `TK_SceneGame::LoadOneFight @0x01f44fec` 和 `onMainOver @0x01f453b0`
   都按这个节点布局派发。
5. 客户端 buff 显示由 `PM_FightBuffManager` 独立维护，按 actionID 查
   `xml/fight_buff_show.xb`（21 条配置）；它只是显示/状态表，不是服务端战斗数值
   的裁决者。服务端必须自己算数值，再决定发哪些显示动作。
6. 技能表 `xml/skill/skill` 实际有 **1,483** 条唯一技能记录（1,486 个逻辑行，
   3 行表头；`wc -l` 为 1,485 是因为最后一行没有换行符）。“1,485 技能”口径
   差 2 条来自行数统计，不是漏掉技能；17 条 `[无]` 占位也已显式归入
   `special/no_effect`，没有静默丢弃。

---

## 2. 战斗帧与反编译依据

> 地址归一化：readable 文件头使用 `0x01e9...` / `0x01f4...` 一套地址；
> `src/world.cpp` 历史注释里的 `0x1d9...` 比 readable 小 `0x100000`（Ghidra
> image base 不同）。本文统一引用 readable 文件头的地址，并注明函数大小。

### 2.1 顶层回包 `sc_battle_challenge @0x01e9bfa4`（640B）

`sc_battle_challenge(SerBuffer*, char const*, int)` 先读：

```
u8  status
u16 mapOrDungeonId        // 读入栈上，后续作为 scene 参数；服务端写 dungeonId
if status == 1:
    sc_fight *fight = sc_fight_request(SerBuffer*)       // 0x01e9bcb4
    p_reward *reward = sc_fight_reward(SerBuffer*)       // 0x01e9ae5c
    sc_fight_sore(SerBuffer*, p_reward*)                 // 0x01e9b11c
    fight->+0x1c = (param3 == 0 ? 1 : 0x21)              // fightType
    fight->+0x19 == 1 才把胜利奖励标记写进 p_reward
    TK_SceneGame::scene(fight, reward, mapOrDungeonId, ..., bVar11)
    CCDirector::pushScene(scene)
elif status == 2: 失败/提示分支（显示 message id 0x9fbf1）
elif status == 3: 充值分支（PM_RechargeSystem::showRechargeWndByType）
elif status == 4: 错误提示分支
```

`src/world.cpp` 当前已经按 `status=1 + dungeonId + 三段帧 + 尾部 telemetry` 发送；
telemetry 是客户端不消费的额外字段。注意 `sc_fight_sore @0x01e9b11c` 只是
`ReadUINT8` 写进 `p_reward+0x24`，并不是独立对象。

### 2.2 `sc_fight_request @0x01e9bcb4` 与 `structDatas @0x01e9b334`

`sc_fight_request` 分配 `sc_fight`（0x38 字节），复制上一场 `this+0x10` 的 6 个
字段；如果没有上一场则用 `0x30` 填充，然后直接调用
`structDatas(SerBuffer*, sc_fight*)`（2432B）。

`structDatas` 的线序（严格按 `Read*` 调用顺序）：

```
u16 fighterCount
fighterCount × p_fighter (62 bytes wire):
    u64 uid                 -> p_fighter+0x00
    u16 typeID              -> p_fighter+0x08
    u8  slot (signed char)  -> p_fighter+0x0c
    u64 hp                  -> p_fighter+0x10
    u64 maxHp               -> p_fighter+0x18
    u64 attack              -> p_fighter+0x20
    u64 speed               -> p_fighter+0x28
    u16 pos1                -> p_fighter+0x30 (sign-extend to int)
    u16 pos2                -> p_fighter+0x34 (sign-extend to int)
    u8  camp                -> p_fighter+0x38
    u8  fieldA              -> p_fighter+0x3a
    u8  fieldB              -> p_fighter+0x3b
    u32 harm                -> p_fighter+0x48
    u64 extra               -> p_fighter+0x40   // 伤害统计
u32 actionCount
actionCount × p_action (变长，见 §2.3)
u8  win                     -> sc_fight+0x19
```

`p_fighter` 结构体为 **0x60 字节**（wire 只写其中 62 字节，其余是客户端派生/
缓存字段）：

| 结构偏移 | 含义 / 来源 |
|---|---|
| `+0x00` | u64 uid |
| `+0x08` / `+0x0a` | u16 typeID；`+0x0a` 在解析后复制自 `+0x08` |
| `+0x0c` | signed char slot（玩家 1..10，敌方 -1..-10；`0` 不是普通精灵） |
| `+0x10..+0x28` | hp / maxHp / attack / speed |
| `+0x30` / `+0x34` | 两个 i32 位置值（wire 为 u16 后符号扩展） |
| `+0x38` / `+0x39` | u8 camp；`+0x39` 解析后复制自 `+0x38` |
| `+0x3a` / `+0x3b` | u8 附加字段（当前重放全 0） |
| `+0x40` | u64 extra = 精灵伤害统计（见 `intert*FighterInteam`） |
| `+0x48` / `+0x4c` | u32 harm = 精灵 effect id（解析时若为 1 归零；复制到 `+0x4c`） |
| `+0x50` | 死亡/移除标记：解析完动作后，若动作 actionID == 4 或 flags bit4 置 1 |
| `+0x51` | 皮肤 id（由 `PM_FightSkinManager` 按类型/slot 映射） |
| `+0x58` | 下一个 `p_fighter*` 链表指针 |

注意：

- 旧注释把 `u16` 首字段叫 mode 0/1 是误读；代码是 `local_16`（fighter count）：
  `if (local_16 == 1) CCLog("Error: only one fighter in the struct!")`，
  `if (local_16 == 0) ... else` 循环读取 count 个 `p_fighter`。
- `typeID == 0` 走单独的“角色/训练师”插入分支，`loadArmy` 也把它当
  `TK_NodeRoleShow` 处理；普通精灵必须 `typeID != 0`。
- `p_fighter` 链表顺序不是简单的 wire 数组顺序，`structDatas` 对 `slot <= 0`
  与 `slot >= 1` 的记录有不同插入路径；服务器只需按槽位放入，不要把链表顺序当作
  站位索引。

### 2.3 变长动作 `p_action`（wire 与结构体）

`structDatas` 每个动作分配 0x40 字节，线序：

```
u16 actionID                 // 两个 u8，大端；lookup TK_ActionData::getActionByID
u8  control1:
      bit7      = target 符号（1 为负）
      bits2..6  = |target| 的 5 bit 幅值
      bit1      = 后面有一个 u8 ext 字节
      bit0      = 后面有一个 u16 flags
u8  control2:
      bits6..7  = +0x10 target block 选择器
      bits3..5  = +0x20 signed varint 字节数选择器
      bits0..2  = +0x28 signed varint 字节数选择器
[if control1.bit1] u8 ext          -> p_action+0x19
[if control1.bit0] u16 flags (BE)  -> p_action+0x30
[+0x10 block]
    selector 0: 无字节，+0x10 = 0
    selector 1: u8 -> +0x10，+0x11 = 0
    selector 2: u8 count + count 个 u8 -> +0x10..，并在 count 后补 0 终止
    (selector 3 代码没有分支，保留不要使用)
[+0x20 signed varint] selector n=1..7 读 n+1 字节（2..8B）大端 signed
[+0x28 signed varint] selector n=1..7 读 n+1 字节（2..8B）大端 signed
```

有符号 varint 细节（`complete64BitCode @0x01e9b254`）：
selector=0 表示 0；selector n>0 读 `n+1` 字节，若总字节最高位为 1，则按补码
符号扩展到 64 位。负数 `-1` 必须用 2 字节 `FF FF`（selector=1），不能发 1 字节。

`p_action` 结构体偏移与语义：

| 偏移 | 语义 |
|---|---|
| `+0x00` | signed target：客户端 `LoadOneFight`/`onMainOver` 用它选节点（正数为玩家槽，负数为敌方槽） |
| `+0x08` | `TK_Action*`（`TK_ActionData::getActionByID` 结果；未知 actionID 会打印 `actionid:%d not found!` 并回收） |
| `+0x10` | 多目标/附加目标字节表（`goPlay` 在 actionID 0x209/0x269 等路径按 `+0x10` 逐字节迭代，最多 9 项；具体到技能动画的语义在 M46b 抓包确认） |
| `+0x19` | ext 字节（`goPlay` 用 `p_action+0x19` 判断部分动作，例如 1 时进入奥义/怒气相关特效分支） |
| `+0x20` | 主有符号 delta；`onMainOver` 通过节点 setter 应用（当前重放用它承载 HP 变化） |
| `+0x28` | 第二有符号 delta；同样由 `onMainOver` 传给相邻 setter（能量/怒气用途待 M46b 真机确认） |
| `+0x30` | u16 flags（见 §2.4） |
| `+0x38` | 下一个 `p_action*` |

`p_actionComplete @0x01e9b148`：读取 `TK_Action+0x224`（`nextActionID`，来自
`xml/action/action`），只要非 0 就分配新的 `p_action` 并复制 target/`+0x10`/
`+0x19`/`+0x20`/`+0x28`/`+0x30`，替换 `+0x08` 为下一个 `TK_Action`，接到
`+0x38` 链表。**一个 wire 动作可能展开成多个客户端动作**，组合技/多段动作要
把这条链算进去。

动作链表解析完后，`structDatas` 再扫一遍所有动作：actionID == 4（死亡动作）或
flags bit4（0x10）置 1 时，把所有匹配 target slot 的 fighter `+0x50 = 1`；
actionID == 9 时把 `+0x50 = 0`（复活/恢复）。最后才读尾部 `u8` 到
`sc_fight+0x19`。

### 2.4 动作 flags（客户端实际读取的位）

`onMainOver @0x01f453b0` 与 `goPlay @0x01d60a5c` 读取 `p_action+0x30`：

| 位 | 客户端行为（readable 证据） |
|---|---|
| `0x0001` | `control1` 的 bit0 只是“wire 带 u16 flags”标志；解析后 flags 原样进入 `+0x30` |
| `0x0002` | `onMainOver` 走 actionID 0x65/0x67 的特殊 HP/能量分支（否则正常应用 `+0x20`/`+0x28`） |
| `0x0004` | `goPlay` 触发 actionID 8 `AttackactionOver` |
| `0x0008` | `goPlay` 触发 actionID 7 `AttackactionOver` |
| `0x0010` | 死亡分支：`goPlay` 播放 actionID 4 并设置 dead 标记；`onMainOver` 不再走普通动作尾处理；`structDatas` 也把它当作死亡标记 |
| `0x0020` | `goPlay` 触发 actionID 6（`reel`，actionType 13）`AttackactionOver` |
| `0x0040` / `0x0100` | `goPlay` 用来计算 `uVar28` / 分支标记（效果类型相关，M46b 结合动作配置确认） |
| `0x0080` | `LoadOneFight`/`onMainOver` 选择训练师角色节点 `this+0x880`/`this+0x888`，不走普通 slot 节点 |

> 修正旧注释：`src/world.cpp` 中把 “flags bit5 (0x20) = run HP apply branch of
> goPlay” 的说法不准确。HP 应用实际发生在 `onMainOver`：只要 `bit1 == 0` 就应用
> `+0x20`/`+0x28`；bit5 在 `goPlay` 中负责播放 actionID 6。现有重放使用
> `0x0020`/`0x0030` 是已通过 arm64 切片验证的兼容编码，M46b 应通过抓包再确认正常
> 受击是否应改发 `0x0000` 或保留 `0x0020`，本轮不改行为。

### 2.5 `sc_fight_reward @0x01e9ae5c` 与 `sc_fight_sore @0x01e9b11c`

`sc_fight_reward` 读取顺序（`p_reward` 约 0x40 字节）：

```
u16 hasReward            // 0 则直接返回空 reward，不读后续内容
if hasReward != 0:
    u32 exp              -> p_reward+0x00
    u32 coin             -> p_reward+0x04
    u16 nSpirit
    nSpirit × {u8, u32, u8}       // 精灵经验行，链表头 p_reward+0x08
    u32 reputation       -> p_reward+0x10
    u16 nItem
    nItem × {u16 typeID, u16 level, u8 rank, u16 num}
                                   // 追加到 p_reward+0x18 链表
    u16 nGer
    nGer × {u16 typeID, u16 level, u16 star}
                                   // 同样追加到 p_reward+0x18，+6 写 0xffff 作为区分标记
    u32 trailer          -> p_reward+0x20
```

`sc_fight_sore` 再读 `u8 stars -> p_reward+0x24`。注意第二段 item 行和第三段 ger 行
在客户端共享 `p_reward+0x18` 链表（ger 行以 `+6 = 0xFFFF` 区分）；旧文档把它们
描述成完全独立的两条链表不影响线序，但服务端/测试断言应保持“先 item 段、再 ger 段、
最后 u32 trailer”的字节顺序，不能省略任何一段。

---

## 3. 技能表与效果原语

### 3.1 技能表来源与数量口径

主表：`reverse/work/decoded_xb/xml/skill/skill`（`skill.bin` 除结尾一个
非法 UTF-8 字节外内容相同，逻辑行一致）。

- `skillID, skillName, skillIcon, damageType, skillDescription`，3 行表头
  （字段名、中文名、类型名），随后数据行。
- `splitlines()` 得 1,486 个逻辑行，去掉 3 行表头后 **1,483 条数据行**，
  `skillID` 唯一，范围 1001–60222。
- `wc -l` 输出 1,485 是因为最后一行没有换行符。**1,485 -> 1,483 的差异是行计数
  口径，不是漏掉 2 条技能**；工具会打印 `source_lines`、`records`、
  `header/line reconciliation` 三行供核对。
- 17 条 `[无]` 占位记录（含 38042/38052 使用字面 `\n` 的占位）显式归入
  `special` + `no_effect`，计入 1,483/1,483。

### 3.2 damageType 与客户端物理/法术判定

`TK_SkillManager::initSkillDataTable @0x01fb3470` 读取技能表并创建
`TK_SkillData`；`TK_SkillData::getIsPhysics @0x01fa3b40` 只有 20 字节：

```c
return *(int *)(this + 0x34) - 5U < 4;
```

即 `damageType` 5..8 为物理，0..4 为非物理（1..4 为法术系，0 为特殊/无伤害或
非物理技能）。表内分布：

| damageType | 条数 | 客户端判定 |
|---|---:|---|
| 0 | 232 | 非物理 / 特殊 |
| 1 | 212 | 非物理 |
| 2 | 149 | 非物理 |
| 3 | 92 | 非物理 |
| 4 | 119 | 非物理 |
| 5 | 175 | 物理 |
| 6 | 131 | 物理 |
| 7 | 210 | 物理 |
| 8 | 163 | 物理 |

> 1..4、5..8 各自对应的元素/攻击表现名未在本函数中编码，覆盖工具只输出
> `non_physical_*` / `physical_*`，不冒充未经验证的元素名。

### 3.3 相关技能/效果配置表盘点

`skill_coverage.py` 同时扫描并打印下列表（仅统计，不把配置行数混入技能覆盖率）：

| 表 | 格式 | 行/节点数 | 用途 |
|---|---:|---|
| `skill/awakeSkill` | XML | 191 `<skill>` | 觉醒被动技能（独立 skillID 体系，如 1101+） |
| `skill/roletalent` | XML | 39 `<talent>` / 4,920 `<point>` | 天赋树与天赋点效果 |
| `zskill_des` | TSV | 96 数据行 / 24 唯一 skill_id | Z 技能/闪光技能描述；**24 个 skill_id 均不在主技能表** |
| `medal/medal_skill` | TSV | 30 | 勋章技能 |
| `prayger/prayger_ger_skill` | TSV | 28 | 祈福技能 |
| `campdefense/campdefense_skill` | TSV | 12 | 营地防守技能 |
| `alphager_breakskill` | TSV | 2 | Alpha 突破技能 |
| `alphager_enormous/enormous_skill` | TSV | 10 | 极巨化技能描述 |
| `action/action` | XML | 1,916 `<action>` / 2,123 `<effect>` / 16 `<light>` / 68 `<speffect>` | 动作、动画、特效合成配置 |
| `action/skill_effect` | TSV | 832 数据行 | 技能视觉特效：`id,effect_id,ger_shape,skin_id,effect_name,effect_logic` |
| `action/action_logic` | TSV | 100 数据行 | actionID → `PM_ActionLogic*` 逻辑名 |
| `action/effect_logic` | TSV | 18 数据行 | effectID → `PM_EffectLogic*` 逻辑名 |
| `fight_buff_show` | TSV | 21 数据行 | actionID → buffId / 叠加 / 是否 debuff / 图标 |
| `ger_fightNum_to_buff` | XML | 36 `<battle>` | 上阵数量 → 战力 buff（按 pos 递增 toadd） |

这些辅助表在 M46a 只建立索引；**M46b 需要把 awaken/talent/Z 技能合并进统一
`SkillDef`，但不要把它们算成主表 1,483 条的一部分**。M46d 已接入
`awakeSkill` / `roletalent` / `medal_skill`（见 §8.25）；`zskill_des` 的 24 个
主表缺失 id 已按独立命名空间接入（见 §8.30），不计入主表 1,483 条口径。

### 3.4 分类规则与结果

工具：`server/tools/skill_coverage.py`

```bash
python3 tools/skill_coverage.py --self-check --tsv /tmp/skill_coverage.tsv
# 可选 --json /tmp/skill_coverage.json；--no-aux 跳过配置表摘要
```

输入按描述文本切分（保留原始描述到输出），输出：

- `primary_family`：单一主效果族，用于统计工作量和排期；
- `families`：多标签集合（一个技能可以同时是伤害+控制+怒气等）；
- `tags`：更细的语义标签（`physical`/`magic`、`dot`、`target_aoe`、
  `target_lowest_hp`、`conditional` 等）；
- `params`：`damage_type`、`target_shape`、`ratios`/`percentages`、`chances`、
  `durations`、`times`、`stats`、`timings`、`conditions`（供后续读取参数，
  不把自然语言当作精确公式）。

`unknown` 处理：没有命中任何已知规则时不会兜底猜成 `special`，而是写入
`families=["unknown"]`、`tags=["pending_review"]`，打印完整 ID/名称/描述清单并
以退出码 2 结束；当前为 **0 条**。

**主要效果族（primary）统计（总计 1,483）**：

| 主效果族 | 数量 | 说明 |
|---|---:|---|
| `damage_single` | 325 | 单体/单个目标伤害 |
| `passive` | 287 | 被动/系数/替换/开场类主效果 |
| `damage_aoe` | 180 | 群体/多目标/随机多目标伤害 |
| `stat_buff` | 114 | 属性增益 |
| `aura` | 108 | 光环/团队开场/领域类团队效果 |
| `combo_chase` | 70 | 连击/追击/额外出手 |
| `shield` | 68 | 护盾/减伤/免疫伤害 |
| `control` | 58 | 控制（眩晕/冰冻/封印/沉默等） |
| `revive` | 52 | 复活/涅槃/重生 |
| `trigger` | 41 | 触发/概率/受击/回合触发 |
| `energy` | 36 | 怒气/能量/奥义/查克拉 |
| `dispel` | 35 | 驱散/净化/移除增益或减益 |
| `reflect` | 23 | 反伤/反弹/返拳 |
| `stat_debuff` | 20 | 属性减益/易伤 |
| `special` | 20 | 特殊机制/占位/未归入单族的唯一机制 |
| `buff_debuff` | 19 | 持续伤害/状态/标记类主效果 |
| `heal` | 15 | 治疗/生命回复 |
| `conditional` | 9 | 条件触发的伤害修正/效果 |
| `lifesteal` | 3 | 吸血 |

**多标签覆盖（families 成员数，可重复）**：

`damage_single 403`、`damage_aoe 191`、`multi_hit 39`、`heal 41`、
`shield 90`、`stat_buff 666`、`stat_debuff 45`、`buff_debuff 229`、
`control 125`、`lifesteal 20`、`reflect 26`、`revive 53`、`energy 116`、
`dispel 39`、`passive 944`、`aura 144`、`trigger 425`、`conditional 220`、
`combo_chase 85`、`special 387`、`unknown 0`。

> 分类是**描述级第一版基线**，用于确定技能引擎需要哪些原语和验收批次；
> 不宣称每条自然语言数值都已解析为精确公式。后续每接一个效果族，应从对应
> `primary/families` 集合里挑样例做服务端断言，并用原客户端动作流回放验证。

**可执行断言样例（`--self-check`，20 族全覆盖）**：

| 断言族 | skillID | 名称 | 描述摘要 | 必须包含 |
|---|---:|---|---|---|
| `damage_single` | 12011 | 毒雾 | 对单体目标造成100%毒素法术伤害 | `damage`, `damage_single` |
| `damage_aoe` | 15041 | 炎之漩涡 | 对前排目标造成70%火焰法术伤害 | `damage`, `damage_aoe` |
| `multi_hit` | 37154 | 比翼 | 同时攻击造成2段普攻伤害 | `multi_hit` |
| `heal` | 1025 | 强化复活 | 死亡后复活，回复全部生命和奥义 | `heal` |
| `shield` | 43028 | 魔法庇佑 | 为随机队友增加魔法护盾，抵挡下次受击30%伤害 | `shield` |
| `stat_buff` | 1007 | 一级进击 | 增加全体精灵攻击10% | `stat_buff`, `aura` |
| `stat_debuff` | 43003 | 裂甲 | 削弱敌方防御并使其受到的伤害提高 | `stat_debuff` |
| `buff_debuff` | 43027 | 灵魂割裂 | 给目标增加割裂，每回合损失生命 | `buff_debuff` |
| `control` | 27203 | 无敌音波 | 必杀有20%几率眩晕目标 | `control` |
| `lifesteal` | 17061 | 冰封术 | 造成伤害并附加10%吸血 | `lifesteal` |
| `reflect` | 27233 | 返拳 | 把受到的普攻伤害三倍施加给施法者 | `reflect` |
| `revive` | 1025 | 强化复活 | 死亡后复活 | `revive` |
| `energy` | 1003 | 沸腾之血 | 进入战斗初始能量+100 | `energy` |
| `dispel` | 43025 | 恶灵退散 | 必杀前强行移除敌方全体增益 | `dispel` |
| `passive` | 27133 | 狂暴 | 必杀技能伤害系数提升到160% | `passive` |
| `aura` | 1007 | 一级进击 | 增加全体精灵攻击10% | `aura` |
| `trigger` | 43001 | 连击 | 普攻10%几率触发连续追击 | `trigger` |
| `conditional` | 43004 | 强力打击 | 必杀对生命值低于20%精灵造成3倍伤害 | `conditional` |
| `combo_chase` | 43001 | 连击 | 触发1次连续追击 | `combo_chase` |
| `special` | 37351 | !!!!! | 召唤感叹号攻击对手（特殊彩蛋） | `special` |

`--self-check` 还会断言：记录数=1483、skillID 无重复、20 个效果族每族都有
代表断言、所有记录都有主分类、`unknown` 为 0；任一不满足返回非 0。

---

## 4. 动作 / 效果 / buff 配置与客户端执行链

### 4.1 `TK_ActionData::initActions @0x01d577e4`（2440B）

加载 `xml/action/action.xml`，每个 `<action>` 分配 0x230 字节 `TK_Action`，
解析字段（按代码中 `xmlStrcmp` 分支）：

```
actionID, actionName, actionFlipName, actionType, actionTime, delayTime,
moveTime, moveType, isContinue, isToChange, delActionID, isAttack,
animationName, animationLoop, animationDelay, HPShowState, isDeadAction,
nextActionID, BuffStack
```

子节点 `<effect>` / `<light>` / `<speffect>` 解析
`effectID, effectName, effectTime, sound, ccbirate, zOrder`。
`TK_Action` 的 `actionID` 在 `+0xdc`，`nextActionID` 在 `+0x224`；
`initSkillEffectConfig @0x01d59680`（1184B）加载
`xml/action/skill_effect.xb`（832 行），按 `(effect_id, ger_shape, skin_id)`
建立特效配置表；`action_logic` 100 行把 actionID 映射到
`PM_ActionLogic*`，`effect_logic` 18 行映射 `PM_EffectLogic*`。

### 4.2 场景装载、动作派发与多精灵节点

- `TK_SceneGame::loadArmy @0x01f432c4`（2968B）：
  - 清空玩家/敌方节点数组，读取 `sc_fight` 的 `p_fighter` 链表。
  - `typeID == 0`：当角色/训练师记录创建 `TK_NodeRoleShow`；负 slot 绑定敌方
    角色节点 `0x888`，正 slot 绑定我方角色节点 `0x880`。
  - 普通精灵（`typeID != 0`）：
    - `slot >= 1`：`idx = |slot| - 1`，`TK_NodeShow::createTK_NodeShow(fighter, camp=0, scene, false)`，
      存入玩家数组 `this+0x760+idx*8`，挂到玩家层数组 `this+0x5d0+idx*8`。
    - `slot < 1`：`idx = |slot| - 1`，`camp=1`，存入敌方数组
      `this+0x7f0+idx*8`，挂到敌方层数组 `this+0x4150+idx*8`。
  - 每个节点都调用 `PM_NodeFightProcessBar::moveToStart(fighter)`；
    `createTK_NodeShow` 会把 hp/maxHp/attack/speed/pos/camp/skin 初始化到节点。
  - `loadArmy` 还会根据 `sc_fight+0x1c` 的 fightType 进入特殊分支
    （如 `0x1e` 时预创建角色节点；普通 PVE 为 1，PVP/精英分支为 0x21）；
    6v6 第一版只需覆盖普通 `fightType=1` 的 1..6 / -1..-6。
  - 伤害数组：`intertFighterInteam @0x01f3f968` /
    `intertEnFighterInteam @0x01f3fa68` 按 `p_fighter+0x40` 从大到小插入
    并累加到 `this+0x550` / `this+0x558`，结算页 `PM_LayerAllResult::showHarm` /
    `showHarm2 @0x01463674 / 0x01463c24` 读取这些排名。因此多精灵每个单位的
    `+0x40` 必须填真实伤害，不能全塞在单个单位上。
- `TK_SceneGame::showStart @0x01f45a8c`：
  - 无动作链表时直接 `onMainOver`；
  - 首个动作 actionID 落在 `0x65..0xc7` 之外时，先播放场景 `start` CCB
    动画并设完成回调；否则直接 `LoadOneFight`。
- `TK_SceneGame::LoadOneFight @0x01f44fec`：
  - 特殊 ID：`0x5f8/0x2d2/0x2b5/0x640` 加速 1.5x，
    `0x5fc/0x2d3/0x2b7/0x642` 取消加速；`10` 回合标记
    (`changeTurnNum` + `PM_NodeFightProcessBar::checkmoves`)；`0x1ae` 天气回合；
    `0x10` 入场 (`ActorEnter`)；`0x117` 按 target ±1/0xff 设置
    `setProVisible`。
  - 普通动作：按 `p_action+0x00` target 找节点：正目标在玩家数组，负目标在
    敌方数组（`getNode` 虚函数 `+0x420`）；如果 `flags bit7 (0x80)` 且 target
    满足角色节点条件，则改走 `this+0x880`/`0x888` 的训练师节点。
    找到节点后调用 `TK_NodeShow::startAction @0x01ef6ee0`（保存当前
    `p_action` 并调用 `TK_ActionManager::playKillTheAnimation`）。
- `TK_SceneGame::onMainOver @0x01f453b0`：
  - 处理上面的特殊 ID 后，对普通动作选节点；
  - 若 `flags bit1 == 0`：把 `p_action+0x20` 传给节点 `+0x368` 槽
    （HP 变化 `changeBoold`），把 `+0x28` 传给 `+0x370` 槽；若 `bit1 == 1`，
    只对 actionID `0x65`/`0x67` 做特殊 HP/能量更新；
  - `flags bit4 == 1` 或 actionID 4/0x127/9 时进入死亡/恢复分支；
  - 之后设置节点 `TK_ActionManager` action 链表并调用
    `TK_ActionManager::goPlay`；
  - 最后扫描场景 18 个节点（`getNode(i%9, i<9)`）判断存活状态。
- `TK_ActionManager::goPlay @0x01d60a5c`：
  - 调用 `PM_ActionLogicManger::onActionPlay`（按 actionID 查 `action_logic`）；
  - 若 `TK_Action+0x100 == 1`，调用 `PM_FightBuffManager::modifyFighterBuff(
    p_fighter*, actionID, p_action+0x20, true)`，再
    `TK_NodeShow::displayFightBuff`；
  - 按 flags 调用 actionID 7/6/8/4 等叠加动作，执行 `AttackactionOver`；
  - `flags bit4` 死亡分支或 actionID 4 会写 action manager dead 标记并播放死亡动作；
  - `p_action+0x19` 非 0 且 actionType 条件满足时进入奥义/怒气特效路径。
- `PM_FightBuffManager`：
  - `initFightBuffConfig @0x01396988` 加载 `xml/fight_buff_show.xb`（21 行），
    配置字段含 `buffId`（偏移 +0x28）、`isOverlying`（+0x2c）、
    `isDebuff`/图标资源等；
  - `modifyFighterBuff @0x01397180` 以 `p_fighter` 的 uid 为 key 维护每个单位的
    `CCArray` buff 显示列表；叠加型配置更新层数，否则新增/移除；
  - `getFighterBuffDataFromArray @0x01396fdc` 按 uid 查找当前显示数据。
  - 结论：buff 配置的 actionID 必须命中 `fight_buff_show` 才能显示图标；
    这只影响客户端表现，**不改变服务端伤害/属性**。

---

## 5. 统一 `BattleActor` / `BattleTeam` / `StatsResolver` 设计草案

目标：让 M46b 在保留现有 1v1 `ResolveBattle` 调用兼容的前提下，把战斗内核升级为
服务端权威的 6v6 确定性模拟，并能编码成 §2 的真实帧。

### 5.1 数据结构草图

```cpp
// include/pkq/battle.hpp (草案，不在本轮落地)
struct BattleStats {
  uint64_t max_hp = 0;
  uint64_t hp = 0;
  uint64_t attack = 0;
  uint64_t defense = 0;
  uint64_t speed = 0;
  uint64_t crit = 0;        // 暴击点数/万分比，随配置确认
  uint64_t dodge = 0;
};

struct BuffInstance {
  uint32_t buff_id = 0;
  uint16_t source_action_id = 0;  // 对应 fight_buff_show.actionId
  uint8_t stacks = 1;
  uint8_t turns_left = 0;
  bool is_debuff = false;
  bool is_overlying = false;
  int64_t hp_delta_per_turn = 0;
  // 属性修正、控制类型、护盾量等按效果族扩展
};

struct BattleActor {
  uint64_t uid = 0;
  uint16_t type_id = 0;
  uint8_t slot = 0;          // wire: 1..10 玩家，0xFF..0xF6 敌方 (-1..-10)
  uint8_t camp = 0;          // 0 玩家，1 敌方
  uint16_t level = 1;
  uint32_t effect_id = 0;    // wire +0x48 harm，默认 0
  BattleStats base;
  BattleStats stats;         // StatsResolver 输出的当前生效值
  uint32_t anger = 0;        // 或 energy/ougi/chakra 统一资源
  uint32_t energy_max = 0;
  uint64_t damage_dealt = 0; // wire +0x40 extra
  bool alive = true;
  bool dead_marked = false;
  std::vector<uint32_t> skill_ids;
  std::vector<BuffInstance> buffs;
};

struct BattleTeam {
  uint8_t camp = 0;
  std::array<BattleActor, 6> front;  // 标准 6v6；数组容量可预留 10
  size_t active_count = 0;
  uint64_t total_damage() const;     // 汇总 wire +0x40，匹配 intert*Inteam
  BattleActor* FindBySlot(int8_t slot);
  BattleActor* LowestHpAlive();
  bool AllDead() const;
};

class StatsResolver {
 public:
  // base + 被动/天赋/装备 + buff/debuff + 光环/天气/领域，不修改 wire 字段
  BattleStats Resolve(const BattleActor& actor,
                      const BattleContext& ctx) const;
  // 返回本次实际 HP 变化和死亡结果；负责 shield、减伤、易伤、持续伤害
  struct DamageResult { uint64_t hp_loss; uint64_t shield_absorbed;
                        uint64_t dealt_damage; bool lethal; };
  DamageResult ApplyDamage(BattleActor& target, uint64_t raw,
                           DamageKind kind, BattleContext& ctx);
  void Recompute(BattleTeam& team, BattleContext& ctx);
};
```

### 5.2 技能引擎边界

建议拆成四层，均使用 seeded RNG，保证同 `(player, enemy, seed)` 可重放：

1. **`SkillDef` / `SkillCatalog`**：合并主技能表 + `awakeSkill` + `roletalent` +
   `zskill_des`/`medal_skill` 等辅助来源；每条技能带 `families`、`damageType`、
   目标形状、参数（比例/持续/次数/概率）、timing/condition tags。
2. **目标与顺序**：`BattleTeam` 按 speed 稳定排序；同速用 camp/uid 固定规则，
   回合上限（先用 30/50 可配置）防止无限触发；每回合生成 `BattleAction` 列表。
3. **效果原语**（按 §3.4 分类顺序接）：
   - 基础伤害/治疗/属性增减/护盾；
   - `buff_debuff`（DoT、标记、层数、易伤）、`control`（控制/免控/驱散）；
   - `energy`（初始/回能/消耗/奥义阈值）、`revive`（一次性/形态/躯干）；
   - `reflect`/`lifesteal`/`combo_chase`/`multi_hit`/条件/光环/触发；
   - 最后接 `special` 的唯一机制，逐条用描述样例断言。
4. **帧编码器**：`EncodeFightRequest(const BattleTeam& player,
   const BattleTeam& enemy, const BattleEventLog& log)` 输出 §2.2–2.3 的
   `p_fighter` / `p_action` / win 字节；`EncodeFightReward` 按 §2.5 输出；
   `EncodeFightSore` 输出星级字节。

### 5.3 与现有代码的兼容策略

- 保留 `include/pkq/battle.hpp` 的 `ResolveBattle(player, enemy, seed, exp, gold)`、
  `BattleResult`、`BattleLogEntry` 和 `BattleStars` 签名，让 `src/world.cpp`
  中十余处 1v1 调用（主线、道馆、世界 boss、矿点等）先继续编译通过。
- 内部把 1v1 包装成 `BattleTeam`（玩家 slot 1，敌人 slot -1）+ 默认普通攻击
  技能，逐步替换；新增的 `BattleActor`/`BattleTeam` API 放在独立头文件或同头
  兼容命名空间，避免一次性改 20 多个调用点。
- `BattleLogEntry` 未来可扩展 `action_id`、`target_slot`、`flags`、`heal/delta`
  等字段；编码层统一决定是否为每个受影响目标拆成独立 `p_action`。
- 多精灵动作流优先采用**每个目标一条 hurt/heal 动作**的稳定编码（每单位一条
  `p_action`，`+0x00` 指向该单位 slot，`+0x20` 为本回合 HP delta），再按技能
  需要叠加 `actionID`/`nextActionID`/`fight_buff_show` 配置；`p_action+0x10`
  多目标字节表的语义在 M46b 用原客户端动作逻辑验证后再启用，避免依赖未确认的
  客户端表现逻辑。

---

## 6. 多精灵动作流验证方法

### 6.1 静态证据链（本轮已完成）

| 环节 | readable 函数 | 地址/大小 | 证明点 |
|---|---|---|---|
| 回包入口 | `TK_NetStructFight::sc_battle_challenge` | `0x01e9bfa4` / 640B | status=1 依次解析三段并 push 场景 |
| 战斗帧解析 | `TK_NetStructFight::sc_fight_request` | `0x01e9bcb4` / 184B | 分配 `sc_fight` 并复制场景字段后调用 `structDatas` |
| 多单位/动作解析 | `TK_NetStructFight::structDatas` | `0x01e9b334` / 2432B | `u16 count + count × p_fighter + u32 actionCount + 变长 p_action + u8 win` |
| 动作链展开 | `TK_NetStructFight::p_actionComplete` | `0x01e9b148` / 268B | 按 `nextActionID` 复制动作并串链表 |
| 变长符号扩展 | `TK_NetStructFight::complete64BitCode` | `0x01e9b254` / 152B | 2..8 字节补码 varint 的符号扩展 |
| 奖励/星级 | `TK_NetStructFight::sc_fight_reward` / `sc_fight_sore` | `0x01e9ae5c` / 704B；`0x01e9b11c` / 44B | reward 线序、星级写入 `p_reward+0x24` |
| 场景装载 | `TK_SceneGame::loadArmy` | `0x01f432c4` / 2968B | 按 slot 把 p_fighter 放入玩家/敌方数组并建节点 |
| 回合/动作入口 | `TK_SceneGame::LoadOneFight` | `0x01f44fec` / 964B | 特殊 actionID 与按 target 选节点调用 `startAction` |
| 动作结算 | `TK_SceneGame::onMainOver` | `0x01f453b0` / 1756B | `+0x20/+0x28` 应用、死亡/flags 分支、调用 `goPlay` |
| 动作播放 | `TK_ActionManager::goPlay` | `0x01d60a5c` / 3472B | 动作逻辑、buff 显示、连播/死亡动作 |
| 动作配置 | `TK_ActionData::initActions` | `0x01d577e4` / 2440B | `action.xml` 字段与 `nextActionID` |
| 特效配置 | `TK_ActionData::initSkillEffectConfig` | `0x01d59680` / 1184B | `skill_effect.xb` 映射 |
| Buff 显示 | `PM_FightBuffManager::initFightBuffConfig` / `modifyFighterBuff` | `0x01396988` / 1204B；`0x01397180` / 492B | `fight_buff_show.xb` 按 actionID 影响客户端 buff 图标/层数 |
| 伤害排名 | `TK_SceneGame::intertFighterInteam` / `intertEnFighterInteam` | `0x01f3f968` / 256B；`0x01f3fa68` / 256B | 按 `p_fighter+0x40` 排序并累加 team damage |

多精灵动作流结论（有 readable 证据）：`structDatas` 支持任意 `fighterCount`；
`loadArmy` 用 slot 把每个单位放进玩家/敌方数组；`LoadOneFight`/`onMainOver`
按每个动作的 signed target 选节点；`goPlay` 按 flags/action 配置播放结果。
当前服务端 `WriteStructDatas` 只发 2 个单位，且使用 actionID 10/21/51 的
最小动作流；这是 M46b 之前的安全基线。

### 6.2 动态验证步骤（M46b 执行，不在 12381 只读库上操作）

1. **启动独立测试服务**：使用自有端口和临时 DB（**不要写
   `12381` 上的 `/tmp/pkq_b7.db`；该库只读**），复用现有测试账号/精灵创建流程
   或 vertical slice 工具，准备 6 只不同 `uid/typeID` 的己方精灵和 6 只敌方精灵。
2. **构造 6v6 fixture**：发送 `sc_battle_challenge` status=1，`p_fighter` 覆盖
   slots `1..6` 与 `-1..-6`（wire `0xFF..0xFA`），每个单位填不同的
   `hp/maxHp/attack/speed/pos/extra`；动作流包含：
   - 回合标记 actionID 10；
   - 每个己方单位一条 actionID 21 attack 动画（target 为自己 slot），
     每个敌方受击单位一条 actionID 51 hurt（target 为敌方 slot，`+0x20=-damage`）；
   - 不同 flags 的受击（普通 vs 带 death bit4）；
   - 至少一条正数 `+0x20`（验证治疗/恢复）和一条带 `fight_buff_show`
     配置 actionID 的 buff 动作；
   - 最后 `u8 win=1/0` 各验证一场。
3. **Frida 观测**（Android SDK PATH 先配置；Frida 用
   `/Users/zhaoshitao/pkq-venv/bin/python3` 运行，挂载 `libgame.so` 的
   `base + readable 地址 - 0x100000?` 以实际模块加载基址和符号为准）：
   - `structDatas`：打印 `fighterCount`、每个 `p_fighter` 的 uid/type/slot/
     `+0x40`/`+0x48`、`actionCount`、每个 `p_action` 的 target/actionID/
     `+0x10`/`+0x20`/`+0x28`/`+0x30`；
   - `loadArmy`：打印每个 slot 最终落入的数组索引和 `TK_NodeShow*` 地址；
   - `LoadOneFight` / `onMainOver`：打印每步选中节点地址、actionID、flags
     以及 `changeBoold` 前后的 hp；
   - `PM_FightBuffManager::modifyFighterBuff`：确认 buff actionID 命中配置并
     出现对应 `buffId`/层数。
4. **真机视觉验证**：用 `adb` + 截图/录屏确认 6 个己方与 6 个敌方节点位置正确、
   只有被 target 的单位掉血/获得 buff、回合切换/结算页伤害条与 `p_fighter+0x40`
   一致、死亡动作在 hp=0 时触发；若新增 UI 入口，按约定同时用节点 `fn` 偏移和
   `visible` 链证明入口可达（本轮没有新增 UI 入口，不涉及）。
5. **证据归档**：把 Frida 日志、原始 `sc_battle_challenge` 响应 dump 和截图放到
   `server/artifacts/` 的 M46 目录，文档中记录 run 命令、构建 hash、账号/DB 路径
   （不得提交数据库、`build/`、`.venv/`、运行库）。

### 6.3 后续排期（M46b 起）

- **M46b-1**：`SkillCatalog` 合并主表与辅助来源；把 `skill_coverage.py` 的
  families/tags 导成运行时/测试可读的 `SkillDef` 元数据；先接
  `damage_single/damage_aoe/multi_hit/heal/shield/stat_buff/stat_debuff`。
- **M46b-2**：`BattleTeam` 6v6 顺序、伤害公式、`p_fighter`/`p_action` 多单位
  编码器；把 `WriteStructDatas` 改为调用新编码器，保留 1v1 wrapper。
- **M46b-3**：buff/debuff/control/energy/revive/dispel/combo_chase/aura/
  trigger/conditional；每族使用 §3.4 代表断言 + 新增 per-family 测试。
- **M46b-4**：用 §6.2 真机动作流回归 6v6，覆盖随机种子、回合上限、平局/失败、
  奖励三链表和伤害排名。
- **M46c-1（已完成）**：层数式标记/DoT 与蓄力/天照机制组（38064 凤炎、43027
  必杀后概率 DoT、37202/47199 蓄力+灼烧+禁复活），详见 §8.8。
- **M46c-2（已完成）**：查克拉消耗（37213/37217/37220/37223/47215）与鬼影标记
  （37173/37174/37175/47174），详见 §8.9。
- **M46c-3（已完成）**：on_death 专属形态（秽土转生 47193/38085、星核涅槃
  37236/47234），详见 §8.10。
- **M46c-4（已完成）**：闪避几率与暗影诅咒代伤（37176/37178/37177/47175），
  详见 §8.11。
- **M46c-5（已完成）**：太阳召唤与后续触发（37237/37238/37240/37241/47235），
  详见 §8.12。
- **M46c-6（已完成）**：生命链接（15034/17254/27254/27146/17146、17256/27256、
  17255/27255），详见 §8.13。
- **M46c-7（已完成）**：决斗基础与追打/必暴击（37132/47134、37134/37135/
  37138/47136），详见 §8.14。
- **M46c-8（已完成）**：月亮守护/免控（37257/47255）与旭日灼烧（47238），
  详见 §8.15。
- **M46c-9（已完成）**：决斗濒死/胜利增益/连斗（37137/47137、37140/37142/
  47139），详见 §8.16。
- **M46c-10（已完成）**：37259 月之誓约（满月/新月切换、满月禁攻与保护、
  新月全体攻击），详见 §8.17。
- **M46c-11（已完成）**：生命链接传导补齐到 DoT、回合前标记、反击/反射
  （含 27235 受击反射），详见 §8.18。
- **M46c-12（已完成）**：克隆 I/II~VI（17337/27337 及升级）复制敌方外观
  与主动技能、进阶等级 5~30，详见 §8.19。
- **M46c-13（已完成）**：38014/38015 究极之月/日（祝福 1 血保护、月日
  切换治疗、日形态 10 倍召唤、神日标记、月形态永久降抗），详见 §8.20。
- **M46c-14（已完成）**：38073-75 炼炎空间：攻击后 15 次决斗、35% 必暴
  追击、秒杀概率累积、胜利 ×3 叠加与连斗、决斗后回满状态、追击次数 AOE、
  鬼影标记；鬼影仆役/鬼泣炸弹/诅咒见 §8.22，5% 无视无敌见 §8.24。
- **M46c-15（已完成）**：38013 究极星核（满血复活 + 70% 减伤 + 1 回合后
  进化）、38075 鬼影仆役计数与死亡 400% 鬼泣炸弹、击杀者 2 回合诅咒（只
  打队友），详见 §8.22。
- **M46c-16（已完成）**：38016/38018 究极之光（神宠日月形态 300% 单体）、
  38017 神之领域（非神宠技能效果免疫）与 38074 每次出手 5% 无视无敌
  （仅神宠生效），详见 §8.24。
- **M46c-19（已完成）**：37133/47135 必杀决斗后存活恢复决斗前 HP/怒气，
  主动必杀 37132/47134 也直接进入决斗，详见 §8.41。
- 暂不做：觉醒/装备/日常系统、`zskill_des` 24 个缺失技能的 Z 手环/钥石协议与
  战斗释放（元数据见 §8.30）、其余 994 条协议桩、`world.cpp` 中与本轮无关的
  1v1 调用迁移。

---

## 7. 验证记录（本轮）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --self-check
```

- 构建、`--self-test`、ctest 通过；`skill_coverage.py --self-check` 输出
  `classification_coverage: 1483/1483`、`UNKNOWN PENDING (0)`、
  `SELF-CHECK PASSED: 20 representatives, 20 families covered`。
- `persistence_check.py --port 12388 --db /tmp/pkq_m46_pc.db` 通过
  `ALL CHECKS PASSED`（266 PASS）；`stub_report.py --no-log` 为
  `253 implemented / 1003 stubs`。
- `vertical_slice.py` 在临时端口/临时 DB 上复跑时观察到既有失败：
  第一账号运行中日签随机抽到 20001（精灵球），导致后面
  “无货币抽卡应 status=5”的 2 条断言失败；同库第二账号又因前次账号残留
  出现 12 条状态相关失败。本轮只新增调研工具/文档、未改服务端协议或 DB，
  该失败与 M46a 无关，记录在此避免误判为技能改动引入。

---

## 8. M46b-0 / M46b-1 / M46b-2 落地记录（本轮）

### 8.1 M46b-0：6v6 内核与回放编码

- 新增 `include/pkq/battle.hpp` 扩展与 `src/battle.cpp`：
  - `BattleBuff` / `BattleStats` / `StatsResolver::Resolve` / `StatsResolver::ApplyDamage`；
  - `BattleTeam`（最多 6 个成员、自动 uid/slot、`FindBySlot` / `FirstAlive` /
    `TotalDamage` / `TotalHp` / `TotalMaxHp`）；
  - `ResolveTeamBattle`：seeded、确定性排序（速度 → camp → slot → uid）、30 回合上限、
    全灭判胜、逐单位 log（带 `actor_slot` / `target_slot` / `lethal` / `skill_id`）；
  - 既有 `ResolveBattle(player, enemy, seed, exp, gold)`、`BattleResult`、
    `BattleLogEntry`、`BattleStars` 签名保持兼容，现有 1v1 路径行为未改。
- 新增 `include/pkq/fight_codec.hpp` + `src/fight_codec.cpp`：
  - `FightActorWire` / `FightActionWire` / `FightFrameEncoder`；
  - 默认 `p_fighter` 62 字节记录、`p_action` 变长编码（target 符号位、ext/flags、
    `+0x10` 单字节或长度前缀目标表、`+0x20/+0x28` 大端有符号 varint、`SignedVarintSelector`）；
  - `world.cpp` 的 `WriteStructDatas` 已改用共享编码器，1v1 输出字节保持不变。
- 新增 `include/pkq/battle_replay.hpp` + `src/battle_replay.cpp`：
  - `BuildTeamReplay` 从 `BattleTeam + BattleResult` 生成 6v6 `p_fighter` × 12 与动作流
    （回合标记 10、攻击 21 指向攻击者 slot、受击 51 指向目标 slot、flags `0x20/0x30`、
    负 HP delta）；`WriteTeamReplay` 输出完整 `sc_fight_request` body。
- 自测覆盖：12 单位帧头/62 字节布局/正负 slot、`-1` 的 `FF FF` varint、
  `p_action` 目标表 selector 2、6v6 同 seed 确定性、6 个玩家 slot 全部行动、回放动作 slot 校验。

### 8.2 M46b-1：技能元数据与首批效果执行器

- `Catalog` 加载 `xml/skill/skill`（实测 **1483** 行）与 `general` 的
  `skill1..skill12/skill100` 槽位（`GerProto::skill_ids[13]`、`SkillId(slot)`）；
  `MakeActor` 把非零槽位复制到 `BattleActor::skill_ids`。
- `tools/skill_coverage.py` 新增 `--cpp PATH`，生成
  `include/pkq/skill_effects_generated.hpp`（1483 条无重复：primary family、family/tag/stat
  位掩码、target_shape、ratio/percent/chance/flat/reflect/multiplier/duration/times 以及
  timing/condition 位掩码；保持 `--self-check` 通过）。
- 新增 `include/pkq/skill_engine.hpp` + `src/skill_engine.cpp`：
  - `SkillDef` / `SkillCatalog`（合并表文本与生成元数据，支持空 Catalog 自测）；
  - `BuildSkillPrimitives` 生成效果原语计划；
  - `CastSkill(skill, caster, allies, enemies, rng, round)` 首版执行器，已覆盖
    `damage_single / damage_aoe / multi_hit / heal / shield / stat_buff / stat_debuff /
    buff_debuff / control / lifesteal / reflect / revive / energy / dispel /
    combo_chase` 的基础路径；`aura/trigger/conditional/passive/special` 仍作为元数据，
    未验证的触发与被动不臆造客户端表现。
- 自测代表断言：12011、15041、37154、17061、1007、43003、43027、43028、27203、
  1003、43025、1025，以及通用 `ApplyDamage` 的易伤/护盾吸收。

### 8.3 M46b-2：队伍战斗接入技能与被动调度

- `ResolveTeamBattle(..., const SkillCatalog* skills = nullptr)` 接入
  `SkillCatalog` + `CastSkill`：
  - 每回合按速度/camp/slot/uid 排序，行动者眩晕时跳过（`consume_stun_turn`）；
  - 槽位 0 为普攻技能，槽位 1 为必杀；怒气 ≥100 且必杀存在时释放必杀并清零，
    否则释放普攻并按 `+50` 回怒（上限 `energy_max + 100`）；
  - 回合末结算 DoT（`max_hp * dot_percent_per_turn / 100`）并递减 buff 回合；
  - `BattleBuff` 新增 `is_permanent`，避免无持续时间的被动光环/反伤在回合末被误清；
  - `BattleActor::skill_slots[13]` 保留 XML 原始槽位（`skill1..skill12`、`skill100`），
    `MakeActor` 同时填充 `skill_slots` 与 `skill_ids`。
- 战斗开始被动调度（原始槽位 2..12，跳过主动槽 0/1）：
  - `energy`：进场怒气加成（如 `1003` 初始能量 +100，首回合即可必杀）；
  - `aura` / `reflect`：通过 `CastSkill` 安装永久团队/自身 buff（如 `1007` 全体攻击 +10%、
    `27233` 三倍反伤、`21301` 全体反伤 +21% 光环）；
  - `revive`：授予一次死亡复活（`revive_charges=1`、`revive_hp_percent` 取 `percent_bp/100`，
    默认满血；复活时回满怒气，如 `1025`）。
- 反伤与复活执行：
  - `skill_coverage.py --cpp` 为 `reflect` 族提取 `reflect_bp`（“双倍/三倍/1-2/21%”等），
    生成表与 `SkillDef`/`SkillPrimitive` 增加 `reflect_bp`；
  - `StatsResolver::ApplyDamage` 在致死时消耗复活次数并恢复 HP，返回 `revived/revived_hp`；
  - 主动技能与普攻命中后，若目标带反伤 buff，按 `per_hit/raw_damage * reflect_bp / 10000`
    对攻击者反伤（反伤本身不再触发反伤），并写入带 `skill_id` 的日志；
  - 复活时写入 `heal` 日志，便于后续回放与真机核对。
- 事件式被动调度（`timing_mask` / `condition_mask`）：
  - `skill_coverage.py --cpp` 为每条技能生成 timing/condition 位掩码
    （`before_ultimate` / `after_ultimate` / `normal_attack` / `low_hp_target` 等），
    `SkillDef` 增加 `HasTiming` / `HasCondition`；
  - 槽位 2..12 的被动在普攻/技能后按时机触发：
    - `combo_chase`：`normal_attack` 时机在普攻后按 `chance_bp/percent_bp` 触发追加普攻
      （如 `43017` 100% 追击），`after_ultimate/ultimate` 时机在必杀后触发（如 `17328`）；
    - 必杀前：`control`（`17243` 念力）与 `dispel`（`17284` 圣灵净化、`43025/43026`）
      先于必杀结算；
    - 必杀后：`control` 类被动按 `after_ultimate` 时机再施放（如 `43024` 炫光迷神）；
    - 追加攻击复用普攻公式、不额外回怒，并通过 `skill_id` 写入日志；
  - `CastSkill` 的 `dispel` 支持 `TargetEnemy + TargetAlly` 双边处理：
    `17284` 可同时移除敌方增益与我方减益。
- 条件倍率与被动伤害系数：
  - `skill_coverage.py --cpp` 新增 `multiplier_bp`（如“3倍”=30000）；
  - `SkillCastModifiers` 由队伍战斗按被动槽位组装并传入 `CastSkill`：
    - `12013`（`Passive + DamageCoefficient + ultimate`）把必杀伤害系数提升到 212%；
    - `17263`（`LowHpTarget + ultimate`）在目标生命低于 20% 时把必杀伤害乘以 3；
  - 修正 `BuildSkillPrimitives` 的 `100%` 基准不变，条件倍率只作用于命中目标的
    单次伤害；默认 `damage_bp=10000` 保持旧调用方行为。
- 开场光环（`on_enter`）扩展：
  - 生成表将“造成的伤害/提升伤害”识别为 `DamageValue` 属性，`8004/38063/37153`
    等开场伤害光环可进入 `kStatBuff`；
  - `SkillDef` 的 `Attack/Hp/DamageValue` 属性与 `BattleBuff` 扩展：
    - `1028/1036/1040` 等开场攻击/生命百分比光环直接作用于全队；
    - `1040` 等永久生命光环同步按比例放大 `max_hp` 与当前 `hp`（`TotalMaxHp` 同步）；
    - `8004/38063` 等 `DamageValue` 光环提升 `BattleStats::damage_dealt_percent`，
      技能与普攻伤害均按该比例放大；
  - `8006` 等 `TeamEffect + OnEnter` 的减伤光环生成永久 `damage_taken_percent` 负值，
    在 `StatsResolver::ApplyDamage` 中减伤；避免 `BuildSkillPrimitives` 把
    primary=Aura 的“造成的伤害增加”误当成攻击型 damage primitive；
  - 固定值光环：`flat_value` 支持“2000万生命/800万攻击力/护甲+50”等中文数值，
    `BattleBuff.attack_flat` 进入 `StatsResolver::Resolve`，生命固定值光环直接加到
    `max_hp/hp`（如 `5000` 全体 +20,000,000 生命、`5001` 全体 +8,000,000 攻击）；
  - 能量被动：生成表新增 `energy_value`（解析“恢复/降低 N 点能量”，带符号），
    进场 `EnergyMax` 提升 `energy_max`、`InitialEnergy` 提升初始怒气；
    必杀后能量被动按 `AfterUltimate/Ultimate` 触发（`17214` 回复 25，
    `15024/17174` 按概率扣除敌方 50 能量）；`CastSkill` 的 `kEnergy` 支持
    `EnergyMax` 与负向抽能；
  - 必杀前 `StatDebuff`（如 `17185/27185` 死亡印记）只保留 stat-debuff primitive，
    避免触发被动里同时声明的 `buff_debuff` 被误当成 DoT；
  - 必杀后 `StatBuff`（伤害增益/减伤，如 `15144/17283/15104/15154`）直接生成
    短期 buff，`damage_mitigation` 标签写入 `damage_taken_percent` 负值；
    `37156` 灵犀按 `stack` 条件叠加，最多 4 层；
  - 开场光环只执行纯光环 primitive：`Aura` 只保留 `StatBuff`、`Reflect` 只保留
    `Reflect`、`Shield(OnEnter+TeamEffect)` 只保留 `Shield`，避免 `38093`/`47114`
    等描述里同时带攻击的技能在开局偷偷造成伤害；敌方领域光环（`37113/47114`）
    对敌队写入负 `damage_dealt_percent`；`38093` 等带持续时间的己方减伤按
    `duration` 安装非永久 buff；
  - 新增 `self_mitigation` 标签：`37233/37234/37235/47233` 等“受到伤害减伤”
    被动在开场安装永久自身 `damage_taken_percent` 负值；
  - 新增回合开始驱散相位：`37081/47078` 在每回合开始净化己方减益/驱散敌方增益，
    `37058/47057` 等带 `weather/state` 条件的觉醒不触发；
  - 新增出手前攻击翻倍：`_multiplier_bp` 识别“翻倍”=20000；
    `38033`（必定）/`37293`（20% 概率）/`47294`（100%）在行动前给自身安装
    当回合 `attack_percent +100` 的临时 buff；
  - 新增受击反击：`47237/37242`（`primary=Passive`、`timing=on_attacked`、
    `times=1`）在受到敌方行动伤害后立即反击 1 次普攻，同一次行动同一目标只触发一次；
  - 新增伤害回避标签 `damage_negate`：`37195/47017/47195/43021/47194/37096/47097`
    等在命中前按 `chance_bp`（无则 `percent_bp`）掷骰，成功时本次伤害完全抵消；
    带 `target_ally` 的 `43021/47194` 会扫描己方存活单位作为团队保护者；
    `negate_stun` 标签（`43021/47194` 100%、`47195` 按 `percent2_bp` 30%）会在
    回避成功后眩晕攻击者 1 回合；
  - 新增多充能可恢复护盾标签 `jade_shield`：`37053`（7 充能/40%）、`37054`
    （默认 7 充能/80%）、`47054`（8 充能/100%）在开场安装可充能护盾；
    `BattleBuff` 增加 `shield_max_charges/shield_recharge_delay/shield_recharge_left`，
    每次受击消耗 1 充能并按百分比吸收，耗尽后 2 回合恢复全部充能；
  - 新增无敌标签 `invulnerable`（“无视伤害/无敌N回合”），并扩展 duration 解析
    支持“无敌N回合”：`38033/37302/47299` 开场安装 1 回合
    `damage_taken_percent=-100`，`47197` 为 2 回合；必杀后无敌类
    `17213/17156/27213/27156` 在必杀后给自身安装 1 回合无敌（额外保留 1 次
    回合末递减以覆盖下一回合）；
    `BattleLogEntry.revived` 标记复活日志，`37302/47299` 复活后重新安装
    `on_enter` 无敌（同样保留额外递减，覆盖下一回合）；
  - 新增持续治疗 `heal_percent_per_turn` 与死亡触发相位：`43030` 消逝浅吟在持有者
    死亡后给存活队友安装 3 回合 HoT（每回合回复 10% 最大生命），回合末先结算
    DoT 再结算 HoT 并写入 `heal` 日志；
  - 治疗减益与必杀回血：修正“重创敌人…治疗效果降低”归类为
    `DamageSingle + stat_debuff + heal_reduction`（`17224/17016/17126/27224/27016/
    27086/27126`），`BattleBuff.heal_taken_percent` 同时作用于 `CastSkill` 治疗
    与回合末 HoT；`2003/2007` 必杀后按 `chance_bp` 触发 `percent2_bp` 最大生命
    治疗（2% 概率回复 10%/5%），并让 `InitialEnergy/EnergyMax` 对任意 primary
    家族的被动生效（`2003/2007` 开局正确获得 +100 能量）；
  - 新增沉默标签 `silence`（“无法使用技能/沉默”）：`37282/47279` 的控制 primitive
    改为 `BattleBuff.is_silence`，被沉默角色仍可普攻但无法释放普攻技能/必杀，
    回合结束按 timed buff 递减。
- 新增自测：
  - `27233` 安装 300% 反伤并用 `12011` 命中验证 3 倍反弹；
  - `1007` 光环在 5 回合战斗中持续生效（4 次 1100 满额 + 1 次击杀余量）；
  - `1025` 被动复活一次满血并产生 `skill_id=1025` 的复活日志；
  - `27233` 被动在队伍战斗中反弹普攻并反杀敌人；
  - 生成表 `reflect_bp` 断言（`27233=30000`、`17233=20000`、`21301=2100`）及
    timing/condition 掩码断言（`17243/43017/17328/43024/17284/17263`）；
  - `43017` 在普通技能后必定追加一次普攻；
  - `17243` 必杀前眩晕使首回合敌方跳过，`17328` 在必杀后触发追击；
  - `17284` 单次施放同时移除敌方增益与我方减益；
  - `12013` 被动把必杀伤害从 1700 提升到 3604（212%）；`17263` 仅对 20% 血量以下
    目标把必杀伤害从 1000 提升到 3000；
  - `1028` 开场攻击/生命 +50%（伤害 1500、最大生命 1500），`1040` 生命 +80%
    （最大/当前生命 1800），`8004` 伤害 +15%（伤害 1150），`8006` 受到伤害 -15%
    （1000 → 850）；
  - `5000` 全体 +20,000,000 最大/当前生命，`5001` 全体 +8,000,000 攻击
    （`12011` 伤害 8,001,000）；
  - `1005` 提升 `energy_max` 至 200 且不给初始怒气；`17185` 必杀前标记使
    `12012` 伤害 1700→5100；`15144` 必杀后下回合普攻伤害 1000→1200；
    `15104` 下回合受到技能伤害 1000→800；`15024` 必杀后抽干 50 能量使敌方
    首回合改放普攻；`37156` 普攻伤害依次 1000/1300/1600/1900/2200（4 层封顶）；
  - `37233` 自身减伤 10%（受击 1000→900）；`37113` 敌方领域使敌方伤害
    1000→900；`38093` 开局不再静默造成伤害；`37081` 回合开始净化队友 DoT，
    `47078` 回合开始清除敌方攻击增益（1000 而非 2000）；
  - `38033` 行动前攻击翻倍使普攻 1000→2000；`37293` 在 100 个种子中同时出现
    1000 与 2000 两种首击；`47237` 被击后反击 1 次并写入 `skill_id=47237` 日志；
  - `37195` 在 100 个种子中既有抵消首击的样本也有正常受到 1000 伤害的样本；
  - `37053` 前 7 次受击伤害 600、第 8 次破盾 1000、第 9 次恢复后再次 600；
    `43021` 回避后使攻击者下一回合眩晕跳过攻击；
  - `17213` 必杀后第 2 回合敌方攻击不造成伤害，第 3 回合恢复 1000；
    `38033` 第 1 回合无视伤害、第 2 回合正常受到 1000；`38093` 减伤
    800/800/800 后第 4 回合恢复 1000；`37302` 复活后第 3 回合无敌、第 4 回合
    再次受到 1000 并结束；`43030` 阵亡后队友连续 3 回合各回复 700（受击后
    有效治疗量），合计 2100；
  - `17224` 造成 500 伤害并写入 2 回合 `heal_taken_percent=-50`；治疗减益下
    `43030` 的 HoT 从 100 降到 50；`2003` 在 500 个种子内触发 10% 最大生命
    治疗 100；
  - `37282` 施加 `is_silence` 而非 `is_stun`；两回合沉默期间角色只用普攻
    （`skill_id=0`），沉默结束后恢复释放必杀 `12022`。

### 8.4 M46b-3：world.cpp 真实战斗入口接入（opt-in）

- `World` 构造时建立 `SkillCatalog skill_catalog_(catalog)`；
- 新增 `MakePlayerTeam` / `MakeRivalTeam` / `MakeEnemyTeam` / `UseTeamBattle` /
  `WriteTeamStructDatas`：
  - 玩家队伍按真实布阵槽位 1..8 取最多 6 只（M46b-3 落地，详见 §8.7；早期实现曾按 `role.gers` 前 6 只占位）；
  - 敌方支持单个 `MakeEnemy` 或 `ArenaRival::gers` 多精灵；
  - `UseTeamBattle` 在 `PKQ_TEAM_BATTLE` 未显式设为 `0` 且
    `player.count + enemy.count > 2` 时开启（M46b-4 已切为默认开启；
    单玩家+单敌人仍走旧 1v1 路径与字节布局）；
  - 队伍战斗走 `ResolveTeamBattle(..., &skill_catalog_)` 与
    `BuildTeamReplay` / `WriteTeamReplay`，保留 6v6 `p_fighter` 与动作流。
- 初始接入入口：`cs_battle_challenge`（副本）、竞技场 NPC 镜像战、真实 PvP 战；M46b-3 已扩展到其余旧 `ResolveBattle` 入口，详见 §8.7。
- 手动验证（独立端口 + fresh DB + 2 个持有精灵 + `PKQ_TEAM_BATTLE=1`）：
  `cs_battle_challenge` 返回 3 个 fighter，slot/camp 为 `(1,0),(2,0),(255,1)`，
  动作流可解析；未设置该环境变量时同一账号返回旧 1v1 的 2 个 fighter。
- 已完成：客户端布阵槽位与真机 Frida 6v6 回归见 §8.23；`PKQ_TEAM_BATTLE`
  已默认开启，`PKQ_TEAM_BATTLE=0` 可显式回退旧 1v1 writer。

### 8.5 验证记录（M46b 本轮）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check
python3 tools/persistence_check.py --port 12388 --db /tmp/pkq_m46_pc.db --binary build/pkq-server
python3 tools/vertical_slice.py 12392 acc_m46bsafe   # 独立端口 + fresh DB
```

- 构建、`--self-test`（含 M46b-0/1/2 新断言）、ctest 通过。
- `skill_coverage.py --self-check`：`1483/1483`、`UNKNOWN PENDING (0)`、
  `SELF-CHECK PASSED: 20 representatives, 20 families covered`。
- `persistence_check.py --port 12397 --db /tmp/pkq_m46b2_pc.db`：`ALL CHECKS PASSED`（266 PASS）。
- `vertical_slice.py 12392 acc_m46b2a` 在独立端口 12392 + fresh DB 已通过：
  `ALL CHECKS PASSED`（418 PASS）。
  为此在 `tools/vertical_slice.py` 的付费抽卡段前先消耗日签随机获得的 20001（精灵球），
  消除“初始钱包应为空”的随机假设；此前 2 条失败与战斗/技能代码无关。
- **环境注意**：原 12381 服务同时监听 HTTP 端口 12380，且该端口也接受 framed 流量；
  本轮曾误在 12380 上执行切片测试，后续测试必须避开 12380/12381，使用独立高端口和临时 DB。

### 8.6 M46b-2e：触发时机族（on_damaged / on_crit / on_dodge / round_end）

#### 盘点与选样（待办小节，已完成）

用 `tools/skill_coverage.py` 的记录分类统计四类时机（修正“受到伤害提高/减少”“附 N 点暴击”
等非触发文本后）：

- `on_damaged` 20 条（例：27235 反弹链接、37053/47054 龙之宝玉、37195 乌鸦分身、
  38053 龙闪、38015 究极之日）；
- `on_crit` 5 条（17204/27204 喷射水柱、17106/27106 神之连击、2006 初始流血）；
- `on_dodge` 4 条（37177 暗影诅咒、38043 惩戒、47175 幽影替身、43029 灵巧突袭）；
- `round_end` 6 条（37098/47098 报复/海龙报复、37122/47118 电场均衡、
  38054 海魂龙域、38095 无极巨炮）。

本轮挑出的代表技能（单效果、可确定性断言）：

| 时机 | 技能 | 描述要点 | 断言 |
|---|---|---|---|
| on_damaged | 27235 反弹链接 | 触发返拳/镜面反射时，额外对随机 1 名敌人造成受击 50% 的链接伤害，不再被反弹 | 27233 反伤 + 27235 时，来袭伤害 `hit` 产生 `27235` 日志且伤害 = `hit/2` |
| on_crit | 17204 喷射水柱 | 必杀若暴击则回 100 能量并追加一次必杀，最多 4 次 | 配 17173（必杀暴击 +30%）在 200 个种子内出现暴击/不暴击两态；暴击时回合 1 必杀日志 2~5 条，不暴击 1 条 |
| on_dodge | 43029 灵巧突袭 | 成功闪避攻击后蓄能，下回合攻击双倍 | 配 37195（10% 伤害回避）在 300 个种子内同时覆盖闪避与未闪避；闪避后下回合 12011 伤害 2000，否则 1000 |
| round_end | 37122 电场均衡 | 回合结束时把随机敌方生命+奥义总和变成全场最低值 | 固定场景第 1 回合 `skill_id=37122` 日志伤害 3950、剩余生命 1049 |

#### 解析器补充

- `classify()` 的 timing 从宽泛子串匹配改为按语境界定：`受到伤害时/后`（排除
  “受到伤害增加/减少”）、`若暴击/暴击时/后/则/必触发`、`成功闪避/闪避成功`、
  `回合结束/回合末`；`condition=crit` 只保留“必杀暴击提高 N% / 若暴击 / 必定暴击”
  等条件语义，避免“附 10 点暴击”噪声。
- 新增标签：`reflect_link`（27235/27236）、`dodge_charge`（43029）、
  `resource_equalize`（37122/47118）；`_multiplier_bp` 支持“双倍/两倍”。
- 重新生成 `include/pkq/skill_effects_generated.hpp`，主表保持
  `1483/1483` 覆盖、`UNKNOWN PENDING (0)`，`--self-check` 仍为 20 代表/20 族。

#### 战斗相位接入

- `on_damaged`：新增 `ApplyOnDamagedPassives(...)`，在 `CastSkill` 命中与普攻
  `basic_attack` 之后调用；带 `from_skill/lethal` 参数（当前 27235 对技能/普攻/
  致死命中均触发，链接伤害不再触发反伤/回避，日志 `action_id=51`，并记入受击方
  `damage_dealt`）。27235 这类 `reflect_link` 被动不再在开场被误当成反伤光环安装。
- `on_crit`：战斗引擎原先没有暴击语义，本轮只做可证明的最小模型：
  `BattleActor` 基础暴击率为 0（不虚构公式/暴击倍率），只累加被动描述里明确的
  “必杀/普攻暴击提高 N%”（`condition=crit` + `stat_mask=Crit` + `timing`）；
  命中暴击时给本次出手日志打内部 `BattleLogEntry.critical`（不进入 62B
  `p_fighter` / `p_action` 线格式），并触发 `on_crit` 被动（17204 回 100 能量并
  按槽位 1 追放必杀，`times>0` 时按次数封顶，`times=0` 保守按 1 次）。
- `on_dodge`：`TryNegateIncomingDamage` 成功时复用同一次回避判定回调
  `ApplyOnDodgePassives`，不再额外掷随机数；43029 安装 2 回合 `attack_percent+100`
  buff，覆盖下回合后自然过期。
- `round_end`：回合末顺序固定为 **DoT → HoT → 护盾充能 → timed buff 递减 →
  `round_end` 被动 → 死亡处理**；37122/47118 随机选 1 名存活敌人，按
  “先扣奥义再扣血 / 先加奥义（上限 `energy_max+100`）再加血”把
  `hp+anger` 调成全场最低存活单位的总和，并写伤害/治疗日志。
- 默认 1v1 `ResolveBattle` 与协议回放字节布局未改；新逻辑仅在 `SkillCatalog`
  接入 `ResolveTeamBattle` 路径生效。

#### 验证记录（M46b-2e）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB 起服务后：
python3 tools/vertical_slice.py 12392 acc_m46b2e
```

- 构建、`--self-test`（含上述 4 个代表技能断言与生成表元数据断言）、ctest 通过；
- `skill_coverage.py --self-check`：`1483/1483`、`UNKNOWN PENDING (0)`、
  `SELF-CHECK PASSED: 20 representatives, 20 families covered`；
- `persistence_check.py --port 12395 ...`：`ALL CHECKS PASSED`（266 PASS）；
- `vertical_slice.py 12392 acc_m46b2e`：`ALL CHECKS PASSED`（418 PASS）；
- 临时服务与 `/tmp/pkq_m46b2e.*`、`/tmp/pkq_check.db*` 已清理，未触碰 12381/12380。


### 8.7 M46b-3：真实布阵槽位与全战斗入口 6v6 接入

#### 协议对齐与持久化

- `xml/description/formation` 的 `postion index/level` 给出 1..8 槽解锁等级
  `0/1/20/40/60/80/240/301`（`TK_TeamData::getLimitGerByLevel @0x01f7cedc`），
  `Role::FormationSlotLimit()` 按当前等级返回已解锁槽数；`TK_TeamData::getNumInTeam`
  统计 `this+0x20..0x58` 共 8 个槽位。
- 三个写命令按客户端解码顺序实现：
  - `cs_ger_standup 0x28A7` `{u8 pos, u64 gerUID}` → `0x28A8` `{u8 status, u8 pos, u64 gerUID}`；
    校验解锁/持有，拒绝把同一精灵重复放入其他槽（拖拽走 move_pos）。
  - `cs_ger_move_pos 0x28A9` `{u8 from, u8 to}` → `0x28AA` `{u8 status, u8 from, u8 to}`；
    两个槽（含空槽）交换，锁定目标槽返回 status 2。
  - `cs_ger_unload 0x28ED` `{u8 pos}` → `0x28EE` `{u8 status, u8 pos}`；清空槽并落库。
- `rol` 侧新增 `Role::formation[8]` 与 `formation_dirty`；schema v52→v53 新建
  `role_formation(role_id,pos,ger_id)`（PK `(role_id,pos)`，1-based，`ger_id=0` 表示
  故意空槽），迁移时按 `ger.id` 顺序为每角色 seed 前 6 只；`LoadFormation` 对无行旧库
  fallback 旧 MVP 前 6 只，`SaveFormation` 在 `SaveRole` 同事务重写全部 8 行。
- `sc_ger_pos_list` 改为输出真实槽位上的精灵及其 1-based `pos`；`MakePlayerTeam` 按槽位
  顺序取最多 6 只并使用真实 wire slot；`FirstFieldedGer` / `FieldedGerCount` 统一驱动
  1v1 前排、战力展示、`sc_role_info` 字段 52 与任务/主线进度。若布阵为空（如首只精灵
  被当作材料消耗）保留旧 MVP 的 roster 首只 fallback，避免破坏既有 1v1 行为。

#### world.cpp 全战斗入口接入

在 `PKQ_TEAM_BATTLE` 未设为 `0`（M46b-4 起默认开启）且双方总单位数 >2 时，
以下 10 个入口统一走
`MakePlayerTeam` + `ResolveTeamBattle(..., &skill_catalog_)` + `WriteTeamStructDatas`，
否则继续原来的 1v1 `ResolveBattle` 与字节布局：

- 副本 `OnBattleChallenge`、世界 Boss `OnNanmFight`、道馆 `OnDojangFight`、
  竞技场 `OnPvpFight` / `FightRealRival`、战斗回放 `OnBattleReplay`、
  家园魔藤 `OnHomeCirrusFight`（保持客户端恒胜 `battle.win=true`）、
  公会膜拜 `OnFamilyWorshipFight`、飞机矿战 `OnKarosAttack`、龙穴 `OnDragonAttack`。

测试脚本同时修复了 `persistence_check.py` 的 `Server.start()`：启动前先停掉自己仍
存活的进程，并在 `wait_for_port` 后确认新进程未退出，避免旧测试进程残留导致“连到
旧服务”而掩盖迁移/重启断言（此前 phase 73/74 的重复 start 曾遗留旧监听）。

#### 验证记录（M46b-3）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB 起服务后：
python3 tools/vertical_slice.py 12392 acc_m46b3
python3 tools/vertical_slice.py 12392 m46b3x
```

- 构建、`--self-test`（新增 `FormationSlotLimit`/`SetFormationSlot`/`NormalizeFormation`
  断言）、ctest 通过；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS），其中 phase 77a 校验
  v52→v53 迁移与 28 行 roster seed 一致，77b 校验 6 槽 standup/swap/unload/锁槽拒绝/
  SIGKILL 后 8 行数据库，77c 校验 9 个入口在 `PKQ_TEAM_BATTLE=1` 下均输出 player slot
  1..6（`worship` 使用 64001 任务避免依赖 61001 领取链）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），新增步骤 4b2 校验
  move/unload/standup/锁槽拒绝且布阵宝石仍挂在原精灵；
- 临时服务与 `/tmp/pkq_m46b3.*`、`/tmp/pkq_check.db*` 已清理，未触碰 12381/12380。

### 8.8 M46c-1：层数式标记/DoT 与蓄力天照

#### 解析器补充

- `tools/skill_coverage.py` 新增 `charge` 标签与 `charge_turns` 参数：匹配
  “蓄力 N 回合”以及“需要一回合进行蓄力”，代表为 37202 天照、47199 天照.奥义
  （均 `charge_turns=1, times=20, percent2_bp=2500, anti_revive`）与 38084
  天照.血瞳。
- `GeneratedSkillEffect` / `SkillDef` 末尾追加 `charge_turns`；重新生成
  `include/pkq/skill_effects_generated.hpp`。由于 tag 名按字母排序，新标签会让
  其后 tag 位序整体后移；源码全部使用 `kSkillTagMask_*` 命名常量，不依赖数值。
- `--self-check` 的 timing 代表新增 `37202 -> (normal_attack, charge)`；生成表保持
  `1483/1483`、`UNKNOWN PENDING (0)`、20 代表/20 族。

#### 战斗接入

- **38064 凤凰火炎（层数标记）**：`BattleBuff` 新增内部字段
  `max_stacks / mark_attack_percent_per_stack / source_attack / source_slot`；
  `FindOrAddMarkBuff` 把命中标记叠加至 5 层并刷新到 2 回合，每层 `speed_percent=-5`
  （`StatsResolver` 已按层数乘算），出手前按
  `source_attack * 260% * stacks` 造成一次 `action_id=51` 火焰伤害；已有标记的目标
  受到凤王伤害时按 `ratio2_bp=38000` 放大到 380%（技能走
  `SkillCastModifiers::marked_target_*`，普攻在 `basic_attack` 中同样检查）。
- **43027 灵魂割裂（必杀后概率 DoT）**：`run_post_action_passives` 在必杀动作后按
  `chance_bp=3000` 掷概率，对本次必杀命中的存活目标挂 3 回合
  `dot_percent_per_turn=percent2_bp/100=10`；回合末 DoT 计算改为显式乘 `stacks`。
  既有测试中 `stacks=1` 的 DoT 数值不变。
- **37202/47199 天照（蓄力 1 回合）**：`BattleActor` 新增内部字段
  `charge_left / charge_skill_id`。选中带 `charge` 标签的技能时消耗本回合进入蓄力；
  下一回合无论怒气直接释放并清空蓄力（必杀槽释放时仍消耗 100 怒气并清零）。
  释放时仅执行伤害族 primitive（`times=20` 走多段），`ignore_mitigation` 无视无敌/
  减伤使 20 段各 50% 攻击生效，`anti_revive` 在命中前给目标打
  `revive_blocked`（`ApplyDamage` 的 `revive_charges` 分支检查它）。
- **灼烧与禁复活**：蓄力技能带 `dot` 标签且目标存活时，挂永久 `dot_energy_percent_per_turn
  =25`（按目标 `energy_max` 的 25% 每回合扣血，直到死亡，不再随回合递减）。
  `BattleBuff` 新增 `dot_energy_percent_per_turn`；回合末 DoT 队列同时收集
  `dot_percent_per_turn`（最大生命）与 `dot_energy_percent_per_turn`（能量上限），
  前者按层数乘算。

#### 自测断言

- 生成表元数据：37202/47199 的 `charge` 标签/`charge_turns=1`/`times=20`/
  `percent2_bp=2500`/`anti_revive`；38064 的 `ratio_bp=500`/`ratio2_bp=38000`/
  `percent2_bp=26000`/`duration=2`/stack 条件/before_action+after_action 时机。
- 动态：43027 必杀后 30% 概率触发 3 回合 10% 最大生命 DoT（同时覆盖触发与未触发
  种子）；38064 标记在 1..5 层递进/封顶、速度 `100->75`、出手前 2600→13000 伤害
  及已标记目标 380% 增伤（技能与普攻两条路径）；37202 奇数回合蓄力/偶数回合 20 段
  500 伤害与 29 次 20 点能量上限灼烧；37202 穿透无敌并无视复活；47199 必杀槽
  蓄力、释放清零怒气并回到普攻。

#### 验证记录（M46c-1）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB 起服务；账号前缀互异（避免公会名 12 字节碰撞），
# 两个账号之间重启同一 DB 的临时服务（清空内存态 talk_ring/karos 状态）：
python3 tools/vertical_slice.py 12392 m46c1x
python3 tools/vertical_slice.py 12392 z46c1z
```

- 构建、`--self-test`（新增 M46c-1 元数据与动态断言）、ctest 通过；
- `skill_coverage.py --self-check`：`1483/1483`、`UNKNOWN PENDING (0)`、
  `SELF-CHECK PASSED: 20 representatives, 20 families covered`，生成头文件
  与 `--cpp` 输出逐字节一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍为 v53，无迁移）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380；`stub_report.py --no-log` 保持 `256 implemented / 1000 stubs`。

### 8.9 M46c-2：查克拉资源与鬼影标记

#### 解析器补充

- `tools/skill_coverage.py` 新增 3 个数值参数并写入 `GeneratedSkillEffect` /
  `SkillDef` 末尾：`chakra_max`、`chakra_cost_attack`、`chakra_cost_damaged`。
  `chakra_max` 从“查克拉提升到 N 点”提取，缺省为 100；攻击消耗匹配
  “每次发动攻击/攻击/释放技能/消耗 N 点查克拉”，受击消耗匹配
  “每次受到伤害…消耗 N 点查克拉”。
- 代表值：37213 `(100,15,10)`、37217 `(100,30,20)`、37220 `(100,50,30)`、
  37223 `(100,120,80)`、47215 `(100,0,80)`；`--self-check` 增加
  `chakra_representatives` 逐项断言，主表仍为 `1483/1483`、`UNKNOWN PENDING (0)`。
- 鬼影标记沿用已有字段：37173 `ratio_bp=3000/chance_bp=5000/duration=2`，
  37174 `percent_bp=10000`（概率升为 100%），37175 `ratio_bp=5000`（增伤 50%），
  47174 `ratio_bp=7500`（增伤 75%）。

#### 战斗接入

- **查克拉资源**：`BattleActor` 新增内部字段 `chakra / chakra_max /
  chakra_cost_attack / chakra_cost_damaged / chakra_mitigation_bp /
  chakra_attack_multiplier_bp`。开场被动调度识别带 `chakra` 标签的被动，装满
  查克拉池、累计攻击/受击消耗与减伤比例，并按 `percent2_bp>0` 的后续阶段应用
  常驻攻击加成（37217/37220/37223）。
  - 每次出手前检查攻击消耗：不足时该回合无法攻击（`skipped`），足够则先扣查克拉；
    技能 `SkillCastModifiers::damage_bp` 与 `basic_attack` 同时乘以
    `multiplier_bp`（2/6/12/20 倍）。
  - `StatsResolver::ApplyDamage` 在伤害减免之后检查受击查克拉：足够支付时扣除
    `chakra_cost_damaged` 并按 `chakra_mitigation_bp` 缩放本次伤害；100% 抵御时
    直接返回 0 伤害且不消耗护盾。
  - 修复 `CastSkill`：攻击被无敌/100% 减伤完全抵消时也把 `result.cast` 置为
    true，避免调度器把已释放技能误判为失败后补一次普攻。
- **鬼影标记**：`run_post_action_passives` 处理 37173（timing `after_attack` +
  dispel 家族 + 概率/时长）：命中敌人后按 50% 概率（带 37174 时 100%）挂
  `buff_id=37173`、持续 2 回合的 debuff，`damage_taken_percent` 为 30%（带 37175
  为 50%，带 47174 为 75%）。鬼影拥有者（携带 37173/37174/37175/47174 任一个）
  免疫；全场同时最多存在 2 个鬼影标记；标记记录 `source_uid`，来源拥有者死亡时
  `process_deaths` 清除其施加的全部鬼影。
- 37177 暗影诅咒需要把命中伤害值/来源/日志传入现有的闪避判定钩子；后续由
  M46c-4（§8.11）接入闪避成功后的鬼影代伤路径。

#### 自测断言

- 生成表：37213/37217/37220/37223/47215 的 `chakra_max/attack/damaged` 数值，
  37173/37174/37175/47174 的增伤/概率/时长字段。
- 动态：37213 两次攻击/受击后耗尽查克拉（4 回 2000 伤害、4 回 900 承伤、第 5 回
  起停止攻击且承伤回到 1000）；47215 用 80 查克拉完全抵消一次 1000 伤害后失效；
  鬼影 30%/50%/75% 三档增伤、鬼影拥有者免疫、来源死亡清除标记，以及 3 名鬼影
  攻击者打 3 目标时每回合最多 2 个目标出现 910 增伤（封顶 2 个在场）。

#### 验证记录（M46c-2）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；账号前缀互异，两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c2x
python3 tools/vertical_slice.py 12392 z46c2z
```

- 构建、`--self-test`（新增查克拉/鬼影元数据与动态断言）、ctest 通过；
- `skill_coverage.py --self-check`：`1483/1483`、`UNKNOWN PENDING (0)`、
  `SELF-CHECK PASSED: 20 representatives, 20 families covered`，生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.10 M46c-3：on_death 专属形态（秽土转生 / 星核涅槃）

#### 识别方式与状态字段

- 开场被动调度把 `primary_family == Revive` 且带 `condition=state` 的被动识别为
  专属形态，不再安装通用的一次满血复活；按数据字段分型：
  - `stat_mask` 含 `Hp`：星核涅槃（37236/47234，`special_revive_kind=3`）；
  - `multiplier_bp > 10000`：超.秽土转生（38085，`multiplier_bp=50000`，
    `special_revive_kind=2`）；
  - 其余：秽土转生躯体（47193，`special_revive_kind=1`）。
- `BattleActor` 新增内部字段：`special_revive_skill_id / special_revive_kind /
  special_revive_stage / repair_left / special_state_round`。通用复活
  `revive_charges` 路径与协议字段保持不变。
- `TrySpecialRevive` 逻辑放在 `process_deaths`：先于鬼影清理和 on_death 治疗执行，
  复活后重置 `death_handled`；`revive_blocked`（37202/47199 禁复活）同样阻止专属形态。
- 修复状态（`repair_left=1`）在 `StatsResolver::ApplyDamage` 开头直接返回 0 伤害，
  在回合循环中跳过出手；回合末 `advance_special_forms` 在进入后的下一回合结束时
  恢复形态并写治疗日志。

#### 形态行为

- **47193 秽土转生躯体**：第一次死亡 → 破损躯体，恢复最大生命与怒气并写
  `revived=true` 日志；第二次死亡 → 进入 1 回合修复状态（`hp=1`、无法出手、
  不受伤害）；若此时其他己方单位全部存活则回合末恢复满血满怒并写
  `heal=max_hp-1` 日志，否则修复失败直接死亡。修复使用
  `special_state_round` 保证至少跳过下一回合。
- **38085 超.秽土转生**：死亡直接进入修复状态；进入时若还有其他存活己方，则立即
  对随机至多 3 个存活敌人各造成 `5 × 攻击` 的尾兽螺旋丸伤害（
  `action_id=51`、`skill_id=38085`），随后进入免伤/禁手修复状态；1 回合后恢复全部
  生命；无其他存活己方时立即失败（不触发攻击）。
- **37236/47234 星核涅槃**：第一次死亡 → 回到星核，恢复满血满怒并写 revive 日志；
  星核在下一回合结束前若被击毁则永久死亡；若存活过该回合，则进化为原形态、
  恢复满血满怒并清除全部 `is_debuff` 负面效果。
- 修复失败检查在每次 `process_deaths` 末尾扫描所有 `repair_left>0` 单位：若队内无
  其他 `hp>0` 单位立即置零死亡并禁用专属形态；`advance_special_forms` 在回合末
  `process_deaths` 之后执行，避免被同一回合的 DoT/反击误判。

#### 自测断言

- 生成表：47193/38085/37236/47234 均为 `Revive` 且带 `State` 条件；38085
  `multiplier_bp=50000`；星核两个技能 `stat_mask` 含 `Hp`。
- 动态：47193 两段死亡（第 1 回合复活满血、第 2 回合进入修复、第 3 回合免伤/禁手、
  第 4 回合恢复后继续 12011 输出 1000），以及无队友时第 2 次死亡直接失败；
  38085 首回合死亡触发 3 目标各 5000 伤害（合计 15000）、第 2 回合免伤且治疗 999、
  第 3 回合恢复输出，以及无队友时立即失败且不触发攻击；37236/47234 星核在同一
  回合被二次击杀永久死亡，或在存活一回合后进化并驱散沉默使第 3 回合重新释放
  12011；`revive_blocked` 阻止 47193 复活。

#### 验证记录（M46c-3）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；账号前缀互异，两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c3x
python3 tools/vertical_slice.py 12392 z46c3z
```

- 构建、`--self-test`（新增 on_death 形态元数据与动态断言）、ctest 通过；
- `skill_coverage.py --self-check`：`1483/1483`、`UNKNOWN PENDING (0)`、
  `SELF-CHECK PASSED: 20 representatives, 20 families covered`，生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.11 M46c-4：闪避几率与暗影诅咒代伤

#### 数据识别与接入

- `BattleActor` 新增内部字段 `dodge_bp`（万分比，10000 = 100%）：开场被动调度把
  `primary_family == Passive`、`stat_mask` 含 `Dodge`、`condition_mask` 含
  `Dodge` 且 `percent_bp > 0` 的被动累加到 `dodge_bp`（上限 10000），覆盖
  37176（+20%）、37178（+30%，与 37176 合计 50%）、47175（+55%）。
- `TryNegateIncomingDamage` 在既有伤害抵消被动之前先按 `dodge_bp` 掷一次闪避；
  原有无闪避字段的 actor 不额外消耗 RNG，伤害抵消被动（37195/47017/47194/
  37096 等）的随机顺序保持不变。
- 任意一次成功闪避（闪避几率或抵消被动）都会调用 `ApplyOnDodgePassives`，继续
  支持 43029 的下回合双倍蓄能。
- 新增 `DodgeRedirect` 输出：当闪避者携带 `timing=on_dodge`、`condition=dodge`、
  非 `dodge_charge` 且 `multiplier_bp > 10000` 的被动时，从双方队伍中查找第一个
  存活的、带 `37173` 鬼影标记的非闪避者作为代伤目标，记录技能 id 与倍率；
  37177/47175 的 `multiplier_bp` 均为 20000。没有鬼影目标时按普通闪避处理，
  不产生代伤日志。
- 主动技能路径（`CastSkill`）与普攻路径（`basic_attack`）都在命中伤害计算完成后
  应用代伤：以该次攻击的最终伤害为基数乘以 `multiplier_bp/10000`（2 倍），
  再进入代伤目标的 `ApplyDamage`（正常受其减伤/护盾/复活影响）；成功造成伤害时
  写 `action_id=51`、`skill_id=37177/47175`、`actor_slot=闪避者`、
  `target_slot=代伤目标` 的日志，原目标不受伤。普攻代伤只在该次闪避真正触发
  代伤时才补掷伤害浮动，不影响普通闪避的随机序列。

#### 自测断言

- 生成表：37176/37178 是 `Passive` 且带 `Dodge` 属性与 `Dodge` 条件，
  `percent_bp` 分别为 2000/3000；37177/47175 带 `OnDodge` 与 `Dodge` 条件且
  `multiplier_bp=20000`；47175 同时带 5500 的 `Dodge` 属性。
- 动态：强制 100% 闪避的 37177 与 47175 分别面对 12011 技能和普攻时，鬼影目标
  代替承受 2 倍伤害（技能首击 2000，日志 `actor=0/target_slot=-2/skill_id=被动`），
  闪避者全程 0 伤害；场上没有鬼影目标时 37177 只闪避不产生代伤日志且闪避者仍为
  0 伤害。

#### 验证记录（M46c-4）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c4x
python3 tools/vertical_slice.py 12392 z46c4z
```

- 构建、`--self-test`（新增闪避与代伤元数据/动态断言）、ctest 通过；
- `skill_coverage.py --self-check`：`1483/1483`、`UNKNOWN PENDING (0)`、
  `SELF-CHECK PASSED: 20 representatives, 20 families covered`，生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.12 M46c-5：太阳召唤（37237 / 37238 / 37240 / 37241 / 47235）

#### 识别与配置

- 不新增 `BattleActor` 字段，按被动槽内的技能 id 组合计算召唤配置：
  - **37237**：基础太阳（`multiplier_bp=30000`，1 个太阳、每次 1 次攻击）；
  - **47235**：超级召唤（`multiplier_bp=50000`、`times=2`，2 个太阳、每次 2 次攻击）；
  - **37238**：太阳耀斑，将倍率提升到 `def->multiplier_bp=50000`（基础形态 5 倍）；
  - **37240**：攻击次数 +1；
  - **37241**：攻击次数 +2，存在时替换 37240（两者同时携带按 +2 计算，不叠加）；
  - 同时携带 47235 与 37240/37241 时在基础 2 次上继续按替换规则增加次数。
- 触发点位于回合循环的“本次出手完成”标记之后：主动技能、普攻、蓄力起手都算一次
  出手；被眩晕、修复状态、查克拉不足跳过时不触发。触发条件要求施法者存活且敌方
  仍有目标。
- 每次触发按 `太阳数 × 攻击次数` 逐次结算；每次随机从存活敌方中选 1 个目标，
  造成 `施法者攻击 × multiplier_bp / 10000` 的伤害（走 `ApplyDamage`，受目标
  减伤/护盾/复活影响），日志 `action_id=51`、`skill_id=37237/47235`、
  `actor_slot=施法者`、`target_slot=太阳目标`，伤害计入施法者 `damage_dealt`；
  产生伤害后调用 `process_deaths` 处理死亡。47238 的不可驱散灼烧后续由 §8.15 接入。

#### 自测断言

- 生成表：37237/47235 均为 `Trigger` 且 `timing_mask` 含 `OnEnter|AfterAction|
  NormalAttack`，倍率分别为 30000/50000，47235 `times=2`；37238 倍率 50000；
  37240/37241 均为 `ComboChase`。
- 动态：
  - 37237 在主动技能 12011 后与普攻后都只触发 1 次、每次 3000（3 倍攻击）；
  - 37238 将单次伤害提升到 5000；
  - 37240 → 2 次共 6000，37241 → 3 次共 9000，37240+37241 同时携带仍为 3 次
    共 9000；
  - 47235 单次出手触发 4 次（2 太阳 × 2 次）每次 5000、合计 20000；双目标场景下
    4 次攻击均命中 -1/-2 中存活的敌人。

#### 验证记录（M46c-5）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c5x
python3 tools/vertical_slice.py 12392 z46c5z
```

- 构建、`--self-test`（新增太阳召唤元数据/动态断言）、ctest 通过；
- `skill_coverage.py --self-check`：`1483/1483`、`UNKNOWN PENDING (0)`、
  `SELF-CHECK PASSED: 20 representatives, 20 families covered`，生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.13 M46c-6：生命链接（15034 / 17254 / 27254 / 27146 / 17146）

#### 状态与链接形成

- `BattleBuff` 新增内部字段 `link_share_bp`（万分比，0 表示非生命链接），链接标记
  复用已有的 `source_uid`（链接拥有者）、`source_slot` 与 `damage_taken_percent`
  （哀伤之触增伤），`is_debuff=true`、`is_permanent=true`。
- 被动识别：`15034`（50%）、`17254/17146`（70%）、`27254/27146`（100%）作为
  链接技能；`17256` 令链接目标 +1（随机补一个未被命中的存活敌人），`27256`
  令链接目标变为敌方全体；`17255` 令被链接单位承伤 +50%，`27255` 令其承伤 +100%
  （写入链接标记的 `damage_taken_percent`）。
- 触发时机：拥有者在回合中释放必杀（`use_ultimate` 且非蓄力释放）后，从本次必杀
  日志里收集被命中的敌方槽位；若携带 `27256` 直接取全部存活敌人；若携带 `17256`
  再随机补充一个未命中敌人。形成新链接前先清除该拥有者旧的链接标记，再给目标挂
  上新的链接标记（`buff_id=链接技能 id`、`link_share_bp=percent_bp`）。
- 新增 `ApplyLinkCascade`：当一个带链接标记的单位受到直接伤害 `D` 时，双方队伍中
  所有拥有同一 `source_uid` 链接标记的其他单位承受
  `D × link_share_bp / 10000` 的额外伤害（走 `ApplyDamage`，受目标承伤增减、
  护盾、复活影响）。额外伤害不会递归再触发链接；成功造成伤害时写
  `action_id=51`、`skill_id=链接技能 id`、`actor=链接拥有者`、`actor_slot=拥有者槽位`、
  `target_slot=被传导目标` 的日志，并补写目标的复活日志（若触发复活）。
- 已接入的伤害路径：`CastSkill` 的直接伤害与闪避代伤、`basic_attack` 的直接伤害与
  闪避代伤、太阳召唤伤害；DoT、回合前标记、被动反击/反射等路径的链接传导后续由
  §8.18 补齐。

#### 自测断言

- 生成表：15034/17254/27254/27146 的 `percent_bp` 分别为 5000/7000/10000/10000
  且带 `Ultimate` 时机；17255 `ratio_bp=5000`、27255 `multiplier_bp=20000`；
  17256 为 Passive、27256 `target_shape=aoe`。
- 动态：
  - 15034 + 17256：必杀命中 -1 后链接 -1 与随机一个其他敌人（3 敌中仅额外 1 个），
    首回合不产生链接日志；第 2 回合 12011 命中 -1 后，另一个被链接敌人承受
    `D × 50%` 的额外伤害；
  - 27254 + 27256：链接全部 3 个敌人，第 2 回合命中 -1 后 -2/-3 各承受与命中伤害
    相同的 100% 传导伤害；
  - 27255：同种子对比下被链接单位的承伤翻倍，且传导伤害等于翻倍后的命中伤害。

#### 验证记录（M46c-6）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c6x
python3 tools/vertical_slice.py 12392 z46c6z
```

- 构建、`--self-test`（新增生命链接元数据/动态断言）、ctest 通过；
- `skill_coverage.py --self-check`：`1483/1483`、`UNKNOWN PENDING (0)`、
  `SELF-CHECK PASSED: 20 representatives, 20 families covered`，生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.14 M46c-7：决斗基础与追打/必暴击（37132 / 47134 / 37134 / 37135 / 37138 / 47136）

#### 触发与结算

- 识别方式：被动槽内 `primary_family=ComboChase`、`timing=NormalAttack`、
  `condition=Round`、`times>0` 的技能（当前命中 37132/47134，`times=15`）。
- 触发时机：角色在自身回合完成回合前标记结算后、查克拉/主动技能/普攻之前检查；
  若找到决斗技能且敌方有存活目标，则随机选择 1 个存活敌方（`rng` 均匀抽取），
  直接执行决斗并跳过本回合的查克拉消耗、主动技能与普攻；决斗后标记 `acted=true`，
  仍参与回合结束状态结算。
- 决斗过程：双方轮流进行普攻，各最多 `times`（15）次；任一方死亡立即中止。
  每次攻击独立结算：攻击方 `Resolve().attack` + `RollSpread` + `DamageFromRoll`
  + 攻击方 `damage_dealt_percent`，再走 `ApplyDamage`（正常受目标减伤/护盾/复活
  影响）；日志 `action_id=21`、`skill_id=决斗技能 id`、`actor/actor_slot` 为攻击方、
  `target_slot` 为对手；不触发 `ApplyOnDamagedPassives`、反击、反射、生命链接传导、
  太阳召唤与 on_dodge 等额外效果（符合“过程中无法触发技能和特殊效果”）。
  决斗结束后调用 `process_deaths` 处理死亡。
- 强化：
  - `37134` 追打：每次攻击后 10% 概率追加 1 次不递归的普攻；
  - `47136` 角逐：每次攻击后 35% 概率追加 1 次普攻且该追加攻击必定暴击；
  - `37135` 要害打击：决斗攻击暴击率 +30%；
  - `37138` 终极打击：决斗攻击必定暴击（日志 `critical=true`）。
  追打/角逐的额外攻击均为“每次基础攻击后最多追加 1 次”，追加攻击本身不再掷追加。
- 后续切片已补齐：37137/47137、37140/37142/47139 见 §8.16（M46c-9），
  38073-75 炼炎空间见 §8.21（M46c-14）。37133/47135 见 §8.41（M46c-19），
  与 38074 共用决斗后存活恢复 HP/怒气。

#### 自测断言

- 生成表：37132/47134 为 `ComboChase`、`NormalAttack` + `Round` 条件且
  `times=15`；37134 `chance_bp=1000`；37135 `percent_bp=3000`；
  37138 带 `Crit` 属性；47136 `chance_bp=3500` 且带 `AfterAttack`。
- 动态：
  - 37132/47134 在携带 12011 的回合仍只执行决斗：首回合双方各 15 次
    `action_id=21、skill_id=决斗 id` 日志，未释放 12011；
  - 37134 与 47136 均产生超过 15 次的决斗攻击；47136 的额外攻击全部
    `critical=true` 且数量等于总攻击数减 15；
  - 37138 使 15 次决斗攻击全部 `critical=true`；
  - 双目标场景下决斗 15 次攻击全部落在随机选中的同一个存活敌方槽位（-1 或 -2）。

#### 验证记录（M46c-7）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c7x
python3 tools/vertical_slice.py 12392 z46c7z
```

- 构建、`--self-test`（新增决斗元数据/动态断言）、ctest 通过；
- `skill_coverage.py --self-check`：`1483/1483`、`UNKNOWN PENDING (0)`、
  `SELF-CHECK PASSED: 20 representatives, 20 families covered`，生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.15 M46c-8：月亮守护/免控（37257/47255）与旭日灼烧（47238）

#### 月亮守护与免控

- `BattleActor` 新增内部字段 `control_immune` 与 `moon_guard`。开场被动调度遇到
  `tag_mask` 含 `ControlImmune` 的被动（37257/47255）时：
  - 自身 `control_immune=true`、`moon_guard=true`；
  - 47255 额外令自身速度 +350，并从其他存活队友中随机抽最多 2 个
    `moon_guard=true`。
- **免控**：`has_stun`/`has_silence` 对 `control_immune` 角色直接返回 false；
  `CastSkill` 的控制 primitive 对免控目标不再挂眩晕/沉默，但仍算一次成功施法
  （避免调度器回退普攻）；37173 鬼影标记对免控目标也跳过。
- **1 血守护**：`StatsResolver::ApplyDamage` 在扣血前若目标 `moon_guard=true` 且本次
  伤害足以致死，则将实际 `hp_loss` 截断为 `target.hp - 1`（`hp=1` 时为 0），
  目标保持 1 点生命且不触发死亡/复活。该守护在整场战斗持续生效（月亮未实现为
  独立可击杀单位，已列入后续可细化项）。

#### 旭日灼烧

- `BattleBuff` 新增内部字段 `dot_attack_percent_per_stack`（按来源攻击力每层百分比）
  与 `is_undispellable`。47238 由太阳召唤器携带时，每次太阳命中目标会：
  - 没有灼烧则创建永久、不可驱散减益（`buff_id=47238`、`stacks=1`、
    `max_stacks=25`、`dot_attack_percent_per_stack = multiplier_bp/100 = 400`、
    `source_attack=当前攻击`、`source_slot`/`source_uid` 记录来源）；
  - 已有灼烧则叠层 +1（上限 25），并刷新来源攻击/槽位/层百分比。
- 回合末 DoT 结算新增攻击力层数分支：
  `raw = source_attack × dot_attack_percent_per_stack × stacks / 100`，
  走 `ApplyDamage`；日志 `action_id=51`、`skill_id=buff_id`、`actor/actor_slot`
  指向真实来源（按 `source_slot` 在敌方队伍查找），并把伤害计入来源
  `damage_dealt`；普通百分比 DoT 与能量 DoT 逻辑保持不变。
- `CastSkill` 驱散分支在移除友方减益时跳过 `is_undispellable` 标记，灼烧不会被
  43026 等驱散移除。

#### 自测断言

- 生成表：37257/47255 含 `ControlImmune` 标签且为 `OnEnter`；47255 额外含
  `TargetAlly` 与 `Speed` 属性；47238 `multiplier_bp=40000`、`NormalAttack` 时机、
  `Stack` 条件与 `Dot` 标签。
- 动态：
  - 37257：敌方致死攻击后自身保留 1 血（`damage=999, hp_left=1, lethal=false`），
    敌方 37282 沉默无法阻止自身当回合与下一回合继续释放 12011；
  - 47255：自身基础速度 1 加 350 后先于速度 300 的敌方出手；敌方 15041 AOE
    命中自身与 2 个队友后三者均保留 1 血（各 `damage=999, hp_left=1`），
    30 回合后玩家总血量仍为 3；
  - 47238 + 47235：第 1 回合 4 层灼烧结算 16000，第 2 回合 8 层结算 32000，
    后续层数封顶 25 层，最高单次灼烧 100000；
  - 43026 驱散友方减益时移除普通沉默但保留不可驱散的 47238 灼烧。

#### 验证记录（M46c-8）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c8x
python3 tools/vertical_slice.py 12392 z46c8z
```

- 构建、`--self-test`（新增月亮/灼烧元数据与动态断言）、ctest 通过；
- `skill_coverage.py --self-check`：`1483/1483`、`UNKNOWN PENDING (0)`、
  `SELF-CHECK PASSED: 20 representatives, 20 families covered`，生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.16 M46c-9：决斗濒死、胜利增益与连斗（37137/47137、37140/37142/47139）

#### 新增状态与触发修正

- `BattleActor` 新增内部字段 `duel_guard_hits` 与 `duel_last_stand_used`。
- 开场复活调度显式排除 `37136/37137/47136/47137`：这些 `Revive` 家族技能是
  决斗专用强化（追加攻击 / 濒死保命），不再安装通用的一次复活或专属形态，
  避免在决斗外意外触发。普通复活/星核判定时原有复活路径不变。
- 普通复活（`ApplyDamage` 触发或日志复活处理）会把
  `duel_last_stand_used=false`、`duel_guard_hits=0`，满足“复活后刷新”。

#### 决斗强化

- **37137/47137 无尽怒火/怒火**：决斗中任意一方攻击使持有者即将死亡时，若本次
  尚未触发，则强制保留 1 点生命（`hp_loss` 截断为 `hp-1`，`duel_last_stand_used=true`）
  并获得 3 次伤害免疫（`duel_guard_hits=3`）。后续 3 次决斗攻击记 `damage=0`
  日志并消耗免疫次数，之后再次受击才会死亡；每场战斗每条命仅触发一次。
- **37140 勇气激增**：决斗胜利（对手死亡且自身存活）后获得/叠加永久增益：
  每层 `attack_percent=+100`（`buff_id=37140`，攻击力翻倍，可叠加）。
- **47139 身经百战**：决斗胜利后获得/叠加永久增益：
  每层 `damage_dealt_percent=+150`（`buff_id=47139`，伤害 ×2.5，可叠加）。
- **37142 打十个 / 47139 连斗**：决斗胜利后若自身存活且敌方仍有存活目标，
  立即再随机选择 1 个存活敌人发起下一场决斗；同一回合最多循环 8 次以防死循环
  （当前上限 6 人队伍自然收敛）。未胜利或自身死亡则停止连斗。
- 决斗结算函数 `run_duel` 返回是否胜利；胜利判定在 `process_deaths` 之后进行，
  因此复活/专属形态后仍存活的目标不算被击败。

#### 自测断言

- 生成表：37137/47137 为 `Revive`、`times=3`；37140 `multiplier_bp=20000` 且带
  `Stack` 条件；37142 为 `ComboChase`；47139 `multiplier_bp=25000` 且带 `Stack`
  条件。
- 动态：
  - 37137 与 47137：敌方在决斗中首次致死后保留 1 血（`hp_left=1, lethal=false`），
    后续恰好 3 次攻击日志 `damage=0`，第 4 次攻击才 `lethal=true` 击杀；
  - 37140：第 1 回合击杀一个敌人（最大伤害 ≤675），第 2 回合对另一个敌人决斗
    时最大伤害 ≥900，证明攻击翻倍且跨回合保留；
  - 47139：同一回合内连续击败两个敌人（两个目标槽位均出现在第 1 回合日志，
    且第二场最高伤害 ≥900），战斗在 1 回合内获胜；
  - 37142：同样在第 1 回合连续击败两个敌人，但无伤害增益（最高伤害 ≤675）。

#### 验证记录（M46c-9）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c9x
python3 tools/vertical_slice.py 12392 z46c9z
```

- 构建、`--self-test`（新增决斗强化元数据/动态断言）、ctest 通过；
- `skill_coverage.py --self-check`：`1483/1483`、`UNKNOWN PENDING (0)`、
  `SELF-CHECK PASSED: 20 representatives, 20 families covered`，生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.17 M46c-10：月之誓约（37259）

#### 月相状态与切换

- `BattleActor` 新增内部字段 `lunar_stance`（是否拥有 37259）、`lunar_phase`
  （0 = 满月，1 = 新月）与 `lunar_protect`（当前满月保护的队友）。
- 开场被动调度识别 37259 后设置 `lunar_stance=true`、`lunar_phase=0`。
- 回合开始时统一处理月相：
  - 清除双方所有角色的 `lunar_protect`；
  - `round 1` 保持初始满月；`round >= 2` 起每回合开始切换一次月相
    （满月 ↔ 新月）；
  - 若切换/处于满月：从同队其他存活角色中随机选 1 个设置 `lunar_protect=true`
    （除月神外；没有队友则无人受保护）；
  - 若为新月的月相：不设置保护，上一回合的保护已在上一步清除。
- **满月**：`lunar_stance && lunar_phase == 0` 的角色在自身回合跳过行动
  （`skipped=true`），不消耗查克拉、不触发技能/普攻/决斗。
- **新月**：`lunar_stance && lunar_phase == 1` 的角色攻击目标变为敌方全体：
  - `SelectTargets` 对敌对 primitive 直接返回全部存活敌人（技能/控制/减益等）；
  - 普攻分支改为对每个存活敌人依次执行 `basic_attack`（共享一次 action_critical
    判定与统一的后处理/日志区间）。
- **满月保护**：`StatsResolver::ApplyDamage` 对 `lunar_protect` 目标套用与
  `moon_guard` 相同的 1 血截断（`hp_loss` 最大到 `hp-1`，`hp=1` 时为 0，
  不触发死亡/复活）；切换新月时保护被清除，之后可正常死亡。

#### 自测断言

- 生成表：37259 为 `Control`、`Aoe`，带 `RoundStart` 时机与 `State`/`Round`
  条件。
- 动态：
  - 满月（第 1 回合）持有者不产生任何伤害日志；敌方 15041 AOE 命中被保护的
    队友时 `damage=999, hp_left=1, lethal=false`；
  - 新月（第 2 回合）持有者释放 12011 同时命中 `-1` 与 `-2`，各 `damage=1000`；
    保护已清除，该队友在第 2 回合 AOE 中 `lethal=true, hp_left=0`；
  - 无主动技能时，新月（第 2 回合）普攻分别命中 `-1` 与 `-2`（`action_id=21`），
    满月（第 1 回合）完全不攻击。

#### 验证记录（M46c-10）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c0x
python3 tools/vertical_slice.py 12392 z46c0z
```

- 构建、`--self-test`（新增月相元数据/动态断言）、ctest 通过；
- `skill_coverage.py --self-check`：`1483/1483`、`UNKNOWN PENDING (0)`、
  `SELF-CHECK PASSED: 20 representatives, 20 families covered`，生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.18 M46c-11：生命链接非直接命中路径

#### 传导路径补齐

`ApplyLinkCascade` 此前只接在主动技能/普攻直接伤害、闪避代伤与太阳召唤上，
本轮补齐其余伤害来源（保持同一 `source_uid` 编组、不递归）：

- **回合末 DoT**：`apply_round_end_statuses` 的 DoT tick（含 47238 太阳灼烧
  等）在写入主伤害日志后按 `applied.hp_loss` 触发传导。
- **回合前标记**：回合循环中 `mark_attack_percent_per_stack` 标记伤害在记入
  来源 `damage_dealt` 之后触发传导。
- **反射**：
  - 主动技能路径 `CastSkill` 的反射判定在反射日志后触发传导；
  - 普攻路径 `basic_attack` 的反射判定在反射日志后触发传导；
  - `ApplyOnDamagedPassives`（27235 受击反射型被动）在命中目标后触发传导。
- 传导仍走 `ApplyDamage`，记录 `action_id=51`、`skill_id=链接技能 id`、
  `actor=拥有者 camp`、`actor_slot=拥有者槽位`、`target_slot=受传导目标`，
  并补齐复活日志；不会递归触发其他链接。

#### 自测断言

- 生成表：复用既有链接技能元数据（27254/27256 等）。
- 动态（种子 3101~3103）：
  - 3101：27254+27256+37237+47238 开局必杀链接全体后，太阳灼烧在第 1 回合
    末造成 `4000` 伤害，同时另一名链接者收到 `skill_id=27254, damage=4000`
    的传导日志；
  - 3102：预置 38064 标记（来源攻击 1000、每层 260%）的敌方在回合前受到
    `damage=2600` 标记伤害，另一名链接者收到同值 `27254` 传导；
  - 3103：拥有 50% 反射 buff 的链接方分别承受敌方技能（12011）与普攻，
    反射到 `-1`/`-2` 的伤害分别等值传导到另一槽位（双向均验证）。

#### 验证记录（M46c-11）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c1x
python3 tools/vertical_slice.py 12392 z46c1z
```

- 构建、`--self-test`、ctest 通过；
- `skill_coverage.py`：`1483/1483`、`UNKNOWN PENDING (0)`、生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.19 M46c-12：克隆 I/II~VI（17337/27337 及升级）

#### 数据特征

- `17337` / `27337`（克隆 I）为 `Passive`、`Single`、`OnEnter`、`stat_mask`
  含 `AdvanceLevel`；`27337` 额外表示复制目标的闪光形态。
- `17333`~`17336`、`17338` 与 `27333`~`27336`、`27338`（克隆 II~VI）均为
  无时机触发的 `Passive` + `AdvanceLevel` 升级件，仅决定复制后的进阶等级：
  5（基础）/ 10（II）/ 15（III）/ 20（IV）/ 25（V）/ 30（VI）。

#### 运行时行为

- `BattleActor` 新增内部字段：
  - `clone_applied`（是否已触发复制）；
  - `clone_flash`（是否 `27337` 闪光形态复制）；
  - `clone_advance_level`（5~30）；
  - `clone_source_type_id`（复制来源的外观 type id）。
- `ResolveCloneAdvanceLevel(actor)` 从 `skill_slots[2..]`（或 `skill_ids[2..]`）
  读取克隆 I 与 II~VI 升级件，返回对应进阶等级（无克隆 I 返回 0）。
- `ResolveTeamBattle` 在战斗开始、被动调度之前对双方分别处理克隆：
  - 对每名有克隆 I 的角色，从敌方存活成员中随机选 1 个目标（使用战斗 RNG）；
  - 复制目标的 `type_id` / `name`（外观），以及槽位 0（普通）/ 槽位 1（必杀）
    的主动技能 id（同时同步 `skill_ids[0..1]`）；保留自身被动槽 2..12；
  - 记录 `clone_applied/clone_flash/clone_advance_level/clone_source_type_id`。
- **后续补齐**：§8.24（M46c-16）已补 `GerProto::is_divine` / `BattleActor::is_divine`
  标记，克隆目标会跳过超级精灵；无可用目标时保持自身主动技能。

#### 自测断言

- 生成表：`17337/27337` 为 `Passive` + `OnEnter` + `AdvanceLevel`；所有
  `17333`~`17336`/`17338` 与 `27333`~`27336`/`27338` 均含 `AdvanceLevel`。
- `ResolveCloneAdvanceLevel`：基础 5，加 II~VI 依次 10/15/20/25/30，闪光系
  `27337` 同样生效。
- 动态（种子 3201/3202）：
  - 3201：带 `17337+17338` 的英雄原主动为 12011/12011，复制唯一敌方（15041）
    后第 1 回合改用 `15041` 造成 `700` 伤害，不再出现 `12011`；
  - 3202：带 `27337` 的英雄原主动为 15041，复制唯一敌方（12011）后第 1 回合
    改用 `12011` 造成 `1000` 伤害。

#### 验证记录（M46c-12）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c2x
python3 tools/vertical_slice.py 12392 z46c2z
```

- 构建、`--self-test`、ctest 通过；
- `skill_coverage.py`：`1483/1483`、`UNKNOWN PENDING (0)`、生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.20 M46c-13：究极之月 / 究极之日（38014 / 38015）

#### 运行时状态与开场祝福

- `BattleActor` 新增内部字段：
  - `necrozma_stance`（拥有 38014）；
  - `necrozma_day`（拥有 38015）；
  - `necrozma_form`（0 = 月形态，1 = 日形态）；
  - `necrozma_blessed`（月神祝福，致死伤害强制保留 1 血）。
- 开场被动调度：
  - 读到 `38014`：`necrozma_stance=true`、`necrozma_form=0`、
    `necrozma_blessed=true`，并从同队其他存活成员中随机选至多 2 名设置
    `necrozma_blessed=true`（使用战斗 RNG）；
  - 读到 `38015`：`necrozma_day=true`。
- `StatsResolver::ApplyDamage` 将 `necrozma_blessed` 与 `moon_guard`/
  `lunar_protect` 同等处理：致死伤害截断为 `hp-1`（`hp=1` 时伤害 0）。
- 回合开始：
  - 第 1 回合保持月形态；
  - 持有 `38015` 的 `38014` 单位从第 2 回合起每回合翻转月/日形态；
  - 每次形态切换（第 2 回合起）为同队所有存活且受祝福（`necrozma_blessed`）
    的单位恢复 `owner.max_hp * 5%`（至少 1，受最大生命上限截断），并写入
    `skill_id=38014` 的治疗日志。

#### 日形态（38015）

- **普攻后召唤究极之日**：仅在本回合实际执行了普通攻击时触发
  （`basic_action_done`）；随机选 1 名存活敌人，造成 `攻击力 × 10`
  的伤害（`action_id=51, skill_id=38015`），计入来源 `damage_dealt`，
  并走链接传导与死亡结算。
- **神日标记**：新增 `AddSunMark(target, owner, stacks)`，在目标身上维护
  `buff_id=38015` 的永久减益，`stacks` 上限 20，`mark_attack_percent_per_stack=800`
  （8 倍攻击/层），`source_attack/source_slot/source_uid` 指向拥有者。
  - 日形态拥有者的主动技能/普攻命中时，目标获得 +1 层；
  - 日形态召唤命中时，目标获得 +1 层；
  - 日形态拥有者受到直接伤害时，攻击方获得 +2 层；
  - 标记在目标自身回合开始通过既有回合前标记路径结算
    `source_attack × 8 × stacks`（`skill_id=38015, action_id=51`）。

#### 月形态（38014）

- **消耗神日标记降抗**：`ConsumeMoonMark(target, owner)` 在月形态拥有者的
  主动技能/普攻命中后执行：移除目标全部 `38015` 神日标记，并按
  `8% × 层数` 永久增加目标 `damage_taken_percent`（使用 `buff_id=38014`
  的永久减益，多次命中叠加到同一减益上）。

#### 已知简化

- 38014/38015 的月日切换按每回合交替实现（描述只明示“月形态下个回合切到日
  形态”）；38013 究极星核见 M46c-15（§8.22），38016/38018 究极之光与
  38017 神之领域见 M46c-16（§8.24）。
- 神日标记对日形态拥有者受击的 +2 层目前只接主动技能与普通攻击直接命中，
  未接 DoT/反伤等间接伤害。

#### 自测断言

- 生成表：38014 为 `Aoe` + `OnEnter` + `State` 条件；38015
  `multiplier_bp=100000`，时机含 `NormalAttack|OnDamaged`，条件含
  `State|Stack`。
- 直接伤害断言：`necrozma_blessed` 单位受到 99999 致死伤害后 `hp=1`、
  `hp_loss=4999`、`lethal=false`。
- 动态（种子 3301/3302）：
  - 3301：38014+38015 第 1 回合月形态不触发日召唤；第 2 回合切换日形态，
    治疗日志 `skill=38014, heal=250`；普攻后召唤 `skill=38015, damage=10000`；
    敌方回合前神日标记结算 `skill=38015, damage=16000`（2 层 × 8 × 1000）；
  - 3302：38014 月形态第 1 回合 12011 命中带 3 层神日标记的敌人造成 1000，
    清除标记并附加 24% 永久降抗；第 2 回合 12011 伤害变为 1240，且全程不出
    现神日标记回合前伤害日志。

#### 验证记录（M46c-13）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c3x
python3 tools/vertical_slice.py 12392 z46c3z
```

- 构建、`--self-test`、ctest 通过；
- `skill_coverage.py`：`1483/1483`、`UNKNOWN PENDING (0)`、生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.21 M46c-14：炼炎空间（38073 / 38074 / 38075）

#### 38073 炼炎空间

- 攻击后决斗：回合循环在主动技能/普攻完成（`turn_action_done`）后，若
  拥有 `38073`，随机选 1 名存活敌人执行 15 次双方交替普攻（`skill_id=38073`）；
  决斗消耗整回合（`acted=true`），不触发额外技能/特殊效果。
- 决斗强化：
  - 每次攻击有 35% 概率额外追加 1 次普攻且必定暴击（`extra_chance_bp=3500`,
    `extra_crit=true`，与 47136 同级并存取最大值）；
  - 受到致命伤害时进入濒死：强制保留 1 血并免疫后续 3 次伤害（每场战斗
    1 次），与 37137/47137 共用 `duel_guard_hits` / `duel_last_stand_used`。

#### 38074 炼炎加持

- `FlameExecuteChanceBp(attack_count)` 返回秒杀概率：第 1~10 次攻击为 1%，
  每 10 次 +1%，最高 100%（`10000`）。
- 决斗中每次攻击（含追击）为拥有者累计 `BattleActor::flame_hits`；触发秒杀时
  概率重置为 0，本次伤害以 `target.hp + 1000000`、`ignore_mitigation=true`
  结算（仍受复活/1 血保护影响）。
- 决斗胜利：获得/叠加 `buff_id=38074`（`damage_dealt_percent=200`，等效
  伤害 ×3，可叠加），并立刻向敌方随机存活单位再次发起决斗（`run_duel_sequence`
  支持最多 8 连斗）。
- 决斗结束后若拥有者存活：恢复决斗前 HP 与怒气（`pre_duel_hp/pre_duel_anger`）。
- 决斗结束后若拥有者存活且本场追击次数 > 0：对敌方全体造成
  `攻击力 × 追击次数` 的 AOE 伤害（`action_id=51, skill_id=38074`），
  计入 `damage_dealt`、链接传导与死亡结算。

#### 38075 炼炎诅咒（已完成部分）

- 决斗结束后目标存活：附加 2 回合鬼影 `buff_id=38075`（
  `damage_taken_percent=100`，受击伤害 +100%），`source_uid/source_slot`
  指向德赛德；重复附加刷新到 2 回合。
- 德赛德死亡时：`process_deaths` 触发 `clear_ghost_marks_for(uid)`，同时
  清除 37173 与 38075 来源的鬼影。
- 后续项：目标战死变鬼影仆役与鬼泣炸弹 400% 自爆、击杀者 2 回合诅咒
  （只打队友）已在 M46c-15 完成；每次出手 5% 无视无敌已在 M46c-16 完成。

#### 自测断言

- 生成表：38073 `times=15, percent_bp=3500`，时机 `NormalAttack|AfterAttack|
  OnDamaged`，条件 `State|Round`；38074 `multiplier_bp=30000, times=10`；
  38075 `duration=2, ratio2_bp=40000, OnDeath`。
- 概率公式：`FlameExecuteChanceBp` 1/10→100、11→200、21→300、991→10000。
- 动态（种子 3401~3405）：
  - 3401：38073+38074 决斗基础 15 次 + 追击次数 = 英雄日志数；AOE 日志
    `skill=38074` 伤害 = `1000 × 追击次数`；
  - 3402：`flame_hits=990` 下首次决斗攻击概率 100%，秒杀 10 亿血目标
    （`damage >= 999999000, lethal=true`）；
  - 3403：决斗中敌方命中英雄后胜利，`result.player_hp_left` 恢复为决斗前 3000；
  - 3404：38075 决斗后存活目标第 1 回合承伤 1、第 2 回合 2（+100% 生效）；
  - 3405：38074 胜利后立即连斗并击杀两个敌方槽位。

#### 验证记录（M46c-14）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c4x
python3 tools/vertical_slice.py 12392 z46c4z
```

- 构建、`--self-test`、ctest 通过；
- `skill_coverage.py`：`1483/1483`、`UNKNOWN PENDING (0)`、生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.22 M46c-15：究极星核与炼炎诅咒补全（38013 / 38075）

#### 38013 究极星核

- 开场被动调度识别 `38013`（`Heal` + `OnDeath` + `State`，`percent_bp=7000`）
  并安装专属复活 `special_revive_kind=4`。
- 首次死亡（`try_special_revive`）：
  - 恢复满血满怒并记录 `special_state_round=round`；
  - 附加 `buff_id=38013` 的永久减伤 `damage_taken_percent=-70`（后续受击
    只承受 30% 伤害）；
  - 写入 `skill_id=38013, revived=true, heal=max_hp` 复活日志。
- 同一回合内再次被击杀：移除 38013 减伤并永久禁用该复活。
- `advance_special_forms`：若存活过本回合（`round > special_state_round`），
  进入下一回合前清除 38013 减伤与所有 `is_debuff`，恢复满血满怒并写
  `skill_id=38013` 治疗日志（重新进化）。

#### 38075 鬼影仆役 / 鬼泣炸弹 / 诅咒

- `BattleActor` 新增 `ghost_servants` 计数；决斗中目标死亡且攻击方拥有
  `38075` 时，`ghost_servants += 1`（上限 255）。
- 德赛德死亡（`process_deaths`）：
  - **鬼泣炸弹**：若 `ghost_servants > 0`，对敌方全体存活单位造成
    `攻击力 × 4 × 仆役数量` 的 AOE 伤害（`action_id=51, skill_id=38075`，
    计入 `damage_dealt`，走 `ApplyDamage` 与复活日志），随后清零计数；
  - **诅咒**：从战斗日志反向查找最后击杀德赛德的来源槽位，给对应存活单位
    附加 `buff_id=38075, is_curse=true` 的 2 回合诅咒（`turns_left=2`）；
    `clear_ghost_marks_for` 会跳过诅咒 buff，不会被鬼影清理误删。
- 诅咒生效（回合循环）：拥有 `is_curse` 的角色若己方仍有其他存活队友，跳过
  主动技能并随机向 1 名己方队友执行普通攻击（`basic_attack`），回合结束由
  定时 buff 递减自然到期；无队友时诅咒不生效，正常行动。
- 已知简化：诅咒只实现普通攻击指向队友（未接管主动技能的目标重定向）；
  “5% 无视无敌”已由 M46c-16（§8.24）实现。

#### 自测断言

- 生成表：38013 `percent_bp=7000`、`OnDeath`、`State`。
- 动态（种子 3501~3503）：
  - 3501：38013 首次死亡满血复活（`heal=5000, hp_left=5000`）；第 2 回合
    敌方 12000 攻击被 70% 减伤后伤害 `< 5000` 且存活；回合末重新进化
    恢复满血并产生 `skill=38013` 治疗日志；
  - 3502：38073+38075 角色决斗击杀 1 名敌人后由回合末 DoT 死亡，触发
    `skill=38075, damage=4000`（1000 × 4 × 1）鬼泣炸弹；
  - 3503：38075 角色被击杀后，击杀者在第 2 回合只攻击己方槽位 `-2`，
    不再攻击玩家槽位 `2`。

#### 验证记录（M46c-15）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_check.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46c5x
python3 tools/vertical_slice.py 12392 z46c5z
```

- 构建、`--self-test`、ctest 通过；
- `skill_coverage.py`：`1483/1483`、`UNKNOWN PENDING (0)`、生成头文件一致；
- `persistence_check.py`：`ALL CHECKS PASSED`（269 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。

### 8.23 M46b-4：真机 6v6 Frida 回归与默认开启

#### 回归配置与证据

- 独立临时服务：`build/pkq-server --port 12393 --http-ports 11110,18080
  --advertise-ip 127.0.0.1 --db /tmp/pkq_m46b4_dev.db`（不触碰常驻 12381/12380 与
  `data/pkq.db`）；`tools/m46b4_prepare.py` 建库并 seed 6 只己方精灵
  （`[5130,5120,5020,5100,2010,2020]`，布阵槽位 1..6）。
- 环回代理 `tools/m46b4_proxy.py --listen 12394 --upstream 12393` 仅把
  `sc_battle_challenge`（`0x27DF`）中的 `sc_fight_request` 替换为
  `tools/m46b4_fixture.py` 生成的 12 单位帧（6 己方 slots 1..6 + 6 敌方 slots -1..-6，
  wire `0xFF..0xFA`），保留服务端 reward/score/telemetry 后缀；mode 文件热切换
  `win1` / `win0` / `off`。证据（不提交）：`server/artifacts/M46/` 下的
  `sc_battle_challenge_win{1_1,1_2,1_4,0_3}_{orig,fixture,summary}`、
  `m46b4_server.log`、`m46b4_proxy.log`。
- Frida 探针 `tools/frida_m46b4_battle.py` 挂载 6 个指定函数：
  `TK_NetStructFight::structDatas`、`TK_SceneGame::loadArmy`、
  `TK_SceneGame::LoadOneFight`、`TK_SceneGame::onMainOver`、
  `TK_ActionManager::goPlay`、`PM_FightBuffManager::modifyFighterBuff`，并辅助挂
  `changeBoold` / `whenDead` / `startAction` / `AttackactionOver` /
  `displayFightBuff`。完整事件日志：
  `artifacts/M46/frida_m46b4_win1.log` 与 `frida_m46b4_win0.log`，各 187 事件
  （`AttackactionOver 35`、`LoadOneFight 49`、`startAction 25`、`goPlay 50`、
  `changeBoold 12`、`modifyFighterBuff 6`、`displayFightBuff 3`、`whenDead 2`、
  `structDatas/loadArmy/onMainOver` 各 1）。
- 真机视觉证据（不提交）：`artifacts/M46/shots/33_battle_start_final.png`
  （第 1 回合 12 个精灵节点全部落位，含名字标签与血条）、
  `shots/seq_win1/f01..f14.png`（其中 `f02.png` 第 2 回合：被击杀敌方单位离场并显示
  精灵球死亡特效，`跳过` 可用）、`34_battle_after_final.png`、`35_win1_result_final.png`、
  `40_win0_result_final.png`；录屏 `m46_win1.mp4`、`m46_win1b.mp4`、`m46_win0.mp4`。
  截图/录屏中存在原生 SDK 红包浮层遮挡画面中部（`frida_hide_sdk_popup.py` 只隐藏启动
  弹窗），但战斗队列、回合数、结算页可读。

#### 校验结果

- **帧与加载**：`structDatas` 读到 `fighterCount=12, actionCount=27, win=1/0`；
  12 个 fighter 的 uid、typeID（2010..2060 / 3010..3060）、slot（1..6 / -1..-6）、
  hp/maxHp/attack/speed、pos1/pos2（1..12）、camp（0/1）、field/extra 全部与 fixture 一致。
  `loadArmy` 读到 `playerCount=6, enemyCount=6`，玩家节点落在 layerBase+1888 的
  arrayIndex 0..5、敌方节点落在 layerBase+2032 的 arrayIndex 0..5，节点地址/战斗对象
  地址已落日志。
- **动作流与播放顺序**：客户端按以下逻辑顺序播放（不再倒序）：
  回合标记 `actionID=10` → 我方 6 次 `21`（target 1..6）→ 敌方 6 次 `51`
  （target -1..-6，`+0x20` HP delta 分别为 `-180,-260,-340,-420,-500,-1500`；
  前 5 个 `flags=0x20` 为普通受击，slot -6 为 `flags=0x30` 死亡分支）→
  回合标记 `10` → 敌方 5 次 `21`（target -1..-5）→ 我方 5 次 `51`
  （target 1..5，delta `-20,-30,-40,-50,-60`，`flags=0x20`）→
  治疗 `actionID=2, target=2, +0x20=+250` → `actionID=1157`（`isContinue=1`）
  目标 2 的 buff 动作两次，`+0x20` 依次为 `1`、`3` → `onMainOver`。
  每个目标 receive 一条独立 hurt，未命中的单位（如 slot 6）无 hurt；至少一条正数
  `+0x20`（治疗 +250）。
- **HP / 分支 / Buff**：`changeBoold` 前后 HP 均按目标独立变化：敌方 2001..2005
  （slot -1..-5）扣血 180..500、2006（slot -6）1500→0；我方 1001..1005 扣血 -20..-60，
  1002（slot 2）治疗 `970 -> 1220 (+250)`。`whenDead` 仅见 uid 2006 slot -6
  （`hp 1500 -> 0`，触发死亡动作），普通受击走 `0x20` 分支不含死亡。
  `modifyFighterBuff` / `displayFightBuff` 仅作用于 uid 1002 slot 2：
  `buffId=1` layer 1 → 3（`valueArg` 1/3），`onMainOver` 后清理为 0 层并刷新显示。
- **视觉结算**：`win=1` 结算页显示「胜利」、星级动画、我方伤害排名
  `瓦斯弹 1.50千(46.9%) / 波波 500(15.6%) / 蚊香蝌蚪 420(13.1%) /
  喇叭芽 340(10.6%) / 皮宝宝 260(8.1%) / 草伊布 180(5.6%)`，与 12 个 fighter 的
  `extra`（1500/500/420/340/260/180）及血条长度一致；奖励格显示训练师经验 12、金币 12
  （其余 3 格空）。`win=0` 结算页显示「失败」与同一伤害排名；`0x30` 死亡后该单位从
  战斗场景消失并触发死亡特效。

#### 发现并修复的 Bug：structDatas 动作链表倒序

- 反编译确认 `TK_NetStructFight::structDatas` 每解码一条 wire `p_action` 就把它
  **prepend** 到播放链表（`p_actionComplete` 链接在 `+0x38`），因此客户端实际从
  最后一条 wire action 向前播放。原 `WriteTeamReplay` 按逻辑顺序写出，导致真机先播
  第 2 回合/治疗/buff 再播第 1 回合（旧探针日志
  `artifacts/M46/frida_m46b4_win1_partial_oldprobe.log` 已留存证据）。
- 修复在 `src/battle_replay.cpp`：`WriteTeamReplay` 在调用
  `FightFrameEncoder::WriteFightRequest` 前把 `frame.actions` 反转为 wire order；
  `include/pkq/battle_replay.hpp` 注释说明协议约束；`src/main.cpp` self-test 新增断言
  校验 `WriteTeamReplay` 输出字节等于显式反向动作列表编码（
  `"written team replay reverses wire actions for client playback"`）。
- 测试侧：`tools/m46b4_fixture.py` 同样按客户端 prepend 语义以 `reversed(actions)`
  写 fixture；`tools/frida_m46b4_battle.py` 按播放链正向枚举动作（并修正 64 位 delta
  读取），覆盖了 win1/win0 两轮。

#### 默认开启与验证

- `src/world.cpp` 的 `TeamBattleEnabled()` 改为默认开启：未设置
  `PKQ_TEAM_BATTLE` 或设为非 `0` 值均启用，`PKQ_TEAM_BATTLE=0` 显式回退旧 1v1 writer；
  `UseTeamBattle` 仍要求 `player.count + enemy.count > 2`，因此单精灵/单敌人 1v1
  字节布局与既有切片断言不变。
- `tools/persistence_check.py` 77c 改为不传环境变量验证 9 个入口默认走 6 人布阵，
  77d 校验 `PKQ_TEAM_BATTLE=0` 回到 2-fighter writer（wire enemy slot 仍为旧 `0xFF`）。

#### 验证记录（M46b-4）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 m46v3x
python3 tools/vertical_slice.py 12392 z46w4z
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_m46b4_pc2.db --binary build/pkq-server
```

- 构建、`--self-test`（含动作反转断言）、ctest 通过；
- `skill_coverage.py`：`1483/1483`、`UNKNOWN PENDING (0)`、self-check 通过；
- `vertical_slice.py`：两个账号均 `ALL CHECKS PASSED`（419 PASS ×2）；
- `persistence_check.py`：`ALL CHECKS PASSED`（270 PASS；77c 默认开启 6 人布阵入口、
  77d `PKQ_TEAM_BATTLE=0` 回退 2-fighter writer 均覆盖）。
- 已知测试环境约束（非服务端缺陷）：真机客户端 `PM_AbsolvedEntranceWnd::init`
  取 `cs_gather_get_list` kind 1 首只精灵时，非 starter id 会走 fallback 文本
  `22000060=spine_hangup/ger_jng_2/ger_jng_2.json`，而 APK 未提供该 spine 会崩溃；
  因此 `m46b4_prepare.py` 把前 4 槽 seed 为 starter id（5130/5120/5020/5100），
  其余 2 槽为 2010/2020。fixture 自身仍覆盖 2010..2060 与 3010..3060 全 12 种 type。

### 8.24 M46c-16：究极之光、神之领域与炼炎 5% 无视无敌（38016 / 38017 / 38018 / 38074）

#### 神宠标记与克隆排除

- `xml/supergeneral` 按 `<sgeneral>` 块解析（校验开标签、以 `</sgeneral>`
  截断，避免通用行解析器跨块）；每条记录置 `GerProto::is_divine=true`，
  并按块内 `<skill skillid="..."/>` 顺序填充技能槽（兼容 `skillID`，最多
  17 槽）。`MakeActor` 把标记复制到 `BattleActor::is_divine`。
- 超级/神宠只存在于 `super_gers_`，普通 `xml/general` 行不置该标记；
  `FindAnyGer` 仍同时查询两张表。
- 克隆 I/II~VI（17337/27337）随机复制敌方目标时跳过 `is_divine` 单位；
  无可用目标则不复制，保留自身主动技能。

#### 38016 / 38018 究极之光

- 生成表已有 `ratio_bp=30000` 与 `State` 条件（月形态 38016、日形态 38018
  分别释放 300% 单体神圣攻击），`primary_family` 已是 `kDamageSingle`，但
  文本分类器把“日月状态/神圣”误匹配进 `family_mask` 的
  `kStatBuff`/`kBuffDebuff` 位。不改生成头文件，在 `execute_skill_action`
  中把 38011/38016/38018 的 `family_mask` 覆写为
  `kSkillFamilyMask_DamageSingle`，避免误触发增益分支并保持 300% 倍率。
- 可用性：`38016/38018` 需要 `necrozma_stance || necrozma_day`（装备
  38014/38015）；无日月形态时蓄力释放与普通/必杀选择均退回普通攻击。
- 月形态 38016、日形态 38018 均造成 300% 单体伤害；不泄漏任何自身
  攻击/增伤 buff。

#### 38017 神之领域

- 开场被动调度识别 38017 后置 `BattleActor::divine_domain=true`。
- 统一判定：`DivineDomainBlocksSkillEffect(target, source)` 返回
  `target.divine_domain && !source.is_divine`（神宠来源不受限）。
- 已接入免疫的非神宠技能效果路径：
  - 神日标记 `AddSunMark` / 月形态消耗 `ConsumeMoonMark`；
  - `CastSkill` 的敌方减伤光环（`kShield` 敌方目标）、敌方目标
    `kStatBuff`/`kStatDebuff`/`kBuffDebuff`、`kControl`（眩晕/沉默）、
    敌方 `kDispel`、敌方能量抽取 `kEnergy`；
  - 37173 鬼影标记、38064 凤炎标记、38075 决斗后鬼影与击杀者诅咒。
- 已知简化：仅按“技能效果”屏蔽上述路径，直接伤害、DoT、链接伤害仍正常
  结算；不改变复活/1 血保护等非技能效果。

#### 38074 每次出手 5% 无视无敌

- 回合循环在拥有 38074 且敌方存在存活神宠时，按行动 roll 一次 0..9999
  `< 500`，写入 `BattleActor::action_ignore_invulnerability`；回合结束由
  RAII 守卫复位。敌方无存活神宠时不 roll，避免消耗 RNG 改变既有 seeded
  基线。
- 该标记在本次行动的伤害结算中作为 `ignore_mitigation=true` 传给
  `ApplyDamage`，且仅当目标 `is_divine` 时生效：主动技能/普攻、决斗每次
  攻击与追击、决斗后追击次数 AOE、日形态召唤、太阳追击/月形态消耗路径。
- 对非神宠的常见无敌（`damage_taken_percent=-100`）不生效；护盾/1 血保护
  等仍按既有规则结算。47138 的“神宠不生效”变体不在本块。

#### 自测断言

- 生成表：38016/38018 为 `DamageSingle` + 30000bp + `State` 条件；
  38017 为带 `Passive` 标签的被动。
- `MakeActor` 传递 `is_divine`；27337 克隆在仅有神宠敌人时不复制技能。
- 38016 无日月形态时不可用并退回普攻；装备 38014 的月形态第 1 回合
  38016 伤害 3000（1000 攻击 ×300%）。
- 装备 38014+38015 时 38018 第 1/2 回合（月/日）伤害均为 3000，前两回合
  无额外增伤泄漏（后续回合因月形态永久降抗合法放大）。
- 38017：非神宠来源的控制与属性减益不生效，神宠来源生效；非神宠神日标记
  被挡、神宠标记放行；20 个 seed 中安装被动后英雄始终保有完整 30 次行动，
  未安装时存在被控损失。
- 38074：60 个 seed 中对带 -100% 承伤无敌的神宠既有突破也有未突破，
  40 个 seed 中非神宠无敌从未被突破。

#### 验证记录（M46c-16）

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 12395 --db /tmp/pkq_m46c16_pc3.db --binary build/pkq-server
# 独立端口 12392 + fresh DB；两个账号之间重启同一 DB 临时服务：
python3 tools/vertical_slice.py 12392 q46c1a
python3 tools/vertical_slice.py 12392 w46c2b
```

- 构建、`--self-test`（含上述 M46c-16 断言）、ctest 通过；
- `skill_coverage.py`：`1483/1483`、`UNKNOWN PENDING (0)`、`SELF-CHECK PASSED`；
- `persistence_check.py`：`ALL CHECKS PASSED`（270 PASS，schema 仍 v53）；
- `vertical_slice.py`：`ALL CHECKS PASSED`（419 PASS ×2），临时服务/DB 已清理，
  未触碰 12381/12380。测试账号前 6 个字符需互异（膜拜公会名为
  `膜拜` + `account[:6]`，否则第二账号 guild 重名返回 3）。

### 8.25 M46d：awakeSkill / roletalent / medal_skill 元数据整合

#### 只读审计结论

- `xml/skill/awakeSkill`：191 条 `<skill>`，字段 `skillID/skillName/skillRank/`
  `skillIcon/skillDescription/value1/value2`；id 按 7 档成组（1101..5827）。
  描述含 `{prop ...}` 颜色标签与 `%0.2f` 占位符，需用 `value1/value2` 代入，
  且“血量”统一按“生命”口径分类。归一化后分类为
  `stat_buff 49 / heal 36 / passive 28 / trigger 25 / aura 21 / shield 18 / control 14`，
  `unknown 0`。与主技能表有 6 个数值重叠（1101..1106），但语义不同
  （主表 1101=魔龙之力，awake 1101=斗志-I），不能按 id 覆盖主表。
- `xml/skill/roletalent`：39 个 `<talent>`、4,920 个 `<point>`、50 个 `<lock>`；
  `<talent>` 字段 `talentid/posx/posy/icon/icon1/rankcost/name/name1`，
  `<points max>` 给出每棵树点数，`<locks tatoltalent>` + `<lock needid needpoint>`
  给出前置条件，`<point>` 含 `pointid/des/level1/rank/num1/updateneed/time`。
  point id 为 11001..122030，超出 u16 且属于角色天赋状态而非精灵技能槽；
  与主表有 163 个数值相同 id，同样不能直接合并。分类为
  `aura 2160 / stat_buff 1035 / energy 845 / shield 300 / passive 300 / reflect 90 /
  lifesteal 90 / heal 55 / control 45`，`unknown 0`。
- `xml/medal/medal_skill`：TSV 30 条数据行（id 1..30），`skill_id` 43001..43030
  全部已存在于主技能表，名称/描述一致（去掉解码尾部替换字符后比对）；
  但 30 行 `damage_type=1` 与主表对应行 `damageType=8` 全部冲突，因此主表字段
  保持权威、medal 行保留原始值供审计。奖章还涉及佩戴槽与组合阵法，本轮只做
  技能元数据映射，不实现奖章系统/协议。
- `zskill_des` 的 24 个主表缺失 id 不在本轮范围，继续单独排期。

#### 合并方案与落地

- `tools/skill_coverage.py` 增加辅助表解析与 self-check，保持主表 1,483 条
  口径不变，仅追加三个独立生成表：
  `kGeneratedAwakeSkillEffects[191]`、`kGeneratedTalentPointEffects[4920]`、
  `kGeneratedMedalSkills[30]`。主表 `kGeneratedSkillEffectCount` 与原有
  `GeneratedOnlyCount/CatalogOnlyCount` 语义不变；`--cpp` 仍由工具生成，不手改。
- `Catalog` 新增 typed 解析与只读入口：
  `FindAwakeSkill` / `awake_skills`、`FindTalent` / `FindTalentPoint` / `talents` /
  `talent_points`、`FindMedalSkill` / `FindMedalSkillRow` / `medal_skills`；
  加载日志新增一行辅助表计数。
- `SkillCatalog` 用独立命名空间承载三类来源：
  - main 表仍由 `Find(id)` 查询；medal 表把 43001..43030 标为 `kMedal` 来源位，
    `FindMedalSkill(skill_id)` 返回主表 `SkillDef`，`FindMedalSkillByRow(row_id)` 映射行 id；
  - awake 使用 `FindAwake(id)` / `awake_skills()`，不写入主表 `by_id_`，保证
    1101..1106 不互相覆盖；
  - talent point 使用 `FindTalentPoint(point_id)` / `talent_points()`，支持 u32 id。
- `SkillDef` 增加 `source` 与 `source_mask`（`SkillSource::kMain/kAwake/kTalentPoint/kMedal`）
  及 `HasSource`。`BattleActor` 增加默认空的 `awake_skill_ids` / `medal_skill_ids`
  槽位；`CollectPassiveSkillIds` 合并精灵原被动槽与 medal id（主表命名空间），
  `CollectAwakeSkillIds` 单独返回 awake id，避免数值碰撞误查主表。
- 不改 SQLite schema（仍 v53），不改协议与手持状态；现有 seeded 1v1/6v6 战斗
  因新槽位默认为空而保持字节/数值行为不变。觉醒/天赋/奖章的持久化与 UI/协议
  接入后续单独排期。

#### 自测与验证

- self-test 新增断言：辅助记录数（191/4920/30）、main 1101 与 awake 1101 隔离、
  awake 1201 血量→生命/3101 30% 光环/5101 冰冻、talent 51001 1% 攻击光环/
  81001 -10 能量、u32 point id、medal 行映射与来源位、被动收集不把 awake id
  混入主表命名空间。
- `skill_coverage.py --self-check` 新增辅助来源断言：overlap 1101..1106、
  三条代表 awake/talent、30 条 medal 全在主表及 damage_type 冲突计数。

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 23487 --db /tmp/pkq_m46d_persist.db
# 独立端口 + 独立 fresh DB，各跑一个账号：
python3 tools/vertical_slice.py 23492 m46da1
python3 tools/vertical_slice.py 23493 m46db2
```

- 构建、`--self-test`、ctest 通过；`skill_coverage.py` 主表
  `1483/1483`、`UNKNOWN PENDING (0)`、`SELF-CHECK PASSED`（aux awake=191 /
  talents=39 / points=4920 / medal=30）；`persistence_check.py` 与
  `vertical_slice.py` 均 `ALL CHECKS PASSED`。临时服务/DB 已清理，未触碰
  12381/12380。

### 8.26 M46e：medal_combination 灵能阵与奖章技能战斗接入

#### 只读审计与接入口径

- `xml/medal/medal_combination`：TSV 头
  `id, combination_type, combination_name, combination_compose_medal, combination_des`，
  7 条数据行，`combination_type` 1=三奖章、2=四奖章：
  1. 破敌先机（43001/43002/43005）：全体破甲 +500
  2. 会心一击（43003/43004/43006）：全体攻击力 +1000
  3. 龟从甲意（43007/43008/43011）：全体护甲 +1000
  4. 坚韧之躯（43007/43011/43010）：全体受到伤害 -10%
  5. 蓄意轰拳（43009/43010/43013/43014）：全体造成伤害 +5%
  6. 光辉之盾（43012/43015/43016/43018）：开场全体附加自身生命 20% 护盾
  7. 古金之力（43012/43016/43019/43020）：开场全体连击 buff，每回合发动 2 次
     攻击，持续 3 回合
  组合 id 1..7 与主技能 id 冲突，必须放入独立生成表/命名空间；生成器按描述补齐
  “提高/增加 N 点”的 `flat_value`，并将“受到伤害减少/造成伤害增加”归正为
  `shield(减伤)`/`stat_buff(伤害值)`，7 条全部可分类且无 unknown。
- `medal_skill` 30 条（43001..43030）继续映射主表；M46e 在
  `SkillCatalog` 新增 `FindMedalCombination`/`medal_combinations()`，生成表为
  `GeneratedMedalCombinationEffect[7]`，来源位 `SkillSource::kMedalCombination`。
- 战斗侧新增 `BattleActor::medal_combination_ids` 与公开入口
  `ApplyMedalCombinations(const SkillCatalog&, BattleTeam&)`，在
  `ResolveTeamBattle` 开场被动调度后按存活成员 dedupe 组合 id 并施加永久/限时
  buff（`MedalCombinationBuffId` 隔离主技能 buff id）。`BattleStats` 新增
  `armor`/`armor_break`；`BattleBuff` 新增 `armor_flat`/`armor_break_flat`、
  `shield_hp`/`shield_hp_max`（先于百分比护盾吸收并在耗尽后移除）、
  `attacks_per_turn`（回合内额外普攻）。`StatsResolver` 增加 43022 复活
  `revive_anger_percent`（默认 100，43022=50）。

#### 奖章技能补齐（仅在 `medal_skill_ids` 显式携带时生效）

- 已由既有调度覆盖：43001/05/09/13/17 连击追击、43002/06 必杀后抽能、
  43004/08 低血倍率、43024 必杀后眩晕、43025/26 必杀前驱散、43027 必杀后
  DoT、43029 闪避蓄能双倍。
- 新增：
  - 43003/07/11：必杀后目标受到伤害 +5%/+10%/+15%，持续 2 回合；
  - 43010/14/18/28：必杀后随机存活队友获得 15%/30%/50% 减伤或 30% 血量盾；
  - 43012/16/20：必杀后按 3%/5%/8% 概率斩杀必杀目标（禁复活）；
  - 43015/19：必杀后随机目标 3/5 连击（不涨怒）；
  - 43021：己方存活成员受击时 25% 概率打断来袭普攻/技能；
  - 43022：复活回复 50% 生命与 50% 怒气；
  - 43023：击杀目标禁复活；击杀后自身本场伤害 -50%（一次）；
  - 43030：死亡后为存活队友施加每回合 10% 最大生命 HOT，持续 3 回合。
- 新分支均要求 `medal_skill_ids` 显式携带对应 id，默认空槽的既有 seeded
  1v1/6v6 行为不变；不接 `cs_medal_*` 协议与奖章背包/佩戴持久化。

#### 自测与验证

- self-test 新增：7 条组合元数据字段/namespace；`ApplyMedalCombinations` 全队
  属性（攻击 2000/护甲 1000/破甲 500/减伤 -10/增伤 +5/护盾 2000/连击 2 次 ×3 回合）；
  20% 血量盾吸收；组合 4/5 伤害对比；组合 7 第 1 回合 2 次普攻且第 4 回合恢复 1 次；
  43003 破防 5%、43010 减伤 15%、43015/19 连击次数、43020 斩杀、
  43022 复活 50% 怒气、43023 禁复活+伤害减半、43021 团队打断。
- `skill_coverage.py --self-check` 增加组合表 7 条与 typo-free 分类断言，
  输出 `medal=30 combinations=7`；生成头与仓库文件 `cmp` 一致。

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 23587 --db /tmp/pkq_m46e_persist.db
# 独立端口 + fresh DB，各跑一个账号：
python3 tools/vertical_slice.py 23592 tester
python3 tools/vertical_slice.py 23593 tester2
```

- 构建、`--self-test`、ctest 通过；`skill_coverage.py` 主表 `1483/1483`、
  `UNKNOWN PENDING (0)`、aux `awake=191 talents=39/points=4920 medal=30
  combinations=7`；`persistence_check.py` 与 `vertical_slice.py` 均
  `ALL CHECKS PASSED`。临时服务/DB 已清理，未触碰 12381/12380。

### 8.27 M46f：awakeSkill 运行时第一阶段（无 schema / 无协议）

#### 只读盘点

- `awakeSkill` 191 条可归为 19 种字段形状（7 条一档或 18 条三档变体），无 unknown：
  - `stat_buff` 49：斗志/圣光/战魂/咒刃/利刃/双抗 flat 属性 42 条（1101..2307），
    撕裂必杀暴击流血 7 条（5701..5707）。
  - `aura` 21：主宰之环攻击%、统治效应生命%、均衡之力攻/生%（3101..3307）。
  - `passive` 28：碾压 flat 暴击 7 条（2401..2407）、压制普攻系数 7 条
    （4101..4107）、狂怒必杀系数 7 条（4201..4207）、力量冲击双系数 7 条
    （4301..4307）。
  - `control` 14：冰封/触电必杀概率眩晕 1 回合（5101..5307）。
  - `heal` 36：自然之触自身回复 18 条（5411..5437）、超感原力上阵回复 18 条
    （5611..5637）。
  - `trigger` 25：炎爆必杀追加伤害 18 条（5211..5237）、追击必杀后额外普攻 7 条
    （5501..5507）。
  - `shield` 18：石化必杀后自身减伤 2 回合（5801..5827）。
- 分类修正：
  - `4101/4102..4107` 补 `normal_attack` timing；`4301..4307` 同时补
    `normal_attack` + 保留 `ultimate`；`5501..5507` 仅保留 `ultimate` 触发
    （“额外触发1次普攻”是效果不是触发时机）。
  - `1301..1307` 同时带 `value1`（攻击）与 `value2`（生命），`SkillDef` 新增
    `value1/value2` 保留原始两列；`2301..2307` 双抗共用 flat 值。
- 口径说明：暴击 flat 按 `10000 = 100%` 的点数写入 `BattleStats::crit` 并直接
  叠加到 `crit_chance_for_action`（2401 +40 点 → +0.4%）；`5701` 流血按本次必杀
  对目标伤害的 `percent_bp/10000` 作为每回合固定伤害（复用
  `dot_attack_percent_per_stack` 与 `source_attack`），持续 2 回合；
  `5611..5637` 因 `TargetAlly` 标签按全体存活队友回复。

#### 实现

- `battle.hpp`：`AwakeSkillBuffId(id) = 0x41000000 | id`（低 16 位保留 skill id，
  日志可读且不与主表 buff 冲突）；`BattleBuff` 增加
  `magic_resist_flat`/`magic_pen_flat`/`crit_flat`；`BattleStats` 增加
  `magic_resist`/`magic_pen`/`crit`；新增公开入口
  `ApplyAwakeStartup(const SkillCatalog&, BattleTeam&)`。
- `ApplyAwakeStartup`：按 `awake_skill_ids` 查询 `FindAwake`，应用 flat 属性
  （攻击/生命/法穿/破甲/护甲/法抗/暴击；生命直接加到 `max_hp/hp`，兼容
  1301 的双值）与团队攻击%/生命%光环（3101/3201/3301），每次战斗开场调用一次。
- `build_cast_modifiers`：读取 awake `DamageCoefficient` 被动（4101/4201/4301），
  按普攻/必杀 timing 叠加 `+ratio_bp` 到 `damage_bp`。
- `crit_chance_for_action`：叠加 `StatsResolver().Resolve(actor).crit`。
- `run_awake_post_action`（`execute_skill_action` 必杀后调用，仅 `awake_skill_ids`
  显式存在时生效）：
  - 5101/5307 概率眩晕必杀目标 1 回合（尊重免控/神之领域）；
  - 5211..5237 概率追加爆炸伤害（本次必杀目标伤害 × 50%/75%/100%）；
  - 5411..5437 自愈 / 5611..5637 全队回血（`percent2_bp/10000`，受治疗修正）；
  - 5501..5507 概率追加 1 次普攻；
  - 5701..5707 必杀暴击时给目标挂 2 回合流血（每回合 `percent_bp/10000` 必杀伤害）；
  - 5801..5827 概率获得 2 回合自身减伤（10%/20%/30%）。
- 默认空 `awake_skill_ids` 的所有分支不触发、不消费 RNG；不改 schema（仍 v53）、
  不改协议、不改手持状态。

#### 自测与验证

- self-test 新增：4101/4201/4301/5501 timing、1301 双值；`ApplyAwakeStartup`
  flat 属性（攻击 8500/生命 175000/护甲 20/破甲 40/法穿 40/法抗 20/暴击 40）与
  3101/3301 团队光环；4101/4201/4301 伤害（1090/1853/1045/1776）；5307 控制、
  5217 爆炸 850、5507 追加普攻、5417 自愈 1000、5701 暴击流血 170。
- `skill_coverage.py --self-check` 增加 awake timing 代表断言，aux 输出保持
  `awake=191 talents=39/points=4920 medal=30 combinations=7`，生成头 `cmp` 一致。

```text
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build --output-on-failure
python3 tools/skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp
python3 tools/persistence_check.py --port 23687 --db /tmp/pkq_m46f_persist.db
# 独立端口 + fresh DB，各跑一个账号：
python3 tools/vertical_slice.py 23692 m46fa
python3 tools/vertical_slice.py 23693 m46fb
```

- 构建、`--self-test`、ctest 通过；`skill_coverage.py` 主表 `1483/1483`、
  `UNKNOWN PENDING (0)`、aux 计数不变；`persistence_check.py` 与
  `vertical_slice.py` 均 `ALL CHECKS PASSED`。临时服务/DB 已清理，未触碰
  12381/12380。

### 8.28 M46f 第二阶段：awakeunlock / cs_awake_* / schema v54

- `xml/description/awakeunlock` 三行 `awakeger`：class 0 常规 `MaxAwakeSkill=3`
  `UnlockGerRank=[0,10,20,0,0]`；class 1 mega（`xml/item/megaGer iscanmega=1`）
  `=5 [0,5,10,15,20]`；class 2 超级（`xml/supergeneral super_star!=0`）`=5
  [0,2,4,7,10]`。`Catalog` 新增 `AwakeClassOf/AwakeMaxSkills/AwakeUnlockRank/
  FindAwakeConsume/FindResetAwakeConsume`，并解析 `AwakeConsume`（IsMega 三块
  × level + `ConsumeSameGerNum`）与 `ResetAwakeConsume`（level1..3 通用
  `20043` 3/6/10；level4/5 每 `<Ger typeID>` 的 `20043×20` + 专属碎片）。
- 协议（`TK_GerManager`，均 `u8 status == 1` 为成功）：
  - `cs_awake_ger 0x5079` `{u64 gerUID, u8 slot}` → `sc_awake_ger 0x507A`
    `{u8 status, u32 skillID, u64 gerUID, u8 slot}`：校验 class max/连续槽/
    `ger.star >= UnlockRank[slot]`，消耗 `ConsumeSameGerNum` 个未上阵同名精灵，
    扣金币/道具后从 191 条 awakeSkill 随机 1 个技能；
  - `cs_awake_recast_ger 0x507B` `{u64 gerUID, u8 slot, u8 count}` → `0x507C`
    `{u8 status, u16 count, count×u32 skillID, u64 gerUID, u8 slot}`：按
    ResetAwakeConsume 的槽位固定消耗 × count（1..20），保留 active skill，
    写入该槽 resetAwake 候选列表（候选不与 active 重复）；
  - `cs_awake_exchange_skill 0x507D` `{u64 gerUID, u8 slot, u32 skillID}` →
    `0x507E` `{u8 status, u64 gerUID, u8 slot, u32 skillID}`：skillID 必须
    属于该槽待选列表，成功后替换 active 并清空该槽 reset 列表；
  - `cs_awake_cancel_skill 0x5080` `{u64 gerUID, u8 slot}` → `0x5081`
    `{u8 status, u64 gerUID, u8 slot}`：清空该槽待选列表，不改 active。
- 「全重置」不是独立协议：`PM_LayerResetAwake/OnAllResetClick1.c`、
  `PM_LayerResetAwake/OnAllResetClick2.c`、`PM_GerAwakeDetailUnit/onAllRestClick.c`
  都打开 `PM_LayerAllReset::create(gerUID, slot=觉醒等级 1..5)`；
  `PM_LayerAllReset::onOKClick @0x145bb1c` / `commit @0x145c79c` 调用的就是
  `TK_GerManager::cs_awake_recast_ger(gerUID, slot, count=10)`（UI 可改
  1..20），响应 `0x507C` 成功后弹 `PM_LayerResultAllReset`。因此全重置复用
  `0x507B/0x507C` 重铸协议：服务端按 `ResetAwakeConsume` 对应觉醒等级
  （level 1..3 通用，level 4/5 按 `<Ger typeID>`）扣 `count` 份材料、保留
  active skill、写入 pending 候选列表；无需新 opcode。
- 持久化 schema v54：`ger` 新增 `awake_skills`（5 槽逗号分隔）与
  `awake_resets`（`slot:id,id;...`）文本列，`LoadGers`/`SaveGers` 解码/编码；
  `WriteGerSnapshot` 的 awake 行输出 `{u8 slot, u32 skillID, u8 active,
  u16 n, n×u32 resetIDs}`；迁移对旧库条件 ADD COLUMN（兼容回拨
  `user_version` 的 fixture）。
- 测试：`vertical_slice.py` 新增 3 条觉醒协议用例（422 PASS/账号）；
  `persistence_check.py` 新增 phase 78（6 条，276 PASS）覆盖成功激活、
  rank 拒绝、重铸扣石/候选、SIGKILL 后 DB 两列与快照恢复、exchange/cancel
  与二次重启；默认空槽快照仍为既有的单 u16 0，既有 1v1/6v6 行为不变。
- mega 第 5 槽补充核验（phase 82，295 PASS）：mega 7130（class 1、star 20）
  逐槽激活消耗 `AwakeConsume` IsMega=1：金币 20/40/60/80/100M、觉醒石
  200/400/800/1500/3000、同名精灵 1/1/2/2/3；槽 5 重铸按
  `ResetAwakeConsume` level 5 的 `<Ger typeID="7130">` 行每次扣
  `20043×30 + 7805×1(暴走皮神石碎片) + 7270×1(雷系键石碎片)`，不扣金币；
  `count=0` 返回 status 4，pending 列表 SIGKILL 重启后保留。

### 8.29 M46g 奖章协议、穿戴与 schema v55

- 数据：`xml/medal/medal_handbook_list` 90 行（type 1/2/3 各 30 行，对应
  normal / alpha / shadow；`item_id` 43001..43030 三类共用，查表键为
  `(type, item_id)`）；`medal_combination` 7 条（三/四奖章组合）；
  `medal_skill` 30 行（30 个技能全部已在主技能表，来源位 `kMedal`）。
- `Catalog` 新增 `MedalHandbookProto`（id/item_id/medal_id/type/quality/mystic/
  subtype/name/description/effect_type/effect/condition/medal_skill_id/
  medal_attr/medal_range_min/max/medal_percent）与 `FindMedalHandbook` /
  `FindMedalHandbookByItem` / `medal_handbooks`；`medal_handbook_list` 在
  medal_skill 前加载，缺少 id/item/type 或 type>3 的行跳过。
- `Role` 新增 `Medal {id,item_id,kind,slot,ger_id,attr_value,level}`、
  `medal_states`（已见图鉴 item_id）与 `medal_task_claims`。持久化 schema v55：
  - `medal(id PK, role_id, item_id, kind, slot, ger_id, attr_value, level)` +
    `idx_medal_role`；
  - `medal_state(role_id, item_id)`；
  - `medal_task(role_id, task_id)`；
  - `LoadMedals`/`SaveMedals` 增量写（缺删、INSERT 回填自增 id、UPDATE），
    `LoadMedalStates`/`SaveMedalStates` 与 `LoadMedalTasks`/`SaveMedalTasks`
    挂入 `LoadRole`/`SaveRole` 事务；迁移全部 `CREATE TABLE/INDEX IF NOT EXISTS`。
- 协议（`world.cpp` 手写入口）：
  - `cs_medal_info 0x4D59` → `sc_medal_info 0x4D5A`：`u16 count + count×
    WriteMedalInfo`（`u64 uid/u64 ger_uid/u8 slot/u32 item_id/u16 quality/
    u16 level/u16 subtype/u8 kind/u16{1}{u8,u64} attr/u16 skill{u32}/
    u16 normal/u16 alpha`，按 uid/id 排序）；
  - `cs_medal_handbook 0x4D5B` → `0x4D5C`：`u8 1 + u16 + (u32 item_id,u8 seen)`
    输出普通 30 行；
  - `cs_medal_get_list 0x4D5D` → `0x4D5E`：`u16 + 每任务 {u32 id,u8 type,
    u32 need,u32 progress,u8 claimed,u32 reward_item_id,u8 extra,u16 n,
    n×u64 list}`；客户端的领取门槛是 `need (+0x20) <= progress (+0x24)`，
    `sc_medal_task_progress 0x4D61` 也只更新 `+0x24`。当前输出 26 条任务
    （`type/need/list` 由 `medal_handbook_list.condition` 映射，见 §8.32；
    `progress=need` 仍是合成值），43027..43030 活动奖章不作为任务行；
  - `cs_medal_get 0x4D5F` `{u32 task_id}` → `0x4D60 {u8 status,u32 task_id}`：
    成功 status 0 并授予该任务奖章 + push `sc_medal_add 0x4D66`
    `{u16 n + n×WriteMedalInfo}`，已领 status 2，非法 status 1；
  - `cs_medal_psionics 0x4D62` → `0x4D63`：`u16 active + u32*`，`u16 inactive +
    (u32 combo_id,u16 n,u32* required_item_ids)`，按已穿戴（`ger_id!=0`）奖章
    匹配 7 条组合；
  - `cs_medal_active 0x4D64` `{u32 item_id}`：记录图鉴已见并 `SaveRole`；
  - `cs_medal_wear 0x4D68` `{u64 uid,u64 ger_uid,u8 pos,u8 wear,u8 mirror}` →
    `0x4D69 {u8 status,u64 uid,u64 ger_uid,u8 pos,u8 wear,u8 mirror}`：
    wear=0 卸下；普通 kind0 要求 star!=8、alpha kind1 要求 star==8（mirage
    精灵 `xml/mirgeneral` 免星级门槛）；槽位 **0..7**（普通 UI 固定发 7，
    幻影/暗影页 0..7），同槽 status 1、不可穿戴/星级/subtype status 2、
    奖章不存在 status 3、精灵不存在 status 4（详见 §8.32）；
  - `cs_medal_trans 0x4D6A` `{u64 uid,u8 kind}` → `0x4D6B {u8 status,u64 uid,
    u8 kind}`：kind 0/1/2 切换并重掷属性，非法或相同返回 2；
  - `cs_medal_up 0x4D6C` `{u64 uid,u8 arg}`：消耗 `44000+(item_id-43000)` 蓝图纸
    `arg==0?1:arg` 张，等级 +count（上限 100）并重掷属性；
  - `cs_medal_break 0x4D6E` `{u64 uid}` 分解实例并返还 1 张对应蓝图纸；
  - `cs_medal_destroy 0x4D70` `{u64 uid}` 删除实例不返还。
- 属性掷点统一走 `CombineNextSeed(role, ++next_combine_serial_)` 的
  `uniform_int_distribution`，范围取对应 `(type, item_id)` 行。
- 战斗挂载：`MakePlayerTeam` 中的 `AttachMedalLoadout` 仅在 `role.medals` 非空
  时填充 `BattleActor::medal_skill_ids` 与满足条件的 `medal_combination_ids`，
  不与默认空槽 seeded 1v1/6v6 共享随机消耗；组合开启/禁用仍按当前目录规则。
- 测试：M46g 初始切片 6 条 + M46g 复核新增 3 条（当前 `vertical_slice.py` 为
  432 PASS/账号）；`persistence_check.py` phase 79（6 条）与 phase 81（1 条，当前
  294 PASS）覆盖 info/handbook/26 条 typed task、get+push、wear/trans/up、
  break/destroy、槽位 0..7/star 8 门槛/mirage type 50000 多槽与免星级/组合仅按
  已穿戴开关、图纸 43030↔44030 边界、三表 SIGKILL 恢复与 v54→v55 幂等迁移；
  schema version 断言同步 v56。

### 8.30 M46h：zskill_des / zequip 独立命名空间审计与接入

#### 只读审计结论

- `xml/zskill_des`：96 数据行，5 列
  `id, skill_id, skill_level, skill_name, skill_des`，无 `damageType` 列；
  按唯一 `skill_id` 共 **24** 个（27130/27200/27220/27250/27260/27270/
  27340/27350/27360 + 37010/37030/37050/37070/37090/37110/37130/37150/
  37170/37190/37210/37230/37250/37270/37290），**全部不存在于主技能表
  1,483 条中**。其中 9 个 27xxx 为闪光技能，15 个 37xxx 为 Z 招式。
- 等级分布：22 个技能各 4 级（1..4）；异常来自 v9.7.1 原始数据——行 29
  (`id=29, skill_id=27350, skill_level=1, name=闪光·呆呆`) 与行 13 的
  27350 1 级重复，导致 27350 有 5 行（1..4 + 重复 1 级），而 27360 只有
  2..4 级共 3 行、缺 1 级。实现保留全部 96 原始行，
  `FindZSkill(skill_id, level)` 首次命中优先（27350 1 级保留行 13），
  `FindZSkillByRow(29)` 仍可按原始行号审计。
- 占位描述：27260/27270/27350/27360 共 16 行的 `skill_des` 是模板文本
  （“我是…第N级Z技能…XXXX点伤害…”），不伪造数值；归一化为
  `special` + `placeholder` 标签，数值参数清空。
- `xml/zequip`：122 行中 96 行带非零 `skill_id`，恰好是 24 个 Z 技能 ×
  `power_level` 1..4；四个档位对应 `xml/item/item` 的 164xx/165xx/166xx/
  167xx 钥石（普通/稀有/罕见/无暇，Type=94），`energy` = 5/6/7/8，
  `ger_id == skill_id`。`zequip_trainer_compose` 的 164xx→165xx→166xx→167xx
  合成链已在既有 Trainer Z 装备逻辑中解析。

#### 实现（无 schema / 无协议 / 无战斗改动）

- `tools/skill_coverage.py` 新增 `read_z_skills` / `read_z_equips` /
  `normalize_z_skill` 与 self-check（96 行、24 个唯一 id、与主表零重叠、
  16 条占位、27350/27360 数据异常、`zequip` 24×4 映射、`energy=level+4`）；
  `--cpp` 生成独立表 `kGeneratedZSkillEffects[96]` 与
  `kGeneratedZEquipItems[96]`，并新增 `kSkillTagMask_Placeholder`。
- `Catalog` 新增 `ZSkillProto` / `ZEquipProto`，解析 `xml/zskill_des` 与
  `xml/zequip`，提供 `FindZSkillRow` / `FindZSkill(skill_id, level)` /
  `z_skills()` / `FindZEquip(item_id)` / `FindZEquipBySkillLevel(skill_id,
  power_level)` / `z_equips()`；加载日志新增 `96 Z skills / 96 Z equip items`。
- `SkillCatalog` 新增 `SkillSource::kZSkill` 独立命名空间与
  `FindZSkill` / `FindZSkillByRow` / `z_skills()` / `ZSkillCount()==96`；
  `SkillDef` 增加 `row_id` / `level` 字段。24 个 Z id 不进入主表 `Find(id)`，
  现有 1v1/6v6 行为与 RNG 不受影响。

#### 自测与验证

- `--self-test` 新增断言：Z 表 96 行、27130 1 级 160%×6 段 AOE、27250 1 级
  135% 奥义/2 倍生命、37010 1 级 13 段 75% 多段、占位技能 special/placeholder、
  27350 重复行按行号保留且 `(skill_id, level)` 首次命中、缺失等级与主表 id
  查询返回空、`zequip` 96 条与 16401/16724 映射。
- `skill_coverage.py --no-aux --self-check --cpp include/pkq/skill_effects_generated.hpp`
  输出 `aux awake=191 talents=39/points=4920 medal=30 combinations=7
  zskill=96 zequip=96`，主表分类覆盖仍为 `1483/1483`、`UNKNOWN PENDING (0)`。
- 临时端口/临时库启动日志确认 `96 Z skills / 96 Z equip items`；schema 仍为
  v55，未触碰 12381/12380。

### 8.31 M46i：roletalent 天赋树协议、持久化与战斗属性

#### 数据与公式

- `Catalog::LoadFrom` 容错解析 `reverse/work/decoded_xb/xml/roletalent`：原文件在
  `</talents>` 后有残留字节，`ET.parse` 不是合法 XML，因此按 `<talent`…`</talent>`
  切块再 `ParseXmlRows`；得到 **39 棵天赋树 / 4,920 个 point 行**，属性名与 `=` 间
  允许空格。
- rank 状态只有 0/1 两态：rank0 行数为 `max_points * 2 / 3`、rank1 为 `max_points / 3`
  （如树 12000：`max=300`，点 12001..12200 为 rank0，12201 起 rank1，
  `rankcost=60`）；跨 rank 的前沿点使用 `rankcost` 个 `roletelant_costtype3=20147`
  （智慧装置），rank0 每点使用该 point 的 `update_need` 个
  `roletelant_costtype1=20035`（神奇果实）。`roletelant_costtype2=20148`（奇异方块）
  当前数据未走到。
- 每个 point 行携带的是**该等级累计效果**（11001 +1、11002 +2、…），不是增量；
  因此战斗挂载与点数计算都只取 frontier 行 / `now_active` 计数，绝不累加每点行。
  `num1` 不是展示数值；`skill_coverage.py` 新增 `normalize_talent()` 从描述解析
  `flat_value`（剥离百分比、忽略“N 点能量”），并加 12 个正例与 4 个反例自检。
- 等级门槛 30：`maxPoint(level) = level < 30 ? 0 : (min(level, 600) - 29) * 20`
  （level 30 → 20 点，level 150 → 2,420 点）；`restPoint = maxPoint - sum(now_active)`，
  不单独持久化 restPoint。天赋锁 `total_talent` / `locks` 逐条比较依赖树已学点数。

#### 协议（`include/pkq/world.hpp`）

- `cs_talent_get_info 0x3909` → `sc_talent_get_info 0x390A`：
  `{u16 count, count × {u32 point_id, u32 cd_time}, u16 restPoint, u32 unLockLevel=30}`；
  行按 catalog 树序展开每棵已学树的 `1..now_active` point，只有最后 frontier 行在
  `cooldown_until > now` 时带到期时间戳（否则 0）。
- `cs_talent_study 0x390C` 请求 `{u32 talent_id}` → 应答
  `{u8 code, u32 point_id, u32 0, u32 needGold, u16 canBuyTimes(10)}`：
  `0` 参数/树不存在；`1` 成功（扣 `20035×update_need` 或跨 rank `20147×rankcost` 后
  `now_active++`、设置 `cooldown_until = now + next_point->time`、落库、推 `0x2799`
  与道具计数）；`2` 等级不足/无剩余点；`3` rank0 缺 20035（返回缺位 point）；
  `4` 冷却中（返回 frontier point 与加速所需 `needGold`）；`5` 树锁未满足；
  `6` 已达 `max_points`、rank 跃迁非法或 rank1 缺 20147。
- `cs_talent_undo 0x390E` 请求 `{u32 talent_id}` → `sc_talent_undo 0x390F {u8 code}`：
  `1` 成功（`now_active--`、清冷却、为 0 时删行、推 `0x2799`）；`2` 无该树/已为 0；
  `4` 冷却中；`0` 参数错。
- `cs_talent_cooldown 0x3910` 请求 `{u32 talent_id}` → `sc_talent_cooldown 0x3911 {u8 code}`：
  `1` 成功（扣钻石 = 剩余秒数 / 10 向上取整，至少 1；清冷却；`study_buy_times++`；
  推货币）；`2` 无冷却或钻石不足；`4` 已用满 10 次；`0` 参数错。
- `cs_role_buy_energy 0x2779` 的 u8 在客户端是 type 枚举，`type == 7` 走
  `OnTalentStudyBuy`：`sc_role_buy_energy 0x277A {u8 code, u8 7, u16 0, u16 buyTimes}`
  （`1` 成功扣 50 钻石、`study_buy_times++`、落库推货币；`2` 钻石不足；`4` 达 10 次）；
  其他 type 既有行为不变。`sc_role_info` 字段 44 写 `talent_study_buy_times`；
  `sc_talent_rest_point 0x2799` 推送 `{u16 restPoint}`。
- `cooldown` 加速与 type 7 买次数共享同一 `study_buy_times` 上限 10；配置 `time=0`
  时学习不进入冷却，但持久化字段仍保留服务器时间戳供后续配置生效。

#### 持久化（schema v56）

- 新增 `role_talent(role_id,talent_id,now_active,cooldown_until)` 主键
  `(role_id,talent_id)` 与 `role_talent_meta(role_id,study_buy_times)` 主键 `role_id`；
  `kSchemaVersion` 与 `persistence_check.py` 的 `SCHEMA_VERSION` 同步升到 56，
  迁移为幂等 `CREATE TABLE IF NOT EXISTS`；`SaveTalents` 仅在 `talents_dirty` 时
  整表 DELETE+INSERT 并 upsert meta，`LoadTalents` 跳过 `now_active=0` 行；
  `SaveRole` 事务纳入 `talents_ok`，成功后清 dirty。

#### 战斗接入与边界

- `MakePlayerTeam` 在奖章挂载后调用 `AttachTalentLoadout`：每棵已学树只把
  `point_ids[now_active-1]`（frontier 行）写入 `BattleActor::talent_point_ids`；
  `battle.cpp` 在 `ApplyMedalCombinations` / `ApplyAwakeStartup` 后调用
  `ApplyTalentPassives`。空 `talent_point_ids` 时不产生 buff 或 RNG 消耗。
- `ApplyTalentPassives` 只把 `condition_mask == 0 && timing_mask == 0` 的 point 行
  应用到战斗：`flat_value > 0` 命中攻击/护甲/破甲/法抗/法穿/暴击/生命直接加，
  `Dodge` 加 `dodge_bp`（上限 10000），`Hit`/`Tenacity`/`StunResist` 加对应 actor 字段；
  `percent_bp > 0` 仅当描述在 8 字符窗口内出现增强词且不含“降低/恢复”，并跳过
  “转奥义值”行；HP 百分比直接 `ScaleByPercent`，其它百分比走永久 buff。
- `StatsResolver::Resolve` 增加 `dodge_bp/hit_bp/tenacity_bp/stun_resist_bp` 汇总；
  `TryNegateIncomingDamage` 用 `effective_dodge = clamp(target.dodge_bp -
  attacker.hit_bp, 0, 10000)`。
- **控制抗性**：`ControlResistBp(target, is_stun) = clamp(tenacity_bp +
  (is_stun ? stun_resist_bp : 0), 0, 10000)`，`ScaleControlChanceBp` 将控制概率
  按 `base * (10000 - resist) / 10000` 缩放（`chance_bp <= 0` 仍表示必中，仅在
  目标有抗性时展开为 10000 再缩放）。已接入 `CastSkill` 的 `kControl` 分支、
  `RollNegatePassive` 反震眩晕以及 `run_awake_post_action` 的必杀后控制；抗性为 0
  时保留原 RNG 调用顺序（不新增掷点），满抗性把必中控制也降为 0。`韧性
  (tenacity)` 抵抗全部控制，`抗晕 (stun_resist)` 只抵抗眩晕（不抵抗沉默）。
- **条件/每回合天赋**：新增 `ApplyTalentBattlePassives(skills, own, foe, phase,
  round, log)`，按队伍去重（同伴共享同一天赋列表时只触发一次团队效果）：
  - `kOnEnter`：前后排天赋 31000/32000/33000/34000 按 `slot 1..4 前排、5..8 后排`
    给对应精灵加暴击/闪避；91000/94000 给全体敌人永久挂 `reflect_percent -
    percent_bp` / `lifesteal_percent - percent_bp` 减益；首次评估 22000/23000。
  - `kRoundStart`：22000（敌方存活 `<=3`）追加破甲/法穿、23000（我方存活 `>=3`）
    追加护甲/法抗，并按存活数动态开关；62000 每回合叠加破甲/法穿；81000 每回合
    扣全体敌人能量；101000 每回合给全体己方回能量（上限 `energy_max + 100`）。
  - `kRoundEnd`：63000 按 `max_hp * percent_bp / 10000` 治疗全体己方并写 heal 日志。
  - `71000` 低血量目标动态破甲/法穿已接入：`ResolveAttackDamageType` 按
    `SkillDef::damage_type` 区分物理（5..8 消费 `armor_break`）、法术（1..4 消费
    `magic_pen`）、特殊（0 不消费）；`DamageFromRoll` 新增可选
    `armor_break/magic_pen/damage_type` 参数，将 `defender_max_hp/40` 的 mitigation
    扣减至 0 为止，零穿透时结果与 RNG 序列不变。`basic_attack` 与决斗
    `perform_hit` 每次命中前按目标当前血量动态累加攻击者 `LowHpTarget` 天赋
    （严格 `target.hp*10000 < target.max_hp*percent_bp`）的对应 `flat_value`；
    无 `skills` 目录或目标未低于阈值时保持原路径。`CastSkill` 的主动技能倍率管线
    未引入护甲/法抗公式，仍不消费双穿。
  - **111000..114000 训练师专精（schema v57）**：`PM_TrainerData` 的两个字段落在
    `Role::trainer_id`（sc_trSpecial_info u32 `+0xd8`）与
    `Role::trainer_special_id`（u16 `+0xdc`：0 未选，1001..1004 = trid 1..4）。
    协议 `cs_trSpecial_info 0x3B61 → {u16 special,u32 trainer,u32 rewardCount}`、
    `cs_trSpecial_select 0x3B63 {u16} → {u8 status}`（合法 id 写库并回 1）、
    `cs_trSpecial_clear 0x3B65 → {u8 status}` 清零；客户端创建/专精面板据此选初始
    精灵并刷新 0x3B64/0x3B66。四个友谊树按 trid 对应 `xml/general.enchantType`
    两系：1↔{水1,飞行5}、2↔{火2,超能7}、3↔{草3,岩石8}、4↔{雷4,格斗6}
    （`EnchantTypeIcon` 名称 + `trspecail` 注释）。`BattleActor` 新增
    `enchant_type`（`MakeActor` 从 GerProto 填）与 `trainer_special_id`
    （`AttachTalentLoadout` 从 Role 填，含 free-fight 对手）。`ApplyTalentPassives`
    对 111000（暴击 flat）、112000（攻击 %）、113000（生命 %）、114000（韧性 flat）
    按同系全额 / 异系整数折半结算；生成表把 111000 标成 `condition_mask=2`
    （描述含“暴击”），因此这四棵树在通用条件闸门前单独处理。未选专精（0）时
    四棵树保持不生效，seed/战斗日志与无天赋完全一致（无额外 RNG 消费）。

#### 自测与验证

- `src/main.cpp --self-test` 新增 talent flat 值（12001=100、12201=22200、41001=5000、
  72001=1、111001=6、121001=20）与 `ApplyTalentPassives` 属性断言（攻击 1000→1110、
  生命 10000→11000、双穿/双抗/命中/韧性/抗晕与条件行跳过）；另覆盖控制抗性
  （100% 抗晕/韧性、沉默只受韧性、必中控制缩放）、前后排暴击/闪避、22000/23000
  动态条件、62000 逐回合叠加、81000/101000 能量、91000/94000 入场减益、63000
  回合治疗及 `ResolveTeamBattle` 管线日志；`71000` 断言覆盖生成表阈值/双属性、
  `DamageFromRoll` 物理/法术/特殊与穿透封顶，以及同一 seed 下低血量目标 +2、
  恰好 30% 不触发、无目录不触发的动态对比。
- `persistence_check.py` 新增 phase 80（11 条，282→293 PASS）：空初始态/等级 30 拒绝、
  level 150 rest=2420、锁 code 5、首学扣 20035、循环到 200 点前沿、rank-up 缺 20147
  code 6、邮寄 60×20147 成功后清堆叠、undo 退还 frontier、SIGKILL 后前沿/冷却/次数/
  字段 44 保留、v55→v56 幂等迁移；`vertical_slice.py` 新增 1 条天赋切片（428→429 PASS）
  覆盖 level 1 空态与 study/undo/cooldown 拒绝、type 7 两次购买与字段 44；
  战斗切片扩展为要求固定 seed 重放与实时结算完全一致（覆盖零穿透默认路径）。
- 训练师专精后续新增 phase 83（3 条，295→298 PASS：0x3B61/63/65 往返、非法 id 拒绝、
  1001 选后 SIGKILL 保留 `role_trainer`、clear 后删行并跨重启保持、v56→v57 幂等迁移）
  与 `vertical_slice.py` 1 条协议切片（435→436 PASS）；`--self-test` 补 111000..114000
  四树同系全额/异系折半/无专精不生效、四组系别映射、空专精同 seed 日志完全一致。
- `stub_report.py --no-log`：279 implemented / 977 stubs；`--self-test`、ctest 1/1、
  `git diff --check` 全绿；测试仅使用临时端口与临时库，未触碰 12381/12380。

### 8.32 M46g 复核与真机取证：槽位/状态码/任务行已修正，剩余未知项

#### 真机/Frida 取证记录（模拟器 + 自建 pkq-server，高级端口 + `/tmp` 临时库）

- **普通奖章详情**（`PM_LayerMedalChoose` 路径）：在真机打开精灵 9 的奖章选择页
  （`choose 9 7`）点击穿戴，探针截获真实 `cs_medal_wear 0x4D68` 原始请求
  `{uid=15, ger=9, pos=7, wear=1, mirror=0}`；服务端日志
  `medal_wear ... pos=7 ... mirror=0 status=0`，DB `medal.id=15 slot=7`。
  证实普通精灵唯一槽位是 **7（0-based）**，且普通详情页发 `mirror=0`。
- **暗影/幻影详情**（`PM_LayerMedalChooseShadowDetail::onWearClick`，直接调
  create/onWearClick 构造对象）：真实客户端发出 `{uid=16, ger=10, pos=0,
  wear=1, mirror=1}`；旧服务端因 `pos==0` 返回 status 1 并被日志记录，证实
  暗影页槽位是 **0..7**，且发 `mirror=1`。用 `pos=3` 重发旧服务端接受
  （status 0，DB slot=3）。
- **任务奖励页渲染**：真机截图显示旧 30 行统一 `type=4/need=1/list=[43001]`
  被客户端渲染成“圣堂复刻放置1个小试牛刀可领取”。从设备 APK 抽出
  `assets/language/language_zh.ini` 并核对 `PM_LayerMedalRewardUnit::getTaskDesc`：
  文本 key 为 `0x4D13B08 + type`（`80821000 + type`），type 4 还读取
  `list[0]` 的 item 模板名；`medal_handbook_list.condition` 与文本表一一对应
  （43001 在战斗中打出888万伤害 → type 17 need 888；43010/14/18 圣堂复刻 →
  type 4 need 20/50/50、list 21517/21514/21518；43027..43030 “活动获得”无对应
  模板文本，不是任务行）。
- **状态码语义**：`PM_MedalManager::sc_medal_wear` 按 status 映射消息：
  1→80890004“该徽章已穿戴在该位置”、2→80890005“该徽章不能穿戴在该位置”、
  3→80890002“该徽章不存在”、4→80890006“没有这个精灵”；`sc_medal_trans`
  1→80890002、2→80890003“该徽章不能转换”。
- **客户端重复/移动路径**：普通/暗影详情页在 `onWearClick` 本地阻止已穿戴实例
  （80890010）并本地检查同 subtype（80890008）；幻影精灵在主阵容详情页走另一
  分支，扫描 8 个槽并重复发送 7 次同一 `cs_medal_wear(uid,ger,wearPos,1,0)`，
  服务端同槽重复写入保持 status 0（幂等），测试已锁定。
- **升级/分解/销毁**：反编译代码中 `PM_MedalManager::cs_medal_up/break/destroy`
  没有任何调用者，`sc_medal_up`/`sc_medal_break` 为 4 字节空函数；当前 UI 无法
  触达这三条协议，保留既有实现不再猜测成本。

#### 已按证据修正

1. **槽位范围 0..7**：普通 UI 固定 slot 7；暗影详情和 `refreshMirMedalInfo`
   扫描 0..7。`OnMedalWear` 改为 `pos > 7` 拒绝（status 2），`pos=0..7` 合法；
  测试由 1..8/8 成功改为 7/3 成功、8/255 拒绝，并覆盖同槽重复幂等。
2. **状态码对齐消息**：未知奖章返回 3，未知精灵返回 4，槽位/星级/subtype 错误
   返回 2，同槽占用返回 1；卸下未穿戴或不匹配返回 2。测试同步断言新状态码。
3. **mirage 免星级**：`Catalog` 解析 `xml/mirgeneral` 62 行到独立
   `mirage_gers_`（`GerProto::is_mirage/born_medal_slot`，`FindAnyGer` 可查）；
   `OnMedalWear` 对 mirage 精灵跳过 normal/alpha star 门槛，普通精灵保持
   kind0 star!=8 / kind1 star==8。`persistence_check.py` phase 81 插入 type
   50000 精灵验证 pos 0、alpha、shadow kind2+mirror=1、多槽组合与突破。
4. **任务行按 condition 映射**：`MedalHandbookProto` 新增 `task_type/task_need/
   task_item`；`cs_medal_get_list` 输出 26 行（43027..43030 活动奖章不输出）：
   - 43001/05/09/13/17 → type 17/17/21/21/21，need 888/8888/888/8888/15000；
   - 43002/06/12/16/20 等按 template 16/20/...；43010/14/18 type 4 且
     list 21517/21514/21518；43015/19 type 2 need 1000/5000；
   - 其余 1..26 的完整映射由 `vertical_slice.py` 与 phase 79 断言锁定。
   `progress` 仍固定为 `need`（任务可领取），本轮不引入真实进度引擎。
5. **组合前置条件**：客户端唯一入口门槛是 `PM_LayerMedalMain::onPage1Clicked`
   查 `getIsCombShow`（来自 `sc_medal_handbook` 首字节），组合图标置灰只依据
   `sc_medal_psionics` active 列表；服务端保持 `comb_show=1` 且仅按已穿戴
   item_id 判定，未发现额外客户端前置条件。

#### 仍需官方服务端/真机证据（不要盲改）

1. **mirror 与 shadow kind2 约束**：真机确认普通发 mirror=0、暗影发 mirror=1，
   但官方服务端是否拒绝普通精灵戴 shadow kind2、是否按 mirror 区分幻影队伍，
   尚未从官方包取得服务端响应；服务端仍记录但忽略 mirror，mirage 免星级已按
   客户端分支落地。
2. **任务进度来源与 `0x4D61`**：`sc_medal_task_progress` 在客户端按 `type` 查找
   并只更新首个匹配任务，而 26 行中存在同 type 的多档任务（如 17/21/16/4/2/20/6/5）；
   真实服务端如何推进/推送（是否只推当前可领任务、是否分开发不同 type、是否在
   伤害/充值/活动结算时推）仍未知。补证见下方 §8.32 补充取证：`0x4D61` 是纯服务端
   推送，没有客户端请求发射点；线格式已完整还原。当前 `progress=need` 仍只是可领取
   合成值，未接任何玩法进度。
3. **组合战斗实际效果**：客户端不要求图鉴/任务/槽位数量等额外条件，但官方
   `sc_medal_psionics 0x4D63` 的 active 是否与战斗 actor 组合 buff 完全一致，
   仍需抓官方战斗请求/回放确认；本地仅锁定已穿戴开关与现有战斗挂载。
4. **官方状态码/移动语义**：状态码已按客户端消息文本对齐，但“同一 uid 换精灵/
   换槽”由修改客户端触发，官方服务端是原子移动还是拒绝仍未知；服务端保留原子
   移动，重复同槽写入保持幂等以兼容幻影主阵容分支。
5. **升级/分解/销毁成本**：客户端无调用者，无法真机抓包；保留
   `arg==0?1:arg` 张图纸、等级上限 100、break 返 1 张的现状，待有入口证据再改。

#### §8.32 补充取证（反编译收口：`0x4D61` / `0x4D63` / `0x4DBE`）

- **`0x4D61 sc_medal_task_progress`**：
  - 线格式（`PM_MedalManager/sc_medal_task_progress.c`）：`u16 count`，每条
    `{u8 type, u32 progress, u16 listCount, listCount × u64}`。客户端按 `type`
    在任务树中找首个匹配任务，只更新 `+0x24` progress 并把 `+0x38` 列表替换为
    这组 u64；无匹配 type 则忽略该条。
  - 只注册而从不发送：`PM_MedalManager::registerMsg` 和
    `PM_LayerMedalEntrance` 监听 `0x4D61`，后者收到即刷新入口红点
    （`getTaskRedCou()/getActiveRedCou()`）；`PM_MedalManager` 没有
    `cs_medal_task_progress` 请求函数，客户端也不存在写 `0x4D61` 的发射点，
    所以它是纯服务端推送。
  - 推送触发源（伤害/充值/活动结算等）在客户端不可见，仍无官方证据；服务端不新增
    猜测性推送，任务进度维持现有合成 `need`。
- **`0x4D63 sc_medal_psionics` 第二段**：
  - `PM_MedalManager/sc_medal_psionics.c`：`u16 activeCount + u32*`（对象
    `+0x1c=1`），随后 `u16 inactiveCount`，每条
    `{u32 comboId, u16 requiredCount, requiredCount × u32 medalItemId}`
    （对象 `+0x28` 为 `vector<int>`，`+0x1c=0`）。
  - `PM_LayerMedalCombShow::onResetWnd` 用 `getCombById` 查这些未激活阵型并把
    所需奖章标灰；第二段就是“未激活阵型 id + 需求奖章 item id 列表”，没有其它字段。
    服务端 `OnMedalPsionics` 已按同一结构输出全部 7 条、需求顺序与
    `xml/medal/medal_combination` 一致；切片已逐条锁定。
- **`0x4DBE` / `0x4DC2` 成员块**：
  - `PM_TeamShadowManager/sc_miriage_gerlist.c` 与 `sc_mirage_standup.c` 对每个
    成员只读 `{u64 uid, u8 slot, u16 extraCount}`，然后为 `extraCount` 创建
    `p_mirage_medal` 占位对象；内层循环没有调用任何 `SerBuffer::Read*`，对象字段
    `+0x28`（槽位）、`+0x2c`（奖章 id）、`+0x30` 保持零初始化。
  - 消费路径：`PM_TeamShadowManager::getTeamMemberByUId` 从 `+0x20`（槽 1）开始
    跳过槽 0；`isHaveFreeMedalByGerUId`、`PM_LayerTeamShadowMain::showMedal`、
    `PM_LayerTeamShadowMedal::onResetWnd` 读取 `+0x28/+0x2c` 做槽位匹配与奖章
    查询，但解析器从不填充这些字段，因此官方响应里的奖章子项没有可选线字段；
    服务端恒发 `extraCount=0` 与客户端解析完全一致，不建幻影奖章关联。
- 后续收口：M46g（§8.36）已补 `0x4D61` type 17/21 真实进度，M46j（§8.37）已补
  mirror/shadow 约束，M46k（§8.38）已让组合 3 护甲实际生效，M46m（§8.40）已
  冻结诅咒重定向与 `0x4DBD` 说明；升级/分解/销毁成本无客户端调用点，维持现状；
  其余 21 条任务类型无服务端累计点，登记 `M54_CLOSURE_SCOPE.md` §6。

M46g 当时验证基线（临时高端口 + `/tmp` 新库）：`vertical_slice.py` 432 PASS；
`persistence_check.py` 294 PASS；schema 为 v56，无新增迁移；未触碰常驻端口
12380/12381/19389。

### 8.33 主表 2001–2008 神兽专属被动（skill5）战斗语义

`xml/skill/skill` 中 2001–2008 为 `general_songshen` 的 `skill5` 被动，描述统一
“进入战斗初始能量+100”并附带必杀后触发；`skill_coverage.py` 已把它们归入主表
（`family_mask` 含 `Passive|Energy|Trigger`，`stat_mask` 含 `InitialEnergy`，
`flat_value=100`）。本轮逐条核对并补齐缺口：

- **初始能量**：八条都由启动被动循环按 `InitialEnergy + flat_value(100)` 给
  `anger += 100`（首回合即可放必杀），既有 2003 自测已覆盖。
- **2001 冰冻 / 2004 麻痹**：`kControl`，2% 概率（`chance_bp=200`）必杀后使目标
  无法行动 1 回合。旧代码的必杀后控制分支只检查 `AfterUltimate`，而这批行生成的是
  `Ultimate`（无 `AfterUltimate`），实际不会触发。现改为接受
  `AfterUltimate | Ultimate`，并把触发用 `SkillDef` 的 family 过滤为
  `kControl`，避免主行里同时带有的 `Energy/StatBuff` 被 `CastSkill` 二次消费。
- **2002 爆炸**：`kEnergy`，`ratio_bp=5000`、`chance_bp=200`。补上必杀后 2% 概率
  按本次必杀对目标造成的伤害 50% 结算一次额外爆发（日志 `skill_id=2002`，
  `action_id=51`，经 `StatsResolver::ApplyDamage` 与链接伤害）。
- **2003 治疗**：已有通用 `kHeal` 必杀后分支，2% 概率恢复自身 10% 最大生命。
- **2005 连击**：`kEnergy`，`times=1`、`chance_bp=200`。补上必杀后 2% 概率额外
  触发 1 次普攻（`basic_attack`，日志 `skill_id=2005`）。
- **2006 流血**：`kEnergy` + `Dot` + `Condition::Crit`，`percent_bp=1000`、
  `duration=2`。补上仅当真必杀记录 `critical` 时，对命中目标施加 2 回合流血：
  `dot_attack_percent_per_stack=10`、`source_attack=该目标承受的必杀伤害`，
  每回合损失必杀伤害的 10%（复用既有 round-end DoT 管线）。
- **2007 回复**：已有通用 `kHeal` 必杀后分支（`TeamEffect`），2% 概率为所有存活
  友方恢复 5% 最大生命。
- **2008 石化**：`kShield` + `DamageMitigation` + `TargetSelf`，`chance_bp=200`、
  `percent2_bp=1000`、`duration=2`；走通用必杀后减伤 buff 分支，但旧代码未掷
  `chance_bp`，等于每回合必触发。现对 `Condition::State + StatusEffect +
  DamageMitigation` 行先滚 2% 概率，再施加 10% 减伤 2 回合（after-action buff
  多保留一轮 end tick，使实际覆盖后续 2 回合）。

自测（`src/main.cpp`）对 8 条逐一补断言：2001/2004 首回合必杀+2% 眩晕跳过首动、
2002 额外爆发恰为必杀伤害 50%、2005 额外一次普攻、2006 仅暴击触发且连续两回合
各扣必杀伤害 10%、2007 全队 5% 治疗、2008 触发窗口敌方伤害从 1 降为 0 且到期
恢复；`--self-test`、ctest、`vertical_slice.py`（432 PASS）、
`persistence_check.py`（294 PASS）均通过。未改 schema/协议/RNG 顺序，空被动槽
行为不变。

### 8.34 M46c-17：修养生息与 K.O 决斗强化

`xml/skill/skill` 取证：

- `37141`（超级巨钳螳螂 rank14）/ `47139`（暗金.究极螳螂）：非决斗时 50%
  免疫普攻及必杀伤害；47139 明确“无法免疫神伤害”，并以决斗胜利后伤害 ×2.5
  可叠加、胜利后立刻连斗（后两条既有 M46c-9 已覆盖）。
- `37139`：决斗中 1% 概率 K.O 目标（归属 `gertypeid=37130`，属 supergeneral
  神宠单位）。
- `47138`：1% 秒杀含追加攻击，每出手 10 次 +1%，触发后重置；每次出手 5%
  无视无敌（仅对非神宠生效）。

实现落点：`BattleActor::rest_recovery_mode`、`SkillCastModifiers::is_ultimate`、
`basic_attack` 与 `skill_engine.cpp` damage primitive 形成普攻/必杀双入口；
47139 按 `caster.is_divine` 区分神伤害。`ko_hits` 与
`FlameExecuteChanceBp` 复用 47138 既有计数器。自测见 `src/main.cpp` M46c-17。

### 8.35 M46c-18：skill5 残留 7 条

- 1001 愈战愈勇：第 2 回合起回合开始叠永久 `buff_id=1001`（单层 +10% 增伤，
  上限 4 层，实测 `{100,110,120,130,140,140,140,140}`）。
- 17348/27348 凛冬：必杀后叠层增伤 30%/50%，上限 3 层。
- 1002 满血复活、1007/1009 aura 固定攻击加成、1010 光环生命沿用既有实现，
  补 128-seed 均值与一次性复活断言。

均无协议/schema 改动；`--self-test`、ctest 全部通过；`vertical_slice` 575、
`persistence_check` 538、`stub_report` 401-855 不变。

### 8.36 M46g 收口：0x4D61 真实触发源（type 17/21 战斗累计，schema v86）

`0x4D61 sc_medal_task_progress` 的官方触发源在客户端不可见，但任务表条件文本
明确给出两类可落地累计：type 17（万伤害）与 type 21（亿伤害）。实现选择：
`BattleResult::player_damage` 汇总玩家方 HP 伤害日志，所有 `ResolveBattle` /
`ResolveTeamBattle` 战斗入口在结算后调用 `RecordBattleDamage` 累加至
`Role::medal_battle_damage`（schema v86 `medal_progress` 表，`SaveRole` 同事务），
`cs_medal_get_list` 按单位换算并 cap 到各任务 `need`，未达标时 `cs_medal_get`
返回 status 1。`0x4D61` 只在该 type 首个任务行显示进度变化时推送，线格式保持
`{u16 count, {u8 type, u32 progress, u16 listCount=0}}`。

客户端 `PM_LayerMedalReward/onResetWnd` 会对 `need <= progress && claimed != 1`
的任务自动发 `cs_medal_get`，所以服务端绝不能推送未达标的部分进度；type 17/21
仅在真实累计后推送。其余 21 条任务类型没有对应服务端系统累计点（活动/钓鱼/
充值/捕捉/消消乐/友谊等），按冻结规则保留合成 `need` 并登记
`M54_CLOSURE_SCOPE.md` §6。测试：`vertical_slice` 576 PASS，
`persistence_check` 539 PASS（phase 79/81 + v85→v86 fixture），`stub_report`
401-855（新口径仅统计 protocol 命令，测试钩子 0xF005 不计入 implemented）。

### 8.37 M46j：mirror/shadow 奖章穿戴约束（无 schema 改动）

`PM_LayerMedalChooseShadowDetail::onWearClick/onDownClick` 固定发
`cs_medal_wear(pos=0..7, mirror=1)`；`PM_NodeMedalChooseDetail::onWearClick`
幻影分支循环发 `mirror=0`，普通分支固定 `pos=7, mirror=0`。
`getIsHaveFreeMedalMir(param)` 比较 `p_medal_info+0x36` (`kind`)：
mirage 主阵容（`refreshMirMedalInfo`）只列 `kind==1` alpha；
`PM_LayerTeamShadowMedal`/`isHaveFreeMedalByGerUId` 只列 `kind==2` 暗影，其目标
精灵来自 `role.mirage_team`（槽 1..7）。`OnMedalWear` 据此校验：`mirror!=0`
要求 `kind==2` 且精灵在 `role.mirage_team`；`mirror==0` 且 mirage 精灵要求
`kind==1`；普通精灵沿用 star 门槛并拒绝 `kind==2`，不匹配统一回 `status 2`。
`vertical_slice.py` 577 PASS、`persistence_check.py` 539 PASS、`--self-test` 与
ctest 通过；schema 仍 v86，无 stub 变化。


### 8.38 M46k：护甲/法抗减伤（替换 §8.25 的“未消费护甲/法抗”口径）

§8.25 记录 `DamageFromRoll` 只消费 `armor_break`/`magic_pen` 且未引入护甲/法抗
公式；本轮补上 `StatsResolver::ApplyDamage(target, raw, ignore_mitigation,
damage_type)` 的 flat 减伤：伤害类型 5..8 物理扣 `stats.armor`，1..4 法术扣
`stats.magic_resist`，0 特殊不扣，`ignore_mitigation` 整段穿透，扣除后保底 1。
`CastSkill` 直接/闪避代伤、`basic_attack` 直接/闪避代伤、决斗 `perform_hit`
均传入真实伤害类型；DoT/链接/反射/标记保持默认 0。组合 3「龟从甲意」全体
护甲 +1000 由无效改为实际生效（自测 2500 物理伤害减到 1500）。
`vertical_slice.py` 577 PASS、`persistence_check.py` 539 PASS、`--self-test`、
ctest 全绿，schema 仍 v86。


### 8.39 M46l：神之领域 9 变体与全神贯注闪避光环

- 开场被动调度把全部 9 个「神之领域」id（38017/38026/38036/38047/38057/
  38066/38076/38086/38096）置 `divine_domain`，不再仅识别 38017；既有
  `DivineDomainBlocksSkillEffect` 语义不变（仅非神宠来源被挡）。
- 5008/5016/6008/6015「全神贯注」`kAura + OnEnter + kSkillStatMask_Dodge`
  在永久 StatBuff 分支落地：非神宠目标 `dodge_bp += flat_value`（上限 10000），
  神宠无效；数值 200/100/300/200 与 xml 一致。
- 自测覆盖 9 变体控制免疫种子基线与 4 条光环的元数据/团队叠加/神宠跳过；
  无协议/schema 改动，`vertical_slice` 577 / `persistence_check` 539 不变。


### 8.40 M46m：A3a 残留冻结说明（38075 / 0x4DBD / 升级分解成本）

- 38075 诅咒：现有实现为“有存活队友时整回合改为随机普攻队友，无队友时回退
  正常行动”，并补 3503 无队友种子断言；客户端侧无战斗目标规则（仅回放服务端
  日志），主动技能目标重定向无证，冻结登记 M54 §6。
- 0x4DBD 幻影奖章面板：`cs_mirage_gerlist` 已实现且客户端成员块 `extraCount`
  无任何 wire 读取，`extra=0` 即完整；无独立协议，登记 M54 §6。
- `cs_medal_up/break/destroy` 成本：客户端静态 callers=0，保留现有实现并登记
  M54 §6。

### 8.41 M46c-19：37133/47135 必杀后恢复决斗前状态

`xml/skill/skill:984` 的 `37133 斗士毅力`（飞天螳螂 37130 技能）与 `:1270`
的 `47135 斗士精神`（暗金究极螳螂 47130 技能）均写明“必杀释放结束后/释放
必杀后，若螳螂没有死亡，恢复决斗前的状态”。客户端只提供
`action/action` 表现资源 `efc_skill_ger_37130_xiuyang` /
`efc_skill_ger_47130_xiuyang`，没有可抄的逻辑；服务端按已有决斗快照实现。

- `run_duel` 已有 `pre_duel_hp`/`pre_duel_anger`（`src/battle.cpp`）；存活恢复
  条件由仅 `38074` 扩为 `38074 || 37133 || 47135`，`process_deaths` 后
  `hp == 0` 时不恢复。
- 真实配表中 `37132` 是 `37130` 的第 2 个技能槽（`skill_slots[1]` 必杀槽）；
  主动选择 `37132/47134` 时也直接进入 `run_duel_sequence`，必杀使用后
  `anger = 0`。原有“被动槽里的决斗技替代行动”路径保持兼容。
- 自测（`src/main.cpp` M46c-7 内 M46c-19 段）：37133/47135 存活决斗后 HP
  恢复到 3000；无恢复被动的对照会掉血；致命决斗不恢复（HP 0 / 失败）；主动
  必杀 37132 + 被动 37133 走真实槽位组合（双方 duel 日志、未释放 12011）。
- 验证：构建、`--self-test`、`ctest`、`vertical_slice` 577 PASS、
  `persistence_check` 543 PASS；无 schema/协议/stub 改动（仍 v86）。
