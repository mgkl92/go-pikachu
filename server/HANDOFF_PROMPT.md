# 交接提示词（开新会话时整段复制）

> 这份是贴给新会话的**开机词**，只要一段。状态与下一步以 `HANDOFF_NEXT.md` 的
> §1/§5/§8 为准；冲突时信 `HANDOFF_NEXT.md`，并把这份一起改掉。

---

```text
接手 pkq-server：《去吧皮卡丘》v9.7.1 的 C++20 单机服务端（协议 framing、SQLite、真机联调）。
M6→M16 已落地，schema v22；60 条真实现命令 + 1292 条零值桩（protocol.yaml 共 1354 条）。
真机验过的线：登录/62 字段快照/顶栏四推、世界BOSS（面板+结算+战报+领奖+勇气鼓舞）、
邮件（含线上产出渠道与离线投递）、商店与买体力、道馆 4/4、竞技场 13.1–13.5、引导状态、
道具增量同步 0x2975、新签到切片 1–3（信息/签到/补签/7 天箱/月奖/喂养）、
任务切片 1（0x4E87 六类下发 + 0x4E89 领取）。「副本/星级宝箱/章节宝箱/扫荡」只能协议级验收（本客户端 UI 是死按钮）。

先读 server/HANDOFF_NEXT.md 的 §1/§5/§8；改哪个模块再看对应规格（M16_TASK.md、M15_DSIGN.md、M14_NANM_BUFF.md、
M13_ARENA.md、M12_GUIDE.md、M11_DOJANG.md、M10_MAIL.md、M9_ECONOMY.md、M8_DUNGEONS.md、
M7_PERSISTENCE.md），PROTOCOL_REAL.md 是反编译出来的真实布局。别整读 protocol.yaml。

基线（动手前、提交前都必须全绿）：
  cd server && cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build
  rm -f /tmp/vs.db && ./build/pkq-server --port 12384 --http-ports 12480 \
    --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
  python3 tools/vertical_slice.py 12384 vs1   # 152 条
  python3 tools/vertical_slice.py 12384 vs2   # 同一个 db 换账号再跑
  pkill -f "port 12384"
  python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 二十七阶段 114 条
两个脚本都拒绝 12381（手机在用的库）。

硬环境：服务端 12381 跑最新二进制（schema v22），由 m5_launch.sh 自己起，日志在
  ./build/pkq-server --port 12381 --http-ports 80,11010,12380 --advertise-ip 127.0.0.1 --db data/pkq.db
  → /tmp/pkq_srv.log（别对着自己重定向的那份找日志）
data/pkq.db：role 1（vsh11106）等级 12、金币 14407、钻石 15182（真机 10 号签到 +5000、9 号补签 -200、任务领 20088/20090 各 +500）、徽章 1820、pvp_point 100、
pvp_rank/best 1996、pvp 次数 15/15、nanm_buff_percent 0（赛季翻篇已清）、guide_state 189、
月亮精华(20018) ×2、20072×10000、daily_sign 七行 20261104–20261110（4–8 是 seed 的）、
dsign_progress=(1,7,今天)、dsign_month=(202611 已领)、81/84/63 各 2、4935×2+4931×4、
task 两行 (20088,4) / (20090,4)、world_boss 空。模拟器 emulator-5554（-gpu swiftshader_indirect），
客户端停在主城，会话活着。改服务端必须 pkill 重起 + bash tools/m5_launch.sh 冷启动（约 3 分钟）。

坑：结算类回包兵表不能空（loadArmy SIGSEGV，一律 WriteStructDatas，p_fighter 的 harm 是特效 id）；
0x2984/sc_item_bag 会清空所有 ItemData，发奖只用 0x2975；protocol.yaml 的 int 不可信，发协议前先
反编译解析函数（世界BOSS 0x3076 是「1 才是成功」）；判定「客户端坏了」前先看自己最近推了什么包
（sc_nanm_open 的 +0x4a/+0x4c 缺一个卡片就写「未鼓舞」）；找按钮先跑 tools/frida_ui_text.py，
「光珠助手」浮标会盖住按钮（多买「购买」(450,1400)、鼓舞中间卡 (430,1250)）；
p_rewardValue 的 6 = 道具、7 = 精灵（发错不崩，只是奖励弹窗变成「获得 *1」+ 空格子）。

下一步（HANDOFF_NEXT.md §5，按性价比）：任务宝箱（xml/task_box 5 档）/ 图鉴收藏/宝典；之后才是转生
（唯一卡住道馆 11–16 章的东西，没有规格，先花一个会话反编译 ger_rank_god / supergeneral /
cs_item_god_forge / PM_LayerGodForge）。13.4 免费挑战（入口在聊天室 PK）、充值（走平台 SDK）、
逐回合动作流（客户端 action logic 是空 stub）、签到老虎机/筹码 性价比最低。

规矩：一个会话 = 一个可交付（实现 + 断言 + 文档 + 提交）；提交信息英文 Conventional Commits，
一行标题 + 空行 + `-` 列表正文；会话结束只更新 HANDOFF_NEXT.md 的 §1/§5/§8。
```
