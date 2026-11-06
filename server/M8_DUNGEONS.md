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
| | `{u8 type, u16 chapterId, u16 dungeonId, u16 dungeonCount}` |
| `u16 n2` | `n2 × u16` 满星副本 id（`addPerfectDungeonID`）|
| `u16 n3` | `n3 × PM_ChapterRewardState` `{u16 chapterId, u16 totalScore, u16 rewardState, u8 hasBossReward}` |

字段偏移已由 getter 证实：`PM_ChapterProgress::getType@+0x18`、
`getChapterId@+0x1a`、`getDungeonId@+0x1c`、`getDungeonCount@+0x1e`；
`PM_ChapterRewardState::getChapterID@+0x18`、`getTotalScore@+0x1a`、
`getRewardState@+0x1c`、`getHasBossReward@+0x1e`。

满星列表的去向也确认了：`addPerfectDungeonID @0x118afdc` 往
`PM_AbsolvedInterface+0x70` 的 `std::set<u16>` 插值，`isDungeonPerfect
@0x1187b28` 就是一次 set 查找，所以一个满星章节 = 一条 `u16`。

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

## 3. 后续切片

1. **接链**：`OnBattleChallenge` 拒绝 `need_pass` 未通关的章节（错误码要先用真机
   确认客户端弹哪句提示），并把 `activeneedlevel` 一起校验。
2. **首通奖励**：`battle_log` 已有每场记录，首通（`highest_stage` 前进的那一场）
   额外发一份章节奖励，重复打只发基础奖励；断言「同一关打两次，金币第二次不增加，
   重启后仍不重复发」。
3. **章节奖励领取**：`rewardState` 三态（不可领/可领/已领）落表，配 `cs` 命令。
4. **精英副本**：`type=1` 的章节表（`exchapter`）走同一套链路。
5. **星级送到结算页**：客户端有 `TK_NetStructFight::sc_fight_sore(SerBuffer*,
   p_reward*)`（只读一个 `u8`，像是评分），但命令号还没从跳表里解出来，目前星级
   只在副本界面可见。解出来后把 `BattleStars` 的结果发过去即可。

---

## 4. 验收

| # | 场景 | 判据 | 状态 |
|---|---|---|---|
| 1 | 新角色打开副本界面 | 只解锁第 1 章，`cs_battle_progress` 一条记录 | ✅ `vertical_slice` 第 6 步 |
| 2 | 通关第 1 章后重启 | 第 2 章解锁，首通奖励只发过一次 | 解锁 ✅（第 10 步）；首通奖励待做（§3.2） |
| 3 | 跳过第 1 章直接打第 2 章 | 服务端拒绝，客户端有提示 | 待做（§3.1） |
| 4 | 满星第 1 章 | perfect 列表出现 1001，`totalScore` 对得上，重启后仍在 | ✅ 第 10b 步 + `persistence_check` 阶段 5 |
