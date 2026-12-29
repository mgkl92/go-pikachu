# M8 副本与关卡链

目标：把 `xml/chapter/chapterlist` 里那 **100 章** 真正接上——章节按
`activeneedpass` 成链解锁、星级/满星有地方存、每章的星级宝箱能领、
副本界面（`PM_AbsolvedInterface`）显示的是真实进度而不是乱码。

非目标：挂机收益、多难度重复掉落、结算页的动作流（`cs_battle_challenge` 的
status 0/1 包体，属于 M9）。

---

## 1. 客户端事实（反编译所得，勿再猜）

`sc_battle_progress`（0x27D9 的应答）解析函数：
`PM_AbsolvedInterface::sc_battle_progress @0x118b0d8`。是三段列表 + 末尾 `u8` 页提示：

| 段 | 内容 |
|---|---|
| `u16 n` | `n × PM_ChapterProgress`（**每页一条 frontier 行**） |
| | `{u8 type, u16 dungeonId, u16 chapterId, u16 dungeonCount}`（`type` 是**页 id**，见下）|
| `u16 n2` | `n2 × u16` 满星副本 id（`addPerfectDungeonID`）|
| `u16 n3` | `n3 × PM_ChapterRewardState` `{u16 chapterId, u16 totalScore, u16 rewardState, u8 hasBossReward}` |
| `u8 hint` | `1` → `setCurrentType(1)` 普通页，`2` → `setCurrentType(4)` 群岛页，其他（含 `0`）保持当前页签 |

`PM_ChapterProgress` 是**每页一个进度前沿**，不是每章一行：`chapterId` = 下一个已解锁
未通关副本所属章节，`dungeonId` = 那个副本，`dungeonCount` = 该章已通关数。
`PM_LayerDungeonUnit::toFight @0x159da64` 在胜利后比较 `progress.dungeonId <=
clickedDungeonId`，把本地 frontier 推进到 `clickedId + 1`（或下一章第一个副本），
`PM_NodeAbsolvedIland::setObject` 用 `progress.chapterId` 与章节自身 id 比较来显示
「尚未解放 / 未到达」。整页清完时服务端发 `last_dungeon_id + 1` + 末章 id，让所有节点
都走已通关分支。`reward` 列表独立按全部有星章节聚合。服务端发 `hint=0`，不覆盖玩家
当前选择的页签（`sc_battle_progress` 只跟踪客户端页签，服务端不跟踪难度页签）。

字段偏移已由 getter 证实：`PM_ChapterProgress::getType@+0x18`、
`getDungeonId@+0x1a`、`getChapterId@+0x1c`、`getDungeonCount@+0x1e`
（**注意顺序**：`dungeonId` 在前，切片 1/2 把它和 `chapterId` 写反了）；
`PM_ChapterRewardState::getChapterID@+0x18`、`getTotalScore@+0x1a`、
`getRewardState@+0x1c`、`getHasBossReward@+0x1e`。

**`type` 是页 id，不是章节表的 `type` 列**。`PM_AbsolvedConfigure` 持有 5 个
`PM_ChapterPageList`（对应 `chapterpage1..5.xml`），所有查询都用 `type - 1` 索引，
且 `queryChapterPage @0x1185040` / `getChapterPageListByType @0x1185068` 把
`type - 1 > 4` 直接当非法（返回 0）。`getChapterData @0x1184fa4` 用
`type - 1` 定位表、`getChapterProgressByType @0x11884a0` 用 `type` 过滤
`PM_ChapterProgress`，`PM_AbsolvedInterface::hasPassed @0x1188678` 固定查
`type = 1`（普通页）。章节表 `chapterlist`/`chapterlist2`/`chapterlist3` 里的
`type` 列**全是 0**，所以页 id 只能由文件决定：

| 页 id | 文件 | 章节 |
|---|---|---|
| 1 | `chapterlist` | 1001–1100（普通）|
| 2 | `chapterlist2` | 2001–2040（困难，`[困难]`）|
| 3 | `chapterpage3` | 1001–1040（与页 1 重复，客户端旧页，服务端不发）|
| 4 | `chapterlist3` | 3001–3090（群岛，`[普通]` 群岛之旅）|
| 5 | `chapterpage5` | 4001–4080（特殊副本的容器，走 elite 协议）|

切片 1–7 把章节表的 `type`（恒为 0）当页 id 发出去，客户端按
`getChapterProgressByType` 过滤时一条都匹配不上——真机上副本界面会空。切片 8
改成按文件赋页 id。

满星列表的去向也确认了：`addPerfectDungeonID @0x118afdc` 往
`PM_AbsolvedInterface+0x70` 的 `std::set<u16>` 插值，`isDungeonPerfect
@0x1187b28` 就是一次 set 查找，所以一条 `u16` 是**副本** id，不是章节 id。

**星级宝箱**（`cs_battle_star_reward`）：请求体 `{u16 chapterId, u16 box}`，
命令号 **0x27E9**（`PM_ChapterInterface::cs_battle_star_reward @0x12100d0` 写
`u8 0 + u16 0x27E9 + u16 chapterId + u16 box`；`onToGetReward @0x1965848` 是发送点，
chapterId 取 `PM_ChapterData+0x18`，box 取 `PM_NodeChapterReward+0x252`，由
`on1/2/3Click` 分别置 1/2/3）。应答 0x27EA 由当前注册的
`PM_LayerDungeonUnit::onServerMsgRecv case 0x27ea @0x159e85c` 处理（不是未挂到
0x27ea 的 `PM_ChapterInterface::sc_battle_star_reward @0x12101cc`）：`u8 status`，
`1` = 成功，后接 `u16 rewardState`（**领后完整位图**，客户端
`PM_BattleInfo::setStarRewarded` 并用它刷新宝箱图标）+ `u16 n` + `n × p_reward_info2`：

```
u8  status
u16 rewardState                                   // bit0/1/2 = box1/2/3 已领
u16 n                                             // 下面 p_reward_info2 的条数
n × p_reward_info2 {
  u32 coin, u32 roleExp, u32 gerExp, u32 gold, u32 reputation   // setter 证实顺序
  u16 itemCount, itemCount × {u16 itemTypeID, u16 itemLevel, u8 itemRank, u16 itemNum}
  u16 gerCount,  gerCount × {u16 typeID, u16 level, u16 star}
}
```

