# 交接提示词（开新会话时整段复制）

> 这份是贴给新会话的**开机词**（复制整段即可）。
> 入口索引是 `HANDOFF.md`；状态与下一步以 `HANDOFF_NEXT.md` 的 §1/§5/§8 为准，
> 冲突时信 `HANDOFF_NEXT.md`，并把这份改过来。

---

接手 `pkq-server`：《去吧皮卡丘 / 热血精灵王》的 C++20 单机服务端（协议 framing、
SQLite 持久化、真机联调）。**M6、M7 已完成，M8（副本与章节链，切片 1–11）收口，
M9（经济系统）切片 1–2 落地**（买体力、商店购买），
**M10（邮件）切片 1–2、M11（道馆）切片 1–4、M12（引导）切片 1 全部落地并真机验过**，**顶栏金币/体力归零已收口并真机验过**
（62 字段快照 + 0x277D/0x277F 货币推送 + 0x2782 体力推送 + 客户端补丁 `--m10`
把体力上限写成 120，真机 `120/120`），schema 已到 v14。

**当前任务**（2026-11-09，M11 切片 4 之后）：用户选的「道馆」线 **4/4 收口并真机验过**
（规格 `M11_DOJANG.md`）：info（0x27F5）、fight（0x27F7）、harvest（0x27F9）、
buy（0x27FB）。面板 `剩余扫荡次数:3`、挑战 → 胜利页 + 章节碎片 → 卡片变 `扫荡` →
下一章解锁（`dojang_clear` schema v13）→ 扫荡扣次数 3→2 并弹两个碎片 →
`+` 买次数（`xml/allbuy` 第 1 行 200/400/600 钻石，`dojang_daily` schema v14）。
**M12 切片 1 也收了**：`role.guide_state`（schema v15）存客户端报的引导标记，
跳过引导后冷启动不再重放（真机两次冷启动验过）。规格 `M12_GUIDE.md`。
**下一个模块待选，没有开工**：转生（才能打开道馆 11–16 章）/ 竞技场 / 充值 /
逐回合动作流 / 邮件线上产出渠道。
**别再把结算包体的兵表发成空**：`TK_SceneGame::loadArmy` 会 SIGSEGV。

先说结论，别重走：

- 「副本 / 星级宝箱 / 章节宝箱 / 扫荡」在本客户端（fix28）里**没有入口**：
  `xml/functions` 里 type 303「冒险」的四个贴图/CCB 属性全空，`PM_LayerCommand::initFunctions
  @0x13fe9f0` 把它绑到一个 size 0、无监听器的空 `CCNode`（底栏正中
  `(540,2119)`），直调 `PM_FunctionManager::goFunction(303)` 会 abort，
  `PM_AbsolvedEntranceWnd`/`PM_LayerAbsolvedIland` 的 ccbi 不在 APK 里。
  所以这四项只能停在协议断言（证据：`HANDOFF_NEXT.md` §5.2.3、`M8_DUNGEONS.md` §5）。
- 「道馆」（主城 `试炼(798,2119)` → 试炼窟「道馆」卡 `(540,750)`）：
  **info + fight 都已实现**，`挑战` 在 `(439,711)`、结算页 `确定` 在 `(538,1547)`、
  已通关的卡按钮位置变成 `扫荡`。细节全在 `M11_DOJANG.md`。
  旧的「`onResetWnd` 只跑一次、必须同一帧」是**错的**：`PM_LayerDojangMain::
  onServerMsgRecv @0x1465cc0` 收到 0x27F6 会重画面板。
- campaign (`cs_xbattle_*`，`PM_CampaignManager`，function type 也是 303) 仍是
  副本的备选真机出口，用户这轮没选。

工具：`tools/frida_ui_text.py` 的坐标已修到逐像素可用（`8240f66`）：
`~/pkq-venv/bin/python -u tools/frida_ui_text.py --depth 12 [--nodes]`，
末行打印 `view={...} window=(0,145)`；但它只看得见 running scene（主城），
面板层（试炼窟/道馆/世界BOSS）还得靠截图量。

## 先读（按顺序；大文件禁止整读）

1. `server/HANDOFF_NEXT.md` —— 唯一上手摘要（约 22 KB）：§1 现状、§5 下一步、
   §8 环境与坑。
