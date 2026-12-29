# M13 —— 竞技场（`PM_ChampionshipFunctionDialog` / `TK_DataPVPManager`）

> 入口是 `HANDOFF.md`。本文件是竞技场模块的规格与验收表；状态与证据以
> `HANDOFF.md`、`ARM64_CHECKLIST.md` 与本文为准。

## 1. 目标与判据

判据沿用 `HANDOFF.md` §1：**面板有数据、点击有回包、不崩**。

| 切片 | 内容 | 判据 | 状态 |
|---|---|---|---|
| 13.1 | 对手列表 `cs_pvp_get_list` 0x2A31 → 0x2A32 | 面板里出现 5 个对手（名字/等级/战力/排名），`当前排名`/`历史最高`/`剩余次数 15/15` 有值 | **已落地** |
| 13.2 | 挑战 `cs_pvp_fight` 0x2A34 → 0x2A35 | 点「决斗」进结算页（胜利/失败 + 徽章/奖章 + 排名变化），排名前移、次数 -1，重启后仍在 | **已落地并真机验** |
| 13.3 | 挑战商店 `cs_shop_buy` 0x29D0（ShopId 20000，MoneyType 11）| 竞技场面板 `商店` → 竞技场商店面板 → 点商品 → `购买`，扣 `pvp_point`、道具进包；重启后余额/限购计数仍在 | **已落地并真机验** |
| 13.5 | 每日排名奖励（面板的「今日奖励 / 距离下次领奖」，无客户端领奖命令）| 跨天后登录，分类 1 收到「竞技场每日结算」邮件（80 钻石 / 20 竞技场奖章 / 20 徽章），领取后三个货币到账；同一天不重复发 | **已落地并真机验**（`M10_MAIL.md` §7）|
| 13.4 | **真人对手**（`0x2A31`/`0x2A34` 直接打库里别的 role 行）| 第二个账号登录一次就能在主号的列表里看到并打到它；向上赢两边名次互换；重启后两边都在；规格 §4.2 | **已落地**（2026-11-15，`PLAN_B` 批 5 切片 1）|
| 13.6 | 免费挑战 `cs_pvp_free_fight` 0x2A3B / `cs_pvp_get_free_fight_level` 0x2A3D | 45 级才开；面板按钮只在解锁后出现；0x2A3B 返回可播放的友方战斗且不扣次数/不改排名/不发奖 | **已落地**（2026-12，协议+切片）|
| 13.7 | 前八战报/回放 `cs_pvp_get_first_eight_replays` 0x2A36 / `cs_pvp_eight_replay` 0x2A39 | 0x2A37 列出最近战报（胜者/败者/胜者排名/uid/时间），0x2A39 返回可播放的 structDatas 回放；战报与回放跨 SIGKILL 保留，未知 uid 回 2 | **已落地**（schema v60，协议+切片+持久化）|

## 2. 入口（真机已探通）

- 主城底栏 `赛场`（(984,2119)，`xml/functions` type 724，`level=10`，
  图标 `command_pvp0*.png`）→ 面板第一张卡 `竞技场` (540,340)。
- 面板内容：`剩余次数: 0/15`、`下次恢复: 00:00`、`距离下次领奖 07:02:17`、
  `当前排名: 0`、`历史最高: 0`、今日奖励 80 钻石 / 20 / 20，左上 `VS 战报` /
  `商店` / `成就`。3V3 / 华丽大赛 / 异星战场 / 排位赛 / 海洋的珍宝分别锁
  45/50/65 级，12 级角色只有竞技场可点。
- 面板创建时客户端发 `cs_pvp_get_list`（日志 `cmd=0x2a31 in=0B -> out=26B`）。
  旧的 26 字节零 stub 让对手列表整片空白，面板其余部分是好的。

## 3. 客户端证据（`libgame_fix28.so`）

### 3.1 命令族（`TK_DataPVPManager`）

| 命令 | 请求 | 回包 | 证据 |
|---|---|---|---|
| `cs_pvp_get_list` | 0x2A31，空 | 0x2A32，见 §3.2 | `cs_pvp_get_list @0x1c760bc`：`WriteBegin` → `WriteUINT8(0)` → `WriteUINT16(0x2a31)` → `WriteEnd`，期望 cmd 0x2A32 |
| `cs_pvp_fight` | 0x2A34 = `{u32 targetRoleId, u16 ?}` | 0x2A35 | `cs_pvp_fight @0x1c7617c`；回包字段表见 `protocol.yaml`（13.2 再逐个钉） |
| `cs_pvp_free_fight` | 0x2A3B = `{u32 targetRoleID, u32 zoneOrZero}`（**无 string**；可读反编译签名里的 `std::string` 只存在客户端） | 0x2A3C = `u8 status`；status 1 后直接跟 `structDatas` | `TK_DataPVPManager::cs_pvp_free_fight @0x1d76ce0` / `sc_pvp_free_fight @0x1d76e08` |
| `cs_pvp_get_free_fight_level` | 0x2A3D，空 | 0x2A3E = `u32` | `cs_pvp_get_free_fight_level @0x1d76ed4`；`TK_DataPVPManager+0x30 getFreeFightNeedLv` |

