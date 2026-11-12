# M20 宝典（PM_GerHandBookManager，`xml/ger_handbook`）

> 状态：**切片 1（面板的已收集列表 + 83 条收集任务 + 领取）已落地**，schema **v28**
> （`handbook_claim`）。协议级断言在 `tools/vertical_slice.py` 27/27b/27c 与
> `tools/persistence_check.py` phase 36，真机探针 `tools/frida_gerbook_state.py`。
> **这一批第一次做到了「原 UI 一条闭环」**：主城底栏 `(241,1938)`
> （`PM_NodeGerHandBookEntry`）真的会 `PM_GerHandBookInterface::create`，所以
> 「进面板 → 看数据 → 点领取 → 重启还在」全部能在客户端里点出来（§5.3）。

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

**不做（§4）**：跨服排行（0x5AA4/0x5AA6）、精灵详情红点（0x5AAD/0x5AAE）、
排行奖励（0x5AAF/0x5AB1、0x5ABC/0x5ABD）、闪光能力（0x5AB2/0x5AB4）、
限时（时间限制）tab（0x5AB6/0x5AB7、0x5AB8/0x5ABB）、服务端推送（0x5AAC）。

---

## 2. 命令对与线格式

宝典是**唯一**一批应答号不是「请求号 + 1」的命令族，`include/pkq/frame.hpp` 的
`ResponseCommandFor` 里因此有一张小表：

| 请求 | 应答 | 说明 |
|---|---|---|
| `cs_gerBook_info` **0x5AA1** | `sc_gerBook_info` **0x5AA3** | +2 |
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

---

## 4. 缺口

### 4.1 另外七条 `cs_gerBook_*`

| 请求 | 应答 | 客户端处理 | 状态 |
|---|---|---|---|
| `cs_gerBook_rank` 0x5AA4 `{u8 page}` | 0x5AA6 | `sc_gerBook_rank @0x13d0ac0`：页号 + 自己的一行 + `u16 n` 排行榜行 | 未做（跨服排行，需要跨角色数据） |
| `cs_gerBook_ger` 0x5AAD `{u32 gerId, u16 rank}` | 0x5AAE | `skip8/skip32/skip16` + `u16 n` + `n × u8` 红点 | 未做（详情页红点，本服务端没有「新」的概念） |
| `cs_gerBook_rankReward` 0x5AAF | 0x5AB1 | `u16, u16, u16` | 未做 |
| `cs_gerBook_ability` 0x5AB2 | 0x5AB4 | `u16,u8,u8,u8,u16,u8,u8,u16,u8`（闪光能力列表） | 未做 |
| `cs_gerBook_timeLimitInfo` 0x5AB6 | 0x5AB7 | `u32,u32,string` | 未做（限时 tab 的开启时间） |
| `cs_gerBook_timeLimitRank` 0x5AB8 `{u8}` | 0x5ABB | 27 个字段 + 排行榜 | 未做 |
| `cs_gerBook_limitRankReward` 0x5ABC | 0x5ABD | `u16,u16,u16` | 未做 |

这些现在都由 `generated_handlers.cpp` 的零值桩应答（日志里能看到
`[cs_gerBook_timeLimitInfo] (no params)`），面板对应按钮点了是空页/空表，
不会崩。**唯一有风险的是 0x5AA6/0x5ABB**：排行榜帧里有 `string` 与嵌套行，
零值桩下客户端会拿到空名字，但没有解引用空指针的路径（`onResetWnd` 先判 count）。

推送 `sc_gerBook_unlock` 0x5AAC（解析是 `SkipUINT8/SkipUINT32/SkipUINT16` +
`u16 n` + `n × u8`）也就没做——本服务端不会「解锁新形态」。

### 4.2 进度条 / 分母

「已收集 N/M」的 M 是客户端 `getGerArray(tab)` 的 `count`（该 label 的表行数：
2星 72、3星 90、4星 108、5星 90、6星 60、7星 112、Mega 105、粉宠 160），
**不是精灵数**——所以 4 星 tab 显示 `8/108` 而不是 `8/36`。这不是服务端能改的。

