# M8 副本与关卡链

目标：把 `xml/chapter/chapterlist` 里那 **100 章** 真正接上——章节按
`activeneedpass` 成链解锁、每章有首通奖励、星级/满星有地方存、
副本界面（`PM_AbsolvedInterface`）显示的是真实进度而不是乱码。

非目标：精英副本（`type=1`）、扫荡/挂机、多难度重复掉落。

---

## 1. 客户端事实（反编译所得，勿再猜）

`sc_battle_progress`（0x27D9 的应答）解析函数：
`PM_AbsolvedInterface::sc_battle_progress @0x118b0d8`。**没有状态字节**，是三段列表：

| 段 | 内容 |
|---|---|
| `u16 n` | `n × PM_ChapterProgress` |
| | `{u8 type, u16 dungeonId, u16 chapterId, u16 dungeonCount}` |
| `u16 n2` | `n2 × u16` 满星副本 id（`addPerfectDungeonID`）|
| `u16 n3` | `n3 × PM_ChapterRewardState` `{u16 chapterId, u16 totalScore, u16 rewardState, u8 hasBossReward}` |

字段偏移已由 getter 证实：`PM_ChapterProgress::getType@+0x18`、
`getDungeonId@+0x1a`、`getChapterId@+0x1c`、`getDungeonCount@+0x1e`
（**注意顺序**：`dungeonId` 在前，切片 1/2 把它和 `chapterId` 写反了）；
`PM_ChapterRewardState::getChapterID@+0x18`、`getTotalScore@+0x1a`、
`getRewardState@+0x1c`、`getHasBossReward@+0x1e`。

满星列表的去向也确认了：`addPerfectDungeonID @0x118afdc` 往
`PM_AbsolvedInterface+0x70` 的 `std::set<u16>` 插值，`isDungeonPerfect
@0x1187b28` 就是一次 set 查找，所以一条 `u16` 是**副本** id，不是章节 id。

另外两条命令的请求体（都在 `PM_AbsolvedInterface`）：

- `cs_battle_info @0x1189c88`（0x27DB）：`u8 type + u16 dungeonId`；应答
  `PM_BattleInfo::read @0x1bca220` 是 `u8 type, u16 chapterId`，再
  `updateInfo`：`u8 perfect, u16 n × PM_DungeonInfo{u16 dungeonID, u16 restTimes,
  u8 bestScore, u16 resetTimes}, u16 totalDungeon, u16 starRewarded`。
- `cs_battle_challenge @0x1189e50`（0x27DE）：`u8 type + u16 dungeonId`（**不是 u32**）。
  应答 `TK_NetStructFight::sc_battle_challenge @0x1d9bfa4` 先读 `u8 status`：
  `1` = 已结算战斗+奖励、`2` = 今日上限提示、`3` = 充值弹窗、
  `4` = 「训练师，您还不能挑战这个关卡！」、`0` = 进战斗场景。

`chapterlist` 的列：`id` = 1000 + `number`（1001…1100 ↔ 1…100），全部 `type="0"`，
`activeneedpass` 指向上一章 id（`1001` 的为 `0`），`activeneedlevel` 是最低等级。

**每章下面还有副本表**：`xml/chapter/chapter_<章 id>` 里是 `<Dungeon>` 行
（`ID`、`Name`、`activeneedpass`、`costenergy`、`coin`、`exprole`、
`dungeon_icon`、`dungeon_level` …）。`dungeon_icon` 是 `general` 的
`gertypeid`（1001–1100 的 967 行里 953 行满足「该 id 的 gername == 副本
Name」，其余是 `猛毒瓦斯1` 这类截断名），`dungeon_level` 是敌人等级。

**教训**：M1 那一版 `cs_battle_progress` 发的是 `u8 状态 + 7×u16 + …`，客户端会把
状态字节的高位当 `n` 用，于是整段错位——副本界面从一开始就是坏的，只是没人打开过。

---

## 2. 已完成

切片 1、2 的字段顺序、`stage_clear` 和「一个章节 = 一个副本」的假设都已在切片 3
被替换，下面保留当时的记录，读的时候以 §1 和切片 3 为准。