旧实现把第二个 u16 当 chapterId 回显并直接跟 `p_reward_info2`、漏了 `u16 n`——真机
客户端会把第一个 u32 的低 16 位当成行数读取。`cs_battle_info` 末尾的 `starRewarded`
也必须回持久化位图（旧硬编码 0，冷启动后宝箱图标复原）。`pItemView::read
@0x1e9cab4` 填 +0x18/+0x1a/+0x1c/+0x1e，setter 分别是 `setItemTypeID` /
`setItemLevel` / `setItemRank` / `setItemNum`——**数量是最后一个 u16**，不是第二个。
非 1 的 status 会变成文本 id `19997290 + status`。

宝箱门槛（`PM_NodeChapterReward::on1/2/3Click @0x1965a00/0x1965c78/0x1966108`，
`max = 3 × totalDungeon`，来自 `onResetWnd` 的 `totalDungeon * 3`）：

| box | 门槛 | 判定代码 |
|---|---|---|
| 1 | `max/3` = 副本数 | `score >= max/3` |
| 2 | `2*max/3` = 2×副本数 | `score >= (max/3)*2` |
| 3 | `max` = 3×副本数 | `score >= max` |

`rewardState` 是 u16 位图：bit0/1/2 = box1/2/3 已领（`on1Click` 读 bit0、
`on2Click` 读 bit1）。

**宝箱内容**：`xml/chapter/chapterpage1` 的
`<chapter><rewards><reward id="10101" type="2" value="0"/></rewards>` 定义每章有
几个箱子、按顺序给 box 编号；`xml/chapter/chapterreward` 的
`<chapterreward rewardid="10101"><reward rewardtype="1" rewardvalue="20007"
rewardnum="10000"/>…` 是内容。`rewardid = 10000 + box*100 + 章号`
（10101 = 第 1 章 box1，10310 = 第 10 章 box3）。第 1、2 章各 1 个箱子，第 3 章起
2 个，第 10 章起 3 个（共 292 个）。`rewardvalue` 里 **20007 = 金币、20008 = 钻石**
（`xml/item/item` 的 `Name`），其余是背包道具。

**章节 boss 宝箱**：`xml/chapter/boss_reward` 每章一行
`<bossreward chapterID="1001"><dungeon dungeonID="30002"><reward .../>…`，dungeon
恒为该章**最后一个副本**（1001→30002、1002→30012、1003→30023，逐章核对过）。
预览不经过服务端：`PM_LayerDungeonUnit::onBossBoxClick @0x1497fac` 直接弹
`TK_LayerRewardMore`，`PM_NodeAbsolvedIland::onBossBoxClick @0x1a2dce8` 弹
`PM_LayerBossBoxDetail`（`gui_chapter_bossbox_details.ccbi`），两者都读本地
`boss_reward` 表。领取是 `cs_battle_obtain_boss_reward`（**0x27F1**）
`{u8 type, u16 chapterId, u16 dungeonId}`，发送点
`PM_LayerDungeonUnit::onBossBoxConmmit @0x1497ef0` 和
`PM_NodeAbsolvedIland::onBossBoxCommit @0x1a2cf50`（type 取功能 303 的 `+0x24`，
chapterId/dungeonId 取 `+0x220`/`+0x224`）。应答 **0x27F2** 由
`PM_AbsolvedInterface::sc_battle_obtain_boss_reward @0x1189d6c` 以及
`PM_LayerDungeonUnit::onServerMsgRecv case 0x27f2` /
`PM_NodeAbsolvedIland::onServerMsgRecv case 0x27f2 @0x1a2d284` 解析：

```
u8  status
u8  flag                                      // status == 1 且 flag == 1 才生效
u16 chapterId
u16 dungeonId
u16 rewardRows                                // 客户端把第三个 u16 当行数
rewardRows × TK_RewardData / p_reward_info2   // 与 0x27EA 同布局
```

旧记录漏了 `u16 rewardRows` 和奖励行（回包只到 dungeonId 时客户端越界读行数）。
`status==1` 后 `sc_battle_obtain_boss_reward` 把 `PM_AbsolvedInterface+0xd0` 置 1
并与 `getNormalLastChapter()->+0x18` 比对（证明 `PM_ChapterData+0x18` 是章节 id），
两个面板都把状态写成 **5** 并重建奖励列表/飘字。

**`hasBossReward` 不是 bool，是 boss 宝箱状态码**：`PM_ChapterRewardState` 最后一
字节（`+0x1e`，getter 名 `getHasBossReward`）被
`PM_AbsolvedInterface::sc_battle_progress` 原样写进
`PM_ChapterInterface::setBossBoxState` 的 `+0x24`。两个消费者都按状态码分支
（`PM_NodeAbsolvedIland::setObject @0x1a2ec5c`、
`PM_LayerDungeonUnit::onResetWnd @0x1598e80`）：

| 值 | 含义 | 客户端行为 |
|---|---|---|
| 4 | boss 已通关、未领 | 显示可领宝箱；`onBossBoxClick` 给 `PM_LayerBossBoxDetail` 设领取回调 → 点「领取」才发 0x27F1 |
| 5 | 已领 | 宝箱变空箱/「已领取」，无领取回调，不重发 0x27F1 |
| 6 | 未通关/未就绪 | 锁定态；章节完成时 `PM_LayerDungeonUnit::onResetWnd` 会按 `complated()` 纠正为 4 |

旧实现发 `1/0` 会让岛宝箱走默认态、详情弹窗显示「已领取」且没有领取回调。

