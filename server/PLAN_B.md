# PLAN_B —— 「所有入口能进」路线图（2026-11-12 起）

> 目标口径：**B 档**——客户端每个能点的入口，都能打开、走一条核心闭环、重启后还在，
> 并有断言/真机记录（L2 验收，定义见 §2）。不再以「1354 条协议全实现」为目标。
>
> 预计 **55–80 个会话**（乐观 45），按 1 会话 = 1 天、1 天 1 个可交付计。
> 跟踪表在 §5：每个会话结束要更新「已用/剩余」和退出判据。
> 入口 `HANDOFF.md`；现状 `HANDOFF_NEXT.md` §1/§5/§8；证据 `NEXT_STEP.md`。

---

## 1. 三条原则

1. **先确认可达，再写协议**。每个入口先花 10–30 分钟用 `tools/frida_ui_text.py --nodes`
   确认按钮真的画出来、点了真的发包；不可达的降级为「协议级」或直接不做。
   （已有教训：副本 UI 死按钮、图鉴无主城入口、觉醒/晶体 tab 不显示。）
2. **重系统自建 UI + 自有协议**，不复用原面板。复用原面板就要逆整族命令
   （公会 35 条、家族跨服 28 条），自建只要 3–5 条自己定的命令 + 1 个用原 ccbi 布局的
   Layer（ccbi 是纯节点图，成员名/选择器名都在字符串里）。
3. **原 UI 只留给已通的核心和低风险面板**（登录/战斗/背包/商店/邮件/任务/签到/
   竞技场/道馆/图鉴两条 info）。新东西一律走自建，避免被原 Manager 的字段布局绑死。

**明确不做**：公会（`TK_UnionManager` 35 条，**2026-11-13 例外**：批 4 模块 4 做了
最小闭环 7 条 `cs_family_*` + 飞机 3 条，理由是原面板 `TK_LayerUnionMain` 已经在发包、
不接就一直是「等级:0 公会」；规格 `M24_GUILD_PLANE.md`，剩下的捐献/申请审批/公会战仍不做）、
跨服/卡拉狄加/征服之岛、充值 SDK、
网页运营活动（`TK_MoneyEevntManager` 的远端部分）、主城同屏其他玩家（协议里没有
walk/move 同步）。

### 两个已在跑的新杠杆（2026-11-12 起）

1. **客户端代码还原流水线**（`reverse/CODE_MAP.md`）：`libgame.so` 的 88,395 个函数可批量
   反编译成可读 C，`TK_GerManager` 全类已产出。**反编译代替猜帧**：协议布局直接读
   `Read*/Write*` 序列，真机只做回归。批 0 的 0x2902 就是这么确认的（见 `M18_GROWTH.md`）。
2. **自建 UI 覆层**（`HANDOFF_NEXT.md` §5.0.A、`CLIENT_HARNESS.md` §8）：在活着的客户端里
   用 `CCLabelTTF`/`CCMenuItemImage` 造自己的面板，中文用 `hyxzyj.ttf`，可直接调
   `SocketClient::Send`。这意味着「入口不存在」不再是死路——批 4 的自建模块全走这条。
   前置：先做出一块能滚动、能点、能显示回包的最小面板（§5.0.A 的判据，2–3 会话）。

这两条把 §3 的批次 4 从「逆原协议」变成「读反编译 + 自建面板」，是本计划能在
50–70 会话内收口的前提。

---

## 2. L2 验收定义（每个入口都要满足）

1. **能进**：对应按钮/入口点下去，面板真的打开（不 abort、不空白、不崩）；
2. **一条闭环**：查看 → 操作 → 结果 → 重启后还在（服务端落库）；
3. **不破坏别人**：不崩、不卡登录、不把别的面板推死（参考 0x3082 事故）；
4. **有证据**：`vertical_slice`/`persistence_check` 至少各一条断言 + 一次真机记录
   （截图或 frida 读数），写进 `NEXT_STEP.md` 和对应规格。

只做到「协议级断言」的，在表里标 `P`，不算 B 档完成。

---

## 3. 批次与工作量

| 批次 | 范围 | 会话 | 状态 |
|---|---|---|---|
| **-1** | 自建 UI 最小面板（§5.0.A 判据：能滚动/能点/能显示 3 条回包） | 2–3 | **已完成**（1 会话）：`tools/frida_dev_panel.py`，见 `CLIENT_HARNESS.md` §9 |
| **0** | 成长前置：`0x2902` 资质预览 + 升级/进化/资质确认命令 | 4–5 | **已完成（5 会话）**：`0x2902`、升级 `0x28B6`、升星/进化 `0x28B8`、资质 `0x2900` 全部落地并真机验；资质模型用客户端自己的 `ger_intelligence_level/_item` 表；顺手修掉精灵记录 151→78 字节的错位（`M18_GROWTH.md` §4.1–4.3） |
| **1** | 转生（侦察 + 实现，解锁道馆 11–16 章） | 4–5 | **已完成（1 会话）+ A16 真机原按钮补验**：`0x27B7`/`0x27B5` 落地 + 道馆 11–16 转生门槛 + 修快照第 55 字段（转生等级≠竞技场排名）；2026-12-18 从训练师页 `转生` 按钮点通 0x27b7→0x27b8/0x27b5→0x27b6，道馆 11「烟墨道馆」显示挑战且重启保持；规格 `M19_TRANSMIGRATION.md` |
| **2** | 图鉴切片 2（领取 0x2D5B + state 枚举 + `pokedex_reward` 映射 + 推送） | 2–3 | **已完成（1 会话）**：0x2D5B/0x2D5C + 0x2D57 推送 + `xml/pokedex_reward` 六箱映射 + state 0/1/2 + schema v27；**顺手纠正**：0x2D5A 里的 `p_collect_unit` 是宝箱行不是 `ger_handbook_task`（那 83 行属于宝典）；规格 `M17_POKEDEX.md` |
| **3** | 宝典 `cs_gerBook_*`（10 条，原 UI） | 3 | **切片 1+2+3+4 已完成（4 会话）**：0x5AA1/0x5AA3（八 tab 的已收集行）、0x5AA7/0x5AA9（83 条收集任务）、0x5AAA/0x5AAB（领取）+ schema v28；**切片 2**：0x5AA4/0x5AA6 跨服排行（排行值 = `(ger_id, rank 0)` 图册行数，名单 = `roles_`，页大小 10）；**切片 3**：0x5AB6/0x5AB7 限时季（本地周窗口，`isOpenLimitRank` 因此为真 → 排行窗口从 2 个页签变 4 个）、0x5AB8/0x5ABB 限时榜（每行 `owned/797` + 精灵数组）、0x5AAF/0x5AB1 与 0x5ABC/0x5ABD 两张奖励榜；**切片 4**：0x5AB2/0x5AB4 闪光能力（系别 = `general.enchantType`，等级 = `xml/ger_handbook_flash` 的「等级数量下限」，每级 1%）；应答号「请求+1」是少数（`ResponseCommandFor` 里 0x5AA4→0x5AA6、0x5AAF→0x5AB1、0x5AB2→0x5AB4、0x5AB8→0x5ABB）；**四个右侧入口全部有内容，四个排行页签全亮**；还剩 0x5AAD/0x5AAE（详情红点）、推送 0x5AAC 与 0x5AB5；规格 `M20_GERBOOK.md`；提交 `c3e2092`（切片 1） |
| **4** | 自建模块批（公会以外：家园/龙穴/钓鱼/消消乐/次元空间/研究所…每 2 个一屏） | 20–25 | **4 个模块均已真机验收通过**（模块 1 家园主城 ✅；模块 2 家园种植 ✅ A10–A14；模块 3 龙穴 ✅ A15 从飞机页原入口打开面板；模块 4 公会+飞机 ✅ 飞机战场/公会大厅真机验）。**前置（注入管线）已完成（1 会话）**：`tools/frida_module_host.py` + `tools/modules/*.json`（数据驱动，宿主不改代码），规格 `CLIENT_HARNESS.md` §10；`mail/task/dex` 三个旧面板模块用 JSON 复现、新增 `home` 空骨架证明「加屏 = 加一个 JSON」；真正模块从家园/龙穴开始；**模块 1 家园主城**（0x5141/0x5143，schema v29）、**模块 2 家园种植**（0x4eed/0x4ef7/0x4ef5/0x4ef3 + 切片 2 的 0x4eff/0x4f02，schema v30，规格 `M22_HOMELAND_FARM.md`）与**模块 3 龙穴**（查询 0x3a0f/0x3a11 + 写操作 0x3a0d/0x3a18/0x3a1c/0x3a1f/0x3a21，
schema v31 `dragon` + v32 `dragon_island`，规格 `M23_DRAGON.md`）已落地 |
| **5** | 联机（真实竞技场 + 世界聊天 + 好友/送体力 + 排行榜） | 8–12 | **四个切片全关**：切片 1（真实竞技场）✅ / 切片 2（世界聊天服务端 + 原面板 L2）✅ / 切片 3（好友送体力，schema v35）✅ / **切片 5（飞机赛季排行榜 `0x3a01`→`0x3a02`，原面板 `PM_LayerKarosRank`）✅**；主城无同屏玩家，只做面板级。**注**：本 APK 没有全局角色排行榜面板（主城 CCB 只有放生榜），所以排行榜这一项做的是原 UI 里可达的飞机赛季榜（`M26_RANK.md`）；全服战力/等级榜属于新功能，未做 |
| **7** | 109 商店补齐（`TK_ShopManager` 剩余 8 条 + `PM_ChargeInterface 0x2EBC`，schema v48） | 1 | **已完成（2026-12-20 协议级 + 持久化断言，原 UI 待 arm64）**：encounter/refresh/seed/pay-type/family-limit/newLimit/payExt；合成商店 6666/50000 与五个商店钱包；`vertical_slice` **343 ×2**、`persistence_check` **225**（`M28_SHOP_FULL.md`） |
| **6** | 收尾：回归、真机录屏、文档、部署脚本 | 5–8 | **已完成（2026-12-19，1 会话）**：C1 冷启动逐屏全流程回归 + 真实战斗 `30058` + 重启持久化；录屏 `artifacts/c1_walkthrough_20261219.mp4`；新增 `tools/deploy.sh`（构建/自测/ctest/重启/就绪检查，可选 `--cold-start`）；`tools/coords.json` 补齐 C1 实测坐标；`m5_launch.sh` 最终冷启动 `M5 PASS (error get=0)`。基线 **vs 308 ×2 / pc 207** |
| | **合计** | **45–64**（含自建 UI 前置与管线） | |

口径说明：早期估算 B 档 55–80 会话，是把「公会/跨服/支付」也算进去；按本计划明确不做后，
落到 43–61，留 15% 缓冲即 **50–70**。

---