`PM_ChampionshipFunctionDialog::OnClickScramble @0x12036e4` 注册 0x2A32 并
`cs_pvp_get_list()`；`PM_ChampionshipFunctionDialog::init @0x12058e4` 在
`+0x210` 非 0 时也走这条路径（面板打开即拉列表）。

### 3.2 `sc_pvp_get_list`（0x2A32）—— `@0x1c764dc` 逐字段反编译

回包 body 直接以 `u16` 开头（没有 status 字节）：

```
u16  role_rank        -> TK_DataPVPManager+0x18  (setRoleRank / 当前排名)
u16  count
count × {
  u32    role_id     -> TK_DataPVPRank+0x18  setRoleID
  u8     is_male     -> +0x1c               setIsMale
  u16    level       -> +0x1e               setRoleLevel
  u8     title       -> +0x20               setRoleTitle
  string name        -> +0x48               (u16 长度 + 字节，ReadString)
  u128   fight_power -> +0x28               setRoleFightPower (高 64 位在前)
  u16    rank        -> +0x38               setRoleRank
  u32    head        -> +0x3c               setHead
  u8     vip         -> +0x40               setVip
}
u16  best_rank        -> TK_DataPVPManager+0x1a (setBestRank / 历史最高)
```

- 每个字段偏移都用 `TK_DataPVPRank` 的 setter/getter 对过：
  `getRoleID @0x135ca88`(+0x18)、`getIsMale @0x18a17dc`(+0x1c)、
  `getRoleLevel @0x18a17ec`(+0x1e)、`getRoleTitle @0x18a17fc`(+0x20)、
  `getRoleFightPower @0x18a193c`(+0x28)、`getRoleRank @0x135ca90`(+0x38)、
  `getHead @0x18a1814`(+0x3c)、`getVip @0x18a1824`(+0x40)。
- `u128` 的字节序：`SerBuffer::ReadUINT128 @0x1128fa0` 先读 8 字节、再读
  8 字节，各自 `SwapInt64`；`uint128_t` 的 `+0` 是高 64 位、`+8` 是低 64 位
  （`uint128_t(u64) @0x115fa14` 把参数放 `+8`；`operator double @0x115fa30`
  做 `high*2^64 + low`）。所以线上是**高 64 位在前**，和 `WriteGerSnapshot`
  里 fightPower 的写法一致。
- `count == 0` 时仍然会读尾部的 `best_rank`（`0x1c7698c` 在循环外）。
- 只有 `role_rank == 11 || role_rank > 15` 时客户端才给自己补一条
  `TK_DataPVPRank`（`0x1c7699c`：`cmp #0xb` / `cmp #0xf`），数据取自本地
  `TK_RoleData`/`TK_TeamData`，**不走网络**。
- 客户端的 `canFight(own, target) @0x1c76488` 决定每张卡的「挑战」是否可点：
  `own > 6` 时要求 `0 < own - target - 1 <= 4`，即对手排名必须比我们高
  1..5 名；`own <= 6` 时要求 `target <= 6 && target != own`。返回 0 的卡
  会被标灰（`TK_DataPVPRank+0x41`），不是列表为空。

### 3.3 `sc_role_update_pvptimes`（0x2784）

```
u16  pvp_times_left   -> TK_RoleData+0xf0  getPVPTimes
u32  next_refill_time -> TK_RoleData+0xe8  (绝对服务器时间)
```

- `TK_RoleData::sc_role_update_pvptimes @0x1e322f0`：先 `ReadUINT16` 存
  `+0xf0`，再 `ReadUINT32` 存 `+0xe8`；`TK_RoleData::onServerMsgRecv` 里
  0x2784 跳到同一个解析函数（0x277A 是买体力的回包，别混）。
- 面板的 `剩余次数: %d/%d` 标签：`PM_ChampionshipFunctionDialog::init
  @0x1205af4` 读 `getPVPTimes()`，`/15` 的 15 是**客户端写死的**；
  `下次恢复` 用 `+0xe8 - getServerTime()` 算倒计时（`0x1205c20`）。