2. `server/M8_DUNGEONS.md` —— M8 规格：客户端真实布局（已反编译确认）、切片、
   验收表。`server/M12_GUIDE.md` —— 引导状态（三个命令的布局 + 189 语义）。`server/M9_ECONOMY.md` —— 经济系统（买体力、商店已做）。
   `server/M10_MAIL.md` —— 邮件（`sMailCell` 逐字段布局、`p_reward`/`TK_RewardData`
   布局、tid 0 的渲染路径、批量领取/删除、真机截图与缺口）。M7 的规格 `M7_PERSISTENCE.md` 只在改持久化时才看。
3. 需要细节时 `grep`：`server/HANDOFF_M6.md`（§6 是 40 条“不要重复的判断”）、
   `server/PROTOCOL_REAL.md`、`server/protocol.yaml`（327 KB / 262 KB，**不要整读**）。

## 基线（动手前、提交前都必须全绿）

```bash
cd server
cmake --build build -j
./build/pkq-server --self-test
ctest --test-dir build
rm -f /tmp/vs.db
./build/pkq-server --port 12384 --http-ports 12480 --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
python3 tools/vertical_slice.py 12384 vs1    # 115 条断言
python3 tools/vertical_slice.py 12384 vs2    # 同一 db 换账号再跑一遍
pkill -f "port 12384"
python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 十四阶段 77 条断言（自起自停）
```

`vertical_slice` 要**同一个 db 用 vs1、vs2 各跑一遍全绿**：状态已持久化，**同一
账号重复跑会红**（副本/次数/宝箱都已领过）。`persistence_check` 自起自停、每次清库。
**两个脚本都拒绝 `12381`**（那是手机在用的库，历史上被打进几十个 `vsi*` 账号）。

## 当前任务（一块一个提交）

就是上面「当前任务」那一段：**先和用户选下一个模块**（转生 / 竞技场 / 充值 /
动作流 / 邮件产出渠道），再写规格开工。已经真机验过的：世界BOSS 全链、邮件、商店、
买体力、顶栏、**道馆全链（info → fight → 胜利页/碎片/下一章 → 扫荡 3→2 →
买次数 200/400 钻石）**、**引导状态持久化（跳过一次后冷启动不再重放）**。
**不要再花时间去啃副本入口**（三条弯路写在 `HANDOFF_NEXT.md` §5.2.3）。

旧的「返回箭头点不动」已作废（箭头能点，坐标 `(990,247)`），别接这个活。

道馆切片 3 的已知事实（细节 `M11_DOJANG.md` §2.6）：

- `cs_battle_dojang_harvest` / `cs_battle_dojang_fight` 的 body 都是 **`u8 章节`**，
  只有 `cs_battle_dojang_buy` 是 `u32`（`protocol.yaml` 写的 `int` 是错的）。
- 回包 `0x27FA`：`u8 status`（只有 1 继续），status==1 时客户端**先自己把
  `剩余扫荡次数(+0x1c)` 减 1**，再读 `u16 n` + 奖励块（`TK_RewardData::create`）。
  status != 1 直接 return，一点提示都没有。
- `剩余扫荡次数` 现在恒等于 `kDojangSweepPerDay`(3)，不落库、不递减；切片 3 要给它
  一张按天的表（`dojang_daily`/`dojang_attempt` 之类，schema v14），并让
  `剩余次数不足` 走「非 1」分支（客户端在本 UI 里没给文案表，别指望提示语）。

### 已经做完的（M8 记录，别重做）

1. ~~切片 1：`cs_battle_progress` 按真布局~~（已提交 `b4808c3`）。
2. ~~星级~~（已提交 `6990667`）：星级按剩余血量，`PM_ChapterRewardState.totalScore`。
3. ~~接链~~（已提交 `e8881eb`）：目录改成以副本为单位（`DungeonProto` 967 个），
   `cs_battle_challenge` 校验 `activeneedlevel` + `activeneedpass`，拒绝回 `u8 4`；
   星级表换成 `dungeon_clear`（schema v5）；能量按副本 `costenergy` 扣。
   判据（30002/30011 回 status 4、30001→30002→第 2 章解锁、`bestScore` 逐副本）已进
   两个脚本；真机提示语还没看。
