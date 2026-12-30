# M20 宝典（PM_GerHandBookManager，`xml/ger_handbook`）

> 状态：**切片 1（面板的已收集列表 + 83 条收集任务 + 领取）、切片 2（跨服排行
> 0x5AA4/0x5AA6）、切片 3（限时图册 0x5AB6/0x5AB7、限时榜 0x5AB8/0x5ABB、
> 两张奖励榜 0x5AAF/0x5AB1 与 0x5ABC/0x5ABD）、切片 4（闪光能力 0x5AB2/0x5AB4）
> 与切片 5（详情红点 0x5AAD/0x5AAE + 推送 0x5AAC/0x5AB5）已落地**，schema
> **v36**（`handbook_claim` + `handbook_read`）。协议级断言在
> `tools/vertical_slice.py` 27/27a/27b/27c/27d/27e/27f/27g/27h/27i 与
> `tools/persistence_check.py` phase 36，真机探针 `tools/frida_gerbook_state.py`。
> **这一批第一次做到了「原 UI 一条闭环」**：主城底栏 `(241,1938)`
> （`PM_NodeGerHandBookEntry`）真的会 `PM_GerHandBookInterface::create`，所以
> 「进面板 → 看数据 → 点领取 → 重启还在」全部能在客户端里点出来（§5.3）；
> 切片 2 把右侧的**跨服排行**页点亮（§5.4）；切片 3 把排行窗口的**四个页签**
> 全部点亮（§5.5）；切片 4 把四个入口里最后一个空页「闪光能力」点亮（§5.6）。

---

## 1. 目标与边界

**窗口结构**（`PM_LayerGerHandBookMain`）：八个 tab（2/3/4/5/6/7 星、Mega、粉宠），
每个 tab 是一个 `CCTableView`，格子是 `PM_NodeGerHandBookUnit`，顶部一条
「已收集 N/M」，右侧四个入口：跨服排行 / **收藏奖励** / 闪光能力 / 规则。

**关键事实：格子不是服务端下发的。** `PM_GerHandBookManager::initConfig @0x13cdf94`
把 `xml/ger_handbook` 的 **797 行**全部 `operator_new` 成 `PM_GerHandBookGerData`
（`{id +0x18, ger_id +0x1c, normal_id +0x20, rank +0x24, label_id +0x28,
spine_file +0x30, ger_name_type +0x38}`），按 `label_id` 塞进八个 CCArray：

| label_id | 数组 | tab 按钮 | `type` 字节 |
|---|---|---|---|
| 1 | `manager+0x108`（索引 6） | 粉宠 | `0x47` |
| 2–7 | `manager+0x18+8*(label-2)`（索引 0–5） | 2 星 … 7 星 | 2…7 |
| 8 | `manager+0x110`（索引 7） | Mega | `0x48` |

所以服务端只回答**「这些行里角色拥有哪些」**（0x5AA3）、**「83 条收集任务走到哪」**
（0x5AA9）、**「领一条」**（0x5AAB）。tab 顺序是客户端自己的（`onButtonClick1..8`
依次传真上的 `type`）——表里没有列可以证明「2 星 = label 2」，但真机截图
（§5.3）里 `4星` tab 的标题就是 label 4 的 108 行、已收集数就是 0x5AA3 的 8 行，
两边对上了。

**不做（§4）**：切片 1–4 时落下的三项（详情红点 0x5AAD/0x5AAE、推送 0x5AAC
解锁、0x5AB5 闪光升级）已在切片 5 补齐（schema v36 `handbook_read`）。

---

## 2. 命令对与线格式

宝典是**唯一**一批应答号不是「请求号 + 1」的命令族，`include/pkq/frame.hpp` 的
`ResponseCommandFor` 里因此有一张小表：

| 请求 | 应答 | 说明 |
|---|---|---|
| `cs_gerBook_info` **0x5AA1** | `sc_gerBook_info` **0x5AA3** | +2 |
| `cs_gerBook_rank` **0x5AA4** | `sc_gerBook_rank` **0x5AA6** | +2 |
| `cs_gerBook_task` **0x5AA7** | `sc_gerBook_task` **0x5AA9** | +2 |
| `cs_gerBook_commitTask` **0x5AAA** | `sc_gerBook_commitTask` **0x5AAB** | +1 |

（`tools/proto_extract.py --cmd 0x5AA1` 输出里的 `expects: 23203` 就是这条；
客户端每个 `cs_` 都在 `SocketRequest+0x20` 写死了期望号。）

### 2.1 `cs_gerBook_info` 0x5AA1 → 0x5AA3

请求 `{u8 type, u8 1}`（`cs_gerBook_info @0x13ce3a4`，第二个参数是「一定要回」，
面板与 `TK_SceneLoading::initDataOnFrame` 都传 1）。

应答 `sc_gerBook_info @0x13d191c`：

```
u8  type                                  // 回显
u16 n
n × { u32 gerId, u16 rank, u32 obtainTime, u16 source, u8 red }
u8  firstEntry                            // manager+0x140，getIsFirstEntry
u16 m
m × u8                                    // 带红点的 tab `type` 列表（isTipRed）
```

- 行对象是 `PM_GerHandBookGerInfo`（vtable `0x2a29080`，`operator_new(0x28)`）：
  `+0x18` gerId、`+0x1c` rank、`+0x20` 获得时间、`+0x24` 来源、`+0x26` 红点。
- **`type <= 1` 客户端直接不解析**（`if (1 < local_c)`），所以「普通图册」这一档
  没有帧可发；本服务端对 0/1 回一个只带 type 的空帧。
- 匹配靠 `(gerId, rank)`：`getGerInfo @0x13d03e0` 在 `label_id` 对应的数组里
  按 `+0x18 == gerId && +0x1c == rank` 找第一行，`PM_NodeGerHandBookUnit::onResetWnd`
  用它决定格子是彩色还是剪影、名字显不显。**本服务端只拥有基础形态（rank 0）**，
  所以每个精灵贡献一行（rank 0）。
- 尾部的 `m × u8` 塞进 `std::vector<u8>`（`manager+0x78/+0x80`），
  `isTipRed(type)` 就是在这个 vector 里查成员（`onResetWnd` 用它点亮八个 tab 和
  主城入口 `PM_NodeGerHandBookEntry` 的红点）。我们恒发 0 个。

### 2.2 `cs_gerBook_task` 0x5AA7 → 0x5AA9

请求空体（`cs_gerBook_task @0x13ce7d4`），唯一调用点是
`PM_LayerGerHandBookMain::onRewardClicked`（也就是「收藏奖励」页）。

应答 `sc_gerBook_task @0x13d1650`（先 `removeAllObjects(manager+0xc8)`，再逐行
`operator_new(0x28)` → `PM_GerHandBookGerTask`，vtable `0x2a29120`）：

```
u16 n
n × { u16 taskId, u16 finish, u16 target, u8 claimed, p_reward_info2 }
```