**每日次数与重置**：副本表 `maxtimes` 是每日上限（1001–1100 的 967 个副本里
873 个 30 次、94 个 10 次），`PM_BattleInfo.updateInfo` 每副本下发
`restTimes`（+0x1a，剩余次数）和 `resetTimes`（+0x1e，当日已重置次数）。
次数用光后 `sc_battle_challenge` 回 **status 2**，客户端弹
「此关卡已经达到今日的冒险上限」（`TK_NetStructFight::sc_battle_challenge
@0x1d9bfa4` 的 status 2 分支）。重置是 `cs_battle_reset_dungeon`（**0x27EB**）
`{u8 type, u16 dungeonId}`（发送点 `PM_LayerDungeonUnit::goRestDungeon
@0x1497ca0`），应答 0x27EC（`PM_ChapterInterface::sc_battle_reset_dungeon
@0x12103f8`）：`u8 status`，1 = 成功并后接 `u16` 回显，其它值 → 文本 id
`19997295 + status`。反编译里**没有重置价格表**，客户端也只显示 `resetTimes`
计数，所以价格是服务端自己定的（见切片 6）。

**特殊副本**（精英 / 宝藏 / 奇遇）不在章节链里，它们有自己的表
`xml/chapter/chapter_special.xml` 和协议家族。表头注释写明
`specialType`：1 = 精英、2 = 宝藏、3 = 奇遇；39 行，13 组（每组三种各一个），
`belongChapterID` 指向 4001–4080 这些只在 `chapterpage5` 里出现的章节。
每行字段：`ID`（11xxx/12xxx/13xxx）、`Number`、`Name`、`activeneedpass`、
`costenergy`、`maxtimes`、`coin`、`exprole`、`expgeneral`、`dropitem1/2`、
`dungeon_icon`、`dungeon_level`、`belongChapterID`、`specialType`、`specialDes`。

协议（`PM_AbsolvedInterface`，都在 0x27FE–0x2806 段）：

| 命令 | 方向 | 格式 |
|---|---|---|
| 0x27FE `cs_battle_elite` | C→S | 空体 |
| 0x2800 `sc_battle_elite` | S→C | `u16 n × PM_EliteInfo{u16 chapterID, u16 dungeonID, u8 rank, PM_RewardInfo}` |
| 0x2801 `cs_battle_elite_get` | C→S | `u16 dungeonId` |
| 0x2802 `sc_battle_elite_get` | S→C | `u8 status`（0 = 成功）+ `u16` 回显 + `PM_RewardInfo` |
| 0x2803 `cs_battle_elite_refresh` | C→S | `u16 dungeonId` |
| 0x2804 `sc_battle_elite_refresh` | S→C | `u8 status`，0 后接 `u16` 回显 + `u8 rank` |
| 0x2806 `sc_battle_elite_update` | S→C 推送 | `u8 status` + 一项 `PM_EliteInfo` |

`PM_EliteInfo` 的字段顺序由 setter 钉死：`setChapterID @0x1187564` → +0x18、
`setDungeonID @0x1187574` → +0x1a、`setRank @0x1187584` → +0x1c；
`sc_battle_elite @0x118a894` 按 +0x18/+0x1a/+0x1c 顺序读，再读一个
`PM_RewardInfo`（`PM_RewardInfo::Read @0x11e9adc`：5×u32 + `u16 n × pItemView` +
`u16 m × p_ger_view`，和 `p_reward_info2` 同形）。`sc_battle_elite_get
@0x1188b14` 只读 status / echo / 一个 `PM_RewardInfo`，后面全是 UI；
`sc_battle_elite_refresh @0x118aa68` 在 status 0 时读 echo 和 rank，
非 0 直接走提示分支。挑战仍然复用 `cs_battle_challenge`（type = `specialType`）：
`PM_LayerDoungenDetail_Essence::onFightClick @0x1479674`、`..._Adventure::onFightClick
@0x1479714` 都走它；宝藏是 `PM_LayerDoungenDetail_Treasure::onGetClick
@0x147991c` → `cs_battle_elite_get`。

刷新没有价格表也没有本地扣费（`onRefreshClick @0x147987c` 直接发 id），
刷新到底重掷什么在表里找不到，所以服务端暂时做成幂等：只回当前 rank。

**扫荡**：`cs_battle_dungeon_raids`（**0x27E6**）`{u16 dungeonId}`
（发送点 `PM_LayerDungeonUnit::onSweepClicked @0x149b06c`），应答 0x27E7
（`sc_battle_dungeon_raids @0x149b568`）：`u8 status`，`1` = 成功，后接
`u8`（每日次数扣减：客户端把它从 `TK_DungeonData.leftTime` 和
`PM_DungeonInfo.restTimes` 里减；体力由 0x2782 推送）+ `u16 n` + `n × p_reward`。
status 2–7 分别对应文案 `体力不足` / `冒险次数不足` / `该关卡没完成3星通过` /
`该关卡未解锁` / `vip等级不足` / `等级不足`（字符串地址
`0x2377000`/`0x2394f88`/`0x2394fa0`/`0x2394fc0`/`0x2394fd8`/`0x2384190`）。

`p_reward`（`PM_LayerDungeonUnit::onSetReward @0x149b2dc` 与
`TK_NetStructFight::sc_fight_reward @0x1d9ae5c` 读法一致）：

```
u32 exp
u32 coin
u16 n1, n1 × {u8, u32, u8}          // 精灵经验明细
u32 reputation
u16 n2, n2 × {u16 typeID, u16 level, u8 rank, u16 num}   // pItemView
u16 n3, n3 × {u16 typeID, u16 level, u16 star}           // p_ger_view
u32 trailer
```

扫荡要求该副本**已经 3 星通过**（status 4），扣 1 次体力与 1 次每日次数。
`p_reward` 固定有三张列表（精灵经验 / 道具 / 精灵），即使为空也要写出 `u16 0`。

**`cs_battle_challenge` 的应答包体**（0x27DF）：`u8 status` 加一个 `u16` 回显，
之后按 status 分派（`TK_NetStructFight::sc_battle_challenge @0x1d9bfa4`）：

| status | 分支 |
|---|---|
| 1 | 结算：`sc_fight_request` + `sc_fight_reward` + `sc_fight_sore`，然后 `TK_SceneGame::scene` + `pushScene` |
| 2 | 今日上限文案 |
| 3 | 充值窗口 |
| 4 | 「训练师，您还不能挑战这个关卡！」弹框 |
| 0 | **没有分支**：`x20` 保持 0，函数返回 `nullptr` |

