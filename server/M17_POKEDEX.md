# M17 图鉴收藏（PM_PokedexManager，`xml/description/pokedex`）

> 状态：**切片 1（两条 info，`ace2c88`）与切片 2（宝箱领取 + 推送，2026-11-12）都已落地**。
> 切片 2 的关键更正：0x2D5A/0x2D55 里的 `p_collect_unit` **不是** `xml/ger_handbook_task`
> 的收集任务行，而是 6 个**图鉴宝箱**（`xml/pokedex_reward`，id 1001/2001 + 1002–1006 /
> 2002–2006）；那 83 条 `ger_handbook_task` 属于**宝典**（只有
> `PM_GerHandBookManager::initTaskConfig @0x13cdf94` 会读），我们已经不再把它塞进图鉴帧。
> `cs_gather_manual_collect_draw` 0x2D5B → 0x2D5C 与推送 0x2D57 已实现，schema **v27**
> （`pokedex_claim`）。协议级断言在 `tools/vertical_slice.py` 22k/22l/22m 与
> `tools/persistence_check.py` phase 35，真机用 `tools/frida_pokedex_state.py`（读状态）与
> `tools/frida_pokedex_claim.py`（在客户端里发 0x2D5B 再读回）。
> **2026-12-18 更新：窗口已能从主城原入口打开并真机验收（ARM64 A8）**。旧结论
> 「窗口本身打不开」已被推翻：`PM_LayerPokedex` 仍只有 `PM_LayerCampaign` 的两个
> caller（`onGerClick @0x13d4ea4` / `onLightGerClick @0x13d4f38`），但 HUD 图鉴按钮
> 此前被 `initSelectGer` 藏起来（见 §4.6），补上客户端 HUD reset 后主城 `(95,1182)`
> 直接打开原面板；自然打开、tab 切换、宝箱领取 `0x2D5B`→`0x2D5C`、推送 `0x2D57`
> 即时刷新、重启后 `pokedex_claim` 仍在，全部真机取证（§5.7）。主城底栏
> `(241,1938)` 仍是另一个窗口 **宝典**（`PM_GerHandBookManager`，`cs_gerBook_*`）。

---

## 1. 目标与边界

**目标**：图鉴窗口打开时，客户端按服务端下发的数据画出每个精灵已收集的形态、
每个 tab 的 6 个 图鉴宝箱 的进度与领取状态，并能领取。

**切片 1**（两条 info）：

- `cs_gather_manual_info` 0x2D59：全局列表（两个跨 tab 的宝箱）+ 4 个宝箱标记；
- `cs_gather_manual_info_for_tag` 0x2D54：一个 tab（1–5）的形态列表。

**切片 2**（本文件）：领取 `cs_gather_manual_collect_draw` 0x2D5B → 0x2D5C、
推送 `sc_gather_manual_update` 0x2D57、`xml/pokedex_reward` 映射、`state` 枚举。

**不做**：宝典（`cs_gerBook_*` 十条命令，批 3）、图鉴入口（§4.6）。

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
`manager+0x40..0x43`；`PM_LayerPokedex::onBox2 @0x1863e18` 就是拿这个列表 + 标记画宝箱。

**这个列表里只能放「跨 tab 的宝箱」**：`onResetWnd @0x1866a54` 只取**第一条** `type`
匹配当前模式的记录去画公共宝箱（mode 0x25c == 0 取 `type==1`，闪光取 `type==2`），
`onBox2` 再把同一条的 `taskID` 交给 `getChapterRewardByID @0x1c8eb2c` 做预览。
本服务端因此固定发 2 条：1001（全 104 只精灵，`type=1`、`tag=0`）与 2001（闪光，
`type=2`）。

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
**槽位只填一次**：解析函数第一行就是 `if (slot != 0) return`，所以每个 tab 只有在
第一次请求时才会被写入（服务端不需要为重复请求做去重）。

