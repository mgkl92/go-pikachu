# M17 图鉴收藏（PM_PokedexManager，`xml/description/pokedex`）

> 状态：**切片 1 已落地**（`ace2c88`；`cs_gather_manual_info` 0x2D59 / `cs_gather_manual_info_for_tag`
> 0x2D54，只读，schema 不变 v24）。协议级断言在 `tools/vertical_slice.py` 22k/22l，
> 真机用 `tools/frida_pokedex_state.py` 验客户端把两帧解析进了 `PM_PokedexManager`。
> **窗口本身打不开**：`PM_LayerPokedex` 只有 `PM_LayerCampaign` 的精灵节点会 `create`
> （`onGerClick @0x13d4ea4` / `onLightGerClick @0x13d4f38`），主城没有入口；主城底栏
> `(241,1938)` 开的是另一个窗口 **宝典**（`PM_GerHandBookManager`，`cs_gerBook_*`）。
> 所以本切片只能验到「客户端按真实布局吃下了帧」，面板渲染留到能进去的那一天。

---

## 1. 目标与边界

**目标**：图鉴窗口打开时，客户端按服务端下发的数据画出每个精灵已收集的形态、
79 条收集任务的进度，以及四个图鉴宝箱的领取状态。

**切片 1 只做两条 info**（本文件）：

- `cs_gather_manual_info` 0x2D59：全局收集任务列表 + 4 个宝箱标记；
- `cs_gather_manual_info_for_tag` 0x2D54：一个 tab（1–5）的形态列表。

**不做**：领取（`cs_gather_manual_collect_draw` 0x2D5B）、推送
（`sc_gather_manual_update @0x1b8e250`）、宝箱奖励映射、宝典（`cs_gerBook_*` 十条命令）。
这些都在 §4 里列成缺口。

---

## 2. 命令对与线格式

### 2.1 `cs_gather_manual_info` 0x2D59 → 0x2D5A

请求空体（`WriteBegin / WriteUINT8(0) / WriteUINT16(0x2D59) / WriteEnd`，
`PM_PokedexManager::cs_gather_manual_info @0x1b8e6fc`）。

应答 `sc_gather_manual_info @0x1b8e7c8`：

```
u16 n
n × p_collect_unit
u16 m                 // 宝箱标记个数，客户端循环里 cmp w19,#4 之后停，最多 4 个
m × u8                // 每个写进 manager+0x40..0x43
```

单位列表写进 `manager+0x78`（`getTotalCollecList @0x1762ef8`），四个标记写进
`manager+0x40..0x43`；`PM_LayerPokedex::onBox2 @0x1763e10` 就是拿这个列表 + 标记画宝箱。

### 2.2 `p_collect_unit`

`p_collect_unit::create @0x1b8de7c` 逐字段读，getter 读回的偏移是权威的：

| 线序 | 字段 | 偏移 | getter |
|---|---|---|---|
| 1 | `u32 taskID` | +0x18 | `gettaskID @0x1762e90` |
| 2 | `u32 finish` | +0x1c | `getfinish @0x1762e98` |
| 3 | `u8 state` | +0x20 | `getstate @0x1762ea0` |
| 4 | `u8 type` | +0x21 | `gettype @0x1762eb0` |
| 5 | `u8 tag` | +0x22 | `gettag @0x1762eb8` |

**注意**：交接文档早先写的顺序（`type, tag, state`）是反的——按 `create` 的读取顺序
和 getter 偏移，`state` 在 `type`/`tag` 前面，整条记录 11 字节。`type` 是
`xml/ger_handbook_task.task_type`，`taskID` 是 `task_id`。

### 2.3 `cs_gather_manual_info_for_tag` 0x2D54 → 0x2D55

请求 `u8 tag`（`PM_LayerPokedex::init` 和 `TK_SceneLoading::initDataOnFrame` 各发一次
1..5；`PM_PokedexManager::cs_gather_manual_info_for_tag @0x1b8dfc0`）。

应答 `sc_gather_manual_info_for_tag @0x1b8e09c`：

```
u8  tag               // 回显！见下
u16 n
n × p_ger_manual_unit
u16 m
m × p_collect_unit
```

两个数组进 `GatherData{tag @+0x18, manual list @+0x20, collect list @+0x28}`，
对象存到 `manager+0x18+8*(tag-1)`；`tag > 5` 直接返回，`tag == 0` 会算成 -1 索引。

