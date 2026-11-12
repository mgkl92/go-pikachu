# 交接提示词（开新会话时整段复制）

> 这份是贴给新会话的**开机词**，只要一段。状态与下一步以 `HANDOFF_NEXT.md` 的
> §1/§5/§8 为准；冲突时信 `HANDOFF_NEXT.md`，并把这份一起改掉。
> 本份对应 2026-11-12 精灵成长前置确认之后的状态（schema v24，M6–M17）。

---

```text
接手 pkq-server：《去吧皮卡丘》v9.7.1 的 C++20 单机服务端（协议 framing、SQLite、真机联调）。
M6→M18 已落地，schema v24；63 条真实现命令（外加心跳）+ 1295 条零值桩
（protocol.yaml 1354 条条目 / 1253 个不同 cmd / 216 个 owner）。工作区干净。
真机验过的线：登录/62 字段快照/顶栏四推、世界BOSS（面板+结算+战报+领奖+勇气鼓舞）、
邮件（含线上产出渠道与离线投递）、商店与买体力、道馆 4/4、竞技场 13.1–13.5、引导状态、
道具增量同步 0x2975/0x2976、新签到切片 1–3（信息/签到/补签/7 天箱/月奖/喂养）、
任务切片 1–5（0x4E87 六类下发 + 0x4E89 领取、活跃度宝箱 70001–70020、日常计数器 role_daily、
世界首领时段 3004/3003、0x4E8C 变化推送）、图鉴切片 1（0x2D59/0x2D54，客户端解析层已验）、精灵资质预览 0x2902（详情页不再崩）。
「副本/星级宝箱/章节宝箱/扫荡」只能协议级验收（本客户端 UI 是死按钮）；图鉴窗口没有
主城入口（只有战役层会 create 它，主城 (241,1938) 开的是宝典）。

总路线是 server/PLAN_B.md（B 档批次 -1…6，每会话更新 §5 跟踪表）。
先读 server/HANDOFF_NEXT.md 的 §1/§5/§8；改哪个模块再看规格：M18_GROWTH.md（成长/0x2902）、
M17_POKEDEX.md（图鉴）、
M16_TASK.md、M15_DSIGN.md、M14_NANM_BUFF.md、M13_ARENA.md、M12_GUIDE.md、M11_DOJANG.md、
M10_MAIL.md、M9_ECONOMY.md、M8_DUNGEONS.md、M7_PERSISTENCE.md；PROTOCOL_REAL.md 是反编译
出来的真实布局。别整读 protocol.yaml。最近一次前置探查在 NEXT_STEP.md 末尾
「精灵成长面板前置确认」。

基线（动手前、提交前都必须全绿；本轮刚跑过，全绿）：
  cd server && cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build
  rm -f /tmp/vs.db && ./build/pkq-server --port 12384 --http-ports 12480 \
    --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
  python3 tools/vertical_slice.py 12384 vs1   # 161 条
  python3 tools/vertical_slice.py 12384 vs2   # 同一个 db 换账号再跑
  pkill -f "port 12384"
  python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 三十一阶段 130 条
两个脚本都拒绝 12381（手机在用的库）。

硬环境（2026-11-12 09:4x 实测）：
- 服务端 12381 在跑（本轮二进制，schema v24，/tmp/pkq_srv.log，无 PKQ_* env）。
- 模拟器 emulator-5554 在跑；m5_launch.sh 会自己起服务端，改过代码必须先
  pkill -f "pkq-server --port 12381" 再 bash tools/m5_launch.sh（约 3 分钟）。
- 客户端当前停在**精灵详情**（TK_LayerGerCommand → PM_LayerFormationMain），会话活着
  （session 1 心跳正常）；要回主城只能冷启动（ESC/返回关不掉这层）。
- data/pkq.db（role 1 = vsh11106，等级 12）：金币 2614615、钻石 18382、徽章 1820、
  pvp_point 100、pvp_rank/best 1996、nanm_buff 0、guide_state 189、体力 120/120；
  背包 20038(活跃值)=330、20018×2、20072×10000、63/81/84 各 2、4931×4、4935×2；
  task 七行（20088/20090、40013–40015、40065、70001）；role_daily=(20261111,2,2000)+(3,1)；
  mail 四封未领；world_boss 空。

坑（完整的在 HANDOFF_NEXT.md §4/§8）：
- 结算类回包兵表不能空（loadArmy SIGSEGV，一律 WriteStructDatas）。
- 0x2984/sc_item_bag 会清空所有 ItemData；新堆 0x2975、已有堆必须 0x2976，
  否则重复 append 会让活跃值翻倍。
- 0x2D55（图鉴 per-tag）应答必须以 u8 tag 开头回显，否则客户端拿 n 的高字节当 tag，
  五个 tab 全空。
- 任务列表缓存在 PM_TaskSystemInterface，0x4E8C 只推变化；「活跃值：N」只在面板重建时刷新。
- 精灵详情左上「详情」会发 0x2902 cs_ger_intelligence_up_preview；**已修**（M18，
  回显 u64 精灵 uid + 空属性列表）。别再回成零值桩：uid=0 会让客户端
  getGerDataByUID(0) 返回 null，然后解引用 +0x120 必 SIGSEGV。
- 主城 (241,1938) 是宝典（cs_gerBook_*），不是图鉴；303=冒险/战役入口是死按钮
  （functions.xml 四属性为空 + 入口类 abort）。
- 找按钮先跑 tools/frida_ui_text.py --nodes；「光珠助手」浮标会盖住按钮。

下一步（PLAN_B.md 批 -1 → 批 0，NEXT_STEP.md 末尾有坐标）：
① 批 -1 自建 UI 最小面板（HANDOFF_NEXT.md §5.0.A）：能在主城画自己的面板、滚动、
   点出 3 条命令并显示回包；这是批 4 的前置。
② 批 0 精灵成长：0x2902 已实现并真机验（M18_GROWTH.md）；接着读 reverse/code 里
   TK_GerManager 的反编译代码，把升级/进化/资质的确认命令布局定下来（不用再播材料
   猜命令）。觉醒/晶体不可见，先别做；出售/升星入口待确认。
③ 联机方向（如果要做）：真实竞技场（TK_DataPVPManager，把 NPC 阶梯换成 DB 真实角色，
   2–3 会话）→ 世界聊天（PM_RoomChatManager 10 条）→ 好友/送体力（TK_FriendManager 9 条）→
   排行榜；公会（TK_UnionManager 35 条）不做。主城没有其他玩家同步（无 walk/move 协议）。

规矩：一个会话 = 一个可交付（实现 + 断言 + 文档 + 提交）；提交信息英文 Conventional Commits，
一行标题 + 空行 + `-` 列表正文；会话结束只更新 HANDOFF_NEXT.md 的 §1/§5/§8。
```
