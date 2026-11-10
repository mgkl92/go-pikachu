# M15 新签到（xml/sign）

> 状态：**切片 1–2 已落地并真机验证**（`0x4206` 信息 + `0x4208` 签到 +
> `0x420A` 补签，schema v20）。
> 面板是主城悬浮页的 **818「新签到」**（`PM_NewDailyEntry`，图标
> `new_btn_loginreward_new.png`），数据管理者 `PM_NewDailyRewardDataManager`，
> 界面 `PM_NewDailyRewardMainLayer`（`ccbfiles/gui_reward_daily_new.ccbi`）。
> 不是 113「登陆礼包」（那一套是 `PM_DailyRewardDataManager` 的
> `0x50dd/0x50e0`，本文件最后一节说明为什么先不做）。

---

## 1. 目标与边界

**目标**：打开面板能看到当前月的日历、当天可签到；点当天卡片发一次
`cs_dSign_sign`，服务端按 `xml/sign` 的当天行发奖、把日期落库；点过去的「补签」
卡片发 `cs_dSign_reSign`，按该天 `price` 扣钻石并补发奖励；重开面板卡片变
「已签」、`累计签到` +1；重复操作分别回「已经签到过」/「已经补签过」。

**尚未做**：

| 功能 | 命令 | 原因 |
|---|---|---|
| 7 天累计奖励 | `cs_dSign_get_sevenReward` 0x420C | 需要已领位图（连签天数已经在下发） |
| 上月累计奖励 | `cs_dSign_get_monReward` 0x420E | 需要 `rewardmouth` 与次月领取状态 |
| 喂养（蛋） | `cs_dSign_mark_mon` 0x4210 | 另一套每日计数，独立于签到 |
| 老虎机 / 筹码 | `cs_dSign_laohuji` 0x4214、`cs_dSign_draw` 0x4212、`cs_dSign_convert_chip` 0x4216 | 玩法独立，性价比低 |

`sc_dSign_info` 里对应的槽位（7 天、上月奖励、筹码、抽奖次数）一律发 0，
客户端显示 0 不会崩；点击未实现的按钮只会发到生成器的零值桩。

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
| 7 | 道具 | 一个 `u32`，**高 16 位 = 道具 id，低 16 位 = 数量** |

服务端的 `WriteDailySignReward` 把 `xml/sign` 的 `rewardvalue` 映射到这套 type：
20007→1、20008→2、20006→3，其余→7。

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
u32 chips    // 与签到同款“获得游戏币”槽，补签不发筹码，写 0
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

### 4.2 SQLite（schema **v20**）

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

### 4.3 三个 handler

`World::OnDSignInfo`（0x4206）：

1. `LocalNow(now)` 得到本地 `year/month/mday/YYYYMMDD`；
2. 遍历集合中 `day/100 == year*100+month` 的项，拼 `signBitmap`（bit mday-1），
   数 `signedDays`；
3. `SevenConDays` = 从今天往回连续签到天数（今天没签就是 0）；
4. 只发**当前月**一条 `PM_EveryMonthData`（历史月/上月奖励后续再加）；
5. 其余槽位 0；**没有 status 字节**。

无角色时仍然发完整的空帧（`monthCount = 0`），因为解析器会无条件读完所有槽位。

`World::OnDSignSign`（0x4208）：

1. 今天已签 → `u8 2`（客户端「已经签到过」）；
2. 找不到当天 `xml/sign` 行 → `u8 2`；
3. `RecordDailySign(today)` + `GrantRewards(xml/sign 当天行)`；
4. `PushItems`（0x2975，有道具时）+ `PushCurrency`（金币/钻石/徽章）；
5. `SaveRole`（同事务写 `daily_sign`）；
6. 应答：`u8 1` + `u16 n` + n × p_rewardValue + `u32 0`（筹码）。

`World::OnDSignReSign`（0x420A）：

1. 读 `{u32 monthStartTime, u16 day}`；用 `localtime(monthStartTime)` + `day`
   还原 `key`，并用 `mktime` 回读拒绝非法日期；
2. `key > 今天` → `u8 2`（服务端拒绝未来日期，客户端也不会发）；
3. 该 `key` 已签 → `u8 3`（「已经补签过」）；
4. 钻石 < 当天 `price` → `u8 2`（「钻石不足」，客户端自己也判一次）；
5. 扣 `price` + `GrantRewards` + `RecordDailySign(key)` + `SaveRole`；
6. 应答 status 1 + 奖励列表 + `u32 0`；`PushItems` / `PushCurrency` 同签到。

---

## 5. 验收

### 5.1 `tools/vertical_slice.py`（每账号 +9 条）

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

### 5.2 `tools/persistence_check.py`（阶段 21 + 22，+8 条）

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
4. **`p_rewardValue` 的 type 7 是打包 u32**（id<<16|count），不是
   `{u16 id,u16 count}`；写反了会变成道具 id = 数量。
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

---

## 7. 下一刀（切片 3 候选，按性价比）

1. **7 天累计 `cs_dSign_get_sevenReward` 0x420C**：`SevenConDays` 已经在发，
   奖励表是 `xml/sign` 的 `<senvenreward>`（3 条），需要一个已领标记。
2. **上月累计 `cs_dSign_get_monReward` 0x420E**：`rewardmouth` 12 行 +
   `<reward mouth=... itemid/itemid1/itemid2/gertypeid>`；领取后写“已领”。
3. **喂养 `cs_dSign_mark_mon` 0x4210**：底部那条「喂养累积奖励」的进度。
4. 老虎机/筹码整条线（`0x4212/0x4214/0x4216`）性价比最低。

旧的 **113「登陆礼包」**（`PM_DailyRewardDataManager`，0x50DD/0x50E0）是另一套
月签到 + 累计签到，协议已解（`sc_sign_reward_info` 有 status、两张
`PM_SingleSignReward` 列表；`sc_sign_reward` 多一个 type/day），但入口在悬浮页
第二屏、且与新签到功能重叠，**本会话不实现**；要做得另开一篇规格。
