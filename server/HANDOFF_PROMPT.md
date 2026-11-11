# 交接提示词（开新会话时整段复制）

> 这份是贴给新会话的**开机词**，只要一段。状态与下一步以 `HANDOFF_NEXT.md` 的
> §1/§5/§8 为准；冲突时信 `HANDOFF_NEXT.md`，并把这份一起改掉。
> 本份对应 2026-11-12 M17 图鉴切片 1 收口后的状态（schema v24）。

---

```text
接手 pkq-server：《去吧皮卡丘》v9.7.1 的 C++20 单机服务端（协议 framing、SQLite、真机联调）。
M6→M17 已落地，schema v24；62 条真实现命令（外加心跳）+ 1295 条零值桩
（protocol.yaml 1354 条条目 / 1253 个不同 cmd / 216 个子系统）。
真机验过的线：登录/62 字段快照/顶栏四推、世界BOSS（面板+结算+战报+领奖+勇气鼓舞）、
邮件（含线上产出渠道与离线投递）、商店与买体力、道馆 4/4、竞技场 13.1–13.5、引导状态、
道具增量同步 0x2975/0x2976、新签到切片 1–3（信息/签到/补签/7 天箱/月奖/喂养）、
任务切片 1–5（0x4E87 六类下发 + 0x4E89 领取、活跃度宝箱 70001–70020、日常计数器 role_daily、
世界首领时段 3004/3003、0x4E8C 变化推送）、图鉴切片 1（0x2D59/0x2D54，客户端解析层已验）。
「副本/星级宝箱/章节宝箱/扫荡」只能协议级验收（本客户端 UI 是死按钮）；图鉴窗口本身
**没有主城入口**（只有战役层会 create 它，主城 (241,1938) 开的是宝典），见 M17 §4。

先读 server/HANDOFF_NEXT.md 的 §1/§5/§8；改哪个模块再看对应规格（M17_POKEDEX.md、M16_TASK.md、M15_DSIGN.md、
M14_NANM_BUFF.md、M13_ARENA.md、M12_GUIDE.md、M11_DOJANG.md、M10_MAIL.md、M9_ECONOMY.md、
M8_DUNGEONS.md、M7_PERSISTENCE.md），PROTOCOL_REAL.md 是反编译出来的真实布局。别整读 protocol.yaml。

基线（动手前、提交前都必须全绿；本轮刚跑过，全绿）：
  cd server && cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build
  rm -f /tmp/vs.db && ./build/pkq-server --port 12384 --http-ports 12480 \
    --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
  python3 tools/vertical_slice.py 12384 vs1   # 160 条
  python3 tools/vertical_slice.py 12384 vs2   # 同一个 db 换账号再跑
  pkill -f "port 12384"
  python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 三十一阶段 130 条
两个脚本都拒绝 12381（手机在用的库）。

硬环境（2026-11-11 22:0x 实测）：
- 服务端 12381 还在跑（本轮最终二进制，schema v24，`/tmp/pkq_srv.log`，不带任何 PKQ_* env）；
  改过代码必须 pkill 重起 + 冷启动客户端，否则手机连的是旧二进制/旧会话。
- **模拟器当前没起**（`adb devices` 空）：先
  $HOME/android-sdk/emulator/emulator -avd pkq -writable-system -no-snapshot -no-boot-anim \
    -gpu swiftshader_indirect &       # 必须软件渲染，约 30–45s
  再 bash tools/m5_launch.sh          # 约 3 分钟，判据 M5 PASS + TK_SceneMain::init loading time
  （m5_launch.sh 自己起服务端；别对着自己重定向的那份日志找）。
- data/pkq.db（role 1 = vsh11106，等级 12）：金币 2614615、钻石 18382、徽章 1820、pvp_point 100、
  pvp_rank/best 1996、nanm_buff_percent 0、guide_state 189、体力 120/120；
  背包 20038(活跃值)=330、20018×2、20072×10000、63/81/84 各 2、4931×4、4935×2；
  task 七行：20088/20090=(4,1,day 0)、40013/40014/40015=(4,1000,20261111)、40065=(4,1,20261111)、
  70001=(4,40,20261111)；role_daily=(20261111,2,2000) + (20261111,3,1)；
  mail 四封未领（6/7 旧演示、11/12 赛季结算各 5000 金币）；world_boss 空。

坑（完整的在 HANDOFF_NEXT.md §4/§8）：结算类回包兵表不能空（loadArmy SIGSEGV，一律
WriteStructDatas，p_fighter 的 harm 是特效 id）；0x2984/sc_item_bag 会清空所有 ItemData，
新堆用 0x2975、**已有堆必须用 0x2976**（0x2975 重发会重复 append ItemData*，活跃度翻倍）；
protocol.yaml 的 int 不可信，发协议前先反编译解析函数（世界BOSS 0x3076 是「1 才是成功」）；
判定「客户端坏了」前先看自己最近推了什么包；客户端把任务列表缓存在
PM_TaskSystemInterface，0x4E8C 只推变化、不重拉 0x4E87，「活跃值：N」文本仍只在面板
重建时刷新，领完别拿开箱动画那一帧当状态；找按钮先跑 tools/frida_ui_text.py，
「光珠助手」浮标会盖住按钮（多买「购买」(450,1400)、鼓舞中间卡 (430,1250)）；
p_rewardValue 的 6 = 道具、7 = 精灵（发错不崩，只是面板变成「获得 *1」+ 空格子）。

下一步（HANDOFF_NEXT.md §5.0.0，按性价比）：
① 图鉴切片 2（M17 §4）：先解决面板入口（PM_LayerPokedex 只有
   PM_LayerCampaign::onGerClick/onLightGerClick 会 create；主城 (241,1938) 是宝典
   PM_GerHandBookInterface / cs_gerBook_*），再做领取 cs_gather_manual_collect_draw
   0x2D5B→0x2D5C（请求 u32 = 选中行 taskID，应答 u8 status）+ state 枚举 +
   pokedex_reward 12 个 id 的映射 + 推送 sc_gather_manual_update 0x1b8e250。
   已实现的两条是 0x2D59→0x2D5A（u16 n, n×{u32 taskID,u32 finish,u8 state,u8 type,
   u8 tag}, u16 m, m×u8）与 0x2D54→0x2D55（u8 tag 回显, u16 n, n×{u32 gerTypeID,
   u8 mask,u8 tag}, u16 m）；表是 xml/description/pokedex 与 xml/ger_handbook_task。
② 招财 2012 / 活动中心领体力 130 / 充值 140：运营活动子系统 TK_MoneyEevntManager
   （cs_activity_get_list/info/draw、cs_activity_energy、cs_role_get_energy），
   入口 PM_NodeActivityEntryAll 现在全是零值桩所以面板是空的。
③ 转生（唯一卡住道馆 11–16 章的东西，没有规格，先花一个会话反编译 ger_rank_god /
   supergeneral / cs_item_god_forge / PM_LayerGodForge）。
性价比最低：13.4 免费挑战（入口在聊天室 PK）、充值（平台 SDK）、逐回合动作流
（客户端 action logic 是空 stub）、签到老虎机/筹码。

规矩：一个会话 = 一个可交付（实现 + 断言 + 文档 + 提交）；提交信息英文 Conventional Commits，
一行标题 + 空行 + `-` 列表正文；会话结束只更新 HANDOFF_NEXT.md 的 §1/§5/§8。
```