### 4.3 获得时间 / 来源 / 红点

`GerInfo.obtain_time` 恒 0（客户端会渲染成 1970-01-01），`source` 恒 30。
真要补需要 schema 加 `ger.created_at` + 插入时写时间（`EnsureStarterInventory`、
抽卡、奖励发放……），本次没做以免动到所有发精灵的路径。红点（`+0x26` 与
`m × u8` 那一段）同理：本服务端没有「未查看」状态。

### 4.4 与图鉴的关系

`xml/ger_handbook_task` 的 83 行**同时**被两个窗口用到：
`PM_GerHandBookManager::initTaskConfig`（宝典，本文件）与
`PM_PokedexManager` 的**空桩**（图鉴那边只用它的 type 来算宝箱进度，
M17_POKEDEX.md §2.5）。两者互不写对方的表。

---

## 5. 验收

### 5.1 协议级

`tools/vertical_slice.py`：

- **27**：八个 tab 的 0x5AA3。新角色只有 5 星初始精灵 5020（表行 277、label 5），
  所以只有 `type=5` 那一帧有 1 行 `(5020, 0, 0, 30, 0)`，其余七帧
  `n=0`、`firstEntry=0`、红点列表空；八帧都要恰好读满（`pos == len`）。
- **27b**：0x5AA9 的 83 行与 `xml/ger_handbook_task` 逐行对齐（id、target），
  每行的 `p_reward_info2` 必须是 `[sum_max*5000, 0, 0, sum_max*10, 0]` 且
  道具/精灵列表为空；`task_type == 4`（5 星）的 finish 全是 1，其余全是 0。
- **27c**：0x5AAA 拒绝未完成（1901 = 50 只、1101 = 18 只）与不存在的 id，
  且钱包和背包一个字节都不变。

`tools/persistence_check.py` **phase 36**（成功路径）：

1. 停服 → 给角色补足 50 只不同精灵 → 起服：1901 变 `(50/50, claimed 0)`；
2. `0x5AAA 1901` → `status 0`、回显 1901、`[250000, 0, 0, 500, 0]`、
   金币 +25 万 / 钻石 +500；
3. 再领一次 → `status 1`（非成功）；
4. `handbook_claim` 有行；SIGKILL 重启后 1901 仍是 `claimed 1`。

基线：`vertical_slice` **175 条 ×2**（同一 db 两个账号）、
`persistence_check` **147 条**。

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

---

## 6. 复现

```bash
# 协议级
cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build
rm -f /tmp/pkq-vs.db && ./build/pkq-server --port 12384 --db /tmp/pkq-vs.db &
python3 tools/vertical_slice.py 12384 vs1     # 175 条
python3 tools/vertical_slice.py 12384 vs2     # 同一 db 第二个账号，再来一遍
python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 147 条，含 phase 36

# 真机
pkill -f "pkq-server --port 12381" && bash tools/m5_launch.sh   # ~3 分钟
~/pkq-venv/bin/python -u tools/frida_gerbook_state.py          # 读回 manager
adb shell input tap 241 1938                                   # 主城 → 宝典
```

改服务端后必做的两件事：`pkill -f "pkq-server --port 12381"` 再
`bash tools/m5_launch.sh`（它会自己起服务端、冷启动客户端）。

---

## 7. 相关文档

| 文件 | 关系 |
|---|---|
| `M17_POKEDEX.md` | 同一个 `xml/ger_handbook_task` 的另一个使用者（图鉴宝箱），§2.5 说明了它为什么不在图鉴帧里 |
| `PLAN_B.md` §3 | 批 3 = 宝典；本文件是批 3 的切片 1 |
| `HANDOFF_NEXT.md` §5 | 下一刀（批 5 联机）与本批残余 |
| `reverse/CODE_MAP.md` | 反编译流水线与 `readable/` 目录约定 |