4. ~~首通奖励~~ → **星级宝箱**（已提交 `d2ace77`）：反编译确认客户端是手动领
   （`cs_battle_star_reward` 0x27E9），奖励表 `chapterpage1` + `chapterreward`，
   已领位图落 `chapter_reward`（schema v6）；判据已进两个脚本。
5. ~~章节 boss 奖励~~（已提交 `23e6922`）：`boss_reward` 表 +
   `cs_battle_obtain_boss_reward`（0x27F1）+ `hasBossReward`，schema v7。
6. ~~每日次数~~（已提交 `cd96488`）：`dungeon_attempt`（schema v8）+
   `restTimes`/`resetTimes` + `cs_battle_reset_dungeon`（0x27EB，1000 金币）。
7. ~~特殊副本~~（已提交 `7823e27`）：`chapter_special.xml` 39 行 +
   `cs_battle_elite`/`get`/`refresh`（0x27FE/0x2801/0x2803）。
8. ~~页 id~~（已提交 `11e53cb`）：`chapterlist2`/`chapterlist3` 载入，
   `type` = 页 id（1/2/4）。
9. ~~扫荡~~（已提交 `4e1436f`）：0x27E6/0x27E7、`p_reward`、3 星门槛。
10. ~~战斗包体~~（`7e8f752`）、~~结算包体~~（`8ccb10f`）：status 0 客户端
    没有分支，真正开战的是 status 1。**注意**：原始的「`u16 0` 空兵表」包体会让
    `TK_SceneGame::loadArmy` SIGSEGV（M11 切片 2 真机撞到），现在统一走
    `world.cpp` 的 `WriteStructDatas`（3 个单位：slot 1 / 0xFF / 0xFF）。
11. ~~买体力~~（`8e9859a`，M9 切片 1）：`cs_role_buy_energy` 0x2779→0x277A +
    `role_buyenergy` 价格曲线 + schema v9。
12. ~~商店购买~~（`6bfba72`，M9 切片 2）：`cs_shop_buy` 0x29D0→0x29D1、
    `cs_shop_buy_num` 0x29CD→0x29CE、`shop_purchase` schema v10；`MoneyType`
    已钉死（`currency.xml` 的 `Type`，服务端只建模 1 钻石 / 2 金币，其余回 6）。
13. ~~邮件~~（`30e381a` + `32cf920`，M10 切片 1–2）：0x2C9C 红点 / 0x2C89 列表 /
    0x2C8E 领取 / 0x2CB6 批量领取 / 0x2C90 删除，`sMailCell` 布局从
    `TK_MailsOperator::insert` 解出，`mail` 表 schema v11，真机验过
    （规格 `M10_MAIL.md`）。剩下的：精灵附件图标（客户端只画道具表）、
    首领/竞技场改走邮件、`expire_time` 过期清理。
14. ~~道馆 info~~（`4f96c42`，M11 切片 1）：`cs_battle_dojang_info` 0x27F5→0x27F6
    + `xml/dojangchapter`（16 行，`unlockchapterid=1006`）+ `tools/seed_chapter_progress.py`。
    旧结论「`onResetWnd` 只跑一次」是错的：`PM_LayerDojangMain::onServerMsgRecv`
    收到 0x27F6 会重画面板。
15. ~~道馆战斗~~（`743746c`，M11 切片 2）：0x27F7→0x27F8（body `u8 章节`）+
    `dojang_clear`（schema v13）+ 链式解锁；馆长 = `gerImage` 反查 `general`
    （第1章 7200 大翼黑龙 / 第2章 7130 暴走皮神），同级出场、攻防留 1/8。
16. **其余货币**：徽章/积分/公会货币/奥义/荣誉/竞技场奖章/砸蛋积分/飞行石/
    修行/精灵印记/联盟金币——快照里已有槽位（现在写 0），但得先有产出渠道。
17. **动作流**：`structDatas` 的 `actionCount > 0`（96 字节动作对象，真机标高风险）。
    道馆/世界BOSS 的结算页「我方伤害排名 0（0%）」就是缺这个。

规矩：**一个会话 = 一个可交付**（实现 + 断言 + 文档 + 提交），不要攒着。
提交信息用英文 Conventional Commits：一行标题 + 空行 + `-` 列表正文。
会话结束时只更新 `HANDOFF_NEXT.md` 的 §1/§5/§8。