## 4. 每批的退出判据

- **批 0**：~~详情页不再崩；升级/进化/资质 三个确认按钮各抓到一次真实请求并实现；
  `vertical_slice` 覆盖 `0x2902` 与三条确认命令。~~
  **已满足**（2026-11-12）：0x2902 带行、0x28B6 / 0x28B8（= 进化）/ 0x2900 各有真机
  读数与成功率断言；`vertical_slice` 168 条、`persistence_check` 138 条全绿。
- **批 1**：~~角色能完成一次转生，转生后 `道馆 11–16` 解锁；`ger_rank_god/second` 表有断言；
  重启后状态还在。~~
  **已满足**（2026-11-12，`M19_TRANSMIGRATION.md`）：一次转生把 `role_rank` 0→1 并落库，
  道馆 11 的 state 由 1（锁）变 2（可挑战），重启后仍在；`persistence_check` 阶段 34 =
  3 条断言、`vertical_slice` 3 条。**`ger_rank_god/second` 那两张表属于精灵转生
  （`cs_ger_second_transmigration` 0x28FC），本轮没做**，见 `M19` §5。
- **批 2**：~~图鉴面板能领一个收集任务并落库；`state` 枚举用真机确认；推送到达后列表刷新。~~
  **已满足**（2026-11-12，`M17_POKEDEX.md` §5）：真机在客户端里发 0x2D5B 领走 tab 2 的
  箱子并落库（`pokedex_claim`），客户端内存里的箱子由 0x2D57 推送从 `s1` 变 `s2`；
  `state` 枚举 = 0 未达成 / 1 可领取 / 2 已领取 由 `onResetWnd`/`onBox2`/`checkServerMsg`
  三条读路径定案。**面板入口仍未解决**（`PM_LayerPokedex` 只有战役层能 create），
  所以这一批的验证方式是「客户端自己的代码路径 + frida 读回」，与 M17 切片 1 一致。
- **批 3**：宝典面板能开、能看排行/任务/限时，至少一条领取闭环。
  **已满足**（2026-11-12，`M20_GERBOOK.md` §5.3–§5.6）：切片 1 = 面板 + 83 条任务 +
  真机领一条并落库；切片 2 = 跨服排行页真机渲染；切片 3 = 限时季把排行窗口的**四个
  页签全点亮**（总榜单 / 总榜周奖励 / 限时收藏 / 限时奖励预览），限时榜带着
  `22/797` 与精灵条、翻页弹「最后一页了」；切片 4 = 闪光能力页（8 个系别徽章 + 拥有数 +
  当前/下一级效果 + 等级，真机三层分支都点到）。剩下 0x5AAD（详情红点，本服无「未查看」
  概念）、推送 0x5AAC/0x5AB5（转生形态未建模 / 等级现算无历史可比）都不影响任何入口能进。
- **批 4**：每个自建模块满足 L2；入口用死入口劫持或浮动按钮；不依赖 functions.xml。
  **前置已就位**：`tools/frida_module_host.py` 提供浮动入口键 `(545,900)` + 数据驱动面板，
  `--press <按钮字>` 按名字点、`--expect <回包名>` 断言、`--remove` 自净（`CLIENT_HARNESS.md` §10）。
  **模块 1（家园主城）已满足 L2**：真机主城 `商店 LV.0 → LV.1`、重启仍在。
  **模块 2（家园种植）服务端 + 协议 + 持久化已满足，渲染未验**：0x4eee 是场景作用域的
  （挂 `registerResponseObject(0x4eee, this+0x80)` 的 vtable 槽，`onServerMsgRecv` 的
  switch 里没有它），本期把原因钉死了——连 `PM_HomeLandInterface::onServerMsgRecv
  @0x13f1978` 在主城都不触发，六条家园回包全部无接收者；详见 `M22_HOMELAND_FARM.md`
  §4.2。切片 2 补了加能量（产量百分比）与家园日志，并修正了信息块 +0x20 的语义
  （`energyTimes`，不是角色等级）。
  **模块 3（龙穴）服务端 + 协议 + 持久化 + 客户端解析 + 渲染均已满足（A15，2026-12-18；切片 5 飞行/暂停/聊天 2026-12-20 已真机验收，`M23` §8）**：
  两条查询真机每次场景加载都会被 `TK_SceneLoading::initDataOnFrame` 发出，
  `tools/frida_dragon_state.py` 读回 `rows island=6`；五条写命令在真机上按过一遍，
  `dragon_island` 与 `dragon` 行跟着动；面板经 `时空要塞(0x2c4) → 巨龙遗迹 →
  进入战场` 发 0x3a23 → pre-push 0x3a12（6 槽）→ 0x3a24 打开 `PM_LayerDragonMain`，
  5 小首领+大 boss 倒计时/龙灵宝箱/伤害排名正常渲染且无 SIGSEGV（`M23` §7）。
  根因修正：`targID` 必须 1..6（`init` 用 `targID-1` 索引 5 个 CCB 槽），20 行
  `dragonmine` 是 `natureType` 模板。**加这一屏没有改宿主逻辑**（只给 `decode` 补了 `u64`）。
  **模块 4（公会 + 飞机）飞机已满足 L2、公会部分满足**：公会是世界级两张表、七个命令
  闭环（`guild` / `guild_member`），真机创建页能开、输入框能输，**提交还没点通**；飞机是
  `karos` 一行的状态机（报名 → 打矿 → 占矿 → 取消），真机 `PM_LayerKarosMain` 上
  「进得去 → 飞机精灵飞过去 → 落地占矿 → `资源：x/3000` 按秒涨 → 60 s 回落」全线走通
  （`M24` §11，切片 3–5）。规格 `M24_GUILD_PLANE.md` §8–§11。
- **批 5**：~~两个账号能互相在竞技场看到/打到~~（**2026-11-15 已落地**：`0x2A31` 把库里
  每一条别的 role 行都当对手下发，`0x2A34` 打它自己的首发精灵并让两边名次互换；
  `M13_ARENA.md` §4.2）；世界聊天互通；好友送体力落库。
- **批 6**：~~`vertical_slice` / `persistence_check` 全绿 + 一次完整录屏（登录→各入口→重启）。~~
  **已满足（2026-12-19，C1）**：`vertical_slice` **308 ×2**（两个 fresh DB）/
  `persistence_check` **207** 全绿；**同日 B4 尾补测后**基线更新为
  `vertical_slice` **310 ×2** / `persistence_check` **209**、schema **v42**；`artifacts/c1_walkthrough_20261219.mp4` 覆盖重启后
  冷启动登录→活动/扭蛋/章节/副本/世界BOSS/道馆/转生条件页/头像/培育室/概率/背包/
  任务/签到/邮件，无 SIGSEGV；真实战斗 `30058` 3★ 过关并验证服务端重启后
  `level=3 exp=27 energy=179` / `used=1` 保持；回归后恢复设备库备份；
  部署脚本 `tools/deploy.sh` 已实测，最终 `m5_launch.sh` 冷启动
  `M5 PASS (error get=0)`。

---

## 5. 跟踪表（每个会话结束更新）

