# M48 · 训练师职业修为与战斗技能面板

> 范围：`PM_TrainerProfManager` 职业修为（0x40D9/0x40DC）与
> `PM_TrainerSkillManager` 战斗训练师技能面板（0x410B/0x410E/0x4110）。
> 本文记录线格式、配表语义、状态码与持久化口径；主动技能/能量核心/战斗效果不在本里程碑。

## 1. 协议与客户端证据

| 命令 | 回包 | 请求 | 回包字段 |
|---|---|---|---|
| `cs_trainerprof_info 0x40D9` | `0x40DA` | 空 | `u16 count, count × {u8 career, u8 level}` |
| `cs_trainerprof_uplevel 0x40DC` | `0x40DD` | `u8 career` | `u8 status`；成功再跟 `u8 newLevel, u8 career` |
| `cs_trainerProf_battle_info 0x410B` | `0x410C` | 空 | `u16 count, count × {u8 skill, u16 level}` |
| `cs_trainerProf_battle_uplevel 0x410E` | `0x410F` | `u8 skill` | `u8 status`；成功再跟 `u8 skill`（客户端自行 +1 级） |
| `cs_trainerProf_battle_unlock 0x4110` | `0x4111` | `u8 skill` | `u8 status`；成功再跟 `u8 skill`（客户端建 1 级行） |

证据（`reverse/code/readable/`）：

- `PM_TrainerProfManager/sc_trainerprof_info.c`：`ReadUINT16 count`，逐条
  `ReadUINT8 career, ReadUINT8 level` 插入 `+0x28` 有序树（节点 `+0x20/+0x21`）。
- `PM_TrainerProfManager/sc_trainerprof_uplevel.c`：`ReadUINT8 status`；仅
  `status==1` 读 `newLevel, career` 更新树；`2..5` 走提示。
- `PM_TrainerSkillManager/sc_trainerProf_battle_info.c`：`u16 count` + 每条
  `{u8 type, u16 level}`，替换 `+0x38` 数组。
- `PM_TrainerSkillManager/sc_trainerProf_battle_unlock.c`：`status==1` 时读
  `u8 type` 并新增 `level=1` 行。
- `PM_TrainerSkillManager/sc_trainerProf_battle_uplevel.c`：`status==1` 时读
  `u8 type` 并把已有行等级 +1；`status 2/3/4` 走提示。
- `PM_TrainerSkillManager/goUnLock.c`：遍历全部技能模板，只对
  `level==0 && unlocklv <= 战斗职业等级` 发 unlock，所以解锁是逐个类型请求。
- `PM_TrainerSkillManager/getCurrentLevelDataByType.c` /
  `getNextLevelDataByType.c` / `getSkillDataByType.c`：用当前战斗职业等级去
  `battle_trainer_attr` 取 `trainerlv == careerLevel` 的行，其 `lvmax` 即当前
  职业等级下的技能上限；升级费用取 `battle_trainer` 目标等级 `lv` 的 `upcost`。
- 升级消耗道具 `ItemManager::getItemEntityCount(0x4e43)` = `20035`
  （`kDecomposeMagicFruitItemId`）。

## 2. 配表

- `xml/item/trainer_career`：职业 `type=1` 战斗 / `2` 饲育（注释还列出 3 协调，
  当前文件仅 1/2），`lvmax=5`；每级 `<trainer lv>` 下挂 `<task type num1 num2>`：
  - 1：角色等级 `role.level >= num1`
  - 2：战力 `FightPowerOf >= num1`
  - 3：普通页（page=1）`PM_ChapterProgress::getChapterId()` 边界章节 >= `num2`，
    与 `PM_NodeTrainerProfNeed::onResetWnd` 比较一致；第一章任务 `num2=1031`
    表示清完 1001..1030 后边界进入第 1031 章（对应描述“通过普通副本30章”，
    不要求第 1031 章本身全通）
  - 4：天赋 `role.talents[num2].now_active > 0` 折算 1/0 后 >= `num1`
    （42000 恢复天赋，`num1=1`）
  - 5：拥有 `num1` 只 `num2` 星精灵；排除 `checkIsExperienceCard` 的经验卡
    type 2..9，按 `Ger.star`（缺失回退 Catalog `GerProto.star`）计数
  - 6：消耗 `num2 × num1`；先校验全部非 6 条件与全部 6 需求，再原子扣除
- `xml/item/battle_trainer`：技能 `type`、`unlocklv`（战斗职业等级门槛）、
  各目标等级 `lv` 的 `upcost`（0 级免费，1→2 起按表扣 20035）。
- `xml/item/battle_trainer_attr`：`type`/`trainerlv` 对应的 `lvmax` 与
  `value1..4/addvalue1`（客户端显示用，服务端当前只消费 `lvmax`；战斗数值后续里程碑）。

## 3. Handler 行为与状态码

服务端以 `Role::trainer_career_levels` / `trainer_skill_levels` 为唯一状态；
`info` 只返回非零项并按 key 升序。职业升级条件顺序：职业存在 → 未满级 →
任务条件 → 道具数量；任一步失败不改状态、不扣道具。

`0x40DD` 职业升级状态：

- 1 成功（后跟 `newLevel, career`）
- 2 未知职业 / 配表缺级
- 3 已达 `lvmax`
- 4 任务条件未满足
- 5 消耗道具不足

`0x4111` 解锁状态：

- 1 成功（后跟 `skill`）
- 2 未知技能
- 4 已解锁 或 战斗职业等级 `< unlocklv`

`0x410F` 技能升级状态：

- 1 成功（后跟 `skill`，服务端已 +1）
- 2 未知技能或尚未解锁
- 3 达到当前战斗职业等级的 `battle_trainer_attr.lvmax`
- 4 20035 不足（客户端只对 2/3/4 走提示，故不足用 4 而非职业升级的 5）

## 4. 持久化（schema v59）

`role_trainer_prof(role_id, kind, type, level)`，PK `(role_id,kind,type)`：

- `kind=0`：职业修为（`type` = 职业，`level` = 1..5）
- `kind=1`：战斗技能（`type` = 技能，`level` = 1..上限）

`Role::trainer_prof_dirty` 控制 `SaveTrainerProf` 在 `SaveRole` 同一事务整表
DELETE+INSERT；`LoadTrainerProf` 丢弃 kind 非 0/1、type/level 越界或重复行并标脏。
v58→v59 使用幂等 `CREATE TABLE IF NOT EXISTS`，覆盖 rewound fixture。

## 5. 验证与非目标

- `tools/vertical_slice.py`：新号空面板、非法 type 2、条件未达 4、解锁门槛 4。
- `tools/persistence_check.py` phase 85：两职业 0→1→2→3 / 满级 / 缺道具 5；
  技能解锁、重复解锁 4、职业门槛 4、升级 20035 扣除、技能不足 4、职业上限
  100 时技能上限返回 3；SIGKILL 后等级与物品保持；v58 fixture 迁移 v59。
- 暂不做：trskill 主动技能、能量核心、无双状态、破绽、暴风雪等战斗效果；
  `battle_trainer_attr` 的 value 属性暂不下发/不进战斗。
