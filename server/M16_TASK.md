# M16 任务（xml/task, PM_TaskSystemInterface）

> 状态：**切片 1–5 已落地**（`cs_task_get_info` 0x4E87 + `cs_task_operate` 0x4E89，
> 六类下发 + 领取状态机 + 奖励走 `GrantRewards`/item 帧；切片 2 = **活跃度宝箱**
> （`xml/task_box` 5 档 × 4 个等级段 = `xml/task` 70001–70020，条件 `2222` 活跃度）
> + 日常条件 `2011`（竞技场挑战）+ **每日重置**（v23）；切片 3 = **日常计数器**
> `role_daily`（v24）+ 条件 `131` 购买体力 / `145` 消耗钻石 + 把成组道具的同步从
> 0x2975 拆到 **0x2976**（重复 append 会让 `getItemEntityCount` 翻倍，见 §2.7）；
> 切片 4 = **世界首领时段** `3004`（12:30–13:30）/ `3003`（20:00–21:00），
> `role_daily(key=3/4)` 在打架当下判窗口，加 `PKQ_DAILY_CLOCK=HH:MM` 时钟探针；
> 切片 5 = **任务变化推送** 0x4E8C（计数器一动就推受影响的日常行 + 20 个宝箱行，
> 开着的面板/宝箱当场刷新，不用冷启动，见 §2.8/§2.9）；切片 6（2026-12-20）=
> **成长主线任务** `PM_SevenGrowManager` 0x4011/0x4013 + `xml/maintasks` 331 行 +
> schema v44 `maintask_claim`（§2.10），与教程位图 0x4015/0x4017 及 `xml/growtask`
> 的 7 天 `cs_payGuide_seven_*` 链都不是同一条；切片 7（2026-12-20）=
> **114 成就**（`xml/task` type 3，205 行）补齐服务端条件判定与 `0x4E8C` type-3
> 去重推送，复用本协议与既有 `task` 表，无 schema 变更（详见 `M34_ACHIEVEMENT.md`）。
> 切片 8（2026-12-22）补 **日常条件 `3009` 好友送体力 / `600` 家园种植**：
> `3009` 复用 `role_daily` key 6（好友送体力单送/一键送已计数），`600` 在
> `cs_homestead_seeding` 成功时写 key 27；两条都在计数后推 `0x4E8C`，失败/重复
> 请求不增加进度。无 schema/协议改动，详见 `M52_TASK_COUNTERS.md`。
> 切片 9（2026-12-24）补 **日常条件 `900` 卡洛斯 / `902` 巨龙遗迹**：
> `cs_carlos_sign`（0x39D1 报名成功）与 `cs_carlos_relic_sign`（0x3A0D 报名成功）
> 分别写 `role_daily` key 29/30，并推 `0x4E8C` 的两条对应日常行；无 schema/协议
> 改动，详见 §2.11。
> 面板：成就/任务窗 `PM_LayerAchievementWnd`（功能号 101）与主线任务页
> `PM_LayerTaskMain`（5 个页签 = `xml/task` 的 `display` 1/3/4/5/6），数据管理者
> `PM_TaskSystemInterface`，表 `xml/task` 308 行。

---

## 1. 目标与边界

**目标**：打开任务面板能看到六类任务列表、每条显示进度与「可领取/已领取」；
点「领取」发一次 `cs_task_operate`，服务端校验条件、发奖、把状态落库；重复领取被拒；
重启后领取标记还在。

**切片 2 目标**：每日任务页底部五个**活跃度宝箱**按当前活跃度显示 close/open/empty，
点盒子弹出该档奖励预览，预览里的「领取」发**同一条** `cs_task_operate`，服务端按
`xml/task` 的宝箱行发奖；领过的盒子变空（4）；第二天日常任务与宝箱重新可领。

| 条件 type | 含义 | 状态 |
|---|---|---|
| `300` | 等级达到（`value` = 等级） | **实现**（读 `role.level`） |
| `104` | 通关整章（`target` = 章节 id 1001–1100） | **实现**（复用 `ChapterCompleted`） |
| `2222` | 活跃度达到（`value` = 活跃度） | **实现**（读背包 `20038` 的数量，切片 2） |
| `2011` | 在竞技场中挑战 N 位对手（`value` = 场次） | **实现**（读今日 `arena_daily.used`，切片 2） |
| `3004`/`3003` | 12:30–13:30 / 20:00–21:00 挑战一次世界首领 | **实现**（打架时判本地时分 → `role_daily(key=3/4)`，切片 4，§2.8） |
| `800`/`801`/`802`/`803` | 膜拜赠礼/收集精灵/收集装备/好友切磋（type 6） | **实现**（M31，`role.worship_task_*` / 背包 / 消耗） |
| `125`/`130`/`131`/`145` | 膜拜 / 活动中心领体力 / 买体力 / 消耗钻 | **实现**（`role_daily` / 膜拜计数） |
| `3009` | 向 N 位好友赠送体力（`value` = 5/10/15/20） | **实现**（复用 `role_daily` key 6，切片 8） |
| `600` | 在家园进行 1 次种植 | **实现**（`cs_homestead_seeding` 成功写 key 27，切片 8） |
| `140`/`115` | 充值 / 符文 | 桩（充值无客户端协议；符文争夺战仅 `cs_stone_info` 基础帧） |
| `601` | 挑战 1 次家园首领 | **实现**（`cs_homeboss_attack` 成功写 key 28，M53） |
| `900`/`902` | 成功参与卡洛斯 / 巨龙遗迹 1 次 | **实现**（报名成功写 key 29/30，切片 9） |
| `901`/`903`/`950` | 卡拉狄加 / 双子 / 排位赛（双排） | 桩：`901`/`903` 协议族已取证冻结（切片 27/59，无单机闭环）；`950` 双打联赛已实现（切片 16），但日常计数尚未接入 |
| `2001`/`2002`/`2005`/`2012`/`2202`/`2203` | 战力/竞技场名次/同时出战/招财/世界首领午/晚伤害排名 | **实现**（type 3 成就，M34；2005 只出 1 只精灵故进度 1） |
| `409`/`2201`/`2207`/`2208`/`2224`/`2225` | 完美精炼/小伙伴/精灵1·2·3转/VIP | 桩：服务端无对应模型，诚实进度 0（M34） |

**仍未做**：