status 0 那条路：`PM_LayerDungeonUnit::sc_battle_challenge @0x149e6d0` 把整个包体
缓存到 `+0x500`，`toFight @0x149da64` 再把它喂给
`TK_NetStructFight::sc_battle_challenge`，拿到 `nullptr` 后直接销毁缓存返回
（`0x149df30`）。所以 **status 0 客户端什么都不做**，真正开战的是 status 1。

`sc_fight_request @0x1d9bcb4` 把 buffer 转给 `structDatas @0x1d9b334`，第一个字段
是 `u16 mode`：

| mode | 后续 |
|---|---|
| 0 | `u32 count`，count 为 0 时直接读一个 `u8` 写进 `sc_fight+0x19`（结果字节），没有动作流 |
| 1 | 打一行日志后走动作流循环 |
| 其它 | 直接走动作流循环，每个动作是一个 96 字节对象（`u64` id、`u16` 动作 id、`u8` 阵营、若干 `u64`/`u8` 子字段）|

status 1 的三个子包体：

- `sc_fight_request`：`u16 mode` + 动作流。mode 0 = `u32 count` + 一个结果字节
  （写进 `sc_fight+0x19`，1 = 胜）。
- `sc_fight_reward @0x1d9ae5c`：`u16 hasReward`（低字节为 0 就整个返回）、
  `u32 exp`、`u32 coin`、`u16 n1` + n1 × `{u8, u32, u8}`（精灵经验行）、
  `u32 reputation`、`u16 n2` + n2 × pItemView、`u32` 尾字段。
- `sc_fight_sore @0x1d9b11c`：一个 `u8` 写进 `p_reward+0x24`，结算页的星级。

扫荡那条路的 `p_reward` 少了 `u16 hasReward`（外层 `u16 n` 已经在计数），但**同样
有那个 `u32` 尾字段**（`onSetReward @0x149b2dc` 的 `0x149b528`）。

另外两条命令的请求体（都在 `PM_AbsolvedInterface`）：

- `cs_battle_info @0x1189c88`（0x27DB）：`u8 type + u16 chapterId`（**不是 dungeonId**：
  `PM_ChapterInterface::onEntryClicked @0x120fe48` 取接口的 `+0x2c` 章节 id）；应答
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
被替换，下面保留当时的记录，读的时候以 §1 和切片 3 为准。切片 4 又把原计划的
「首通奖励」换成了反编译里真实存在的「星级宝箱领取」。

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
`hasBossReward = 6`（状态码，未就绪）留给后面的切片。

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
星级之和。`cs_battle_info` 按真布局重写（`restTimes` 先发副本表的 `maxtimes`；
切片 3 当时 `resetTimes` 恒 0，切片 6 已实现付费重置并读出当日次数）。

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

### 切片 4（本轮）：星级宝箱领取

**为什么不是「首通奖励」**：原计划是整章清完自动发一份章节奖励，但反编译里没有
这条路径——客户端只有 `cs_battle_star_reward`（手动点三个宝箱）和
`PM_ChapterRewardState.rewardState`（已领位图）。自动发会和客户端的宝箱按钮冲突
（玩家还能再点一次），所以改做真实机制。

**目录层**：`RewardEntry{type, value, count}` + `ChapterRewardProto{id, entries}`，
`StageProto::reward_ids` 按 chapterpage 顺序保存本章宝箱（box = 下标 + 1）。
载入 292 个箱子；chapterpage3 与 chapterpage1 的 1001–1040 重复，按首次出现去重。

**表**（schema v6）：`chapter_reward(role_id, chapter_id, claimed, updated_at,
PRIMARY KEY(role_id, chapter_id))`，`claimed` 就是发给客户端的位图。和
`dungeon_clear` 一样带脏标记，只在 `ClaimChapterReward` 后写一次。

**应答**：`cs_battle_star_reward` 校验章存在、`box <= reward_ids.size()`、
`totalScore >= box * 副本数`、bit 未置位；通过后发 20007 → `role.gold`、
20008 → `role.diamond`（同时进 `p_reward_info2` 的 `coin` / `gold` 字段）、
20006 → `role.badge`（`reputation` 字段），其余进背包并进 item 列表；道具/货币在
回包前 pre-push（`0x2975/0x277d/0x277f/0x27c3`），应答写
`u8 1 + u16 领后位图 + u16 1 + p_reward_info2`，最后 `SaveRole` 再回包。拒绝一律回
`status 2`。`cs_battle_info` 的 `starRewarded` 回
`role->ChapterRewardState(chapter_id)`，这样新开会话/冷启动也按已领状态画宝箱。

**断言**：

- `vertical_slice` 第 10d 步：清完第 1 章（6 星）后领 box1 → `status 1`、领后
  `rewardState=1`、行数 `1`、`coin=10000`、`gold=100`、`reputation=100`、
  items `[(20002,0,0,3)]` 且整帧消费完；金币 +10000、钻石 +100、徽章 +100、背包
  多出装备神石；`sc_battle_progress` 的 `rewardState` 变 1；`cs_battle_info` 的
  `starRewarded` 变 1；再领一次回 2 且金币不变；第 1 章 box2（没有这个箱子）和
  第 2 章 box1（0 星）都回 2。
- `persistence_check` 阶段 5：领奖后重启，`rewardState`、`cs_battle_info` 的
  `starRewarded`、金币、钻石、背包逐项不变，重启后再领仍回 2；阶段 6 的 v1 旧库
  升到 `user_version = 6`。

---

### 切片 5（本轮）：章节 boss 宝箱

**目录层**：`StageProto` 加 `boss_dungeon_id` + `boss_rewards`，从
`xml/chapter/boss_reward` 载入 **100 个 boss 宝箱**（1001–1100；表里另有 90 个
3xxx 精英章，chapterlist 没有，跳过）。

**表**（schema v7）：`chapter_reward` 加一列 `boss_claimed`，和星级位图共用一行；
`Role::boss_claimed` 单独一个 set（领 boss 时星级行可能还不存在，
`ClaimBossReward` 会 `try_emplace` 出这一行），脏标记沿用
`chapter_rewards_dirty`。