| 日期 | 批次 | 交付 | 提交 | 已用会话 | 剩余估算 |
|---|---|---|---|---|---|
| 2026-11-12 | 0 | `0x2902` 资质预览（详情不再崩）+ 前置确认 | `b813a93` | 1 | 44–63 |
| 2026-11-12 | -1 | 自建 UI 面板：可点/可滚/自拼帧发包/peek 回包上屏，3 条命令 3 条回包断言通过 | `b7cd873` | 2 | 43–62 |
| 2026-11-12 | 0 | 升级 `0x28B6` + 升星 `0x28B8`：成功/拒绝/落库/重启 6 条断言；修 `SaveGers` 不删行（材料会复活） | `2a66285` | 3 | 42–61 |
| 2026-11-12 | 0 | 出帧探针 `tools/frida_send_probe.py`；进化 tab 定位失败但结论确定（材料不足不发包，排除了 4 个类） | `59fdb97` | 4 | 41–60 |
| 2026-11-12 | 1 | **批 1 转生**：`0x27B7`/`0x27B5` + `role.role_rank`（schema v26）+ 道馆 11–16 转生门槛；修快照第 55 字段把「转生等级」当「竞技场排名」（frida 读回 1996）；真机 `role_rank` 0→1、道馆 11 state 1→2 | `18328c7` | 6 | 39–58 |
| 2026-11-12 | 2 | **批 2 图鉴切片 2**：`0x2D5B`→`0x2D5C` 领取 + `0x2D57` 推送 + `xml/pokedex_reward` 六箱映射 + `state` 0/1/2 + schema v27（`pokedex_claim`）；纠正 0x2D5A 的语义（宝箱行，83 条 `ger_handbook_task` 属宝典）；真机 `s1→s2` | `b9a8906` | 7 | 38–57 |
| 2026-11-12 | 0 | **批 0 收尾**：资质模型（`ger_intelligence_level/_item` 表 + schema v25 + `0x2900/0x2901` + `0x2903` 行）；证明「进化」= `0x28B8`（反编译 + 真机类名）；修精灵记录 151→78 字节（多精灵错位）；`0x2976`/`0x28be` 两帧 push | `bb6545f` | 5 | 40–59 |
| 2026-11-12 | 3 | **批 3 切片 2**：0x5AA4/0x5AA6 跨服排行（反编译定死 9 个行字段：`rank/name/zone/score/gerId/form/obtainTime/+0x24/+0x26`，`[%d区]` 与 `%d` 两个格式串把「区服」和「已完成数量」分开了）+ `ResponseCommandFor` 加 0x5AA4→0x5AA6 映射；真机：金牌/区服/数量/展示精灵全对、多行榜（账号 guest）、翻页弹「最后一页了」 | `3bc191d` | 8 | 37–56 |
| 2026-11-12 | 3 | **批 3 切片 3**：0x5AB6/0x5AB7 限时季（本地周窗口 → `isOpenLimitRank` 变真）、0x5AB8/0x5ABB 限时榜（`owned/797` + 精灵数组 + 同一套翻页）、0x5AAF/0x5AB1 与 0x5ABC/0x5ABD 两张奖励榜（降级为纯预览：格子没有 click selector）；真机四个页签全亮；顺手把排行聚合抽成 `GerBookRankOf`/`SortGerBookRank`/`SelfGerBookRankRow` 共用 | `a17a471` | 9 | 36–55 |
| 2026-11-12 | 3 | **批 3 切片 4（宝典收尾）**：0x5AB2/0x5AB4 闪光能力 = 8 系别 × （拥有数 / 按 `xml/ger_handbook_flash` 门槛算的等级 / 每级 1%）；`catalog` 新增 `general.enchantType` 与 52 行 flash 表；真机验 level 0/1/2 三层分支；顺手给 `SerBuffer::WriteBytes` 加注释（它是 u16 长度前缀的 string writer，不是裸拼接，本轮踩过一次） | `cdda83b` | 10 | 35–54 |
| 2026-11-12 | 4 | **批 4 前置（注入管线）**：`tools/frida_module_host.py` 数据驱动模块宿主（`tools/modules/*.json` + 游标式回包解码 + 浮动入口键 + `--press` 按名字点/`--expect` 断言/`--remove` 自净）；`mail/task/dex` 三模块用 JSON 逐字节复现 §9.1，新增 `home` 空骨架（0x5141 零值桩）证明加屏不改宿主 | 见 `git log` | 11 | 34–53 |
| 2026-11-13 | 4 | **批 4 模块 1：家园主城**：`cs_home_info` 0x5141 → 0x5142（stage + 8 座建筑 cur/max + 悬赏胜率）、`cs_home_build` 0x5143 → 0x5144（5000×(级+1) 金币，结果码 1/2/3）+ schema v29（`homeland` / `homeland_build`）；服务端 id 1..8 ↔ 客户端 713/805/716/804/801/109/103/708 是直接 dump rodata 得到的；真机主城 `商店 LV.0 → LV.1`、重启仍在；vs 185 / pc 150 | 见 `git log` | 12 | 32–51 |
| 2026-11-13 | 4 | **批 4 模块 2 切片 2：加能量 + 家园日志**：`cs_homestead_addenergy` 0x4eff → 0x4f00（`u32 ownerRoleID, u8 number` → `u32 roleID`（必须等于地主，否则客户端整帧忽略）+ `u8 number` + `u8 energyTimes` + `u32 addEnergy` + `u32 addEnergyStop`；一次 +10% **收获加成**，冷却 30s，每日 3 次记在 `role_daily`）+ `cs_homestead_get_log` 0x4f02 → 0x4f03（`u16 n` + `n × (roleName, type, mark, target, machine, time)`，内存环 19 行）；收获改成 `harvest*(100+add_energy)/100`；**修正信息块 +0x20**：`getEnergyTimes`/`setEnergyTimes` 动的就是那个字节，切片 1 写的「角色等级」在真机上是「剩余加能量次数」；`addEnergy` 是百分比、`addEnergyStop` 是冷却结束，不是加速；真机确认六条回包在主城全都截不到（`onServerMsgRecv @0x13f1978` 零触发）；vs 213 ×2 / pc 166 | 见 `git log` | 16 | 30–49 |
| 2026-11-13 | 4 | **批 4 模块 3：龙穴写操作**：报名 0x3a0d → 0x3a0e（`u8` 岛号，status 1 = 报名成功）、取消 0x3a21 → 0x3a22、买次数 0x3a1f → 0x3a20（扣 20000 金币、`bought+1`、回补一次挑战）、打岛 0x3a18 → 0x3a19（`u32 targID`；`status` + `u16` + structDatas + `u32 targID` + **岛屿 `updatePart` 25B** + `p_reward` + 结束位；赢才降血池、`attack/damage` 累加、按伤害付金币）、开箱 0x3a1c → 0x3a1d（`u8` 箱号，status + `u16 n` + `n × p_reward`，徽章走 item 20006 才会弹「获得」窗口）+ 攻击后补 0x3a13 推送；schema v32 新增**共享**表 `dragon_island(targ_id, max_hp, now_hp)`（不走 `SaveRole` 事务）；真机五条命令都改了库（`dragon_island 120 = 97082`、`box_opened 0x03`、`attack 2`、`damage 2918`），0x3a22 的绿字 `您离开了巨龙遗迹的队列！` 说明玩法在客户端叫「巨龙遗迹」；vs 206 ×2 / pc 162 | 见 `git log` | 15 | 30–49 |
| 2026-11-13 | 4 | **批 4 模块 3：龙穴查询**：`cs_carlos_relic_info` 0x3a0f → 0x3a10（挑战次数 / 买价 / 飞机等级 / 三段并行数组的宝箱行：名字来自 `xml/item/dragonBox`、金币价是服务端阶梯、星级字节只读一次所以三行同色）+ `cs_carlos_relic_war_base_info` 0x3a11 → 0x3a12（状态 / 结束时间 / 20 座 `xml/item/dragonmine` 岛 ×29B / 空飞机表 / 伤害榜 ×40B / attack+damage）+ schema v31（`dragon`）；`natureType` 只能 1..20（客户端用 `nature-1` 索引槽位、`nature+61000` 找 CCB 占位），`targID == 6` 是大 boss 所以从 100 起；真机 `frida_dragon_state.py` 读回 3/1/20000/3 + 20 岛 + 1 行榜，模块宿主 `--press info/war` 两帧全部解码；vs 194 ×2 / pc 156 | 见 `git log` | 14 | 30–49 |
| 2026-11-13 | 4 | **批 4 模块 4 切片 3：飞机战场**：`cs_carlos_war_base_info` 0x39df → 0x39e0（`u8 status` + `u32 endTime` + 4×u16/10 A/D 点 + 5 座 `PM_Carlos_Mine` 27B + 空玩家/炸弹表；status 1 会让 `toShowTip` 自己建 `PM_LayerKarosOpen`，那层发 0x39e4、收 0x39e5 就 `PM_LayerKarosMain::create()`）+ `cs_carlos_self` 0x39e4 → 0x39e5（`PM_Carlos_Player` 16 字段 + 空技能表）+ `cs_carlos_buy` 0x39d5 → 0x39d6 + `cs_carlos_ownMine` 0x39ea（空包 ack）；**三条反编译结论**：矿 id 只能 1..5（`xml/item/megamine.xml` 只有 5 行，查不到 `getMineTempleteBy` 返回 0 会空指针）、坐标必须非负（无符号 /10）、0x39d8 的 u32 列表是**买价**不是矿（上一刀买次数面板显示「2 钻」）且 `winNeedRes` 是 HUD 资源分母；真机第一次渲染战场（5 座岛 + 守卫精灵 + `00:27:48 后结束` + `资源 0/3000`，截图 `artifacts/karos_war_20261113.png`）；新工具 `frida_goto_plane.py` / `frida_karos_send.py`；vs 236 ×2 / pc 173 | 见 `git log` | 19 | 27–46 |
| 2026-11-13 | 4 | **批 4 模块 4 切片 4：让飞机战场动起来**：`cs_carlos_mov` 0x39e6（u8 矿 id）→ 0x39e7（u8 status，3 = 不可前往）+ `cs_carlos_mov_stop` 0x39f1 → 0x39f2（两边都空）+ `cs_carlos_mine_detail` 0x39e2 → 0x39e3（`u8 targID` + 矿 updatePart 26B + `u8` 占位 + 攻/守两张空玩家表，客户端收完就 `PM_LayerKarosRab::create()`）+ 推送 `0x39e5`/`0x39ec`；**两处反编译纠错**：① 玩家行的 `fly` 字节是 `xml/item/megaaircraft.xml` 的飞机模板 id（`getFly()`→`getAirCraftTempleteByID`），发 0 会让 `PM_NodeKarosAirCraft::setTemplete` 解空指针（真机 SIGSEGV 于 `PM_LayerKarosMain::init+1140`）；② 0x39e0 的 players 表**必须包含自己**，`init` 先按表为每个玩家建 `PM_NodeKarosAirCraft`，再按 `roleID+serverID*1e10` 把自己那架标成我方，空表 → 只有矿没有飞机；到达信号是 `ticktime` 在动画结束时发的 0x39e2（0x39ea 只是抢夺面板轮询），两条都进 `KarosArriveIfDue`（幂等）；真机：战场重开 + 发 0x39e6/0x39ea 后矿 3 出现青色采集环与归属角标 `×01`（`00:28:37 后结束`、`资源 0/3000`）；新工具 `frida_karos_war.py`（清 `PM_KarosManager+0x13c` 的「提示已弹过」标志再 `toShowTip`）；vs 240 ×2 / pc 174；欠账：我方飞机精灵出现在图上未在本轮真机复现 | 见 `git log` | 20 | 26–45 |
| 2026-11-13 | 4 | **批 4 模块 4：公会 + 飞机**：公会七条 `cs_family_*`（探测 0x3405 现在会走 `noUnion==0` 分支 / 报价 0x3409 / 创建 0x33fb / 列表 0x33f9 / 加入 0x33fd / 退出解散 0x340b / 成员页 0x3445；成员行 `PM_FamilyMember` 16 字段、摘要行 `PM_FamilySummary` 16 字段照 `PM_FamilyInfo::update` 的读序）+ schema v33 的**世界级**两张表 `guild`/`guild_member`（不进 `SaveRole` 事务，`Role::guild_id` 只是缓存）；单机语义写明「0x33fd 直接入会 / 房主退出 = 解散」；飞机 0x39d1 报名 → 0x39e8 打矿（防守方 NPC 等级由 `xml/mineisland/mineresource` 的 tier 决定，赢则占矿 60s + 按伤害付金币）→ 0x39ff 取消报名，schema v34 `karos` + `Role::KarosToday` 跨天重置；vs 232 ×2 / pc 172；真机未验（公会创建页与飞机战场都要走原面板）。龙穴面板仍崩在 `PM_LayerDragonMain::init()+780`，是客户端入口债 | 见 `git log` | 18 | 28–47 |
| 2026-11-13 | 4 | **批 4 模块 2：家园种植**：`cs_homestead_get_info` 0x4eed → 0x4eee（角色名 + 精灵/交配信息 + 六块地 ×24B）、`cs_homestead_seeding` 0x4ef7 → 0x4ef8、`cs_homestead_harvest` 0x4ef5 → 0x4ef6、`cs_homestead_uproot_seed` 0x4ef3 → 0x4ef4（三个动作的回复都是**单行** 24B，`updateMachineWithSerBuffer` 没有 count）+ schema v30（`homeland_machine`）；`xml/homeland`（6 机器 / 5 种子 / 每题产量）进 catalog；成熟 `kHomeSeedRipeSeconds = 120s`（表里 `ripeTime` 全 0，是服务端取值）；vs 191 / pc 153 | 见 `git log` | 13 | 31–50 |
| 2026-11-15 | 5 | **批 5 切片 1：真实竞技场 PVP**：`Repository::LoadArenaRivals`（一条 `role LEFT JOIN ger`）把**每一条别的 role 行**变成对手，`0x2A32` 先排真人（按 `canFight` 可点优先、再按名次距离，凑不满 5 行才用 NPC 补位，且 NPC 跳过真人已占名次）、NPC 行改用 `kArenaSyntheticIdBase = 900001` 起编号；`0x2A34` 用 `target_id < 900001` 分流到 `World::FightRealRival`——对手是**它自己的首发精灵 + 它自己的等级**，向上赢则**两边名次互换**（离线对手只 `SetRolePvpRank` 改两列，在线还推一帧 `0x2A32`），回包 status/奖章/徽章/次数/0x2784 与阶梯行同构；平手（都 2000）不换位是有意取舍；vs 245 ×2（步骤 20z）/ pc 178（阶段 33） | 见 `git log` | 22 | 24–43 |
| 2026-11-14 | 4 | **批 4 模块 4 切片 5：飞机战场收尾（L2 达成）**：`sc_carlos_update` 0x39ec 改成服务端**按墙钟每秒推**（`World::AttachTimedPush`，写帧走每条连接那把锁 + `MSG_DONTWAIT`），因为飞机停在矿上后客户端一条命令都不发，而 HUD 的 `资源：x/3000` 是 `PM_LayerKarosMain::tikctime` 把 `PM_Carlos_Mine::getAGas()` 求和画的；每次 0x39ec 发**整张盘**（我 + 五座矿，`sc_carlos_update` 开头 `removeAllObjects` 掉两个数组）；采集 tick 每秒自己调 `KarosArriveIfDue`，客户端不发 0x39e2 也能落地（战场 30 分钟窗口一过客户端 tick 就停，昨晚就是这么卡住的）。真机：飞机精灵飞过去（`artifacts/karos_plane_fly_20261114.png`）、HUD 在客户端零发送下 `0/3000 → 800/3000` 每秒 +50（`tools/frida_karos_hud.py`）、60 s 到点回落，截图 `artifacts/karos_hud_gas_20261114.png`；vs 242 ×2 / pc 175；顺手记录空库黑屏卡 loading 的判据 | `b309761` | 21 | 25–44 |