- 登录快照 `cs_role_info` 的第 20 个字段就是 `setPVPTimes`（`+0xf0`），
  第 55 个字段是 `setRoleRank`（`+0xa0`，面板 init 的 `当前排名` 用它）。
  所以首帧不需要额外 push，`WriteRoleSnapshot` 填对即可。

### 3.4 `sc_pvp_fight`（0x2A35）—— `@0x1c76278` 逐字段反编译

```
u8 status
status == 1:
  u16 flag            (0 = 直接返回，不建场景；1 = 后面跟着 fight 包)
  structDatas         (u16 兵表数 + 每兵 13 字段 + u32 动作数 + u8 win)
  u16 new_rank        (写 TK_DataPVPManager+0x18；**只有 win 才写** p_result_ranking+0x10)
  u32 竞技场奖章      (TK_SceneGame::setReward 第 1 个参数)
  u32 徽章            (第 2 个参数)
  u32 reward gold     (TK_DataPVPManager+0x1c getRewardGold)
```

- 请求体：`cs_pvp_fight(u32 target, u16 rank)`（`@0x1c7617c` 写 UINT32+UINT16）。
  `rank` 是客户端那行显示的排名（`TK_NodePVPInfo::onFightClicked @0x1dee674`
  传 `TK_DataPVPRank+0x18`/`+0x38`），不匹配时报 status 2。
- status 语义（字符串证据）：2 = 对方排位已变化（确定按钮）；3 = 静默
  （返回 1 不建场景）；4 = `sc_pvp_fight fail. errcode:%d`；5 = 不能决斗自己；
  6 = 点的太快了/上次还在算。
- 兵表不能为空（`TK_SceneGame::loadArmy` 空表 SIGSEGV），用 `WriteStructDatas`。
- 结算页的两个奖励图标是 **竞技场奖章**（currency type 11 = `TK_RoleData+0xa0`
  `setPvpPoint`）和 **徽章**（type 3 = `+0x80` `setReputation`），不是经验/金币；
  回复里第 1 个 u32 = 奖章、第 2 个 = 徽章。
- 名次字段只在**胜利**时被写进 `p_result_ranking+0x10`；失败时该字段保持 0，
  客户端回到面板后会弹一个假的「2000 ➡ 0 提升了2000名」→ **失败必现的客户端
  显示 bug**，服务端无法修（见 §6）。

### 3.5 免费挑战（13.6）—— `cs_pvp_free_fight` / `cs_pvp_get_free_fight_level`

- 门槛：`TK_LayerChatBoard::init @0x1dc5684` 从 `TK_DataPVPManager+0x30`
  `getFreeFightNeedLv()` 取门槛，角色等级低于它就把聊天面板的 PK 按钮隐藏
  （`this+0x1f0` 的 `setVisible(false)`）；`TK_SceneLoading::initDataOnFrame`
  在 loading 阶段 3 发 `cs_pvp_get_free_fight_level 0x2A3D` 拉这个值，回包
  `sc_pvp_get_free_fight_level .c` 读一个 `u32` 写回 `+0x30`。官方门槛取
  `xml/functions` 的 `<restrict type="503" name="聊天" level="45" vip="1"/>`，
  服务端返回 **45**。
- 请求：`cs_pvp_free_fight @0x1d76ce0` 的 C++ 签名是 `(int, int, std::string)`，
  但线上只写 `WriteUINT32(param_1); WriteUINT32(param_2);`，**string 不上线**；
  客户端把 `param_1` 存进 `TK_DataPVPManager+0x34`、把 string 存进 `+0x38`
  （场景里显示的对手名）。`TK_LayerChatBoard::onPKClick` 传聊天对象的
  `roleID` 和 `0`；`PM_LayerAllResult::onFightClick` 的 mode 15 传上一场
  保存的对手 `roleID` 和 `0`。服务端忽略第二个 `zoneOrZero`。
- 回包：`sc_pvp_free_fight @0x1d76e08` 只读 `u8 status`；`status == 1` 时直接
  调用 `TK_NetStructFight::sc_fight_request` 读 `structDatas`（没有 `0x2A35`
  的 `u16 flag`，也没有 rank/奖章/徽章字段），把 `sc_fight+0x1c` 置 `0xf`，
  再用缓存的对手名 `TK_SceneGame::scene`。因此服务端成功回包是
  `u8 1 + WriteTeamStructDatas(...)`，不写任何尾随字段；status 0 客户端静默忽略。