`p_reward_info2` = `PM_RewardInfo::Read @0x1287800`：五个 `u32`
（金币 / 角色经验 / 精灵经验 / 钻石 / 徽章）、`u16` 道具行（每个 7 字节：
typeID u16、level u16、rank u8、num u16）、`u16` 精灵行（每个 6 字节：三个 u16）。
服务端用现成的 `WriteRewardInfo` 写这一段，与邮件/星级箱奖励同一套。

`PM_LayerGerHandBookReward::onResetWnd @0x16a1d00` 的三分类就是这个布局的直接推论：

| 条件 | 归类 |
|---|---|
| `finish < target` | 进行中（`0x1a < 0x1c`） |
| `finish >= target && claimed == 0` | **可领取**（排在最前面） |
| `finish >= target && claimed != 0` | 已领取 |

### 2.3 `cs_gerBook_commitTask` 0x5AAA → 0x5AAB

请求 `{u16 taskId}`（`PM_NodeGerHandBookRewardUnit::onCommit` 传 `GerTask+0x18`）。

应答 `sc_gerBook_commitTask @0x13d0dc0`：

```
u8 status                    // 0 成功；1 / 2 只弹一句话，不再读任何字节
仅 status == 0 继续：
u16 taskId                   // 回显
p_reward_info2
```

`status` 0 之后客户端把奖励转成 `RewardTempleteValue` 数组弹「获得」，
所以成功帧里的奖励列表必须和服务端实际发的完全一致，否则弹窗与背包会不一致。

### 2.4 `cs_gerBook_rank` 0x5AA4 → 0x5AA6

请求 `{u8 page}`（`cs_gerBook_rank @0x13d1a30`，唯一调用点是
`PM_LayerGerHandBookRank::onRankClicked / onButtonClick1 / onButtonClick2`，
三个都先 `registerResponseObject(0x5AA6)` 再发）。应答 `sc_gerBook_rank
@0x13ce554`：

```
u8  page                                  // 回显；写进 manager+0x144（getRankPage）
// 自己那一行（写进 manager+0x58 那个常驻对象，getOwnerRank），
// 然后是 u16 n + n 行同构的排行行（每行 operator_new(0x38)
// → PM_GerHandBookGerRank，塞进 manager+0xc0，getRankArray）：
row = { u16 rank, string name, u32 zone, u16 score,
        u32 gerId, u16 form, u32 obtainTime, u16 +0x24, u8 +0x26 }
u16 n
n × row
```

字段语义是从 `PM_NodeGerHandBookRankUint::setInfo1 @0x1b3b268` 反推的（它读的就是
这几个偏移）：

| 偏移 | 类型 | 渲染 | 本服务端的值 |
|---|---|---|---|
| `+0x18` | u16 | `setRankInfo`：1/2/3 换成 `ui_new_handbook__no1/2/3.png` 奖牌，0 = `无排名`，其他 = `createWithFormat("%d")` | 排名（1 起） |
| `+0x20` | string | 收藏家名字（`std::string`，直接 `setString`） | 角色名 |
| `+0x28` | u32 | **区服**：`createWithFormat("[%d区]")`（格式串在 rodata `0x2495e80`） | `kGerBookRankZone` = 1 |
| `+0x2c` | u16 | **已完成数量**：`createWithFormat("%d")` | 拥有的 `(ger_id, rank 0)` 图册行数 |
| `+0x30+0x18` | u32 | **最近收集精灵**：取低 16 位当 gerId 调 `setMonsterCardDetailByTid` 与 `PM_NodeHandBookIcon::create` | 该角色图册行 id 最小的那个 gerId |
| `+0x30+0x1c` | u16 | 形态（`rank`）；`getGerTempleteByID(gerId)` 为 0 时整块精灵卡隐藏 | 0（都是基础形态） |
| `+0x30+0x20` | u32 | 获得时间；0 时渲染固定串 `还未捕捉`（rodata `0x24d6800`） | 0（宝典不存时间，§4.3） |
| `+0x30+0x24` / `+0x26` | u16 / u8 | cross-server 行**不读**，只有限时行（`setinfo2`）用 | 0 |

**翻页只靠 `getIsNextRankPageSuccess()`（manager+0x141）**：解析器在
`n == 0 && page != 1` 时把它清 0，否则置 1（空的第一页也算成功）；
`PM_LayerGerHandBookRank::onServerMsgRecv @0x16a4d48` 拿到 0 就
`TK_Message::showMessage` 弹 `最后一页了` 并把自己的页码回退到 `getRankPage()`。
前半页失败时 manager **不动** `+0x144`、也不清数组，所以「翻过头」不会把已有列表清空。
页大小是服务端的自由（客户端 table 只按拿到的 count 建格子，下一页只发 `page+1`），
本服务端取 `kGerBookRankPageSize = 10`。

### 2.5 `cs_gerBook_timeLimitInfo` 0x5AB6 → 0x5AB7

请求空体（`cs_gerBook_timeLimitInfo`，调用点是 `PM_GerHandBookInterface::onEntryClicked`
与 `TK_SceneLoading::initDataOnFrame` —— 后者在**加载时**就发一次，所以面板打开前窗口
已经在）。应答 `sc_gerBook_timeLimitInfo @0x13cf630`：

```
u32 start          // -> manager+0x14c, getimeLimitStart()
u32 end            // -> manager+0x150, gettimeLimitEnd()
string des         // -> manager+0x158, gettimeLimitDes()
```

这三个字段的**唯一消费者**是 `isOpenLimitRank()`（`start < serverTime < end`，
server time 来自 `cs_account_heart` 0x271D 的 `u32`）：排行窗口的页签数量就是它决定的
（`setItemState`/`updateMenustate`：真 → 4 个页签，假 → 2 个）。所以零值桩（start=end=0）
下「限时收藏 / 限时奖励预览两个页签根本不存在」，而一旦窗口包住当前时间就会出现。

本服务端发的是**本地周**（周一 00:00:00 到周日 23:59:59，`LocalWeekWindow`），
`des` = `限时图册：每周一 00:00 重置，按已收集图册排名`。

### 2.6 `cs_gerBook_timeLimitRank` 0x5AB8 → 0x5ABB

请求 `{u8 page}`，应答 `sc_gerBook_timeLimitRank @0x13cf7a8`：头和 0x5AA6 一样，
但每行多一对 `u16` 和一个精灵数组（自己那一行写进 manager+0x60，列表写进 +0x130）：

```
u8  page
row = { u16 rank, string name, u32 zone, u16 owned, u16 total,
        u16 m, m × { u8 nameType, u32 gerId, u16 form, u32 obtainTime,
                    u16 +0x28, u16 +0x2a, u16 +0x2c } }
u16 n ; n × row
```

`PM_NodeGerHandBookRankUint::setinfo2 @0x1b3b460` 是唯一读它的渲染函数：