> 会话结束的固定动作：更新本表 + `HANDOFF_NEXT.md` §1/§5/§8 + `NEXT_STEP.md` 追加证据；
> 新模块写 `Mxx_*.md` 规格（本路线图只做索引，不塞细节）。

| 2026-11-15 | 4 | **公会 L2 收口（清债，服务端零改动）**：在主城 `公会` → `创建公会` → `pkqunion` → `创建`
里把 `0x33fb` 跑通：日志 `family create role=1 guild=1 name=pkqunion pay=diamond`、
库 `guild`/`guild_member` 各一行、钻石 `18382 → 18082`（−300 且金币不动，因为面板永远发
`payWithDiamond=true`），客户端自己切到 `公会大厅`（`成员：1/20`，截图
`artifacts/guild_create_20261115.png`）；冷启动 + 服务端重启后 `0x3405` 直接回
`noUnion=0`。两个卡点都在真机侧：SDK 的红包**原生**浮层（`android.R.id.content` 子 2，
[351,814]-[729,1539]）盖住名字框与 `创建`，点它会拉用户中心 webview、关回来后这一会话
不再发包（工具 `tools/frida_hide_sdk_popup.py`）；以及 `PKQTEST` 里的 `test` 命中客户端
`xml/dirtyword_new.xb`（292,393 行）→ `20000094`。vs **246 ×2**（新增 28r+：钻石 −300）/ pc 178 |
见 `git log` | 23 | 23–42 |
| 2026-11-15 | 5 | **批 5 切片 2：世界聊天最小切片（服务端全通）**：`cs_talk_world` 0x3139（`u8 channel, string text` → 0x313a `u8 status`）+ `cs_talk_recent_list` 0x3140（`u8 channel` → **0x3141**）；**0x3141 既是历史回包也是广播帧**——一次发言后 tick 线程把整个内存环（20 条，不落库，schema 仍 v34）直接推给所有在线会话（<100 ms，不靠对方下一次请求），无 timed writer 或写失败就回落 `QueuePush`；拒绝码 2 空 / 3 超长(>120) / 4 频道非法 / 5 公会频道无公会；行的 11 个字段严格按 `PM_TalkMessage::read`（`u32 roleID`、`u64 timeStamp` 是 Unix 秒），`familyName/familyTitle` 取当前公会。真机：`--press world` → `talk channel=1 role=1 len=26 ring=2` + `broadcast direct=1`，另一账号读环拿到 `vsh11106 pkqunion 'hello from the real client'`（121/121 字节）。三个自造坑：timed writer 收**整帧**不是 payload；`write_all` 已在 `write_lock` 里不能再取同一把非递归锁（死锁在登录）；`0x3141` 要加进 vs 的推送缓冲表并按「最后一行是我等的那句」匹配。**未收编客户端原面板**（切片 4 已收编，见下）：主城气泡（`1010,1810`）开的是 `PM_LayerRoomChatMain`（语音房），`PM_TalkDataSource` 没人实例化 → `0x3141` 无 handler 被丢。杠杆 1 三件套：`m5_launch.sh` 收尾自动藏 SDK 浮层、`tools/coords.json` + `tools/tap_ui.py --name/--flow`。vs **249 ×2** / pc 178 | 见 `git log` | 24 | 22–41 |
| 2026-11-15 | 5 | **批 5 切片 3：好友送体力**（`TK_FriendManager`，schema v35）：`cs_friend_get_list` 0x2db5（`u8 type` → 0x2db6 22 字段行 + 已领/上限两个 u8）、`cs_friend_send_energy` 0x2ddd（`u32 roleID` → status **1** 成功才读 id）、`cs_friend_give_energy` 0x2de0（`u16 n + n×u32` → status **0** 成功）、一键 0x2de3（回 **0x2de1**）/0x2de5（回 0x2de6）、推送 0x2ddf；「好友」= 库里其它 role 行（照抄竞技场）所以加/删/申请/搜索都不做，`type 2` 回空；`friend_energy` 存每人每天每好友的 sent/pending（写到对方行，独立 upsert），次数走 `role_daily` key 6/7；**领取不改 sent**、**领取可溢出挂机上限**；真机：客户端加载阶段自发 0x2db5 → `friend list type=1 role=1 rows=49 out=4102B`，新工具 `tools/frida_open_friend.py` 把原面板 `PM_LayerFriend` 挂起来（`数量：49/30` + 49 行，截图 `artifacts/friend_real_panel_20261115.png`），自建面板 `[ send ]` → `status=1` 再 `[ list ]` 该行 `canSend=2`；vs **254 ×2** / pc **180** | 见 `git log` | 25 | 21–40 |
| 2026-11-15 | 5 | **批 5 切片 4：世界聊天 L2（客户端原面板）**：`0x3141` 广播只推新行（`n=1`），`0x3140` 仍回整环（客户端 `sc_talk_recent_list` 只 append 不去重）；行布局按 getter 偏移重钉——第二个 string 是 `message`，`roleTitle/familyTitle` 在 +0x30/+0x44，`head/isMail/vip` 在 +0x50/+0x54/+0x55；`obj_chat_unit1/2.ccbi` 没有 `m_pTitle`，两个 title 发 0xFF（`getTitleByID(0)` 有模板 → `onResetWnd` 解空指针崩）。工具 `tools/frida_open_world_chat.py` 造 `PM_TalkDataSource`、mmap thunk 绕开 ctor 里 null 的 `{8,1}` 注册、调 `createWorldMsgPanel`；COW string 换 malloc 静态串，面板裁到最新一行重建（第二行 `PM_NodeMsgUnit` 在这个 build 会 SIGSEGV）。真机：headless 发 `hello from the original world panel` → `broadcast channel=1 rows=1` → 原 `PM_LayerMsgPanel` 画出 `chatL2demo`/正文/时间，截图 `artifacts/chat_panel_world_20261115.png`；vs **254 ×2** / pc **181**（阶段 45）。规格 `M25_CHAT.md` | 见 `git log` | 26 | 21–40 |
| 2026-11-15 | 5 | **批 5 切片 5：飞机赛季排行榜**：`cs_carlos_rank_list` 0x3a01（`u8 season` 1/2）→ 0x3a02（`status/season/年/季/n + n × 14 字段行 + 自己一行`）；榜单 = `karos.sign != 0` 的行按累计 `damage` 排序（并列按 role id），上赛季不落库回空榜；面板标题两个 u32 = 本地年/季度；原面板 `PM_LayerKarosRank` 真机画出 `排名：1 / 积分：1143 / [1区-1]`，`上赛历` 走客户端自带空态；工具 `frida_open_karos_rank.py`；vs **256 ×2**（31a/31b）/ pc **182**（阶段 46，SIGKILL 前后名次与积分一致） | 见 `git log` | 27 | 20–39 |
| 2026-12-18 | 4 | **ARM64 A8 图鉴原入口 + A9 宝典红点/推送**：A8 补三处客户端补丁（HUD reset `0x13DC728`、prime `PM_PokedexManager` `0x1767FF0`、tab 槽 null 守卫 `0x1766D04`）并恢复 `0x1E4CDC0` pushLayer 参数，主城 `(95,1182)` 真机打开原 `PM_LayerPokedex`，tab 切换/0x2D5B 领取 + 0x2D57 推送/重启保持全验；A9 schema v36 `handbook_read`，0x5AAD→0x5AAE 详情红点 + 入包推送 0x5AAC/0x5AA3/0x5AB5（MailDrawReward 触发），真机红点/推送/重启全验。vs **274 ×2** / pc **185** | 见 `git log` | 28 | 19–38 |
| 2026-12-18 | 4 | **ARM64 A10–A14 家园与种植收尾 + AVD 验收（schema v37）**：`homeland` 扩 `unlocked/monster_uid/mating_times/mating_cool_until/mating_add`（v36→v37）；A10 收获尾补 `{u8 type=1,u32 coin}` 奖励块 + 成熟归一化 `0x4ef9` timed push；A11 `get_info` 按 DB 已解锁前缀 + 0x4ef1 顺序解锁（0x4eec 2..6）；A12 朋友家园 0x4eef/0x4f04 + 入口 `0x5149→0x514A`/`0x5152→0x5153`（离线 `LoadRoleById`、朋友加能量、日志 actor 名）；A13 合成 0x4f0b 64 条配方 + 0x4f09 三态（真机 7210→7010、4501→5010）；A14 0x4efa 守护 + 0x4f07 同步、0x4efc 交配冷却/加成 + 0x4f06 广播（真机交配）；真机 A10–A14 原面板验收通过；vs **287 ×2** / pc **192** | 见 `git log` | 29 | 18–37 |
| 2026-12-18 | 4 | **ARM64 A15 龙穴面板入口/渲染**：`targID` 改 6 活跃槽 1..6（5 普通 + 6 大 boss；`dragonmine` 20 行仍为 natureType 模板），0x3a11 与 0x3a23 pre-push 0x3a12 改 6 行（193B），0x3a0d 槽 1..5；根因是旧 `100+nature` 使 `init` `(targID-1)` 越界。真机 `时空要塞(0x2c4)→巨龙遗迹→进入战场(540,1958)` 发 0x3a23 后打开原 `PM_LayerDragonMain`，无 SIGSEGV；5 小首领 100% 血条 + 大 boss 倒计时 + 龙灵宝箱 + 伤害排名 + 伤害/减伤 buff 文案，DB/协议一致；截图 `artifacts/a15_dragon_*`；无 schema 变更（仍 v37）；vs **287 ×2** / pc **192** | 见 `git log` | 30 | 17–36 |
| 2026-12-18 | 1 | **ARM64 A16 转生入口与 UI（A 区清零）**：无代码改动（schema 仍 v37）。真机主城 `队伍(94,2119)` → 训练师头像 `(81,272)` → `PM_LayerFormationTrainerEquip` → `转生(287,1167)` (`onRevive`) 发 `0x27b7→0x27b8`（28B 七槽），打开原 `PM_LayerMainTrainerRank` 三行全勾 `(50/50)/(0/0)/(27/1)`，点 `转生(540,1737)` 发 `0x27b5→0x27b6` status=1，日志 `role do_transmigration rank 0 -> 1` + 客户端 `0x27d9`（证明成功分支）→ DB `role_rank=1`；`试炼(798,2119)→道馆(540,750)` 上滑见 9/10 扫荡、11 烟墨「挑战」、12 绿岭锁；重启服务+冷启动后 `0x27f5 out=46B`、`TK_RoleData+0x1a4=1`、烟墨仍挑战；截图 `artifacts/a16_*`；基线 **vs 287 ×2** / pc **192** | 见 `git log` | 31 | 16–35 |
| 2026-12-18 | 1 | **B1 扭蛋剩余三条（`0x2EE1/0x2EED/0x2EF4`）**：切片 2 落地，`world.hpp` 新增命令常量与礼盒池常量，`world.cpp` 新增 `OnBoxItem`/`OnBoxItemMulti`/`OpenBoxItems`/`OnBoxShopBoxDtl` + 奖励/合并 helper；`0x2EE2/0x2EEE` 回 `u8 status + u16 n + rows + u16 itemId`（status 1 成功 / 2 拒绝），Type 24 自建确定性礼盒池（金币/同星装备/精灵），多开合并同类行并 pre-push，不推礼盒删除（客户端尾 itemId 自删），`0x2EF5` = 9×u32 `LocalDayEnd(now)`；真机礼盒页单开 84（+500 金币）、一键开 81×2（+1000，库存 2→0）、登录 `0x2ef4` 36B + `frida_shopdtl_state.py` 读 3×3 刷新时间、扭蛋面板回归全过；截图 `artifacts/b1_*_20261218.png`；基线 **vs 293 ×2** / pc **194** | 见 `git log` | 32 | 15–34 |
| 2026-12-19 | 1 | **B2 活动中心 / 日常系统（schema v38）**：活动列表 `0x2E7D→0x2E7E`（固定 10 个 activatys/FunctionManager id，`isSpecial=1` 避免重复 config 入口抢占默认选中）、`0x2E86→0x2E87` 全套小帧、tvcard `0x3AFD/0x3B00`、招财 `0x2790/0x279A→0x279C`（type 5 限次 vip0=2 + coinbug 1 钻）、体力多买 type 1、领体力 `0x278E/0x2EA7` 四槽 + `role_daily` key 14/15/16 + 任务 2012/130；`role.coin_buy_times` v37→v38；真机主城活动 `(418,466)` 招财 1/2→0/2 + 第三次客户端 VIP 上限框、体力泉水 `(306,394)` 鱼盘 `(130,1520)` 变鱼骨、冷启动后金币/体力/次数/鱼骨保持；截图 `artifacts/b2_*_20261219.png`；基线 **vs 299 ×2** / pc **197** | 见 `git log` | 33 | 14–33 |
| 2026-12-19 | 1 | **B3 其余高命中桩（schema v39）**：`0x2D51→0x2D52` gather 五 kind 单 u32 行（kind1 shape*10000000+gerId 夹 1..3，kind5 role_head_frame 1..117）；`0x608E→0x608F`/`0x6090→0x6091` 与 `0x4015→0x4016`/`0x4017→0x4018` 位图查询/设置落 `role_flag` (kind 1/2) + v38→v39；`0x348B→0x348C` 4 区×5 场淘汰赛双 fighter 行；`0x38A8→0x38AD`（不是 +1）空喇叭表；`0x41A3→0x41A4` 产蛋行/空孵蛋；真机六条均有实收帧（2d51 out 291/139/139/3/471B、348b 2622B），改头像/头像框、培育室原面板截图，KingRace/Horn/PkqBook 入口实查不可达；基线 **vs 300 ×2** / pc **200** | 见 `git log` | 34 | 13–32 |
| 2026-12-19 | 1 | **B4 飞机技能/升级（schema v40）**：`0x39D3/0x39D4` 按 `xml/item/megaaircraft` 当前模板 `<updateneed>` 扣 `20007` 金币 / `20008` 钻石 / 背包道具并把 `karos.plane_level` 升到 `nextid`；`0x3A08/0x3A09` 从 Type 105 道具 `23101..23415` 推导最多 4 槽技能行（`0x39e5` 9B/行）并写会话冷却；`plane_level` 同时决定 `fly/speed`；v39→v40 + phase 51；真机原面板升级滑翔机→直升机、技能按钮 240s 冷却；截图 `artifacts/b4_plane_*_20261219.png`/`b4_skill_used_20261219.png`；基线 **vs 303 ×2** / pc **202** | 见 `git log` | 35 | 12–31 |
| 2026-12-19 | 1 | **B5 转生真实规则（schema 仍 v40）**：`0x27B5→0x27B6` 成功后 `role_rank 0→1`、`level=1`、`exp=0`；`RoleLevelCapForRank(rank)=300+300×rank` 夹到客户端 600 级表顶（首世上限 300、转生后 600），`Role::AddExp` 按 `LevelCap()` 封顶、`cs_version 0x300E` 按登录态动态报 300/600；成功回包前 pre-push `0x277C {u64 exp=0}` + `0x277B {u16 level=1}` 让主城 HUD/角色面板/精灵成长槽即时同步；真机原入口 `队伍(94,2119)→训练师头像(81,272)→转生(287,1167)→确认(540,1737)`，面板 `(300/300)` → 顶栏 `等级1/0%`、个人信息 `等级1/经验0/10`、队伍槽回 20/40/60 级锁、道馆 11 烟墨挑战；重启保持；截图 `artifacts/b5_*_20261219.png`；基线 **vs 304 ×2** / pc **207** | 见 `git log` | 36 | 11–30 |
| 2026-12-19 | 1 | **B6 概率公示面板（schema 仍 v40，只读）**：`0x5B69→0x5B6B` 返回 4 类（扭蛋概率/装备礼盒/精灵蛋/其他礼盒），`0x5B6C→0x5B6F` 返回分组+行（`u16 probability` 万分比：扭蛋按自建星级权重 7000/2500/500 等、礼盒按同星真实池均匀分摊 10000、精灵蛋单行 100% 标 N 种等概率、金币箱 `金币*1000 100%`），`0x5B70→0x5B71` 回显 ids+keyword 后按关键词/id 过滤；`ResponseCommandFor` 补 `0x5B69→0x5B6B`(+2)、`0x5B6C→0x5B6F`(+3)；真机原入口主城翻页 `(1012,1938)`→概率查询 `(890,1938)`，原 `PM_LayerRateMain` 显示 4 类/万分比组，搜索 `1` 经原 `CCEditBox`（IME 勾 `(1004,2141)`）发 `0x5b70 ids=6 keyword=1`→`0x5b71 404B` 出现「搜索结果」4 组 21 行；截图 `artifacts/b6_*_20261219.png`；基线 **vs 308 ×2** / pc 207 | 见 `git log` | 37 | 10–29 |
| 2026-12-19 | 6 | **C1 批 6 收尾全量回归**：B 区收口审计（B7 规则项保留，B4 相邻命令不阻塞，stub_report 无高命中核心桩）；服务重启+冷启动 `M5 PASS (error get=0)` 后逐屏点通活动/扭蛋/章节岛(7/6/5)/副本/真实战斗 30058/世界BOSS/道馆/转生条件页/头像框/培育室/概率公示/背包/任务/签到/邮箱，无 SIGSEGV；真实战斗 3★ 写库并在重启后保持，随后恢复设备库备份；原等级 1 下 `赛场`(10 级)/`宝典`(60 级) 原生门槛提示正常；补齐 `tools/coords.json` 坐标；新增 `tools/deploy.sh` 并验证；录屏 `artifacts/c1_walkthrough_20261219.mp4` + 截图 `artifacts/c1_*_20261219.png`；基线 **vs 308 ×2** / pc **207**，schema v40 | 见 `git log` | 38 | 9–28 |
| 2026-12-19 | 1 | **B4 尾 选飞机/解锁与特殊飞机状态（schema v41）**：`0x3A06→0x3A07` 选展示飞机（0 生效/1 拒绝），`0x3A31→0x3A32` 用背包钥匙解锁（1 成功/2 无道具/3 未知钥匙/4 已拥有；`limit==1` 叠加 7 天、其余永久），`0x3A33` 推送解锁表+展示飞机；新 `KarosState::plane_valid`/`special_display_type`，v40→v41 加 `karos.special_display_type` 列与 `karos_plane` 表；唯一 schema 升级 + phase 51b；真机原 `PM_LayerUnionPlaneSign` 选泡泡神→7日体验/永久期限两键解锁并自动 `0x3a06`，面板显示驾驶中，截图 `artifacts/b4tail_*_20261219.png`；基线 **vs 309 ×2** / pc **208** | 见 `git log` | 39 | 8–26 |
| 2026-12-19 | 1 | **B4 尾 2 飞机装配/改装（schema v42）**：`0x5B05→0x5B06` 装备（`{u16 planeID,u16 slot,u64 itemUID,u16 oldPlaneID}`，成功回 13B）、`0x5B07→0x5B08` 卸下、`0x5B0B→0x5B0C` 信息（50 模板×4 槽 2202B）、`0x5B0D→0x5B0E` 合成（mode0 单个/mode1 按 Star/SubStar 分组批量，0/2/3/4）；解析 `airport_nature` 55/`plane_equip_sign` 50/`plane_equip_combine` 24；新 `KarosState::plane_equip` 与 v41→v42 `plane_equip` 表；仅 6..55 模板有 sign 行（防客户端 `createSpriteFrame` 空指针）；断言 vs **310 ×2** / pc **209**；真机原 `PM_LayerUnionPlaneSign`→槽位→`PM_LayerPlaneEquipList` 装备/卸下/单合全通并收 `0x5b05/0x5b07/0x5b0d`，截图 `artifacts/b4tail2_*_20261219.png`；MVP 堆叠模型使原 UI 批量按钮不发包（mode1 协议断言覆盖） | 见 `git log` | 40 | 7–24 |
| 2026-12-20 | 1 | **M16 切片 6 成长主线任务（schema v44）**：`cs_maintask_info 0x4011→0x4012`（`u32 taskID,u64 finish,u8 state` 只发 `xml/maintasks` 当前未领行）、`cs_maintask_draw 0x4013→0x4014`（`u8 status` + 成功 `u16 n + n×p_rewardValue`；1 成功/2 不存在/3 已领取/4 未完成/5 未开启）；`catalog` 按块解析 `xml/maintasks` 331 行（文件尾杂散 0xef），条件按 `desc` 前缀覆盖 331 行（等级/转生/普通关 page1/转生后关 page4 number=100+N/上阵只数/首只精灵等级/战力/FightPowerOf/funtype=804 家园建筑），精灵进化+转生与装备强化/精炼诚实报 0；新表 `maintask_claim` v43→v44 + phase 53 + v38→v44 迁移；成功领取 `GrantRewards`+`SaveRole` 并推下一行 `0x4012`；断言 vs **312 ×2** / pc **212**；arm64 原 UI：任务(829,466) 默认主线任务页 → 领取(541,1750) 1001/1002/1003，金币 48.23→53.73百万、卡片逐行切到 1004「上阵2只精灵 1/2」；截图 `artifacts/m16_maintask_*_20261220.png`，坐标入 `tools/coords.json` | 见 `git log` | 42 | 5–22 |
| 2026-12-20 | 1 | **B4 尾 3 技能冷却/战场命令 + Type-105 拆行（schema v43）**：`plane_skill_cd` 按 skill_id 存冷却截止（v42→v43 + phase 51d，SIGKILL 后 `0x39e5` 保持且再请求 status 4）；`0x39ed/0x39ef/0x39f6/0x39f7/0x39f9/0x39fd/0x3a04` 七命令与 `ResponseCommandFor`（`0x39f6→0x39fb` 非相邻）；聊天请求按 `SerBuffer::Write` 的 u16 长度前缀解析；`WriteItemBag` 对 Type-105 按份拆 1-count 行 + `PushItems/PushItemCounts` 降级 `0x2984` 全量刷新，批量合成单帧刷新、原 UI 计数/按钮恢复；断言 vs **311 ×2** / pc **210**；真机原 UI 验收 Type-105 批合、卡洛斯签到/聊天发送/战绩/载具详情、技能冷却停服重连读回；截图 `artifacts/b4tail3_*_20261219.png`/`b4tail3_*_20261220.png`，坐标入 `tools/coords.json` | 见 `git log` | 41 | 6–23 |
| 2026-12-20 | 1 | **M23 切片 5 龙穴飞行/暂停/聊天（schema 仍 v44）**：`0x3a14→0x3a15` 移动（u32 targID，0/2 状态，travel=max(2,ceil(hypot/speed))）、`0x3a16→0x3a17` 暂停（落在当前插值点 + 0x3a2f 推送）、`0x3a2b→0x3a2e` 团队聊天（u16 串长度 + 行广播，内存 ring 50）、`0x3a2c→0x3a2d` 历史；0x3a12/0x3a13/0x3a2f 复用 `PM_Carlos_Player` 行（坐标 ×10，岛屿 1..5 + 6 大 boss，出生点 300,420），`DragonWarEnd` 改滚动 2400 秒窗口，进图自动 `sign=1` 落库；修复 0x3a25/0x3a29 空回包 SIGSEGV（分别回 5B/31B）；断言 vs **317 ×2** / pc **212**，`--self-test` 新增 4 条映射；arm64 原 UI：自动报名、岛5 到达开战斗层无崩溃、暂停发 0x3a16 停住、聊天 0x3a2b out=22B，全程无 SIGSEGV；截图 `artifacts/m23_dragon_*_20261220.png`，坐标入 `tools/coords.json`（`dragon_map`/`dragon_chat`）；验收后恢复设备库（pid 88274） | 见 `git log` | 43 | 4–21 |
| 2026-12-20 | 1 | **M15 新签到切片 4 老虎机/抽奖池/筹码兑换（schema v45）**：`0x4212→0x4213` 每日奖池抽（`xml/sign_lottery` 6 级、每 3 抽升级，确定性抽行 + `p_rewardValue`）、`0x4214→0x4215` 老虎机（`{u32 bet}`，3×1..7，三同赔 `bet*symbol`，`ratio×100/payout`）、`0x4216→0x4217` 筹码兑换（type1 dtoc=0.1、type2 ctod=9，`chipDelta` 补码 + `reserved` + `diamondDelta`）；`0x4206 info` 回填 `LeftDrawCount/PoolLv/PoolLvUpLeftTimes/ChipNum`，签到/补签 chips 槽用真实值；新表 `dsign_lottery` v44→v45 + phase 55 + v38→v45 迁移；`ResponseCommandFor` 3 条 + `--self-test` 3 条；`PM_LayerDailyRewardPool` 死 UI，未做 arm64 原 UI；断言 vs **330 ×2** / pc **218** | 见 `git log` | 45 | 2–19 |
| 2026-12-20 | 1 | **M27 切片 8 传奇扭蛋 / 点券商城（schema v46）**：`0x2F00→0x2F01` 价格 280/2800 点券、`0x2EFE→0x2EFF` mode 1/2 扣点券抽 `xml/item/showGer` 33 只精灵（回 `u8 1 + u16 n + n×{u8 7,u32 type_id<<16|1}`，拒绝 `u8 2`），pre-push `0x27B3` 余额与 `0x28EA` 新精灵；客户端无价目/奖池表，价格与均匀池为服务端自建；新列 `role.ticket` v45→v46 + phase 56；`ResponseCommandFor` 2 条 + `--self-test` 2 条；`PM_TicketInterface` 802 未跑 arm64 原 UI；断言 vs **331 ×2** / pc **220** | 见 `git log` | 46 | 1–18 |
| 2026-12-20 | 1 | **旧签到 113（`PM_DailyRewardDataManager`，schema v47）**：`0x50DD→0x50DE`（`u8 status`；成功 `u16 monthCount` + 月签行×N + `u16 sumCount` + 累计行×M + `u8 sumSignCount` + `u8 isGetSignReward`，行=`u8 signCount,u16 n,n×p_rewardValue,u8 isGet`）、`0x50E0→0x50E1`（`{u8 type,u8 signCount}`；成功 `u8 1,type,signCount,u16 n,n×p_rewardValue`，拒绝 3 字节 `2,type,signCount`）；type1 按 `xml/sign` 严格顺序签（`signCount==signed_days+1`，一天一次），type2 领累计档位 5/10/15/20/25（当月≥30 天加 30）；新表 `legacy_sign(role_id,month,signed_days,last_day)` / `legacy_sign_sum(role_id,month,threshold)` v46→v47 + phase 57；`ResponseCommandFor` 2 条 + `--self-test` 2 条；113 面板待 arm64 原 UI 验收；断言 vs **332 ×2** / pc **223** | 见 `git log` | 47 | 1–17 |
| 2026-12-20 | 1 | **P3a M27 legacy 旧版扭蛋 4 命令（schema 仍 v44）**：`0x2EF6→0x2EF7` view（status + offer rows）、`0x2EF8→0x2EF9` refresh（rows + u32 `LocalDayEnd`）、`0x2EFA→0x2EFB` get（扣货币/钻石按 preview 发奖）、`0x2EFC→0x2EFD` free_get（钻石免费 keys 9/11/13，用尽 status 2）；offer 计数复用 `role_daily` keys 17..25（slot 0 物品含 mode 3/4、1 钻石单抽、2 钻石十连），确定性 seed 保证 view/refresh/get 一致；`ResponseCommandFor` 显式 4 条 + `--self-test` 4 条；原 `PM_LayerCardBoxShop` 为死 UI（create 无调用者）故协议级 + 持久化断言覆盖，不做 Frida 伪造；断言 vs **323 ×2** / pc **213**（phase 54，keys 17/21/11=2/1/1，SIGKILL 保持） | 见 `git log` | 44 | 3–20 |