| 功能 | 命令 | 原因 |
|---|---|---|
| `xml/growtask` 7 天成长任务 | `cs_payGuide_seven_*`（0x3dbf/0x3dc1/0x3dc4/0x3dc5/0x3dc7） | 371 行 / 7 个 `day` 组，属于 `PM_SevenGrowManager` 的 7 天乐链而不是 0x4011/0x4013 主线链；尚未接 |
| 仍为桩的日常条件 | 见 §1 状态表与 §4 | `115` 符文争夺战只有 `cs_stone_info` 基础帧；`140` 充值无客户端本地上线协议；`901`/`903` 无单机闭环；`950` 双打联赛已实现但未写日常计数 |

> 成长主线任务（`xml/maintasks` 331 行，0x4011/0x4013）已在**切片 6** 实现（§2.10）。

### 2.1 命令对

| 请求 | 处理函数 | 应答 | 解析函数 |
|---|---|---|---|
| `cs_task_get_info` 0x4E87（空体） | `@0x1bf99a4` | 0x4E88 | `PM_TaskSystemInterface::sc_task_get_info @0x1bfb170` |
| `cs_task_operate` 0x4E89（`{u8 op, u32 taskId}`） | `@0x1bf9a6c` | 0x4E8A | 四个层各解析一遍（见 2.3） |

`cs_task_get_info` 的请求体真的是空的：`WriteBegin / WriteUINT8(0) /
WriteUINT16(0x4E87) / WriteEnd`，并把期望回应 0x4E88 写进 `SocketRequest+0x20`。
`cs_task_operate` 写 `WriteUINT8(op)` 再 `WriteUINT32(taskId)`。

### 2.2 `sc_task_get_info`（0x4E88，**没有 status 字节**）

`PM_TaskSystemInterface::sc_task_get_info @0x1bfb170` 是**六段同构循环**，每段先
`ReadUINT16(&count)`，再 `count` 次 new 一个 `PM_TaskServerData`、调用它的
`read(SerBuffer*)`（vtable `+0x40`），插进一个 `std::map<u32, PM_TaskServerData*>`
并 `CCArray::addObject` 到**第 N 个成员数组**。最后按同样顺序六次
`PM_TaskServerData::sortTask`。

`PM_TaskServerData::read @0x1bf8110` 只有三条读：

```
u32 taskId  -> +0x18
u8  status  -> +0x1c
u32 value   -> +0x20      // 当前进度
```

六段的归属由**数组偏移**确定，而数组偏移又能被 getter/add 函数反查（这一步是
切片 1 唯一的推断风险，所以列全证据）：

| 线上顺序 | 数组偏移 | 名字 | 证据 |
|---|---|---|---|
| 1 | `+0xa0` | main | `addMainTaskData @0x1bfbc9c` / `getMainTaskDataById @0x1bfbfd4`（map `+0xa8`） |
| 2 | `+0xd8` | daily | `addDailyTaskData @0x1bfbae4` / `getDailyTaskDataById @0x1bfbf08`（map `+0xe0`） |
| 3 | `+0x68` | achievement | `getAchievementArray @0x1bfa9d4` / `deleteAchievementTaskDataById @0x1bfc7e4` |
| 4 | `+0x110` | union | `getUnionTaskDataById @0x1bfbf4c`（map `+0x118`） |
| 5 | `+0x180` | **wor** | `getWorTaskDataById @0x1bfc018`（map `+0x188`） |
| 6 | `+0x1b8` | **positive** | `deletePositiveTaskDataById @0x1bfc574` |

**§5 早先记的「main/daily/achievement/union/positive/wor」顺序是反的**：线上第 5 段
是 `wor`、第 6 段是 `positive`。按错的顺序发，用户看不出来（这两类在本表里分别
17/0 条），但对不上号。

`type` → 数组/语义的权威表在 `getTaskCountByType @0x1bfa954` 与
`getTaskServerData(u32 taskId, u16 type) @0x1bfc0e0` 里，两张表一致：

```
1 -> main(+0xa0)   2 -> daily(+0xd8)   3 -> achievement(+0x68)
4 -> union(+0x110) 6 -> wor(+0x180)    7 -> positive(+0x1b8)
5 没有分支（返回 0），所以 7 才是 positive
```

`xml/task` 308 行的 `type` 分布：2 = 76（日常）、3 = 205（成就/任务页签）、
4 = 10（公会）、6 = 17（家园/收集）、**没有 1 和 7**。

段内顺序无所谓：六段末尾都会 `PM_TaskServerData::sortTask(CCArray*, bool)` 重排，
所以服务端按表的自然顺序发就行。

### 2.3 `sc_task_operate`（0x4E8A）

有四个解析者，合起来才能确定布局：

| 函数 | 读到哪 |
|---|---|
| `PM_TaskSystemInterface::sc_task_operate @0x1bfc134` | `u8`(type) `u32`(taskId) `u8`(status) → `getTaskServerData(taskId,type)` → `setStatus(status)`（写入 `PM_TaskServerData+0x1c`） |
| `PM_LayerTaskMain::sc_task_operate @0x1821100` | `u8` `u32`，`cmp` 第 1 个字节和 `this+0x1f0`（当前页签）决定是否 `CCTableView::reloadData`，然后 `SkipUINT8` + `u16 n` + `n × p_rewardValue` 建奖励图标 |
| `PM_LayerAchievementWnd::sc_task_operate @0x1346dac` | 同上：`u8` `u32` `SkipUINT8` `u16 n` + 奖励 |
| `TK_LayerUnionOrz::sc_task_operate @0x1d61ca4` | `u8` `u32` `u8`（1/2/3/4 分支）`u16 n` + 奖励 |

所以：

```
u8  type      // 任务的 type（1/2/3/4/6/7），客户端用它选 map 找任务
u32 taskId
u8  status    // 新状态，客户端直接覆盖本地 PM_TaskServerData::status
u16 count
count × p_rewardValue
```

**没有第二个 status 字段**：所以「领取成功」和「任务状态变成已领取」是同一个字节，
成功必须回 **2**（已领取）而不是 1（1 是可领取，会让按钮又亮起来）。
拒绝时回当前状态 + `count = 0`，四个解析者都能接受（奖励弹窗空）。

### 2.4 status 枚举（真机实测，五值全量过）

`PM_TaskServerData+0x1c`。两个 cell 的实现给了骨架，真机给了终判：

