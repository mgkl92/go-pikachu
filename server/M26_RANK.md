# M26 飞机赛季排行榜（L2：客户端自己的 `PM_LayerKarosRank`）

> 状态：2026-11-15 收口。`cs_carlos_rank_list 0x3a01` → `0x3a02` 落地，原面板在
> 活着的客户端里画出来：`本赛历 / 上赛历` 两个页签、`排名：1 / 积分：1143`、
> 自己的头像/区服/飞机、底部常驻自己那行，`上赛历` 走客户端自己的
> 「没有上个赛季的数据哦！」空态。截图
> `artifacts/karos_rank_20261115.png`、`artifacts/karos_rank_last_season_20261115.png`。

## 1. 为什么是这一张「排行榜」

批 5 的跟踪表里 `排行榜` 一直只有一个词，没有规格。先把「本 APK 有没有一个全局
排行榜面板」查清（结论：**没有**），再选一个**原 UI 里真实存在、且入口可达**的榜：

* 主城 CCB `gui_main_castle.ccbi` 里带 `rank` 的选择器只有
  `onBreakUpRankListClick`（神兽放生榜 `PM_LayerBreakUpRank`，走
  `cs_alphaGer_breakRankTop`），没有「排行榜 / 名人堂」节点；
  `xml/functions` 的 82 个主城功能也没有一项是排行。
* 这个客户端是**每个系统各带一张榜**：宝典跨服榜（已做，`M20` §4.1）、
  竞技场 5 行（`0x2A32`，已做）、世界BOSS 当前排名（`0x3082/0x308B`，已做）、
  飞机赛季榜（本轮）、殿堂/排位赛/8 人赛各自的榜（都要先逆整族命令）。
  逐个 grep 了 40 张 `*_rank*.ccbi`，没有「全局角色榜」的公用面板
  （`gui_toptenz` 只被神殿祈祷与国王宝藏用）。

所以本切片按批 4 的口径做成「**原面板 + 原命令 + 真实数据**」的榜：飞机战场
（`M24` 已全线跑通）的赛季榜 `PM_LayerKarosRank`，它就是 `gui_megawar_rank.ccbi`
那张界面。全服角色榜（等级/战力）如果要，属于**新功能**（自建面板 + 自有命令），
不在本切片里。

## 2. 命令

| 命令 | 请求 | 回包 |
|---|---|---|
| `cs_carlos_rank_list` 0x3A01 | `u8 season`（1 本赛季 / 2 上赛季） | `0x3A02` |
| `cs_carlos_rank_list` 的另一种调用 | 页面 `排行榜` 按钮 = `PM_LayerKarosSign::onRankClick @0x17546b0` → `cs_carlos_rank_list(1)` | 同上 |
| 页签 | `PM_LayerKarosRank::onNowSeasonClick` → season 1 / `onFontSeasonClick` → season 2 | 同上 |

`0x3A02` 的布局来自 `PM_LayerKarosRank::onServerMsgRecv @0x175319c`（也由
`PM_LayerKarosSign::onServerMsgRecv` 复用，后者创建面板）：

```
u8  status        1 = 成功；其它值走 TK_Message 的文案分支，buffer 不再读
u8  season        echo
u32 year          「YYYY年第N赛季」标题的一半
u32 seasonNo      另一半（本服 = 本地季度）
u16 n             n × PM_Carlos_RankData
row               × n
row               自己这一行（无长度前缀，永远读）
```

一行 `PM_Carlos_RankData::create @0x140ef58`（14 字段）：

| # | 类型 | getter | 本服 |
|---|---|---|---|
| 1 | u32 | `roleID` | 角色 id |
| 2 | string | name | 角色名 |
| 3 | u8 | `isMale` | 1 |
| 4 | u32 | `head` | 0（role 表没有头像列，同竞技场/好友） |
| 5 | u8 | `roleTitle` | 0 |
| 6 | u16 | `level` | 角色等级 |
| 7 | u64 | `score` | `karos.damage`（本轮累计伤害） |
| 8 | u32 | `winCount` | 0（本服不记飞机胜负） |
| 9 | u32 | `failCount` | 0 |
| 10 | u32 | `equalCount` | 0 |
| 11 | u32 | `rank` | 1 起的名次 |
| 12 | u32 | `serverID` | 1（面板画成 `[1区-1]`） |
| 13 | u8 | `planeType` | `kKarosAircraftId` = 1（滑翔机）；0 会崩，见 `M24` §10.2 |
| 14 | u8 | `vip` | 0 |