| 2026-12-20 | 1 | **115 分解炉（ItemManager，schema 仍 v48）**：`0x2994→0x2995`（kind 1 精灵/2 装备/3 符文/4 训练师装备/5 特性书，炉内上限 10）、`0x2999→0x299A`（扣 1 还原药剂替换奖励，缺药 5）、`0x2997→0x2998`（扣 30 钻石替换奖励）、`0x299B→0x299C`（30）、`0x299D→0x299E`（1×20036）；`Catalog` 解析 `equip_decompose`/`equip_dec_grade`/`decompose_book`（158 行特性书→20132）；pending 只存进程内存（重启失效），奖励 type3 徽章/type6 打包物品，`resolve_coin` 走原有钱包与 0x27D8 推送；断言 vs **350 ×2** / pc **229**（phase 59），`--self-test` 5 条映射；`M29_DECOMPOSE.md`，115 原 UI 待 arm64 | 见 `git log` | 48 | 0–17 |
| 2026-12-20 | 1 | **103 合成炉（`PM_ComposeInterface`/`PM_ComposeMgr`，schema 仍 v48）**：九条成对命令 `0x3391→0x3392`（+推送 0x3393/0x3394）、`0x3397→0x3398`、`0x3399→0x339A`（20 行 mega）、`0x339C→0x339D`、`0x339E→0x339F`（47150→22057/38060→22058）、`0x33A0→0x33A1`（只列 38060）、`0x28EF→0x28F0`、`0x28F1→0x28F2`、`0x28F3→0x28F4`；kind 1..9 模板/随机/批量/升星石/训练师Z/阵型/超精灵/涅槃；`Catalog` 解析 combine 115/RandomCombine 39/mega 20/mirror 3/alphager 8/zequip 96/supergeneral 44 与 commonconfig 合成键；随机类别按客户端 item/精灵池；镜像 500/1000/2000 钻石 pending 进程内，`SaveGers` 写入可变 `type_id`；断言 vs **368 ×2**（+18 条 c103）/ pc **232**（phase 60），`--self-test` 9 条映射；`M30_COMBINE.md`，103 原 UI 待 arm64 | 见 `git log` | 49 | 0–16 |
| 2026-12-20 | 1 | **404 膜拜钻石兽（`TK_LayerUnionOrz`/`TK_UnionManager`，schema v49）**：`cs_family_worship 0x343A→0x343B`（`u8 type` → `u8 type,u8 result[,u32 taskId]`）、`cs_family_worship_fight 0x343C→0x343D`（成功 `status + u16 + WriteStructDatas + u32 reward`，拒绝 3/4 单字节）、`cs_family_worship_info 0x343E→0x343F`（`u8,u8,u32`）、`cs_family_worship_limit 0x3443→0x3444`（`u8,u8,u16`）；推送 `0x3440/0x3441/0x3442` 与 `0x4E8C`；`type1` 膜拜个人 3/公会 10/奖池每次 +5，`type2` 刷新 1000 金币，按 `xml/task` type 6 顺序选当日未领可做任务；条件 `800/801/802/803` 与 17 个任务（801 精灵/802 0 阶 Type50..55 装备、`64001` 挑战 7020 钻石兽、战斗暂存奖励领取扣池）；`role` 四列 + `guild` 三列 v48→v49 + phase 61（3 条），v36/v37/v38 fixture DROP 7 列迁移；`ResponseCommandFor` 4 条 + `--self-test` 4 条；`protocol.yaml` 补 2 命令；断言 vs **378 ×2**（+10 条 c404）/ pc **235**；`M31_WORSHIP.md`，404 原 UI 待 arm64 | 见 `git log` | 50 | 0–15 |
| 2026-12-20 | 1 | **110 联系GM（`PM_FeedBackInterface`，schema v50）**：`cs_role_suggest_open 0x2794→0x2795 {u8 open=1}`、`cs_role_suggest 0x2796→0x2797 {u8 status}`（请求两个长度前缀字符串 title/content；0 受理 / 1 拒绝：无角色/缺串/截断/空标题/空正文/600 秒同角色冷却/写库失败）；受理写新表 `feedback(id,role_id,title,content,created_at)` + 索引 `(role_id,created_at)`，`LastFeedbackAt` 做服务端 600s 节流；schema v49→v50 + phase 62（3 条，SIGKILL 验证行/开关/冷却及回拨 601s 后第二行）；v36/v37/v38 fixture DROP `feedback` 验证重建；`--self-test` 2 条映射；断言 vs **381 ×2**（+3 条 c110）/ pc **238**；`M32_FEEDBACK.md`，110 原 UI 待 arm64 | 见 `git log` | 51 | 0–14 |
| 2026-12-20 | 1 | **家园收尾 7 条（`PM_HomeLandManager`，schema v51）**：`cs_home_up_stage 0x5145→0x5146`、`cs_home_task_info 0x514B→0x514C`、`cs_home_task_operate 0x514D→0x514E`、`cs_home_bounty_task_info 0x5150→0x5151`、`cs_home_cirrus_info 0x5152→0x5153`、`cs_home_cirrus_fight 0x5154→0x5155`、`cs_home_cirrus_operate 0x5156→0x5157`、`cs_home_exchange 0x5159→0x515A`；`xml/home/home_state` 两阶段 gate（build 1/2/3 10/20 级 + 20045 990000/2500000，点优先）、`home_task` 7 自己 + 5 悬赏懒种子与 op1/2/3 状态机（上限 3、状态 6/4）、`home_cirrus` 8 行 XML 战斗/生产/领奖（op1 体力、op2 钻石、op3 isWin3 + 图鉴 diff）、兑换 100 点/单位发 20045、推送 `0x279F/0x5142`；`homeland_point` 列 + `home_task/home_cirrus` 表 v50→v51 + phase 63（3 条，SIGKILL + v50→v51 迁移）；断言 vs **390 ×2**（+9 条 M33）/ pc **241**；`M33_HOME_TASK_CIRRUS.md`，7 条原 UI 待 arm64；B8 剩余 187 条桩覆盖仅登记不实施 | 见 `git log` | 52 | 0–13 |
| 2026-12-20 | 1 | **114 成就（`xml/task` type 3，无新协议/无 schema 变更，仍 v51）**：复用 `cs_task_get_info 0x4E87`/`cs_task_operate 0x4E89` 与 `task` 表；205 行条件实现 `2001` 战力（`FightPowerOf`）、`2002` 竞技场历史最高名次、`2005` 同时出战（单首发如实 1）、`2202/2203` 世界首领晚/午伤害排名，`104/300/2012` 既有；`409/2201/2207/2208/2224/2225` 无模型保持 `(2,0)`；`0x4E8C` type 3 按连接 `achievement_claimable` 去重（只在 2→3 推一次，`0x4E87` 重建集合），避免 `updateTask` 重复弹成就完成；多个状态变更 handler 先 `SaveRole` 后推；断言 vs **393 ×2**（+3 条 114）+ pc **245**（phase 31 +1 午间排名成就推送 / phase 64 三条 20059 领取与 SIGKILL）；`M34_ACHIEVEMENT.md`，成就页签/弹窗原 UI 待 arm64；B8 仅登记 | 见 `git log` | 53 | 0–12 |
| 2026-12-20 | 1 | **M35 查看他人信息（角色对比面板，`TK_TeamData`/`PM_SpriteKingInterface`，无 schema 变更，仍 v51）**：`0x28B3→0x28B4`、`0x28CA→0x28CB`、`0x34D7→0x34D8`、`0x34D9→0x34DA` 全部真实 handler；`ResolveHomeRole` 跨角色离线读取 + `WriteGerSnapshot` 最多 8 槽；详情按 `PM_RoleCompareDataMgr::Read` 完整骨架（sex/训练师五标量/装备·阵型·伙伴·晶体·在线属性 0 行）；`PvpListBody` 在线角色优先排序恢复同库两账号竞技场可见；断言 vs **395 ×2**（同库重启 vs1→vs2 + 2 条 M35）/ pc **248**（phase 65 三条 SIGKILL 离线读取），stub_report 235/1021；`M35_VIEW_OTHER.md`，角色对比原 UI 待 arm64；B8 剩余 183 条桩仅登记 | 见 `git log` | 54 | 0–12 |
| 2026-12-21 | 1 | **M36 王者争霸基础帧（`PM_LayerKingRaceInterface`，无 schema 变更，仍 v51）**：`cs_race2_info 0x3481→0x3482` 无赛季 11 字节空帧、`cs_race2_openclose 0x3485→0x3486` 回显 open、`cs_race2_get_fight_rec 0x3496→0x3497` 空体触发回放重载；全部相邻 +1；断言 vs **396 ×2**、pc **249**（phase 66 SIGKILL）、stub_report 238/1018；`M36_KINGRACE_BASIC.md`；原 UI `createEntryDialog` 返回 0 不可达，B8 剩余 1018 桩只登记 | 见 `git log` | 55 | 0–12 |
| 2026-12-21 | 1 | **M37 公会成员权限与弹劾列表基础帧（`TK_UnionManager`，无 schema 变更，仍 v51）**：`cs_family_get_member_power 0x3426→0x3427`（会长 1..7/副会 2,4/成员空）、`cs_family_impeach_list 0x344C→0x344D`（无公会 allowed=0；有公会 allowed=1 + 非会长 roleID）、`cs_family_request_list 0x340F→0x3410`（固定 0/0）；全部相邻 +1；断言 vs **399 ×2**、pc **250**（phase 67 SIGKILL）、stub_report 241/1015；`M37_GUILD_MEMBER_POWER.md`；arm64 原 UI 从公会成员按钮 `0x25a` 打开成员面板两行通过，截图 `artifacts/m37_guild_members_20261221.png` | 见 `git log` | 56 | 0–12 |
| 2026-12-21 | 1 | **M38 公会管理写命令（`TK_UnionManager` / `TK_LayerUnionManager`，无 schema 变更，仍 v51）**：`cs_family_kick 0x3407→0x3408`（u32 roleID → status + 完整公会行）、`cs_family_change_notice 0x340D→0x340E`（string，≤200B）、`cs_family_change_member_power 0x341D→0x341E`（1 转让 / 2 副会 / 3 降成员）、`cs_family_owner_impeach 0x3434→0x3435`（非会长弹劾成为新会长）、`cs_family_change_slogan 0x3438→0x3439`；全部相邻 +1，失败回滚，复用 `guild`/`guild_member`；断言 vs **403 ×2** / pc **252**（phase 68 两条 SIGKILL + SQLite 行）、stub_report **246/1010**；`M38_GUILD_MANAGEMENT.md`；arm64 原 UI 公告/口号写帧实收 `0x340D→0x340E`、`0x3438→0x3439`，截图 `artifacts/m38_guild_notice_20261221.png` | 见 `git log` | 57 | 0–12 |
| 2026-12-21 | 1 | **M39 公会申请/搜索/日志/邀请（`TK_UnionManager` / `TK_LayerUnionMain` / `TK_LayerCreateUnionList`，无 schema 变更，仍 v51）**：`cs_family_cancel_join 0x33FF→0x3400`、`cs_family_agree_join 0x3401→0x3402`（复用 `JoinGuild` 写 `guild_member`）、`cs_family_refuse_join 0x3403→0x3404`、`cs_family_get_log_list 0x3412→0x3413`（空体）、`cs_family_search_by_family_name 0x341B→0x341C`（原始名字搜索 + `PM_FamilySummary` 行）、`cs_family_invite_request 0x3451→0x3452`；直接复用既有 `guild`/`guild_member`；断言 vs **407 ×2** / pc **254**（phase 69 两条 SIGKILL + SQLite 行）、stub_report **252/1004**；`M39_GUILD_APPLY_SEARCH_LOG.md`；arm64 原 UI 公会 `动态` 打开 `PM_LayerUnionLog` 实收 `0x3412→0x3413 out=0B`，截图 `artifacts/m39_guild_log_20261221.png` | 见 `git log` | 58 | 0–12 |
| 2026-12-21 | 1 | **M40 StoneWar 基础信息帧（`PM_StoneWarData` / `PM_StoneWarInterface`，无 schema 变更，仍 v51）**：`cs_stone_info 0x2A95→0x2A96`（空体 → 19 字节默认帧：`u8/u32/u16/u16/u32/u16 + u16 count + u16`，全 0）；只读不写库；断言 vs **408 ×2** / pc **255**（phase 70 跨 SIGKILL）、stub_report **253/1003**；`M40_STONEWAR_INFO.md`；arm64 冷启动加载阶段实收 `0x2A95→0x2A96 out=19B` 并进主城，试炼列表滚动到符文争夺时客户端 `checkWarning` SIGSEGV（未点击行） | 见 `git log` | 59 | 0–12 |
| 2026-12-21 | 1 | **M41 ItemManager 装备升/降装（`0x2971/0x2973`，schema v52）**：`cs_item_down_equip 0x2971→0x2972`（`u64 gerID,u8 pos`）、`cs_item_up_equip 0x2973→0x2974`（`u64 gerID,u8 pos,u64 itemUID,u64 oldGerID`）改为真实 handler；状态 1 ok/2 no item/3 no ger/4 bad pos/5 save fail；新增 `item_equip(role_id,item_id,ger_id,pos)` PK `(role_id,item_id)` + `UNIQUE(role_id,ger_id,pos)`、v51→v52 迁移补种旧角色 `3503@33`、`Role::equips_dirty` 并入 `SaveRole`、`PushBagRefresh` 在 `0x296D` 后补推；**修复 `0x2972` 第二字段误发 itemUID**（客户端按 gerID 匹配清槽）；断言 vs **409 ×2** / pc **259**（净 +4；phase 71 五条：3 条 SIGKILL + v50→v52 迁移改造 + v51→v52 新增迁移）、stub_report **255/1001**；`M41_ITEM_EQUIP.md`；arm64 原 UI 升装 `0x2973 in=25B→out=18B`、阵型宝石面板卸下 `0x2971 in=9B→out=10B` 并槽位/有效星级刷新（截图 `artifacts/m41_*_20261221.png`） | 见 `git log` | 60 | 0–12 |
| 2026-12-21 | 1 | **M42 好友添加列表（`TK_FriendManager`，无 schema 变更，仍 v52）**：`cs_friend_get_add_list 0x2DBA→0x2DBB` 改为只读真实 handler，按 `parseExploreFriend` 输出 `u16 n`（当前 0）+ 行结构，本服所有其他 role 已作好友故空列表；不写库；断言 vs **410 ×2** / pc **260**（phase 72 跨 SIGKILL）、stub_report **256/1000**；`M42_FRIEND_ADD_LIST.md`；arm64 原 UI `PM_LayerFriend`「添加好友」标签实收 `0x2dba in=0B→0x2dbb out=2B`，空列表截图 `artifacts/m42_friend_add_list_20261221.png` | 见 `git log` | 61 | 0–12 |
| 2026-12-21 | 1 | **M43 好友搜索（`TK_FriendManager`，无 schema 变更，仍 v52）**：`cs_friend_explore 0x2DC8→0x2DC9` 改为只读真实 handler，请求 `string` 按 `u16 len + bytes` 解析，用 `LoadArenaRivals` 排除自己并按名字子串搜索，输出 `parseExploreFriend` 10 字段行（`canAdd=0`）；不写库；断言 vs **411 ×2** / pc **261**（phase 73 SIGKILL）、stub_report **257/999**；`M43_FRIEND_EXPLORE.md`；arm64 原 UI 在 `PM_LayerFriend` 添加好友搜索框输入 `vsi2742` 实收 `0x2dc8 in=9B→0x2dc9 out=46B`，原列表显示 `vsi2742 / 在线 / 等级:3 / 战斗力:1.99千`，截图 `artifacts/m43_friend_explore_20261221.png` | 见 `git log` | 62 | 0–12 |
| 2026-12-21 | 1 | **M44 王者Boss折扣券信息（`PM_ThemeBossManager`，无 schema 变更，仍 v52）**：`cs_titleboss_discount_ticket_info 0x4895→0x4896` 改为只读真实 handler，请求 `u32 selector`，回 `u32 scalar=0 + u16 n1=0 + u16 n2=0`（8 字节空帧；客户端读取 scalar 与两组折扣券行）；不写库；断言 vs **412 ×2** / pc **262**（phase 74 SIGKILL）、stub_report **258/998**；`M44_TITLEBOSS_DISCOUNT_TICKET_INFO.md`；arm64 原 UI 点主城顶部充值 `(965,466)` 实收 `0x4895 in=4B→0x4896 out=8B`，8 张卡均显示「可用代金券：0」，截图 `artifacts/m44_titleboss_discount_tickets_20261221.png` | 见 `git log` | 63 | 0–12 |
| 2026-12-21 | 1 | **M45 拳动信息（`PM_PunchManager`，无 schema 变更，仍 v52）**：`cs_punch_info 0x5CF9→0x5CFA` 改为只读真实 handler，空请求，回 `u32 startTime=0 + u32 endTime=0 + u8 fightCount=0 + u16 n1=0 + u16 n2=0`（13 字节关闭态帧；真实格式含两组列表）；不写库；断言 vs **413 ×2** / pc **263**（phase 75 SIGKILL）、stub_report **259/997**；`M45_PUNCH_INFO.md`；arm64 冷启动到主城实收 3 次 `0x5cf9 in=0B→out=13B`，活动入口按关闭态隐藏，主城正常，截图 `artifacts/m45_punch_info_20261221.png` | 见 `git log` | 64 | 0–12 |
| 2026-12-21 | 1 | **B7 原 UI 推进：115 分解炉提交 + 103 合成炉随机合成（含零金币成本 bug 修复，schema 仍 v52）**：115 原 UI 选 5 星训练师装备 15618 提交 `0x2994 in=11B→0x2995 out=26B`，奖励 徽章819/奥义结晶124/超级能量源矿18 并核对 DB/钱包；103 原 UI 随机合成 5×3 星装备暴露 `RandomCombine` Item star1..4 合法 0 成本被拒绝，加 `Catalog::HasRandomCombineCost` 修复后 `0x3391 in=46B→out=1B`、`0x3394 out=13B` 消费 10314..10318 增 20303，重试通过；`vertical_slice` 补 1 条回归，基线 **414 ×2** / pc **263** / stub **259/997**；B7 未勾项剩 5（103 子面板/109 子操作/404 子操作/110 入口/家园子操作） | 见 `git log` | 65 | 0–12 |
| 2026-12-21 | 1 | **B7 原 UI 验收：109 商店补齐（无代码/schema 变更，仍 v52）**：公会大厅→公会商店 `TK_ShopMain`/`PM_UnionShop`（6 类商店/常规/限时打折），限时打折刷新实收 `0x29e0 in=2B→0x29e1 out=1461B`，日志 `[world] shop refresh role=1 shop=50000 refresh=1797883348`，推 `0x2778`，DB union_coin 1000→950、`shop_refresh(1,50000)` 置 now+6h；神秘商店 `TK_ShopMystery` 刷新实收 `0x29e0→0x29e1 out=85B`，DB diamond 20000→19950、`shop_refresh(1,6666)` 置 now+6h，推 `0x277d/0x277f/0x27c3`；主城右滑→种植园→商店 `PM_LayerHomeShop` 两次 `0x29e7→0x29e8 out=72B`（`shop seed rows=5`），显示 5 行种子；主城充值 `PM_ShopPay` 实收 `0x2ebc→0x2793` 并二次触发 `0x4895→0x4896 out=8B`（代金券 0），加载期自动 `0x2657→0x2658 out=2B`；`0x29e2/0x29e4` readable 无 UI 调用点（协议/持久化断言覆盖），`0x29ec` 未点支付按钮；截图 `artifacts/b7_20261221/m28_*_20261221.jpg`；基线仍 vs **414 ×2** / pc **263** / stub **259/997**；B7 未勾项剩 4（103 子面板/404 子操作/110 入口/家园子操作） | 见 `git log` | 66 | 0–12 |
| 2026-12-21 | 1 | **B7 原 UI 修正：404 膜拜刷新激活任务 + 任务卡/挑战/领取（无 schema 变更，仍 v52）**：客户端「刷新」按钮只画在激活任务卡，旧 handler 遇 `worship_task_id != 0` 直接回 6；修正 `OnFamilyWorship` type2 允许扣 1000 金币替换激活任务，pre-push `0x4E8C` 移除旧行、后推新行；`vertical_slice` 新增 fresh role `account+"w404r"` 断言（61001 激活 type2 -> 61002、金币 -1000、diamond 不变、rows 61002、推钱包/4e8c）总 **415 ×2**；`persistence_check` 新增 phase 76 一条总 **264**；原 UI 副本 `/tmp/pkq_b7_m31ui.db`：公会→钻石神殿，刷新 `0x343a in=1B→0x343b out=6B`（`type=2 ok task=64001 from=61001 gold=98235974`，pre/push 4e8c+277d/277f/27c3），任务卡以武会友；挑战 `0x343c in=0B→0x343d out=238B`（damage=487 reward=4 pool=10000），跳过/结算/确定，重开卡片 `奖励*4 1/1`，领取 `0x4e89 in=5B→0x4e8a out=13B`（diamond=4），DB role gold=98235974/diamond 20000→20004/task=0 seq=17、guild pool 10000→9996、task 64001 status4；截图 `m31_worship_task_refresh_20261221.jpg` / `m31_worship_fight_20261221.jpg` / `m31_worship_claim_ready_20261221.jpg` / `m31_worship_claimed_20261221.jpg`；B7 未勾项剩 3（103 子面板/110 入口/家园子操作） | 见 `git log` | 67 | 0–12 |
| 2026-12-22 | 1 | **B7 收尾：M33 家园状态机 + M30 合成炉全子面板 + 110 不可达记录（schema 仍 v52）**：提交 `5a234da feat(m33)`（任务 op1/2/3 状态机与 prepush 0x514C、`AdvanceHomeTasks` 结算推 0x279F、72专场 PlanRandom72、升星石 family 混 type、mega 基础精灵行、mirror 模板星级/质量保持、Type-94/106 拆行、WriteRewardInfo 精灵行序、0x28AC 全量队伍）；`44b6ac1 docs` 记录 up_stage 不可达；M33 原 UI 任务大厅/悬赏/0x514D 状态机/魔藤战斗生产领奖/兑换通过，103 全子面板（随机/72/批量/mega/mirror/升星石/阵型/训练师Z/超精灵/涅槃）通过；110 联系GM 原 UI 不可达（角色信息无可见入口，隐藏 `CCMenuItemImage fn=0x16d18a8` 父 `CCNode visible=0`，重叠 ThemeBoss 接走点击只发 0x4859；新聊天无 GM tab，旧 `TK_LayerChatList` 屏外；日志无 0x2794/0x2796），不入验收通过；验证链 build/self-test/ctest 1/1、`vertical_slice` **418 ×2**、`persistence_check` **266**、stub_report **259/997**；截图 `artifacts/b7_20261221/m30_compose_*`、`m33_home_*`、`m32_feedback_*_20261222.jpg`；环境恢复 12381 + `/tmp/pkq_b7.db`（v52） | 见 `git log` | 68 | 0–12 |
---

## 6. 风险与预案

| 风险 | 影响 | 预案 |
|---|---|---|
| 自建 UI 的 cocos ABI/版本不匹配 | 崩溃、随机内存错误 | 先用 frida 原型验证，再编译 companion `.so`；锁客户端版本 |
| 转生无规格 | 批 1 从 4 会话涨到 8+ | 先单独一个会话只做反编译，产出规格再决定做不做 |
| 入口不可达（像副本/图鉴） | 白做协议 | 每批开头先做 §1 的前置确认，不可达直接降级 `P` |
| 原面板被自己的推送推死 | 误判「没修好」 | 改动前后都跑一次 `0x3082` 类推送回归；保留冷启动判据 |
| 联机并发（两人同时打同一对手） | 数据竞争/刷排名 | 服务端单 tick 串行 + 落库事务；先做异步 PvP |