| 值 | 含义 | 每日任务 cell（`PM_NodeTaskItem::onResetWnd @0x1b2c3c0`） | 个人成就 cell（`PM_LayerAchievementItem::onResetWnd @0x134520c`） | 真机 |
|---|---|---|---|---|
| 0 | **不是合法状态** | 按钮写字「未知状态」(`0x23e1908`) | 没有 case，落在 CCB 默认（恰好是个「领取」按钮） | 每日页灰按钮「未知状态」；成就页却出「领取」，点了被服务端拒 |
| 1 | 可接受（接任务） | 按钮写字「可接受」(`0x23e18d8`) | `m_pNodeOnGoing`(+0x230) 可见 | 卡片上什么都没有 |
| 2 | **进行中** | 走 `getTaskCondition` 分支，按钮标题变成 `1/1` 进度 | `m_pNodeOnGoing` 可见 | 卡片右侧 `1/1`，无按钮 |
| 3 | **可提交 = 可领取** | 按钮写字「可提交」(`0x23e18e8`) | 播 `Default Timeline` 动画 | **「领取」按钮**，点了发 `0x4E89` |
| 4 | **已完成 = 已领取** | 按钮写字「已完成」(`0x23e18f8`) | `node_Commit`(+0x210) 可见 | 绿色**「已领取」** |

节点→CCB 名字（`onAssignCCBMemberVariable @0x13447a0`）：`+0x228 m_pNodeButton`、
`+0x230 m_pNodeOnGoing`、`+0x210 node_Commit`、`+0x238 m_pCommitBtn`。

所以服务端只用三个值：**进行中 2 / 可领取 3 / 已领取 4**。`cs_task_operate` 领成功后
回 **4**（回 2 会渲染成一条 `1/1` 进度线，看着像没领）。

> 踩过的坑：第一版按「1 = 可领取」实现，真机上恰好是**反的**——状态 1 在成就页
> 不画任何按钮，而状态 0（非法值）反而因为落到 CCB 默认态而画了一个「领取」按钮，
> 于是所有没完成的任务都能点（点了被服务端拒），真正能领的那张却没按钮。
> 用 `PKQ_TASK_PROBE` 把五个值一次性摆到同一屏上，一眼就看出来了（§6）。

### 2.5 `xml/task` 的行

```xml
<task id="20001" type="3" display="6" name="冲级狂人 I" quality="2"
      description="等级达到10级" distype="1" sort="1" changePage="0" Icon="...">
    <condition type="300" target="" value="10" showType="2"/>
    <rewards>
        <reward typeid="20008" rewardType="2" value="1000"/>
    </rewards>
</task>
```

- 每行**正好一个** `<condition>`（308/308 验证过）。
- 奖励是 `<reward typeid rewardType value/>`，和 `xml/sign` 的
  `<reward rewardtype rewardvalue rewardnum/>` **列名/顺序都不同**：这里的
  `typeid` = `xml/item` 的 id、`value` = 数量、`rewardType` 只决定客户端画哪种图标。
  服务端把每行归一成 `RewardEntry{type=1, value=typeid, count=value}`，于是
  20007/20008/20006/20041 照旧进 `role.gold/diamond/badge/pvp_point`，其余进背包。
- `value="???"`（64001 以武会友）不是数字，解析成 0 → 整行丢掉（`strtoul` 返回 0）。
- `display` 是 `PM_LayerTaskMain` 的页签（1/3/4/5/6；`display=0` 的 103 条不进任务页）。
- `distype` 是客户端「怎么跳过去」，服务端不用。

> 补：`display=0` **只影响成就页**。每日任务页（`PM_LayerTaskMain` 的第 2 个页签）
> 直接铺 `type=2` 的整个数组，所以 40012–40080 这些 `display=0` 的行在真机上是可见
> 的（截图里的「完成1次充值 / 购买1次体力 / 在活动中心领取1次体力 / 向20位好友赠送
> 体力」就是它们），领它们才拿得到活跃度。

### 2.6 任务宝箱（切片 2，证据链）

一句话：**盒子不发新命令**，点盒子只弹奖励预览，预览里的「领取」走
`cs_task_operate(2, 盒子行 id)`，和普通任务同一条回包。

1. **盒子是 `xml/task` 的行，不是独立奖励表。** `xml/task_box` 只有三张贴图：
   `<Taskbox type="1" close="pic_box_10.png" open="pic_box_11.png" empty="pic_box_12.png"/>`
   （type 1–5；`PM_TaskBoxManager::init` 读它，`getBoxStatusPic(档, TaskBoxStatus)`
   取图）。真正的奖励在 `xml/task` 70001–70020：`name="宝箱1..5"`、`display="0"`
   （所以不出现在页签列表里）、条件 `type="2222"`、每个等级段 5 行（每段 +5）。
2. **盒子显示哪个行由等级决定**：`PM_LayerTaskMain::updateTaskBoxStatus
   @0x18200c0` 读 `TK_RoleData` 的等级：≤24 → 70001-70005，25–44 → +5，
   45–59 → +10，≥60 → +15（`cmp #0x18/#0x2c/#0x3c`）。它把该行的
   `status` 映射成贴图：**3 → open、1/2 → close、其它（含 4）→ empty**（分支在
   0x1820258/0x1820278/0x1820298，`getBoxStatusPic(档, 1/2/3)`），同时把
   `node` 的子 tag 1 显隐（已开过的小钩）。`updateOneTaskBoxStatus(int taskId)
   @0x1820cf4` 是单行版本：`(taskId - 70001) % 5` 选第几只盒子、把 taskId 写成
   该 menu item 的 **tag**（vtable +0x1f0 = `setTag`），再重画贴图。
3. **点盒子**：这五个 `CCMenuItemImage` 的 selector 是 `onMenu1Click..onMenu5Click`
   （http `gui_main_task.ccbi`，成员名 `m_pMenuItemImage1..5`），全在
   `PM_LayerTaskMain::onMenu1Click @0x181e4d0` 同一套逻辑里：
   `box->getTag()` → `getTaskServerDataById` → 按 status 算一个浮点
   （1/2 → 1、3 → 2、4 → 0）→ `PM_TaskConfigure::getTaskDataById` →
   `PM_TaskData::getTaskRewardArray` → `TK_LayerRewardMore::createTaskBox(rewards,
   那个浮点, taskId)`（`@0x1d37c28`，taskId 存进预览器的 **+0x260**，模式存 **+0x25c=2**）。
   **这一路一个字节都不发。**