| 偏移 | 渲染 | 本服务端的值 |
|---|---|---|
| `+0x18` u16 | `setRankInfo`（金/银/铜/无排名） | 排名 |
| `+0x20` string | 名字 | 角色名 |
| `+0x28` u32 | `[%d区]` | 1 |
| `+0x2c`/`+0x2e` u16 | `createWithFormat("%d/%d")` → 「已完成数量」 | 拥有的图册行数 / 797 |
| `+0x30` CCArray | 每个元素一个 `PM_NodeHandBookIcon` | 该角色拥有的图册行 |
| 内层 `+0x18` u8 | `init` 的 nameType（只影响 gerId==0 的占位图） | 0 |
| 内层 `+0x1c` u32 | gerId（低 16 位），`setMonsterCardDetailByTid` | 图册行的 ger_id |
| 内层 `+0x20` u16 | 形态 rank | 图册行的 rank |
| 内层 `+0x24` u32 | 获得时间，0 → 固定串 `还未捕捉` | 0（§4.3） |
| 内层 `+0x28` u16 | 读但不使用 | 0 |
| 内层 `+0x2a`/`+0x2c` u16 | 图标自己的 `"%d/%d"` | 1/1 |

翻页判据与 0x5AA6 完全同构，只是标志位在 manager+0x164（`getIsNextLimitRankPageSuccess`）。

### 2.7 `cs_gerBook_rankReward` 0x5AAF → 0x5AB1 与 `cs_gerBook_limitRankReward` 0x5ABC → 0x5ABD

两个请求都空体，应答同构（`sc_gerBook_rankReward @0x13cefd0` /
`sc_gerBook_limitRankReward @0x13cf9b0`）：

```
u16 n ; n × { u16 from, u16 to, p_reward_info2 }
```

行对象是 `PM_GerHandBookRankReward{+0x18 from, +0x1a to, +0x20 PM_RewardInfo}`，
`PM_NodeGerHandBookRewardRank::onResetWnd @0x1b3c5ec` 把 from/to 渲染成
`No.%d~No.%d`（1/2/3 换成奖牌图），`initView @0x1b3c3e4` 把 `p_reward_info2`
交给 `PM_RewardInfo::covertoRewardValueArray` 画成奖励图标。
**这两个格子没有 click selector**，所以没有「领取」命令要实现 —— 它们是纯预览。

### 2.8 `cs_gerBook_ability` 0x5AB2 → 0x5AB4（闪光能力）

请求空体（`PM_LayerGerHandBookMain::onFlashAbilityClick @0x16a2a1c` 先发它、再给 0x5AB4 注册
回调，**回调到了才 create 层**，所以零值桩下这一页是空的）。应答
`sc_gerBook_ability @0x13cf3d4`：

```
u16 n                                  // 每个系别一行，共 8 行
row = { u8 dept, u8 +0x18, u8 type, u16 value,
        u8 level, u8 nextType, u16 nextValue, u8 progress }   // 10 字节
```

读序就是 `ReadUINT8/8/8/16/8/8/16/8` 写进一个 `PM_GerHandBookAbility`，
唯一读它的地方是 `PM_LayerGerHandBookFlash::setInfo @0x169fe50`：

| 偏移 | 语义 | 本服务端的值 |
|---|---|---|
| `+0x19` | 系别 id，`getFlashAbilityData @0x13d0864` 拿它和选中的徽章号（1..8）比 | 1..8 |
| `+0x18` | **客户端无任何读路径**（只有 `sc_gerBook_ability_lv_up` 也写它） | 0 |
| `+0x1a` | 当前值的类型：1 = 百分比（`"%s%.1f%%"`，值×0.01）、2 = 整数 | 1 |
| `+0x1c` | 当前值 | `等级 × 100`（即等级%） |
| `+0x1e` | 等级；0 走「当前未激活闪光能力！」分支 | 算出来的等级 |
| `+0x1f` | 下一级的类型 | 1 |
| `+0x20` | 下一级的值；**0 走「满级」分支**（进度用当前级的门槛打印两次） | `(等级+1) × 100` 或 0 |
| `+0x22` | 已拥有数，与下一级模板的 `+0x24`（= 表的「等级数量下限」）拼成 `%d/%d` | 该系别已收集数 |

页面的 8 个徽章是 `PM_NodeGerHandBookFlashIcon::init(type)` 按 1..8 建的（图顺序
7/4/1/5/2/3/6/8 对应 `ui_profession_huizhang_0N.png`），点徽章只是 `postNotification
("GER_SLECTCHAGE", tag)`，层自己 `setSelectType` 后重跑 `setInfo`+`onResetIcon`+`updateEnchatNode`。
所以**服务端只要把 8 行全发齐**，切徽章就不再发任何包。

### 2.9 `cs_gerBook_ger` 0x5AAD → 0x5AAE（切片 5）

- 请求：`{u32 gerId, u16 rank}`（`PM_GerHandBookManager::cs_gerBook_ger @0x13cf044`）。
- 应答：`u8 status(=0)` + `u32 gerId` + `u16 rank` + `u16 n` + `n × u8` 红点 tab
  （`sc_gerbook_ger @0x13d1b84` 先 `SkipUINT8/SkipUINT32/SkipUINT16` 跳过回显头，
  再读列表写 `manager+0x78`，`isTipRed()` 扫它）。
- 语义：服务端把 `(gerId, rank)` 写入 `handbook_read`，该行在后续 `0x5AA3` 里的
  `red` 字节变 0；仍有未读行的其他 tab 继续留在红点列表里。

### 2.10 推送 `0x5AAC` / `0x5AB5`（切片 5）

- `sc_gerBook_unlock` **0x5AAC**：`u16 n` + `n × {u32 gerId, u16 rank, u32 time,
  u16 source, u8 red}`，新精灵入包时推送（`PM_GerHandBookManager::onServerMsgRecv`
  case `0x5aac` 处理）。
- 同一次入包还给**当前打开的 tab** 重发一帧 `0x5AA3`（开着的面板即时多出新行和红点）。
- `sc_gerBook_ability_lv_up` **0x5AB5**：一行 10 字节的 ability row（同 `0x5AB4` 行
  格式：`u8 dept, u8 unused, u8 1, u16 level*100, u8 level, u8 1, u16 next*100, u8 count`）。
  客户端只在 `PM_LayerFightPowerChange` 注册并处理它（`showGerAbilityLvUp`）。
- 仅在拥有集合（每个 `(ger_id, rank 0)` base handbook row）或系别等级真的变化时推送。

---

## 3. 服务端模型

### 3.1 已收集列表（0x5AA3）

`OwnedHandbookRows`（`src/world.cpp`）：遍历角色全部 `ger` 行 → 用
`Catalog::FindHandbookBaseRow(type_id)` 拿到该精灵 **rank 0** 的
`xml/ger_handbook` 行 → 只保留 `label_id == 请求的 tab` 的 → **按 ger_id 去重**
（同一只精灵可能有多只，图册只算一次）→ 按表内 `id` 排序。

`obtain_time` 恒 0、`source` 恒 30（`xml/ger_handbook_source` 的第一行
「来自【创建角色】」）、`red` 恒 0：本服务端没有「获得时间」这一列，也没有
「新形态」的概念（§4.3）。

### 3.2 收集任务进度（0x5AA9）

`HandbookTaskProgress`：按 `xml/ger_handbook_task.task_type` 数**不同精灵**
（`ger.type_id` 去重）：