## 3. 服务端模型

* 榜单 = `karos` 表里 `sign != 0` 的行（报名才会写这张表），`JOIN role` 取
  名字/等级；`Repository::LoadKarosRankBoard()` 一条 SQL，排序
  `damage DESC, role_id`（并列时次序稳定，重启不变）。
* 分数用 `karos.damage`：它是**累计值**（`Role::KarosToday` 只重置每日
  挑战/购买次数），所以能当赛季积分；`M24` 的 `0x39e8` 打一场就写一次。
* 上赛季没有存表，`season = 2` 回 status 1、`n = 0`、自己那行 rank 0 / 积分 0 ——
  客户端走自己的空态，**不发旧数据**。
* 自己那行永远排在最后（客户端无条件读一行）；没报名时 rank 0 / 积分 0。
* 标题两个 u32 = 本地年份 + `月/3+1`（季度），只是为了不让面板印
  `0年第0赛季`；本服没有真正的赛季表。

## 4. 入口

* 原入口：主城 → `公会` → 公会飞机页 `PM_LayerUnionPlaneSign` → 飞机报名页
  `PM_LayerKarosSign` 的 `排行榜`（`obj_carlos_apply.ccbi` 里有 `onRankClick`）。
  这条链的页面前几刀已经能渲染（`M24` §4），但**逐点点击没有走**（见 §6）。
* 备用直开：`tools/frida_open_karos_rank.py` 在 GL 线程里
  `PM_LayerKarosRank::create()` + `scene->addChild`，再调
  `PM_KarosManager::cs_carlos_rank_list(season)`；`--season 2` 看空态，
  `--close` 摘掉。这条路径绕过了 `PM_LayerKarosSign` 的 5 字节转发，所以面板
  标题永远是 `0年第0赛季`（`PM_LayerKarosRank::onServerMsgRecv` 给 `onRankData`
  传的是字面 0/0，只有报名页那条路径才把帧里的年份/赛季号传进去）。这是
  **客户端两条入口的差异**，不是服务端帧。

## 5. 验收

* `vertical_slice`：**256 PASS / 0 FAIL ×2**。新增
  * 31a `cs_carlos_rank_list ranks signed roles by plane damage and appends self`：
    助手先报名（0 分），主号重新报名（`0x39ff` 在这一步之前把报名取消了）→ 帧头
    `status=1/season=1/year>=2020/1<=seasonNo<=4`、`rank == 1..n`、分数非增、
    自己在榜上且与末行一致、助手 0 分在榜、每行 `planeType == 1`、整帧读干净；
  * 31b `the 上赛季 tab answers an empty board with a zero self row`：
    `n = 0`、自己 rank 0 / 积分 0。
* `persistence_check`：**182 PASS / 0 FAIL**。阶段 46：
  签名角色在 SIGKILL 前后名次/积分完全一致（榜单是 DB 读，不是会话内存）。
* 真机（模拟器 pkq，`data/pkq.db`）：`frida_karos_send.py --cmd 0x39e8
  --body 000000000000000101` 打一场 → 服务端
  `karos attack role=1 ... win=1 damage=1143 gold=114` → `0x3a01`
  → `[world] karos rank role=1 season=1 rows=1 self_rank=1 self_score=1143`
  → 面板 `排名：1 / 积分：1143`、`[1区-1]`、飞机图标、`败:0 胜:0 胜率:0%`；
  `--season 2` → `rows=0` → 「没有上个赛季的数据哦！」。

## 6. 遗留

* **「胜负/胜率」永远是 0**：本服没记飞机决斗的胜负列，客户端三格就读 0。
  要真值得先加 `karos.win/fail` 两列（schema v36）。
* `head`/`roleTitle`/`vip` 发 0：role 表没有这三列，头像走客户端兜底
  （和竞技场/好友一样是默认头像）。
* 上赛季不落库：赛季翻篇会把上赛季榜单清掉；要做需要 `karos_season` 表 +
  翻篇逻辑（`M24` 的 `karos.day` 只管每日重置）。
* 入口按钮链没有逐点验：面板与解析都是客户端原逻辑，`obj_carlos_apply.ccbi`
  的 `onRankClick` 也在，但真机是工具直开的（公会→飞机→排行榜 需要 4–5 次点击
  且中途有 SDK 浮层）。
