# M15 新签到（xml/sign）

> 状态：**切片 1–4 已落地**（`0x4206` 信息 + `0x4208` 签到 + `0x420A`
> 补签 + `0x420C` 7 天箱 + `0x420E` 月奖 + `0x4210` 喂养 + 切片 4
> `0x4212/0x4214/0x4216` 抽奖池/老虎机/筹码兑换，schema v45）。
> 切片 1–3 已做 arm64 原 UI 验收；切片 4 只有协议级 + 持久化断言
> （抽奖池面板 `PM_LayerDailyRewardPool` 无 `create` 调用者，属死 UI）。
> 月奖的 `gertypeid` 精灵（37350）已按 0x420F type 7 发放并落库（2026-12 补齐）。
> 面板是主城悬浮页的 **818「新签到」**（`PM_NewDailyEntry`，图标
> `new_btn_loginreward_new.png`），数据管理者 `PM_NewDailyRewardDataManager`，
> 界面 `PM_NewDailyRewardMainLayer`（`ccbfiles/gui_reward_daily_new.ccbi`）。
> 不是 113「登陆礼包」（`PM_DailyRewardDataManager` 的 `0x50dd/0x50e0`），
> 那一套已另开规格 `M15_LEGACY_SIGN.md` 并落地（schema v47）。

---

## 1. 目标与边界

**目标**：打开面板能看到当前月的日历、当天可签到；点当天卡片发一次
`cs_dSign_sign`，服务端按 `xml/sign` 的当天行发奖、把日期落库；点过去的「补签」
卡片发 `cs_dSign_reSign`，按该天 `price` 扣钻石并补发奖励；重开面板卡片变
「已签」、`累计签到` +1；重复操作分别回「已经签到过」/「已经补签过」。

**尚未做**：

| 功能 | 命令 | 原因 |
|---|---|---|
| 切片 4 的 arm64 原 UI | `0x4212/0x4214/0x4216` | 抽奖池面板为死 UI；老虎机/兑换只做了协议 + 持久化断言，未跑原 UI 验收 |

月奖精灵（`<rewardmouth gertypeid>`）已接入：`OnDSignGetMonReward` 按 0x420F
type 7 返回并用 `GrantDailyRewards` 发放精灵，详见 §7.2。

`sc_dSign_info` 的 `LeftDrawCount`/`PoolLv`/`PoolLvUpLeftTimes`/`ChipNum` 已由
`dsign_lottery` 行驱动（见 §9），不再固定发 0。

---

## 2. 反编译证据（`libgame_arm64.so`，地址可直接 `objdump`）

### 2.1 命令对

| 请求 | 处理函数 | 应答 | 解析函数 |
|---|---|---|---|
| `cs_dSign_info` 0x4206（空体） | `@0x123e198` | 0x4207 | `sc_dSign_info @0x123e258` |
| `cs_dSign_sign` 0x4208（空体） | `@0x123e524` | 0x4209 | `sc_dSign_sign @0x123e5e4` |

两者都由 `PM_NewDailyRewardDataManager::onServerMsgRecv @0x1240620` 按
`cmd - 0x4206` 的跳表分派；请求体真的是空的（`WriteBegin/WriteUINT8(0)/
WriteUINT16(0x4208)/WriteEnd`）。`PM_NewDailyRewardMainLayer::onServerMsgRecv
@0x12449f0` 还会自己解析一遍 0x4209（status → u16 数量 → 奖励列表），所以奖励
列表的格式必须和 `PM_RewardView::readRewardTemplateValue @0x1bc9a58` 一致。

`cs_dSign_info` 在 **`TK_SceneLoading::initDataOnFrame @0x1e49920`** 里就会发一次
（登录必发），面板打开时再发一次。服务端必须在登录时就能答复，否则面板初开
是空的。

### 2.2 `sc_dSign_info`（0x4207，**没有 status 字节**）

按 `PM_NewDailyRewardDataManager` 的 setter 偏移逐字段：

```
u32 BirthDay              -> +0x18 (setBirthDay)
u32 SevenConDays          -> +0x1c (setSevenConDays)
u32 HistroySignTotal      -> +0x20 (setHistroySignTotal)
u16 monthCount
monthCount × {
    u32 startTime         -> PM_EveryMonthData+0x18（localmonth 的某一天，通常月初）
    u32 signBitmap        -> +0x1c（bit(n-1) = 当月第 n 天已签）
    u16 signedDays        -> +0x20（当月已签天数，月历/月奖进度用）
    u8  monthRewardClaimed-> +0x22
}
u8  TodaySignedMon        -> +0x24（1 = 今天已签；月奖盒子的可用判断用它）
u32 LastMonSignDate       -> +0x28（上月签到日期，月奖用）
u16 monthRewardCount
monthRewardCount × p_rewardValue   -> +0x48 serverMonthRewardArray
u16 LeftDrawCount         -> +0x62 (getLeftDrawCount)
u16 PoolLv                -> +0x64 (getPoolLv)
u16 PoolLvUpLeftTimes     -> +0x66 (getPoolLvUpLeftTimes)
u32 ChipNum               -> +0x6c (getChipNum)
```