per-tab 的 collect 列表放该 tab 的两个宝箱（`1001+tag` 与 `2001+tag`）：
`PM_LayerPokedex::checkOne @0x1865ed0` 只接受 `tag` 等于当前 tab 的记录，
这就是 tab 内那个宝箱格子的数据来源。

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
| `xml/ger_handbook_task` | 83 | `task_id, task_type, sum_max, task_des` | **宝典**的收集任务（`PM_GerHandBookManager::initTaskConfig @0x13cdf94`）；type 0 全部 / 1–6 二到七星 / 7 Mega / 8 粉色 / 9 闪光 / 10–12 一二三转 |
| `xml/ger_handbook` | 797 | `id, ger_id, rank, normal_id, label_id` | 同一批形态的另一种编号（`rank` 0/10/20/30 与 0/4/7/10/13），`label_id` 1–8 |
| `xml/pokedex_reward` | 12 | `rewardid` 1001–1006 / 2001–2006 + `<reward rewardtype rewardvalue rewardnum>` | 图鉴宝箱奖励；映射见 §2.6 |

`pokedex` 表的 `gerlight` 是闪光形态的 type id（2010 → 22010，`general.islight=0`
的那只的 `lightself`），所以闪光不占额外行。

### 2.6 六个宝箱与 12 行奖励的映射（切片 2 定案）

`xml/pokedex_reward` 有 12 行：1001–1006 与 2001–2006，两组内容**完全一样**
（1001 ≡ 2001，1002 ≡ 2002 …），每行是若干 `<reward>`：

| rewardid | 内容 | 本服务端语义 |
|---|---|---|
| 1001 / 2001 | 20008×8000 + 20007×8000万 + 6 个碎片 + 3 个 6061–6063 | 全 5 个 tab 的形态都收齐（104 只精灵） |
| 1002–1006 / 2002–2006 | 20008×N + 20007×N千万 + 1–2 个碎片 | 第 1–5 个 tab 各一只（22/23/19/20/20 只） |

依据（都是 `reverse/code/readable` 里的实证）：

1. `PM_PokedexManager::initReward @0x1c8ed80` 把每个 `<pokereward>` 读成
   `{rewardid → CCArray<RewardTempleteValue>}`，键就是 `rewardid`；
2. `getChapterRewardByID @0x1c8eb2c` 用这个键查表，而唯一的调用点是
   `PM_LayerPokedex::onBox2`（公共宝箱，键来自全局列表第一条）与
   `onResetWnd`（键来自**当前 tab** 的 collect 列表里第一条匹配记录）；
3. 1001 的奖励恰好等于 1002–1006 五个箱子的并集（`20008` 8000 = 1000+2000+3000+4000+5000，
   碎片 15813–15818 全覆盖），所以它是「五个 tab 都收齐」的合成箱；
4. 两组完全重复 = 普通 / 闪光两套：`PM_LayerPokedex` 有 `0x25c` 模式位（战役的
   `onLightGerClick` 传 1），而 `p_collect_unit.type` 在 `onBox1`/`onBox2`/`checkOne`
   三处都按 `type == 1`（普通）/ `type == 2`（闪光）二选一。

**哪个 tab 用 1002–1006 的哪一行**按 area 顺序：tab 1 → 1002 … tab 5 → 1006
（2001 组同理）。表里没有列能证明这个顺序，是「5 行对 5 个 tab、按 id 递增」的最小假设，
和 1001 = 并集那条证据一致；如果以后从客户端拿到别的顺序，只改 `PokedexBoxOf`。

---

## 3. 服务端模型（`Catalog` + `World`）

**已收集形态**：本服务端没有转生/品阶，`ger` 表只有 `type_id`/`star`，所以一只精灵
只算 **基础形态**（`shapecount = 1`，位图 bit0）。`PokedexFormMask` 因此返回 1 或 0；
以后做转生时把 `rank` 映射进来即可，帧不用改。

**宝箱进度** `PokedexCollected`（`src/world.cpp`）：某个 scope 里**已收集的不同精灵数**。

| scope | 统计 | 上限（`need`） |
|---|---|---|
| 一个 tab（area 1–5） | 该 area 的精灵里角色拥有的只数 | 该 area 的精灵数（20/22/23/19/20） |
| 跨 tab（area 0） | 五页合计 | 104 |
| 闪光（`light=true`） | `gerlight` type id 的拥有数 | 同上（本服务端恒 0：没有发过闪光精灵） |

