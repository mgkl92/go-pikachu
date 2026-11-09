# 交接提示词（开新会话时整段复制）

> 这份是贴给新会话的**开机词**（复制整段即可）。入口索引是 `HANDOFF.md`；
> 状态与下一步以 `HANDOFF_NEXT.md` 的 §1/§5/§8 为准，冲突时信 `HANDOFF_NEXT.md`，
> 并把这份改过来。

---

接手 `pkq-server`：《去吧皮卡丘 / 热血精灵王》(v9.7.1) 的 C++20 单机服务端
（协议 framing、SQLite 持久化、真机联调）。**M6 全链路、M7 持久化收口；
M8 切片 1–11、M9 切片 1–2、M10 切片 1–2、M11 道馆 1–4、M12 引导 1、
M13 竞技场 1–2 全部落地**，schema **v18**。真机验过：建号 / 选精灵 / 世界BOSS（面板+结算+战报+领奖）/
邮件（列表/领取/批量/删除）/ 商店 / 买体力 / 顶栏（62 字段快照 + 0x277D/0x277F
货币 + 0x2782 体力；体力上限靠客户端补丁 `--m10`，服务端无解）/ **道馆全链**
（info → 挑战 → 胜利页+碎片 → 卡片变扫荡 → 下一章 → 扫荡 3→2 → `+` 买次数
200/400 钻石）/ **引导状态持久化**（跳过一次后冷启动不再重放）/ **竞技场**
（5 个阶梯 NPC 的对手列表 + `决斗` → 战斗 → 胜利/失败结算页 + 排名变化 +
徽章/奖章 + 每日 15 场）。

**M13 竞技场 13.1–13.2 已收口**（`M13_ARENA.md` §3.2/§3.4 是两份逐字段反编译，
别再反一遍）。下一个可做的（按性价比）：13.3 免费挑战（45 级才开，低优先）→
竞技场商店（`pvp_point` 买货，复用 `cs_shop_buy`）→ 邮件线上产出渠道（半天，
M10 缺口 7）→ 转生（打开道馆 11–16 章，需 `ger_rank`/`superger`）→ 充值 →
动作流（最高风险）。竞技场的两个客户端毛病（失败必现的假「排名提升」弹窗、
点 `阵容对比` 回主城 SIGSEGV）已经记进 `M13_ARENA.md` §6，不要当服务端 bug 追。

先说结论，别重走：

- **「副本 / 星级宝箱 / 章节宝箱 / 扫荡」在本客户端没有入口**：`xml/functions`
  type 303「冒险」的四个贴图/CCB 属性全空，`PM_LayerCommand::initFunctions
  @0x13fe9f0` 把它绑到 size 0、无监听器的空 `CCNode`（底栏正中 `(540,2119)`），
  直调 `PM_FunctionManager::goFunction(303)` 会 abort，
  `PM_AbsolvedEntranceWnd`/`PM_LayerAbsolvedIland` 的 ccbi 不在 APK 里。
  这些只能停在协议断言（证据 `HANDOFF_NEXT.md` §5.2.3、`M8_DUNGEONS.md` §5）。
- **道馆 4/4 已收口**（`M11_DOJANG.md`）：`挑战`(439,711)、`扫荡`(426,725)、
  结算 `确定`(538,1547)、面板 `+`(323,243)、买次数对话框 `购买`(539,1340)。
  旧的「`onResetWnd` 只跑一次」是**错的**：`PM_LayerDojangMain::onServerMsgRecv
  @0x1465cc0` 收到 0x27F6 会整片重画；只跑一次的是 `剩余扫荡次数` 那行。
- **竞技场**（`M13_ARENA.md`）：主城 `赛场 (984,2119)` → `竞技场` 卡 `(540,340)`，
  返回箭头 `(990,247)`；行内 `决斗` 在 `(894,710)/(894,930)/(894,1150)…`；
  结算页 `确定` 的命中区在 `(540,1580)`、排名弹窗 `确认` 在 `(500,1425)`。
  `0x2A31→0x2A32` 首个 u16 是**当前排名**（不是 status），尾部还有**历史最高**；
  `0x2A34→0x2A35` = `u8 status / u16 flag / structDatas / u16 新排名 / u32 奖章 /
  u32 徽章 / u32 reward`，失败时客户端会弹假的「2000 ➡ 0 提升了2000名」
  （`p_result_ranking+0x10` 只在胜场写），点 `阵容对比` 回主城会 SIGSEGV。
- **引导**（`M12_GUIDE.md`）：`0x27A9` 回一个 `u16`（没有 status 字节）、
  `0x2798` 是 `u16` 且**不回包**（跳过时客户端发 189）、`0x27AB` 回 `u8 1`。
  值是客户端 opaque 标记，服务端只存 `role.guide_state`。
- campaign (`cs_xbattle_*`) 仍是副本的备选出口，用户这轮没选。

## 先读（按顺序；大文件禁止整读）

1. `server/HANDOFF_NEXT.md`（约 24 KB）：§1 现状、§5 下一步、§8 环境与坑。
2. 改哪个模块看哪份规格：`M13_ARENA.md`、`M12_GUIDE.md`、`M11_DOJANG.md`、
   `M9_ECONOMY.md`、`M10_MAIL.md`、`M8_DUNGEONS.md`；`M7_PERSISTENCE.md`
   只在改持久化时看。