- 语义：免费挑战是聊天/结果页的友好回放，不扣竞技场次数、不改双方排名、不发
  奖章/徽章/金币，失败/目标不存在/自战/空队伍都回 status 0。服务端从库里
  `LoadRoleById(target)` 取对方角色，`MakePlayerTeam` 取玩家阵容，
  `MakeFreeFightEnemyTeam` 保留对方阵容与槽位前后排语义并翻到 camp 1，走
  `ResolveTeamBattle` + `WriteTeamStructDatas`；切片断言回放结构（兵表/动作/win）
  且 `role_info` 的次数、奖章、徽章、金币、钻石全部不变。

### 3.6 前八战报与回放（13.7）—— `0x2A36` / `0x2A39`

- 两个入口共用同一对协议：`TK_PvpTable` 和 `PM_ChampionshipFunctionDialog`
  都调用 `cs_pvp_get_first_eight_replays (0x2A36，空)` 与
  `cs_pvp_eight_replay (0x2A39，{u64 reportUid})`；回包分别为 `0x2A37` / `0x2A3A`
  （`TK_PvpTable/cs_pvp_get_first_eight_replays.c @0x1f29a1c`、
  `TK_PvpTable/cs_pvp_eight_replay.c @0x1f29c08`、
  `PM_Championship/cs_pvp_*` 同签名）。
- `0x2A37`（`sc_pvp_get_first_eight_replays`）没有 status 前缀。
  `TK_LyaerReportTop8::setData @0x1e2d364` 先读 `u16 count`（客户端上限 10），
  `installSingleData @0x1e2d960` 逐行读：
  ```
  string winner          // TK_NodeReportBox::setReportInfo 的 email tid 301 第 1 个 %s
  string loser           // tid 301 第 2 个 %s
  u16    winnerRank      // tid 301 第 3 个 %s 后 %d：胜者排位升到
  u16    unused          // 客户端只复制到 +0x1e2，从未读取；服务端发 0
  u64    reportUid       // TK_NodeReportBox+0x1c8 (setReportUid)
  u32    timestamp       // TK_NodeReportBox+0x1f8 (setTime)
  ```
  `TK_NodeReportBox::setReportInfo @0x1ef1aa8` 用 `email_content.xml` 的
  tid `0x12d`（301：训练师%s将训练师%s击败，训练师%s排位上升到：%d）格式化前
  4 项，并把 uid/timestamp 分别存进 `setReportUid` / `setTime`；因此列表里的
  `winner/loser/winnerRank` 必须按胜者口径填。
- `0x2A3A`（`sc_pvp_eight_replay`）：`u8 status`；`status == 2` 走
  `TK_Message::showMessage` 错误提示，其余值直接交给
  `TK_NetStructFight::sc_fight_request` 读 `structDatas`（没有 `0x2A35` 的
  `u16 flag`、排名或奖励字段）。成功回 `u8 1 + structDatas`，未知 uid 回
  `u8 2`。`TK_PvpTable/sc_pvp_eight_replay @0x1f29d48` 与
  `PM_ChampionshipFunctionDialog/sc_pvp_eight_replay @0x13054f8` 对 status 的
  分支一致。
- 服务端模型（单机服）：`arena_replay` 表（schema v60）保存每场竞技场战斗的
  `uid`（自增）、`role_id`（发起者，审计用）、`winner_name`、`loser_name`、
  `winner_rank`、`created_at` 和 `replay BLOB`；全局 feed 只保留最近
  `kArenaReplayHistory = 8` 条（`AppendArenaReplay` 插入后裁剪）。
  - 官方“前八名”的具体筛选规则没有反编译证据，单机服没有真实的 top-8
    赛制；这里采用可验证的“库里最近 8 场竞技场战斗”全局战报流，NPC 与真人
    对手战斗都会入表。
  - `OnPvpFight`（NPC）与 `FightRealRival`（真人）把已经写进 `0x2A35` 的同一份
    `structDatas`（1v1 或 6v6）存为 BLOB，再原样从 `0x2A3A` 返回；不重算战斗，
    因此回放与当次结算逐字节一致。
  - 发起者输给 NPC/真人时，`winner = npc.name / rival.name`、`winner_rank =
    npc_rank / rival.pvp_rank`；胜利时 `winner = role.name`、
    `winner_rank = role.pvp_rank`（向上赢已更新后的名次）。
  - `0x2A36`/`0x2A39` 只读；不扣次数、不改排名、不发奖、不写角色行。

## 4. 服务端模型（13.1 / 13.2 / 13.3）

对手有两类：**库里已经存在的角色**（别的账号登录过一次留下的 role 行，在线离线都算）
和**服务端造的阶梯 NPC**（凑不满 5 行时补位，见 §4.2）：

- `role.pvp_rank` / `role.pvp_best_rank`（schema v16，`INTEGER NOT NULL
  DEFAULT 2000`）。默认 2000 落在 `own > 6` 分支，客户端会补自己那一行。
