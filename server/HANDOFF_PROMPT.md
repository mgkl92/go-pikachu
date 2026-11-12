# 交接提示词（开新会话时整段复制）

> 这份是贴给新会话的**开机词**，只要一段。状态与下一步以 `HANDOFF_NEXT.md` 的
> §1/§5/§8 为准；冲突时信 `HANDOFF_NEXT.md`，并把这份一起改掉。
> 本份对应 2026-11-12 批 0 第二刀（升级/升星）之后的状态：schema v24、HEAD `e5de585`。

---

```text
接手 pkq-server：《去吧皮卡丘》v9.7.1 的 C++20 单机服务端（协议 framing、SQLite、真机联调）。
M6→M18 已落地，schema v24；dispatch switch 里 65 个真实现 case（含 version/heartbeat），
其余 ~1295 条走零值桩。工作区干净。
真机验过的线：登录/62 字段快照/顶栏四推、世界BOSS、邮件、商店与买体力、道馆 4/4、
竞技场 13.1–13.5、引导状态、道具增量同步 0x2975/0x2976、新签到切片 1–3、任务切片 1–5
（六类下发/领取、活跃度宝箱、日常计数器、世界首领时段、0x4E8C 推送）、图鉴切片 1
（0x2D59/0x2D54）、精灵资质预览 0x2902 + 升级 0x28B6 + 升星 0x28B8（成长批 0，占 2/3）。
「副本/星级宝箱/章节宝箱/扫荡」只能协议级验收（本客户端 UI 是死按钮）；图鉴窗口没有
主城入口（只有战役层会 create 它，主城 (241,1938) 开的是宝典）。

总路线是 server/PLAN_B.md（B 档批次 -1…6，每会话更新 §5 跟踪表）。
先读 server/HANDOFF_NEXT.md 的 §1/§5/§8；改哪个模块再看规格：M18_GROWTH.md（成长）、
M17_POKEDEX.md、M16_TASK.md、M15_DSIGN.md、M14_NANM_BUFF.md、M13_ARENA.md、M12_GUIDE.md、
M11_DOJANG.md、M10_MAIL.md、M9_ECONOMY.md、M8_DUNGEONS.md、M7_PERSISTENCE.md。
别整读 protocol.yaml。

⚠️ 先看 reverse/CODE_MAP.md：客户端已能整库反编译（reverse/code/readable/，91,819 个函数），
协议表能自动提取（tools/proto_extract.py，8 秒出 1,255 请求/1,416 应答）。
**布局别猜、别播材料去试——先 `--cmd 0xNNNN` 查表，再 grep 可读代码。**
客户端侧还有两个工具：tools/frida_dev_panel.py（自建面板：可点/可翻页/自拼帧发包/peek 回包）、
tools/frida_send_probe.py（抓出帧：cmd/期望应答/长度/body/调用者）。

基线（动手前、提交前都必须全绿；本轮刚跑过：164/164×2、133）：
  cd server && cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build
  rm -f /tmp/vs.db && ./build/pkq-server --port 12384 --http-ports 12480 \
    --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
  python3 tools/vertical_slice.py 12384 vs1   # 164 条
  python3 tools/vertical_slice.py 12384 vs2   # 同一个 db 换账号再跑
  pkill -f "port 12384"
  python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 三十二阶段 133 条
两个脚本都拒绝 12381（手机在用的库）。

硬环境（2026-11-12 12:2x）：
- **12381 上跑的是旧二进制**（本轮改了服务端代码），真机验前必须
  `pkill -f "pkq-server --port 12381"` 再 `bash tools/m5_launch.sh`（约 3 分钟）。
- 模拟器 emulator-5554 活着；客户端会话活着，停在**精灵成长面板**（属性/升级/进化/资质，
  当前选中「进化」tab）。
- data/pkq.db：role 1 = vsh11106，金币 2614615、钻石 18382、徽章 1820、pvp_point 100、
  pvp_rank/best 1996、nanm_buff 0、guide_state 189、体力 120/120；20038=330、20018×2、
  20072×10000、63/81/84 各 2、4931×4、4935×2；task 七行；role_daily=(…,2,2000)+(…,3,1)；
  mail 四封未领；world_boss 空。本轮没读写它。

下一步（按性价比）：
① 批 0 收尾：**进化的确认命令**。已确定它是"材料不足就不发包"的客户端逻辑——
   切到进化 tab 点「进化」「素材 +」，30 秒一帧都不发（只有心跳 0x271d）。
   入口：读 reverse/code 里 PM_NodeFormationGerRankUpCostIcon::init
   （有 getItemEntityCount + getItemTempleteByID）反推要播哪个 item → 播进
   data/pkq.db 的 item 表 → 冷启动 → tools/frida_send_probe.py 抓包 → 照布局实现。
   已排除：PM_NodeGerRankUpNewPanel（升星，按星级分支）、TK_LayerGerCommand（只 0x15/0x16）、
   PM_LayerGerGrowMain（属性子页）。细节在 CLIENT_HARNESS.md §11。
② 资质的数值模型：0x2903 现在回 0 行；要 serverAttrToClientAttr（30 对表已 dump）+
   资质等级/加成配置表。
③ 批 1 转生（解锁道馆 11–16 章）：先反编译 ger_rank_god / supergeneral /
   cs_item_god_forge / PM_LayerGodForge，产出规格再决定做不做。
④ 联机：真实竞技场（TK_DataPVPManager，NPC 阶梯换 DB 真实角色）→ 世界聊天 → 好友/送体力
   → 排行榜；公会不做；主城没有同屏玩家（无 walk/move 协议）。

坑（每条都真实踩过）：
- 结算类回包兵表不能空（loadArmy SIGSEGV，一律 WriteStructDatas）。
- 0x2984/sc_item_bag 会清空所有 ItemData；新堆 0x2975、已有堆必须 0x2976。
- 0x2D55（图鉴 per-tag）应答必须以 u8 tag 开头回显，否则五个 tab 全空。
- 0x2902 应答必须回显 u64 精灵 uid（回 0 → getGerDataByUID(0)=null → +0x120 崩溃）。
- 任务列表缓存在 PM_TaskSystemInterface，0x4E8C 只推变化；「活跃值：N」只在面板重建时刷新。
- Repository::SaveGers 现在会**对账删行**（本轮修的）；改库存类逻辑时注意别绕过它。
- 自建 UI：节点构造必须在 Interceptor.onEnter 里同步做；CCMenu **不能**嵌在普通 CCNode 里
  （必须直接挂 running scene），否则点击全被吞；自建节点必须自净（同位置同优先级的遗留
  菜单项会抢走后面所有点击）。
- 找按钮先跑 tools/frida_ui_text.py --nodes；「光珠助手」浮标会盖住按钮。

规矩：一个会话 = 一个可交付（实现 + 断言 + 文档 + 提交）；提交信息英文 Conventional Commits，
一行标题 + 空行 + `-` 列表正文；会话结束更新 PLAN_B §5 + HANDOFF_NEXT §1/§5/§8 + NEXT_STEP。
```