`state`：`0 未达成` / `1 可领取`（`finish >= need` 且没领过）/ `2 已领取`（`pokedex_claim`
里有行）。`type` 是 1 普通 / 2 闪光，`tag` 是 tab（跨 tab 的两个箱子发 0）。

> **两处已知的客户端侧不配套**（不是服务端能填的）：`onResetWnd` 用
> `manager+0x70`（= `xml/description/pokedex` 的**行数** 346，构造函数里写死）
> 当公共宝箱进度条的分母，而 per-tab 那条进度条的分母是 `manager+0x48+4*tab` /
> `+0x5c+4*tab`，**客户端没有任何代码写这十个槽**（构造时清零，只有读）。
> 所以进度条画出来的比例会比 `finish/need` 小（公共）或除零（tab 内）。
> `onResetWnd`/`checkOne` 只在面板创建时跑一次，领取状态（有没有「领取」按钮）
> 才是判据，进度条数值不是。

**领取** `OnGatherManualCollectDraw`（0x2D5B → 0x2D5C）：

```
请求  u32 boxId                       // = p_collect_unit.taskID = xml/pokedex_reward id
应答  u8 status                       // 1 成功；2 未达成；3 已领取；4 未知箱
      仅 status==1 继续：
      u16 n, n × p_rewardValue        // 与 sc_task_operate 同一套打包
```

1. `boxId` 落在 1001–1006 / 2001–2006 之外 → `4`；表里没有该行 → `4`；
2. `pokedex_claim` 已有行 → `3`；
3. 进度不够 → `2`；
4. 否则 `GrantRewards(xml/pokedex_reward 行)` + `PushItems`（0x2975/0x2976）+ 落库 +
   应答 `1` + 奖励行，然后 `PushPokedexUpdate`（0x2D57）推这个箱子的新状态，
   货币变了再补 `PushCurrency`。

**推送** `PushPokedexUpdate`（0x2D57 `sc_gather_manual_update @0x1c8e250`）：
`u16 n, n×p_ger_manual_unit, u16 m, m×p_collect_unit`，两段都是**增量**——客户端按
`gerTypeID` / `taskID` 在 per-tab 列表里找同一条并就地改 `state`/`finish`，找不到才
append。领取只改 `state`，所以第一段发 0 条。**公共宝箱（1001/2001）推不到**：
这个解析函数只遍历 `manager+0x18+8*(tag-1)` 五个槽，从不碰 `manager+0x78`，
`area == 0` 的箱子因此被 `PushPokedexUpdate` 跳过（面板自己那次 `onServerMsgRecv`
会把状态置 2）。推送和 0x4E8C 一样**门控**：本 socket 没发过 0x2D59 就没有可合并的目标。

**四个宝箱标记**：仍全发 0。`sc_gather_manual_info` 只把它们存成 bool
（`manager+0x40..0x43`），反编译到的客户端代码没有一处读回来。

---

## 4. 缺口与未定项

1. ~~`p_collect_unit.state` 枚举~~ **已定**：0 未达成 / 1 可领取 / 2 已领取
   （`onServerMsgRecv` 成功时置 2、`onBox2` 只在 1 时给「领取」按钮、`checkOne`
   按 0/1/2 选三张图）。**应答码** 1/2/3/4 的语义仍是本服务端的模型
   （客户端只对 `== 1` 有行为，2/3/4 都只是弹一句 message）。
2. **四个 `u8` 标记**：语义仍未定（无读者），保持全 0。
3. ~~`pokedex_reward` 映射~~ **已定**（§2.6，含证据与那一条最小假设）。
4. ~~领取与推送~~ **已实现**（§3）。
5. **per-tab collect 列表**：现在放该 tab 的两个箱子；`ger_handbook_task` 没有 area 列，
   而且它根本不属于图鉴（§2.5）。