关键点：

- 第一字段就是 `u32`，**不能加 u8 status**；`findMonthData @0x1241b34` 用
  `localtime(startTime).tm_year/tm_mon` 和面板的年/月比，月份对不上就返回 null，
  面板不建日历（`onResetWnd` 在 null 时直接退出）。
- 月份日历的星期布局来自 `localtime(startTime).tm_wday`
  （`PM_NewDailyRewardMainLayer::onResetWnd @0x124b114`），所以 `startTime` 发
  **当月 1 日 00:00:00 的本地时间** 最稳。
- `findMonthData` 会建 31 个 `PM_ServerDailyData`，每行 `+0x18=year/+0x1c=month/
  +0x20=day/+0x24=当天已签位`，日卡片的奖励内容来自客户端自己的 `xml/sign`
  （`initDailyXml @0x12408d0` 读 `<decoded>/xml/sign`），所以服务端**不需要**
  在 info 里发每一天的奖励。

### 2.3 `sc_dSign_sign`（0x4209）

```
u8  status                // 只认 1；其它值 → TK_Message 显示 0x2379c30
u16 rewardCount
rewardCount × p_rewardValue
u32 ChipNum               // >0 时客户端再弹「获得游戏币*%d」
```

status 不是 1 时客户端只弹一条固定文案，字符串在 `0x2379c30`：
「已经签到过」——服务端同一天重复签到就回 `2`。

### 2.4 `p_rewardValue`（`PM_RewardView::readRewardTemplateValue @0x1bc9a58`）

**不是** `p_reward` 块（那套是五个 u32 + 两张表）。这里每项是：

| u8 type | 含义 | 后续 |
|---|---|---|
| 1 | 金币 | 客户端把 id 固定成 20007，再读 `u32` 数额 |
| 2 | 钻石 | id 20008，再读 `u32` |
| 3 | 徽章 | id 20006，再读 `u32` |
| 4 | 20005 | `u32` |
| 5 | 20004 | `u32` |
| 6 | exp | `u32`（无 id） |
| 6 | 道具 | 一个 `u32`，**高 16 位 = 道具 id，低 16 位 = 数量** |
| 7 | 精灵 | 同上，高 16 位是精灵 type id（内层 type 2，客户端按精灵建图标） |

6 和 7 的差别是「道具 / 精灵」，`0x420D`/`0x420F` 建图标时按内层 type 分支
（1 → `ItemManager::getItemTempleteByID`、2 → `TK_GerManager::getGerRealNameWithType`）。
把道具按 7 发，真机看到的是「获得 *1」+ 一格空白（`0x123f450` 的解析本身不报错，
只是拿精灵表去查道具 id）；按 6 发才显示 `获得 百变怪碎片*1`。

服务端的 `WriteDailySignReward` 把 `xml/sign` 的 `rewardvalue` 映射到这套 type：
20007→1、20008→2、20006→3，其余→6（**道具**；7 是精灵，见 §6 第 4 条）。

### 2.5 `cs_dSign_reSign` 0x420A / `sc_dSign_reSign` 0x420B（补签）

请求由 `PM_NewNodeDailyReward::commit @0x1985e2c` 发出：

```
u32 monthStartTime   // [layer+0x1d8]（findMonthData 命中的 PM_EveryMonthData+0x18）
u16 day              // [node+0x23c]，卡片上的“日”
```

客户端先自己用 `TK_RoleData` 的两个钻石字段（+0x88/+0x8c）和卡片 `price` 比，
不够就弹「钻石不足」；够了再发。应答 `sc_dSign_reSign @0x123ed1c`：

```
u8  status   // 1 = 成功；2 = 钻石不足（0x2370c28）；3 = 已经补签过（0x2379c58）
u16 n
n × p_rewardValue
u32 chips    // 与签到同款“获得游戏币”槽，补签不改筹码，回当前 ChipNum
```

`monthStartTime` 只用来定位“年/月”，服务端必须用它 + `day` 还原出完整日期：
`key = year*10000 + month*100 + day`。这样跨月补签（上月漏签）也不需要新协议。
服务端只接受 `key <= 今天` 的日期，并用 `mktime` 回读拒绝 31 号落在小月这类非法日期。

---

## 3. 数据表（`xml/sign`）

