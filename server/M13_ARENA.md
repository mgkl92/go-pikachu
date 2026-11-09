# M13 —— 竞技场（`PM_ChampionshipFunctionDialog` / `TK_DataPVPManager`）

> 入口是 `HANDOFF.md`。本文件是竞技场模块的规格与验收表；状态变化写回
> `HANDOFF_NEXT.md` §1/§5，证据流水账追加到 `NEXT_STEP.md`。

## 1. 目标与判据

判据沿用 `HANDOFF.md` §1：**面板有数据、点击有回包、不崩**。

| 切片 | 内容 | 判据 | 状态 |
|---|---|---|---|
| 13.1 | 对手列表 `cs_pvp_get_list` 0x2A31 → 0x2A32 | 面板里出现 5 个对手（名字/等级/战力/排名），`当前排名`/`历史最高`/`剩余次数 15/15` 有值 | **已落地** |
| 13.2 | 挑战 `cs_pvp_fight` 0x2A34 → 0x2A35 | 点「挑战」进结算页，胜利后排名前移、次数 -1，重启后仍在 | 待做 |
| 13.3 | 免费挑战 `cs_pvp_free_fight` 0x2A3B / `cs_pvp_get_free_fight_level` 0x2A3D | 45 级才开；面板按钮只在解锁后出现 | 待做（低优先）|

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

## 4. 服务端模型（13.1）

单机服没有别的真人，对手是**服务端造的阶梯 NPC**：

- `role.pvp_rank` / `role.pvp_best_rank`（schema v16，`INTEGER NOT NULL
  DEFAULT 2000`）。默认 2000 落在 `own > 6` 分支，客户端会补自己那一行。
- 对手 5 个，排名 `pvp_rank-1 .. pvp_rank-5`（正好落在 `canFight` 的窗口里），
  等级在角色等级附近，战力取本队战力 ±10%（`attack*2 + hp` 的口径，和
  `WriteGerSnapshot` 的 fightPower 一致）。
- `剩余次数` 13.1 固定发 15（满）；真正的每日计数在 13.2 和 `px` 一起落库。
- `World::OnPvpGetList` 只读不写，所以不落库、不需要脏标记。

## 5. 验收

| 位置 | 断言 |
|---|---|
| `tools/vertical_slice.py`（步骤 3d）| `0x2A31` 回 `u16 rank=2000`、`u16 count=5`、5 条 9 字段记录（`role_id/level/rank/name/fight_power` 全非 0）、尾部 `u16 best=2000`、`Reader.consumed`；`role_info` 第 20 字段 = 15、第 55 字段 = 2000 |
| `tools/persistence_check.py`（阶段 15）| 改 `pvp_rank=1234`/`pvp_best_rank=1200` → SIGKILL 重启 → `role_info` 第 55 字段仍是 1234、`0x2A31` 的 rank/best 仍是 1234/1200 |
| 真机 | 竞技场面板出现对手行（名字/等级/战力/排名），`当前排名` 不再是 0，`剩余次数 15/15` |

## 6. 缺口

1. 对手是 NPC，没有 PVP 战报、没有换一批（0x2A31 每次返回同一批）。
2. `cs_pvp_fight`（13.2）的回包布局还没逐个字段钉；`protocol.yaml` 只给了
   6 个 `Read*`，不可信（道馆 fight 就错成 int）。
3. 「今日奖励 80 钻石 / 20 / 20」和 `距离下次领奖` 是客户端本地倒计时 +
   `xml` 表，服务端还没有领奖命令（0x2A35 只读一个 `u8`，3 = 进战报）。
4. 3V3 / 华丽大赛 / 异星战场 / 排位赛各自是别的命令族，不在本里程碑。
5. 对手头像还是客户端兜底图（列表里显示 `会员1/会员2/会员3`）：`head` 现在是 0，
   真机看到的是默认头像。要换成真实头像，得先找到 `head` 对应的表
   （`TK_NodePVPInfo` 里按 id 取图的路径），13.2 一起做。
6. `决斗` 按钮可点，但点了目前没有回包（13.2）。点一次后客户端的 `+0x210`
   标志会被清掉（`OnClickScramble` 的分支），所以不会重复发 0x2A31。