**应答**：`cs_battle_obtain_boss_reward` 校验章存在、`type` 与章类型一致、
`dungeonId == boss_dungeon_id`、该副本已通关、未领过；通过后发奖励
（第 1 章 = 500000 金币 + 6 件装备 + 2 组材料）、`ClaimBossReward`、
`SaveRole`，回 `status 1 + flag 1 + chapterId + dungeonId + u16 1 + 一行
p_reward_info2/TK_RewardData`；道具与货币 pre-push 先于回包。
`sc_battle_progress` 的 `hasBossReward` 发状态码：已领 5、已通关未领 4、否则 6。

**断言**：

- `vertical_slice` 第 10e 步：清完第 1 章后 boss 状态 = 4；领取 → `status/flag=1`、
  行数 1、`coin=500000`、8 个 item 行（10313–10318、20072×60、20073×60）且整帧
  消费完；金币 +500000、背包 8 组；重领、未通关的第 2 章 boss、非 boss 副本 30001
  全部回 2；领取后 boss 状态 = 5。
- `persistence_check` 阶段 5：boss 领取后重启，金币、背包、状态 5 逐项不变，重启后
  再领仍回 2；阶段 6 的 v1 旧库升到 `user_version = 7`。
- 2026-12-17 真机 A4：从章节岛 `(719,1628)` 打开 `PM_LayerBossBoxDetail`（状态 4 的
  「领取」按钮生效），点 `(490,1560)` 发真 `0x27f1 in=5B -> out=88B`，回包前
  pre-push `0x2975/0x2976/0x277d/0x277f/0x27c3`，飘金币 500000 与 8 组道具，
  宝箱变空箱、DB `boss_claimed=1`、金币 2624765→3124765；再点显示「已领取」且不
  重发 0x27F1；重启 + 冷启动后顶栏 `3.12百万 / 8982 / 1920` 与「已领取」保持。

---

### 切片 6（本轮）：每日次数与付费重置

**表**（schema v8）：`dungeon_attempt(role_id, dungeon_id, day, used, reset_times,
updated_at, PRIMARY KEY(role_id, dungeon_id))`。`day` 是本地日期 YYYYMMDD，
读的时候 `day != today` 就按 0 算（跨天不写库，下一次消耗才落新行）。

**应答**：`sc_battle_info` 的 `restTimes = maxtimes - used`（用光为 0）、
`resetTimes` = 当日重置次数。`cs_battle_challenge` 在扣能量同一处扣一次次数
（**输赢都扣**），用光回 `status 2`。`cs_battle_reset_dungeon` 校验副本与
`type`、扣 **1000 金币**（`kDungeonResetCost`，反编译没有价格表，MVP 定价，
真机确认后再改）、`used = 0`、`reset_times + 1`，回 `status 1 + 回显`；
金币不足 / 未知副本 / type 不符回 `status 2`。

**断言**：

- `vertical_slice` 第 10f 步：清完第 1 章后两只副本各 `restTimes = 29`；
  重置 30001 → `status 1`、金币 -1000、`restTimes = 30`、`resetTimes = 1`；
  未知副本 65535 和 type=1 的重置都回 2 且不扣钱。
- `persistence_check` 阶段 5b：`dungeon_attempt` 记到 `used = 1`；把 `used` 改成
  30 重启 → 挑战回 `status 2`、`restTimes = 0`；重置 → 金币 -1000、`restTimes = 30`；
  重启后仍是 30；把 `day` 改成旧日期再重启 → 次数自动回满。

---

### 切片 7（本轮）：特殊副本目录与列表

**表**：`chapter_special.xml` 的 39 行全部载入成 `SpecialDungeonProto`，
`Catalog::FindSpecialDungeon` / `special_dungeons()`；载入日志变成
`39 special dungeons`。这些副本**不进**章节链（没有 `chapter_<id>` 文件、
`chapterlist` 里也没有 4xxx 行），所以 `highest_stage` 和 `sc_battle_progress`
都不受影响。

**协议**：新增 `cs_battle_elite`（0x27FE → 0x2800）、`cs_battle_elite_get`
（0x2801 → 0x2802）、`cs_battle_elite_refresh`（0x2803 → 0x2804）三条。列表里
`rank` = `dungeon_clear` 里该副本的星级，`PM_RewardInfo` 的预览 =
`coin` / `exprole` / `expgeneral` + `dropitem1/2` 各 1 个（金币和声望列不存在，
发 0）。

**挑战**：`cs_battle_challenge` 先查章节副本，查不到再查特殊副本；特殊副本只校验
`type == specialType` 和 `activeneedpass`（都是 0），跳过章节等级门槛，能量 /
每日次数 / 结算 / `dungeon_clear` 全部复用同一条路径，敌人同样取
`dungeon_icon` + `dungeon_level`（`MakeEnemy` 新增按 type/level 的重载）。
输赢都扣次数，星级照旧按剩余血量。

**断言**：`vertical_slice` 第 10g 步 11 条——列表 39 项、首项
`(4001, 11001, 0)`、预览 `(12, 12, 0, 0, 0)` + 两个掉落、三类同属 4001、
`get` 回显、未知副本回 1、`refresh` 回当前 rank、挑战扣 1 能量且 rank 变 ≥1、
`refresh` 跟随新 rank、type 0/2 都被拒。`persistence_check` 阶段 5b 加 3 条：
列表里 11001 rank 0、通关后 rank ≥ 1、重启后 rank 仍在。

---

### 切片 8（本轮）：困难页与群岛页

**表**：`LoadFrom` 依次读 `chapterlist`（页 1）、`chapterlist2`（页 2）、
`chapterlist3`（页 4），`StageProto::page` 记页 id；载入日志变成
`230 chapters, 2267 dungeons`（967 + 400 + 900），星级宝箱
`292 + 120 + 270 = 682`、boss 宝箱 `190`（`boss_reward` 里 2xxx/3xxx 的行现在
也能命中）。4xxx 没有 chapterlist，不进章节链。

