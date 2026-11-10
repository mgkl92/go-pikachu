# M16 任务（xml/task, PM_TaskSystemInterface）

> 状态：**切片 1 已落地**（`cs_task_get_info` 0x4E87 + `cs_task_operate` 0x4E89，
> 六类下发 + 领取状态机 + 奖励走 `GrantRewards`/`0x2975`，schema **v22**）。
> 面板：成就/任务窗 `PM_LayerAchievementWnd`（功能号 101）与主线任务页
> `PM_LayerTaskMain`（5 个页签 = `xml/task` 的 `display` 1/3/4/5/6），数据管理者
> `PM_TaskSystemInterface`，表 `xml/task` 308 行。

---

## 1. 目标与边界

**目标**：打开任务面板能看到六类任务列表、每条显示进度与「可领取/已领取」；
点「领取」发一次 `cs_task_operate`，服务端校验条件、发奖、把状态落库；重复领取被拒；
重启后领取标记还在。

| 条件 type | 含义 | 切片 1 |
|---|---|---|
| `300` | 等级达到（`value` = 等级） | **实现**（读 `role.level`） |
| `104` | 通关整章（`target` = 章节 id 1001–1100） | **实现**（复用 `ChapterCompleted`） |
| `800`/`801`/`802`/`803` | 家园/收集精灵/收集装备/好友切磋 | 桩：进度恒 0 |
| `125`/`130`/`131`/`140`/`145`/`115` | 每日行为（充值/买体力/消耗…） | 桩 |
| `600`/`601`/`900`–`950`/`1001x` | 玩法计数（公会/世界/活动） | 桩 |
| `2001`/`2002`/`2005`/`2011`/`2012`/`2201`–`2208`/`2222`/`2224`/`2225` | 战力/排名/消费/组队/转生/活跃/VIP | 桩 |
| `3003`/`3004`/`3009`/`409` | 其它玩法 | 桩 |

**尚未做**（切片 2 候选）：

| 功能 | 命令 | 原因 |
|---|---|---|
| 任务宝箱 | ? | `xml/task_box` 5 档（`type` 1–5，每个页签一个盒子），
`PM_LayerTaskMain::updateTaskBoxStatus @0x18200c0` 数本页签 `status==1` 的任务数。
还缺「盒子领奖」命令的证据，未反编译 |
| 成长任务 | `cs_maintask_draw` 0x4E? / `PM_SevenGrowManager` | 另一套表 `xml/growtask` + `maintasks`，状态码 1/2/3/4/5 =
成功/任务不存在/已经领取/未完成/未开启（`PM_SevenGrowManager::sc_maintask_draw @0x1bcbbec`），
和 `xml/task` 不是同一条链 |
| 任务变化推送 | `sc_task_notify_change` 0x4E8B/0x4E8C | `PM_LayerUnionTaskMain::sc_task_notify_change`
读 `{u8 type, u16 count, count×9B, u16 count, …}`；切片 1 只在 `cs_task_get_info` 里全量下发，
客户端自己重开面板也能刷新 |

---

## 2. 反编译证据（`libgame_arm64.so`，地址可直接 `objdump -d`）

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

---

## 3. 服务端模型

```
EvaluateTask(role, catalog, task) -> (status, value)
  已领取（task 表有行） -> (存下来的 4, 存下来的 value)
  300 等级      -> level >= value ? (3 可领取) : (2 进行中)，进度 min(level, value)
  104 通关整章   -> ChapterCompleted ? 3 : 2，进度 1 / 0
  其它          -> (2, 0)          // 条件在桩里永远不成立
```

`cs_task_get_info` 对六类 `catalog.TaskIdsOfType(type)` 逐条算一次；
`cs_task_operate` 只在算出来是 **3（可领取）** 时发奖、写 `task` 行（`status=4`）、
`PushItems` + `PushCurrency`（`repository_->SaveRole` 在应答前跑，和其余发奖点
同一条规矩），应答的状态字节就是新的 4。拒绝时回当前状态 + `count = 0`。

**落库**（schema v22）：

```sql
CREATE TABLE task(role_id, task_id, status, value, claimed_at,
                  PRIMARY KEY(role_id, task_id));
```

只存**已领取**的行（`status = 4`）：其余状态每次都由表 + 角色现算，所以表很小
（每角色最多 308 行，实际只有领过的那几条）。

---

## 4. 缺口（下一个切片）

1. **任务宝箱**（`xml/task_box` 5 档）：`updateTaskBoxStatus` / `updateOneTaskBoxStatus
   @0x1820e00` 会数本页签里 `status==1` 的条数，盒子状态（close/open/empty）来自
   CCB 的三张贴图。还缺「点盒子发什么命令 + 回包布局」，要再反一次
   `PM_LayerTaskMain::onBoxClick*`。
2. **任务进度推送**：现在只有 `cs_task_get_info` 全量下发；服务端若要让进度实时
   变（例如刚通关一章），需要 0x4E8B/0x4E8C 的布局（`sc_task_notify_change` 已经
   看到前 4 个字段，后面的 `u16 + …` 还没解完）。
3. **其余条件**：`2001`（战力）、`2002`（竞技场排名）、`2011`/`2012`（消费）、
   `2222`（活跃度）、`2224`（VIP）、`801`/`802`（精灵/装备收集数）都能从现有角色
   数据算，但要么缺字段（战力是客户端算的 `u128`），要么语义未定（`target` 的含义
   没证据），所以先留桩。
4. **每日重置**：`type=2`（日常）的任务按理每天重置。本表里它们的条件都是
   「今天做过什么」（600/900/125…），全都是桩，所以切片 1 没有引入「跨天清掉
   status」的逻辑；等日常条件实现时必须一起做（`task` 行加 `day` 列）。

---

## 5. 验收

`tools/vertical_slice.py`（步骤 22a–22d，4 条）：

1. `cs_task_get_info` 六段计数 == `xml/task` 按 type 统计（`[0, 76, 205, 10, 17, 0]`），
   全集 308 条，帧被完整消费；
2. 只认等级/通关两种条件：`20001`（等级 10）= `(2, min(level,10))`、
   `20085`（通关第 1 章）= `(3, 1)`、`20086`（通关第 2 章）= `(2, 0)`；
3. 领 `20085`：`{type=3, taskId=20085, status=4, 1 × p_rewardValue}`，钻石 +500，
   后面跟一帧 `0x277F`；
4. 再领一次：`status=4`、`rewards=[]`、钻石与背包不变，`0x4E88` 里 `20085` 变 `(4, 1)`。

`tools/persistence_check.py`（阶段 27，3 条）：同一 db 重启后
`20085 == (4,1)`、再领仍是 `status=4 + 0 奖励`、`task` 行 `(4,1)` 还在、
`user_version = 22`。

**真机（2026-11-10 23:2x，`vsh11106` 等级 12、章节 1–6 全 3 星）**：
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
