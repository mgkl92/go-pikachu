# HANDOFF —— 唯一入口（2026-11-09）

> 这个目录里有 5 份 `HANDOFF*`。**只有本文是入口**，其余各有明确分工（见 §2），
> 任何一份都不许再写「新会话从这里开始」。
> 维护规则见 §6：状态变了改 `HANDOFF_NEXT.md`，证据追加到 `NEXT_STEP.md`，
> 本文只在「分工 / 基线 / 当前任务」变化时才改。

---

## 1. 一句话现状

`pkq-server`：《去吧皮卡丘 / 热血精灵王》(v9.7.1) 的 C++20 单机服务端（协议 framing、
SQLite 持久化、真机联调）。**M6、M7 完成；M8 切片 1–11、M9 切片 1–2、M10 切片 1–2、
M11 切片 1–4、M12 切片 1 已落地**，schema v15。真机冷启动可以进主城，已真机验过：建号 / 选精灵 /
世界BOSS（面板+结算+战报+领奖）/ 邮件（列表/领取/批量/删除）/ 商店购买 /
买体力 / **道馆（面板 `剩余扫荡次数:3`，挑战 → 胜利页 + 碎片奖励 → 卡片变 `扫荡`
→ 下一章解锁 → 扫荡扣次数 3→2 并弹两个碎片 → `+` 买次数 200/400 钻石、剩余 2→3→4）**；顶栏
`金币 5.89千 / 体力 120/120` 正常（体力上限由**客户端补丁**
`patch_client_loading.py --m10` 写入，服务端无解，见 `HANDOFF_NEXT.md` §1）。
**副本链路（副本/星级宝箱/章节宝箱/扫荡）在客户端里没有入口**，只有协议与断言，
见下方「当前任务」。

**返回箭头的“流程断点”已撤销**（2026-11-08）：试炼窟 / 世界BOSS / 商店三个面板的
右上箭头都**能点**（设备坐标 `(990, 247)`），旧结论是上一轮把 x 写成 870 造成的误判，
见 `NEXT_STEP.md` 2026-11-08「箭头能点」。同轮真机验完**商店购买**
（樱桃果 500 金币，顶栏 6.00千 → 5.50千）。

**当前任务**（2026-11-09 更新，M11 切片 4 之后）：用户选的“道馆”这条线
**4/4 全部落地并真机验过**（规格 `M11_DOJANG.md`）：info（0x27F5）、fight（0x27F7）、
harvest（0x27F9）、buy（0x27FB）。面板能开、挑战 → 胜利页 + 章节碎片 →
卡片变 `扫荡` → 扫荡扣次数并给碎片（`dojang_daily`，schema v14）→ `+` 买次数
（`xml/allbuy` 第 1 行，200/400/600 钻石，剩余次数跟着涨）。
顺手收了**引导状态**（M12 切片 1，`M12_GUIDE.md`）：`0x27A9/0x2798/0x27AB`
三个命令按真实布局实现，`role.guide_state`（schema v15）存客户端报的标记，
跳过引导后冷启动不再重放（真机两次冷启动验过）。
**M13 竞技场切片 1–2 已落地并真机验过**（`M13_ARENA.md`）：
`cs_pvp_get_list` 0x2A31→0x2A32（5 个阶梯 NPC + 当前排名/历史最高）和
`cs_pvp_fight` 0x2A34→0x2A35（战斗 + 结算页 + 排名变化 + 徽章/奖章 + 每日
15 场），schema v18。客户端还有两个已知毛病（失败必现的假「排名提升」弹窗、
点 `阵容对比` 回主城 SIGSEGV），与服务端协议无关。下一步备选：13.3 免费挑战
（45 级）、竞技场商店（`pvp_point`）、转生（才能打开 11–16 章）、充值、逐回合
动作流、邮件线上产出渠道；副本 UI 在本客户端仍然没有入口
（`HANDOFF_NEXT.md` §5.2.3）。
「副本 / 星级宝箱 / 章节宝箱 / 扫荡」在本客户端（fix28）里**仍然没有入口**
（“冒险”按钮是空的死节点，证据见 `HANDOFF_NEXT.md` §5.2.3 / `M8_DUNGEONS.md` §5），
只能停在协议级断言；campaign 是另一条可选路线，用户这轮没选。
另外 `tools/frida_ui_text.py` 的坐标已修到逐像素可用，找按钮先跑它（§5.2.5）。

**用户定的方向**：先把真客户端的所有流程跑通，之后再改 UI / 加新功能模块。
所以判据优先「面板能开、流程能走、不崩」，而不是数值完美。

---

## 2. 读什么（按需要选，不要顺着读）