**协议**：`sc_battle_progress` 的 `PM_ChapterProgress.type`、`cs_battle_info` 的
请求/应答 `type`、`cs_battle_challenge` 的 `type`、`cs_battle_obtain_boss_reward`
的 `type` 全部改成页 id（普通 = 1）。`OnBattleProgress` 的前沿从"全局一个"
改成"每页一个"：三个页各自从第 1 章起步（`chapterlist2` 的 2001 的
`activeneedpass` 是 0），全局前沿会让困难/群岛页在普通页清完前一直空着。
`highest_stage` 只在页 1 前进，因为 2xxx/3xxx 的 `number` 也从 1 开始。

**断言**：`vertical_slice` 第 10h 步 7 条——困难页 `cs_battle_info(2, 2001)`
回 2001 的 10 个副本、困难/群岛副本都能挑战、`sc_battle_progress` 里
`(2, 10001, 2001, 1)` 与 `(4, 33001, 3001, 1)` 各占一行、`highest_stage` 不动、
各扣 1 能量、困难副本拒绝页 1 的 type。

---

### 切片 9（本轮）：扫荡

**协议**：新增 `cs_battle_dungeon_raids`（0x27E6 → 0x27E7）。校验顺序按客户端的
文案表排：副本不存在 → 5（未解锁）、星级 < 3 → 4（没完成 3 星）、每日次数用光
→ 3、体力不足 → 2。通过后扣 1 次体力与 1 次次数，按副本的 `exprole` / `coin`
发角色经验与金币（首发精灵也拿同样经验），回 `u8 1 + u8 次数扣减(1) + u16 1 +
p_reward{exp, coin, 0, 0, 0, 0, trailer}`（三张列表都为空）。扫荡不写
`dungeon_clear`（星级不会因为扫荡变化）。金币与体力在回包前以 0x277D/0x277F/0x27C3/
0x2782 pre-push，面板/顶栏当场刷新。

**断言**：`vertical_slice` 第 10i 步 5 条——3 星副本扫荡成功、金币与体力按应答
变化、次数从 30 掉到 29、没 3 星的副本回 4、未知副本回 5。

---

### 切片 11（本轮）：结算包体

切片 10 把 status 0 的包体对齐了 `structDatas`，但 status 0 在
`TK_NetStructFight::sc_battle_challenge` 里**没有分支**，客户端拿到 `nullptr`
就把缓存丢掉了。真正开战的是 status 1：

```
u8  1                    // kBattleStatusSettle
u16 dungeonId            // 回显
u16 mode = 0             // sc_fight_request：无动作流
u32 count = 0
u8  win
u16 1                    // sc_fight_reward：有奖励
u32 exp
u32 coin
u16 0                    // 精灵经验行
u32 0                    // reputation
u16 0                    // 道具行
u16 0                    // 精灵行
u32 0                    // p_reward 尾字段
u8  stars                // sc_fight_sore：星级
u32 dungeonId, u64 seed, u32 exp, u32 gold, u16 n, n × log   // 遥测
```

客户端拿到 status 1 后走 `TK_SceneGame::scene(sc_fight, p_reward, u16, char*,
bool)` + `pushScene`：mode 0 的空动作流意味着「没有回放动作」，结算页直接出奖励。

顺带修一个真 bug：扫荡的 `p_reward` 少了结尾那个 `u32`（`onSetReward`
`0x149b528` 会读它），客户端会越界读 4 字节。

`vertical_slice` 的 `challenge()` 改按 status 1 解析，新增一条星级断言（80 条）；
`persistence_check` 里两处 `status == 0` 改成 `== 1`（46 条）。

### 切片 10：战斗包体改成真实动作流格式

切片 3 起 status 0 后面跟的是一段自造的 MVP 包体（`u32 dungeonId, u64 seed,
u8 win, u32 exp, u32 gold, u16 n, ...`），客户端按 `structDatas` 解析时从
`u16 mode` 开始读，第一个 `u16` 拿到的是 `dungeonId` 的低 16 位，后面全错位。
现在改成：

```
u8  status = 0
u16 dungeonId            // 回显，客户端读而不用
u16 mode = 0             // structDatas：没有动作流
u32 count = 0
u8  win                  // 写进 sc_fight+0x19
u32 dungeonId, u64 seed, u32 exp, u32 gold, u16 n, n × log   // 服务端遥测，客户端不读
```

`vertical_slice` 新增一个 `challenge()` 解析器（按 `structDatas` 的 mode 0 路径
读），所有挑战断言改用它，并新增一条“空动作流”断言（`mode == 0`、
`count == 0`）。79 条断言全绿。

---

## 3. 后续切片

1. **特殊副本的刷新语义**：`cs_battle_elite_refresh` 目前是幂等的，只回当前
   rank；刷新该重掷什么（怪物？奖励？是否花钻石）表里没有，需要真机或更多反编译。
2. **`sc_battle_elite_update`（0x2806）**：挑战/刷新后客户端可能需要这条推送来
   更新单张卡片，现在没发（客户端会重新拉列表）。
3. **`cs_battle_get_boss_reward_info`（0x27F3）**：反编译里找不到调用点，
   应答 0x27F4 的解析函数也没导出；客户端预览走本地表，所以暂时留 stub。
4. **重置价格**：现在是服务端自定的 1000 金币，真机上看到确认框文案后对齐。
5. **星级送到结算页**：客户端有 `TK_NetStructFight::sc_fight_sore(SerBuffer*,
   p_reward*)`（只读一个 `u8`，像是评分），但命令号还没从跳表里解出来，目前星级
   只在副本界面可见。解出来后把 `BattleStars` 的结果发过去即可。
6. **动作流**：`structDatas` 的 mode 0 路径（空动作流）已经对上格式，但正常战斗
   需要 mode 非 0 的动作序列（96 字节一个动作：`u64` uid、`u16` 动作 id、`u8` 阵营、
   `u64` ×4、`i32` ×2、`u8` ×3、`u64`、`u32` ×2），动作 id 0 还是「组合动作」
   （`+0x10` 的 8 个字节各是一个子动作 id），这是 M9 的主体。
7. **真机验证结算页**：mode 0 的空动作流是否让 `TK_SceneGame` 正常结算。

---

## 4. 验收

