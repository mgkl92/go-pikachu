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

`chapterlist` 的列：`id` = 1000 + `number`（1001…1100 ↔ 1…100），全部 `type="0"`，
`activeneedpass` 指向上一章 id（`1001` 的为 `0`），`activeneedlevel` 是最低等级。

**教训**：M1 那一版 `cs_battle_progress` 发的是 `u8 状态 + 7×u16 + …`，客户端会把
状态字节的高位当 `n` 用，于是整段错位——副本界面从一开始就是坏的，只是没人打开过。

---

## 2. 切片 1（已完成）：应答按真布局

- `StageProto` 增加 `type`、`need_pass`（来自 `type` / `activeneedpass`）。
- `OnBattleProgress` 发：已通关章节 + 下一章（`frontier = highest_stage + 1`）
  的 `PM_ChapterProgress`，每章 `dungeonId = chapterId`、`dungeonCount = 1`；
  满星表与章节奖励表暂时为空。
- 断言（`tools/vertical_slice.py` 第 6、10 步）：按客户端布局解析，
  `frontier == 1001 + highest`，打完一场 `highest 0 → 1`、`frontier 1001 → 1002`。

## 3. 后续切片

1. **接链**：`OnBattleChallenge` 拒绝 `need_pass` 未通关的章节（错误码要先用真机
   确认客户端弹哪句提示），并把 `activeneedlevel` 一起校验。
2. **首通奖励**：`battle_log` 已有每场记录，首通（`highest_stage` 前进的那一场）
   额外发一份章节奖励，重复打只发基础奖励；断言：同一关打两次，金币第二次不增加，
   重启后仍不重复发。
3. **星级**：按剩余血量/回合数算 1–3 星，写进新表 `stage_clear(role_id, stage_id,
   stars)`，满星章节进 `PM_ChapterProgress` 的 perfect 列表与
   `PM_ChapterRewardState.totalScore`。
4. **章节奖励领取**：`rewardState` 三态（不可领/可领/已领）落表，配 `cs` 命令。
5. **精英副本**：`type=1` 的章节表（`exchapter`）走同一套链路。

## 4. 验收

| # | 场景 | 判据 |
|---|---|---|
| 1 | 新角色打开副本界面 | 只解锁第 1 章，`cs_battle_progress` 一条记录 |
| 2 | 通关第 1 章后重启 | 第 2 章解锁，首通奖励只发过一次 |
| 3 | 跳过第 1 章直接打第 2 章 | 服务端拒绝，客户端有提示 |
| 4 | 满星第 1 章 | perfect 列表出现 1001，`totalScore` 对得上 |