| 文件 | 体量 | 什么时候看 | 谁更新 |
|---|---|---|---|
| `HANDOFF.md`（本文） | 小 | 第一次接手、很久没来 | 分工/基线/当前任务变了才改 |
| `HANDOFF_NEXT.md` | ~24 KB | **每次开工必看**：§1 现状、§5 下一步、§8 环境 | 每轮结束前 |
| `HANDOFF_PROMPT.md` | 小 | 贴给新会话当**开机词** | 与本文同步 |
| `NEXT_STEP.md` | 大 | 查「为什么这么判断」（证据流水账，**正序，新条目追加末尾**） | 有结论就追加 |
| `HANDOFF_M5.md` | ~20 KB | 查旧地址表（`fix12`）、§8 已撤回的判断 | **已归档，不改** |
| `HANDOFF_M6.md` | ~20 KB | **§6 四十条「不要重复的判断」**、§5 崩溃根因、§7 地址表 | **已归档，不改** |
| `HANDOFF_ARCHIVE_2026-10.md` | 中 | 2026-10 的环境与逆向记录（模拟器、帧头差异、24 个工具） | **已冻结，不改** |
| `CLIENT_HARNESS.md` | 中 | 客户端联调环境细节（SO 补丁、frida、adb reverse） | 环境变了再改 |
| `M7_PERSISTENCE.md` / `M8_DUNGEONS.md` / `M9_ECONOMY.md` / `M10_MAIL.md` / `M11_DOJANG.md` / `M12_GUIDE.md` | 中 | 改对应模块时看规格与验收表 | 改模块时同步 |
| `PROTOCOL_REAL.md` | 中 | 反编译出来的真实布局（`cs_role_info` 62 字段等） | 有新的反编译结论时 |
| `protocol.yaml` | 327 KB | 只 `grep`，**禁止整读** | 不用改 |

大文件一律 `grep`，不要通读：`grep -n "^## " <file>` 先看目录结构。

---

## 3. 基线（动手前、提交前都必须全绿）

```bash
cd server
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build

rm -f /tmp/vs.db
./build/pkq-server --port 12384 --http-ports 12480 --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
python3 tools/vertical_slice.py 12384 vs1     # 112 条断言
python3 tools/vertical_slice.py 12384 vs2     # 同一个 db 换账号再跑一遍
pkill -f "port 12384"
python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 十一阶段 61 条断言（自起自停）
```

`vertical_slice` 必须**同一个 db 用两个账号各跑一遍全绿**（状态是持久化的）；
它每跑一次要换账号名（`vs1`/`vs2`/…），不能重复用同一个名字。

---

## 4. 硬环境

```bash
export PATH="$HOME/android-sdk/platform-tools:$HOME/android-sdk/emulator:$PATH"
~/pkq-venv/bin/python          # frida 16.x（17.x 拆了 Java bridge，不能用）
```

- 模拟器：`emulator -avd pkq -writable-system -no-snapshot -no-boot-anim -gpu swiftshader_indirect &`
  （**必须软件渲染**，否则画面全黑）
- 一键启动真机：`bash tools/m5_launch.sh`（生成 `build/libgame_fix28.so` =
  `fix12` + `--m6 --m6b --m10` → 推设备 → frida 挂加载层；成功判据
  `M5 PASS (error get=0)` + `TK_SceneMain::init loading time`）
- 服务端常用形态：`./build/pkq-server --port 12381 --http-ports 80,11010,12380
  --advertise-ip 127.0.0.1 --db data/pkq.db`（配合 `adb reverse` 三条）
- **改过 `sc_role_info` / 任何 push 之后必须 `pkill -f "port 12381"` 重起**，否则
  真机看到的是旧进程的包，会误判成「没修好」。

---

## 5. 最贵的坑（完整的在 `HANDOFF_NEXT.md` §4 / §8）

1. **客户端补丁桩里的返回跳转必须是真 `bl`**（`0x94xxxxxx`）。用 `b_enc()` 发成 `b`
   时桩不返回，构造函数提前 `ret`，下一个 `PM_GalacticaManager::C2` 会在 `blr x3`
   上 SIGSEGV（`pc=0x2bf1200`）。已有 `bl_enc()`。
2. **坐标换算**：设计分辨率 640×1223 被**非等比**拉伸到 1080×2340，
   `device_x = logical_x × 1.6875`、`device_y = y_from_top × 1.9131`。不是等比+黑边。
   一堆「点了没反应」都是 y 算错。
3. **不要推 0x27CB**（`sc_role_base_config`）：注册了但客户端不 dispatch，
   体力上限只能靠客户端补丁 `--m10`。
4. **模拟器重启后 QuickSDK 登录态会丢**：停在「用户登录」框时点登录会 ANR，
   `frida_forge_once.py` 也会 `abort was called`。先把登录态弄回来再跑
   `m5_launch.sh`（恢复顺序见 `NEXT_STEP.md` 2026-11-08 那条）。
5. **别整读 `protocol.yaml` / `generated_handlers.cpp`**（几十万行），一律 grep。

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
