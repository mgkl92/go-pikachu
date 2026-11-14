# HANDOFF —— 唯一入口（2026-11-13，批 4 模块 4（公会/飞机）之后）

> 这个目录里有 6 份 `HANDOFF*`。**只有本文是入口**，其余各有明确分工（见 §2），
> 任何一份都不许再写「新会话从这里开始」。
> 维护规则见 §6：状态变了改 `HANDOFF_NEXT.md`，证据追加到 `NEXT_STEP.md`，
> 本文只在「分工 / 基线 / 当前任务」变化时才改。

---

## 1. 一句话现状

`pkq-server`：《去吧皮卡丘 / 热血精灵王》(v9.7.1) 的 C++20 单机服务端（协议 framing、
SQLite 持久化、真机联调）。**M6 → M24 已落地，schema v34**；真实现 **116 条命令**
（`World::HandleCommand` 的 `case`，含 version/heartbeat），另有 1295 条逆向生成的零值桩
（`generated_handlers.cpp`；`protocol.yaml` 1354 条条目 / 1253 个不同 cmd /
216 个子系统）。真机冷启动能进主城，下面这些都**真机验过**：

| 模块 | 真机验到的程度 | 规格 |
|---|---|---|
| 建号 / 选精灵 / 登录 / 62 字段快照 / 顶栏四推 | 顶栏 `金币/钻石/徽章/体力` 全部正确刷新 | `PROTOCOL_REAL.md` |
| 世界BOSS | 面板、挑战、连打、战报 `0x307D`、领奖 `0x30A4`、赛季倒计时/翻篇、当前排名、**勇气鼓舞 `0x3075`（三档 +1/+5/+30%，伤害真的放大）** | `HANDOFF_M6.md`、`M14_NANM_BUFF.md` |
| 邮件 | 列表 / 领取 / 批量 / 删除 + **线上产出渠道**（竞技场每日结算、赛季结算，含离线投递） | `M10_MAIL.md` |
| 经济 | 买体力、金币/钻石店、**竞技场商店（ShopId 20000 花奖章）**、限购计数 | `M9_ECONOMY.md` |
| 道馆 | `剩余扫荡次数`、挑战 → 胜利 → 卡片变扫荡 → 解锁下一章、扫荡、`+` 买次数 | `M11_DOJANG.md` |
| 竞技场 | 5 行对手（**真 role 行优先 + NPC 补位**）、决斗（排名前移 / 每日 15 场 / 徽章+奖章 / **真人向上赢两边换位**）、商店、每日结算邮件 | `M13_ARENA.md`（§4.2 真人对手）|
| 引导状态 / 道具增量同步 | 跳过引导不再重放；买完不重登背包就刷新 | `M12_GUIDE.md`、`PROTOCOL_REAL.md` 追加五 |
| **新签到** | 面板（2026-11 日历）、当天签到发奖、补签（按 `price` 扣钻）、重开变「已签」+ 累计天数、重复签/补签回「已经签到过」/「已经补签过」；**7 天箱（连签 7 天一次）、月奖（每月一次，当月已签 ≥ 2 天，发三件碎片）、喂养（一天上报一次）** 也真机验过；只剩老虎机/筹码与月奖的 supergeneral 精灵 | `M15_DSIGN.md` |
| **任务** | 六类下发（`0x4E87`）+ 领取状态机（`0x4E89`：2 进行中 / 3 可领取 / 4 已领取）、活跃度宝箱 70001–70020、日常计数器（`role_daily`：买体力 `131` / 消耗钻石 `145` / 竞技场 `2011` / 世界首领时段 `3004`/`3003`）、**`0x4E8C` 变化推送**（五个计数器出口各推一帧，开着的面板和宝箱当场刷新，不用冷启动）；顺手修了日常行隔天重领不重写 `task.day` 导致的「每天无限领」 | `M16_TASK.md` |
| **图鉴**（只读） | 两条 info：83 条收集任务的进度 + 4 个宝箱标记、五个 tab 的形态位图；真机验到客户端解析层（面板入口缺失，见 `M17_POKEDEX.md` §4） | `M17_POKEDEX.md` |
| **宝典** | 八 tab 已收集行 / 83 条收集任务 / 领取奖励 / 跨服排行 + 限时季与限时榜；主城底栏 `(241,1938)` 是真入口 | `M20_GERBOOK.md` |
| **成长 / 转生** | 升级 `0x28B6`、升星与进化 `0x28B8`、资质 `0x2900`、转生 `0x27B5` + 道馆 11–16 门槛 | `M18_GROWTH.md`、`M19_TRANSMIGRATION.md` |
| **自建模块（批 4）** | 家园主城（建筑升级）/ 家园种植（种、收、拔、加能量、日志）/ 龙穴（查询 + 报名、打岛、开箱、买次数、取消）：服务端 + 协议 + 持久化全绿；家园六条回包在活着的家园场景里 `--expect` PASS | `M21_HOMELAND.md`、`M22_HOMELAND_FARM.md`、`M23_DRAGON.md` |
| **公会 / 飞机** | 公会七条 `cs_family_*`（探测/报价/创建/列表/加入/退出/成员页，schema v33）+ 飞机报名/打矿/买次数/取消（schema v34）；**飞机战场真机全线跑通**：`PM_LayerKarosMain` 渲染（`artifacts/karos_war_20261113.png`）→ 飞机精灵真的飞过去（`karos_plane_fly_20261114.png`）→ 落地占矿、HUD `资源：650/3000` 按秒涨、60 s 后回落（`karos_hud_gas_20261114.png`）；服务端按墙钟推 0x39ec 整盘 + 到点自动落地，不依赖客户端吭声。公会创建页只到「能开、能输入」 | `M24_GUILD_PLANE.md` |