| `task_type` | 含义（`task_des`） | 本服务端 |
|---|---|---|
| 0 | 累计收集 N 只不同形态的精灵 | 全部精灵 |
| 1–6 | N 只 X 星不同形态（X = type + 1） | `ger.star == X` |
| 7 | N 只 7 星 Mega | 恒 0（没做改造） |
| 8 | N 只 7 星粉色 | 恒 0（没做改造） |
| 9 | N 只不同形态的闪光 | `general.islight` |
| 10–12 | N 只不同的一/二/三转 | 恒 0（没做转生） |

7/8/10–12 返回 0 而不是「猜一个」：改造和转生都不是本服务端能表达的状态
（`ger` 表只有 `type_id/star`），乱数只会让面板显示假进度。

### 3.3 任务奖励（表里没有）

**`xml/ger_handbook_task` 只有四列**（`task_id, task_type, sum_max, task_des`），
没有 `reward`，客户端也不读任何奖励表——奖励完全是服务端说了算。所以这里用的
是本服务端自己的模型，写在这里以免被当成反编译结果：

| 项 | 数量 |
|---|---|
| 金币（`20007`） | `sum_max × 5000` |
| 钻石（`20008`） | `sum_max × 10` |

例：1101（18 只）→ 90000 金币 + 180 钻石；1901（50 只）→ 25 万金币 + 500 钻石。
真要改，只改 `kGerBookGoldPerUnit` / `kGerBookDiamondPerUnit`（`world.hpp`）。
真机截图里「90.00千 / 180」就是这条模型渲染出来的（§5.3）。

### 3.4 领取与持久化

`OnGerBookCommitTask`：

1. 表里没有该 `task_id` → `status 2`；
2. `handbook_claim` 已有行 → `status 1`（本服务端把「已领取」也归到 1，见下）；
3. 进度 `finish < sum_max` → `status 1`；
4. 否则 `GrantRewards`（金币/钻石直接进 `Role::gold`/`Role::diamond`，所以还要
   `PushCurrency` 让顶栏动）+ 落库 + `status 0` + 回显 id + `p_reward_info2`。

`handbook_claim(role_id, task_id, claimed_at)` 是 schema **v28** 的新表，一次性的
领取标记；进度不存（每次从角色精灵重算），所以不存在「进度和奖励对不上」的状态。

> **客户端侧的已知取巧**：`status` 1 和 2 在 `sc_gerBook_commitTask` 里都只是
> 弹一句话（两处 `TK_Message::showMessage` 读的消息 id 是客户端自己查的），
> 反编译看不出它俩分别对应什么文案，所以本服务端把「已领取」和「未完成」都回 1，
> 只保证 0 是成功（成功分支的行为是确定的）。协议级断言因此只检查 0 / 非 0。

### 3.5 跨服排行（0x5AA6）

- **排行值** = 角色拥有的 `(ger_id, rank 0)` 行数，跟八 tab 的「已收集 N/M」是同一个
  集合，只是折成一个数（`GerBookRankOf`，与 `OwnedHandbookRows` 同一来源
  `catalog.FindHandbookBaseRow`，同一只精灵多副本算一次）。**没有新表**。
- **名单** = 本进程 `roles_` 里所有已加载角色（登录过、且此后没重启）。离线角色
  不在快照里，所以不参与排序（§4.1 残余 1）。
- **排序**：`score` 降序，`role_id` 升序做稳定 tie-break（同分的顺序每帧一致）。
- **自己那一行永远下发**，即使排名落到了当前页之外或没有角色（`rank 0` =
  `无排名`）；列表页里只有落在窗口内的行。
- **页窗口** `[10*(page-1), 10*page)`：越界页回 `count 0`（就是翻页停止信号）。
- 区服恒 1（一个进程就是一个区），渲染成 `[1区]`；展示用精灵取该角色图册行 id
  最小的那个（确定性，不依赖精灵插入顺序）。

### 3.6 限时季（0x5AB7 / 0x5ABB）

- **窗口**：本地周的周一到周日（`LocalWeekWindow`），所以「现在」永远在窗口内，
  两个限时页签一直存在；`des` 写的是这段时间的规则。
- **池**：整个图册（`catalog.handbook_rows().size()` = 797），分母与八 tab 的
  「已收集 N/M」一致；分子是拥有的 `(ger_id, rank 0)` 行数。
  为什么不是某个子集：`xml/ger_handbook` 没有活动/轮换列（表头只有
  `id/ger_id/rank/normal_id/label_id/spine_file/ger_name_type`），客户端也不下发池子，
  所以「哪些图鉴行属于本次活动」完全是服务端自己的定义。
- **每行的精灵数组** = 该角色拥有的图册行（按 id 升序，每个 `1/1`），没有上限：
  客户端把它画成一条横向滚动，实测 22 个图标正常。
- 排序、自报行、翻页窗口全部与 0x5AA6 共用同一套代码（`GerBookRankOf` /
  `SortGerBookRank` / `SelfGerBookRankRow`）。

### 3.7 两张奖励榜（0x5AB1 / 0x5ABD）

服务端自己的段位表（`GerBookRewardBand`），只展示不发放：

| 总榜周奖励 | 限时奖励预览 |
|---|---|
| No.1：10 万金币 + 500 钻石 | No.1：20 万 + 1000 |
| No.2~3：6 万 + 300 | No.2~5：10 万 + 500 |
| No.4~10：3 万 + 150 | No.6~20：5 万 + 200 |
| No.11~50：1 万 + 50 | No.21~100：2 万 + 80 |

奖励用现成的 `WriteRewardInfo` 写：**只有计数器也能出图标** ——
`PM_RewardInfo::covertoRewardValueArray` 把每个非零计数器转成一个带内置道具 id
（角色经验 0x4E25、徽章 0x4E26、金币 0x4E27 …）的条目，不需要 `pItemView` 行。
真机截图里的「金币*100.00千 / 钻石*500」就是这么来的。

### 3.8 闪光能力（0x5AB4）

- **系别 = `general` / `supergeneral` 的 `enchantType`**（1..8，0 是非精灵如训练师）：它就是表
  `xml/ger_handbook_flash` 的 `department_id`，水/炎/草/电/飞行/格斗/超能/岩石。
  拿几个可认的精灵验过：蚊香蝌蚪 1 / 小火龙 2 / 妙蛙种子 3 / 皮卡丘 4 / 波波 5 /
  腕力 8 / 迷唇娃 7。
- **计数** = 该系别已拥有的 `(ger_id, rank 0)` 图册行数（与八 tab、两个排行榜同一集合）。
- **等级** = 表里 `等级数量下限 <= 计数` 的最高等级，从 0 开始（0 = 未激活）。
  例：水系门槛 2/4/6/…，拥有 4 只 → 2 级；飞行系门槛 2/4/…，拥有 1 只 → 0 级。
- **数值**：表和客户端都**没有**每级的数值列（模板只有 `+0x24 门槛`、`+0x28 名字`、
  `+0x30 描述`），所以每级 1%（`kGerBookFlashPercentPerLevel = 100`，客户端
  `%.1f%%` 打印为 `1.0%`）是本服自己的取值；描述文字来自表的 `effect_des`。