4. **预览里点「领取」**：`TK_LayerRewardMore::onCommitClicked @0x1d3404c`，
   当 `+0x25c == 2` 时 `PM_FunctionManager::queryFunctionByType(101)` 拿到
   `PM_TaskSystemInterface`，然后
   `PM_TaskSystemInterface::cs_task_operate(u8 2, u32 [+0x260])`（@0x1d3417c）——
   就是切片 1 那条 0x4E89，op 也是 2，taskId 是盒子自己的行。
5. **活跃度从哪来**：`2222` 的分子不是角色字段，是背包里的 `xml/item` **20038**
   （`<Item Id="20038" Type="19" Name="活跃度">`）。`PM_LayerTaskMain::onResetWnd
   @0x1820798` 就是 `ItemManager::getItemEntityCount(20038)` 拿去写
   「活跃值: %d」和进度条。产出在每日任务行（`xml/task` 40012–40080 的
   `<reward typeid="20038" rewardType="6"/>`），`itemsource` 也写
   `Source Type="101"`（任务）。
6. **可领的那条日常条件**：上表里只有 `2011`（在竞技场中挑战 N 位对手）的计数器
   服务端已经有了（`arena_daily.used`），四行 40021/40035/40049/40067 各发 20
   活跃度（共 70，因为 40067 那行只发 10）。
7. **日常要重置**：盒子行和各日常行都是 `type="2"`，领一次就永远锁死的话活跃度
   循环只能走一遍，所以 `task` 行带 `day`（schema v23），type 2 的行只在
   「同一天」算已领。

### 2.7 日常计数器（切片 3）与 0x2976 的来历

**条件 ↔ 计数器**（`xml/task` type=2 的 19 个 condition type，见 §1 表）：

| type | 含义 | 服务端的答案 |
|---|---|---|
| `131` | 购买 N 次体力 | `role_daily(key=1)`，`cs_role_buy_energy` 每次加 `count` |
| `145` | 消耗 N 钻 | `role_daily(key=2)`，五个钻石出口各加一笔：买体力 / 道馆买次数 / 商店（MoneyType 1）/ 补签 / 勇气鼓舞 |
| `2011` | 竞技场挑战 N 位对手 | 复用 `arena_daily.used`（它先于本表存在，且面板的「剩余次数」也读它） |
| `3004` | 12:30–13:30 挑战一次世界首领 | `role_daily(key=3)`，`cs_nanm_fight` 落在窗口内才加 1 |
| `3003` | 20:00–21:00 挑战一次世界首领 | `role_daily(key=4)`，同上 |
| 其余 14 个 | 好友体力/充值/家园/招财/膜拜/活动中心/龙穴·双子·排位/符文 | 桩：各自玩法在本服务端不存在 |

`role_daily(role_id, day, key, value)`（schema v24）**只存当天**：`AddDailyCounter`
遇到新的一天先把旧行清掉，`DailyCounterValue(today, key)` 在 `daily_counters_day !=
today` 时直接返回 0 —— 所以跨天不需要任何定时任务，日常卡片第二天自己就重新可领。
`131/145` 的进度就是 `min(计数, value)`，状态到 `value` 就变 3（可提交）。

**0x2976 是这一刀踩出来的**：先把活跃度种进背包、真机点「消耗1000钻」的卡片后，
活跃值标签从 90 跳到 **290**，再领一次变 **600**，而库里只有 145 / 200。
用 frida 读 `ItemManager+0x170` 的数组发现同一个 `ItemData*` 被 append 了 2–3 次：

- `ItemManager::sc_item_new @0x1caa6f8`（0x2975）读完 uid 后先
  `getItemDataByUID` 命中就覆写、未命中就新建，**两条路最后都执行
  `[this+0x170]->addObject(ItemData)`**（0x1caa808），于是已存在的 uid 每推一次
  就往背包数组里再塞一份同一个指针；
- `ItemManager::getItemEntityCount @0x1c926b0`（活跃值标签、盒子阈值、商店「拥有」
  都读它）是**按数组累加 `+0x30`**，不去重 → 290 / 600。

所以拆成两帧（`ItemManager::onServerMsgRecv @0x1cb01c0` 的分支）：
**0x2975 只推客户端还没有的堆**（`u16 count + (u64 uid + 38B record)`），
**0x2976 `sc_item_update` @0x1ca3b14 推已有堆的新数量**（`u16 count + (u64 uid +
u32 number)`，只在更大时生效，不动数组）。`GrantRewards` 因此多返回一个
`new_items`（本次新建的堆），`World::PushItems` 按它分帧。真机复验：连领三张
「消耗1000钻」后 frida 数组 17 项、无重复指针、`getItemEntityCount(20038)` = 255 =
库里的 255。

### 2.8 世界首领时段（切片 4）与 `PKQ_DAILY_CLOCK`

`xml/task` 里 `3004`/`3003` 各四行，描述就是窗口本身，奖励是 `活跃度 + 500000
金币`（四个区组，活跃度 20/20/15/10）：

| condition | 行 | 描述 |
|---|---|---|
| `3004` | 40019 / 40033 / 40047 / 40065 | 12：30～13：30 挑战一次世界首领 |
| `3003` | 40020 / 40034 / 40048 / 40066 | 20：00～21：00 挑战一次世界首领 |

服务端只在 `World::OnNanmFight` 里判窗口：本地时分（`LocalMinuteOfDay`）落在
`[12:30, 13:30)` → `role_daily(key=3)`，落在 `[20:00, 21:00)` → `key=4`，每次挑战
加 1；行本身只把计数器读回来（`min(计数, value)`，到 1 变状态 3）。**判在打架
当下、不是判在列表刷新时**：这一行问的是「那个时段你有没有打」，而本服务端的
世界首领面板整天都能点。两个窗口都是**左闭右开**，13:30 / 21:00 整点不算。

`PKQ_DAILY_CLOCK=HH:MM` 只钉住**时分**（日期仍然来自宿主时钟），让它能在任意
时刻验：

```bash
pkill -f "pkq-server --port 12381"
export PKQ_DAILY_CLOCK=12:45 && bash tools/m5_launch.sh   # 服务端继承 env
# 世界BOSS 打一场 → role_daily=(今天,3,1) → 冷启动客户端 → 任务/每日任务
```

格式不合法（不是 `HH:MM`、时 ≥24、分 ≥60）会打一行 `ignoring malformed
PKQ_DAILY_CLOCK` 并退回宿主时钟；不设就是真实时钟。这个探针**只**影响窗口判定，
不动 `role_daily.day`，所以跨天重置照旧。

