# 交接提示词（开新会话时整段复制）

> 这份是贴给新会话的**开机词**，只要一段。状态与下一步以 `HANDOFF_NEXT.md` 的
> §1/§5/§8 为准；冲突时信 `HANDOFF_NEXT.md`，并把这份一起改掉。

---

```text
接手 pkq-server：《去吧皮卡丘》v9.7.1 的 C++20 单机服务端（协议 framing、SQLite、真机联调）。
M6→M14 已落地，schema **v19**。最近四个提交：c6d3c9f（邮件线上产出渠道）、
8b9e07f（世界BOSS 勇气鼓舞）、8feb041/2cfda5f（交接文档）。

当前状态：M13 竞技场 13.1–13.3 + 13.5 已收口并真机验过——对手列表（0x2A31→0x2A32）+ 决斗
（0x2A34→0x2A35）+ 每日 15 场 + 排名前进 + 徽章/奖章落库 + 竞技场商店（ShopId 20000，
MoneyType 11 花 pvp_point，复用 cs_shop_buy）+ **每日排名奖励改走邮件**；顶栏/背包同步也收口：
0x277D/0x277F 推货币、0x2782 推体力、0x27C3 推竞技场奖章、0x2975 推新增/变更的道具 stack。
**M10 切片 3（线上产出渠道）已落地并真机验**：`World::DeliverMail` 是唯一入口（已加载走
`Role::AddMail`，离线走 `Repository::InsertMail`），竞技场每日结算与世界首领赛季结算都寄到
分类 1；`GrantRewards` 现在把 `20006`（徽章）/`20041`（竞技场奖章）当货币，不进背包。
**M14 世界BOSS 勇气鼓舞已落地并真机验**：`cs_nanm_buff` 0x3075 `{u8 tier}` → 0x3076
（**status 1 = 成功**）+ 推 `0x3088 {u16 percent}`，`role.nanm_buff_percent`（v19）同时填
`sc_nanm_open` 的 `+0x4a`（已鼓舞）/`+0x4c`（百分比），伤害 ×(100+percent)/100，赛季翻篇清掉；
三张卡是金币 3000→+1%、钻石 98→+5%、钻石 980→+30%（各送徽章 100/1000/10000）。
规格与逐字段反编译在 server/M13_ARENA.md（§3.2/§3.4/§4.1）、M10_MAIL.md（§7）、
M14_NANM_BUFF.md、PROTOCOL_REAL.md（追加四/五），别再反一遍。真机两个客户端毛病记在 M13_ARENA.md §6，
不要当服务端 bug 追：失败必现假「排名提升 2000→0」弹窗；结算页点「阵容对比」会 SIGSEGV。

下一步候选（性价比）：转生（打开道馆 11–16 章，需 `ger_rank`/`superger`，**没有规格，得先反编译**）
→ 13.4 免费挑战（客户端入口是聊天室 PK / 结算页「再战」，45 级，低优先）→ 充值（走平台 SDK，
不是 socket 命令）→ 动作流。「副本/星级宝箱/章节宝箱/扫荡」在本客户端没有 UI 入口，只能停在协议断言。

先读 server/HANDOFF_NEXT.md 的 §1/§5/§8；改动模块看对应规格（M13_ARENA.md、
M12_GUIDE.md、M11_DOJANG.md、M9_ECONOMY.md、M10_MAIL.md、M8_DUNGEONS.md）。

基线（动手前、提交前都必须全绿）：
  cd server && cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build
  rm -f /tmp/vs.db && ./build/pkq-server --port 12384 --http-ports 12480 \
    --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
  python3 tools/vertical_slice.py 12384 vs1   # 136 条
  python3 tools/vertical_slice.py 12384 vs2   # 同一个 db 换账号再跑
  pkill -f "port 12384"
  python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 二十阶段 93 条
两个脚本都拒绝 12381（手机在用的库）。

硬环境：服务端 12381 跑最新二进制（schema v19），由 m5_launch.sh 自己起，日志在
  ./build/pkq-server --port 12381 --http-ports 80,11010,12380 --advertise-ip 127.0.0.1 --db data/pkq.db
  → /tmp/pkq_srv.log（别对着自己重定向的那份找日志）
data/pkq.db：role 1（vsh11106）等级 12、钻石 9382、金币 14407、badge 1820、pvp_point 100、
pvp_rank/best 1996、pvp 次数已翻新一天（15/15，`pvp_day=20261110`）、`nanm_buff_percent=0`
（赛季翻篇已清）、guide_state 189、月亮精华(20018) ×2、邮箱只剩两封旧演示邮件（id 6/7）、
`world_boss` 空、`world_boss_season.end_time` 是未来时间。
模拟器 emulator-5554（-gpu swiftshader_indirect），客户端停在主城（顶栏
`14.40千 / 9382 / 1820 / 120/120`），会话活着。
改服务端必须 pkill 重起 + bash tools/m5_launch.sh 冷启动（约 3 分钟），否则会话是死的。

坑：结算类回包的兵表不能空（loadArmy SIGSEGV），一律用 WriteStructDatas；protocol.yaml 的
int 不可信，发协议前先反编译解析函数；0x2984/sc_item_bag 会清空所有 ItemData，永远别拿来
刷背包（用 0x2975）；服务端一重启手机就得冷启动；模拟器会自己死，用
emulator -avd pkq -writable-system -no-snapshot -no-boot-anim -gpu swiftshader_indirect 起回来；
多买对话框的「购买」在 (450,1400)（不是 1287，右半边被光珠助手浮标盖住）；世界BOSS 鼓舞对话框
中间那张卡也被同一个浮标盖住，要点 (430,1250)。

规矩：一个会话 = 一个可交付（实现 + 断言 + 文档 + 提交）；提交信息英文
Conventional Commits，一行标题 + 空行 + `-` 列表正文；会话结束只更新
HANDOFF_NEXT.md 的 §1/§5/§8。
```