**回显的 tag 是必需的**：解析函数第一件事就是 `ReadUINT8` 当 tag，再拿它选槽位。
2026-11-11 的真机探针就是靠这个发现第一版漏了字节——回的帧以 `u16 n` 开头，
高字节 0 被当成 tag=0，客户端算到 `manager+0x10`（那里非空）后直接 return，
五个 tab 全是 null；补上 tag 后五个 tab 立刻有 20/22/23/19/20 条。

### 2.4 `p_ger_manual_unit`

`p_ger_manual_unit::create @0x1b8ddec`：

| 线序 | 字段 | 偏移 | getter |
|---|---|---|---|
| 1 | `u32 gerTypeID` | +0x18 | `getgerTypeID @0x1762e80` |
| 2 | `u8 gerManual` | +0x1c | `getgerManual @0x1762e88` |
| 3 | `u8 tag` | +0x1d | `gettag @0x1762eac` |

`gerTypeID` 是 `general.gertypeid`（`PM_NodePokedex::init @0x17647d8` 用它调
`TK_GerManager::getGerTempleteByID`），`tag` 是 tab。`gerManual` 按形态位图用：
bit `(shapecount-1)` 表示该形态已收集——`xml/description/pokedex` 里同一只精灵有
3–4 行（`shapecount` 1..4），正好对应 `xml/ger_handbook.rank` 的 0/10/20(/30)。

### 2.5 表

| 表 | 行数 | 字段 | 用途 |
|---|---|---|---|
| `xml/description/pokedex`（和 `pokedex2` 同内容） | 346 | `id, gerID, area, shapecount, gerlight` | 细胞表：104 只精灵，area 1–5（60/66/69/71/80 行），shapecount 1–3（7 星 1–4） |
| `xml/ger_handbook_task` | 83 | `task_id, task_type, sum_max, task_des` | 收集任务；type 0 全部 / 1–6 二到七星 / 7 Mega / 8 粉色 / 9 闪光 / 10–12 一二三转 |
| `xml/ger_handbook` | 797 | `id, ger_id, rank, normal_id, label_id` | 同一批形态的另一种编号（`rank` 0/10/20/30 与 0/4/7/10/13），`label_id` 1–8 |
| `xml/pokedex_reward` | 12 | `rewardid` 1001–1006 / 2001–2006 | 宝箱奖励，映射未定（§4） |

`pokedex` 表的 `gerlight` 是闪光形态的 type id（2010 → 22010，`general.islight=0`
的那只的 `lightself`），所以闪光不占额外行。

---

## 3. 服务端模型（`Catalog` + `World`）

**已收集形态**：本服务端没有转生/品阶，`ger` 表只有 `type_id`/`star`，所以一只精灵
只算 **基础形态**（`shapecount = 1`，位图 bit0）。`PokedexOwnedForms` 因此返回 1 或 0；
以后做转生时把 `rank` 映射进来即可，帧不用改。

**任务进度** `PokedexTaskProgress`（`src/world.cpp`）：

| `task_type` | 统计 | 本服务端 |
|---|---|---|
| 0 | 所有已收集形态 | 拥有的不同精灵数 |
| 1–6 | 2–7 星（`general.gestar`）的形态 | 对应星数的不同精灵数 |
| 9 | 闪光（`general.islight`） | 拥有的闪光精灵数 |
| 7/8/10–12 | 7 星 Mega / 粉色 / 1–3 转 | 恒 0（这些形态本服务端不存在） |

`finish = min(数量, sum_max)`（`sum_max` 是「完成数量上限」）；同一只精灵只算一次
（表里的描述是「累计收集 N 只…**不同形态**的精灵」）。`state` 一律发 0
（`kPokedexTaskOpen`），因为 0x2D5B 还是桩，先把「可领取」画出来会是个点不动的按钮。

**四个宝箱标记**：切片 1 全发 0（未领取），且固定发 4 个字节——客户端循环上限是 4。

**per-tab 的 collect 列表**：发空。`ger_handbook_task` 没有 area 列，任务列表走
0x2D5A 的全局列表；per-tab 的第二段留给以后有证据时再填。

---

## 4. 缺口与未定项

1. **`p_collect_unit.state` 枚举**：未定（0/1/2 还是 1/2/3）。切片 1 只发 0，
   面板会画成进度行；做领取时必须先在 `tableCellAtIndex` 的 switch 里读出来。