### 2.9 任务变化推送 0x4E8C（切片 5）

客户端把六张表缓存在 `PM_TaskSystemInterface` 里，所以「计数器变了」以前只能靠
重登（`0x4E87`）才看得到。布局（`objdump` 反编译证实）：

```
u8  type        // PM_LayerTaskMain 读了就丢（strb 到栈上后不再 ldr），发 2
u16 n, n × {u32 taskId, u8 status, u32 value}   // PM_TaskServerData::read @0x1bf8110
u16 removedCount, removedCount × u32 taskId
```

两个 handler 都收：

- `PM_TaskSystemInterface::sc_task_notify_change @0x1bfc968`：逐行
  `updateTask(PM_TaskServerData*, bool)`，removed 走 `deleteTaskByTaskId`，
  **只改缓存**（不需要面板存在），所以下一次开面板读到的就是新状态；
- `PM_LayerTaskMain::sc_task_notify_change @0x1821800`：面板开着时生效；
  taskId ∈ `[0x11171, 0x11184]`（= 70001–70020）走 `updateOneTaskBoxStatus`
  重画宝箱 sprite，其余行把 `updateTasks()` 置位；末尾还会重算
  `getDailyTaskComplateCount` / `getTaskPositiveComplateCount` /
  `getAchievementCompleteCount` 三个红点数字。

服务端 `World::PushTaskChange(session, {condition types...}, boxes)` 按
`xml/task` type 2 过滤后现算一遍 `EvaluateTask` 再发；调用点就是所有会动日常
计数器的地方：世界首领时段（只推 `3004` 或 `3003` 四行）、竞技场（`2011`）、
买体力（`131`+`145`）、道馆买次数 / 钻石商店 / 补签 / 钻石鼓舞（`145`）、
以及领取（推 20 个宝箱行，因为 20038 涨了）。**门控**：只有本题
会话发过 `0x4E87`（`SessionState::task_info_sent`）才推，免得客户端的任务
管理器还没建立时就收到一帧。

已知边界：**「活跃值」标签仍然只在面板重建时刷新**（`onResetWnd` 读背包），
0x4E8C 不会重算它；宝箱 sprite 会变（走 status），但标签数字要关掉重开。

### 2.10 成长主线任务（切片 6，0x4011/0x4013，schema v44）

**命令链**（反编译 `PM_SevenGrowManager` / `PM_LayerTaskMain` / `TK_SceneLoading`）：

| 请求 | 处理 | 应答 | 布局 |
|---|---|---|---|
| `cs_maintask_info` 0x4011（空体） | `World::OnMaintaskInfo` | `sc_maintask_info` 0x4012 | `u32 taskID, u64 finish, u8 state`（`PM_SevenGrowManager::sc_maintask_info @0x1ccb400` 先清数组再只插 1 行） |
| `cs_maintask_draw` 0x4013（`u32 taskID`） | `World::OnMaintaskDraw` | `sc_maintask_draw` 0x4014 | `u8 status`；仅 `status==1` 时继续 `u16 n + n × p_rewardValue` |

- 状态码：**1 成功 / 2 任务不存在 / 3 已经领取 / 4 未完成 / 5 未开启**（面板是逐行链，
  当前行之后的行都算未开启）；非 1 只有 1 字节。
- 与 `0x4015/0x4017`（`TK_TutorialManager` 的 `role_flag` kind 2 位图）**不是同一条**：
  两个命令号撞前缀但分属两个 manager；`xml/growtask`（371 行 / 7 天 `day` 组）属于
  7 天 `cs_payGuide_seven_*` 链，也未混用。
- 表：`xml/maintasks` **331 行**（id 1001..1331），文件尾在 `</maintasks>` 之后有杂散
  `0xef` 字节，`catalog.cpp` 按块扫描而不是严格 XML 解析；每行
  `<maintask id desc funtype funtype1 value bgImg>` + `<reward type="2" typeid num/>`
  → `RewardEntry{type=1, value=typeid, count=num}`（`num` 是数量，不是 `value`）。
  `funtype/funtype1` 是「前往」按钮的 changePageID/smallChangePageID，不是条件。
- 模型：当前任务 = `xml/maintasks` 中第一个未领行（`Role::maintask_claims`，只落库
  已领 id，schema **v44** 表 `maintask_claim(role_id, task_id)`，`LoadMaintaskClaims`/
  `SaveMaintaskClaims`）。`state = 1` 当 `finish >= value`，`u64 finish` 给面板印
  「进度: finish/value」。因此 0x4012 每次只换一行；领取成功 `GrantRewards` + `SaveRole`，
  并在回复后推一帧 `0x4012`（下一行），否则原面板会在领取动画后重画刚领掉的行。
- 条件评估（表里没有 condition 列，只能按 `desc` 前缀聚合；覆盖全部 331 行）：
  - `训练师完成转生` → `role_rank > 0`；`训练师等级达到N` → `level >= N`；
  - `通过普通关卡第N章` → page 1 `chapterlist` 的 `number == N` 整章 `ChapterCompleted`；
  - `通过转生后普通关卡第N章` → page 4 `chapterlist3` 90 行编号 101..190，故取
    `number == 100 + N`（第1章=101，第90章=190）；
  - `上阵N只精灵`（以及 `+N以上`/`一转`/`二转`变体）→ MVP 只上阵 1 只，`finish = min(1, value)`；
    含 `+`/`转` 的精灵进化/转生要求在 MVP 无法观测，保持 0；
  - `将一只上阵精灵升到N级` → 首只精灵 `level >= N`；
  - `将上阵精灵穿戴的一件装备强化到N级` / `精炼` → 未建模（装备强化/精炼），保持 0；
  - `战斗力达到` → `finish = min(FightPowerOf(), value)`（value 最大到 12T）；
  - `funtype == 804`（8 行家园建筑）→ `local = funtype1 / 10`，经
    `kHomeBuildLocalType[1..8] = {0,713,805,716,804,801,109,103,708}` 反查
    `role.homeland_builds[server_type]`（0=未建），`finish = min(level, value)`。
- 已知边界：精灵进化/一转/二转与装备强化/精炼这 4 类行诚实报 0 进度（面板停在当前
  行），其余 331 行全部有判定；`xml/growtask` 7 天链未接。