- 对手 5 个，排名 `pvp_rank-1 .. pvp_rank-5`（正好落在 `canFight` 的窗口里），
  等级在角色等级附近，战力取本队战力 ±10%（`attack*2 + hp` 的口径，和
  `WriteGerSnapshot` 的 fightPower 一致）。
- `剩余次数`：`role.pvp_day`/`role.pvp_used`（schema v17）记当天已打次数，
  基础 15 次，跨天自动回满；`role_info` 第 20 字段发 `15-used`。
- 13.2 开战：对手 = 玩家首发精灵的同种精灵、等级 = 首发精灵等级 + 该行
  `level_offset`(0/0/1/1/2)，所以第 1 行同等级（先手**不一定**赢：胜负由
  `seed = role_id<<32 ^ ++next_ger_id_` 决定，真机/断言都见过同等级打输），
  越往后越难；面板上的 `等级` 是「训练师等级」（角色等级 + offset），和决斗用的
  精灵等级不是一回事（单机服的自造阶梯，见 §6）。
- 胜负：胜则 `pvp_rank = 对手排名`（每行只比我们高 1..5 名），
  `pvp_best_rank = min(...)`；败则都不动。无论胜负扣 1 次。
- 奖励：胜 = `100×对手等级` 徽章 + `20×对手等级` 竞技场奖章，落到
  `role.badge` / `role.pvp_point`（schema v18），败 = 0/0。
- 回包后推 `0x2784`（`{u16 剩余次数, u32 下次恢复=0}`）→ 面板的
  `剩余次数` 由 `PM_ChampionshipFunctionDialog::timeTick` 每秒重读，**实时更新**；
  `当前排名/历史最高/列表` 只在面板重建时刷新（`0x2A32`），要看到新名次要
  退出再进一次竞技场。
- `0x277D` 现在带真的徽章值（`{u64 金币, u64 徽章}`）；顶栏第三格是积分，
  不显示徽章。
- `World::OnPvpGetList` 只读不写，所以不落库、不需要脏标记。

### 4.2 13.4 真人对手（2026-11-15，批 5 切片 1）

README 里这是「真人对战」；对单机服来说「真人」= **库里另一条 role 行**。同一台机器上
开第二个号登录一次，主号的竞技场里就多一个真对手（`PLAN_B` 批 5 的第一刀）。

- 取对手：`Repository::LoadArenaRivals(exclude)` 一条 `role LEFT JOIN ger` 查回所有
  别的角色（`ORDER BY r.id, g.id`），每行 `ArenaRival{role_id, name, level, pvp_rank,
  pvp_best_rank, gers[(type_id, level)]}`。**在线离线都算**：离线角色的 rank 从库里读。
- 排前面的是真人：`0x2A32` 只有 5 行，所以排序是「面板点得动的排前面」（`canFight`
  见 §3.1），同组内按 `|rank - 自己|` 由近到远，再按 role id；真人不足 5 个才用 NPC
  补位。**真人行不做任何战力缩放**：`fightPower` = 它自己那队精灵的 `attack*2+hp`，
  `level` = 它的角色等级，`rank` = 它库里的 `pvp_rank`。
- 编号空间：NPC 行的 `targetRoleID` 从 **`kArenaSyntheticIdBase = 900001`** 起（5 个
  NPC 是 `900001..900005`），所以 `0x2A34` 只要看 `target_id < 900001` 就知道是真人
  路径。真 role 行 id 超过 900000 的会被跳过（不会混淆）。
- 补位的 NPC 会**跳过真人已经占用的名次**（面板上不会出现两行同 rank，行→rank 的对应
  保持一对一），也会跳过 `canFight` 会拒绝的名次（只有自己 rank ≤ 15 时才可能发生）。
- 开打（`FightRealRival`）：回包的 status 语义和 NPC 行完全一样（1 ok / 2 名次变了 /
  3 静默失败 / 4 找不到），扣次数、奖章 `20×对方首发等级`、徽章 `100×对方首发等级`、
  `0x2A35` 的 `newRank`、`0x2784` 推次数、`0x277D/0x27C3` 推货币都一样。
  **不同的只有对手**：真人行的对手是**它自己的首发精灵、它自己的等级**（不是「同种
  精灵 ±offset」的镜像），所以库里放一个高级号就等于放了一个 BOSS。