客户端与服务端读同一个文件。切片 1 只用到：

```xml
<sign day="10" type="1" price="5000">
    <reward rewardtype="1" rewardvalue="20008" rewardnum="5000" />
</sign>
```

- `day` 1..31，对应本地日历的“日”，**不是**累计天数。
- `price` 是这一天的补签钻石价（切片 2 用）。
- 31 行全部是 `rewardtype=1`，`rewardvalue` 是 `xml/item` id：
  20007 金币 / 20008 钻石 / 20006 徽章 / 其余进背包。
- 表尾的 `<senvenreward>`（7 天）和 `<rewardmouth>`（1..12 月）切片 2 再接入。

载入：`Catalog::LoadFrom` 按 `<sign ...>...</sign>` 块解析，块内
`<reward .../>` 进 `DailySignProto::rewards`。载入日志会多一行
`[catalog] 31 daily-sign days`。

---

## 4. 服务端模型

### 4.1 内存

`Role::daily_sign_days`：`unordered_set<uint32_t>`，键是本地 `YYYYMMDD`。

- `HasDailySign(day)`：当天是否已签。
- `RecordDailySign(day)`：插入并置 dirty；已存在返回 false。
- `HistroySignTotal` = set 大小；当月 bitmap / 当月天数 / `TodaySignedMon` 都由
  这个集合推出来，不需要另存计数。

切片 3 加的三个计数器（同样挂在 `Role` 上）：

- `seven_claimed` / `seven_streak`：本连签周期已发的 7 天箱次数、上次发奖时的
  连签长度。`SevenDayClaimable(streak)` / `ClaimSevenDay(streak)` 是唯一入口，
  连签断掉（`streak < seven_streak`）会先把计数清零。
- `daily_sign_months`：`YYYYMM -> 已领` 的 map，`MonthRewardClaimed(key)` /
  `ClaimMonthReward(key)`。
- `feed_day`：最后一次喂养的本地日期，`RecordDailyFeed(day)` 当天只成功一次。
- 切片 4 字段：`dsign_chips`（筹码钱包）、`dsign_pool_lv`（奖池等级，默认 1）、
  `dsign_pool_draws`（当前等级已抽次数）、`dsign_lottery_day` / `dsign_pool_left`
  （最近抽奖日期与当日剩余次数）、`dsign_lottery_dirty`。`DSignPoolLeftToday` /
  `DSignPoolLvUpLeft` / `DSignPoolMaxLevel` 是共享计算。
- 连签与当月已签天数都在 `World` 的匿名命名空间里算（`DailySignStreak` /
  `MonthSignedDays`），`OnDSignInfo` 与 `OnDSignGetSevenReward` 共用一份。

### 4.2 SQLite（切片 1 schema **v20**；切片 3 v21、切片 4 v45 见 §7.3 / §9.3）

```sql
CREATE TABLE IF NOT EXISTS daily_sign(
    role_id   INTEGER NOT NULL,
    day       INTEGER NOT NULL,       -- 本地 YYYYMMDD
    signed_at INTEGER NOT NULL DEFAULT (strftime('%s','now')),
    PRIMARY KEY(role_id, day));
```

- 迁移：`Repository::Migrate()` 的 `version < 20` 段；`kSchemaVersion = 20`。
- `SaveDailySigns`：dirty 时 `INSERT ... ON CONFLICT DO NOTHING`，跟 `SaveRole`
  同一个事务；`LoadDailySigns` 在 `LoadRoleByAccount` 里读回。
- 一条签到 = 一行；`累计签到` 是 `COUNT(*)`，跨月也不丢。

### 4.3 六个 handler

`World::OnDSignInfo`（0x4206）：

1. `LocalNow(now)` 得到本地 `year/month/mday/YYYYMMDD`；
2. 遍历集合中 `day/100 == year*100+month` 的项，拼 `signBitmap`（bit mday-1），
   数 `signedDays`；
3. `SevenConDays` = 从今天往回连续签到天数（今天没签就是 0）；
4. 只发**当前月**一条 `PM_EveryMonthData`（历史月/上月奖励后续再加）；
5. 其余槽位来自 `role` / `dsign_lottery`（`LeftDrawCount`/`PoolLv`/
   `PoolLvUpLeftTimes`/`ChipNum`）；**没有 status 字节**。

无角色时仍然发完整的空帧（`monthCount = 0`），因为解析器会无条件读完所有槽位。

`World::OnDSignSign`（0x4208）：

