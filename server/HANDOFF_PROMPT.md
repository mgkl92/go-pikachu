# 交接提示词（开新会话时整段复制）

> 这份是贴给新会话的**开机词**（复制整段即可）。
> 入口索引是 `HANDOFF.md`；状态与下一步以 `HANDOFF_NEXT.md` 的 §1/§5/§8 为准，
> 冲突时信 `HANDOFF_NEXT.md`，并把这份改过来。

---

接手 `pkq-server`：《去吧皮卡丘 / 热血精灵王》的 C++20 单机服务端（协议 framing、
SQLite 持久化、真机联调）。**M6、M7 已完成，M8（副本与章节链，切片 1–11）收口，
M9（经济系统）切片 1–2 落地**（买体力、商店购买），
**M10（邮件）切片 1–2 落地并真机验过**，**顶栏金币/体力归零已收口并真机验过**
（62 字段快照 + 0x277D/0x277F 货币推送 + 0x2782 体力推送 + 客户端补丁 `--m10`
把体力上限写成 120，真机 `120/120`），schema 已到 v11。

**当前唯一在做的任务**：试炼窟/世界BOSS 的返回箭头点不动 —— 已排除"处理器缺失"
和"CCB selector 解析失败"，定位到**触摸路由**（标题条没有触摸目标，点击穿透到
下层 `CCTableView` 被吞）。下一步是开面板前 hook `C2` 拿实例、带 scale 遍历子节点
定位箭头节点。细节见 `HANDOFF_NEXT.md` §5「已知流程断点」和 `NEXT_STEP.md`
末尾 2026-11-08 两条。

## 先读（按顺序；大文件禁止整读）

1. `server/HANDOFF_NEXT.md` —— 唯一上手摘要（约 22 KB）：§1 现状、§5 下一步、
   §8 环境与坑。
2. `server/M8_DUNGEONS.md` —— M8 规格：客户端真实布局（已反编译确认）、切片、
   验收表。`server/M9_ECONOMY.md` —— 经济系统（买体力、商店已做）。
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
python3 tools/vertical_slice.py 12384 vs1    # 109 条断言
python3 tools/vertical_slice.py 12384 vs2    # 同一 db 换账号再跑一遍
pkill -f "port 12384"
python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 九阶段 52 条断言（自起自停）
```

`vertical_slice` 要**同一个 db 用 vs1、vs2 各跑一遍全绿**：状态已持久化，**同一
账号重复跑会红**（副本/次数/宝箱都已领过）。`persistence_check` 自起自停、每次清库。
**两个脚本都拒绝 `12381`**（那是手机在用的库，历史上被打进几十个 `vsi*` 账号）。

## 当前任务（一块一个提交）

**唯一在做的**：试炼窟 / 世界BOSS 的**返回箭头点不动**。已排除「处理器缺失」和
「CCB selector 解析失败」，定位到**触摸路由**（标题条无触摸目标，点击穿透到下层
`CCTableView`）。三步走：

1. 开面板**之前** hook `PM_LayerProvingMain::C2 @0x17749e4` /
   `TK_NodeNanMan::C2 @0x1de5c44` 拿实例；
2. 带 scale/anchor 遍历子节点，找画在 `(1080×0.81, 2340×0.095)` 附近的节点，
   看它是 `CCMenuItemImage` / `CCControlButton` / 纯 sprite，rect 在哪；
3. 三种可能各自对应：rect 错位（补丁改 position）、节点不存在（箭头由共享
   header 画，要补触摸目标）、被下层 `CCTableView` 盖住（缩 view size / 提优先级）。
   都落成 `patch_client_loading.py --m11`。

细节与证据：`HANDOFF_NEXT.md` §5「已知流程断点」、`NEXT_STEP.md` 2026-11-08 两条。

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
    没有分支，真正开战的是 status 1（mode 0 空动作流 + `p_reward` + 星级）。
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
14. **其余货币**：徽章/积分/公会货币/奥义/荣誉/竞技场奖章/砸蛋积分/飞行石/
    修行/精灵印记/联盟金币——快照里已有槽位（现在写 0），但得先有产出渠道。
15. **动作流**：`structDatas` mode 非 0 的 96 字节动作对象（真机标高风险）。

规矩：**一个会话 = 一个可交付**（实现 + 断言 + 文档 + 提交），不要攒着。
提交信息用英文 Conventional Commits：一行标题 + 空行 + `-` 列表正文。
会话结束时只更新 `HANDOFF_NEXT.md` 的 §1/§5/§8。

## 硬环境

- 仓库 `~/pi-cwd/20261023/pkq`，服务端在 `server/`；分支 `main`（HEAD 以 `git log --oneline -1` 为准）。
- 服务端已在跑：`PKQ_NANM_STATE=4 PKQ_MAIL_DEMO=1 ./build/pkq-server --port 12381
  --http-ports 80,11010,12380 --advertise-ip 127.0.0.1 --db data/pkq.db`
  （schema **v11**，迁移备份 `/tmp/pkq-v10-backup.db`；没开 `PKQ_NANM_REWARD_DEMO`；
  `PKQ_MAIL_DEMO` 只影响“登录时 1 号箱为空就补两封系统邮件（一封带 3 个经验果、
  一封无奖励）”，真机验邮件靠它，不想再种就别带）。
- 模拟器 `emulator-5554`（`-gpu swiftshader_indirect`），客户端
  `net.crimoon.pm.quickgame`（fix27，md5 `64e87d88f2ceff93a39505c58d798c50`）。
  **会话已死**（服务端重启过）：动手前先 `bash tools/m5_launch.sh` 冷启动。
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
- **发协议前先反编译客户端的解析函数**：`cs_battle_progress` 我们发错过整整七个
  里程碑（多了个状态字节，客户端把状态当列表长度），副本界面一直是乱码，
  只因没人打开过就没暴露。`objdump -d --start-address=… --stop-address=…`，
  再用 getter 的偏移证实每个字段。