| # | 场景 | 判据 | 状态 |
|---|---|---|---|
| 1 | 新角色打开副本界面 | 只解锁第 1 章，`cs_battle_progress` 一条记录 | ✅ 第 6 步 |
| 2 | 通关第 1 章后重启 | 第 2 章解锁 | ✅ 第 10c 步 |
| 3 | 跳过前置直接打后面的副本 | 服务端回 `status 4`，客户端弹「还不能挑战」 | ✅ 第 6b 步（真机提示未看） |
| 4 | 满星第 1 章 | perfect 列表出现 30001/30002，`totalScore` 对得上，重启后仍在 | ✅ 第 10b/10c 步 + `persistence_check` 阶段 5 |
| 5 | 章节链跨章 | 清完 1001 后 1002 作为下一章出现 | ✅ 第 10c 步 |
| 6 | 领星级宝箱 | 金币/钻石/背包道具到账，`rewardState` 变位，重领与条件不足都拒绝 | ✅ 第 10d 步 + 阶段 5 + 2026-12-17 真机 A3 |
| 7 | 领章节 boss 宝箱 | boss 状态 4→5，500000 金币与 8 组道具到账，重领拒绝，0x27F2 带奖励行 | ✅ 第 10e 步 + 阶段 5 + 2026-12-17 真机 A4 |
| 8 | 每日次数用光 | 挑战回 `status 2`、`restTimes = 0`；重置后回满、跨天自动回满 | ✅ 第 10f 步 + 阶段 5b |
| 9 | 特殊副本列表 | 39 项、预览奖励对得上、`get`/`refresh` 回显、挑战记 rank、重启后仍在 | ✅ 第 10g 步 + 阶段 5b |
| 10 | 困难页与群岛页 | 三页各有一条进度行、都能挑战、`highest_stage` 只跟普通页 | ✅ 第 10h 步 |
| 11 | 扫荡 | 3 星副本扫荡扣体力/次数并给奖励，没 3 星回 4，未知副本回 5 | ✅ 第 10i 步 |
| 12 | 战斗包体 | status 0 后是 `structDatas` 真实动作流（2 单位 + 回合/攻击/受击动作） | ✅ 第 8 步 + 2026-12-17 真机 A6 |
| 13 | 结算包体 | status 1 + `sc_fight_request`(真实动作流) + `sc_fight_reward` + `sc_fight_sore`，星级随包发；结算页伤害排名 288 (100.0%) | ✅ 第 8 步 + 2026-12-17 真机 A6 |

---

## 5. 真机不可达（2026-11-09，重要）

M8 的协议全部实现并有断言，但这台客户端（`fix28` = `fix12` + `--m6/--m6b/--m10`）
**没有进入副本 UI 的入口**，所以第 1–13 项都停在「协议级断言」，不是漏验：

- `xml/functions` 的 page「下放功能按钮」里 `type="303" name="冒险"`（就是
  `PM_AbsolvedInterface` / `PM_ChapterInterface` 的入口）的
  `enable/select/disable/activateccbi` **四个属性全是空串**。
- `PM_LayerCommand::initFunctions @0x13fe9f0` 把这个 type 绑到底栏中间那个成员
  `+0x1d8`；该节点是空 `CCNode`（size 0、无子节点、无贴图、无监听器），
  点它服务端零包、logcat 零输出。
- 直接 `PM_FunctionManager::goFunction(303, nullptr)` 在客户端里 abort。
- `PM_AbsolvedEntranceWnd` / `PM_LayerAbsolvedIland` 的 ccbi **不在 APK 里**
  （`unzip -l | grep -i absolved` 为空）；`gui_main_chapter*.ccbi` 属于
  `PM_ChapterInterface`，得先进 iland 才看得到。

⇒ 「副本 / 星级宝箱 / 章节宝箱 / 扫荡」这四项在真机上无法验收；要真机继续只能
接 campaign（`cs_xbattle_info` / `cs_xbattle_challenge` / `cs_xbattle_raid`，
`PM_CampaignManager`，function type 也是 303），或改客户端补入口（风险高）。
证据细节见 `NEXT_STEP.md` 2026-11-09「副本流程走不通」。

### 2026-12-17 原生 arm64：章节链与真战斗走通

- **`cs_battle_info` 请求第二字段是章节 id，不是副本 id**：
  `PM_ChapterInterface::onEntryClicked @0x120fe48` 取接口 `+0x2c`（章节 id）发给
  `PM_AbsolvedInterface::cs_battle_info @0x1189c88`，`PM_ChapterInterface::sc_battle_info
  @0x120fc2c` 再用应答首字节对比请求的 `type`。旧服务端把它当 dungeonId，真机发
  `(type=1, chapterId=1001)` 时查不到副本、只回 10 字节空章，`PM_LayerDungeonUnit`
  建不出来。`World::OnBattleInfo` 已改成 `FindStage(chapter_id)`；vs 与 persistence 的
  `battle_info_rest` 改传章节 id（1001 / 硬页 2001）。
- **入口仍不可点，但原 UI 可达**：fix28 把 `PM_AbsolvedInterface::allowShow` 补丁成
  false，主城 303 节点仍是空节点。`tools/frida_open_chapter.py` 用
  `queryFunctionByType(303)` + `PM_AbsolvedInterface::createFunctionDialog @0x1187770`
  把 `PM_LayerAbsolvedIland` 挂上场景；原生 arm64 正常渲染三页章节岛（截图
  `artifacts/chapter_island_map_20261217.png`）。
- **完整 L2 读数**：点绿色岛（540,1550）→ `0x27db in=3B out=24B` →
  `PM_LayerDungeonUnit`（阿柏蛇/果然翁各 30/30，底部 ★6/6）；`--close` 摘掉注入层后
  成 `artifacts/chapter_dungeon_list_20261217.png`。点阿柏蛇（660,1480）开详情
  （推荐等级1、消耗体力1、通关金币12/经验12、每天剩余挑战30/30、扫荡/决斗），点
  决斗（744,1476）→ `0x27de in=3B out=271B`（`[world] battle role=1 dungeon=30001
  chapter=1001 win=1 stars=3 exp=12 gold=12 rounds=2`）→ 真实战斗场景（第1回合
  阿柏蛇 vs 妙蛙种子）→ 胜利结算（3星、训练师经验12、金币12）→ 确定（317,1607）
  回地图：体力 120→119、阿柏蛇 30/30→29/30，无 SIGSEGV。截图
  `artifacts/chapter_battle_victory_20261217.png`。