- 验收：`vertical_slice` 新增 1 条（312 ×2）——info 1001/1/1、未知 2、未开启 5、
  依次领 1001/1002/1003 校验 3 条奖励 18B、下一行 1002/1003/1004 push、钱包
  +5,500,000 coin 与 20072/20073 各 +1650、1004 拒绝 4、1001 重领 3、1005 5，全部 1B；
  `persistence_check` `SCHEMA_VERSION=44` + phase 53（claim 落库、SIGKILL 后当前行
  1004 1/2、1001 重领 3）与 v38→v44 迁移断言，总 **212**；arm64 原 UI 验收见
  `ARM64_CHECKLIST.md` B8 与 `NEXT_STEP.md` 2026-12-20 条目。

### 2.11 日常条件 900/902（切片 9，无 schema 改动）

`xml/task` 40052/40070 条件 `900`（"成功参与卡洛斯1次"）与 40054/40072 条件
`902`（"成功参与巨龙遗迹1次"），`value=1`。两者在客户端语义都是报名成功：

- `PM_LayerUnionPlaneSign::onStartMatchClick` 在未报名且 `canBattleTime != 0` 时发
  `cs_carlos_sign 0x39D1`（Karos）或 `goDragonSign -> cs_carlos_relic_sign 0x3A0D`
  （Dragon）；成功状态分别为 `0`（报名成功 20000429）与 `1`（报名成功 50000110）。
- Karos 报名成功：`role_daily` key 29 加 1，`SaveRole` 后推 `0x4E8C` 的 `900` 两行；
  Dragon 报名成功同理写 key 30、推 `902` 两行。重复报名、坏岛号、无次数拒绝均不
  计数也不推送。
- `EvaluateTask` 新增 `900/902` 两个 case：读对应 `role_daily` key，进度按
  `condition.value` 封顶，达标给状态 3。`role_daily` 沿用 schema v24，无需迁移。
- 仍为桩：`901`/`903`/`950`（`PM_GalacticaManager`/`PM_TwinsManager` 协议族已取证
  冻结、无单机闭环；`PM_DoubleBattleManager` 双打联赛已实现但任务日常计数尚未接入）、
  `115`（StoneWar 只有 `cs_stone_info` 基础帧）、`140`（`xml/shop/pay` 8 档属于支付
  SDK 外部充值，客户端无本地上线协议，不凭猜测编造档位）。
- 验收：`vertical_slice` 28h'/28v' 两条（各推恰好 1 帧 `0x4E8C` 且两行均 `(3,1)`，
  重复报名不产生第二帧）；`persistence_check` phase 89 两条（`role_daily`
  `{29:1,30:1}`、任务行与重启保留，无 schema 变更）。

---

## 3. 服务端模型

```
EvaluateTask(role, catalog, task, today) -> (status, value)
  已领取（task 表有行，且不是「type 2 且 day 不是今天」） -> (存下来的 4, 存下来的 value)
  300 等级      -> level >= value ? (3 可领取) : (2 进行中)，进度 min(level, value)
  104 通关整章   -> ChapterCompleted ? 3 : 2，进度 1 / 0
  2222 活跃度    -> 背包 20038 的总数 >= value ? 3 : 2，进度 min(总数, value)
  2011 竞技场    -> 今日 arena_daily.used >= value ? 3 : 2，进度 min(场次, value)
  131 购买体力   -> 今日 role_daily(1) >= value ? 3 : 2，进度 min(次数, value)
  145 消耗钻石   -> 今日 role_daily(2) >= value ? 3 : 2，进度 min(钻石, value)
  3004/3003     -> 今日 role_daily(3/4) >= value ? 3 : 2，进度 min(场次, value)
  （3/4 由 OnNanmFight 在窗口内才写：12:30-13:30 / 20:00-21:00，见 §2.8）
  900/902       -> 今日 role_daily(29/30) >= value ? 3 : 2，进度 min(次数, value)
  （29 = Karos 报名成功，30 = 龙穴报名成功，见 §2.11）
  其它          -> (2, 0)          // 条件在桩里永远不成立
```

`cs_task_get_info` 对六类 `catalog.TaskIdsOfType(type)` 逐条算一次；
`cs_task_operate` 只在算出来是 **3（可领取）** 时发奖、写 `task` 行（`status=4`、
`day=今天`）、`PushItems` + `PushCurrency`（`repository_->SaveRole` 在应答前跑，
和其余发奖点同一条规矩），应答的状态字节就是新的 4。拒绝时回当前状态 + `count = 0`。
盒子行命中 70001–70020 时日志多打一个 `box=1`，方便对着真机认领的是哪个盒子。
**任务推送**：每个会动日常计数器的处理函数在 `SaveRole` 之后调
`PushTaskChange(session, {条件 type...}, boxes)`，它把受影响的行现算一遍再发
`0x4E8C`（布局/调用点/门控见 §2.9）。

**落库**（schema v22 → v23 加 `day`，v24 加 `role_daily`）：

```sql
CREATE TABLE task(role_id, task_id, status, value, claimed_at, day,
                  PRIMARY KEY(role_id, task_id));
CREATE TABLE role_daily(role_id, day, key, value, PRIMARY KEY(role_id, day, key));
```

只存**已领取**的行（`status = 4`）：其余状态每次都由表 + 角色现算，所以表很小
（每角色最多 308 行，实际只有领过的那几条）。`day` 只对 `type = 2`（日常）生效，
其余类型的行把它当存档记录（重启后 `20085` 仍是 4）。**隔天重领必须重写 `day`**：
`RecordTaskClaim` 原本拿 `TaskClaimed()`（只看 `status != 0`）当幂等守卫，于是
「昨天的日常行」虽然被 `EvaluateTask` 算成可领，写完时却被守卫拦下、`day` 停在
昨天，第二天又能领——**每天无限领**。现在 `daily` 行只要 `day != 今天` 就覆写，
persistence 阶段 28 加了一条「隔天重领后 `day` = 今天、第三次领被拒」的断言。

---

## 4. 缺口（下一个切片）

1. **其余日常条件**：`2011`/`2222`/`131`/`145`/`3003`/`3004`/`2012`/`130`/`3009`/`600`/`601`/`900`/`902`
   已实现（切片 2–4、B2、切片 8、M53 切片 2、切片 9）；`3009` 复用好友送体力 key 6，`600`
   在播种成功写 key 27，`601` 在成功 `cs_homeboss_attack`（0x3D59）后写 key 28 覆盖
   40032/40046/40064，`900`/`902` 在 Karos/龙穴报名成功时写 key 29/30。剩下仍未做的
   条件仍缺对应玩法或口径（符文 `115`、充值 `140`、卡拉狄加/双子 `901`/`903` 已冻结、排位 `950` 双打联赛已实现但缺日常计数）；
   下一档优先确认充值 `140`（`xml/shop/pay` 8 档的本地形式充值口径）。