- **`cs_gerBook_ability_lv_up` 0x5AB5 现为推送**（切片 5）：每次新精灵入包前后
  快照 owned base rows 与每个系别等级，等级上升时推一行对应的 ability row。

---

## 4. 缺口

### 4.1 另外七条 `cs_gerBook_*`

| 请求 | 应答 | 客户端处理 | 状态 |
|---|---|---|---|
| `cs_gerBook_rank` 0x5AA4 `{u8 page}` | 0x5AA6 | `sc_gerBook_rank @0x13ce554`：页号 + 自己的一行 + `u16 n` 排行榜行 | **已落地**（切片 2）：排行值 = `(ger_id, rank 0)` 图册行数，名单 = `roles_`，页大小 10 |
| `cs_gerBook_ger` 0x5AAD `{u32 gerId, u16 rank}` | 0x5AAE | `skip8/skip32/skip16` + `u16 n` + `n × u8` 红点 | **已落地**（切片 5）：写 `handbook_read`，该行 `0x5AA3` red 变 0，回剩余红点 tab 列表 |
| `cs_gerBook_rankReward` 0x5AAF | 0x5AB1 | `u16 n` + `n × {u16 from, u16 to, p_reward_info2}` | **已落地**（切片 3）：本服自己的段位奖励表，只展示不可领 |
| `cs_gerBook_ability` 0x5AB2 | 0x5AB4 | `u16 n` + `n × {u8 dept, u8, u8 type, u16 value, u8 level, u8 nextType, u16 nextValue, u8 progress}` | **已落地**（切片 4）：系别 = `general`/`supergeneral` 的 `enchantType`，等级 = 表门槛，每级 1% |
| `cs_gerBook_timeLimitInfo` 0x5AB6 | 0x5AB7 | `u32 start, u32 end, string des` | **已落地**（切片 3）：每周一 00:00 起的一周，`isOpenLimitRank()` 因此为真 |
| `cs_gerBook_timeLimitRank` 0x5AB8 `{u8}` | 0x5ABB | `u8 page` + 自己的一行 + `u16 n` 行，**每行多一对 u16 和一个精灵数组** | **已落地**（切片 3） |
| `cs_gerBook_limitRankReward` 0x5ABC | 0x5ABD | 同 0x5AB1 | **已落地**（切片 3） |

剩余两条推送（0x5AAC/0x5AB5）已在切片 5 落地（§2.10）：
新精灵入包推 `0x5AAC` + 当前 tab 的 `0x5AA3`，部门闪光等级提升推 `0x5AB5`。
触发点已接入 `OnMailDrawReward`、`OnHomeCirrusOperate`、`OnDSignGetMonReward`、
`OnDailyDraw`（标题奖励与每日奖励两分支）。

整理期抽查（2026-12-30，冻结不改行为）：以下发精灵或改形态路径未接
`PushGerBookAcquired` 快照，若新增/变化的形态对应新的 base handbook row 或提高系别
闪光等级，已打开的宝典不会即时刷新：

- 邮件批量 `OnMailDrawAll`（同时缺 `PushGersNew`）。
- 商店 `OnShopBuy`（同时缺 `PushGersNew`）、`OnShopFamilyLimitBuy`。
- 开箱/扭蛋 `OnBoxFreeOpen`、`OnBoxShop`、`OnBoxShopGet`、`OnBoxFreeGet`、
  `OpenBoxItems`（`OnBoxItem`/`OnBoxItemMulti`）、`OnBoxTicketShop`。
- 其它发精灵 `OnHomesteadCompose`、`OnTrainerRearMature`。
- 变形态 `OnGerPinkGerBranchUpRank`、`OnGer2Exchange`、`OnCombineDoMega`、
  `OnCombineDo`、`OnGerMirrorCommit`。

不纳入：`OnLogin`/`OnRoleSelectGer` 的初始精灵创建与替换发生在登录列表拉取前。
结论：这些缺口只影响已打开宝典界面的即时刷新，`role.gers` 持久化与后续
`0x5AA3`/`0x5AB4` 全量查询仍正确；补齐会改变现有推送序列，本轮按“不改协议行为”
冻结，后续若需要按单模块切片补齐并补回归。

`cs_gerBook_rank` 的四条残余（都不阻塞面板）：

1. **只在线的角色进榜**：`roles_` 里没有离线角色，服务重启后排行榜只剩自己
   一人，直到别人再登录。要做真跨服/全服榜得加一个 `role_handbook_score` 快照表
   （或者启动时把所有角色的 `ger` 过一遍 `xml/ger_handbook`），本轮按「不加表」
   的要求没做。
2. **获得时间恒 0**，所以「最近收集精灵」那格的时间永远渲染成 `还未捕捉`
   （代码里的固定串），精灵卡与名字是对的。要修得先有 `ger.created_at`（§4.3）。
3. **「最近收集」其实是「图册行 id 最小」**，不是真的最近。等有了时间再按时间排。
4. **没有「排名变化」**：`排名变化: %d->%d` 需要历史快照，同一张快照表能解决。

`cs_gerBook_timeLimitInfo` / `timeLimitRank` 的残余（切片 3）：

1. **限时池 = 整个图册**：`xml/ger_handbook` 只有 `id/ger_id/rank/normal_id/label_id/
   spine_file/ger_name_type` 七列，没有任何「活动时间/轮换」列，所以本服把限时季定义
   成「本周的图册收集进度」（`owned/797`），与八 tab 的分母一致（§3.6）。
2. **窗口是滚动的本地周**（周一 00:00 到周日 23:59:59），不是固定活动；跨周后
   榜单会从零开始（因为进度是现算的，本来就没有历史）。
3. **两张奖励榜只展示不发放**：`PM_NodeGerHandBookRewardRank` 没有 click selector，
   客户端就没有领取入口，服务端也没有对应的领取命令可实现（§3.7）。

`cs_gerBook_ability` 的残余（切片 4）：

1. **闪光能力只算等级、不生效**：等级是「该系别已收集数」现算出来的，没有落到 `role`/
   `ger` 上，也没有哪个战斗或副本数值读它。要真生效得把「按系别加百分比」接进
   `battle.cpp` 的数值汇总（同 `法阵/称号` 那种来源）。
2. ~~**升级推送 0x5AB5 没做**~~ **已做（切片 5）**：入包前后快照对比，等级变化时推送。
   但快照只在 `OnMailDrawReward` / `OnHomeCirrusOperate` / `OnDSignGetMonReward` /
   `OnDailyDraw` 接入，其它发精灵路径见 §4.1 整理期抽查清单（已冻结）。
3. **协议断言只盖了 level 0**：`vertical_slice` 的新账号只有起始精灵，所以 27h 只能验
   「未激活」分支；level>0 是靠真机的真实账号（score 22）验的（§5.6）。

推送 `sc_gerBook_unlock` 0x5AAC 已在切片 5 实现（§2.10）：入包时推 `u16 n` +
`n × {u32 gerId, u16 rank, u32 time, u16 source, u8 red}`。