6. ~~**入口**~~ **已通（A8，2026-12-18）**：`PM_LayerPokedex::create(int)` 只有两个
   调用点，都在 `PM_LayerCampaign`（`onGerClick` / `onLightGerClick`，参数 1 = 闪光模式）。
   此前 `PM_LayerCampaign::initSelectGer` 把 HUD 节点 `m_pNodeChat1` (+0x1d0) 藏起来做新手
   引导，只有 `PM_LayerCampaign::onResetWnd` 会恢复，序章场景没人 dirty 层 → 图鉴按钮不在
   屏上。`tools/patch_client_loading.py` 在 `0x13DC728`（`eventType4` 返回后）调
   `onResetWnd`，HUD 上真实出现图鉴按钮（`(95,1182)` 闪光模式 / `(238,1182)` 普通模式）；
   另在 `PM_LayerPokedex::create` 入口 prime `PM_PokedexManager`（`0x1767FF0`）并给
   `onResetWnd` 的 tab 槽加 null 守卫（`0x1766D04`），使非 loading 序打开不崩。
   主城 `PM_NodeGerHandBookEntry` 仍是 function type 848 = `PM_GerHandBookInterface`
   （宝典），`(241,1938)` 开的是它。
7. **宝典（gerBook）是另一套**：`cs_gerBook_info` 0x5AA1 / `cs_gerBook_timeLimitInfo`
   0x5AB6 等 10 条，和本文件的 `cs_gather_manual_*` 不是同一条链；那 83 条
   `ger_handbook_task` 属于它（批 3）。

---

## 5. 验收

**协议级**（`tools/vertical_slice.py` 22k / 22l / 22m；整套 **172** 条）：

- 22k：`0x2D59` 回 **2** 条 `p_collect_unit`——1001（`finish=1`，垂直切片里角色只有
  初始 5020，在 area 2）与 2001（`finish=0`），`state=0`、`type=1/2`、`tag=0`，尾部 4 个标记全 0，
  帧完整消费；两条 id 都在 `xml/pokedex_reward` 里；
- 22l：五个 tab 各回自己的 `tag` 回显、形态数与 `xml/description/pokedex` 的 area
  分组一致（20/22/23/19/20），只有 tab 2 里 `5020` 的 `gerManual=1`；每个 tab 的
  collect 列表恰好是 `{1001+tag, …, state}` 与 `{2001+tag, …, state}`，tab 2 的那只为
  `state=1`（22/22 只收齐），其余 `0`；帧完整消费；
- 22m：`0x2D5B` 对未完成的箱子回 `2`、对 9999（表里没有）回 `4`，都是**只 1 个字节**，
  且不掉钻石、不动背包。

**持久化**（`tools/persistence_check.py` phase 35，共 +3 条；整套 **144** 条）：

1. 播完 tab 2 的 22 只精灵后，`0x2D55(tag=2)` 的那只箱子变成 `{1003, 22, s1}`；
2. `0x2D5B(1003)` 回 `1` + 三条奖励行（与 `xml/pokedex_reward` 逐条相等）、背包多出
   15814、紧接着同一只箱子再领回 `3`、`0x2D57` 推送 `{1003, 22, s2, t1, g2}`；
3. 重启后 `pokedex_claim` 有行、tab 2 的箱子仍是 `s2`，公共箱子 1001 仍是 `s0`
   （它要五页全收齐）。

**真机**（2026-11-12 17:2x，12381 = HEAD 二进制 / schema v27，客户端冷启动后停在主城）。

`data/pkq.db` 为此播了 tab 2 的 21 只精灵（角色原来只有 5020），备份在
`/tmp/pkq.db.bak_before_pokedex`。

① 两条 info 被客户端解析（`tools/frida_pokedex_state.py`）：

```
manager=0x793ed104f0
global n=2 [0]{id=1001 finish=22 state=0 type=1 tag=0} [1]{id=2001 finish=0 state=0 type=2 tag=0}
flags=0000
tag1 tag=1 manual=20 collect=2 mask5020=-1
tag2 tag=2 manual=22 collect=2 mask5020=1
…
```

`n=2`（切片 1 是 83）、每条 collect=2、`finish=22` 都是客户端自己的解析结果。

② 领取 `tools/frida_pokedex_claim.py 1003`（在 GL 线程里调
`PM_PokedexManager::cs_gather_manual_collect_draw`，与「领取」按钮同一条代码路径）。
一次运行里前后各 dump 一遍：