2. **其余条件（type 3 成就）**：`2001`/`2002`/`2005`/`2012`/`2202`/`2203` 已实现（M34）；
   `409`/`2201`/`2207`/`2208`/`2224`/`2225` 仍为恒 0 桩（服务端无完美精炼/小伙伴/
   1·2·3 转/VIP 模型，M34 已登记）。
3. **四个 `2011` 行的轮换**：`xml/task` 40021/40035/40049/40067 条件与描述完全相
   同（四个区组），表里没有「今天取哪一组」的列，服务端现在把四行都当独立任务。
   若发现真游戏只给一组，再把它们折叠成一组（按 role 的某个日期偏移取模）。
4. **活跃值标签不跟推送**：0x4E8C 会重画宝箱，但不会重算「活跃值：N」文本；
   要让它也当场变，得靠客户端 `updateTasks()` 重建（本客户端在 notify 的非宝箱
   分支会走 `updateTasks`，宝箱分支不会）。

---

## 5. 验收

`tools/vertical_slice.py`（步骤 22a–22j，10 条）：

1. `cs_task_get_info` 六段计数 == `xml/task` 按 type 统计（`[0, 76, 205, 10, 17, 0]`），
   全集 308 条，帧被完整消费；
2. 只评估表驱动的条件：`20001`（等级 10）= `(2, min(level,10))`、
   `20085`（通关第 1 章）= `(3, 1)`、`20086`（通关第 2 章）= `(2, 0)`；
3. 领 `20085`：`{type=3, taskId=20085, status=4, 1 × p_rewardValue}`，钻石 +500，
   后面跟一帧 `0x277F`；
4. 再领一次：`status=4`、`rewards=[]`、钻石与背包不变，`0x4E88` 里 `20085` 变 `(4, 1)`；
5. 领四个 `2011` 日常行（前面步骤 20 打过一场竞技场）→ 背包 `20038` = 表里的
   合计（本表 70），宝箱 70001 `= (3, 40)`、70002 `= (2, min(活跃度, 80))`、
   70003 同构，并且 70003 的领取被拒（`status = 2`、0 奖励）；
6. 领 70001：`{type=2, taskId=70001, status=4, 3 × p_rewardValue}`（钻石 200 /
   金币 100000 / 20009×5），钱包与背包的增量全来自表，`0x4E88` 里 70001 变 `(4, 40)`；
7. 买一次体力后：四行 `131` 全 `(3, 1)`，四行 `145` 的进度**正好涨了这次扣的钻**
   （`min(前值 + 实扣, 1000)`，状态跟着 1000 走）；
8. 把 `145` 顶到 1000 再连领 `131`+`145` 八行：活跃度 +120+220，五个盒子全部可领
   （70002–70005 = `(3, 40..200)`），并且这次 20038 的增长必须走 **0x2976**
   （`daily_item_pushes[20038] == (0x2976, 活跃度总数)`）；
9. `3004`/`3003` 各 4 行存在，且每一族的 `(status, value)` 与宿主时钟一致：
   运行开始与此时的时分都不在对应窗口内 → `(2, 0)`，落在窗口内 → `(3, 1)`
   （这一条不用探针，只验「状态跟着时钟走」；确定性的 12:45/20:30/
   边界由 persistence_check 阶段 30 钉）；
10. 买一次体力→ 服务端紧跟一帧 `0x4E8C`：`type = 2`、正好八行
    （四行 `131` + 四行 `145`）、`removedCount = 0`、帧被完整消费，而且每一行
    与随后 `0x4E87` 算出来的一致。
11. 切片 9：`cs_carlos_relic_sign` 成功写 `role_daily` key 30 并推 `902` 两行
    （40054/40072 = `(3,1)`），`cs_carlos_sign` 成功写 key 29 并推 `900` 两行
    （40052/40070 = `(3,1)`）；重复报名不产生第二帧；`persistence_check` phase 89
    再验两条 SIGKILL 后计数与任务状态保留。

`tools/persistence_check.py`（阶段 27–31，19 条）：阶段 27 验 20085（重启后
`(4,1)`、再领 0 奖励）；阶段 28 往 `item` 里播 90 个 `20038` → 70001/70002 可领、
70003 不可领 → 领 70001 发奖并落 `(4, 40, 今天)` → SIGKILL 后仍是 `(4, 40)` 且
再领被拒 → 只把 70001 的 `day` 改回昨天 → 重启后 70001 又变 `(3, 40)` 可领，
而 20085（type 3）仍 `(4, 1)`（即 v23 的「日常重置」）；阶段 29 买一次体力 →
`role_daily` 的 `(1, 2)` 两行各涨 1 / 实扣钻（`131` 变 3、`145` 进度同步）→ SIGKILL
后仍在 → 把 `role_daily.day` 改成 20000101 → 重启后两组都回到 `(2, 0)`；
阶段 30 用 `PKQ_DAILY_CLOCK` 钉时钟验世界首领时段：`09:00` 打一场不写 3/4
（先删掉前几个阶段可能写过的 3/4，让这一阶段与时区/跑测时刻无关）→ `12:45`
打一场只开四行 `3004`（`(3, 1)`，`3003` 仍 `(2, 0)`，计数器 `{3: 1}`）→ SIGKILL
后计数器与状态都在，领 40019 得 `20038×20 + 金币×500000` → `20:30` 再打一场
开四行 `3003`（计数器 `{3: 1, 4: 1}`，已领的 40019 仍 `(4, 1)`）并领 40020 →
`13:30`/`21:00` 整点打两场计数器不变（左闭右开）→ 把 `role_daily.day` 改成
20000101 后未领的 6 行回到 `(2, 0)`、已领的仍是 `(4, 1)`；阶段 31 验 0x4E8C：
先 `0x4E87`（等同真机登录时的那一次）→ `12:45` 打一场 → 收到一帧 `type=2`、
只有 `3004` 四行且与随后的 `0x4E88` 一致 → 买一次体力收到八行（`131`+`145`）→
领一行收到 20 个宝箱行（含 `(3, 120)` 与 `(2, 150)` 两种状态）→ 新 socket
不发 `0x4E87` 就先打一场，则一帧都不推（门控）；`user_version = 24`。