1. 今天已签 → `u8 2`（客户端「已经签到过」）；
2. 找不到当天 `xml/sign` 行 → `u8 2`；
3. `RecordDailySign(today)` + `GrantRewards(xml/sign 当天行)`；
4. `PushItems`（0x2975，有道具时）+ `PushCurrency`（金币/钻石/徽章）；
5. `SaveRole`（同事务写 `daily_sign`）；
6. 应答：`u8 1` + `u16 n` + n × p_rewardValue + `u32 role->dsign_chips`（筹码）。

`World::OnDSignReSign`（0x420A）：

1. 读 `{u32 monthStartTime, u16 day}`；用 `localtime(monthStartTime)` + `day`
   还原 `key`，并用 `mktime` 回读拒绝非法日期；
2. `key > 今天` → `u8 2`（服务端拒绝未来日期，客户端也不会发）；
3. 该 `key` 已签 → `u8 3`（「已经补签过」）；
4. 钻石 < 当天 `price` → `u8 2`（「钻石不足」，客户端自己也判一次）；
5. 扣 `price` + `GrantRewards` + `RecordDailySign(key)` + `SaveRole`；
6. 应答 status 1 + 奖励列表 + `u32 role->dsign_chips`；`PushItems` / `PushCurrency` 同签到。

`World::OnDSignGetSevenReward`（0x420C）：

1. `DailySignStreak` 算连签，`SevenDayClaimable` 不成立就回 `u8 2`（一字节）；
2. 成立则 `ClaimSevenDay` 记周期，`GrantRewards(<senvenreward>)` + `PushItems` +
   `SaveRole`；
3. 应答 `u8 1 + u16 n + n × p_rewardValue`（**没有 chips**）。

`World::OnDSignGetMonReward`（0x420E）：

1. 本地月 = `year*100+month`；`FindDailySignMonth(month)` 没有该行 → `u8 3`；
2. 该月已领 → `u8 2`；当月已签 < 2 天 → `u8 4`；
3. 否则 `ClaimMonthReward`，把 `rewardmouth` 的三列 `itemid*` 各发 1 个，并把
   `gertypeid` 解析出的精灵按 type 2（wire type 7）发 1 只；`SaveRole` 先落库
   拿到新 ger ID，再 `PushItems` + `PushGersNew`（0x28EA）+ `PushGerBookAcquired`
   （0x5AAC 等），应答 `u8 1 + u16 n + n × p_rewardValue`。

`World::OnDSignMarkMon`（0x4210）：`RecordDailyFeed(今天)` 成功 → `u8 1`
+ `SaveRole`，当天第二次 → `u8 2`。

三个 handler 都走 `WriteDailySignReward`（映射见 §2.4 的类型表），发奖后仍然
`PushItems`（0x2975 增量帧），不要改成 `sc_item_bag`。

---

## 5. 验收

### 5.1 `tools/vertical_slice.py`（每账号 +20 条；切片 4 是步骤 21d）

步骤 21/21b（放最后，因为签到/补签会改货币/背包）：

1. `cs_dSign_info` 一条当前月、bitmap=0、`history_total=0`、`today_signed=0`；
2. `cs_dSign_sign` 返回 `xml/sign` 当天行（测试直接读同一个 `xml/sign` 算期望），
   金币/钻石/徽章增量与奖励一致；
3. 道具奖励进背包，且有 `0x2975`（当天只有货币时反过来要求没有 0x2975）；
4. 同一天第二次回 status 2；
5. `cs_dSign_info` 变 `today_signed=1`、`history_total=1`、bitmap = `1<<(mday-1)`；
6. `cs_dSign_reSign` 补昨天：按 `xml/sign` 的 `price` 扣钻石、奖励与表一致；
7. 补签道具进背包并有 `0x2975`；
8. 同一天第二次补签回 status 3；
9. `history_total=2`，昨天在本月时 bitmap 多一位。

步骤 21c（切片 3）：10. 7 天箱对短连签回 status 2 且一字节都不多；
11. 月奖按当月已签天数走成功/status 4；12. 成功后奖励列表（含 type 7 精灵）、
背包、`claimed`、0x28EA（非零 ger ID）与 0x5AAC 解锁推送、重复回 2 全对；
13. 喂养 status 1 → 2。

步骤 21d（切片 4，7 条）：14. `0x4206` info 回每日 1 次抽奖/奖池 1 级/升级剩
3 次/chips=0，且 `xml/sign_lottery` 的 min/max/ctod/dtoc 对齐；15. `0x4212`
抽一条 level-1 奖励并推进 pool（left=0、up_left=2）且钱包/背包变化匹配；
16. 当天第二次 `0x4212` 回 2 且状态不变；17. `0x4216` type 1 按 dtoc 换筹码、
扣钻石并推 `0x277F`；18. `0x4214` 零投注/超额拒绝，有效投注按三连同号倍率
校验 `ChipNum - bet + payout` 与 ratio；19. `0x4216` type 2 按 ctod 换钻石并推
`0x277F`；20. 空/越界/未知 type 兑换回 2。