```
before global n=2 [0]{id=1001 finish=22 state=0 type=1 tag=0} [1]{id=2001 finish=0 state=0 type=2 tag=0}
before tag2 tag=2 manual=22 collect=2 {1003,22,s1,t1,g2} {2003,0,s0,t2,g2}
fired cs_gather_manual_collect_draw(1003)
after  global n=2 [0]{id=1001 finish=22 state=0 type=1 tag=0} [1]{id=2001 finish=0 state=0 type=2 tag=0}
after  tag2 tag=2 manual=22 collect=2 {1003,22,s2,t1,g2} {2003,0,s0,t2,g2}
done
```

服务端同一时刻：

```
[world] pokedex claim role=1 box=1003 area=2 light=0 ok rewards=3 coin=20000000
        diamond=2000 badges=0 items=1
[net] session 1 cmd=0x2d5b in=4B -> out=18B      # u8 1 + u16 3 + 3×p_rewardValue
[net] session 1 push cmd=0x2d57 out=15B          # u16 0 + u16 1 + 11 字节的 unit
```

库：`pokedex_claim = (1, 1003, …)`，`user_version = 27`。`s1 → s2` 只能来自
**0x2D57 推送**：GatherData 槽位是「只填一次」，`0x2D5C` 的应答只由
`PM_PokedexManager::sc_gather_manual_collect_draw` 读状态字节（不碰列表），
把 unit 置 2 的是 `PM_LayerPokedex::onServerMsgRecv`（这个 layer 不存在）。
`sc_gather_manual_update` 按 taskID 就地合并成功，而且其余四个 tab 与两个公共箱子
一个字节都没变（增量语义）。

---

### 5.7 真机（A8：原入口自然打开 + 领取 + 推送 + 重启，2026-12-18 实测）

`bash tools/m5_launch.sh` 冷启动（`M5 PASS (error get=0)`）→ 点 `(540,1900)` 进主城，
HUD 上真实出现图鉴按钮（`artifacts/a8_main_hud_natural_20261218.png`）→ 点 `(95,1182)`
打开原 `PM_LayerPokedex`：服务端 `0x2d59 in=0B -> out=30B`、
`[world] gather manual role=1 boxes=1001(2/104,0) 2001(0/104,0) flags=4`、
`0x2d54 in=1B -> out=147B`（tag5 20/20）；切 tab `(45,400)` / `(45,570)` 各发一条
`0x2d54`（tag1 / tag2）。给 role 1 播 20 个 area5 `gerlight` 后重启，日志
`light=2006(20/20,1)`；点领取按钮 `(890,1838)` →
`[world] pokedex claim role=1 box=2006 area=5 light=1 ok rewards=5 coin=50000000
diamond=5000 badges=0 items=3`、`0x2d5b in=4B -> out=28B`、推送 `0x2d57 out=15B`
（及 `0x2975/0x277d/0x277f/0x27c3`）；DB `pokedex_claim (1, 2006, ...)`、role1
`gold=53124789 diamond=13982`，重启后仍是已领取。截图
`artifacts/a8_pokedex_open_natural_20261218.png` 等六张。

---

## 6. 复现

```bash
cd ~/pi-cwd/20261023/pkq/server
export PATH="$HOME/android-sdk/platform-tools:$HOME/android-sdk/emulator:$PATH"

# 1. 基线（vs 274 ×2 / pc 185）
cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build

# 2. 协议级
rm -f /tmp/vs.db && ./build/pkq-server --port 12384 --http-ports 12480 \
  --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
python3 tools/vertical_slice.py 12384 m17a
python3 tools/vertical_slice.py 12384 m17b
pkill -f "port 12384"
rm -f /tmp/pkq-check.db && python3 tools/persistence_check.py --db /tmp/pkq-check.db

# 3. 真机（改过服务端先 pkill 12381 再 m5_launch）
bash tools/m5_launch.sh
~/pkq-venv/bin/python -u tools/frida_pokedex_state.py     # 读两条 info 的解析结果
~/pkq-venv/bin/python -u tools/frida_pokedex_claim.py 1003 # 领一个箱子并读回
```

客户端停在主城即可，不需要打开任何面板（面板入口见 §4.6）；两个探针直接调用面板
按钮会调的函数，让客户端自己走一遍发包、收包、解析与推送合并。