### 4.2 进度条 / 分母

「已收集 N/M」的 M 是客户端 `getGerArray(tab)` 的 `count`（该 label 的表行数：
2星 72、3星 90、4星 108、5星 90、6星 60、7星 112、Mega 105、粉宠 160），
**不是精灵数**——所以 4 星 tab 显示 `8/108` 而不是 `8/36`。这不是服务端能改的。

### 4.3 获得时间 / 来源 / 红点

`GerInfo.obtain_time` 恒 0（客户端会渲染成 1970-01-01），`source` 恒 30。
真要补需要 schema 加 `ger.created_at` + 插入时写时间（`EnsureStarterInventory`、
抽卡、奖励发放……），本次没做以免动到所有发精灵的路径。红点（`+0x26` 与
`m × u8` 那一段）已在切片 5 由 schema v36 `handbook_read(role_id, ger_id, rank)`
实现：拥有但未打开过的行 `red=1`，`0x5AAD` 后置 0 并落库，重启保持。

### 4.4 与图鉴的关系

`xml/ger_handbook_task` 的 83 行**同时**被两个窗口用到：
`PM_GerHandBookManager::initTaskConfig`（宝典，本文件）与
`PM_PokedexManager` 的**空桩**（图鉴那边只用它的 type 来算宝箱进度，
M17_POKEDEX.md §2.5）。两者互不写对方的表。

---

## 5. 验收

### 5.1 协议级

`tools/vertical_slice.py`：

> 2026-12 月奖接入后，新角色在执行宝典断言前已先领到 37350（表行 793、label 8 =
> tab 0x48），所以下面 27 / 27a / 27b / 27d / 27f / 27h / 27i 都按两只精灵
> （5020 + 37350）核对；旧文档里「只有 5020」是月奖精灵接入前的状态。

- **27**：八个 tab 的 0x5AA3。角色拥有 5020（表行 277、label 5）与月奖 37350
  （表行 793、label 8），所以 `type=5` 帧有 1 行 `(5020, 0, 0, 30, 1)`、`type=0x48`
  帧有 1 行 `(37350, 0, 0, 30, 1)`，其余六帧 `n=0`、`firstEntry=0`；每帧红点
  列表都是 `[5, 0x48]`，八帧都要恰好读满（`pos == len`）。
- **27a**：`0x5AAD` 打开 5020；回 `status 0 / gerId 5020 / rank 0`，该页行 `red=0`，
  红点列表只剩 `[0x48]`（37350 仍未读）。
- **27b**：0x5AA9 的 83 行与 `xml/ger_handbook_task` 逐行对齐（id、target），
  每行的 `p_reward_info2` 必须是 `[sum_max*5000, 0, 0, sum_max*10, 0]` 且
  道具/精灵列表为空；type 0（全部形态）finish=2，type 4（5 星）finish=1，
  type 6（7 星）finish=1，其余全是 0。
- **27c**：0x5AAA 拒绝未完成（1901 = 50 只、1101 = 18 只）与不存在的 id，
  且钱包和背包一个字节都不变。

`tools/persistence_check.py` **phase 36**（成功路径）：

1. 停服 → 给角色补足 50 只不同精灵 → 起服：1901 变 `(50/50, claimed 0)`；
2. `0x5AAA 1901` → `status 0`、回显 1901、`[250000, 0, 0, 500, 0]`、
   金币 +25 万 / 钻石 +500；
3. 再领一次 → `status 1`（非成功）；
4. `handbook_claim` 有行；SIGKILL 重启后 1901 仍是 `claimed 1`。

跨服排行（切片 2）的断言是 **27d**：

- page 1 回 `page == 1`、行的 `rank` 是 1..n 连续、`n <= 10`；
- 自己那一行的 `rank >= 1`、`score == 2`（5020 与月奖 37350 的 rank 0 行各算
  一条）、`zone == 1`、`form == 0`、展示精灵 `gerId == 5020`；
- 自己的排名落在本页内时，列表里那条必须与它同名同分同 rank；落到页外时
  （同进程登录过的账号多于 10 个）列表里不应出现它；
- page 2：page 1 未满 10 行则必须 `count == 0`（= 翻页停止信号）；page 1 满 10 行时
  必须是 `rank 11..` 的续页。`vertical_slice` 每次跑会登三个账号，所以第 4 次跑就
  能真走到续页分支（实测 `page=2 rows=[rank 11, rank 12]`）。

注：跨服排行没有落库，所以 `persistence_check` 没有新增阶段。

切片 3 的断言是 **27e / 27f / 27g**：

- **27e**：`0x5AB6` 回的 `start < now < end`、`end - start == 7*86400 - 1`、
  `des` 非空且恰好读满 —— 因为 `isOpenLimitRank()` 是「窗口包含当前时间」，
  这一条就是「两个限时页签到底活没活」的唯一协议级判据；
- **27f**：`0x5AB8` page 1 的排名连续、`n <= 10`、自己那行 `owned == 2` /
  `total == xml/ger_handbook 行数（797）` /
  `icons == [(0, 5020, 0, 0, 0, 1, 1), (0, 37350, 0, 0, 0, 1, 1)]`，每行
  `owned == len(icons)`；page 2 与 27d 同构（空页或 `rank 11..` 续页）；
- **27g**：`0x5AAF` 与 `0x5ABC` 各回 4 个段位，`from <= to`、区间递增且从 1 开始、
  每段至少一个非零奖励，且两张表的内容不同。

切片 4 的断言是 **27h**（`0x5AB4`）：8 行且 `dept` 正好是 1..8，每行
`type == nextType == 1`、`value == level*100`、`nextValue ∈ {0, (level+1)*100}`，
`Σ progress == 27d 自己那行的 score`（同一集合）；**起始精灵妙蛙种子**（`enchantType 3`，
草系一级门槛 2）让 `dept 3` 是 `level 0 / progress 1`，月奖 **37350**（`enchantType 7`，
超能系一级门槛 2）让 `dept 7` 也是 `level 0 / progress 1`，其余系别 `progress 0`。
等级 >0 的分支在协议级仍断不到（27h 时每系最多一只精灵），由真机验（§5.6）。

基线：`vertical_slice` **182 条 ×2**（同一 db 两个账号）、`persistence_check` **147 条**
（四张新帧都不落库）。

切片 5 的断言是 **27a**（已并入 27）与 **27i**：

- **27**：新角色的 0x5AA3 行 `red=1`、全局红点列表 `[5, 0x48]`（月奖 37350 未读）；
  **27a**：`0x5AAD` 回 `status 0 / gerId 5020 / rank 0`，该页行 `red=0`，全局红点
  列表剩 `[0x48]`；
- **27i**：用邮件发 2010（2星草系）并在同会话领取 → 依次收到
  `[0x5AAC, 0x5AA3, 0x5AB5]`：`0x5AAC` 一行 `(2010,0,0,30,1)`；`0x5AA3` 为当前 tab2
  刷新（一行 `red=1`、全局红点 tab `[2, 0x48]`）；`0x5AB5` 10 字节 `dept=3 level=1
  value=100 next=200 progress=2`（起始 5020 也是草系）。