### 5.2 `tools/persistence_check.py`（阶段 21–26、55，+24 条；切片 3 是 23–26，切片 4 是 55）

1. 初始 info 空月；
2. 签到成功 + 数据库 `daily_sign` 恰好 1 行 + `user_version = 20`；
3. 同一天重复签回 2；
4. **SIGKILL** 重启后 bitmap / `today_signed` / `history_total` / 钻石金币不变；
5. 重启后重复签仍回 2；
6. 把钻石改成 0 后补签昨天：status 2，`daily_sign` 不写行；
7. 把钻石改回 100000 后补签：status 1、按 `price` 扣费、写一行；
8. **SIGKILL** 重启后补签日还在（`history_total=2`）、重复补签回 3、钻石不变。

### 5.3 真机（2026-11-10，`vsh11106`，`data/pkq.db`）

- 入口：主城悬浮页 `PM_NewDailyEntry` `(692,466)`（`frida_ui_text.py --nodes`）。
- 面板：标题「每日签到」、`2026-11`、周日起始的日历、31 张日卡、
  `累计签到: 0天`、底部「喂养累积奖励」条。
- 点 10 号卡（`(440,840)`）：服务端 `0x4208 in=0B -> out=12B`，
  日志 `[world] dsign role=1 day=20261110 rewards=1 ... diamond=5000`，
  顶栏钻石 `9382 → 14382`。
- 关面板再开（会重发 `0x4206`）：10 号卡变「已签」、`累计签到: 1天`。
- 再点 10 号卡：`[world] dsign ... already signed`，`0x4208` 回 1 字节 status 2。
- 点 9 号卡（`(243,807)`）→「补签提示 / 补签将会消耗200钻石，是否继续?」；
  点「继续」`(538,1404)`：服务端 `0x420a in=6B -> out=12B`，日志
  `[world] dsign ressign role=1 day=20261109 price=200 ... items=1 total=2`，
  顶栏钻石 `14382 → 14182`，背包 `20072` 从 0 → 10000。
- 关面板再开：9 号卡「已签」、`累计签到: 2天`。
- **注意**：补签/签到的奖励弹窗会被签到面板盖住（两个 handler 都走
  `TK_MessageList::showMessageDetail`，父节点是 null），真机只看到面板刷新；
  奖励本身已经到账（顶栏/背包/库都对），不是服务端漏发。

---

## 6. 坑

1. **`sc_dSign_info` 没有 status**：第一字段 `u32 BirthDay`。写一个 `u8 status`
   会让整个月份列表错位。
2. **`startTime` 必须是当月**：`findMonthData` 只按 `tm_year/tm_mon` 匹配，
   日期差一天没关系，月份差一天就不是同一条。
3. **日卡奖励不在线上**：客户端从自己的 `xml/sign` 画卡片，服务端只发
   bitmap/已签天数；不要试图在 info 里塞 31 份奖励。
4. **`p_rewardValue` 的 6/7 都是打包 u32**（id<<16|count），不是
   `{u16 id,u16 count}`；写反了会变成道具 id = 数量。更要命的是 6 = 道具、
   7 = 精灵：道具按 7 发时面板不崩，只是「获得 *1」+ 一格空白（真机抓到过，
   `0x420D`/`0x420F` 按内层 type 1/2 分别走 ItemManager / TK_GerManager）。
5. **签到奖励是“发完即走”**：`sc_dSign_sign` 不会改客户端的 bitmap；面板要
   重开（重发 0x4206）才显示「已签」。签完立刻截图会看到「可领取」，那是
   客户端的瞬时状态，不是服务端漏存。
6. **登录时就会发 0x4206**：`TK_SceneLoading::initDataOnFrame` 里发，服务端
   必须能答复，否则初开面板是空的。
7. **补签的 `monthStartTime` 只是“年/月”载体**：`PM_EveryMonthData+0x18` 是
   当月任意一天的 unix 秒，`day` 才是“日”；只按 `startTime` 的 `tm_mday` 会
   签错天。
8. **补签也必须落 `daily_sign` 的完整日期**（`YYYYMMDD`），不能只存 `day`，
   否则跨月会重复/串月。
9. **这个 CCB 里有点不到的按钮**：`m_pMenuItemSevenDay`（+0x260）和
   `m_pFeedMenuItem`（+0x2c8）被别的节点压住，手指点不到（7 天箱落在抽奖图标
   边上且没有可点区域，喂养按钮和月奖 `领取` 几乎重叠，点下去一律发 0x420E）。
   真机验收用 `tools/frida_dsign_box.py` 调对应的 `cs_*` 函数，不要花时间挪坐标。