## 硬环境

- 仓库 `~/pi-cwd/20261023/pkq`，服务端在 `server/`；分支 `main`（HEAD 以 `git log --oneline -1` 为准）。
- 服务端已在跑：`./build/pkq-server --port 12381 --http-ports 80,11010,12380
  --advertise-ip 127.0.0.1 --db data/pkq.db`（**不带任何 `PKQ_*` env**，schema v13，
  整库备份 `/tmp/pkq-db-before-dojang-fight.db`）。想验邮件就带
  `PKQ_MAIL_DEMO=1`（登录时 1 号箱为空就补两封系统邮件），想验世界BOSS 领奖画面就带
  `PKQ_NANM_STATE=4`；两个都会把库改成“演示形态”。
- `data/pkq.db` 里的道馆进度：`dojang_clear` 有 `(role 1, 第1章)`、`(role 1, 第2章)`
  （真机打出来的），所以面板上枯叶/彩虹是 `扫荡`、红莲是 `挑战`，背包里有
  `7804/7230/7805/7270` 各 1；第 6 章（`unlockchapterid` 门槛）是
  `tools/seed_chapter_progress.py --through 1006` 写进 `dungeon_clear` 的。
- `data/pkq.db` 里 `vsh11106` 的等级被拉到 **12**（原 5，为了探副本入口；
  改前备份 `/tmp/pkq-db-before-level.db`）。
- 模拟器 `emulator-5554`（`-gpu swiftshader_indirect`），客户端
  `net.crimoon.pm.quickgame`，设备上的 `libgame.so` = `build/libgame_fix28.so`
  （md5 `2d6b99981ddfaff0a91794853dd6b0a7`；fix12 + `--m6 --m6b --m10`）。
  **本轮会话还活着**（停在**世界BOSS 结算页**，那是最后一步复验）：动手前先截屏
  确认在哪一层，服务端一重启就必须跟一次 `bash tools/m5_launch.sh` 冷启动（约 3 分钟）。
  模拟器自己会死（qemu 消失 → `adb: no devices`），重跑
  `emulator -avd pkq -writable-system -no-snapshot -no-boot-anim -gpu swiftshader_indirect`
  30s 回来。
- `export PATH="$HOME/android-sdk/platform-tools:$PATH"`；Frida 用 `~/pkq-venv/bin/python`。

## 会浪费你半天的坑

- 改服务端代码 → `pkill -f "pkq-server --port 12381"` 再起，否则手机连的是旧进程；
  **服务端一重启手机会话就死**（客户端只重连、不重发 `cs_account_login`）→
  必须跟一次冷启动（约 3 分钟）。
- `state 2` / `state 4` 的 UI 只在**面板创建时**渲染一次，换 state 只能冷启动。
- 别用 Frida 强拆节点（crash）或直调 `cs_nanm_open`（掉进重连循环）。
  Frida 也按名字 attach 不到：`adb shell pidof` 取 pid 再 `d.attach(pid)`；
  模块名是 `libgame.so`。
- 服务端推 **`0x3082` 会把世界BOSS 面板推成战报窗**（那个 handler 是
  `removeALLMessage` + 建战报）；排名行是 **`0x308B`**（就一个 `u16`）。
- **结算类回包的兵表不能为空**：`TK_SceneGame::loadArmy+468` 会
  `sc_fight+0 → +8` 取兵数，空列表直接 SIGSEGV（M11 切片 2 第一次点 `挑战`就是这么
  崩回桌面的）。要发 `u16 3` + 3 个 `p_fighter`（slot 1 / 0xFF / 0xFF），用
  `world.cpp` 的 `WriteStructDatas`，别自己拼。
- **道馆的面板只在拿到 `0x27F6` 时整片重画**：打完一场只有被挑战那张卡会变，
  下一章要重开面板（返回再进）才显示 `挑战`。服务端状态是对的，别误判。
- **发协议前先反编译客户端的解析函数**：`cs_battle_progress` 我们发错过整整七个
  里程碑（多了个状态字节，客户端把状态当列表长度），副本界面一直是乱码，
  只因没人打开过就没暴露。`objdump -d --start-address=… --stop-address=…`，
  再用 getter 的偏移证实每个字段。