### 切片 1（`b4808c3`）：应答按真布局

- `StageProto` 增加 `type`、`need_pass`（来自 `type` / `activeneedpass`）。
- `OnBattleProgress` 发：已通关章节 + 下一章（`frontier = highest_stage + 1`）
  的 `PM_ChapterProgress`，每章 `dungeonId = chapterId`、`dungeonCount = 1`；
  满星表与章节奖励表暂时为空。
- 断言（`tools/vertical_slice.py` 第 6、10 步）：按客户端布局解析，
  `frontier == 1001 + highest`，打完一场 `highest 0 → 1`、`frontier 1001 → 1002`。

### 切片 2（`6990667`）：星级 + 满星表

**星级规则**（`BattleStars`，`src/battle.cpp`）：输 = 0 星；赢按队伍剩余血量比例，
`≥80%` 三星、`≥40%` 两星、其余一星。回合数只落库（`best_rounds`）不参与判定——
反编译没找到真实公式，血量是结算页上玩家看得见、断言也抓得住的那个量。

**表**（schema v4）：`stage_clear(role_id, stage_id, stars, best_rounds,
updated_at, PRIMARY KEY(role_id, stage_id))`。只有**变好**才覆盖（
`Role::RecordStageClear` 在 `stars <= 旧值` 时直接返回），重打一次低星不会抹掉满星。

**应答**：`perfect` 列表 = 三星章节 id；`PM_ChapterRewardState` 只发
`stars > 0` 的章节，`totalScore = stars`（本章只有 1 个副本），`rewardState = 0`、
`hasBossReward = 0` 留给后面的切片。

**敌人改成副本表里的那只**：原来 `MakeEnemy` 固定用 `5020`（玩家自己的初始精灵），
于是第 1 章是「同种同级对打」，玩家剩 30% 血，永远拿不到三星。现在取该章第一个
`<Dungeon>` 的 `dungeon_icon` / `dungeon_level`：第 1 章变成 `阿柏蛇 lv1`
（hp 288 / atk 13），初始精灵剩 `985/986` 血 → 三星。没有副本表的章节回退到旧逻辑。

**本轮顺带修掉的两个真 bug**：

- `ParseXmlRows` 不认 `ID = "30001"` 这种 `=` 前带空格的写法（名字被解析成空串），
  也不排除 `<Dungeons>` 这个前缀相同的容器标签——两条都会让副本表读成空行。
- `ResolveBattle` 的伤害是 `base + roll - mitigation` 的无符号减法：低攻敌人
  （阿柏蛇 atk 13、mitigation 24）会下溢成 `4294967278`，一击秒掉玩家。改成有符号
  计算后夹到最小 1。

**断言**（都跑过、同一 db 连跑两遍）：

- `vertical_slice.py`：`stage_clear stars (chapter 1 is a clean 3-star clear)` ——
  `win`、按血量算出 `stars == 3`、`perfect == [1001]`、
  `rewards == [(1001, 3, 0, 0)]`。
- `persistence_check.py` 阶段 5：直接查库 `stage_clear` 是 `(3, 2)`；重启后
  `stage_clear`、`perfect`、`rewards` 逐项不变；阶段 8 重打一次后星级不回退；
  阶段 6 的 v1 旧库升到 `user_version = 4`。

---

### 切片 3（本轮）：以副本为单位的接链

**目录层**：新增 `DungeonProto`（`id / chapter_id / number / name / need_pass /
energy_cost / reward_exp / reward_gold / enemy_type_id / enemy_level / max_times`），
`Catalog` 提供 `dungeons()`、`FindDungeon()`、`DungeonsOfChapter()`；`StageProto`
只留章节字段。967 个副本全部载入。

**接链**：`DungeonUnlocked(dungeon) = need_pass == 0 || DungeonStars(need_pass) > 0`。
副本表的 `activeneedpass` 本来就跨章（`30011` 需要 `30002`，即第 2 章第一关需要
第 1 章最后一关），所以这一条规则同时接住「副本→副本」和「章→章」。