3. 查旧判断：`server/HANDOFF_M6.md` §6（40 条“不要重复的判断”）、
   `server/PROTOCOL_REAL.md`；`protocol.yaml`（327 KB）只 grep，**禁止整读**。

## 基线（动手前、提交前都必须全绿）

```bash
cd server
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build
rm -f /tmp/vs.db
./build/pkq-server --port 12384 --http-ports 12480 --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
python3 tools/vertical_slice.py 12384 vs1    # 122 条断言
python3 tools/vertical_slice.py 12384 vs2    # 同一个 db 换账号再跑一遍
pkill -f "port 12384"
python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 十六阶段 81 条断言（自起自停）
```

`vertical_slice` 必须**同一个 db 用两个账号各跑一遍**（状态已持久化，同账号重复跑
会红）。两个脚本都**拒绝 `12381`**（手机在用的库）。

规矩：**一个会话 = 一个可交付**（实现 + 断言 + 文档 + 提交）。提交信息英文
Conventional Commits：一行标题 + 空行 + `-` 列表正文。会话结束只更新
`HANDOFF_NEXT.md` 的 §1/§5/§8。

## 硬环境（本轮结束时）

- 服务端 `12381` 跑**最新二进制（schema v18）**：`./build/pkq-server --port 12381
  --http-ports 80,11010,12380 --advertise-ip 127.0.0.1 --db data/pkq.db`，不带任何
  `PKQ_*` env。`data/pkq.db`：`user_version=18`；`role 1`（vsh11106）等级 12、
  钻石 9400（脚本垫的 test fixture）、金币 7.19千、`pvp_rank/pvp_best_rank=1996`、
  `pvp_day=20261109 pvp_used=4`（还剩 11 场）、`badge=700`、`pvp_point=140`；
  `dojang_clear` 第 1/2 章、`dojang_daily (day 20261109, used 1, bought 2)`；
  `role.guide_state=189`。
  备份：`/tmp/pkq-db-v16.db`、`/tmp/pkq-db-before-guide-state.db`（v14→15）、
  `/tmp/pkq-db-before-dojang-buy.db`、`/tmp/pkq-db-before-level.db`。
- **客户端会话还活着，停在「主城」**（刚从竞技场退出来看顶栏）。动手前先截屏确认
  在哪一层。模拟器 `emulator-5554`
  （`-gpu swiftshader_indirect`），app `net.crimoon.pm.quickgame`，设备上的
  `libgame.so` = `build/libgame_fix28.so`（fix12 + `--m6 --m6b --m10`）。
- `export PATH="$HOME/android-sdk/platform-tools:$PATH"`；Frida 用
  `~/pkq-venv/bin/python`。冷启动 `bash tools/m5_launch.sh`（约 2–3 分钟，
  成功判据 `M5 PASS (error get=0)` + `TK_SceneMain::init loading time`）。
- `tools/frida_ui_text.py` 坐标可用（`8240f66`）：`~/pkq-venv/bin/python -u
  tools/frida_ui_text.py --depth 12 [--nodes]`，但它只看得见 running scene（主城），
  面板层（道馆/竞技场/世界BOSS）靠截图量。

## 会浪费你半天的坑

- **改服务端 → `pkill -f "pkq-server --port 12381"` 重起 + 冷启动**：服务端一重启
  手机会话就死（客户端只重连、不重发 `cs_account_login`），不冷启动会误判“没生效”。
- **结算类回包的兵表不能为空**：`TK_SceneGame::loadArmy+468` 直接 SIGSEGV。用
  `world.cpp` 的 `WriteStructDatas`（3 个单位 slot 1 / 0xFF / 0xFF），别自己拼。
- **发协议前先反编译解析函数**：`protocol.yaml` 的 `int` 不可信（道馆 fight/harvest
  其实是 `u8`）；`cs_battle_progress` 曾因为多一个状态字节错了七个里程碑。
  `objdump -d --start-address=… --stop-address=…`，必要时用 vtable/getter 偏移佐证。
- 世界BOSS：`0x3082` 是**推战报窗**（会清面板），排名行是 `0x308B`；`state 2/4`
  只在面板创建时渲染，换 state 只能冷启动。
- 道馆：只有被挑战那张卡会刷新，下一章要重开面板；这不是 bug。
- 别用 Frida 强拆 UI 节点（crash）；Frida 按名字 attach 不到，先
  `adb shell pidof` 再 `d.attach(pid)`，模块名 `libgame.so`。
- 模拟器会自己死（`adb: no devices`），重跑
  `emulator -avd pkq -writable-system -no-snapshot -no-boot-anim -gpu swiftshader_indirect`
  约 30s 回来。

## 已经做完的（别重做）

M8 切片 1–11（`cs_battle_progress` 真布局、星级、副本接链、星级宝箱、章节 boss 宝箱、
每日次数+付费重置、特殊副本、页 id、扫荡、结算包体）；M9（买体力、商店）；
M10（邮件 5 条命令 + `p_reward`）；M11 4/4（道馆 info/fight/harvest/buy）；
M12 1（引导状态）；M13 1–2（`cs_pvp_get_list` 0x2A31→0x2A32 +
`cs_pvp_fight` 0x2A34→0x2A35，`pvp_rank/pvp_best_rank/pvp_day/pvp_used/badge/pvp_point`，
schema v18）；顶栏 62 字段与货币/体力推送。
详细提交号见 `HANDOFF_NEXT.md` §1 的表格。