**已完成但只能协议级验收**：副本 / 星级宝箱 / 章节宝箱 / 扫荡（`M8_DUNGEONS.md`）——
本客户端（fix28）里「冒险」按钮是空的死节点，证据见 `HANDOFF_NEXT.md` §5.2.3。

**M17 图鉴收藏切片 1 已落地（只读）**：`cs_gather_manual_info` 0x2D59 →
0x2D5A（83 条收集任务 + 四个宝箱标记）、`cs_gather_manual_info_for_tag` 0x2D54 →
0x2D55（一个 tab 的形态位图）。表是 `xml/description/pokedex`（346 形/104 只），
不是 `ger_handbook`；真机只能验到「客户端按真实帧解析」（`tools/frida_pokedex_state.py`），
因为 `PM_LayerPokedex` 没有主城入口——主城 `(241,1938)` 开的是**宝典**。
见 `M17_POKEDEX.md`。

**用户定的方向**：先把真客户端的所有流程跑通，之后再改 UI / 加新功能模块。
所以判据优先「面板能开、流程能走、不崩」，而不是数值完美。

**当前任务**：按 `PLAN_B.md`（B 档，55–80 会话口径）推进。顺序是：
① **批 -1 自建 UI 最小面板**（`HANDOFF_NEXT.md` §5.0.A：能滚动/能点/能显示回包，
2–3 会话，批 4 的前置）→ ② **批 0 成长**（`0x2902` 已实现并真机验，见
`M18_GROWTH.md`；接着用 `reverse/code` 的反编译代码读升级/进化/资质的确认命令）→
③ 批 1 转生 → ④ 批 2 图鉴切片 2 → ⑤ 批 3 宝典 → ⑥ 批 4 自建模块批 → ⑦ 批 5 联机 →
⑧ 批 6 收尾。公会/跨服/充值/网页活动不在 B 档内。

---

## 2. 读什么（按需要选，不要顺着读）

| 文件 | 体量 | 什么时候看 | 谁更新 |
|---|---|---|---|
| `HANDOFF.md`（本文） | 小 | 第一次接手、很久没来 | 分工/基线/当前任务变了才改 |
| `PLAN_B.md` | 小 | **路线图**：B 档批次 0–6、验收定义、跟踪表；每会话更新 | 进度变了就改 §5 |
| `HANDOFF_NEXT.md` | ~110 KB | **每次开工必看**：§1 现状、§5 下一步、§8 环境 | 每轮结束前 |
| `HANDOFF_PROMPT.md` | 小 | 贴给新会话当**开机词** | 与本文同步 |
| `NEXT_STEP.md` | 大 | 查「为什么这么判断」（证据流水账，**正序，新条目追加末尾**） | 有结论就追加 |
| `M7_PERSISTENCE.md` / `M8_DUNGEONS.md` / `M9_ECONOMY.md` / `M10_MAIL.md` / `M11_DOJANG.md` / `M12_GUIDE.md` / `M13_ARENA.md` / `M14_NANM_BUFF.md` / `M15_DSIGN.md` / `M16_TASK.md` / `M17_POKEDEX.md` / `M18_GROWTH.md` | 中 | 改对应模块时看规格与验收表（`M16_TASK.md`、`M17_POKEDEX.md` 最新；M17 记了图鉴帧/表/入口与四个缺口） | 改模块时同步 |
| `PROTOCOL_REAL.md` | 中 | 反编译出来的真实布局（`cs_role_info` 62 字段、`0x2975` 增量帧…） | 有新结论时 |
| `HANDOFF_M5.md` / `HANDOFF_M6.md` / `HANDOFF_ARCHIVE_2026-10.md` | 中 | 查旧地址表（`fix12`）、§6 四十条「不要重复的判断」、崩溃根因 | **已归档，不改** |
| `CLIENT_HARNESS.md` | 中 | 客户端联调环境细节（SO 补丁、frida、adb reverse） | 环境变了再改 |
| `protocol.yaml` | 261 KB | 只 `grep`，**禁止整读** | 不用改 |

大文件一律 `grep`，先看目录：`grep -n "^## " <file>`。

---

## 3. 基线（动手前、提交前都必须全绿）

```bash
cd server
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build

rm -f /tmp/vs.db
./build/pkq-server --port 12384 --http-ports 12480 --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
python3 tools/vertical_slice.py 12384 vs1     # 240 条断言
python3 tools/vertical_slice.py 12384 vs2     # 同一个 db 换账号再跑一遍
pkill -f "port 12384"
python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 四十三阶段 174 条断言（自起自停）
```