- 名次交换（只在**向上**赢时）：赢家占被击败者的名次，被击败者掉到赢家原来的名次，
  阶梯因此始终是一个全序。被击败者通常不在线，所以只 `SetRolePvpRank` 改
  `pvp_rank`/`pvp_best_rank` 两列（`best` 是历史最高，不掉），不整体 `SaveRole`
  （那会用它在这台机器上的副本把道具/邮件/任务重写一遍）；它要是在线，内存同步一份；
  再往它那个 session 里 queue 一帧 **`0x2A32`**——这个协议没有只带「当前排名」的包，
  面板的当前排名本来就从列表帧头读，所以直接推整份列表，开着的面板下一次请求就能看到
  新名次。
- **平手不换位**：两个号都停在默认 2000 时，赢一场谁的名次都不动（`rival->pvp_rank <
  role.pvp_rank` 不成立）。单机服里同 rank 并列是常态，这是有意的取舍：交换需要两个不同
  的数字。想看到名次动，就得先把两行的 `pvp_rank` 改开（`tools/persistence_check.py`
  阶段 33 就是这么做的：1900 对 2000）。
- 判定用的 `ArenaClientCanFight` 是客户端 `TK_DataPVPManager::canFight @0x1d76488` 的
  逐分支复刻（`own > 15 → target > 10`；`own 7..15 → target ∈ (own-5, own-1)`；
  `own ≤ 6 → target < 7 && target != own`），服务端用它决定谁来补位——不这么写，面板里
  会出现点不动的行。

### 4.1 13.3 竞技场商店（复用 `cs_shop_buy`，没有新命令）

- 入口：`PM_ChampionshipFunctionDialog::OnClickPvpShop @0x13037c0` 只有一句
  `PM_LayerCommonShop::create(20000)`（`mov w0, #0x4e20`），店号就是
  `xml/shop/shop` 的 **20000 竞技场商店**；`PM_LayerCommonShop::init
  @0x1501e9c` 把 20000 存 `+0x1f0`，`PM_ShopPageBase::onResetWnd` 用
  `TK_ShopManager::getShopInfoByID` 查本地表 —— **开店不发任何包**。
- 货架：30 个商品，**每一行都是 `MoneyType 11`**（竞技场奖章），价格 30..1,000,000，
  `BuyNum` -1..3；最便宜的 52003 月亮精华（30 奖章 → 道具 20018 ×1）。
  第二个页签「转生材料」就是这批转生材料，第一个页签「通用」是碎片/礼盒。
- 购买：卡片的 `购买` 是 `PM_CommonShopUnit::onBuy @0x1500860`，`BuyNum >= 2`
  时先弹 `PM_LayerMultiBuy`（`onMultiBuyClick` 里先 `NSGameHelper::isEngouCost`
  本地判断够不够，**不够就根本不发包**），够就走
  `TK_ShopManager::cs_shop_buy(shopId, goodsId, num)` —— 和金币/钻石商店同一个
  0x29D0/0x29D1。所以服务端零新协议，只在 `OnShopBuy` 里加一个货币分支。
- 货币：`MoneyType 11` → `xml/description/currency` 的
  `Type 11 = 竞技场奖章, Icon ico_jjc_0.png` → `TK_RoleData::getCurrency
  @0x1e2f7c8` 的 11 号分支读 `+0xa0`（`getPvpPoint`），服务端就是
  `role.pvp_point`（schema v18，13.2 已经在发）。
- 余额刷新：`PM_LayerCommonShop::onResetWnd @0x150202c` 把
  `getPvpPoint()` `sprintf` 进右上角的「拥有」label（`+0x220`），只在面板重画时
  读一次；`sc_shop_buy` 的成功分支只 `autoAddShopGoodsRealNum` 加本地计数、
  不动余额。所以买完必须推 **0x27C3**（`TK_RoleData::onServerMsgRecv
  @0x1e3bbd8` → `sc_role_update_pvppoint @0x1f3265c`，一个 `u32` → `+0xa0`），
  否则「拥有」还停在旧数字。`PushCurrency` 现在和 0x277D/0x277F 一起发它。
- 服务端：`OnShopBuy` 的 `switch (goods->money_type)` 加 `kCurrencyPvpPoint`
  分支（不足回 6，够就扣 `pvp_point`），扣款/发奖/`RecordShopPurchase`/
  `SaveRole` 全走原来那条路；`shop_purchase` 表不加列（`goods_id` 已经够）。

## 5. 验收