- `persistence_check` 新增 phase：0x5AAD 标记读取 → DB `handbook_read` 有行 +
  该行 `red=0`，SIGKILL 重启后仍 `red=0`。

### 5.2 真机探针（不点 UI）

```bash
~/pkq-venv/bin/python -u tools/frida_gerbook_state.py
```

它照面板的做法连发 0x5AA7 + 八个 0x5AA1，然后读回 manager 自己的字段。
2026-11-12 实测（role 1，22 只精灵，label 3/4/5）：

```
tasks=83
tab1 type=2 info=0
tab2 type=3 info=9 first{ger=3070 rank=0 time=0 source=30 red=0}
tab3 type=4 info=8 first{ger=4030 rank=0 time=0 source=30 red=0}
tab4 type=5 info=5 first{ger=5010 rank=0 time=0 source=30 red=0}
tab5 type=6 info=0   tab6 type=7 info=0
tab7 type=71 info=0  tab8 type=72 info=0
redList=0 firstEntry=0 homeTip=0
```

> 注意：**所有 `NativeFunction` 调用都必须在 GL 线程上**（`drawScene` 的
> `onEnter` 里按帧计数，第 1 帧发请求、第 90 帧读回）。第一版用
> `setTimeout` 在 Frida 自己的线程里读 CCArray，直接把客户端打成
> `SIGBUS (BUS_ADRALN)`。

### 5.3 真机（原 UI 一条闭环，2026-11-12 实测）

1. 主城底栏 `(241,1938)` = `PM_NodeGerHandBookEntry`（`frida_ui_text.py --nodes`
   里挂在它下面的 `CCMenuItemImage` 就是这个屏幕坐标）→ 打开宝典，日志：
   `cmd=0x5aa1 in=2B` + `cmd=0x5ab6`（限时 tab 的零值桩）；
2. 面板默认停在 2 星 tab：**`已收集 0/72`**（role 1 没有 label 2 的精灵，全剪影）；
3. 点右列 `4星`（屏幕 `(970,1135)`）→ `cmd=0x5aa1 type=4 label=4 rows=8` →
   **`已收集 8/108`**，8 只里彩色的三只带名字（水灵 / 含羞苞 / 水伊布），其余剪影
   `???`——这就是 0x5AA3 的 8 行被 `getGerInfo` 按 (gerId, rank) 匹配上的样子；
4. 点「收藏奖励」（`(229,745)`）→ `cmd=0x5aa7 out=2575B` → 列表按
   「可领取 → 进行中 → 已领取」排序，第一张「累计收集18只2星不同形态的精灵
   0/18」奖励图标 **90.00千 金币 + 180 钻石**（= §3.3 的模型），右侧「未完成」印章；
5. 把 role 1 补到 30 只 5 星精灵（`ger` 表插 8 行 `star=5`，**必须在服务端停着的时候
   插**，否则下一次 `SaveRole` 会把 `ger` 表重写成内存里的 22 行）并冷启动后，
   「累计收集30只5星不同形态的精灵 **30/30**」排到第一位、右侧变成「领取」；
6. 点「领取」（`(922,826)`）→ `cmd=0x5aaa in=2B -> out=27B`（= 1 + 2 + 24）、
   日志 `gerbook claim role=1 task=1401 finish=30 ok gold=150000 diamond=300`、
   紧跟三条推送 `0x277d / 0x277f / 0x27c3`，顶栏金币 `42.61百万 → 42.76百万`、
   钻石 `22382 → 22682`；`handbook_claim = (1,1401,<ts>)`；
7. 再点一次「收藏奖励」（重发 0x5AA7）→ 那一行从「可领取」组消失（`claimed=1`
   来自服务端的 0x5AA9），后面的 2 星任务回到列表顶部。

**两处观感差异（记下来，都不是服务端能修的）**：

- 领取成功后**不弹「获得」窗**：`sc_gerBook_commitTask` 的成功分支是
  `PM_RewardInfo::covertoRewardValueArray` → `TK_MessageList::showMessageDetail`，
  我们的帧只有 5 个计数器、0 个道具行，`covertoRewardValueArray` 转不出
  `RewardTempleteValue` 就静默返回，于是没有弹窗（钱和道具都是照发的）。
  想让弹窗出现，就得往 `p_reward_info2` 里塞真实的 `pItemView` 行。
- 领取后当前页面**不刷新**：`PM_LayerGerHandBookReward` 没有 `onServerMsgRecv`，
  只有重新点「收藏奖励」才会重新发 0x5AA7。

### 5.4 真机（切片 2：跨服排行 0x5AA4/0x5AA6，2026-11-12 实测）

坐标（1080×2340，都先用 `frida_ui_text.py --nodes` 校准过）：主城宝典入口
`(241,1938)` → 面板右上四个小按钮 `(103,755)` 跨服排行 / `(235,755)` 收藏奖励 /
`(376,752)` 闪光能力 / `(513,752)` 规则 → 排行页两个翻页按钮 `(152,1771)` 左 /
`(928,1771)` 右 → 关窗 `(1026,472)` 回到宝典主页。

1. 点 `(103,755)` → 服务端日志 `[world] gerbook rank role=1 page=1 rows=1/1
   self=1 score=22`、`cmd=0x5aa4 in=1B -> out=65B`；面板直接渲染出来：标题
   `精灵收藏榜`、两个页签 `收藏总榜单`/`总榜周奖励`、表头
   `收藏家 | 区服 | 已完成数量 | 最近收集精灵`；行 = 金牌 + `vsh11106` + `[1区]` +
   `22` + 走路草卡；**底部常驻的那一行是自己**（`getOwnerRank` 那条，同数据）。
2. 点右「翻页」`(928,1771)` → `page=2 rows=0/1`、`out=34B`，面板**不清空**已有列表
   （正好是源码里“失败不动数组/不动 `+0x144`”的行为），屏幕中间弹绿字
   **`最后一页了`** —— 这就是 `getIsNextRankPageSuccess() == 0` 的唯一可见表现。
3. 为了看到“多行”，另起一条 TCP 会话登一个已有账号（`tools/vertical_slice.py`
   的 `Client`，只需 `0x2711` 登录、然后挂着不断开；见 §6 的两行脚本），
   再关窗重开：`page=1 rows=2/2`，列表变成两行：金牌 `vsh11106` `22` 走路草 /
   银牌 `guest` `1` 妙蛙种子 —— 奖牌、区服、数量、展示精灵四个字段全对。

> 注意：`roles_` 只有在**服务重启**时才清空，所以刚登录过的账号会一直留在榜上
> （包括 `vertical_slice` 建的测试号）。想在真机上看到干净的单行榜，先重启服务端。

### 5.5 真机（切片 3：四个页签全亮，2026-11-12 实测）

坐标：宝典 → 跨服排行 `(103,755)` → 排行窗口的四个页签
`(165,662)` 收藏总榜单 / `(415,662)` 总榜周奖励 / `(665,662)` 限时收藏 /
`(915,662)` 限时奖励预览（`(290,661)`/`(790,661)` 是标题两侧的装饰箭头）。