**真机切片 1（2026-11-10 23:2x，`vsh11106` 等级 12、章节 1–6 全 3 星）**：
主城顶栏 `任务` `(829,466)` → 面板三页签「主线任务 / 每日任务 / 个人成就」；
`个人成就` `(776,532)` 开头就是 7 条可领的（`战无不胜1..6` + `冲级狂人 I`，
客户端按状态排序，3 的先出现），名字/图标/奖励全来自 `xml/task`；
`战无不胜6` 的 `领取` `(883,807)` → 服务端
`task operate role=1 op=2 task=20090 type=3 claim value=1 rewards=1 diamond=500` →
卡片上弹「获得钻石*500」、顶栏 `14682 → 15182`、卡片立刻变绿字**「已领取」**、
库 `task=(1,20090,4,1,…)`；同一屏另一张 `战无不胜4`（探针时代领的，手动改成 4）
也是「已领取」。`每日任务` 页 76 条 + 底部 `活跃值: 0` 和 40/80/120/160/200 五个宝箱。
**客户端在面板重开时不会再发 `0x4E87`**（数据缓存在 `PM_TaskSystemInterface` 里），
所以「重启后领取标记还在」只能靠 `persistence_check` 的 SIGKILL 阶段验。

**真机切片 2（2026-11-11 06:1x，同一个角色，库已是 v23）**：往 `data/pkq.db`
的 `item` 里播 `20038 = 90`（日常活跃度的真实产出要先把 16 个日常计数器做出来，
所以这里直接播种，和 `persistence_check` 阶段 28 同一个手法）→ 冷启动 →
`任务` `(829,466)` → `每日任务` `(537,528)`：底部**「活跃值: 90」**，进度条到
90 的位置，**第 1/2 个盒子是打开的宝箱**，第 3/4/5 个仍是关闭状态。
点第 1 个盒子 `(248,1690)` → 弹「当前活跃度宝箱」预览：`钻石*200`、
`金币*100.00千`、`体力药剂(小)*5`（= `xml/task` 70001 的三条奖励）→
点 `领取` `(505,1375)`（右半边被「光珠助手」浮标盖住）→ 服务端
`task operate role=1 op=2 task=70001 type=2 claim value=40 rewards=3
coin=100000 diamond=200 items=1 box=1` + `0x277D`/`0x277F` 两帧推送 → 界面飘
「获得金币*100000」「获得体力药剂(小)*5」、顶栏 `2.23千 → 114.40千`、
`15182 → 15382`、**盒子 1 当场变空**、盒子 2 仍是打开的；再点盒子 1 只弹预览，
按钮变灰「已领…」且服务端**一个包都收不到**（客户端 `status==4` 自己拦了）。
库：`task=(1,70001,4,40,20261111)`、`item 20009=5`、`20038` 仍是 90（盒子不消耗活跃度）、
`user_version=23`。

**真机切片 3（2026-11-11 08:1x，同一个角色，库已 v24）**：先 `补签` 第 2 天
（`签到` → 日卡 `(240,690)` → 对话框「补签将会消耗2000钻石」→ `继续` `(500,1410)`）：
服务端 `dsign ressign day=20261102 price=2000`，`role_daily` 立刻出现
`(20261111, 2, 2000)`。冷启动后再进 `任务` → `每日任务`：排在最前面的就是四张
**「消耗1000钻 / 可提交」**（`status` 由 `145` 计数器算出 3），点
`可提交` `(872,806)` → `task operate task=40015 type=2 claim value=1000
diamond=1000 items=1`、卡片变「已完成」、顶栏钻石 `15382 → 16382`。连领三张后
活跃值 = **200**、盒子 2/3/4/5 全部打开（`200` 到位），再领一张 → 活跃值 255、
服务端只推 `push cmd=0x2976 out=14B`；frida 读背包数组 17 项（等于库里 17 个堆）、
**无重复指针**、`getItemEntityCount(20038)` = 255 = 库里的 255（修 0x2975 翻倍前
这里读到的是 290 和 600）。

**真机切片 4（2026-11-11 12:2x，服务端 `PKQ_DAILY_CLOCK=12:45`，库 v24）**：
`试炼` `(760,2150)` → 世界BOSS 卡 `(540,340)` → `挑战` `(540,1760)` → 结算
`造成伤害 1.04千` → 面板 `累计伤害:1.04千 5.12%`；服务端
`nanm noon-window challenge role=1 day=20261111 minute=765`，库
`role_daily=(20261111,3,1)`。回到主城开 `任务` `(829,466)` → `每日任务`
`(537,528)`：四张「12：30～13：30挑战一次世界首领」全是 `可提交`（**这一轮没有
冷启动客户端**，是 0x4E8C 把列表推新的），`活跃值: 320`、盒子 1 空 / 2–5 开。
点第一张 `可提交` `(872,806)`：`task operate task=40065 type=2 claim value=1
coin=500000`、卡片当场变「已完成」、顶栏 `2.11百万 → 2.61百万`；紧跟一帧
`push cmd=0x4e8c out=185B`（20 个宝箱行）。关掉再开面板：`活跃值: 330`（+10 = 40065
的奖励）、盒子 1 仍是空箱（一点注意：领取瞬间盒子 1 会先放一段「开箱」动画，截图
看起来像变成可领，8 秒后仍在动画末帧，重建面板就回到空箱——**别拿刚领完那一帧
当状态**）。

---

## 6. `PKQ_TASK_PROBE`（探针，只在反推状态枚举时用）

`0x4E88` 的状态字节没有文档，两个 cell 的 switch 又互相矛盾，所以加了个 env 探针
（和 `PKQ_NANM_STATE` / `PKQ_MAIL_DEMO` 同一套做法）：

| 值 | 行为 |
|---|---|
| `cycle` | 每条任务上报 `taskId % 5` 当状态，五种状态同屏对比（客户端按状态排序，会按 5 分组） |
| `lite` | 同上，但成就列表只发 `20001` + `20085..20090` 七条（本角色真能领的），免得为了看第七张卡滚 205 行 |

两个值都**只改上报的状态**，不改领取判定（判定始终看条件），所以探针状态下点
`领取` 仍然只给真能领的任务发奖。不带 env 时是空操作。结论写在 §2.4。