10. **7 天箱的 `streak` 只有「今天已签」才非 0**：今天的卡没签时 `SevenConDays`
    发 0，`0x420C` 一律回 2 —— 这是客户端的语义（断一天就归零），不是漏算。

---

## 7. 切片 3（7 天箱 / 月奖 / 喂养，已落地，schema v21）

### 7.1 协议（逐字段见 `PROTOCOL_REAL.md` 追加十三）

| 请求 | 应答 | 形状 |
|---|---|---|
| `cs_dSign_get_sevenReward` 0x420C（空体） | 0x420D | `u8 status` + `u16 n` + `n × p_rewardValue`，**没有 chips 尾巴**；status≠1 只发一个字节（解析器立刻 return） |
| `cs_dSign_get_monReward` 0x420E（空体） | 0x420F | 同上；status 2 = 已经领取、3 = 没有该月信息、4 = 签到天数不足最低奖励 |
| `cs_dSign_mark_mon` 0x4210（空体） | 0x4211 | `u8 status`，只有 2 弹「已经签到过」 |

### 7.2 服务端规则

- **7 天箱**：`DailySignStreak()`（见下）算出连签天数，`streak/7` 是已经该发的
  周期数；`role.seven_claimed` 记已领周期、`seven_streak` 记领取时的连签长度。
  连签断掉（`streak < seven_streak`）就把两个计数器清零重来。奖励取
  `xml/sign <senvenreward>`（本表 3 条道具 81/84/63），改表即改奖励。
- **月奖**：每个本地月（`YYYYMM`）只能领一次（`dsign_month`），门槛是
  **当月已签 >= 2 天**（`kDSignMonthMinDays`）。2 这个数来自客户端自己的进度条
  最低档：`changeMonthRewardBox` 在 `signedDays <= 1` 时画 `0/2`，>6 画 `0/8`，
  >14 画 `0/10`（`0x1249f58` / `0x124a214` / `0x1249cdc`）；`rewardmouth` 行
  本身没有档位列，所以服务端只做「最低档」这一道闸，一次发该月三件碎片。
  `itemid/itemid1/itemid2` 是 `xml/item` 的碎片 id（11 月 = 4935 + 4931×2），
  每列发 1 个；`gertypeid`（37350，`xml/supergeneral` 小百变怪）由
  `FindAnyGer` 解析，按奖励 type 2（wire type 7，`id << 16 | count`）发 1 只
  精灵并写入 `ger` 表。`sc_dSign_info` 的 `serverMonthRewardArray` 仍只放三件
  碎片：客户端用它画月奖盒子的道具图标，精灵只出现在 0x420F 的奖励列表里。
- **喂养**：`cs_dSign_mark_mon` 一天只记一次（`dsign_progress.feed_day`），
  回 status 1；当天第二次回 2。它只是「今天喂过」的上报，喂养本身的进度属于
  另一套（面板底部那条读的是 0x42CD 系列，本切片不碰）。

`sc_dSign_info` 跟着改了两处：月份行的 `+0x22 monthRewardClaimed` 现在回
`MonthRewardClaimed(YYYYMM)`；`monthRewardCount × p_rewardValue` 现在发当月
`<rewardmouth>` 的三件碎片（客户端用**这个**数组画月奖图标，自己的 xml 只用来
画精灵和大头贴）。

### 7.3 SQLite（schema **v21**）

```sql
CREATE TABLE IF NOT EXISTS dsign_progress(     -- 7 天箱 + 喂养
    role_id       INTEGER PRIMARY KEY,
    seven_claimed INTEGER NOT NULL DEFAULT 0,  -- 本连签周期内已发次数
    seven_streak  INTEGER NOT NULL DEFAULT 0,  -- 上次发奖时的连签长度
    feed_day      INTEGER NOT NULL DEFAULT 0); -- 最后一次喂养的本地 YYYYMMDD
CREATE TABLE IF NOT EXISTS dsign_month(        -- 月奖
    role_id INTEGER NOT NULL,
    month   INTEGER NOT NULL,                  -- 本地 YYYYMM
    claimed INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY(role_id, month));
```

两张表都跟 `SaveRole` 同一个事务，`LoadRoleByAccount` 里读回；dirty 位分别是
`daily_sign_progress_dirty` / `daily_sign_months_dirty`。

### 7.4 验收

`tools/vertical_slice.py` 步骤 21c（4 条）：7 天箱对 2 天连签回 status 2 且
不发包；月奖按 `signed_days>=2` 走「成功」或「status 4」两条真分支（不比日期），
成功时奖励列表（多一条 `(7, 37350)`）/背包/`claimed`/重复回 2，以及新精灵
`0x28EA`（ger ID 非零）和 `0x5AAC` 图册解锁行全查；喂养 status 1 → 2。
脚本还改了 `sign_day_rewards` 的映射（道具 6 而不是 7），这一步同时守住了 §6.4。