1. 加载时就发 `cmd=0x5ab6 in=0B -> out=74B`（`TK_SceneLoading::initDataOnFrame`），
   日志 `gerbook limit info role=1 start=1794153600 end=1794758399`；
2. 开排行窗口：**四个页签都出现了**（之前只有两个）——`isOpenLimitRank()` 从假变真：
   `2026-11-9 00:00:00` 是本周一、`2026-11-15 23:59:59` 是本周日；
3. 点 `限时收藏` → `cmd=0x5ab8 in=1B -> out=795B`，行 = 金牌 `vsh11106` `[1区]`
   **`22/797`** + 一条横向精灵条（每个图标下面 `1/1`），底部常驻自己那行同样数据，
   下方的日期区间与描述 `限时图册：每周一 00:00 重置，按已收集图册排名` 都渲染出来；
4. 再点右「翻页」 → `page=2 rows=0/1`，弹 **`最后一页了`**（限时榜的
   `getIsNextLimitRankPageSuccess` 与总榜同一套语义）；
5. 点 `总榜周奖励` → `cmd=0x5aaf out=114B`：金/银/铜牌 + `金币*100.00千 / 钻石*500`，
   往下滑能看到 `No.11~No.50` 那档；点 `限时奖励预览` → `cmd=0x5abc out=114B`，
   更高的阶梯（`200.00千 / 1000` … `No.21~No.100`）。

### 5.6 真机（切片 4：闪光能力，2026-11-12 实测）

从宝典右上点 `闪光能力 (376,752)` → `cmd=0x5ab2 in=0B -> out=82B`（2 + 8×10），
服务端日志（角色 1，score 22）：

```
[world] gerbook ability role=1 depts=8 1:2/4 2:1/2 3:3/6 4:1/1 5:0/1 6:1/2 7:1/3 8:2/3
```

这八个 `等级/拥有数` 与直接查库算出来的完全一致（角色 1 的 22 只精灵按
`general`/`supergeneral` 的 `enchantType` 分组就是 4/2/6/1/1/2/3/3）。页面默认停在**飞行系**（`init` 写死
`selectType = 5`）：

| 徽章 | 屏幕 |
|---|---|
| 飞行系（默认） | 拥有【飞行系】Max品阶【闪光精灵】：`1/2` 只；当前 **未激活闪光能力！**；下一级 `战役副本中经验加成1.0%`；能力等级 `0级` |
| 水系 | `4/6` 只；当前 `飞机装备CD时间减少2.0%`；下一级 `…3.0%`；能力等级 `2级` |
| 超能系 | `3/4` 只；当前 `1.0%`；下一级 `2.0%`；能力等级 `1级` |

三条分别验证了 `level 0`、`level 2`、`level 1` 三种分支，以及 `progress`、`nextValue`、
表的描述文字三个字段。**徽章位置会转**：点一个徽章后，当前系别会移到正下方大圆，
其余七个换位，所以截图里的坐标不可重复使用。

---

### 5.7 真机（切片 5：红点 + 推送，2026-12-18 实测）

冷启动（`bash tools/m5_launch.sh`）→ 主城 `(540,1900)` → 点 `(241,1938)` 开原
`PM_LayerGerHandBookMain`（`0x5aa1`/`0x5ab6`）。首次 `0x5AA3` 的 row `red=1`、
`red_tabs=[5]`（tab5 带红点，截图 `artifacts/a9_gerbook_tab5_red_20261218.png`）；
点开带红点的格子（真实 UI tap）→ `[world] gerbook ger role=1 ger=5020 rank=0 red=3`、
`0x5aad in=6B -> out=12B`，`handbook_read=(1,5020,0)`，该行 `red=0`、tab5 红点消失
（`artifacts/a9_gerbook_tab5_read_20261218.png`）。

推送：在第二会话发一封带 5040 精灵的邮件并领取 →
`[world] mail claim role=1 mail=19 items=0 gers=1 ...`、
`[world] gerbook unlock push role=1 rows=1`、
`[world] gerbook ability lvup push role=1 dept=2 level=2 count=3`，向已开面板的
session 推 `0x5aac out=15B` / `0x5aa3 out=36B` / `0x5ab5 out=10B`；面板 tab5
即时多出该行（`a9_gerbook_before_push_20261218.png` vs
`a9_gerbook_after_push_20261218.png`），闪光能力页炎系 `能力等级 2`
（`a9_gerbook_flash_fire_lv2_20261218.png`）。重启服务端 + 冷启动后 tab5 仍无红点、
`ger` 表里 5040 仍在（`a9_gerbook_after_restart_tab5_20261218.png`）。

---

## 6. 复现

```bash
# 协议级
cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build
rm -f /tmp/pkq-vs.db && ./build/pkq-server --port 12384 --db /tmp/pkq-vs.db &
python3 tools/vertical_slice.py 12384 vs1     # 181 条
python3 tools/vertical_slice.py 12384 vs2     # 同一 db 第二个账号，再来一遍
python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 147 条，含 phase 36

# 真机
pkill -f "pkq-server --port 12381" && bash tools/m5_launch.sh   # ~3 分钟
~/pkq-venv/bin/python -u tools/frida_gerbook_state.py          # 读回 manager
adb shell input tap 241 1938                                   # 主城 → 宝典
adb shell input tap 103 755                                    # → 跨服排行（0x5AA4）
adb shell input tap 928 1771                                   # → 下一页（应弹「最后一页了」）
adb shell input tap 665 662                                    # → 限时收藏（0x5AB8）
adb shell input tap 415 662                                    # → 总榜周奖励（0x5AAF）
adb shell input tap 915 662                                    # → 限时奖励预览（0x5ABC）
adb shell input tap 376 752                                    # → 闪光能力（0x5AB2）

# 第二条在线会话（让排行榜出现 2 行；不改任何数据，只是登录后挂着）
python3 - <<'EOF'
import struct, sys, time
sys.path.insert(0, 'tools')
import vertical_slice as vs
c = vs.Client(12381)
c.call(vs.CMD_VERSION)
name = b'guest'
c.call(vs.CMD_LOGIN, struct.pack('>H', len(name)) + name)
time.sleep(180)   # 看着面板的期间别断开：roles_ 只有重启才清
EOF
```

改服务端后必做的两件事：`pkill -f "pkq-server --port 12381"` 再
`bash tools/m5_launch.sh`（它会自己起服务端、冷启动客户端）。

---

## 7. 相关文档

| 文件 | 关系 |
|---|---|
| `M17_POKEDEX.md` | 同一个 `xml/ger_handbook_task` 的另一个使用者（图鉴宝箱），§2.5 说明了它为什么不在图鉴帧里 |
| `PLAN_B.md` §3 | 批 3 = 宝典；本文件是批 3 的切片 1 |
| `HANDOFF.md` | 当前入口、基线、环境与不可达项 |
| `reverse/CODE_MAP.md` | 反编译流水线与 `readable/` 目录约定 |
