# 交接提示词（开新会话时整段复制）

> 这份是贴给新会话的**开机词**，只要一段。状态与下一步以 `HANDOFF_NEXT.md` 的
> §1/§5/§8 为准；冲突时信 `HANDOFF_NEXT.md`，并把这份一起改掉。
> 本份对应 2026-11-12 批 0 收尾（资质 + 进化定案 + 精灵记录修复）之后的状态：
> schema v25。

---

```text
接手 pkq-server：《去吧皮卡丘》v9.7.1 的 C++20 单机服务端（协议 framing、SQLite、真机联调）。
M6→M18 已落地，schema v25；dispatch switch 里 **68 个真实现 case**（含 version/heartbeat），
其余 ~1227 条走零值桩（generated_handlers.cpp 里共 1295 条注册）。工作区干净。
真机验过的线：登录/62 字段快照/顶栏四推、世界BOSS、邮件、商店与买体力、道馆 4/4、
竞技场 13.1–13.5、引导状态、道具增量同步 0x2975/0x2976、新签到切片 1–3、任务切片 1–5
（六类下发/领取、活跃度宝箱、日常计数器、世界首领时段、0x4E8C 推送）、图鉴切片 1
（0x2D59/0x2D54）、精灵成长批 0 **全部收口**：资质预览 0x2902（带行）+ 升级 0x28B6 +
升星/进化 0x28B8 + 资质 0x2900（schema v25 的 intelligence_lv/exp）。
「副本/星级宝箱/章节宝箱/扫荡」只能协议级验收（本客户端 UI 是死按钮）；图鉴窗口没有
主城入口（只有战役层会 create 它，主城 (241,1938) 开的是宝典）。

总路线是 server/PLAN_B.md（B 档批次 -1…6，每会话更新 §5 跟踪表）。
先读 server/HANDOFF_NEXT.md 的 §1/§5/§8；改哪个模块再看规格：M18_GROWTH.md（成长，
§4.2 资质 / §4.3 精灵记录布局）、M17_POKEDEX.md、M16_TASK.md、M15_DSIGN.md、
M14_NANM_BUFF.md、M13_ARENA.md、M12_GUIDE.md、M11_DOJANG.md、M10_MAIL.md、M9_ECONOMY.md、
M8_DUNGEONS.md、M7_PERSISTENCE.md。别整读 protocol.yaml。

⚠️ 先看 reverse/CODE_MAP.md：客户端已能整库反编译（reverse/code/readable/，91,819 个函数），
协议表能自动提取（tools/proto_extract.py，8 秒出 1,255 请求/1,416 应答）。
**布局别猜、别播材料去试——先 `--cmd 0xNNNN` 查表，再 grep 可读代码。**
客户端侧还有两个工具：tools/frida_dev_panel.py（自建面板：可点/可翻页/自拼帧发包/peek 回包）、
tools/frida_send_probe.py（抓出帧：cmd/期望应答/长度/body/调用者）。
frida 偏移 = Ghidra vaddr − 0x100000；NativeFunction 只能在 Interceptor.onEnter 里调
（JS 线程调会 fault，症状是 access violation accessing 0x1）。

基线（动手前、提交前都必须全绿；本轮刚跑过：168/168×2、138）：
  cd server && cmake --build build -j && ./build/pkq-server --self-test && ctest --test-dir build
  rm -f /tmp/vs.db && ./build/pkq-server --port 12384 --http-ports 12480 \
    --advertise-ip 127.0.0.1 --db /tmp/vs.db > /tmp/vs.log 2>&1 &
  python3 tools/vertical_slice.py 12384 vs1   # 168 条
  python3 tools/vertical_slice.py 12384 vs2   # 同一个 db 换账号再跑（同账号重跑会 fail，正常）
  pkill -f "port 12384"
  python3 tools/persistence_check.py --db /tmp/pkq-check.db   # 三十三阶段 138 条
两个脚本都拒绝 12381（手机在用的库）。

硬环境（2026-11-12 15:2x）：
- 12381 上跑的是**本轮最终二进制**（schema v25，日志有
  `[catalog] 85 资质 levels (1..85), 2 资质 exp items`）。改了服务端代码就必须
  `pkill -f "pkq-server --port 12381"` 再 `bash tools/m5_launch.sh`（约 3 分钟，建议放后台跑）。
- 模拟器 emulator-5554 活着；客户端会话活着，停在**队伍 → 精灵「进化」tab**
  （= PM_NodeGerRankUpNewPanel）。模拟器会自己死（qemu 消失），重启命令见 HANDOFF_NEXT §8。
- data/pkq.db：role 1 = vsh11106；本轮**写过它**做资质真机验（备份
  /tmp/pkq.db.bak_before_intel）：妙蛙种子 uid 1 资质 21/17000、两只祭品已被吃掉、
  20326 剩 2、20328 剩 1。

下一步（按性价比）：
① 批 1 转生（解锁道馆 11–16 章）。侦察入口：`tools/proto_extract.py --code reverse/code
   --cmd 0x28fc`（cs_ger_second_transmigration）+ 读 readable/TK_GerManager/ 与
   ger_rank_god / supergeneral / PM_LayerGodForge 相关类，产出规格再决定做不做。
② 批 2 图鉴切片 2（比转生小）：0x2D5B 领取已在协议里，缺 state 枚举、pokedex_reward
   映射、推送；见 M17_POKEDEX.md §4。
③ `0x28B1 sc_ger_detail` 的帧还没对上：真实是 u64 uid + 16 个 readValue 属性值
   （10×u16 + u32 + 3×u16 + 2×u32）+ u16 行数，我们现在发「u16 + 整条精灵记录 + u32」。
   影响「属性」子页的明细列表（GerData+0x158 onlineAttribute）。见 M18_GROWTH.md §5.6。
④ 资质的战斗面：ResolveBattle 的玩家单位还没乘 (10000+attr_addition)/10000。
⑤ 联机：真实竞技场（TK_DataPVPManager，NPC 阶梯换 DB 真实角色）→ 世界聊天 → 好友/送体力
   → 排行榜；公会不做；主城没有同屏玩家（无 walk/move 协议）。

坑（每条都真实踩过）：
- 结算类回包兵表不能空（loadArmy SIGSEGV，一律 WriteStructDatas）。
- 0x2984/sc_item_bag 会清空所有 ItemData；新堆 0x2975、已有堆必须 0x2976。
- **push 是应答之后才发**的：在应答处理器里当场重画的面板会看到旧值，切页/重开才更新。
- 0x2D55（图鉴 per-tag）应答必须以 u8 tag 开头回显，否则五个 tab 全空。
- 0x2902 应答必须回显 u64 精灵 uid（回 0 → getGerDataByUID(0)=null → +0x120 崩溃）。
- 0x2903 的行必须发**服务端**属性 id（攻击 2、生命 3）；发客户端 id 2 会被
  serverAttrToClientAttr 映射成 1，两行都印「攻击」。
- 0x2901 的 status **0 才是成功**（0x28b7/0x28b9 是 1）；成功后要补 0x2976 + 0x28be，
  否则客户端仍留着被吃掉的祭品、道具数不更新。
- 精灵记录是 **78 字节（含 uid 86）/ 16 字段**，不是 151；改它必须同步
  tools/vertical_slice.py:read_ger_record。
- 任务列表缓存在 PM_TaskSystemInterface，0x4E8C 只推变化；「活跃值：N」只在面板重建时刷新。
- Repository::SaveGers 会**对账删行**（移除的精灵不会在下次登录复活）。
- 自建 UI：节点构造必须在 Interceptor.onEnter 里同步做；CCMenu **不能**嵌在普通 CCNode 里
  （必须直接挂 running scene），否则点击全被吞；自建节点必须自净（同位置同优先级的遗留
  菜单项会抢走后面所有点击）。
- 找按钮先跑 tools/frida_ui_text.py --nodes；「光珠助手」浮标会盖住按钮。

规矩：一个会话 = 一个可交付（实现 + 断言 + 文档 + 提交）；提交信息英文 Conventional Commits，
一行标题 + 空行 + `-` 列表正文；会话结束更新 PLAN_B §5 + HANDOFF_NEXT §1/§5/§8 + NEXT_STEP。
```
