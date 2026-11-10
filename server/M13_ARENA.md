# M13 —— 竞技场（`PM_ChampionshipFunctionDialog` / `TK_DataPVPManager`）

> 入口是 `HANDOFF.md`。本文件是竞技场模块的规格与验收表；状态变化写回
> `HANDOFF_NEXT.md` §1/§5，证据流水账追加到 `NEXT_STEP.md`。

## 1. 目标与判据

判据沿用 `HANDOFF.md` §1：**面板有数据、点击有回包、不崩**。

| 切片 | 内容 | 判据 | 状态 |
|---|---|---|---|
| 13.1 | 对手列表 `cs_pvp_get_list` 0x2A31 → 0x2A32 | 面板里出现 5 个对手（名字/等级/战力/排名），`当前排名`/`历史最高`/`剩余次数 15/15` 有值 | **已落地** |
| 13.2 | 挑战 `cs_pvp_fight` 0x2A34 → 0x2A35 | 点「决斗」进结算页（胜利/失败 + 徽章/奖章 + 排名变化），排名前移、次数 -1，重启后仍在 | **已落地并真机验** |
| 13.3 | 挑战商店 `cs_shop_buy` 0x29D0（ShopId 20000，MoneyType 11）| 竞技场面板 `商店` → 竞技场商店面板 → 点商品 → `购买`，扣 `pvp_point`、道具进包；重启后余额/限购计数仍在 | **已落地并真机验** |
| 13.5 | 每日排名奖励（面板的「今日奖励 / 距离下次领奖」，无客户端领奖命令）| 跨天后登录，分类 1 收到「竞技场每日结算」邮件（80 钻石 / 20 竞技场奖章 / 20 徽章），领取后三个货币到账；同一天不重复发 | **已落地并真机验**（`M10_MAIL.md` §7）|
| 13.4 | 免费挑战 `cs_pvp_free_fight` 0x2A3B / `cs_pvp_get_free_fight_level` 0x2A3D | 45 级才开；面板按钮只在解锁后出现 | 待做（低优先）|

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
| `cs_pvp_free_fight` | 0x2A3B = `{int, int, string}` | 0x2A3C = `u8` | `cs_pvp_free_fight @0x1c76ce0` |
| `cs_pvp_get_free_fight_level` | 0x2A3D，空 | 0x2A3E = `u32` | `cs_pvp_get_free_fight_level @0x1c76ed4`；`TK_DataPVPManager+0x30 getFreeFightNeedLv` |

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

## 4. 服务端模型（13.1 / 13.2 / 13.3）

单机服没有别的真人，对手是**服务端造的阶梯 NPC**：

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
| `tools/vertical_slice.py`（步骤 20b）| `0x29D0` 用 ShopId 20000 买 52003×2：status 1、`pvp_point` -60、背包 20018 +2、金币/钻石不动、`0x27C3` 推的数额等于快照；`0x29CE` 出现 `(20000, 52003, 2)`；100 万奖章的商品回 6 且不扣钱；同一 goods 走 22001 回 0 |
| `tools/persistence_check.py`（阶段 17）| 把 `pvp_point=100` 写进库 → 买 52003×2（-60）→ SIGKILL 重启：余额 40、背包 20018 两个、`0x29CE` 仍报 2 |
| `tools/persistence_check.py`（阶段 18）/ `tools/vertical_slice.py`（步骤 13h）| 13.5 每日排名奖励：跨天登录收到 `[(20008,80),(20041,20),(20006,20)]` 邮件、领取后三个货币到账、SIGKILL 不重发；邮件发 `20006`/`20041` 时它们算货币不算背包（详见 `M10_MAIL.md` §7）|
| 真机 | 竞技场面板 `商店` (250,390) → 竞技场商店（标题「竞技场商店」，右上「拥有 140」）→ `转生材料` 页签 → 月亮精华 30 → 数量框 → `购买` (450,1400) → 服务端 `shop=20000 goods=52003 money_type=11 cost=30 pvp_point=140->110`，面板「拥有」**当场变 110**，库 `role.pvp_point=110` / `item 20018 ×1` / `shop_purchase (1,52003,1)` |
| 真机（道具同步）| 再买一次（110→80）：回包后紧跟 `push cmd=0x2975 out=48B`（= 2 + 8 + 38，一个“stack”），不重登直接开背包，月亮精华 `×1 → ×2`；库 `item 20018 = 2` |
| 真机 | 竞技场面板 5 行对手、`当前排名 1996 / 历史最高 1996 / 剩余次数 11/15`；点 `决斗` → 战斗 → 结算页 `胜利 / 徽章 700 / 竞技场奖章 140 / 排名变化 1998→1996` → `确定` → 排名提升弹窗 → 退出重进面板数字全部对上 |

## 6. 缺口

1. 对手是 NPC，没有 PVP 战报、没有换一批（0x2A31 每次返回同一批）。
2. `cs_pvp_fight`（13.2）的回包布局还没逐个字段钉；`protocol.yaml` 只给了
   6 个 `Read*`，不可信（道馆 fight 就错成 int）。
3. 「今日奖励 80 钻石 / 20 / 20」和 `距离下次领奖` 是客户端本地倒计时 +
   `xml` 表，服务端没有领奖命令（0x2A35 只读一个 `u8`，3 = 进战报）→ **改走邮件**：
   跨天后由 `World::SettleRoleMailbox` 把上一战斗日的奖励寄到分类 1（13.5，
   见 `M10_MAIL.md` §7），金额就是面板写的那三个数。
4. 3V3 / 华丽大赛 / 异星战场 / 排位赛各自是别的命令族，不在本里程碑。
5. 对手头像还是客户端兜底图（列表里显示 `会员1/会员2/会员3`）：`head` 现在是 0，
   真机看到的是默认头像。要换成真实头像，得先找到 `head` 对应的表。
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
9. 结算页的 `确定` 命中区在 y≈1580（不是按钮上沿 1500）；点到 `阵容对比`
   会把 `RoleData+0x140` 设成 4，回主城时走 `onChangeLayer(306)`
   （`+0x1d8` 数组为空）→ SIGSEGV，这是客户端的老坑，别点错。
10. ~~买完东西背包不刷新~~ **已修**：`sc_shop_buy` 只回一个 status，`ItemManager` 的
    背包只由 `cs_item_bag`(0x2969)/`0x2984` 重建，而客户端进背包面板**不重发**
    0x2969（真机：开店前 9 件、买完再进背包还是 6 件，日志里没有 0x2969）。现在
    `World::PushItems` 在所有发奖路径后面跟一帧 **`0x2975 sc_item_new`**（增量，
    不清包，见 `PROTOCOL_REAL.md` 「追加五」），真机验：买第 2 个月亮精华后
    面板「拥有」110→80、背包不重登就从 `×1` 变 `×2`。
11. **奖章不够时客户端不发包**：`PM_LayerMultiBuy::onMultiBuyClick` 先用
    `NSGameHelper::isEngouCost` 本地判断，余额不足时总价变红、点击只打一行
    `onMultiBuyClick` 日志，服务端的 status 6 只有协议层能触发（断言覆盖）。