2. **四个 `u8` 标记的语义**：推测是四个图鉴宝箱的「已领取」，`manager+0x40+i`
   在 `onBox1`/`onBox2` 里被读；全 0 至少让客户端认为没领过。
3. **`pokedex_reward` 的 12 个 `rewardid`** 与谁对应：不是 `task_id`，大概率是
   5 个 area 的箱子（6+6）。要在 `PM_PokedexManager::getChapterRewardByIDEi @0x1b8eb2c`
   / `initReward @0x1b8ed80` 里确认。
4. **领取**：`cs_gather_manual_collect_draw` 0x2D5B → 0x2D5C（请求 `u32`，应答 `u8`），
   以及推送 `sc_gather_manual_update @0x1b8e250`（`u16 n + n×p_ger_manual_unit +
   u16 m + m×p_collect_unit`，两段都是增量）。
5. **per-tab collect 列表**：客户端为每个 tab 存了一份 collect 列表，但表里没有 area
   列，暂发空。
6. **入口**：`PM_LayerPokedex::create(int)` 只有两个调用点，都在 `PM_LayerCampaign`
   （`onGerClick` / `onLightGerClick`，参数 1 = 闪光模式）。主城 `PM_NodeGerHandBookEntry`
   走的是 function type 848 = `PM_GerHandBookInterface`（宝典），`(241,1938)` 开的也是它，
   13 条 `cs_gerBook_*` 命令目前全是零值桩。要真机看面板，得先修好「冒险」入口
   （`M8_DUNGEONS.md` 记的死按钮）或找到战役层的精灵节点。
7. **宝典（gerBook）是另一套**：`cs_gerBook_info` 0x5AA1 / `cs_gerBook_timeLimitInfo`
   0x5AB6 等 10 条，和本文件的 `cs_gather_manual_*` 不是同一条链。

---

## 5. 验收

**协议级**（`tools/vertical_slice.py` 步骤 22k / 22l，共 +2 条；整套 160 条）：

- 22k：`0x2D59` 回 83 条 `p_collect_unit`，id/type 与 `xml/ger_handbook_task` 一致，
  `finish` 只有 5 星（type 4）与全部（type 0）两组为 1（角色唯一精灵是初始 5020），
  `state=0`、`tag=0`，尾部 4 个标记全 0，帧完整消费；
- 22l：五个 tab 各回自己的 `tag` 回显、形态数与 `xml/description/pokedex` 的 area
  分组一致（20/22/23/19/20），只有 tab 2 里 `5020` 的 `gerManual=1`，collect 列表为空，
  帧完整消费。

**真机**（2026-11-12 00:0x，客户端冷启动停在主城，`data/pkq.db` 未改）：

`~/pkq-venv/bin/python -u tools/frida_pokedex_state.py`：

```
manager=0x73e233c8b0
global n=83 [0]{id=1101 finish=0 state=0 type=1 tag=0} …
flags=0000
tag1 tag=1 manual=20 collect=0 mask5020=-1
tag2 tag=2 manual=22 collect=0 mask5020=1
tag3 tag=3 manual=23 collect=0 mask5020=-1
tag4 tag=4 manual=19 collect=0 mask5020=-1
tag5 tag=5 manual=20 collect=0 mask5020=-1
```

这是客户端**自己的**解析结果（`manager+0x78` 与 `+0x18+8*(tag-1)` 的 GatherData），
不是服务端日志——帧长度/字段顺序错一个字节，`n` 或 tab 就会对不上。
服务端日志同时有 `gather manual role=1 tasks=83 complete=0 flags=4` 与
`gather manual tag=2 gers=22 owned=1`。

---

## 6. 复现

```bash
cd ~/pi-cwd/20261023/pkq/server
export PATH="$HOME/android-sdk/platform-tools:$HOME/android-sdk/emulator:$PATH"

# 1. 基线（160 / 130）
cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build

# 2. 协议级
rm -f /tmp/vs.db && ./build/pkq-server --port 12384 --http-ports 12480 \
  --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
python3 tools/vertical_slice.py 12384 m17a
python3 tools/vertical_slice.py 12384 m17b
pkill -f "port 12384"

# 3. 真机（改过服务端先 pkill 12381 再 m5_launch）
bash tools/m5_launch.sh
~/pkq-venv/bin/python -u tools/frida_pokedex_state.py
```

客户端停在主城即可，不需要打开任何面板（面板入口见 §4.6）；探针直接调用面板
`init` 会调的那两个请求函数，让客户端自己走一遍收包与解析。