`tools/persistence_check.py` 阶段 23–26（+10 条）：

1. 往 `daily_sign` 直接补齐 5 天（相当于补签）→ 重启 → `SevenConDays=7`；
2. `0x420C` 发 `<senvenreward>` 三件、`dsign_progress=(1,7)`、背包各 +1；
3. 同一连签再领回 2；
4. SIGKILL 后仍回 2、钻石没变；
5. 月奖：`signed_days=7` → status 1、三件碎片 + 精灵 `(7,37350)`、`ger` 表该
   `type_id` 行数 +1、`dsign_month.claimed=1`、重复回 2；
6. SIGKILL 后 `claimed` 与新增的精灵行都还在、再领回 2；
7. 喂养：status 1 → 2，`feed_day` = 今天，SIGKILL 后仍回 2；
8. 删掉本月的 `daily_sign` 行和 `dsign_month` 行 → 重启 → 月奖回 4 且不发奖、
   不写行。

### 7.5 真机（2026-11-10，`vsh11106`，`data/pkq.db`，schema v21）

- 面板坐标：签到入口 `(692,466)`；月奖 `领取` 那只手 `(935,1750)`；面板 `✕`
  `(1026,488)`；月奖进度条 `0/2`+`8000`+碎片图标在 `y≈1630`；`抽奖`（777，
  ChipNum=0 → `x0`）`(109,1444)`；`规则` `(773,1445)`。
- 月奖：点 `领取` → `0x420e in=0B -> out=18B`，日志
  `[world] dsign month role=1 month=202611 signed=7 rewards=3 items=3 ger=37350(not modelled)`（历史引文，已更新；见下行说明），
  面板弹三条「获得 百变怪碎片*1 / 珍珠兽碎片*1 / 珍珠兽碎片*1」；再点回 status 2
  （1 字节）。（以上是 2026-11-10 接入月奖精灵前的历史记录；接入后日志为
  `rewards=4 ... gers=1`，0x420F 还会带一条 type 7 精灵奖励。）
- 7 天箱：`m_pMenuItemSevenDay` 被抽奖入口盖住点不到（见 §6.9），用
  `tools/frida_dsign_box.py --cmd seven` 直接调 `cs_dSign_get_sevenReward
  @0x123f390`（等价于点按钮）：`0x420c in=0B -> out=18B`，日志
  `[world] dsign seven role=1 streak=7 cycle=1 rewards=3 items=3`，面板弹
  「获得 5星一转礼盒*1 / 5星二转礼盒*1 / 五星符文盒*1」。
- 喂养：`tools/frida_dsign_box.py --cmd feed` 两次 →
  `[world] dsign feed role=1 day=20261110` 然后 `already fed`；第二次客户端顶部
  绿条显示「已经签到过」（0x4211 status 2 的文案），`0x4211` 只回 1 字节。
- 上一次（用 type 7 发道具时）同一个 7 天箱弹出的是**空格子**「恭喜主人获得」，
  改 6 之后才变成上面那三行带名字的文案 —— 这是切片 3 抓到的真 bug（切片 1–2
  的补签道具也一起修好了）。
- `frida_ui_text.py --nodes` 能看到节点但看不到名字：面板成员表已补进
  `PROTOCOL_REAL.md` 追加十三（`m_pGetMenuItem` = +0x2d8、`m_pFeedMenuItem` =
  +0x2c8、`m_pMenuItemSevenDay` = +0x260 …）。

---

## 8. 还没做（下一刀候选）

1. 切片 4 的 arm64 原 UI 验收（抽奖池面板是死 UI；老虎机/兑换入口尚未真机复验）。
2. ~~月奖的精灵（`gertypeid` 37350，supergeneral）~~ **已接入**：
   `OnDSignGetMonReward` 按 type 7 发精灵（`FindAnyGer` 解析、`ger` 表落库），
   `vertical_slice` 步骤 21c 与 `persistence_check` 阶段 24 已补断言（§7.2/§7.4）。
3. 月奖的档位（2/7/15/25 天）：现在只按最低档发三件碎片；真游戏的档位差
   大概率体现在 `senvenreward`/`rewardmouth` 的其它列里，本客户端的 xml 没有，
   要做得先找别的版本的表对一下。

旧的 **113「登陆礼包」**（`PM_DailyRewardDataManager`，0x50DD/0x50E0）是另一套
月签到 + 累计签到，已落到独立规格 `M15_LEGACY_SIGN.md`（schema v47：`legacy_sign` /
`legacy_sign_sum`），与 818 新签到的表和状态互不影响。