| 位置 | 断言 |
|---|---|
| `tools/vertical_slice.py`（步骤 3d）| `0x2A31` 回 `u16 rank=2000`、`u16 count=5`、5 条 9 字段记录（`role_id/level/rank/name/fight_power` 全非 0）、尾部 `u16 best=2000`、`Reader.consumed`；`role_info` 第 20 字段 = 15、第 55 字段 = 2000 |
| `tools/persistence_check.py`（阶段 15）| 改 `pvp_rank=1234`/`pvp_best_rank=1200` → SIGKILL 重启 → `role_info` 第 55 字段仍是 1234、`0x2A31` 的 rank/best 仍是 1234/1200 |
| `tools/vertical_slice.py`（步骤 20）| `0x2A34` 回 status 1 + 3 兵 + 排名变化 + 徽章/奖章；`role_info` 次数 15→14、第 9/47 字段按回包数额增长；陈旧排名回 2、未知目标回 4 且不扣次数 |
| `tools/persistence_check.py`（阶段 16）| 打一场 → 次数 14、名次/徽章/奖章落库 → SIGKILL 重启全部仍在 |
| `tools/vertical_slice.py`（步骤 20z）| 13.4 真人对手：第二个账号登录后，主号的 `0x2A32` 里出现 `role_id` = 那个号的**真行**（name 对、rank 2000、fightPower > 0，两边互为对手行）；`0x2A34` 打它时回包的敌兵 = **它自己的首发精灵**（type/attack/max_hp 与对方 `0x2A34` 里自己的首发一致，而不是镜像），`newRank` 与「赢且向上才换位」一致，两边的 `0x2A32` 帧头对得上（两个新号都 2000 → 平手不换位）|
| `tools/persistence_check.py`（阶段 33）| 库里把两个号改成 1900 / 2000、把对手首发拉到 40 级 → 重启：对手列表里有 1900 那条真人行 → `0x2A34` 必胜 （必胜，因为首发 40 级）→ 两边帧头 1900↔2000（**换位本身在这里断言**）→ SIGKILL 重启后两边名次仍各自保持 |
| `tools/vertical_slice.py`（步骤 20b）| `0x29D0` 用 ShopId 20000 买 52003×2：status 1、`pvp_point` -60、背包 20018 +2、金币/钻石不动、`0x27C3` 推的数额等于快照；`0x29CE` 出现 `(20000, 52003, 2)`；100 万奖章的商品回 6 且不扣钱；同一 goods 走 22001 回 0 |
| `tools/persistence_check.py`（阶段 17）| 把 `pvp_point=100` 写进库 → 买 52003×2（-60）→ SIGKILL 重启：余额 40、背包 20018 两个、`0x29CE` 仍报 2 |
| `tools/persistence_check.py`（阶段 18）/ `tools/vertical_slice.py`（步骤 13h）| 13.5 每日排名奖励：跨天登录收到 `[(20008,80),(20041,20),(20006,20)]` 邮件、领取后三个货币到账、SIGKILL 不重发；邮件发 `20006`/`20041` 时它们算货币不算背包（详见 `M10_MAIL.md` §7）|
| `tools/vertical_slice.py`（步骤 20r）| 13.7 战报/回放：新库第一次 `0x2A36` 为空；`0x2A35` 打完一场后 `0x2A37` 只有 1 条且 `winner/loser/winner_rank` 按胜负口径正确、`unused=0`、`uid/time>0`；`0x2A39` 返回的 `structDatas`（fighters/actions/win）与 `0x2A35` 当次战斗逐字段一致、`trailing=0`；未知 uid 回 `2` 且无尾随 |
| `tools/persistence_check.py`（阶段 16）| 13.7 战报/回放：`0x2A34` 后 `0x2A37` 有该场记录且 `0x2A39` 回放一致；SIGKILL 重启后列表（winner/loser/rank/uid/time）与回放 fighters/actions/win 均仍在；v59 fixture 幂等迁移到 v60 并建 `arena_replay`，新角色空列表、未知 uid 回 2 |
| 真机 | 竞技场面板 `商店` (250,390) → 竞技场商店（标题「竞技场商店」，右上「拥有 140」）→ `转生材料` 页签 → 月亮精华 30 → 数量框 → `购买` (450,1400) → 服务端 `shop=20000 goods=52003 money_type=11 cost=30 pvp_point=140->110`，面板「拥有」**当场变 110**，库 `role.pvp_point=110` / `item 20018 ×1` / `shop_purchase (1,52003,1)` |
| 真机（道具同步）| 再买一次（110→80）：回包后紧跟 `push cmd=0x2975 out=48B`（= 2 + 8 + 38，一个“stack”），不重登直接开背包，月亮精华 `×1 → ×2`；库 `item 20018 = 2` |
| 真机 | 竞技场面板 5 行对手、`当前排名 1996 / 历史最高 1996 / 剩余次数 11/15`；点 `决斗` → 战斗 → 结算页 `胜利 / 徽章 700 / 竞技场奖章 140 / 排名变化 1998→1996` → `确定` → 排名提升弹窗 → 退出重进面板数字全部对上 |