`vertical_slice` 必须**同一个 db 用两个账号各跑一遍全绿**（状态是持久化的），
账号名不能重复用；两个脚本都拒绝 `12381`（手机在用的库）。

---

## 4. 硬环境

```bash
export PATH="$HOME/android-sdk/platform-tools:$HOME/android-sdk/emulator:$PATH"
~/pkq-venv/bin/python          # frida 16.x（17.x 拆了 Java bridge，不能用）
```

- 模拟器：`emulator -avd pkq -writable-system -no-snapshot -no-boot-anim -gpu swiftshader_indirect &`
  （**必须软件渲染**，否则画面全黑；它会自己死，30s 能起回来）
- 一键启动真机：`bash tools/m5_launch.sh`（`build/libgame_fix28.so` = `fix12` +
  `--m6 --m6b --m10` → 推设备 → frida 挂加载层；判据 `M5 PASS (error get=0)` +
  `TK_SceneMain::init loading time`，约 3 分钟）
- 服务端常用形态：`./build/pkq-server --port 12381 --http-ports 80,11010,12380
  --advertise-ip 127.0.0.1 --db data/pkq.db`（配合 `adb reverse` 三条；
  **`m5_launch.sh` 会自己起它**，日志在 `/tmp/pkq_srv.log`）
- **改过服务端就必须 `pkill -f "pkq-server --port 12381"` 重起 + 冷启动**，否则
  手机连的还是旧二进制 / 旧会话（客户端只会重连发心跳，不会再发登录），
  会误判成「没修好」「点了没反应」。

---

## 5. 最贵的坑（完整的在 `HANDOFF_NEXT.md` §4 / §8）

1. **结算类回包的兵表不能空**：`TK_SceneGame::loadArmy` 会解引用第一个 fighter，
   一律用 `WriteStructDatas`；`p_fighter` 的 `harm`(+0x48) 是特效 id，不是伤害。
2. **`0x2984` / `sc_item_bag` 会先删光所有 `ItemData`**，开着的面板会拿野指针；
   发奖只用 `0x2975`（增量）；但**同一个 uid 已经有堆时必须走 `0x2976`**（只改数量）——
   拿 `0x2975` 重发会在客户端背包数组里重复 append 同一个 `ItemData*`，
   `getItemEntityCount` 是数组累加，活跃度直接翻倍（真机实测 290/600 vs 145/200）。
3. **`protocol.yaml` 的 `int` 不可信**，发协议前先反编译那个解析函数（道馆 fight 就
   错成 `int`，世界BOSS 的 `0x3076` 更是「1 才是成功」）。
4. **判定「客户端坏了」之前，先看自己最近推了什么包**：面板曾被我们自己的
   `0x3082` 推死过一次（`HANDOFF_NEXT.md` §5.2.1）；`sc_nanm_open` 的 `+0x4a`/`+0x4c`
   缺一个，卡片就会「+5% 但仍写未鼓舞」。
5. **坐标**：设计分辨率被非等比拉伸，`frida_ui_text.py` 已修到逐像素可用，找按钮
   先跑它；「光珠助手」浮标会盖住按钮（多买 `购买` 在 `(450,1400)`、鼓舞中间那张卡
   点 `(430,1250)`）。
6. **别整读 `protocol.yaml` / `generated_handlers.cpp`**（几十万行），一律 grep。

---

- `sc_carlos_sign` 0x39d2 有**两个接收者**（`PM_KarosManager` 读 `u8 + u32`，
  `PM_LayerKarosSign` 只读 `u8`），少写那个 `u32` 就少 4 字节；`sc_carlos_attack`
  0x39e9 只有 `(status-1) < 2` 才读战斗块，其余分支正文只有 1 字节。
- `PM_FamilyInfo::update` 是**整行**（18 个字段，没有前导 noUnion），noUnion 只在
  `sc_family_get_info` 的帧头、而且是**反的**（1 = 没有公会）；`PM_FamilyMember`
  16 字段、`PM_FamilySummary` 16 字段，顺序别凭印象排（`M24` §8.1 有表）。

---

## 6. 维护规则（别让文档再变成摆设）

| 变化 | 改哪里 |
|---|---|
| 状态、新的下一步、环境变了 | `HANDOFF_NEXT.md`（§1 / §5 / §8），顺手同步 `HANDOFF_PROMPT.md` |
| 新结论、新的「为什么这么判断」 | `NEXT_STEP.md` **末尾追加**一节，带日期和提交号 |
| 分工 / 基线命令 / 当前任务换人 | 本文 §1 / §3 |
| 里程碑收口（新的 M 系列） | 新建 `Mxx_*.md` 规格，本文 §2 表格加一行 |
| 老文件过期 | 就地加「已归档/已冻结」横幅并指回本文，**不要删**（里面有字节级证据） |

提交信息用英文（Conventional Commits），标题祈使句 ≤72 字符；正文用 `-` 列表逐条写
改了什么、为什么。