---

## 9. 切片 4（老虎机 / 抽奖池 / 筹码兑换，已落地协议级，schema v45）

2026-12-20。数据来自 `xml/sign_lottery`：
`<lotteries min="0" max="1000" ctod="9" dtoc="0.1">`，下面 6 个
`<lottery typeid="1..6">` 各带若干 `<reward id type itemid num>`；
`catalog.cpp` 解析成 `DailyLotteryLevelProto` 列表，`typeid` 为奖池等级。

### 9.1 协议

| 请求 | 应答 | 形状 |
|---|---|---|
| `cs_dSign_draw` 0x4212（空体） | 0x4213 | `u8 status`；成功时 `u8 rewardIndex`（1-based）+ `u16 poolLv` + `u16 1` + `p_rewardValue` + `u16 leftDraw` + `u16 poolLvUpLeft`；失败仅 1 字节 |
| `cs_dSign_laohuji` 0x4214 `{u32 bet}` | 0x4215 | `u8 status`；成功时 `u16 3` + 3×`u8` 图案（1..7）+ `u32 ratio×100` + `u32 payout` |
| `cs_dSign_convert_chip` 0x4216 `{u8 type, u32 amount}` | 0x4217 | `u8 status`；成功时 `u32 chipDelta`（负数按补码）+ `u8 reserved(=type)` + `u32 diamondDelta` |

`ResponseCommandFor` 已显式补三条映射。

### 9.2 规则

- **抽奖池**：每天 1 次（`dsign_lottery_day` + `dsign_pool_left`），
  `dsign_pool_lv` 从 1 开始，每抽 3 次升 1 级（最多 6 级），
  `DSignPoolLvUpLeft` = `3 - (pool_draws % 3)`（满级回 0）。
  当前等级奖励用 `mt19937_64` 确定性选一行（seed 来自 role/day/lv/draws），
  发奖走 `GrantRewards`，`dsign_lottery_dirty = true` + `SaveRole`。
- **老虎机**：`bet` 必须 `>0`、`<= max(1000)` 且 `<= dsign_chips`，否则 status 2。
  3 个滚轮各自均匀 1..7；三个相同则 `payout = bet * symbol`，否则 0；
  `ratio×100 = payout * 100 / bet`；钱包按 `chips = chips - bet + payout`。
- **兑换**：`type 1` 钻石→筹码，`chips += floor(amount * dtoc)`，扣
  `amount` 钻石；`type 2` 筹码→钻石，`diamond += floor(amount * ctod)`，扣
  `amount` 筹码；数量为 0、越界、未知 type 或余额不足回 status 2。
  `chipDelta` 对 type 2 写负数补码，`reserved` 回 type，`PushCurrency` 更新钻石。
- **池面板死 UI**：`PM_LayerDailyRewardPool` 在 shipped client 里没有 `create()`
  调用者，故 0x4212 只能协议级覆盖；不删节点、不做 Frida 伪造。

### 9.3 SQLite（schema **v45**）

```sql
CREATE TABLE IF NOT EXISTS dsign_lottery(
    role_id  INTEGER PRIMARY KEY,
    chips    INTEGER NOT NULL DEFAULT 0,
    pool_lv  INTEGER NOT NULL DEFAULT 1,
    pool_draws INTEGER NOT NULL DEFAULT 0,
    draw_day INTEGER NOT NULL DEFAULT 0,   -- 最近抽奖本地 YYYYMMDD
    pool_left INTEGER NOT NULL DEFAULT 1);  -- 当日剩余次数
```

v44→v45 迁移 `CREATE TABLE IF NOT EXISTS`；`LoadRoleByAccount` 读回，
`SaveRole` 同事务只在 `dsign_lottery_dirty` 时 upsert 并清 dirty。

### 9.4 验收

- `vertical_slice` 步骤 21d 新增 7 条（见 §5.1），两个 fresh DB 均
  **330 PASS ×2**；
- `persistence_check` phase 55 新增 5 条：抽奖写 `dsign_lottery` 行、兑换
  100 钻→10 筹码、投注 5 按 `ChipNum - bet + payout`、2 筹码→18 钻、
  SIGKILL 后 `dsign_lottery`/筹码/钱包/背包保持且再抽回 2；
  `SCHEMA_VERSION=45`；v38→v45 迁移额外 DROP/检查 `dsign_lottery`；总
  **218 PASS**；
- `--self-test` 新增 3 条 `ResponseCommandFor`，ctest 1/1；
- **未做 arm64 原 UI 验收**（见 §1/§8 第 1 条）。