- **星级宝箱真机闭环（2026-12-17 A3）**：`PM_LayerDungeonUnit` 底部
  `PM_NodeChapterReward` 宝箱 `(969,2063)` 出原预览「6星关卡宝箱」（金币*10.00千 /
  徽章*100 / 钻石*100 / 装备神石*3），点「领取」左半 `(440,1381)` 发 `0x27e9` →
  `0x27ea out=36B`，回包前 pre-push `0x2975 out=48B` / `0x277d` / `0x277f` / `0x27c3`；
  屏幕依次飘四条获得提示、宝箱图标当场变灰空箱、顶栏钻石 8882→8982；再点宝箱按钮为
  禁用「已领取」且不重发请求。修复了 0x27EA 漏 rewardState/行数、`cs_battle_info`
  硬编码 `starRewarded=0` 两个帧缺陷。重启服务端 + 冷启动后宝箱仍空箱、点开仍
  「已领取」；截图 `artifacts/star_box_preview_20261217.png` /
  `star_box_claimed_20261217.png` / `star_box_claimed_again_20261217.png` /
  `star_box_after_restart_20261217.png`。
- **章节 Boss 宝箱真机闭环（2026-12-17 A4）**：章节岛 `PM_NodeAbsolvedIland` 的
  宝箱节点 `(719,1628)` 打开原 `PM_LayerBossBoxDetail`（Boss 果然翁 7★，奖励
  金币 500.00千 + 6 件牧神装备 + 木材/石头×60）；状态修复为 4 后按钮为「领取」，
  点 `(490,1560)` 走真 `0x27f1 in=5B -> out=88B`。回包前 pre-push
  `0x2975/0x2976/0x277d/0x277f/0x27c3`；弹「获得金币*500000」等 9 行提示、宝箱
  变空箱；DB `chapter_reward(1,1001,claimed=1,boss_claimed=1)`、role gold
  2624765→3124765、item 10313–10318 各 1 / 20072 10000→10060 / 20073 0→60。
  再点只出「已领取」且不重发 0x27F1；服务端重启 + 冷启动后顶栏
  `3.12百万 / 8982` 且点开仍「已领取」（`0x27d9 out=165B` 带状态 5）。截图
  `artifacts/boss_box_island_20261217.png` / `boss_box_detail_20261217.png` /
  `boss_box_claimed_popup_20261217.png` / `boss_box_claimed_detail_20261217.png` /
  `boss_box_after_restart_20261217.png` / `boss_box_after_restart_main_20261217.png`。
  （注入岛层 z=100 盖住客户端 z=2 的详情层，用 frida `CCNode::setZOrder` 把岛层
  降到 1 后才可见，细节见 HANDOFF §8。）
- **真战斗动作流与伤害排名（2026-12-17 A6）**：`WriteStructDatas` 改为真实动作流：
  structDatas 2 个单位（我方 `slot=1`、敌方 `slot=0xFF`，末尾 u64 `+0x40` 填双方
  真实总伤害，`+0x48 harm=0` 保平安），再按 `BattleResult.log` 写回合标记 `10`、
  攻击 `21`、受击 `51`（负 HP delta 走 `+0x20` 有符号变长，致命时 flags `0x30`）
  和结算 `win`。真机从章节地图打 30001：第 1/2 回合逐动作播放、攻击与受击特效、
  HP 条与结算 `妙蛙种子 288 (100.0%)` 一致，无 SIGSEGV/SIGABRT；截图
  `artifacts/a6_fight_round1_20261217.png` / `a6_fight_action_20261217.png` /
  `a6_result_rank_20261217.png`。
- **下一章解锁与切页（2026-12-18 A5）**：`sc_battle_progress` 改为每页一行 frontier +
  末尾 `u8` 页提示，修掉旧实现每章一行、下一章 `dungeonId=0` 导致章节岛不刷新/点不进的
  问题。真机重置 role 后从原副本界面打通 30001/30002，章节岛即刻显示第1章 6/6、第2章
  0/6、第3章尚未解放；困难页签显示困难第1章 0/30、第2章未解放，切回普通保持；点第2章
  进入自己的双副本层（`cs_battle_info(1,1002)`）。服务端重启 + 冷启动后仍保持；恢复验收
  前 db 后章节岛显示第5/6章 24/24、第7章 0/30、第8章未解放。截图见
  `artifacts/a5_*_20261218.png`，日志见 `NEXT_STEP.md` 2026-12-18 A5 条目。
- **主城「冒险」原入口（2026-12-18 A7）**：`PM_AbsolvedInterface::allowShow` 恢复原版
  返回 true（`patch_client_loading.py` 删掉旧的 `allowShow->false` 补丁），
  `PM_LayerCommand::initFunctions` 的 `bindEntry2Target(303, +0x1d8)` 真正调用
  `createEntryDialog`，主城底栏中间挂上 `PM_AbsolvedEntranceWnd`（`obj_function_entrance1_1/2.ccbi`）。
  真机冷启动（`M5 PASS`）后原按钮 `(540,2119)` 出现：点击直接打开原
  `PM_LayerAbsolvedIland` → 点第7章 `(540,488)` 发 `cs_battle_info` 进入原
  `PM_LayerDungeonUnit`（绿毛虫等 30 节点）→ 点首个副本打开原
  `PM_LayerDoungenDetail`（推荐等级16/消耗体力1/挑战扫荡决斗），可逐级返回主城，
  DB 未改动。截图 `artifacts/a7_*_20261218.png`；日志见 `NEXT_STEP.md` 2026-12-18 A7
  条目。`tools/frida_open_chapter.py` 仅作为后续调试辅助。
- **仍假的部分**：图鉴入口/宝典推送见 A8/A9；`cs_battle_get_boss_reward_info`
  （0x27F3）仍无调用点；章节扫荡、星级宝箱、Boss 宝箱、下一章解锁与主城冒险入口已由
  2026-12-17/18 A2/A3/A4/A5/A7 真机验收补齐（见 `ARM64_CHECKLIST.md` 与
  `NEXT_STEP.md`）。