## 6. 缺口

1. 对手是库里的真 role 行 + NPC 补位（§4.2）；`0x2A35` 的 `flag=0` 分支仍没发过，
   没有换一批（0x2A31 每次返回同一批）。PVP 前八战报/回放（13.7）已落地为
   “库里最近 8 场竞技场战斗”的全局 feed（官方 top-8 筛选规则无证据）。
2. ~~`cs_pvp_fight`（13.2）的回包布局还没逐个字段钉~~ **已钉**：见 §3.4
   逐字段反编译；`protocol.yaml` 只给了 6 个 `Read*`，不可信。
3. 「今日奖励 80 钻石 / 20 / 20」和 `距离下次领奖` 是客户端本地倒计时 +
   `xml` 表，服务端没有领奖命令（0x2A35 只读一个 `u8`，3 = 进战报）→ **改走邮件**：
   跨天后由 `World::SettleRoleMailbox` 把上一战斗日的奖励寄到分类 1（13.5，
   见 `M10_MAIL.md` §7），金额就是面板写的那三个数。
4. 3V3 / 华丽大赛 / 异星战场 / 排位赛各自是别的命令族，不在本里程碑。
5. 对手头像还是客户端兜底图（列表里显示 `会员1/会员2/会员3`）：`head` 现在是 0，
   真机看到的是默认头像。要换成真实头像，得先找到 `head` 对应的表。真人行也一样：
   role 表没有头像/性别列，`head` 发 0、`isMale` 发 1。
6. **失败必现的假「排名提升」弹窗**：`p_result_ranking+0x10` 只在胜利时被
   `sc_pvp_fight` 写入，失败时保持 0，客户端回面板后把它当成「新名次 0」，
   弹出「2000 ➡ 0 提升了2000名」。这是客户端逻辑，服务端改不了（我们已经在
   回包里发当前名次，但那条路径只在 win=1 时消费）。胜场弹窗是对的（真机
   `1998 ➡ 1996 提升了2名`）。
7. **面板数字刷新时机**：`剩余次数` 实时（0x2784 + timeTick），
   `当前排名/历史最高/列表` 要退出再进面板（init 重拉 0x2A31）。
8. 决斗的敌人等级挂在**首发精灵等级**上，所以面板里 `等级13` 的小智实际只有
   精灵等级+1；这是单机服自造阶梯的取舍（否则 12 级角色只有 6 级精灵，
   15 场全败）。
9. **真人对手的时代，阶梯不再是单调的**：NPC 行按「自己 rank - 1..5」造，真人行带来
   的是任何数字（默认 2000）。所以列表里会出现「比我们高很多」的行（自己 1900、对手
   2000），`canFight` 在自己 > 15 时全放行，点进去照样能打；反过来自己 rank 很低时
   真人行可能点不动，服务端已按 `canFight` 排过序，前 5 行尽量都可点。
10. 结算页的 `确定` 命中区在 y≈1580（不是按钮上沿 1500）；点到 `阵容对比`
   会把 `RoleData+0x140` 设成 4，回主城时走 `onChangeLayer(306)`
   （`+0x1d8` 数组为空）→ SIGSEGV，这是客户端的老坑，别点错。
11. ~~买完东西背包不刷新~~ **已修**：`sc_shop_buy` 只回一个 status，`ItemManager` 的
    背包只由 `cs_item_bag`(0x2969)/`0x2984` 重建，而客户端进背包面板**不重发**
    0x2969（真机：开店前 9 件、买完再进背包还是 6 件，日志里没有 0x2969）。现在
    `World::PushItems` 在所有发奖路径后面跟一帧 **`0x2975 sc_item_new`**（增量，
    不清包，见 `PROTOCOL_REAL.md` 「追加五」），真机验：买第 2 个月亮精华后
    面板「拥有」110→80、背包不重登就从 `×1` 变 `×2`。
12. **奖章不够时客户端不发包**：`PM_LayerMultiBuy::onMultiBuyClick` 先用
    `NSGameHelper::isEngouCost` 本地判断，余额不足时总价变红、点击只打一行
    `onMultiBuyClick` 日志，服务端的 status 6 只有协议层能触发（断言覆盖）。
13. **同库多角色并列 2000 时的可见性（M35 顺手修）**：`PvpListBody` 现在先把**当前
    在线角色**排在前面，再按 `canFight` / 名次距离 / role id 排序；否则同一 DB 里
    最早创建的 5 个离线角色会长期占满候选列表，新登录的两个账号互相看不到。
    `vertical_slice` 同库先跑 `vs1`、重启服务后跑 `vs2` 全绿（**395 ×2**）。