**校验**（`OnBattleChallenge`）：先查 `chapter->need_level`（`activeneedlevel`）和
`DungeonUnlocked`，拒绝回 `u8 4`；能量不足回 `u8 3`；可以打回 `u8 0`。
拒绝路径不扣能量、不写库。能量消耗改成副本的 `costenergy`（第 1 章 = 1），
不再固定 `kEnergyPerBattle = 6`。

**表**（schema v5）：`stage_clear` 换成 `dungeon_clear(role_id, dungeon_id, stars,
best_rounds, updated_at)`。迁移链保留 v4 建 `stage_clear`、v5 `DROP` 后重建，
v1 旧库照样一路升到 `user_version = 5`。

**`highest_stage` 改成「已通关的章数」**：只有整章所有副本都清掉才前进（就是角色
快照里的 `stage` 字段）；章节链本身只读 `dungeon_clear`，不再依赖它。

**应答**：`sc_battle_progress` 每行 `dungeonId` = 本章最后一个已通关副本、
`dungeonCount` = 已通关副本数；perfect = 三星**副本** id；`totalScore` = 本章副本
星级之和。`cs_battle_info` 按真布局重写（`restTimes` 先发副本表的 `maxtimes`，
`resetTimes` 恒 0，重置还没做）。

**断言**（`vertical_slice` 同 db 连跑两遍全绿，34 条）：

- 新角色 progress 只有 `[(0, 0, 1001, 0)]`。
- 没通关 30001 时打 30002、没通关 30002 时打 30011 都回 `status 4`，且能量不变。
- 打 30001：能量 -1，progress `[(0, 30001, 1001, 1)]`、perfect `[30001]`、
  rewards `[(1001, 3, 0, 0)]`。
- 打 30002：progress `[(0, 30002, 1001, 2), (0, 0, 1002, 0)]`、
  perfect `[30001, 30002]`、`totalScore = 6`；`cs_battle_info` 两只副本
  `bestScore = 3`、`perfect = 1`。
- `persistence_check` 阶段 5：两场清完第 1 章，`dungeon_clear = [(3, 2), (3, 2)]`、
  `stage 0 → 1`，重启后逐项不变；阶段 8 重打 30001 星级不回退。

---

## 3. 后续切片

1. **首通奖励**：首通（整章第一次清完的那一场）额外发一份章节奖励，重复打只发
   基础奖励；断言「同一关打两次，金币第二次不增加，重启后仍不重复发」。
2. **章节奖励领取**：`rewardState` 三态（不可领/可领/已领）落表，配 `cs` 命令。
3. **精英副本**：`type=1` 的章节表（`exchapter`）走同一套链路。
4. **每日次数**：`restTimes` / `resetTimes` 现在只是把 `maxtimes` 原样发回，
   `cs_battle_reset_dungeon`（0x27EB）也还没接；要做就得按天记每副本的已打次数。
5. **星级送到结算页**：客户端有 `TK_NetStructFight::sc_fight_sore(SerBuffer*,
   p_reward*)`（只读一个 `u8`，像是评分），但命令号还没从跳表里解出来，目前星级
   只在副本界面可见。解出来后把 `BattleStars` 的结果发过去即可。
6. **战斗包体**：`cs_battle_challenge` 的 `status 0` 之后那段 `structDatas` 仍是
   MVP 占位（客户端按动作流解析），属于动作流那个里程碑。

---

## 4. 验收

| # | 场景 | 判据 | 状态 |
|---|---|---|---|
| 1 | 新角色打开副本界面 | 只解锁第 1 章，`cs_battle_progress` 一条记录 | ✅ 第 6 步 |
| 2 | 通关第 1 章后重启 | 第 2 章解锁，首通奖励只发过一次 | 解锁 ✅（第 10c 步）；首通奖励待做（§3.1） |
| 3 | 跳过前置直接打后面的副本 | 服务端回 `status 4`，客户端弹「还不能挑战」 | ✅ 第 6b 步（真机提示未看） |
| 4 | 满星第 1 章 | perfect 列表出现 30001/30002，`totalScore` 对得上，重启后仍在 | ✅ 第 10b/10c 步 + `persistence_check` 阶段 5 |
| 5 | 章节链跨章 | 清完 1001 后 1002 作为下一章出现 | ✅ 第 10c 步 |
